@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem run-s9x.cmd - builds and runs the host tests of the 95, 98 and Me Setup
rem engine (record 0033 section 11) for both folders, then the planner's own
rem test. The kits come from the environment as src/vxd/test/test.cmd takes
rem them: WATCOM, and PLATFORMDIR for platid.h and the pinned PLATDEV.INF.

setlocal EnableExtensions DisableDelayedExpansion
set SRC=%~dp0
for %%I in ("%~dp0..\..\..\..") do set "ROOT=%%~fI"
if not defined PLATFORMDIR set "PLATFORMDIR=%ROOT%\..\plat-dev"
for %%I in ("%PLATFORMDIR%") do set "PLATFORMDIR=%%~fI"
set INSTALLER=%ROOT%\src\vxd\installer
set PLATINC=%PLATFORMDIR%\src\host\9x\inc
set KINDS=%ROOT%\src\core\kinds
set DIAG=%ROOT%\src\core\diag
set INC=%ROOT%\src\include
set STORE=%ROOT%\src\core\store
if "%WATCOM%"=="" set WATCOM=%ROOT%\tools\watcom
if not exist "%WATCOM%\h" goto nowatcom
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h;%WATCOM%\h\nt"

set OUT=%ROOT%\out\host\9xsetup
if not exist "%OUT%" mkdir "%OUT%" || goto fail
set ENGINE="%INSTALLER%\s9xlib.c" "%INSTALLER%\s9xini.c" "%INSTALLER%\s9xreg.c" "%INSTALLER%\s9xdev.c" "%INSTALLER%\s9xkit.c" "%INSTALLER%\s9xrec.c" "%INSTALLER%\s9xjob.c" "%INSTALLER%\s9xfile.c" "%INSTALLER%\s9xeng.c" "%INSTALLER%\s9xapply.c" "%INSTALLER%\s9xrem.c" "%INSTALLER%\s9xrun.c" "%INSTALLER%\s9xapp.c" "%INSTALLER%\s9xkind.c" "%INSTALLER%\s9xjoy.c" "%INSTALLER%\s9xser.c" "%INSTALLER%\s9xlog.c" "%INSTALLER%\s9xargs.c" "%ROOT%\src\nt\setup\setupargs.c" "%INSTALLER%\rdchup.c" "%DIAG%\sha256.c" "%KINDS%\rdchkind.c"
set INCS=-I"%INSTALLER%" -I"%DIAG%" -I"%INC%" -I"%STORE%" -I"%KINDS%" -I"%PLATINC%" -I"%ROOT%\src\nt\setup"

for %%F in (95 98ME) do (
    if not exist "%OUT%\%%F" mkdir "%OUT%\%%F" || goto fail
    pushd "%OUT%\%%F"
    wcl386 -bt=nt -q -wx -we -DS9X_FAMILY_%%F %INCS% -fe=t_s9x%%F.exe "%SRC%t_s9x.c" "%SRC%t_s9xfak.c" %ENGINE% || (popd & goto fail)
    popd
    "%OUT%\%%F\t_s9x%%F.exe" "%ROOT%" "%PLATFORMDIR%" || goto fail
)

rem ---- the Win32 table on this machine: rename, lock, short paths and a
rem helper job that outlives the unattended bound (t_s9xslp.exe stands in
rem for RDCHDI.EXE) ----
pushd "%OUT%"
wcl386 -bt=nt -q -wx -we -fe=t_s9xslp.exe "%SRC%t_s9xslp.c" || (popd & goto fail)
wcl386 -bt=nt -q -wx -we -DS9X_FAMILY_95 -DS9X_HOST_BUILD %INCS% -fe=t_s9xwin.exe "%SRC%t_s9xwin.c" "%INSTALLER%\s9xlib.c" "%DIAG%\sha256.c" advapi32.lib user32.lib version.lib || (popd & goto fail)
popd
"%OUT%\t_s9xwin.exe" "%OUT%\win" "%OUT%\t_s9xslp.exe" || goto fail

rem ---- the planner's own test, built as src/vxd/test/test.cmd builds it ----
pushd "%OUT%"
wcl386 -bt=nt -q -wx -we -fe=t_rdchup.exe -I"%PLATINC%" "%INSTALLER%\test\t_rdchup.c" "%INSTALLER%\rdchup.c" || (popd & goto fail)
popd
"%OUT%\t_rdchup.exe" "%INSTALLER%\test" || goto fail
exit /b 0

:nowatcom
echo Required build kit not found.
exit /b 1
:fail
echo Tests failed
exit /b 1
