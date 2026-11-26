#pragma once

#include "common.h"

#include <memory>
#include <string>
#include <vector>

namespace wb {

struct SystemInfo {
  std::wstring productName;
  std::wstring edition;
  std::wstring displayVersion;
  std::wstring build;
  std::wstring cpu;
  std::wstring host;
  uint64_t ramBytes = 0;
};

SystemInfo QuerySystemInfo();

struct AudioState {
  bool available = false;
  bool muted = false;
  float volume = 0.0f;
};
AudioState QueryAudio();
bool SetAudioVolume(float volume);
bool SetAudioMuted(bool muted);

struct MicrophoneDevice {
  std::wstring id;
  std::wstring name;
};

// Active capture devices, in the order Windows reports them for the default
// input. Used by Settings so the mute shortcut can be pointed at one input.
std::vector<MicrophoneDevice> ListMicrophones();

struct MicrophoneState {
  bool available = false;
  bool muted = false;
};
// An empty device id means every input Windows designates as the default, so
// apps using the console, multimedia or communications role are all covered.
// A chosen device that is not connected falls back to those defaults.
MicrophoneState QueryMicrophone(const std::wstring& deviceId = L"");
bool SetMicrophoneMuted(bool muted, const std::wstring& deviceId = L"");

struct BrightnessState {
  bool available = false;
  int minimum = 0;
  int current = 50;
  int maximum = 100;
};
BrightnessState QueryBrightness();
bool SetBrightness(int value);

struct WiFiState {
  bool available = false;
  bool connected = false;
  std::wstring ssid;
  std::wstring stateText;
};
WiFiState QueryWiFi();

struct BluetoothState {
  bool available = false;
  bool on = false;
  std::wstring stateText;
};
BluetoothState QueryBluetooth();

bool SetSystemDarkMode(bool dark);
void BroadcastSystemThemeChanged();

bool StartAtLoginEnabled();
bool SetStartAtLogin(bool enabled);
bool RepairStartAtLogin();

void OpenUrl(const std::wstring& url);
void OpenSettingsPage(const std::wstring& page);
void LaunchAumid(const std::wstring& aumid);
void LaunchCommand(const std::wstring& commandLine);

// Closes this session's Explorer shell and every folder window it owns, then
// starts the shell again. False when no Explorer process could be stopped.
bool RestartExplorer();

bool LockWorkstationSafe();
bool SleepMachine();
bool RestartMachine(bool* accessDenied = nullptr);
bool ShutdownMachine(bool* accessDenied = nullptr);
bool SignOutUser();

std::wstring ProcessPathForPid(DWORD pid);
DWORD EffectiveProcessId(HWND window);
std::wstring WindowAppName(HWND window, DWORD* pidOut = nullptr);
std::wstring WindowAppPath(HWND window);
std::wstring FriendlyAppNameFromPath(const std::wstring& path);
std::shared_ptr<Gdiplus::Bitmap> WindowIcon(HWND window);
std::shared_ptr<Gdiplus::Bitmap> IconFromPath(const std::wstring& path);

}  // namespace wb
