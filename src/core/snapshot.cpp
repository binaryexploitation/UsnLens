#include "core/snapshot.h"

#include <algorithm>
#include <cstring>
#include <fstream>

#include "core/text.h"

namespace usnlens {

namespace {

constexpr char kMagic[8] = {'U', 'S', 'N', 'L', 'E', 'N', 'S', '1'};
constexpr uint32_t kVersion = 1;
// Upper bounds that keep a hostile file from making us allocate absurd amounts of memory.
constexpr uint64_t kMaxRecords = 200'000'000;
constexpr uint64_t kMaxString = 1ull << 34;  // 16 GiB

class Writer {
 public:
  explicit Writer(std::ostream& o) : o_(o) {}
  template <typename T>
  void Pod(T v) {
    o_.write(reinterpret_cast<const char*>(&v), sizeof v);
  }
  void Str(std::string_view s) {
    Pod<uint64_t>(s.size());
    o_.write(s.data(), static_cast<std::streamsize>(s.size()));
  }
  void Id(const FileId& id) {
    Pod(id.lo);
    Pod(id.hi);
  }

 private:
  std::ostream& o_;
};

class Reader {
 public:
  explicit Reader(std::istream& i) : i_(i) {}
  template <typename T>
  bool Pod(T& v) {
    i_.read(reinterpret_cast<char*>(&v), sizeof v);
    return ok_ = ok_ && i_.gcount() == static_cast<std::streamsize>(sizeof v);
  }
  bool Str(std::string& s, uint64_t max = kMaxString) {
    uint64_t n = 0;
    if (!Pod(n) || n > max) return ok_ = false;
    // Read in chunks so a lying length fails at end-of-file instead of allocating first.
    s.clear();
    char buf[64 * 1024];
    while (n > 0) {
      const auto chunk = static_cast<std::streamsize>(std::min<uint64_t>(n, sizeof buf));
      i_.read(buf, chunk);
      if (i_.gcount() != chunk) return ok_ = false;
      s.append(buf, static_cast<size_t>(chunk));
      n -= static_cast<uint64_t>(chunk);
    }
    return ok_;
  }
  bool Id(FileId& id) { return Pod(id.lo) && Pod(id.hi); }
  bool ok() const { return ok_; }

