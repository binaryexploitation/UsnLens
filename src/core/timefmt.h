// Time stamps in the USN journal are FILETIME values: 100 ns ticks since 1601-01-01 UTC.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace usnlens {

inline constexpr int64_t kTicksPerSecond = 10'000'000;
inline constexpr int64_t kTicksPerDay = 86'400 * kTicksPerSecond;

// "2026-12-13 21:41:05" in the local time zone (DST-correct for that date).
std::string FormatLocal(int64_t filetime);
// "2026-12-13T19:41:05.1234567Z"
std::string FormatUtcIso(int64_t filetime);

struct ParsedTime {
  int64_t filetime = 0;  // UTC
  bool dateOnly = false;  // the user typed only a date (no hh:mm)
};
// Accepts "YYYY-MM-DD", "YYYY-MM-DD HH:MM" and "YYYY-MM-DD HH:MM:SS" (also 'T' as separator),
// interpreted as local time. Returns nullopt for anything else or for impossible dates.
std::optional<ParsedTime> ParseLocal(std::string_view text);

int64_t NowFiletime();

}  // namespace usnlens
