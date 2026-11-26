#include "bar.h"

#include <utility>

namespace wb {
namespace {

// Small builder so the profile tables below stay readable: every shortcut is
// recorded as the exact key ZanBar will send to the focused application.
struct MenuBuilder {
  MenuBuilder(bool hasTarget, HWND target) : has_(hasTarget), target_(target) {}

  bool hasTarget() const { return has_; }
  bool topmost() const { return has_ && IsTopmost(target_); }

  void add(std::wstring label, std::wstring shortcut, Cmd command,
           bool enabled = true, bool checked = false) {
    MenuItem item;
    item.label = std::move(label);
    item.shortcut = std::move(shortcut);
    item.command = command;
    item.enabled = enabled;
    item.checked = checked;
    items.push_back(std::move(item));
  }

  void app(std::wstring label, std::wstring shortcut, Cmd command,
           bool checked = false) {
    add(std::move(label), std::move(shortcut), command, has_, checked);
  }

  void key(std::wstring label, std::wstring shortcut, WORD virtualKey,
           bool ctrl = true, bool shift = false, bool alt = false) {
    MenuItem item;
    item.label = std::move(label);
    item.shortcut = std::move(shortcut);
    item.command = Cmd::Shortcut;
    item.key = virtualKey;
    item.ctrl = ctrl;
    item.shift = shift;
    item.alt = alt;
    item.enabled = has_;
    items.push_back(std::move(item));
  }

  void separator() {
    MenuItem item;
    item.separator = true;
    items.push_back(std::move(item));
  }

  void settings() { add(L"ZanBar Settings...", L"", Cmd::ZanBarSettings); }

  void windowItems() {
    const bool zoomed = has_ && IsZoomed(target_);
    const bool topmost = has_ && IsTopmost(target_);
    app(L"Minimize", L"", Cmd::Minimize);
    app(zoomed ? L"Restore" : L"Zoom", L"", Cmd::Zoom);
    app(L"Always on Top", L"", Cmd::AlwaysOnTop, topmost);
    app(L"Center on Screen", L"Ctrl+Alt+C", Cmd::CenterWindow);
    separator();
    app(L"Move to Left Half", L"", Cmd::SnapLeft);
    app(L"Move to Right Half", L"", Cmd::SnapRight);
  }

  void helpItems() {
    add(L"Windows Help", L"", Cmd::HelpWindows);
    separator();
    add(L"About This PC", L"", Cmd::About);
  }

  std::vector<MenuItem> items;

