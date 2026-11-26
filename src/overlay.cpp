#include "bar.h"

#include <windowsx.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <iterator>
#include <set>

namespace wb {
namespace {

// Segoe Fluent Icons / Segoe MDL2 Assets codepoints.
constexpr wchar_t kGlyphWifi = 0xE701;
constexpr wchar_t kGlyphBluetooth = 0xE702;
constexpr wchar_t kGlyphBrightness = 0xE706;
constexpr wchar_t kGlyphMoon = 0xE708;
constexpr wchar_t kGlyphSettings = 0xE713;
constexpr wchar_t kGlyphSearch = 0xE721;
constexpr wchar_t kGlyphLock = 0xE72E;
constexpr wchar_t kGlyphRefresh = 0xE72C;
constexpr wchar_t kGlyphPower = 0xE7E8;
constexpr wchar_t kGlyphVolume = 0xE767;
constexpr wchar_t kGlyphMute = 0xE74F;
constexpr wchar_t kGlyphTaskView = 0xE7C4;
constexpr wchar_t kGlyphContact = 0xE77B;
constexpr wchar_t kGlyphWorld = 0xE774;

constexpr int kSettingsRowCount = 7;
constexpr int kRestartRow = 4;
constexpr int kMicRow = 5;
constexpr int kHotkeyRow = 6;
constexpr int kMicPickerRowHeight = 30;
// Rows shown at once before the input list starts scrolling.
constexpr int kMicPickerMaxRows = 8;
constexpr int kSettingsBaseHeight =
    16 + 26 + 10 + kSettingsRowCount * 52 + (kSettingsRowCount - 1) * 8 + 44 + 14;

// "Microphone (USB2.0 Device)" reads better as "USB2.0 Device" in a chip.
std::wstring ShortMicrophoneName(std::wstring name) {
  const std::wstring prefix = L"Microphone (";
  if (name.size() > prefix.size() &&
      name.compare(0, prefix.size(), prefix) == 0 && name.back() == L')')
    name = name.substr(prefix.size(), name.size() - prefix.size() - 1);
  if (name.size() > 22) name = name.substr(0, 21) + L"\u2026";
  return name;
}

struct CommandSpec {
  Cmd command;
  const wchar_t* title;
  const wchar_t* keywords;
  wchar_t glyph;
};

const CommandSpec kCommands[] = {
    {Cmd::Settings, L"System Settings", L"settings control panel preferences configuration",
     kGlyphSettings},
    {Cmd::TaskManager, L"Task Manager", L"task manager processes performance activity",
     kGlyphTaskView},
    {Cmd::LockScreen, L"Lock Screen", L"lock screen secure sign in", kGlyphLock},
    {Cmd::Sleep, L"Sleep", L"sleep suspend power", kGlyphMoon},
    {Cmd::Restart, L"Restart", L"restart reboot", kGlyphRefresh},
    {Cmd::ShutDown, L"Shut Down", L"shutdown power off", kGlyphPower},
    {Cmd::LogOut, L"Sign Out", L"log out sign out account", kGlyphContact},
    {Cmd::ZanBarSettings, L"ZanBar Settings", L"zanbar settings preferences appearance displays monitors fullscreen",
     kGlyphSettings},
};

std::wstring UrlEncode(const std::wstring& text) {
  if (text.empty()) return L"";
  const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(),
                                        nullptr, 0, nullptr, nullptr);
  if (bytes <= 0) return L"";
  std::string utf8((size_t)bytes, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), utf8.data(), bytes,
                      nullptr, nullptr);
  static const wchar_t kHex[] = L"0123456789ABCDEF";
  std::wstring result;
  result.reserve(utf8.size() * 3);
  for (unsigned char c : utf8) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      result.push_back((wchar_t)c);
    } else if (c == ' ') {
      result.push_back(L'+');
    } else {
      result.push_back(L'%');
      result.push_back(kHex[c >> 4]);
      result.push_back(kHex[c & 0xF]);
    }
  }
  return result;
}

void DrawChevronLeft(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color) {
  Gdiplus::Pen pen(color, std::max(1.2f, box.Width / 9.0f));
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  const float cx = box.X + box.Width * 0.55f;
  const float cy = box.Y + box.Height * 0.5f;
  const float w = box.Width * 0.2f;
  const float h = box.Height * 0.2f;
  g.DrawLine(&pen, cx + w * 0.6f, cy - h, cx - w * 0.5f, cy);
  g.DrawLine(&pen, cx - w * 0.5f, cy, cx + w * 0.6f, cy + h);
}

void DrawChevronRight(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color) {
  Gdiplus::Pen pen(color, std::max(1.2f, box.Width / 9.0f));
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  const float cx = box.X + box.Width * 0.45f;
  const float cy = box.Y + box.Height * 0.5f;
  const float w = box.Width * 0.2f;
  const float h = box.Height * 0.2f;
  g.DrawLine(&pen, cx - w * 0.6f, cy - h, cx + w * 0.5f, cy);
  g.DrawLine(&pen, cx + w * 0.5f, cy, cx - w * 0.6f, cy + h);
}

std::wstring FirstTwo(const std::wstring& value) {
  return value.substr(0, std::min<size_t>(2, value.size()));
}

std::wstring MemoryText(uint64_t bytes) {
  if (!bytes) return L"Unknown";
  const double gb = bytes / (1024.0 * 1024.0 * 1024.0);
  wchar_t buffer[64];
  swprintf(buffer, 64, L"%.0f GB", gb);
  return buffer;
}

std::wstring PercentText(float fraction) {
  return std::to_wstring((int)std::lround(std::clamp(fraction, 0.0f, 1.0f) * 100.0f)) + L"%";
}

bool IsPointIn(const Gdiplus::RectF& rect, int x, int y) {
  return x >= rect.X && x < rect.GetRight() && y >= rect.Y && y < rect.GetBottom();
}

}  // namespace

bool Overlay::Create(Bar* bar) {
  bar_ = bar;
  ui_.SetDpi(bar->Interface().dpi);
  ui_.theme = bar->Interface().theme;
  margin_ = ui_.Px(kOverlayMargin);

  WNDCLASSEXW windowClass{sizeof(windowClass)};
  windowClass.lpfnWndProc = &Overlay::WindowProc;
  windowClass.hInstance = GetModuleHandleW(nullptr);
  windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  windowClass.lpszClassName = kOverlayClass;
  if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return false;
  hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kOverlayClass,
                          L"ZanBar", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                          GetModuleHandleW(nullptr), this);
  return hwnd_ != nullptr;
}

