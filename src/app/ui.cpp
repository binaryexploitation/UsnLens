#include "app/ui.h"

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>

#include "app/i18n.h"
#include "app/theme.h"
#include "core/csv.h"
#include "core/snapshot.h"
#include "core/text.h"
#include "core/timefmt.h"

namespace usnlens::ui {

namespace {

double Now() { return ImGui::GetTime(); }
float Em() { return ImGui::GetFontSize(); }

template <typename... A>
std::string Fmt(const char* fmt, A... args) {
  char buf[1024];
  std::snprintf(buf, sizeof buf, fmt, args...);
  return buf;
}

ImU32 U32(const ImVec4& v, float alphaMul = 1.0f) {
  return ImGui::GetColorU32(ImVec4(v.x, v.y, v.z, v.w * alphaMul));
}

void TextDim(const char* s) {
  ImGui::PushStyleColor(ImGuiCol_Text, Colors().textDim);
  ImGui::TextUnformatted(s);
  ImGui::PopStyleColor();
}

void Tooltip(const char* s) {
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(Em() * 28);
    ImGui::TextUnformatted(s);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
  }
}

bool PrimaryButton(const char* label, bool enabled = true) {
  const Palette& p = Colors();
  ImGui::BeginDisabled(!enabled);
  ImGui::PushStyleColor(ImGuiCol_Button, p.accent);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, p.accentHover);
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, p.accent);
  ImGui::PushStyleColor(ImGuiCol_Text, p.accentText);
  const bool r = ImGui::Button(label);
  ImGui::PopStyleColor(4);
  ImGui::EndDisabled();
  return r;
}

// Colored dot followed by text, vertically centered on the current line.
void DotText(const ImVec4& color, const char* text) {
  const float r = Em() * 0.22f;
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const float h = ImGui::GetTextLineHeight();
  ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(pos.x + r, pos.y + h * 0.5f), r, U32(color));
  ImGui::Dummy(ImVec2(r * 2, h));
  ImGui::SameLine(0, Em() * 0.4f);
  ImGui::TextUnformatted(text);
}

void RightAlignedText(const char* text, const ImVec4* color = nullptr) {
  const float w = ImGui::CalcTextSize(text).x;
  const float avail = ImGui::GetContentRegionAvail().x;
  if (avail > w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - w);
  if (color)
    ImGui::TextColored(*color, "%s", text);
  else
    ImGui::TextUnformatted(text);
}

std::filesystem::path SettingsDir() {
  wchar_t* base = nullptr;
  std::filesystem::path dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
    dir = std::filesystem::path(base) / L"UsnLens";
    CoTaskMemFree(base);
  }
  return dir;
}

std::string VolumeLabel(const VolumeEntry& v) {
  std::string s = ToUtf8(v.root.substr(0, 2));
  if (!v.label.empty()) s += "  " + v.label;
  s += "  ·  " + v.fileSystem;
  if (!v.hasJournal) return s + "  ·  " + Fmt(T(S::NoJournalFs), v.fileSystem.c_str());
  if (v.totalBytes)
    s += "  ·  " + Fmt(T(S::FreeOf), FormatSize(static_cast<long long>(v.freeBytes)).c_str(),
                       FormatSize(static_cast<long long>(v.totalBytes)).c_str());
  return s;
}

const S kPhaseTitle[] = {S::Phase1, S::Phase2, S::Phase3, S::Phase4, S::Phase5, S::Phase6};
const S kPhaseDesc[] = {S::PhaseDesc1, S::PhaseDesc2, S::PhaseDesc3,
                        S::PhaseDesc4, S::PhaseDesc5, S::PhaseDesc6};

std::string ErrorMessage(ScanError e, unsigned long w) {
  switch (e) {
    case ScanError::AccessDenied: return T(S::ErrAccessDenied);
    case ScanError::OpenVolume: return Fmt(T(S::ErrOpenVolume), w);
    case ScanError::NotSupported: return T(S::ErrNotSupported);
    case ScanError::JournalNotActive: return T(S::ErrJournalOff);
    case ScanError::QueryJournal: return Fmt(T(S::ErrQuery), w);
    case ScanError::ReadJournal: return Fmt(T(S::ErrRead), w);
    case ScanError::Cancelled: return T(S::Cancelled);
    default: return {};
  }
}

// Common Open/Save dialog. Returns an empty string when cancelled.
std::wstring FileDialog(HWND owner, bool save, S filterLabel, const wchar_t* pattern,
                        const wchar_t* ext, const std::wstring& suggested) {
  wchar_t file[MAX_PATH]{};
  wcsncpy_s(file, suggested.c_str(), _TRUNCATE);
  std::wstring filter = ToWide(T(filterLabel));
  filter.push_back(L'\0');
  filter += pattern;
  filter.push_back(L'\0');
  filter.push_back(L'\0');
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof ofn;
  ofn.hwndOwner = owner;
  ofn.lpstrFilter = filter.c_str();
  ofn.lpstrFile = file;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrDefExt = ext;
  ofn.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST);
  const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
  return ok ? std::wstring(file) : std::wstring();
}

std::wstring SuggestedName(const std::wstring& volume, const wchar_t* ext) {
  std::string stamp = FormatLocal(NowFiletime());
  std::replace(stamp.begin(), stamp.end(), ':', '-');
  std::replace(stamp.begin(), stamp.end(), ' ', '_');
  return L"usnlens-" + (volume.empty() ? std::wstring(L"x") : volume.substr(0, 1)) + L"-" + ToWide(stamp) + ext;
}

}  // namespace

// ---------------------------------------------------------------------------------------

App::App(HWND hwnd, Fonts fonts, float dpiScale) : hwnd_(hwnd), fonts_(fonts), dpi_(dpiScale) {
  SetLang(DefaultLang());
  LoadSettings();
  ApplyTheme(dark_, dpi_);
  elevated_ = IsProcessElevated();
  if (elevated_) EnableBackupPrivilege();
  RefreshVolumes();
}

App::~App() {
  if (progress_) progress_->cancel = true;
  if (worker_.joinable()) worker_.join();
}

void App::SetDpiScale(float s) {
  dpi_ = s;
  ApplyTheme(dark_, dpi_);
}

void App::LoadSettings() {
  const auto file = (SettingsDir() / L"settings.ini").wstring();
  dark_ = GetPrivateProfileIntW(L"ui", L"dark", 1, file.c_str()) != 0;
  showFolders_ = GetPrivateProfileIntW(L"ui", L"folders", 1, file.c_str()) != 0;
  showDetails_ = GetPrivateProfileIntW(L"ui", L"details", 1, file.c_str()) != 0;
  const int lang = GetPrivateProfileIntW(L"ui", L"lang", -1, file.c_str());
  if (lang == 0 || lang == 1) SetLang(static_cast<Lang>(lang));
}

