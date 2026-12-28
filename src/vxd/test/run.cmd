@echo off
rem run.cmd
rem
rem Builds and runs the winfix helper test with the same kit as the Windows build.

setlocal EnableExtensions DisableDelayedExpansion
set SRC=%~dp0
for %%I in ("%~dp0..\..\..") do set "ROOT=%%~fI"
if not defined PLATFORMDIR set "PLATFORMDIR=%ROOT%\..\plat-dev"
for %%I in ("%PLATFORMDIR%") do set "PLATFORMDIR=%%~fI"
powershell -NoProfile -File "%ROOT%\scripts\check-platform-pin.ps1" || goto fail
if "%WATCOM%"=="" set WATCOM=%ROOT%\tools\watcom
if not exist "%WATCOM%\h" goto nowatcom
set PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%
set INCLUDE=%WATCOM%\h

pushd "%SRC%"
wcl386 -q -bt=nt -ox -s -wx -I"%ROOT%\src\vxd\installer" -I"%ROOT%\src\include" -I"%PLATFORMDIR%\src\host\9x\inc" winfix.c || (popd & goto fail)
"%SRC%winfix.exe"
set RC=%ERRORLEVEL%
del "%SRC%winfix.exe"
del "%SRC%winfix.obj"
popd
exit /b %RC%

:nowatcom
echo Required build kit not found.
exit /b 1
:fail
echo Test build failed
exit /b 1
