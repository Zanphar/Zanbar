#include "display_layout.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int gChecks = 0;
int gFailures = 0;

void Check(bool condition, const char* name) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::printf("FAIL: %s\n", name);
  }
}

bool SameRect(const RECT& a, const RECT& b) {
  return a.left == b.left && a.top == b.top && a.right == b.right &&
         a.bottom == b.bottom;
}

HMONITOR Handle(uintptr_t id) { return reinterpret_cast<HMONITOR>(id); }

wb::DisplayInfo Display(uintptr_t id, int left, int top, int right, int bottom,
                        int dpi, bool primary = false) {
  wb::DisplayInfo display;
  display.handle = Handle(id);
  display.bounds = RECT{left, top, right, bottom};
  display.work = display.bounds;
  display.dpi = dpi;
  display.primary = primary;
  return display;
}

void TestBarHeightAtDifferentDpis() {
  Check(wb::BarHeightForDpi(96) == 30, "96 DPI bar height");
  Check(wb::BarHeightForDpi(120) == 38, "120 DPI bar height");
  Check(wb::BarHeightForDpi(144) == 45, "144 DPI bar height");
  Check(wb::BarHeightForDpi(192) == 60, "192 DPI bar height");
  Check(wb::BarHeightForDpi(72) == 24, "72 DPI bar height is floored");
  Check(wb::BarHeightForDpi(432) == 135, "432 DPI bar height");
  Check(wb::BarHeightForDpi(0) == 24, "invalid DPI is clamped");
}

void TestBarRectForDisplay() {
  const wb::DisplayInfo left = Display(1, -1920, 0, 0, 1080, 120);
  const RECT rect = wb::BarWindowRectForDisplay(left);
  Check(SameRect(rect, RECT{-1920, 0, 0, 38}), "negative-origin bar rect");

  const wb::DisplayInfo right = Display(2, 1920, 0, 3840, 1080, 96);
  const RECT rightRect = wb::BarWindowRectForDisplay(right);
  Check(SameRect(rightRect, RECT{1920, 0, 3840, 30}),
        "secondary-monitor bar rect");

  const wb::DisplayInfo vertical = Display(3, 0, 1080, 2560, 2520, 144);
  const RECT verticalRect = wb::BarWindowRectForDisplay(vertical);
  Check(SameRect(verticalRect, RECT{0, 1080, 2560, 1125}),
        "bar width follows resolution and height follows DPI");
}

void TestDisplaySelection() {
  const std::vector<wb::DisplayInfo> displays = {
      Display(1, 0, 0, 1920, 1080, 96, false),
      Display(2, 1920, 0, 3840, 1080, 144, true),
      Display(3, 0, 1080, 1920, 2160, 96, false),
  };
  const auto all = wb::SelectDisplays(displays, true);
  Check(all.size() == 3, "all-display selection keeps every monitor");
  const auto primary = wb::SelectDisplays(displays, false);
  Check(primary.size() == 1 && primary[0].handle == Handle(2),
        "primary-only selection picks the primary monitor");
  Check(wb::SelectDisplays({}, true).empty(), "empty all-display selection");
  Check(wb::SelectDisplays({}, false).empty(), "empty primary-only selection");

  const std::vector<wb::DisplayInfo> noPrimary = {
      Display(4, 0, 0, 1280, 720, 96, false),
      Display(5, 1280, 0, 2560, 720, 96, false),
  };
  const auto fallback = wb::SelectDisplays(noPrimary, false);
  Check(fallback.size() == 1 && fallback[0].handle == Handle(4),
        "primary-only selection falls back to the first monitor");
}

