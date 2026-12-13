#include "core/timefmt.h"

#include <windows.h>

#include <cctype>
#include <cstdio>

namespace usnlens {

namespace {
FILETIME ToFt(int64_t v) {
  ULARGE_INTEGER u;
  u.QuadPart = static_cast<ULONGLONG>(v);
  return FILETIME{u.LowPart, u.HighPart};
}
int64_t FromFt(const FILETIME& ft) {
  ULARGE_INTEGER u;
  u.LowPart = ft.dwLowDateTime;
  u.HighPart = ft.dwHighDateTime;
  return static_cast<int64_t>(u.QuadPart);
}

bool ReadInt(std::string_view s, size_t& pos, int digits, int& out) {
  if (pos + static_cast<size_t>(digits) > s.size()) return false;
  int v = 0;
  for (int i = 0; i < digits; ++i) {
    const char c = s[pos + static_cast<size_t>(i)];
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  pos += static_cast<size_t>(digits);
  out = v;
  return true;
}
bool Expect(std::string_view s, size_t& pos, char c) {
  if (pos < s.size() && s[pos] == c) {
    ++pos;
    return true;
  }
  return false;
}
}  // namespace

std::string FormatLocal(int64_t filetime) {
  if (filetime <= 0) return {};
  const FILETIME ft = ToFt(filetime);
  SYSTEMTIME utc{}, local{};
  if (!FileTimeToSystemTime(&ft, &utc)) return {};
  if (!SystemTimeToTzSpecificLocalTimeEx(nullptr, &utc, &local)) local = utc;
  char buf[32];
  std::snprintf(buf, sizeof buf, "%04u-%02u-%02u %02u:%02u:%02u", local.wYear, local.wMonth,
                local.wDay, local.wHour, local.wMinute, local.wSecond);
  return buf;
}

std::string FormatUtcIso(int64_t filetime) {
  if (filetime <= 0) return {};
  const FILETIME ft = ToFt(filetime);
  SYSTEMTIME utc{};
  if (!FileTimeToSystemTime(&ft, &utc)) return {};
  char buf[40];
  std::snprintf(buf, sizeof buf, "%04u-%02u-%02uT%02u:%02u:%02u.%07lldZ", utc.wYear, utc.wMonth,
                utc.wDay, utc.wHour, utc.wMinute, utc.wSecond,
                static_cast<long long>(filetime % kTicksPerSecond));
  return buf;
}

std::optional<ParsedTime> ParseLocal(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  size_t p = 0;
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
  if (!ReadInt(s, p, 4, y) || !Expect(s, p, '-') || !ReadInt(s, p, 2, mo) || !Expect(s, p, '-') ||
      !ReadInt(s, p, 2, d))
    return std::nullopt;
  bool dateOnly = true;
  if (p < s.size()) {
    if (!(Expect(s, p, ' ') || Expect(s, p, 'T'))) return std::nullopt;
    if (!ReadInt(s, p, 2, h) || !Expect(s, p, ':') || !ReadInt(s, p, 2, mi)) return std::nullopt;
    if (p < s.size()) {
      if (!Expect(s, p, ':') || !ReadInt(s, p, 2, se)) return std::nullopt;
    }
    if (p != s.size()) return std::nullopt;
    dateOnly = false;
  }
  if (y < 1601 || y > 30827 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 ||
      se > 59)
    return std::nullopt;

  SYSTEMTIME local{};
  local.wYear = static_cast<WORD>(y);
  local.wMonth = static_cast<WORD>(mo);
  local.wDay = static_cast<WORD>(d);
  local.wHour = static_cast<WORD>(h);
  local.wMinute = static_cast<WORD>(mi);
  local.wSecond = static_cast<WORD>(se);
  // Round-trip through FILETIME rejects impossible dates such as 2026-02-30.
  FILETIME check{};
  if (!SystemTimeToFileTime(&local, &check)) return std::nullopt;
  SYSTEMTIME utc{};
  if (!TzSpecificLocalTimeToSystemTimeEx(nullptr, &local, &utc)) return std::nullopt;
  FILETIME ft{};
  if (!SystemTimeToFileTime(&utc, &ft)) return std::nullopt;
  return ParsedTime{FromFt(ft), dateOnly};
}

int64_t NowFiletime() {
  FILETIME ft{};
  GetSystemTimeAsFileTime(&ft);
  return FromFt(ft);
}

}  // namespace usnlens
