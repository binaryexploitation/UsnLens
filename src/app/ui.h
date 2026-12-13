// The UsnLens window: drive picker, scan progress, filters, event table, folder tree, details.
#pragma once
#include <windows.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>

#include "core/folder_tree.h"
#include "core/query.h"
#include "core/scanner.h"

namespace usnlens::ui {

struct Fonts {
  ImFont* regular = nullptr;
  ImFont* bold = nullptr;
};

class App {
 public:
  App(HWND hwnd, Fonts fonts, float dpiScale);
  ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  void Frame();
  bool Busy() const { return scanning_; }  // keep redrawing while a scan runs
  void SetDpiScale(float s);
  // UsnLens.exe [--scan C:] [--open file.usnlens]
  void HandleCommandLine(int argc, wchar_t** argv);

 private:
  // sections
  void DrawHeader();
  void DrawAbout();
  void DrawElevationBanner();
  void DrawToolbar();
  void DrawProgress();
  void DrawEmptyState();
  void DrawFilters();
  void DrawMain(float height);
  void DrawFolderTree();
  void DrawFolderNode(uint32_t idx, int depth);
  void DrawEventTable(float height);
  void DrawDetails();
  void DrawStatusBar();
  bool CategoryChip(Category c, uint32_t count);
  void RowContextMenu(uint32_t rec);

  // actions
  void RefreshVolumes();
  void StartScan();
  void PollScan();
  void Requery();
  void Select(int64_t rec, bool scroll);
  void MoveSelection(int delta);
  void ExportCsv();
  void OpenScan();
  void SaveScan();
  void LoadScanFile(const std::wstring& path);
  void AdoptJournal(std::unique_ptr<Journal> j);
  void RestartElevated();
  void OpenFolderOf(uint32_t rec);
  void ResetFilters();
  void SetStatus(std::string msg, bool error = false);
  void LoadSettings();
  void SaveSettings() const;

  // text helpers
  std::string FolderText(const Folder& f) const;
  std::string RowText(uint32_t rec) const;

  HWND hwnd_;
  Fonts fonts_;
  float dpi_;
  bool dark_ = true;
  bool showFolders_ = true;
  bool showDetails_ = true;
  bool elevated_ = false;

  std::vector<VolumeEntry> volumes_;
  int volIdx_ = -1;

  // scanning (worker thread)
  std::thread worker_;
  std::unique_ptr<ScanProgress> progress_;
  std::mutex mu_;
  std::optional<ScanResult> finished_;
  bool scanning_ = false;
  double scanStarted_ = 0;
  ScanError lastError_ = ScanError::None;
  unsigned long lastWin32_ = 0;

  // data
  std::unique_ptr<Journal> j_;
  std::wstring openedFile_;  // set when the data came from a saved scan
  std::vector<TreeNode> tree_;
  QueryResult q_;
  bool dirty_ = true;
  double queryMs_ = 0;

  // filters
  char search_[256] = {};
  int scope_ = 0, type_ = 0, live_ = 0;
  bool closeOnly_ = false;
  uint32_t cats_ = kAllCategories;
  char from_[32] = {}, to_[32] = {};
  bool fromBad_ = false, toBad_ = false;
  uint32_t folderNode_ = 0;  // 0 = all folders
  std::optional<uint32_t> fileFilter_;
  std::vector<SortKey> sort_{{Column::Time, false}};
  bool focusSearch_ = false;

  // selection
  int64_t selected_ = -1;
  bool scrollToSelection_ = false;
  int64_t detailsFor_ = -1;
  LiveInfo liveInfo_;
  std::vector<uint32_t> history_;

  std::string status_;
  bool statusError_ = false;
  double statusUntil_ = 0;
};

}  // namespace usnlens::ui
