@echo off
setlocal
rem ==========================================================================
rem  ChordMonitor test host: brings up the GUI, simulates clicks, screenshots,
rem  round-trips the plugin state.
rem
rem    test.bat            build and run the checks
rem    test.bat --gui      extra args are passed straight through
rem
rem  Screenshots are written as .bmp into build\.
rem ==========================================================================

cd /d "%~dp0"
call "%~dp0..\msvc-env.bat"
if errorlevel 1 exit /b 1

if not exist build mkdir build
if not exist build\test mkdir build\test

cl /nologo /O2 /std:c++17 /EHsc /utf-8 /W3 ^
  /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 ^
  /I ..\..\third_party\clap\include ^
  /Fo:build\test\ /Fe:build\test_host.exe ^
  src\test_host.cpp ^
  /link user32.lib gdi32.lib ole32.lib oleaut32.lib shell32.lib version.lib
if errorlevel 1 exit /b 1

build\test_host.exe build\ChordMonitor.clap %*
