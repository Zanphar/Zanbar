#include "system.h"

#include <d3d9types.h>
#include <bluetoothapis.h>
#include <dxva2api.h>
#include <highlevelmonitorconfigurationapi.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <physicalmonitorenumerationapi.h>
#include <powrprof.h>
#include <propsys.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wlanapi.h>

#include <cstdio>
#include <cwchar>
#include <iterator>
#include <unordered_map>
#include <utility>
#include <vector>

namespace wb {
namespace {

std::wstring ReadRegString(HKEY root, const wchar_t* subkey, const wchar_t* value) {
  wchar_t buffer[512]{};
  DWORD size = sizeof(buffer);
  if (RegGetValueW(root, subkey, value, RRF_RT_REG_SZ, nullptr, buffer, &size) !=
      ERROR_SUCCESS)
    return L"";
  return buffer;
}

std::wstring FileDescription(const std::wstring& path) {
  static std::unordered_map<std::wstring, std::wstring> cache;
  auto found = cache.find(path);
  if (found != cache.end()) return found->second;

  std::wstring result;
  DWORD ignoredHandle = 0;
  const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignoredHandle);
  if (size > 0) {
    std::vector<BYTE> data(size);
    if (GetFileVersionInfoW(path.c_str(), 0, size, data.data())) {
      WORD language = 0x0409;
      WORD codePage = 0x04B0;
      void* translation = nullptr;
      UINT translationSize = 0;
      if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", &translation,
                         &translationSize) &&
          translationSize >= sizeof(WORD) * 2) {
        language = static_cast<WORD*>(translation)[0];
        codePage = static_cast<WORD*>(translation)[1];
      }
      auto query = [&](const wchar_t* field) -> std::wstring {
        wchar_t sub[96];
        swprintf(sub, 96, L"\\StringFileInfo\\%04x%04x\\%ls", language, codePage, field);
        void* value = nullptr;
        UINT valueSize = 0;
        if (VerQueryValueW(data.data(), sub, &value, &valueSize) && value &&
            valueSize > sizeof(wchar_t)) {
          return Trim(static_cast<const wchar_t*>(value));
        }
        return L"";
      };
      result = query(L"FileDescription");
      if (result.empty()) result = query(L"ProductName");
    }
  }
  cache[path] = result;
  return result;
}

std::wstring FileStem(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  std::wstring name = slash == std::wstring::npos ? path : path.substr(slash + 1);
  const size_t dot = name.find_last_of(L'.');
  if (dot != std::wstring::npos) name = name.substr(0, dot);
  return name;
}

bool EnablePrivilege(const wchar_t* name) {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY,
                        &token))
    return false;
  LUID luid{};
  bool ok = false;
  if (LookupPrivilegeValueW(nullptr, name, &luid)) {
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Luid = luid;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    ok = AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr) != 0 &&
         GetLastError() == ERROR_SUCCESS;
  }
  CloseHandle(token);
  return ok;
}

const CLSID kMMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C,
    {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};

IMMDeviceEnumerator* gEnumerator = nullptr;
IAudioEndpointVolume* gEndpoint = nullptr;

IMMDeviceEnumerator* DeviceEnumerator() {
  if (!gEnumerator) {
    CoCreateInstance(kMMDeviceEnumerator, nullptr, CLSCTX_ALL,
                     IID_PPV_ARGS(&gEnumerator));
  }
  return gEnumerator;
}

IAudioEndpointVolume* EndpointFor(EDataFlow flow, ERole role, bool reset) {
  IAudioEndpointVolume*& cached = gEndpoint;
  if (reset) {
    if (cached) {
      cached->Release();
      cached = nullptr;
    }
  }
  if (cached) return cached;
  IMMDeviceEnumerator* enumerator = DeviceEnumerator();
  if (!enumerator) return nullptr;
  IMMDevice* device = nullptr;
  if (FAILED(enumerator->GetDefaultAudioEndpoint(flow, role, &device)) || !device)
    return nullptr;
  IAudioEndpointVolume* endpoint = nullptr;
  const HRESULT hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                      (void**)&endpoint);
  device->Release();
  if (FAILED(hr) || !endpoint) return nullptr;
  cached = endpoint;
  return cached;
}

