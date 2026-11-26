#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace wb {

constexpr wchar_t kAppName[] = L"ZanBar";
constexpr wchar_t kAppVersion[] = L"1.1.0";
constexpr wchar_t kBarClass[] = L"ZanBar.MenuBar";
constexpr wchar_t kOverlayClass[] = L"ZanBar.Overlay";
constexpr wchar_t kInstanceMutex[] = L"Local\\ZanBar.MenuBar.SingleInstance";

constexpr UINT WM_WB_FOREGROUND = WM_APP + 1;
constexpr UINT WM_WB_EXEC = WM_APP + 2;
constexpr UINT WM_WB_APPS_READY = WM_APP + 3;
constexpr UINT WM_WB_TRAY_READY = WM_APP + 4;
constexpr UINT WM_WB_AUTOCLOSE = WM_APP + 5;
constexpr UINT WM_WB_REFRESH_TRAY = WM_APP + 6;
constexpr UINT WM_WB_SHOW_SPOTLIGHT = WM_APP + 7;
constexpr UINT WM_WB_APPBAR = WM_APP + 8;
constexpr UINT WM_WB_TRAY_COMMAND = WM_APP + 9;
constexpr UINT WM_WB_SHOW = WM_APP + 10;
constexpr UINT WM_WB_NOTIFY = WM_APP + 11;

enum class Cmd {
  None,
  Shortcut,
  About,
  Settings,
  AppStore,
  TaskManager,
  LockScreen,
  Sleep,
  Restart,
  ShutDown,
  LogOut,
  Quit,
  FileNew,
  FileOpen,
  FileSave,
  FileClose,
  EditUndo,
  EditRedo,
  EditCut,
  EditCopy,
  EditPaste,
  EditSelectAll,
  ViewFullScreen,
  AlwaysOnTop,
  Minimize,
  Zoom,
  ActivateWindowCommand,
  CloseWindow,
  RestartExplorer,
  AppInformation,
  CenterWindow,
  ZanBarSettings,
  SnapLeft,
  SnapRight,
  HelpWindows,
};

// Base logical (96 DPI) metrics.
constexpr float kBarHeight = 30.0f;
constexpr float kMenuHeight = 28.0f;
constexpr float kMenuRadius = 9.0f;
constexpr float kPanelRadius = 13.0f;
constexpr float kOverlayMargin = 18.0f;
constexpr float kAccentBlueR = 0.04f;
constexpr float kAccentBlueG = 0.52f;
constexpr float kAccentBlueB = 1.00f;

inline Gdiplus::Color Argb(BYTE a, BYTE r, BYTE g, BYTE b) {
  return Gdiplus::Color(a, r, g, b);
}
inline Gdiplus::Color WithAlpha(Gdiplus::Color c, BYTE a) {
  return Gdiplus::Color(a, c.GetR(), c.GetG(), c.GetB());
}

struct Theme {
  bool dark = true;
  Gdiplus::Color barTop{240, 24, 24, 27};
  Gdiplus::Color barBottom{238, 18, 18, 20};
  Gdiplus::Color barBorder{28, 255, 255, 255};
  Gdiplus::Color text{255, 238, 238, 241};
  Gdiplus::Color textDim{185, 158, 158, 165};
  Gdiplus::Color textFaint{120, 158, 158, 165};
  Gdiplus::Color hover{30, 255, 255, 255};
  Gdiplus::Color pressed{52, 255, 255, 255};
  Gdiplus::Color panel{250, 42, 42, 45};
  Gdiplus::Color panelAlt{255, 55, 55, 59};
  Gdiplus::Color panelBorder{34, 255, 255, 255};
  Gdiplus::Color separator{32, 255, 255, 255};
  Gdiplus::Color control{28, 255, 255, 255};
  Gdiplus::Color controlHover{44, 255, 255, 255};
  Gdiplus::Color accent{255, 10, 132, 255};
  Gdiplus::Color accentText{255, 255, 255, 255};
  Gdiplus::Color warning{255, 255, 179, 64};
  Gdiplus::Color warningText{255, 40, 24, 0};
  Gdiplus::Color shadow{90, 0, 0, 0};
  Gdiplus::Color icon{255, 240, 240, 244};
};

Theme LoadTheme();
bool SystemUsesDarkMode();
void ApplyThemeToUi(Theme& theme);

struct Ui {
  float scale = 1.0f;
  int dpi = 96;
  Theme theme;

  std::unique_ptr<Gdiplus::FontFamily> family;
  std::unique_ptr<Gdiplus::FontFamily> iconFamily;
  std::unique_ptr<Gdiplus::Font> font;
  std::unique_ptr<Gdiplus::Font> fontBold;
  std::unique_ptr<Gdiplus::Font> fontSmall;
  std::unique_ptr<Gdiplus::Font> fontSmallBold;
  std::unique_ptr<Gdiplus::Font> fontTiny;
  std::unique_ptr<Gdiplus::Font> fontMono;
  std::unique_ptr<Gdiplus::Font> fontIcon;
  std::unique_ptr<Gdiplus::Font> fontIconBig;
  std::unique_ptr<Gdiplus::Font> fontLarge;
  std::unique_ptr<Gdiplus::Font> fontLargeBold;
  std::unique_ptr<Gdiplus::Font> fontSearch;

