#include "common.h"
#include "display_layout.h"

#include <shellscalingapi.h>

#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

namespace {

int gChecks = 0;
int gFailures = 0;

void Check(bool condition, const wchar_t* name) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::wprintf(L"FAIL: %ls\n", name);
  }
}

struct MonitorContext {
  std::vector<wb::DisplayInfo>* out = nullptr;
};

BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM context) {
  auto* out = reinterpret_cast<MonitorContext*>(context)->out;
  MONITORINFOEXW info{};
  info.cbSize = sizeof(info);
  if (!GetMonitorInfoW(monitor, &info)) return TRUE;
  UINT dpiX = 96;
  UINT dpiY = 96;
  if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
    dpiX = 96;
  wb::DisplayInfo display;
  display.handle = monitor;
  display.bounds = info.rcMonitor;
  display.work = info.rcWork;
  display.dpi = (int)dpiX;
  display.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
  out->push_back(display);
  return TRUE;
}

std::vector<wb::DisplayInfo> EnumerateMonitors() {
  std::vector<wb::DisplayInfo> displays;
  MonitorContext context{&displays};
  EnumDisplayMonitors(nullptr, nullptr, CollectMonitor,
                      reinterpret_cast<LPARAM>(&context));
  return displays;
}

DWORD ReadShowAllMonitors() {
  DWORD value = 1;
  DWORD size = sizeof(value);
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\ZanBar", L"ShowAllMonitors",
                   RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
    return 1;
  return value;
}

struct BarInfo {
  HWND hwnd = nullptr;
  RECT rect{};
  bool visible = false;
};

struct BarContext {
  DWORD pid = 0;
  std::vector<BarInfo>* out = nullptr;
};

BOOL CALLBACK CollectBar(HWND hwnd, LPARAM context) {
  auto* bars = reinterpret_cast<BarContext*>(context);
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid != bars->pid) return TRUE;
  wchar_t className[128]{};
  if (!GetClassNameW(hwnd, className, 128)) return TRUE;
  if (wcscmp(className, wb::kBarClass) != 0) return TRUE;
  BarInfo info;
  info.hwnd = hwnd;
  info.visible = IsWindowVisible(hwnd) != FALSE;
  GetWindowRect(hwnd, &info.rect);
  bars->out->push_back(info);
  return TRUE;
}

std::vector<BarInfo> FindBars(DWORD pid) {
  std::vector<BarInfo> bars;
  BarContext context{pid, &bars};
  EnumWindows(CollectBar, reinterpret_cast<LPARAM>(&context));
  return bars;
}

bool RectMatches(const RECT& a, const RECT& b) {
  return a.left == b.left && a.top == b.top && a.right == b.right &&
         a.bottom == b.bottom;
}

const BarInfo* BarForDisplay(const std::vector<BarInfo>& bars,
                             const wb::DisplayInfo& display) {
  for (const BarInfo& bar : bars) {
    if (bar.rect.left == display.bounds.left &&
        bar.rect.top == display.bounds.top &&
        bar.rect.right == display.bounds.right)
      return &bar;
  }
  return nullptr;
}

std::wstring AbsolutePath(const wchar_t* path) {
  wchar_t buffer[MAX_PATH * 2]{};
  const DWORD length = GetFullPathNameW(path, (DWORD)std::size(buffer), buffer, nullptr);
  return length > 0 && length < std::size(buffer) ? std::wstring(buffer) : path;
}

bool SameWorkAreas(const std::vector<wb::DisplayInfo>& displays) {
  for (const wb::DisplayInfo& display : displays) {
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(display.handle, &info)) return false;
    if (!RectMatches(info.rcWork, display.work)) return false;
  }
  return true;
}

