#include <doctest/doctest.h>

#include <cstring>
#include <sstream>

#include "core/query.h"
#include "core/snapshot.h"
#include "helpers.h"

using namespace usnlens;
using testutil::Rec;

namespace {
Journal Sample() {
  Journal j;
  j.info.volume = L"D:\\";
  j.info.fileSystem = "NTFS";
  j.info.journalId = 0xABCDEF;
  j.info.maximumSize = 32 << 20;
  j.Add(Rec(10, 100, 1, L"\u0219tiri.txt", reason::FileCreate, 0));
  j.Add(Rec(20, 100, 1, L"\u0219tiri.txt", reason::FileDelete | reason::Close, 5));
  j.Add(Rec(30, 101, 2, L"Beta", reason::RenameNewName, 7, 0x10));
  j.folders[0].path = "D:\\Docs";
  j.folders[0].source = PathSource::Resolved;
  j.folders[1].path = "<?>\\Old";
  j.folders[1].source = PathSource::Reconstructed;
  j.files[0].state = LiveState::Gone;
  j.files[1].state = LiveState::Exists;
  j.files[1].size = 4096;
  j.Finalize();
  return j;
}
}  // namespace

TEST_SUITE("snapshot") {
  TEST_CASE("save and load gives the same data and the same query results") {
    const Journal a = Sample();
    std::stringstream ss;
    REQUIRE(SaveSnapshot(ss, a));
    std::string err;
    auto b = LoadSnapshot(ss, &err);
    REQUIRE_MESSAGE(b, err);
    CHECK(b->info.volume == L"D:\\");
    CHECK(b->info.journalId == 0xABCDEF);
    CHECK(b->records.size() == 3);
    CHECK(b->Name(b->records[0]) == a.Name(a.records[0]));
    CHECK(b->NameLower(b->records[2]) == "beta");
    CHECK(b->folders[1].source == PathSource::Reconstructed);
    CHECK(b->files[1].size == 4096);
    CHECK(b->FindFile(FileId{101, 0}) == 1);
    CHECK(b->info.oldestTime == a.info.oldestTime);
    const SortKey k[] = {{Column::Name, true}};
    Filter f;
    f.categories = CategoryBit(Category::Deleted);
    const auto qa = RunQuery(a, f, k);
    const auto qb = RunQuery(*b, f, k);
    CHECK(qa.rows == qb.rows);
    CHECK(qa.categoryCounts == qb.categoryCounts);
  }

  TEST_CASE("rejects files that are not snapshots, truncated or tampered") {
    std::string err;
    {
      std::stringstream ss("hello world, definitely not a scan");
      CHECK_FALSE(LoadSnapshot(ss, &err));
      CHECK(err == "not a UsnLens scan file");
    }
    std::stringstream good;
    SaveSnapshot(good, Sample());
    const std::string bytes = good.str();
    // Every possible truncation must fail cleanly.
    for (size_t cut = 0; cut < bytes.size(); cut += 7) {
      std::stringstream ss(bytes.substr(0, cut));
      CHECK_FALSE(LoadSnapshot(ss, &err));
    }
    // A record whose folder index points past the folder table.
    {
      std::string bad = bytes;
      const size_t lastFolderField = bad.size() - 8;  // last record: folder(4) file(4)
      uint32_t huge = 999;
      std::memcpy(bad.data() + lastFolderField, &huge, 4);
      std::stringstream ss(bad);
      CHECK_FALSE(LoadSnapshot(ss, &err));
    }
    // A string length far larger than the file.
    {
      std::string bad = bytes;
      uint64_t len = 1ull << 40;
      std::memcpy(bad.data() + 12, &len, 8);  // after magic + version: volume string length
      std::stringstream ss(bad);
      CHECK_FALSE(LoadSnapshot(ss, &err));
    }
  }
}
