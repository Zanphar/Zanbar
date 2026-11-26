#include "common.h"

#include <shellapi.h>
#include <shellscalingapi.h>
#include <shlwapi.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>

namespace wb {
namespace {

std::unique_ptr<Gdiplus::FontFamily> PickFamily(std::initializer_list<const wchar_t*> names,
                                                const wchar_t* fallback) {
  for (const wchar_t* name : names) {
    auto family = std::make_unique<Gdiplus::FontFamily>(name);
    if (family->IsAvailable()) return family;
  }
  return std::make_unique<Gdiplus::FontFamily>(fallback);
}

DWORD ReadDword(const wchar_t* subkey, const wchar_t* value, DWORD defaultValue) {
  DWORD data = defaultValue;
  DWORD size = sizeof(data);
  RegGetValueW(HKEY_CURRENT_USER, subkey, value, RRF_RT_REG_DWORD, nullptr, &data, &size);
  return data;
}

const wchar_t* kMonths[] = {L"January", L"February", L"March",     L"April",
                            L"May",     L"June",     L"July",      L"August",
                            L"September", L"October", L"November", L"December"};
const wchar_t* kWeekdays[] = {L"Sunday",  L"Monday", L"Tuesday", L"Wednesday",
                              L"Thursday", L"Friday", L"Saturday"};

}  // namespace

Ui::Ui() {
  family = PickFamily({L"Segoe UI Variable Text", L"Segoe UI"}, L"Segoe UI");
  iconFamily = PickFamily({L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}, L"Segoe UI Symbol");
  RefreshFonts();
}

void Ui::SetDpi(int newDpi) {
  newDpi = std::clamp(newDpi, 72, 432);
  if (newDpi == dpi && font) return;
  dpi = newDpi;
  scale = dpi / 96.0f;
  RefreshFonts();
}

void Ui::RefreshFonts() {
  auto make = [&](Gdiplus::FontFamily* familyPtr, float px, int style) {
    return std::make_unique<Gdiplus::Font>(familyPtr, px, style, Gdiplus::UnitPixel);
  };
  font = make(family.get(), 13.2f * scale, Gdiplus::FontStyleRegular);
  fontBold = make(family.get(), 13.2f * scale, Gdiplus::FontStyleBold);
  fontSmall = make(family.get(), 11.3f * scale, Gdiplus::FontStyleRegular);
  fontSmallBold = make(family.get(), 11.3f * scale, Gdiplus::FontStyleBold);
  fontTiny = make(family.get(), 10.2f * scale, Gdiplus::FontStyleRegular);
  fontMono = make(family.get(), 11.8f * scale, Gdiplus::FontStyleRegular);
  fontIcon = make(iconFamily.get(), 14.0f * scale, Gdiplus::FontStyleRegular);
  fontIconBig = make(iconFamily.get(), 21.0f * scale, Gdiplus::FontStyleRegular);
  fontLarge = make(family.get(), 18.0f * scale, Gdiplus::FontStyleRegular);
  fontLargeBold = make(family.get(), 18.0f * scale, Gdiplus::FontStyleBold);
  fontSearch = make(family.get(), 17.0f * scale, Gdiplus::FontStyleRegular);
}

Surface::Surface(Surface&& other) noexcept
    : w(other.w),
      h(other.h),
      bitmap(other.bitmap),
      dc(other.dc),
      bits(other.bits),
      oldObject(other.oldObject),
      target(std::move(other.target)),
      graphics(std::move(other.graphics)) {
  other.w = 0;
  other.h = 0;
  other.bitmap = nullptr;
  other.dc = nullptr;
  other.bits = nullptr;
  other.oldObject = nullptr;
}

Surface& Surface::operator=(Surface&& other) noexcept {
  if (this == &other) return *this;
  if (graphics) graphics.reset();
  if (target) target.reset();
  if (dc) {
    if (oldObject) SelectObject(dc, oldObject);
    DeleteDC(dc);
  }
  if (bitmap) DeleteObject(bitmap);
  w = other.w;
  h = other.h;
  bitmap = other.bitmap;
  dc = other.dc;
  bits = other.bits;
  oldObject = other.oldObject;
  target = std::move(other.target);
  graphics = std::move(other.graphics);
  other.w = 0;
  other.h = 0;
  other.bitmap = nullptr;
  other.dc = nullptr;
  other.bits = nullptr;
  other.oldObject = nullptr;
  return *this;
}

Surface::~Surface() {
  if (graphics) graphics.reset();
  if (target) target.reset();
  if (dc) {
    if (oldObject) SelectObject(dc, oldObject);
    DeleteDC(dc);
  }
  if (bitmap) DeleteObject(bitmap);
}

void Surface::Resize(int width, int height) {
  width = std::max(1, width);
  height = std::max(1, height);
  if (width == w && height == h && bitmap) return;
  graphics.reset();
  target.reset();
  if (dc) {
    if (oldObject) SelectObject(dc, oldObject);
    DeleteDC(dc);
    dc = nullptr;
    oldObject = nullptr;
  }
  if (bitmap) {
    DeleteObject(bitmap);
    bitmap = nullptr;
  }
  w = width;
  h = height;
  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = w;
  bmi.bmiHeader.biHeight = -h;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* pixels = nullptr;
  bitmap = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &pixels, nullptr, 0);
  bits = pixels;
  dc = CreateCompatibleDC(nullptr);
  if (bitmap && dc) oldObject = SelectObject(dc, bitmap);
}

