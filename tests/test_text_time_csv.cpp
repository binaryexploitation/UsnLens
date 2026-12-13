#include <doctest/doctest.h>

#include <windows.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "core/csv.h"
#include "core/query.h"
#include "core/scanner.h"
#include "core/text.h"
#include "core/timefmt.h"
#include "helpers.h"

using namespace usnlens;
using testutil::Rec;

TEST_SUITE("text") {
  TEST_CASE("utf8 round trip and lowercasing") {
    const std::wstring w = L"\u0218coal\u0103 \u00C9T\u00C9 \u0414\u043E\u043C";
    CHECK(ToWide(ToUtf8(w)) == w);
    CHECK(LowerUtf8("ReadMe.TXT") == "readme.txt");
    CHECK(LowerUtf8(ToUtf8(L"\u0218COAL\u0102")) == ToUtf8(L"\u0219coal\u0103"));
  }
  TEST_CASE("sizes, counts, ids, paths") {
    CHECK(FormatSize(-1) == "");
    CHECK(FormatSize(512) == "512 B");
    CHECK(FormatSize(1536) == "1.5 KB");
    CHECK(FormatSize(50LL * 1024 * 1024) == "50 MB");
    CHECK(FormatCount(0) == "0");
    CHECK(FormatCount(1234567) == "1,234,567");
    CHECK(HexId(0x0005000000000005ull) == "0x0005000000000005");
    CHECK(JoinPath("C:\\", "a.txt") == "C:\\a.txt");
    CHECK(JoinPath("C:\\Users", "a.txt") == "C:\\Users\\a.txt");
    CHECK(JoinPath("", "a.txt") == "a.txt");
  }
  TEST_CASE("search terms") {
    CHECK(SearchTerms("  Foo   BAR.txt ") == std::vector<std::string>{"foo", "bar.txt"});
    CHECK(SearchTerms("").empty());
  }
}

TEST_SUITE("time") {
  TEST_CASE("UTC formatting") {
    CHECK(FormatUtcIso(testutil::kBase) == "2026-01-01T00:00:00.0000000Z");
    CHECK(FormatUtcIso(testutil::kBase + 15) == "2026-01-01T00:00:00.0000015Z");
    CHECK(FormatUtcIso(0) == "");
  }
  TEST_CASE("local parse/format round trip") {
    for (const char* s : {"2026-03-29 02:30:00", "2026-07-15 12:00:00", "2026-12-31 23:59:59"}) {
      auto t = ParseLocal(s);
      REQUIRE(t);
      CHECK_FALSE(t->dateOnly);
      // 02:30 on a spring-forward day does not exist everywhere; only check real times.
      if (std::string(s).find("02:30") == std::string::npos) CHECK(FormatLocal(t->filetime) == s);
    }
  }
  TEST_CASE("accepted and rejected input") {
    auto d = ParseLocal("2026-12-13");
    REQUIRE(d);
    CHECK(d->dateOnly);
    CHECK(FormatLocal(d->filetime) == "2026-12-13 00:00:00");
    CHECK(ParseLocal(" 2026-12-13T08:05 "));
    CHECK(ParseLocal("2026-12-13 08:05")->filetime + 60 * kTicksPerSecond ==
          ParseLocal("2026-12-13 08:06:00")->filetime);
    CHECK_FALSE(ParseLocal(""));
    CHECK_FALSE(ParseLocal("13/12/2026"));
    CHECK_FALSE(ParseLocal("2026-02-30"));
    CHECK_FALSE(ParseLocal("2026-13-01"));
    CHECK_FALSE(ParseLocal("2026-12-13 24:00"));
    CHECK_FALSE(ParseLocal("2026-12-13 10:00:00x"));
  }
}

