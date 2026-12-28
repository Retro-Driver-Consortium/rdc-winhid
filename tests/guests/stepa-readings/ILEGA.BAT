rem SPDX-License-Identifier: GPL-2.0-or-later
@echo off
rem E0POLL calls this as E0LEG.BAT with the medium's drive letter.
set XC=%1
set BOOT=b3
set PRB=%XC%:\PKG\rdcprobe9x.exe
if exist %XC%:\EARLY9X.FLG set PRB=%XC%:\PKG\RDCPROBE.EXE
if exist %XC%:\PKG\INSTALL.ON goto wizard
if exist %XC%:\PKG\UPGRADE.ON goto upgrade
if exist C:\E0\I1.DON goto reading

set BOOT=b1
echo E0 PHASE 1 stage>COM1
set PART=PKG
if exist %XC%:\OLD\PLAT.VXD set PART=OLD
goto files

:upgrade
set BOOT=b2u
echo E0 PHASE 5 upgrade>COM1
set PART=PKG

:files
copy /y %XC%:\%PART%\PLATDEV.INF %windir%\INF\PLATDEV.INF >C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\%PART%\PLAT.VXD %windir%\INF\PLAT.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\%PART%\WIN4G.VXD %windir%\INF\WIN4G.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\%PART%\PLAT.VXD %windir%\SYSTEM\PLAT.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\%PART%\WIN4G.VXD %windir%\SYSTEM\WIN4G.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\%PART%\RDCHID.VXD %windir%\SYSTEM\RDCHID.VXD >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\%PART%\RDCMOU.DRV %windir%\SYSTEM\RDCMOU.DRV >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
copy /y %XC%:\%PART%\RDCWHL.EXE %windir%\SYSTEM\RDCWHL.EXE >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
if "%BOOT%"=="b2u" goto copycf
if "%PART%"=="OLD" goto copycf
if exist %XC%:\EARLY9X.FLG goto copycf
goto copied
:copycf
copy /y %XC%:\%PART%\RDCHCF32.EXE %windir%\SYSTEM\RDCHCF32.EXE >>C:\E0\STAGE.TXT
if errorlevel 1 goto stagefail
:copied
call %XC%:\E0SEND.BAT staging C:\E0\STAGE.TXT
if "%BOOT%"=="b2u" goto upgraded
echo E0 CHECK package-staged PASS>COM1
if exist %XC%:\EARLY9X.FLG goto stageok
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
:stageok
echo x>C:\E0\I1.DON
goto done

:upgraded
echo E0 CHECK upgrade-staged PASS>COM1
goto done

:stagefail
if "%BOOT%"=="b2u" echo E0 CHECK upgrade-staged FAIL>COM1
call %XC%:\E0SEND.BAT staging C:\E0\STAGE.TXT
echo E0 CHECK package-staged FAIL>COM1
goto done

:wizard
set BOOT=b2
rem This boot is reserved for the hardware wizard. If it installs without
rem a restart prompt, power off after giving Plug and Play time to finish.
echo E0 RUN hardware-wizard>COM1
%XC%:\STEPAUX.EXE sleep 180
%XC%:\E0CM.EXE tree >C:\E0\TREE.TXT
call %XC%:\E0SEND.BAT tree-after-wizard C:\E0\TREE.TXT
goto done


:reading
if exist %XC%:\PKG\B3.ON goto absent
if exist %XC%:\PKG\B4.ON goto normal
goto failed

