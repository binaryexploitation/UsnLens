#include "core/csv.h"

#include <fstream>

#include "core/text.h"
#include "core/timefmt.h"

namespace usnlens {

std::string CsvField(std::string_view v, bool guardFormulas) {
  std::string s;
  s.reserve(v.size() + 3);
  if (guardFormulas && !v.empty() &&
      (v[0] == '=' || v[0] == '+' || v[0] == '-' || v[0] == '@' || v[0] == '\t' || v[0] == '\r'))
    s.push_back('\'');
  s.append(v);
  const bool quote = s.find_first_of(",\"\r\n") != std::string::npos;
  if (!quote) return s;
  std::string q = "\"";
  for (char c : s) {
    if (c == '"') q.push_back('"');
    q.push_back(c);
  }
  q.push_back('"');
  return q;
}

namespace {
const char* PrimaryEn(Primary p) {
  switch (p) {
    case Primary::Deleted: return "Deleted";
    case Primary::Created: return "Created";
    case Primary::RenamedFrom: return "Renamed (old name)";
    case Primary::RenamedTo: return "Renamed (new name)";
    case Primary::Modified: return "Modified";
    case Primary::Metadata: return "Attributes changed";
    default: return "Closed";
  }
}
const char* LiveEn(LiveState s) {
  switch (s) {
    case LiveState::Exists: return "yes";
    case LiveState::Gone: return "no";
    default: return "";
  }
}
const char* SourceEn(PathSource s) {
  switch (s) {
    case PathSource::Resolved: return "current";
    case PathSource::Reconstructed: return "reconstructed";
    default: return "unknown";
  }
}
}  // namespace

size_t WriteCsv(std::ostream& out, const Journal& j, std::span<const uint32_t> rows,
                const CsvLabels& labels) {
  out << "\xEF\xBB\xBF";
  out << "Time (local),Time (UTC),USN,Event,Reasons,Name,Folder,Full path,Folder source,Type,"
         "Exists now,Size now (bytes),Attributes,File ID,Parent ID\r\n";
  size_t n = 0;
  for (uint32_t idx : rows) {
    if (idx >= j.records.size()) continue;
    const Record& r = j.records[idx];
    const Folder& f = j.folders[r.folder];
    const FileEntry& fe = j.files[r.file];
    std::string folderText = f.path;
    if (f.source == PathSource::Unknown && labels.unknownFolder) folderText = labels.unknownFolder(f);
    const std::string ev = labels.event ? labels.event(r.primary) : PrimaryEn(r.primary);
    const std::string rs = labels.reasons ? labels.reasons(r.reason) : ReasonsToString(r.reason);
    out << CsvField(FormatLocal(r.time)) << ',' << CsvField(FormatUtcIso(r.time)) << ','
        << r.usn << ',' << CsvField(ev) << ',' << CsvField(rs) << ',' << CsvField(j.Name(r))
        << ',' << CsvField(folderText) << ','
        << CsvField(f.path.empty() ? std::string() : j.FullPath(r)) << ','
        << SourceEn(f.source) << ',' << (r.IsDirectory() ? "folder" : "file") << ','
        << LiveEn(fe.state) << ',';
    if (fe.size >= 0) out << fe.size;
    out << ',' << CsvField(AttributesToString(r.attributes)) << ','
        << HexId(fe.id.lo, fe.id.hi) << ',' << HexId(f.id.lo, f.id.hi) << "\r\n";
    ++n;
  }
  return n;
}

bool WriteCsvFile(const std::wstring& path, const Journal& j, std::span<const uint32_t> rows,
                  const CsvLabels& labels, std::string* error) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    if (error) *error = "cannot open the file for writing";
    return false;
  }
  WriteCsv(out, j, rows, labels);
  out.flush();
  if (!out) {
    if (error) *error = "write failed (disk full?)";
    return false;
  }
  return true;
}

}  // namespace usnlens
