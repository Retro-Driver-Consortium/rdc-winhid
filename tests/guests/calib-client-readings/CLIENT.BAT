@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
set XC=%1
set XV=0.1.8.0
set CL=%XC%:\PKG\CLIENTLG.EXE
set CF=%XC%:\PKG\RDCHCF32.EXE
set CS=phase
if exist C:\E0\CLDONE.ON goto failed
if exist C:\E0\CLBOOT.ON goto measure
echo E0 PHASE 1 install>COM1
call %XC%:\T9LEG2.BAT head
set CS=seed
%CL% seed %XC%:\CAL.IN>C:\E0\CLSEED.TXT
if errorlevel 1 goto failed
type C:\E0\CLSEED.TXT>COM1
echo E0 WANT plug mtouch>COM1
%XC%:\RDSLEEP.EXE 150
set CS=install-job
if not exist %XC%:\T9REG.EXE goto failed
call %XC%:\T9LEG2.BAT install USB\VID_1209&PID_0005 1
%XC%:\RDSLEEP.EXE 90
call %XC%:\T9LEG2.BAT state installed
if not exist C:\E0\R1.TXT goto failed
find "RESULT installed" C:\E0\R1.TXT>NUL
if errorlevel 1 goto failed
echo E0 CLIENT installed>COM1
echo x>C:\E0\CLBOOT.ON
goto off

:measure
echo x>C:\E0\CLDONE.ON
echo E0 PHASE 2 measure>COM1
echo E0 WANT plug mtouch>COM1
%XC%:\RDSLEEP.EXE 90
call %XC%:\T9LEG2.BAT state bound
start /w %CF% /report C:\E0\CLSTAT.TXT
call %XC%:\E0EXIT.BAT pre-cal-report
set CS=CALIBRATE
call %XC%:\CLRUN.BAT CALIBRATE
if not exist C:\E0\CLPASS.ON goto failed
set CS=capture-record
%CL% usb9 captured>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
echo E0 CLIENT want tap>COM1
%XC%:\RDSLEEP.EXE 15
set CS=fitted-cursor
%CL% cursor fitted>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
md C:\E0\CLSNAP
start /w %CF% /snapshot C:\E0\CLSNAP
set CS=snapshot
%CL% snapshot C:\E0\CLSNAP>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
set CS=damage-record
%CL% usb9 damaged>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
set CS=REPAIR
call %XC%:\CLRUN.BAT REPAIR
if not exist C:\E0\CLPASS.ON goto failed
set CS=repair-record
%CL% usb9 repaired>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
set CS=mouse-before
%CL% cursor mouse-before>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
echo E0 CLIENT want mouse>COM1
%XC%:\RDSLEEP.EXE 15
set CS=mouse-after
%CL% cursor mouse-after>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
set CS=RESET
call %XC%:\CLRUN.BAT RESET
if not exist C:\E0\CLPASS.ON goto failed
set CS=reset-record
%CL% usb9 reset>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
echo E0 CLIENT want tap>COM1
%XC%:\RDSLEEP.EXE 15
set CS=reset-cursor
%CL% cursor reset>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
md C:\E0\CLRST
start /w %CF% /snapshot C:\E0\CLRST
set CS=reset-snapshot
%CL% snapshot C:\E0\CLRST>C:\E0\CLOUT.TXT
if errorlevel 1 goto failed
type C:\E0\CLOUT.TXT>COM1
echo E0 END>COM1
goto off

:failed
echo E0 CLIENT failed %CS%>COM1
echo E0 END>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
