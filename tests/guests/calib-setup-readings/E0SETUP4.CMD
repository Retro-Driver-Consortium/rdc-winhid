@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
mode COM1: BAUD=115200 PARITY=N DATA=8 STOP=1 >NUL 2>&1
md C:\E0 >NUL 2>&1
copy %1:\SETUPLG.EXE C:\E0\SETUPLG.EXE >NUL
copy %1:\RDCOFF.EXE C:\E0\RDCOFF.EXE >NUL
copy %1:\PLATI2C.SYS "%SystemRoot%\system32\drivers\plati2c.sys" >NUL
if errorlevel 1 goto fail
regedit /s %1:\PLATI2C.REG
C:\E0\SETUPLG.EXE arm
if errorlevel 1 goto fail
echo E0 SETUP OK nt>COM1
goto end
:fail
echo E0 SETUP FAIL nt>COM1
:end