Gdiplus::Graphics& Surface::Begin() {
  End();
  std::memset(bits, 0, (size_t)w * h * 4);
  target = std::make_unique<Gdiplus::Bitmap>(w, h, w * 4, PixelFormat32bppARGB, (BYTE*)bits);
  graphics = std::make_unique<Gdiplus::Graphics>(target.get());
  graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  graphics->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
  graphics->SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
  graphics->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
  return *graphics;
}

void Surface::End() {
  graphics.reset();
  target.reset();
}

void Surface::Present(HWND hwnd, int x, int y, BYTE opacity) {
  End();
  if (!bitmap || !bits) return;

  // GDI+ writes straight ARGB; layered windows want premultiplied BGRA.
  auto* pixels = static_cast<uint8_t*>(bits);
  const size_t count = (size_t)w * h;
  for (size_t i = 0; i < count; ++i) {
    uint8_t* p = pixels + i * 4;
    const uint8_t a = p[3];
    if (a == 255) continue;
    if (a == 0) {
      *reinterpret_cast<uint32_t*>(p) = 0;
      continue;
    }
    p[0] = (uint8_t)((p[0] * a + 127) / 255);
    p[1] = (uint8_t)((p[1] * a + 127) / 255);
    p[2] = (uint8_t)((p[2] * a + 127) / 255);
  }

  HDC screenDc = GetDC(nullptr);
  POINT dst{x, y};
  POINT src{0, 0};
  SIZE size{w, h};
  BLENDFUNCTION blend{};
  blend.BlendOp = AC_SRC_OVER;
  blend.SourceConstantAlpha = opacity;
  blend.AlphaFormat = AC_SRC_ALPHA;
  UpdateLayeredWindow(hwnd, screenDc, &dst, &size, dc, &src, 0, &blend, ULW_ALPHA);
  ReleaseDC(nullptr, screenDc);
}

float TextWidth(Gdiplus::Graphics& g, Gdiplus::Font& f, const std::wstring& text) {
  if (text.empty()) return 0.0f;
  Gdiplus::RectF bounds;
  g.MeasureString(text.c_str(), (INT)text.size(), &f, Gdiplus::PointF(0, 0), &bounds);
  return bounds.Width;
}

void DrawTextLine(Gdiplus::Graphics& g, const std::wstring& text, Gdiplus::Font& f,
                  Gdiplus::Color color, const Gdiplus::RectF& box,
                  Gdiplus::StringAlignment align, bool ellipsis) {
  Gdiplus::StringFormat format;
  format.SetAlignment(align);
  format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
  format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap |
                        Gdiplus::StringFormatFlagsNoClip);
  if (ellipsis) format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
  Gdiplus::SolidBrush brush(color);
  g.DrawString(text.c_str(), (INT)text.size(), &f, box, &format, &brush);
}

void DrawTextLineWrapped(Gdiplus::Graphics& g, const std::wstring& text, Gdiplus::Font& f,
                         Gdiplus::Color color, const Gdiplus::RectF& box,
                         Gdiplus::StringAlignment align) {
  Gdiplus::StringFormat format;
  format.SetAlignment(align);
  format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
  format.SetTrimming(Gdiplus::StringTrimmingWord);
  Gdiplus::SolidBrush brush(color);
  g.DrawString(text.c_str(), (INT)text.size(), &f, box, &format, &brush);
}