void Overlay::Destroy() {
  if (hwnd_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void Overlay::SetTheme(const Theme& theme) {
  ui_.theme = theme;
  if (open_) Repaint();
}

void Overlay::SetDpi(int dpi) {
  ui_.SetDpi(dpi);
  margin_ = ui_.Px(kOverlayMargin);
}

void Overlay::ShowMenu(int menuIndex, const std::wstring& title, std::vector<MenuItem> items,
                       RECT anchor) {
  if (!hwnd_) return;
  // Follow the DPI of the display that owns the clicked bar.
  SetDpi(DpiForPoint(POINT{anchor.left, anchor.top}));
  panel_ = Panel::Menu;
  menuIndex_ = menuIndex;
  menuTitle_ = title;
  menuItems_ = std::move(items);
  menuAnchor_ = anchor;
  hoverKind_ = HitKind::None;
  hoverIndex_ = -1;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;
  caretOn_ = true;
  KillTimer(hwnd_, 1);
  SetWindowTextW(hwnd_, (L"ZanBar - " + title).c_str());

  Gdiplus::Bitmap measure(1, 1, PixelFormat32bppARGB);
  Gdiplus::Graphics graphics(&measure);
  graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
  const bool hasChecks = std::any_of(menuItems_.begin(), menuItems_.end(),
                                     [](const MenuItem& item) { return item.checked; });
  float widestLabel = 0.0f;
  float widestShortcut = 0.0f;
  for (const MenuItem& item : menuItems_) {
    if (item.separator) continue;
    widestLabel = std::max(widestLabel, TextWidth(graphics, *ui_.font, item.label));
    if (!item.shortcut.empty())
      widestShortcut =
          std::max(widestShortcut, TextWidth(graphics, *ui_.fontSmall, item.shortcut));
  }
  const int leftPad = ui_.Px(14);
  const int gutter = hasChecks ? ui_.Px(18) : 0;
  const int rightPad = ui_.Px(14);
  const int shortcutGap = widestShortcut > 0 ? ui_.Px(28) : 0;
  int width = leftPad + gutter + (int)std::ceil(widestLabel) + rightPad +
              (widestShortcut > 0 ? shortcutGap + (int)std::ceil(widestShortcut) : 0) +
              ui_.Px(8);
  width = std::clamp(width, ui_.Px(210), ui_.Px(560));
  int height = ui_.Px(5) * 2;
  for (const MenuItem& item : menuItems_)
    height += item.separator ? ui_.Px(9) : ui_.Px(28);

  const int panelX = (int)anchor.left - ui_.Px(4);
  const int panelY = (int)anchor.bottom + ui_.Px(3);
  Present(width, height, panelX, panelY);
}

void Overlay::ShowCalendar(RECT anchor) {
  SetDpi(DpiForPoint(POINT{anchor.left, anchor.top}));
  const DateParts today = LocalToday();
  calendarYear_ = selectedYear_ = today.year;
  calendarMonth_ = selectedMonth_ = today.month;
  selectedDay_ = today.day;
  panel_ = Panel::Calendar;
  hoverKind_ = HitKind::None;
  hoverIndex_ = -1;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;
  caretOn_ = true;
  KillTimer(hwnd_, 1);
  SetWindowTextW(hwnd_, L"ZanBar - Calendar");
  Present(300, 322, (int)anchor.right - ui_.Px(300), (int)anchor.bottom + ui_.Px(3));
}

void Overlay::ShowControlCenter(RECT anchor) {
  SetDpi(DpiForPoint(POINT{anchor.left, anchor.top}));
  audio_ = QueryAudio();
  wifi_ = QueryWiFi();
  bluetooth_ = QueryBluetooth();
  brightness_ = QueryBrightness();
  // Read the live system value so the tile never shows a stale theme.
  darkMode_ = SystemUsesDarkMode();
  panel_ = Panel::ControlCenter;
  hoverKind_ = HitKind::TileWifi;
  hoverIndex_ = -1;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;
  caretOn_ = true;
  KillTimer(hwnd_, 1);
  SetWindowTextW(hwnd_, L"ZanBar - Control Center");
  const int cards = 1 + (brightness_.available ? 1 : 0);
  const int height = 16 + 74 + 12 + cards * 58 + (cards - 1) * 10 + 16;
  Present(348, height, (int)anchor.right - ui_.Px(348), (int)anchor.bottom + ui_.Px(3));
}

void Overlay::ShowSpotlight() {
  POINT cursor{0, 0};
  GetCursorPos(&cursor);
  ShowSpotlightOnMonitor(MonitorForPoint(cursor));
}

void Overlay::ShowSpotlightOnMonitor(HMONITOR monitor) {
  query_.clear();
  spotlightSelected_ = 0;
  spotlightScroll_ = 0;
  BuildSpotlightResults();
  panel_ = Panel::Spotlight;
  hoverKind_ = HitKind::None;
  hoverIndex_ = -1;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;
  caretOn_ = true;
  draggingSlider_ = 0;
  SetWindowTextW(hwnd_, L"ZanBar - Spotlight");
  const int rows = std::max<size_t>(1, searchRows_.size());
  const int height = 96 + rows * 40 + 40;
  if (!monitor) {
    POINT cursor{0, 0};
    GetCursorPos(&cursor);
    monitor = MonitorForPoint(cursor);
  }
  SetDpi(DpiForMonitor(monitor));
  RECT monitorRect = MonitorRectForMonitor(monitor);
  HMONITOR activeMonitor = monitor;
  HWND activeBar = bar_ ? bar_->ActiveHwnd() : nullptr;
  RECT barRect{};
  bool haveBarOnMonitor = false;
  if (activeBar && IsWindow(activeBar)) {
    GetWindowRect(activeBar, &barRect);
    POINT center{(barRect.left + barRect.right) / 2, (barRect.top + barRect.bottom) / 2};
    if (MonitorForPoint(center) == activeMonitor) haveBarOnMonitor = true;
  }
  const int width = ui_.Px(580);
  int panelX = monitorRect.left + ((monitorRect.right - monitorRect.left) - width) / 2;
  int panelY = (haveBarOnMonitor && barRect.bottom ? barRect.bottom
                                                   : monitorRect.top + ui_.Px(30)) +
               ui_.Px(64);
  panelScreenX_ = panelX;
  panelScreenY_ = panelY;
  Present(580, height, panelX, panelY);
  SetTimer(hwnd_, 1, 530, nullptr);
}

void Overlay::ShowTray(RECT anchor) {
  SetDpi(DpiForPoint(POINT{anchor.left, anchor.top}));
  trayItems_ = bar_->Tray().Items();
  if (trayItems_.size() > 25) trayItems_.resize(25);
  panel_ = Panel::Tray;
  hoverKind_ = HitKind::None;
  hoverIndex_ = -1;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;
  traySelected_ = 0;
  caretOn_ = true;
  KillTimer(hwnd_, 1);
  SetWindowTextW(hwnd_, L"ZanBar - Tray");
  const int rows = std::max<size_t>(1, (trayItems_.size() + 4) / 5);
  const int height = 42 + rows * 84 + 14;
  Present(360, height, (int)anchor.right - ui_.Px(360), (int)anchor.bottom + ui_.Px(3));
}

void Overlay::ShowAbout() {
  POINT cursor{0, 0};
  GetCursorPos(&cursor);
  ShowAboutOnMonitor(MonitorForPoint(cursor));
}

void Overlay::ShowAboutOnMonitor(HMONITOR monitor) {
  aboutSystem_ = QuerySystemInfo();
  panel_ = Panel::About;
  hoverKind_ = HitKind::None;
  hoverIndex_ = -1;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;
  caretOn_ = true;
  KillTimer(hwnd_, 1);
  SetWindowTextW(hwnd_, L"ZanBar - About");
  if (!monitor) {
    POINT cursor{0, 0};
    GetCursorPos(&cursor);
    monitor = MonitorForPoint(cursor);
  }
  SetDpi(DpiForMonitor(monitor));
  RECT work = WorkAreaForMonitor(monitor);
  const int width = ui_.Px(430);
  const int height = ui_.Px(306);
  const int x = work.left + (work.right - work.left - width) / 2;
  const int y = work.top + (work.bottom - work.top - height) / 2;
  Present(430, 306, x, y);
}

void Overlay::ShowSettings(RECT anchor) {
  SetDpi(DpiForPoint(POINT{anchor.left, anchor.top}));
  audio_ = QueryAudio();
  darkMode_ = SystemUsesDarkMode();
  startAtLogin_ = StartAtLoginEnabled();
  micDevices_ = ListMicrophones();
  micPickerOpen_ = false;
  micPickerSelected_ = 0;
  micPickerScroll_ = 0;
  capturingHotkey_ = false;
  captureError_.clear();
  restartRetryFailed_ = false;
  panel_ = Panel::Settings;
  hoverKind_ = HitKind::SettingRow;
  hoverIndex_ = 0;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;
  settingsSelected_ = 0;
  caretOn_ = true;
  KillTimer(hwnd_, 1);
  SetWindowTextW(hwnd_, L"ZanBar - Settings");
  Present(348, SettingsHeight(), (int)anchor.left - ui_.Px(4),
          (int)anchor.bottom + ui_.Px(3));
}

int Overlay::SettingsHeight() const {
  // Title + rows + footer hints, plus the expanded input list when it is open.
  int height = kSettingsBaseHeight;
  if (micPickerOpen_)
    height += 6 + 18 + MicPickerVisibleRows() * kMicPickerRowHeight + 8;
  return height;
}

int Overlay::MicPickerVisibleRows() const {
  const int count = (int)micDevices_.size() + 1;
  if (count <= kMicPickerMaxRows) return count;
  int rows = kMicPickerMaxRows;
  // Shrink the scroll viewport on short or high-DPI displays so the panel that
  // grows below the bar still fits on screen.
  if (open_) {
    const RECT work = WorkAreaForPoint(
        POINT{panelScreenX_ + ui_.Px(20), panelScreenY_ + ui_.Px(20)});
    const int top = std::max<int>(work.top, panelScreenY_);
    const int available = work.bottom - ui_.Px(6) - top;
    constexpr int kPickerChrome = 6 + 18 + 8;
    while (rows > 2 &&
           ui_.Px(kSettingsBaseHeight + kPickerChrome + rows * kMicPickerRowHeight) >
               available)
      --rows;
  }
  return std::min(rows, count);
}

// Keep the keyboard selection inside the visible slice of the input list.
void Overlay::EnsureMicPickerSelectionVisible() {
  const int count = (int)micDevices_.size() + 1;
  const int rows = std::max(1, MicPickerVisibleRows());
  if (micPickerSelected_ < micPickerScroll_)
    micPickerScroll_ = micPickerSelected_;
  else if (micPickerSelected_ >= micPickerScroll_ + rows)
    micPickerScroll_ = micPickerSelected_ - rows + 1;
  micPickerScroll_ = std::clamp(micPickerScroll_, 0, std::max(0, count - rows));
}

void Overlay::Present(int logicalWidth, int logicalHeight, int panelX, int panelY) {
  if (!hwnd_) return;
  panelWidth_ = ui_.Px((float)logicalWidth);
  panelHeight_ = ui_.Px((float)logicalHeight);
  margin_ = ui_.Px(kOverlayMargin);
  // Clamp to the work area of the monitor the panel is opening on, so popovers
  // stay on the same display as the bar window that was clicked.
  POINT probe{panelX + panelWidth_ / 2, panelY + 24};
  RECT work = WorkAreaForPoint(probe);
  RECT barRect{};
  HWND activeBar = bar_ ? bar_->ActiveHwnd() : nullptr;
  if (activeBar && IsWindow(activeBar)) GetWindowRect(activeBar, &barRect);
  POINT barCenter{(barRect.left + barRect.right) / 2, (barRect.top + barRect.bottom) / 2};
  if (barRect.bottom != 0 && MonitorForPoint(barCenter) != MonitorForPoint(probe)) {
    // Panel is on a different monitor than the active bar (e.g. Spotlight
    // centered on the cursor); use the panel monitor's top edge instead.
    barRect = RECT{};
  }
  const int minY = std::max<int>(work.top, barRect.bottom) + ui_.Px(4);
  const int minX = work.left + ui_.Px(6);
  const int maxX = work.right - ui_.Px(6) - panelWidth_;
  if (panelX > maxX) panelX = maxX;
  if (panelX < minX) panelX = minX;
  if (panelY + panelHeight_ > work.bottom - ui_.Px(6))
    panelY = work.bottom - ui_.Px(6) - panelHeight_;
  if (panelY < minY) panelY = minY;
  panelScreenX_ = panelX;
  panelScreenY_ = panelY;
  windowX_ = panelX - margin_;
  windowY_ = panelY - margin_;
  const int windowWidth = panelWidth_ + margin_ * 2;
  const int windowHeight = panelHeight_ + margin_ * 2;

  const bool wasOpen = open_;
  if (!open_) {
    HWND foreground = GetForegroundWindow();
    restoreWindow_ = (foreground && !IsOurWindow(foreground)) ? foreground : nullptr;
    open_ = true;
  }
  surface_.Resize(windowWidth, windowHeight);
  if (!wasOpen) ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  SetWindowPos(hwnd_, HWND_TOPMOST, windowX_, windowY_, windowWidth, windowHeight,
               SWP_NOACTIVATE | SWP_SHOWWINDOW);
  Paint();
  if (GetForegroundWindow() != hwnd_) {
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
  }
  if (bar_ && bar_->hwnd())
    SetWindowPos(bar_->hwnd(), HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void Overlay::UpdateSpotlightLayout() {
  if (!open_ || panel_ != Panel::Spotlight) return;
  const int rows = std::max<size_t>(1, searchRows_.size());
  const int height = 96 + rows * 40 + 40;
  Present(580, height, panelScreenX_, panelScreenY_);
}

void Overlay::Repaint() {
  if (!open_) return;
  Paint();
}

void Overlay::Paint() {
  if (!hwnd_ || !open_) return;
  Gdiplus::Graphics& g = surface_.Begin();
  g.Clear(Gdiplus::Color(0, 0, 0, 0));
  const Gdiplus::RectF panelRect((float)margin_, (float)margin_, (float)panelWidth_,
                                 (float)panelHeight_);
  DrawPanelShadow(g, panelRect, ui_.Sp(kPanelRadius), (float)margin_);
  const Gdiplus::GraphicsState state = g.Save();
  g.TranslateTransform((float)margin_, (float)margin_);
  const Gdiplus::RectF local(0.0f, 0.0f, (float)panelWidth_, (float)panelHeight_);
  DrawRoundRect(g, local, ui_.Sp(kPanelRadius), ui_.theme.panel);
  DrawRoundRectOutline(g, local, ui_.Sp(kPanelRadius), ui_.theme.panelBorder, 1.0f);
  g.SetClip(local);
  hits_.clear();
  switch (panel_) {
    case Panel::Menu: PaintMenu(g, local); break;
    case Panel::Calendar: PaintCalendar(g, local); break;
    case Panel::ControlCenter: PaintControlCenter(g, local); break;
    case Panel::Spotlight: PaintSpotlight(g, local); break;
    case Panel::Tray: PaintTray(g, local); break;
    case Panel::About: PaintAbout(g, local); break;
    case Panel::Settings: PaintSettings(g, local); break;
    default: break;
  }
  g.ResetClip();
  g.Restore(state);
  surface_.Present(hwnd_, windowX_, windowY_);
}

void Overlay::PaintMenu(Gdiplus::Graphics& g, const Gdiplus::RectF& panel) {
  const bool hasChecks = std::any_of(menuItems_.begin(), menuItems_.end(),
                                     [](const MenuItem& item) { return item.checked; });
  float widestShortcut = 0.0f;
  for (const MenuItem& item : menuItems_) {
    if (!item.separator && !item.shortcut.empty())
      widestShortcut = std::max(widestShortcut,
                                TextWidth(g, *ui_.fontSmall, item.shortcut));
  }
  const int leftPad = ui_.Px(14);
  const int gutter = hasChecks ? ui_.Px(18) : 0;
  const int rightPad = ui_.Px(14);
  const int shortcutGap = widestShortcut > 0 ? ui_.Px(28) : 0;
  const int labelX = leftPad + gutter;
  const int shortcutWidth = (int)std::ceil(widestShortcut);
  int y = ui_.Px(5);

  for (int i = 0; i < (int)menuItems_.size(); ++i) {
    const MenuItem& item = menuItems_[i];
    if (item.separator) {
      Gdiplus::Pen line(ui_.theme.separator, 1.0f);
      g.DrawLine(&line, (float)ui_.Px(12), (float)y + ui_.Sp(4.5f),
                 panel.Width - ui_.Px(12), (float)y + ui_.Sp(4.5f));
      y += ui_.Px(9);
      continue;
    }
    const Gdiplus::RectF row(ui_.Sp(5.0f), (float)y, panel.Width - ui_.Sp(10.0f),
                             ui_.Sp(26.0f));
    const bool hovered = hoverIndex_ == i && item.enabled;
    if (hovered)
      DrawRoundRect(g, row, ui_.Sp(5.0f), ui_.theme.accent);
    const Gdiplus::Color textColor =
        !item.enabled ? ui_.theme.textFaint
                      : (hovered ? ui_.theme.accentText : ui_.theme.text);
    const Gdiplus::Color shortColor =
        !item.enabled ? ui_.theme.textFaint
                      : (hovered ? Gdiplus::Color(210, 255, 255, 255) : ui_.theme.textDim);
    if (item.checked) {
      DrawCheck(g,
                Gdiplus::RectF((float)leftPad, (float)y + ui_.Sp(7.0f), ui_.Sp(13.0f),
                               ui_.Sp(12.0f)),
                hovered ? ui_.theme.accentText : ui_.theme.accent);
    }
    const float labelRight =
        panel.Width - rightPad - (shortcutWidth > 0 ? shortcutGap + shortcutWidth : 0);
    DrawTextLine(g, item.label, *ui_.font, textColor,
                 Gdiplus::RectF((float)labelX, (float)y,
                                std::max(0.0f, labelRight - labelX), ui_.Sp(26.0f)),
                 Gdiplus::StringAlignmentNear, true);
    if (!item.shortcut.empty()) {
      DrawTextLine(g, item.shortcut, *ui_.fontSmall, shortColor,
                   Gdiplus::RectF(panel.Width - rightPad - shortcutWidth, (float)y,
                                  (float)shortcutWidth, ui_.Sp(26.0f)),
                   Gdiplus::StringAlignmentFar);
    }
    hits_.push_back(Hit{Gdiplus::RectF(0.0f, (float)y, panel.Width, ui_.Sp(28.0f)),
                        HitKind::MenuRow, i});
    y += ui_.Px(28);
  }
}

void Overlay::PaintCalendar(Gdiplus::Graphics& g, const Gdiplus::RectF& panel) {
  const Theme& theme = ui_.theme;
  const int padding = ui_.Px(16);
  const float cellWidth = (panel.Width - padding * 2) / 7.0f;
  const int headerY = ui_.Px(13);
  const int gridY = ui_.Px(70);
  const int cellHeight = ui_.Px(31);
  const DateParts today = LocalToday();

  Gdiplus::RectF prevBox((float)padding, (float)headerY, ui_.Sp(26.0f), ui_.Sp(26.0f));
  Gdiplus::RectF nextBox(panel.Width - padding - ui_.Sp(26.0f), (float)headerY,
                         ui_.Sp(26.0f), ui_.Sp(26.0f));
  if (hoverKind_ == HitKind::MonthPrevious)
    DrawRoundRect(g, prevBox, ui_.Sp(6.0f), theme.hover);
  if (hoverKind_ == HitKind::MonthNext)
    DrawRoundRect(g, nextBox, ui_.Sp(6.0f), theme.hover);
  DrawChevronLeft(g, prevBox, theme.textDim);
  DrawChevronRight(g, nextBox, theme.textDim);
  const std::wstring title =
      MonthName(calendarMonth_) + L" " + std::to_wstring(calendarYear_);
  DrawTextLine(g, title, *ui_.fontBold, theme.text,
               Gdiplus::RectF((float)padding + ui_.Sp(30.0f), (float)headerY,
                              panel.Width - padding * 2 - ui_.Sp(60.0f),
                              (float)ui_.Px(26)),
               Gdiplus::StringAlignmentCenter);
  hits_.push_back(Hit{prevBox, HitKind::MonthPrevious, -1});
  hits_.push_back(Hit{nextBox, HitKind::MonthNext, -1});

  for (int weekday = 0; weekday < 7; ++weekday) {
    const std::wstring name = FirstTwo(WeekdayShort(weekday));
    DrawTextLine(g, name, *ui_.fontTiny, theme.textFaint,
                 Gdiplus::RectF(padding + weekday * cellWidth, (float)ui_.Px(48),
                                cellWidth, (float)ui_.Px(16)),
                 Gdiplus::StringAlignmentCenter);
  }

  const int firstWeekday = DayOfWeek(calendarYear_, calendarMonth_, 1);
  const int dayCount = DaysInMonth(calendarYear_, calendarMonth_);
  for (int day = 1; day <= dayCount; ++day) {
    const int slot = firstWeekday + day - 1;
    const int column = slot % 7;
    const int row = slot / 7;
    const float cellX = padding + column * cellWidth;
    const float cellY = (float)gridY + row * cellHeight;
    const Gdiplus::RectF cellRect(cellX, cellY, cellWidth, (float)cellHeight);
    const bool isToday = today.year == calendarYear_ && today.month == calendarMonth_ &&
                         today.day == day;
    const bool isSelected = selectedYear_ == calendarYear_ &&
                            selectedMonth_ == calendarMonth_ && selectedDay_ == day;
    const float diameter = ui_.Sp(26.0f);
    const Gdiplus::RectF circle(cellX + (cellWidth - diameter) * 0.5f,
                                cellY + (cellHeight - diameter) * 0.5f, diameter,
                                diameter);
    if (isToday) {
      Gdiplus::SolidBrush brush(theme.accent);
      g.FillEllipse(&brush, circle);
    } else if (isSelected) {
      DrawRoundRectOutline(g, circle, diameter * 0.5f, theme.accent, 1.4f);
    } else if (hoverKind_ == HitKind::CalendarDay && hoverIndex_ == day) {
      Gdiplus::SolidBrush brush(theme.hover);
      g.FillEllipse(&brush, circle);
    }
    const bool weekend = column == 0 || column == 6;
    const Gdiplus::Color numberColor = isToday    ? theme.accentText
                                       : isSelected ? theme.accent
                                       : weekend    ? theme.textDim
                                                    : theme.text;
    DrawTextLine(g, std::to_wstring(day), *ui_.fontSmall, numberColor,
                 Gdiplus::RectF(cellX, cellY, cellWidth, (float)cellHeight),
                 Gdiplus::StringAlignmentCenter);
    hits_.push_back(Hit{cellRect, HitKind::CalendarDay, day});
  }

  const float footerY = (float)gridY + 6 * cellHeight + ui_.Sp(5.0f);
  Gdiplus::Pen line(theme.separator, 1.0f);
  g.DrawLine(&line, (float)padding, footerY, panel.Width - padding, footerY);
  const DateParts selected{selectedYear_, selectedMonth_, selectedDay_};
  DrawTextLine(g, FormatLongDate(selected), *ui_.fontSmall, theme.textDim,
               Gdiplus::RectF((float)padding, footerY + ui_.Sp(6.0f),
                              panel.Width - padding * 2 - ui_.Sp(44.0f),
                              (float)ui_.Px(24)));
  const bool different = selected.year != today.year || selected.month != today.month ||
                         selected.day != today.day ||
                         calendarMonth_ != today.month || calendarYear_ != today.year;
  if (different) {
    Gdiplus::RectF todayRect(panel.Width - padding - ui_.Sp(42.0f),
                             footerY + ui_.Sp(6.0f), ui_.Sp(42.0f), ui_.Sp(24.0f));
    DrawTextLine(g, L"Today", *ui_.fontSmall, theme.accent, todayRect,
                 Gdiplus::StringAlignmentFar);
    hits_.push_back(Hit{todayRect, HitKind::CalendarToday, -1});
  }
}

void Overlay::PaintControlCenter(Gdiplus::Graphics& g, const Gdiplus::RectF& panel) {
  const Theme& theme = ui_.theme;
  const int padding = ui_.Px(16);
  const int tileGap = ui_.Px(10);
  const int tileHeight = ui_.Px(74);
  const float tileWidth =
      (panel.Width - padding * 2 - tileGap * 3) / 4.0f;

  auto hovered = [&](HitKind kind) { return hoverKind_ == kind; };
  auto paintTile = [&](int index, wchar_t glyph, const std::wstring& title,
                       const std::wstring& status, HitKind kind) {
    const float x = padding + index * (tileWidth + tileGap);
    const Gdiplus::RectF rect(x, (float)padding, tileWidth, (float)tileHeight);
    const bool isPressed = pressedKind_ == kind;
    const Gdiplus::Color tileBg =
        isPressed ? theme.pressed
                  : (hovered(kind) ? theme.controlHover : theme.control);
    DrawRoundRect(g, rect, ui_.Sp(12.0f), tileBg);
    const Gdiplus::RectF iconBox(x + ui_.Sp(11.0f), (float)padding + ui_.Sp(10.0f),
                                 ui_.Sp(18.0f), ui_.Sp(18.0f));
    if (kind == HitKind::TileBluetooth) {
      // Dim when there is no radio so Off/Unavailable reads correctly.
      DrawBluetoothIcon(g, iconBox,
                        bluetooth_.available ? theme.text : theme.textFaint);
    } else if (kind == HitKind::TileAppearance) {
      DrawAppearanceIcon(g, iconBox, theme.text, tileBg, darkMode_);
    } else {
      DrawGlyph(g, glyph, *ui_.fontIcon, iconBox, theme.text);
    }
    DrawTextLine(g, title, *ui_.fontSmallBold, theme.text,
                 Gdiplus::RectF(x + ui_.Sp(10.0f), (float)padding + ui_.Sp(36.0f),
                                tileWidth - ui_.Sp(16.0f), ui_.Sp(16.0f)));
    DrawTextLine(g, status, *ui_.fontTiny, theme.textDim,
                 Gdiplus::RectF(x + ui_.Sp(10.0f), (float)padding + ui_.Sp(51.0f),
                                tileWidth - ui_.Sp(16.0f), ui_.Sp(15.0f)),
                 Gdiplus::StringAlignmentNear, true);
    hits_.push_back(Hit{rect, kind, -1});
  };

  const std::wstring wifiStatus =
      !wifi_.available ? L"Unavailable" : (wifi_.connected ? wifi_.stateText : L"Not connected");
  paintTile(0, kGlyphWifi, L"Wi-Fi", wifiStatus, HitKind::TileWifi);
  paintTile(1, kGlyphBluetooth, L"Bluetooth",
            bluetooth_.available ? bluetooth_.stateText : L"Unavailable",
            HitKind::TileBluetooth);
  paintTile(2, kGlyphMoon, L"Appearance", darkMode_ ? L"Dark" : L"Light",
            HitKind::TileAppearance);
  paintTile(3, audio_.muted ? kGlyphMute : kGlyphVolume, L"Sound",
            !audio_.available ? L"No output" : (audio_.muted ? L"Muted" : L"On"),
            HitKind::TileSound);

  int cardY = padding + tileHeight + ui_.Px(12);
  const float cardWidth = panel.Width - padding * 2;

  auto paintSlider = [&](bool brightnessCard) {
    const Gdiplus::RectF card((float)padding, (float)cardY, cardWidth, ui_.Sp(58.0f));
    DrawRoundRect(g, card, ui_.Sp(12.0f), theme.control);
    const HitKind sliderKind =
        brightnessCard ? HitKind::SliderBrightness : HitKind::SliderVolume;
    const bool available = brightnessCard ? brightness_.available : audio_.available;
    const float fraction =
        brightnessCard
            ? (brightness_.available && brightness_.maximum > brightness_.minimum
                   ? (float)(brightness_.current - brightness_.minimum) /
                         (float)(brightness_.maximum - brightness_.minimum)
                   : 0.0f)
            : (audio_.available ? audio_.volume : 0.0f);
    const wchar_t glyph =
        brightnessCard ? kGlyphBrightness : (audio_.muted ? kGlyphMute : kGlyphVolume);
    DrawGlyph(g, glyph, *ui_.fontIcon,
              Gdiplus::RectF((float)padding + ui_.Sp(13.0f),
                             (float)cardY + ui_.Sp(19.0f), ui_.Sp(20.0f),
                             ui_.Sp(20.0f)),
              available ? theme.text : theme.textFaint);
    DrawTextLine(g, brightnessCard ? L"Display" : L"Sound", *ui_.fontTiny, theme.textDim,
                 Gdiplus::RectF((float)padding + ui_.Sp(44.0f),
                                (float)cardY + ui_.Sp(9.0f), ui_.Sp(100.0f),
                                ui_.Sp(16.0f)));
    DrawTextLine(g, PercentText(fraction), *ui_.fontTiny, theme.textDim,
                 Gdiplus::RectF((float)padding + cardWidth - ui_.Sp(64.0f),
                                (float)cardY + ui_.Sp(9.0f), ui_.Sp(50.0f),
                                ui_.Sp(16.0f)),
                 Gdiplus::StringAlignmentFar);

    const float trackX = (float)padding + ui_.Sp(16.0f);
    const float trackY = (float)cardY + ui_.Sp(38.0f);
    const float trackWidth = cardWidth - ui_.Sp(32.0f);
    const Gdiplus::RectF track(trackX, trackY, trackWidth, ui_.Sp(4.0f));
    DrawRoundRect(g, track, ui_.Sp(2.0f), theme.controlHover);
    if (available) {
      const float filled = std::max(ui_.Sp(4.0f), trackWidth * std::clamp(fraction, 0.0f, 1.0f));
      DrawRoundRect(g, Gdiplus::RectF(trackX, trackY, filled, ui_.Sp(4.0f)),
                    ui_.Sp(2.0f), theme.accent);
      const float knobSize = ui_.Sp(13.0f);
      const float knobX = trackX + trackWidth * std::clamp(fraction, 0.0f, 1.0f) -
                          knobSize * 0.5f;
      Gdiplus::SolidBrush knob(Gdiplus::Color(255, 255, 255, 255));
      g.FillEllipse(&knob, knobX, trackY + ui_.Sp(2.0f) - knobSize * 0.5f, knobSize,
                    knobSize);
      Gdiplus::Pen knobBorder(theme.separator, 1.0f);
      g.DrawEllipse(&knobBorder, knobX, trackY + ui_.Sp(2.0f) - knobSize * 0.5f,
                    knobSize, knobSize);
      hits_.push_back(Hit{Gdiplus::RectF(trackX - ui_.Sp(6.0f), trackY - ui_.Sp(12.0f),
                                         trackWidth + ui_.Sp(12.0f), ui_.Sp(26.0f)),
                          sliderKind, -1});
    }
    if (!brightnessCard) {
      hits_.push_back(Hit{Gdiplus::RectF((float)padding + ui_.Sp(6.0f),
                                         (float)cardY + ui_.Sp(12.0f), ui_.Sp(34.0f),
                                         ui_.Sp(34.0f)),
                          HitKind::Mute, -1});
    }
    if (brightnessCard)
      brightnessTrack_ = track;
    else
      volumeTrack_ = track;
    cardY += 58 + 10;
  };

  if (brightness_.available) paintSlider(true);
  paintSlider(false);
}

void Overlay::PaintSpotlight(Gdiplus::Graphics& g, const Gdiplus::RectF& panel) {
  const Theme& theme = ui_.theme;
  const int padding = ui_.Px(14);
  const int fieldHeight = ui_.Px(46);
  const Gdiplus::RectF field((float)padding, (float)padding,
                             panel.Width - padding * 2, (float)fieldHeight);
  DrawRoundRect(g, field, ui_.Sp(10.0f), theme.control);
  DrawSearchIcon(g,
                 Gdiplus::RectF((float)padding + ui_.Sp(14.0f),
                                (float)padding + ui_.Sp(14.0f), ui_.Sp(18.0f),
                                ui_.Sp(18.0f)),
                 theme.textDim);

  const float textX = (float)padding + ui_.Sp(43.0f);
  const float textWidthMax = field.Width - ui_.Sp(58.0f);
  std::wstring shown = query_;
  if (!shown.empty()) {
    while (!shown.empty() && TextWidth(g, *ui_.fontSearch, shown) > textWidthMax)
      shown.erase(0, 1);
    if (shown.size() != query_.size()) shown = L"\u2026" + shown;
    DrawTextLine(g, shown, *ui_.fontSearch, theme.text,
                 Gdiplus::RectF(textX, (float)padding, textWidthMax,
                                (float)fieldHeight));
    if (caretOn_) {
      const float caretX =
          std::min(textX + TextWidth(g, *ui_.fontSearch, shown) + ui_.Sp(2.0f),
                   field.GetRight() - ui_.Sp(10.0f));
      Gdiplus::Pen caret(theme.accent, std::max(1.0f, ui_.Sp(1.4f)));
      g.DrawLine(&caret, caretX, (float)padding + ui_.Sp(12.0f), caretX,
                 (float)padding + ui_.Sp(34.0f));
    }
  } else {
    DrawTextLine(g, L"Spotlight Search", *ui_.fontSearch, theme.textFaint,
                 Gdiplus::RectF(textX, (float)padding, textWidthMax,
                                (float)fieldHeight));
    if (caretOn_) {
      Gdiplus::Pen caret(theme.accent, std::max(1.0f, ui_.Sp(1.4f)));
      g.DrawLine(&caret, textX, (float)padding + ui_.Sp(12.0f), textX,
                 (float)padding + ui_.Sp(34.0f));
    }
  }

  const int dividerY = padding + fieldHeight + ui_.Px(8);
  Gdiplus::Pen divider(theme.separator, 1.0f);
  g.DrawLine(&divider, (float)padding, (float)dividerY, panel.Width - padding,
             (float)dividerY);

  DrawTextLine(g, query_.empty() ? L"Suggestions" : L"Results", *ui_.fontSmallBold,
               theme.textDim,
               Gdiplus::RectF((float)padding + ui_.Sp(2.0f), (float)dividerY + ui_.Sp(6.0f),
                              ui_.Sp(180.0f), ui_.Sp(16.0f)));
  if (!bar_->Apps().Ready() && !query_.empty()) {
    DrawTextLine(g, L"Indexing applications...", *ui_.fontTiny, theme.textFaint,
                 Gdiplus::RectF(panel.Width / 2.0f, (float)dividerY + ui_.Sp(6.0f),
                                panel.Width / 2.0f - padding, ui_.Sp(16.0f)),
                 Gdiplus::StringAlignmentFar);
  }

  const int rowsTop = ui_.Px(96);
  const int rowHeight = ui_.Px(40);
  if (searchRows_.empty()) {
    DrawTextLine(g, L"No results", *ui_.font, theme.textFaint,
                 Gdiplus::RectF((float)padding, (float)rowsTop, panel.Width - padding * 2,
                                (float)rowHeight),
                 Gdiplus::StringAlignmentCenter);
  } else {
    for (int i = 0; i < (int)searchRows_.size(); ++i) {
      const SearchRow& row = searchRows_[i];
      const float rowY = (float)(rowsTop + i * rowHeight);
      const bool selected = spotlightSelected_ == i;
      const Gdiplus::RectF rowRect(ui_.Sp(8.0f), rowY, panel.Width - ui_.Sp(16.0f),
                                   (float)rowHeight - ui_.Sp(2.0f));
      if (selected) DrawRoundRect(g, rowRect, ui_.Sp(7.0f), theme.accent);
      DrawSpotlightIcon(g,
                        Gdiplus::RectF((float)padding + ui_.Sp(8.0f),
                                       rowY + ui_.Sp(8.0f), ui_.Sp(24.0f), ui_.Sp(24.0f)),
                        row);
      DrawTextLine(g, row.title, *ui_.font,
                   selected ? theme.accentText : theme.text,
                   Gdiplus::RectF((float)padding + ui_.Sp(42.0f), rowY,
                                  panel.Width - padding * 2 - ui_.Sp(160.0f),
                                  (float)rowHeight - ui_.Sp(2.0f)),
                   Gdiplus::StringAlignmentNear, true);
      DrawTextLine(g, row.subtitle, *ui_.fontSmall,
                   selected ? Gdiplus::Color(205, 255, 255, 255) : theme.textFaint,
                   Gdiplus::RectF(panel.Width - padding - ui_.Sp(112.0f), rowY,
                                  ui_.Sp(104.0f), (float)rowHeight - ui_.Sp(2.0f)),
                   Gdiplus::StringAlignmentFar);
      hits_.push_back(Hit{Gdiplus::RectF(ui_.Sp(8.0f), rowY, panel.Width - ui_.Sp(16.0f),
                                         (float)rowHeight),
                          HitKind::SpotlightRow, i});
    }
  }

  const int footerLineY = rowsTop + std::max<size_t>(1, searchRows_.size()) * rowHeight +
                          ui_.Px(4);
  g.DrawLine(&divider, (float)padding, (float)footerLineY, panel.Width - padding,
             (float)footerLineY);
  DrawTextLine(g, L"\u2191\u2193 Navigate     \u21B5 Open     esc Close", *ui_.fontTiny,
               theme.textFaint,
               Gdiplus::RectF((float)padding, (float)footerLineY + ui_.Sp(6.0f),
                              panel.Width - padding * 2, ui_.Sp(18.0f)),
               Gdiplus::StringAlignmentFar);
}

void Overlay::DrawSpotlightIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box,
                                const SearchRow& row) {
  if (row.kind == SearchRow::Kind::App && row.icon) {
    g.DrawImage(row.icon.get(), box);
    return;
  }
  if (row.kind == SearchRow::Kind::Command) {
    DrawRoundRect(g, box, ui_.Sp(7.0f), Gdiplus::Color(52, 10, 132, 255));
    DrawGlyph(g, row.glyph, *ui_.fontIcon, box, ui_.theme.accent);
    return;
  }
  DrawRoundRect(g, box, ui_.Sp(7.0f), ui_.theme.controlHover);
  DrawGlyph(g, row.glyph ? row.glyph : kGlyphWorld, *ui_.fontIcon, box, ui_.theme.text);
}

void Overlay::PaintTray(Gdiplus::Graphics& g, const Gdiplus::RectF& panel) {
  const Theme& theme = ui_.theme;
  const int padding = ui_.Px(14);
  DrawTextLine(g, L"Notification Area", *ui_.fontSmallBold, theme.textDim,
               Gdiplus::RectF((float)padding, (float)padding, panel.Width - padding * 2,
                              ui_.Sp(20.0f)));
  DrawTextLine(g, std::to_wstring(trayItems_.size()) + L" items", *ui_.fontTiny,
               theme.textFaint,
               Gdiplus::RectF((float)padding, (float)padding, panel.Width - padding * 2,
                              ui_.Sp(20.0f)),
               Gdiplus::StringAlignmentFar);
  if (trayItems_.empty()) {
    DrawTextLine(g, L"No notification area icons were found.", *ui_.fontSmall,
                 theme.textDim,
                 Gdiplus::RectF((float)padding, ui_.Sp(70.0f),
                                panel.Width - padding * 2, ui_.Sp(24.0f)),
                 Gdiplus::StringAlignmentCenter);
    return;
  }

  const int columns = 5;
  const int gridTop = ui_.Px(42);
  const float cellWidth = (panel.Width - padding * 2) / (float)columns;
  const int cellHeight = ui_.Px(84);
  for (int i = 0; i < (int)trayItems_.size(); ++i) {
    const int column = i % columns;
    const int row = i / columns;
    const float x = padding + column * cellWidth;
    const float y = (float)(gridTop + row * cellHeight);
    const Gdiplus::RectF cell(x + ui_.Sp(3.0f), y + ui_.Sp(2.0f),
                              cellWidth - ui_.Sp(6.0f), (float)cellHeight - ui_.Sp(4.0f));
    if (hoverKind_ == HitKind::TrayIcon && hoverIndex_ == i)
      DrawRoundRect(g, cell, ui_.Sp(9.0f), theme.hover);
    else if (traySelected_ == i)
      DrawRoundRect(g, cell, ui_.Sp(9.0f), theme.controlHover);
    if (pressedKind_ == HitKind::TrayIcon && pressedIndex_ == i)
      DrawRoundRect(g, cell, ui_.Sp(9.0f), theme.pressed);
    const auto& item = trayItems_[i];
    const float iconSize = ui_.Sp(26.0f);
    const Gdiplus::RectF iconRect(x + (cellWidth - iconSize) * 0.5f, y + ui_.Sp(9.0f),
                                  iconSize, iconSize);
    if (item->icon) {
      g.DrawImage(item->icon.get(), iconRect);
    } else {
      DrawRoundRect(g, iconRect, ui_.Sp(6.0f), theme.control);
      const std::wstring initial = item->name.empty() ? L"?" : item->name.substr(0, 1);
      DrawTextLine(g, initial, *ui_.fontSmallBold, theme.textDim, iconRect,
                   Gdiplus::StringAlignmentCenter);
    }
    DrawTextLineWrapped(g, item->name, *ui_.fontTiny, theme.textDim,
                        Gdiplus::RectF(x + ui_.Sp(3.0f), y + ui_.Sp(42.0f),
                                       cellWidth - ui_.Sp(6.0f), ui_.Sp(34.0f)),
                        Gdiplus::StringAlignmentCenter);
    hits_.push_back(Hit{Gdiplus::RectF(x, y, cellWidth, (float)cellHeight),
                        HitKind::TrayIcon, i});
  }
}

void Overlay::PaintAbout(Gdiplus::Graphics& g, const Gdiplus::RectF& panel) {
  const Theme& theme = ui_.theme;
  const int padding = ui_.Px(24);
  const Gdiplus::RectF logo((float)padding, (float)padding, ui_.Sp(46.0f), ui_.Sp(46.0f));
  DrawRoundRect(g, logo, ui_.Sp(12.0f), theme.accent);
  DrawLogo(g, logo, theme.accentText);
  DrawTextLine(g, kAppName, *ui_.fontLargeBold, theme.text,
               Gdiplus::RectF(logo.GetRight() + ui_.Sp(14.0f), (float)padding,
                              panel.Width - logo.GetRight() - padding, ui_.Sp(26.0f)));
  DrawTextLine(g, std::wstring(L"Version ") + kAppVersion + L"  \u00b7  Native Win32 C++",
               *ui_.fontSmall, theme.textDim,
               Gdiplus::RectF(logo.GetRight() + ui_.Sp(14.0f),
                              (float)padding + ui_.Sp(26.0f),
                              panel.Width - logo.GetRight() - padding, ui_.Sp(18.0f)));
  DrawTextLine(g, L"A macOS-style menu bar for Windows.", *ui_.font,
               theme.textDim,
               Gdiplus::RectF((float)padding, (float)padding + ui_.Sp(64.0f),
                              panel.Width - padding * 2, ui_.Sp(20.0f)));

  const float dividerY = (float)padding + ui_.Sp(96.0f);
  Gdiplus::Pen divider(theme.separator, 1.0f);
  g.DrawLine(&divider, (float)padding, dividerY, panel.Width - padding, dividerY);

  struct Row {
    const wchar_t* label;
    std::wstring value;
  };
  std::wstring system = aboutSystem_.productName;
  if (!aboutSystem_.build.empty())
    system += L"  (build " + aboutSystem_.build + L")";
  Row rows[] = {
      {L"System", system},
      {L"Processor", aboutSystem_.cpu},
      {L"Memory", MemoryText(aboutSystem_.ramBytes)},
      {L"Computer", aboutSystem_.host},
  };
  float y = dividerY + ui_.Sp(12.0f);
  for (const Row& row : rows) {
    DrawTextLine(g, row.label, *ui_.fontSmall, theme.textFaint,
                 Gdiplus::RectF((float)padding, y, ui_.Sp(78.0f), ui_.Sp(22.0f)));
    DrawTextLine(g, row.value, *ui_.fontSmall, theme.text,
                 Gdiplus::RectF((float)padding + ui_.Sp(82.0f), y,
                                panel.Width - padding * 2 - ui_.Sp(82.0f), ui_.Sp(22.0f)),
                 Gdiplus::StringAlignmentNear, true);
    y += ui_.Sp(25.0f);
  }

  DrawTextLine(g, L"Built entirely with Win32. No Apple code or frameworks.",
               *ui_.fontTiny, theme.textFaint,
               Gdiplus::RectF((float)padding, panel.Height - ui_.Sp(44.0f),
                              panel.Width - padding * 2, ui_.Sp(16.0f)));
  DrawTextLine(g, L"Click anywhere or press Esc to close.", *ui_.fontTiny,
               theme.textFaint,
               Gdiplus::RectF((float)padding, panel.Height - ui_.Sp(27.0f),
                              panel.Width - padding * 2, ui_.Sp(16.0f)));
  hits_.push_back(Hit{Gdiplus::RectF(0.0f, 0.0f, panel.Width, panel.Height),
                      HitKind::About, -1});
}

void Overlay::PaintSettings(Gdiplus::Graphics& g, const Gdiplus::RectF& panel) {
  const Theme& theme = ui_.theme;
  const int padding = ui_.Px(16);
  DrawTextLine(g, L"ZanBar Settings", *ui_.fontSmallBold, theme.textDim,
               Gdiplus::RectF((float)padding, (float)padding,
                              panel.Width - padding * 2, ui_.Sp(20.0f)));
  if (!bar_) return;
  struct Row {
    std::wstring title;
    std::wstring hint;
    bool on = false;
    std::wstring state;
    bool toggle = true;
    // The value slot shows a Retry button instead of an on/off state.
    bool retry = false;
  };
  const bool dark = darkMode_;
  const bool allMonitors = bar_->ShowAllMonitors();
  const bool hideFs = bar_->HideInFullscreen();
  const std::wstring& micDeviceId = bar_->MicDeviceId();
  std::wstring micDevice = L"All inputs";
  bool deviceConnected = micDeviceId.empty();
  for (const MicrophoneDevice& device : micDevices_) {
    if (device.id == micDeviceId) {
      micDevice = ShortMicrophoneName(device.name);
      deviceConnected = true;
      break;
    }
  }
  std::wstring deviceHint = deviceConnected
                                ? L"Input controlled by the shortcut"
                                : L"Not connected - using default inputs";
  const bool restartOn = bar_->RestartOnCrash();
  const bool helperDown = restartOn && !bar_->RestartHelperRunning();
  std::wstring restartHint = L"Reopen when it stops unexpectedly";
  if (helperDown)
    restartHint = restartRetryFailed_ ? L"Helper could not start"
                                     : L"Restart helper stopped";
  std::wstring hotkeyHint = L"Mute or unmute the microphone";
  std::wstring hotkeyState = HotkeyText(bar_->MicMuteModifiers(), bar_->MicMuteKey());
  if (capturingHotkey_) {
    hotkeyHint = captureError_.empty() ? L"Press a shortcut; Esc cancels" : captureError_;
    hotkeyState = L"Press keys";
  } else if (!bar_->MicHotkeyRegistered()) {
    hotkeyHint = L"Shortcut unavailable - choose another";
  }
  Row rows[] = {
      {L"Appearance", L"System light / dark mode", dark, dark ? L"Dark" : L"Light"},
      {L"Displays", L"Bar on every display", allMonitors,
       allMonitors ? L"All" : L"Primary"},
      {L"Fullscreen apps", L"Hide the bar over fullscreen", hideFs,
       hideFs ? L"Hide" : L"Show"},
      {L"Start at Login", L"Launch ZanBar when you sign in", startAtLogin_,
       startAtLogin_ ? L"On" : L"Off"},
      {L"Restart after crash", restartHint, restartOn, restartOn ? L"On" : L"Off",
       true, helperDown},
      {L"Microphone", deviceHint, false, micDevice, false},
      {L"Mute shortcut", hotkeyHint, false, hotkeyState, false},
  };
  float y = (float)padding + ui_.Sp(30.0f);
  const float cardWidth = panel.Width - padding * 2;
  for (int i = 0; i < (int)std::size(rows); ++i) {
    const Gdiplus::RectF card((float)padding, y, cardWidth, ui_.Sp(52.0f));
    // Hovering the Retry button still reads as hovering its row.
    const bool retryHover = rows[i].retry && hoverKind_ == HitKind::RestartRetry;
    const bool hovered =
        retryHover || (hoverKind_ == HitKind::SettingRow && hoverIndex_ == i);
    const bool selected = settingsSelected_ == i;
    const bool isPressed = pressedKind_ == HitKind::SettingRow && pressedIndex_ == i;
    DrawRoundRect(g, card, ui_.Sp(12.0f),
                  isPressed ? theme.pressed
                            : (hovered || selected ? theme.controlHover : theme.control));
    hits_.push_back(Hit{card, HitKind::SettingRow, i});
    float valueWidth = 0.0f;
    if (!rows[i].toggle) {
      valueWidth = std::max(
          ui_.Sp(88.0f),
          TextWidth(g, *ui_.fontTiny, rows[i].state) + ui_.Sp(18.0f));
    }
    const float textWidth =
        cardWidth -
        (rows[i].toggle ? ui_.Sp(120.0f) : valueWidth + ui_.Sp(30.0f));
    DrawTextLine(g, rows[i].title, *ui_.fontSmallBold, theme.text,
                 Gdiplus::RectF((float)padding + ui_.Sp(12.0f), y + ui_.Sp(6.0f),
                                textWidth, ui_.Sp(18.0f)));
    // A stopped helper is stated in the hint, so the warning shows up in the
    // one place the row already explains itself.
    DrawTextLine(g, rows[i].hint, *ui_.fontTiny,
                 rows[i].retry ? theme.warning : theme.textDim,
                 Gdiplus::RectF((float)padding + ui_.Sp(12.0f), y + ui_.Sp(26.0f),
                                textWidth, ui_.Sp(16.0f)),
                 Gdiplus::StringAlignmentNear, true);
    if (rows[i].retry) {
      // The value slot becomes the action: the guard needs starting again.
      const float chipW = ui_.Sp(64.0f);
      const float chipH = ui_.Sp(24.0f);
      const float chipX = (float)padding + cardWidth - chipW - ui_.Sp(12.0f);
      const float chipY = y + (ui_.Sp(52.0f) - chipH) * 0.5f;
      const Gdiplus::RectF chip(chipX, chipY, chipW, chipH);
      DrawRoundRect(g, chip, chipH * 0.5f, theme.warning);
      if (retryHover) DrawRoundRect(g, chip, chipH * 0.5f, theme.controlHover);
      DrawTextLine(g, L"Retry", *ui_.fontTiny, theme.warningText,
                   Gdiplus::RectF(chipX, chipY, chipW, chipH),
                   Gdiplus::StringAlignmentCenter);
      hits_.push_back(Hit{chip, HitKind::RestartRetry, -1});
    } else if (rows[i].toggle) {
      // On/off pill.
      const float pillW = ui_.Sp(64.0f);
      const float pillH = ui_.Sp(24.0f);
      const float pillX = (float)padding + cardWidth - pillW - ui_.Sp(12.0f);
      const float pillY = y + (ui_.Sp(52.0f) - pillH) * 0.5f;
      DrawRoundRect(g, Gdiplus::RectF(pillX, pillY, pillW, pillH), pillH * 0.5f,
                    rows[i].on ? theme.accent : theme.controlHover);
      const float knobD = pillH - ui_.Sp(6.0f);
      const float knobX =
          rows[i].on ? pillX + pillW - knobD - ui_.Sp(3.0f) : pillX + ui_.Sp(3.0f);
      Gdiplus::SolidBrush knob(Gdiplus::Color(255, 255, 255, 255));
      g.FillEllipse(&knob, knobX, pillY + ui_.Sp(3.0f), knobD, knobD);
      DrawTextLine(g, rows[i].state, *ui_.fontTiny,
                   rows[i].on ? theme.accentText : theme.textDim,
                   Gdiplus::RectF(pillX, pillY + pillH + ui_.Sp(1.0f), pillW,
                                  ui_.Sp(14.0f)),
                   Gdiplus::StringAlignmentCenter);
    } else {
      // Shortcut value chip.
      const float chipH = ui_.Sp(26.0f);
      const float chipW = valueWidth;
      const float chipX = (float)padding + cardWidth - chipW - ui_.Sp(12.0f);
      const float chipY = y + (ui_.Sp(52.0f) - chipH) * 0.5f;
      const bool hot = capturingHotkey_ && i == kHotkeyRow;
      DrawRoundRect(g, Gdiplus::RectF(chipX, chipY, chipW, chipH), chipH * 0.5f,
                    hot ? theme.accent : theme.controlHover);
      DrawTextLine(g, rows[i].state, *ui_.fontTiny,
                   hot ? theme.accentText : theme.text,
                   Gdiplus::RectF(chipX, chipY, chipW, chipH),
                   Gdiplus::StringAlignmentCenter);
    }
    y += ui_.Sp(52.0f) + ui_.Sp(8.0f);
  }
  if (micPickerOpen_) {
    y += ui_.Sp(2.0f);
    DrawTextLine(g, L"Input for the mute shortcut", *ui_.fontTiny, theme.textDim,
                 Gdiplus::RectF((float)padding + ui_.Sp(12.0f), y,
                                cardWidth - ui_.Sp(24.0f), ui_.Sp(18.0f)));
    y += ui_.Sp(18.0f);
    const int count = (int)micDevices_.size() + 1;
    const int rows = std::max(1, MicPickerVisibleRows());
    // The view is not re-clamped around the selection here: the scrollbar can
    // leave the selection off-screen until the next keyboard move reveals it.
    micPickerScroll_ = std::clamp(micPickerScroll_, 0, std::max(0, count - rows));
    const float rowHeight = ui_.Sp((float)kMicPickerRowHeight);
    const float listTop = y;
    const Gdiplus::RectF listRect((float)padding, listTop, cardWidth, rowHeight * rows);
    const Gdiplus::GraphicsState listState = g.Save();
    g.SetClip(listRect);
    const int last = std::min(count, micPickerScroll_ + rows);
    for (int i = micPickerScroll_; i < last; ++i) {
      const Gdiplus::RectF row((float)padding, y, cardWidth, ui_.Sp(28.0f));
      const bool hovered = hoverKind_ == HitKind::MicDevice && hoverIndex_ == i;
      if (hovered) DrawRoundRect(g, row, ui_.Sp(7.0f), theme.accent);
      const std::wstring label =
          i == 0 ? L"All default inputs" : micDevices_[(size_t)i - 1].name;
      DrawTextLine(g, label, *ui_.fontSmall,
                   hovered ? theme.accentText : theme.text,
                   Gdiplus::RectF(row.X + ui_.Sp(12.0f), row.Y,
                                  row.Width - ui_.Sp(44.0f), row.Height),
                   Gdiplus::StringAlignmentNear, true);
      const bool current =
          i == 0 ? micDeviceId.empty() : micDevices_[(size_t)i - 1].id == micDeviceId;
      if (current)
        DrawTextLine(g, L"\u2713", *ui_.fontSmallBold,
                     hovered ? theme.accentText : theme.accent,
                     Gdiplus::RectF(row.GetRight() - ui_.Sp(32.0f), row.Y,
                                    ui_.Sp(24.0f), row.Height),
                     Gdiplus::StringAlignmentCenter);
      hits_.push_back(Hit{row, HitKind::MicDevice, i});
      y += rowHeight;
    }
    g.Restore(listState);
    if (count > rows) {
      // Thin floating scrollbar showing where the visible slice sits. Its hit
      // area is wider than the painted thumb so it is easy to grab and drag.
      const float trackH = rowHeight * rows;
      const float thumbH = std::max(ui_.Sp(24.0f), trackH * (float)rows / (float)count);
      const float thumbY =
          listTop +
          (trackH - thumbH) * (float)micPickerScroll_ / (float)std::max(1, count - rows);
      const float thumbW = ui_.Sp(3.0f);
      micScrollTrack_ =
          Gdiplus::RectF(listRect.GetRight() - ui_.Sp(12.0f), listTop, ui_.Sp(12.0f), trackH);
      micScrollThumb_ =
          Gdiplus::RectF(listRect.GetRight() - thumbW - ui_.Sp(2.0f), thumbY, thumbW, thumbH);
      const bool active = draggingMicScroll_ || hoverKind_ == HitKind::MicScroll;
      DrawRoundRect(g, micScrollThumb_, thumbW * 0.5f,
                    active ? theme.textDim : theme.textFaint);
      hits_.push_back(Hit{micScrollTrack_, HitKind::MicScroll, -1});
    }
    y = listTop + rowHeight * rows;
  }
  Gdiplus::Pen divider(theme.separator, 1.0f);
  g.DrawLine(&divider, (float)padding, y + ui_.Sp(2.0f), panel.Width - padding,
             y + ui_.Sp(2.0f));
  std::wstring footer;
  if (capturingHotkey_)
    footer = L"Press a shortcut     esc Cancel";
  else if (micPickerOpen_)
    footer = L"\u2191\u2193 Select     Enter Choose     esc Back";
  else if (settingsSelected_ == kRestartRow && helperDown)
    footer = L"\u2191\u2193 Select     Enter Retry     esc Close";
  else if (settingsSelected_ == kMicRow)
    footer = L"\u2191\u2193 Select     Enter Choose     esc Close";
  else if (settingsSelected_ == kHotkeyRow)
    footer = L"\u2191\u2193 Select     Enter Change     esc Close";
  else
    footer = L"\u2191\u2193 Select     Enter Toggle     esc Close";
  DrawTextLine(g, footer, *ui_.fontTiny, theme.textFaint,
               Gdiplus::RectF((float)padding, y + ui_.Sp(8.0f),
                              panel.Width - padding * 2, ui_.Sp(18.0f)),
               Gdiplus::StringAlignmentFar);
}

void Overlay::BuildSpotlightResults() {
  searchRows_.clear();
  const std::wstring query = Trim(query_);
  struct ScoredRow {
    int score = 0;
    SearchRow row;
  };
  std::vector<ScoredRow> scored;

  if (query.empty()) {
    for (const CommandSpec& spec : kCommands) {
      SearchRow row;
      row.kind = SearchRow::Kind::Command;
      row.title = spec.title;
      row.subtitle = L"System";
      row.command = spec.command;
      row.glyph = spec.glyph;
      scored.push_back({0, std::move(row)});
    }
  } else {
    if (bar_ && bar_->Apps().Ready()) {
      auto& entries = bar_->Apps().Entries();
      for (size_t i = 0; i < entries.size(); ++i) {
        const int score = MatchScore(entries[i].name, query);
        if (score < 0) continue;
        SearchRow row;
        row.kind = SearchRow::Kind::App;
        row.title = entries[i].name;
        row.subtitle = L"Application";
        row.aumid = entries[i].aumid;
        row.appIndex = i;
        scored.push_back({score, std::move(row)});
      }
    }
    for (const CommandSpec& spec : kCommands) {
      const std::wstring blob =
          std::wstring(spec.title) + L" " + spec.keywords;
      const int score = MatchScore(blob, query);
      if (score < 0) continue;
      SearchRow row;
      row.kind = SearchRow::Kind::Command;
      row.title = spec.title;
      row.subtitle = L"System";
      row.command = spec.command;
      row.glyph = spec.glyph;
      scored.push_back({score, std::move(row)});
    }
  }

  std::sort(scored.begin(), scored.end(), [](const ScoredRow& a, const ScoredRow& b) {
    if (a.score != b.score) return a.score < b.score;
    return ToLower(a.row.title) < ToLower(b.row.title);
  });
  std::set<std::wstring> seen;
  for (auto& entry : scored) {
    if (searchRows_.size() >= 7) break;
    const std::wstring key = ToLower(entry.row.title);
    if (!seen.insert(key).second) continue;
    searchRows_.push_back(std::move(entry.row));
  }

  for (SearchRow& row : searchRows_) {
    if (row.kind == SearchRow::Kind::App && bar_) {
      bar_->Apps().EnsureIcon(row.appIndex);
      auto& entries = bar_->Apps().Entries();
      if (row.appIndex < entries.size()) row.icon = entries[row.appIndex].icon;
    }
  }

  if (!query.empty()) {
    SearchRow web;
    web.kind = SearchRow::Kind::Web;
    web.title = L"Search the web for \"" + query + L"\"";
    web.subtitle = L"Web";
    web.glyph = kGlyphSearch;
    web.url = L"https://www.bing.com/search?q=" + UrlEncode(query);
    searchRows_.push_back(std::move(web));
  }

  if (spotlightSelected_ < 0) spotlightSelected_ = 0;
  if (!searchRows_.empty() &&
      spotlightSelected_ >= (int)searchRows_.size())
    spotlightSelected_ = (int)searchRows_.size() - 1;
}

void Overlay::ActivateSpotlightRow(int index) {
  if (index < 0 || index >= (int)searchRows_.size()) return;
  SearchRow row = searchRows_[index];
  if (row.kind == SearchRow::Kind::Command) {
    bar_->ExecuteFromOverlay(row.command);
    return;
  }
  bar_->DismissOverlay(false);
  if (row.kind == SearchRow::Kind::App)
    LaunchAumid(row.aumid);
  else if (row.kind == SearchRow::Kind::Web)
    OpenUrl(row.url);
}

void Overlay::ActivateTrayItem(int index, bool contextMenu) {
  if (index < 0 || index >= (int)trayItems_.size()) return;
  auto item = trayItems_[index];
  bar_->DismissOverlay(false);
  bar_->InvokeTrayItem(item, contextMenu);
}

void Overlay::OnAppsReady() {
  if (!open_ || panel_ != Panel::Spotlight) return;
  BuildSpotlightResults();
  UpdateSpotlightLayout();
}

void Overlay::OnMouseMove(int x, int y, bool dragging) {
  if (draggingSlider_ != 0) {
    if (GetKeyState(VK_LBUTTON) & 0x8000) {
      if (draggingSlider_ == 2)
        UpdateVolumeFromX((float)x);
      else
        UpdateBrightnessFromX((float)x);
      return;
    }
    FinishSlider();
  }
  if (draggingMicScroll_) {
    if (GetKeyState(VK_LBUTTON) & 0x8000) {
      ScrollMicPickerTo(y);
      return;
    }
    EndMicScrollDrag();
  }
  if (dragging) return;

  Hit* hit = HitAt(x, y);
  const HitKind kind = hit ? hit->kind : HitKind::None;
  const int index = hit ? hit->index : -1;
  bool changed = kind != hoverKind_ || index != hoverIndex_;
  hoverKind_ = kind;
  hoverIndex_ = index;
  if (panel_ == Panel::Spotlight && kind == HitKind::SpotlightRow &&
      spotlightSelected_ != index) {
    spotlightSelected_ = index;
    changed = true;
  }
  if (panel_ == Panel::Tray && kind == HitKind::TrayIcon && traySelected_ != index) {
    traySelected_ = index;
    changed = true;
  }
  if (panel_ == Panel::Settings && kind == HitKind::SettingRow &&
      settingsSelected_ != index) {
    settingsSelected_ = index;
    changed = true;
  }
  if (panel_ == Panel::Settings && kind == HitKind::RestartRetry &&
      settingsSelected_ != kRestartRow) {
    settingsSelected_ = kRestartRow;
    changed = true;
  }
  if (panel_ == Panel::Settings && kind == HitKind::MicDevice &&
      micPickerSelected_ != index) {
    micPickerSelected_ = index;
    changed = true;
  }
  if (!trackingMouse_) {
    TRACKMOUSEEVENT track{sizeof(track)};
    track.dwFlags = TME_LEAVE;
    track.hwndTrack = hwnd_;
    if (TrackMouseEvent(&track)) trackingMouse_ = true;
  }
  if (changed) Repaint();
}

void Overlay::OnMouseLeave() {
  trackingMouse_ = false;
  if (hoverKind_ != HitKind::None) {
    hoverKind_ = HitKind::None;
    hoverIndex_ = -1;
    Repaint();
  }
}

void Overlay::OnMouseWheel(short delta, int x, int y) {
  if (!open_ || delta == 0) return;
  const int steps = delta > 0 ? 1 : -1;
  if (panel_ == Panel::Spotlight) {
    if (searchRows_.empty()) return;
    spotlightSelected_ = (spotlightSelected_ + steps + (int)searchRows_.size()) %
                         (int)searchRows_.size();
    hoverKind_ = HitKind::SpotlightRow;
    hoverIndex_ = spotlightSelected_;
    Repaint();
    return;
  }
  if (panel_ == Panel::Calendar) {
    ChangeMonth(steps > 0 ? 1 : -1);
    Repaint();
    return;
  }
  if (panel_ == Panel::ControlCenter) {
    Hit* hit = HitAt(x, y);
    const bool overVolume =
        hit && (hit->kind == HitKind::SliderVolume || hit->kind == HitKind::Mute ||
                hit->kind == HitKind::TileSound);
    const bool overBrightness =
        hit && (hit->kind == HitKind::SliderBrightness ||
                hit->kind == HitKind::TileAppearance);
    if (overBrightness && brightness_.available) {
      const int range = std::max(1, brightness_.maximum - brightness_.minimum);
      const int bump = std::max(1, range / 20) * steps;
      if (SetBrightness(brightness_.current + bump))
        brightness_.current = std::clamp(brightness_.current + bump,
                                         brightness_.minimum, brightness_.maximum);
      Repaint();
      return;
    }
    if ((overVolume || !hit) && audio_.available) {
      const float next = std::clamp(audio_.volume + steps * 0.06f, 0.0f, 1.0f);
      if (audio_.muted && steps > 0) {
        SetAudioMuted(false);
        audio_.muted = false;
      }
      SetAudioVolume(next);
      audio_.volume = next;
      Repaint();
      return;
    }
    ChangeMonth(0);
    return;
  }
  if (panel_ == Panel::Menu) {
    std::vector<int> selectable;
    for (int i = 0; i < (int)menuItems_.size(); ++i)
      if (!menuItems_[i].separator && menuItems_[i].enabled) selectable.push_back(i);
    if (selectable.empty()) return;
    auto it = std::find(selectable.begin(), selectable.end(), hoverIndex_);
    if (it == selectable.end()) {
      hoverIndex_ = steps > 0 ? selectable.front() : selectable.back();
    } else if (steps > 0) {
      hoverIndex_ = (std::next(it) == selectable.end()) ? selectable.front() : *std::next(it);
    } else {
      hoverIndex_ = (it == selectable.begin()) ? selectable.back() : *std::prev(it);
    }
    hoverKind_ = HitKind::MenuRow;
    Repaint();
    return;
  }
  if (panel_ == Panel::Tray) {
    if (trayItems_.empty()) return;
    traySelected_ = (traySelected_ + steps + (int)trayItems_.size()) % (int)trayItems_.size();
    hoverKind_ = HitKind::TrayIcon;
    hoverIndex_ = traySelected_;
    Repaint();
    return;
  }
  if (panel_ == Panel::Settings) {
    if (micPickerOpen_) {
      const int count = (int)micDevices_.size() + 1;
      micPickerSelected_ = (micPickerSelected_ + steps + count) % count;
      hoverKind_ = HitKind::MicDevice;
      hoverIndex_ = micPickerSelected_;
      EnsureMicPickerSelectionVisible();
      Repaint();
      return;
    }
    settingsSelected_ =
        (settingsSelected_ + steps + kSettingsRowCount) % kSettingsRowCount;
    hoverKind_ = HitKind::SettingRow;
    hoverIndex_ = settingsSelected_;
    Repaint();
    return;
  }
}

void Overlay::OnLeftDown(int x, int y) {
  if (x < 0 || y < 0 || x >= panelWidth_ || y >= panelHeight_) {
    Close(true);
    return;
  }
  if (capturingHotkey_) {
    CancelHotkeyCapture();
    return;
  }
  Hit* hit = HitAt(x, y);
  if (!hit) return;
  pressedKind_ = hit->kind;
  pressedIndex_ = hit->index;
  Repaint();
  switch (panel_) {
    case Panel::Menu: {
      if (hit->kind != HitKind::MenuRow) return;
      const int index = hit->index;
      if (index < 0 || index >= (int)menuItems_.size()) return;
      // Highlight the focused row now and run it on release so a drag off the
      // row cancels the command, matching native menus.
      hoverKind_ = HitKind::MenuRow;
      hoverIndex_ = index;
      Repaint();
      return;
    }
    case Panel::Calendar:
      if (hit->kind == HitKind::MonthPrevious) {
        ChangeMonth(-1);
        pressedKind_ = HitKind::None;
        Repaint();
      } else if (hit->kind == HitKind::MonthNext) {
        ChangeMonth(1);
        pressedKind_ = HitKind::None;
        Repaint();
      } else if (hit->kind == HitKind::CalendarDay) {
        // Click a day to select it; clicking the selected day again confirms.
        if (selectedYear_ == calendarYear_ && selectedMonth_ == calendarMonth_ &&
            selectedDay_ == hit->index) {
          pressedKind_ = HitKind::None;
          Close(true);
        } else {
          SelectDay(hit->index);
          pressedKind_ = HitKind::None;
          Repaint();
        }
      } else if (hit->kind == HitKind::CalendarToday) {
        const DateParts today = LocalToday();
        calendarYear_ = selectedYear_ = today.year;
        calendarMonth_ = selectedMonth_ = today.month;
        selectedDay_ = today.day;
        Repaint();
      }
      return;
    case Panel::ControlCenter:
      switch (hit->kind) {
        case HitKind::TileWifi:
          bar_->DismissOverlay(false);
          OpenSettingsPage(L"network-wifi");
          return;
        case HitKind::TileBluetooth:
          bar_->DismissOverlay(false);
          OpenSettingsPage(L"bluetooth");
          return;
        case HitKind::TileSound:
          bar_->DismissOverlay(false);
          OpenSettingsPage(L"sound");
          return;
        case HitKind::TileAppearance:
          ToggleAppearance();
          return;
        case HitKind::Mute:
          audio_.muted = !audio_.muted;
          SetAudioMuted(audio_.muted);
          Repaint();
          return;
        case HitKind::SliderVolume:
          if (!audio_.available) return;
          draggingSlider_ = 2;
          SetCapture(hwnd_);
          UpdateVolumeFromX((float)x);
          return;
        case HitKind::SliderBrightness:
          if (!brightness_.available) return;
          draggingSlider_ = 1;
          SetCapture(hwnd_);
          UpdateBrightnessFromX((float)x);
          return;
        default:
          return;
      }
    case Panel::Spotlight:
      if (hit->kind == HitKind::SpotlightRow) ActivateSpotlightRow(hit->index);
      return;
    case Panel::Tray:
      if (hit->kind == HitKind::TrayIcon) {
        traySelected_ = hit->index;
        hoverKind_ = HitKind::TrayIcon;
        hoverIndex_ = hit->index;
        Repaint();
      }
      return;
    case Panel::Settings:
      if (hit->kind == HitKind::MicScroll) {
        BeginMicScrollDrag(y);
      } else if (hit->kind == HitKind::MicDevice) {
        micPickerSelected_ = hit->index;
        ChooseMicDevice(hit->index);
      } else if (hit->kind == HitKind::RestartRetry) {
        settingsSelected_ = kRestartRow;
        hoverKind_ = HitKind::RestartRetry;
        hoverIndex_ = -1;
        ToggleSettingsRow(kRestartRow);
      } else if (hit->kind == HitKind::SettingRow) {
        settingsSelected_ = hit->index;
        hoverKind_ = HitKind::SettingRow;
        hoverIndex_ = hit->index;
        ToggleSettingsRow(hit->index);
      }
      return;
    case Panel::About:
      Close(true);
      return;
    default:
      return;
  }
}

void Overlay::OnLeftUp(int x, int y) {
  if (draggingSlider_ != 0) FinishSlider();
  if (draggingMicScroll_) EndMicScrollDrag();
  if (pressedKind_ == HitKind::None) return;
  Hit* hit = HitAt(x, y);
  const HitKind releasedKind = hit ? hit->kind : HitKind::None;
  const int releasedIndex = hit ? hit->index : -1;
  const HitKind pressedKind = pressedKind_;
  const int pressedIndex = pressedIndex_;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;

  if (panel_ == Panel::Menu && pressedKind == HitKind::MenuRow &&
      releasedKind == HitKind::MenuRow && releasedIndex == pressedIndex) {
    if (releasedIndex >= 0 && releasedIndex < (int)menuItems_.size()) {
      const MenuItem item = menuItems_[releasedIndex];
      if (!item.separator && item.enabled && item.command != Cmd::None) {
        bar_->ExecuteFromOverlay(item);
        return;
      }
    }
  } else if (panel_ == Panel::Tray && pressedKind == HitKind::TrayIcon &&
             releasedKind == HitKind::TrayIcon && releasedIndex == pressedIndex) {
    ActivateTrayItem(releasedIndex, false);
    return;
  }
  if (open_) Repaint();
}

void Overlay::OnKeyDown(WPARAM key) {
  if (!open_) return;
  if (capturingHotkey_) {
    HandleHotkeyCapture(key);
    return;
  }
  if (key == VK_ESCAPE) {
    if (panel_ == Panel::Settings && micPickerOpen_) {
      CloseMicPicker();
      return;
    }
    if (panel_ == Panel::Menu && bar_) {
      // Close to the bar, not the app; the focused bar handles a second Esc.
      bar_->ReturnToMenuBar(menuIndex_);
      return;
    }
    Close(true);
    return;
  }
  if (panel_ == Panel::Menu) {
    if (key == VK_UP || key == VK_DOWN || key == VK_HOME || key == VK_END) {
      std::vector<int> selectable;
      for (int i = 0; i < (int)menuItems_.size(); ++i)
        if (!menuItems_[i].separator && menuItems_[i].enabled) selectable.push_back(i);
      if (selectable.empty()) return;
      if (key == VK_HOME) {
        hoverIndex_ = selectable.front();
      } else if (key == VK_END) {
        hoverIndex_ = selectable.back();
      } else if (key == VK_DOWN) {
        auto it = std::find(selectable.begin(), selectable.end(), hoverIndex_);
        hoverIndex_ = (it == selectable.end() || std::next(it) == selectable.end())
                          ? selectable.front()
                          : *std::next(it);
      } else {
        auto it = std::find(selectable.begin(), selectable.end(), hoverIndex_);
        if (it == selectable.end() || it == selectable.begin())
          hoverIndex_ = selectable.back();
        else
          hoverIndex_ = *std::prev(it);
      }
      hoverKind_ = HitKind::MenuRow;
      Repaint();
      return;
    }
    if (key == VK_RETURN || key == VK_SPACE) {
      if (hoverIndex_ >= 0 && hoverIndex_ < (int)menuItems_.size()) {
        const MenuItem item = menuItems_[hoverIndex_];
        if (!item.separator && item.enabled && item.command != Cmd::None)
          bar_->ExecuteFromOverlay(item);
      }
      return;
    }
    if (key == VK_LEFT || key == VK_RIGHT) {
      bar_->SwitchMenu(menuIndex_, key == VK_LEFT ? -1 : 1);
      return;
    }
  } else if (panel_ == Panel::Spotlight) {
    if (key == VK_DOWN || key == VK_UP) {
      if (searchRows_.empty()) return;
      const int delta = key == VK_DOWN ? 1 : -1;
      spotlightSelected_ = (spotlightSelected_ + delta + (int)searchRows_.size()) %
                           (int)searchRows_.size();
      hoverKind_ = HitKind::SpotlightRow;
      hoverIndex_ = spotlightSelected_;
      Repaint();
      return;
    }
    if (key == VK_NEXT || key == VK_PRIOR) {
      if (searchRows_.empty()) return;
      const int delta = key == VK_NEXT ? 5 : -5;
      spotlightSelected_ = (spotlightSelected_ + delta + (int)searchRows_.size() * 2) %
                           (int)searchRows_.size();
      hoverKind_ = HitKind::SpotlightRow;
      hoverIndex_ = spotlightSelected_;
      Repaint();
      return;
    }
    if (key == VK_HOME || key == VK_END) {
      if (searchRows_.empty()) return;
      spotlightSelected_ = key == VK_HOME ? 0 : (int)searchRows_.size() - 1;
      hoverKind_ = HitKind::SpotlightRow;
      hoverIndex_ = spotlightSelected_;
      Repaint();
      return;
    }
    if (key == VK_TAB) {
      if (searchRows_.empty()) return;
      const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
      const int delta = shift ? -1 : 1;
      spotlightSelected_ = (spotlightSelected_ + delta + (int)searchRows_.size()) %
                           (int)searchRows_.size();
      hoverKind_ = HitKind::SpotlightRow;
      hoverIndex_ = spotlightSelected_;
      Repaint();
      return;
    }
    if (key == VK_RETURN) {
      ActivateSpotlightRow(spotlightSelected_);
      return;
    }
    if (key == VK_BACK) {
      if (!query_.empty()) {
        query_.pop_back();
        spotlightSelected_ = 0;
        BuildSpotlightResults();
        UpdateSpotlightLayout();
      }
      return;
    }
    if (key == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
      std::wstring text = ReadClipboardText();
      text = CollapseWhitespace(text);
      if (!text.empty()) {
        if (query_.size() + text.size() > 120) text.resize(120 - query_.size());
        query_ += text;
        spotlightSelected_ = 0;
        BuildSpotlightResults();
        UpdateSpotlightLayout();
      }
      return;
    }
  } else if (panel_ == Panel::Calendar) {
    if (key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN) {
      int day = selectedDay_;
      int month = calendarMonth_;
      int year = calendarYear_;
      // Keep keyboard selection in the visible month when possible.
      if (selectedYear_ != calendarYear_ || selectedMonth_ != calendarMonth_) {
        day = key == VK_LEFT || key == VK_UP ? DaysInMonth(year, month) : 1;
      } else if (key == VK_LEFT) {
        --day;
      } else if (key == VK_RIGHT) {
        ++day;
      } else if (key == VK_UP) {
        day -= 7;
      } else {
        day += 7;
      }
      while (day < 1) {
        ChangeMonth(-1);
        month = calendarMonth_;
        year = calendarYear_;
        day += DaysInMonth(year, month);
      }
      while (day > DaysInMonth(year, month)) {
        day -= DaysInMonth(year, month);
        ChangeMonth(1);
        month = calendarMonth_;
        year = calendarYear_;
      }
      selectedYear_ = calendarYear_;
      selectedMonth_ = calendarMonth_;
      selectedDay_ = day;
      Repaint();
      return;
    }
    if (key == VK_NEXT || key == VK_PRIOR) {
      ChangeMonth(key == VK_NEXT ? 1 : -1);
      selectedYear_ = calendarYear_;
      selectedMonth_ = calendarMonth_;
      selectedDay_ = std::min(selectedDay_, DaysInMonth(calendarYear_, calendarMonth_));
      Repaint();
      return;
    }
    if (key == VK_HOME) {
      const DateParts today = LocalToday();
      calendarYear_ = selectedYear_ = today.year;
      calendarMonth_ = selectedMonth_ = today.month;
      selectedDay_ = today.day;
      Repaint();
      return;
    }
    if (key == VK_RETURN) {
      Close(true);
      return;
    }
  } else if (panel_ == Panel::ControlCenter) {
    static const HitKind kOrder[] = {HitKind::TileWifi, HitKind::TileBluetooth,
                                     HitKind::TileAppearance, HitKind::TileSound,
                                     HitKind::SliderBrightness, HitKind::SliderVolume,
                                     HitKind::Mute};
    auto orderIndex = [&]() -> int {
      for (int i = 0; i < (int)std::size(kOrder); ++i) {
        if (kOrder[i] == hoverKind_) return i;
      }
      return 0;
    };
    if (key == VK_TAB || key == VK_LEFT || key == VK_RIGHT || key == VK_UP ||
        key == VK_DOWN) {
      const bool forward = key == VK_TAB || key == VK_RIGHT || key == VK_DOWN;
      const bool backward = key == VK_LEFT || key == VK_UP;
      // Left/Right on a slider adjusts it instead of moving focus.
      if ((key == VK_LEFT || key == VK_RIGHT) &&
          (hoverKind_ == HitKind::SliderVolume ||
           hoverKind_ == HitKind::SliderBrightness)) {
        const int dir = key == VK_RIGHT ? 1 : -1;
        if (hoverKind_ == HitKind::SliderVolume && audio_.available) {
          const float next = std::clamp(audio_.volume + dir * 0.05f, 0.0f, 1.0f);
          if (audio_.muted && dir > 0) {
            SetAudioMuted(false);
            audio_.muted = false;
          }
          SetAudioVolume(next);
          audio_.volume = next;
          Repaint();
        } else if (hoverKind_ == HitKind::SliderBrightness && brightness_.available) {
          const int range = std::max(1, brightness_.maximum - brightness_.minimum);
          const int bump = std::max(1, range / 20) * dir;
          if (SetBrightness(brightness_.current + bump))
            brightness_.current = std::clamp(brightness_.current + bump,
                                             brightness_.minimum, brightness_.maximum);
          Repaint();
        }
        return;
      }
      int next = orderIndex();
      // Skip the brightness slider when no DDC/CI monitor is present.
      for (int step = 0; step < (int)std::size(kOrder); ++step) {
        next = (next + (forward ? 1 : 0) + (backward ? (int)std::size(kOrder) - 1 : 0)) %
               (int)std::size(kOrder);
        if (kOrder[next] == HitKind::SliderBrightness && !brightness_.available) continue;
        if (kOrder[next] == HitKind::SliderVolume && !audio_.available) continue;
        if (kOrder[next] == HitKind::Mute && !audio_.available) continue;
        break;
      }
      hoverKind_ = kOrder[next];
      hoverIndex_ = -1;
      Repaint();
      return;
    }
    if (key == VK_RETURN || key == VK_SPACE) {
      switch (hoverKind_) {
        case HitKind::TileWifi:
          bar_->DismissOverlay(false);
          OpenSettingsPage(L"network-wifi");
          return;
        case HitKind::TileBluetooth:
          bar_->DismissOverlay(false);
          OpenSettingsPage(L"bluetooth");
          return;
        case HitKind::TileSound:
          bar_->DismissOverlay(false);
          OpenSettingsPage(L"sound");
          return;
        case HitKind::TileAppearance:
          ToggleAppearance();
          return;
        case HitKind::Mute:
          audio_.muted = !audio_.muted;
          SetAudioMuted(audio_.muted);
          Repaint();
          return;
        case HitKind::SliderVolume:
          if (audio_.available) {
            audio_.muted = !audio_.muted;
            SetAudioMuted(audio_.muted);
            Repaint();
          }
          return;
        default:
          return;
      }
    }
  } else if (panel_ == Panel::Tray) {
    const int count = (int)trayItems_.size();
    if (count > 0) {
      const int columns = 5;
      if (key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN) {
        int next = traySelected_;
        if (key == VK_LEFT) next = (next - 1 + count) % count;
        if (key == VK_RIGHT) next = (next + 1) % count;
        if (key == VK_UP) next = (next - columns + count * 4) % count;
        if (key == VK_DOWN) next = (next + columns) % count;
        traySelected_ = next;
        hoverKind_ = HitKind::TrayIcon;
        hoverIndex_ = next;
        Repaint();
        return;
      }
      if (key == VK_HOME || key == VK_END) {
        traySelected_ = key == VK_HOME ? 0 : count - 1;
        hoverKind_ = HitKind::TrayIcon;
        hoverIndex_ = traySelected_;
        Repaint();
        return;
      }
      if (key == VK_APPS ||
          (key == VK_F10 && (GetKeyState(VK_SHIFT) & 0x8000) != 0)) {
        ActivateTrayItem(traySelected_, true);
        return;
      }
      if (key == VK_RETURN || key == VK_SPACE) {
        ActivateTrayItem(traySelected_);
        return;
      }
    } else if (key == VK_RETURN) {
      Close(true);
      return;
    }
  } else if (panel_ == Panel::Settings) {
    if (micPickerOpen_) {
      const int count = (int)micDevices_.size() + 1;
      if (key == VK_UP || key == VK_DOWN) {
        const int delta = key == VK_DOWN ? 1 : -1;
        micPickerSelected_ = (micPickerSelected_ + delta + count) % count;
        hoverKind_ = HitKind::MicDevice;
        hoverIndex_ = micPickerSelected_;
        EnsureMicPickerSelectionVisible();
        Repaint();
        return;
      }
      if (key == VK_HOME || key == VK_END) {
        micPickerSelected_ = key == VK_HOME ? 0 : count - 1;
        hoverKind_ = HitKind::MicDevice;
        hoverIndex_ = micPickerSelected_;
        EnsureMicPickerSelectionVisible();
        Repaint();
        return;
      }
      if (key == VK_RETURN || key == VK_SPACE) {
        ChooseMicDevice(micPickerSelected_);
        return;
      }
      return;
    }
    if (key == VK_UP || key == VK_DOWN) {
      const int delta = key == VK_DOWN ? 1 : -1;
      settingsSelected_ =
          (settingsSelected_ + delta + kSettingsRowCount) % kSettingsRowCount;
      hoverKind_ = HitKind::SettingRow;
      hoverIndex_ = settingsSelected_;
      Repaint();
      return;
    }
    if (key == VK_HOME || key == VK_END) {
      settingsSelected_ = key == VK_HOME ? 0 : kSettingsRowCount - 1;
      hoverKind_ = HitKind::SettingRow;
      hoverIndex_ = settingsSelected_;
      Repaint();
      return;
    }
    if (key == VK_RETURN || key == VK_SPACE || key == VK_LEFT || key == VK_RIGHT) {
      ToggleSettingsRow(settingsSelected_);
      return;
    }
  } else if (panel_ == Panel::About) {
    if (key == VK_RETURN || key == VK_SPACE) {
      Close(true);
      return;
    }
  }
}

void Overlay::OnChar(wchar_t character) {
  if (capturingHotkey_) return;
  if (panel_ == Panel::Menu) {
    // Type-ahead: jump to the next enabled item starting with the typed letter.
    if (character < 32 || character == 127) return;
    const wchar_t lower = (wchar_t)towlower(character);
    int start = hoverIndex_ + 1;
    for (int pass = 0; pass < 2; ++pass) {
      for (int i = 0; i < (int)menuItems_.size(); ++i) {
        const int index = (start + i) % (int)menuItems_.size();
        const MenuItem& item = menuItems_[index];
        if (item.separator || !item.enabled || item.label.empty()) continue;
        if ((wchar_t)towlower(item.label[0]) == lower) {
          hoverKind_ = HitKind::MenuRow;
          hoverIndex_ = index;
          Repaint();
          return;
        }
      }
      start = 0;
    }
    return;
  }
  if (panel_ != Panel::Spotlight) return;
  if (character < 32 || character == 127) return;
  if (query_.size() >= 120) return;
  query_.push_back(character);
  spotlightSelected_ = 0;
  spotlightScroll_ = 0;
  hoverKind_ = HitKind::SpotlightRow;
  hoverIndex_ = 0;
  caretOn_ = true;
  SetTimer(hwnd_, 1, 530, nullptr);
  BuildSpotlightResults();
  UpdateSpotlightLayout();
}

void Overlay::ToggleSettingsRow(int index) {
  if (!bar_ || !open_ || panel_ != Panel::Settings) return;
  if (index == kMicRow) {
    ToggleMicPicker();
    return;
  }
  if (micPickerOpen_) CloseMicPicker();
  if (index == 0) {
    ToggleAppearance();
    return;
  }
  if (index == 1)
    bar_->ToggleShowAllMonitors();
  else if (index == 2)
    bar_->ToggleHideInFullscreen();
  else if (index == 3) {
    const bool next = !StartAtLoginEnabled();
    if (SetStartAtLogin(next)) startAtLogin_ = StartAtLoginEnabled();
  } else if (index == kRestartRow) {
    // While the helper is stopped the row offers Retry, so activating it means
    // "start the helper again" rather than turning the setting off.
    if (bar_->RestartOnCrash() && !bar_->RestartHelperRunning()) {
      restartRetryFailed_ = !bar_->RetryRestartWatchdog();
      Repaint();
      return;
    }
    restartRetryFailed_ = false;
    bar_->ToggleRestartOnCrash();
  } else if (index == kHotkeyRow) {
    BeginHotkeyCapture();
    return;
  } else
    return;
  Repaint();
}

void Overlay::ToggleMicPicker() {
  if (micPickerOpen_)
    CloseMicPicker();
  else
    OpenMicPicker();
}

void Overlay::OpenMicPicker() {
  if (!bar_ || !open_) return;
  // Refresh here so a microphone plugged in while Settings is open appears.
  micDevices_ = ListMicrophones();
  micPickerOpen_ = true;
  micPickerSelected_ = 0;
  micPickerScroll_ = 0;
  for (int i = 0; i < (int)micDevices_.size(); ++i) {
    if (micDevices_[(size_t)i].id == bar_->MicDeviceId()) {
      micPickerSelected_ = i + 1;
      break;
    }
  }
  // Open with the current input in view, however far down the list it is.
  EnsureMicPickerSelectionVisible();
  hoverKind_ = HitKind::MicDevice;
  hoverIndex_ = micPickerSelected_;
  Present(348, SettingsHeight(), panelScreenX_, panelScreenY_);
}

void Overlay::CloseMicPicker() {
  if (!micPickerOpen_) return;
  micPickerOpen_ = false;
  hoverKind_ = HitKind::SettingRow;
  hoverIndex_ = kMicRow;
  Present(348, SettingsHeight(), panelScreenX_, panelScreenY_);
}

void Overlay::ChooseMicDevice(int index) {
  if (!bar_ || index < 0 || index > (int)micDevices_.size()) return;
  bar_->SetMicDeviceId(index == 0 ? L"" : micDevices_[(size_t)index - 1].id);
  micPickerOpen_ = false;
  hoverKind_ = HitKind::SettingRow;
  hoverIndex_ = kMicRow;
  Present(348, SettingsHeight(), panelScreenX_, panelScreenY_);
}

void Overlay::BeginMicScrollDrag(int y) {
  if (!micPickerOpen_) return;
  if (micScrollTrack_.Height <= 0.0f ||
      micScrollThumb_.Height >= micScrollTrack_.Height)
    return;
  // Grab the thumb where it was taken from so it does not jump to the pointer.
  const bool onThumb = y >= (int)micScrollThumb_.Y && y < (int)micScrollThumb_.GetBottom();
  micScrollGrab_ =
      onThumb ? (float)y - micScrollThumb_.Y : micScrollThumb_.Height * 0.5f;
  draggingMicScroll_ = true;
  hoverKind_ = HitKind::MicScroll;
  hoverIndex_ = -1;
  SetCapture(hwnd_);
  ScrollMicPickerTo(y);
  Repaint();
}

// Map a pointer position onto the scrollable range, keeping the thumb under the
// pointer for the rest of the drag.
void Overlay::ScrollMicPickerTo(int y) {
  if (!micPickerOpen_) return;
  const int count = (int)micDevices_.size() + 1;
  const int rows = std::max(1, MicPickerVisibleRows());
  const int maxScroll = std::max(0, count - rows);
  const float travel = micScrollTrack_.Height - micScrollThumb_.Height;
  int scroll = 0;
  if (travel > 0.0f && maxScroll > 0) {
    const float t = std::clamp(
        ((float)y - micScrollGrab_ - micScrollTrack_.Y) / travel, 0.0f, 1.0f);
    scroll = (int)std::lround(t * (float)maxScroll);
  }
  if (scroll == micPickerScroll_) return;
  micPickerScroll_ = scroll;
  Repaint();
}

void Overlay::EndMicScrollDrag() {
  if (!draggingMicScroll_) return;
  draggingMicScroll_ = false;
  if (GetCapture() == hwnd_) ReleaseCapture();
  Repaint();
}

void Overlay::BeginHotkeyCapture() {
  if (capturingHotkey_) return;
  // Free the current microphone shortcut so pressing it again reaches this
  // recorder instead of toggling the microphone through WM_HOTKEY.
  if (bar_) bar_->SuspendMicMuteHotkey();
  capturingHotkey_ = true;
  captureError_.clear();
  Repaint();
}

void Overlay::CancelHotkeyCapture() {
  if (!capturingHotkey_) return;
  if (bar_) bar_->ResumeMicMuteHotkey();
  capturingHotkey_ = false;
  captureError_.clear();
  Repaint();
}

void Overlay::HandleHotkeyCapture(WPARAM key) {
  if (key == VK_ESCAPE) {
    CancelHotkeyCapture();
    return;
  }
  switch (key) {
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
      return;
    default:
      break;
  }
  unsigned modifiers = 0;
  if (GetKeyState(VK_CONTROL) & 0x8000) modifiers |= MOD_CONTROL;
  if (GetKeyState(VK_MENU) & 0x8000) modifiers |= MOD_ALT;
  if (GetKeyState(VK_SHIFT) & 0x8000) modifiers |= MOD_SHIFT;
  if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000))
    modifiers |= MOD_WIN;
  if ((modifiers & (MOD_CONTROL | MOD_ALT)) == 0) {
    captureError_ = L"Hold Ctrl or Alt with a key";
    Repaint();
    return;
  }
  if (!bar_ || !bar_->SetMicMuteHotkey(modifiers, (unsigned)key)) {
    captureError_ = L"Shortcut unavailable - try another";
    Repaint();
    return;
  }
  capturingHotkey_ = false;
  captureError_.clear();
  Repaint();
}

void Overlay::ToggleAppearance() {
  // Toggle from a fresh registry read so rapid or external theme changes
  // cannot desynchronize the tile.
  const bool nextDark = !SystemUsesDarkMode();
  if (SetSystemDarkMode(nextDark)) {
    darkMode_ = SystemUsesDarkMode();
    if (bar_) bar_->ReloadTheme();
    Repaint();
  }
}

void Overlay::UpdateVolumeFromX(float x) {
  if (volumeTrack_.Width <= 1.0f) return;
  const float fraction =
      std::clamp((x - volumeTrack_.X) / volumeTrack_.Width, 0.0f, 1.0f);
  SetAudioVolume(fraction);
  if (audio_.muted) {
    SetAudioMuted(false);
    audio_.muted = false;
  }
  audio_.volume = fraction;
  Repaint();
}

void Overlay::UpdateBrightnessFromX(float x) {
  if (!brightness_.available || brightnessTrack_.Width <= 1.0f) return;
  const float fraction =
      std::clamp((x - brightnessTrack_.X) / brightnessTrack_.Width, 0.0f, 1.0f);
  const int value = brightness_.minimum +
                    (int)std::lround(fraction * (brightness_.maximum - brightness_.minimum));
  if (SetBrightness(value)) brightness_.current = value;
  Repaint();
}

void Overlay::FinishSlider() {
  draggingSlider_ = 0;
  if (GetCapture() == hwnd_) ReleaseCapture();
  Repaint();
}

void Overlay::ChangeMonth(int delta) {
  int month = calendarMonth_ + delta;
  int year = calendarYear_;
  if (month < 1) {
    month = 12;
    --year;
  } else if (month > 12) {
    month = 1;
    ++year;
  }
  calendarMonth_ = month;
  calendarYear_ = std::clamp(year, 1900, 2200);
}

void Overlay::SelectDay(int day) {
  if (day < 1 || day > DaysInMonth(calendarYear_, calendarMonth_)) return;
  selectedYear_ = calendarYear_;
  selectedMonth_ = calendarMonth_;
  selectedDay_ = day;
}

Overlay::Hit* Overlay::HitAt(int x, int y) {
  for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
    if (IsPointIn(it->rect, x, y)) return &*it;
  }
  return nullptr;
}

