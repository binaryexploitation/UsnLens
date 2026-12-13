#include "core/usn_parse.h"

#include <cstring>

namespace usnlens {

namespace {

template <typename T>
T Read(std::span<const uint8_t> b, size_t off) {
  T v;
  std::memcpy(&v, b.data() + off, sizeof(T));  // unaligned-safe
  return v;
}
template <typename T>
void Write(std::vector<uint8_t>& b, size_t off, T v) {
  std::memcpy(b.data() + off, &v, sizeof(T));
}

// Field offsets of USN_RECORD_V2 and USN_RECORD_V3 (winioctl.h).
constexpr size_t kV2HeaderSize = 60;
constexpr size_t kV3HeaderSize = 76;
constexpr size_t kCommonHeader = 8;  // RecordLength + Major + Minor

}  // namespace

bool ParseRecord(std::span<const uint8_t> rec, RawRecord& out) {
  if (rec.size() < kCommonHeader) return false;
  const uint32_t length = Read<uint32_t>(rec, 0);
  const uint16_t major = Read<uint16_t>(rec, 4);
  if (length > rec.size()) return false;
  const auto r = rec.first(length);

  RawRecord tmp;
  tmp.majorVersion = major;
  size_t nameLenOff, header;
  if (major == 2) {
    header = kV2HeaderSize;
    if (length < header) return false;
    tmp.file.lo = Read<uint64_t>(r, 8);
    tmp.parent.lo = Read<uint64_t>(r, 16);
    tmp.usn = Read<int64_t>(r, 24);
    tmp.timestamp = Read<int64_t>(r, 32);
    tmp.reason = Read<uint32_t>(r, 40);
    tmp.sourceInfo = Read<uint32_t>(r, 44);
    tmp.attributes = Read<uint32_t>(r, 52);
    nameLenOff = 56;
  } else if (major == 3) {
    header = kV3HeaderSize;
    if (length < header) return false;
    tmp.file.lo = Read<uint64_t>(r, 8);
    tmp.file.hi = Read<uint64_t>(r, 16);
    tmp.parent.lo = Read<uint64_t>(r, 24);
    tmp.parent.hi = Read<uint64_t>(r, 32);
    tmp.usn = Read<int64_t>(r, 40);
    tmp.timestamp = Read<int64_t>(r, 48);
    tmp.reason = Read<uint32_t>(r, 56);
    tmp.sourceInfo = Read<uint32_t>(r, 60);
    tmp.attributes = Read<uint32_t>(r, 68);
    nameLenOff = 72;
  } else {
    return false;
  }

  const uint16_t nameBytes = Read<uint16_t>(r, nameLenOff);
  const uint16_t nameOff = Read<uint16_t>(r, nameLenOff + 2);
  // The name must lie inside the record, after the fixed header, and be whole UTF-16 units.
  if ((nameBytes & 1) != 0 || nameOff < header ||
      static_cast<size_t>(nameOff) + nameBytes > length)
    return false;
  tmp.name.resize(nameBytes / 2);
  if (nameBytes) std::memcpy(tmp.name.data(), r.data() + nameOff, nameBytes);
  out = std::move(tmp);
  return true;
}

BufferParseResult ParseReadBuffer(std::span<const uint8_t> buffer, std::vector<RawRecord>& out,
                                  int64_t stopAtUsn) {
  BufferParseResult res;
  if (buffer.size() < sizeof(int64_t)) return res;
  res.valid = true;
  res.nextUsn = Read<int64_t>(buffer, 0);

  size_t pos = sizeof(int64_t);
  while (pos + kCommonHeader <= buffer.size()) {
    const auto rest = buffer.subspan(pos);
    const uint32_t length = Read<uint32_t>(rest, 0);
    // A zero, misaligned or overrunning length means we cannot find the next record safely.
    if (length < kCommonHeader || (length % 8) != 0 || length > rest.size()) break;

    RawRecord rec;
    if (ParseRecord(rest.first(length), rec)) {
      if (rec.usn >= stopAtUsn) {
        res.reachedStop = true;
        break;
      }
      out.push_back(std::move(rec));
      ++res.added;
    } else {
      ++res.skipped;
    }
    pos += length;
  }
  return res;
}

namespace {
std::vector<uint8_t> Build(const RawRecord& r, bool v3) {
  const size_t header = v3 ? kV3HeaderSize : kV2HeaderSize;
  const size_t nameBytes = r.name.size() * 2;
  const size_t length = (header + nameBytes + 7) & ~size_t{7};
  std::vector<uint8_t> b(length, 0);
  Write<uint32_t>(b, 0, static_cast<uint32_t>(length));
  Write<uint16_t>(b, 4, static_cast<uint16_t>(v3 ? 3 : 2));
  Write<uint16_t>(b, 6, 0);
  if (!v3) {
    Write<uint64_t>(b, 8, r.file.lo);
    Write<uint64_t>(b, 16, r.parent.lo);
    Write<int64_t>(b, 24, r.usn);
    Write<int64_t>(b, 32, r.timestamp);
    Write<uint32_t>(b, 40, r.reason);
    Write<uint32_t>(b, 44, r.sourceInfo);
    Write<uint32_t>(b, 52, r.attributes);
    Write<uint16_t>(b, 56, static_cast<uint16_t>(nameBytes));
    Write<uint16_t>(b, 58, static_cast<uint16_t>(header));
  } else {
    Write<uint64_t>(b, 8, r.file.lo);
    Write<uint64_t>(b, 16, r.file.hi);
    Write<uint64_t>(b, 24, r.parent.lo);
    Write<uint64_t>(b, 32, r.parent.hi);
    Write<int64_t>(b, 40, r.usn);
    Write<int64_t>(b, 48, r.timestamp);
    Write<uint32_t>(b, 56, r.reason);
    Write<uint32_t>(b, 60, r.sourceInfo);
    Write<uint32_t>(b, 68, r.attributes);
    Write<uint16_t>(b, 72, static_cast<uint16_t>(nameBytes));
    Write<uint16_t>(b, 74, static_cast<uint16_t>(header));
  }
  if (nameBytes) std::memcpy(b.data() + header, r.name.data(), nameBytes);
  return b;
}
}  // namespace

std::vector<uint8_t> BuildRecordV2(const RawRecord& r) { return Build(r, false); }
std::vector<uint8_t> BuildRecordV3(const RawRecord& r) { return Build(r, true); }

}  // namespace usnlens
