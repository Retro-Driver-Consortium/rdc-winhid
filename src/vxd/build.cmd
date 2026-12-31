@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Build RDCHID.VXD for Windows 95, 98 and Me.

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
python -B "%~dp0test\capcheck.py" || goto fail

set "OUT=%ROOT%\out\9x"
if "%RDCH_I2C_TRACE%"=="1" set "OUT=%ROOT%\out\9x-trace"
set "OBJ=%OUT%\obj"
if not exist "%OBJ%" mkdir "%OBJ%" || goto fail
python -B "%ROOT%\scripts\gen-build-id.py" "%OBJ%\rdchid-build.h" || goto fail
set "COMMON=%PLATFORMDIR%\src\common\winusb9x"
set "PLATINC=%PLATFORMDIR%\src\host\9x\inc"
set "PLATVXD=%PLATFORMDIR%\src\host\9x\vxd"
set "I2CBUS=%PLATFORMDIR%\src\i2c\i2chid"
set "CORE=%ROOT%\src\dos\core"
set "HID=%ROOT%\src\core\hid"
set "INC=%ROOT%\src\include"
set "VXD=%ROOT%\src\vxd"
set "TOUCH=%ROOT%\src\core\touch"
set "ENGINE=%ROOT%\src\core\engine\dos9x"
set "SMBUS=%ROOT%\src\core\smbus\dos9x"
set "PS2TP=%ROOT%\src\core\ps2\dos9x"
set "CF=-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei -nt=_LTEXT -nc=CODE -DWIN9X -DPKG_HID"
rem The live input data (record 0047).
set "CF=%CF% -DHID_LIVE"
if "%RDCH_I2C_TRACE%"=="1" set "CF=%CF% -DRDCH_I2C_TRACE -DRDCH_I2C_TRACE_DIAG"
set CF=%CF% -I"%OBJ%" -I"%CORE%" -I"%HID%" -I"%INC%" -I"%PLATINC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%VXD%" -I"%PLATVXD%" -I"%PLATFORMDIR%\src\input\ps2tp" -I"%I2CBUS%" -I"%SMBUS%" -I"%PS2TP%" -I"%PS2TP%\.."
rem PS/2 family mask (record 0027 section 2.1): 1 probes and decodes the family
rem natively, 0 leaves its pad a plain mouse. Every family is named here.
set PS2FAM=-DPS2_FAM_ALPS_V1=1 -DPS2_FAM_ALPS_V3_V5=1 -DPS2_FAM_ALPS_V4=1 -DPS2_FAM_ALPS_V6=1 -DPS2_FAM_ALPS_V7=1 -DPS2_FAM_ALPS_V8=1
set PS2FAM=%PS2FAM% -DPS2_FAM_SYN_OLD=1 -DPS2_FAM_ELAN_V1=1 -DPS2_FAM_FOCALTECH=1 -DPS2_FAM_CYPRESS=1 -DPS2_FAM_SENTELIC=1 -DPS2_FAM_LIFEBOOK=1 -DPS2_FAM_BYD=1 -DPS2_FAM_VMMOUSE=0
rem The controller layer sends a refused byte once (record 0027 section 6.3).
rem The devnode being started names the mouse (record 0027 section 3.3).
rem The VMware mouse stays off here: VMware Tools' own mouse driver cannot be told
rem apart yet, and two drivers must not share the backdoor.
set CF=%CF% %PS2FAM% -DWH_PS2_HOST_SEND_ONCE -DWH_PS2_HOST_IDENTITY -DWH_PS2_HOST_VMW_BACKDOOR -DWH_PS2_HOST_VMW_CPUID

