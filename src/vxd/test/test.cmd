@echo off
rem test.cmd [snapshot core\usb.h] - builds and runs the host unit tests on the
rem build machine. t_host.c tests the HID mouse report descriptor and option
rem parser; tvxdlife.c tests the VxD lifecycle and the Have Disk PRE round trip.
rem contract.c checks the header contract (record 0001, section 9), treating
rem warnings as errors. Supply
rem the snapshot header as the first argument to also compare its declarations
rem line by line. See src/vxd/build.cmd for the build environment.

setlocal EnableExtensions DisableDelayedExpansion
set SRC=%~dp0
for %%I in ("%~dp0..\..\..") do set "ROOT=%%~fI"
if not defined PLATFORMDIR set "PLATFORMDIR=%ROOT%\..\plat-dev"
for %%I in ("%PLATFORMDIR%") do set "PLATFORMDIR=%%~fI"
powershell -NoProfile -File "%ROOT%\scripts\check-platform-pin.ps1" || goto fail
set COMMON=%PLATFORMDIR%\src\common\winusb9x
set CORE=%ROOT%\src\dos\core
set HID=%ROOT%\src\core\hid
set INC=%ROOT%\src\include
set PLATINC=%PLATFORMDIR%\src\host\9x\inc
set VXD=%ROOT%\src\vxd
set PLATVXD=%PLATFORMDIR%\src\host\9x\vxd
set PLATCORE=%PLATFORMDIR%\src\host\9x\core
set PLATTEST=%PLATFORMDIR%\src\host\9x\test
set I2CRESULT=%PLATFORMDIR%\src\common\i2c
set I2CTEST=%PLATFORMDIR%\src\i2c\i2chid\test
set I2C=%ROOT%\src\core\i2chid\dos9x
set TOUCH=%ROOT%\src\core\touch
set CALIB=%ROOT%\src\core\calib
set STORE=%ROOT%\src\core\store
set TOUCHCAL=-I"%CALIB%" -I"%STORE%"
set TOUCHCALFILES="%CALIB%\calib.c" "%STORE%\inifmt.c" "%STORE%\rdchcrc.c"
set ENGINE=%ROOT%\src\core\engine\dos9x
set I2CBUS=%PLATFORMDIR%\src\i2c\i2chid
set INSTALLER=%ROOT%\src\vxd\installer
set SMBUS=%ROOT%\src\core\smbus\dos9x
set PS2TP=%ROOT%\src\core\ps2\dos9x
if "%WATCOM%"=="" set WATCOM=%ROOT%\tools\watcom
if not exist "%WATCOM%\h" goto nowatcom
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h"

if "%NASM%"=="" set NASM=%ROOT%\tools\nasm
if not exist "%NASM%\nasm.exe" goto nonasm
if "%~1"=="serial-mutants" goto serial_mutants

rem ---- the DOS and VxD capability marker contract, and the init state wiring ----
python -B "%SRC%capcheck.py" --self-test || goto fail
python -B "%SRC%statecheck.py" || goto fail
python -B "%SRC%winmouseps2.py" || goto fail

set OUT=%ROOT%\out\host\9x
set "TRACE_CF="
if "%RDCH_I2C_TRACE%"=="1" set "OUT=%ROOT%\out\host\9x-trace"
if "%RDCH_I2C_TRACE%"=="1" set "TRACE_CF=-DRDCH_I2C_TRACE"
if not exist "%OUT%" mkdir "%OUT%" || goto fail

if exist "%OUT%\t_host.exe" del "%OUT%\t_host.exe"
if exist "%OUT%\contract.obj" del "%OUT%\contract.obj"

rem ---- a symbol defined in two objects fails the link of an image ----
pushd "%OUT%"
> linkone.c echo int twice(void); int first(void) { return twice(); } int twice(void) { return 1; }
> linktwo.c echo int twice(void) { return 2; }
> linkone.lnk echo format raw bin name linkone.bin option nodefaultlibs, quiet, start=first_ file linkone.obj
> linktwo.lnk echo format raw bin name linktwo.bin option nodefaultlibs, quiet, start=first_ file linkone.obj file linktwo.obj
wcc386 -q -s -zl -fo=linkone.obj linkone.c || (popd & goto fail)
wcc386 -q -s -zl -fo=linktwo.obj linktwo.c || (popd & goto fail)
python -B "%SRC%linkcheck.py" --link wlink @linkone.lnk || (popd & goto fail)
python -B "%SRC%linkcheck.py" --link wlink @linktwo.lnk 2> linktwo.txt
if not errorlevel 1 (popd & goto fail)
findstr /L /C:"symbols defined twice" linktwo.txt >nul || (popd & goto fail)
popd
echo PASS a symbol defined twice fails the link