  Ui();
  void SetDpi(int newDpi);
  void RefreshFonts();
  int Px(float v) const { return (int)std::lround(v * scale); }
  float Sp(float v) const { return v * scale; }
};

// A 32-bit premultiplied layered surface backed by a DIB section.
struct Surface {
  int w = 0;
  int h = 0;
  HBITMAP bitmap = nullptr;
  HDC dc = nullptr;
  void* bits = nullptr;
  HGDIOBJ oldObject = nullptr;
  std::unique_ptr<Gdiplus::Bitmap> target;
  std::unique_ptr<Gdiplus::Graphics> graphics;

  Surface() = default;
  Surface(const Surface&) = delete;
  Surface& operator=(const Surface&) = delete;
  Surface(Surface&& other) noexcept;
  Surface& operator=(Surface&& other) noexcept;
  ~Surface();

  void Resize(int width, int height);
  Gdiplus::Graphics& Begin();
  void End();
  void Present(HWND hwnd, int x, int y, BYTE opacity = 255);
};

float TextWidth(Gdiplus::Graphics& g, Gdiplus::Font& font, const std::wstring& text);
void DrawTextLine(Gdiplus::Graphics& g, const std::wstring& text, Gdiplus::Font& font,
                  Gdiplus::Color color, const Gdiplus::RectF& box,
                  Gdiplus::StringAlignment align = Gdiplus::StringAlignmentNear,
                  bool ellipsis = false);
void DrawTextLineWrapped(Gdiplus::Graphics& g, const std::wstring& text, Gdiplus::Font& font,
                         Gdiplus::Color color, const Gdiplus::RectF& box,
                         Gdiplus::StringAlignment align = Gdiplus::StringAlignmentNear);
void DrawRoundRect(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius,
                   Gdiplus::Color fill);
void DrawRoundRectOutline(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius,
                          Gdiplus::Color color, float width = 1.0f);
void DrawPanelShadow(Gdiplus::Graphics& g, const Gdiplus::RectF& panel, float radius,
                     float margin);
void DrawGlyph(Gdiplus::Graphics& g, wchar_t glyph, Gdiplus::Font& iconFont,
               const Gdiplus::RectF& box, Gdiplus::Color color);
void DrawLogo(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color);
void DrawControlCenterIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box,
                           Gdiplus::Color color);
void DrawBluetoothIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box,
                       Gdiplus::Color color);
void DrawAppearanceIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box,
                        Gdiplus::Color foreground, Gdiplus::Color background,
                        bool dark);
void DrawSearchIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color);
void DrawChevron(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color,
                 bool up);
void DrawCheck(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color);

std::wstring Trim(const std::wstring& s);
std::wstring CollapseWhitespace(const std::wstring& s);
std::wstring ToLower(const std::wstring& s);
std::wstring HotkeyText(unsigned modifiers, unsigned virtualKey);
std::wstring Ellipsize(Gdiplus::Graphics& g, Gdiplus::Font& font, std::wstring s, float maxWidth);
std::wstring FormatHResult(HRESULT hr);

struct DateParts {
  int year = 1970;
  int month = 1;  // 1-12
  int day = 1;    // 1-31
};

DateParts LocalToday();
bool IsLeapYear(int year);
int DaysInMonth(int year, int month);
int DayOfWeek(int year, int month, int day);  // 0 = Sunday
std::wstring MonthName(int month);
std::wstring WeekdayShort(int weekday);
std::wstring FormatLongDate(const DateParts& date);

bool ActivateWindow(HWND hwnd);
void SendShortcut(HWND target, WORD virtualKey, bool ctrl = true, bool shift = false,
                  bool alt = false);
bool IsTopmost(HWND hwnd);
void ToggleTopmost(HWND hwnd);
bool IsFullscreenWindow(HWND hwnd);
void CenterWindowOnMonitor(HWND hwnd);
void SnapWindow(HWND hwnd, int side);  // -1 left, +1 right
std::wstring ReadClipboardText();
void SetClipboardText(const std::wstring& text);

bool IsOurWindow(HWND hwnd);
bool IsValidTarget(HWND hwnd);
RECT PrimaryMonitorRect();
RECT WorkAreaRect();
std::vector<RECT> AllMonitorRects();
RECT MonitorRectForPoint(POINT point);
RECT WorkAreaForPoint(POINT point);
RECT WorkAreaForRect(const RECT& rect);
RECT MonitorRectForMonitor(HMONITOR monitor);
RECT WorkAreaForMonitor(HMONITOR monitor);
int DpiForMonitor(HMONITOR monitor);
int DpiForPoint(POINT point);
HMONITOR MonitorForPoint(POINT point);

std::wstring ExeDirectory();
std::wstring ExePath();

}  // namespace wb
