// UI text in English and Romanian.
#pragma once
#include "core/reasons.h"

namespace usnlens::ui {

enum class Lang : int { En = 0, Ro = 1 };

enum class S : int {
#define X(key, en, ro) key,
#include "app/strings.inc"
#undef X
  Count
};

void SetLang(Lang l);
Lang GetLang();
Lang DefaultLang();  // from the Windows display language

const char* T(S s);
const char* CategoryName(Category c);
const char* PrimaryName(Primary p);
const char* ReasonName(uint32_t bit);  // translated name of one USN_REASON_* bit

}  // namespace usnlens::ui
