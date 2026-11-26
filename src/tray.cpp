#include "tray.h"

#include <algorithm>
#include <cstring>

namespace wb {
namespace {

std::wstring BstrToString(BSTR value) {
  std::wstring result = value ? value : L"";
  if (value) SysFreeString(value);
  return result;
}

std::shared_ptr<Gdiplus::Bitmap> CaptureIcon(const RECT& source) {
  const int width = source.right - source.left;
  const int height = source.bottom - source.top;
  if (width <= 0 || height <= 0 || width > 64 || height > 64) return nullptr;

  HDC screen = GetDC(nullptr);
  if (!screen) return nullptr;
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* raw = nullptr;
  HBITMAP bitmap =
      CreateDIBSection(screen, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
  HDC memory = CreateCompatibleDC(screen);
  if (!bitmap || !memory || !raw) {
    if (memory) DeleteDC(memory);
    if (bitmap) DeleteObject(bitmap);
    ReleaseDC(nullptr, screen);
    return nullptr;
  }
  HGDIOBJ old = SelectObject(memory, bitmap);
  const BOOL copied =
      BitBlt(memory, 0, 0, width, height, screen, source.left, source.top,
             SRCCOPY | CAPTUREBLT);
  SelectObject(memory, old);
  DeleteDC(memory);
  ReleaseDC(nullptr, screen);
  if (!copied) {
    DeleteObject(bitmap);
    return nullptr;
  }

  auto* pixels = static_cast<uint8_t*>(raw);
  struct Corner {
    int x;
    int y;
  } corners[] = {{0, 0}, {width - 1, 0}, {0, height - 1}, {width - 1, height - 1}};
  int bgB = 0, bgG = 0, bgR = 0;
  int minB = 255, minG = 255, minR = 255;
  int maxB = 0, maxG = 0, maxR = 0;
  for (const Corner& corner : corners) {
    const uint8_t* p = pixels + ((size_t)corner.y * width + corner.x) * 4;
    bgB += p[0];
    bgG += p[1];
    bgR += p[2];
    minB = std::min<int>(minB, p[0]);
    maxB = std::max<int>(maxB, p[0]);
    minG = std::min<int>(minG, p[1]);
    maxG = std::max<int>(maxG, p[1]);
    minR = std::min<int>(minR, p[2]);
    maxR = std::max<int>(maxR, p[2]);
  }
  bgB /= 4;
  bgG /= 4;
  bgR /= 4;
  const bool uniformBackground =
      (maxB - minB) + (maxG - minG) + (maxR - minR) <= 36;
  for (int i = 0; i < width * height; ++i) {
    uint8_t* p = pixels + i * 4;
    if (!uniformBackground) {
      p[3] = 255;
      continue;
    }
    const int delta = std::max({std::abs((int)p[0] - bgB), std::abs((int)p[1] - bgG),
                                std::abs((int)p[2] - bgR)});
    if (delta <= 8) {
      p[3] = 0;
    } else if (delta < 24) {
      p[3] = (uint8_t)((delta - 8) * 255 / 16);
    } else {
      p[3] = 255;
    }
  }

  auto result = std::make_shared<Gdiplus::Bitmap>(width, height, PixelFormat32bppARGB);
  Gdiplus::Rect rect(0, 0, width, height);
  Gdiplus::BitmapData data{};
  if (result->LockBits(&rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB,
                       &data) != Gdiplus::Ok) {
    DeleteObject(bitmap);
    return nullptr;
  }
  for (int y = 0; y < height; ++y) {
    std::memcpy((uint8_t*)data.Scan0 + (size_t)y * data.Stride,
                pixels + (size_t)y * width * 4, (size_t)width * 4);
  }
  result->UnlockBits(&data);
  DeleteObject(bitmap);
  return result;
}

std::wstring CleanName(const std::wstring& raw) {
  std::wstring name = CollapseWhitespace(raw);
  if (name.size() > 96) name = name.substr(0, 93) + L"...";
  return name;
}

}  // namespace

TrayItem::~TrayItem() {
  if (invoke) invoke->Release();
  if (element) element->Release();
}

TrayMonitor::~TrayMonitor() {
  Clear();
  if (automation_) automation_->Release();
}

bool TrayMonitor::EnsureAutomation() {
  if (automation_) return true;
  const HRESULT hr = CoCreateInstance(CLSID_CUIAutomation, nullptr,
                                      CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation_));
  return SUCCEEDED(hr) && automation_;
}

void TrayMonitor::Clear() { items_.clear(); }

void TrayMonitor::Refresh() {
  Clear();
  if (!EnsureAutomation()) return;
  HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
  if (!taskbar) return;
  IUIAutomationElement* root = nullptr;
  if (FAILED(automation_->ElementFromHandle(taskbar, &root)) || !root) return;

  VARIANT typeValue;
  VariantInit(&typeValue);
  typeValue.vt = VT_I4;
  typeValue.lVal = UIA_ButtonControlTypeId;
  IUIAutomationCondition* buttonCondition = nullptr;
  automation_->CreatePropertyCondition(UIA_ControlTypePropertyId, typeValue,
                                       &buttonCondition);

  VARIANT imageType;
  VariantInit(&imageType);
  imageType.vt = VT_I4;
  imageType.lVal = UIA_ImageControlTypeId;
  IUIAutomationCondition* imageCondition = nullptr;
  automation_->CreatePropertyCondition(UIA_ControlTypePropertyId, imageType,
                                       &imageCondition);

  IUIAutomationElementArray* found = nullptr;
  if (buttonCondition &&
      SUCCEEDED(root->FindAll(TreeScope_Descendants, buttonCondition, &found)) &&
      found) {
    int length = 0;
    found->get_Length(&length);
    for (int i = 0; i < length && items_.size() < 32; ++i) {
      IUIAutomationElement* element = nullptr;
      if (FAILED(found->GetElement(i, &element)) || !element) continue;
      const std::wstring className =
          BstrToString(([&]() -> BSTR {
            BSTR value = nullptr;
            element->get_CurrentClassName(&value);
            return value;
          })());
      if (className != L"SystemTray.NormalButton") {
        element->Release();
        continue;
      }
      const std::wstring name =
          CleanName(BstrToString(([&]() -> BSTR {
            BSTR value = nullptr;
            element->get_CurrentName(&value);
            return value;
          })()));
      if (name.empty()) {
        element->Release();
        continue;
      }

      IUIAutomationInvokePattern* invoke = nullptr;
      element->GetCurrentPatternAs(UIA_InvokePatternId,
                                   __uuidof(IUIAutomationInvokePattern),
                                   (void**)&invoke);
      if (!invoke) {
        element->Release();
        continue;
      }

      RECT bounds{};
      element->get_CurrentBoundingRectangle(&bounds);
      RECT iconRect = bounds;
      if (imageCondition) {
        IUIAutomationElement* image = nullptr;
        if (SUCCEEDED(element->FindFirst(TreeScope_Children, imageCondition, &image)) &&
            image) {
          RECT imageRect{};
          image->get_CurrentBoundingRectangle(&imageRect);
          if (imageRect.right > imageRect.left && imageRect.bottom > imageRect.top)
            iconRect = imageRect;
          image->Release();
        }
      }
      if (iconRect.right <= iconRect.left || iconRect.bottom <= iconRect.top) {
        const int size = std::min<int>(32, bounds.bottom - bounds.top);
        iconRect = RECT{bounds.left + ((bounds.right - bounds.left) - size) / 2,
                        bounds.top + ((bounds.bottom - bounds.top) - size) / 2,
                        bounds.left + ((bounds.right - bounds.left) + size) / 2,
                        bounds.top + ((bounds.bottom - bounds.top) + size) / 2};
      }

      auto item = std::make_shared<TrayItem>();
      item->name = name;
      item->sourceRect = iconRect;
      item->element = element;
      item->invoke = invoke;
      item->icon = CaptureIcon(iconRect);
      items_.push_back(std::move(item));
    }
    found->Release();
  }
  if (buttonCondition) buttonCondition->Release();
  if (imageCondition) imageCondition->Release();
  root->Release();
}

bool ActivateTrayItem(TrayItem& item, bool contextMenu) {
  const RECT& bounds = item.sourceRect;
  const bool havePoint = bounds.right > bounds.left && bounds.bottom > bounds.top;
  if (havePoint) {
    POINT previous{};
    GetCursorPos(&previous);
    const int x = bounds.left + (bounds.right - bounds.left) / 2;
    const int y = bounds.top + (bounds.bottom - bounds.top) / 2;
    if (SetCursorPos(x, y)) {
      Sleep(30);
      INPUT inputs[2]{};
      inputs[0].type = INPUT_MOUSE;
      inputs[0].mi.dwFlags = contextMenu ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
      inputs[1].type = INPUT_MOUSE;
      inputs[1].mi.dwFlags = contextMenu ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
      const UINT sent = SendInput(2, inputs, sizeof(INPUT));
      // Give the tray button time to open its flyout before returning the
      // pointer to where the user clicked in the ZanBar surface.
      Sleep(120);
      SetCursorPos(previous.x, previous.y);
      if (sent == 2) return true;
    }
  }
  if (contextMenu || !item.invoke) return false;
  return SUCCEEDED(item.invoke->Invoke());
}

bool TrayMonitor::Invoke(size_t index) {
  if (index >= items_.size()) return false;
  return ActivateTrayItem(*items_[index], false);
}

}  // namespace wb