void DrawRoundRect(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius,
                   Gdiplus::Color fill) {
  if (r.Width <= 0 || r.Height <= 0) return;
  Gdiplus::GraphicsPath path;
  const float d = std::min(radius * 2.0f, std::min(r.Width, r.Height));
  path.AddArc(r.X, r.Y, d, d, 180, 90);
  path.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
  path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
  path.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
  path.CloseFigure();
  Gdiplus::SolidBrush brush(fill);
  g.FillPath(&brush, &path);
}

void DrawRoundRectOutline(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius,
                          Gdiplus::Color color, float width) {
  if (r.Width <= 0 || r.Height <= 0) return;
  Gdiplus::GraphicsPath path;
  const float d = std::min(radius * 2.0f, std::min(r.Width, r.Height));
  path.AddArc(r.X, r.Y, d, d, 180, 90);
  path.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
  path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
  path.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
  path.CloseFigure();
  Gdiplus::Pen pen(color, width);
  g.DrawPath(&pen, &path);
}

void DrawPanelShadow(Gdiplus::Graphics& g, const Gdiplus::RectF& panel, float radius,
                     float margin) {
  const int layers = 14;
  for (int i = 0; i < layers; ++i) {
    const float spread = margin * (1.0f - (float)i / layers) * 0.75f;
    const int alpha = 4 + i / 2;
    Gdiplus::RectF r(panel.X - spread, panel.Y - spread + margin * 0.22f,
                     panel.Width + spread * 2, panel.Height + spread * 2);
    DrawRoundRect(g, r, radius + spread * 0.7f, Gdiplus::Color(alpha, 0, 0, 0));
  }
}

void DrawGlyph(Gdiplus::Graphics& g, wchar_t glyph, Gdiplus::Font& iconFont,
               const Gdiplus::RectF& box, Gdiplus::Color color) {
  Gdiplus::StringFormat format;
  format.SetAlignment(Gdiplus::StringAlignmentCenter);
  format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
  format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
  Gdiplus::SolidBrush brush(color);
  wchar_t text[2] = {glyph, 0};
  g.DrawString(text, 1, &iconFont, Gdiplus::RectF(box.X, box.Y, box.Width, box.Height),
               &format, &brush);
}

void DrawLogo(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color) {
  const float w = box.Width;
  const float h = box.Height;
  const auto x = [&](float t) { return box.X + w * t; };
  const auto y = [&](float t) { return box.Y + h * t; };

  // A bold Z monogram: the horizontal strokes read as menu bars and the
  // diagonal ties them into the ZanBar mark. Rounded caps keep it solid and
  // legible down to the 16 px menu-bar size.
  Gdiplus::Pen pen(color, std::max(1.5f, std::min(w, h) * 0.17f));
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  pen.SetLineJoin(Gdiplus::LineJoinRound);
  g.DrawLine(&pen, x(0.21f), y(0.22f), x(0.79f), y(0.22f));
  g.DrawLine(&pen, x(0.79f), y(0.22f), x(0.21f), y(0.78f));
  g.DrawLine(&pen, x(0.21f), y(0.78f), x(0.79f), y(0.78f));
}

void DrawControlCenterIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box,
                           Gdiplus::Color color) {
  const float w = box.Width * 0.74f;
  const float h = box.Height * 0.20f;
  const float x = box.X + (box.Width - w) * 0.5f;
  float y = box.Y + box.Height * 0.30f;
  Gdiplus::SolidBrush brush(color);
  Gdiplus::Pen pen(Gdiplus::Color(std::min(255, (int)color.GetA() * 8 / 10),
                                  color.GetR(), color.GetG(), color.GetB()),
                   std::max(1.0f, box.Width / 15.0f));
  const float knob = h * 0.7f;
  for (int row = 0; row < 2; ++row) {
    Gdiplus::RectF pill(x, y, w, h);
    DrawRoundRect(g, pill, h * 0.5f, Gdiplus::Color(80, color.GetR(), color.GetG(), color.GetB()));
    const bool right = row == 0;
    g.FillEllipse(&brush, right ? pill.GetRight() - knob - 1.5f : pill.X + 1.5f,
                  pill.Y + (h - knob) * 0.5f, knob, knob);
    y += h + box.Height * 0.17f;
  }
}

void DrawBluetoothIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box,
                       Gdiplus::Color color) {
  // Vector Bluetooth mark so the tile never depends on an icon font.
  Gdiplus::Pen pen(color, std::max(1.4f, box.Width / 10.0f));
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  pen.SetLineJoin(Gdiplus::LineJoinRound);
  const auto x = [&](float t) { return box.X + box.Width * t; };
  const auto y = [&](float t) { return box.Y + box.Height * t; };
  g.DrawLine(&pen, x(0.50f), y(0.06f), x(0.50f), y(0.94f));
  g.DrawLine(&pen, x(0.50f), y(0.26f), x(0.78f), y(0.42f));
  g.DrawLine(&pen, x(0.78f), y(0.42f), x(0.50f), y(0.58f));
  g.DrawLine(&pen, x(0.50f), y(0.58f), x(0.78f), y(0.74f));
  g.DrawLine(&pen, x(0.78f), y(0.74f), x(0.50f), y(0.90f));
  g.DrawLine(&pen, x(0.28f), y(0.36f), x(0.72f), y(0.64f));
  g.DrawLine(&pen, x(0.28f), y(0.64f), x(0.72f), y(0.36f));
}

void DrawAppearanceIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box,
                        Gdiplus::Color foreground, Gdiplus::Color background,
                        bool dark) {
  if (!dark) {
    // Sun: filled disc plus eight rays.
    const float cx = box.X + box.Width * 0.5f;
    const float cy = box.Y + box.Height * 0.5f;
    const float r = std::min(box.Width, box.Height) * 0.22f;
    Gdiplus::SolidBrush brush(foreground);
    g.FillEllipse(&brush, cx - r, cy - r, r * 2.0f, r * 2.0f);
    Gdiplus::Pen pen(foreground, std::max(1.2f, box.Width / 12.0f));
    pen.SetStartCap(Gdiplus::LineCapRound);
    const float inner = r + std::max(1.0f, box.Width * 0.06f);
    const float outer = r + box.Width * 0.20f;
    for (int i = 0; i < 8; ++i) {
      const float angle = (float)i * 3.14159265f / 4.0f;
      const float dx = std::cos(angle);
      const float dy = std::sin(angle);
      g.DrawLine(&pen, cx + dx * inner, cy + dy * inner, cx + dx * outer,
                 cy + dy * outer);
    }
    return;
  }
  // Crescent moon: filled disc with the tile background punched out.
  const float cx = box.X + box.Width * 0.5f;
  const float cy = box.Y + box.Height * 0.5f;
  const float r = std::min(box.Width, box.Height) * 0.36f;
  Gdiplus::SolidBrush fg(foreground);
  g.FillEllipse(&fg, cx - r, cy - r, r * 2.0f, r * 2.0f);
  Gdiplus::SolidBrush bg(background);
  const float cutR = r * 0.86f;
  g.FillEllipse(&bg, cx - cutR + r * 0.42f, cy - cutR - r * 0.22f, cutR * 2.0f,
                cutR * 2.0f);
}

void DrawSearchIcon(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color) {
  Gdiplus::Pen pen(color, std::max(1.2f, box.Width / 11.0f));
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  const float d = box.Width * 0.56f;
  Gdiplus::RectF circle(box.X + box.Width * 0.16f, box.Y + box.Height * 0.14f, d, d);
  g.DrawEllipse(&pen, circle);
  const float startX = circle.GetRight() - d * 0.12f;
  const float startY = circle.GetBottom() - d * 0.12f;
  g.DrawLine(&pen, startX, startY, box.X + box.Width * 0.86f, box.Y + box.Height * 0.86f);
}

void DrawChevron(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color,
                 bool up) {
  Gdiplus::Pen pen(color, std::max(1.1f, box.Width / 8.0f));
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  const float cx = box.X + box.Width * 0.5f;
  const float cy = box.Y + box.Height * 0.5f;
  const float w = box.Width * 0.20f;
  const float h = box.Height * 0.13f;
  if (up) {
    g.DrawLine(&pen, cx - w, cy + h, cx, cy - h);
    g.DrawLine(&pen, cx, cy - h, cx + w, cy + h);
  } else {
    g.DrawLine(&pen, cx - w, cy - h, cx, cy + h);
    g.DrawLine(&pen, cx, cy + h, cx + w, cy - h);
  }
}