IAudioEndpointVolume* AudioEndpoint(bool reset = false) {
  return EndpointFor(eRender, eMultimedia, reset);
}

// Windows keeps separate defaults for console, multimedia and communications.
// They are usually the same device, but a headset can be selected only for
// calls, leaving the normal input on another microphone. Collect every
// distinct default so mute/unmute covers whichever role an app chooses.
struct CaptureEndpointList {
  std::vector<IAudioEndpointVolume*> items;
  CaptureEndpointList() = default;
  CaptureEndpointList(const CaptureEndpointList&) = delete;
  CaptureEndpointList& operator=(const CaptureEndpointList&) = delete;
  CaptureEndpointList(CaptureEndpointList&& other) noexcept : items(std::move(other.items)) {}
  CaptureEndpointList& operator=(CaptureEndpointList&& other) noexcept {
    if (this != &other) {
      for (IAudioEndpointVolume* endpoint : items) endpoint->Release();
      items = std::move(other.items);
    }
    return *this;
  }
  ~CaptureEndpointList() {
    for (IAudioEndpointVolume* endpoint : items) endpoint->Release();
  }
};

CaptureEndpointList DefaultCaptureEndpoints() {
  CaptureEndpointList list;
  IMMDeviceEnumerator* enumerator = DeviceEnumerator();
  if (!enumerator) return list;
  std::vector<std::wstring> seen;
  const ERole roles[] = {eConsole, eMultimedia, eCommunications};
  for (ERole role : roles) {
    IMMDevice* device = nullptr;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, role, &device)) || !device)
      continue;
    LPWSTR rawId = nullptr;
    std::wstring id;
    if (SUCCEEDED(device->GetId(&rawId)) && rawId) {
      id.assign(rawId);
      CoTaskMemFree(rawId);
    }
    bool duplicate = false;
    for (const std::wstring& seenId : seen) {
      if (!id.empty() && seenId == id) {
        duplicate = true;
        break;
      }
    }
    if (id.empty() || duplicate) {
      device->Release();
      continue;
    }
    seen.push_back(id);
    IAudioEndpointVolume* endpoint = nullptr;
    const HRESULT hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                        (void**)&endpoint);
    device->Release();
    if (SUCCEEDED(hr) && endpoint) list.items.push_back(endpoint);
  }
  return list;
}

// PKEY_Device_FriendlyName. Spelling it out avoids depending on a propsys
// header constant that older MinGW-w64 packages do not ship.
const PROPERTYKEY kDeviceFriendlyName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
    14};

std::wstring DeviceFriendlyName(IMMDevice* device) {
  IPropertyStore* store = nullptr;
  if (FAILED(device->OpenPropertyStore(STGM_READ, &store)) || !store) return L"";
  PROPVARIANT value;
  PropVariantInit(&value);
  std::wstring name;
  if (SUCCEEDED(store->GetValue(kDeviceFriendlyName, &value)) &&
      value.vt == VT_LPWSTR && value.pwszVal)
    name = value.pwszVal;
  PropVariantClear(&value);
  store->Release();
  return name;
}

// A chosen device that has been unplugged falls back to the Windows defaults so
// the shortcut keeps working instead of silently doing nothing.
CaptureEndpointList CaptureEndpointsFor(const std::wstring& deviceId) {
  if (deviceId.empty()) return DefaultCaptureEndpoints();
  CaptureEndpointList list;
  IMMDeviceEnumerator* enumerator = DeviceEnumerator();
  if (!enumerator) return DefaultCaptureEndpoints();
  IMMDevice* device = nullptr;
  if (SUCCEEDED(enumerator->GetDevice(deviceId.c_str(), &device)) && device) {
    DWORD state = 0;
    if (SUCCEEDED(device->GetState(&state)) && state == DEVICE_STATE_ACTIVE) {
      IAudioEndpointVolume* endpoint = nullptr;
      if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL,
                                     nullptr, (void**)&endpoint)) &&
          endpoint)
        list.items.push_back(endpoint);
    }
    device->Release();
  }
  if (list.items.empty()) return DefaultCaptureEndpoints();
  return list;
}

