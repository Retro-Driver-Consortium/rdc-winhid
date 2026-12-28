@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
set XC=%1
set XV=0.1.8.0
if exist C:\E0\CALDONE.ON goto failed
if exist C:\E0\CALBOOT.ON goto measure
echo E0 PHASE 1 install>COM1
call %XC%:\T9LEG2.BAT head
%XC%:\PKG\CALGUEST.EXE seed %XC%:\CAL.IN>C:\E0\CAL.TXT
if errorlevel 1 goto failed
type C:\E0\CAL.TXT>COM1
echo E0 WANT plug mtouch>COM1
%XC%:\RDSLEEP.EXE 150
call %XC%:\T9LEG2.BAT state inbox
echo E0 RUN install>COM1
call %XC%:\T9LEG2.BAT install USB\VID_1209&PID_0005 1
%XC%:\RDSLEEP.EXE 90
call %XC%:\T9LEG2.BAT state installed
if not exist C:\E0\R1.TXT goto failed
find "RESULT installed" C:\E0\R1.TXT>NUL
if errorlevel 1 goto failed
if not exist %windir%\SYSTEM32\DRIVERS\RDCTOUCH.SYS goto failed
echo E0 CAL installed>COM1
echo x>C:\E0\CALBOOT.ON
goto off

:measure
echo x>C:\E0\CALDONE.ON
echo E0 PHASE 2 measure>COM1
echo E0 WANT plug mtouch>COM1
%XC%:\RDSLEEP.EXE 90
call %XC%:\T9LEG2.BAT state bound
%XC%:\PKG\CALGUEST.EXE cursor before>C:\E0\CURSOR.TXT
if errorlevel 1 goto failed
type C:\E0\CURSOR.TXT>COM1
echo E0 WANT cal-touch left>COM1
%XC%:\RDSLEEP.EXE 15
%XC%:\PKG\CALGUEST.EXE cursor left>C:\E0\CURSOR.TXT
if errorlevel 1 goto failed
type C:\E0\CURSOR.TXT>COM1
echo E0 WANT cal-touch right>COM1
%XC%:\RDSLEEP.EXE 15
%XC%:\PKG\CALGUEST.EXE cursor right>C:\E0\CURSOR.TXT
if errorlevel 1 goto failed
type C:\E0\CURSOR.TXT>COM1
if exist C:\E0\CALS\NUL goto failed
md C:\E0\CALS
start /w %XC%:\PKG\RDCHCF32.EXE /snapshot C:\E0\CALS
call %XC%:\E0EXIT.BAT snapshot
%XC%:\PKG\CALGUEST.EXE snapshot C:\E0\CALS>C:\E0\SNAPHEX.TXT
if errorlevel 1 goto failed
type C:\E0\SNAPHEX.TXT>COM1
echo E0 END>COM1
goto off

:failed
echo E0 CAL failed>COM1
echo E0 END>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