wcc386 %CF% -fo="%OBJ%\winlib.obj" "%COMMON%\winlib.c" || goto fail
rem Build the SMBus accessors from the pinned source without its relocation code.
python -B "%VXD%\pci-accessors.py" "%COMMON%\pci.c" "%OBJ%\pci-accessors.c" || goto fail
wcc386 %CF% -fo="%OBJ%\pci.obj" "%OBJ%\pci-accessors.c" || goto fail
wcc386 %CF% -fo="%OBJ%\ptp.obj" "%ENGINE%\ptp.c" || goto fail
wcc386 %CF% -fo="%OBJ%\smbtp.obj" "%SMBUS%\smbtp.c" || goto fail
rem The stick behind F03 (record 0027, section 10).
wcc386 %CF% -I"%SMBUS%\.." -I"%PS2TP%\.." -fo="%OBJ%\smbf03.obj" "%SMBUS%\smbf03.c" || goto fail
wcc386 %CF% -I"%SMBUS%\.." -I"%PS2TP%\.." -fo="%OBJ%\rmif03.obj" "%SMBUS%\..\rmif03.c" || goto fail
wcc386 %CF% -fo="%OBJ%\touchhost.obj" "%TOUCH%\host\touchhost.c" || goto fail
for %%F in (twhid twgest twcfg twser) do (
  wcc386 %CF% -I"%ROOT%\src\core\calib" -I"%ROOT%\src\core\store" -fo="%OBJ%\%%F.obj" "%TOUCH%\core\%%F.c" || goto fail
)
wcc386 %CF% -I"%ROOT%\src\core\store" -fo="%OBJ%\calib.obj" "%ROOT%\src\core\calib\calib.c" || goto fail
for %%F in (inifmt rdchcrc rdchbind) do (
  wcc386 %CF% -DRDCH_BIND_NO_USB -fo="%OBJ%\%%F.obj" "%ROOT%\src\core\store\%%F.c" || goto fail
)
set CALCF=-I"%ROOT%\src\core\calib" -I"%ROOT%\src\core\store" -I"%ROOT%\src\core\status" -I"%ROOT%\src\win32\rdchmon" -I"%TOUCH%\core"
for %%F in (calibcap calibload calibfeed) do (
  wcc386 %CF% %CALCF% -fo="%OBJ%\%%F.obj" "%ROOT%\src\core\calib\%%F.c" || goto fail
)
wcc386 %CF% %CALCF% -fo="%OBJ%\monstream.obj" "%ROOT%\src\win32\rdchmon\monstream.c" || goto fail
for %%F in (kbc ps2tp) do (
  wcc386 %CF% -DPS2_DOS9X -fo="%OBJ%\%%F.obj" "%PS2TP%\%%F.c" || goto fail
)
wcc386 %CF% -DPS2_DOS9X -fo="%OBJ%\ps2pad.obj" "%PS2TP%\..\ps2.c" || goto fail
for %%F in (synaptics elan alps alps_v3 alps_v7 tpoint mouse alps_v1 alps_v4 alps_v6 alps_v8 synold elan_v1 focaltech cypress sentelic lifebook byd vmmouse ps2opt) do (
  wcc386 %CF% -DPS2_DOS9X -DPS2_DOS9X_VXD -fo="%OBJ%\%%F.obj" "%PS2TP%\..\%%F.c" || goto fail
)
rem The aux callbacks must not schedule new work after the system VM closes.
wcc386 %CF% -Dvmm_set_timeout=hid_aux_set_timeout -Dvmm_priority_event=hid_aux_priority_event -fo="%OBJ%\ps2.obj" "%PS2TP%\ps2.c" || goto fail
wcc386 %CF% -fo="%OBJ%\hidwalk.obj" "%HID%\hidwalk.c" || goto fail
wcc386 %CF% -fo="%OBJ%\hidkeyboard.obj" "%HID%\hidkeyboard.c" || goto fail
wcc386 %CF% -fo="%OBJ%\kbdmerge.obj" "%HID%\kbdmerge.c" || goto fail
for %%F in (corent hidmouse hostopt) do (
  wcc386 %CF% -fo="%OBJ%\%%F.obj" "%CORE%\%%F.c" || goto fail
)
for %%F in (platvxd pnp pnpin coexist hidlog vxddiag sertouch vmfix screensink vxdcal) do (
  wcc386 %CF% %CALCF% -fo="%OBJ%\%%F.obj" "%VXD%\%%F.c" || goto fail
)
wcc386 %CF% -fo="%OBJ%\vmwhost.obj" "%PS2TP%\vmwhost.c" || goto fail
wcc386 %CF% %CALCF% -I"%TOUCH%\host" -fo="%OBJ%\hidi2c.obj" "%ROOT%\src\core\i2chid\dos9x\i2c.c" || goto fail
wcc386 %CF% -fo="%OBJ%\rdchring.obj" "%ROOT%\src\core\diag\hidlog.c" || goto fail
wcc386 %CF% -fo="%OBJ%\rdchdiag.obj" "%ROOT%\src\core\diag\rdchdiag.c" || goto fail
wcc386 %CF% -fo="%OBJ%\rdchstat.obj" "%ROOT%\src\core\status\rdchstat.c" || goto fail
wcc386 %CF% -fo="%OBJ%\rdchlive.obj" "%ROOT%\src\core\status\rdchlive.c" || goto fail
wcc386 %CF% -fo="%OBJ%\rdchreld.obj" "%ROOT%\src\core\status\rdchreload.c" || goto fail
for %%F in (snapblk hiddump rptout) do (
  wcc386 %CF% -fo="%OBJ%\%%F.obj" "%ROOT%\src\core\diag\%%F.c" || goto fail
)
"%NASM%\nasm.exe" -f obj -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%INC%" -DWIN9X -DPKG_HID -o "%OBJ%\vxdent.obj" "%VXD%\vxdent.asm" || goto fail
"%NASM%\nasm.exe" -f obj -o "%OBJ%\vmfixa.obj" "%VXD%\vmfix.asm" || goto fail

