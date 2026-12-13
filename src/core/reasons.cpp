#include "core/reasons.h"

#include <cstdio>

namespace usnlens {

namespace {
constexpr uint32_t kModifiedMask = reason::DataOverwrite | reason::DataExtend |
                                   reason::DataTruncation | reason::NamedDataOverwrite |
                                   reason::NamedDataExtend | reason::NamedDataTruncation |
                                   reason::StreamChange;
constexpr uint32_t kMetadataMask =
    reason::EaChange | reason::SecurityChange | reason::IndexableChange |
    reason::BasicInfoChange | reason::HardLinkChange | reason::CompressionChange |
    reason::EncryptionChange | reason::ObjectIdChange | reason::ReparsePointChange |
    reason::TransactedChange | reason::IntegrityChange | reason::DesiredStorageClassChange;
}  // namespace

uint32_t CategoriesOf(uint32_t r) {
  uint32_t c = 0;
  if (r & reason::FileCreate) c |= CategoryBit(Category::Created);
  if (r & reason::FileDelete) c |= CategoryBit(Category::Deleted);
  if (r & (reason::RenameOldName | reason::RenameNewName)) c |= CategoryBit(Category::Renamed);
  if (r & kModifiedMask) c |= CategoryBit(Category::Modified);
  if (r & kMetadataMask) c |= CategoryBit(Category::Metadata);
  if (c == 0) c |= CategoryBit(Category::Other);  // close-only or unknown bits
  return c;
}

Primary PrimaryOf(uint32_t r) {
  if (r & reason::FileDelete) return Primary::Deleted;
  if (r & reason::FileCreate) return Primary::Created;
  if (r & reason::RenameOldName) return Primary::RenamedFrom;
  if (r & reason::RenameNewName) return Primary::RenamedTo;
  if (r & kModifiedMask) return Primary::Modified;
  if (r & kMetadataMask) return Primary::Metadata;
  return Primary::Closed;
}

Category CategoryOfPrimary(Primary p) {
  switch (p) {
    case Primary::Deleted: return Category::Deleted;
    case Primary::Created: return Category::Created;
    case Primary::RenamedFrom:
    case Primary::RenamedTo: return Category::Renamed;
    case Primary::Modified: return Category::Modified;
    case Primary::Metadata: return Category::Metadata;
    default: return Category::Other;
  }
}

const char* ReasonNameEn(uint32_t bit) {
  switch (bit) {
    case reason::DataOverwrite: return "Data overwrite";
    case reason::DataExtend: return "Data extend";
    case reason::DataTruncation: return "Data truncation";
    case reason::NamedDataOverwrite: return "Named data overwrite";
    case reason::NamedDataExtend: return "Named data extend";
    case reason::NamedDataTruncation: return "Named data truncation";
    case reason::FileCreate: return "File create";
    case reason::FileDelete: return "File delete";
    case reason::EaChange: return "EA change";
    case reason::SecurityChange: return "Security change";
    case reason::RenameOldName: return "Rename: old name";
    case reason::RenameNewName: return "Rename: new name";
    case reason::IndexableChange: return "Indexable change";
    case reason::BasicInfoChange: return "Basic info change";
    case reason::HardLinkChange: return "Hard link change";
    case reason::CompressionChange: return "Compression change";
    case reason::EncryptionChange: return "Encryption change";
    case reason::ObjectIdChange: return "Object ID change";
    case reason::ReparsePointChange: return "Reparse point change";
    case reason::StreamChange: return "Stream change";
    case reason::TransactedChange: return "Transacted change";
    case reason::IntegrityChange: return "Integrity change";
    case reason::DesiredStorageClassChange: return "Storage class change";
    case reason::Close: return "Close";
    default: return nullptr;
  }
}

std::string ReasonsToString(uint32_t reasons, const char* (*namer)(uint32_t)) {
  std::string out;
  uint32_t known = 0;
  for (uint32_t bit : kReasonBits) {
    known |= bit;
    if (!(reasons & bit)) continue;
    const char* n = namer ? namer(bit) : nullptr;
    if (!n) n = ReasonNameEn(bit);
    if (!out.empty()) out += " | ";
    out += n;
  }
  if (const uint32_t unknown = reasons & ~known) {
    char buf[24];
    snprintf(buf, sizeof buf, "0x%08X", unknown);
    if (!out.empty()) out += " | ";
    out += buf;
  }
  return out;
}

std::string AttributesToString(uint32_t a) {
  struct Flag {
    uint32_t bit;
    const char* letter;
  };
  static const Flag flags[] = {{0x10, "D"},   {0x01, "R"},     {0x02, "H"},    {0x04, "S"},
                               {0x20, "A"},   {0x400, "L"},    {0x800, "C"},   {0x4000, "E"},
                               {0x100, "T"},  {0x200, "Sp"},   {0x1000, "O"},  {0x2000, "N"}};
  std::string out;
  for (const auto& f : flags) {
    if (a & f.bit) {
      if (!out.empty()) out += ' ';
      out += f.letter;
    }
  }
  return out;
}

}  // namespace usnlens
