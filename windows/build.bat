@echo off
rem Build the Windows (Win32 + Direct3D 11) demo with MSVC.
rem Run from anywhere; needs Visual Studio with the "Desktop development with C++" workload.
setlocal
cd /d "%~dp0"

where cl >nul 2>nul
if not errorlevel 1 goto :compile

rem cl.exe is not on PATH: locate Visual Studio and load its x64 environment
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :no_vs
set "VSDIR="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto :no_vs
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
where cl >nul 2>nul
if errorlevel 1 goto :no_vs

:compile
if not exist build mkdir build
cl /nologo /utf-8 /std:c++17 /O2 /MT /EHsc /W3 /DUNICODE /D_UNICODE ^
   /I imgui /I imgui\backends /I ..\jni\include /I ..\jni\include\ImGui\My_font ^
   main.cpp ytbl_dx11.cpp ..\jni\src\LiquidIsland\liquid_island.cpp ^
   imgui\imgui.cpp imgui\imgui_draw.cpp imgui\imgui_tables.cpp imgui\imgui_widgets.cpp ^
   imgui\backends\imgui_impl_win32.cpp imgui\backends\imgui_impl_dx11.cpp ^
   /Fo:build\ /Fe:build\LiquidIslandDemo.exe ^
   /link /SUBSYSTEM:WINDOWS d3d11.lib d3dcompiler.lib dxgi.lib dwmapi.lib user32.lib gdi32.lib imm32.lib
if errorlevel 1 goto :failed
echo [build] OK: %~dp0build\LiquidIslandDemo.exe
exit /b 0

:no_vs
echo [build] cl.exe not found. Install Visual Studio with the "Desktop development with C++" workload,
echo [build] or open an "x64 Native Tools Command Prompt" and run this script from there.
exit /b 1

:failed
echo [build] FAILED
exit /b 1