rem ---- the HID mouse and option parser unit tests ----
pushd "%OUT%"
wcc386 -bt=nt -q -I"%INC%" -fo=thidwalk.obj "%HID%\hidwalk.c" || (popd & goto fail)
wcc386 -bt=nt -q -I"%INC%" -fo=thidkbd.obj "%HID%\hidkeyboard.c" || (popd & goto fail)
wcc386 -bt=nt -q -I"%INC%" -fo=tkbdm.obj "%HID%\kbdmerge.c" || (popd & goto fail)
wcl386 -bt=nt -q -I"%CORE%" -I"%INC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%I2CBUS%" -I"%I2CRESULT%" -I"%SMBUS%" -I"%PS2TP%" -I"%HID%" "%SRC%t_host.c" thidwalk.obj || (popd & goto fail)
popd
"%OUT%\t_host.exe" || goto fail

rem ---- the PS/2 packet decoder and gesture engine as built for RDCHID ----
pushd "%OUT%"
wcl386 -bt=nt -q -DPKG_HID -DPS2_DOS9X -DPS2_DOS9X_TEST -DWH_PS2_HOST_SEND_ONCE -fe=ps2hidtest.exe -I"%CORE%" -I"%INC%" -I"%VXD%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%PS2TP%\.." "%PS2TP%\test\ps2test.c" "%PS2TP%\..\ps2.c" "%PS2TP%\..\synaptics.c" "%PS2TP%\..\elan.c" "%PS2TP%\..\alps.c" "%PS2TP%\..\alps_v3.c" "%PS2TP%\..\alps_v7.c" "%PS2TP%\..\tpoint.c" "%PS2TP%\..\mouse.c" "%PS2TP%\..\alps_v1.c" "%PS2TP%\..\alps_v4.c" "%PS2TP%\..\alps_v6.c" "%PS2TP%\..\alps_v8.c" "%PS2TP%\..\synold.c" "%PS2TP%\..\elan_v1.c" "%PS2TP%\..\focaltech.c" "%PS2TP%\..\cypress.c" "%PS2TP%\..\sentelic.c" "%PS2TP%\..\lifebook.c" "%PS2TP%\..\byd.c" "%PS2TP%\..\vmmouse.c" "%PS2TP%\..\ps2opt.c" || (popd & goto fail)
rem The same with the rule of RDCHID.VXD for a packet that pauses.
wcl386 -bt=nt -q -DWIN9X -DPKG_HID -DPS2_DOS9X -DPS2_DOS9X_TEST -DWH_PS2_HOST_SEND_ONCE -fe=ps29xtest.exe -I"%CORE%" -I"%INC%" -I"%VXD%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%PS2TP%\.." "%PS2TP%\test\ps2test.c" "%PS2TP%\..\ps2.c" "%PS2TP%\..\synaptics.c" "%PS2TP%\..\elan.c" "%PS2TP%\..\alps.c" "%PS2TP%\..\alps_v3.c" "%PS2TP%\..\alps_v7.c" "%PS2TP%\..\tpoint.c" "%PS2TP%\..\mouse.c" "%PS2TP%\..\alps_v1.c" "%PS2TP%\..\alps_v4.c" "%PS2TP%\..\alps_v6.c" "%PS2TP%\..\alps_v8.c" "%PS2TP%\..\synold.c" "%PS2TP%\..\elan_v1.c" "%PS2TP%\..\focaltech.c" "%PS2TP%\..\cypress.c" "%PS2TP%\..\sentelic.c" "%PS2TP%\..\lifebook.c" "%PS2TP%\..\byd.c" "%PS2TP%\..\vmmouse.c" "%PS2TP%\..\ps2opt.c" || (popd & goto fail)
popd
"%OUT%\ps2hidtest.exe" || goto fail
"%OUT%\ps29xtest.exe" || goto fail

rem ---- the Win16 wheel route and motion before button callbacks ----
set "WINMOUSE=%ROOT%\src\dos\win"
pushd "%OUT%"
python -B "%SRC%winmouseps2.py" --emit-entries "%TEMP%\twinevents-entries.inc" || (popd & goto fail)
"%NASM%\nasm.exe" -f obj -I"%WINMOUSE%" -I"%INC%/" -I"%TEMP%/" -o twinevents.obj "%SRC%twinevents.asm" || (popd & goto fail)
wcl386 -bt=nt -q -wx -we -I"%WINMOUSE%" "%SRC%twinwheel.c" twinevents.obj || (popd & goto fail)
popd
"%OUT%\twinwheel.exe" || goto fail

rem ---- compile checks of the keyboard hold table and the event ring ----
call "%ROOT%\src\core\hid\test\build-hold.cmd" || goto fail
call "%ROOT%\src\core\hid\test\build-ring.cmd" || goto fail

