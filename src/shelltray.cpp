#include "shelltray.h"

#include <shellapi.h>

namespace wb {
namespace {

constexpr UINT kTrayIconId = 1;
constexpr UINT kMenuShow = 1;
constexpr UINT kMenuHide = 2;
constexpr UINT kMenuSettings = 3;
constexpr UINT kMenuQuit = 4;
constexpr wchar_t kTrayWindowClass[] = L"ZanBar.TrayIcon";

int TipCapacity() { return (int)(sizeof(((NOTIFYICONDATAW*)nullptr)->szTip) /
                                sizeof(wchar_t)); }

}  // namespace

ShellTrayIcon::~ShellTrayIcon() { Destroy(); }

LRESULT CALLBACK ShellTrayIcon::WindowProc(HWND hwnd, UINT message, WPARAM wParam,
                                           LPARAM lParam) {
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)create->lpCreateParams);
  }
  auto* self = reinterpret_cast<ShellTrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (self) {
    if (self->taskbarCreated_ != 0 && message == self->taskbarCreated_) {
      // Explorer restarted, taking every notification icon with it.
      self->added_ = false;
      self->Add();
      return 0;
    }
    if (self->callback_ != 0 && message == self->callback_ && self->handler_)
      return self->handler_(wParam, lParam);
  }
  return DefWindowProcW(hwnd, message, wParam, lParam);
}

bool ShellTrayIcon::Create(HINSTANCE instance, HICON icon, UINT callbackMessage,
                           UINT taskbarCreatedMessage) {
  instance_ = instance;
  icon_ = icon;
  callback_ = callbackMessage;
  taskbarCreated_ = taskbarCreatedMessage;

  WNDCLASSEXW windowClass{sizeof(windowClass)};
  windowClass.lpfnWndProc = &ShellTrayIcon::WindowProc;
  windowClass.hInstance = instance;
  windowClass.lpszClassName = kTrayWindowClass;
  if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return false;
  // A hidden tool window: never seen, never in Alt+Tab, but a real foreground
  // candidate so a tray popup menu closes the way Start-menu menus do.
  owner_ = CreateWindowExW(WS_EX_TOOLWINDOW, kTrayWindowClass, kAppName, WS_POPUP, 0, 0,
                           0, 0, nullptr, nullptr, instance, this);
  if (!owner_) return false;
  Add();
  return true;
}

void ShellTrayIcon::Destroy() {
  if (added_) {
    Fill(0);
    Shell_NotifyIconW(NIM_DELETE, &data_);
    added_ = false;
  }
  if (owner_) {
    DestroyWindow(owner_);
    owner_ = nullptr;
  }
}

void ShellTrayIcon::Fill(UINT flags) {
  data_.cbSize = sizeof(data_);
  data_.hWnd = owner_;
  data_.uID = kTrayIconId;
  data_.uFlags = flags;
  data_.uCallbackMessage = callback_;
  data_.hIcon = icon_;
}

std::wstring ShellTrayIcon::TipText() const {
  std::wstring tip = kAppName;
  tip += L" ";
  tip += kAppVersion;
  tip += barVisible_ ? L" - menu bar shown" : L" - menu bar hidden, click to show";
  return tip;
}

void ShellTrayIcon::Add() {
  if (!owner_ || added_) return;
  Fill(NIF_MESSAGE | NIF_ICON | NIF_TIP);
  lstrcpynW(data_.szTip, TipText().c_str(), TipCapacity());
  added_ = Shell_NotifyIconW(NIM_ADD, &data_) != FALSE;
  if (!added_) {
    // A copy that exited without cleaning up can leave a stale entry behind
    // that refuses the new icon; clear it and try once more.
    Shell_NotifyIconW(NIM_DELETE, &data_);
    added_ = Shell_NotifyIconW(NIM_ADD, &data_) != FALSE;
  }
}

bool ShellTrayIcon::Ensure() {
  if (!owner_) return false;
  if (!added_) Add();
  return added_;
}

void ShellTrayIcon::SetBarVisible(bool visible) {
  barVisible_ = visible;
  if (!added_) return;
  Fill(NIF_TIP);
  lstrcpynW(data_.szTip, TipText().c_str(), TipCapacity());
  Shell_NotifyIconW(NIM_MODIFY, &data_);
}

ShellTrayCommand ShellTrayIcon::HandleMessage(WPARAM wParam, LPARAM lParam) {
  if ((UINT)wParam != kTrayIconId) return ShellTrayCommand::None;
  switch (LOWORD(lParam)) {
    case WM_LBUTTONUP:
      return ShellTrayCommand::ToggleBar;
    case WM_RBUTTONUP:
    case WM_CONTEXTMENU:
      return ShowMenu();
    default:
      return ShellTrayCommand::None;
  }
}

ShellTrayCommand ShellTrayIcon::ShowMenu() {
  HMENU menu = CreatePopupMenu();
  if (!menu) return ShellTrayCommand::None;
  if (barVisible_) {
    AppendMenuW(menu, MF_STRING, kMenuHide, L"Hide ZanBar");
  } else {
    AppendMenuW(menu, MF_STRING | MF_DEFAULT, kMenuShow, L"Show ZanBar");
  }
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kMenuSettings, L"ZanBar Settings\u2026");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kMenuQuit, L"Quit ZanBar");

  POINT cursor{};
  GetCursorPos(&cursor);
  // Without a foreground owner the menu stays up after the user clicks
  // elsewhere; the owner window exists precisely so this call can work.
  SetForegroundWindow(owner_);
  const UINT chosen =
      TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, cursor.x,
                       cursor.y, owner_, nullptr);
  DestroyMenu(menu);
  PostMessageW(owner_, WM_NULL, 0, 0);

  switch (chosen) {
    case kMenuShow:
      return ShellTrayCommand::ShowBar;
    case kMenuHide:
      return ShellTrayCommand::HideBar;
    case kMenuSettings:
      return ShellTrayCommand::Settings;
    case kMenuQuit:
      return ShellTrayCommand::Quit;
    default:
      return ShellTrayCommand::None;
  }
}

}  // namespace wb