void Terminate(HANDLE process) {
  if (!process) return;
  if (WaitForSingleObject(process, 0) == WAIT_TIMEOUT) {
    TerminateProcess(process, 1);
    WaitForSingleObject(process, 5000);
  }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  const std::wstring exe =
      AbsolutePath(argc > 1 ? argv[1] : L"dist\\ZanBar.exe");

  HANDLE existing = OpenMutexW(SYNCHRONIZE, FALSE, wb::kInstanceMutex);
  if (existing) {
    CloseHandle(existing);
    std::wprintf(L"live_display: ZanBar is already running; close it first\n");
    return 2;
  }

  const std::vector<wb::DisplayInfo> monitors = EnumerateMonitors();
  if (monitors.empty()) {
    std::wprintf(L"live_display: no monitors found\n");
    return 2;
  }
  const std::vector<wb::DisplayInfo> expected =
      wb::SelectDisplays(monitors, ReadShowAllMonitors() != 0);
  if (expected.empty()) {
    std::wprintf(L"live_display: no expected bars for this topology\n");
    return 2;
  }

  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION process{};
  std::wstring command = L"\"" + exe + L"\"";
  if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0,
                      nullptr, nullptr, &startup, &process)) {
    std::wprintf(L"live_display: cannot start %ls (error %lu)\n", exe.c_str(),
                 GetLastError());
    return 2;
  }
  CloseHandle(process.hThread);

  std::vector<BarInfo> bars;
  for (int attempt = 0; attempt < 80; ++attempt) {
    bars = FindBars(process.dwProcessId);
    if (bars.size() == expected.size()) break;
    if (WaitForSingleObject(process.hProcess, 0) != WAIT_TIMEOUT) break;
    Sleep(100);
  }
  Sleep(300);
  bars = FindBars(process.dwProcessId);

  Check(static_cast<int>(bars.size()) == static_cast<int>(expected.size()),
        L"one bar window exists per selected display");

  for (const wb::DisplayInfo& display : expected) {
    const BarInfo* bar = BarForDisplay(bars, display);
    Check(bar != nullptr, L"each display has a bar at its top-left");
    if (!bar) continue;
    Check(bar->visible, L"each bar is visible");
    const int expectedHeight = wb::BarHeightForDpi(display.dpi);
    Check(bar->rect.bottom - bar->rect.top == expectedHeight,
          L"bar height follows the monitor DPI");
    Check(bar->rect.right - bar->rect.left ==
              display.bounds.right - display.bounds.left,
          L"bar spans the monitor width");
    MONITORINFO info{sizeof(info)};
    Check(GetMonitorInfoW(display.handle, &info) != FALSE,
          L"monitor information is available");
    Check(info.rcWork.top == bar->rect.bottom,
          L"bar reserves the top of the monitor work area");
  }

  // A display-change rebuild must discard stale window geometry and re-seat
  // every bar on its cached monitor.
  if (!bars.empty()) {
    const BarInfo& bar = bars[0];
    const wb::DisplayInfo* display = nullptr;
    for (const wb::DisplayInfo& candidate : monitors) {
      if (bar.rect.left == candidate.bounds.left &&
          bar.rect.top == candidate.bounds.top &&
          bar.rect.right == candidate.bounds.right) {
        display = &candidate;
        break;
      }
    }
    if (display) {
      SetWindowPos(bar.hwnd, HWND_TOPMOST, bar.rect.left + 40, bar.rect.top + 8,
                   bar.rect.right - bar.rect.left - 80, 18,
                   SWP_NOACTIVATE);
      SendMessageW(bar.hwnd, WM_DISPLAYCHANGE, 32,
                   MAKELPARAM(display->bounds.right - display->bounds.left,
                              display->bounds.bottom - display->bounds.top));
      Sleep(350);
      const std::vector<BarInfo> after = FindBars(process.dwProcessId);
      Check(after.size() == expected.size(),
            L"display-change rebuild does not duplicate bars");
      const BarInfo* repaired = BarForDisplay(after, *display);
      Check(repaired != nullptr, L"display-change rebuild restores bar geometry");
      if (repaired) {
        Check(RectMatches(repaired->rect,
                          RECT{display->bounds.left,
                               display->bounds.top,
                               display->bounds.right,
                               display->bounds.top +
                                   wb::BarHeightForDpi(display->dpi)}),
              L"restored bar matches the monitor bounds and DPI");
      }
    }
  }

  // Closing a bar tears ZanBar down and must release every AppBar reservation.
  if (!bars.empty()) PostMessageW(bars[0].hwnd, WM_CLOSE, 0, 0);
  const DWORD wait = WaitForSingleObject(process.hProcess, 5000);
  if (wait == WAIT_TIMEOUT) Terminate(process.hProcess);
  CloseHandle(process.hProcess);
  Sleep(500);

  Check(wait != WAIT_TIMEOUT, L"ZanBar exits on WM_CLOSE");
  Check(SameWorkAreas(monitors), L"quitting restores every monitor work area");

  std::wprintf(L"live_display: %d checks, %d failures\n", gChecks, gFailures);
  return gFailures == 0 ? 0 : 1;
}