rem ---- the VxD lifecycle tests (record 0001, section 9: the mouse queue order, the
rem      coexistence check, the unload guards and the PS/2 release) ----
if exist "%OUT%\tvxdlife.exe" del "%OUT%\tvxdlife.exe"
if exist "%OUT%\tvxdlife.obj" del "%OUT%\tvxdlife.obj"
"%NASM%\nasm.exe" -f obj -DTEST_VXD_ENTRY -DWIN9X -I"%COMMON%" -I"%PLATINC%" -o "%OUT%\tvxdent.obj" "%VXD%\vxdent.asm" || goto fail
pushd "%OUT%"
wcl386 -bt=nt -q -DPLAT_I2C_SUFFIX_PUBLISHED=0 -DWIN9X -I"%CORE%" -I"%VXD%" -I"%PLATVXD%" -I"%PLATINC%" -I"%I2C%" -I"%ENGINE%" -I"%TOUCH%\host" -I"%INSTALLER%" -I"%INC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%I2CBUS%" -I"%I2CRESULT%" -I"%SMBUS%" -I"%PS2TP%" -I"%PLATTEST%" -I"%HID%" -I"%PLATFORMDIR%\src\input\ps2tp" "%SRC%tvxdlife.c" "%SRC%thavedisk.c" thidwalk.obj thidkbd.obj tkbdm.obj tvxdent.obj "%I2CRESULT%\i2c_result.c" || (popd & goto fail)
popd
"%OUT%\tvxdlife.exe" || goto fail
pushd "%OUT%"
"%OUT%\tvxdlife.exe" "%SRC%fixtures\98se-hd-r7-enum.reg" "%SRC%fixtures\98se-hd-r7-class-mouse.reg" || (popd & goto fail)
popd

rem ---- The shared CTL_CODE and DOS API numbers ----
pushd "%OUT%"
wcl386 -bt=nt -q -wx -we -I"%INC%" "%SRC%tctl.c" || (popd & goto fail)
popd
"%OUT%\tctl.exe" || goto fail

rem ---- the calibration producer of RDCHID.VXD over a fake registry ----
pushd "%OUT%"
wcl386 -bt=nt -q -wx -we -DPKG_HID -DWIN9X %TOUCHCAL% -I"%SRC%serial-stubs" -I"%VXD%" -I"%INC%" -I"%ROOT%\src\core\status" -I"%ROOT%\src\core\diag" -I"%TOUCH%\core" -I"%ROOT%\src\win32\rdchmon" "%SRC%tvxdcal.c" "%VXD%\vxdcal.c" "%CALIB%\calibcap.c" "%CALIB%\calibload.c" "%CALIB%\calibfeed.c" %TOUCHCALFILES% "%STORE%\rdchbind.c" "%ROOT%\src\win32\rdchmon\monstream.c" "%TOUCH%\core\twser.c" "%ROOT%\src\core\diag\rdchdiag.c" || (popd & goto fail)
popd
"%OUT%\tvxdcal.exe" || goto fail

rem ---- The VCOMM serial module with stubbed services and real touch engine ----
pushd "%OUT%"
wcl386 -bt=nt -q -wx -we -DPKG_HID %TOUCHCAL% -I"%SRC%serial-stubs" -I"%VXD%" -I"%INC%" -I"%ROOT%\src\core\status" -I"%ROOT%\src\core\diag" "%SRC%tsertouch.c" "%TOUCH%\host\touchhost.c" "%TOUCH%\core\twhid.c" "%TOUCH%\core\twgest.c" "%TOUCH%\core\twcfg.c" "%TOUCH%\core\twser.c" "%ROOT%\src\core\diag\rdchdiag.c" %TOUCHCALFILES% "%STORE%\rdchbind.c" || (popd & goto fail)
popd
"%OUT%\tsertouch.exe" || goto fail

rem ---- RDCHID service and control entries through the alternate assembled DDB ----
call :build_hid_life "%VXD%" || goto fail
"%OUT%\thidlife.exe" --input-poll || goto fail
"%OUT%\thidlife.exe" || goto fail
for %%C in (retry lost-port core-start serving remove-failure close-failure stalled-retry short-command legacy-refusal alloc-refusal wait-refusal line-empty line-false line-persistent-empty line-persistent-false line-clear-fails reload-port reload-stopped reload-blocked disable-pen disable-pen-deferred disable-pinch disable-pinch-deferred calibrate-drag silent-contact noisy-contact late-event reload-calibration reload-calibration-deferred calibrate-required calibrate-auto contact-gap expired-options deferred-refusal suspended-tap suspended-partial suspended-full reload-no-port suspended-setup auto-taps auto-broken expired-vcomm expired-memory suspend-in-ack suspend-in-read suspend-in-empty suspend-in-clear suspend-in-close delayed-open delayed-read delayed-loss-close frame-log-interrupts delayed-options suspend-failed-ack suspend-lost-ack suspend-lost-read status-after-suspend suspend-in-packet-log loss-remove-fails loss-both-fail deferred-loss-delay port-wait port-loss-wait port-setup-wait port-busy port-unprotected) do "%OUT%\tsertouch.exe" %%C || goto fail