HANDLE gMonitorHandle = nullptr;
DWORD gMonitorMinimum = 0;
DWORD gMonitorMaximum = 100;
bool gMonitorScanned = false;

void ReleasePhysicalMonitor() {
  if (gMonitorHandle) {
    DestroyPhysicalMonitor(gMonitorHandle);
    gMonitorHandle = nullptr;
  }
}

BOOL CALLBACK ScanMonitorCallback(HMONITOR monitor, HDC, LPRECT, LPARAM) {
  DWORD count = 0;
  if (!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, &count) || count == 0)
    return TRUE;
  std::vector<PHYSICAL_MONITOR> monitors(count);
  if (!GetPhysicalMonitorsFromHMONITOR(monitor, count, monitors.data())) return TRUE;
  for (DWORD i = 0; i < count; ++i) {
    DWORD minimum = 0, current = 0, maximum = 0;
    if (GetMonitorBrightness(monitors[i].hPhysicalMonitor, &minimum, &current, &maximum)) {
      gMonitorHandle = monitors[i].hPhysicalMonitor;
      gMonitorMinimum = minimum;
      gMonitorMaximum = maximum;
      for (DWORD j = 0; j < count; ++j) {
        if (j != i) DestroyPhysicalMonitor(monitors[j].hPhysicalMonitor);
      }
      return FALSE;
    }
  }
  for (DWORD i = 0; i < count; ++i)
    DestroyPhysicalMonitor(monitors[i].hPhysicalMonitor);
  return TRUE;
}

bool ScanPhysicalMonitor(bool force = false) {
  if (force) {
    ReleasePhysicalMonitor();
    gMonitorScanned = false;
  }
  if (gMonitorScanned) return gMonitorHandle != nullptr;
  gMonitorScanned = true;
  EnumDisplayMonitors(nullptr, nullptr, ScanMonitorCallback, 0);
  return gMonitorHandle != nullptr;
}

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"ZanBar";
constexpr wchar_t kLegacyRunValue[] = L"WinBar";

std::wstring StartupCommand() { return L"\"" + ExePath() + L"\""; }

std::wstring ReadRunValue(const wchar_t* name) {
  DWORD bytes = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, name, RRF_RT_REG_SZ, nullptr,
                   nullptr, &bytes) != ERROR_SUCCESS ||
      bytes < sizeof(wchar_t))
    return L"";
  std::wstring value(bytes / sizeof(wchar_t), L'\0');
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, name, RRF_RT_REG_SZ, nullptr,
                   value.data(), &bytes) != ERROR_SUCCESS)
    return L"";
  value.resize(wcslen(value.c_str()));
  return value;
}

std::wstring ReadStartupCommand() { return ReadRunValue(kRunValue); }

std::wstring StartupExecutablePath(const std::wstring& command) {
  const std::wstring value = Trim(command);
  if (value.empty()) return L"";
  if (value.front() == L'"') {
    const size_t close = value.find(L'"', 1);
    return close == std::wstring::npos ? L"" : value.substr(1, close - 1);
  }
  const size_t space = value.find(L' ');
  return space == std::wstring::npos ? value : value.substr(0, space);
}

}  // namespace

