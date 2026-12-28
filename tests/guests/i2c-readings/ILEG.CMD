@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem E0POLL calls this as E0LEG.CMD with the medium's drive letter.
setlocal EnableExtensions
set "MED=%~1:"
set "LOG=C:\E0"
set "CM=%MED%\E0CM.EXE"
set "PKG=%MED%\PKG"
set "HWID="
for /f "delims=" %%H in (%PKG%\HWID.TXT) do set "HWID=%%H"
if exist %LOG%\I3.DON goto again
if exist %LOG%\I2.DON goto phase3
if exist %LOG%\I1.DON goto phase2

echo E0 PHASE 1 controller>COM1
echo E0 WANT quiet>COM1
ping -n 31 127.0.0.1 >NUL 2>&1
call :tree tree-before-controller
if not defined HWID goto no_hwid
call :install controller "%HWID%" PLATI2C.INF
goto controller_done

:no_hwid
echo E0 EXIT install-controller 1 missing HWID.TXT>COM1

:controller_done
call :tree tree-after-controller
echo x>%LOG%\I1.DON
goto off

:phase2
echo E0 PHASE 2 children>COM1
call :tree tree-before-children
call :install hid "PLATI2C\HID" RDCHIDI.INF
ping -n 16 127.0.0.1 >NUL 2>&1
call :child keyboard "RDCHIDI\Keyboard" RDCHIDK.INF
call :child mouse "RDCHIDI\Mouse" RDCHIDM.INF
call :tree tree-after-children
echo x>%LOG%\I2.DON
goto off

:phase3
echo E0 PHASE 3 gestures>COM1
call :tree tree-reading
if exist "%SystemRoot%\System32\drivers\plati2c.sys" (echo E0 CHECK plati2c-file PASS>COM1) else (echo E0 CHECK plati2c-file FAIL>COM1)
if exist "%SystemRoot%\System32\drivers\rdchidi.sys" (echo E0 CHECK rdchidi-file PASS>COM1) else (echo E0 CHECK rdchidi-file FAIL>COM1)
if not defined HWID goto probe
find /i "%HWID%" <%LOG%\TREE.TXT | findstr /i /r "status=.......[89a-f]" >NUL
if errorlevel 1 (echo E0 CHECK controller-started FAIL>COM1) else (echo E0 CHECK controller-started PASS>COM1)

:probe
if exist %LOG%\EVENTS.LOG del %LOG%\EVENTS.LOG
echo E0 PROBE START>COM1
start "" "%PKG%\rdcprobe9x.exe" test %LOG%\EVENTS.LOG 170
ping -n 11 127.0.0.1 >NUL 2>&1
for %%G in (tap double-tap drag press-and-hold two-finger-tap two-finger-scroll-down two-finger-scroll-up pinch-in pinch-out three-finger-tap) do call :gesture %%G
ping -n 101 127.0.0.1 >NUL 2>&1
call :send events %LOG%\EVENTS.LOG
call :tree tree-after-reading
echo x>%LOG%\I3.DON
echo E0 END>COM1
goto off

:child
"%CM%" find %2 >%LOG%\FIND.TXT 2>&1
if errorlevel 1 (
    echo E0 EXIT install-%1 1 device absent or enumeration failed>COM1
    call :send find-%1 %LOG%\FIND.TXT
    goto :eof
)
call :install %1 %2 %3
goto :eof

:install
echo E0 RUN install-%1>COM1
"%PKG%\TDEVINST.EXE" %2 "%PKG%\%3" >%LOG%\INST.TXT 2>&1
>COM1 echo E0 EXIT install-%1 %ERRORLEVEL%
call :send install-%1 %LOG%\INST.TXT
goto :eof

:tree
"%CM%" tree >%LOG%\TREE.TXT 2>&1
call :send %1 %LOG%\TREE.TXT
goto :eof

:gesture
echo E0 WANT gesture %1>COM1
ping -n 9 127.0.0.1 >NUL 2>&1
goto :eof

:send
if not exist "%~2" (
    echo E0 LOG-MISSING %1>COM1
    goto :eof
)
echo E0 LOG-BEGIN %1>COM1
type "%~2">COM1
echo.>COM1
echo E0 LOG-END %1>COM1
goto :eof

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
if exist "%SystemRoot%\System32\shutdown.exe" (
    shutdown -s -f -t 0
) else (
    cscript //nologo C:\E0\E0OFF.VBS
)
