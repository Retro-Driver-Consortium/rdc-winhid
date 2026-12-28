@rem SPDX-License-Identifier: GPL-2.0-or-later
@echo off
rem E0POLL calls this with the read-only medium's drive letter.
set XC=%1
set RS=%XC%:\PKG\RDCSTAGE.EXE
if not exist C:\RDCRIG\NUL md C:\RDCRIG
echo E0 BEGIN @TAG@>COM1
@BODY@
echo E0 END @TAG@>COM1
goto off
:fail
echo E0 ERROR @TAG@>COM1
:off
echo E0 POWEROFF>COM1
@POWER@
