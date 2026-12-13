// Small text helpers: UTF-16 <-> UTF-8 and locale-independent lowercasing.
#pragma once
#include <string>
#include <string_view>

namespace usnlens {

std::string ToUtf8(std::wstring_view w);
std::wstring ToWide(std::string_view s);

// Invariant-culture lowercase (works for all of Unicode, not only ASCII).
std::wstring LowerW(std::wstring_view w);
std::string LowerUtf8(std::string_view s);

// "1.5 KB", "12 MB" ... ; negative => empty string.
std::string FormatSize(long long bytes);
// 1234567 -> "1,234,567"
std::string FormatCount(unsigned long long n);
// 0x0005000000000005 style
std::string HexId(unsigned long long lo, unsigned long long hi = 0);

// Joins a folder path and a name with exactly one backslash between them.
std::string JoinPath(std::string_view folder, std::string_view name);

}  // namespace usnlens
