#pragma once

#include "common.h"

#include <uiautomation.h>

#include <memory>
#include <vector>

namespace wb {

struct TrayItem {
  std::wstring name;
  std::shared_ptr<Gdiplus::Bitmap> icon;
  RECT sourceRect{};
  IUIAutomationElement* element = nullptr;
  IUIAutomationInvokePattern* invoke = nullptr;

  TrayItem() = default;
  TrayItem(const TrayItem&) = delete;
  TrayItem& operator=(const TrayItem&) = delete;
  ~TrayItem();
};

// Sends a real click to the icon's notification-area button so its flyout or
// context menu opens exactly as it would from the taskbar. Falls back to the
// UI Automation invoke pattern when no screen rectangle is available.
bool ActivateTrayItem(TrayItem& item, bool contextMenu);

class TrayMonitor {
 public:
  TrayMonitor() = default;
  TrayMonitor(const TrayMonitor&) = delete;
  TrayMonitor& operator=(const TrayMonitor&) = delete;
  ~TrayMonitor();

  void Refresh();
  void Clear();
  const std::vector<std::shared_ptr<TrayItem>>& Items() const { return items_; }
  bool Invoke(size_t index);

 private:
  bool EnsureAutomation();

  IUIAutomation* automation_ = nullptr;
  std::vector<std::shared_ptr<TrayItem>> items_;
};

}  // namespace wb
