// usnlens-cli: the same engine as the GUI, for scripts and quick checks.
//
//   usnlens-cli C: [--only created,deleted,renamed,modified,metadata,other]
//                  [--search "words"] [--from "YYYY-MM-DD[ HH:MM]"] [--to ...]
//                  [--gone | --exists] [--files | --folders] [--close-only]
//                  [--sort time|-time|name|-name|folder|event|size|usn ...] [--limit N]
//                  [--csv out.csv] [--no-check]
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "core/csv.h"
#include "core/query.h"
#include "core/scanner.h"
#include "core/snapshot.h"
#include "core/text.h"
#include "core/timefmt.h"

using namespace usnlens;

namespace {

void Usage() {
  std::puts(
      "usage: usnlens-cli <drive | scan.usnlens> [options]\n"
      "  --only LIST     event types: created,deleted,renamed,modified,metadata,other\n"
      "  --search TEXT   words that must appear in the name or folder\n"
      "  --from TIME     local time, YYYY-MM-DD[ HH:MM[:SS]]\n"
      "  --to TIME       local time (a bare date means the end of that day)\n"
      "  --gone          only files that no longer exist   --exists  only files that still exist\n"
      "  --files | --folders\n"
      "  --close-only    only the final record of each change\n"
      "  --sort KEY      time,name,folder,event,size,usn,type; prefix '-' for descending\n"
      "  --limit N       print at most N rows (default 20; 0 = all)\n"
      "  --csv FILE      write the matching rows as CSV\n"
      "  --no-check      skip checking whether files still exist (faster)\n"
      "  --save FILE     save the whole scan as a .usnlens file (open it in UsnLens later)\n"
      "Read-only: nothing on the volume is changed. Needs an elevated (administrator) prompt.");
}

const char* ErrorText(ScanError e) {
  switch (e) {
    case ScanError::AccessDenied: return "access denied - run from an administrator prompt";
    case ScanError::OpenVolume: return "could not open the volume";
    case ScanError::NotSupported: return "this file system has no USN journal (NTFS/ReFS only)";
    case ScanError::JournalNotActive: return "the change journal is turned off on this volume";
    case ScanError::QueryJournal: return "could not query the journal";
    case ScanError::ReadJournal: return "could not read the journal";
    case ScanError::Cancelled: return "cancelled";
    default: return "ok";
  }
}

bool ParseSortKey(std::string s, SortKey& k) {
  k.ascending = true;
  if (!s.empty() && s[0] == '-') {
    k.ascending = false;
    s.erase(0, 1);
  }
  static const std::pair<const char*, Column> map[] = {
      {"time", Column::Time},   {"event", Column::Event}, {"name", Column::Name},
      {"folder", Column::Folder}, {"size", Column::Size}, {"usn", Column::Usn},
      {"type", Column::Type}};
  for (auto& [n, c] : map)
    if (s == n) {
      k.column = c;
      return true;
    }
  return false;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  if (argc < 2) {
    Usage();
    return 2;
  }
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.push_back(ToUtf8(argv[i]));

  std::wstring root = ToWide(args[0]);
  if (root.size() == 1) root += L":";
  if (root.size() == 2) root += L"\\";

  Filter f;
  std::vector<SortKey> sort;
  size_t limit = 20;
  std::wstring csvPath, savePath;
  ScanOptions opt;
  for (size_t i = 1; i < args.size(); ++i) {
    const std::string& a = args[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= args.size()) {
        std::fprintf(stderr, "missing value after %s\n", a.c_str());
        std::exit(2);
      }
      return args[++i];
    };
    if (a == "--only") {
      f.categories = 0;
      const std::string list = next() + ",";
      size_t s = 0;
      for (size_t c = list.find(','); c != std::string::npos; s = c + 1, c = list.find(',', s)) {
        const std::string w = list.substr(s, c - s);
        static const std::pair<const char*, Category> cats[] = {
            {"created", Category::Created},   {"deleted", Category::Deleted},
            {"renamed", Category::Renamed},   {"modified", Category::Modified},
            {"metadata", Category::Metadata}, {"other", Category::Other}};
        bool found = false;
        for (auto& [n, cat] : cats)
          if (w == n) {
            f.categories |= CategoryBit(cat);
            found = true;
          }
        if (!found) {
          std::fprintf(stderr, "unknown event type '%s'\n", w.c_str());
          return 2;
        }
      }
    } else if (a == "--search") {
      f.text = next();
    } else if (a == "--from" || a == "--to") {
      const std::string v = next();
      auto t = ParseLocal(v);
      if (!t) {
        std::fprintf(stderr, "bad time '%s' (use YYYY-MM-DD or YYYY-MM-DD HH:MM)\n", v.c_str());
        return 2;
      }
      if (a == "--from")
        f.from = t->filetime;
      else
        f.to = t->filetime + (t->dateOnly ? kTicksPerDay - 1 : kTicksPerSecond - 1);
    } else if (a == "--gone") {
      f.live = LiveFilter::NoLongerExists;
    } else if (a == "--exists") {
      f.live = LiveFilter::StillExists;
    } else if (a == "--files") {
      f.type = TypeFilter::FilesOnly;
    } else if (a == "--folders") {
      f.type = TypeFilter::FoldersOnly;
    } else if (a == "--close-only") {
      f.closeOnly = true;
    } else if (a == "--sort") {
      SortKey k;
      if (!ParseSortKey(next(), k)) {
        std::fprintf(stderr, "unknown sort key\n");
        return 2;
      }
      sort.push_back(k);
    } else if (a == "--limit") {
      limit = std::stoul(next());
    } else if (a == "--csv") {
      csvPath = ToWide(next());
    } else if (a == "--save") {
      savePath = ToWide(next());
    } else if (a == "--no-check") {
      opt.checkFiles = false;
    } else if (a == "-h" || a == "--help") {
      Usage();
      return 0;
    } else {
      std::fprintf(stderr, "unknown option %s\n", a.c_str());
      return 2;
    }
  }
  if (sort.empty()) sort.push_back({Column::Time, true});

