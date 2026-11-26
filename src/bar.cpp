#include "bar.h"

#include "watchdog.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <windowsx.h>

#include <cstdio>
#include <cstring>
#include <utility>

namespace wb {
namespace {

Bar* gBar = nullptr;

// Visual left-to-right order of the right-side status items.
constexpr BarHitKind kStatusOrder[] = {BarHitKind::TrayMore, BarHitKind::Spotlight,
                                       BarHitKind::ControlCenter, BarHitKind::Clock};
constexpr int kStatusCount =
    (int)(sizeof(kStatusOrder) / sizeof(kStatusOrder[0]));

bool IsStatusKind(BarHitKind kind) {
  for (BarHitKind item : kStatusOrder) {
    if (item == kind) return true;
  }
  return false;
}

int StatusPosition(BarHitKind kind) {
  for (int i = 0; i < kStatusCount; ++i) {
    if (kStatusOrder[i] == kind) return i;
  }
  return kStatusCount - 1;
}

std::wstring FormatClock() {
  SYSTEMTIME time{};
  GetLocalTime(&time);
  wchar_t day[64]{};
  wchar_t clock[128]{};
  if (GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &time, L"ddd", day, 64, nullptr) == 0)
    day[0] = L'\0';
  if (GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &time, nullptr, clock,
                      128) == 0)
    swprintf(clock, 128, L"%02u:%02u", time.wHour, time.wMinute);
  std::wstring result;
  if (day[0]) {
    result = day;
    result += L" ";
  }
  return result + clock;
}

std::wstring FormatClockTooltip(const std::wstring& clockText) {
  const DateParts today = LocalToday();
  std::wstring full = FormatLongDate(today);
  if (!clockText.empty()) {
    full += L"  ";
    full += clockText;
  }
  full += L"\nClick to open calendar";
  return full;
}

bool IsDesktopClass(HWND window) {
  if (!window) return true;
  wchar_t className[128]{};
  GetClassNameW(window, className, 128);
  return wcscmp(className, L"Progman") == 0 || wcscmp(className, L"WorkerW") == 0;
}

void CALLBACK ForegroundEventProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG object,
                                  LONG child, DWORD, DWORD) {
  if (event != EVENT_SYSTEM_FOREGROUND || object != OBJID_WINDOW ||
      child != CHILDID_SELF)
    return;
  if (!gBar || !hwnd) return;
  // Ignore our own bar/overlay windows on any monitor.
  if (IsOurWindow(hwnd)) return;
  HWND primary = gBar->hwnd();
  if (hwnd == primary) return;
  bool isBar = false;
  for (size_t i = 0; i < gBar->WindowCount(); ++i) {
    if (hwnd == gBar->WindowHandle(i)) {
      isBar = true;
      break;
    }
  }
  if (isBar) return;
  if (primary) PostMessageW(primary, WM_WB_FOREGROUND, 0, 0);
}

BOOL CALLBACK CollectMonitors(HMONITOR monitor, HDC, LPRECT rect, LPARAM context) {
  auto* out = reinterpret_cast<std::vector<DisplayInfo>*>(context);
  if (out && rect) {
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) return TRUE;
    DisplayInfo display;
    display.handle = monitor;
    display.bounds = info.rcMonitor;
    display.work = info.rcWork;
    display.dpi = DpiForMonitor(monitor);
    display.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    out->push_back(display);
  }
  return TRUE;
}

constexpr wchar_t kPrefsKey[] = L"Software\\ZanBar";
constexpr wchar_t kLegacyPrefsKey[] = L"Software\\WinBar";

// Copy the settings written by WinBar the first time ZanBar starts, so a rename
// does not reset the display mode or the microphone shortcut.
void MigrateLegacyPrefs() {
  HKEY current = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kPrefsKey, 0, KEY_QUERY_VALUE, &current) ==
      ERROR_SUCCESS) {
    RegCloseKey(current);
    return;
  }
  HKEY legacy = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kLegacyPrefsKey, 0, KEY_QUERY_VALUE,
                    &legacy) != ERROR_SUCCESS)
    return;
  HKEY destination = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kPrefsKey, 0, nullptr, 0, KEY_SET_VALUE,
                      nullptr, &destination, nullptr) != ERROR_SUCCESS) {
    RegCloseKey(legacy);
    return;
  }
  const wchar_t* values[] = {L"ShowAllMonitors", L"HideInFullscreen",
                             L"MicMuteHotkey"};
  for (const wchar_t* value : values) {
    DWORD data = 0;
    DWORD type = 0;
    DWORD size = sizeof(data);
    if (RegQueryValueExW(legacy, value, nullptr, &type, (BYTE*)&data, &size) ==
            ERROR_SUCCESS &&
        type == REG_DWORD && size == sizeof(data))
      RegSetValueExW(destination, value, 0, REG_DWORD, (const BYTE*)&data,
                     sizeof(data));
  }
  RegCloseKey(destination);
  RegCloseKey(legacy);
}

DWORD ReadPrefDword(const wchar_t* value, DWORD defaultValue) {
  DWORD data = defaultValue;
  DWORD size = sizeof(data);
  if (RegGetValueW(HKEY_CURRENT_USER, kPrefsKey, value, RRF_RT_REG_DWORD, nullptr,
                   &data, &size) != ERROR_SUCCESS)
    return defaultValue;
  return data;
}

void WritePrefDword(const wchar_t* value, DWORD data) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kPrefsKey, 0, nullptr, 0, KEY_SET_VALUE,
                      nullptr, &key, nullptr) != ERROR_SUCCESS)
    return;
  RegSetValueExW(key, value, 0, REG_DWORD, (const BYTE*)&data, sizeof(data));
  RegCloseKey(key);
}

std::wstring ReadPrefString(const wchar_t* value) {
  DWORD bytes = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kPrefsKey, value, RRF_RT_REG_SZ, nullptr,
                   nullptr, &bytes) != ERROR_SUCCESS ||
      bytes < sizeof(wchar_t))
    return L"";
  std::wstring text(bytes / sizeof(wchar_t), L'\0');
  if (RegGetValueW(HKEY_CURRENT_USER, kPrefsKey, value, RRF_RT_REG_SZ, nullptr,
                   text.data(), &bytes) != ERROR_SUCCESS)
    return L"";
  text.resize(wcslen(text.c_str()));
  return text;
}

void WritePrefString(const wchar_t* value, const std::wstring& text) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kPrefsKey, 0, nullptr, 0, KEY_SET_VALUE,
                      nullptr, &key, nullptr) != ERROR_SUCCESS)
    return;
  RegSetValueExW(key, value, 0, REG_SZ, (const BYTE*)text.c_str(),
                 (DWORD)((text.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(key);
}

std::wstring LowerFileName(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return ToLower(slash == std::wstring::npos ? path : path.substr(slash + 1));
}

bool NameContains(const std::wstring& name, const wchar_t* text) {
  return name.find(ToLower(text)) != std::wstring::npos;
}

AppProfile DetectProfile(const std::wstring& path, const std::wstring& name) {
  const std::wstring file = LowerFileName(path);
  const std::wstring app = ToLower(name);
  auto is = [&](const wchar_t* value) { return file == value; };

  if (is(L"chrome.exe") || is(L"msedge.exe") || is(L"brave.exe") ||
      is(L"opera.exe") || is(L"vivaldi.exe") || is(L"iexplore.exe") ||
      NameContains(app, L"google chrome") || NameContains(app, L"microsoft edge") ||
      NameContains(app, L"brave") || NameContains(app, L"opera"))
    return AppProfile::Browser;
  if (is(L"firefox.exe") || NameContains(app, L"firefox"))
    return AppProfile::Firefox;
  if (is(L"explorer.exe") || NameContains(app, L"file explorer"))
    return AppProfile::Explorer;
  if (is(L"notepad.exe") || app == L"notepad")
    return AppProfile::Notepad;
  if (is(L"windowsterminal.exe") || is(L"wt.exe") || is(L"cmd.exe") ||
      is(L"powershell.exe") || is(L"pwsh.exe") ||
      NameContains(app, L"windows terminal") ||
      NameContains(app, L"command prompt") || NameContains(app, L"powershell"))
    return AppProfile::Terminal;
  if (is(L"code.exe") || is(L"code - insiders.exe") ||
      NameContains(app, L"visual studio code"))
    return AppProfile::VsCode;
  if (is(L"winword.exe") || NameContains(app, L"microsoft word"))
    return AppProfile::Word;
  if (is(L"excel.exe") || NameContains(app, L"microsoft excel"))
    return AppProfile::Excel;
  if (is(L"powerpnt.exe") || NameContains(app, L"microsoft powerpoint"))
    return AppProfile::PowerPoint;
  return AppProfile::Generic;
}

bool IsValidMicHotkey(unsigned modifiers, unsigned virtualKey) {
  constexpr unsigned kAllowed = MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_WIN;
  if (virtualKey == 0 || virtualKey > 0xFF) return false;
  if ((modifiers & ~kAllowed) != 0) return false;
  // Require a real modifier: Shift alone would steal ordinary typing.
  if ((modifiers & (MOD_CONTROL | MOD_ALT)) == 0) return false;
  switch (virtualKey) {
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
    case VK_LWIN:
    case VK_RWIN:
    case VK_ESCAPE:
      return false;
    default:
      return true;
  }
}

}  // namespace

int Bar::FindWindowIndex(HWND hwnd) const {
  for (size_t i = 0; i < windows_.size(); ++i) {
    if (windows_[i].hwnd == hwnd) return (int)i;
  }
  return -1;
}

BarWindow* Bar::FindWindow(HWND hwnd) {
  const int index = FindWindowIndex(hwnd);
  return index >= 0 ? &windows_[(size_t)index] : nullptr;
}

HWND Bar::ActiveHwnd() const {
  if (activeWindow_ >= 0 && activeWindow_ < (int)windows_.size() &&
      windows_[(size_t)activeWindow_].hwnd)
    return windows_[(size_t)activeWindow_].hwnd;
  return hwnd();
}

HMONITOR Bar::ActiveMonitor() const {
  return MonitorForWindowIndex(activeWindow_);
}

HWND Bar::WindowHandle(size_t index) const {
  return index < windows_.size() ? windows_[index].hwnd : nullptr;
}

HMONITOR Bar::MonitorForWindowIndex(int windowIndex) const {
  if (windowIndex >= 0 && windowIndex < (int)windows_.size()) {
    const BarWindow& w = windows_[(size_t)windowIndex];
    if (w.monitor) return w.monitor;
    if (w.hwnd) return MonitorFromWindow(w.hwnd, MONITOR_DEFAULTTONEAREST);
  }
  POINT cursor{0, 0};
  GetCursorPos(&cursor);
  return MonitorForPoint(cursor);
}

void Bar::LoadPrefs() {
  MigrateLegacyPrefs();
  showAllMonitors_ = ReadPrefDword(L"ShowAllMonitors", 1) != 0;
  hideInFullscreen_ = ReadPrefDword(L"HideInFullscreen", 1) != 0;
  const DWORD packed = ReadPrefDword(
      L"MicMuteHotkey", ((DWORD)(MOD_CONTROL | MOD_ALT) << 16) | VK_F3);
  unsigned modifiers = (packed >> 16) & 0xFFFF;
  unsigned key = packed & 0xFFFF;
  if (!IsValidMicHotkey(modifiers, key)) {
    modifiers = MOD_CONTROL | MOD_ALT;
    key = VK_F3;
  }
  restartOnCrash_ = ReadPrefDword(L"RestartOnCrash", 0) != 0;
  micMuteModifiers_ = modifiers;
  micMuteKey_ = key;
  // Empty means all default inputs; otherwise a capture endpoint id.
  micDeviceId_ = ReadPrefString(L"MicMuteDevice");
}

void Bar::SavePrefs() const {
  WritePrefDword(L"ShowAllMonitors", showAllMonitors_ ? 1 : 0);
  WritePrefDword(L"HideInFullscreen", hideInFullscreen_ ? 1 : 0);
  WritePrefDword(L"RestartOnCrash", restartOnCrash_ ? 1 : 0);
}

void Bar::ToggleShowAllMonitors() {
  showAllMonitors_ = !showAllMonitors_;
  SavePrefs();
  RebuildBars();
}

void Bar::ToggleHideInFullscreen() {
  hideInFullscreen_ = !hideInFullscreen_;
  SavePrefs();
  UpdateFullscreenOcclusion();
}

void Bar::ToggleRestartOnCrash() {
  if (restartOnCrash_) {
    restartOnCrash_ = false;
    StopRestartWatchdog();
  } else {
    // Leave the row off if the helper could not be started, so Settings never
    // promises a restart that will not happen.
    restartOnCrash_ = StartRestartWatchdog();
  }
  SavePrefs();
}

bool Bar::RestartHelperRunning() const {
  return restartOnCrash_ && RestartWatchdogRunning();
}

bool Bar::RetryRestartWatchdog() {
  // The preference stays on: if the helper cannot come back, Settings keeps
  // showing that it is stopped instead of quietly claiming the setting works.
  if (!restartOnCrash_) return false;
  return StartRestartWatchdog();
}

bool Bar::Create(HINSTANCE instance) {
  instance_ = instance;
  LoadPrefs();
  RepairStartAtLogin();
  if (restartOnCrash_ && !StartRestartWatchdog()) restartOnCrash_ = false;
  ui_.SetDpi(GetDpiForSystem());
  ui_.theme = LoadTheme();
  clockText_ = FormatClock();

  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES};
  InitCommonControlsEx(&icc);

  WNDCLASSEXW windowClass{sizeof(windowClass)};
  windowClass.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
  windowClass.lpfnWndProc = &Bar::WindowProc;
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  windowClass.lpszClassName = kBarClass;
  windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
  windowClass.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(101));
  if (!RegisterClassExW(&windowClass) &&
      GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return false;

  std::vector<DisplayInfo> monitors;
  EnumDisplayMonitors(nullptr, nullptr, CollectMonitors, reinterpret_cast<LPARAM>(&monitors));
  if (monitors.empty()) {
    DisplayInfo fallback;
    fallback.handle =
        MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    fallback.bounds = PrimaryMonitorRect();
    fallback.work = WorkAreaRect();
    fallback.dpi = DpiForMonitor(fallback.handle);
    fallback.primary = true;
    monitors.push_back(fallback);
  }
  monitors = SelectDisplays(monitors, showAllMonitors_);
  for (const DisplayInfo& display : monitors) {
    if (!CreateBarWindow(display)) {
      DestroyBars();
      return false;
    }
  }
  activeWindow_ = 0;

  tooltip_ = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr,
                             WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT,
                             CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                             windows_.empty() ? nullptr : windows_[0].hwnd, nullptr, instance,
                             nullptr);
  if (tooltip_) {
    SetWindowPos(tooltip_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, 420);
    SendMessageW(tooltip_, TTM_SETDELAYTIME, TTDT_AUTOPOP, 6000);
    for (const BarWindow& w : windows_) {
      if (!w.hwnd) continue;
      TOOLINFOW ti{};
      ti.cbSize = sizeof(ti);
      ti.hwnd = w.hwnd;
      ti.uId = (UINT_PTR)w.hwnd;
      ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
      ti.lpszText = LPSTR_TEXTCALLBACKW;
      SendMessageW(tooltip_, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    }
  }

  overlay_ = std::make_unique<Overlay>();
  if (!overlay_->Create(this)) {
    Destroy();
    return false;
  }
  taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");
  // The tray icon outlives every bar window, so Show, Settings and Quit stay
  // reachable even when no bar is on screen.
  notifyIcon_ = std::make_unique<ShellTrayIcon>();
  notifyIcon_->SetHandler([this](WPARAM wParam, LPARAM lParam) -> LRESULT {
    const ShellTrayCommand command =
        notifyIcon_ ? notifyIcon_->HandleMessage(wParam, lParam) : ShellTrayCommand::None;
    // Act from the message loop: Quit tears down the icon mid-callback.
    if (command != ShellTrayCommand::None) {
      if (HWND primary = hwnd())
        PostMessageW(primary, WM_WB_TRAY_COMMAND, (WPARAM)command, 0);
    }
    return 0;
  });
  if (!notifyIcon_->Create(instance, windowClass.hIcon, WM_WB_NOTIFY,
                           taskbarCreatedMessage_))
    notifyIcon_.reset();

  foregroundHook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                                    nullptr, ForegroundEventProc, 0, 0,
                                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  gBar = this;
  RefreshTarget();
  for (const BarWindow& w : windows_) {
    if (w.hwnd) ShowWindow(w.hwnd, SW_SHOWNOACTIVATE);
  }
  PositionAllAppBars();
  EnsureCoordinator();
  RedrawAll();
  apps_.Start(hwnd());
  return true;
}

