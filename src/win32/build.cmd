@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Win32 GUI image, raw Win32 entry point, no default libraries.
setlocal EnableExtensions DisableDelayedExpansion
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not exist "%WATCOM%\h\nt\windows.h" goto fail
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h\nt;%WATCOM%\h"
if not defined RDCH_WIN32_OUT set "RDCH_WIN32_OUT=%ROOT%\out\win32"
if "%RDCH_I2C_TRACE%"=="1" set "RDCH_WIN32_OUT=%ROOT%\out\win32-trace"
if "%RDCH_I2C_TRACE%"=="1" set "RDCH_WIN32_OBJ=%RDCH_WIN32_OUT%\obj"
set "OUT=%RDCH_WIN32_OUT%"
set "SRC=%ROOT%\src\win32"
if /i not "%~1"=="mon9x" python -B "%SRC%\test\check-setupallow.py" || goto fail
if not defined RDCH_WIN32_OBJ set "RDCH_WIN32_OBJ=%OUT%\obj"
if not exist "%RDCH_WIN32_OBJ%" mkdir "%RDCH_WIN32_OBJ%" || goto fail
if not exist "%OUT%" mkdir "%OUT%" || goto fail
python -B "%ROOT%\scripts\gen-build-id.py" "%RDCH_WIN32_OBJ%\buildid.h" || goto fail
pushd "%RDCH_WIN32_OBJ%" || goto fail
python -B "%SRC%\gen-usb-report-ids.py" usb-report-ids.inc || goto failpop
set "CF_STACK_RESERVE=262144"
rem Keep compiler instructions apart from the UUID library data in _TEXT.
set CF=-dCF_STACK_RESERVE=%CF_STACK_RESERVE% -i=. -q -bt=nt -mf -s -zl -ox -nt=RDCHCODE -wx -we -i="%ROOT%\src\include" -i="%ROOT%\src\core\diag" -i="%ROOT%\src\core\status" -i="%ROOT%\src\core\calib" -i="%ROOT%\src\core\store" -i="%SRC%\store"

if "%RDCH_I2C_TRACE%"=="1" set "CF=%CF% -DRDCH_I2C_TRACE"
if /i "%~1"=="mon9x" (
  for %%F in (monquick quickwin) do (
    wcc386 %CF% -fo=%%F.obj "%SRC%\rdchmon\%%F.c" || goto failpop
  )
  wcc386 %CF% -fo=rdchdiag.obj "%ROOT%\src\core\diag\rdchdiag.c" || goto failpop
  wcc386 %CF% -fo=rdchstat.obj "%ROOT%\src\core\status\rdchstat.c" || goto failpop
  wcc386 %CF% -fo=rdchlive.obj "%ROOT%\src\core\status\rdchlive.c" || goto failpop
  call :mon9x || goto failpop
  popd
  exit /b 0
)

for %%F in (hosted client savefile winreport inventory hidclass usbview save window report privacy zip reportstore padmodel) do (
  wcc386 %CF% -fo=%%F.obj "%SRC%\%%F.c" || goto failpop
)
for %%F in (uimodel uikit uiart uipages uilive uiwin uistore uifind uireal) do (
  wcc386 %CF% -fo=%%F.obj "%SRC%\ui\%%F.c" || goto failpop
)
wcc386 %CF% -dCAL_NT31 -fo=uirealn.obj "%SRC%\ui\uireal.c" || goto failpop
wcc386 %CF% -fo=monlogic.obj "%SRC%\rdchmon\monlogic.c" || goto failpop
for %%F in (rdchlive rdchreload) do (
  wcc386 %CF% -fo=%%F.obj "%ROOT%\src\core\status\%%F.c" || goto failpop
)
for %%F in (rdchdiag snapblk snapexport hiddump usbdump rptout findings sha256) do (
  wcc386 %CF% -fo=%%F.obj "%ROOT%\src\core\diag\%%F.c" || goto failpop
)

