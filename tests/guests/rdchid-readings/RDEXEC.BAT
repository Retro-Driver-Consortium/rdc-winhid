@rem SPDX-License-Identifier: GPL-2.0-or-later
@echo off
rem %1 labels the invocation. %2 and %3 are the switch and optional path.
rem Keep a space before > so CMD keeps the digit in the serial marker.
@LAUNCH@ C:\RDCRIG\RDCHCF32.EXE %2 %3
if errorlevel 4 goto unexpected
if errorlevel 3 goto incomplete
if errorlevel 2 goto failed
if errorlevel 1 goto refused
echo E0 EXIT %1 =0 >COM1
goto end
:refused
echo E0 EXIT %1 =1 >COM1
goto end
:failed
echo E0 EXIT %1 =2 >COM1
goto end
:incomplete
echo E0 EXIT %1 =3 >COM1
goto end
:unexpected
echo E0 EXIT %1 =255 >COM1
:end