bool Bar::CreateBarWindow(const DisplayInfo& display) {
  const int height = BarHeightForDpi(display.dpi);
  HWND hwnd = CreateWindowExW(
      WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kBarClass,
      kAppName, WS_POPUP, display.bounds.left, display.bounds.top,
      display.bounds.right - display.bounds.left, height, nullptr, nullptr, instance_,
      this);
  if (!hwnd) return false;
  BarWindow window;
  window.hwnd = hwnd;
  window.monitor = display.handle ? display.handle
                                  : MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
  window.monitorRect = display.bounds;
  window.dpi = display.dpi > 0 ? display.dpi : (int)GetDpiForSystem();
  window.ui.SetDpi(window.dpi);
  window.ui.theme = ui_.theme;
  windows_.push_back(std::move(window));
  // Attach tooltip tool if tooltip already exists (display-change path).
  if (tooltip_) {
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.hwnd = hwnd;
    ti.uId = (UINT_PTR)hwnd;
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.lpszText = LPSTR_TEXTCALLBACKW;
    SendMessageW(tooltip_, TTM_ADDTOOLW, 0, (LPARAM)&ti);
  }
  return true;
}

void Bar::DestroyBars() {
  // Collect handles first: DestroyWindow fires WM_DESTROY synchronously, which
  // erases the entry from windows_, so the list must not be mutated here.
  std::vector<HWND> handles;
  for (const BarWindow& w : windows_) {
    if (w.hwnd) handles.push_back(w.hwnd);
  }
  if (tooltip_) {
    for (HWND hwnd : handles) {
      TOOLINFOW ti{};
      ti.cbSize = sizeof(ti);
      ti.hwnd = hwnd;
      ti.uId = (UINT_PTR)hwnd;
      SendMessageW(tooltip_, TTM_DELTOOLW, 0, (LPARAM)&ti);
    }
  }
  bulkUpdate_ = true;
  for (size_t i = 0; i < handles.size(); ++i) {
    const int index = FindWindowIndex(handles[i]);
    if (index >= 0) UnregisterAppBar(index);
    DestroyWindow(handles[i]);
  }
  bulkUpdate_ = false;
  windows_.clear();
  activeWindow_ = 0;
}

void Bar::Destroy() {
  if (notifyIcon_) {
    notifyIcon_->Destroy();
    notifyIcon_.reset();
  }
  if (tooltip_) {
    DestroyWindow(tooltip_);
    tooltip_ = nullptr;
  }
  // DestroyWindow triggers WM_DESTROY per window; clear list afterwards.
  std::vector<HWND> handles;
  for (const BarWindow& w : windows_) {
    if (w.hwnd) handles.push_back(w.hwnd);
  }
  for (HWND hwnd : handles) DestroyWindow(hwnd);
  windows_.clear();
  activeWindow_ = 0;
  if (foregroundHook_) {
    UnhookWinEvent(foregroundHook_);
    foregroundHook_ = nullptr;
  }
  if (!handles.empty()) {
    // Hotkeys were registered on the primary window; unregister defensively.
    // (Destroying the window also unregisters them, so failures are ignored.)
    if (hotkeyRegistered_) {
      UnregisterHotKey(handles[0], 1);
      hotkeyRegistered_ = false;
    }
    if (centerHotkeyRegistered_) {
      UnregisterHotKey(handles[0], 2);
      centerHotkeyRegistered_ = false;
    }
    if (menuHotkeyRegistered_) {
      UnregisterHotKey(handles[0], 3);
      menuHotkeyRegistered_ = false;
    }
    if (statusHotkeyRegistered_) {
      UnregisterHotKey(handles[0], 5);
      statusHotkeyRegistered_ = false;
    }
    if (micHotkeyRegistered_) {
      UnregisterHotKey(handles[0], 4);
      micHotkeyRegistered_ = false;
    }
  }
  if (overlay_) {
    overlay_->Destroy();
    overlay_.reset();
  }
  apps_.Stop();
  if (gBar == this) gBar = nullptr;
}

void Bar::RebuildBars() {
  // A display change can remove or rescale the monitor under an open popover.
  if (overlay_ && overlay_->IsOpen()) overlay_->Close(false);
  std::vector<DisplayInfo> monitors;
  EnumDisplayMonitors(nullptr, nullptr, CollectMonitors, reinterpret_cast<LPARAM>(&monitors));
  if (monitors.empty()) return;
  monitors = SelectDisplays(monitors, showAllMonitors_);

  std::vector<DisplayInfo> previous;
  previous.reserve(windows_.size());
  for (const BarWindow& w : windows_) {
    DisplayInfo display;
    display.handle = w.monitor;
    display.bounds = w.monitorRect;
    display.work = WorkAreaForMonitor(w.monitor);
    display.dpi = w.dpi;
    previous.push_back(display);
  }
  const DisplayDelta delta = DiffDisplays(previous, monitors);

  bulkUpdate_ = true;
  // DestroyWindow fires WM_DESTROY synchronously (which erases the entry), so
  // look the window up again before erasing it here.
  for (const DisplayInfo& gone : delta.removed) {
    int index = -1;
    for (int i = 0; i < (int)windows_.size(); ++i) {
      if (windows_[(size_t)i].monitor == gone.handle) {
        index = i;
        break;
      }
    }
    if (index < 0) continue;
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.hwnd = windows_[(size_t)index].hwnd;
    ti.uId = (UINT_PTR)windows_[(size_t)index].hwnd;
    if (tooltip_) SendMessageW(tooltip_, TTM_DELTOOLW, 0, (LPARAM)&ti);
    UnregisterAppBar(index);
    HWND goneWindow = windows_[(size_t)index].hwnd;
    if (goneWindow) DestroyWindow(goneWindow);
    if (FindWindowIndex(goneWindow) >= 0)
      windows_.erase(windows_.begin() + index);
    activeWindow_ =
        std::clamp(activeWindow_, 0, std::max(0, (int)windows_.size() - 1));
  }
  for (const DisplayInfo& changed : delta.changed) {
    for (BarWindow& w : windows_) {
      if (w.monitor != changed.handle) continue;
      w.monitorRect = changed.bounds;
      if (w.dpi != changed.dpi) {
        w.dpi = changed.dpi;
        w.ui.SetDpi(w.dpi);
      }
      break;
    }
  }
  for (const DisplayInfo& added : delta.added) CreateBarWindow(added);
  bulkUpdate_ = false;

  activeWindow_ = std::clamp(activeWindow_, 0, std::max(0, (int)windows_.size() - 1));
  PositionAllAppBars();
  EnsureCoordinator();
  RefreshTarget();
  RedrawAll();
  // Monitors that just appeared got fresh windows; keep them hidden too.
  if (barHidden_) ApplyBarVisibility();
}

void Bar::RegisterAppBar(int windowIndex) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  if (w.appBarRegistered || !w.hwnd) return;
  APPBARDATA data{sizeof(data)};
  data.hWnd = w.hwnd;
  data.uCallbackMessage = WM_WB_APPBAR;
  w.appBarRegistered = SHAppBarMessage(ABM_NEW, &data) != FALSE;
}

void Bar::UnregisterAppBar(int windowIndex) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  if (!w.appBarRegistered || !w.hwnd) return;
  APPBARDATA data{sizeof(data)};
  data.hWnd = w.hwnd;
  SHAppBarMessage(ABM_REMOVE, &data);
  w.appBarRegistered = false;
}

void Bar::UnregisterAllAppBars() {
  for (int i = 0; i < (int)windows_.size(); ++i) UnregisterAppBar(i);
}

void Bar::PositionAppBar(int windowIndex) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  if (!w.hwnd) return;
  RegisterAppBar(windowIndex);
  RECT monitor = w.monitorRect;
  if (monitor.right <= monitor.left) monitor = MonitorRectForMonitor(w.monitor);
  const int height = BarHeightPxForDpi(w.dpi);
  RECT target{monitor.left, monitor.top, monitor.right, monitor.top + height};
  if (w.appBarRegistered) {
    APPBARDATA data{sizeof(data)};
    data.hWnd = w.hwnd;
    data.uEdge = ABE_TOP;
    data.rc = target;
    SHAppBarMessage(ABM_QUERYPOS, &data);
    data.rc.bottom = data.rc.top + height;
    data.rc.left = monitor.left;
    data.rc.right = monitor.right;
    if (SHAppBarMessage(ABM_SETPOS, &data)) target = data.rc;
  }
  SetWindowPos(w.hwnd, HWND_TOPMOST, target.left, target.top, target.right - target.left,
               height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  Redraw(windowIndex);
}

