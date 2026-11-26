#pragma once

#include "apps.h"
#include "common.h"
#include "display_layout.h"
#include "shelltray.h"
#include "system.h"
#include "tray.h"

#include <memory>
#include <string>
#include <vector>

namespace wb {

struct MenuItem {
  std::wstring label;
  std::wstring shortcut;
  Cmd command = Cmd::None;
  WORD key = 0;
  bool ctrl = false;
  bool shift = false;
  bool alt = false;
  bool separator = false;
  bool enabled = true;
  bool checked = false;
};

enum class AppProfile {
  Generic,
  Browser,
  Firefox,
  Explorer,
  Notepad,
  Terminal,
  VsCode,
  Word,
  Excel,
  PowerPoint,
};

struct AppTarget {
  HWND window = nullptr;
  DWORD pid = 0;
  std::wstring name = L"Desktop";
  std::wstring path;
  std::shared_ptr<Gdiplus::Bitmap> icon;
};

enum class Panel { None, Menu, Calendar, ControlCenter, Spotlight, Tray, About, Settings };

enum class BarHitKind {
  None,
  Apple,
  AppMenu,
  Menu,
  TrayIcon,
  TrayMore,
  Spotlight,
  ControlCenter,
  Clock
};

// The focused application's icon/name behaves like the macOS application menu.
constexpr int kAppMenuIndex = -2;

struct BarHit {
  RECT rect{};
  BarHitKind kind = BarHitKind::None;
  int index = -1;
};

class Bar;

class Overlay {
 public:
  bool Create(Bar* bar);
  void Destroy();
  HWND hwnd() const { return hwnd_; }
  bool IsOpen() const { return open_; }
  Panel CurrentPanel() const { return panel_; }
  HWND RestoreWindow() const { return restoreWindow_; }

  void ShowMenu(int menuIndex, const std::wstring& title, std::vector<MenuItem> items,
                RECT anchor);
  void ShowCalendar(RECT anchor);
  void ShowControlCenter(RECT anchor);
  void ShowSpotlight();
  void ShowSpotlightOnMonitor(HMONITOR monitor);
  void ShowTray(RECT anchor);
  void ShowAbout();
  void ShowAboutOnMonitor(HMONITOR monitor);
  void ShowSettings(RECT anchor);
  void Close(bool restoreFocus);
  void SetRestoreWindow(HWND window);
  void Repaint();
  void OnAppsReady();
  void SetTheme(const Theme& theme);
  void SetDpi(int dpi);

 private:
  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

  enum class HitKind {
    None,
    MenuRow,
    MonthPrevious,
    MonthNext,
    CalendarDay,
    CalendarToday,
    TileWifi,
    TileBluetooth,
    TileAppearance,
    TileSound,
    SliderBrightness,
    SliderVolume,
    Mute,
    SpotlightRow,
    TrayIcon,
    About,
    SettingRow,
    MicDevice,
    MicScroll,
    RestartRetry,
  };

  struct Hit {
    Gdiplus::RectF rect;
    HitKind kind = HitKind::None;
    int index = -1;
  };

  struct SearchRow {
    enum class Kind { App, Command, Web } kind = Kind::App;
    std::wstring title;
    std::wstring subtitle;
    std::wstring blob;
    std::wstring aumid;
    std::wstring url;
    Cmd command = Cmd::None;
    size_t appIndex = 0;
    std::shared_ptr<Gdiplus::Bitmap> icon;
    wchar_t glyph = 0;
  };

  void Present(int logicalWidth, int logicalHeight, int panelX, int panelY);
  void UpdateSpotlightLayout();
  void Paint();
  void PaintMenu(Gdiplus::Graphics& g, const Gdiplus::RectF& panel);
  void PaintCalendar(Gdiplus::Graphics& g, const Gdiplus::RectF& panel);
  void PaintControlCenter(Gdiplus::Graphics& g, const Gdiplus::RectF& panel);
  void PaintSpotlight(Gdiplus::Graphics& g, const Gdiplus::RectF& panel);
  void PaintTray(Gdiplus::Graphics& g, const Gdiplus::RectF& panel);
  void PaintAbout(Gdiplus::Graphics& g, const Gdiplus::RectF& panel);
  void PaintSettings(Gdiplus::Graphics& g, const Gdiplus::RectF& panel);
  void DrawSpotlightIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box,
                         const SearchRow& row);