:absent
echo E0 PHASE 3 absent>COM1
%XC%:\STEPAUX.EXE sleep 30
set AT=%XC%:\STEPAUX.EXE
if exist C:\E0\LOAD.RDY del C:\E0\LOAD.RDY
if exist C:\E0\LOAD.END del C:\E0\LOAD.END
if exist C:\E0\ABSENT.LOG del C:\E0\ABSENT.LOG
if exist C:\E0\LOADED.LOG del C:\E0\LOADED.LOG
%AT% present \\.\RDCHID >C:\E0\RDCH.TXT
if not errorlevel 1 goto absentfail
call %XC%:\E0SEND.BAT rdchid-before C:\E0\RDCH.TXT
echo E0 PROBE START>COM1
start %PRB% test C:\E0\ABSENT.LOG 36
%XC%:\STEPAUX.EXE sleep 10
echo E0 WANT gesture tap>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture drag>COM1
%XC%:\STEPAUX.EXE sleep 8
%XC%:\STEPAUX.EXE sleep 20
echo E0 STEP absent-end>COM1
call %XC%:\E0SEND.BAT events-absent C:\E0\ABSENT.LOG
if exist %XC%:\PKG\B3R.ON goto stagerdc
:loadrdc
start /m %AT% load C:\E0\LOAD.RDY C:\E0\LOAD.END >C:\E0\LOAD.TXT
%XC%:\STEPAUX.EXE sleep 10
if not exist C:\E0\LOAD.RDY goto absentfail
%AT% present \\.\RDCHID >C:\E0\RDCH.TXT
if errorlevel 1 goto absentfail
call %XC%:\E0SEND.BAT rdchid-loaded C:\E0\RDCH.TXT
echo E0 STEP loaded>COM1
start %PRB% test C:\E0\LOADED.LOG 36
%XC%:\STEPAUX.EXE sleep 10
echo E0 WANT gesture tap>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture drag>COM1
%XC%:\STEPAUX.EXE sleep 8
%XC%:\STEPAUX.EXE sleep 20
echo E0 STEP loaded-end>COM1
call %XC%:\E0SEND.BAT events C:\E0\LOADED.LOG
if exist %XC%:\PKG\B3R.ON goto register
echo x>C:\E0\LOAD.END
:register
start /w %XC%:\PKG\RDCHCF32.EXE /log C:\E0\HLOG3.TXT
call %XC%:\E0SEND.BAT rdchid-log3 C:\E0\HLOG3.TXT
if exist %XC%:\PKG\B3R.ON goto closeb3
:stagerdc
set RDCLEVEL=1
if exist %XC%:\PKG\DIAG.ON set RDCLEVEL=2
%XC%:\PKG\RDCSTAGE.EXE stage %RDCLEVEL% 0 0 >C:\E0\RDCSTG.TXT
if errorlevel 1 goto registrationfail
%XC%:\PKG\RDCSTAGE.EXE status %RDCLEVEL% 0 0 >>C:\E0\RDCSTG.TXT
if errorlevel 1 goto registrationfail
call %XC%:\E0SEND.BAT rdchid-stage C:\E0\RDCSTG.TXT
echo E0 CHECK rdchid-stage PASS>COM1
if exist %XC%:\PKG\B3R.ON goto loadrdc
goto endb3
:closeb3
echo x>C:\E0\LOAD.END
:endb3
if not exist %XC%:\CTLARM.BAT goto finishb3
set CTLARM=
call %XC%:\CTLARM.BAT
copy /y %XC%:\IDLE.EXE C:\E0\IDLE.EXE >NUL
if errorlevel 1 goto failed
copy /y %XC%:\IDLEBAT.BAT C:\E0\IDLEBAT.BAT >NUL
if errorlevel 1 goto failed
%XC%:\STEPAUX.EXE arm %CTLARM%
if errorlevel 1 goto failed
echo E0 CHECK control-armed PASS>COM1
:finishb3
echo E0 END b3>COM1
goto off

:absentfail
call %XC%:\E0SEND.BAT rdchid-error C:\E0\RDCH.TXT
call %XC%:\E0SEND.BAT rdchid-load C:\E0\LOAD.TXT
echo E0 CHECK dynamic-load FAIL>COM1
echo x>C:\E0\LOAD.END
%XC%:\STEPAUX.EXE sleep 10
goto register
:registrationfail
call %XC%:\E0SEND.BAT rdchid-stage C:\E0\RDCSTG.TXT
goto failed