void Bar::PositionAllAppBars() {
  for (int i = 0; i < (int)windows_.size(); ++i) PositionAppBar(i);
}

void Bar::EnsureCoordinator() {
  HWND h = hwnd();
  if (!h) return;
  if (h == coordinatorWindow_) return;
  // Timers and hotkeys follow their window. When a display change destroys the
  // first bar, move them to the new first window instead of leaving the app
  // without a clock tick or global shortcut.
  if (coordinatorWindow_ && IsWindow(coordinatorWindow_)) {
    UnregisterHotKey(coordinatorWindow_, 1);
    UnregisterHotKey(coordinatorWindow_, 2);
    UnregisterHotKey(coordinatorWindow_, 3);
    if (statusHotkeyRegistered_) {
      UnregisterHotKey(coordinatorWindow_, 5);
      statusHotkeyRegistered_ = false;
    }
    KillTimer(coordinatorWindow_, 5);
    KillTimer(coordinatorWindow_, 6);
    micIndicatorVisible_ = false;
    micIndicatorWindow_ = -1;
    if (micHotkeyRegistered_) {
      UnregisterHotKey(coordinatorWindow_, 4);
      micHotkeyRegistered_ = false;
    }
  }
  coordinatorWindow_ = h;
  SetTimer(h, 1, 1000, nullptr);
  SetTimer(h, 2, 30000, nullptr);
  SetTimer(h, 3, 250, nullptr);
  // Another appbar, a topmost vendor widget or a display glitch can move,
  // cover or hide the bar without telling us; re-check it periodically.
  SetTimer(h, 6, 2000, nullptr);
  hotkeyRegistered_ =
      RegisterHotKey(h, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_SPACE) != FALSE;
  centerHotkeyRegistered_ =
      RegisterHotKey(h, 2, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'C') != FALSE;
  // Ctrl+F2 mirrors the macOS "focus the menu bar" shortcut. The bar is
  // temporarily made activatable by FocusMenuBar so it can receive arrows.
  menuHotkeyRegistered_ =
      RegisterHotKey(h, 3, MOD_CONTROL | MOD_NOREPEAT, VK_F2) != FALSE;
  statusHotkeyRegistered_ =
      RegisterHotKey(h, 5, MOD_CONTROL | MOD_NOREPEAT, VK_F8) != FALSE;
  micHotkeyRegistered_ =
      RegisterHotKey(h, 4, micMuteModifiers_ | MOD_NOREPEAT, micMuteKey_) != FALSE;
  apps_.SetNotifyWindow(h);
}

int Bar::BarHeightPx() const { return BarHeightPxForDpi(ui_.dpi); }

int Bar::BarHeightPxForDpi(int dpi) const { return BarHeightForDpi(dpi); }

namespace {

struct FullscreenScan {
  DWORD ourPid = 0;
  HWND foreground = nullptr;
  std::vector<HMONITOR> monitors;
};

BOOL CALLBACK CollectFullscreenMonitors(HWND hwnd, LPARAM context) {
  auto* scan = reinterpret_cast<FullscreenScan*>(context);
  if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == scan->ourPid) return TRUE;
  // Only the foreground window may hide the bar. A borderless fullscreen
  // helper in the background (a vendor monitor overlay, a wallpaper engine)
  // would otherwise take the bar off screen for as long as it runs.
  if (scan->foreground && hwnd != scan->foreground) return TRUE;
  // Skip cloaked windows (hidden UWP splash/background surfaces).
  int cloaked = 0;
  if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
      cloaked != 0)
    return TRUE;
  if (!IsFullscreenWindow(hwnd)) return TRUE;
  HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  if (std::find(scan->monitors.begin(), scan->monitors.end(), monitor) ==
      scan->monitors.end())
    scan->monitors.push_back(monitor);
  return TRUE;
}

}  // namespace

void Bar::UpdateFullscreenOcclusion() {
  if (windows_.empty()) return;
  // A bar the user hid from the tray stays hidden whatever is on screen.
  if (barHidden_) return;
  FullscreenScan scan;
  scan.ourPid = GetCurrentProcessId();
  scan.foreground = GetForegroundWindow();
  if (hideInFullscreen_)
    EnumWindows(CollectFullscreenMonitors, reinterpret_cast<LPARAM>(&scan));
  // When the preference is off (or nothing is fullscreen) the scan stays empty
  // and any previously hidden bars are restored below.
  bool hiding = false;
  for (int i = 0; i < (int)windows_.size(); ++i) {
    BarWindow& w = windows_[(size_t)i];
    if (!w.hwnd) continue;
    HMONITOR wm = w.monitor ? w.monitor
                            : MonitorFromWindow(w.hwnd, MONITOR_DEFAULTTONEAREST);
    const bool covered = std::find(scan.monitors.begin(), scan.monitors.end(), wm) !=
                         scan.monitors.end();
    const bool visible = IsWindowVisible(w.hwnd) != FALSE;
    if (covered && visible) {
      hiding = true;
      w.hiddenForFullscreen = true;
      ShowWindow(w.hwnd, SW_HIDE);
    } else if (!covered && w.hiddenForFullscreen) {
      // Previously hidden for fullscreen; re-seat topmost and repaint.
      w.hiddenForFullscreen = false;
      PositionAppBar(i);
    }
  }
  if (hiding && overlay_ && overlay_->IsOpen()) overlay_->Close(false);
}

void Bar::RefreshTarget() {
  HWND primary = hwnd();
  if (!primary) return;
  HWND foreground = GetForegroundWindow();
  if (foreground && IsOurWindow(foreground)) return;
  // F11-style fullscreen keeps the same HWND, so this must run even when the
  // tracked target is unchanged (the 1s timer covers the toggle delay).
  UpdateFullscreenOcclusion();
  if (overlay_ && overlay_->IsOpen()) {
    // While a menu is open keep the target stable so hover-switching is smooth.
  }

  HWND used = nullptr;
  std::wstring name = L"Desktop";
  DWORD pid = 0;
  std::wstring path;
  if (foreground && !IsDesktopClass(foreground)) {
    used = foreground;
    name = WindowAppName(foreground, &pid);
    path = WindowAppPath(foreground);
  } else if (foreground) {
    pid = 0;
    GetWindowThreadProcessId(foreground, &pid);
    path = ProcessPathForPid(pid);
  }
  if (used == target_.window && name == target_.name) return;

  target_.window = used;
  target_.pid = pid;
  target_.name = name.empty() ? L"Desktop" : name;
  target_.path = path;
  if (used) {
    target_.icon = WindowIcon(used);
  } else {
    target_.icon = path.empty() ? nullptr : IconFromPath(path);
  }
  RedrawAll();
}

void Bar::RedrawAll() {
  for (int i = 0; i < (int)windows_.size(); ++i) Redraw(i);
}

void Bar::Redraw(int windowIndex) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  Paint(windowIndex);
}

void Bar::UpdateClock() {
  const std::wstring now = FormatClock();
  if (now == clockText_) return;
  clockText_ = now;
  RedrawAll();
}

std::wstring Bar::ClockText() const { return clockText_; }

std::wstring Bar::TargetName() const { return target_.name; }

void Bar::Paint(int windowIndex) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size() || !overlay_) return;
  if (barHidden_) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  Ui& ui = w.ui;
  if (!w.hwnd) return;
  RECT windowRect;
  GetWindowRect(w.hwnd, &windowRect);
  const int width = windowRect.right - windowRect.left;
  const int height = windowRect.bottom - windowRect.top;
  if (width <= 0 || height <= 0) return;
  w.surface.Resize(width, height);
  Gdiplus::Graphics& g = w.surface.Begin();
  g.Clear(Gdiplus::Color(0, 0, 0, 0));

  Gdiplus::RectF barRect(0.0f, 0.0f, (float)width, (float)height);
  Gdiplus::LinearGradientBrush brush(barRect, ui.theme.barTop, ui.theme.barBottom,
                                     Gdiplus::LinearGradientModeVertical);
  g.FillRectangle(&brush, barRect);
  Gdiplus::Pen border(ui.theme.barBorder, 1.0f);
  g.DrawLine(&border, 0.0f, (float)height - 0.5f, (float)width, (float)height - 0.5f);
  w.hits.clear();
  LayoutAndPaint(g, windowIndex);
  w.surface.Present(w.hwnd, windowRect.left, windowRect.top);
}

