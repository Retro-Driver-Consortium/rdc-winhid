@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
setlocal EnableExtensions
set "XC=%~1:"
set "PKG=%XC%\PKG"
set "CL=%PKG%\CLIENTLG.EXE"
set "CF=%PKG%\RDCHCF32.EXE"
ver >COM1
if exist %XC%\SERIAL.ON goto serial
if exist C:\E0\CLDONE.ON goto failed
if exist C:\E0\CLBOOT.ON goto measure
echo E0 PHASE 1 install>COM1
echo E0 WANT quiet>COM1
ping -n 31 127.0.0.1 >NUL
echo E0 WANT plug mtouch>COM1
ping -n 91 127.0.0.1 >NUL
"%PKG%\TDEVINST.EXE" "USB\VID_1209&PID_0005" "%PKG%\RDCTOUCH-TEST.INF" >C:\E0\CLINST.TXT 2>&1
set "RC=%ERRORLEVEL%"
type C:\E0\CLINST.TXT >COM1
echo E0 CLIENT install-exit %RC%>COM1
if not "%RC%"=="0" if not "%RC%"=="3" goto failed
if not exist "%SystemRoot%\System32\drivers\rdctouch.sys" goto failed
rem The service AddReg seeds Parameters. Leave the first-use Calibration tree absent.
"%CL%" xp-install-check >COM1
if errorlevel 1 goto failed
echo E0 CLIENT installed>COM1
echo x>C:\E0\CLBOOT.ON
goto off

:measure
echo x>C:\E0\CLDONE.ON
echo E0 PHASE 2 measure>COM1
echo E0 WANT plug mtouch>COM1
ping -n 91 127.0.0.1 >NUL
"%CL%" run "%CF%" CALIBRATE >COM1
if errorlevel 1 goto failed
"%CL%" usbnt captured >COM1
if errorlevel 1 goto failed
echo E0 CLIENT want tap>COM1
ping -n 15 127.0.0.1 >NUL
"%CL%" cursor fitted >COM1
md C:\E0\CLSNAP
start "" /wait "%CF%" /snapshot C:\E0\CLSNAP
"%CL%" snapshot C:\E0\CLSNAP >COM1
if errorlevel 1 goto failed
goto done

:serial
echo E0 PHASE 1 serial>COM1
"%CL%" serial-setup >COM1
if errorlevel 1 goto failed
"%CL%" serial-uart >COM1
start "" "%PKG%\RDCHMON.EXE"
ping -n 15 127.0.0.1 >NUL
tasklist /FI "IMAGENAME eq RDCHMON.EXE" /V >C:\E0\CLMON.TXT 2>&1
type C:\E0\CLMON.TXT >COM1
"%CL%" serial-probe >COM1
"%CL%" run "%CF%" CALIBRATE >COM1
if errorlevel 1 goto failed
"%CL%" serial serial-fit >COM1
if errorlevel 1 goto failed
echo E0 CLIENT want tap>COM1
ping -n 15 127.0.0.1 >NUL
"%CL%" cursor fitted >COM1
goto done

:failed
echo E0 CLIENT failed>COM1
:done
echo E0 END>COM1
:off
echo E0 POWEROFF>COM1
shutdown /s /t 0 /f