Overlay::Hit* Overlay::FindHit(HitKind kind, int index) {
  for (Hit& hit : hits_) {
    if (hit.kind != kind) continue;
    if (index >= 0 && hit.index != index) continue;
    return &hit;
  }
  return nullptr;
}

bool Overlay::IsInteractive(HitKind kind) const {
  switch (kind) {
    case HitKind::MenuRow:
      return hoverIndex_ < 0 ||
             (hoverIndex_ < (int)menuItems_.size() && menuItems_[hoverIndex_].enabled);
    case HitKind::MonthPrevious:
    case HitKind::MonthNext:
    case HitKind::CalendarDay:
    case HitKind::CalendarToday:
    case HitKind::TileWifi:
    case HitKind::TileBluetooth:
    case HitKind::TileAppearance:
    case HitKind::TileSound:
    case HitKind::SliderBrightness:
    case HitKind::SliderVolume:
    case HitKind::Mute:
    case HitKind::SpotlightRow:
    case HitKind::TrayIcon:
    case HitKind::SettingRow:
    case HitKind::MicDevice:
    case HitKind::RestartRetry:
    case HitKind::About:
      return true;
    default:
      return false;
  }
}

void Overlay::SetRestoreWindow(HWND window) {
  // Keyboard-opened menus activate the bar first, so Present cannot capture
  // the app that owned focus. Let the bar supply it after opening the menu.
  if (window && IsValidTarget(window)) restoreWindow_ = window;
}

