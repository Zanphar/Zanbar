#pragma once

#include "common.h"

#include <shellapi.h>

#include <functional>
#include <utility>

namespace wb {

// What the user asked for from ZanBar's own notification-area icon. The icon
// only decodes the shell callback and shows its menu; the bar decides what each
// command means.
enum class ShellTrayCommand {
  None,
  ShowBar,
  HideBar,
  ToggleBar,
  Settings,
  Quit,
};

// ZanBar's own tray icon, so the bar can always be shown, configured or closed
// even when no bar window is on screen. It lives in a hidden owner window of
// its own: the bar windows are WS_EX_NOACTIVATE, which makes a popup menu opened
// from them refuse to dismiss properly, and they can all be hidden at once.
class ShellTrayIcon {
 public:
  using Handler = std::function<LRESULT(WPARAM, LPARAM)>;

  ShellTrayIcon() = default;
  ShellTrayIcon(const ShellTrayIcon&) = delete;
  ShellTrayIcon& operator=(const ShellTrayIcon&) = delete;
  ~ShellTrayIcon();

  void SetHandler(Handler handler) { handler_ = std::move(handler); }
  bool Create(HINSTANCE instance, HICON icon, UINT callbackMessage,
              UINT taskbarCreatedMessage);
  void Destroy();

  // Keeps the tooltip in step with whether the bar is on screen.
  void SetBarVisible(bool visible);
  bool Added() const { return added_; }
  // Posts the icon again when the shell was not ready the first time.
  bool Ensure();
  HWND hwnd() const { return owner_; }

  // Interprets one notification-area callback and returns what was picked.
  ShellTrayCommand HandleMessage(WPARAM wParam, LPARAM lParam);

 private:
  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam,
                                     LPARAM lParam);
  void Add();
  void Fill(UINT flags);
  std::wstring TipText() const;
  ShellTrayCommand ShowMenu();

  HWND owner_ = nullptr;
  HICON icon_ = nullptr;
  HINSTANCE instance_ = nullptr;
  UINT callback_ = 0;
  UINT taskbarCreated_ = 0;
  NOTIFYICONDATAW data_{};
  bool added_ = false;
  bool barVisible_ = true;
  Handler handler_;
};

}  // namespace wb
