@echo off
rem Builds the capture viewer (NicoViewer.exe, docs\VIEWER.md) with MSVC.
rem Usage: build_viewer.bat [folder of SegaRally2Native]
rem (or set SR2_DIR; without either, SegaRally2Native next to this folder)
rem The viewer is built with that game's renderer and opens its snapshots, so
rem the game has to be there, built once with its own build.bat. The tools are
rem the game's too (Visual Studio 2022 with the C++ tools: its install.bat).
setlocal
cd /d "%~dp0"
rem Started with a double click (cmd /c): keep the window open at the end so the
rem message can be read
set "PAUSE_AT_END="
for %%a in (%cmdcmdline%) do if /i "%%~a"=="/c" set PAUSE_AT_END=1

set "GAME=%~1"
if "%GAME%"=="" set "GAME=%SR2_DIR%"
if "%GAME%"=="" set "GAME=%~dp0..\SegaRally2Native"
for %%i in ("%GAME%") do set "GAME=%%~fi"
if not exist "%GAME%\src\video\r3d_renderer.cpp" goto no_game
if not exist "%GAME%\tools\find_vs.bat" goto no_game

call "%GAME%\tools\find_vs.bat"
if errorlevel 2 goto no_sdk
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" goto no_vs
echo [1/2] Setting up Visual Studio ^("%VSDIR%"^)
rem (the three steps below are the game's build.bat's: see the reasons there)
set "PATH=%PATH:"=%"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >"%TEMP%\nico_vcvars.log" 2>&1 || (
    type "%TEMP%\nico_vcvars.log"
    echo Visual Studio setup failed. Check that the "Windows 11 SDK" component is installed.
    goto fail
)
chcp 65001 >nul
set "OLD_CMAKE=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%OLD_CMAKE%" goto no_vs
set "CMAKE="
call :try_cmake "%OLD_CMAKE%"
if defined CMAKE goto cmake_ok
for /f "delims=" %%i in ('where cmake 2^>nul') do if not defined CMAKE call :try_cmake "%%i"
if not defined CMAKE goto old_cmake
echo The CMake of Visual Studio is too old, using "%CMAKE%"
:cmake_ok
echo [2/2] Building ^(the first time takes a few minutes: the shader compiler is built too^)
"%CMAKE%" -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DSR2_DIR=%GAME%" || goto fail
"%CMAKE%" --build build --target NicoViewer || goto fail
copy /y build\NicoViewer.exe NicoViewer.exe >nul
rem Where the game is, for the viewer: it works in that folder
>viewer_game.txt echo(%GAME%
echo.
echo Done: NicoViewer.exe ^(press F9 in the game to save a snapshot, then run it^)
if defined PAUSE_AT_END pause
exit /b 0

:fail
echo.
echo Build failed: see the message above.
if defined PAUSE_AT_END pause
exit /b 1

:try_cmake
rem Sets CMAKE to the cmake.exe in %1 if it is at least the version glslang asks for
"%~1" -P "%GAME%\tools\cmake_version.cmake" >nul 2>&1
if not errorlevel 1 set "CMAKE=%~1"
exit /b 0

:old_cmake
echo The CMake of Visual Studio ^("%VSDIR%"^) is too old: this needs CMake 3.27 or newer.
echo Update Visual Studio ^(Visual Studio Installer, Update button^) or run the game's install.bat, which updates it.
goto fail

:no_game
echo Sega Rally 2 Native not found in "%GAME%".
echo Give its folder: build_viewer.bat D:\code\SegaRally2Native ^(or set SR2_DIR^).
goto fail
:no_vs
echo Visual Studio 2022 with the x64 C++ tools and CMake not found.
echo Run the game's install.bat: it installs them.
goto fail
:no_sdk
echo Visual Studio is in "%VSDIR%" but there is no Windows SDK. Run the game's install.bat: it adds
echo it. Or add "Windows 11 SDK" in the Visual Studio Installer ^(Individual components^).
goto fail