pushd "%OBJ%" || goto fail
for %%F in (vxddiag hidi2c hiddump rdchdiag snapblk rptout) do (
  wdis -a -l %%F.obj || (popd & goto fail)
)
python -B "%VXD%\test\linkcheck.py" --snapshot-stack vxddiag.lst hidi2c.lst hiddump.lst rdchdiag.lst snapblk.lst rptout.lst || (popd & goto fail)
wrc -q -r -bt=windows -zm -I"%OBJ%" -I"%ROOT%\src\include" -fo=rdchid-version.res "%VXD%\rdchid-version.rc" || (popd & goto fail)
> rdchid.lnk echo format windows vxd dynamic
>> rdchid.lnk echo name RDCHID.VXD
>> rdchid.lnk echo option nodefaultlibs, quiet, offset=0, map=rdchid.map
call :runtime_library || (popd & goto fail)
>> rdchid.lnk echo option description 'RDCHID'
>> rdchid.lnk echo segment _LTEXT preload nondiscardable
>> rdchid.lnk echo segment _LDATA preload nondiscardable
>> rdchid.lnk echo export WINCORE_DDB.1
for %%F in (vxdent winlib pci ptp touchhost twhid twgest twcfg twser calib inifmt rdchcrc smbtp smbf03 rmif03 kbc ps2tp ps2pad synaptics elan alps alps_v3 alps_v7 tpoint mouse alps_v1 alps_v4 alps_v6 alps_v8 synold elan_v1 focaltech cypress sentelic lifebook byd vmmouse ps2opt ps2 corent hidmouse hidwalk hidkeyboard kbdmerge hostopt platvxd pnp pnpin coexist hidlog vxddiag rdchdiag rdchstat rdchlive rdchreld rdchring sertouch vmwhost vmfix screensink vmfixa vxdcal calibcap calibload calibfeed rdchbind monstream hidi2c snapblk hiddump rptout) do (
  >> rdchid.lnk echo file %%F.obj
)
python -B "%VXD%\test\logcheck.py" objects rdchid.lnk || (popd & goto fail)
python -B "%VXD%\test\logcheck.py" keyboard "%ROOT%" || (popd & goto fail)
python -B "%VXD%\test\linkcheck.py" --link wlink @rdchid.lnk || (popd & goto fail)
python -B "%VXD%\test\linkcheck.py" --rdchid rdchid.map || (popd & goto fail)
python -B "%COMMON%\fixvxd.py" RDCHID.VXD --version-resource rdchid-version.res || (popd & goto fail)
python -B "%VXD%\test\ddbcheck.py" RDCHID.VXD --build-header rdchid-build.h || (popd & goto fail)
python -B -c "import os, pathlib, sys; data = pathlib.Path('RDCHID.VXD').read_bytes(); trace = os.getenv('RDCH_I2C_TRACE') == '1'; markers = (b'i2c-trace', b'i2c-trace poll event-entry ', b'i2c-trace poll appy-entry ', b'i2c-trace poll stage ', b'i2c-trace timer queue-pending '); sys.exit(any((marker in data) != trace for marker in markers))" || (popd & goto fail)
copy /y RDCHID.VXD "%OUT%\RDCHID.VXD" >nul || (popd & goto fail)
popd
echo Built %OUT%\RDCHID.VXD
exit /b 0

:runtime_library
setlocal EnableDelayedExpansion
>> rdchid.lnk echo library '!WATCOM!\lib386\dos\clib3r.lib'
exit /b %errorlevel%

:usage
echo Usage: build.cmd [-PlatformDir checkout]
exit /b 1
:nokit
echo Required build kit not found.
exit /b 1
:fail
echo Build failed
exit /b 1
