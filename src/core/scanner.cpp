#include "core/scanner.h"

#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <cstring>
#include <thread>

#include "core/text.h"

namespace usnlens {

namespace {

struct Handle {
  HANDLE h = INVALID_HANDLE_VALUE;
  Handle() = default;
  explicit Handle(HANDLE v) : h(v) {}
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  ~Handle() {
    if (h != INVALID_HANDLE_VALUE && h != nullptr) CloseHandle(h);
  }
  bool ok() const { return h != INVALID_HANDLE_VALUE && h != nullptr; }
};

std::wstring DevicePath(const std::wstring& root) {
  // "C:\" -> "\\.\C:"
  std::wstring letter = root.substr(0, 2);
  return L"\\\\.\\" + letter;
}

HANDLE OpenRootDir(const std::wstring& root) {
  return CreateFileW(root.c_str(), FILE_READ_ATTRIBUTES,
                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                     OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
}

HANDLE OpenById(HANDLE hint, const FileId& id) {
  FILE_ID_DESCRIPTOR d{};
  d.dwSize = sizeof d;
  if (id.hi == 0) {
    d.Type = FileIdType;
    d.FileId.QuadPart = static_cast<LONGLONG>(id.lo);
  } else {
    d.Type = ExtendedFileIdType;
    std::memcpy(d.ExtendedFileId.Identifier, &id.lo, 8);
    std::memcpy(d.ExtendedFileId.Identifier + 8, &id.hi, 8);
  }
  // FILE_READ_ATTRIBUTES only: enough for path and size, never touches file data.
  return OpenFileById(hint, &d, FILE_READ_ATTRIBUTES,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                      FILE_FLAG_BACKUP_SEMANTICS);
}

std::string FinalPath(HANDLE h) {
  std::wstring buf(512, L'\0');
  for (int attempt = 0; attempt < 3; ++attempt) {
    const DWORD n = GetFinalPathNameByHandleW(h, buf.data(), static_cast<DWORD>(buf.size()),
                                              FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n == 0) return {};
    if (n < buf.size()) {
      buf.resize(n);
      break;
    }
    buf.assign(n + 1, L'\0');
  }
  std::wstring_view v = buf;
  if (v.starts_with(L"\\\\?\\UNC\\")) return "\\\\" + ToUtf8(v.substr(8));
  if (v.starts_with(L"\\\\?\\")) v.remove_prefix(4);
  return ToUtf8(v);
}

// Runs fn(i) for i in [0, n) on several threads; stops early on cancel.
template <typename Fn>
void ParallelFor(size_t n, unsigned threads, ScanProgress& p, Fn fn) {
  if (n == 0) return;
  if (threads == 0) threads = std::clamp(std::thread::hardware_concurrency(), 2u, 8u);
  threads = static_cast<unsigned>(std::min<size_t>(threads, n));
  std::atomic<size_t> next{0}, done{0};
  auto worker = [&] {
    for (;;) {
      if (p.cancel.load(std::memory_order_relaxed)) return;
      const size_t start = next.fetch_add(256);
      if (start >= n) return;
      const size_t end = std::min(n, start + 256);
      for (size_t i = start; i < end; ++i) fn(i);
      const size_t d = done.fetch_add(end - start) + (end - start);
      p.fraction.store(static_cast<double>(d) / static_cast<double>(n));
    }
  };
  std::vector<std::thread> pool;
  for (unsigned t = 1; t < threads; ++t) pool.emplace_back(worker);
  worker();
  for (auto& t : pool) t.join();
}

ScanResult Fail(ScanProgress& p, ScanError e, DWORD w = GetLastError()) {
  p.phase = static_cast<int>(e == ScanError::Cancelled ? ScanPhase::Cancelled : ScanPhase::Failed);
  ScanResult r;
  r.error = e;
  r.win32Error = w;
  return r;
}

}  // namespace

std::vector<VolumeEntry> ListVolumes() {
  std::vector<VolumeEntry> out;
  const DWORD mask = GetLogicalDrives();
  // Don't pop "insert a disk" dialogs for empty card readers.
  const UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
  for (int i = 0; i < 26; ++i) {
    if (!(mask & (1u << i))) continue;
    VolumeEntry v;
    v.root = std::wstring(1, static_cast<wchar_t>(L'A' + i)) + L":\\";
    v.driveType = GetDriveTypeW(v.root.c_str());
    if (v.driveType == DRIVE_NO_ROOT_DIR || v.driveType == DRIVE_UNKNOWN) continue;
    wchar_t label[MAX_PATH + 1]{}, fs[MAX_PATH + 1]{};
    if (!GetVolumeInformationW(v.root.c_str(), label, MAX_PATH, nullptr, nullptr, nullptr, fs,
                               MAX_PATH))
      continue;  // not ready (no media)
    v.label = ToUtf8(label);
    v.fileSystem = ToUtf8(fs);
    ULARGE_INTEGER freeToCaller{}, total{}, totalFree{};
    if (GetDiskFreeSpaceExW(v.root.c_str(), &freeToCaller, &total, &totalFree)) {
      v.totalBytes = total.QuadPart;
      v.freeBytes = totalFree.QuadPart;
    }
    v.hasJournal = _wcsicmp(fs, L"NTFS") == 0 || _wcsicmp(fs, L"ReFS") == 0;
    out.push_back(std::move(v));
  }
  SetErrorMode(oldMode);
  return out;
}

bool IsProcessElevated() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
  TOKEN_ELEVATION e{};
  DWORD len = 0;
  const bool ok = GetTokenInformation(token, TokenElevation, &e, sizeof e, &len) && e.TokenIsElevated;
  CloseHandle(token);
  return ok;
}

void EnableBackupPrivilege() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return;
  TOKEN_PRIVILEGES tp{};
  tp.PrivilegeCount = 1;
  if (LookupPrivilegeValueW(nullptr, SE_BACKUP_NAME, &tp.Privileges[0].Luid)) {
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(token, FALSE, &tp, sizeof tp, nullptr, nullptr);
  }
  CloseHandle(token);
}