void App::SaveSettings() const {
  const auto dir = SettingsDir();
  if (dir.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  const auto file = (dir / L"settings.ini").wstring();
  WritePrivateProfileStringW(L"ui", L"dark", dark_ ? L"1" : L"0", file.c_str());
  WritePrivateProfileStringW(L"ui", L"folders", showFolders_ ? L"1" : L"0", file.c_str());
  WritePrivateProfileStringW(L"ui", L"details", showDetails_ ? L"1" : L"0", file.c_str());
  WritePrivateProfileStringW(L"ui", L"lang", GetLang() == Lang::Ro ? L"1" : L"0", file.c_str());
}

void App::RefreshVolumes() {
  std::wstring previous = (volIdx_ >= 0 && volIdx_ < static_cast<int>(volumes_.size()))
                              ? volumes_[static_cast<size_t>(volIdx_)].root
                              : std::wstring();
  if (previous.empty()) {
    wchar_t win[MAX_PATH]{};
    GetSystemWindowsDirectoryW(win, MAX_PATH);
    previous = std::wstring(win, 2) + L"\\";
  }
  volumes_ = ListVolumes();
  volIdx_ = -1;
  for (size_t i = 0; i < volumes_.size(); ++i)
    if (_wcsicmp(volumes_[i].root.c_str(), previous.c_str()) == 0 && volumes_[i].hasJournal)
      volIdx_ = static_cast<int>(i);
  for (size_t i = 0; volIdx_ < 0 && i < volumes_.size(); ++i)
    if (volumes_[i].hasJournal) volIdx_ = static_cast<int>(i);
}

void App::SetStatus(std::string msg, bool error) {
  status_ = std::move(msg);
  statusError_ = error;
  statusUntil_ = Now() + 6.0;
}

// ---------------------------------------------------------------------------------------
// Scanning

void App::StartScan() {
  if (scanning_ || volIdx_ < 0) return;
  if (worker_.joinable()) worker_.join();
  progress_ = std::make_unique<ScanProgress>();
  {
    std::lock_guard lk(mu_);
    finished_.reset();
  }
  scanning_ = true;
  scanStarted_ = Now();
  lastError_ = ScanError::None;
  const std::wstring root = volumes_[static_cast<size_t>(volIdx_)].root;
  ScanProgress* p = progress_.get();
  HWND hwnd = hwnd_;
  worker_ = std::thread([this, root, p, hwnd] {
    ScanResult r = ScanVolume(root, *p);
    {
      std::lock_guard lk(mu_);
      finished_ = std::move(r);
    }
    PostMessageW(hwnd, WM_NULL, 0, 0);  // wake the UI loop
  });
}

void App::PollScan() {
  if (!scanning_) return;
  std::optional<ScanResult> done;
  {
    std::lock_guard lk(mu_);
    if (finished_) done = std::move(finished_);
    finished_.reset();
  }
  if (!done) return;
  worker_.join();
  scanning_ = false;
  if (done->error != ScanError::None) {
    lastError_ = done->error;
    lastWin32_ = done->win32Error;
    return;
  }
  AdoptJournal(std::move(done->journal));
  openedFile_.clear();
  SetStatus(Fmt(T(S::ScanDone), FormatCount(j_->records.size()).c_str(), Now() - scanStarted_));
}

void App::Requery() {
  if (!j_) return;
  Filter f;
  f.text = search_;
  f.scope = static_cast<TextScope>(scope_);
  f.type = static_cast<TypeFilter>(type_);
  f.live = static_cast<LiveFilter>(live_);
  f.closeOnly = closeOnly_;
  f.categories = cats_;
  fromBad_ = toBad_ = false;
  if (from_[0]) {
    if (auto t = ParseLocal(from_))
      f.from = t->filetime;
    else
      fromBad_ = true;
  }
  if (to_[0]) {
    if (auto t = ParseLocal(to_))
      f.to = t->filetime + (t->dateOnly ? kTicksPerDay - 1 : kTicksPerSecond - 1);
    else
      toBad_ = true;
  }
  if (folderNode_ > 0 && folderNode_ < tree_.size()) {
    if (tree_[folderNode_].unknownGroup)
      f.unknownFoldersOnly = true;
    else
      f.folder = tree_[folderNode_].path;
  }
  f.fileIndex = fileFilter_;
  const auto t0 = std::chrono::steady_clock::now();
  q_ = RunQuery(*j_, f, sort_);
  queryMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  dirty_ = false;
}

void App::ResetFilters() {
  search_[0] = from_[0] = to_[0] = 0;
  scope_ = type_ = live_ = 0;
  closeOnly_ = false;
  cats_ = kAllCategories;
  folderNode_ = 0;
  fileFilter_.reset();
  dirty_ = true;
}

// ---------------------------------------------------------------------------------------
// Selection and actions

void App::Select(int64_t rec, bool scroll) {
  selected_ = rec;
  scrollToSelection_ = scroll;
}

void App::MoveSelection(int delta) {
  if (q_.rows.empty()) return;
  int64_t pos = -1;
  if (selected_ >= 0) {
    auto it = std::find(q_.rows.begin(), q_.rows.end(), static_cast<uint32_t>(selected_));
    if (it != q_.rows.end()) pos = it - q_.rows.begin();
  }
  int64_t next = pos < 0 ? (delta > 0 ? 0 : static_cast<int64_t>(q_.rows.size()) - 1) : pos + delta;
  next = std::clamp<int64_t>(next, 0, static_cast<int64_t>(q_.rows.size()) - 1);
  Select(q_.rows[static_cast<size_t>(next)], true);
}

std::string App::FolderText(const Folder& f) const {
  if (f.source == PathSource::Unknown) return std::string(T(S::UnknownFolder)) + " " + HexId(f.id.lo, f.id.hi);
  if (f.path.starts_with("<?>")) return "\xE2\x80\xA6" + f.path.substr(3);  // "…\Old\Deep"
  return f.path;
}

std::string App::RowText(uint32_t idx) const {
  const Record& r = j_->records[idx];
  const FileEntry& fe = j_->files[r.file];
  return FormatLocal(r.time) + "\t" + PrimaryName(r.primary) + "\t" + std::string(j_->Name(r)) +
         "\t" + FolderText(j_->folders[r.folder]) + "\t" + FormatSize(fe.size) + "\t" +
         ReasonsToString(r.reason, &ReasonName) + "\t" + std::to_string(r.usn);
}

void App::OpenFolderOf(uint32_t idx) {
  const Record& r = j_->records[idx];
  const Folder& f = j_->folders[r.folder];
  std::wstring target;
  // Select the file itself when it still exists, otherwise just open its folder.
  if (static_cast<int64_t>(idx) == detailsFor_ && liveInfo_.exists && !liveInfo_.path.empty())
    target = ToWide(liveInfo_.path);
  else if (j_->files[r.file].state == LiveState::Exists && f.source == PathSource::Resolved)
    target = ToWide(j_->FullPath(r));
  else if (f.source == PathSource::Resolved)
    target = ToWide(f.path);
  if (target.empty()) return;
  if (PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(target.c_str())) {
    SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
    ILFree(pidl);
  } else {
    ShellExecuteW(nullptr, L"open", ToWide(f.path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }
}

void App::ExportCsv() {
  if (!j_ || scanning_) return;
  const std::wstring file = FileDialog(hwnd_, true, S::CsvFilter, L"*.csv", L"csv",
                                       SuggestedName(j_->info.volume, L".csv"));
  if (file.empty()) return;

  CsvLabels labels;
  labels.event = [](Primary p) { return std::string(PrimaryName(p)); };
  labels.reasons = [](uint32_t r) { return ReasonsToString(r, &ReasonName); };
  labels.unknownFolder = [this](const Folder& f) { return FolderText(f); };
  std::string err;
  if (WriteCsvFile(file, *j_, q_.rows, labels, &err))
    SetStatus(Fmt(T(S::Exported), FormatCount(q_.rows.size()).c_str(), ToUtf8(file).c_str()));
  else
    SetStatus(Fmt(T(S::ExportFailed), err.c_str()), true);
}

void App::AdoptJournal(std::unique_ptr<Journal> j) {
  j_ = std::move(j);
  tree_ = BuildFolderTree(*j_);
  folderNode_ = 0;
  fileFilter_.reset();
  selected_ = detailsFor_ = -1;
  dirty_ = true;
}

void App::SaveScan() {
  if (!j_ || scanning_) return;
  const std::wstring file = FileDialog(hwnd_, true, S::ScanFilter, L"*.usnlens", L"usnlens",
                                       SuggestedName(j_->info.volume, L".usnlens"));
  if (file.empty()) return;
  std::string err;
  if (SaveSnapshotFile(file, *j_, &err))
    SetStatus(Fmt(T(S::Saved), ToUtf8(file).c_str()));
  else
    SetStatus(Fmt(T(S::ExportFailed), err.c_str()), true);
}

void App::OpenScan() {
  if (scanning_) return;
  const std::wstring file = FileDialog(hwnd_, false, S::ScanFilter, L"*.usnlens", L"usnlens", L"");
  if (!file.empty()) LoadScanFile(file);
}

void App::LoadScanFile(const std::wstring& path) {
  std::string err;
  auto j = LoadSnapshotFile(path, &err);
  if (!j) {
    SetStatus(Fmt(T(S::OpenFailed), err.c_str()), true);
    return;
  }
  AdoptJournal(std::move(j));
  openedFile_ = path;
  lastError_ = ScanError::None;
}

void App::HandleCommandLine(int argc, wchar_t** argv) {
  // A single plain argument is a saved scan (drag-and-drop onto the .exe, "Open with").
  if (argc == 2 && argv[1][0] != L'-') {
    LoadScanFile(argv[1]);
    return;
  }
  for (int i = 1; i + 1 < argc; ++i) {
    const std::wstring a = argv[i];
    if (a == L"--open") {
      LoadScanFile(argv[++i]);
    } else if (a == L"--scan") {
      std::wstring root = argv[++i];
      if (root.size() == 1) root += L":";
      if (root.size() == 2) root += L"\\";
      for (size_t v = 0; v < volumes_.size(); ++v)
        if (_wcsicmp(volumes_[v].root.c_str(), root.c_str()) == 0 && volumes_[v].hasJournal)
          volIdx_ = static_cast<int>(v);
      StartScan();
    }
  }
}

void App::RestartElevated() {
  wchar_t self[MAX_PATH]{};
  GetModuleFileNameW(nullptr, self, MAX_PATH);
  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof sei;
  sei.lpVerb = L"runas";
  sei.lpFile = self;
  sei.nShow = SW_SHOWNORMAL;
  if (ShellExecuteExW(&sei)) PostQuitMessage(0);
}

// ---------------------------------------------------------------------------------------
// Frame

void App::Frame() {
  PollScan();

  if (ImGui::Shortcut(ImGuiKey_F5, ImGuiInputFlags_RouteGlobal)) StartScan();
  if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_E, ImGuiInputFlags_RouteGlobal)) ExportCsv();
  if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_F, ImGuiInputFlags_RouteGlobal)) focusSearch_ = true;
  if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, ImGuiInputFlags_RouteGlobal)) OpenScan();
  if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) SaveScan();
  if (j_ && !scanning_ && !ImGui::GetIO().WantTextInput) {
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) MoveSelection(1);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) MoveSelection(-1);
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) MoveSelection(20);
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) MoveSelection(-20);
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) MoveSelection(-static_cast<int>(q_.rows.size()));
    if (ImGui::IsKeyPressed(ImGuiKey_End, false)) MoveSelection(static_cast<int>(q_.rows.size()));
  }

  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->WorkPos);
  ImGui::SetNextWindowSize(vp->WorkSize);
  ImGui::Begin("##main", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoBringToFrontOnFocus |  // saved: keeps column widths/order/sort
                   ImGuiWindowFlags_NoScrollWithMouse);

  DrawHeader();
  if (!elevated_) DrawElevationBanner();
  DrawToolbar();

  if (scanning_) {
    DrawProgress();
  } else if (!j_) {
    DrawEmptyState();
  } else {
    DrawFilters();
    if (dirty_) Requery();
    const float statusH = ImGui::GetFrameHeight();
    DrawMain(ImGui::GetContentRegionAvail().y - statusH - ImGui::GetStyle().ItemSpacing.y);
  }
  if (!scanning_ && j_) DrawStatusBar();
  ImGui::End();
}

