@echo off
setlocal
if not exist build mkdir build
if not exist assets mkdir assets

set RES_ARG=
if exist assets\mydesk.ico (
    echo [1/2] Compiling application icon resource...
    windres app.rc -O coff -o build\app.res
    if errorlevel 1 exit /b 1
    set RES_ARG=build\app.res
)

echo [2/2] Compiling Mydesk v2.0 (C++20 + Direct2D + LTO Extreme Optimization)...
g++ -std=c++20 -O3 -flto -s -Wall -Wextra -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 ^
    -mwindows -municode ^
    src\main.cpp ^
    src\win11_theme.cpp ^
    src\brand_icon.cpp ^
    src\image_processor.cpp ^
    src\shell_utils.cpp ^
    src\yaml_store.cpp ^
    src\dialogs.cpp ^
    src\control_panel.cpp ^
    src\dock_window.cpp ^
    %RES_ARG% ^
    -o build\Mydesk.exe ^
    -ld2d1 -ldwrite -ldwmapi -lwindowscodecs -lole32 -loleaut32 -lshell32 -lshlwapi -luuid -lcomctl32 -lpsapi -ladvapi32 -luser32 -lgdi32 ^
    -static-libgcc -static-libstdc++ -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic

if errorlevel 1 exit /b 1
copy /Y build\Mydesk.exe Mydesk.exe >nul
if exist ..\MydeskData copy /Y build\Mydesk.exe ..\Mydesk.exe >nul
echo Build succeeded: build\Mydesk.exe
endlocal
