#include "core/query.h"

#include <algorithm>

#include "core/text.h"

namespace usnlens {

std::vector<std::string> SearchTerms(const std::string& text) {
  std::vector<std::string> out;
  const std::string lower = LowerUtf8(text);
  size_t i = 0;
  while (i < lower.size()) {
    while (i < lower.size() && (lower[i] == ' ' || lower[i] == '\t')) ++i;
    size_t j = i;
    while (j < lower.size() && lower[j] != ' ' && lower[j] != '\t') ++j;
    if (j > i) out.emplace_back(lower.substr(i, j - i));
    i = j;
  }
  return out;
}

namespace {

bool FolderMatches(const Folder& f, const std::string& wantLower, bool subfolders) {
  const std::string& p = f.pathLower;
  if (p.empty()) return false;
  if (p == wantLower) return true;
  if (!subfolders || p.size() <= wantLower.size()) return false;
  if (p.compare(0, wantLower.size(), wantLower) != 0) return false;
  // "c:\foo" must match "c:\foo\bar" but not "c:\foobar". A root like "c:\" already ends in '\'.
  return wantLower.back() == '\\' || p[wantLower.size()] == '\\';
}

}  // namespace

QueryResult RunQuery(const Journal& j, const Filter& f, std::span<const SortKey> sort) {
  QueryResult res;
  const auto terms = SearchTerms(f.text);
  const size_t nf = j.folders.size();

  // Folder-level work is done once per folder instead of once per record.
  std::vector<uint8_t> folderOk(nf, 1);
  if (f.unknownFoldersOnly) {
    for (size_t i = 0; i < nf; ++i) folderOk[i] = j.folders[i].source == PathSource::Unknown;
  } else if (f.folder) {
    const std::string want = LowerUtf8(*f.folder);
    for (size_t i = 0; i < nf; ++i)
      folderOk[i] = !want.empty() && FolderMatches(j.folders[i], want, f.includeSubfolders);
  }
  // termInPath[t * nf + folder]
  std::vector<uint8_t> termInPath;
  if (!terms.empty() && f.scope != TextScope::NameOnly) {
    termInPath.assign(terms.size() * nf, 0);
    for (size_t t = 0; t < terms.size(); ++t)
      for (size_t i = 0; i < nf; ++i)
        termInPath[t * nf + i] = j.folders[i].pathLower.find(terms[t]) != std::string::npos;
  }

  res.rows.reserve(j.records.size());
  for (uint32_t idx = 0; idx < j.records.size(); ++idx) {
    const Record& r = j.records[idx];
    if (!folderOk[r.folder]) continue;
    if (f.fileIndex && r.file != *f.fileIndex) continue;
    if (f.from && r.time < *f.from) continue;
    if (f.to && r.time > *f.to) continue;
    if (f.closeOnly && !(r.reason & reason::Close)) continue;
    if (f.type == TypeFilter::FilesOnly && r.IsDirectory()) continue;
    if (f.type == TypeFilter::FoldersOnly && !r.IsDirectory()) continue;
    if (f.live != LiveFilter::Any) {
      const LiveState s = j.files[r.file].state;
      if (f.live == LiveFilter::StillExists && s != LiveState::Exists) continue;
      if (f.live == LiveFilter::NoLongerExists && s != LiveState::Gone) continue;
    }
    if (!terms.empty()) {
      const std::string_view name = j.NameLower(r);
      bool all = true;
      for (size_t t = 0; t < terms.size() && all; ++t) {
        bool hit = false;
        if (f.scope != TextScope::PathOnly) hit = name.find(terms[t]) != std::string_view::npos;
        if (!hit && f.scope != TextScope::NameOnly) hit = termInPath[t * nf + r.folder] != 0;
        all = hit;
      }
      if (!all) continue;
    }
    for (int c = 0; c < kCategoryCount; ++c)
      if (r.categories & (1u << c)) ++res.categoryCounts[static_cast<size_t>(c)];
    if (!(r.categories & f.categories)) continue;
    res.rows.push_back(idx);
  }
  SortRows(j, res.rows, sort);
  return res;
}

void SortRows(const Journal& j, std::vector<uint32_t>& rows, std::span<const SortKey> sort) {
  auto cmpKey = [&](const SortKey& k, uint32_t a, uint32_t b) -> int {
    const Record& ra = j.records[a];
    const Record& rb = j.records[b];
    auto three = [](auto x, auto y) { return x < y ? -1 : (y < x ? 1 : 0); };
    switch (k.column) {
      case Column::Time: return three(ra.time, rb.time);
      case Column::Event: return three(static_cast<int>(ra.primary), static_cast<int>(rb.primary));
      case Column::Name: return three(j.nameRank[a], j.nameRank[b]);
      case Column::Folder: return three(j.folderRank[ra.folder], j.folderRank[rb.folder]);
      case Column::Size: return three(j.files[ra.file].size, j.files[rb.file].size);
      case Column::Usn: return three(ra.usn, rb.usn);
      case Column::Type: return three(ra.IsDirectory(), rb.IsDirectory());
      default: return 0;
    }
  };
  std::sort(rows.begin(), rows.end(), [&](uint32_t a, uint32_t b) {
    for (const SortKey& k : sort) {
      const int c = cmpKey(k, a, b);
      if (c != 0) return k.ascending ? c < 0 : c > 0;
    }
    return j.records[a].usn < j.records[b].usn;  // USNs are unique: total order
  });
}

}  // namespace usnlens
