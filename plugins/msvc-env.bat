@echo off
rem ==========================================================================
rem  Shared MSVC / Windows SDK detection. Call it from a build script:
rem      call "%~dp0..\msvc-env.bat"
rem      if errorlevel 1 exit /b 1
rem
rem  It deliberately does NOT use setlocal, because PATH / INCLUDE / LIB must
rem  stay in the caller's environment. Exit code 0 = ok, 1 = toolchain missing.
rem
rem  KEEP THIS FILE PURE ASCII AND CRLF. cmd.exe reads batch files with the
rem  console code page; multi-byte UTF-8 comments can be cut in half and the
rem  rest of the line gets executed as a command.
rem ==========================================================================

rem Already inside a VS "x64 Native Tools" prompt? Then just use it.
where cl >nul 2>&1
if not errorlevel 1 goto done

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_tools

set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto no_tools

rem Pick the highest MSVC version (dir /o-n sorts names descending).
set "MSVC="
for /f "delims=" %%d in ('dir /b /ad /o-n "%VSDIR%\VC\Tools\MSVC" 2^>nul') do if not defined MSVC set "MSVC=%VSDIR%\VC\Tools\MSVC\%%d"

rem Pick the highest Windows SDK. The findstr filter keeps "cppwinrt" out.
set "SDKROOT=%ProgramFiles(x86)%\Windows Kits\10"
set "SDKVER="
for /f "delims=" %%d in ('dir /b /ad /o-n "%SDKROOT%\Include" 2^>nul ^| findstr /b "10."') do if not defined SDKVER set "SDKVER=%%d"

if not defined MSVC goto no_tools
if not defined SDKVER goto no_tools

set "PATH=%MSVC%\bin\Hostx64\x64;%PATH%"
set "INCLUDE=%MSVC%\include;%SDKROOT%\Include\%SDKVER%\ucrt;%SDKROOT%\Include\%SDKVER%\shared;%SDKROOT%\Include\%SDKVER%\um;%SDKROOT%\Include\%SDKVER%\winrt"
set "LIB=%MSVC%\lib\x64;%SDKROOT%\Lib\%SDKVER%\ucrt\x64;%SDKROOT%\Lib\%SDKVER%\um\x64"

echo [i] MSVC = %MSVC%
echo [i] SDK  = %SDKVER%
exit /b 0

:no_tools
echo [x] MSVC compiler not found.
echo     Install Visual Studio 2022 with the "Desktop development with C++"
echo     workload, or open "x64 Native Tools Command Prompt for VS 2022"
echo     and run this script from there.
exit /b 1

:done
exit /b 0