for %%C in (line-typo reload-typo typo-refusal unknown) do (
    "%OUT%\tsertouch.exe" %%C
    if errorlevel 3 goto fail
    if not errorlevel 2 goto fail
)

rem ---- altered I2C clients that keep a fallen-back screen's Status slot ----
call :reject_status_i2c fallback-keeps-rows "I2C Status: a mouse fallback retires the screen and pen rows" || goto fail
call :reject_status_i2c fallback-keeps-slot "I2C Status: the fallen-back device leaves a reused slot alone" || goto fail

rem ---- SMBus host waits when VMM time stands still ----
pushd "%OUT%"
wcl386 -bt=nt -q -DWIN9X -DPKG_HID -I"%CORE%" -I"%VXD%" -I"%INC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%SMBUS%" -I"%SMBUS%\.." -I"%PS2TP%\.." "%SRC%tsmbwait.c" || (popd & goto fail)
popd
"%OUT%\tsmbwait.exe" || goto fail
rem ---- the SMBus pad and stick after lost, short, late and repeated transfers ----
pushd "%OUT%"
wcc386 -bt=nt -q -ox -DWIN9X -DPKG_HID -DPS2_DOS9X -I"%PS2TP%\.." -I"%PS2TP%" -I"%INC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -fo=losttp.obj "%PS2TP%\..\tpoint.c" || (popd & goto fail)
wcl386 -bt=nt -q -ox -DWIN9X -DPKG_HID -I"%SMBUS%" -I"%SMBUS%\..\test" -I"%SRC%." -I"%CORE%" -I"%VXD%" -I"%INC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%SMBUS%\.." -I"%PS2TP%\.." -fe=tsmblost.exe "%SMBUS%\test\tsmblost.c" "%SMBUS%\..\rmif03.c" losttp.obj || (popd & goto fail)
popd
"%OUT%\tsmblost.exe" || goto fail
rem An altered SMBus client that leaves Status touching after a successful recovery.
if not exist "%OUT%\smbmut" mkdir "%OUT%\smbmut" || goto fail
python -B -c "from pathlib import Path; s = Path(r'%SMBUS%\smbtp.c').read_text(encoding='ascii'); old = '                hid_status_pad_activity(HID_SMB_DIAG, 0);\n'; assert s.count(old) == 1; Path(r'%OUT%\smbmut\smbtp.c').write_text(s.replace(old, ''), encoding='ascii')" || goto fail
pushd "%OUT%\smbmut"
wcl386 -bt=nt -q -DWIN9X -DPKG_HID -I"%OUT%\smbmut" -I"%CORE%" -I"%VXD%" -I"%INC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%SMBUS%" -I"%SMBUS%\.." -I"%PS2TP%\.." -fe=tsmbmut.exe "%SRC%tsmbwait.c" || (popd & goto fail)
popd
"%OUT%\smbmut\tsmbmut.exe" > "%OUT%\smbmut\tsmbmut.log"
if not errorlevel 1 goto fail
findstr /l /c:"FAIL: SMBus event defers recovery (successful setup)" "%OUT%\smbmut\tsmbmut.log" >nul || goto fail
echo Rejected Status alteration: SMBus recovery keeps touching

rem ---- the core's PCI handover, ring capability gate and resume ----
pushd "%OUT%"
wcl386 -bt=nt -q -I"%CORE%" -I"%PLATCORE%" -I"%INC%" -I"%PLATINC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%I2CBUS%" -I"%I2CRESULT%" "%SRC%tcorei2c.c" "%PLATCORE%\evring.c" || (popd & goto fail)
popd
"%OUT%\tcorei2c.exe" || goto fail

python -B "%I2CTEST%\checklpssids.py" "%VXD%\inf\PLATDEV.INF" || goto fail

rem ---- the I2C owner, resolver and foreign interface module tests ----
python -B "%SRC%modtest.py" --identity-fixtures || goto fail
python -B "%SRC%modtest.py" --owners || goto fail

rem ---- the 9x installer upgrade and uninstall plans ----
pushd "%OUT%"
wcl386 -bt=nt -q -wx -we -fe=t_rdchup.exe -I"%PLATINC%" "%INSTALLER%\test\t_rdchup.c" "%INSTALLER%\rdchup.c" || (popd & goto fail)
popd
"%OUT%\t_rdchup.exe" "%INSTALLER%\test" || goto fail

