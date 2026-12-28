@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
setlocal EnableExtensions DisableDelayedExpansion
if not defined WATCOM goto usage
if "%~2"=="" goto usage
set "OUT=%~f1"
set "OBJ=%~f2"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
if not exist "%OBJ%" mkdir "%OBJ%" || exit /b 1
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h"
set "TEMP=%OBJ%"
set "TMP=%OBJ%"
pushd "%OBJ%" || exit /b 1
wcc -q -ml -zw -bt=windows -ox -s -wx -I"%WATCOM%\h\win" -fo=block16.obj "%~dp0block16.c" || goto fail
> block16.lnk echo system windows
>> block16.lnk echo name BLOCK16.EXE
>> block16.lnk echo option modname=BLOCK16
>> block16.lnk echo option quiet, heapsize=1024, stack=8192
>> block16.lnk echo file block16.obj
wlink @block16.lnk || goto fail
copy /y BLOCK16.EXE "%OUT%\BLOCK16.EXE" >nul || goto fail
popd
exit /b 0

:fail
popd
exit /b 1

:usage
echo Set WATCOM and run build-block16.cmd output-dir temp-dir
exit /b 2
