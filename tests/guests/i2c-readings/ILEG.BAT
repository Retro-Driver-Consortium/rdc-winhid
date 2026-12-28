@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem E0POLL calls this as E0LEG.BAT with the medium's drive letter.
set XC=%1
if exist C:\E0\I2.DON goto again
if exist %XC%:\PKG\INSTALL.ON goto wizard
if exist C:\E0\I1.DON goto phase2

echo E0 PHASE 1 stage>COM1
copy /y %XC%:\PKG\PLATDEV.INF %windir%\INF\PLATDEV.INF >C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\PKG\PLAT.VXD %windir%\INF\PLAT.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\PKG\WIN4G.VXD %windir%\INF\WIN4G.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
rem Replay PLATMOU.PS2 on the existing PS/2 node. QEMU already has IRQ 12.
copy /y %XC%:\PKG\PLAT.VXD %windir%\SYSTEM\PLAT.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\PKG\PLATMOU.DRV %windir%\SYSTEM\PLATMOU.DRV >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\PKG\PLATWHL.EXE %windir%\SYSTEM\PLATWHL.EXE >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
%XC%:\IMOUSE.EXE stage >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
call %XC%:\E0SEND.BAT staging C:\E0\STAGE.TXT
echo E0 CHECK package-staged PASS>COM1
rem The first boot's wizard may have left an unbound devnode. Remove it
rem without rescanning so the next boot searches the staged driver files.
find /i "DEV_31AC" < %XC%:\PKG\HWID.TXT >NUL
if errorlevel 1 goto remove9d
%XC%:\E0CM.EXE remove "PCI\VEN_8086&DEV_31AC" >C:\E0\REMOVE.TXT
goto staged
:remove9d
%XC%:\E0CM.EXE remove "PCI\VEN_8086&DEV_9D61" >C:\E0\REMOVE.TXT
:staged
call %XC%:\E0SEND.BAT remove-unbound C:\E0\REMOVE.TXT
%XC%:\E0CM.EXE tree >C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-after-stage C:\E0\TREE.TXT
echo x>C:\E0\I1.DON
goto off

:stagefail
call %XC%:\E0SEND.BAT staging C:\E0\STAGE.TXT
echo E0 CHECK package-staged FAIL>COM1
goto off

:wizard
rem This boot is reserved for the hardware wizard. If it installs without
rem a restart prompt, power off after giving Plug and Play time to finish.
echo E0 RUN hardware-wizard>COM1
call %XC%:\E0NAP.BAT xxxxxxxxxxxxxxxxxx
%XC%:\E0CM.EXE tree >C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-after-wizard C:\E0\TREE.TXT
goto off

:phase2
echo E0 PHASE 2 gestures>COM1
rem Give a late wizard and its restart question time to claim the screen.
call %XC%:\E0NAP.BAT xxx
%XC%:\IMOUSE.EXE status >C:\E0\MOUSE.TXT
if errorlevel 1 goto mousefail
call %XC%:\E0SEND.BAT mouse-binding C:\E0\MOUSE.TXT
echo E0 CHECK mouse-binding PASS>COM1
rem Setup normally starts the wheel helper through WIN.INI.
start %windir%\SYSTEM\PLATWHL.EXE
%XC%:\E0CM.EXE tree >C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-reading C:\E0\TREE.TXT
if exist C:\E0\PCIENUM.REG del C:\E0\PCIENUM.REG
start /w regedit /e C:\E0\PCIENUM.REG "HKEY_LOCAL_MACHINE\Enum\PCI"
call %XC%:\E0SEND.BAT pci-enum C:\E0\PCIENUM.REG
if exist C:\E0\EVENTS.LOG del C:\E0\EVENTS.LOG
echo E0 PROBE START>COM1
start %XC%:\PKG\rdcprobe9x.exe test C:\E0\EVENTS.LOG 170
call %XC%:\E0NAP.BAT x
echo E0 WANT gesture tap>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture double-tap>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture drag>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture press-and-hold>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture two-finger-tap>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture two-finger-scroll-down>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture two-finger-scroll-up>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture pinch-in>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture pinch-out>COM1
choice /c:x /t:x,8 /n >NUL
echo E0 WANT gesture three-finger-tap>COM1
call %XC%:\E0NAP.BAT xxxxxxxxxxx
call %XC%:\E0SEND.BAT events C:\E0\EVENTS.LOG
echo x>C:\E0\I2.DON
echo E0 END>COM1
goto off

:mousefail
call %XC%:\E0SEND.BAT mouse-binding C:\E0\MOUSE.TXT
echo E0 CHECK mouse-binding FAIL>COM1
goto off

:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