SystemInfo QuerySystemInfo() {
  SystemInfo info;
  const wchar_t* currentVersion = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
  info.productName = ReadRegString(HKEY_LOCAL_MACHINE, currentVersion, L"ProductName");
  info.edition = ReadRegString(HKEY_LOCAL_MACHINE, currentVersion, L"EditionID");
  info.displayVersion =
      ReadRegString(HKEY_LOCAL_MACHINE, currentVersion, L"DisplayVersion");
  info.build = ReadRegString(HKEY_LOCAL_MACHINE, currentVersion, L"CurrentBuildNumber");
  if (info.build.empty())
    info.build = ReadRegString(HKEY_LOCAL_MACHINE, currentVersion, L"CurrentBuild");
  const long buildNumber = info.build.empty() ? 0 : std::wcstol(info.build.c_str(), nullptr, 10);
  if (buildNumber >= 22000) {
    const size_t pos = info.productName.find(L"Windows 10");
    if (pos != std::wstring::npos)
      info.productName.replace(pos, 10, L"Windows 11");
  }
  if (info.productName.empty()) info.productName = L"Windows";

  info.cpu = ReadRegString(HKEY_LOCAL_MACHINE,
                           L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                           L"ProcessorNameString");
  if (info.cpu.empty()) info.cpu = L"Unknown processor";

  MEMORYSTATUSEX memory{sizeof(memory)};
  if (GlobalMemoryStatusEx(&memory)) info.ramBytes = memory.ullTotalPhys;

  wchar_t host[MAX_COMPUTERNAME_LENGTH + 1]{};
  DWORD hostSize = MAX_COMPUTERNAME_LENGTH + 1;
  if (GetComputerNameW(host, &hostSize)) info.host = host;
  return info;
}

AudioState QueryAudio() {
  AudioState state;
  IAudioEndpointVolume* endpoint = AudioEndpoint();
  if (!endpoint) return state;
  BOOL muted = FALSE;
  float volume = 0.0f;
  if (FAILED(endpoint->GetMute(&muted)) ||
      FAILED(endpoint->GetMasterVolumeLevelScalar(&volume))) {
    endpoint = AudioEndpoint(true);
    if (!endpoint) return state;
    if (FAILED(endpoint->GetMute(&muted)) ||
        FAILED(endpoint->GetMasterVolumeLevelScalar(&volume)))
      return state;
  }
  state.available = true;
  state.muted = muted != FALSE;
  state.volume = std::clamp(volume, 0.0f, 1.0f);
  return state;
}

bool SetAudioVolume(float volume) {
  IAudioEndpointVolume* endpoint = AudioEndpoint();
  if (!endpoint) return false;
  return SUCCEEDED(
      endpoint->SetMasterVolumeLevelScalar(std::clamp(volume, 0.0f, 1.0f), nullptr));
}bool SetAudioMuted(bool muted) {
  IAudioEndpointVolume* endpoint = AudioEndpoint();
  if (!endpoint) return false;
  return SUCCEEDED(
      endpoint->SetMute(muted, nullptr));
}

std::vector<MicrophoneDevice> ListMicrophones() {
  std::vector<MicrophoneDevice> devices;
  IMMDeviceEnumerator* enumerator = DeviceEnumerator();
  if (!enumerator) return devices;
  IMMDeviceCollection* collection = nullptr;
  if (FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE,
                                            &collection)) ||
      !collection)
    return devices;
  UINT count = 0;
  if (SUCCEEDED(collection->GetCount(&count))) {
    for (UINT i = 0; i < count; ++i) {
      IMMDevice* device = nullptr;
      if (FAILED(collection->Item(i, &device)) || !device) continue;
      MicrophoneDevice entry;
      LPWSTR rawId = nullptr;
      if (SUCCEEDED(device->GetId(&rawId)) && rawId) {
        entry.id.assign(rawId);
        CoTaskMemFree(rawId);
      }
      entry.name = DeviceFriendlyName(device);
      device->Release();
      if (entry.id.empty()) continue;
      if (entry.name.empty()) entry.name = L"Microphone";
      devices.push_back(std::move(entry));
    }
  }
  collection->Release();
  return devices;
}

MicrophoneState QueryMicrophone(const std::wstring& deviceId) {
  MicrophoneState state;
  // Re-resolve the input on each query so a device changed in Windows settings
  // is picked up without restarting ZanBar.
  CaptureEndpointList endpoints = CaptureEndpointsFor(deviceId);
  bool any = false;
  bool allMuted = true;
  for (IAudioEndpointVolume* endpoint : endpoints.items) {
    BOOL muted = FALSE;
    if (FAILED(endpoint->GetMute(&muted))) continue;
    any = true;
    if (!muted) allMuted = false;
  }
  state.available = any;
  state.muted = any && allMuted;
  return state;
}

