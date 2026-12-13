// In-memory model of one scan: every journal record plus the folders and files it mentions.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/reasons.h"
#include "core/usn_parse.h"

namespace usnlens {

enum class PathSource : uint8_t {
  Unknown,        // folder is gone and the journal does not say where it was
  Resolved,       // asked the file system: this is where the folder is now
  Reconstructed,  // folder is gone; path rebuilt from the journal's own records
};

enum class LiveState : uint8_t { Unknown, Exists, Gone };

struct Record {
  int64_t usn = 0;
  int64_t time = 0;  // FILETIME UTC
  uint32_t reason = 0;
  uint32_t attributes = 0;
  uint32_t nameOff = 0, lowerOff = 0;  // into Journal::names / namesLower
  uint16_t nameLen = 0, lowerLen = 0;
  uint32_t folder = 0;  // index into Journal::folders (the parent directory)
  uint32_t file = 0;    // index into Journal::files
  uint8_t categories = 0;
  Primary primary = Primary::Closed;
  uint32_t sourceInfo = 0;

  bool IsDirectory() const { return (attributes & kAttrDirectory) != 0; }
};

struct Folder {
  FileId id;
  std::string path;       // display path, e.g. "C:\Users\me\Downloads" (empty when Unknown)
  std::string pathLower;  // for case-insensitive search and sorting
  PathSource source = PathSource::Unknown;
  uint32_t records = 0;   // records whose parent is this folder
};

struct FileEntry {
  FileId id;
  LiveState state = LiveState::Unknown;
  int64_t size = -1;  // current size in bytes when it still exists, else -1
  bool isDirectory = false;
  uint32_t records = 0;
};

struct JournalInfo {
  std::wstring volume;  // "C:\"
  std::string fileSystem;
  uint64_t journalId = 0;
  int64_t firstUsn = 0;
  int64_t nextUsn = 0;
  int64_t lowestValidUsn = 0;
  uint64_t maximumSize = 0;
  uint64_t allocationDelta = 0;
  int64_t oldestTime = 0;
  int64_t newestTime = 0;
};

class Journal {
 public:
  JournalInfo info;
  std::vector<Record> records;
  std::vector<Folder> folders;
  std::vector<FileEntry> files;
  std::string names;       // all record names, UTF-8, back to back
  std::string namesLower;
  std::vector<uint32_t> nameRank;    // per record: position when sorted by name
  std::vector<uint32_t> folderRank;  // per folder: position when sorted by path

  void Reserve(size_t n);
  void Add(const RawRecord& raw);

  std::string_view Name(const Record& r) const { return {names.data() + r.nameOff, r.nameLen}; }
  std::string_view NameLower(const Record& r) const {
    return {namesLower.data() + r.lowerOff, r.lowerLen};
  }
  const Folder& FolderOf(const Record& r) const { return folders[r.folder]; }
  const FileEntry& FileOf(const Record& r) const { return files[r.file]; }
  // Folder path + name; empty folder path when the folder is unknown.
  std::string FullPath(const Record& r) const;

  // Index lookups; -1 when the id was never seen.
  int64_t FindFolder(const FileId& id) const;
  int64_t FindFile(const FileId& id) const;

  // For folders still Unknown after asking the file system: rebuild their path from
  // the journal's own rename/delete records of that folder (and its parents).
  size_t ReconstructFolderPaths();

  // Lowercase paths, ranks, counters, oldest/newest time. Call once after loading.
  void Finalize();

  // Every record about the same file (same file reference), oldest first.
  std::vector<uint32_t> HistoryOf(uint32_t fileIndex) const;

  // Rebuilds the id -> index maps (after loading a saved scan).
  void RebuildIndex();

 private:
  std::unordered_map<FileId, uint32_t, FileIdHash> folderIndex_;
  std::unordered_map<FileId, uint32_t, FileIdHash> fileIndex_;
};

}  // namespace usnlens
