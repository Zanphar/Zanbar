#include "display_layout.h"

#include <algorithm>

namespace wb {
namespace {

bool SameBounds(const RECT& a, const RECT& b) {
  return a.left == b.left && a.top == b.top && a.right == b.right &&
         a.bottom == b.bottom;
}

const DisplayInfo* FindDisplay(const std::vector<DisplayInfo>& displays,
                               HMONITOR handle) {
  for (const DisplayInfo& display : displays) {
    if (display.handle == handle) return &display;
  }
  return nullptr;
}

}  // namespace

int BarHeightForDpi(int dpi) {
  const float scale = std::clamp(dpi, 72, 432) / 96.0f;
  return std::max(24, (int)std::lround(kBarHeight * scale));
}

RECT BarWindowRectForDisplay(const DisplayInfo& display) {
  return RECT{display.bounds.left, display.bounds.top, display.bounds.right,
              display.bounds.top + BarHeightForDpi(display.dpi)};
}

std::vector<DisplayInfo> SelectDisplays(const std::vector<DisplayInfo>& displays,
                                        bool all) {
  if (all) return displays;
  for (const DisplayInfo& display : displays) {
    if (display.primary) return {display};
  }
  if (displays.empty()) return {};
  return {displays.front()};
}

DisplayDelta DiffDisplays(const std::vector<DisplayInfo>& previous,
                          const std::vector<DisplayInfo>& current) {
  DisplayDelta delta;
  for (const DisplayInfo& oldDisplay : previous) {
    const DisplayInfo* now = FindDisplay(current, oldDisplay.handle);
    if (!now) {
      delta.removed.push_back(oldDisplay);
    } else if (!SameBounds(oldDisplay.bounds, now->bounds) ||
               oldDisplay.dpi != now->dpi) {
      delta.changed.push_back(*now);
    }
  }
  for (const DisplayInfo& now : current) {
    if (!FindDisplay(previous, now.handle)) delta.added.push_back(now);
  }
  return delta;
}

}  // namespace wb
