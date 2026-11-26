// ZanBar Setup and Uninstall.
//
// One source builds two programs that need nothing beyond Windows itself:
//   ZanBar-Setup.exe      carries ZanBar.exe and the uninstaller as resources,
//                         so installing needs no network and no extra files.
//   ZanBar-Uninstall.exe  removes an installed copy together with its Start
//                         menu shortcut, autostart entry, Installed-apps entry
//                         and saved settings.
//
// Setup can install for the current account (%LOCALAPPDATA%\Programs\ZanBar,
// no administrator rights) or for all users (%ProgramFiles%\ZanBar, with an
// HKLM entry and a Start menu shortcut for everyone). The all-users path asks
// Windows for administrator approval and hands the work to an elevated copy.
// Both programs present the same compact window, drawn in ZanBar's palette.

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <knownfolders.h>
#include <objidl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winver.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kAppName[] = L"ZanBar";
constexpr wchar_t kAppExe[] = L"ZanBar.exe";
constexpr wchar_t kUninstallerExe[] = L"ZanBar-Uninstall.exe";
constexpr wchar_t kBarClass[] = L"ZanBar.MenuBar";
constexpr wchar_t kInstanceMutex[] = L"Local\\ZanBar.MenuBar.SingleInstance";
constexpr wchar_t kPrefsKey[] = L"Software\\ZanBar";
constexpr wchar_t kLegacyPrefsKey[] = L"Software\\WinBar";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kUninstallKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\ZanBar";
constexpr wchar_t kVersionFallback[] = L"1.0.0";
constexpr wchar_t kWindowClass[] = L"ZanBar.SetupWindow";

// Resource ids from setup.rc.
constexpr int kAppPayload = 1;
constexpr int kUninstallerPayload = 2;
constexpr int kIconResource = 101;

enum class Scope { User, Machine };

std::wstring ModulePath() {
  std::vector<wchar_t> buffer(MAX_PATH);
  for (;;) {
    const DWORD size = (DWORD)buffer.size();
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), size);
    if (length == 0) return L"";
    if (length < size) return std::wstring(buffer.data(), length);
    buffer.resize(buffer.size() * 2);
  }
}

std::wstring DirectoryOf(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? L"" : path.substr(0, slash);
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
  PWSTR path = nullptr;
  std::wstring result;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)) && path) result = path;
  if (path) CoTaskMemFree(path);
  return result;
}

std::wstring InstallDirectory(Scope scope) {
  if (scope == Scope::Machine) {
    const std::wstring programFiles = KnownFolder(FOLDERID_ProgramFiles);
    if (programFiles.empty()) return L"";
    return programFiles + L"\\ZanBar";
  }
  const std::wstring local = KnownFolder(FOLDERID_LocalAppData);
  if (local.empty()) return L"";
  return local + L"\\Programs\\ZanBar";
}

std::wstring StartMenuShortcutPath(Scope scope) {
  const std::wstring programs = KnownFolder(
      scope == Scope::Machine ? FOLDERID_CommonPrograms : FOLDERID_Programs);
  if (programs.empty()) return L"";
  return programs + L"\\ZanBar.lnk";
}

HKEY UninstallRoot(Scope scope) {
  return scope == Scope::Machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
}

bool IsElevated() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
  TOKEN_ELEVATION elevation{};
  DWORD size = sizeof(elevation);
  const bool elevated =
      GetTokenInformation(token, TokenElevation, &elevation, size, &size) != FALSE &&
      elevation.TokenIsElevated != 0;
  CloseHandle(token);
  return elevated;
}

std::wstring FileVersionOf(const std::wstring& path) {
  DWORD ignored = 0;
  const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
  if (size == 0) return kVersionFallback;
  std::vector<BYTE> data(size);
  if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return kVersionFallback;
  VS_FIXEDFILEINFO* info = nullptr;
  UINT length = 0;
  if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length) || !info)
    return kVersionFallback;
  return std::to_wstring(HIWORD(info->dwFileVersionMS)) + L"." +
         std::to_wstring(LOWORD(info->dwFileVersionMS)) + L"." +
         std::to_wstring(HIWORD(info->dwFileVersionLS));
}

std::wstring RecordedInstallLocation(Scope scope) {
  wchar_t buffer[1024]{};
  DWORD size = sizeof(buffer);
  if (RegGetValueW(UninstallRoot(scope), kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ,
                   nullptr, buffer, &size) != ERROR_SUCCESS)
    return L"";
  return buffer;
}

// The scope of the copy that owns the running executable. The machine
// location wins when both exist, matching what the uninstaller can remove.
Scope OwnScope() {
  const std::wstring selfDir = DirectoryOf(ModulePath());
  if (selfDir.empty()) return Scope::User;
  if (_wcsicmp(selfDir.c_str(), InstallDirectory(Scope::Machine).c_str()) == 0)
    return Scope::Machine;
  const std::wstring recorded = RecordedInstallLocation(Scope::Machine);
  if (!recorded.empty() && _wcsicmp(recorded.c_str(), selfDir.c_str()) == 0)
    return Scope::Machine;
  return Scope::User;
}

// Only ever a folder Setup owns for that scope, so a copy run from somewhere
// else (Downloads, for example) can never delete that folder's contents.
std::wstring UninstallDirectory(Scope scope) {
  const std::wstring selfDir = DirectoryOf(ModulePath());
  if (selfDir.empty()) return L"";
  const std::wstring recorded = RecordedInstallLocation(scope);
  if (!recorded.empty() && _wcsicmp(recorded.c_str(), selfDir.c_str()) == 0)
    return recorded;
  if (_wcsicmp(selfDir.c_str(), InstallDirectory(scope).c_str()) == 0) return selfDir;
  return L"";
}

bool ZanBarRunning() {
  HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, kInstanceMutex);
  if (!mutex) return false;
  CloseHandle(mutex);
  return true;
}