void Bar::LayoutAndPaint(Gdiplus::Graphics& g, int windowIndex) {
  BarWindow& w = windows_[(size_t)windowIndex];
  Ui& ui = w.ui;
  const Theme& theme = ui.theme;
  RECT client;
  GetClientRect(w.hwnd, &client);
  const int width = client.right;
  const int height = client.bottom;
  const int pad = ui.Px(7);
  // Size bar items around their text so larger fonts/DPI never clip.
  const float fontLine = ui.font ? ui.font->GetHeight(&g) : (float)ui.Px(16);
  int itemHeight = (int)std::ceil(fontLine + ui.Px(8));
  itemHeight = std::clamp(itemHeight, ui.Px(24), std::max(ui.Px(24), height - ui.Px(2)));
  const int itemY = (height - itemHeight) / 2;
  const bool menuOpen = overlay_ && overlay_->IsOpen() && overlay_->CurrentPanel() == Panel::Menu;

  auto addHit = [&](RECT rect, BarHitKind kind, int index) {
    w.hits.push_back(BarHit{rect, kind, index});
  };
  auto keyboardFocus = [&](BarHitKind kind, int index) {
    return keyboardWindow_ == windowIndex && keyboardKind_ == kind &&
           (index < 0 || keyboardIndex_ == index);
  };
  auto hovered = [&](BarHitKind kind, int index) {
    // Keyboard focus owns the highlight while Ctrl+F2 is active.
    if (keyboardWindow_ == windowIndex) return false;
    return w.hoveredKind == kind && (index < 0 || w.hoveredIndex == index);
  };
  auto pressed = [&](BarHitKind kind, int index) {
    return w.pressedKind == kind && (index < 0 || w.pressedIndex == index);
  };
  auto drawItemBackground = [&](const RECT& rect, bool active, bool hover, bool isPressed) {
    if (active) {
      DrawRoundRect(g, Gdiplus::RectF((float)rect.left, (float)rect.top,
                                      (float)(rect.right - rect.left),
                                      (float)(rect.bottom - rect.top)),
                    ui.Sp(6.0f), theme.accent);
    } else if (isPressed) {
      DrawRoundRect(g, Gdiplus::RectF((float)rect.left, (float)rect.top,
                                      (float)(rect.right - rect.left),
                                      (float)(rect.bottom - rect.top)),
                    ui.Sp(6.0f), theme.pressed);
    } else if (hover) {
      DrawRoundRect(g, Gdiplus::RectF((float)rect.left, (float)rect.top,
                                      (float)(rect.right - rect.left),
                                      (float)(rect.bottom - rect.top)),
                    ui.Sp(6.0f), theme.hover);
    }
  };

  int x = pad;
  const int appleWidth = std::max(ui.Px(30), itemHeight + ui.Px(6));
  RECT appleRect{x, itemY, x + appleWidth, itemY + itemHeight};
  const bool appleActive = menuOpen && activeMenu_ == 0;
  drawItemBackground(appleRect, appleActive,
                     hovered(BarHitKind::Apple, -1) ||
                         keyboardFocus(BarHitKind::Apple, 0),
                     pressed(BarHitKind::Apple, -1));
  DrawLogo(g,
           Gdiplus::RectF((float)appleRect.left + (appleRect.right - appleRect.left - ui.Sp(16.0f)) * 0.5f,
                          (float)appleRect.top + (itemHeight - ui.Sp(16.0f)) * 0.5f, ui.Sp(16.0f),
                          ui.Sp(16.0f)),
           appleActive ? theme.accentText : theme.text);
  addHit(appleRect, BarHitKind::Apple, 0);
  x = appleRect.right + ui.Px(2);

  const int nameMax = width < ui.Px(1050) ? ui.Px(120) : ui.Px(210);
  const float nameWidthLimit = (float)nameMax;
  std::wstring appName = Ellipsize(g, *ui.fontBold, target_.name, nameWidthLimit);
  const float nameWidth = TextWidth(g, *ui.fontBold, appName);
  const int iconSize = ui.Px(16);
  const int appLeft = x;
  const int appRight = x + iconSize + ui.Px(6) + (int)std::ceil(nameWidth) + ui.Px(7);
  const RECT appRect{appLeft, itemY, appRight, itemY + itemHeight};
  const bool appMenuActive = menuOpen && activeMenu_ == kAppMenuIndex;
  drawItemBackground(appRect, appMenuActive,
                     hovered(BarHitKind::AppMenu, kAppMenuIndex) ||
                         keyboardFocus(BarHitKind::AppMenu, kAppMenuIndex),
                     pressed(BarHitKind::AppMenu, kAppMenuIndex));
  Gdiplus::RectF iconRect((float)x, (float)(itemY + (itemHeight - iconSize) / 2),
                          (float)iconSize, (float)iconSize);
  if (target_.icon) {
    g.DrawImage(target_.icon.get(), iconRect);
  } else {
    DrawRoundRectOutline(g, iconRect, ui.Sp(4.0f), theme.textDim, 1.0f);
    Gdiplus::SolidBrush dot(theme.textDim);
    g.FillEllipse(&dot, iconRect.X + iconRect.Width * 0.26f,
                  iconRect.Y + iconRect.Height * 0.5f, iconRect.Width * 0.18f,
                  iconRect.Height * 0.18f);
  }
  const int appTextX = x + iconSize + ui.Px(6);
  DrawTextLine(g, appName, *ui.fontBold,
               appMenuActive ? theme.accentText : theme.text,
               Gdiplus::RectF((float)appTextX, (float)itemY, nameWidth + 2.0f,
                              (float)itemHeight));
  addHit(appRect, BarHitKind::AppMenu, kAppMenuIndex);
  x = appRight + ui.Px(2);

  int menuX = x;
  for (int i = 1; i < MenuCount(); ++i) {
    const std::wstring label = MenuLabel(i);
    const int bw = (int)std::ceil(TextWidth(g, *ui.font, label)) + ui.Px(18);
    RECT rect{menuX, itemY, menuX + bw, itemY + itemHeight};
    const bool active = menuOpen && activeMenu_ == i;
    drawItemBackground(rect, active,
                       hovered(BarHitKind::Menu, i) || keyboardFocus(BarHitKind::Menu, i),
                       pressed(BarHitKind::Menu, i));
    DrawTextLine(g, label, *ui.font, active ? theme.accentText : theme.text,
                 Gdiplus::RectF((float)rect.left, (float)rect.top, (float)bw,
                                (float)itemHeight),
                 Gdiplus::StringAlignmentCenter);
    addHit(rect, BarHitKind::Menu, i);
    menuX = rect.right + ui.Px(1);
  }
  int leftEnd = menuX;

  const std::wstring clock = clockText_.empty() ? FormatClock() : clockText_;
  const int clockWidth = std::max(ui.Px(62),
                                  (int)std::ceil(TextWidth(g, *ui.font, clock)) +
                                      ui.Px(22));
  const int controlWidth = itemHeight + ui.Px(7);
  const int spotlightWidth = itemHeight + ui.Px(7);
  const int trayMoreWidth = itemHeight + ui.Px(1);
  const int trayItemWidth = std::max(ui.Px(20), itemHeight - ui.Px(1));
  const int rightPad = ui.Px(7);
  const std::wstring micBadgeText = micIndicatorMuted_ ? L"Mic muted" : L"Mic on";
  const int micBadgeWidth = std::max(
      ui.Px(78),
      (int)std::ceil(TextWidth(g, *ui.fontTiny, micBadgeText)) + ui.Px(22));
  const bool showMicBadge =
      micIndicatorVisible_ && micIndicatorWindow_ == windowIndex &&
      width >= leftEnd + rightPad + clockWidth + controlWidth + spotlightWidth +
                   trayMoreWidth + micBadgeWidth + ui.Px(30);
  const int coreWidth =
      clockWidth + controlWidth + spotlightWidth + trayMoreWidth +
      (showMicBadge ? micBadgeWidth + ui.Px(2) : 0) + ui.Px(10);
  const auto& trayItems = tray_.Items();

  int availableForTray = width - rightPad - coreWidth - leftEnd - ui.Px(10);
  int trayCount = (int)(availableForTray / trayItemWidth);
  trayCount = std::clamp(trayCount, 0, 4);
  trayCount = std::min<int>(trayCount, (int)trayItems.size());
  if (width < ui.Px(980)) trayCount = 0;

  int right = width - rightPad;
  RECT clockRect{right - clockWidth, itemY, right, itemY + itemHeight};
  right = clockRect.left - ui.Px(2);
  RECT micBadgeRect{};
  if (showMicBadge) {
    micBadgeRect = RECT{right - micBadgeWidth, itemY, right, itemY + itemHeight};
    right = micBadgeRect.left - ui.Px(2);
  }
  RECT ccRect{right - controlWidth, itemY, right, itemY + itemHeight};
  right = ccRect.left - ui.Px(2);
  RECT spotRect{right - spotlightWidth, itemY, right, itemY + itemHeight};
  right = spotRect.left - ui.Px(2);
  RECT moreRect{right - trayMoreWidth, itemY, right, itemY + itemHeight};
  right = moreRect.left - ui.Px(2);

  std::vector<RECT> trayRects;
  trayRects.reserve(trayCount);
  for (int i = trayCount - 1; i >= 0; --i) {
    RECT rect{right - trayItemWidth, itemY, right, itemY + itemHeight};
    trayRects.push_back(rect);
    right = rect.left;
  }
  std::reverse(trayRects.begin(), trayRects.end());

  const bool trayActive =
      overlay_ && overlay_->IsOpen() && overlay_->CurrentPanel() == Panel::Tray;
  drawItemBackground(moreRect, false,
                     hovered(BarHitKind::TrayMore, -1) || trayActive ||
                         keyboardFocus(BarHitKind::TrayMore, -1),
                     pressed(BarHitKind::TrayMore, -1));
  DrawChevron(g,
              Gdiplus::RectF((float)moreRect.left + (moreRect.right - moreRect.left - ui.Sp(11.0f)) * 0.5f,
                             (float)moreRect.top + (itemHeight - ui.Sp(8.0f)) * 0.5f, ui.Sp(11.0f),
                             ui.Sp(8.0f)),
              theme.text, true);
  addHit(moreRect, BarHitKind::TrayMore, -1);

  for (int i = 0; i < trayCount; ++i) {
    const RECT& rect = trayRects[i];
    drawItemBackground(rect, false, hovered(BarHitKind::TrayIcon, i),
                       pressed(BarHitKind::TrayIcon, i));
    const auto& item = trayItems[i];
    const int drawSize = ui.Px(16);
    Gdiplus::RectF dest((float)rect.left + (rect.right - rect.left - drawSize) * 0.5f,
                        (float)rect.top + (rect.bottom - rect.top - drawSize) * 0.5f,
                        (float)drawSize, (float)drawSize);
    if (item->icon) {
      g.DrawImage(item->icon.get(), dest);
    } else {
      DrawRoundRect(g, dest, ui.Sp(3.0f), theme.control);
      std::wstring initial = item->name.empty() ? L"?" : item->name.substr(0, 1);
      DrawTextLine(g, initial, *ui.fontTiny, theme.textDim, dest,
                   Gdiplus::StringAlignmentCenter);
    }
    addHit(rect, BarHitKind::TrayIcon, i);
  }

  const bool spotActive =
      overlay_ && overlay_->IsOpen() && overlay_->CurrentPanel() == Panel::Spotlight;
  drawItemBackground(spotRect, false,
                     hovered(BarHitKind::Spotlight, -1) || spotActive ||
                         keyboardFocus(BarHitKind::Spotlight, -1),
                     pressed(BarHitKind::Spotlight, -1));
  DrawSearchIcon(g,
                 Gdiplus::RectF((float)spotRect.left + (spotRect.right - spotRect.left - ui.Sp(14.0f)) * 0.5f,
                                (float)spotRect.top + (itemHeight - ui.Sp(14.0f)) * 0.5f, ui.Sp(14.0f),
                                ui.Sp(14.0f)),
                 theme.text);
  addHit(spotRect, BarHitKind::Spotlight, -1);

  const bool controlActive =
      overlay_ && overlay_->IsOpen() && overlay_->CurrentPanel() == Panel::ControlCenter;
  drawItemBackground(ccRect, false,
                     hovered(BarHitKind::ControlCenter, -1) || controlActive ||
                         keyboardFocus(BarHitKind::ControlCenter, -1),
                     pressed(BarHitKind::ControlCenter, -1));
  DrawControlCenterIcon(g,
                        Gdiplus::RectF((float)ccRect.left + (ccRect.right - ccRect.left - ui.Sp(15.0f)) * 0.5f,
                                       (float)ccRect.top + (itemHeight - ui.Sp(15.0f)) * 0.5f, ui.Sp(15.0f),
                                       ui.Sp(15.0f)),
                        theme.text);
  addHit(ccRect, BarHitKind::ControlCenter, -1);

  const bool calendarActive =
      overlay_ && overlay_->IsOpen() && overlay_->CurrentPanel() == Panel::Calendar;
  drawItemBackground(clockRect, false,
                     hovered(BarHitKind::Clock, -1) || calendarActive ||
                         keyboardFocus(BarHitKind::Clock, -1),
                     pressed(BarHitKind::Clock, -1));
  DrawTextLine(g, clock, *ui.font, theme.text,
               Gdiplus::RectF((float)clockRect.left + 2.0f, (float)clockRect.top,
                              (float)(clockRect.right - clockRect.left) - 6.0f,
                              (float)itemHeight),
               Gdiplus::StringAlignmentCenter);
  addHit(clockRect, BarHitKind::Clock, -1);

  if (showMicBadge) {
    const Gdiplus::RectF badge((float)micBadgeRect.left, (float)micBadgeRect.top,
                               (float)(micBadgeRect.right - micBadgeRect.left),
                               (float)(micBadgeRect.bottom - micBadgeRect.top));
    if (micIndicatorMuted_) {
      DrawRoundRect(g, badge, ui.Sp(7.0f), Gdiplus::Color(235, 120, 45));
      DrawTextLine(g, micBadgeText, *ui.fontTiny,
                   Gdiplus::Color(255, 255, 255, 255), badge,
                   Gdiplus::StringAlignmentCenter);
    } else {
      DrawRoundRect(g, badge, ui.Sp(7.0f), theme.controlHover);
      DrawTextLine(g, micBadgeText, *ui.fontTiny, theme.text, badge,
                   Gdiplus::StringAlignmentCenter);
    }
  }
}

BarHit* Bar::HitTest(int windowIndex, int x, int y) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return nullptr;
  BarWindow& w = windows_[(size_t)windowIndex];
  POINT point{x, y};
  for (auto it = w.hits.rbegin(); it != w.hits.rend(); ++it) {
    if (PtInRect(&it->rect, point)) return &*it;
  }
  return nullptr;
}

