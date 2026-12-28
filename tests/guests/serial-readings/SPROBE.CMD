@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
set MED=%1:
mode COM2: BAUD=115200 PARITY=N DATA=8 STOP=1 >NUL 2>&1
echo E0 SERIAL BOOT %2>COM2
%MED%\SPROBE.EXE probe
if errorlevel 1 goto fail
if "%2"=="reading" goto done
copy %MED%\PKG\RDCTSER.SYS "%SystemRoot%\system32\drivers\rdctser.sys" >COM2
if errorlevel 1 goto fail
regedit /s %MED%\PKG\RDCTSER.REG
ping -n 6 127.0.0.1 >NUL 2>&1
regedit /s %MED%\SERIAL.REG
ping -n 6 127.0.0.1 >NUL 2>&1
echo E0 SERIAL INSTALLED>COM2
:done
echo E0 SERIAL POWEROFF>COM2
%MED%\RDCOFF.EXE off
if errorlevel 1 goto fail
goto end
:fail
echo E0 SERIAL FAILED>COM2
:end
