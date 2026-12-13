#pragma once
#include <imgui.h>

#include "core/reasons.h"

namespace usnlens::ui {

struct Palette {
  ImVec4 accent, accentHover, accentText;
  ImVec4 textDim, textFaint;
  ImVec4 panel, panelBorder;
  ImVec4 warnBg, warnText, errorText, okText;
  ImVec4 category[kCategoryCount];
};

// Applies colors + sizes for the given DPI scale to ImGui's style.
void ApplyTheme(bool dark, float dpiScale);
const Palette& Colors();
ImVec4 PrimaryColor(Primary p);

}  // namespace usnlens::ui
