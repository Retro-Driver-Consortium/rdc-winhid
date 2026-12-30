@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Build RDCUPAD.VXD, the Windows 95 VJOYD mini-driver (record 0037).
rem   build.cmd [-PlatformDir checkout] [-Fixed]
rem -Fixed builds the test image that shows one fixed joystick position
rem with no pad driver, into out\9x-pad95-fixed.
setlocal EnableExtensions DisableDelayedExpansion
set "HERE=%~dp0"
for %%I in ("%~dp0..\..\..") do set "ROOT=%%~fI"
set "OUT=%ROOT%\out\9x-pad95"
set "FIXED="
:args
if "%~1"=="" goto run
if /i "%~1"=="-PlatformDir" (
  set "PLATFORMDIR=%~2"
  shift
  shift
  goto args
)
if /i "%~1"=="-Fixed" (
  set "FIXED=-DPAD95_FIXED"
  set "OUT=%ROOT%\out\9x-pad95-fixed"
  shift
  goto args
)
goto usage
:run
if not defined PLATFORMDIR set "PLATFORMDIR=%ROOT%\..\plat-dev"
if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not defined NASM set "NASM=%ROOT%\tools\nasm"
if not exist "%WATCOM%\h" goto nokit
if not exist "%NASM%\nasm.exe" goto nokit
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h"
set "FIXVXD=%PLATFORMDIR%\src\common\winusb9x\fixvxd.py"
if not exist "%FIXVXD%" goto nokit
set "OBJ=%OUT%\obj"
if not exist "%OBJ%" mkdir "%OBJ%" || goto fail
set CF=-q -bt=windows -mf -s -zl -ecc -ox -wx -we -zp4 -ei -nt=_LTEXT -nc=CODE -i="%HERE%." -i="%ROOT%\src\wdm\pad" %FIXED%
wcc386 %CF% -fo="%OBJ%\pad95.obj" "%HERE%pad95.c" || goto fail
wcc386 %CF% -fo="%OBJ%\rdcupmrg.obj" "%ROOT%\src\wdm\pad\rdcupmrg.c" || goto fail
"%NASM%\nasm.exe" -f obj -o "%OBJ%\pad95a.obj" "%HERE%pad95.asm" || goto fail
pushd "%OBJ%" || goto fail
wrc -q -r -bt=windows -zm -i="%ROOT%\src\include" -fo=pad95-version.res "%HERE%pad95-version.rc" || (popd & goto fail)
> pad95.lnk echo format windows vxd dynamic
>> pad95.lnk echo name RDCUPAD.VXD
>> pad95.lnk echo option nodefaultlibs, quiet, offset=0, map=pad95.map
>> pad95.lnk echo option description 'RDCUPAD'
>> pad95.lnk echo segment _LTEXT preload nondiscardable
>> pad95.lnk echo segment _LDATA preload nondiscardable
>> pad95.lnk echo segment _BSS preload nondiscardable
>> pad95.lnk echo export PAD95_DDB.1
>> pad95.lnk echo file pad95a.obj
>> pad95.lnk echo file pad95.obj
>> pad95.lnk echo file rdcupmrg.obj
wlink @pad95.lnk || (popd & goto fail)
python -B "%FIXVXD%" RDCUPAD.VXD --version-resource pad95-version.res || (popd & goto fail)
copy /y RDCUPAD.VXD "%OUT%\RDCUPAD.VXD" >nul || (popd & goto fail)
popd
echo Built %OUT%\RDCUPAD.VXD
exit /b 0
:usage
echo Usage: build.cmd [-PlatformDir checkout] [-Fixed]
exit /b 1
:nokit
echo Required build kit not found.
exit /b 1
:fail
exit /b 1
