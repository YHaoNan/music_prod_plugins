@echo off
setlocal
rem ==========================================================================
rem  LyricsPad test host: types text (debounce check), clicks the font buttons,
rem  round-trips the plugin state, checks audio passthrough.
rem
rem    test.bat                 run the checks
rem    test.bat --shot=out.bmp  also capture a screenshot
rem ==========================================================================

cd /d "%~dp0"
call "%~dp0..\msvc-env.bat"
if errorlevel 1 exit /b 1

if not exist build mkdir build
if not exist build\t mkdir build\t

cl /nologo /O2 /std:c++17 /EHsc /utf-8 /W3 ^
  /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 ^
  /I ..\..\third_party\clap\include ^
  /Fo:build\t\ /Fe:build\test_pad.exe ^
  src\test_pad.cpp ^
  /link user32.lib gdi32.lib imm32.lib ole32.lib shell32.lib uxtheme.lib
if errorlevel 1 exit /b 1

build\test_pad.exe build\LyricsPad.clap %*
