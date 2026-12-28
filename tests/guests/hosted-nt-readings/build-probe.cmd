@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Build HNTPROBE.EXE with MSVC 6: build-probe.cmd MSVC6-DIR OUT-DIR
setlocal
if "%~2"=="" (echo usage: build-probe.cmd MSVC6-DIR OUT-DIR & exit /b 2)
set K=%~1
set PATH=%K%\VC98\Bin;%K%\Common\MSDev98\Bin;%PATH%
set INCLUDE=%K%\VC98\Include
set LIB=%K%\VC98\Lib
if not exist "%~2" md "%~2"
cl /nologo /c /O1 /Gy /W3 /WX /Gs65536 /Zl /Fo"%~2\hntprobe.obj" "%~dp0hntprobe.c" || exit /b 1
link /nologo /nodefaultlib /opt:ref /entry:HntEntry /subsystem:windows,3.10 /stack:1048576,65536 /out:"%~2\HNTPROBE.EXE" "%~2\hntprobe.obj" kernel32.lib user32.lib gdi32.lib advapi32.lib || exit /b 1
echo built %~2\HNTPROBE.EXE