rem ---- the settings an install and an update write and keep ----
pushd "%OUT%"
wcl386 -bt=nt -q -wx -we -DS9X_FAMILY_95 -fe=tinfset.exe -I"%INSTALLER%" -I"%INC%" -I"%ROOT%\src\core\kinds" -I"%ROOT%\src\nt\setup" -I"%ROOT%\src\core\diag" "%SRC%tinfset.c" "%INSTALLER%\s9xkit.c" "%INSTALLER%\s9xlib.c" "%INSTALLER%\s9xreg.c" "%INSTALLER%\s9xini.c" "%INSTALLER%\s9xdev.c" "%ROOT%\src\core\diag\sha256.c" || (popd & goto fail)
popd
"%OUT%\tinfset.exe" "%VXD%\inf\RDCMOU.INF" "%VXD%\inf\RDCSMBD.INF" || goto fail
python -B "%SRC%hdrcheck.py" --altered || goto fail

rem ---- the 9x Setup engine: its switches, the engine for 95 and 98-me, ----
rem ---- and the device install helper RDCHDI.EXE (record 0033 section 11) ----
pushd "%OUT%"
wcl386 -bt=nt -q -wx -we -fe=t_s9xargs.exe -I"%ROOT%\src\core\kinds" -I"%ROOT%\src\nt\setup" "%INSTALLER%\test\t_s9xargs.c" "%INSTALLER%\s9xargs.c" "%ROOT%\src\nt\setup\setupargs.c" "%ROOT%\src\core\kinds\rdchkind.c" || (popd & goto fail)
popd
"%OUT%\t_s9xargs.exe" || goto fail
rem Two hours of tests: scripts/gate.py sets RDCH_SETUP9X_APART and runs them in steps of their own.
if "%RDCH_SETUP9X_APART%"=="1" echo NOT RUN HERE run-s9x.cmd, the 9x Setup engine's tests: run apart
if not "%RDCH_SETUP9X_APART%"=="1" call "%INSTALLER%\test\run-s9x.cmd" || goto fail
call "%INSTALLER%\di\test\run.cmd" || goto fail

rem ---- the header contract (record 0001, section 9) ----
wcc386 -q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei -I"%CORE%" -I"%VXD%" -I"%PLATVXD%" -I"%PLATFORMDIR%\src\input\ps2tp" -I"%COMMON%" -I"%PLATFORMDIR%\include" -fo="%OUT%\contract.obj" "%SRC%contract.c" || goto fail
python -B "%SRC%tserialinf.py" "%OUT%" || goto fail
if "%~1"=="" (
    python -B "%SRC%hdrcheck.py" || goto fail
    echo SKIP header comparison: no snapshot header path was supplied
) else (
    python -B "%SRC%hdrcheck.py" "%~1" || goto fail
)

exit /b 0