BOOL CALLBACK CloseBarWindow(HWND window, LPARAM) {
  wchar_t className[64]{};
  if (GetClassNameW(window, className, 64) == 0) return TRUE;
  if (wcscmp(className, kBarClass) != 0) return TRUE;
  // A plain WM_CLOSE is a clean exit, so the restart-after-crash helper stands
  // down instead of relaunching the copy that is about to be replaced.
  PostMessageW(window, WM_CLOSE, 0, 0);
  return TRUE;
}

// False only when a running copy refused to close (for example when it is
// elevated and Windows blocks input from this process).
bool StopZanBar() {
  if (!ZanBarRunning()) return true;
  EnumWindows(CloseBarWindow, 0);
  for (int attempt = 0; attempt < 50; ++attempt) {
    if (!ZanBarRunning()) return true;
    Sleep(100);
  }
  return !ZanBarRunning();
}

// Starts an elevated copy of this executable. The caller closes its own window
// afterwards; the elevated copy shows the progress and result.
bool RelaunchElevated(const std::wstring& arguments, std::wstring* error) {
  const std::wstring self = ModulePath();
  SHELLEXECUTEINFOW info{};
  info.cbSize = sizeof(info);
  info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
  info.lpVerb = L"runas";
  info.lpFile = self.c_str();
  info.lpParameters = arguments.c_str();
  info.nShow = SW_SHOWNORMAL;
  if (!ShellExecuteExW(&info)) {
    if (GetLastError() == ERROR_CANCELLED)
      *error = L"Windows administrator approval was not given. The all-users "
               L"option needs it; choose Just me to install for this account only.";
    else
      *error = L"Windows could not start the elevated installer.";
    return false;
  }
  if (info.hProcess) CloseHandle(info.hProcess);
  return true;
}

#ifndef ZANBAR_UNINSTALLER

bool WriteResourceToFile(int id, const std::wstring& path) {
  HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
  if (!resource) return false;
  const DWORD size = SizeofResource(nullptr, resource);
  void* data = LockResource(LoadResource(nullptr, resource));
  if (!data || size == 0) return false;
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const bool ok = WriteFile(file, data, size, &written, nullptr) != FALSE && written == size;
  CloseHandle(file);
  if (!ok) DeleteFileW(path.c_str());
  return ok;
}

bool CreateDirectoryTree(const std::wstring& directory) {
  const int result = SHCreateDirectoryExW(nullptr, directory.c_str(), nullptr);
  return result == ERROR_SUCCESS || result == ERROR_ALREADY_EXISTS;
}

bool CreateStartMenuShortcut(Scope scope, const std::wstring& target,
                             const std::wstring& workingDirectory) {
  const std::wstring path = StartMenuShortcutPath(scope);
  if (path.empty()) return false;
  IShellLinkW* link = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&link))))
    return false;
  link->SetPath(target.c_str());
  link->SetWorkingDirectory(workingDirectory.c_str());
  link->SetDescription(L"ZanBar - macOS-style menu bar for Windows");
  link->SetIconLocation(target.c_str(), 0);
  bool saved = false;
  IPersistFile* file = nullptr;
  if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
    saved = SUCCEEDED(file->Save(path.c_str(), TRUE));
    file->Release();
  }
  link->Release();
  return saved;
}

DWORD FileSizeKb(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
  ULARGE_INTEGER size{};
  size.HighPart = data.nFileSizeHigh;
  size.LowPart = data.nFileSizeLow;
  return (DWORD)((size.QuadPart + 1023) / 1024);
}

bool WriteString(HKEY key, const wchar_t* name, const std::wstring& value) {
  return RegSetValueExW(key, name, 0, REG_SZ,
                        reinterpret_cast<const BYTE*>(value.c_str()),
                        (DWORD)((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool WriteDword(HKEY key, const wchar_t* name, DWORD value) {
  return RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value),
                        sizeof(value)) == ERROR_SUCCESS;
}

// The Installed apps entry is what makes the uninstaller reachable from
// Windows, so the caller treats a failure here as a failed installation.
bool WriteUninstallEntry(Scope scope, const std::wstring& installDir,
                         const std::wstring& appPath,
                         const std::wstring& uninstallerPath) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(UninstallRoot(scope), kUninstallKey, 0, nullptr, 0, KEY_SET_VALUE,
                      nullptr, &key, nullptr) != ERROR_SUCCESS)
    return false;
  bool ok = true;
  ok = ok && WriteString(key, L"DisplayName", kAppName);
  ok = ok && WriteString(key, L"DisplayVersion", FileVersionOf(appPath));
  ok = ok && WriteString(key, L"Publisher", kAppName);
  ok = ok && WriteString(key, L"DisplayIcon", appPath);
  ok = ok && WriteString(key, L"InstallLocation", installDir);
  ok = ok && WriteString(key, L"UninstallString", L"\"" + uninstallerPath + L"\"");
  ok = ok && WriteDword(key, L"NoModify", 1);
  ok = ok && WriteDword(key, L"NoRepair", 1);
  ok = ok && WriteDword(key, L"EstimatedSize",
                        FileSizeKb(appPath) + FileSizeKb(uninstallerPath));
  RegCloseKey(key);
  return ok;
}

Scope DefaultScope() {
  // If ZanBar is already installed for everyone, offer that again.
  return RecordedInstallLocation(Scope::Machine).empty() ? Scope::User : Scope::Machine;
}

