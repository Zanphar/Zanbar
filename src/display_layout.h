#pragma once

#include "common.h"

#include <vector>

namespace wb {

// A snapshot of one connected display. handle is the HMONITOR identity used by
// the bar windows; tests may use synthetic values.
struct DisplayInfo {
  HMONITOR handle = nullptr;
  RECT bounds{};
  RECT work{};
  int dpi = 96;
  bool primary = false;
};

struct DisplayDelta {
  std::vector<DisplayInfo> added;
  std::vector<DisplayInfo> removed;
  std::vector<DisplayInfo> changed;
};

int BarHeightForDpi(int dpi);
RECT BarWindowRectForDisplay(const DisplayInfo& display);

// Applies the primary-only preference.
std::vector<DisplayInfo> SelectDisplays(const std::vector<DisplayInfo>& displays,
                                        bool all);
// Compares displays by handle. Changed entries carry the current geometry.
DisplayDelta DiffDisplays(const std::vector<DisplayInfo>& previous,
                          const std::vector<DisplayInfo>& current);

}  // namespace wb
