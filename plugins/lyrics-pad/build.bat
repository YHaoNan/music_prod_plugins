@echo off
setlocal
rem ==========================================================================
rem  LyricsPad build script. Same usage as chord-monitor\build.bat
rem
rem    build.bat                       build, then copy to D:/Audio/Plugins
rem    build.bat D:/Somewhere/Plugins  build, then copy to that folder
rem    set CLAP_OUT=...                same thing via environment variable
rem
rem  Output: build\LyricsPad.clap
rem  KEEP THIS FILE PURE ASCII AND CRLF.
rem ==========================================================================

cd /d "%~dp0"
call "%~dp0..\msvc-env.bat"
if errorlevel 1 exit /b 1

if not exist "..\..\third_party\clap\include\clap\clap.h" (
    echo [x] third_party\clap is missing.
    echo     Run this in the repo root first:
    echo       git submodule update --init --recursive
    exit /b 1
)

if not exist build mkdir build

cl /nologo /LD /O2 /std:c++17 /EHsc /utf-8 /W3 ^
  /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 ^
  /I ..\..\third_party\clap\include ^
  /Fo:build\ /Fd:build\ ^
  src\main.cpp ^
  /link /OUT:build\LyricsPad.clap ^
  user32.lib gdi32.lib imm32.lib ole32.lib shell32.lib uxtheme.lib
if errorlevel 1 exit /b 1

set "DEST=%~1"
if "%DEST%"=="" set "DEST=%CLAP_OUT%"
if "%DEST%"=="" set "DEST=D:/Audio/Plugins"

if exist "%DEST%\" (
    copy /y "build\LyricsPad.clap" "%DEST%\" >nul
    if errorlevel 1 (
        echo [!] Copy failed - target is locked. Close Bitwig and retry.
    ) else (
        echo [ok] deployed to %DEST%
    )
) else (
    echo [i] %DEST% not found, skipped copy. Binary is at build\LyricsPad.clap
)

echo BUILD_OK
exit /b 0
