#include <doctest/doctest.h>

#include <algorithm>

#include "core/query.h"
#include "helpers.h"

using namespace usnlens;
using testutil::Rec;

namespace {

// A small, varied journal:
//   usn  file folder          name           event
//   10   100  C:\Docs         report.docx    created           (min 0)
//   20   100  C:\Docs         report.docx    modified+close    (min 10)
//   30   101  C:\Docs\Old     notes.txt      deleted+close     (min 20)  -> gone
//   40   102  C:\Docs         Draft.txt      renamed old       (min 30)
//   50   102  C:\Docs         Final.txt      renamed new+close (min 30)
//   60   103  C:\Temp         cache          created (folder)  (min 40)
//   70   104  C:\Temp         x.tmp          security+close    (min 50)
//   80   105  (unknown)       orphan.bin     deleted           (min 60)  -> gone
//   90   106  C:\DocsArchive  a.zip          close only        (min 70)
Journal Sample() {
  Journal j;
  j.Add(Rec(10, 100, 1, L"report.docx", reason::FileCreate, 0));
  j.Add(Rec(20, 100, 1, L"report.docx", reason::DataOverwrite | reason::Close, 10));
  j.Add(Rec(30, 101, 2, L"notes.txt", reason::FileDelete | reason::Close, 20));
  j.Add(Rec(40, 102, 1, L"Draft.txt", reason::RenameOldName, 30));
  j.Add(Rec(50, 102, 1, L"Final.txt", reason::RenameNewName | reason::Close, 30));
  j.Add(Rec(60, 103, 3, L"cache", reason::FileCreate, 40, 0x10));
  j.Add(Rec(70, 104, 3, L"x.tmp", reason::SecurityChange | reason::Close, 50));
  j.Add(Rec(80, 105, 9, L"orphan.bin", reason::FileDelete, 60));
  j.Add(Rec(90, 106, 4, L"a.zip", reason::Close, 70));
  auto set = [&](uint64_t id, const char* p) {
    auto& f = j.folders[static_cast<size_t>(j.FindFolder(FileId{id, 0}))];
    f.path = p;
    f.source = PathSource::Resolved;
  };
  set(1, "C:\\Docs");
  set(2, "C:\\Docs\\Old");
  set(3, "C:\\Temp");
  set(4, "C:\\DocsArchive");
  // Live state: report.docx 5000 bytes, Final.txt 10 bytes, x.tmp 99 bytes, a.zip 7 bytes.
  auto live = [&](uint64_t id, LiveState s, int64_t size) {
    auto& f = j.files[static_cast<size_t>(j.FindFile(FileId{id, 0}))];
    f.state = s;
    f.size = size;
  };
  live(100, LiveState::Exists, 5000);
  live(101, LiveState::Gone, -1);
  live(102, LiveState::Exists, 10);
  live(103, LiveState::Exists, -1);
  live(104, LiveState::Exists, 99);
  live(105, LiveState::Gone, -1);
  live(106, LiveState::Exists, 7);
  j.Finalize();
  return j;
}

std::vector<int64_t> Usns(const Journal& j, const QueryResult& q) {
  std::vector<int64_t> v;
  for (auto i : q.rows) v.push_back(j.records[i].usn);
  return v;
}

const SortKey kByUsn[] = {{Column::Usn, true}};
using V = std::vector<int64_t>;

}  // namespace