:serial_mutants
set OUT=%ROOT%\out\host\serial\life
if not exist "%OUT%" mkdir "%OUT%" || goto fail
pushd "%OUT%"
wcc386 -bt=nt -q -I"%PLATINC%" -I"%INSTALLER%" -I"%INC%" "%SRC%thavedisk.c" || (popd & goto fail)
wcc386 -bt=nt -q -I"%INC%" -fo=thidwalk.obj "%HID%\hidwalk.c" || (popd & goto fail)
wcc386 -bt=nt -q -I"%INC%" -fo=thidkbd.obj "%HID%\hidkeyboard.c" || (popd & goto fail)
wcc386 -bt=nt -q -I"%INC%" -fo=tkbdm.obj "%HID%\kbdmerge.c" || (popd & goto fail)
popd
rem Every copy runs, so that one reading lists all that go uncaught.
set "UNCAUGHT="
call :serial_mutant split-unload "serial unload closes notification admission before restoring interrupts" || set "UNCAUGHT=1"
call :serial_mutant no-exit-stop "first normal shutdown message closes admission and tries the stop" || set "UNCAUGHT=1"
call :serial_mutant no-unload-stop "serial unload closes notification admission before restoring interrupts" || set "UNCAUGHT=1"
call :serial_mutant no-core-tick "serial core_poll delivers the tap release" || set "UNCAUGHT=1"
call :serial_mutant serial-no-wait "serial priority event waits for the critical section" || set "UNCAUGHT=1"
call :serial_mutant cancel-poll-for-key "serial event cancels the key timer and leaves the poll timer armed" || set "UNCAUGHT=1"
call :serial_mutant skip-continuation "04h completes the accepted prefix before the break" || set "UNCAUGHT=1"
call :serial_mutant close-replay "04h preserves raw handbacks and synthetic framing" || set "UNCAUGHT=1"
call :serial_mutant frame-replay "04h preserves raw handbacks and synthetic framing" || set "UNCAUGHT=1"
call :serial_mutant keep-ps2 "04h retires the delivered PS/2 press" || set "UNCAUGHT=1"
call :serial_mutant no-absent-options "options-only retry settles COM1 after PLAT disappears" || set "UNCAUGHT=1"
call :serial_mutant cancel-exit-poll "04h retains an armed timeout after both scheduling refusals" || set "UNCAUGHT=1"
call :serial_mutant open-any-time "port time: no VCOMM call before application time" || set "UNCAUGHT=1"
call :serial_mutant close-any-time "port time: a lost port waits for application time to close" || set "UNCAUGHT=1"
call :serial_mutant ignore-other-open "port open: another program's open keeps RDCHID out of VCOMM" || set "UNCAUGHT=1"
call :serial_mutant no-open-wake "port open: the waiting program is released once" || set "UNCAUGHT=1"
call :serial_mutant no-open-retry "port open: the end of the other open queues the serial event" || set "UNCAUGHT=1"
call :serial_mutant unload-inside "port open: a thread inside the hook refuses the unload" || set "UNCAUGHT=1"
call :serial_mutant open-unhooked "port open: without the hook RDCHID refuses to open and retries" || set "UNCAUGHT=1"
call :serial_mutant no-hook-header "port open: VMM finds the next handler through the hook's header" || set "UNCAUGHT=1"
call :serial_mutant exit-motion "04h sends a mouse release with no motion or absolute flag" || set "UNCAUGHT=1"
call :serial_mutant ps2-id-star "PS/2 identity: a BIOS devnode loses its star" || set "UNCAUGHT=1"
call :serial_mutant ps2-id-keyboard "PS/2 identity: a keyboard devnode is no pad" || set "UNCAUGHT=1"
call :serial_mutant ps2-id-owner "PS/2 identity: a start asks about its own devnode" || set "UNCAUGHT=1"
call :serial_mutant ps2-abs-buttons "PS/2 absolute: position with the PS/2 buttons" || set "UNCAUGHT=1"
call :serial_mutant appy-each-tick "Appy pace: an idle core asks once a second" || set "UNCAUGHT=1"
call :serial_mutant appy-no-hold "Appy pace: no look at the devices while programs end" || set "UNCAUGHT=1"
call :serial_mutant appy-hold-for-good "Appy pace: the look comes back when no program ends" || set "UNCAUGHT=1"
call :serial_mutant appy-no-limit "Appy pace: programs that end all the time hold the look back for 30 s at most" || set "UNCAUGHT=1"
call :serial_mutant appy-restart-deaf "Appy pace: a timed PS/2 restart asks when its time comes" || set "UNCAUGHT=1"
call :serial_mutant appy-lost-timer "Appy pace: a timer lost between two looks is noted at once" || set "UNCAUGHT=1"
call :serial_mutant appy-late-look "Appy pace: a look reserved before the first program ended is dropped" || set "UNCAUGHT=1"
call :serial_mutant appy-after-kernel "Appy pace: no poll goes to Appy time after Kernel32_Shutdown" || set "UNCAUGHT=1"
call :serial_mutant appy-stale-poll "Appy pace: a request left from before Kernel32_Shutdown does nothing" || set "UNCAUGHT=1"
call :serial_mutant appy-i2c-deaf "I2C Appy poll: the timer asks for it at once" || set "UNCAUGHT=1"
call :serial_mutant appy-serial-deaf "Appy pace: a serial screen's gesture timers get each tick" || set "UNCAUGHT=1"
call :serial_mutant appy-no-timer-tick "Appy pace: with no timer to arm the tick reserves its event" || set "UNCAUGHT=1"
call :serial_mutant appy-no-timer-held "Appy pace: a held request goes on when no timer can ask again" || set "UNCAUGHT=1"
call :serial_mutant appy-serial-partial "Appy pace: a serial packet begun gets each tick" || set "UNCAUGHT=1"
call :serial_mutant appy-ctrl-owed "Appy pace: a key the gestures still owe gets each tick" || set "UNCAUGHT=1"
call :serial_mutant appy-limit-reset "Appy pace: a program that ends before the event does not put the look off again" || set "UNCAUGHT=1"
call :serial_mutant appy-smbus-held "Appy pace: with an SMBus pad in use the look does not wait" || set "UNCAUGHT=1"
call :serial_mutant appy-asked-held "Appy pace: a poll a program asks for is not held" || set "UNCAUGHT=1"
call :serial_mutant appy-late-load "Appy pace: a load after Kernel32_Shutdown asks for no poll" || set "UNCAUGHT=1"
call :serial_mutant screen-no-mark "USB touch: motion that comes later does not move a screen's press" || set "UNCAUGHT=1"
call :serial_mutant screen-no-busy "USB touch: a full queue keeps a button change back and changes nothing" || set "UNCAUGHT=1"
call :serial_mutant screen-any-open "USB touch: no source while the mouse driver is not known" || set "UNCAUGHT=1"
call :serial_mutant screen-older-takes "USB touch: the screen's press goes where it was made behind another mouse's change" || set "UNCAUGHT=1"
if defined UNCAUGHT goto fail
exit /b 0