void App::DrawHeader() {
  const float rightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
  ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.35f);
  ImGui::TextUnformatted("UsnLens");
  ImGui::PopFont();
  ImGui::SameLine(0, Em() * 0.8f);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Em() * 0.25f);
  TextDim(T(S::AppTagline));

  // Right side: read-only badge + view menu.
  const char* viewLabel = T(S::View);
  const float viewW = ImGui::CalcTextSize(viewLabel).x + ImGui::GetStyle().FramePadding.x * 2;
  const float badgeW = ImGui::CalcTextSize(T(S::ReadOnly)).x + Em();
  ImGui::SameLine(rightEdge - viewW - badgeW - Em());
  {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 ts = ImGui::CalcTextSize(T(S::ReadOnly));
    const float h = ImGui::GetFrameHeight();
    const ImVec2 a(p.x, p.y + (h - ts.y - Em() * 0.3f) * 0.5f - Em() * 0.15f);
    const ImVec2 b(a.x + ts.x + Em(), a.y + ts.y + Em() * 0.3f);
    ImGui::GetWindowDrawList()->AddRectFilled(a, b, U32(Colors().category[0], 0.15f), Em());
    ImGui::GetWindowDrawList()->AddText(ImVec2(a.x + Em() * 0.5f, a.y + Em() * 0.15f),
                                        U32(Colors().category[0]), T(S::ReadOnly));
    ImGui::Dummy(ImVec2(b.x - a.x, ts.y));
  }
  ImGui::SameLine(0, Em() * 0.6f);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Em() * 0.25f);
  if (ImGui::Button(viewLabel)) ImGui::OpenPopup("view");
  bool openAbout = false;
  if (ImGui::BeginPopup("view")) {
    bool changed = false;
    changed |= ImGui::MenuItem(T(S::DarkTheme), nullptr, &dark_);
    changed |= ImGui::MenuItem(T(S::FoldersPanel), nullptr, &showFolders_);
    changed |= ImGui::MenuItem(T(S::DetailsPanel), nullptr, &showDetails_);
    ImGui::Separator();
    TextDim(T(S::Language));
    if (ImGui::MenuItem("English", nullptr, GetLang() == Lang::En)) {
      SetLang(Lang::En);
      changed = true;
    }
    if (ImGui::MenuItem("Română", nullptr, GetLang() == Lang::Ro)) {
      SetLang(Lang::Ro);
      changed = true;
    }
    ImGui::Separator();
    if (ImGui::MenuItem(T(S::About))) openAbout = true;
    if (changed) {
      ApplyTheme(dark_, dpi_);
      SaveSettings();
    }
    ImGui::EndPopup();
  }
  if (openAbout) ImGui::OpenPopup("##about");
  DrawAbout();
  ImGui::Spacing();
}