bool InstallCore(Scope scope, std::wstring* error) {
  const std::wstring installDir = InstallDirectory(scope);
  if (installDir.empty()) {
    *error = L"Setup could not find the folder for this installation type.";
    return false;
  }
  const std::wstring appPath = installDir + L"\\" + kAppExe;
  const std::wstring uninstallerPath = installDir + L"\\" + kUninstallerExe;

  if (!StopZanBar()) {
    *error = L"ZanBar is running and did not close. Quit ZanBar from its menu or "
             L"tray icon, then try again.";
    return false;
  }
  if (!CreateDirectoryTree(installDir)) {
    *error = L"Setup could not create:\n" + installDir;
    return false;
  }
  if (!WriteResourceToFile(kAppPayload, appPath) ||
      !WriteResourceToFile(kUninstallerPayload, uninstallerPath)) {
    *error = L"Setup could not write ZanBar to:\n" + installDir;
    return false;
  }
  if (!CreateStartMenuShortcut(scope, appPath, installDir) ||
      !WriteUninstallEntry(scope, installDir, appPath, uninstallerPath)) {
    // Leave nothing half-installed behind.
    DeleteFileW(StartMenuShortcutPath(scope).c_str());
    DeleteFileW(appPath.c_str());
    DeleteFileW(uninstallerPath.c_str());
    RemoveDirectoryW(installDir.c_str());
    RegDeleteTreeW(UninstallRoot(scope), kUninstallKey);
    *error = scope == Scope::Machine
                 ? L"Setup could not add the shared Start menu shortcut or the "
                   L"Installed apps entry. Nothing was installed."
                 : L"Setup could not add the Start menu shortcut or the Installed "
                   L"apps entry. Nothing was installed.";
    return false;
  }
  return true;
}

bool QuietInstall(Scope scope, std::wstring* error) {
  if (scope == Scope::Machine && !IsElevated()) {
    *error = L"All-users installs need administrator rights. Run Setup as an "
             L"administrator, or omit /allusers to install for this account.";
    return false;
  }
  if (!InstallCore(scope, error)) return false;
  // Never start the bar elevated: it would then command other elevated apps,
  // which is not what an install should quietly decide.
  if (!IsElevated()) {
    const std::wstring installDir = InstallDirectory(scope);
    const std::wstring appPath = installDir + L"\\" + kAppExe;
    ShellExecuteW(nullptr, L"open", appPath.c_str(), nullptr, installDir.c_str(),
                  SW_SHOWNORMAL);
  }
  return true;
}

#else

bool DeleteTree(const std::wstring& directory) {
  WIN32_FIND_DATAW data{};
  HANDLE find = FindFirstFileW((directory + L"\\*").c_str(), &data);
  if (find != INVALID_HANDLE_VALUE) {
    do {
      if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0)
        continue;
      const std::wstring path = directory + L"\\" + data.cFileName;
      if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        DeleteTree(path);
        RemoveDirectoryW(path.c_str());
      } else {
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(path.c_str());
      }
    } while (FindNextFileW(find, &data));
    FindClose(find);
  }
  return RemoveDirectoryW(directory.c_str()) != FALSE;
}

// A running program cannot delete itself, so the uninstaller hands the folder
// to a temporary copy (--cleanup) that waits for this process to exit.
bool SpawnCleanup(const std::wstring& installDir) {
  wchar_t tempPath[MAX_PATH]{};
  if (!GetTempPathW(MAX_PATH, tempPath)) return false;
  const std::wstring helper =
      std::wstring(tempPath) + L"ZanBarUninstall-" +
      std::to_wstring(GetCurrentProcessId()) + L".exe";
  if (!CopyFileW(ModulePath().c_str(), helper.c_str(), FALSE)) return false;

  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  std::wstring command = L"\"" + helper + L"\" --cleanup \"" + installDir + L"\" " +
                         std::to_wstring(GetCurrentProcessId());
  std::vector<wchar_t> line(command.begin(), command.end());
  line.push_back(L'\0');
  // Run from %TEMP% so the install folder is not anyone's current directory.
  const BOOL started =
      CreateProcessW(helper.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr,
                     tempPath, &startup, &process);
  if (!started) {
    DeleteFileW(helper.c_str());
    return false;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}

// cmd.exe is part of Windows; it removes this temporary copy after the process
// has gone, which a running process cannot do for itself.
void DeleteHelperLater(const std::wstring& helper) {
  wchar_t systemDirectory[MAX_PATH]{};
  if (!GetSystemDirectoryW(systemDirectory, MAX_PATH)) return;
  const std::wstring cmdPath = std::wstring(systemDirectory) + L"\\cmd.exe";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESHOWWINDOW;
  startup.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION process{};
  std::wstring command = L"/c ping -n 2 127.0.0.1 >nul & del /f /q \"" + helper + L"\"";
  std::vector<wchar_t> line(command.begin(), command.end());
  line.push_back(L'\0');
  if (CreateProcessW(cmdPath.c_str(), line.data(), nullptr, nullptr, FALSE,
                     CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  }
}

int RunCleanup(const std::wstring& installDir, DWORD parentPid) {
  if (parentPid) {
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
    if (parent) {
      WaitForSingleObject(parent, 15000);
      CloseHandle(parent);
    }
  }
  bool removed = false;
  for (int attempt = 0; attempt < 10 && !removed; ++attempt) {
    removed = DeleteTree(installDir);
    if (!removed) Sleep(200);
  }
  if (!removed) MoveFileExW(ModulePath().c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
  else DeleteHelperLater(ModulePath());
  return removed ? 0 : 1;
}

void RemoveAutostartFrom(HKEY root, const std::wstring& installDir) {
  HKEY run = nullptr;
  if (RegOpenKeyExW(root, kRunKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &run) !=
      ERROR_SUCCESS)
    return;
  const wchar_t* values[] = {L"ZanBar", L"WinBar"};
  for (const wchar_t* name : values) {
    wchar_t command[1024]{};
    DWORD size = sizeof(command);
    DWORD type = 0;
    if (RegQueryValueExW(run, name, nullptr, &type, reinterpret_cast<BYTE*>(command),
                         &size) != ERROR_SUCCESS ||
        type != REG_SZ)
      continue;
    // Leave an autostart entry that points at a different copy alone.
    if (StrStrIW(command, installDir.c_str())) RegDeleteValueW(run, name);
  }
  RegCloseKey(run);
}

void RemoveAutostart(const std::wstring& installDir) {
  RemoveAutostartFrom(HKEY_CURRENT_USER, installDir);
  RemoveAutostartFrom(HKEY_LOCAL_MACHINE, installDir);
}

// Files are removed on exit, once no uninstaller executable is running from
// the install folder.
bool UninstallCore(Scope scope, std::wstring* error) {
  const std::wstring installDir = UninstallDirectory(scope);
  if (installDir.empty()) {
    *error = L"Run ZanBar-Uninstall.exe from the folder ZanBar was installed into, "
             L"or uninstall ZanBar from Installed apps.";
    return false;
  }
  if (!StopZanBar()) {
    *error = L"ZanBar is running and did not close. Quit ZanBar from its menu or "
             L"tray icon, then try again.";
    return false;
  }

  DeleteFileW(StartMenuShortcutPath(scope).c_str());
  RemoveAutostart(installDir);
  // Saved settings belong to each account; only the current one can be cleared.
  RegDeleteTreeW(HKEY_CURRENT_USER, kPrefsKey);
  RegDeleteTreeW(HKEY_CURRENT_USER, kLegacyPrefsKey);
  RegDeleteTreeW(UninstallRoot(scope), kUninstallKey);
  return true;
}

bool QuietUninstall(Scope scope, std::wstring* error) {
  if (scope == Scope::Machine && !IsElevated()) {
    *error = L"Removing an all-users installation needs administrator rights.";
    return false;
  }
  const std::wstring installDir = UninstallDirectory(scope);
  if (!UninstallCore(scope, error)) return false;
  if (!SpawnCleanup(installDir)) {
    *error = L"ZanBar was uninstalled, but its folder could not be removed:\n" +
             installDir;
    return false;
  }
  return true;
}

#endif

// ---------------------------------------------------------------------------
// The window both programs show. It follows ZanBar's own dark palette: a
// product header with the application icon, a short explanation, the folder
// being written to, and a single primary action.

enum class Step { Confirm, Working, Done, Error };

// Focus and hit ids: the two scope choices, then the action buttons.
constexpr int kChoiceUser = 0;
constexpr int kChoiceMachine = 1;
constexpr int kPrimary = 2;
constexpr int kSecondary = 3;

struct UiState {
  HINSTANCE instance = nullptr;
  HWND hwnd = nullptr;
  bool uninstall = false;
  bool elevated = false;
  Scope scope = Scope::User;
  Step step = Step::Confirm;
  std::wstring detail;
  std::wstring cleanupDir;
  std::wstring message;
  std::wstring version;
  int hot = -1;
  int pressed = -1;
  int focus = kPrimary;
  bool tracking = false;
  bool launched = false;
  bool handoff = false;
};

UiState gUi;

float ScaleFor(HWND hwnd) {
  const UINT dpi = hwnd ? GetDpiForWindow(hwnd) : GetDpiForSystem();
  return dpi > 0 ? dpi / 96.0f : 1.0f;
}

int Px(float value, float scale) { return (int)std::lround(value * scale); }

Gdiplus::Color Rgb(BYTE r, BYTE g, BYTE b) { return Gdiplus::Color(255, r, g, b); }

void AddRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius) {
  const float d = radius * 2.0f;
  path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
  path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 90.0f);
  path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.0f, 90.0f);
  path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.0f, 90.0f);
  path.CloseFigure();
}