bool SetMicrophoneMuted(bool muted, const std::wstring& deviceId) {
  CaptureEndpointList endpoints = CaptureEndpointsFor(deviceId);
  if (endpoints.items.empty()) return false;
  bool allSet = true;
  for (IAudioEndpointVolume* endpoint : endpoints.items) {
    if (FAILED(endpoint->SetMute(muted, nullptr))) allSet = false;
  }
  return allSet;
}

BrightnessState QueryBrightness() {
  BrightnessState state;
  if (!ScanPhysicalMonitor() || !gMonitorHandle) return state;
  DWORD minimum = 0, current = 0, maximum = 0;
  if (!GetMonitorBrightness(gMonitorHandle, &minimum, &current, &maximum)) {
    if (!ScanPhysicalMonitor(true)) return state;
    if (!GetMonitorBrightness(gMonitorHandle, &minimum, &current, &maximum)) return state;
  }
  state.available = true;
  state.minimum = (int)minimum;
  state.maximum = (int)maximum;
  state.current = (int)current;
  return state;
}

bool SetBrightness(int value) {
  if (!ScanPhysicalMonitor()) return false;
  const DWORD clamped =
      (DWORD)std::clamp(value, (int)gMonitorMinimum, (int)gMonitorMaximum);
  return SetMonitorBrightness(gMonitorHandle, clamped) != FALSE;
}

WiFiState QueryWiFi() {
  WiFiState state;
  DWORD negotiated = 0;
  HANDLE client = nullptr;
  if (WlanOpenHandle(2, nullptr, &negotiated, &client) != ERROR_SUCCESS) return state;
  PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
  if (WlanEnumInterfaces(client, nullptr, &interfaces) == ERROR_SUCCESS && interfaces) {
    state.available = interfaces->dwNumberOfItems > 0;
    for (DWORD i = 0; i < interfaces->dwNumberOfItems && !state.connected; ++i) {
      PWLAN_CONNECTION_ATTRIBUTES attributes = nullptr;
      DWORD size = 0;
      WLAN_OPCODE_VALUE_TYPE opcode;
      if (WlanQueryInterface(client, &interfaces->InterfaceInfo[i].InterfaceGuid,
                             wlan_intf_opcode_current_connection, nullptr, &size,
                             (PVOID*)&attributes, &opcode) == ERROR_SUCCESS &&
          attributes) {
        if (attributes->isState == wlan_interface_state_connected) {
          state.connected = true;
          const DOT11_SSID& ssid = attributes->wlanAssociationAttributes.dot11Ssid;
          for (DWORD c = 0; c < ssid.uSSIDLength && c < DOT11_SSID_MAX_LENGTH; ++c)
            state.ssid.push_back((wchar_t)ssid.ucSSID[c]);
        }
        WlanFreeMemory(attributes);
      }
    }
    WlanFreeMemory(interfaces);
  }
  WlanCloseHandle(client, nullptr);
  if (state.connected)
    state.stateText = state.ssid.empty() ? L"Connected" : state.ssid;
  else
    state.stateText = L"Not connected";
  return state;
}

BluetoothState QueryBluetooth() {
  BluetoothState state;
  BLUETOOTH_FIND_RADIO_PARAMS params{sizeof(params)};
  HANDLE radio = nullptr;
  HBLUETOOTH_RADIO_FIND find = BluetoothFindFirstRadio(&params, &radio);
  if (!find) {
    state.available = false;
    state.on = false;
    state.stateText = L"Unavailable";
    return state;
  }
  bool anyRadio = false;
  bool anyOn = false;
  do {
    if (!radio) continue;
    BLUETOOTH_RADIO_INFO info{};
    info.dwSize = sizeof(info);
    if (SUCCEEDED(BluetoothGetRadioInfo(radio, &info))) {
      anyRadio = true;
      // A present-but-powered-off radio enumerates yet refuses connections.
      if (BluetoothIsConnectable(radio)) anyOn = true;
    }
    CloseHandle(radio);
    radio = nullptr;
  } while (BluetoothFindNextRadio(find, &radio));
  BluetoothFindRadioClose(find);
  if (radio) CloseHandle(radio);
  if (!anyRadio) {
    state.available = false;
    state.on = false;
    state.stateText = L"Unavailable";
    return state;
  }
  state.available = true;
  state.on = anyOn;
  state.stateText = anyOn ? L"On" : L"Off";
  return state;
}

