// ZanBar Setup and Uninstall.
//
// One source builds two programs that need nothing beyond Windows itself:
//   ZanBar-Setup.exe      carries ZanBar.exe and the uninstaller as resources,
//                         so installing needs no network and no extra files.
//   ZanBar-Uninstall.exe  removes an installed copy together with its Start
//                         menu shortcut, autostart entry, Installed-apps entry
//                         and saved settings.
//
// Both install per user and need no administrator rights: the files go to
// %LOCALAPPDATA%\Programs\ZanBar.

#include <windows.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winver.h>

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

// Resource ids from setup.rc.
constexpr int kAppPayload = 1;
constexpr int kUninstallerPayload = 2;

void Say(const std::wstring& text, UINT icon) {
  MessageBoxW(nullptr, text.c_str(), kAppName, MB_OK | icon);
}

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

std::wstring InstallDirectory() {
  const std::wstring local = KnownFolder(FOLDERID_LocalAppData);
  if (local.empty()) return L"";
  return local + L"\\Programs\\ZanBar";
}

std::wstring StartMenuShortcutPath() {
  const std::wstring programs = KnownFolder(FOLDERID_Programs);
  if (programs.empty()) return L"";
  return programs + L"\\ZanBar.lnk";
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

bool CreateStartMenuShortcut(const std::wstring& target, const std::wstring& workingDirectory) {
  const std::wstring path = StartMenuShortcutPath();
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
bool WriteUninstallEntry(const std::wstring& installDir, const std::wstring& appPath,
                         const std::wstring& uninstallerPath) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_SET_VALUE,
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

int RunInstall(bool quiet) {
  const std::wstring installDir = InstallDirectory();
  if (installDir.empty()) {
    if (!quiet) Say(L"Setup could not find your local application folder.", MB_ICONERROR);
    return 1;
  }
  const std::wstring appPath = installDir + L"\\" + kAppExe;
  const std::wstring uninstallerPath = installDir + L"\\" + kUninstallerExe;

  if (!quiet) {
    const std::wstring prompt =
        L"Install ZanBar for this user?\n\nFolder:\n" + installDir +
        L"\n\nA Start menu shortcut and an entry in Installed apps are added.\n"
        L"No administrator rights are needed.";
    if (MessageBoxW(nullptr, prompt.c_str(), L"ZanBar Setup",
                    MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
      return 0;
  }

  if (!StopZanBar()) {
    if (!quiet)
      Say(L"ZanBar is running and did not close.\n\n"
          L"Quit ZanBar from its menu or its tray icon, then run Setup again.",
          MB_ICONERROR);
    return 1;
  }

  if (!CreateDirectoryTree(installDir)) {
    if (!quiet)
      Say(L"Setup could not create:\n\n" + installDir, MB_ICONERROR);
    return 1;
  }
  if (!WriteResourceToFile(kAppPayload, appPath) ||
      !WriteResourceToFile(kUninstallerPayload, uninstallerPath)) {
    if (!quiet)
      Say(L"Setup could not write ZanBar to:\n\n" + installDir, MB_ICONERROR);
    return 1;
  }

  if (!CreateStartMenuShortcut(appPath, installDir) ||
      !WriteUninstallEntry(installDir, appPath, uninstallerPath)) {
    // Leave nothing half-installed behind.
    DeleteFileW(appPath.c_str());
    DeleteFileW(uninstallerPath.c_str());
    RemoveDirectoryW(installDir.c_str());
    RegDeleteTreeW(HKEY_CURRENT_USER, kUninstallKey);
    if (!quiet)
      Say(L"Setup could not create the Start menu shortcut or the Installed "
          L"apps entry.\n\nNothing was installed.",
          MB_ICONERROR);
    return 1;
  }

  ShellExecuteW(nullptr, L"open", appPath.c_str(), nullptr, installDir.c_str(),
                SW_SHOWNORMAL);
  if (!quiet) {
    Say(L"ZanBar is installed and running.\n\n"
        L"Start it from the Start menu whenever you want it back. To remove it, "
        L"use Installed apps or run:\n" +
            uninstallerPath,
        MB_ICONINFORMATION);
  }
  return 0;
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

std::wstring InstalledFolderFromRegistry() {
  wchar_t buffer[1024]{};
  DWORD size = sizeof(buffer);
  if (RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ,
                   nullptr, buffer, &size) != ERROR_SUCCESS)
    return L"";
  return buffer;
}

// Only ever a folder Setup owns: the uninstaller's own folder when Windows
// lists it as the install folder, so a copy run from somewhere else (Downloads,
// for example) can never delete that folder's contents.
std::wstring UninstallDirectory() {
  const std::wstring selfDir = DirectoryOf(ModulePath());
  if (selfDir.empty()) return L"";
  const std::wstring recorded = InstalledFolderFromRegistry();
  if (!recorded.empty() && _wcsicmp(recorded.c_str(), selfDir.c_str()) == 0)
    return recorded;
  if (_wcsicmp(selfDir.c_str(), InstallDirectory().c_str()) == 0) return selfDir;
  return L"";
}

void RemoveAutostart(const std::wstring& installDir) {
  HKEY run = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                    &run) != ERROR_SUCCESS)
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

int RunUninstall(bool quiet) {
  const std::wstring installDir = UninstallDirectory();
  if (installDir.empty()) {
    if (!quiet)
      Say(L"Run " + std::wstring(kUninstallerExe) +
              L" from the folder ZanBar was installed into,\n\nor uninstall "
              L"ZanBar from Installed apps.",
          MB_ICONERROR);
    return 1;
  }

  if (!quiet) {
    const std::wstring prompt =
        L"Uninstall ZanBar?\n\nThis removes ZanBar from:\n" + installDir +
        L"\n\nIts Start menu shortcut, autostart entry, Installed apps entry and "
        L"saved settings are removed too.";
    if (MessageBoxW(nullptr, prompt.c_str(), L"ZanBar Uninstall",
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
      return 0;
  }

  if (!StopZanBar()) {
    if (!quiet)
      Say(L"ZanBar is running and did not close.\n\nQuit ZanBar from its menu or "
          L"its tray icon, then run the uninstaller again.",
          MB_ICONERROR);
    return 1;
  }

  DeleteFileW(StartMenuShortcutPath().c_str());
  RemoveAutostart(installDir);
  RegDeleteTreeW(HKEY_CURRENT_USER, kPrefsKey);
  RegDeleteTreeW(HKEY_CURRENT_USER, kLegacyPrefsKey);
  RegDeleteTreeW(HKEY_CURRENT_USER, kUninstallKey);

  if (!SpawnCleanup(installDir)) {
    if (!quiet)
      Say(L"ZanBar was uninstalled, but its folder could not be removed:\n\n" +
              installDir,
          MB_ICONERROR);
    return 1;
  }
  if (!quiet) Say(L"ZanBar was uninstalled.", MB_ICONINFORMATION);
  return 0;
}

#endif

bool HasArgument(LPWSTR* arguments, int count, const wchar_t* name) {
  if (!arguments) return false;
  for (int i = 1; i < count; ++i) {
    if (_wcsicmp(arguments[i], name) == 0) return true;
  }
  return false;
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
  int argumentCount = 0;
  LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);

#ifdef ZANBAR_UNINSTALLER
  if (arguments && argumentCount >= 4 && _wcsicmp(arguments[1], L"--cleanup") == 0) {
    const std::wstring directory = arguments[2];
    const DWORD parent = (DWORD)std::wcstoul(arguments[3], nullptr, 10);
    LocalFree(arguments);
    return RunCleanup(directory, parent);
  }
  const bool quiet = HasArgument(arguments, argumentCount, L"/quiet");
  LocalFree(arguments);
  return RunUninstall(quiet);
#else
  const bool quiet = HasArgument(arguments, argumentCount, L"/quiet");
  LocalFree(arguments);
  const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const int result = RunInstall(quiet);
  if (SUCCEEDED(com)) CoUninitialize();
  return result;
#endif
}