:serial_mutant
call :build_hid_life "%OUT%\%~1" || exit /b 1
"%OUT%\thidlife.exe" > "%OUT%\%~1.log" 2>&1
if not errorlevel 1 (echo FAIL altered serial touch ^(%~1^): the fixture passed& exit /b 1)
type "%OUT%\%~1.log"
findstr /L /C:"FAIL: %~2" "%OUT%\%~1.log" >nul || (echo FAIL altered serial touch ^(%~1^): its check did not fail& exit /b 1)
echo PASS altered serial touch (%~1)
exit /b 0

:build_hid_life
set "ENTRY=%VXD%\vxdent.asm"
if exist "%~1\vxdent.asm" set "ENTRY=%~1\vxdent.asm"
"%NASM%\nasm.exe" -f obj -DTEST_VXD_ENTRY -DWIN9X -DPKG_HID -I"%COMMON%" -I"%INC%" -o "%OUT%\thident.obj" "%ENTRY%" || exit /b 1
rem scripts\gate.py runs it as the step build-id; it needs a git checkout, which its trees for WSL are not.
if not defined RDCH_BUILD_ID_APART python -B "%ROOT%\scripts\test_gen_build_id.py" "%OUT%" || exit /b 1
python -B "%ROOT%\scripts\gen-build-id.py" "%OUT%\rdchid-build.h" || exit /b 1
pushd "%OUT%"
wcc386 -bt=nt -q %TRACE_CF% -DWIN9X -DPKG_HID -DTEST_VXD_ENTRY -DPLAT_I2C_SUFFIX_PUBLISHED=0 -I"%OUT%" -I"%PLATTEST%" -I"%PLATFORMDIR%\include" -I"%I2CRESULT%" -I"%HID%" -I"%PLATFORMDIR%\src\input\ps2tp" -fo=thidlife.obj -I"%~1" -I"%CORE%" -I"%VXD%" -I"%PLATVXD%" -I"%PLATINC%" -I"%I2C%" -I"%ENGINE%" -I"%TOUCH%\host" -I"%INSTALLER%" -I"%INC%" -I"%COMMON%" -I"%I2CBUS%" -I"%SMBUS%" -I"%PS2TP%" -I"%ROOT%\src\win32\rdchmon" -I"%TOUCH%\core" -I"%CALIB%" -I"%STORE%" -I"%ROOT%\src\core\status" "%SRC%tvxdlife.c" || (popd & exit /b 1)
rem The client masks interrupts through the life test's stub. Its heap blocks
rem are tracked to find a use after free.
wcc386 -bt=nt -q %TRACE_CF% -DWIN9X -DPKG_HID -I"%HID%" -DTouchHostSize=i2c_stub_TouchHostSize -DTouchHostEnabled=i2c_stub_TouchHostEnabled -DTouchHostLoadConfig=i2c_stub_TouchHostLoadConfig -DTouchHostReport=i2c_stub_TouchHostReport -DTouchHostReportId=i2c_stub_TouchHostReportId -DTouchHostHasPen=i2c_stub_TouchHostHasPen -DTouchHostTick=i2c_stub_TouchHostTick -DTouchHostScreenContacts=i2c_stub_TouchHostScreenContacts -DTouchHostActivity=i2c_stub_TouchHostActivity -DTouchHostInit=i2c_stub_TouchHostInit -DTouchHostReset=i2c_stub_TouchHostReset -DTouchHostSetGate=i2c_stub_TouchHostSetGate -DTouchHostSetFit=i2c_stub_TouchHostSetFit -DTouchHostRelease=i2c_stub_TouchHostRelease -Dkmalloc=hid_i2c_test_alloc -Dkfree=hid_i2c_test_free -I"%PLATFORMDIR%\include" -I"%I2CRESULT%" -fi="%SRC%tvxdstub.h" -fo=hidi2c.obj -I"%CORE%" -I"%VXD%" -I"%PLATINC%" -I"%TOUCH%\host" -I"%INC%" -I"%COMMON%" -I"%I2CBUS%" -I"%ROOT%\src\win32\rdchmon" -I"%TOUCH%\core" -I"%CALIB%" -I"%STORE%" -I"%ROOT%\src\core\status" "%I2C%\i2c.c" || (popd & exit /b 1)
wcl386 -bt=nt -q -I"%TOUCH%\core" -I"%ROOT%\src\win32\rdchmon" %TOUCHCAL% -I"%INC%" -I"%ROOT%\src\core\status" -I"%PLATFORMDIR%\include" -fe=thidlife.exe "%I2CRESULT%\i2c_result.c" thidlife.obj thidwalk.obj thidkbd.obj tkbdm.obj "%ROOT%\src\core\status\rdchstat.c" "%ROOT%\src\win32\rdchmon\monstatus.c" "%ROOT%\src\core\diag\snapblk.c" "%ROOT%\src\core\diag\hiddump.c" "%ROOT%\src\core\diag\rptout.c" thavedisk.obj thident.obj hidi2c.obj "%TOUCH%\host\touchhost.c" "%TOUCH%\core\twhid.c" "%TOUCH%\core\twgest.c" "%TOUCH%\core\twcfg.c" "%TOUCH%\core\twser.c" %TOUCHCALFILES% "%CALIB%\calibcap.c" "%CALIB%\calibload.c" "%CALIB%\calibfeed.c" "%STORE%\rdchbind.c" "%ROOT%\src\win32\rdchmon\monstream.c" || (popd & exit /b 1)
popd
exit /b 0