void DrawTextBlock(Gdiplus::Graphics& g, const std::wstring& text, Gdiplus::Font& font,
                   const Gdiplus::RectF& box, Gdiplus::Color color,
                   Gdiplus::StringTrimming trimming = Gdiplus::StringTrimmingEllipsisWord) {
  Gdiplus::StringFormat format;
  format.SetAlignment(Gdiplus::StringAlignmentNear);
  format.SetLineAlignment(Gdiplus::StringAlignmentNear);
  format.SetTrimming(trimming);
  if (trimming != Gdiplus::StringTrimmingEllipsisWord)
    format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
  Gdiplus::SolidBrush brush(color);
  g.DrawString(text.c_str(), -1, &font, box, &format, &brush);
}

struct Layout {
  RECT userChoice{};
  RECT machineChoice{};
  bool choicesVisible = false;
  RECT primary{};
  RECT secondary{};
  bool primaryVisible = false;
  bool secondaryVisible = false;
};

std::wstring PrimaryLabel() {
  if (gUi.step == Step::Confirm) return gUi.uninstall ? L"Uninstall" : L"Install";
  if (gUi.step == Step::Working) return L"";
  return gUi.step == Step::Done && !gUi.uninstall ? L"Done" : L"Close";
}

Layout ComputeLayout(int width, int height, float scale) {
  Layout layout;
  if (gUi.step == Step::Working) return layout;
  const int pad = Px(28.0f, scale);
  const int buttonHeight = Px(36.0f, scale);
  const int primaryWidth = Px(128.0f, scale);
  const int secondaryWidth = Px(104.0f, scale);
  const int gap = Px(10.0f, scale);
  const int bottom = height - pad;
  layout.primary = RECT{width - pad - primaryWidth, bottom - buttonHeight,
                        width - pad, bottom};
  layout.primaryVisible = true;
  if (gUi.step == Step::Confirm) {
    layout.secondary = RECT{layout.primary.left - gap - secondaryWidth,
                            bottom - buttonHeight, layout.primary.left - gap, bottom};
    layout.secondaryVisible = true;
  }
  if (!gUi.uninstall && gUi.step == Step::Confirm) {
    const int choiceWidth = Px(124.0f, scale);
    const int choiceHeight = Px(34.0f, scale);
    const int y = Px(248.0f, scale);
    layout.userChoice = RECT{pad, y, pad + choiceWidth, y + choiceHeight};
    layout.machineChoice = RECT{pad + choiceWidth + gap, y,
                                pad + choiceWidth * 2 + gap, y + choiceHeight};
    layout.choicesVisible = true;
  }
  return layout;
}