bool SetSystemDarkMode(bool dark) {
  const DWORD value = dark ? 0 : 1;
  HKEY key = nullptr;
  const wchar_t* personalize =
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
  bool ok = RegOpenKeyExW(HKEY_CURRENT_USER, personalize, 0, KEY_SET_VALUE, &key) ==
            ERROR_SUCCESS;
  if (ok) {
    ok = RegSetValueExW(key, L"AppsUseLightTheme", 0, REG_DWORD, (const BYTE*)&value,
                        sizeof(value)) == ERROR_SUCCESS;
    const bool systemOk =
        RegSetValueExW(key, L"SystemUsesLightTheme", 0, REG_DWORD, (const BYTE*)&value,
                       sizeof(value)) == ERROR_SUCCESS;
    ok = ok && systemOk;
    RegCloseKey(key);
  }
  if (ok) BroadcastSystemThemeChanged();
  return ok;
}

void BroadcastSystemThemeChanged() {
  DWORD_PTR result = 0;
  SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet",
                      SMTO_ABORTIFHUNG, 250, &result);
  SendMessageTimeoutW(HWND_BROADCAST, WM_THEMECHANGED, 0, 0, SMTO_ABORTIFHUNG, 250,
                      &result);
}

bool StartAtLoginEnabled() {
  const std::wstring registered = Trim(ReadStartupCommand());
  return !registered.empty() &&
         _wcsicmp(registered.c_str(), StartupCommand().c_str()) == 0;
}

bool RepairStartAtLogin() {
  // Carry the autostart entry over from the WinBar name, but only once its
  // target is gone, so another surviving copy keeps its own entry.
  HKEY run = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                      KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &run,
                      nullptr) == ERROR_SUCCESS) {
    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExW(run, kRunValue, nullptr, &type, nullptr, &size) !=
        ERROR_SUCCESS) {
      const std::wstring legacy = Trim(ReadRunValue(kLegacyRunValue));
      const std::wstring legacyPath = StartupExecutablePath(legacy);
      if (!legacyPath.empty() &&
          GetFileAttributesW(legacyPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        const std::wstring command = StartupCommand();
        if (RegSetValueExW(run, kRunValue, 0, REG_SZ,
                           (const BYTE*)command.c_str(),
                           (DWORD)((command.size() + 1) * sizeof(wchar_t))) ==
            ERROR_SUCCESS)
          RegDeleteValueW(run, kLegacyRunValue);
      }
    }
    RegCloseKey(run);
  }

  const std::wstring registered = Trim(ReadStartupCommand());
  if (registered.empty()) return false;
  const std::wstring registeredPath = StartupExecutablePath(registered);
  if (registeredPath.empty() ||
      _wcsicmp(registeredPath.c_str(), ExePath().c_str()) == 0)
    return false;
  // Only take over an entry whose target has disappeared. If the old path
  // still exists it may be another copy, so leave that install alone.
  if (GetFileAttributesW(registeredPath.c_str()) != INVALID_FILE_ATTRIBUTES)
    return false;
  return SetStartAtLogin(true);
}