:reject_status_i2c
python -B "%SRC%i2c-status-mutant.py" %1 "%I2C%\i2c.c" "%OUT%\i2c-mutant.c" || exit /b 1
pushd "%OUT%"
wcc386 -bt=nt -q %TRACE_CF% -DWIN9X -DPKG_HID -I"%HID%" -DTouchHostSize=i2c_stub_TouchHostSize -DTouchHostEnabled=i2c_stub_TouchHostEnabled -DTouchHostLoadConfig=i2c_stub_TouchHostLoadConfig -DTouchHostReport=i2c_stub_TouchHostReport -DTouchHostReportId=i2c_stub_TouchHostReportId -DTouchHostHasPen=i2c_stub_TouchHostHasPen -DTouchHostTick=i2c_stub_TouchHostTick -DTouchHostScreenContacts=i2c_stub_TouchHostScreenContacts -DTouchHostActivity=i2c_stub_TouchHostActivity -DTouchHostInit=i2c_stub_TouchHostInit -DTouchHostReset=i2c_stub_TouchHostReset -DTouchHostSetGate=i2c_stub_TouchHostSetGate -DTouchHostSetFit=i2c_stub_TouchHostSetFit -DTouchHostRelease=i2c_stub_TouchHostRelease -Dkmalloc=hid_i2c_test_alloc -Dkfree=hid_i2c_test_free -fi="%SRC%tvxdstub.h" -fo=hidi2cm.obj -I"%I2C%" -I"%CORE%" -I"%VXD%" -I"%PLATINC%" -I"%TOUCH%\host" -I"%INC%" -I"%COMMON%" -I"%PLATFORMDIR%\include" -I"%I2CBUS%" -I"%I2CRESULT%" -I"%ROOT%\src\win32\rdchmon" -I"%TOUCH%\core" -I"%CALIB%" -I"%STORE%" -I"%ROOT%\src\core\status" i2c-mutant.c || (popd & exit /b 1)
wcl386 -bt=nt -q -I"%TOUCH%\core" -I"%ROOT%\src\win32\rdchmon" %TOUCHCAL% -I"%INC%" -I"%ROOT%\src\core\status" -I"%PLATFORMDIR%\include" -fe=thidmut.exe "%I2CRESULT%\i2c_result.c" thidlife.obj thidwalk.obj thidkbd.obj tkbdm.obj "%ROOT%\src\core\status\rdchstat.c" "%ROOT%\src\win32\rdchmon\monstatus.c" "%ROOT%\src\core\diag\snapblk.c" "%ROOT%\src\core\diag\hiddump.c" "%ROOT%\src\core\diag\rptout.c" thavedisk.obj thident.obj hidi2cm.obj "%TOUCH%\host\touchhost.c" "%TOUCH%\core\twhid.c" "%TOUCH%\core\twgest.c" "%TOUCH%\core\twcfg.c" "%TOUCH%\core\twser.c" %TOUCHCALFILES% "%CALIB%\calibcap.c" "%CALIB%\calibload.c" "%CALIB%\calibfeed.c" "%STORE%\rdchbind.c" "%ROOT%\src\win32\rdchmon\monstream.c" || (popd & exit /b 1)
.\thidmut.exe > thidmut-%1.log
if not errorlevel 1 (popd & exit /b 1)
findstr /l /c:%2 thidmut-%1.log >nul || (popd & exit /b 1)
popd
echo Rejected Status alteration: %1
exit /b 0

:nowatcom
echo Required build kit not found.
exit /b 1
:nonasm
echo Required assembly kit not found.
exit /b 1
:fail
echo Tests failed
exit /b 1
