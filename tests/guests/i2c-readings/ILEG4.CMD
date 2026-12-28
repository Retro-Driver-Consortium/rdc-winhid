@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Dispatch helper calls through the script entry point for NT 4.0 cmd.
if "%1"=="send" goto send
if "%1"=="gesture" goto gesture
set MED=%1:
set LEG=%MED%\E0LEG.CMD
set LOG=C:\E0
set PKG=%MED%\PKG
set SVC=HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services
if exist %LOG%\I2.DON goto again
if exist %LOG%\I1.DON goto phase2

echo E0 PHASE 1 install>COM1
copy %PKG%\plati2c.sys "%SystemRoot%\system32\drivers\plati2c.sys"
copy %PKG%\rdchidi.sys "%SystemRoot%\system32\drivers\rdchidi.sys"
regedit /s %PKG%\PLATI2C.REG
ping -n 8 127.0.0.1 >NUL 2>&1
regedit /s %PKG%\RDCHIDI.REG
ping -n 8 127.0.0.1 >NUL 2>&1
dir "%SystemRoot%\system32\drivers\plati2c.sys" >%LOG%\FILES.TXT 2>&1
dir "%SystemRoot%\system32\drivers\rdchidi.sys" >>%LOG%\FILES.TXT 2>&1
call %LEG% send files %LOG%\FILES.TXT
regedit /e %LOG%\SVC1.TXT %SVC%\plati2c
ping -n 8 127.0.0.1 >NUL 2>&1
regedit /e %LOG%\SVC2.TXT %SVC%\RDCHIDI
ping -n 8 127.0.0.1 >NUL 2>&1
call %LEG% send plati2c-service %LOG%\SVC1.TXT
call %LEG% send rdchidi-service %LOG%\SVC2.TXT
if not exist "%SystemRoot%\system32\drivers\plati2c.sys" goto missing
if not exist "%SystemRoot%\system32\drivers\rdchidi.sys" goto missing
echo E0 CHECK files PASS>COM1
goto installed

:missing
echo E0 CHECK files FAIL>COM1
:installed
echo x>%LOG%\I1.DON
goto off

:phase2
echo E0 PHASE 2 gestures>COM1
net start >%LOG%\NETSTART.TXT
call %LEG% send net-start %LOG%\NETSTART.TXT
rem Neither package REG file sets DisplayName, so match service key names.
findstr /i /c:"plati2c" %LOG%\NETSTART.TXT >NUL
if errorlevel 1 goto i2cfail
echo E0 CHECK plati2c-started PASS>COM1
goto checkhid

:i2cfail
echo E0 CHECK plati2c-started FAIL>COM1
:checkhid
findstr /i /c:"HID over I2C Device (RDC)" %LOG%\NETSTART.TXT >NUL
if errorlevel 1 goto hidfail
echo E0 CHECK rdchidi-started PASS>COM1
goto probe

:hidfail
echo E0 CHECK rdchidi-started FAIL>COM1
:probe
regedit /e %LOG%\SVC3.TXT %SVC%\RDCHIDI
ping -n 8 127.0.0.1 >NUL 2>&1
call %LEG% send rdchidi-service-reading %LOG%\SVC3.TXT
if exist %LOG%\EVENTS.LOG del %LOG%\EVENTS.LOG
echo E0 PROBE START>COM1
start "" "%PKG%\rdcprobe9x.exe" test %LOG%\EVENTS.LOG 170
%MED%\RDCWAIT.EXE 10
for %%G in (tap double-tap drag press-and-hold two-finger-tap two-finger-scroll-down two-finger-scroll-up pinch-in pinch-out three-finger-tap) do call %LEG% gesture %%G
%MED%\RDCWAIT.EXE 100
call %LEG% send events %LOG%\EVENTS.LOG
echo x>%LOG%\I2.DON
echo E0 END>COM1
goto off

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
%MED%\RDCOFF.EXE off
goto end

:gesture
echo E0 WANT gesture %2>COM1
%MED%\RDCWAIT.EXE 8
goto end

:send
if not exist "%3" goto logmissing
echo E0 LOG-BEGIN %2>COM1
type "%3">COM1
echo.>COM1
echo E0 LOG-END %2>COM1
goto end

:logmissing
echo E0 LOG-MISSING %2>COM1
:end