:normal
echo E0 PHASE 4 normal>COM1
%XC%:\STEPAUX.EXE sleep 30
if not exist %XC%:\PKG\DIAG.ON goto normalprobe
if exist C:\E0\HLOGB.TXT del C:\E0\HLOGB.TXT
start /m /w %XC%:\PKG\RDCHCF32.EXE /log C:\E0\HLOGB.TXT
call %XC%:\E0SEND.BAT rdchid-log-boot C:\E0\HLOGB.TXT
:normalprobe
if exist C:\E0\EVENTS.LOG del C:\E0\EVENTS.LOG
echo E0 PROBE START>COM1
start %PRB% test C:\E0\EVENTS.LOG 104
%XC%:\STEPAUX.EXE sleep 10
echo E0 WANT gesture tap>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture double-tap>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture drag>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture press-and-hold>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture two-finger-tap>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture two-finger-scroll-down>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture two-finger-scroll-up>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture pinch-in>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture pinch-out>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 WANT gesture three-finger-tap>COM1
%XC%:\STEPAUX.EXE sleep 8
%XC%:\STEPAUX.EXE sleep 30
call %XC%:\E0SEND.BAT events C:\E0\EVENTS.LOG
start /w %XC%:\PKG\RDCHCF32.EXE /log C:\E0\HLOG.TXT
call %XC%:\E0SEND.BAT rdchid-log C:\E0\HLOG.TXT
set BOOT=b4
set AT=%XC%:\STEPAUX.EXE
if exist C:\E0\HOLD.LOG del C:\E0\HOLD.LOG
%AT% present \\.\PLAT >C:\E0\PLAT.TXT
call %XC%:\E0SEND.BAT plat-before C:\E0\PLAT.TXT
if exist %XC%:\PKG\HEAVY.ON goto home
%AT% uptime-wait 120 >C:\E0\UPTIME.TXT
if errorlevel 1 goto failed
call %XC%:\E0SEND.BAT uptime-wait C:\E0\UPTIME.TXT
if not exist %XC%:\PKG\DIAG.ON goto home
if exist C:\E0\HLOGU.TXT del C:\E0\HLOGU.TXT
start /m /w %XC%:\PKG\RDCHCF32.EXE /log C:\E0\HLOGU.TXT
call %XC%:\E0SEND.BAT rdchid-log-uptime C:\E0\HLOGU.TXT
:home
rem A relative pointer may sit at the screen edge after the gestures: bring it
rem to the top-left corner before the probe starts, so the held drag can move.
%AT% position >C:\E0\POS.TXT
call %XC%:\E0SEND.BAT position-before-home C:\E0\POS.TXT
echo E0 WANT home>COM1
%XC%:\STEPAUX.EXE sleep 24
%AT% position >C:\E0\POS.TXT
call %XC%:\E0SEND.BAT position-after-home C:\E0\POS.TXT
start %AT% probe C:\E0\HOLD.LOG
%XC%:\STEPAUX.EXE sleep 10
set HOLDTRY=1
:holdtry
echo E0 HOLD attempt %HOLDTRY%>COM1
%AT% position >C:\E0\POS.TXT
call %XC%:\E0SEND.BAT position-before-hold-%HOLDTRY% C:\E0\POS.TXT
if not exist %XC%:\PKG\BLOCKER.ON goto wanthold
if exist C:\E0\BSTART.TXT del C:\E0\BSTART.TXT
if exist C:\E0\BEND.TXT del C:\E0\BEND.TXT
start /m %XC%:\PKG\BLOCK16.EXE 8 log
if errorlevel 1 goto failed
:waitblock
rem COMMAND.COM stays in the DOS VM. Do not call a Win32 helper here.
if not exist C:\E0\BSTART.TXT goto waitblock
if exist C:\E0\BEND.TXT goto failed
:wanthold
echo E0 WANT hold>COM1
%XC%:\STEPAUX.EXE sleep 26
if not exist %XC%:\PKG\BLOCKER.ON goto probeheld
if not exist C:\E0\BEND.TXT goto failed
type C:\E0\BSTART.TXT >C:\E0\BLOCK.TXT
type C:\E0\BEND.TXT >>C:\E0\BLOCK.TXT
call %XC%:\E0SEND.BAT blocker C:\E0\BLOCK.TXT
:probeheld
%AT% position >C:\E0\POS.TXT
call %XC%:\E0SEND.BAT position-after-hold-%HOLDTRY% C:\E0\POS.TXT
set HOLDFAIL=
%AT% held C:\E0\HOLD.LOG >C:\E0\HELD.TXT
if errorlevel 1 set HOLDFAIL=1
find "left=up" < C:\E0\HELD.TXT >NUL
if not errorlevel 1 set HOLDFAIL=1
call %XC%:\E0SEND.BAT held-%HOLDTRY% C:\E0\HELD.TXT
if not "%HOLDFAIL%"=="1" goto holdlog
if exist %XC%:\PKG\BLOCKER.ON goto holdlog
if "%HOLDTRY%"=="4" goto holdlog
echo E0 WANT release>COM1
%XC%:\STEPAUX.EXE sleep 8
if "%HOLDTRY%"=="3" goto holdtry4
if "%HOLDTRY%"=="2" goto holdtry3
set HOLDTRY=2
goto holdtry
:holdtry3
set HOLDTRY=3
goto holdtry
:holdtry4
set HOLDTRY=4
goto holdtry
:holdlog
if exist C:\E0\HLOGH.TXT del C:\E0\HLOGH.TXT
start /m /w %XC%:\PKG\RDCHCF32.EXE /log C:\E0\HLOGH.TXT
if "%HOLDFAIL%"=="1" goto failed
echo E0 STEP held>COM1
echo E0 STEP disable>COM1
rem The tick just before the disable: item 2 measures the release from here.
%AT% held C:\E0\HOLD.LOG >C:\E0\PRE.TXT
%XC%:\E0CM.EXE disable "PCI\VEN_8086&DEV_9D61" >C:\E0\DISABLE.TXT
if errorlevel 1 goto disablefail
if not exist %XC%:\EARLY9X.FLG goto disablelog
find "CM_Disable_DevNode CR 0" < C:\E0\DISABLE.TXT >NUL
if errorlevel 1 goto disablefail
:disablelog
call %XC%:\E0SEND.BAT disable C:\E0\DISABLE.TXT
call %XC%:\E0SEND.BAT predisable C:\E0\PRE.TXT
%AT% sample C:\E0\HOLD.LOG >C:\E0\SAMPLE.TXT
%AT% present \\.\PLAT >C:\E0\PLAT.TXT
echo E0 STEP observed>COM1
call %XC%:\E0SEND.BAT samples C:\E0\SAMPLE.TXT
call %XC%:\E0SEND.BAT hold-events C:\E0\HOLD.LOG
call %XC%:\E0SEND.BAT plat-after C:\E0\PLAT.TXT
echo E0 WANT release>COM1
%XC%:\STEPAUX.EXE sleep 8
echo E0 STEP pre-enable>COM1
%XC%:\STEPAUX.EXE sleep 4
%XC%:\E0CM.EXE enable "PCI\VEN_8086&DEV_9D61" >C:\E0\ENABLE.TXT
if errorlevel 1 goto enablefail
if not exist %XC%:\EARLY9X.FLG goto enablelog
find "CM_Enable_DevNode CR 0" < C:\E0\ENABLE.TXT >NUL
if errorlevel 1 goto enablefail
:enablelog
call %XC%:\E0SEND.BAT enable C:\E0\ENABLE.TXT
%XC%:\STEPAUX.EXE sleep 10
echo E0 STEP enabled>COM1
goto done

:disablefail
if exist %XC%:\EARLY9X.FLG echo E0 CHECK controller-disable FAIL>COM1
call %XC%:\E0SEND.BAT disable C:\E0\DISABLE.TXT
goto failed
:enablefail
if exist %XC%:\EARLY9X.FLG echo E0 CHECK controller-enable FAIL>COM1
call %XC%:\E0SEND.BAT enable C:\E0\ENABLE.TXT
goto failed

:failed
echo E0 CHECK stepa-guest FAIL>COM1
:done
if "%BOOT%"=="b4" call %XC%:\E0SEND.BAT rdchid-log-hold C:\E0\HLOGH.TXT
echo E0 END %BOOT%>COM1
:off
echo E0 POWEROFF>COM1
if exist %XC%:\NOSHEX.FLG goto nativeoff
rundll32.exe shell32.dll,SHExitWindowsEx 5
goto end
:nativeoff
echo E0 NATIVE95 shutdown>COM1
start /m RUNDLL.EXE USER.EXE,ExitWindows
exit
:end