  void BuildSpotlightResults();
  void ActivateSpotlightRow(int index);
  void ActivateTrayItem(int index, bool contextMenu = false);
  void ToggleAppearance();
  void ToggleSettingsRow(int index);
  int SettingsHeight() const;
  int MicPickerVisibleRows() const;
  void EnsureMicPickerSelectionVisible();
  void ToggleMicPicker();
  void OpenMicPicker();
  void CloseMicPicker();
  void ChooseMicDevice(int index);
  void BeginMicScrollDrag(int y);
  void ScrollMicPickerTo(int y);
  void EndMicScrollDrag();
  void BeginHotkeyCapture();
  void CancelHotkeyCapture();
  void HandleHotkeyCapture(WPARAM key);
  void UpdateVolumeFromX(float x);
  void UpdateBrightnessFromX(float x);
  void ChangeMonth(int delta);
  void SelectDay(int day);
  void FinishSlider();

  Hit* FindHit(HitKind kind, int index = -1);
  Hit* HitAt(int x, int y);
  bool IsInteractive(HitKind kind) const;

  void OnMouseMove(int x, int y, bool dragging);
  void OnLeftDown(int x, int y);
  void OnLeftUp(int x, int y);
  void OnMouseWheel(short delta, int x, int y);
  void OnKeyDown(WPARAM key);
  void OnChar(wchar_t character);
  void OnMouseLeave();

  Bar* bar_ = nullptr;
  HWND hwnd_ = nullptr;
  Ui ui_;
  Surface surface_;
  bool open_ = false;
  bool caretOn_ = true;
  Panel panel_ = Panel::None;
  HWND restoreWindow_ = nullptr;

  int panelWidth_ = 0;
  int panelHeight_ = 0;
  int windowX_ = 0;
  int windowY_ = 0;
  int margin_ = 0;
  int panelScreenX_ = 0;
  int panelScreenY_ = 0;
  bool trackingMouse_ = false;
  Gdiplus::RectF brightnessTrack_;
  Gdiplus::RectF volumeTrack_;
  HitKind pressedKind_ = HitKind::None;
  int pressedIndex_ = -1;

  std::vector<Hit> hits_;
  HitKind hoverKind_ = HitKind::None;
  int hoverIndex_ = -1;

  int menuIndex_ = -1;
  std::wstring menuTitle_;
  std::vector<MenuItem> menuItems_;
  RECT menuAnchor_{};

  int calendarYear_ = 2026;
  int calendarMonth_ = 1;
  int selectedYear_ = 2026;
  int selectedMonth_ = 1;
  int selectedDay_ = 1;

  AudioState audio_;
  BrightnessState brightness_;
  WiFiState wifi_;
  BluetoothState bluetooth_;
  bool darkMode_ = true;
  bool startAtLogin_ = false;
  int draggingSlider_ = 0;  // 1 = brightness, 2 = volume

  std::wstring query_;
  int spotlightSelected_ = 0;
  int spotlightScroll_ = 0;
  std::vector<SearchRow> searchRows_;

  std::vector<std::shared_ptr<TrayItem>> trayItems_;
  int traySelected_ = 0;
  SystemInfo aboutSystem_;
  int settingsSelected_ = 0;
  bool micPickerOpen_ = false;
  int micPickerSelected_ = 0;
  int micPickerScroll_ = 0;
  bool draggingMicScroll_ = false;
  Gdiplus::RectF micScrollTrack_{};
  Gdiplus::RectF micScrollThumb_{};
  float micScrollGrab_ = 0.0f;
  std::vector<MicrophoneDevice> micDevices_;
  bool capturingHotkey_ = false;
  std::wstring captureError_;
  // Set when a retry fails, so the row explains why it is still stopped.
  bool restartRetryFailed_ = false;
};


struct BarWindow {
  HWND hwnd = nullptr;
  HMONITOR monitor = nullptr;
  RECT monitorRect{};
  Ui ui;
  Surface surface;
  std::vector<BarHit> hits;
  BarHitKind hoveredKind = BarHitKind::None;
  int hoveredIndex = -1;
  BarHitKind pressedKind = BarHitKind::None;
  int pressedIndex = -1;
  bool trackingMouse = false;
  bool appBarRegistered = false;
  bool hiddenForFullscreen = false;
  int dpi = 96;
  BarWindow() = default;
  BarWindow(const BarWindow&) = delete;
  BarWindow& operator=(const BarWindow&) = delete;
  BarWindow(BarWindow&&) noexcept = default;
  BarWindow& operator=(BarWindow&&) noexcept = default;
};

