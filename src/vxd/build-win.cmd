@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Build RDCMOU.DRV and RDCWHL.EXE for Windows 95, 98 and Me.

setlocal EnableExtensions DisableDelayedExpansion
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if /i "%~1"=="-PlatformDir" (
  if "%~2"=="" goto usage
  set "PLATFORMDIR=%~2"
) else if not "%~1"=="" goto usage
if not defined PLATFORMDIR set "PLATFORMDIR=%ROOT%\..\plat-dev"
for %%I in ("%PLATFORMDIR%") do set "PLATFORMDIR=%%~fI"
powershell -NoProfile -File "%ROOT%\scripts\check-platform-pin.ps1" || goto fail

if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not defined NASM set "NASM=%ROOT%\tools\nasm"
if not exist "%WATCOM%\h" goto nokit
if not exist "%NASM%\nasm.exe" goto nokit
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h"

rem The module descriptions end with the product version: Setup reads it
rem there (record 0019, section 9.2).
set "VER="
for /f "tokens=5-8 delims=(,) " %%A in ('findstr /b /c:"#define RDCH_PRODUCT_VERSION_AS(form)" "%ROOT%\src\include\rdchver.h"') do set "VER=%%A.%%B.%%C.%%D"
if not defined VER (
  echo The product version was not found in src\include\rdchver.h.
  goto fail
)

set "OUT=%ROOT%\out\9x"
set "OBJ=%OUT%\win"
if not exist "%OBJ%" mkdir "%OBJ%" || goto fail
set "SRC=%ROOT%\src\dos\win"
set "INC=%ROOT%\src\include"
set "PLATINC=%PLATFORMDIR%\src\host\9x\inc"
set "COMMON=%PLATFORMDIR%\src\common\winusb9x"

"%NASM%\nasm.exe" -f obj -DPKG_HID -I"%INC%" -I"%PLATINC%" -I"%SRC%" -o "%OBJ%\winmouse.obj" "%SRC%\winmouse.asm" || goto fail
wcc -q -ml -zw -bt=windows -ox -s -wx -DPKG_HID -I"%WATCOM%\h\win" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%PLATINC%" -I"%INC%" -fo="%OBJ%\winwheel.obj" "%SRC%\winwheel.c" || goto fail
pushd "%SRC%" || goto fail
wrc -q -r -bt=windows -I"%WATCOM%\h\win" winwheel.rc -fo="%OBJ%\winwheel.res" || (popd & goto fail)
popd

pushd "%OBJ%" || goto fail
> winmouse.lnk echo format windows dll
>> winmouse.lnk echo name RDCMOU.DRV
>> winmouse.lnk echo option modname=MOUSE
>> winmouse.lnk echo option description 'RDC WinHID mouse driver %VER%'
>> winmouse.lnk echo option quiet, map=winmouse.map
>> winmouse.lnk echo segment _TEXT preload fixed
>> winmouse.lnk echo segment _DATA preload fixed
>> winmouse.lnk echo file winmouse.obj
>> winmouse.lnk echo export Inquire.1, Enable.2, Disable.3, MouseGetIntVect.4, WEP, SETWHEELWINDOW=SetWheelWindow
>> winmouse.lnk echo export SETWHEELOPTIONS=SetWheelOptions, AUTOSCROLL=AutoScroll, MIDDLEBUTTON=MiddleButton
>> winmouse.lnk echo import GetVersion KERNEL.3
>> winmouse.lnk echo import GetModuleHandle KERNEL.47
>> winmouse.lnk echo import GetProcAddress KERNEL.50
>> winmouse.lnk echo import GetWinFlags KERNEL.132
wlink @winmouse.lnk || (popd & goto fail)

> winwheel.lnk echo system windows
>> winwheel.lnk echo name RDCWHL.EXE
>> winwheel.lnk echo option modname=RDCWHL
>> winwheel.lnk echo option quiet, heapsize=1024, stack=8192, map=winwheel.map
>> winwheel.lnk echo option description 'RDC WinHID wheel helper %VER%'
>> winwheel.lnk echo option resource=winwheel.res
>> winwheel.lnk echo file winwheel.obj
wlink @winwheel.lnk || (popd & goto fail)
python -B "%ROOT%\src\vxd\test\helperidcheck.py" RDCMOU.DRV RDCWHL.EXE || (popd & goto fail)
copy /y RDCMOU.DRV "%OUT%\RDCMOU.DRV" >nul || (popd & goto fail)
copy /y RDCWHL.EXE "%OUT%\RDCWHL.EXE" >nul || (popd & goto fail)
popd
echo Built RDCMOU.DRV and RDCWHL.EXE in %OUT%
exit /b 0

:usage
echo Usage: build-win.cmd [-PlatformDir checkout]
exit /b 1
:nokit
echo Required build kit not found.
exit /b 1
:fail
echo Build failed
exit /b 1
