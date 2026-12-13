#include "core/journal.h"

#include <algorithm>
#include <limits>
#include <numeric>

#include "core/text.h"

namespace usnlens {

void Journal::Reserve(size_t n) {
  records.reserve(n);
  names.reserve(n * 20);
  namesLower.reserve(n * 20);
}

void Journal::Add(const RawRecord& raw) {
  Record r;
  r.usn = raw.usn;
  r.time = raw.timestamp;
  r.reason = raw.reason;
  r.attributes = raw.attributes;
  r.sourceInfo = raw.sourceInfo;
  r.categories = static_cast<uint8_t>(CategoriesOf(raw.reason));
  r.primary = PrimaryOf(raw.reason);

  // NTFS names are at most 255 UTF-16 units => at most 765 UTF-8 bytes, fits in uint16_t.
  const std::string name = ToUtf8(raw.name);
  const std::string lower = LowerUtf8(name);
  r.nameOff = static_cast<uint32_t>(names.size());
  r.nameLen = static_cast<uint16_t>(std::min<size_t>(name.size(), 0xFFFF));
  names.append(name, 0, r.nameLen);
  r.lowerOff = static_cast<uint32_t>(namesLower.size());
  r.lowerLen = static_cast<uint16_t>(std::min<size_t>(lower.size(), 0xFFFF));
  namesLower.append(lower, 0, r.lowerLen);

  auto [fit, fnew] = folderIndex_.try_emplace(raw.parent, static_cast<uint32_t>(folders.size()));
  if (fnew) folders.push_back(Folder{raw.parent, {}, {}, PathSource::Unknown, 0});
  r.folder = fit->second;

  auto [eit, enew] = fileIndex_.try_emplace(raw.file, static_cast<uint32_t>(files.size()));
  if (enew) {
    FileEntry e;
    e.id = raw.file;
    e.isDirectory = (raw.attributes & kAttrDirectory) != 0;
    files.push_back(e);
  }
  r.file = eit->second;
  records.push_back(r);
}

std::string Journal::FullPath(const Record& r) const {
  return JoinPath(folders[r.folder].path, Name(r));
}

int64_t Journal::FindFolder(const FileId& id) const {
  auto it = folderIndex_.find(id);
  return it == folderIndex_.end() ? -1 : static_cast<int64_t>(it->second);
}

int64_t Journal::FindFile(const FileId& id) const {
  auto it = fileIndex_.find(id);
  return it == fileIndex_.end() ? -1 : static_cast<int64_t>(it->second);
}

size_t Journal::ReconstructFolderPaths() {
  // Last known (name, parent) of every file, taken from its newest record. A "rename: old name"
  // record describes where it used to be, so a later record wins over it.
  std::vector<int64_t> latest(files.size(), -1);
  for (size_t i = 0; i < records.size(); ++i) {
    const Record& r = records[i];
    int64_t& slot = latest[r.file];
    if (slot < 0) {
      slot = static_cast<int64_t>(i);
      continue;
    }
    const Record& cur = records[static_cast<size_t>(slot)];
    const bool curOld = (cur.reason & reason::RenameOldName) != 0;
    const bool newOld = (r.reason & reason::RenameOldName) != 0;
    if ((curOld && !newOld) || (curOld == newOld && r.usn > cur.usn))
      slot = static_cast<int64_t>(i);
  }

  enum : uint8_t { kTodo, kBusy, kDone };
  std::vector<uint8_t> state(folders.size(), kTodo);
  for (size_t i = 0; i < folders.size(); ++i)
    if (folders[i].source != PathSource::Unknown) state[i] = kDone;

  size_t rebuilt = 0;
  // Iterative walk up the parent chain, memoised in `folders`.
  auto pathOf = [&](auto& self, uint32_t folder, int depth) -> std::string {
    if (state[folder] == kDone)
      return folders[folder].source == PathSource::Unknown ? std::string("<?>") : folders[folder].path;
    if (state[folder] == kBusy || depth > 128) return "<?>";  // cycle or absurd depth
    const int64_t fileIdx = FindFile(folders[folder].id);
    if (fileIdx < 0 || latest[static_cast<size_t>(fileIdx)] < 0) return "<?>";
    state[folder] = kBusy;
    const Record& r = records[static_cast<size_t>(latest[static_cast<size_t>(fileIdx)])];
    std::string parent = self(self, r.folder, depth + 1);
    std::string path = JoinPath(parent, Name(r));
    folders[folder].path = path;
    folders[folder].source = PathSource::Reconstructed;
    state[folder] = kDone;
    ++rebuilt;
    return path;
  };
  for (uint32_t i = 0; i < folders.size(); ++i) {
    if (state[i] == kTodo) {
      (void)pathOf(pathOf, i, 0);
      if (state[i] != kDone) state[i] = kDone;  // stays Unknown, but don't retry
    }
  }
  return rebuilt;
}

void Journal::Finalize() {
  for (auto& f : folders) {
    f.pathLower = LowerUtf8(f.path);
    f.records = 0;
  }
  for (auto& f : files) f.records = 0;
  info.oldestTime = std::numeric_limits<int64_t>::max();
  info.newestTime = 0;
  for (const auto& r : records) {
    ++folders[r.folder].records;
    ++files[r.file].records;
    if (r.time > 0) {
      info.oldestTime = std::min(info.oldestTime, r.time);
      info.newestTime = std::max(info.newestTime, r.time);
    }
  }
  if (info.newestTime == 0) info.oldestTime = 0;

  // Rank by name: lets every later sort compare integers instead of strings.
  std::vector<uint32_t> order(records.size());
  std::iota(order.begin(), order.end(), 0u);
  std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
    return NameLower(records[a]) < NameLower(records[b]);
  });
  nameRank.assign(records.size(), 0);
  for (size_t i = 0, rank = 0; i < order.size(); ++i) {
    if (i > 0 && NameLower(records[order[i]]) != NameLower(records[order[i - 1]])) rank = i;
    nameRank[order[i]] = static_cast<uint32_t>(rank);
  }

  std::vector<uint32_t> forder(folders.size());
  std::iota(forder.begin(), forder.end(), 0u);
  std::sort(forder.begin(), forder.end(), [&](uint32_t a, uint32_t b) {
    return folders[a].pathLower < folders[b].pathLower;
  });
  folderRank.assign(folders.size(), 0);
  for (size_t i = 0, rank = 0; i < forder.size(); ++i) {
    if (i > 0 && folders[forder[i]].pathLower != folders[forder[i - 1]].pathLower) rank = i;
    folderRank[forder[i]] = static_cast<uint32_t>(rank);
  }
}

void Journal::RebuildIndex() {
  folderIndex_.clear();
  fileIndex_.clear();
  for (uint32_t i = 0; i < folders.size(); ++i) folderIndex_.emplace(folders[i].id, i);
  for (uint32_t i = 0; i < files.size(); ++i) fileIndex_.emplace(files[i].id, i);
}

std::vector<uint32_t> Journal::HistoryOf(uint32_t fileIndex) const {
  std::vector<uint32_t> out;
  for (uint32_t i = 0; i < records.size(); ++i)
    if (records[i].file == fileIndex) out.push_back(i);
  std::sort(out.begin(), out.end(),
            [&](uint32_t a, uint32_t b) { return records[a].usn < records[b].usn; });
  return out;
}

}  // namespace usnlens
