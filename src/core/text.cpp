#include "core/text.h"

#include <windows.h>

#include <cstdio>

namespace usnlens {

std::string ToUtf8(std::wstring_view w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0,
                                    nullptr, nullptr);
  std::string out(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr,
                      nullptr);
  return out;
}

std::wstring ToWide(std::string_view s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
  return out;
}

std::wstring LowerW(std::wstring_view w) {
  if (w.empty()) return {};
  std::wstring out(w);
  const int n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.data(),
                              static_cast<int>(w.size()), out.data(), static_cast<int>(out.size()),
                              nullptr, nullptr, 0);
  if (n <= 0) {
    for (auto& c : out) c = static_cast<wchar_t>(towlower(c));
  } else {
    out.resize(static_cast<size_t>(n));
  }
  return out;
}

std::string LowerUtf8(std::string_view s) {
  // Fast path for pure ASCII, which is the overwhelmingly common case for file names.
  bool ascii = true;
  for (unsigned char c : s) {
    if (c >= 0x80) {
      ascii = false;
      break;
    }
  }
  if (ascii) {
    std::string out(s);
    for (auto& c : out)
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
  }
  return ToUtf8(LowerW(ToWide(s)));
}

std::string FormatSize(long long bytes) {
  if (bytes < 0) return {};
  static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
  double v = static_cast<double>(bytes);
  int u = 0;
  while (v >= 1024.0 && u < 4) {
    v /= 1024.0;
    ++u;
  }
  char buf[32];
  if (u == 0)
    std::snprintf(buf, sizeof buf, "%lld B", bytes);
  else
    std::snprintf(buf, sizeof buf, v < 10 ? "%.1f %s" : "%.0f %s", v, units[u]);
  return buf;
}

std::string FormatCount(unsigned long long n) {
  std::string digits = std::to_string(n);
  std::string out;
  int count = 0;
  for (auto it = digits.rbegin(); it != digits.rend(); ++it) {
    if (count && count % 3 == 0) out.insert(out.begin(), ',');
    out.insert(out.begin(), *it);
    ++count;
  }
  return out;
}

std::string HexId(unsigned long long lo, unsigned long long hi) {
  char buf[48];
  if (hi)
    std::snprintf(buf, sizeof buf, "0x%016llX%016llX", hi, lo);
  else
    std::snprintf(buf, sizeof buf, "0x%016llX", lo);
  return buf;
}

std::string JoinPath(std::string_view folder, std::string_view name) {
  if (folder.empty()) return std::string(name);
  std::string out(folder);
  if (out.back() != '\\') out.push_back('\\');
  out.append(name);
  return out;
}

}  // namespace usnlens
