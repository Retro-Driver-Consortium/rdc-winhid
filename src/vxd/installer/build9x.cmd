@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Builds the 95 and 98-me SETUP.EXE (record 0033 section 2): one source,
rem the folder compiled in. Win32 GUI image, raw entry, no default
rem libraries, PE subsystem version 3.10 as the Win32 clients (check-imports9x.py
rem says why). OUT defaults to the repository's out folder.
rem
rem It also builds RDCHDI.EXE, the device install helper (di\build.cmd), once,
rem and puts a copy beside each SETUP.EXE. Setup passes its build id to the
rem helper and the helper refuses any other (record 0033 section 2), so both
rem images take theirs from the one buildid.h written here: the helper's
rem build is given that id through RDCH_BUILD_ID, and the "RDCHDI <id>"
rem stamp in the built helper is compared with it before either is copied.
rem The helper's kits: WIN98DDK, as di\build.cmd says.
rem
rem The I2C bus files the kit carries come from the pinned platform tree
rem (record 0033 section 10): PLATDEV.INF from its source and PLAT.VXD from
rem its build (out\host\9x, made by its src\host\9x\build.cmd), copied to
rem %OUT%\platform\9x for the release layout's draft rows. A platform tree
rem not built leaves PLAT.VXD out with a line; draft staging warns of it.
setlocal EnableExtensions DisableDelayedExpansion
for %%I in ("%~dp0..\..\..") do set "ROOT=%%~fI"
if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not exist "%WATCOM%\h\nt\windows.h" goto nokit
if not defined PLATFORMDIR set "PLATFORMDIR=%ROOT%\..\plat-dev"
for %%I in ("%PLATFORMDIR%") do set "PLATFORMDIR=%%~fI"
powershell -NoProfile -File "%ROOT%\scripts\check-platform-pin.ps1" || goto fail
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h\nt;%WATCOM%\h"
if not defined OUT set "OUT=%ROOT%\out"
set "SRC=%ROOT%\src\vxd\installer"
set "PLATINC=%PLATFORMDIR%\src\host\9x\inc"
set "OBJROOT=%OUT%\obj\setup9x"
if not exist "%OBJROOT%" mkdir "%OBJROOT%" || goto fail
python -B "%ROOT%\scripts\gen-build-id.py" "%OBJROOT%\buildid.h" || goto fail
set "BUILDID="
for /f "tokens=1-3" %%A in ('type "%OBJROOT%\buildid.h"') do if "%%B"=="RDCH_BUILD" set "BUILDID=%%~C"
if not defined BUILDID goto noid
call :helper || goto fail
set CF=-q -bt=nt -mf -s -zl -ox -wx -we -i="%SRC%" -i="%ROOT%\src\include" -i="%ROOT%\src\core\diag" -i="%ROOT%\src\core\kinds" -i="%PLATINC%" -i="%OBJROOT%" -i="%ROOT%\src\nt\setup" -i="%ROOT%\src\win32\setupwiz"

call :platform || goto fail
call :family 95 S9X_FAMILY_95 || goto fail
call :family 98-me S9X_FAMILY_98ME || goto fail
echo Built %OUT%\95\SETUP.EXE and %OUT%\98-me\SETUP.EXE, each with RDCHDI.EXE, build %BUILDID%
exit /b 0

rem :platform - the pinned platform's PLATDEV.INF and PLAT.VXD
:platform
set "PLATOUT=%OUT%\platform\9x"
if not exist "%PLATOUT%" mkdir "%PLATOUT%" || exit /b 1
copy /y "%PLATFORMDIR%\src\host\9x\inf\PLATDEV.INF" "%PLATOUT%\PLATDEV.INF" >nul || exit /b 1
if exist "%PLATOUT%\PLAT.VXD" del "%PLATOUT%\PLAT.VXD" || exit /b 1
if exist "%PLATFORMDIR%\out\host\9x\PLAT.VXD" (
  copy /y "%PLATFORMDIR%\out\host\9x\PLAT.VXD" "%PLATOUT%\PLAT.VXD" >nul || exit /b 1
) else (
  echo The platform tree has no built PLAT.VXD; the release layout's PLAT.VXD rows stay missing
)
exit /b 0

