@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem E0POLL chains to this script with the test medium's drive letter.
set XC=%1
if exist C:\E0\I95END.OK goto again
if exist %XC%:\PKG\INSTALL.ON goto wizard
if exist C:\E0\I95STG.OK goto reading

echo E0 PHASE 1 stage>COM1
copy /y %XC%:\PKG\PLATDEV.INF C:\WINDOWS\INF\PLATDEV.INF >C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\PKG\PLAT.VXD C:\WINDOWS\INF\PLAT.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\PKG\WIN4G.VXD C:\WINDOWS\INF\WIN4G.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
call %XC%:\E0SEND.BAT staging C:\E0\STAGE.TXT
echo x>C:\E0\I95STG.OK
echo E0 CHECK package-staged PASS>COM1
goto off

:stagefail
call %XC%:\E0SEND.BAT staging C:\E0\STAGE.TXT
echo E0 CHECK package-staged FAIL>COM1
goto off

:wizard
echo E0 RUN hardware-wizard>COM1
rem The wizard may restart the guest. If it does not, shut down so the
rem host can cold-boot the reading with the installed driver.
call %XC%:\E0NAP.BAT xxxxxxxxxxxxxxxxxx
%XC%:\E0CM.EXE tree >C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-after-wizard C:\E0\TREE.TXT
goto off

:reading
echo E0 PHASE 2 gestures>COM1
call %XC%:\E0NAP.BAT xxx
%XC%:\E0CM.EXE tree >C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-reading C:\E0\TREE.TXT
if exist C:\E0\PCIENUM.REG del C:\E0\PCIENUM.REG
if exist C:\E0\PCICLASS.REG del C:\E0\PCICLASS.REG
start /w regedit /e C:\E0\PCIENUM.REG "HKEY_LOCAL_MACHINE\Enum\PCI"
start /w regedit /e C:\E0\PCICLASS.REG "HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\System"
call %XC%:\E0SEND.BAT pci-enum C:\E0\PCIENUM.REG
call %XC%:\E0SEND.BAT pci-class C:\E0\PCICLASS.REG
if exist C:\E0\EVENTS.LOG del C:\E0\EVENTS.LOG
echo E0 PROBE START>COM1
start %XC%:\PKG\RDCPROBE.EXE test C:\E0\EVENTS.LOG 170
call %XC%:\E0NAP.BAT x
@GESTURES@
call %XC%:\E0NAP.BAT xxxxxxxxx
call %XC%:\E0SEND.BAT events C:\E0\EVENTS.LOG
echo x>C:\E0\I95END.OK
echo E0 END>COM1
goto off

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
if exist %XC%:\NOSHEX.FLG goto native95off
rundll32.exe shell32.dll,SHExitWindowsEx 5
goto end

:native95off
echo E0 NATIVE95 shutdown>COM1
start /m RUNDLL.EXE USER.EXE,ExitWindows
exit
:end
