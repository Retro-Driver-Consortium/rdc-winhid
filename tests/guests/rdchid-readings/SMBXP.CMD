@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
setlocal EnableExtensions
set "MED=%~1:"
set "PKG=%MED%\PKG"
set "CM=%PKG%\E0CM.EXE"
set "RS=%PKG%\RDCSTAGE.EXE"
set "PCI=PCI\VEN_8086&DEV_2930"
set "PARAMS=HKLM\SYSTEM\CurrentControlSet\Services\rdcsmb\Parameters"
set "PHASE=@PHASE@"
echo E0 BEGIN %PHASE%>COM1
if "%PHASE%"=="install" goto install

rem Mode 2 without an address override first waits for mouse IDs.
rem The generic PS/2 ID is unlisted, so the timeout permits the probe.
ping -n 22 127.0.0.1 >NUL
if "%PHASE%"=="after" goto after
call :controller controller
if errorlevel 1 goto fail
reg query "%PARAMS%" >C:\E0\SMBREG.TXT 2>&1
if errorlevel 1 goto fail
call :send settings-smb C:\E0\SMBREG.TXT
call :motion move-one
if errorlevel 1 goto fail
call :motion move-two
if errorlevel 1 goto fail
if "%PHASE%"=="override" goto mode2
"%CM%" remove "%PCI%" >C:\E0\REMOVE.TXT 2>&1
set "RC=%ERRORLEVEL%"
call :send removed C:\E0\REMOVE.TXT
>COM1 echo E0 EXIT remove =%RC%
if not "%RC%"=="3" goto fail
call :controller controller-after-remove
if errorlevel 1 goto fail
call :motion move-three
if errorlevel 1 goto fail
goto end

:after
call :controller controller
if errorlevel 1 goto fail
"%CM%" find "%PCI%" >C:\E0\SMBFIND.TXT 2>&1
set "RC=%ERRORLEVEL%"
call :send controller-find C:\E0\SMBFIND.TXT
>COM1 echo E0 EXIT controller-find =%RC%
if not "%RC%"=="0" goto fail
rem The restart enumerates the function again; record its Enum key.
set "INST="
for /f "usebackq delims=" %%I in ("C:\E0\SMBFIND.TXT") do if not defined INST set "INST=%%I"
if not defined INST goto fail
reg query "HKLM\SYSTEM\CurrentControlSet\Enum\%INST%" >C:\E0\SMBENUM.TXT 2>&1
set "RC=%ERRORLEVEL%"
call :send controller-enum C:\E0\SMBENUM.TXT
>COM1 echo E0 EXIT controller-enum =%RC%
if not "%RC%"=="0" goto fail
call :motion move-four
if errorlevel 1 goto fail
goto end

:install
echo E0 WANT quiet>COM1
ping -n 31 127.0.0.1 >NUL
"%PKG%\TDEVINST.EXE" "%PCI%" "%PKG%\RDCSMB.INF" >C:\E0\SMBINST.TXT 2>&1
set "RC=%ERRORLEVEL%"
call :send install-controller C:\E0\SMBINST.TXT
>COM1 echo E0 EXIT install-controller =%RC%
if not "%RC%"=="0" goto fail
ping -n 12 127.0.0.1 >NUL
"%PKG%\TDEVINST.EXE" "RDCSMB\Mouse" "%PKG%\RDCSMOU.INF" >C:\E0\MOUINST.TXT 2>&1
set "RC=%ERRORLEVEL%"
call :send install-mouse C:\E0\MOUINST.TXT
>COM1 echo E0 EXIT install-mouse =%RC%
if not "%RC%"=="0" goto fail
reg add "%PARAMS%" /v DebugLevel /t REG_DWORD /d 1 /f >NUL
if errorlevel 1 goto fail
reg add "%PARAMS%" /v DebugPort /t REG_DWORD /d 0x2f8 /f >NUL
if errorlevel 1 goto fail
call :settings 1 0x002c
if errorlevel 1 goto fail
goto end

:mode2
call :settings 2 0
if errorlevel 1 goto fail
goto end

:controller
"%CM%" tree >C:\E0\SMBTREE.TXT 2>&1
if errorlevel 1 exit /b 1
findstr /i /l /c:" | %PCI%" C:\E0\SMBTREE.TXT >C:\E0\SMB.TXT
if errorlevel 2 exit /b 1
call :send %1 C:\E0\SMB.TXT
exit /b 0

:settings
reg add "%PARAMS%" /v Smbus /t REG_DWORD /d %1 /f >NUL
if errorlevel 1 exit /b 1
reg add "%PARAMS%" /v SmbusTouchpad /t REG_DWORD /d %2 /f >NUL
exit /b %ERRORLEVEL%

:motion
for %%F in (RDY BEG END) do if exist C:\E0\PROBE.%%F del C:\E0\PROBE.%%F
start "" "%RS%" probe C:\E0\EVENTS.LOG 0
"%RS%" probe-wait C:\E0\PROBE.RDY
if errorlevel 1 exit /b 1
echo E0 WANT %1>COM1
"%RS%" probe-wait C:\E0\PROBE.BEG
if errorlevel 1 exit /b 1
echo E0 PROBE-BEGIN %1>COM1
"%RS%" probe-wait C:\E0\PROBE.END
if errorlevel 1 exit /b 1
call :send %1 C:\E0\EVENTS.LOG
exit /b %ERRORLEVEL%

:send
call %MED%\E0SEND.BAT %1 %2
exit /b %ERRORLEVEL%

:fail
echo E0 ERROR %PHASE%>COM1
:end
echo E0 END %PHASE%>COM1
echo E0 POWEROFF>COM1
shutdown -s -f -t 0