TEST_SUITE("csv") {
  TEST_CASE("field quoting and formula guard") {
    CHECK(CsvField("plain") == "plain");
    CHECK(CsvField("a,b") == "\"a,b\"");
    CHECK(CsvField("say \"hi\"") == "\"say \"\"hi\"\"\"");
    CHECK(CsvField("line\nbreak") == "\"line\nbreak\"");
    CHECK(CsvField("=cmd|' /C calc'!A0") == "'=cmd|' /C calc'!A0");
    CHECK(CsvField("+1") == "'+1");
    CHECK(CsvField("-x") == "'-x");
    CHECK(CsvField("@sum") == "'@sum");
    CHECK(CsvField("=1", false) == "=1");
    CHECK(CsvField("") == "");
  }
  TEST_CASE("export writes header plus exactly the given rows, in order") {
    Journal j;
    j.Add(Rec(10, 100, 1, L"a,b.txt", reason::FileCreate, 0));
    j.Add(Rec(20, 101, 1, L"=evil.txt", reason::FileDelete | reason::Close, 1));
    j.Add(Rec(30, 102, 2, L"c.txt", reason::Close, 2));
    auto& f = j.folders[0];
    f.path = "C:\\X";
    f.source = PathSource::Resolved;
    j.files[0].state = LiveState::Exists;
    j.files[0].size = 123;
    j.Finalize();
    std::ostringstream os;
    const uint32_t rows[] = {1, 0};
    CHECK(WriteCsv(os, j, rows) == 2);
    const std::string s = os.str();
    CHECK(s.rfind("\xEF\xBB\xBF" "Time (local),", 0) == 0);
    std::vector<std::string> lines;
    std::istringstream in(s);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    REQUIRE(lines.size() == 3);
    CHECK(lines[1].find(",20,Deleted,File delete | Close,'=evil.txt,C:\\X,C:\\X\\=evil.txt,current,file,,,") != std::string::npos);
    CHECK(lines[2].find(",10,Created,File create,\"a,b.txt\",C:\\X,\"C:\\X\\a,b.txt\",current,file,yes,123,") != std::string::npos);
  }
}

// ---------------------------------------------------------------------------------------
// Live: the real journal of the volume that holds %TEMP%. Needs administrator rights.
// Creates, renames and deletes one small file of its own in %TEMP% to have known events.
TEST_SUITE("live") {
  TEST_CASE("scan sees our own create, rename and delete") {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    const std::filesystem::path dir(tmp);
    const std::wstring root = dir.root_name().wstring() + L"\\";
    const std::wstring stamp = std::to_wstring(GetTickCount64());
    const auto first = dir / (L"usnlens-selftest-" + stamp + L".txt");
    const auto second = dir / (L"usnlens-selftest-" + stamp + L"-renamed.txt");
    { std::ofstream(first) << "hello"; }
    std::filesystem::rename(first, second);
    std::filesystem::remove(second);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    ScanProgress p;
    ScanResult r = ScanVolume(root, p);
    REQUIRE(r.error == ScanError::None);
    const Journal& j = *r.journal;
    MESSAGE("records: " << j.records.size() << ", folders: " << j.folders.size()
                        << ", files: " << j.files.size());
    CHECK(j.records.size() > 0);
    CHECK(p.phase == static_cast<int>(ScanPhase::Done));

    Filter f;
    f.text = "usnlens-selftest-" + ToUtf8(stamp);
    const SortKey byUsn[] = {{Column::Usn, true}};
    const auto q = RunQuery(j, f, byUsn);
    REQUIRE(q.rows.size() >= 3);
    bool created = false, renamedFrom = false, renamedTo = false, deleted = false;
    for (uint32_t i : q.rows) {
      const Record& rec = j.records[i];
      created |= (rec.reason & reason::FileCreate) != 0;
      renamedFrom |= (rec.reason & reason::RenameOldName) != 0;
      renamedTo |= (rec.reason & reason::RenameNewName) != 0;
      deleted |= (rec.reason & reason::FileDelete) != 0;
      // The folder (%TEMP%) still exists, so its current path must have been resolved.
      CHECK(j.folders[rec.folder].source == PathSource::Resolved);
      CHECK(LowerUtf8(j.folders[rec.folder].path) ==
            LowerUtf8(ToUtf8(std::filesystem::path(tmp).parent_path().wstring())));
      CHECK(j.files[rec.file].state == LiveState::Gone);
    }
    CHECK(created);
    CHECK(renamedFrom);
    CHECK(renamedTo);
    CHECK(deleted);

    f.categories = CategoryBit(Category::Deleted);
    const auto onlyDeleted = RunQuery(j, f, byUsn);
    REQUIRE(onlyDeleted.rows.size() >= 1);
    CHECK(j.Name(j.records[onlyDeleted.rows.back()]).find("-renamed.txt") != std::string_view::npos);
  }

  TEST_CASE("volume list contains the system drive as journal-capable") {
    bool found = false;
    for (const auto& v : ListVolumes())
      if (v.root == L"C:\\") found = v.hasJournal;
    CHECK(found);
  }
}