void App::DrawAbout() {
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(Em() * 30, 0), ImGuiCond_Appearing);
  if (!ImGui::BeginPopupModal("##about", nullptr,
                              ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                  ImGuiWindowFlags_AlwaysAutoResize))
    return;
  ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.35f);
  ImGui::TextUnformatted("UsnLens");
  ImGui::PopFont();
  TextDim(Fmt(T(S::AboutVersion), USNLENS_VERSION).c_str());
  ImGui::Spacing();
  ImGui::PushTextWrapPos(Em() * 30);
  ImGui::TextUnformatted(T(S::AboutBody));
  ImGui::Spacing();
  ImGui::TextColored(Colors().category[0], "%s", T(S::AboutReadOnly));
  ImGui::Spacing();
  TextDim(T(S::AboutCredits));
  TextDim(T(S::AboutLicense));
  ImGui::PopTextWrapPos();
  ImGui::Spacing();
  ImGui::Separator();
  ImGui::Spacing();
  if (ImGui::Button(T(S::AboutSource)))
    ShellExecuteW(nullptr, L"open", L"https://github.com/binaryexploitation/UsnLens", nullptr, nullptr,
                  SW_SHOWNORMAL);
  ImGui::SameLine();
  if (PrimaryButton(T(S::Close)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

void App::DrawElevationBanner() {
  const Palette& p = Colors();
  ImGui::PushStyleColor(ImGuiCol_ChildBg, p.warnBg);
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
  ImGui::BeginChild("elev", ImVec2(0, 0),
                    ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
  const float bannerRight = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
  ImGui::PushStyleColor(ImGuiCol_Text, p.warnText);
  ImGui::PushFont(fonts_.bold, 0.0f);
  ImGui::TextUnformatted(T(S::NotElevatedTitle));
  ImGui::PopFont();
  ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x - Em() * 14);
  ImGui::TextUnformatted(T(S::NotElevatedBody));
  ImGui::TextUnformatted(T(S::OpenSavedHint));
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::SameLine(bannerRight -
                  ImGui::CalcTextSize(T(S::RestartAdmin)).x - ImGui::GetStyle().FramePadding.x * 2);
  if (PrimaryButton(T(S::RestartAdmin))) RestartElevated();
  ImGui::EndChild();
  ImGui::PopStyleColor(2);
}

void App::DrawToolbar() {
  const float toolbarRight = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
  ImGui::AlignTextToFramePadding();
  TextDim(T(S::Drive));
  ImGui::SameLine();
  ImGui::SetNextItemWidth(Em() * 24);
  ImGui::BeginDisabled(scanning_);
  const std::string preview =
      volIdx_ >= 0 ? VolumeLabel(volumes_[static_cast<size_t>(volIdx_)]) : T(S::NoDrives);
  if (ImGui::BeginCombo("##drive", preview.c_str())) {
    for (size_t i = 0; i < volumes_.size(); ++i) {
      const auto& v = volumes_[i];
      ImGui::BeginDisabled(!v.hasJournal);
      if (ImGui::Selectable(VolumeLabel(v).c_str(), static_cast<int>(i) == volIdx_))
        volIdx_ = static_cast<int>(i);
      ImGui::EndDisabled();
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::Button(T(S::Refresh))) RefreshVolumes();
  Tooltip(T(S::RefreshTip));
  ImGui::EndDisabled();

  ImGui::SameLine();
  if (scanning_) {
    if (ImGui::Button(T(S::Cancel)) && progress_) progress_->cancel = true;
  } else {
    if (PrimaryButton(j_ ? T(S::ScanAgain) : T(S::Scan), volIdx_ >= 0)) StartScan();
    Tooltip("F5");
  }

  if (!scanning_) {
    const ImGuiStyle& st = ImGui::GetStyle();
    auto bw = [&](S s) { return ImGui::CalcTextSize(T(s)).x + st.FramePadding.x * 2; };
    const float w = bw(S::OpenScan) + (j_ ? bw(S::SaveScan) + bw(S::ExportCsv) + st.ItemSpacing.x * 2 : 0);
    ImGui::SameLine(toolbarRight - w);
    if (ImGui::Button(T(S::OpenScan))) OpenScan();
    Tooltip(T(S::OpenScanTip));
    if (j_) {
      ImGui::SameLine();
      if (ImGui::Button(T(S::SaveScan))) SaveScan();
      Tooltip(T(S::SaveScanTip));
      ImGui::SameLine();
      if (ImGui::Button(T(S::ExportCsv))) ExportCsv();
      Tooltip(T(S::ExportTip));
    }
  }
  ImGui::Spacing();
}

void App::DrawProgress() {
  const int phase = progress_ ? progress_->phase.load() : 0;
  const int step = std::clamp(phase, 1, kScanSteps);
  const double frac = progress_ ? progress_->fraction.load() : 0.0;
  const float overall = static_cast<float>((step - 1 + std::clamp(frac, 0.0, 1.0)) / kScanSteps);

  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float w = std::min(avail.x, Em() * 34);
  ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (avail.x - w) * 0.5f,
                             ImGui::GetCursorPosY() + avail.y * 0.28f));
  ImGui::BeginChild("progress", ImVec2(w, 0),
                    ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders |
                        ImGuiChildFlags_AlwaysUseWindowPadding);
  TextDim(Fmt(T(S::StepOf), step, kScanSteps).c_str());
  ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.15f);
  ImGui::TextUnformatted(T(kPhaseTitle[step - 1]));
  ImGui::PopFont();
  ImGui::PushTextWrapPos(0);
  TextDim(T(kPhaseDesc[step - 1]));
  ImGui::PopTextWrapPos();
  ImGui::Spacing();
  ImGui::ProgressBar(overall, ImVec2(-1, Em() * 0.5f), "");
  if (progress_ && progress_->records > 0)
    TextDim(Fmt(T(S::RecordsRead), FormatCount(progress_->records.load()).c_str()).c_str());
  ImGui::Spacing();
  if (ImGui::Button(T(S::Cancel))) progress_->cancel = true;
  ImGui::EndChild();
}

