// Win32 window + Direct3D 11 device hosting the Dear ImGui interface.
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shlobj.h>

#include <filesystem>
#include <string>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include "app/ui.h"
#include "core/text.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swapChain = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;
bool g_occluded = false;
UINT g_resizeW = 0, g_resizeH = 0;
float g_pendingDpi = 0.0f;

void CreateRenderTarget() {
  ID3D11Texture2D* back = nullptr;
  g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back));
  if (back) {
    g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
    back->Release();
  }
}

void CleanupRenderTarget() {
  if (g_rtv) {
    g_rtv->Release();
    g_rtv = nullptr;
  }
}

bool CreateDevice(HWND hwnd) {
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 2;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferDesc.RefreshRate.Numerator = 60;
  sd.BufferDesc.RefreshRate.Denominator = 1;
  sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = hwnd;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  D3D_FEATURE_LEVEL got;
  HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                             D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &got,
                                             &g_context);
  if (hr == DXGI_ERROR_UNSUPPORTED)  // no usable GPU (e.g. remote session): software renderer
    hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
                                       D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &got, &g_context);
  if (FAILED(hr)) return false;
  CreateRenderTarget();
  return true;
}

void CleanupDevice() {
  CleanupRenderTarget();
  if (g_swapChain) g_swapChain->Release();
  if (g_context) g_context->Release();
  if (g_device) g_device->Release();
}

LRESULT WINAPI WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
  switch (msg) {
    case WM_SIZE:
      if (wp == SIZE_MINIMIZED) return 0;
      g_resizeW = LOWORD(lp);
      g_resizeH = HIWORD(lp);
      return 0;
    case WM_GETMINMAXINFO: {
      auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
      const float s = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd);
      mmi->ptMinTrackSize = {static_cast<LONG>(900 * s), static_cast<LONG>(560 * s)};
      return 0;
    }
    case WM_DPICHANGED: {
      g_pendingDpi = HIWORD(wp) / 96.0f;
      const RECT* r = reinterpret_cast<RECT*>(lp);
      SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_SYSCOMMAND:
      if ((wp & 0xfff0) == SC_KEYMENU) return 0;  // no ALT application menu
      break;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

std::string FontPath(const wchar_t* file) {
  wchar_t dir[MAX_PATH]{};
  GetWindowsDirectoryW(dir, MAX_PATH);
  const std::filesystem::path p = std::filesystem::path(dir) / L"Fonts" / file;
  return std::filesystem::exists(p) ? usnlens::ToUtf8(p.wstring()) : std::string();
}

usnlens::ui::Fonts LoadFonts() {
  ImGuiIO& io = ImGui::GetIO();
  usnlens::ui::Fonts f;
  ImFontConfig cfg;
  cfg.OversampleH = 2;
  const std::string regular = FontPath(L"segoeui.ttf");
  f.regular = regular.empty() ? io.Fonts->AddFontDefault() : io.Fonts->AddFontFromFileTTF(regular.c_str(), 0, &cfg);
  // Fallbacks for file names in other scripts (glyphs are loaded on demand).
  ImFontConfig merge;
  merge.MergeMode = true;
  for (const wchar_t* fb : {L"seguisym.ttf", L"msyh.ttc", L"malgun.ttf", L"YuGothR.ttc"}) {
    const std::string p = FontPath(fb);
    if (!p.empty() && !regular.empty()) io.Fonts->AddFontFromFileTTF(p.c_str(), 0, &merge);
  }
  const std::string bold = FontPath(L"seguisb.ttf");
  f.bold = bold.empty() ? f.regular : io.Fonts->AddFontFromFileTTF(bold.c_str(), 0, &cfg);
  if (!bold.empty()) {
    for (const wchar_t* fb : {L"seguisym.ttf", L"msyh.ttc"}) {
      const std::string p = FontPath(fb);
      if (!p.empty()) io.Fonts->AddFontFromFileTTF(p.c_str(), 0, &merge);
    }
  }
  return f;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nShow) {
  ImGui_ImplWin32_EnableDpiAwareness();
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

  WNDCLASSEXW wc{sizeof wc, CS_CLASSDC, WndProc, 0, 0, hInst, nullptr, nullptr, nullptr, nullptr,
                 L"UsnLensWindow", nullptr};
  wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
  wc.hIconSm = wc.hIcon;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  RegisterClassExW(&wc);

  POINT origin{0, 0};
  const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY));
  const int w = static_cast<int>(1380 * scale), h = static_cast<int>(840 * scale);
  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"UsnLens", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                              CW_USEDEFAULT, w, h, nullptr, nullptr, hInst, nullptr);
  if (!CreateDevice(hwnd)) {
    CleanupDevice();
    MessageBoxW(nullptr, L"Direct3D 11 is not available on this computer.", L"UsnLens", MB_ICONERROR);
    return 1;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  // Column widths and order are remembered between runs, next to the other settings.
  static std::string iniPath;
  {
    wchar_t* base = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
      const auto dir = std::filesystem::path(base) / L"UsnLens";
      CoTaskMemFree(base);
      std::error_code ec;
      std::filesystem::create_directories(dir, ec);
      iniPath = usnlens::ToUtf8((dir / L"layout.ini").wstring());
    }
  }
  io.IniFilename = iniPath.empty() ? nullptr : iniPath.c_str();

  ImGui::GetStyle().FontSizeBase = 16.0f;
  ImGui_ImplWin32_Init(hwnd);
  ImGui_ImplDX11_Init(g_device, g_context);
  const usnlens::ui::Fonts fonts = LoadFonts();

  const float winScale = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd);
  auto app = std::make_unique<usnlens::ui::App>(hwnd, fonts, winScale);
  app->HandleCommandLine(__argc, __wargv);

  // Dark title bar to match the theme (Windows 10 20H1+ / 11).
  const BOOL darkTitle = TRUE;
  DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &darkTitle, sizeof darkTitle);

  ShowWindow(hwnd, nShow == SW_SHOWMINIMIZED ? SW_SHOWNORMAL : nShow);
  UpdateWindow(hwnd);

  bool done = false;
  int idleFrames = 0;
  while (!done) {
    // When nothing happens, sleep until input arrives instead of drawing 60 frames a second.
    if (idleFrames > 3 && !app->Busy())
      MsgWaitForMultipleObjectsEx(0, nullptr, 500, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    MSG msg;
    bool hadInput = false;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
      hadInput = true;
      if (msg.message == WM_QUIT) done = true;
    }
    if (done) break;
    idleFrames = hadInput ? 0 : idleFrames + 1;

    // Fully covered or minimized: skip drawing, but still run a few frames after input so
    // posted messages (accessibility tools, automation) are handled.
    if (g_occluded && idleFrames > 3 &&
        g_swapChain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
      Sleep(10);
      continue;
    }
    g_occluded = false;
    if (g_resizeW && g_resizeH) {
      CleanupRenderTarget();
      g_swapChain->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
      g_resizeW = g_resizeH = 0;
      CreateRenderTarget();
    }
    if (g_pendingDpi > 0) {
      app->SetDpiScale(g_pendingDpi);
      g_pendingDpi = 0;
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    app->Frame();
    ImGui::Render();
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    const float clear[4] = {bg.x, bg.y, bg.z, 1.0f};
    g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
    g_context->ClearRenderTargetView(g_rtv, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_occluded = g_swapChain->Present(1, 0) == DXGI_STATUS_OCCLUDED;
  }

  app.reset();
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  CleanupDevice();
  DestroyWindow(hwnd);
  UnregisterClassW(wc.lpszClassName, wc.hInstance);
  CoUninitialize();
  return 0;
}