int ButtonAt(HWND hwnd, int x, int y) {
  RECT client{};
  GetClientRect(hwnd, &client);
  const Layout layout = ComputeLayout(client.right, client.bottom, ScaleFor(hwnd));
  POINT point{x, y};
  if (layout.choicesVisible) {
    if (PtInRect(&layout.userChoice, point)) return kChoiceUser;
    if (PtInRect(&layout.machineChoice, point)) return kChoiceMachine;
  }
  if (layout.primaryVisible && PtInRect(&layout.primary, point)) return kPrimary;
  if (layout.secondaryVisible && PtInRect(&layout.secondary, point)) return kSecondary;
  return -1;
}

void DrawButton(Gdiplus::Graphics& g, const RECT& rect, const std::wstring& label,
                bool primary, bool hot, bool pressed, bool focused, bool selected,
                float scale) {
  const Gdiplus::RectF box((float)rect.left, (float)rect.top, (float)(rect.right - rect.left),
                           (float)(rect.bottom - rect.top));
  const float radius = 8.0f * scale;
  Gdiplus::Color fill;
  if (selected) {
    fill = pressed ? Rgb(7, 101, 196) : (hot ? Rgb(61, 156, 255) : Rgb(10, 132, 255));
  } else if (primary) {
    fill = pressed ? Rgb(7, 101, 196) : (hot ? Rgb(61, 156, 255) : Rgb(10, 132, 255));
  } else {
    fill = pressed ? Rgb(37, 37, 42) : (hot ? Rgb(54, 54, 60) : Rgb(45, 45, 50));
  }
  Gdiplus::GraphicsPath path;
  AddRoundRect(path, box, radius);
  Gdiplus::SolidBrush brush(fill);
  g.FillPath(&brush, &path);
  if (!selected && !primary) {
    Gdiplus::Pen border(Rgb(66, 66, 72), 1.0f * scale);
    g.DrawPath(&border, &path);
  }
  if (focused) {
    Gdiplus::RectF inner(box.X + 2.0f * scale, box.Y + 2.0f * scale,
                         box.Width - 4.0f * scale, box.Height - 4.0f * scale);
    Gdiplus::GraphicsPath ring;
    AddRoundRect(ring, inner, radius - 1.5f * scale);
    Gdiplus::Pen focusPen(selected || primary ? Rgb(224, 240, 255) : Rgb(126, 178, 255),
                          1.2f * scale);
    g.DrawPath(&focusPen, &ring);
  }
  Gdiplus::Font font(L"Segoe UI", 12.5f * scale, Gdiplus::FontStyleRegular,
                     Gdiplus::UnitPixel);
  Gdiplus::StringFormat format;
  format.SetAlignment(Gdiplus::StringAlignmentCenter);
  format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
  const bool bright = selected || primary;
  Gdiplus::SolidBrush text(bright ? Rgb(255, 255, 255) : Rgb(224, 224, 231));
  g.DrawString(label.c_str(), -1, &font, box, &format, &text);
}