 private:
  bool has_ = false;
  HWND target_ = nullptr;
};

void ApplicationMenu(MenuBuilder& b, const std::wstring& name, AppProfile profile) {
  b.add(L"About " + name, L"", Cmd::AppInformation, b.hasTarget());
  if (profile == AppProfile::VsCode || profile == AppProfile::Terminal)
    b.key(L"Settings...", L"Ctrl+,", VK_OEM_COMMA);
  b.separator();
  b.app(L"Minimize", L"", Cmd::Minimize);
  b.app(L"Bring to Front", L"", Cmd::ActivateWindowCommand);
  b.separator();
  if (profile == AppProfile::Explorer) {
    // Explorer is the Windows shell, so restarting it is the way out of a
    // stuck taskbar instead of only closing the focused folder window.
    b.add(L"Restart " + name, L"", Cmd::RestartExplorer);
    b.separator();
  }
  b.app(L"Quit " + name, L"", Cmd::CloseWindow);
}

void BrowserMenu(MenuBuilder& b, AppProfile profile, const std::wstring& title) {
  const bool firefox = profile == AppProfile::Firefox;
  if (title == L"File") {
    b.key(L"New Tab", L"Ctrl+T", 'T');
    b.key(L"New Window", L"Ctrl+N", 'N');
    b.key(firefox ? L"New Private Window" : L"New Incognito Window",
          firefox ? L"Ctrl+Shift+P" : L"Ctrl+Shift+N", firefox ? 'P' : 'N', true,
          true);
    b.key(L"Open Location...", L"Ctrl+L", 'L');
    b.separator();
    b.key(L"Save Page...", L"Ctrl+S", 'S');
    b.key(L"Print...", L"Ctrl+P", 'P');
    b.separator();
    b.key(L"Close Tab", L"Ctrl+W", 'W');
  } else if (title == L"Edit") {
    b.key(L"Undo", L"Ctrl+Z", 'Z');
    b.key(L"Redo", L"Ctrl+Shift+Z", 'Z', true, true);
    b.separator();
    b.key(L"Cut", L"Ctrl+X", 'X');
    b.key(L"Copy", L"Ctrl+C", 'C');
    b.key(L"Paste", L"Ctrl+V", 'V');
    b.separator();
    b.key(L"Find...", L"Ctrl+F", 'F');
    b.key(L"Find Next", L"F3", VK_F3, false);
    b.key(L"Select All", L"Ctrl+A", 'A');
    b.separator();
    b.settings();
  } else if (title == L"View") {
    b.key(L"Reload", L"F5", VK_F5, false);
    b.key(L"Hard Reload", L"Ctrl+F5", VK_F5);
    b.separator();
    b.key(L"Zoom In", L"Ctrl++", VK_OEM_PLUS);
    b.key(L"Zoom Out", L"Ctrl+-", VK_OEM_MINUS);
    b.key(L"Actual Size", L"Ctrl+0", '0');
    b.separator();
    b.app(L"Enter Full Screen", L"F11", Cmd::ViewFullScreen);
  } else if (title == L"History") {
    b.key(L"Back", L"Alt+Left", VK_LEFT, false, false, true);
    b.key(L"Forward", L"Alt+Right", VK_RIGHT, false, false, true);
    b.key(L"Home", L"Alt+Home", VK_HOME, false, false, true);
    b.separator();
    b.key(L"Show History", L"Ctrl+H", 'H');
    b.key(L"Downloads", L"Ctrl+J", 'J');
  } else if (title == L"Bookmarks") {
    b.key(L"Bookmark This Page", L"Ctrl+D", 'D');
    b.key(L"Show All Bookmarks", L"Ctrl+Shift+O", 'O', true, true);
  } else if (title == L"Window") {
    b.key(L"New Window", L"Ctrl+N", 'N');
    b.separator();
    b.windowItems();
    b.separator();
    b.key(L"Close Window", L"Ctrl+Shift+W", 'W', true, true);
  } else if (title == L"Help") {
    b.key(L"Browser Help", L"F1", VK_F1, false);
    b.separator();
    b.helpItems();
  }
}

void ExplorerMenu(MenuBuilder& b, const std::wstring& title) {
  if (title == L"File") {
    b.key(L"New Window", L"Ctrl+N", 'N');
    b.key(L"New Folder", L"Ctrl+Shift+N", 'N', true, true);
    b.separator();
    b.key(L"Properties", L"Alt+Enter", VK_RETURN, false, false, true);
    b.key(L"Close Window", L"Ctrl+W", 'W');
  } else if (title == L"Edit") {
    b.key(L"Undo", L"Ctrl+Z", 'Z');
    b.separator();
    b.key(L"Cut", L"Ctrl+X", 'X');
    b.key(L"Copy", L"Ctrl+C", 'C');
    b.key(L"Paste", L"Ctrl+V", 'V');
    b.separator();
    b.key(L"Rename", L"F2", VK_F2, false);
    b.key(L"Delete", L"Delete", VK_DELETE, false);
    b.key(L"Select All", L"Ctrl+A", 'A');
    b.separator();
    b.settings();
  } else if (title == L"View") {
    b.key(L"Large Icons", L"Ctrl+Shift+2", '2', true, true);
    b.key(L"Details", L"Ctrl+Shift+6", '6', true, true);
    b.separator();
    b.key(L"Preview Pane", L"Alt+P", 'P', false, false, true);
    b.separator();
    b.app(L"Enter Full Screen", L"F11", Cmd::ViewFullScreen);
  } else if (title == L"Go") {
    b.key(L"Back", L"Alt+Left", VK_LEFT, false, false, true);
    b.key(L"Forward", L"Alt+Right", VK_RIGHT, false, false, true);
    b.key(L"Up One Level", L"Alt+Up", VK_UP, false, false, true);
    b.key(L"Home", L"Alt+Home", VK_HOME, false, false, true);
    b.separator();
    b.key(L"Address Bar", L"Alt+D", 'D', false, false, true);
    b.key(L"Refresh", L"F5", VK_F5, false);
  } else if (title == L"Window") {
    b.windowItems();
    b.separator();
    b.key(L"Close Window", L"Ctrl+W", 'W');
  } else if (title == L"Help") {
    b.helpItems();
  }
}

void NotepadMenu(MenuBuilder& b, const std::wstring& title) {
  if (title == L"File") {
    b.key(L"New Tab", L"Ctrl+T", 'T');
    b.key(L"New Window", L"Ctrl+N", 'N');
    b.key(L"Open...", L"Ctrl+O", 'O');
    b.key(L"Save", L"Ctrl+S", 'S');
    b.key(L"Save As...", L"Ctrl+Shift+S", 'S', true, true);
    b.separator();
    b.key(L"Print...", L"Ctrl+P", 'P');
    b.key(L"Close Tab", L"Ctrl+W", 'W');
  } else if (title == L"Edit") {
    b.key(L"Undo", L"Ctrl+Z", 'Z');
    b.separator();
    b.key(L"Cut", L"Ctrl+X", 'X');
    b.key(L"Copy", L"Ctrl+C", 'C');
    b.key(L"Paste", L"Ctrl+V", 'V');
    b.key(L"Delete", L"Del", VK_DELETE, false);
    b.separator();
    b.key(L"Find...", L"Ctrl+F", 'F');
    b.key(L"Find Next", L"F3", VK_F3, false);
    b.key(L"Replace...", L"Ctrl+H", 'H');
    b.key(L"Go To...", L"Ctrl+G", 'G');
    b.key(L"Select All", L"Ctrl+A", 'A');
    b.key(L"Time/Date", L"F5", VK_F5, false);
    b.separator();
    b.settings();
  } else if (title == L"View") {
    b.key(L"Zoom In", L"Ctrl++", VK_OEM_PLUS);
    b.key(L"Zoom Out", L"Ctrl+-", VK_OEM_MINUS);
    b.key(L"Restore Default Zoom", L"Ctrl+0", '0');
    b.separator();
    b.app(L"Always on Top", L"", Cmd::AlwaysOnTop, b.topmost());
  } else if (title == L"Window") {
    b.windowItems();
    b.separator();
    b.key(L"Close Tab", L"Ctrl+W", 'W');
  } else if (title == L"Help") {
    b.helpItems();
  }
}

void TerminalMenu(MenuBuilder& b, const std::wstring& title) {
  if (title == L"File") {
    b.key(L"New Tab", L"Ctrl+Shift+T", 'T', true, true);
    b.key(L"New Window", L"Ctrl+Shift+N", 'N', true, true);
    b.key(L"Split Pane", L"Alt+Shift+D", 'D', false, true, true);
    b.separator();
    b.key(L"Close Pane", L"Ctrl+Shift+W", 'W', true, true);
    b.key(L"Settings...", L"Ctrl+,", VK_OEM_COMMA);
  } else if (title == L"Edit") {
    b.key(L"Copy", L"Ctrl+Shift+C", 'C', true, true);
    b.key(L"Paste", L"Ctrl+Shift+V", 'V', true, true);
    b.key(L"Select All", L"Ctrl+Shift+A", 'A', true, true);
    b.separator();
    b.key(L"Find...", L"Ctrl+Shift+F", 'F', true, true);
    b.separator();
    b.settings();
  } else if (title == L"View") {
    b.key(L"Zoom In", L"Ctrl++", VK_OEM_PLUS);
    b.key(L"Zoom Out", L"Ctrl+-", VK_OEM_MINUS);
    b.key(L"Restore Default Zoom", L"Ctrl+0", '0');
    b.separator();
    b.app(L"Enter Full Screen", L"F11", Cmd::ViewFullScreen);
  } else if (title == L"Window") {
    b.windowItems();
    b.separator();
    b.key(L"Close Window", L"Alt+F4", VK_F4, false, false, true);
  } else if (title == L"Help") {
    b.helpItems();
  }
}

void VsCodeMenu(MenuBuilder& b, const std::wstring& title) {
  if (title == L"File") {
    b.key(L"New File", L"Ctrl+N", 'N');
    b.key(L"New Window", L"Ctrl+Shift+N", 'N', true, true);
    b.key(L"Open File...", L"Ctrl+O", 'O');
    b.separator();
    b.key(L"Save", L"Ctrl+S", 'S');
    b.key(L"Save As...", L"Ctrl+Shift+S", 'S', true, true);
    b.separator();
    b.key(L"Close Editor", L"Ctrl+W", 'W');
    b.key(L"Close Window", L"Ctrl+Shift+W", 'W', true, true);
  } else if (title == L"Edit") {
    b.key(L"Undo", L"Ctrl+Z", 'Z');
    b.key(L"Redo", L"Ctrl+Shift+Z", 'Z', true, true);
    b.separator();
    b.key(L"Cut", L"Ctrl+X", 'X');
    b.key(L"Copy", L"Ctrl+C", 'C');
    b.key(L"Paste", L"Ctrl+V", 'V');
    b.separator();
    b.key(L"Find...", L"Ctrl+F", 'F');
    b.key(L"Replace...", L"Ctrl+H", 'H');
    b.key(L"Select All", L"Ctrl+A", 'A');
    b.separator();
    b.settings();
  } else if (title == L"Selection") {
    b.key(L"Select All", L"Ctrl+A", 'A');
    b.key(L"Select All Occurrences", L"Ctrl+Shift+L", 'L', true, true);
    b.separator();
    b.key(L"Add Cursor Above", L"Ctrl+Alt+Up", VK_UP, true, false, true);
    b.key(L"Add Cursor Below", L"Ctrl+Alt+Down", VK_DOWN, true, false, true);
    b.separator();
    b.key(L"Copy Line Up", L"Shift+Alt+Up", VK_UP, false, true, true);
    b.key(L"Copy Line Down", L"Shift+Alt+Down", VK_DOWN, false, true, true);
  } else if (title == L"View") {
    b.key(L"Command Palette...", L"Ctrl+Shift+P", 'P', true, true);
    b.separator();
    b.key(L"Explorer", L"Ctrl+Shift+E", 'E', true, true);
    b.key(L"Search", L"Ctrl+Shift+F", 'F', true, true);
    b.key(L"Source Control", L"Ctrl+Shift+G", 'G', true, true);
    b.key(L"Run and Debug", L"Ctrl+Shift+D", 'D', true, true);
    b.key(L"Extensions", L"Ctrl+Shift+X", 'X', true, true);
    b.key(L"Terminal", L"Ctrl+`", VK_OEM_3);
    b.key(L"Problems", L"Ctrl+Shift+M", 'M', true, true);
    b.separator();
    b.key(L"Zoom In", L"Ctrl++", VK_OEM_PLUS);
    b.key(L"Zoom Out", L"Ctrl+-", VK_OEM_MINUS);
    b.key(L"Reset Zoom", L"Ctrl+0", '0');
  } else if (title == L"Go") {
    b.key(L"Back", L"Alt+Left", VK_LEFT, false, false, true);
    b.key(L"Forward", L"Alt+Right", VK_RIGHT, false, false, true);
    b.separator();
    b.key(L"Go to File...", L"Ctrl+P", 'P');
    b.key(L"Go to Symbol...", L"Ctrl+Shift+O", 'O', true, true);
    b.key(L"Go to Line...", L"Ctrl+G", 'G');
    b.key(L"Go to Definition", L"F12", VK_F12, false);
  } else if (title == L"Window") {
    b.windowItems();
    b.separator();
    b.key(L"Close Window", L"Ctrl+Shift+W", 'W', true, true);
  } else if (title == L"Help") {
    b.helpItems();
  }
}

void OfficeMenu(MenuBuilder& b, AppProfile profile, const std::wstring& title) {
  if (title == L"File") {
    b.key(L"New", L"Ctrl+N", 'N');
    b.key(L"Open...", L"Ctrl+O", 'O');
    b.key(L"Save", L"Ctrl+S", 'S');
    b.key(L"Save As...", L"F12", VK_F12, false);
    b.separator();
    b.key(L"Print...", L"Ctrl+P", 'P');
    b.key(L"Close", L"Ctrl+W", 'W');
  } else if (title == L"Edit") {
    b.key(L"Undo", L"Ctrl+Z", 'Z');
    b.key(L"Redo", L"Ctrl+Y", 'Y');
    b.separator();
    b.key(L"Cut", L"Ctrl+X", 'X');
    b.key(L"Copy", L"Ctrl+C", 'C');
    b.key(L"Paste", L"Ctrl+V", 'V');
    b.key(L"Select All", L"Ctrl+A", 'A');
    b.separator();
    b.key(L"Find...", L"Ctrl+F", 'F');
    b.key(L"Replace...", L"Ctrl+H", 'H');
    b.separator();
    b.settings();
  } else if (title == L"View") {
    b.key(L"Zoom In", L"Ctrl++", VK_OEM_PLUS);
    b.key(L"Zoom Out", L"Ctrl+-", VK_OEM_MINUS);
    b.key(L"Reset Zoom", L"Ctrl+0", '0');
    b.separator();
    b.app(L"Always on Top", L"", Cmd::AlwaysOnTop, b.topmost());
  } else if (title == L"Insert") {
    if (profile == AppProfile::Word) {
      b.key(L"Hyperlink...", L"Ctrl+K", 'K');
      b.key(L"Comment", L"Ctrl+Alt+M", 'M', true, false, true);
      b.key(L"Page Break", L"Ctrl+Enter", VK_RETURN);
      b.key(L"Date", L"Alt+Shift+D", 'D', false, true, true);
    } else if (profile == AppProfile::Excel) {
      b.key(L"Function...", L"Shift+F3", VK_F3, false, true);
      b.key(L"Chart", L"Alt+F1", VK_F1, false, false, true);
      b.key(L"Hyperlink...", L"Ctrl+K", 'K');
      b.key(L"Comment", L"Shift+F2", VK_F2, false, true);
    } else {
      b.key(L"New Slide", L"Ctrl+M", 'M');
      b.key(L"Hyperlink...", L"Ctrl+K", 'K');
      b.key(L"Comment", L"Ctrl+Alt+M", 'M', true, false, true);
    }
  } else if (title == L"Format") {
    b.key(L"Bold", L"Ctrl+B", 'B');
    b.key(L"Italic", L"Ctrl+I", 'I');
    b.key(L"Underline", L"Ctrl+U", 'U');
    b.separator();
    if (profile == AppProfile::Excel) {
      b.key(L"Format Cells...", L"Ctrl+1", '1');
      b.key(L"Currency Format", L"Ctrl+Shift+4", '4', true, true);
      b.key(L"Percent Format", L"Ctrl+Shift+5", '5', true, true);
    } else if (profile == AppProfile::Word) {
      b.key(L"Font...", L"Ctrl+D", 'D');
    } else {
      b.key(L"Font...", L"Ctrl+T", 'T');
    }
    b.separator();
    b.key(L"Align Left", L"Ctrl+L", 'L');
    b.key(L"Align Center", L"Ctrl+E", 'E');
    b.key(L"Align Right", L"Ctrl+R", 'R');
  } else if (title == L"Window") {
    b.windowItems();
    b.separator();
    b.key(L"Close Window", L"Ctrl+W", 'W');
  } else if (title == L"Help") {
    b.helpItems();
  }
}

void GenericMenu(MenuBuilder& b, const std::wstring& title) {
  if (title == L"File") {
    b.app(L"New Window", L"Ctrl+N", Cmd::FileNew);
    b.app(L"Open...", L"Ctrl+O", Cmd::FileOpen);
    b.app(L"Save", L"Ctrl+S", Cmd::FileSave);
    b.separator();
    b.app(L"Close Window", L"Ctrl+W", Cmd::FileClose);
  } else if (title == L"Edit") {
    b.app(L"Undo", L"Ctrl+Z", Cmd::EditUndo);
    b.app(L"Redo", L"Ctrl+Y", Cmd::EditRedo);
    b.separator();
    b.app(L"Cut", L"Ctrl+X", Cmd::EditCut);
    b.app(L"Copy", L"Ctrl+C", Cmd::EditCopy);
    b.app(L"Paste", L"Ctrl+V", Cmd::EditPaste);
    b.app(L"Select All", L"Ctrl+A", Cmd::EditSelectAll);
    b.separator();
    b.settings();
  } else if (title == L"View") {
    b.key(L"Zoom In", L"Ctrl++", VK_OEM_PLUS);
    b.key(L"Zoom Out", L"Ctrl+-", VK_OEM_MINUS);
    b.key(L"Reset Zoom", L"Ctrl+0", '0');
    b.separator();
    b.app(L"Enter Full Screen", L"F11", Cmd::ViewFullScreen);
    b.app(L"Always on Top", L"", Cmd::AlwaysOnTop, b.topmost());
  } else if (title == L"Window") {
    b.windowItems();
  } else if (title == L"Help") {
    b.helpItems();
  }
}

}  // namespace

std::vector<MenuItem> Bar::BuildMenu(int index) const {
  const bool hasTarget = target_.window && IsWindow(target_.window);
  MenuBuilder b(hasTarget, target_.window);
  if (index == kAppMenuIndex) {
    const std::wstring name = target_.name.empty() ? L"Application" : target_.name;
    ApplicationMenu(b, name, ProfileForTarget());
    return b.items;
  }
  if (index < 0 || index >= MenuCount()) return b.items;

  if (index == 0) {
    b.add(L"About This PC", L"", Cmd::About);
    b.add(L"System Settings...", L"", Cmd::Settings);
    b.add(L"Microsoft Store...", L"", Cmd::AppStore);
    b.separator();
    b.add(L"Task Manager...", L"Ctrl+Shift+Esc", Cmd::TaskManager);
    b.separator();
    b.add(L"Lock Screen", L"Win+L", Cmd::LockScreen);
    b.add(L"Sleep", L"", Cmd::Sleep);
    b.add(L"Restart...", L"", Cmd::Restart);
    b.add(L"Shut Down...", L"", Cmd::ShutDown);
    b.separator();
    b.add(L"Log Out...", L"", Cmd::LogOut);
    b.separator();
    b.add(L"Quit ZanBar", L"", Cmd::Quit);
    return b.items;
  }

  const AppProfile profile = ProfileForTarget();
  const std::vector<std::wstring> titles = MenuTitles();
  if (index > (int)titles.size()) return b.items;
  const std::wstring& title = titles[(size_t)index - 1];

  switch (profile) {
    case AppProfile::Browser:
    case AppProfile::Firefox:
      BrowserMenu(b, profile, title);
      break;
    case AppProfile::Explorer:
      ExplorerMenu(b, title);
      break;
    case AppProfile::Notepad:
      NotepadMenu(b, title);
      break;
    case AppProfile::Terminal:
      TerminalMenu(b, title);
      break;
    case AppProfile::VsCode:
      VsCodeMenu(b, title);
      break;
    case AppProfile::Word:
    case AppProfile::Excel:
    case AppProfile::PowerPoint:
      OfficeMenu(b, profile, title);
      break;
    case AppProfile::Generic:
    default:
      GenericMenu(b, title);
      break;
  }
  return b.items;
}

void Bar::ExecuteMenuItem(const MenuItem& item) {
  if (item.separator || !item.enabled || item.command == Cmd::None) return;
  if (item.command == Cmd::Shortcut) {
    if (target_.window && IsWindow(target_.window))
      SendShortcut(target_.window, item.key, item.ctrl, item.shift, item.alt);
    return;
  }
  ExecuteCommand(item.command);
}

void Bar::ExecuteFromOverlay(const MenuItem& item) {
  if (overlay_ && overlay_->IsOpen()) overlay_->Close(true);
  ExecuteMenuItem(item);
}

}  // namespace wb
