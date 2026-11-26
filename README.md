# ZanBar

A native Win32 menu bar for Windows 10 and 11 that brings the macOS menu-bar
pattern to the top of the desktop. It is a single portable executable built with
C++20 and the Windows API; it does not use Electron, .NET, or any Apple code.

## Features

- **Reserved top strip, every monitor.** Registers a Windows AppBar on each
  connected display, so maximized windows stop below the bar everywhere.
  Monitors added or removed while ZanBar runs are picked up automatically
  (`WM_DISPLAYCHANGE`), and each bar uses its own monitor's DPI. Reservations
  are removed when ZanBar quits.
- **ZanBar menu.** About This PC, System Settings, Microsoft Store, Task Manager,
  Lock Screen, Sleep, Restart, Shut Down, Sign Out, and Quit ZanBar. Destructive
  power actions ask for confirmation first.
- **Focused application menu.** The active application's icon and name form a
  real application menu, like the macOS application menu. It offers About,
  Minimize, Bring to Front, and Quit, plus Settings for applications with a
  known shortcut. When the focused window belongs to Windows Explorer, the
  menu also offers **Restart Windows Explorer**, which closes the shell and
  starts it again (desktop, taskbar and folder windows reopen) instead of only
  quitting the focused window, the same way relaunching Finder recovers a stuck
  macOS Finder. The whole bar is keyboard-reachable too: press `Ctrl+F2` to
  focus it, move across the application menu and the top-level menus with
  Left/Right (Home/End jumps to the ends), and open one with Down/Enter/Space.
  Esc closes a menu back to the bar; a second Esc returns focus to the
  application. `Ctrl+F8` focuses the right side of the bar at the clock, and
  Left/Right moves through the clock, Control Center, Spotlight, and tray.
  The menu bar is focused on the display that owns the active window.
- **App-aware menus.** Tracks the foreground window and builds the menu bar for
  the application that owns it. Chromium browsers and Firefox expose File, Edit,
  View, History, Bookmarks, Window, and Help; Explorer adds Go; VS Code adds
  Selection and Go; Notepad, Windows Terminal, and Office apps expose their own
  documents and editing commands. Every item sends that application's real
  shortcut (for example Ctrl+Shift+T for a browser tab, Ctrl+Backtick for the
  VS Code terminal, or Alt+Shift+D for a terminal split). Unrecognized
  applications get a portable generic menu. Window management (Minimize,
  Zoom/Restore, Center, snap left/right, Always on Top) operates on the active
  window in every profile.
- **Clock and calendar.** Live clock with weekday and time plus a full-date
  tooltip. Click it for a month calendar with chevron/arrow-key/month-wheel
  navigation, arrow-key day selection, a Today shortcut, and click-again (or
  Enter) to confirm a day.
- **Control Center.** Wi-Fi and Bluetooth status, a system light/dark appearance
  toggle, sound mute/volume, and a display brightness slider when the monitor
  supports DDC/CI brightness control. Tiles and sliders respond to hover,
  press, mouse-wheel, and full keyboard control (Tab/arrows, Enter/Space,
  Left/Right on sliders).
- **Spotlight search.** Press `Ctrl+Alt+Space` (or click the search icon) to
  search installed applications and system commands, with a web-search fallback.
  The application index is built in the background at startup. The window
  opens centered on the monitor with the cursor. Navigate with Up/Down,
  PageUp/PageDown, Home/End, Tab, Enter, Esc, mouse-wheel, or hover;
  `Ctrl+V` pastes into the query.
- **Microphone mute shortcut.** `Ctrl+Alt+F3` mutes or unmutes the microphone
  through the Windows capture endpoints, so it works from any application
  without stealing focus. By default every input Windows designates as the
  default is covered, including a separate communications microphone. Settings
  can instead point the shortcut at one specific input: choose it from the
  Microphone row, and that endpoint alone is toggled. If the chosen input is
  later unplugged, the shortcut falls back to the default inputs and Settings
  says so. Each press shows a brief **Mic muted** or **Mic on** badge beside the
  clock. Both the shortcut and the chosen input are stored in
  `HKCU\Software\ZanBar`; the shortcut is changed from the Mute shortcut row
  (select it, press the new combination, Esc cancels).