RECT Bar::ScreenRect(int windowIndex, const RECT& clientRect) const {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return clientRect;
  HWND hwnd = windows_[(size_t)windowIndex].hwnd;
  POINT topLeft{clientRect.left, clientRect.top};
  POINT bottomRight{clientRect.right, clientRect.bottom};
  ClientToScreen(hwnd, &topLeft);
  ClientToScreen(hwnd, &bottomRight);
  return RECT{topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
}

RECT Bar::FindAnchor(int windowIndex, BarHitKind kind, int index) const {
  if (windowIndex >= 0 && windowIndex < (int)windows_.size()) {
    const BarWindow& w = windows_[(size_t)windowIndex];
    for (const BarHit& hit : w.hits) {
      if (hit.kind != kind) continue;
      if (index >= 0 && hit.index != index) continue;
      HWND hwnd = w.hwnd;
      POINT topLeft{hit.rect.left, hit.rect.top};
      POINT bottomRight{hit.rect.right, hit.rect.bottom};
      ClientToScreen(hwnd, &topLeft);
      ClientToScreen(hwnd, &bottomRight);
      return RECT{topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
    }
    RECT monitor = w.monitorRect;
    if (monitor.right <= monitor.left) monitor = PrimaryMonitorRect();
    const int height = BarHeightPxForDpi(w.dpi);
    return RECT{monitor.right - 80, monitor.top + height, monitor.right - 20,
                monitor.top + height};
  }
  RECT monitor = PrimaryMonitorRect();
  return RECT{monitor.right - 80, monitor.top + BarHeightPx(), monitor.right - 20,
              monitor.top + BarHeightPx()};
}

AppProfile Bar::ProfileForTarget() const {
  if (!target_.window) return AppProfile::Generic;
  return DetectProfile(target_.path, target_.name);
}

std::vector<std::wstring> Bar::MenuTitles() const {
  switch (ProfileForTarget()) {
    case AppProfile::Browser:
    case AppProfile::Firefox:
      return {L"File", L"Edit", L"View", L"History", L"Bookmarks", L"Window", L"Help"};
    case AppProfile::Explorer:
      return {L"File", L"Edit", L"View", L"Go", L"Window", L"Help"};
    case AppProfile::Notepad:
      return {L"File", L"Edit", L"View", L"Window", L"Help"};
    case AppProfile::Terminal:
      return {L"File", L"Edit", L"View", L"Window", L"Help"};
    case AppProfile::VsCode:
      return {L"File", L"Edit", L"Selection", L"View", L"Go", L"Window", L"Help"};
    case AppProfile::Word:
    case AppProfile::Excel:
    case AppProfile::PowerPoint:
      return {L"File", L"Edit", L"View", L"Insert", L"Format", L"Window", L"Help"};
    case AppProfile::Generic:
    default:
      return {L"File", L"Edit", L"View", L"Window", L"Help"};
  }
}

int Bar::MenuCount() const { return 1 + (int)MenuTitles().size(); }

RECT Bar::MenuAnchor(int index) const {
  return MenuAnchorForWindow(activeWindow_, index);
}

RECT Bar::MenuAnchorForWindow(int windowIndex, int index) const {
  if (index == 0) return FindAnchor(windowIndex, BarHitKind::Apple, 0);
  if (index == kAppMenuIndex)
    return FindAnchor(windowIndex, BarHitKind::AppMenu, kAppMenuIndex);
  return FindAnchor(windowIndex, BarHitKind::Menu, index);
}

std::wstring Bar::MenuLabel(int index) const {
  if (index == 0) return L"System";
  if (index == kAppMenuIndex)
    return target_.name.empty() ? L"Application" : target_.name;
  const std::vector<std::wstring> titles = MenuTitles();
  if (index < 1 || index > (int)titles.size()) return L"";
  return titles[(size_t)index - 1];
}

void Bar::OpenMenu(int windowIndex, int index) {
  if (!overlay_ || index == -1 || index < kAppMenuIndex || index >= MenuCount()) return;
  activeWindow_ = std::clamp(windowIndex, 0, std::max(0, (int)windows_.size() - 1));
  const RECT anchor = MenuAnchorForWindow(activeWindow_, index);
  overlay_->ShowMenu(index, MenuLabel(index), BuildMenu(index), anchor);
  activeMenu_ = index;
  RedrawAll();
}

void Bar::OpenMenuFromBar(int windowIndex, int index) {
  OpenMenu(windowIndex, index);
}

void Bar::SwitchMenu(int currentIndex, int direction) {
  if (!overlay_ || !overlay_->IsOpen()) return;
  const std::vector<int> order = MenuOrder();
  auto it = std::find(order.begin(), order.end(), currentIndex);
  int position = it == order.end() ? 0 : (int)(it - order.begin());
  position = (position + direction + (int)order.size()) % (int)order.size();
  OpenMenu(activeWindow_, order[(size_t)position]);
}

std::vector<int> Bar::MenuOrder() const {
  // Visual left-to-right order: Apple, application menu, then app menus.
  std::vector<int> order;
  order.reserve(MenuCount() + 1);
  order.push_back(0);
  order.push_back(kAppMenuIndex);
  for (int i = 1; i < MenuCount(); ++i) order.push_back(i);
  return order;
}

int Bar::SelectedMenuIndex() const {
  if (keyboardKind_ == BarHitKind::Apple) return 0;
  if (keyboardKind_ == BarHitKind::AppMenu) return kAppMenuIndex;
  if (keyboardKind_ == BarHitKind::Menu) return keyboardIndex_;
  return 0;
}

void Bar::SetKeyboardMenu(int menuIndex) {
  if (menuIndex == 0) {
    keyboardKind_ = BarHitKind::Apple;
    keyboardIndex_ = 0;
  } else if (menuIndex == kAppMenuIndex) {
    keyboardKind_ = BarHitKind::AppMenu;
    keyboardIndex_ = kAppMenuIndex;
  } else {
    keyboardKind_ = BarHitKind::Menu;
    keyboardIndex_ = menuIndex;
  }
}

void Bar::FocusTopLevelMenuAt(int position) {
  if (keyboardWindow_ < 0) return;
  const std::vector<int> order = MenuOrder();
  if (order.empty()) return;
  position = std::clamp(position, 0, (int)order.size() - 1);
  SetKeyboardMenu(order[(size_t)position]);
  RedrawAll();
}

void Bar::SelectTopLevelMenu(int direction) {
  if (keyboardWindow_ < 0) return;
  const std::vector<int> order = MenuOrder();
  auto it = std::find(order.begin(), order.end(), SelectedMenuIndex());
  int position = it == order.end() ? 0 : (int)(it - order.begin());
  position = (position + direction + (int)order.size()) % (int)order.size();
  FocusTopLevelMenuAt(position);
}

int Bar::PickBarWindow(HWND restore) const {
  auto findOnMonitor = [&](HMONITOR monitor) {
    if (!monitor) return -1;
    for (int i = 0; i < (int)windows_.size(); ++i) {
      const BarWindow& w = windows_[(size_t)i];
      if (w.hwnd && IsWindowVisible(w.hwnd) && w.monitor == monitor) return i;
    }
    return -1;
  };
  int pick = restore
                 ? findOnMonitor(MonitorFromWindow(restore, MONITOR_DEFAULTTONEAREST))
                 : -1;
  if (pick < 0) {
    POINT cursor{0, 0};
    GetCursorPos(&cursor);
    pick = findOnMonitor(MonitorForPoint(cursor));
  }
  if (pick < 0) {
    for (int i = 0; i < (int)windows_.size(); ++i) {
      if (windows_[(size_t)i].hwnd && IsWindowVisible(windows_[(size_t)i].hwnd)) {
        pick = i;
        break;
      }
    }
  }
  return pick;
}

void Bar::FocusMenuBar() {
  if (!overlay_ || windows_.empty()) return;
  // The shortcut is also the way back when the bar was hidden from the tray.
  if (barHidden_) ShowBar();
  const HWND previousRestore = focusRestoreWindow_;
  // A popover owns the keyboard; close it first so its app can be remembered.
  if (overlay_->IsOpen()) overlay_->Close(true);
  LeaveMenuBarFocus(false);

  HWND restore = GetForegroundWindow();
  if (!IsValidTarget(restore)) restore = previousRestore;
  if (!IsValidTarget(restore)) restore = nullptr;
  const int pick = PickBarWindow(restore);
  if (pick < 0) return;
  EnterMenuBarKeyboard(pick, 0, restore);
}

void Bar::FocusStatusArea() {
  if (!overlay_ || windows_.empty()) return;
  // The shortcut is also the way back when the bar was hidden from the tray.
  if (barHidden_) ShowBar();
  const HWND previousRestore = focusRestoreWindow_;
  if (overlay_->IsOpen()) overlay_->Close(true);
  LeaveMenuBarFocus(false);

  HWND restore = GetForegroundWindow();
  if (!IsValidTarget(restore)) restore = previousRestore;
  if (!IsValidTarget(restore)) restore = nullptr;
  const int pick = PickBarWindow(restore);
  if (pick < 0) return;
  // Start at the clock, like macOS Ctrl+F8, then move left through the status items.
  keyboardKind_ = BarHitKind::Clock;
  keyboardIndex_ = -1;
  EnterBarKeyboard(pick, restore);
}

void Bar::EnterBarKeyboard(int windowIndex, HWND restore) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  if (!w.hwnd || !IsWindowVisible(w.hwnd)) return;
  activeWindow_ = windowIndex;
  keyboardWindow_ = windowIndex;
  focusRestoreWindow_ = IsValidTarget(restore) ? restore : nullptr;
  // The bar is normally WS_EX_NOACTIVATE. Allow it to take focus only for this
  // keyboard session so arrows reach WM_KEYDOWN.
  const LONG_PTR style = GetWindowLongPtrW(w.hwnd, GWL_EXSTYLE);
  SetWindowLongPtrW(w.hwnd, GWL_EXSTYLE, style & ~(LONG_PTR)WS_EX_NOACTIVATE);
  RedrawAll();
  if (!ActivateWindow(w.hwnd) && GetForegroundWindow() != w.hwnd) {
    LeaveMenuBarFocus(false);
    return;
  }
  SetFocus(w.hwnd);
}

void Bar::EnterMenuBarKeyboard(int windowIndex, int menuIndex, HWND restore) {
  SetKeyboardMenu(menuIndex);
  EnterBarKeyboard(windowIndex, restore);
}

void Bar::ReturnToMenuBar(int menuIndex) {
  if (!overlay_ || !overlay_->IsOpen() || overlay_->CurrentPanel() != Panel::Menu) return;
  const HWND restore = overlay_->RestoreWindow();
  int windowIndex = activeWindow_;
  // Close without restoring the app so the bar can take focus instead.
  overlay_->Close(false);
  if (windows_.empty()) return;
  if (windowIndex < 0 || windowIndex >= (int)windows_.size() ||
      !windows_[(size_t)windowIndex].hwnd ||
      !IsWindowVisible(windows_[(size_t)windowIndex].hwnd)) {
    windowIndex = -1;
    for (int i = 0; i < (int)windows_.size(); ++i) {
      if (windows_[(size_t)i].hwnd && IsWindowVisible(windows_[(size_t)i].hwnd)) {
        windowIndex = i;
        break;
      }
    }
  }
  if (windowIndex < 0) {
    if (IsValidTarget(restore)) ActivateWindow(restore);
    return;
  }
  EnterMenuBarKeyboard(windowIndex, menuIndex, restore);
}

bool Bar::RegisterMicMuteHotkey(unsigned modifiers, unsigned virtualKey) {
  HWND h = (coordinatorWindow_ && IsWindow(coordinatorWindow_)) ? coordinatorWindow_ : hwnd();
  if (!h) return false;
  if (micHotkeyRegistered_) {
    UnregisterHotKey(h, 4);
    micHotkeyRegistered_ = false;
  }
  micHotkeyRegistered_ =
      RegisterHotKey(h, 4, modifiers | MOD_NOREPEAT, virtualKey) != FALSE;
  return micHotkeyRegistered_;
}

bool Bar::SetMicMuteHotkey(unsigned modifiers, unsigned virtualKey) {
  if (!IsValidMicHotkey(modifiers, virtualKey)) return false;
  if (modifiers == micMuteModifiers_ && virtualKey == micMuteKey_ &&
      micHotkeyRegistered_)
    return true;
  const bool wasSuspended = micHotkeySuspended_;
  const unsigned oldModifiers = micMuteModifiers_;
  const unsigned oldKey = micMuteKey_;
  if (!RegisterMicMuteHotkey(modifiers, virtualKey)) {
    // Keep the previous shortcut usable if the new combination is taken. While
    // recording, leave it suspended so the current combination can be retried.
    if (!wasSuspended) RegisterMicMuteHotkey(oldModifiers, oldKey);
    return false;
  }
  micHotkeySuspended_ = false;
  micMuteModifiers_ = modifiers;
  micMuteKey_ = virtualKey;
  WritePrefDword(L"MicMuteHotkey", ((DWORD)modifiers << 16) | virtualKey);
  return true;
}

void Bar::SuspendMicMuteHotkey() {
  if (micHotkeySuspended_) return;
  if (micHotkeyRegistered_) {
    HWND h = (coordinatorWindow_ && IsWindow(coordinatorWindow_)) ? coordinatorWindow_ : hwnd();
    if (h) UnregisterHotKey(h, 4);
    micHotkeyRegistered_ = false;
  }
  micHotkeySuspended_ = true;
}

void Bar::ResumeMicMuteHotkey() {
  if (!micHotkeySuspended_) return;
  micHotkeySuspended_ = false;
  RegisterMicMuteHotkey(micMuteModifiers_, micMuteKey_);
}

void Bar::SetMicDeviceId(const std::wstring& id) {
  if (id == micDeviceId_) return;
  micDeviceId_ = id;
  WritePrefString(L"MicMuteDevice", id);
}

void Bar::ToggleMicrophoneMute() {
  const MicrophoneState mic = QueryMicrophone(micDeviceId_);
  if (!mic.available) return;
  const bool muted = !mic.muted;
  if (!SetMicrophoneMuted(muted, micDeviceId_)) return;
  micIndicatorMuted_ = muted;
  micIndicatorVisible_ = true;
  micIndicatorWindow_ = -1;
  const HWND foreground = GetForegroundWindow();
  if (foreground && !IsOurWindow(foreground)) {
    const HMONITOR monitor = MonitorFromWindow(foreground, MONITOR_DEFAULTTONEAREST);
    for (int i = 0; i < (int)windows_.size(); ++i) {
      if (windows_[(size_t)i].hwnd && windows_[(size_t)i].monitor == monitor) {
        micIndicatorWindow_ = i;
        break;
      }
    }
  }
  if (micIndicatorWindow_ < 0)
    micIndicatorWindow_ =
        std::clamp(activeWindow_, 0, std::max(0, (int)windows_.size() - 1));
  const HWND timerWindow =
      (coordinatorWindow_ && IsWindow(coordinatorWindow_)) ? coordinatorWindow_ : hwnd();
  if (timerWindow) SetTimer(timerWindow, 5, 2200, nullptr);
  RedrawAll();
}

void Bar::LeaveMenuBarFocus(bool restoreFocus) {
  if (keyboardWindow_ < 0) return;
  const int index = keyboardWindow_;
  keyboardWindow_ = -1;
  keyboardKind_ = BarHitKind::None;
  keyboardIndex_ = -1;
  const HWND restore = focusRestoreWindow_;
  focusRestoreWindow_ = nullptr;
  if (index >= 0 && index < (int)windows_.size() && windows_[(size_t)index].hwnd) {
    HWND barWindow = windows_[(size_t)index].hwnd;
    const LONG_PTR style = GetWindowLongPtrW(barWindow, GWL_EXSTYLE);
    SetWindowLongPtrW(barWindow, GWL_EXSTYLE, style | (LONG_PTR)WS_EX_NOACTIVATE);
  }
  RedrawAll();
  if (restoreFocus && IsValidTarget(restore)) ActivateWindow(restore);
}

void Bar::OpenKeyboardMenu() {
  if (keyboardWindow_ < 0 || !overlay_) return;
  const int menuIndex = SelectedMenuIndex();
  const int windowIndex = keyboardWindow_;
  const HWND restore = focusRestoreWindow_;
  // Drop the bar's temporary focus state, then let the overlay take over.
  LeaveMenuBarFocus(false);
  OpenMenu(windowIndex, menuIndex);
  // The bar was foreground while the popover opened, so Present could not
  // remember the app that had focus before Ctrl+F2. Restore it explicitly.
  if (restore) overlay_->SetRestoreWindow(restore);
}

void Bar::SelectStatusItem(int direction) {
  if (keyboardWindow_ < 0) return;
  int position = StatusPosition(keyboardKind_);
  position = (position + direction + kStatusCount) % kStatusCount;
  keyboardKind_ = kStatusOrder[position];
  keyboardIndex_ = -1;
  RedrawAll();
}

void Bar::FocusStatusItemAt(int position) {
  if (keyboardWindow_ < 0) return;
  position = std::clamp(position, 0, kStatusCount - 1);
  keyboardKind_ = kStatusOrder[position];
  keyboardIndex_ = -1;
  RedrawAll();
}

void Bar::OpenKeyboardStatus() {
  if (keyboardWindow_ < 0 || !overlay_) return;
  const int windowIndex = keyboardWindow_;
  const HWND restore = focusRestoreWindow_;
  const BarHitKind kind = keyboardKind_;
  LeaveMenuBarFocus(false);
  switch (kind) {
    case BarHitKind::TrayMore:
      OpenTrayFromBar(windowIndex);
      break;
    case BarHitKind::Spotlight:
      OpenSpotlightFromBar(windowIndex);
      break;
    case BarHitKind::ControlCenter:
      OpenControlCenterFromBar(windowIndex);
      break;
    case BarHitKind::Clock:
      OpenCalendarFromBar(windowIndex);
      break;
    default:
      return;
  }
  if (restore) overlay_->SetRestoreWindow(restore);
}

void Bar::OnKeyDown(int windowIndex, WPARAM key) {
  if (windowIndex < 0 || windowIndex != keyboardWindow_) return;
  const bool status = IsStatusKind(keyboardKind_);
  switch (key) {
    case VK_LEFT:
      if (status)
        SelectStatusItem(-1);
      else
        SelectTopLevelMenu(-1);
      return;
    case VK_RIGHT:
      if (status)
        SelectStatusItem(1);
      else
        SelectTopLevelMenu(1);
      return;
    case VK_HOME:
      if (status)
        FocusStatusItemAt(0);
      else
        FocusTopLevelMenuAt(0);
      return;
    case VK_END:
      if (status)
        FocusStatusItemAt(kStatusCount - 1);
      else
        FocusTopLevelMenuAt((int)MenuOrder().size() - 1);
      return;
    case VK_DOWN:
    case VK_RETURN:
    case VK_SPACE:
      if (status)
        OpenKeyboardStatus();
      else
        OpenKeyboardMenu();
      return;
    case VK_ESCAPE:
      LeaveMenuBarFocus(true);
      return;
    default:
      return;
  }
}

void Bar::OpenSettingsFromBar(int windowIndex) {
  if (!overlay_) return;
  activeWindow_ = std::clamp(windowIndex, 0, std::max(0, (int)windows_.size() - 1));
  overlay_->ShowSettings(FindAnchor(activeWindow_, BarHitKind::Menu, 2));
}

void Bar::OpenTrayFromBar(int windowIndex) {
  if (!overlay_) return;
  activeWindow_ = std::clamp(windowIndex, 0, std::max(0, (int)windows_.size() - 1));
  if (tray_.Items().empty() || GetTickCount64() - lastTrayRefresh_ > 5000)
    RefreshTray();
  overlay_->ShowTray(FindAnchor(activeWindow_, BarHitKind::TrayMore, -1));
}

void Bar::OpenTrayPopover() { OpenTrayFromBar(activeWindow_); }

void Bar::OpenTrayPopoverOnMonitor(HMONITOR monitor) {
  int best = 0;
  for (int i = 0; i < (int)windows_.size(); ++i) {
    if (windows_[(size_t)i].monitor == monitor) {
      best = i;
      break;
    }
  }
  OpenTrayFromBar(best);
}

void Bar::OpenCalendarFromBar(int windowIndex) {
  if (!overlay_) return;
  activeWindow_ = std::clamp(windowIndex, 0, std::max(0, (int)windows_.size() - 1));
  overlay_->ShowCalendar(FindAnchor(activeWindow_, BarHitKind::Clock, -1));
}

void Bar::OpenControlCenterFromBar(int windowIndex) {
  if (!overlay_) return;
  activeWindow_ = std::clamp(windowIndex, 0, std::max(0, (int)windows_.size() - 1));
  overlay_->ShowControlCenter(FindAnchor(activeWindow_, BarHitKind::ControlCenter, -1));
}

void Bar::OpenSpotlightFromBar(int windowIndex) {
  if (!overlay_) return;
  activeWindow_ = std::clamp(windowIndex, 0, std::max(0, (int)windows_.size() - 1));
  overlay_->ShowSpotlightOnMonitor(MonitorForWindowIndex(activeWindow_));
}

void Bar::RequestSpotlight() {
  if (!overlay_) return;
  if (overlay_->IsOpen()) {
    if (overlay_->CurrentPanel() == Panel::Spotlight) {
      overlay_->Close(true);
      return;
    }
    overlay_->Close(false);
  }
  POINT cursor{0, 0};
  GetCursorPos(&cursor);
  overlay_->ShowSpotlightOnMonitor(MonitorForPoint(cursor));
}

void Bar::OnOverlayClosed() {
  activeMenu_ = -1;
  RedrawAll();
}

void Bar::DismissOverlay(bool restoreFocus) {
  if (overlay_ && overlay_->IsOpen()) overlay_->Close(restoreFocus);
}

void Bar::ExecuteFromOverlay(Cmd command) {
  if (overlay_ && overlay_->IsOpen()) overlay_->Close(true);
  ExecuteCommand(command);
}

void Bar::InvokeTrayItem(const std::shared_ptr<TrayItem>& item, bool contextMenu) {
  if (!item) return;
  ActivateTrayItem(*item, contextMenu);
}

void Bar::RefreshTray() {
  tray_.Refresh();
  lastTrayRefresh_ = GetTickCount64();
  RedrawAll();
}

void Bar::ReloadTheme() {
  ui_.theme = LoadTheme();
  for (BarWindow& w : windows_) w.ui.theme = ui_.theme;
  if (overlay_) overlay_->SetTheme(ui_.theme);
  RedrawAll();
}

void Bar::ApplyBarVisibility() {
  for (int i = 0; i < (int)windows_.size(); ++i) {
    BarWindow& w = windows_[(size_t)i];
    if (!w.hwnd) continue;
    if (barHidden_) {
      // Hand the reserved strip back to the desktop, then take the bar away.
      UnregisterAppBar(i);
      w.hiddenForFullscreen = false;
      ShowWindow(w.hwnd, SW_HIDE);
    }
  }
  if (!barHidden_) PositionAllAppBars();
}

void Bar::SetBarHidden(bool hidden) {
  if (barHidden_ == hidden) return;
  barHidden_ = hidden;
  if (hidden) {
    if (overlay_ && overlay_->IsOpen()) overlay_->Close(false);
    HideTooltip();
  } else {
    for (BarWindow& w : windows_) w.hiddenForFullscreen = false;
  }
  ApplyBarVisibility();
  if (!hidden) {
    RefreshTarget();
    RedrawAll();
  }
  UpdateTrayIcon();
}

void Bar::ShowBar() { SetBarHidden(false); }

void Bar::HideBar() { SetBarHidden(true); }

void Bar::ToggleBarVisibility() { SetBarHidden(!barHidden_); }

void Bar::UpdateTrayIcon() {
  if (notifyIcon_) notifyIcon_->SetBarVisible(!barHidden_);
}

void Bar::ExecuteTrayCommand(ShellTrayCommand command) {
  switch (command) {
    case ShellTrayCommand::ShowBar: ShowBar(); break;
    case ShellTrayCommand::HideBar: HideBar(); break;
    case ShellTrayCommand::ToggleBar: ToggleBarVisibility(); break;
    case ShellTrayCommand::Settings: OpenSettingsPanel(); break;
    case ShellTrayCommand::Quit: ExecuteCommand(Cmd::Quit); break;
    case ShellTrayCommand::None: break;
  }
}

void Bar::OpenSettingsPanel() {
  if (!overlay_) return;
  RECT anchor{};
  if (!barHidden_ && !windows_.empty()) {
    activeWindow_ = std::clamp(activeWindow_, 0, std::max(0, (int)windows_.size() - 1));
    anchor = MenuAnchorForWindow(activeWindow_, 2);
  } else {
    // No bar on screen, so open the panel under the tray icon that was used.
    POINT cursor{0, 0};
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorForPoint(cursor);
    const RECT monitorRect = MonitorRectForMonitor(monitor);
    const int height = BarHeightPxForDpi(DpiForMonitor(monitor));
    anchor = RECT{cursor.x - 40, monitorRect.top, cursor.x + 40,
                  monitorRect.top + height};
  }
  overlay_->ShowSettings(anchor);
}

void Bar::EnsureBarsHealthy() {
  // The shell can still be starting when ZanBar launches, so keep asking for
  // the tray icon until the notification area accepts it.
  if (notifyIcon_ && !notifyIcon_->Added()) notifyIcon_->Ensure();
  if (barHidden_ || windows_.empty()) return;
  auto drift = [](int a, int b) { return a > b ? a - b : b - a; };
  bool repaired = false;
  for (int i = 0; i < (int)windows_.size(); ++i) {
    BarWindow& w = windows_[(size_t)i];
    if (!w.hwnd || w.hiddenForFullscreen) continue;
    const HMONITOR monitor =
        w.monitor ? w.monitor : MonitorFromWindow(w.hwnd, MONITOR_DEFAULTTONEAREST);
    RECT actual{};
    bool needsWork = !IsWindowVisible(w.hwnd) || !w.appBarRegistered ||
                     !GetWindowRect(w.hwnd, &actual);
    if (!needsWork) {
      const RECT monitorRect = MonitorRectForMonitor(monitor);
      const int height = BarHeightPxForDpi(w.dpi);
      needsWork = drift(actual.left, monitorRect.left) > 2 ||
                  drift(actual.top, monitorRect.top) > 2 ||
                  drift(actual.right, monitorRect.right) > 2 ||
                  drift(actual.bottom - actual.top, height) > 2;
    }
    if (!needsWork) {
      // Something topmost parked over the strip (a vendor monitor widget, a
      // desktop utility) covers the bar without moving it. Re-seat above it.
      const POINT probe{(actual.left + actual.right) / 2, actual.top + 4};
      HWND above = WindowFromPoint(probe);
      if (above && above != w.hwnd && !IsChild(w.hwnd, above)) needsWork = true;
    }
    if (needsWork) {
      w.monitor = monitor;
      w.monitorRect = MonitorRectForMonitor(monitor);
      w.hiddenForFullscreen = false;
      PositionAppBar(i);
      repaired = true;
    }
  }
  if (repaired) RefreshTarget();
}

void Bar::ShowError(const std::wstring& message) {
  MessageBoxW(nullptr, message.c_str(), kAppName, MB_OK | MB_ICONERROR);
}

void Bar::ExecuteCommand(Cmd command) {
  HWND target = target_.window;
  const bool hasTarget = target && IsWindow(target) && !IsOurWindow(target);
  auto confirm = [&](const wchar_t* text) {
    return MessageBoxW(nullptr, text, kAppName,
                       MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) == IDOK;
  };

  switch (command) {
    case Cmd::About:
      if (overlay_) {
        POINT cursor{0, 0};
        GetCursorPos(&cursor);
        overlay_->ShowAboutOnMonitor(MonitorForPoint(cursor));
      }
      return;
    case Cmd::ZanBarSettings:
      OpenSettingsPanel();
      return;
    case Cmd::Settings:
      OpenSettingsPage(L"");
      return;
    case Cmd::AppStore:
      OpenUrl(L"ms-windows-store://home");
      return;
    case Cmd::TaskManager:
      LaunchCommand(L"taskmgr.exe");
      return;
    case Cmd::LockScreen:
      LockWorkstationSafe();
      return;
    case Cmd::Sleep:
      SleepMachine();
      return;
    case Cmd::Restart:
      if (confirm(L"Restart Windows?\n\nAll applications will be closed.")) {
        bool denied = false;
        if (!RestartMachine(&denied) && denied)
          ShowError(L"Windows did not allow ZanBar to restart the computer.");
      }
      return;
    case Cmd::ShutDown:
      if (confirm(L"Shut down Windows?\n\nAll applications will be closed.")) {
        bool denied = false;
        if (!ShutdownMachine(&denied) && denied)
          ShowError(L"Windows did not allow ZanBar to shut down the computer.");
      }
      return;
    case Cmd::LogOut:
      if (confirm(L"Sign out of Windows?\n\nAll applications will be closed.")) {
        if (!SignOutUser())
          ShowError(L"Windows did not allow ZanBar to sign out.");
      }
      return;
    case Cmd::Quit:
      if (overlay_ && overlay_->IsOpen()) overlay_->Close(true);
      Destroy();
      PostQuitMessage(0);
      return;
    case Cmd::RestartExplorer:
      if (confirm(L"Restart Windows Explorer?\n\nEvery File Explorer window, the "
                  L"taskbar and the desktop will close and reopen.")) {
        if (!RestartExplorer())
          ShowError(L"ZanBar could not restart Windows Explorer.\n\n"
                    L"Windows Explorer may be running with higher privileges.");
      }
      return;
    case Cmd::HelpWindows:
      OpenUrl(L"https://support.microsoft.com/windows");
      return;
    default:
      break;
  }

  if (!hasTarget) return;
  switch (command) {
    case Cmd::FileNew: SendShortcut(target, L'N'); break;
    case Cmd::FileOpen: SendShortcut(target, L'O'); break;
    case Cmd::FileSave: SendShortcut(target, L'S'); break;
    case Cmd::FileClose: SendShortcut(target, L'W'); break;
    case Cmd::EditUndo: SendShortcut(target, L'Z'); break;
    case Cmd::EditRedo: SendShortcut(target, L'Y'); break;
    case Cmd::EditCut: SendShortcut(target, L'X'); break;
    case Cmd::EditCopy: SendShortcut(target, L'C'); break;
    case Cmd::EditPaste: SendShortcut(target, L'V'); break;
    case Cmd::EditSelectAll: SendShortcut(target, L'A'); break;
    case Cmd::ViewFullScreen: SendShortcut(target, VK_F11, false); break;
    case Cmd::AlwaysOnTop:
      ToggleTopmost(target);
      break;
    case Cmd::Minimize:
      ActivateWindow(target);
      PostMessageW(target, WM_SYSCOMMAND, SC_MINIMIZE, 0);
      break;
    case Cmd::Zoom:
      ActivateWindow(target);
      PostMessageW(target, WM_SYSCOMMAND, IsZoomed(target) ? SC_RESTORE : SC_MAXIMIZE, 0);
      break;
    case Cmd::ActivateWindowCommand:
      ActivateWindow(target);
      break;
    case Cmd::CloseWindow:
      ActivateWindow(target);
      PostMessageW(target, WM_CLOSE, 0, 0);
      break;
    case Cmd::AppInformation: {
      std::wstring details = L"Application: " + target_.name + L"\n";
      if (!target_.path.empty()) details += L"Executable: " + target_.path + L"\n";
      details += L"Process ID: " + std::to_wstring(target_.pid) + L"\n";
      wchar_t windowTitle[256]{};
      if (GetWindowTextW(target, windowTitle, 256) > 0)
        details += std::wstring(L"Window: ") + windowTitle + L"\n";
      MessageBoxW(nullptr, details.c_str(),
                  (L"About " + target_.name).c_str(), MB_OK | MB_ICONINFORMATION);
      break;
    }
    case Cmd::CenterWindow:
      ActivateWindow(target);
      CenterWindowOnMonitor(target);
      break;
    case Cmd::SnapLeft:
      ActivateWindow(target);
      SnapWindow(target, -1);
      break;
    case Cmd::SnapRight:
      ActivateWindow(target);
      SnapWindow(target, 1);
      break;
    default:
      break;
  }
}

std::wstring Bar::TooltipForHit(int windowIndex, int x, int y) {
  BarHit* hit = HitTest(windowIndex, x, y);
  if (!hit) return L"";
  switch (hit->kind) {
    case BarHitKind::Apple:
      return L"ZanBar menu\nSystem, power and ZanBar options";
    case BarHitKind::AppMenu:
      return MenuLabel(kAppMenuIndex) + L"\nApplication menu";
    case BarHitKind::Menu:
      return MenuLabel(hit->index) + L" menu";
    case BarHitKind::Clock:
      return FormatClockTooltip(clockText_);
    case BarHitKind::ControlCenter:
      return L"Control Center\nWi-Fi, Bluetooth, appearance and sound";
    case BarHitKind::Spotlight:
      return L"Spotlight search\nCtrl+Alt+Space";
    case BarHitKind::TrayMore:
      return L"Show all notification icons";
    case BarHitKind::TrayIcon: {
      const auto& items = tray_.Items();
      if (hit->index >= 0 && hit->index < (int)items.size() && items[hit->index]) {
        std::wstring tip = items[hit->index]->name;
        if (!tip.empty()) {
          tip += L"\nLeft-click to activate, right-click for its menu";
          return tip;
        }
      }
      return L"Notification icon\nLeft-click to activate, right-click for its menu";
    }
    default:
      return L"";
  }
}

void Bar::UpdateTooltip(int windowIndex, int x, int y) {
  if (!tooltip_) return;
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  HWND hwnd = windows_[(size_t)windowIndex].hwnd;
  const std::wstring text = TooltipForHit(windowIndex, x, y);
  tooltipText_ = text;
  TOOLINFOW ti{};
  ti.cbSize = sizeof(ti);
  ti.hwnd = hwnd;
  ti.uId = (UINT_PTR)hwnd;
  if (text.empty()) {
    SendMessageW(tooltip_, TTM_POP, 0, 0);
    ti.lpszText = const_cast<LPWSTR>(L"");
    SendMessageW(tooltip_, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
  } else {
    ti.lpszText = const_cast<LPWSTR>(tooltipText_.c_str());
    SendMessageW(tooltip_, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
  }
}

void Bar::HideTooltip() {
  if (tooltip_) SendMessageW(tooltip_, TTM_POP, 0, 0);
}

void Bar::OnMouseMove(int windowIndex, int x, int y) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  BarHit* hit = HitTest(windowIndex, x, y);
  const BarHitKind kind = hit ? hit->kind : BarHitKind::None;
  const int index = hit ? hit->index : -1;
  if (kind != w.hoveredKind || index != w.hoveredIndex) {
    w.hoveredKind = kind;
    w.hoveredIndex = index;
    Redraw(windowIndex);
    UpdateTooltip(windowIndex, x, y);
    if (overlay_ && overlay_->IsOpen() && overlay_->CurrentPanel() == Panel::Menu &&
        (kind == BarHitKind::Menu || kind == BarHitKind::Apple ||
         kind == BarHitKind::AppMenu)) {
      const int menu = kind == BarHitKind::Apple ? 0
                       : kind == BarHitKind::AppMenu ? kAppMenuIndex
                                                     : index;
      if (menu != activeMenu_) {
        activeWindow_ = windowIndex;
        OpenMenu(windowIndex, menu);
      }
    }
  }
  if (!w.trackingMouse) {
    TRACKMOUSEEVENT track{sizeof(track)};
    track.dwFlags = TME_LEAVE;
    track.hwndTrack = w.hwnd;
    if (TrackMouseEvent(&track)) w.trackingMouse = true;
  }
}

void Bar::OnMouseLeave(int windowIndex) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  w.trackingMouse = false;
  if (w.hoveredKind != BarHitKind::None || w.pressedKind != BarHitKind::None) {
    w.hoveredKind = BarHitKind::None;
    w.hoveredIndex = -1;
    w.pressedKind = BarHitKind::None;
    w.pressedIndex = -1;
    Redraw(windowIndex);
  }
  HideTooltip();
}

void Bar::OnLeftDown(int windowIndex, int x, int y) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size() || !overlay_) return;
  // A mouse click ends the keyboard session; restore the app first so an
  // opened menu remembers it as the window to return to.
  if (keyboardWindow_ >= 0) LeaveMenuBarFocus(true);
  BarWindow& w = windows_[(size_t)windowIndex];
  BarHit* hit = HitTest(windowIndex, x, y);
  if (!hit) return;
  activeWindow_ = windowIndex;
  w.pressedKind = hit->kind;
  w.pressedIndex = hit->index;
  Redraw(windowIndex);
  HideTooltip();
  const BarHitKind kind = hit->kind;
  const int index = hit->index;
  const bool wasOpen = overlay_->IsOpen();
  const Panel wasPanel = overlay_->CurrentPanel();
  const int wasMenu = activeMenu_;
  auto clearPressed = [&]() {
    w.pressedKind = BarHitKind::None;
    w.pressedIndex = -1;
    Redraw(windowIndex);
  };

  switch (kind) {
    case BarHitKind::Apple:
    case BarHitKind::AppMenu:
    case BarHitKind::Menu: {
      const int menu = kind == BarHitKind::Apple ? 0
                       : kind == BarHitKind::AppMenu ? kAppMenuIndex
                                                     : index;
      if (wasOpen && wasPanel == Panel::Menu && wasMenu == menu) {
        overlay_->Close(true);
        clearPressed();
        return;
      }
      if (wasOpen) overlay_->Close(false);
      OpenMenu(windowIndex, menu);
      clearPressed();
      // Keep hover highlight while menu is open; pressed is momentary.
      return;
    }
    case BarHitKind::TrayIcon:
      // Activate on release so the pointer-up cannot land on the flyout that
      // the tray icon just opened.
      return;
    case BarHitKind::TrayMore:
      if (wasOpen && wasPanel == Panel::Tray) {
        overlay_->Close(true);
      } else {
        if (wasOpen) overlay_->Close(false);
        OpenTrayFromBar(windowIndex);
      }
      clearPressed();
      return;
    case BarHitKind::Spotlight:
      if (wasOpen && wasPanel == Panel::Spotlight) {
        overlay_->Close(true);
      } else {
        if (wasOpen) overlay_->Close(false);
        OpenSpotlightFromBar(windowIndex);
      }
      clearPressed();
      return;
    case BarHitKind::ControlCenter:
      if (wasOpen && wasPanel == Panel::ControlCenter) {
        overlay_->Close(true);
      } else {
        if (wasOpen) overlay_->Close(false);
        OpenControlCenterFromBar(windowIndex);
      }
      clearPressed();
      return;
    case BarHitKind::Clock:
      if (wasOpen && wasPanel == Panel::Calendar) {
        overlay_->Close(true);
      } else {
        if (wasOpen) overlay_->Close(false);
        OpenCalendarFromBar(windowIndex);
      }
      clearPressed();
      return;
    default:
      clearPressed();
      return;
  }
}

