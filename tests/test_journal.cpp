#include <doctest/doctest.h>

#include "core/folder_tree.h"
#include "core/journal.h"
#include "helpers.h"

using namespace usnlens;
using testutil::Rec;

namespace {
constexpr uint64_t kRoot = 0x0005000000000005ull;
constexpr uint32_t kDir = 0x10;

void SetPath(Journal& j, uint64_t id, const std::string& path) {
  const int64_t f = j.FindFolder(FileId{id, 0});
  REQUIRE(f >= 0);
  j.folders[static_cast<size_t>(f)].path = path;
  j.folders[static_cast<size_t>(f)].source = PathSource::Resolved;
}
}  // namespace

TEST_SUITE("journal") {
  TEST_CASE("records share folder and file entries") {
    Journal j;
    j.Add(Rec(1, 10, kRoot, L"a.txt", reason::FileCreate));
    j.Add(Rec(2, 10, kRoot, L"a.txt", reason::DataExtend | reason::Close));
    j.Add(Rec(3, 11, kRoot, L"B.txt", reason::FileCreate));
    CHECK(j.records.size() == 3);
    CHECK(j.folders.size() == 1);
    CHECK(j.files.size() == 2);
    CHECK(j.records[0].file == j.records[1].file);
    CHECK(j.Name(j.records[2]) == "B.txt");
    CHECK(j.NameLower(j.records[2]) == "b.txt");
    CHECK(j.FindFile(FileId{12, 0}) == -1);
  }

  TEST_CASE("full path joins folder and name") {
    Journal j;
    j.Add(Rec(1, 10, kRoot, L"a.txt", 0));
    SetPath(j, kRoot, "C:\\");
    j.Finalize();
    CHECK(j.FullPath(j.records[0]) == "C:\\a.txt");
  }

  TEST_CASE("deleted folders get their path back from the journal") {
    // C:\Work (id 20) exists. C:\Work\Old (id 30) was deleted; so was C:\Work\Old\Deep (id 40).
    // A file inside Deep was deleted too. Only the parent "Work" can still be opened by id.
    Journal j;
    j.Add(Rec(1, 30, 20, L"Old", reason::FileCreate, 0, kDir));
    j.Add(Rec(2, 40, 30, L"Deep", reason::FileCreate, 1, kDir));
    j.Add(Rec(3, 50, 40, L"secret.txt", reason::FileCreate, 2));
    j.Add(Rec(4, 50, 40, L"secret.txt", reason::FileDelete | reason::Close, 3));
    j.Add(Rec(5, 40, 30, L"Deep", reason::FileDelete | reason::Close, 4, kDir));
    j.Add(Rec(6, 30, 20, L"Old", reason::FileDelete | reason::Close, 5, kDir));
    SetPath(j, 20, "C:\\Work");

    CHECK(j.ReconstructFolderPaths() == 2);
    j.Finalize();
    const Folder& deep = j.folders[static_cast<size_t>(j.FindFolder(FileId{40, 0}))];
    CHECK(deep.source == PathSource::Reconstructed);
    CHECK(deep.path == "C:\\Work\\Old\\Deep");
    CHECK(j.FullPath(j.records[3]) == "C:\\Work\\Old\\Deep\\secret.txt");
  }

  TEST_CASE("reconstruction prefers the new name after a rename") {
    Journal j;
    j.Add(Rec(1, 30, 20, L"Draft", reason::RenameOldName, 0, kDir));
    j.Add(Rec(2, 30, 20, L"Final", reason::RenameNewName, 0, kDir));
    j.Add(Rec(3, 30, 20, L"Draft", reason::RenameOldName, 1, kDir));  // out-of-order old name
    j.Add(Rec(4, 50, 30, L"x.txt", reason::FileDelete));
    SetPath(j, 20, "D:\\");
    j.ReconstructFolderPaths();
    const Folder& f = j.folders[static_cast<size_t>(j.FindFolder(FileId{30, 0}))];
    CHECK(f.path == "D:\\Final");
  }

  TEST_CASE("unknown ancestors are marked, cycles terminate") {
    Journal j;
    // Folder 30 lives in 99, which is gone and never appears in the journal.
    j.Add(Rec(1, 30, 99, L"Lost", reason::FileDelete, 0, kDir));
    j.Add(Rec(2, 50, 30, L"f.txt", reason::FileDelete));
    // 60 <-> 70 point at each other (corrupt data must not hang).
    j.Add(Rec(3, 60, 70, L"A", 0, 0, kDir));
    j.Add(Rec(4, 70, 60, L"B", 0, 0, kDir));
    j.ReconstructFolderPaths();
    j.Finalize();
    const Folder& lost = j.folders[static_cast<size_t>(j.FindFolder(FileId{30, 0}))];
    CHECK(lost.path == "<?>\\Lost");
    const Folder& top = j.folders[static_cast<size_t>(j.FindFolder(FileId{99, 0}))];
    CHECK(top.source == PathSource::Unknown);
    CHECK(top.path.empty());
    // The cyclic pair ends with some finite path containing the marker.
    const Folder& a = j.folders[static_cast<size_t>(j.FindFolder(FileId{70, 0}))];
    CHECK(a.path.find("<?>") != std::string::npos);
  }

  TEST_CASE("finalize: counts, time range and name ranks") {
    Journal j;
    j.Add(Rec(1, 10, kRoot, L"beta", 0, 5));
    j.Add(Rec(2, 11, kRoot, L"Alpha", 0, 1));
    j.Add(Rec(3, 12, kRoot, L"alpha", 0, 9));
    j.Finalize();
    CHECK(j.info.oldestTime == testutil::kBase + 1 * testutil::kMinute);
    CHECK(j.info.newestTime == testutil::kBase + 9 * testutil::kMinute);
    CHECK(j.folders[0].records == 3);
    CHECK(j.nameRank[1] == j.nameRank[2]);  // case-insensitive tie
    CHECK(j.nameRank[1] < j.nameRank[0]);
  }

  TEST_CASE("history of one file is in USN order") {
    Journal j;
    j.Add(Rec(5, 10, kRoot, L"a", 0));
    j.Add(Rec(6, 11, kRoot, L"b", 0));
    j.Add(Rec(9, 10, kRoot, L"a2", 0));
    const auto h = j.HistoryOf(j.records[0].file);
    REQUIRE(h.size() == 2);
    CHECK(j.records[h[0]].usn == 5);
    CHECK(j.records[h[1]].usn == 9);
  }
}

