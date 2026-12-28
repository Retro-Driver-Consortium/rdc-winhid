@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Keep COM1 in the DOS poller that already owns it.
if exist C:\E0\CLPASS.ON del C:\E0\CLPASS.ON
if exist C:\E0\CLFAIL.ON del C:\E0\CLFAIL.ON
if exist C:\E0\CLMSG.TXT del C:\E0\CLMSG.TXT
if exist C:\E0\CLMSG.TMP del C:\E0\CLMSG.TMP
start %CL% run %CF% %1 C:\E0
set CLSEC=
set CLTICK=
:poll
if exist C:\E0\CLMSG.TXT goto relay
if exist C:\E0\CLPASS.ON goto end
if exist C:\E0\CLFAIL.ON goto end
%XC%:\RDSLEEP.EXE 1
set CLSEC=%CLSEC%x
if not "%CLSEC%"=="xxxxxxxxxxxxxxx" goto poll
set CLSEC=
set CLTICK=%CLTICK%x
if not "%CLTICK%"=="xxxxxxxxxxxxxxx" goto poll
echo E0 CLIENT relay-timeout %1>COM1
goto end
:relay
type C:\E0\CLMSG.TXT>>C:\E0\CLRUN.LOG
type C:\E0\CLMSG.TXT>COM1
del C:\E0\CLMSG.TXT
goto poll
:end
set CLSEC=
set CLTICK=
