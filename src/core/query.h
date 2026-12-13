// Filtering and sorting of journal records: what the table shows.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/journal.h"

namespace usnlens {

enum class Column : int { Time = 0, Event, Name, Folder, Size, Usn, Type, Count };

struct SortKey {
  Column column = Column::Time;
  bool ascending = true;
};

enum class TextScope : int { NameAndPath = 0, NameOnly, PathOnly };
enum class TypeFilter : int { Any = 0, FilesOnly, FoldersOnly };
enum class LiveFilter : int { Any = 0, StillExists, NoLongerExists };

struct Filter {
  // Space-separated words; every word must appear (case-insensitive) in the name or path.
  std::string text;
  TextScope scope = TextScope::NameAndPath;
  uint32_t categories = kAllCategories;  // bitmask of CategoryBit(); a record needs any of them
  std::optional<int64_t> from;           // FILETIME, inclusive
  std::optional<int64_t> to;             // FILETIME, inclusive
  TypeFilter type = TypeFilter::Any;
  LiveFilter live = LiveFilter::Any;
  bool closeOnly = false;  // only the final "close" record of each change burst

  // Folder filter (from the folder tree). Compared case-insensitively against the folder path.
  std::optional<std::string> folder;
  bool includeSubfolders = true;
  bool unknownFoldersOnly = false;  // records whose folder could not be located at all

  std::optional<uint32_t> fileIndex;  // only the history of one file
};

struct QueryResult {
  std::vector<uint32_t> rows;  // indices into Journal::records, filtered and sorted
  // Records per category that pass every filter except the category toggles, so the
  // counts on the toggles say how many rows turning one on would show.
  std::array<uint32_t, kCategoryCount> categoryCounts{};
};

QueryResult RunQuery(const Journal& j, const Filter& f, std::span<const SortKey> sort);

// Stable, deterministic sort (ties broken by USN).
void SortRows(const Journal& j, std::vector<uint32_t>& rows, std::span<const SortKey> sort);

// Splits the search text into lowercase words.
std::vector<std::string> SearchTerms(const std::string& text);

}  // namespace usnlens