void Overlay::Close(bool restoreFocus) {
  if (!open_) return;
  open_ = false;
  panel_ = Panel::None;
  KillTimer(hwnd_, 1);
  draggingSlider_ = 0;
  draggingMicScroll_ = false;
  if (bar_) bar_->ResumeMicMuteHotkey();
  capturingHotkey_ = false;
  captureError_.clear();
  micPickerOpen_ = false;
  micPickerScroll_ = 0;
  pressedKind_ = HitKind::None;
  pressedIndex_ = -1;
  if (GetCapture() == hwnd_) ReleaseCapture();
  HWND foreground = GetForegroundWindow();
  ShowWindow(hwnd_, SW_HIDE);
  if (bar_) bar_->OnOverlayClosed();
  HWND restore = restoreWindow_;
  restoreWindow_ = nullptr;
  if (!restoreFocus || !restore || !IsValidTarget(restore)) return;
  if (foreground == hwnd_ || IsOurWindow(foreground) || foreground == nullptr)
    ActivateWindow(restore);
}

LRESULT CALLBACK Overlay::WindowProc(HWND hwnd, UINT message, WPARAM wParam,
                                     LPARAM lParam) {
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)create->lpCreateParams);
  }
  auto* self = reinterpret_cast<Overlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (self) {
    if (!self->hwnd_) self->hwnd_ = hwnd;
    return self->HandleMessage(message, wParam, lParam);
  }
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Overlay::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_MOUSEACTIVATE:
      return MA_ACTIVATE;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT paint;
      BeginPaint(hwnd_, &paint);
      EndPaint(hwnd_, &paint);
      return 0;
    }
    case WM_ACTIVATE:
      if (LOWORD(wParam) == WA_INACTIVE && open_)
        PostMessageW(hwnd_, WM_WB_AUTOCLOSE, 0, 0);
      return 0;
    case WM_WB_AUTOCLOSE:
      if (open_ && GetForegroundWindow() != hwnd_) Close(false);
      return 0;
    case WM_MOUSEMOVE:
      OnMouseMove(GET_X_LPARAM(lParam) - margin_, GET_Y_LPARAM(lParam) - margin_,
                  (wParam & MK_LBUTTON) != 0);
      return 0;
    case WM_MOUSELEAVE:
      OnMouseLeave();
      return 0;
    case WM_LBUTTONDOWN:
      OnLeftDown(GET_X_LPARAM(lParam) - margin_, GET_Y_LPARAM(lParam) - margin_);
      return 0;
    case WM_LBUTTONDBLCLK:
      OnLeftDown(GET_X_LPARAM(lParam) - margin_, GET_Y_LPARAM(lParam) - margin_);
      return 0;
    case WM_RBUTTONDOWN: {
      const int x = GET_X_LPARAM(lParam) - margin_;
      const int y = GET_Y_LPARAM(lParam) - margin_;
      Hit* hit = HitAt(x, y);
      if (open_ && panel_ == Panel::Tray && hit && hit->kind == HitKind::TrayIcon) {
        pressedKind_ = HitKind::TrayIcon;
        pressedIndex_ = hit->index;
        Repaint();
      } else {
        Close(true);
      }
      return 0;
    }
    case WM_RBUTTONUP: {
      const int x = GET_X_LPARAM(lParam) - margin_;
      const int y = GET_Y_LPARAM(lParam) - margin_;
      Hit* hit = HitAt(x, y);
      const bool overTray = open_ && panel_ == Panel::Tray && hit &&
                            hit->kind == HitKind::TrayIcon;
      if (overTray && pressedKind_ == HitKind::TrayIcon &&
          pressedIndex_ == hit->index) {
        pressedKind_ = HitKind::None;
        pressedIndex_ = -1;
        ActivateTrayItem(hit->index, true);
      } else if (pressedKind_ != HitKind::None) {
        pressedKind_ = HitKind::None;
        pressedIndex_ = -1;
        Repaint();
      }
      return 0;
    }
    case WM_LBUTTONUP:
      OnLeftUp(GET_X_LPARAM(lParam) - margin_, GET_Y_LPARAM(lParam) - margin_);
      return 0;
    case WM_MOUSEWHEEL: {
      const short wheelDelta = GET_WHEEL_DELTA_WPARAM(wParam);
      POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ScreenToClient(hwnd_, &point);
      OnMouseWheel(wheelDelta, point.x - margin_, point.y - margin_);
      return 0;
    }
    case WM_KEYDOWN:
      OnKeyDown(wParam);
      return 0;
    case WM_CHAR:
      OnChar((wchar_t)wParam);
      return 0;
    case WM_TIMER:
      if (wParam == 1 && panel_ == Panel::Spotlight) {
        caretOn_ = !caretOn_;
        Repaint();
      }
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lParam) == HTCLIENT) {
        POINT point;
        GetCursorPos(&point);
        ScreenToClient(hwnd_, &point);
        Hit* hit = HitAt(point.x - margin_, point.y - margin_);
        SetCursor(LoadCursorW(nullptr, hit && IsInteractive(hit->kind) ? IDC_HAND
                                                                       : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_DESTROY:
      hwnd_ = nullptr;
      open_ = false;
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd_, message, wParam, lParam);
}

}  // namespace wb
