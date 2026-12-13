// Reading the USN change journal of a volume (Win32). Strictly read-only: the volume is
// opened with GENERIC_READ, only FSCTL_QUERY_USN_JOURNAL / FSCTL_READ_USN_JOURNAL are sent,
// and files are opened by ID with FILE_READ_ATTRIBUTES only, to learn their path and size.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/journal.h"

namespace usnlens {

struct VolumeEntry {
  std::wstring root;  // "C:\"
  std::string label;
  std::string fileSystem;  // "NTFS", "ReFS", "FAT32", ...
  uint64_t totalBytes = 0;
  uint64_t freeBytes = 0;
  unsigned driveType = 0;  // DRIVE_FIXED, DRIVE_REMOVABLE, ...
  bool hasJournal = false;  // NTFS or ReFS: the only file systems with a USN journal
};

std::vector<VolumeEntry> ListVolumes();
bool IsProcessElevated();
// Best effort: lets OpenFileById see files in folders the admin account cannot list.
void EnableBackupPrivilege();

enum class ScanPhase : int {
  Idle = 0,
  OpenVolume,
  QueryJournal,
  ReadRecords,
  ResolveFolders,
  CheckFiles,
  BuildIndex,
  Done,
  Failed,
  Cancelled,
};
inline constexpr int kScanSteps = 6;  // OpenVolume..BuildIndex

struct ScanProgress {
  std::atomic<int> phase{0};
  std::atomic<double> fraction{0.0};  // progress inside the current phase, 0..1
  std::atomic<uint64_t> records{0};
  std::atomic<bool> cancel{false};
};

enum class ScanError : int {
  None = 0,
  Cancelled,
  AccessDenied,      // not elevated
  OpenVolume,
  NotSupported,      // not NTFS/ReFS
  JournalNotActive,  // journal disabled on this volume
  QueryJournal,
  ReadJournal,
};

struct ScanOptions {
  bool resolveFolders = true;
  bool checkFiles = true;  // existence + current size of every file in the journal
  unsigned threads = 0;    // 0 = auto
};

struct ScanResult {
  ScanError error = ScanError::None;
  unsigned long win32Error = 0;
  std::unique_ptr<Journal> journal;
};

ScanResult ScanVolume(const std::wstring& root, ScanProgress& progress, const ScanOptions& opt = {});

// Where a file is now, looked up by its file reference (for the details panel).
struct LiveInfo {
  bool exists = false;
  bool isDirectory = false;
  int64_t size = -1;
  std::string path;
  int64_t created = 0, modified = 0;  // FILETIME
};
LiveInfo QueryLive(const std::wstring& root, const FileId& id);

}  // namespace usnlens
