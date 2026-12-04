@echo off
rem Builds NicoEngine.exe, the engine: its editor, viewer and host of the games, with MSVC. It
rem is one program for every game that is found: Sega Rally 2, Star Wars
rem Trilogy, The Lost World.
rem Usage: build_engine.bat [folder of a game] [folder of another game] ...
rem A game not given is looked for in SR2_DIR / SWT_DIR / LW_DIR, then next to
rem this folder (..\SegaRally2Native, ..\StarWarsTrilogyNative,
rem ..\LostWorldNative), then in every folder inside NICO_GAMES, the folder the
rem games are kept in (if it is set: setx NICO_GAMES D:\Games, once), whatever their folders are
rem called.
rem The renderer is the engine's own (render\). What reads a game's snapshot
rem is still compiled from that game's sources, so the game has to be there,
rem built once with its own build.bat. The tools are the game's too (Visual
rem Studio 2022 with the C++ tools: its install.bat), and so are the libraries
rem (the first game's third_party).
rem A game that was built in its folder (its build\gen, made from the ROM) can
rem also be run by the viewer, F5. Its recompiled program is
rem compiled again for that, the first time.
setlocal
cd /d "%~dp0"
rem Started with a double click (cmd /c): keep the window open at the end so the
rem message can be read
set "PAUSE_AT_END="
for %%a in (%cmdcmdline%) do if /i "%%~a"=="/c" set PAUSE_AT_END=1

rem Which game a folder holds is read from its sources (:which_game)
set "SR2="
set "SWT="
set "LW="
:next_arg
if "%~1"=="" goto args_done
call :which_game "%~f1"
if errorlevel 1 goto not_a_game
shift
goto next_arg
:args_done
if not defined SR2 if defined SR2_DIR call :which_game "%SR2_DIR%"
if not defined SWT if defined SWT_DIR call :which_game "%SWT_DIR%"
if not defined LW if defined LW_DIR call :which_game "%LW_DIR%"
if not defined SR2 call :which_game "%~dp0..\SegaRally2Native"
if not defined SWT call :which_game "%~dp0..\StarWarsTrilogyNative"
if not defined LW call :which_game "%~dp0..\LostWorldNative"
rem (each folder in there is asked which game it is; one that is none is passed over)
if defined NICO_GAMES if exist "%NICO_GAMES%\" for /d %%d in ("%NICO_GAMES%\*") do call :which_game "%%~fd"
if not defined SR2 if not defined SWT if not defined LW goto no_game
if defined SR2 echo Sega Rally 2:      "%SR2%"
if not defined SR2 echo Sega Rally 2:      not found, the viewer is built without it
if defined SWT echo Star Wars Trilogy: "%SWT%"
if not defined SWT echo Star Wars Trilogy: not found, the viewer is built without it
if defined LW echo The Lost World:    "%LW%"
if not defined LW echo The Lost World:    not found, the viewer is built without it

rem The build tools: those of the first game found (they are the same)
set "GAME=%SR2%"
if not defined GAME set "GAME=%SWT%"
if not defined GAME set "GAME=%LW%"
if not exist "%GAME%\tools\find_vs.bat" goto no_tools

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
echo [2/2] Building ^(the first time takes a good while: the shader compiler is built too,
echo       and the recompiled program of each game the viewer can run^)
rem (a game that was not found is given as an empty folder: CMake leaves it out)
"%CMAKE%" -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DSR2_DIR=%SR2%" "-DSWT_DIR=%SWT%" "-DLW_DIR=%LW%" || goto fail
"%CMAKE%" --build build --target NicoEngine || goto fail
copy /y build\NicoEngine.exe NicoEngine.exe >nul || goto fail
rem NVIDIA's DLSS next to the program, where CMake could download it: the options'
rem DLAA and DLSS (NVIDIA's own file, never kept in this repository)
if exist build\nvngx_dlss.dll copy /y build\nvngx_dlss.dll nvngx_dlss.dll >nul
rem (the program was called NicoViewer.exe before: an old one left here would be run by mistake)
if exist NicoViewer.exe del NicoViewer.exe
rem Where each game is, for the viewer: it works in the folder of the game a
rem snapshot is from (a game left out this time: no file of an earlier build)
if exist viewer_game_sr2.txt del viewer_game_sr2.txt
if exist viewer_game_swt.txt del viewer_game_swt.txt
if exist viewer_game_lw.txt del viewer_game_lw.txt
if defined SR2 >viewer_game_sr2.txt echo(%SR2%
if defined SWT >viewer_game_swt.txt echo(%SWT%
if defined LW >viewer_game_lw.txt echo(%LW%
echo.
echo Done: NicoEngine.exe, with
if defined SR2 echo   Sega Rally 2
if defined SWT echo   Star Wars Trilogy
if defined LW echo   The Lost World
echo Press F9 in a game to save a snapshot, then run NicoEngine.exe: it opens
echo the newest one, of any of them. O opens another. F5 runs the game, where
echo the viewer was built able to.
if defined PAUSE_AT_END pause
exit /b 0

:fail
echo.
echo Build failed: see the message above.
if defined PAUSE_AT_END pause
exit /b 1

:which_game
rem Sets SR2, SWT or LW to the folder %1 if it is that game's (the first one
rem given stays); fails if it is none of them. A game that keeps its side for
rem the engine (src\engine\nico_game.cmake) names itself there; the others are
rem told by their own renderer's sources
if exist "%~1\src\engine\nico_game.cmake" goto by_side
if not exist "%~1\src\video\r3d_renderer.cpp" exit /b 1
if exist "%~1\src\video\r3d_dust.cpp" goto is_sr2
if exist "%~1\src\video\r3d_explosions.cpp" goto is_swt
if exist "%~1\src\video\r3d_rain.cpp" goto is_lw
exit /b 1
:by_side
findstr /b /c:"set(NICO_GAME_ID sr2)" "%~1\src\engine\nico_game.cmake" >nul && goto is_sr2
findstr /b /c:"set(NICO_GAME_ID swt)" "%~1\src\engine\nico_game.cmake" >nul && goto is_swt
findstr /b /c:"set(NICO_GAME_ID lw)" "%~1\src\engine\nico_game.cmake" >nul && goto is_lw
exit /b 1
:is_sr2
if not defined SR2 set "SR2=%~f1"
exit /b 0
:is_swt
if not defined SWT set "SWT=%~f1"
exit /b 0
:is_lw
if not defined LW set "LW=%~f1"
exit /b 0

:try_cmake
rem Sets CMAKE to the cmake.exe in %1 if it is at least the version glslang asks for
"%~1" -P "%GAME%\tools\cmake_version.cmake" >nul 2>&1
if not errorlevel 1 set "CMAKE=%~1"
exit /b 0

:old_cmake
echo The CMake of Visual Studio ^("%VSDIR%"^) is too old: this needs CMake 3.27 or newer.
echo Update Visual Studio ^(Visual Studio Installer, Update button^) or run the game's install.bat, which updates it.
goto fail

:not_a_game
echo "%~f1" is not the folder of Sega Rally 2 Native, Star Wars Trilogy Native or Lost World Native.
goto fail
:no_game
echo No game found. Give the folders of the games there are, of Sega Rally 2 Native,
echo Star Wars Trilogy Native and Lost World Native:
echo   build_engine.bat D:\code\SegaRally2Native D:\code\StarWarsTrilogyNative D:\code\LostWorldNative
echo ^(or set SR2_DIR, SWT_DIR and LW_DIR, or keep the games next to this folder,
echo or set NICO_GAMES to the folder they are all in^).
goto fail
:no_tools
echo "%GAME%\tools\find_vs.bat" is missing: is that folder a whole checkout of the game?
goto fail
:no_vs
echo Visual Studio 2022 with the x64 C++ tools and CMake not found.
echo Run the game's install.bat: it installs them.
goto fail
:no_sdk
echo Visual Studio is in "%VSDIR%" but there is no Windows SDK. Run the game's install.bat: it adds
echo it. Or add "Windows 11 SDK" in the Visual Studio Installer ^(Individual components^).
goto fail
