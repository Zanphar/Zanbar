@echo off
setlocal
cd /d "%~dp0"

where g++ >nul 2>nul
if errorlevel 1 (
  echo [ZanBar] g++ was not found on PATH. Install MinGW-w64 or MSYS2 and try again.
  exit /b 1
)
where windres >nul 2>nul
if errorlevel 1 (
  echo [ZanBar] windres was not found on PATH. Install MinGW-w64 binutils and try again.
  exit /b 1
)

if not exist build mkdir build
if not exist dist mkdir dist

echo [ZanBar] Compiling resources...
windres -I res res\zanbar.rc -O coff -o build\zanbar_res.o
if errorlevel 1 exit /b 1

echo [ZanBar] Compiling and linking...
g++ -std=c++20 -O2 -municode -mwindows ^
  -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN ^
  src\common.cpp src\system.cpp src\apps.cpp src\tray.cpp src\shelltray.cpp src\bar.cpp src\menus.cpp src\display_layout.cpp src\overlay.cpp src\watchdog.cpp src\main.cpp ^
  build\zanbar_res.o -o dist\ZanBar.exe ^
  -static -static-libgcc -static-libstdc++ ^
  -lgdiplus -luser32 -lgdi32 -lole32 -loleaut32 -luuid -lshell32 -lshlwapi ^
  -luiautomationcore -ldwmapi -lcomctl32 -lwlanapi -lbthprops -ldxva2 ^
  -lpowrprof -lshcore -ladvapi32 -lversion -lmmdevapi
if errorlevel 1 exit /b 1

echo [ZanBar] Built dist\ZanBar.exe

echo [ZanBar] Compiling uninstaller resources...
windres -I res installer\uninstall.rc -O coff -o build\zanbar_uninstall_res.o
if errorlevel 1 exit /b 1

echo [ZanBar] Building uninstaller...
g++ -std=c++20 -O2 -municode -mwindows ^
  -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN ^
  -DZANBAR_UNINSTALLER ^
  installer\installer.cpp build\zanbar_uninstall_res.o -o dist\ZanBar-Uninstall.exe ^
  -static -static-libgcc -static-libstdc++ ^
  -lgdiplus -lgdi32 -ldwmapi -lole32 -luuid -lshell32 -lshlwapi -ladvapi32 -lversion
if errorlevel 1 exit /b 1

echo [ZanBar] Compiling installer resources...
windres -I res installer\setup.rc -O coff -o build\zanbar_setup_res.o
if errorlevel 1 exit /b 1

echo [ZanBar] Building installer...
g++ -std=c++20 -O2 -municode -mwindows ^
  -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN ^
  installer\installer.cpp build\zanbar_setup_res.o -o dist\ZanBar-Setup.exe ^
  -static -static-libgcc -static-libstdc++ ^
  -lgdiplus -lgdi32 -ldwmapi -lole32 -luuid -lshell32 -lshlwapi -ladvapi32 -lversion
if errorlevel 1 exit /b 1

echo [ZanBar] Built dist\ZanBar-Uninstall.exe and dist\ZanBar-Setup.exe
endlocal