ScanResult ScanVolume(const std::wstring& root, ScanProgress& p, const ScanOptions& opt) {
  auto setPhase = [&](ScanPhase ph) {
    p.phase = static_cast<int>(ph);
    p.fraction = 0.0;
  };
  auto journal = std::make_unique<Journal>();
  journal->info.volume = root;

  // 1. Volume handle (read-only).
  setPhase(ScanPhase::OpenVolume);
  {
    wchar_t fs[MAX_PATH + 1]{};
    if (GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, nullptr, fs, MAX_PATH)) {
      journal->info.fileSystem = ToUtf8(fs);
      if (_wcsicmp(fs, L"NTFS") != 0 && _wcsicmp(fs, L"ReFS") != 0)
        return Fail(p, ScanError::NotSupported, 0);
    }
  }
  Handle volume(CreateFileW(DevicePath(root).c_str(), GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
  if (!volume.ok()) {
    const DWORD e = GetLastError();
    return Fail(p, e == ERROR_ACCESS_DENIED ? ScanError::AccessDenied : ScanError::OpenVolume, e);
  }

  // 2. Current journal state.
  setPhase(ScanPhase::QueryJournal);
  USN_JOURNAL_DATA_V0 jd{};
  DWORD bytes = 0;
  if (!DeviceIoControl(volume.h, FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &jd, sizeof jd, &bytes,
                       nullptr)) {
    const DWORD e = GetLastError();
    if (e == ERROR_JOURNAL_NOT_ACTIVE || e == ERROR_JOURNAL_DELETE_IN_PROGRESS)
      return Fail(p, ScanError::JournalNotActive, e);
    if (e == ERROR_ACCESS_DENIED) return Fail(p, ScanError::AccessDenied, e);
    return Fail(p, ScanError::QueryJournal, e);
  }
  journal->info.journalId = jd.UsnJournalID;
  journal->info.firstUsn = jd.FirstUsn;
  journal->info.nextUsn = jd.NextUsn;
  journal->info.lowestValidUsn = jd.LowestValidUsn;
  journal->info.maximumSize = jd.MaximumSize;
  journal->info.allocationDelta = jd.AllocationDelta;

  // 3. Every record from the oldest to the state we just saw.
  setPhase(ScanPhase::ReadRecords);
  {
    const int64_t first = jd.FirstUsn;
    const int64_t stop = jd.NextUsn;
    const double span = static_cast<double>(std::max<int64_t>(1, stop - first));
    journal->Reserve(static_cast<size_t>((stop - first) / 96));
    READ_USN_JOURNAL_DATA_V1 rd{};
    rd.StartUsn = first;
    rd.ReasonMask = 0xFFFFFFFF;
    rd.ReturnOnlyOnClose = FALSE;
    rd.Timeout = 0;
    rd.BytesToWaitFor = 0;
    rd.UsnJournalID = jd.UsnJournalID;
    rd.MinMajorVersion = 2;
    rd.MaxMajorVersion = 3;
    std::vector<uint8_t> buf(1 << 20);
    std::vector<RawRecord> batch;
    int restarts = 0;
    while (rd.StartUsn < stop) {
      if (p.cancel) return Fail(p, ScanError::Cancelled, 0);
      if (!DeviceIoControl(volume.h, FSCTL_READ_USN_JOURNAL, &rd, sizeof rd, buf.data(),
                           static_cast<DWORD>(buf.size()), &bytes, nullptr)) {
        const DWORD e = GetLastError();
        if (e == ERROR_HANDLE_EOF) break;
        if (e == ERROR_JOURNAL_ENTRY_DELETED && restarts++ < 8) {
          // The oldest records were recycled while we read; continue from the new oldest one.
          USN_JOURNAL_DATA_V0 now{};
          if (!DeviceIoControl(volume.h, FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &now, sizeof now,
                               &bytes, nullptr) ||
              now.UsnJournalID != jd.UsnJournalID)
            return Fail(p, ScanError::ReadJournal, e);
          rd.StartUsn = std::max(rd.StartUsn, now.FirstUsn);
          continue;
        }
        return Fail(p, ScanError::ReadJournal, e);
      }
      batch.clear();
      const auto res = ParseReadBuffer({buf.data(), bytes}, batch, stop);
      for (const auto& r : batch) journal->Add(r);
      p.records = journal->records.size();
      if (!res.valid || bytes <= sizeof(int64_t) || res.reachedStop || res.nextUsn <= rd.StartUsn)
        break;
      rd.StartUsn = res.nextUsn;
      p.fraction = std::clamp(static_cast<double>(rd.StartUsn - first) / span, 0.0, 1.0);
    }
  }

  Handle rootDir(OpenRootDir(root));

  // 4. Where is each parent folder now? (one OpenFileById per distinct folder)
  setPhase(ScanPhase::ResolveFolders);
  if (opt.resolveFolders && rootDir.ok()) {
    auto& folders = journal->folders;
    ParallelFor(folders.size(), opt.threads, p, [&](size_t i) {
      Handle h(OpenById(rootDir.h, folders[i].id));
      if (!h.ok()) return;
      std::string path = FinalPath(h.h);
      if (!path.empty()) {
        folders[i].path = std::move(path);
        folders[i].source = PathSource::Resolved;
      }
    });
    if (p.cancel) return Fail(p, ScanError::Cancelled, 0);
  }
  journal->ReconstructFolderPaths();

  // 5. Does each file still exist, and how big is it now?
  setPhase(ScanPhase::CheckFiles);
  if (opt.checkFiles && rootDir.ok()) {
    auto& files = journal->files;
    ParallelFor(files.size(), opt.threads, p, [&](size_t i) {
      Handle h(OpenById(rootDir.h, files[i].id));
      if (!h.ok()) {
        const DWORD e = GetLastError();
        // Only "not found" style errors mean gone; access problems leave the state unknown.
        if (e == ERROR_INVALID_PARAMETER || e == ERROR_FILE_NOT_FOUND ||
            e == ERROR_PATH_NOT_FOUND || e == ERROR_DELETE_PENDING || e == ERROR_NOT_FOUND)
          files[i].state = LiveState::Gone;
        return;
      }
      files[i].state = LiveState::Exists;
      FILE_STANDARD_INFO si{};
      if (GetFileInformationByHandleEx(h.h, FileStandardInfo, &si, sizeof si)) {
        files[i].isDirectory = si.Directory != FALSE;
        if (si.DeletePending) files[i].state = LiveState::Gone;
        if (!si.Directory) files[i].size = si.EndOfFile.QuadPart;
      }
    });
    if (p.cancel) return Fail(p, ScanError::Cancelled, 0);
  }

  // 6. Search/sort helpers.
  setPhase(ScanPhase::BuildIndex);
  journal->Finalize();
  p.fraction = 1.0;
  p.phase = static_cast<int>(ScanPhase::Done);
  ScanResult ok;
  ok.journal = std::move(journal);
  return ok;
}

LiveInfo QueryLive(const std::wstring& root, const FileId& id) {
  LiveInfo info;
  Handle rootDir(OpenRootDir(root));
  if (!rootDir.ok()) return info;
  Handle h(OpenById(rootDir.h, id));
  if (!h.ok()) return info;
  info.exists = true;
  info.path = FinalPath(h.h);
  FILE_STANDARD_INFO si{};
  if (GetFileInformationByHandleEx(h.h, FileStandardInfo, &si, sizeof si)) {
    info.isDirectory = si.Directory != FALSE;
    if (!si.Directory) info.size = si.EndOfFile.QuadPart;
    if (si.DeletePending) info.exists = false;
  }
  FILE_BASIC_INFO bi{};
  if (GetFileInformationByHandleEx(h.h, FileBasicInfo, &bi, sizeof bi)) {
    info.created = bi.CreationTime.QuadPart;
    info.modified = bi.LastWriteTime.QuadPart;
  }
  return info;
}

}  // namespace usnlens
