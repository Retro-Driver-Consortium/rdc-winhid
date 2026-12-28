@rem SPDX-License-Identifier: GPL-2.0-or-later
@echo off
setlocal
for %%I in ("%~dp0..\..\..\..") do set "ROOT=%%~fI"
if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
set "BIN=%WATCOM%\binnt64"
if not exist "%BIN%\wcc386.exe" set "BIN=%WATCOM%\binnt"
if not exist "%BIN%\wcc386.exe" exit /b 1
if not exist "%BIN%\wcc.exe" exit /b 1

set "OUT=%ROOT%\out\host\hid-ring"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
set "INCLUDE=%WATCOM%\h"
set "TEMP=%OUT%"
set "TMP=%OUT%"
pushd "%OUT%" || exit /b 1

set "FLAGS=-q -wx -we -s -zl"
"%BIN%\wcc386.exe" %FLAGS% -bt=windows -mf -I"%ROOT%\src\include" -fo=hidkeyboard-flat.obj "%ROOT%\src\core\hid\hidkeyboard.c" || goto fail
"%BIN%\wcc.exe" %FLAGS% -bt=dos -ml -I"%ROOT%\src\include" -fo=hidkeyboard-dos.obj "%ROOT%\src\core\hid\hidkeyboard.c" || goto fail
popd
exit /b 0

:fail
popd
exit /b 1
