@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem run.cmd - builds and runs the host vectors of RDCHDI.EXE's pure part
rem (t_rdchdi.c with rdchdi_core.c; record 0033 section 11) with Open
rem Watcom wcl386 for the build machine, as src\vxd\test\test.cmd builds
rem t_rdchup.exe, then the import checker's own altered-list cases when an
rem image is given. Exit 1 on any failure.
rem
rem Kits from the environment: WATCOM (default tools\watcom); WIN98DDK
rem (default tools\win98ddk) and WIN95DDK (default tools\win95ddk), whose
rem setupx.h the vectors read when present; RDCHDI_IMAGE, a built
rem RDCHDI.EXE for check_imports.py --self-test (default out\95\RDCHDI.EXE,
rem where build9x.cmd puts it; skipped with a line when absent). Output: OUT (default out\host\9x).

setlocal EnableExtensions DisableDelayedExpansion
set "T=%~dp0"
for %%I in ("%~dp0..\..\..\..\..") do set "ROOT=%%~fI"
if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not defined WIN98DDK set "WIN98DDK=%ROOT%\tools\win98ddk"
if not defined WIN95DDK set "WIN95DDK=%ROOT%\tools\win95ddk"
if not defined OUT set "OUT=%ROOT%\out\host\9x"
if not defined RDCHDI_IMAGE set "RDCHDI_IMAGE=%ROOT%\out\95\RDCHDI.EXE"
if not exist "%WATCOM%\h\nt\windows.h" goto nokit
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h\nt;%WATCOM%\h"
if not exist "%OUT%" mkdir "%OUT%" || goto fail

set "D98=-"
if exist "%WIN98DDK%\inc\win98\inc16\SETUPX.H" set "D98=%WIN98DDK%"
set "D95=-"
if exist "%WIN95DDK%\INC16\SETUPX.H" set "D95=%WIN95DDK%"

pushd "%OUT%" || goto fail
if exist t_rdchdi.exe del t_rdchdi.exe
wcl386 -bt=nt -q -wx -we -fe=t_rdchdi.exe "%T%t_rdchdi.c" "%T%..\rdchdi_core.c" || goto failpop
popd
"%OUT%\t_rdchdi.exe" "%D98%" "%D95%" || goto fail

rem The gate runs this test twice: its "helper" step builds the image first.
if not exist "%RDCHDI_IMAGE%" (
  if "%RDCH_SETUP9X_APART%"=="1" echo NOT RUN HERE the import checker's self-test: run apart
  if not "%RDCH_SETUP9X_APART%"=="1" echo SKIP the import checker's self-test: no RDCHDI.EXE at %RDCHDI_IMAGE%
  exit /b 0
)
python -B "%T%..\check_imports.py" --self-test || goto fail
exit /b 0

:failpop
popd
:fail
echo run.cmd: RDCHDI host vectors failed 1>&2
exit /b 1

:nokit
echo run.cmd: Open Watcom not found at %WATCOM% (set WATCOM) 1>&2
exit /b 1