rem :helper - RDCHDI.EXE into %OBJROOT%\di, its stamp checked
:helper
setlocal
set "RDCH_BUILD_ID=%BUILDID%"
set "OUT=%OBJROOT%\di"
call "%SRC%\di\build.cmd" || exit /b 1
python -B -c "import sys; d=open(sys.argv[1],'rb').read(); s=b'RDCHDI '+sys.argv[2].encode('ascii')+b'\0'; sys.exit(0 if d.count(s)==1 else 1)" "%OUT%\RDCHDI.EXE" "%BUILDID%" || goto stampfail
endlocal
exit /b 0

:stampfail
echo RDCHDI.EXE does not carry the stamp "RDCHDI %BUILDID%" of buildid.h
exit /b 1

rem :family <folder> <define>
:family
set "OBJ=%OBJROOT%\%~1"
if not exist "%OBJ%" mkdir "%OBJ%" || exit /b 1
if not exist "%OUT%\%~1" mkdir "%OUT%\%~1" || exit /b 1
pushd "%OBJ%" || exit /b 1
del /q *.obj 2>nul
> setup.lnk echo system nt_win
>> setup.lnk echo option nodefaultlibs, quiet, eliminate, start=_s9x_start, stack=262144, map
>> setup.lnk echo runtime windows=3.10
>> setup.lnk echo name SETUP.EXE
rem Every s9x*.c is a part of SETUP.EXE, whichever the engine has today.
for %%F in ("%SRC%\s9x*.c") do (
  wcc386 %CF% -d%~2 -fo=%%~nF.obj "%%~fF" || goto famfail
  >> setup.lnk echo file %%~nF.obj
)
wcc386 %CF% -d%~2 -fo=rdchup.obj "%SRC%\rdchup.c" || goto famfail
>> setup.lnk echo file rdchup.obj
wcc386 %CF% -d%~2 -fo=sha256.obj "%ROOT%\src\core\diag\sha256.c" || goto famfail
>> setup.lnk echo file sha256.obj
wcc386 %CF% -d%~2 -fo=rdchkind.obj "%ROOT%\src\core\kinds\rdchkind.c" || goto famfail
>> setup.lnk echo file rdchkind.obj
rem The window every Setup shows.
for %%F in (setupwiz\wizwin setupwiz\wizpage setupwiz\wiztext setupwiz\wizart setupwiz\wizbrowse ui\uikit) do (
  wcc386 %CF% -d%~2 -fo=%%~nF.obj "%ROOT%\src\win32\%%F.c" || goto famfail
  >> setup.lnk echo file %%~nF.obj
)
rem /serial= is judged by the NT Setup's own rules.
wcc386 %CF% -d%~2 -fo=setupargs.obj "%ROOT%\src\nt\setup\setupargs.c" || goto famfail
>> setup.lnk echo file setupargs.obj
for %%L in (kernel32 user32 gdi32 advapi32 version) do (
  >> setup.lnk echo library '%WATCOM%\lib386\nt\%%L.lib'
)
wrc -q -bt=nt -r -i="%SRC%" -i="%ROOT%\src\include" -i="%OBJROOT%" -i="%ROOT%\src\win32\icons" -fo=s9xsetup.res "%SRC%\s9xsetup.rc" || goto famfail
wlink @setup.lnk || goto famfail
wrc -q s9xsetup.res SETUP.EXE || goto famfail
python -B "%SRC%\check-imports9x.py" SETUP.EXE || goto famfail
copy /y SETUP.EXE "%OUT%\%~1\SETUP.EXE" >nul || goto famfail
copy /y "%OBJROOT%\di\RDCHDI.EXE" "%OUT%\%~1\RDCHDI.EXE" >nul || goto famfail
popd
exit /b 0

:famfail
popd
exit /b 1

:noid
echo buildid.h holds no RDCH_BUILD line
goto fail

:nokit
echo Open Watcom not found: set WATCOM or put it in tools\watcom
:fail
echo 9x SETUP.EXE build failed
exit /b 1