TEST_SUITE("folder tree") {
  TEST_CASE("paths become nested nodes with totals") {
    Journal j;
    j.Add(Rec(1, 10, 1, L"a", 0));  // C:\Users\me
    j.Add(Rec(2, 11, 1, L"b", 0));
    j.Add(Rec(3, 12, 2, L"c", 0));  // C:\Users
    j.Add(Rec(4, 13, 3, L"d", 0));  // drive root
    j.Add(Rec(5, 14, 4, L"e", 0));  // unknown
    SetPath(j, 1, "C:\\Users\\me");
    SetPath(j, 2, "C:\\Users");
    SetPath(j, 3, "C:\\");
    j.Finalize();
    const auto t = BuildFolderTree(j);
    REQUIRE(t[0].children.size() == 2);
    const TreeNode& drive = t[t[0].children[0]];
    CHECK(drive.name == "C:\\");
    CHECK(drive.path == "C:\\");
    CHECK(drive.own == 1);
    CHECK(drive.total == 4);
    REQUIRE(drive.children.size() == 1);
    const TreeNode& users = t[drive.children[0]];
    CHECK(users.name == "Users");
    CHECK(users.path == "C:\\Users");
    CHECK(users.total == 3);
    const TreeNode& me = t[users.children[0]];
    CHECK(me.path == "C:\\Users\\me");
    CHECK(me.own == 2);
    const TreeNode& unknown = t[t[0].children[1]];  // unknown bucket sorts last
    CHECK(unknown.unknownGroup);
    CHECK(unknown.total == 1);
    CHECK(t[0].total == 5);
  }

  TEST_CASE("case differences map to one node") {
    Journal j;
    j.Add(Rec(1, 10, 1, L"a", 0));
    j.Add(Rec(2, 11, 2, L"b", 0));
    SetPath(j, 1, "C:\\Data");
    SetPath(j, 2, "c:\\DATA\\x");
    j.Finalize();
    const auto t = BuildFolderTree(j);
    REQUIRE(t[0].children.size() == 1);
    const TreeNode& drive = t[t[0].children[0]];
    REQUIRE(drive.children.size() == 1);
    CHECK(t[drive.children[0]].total == 2);
  }
}