void App::DrawEmptyState() {
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float w = std::min(avail.x, Em() * 36);
  ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (avail.x - w) * 0.5f,
                             ImGui::GetCursorPosY() + avail.y * 0.22f));
  ImGui::BeginChild("empty", ImVec2(w, 0),
                    ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders |
                        ImGuiChildFlags_AlwaysUseWindowPadding);
  if (lastError_ != ScanError::None) {
    ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.15f);
    ImGui::TextColored(lastError_ == ScanError::Cancelled ? Colors().textDim : Colors().errorText,
                       "%s", lastError_ == ScanError::Cancelled ? T(S::Cancelled) : T(S::ScanFailed));
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0);
    if (lastError_ != ScanError::Cancelled)
      ImGui::TextUnformatted(ErrorMessage(lastError_, lastWin32_).c_str());
    ImGui::PopTextWrapPos();
    ImGui::Separator();
  }
  ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.15f);
  ImGui::TextUnformatted(T(S::EmptyTitle));
  ImGui::PopFont();
  ImGui::PushTextWrapPos(0);
  TextDim(T(S::EmptyBody1));
  TextDim(T(S::EmptyBody2));
  ImGui::PopTextWrapPos();
  ImGui::Spacing();
  if (PrimaryButton(T(S::Scan), volIdx_ >= 0)) StartScan();
  ImGui::SameLine();
  if (ImGui::Button(T(S::OpenScan))) OpenScan();
  Tooltip(T(S::OpenScanTip));
  ImGui::Spacing();
  ImGui::PushStyleColor(ImGuiCol_Text, Colors().textFaint);
  ImGui::PushTextWrapPos(0);
  ImGui::TextUnformatted(T(S::Shortcuts));
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::EndChild();
}

bool App::CategoryChip(Category c, uint32_t count) {
  const Palette& p = Colors();
  const bool on = (cats_ & CategoryBit(c)) != 0;
  const std::string label = std::string(CategoryName(c)) + "  " + FormatCount(count);
  const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
  const float padX = Em() * 0.7f, dot = Em() * 0.25f, gap = Em() * 0.45f;
  const ImVec2 size(padX * 2 + dot * 2 + gap + ts.x, ImGui::GetFrameHeight());
  ImGui::PushID(static_cast<int>(c));
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const bool clicked = ImGui::InvisibleButton("chip", size);
  const bool hovered = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec4 col = p.category[static_cast<int>(c)];
  const ImVec2 end(pos.x + size.x, pos.y + size.y);
  if (on) {
    dl->AddRectFilled(pos, end, U32(col, hovered ? 0.26f : 0.18f), size.y * 0.5f);
  } else {
    dl->AddRectFilled(pos, end, ImGui::GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg),
                      size.y * 0.5f);
  }
  const float cy = pos.y + size.y * 0.5f;
  dl->AddCircleFilled(ImVec2(pos.x + padX + dot, cy), dot, U32(col, on ? 1.0f : 0.35f));
  dl->AddText(ImVec2(pos.x + padX + dot * 2 + gap, cy - ts.y * 0.5f),
              on ? ImGui::GetColorU32(ImGuiCol_Text) : U32(p.textFaint), label.c_str());
  Tooltip(T(S::CatTip));
  ImGui::PopID();
  if (clicked) {
    if (ImGui::GetIO().KeyCtrl)
      cats_ = CategoryBit(c);
    else
      cats_ ^= CategoryBit(c);
  }
  return clicked;
}

