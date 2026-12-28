@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Build JOYPROBE.EXE with MSVC 6: build-probe.cmd MSVC6-DIR OUT-DIR
setlocal
if "%~2"=="" (echo usage: build-probe.cmd MSVC6-DIR OUT-DIR & exit /b 2)
set K=%~1
set PATH=%K%\VC98\Bin;%K%\Common\MSDev98\Bin;%PATH%
set INCLUDE=%K%\VC98\Include
set LIB=%K%\VC98\Lib
if not exist "%~2" md "%~2"
cl /nologo /c /O1 /Gy /W3 /WX /Zl /Fo"%~2\joyprobe.obj" "%~dp0joyprobe.c" || exit /b 1
link /nologo /nodefaultlib /opt:ref /entry:JoyEntry /subsystem:windows,3.10 /out:"%~2\JOYPROBE.EXE" "%~2\joyprobe.obj" kernel32.lib user32.lib winmm.lib || exit /b 1
echo built %~2\JOYPROBE.EXE