for %%F in (inifmt rdchcrc rdchbind recover storeio storereg receipt) do (
  wcc386 %CF% -fo=%%F.obj "%ROOT%\src\core\store\%%F.c" || goto failpop
)
for %%F in (winfile winreg winapi_real) do (
  wcc386 %CF% -i="%ROOT%\src\core\store" -fo=%%F.obj "%SRC%\store\%%F.c" || goto failpop
)
for %%F in (monquick quickwin) do (
  wcc386 %CF% -fo=%%F.obj "%SRC%\rdchmon\%%F.c" || goto failpop
)
wcc386 %CF% -fo=serialwire.obj "%SRC%\rdchmon\serialwire.c" || goto failpop
for %%F in (calrecord portboot portfile realsys setupapply setupplan) do (
  wcc386 %CF% -zm -fo=%%F.obj "%ROOT%\src\nt\setup\%%F.c" || goto failpop
)
for %%F in (calcore calstore calstat callink calpipe calflow calui_logic calmain calui) do (
  wcc386 %CF% -fo=%%F.obj "%SRC%\calcli\%%F.c" || goto failpop
)
for %%F in (hosted client inventory hidclass usbview save window privacy) do (
  wcc386 %CF% -dCAL_NT31 -fo=%%Fn.obj "%SRC%\%%F.c" || goto failpop
)
for %%F in (calmain calui) do (
  wcc386 %CF% -dCAL_NT31 -fo=%%Fn.obj "%SRC%\calcli\%%F.c" || goto failpop
)
wcc386 %CF% -fo=calib.obj "%ROOT%\src\core\calib\calib.c" || goto failpop
wcc386 %CF% -fo=rdchstat.obj "%ROOT%\src\core\status\rdchstat.c" || goto failpop
wlib -q -n winstore.lib +winfile.obj +winreg.obj +winapi_real.obj || goto failpop

rem Check the store adapter imports independently of the client.
> store-imports.lnk echo system nt_dll
>> store-imports.lnk echo option nodefaultlibs, quiet
>> store-imports.lnk echo name store-imports.dll
>> store-imports.lnk echo file winapi_real.obj
for %%L in (kernel32 advapi32) do (
  >> store-imports.lnk echo library '%WATCOM%\lib386\nt\%%L.lib'
)
wlink @store-imports.lnk || goto failpop
python -B "%SRC%\check-imports.py" --store store-imports.dll || goto failpop

for %%I in (rdchcf32 rdchcfn) do (
  > %%I.lnk echo system nt_win
  >> %%I.lnk echo option nodefaultlibs, quiet, eliminate, start=_cf_start, stack=%CF_STACK_RESERVE%, map
  >> %%I.lnk echo runtime windows=3.10
  >> %%I.lnk echo name %%I.EXE
  for %%F in (savefile winreport report zip reportstore rdchdiag snapblk snapexport hiddump usbdump rptout findings sha256 inifmt rdchcrc rdchbind recover storeio storereg receipt calib rdchstat calcore calstore calstat callink calpipe serialwire calflow calui_logic calrecord portboot portfile realsys setupapply setupplan padmodel uimodel uikit uiart uipages uilive uiwin uistore uifind monlogic rdchlive rdchreload) do (
    >> %%I.lnk echo file %%F.obj
  )
  for %%L in (kernel32 user32 gdi32 comdlg32 advapi32 uuid) do (
    >> %%I.lnk echo library '%WATCOM%\lib386\nt\%%L.lib'
  )
  >> %%I.lnk echo library winstore.lib
)
>> rdchcf32.lnk echo file calmain.obj, calui.obj, window.obj, client.obj, inventory.obj, hidclass.obj, usbview.obj, save.obj, privacy.obj, monquick.obj, quickwin.obj, uireal.obj, hosted.obj
>> rdchcfn.lnk echo file calmainn.obj, caluin.obj, windown.obj, clientn.obj, inventoryn.obj, hidclassn.obj, usbviewn.obj, saven.obj, privacyn.obj, uirealn.obj, hostedn.obj
wrc -q -bt=nt -r -i="%SRC%" -i=. -i="%ROOT%\src\include" -i="%SRC%\icons" -i="%SRC%\rdchmon" -fo=rdchcf32.res "%SRC%\rdchcf32.rc" || goto failpop
wlink @rdchcf32.lnk || goto failpop
wrc -q rdchcf32.res RDCHCF32.EXE || goto failpop
python -B "%SRC%\test\check-manifest.py" RDCHCF32.EXE || goto failpop
python -B "%SRC%\check-imports.py" --win95-client RDCHCF32.EXE || goto failpop
python -B "%SRC%\check-imports.py" --nt351 --exact RDCHCF32.EXE || goto failpop
wrc -q -bt=nt -r -i="%SRC%" -i=. -i="%ROOT%\src\include" -i="%SRC%\icons" -i="%SRC%\rdchmon" -fo=rdchcfn.res "%SRC%\rdchcfn.rc" || goto failpop
wlink @rdchcfn.lnk || goto failpop
wrc -q rdchcfn.res RDCHCFN.EXE || goto failpop
python -B "%SRC%\test\check-manifest.py" RDCHCFN.EXE --manifest-only || goto failpop
python -B "%SRC%\check-stack.py" --reserve %CF_STACK_RESERVE% --segment RDCHCODE --segment "TRANSFER CODE" RDCHCF32.EXE RDCHCFN.EXE || goto failpop
python -B "%SRC%\check-imports.py" --nt31 --exact RDCHCFN.EXE || goto failpop
wcc386 %CF% -fo=rdchcpl.obj "%SRC%\rdchcpl.c" || goto failpop
> rdchcpl.lnk echo system nt_dll
>> rdchcpl.lnk echo option nodefaultlibs, quiet
>> rdchcpl.lnk echo runtime windows=3.10
>> rdchcpl.lnk echo name RDCHID.CPL
>> rdchcpl.lnk echo file rdchcpl.obj
>> rdchcpl.lnk echo export CPlApplet='_CPlApplet@16'
for %%L in (kernel32 user32 advapi32) do (
  >> rdchcpl.lnk echo library '%WATCOM%\lib386\nt\%%L.lib'
)
wlink @rdchcpl.lnk || goto failpop
wrc -q -bt=nt -r -i="%SRC%" -i="%ROOT%\src\include" -i="%SRC%\icons" -fo=rdchcpl.res "%SRC%\rdchcpl.rc" || goto failpop
wrc -q rdchcpl.res RDCHID.CPL || goto failpop
python -B "%SRC%\check-imports.py" --cpl RDCHID.CPL || goto failpop
python -B "%SRC%\test\check-manifest.py" RDCHID.CPL --cpl || goto failpop
copy /y RDCHID.CPL "%OUT%\RDCHID.CPL" >nul || goto failpop
copy /y RDCHCFN.EXE "%OUT%\RDCHCFN.EXE" >nul || goto failpop
copy /y RDCHCF32.EXE "%OUT%\RDCHCF32.EXE" >nul || goto failpop
call :mon9x || goto failpop
popd
echo Built %OUT%\RDCHCF32.EXE %OUT%\RDCHCFN.EXE and %OUT%\RDCHID.CPL
exit /b 0