void App::DrawFilters() {
  const Palette& p = Colors();
  const float em = Em();

  // Row 1: search and selectors.
  if (focusSearch_) {
    ImGui::SetKeyboardFocusHere();
    focusSearch_ = false;
  }
  ImGui::SetNextItemWidth(std::max(em * 16, ImGui::GetContentRegionAvail().x * 0.32f));
  if (ImGui::InputTextWithHint("##search", T(S::SearchHint), search_, sizeof search_)) dirty_ = true;
  Tooltip(T(S::SearchTip));
  ImGui::SameLine();
  const char* scopes[] = {T(S::ScopeBoth), T(S::ScopeName), T(S::ScopeFolder)};
  ImGui::SetNextItemWidth(em * 8.5f);
  if (ImGui::Combo("##scope", &scope_, scopes, 3)) dirty_ = true;
  ImGui::SameLine();
  const char* types[] = {T(S::TypeAny), T(S::TypeFiles), T(S::TypeFolders)};
  ImGui::SetNextItemWidth(em * 9.5f);
  if (ImGui::Combo("##type", &type_, types, 3)) dirty_ = true;
  ImGui::SameLine();
  const char* lives[] = {T(S::LiveAny), T(S::LiveExists), T(S::LiveGone)};
  ImGui::SetNextItemWidth(em * 10.5f);
  if (ImGui::Combo("##live", &live_, lives, 3)) dirty_ = true;
  ImGui::SameLine();
  if (ImGui::Checkbox(T(S::CloseOnly), &closeOnly_)) dirty_ = true;
  Tooltip(T(S::CloseOnlyTip));
  ImGui::SameLine();
  if (ImGui::Button(T(S::ResetFilters))) ResetFilters();

  // Row 2: event types with counts.
  ImGui::AlignTextToFramePadding();
  TextDim(T(S::Events));
  ImGui::SameLine(0, em * 0.8f);
  for (int c = 0; c < kCategoryCount; ++c) {
    if (CategoryChip(static_cast<Category>(c), q_.categoryCounts[static_cast<size_t>(c)])) dirty_ = true;
    ImGui::SameLine(0, em * 0.4f);
  }
  ImGui::BeginDisabled(cats_ == kAllCategories);
  if (ImGui::SmallButton(T(S::AllTypes))) {
    cats_ = kAllCategories;
    dirty_ = true;
  }
  ImGui::EndDisabled();

  // Row 3: time range + presets + active folder/file filter pills.
  ImGui::AlignTextToFramePadding();
  TextDim(T(S::TimeRange));
  ImGui::SameLine(0, em * 0.8f);
  auto dateInput = [&](const char* id, char* buf, size_t n, bool bad) {
    if (bad) {
      ImGui::PushStyleColor(ImGuiCol_Border, p.errorText);
      ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    }
    ImGui::SetNextItemWidth(em * 9.5f);
    if (ImGui::InputTextWithHint(id, T(S::DateHint), buf, n)) dirty_ = true;
    if (bad) {
      ImGui::PopStyleVar();
      ImGui::PopStyleColor();
      Tooltip(T(S::BadDate));
    }
  };
  TextDim(T(S::From));
  ImGui::SameLine();
  dateInput("##from", from_, sizeof from_, fromBad_);
  ImGui::SameLine();
  TextDim(T(S::To));
  ImGui::SameLine();
  dateInput("##to", to_, sizeof to_, toBad_);
  auto preset = [&](S label, int64_t back, bool today) {
    ImGui::SameLine(0, em * 0.4f);
    if (ImGui::SmallButton(T(label))) {
      const int64_t now = NowFiletime();
      std::string from = FormatLocal(now - back);
      if (today) from = from.substr(0, 10);
      else from = from.substr(0, 16);
      if (back == 0 && !today) from.clear();
      strncpy_s(from_, from.c_str(), _TRUNCATE);
      to_[0] = 0;
      dirty_ = true;
    }
  };
  ImGui::SameLine(0, em * 0.8f);
  ImGui::Dummy(ImVec2(0, 0));
  preset(S::LastHour, 3600 * kTicksPerSecond, false);
  preset(S::Today, 0, true);
  preset(S::Last24h, 24 * 3600 * kTicksPerSecond, false);
  preset(S::Last7d, 7 * 24 * 3600 * kTicksPerSecond, false);
  preset(S::AnyTime, 0, false);

  auto pill = [&](const std::string& text, auto onRemove) {
    ImGui::SameLine(0, em * 1.2f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(p.accent.x, p.accent.y, p.accent.z, 0.18f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(p.accent.x, p.accent.y, p.accent.z, 0.30f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, em);
    std::string label = text;
    if (label.size() > 70) label = label.substr(0, 34) + "\xE2\x80\xA6" + label.substr(label.size() - 34);
    label += "   \xC3\x97";  // ×
    if (ImGui::Button(label.c_str())) onRemove();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    Tooltip(T(S::RemoveFilter));
  };
  if (folderNode_ > 0 && folderNode_ < tree_.size()) {
    const TreeNode& n = tree_[folderNode_];
    pill(n.unknownGroup ? std::string(T(S::UnknownFoldersPill)) : Fmt(T(S::FolderPill), n.path.c_str()),
         [&] {
           folderNode_ = 0;
           dirty_ = true;
         });
  }
  if (fileFilter_ && *fileFilter_ < j_->files.size()) {
    std::string name;
    for (const auto& r : j_->records)
      if (r.file == *fileFilter_) name = std::string(j_->Name(r));
    pill(Fmt(T(S::FilePill), name.c_str()), [&] {
      fileFilter_.reset();
      dirty_ = true;
    });
  }
  ImGui::Spacing();
}

void App::DrawMain(float height) {
  const int cols = 1 + (showFolders_ ? 1 : 0) + (showDetails_ ? 1 : 0);
  ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(Em() * 0.25f, 0));
  char id[16];
  std::snprintf(id, sizeof id, "layout%d%d", showFolders_ ? 1 : 0, showDetails_ ? 1 : 0);
  if (ImGui::BeginTable(id, cols, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV,
                        ImVec2(0, height))) {
    if (showFolders_) ImGui::TableSetupColumn("f", ImGuiTableColumnFlags_WidthFixed, Em() * 15);
    ImGui::TableSetupColumn("e", ImGuiTableColumnFlags_WidthStretch);
    if (showDetails_) ImGui::TableSetupColumn("d", ImGuiTableColumnFlags_WidthFixed, Em() * 22);
    ImGui::TableNextRow(0, height);
    ImGui::PopStyleVar();
    if (showFolders_) {
      ImGui::TableNextColumn();
      ImGui::BeginChild("folders", ImVec2(0, height), ImGuiChildFlags_Borders);
      DrawFolderTree();
      ImGui::EndChild();
    }
    ImGui::TableNextColumn();
    DrawEventTable(height);
    if (showDetails_) {
      ImGui::TableNextColumn();
      ImGui::BeginChild("details", ImVec2(0, height), ImGuiChildFlags_Borders);
      DrawDetails();
      ImGui::EndChild();
    }
    ImGui::EndTable();
  } else {
    ImGui::PopStyleVar();
  }
}

void App::DrawFolderTree() {
  ImGui::PushFont(fonts_.bold, 0.0f);
  ImGui::TextUnformatted(T(S::Folders));
  ImGui::PopFont();
  ImGui::Separator();
  if (ImGui::Selectable(T(S::AllFolders), folderNode_ == 0)) {
    folderNode_ = 0;
    dirty_ = true;
  }
  ImGui::SameLine();
  RightAlignedText(FormatCount(j_->records.size()).c_str(), &Colors().textFaint);
  if (tree_.empty()) return;
  ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, Em() * 0.9f);
  for (uint32_t c : tree_[0].children) DrawFolderNode(c, 0);
  ImGui::PopStyleVar();
}

void App::DrawFolderNode(uint32_t idx, int depth) {
  const TreeNode& n = tree_[idx];
  ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
                             ImGuiTreeNodeFlags_SpanAvailWidth;
  if (n.children.empty()) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
  if (folderNode_ == idx) flags |= ImGuiTreeNodeFlags_Selected;
  if (depth == 0 && !n.unknownGroup) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
  const char* label = n.unknownGroup ? T(S::UnlocatedFolders)
                      : n.name == "<?>" ? T(S::UnknownLocation)
                                        : n.name.c_str();
  const bool open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<intptr_t>(idx)), flags, "%s", label);
  if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) {
    folderNode_ = idx;
    dirty_ = true;
  }
  if (n.unknownGroup || n.name == "<?>") Tooltip(n.unknownGroup ? T(S::UnknownFolder) : T(S::RebuiltTip));
  ImGui::SameLine();
  RightAlignedText(FormatCount(n.total).c_str(), &Colors().textFaint);
  if (open && !n.children.empty()) {
    for (uint32_t c : n.children) DrawFolderNode(c, depth + 1);
    ImGui::TreePop();
  }
}

void App::RowContextMenu(uint32_t idx) {
  const Record& r = j_->records[idx];
  const Folder& f = j_->folders[r.folder];
  if (ImGui::MenuItem(T(S::CopyName))) {
    ImGui::SetClipboardText(std::string(j_->Name(r)).c_str());
    SetStatus(T(S::Copied));
  }
  if (ImGui::MenuItem(T(S::CopyPath), nullptr, false, f.source != PathSource::Unknown)) {
    ImGui::SetClipboardText(JoinPath(FolderText(f), j_->Name(r)).c_str());
    SetStatus(T(S::Copied));
  }
  if (ImGui::MenuItem(T(S::CopyRow))) {
    ImGui::SetClipboardText(RowText(idx).c_str());
    SetStatus(T(S::Copied));
  }
  ImGui::Separator();
  if (ImGui::MenuItem(T(S::OpenFolder), nullptr, false, f.source == PathSource::Resolved)) OpenFolderOf(idx);
  if (ImGui::MenuItem(T(S::OnlyThisFile))) {
    fileFilter_ = r.file;
    dirty_ = true;
  }
  if (ImGui::MenuItem(T(S::OnlyThisFolder), nullptr, false, f.source != PathSource::Unknown)) {
    for (uint32_t i = 1; i < tree_.size(); ++i)
      if (!tree_[i].unknownGroup && LowerUtf8(tree_[i].path) == f.pathLower) folderNode_ = i;
    dirty_ = true;
  }
}

