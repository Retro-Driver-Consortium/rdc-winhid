@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem run-s9x.cmd [95 | 98ME | rest] - builds and runs the host tests of the 95, 98 and Me Setup
rem engine (record 0033 section 11) for both folders, then the planner's own
rem test. The kits come from the environment as src/vxd/test/test.cmd takes
rem them: WATCOM, and PLATFORMDIR for platid.h and the pinned PLATDEV.INF.
rem Without an argument everything runs. 95 or 98ME runs the engine's tests for
rem that folder alone, rest what follows them; the three together are the whole.
rem RDCH_JOBS is how many of the engine's tests run at once (4).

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

set "FOLDERS=95 98ME"
if "%~1"=="95" set "FOLDERS=95"
if "%~1"=="98ME" set "FOLDERS=98ME"
if not "%~1"=="" if not "%~1"=="95" if not "%~1"=="98ME" if not "%~1"=="rest" goto badpart

set OUT=%ROOT%\out\host\9xsetup
if not exist "%OUT%" mkdir "%OUT%" || goto fail
set ENGINE="%INSTALLER%\s9xlib.c" "%INSTALLER%\s9xini.c" "%INSTALLER%\s9xreg.c" "%INSTALLER%\s9xdev.c" "%INSTALLER%\s9xkit.c" "%INSTALLER%\s9xrec.c" "%INSTALLER%\s9xjob.c" "%INSTALLER%\s9xfile.c" "%INSTALLER%\s9xeng.c" "%INSTALLER%\s9xapply.c" "%INSTALLER%\s9xrem.c" "%INSTALLER%\s9xrun.c" "%INSTALLER%\s9xdir.c" "%INSTALLER%\s9xview.c" "%INSTALLER%\s9xtalk.c" "%ROOT%\src\win32\setupwiz\wiztext.c" "%INSTALLER%\s9xapp.c" "%INSTALLER%\s9xkind.c" "%INSTALLER%\s9xjoy.c" "%INSTALLER%\s9xser.c" "%INSTALLER%\s9xlog.c" "%INSTALLER%\s9xargs.c" "%ROOT%\src\nt\setup\setupargs.c" "%INSTALLER%\rdchup.c" "%DIAG%\sha256.c" "%KINDS%\rdchkind.c"
set INCS=-I"%INSTALLER%" -I"%DIAG%" -I"%INC%" -I"%STORE%" -I"%KINDS%" -I"%PLATINC%" -I"%ROOT%\src\nt\setup" -I"%ROOT%\src\win32\setupwiz"

if "%~1"=="rest" goto rest
for %%F in (%FOLDERS%) do (
    if not exist "%OUT%\%%F" mkdir "%OUT%\%%F" || goto fail
    pushd "%OUT%\%%F"
    rem Optimised as the shipped Setup is (build9x.cmd): the sweeps take a third of the time.
    wcl386 -bt=nt -q -wx -we -ox -DS9X_FAMILY_%%F %INCS% -fe=t_s9x%%F.exe "%SRC%t_s9x.c" "%SRC%t_s9xfak.c" %ENGINE% || (popd & goto fail)
    popd
    python -B "%SRC%run_s9x.py" "%OUT%\%%F\t_s9x%%F.exe" "%ROOT%" "%PLATFORMDIR%" || goto fail
)
if "%~1"=="95" exit /b 0
if "%~1"=="98ME" exit /b 0
:rest

rem ---- the engine in a folder the user chose (record 0050) ----
for %%F in (95 98ME) do (
    if not exist "%OUT%\%%F-dir" mkdir "%OUT%\%%F-dir" || goto fail
    pushd "%OUT%\%%F-dir"
    wcl386 -bt=nt -q -wx -we -DS9X_FAMILY_%%F -DCHOSEN %INCS% -fe=t_s9xdir.exe "%~dp0t_s9x.c" "%~dp0t_s9xfak.c" %ENGINE% || (popd & goto fail)
    popd
    for %%T in (t_kit_checks t_full_round_trip t_install_restart_asked) do (
        "%OUT%\%%F-dir\t_s9xdir.exe" "%ROOT%" "%PLATFORMDIR%" %%T || goto fail
    )
    if "%%F"=="95" "%OUT%\%%F-dir\t_s9xdir.exe" "%ROOT%" "%PLATFORMDIR%" t_touchpads_95 || goto fail
    if not "%%F"=="95" "%OUT%\%%F-dir\t_s9xdir.exe" "%ROOT%" "%PLATFORMDIR%" t_touchpads || goto fail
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

:badpart
echo Unknown part %~1: 95, 98ME or rest.
exit /b 1
:nowatcom
echo Required build kit not found.
exit /b 1
:fail
echo Tests failed
exit /b 1