class Bar {
 public:
  bool Create(HINSTANCE instance);
  void Destroy();
  HWND hwnd() const { return windows_.empty() ? nullptr : windows_[0].hwnd; }
  HWND ActiveHwnd() const;
  HMONITOR ActiveMonitor() const;
  size_t WindowCount() const { return windows_.size(); }
  HWND WindowHandle(size_t index) const;

  Ui& Interface() { return ui_; }
  const Ui& Interface() const { return ui_; }
  AppIndex& Apps() { return apps_; }
  TrayMonitor& Tray() { return tray_; }
  const AppTarget& Target() const { return target_; }
  Overlay& OverlayWindow() { return *overlay_; }

  int MenuCount() const;
  std::wstring MenuLabel(int index) const;
  std::vector<MenuItem> BuildMenu(int index) const;
  RECT MenuAnchor(int index) const;
  // Anchor lookup scoped to the window that opened the overlay / was clicked.
  RECT MenuAnchorForWindow(int windowIndex, int index) const;

  void ExecuteCommand(Cmd command);
  void ExecuteMenuItem(const MenuItem& item);
  void ExecuteFromOverlay(Cmd command);
  void ExecuteFromOverlay(const MenuItem& item);
  void DismissOverlay(bool restoreFocus);
  void SwitchMenu(int currentIndex, int direction);
  void OnOverlayClosed();
  void ReloadTheme();
  void RefreshTray();
  void OpenTrayPopover();
  void OpenTrayPopoverOnMonitor(HMONITOR monitor);
  void OpenSettingsFromBar(int windowIndex);
  void OpenSettingsPanel();
  void ShowBar();
  void HideBar();
  void ToggleBarVisibility();
  bool BarHidden() const { return barHidden_; }
  bool ShowAllMonitors() const { return showAllMonitors_; }
  bool HideInFullscreen() const { return hideInFullscreen_; }
  bool RestartOnCrash() const { return restartOnCrash_; }
  // True when the setting is on and the helper that enforces it is alive.
  bool RestartHelperRunning() const;
  void ToggleShowAllMonitors();
  void ToggleHideInFullscreen();
  void ToggleRestartOnCrash();
  // Restarts the helper after it stopped; false if it could not be started.
  bool RetryRestartWatchdog();
  void RequestSpotlight();
  void FocusMenuBar();
  void FocusStatusArea();
  void ReturnToMenuBar(int menuIndex);
  void ToggleMicrophoneMute();
  const std::wstring& MicDeviceId() const { return micDeviceId_; }
  void SetMicDeviceId(const std::wstring& id);
  bool SetMicMuteHotkey(unsigned modifiers, unsigned virtualKey);
  void SuspendMicMuteHotkey();
  void ResumeMicMuteHotkey();
  unsigned MicMuteModifiers() const { return micMuteModifiers_; }
  unsigned MicMuteKey() const { return micMuteKey_; }
  bool MicHotkeyRegistered() const { return micHotkeyRegistered_; }
  void UpdateClock();
  void InvokeTrayItem(const std::shared_ptr<TrayItem>& item, bool contextMenu = false);

 private:
  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