void App::DrawEventTable(float height) {
  const Palette& p = Colors();
  const ImGuiTableFlags flags = ImGuiTableFlags_Resizable | ImGuiTableFlags_Reorderable |
                                ImGuiTableFlags_Hideable | ImGuiTableFlags_Sortable |
                                ImGuiTableFlags_SortMulti | ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersOuter |
                                ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("events", static_cast<int>(Column::Count), flags, ImVec2(0, height))) return;
  const float em = Em();
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn(T(S::ColTime),
                          ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortDescending |
                              ImGuiTableColumnFlags_WidthFixed,
                          em * 9.0f, static_cast<ImGuiID>(Column::Time));
  ImGui::TableSetupColumn(T(S::ColEvent), ImGuiTableColumnFlags_WidthFixed, em * 8.5f,
                          static_cast<ImGuiID>(Column::Event));
  ImGui::TableSetupColumn(T(S::ColName), ImGuiTableColumnFlags_WidthStretch, 1.0f,
                          static_cast<ImGuiID>(Column::Name));
  ImGui::TableSetupColumn(T(S::ColFolder), ImGuiTableColumnFlags_WidthStretch, 1.3f,
                          static_cast<ImGuiID>(Column::Folder));
  ImGui::TableSetupColumn(T(S::ColSize),
                          ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortDescending,
                          em * 5.5f, static_cast<ImGuiID>(Column::Size));
  ImGui::TableSetupColumn(T(S::ColUsn), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultHide,
                          em * 7.0f, static_cast<ImGuiID>(Column::Usn));
  ImGui::TableSetupColumn(T(S::ColType), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultHide,
                          em * 4.5f, static_cast<ImGuiID>(Column::Type));
  ImGui::TableHeadersRow();

  if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs(); specs && specs->SpecsDirty) {
    sort_.clear();
    for (int i = 0; i < specs->SpecsCount; ++i) {
      const ImGuiTableColumnSortSpecs& s = specs->Specs[i];
      sort_.push_back({static_cast<Column>(s.ColumnUserID), s.SortDirection == ImGuiSortDirection_Ascending});
    }
    SortRows(*j_, q_.rows, sort_);
    specs->SpecsDirty = false;
  }

  int64_t selPos = -1;
  if (scrollToSelection_ && selected_ >= 0) {
    auto it = std::find(q_.rows.begin(), q_.rows.end(), static_cast<uint32_t>(selected_));
    if (it != q_.rows.end()) selPos = it - q_.rows.begin();
  }

  ImGuiListClipper clip;
  clip.Begin(static_cast<int>(q_.rows.size()));
  if (selPos >= 0) clip.IncludeItemByIndex(static_cast<int>(selPos));
  while (clip.Step()) {
    for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
      const uint32_t idx = q_.rows[static_cast<size_t>(i)];
      const Record& r = j_->records[idx];
      const Folder& f = j_->folders[r.folder];
      const FileEntry& fe = j_->files[r.file];
      ImGui::TableNextRow();
      ImGui::PushID(static_cast<int>(idx));

      if (ImGui::TableSetColumnIndex(static_cast<int>(Column::Time))) {
        const std::string t = FormatLocal(r.time);
        if (ImGui::Selectable(t.c_str(), selected_ == static_cast<int64_t>(idx),
                              ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
          Select(idx, false);
        if (ImGui::BeginPopupContextItem("ctx")) {
          Select(idx, false);
          RowContextMenu(idx);
          ImGui::EndPopup();
        }
        if (i == selPos) {
          ImGui::SetScrollHereY(0.5f);
          scrollToSelection_ = false;
        }
      }
      if (ImGui::TableSetColumnIndex(static_cast<int>(Column::Event)))
        DotText(PrimaryColor(r.primary), PrimaryName(r.primary));
      if (ImGui::TableSetColumnIndex(static_cast<int>(Column::Name))) {
        const std::string name(j_->Name(r));
        if (r.IsDirectory())
          ImGui::Text("%s\\", name.c_str());
        else
          ImGui::TextUnformatted(name.c_str());
      }
      if (ImGui::TableSetColumnIndex(static_cast<int>(Column::Folder))) {
        if (f.source == PathSource::Unknown) {
          ImGui::TextDisabled("%s", T(S::UnknownFolder));
          if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip(T(S::UnknownFolderTip), HexId(f.id.lo, f.id.hi).c_str());
        } else if (f.source == PathSource::Reconstructed) {
          ImGui::TextColored(p.textDim, "%s", FolderText(f).c_str());
          Tooltip(T(S::RebuiltTip));
        } else {
          ImGui::TextUnformatted(f.path.c_str());
        }
      }
      if (ImGui::TableSetColumnIndex(static_cast<int>(Column::Size))) {
        if (fe.state == LiveState::Gone) {
          RightAlignedText("\xE2\x80\x94", &p.textFaint);  // em dash
          Tooltip(T(S::GoneTip));
        } else if (fe.size >= 0) {
          RightAlignedText(FormatSize(fe.size).c_str());
        }
      }
      if (ImGui::TableSetColumnIndex(static_cast<int>(Column::Usn)))
        RightAlignedText(std::to_string(r.usn).c_str(), &p.textDim);
      if (ImGui::TableSetColumnIndex(static_cast<int>(Column::Type)))
        TextDim(r.IsDirectory() ? T(S::TypeFolder) : T(S::TypeFile));
      ImGui::PopID();
    }
  }
  if (q_.rows.empty()) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::Spacing();
    TextDim(T(S::NoRows));
  }
  ImGui::EndTable();
}