void Paint(HWND hwnd, HDC dc) {
  RECT client{};
  GetClientRect(hwnd, &client);
  const float scale = ScaleFor(hwnd);
  const int width = client.right;
  const int height = client.bottom;
  if (width <= 0 || height <= 0) return;

  Gdiplus::Graphics g(dc);
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

  Gdiplus::SolidBrush background(Rgb(30, 30, 34));
  g.FillRectangle(&background, 0, 0, width, height);

  const int pad = Px(28.0f, scale);
  const int iconSize = Px(56.0f, scale);
  HICON icon = (HICON)LoadImageW(gUi.instance, MAKEINTRESOURCEW(kIconResource),
                                 IMAGE_ICON, iconSize, iconSize, LR_DEFAULTCOLOR);
  if (icon) {
    HDC iconDc = g.GetHDC();
    DrawIconEx(iconDc, pad, pad, icon, iconSize, iconSize, 0, nullptr, DI_NORMAL);
    g.ReleaseHDC(iconDc);
    DestroyIcon(icon);
  }

  Gdiplus::Font titleFont(L"Segoe UI", 23.0f * scale, Gdiplus::FontStyleBold,
                          Gdiplus::UnitPixel);
  Gdiplus::Font subtitleFont(L"Segoe UI", 12.5f * scale, Gdiplus::FontStyleRegular,
                             Gdiplus::UnitPixel);
  DrawTextBlock(g, kAppName, titleFont,
                Gdiplus::RectF((float)(pad + iconSize + Px(16.0f, scale)), (float)Px(26.0f, scale),
                               (float)(width - pad * 2 - iconSize - Px(16.0f, scale)),
                               (float)Px(34.0f, scale)),
                Rgb(242, 242, 246), Gdiplus::StringTrimmingEllipsisCharacter);
  const std::wstring subtitle =
      L"Version " + gUi.version + L"  \u00b7  macOS-style menu bar for Windows";
  DrawTextBlock(g, subtitle, subtitleFont,
                Gdiplus::RectF((float)(pad + iconSize + Px(16.0f, scale)), (float)Px(62.0f, scale),
                               (float)(width - pad * 2 - iconSize - Px(16.0f, scale)),
                               (float)Px(20.0f, scale)),
                Rgb(152, 152, 160), Gdiplus::StringTrimmingEllipsisCharacter);

  {
    Gdiplus::Pen divider(Rgb(54, 54, 60), 1.0f * scale);
    const float y = (float)Px(104.0f, scale);
    g.DrawLine(&divider, (float)pad, y, (float)(width - pad), y);
  }

  const float contentX = (float)pad;
  const float contentWidth = (float)(width - pad * 2);

  std::wstring heading;
  std::wstring body;
  std::wstring noteLabel;
  std::wstring footnote;
  bool showFootnote = false;
  switch (gUi.step) {
    case Step::Confirm:
      if (gUi.uninstall) {
        heading = L"Uninstall ZanBar";
        body = L"ZanBar and its Start menu shortcut will be removed from this PC. "
               L"Its autostart entry and saved settings are removed too.";
        noteLabel = L"Remove from";
        footnote = gUi.scope == Scope::Machine
                       ? L"This removes ZanBar for everyone on this PC and cannot be undone."
                       : L"This action cannot be undone.";
        showFootnote = true;
      } else {
        heading = L"Install ZanBar";
        body = L"ZanBar puts a menu bar at the top of every display and builds menus "
               L"for the app you are using.";
        noteLabel = L"Install for";
        footnote = gUi.scope == Scope::Machine
                       ? L"Installs for everyone on this PC. Windows will ask for "
                         L"administrator approval."
                       : L"Installs for this Windows account only. No administrator "
                         L"rights are needed.";
        showFootnote = true;
      }
      break;
    case Step::Working:
      heading = gUi.uninstall ? L"Removing ZanBar\u2026" : L"Installing ZanBar\u2026";
      body = gUi.uninstall ? L"Removing files, shortcut and saved settings."
                           : L"Writing files and adding the Start menu shortcut.";
      break;
    case Step::Done:
      heading = gUi.uninstall ? L"ZanBar was uninstalled" : L"ZanBar is installed";
      body = gUi.uninstall
                 ? L"Its files, shortcut, autostart entry and saved settings have "
                   L"been removed."
                 : (gUi.launched
                        ? L"ZanBar is running now. Start it from the Start menu "
                          L"whenever you need it."
                        : L"Start ZanBar from the Start menu whenever you need it.");
      if (!gUi.uninstall) {
        footnote = gUi.scope == Scope::Machine
                       ? L"ZanBar is installed for everyone on this PC. You can remove "
                         L"it at any time from Installed apps."
                       : L"You can remove it at any time from Installed apps.";
        showFootnote = true;
      }
      break;
    case Step::Error:
      heading = gUi.uninstall ? L"Uninstall could not finish" : L"Setup could not finish";
      body = gUi.message;
      break;
  }

  Gdiplus::Font headingFont(L"Segoe UI", 16.5f * scale, Gdiplus::FontStyleBold,
                            Gdiplus::UnitPixel);
  DrawTextBlock(g, heading, headingFont,
                Gdiplus::RectF(contentX, (float)Px(122.0f, scale), contentWidth,
                               (float)Px(24.0f, scale)),
                Rgb(240, 240, 245), Gdiplus::StringTrimmingEllipsisCharacter);

  Gdiplus::Font bodyFont(L"Segoe UI", 12.5f * scale, Gdiplus::FontStyleRegular,
                         Gdiplus::UnitPixel);
  DrawTextBlock(g, body, bodyFont,
                Gdiplus::RectF(contentX, (float)Px(154.0f, scale), contentWidth,
                               (float)Px(66.0f, scale)),
                Rgb(213, 213, 220));

  if (gUi.step == Step::Working) {
    const Gdiplus::RectF track(contentX, (float)Px(224.0f, scale), contentWidth,
                               (float)Px(6.0f, scale));
    Gdiplus::GraphicsPath trackPath;
    AddRoundRect(trackPath, track, 3.0f * scale);
    Gdiplus::SolidBrush trackBrush(Rgb(52, 52, 58));
    g.FillPath(&trackBrush, &trackPath);

    const Gdiplus::RectF sweep(contentX + contentWidth * 0.28f, track.Y,
                               contentWidth * 0.38f, track.Height);
    Gdiplus::GraphicsPath sweepPath;
    AddRoundRect(sweepPath, sweep, 3.0f * scale);
    Gdiplus::SolidBrush sweepBrush(Rgb(10, 132, 255));
    g.FillPath(&sweepBrush, &sweepPath);
  }

  if (gUi.step == Step::Confirm) {
    Gdiplus::Font labelFont(L"Segoe UI", 11.0f * scale, Gdiplus::FontStyleRegular,
                            Gdiplus::UnitPixel);
    DrawTextBlock(g, noteLabel, labelFont,
                  Gdiplus::RectF(contentX, (float)Px(226.0f, scale), contentWidth,
                                 (float)Px(16.0f, scale)),
                  Rgb(148, 148, 156), Gdiplus::StringTrimmingEllipsisCharacter);
    if (!gUi.uninstall) {
      const Layout layout = ComputeLayout(width, height, scale);
      DrawButton(g, layout.userChoice, L"Just me", false, gUi.hot == kChoiceUser,
                 gUi.pressed == kChoiceUser, gUi.focus == kChoiceUser,
                 gUi.scope == Scope::User, scale);
      DrawButton(g, layout.machineChoice, L"All users", false,
                 gUi.hot == kChoiceMachine, gUi.pressed == kChoiceMachine,
                 gUi.focus == kChoiceMachine, gUi.scope == Scope::Machine, scale);
    }
    const int pathY = gUi.uninstall ? 244 : 292;
    Gdiplus::Font valueFont(L"Segoe UI", 12.5f * scale, Gdiplus::FontStyleRegular,
                            Gdiplus::UnitPixel);
    DrawTextBlock(g, gUi.detail, valueFont,
                  Gdiplus::RectF(contentX, (float)Px((float)pathY, scale), contentWidth,
                                 (float)Px(18.0f, scale)),
                  Rgb(235, 235, 240), Gdiplus::StringTrimmingEllipsisPath);
  }

  if (showFootnote) {
    Gdiplus::Font noteFont(L"Segoe UI", 11.0f * scale, Gdiplus::FontStyleRegular,
                           Gdiplus::UnitPixel);
    const int footnoteY = gUi.step == Step::Confirm ? 320 : 300;
    DrawTextBlock(g, footnote, noteFont,
                  Gdiplus::RectF(contentX, (float)Px((float)footnoteY, scale),
                                 contentWidth, (float)Px(32.0f, scale)),
                  Rgb(126, 126, 134));
  }

  const Layout layout = ComputeLayout(width, height, scale);
  if (layout.primaryVisible) {
    DrawButton(g, layout.primary, PrimaryLabel(), true, gUi.hot == kPrimary,
               gUi.pressed == kPrimary, gUi.focus == kPrimary, false, scale);
  }
  if (layout.secondaryVisible) {
    DrawButton(g, layout.secondary, L"Cancel", false, gUi.hot == kSecondary,
               gUi.pressed == kSecondary, gUi.focus == kSecondary, false, scale);
  }
}

