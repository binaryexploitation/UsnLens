// CSV export of the rows currently shown.
#pragma once
#include <functional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>

#include "core/journal.h"

namespace usnlens {

// RFC 4180 quoting. With `guardFormulas`, a field that starts with = + - @ TAB or CR gets a
// leading apostrophe so spreadsheet apps do not run it as a formula (CSV injection).
std::string CsvField(std::string_view v, bool guardFormulas = true);

struct CsvLabels {
  // Text of the "Event" column and of the "Reasons" column; English when not set.
  std::function<std::string(Primary)> event;
  std::function<std::string(uint32_t)> reasons;
  std::function<std::string(const Folder&)> unknownFolder;  // shown when a folder is unknown
};

// Writes a UTF-8 CSV (with BOM, so Excel detects the encoding). Returns rows written.
size_t WriteCsv(std::ostream& out, const Journal& j, std::span<const uint32_t> rows,
                const CsvLabels& labels = {});

// Same, to a file. On failure returns false and fills `error`.
bool WriteCsvFile(const std::wstring& path, const Journal& j, std::span<const uint32_t> rows,
                  const CsvLabels& labels, std::string* error);

}  // namespace usnlens