void Bar::OnLeftUp(int windowIndex, int x, int y) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  if (w.pressedKind == BarHitKind::TrayIcon) {
    BarHit* hit = HitTest(windowIndex, x, y);
    const int index = hit && hit->kind == BarHitKind::TrayIcon ? hit->index : -1;
    const bool activate = index >= 0 && index == w.pressedIndex;
    w.pressedKind = BarHitKind::None;
    w.pressedIndex = -1;
    Redraw(windowIndex);
    if (activate) {
      if (overlay_ && overlay_->IsOpen()) overlay_->Close(false);
      const auto& items = tray_.Items();
      if (index < (int)items.size()) InvokeTrayItem(items[index]);
    }
  } else if (w.pressedKind != BarHitKind::None) {
    w.pressedKind = BarHitKind::None;
    w.pressedIndex = -1;
    Redraw(windowIndex);
  }
}

void Bar::OnRightDown(int windowIndex, int x, int y) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size() || !overlay_) return;
  if (keyboardWindow_ >= 0) LeaveMenuBarFocus(true);
  BarHit* hit = HitTest(windowIndex, x, y);
  if (!hit) {
    // Right-click on empty bar opens the ZanBar menu for discoverability.
    OnLeftDown(windowIndex, x, y);
    return;
  }
  if (hit->kind == BarHitKind::TrayIcon) {
    // Open the tray icon's own context menu on button release. Acting on the
    // down event leaves the physical release to land on the new menu.
    BarWindow& w = windows_[(size_t)windowIndex];
    w.pressedKind = BarHitKind::TrayIcon;
    w.pressedIndex = hit->index;
    Redraw(windowIndex);
    return;
  }
  OnLeftDown(windowIndex, x, y);
}