  int FindWindowIndex(HWND hwnd) const;
  BarWindow* FindWindow(HWND hwnd);
  AppProfile ProfileForTarget() const;
  std::vector<std::wstring> MenuTitles() const;
  void RebuildBars();
  void DestroyBars();
  bool CreateBarWindow(const DisplayInfo& display);
  void RedrawAll();
  void Redraw(int windowIndex);
  void Paint(int windowIndex);
  void LayoutAndPaint(Gdiplus::Graphics& g, int windowIndex);
  void RefreshTarget();
  void RegisterAppBar(int windowIndex);
  void UnregisterAppBar(int windowIndex);
  void UnregisterAllAppBars();
  void PositionAppBar(int windowIndex);
  void PositionAllAppBars();
  void EnsureCoordinator();
  void OpenMenu(int windowIndex, int index);
  bool RegisterMicMuteHotkey(unsigned modifiers, unsigned virtualKey);
  void LeaveMenuBarFocus(bool restoreFocus);
  void OnKeyDown(int windowIndex, WPARAM key);
  void SelectTopLevelMenu(int direction);
  void FocusTopLevelMenuAt(int position);
  void SetKeyboardMenu(int menuIndex);
  void EnterBarKeyboard(int windowIndex, HWND restore);
  void EnterMenuBarKeyboard(int windowIndex, int menuIndex, HWND restore);
  void SelectStatusItem(int direction);
  void FocusStatusItemAt(int position);
  void OpenKeyboardStatus();
  int PickBarWindow(HWND restore) const;
  void OpenKeyboardMenu();
  int SelectedMenuIndex() const;
  std::vector<int> MenuOrder() const;
  void OpenMenuFromBar(int windowIndex, int index);
  void OpenTrayFromBar(int windowIndex);
  void OpenCalendarFromBar(int windowIndex);
  void OpenControlCenterFromBar(int windowIndex);
  void OpenSpotlightFromBar(int windowIndex);
  void OnMouseMove(int windowIndex, int x, int y);
  void OnMouseLeave(int windowIndex);
  void OnLeftDown(int windowIndex, int x, int y);
  void OnLeftUp(int windowIndex, int x, int y);
  void OnRightDown(int windowIndex, int x, int y);
  void OnRightUp(int windowIndex, int x, int y);
  void OnMouseWheel(int windowIndex, short delta);
  BarHit* HitTest(int windowIndex, int x, int y);
  RECT ScreenRect(int windowIndex, const RECT& clientRect) const;
  RECT FindAnchor(int windowIndex, BarHitKind kind, int index = -1) const;
  HMONITOR MonitorForWindowIndex(int windowIndex) const;
  std::wstring ClockText() const;
  std::wstring TargetName() const;
  std::wstring TooltipForHit(int windowIndex, int x, int y);
  void UpdateTooltip(int windowIndex, int x, int y);
  void HideTooltip();
  int BarHeightPx() const;
  int BarHeightPxForDpi(int dpi) const;
  void ShowError(const std::wstring& message);

  HINSTANCE instance_ = nullptr;
  std::vector<BarWindow> windows_;
  int activeWindow_ = 0;
  Ui ui_;
  AppIndex apps_;
  TrayMonitor tray_;
  AppTarget target_;
  std::unique_ptr<Overlay> overlay_;

  std::wstring clockText_;
  int activeMenu_ = -1;
  HWND coordinatorWindow_ = nullptr;
  HWND tooltip_ = nullptr;
  std::wstring tooltipText_;

  void UpdateFullscreenOcclusion();
  void EnsureBarsHealthy();
  void ApplyBarVisibility();
  void SetBarHidden(bool hidden);
  void ExecuteTrayCommand(ShellTrayCommand command);
  void UpdateTrayIcon();
  void LoadPrefs();
  void SavePrefs() const;

  UINT taskbarCreatedMessage_ = 0;
  std::unique_ptr<ShellTrayIcon> notifyIcon_;
  HWINEVENTHOOK foregroundHook_ = nullptr;
  ULONGLONG lastTrayRefresh_ = 0;
  bool hotkeyRegistered_ = false;
  bool menuHotkeyRegistered_ = false;
  bool statusHotkeyRegistered_ = false;
  bool micHotkeyRegistered_ = false;
  bool micHotkeySuspended_ = false;
  bool micIndicatorVisible_ = false;
  bool micIndicatorMuted_ = false;
  int micIndicatorWindow_ = -1;
  unsigned micMuteModifiers_ = MOD_CONTROL | MOD_ALT;
  unsigned micMuteKey_ = VK_F3;
  std::wstring micDeviceId_;
  int keyboardWindow_ = -1;
  BarHitKind keyboardKind_ = BarHitKind::None;
  int keyboardIndex_ = -1;
  HWND focusRestoreWindow_ = nullptr;
  bool centerHotkeyRegistered_ = false;
  bool bulkUpdate_ = false;
  bool showAllMonitors_ = true;
  bool hideInFullscreen_ = true;
  bool restartOnCrash_ = false;
  bool barHidden_ = false;
};

}  // namespace wb
