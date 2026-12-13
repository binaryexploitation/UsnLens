#include "app/i18n.h"

#include <windows.h>

namespace usnlens::ui {

namespace {
Lang g_lang = Lang::En;

const char* const kEn[] = {
#define X(key, en, ro) en,
#include "app/strings.inc"
#undef X
};
const char* const kRo[] = {
#define X(key, en, ro) ro,
#include "app/strings.inc"
#undef X
};
static_assert(sizeof(kEn) / sizeof(kEn[0]) == static_cast<size_t>(S::Count));

const char* ReasonRo(uint32_t bit) {
  switch (bit) {
    case reason::DataOverwrite: return "Date suprascrise";
    case reason::DataExtend: return "Date adăugate";
    case reason::DataTruncation: return "Date trunchiate";
    case reason::NamedDataOverwrite: return "Flux numit suprascris";
    case reason::NamedDataExtend: return "Flux numit extins";
    case reason::NamedDataTruncation: return "Flux numit trunchiat";
    case reason::FileCreate: return "Fișier creat";
    case reason::FileDelete: return "Fișier șters";
    case reason::EaChange: return "Atribute extinse (EA) schimbate";
    case reason::SecurityChange: return "Securitate schimbată";
    case reason::RenameOldName: return "Redenumire: nume vechi";
    case reason::RenameNewName: return "Redenumire: nume nou";
    case reason::IndexableChange: return "Indexare schimbată";
    case reason::BasicInfoChange: return "Informații de bază schimbate";
    case reason::HardLinkChange: return "Hard link schimbat";
    case reason::CompressionChange: return "Compresie schimbată";
    case reason::EncryptionChange: return "Criptare schimbată";
    case reason::ObjectIdChange: return "Object ID schimbat";
    case reason::ReparsePointChange: return "Reparse point schimbat";
    case reason::StreamChange: return "Flux adăugat/eliminat";
    case reason::TransactedChange: return "Modificare tranzacțională";
    case reason::IntegrityChange: return "Integritate schimbată";
    case reason::DesiredStorageClassChange: return "Clasă de stocare schimbată";
    case reason::Close: return "Închis";
    default: return nullptr;
  }
}
}  // namespace

void SetLang(Lang l) { g_lang = l; }
Lang GetLang() { return g_lang; }

Lang DefaultLang() {
  return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ROMANIAN ? Lang::Ro : Lang::En;
}

const char* T(S s) {
  const auto i = static_cast<size_t>(s);
  return g_lang == Lang::Ro ? kRo[i] : kEn[i];
}

const char* CategoryName(Category c) {
  static const S keys[] = {S::CCreated, S::CDeleted,  S::CRenamed,
                           S::CModified, S::CMetadata, S::COther};
  return T(keys[static_cast<int>(c)]);
}

const char* PrimaryName(Primary p) {
  static const S keys[] = {S::PDeleted,  S::PCreated,  S::PRenamedFrom, S::PRenamedTo,
                           S::PModified, S::PMetadata, S::PClosed};
  return T(keys[static_cast<int>(p)]);
}

const char* ReasonName(uint32_t bit) {
  if (g_lang == Lang::Ro)
    if (const char* r = ReasonRo(bit)) return r;
  return ReasonNameEn(bit);
}

}  // namespace usnlens::ui