void DrawCheck(Gdiplus::Graphics& g, const Gdiplus::RectF& box, Gdiplus::Color color) {
  Gdiplus::Pen pen(color, std::max(1.5f, box.Width / 8.0f));
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  g.DrawLine(&pen, box.X + box.Width * 0.18f, box.Y + box.Height * 0.52f,
             box.X + box.Width * 0.42f, box.Y + box.Height * 0.76f);
  g.DrawLine(&pen, box.X + box.Width * 0.42f, box.Y + box.Height * 0.76f,
             box.X + box.Width * 0.84f, box.Y + box.Height * 0.26f);
}

std::wstring Trim(const std::wstring& s) {
  size_t begin = 0;
  size_t end = s.size();
  while (begin < end && iswspace(s[begin])) ++begin;
  while (end > begin && iswspace(s[end - 1])) --end;
  return s.substr(begin, end - begin);
}

std::wstring CollapseWhitespace(const std::wstring& s) {
  std::wstring out;
  out.reserve(s.size());
  bool lastSpace = false;
  for (wchar_t c : s) {
    if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
    if (iswspace(c)) {
      if (!lastSpace && !out.empty()) out.push_back(L' ');
      lastSpace = true;
    } else {
      out.push_back(c);
      lastSpace = false;
    }
  }
  while (!out.empty() && out.back() == L' ') out.pop_back();
  return out;
}

std::wstring ToLower(const std::wstring& s) {
  std::wstring out = s;
  for (wchar_t& c : out) c = (wchar_t)towlower(c);
  return out;
}

std::wstring HotkeyText(unsigned modifiers, unsigned virtualKey) {
  std::wstring text;
  auto add = [&](const std::wstring& part) {
    if (part.empty()) return;
    if (!text.empty()) text += L"+";
    text += part;
  };
  if (modifiers & MOD_CONTROL) add(L"Ctrl");
  if (modifiers & MOD_ALT) add(L"Alt");
  if (modifiers & MOD_SHIFT) add(L"Shift");
  if (modifiers & MOD_WIN) add(L"Win");

  std::wstring key;
  if ((virtualKey >= 'A' && virtualKey <= 'Z') ||
      (virtualKey >= '0' && virtualKey <= '9')) {
    key.assign(1, (wchar_t)virtualKey);
  } else if (virtualKey >= VK_F1 && virtualKey <= VK_F24) {
    key = L"F" + std::to_wstring(virtualKey - VK_F1 + 1);
  } else {
    switch (virtualKey) {
      case VK_SPACE: key = L"Space"; break;
      case VK_TAB: key = L"Tab"; break;
      case VK_RETURN: key = L"Enter"; break;
      case VK_ESCAPE: key = L"Esc"; break;
      case VK_BACK: key = L"Backspace"; break;
      case VK_DELETE: key = L"Delete"; break;
      case VK_INSERT: key = L"Insert"; break;
      case VK_HOME: key = L"Home"; break;
      case VK_END: key = L"End"; break;
      case VK_PRIOR: key = L"PageUp"; break;
      case VK_NEXT: key = L"PageDown"; break;
      case VK_LEFT: key = L"Left"; break;
      case VK_RIGHT: key = L"Right"; break;
      case VK_UP: key = L"Up"; break;
      case VK_DOWN: key = L"Down"; break;
      default: {
        const UINT scan = MapVirtualKeyW(virtualKey, MAPVK_VK_TO_VSC);
        wchar_t name[64]{};
        if (scan && GetKeyNameTextW((LONG)(scan << 16), name, 64) > 0) {
          key = name;
        } else {
          wchar_t fallback[16]{};
          swprintf(fallback, 16, L"0x%02X", virtualKey & 0xFF);
          key = fallback;
        }
        break;
      }
    }
  }
  add(key);
  return text;
}

std::wstring Ellipsize(Gdiplus::Graphics& g, Gdiplus::Font& font, std::wstring s,
                       float maxWidth) {
  if (TextWidth(g, font, s) <= maxWidth) return s;
  const std::wstring dots = L"\u2026";
  while (!s.empty()) {
    s.pop_back();
    if (TextWidth(g, font, s + dots) <= maxWidth) return s + dots;
  }
  return dots;
}

std::wstring FormatHResult(HRESULT hr) {
  wchar_t buf[24];
  swprintf(buf, 24, L"0x%08lX", (unsigned long)hr);
  return buf;
}

