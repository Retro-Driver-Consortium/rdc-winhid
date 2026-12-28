@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Build everything of the Windows 95 game pad reading. Needs WATCOM, NASM,
rem MSVC6DIR, NTDDKDIR and PLATFORMDIR.
setlocal EnableExtensions
set "ROOT=%~dp0..\..\.."
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "OUT=%ROOT%\out\pad95-guest"
if not exist "%OUT%" mkdir "%OUT%" || goto fail
call "%ROOT%\src\vxd\pad95\build.cmd" || goto fail
call "%ROOT%\src\vxd\pad95\build.cmd" -Fixed || goto fail
python -B "%ROOT%\src\vxd\pad95\test\pad95test.py" || goto fail
python -B "%ROOT%\src\wdm\pad\build.py" legacy || goto fail
set "INCLUDE=%WATCOM%\h;%WATCOM%\h\nt"
wcl386 -q -we -wx -bt=nt -l=nt_win -fe="%OUT%\joyprobe.exe" -fo="%OUT%\joyprobe.obj" "%~dp0joyprobe.c" winmm.lib advapi32.lib user32.lib || goto fail
echo PAD95 BUILD OK
exit /b 0
:fail
echo PAD95 BUILD FAILED
exit /b 1