 private:
  std::istream& i_;
  bool ok_ = true;
};

}  // namespace

bool SaveSnapshot(std::ostream& out, const Journal& j) {
  Writer w(out);
  out.write(kMagic, sizeof kMagic);
  w.Pod(kVersion);
  w.Str(ToUtf8(j.info.volume));
  w.Str(j.info.fileSystem);
  w.Pod(j.info.journalId);
  w.Pod(j.info.firstUsn);
  w.Pod(j.info.nextUsn);
  w.Pod(j.info.lowestValidUsn);
  w.Pod(j.info.maximumSize);
  w.Pod(j.info.allocationDelta);

  w.Pod<uint64_t>(j.folders.size());
  for (const Folder& f : j.folders) {
    w.Id(f.id);
    w.Pod(static_cast<uint8_t>(f.source));
    w.Str(f.path);
  }
  w.Pod<uint64_t>(j.files.size());
  for (const FileEntry& f : j.files) {
    w.Id(f.id);
    w.Pod(static_cast<uint8_t>(f.state));
    w.Pod(f.size);
    w.Pod(static_cast<uint8_t>(f.isDirectory));
  }
  w.Str(j.names);
  w.Pod<uint64_t>(j.records.size());
  for (const Record& r : j.records) {
    w.Pod(r.usn);
    w.Pod(r.time);
    w.Pod(r.reason);
    w.Pod(r.attributes);
    w.Pod(r.sourceInfo);
    w.Pod(r.nameOff);
    w.Pod(r.nameLen);
    w.Pod(r.folder);
    w.Pod(r.file);
  }
  return static_cast<bool>(out);
}

std::unique_ptr<Journal> LoadSnapshot(std::istream& in, std::string* error) {
  auto fail = [&](const char* why) -> std::unique_ptr<Journal> {
    if (error) *error = why;
    return nullptr;
  };
  char magic[8] = {};
  in.read(magic, sizeof magic);
  if (in.gcount() != sizeof magic || std::memcmp(magic, kMagic, sizeof magic) != 0)
    return fail("not a UsnLens scan file");
  Reader r(in);
  uint32_t version = 0;
  if (!r.Pod(version) || version != kVersion) return fail("unsupported scan file version");

  auto j = std::make_unique<Journal>();
  std::string volume;
  r.Str(volume, 4096);
  r.Str(j->info.fileSystem, 256);
  j->info.volume = ToWide(volume);
  r.Pod(j->info.journalId);
  r.Pod(j->info.firstUsn);
  r.Pod(j->info.nextUsn);
  r.Pod(j->info.lowestValidUsn);
  r.Pod(j->info.maximumSize);
  r.Pod(j->info.allocationDelta);

  uint64_t n = 0;
  if (!r.Pod(n) || n > kMaxRecords) return fail("damaged scan file (folders)");
  for (uint64_t i = 0; i < n && r.ok(); ++i) {
    Folder f;
    uint8_t src = 0;
    r.Id(f.id);
    r.Pod(src);
    r.Str(f.path, 1 << 20);
    if (src > static_cast<uint8_t>(PathSource::Reconstructed)) return fail("damaged scan file (folder)");
    f.source = static_cast<PathSource>(src);
    j->folders.push_back(std::move(f));
  }
  if (!r.Pod(n) || n > kMaxRecords) return fail("damaged scan file (files)");
  for (uint64_t i = 0; i < n && r.ok(); ++i) {
    FileEntry f;
    uint8_t state = 0, dir = 0;
    r.Id(f.id);
    r.Pod(state);
    r.Pod(f.size);
    r.Pod(dir);
    if (state > static_cast<uint8_t>(LiveState::Gone)) return fail("damaged scan file (file)");
    f.state = static_cast<LiveState>(state);
    f.isDirectory = dir != 0;
    j->files.push_back(f);
  }
  if (!r.Str(j->names)) return fail("damaged scan file (names)");
  if (!r.Pod(n) || n > kMaxRecords) return fail("damaged scan file (records)");
  j->records.reserve(static_cast<size_t>(std::min<uint64_t>(n, 1'000'000)));
  for (uint64_t i = 0; i < n && r.ok(); ++i) {
    Record rec;
    r.Pod(rec.usn);
    r.Pod(rec.time);
    r.Pod(rec.reason);
    r.Pod(rec.attributes);
    r.Pod(rec.sourceInfo);
    r.Pod(rec.nameOff);
    r.Pod(rec.nameLen);
    r.Pod(rec.folder);
    r.Pod(rec.file);
    if (!r.ok()) break;
    // Every index and offset must point inside the data we actually have.
    if (rec.folder >= j->folders.size() || rec.file >= j->files.size() ||
        static_cast<uint64_t>(rec.nameOff) + rec.nameLen > j->names.size())
      return fail("damaged scan file (record points outside the data)");
    rec.categories = static_cast<uint8_t>(CategoriesOf(rec.reason));
    rec.primary = PrimaryOf(rec.reason);
    j->records.push_back(rec);
  }
  if (!r.ok()) return fail("scan file is truncated");

  // Lowercase names are derived, not stored.
  for (Record& rec : j->records) {
    const std::string lower = LowerUtf8(j->Name(rec));
    rec.lowerOff = static_cast<uint32_t>(j->namesLower.size());
    rec.lowerLen = static_cast<uint16_t>(std::min<size_t>(lower.size(), 0xFFFF));
    j->namesLower.append(lower, 0, rec.lowerLen);
  }
  j->RebuildIndex();
  j->Finalize();
  return j;
}

bool SaveSnapshotFile(const std::wstring& path, const Journal& j, std::string* error) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out || !SaveSnapshot(out, j) || !out.flush()) {
    if (error) *error = "cannot write the file";
    return false;
  }
  return true;
}

std::unique_ptr<Journal> LoadSnapshotFile(const std::wstring& path, std::string* error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    if (error) *error = "cannot open the file";
    return nullptr;
  }
  return LoadSnapshot(in, error);
}

}  // namespace usnlens