void LaunchInstalledApp() {
  const std::wstring installDir = InstallDirectory(gUi.scope);
  const std::wstring appPath = installDir + L"\\" + kAppExe;
  ShellExecuteW(nullptr, L"open", appPath.c_str(), nullptr, installDir.c_str(),
                SW_SHOWNORMAL);
}

void BeginWork(HWND hwnd) {
  // All-users installs and machine-wide removals need the elevated copy; this
  // window closes and the elevated copy shows progress and result.
  if (!gUi.elevated && gUi.scope == Scope::Machine) {
    std::wstring error;
    if (!RelaunchElevated(L"--elevated", &error)) {
      gUi.step = Step::Error;
      gUi.message = error;
      InvalidateRect(hwnd, nullptr, FALSE);
      return;
    }
    gUi.handoff = true;
    DestroyWindow(hwnd);
    return;
  }

  gUi.step = Step::Working;
  gUi.hot = -1;
  gUi.pressed = -1;
  gUi.focus = kPrimary;
  InvalidateRect(hwnd, nullptr, FALSE);
  UpdateWindow(hwnd);

  std::wstring error;
  bool ok = false;
#ifdef ZANBAR_UNINSTALLER
  ok = UninstallCore(gUi.scope, &error);
  if (ok) gUi.cleanupDir = gUi.detail;
#else
  ok = InstallCore(gUi.scope, &error);
  if (ok && !gUi.elevated) {
    // Launching from an elevated process would start the bar elevated too.
    LaunchInstalledApp();
    gUi.launched = true;
  }
#endif
  if (ok) {
    gUi.step = Step::Done;
  } else {
    gUi.step = Step::Error;
    gUi.message = error;
  }
  InvalidateRect(hwnd, nullptr, FALSE);
  UpdateWindow(hwnd);
}

std::vector<int> FocusOrder() {
  std::vector<int> order;
  if (gUi.step == Step::Confirm) {
    if (!gUi.uninstall) {
      order.push_back(kChoiceUser);
      order.push_back(kChoiceMachine);
    }
    order.push_back(kPrimary);
    order.push_back(kSecondary);
  } else {
    order.push_back(kPrimary);
  }
  return order;
}

