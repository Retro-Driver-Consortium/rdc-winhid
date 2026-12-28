@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Each x in the first argument represents ten seconds.
set IDLEWAIT=
:wait
choice /c:x /t:x,10 /n >NUL
set IDLEWAIT=%IDLEWAIT%x
if not "%IDLEWAIT%"=="%1" goto wait
if not "%2"=="0" choice /c:x /t:x,%2 /n >NUL
C:\E0\IDLE.EXE 0