- **ZanBar Settings.** Edit > ZanBar Settings (or Spotlight > ZanBar Settings)
  opens a settings popover: system Appearance toggle, Displays toggle (bar on
  every display vs primary only), a Fullscreen toggle (hide the bar over
  fullscreen apps), Start at Login (launch ZanBar when you sign in), Restart
  after crash (relaunch ZanBar when it is closed unexpectedly), the
  Microphone input the mute shortcut controls (All default inputs or one
  specific device), and the Mute shortcut itself. The Microphone row expands
  into a list of active inputs with the current one checked; when more inputs
  are connected than fit on the display, a scrollbar appears that can be
  dragged or clicked to move the list, and the wheel and arrow keys scroll it
  to keep the selection in view; Esc closes the list before closing Settings. Choices persist in `HKCU\Software\ZanBar` (settings
  from the former WinBar name are carried over once); Start at Login uses the
  per-user
  `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` entry and rewrites
  that entry if the executable has moved and the old path is gone. Restart
  after crash runs a hidden copy of ZanBar (the `--watchdog` helper) that
  relaunches the bar when the main process dies without a clean exit - a
  crash, Task Manager's End process, or `taskkill /F`. Quit ZanBar and a
  normal End task count as clean, so the helper stands down; repeated crashes
  are limited to three restarts a minute to avoid a loop. While the helper is
  running the row reads On. If it stops - killed, crashed, or unable to start -
  the row says **Restart helper stopped** (or **Helper could not start**) in
  amber and its value slot becomes a **Retry** button, also reachable with
  Enter, that starts the helper again without touching the saved setting.

- **Notification area.** Shows up to four live tray icons per bar and a
  popover with the full notification area. Tray icons are discovered through
  Windows UI Automation and activated with a real click at the icon's screen
  position, so their own flyouts and context menus open exactly as they do from
  the taskbar. Left-click invokes, right-click opens that icon's context menu,
  and the popover supports arrows/Home/End, Enter, hover, mouse-wheel, and
  Shift+F10 for the selected icon's context menu.
- **Tray icon.** ZanBar keeps its own icon in the notification area, so the bar
  can always be brought back, configured, or closed even when nothing is on
  screen. Left-click shows or hides the bar; right-click offers Show ZanBar /
  Hide ZanBar, ZanBar Settings, and Quit ZanBar. Hiding the bar hands its
  reserved strip back to the desktop, and showing it reserves the strip again.
  The icon is restored when Explorer restarts, and starting ZanBar a second
  time brings a hidden bar back instead of doing nothing.
- **Windows-native details.** Per-monitor DPI awareness, light/dark theme that
  follows Windows, topmost layered surfaces, single-instance guard, and handling
  of Explorer restarts. Bar buttons show tooltips, pressed states, hand
  cursors, and double-click/right-click support.

## Controls

