// USN reason flags and how UsnLens groups them into the event types shown in the UI.
#pragma once
#include <cstdint>
#include <string>

namespace usnlens {

// Values from winioctl.h (USN_REASON_*), repeated here so the core does not depend on it.
namespace reason {
inline constexpr uint32_t DataOverwrite = 0x00000001;
inline constexpr uint32_t DataExtend = 0x00000002;
inline constexpr uint32_t DataTruncation = 0x00000004;
inline constexpr uint32_t NamedDataOverwrite = 0x00000010;
inline constexpr uint32_t NamedDataExtend = 0x00000020;
inline constexpr uint32_t NamedDataTruncation = 0x00000040;
inline constexpr uint32_t FileCreate = 0x00000100;
inline constexpr uint32_t FileDelete = 0x00000200;
inline constexpr uint32_t EaChange = 0x00000400;
inline constexpr uint32_t SecurityChange = 0x00000800;
inline constexpr uint32_t RenameOldName = 0x00001000;
inline constexpr uint32_t RenameNewName = 0x00002000;
inline constexpr uint32_t IndexableChange = 0x00004000;
inline constexpr uint32_t BasicInfoChange = 0x00008000;
inline constexpr uint32_t HardLinkChange = 0x00010000;
inline constexpr uint32_t CompressionChange = 0x00020000;
inline constexpr uint32_t EncryptionChange = 0x00040000;
inline constexpr uint32_t ObjectIdChange = 0x00080000;
inline constexpr uint32_t ReparsePointChange = 0x00100000;
inline constexpr uint32_t StreamChange = 0x00200000;
inline constexpr uint32_t TransactedChange = 0x00400000;
inline constexpr uint32_t IntegrityChange = 0x00800000;
inline constexpr uint32_t DesiredStorageClassChange = 0x01000000;
inline constexpr uint32_t Close = 0x80000000;
}  // namespace reason

// Index of every reason bit that has a name, in display order.
inline constexpr uint32_t kReasonBits[] = {
    reason::DataOverwrite,       reason::DataExtend,          reason::DataTruncation,
    reason::NamedDataOverwrite,  reason::NamedDataExtend,     reason::NamedDataTruncation,
    reason::FileCreate,          reason::FileDelete,          reason::EaChange,
    reason::SecurityChange,      reason::RenameOldName,       reason::RenameNewName,
    reason::IndexableChange,     reason::BasicInfoChange,     reason::HardLinkChange,
    reason::CompressionChange,   reason::EncryptionChange,    reason::ObjectIdChange,
    reason::ReparsePointChange,  reason::StreamChange,        reason::TransactedChange,
    reason::IntegrityChange,     reason::DesiredStorageClassChange, reason::Close};
inline constexpr int kReasonBitCount = sizeof(kReasonBits) / sizeof(kReasonBits[0]);

// The six event types users filter by. A record can belong to several at once
// (e.g. "created + data extend + close").
enum class Category : int { Created = 0, Deleted, Renamed, Modified, Metadata, Other, Count };
inline constexpr int kCategoryCount = static_cast<int>(Category::Count);
inline constexpr uint32_t CategoryBit(Category c) { return 1u << static_cast<int>(c); }
inline constexpr uint32_t kAllCategories = (1u << kCategoryCount) - 1;

// The one label shown in the "Event" column, chosen by importance.
enum class Primary : int {
  Deleted = 0,
  Created,
  RenamedFrom,
  RenamedTo,
  Modified,
  Metadata,
  Closed,
  Count
};
inline constexpr int kPrimaryCount = static_cast<int>(Primary::Count);

uint32_t CategoriesOf(uint32_t reasons);  // bitmask of CategoryBit()
Primary PrimaryOf(uint32_t reasons);
Category CategoryOfPrimary(Primary p);

// English name of a single reason bit ("Data extend"), or nullptr if unknown.
const char* ReasonNameEn(uint32_t bit);
// All set reasons joined by " | " using the supplied namer (defaults to English).
std::string ReasonsToString(uint32_t reasons, const char* (*namer)(uint32_t) = &ReasonNameEn);

// Short attribute letters, e.g. "D H S" for directory/hidden/system.
std::string AttributesToString(uint32_t attrs);

inline constexpr uint32_t kAttrDirectory = 0x10;

}  // namespace usnlens