Theme LoadTheme() {
  const wchar_t* personalize =
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
  DWORD light = ReadDword(personalize, L"SystemUsesLightTheme", 1);
  Theme t;
  t.dark = light == 0;
  if (t.dark) {
    t.barTop = Argb(242, 27, 27, 30);
    t.barBottom = Argb(238, 18, 18, 21);
    t.barBorder = Argb(26, 255, 255, 255);
    t.text = Argb(255, 240, 240, 244);
    t.textDim = Argb(190, 166, 166, 174);
    t.textFaint = Argb(125, 156, 156, 164);
    t.hover = Argb(28, 255, 255, 255);
    t.pressed = Argb(48, 255, 255, 255);
    t.panel = Argb(252, 41, 41, 44);
    t.panelAlt = Argb(255, 55, 55, 59);
    t.panelBorder = Argb(34, 255, 255, 255);
    t.separator = Argb(32, 255, 255, 255);
    t.control = Argb(26, 255, 255, 255);
    t.controlHover = Argb(42, 255, 255, 255);
    t.accent = Argb(255, 10, 132, 255);
    t.accentText = Argb(255, 255, 255, 255);
    t.warning = Argb(255, 255, 179, 64);
    t.warningText = Argb(255, 40, 24, 0);
    t.shadow = Argb(95, 0, 0, 0);
    t.icon = Argb(255, 240, 240, 244);
  } else {
    t.barTop = Argb(245, 252, 252, 253);
    t.barBottom = Argb(242, 242, 242, 246);
    t.barBorder = Argb(24, 0, 0, 0);
    t.text = Argb(255, 28, 28, 31);
    t.textDim = Argb(195, 95, 95, 102);
    t.textFaint = Argb(145, 118, 118, 124);
    t.hover = Argb(20, 0, 0, 0);
    t.pressed = Argb(30, 0, 0, 0);
    t.panel = Argb(252, 249, 249, 251);
    t.panelAlt = Argb(255, 236, 236, 241);
    t.panelBorder = Argb(26, 0, 0, 0);
    t.separator = Argb(26, 0, 0, 0);
    t.control = Argb(18, 0, 0, 0);
    t.controlHover = Argb(28, 0, 0, 0);
    t.accent = Argb(255, 0, 122, 255);
    t.accentText = Argb(255, 255, 255, 255);
    t.warning = Argb(255, 196, 106, 0);
    t.warningText = Argb(255, 255, 255, 255);
    t.shadow = Argb(80, 0, 0, 0);
    t.icon = Argb(255, 40, 40, 44);
  }
  return t;
}

bool SystemUsesDarkMode() { return LoadTheme().dark; }

void ApplyThemeToUi(Theme& theme) { theme = LoadTheme(); }

DateParts LocalToday() {
  SYSTEMTIME st{};
  GetLocalTime(&st);
  return DateParts{st.wYear, st.wMonth, st.wDay};
}

