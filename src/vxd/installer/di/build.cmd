@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem build.cmd - builds RDCHDI.EXE, the Windows 95, 98 and Me device install
rem helper of Setup (record 0033 section 2), and checks its imports.
rem
rem Open Watcom 2 wcc, the Windows 3.x target in the large model, as the
rem helper arrived (rdc-usb-windows src/installer/di/makefile):
rem   -bt=windows the Windows 3.x target   -ml  the large model: setupx.h's
rem   -zW Windows prologue and epilogue         structures hold far pointers
rem   -zu SS is not assumed to be DGROUP   -s   no stack checks
rem   -wx every warning, -we each an error -oas size, relaxed aliasing
rem compiled against the Windows 98 DDK's setupx.h, windows.h and prsht.h
rem and linked as system windows with its setupx.lib. The link binds Open
rem Watcom's Win16 startup and the compiler helpers of clibl.lib, and
rem windows.lib for KERNEL and USER; the map lists each module bound.
rem
rem Kits from the environment: WATCOM (default tools\watcom) and WIN98DDK,
rem the Windows 98 DDK's tree with inc\win98\inc16 and lib\win98 (default
rem tools\win98ddk). Output: OUT (default out\9x), with the objects, the
rem staged DDK members, the build header and the map in OUT\di-obj.

setlocal EnableExtensions DisableDelayedExpansion
set "DI=%~dp0"
for %%I in ("%~dp0..\..\..\..") do set "ROOT=%%~fI"
if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not defined WIN98DDK set "WIN98DDK=%ROOT%\tools\win98ddk"
if not defined OUT set "OUT=%ROOT%\out\9x"
if not exist "%WATCOM%\h\stdio.h" goto nokit
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"

set "OBJ=%OUT%\di-obj"
if not exist "%OBJ%" mkdir "%OBJ%" || goto fail
python -B "%DI%stageddk.py" "%WIN98DDK%" "%OBJ%" || goto fail
python -B "%ROOT%\scripts\gen-build-id.py" "%OBJ%\rdchid-build.h" || goto fail
set "INCLUDE=%OBJ%\inc;%WATCOM%\h"

set "CF=-bt=windows -ml -zW -zu -s -wx -we -zq -oas -i=%OBJ%"
pushd "%OBJ%" || goto fail
for %%F in (rdchdi rdchdi_sys rdchdi_core) do (
  wcc %CF% -fo=%%F.obj "%DI%%%F.c" || goto failpop
)
if exist rdchdi.exe del rdchdi.exe
wlink system windows option quiet option map=rdchdi.map option stack=16k name rdchdi.exe file { rdchdi.obj rdchdi_sys.obj rdchdi_core.obj } library setupx.lib || goto failpop
wrc -q -bt=windows -r -i="%ROOT%\src\include" -fo=rdchdi.res "%DI%rdchdi.rc" || goto failpop
wrc -q -bt=windows rdchdi.res rdchdi.exe || goto failpop
copy /y rdchdi.exe "%OUT%\RDCHDI.EXE" >nul || goto failpop
popd

python -B "%DI%check_imports.py" "%OUT%\RDCHDI.EXE" || goto fail
echo RDCHDI.EXE built: %OUT%\RDCHDI.EXE
exit /b 0

:failpop
popd
:fail
echo build.cmd: RDCHDI.EXE not built 1>&2
exit /b 1

:nokit
echo build.cmd: Open Watcom not found at %WATCOM% (set WATCOM) 1>&2
exit /b 1