| Action | Control |
| --- | --- |
| Open a menu | Click (or right-click) the ZanBar logo, the focused app name, or a menu title |
| Focused app menu | Click the app icon/name; arrows/Home/End select, Enter/Space activates |
| Restart Windows Explorer | Focus an Explorer window, then Application menu > Restart Windows Explorer |
| Switch menus while open | Move the pointer across the bar titles |
| Navigate a menu | Up/Down, Home/End, type-ahead letter, Enter/Space; Esc closes the menu to the bar, and Esc again returns to the app |
| ZanBar settings | Edit > ZanBar Settings; arrows/Home/End select, Enter/Space toggles (including Restart after crash, which offers Retry while its helper is stopped), the Microphone row opens the input list (scroll it with the wheel, arrows, or its scrollbar when it is longer than the display), the Mute shortcut row listens for a new shortcut, Esc closes |
| Switch menus with the keyboard | Left/Right |
| Focus the menu bar from the keyboard | `Ctrl+F2`, then Left/Right/Home/End to select a top-level menu, Down/Enter/Space to open it, Esc to return to the application |
| Focus the status area from the keyboard | `Ctrl+F8` selects the clock; Left/Right cycle through the clock, Control Center, Spotlight, and tray, Home/End jump to either end, Down/Enter/Space opens the selected panel, Esc returns to the application |
| Open Spotlight | `Ctrl+Alt+Space` or the search icon |
| Center active window | `Ctrl+Alt+C` |
| Mute/unmute microphone | `Ctrl+Alt+F3`; change the shortcut or pick the input from ZanBar Settings |
| Navigate Spotlight | Up/Down, PageUp/PageDown, Home/End, Tab, mouse-wheel, hover, Enter, Esc, `Ctrl+V` to paste |
| Calendar | Click the clock or press `Ctrl+F8` then Down/Enter; chevrons, mouse-wheel, Left/Right, PageUp/PageDown, arrows move the selection, Home is Today, Enter confirms |
| Control Center | Click the icon or press `Ctrl+F8` then Left and Enter; hover/press tiles and sliders; mouse-wheel adjusts volume/brightness; Tab/arrows move, Enter/Space activates, Left/Right trims sliders |
| Tray | Left-click invokes the icon, right-click opens its context menu; the popover uses arrows/Home/End, Enter, hover, mouse-wheel, Shift+F10 |
| Bar extras | Tooltips on hover, mouse-wheel over the bar adjusts volume, middle-click toggles mute |
| All tray icons | Click the chevron next to the tray icons, or press `Ctrl+F8` then Left three times and Enter |
| ZanBar tray icon | Left-click shows or hides the bar; right-click opens Show/Hide, ZanBar Settings, and Quit |
| Quit ZanBar | ZanBar menu > Quit ZanBar, or right-click the ZanBar tray icon and choose Quit ZanBar |

## Build

Requirements:

- Windows 10 or 11 (x64)
- MinGW-w64 with `g++` supporting C++20, plus `windres`

From Git Bash or another POSIX shell:

```bash
./build.sh
```

From `cmd.exe`:

```bat
build.bat
```

Both scripts compile the resources, compile every source file, and produce
`dist/ZanBar.exe`, then build `dist/ZanBar-Uninstall.exe` and the self-contained
`dist/ZanBar-Setup.exe` that carries both programs. The executables link the
C++ runtime and GCC support libraries statically, so they run without MinGW
DLLs; they use only Windows system DLLs.

To build the release archives:

```bash
./package.sh
```

That writes `dist/release/ZanBar-<version>-windows-x64-portable.zip` (ZanBar.exe
with the readme, licence and change log),
`dist/release/ZanBar-<version>-windows-x64-setup.zip` (ZanBar-Setup.exe with the
readme and licence), and `dist/release/ZanBar-<version>-source.zip` (the project,
website and build scripts). The same three archives are copied to
`website/downloads`, which is what the site serves, so no download is a bare
executable; both folders hold only ZIP archives.

## Testing

From Git Bash or another POSIX shell:

```bash
./test.sh
```

The test runner builds and executes two suites:

- `tests/display_layout_test.cpp` deterministically covers monitor connect and
  disconnect, display reordering, resolution changes, primary-display switches,
  negative monitor origins, and mixed-DPI bar geometry.
- `tests/live_display_test.cpp` launches `dist/ZanBar.exe`, checks that every
  selected display has a correctly sized and reserved bar, forces a display-change
  rebuild, and verifies that every work area is restored on exit. Close any
  running ZanBar instance first.

The live test does not change display modes. Set `ZANBAR_SKIP_LIVE_DISPLAY=1` to
run only the deterministic suite in a headless or unattended session.

## Install and uninstall

Release downloads are ZIP archives, not bare executables. The website serves
`ZanBar-<version>-windows-x64-portable.zip` for the portable build,
`ZanBar-<version>-windows-x64-setup.zip` for the installer, and
`ZanBar-<version>-source.zip` for the source tree.

`ZanBar-Setup.exe` is self-contained: it carries the application and its
uninstaller inside itself, so it needs no network connection and no extra
files. It offers two scopes:

- **Just me** installs into `%LOCALAPPDATA%\Programs\ZanBar` and needs no
  administrator rights.
- **All users** installs into `%ProgramFiles%\ZanBar` with a shared Start menu
  shortcut and a machine-wide **Installed apps** entry. Windows asks for
  administrator approval before Setup continues.

