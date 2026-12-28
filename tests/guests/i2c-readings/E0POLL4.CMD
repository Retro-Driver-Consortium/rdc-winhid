@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
mode COM1: BAUD=115200 PARITY=N DATA=8 STOP=1 >NUL 2>&1
echo E0 BOOT nt>COM1

:look
set XC=
for %%d in (D E F G H I J K L M) do if exist %%d:\E0LEG.CMD set XC=%%d
if not "%XC%"=="" goto run
ping -n 4 127.0.0.1 >NUL 2>&1
goto look

:run
call %XC%:\E0LEG.CMD %XC%
