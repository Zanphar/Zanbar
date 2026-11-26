#include "bar.h"
#include "watchdog.h"

#include <objbase.h>
#include <shellapi.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
  // The restart helper is a second copy of this executable: it runs headless,
  // without graphics, COM or the single-instance mutex.
  int argumentCount = 0;
  LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
  bool runWatchdog = false;
  unsigned long watchdogParent = 0;
  if (arguments) {
    if (argumentCount >= 3 && _wcsicmp(arguments[1], L"--watchdog") == 0) {
      runWatchdog = true;
      watchdogParent = std::wcstoul(arguments[2], nullptr, 10);
    }
    LocalFree(arguments);
  }
  if (runWatchdog) return wb::RunRestartWatchdog(watchdogParent);

  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  Gdiplus::GdiplusStartupInput startupInput;
  ULONG_PTR gdiplusToken = 0;
  if (Gdiplus::GdiplusStartup(&gdiplusToken, &startupInput, nullptr) != Gdiplus::Ok) {
    MessageBoxW(nullptr, L"ZanBar could not start the graphics subsystem.",
                L"ZanBar", MB_OK | MB_ICONERROR);
    return 1;
  }

  const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  HANDLE mutex = CreateMutexW(nullptr, FALSE, wb::kInstanceMutex);
  if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
    // Starting ZanBar again is how you ask the running copy for its bar back:
    // it can be hidden from its tray icon, or lost to a display change.
    if (HWND existing = FindWindowW(wb::kBarClass, nullptr))
      PostMessageW(existing, wb::WM_WB_SHOW, 0, 0);
    if (mutex) CloseHandle(mutex);
    if (SUCCEEDED(comResult)) CoUninitialize();
    Gdiplus::GdiplusShutdown(gdiplusToken);
    return 0;
  }

  int exitCode = 0;
  {
    wb::Bar bar;
    if (!bar.Create(instance)) {
      MessageBoxW(nullptr,
                  L"ZanBar could not create its menu bar window.\n\n"
                  L"Another instance may already be running, or the shell is unavailable.",
                  L"ZanBar", MB_OK | MB_ICONERROR);
      exitCode = 1;
    } else {
      MSG message;
      while (true) {
        const BOOL result = GetMessageW(&message, nullptr, 0, 0);
        if (result <= 0) break;
        TranslateMessage(&message);
        DispatchMessageW(&message);
      }
      bar.Destroy();
    }
  }

  // Reaching here is a deliberate exit; a crash or force close never does, so
  // the restart helper knows the difference.
  wb::StopRestartWatchdog();

  if (mutex) CloseHandle(mutex);
  if (SUCCEEDED(comResult)) CoUninitialize();
  Gdiplus::GdiplusShutdown(gdiplusToken);
  return exitCode;
}