Either way Setup closes a running ZanBar before replacing its files, adds a
Start menu shortcut and an Installed-apps entry, and starts the installed copy
for a per-user install. Setup and the uninstaller both show a small window in
ZanBar's dark style with the application icon, the folder being used, the
scope choice, and one primary action.

Uninstall from **Installed apps**, or run `ZanBar-Uninstall.exe` in the install
folder. That removes the program, its Start menu shortcut, autostart entry,
Installed-apps entry and the settings stored in `HKCU\Software\ZanBar` for the
current account. Removing an all-users installation asks for administrator
approval too, and other accounts keep their own saved settings.

Both programs accept `/quiet` for unattended use. Add `/allusers` to install for
everyone; that combination must be run as administrator. Setup and the
uninstaller are unsigned, so Windows SmartScreen may ask for confirmation the
first time they run.

## Run

Extract `ZanBar-<version>-windows-x64-portable.zip` and run `ZanBar.exe` from
any folder, or run the built `dist/ZanBar.exe`. No installer or administrator
rights are required. Quit it from the ZanBar menu to release the reserved strip.

ZanBar sends standard keyboard shortcuts to the active application. Windows
prevents a normal-privilege process from sending input to an elevated process, so
commands aimed at an administrator app need ZanBar itself to run as
administrator.

## Project layout

| Path | Purpose |
| --- | --- |
| `src/main.cpp` | Entry point, graphics/COM setup, message loop |
| `src/bar.*` | Menu bar window, AppBar reservation, active-app tracking |
| `src/menus.cpp` | Application profiles, per-app menus, and shortcut dispatch |
| `src/display_layout.*` | Display selection, topology diffing, and per-monitor bar geometry |
| `src/overlay.*` | Shared layered popover for menus, calendar, Control Center, Spotlight, tray, About |
| `src/common.*` | Theme, fonts, layered surface, drawing helpers, shell helpers |
| `src/system.*` | Audio, brightness, Wi-Fi, Bluetooth, power, registry, app launching |
| `src/watchdog.*` | Restart-after-crash helper that relaunches ZanBar after an unexpected exit |
| `src/apps.*` | Background Start-menu application index and search |
| `src/tray.*` | UI Automation bridge to the Windows notification area |
| `src/shelltray.*` | ZanBar's own notification-area icon and its Show/Hide/Settings/Quit menu |
| `tests/` | Deterministic display-layout tests and the live dual-monitor test |
| `res/` | Application icon and version resource |
| `installer/` | Self-contained Setup and Uninstall programs, and their resources |
| `CHANGES.md` | Release history, newest first |
| `LICENSE.md` | BSD 3-Clause licence text |

## Notes and limitations

- One bar window runs on every monitor; popovers clamp to the work area of the
  monitor they open on (menus/calendar/tray follow the clicked bar, Spotlight
  and About follow the cursor/active bar).
- Fullscreen apps (for example Edge with F11) cover the bar on their monitor;
  ZanBar hides that monitor's bar while the fullscreen window is present and
  restores it afterwards, so it never paints over exclusive fullscreen content.
- App menus send the shortcut shown next to each item. Applications that do
  not implement a shortcut (or that have remapped it) will not respond to that
  item; the generic profile is used for apps ZanBar does not recognize.
- The app index covers Start-menu applications and packaged apps. Portable apps
  that are not registered with the Start menu are not indexed.
- Tray discovery depends on what Windows UI Automation exposes; unusual custom
  notification areas may expose fewer items.
- ZanBar re-checks its own bar windows every two seconds: if another appbar, a
  topmost monitor widget, or a display change moves, covers, or hides the bar,
  it is put back at the top of the screen.
- The appearance toggle writes the per-user Windows theme preference and
  broadcasts the change, matching the behavior of the Windows Settings toggle.

## Licence

ZanBar is released under the BSD 3-Clause Licence; the full text is in
[LICENSE.md](LICENSE.md). Release history is in [CHANGES.md](CHANGES.md), and the
version the executable reports comes from `FILEVERSION` in `res/zanbar.rc`, so
the two are bumped together.

ZanBar is an independent project. Apple and macOS are trademarks of Apple Inc.