:mon9x
rem The staging tree already maps the 9x tray from out\9x.
if not defined RDCH_MON9X_OUT set "RDCH_MON9X_OUT=%ROOT%\out\9x"
if not exist "%RDCH_MON9X_OUT%" mkdir "%RDCH_MON9X_OUT%" || exit /b 1
for %%F in (mon9x montray monpop monstatus monwheel monsound) do (
  wcc386 %CF% -dMON_9X=1 -fo=%%F.obj "%SRC%\rdchmon\%%F.c" || exit /b 1
)
> mon9x.lnk echo system nt_win
>> mon9x.lnk echo option nodefaultlibs, quiet, eliminate, start='_mon9x_start@0', stack=%CF_STACK_RESERVE%, map
>> mon9x.lnk echo runtime windows=4.0
>> mon9x.lnk echo name RDCHMON.EXE
>> mon9x.lnk echo file mon9x.obj, montray.obj, monpop.obj, monstatus.obj, monwheel.obj, monsound.obj, monquick.obj, quickwin.obj, rdchdiag.obj, rdchstat.obj, rdchlive.obj
for %%L in (kernel32 user32 gdi32 advapi32) do (
  >> mon9x.lnk echo library '%WATCOM%\lib386\nt\%%L.lib'
)
wrc -q -bt=nt -r -i="%SRC%\rdchmon" -i=. -i="%ROOT%\src\include" -fo=mon9x.res "%SRC%\rdchmon\montray.rc" || exit /b 1
wlink @mon9x.lnk || exit /b 1
wrc -q mon9x.res RDCHMON.EXE || exit /b 1
python -B "%SRC%\check-stack.py" --reserve %CF_STACK_RESERVE% --segment RDCHCODE --segment "TRANSFER CODE" RDCHMON.EXE || exit /b 1
python -B "%SRC%\check-imports.py" --win95 RDCHMON.EXE || exit /b 1
copy /y RDCHMON.EXE "%RDCH_MON9X_OUT%\RDCHMON.EXE" >nul || exit /b 1
exit /b 0

:failpop
popd
:fail
echo RDCHCF32 build failed
exit /b 1