bool IsLeapYear(int year) {
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int DaysInMonth(int year, int month) {
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 30;
  if (month == 2 && IsLeapYear(year)) return 29;
  return kDays[month - 1];
}

int DayOfWeek(int year, int month, int day) {
  static const int kOffsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (month < 3) --year;
  int value = (year + year / 4 - year / 100 + year / 400 + kOffsets[month - 1] + day) % 7;
  if (value < 0) value += 7;
  return value;
}

std::wstring MonthName(int month) {
  if (month < 1 || month > 12) month = 1;
  return kMonths[month - 1];
}

std::wstring WeekdayShort(int weekday) {
  if (weekday < 0 || weekday > 6) weekday = 0;
  std::wstring full = kWeekdays[weekday];
  return full.substr(0, std::min<size_t>(3, full.size()));
}

std::wstring FormatLongDate(const DateParts& date) {
  return std::wstring(kWeekdays[DayOfWeek(date.year, date.month, date.day)]) + L", " +
         std::to_wstring(date.day) + L" " + MonthName(date.month) + L" " +
         std::to_wstring(date.year);
}

bool ActivateWindow(HWND hwnd) {
  if (!IsWindow(hwnd)) return false;
  if (GetForegroundWindow() == hwnd) return true;
  if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
  const DWORD thisThread = GetCurrentThreadId();
  HWND foreground = GetForegroundWindow();
  const DWORD foregroundThread =
      foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
  const DWORD targetThread = GetWindowThreadProcessId(hwnd, nullptr);
  const bool attachForeground =
      foregroundThread && foregroundThread != thisThread &&
      AttachThreadInput(thisThread, foregroundThread, TRUE);
  const bool attachTarget = targetThread && targetThread != thisThread &&
                            targetThread != foregroundThread &&
                            AttachThreadInput(thisThread, targetThread, TRUE);
  BringWindowToTop(hwnd);
  SetForegroundWindow(hwnd);
  if (attachTarget) AttachThreadInput(thisThread, targetThread, FALSE);
  if (attachForeground) AttachThreadInput(thisThread, foregroundThread, FALSE);
  return GetForegroundWindow() == hwnd;
}

void SendShortcut(HWND target, WORD virtualKey, bool ctrl, bool shift, bool alt) {
  if (!ActivateWindow(target)) return;
  Sleep(20);
  INPUT inputs[8] = {};
  int count = 0;
  auto add = [&](WORD key, bool up) {
    inputs[count].type = INPUT_KEYBOARD;
    inputs[count].ki.wVk = key;
    if (up) inputs[count].ki.dwFlags = KEYEVENTF_KEYUP;
    ++count;
  };
  if (ctrl) add(VK_CONTROL, false);
  if (shift) add(VK_SHIFT, false);
  if (alt) add(VK_MENU, false);
  add(virtualKey, false);
  add(virtualKey, true);
  if (alt) add(VK_MENU, true);
  if (shift) add(VK_SHIFT, true);
  if (ctrl) add(VK_CONTROL, true);
  SendInput((UINT)count, inputs, sizeof(INPUT));
}


bool IsTopmost(HWND hwnd) {
  return hwnd && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
}

void ToggleTopmost(HWND hwnd) {
  if (!IsWindow(hwnd)) return;
  SetWindowPos(hwnd, IsTopmost(hwnd) ? HWND_NOTOPMOST : HWND_TOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool IsFullscreenWindow(HWND hwnd) {
  if (!IsWindow(hwnd) || IsIconic(hwnd)) return false;
  // The desktop and wallpaper windows span the entire virtual screen, so they
  // look like a fullscreen window covering every display. Hiding the menu bar
  // for them leaves the desktop with no bar at all.
  if (hwnd == GetShellWindow()) return false;
  wchar_t className[64]{};
  if (GetClassNameW(hwnd, className, 64) > 0 &&
      (wcscmp(className, L"Progman") == 0 || wcscmp(className, L"WorkerW") == 0))
    return false;
  RECT windowRect{};
  if (!GetWindowRect(hwnd, &windowRect)) return false;
  HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info{sizeof(info)};
  if (!GetMonitorInfoW(monitor, &info)) return false;
  const RECT& monitorRect = info.rcMonitor;
  // F11-style fullscreen covers the whole monitor, including the taskbar area.
  // A merely maximized window only covers the work area, so exclude those.
  const int tolerance = 2;
  const bool covers = windowRect.left <= monitorRect.left + tolerance &&
                      windowRect.top <= monitorRect.top + tolerance &&
                      windowRect.right >= monitorRect.right - tolerance &&
                      windowRect.bottom >= monitorRect.bottom - tolerance;
  if (!covers || IsZoomed(hwnd)) return false;
  const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  // Fullscreen apps typically drop the caption or go popup/borderless.
  return (style & WS_CAPTION) != WS_CAPTION || (style & WS_POPUP) != 0;
}

void CenterWindowOnMonitor(HWND hwnd) {
  if (!IsWindow(hwnd)) return;
  HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info{sizeof(info)};
  if (!GetMonitorInfoW(monitor, &info)) return;
  RECT rect;
  GetWindowRect(hwnd, &rect);
  RECT work = info.rcWork;
  int width = std::min<int>(rect.right - rect.left, work.right - work.left - 40);
  int height = std::min<int>(rect.bottom - rect.top, work.bottom - work.top - 40);
  int x = work.left + (work.right - work.left - width) / 2;
  int y = work.top + (work.bottom - work.top - height) / 2;
  if (IsZoomed(hwnd)) ShowWindow(hwnd, SW_RESTORE);
  SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

void SnapWindow(HWND hwnd, int side) {
  if (!IsWindow(hwnd)) return;
  HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info{sizeof(info)};
  if (!GetMonitorInfoW(monitor, &info)) return;
  if (IsZoomed(hwnd)) ShowWindow(hwnd, SW_RESTORE);
  RECT work = info.rcWork;
  int width = (work.right - work.left) / 2;
  int x = side < 0 ? work.left : work.left + width;
  SetWindowPos(hwnd, nullptr, x, work.top, width, work.bottom - work.top,
               SWP_NOZORDER | SWP_NOACTIVATE);
}

std::wstring ReadClipboardText() {
  std::wstring result;
  for (int attempt = 0; attempt < 4; ++attempt) {
    if (OpenClipboard(nullptr)) {
      if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (auto* text = static_cast<wchar_t*>(GlobalLock(data))) {
          result = text;
          GlobalUnlock(data);
        }
      }
      CloseClipboard();
      break;
    }
    Sleep(15);
  }
  return result;
}

void SetClipboardText(const std::wstring& text) {
  if (!OpenClipboard(nullptr)) return;
  EmptyClipboard();
  const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
  if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
    if (void* dest = GlobalLock(memory)) {
      std::memcpy(dest, text.c_str(), bytes);
      GlobalUnlock(memory);
      SetClipboardData(CF_UNICODETEXT, memory);
    } else {
      GlobalFree(memory);
    }
  }
  CloseClipboard();
}

bool IsOurWindow(HWND hwnd) {
  if (!IsWindow(hwnd)) return false;
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  return pid == GetCurrentProcessId();
}

bool IsValidTarget(HWND hwnd) { return hwnd && IsWindow(hwnd) && !IsOurWindow(hwnd); }

RECT PrimaryMonitorRect() {
  POINT origin{0, 0};
  HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO info{sizeof(info)};
  if (monitor && GetMonitorInfoW(monitor, &info)) return info.rcMonitor;
  return RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
}

RECT WorkAreaRect() {
  POINT origin{0, 0};
  HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO info{sizeof(info)};
  if (monitor && GetMonitorInfoW(monitor, &info)) return info.rcWork;
  RECT work;
  if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) return work;
  return PrimaryMonitorRect();
}

namespace {
BOOL CALLBACK CollectMonitorRect(HMONITOR monitor, HDC, LPRECT rect, LPARAM context) {
  auto* out = reinterpret_cast<std::vector<RECT>*>(context);
  if (out && rect) out->push_back(*rect);
  (void)monitor;
  return TRUE;
}
}  // namespace

std::vector<RECT> AllMonitorRects() {
  std::vector<RECT> rects;
  EnumDisplayMonitors(nullptr, nullptr, CollectMonitorRect, reinterpret_cast<LPARAM>(&rects));
  if (rects.empty()) rects.push_back(PrimaryMonitorRect());
  return rects;
}

RECT MonitorRectForMonitor(HMONITOR monitor) {
  MONITORINFO info{sizeof(info)};
  if (monitor && GetMonitorInfoW(monitor, &info)) return info.rcMonitor;
  return PrimaryMonitorRect();
}

int DpiForMonitor(HMONITOR monitor) {
  if (monitor) {
    UINT x = 0;
    UINT y = 0;
    if (SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y)) && x > 0)
      return (int)x;
  }
  return (int)GetDpiForSystem();
}

int DpiForPoint(POINT point) { return DpiForMonitor(MonitorForPoint(point)); }

RECT WorkAreaForMonitor(HMONITOR monitor) {
  MONITORINFO info{sizeof(info)};
  if (monitor && GetMonitorInfoW(monitor, &info)) return info.rcWork;
  return WorkAreaRect();
}

HMONITOR MonitorForPoint(POINT point) {
  HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
  if (monitor) return monitor;
  return MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
}

RECT MonitorRectForPoint(POINT point) {
  return MonitorRectForMonitor(MonitorForPoint(point));
}

RECT WorkAreaForPoint(POINT point) {
  return WorkAreaForMonitor(MonitorForPoint(point));
}

RECT WorkAreaForRect(const RECT& rect) {
  POINT center{(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
  return WorkAreaForPoint(center);
}

std::wstring ExePath() {
  wchar_t buffer[MAX_PATH * 2]{};
  GetModuleFileNameW(nullptr, buffer, (DWORD)std::size(buffer));
  return buffer;
}

std::wstring ExeDirectory() {
  std::wstring path = ExePath();
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? path : path.substr(0, slash);
}

}  // namespace wb
