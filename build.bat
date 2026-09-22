@echo off
rem ============================================================
rem  液态灵动岛UI套件 一键编译 (Windows)
rem  1) 自动找 NDK: 先看环境变量 ANDROID_NDK_HOME / ANDROID_NDK,
rem     再找 %LOCALAPPDATA%\Android\Sdk\ndk\ 下最新版本
rem  2) ndk-build 的 make 在中文路径下建不出 obj 目录, 所以先做一个
rem     ASCII 路径的目录联接 (junction) 指向本目录, 再从联接路径编译
rem  产物: libs\arm64-v8a\LiquidIsland  (可执行文件, push 到手机 /data/local/tmp 用 root 运行)
rem ============================================================
setlocal EnableDelayedExpansion
set NDK=
if defined ANDROID_NDK_HOME set NDK=%ANDROID_NDK_HOME%
if not defined NDK if defined ANDROID_NDK set NDK=%ANDROID_NDK%
if not defined NDK (
    for /f "delims=" %%d in ('dir /b /ad /o-n "%LOCALAPPDATA%\Android\Sdk\ndk" 2^>nul') do (
        if not defined NDK set NDK=%LOCALAPPDATA%\Android\Sdk\ndk\%%d
    )
)
if not defined NDK (
    echo [ERR] 找不到 NDK. 请设置环境变量 ANDROID_NDK_HOME 指向 NDK 目录 ^(含 ndk-build.cmd^)
    exit /b 1
)
if not exist "%NDK%\ndk-build.cmd" (
    echo [ERR] %NDK% 里没有 ndk-build.cmd
    exit /b 1
)
echo [NDK] %NDK%

set LINK=C:\ndk_out\liquid_island_kit
set HERE=%~dp0
if "%HERE:~-1%"=="\" set HERE=%HERE:~0,-1%

if not exist "C:\ndk_out" mkdir "C:\ndk_out"
if exist "%LINK%" rmdir "%LINK%"
mklink /J "%LINK%" "%HERE%" >nul || (echo [ERR] mklink 失败 & exit /b 1)

pushd "%LINK%"
call "%NDK%\ndk-build.cmd" NDK_PROJECT_PATH=%LINK% APP_BUILD_SCRIPT=%LINK%\jni\Android.mk NDK_APPLICATION_MK=%LINK%\jni\Application.mk -j8 %*
set RC=%ERRORLEVEL%
popd
if %RC% neq 0 (echo [ERR] 编译失败 & exit /b %RC%)
echo.
echo [OK] libs\arm64-v8a\LiquidIsland
endlocal
