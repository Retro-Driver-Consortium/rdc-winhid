@echo off
rem TLEG.CMD - the guest side of the RDCTOUCH.SYS readings on Windows 2000, XP,
rem Vista and 7 x86. Put on the medium as E0LEG.CMD and run by E0POLL.CMD at
rem every logon, %1 the medium's drive letter. One phase a start, by the
rem marker files in C:\E0 (tests/guests/README.md's poller). The guest only
rem reports, on COM1; the host plugs the usb-mtouch and plays the gestures.
rem
rem   phase 1  the in-box binding read, then the test INF put on the touch
rem            device and the pen (TDEVINST.EXE, UpdateDriverForPlugAndPlayDevices)
rem   phase 2  RDCTOUCH.SYS bound: rdcprobe caps, then the test window with
rem            every gesture of gestures.txt played by the host (TouchNative automatic)
rem   phase 3  TouchNative 2 (translate mode): gestures, control and
rem            troubleshooting functions, then the pen
rem   phase 4  END
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
set "XCM=%XC%:\E0CM.EXE"
set "XP=%XC%:\PKG"
if exist %XL%\P4.ON goto again
if exist %XL%\P3.ON goto ph3
if exist %XL%\P2.ON goto ph2

echo x>%XL%\P2.ON
echo E0 PHASE 1 install>COM1
ver>%XL%\VER.TXT
call :send ver %XL%\VER.TXT
cscript //nologo %XC%:\E0LIST.VBS os >%XL%\OS.TXT 2>&1
call :send os %XL%\OS.TXT
echo E0 WANT quiet>COM1
ping -n 31 127.0.0.1 >NUL 2>&1
rem the touch device and the pen plugged: Windows' own HID driver takes them
echo E0 WANT plug mtouch>COM1
echo E0 WANT plug mpen>COM1
ping -n 91 127.0.0.1 >NUL 2>&1
"%XCM%" tree >%XL%\TREE0.TXT 2>&1
call :send tree-inbox %XL%\TREE0.TXT
echo E0 RUN install>COM1
"%XP%\TDEVINST.EXE" "USB\VID_1209&PID_0005" "%XP%\RDCTOUCH-TEST.INF" >%XL%\INST1.TXT 2>&1
>COM1 echo E0 EXIT install %ERRORLEVEL%
call :send install-touch %XL%\INST1.TXT
"%XP%\TDEVINST.EXE" "USB\VID_1209&PID_0006" "%XP%\RDCTOUCH-TEST.INF" >%XL%\INST2.TXT 2>&1
>COM1 echo E0 EXIT install-pen %ERRORLEVEL%
call :send install-pen %XL%\INST2.TXT
ping -n 61 127.0.0.1 >NUL 2>&1
"%XCM%" tree >%XL%\TREE1.TXT 2>&1
call :send tree-after-install %XL%\TREE1.TXT
if exist %SystemRoot%\System32\drivers\rdctouch.sys (
    echo E0 CHECK driver-file PASS>COM1
) else (
    echo E0 CHECK driver-file FAIL no rdctouch.sys in System32\drivers>COM1
)
goto off

:ph2
echo x>%XL%\P3.ON
echo E0 PHASE 2 native>COM1
echo E0 WANT plug mtouch>COM1
ping -n 91 127.0.0.1 >NUL 2>&1
"%XCM%" tree >%XL%\TREE2.TXT 2>&1
call :send tree-bound %XL%\TREE2.TXT
call :caps caps-auto
call :gestures auto
goto off

:ph3
echo x>%XL%\P4.ON
echo E0 PHASE 3 translate>COM1
regedit /s %XC%:\TNAT2.REG
>COM1 echo E0 EXIT touchnative2 %ERRORLEVEL%
echo E0 WANT plug mtouch>COM1
ping -n 91 127.0.0.1 >NUL 2>&1
"%XP%\TDEVINST.EXE" "USB\VID_1209&PID_0005" >%XL%\REF3.TXT 2>&1
>COM1 echo E0 EXIT refresh-touch %ERRORLEVEL%
call :send refresh-touch %XL%\REF3.TXT
ping -n 61 127.0.0.1 >NUL 2>&1
"%XCM%" tree >%XL%\TREE3.TXT 2>&1
call :send tree-translate %XL%\TREE3.TXT
call :caps caps-translate
call :gestures translate
call :control
echo E0 WANT unplug mtouch>COM1
ping -n 11 127.0.0.1 >NUL 2>&1
echo E0 WANT plug mpen>COM1
ping -n 91 127.0.0.1 >NUL 2>&1
"%XP%\TDEVINST.EXE" "USB\VID_1209&PID_0006" >%XL%\REF4.TXT 2>&1
>COM1 echo E0 EXIT refresh-pen %ERRORLEVEL%
call :send refresh-pen %XL%\REF4.TXT
ping -n 61 127.0.0.1 >NUL 2>&1
call :caps caps-pen
call :freshlog %XL%\events-pen.log
if errorlevel 1 goto pen_missing
start "" "%XP%\rdcprobe.exe" test %XL%\events-pen.log 60
call :windowready %XL%\events-pen.log
if errorlevel 1 goto pen_missing
echo E0 WANT gesture pen-hover-and-tap>COM1
ping -n 11 127.0.0.1 >NUL 2>&1
ping -n 61 127.0.0.1 >NUL 2>&1
call :send events-pen %XL%\events-pen.log
goto pen_end
:pen_missing
call :missing events-pen %XL%\events-pen.log
>COM1 echo E0 EXIT events-pen 1
:pen_end
echo E0 END>COM1
goto off

:caps
"%XP%\rdcprobe.exe" caps %XL%\%1.log >%XL%\%1.out 2>&1
>COM1 echo E0 EXIT %1 %ERRORLEVEL%
call :send %1 %XL%\%1.log
call :send %1-out %XL%\%1.out
goto :eof

rem the control device (record 0002 section 23) and the troubleshooting
rem functions (section 24), on the bound touch device
:control
call :freshlog %XL%\CTL1.TXT
if errorlevel 1 goto ctlheld_failed
start "" /b "%XP%\rdcprobe.exe" ctlheld 30 >%XL%\CTL1.TXT 2>&1
call :windowready %XL%\CTL1.TXT
set "held_ready=%ERRORLEVEL%"
if "%held_ready%"=="0" echo E0 WANT gesture press-and-hold>COM1
call :windowline %XL%\CTL1.TXT "RESULT rdcprobe ctl PASS held" 35 "RESULT rdcprobe ctl FAIL held"
if errorlevel 1 goto ctlheld_failed
if not "%held_ready%"=="0" goto ctlheld_failed
>COM1 echo E0 EXIT ctlheld 0
goto ctlheld_report
:ctlheld_failed
>COM1 echo E0 EXIT ctlheld 1
:ctlheld_report
call :send ctl-held %XL%\CTL1.TXT
"%XP%\rdcprobe.exe" ctldeny >%XL%\CTL2.TXT 2>&1
>COM1 echo E0 EXIT ctldeny %ERRORLEVEL%
call :send ctldeny %XL%\CTL2.TXT
call :hold off 0 left CTL3.TXT
call :hold on 1 right CTL4.TXT
"%XP%\rdcprobe.exe" level 2 >%XL%\DIAG1.TXT 2>&1
set "diag_rc=%ERRORLEVEL%"
>COM1 echo E0 EXIT level2 %diag_rc%
if not "%diag_rc%"=="0" goto diag_failed
if exist %XL%\events-diag.log del %XL%\events-diag.log
if exist %XL%\events-diag.log goto diag_failed
start "" "%XP%\rdcprobe.exe" test %XL%\events-diag.log 20
call :windowready %XL%\events-diag.log
if errorlevel 1 goto diag_failed
rem The diagnostic marker exit line is a draft.
"%XP%\rdcprobe.exe" diag mark 1209 0005 >>%XL%\DIAG1.TXT 2>&1
set "diag_rc=%ERRORLEVEL%"
>COM1 echo E0 EXIT diag-mark %diag_rc%
if not "%diag_rc%"=="0" goto diag_failed
echo E0 WANT gesture tap>COM1
ping -n 8 127.0.0.1 >NUL 2>&1
echo E0 WANT gesture pinch-out>COM1
ping -n 8 127.0.0.1 >NUL 2>&1
"%XP%\rdcprobe.exe" diag 1209 0005 >>%XL%\DIAG1.TXT 2>&1
>COM1 echo E0 EXIT diag %ERRORLEVEL%
goto diag_restore
:diag_failed
>COM1 echo E0 EXIT diag 1
:diag_restore
"%XP%\rdcprobe.exe" level 1 >>%XL%\DIAG1.TXT 2>&1
>COM1 echo E0 EXIT level1 %ERRORLEVEL%
call :send diag %XL%\DIAG1.TXT
rem The probe requests both hotplug actions while holding the retired handle.
"%XP%\rdcprobe.exe" ctlreplug 100 COM1 >%XL%\CTL5.TXT 2>&1
set "replug_rc=%ERRORLEVEL%"
>COM1 echo E0 EXIT ctl-replug %replug_rc%
set "replug_result=FAIL"
if "%replug_rc%"=="0" set "replug_result=PASS"
>COM1 echo E0 CHECK ctl-replug %replug_result%
call :send ctl-replug %XL%\CTL5.TXT
"%XP%\rdcprobe.exe" ctlpresent >%XL%\CTL6.TXT 2>&1
if errorlevel 1 goto ctl_after_replug
call :read_loadmark before_load %XL%\LOAD1.TXT
echo E0 WANT unplug mtouch>COM1
"%XP%\rdcprobe.exe" ctlwaitgone 15 >>%XL%\CTL6.TXT 2>&1
if errorlevel 1 goto ctl_after_replug
rem The control link can disappear before Plug and Play finishes removal.
call :wait_touch_removed
if errorlevel 1 (
    >COM1 echo E0 CHECK unplug-loaded %removal_result%
) else (
    call :sample_touch_service
)
call :send tree-after-unplug %XL%\TREE4.TXT
echo E0 WANT plug mtouch>COM1
"%XP%\rdcprobe.exe" ctl 5 60 >>%XL%\CTL6.TXT 2>&1
set "ctl_rc=%ERRORLEVEL%"
call :wait_replug_tree
>COM1 echo E0 CHECK replug-tree %tree_result%
call :read_loadmark after_load %XL%\LOAD2.TXT
call :check_same_load
call :send loadmark-before %XL%\LOAD1.TXT
call :send loadmark-after %XL%\LOAD2.TXT
>COM1 echo E0 EXIT ctl-after-replug %ctl_rc%
goto ctl_replug_logs

:ctl_after_replug
>COM1 echo E0 EXIT ctl-after-replug %ERRORLEVEL%
>COM1 echo E0 CHECK same-load FAIL replug-skipped
"%XP%\rdcprobe.exe" runwait 20 "%XL%\TREE5.TXT" "%XCM%" tree
if "%ERRORLEVEL%"=="124" (
    >COM1 echo E0 CHECK replug-tree FAIL tree-timeout
) else if not "%ERRORLEVEL%"=="0" (
    >COM1 echo E0 CHECK replug-tree FAIL tree-command
)
:ctl_replug_logs
call :send ctl-after-replug %XL%\CTL6.TXT
call :send tree-after-replug %XL%\TREE5.TXT
goto :eof

:read_loadmark
set "%~1="
"%XP%\rdcprobe.exe" loadmark >"%~2" 2>&1
if not "%ERRORLEVEL%"=="0" exit /b 1
for /f "tokens=2" %%i in ('findstr /r /x /c:"loadmark [0-9][0-9]*" "%~2"') do set "%~1=%%i"
exit /b 0

:check_same_load
set "load_result=FAIL before-marker"
if not defined before_load goto report_same_load
set "load_result=FAIL after-marker"
if not defined after_load goto report_same_load
rem Compare padded unsigned indices without cmd.exe's signed integer conversion.
set "before_load=0000000000%before_load%"
set "after_load=0000000000%after_load%"
set "load_result=FAIL index-not-increased"
if "n%after_load:~-10%" LEQ "n%before_load:~-10%" goto report_same_load
set "load_result=PASS"
:report_same_load
>COM1 echo E0 CHECK same-load %load_result%
goto :eof

:wait_touch_removed
set "removal_result=FAIL removal-not-finished"
for /l %%i in (1,1,30) do (
    "%XP%\rdcprobe.exe" runwait 20 "%XL%\TREE4.TXT" "%XCM%" tree
    if errorlevel 124 if not errorlevel 125 goto removal_tree_timeout
    if errorlevel 1 goto removal_tree_failed
    if not errorlevel 0 goto removal_tree_failed
    findstr /i /l /c:"VID_1209&PID_0005" %XL%\TREE4.TXT >NUL 2>&1
    if not errorlevel 2 if errorlevel 1 exit /b 0
    ping -n 2 127.0.0.1 >NUL 2>&1
)
exit /b 1

:removal_tree_failed
set "removal_result=FAIL tree-command"
exit /b 1

:removal_tree_timeout
set "removal_result=FAIL tree-timeout"
exit /b 1

:sample_touch_service
rem The native image stays loaded after the last touch device leaves (record 0002, 6.3).
set "unplug_result=PASS"
type NUL >%XL%\SC1.TXT
for /l %%i in (1,1,6) do (
    if not "%%i"=="1" (
        ping -n 2 127.0.0.1 >NUL 2>&1
    )
    sc query rdctouch >%XL%\SCREAD.TXT 2>&1
    if errorlevel 1 set "unplug_result=FAIL not-running"
    findstr /l /c:"RUNNING" %XL%\SCREAD.TXT >NUL 2>&1
    if errorlevel 1 set "unplug_result=FAIL not-running"
    type %XL%\SCREAD.TXT >>%XL%\SC1.TXT
)
>COM1 echo E0 CHECK unplug-loaded %unplug_result%
call :send sc-after-unplug %XL%\SC1.TXT
goto :eof

:wait_replug_tree
call :tree_seconds
set "tree_start=%tree_now%"
set "tree_result=FAIL tree-deadline"
for /l %%i in (1,1,30) do (
    call :replug_tree_budget
    if errorlevel 1 exit /b 1
    call :check_replug_tree
    if errorlevel 2 exit /b 1
    if not errorlevel 1 exit /b 0
    ping -n 2 127.0.0.1 >NUL 2>&1
)
exit /b 1

:tree_seconds
for /f "tokens=1-3 delims=:., " %%a in ("%TIME: =0%") do set /a "tree_now=3600*(1%%a-100)+60*(1%%b-100)+1%%c-100"
goto :eof

:replug_tree_budget
rem Cap each tree call at 20 s and include time spent in it in the 30 s poll.
call :tree_seconds
set /a "tree_limit=30-(tree_now-tree_start+86400)%%86400"
if %tree_limit% LEQ 0 exit /b 1
if %tree_limit% GTR 20 set "tree_limit=20"
exit /b 0

:check_replug_tree
set "tree_result=FAIL tree-command"
"%XP%\rdcprobe.exe" runwait %tree_limit% "%XL%\TREE5.TXT" "%XCM%" tree
if "%ERRORLEVEL%"=="124" (
    set "tree_result=FAIL tree-timeout"
    exit /b 2
)
if not "%ERRORLEVEL%"=="0" exit /b 2
call :check_touch_node USB "USB.VID_1209&PID_0005[^0-9A-Z&]"
if errorlevel 1 exit /b %ERRORLEVEL%
for %%c in (01 02 03 04) do (
    call :check_touch_node COL%%c "HID.VID_1209&PID_0005&COL%%c[^0-9A-Z&]"
    if errorlevel 2 exit /b 2
    if errorlevel 1 exit /b 1
)
set "tree_result=PASS"
exit /b 0

:check_touch_node
rem The dot matches the separator after the enumerator in the instance ID.
findstr /i /r /c:" | %~2" %XL%\TREE5.TXT >%XL%\TOUCH5.TXT 2>NUL
if errorlevel 2 goto tree_filter_failed
if errorlevel 1 (
    set "tree_result=FAIL missing %~1"
    exit /b 1
)
findstr /v /l /c:" | problem=0 |" %XL%\TOUCH5.TXT >NUL 2>&1
if errorlevel 2 goto tree_filter_failed
if not errorlevel 1 goto tree_node_problem
exit /b 0

:tree_node_problem
set "tree_result=FAIL problem %~1"
exit /b 1

:tree_filter_failed
set "tree_result=FAIL tree-filter"
exit /b 2

:hold
"%XP%\rdcprobe.exe" ctlset TouchHold %2 >%XL%\%4 2>&1
set "hold_rc=%ERRORLEVEL%"
>COM1 echo E0 EXIT ctlset-hold-%1 %hold_rc%
call :send ctlset-hold-%1 %XL%\%4
if not "%hold_rc%"=="0" goto hold_failed
call :freshlog %XL%\events-hold%1.log
if errorlevel 1 goto hold_failed
start "" "%XP%\rdcprobe.exe" testhold %XL%\events-hold%1.log 40
call :windowready %XL%\events-hold%1.log
if errorlevel 1 goto hold_failed
echo E0 WANT gesture press-and-hold>COM1
call :windowline %XL%\events-hold%1.log done 45
if errorlevel 1 goto hold_failed
call :send events-hold%1 %XL%\events-hold%1.log
"%XP%\rdcprobe.exe" checkhold %XL%\events-hold%1.log %3 >COM1 2>&1
>COM1 echo E0 EXIT hold%1-buttons %ERRORLEVEL%
goto :eof
:hold_failed
>COM1 echo E0 EXIT hold%1-buttons 1
goto :eof

rem the test window up for 170 s, every gesture (three-finger-left last) played by the host
:gestures
call :freshlog %XL%\events-%1.log
if errorlevel 1 goto gestures_missing
start "" "%XP%\rdcprobe.exe" test %XL%\events-%1.log 170
call :windowready %XL%\events-%1.log
if errorlevel 1 goto gestures_missing
for %%g in (tap double-tap drag press-and-hold two-finger-tap two-finger-scroll-down two-finger-scroll-up pinch-in pinch-out three-finger-tap four-finger-tap three-finger-left) do call :one %%g
ping -n 91 127.0.0.1 >NUL 2>&1
call :send events-%1 %XL%\events-%1.log
goto :eof
:gestures_missing
call :missing events-%1 %XL%\events-%1.log
>COM1 echo E0 EXIT events-%1 1
goto :eof

:freshlog
if exist "%~1" del "%~1"
if exist "%~1" exit /b 1
exit /b 0

:windowready
call :windowline "%~1" ready 10
exit /b %ERRORLEVEL%

:windowline
for /l %%i in (1,1,%3) do (
    findstr /x /c:"%~2" "%~1" >NUL 2>&1 && exit /b 0
    if not "%~4"=="" findstr /x /c:"%~4" "%~1" >NUL 2>&1 && exit /b 1
    ping -n 2 127.0.0.1 >NUL 2>&1
)
exit /b 1

:one
echo E0 WANT gesture %1>COM1
ping -n 8 127.0.0.1 >NUL 2>&1
goto :eof

:send
if not exist "%~2" goto missing
echo E0 LOG-BEGIN %1>COM1
type "%~2">COM1
echo.>COM1
echo E0 LOG-END %1>COM1
goto :eof

:missing
echo E0 LOG-MISSING %1 %2>COM1
goto :eof

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
if exist %SystemRoot%\system32\shutdown.exe (
    shutdown -s -f -t 0
) else (
    cscript //nologo C:\E0\E0OFF.VBS
)
:end
