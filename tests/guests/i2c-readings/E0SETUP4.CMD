@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
mode COM1: BAUD=115200 PARITY=N DATA=8 STOP=1 >NUL 2>&1
md C:\E0 >NUL 2>&1
copy %1:\E0POLL4.CMD C:\E0\E0POLL4.CMD >NUL
if not exist C:\E0\E0POLL4.CMD echo E0 NOTE copy-failed>COM1
if not exist C:\E0\E0POLL4.CMD goto fail
if not exist %1:\E0SETNT4.REG echo E0 NOTE no-reg-file %1>COM1
if not exist %1:\E0SETNT4.REG goto fail
regedit /s %1:\E0SETNT4.REG
ping -n 6 127.0.0.1 >NUL 2>&1
echo E0 SETUP OK nt>COM1
goto end

:fail
echo E0 SETUP FAIL nt>COM1
:end
