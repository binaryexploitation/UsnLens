#include "app/theme.h"

namespace usnlens::ui {

namespace {
Palette g_pal;

ImVec4 Hex(unsigned rgb, float a = 1.0f) {
  return ImVec4(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a);
}
}  // namespace

const Palette& Colors() { return g_pal; }

ImVec4 PrimaryColor(Primary p) { return g_pal.category[static_cast<int>(CategoryOfPrimary(p))]; }

void ApplyTheme(bool dark, float dpiScale) {
  ImGuiStyle& s = ImGui::GetStyle();
  const float fontBase = s.FontSizeBase > 0 ? s.FontSizeBase : 16.0f;
  s = ImGuiStyle();
  s.FontSizeBase = fontBase;
  if (dark)
    ImGui::StyleColorsDark(&s);
  else
    ImGui::StyleColorsLight(&s);

  s.WindowPadding = ImVec2(16, 12);
  s.FramePadding = ImVec2(10, 6);
  s.ItemSpacing = ImVec2(8, 8);
  s.ItemInnerSpacing = ImVec2(6, 4);
  s.CellPadding = ImVec2(8, 4);
  s.WindowRounding = 0;
  s.ChildRounding = 8;
  s.FrameRounding = 6;
  s.PopupRounding = 8;
  s.GrabRounding = 6;
  s.TabRounding = 6;
  s.ScrollbarRounding = 8;
  s.ScrollbarSize = 12;
  s.WindowBorderSize = 0;
  s.ChildBorderSize = 1;
  s.PopupBorderSize = 1;
  s.FrameBorderSize = 0;
  s.SelectableTextAlign = ImVec2(0, 0.5f);

  ImVec4* c = s.Colors;
  if (dark) {
    const ImVec4 bg = Hex(0x17191D), panel = Hex(0x1E2126), frame = Hex(0x272B31),
                 frameHi = Hex(0x30353D), border = Hex(0x2F333A);
    c[ImGuiCol_Text] = Hex(0xE6E8EB);
    c[ImGuiCol_TextDisabled] = Hex(0x80868F);
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = Hex(0x23262C);
    c[ImGuiCol_Border] = border;
    c[ImGuiCol_FrameBg] = frame;
    c[ImGuiCol_FrameBgHovered] = frameHi;
    c[ImGuiCol_FrameBgActive] = Hex(0x363C45);
    c[ImGuiCol_Button] = frame;
    c[ImGuiCol_ButtonHovered] = frameHi;
    c[ImGuiCol_ButtonActive] = Hex(0x3A414B);
    c[ImGuiCol_Header] = Hex(0x2B4A6B);
    c[ImGuiCol_HeaderHovered] = Hex(0x283039);
    c[ImGuiCol_HeaderActive] = Hex(0x335A82);
    c[ImGuiCol_TableHeaderBg] = Hex(0x23272D);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = Hex(0xFFFFFF, 0.025f);
    c[ImGuiCol_TableBorderLight] = border;
    c[ImGuiCol_TableBorderStrong] = border;
    c[ImGuiCol_CheckMark] = Hex(0x6AA6F8);
    c[ImGuiCol_SliderGrab] = Hex(0x4A8BE8);
    c[ImGuiCol_PlotHistogram] = Hex(0x4A8BE8);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_Separator] = border;
    c[ImGuiCol_NavCursor] = Hex(0x4A8BE8);
    g_pal.accent = Hex(0x3B7DDD);
    g_pal.accentHover = Hex(0x4A8BE8);
    g_pal.accentText = Hex(0xFFFFFF);
    g_pal.textDim = Hex(0xA3A9B2);
    g_pal.textFaint = Hex(0x6E747D);
    g_pal.panel = panel;
    g_pal.panelBorder = border;
    g_pal.warnBg = Hex(0x3A2F17);
    g_pal.warnText = Hex(0xF2C66D);
    g_pal.errorText = Hex(0xF08080);
    g_pal.okText = Hex(0x7FD19B);
    g_pal.category[0] = Hex(0x4CC38A);  // created
    g_pal.category[1] = Hex(0xF0716B);  // deleted
    g_pal.category[2] = Hex(0xE9B14C);  // renamed
    g_pal.category[3] = Hex(0x6AA6F8);  // modified
    g_pal.category[4] = Hex(0xB59CE6);  // attributes
    g_pal.category[5] = Hex(0x8E959E);  // other
  } else {
    const ImVec4 bg = Hex(0xF4F5F7), panel = Hex(0xFFFFFF), frame = Hex(0xEDEFF2),
                 frameHi = Hex(0xE3E6EA), border = Hex(0xDCDFE4);
    c[ImGuiCol_Text] = Hex(0x1F2328);
    c[ImGuiCol_TextDisabled] = Hex(0x8A9099);
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = Hex(0xFFFFFF);
    c[ImGuiCol_Border] = border;
    c[ImGuiCol_FrameBg] = frame;
    c[ImGuiCol_FrameBgHovered] = frameHi;
    c[ImGuiCol_FrameBgActive] = Hex(0xD9DDE2);
    c[ImGuiCol_Button] = frame;
    c[ImGuiCol_ButtonHovered] = frameHi;
    c[ImGuiCol_ButtonActive] = Hex(0xD3D8DE);
    c[ImGuiCol_Header] = Hex(0xD6E6FB);
    c[ImGuiCol_HeaderHovered] = Hex(0xEEF3F9);
    c[ImGuiCol_HeaderActive] = Hex(0xC6DBF7);
    c[ImGuiCol_TableHeaderBg] = Hex(0xF6F7F9);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = Hex(0x000000, 0.022f);
    c[ImGuiCol_TableBorderLight] = border;
    c[ImGuiCol_TableBorderStrong] = border;
    c[ImGuiCol_CheckMark] = Hex(0x2867C7);
    c[ImGuiCol_SliderGrab] = Hex(0x2F74D0);
    c[ImGuiCol_PlotHistogram] = Hex(0x2F74D0);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_Separator] = border;
    c[ImGuiCol_NavCursor] = Hex(0x2F74D0);
    g_pal.accent = Hex(0x2F6FD0);
    g_pal.accentHover = Hex(0x3B7DDD);
    g_pal.accentText = Hex(0xFFFFFF);
    g_pal.textDim = Hex(0x5D646E);
    g_pal.textFaint = Hex(0x8A9099);
    g_pal.panel = panel;
    g_pal.panelBorder = border;
    g_pal.warnBg = Hex(0xFFF4DB);
    g_pal.warnText = Hex(0x7A5300);
    g_pal.errorText = Hex(0xC23B3B);
    g_pal.okText = Hex(0x1E7D45);
    g_pal.category[0] = Hex(0x1E8A52);
    g_pal.category[1] = Hex(0xD03A3A);
    g_pal.category[2] = Hex(0xB37400);
    g_pal.category[3] = Hex(0x2867C7);
    g_pal.category[4] = Hex(0x7A55C2);
    g_pal.category[5] = Hex(0x7B828C);
  }
  s.ScaleAllSizes(dpiScale);
  s.FontScaleDpi = dpiScale;
}

}  // namespace usnlens::ui
