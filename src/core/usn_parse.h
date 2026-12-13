// Parsing of the raw output buffer of FSCTL_READ_USN_JOURNAL (USN_RECORD_V2 / V3).
// Pure functions over bytes, so they are unit-tested with hand-made buffers.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace usnlens {

// 128-bit file reference. NTFS (V2 records) only uses the low 64 bits:
// 48-bit MFT record number + 16-bit sequence number.
struct FileId {
  uint64_t lo = 0;
  uint64_t hi = 0;
  friend bool operator==(const FileId&, const FileId&) = default;
};
struct FileIdHash {
  size_t operator()(const FileId& f) const noexcept {
    return std::hash<uint64_t>{}(f.lo * 0x9E3779B97F4A7C15ull ^ f.hi);
  }
};

struct RawRecord {
  uint16_t majorVersion = 0;
  FileId file;
  FileId parent;
  int64_t usn = 0;
  int64_t timestamp = 0;  // FILETIME, UTC
  uint32_t reason = 0;
  uint32_t sourceInfo = 0;
  uint32_t attributes = 0;
  std::wstring name;
};

// Parses one record that starts at rec[0]. rec may be longer than the record.
// Returns false (and leaves out untouched) when the bytes are not a valid V2/V3 record.
bool ParseRecord(std::span<const uint8_t> rec, RawRecord& out);

struct BufferParseResult {
  int64_t nextUsn = 0;     // first 8 bytes of the buffer: where the next read starts
  size_t added = 0;        // records appended to `out`
  size_t skipped = 0;      // records of other versions (e.g. V4 range records) or malformed
  bool reachedStop = false;  // met a record with usn >= stopAtUsn
  bool valid = false;      // false if the buffer is shorter than its 8-byte header
};

// Walks a whole FSCTL_READ_USN_JOURNAL output buffer: [USN next][record][record]...
// Stops at the first record whose USN is >= stopAtUsn, at a corrupt RecordLength,
// or at the end of the buffer.
BufferParseResult ParseReadBuffer(std::span<const uint8_t> buffer, std::vector<RawRecord>& out,
                                  int64_t stopAtUsn = INT64_MAX);

// Helpers to build records (used by tests and the CLI self-check).
std::vector<uint8_t> BuildRecordV2(const RawRecord& r);
std::vector<uint8_t> BuildRecordV3(const RawRecord& r);

}  // namespace usnlens