void Bar::OnRightUp(int windowIndex, int x, int y) {
  if (windowIndex < 0 || windowIndex >= (int)windows_.size()) return;
  BarWindow& w = windows_[(size_t)windowIndex];
  BarHit* hit = HitTest(windowIndex, x, y);
  if (hit && hit->kind == BarHitKind::TrayIcon) {
    const int index = hit->index;
    if (overlay_->IsOpen()) overlay_->Close(false);
    const auto& items = tray_.Items();
    if (index >= 0 && index < (int)items.size())
      InvokeTrayItem(items[index], true);
  }
  if (w.pressedKind != BarHitKind::None) {
    w.pressedKind = BarHitKind::None;
    w.pressedIndex = -1;
    Redraw(windowIndex);
  }
}

void Bar::OnMouseWheel(int windowIndex, short delta) {
  (void)windowIndex;
  AudioState audio = QueryAudio();
  if (!audio.available) return;
  const float step = (delta > 0 ? 0.06f : -0.06f);
  const float next = std::clamp(audio.volume + step, 0.0f, 1.0f);
  if (audio.muted && delta > 0) SetAudioMuted(false);
  SetAudioVolume(next);
}

LRESULT Bar::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)create->lpCreateParams);
  }
  auto* self = reinterpret_cast<Bar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (self) {
    return self->HandleMessage(hwnd, message, wParam, lParam);
  }
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Bar::HandleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  if (taskbarCreatedMessage_ != 0 && message == taskbarCreatedMessage_) {
    UnregisterAllAppBars();
    PositionAllAppBars();
    RefreshTray();
    RedrawAll();
    return 0;
  }
  // Tooltip text callback.
  if (message == WM_NOTIFY) {
    auto* header = reinterpret_cast<NMHDR*>(lParam);
    if (header && header->hwndFrom == tooltip_ && header->code == TTN_GETDISPINFOW) {
      auto* info = reinterpret_cast<NMTTDISPINFOW*>(lParam);
      // With TTF_IDISHWND the tool id is the bar window handle, which may be a
      // secondary monitor window rather than the tooltip parent.
      const HWND toolHwnd = reinterpret_cast<HWND>((UINT_PTR)header->idFrom);
      const int index = FindWindowIndex(toolHwnd ? toolHwnd : hwnd);
      if (index >= 0) {
        POINT cursor{};
        GetCursorPos(&cursor);
        ScreenToClient(windows_[(size_t)index].hwnd, &cursor);
        const std::wstring text = TooltipForHit(index, cursor.x, cursor.y);
        tooltipText_ = text;
        info->lpszText = tooltipText_.empty() ? nullptr : tooltipText_.data();
      }
      return 0;
    }
  }
  const int windowIndex = FindWindowIndex(hwnd);
  switch (message) {
    case WM_MOUSEACTIVATE:
      // The bar stays non-activating in normal use; FocusMenuBar temporarily
      // clears WS_EX_NOACTIVATE for the keyboard session.
      return keyboardWindow_ == windowIndex ? MA_ACTIVATE : MA_NOACTIVATE;
    case WM_KEYDOWN:
      if (windowIndex >= 0) OnKeyDown(windowIndex, wParam);
      return 0;
    case WM_CHAR:
      // Swallow the character TranslateMessage derives from Enter/Space while
      // the bar owns the keyboard.
      if (windowIndex >= 0 && windowIndex == keyboardWindow_) return 0;
      break;
    case WM_KILLFOCUS:
      if (windowIndex >= 0 && windowIndex == keyboardWindow_) {
        const HWND next = reinterpret_cast<HWND>(wParam);
        if (!next || !IsOurWindow(next)) LeaveMenuBarFocus(false);
      }
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT paint;
      BeginPaint(hwnd, &paint);
      EndPaint(hwnd, &paint);
      return 0;
    }
    case WM_MOUSEMOVE:
      if (windowIndex >= 0)
        OnMouseMove(windowIndex, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      return 0;
    case WM_MOUSELEAVE:
      if (windowIndex >= 0) OnMouseLeave(windowIndex);
      return 0;
    case WM_LBUTTONDOWN:
      if (windowIndex >= 0)
        OnLeftDown(windowIndex, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      return 0;
    case WM_LBUTTONUP:
      if (windowIndex >= 0)
        OnLeftUp(windowIndex, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      return 0;
    case WM_LBUTTONDBLCLK:
      if (windowIndex >= 0)
        OnLeftDown(windowIndex, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      return 0;
    case WM_RBUTTONDOWN:
      if (windowIndex >= 0)
        OnRightDown(windowIndex, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      return 0;
    case WM_RBUTTONUP:
      if (windowIndex >= 0)
        OnRightUp(windowIndex, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      return 0;
    case WM_MBUTTONDOWN:
      if (QueryAudio().available) {
        AudioState audio = QueryAudio();
        SetAudioMuted(!audio.muted);
      }
      return 0;
    case WM_MOUSEWHEEL:
      if (windowIndex >= 0) OnMouseWheel(windowIndex, GET_WHEEL_DELTA_WPARAM(wParam));
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lParam) == HTCLIENT && windowIndex >= 0) {
        POINT point;
        GetCursorPos(&point);
        ScreenToClient(hwnd, &point);
        BarHit* hit = HitTest(windowIndex, point.x, point.y);
        SetCursor(LoadCursorW(nullptr, hit ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_TIMER:
      if (hwnd == this->hwnd()) {
        if (wParam == 1) {
          UpdateClock();
          RefreshTarget();
        } else if (wParam == 2) {
          RefreshTray();
        } else if (wParam == 3) {
          KillTimer(hwnd, 3);
          RefreshTray();
        } else if (wParam == 5) {
          KillTimer(hwnd, 5);
          micIndicatorVisible_ = false;
          micIndicatorWindow_ = -1;
          RedrawAll();
        } else if (wParam == 6) {
          EnsureBarsHealthy();
        }
      }
      return 0;
    case WM_WB_FOREGROUND: {
      const HWND foreground = GetForegroundWindow();
      if (overlay_ && overlay_->IsOpen() &&
          (!foreground || !IsOurWindow(foreground)))
        overlay_->Close(false);
      RefreshTarget();
      RedrawAll();
      return 0;
    }
    case WM_WB_APPBAR:
      if (windowIndex >= 0 &&
          (lParam == ABN_POSCHANGED || lParam == ABN_STATECHANGE))
        PositionAppBar(windowIndex);
      return 0;
    case WM_WB_APPS_READY:
      if (overlay_ && overlay_->IsOpen()) overlay_->OnAppsReady();
      return 0;
    case WM_HOTKEY:
      if (wParam == 1) {
        RequestSpotlight();
      } else if (wParam == 3) {
        FocusMenuBar();
      } else if (wParam == 5) {
        FocusStatusArea();
      } else if (wParam == 4) {
        ToggleMicrophoneMute();
      } else if (wParam == 2) {
        HWND target = target_.window;
        if (target && IsWindow(target) && !IsOurWindow(target)) {
          ActivateWindow(target);
          CenterWindowOnMonitor(target);
        }
      }
      return 0;
    case WM_SETTINGCHANGE:
      if (lParam) {
        const wchar_t* area = reinterpret_cast<const wchar_t*>(lParam);
        if (area && (wcscmp(area, L"ImmersiveColorSet") == 0 ||
                     wcscmp(area, L"WindowMetrics") == 0 ||
                     wcscmp(area, L"WindowTheme") == 0)) {
          ReloadTheme();
        }
      }
      return 0;
    case WM_THEMECHANGED:
      ReloadTheme();
      return 0;
    case WM_DPICHANGED: {
      if (windowIndex >= 0) {
        BarWindow& w = windows_[(size_t)windowIndex];
        w.dpi = HIWORD(wParam);
        w.ui.SetDpi(w.dpi);
        if (overlay_ && overlay_->IsOpen()) overlay_->Close(false);
        if (lParam) {
          const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
          SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                       suggested->right - suggested->left,
                       suggested->bottom - suggested->top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
        }
        PositionAppBar(windowIndex);
        RefreshTarget();
        Redraw(windowIndex);
      }
      return 0;
    }
    case WM_DISPLAYCHANGE:
      RebuildBars();
      return 0;
    case WM_WB_TRAY_COMMAND:
      ExecuteTrayCommand((ShellTrayCommand)wParam);
      return 0;
    case WM_WB_SHOW:
      // A second launch, Explorer restarting, or a rescue: put the bar back.
      ShowBar();
      return 0;
    case WM_CLOSE:
      Destroy();
      PostQuitMessage(0);
      return 0;
    case WM_DESTROY: {
      // Bulk display updates remove windows without tearing down the app.
      // One of our bar windows is going away; drop it from the list.
      const int gone = FindWindowIndex(hwnd);
      if (gone >= 0) {
        windows_.erase(windows_.begin() + gone);
        activeWindow_ =
            std::clamp(activeWindow_, 0, std::max(0, (int)windows_.size() - 1));
      }
      if (windows_.empty() && !bulkUpdate_) {
        if (hotkeyRegistered_) {
          hotkeyRegistered_ = false;
        }
        if (centerHotkeyRegistered_) {
          centerHotkeyRegistered_ = false;
        }
        if (foregroundHook_) {
          UnhookWinEvent(foregroundHook_);
          foregroundHook_ = nullptr;
        }
        if (overlay_) {
          overlay_->Destroy();
          overlay_.reset();
        }
        apps_.Stop();
        if (gBar == this) gBar = nullptr;
        PostQuitMessage(0);
      }
      return 0;
    }
    default:
      break;
  }
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

}  // namespace wb
