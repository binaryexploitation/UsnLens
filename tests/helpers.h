#pragma once
#include <cstdint>
#include <string>

#include "core/journal.h"
#include "core/usn_parse.h"

namespace testutil {

// 2026-01-01 00:00:00 UTC as FILETIME, and a minute in ticks.
inline constexpr int64_t kBase = 134116992000000000LL;
inline constexpr int64_t kMinute = 60LL * 10'000'000;

inline usnlens::RawRecord Rec(int64_t usn, uint64_t file, uint64_t parent, const std::wstring& name,
                              uint32_t reason, int64_t minute = 0, uint32_t attrs = 0x20) {
  usnlens::RawRecord r;
  r.majorVersion = 2;
  r.usn = usn;
  r.file.lo = file;
  r.parent.lo = parent;
  r.name = name;
  r.reason = reason;
  r.timestamp = kBase + minute * kMinute;
  r.attributes = attrs;
  return r;
}

}  // namespace testutil