  const DWORD t0 = GetTickCount();
  std::unique_ptr<Journal> journal;
  if (args[0].size() > 8 && LowerUtf8(args[0]).ends_with(".usnlens")) {
    std::string err;
    journal = LoadSnapshotFile(ToWide(args[0]), &err);
    if (!journal) {
      std::fprintf(stderr, "error: %s\n", err.c_str());
      return 1;
    }
    root = journal->info.volume;
  } else {
    EnableBackupPrivilege();
    ScanProgress progress;
    ScanResult res = ScanVolume(root, progress, opt);
    if (res.error != ScanError::None) {
      std::fprintf(stderr, "error: %s (Win32 error %lu)\n", ErrorText(res.error), res.win32Error);
      return 1;
    }
    journal = std::move(res.journal);
  }
  const Journal& j = *journal;
  const DWORD t1 = GetTickCount();
  if (!savePath.empty()) {
    std::string err;
    if (!SaveSnapshotFile(savePath, j, &err)) {
      std::fprintf(stderr, "save: %s\n", err.c_str());
      return 1;
    }
    std::printf("saved the scan to %s\n", ToUtf8(savePath).c_str());
  }

  size_t resolved = 0, rebuilt = 0, gone = 0;
  for (auto& fo : j.folders) {
    resolved += fo.source == PathSource::Resolved;
    rebuilt += fo.source == PathSource::Reconstructed;
  }
  for (auto& fi : j.files) gone += fi.state == LiveState::Gone;
  std::printf("volume %s  journal 0x%llX  records %s  files %s (%s gone)  folders %s (%s located, %s rebuilt)\n",
              ToUtf8(root).c_str(), static_cast<unsigned long long>(j.info.journalId),
              FormatCount(j.records.size()).c_str(), FormatCount(j.files.size()).c_str(),
              FormatCount(gone).c_str(), FormatCount(j.folders.size()).c_str(),
              FormatCount(resolved).c_str(), FormatCount(rebuilt).c_str());
  std::printf("oldest %s  newest %s  scan %lu ms\n", FormatLocal(j.info.oldestTime).c_str(),
              FormatLocal(j.info.newestTime).c_str(), t1 - t0);

  const QueryResult q = RunQuery(j, f, sort);
  std::printf("matching %s  [created %u, deleted %u, renamed %u, modified %u, metadata %u, other %u]  query %lu ms\n",
              FormatCount(q.rows.size()).c_str(), q.categoryCounts[0], q.categoryCounts[1],
              q.categoryCounts[2], q.categoryCounts[3], q.categoryCounts[4], q.categoryCounts[5],
              GetTickCount() - t1);

  const size_t n = limit == 0 ? q.rows.size() : std::min(limit, q.rows.size());
  for (size_t i = 0; i < n; ++i) {
    const Record& r = j.records[q.rows[i]];
    const Folder& fo = j.folders[r.folder];
    std::string where = fo.source == PathSource::Unknown ? "<unknown folder " + HexId(fo.id.lo) + ">"
                                                         : fo.path;
    std::printf("%s  %-28s  %s\\%s\n", FormatLocal(r.time).c_str(),
                ReasonsToString(r.reason).substr(0, 28).c_str(), where.c_str(),
                std::string(j.Name(r)).c_str());
  }
  if (!csvPath.empty()) {
    std::string err;
    if (!WriteCsvFile(csvPath, j, q.rows, {}, &err)) {
      std::fprintf(stderr, "csv: %s\n", err.c_str());
      return 1;
    }
    std::printf("wrote %s rows to %s\n", FormatCount(q.rows.size()).c_str(), ToUtf8(csvPath).c_str());
  }
  return 0;
}