void ActivateButton(HWND hwnd, int id) {
  if (gUi.step == Step::Working) return;
  if (gUi.step == Step::Confirm) {
    if (id == kChoiceUser || id == kChoiceMachine) {
      if (!gUi.uninstall) {
        gUi.scope = id == kChoiceMachine ? Scope::Machine : Scope::User;
        gUi.detail = InstallDirectory(gUi.scope);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return;
    }
    if (id == kSecondary) {
      DestroyWindow(hwnd);
      return;
    }
    if (id == kPrimary) {
      BeginWork(hwnd);
      return;
    }
    return;
  }
  if (gUi.step == Step::Done || gUi.step == Step::Error) DestroyWindow(hwnd);
}

void UpdateHover(HWND hwnd, int x, int y) {
  if (!gUi.tracking) {
    TRACKMOUSEEVENT track{};
    track.cbSize = sizeof(track);
    track.dwFlags = TME_LEAVE;
    track.hwndTrack = hwnd;
    TrackMouseEvent(&track);
    gUi.tracking = true;
  }
  const int hot = ButtonAt(hwnd, x, y);
  if (hot != gUi.hot) {
    gUi.hot = hot;
    InvalidateRect(hwnd, nullptr, FALSE);
  }
}

void OnKeyDown(HWND hwnd, WPARAM key) {
  if (gUi.step == Step::Working) return;
  switch (key) {
    case VK_TAB: {
      const std::vector<int> order = FocusOrder();
      auto it = std::find(order.begin(), order.end(), gUi.focus);
      const size_t position =
          it == order.end() ? 0 : (size_t)(it - order.begin() + 1) % order.size();
      gUi.focus = order[position];
      InvalidateRect(hwnd, nullptr, FALSE);
      break;
    }
    case VK_RETURN:
    case VK_SPACE:
      ActivateButton(hwnd, gUi.focus);
      break;
    case VK_ESCAPE:
      DestroyWindow(hwnd);
      break;
    default:
      break;
  }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_CREATE:
      gUi.hwnd = hwnd;
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT paint{};
      HDC dc = BeginPaint(hwnd, &paint);
      Paint(hwnd, dc);
      EndPaint(hwnd, &paint);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_MOUSEMOVE:
      UpdateHover(hwnd, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      return 0;
    case WM_MOUSELEAVE:
      gUi.tracking = false;
      gUi.hot = -1;
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_SETCURSOR: {
      if (LOWORD(lParam) == HTCLIENT) {
        POINT cursor{};
        GetCursorPos(&cursor);
        ScreenToClient(hwnd, &cursor);
        if (ButtonAt(hwnd, cursor.x, cursor.y) >= 0) {
          SetCursor(LoadCursorW(nullptr, IDC_HAND));
          return TRUE;
        }
      }
      break;
    }
    case WM_LBUTTONDOWN: {
      const int button = ButtonAt(hwnd, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      if (button >= 0) {
        gUi.pressed = button;
        SetCapture(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      const int pressed = gUi.pressed;
      gUi.pressed = -1;
      ReleaseCapture();
      if (pressed >= 0) {
        const int button = ButtonAt(hwnd, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        InvalidateRect(hwnd, nullptr, FALSE);
        if (button == pressed) ActivateButton(hwnd, pressed);
      }
      return 0;
    }
    case WM_KEYDOWN:
      OnKeyDown(hwnd, wParam);
      return 0;
    case WM_DPICHANGED: {
      const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
      if (suggested) {
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left,
                     suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
      }
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_CLOSE:
      if (gUi.step == Step::Working) return 0;
      DestroyWindow(hwnd);
      return 0;
#ifdef ZANBAR_UNINSTALLER
    case WM_DESTROY:
      // Files can only go once this executable has exited, so start the helper
      // as the window closes, not while the result is on screen.
      if (!gUi.cleanupDir.empty()) {
        SpawnCleanup(gUi.cleanupDir);
        gUi.cleanupDir.clear();
      }
      PostQuitMessage(0);
      return 0;
#else
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
#endif
    default:
      break;
  }
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

bool HasArgument(LPWSTR* arguments, int count, const wchar_t* name) {
  if (!arguments) return false;
  for (int i = 1; i < count; ++i) {
    if (_wcsicmp(arguments[i], name) == 0) return true;
  }
  return false;
}

int RunWindow(HINSTANCE instance, bool uninstall, bool elevatedStart,
              bool allUsersRequested) {
  gUi.instance = instance;
  gUi.uninstall = uninstall;
  gUi.elevated = IsElevated();
  gUi.version = FileVersionOf(ModulePath());
  if (uninstall) {
    gUi.scope = elevatedStart ? Scope::Machine : OwnScope();
  } else {
#ifdef ZANBAR_UNINSTALLER
    // Only the Setup build offers a choice of scope.
    gUi.scope = Scope::Machine;
    (void)allUsersRequested;
#else
    gUi.scope = elevatedStart ? Scope::Machine
                              : (allUsersRequested ? Scope::Machine : DefaultScope());
#endif
  }
  gUi.detail = uninstall ? UninstallDirectory(gUi.scope)
                         : InstallDirectory(gUi.scope);
  if (gUi.detail.empty()) {
    gUi.step = Step::Error;
    gUi.message =
        uninstall
            ? L"Run ZanBar-Uninstall.exe from the folder ZanBar was installed into, "
              L"or uninstall ZanBar from Installed apps."
            : L"Setup could not find the folder for this installation type.";
  }

  const bool autoStart = elevatedStart && gUi.elevated;
  if (autoStart) gUi.step = Step::Working;

  Gdiplus::GdiplusStartupInput startupInput;
  ULONG_PTR gdiplusToken = 0;
  if (Gdiplus::GdiplusStartup(&gdiplusToken, &startupInput, nullptr) != Gdiplus::Ok)
    return 1;

  WNDCLASSEXW windowClass{};
  windowClass.cbSize = sizeof(windowClass);
  windowClass.style = CS_HREDRAW | CS_VREDRAW;
  windowClass.lpfnWndProc = &WindowProc;
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  windowClass.hbrBackground = CreateSolidBrush(RGB(30, 30, 34));
  windowClass.lpszClassName = kWindowClass;
  windowClass.hIcon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(kIconResource),
                                       IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
  windowClass.hIconSm = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(kIconResource),
                                         IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
  RegisterClassExW(&windowClass);

  const float scale = GetDpiForSystem() > 0 ? GetDpiForSystem() / 96.0f : 1.0f;
  RECT frame{0, 0, Px(600.0f, scale), Px(430.0f, scale)};
  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
  AdjustWindowRectExForDpi(&frame, style, FALSE, 0, GetDpiForSystem());
  const int windowWidth = frame.right - frame.left;
  const int windowHeight = frame.bottom - frame.top;

  POINT cursor{};
  GetCursorPos(&cursor);
  MONITORINFO monitor{};
  monitor.cbSize = sizeof(monitor);
  GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &monitor);
  const RECT work = monitor.rcWork;
  const int x = work.left + (work.right - work.left - windowWidth) / 2;
  const int y = work.top + (work.bottom - work.top - windowHeight) / 2;

  HWND hwnd = CreateWindowExW(0, kWindowClass,
                              uninstall ? L"ZanBar Uninstall" : L"ZanBar Setup", style,
                              x, y, windowWidth, windowHeight, nullptr, nullptr,
                              instance, nullptr);
  if (!hwnd) {
    Gdiplus::GdiplusShutdown(gdiplusToken);
    return 1;
  }

  // Ask Windows 10 and 11 for a dark title bar so the frame matches the content.
  BOOL darkTitle = TRUE;
  DwmSetWindowAttribute(hwnd, 20, &darkTitle, sizeof(darkTitle));
  DwmSetWindowAttribute(hwnd, 19, &darkTitle, sizeof(darkTitle));

  ShowWindow(hwnd, SW_SHOW);
  UpdateWindow(hwnd);
  if (autoStart) BeginWork(hwnd);

  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }

  Gdiplus::GdiplusShutdown(gdiplusToken);
  return 0;
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
  int argumentCount = 0;
  LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);

#ifdef ZANBAR_UNINSTALLER
  if (arguments && argumentCount >= 4 && _wcsicmp(arguments[1], L"--cleanup") == 0) {
    const std::wstring directory = arguments[2];
    const DWORD parent = (DWORD)std::wcstoul(arguments[3], nullptr, 10);
    LocalFree(arguments);
    return RunCleanup(directory, parent);
  }
#endif
  const bool quiet = HasArgument(arguments, argumentCount, L"/quiet");
  const bool allUsers = HasArgument(arguments, argumentCount, L"/allusers");
  const bool elevatedStart = HasArgument(arguments, argumentCount, L"--elevated");
  LocalFree(arguments);

  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  int result = 0;
  if (quiet) {
    std::wstring error;
#ifdef ZANBAR_UNINSTALLER
    if (!QuietUninstall(OwnScope(), &error)) result = 1;
#else
    if (!QuietInstall(allUsers ? Scope::Machine : Scope::User, &error)) result = 1;
#endif
  } else {
#ifdef ZANBAR_UNINSTALLER
    result = RunWindow(instance, true, elevatedStart, false);
#else
    result = RunWindow(instance, false, elevatedStart, allUsers);
#endif
  }

  if (SUCCEEDED(com)) CoUninitialize();
  return result;
}
