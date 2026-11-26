# Changelog

Notable changes to ZanBar, newest first. ZanBar uses semantic versioning from
1.0.0; the number the executable reports comes from `FILEVERSION` in
`res/zanbar.rc`, so this file and the binary's version resource are bumped
together.

## 1.1.0 - 2026-11-26

### Added

- **Restart Windows Explorer.** When a File Explorer window is focused, the
  application menu offers Restart Windows Explorer next to Quit. It closes the
  shell and starts it again, so the desktop, taskbar and folder windows reopen,
  which recovers a stuck taskbar instead of only closing the focused window.
  Other signed-in users' Explorer is left alone, and the action asks for
  confirmation first.
- **Archive releases.** The portable build, Setup and the source tree are
  distributed as ZIP archives only:
  `ZanBar-<version>-windows-x64-portable.zip`,
  `ZanBar-<version>-windows-x64-setup.zip` and
  `ZanBar-<version>-source.zip`. No executable is offered as a bare download;
  `./package.sh` creates all three and publishes them with the website.
- **Installer and uninstaller.** `ZanBar-Setup.exe` is one self-contained file
  that installs ZanBar for the current user or for all users, adds a Start menu
  shortcut and an Installed-apps entry, and carries its uninstaller. All-users
  installs go to Program Files and ask Windows for administrator approval;
  uninstalling removes the program, shortcut, autostart entry, Installed-apps
  entry and the current account's saved settings. Both programs present a
  compact window in ZanBar's dark style, with the application icon, the folder
  being used, the scope choice, and a single primary action instead of a plain
  system dialog.

## 1.0.0 - 2026-10-30

First release.

### Added

- **Reserved top strip on every monitor.** Each connected display gets its own
  Windows AppBar, so maximized windows stop below the bar everywhere. Displays
  added, removed, reordered or reconfigured while ZanBar runs are picked up on
  `WM_DISPLAYCHANGE`, every bar uses its own monitor's DPI, and the
  reservations are released on exit.
- **ZanBar menu.** About This PC, System Settings, Microsoft Store, Task
  Manager, Lock Screen, Sleep, Restart, Shut Down, Sign Out and Quit ZanBar.
  Destructive power actions ask for confirmation first.
- **Focused application menu.** The active window's icon and name form a real
  application menu offering About, Minimize, Bring to Front and Quit, plus
  Settings for applications with a known shortcut.
- **App-aware menus.** The menu bar is built for the foreground window:
  Chromium browsers and Firefox, Explorer, VS Code, Notepad, Windows Terminal
  and Office apps each expose their own File/Edit/View/... menus, and every
  item sends that application's real shortcut. Unrecognised applications get a
  portable generic menu, and window management (Minimize, Zoom/Restore, Center,
  snap left/right, Always on Top) works in every profile.
- **Clock and calendar.** A live clock with a full-date tooltip, and a month
  calendar with chevron, arrow-key and wheel navigation, a Today shortcut, and
  click-again or Enter to confirm a day.
- **Control Center.** Wi-Fi and Bluetooth status, the system light/dark
  appearance toggle, sound mute and volume, and a brightness slider on monitors
  that support DDC/CI. Tiles and sliders answer to hover, press, wheel and the
  keyboard.
- **Spotlight search.** `Ctrl+Alt+Space`, or the search icon, searches installed
  applications and system commands with a web-search fallback, from an index
  built in the background at startup. Keyboard, wheel, hover and `Ctrl+V` paste
  are all supported.
- **Microphone mute shortcut.** `Ctrl+Alt+F3` flips the Windows capture
  endpoints from any application without stealing focus, covering every input
  Windows designates as default, or one chosen input from Settings. If the
  chosen input is unplugged the shortcut falls back to the defaults and says so.
  Each press shows a brief **Mic muted** / **Mic on** badge beside the clock.
- **Notification area.** Up to four live tray icons per bar plus a popover with
  the full notification area, discovered through UI Automation and activated
  with a real click at the icon's screen position, so their flyouts and context
  menus behave exactly as they do from the taskbar.
- **Own tray icon.** ZanBar's notification-area icon offers Show ZanBar, Hide
  ZanBar, ZanBar Settings, and Quit ZanBar, so the bar can be recovered or
  closed even when nothing is on screen. Hiding the bar releases its reserved
  strip; showing it takes the strip back. Starting the executable a second time
  brings a hidden bar back.
- **Keyboard control of the whole bar.** `Ctrl+F2` focuses the menu bar
  (Left/Right/Home/End across the application menu and top-level menus,
  Down/Enter/Space to open); `Ctrl+F8` focuses the clock and cycles the clock,
  Control Center, Spotlight and tray. Esc closes a menu back to the bar and a
  second Esc returns focus to the application.
- **ZanBar Settings.** Appearance, Displays, Fullscreen, Start at Login, Restart
  after crash, the microphone input and the mute shortcut, all remembered in
  `HKCU\Software\ZanBar`.
- **Restart after crash.** A hidden `--watchdog` helper relaunches the bar after
  an exit that was not clean - a crash, Task Manager's End process, or
  `taskkill /F` - limited to three restarts a minute. A named mutex reports
  whether the helper is alive; when it is not, Settings shows an amber status
  line and a Retry button that restarts it without changing the saved setting.
- **Display test suite.** Deterministic coverage of monitor connect and
  disconnect, reordering, resolution changes, primary-display switches,
  negative origins and mixed DPI, plus a live test that checks the reserved bar
  and work-area restoration on real hardware.

### Changed

- Renamed from WinBar to ZanBar. The bar shows a Z monogram in place of the
  Apple logo, and the same monogram is the executable and taskbar icon.
- Settings saved under the former WinBar name are carried over once, and the
  Start at Login entry rewrites itself if the executable is moved.

### Fixed

- The bar no longer stays lost behind a topmost utility or a borderless
  fullscreen helper running in the background: only the foreground window can
  hide it, and its position, reservation and z-order are re-checked every two
  seconds.
- Microphone muting now applies to the endpoints Windows actually uses,
  including a separate communications input, instead of a single default device.
- The microphone picker scrolls, and its scrollbar can be dragged, when more
  inputs are connected than fit on screen.
- Escape from an open menu returns focus to ZanBar's bar rather than the
  application, so a second Escape is what hands focus back.

### Known limitations

- Fullscreen applications cover the bar on their own monitor; ZanBar hides that
  monitor's bar while the fullscreen window is present and restores it after.
- Commands aimed at an elevated application need ZanBar to run elevated as
  well, because Windows blocks input from a normal-privilege process.
- The Spotlight index covers Start-menu and packaged applications; portable
  apps that are not registered with the Start menu are not indexed.