void App::DrawDetails() {
  const Palette& p = Colors();
  ImGui::PushFont(fonts_.bold, 0.0f);
  ImGui::TextUnformatted(T(S::Details));
  ImGui::PopFont();
  ImGui::Separator();
  if (selected_ < 0 || selected_ >= static_cast<int64_t>(j_->records.size())) {
    ImGui::PushTextWrapPos(0);
    TextDim(T(S::SelectHint));
    ImGui::PopTextWrapPos();
    return;
  }
  const uint32_t idx = static_cast<uint32_t>(selected_);
  const Record& r = j_->records[idx];
  const Folder& f = j_->folders[r.folder];
  const FileEntry& fe = j_->files[r.file];
  if (detailsFor_ != selected_) {
    detailsFor_ = selected_;
    // For a saved scan the file system of this PC says nothing about that data.
    liveInfo_ = openedFile_.empty() ? QueryLive(j_->info.volume, fe.id) : LiveInfo{};
    history_ = j_->HistoryOf(r.file);
  }

  const std::string name(j_->Name(r));
  ImGui::PushTextWrapPos(0);
  ImGui::PushFont(fonts_.bold, ImGui::GetStyle().FontSizeBase * 1.15f);
  ImGui::TextUnformatted(name.c_str());
  ImGui::PopFont();
  DotText(PrimaryColor(r.primary), PrimaryName(r.primary));
  ImGui::PopTextWrapPos();
  ImGui::Spacing();

  // Key column as wide as its longest label (no wrapping inside it).
  float keyW = 0;
  for (S k : {S::When, S::PathLabel, S::Reasons, S::NowOnDisk, S::CurrentPath, S::CurrentSize,
              S::ColType, S::Attributes, S::FileId, S::ParentId, S::SourceInfo})
    keyW = std::max(keyW, ImGui::CalcTextSize(T(k)).x);
  if (ImGui::BeginTable("kv", 2, ImGuiTableFlags_SizingFixedFit)) {
    ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, keyW);
    ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch);
    auto row = [&](const char* k) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      TextDim(k);
      ImGui::TableSetColumnIndex(1);
      ImGui::PushTextWrapPos(0);
    };
    auto end = [] { ImGui::PopTextWrapPos(); };

    row(T(S::When));
    ImGui::TextUnformatted(FormatLocal(r.time).c_str());
    end();

    row(T(S::PathLabel));
    if (f.source == PathSource::Unknown) {
      ImGui::TextDisabled("%s", FolderText(f).c_str());
      ImGui::TextUnformatted(name.c_str());
    } else {
      ImGui::TextUnformatted(JoinPath(FolderText(f), name).c_str());
      if (f.source == PathSource::Reconstructed) ImGui::TextColored(p.textFaint, "(%s)", T(S::PathRebuilt));
    }
    end();

    row(T(S::Reasons));
    for (uint32_t bit : kReasonBits)
      if (r.reason & bit) ImGui::BulletText("%s", ReasonName(bit));
    end();

    row(T(S::NowOnDisk));
    if (!openedFile_.empty()) {
      if (fe.state == LiveState::Exists)
        ImGui::TextColored(p.okText, "%s %s", T(S::YesAt), T(S::AtScanTime));
      else if (fe.state == LiveState::Gone)
        ImGui::TextColored(p.errorText, "%s %s", T(S::NoGone), T(S::AtScanTime));
      else
        TextDim(T(S::NotChecked));
      if (fe.size >= 0) ImGui::Text("%s", FormatSize(fe.size).c_str());
    } else if (liveInfo_.exists) {
      ImGui::TextColored(p.okText, "%s", T(S::YesAt));
    } else if (fe.state == LiveState::Gone || !liveInfo_.exists) {
      ImGui::TextColored(p.errorText, "%s", fe.state == LiveState::Unknown && !liveInfo_.exists
                                                ? T(S::NotChecked)
                                                : T(S::NoGone));
    }
    end();
    if (liveInfo_.exists) {
      row(T(S::CurrentPath));
      ImGui::TextUnformatted(liveInfo_.path.c_str());
      end();
      if (liveInfo_.size >= 0) {
        row(T(S::CurrentSize));
        ImGui::Text("%s  (%s B)", FormatSize(liveInfo_.size).c_str(),
                    FormatCount(static_cast<unsigned long long>(liveInfo_.size)).c_str());
        end();
      }
    }
    row(T(S::ColType));
    ImGui::TextUnformatted(r.IsDirectory() ? T(S::TypeFolder) : T(S::TypeFile));
    end();
    if (r.attributes) {
      row(T(S::Attributes));
      ImGui::Text("%s  (0x%X)", AttributesToString(r.attributes).c_str(), r.attributes);
      end();
    }
    row("USN");
    ImGui::Text("%lld", static_cast<long long>(r.usn));
    end();
    row(T(S::FileId));
    ImGui::TextUnformatted(HexId(fe.id.lo, fe.id.hi).c_str());
    end();
    row(T(S::ParentId));
    ImGui::TextUnformatted(HexId(f.id.lo, f.id.hi).c_str());
    end();
    if (r.sourceInfo) {
      row(T(S::SourceInfo));
      ImGui::Text("0x%X", r.sourceInfo);
      Tooltip(T(S::SourceInfoTip));
      end();
    }
    ImGui::EndTable();
  }

  ImGui::Spacing();
  ImGui::BeginDisabled(f.source != PathSource::Resolved || !openedFile_.empty());
  if (ImGui::Button(T(S::OpenFolder))) OpenFolderOf(idx);
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (ImGui::Button(T(S::CopyPath))) {
    ImGui::SetClipboardText(liveInfo_.exists && !liveInfo_.path.empty()
                                ? liveInfo_.path.c_str()
                                : JoinPath(FolderText(f), name).c_str());
    SetStatus(T(S::Copied));
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(fileFilter_ == r.file);
  if (ImGui::Button(T(S::OnlyThisFile))) {
    fileFilter_ = r.file;
    dirty_ = true;
  }
  ImGui::EndDisabled();

  ImGui::Spacing();
  ImGui::PushFont(fonts_.bold, 0.0f);
  ImGui::Text(T(S::History), static_cast<int>(history_.size()));
  ImGui::PopFont();
  if (ImGui::BeginTable("history", 3,
                        ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersOuter |
                            ImGuiTableFlags_SizingFixedFit,
                        ImVec2(0, std::max(ImGui::GetContentRegionAvail().y, Em() * 8)))) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(T(S::ColTime), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(T(S::ColEvent), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(T(S::ColName), ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableHeadersRow();
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(history_.size()));
    while (clip.Step()) {
      for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
        const uint32_t h = history_[static_cast<size_t>(i)];
        const Record& hr = j_->records[h];
        ImGui::TableNextRow();
        ImGui::PushID(static_cast<int>(h));
        ImGui::TableSetColumnIndex(0);
        if (ImGui::Selectable(FormatLocal(hr.time).c_str(), h == idx, ImGuiSelectableFlags_SpanAllColumns))
          Select(h, true);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
          ImGui::SetTooltip("%s", ReasonsToString(hr.reason, &ReasonName).c_str());
        ImGui::TableSetColumnIndex(1);
        DotText(PrimaryColor(hr.primary), PrimaryName(hr.primary));
        ImGui::TableSetColumnIndex(2);
        ImGui::TextUnformatted(std::string(j_->Name(hr)).c_str());
        ImGui::PopID();
      }
    }
    ImGui::EndTable();
  }
}

void App::DrawStatusBar() {
  const Palette& p = Colors();
  ImGui::AlignTextToFramePadding();
  std::string left = Fmt(T(S::Showing), FormatCount(q_.rows.size()).c_str(),
                         FormatCount(j_->records.size()).c_str());
  left += "   ·   " + ToUtf8(j_->info.volume.substr(0, 2)) + " " + j_->info.fileSystem;
  if (!openedFile_.empty())
    left += "  (" + Fmt(T(S::FromFile), ToUtf8(std::filesystem::path(openedFile_).filename().wstring()).c_str()) + ")";
  left += "   ·   " + Fmt(T(S::Oldest), FormatLocal(j_->info.oldestTime).c_str());
  left += "   ·   " + Fmt(T(S::FilesCount), FormatCount(j_->files.size()).c_str());
  left += "   ·   " + Fmt(T(S::FoldersCount), FormatCount(j_->folders.size()).c_str());
  left += "   ·   " + Fmt(T(S::JournalMax), FormatSize(static_cast<long long>(j_->info.maximumSize)).c_str());
  TextDim(left.c_str());
  if (!status_.empty() && Now() < statusUntil_) {
    ImGui::SameLine();
    RightAlignedText(status_.c_str(), statusError_ ? &p.errorText : &p.okText);
  } else {
    ImGui::SameLine();
    const std::string q = Fmt("%.0f ms", queryMs_);
    RightAlignedText(q.c_str(), &p.textFaint);
  }
}

}  // namespace usnlens::ui