bool SetStartAtLogin(bool enabled) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                      KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr, &key,
                      nullptr) != ERROR_SUCCESS)
    return false;
  LSTATUS status = ERROR_SUCCESS;
  if (enabled) {
    const std::wstring command = StartupCommand();
    status = RegSetValueExW(key, kRunValue, 0, REG_SZ, (const BYTE*)command.c_str(),
                            (DWORD)((command.size() + 1) * sizeof(wchar_t)));
  } else {
    status = RegDeleteValueW(key, kRunValue);
    if (status == ERROR_FILE_NOT_FOUND) status = ERROR_SUCCESS;
  }
  RegCloseKey(key);
  return status == ERROR_SUCCESS;
}

void OpenUrl(const std::wstring& url) {
  ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenSettingsPage(const std::wstring& page) {
  const std::wstring uri = page.empty() ? L"ms-settings:" : L"ms-settings:" + page;
  ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void LaunchAumid(const std::wstring& aumid) {
  if (aumid.empty()) return;
  if (aumid.find(L':') != std::wstring::npos) {
    ShellExecuteW(nullptr, L"open", aumid.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  } else {
    const std::wstring target = L"shell:AppsFolder\\" + aumid;
    ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }
}

void LaunchCommand(const std::wstring& commandLine) {
  ShellExecuteW(nullptr, L"open", commandLine.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool RestartExplorer() {
  // Every explorer.exe in this session, both the shell and any folder windows
  // it owns; another signed-in user's Explorer must be left alone.
  DWORD sessionId = 0;
  ProcessIdToSessionId(GetCurrentProcessId(), &sessionId);
  std::vector<DWORD> pids;
  HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snapshot != INVALID_HANDLE_VALUE) {
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
      do {
        if (_wcsicmp(entry.szExeFile, L"explorer.exe") != 0) continue;
        DWORD owner = 0;
        if (!ProcessIdToSessionId(entry.th32ProcessID, &owner) || owner != sessionId)
          continue;
        pids.push_back(entry.th32ProcessID);
      } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
  }

  bool stopped = false;
  for (DWORD pid : pids) {
    HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
    if (!process) continue;
    if (TerminateProcess(process, 0)) {
      stopped = true;
      WaitForSingleObject(process, 3000);
    }
    CloseHandle(process);
  }
  if (!stopped) return false;

  // Windows restarts the shell itself unless AutoRestartShell is off. Wait for
  // the taskbar before starting explorer.exe, because launching it while the
  // shell is already running would only open an extra folder window.
  for (int attempt = 0; attempt < 15; ++attempt) {
    if (FindWindowW(L"Shell_TrayWnd", nullptr)) return true;
    Sleep(100);
  }
  ShellExecuteW(nullptr, L"open", L"explorer.exe", nullptr, nullptr, SW_SHOWNORMAL);
  return true;
}

bool LockWorkstationSafe() { return LockWorkStation() != FALSE; }

bool SleepMachine() {
  EnablePrivilege(SE_SHUTDOWN_NAME);
  return SetSuspendState(FALSE, FALSE, FALSE) != FALSE;
}

bool RestartMachine(bool* accessDenied) {
  EnablePrivilege(SE_SHUTDOWN_NAME);
  const BOOL result =
      ExitWindowsEx(EWX_REBOOT | EWX_FORCEIFHUNG, SHTDN_REASON_MAJOR_OTHER);
  if (!result && accessDenied) *accessDenied = GetLastError() == ERROR_ACCESS_DENIED;
  return result != FALSE;
}

bool ShutdownMachine(bool* accessDenied) {
  EnablePrivilege(SE_SHUTDOWN_NAME);
  const BOOL result =
      ExitWindowsEx(EWX_POWEROFF | EWX_FORCEIFHUNG, SHTDN_REASON_MAJOR_OTHER);
  if (!result && accessDenied) *accessDenied = GetLastError() == ERROR_ACCESS_DENIED;
  return result != FALSE;
}

bool SignOutUser() {
  EnablePrivilege(SE_SHUTDOWN_NAME);
  return ExitWindowsEx(EWX_LOGOFF, 0) != FALSE;
}

std::wstring ProcessPathForPid(DWORD pid) {
  if (!pid) return L"";
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process) return L"";
  wchar_t buffer[32768]{};
  DWORD size = (DWORD)std::size(buffer);
  std::wstring path;
  if (QueryFullProcessImageNameW(process, 0, buffer, &size)) path.assign(buffer, size);
  CloseHandle(process);
  return path;
}

DWORD EffectiveProcessId(HWND window) {
  DWORD pid = 0;
  GetWindowThreadProcessId(window, &pid);
  const std::wstring path = ProcessPathForPid(pid);
  const std::wstring stem = ToLower(FileStem(path));
  if (stem != L"applicationframehost") return pid;

  struct Search {
    DWORD rootPid;
    DWORD result = 0;
  } search{pid};
  EnumChildWindows(
      window,
      [](HWND child, LPARAM context) -> BOOL {
        auto* data = reinterpret_cast<Search*>(context);
        wchar_t className[128]{};
        GetClassNameW(child, className, 128);
        if (wcscmp(className, L"Windows.UI.Core.CoreWindow") == 0) {
          DWORD childPid = 0;
          GetWindowThreadProcessId(child, &childPid);
          if (childPid && childPid != data->rootPid) {
            data->result = childPid;
            return FALSE;
          }
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.result ? search.result : pid;
}

std::wstring WindowAppName(HWND window, DWORD* pidOut) {
  if (!IsWindow(window)) return L"Desktop";
  wchar_t className[128]{};
  GetClassNameW(window, className, 128);
  if (wcscmp(className, L"Progman") == 0 || wcscmp(className, L"WorkerW") == 0)
    return L"Desktop";
  const DWORD pid = EffectiveProcessId(window);
  if (pidOut) *pidOut = pid;
  const std::wstring path = ProcessPathForPid(pid);
  std::wstring name = FileDescription(path);
  if (name.empty()) name = FileStem(path);
  if (name.empty()) {
    wchar_t title[256]{};
    GetWindowTextW(window, title, 256);
    name = Trim(title);
  }
  return name.empty() ? L"Application" : name;
}

std::wstring WindowAppPath(HWND window) {
  if (!IsWindow(window)) return L"";
  return ProcessPathForPid(EffectiveProcessId(window));
}

std::wstring FriendlyAppNameFromPath(const std::wstring& path) {
  std::wstring name = FileDescription(path);
  if (name.empty()) name = FileStem(path);
  return name;
}

std::shared_ptr<Gdiplus::Bitmap> IconFromPath(const std::wstring& path) {
  if (path.empty()) return nullptr;
  SHFILEINFOW info{};
  if (!SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info),
                      SHGFI_ICON | SHGFI_LARGEICON) ||
      !info.hIcon)
    return nullptr;
  Gdiplus::Bitmap* raw = Gdiplus::Bitmap::FromHICON(info.hIcon);
  DestroyIcon(info.hIcon);
  if (!raw) return nullptr;
  return std::shared_ptr<Gdiplus::Bitmap>(raw);
}

std::shared_ptr<Gdiplus::Bitmap> WindowIcon(HWND window) {
  if (!IsWindow(window)) return nullptr;
  DWORD_PTR result = 0;
  HICON icon = nullptr;
  if (SendMessageTimeoutW(window, WM_GETICON, ICON_BIG, 0,
                          SMTO_ABORTIFHUNG | SMTO_BLOCK, 60, &result))
    icon = (HICON)result;
  if (!icon &&
      SendMessageTimeoutW(window, WM_GETICON, ICON_SMALL2, 0,
                          SMTO_ABORTIFHUNG | SMTO_BLOCK, 60, &result))
    icon = (HICON)result;
  if (!icon) icon = (HICON)GetClassLongPtrW(window, GCLP_HICON);
  if (!icon) icon = (HICON)GetClassLongPtrW(window, GCLP_HICONSM);
  if (icon) {
    Gdiplus::Bitmap* raw = Gdiplus::Bitmap::FromHICON(icon);
    if (raw) return std::shared_ptr<Gdiplus::Bitmap>(raw);
  }
  return IconFromPath(WindowAppPath(window));
}

}  // namespace wb