TEST_SUITE("filter") {
  TEST_CASE("no filter returns everything") {
    const Journal j = Sample();
    CHECK(RunQuery(j, {}, kByUsn).rows.size() == 9);
  }

  TEST_CASE("event type toggles: only deleted") {
    const Journal j = Sample();
    Filter f;
    f.categories = CategoryBit(Category::Deleted);
    const auto q = RunQuery(j, f, kByUsn);
    CHECK(Usns(j, q) == V{30, 80});
  }

  TEST_CASE("event type toggles combine with OR") {
    const Journal j = Sample();
    Filter f;
    f.categories = CategoryBit(Category::Created) | CategoryBit(Category::Renamed);
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{10, 40, 50, 60});
  }

  TEST_CASE("category counts ignore the toggles but honour the other filters") {
    const Journal j = Sample();
    Filter f;
    f.categories = CategoryBit(Category::Deleted);
    auto q = RunQuery(j, f, kByUsn);
    CHECK(q.categoryCounts[static_cast<int>(Category::Created)] == 2);
    CHECK(q.categoryCounts[static_cast<int>(Category::Deleted)] == 2);
    CHECK(q.categoryCounts[static_cast<int>(Category::Renamed)] == 2);
    CHECK(q.categoryCounts[static_cast<int>(Category::Modified)] == 1);
    CHECK(q.categoryCounts[static_cast<int>(Category::Metadata)] == 1);
    CHECK(q.categoryCounts[static_cast<int>(Category::Other)] == 1);

    f.text = "docs";
    q = RunQuery(j, f, kByUsn);
    CHECK(q.categoryCounts[static_cast<int>(Category::Deleted)] == 1);  // notes.txt in C:\Docs\Old
    CHECK(Usns(j, q) == V{30});
  }

  TEST_CASE("text search: case-insensitive, name or path, all words") {
    const Journal j = Sample();
    Filter f;
    f.text = "REPORT";
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{10, 20});
    f.text = "temp";  // folder only
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{60, 70});
    f.text = "temp .tmp";  // both words
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{70});
    f.text = "   ";  // only spaces = no filter
    CHECK(RunQuery(j, f, kByUsn).rows.size() == 9);
  }

  TEST_CASE("text search scope") {
    const Journal j = Sample();
    Filter f;
    f.text = "docs";
    f.scope = TextScope::NameOnly;
    CHECK(RunQuery(j, f, kByUsn).rows.empty());
    f.scope = TextScope::PathOnly;
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{10, 20, 30, 40, 50, 90});
    f.text = "txt";
    CHECK(RunQuery(j, f, kByUsn).rows.empty());
  }

  TEST_CASE("date range is inclusive") {
    const Journal j = Sample();
    Filter f;
    f.from = testutil::kBase + 20 * testutil::kMinute;
    f.to = testutil::kBase + 40 * testutil::kMinute;
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{30, 40, 50, 60});
    f.from.reset();
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{10, 20, 30, 40, 50, 60});
  }

  TEST_CASE("folder filter with and without subfolders; no false prefix match") {
    const Journal j = Sample();
    Filter f;
    f.folder = "c:\\docs";
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{10, 20, 30, 40, 50});  // not C:\DocsArchive
    f.includeSubfolders = false;
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{10, 20, 40, 50});
    f.folder = "C:\\";
    f.includeSubfolders = true;
    CHECK(RunQuery(j, f, kByUsn).rows.size() == 8);  // all but the unknown folder
    f.folder.reset();
    f.unknownFoldersOnly = true;
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{80});
  }

  TEST_CASE("type, live state, close-only, single file") {
    const Journal j = Sample();
    Filter f;
    f.type = TypeFilter::FoldersOnly;
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{60});
    f.type = TypeFilter::FilesOnly;
    CHECK(RunQuery(j, f, kByUsn).rows.size() == 8);

    Filter g;
    g.live = LiveFilter::NoLongerExists;
    CHECK(Usns(j, RunQuery(j, g, kByUsn)) == V{30, 80});
    g.live = LiveFilter::StillExists;
    CHECK(RunQuery(j, g, kByUsn).rows.size() == 7);

    Filter h;
    h.closeOnly = true;
    CHECK(Usns(j, RunQuery(j, h, kByUsn)) == V{20, 30, 50, 70, 90});

    Filter k;
    k.fileIndex = j.records[3].file;  // the renamed file
    CHECK(Usns(j, RunQuery(j, k, kByUsn)) == V{40, 50});
  }

  TEST_CASE("'deleted files that are really gone, under Docs'") {
    const Journal j = Sample();
    Filter f;
    f.categories = CategoryBit(Category::Deleted);
    f.live = LiveFilter::NoLongerExists;
    f.folder = "C:\\Docs";
    CHECK(Usns(j, RunQuery(j, f, kByUsn)) == V{30});
  }
}

TEST_SUITE("sort") {
  TEST_CASE("by time, both directions, ties by USN") {
    const Journal j = Sample();
    const SortKey asc[] = {{Column::Time, true}};
    CHECK(Usns(j, RunQuery(j, {}, asc)) == V{10, 20, 30, 40, 50, 60, 70, 80, 90});
    const SortKey desc[] = {{Column::Time, false}};
    // 40 and 50 share a time stamp: tie broken by USN ascending in both directions.
    CHECK(Usns(j, RunQuery(j, {}, desc)) == V{90, 80, 70, 60, 40, 50, 30, 20, 10});
  }

  TEST_CASE("by name is case-insensitive") {
    const Journal j = Sample();
    const SortKey k[] = {{Column::Name, true}};
    // a.zip, cache, Draft.txt, Final.txt, notes.txt, orphan.bin, report.docx x2, x.tmp
    CHECK(Usns(j, RunQuery(j, {}, k)) == V{90, 60, 40, 50, 30, 80, 10, 20, 70});
  }

  TEST_CASE("by folder: unknown first, then alphabetical, then USN") {
    const Journal j = Sample();
    const SortKey k[] = {{Column::Folder, true}};
    CHECK(Usns(j, RunQuery(j, {}, k)) == V{80, 10, 20, 40, 50, 30, 90, 60, 70});
  }

  TEST_CASE("by size: unknown sizes sort as smallest") {
    const Journal j = Sample();
    const SortKey k[] = {{Column::Size, false}};
    const auto u = Usns(j, RunQuery(j, {}, k));
    CHECK(V(u.begin(), u.begin() + 5) == V{10, 20, 70, 40, 50});
  }

  TEST_CASE("by event, then by time descending (multi-key)") {
    const Journal j = Sample();
    const SortKey k[] = {{Column::Event, true}, {Column::Time, false}};
    // Deleted(80,30) Created(60,10) RenamedFrom(40) RenamedTo(50) Modified(20) Metadata(70) Closed(90)
    CHECK(Usns(j, RunQuery(j, {}, k)) == V{80, 30, 60, 10, 40, 50, 20, 70, 90});
  }

  TEST_CASE("by type puts folders last ascending") {
    const Journal j = Sample();
    const SortKey k[] = {{Column::Type, true}};
    CHECK(Usns(j, RunQuery(j, {}, k)).back() == 60);
  }

  TEST_CASE("sorting is deterministic for any input order") {
    const Journal j = Sample();
    std::vector<uint32_t> rows = {8, 3, 0, 5, 1, 7, 2, 6, 4};
    std::vector<uint32_t> rows2 = {4, 6, 2, 7, 1, 5, 0, 3, 8};
    const SortKey k[] = {{Column::Folder, false}};
    SortRows(j, rows, k);
    SortRows(j, rows2, k);
    CHECK(rows == rows2);
  }
}