void TestConnectAndDisconnect() {
  const wb::DisplayInfo a = Display(1, 0, 0, 1920, 1080, 96, true);
  const wb::DisplayInfo b = Display(2, 1920, 0, 3840, 1080, 144);
  const wb::DisplayInfo c = Display(3, -1280, 0, 0, 720, 96);

  const auto connected = wb::DiffDisplays({a}, {a, b, c});
  Check(connected.added.size() == 2 && connected.removed.empty() &&
            connected.changed.empty(),
        "connecting two monitors adds two bars");
  Check(connected.added[0].handle == b.handle &&
            connected.added[1].handle == c.handle,
        "connected displays are reported in current order");

  const auto disconnected = wb::DiffDisplays({a, b, c}, {a, c});
  Check(disconnected.removed.size() == 1 && disconnected.added.empty() &&
            disconnected.changed.empty(),
        "disconnecting a monitor removes one bar");
  Check(disconnected.removed[0].handle == b.handle,
        "the removed display has the disconnected handle");

  const auto empty = wb::DiffDisplays({}, {});
  Check(empty.added.empty() && empty.removed.empty() && empty.changed.empty(),
        "unchanged empty topology produces no changes");

  const auto reordered = wb::DiffDisplays({a, b, c}, {c, b, a});
  Check(reordered.added.empty() && reordered.removed.empty() &&
            reordered.changed.empty(),
        "reordering displays does not recreate bars");
}

void TestResolutionChanges() {
  const wb::DisplayInfo before = Display(1, 0, 0, 1920, 1080, 96, true);
  const wb::DisplayInfo after = Display(1, 0, 0, 2560, 1440, 96, true);
  const auto delta = wb::DiffDisplays({before}, {after});
  Check(delta.added.empty() && delta.removed.empty() &&
            delta.changed.size() == 1,
        "resolution change updates one existing bar");
  Check(delta.changed[0].bounds.right == 2560 &&
            delta.changed[0].bounds.bottom == 1440,
        "resolution update carries the new monitor bounds");
  Check(wb::BarWindowRectForDisplay(after).right == 2560,
        "bar width tracks the new resolution");
}

void TestMixedDpiChanges() {
  const wb::DisplayInfo primary96 = Display(1, 0, 0, 1920, 1080, 96, true);
  const wb::DisplayInfo secondary96 = Display(2, 1920, 0, 3840, 1080, 96);
  const wb::DisplayInfo secondary144 = Display(2, 1920, 0, 3840, 1080, 144);
  const auto delta =
      wb::DiffDisplays({primary96, secondary96}, {primary96, secondary144});
  Check(delta.changed.size() == 1 && delta.changed[0].handle == Handle(2),
        "only the rescaled display is marked changed");
  Check(delta.changed[0].dpi == 144, "mixed-DPI update carries the new DPI");
  Check(wb::BarHeightForDpi(delta.changed[0].dpi) == 45,
        "mixed-DPI bar uses the new height");

  const auto all = wb::SelectDisplays({primary96, secondary144}, true);
  Check(wb::BarHeightForDpi(all[0].dpi) == 30 &&
            wb::BarHeightForDpi(all[1].dpi) == 45,
        "each display keeps its own DPI in mixed mode");

  const auto primaryOnly = wb::SelectDisplays({primary96, secondary144}, false);
  Check(primaryOnly.size() == 1 && primaryOnly[0].dpi == 96,
        "primary-only mixed-DPI selection keeps the primary scale");
}

void TestPrimarySwitch() {
  const wb::DisplayInfo first = Display(1, 0, 0, 1920, 1080, 96, false);
  const wb::DisplayInfo second = Display(2, 1920, 0, 3840, 1080, 144, true);
  const wb::DisplayInfo secondPrimary =
      Display(2, 1920, 0, 3840, 1080, 144, true);
  const wb::DisplayInfo firstWasPrimary =
      Display(1, 0, 0, 1920, 1080, 96, true);
  const auto selected = wb::SelectDisplays({first, secondPrimary}, false);
  Check(selected.size() == 1 && selected[0].handle == Handle(2),
        "changing the primary display changes primary-only selection");
  const auto delta =
      wb::DiffDisplays({firstWasPrimary, second}, {first, secondPrimary});
  Check(delta.added.empty() && delta.removed.empty() && delta.changed.empty(),
        "primary flag alone does not recreate existing bars");
}

}  // namespace

int main() {
  TestBarHeightAtDifferentDpis();
  TestBarRectForDisplay();
  TestDisplaySelection();
  TestConnectAndDisconnect();
  TestResolutionChanges();
  TestMixedDpiChanges();
  TestPrimarySwitch();

  std::printf("display_layout: %d checks, %d failures\n", gChecks, gFailures);
  return gFailures == 0 ? 0 : 1;
}
