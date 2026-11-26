#include "watchdog.h"

#include "common.h"

#include <shlwapi.h>

#include <ctime>
#include <string>

namespace wb {
namespace {

constexpr wchar_t kPrefKey[] = L"Software\\ZanBar";
constexpr wchar_t kRestartCountValue[] = L"RestartBurst";
constexpr wchar_t kRestartStampValue[] = L"RestartBurstAt";
constexpr DWORD kMaxRestartsPerWindow = 3;
constexpr DWORD kRestartWindowSeconds = 60;
constexpr DWORD kRelaunchDelayMs = 1200;

HANDLE gStandDown = nullptr;

std::wstring StandDownEventName(DWORD pid) {
  return L"Local\\ZanBar.CleanExit." + std::to_wstring(pid);
}

// Held by the helper for its whole life, so the bar can tell a live helper from
// one that stopped without keeping a process handle around.
std::wstring HelperMutexName(DWORD pid) {
  return L"Local\\ZanBar.Watchdog." + std::to_wstring(pid);
}

DWORD ReadPrefDword(const wchar_t* name, DWORD fallback) {
  DWORD value = 0;
  DWORD size = sizeof(value);
  if (RegGetValueW(HKEY_CURRENT_USER, kPrefKey, name, RRF_RT_REG_DWORD, nullptr,
                   &value, &size) != ERROR_SUCCESS)
    return fallback;
  return value;
}

void WritePrefDword(const wchar_t* name, DWORD value) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kPrefKey, 0, nullptr, 0, KEY_SET_VALUE,
                      nullptr, &key, nullptr) != ERROR_SUCCESS)
    return;
  RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE*)&value, sizeof(value));
  RegCloseKey(key);
}

bool Launch(const std::wstring& commandLine) {
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  std::wstring command = commandLine;
  if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                      nullptr, &startup, &process))
    return false;
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}

std::wstring QuotedExecutable() { return L"\"" + ExePath() + L"\""; }

// A crash that repeats within seconds would otherwise respawn ZanBar forever,
// so restarts are counted in a short window and then abandoned.
bool RestartAllowed() {
  const DWORD now = (DWORD)std::time(nullptr);
  const DWORD stamp = ReadPrefDword(kRestartStampValue, 0);
  const bool recent = stamp != 0 && now >= stamp && now - stamp <= kRestartWindowSeconds;
  const DWORD count = (recent ? ReadPrefDword(kRestartCountValue, 0) : 0) + 1;
  if (count > kMaxRestartsPerWindow) {
    WritePrefDword(kRestartCountValue, 0);
    WritePrefDword(kRestartStampValue, 0);
    return false;
  }
  WritePrefDword(kRestartCountValue, count);
  WritePrefDword(kRestartStampValue, now);
  return true;
}

}  // namespace

bool RestartWatchdogRunning() {
  HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE,
                            HelperMutexName(GetCurrentProcessId()).c_str());
  if (!mutex) return false;
  CloseHandle(mutex);
  return true;
}

bool StartRestartWatchdog() {
  const DWORD pid = GetCurrentProcessId();
  if (RestartWatchdogRunning()) return true;
  if (gStandDown) {
    // The helper is gone but its event handle is still ours: release that one
    // before arming a fresh attempt, so a retry is never a no-op.
    SetEvent(gStandDown);
    CloseHandle(gStandDown);
    gStandDown = nullptr;
  }
  HANDLE standDown =
      CreateEventW(nullptr, TRUE, FALSE, StandDownEventName(pid).c_str());
  if (!standDown) return false;
  // A left-over signaled event would end the new helper immediately.
  ResetEvent(standDown);
  if (!Launch(QuotedExecutable() + L" --watchdog " + std::to_wstring(pid))) {
    CloseHandle(standDown);
    return false;
  }
  gStandDown = standDown;
  // The helper takes a moment to start; wait for its mutex so the caller and
  // Settings see the real state rather than a hopeful success.
  for (int attempt = 0; attempt < 100; ++attempt) {
    if (RestartWatchdogRunning()) return true;
    Sleep(10);
  }
  StopRestartWatchdog();
  return false;
}

void StopRestartWatchdog() {
  if (!gStandDown) return;
  SetEvent(gStandDown);
  CloseHandle(gStandDown);
  gStandDown = nullptr;
}

int RunRestartWatchdog(unsigned long parentPid) {
  const DWORD pid = (DWORD)parentPid;
  // One helper per instance: a second one would restart ZanBar twice. The
  // mutex doubles as the signal that this helper is up and waiting.
  HANDLE singleton = CreateMutexW(nullptr, FALSE, HelperMutexName(pid).c_str());
  if (!singleton || GetLastError() == ERROR_ALREADY_EXISTS) {
    if (singleton) CloseHandle(singleton);
    return 0;
  }
  HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
  HANDLE standDown =
      OpenEventW(SYNCHRONIZE, FALSE, StandDownEventName(pid).c_str());
  // Without both handles the helper cannot tell a crash from a clean quit, so
  // it stays out of the way instead of risking a restart of a real exit.
  if (!process || !standDown) {
    if (process) CloseHandle(process);
    if (standDown) CloseHandle(standDown);
    CloseHandle(singleton);
    return 1;
  }
  HANDLE handles[2] = {process, standDown};
  WaitForMultipleObjects(2, handles, FALSE, INFINITE);
  const bool cleanExit = WaitForSingleObject(standDown, 0) == WAIT_OBJECT_0;
  CloseHandle(standDown);
  CloseHandle(process);
  CloseHandle(singleton);
  if (cleanExit) return 0;

  // Windows is ending the session (sign out or shutdown): do not fight it.
  if (GetSystemMetrics(SM_SHUTTINGDOWN)) return 0;
  if (!RestartAllowed()) return 0;
  Sleep(kRelaunchDelayMs);
  if (GetSystemMetrics(SM_SHUTTINGDOWN)) return 0;
  return Launch(QuotedExecutable()) ? 0 : 1;
}

}  // namespace wb
