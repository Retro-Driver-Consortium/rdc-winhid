@rem SPDX-License-Identifier: GPL-2.0-or-later
@echo off
setlocal
for %%I in ("%~dp0..\..\..\..") do set "ROOT=%%~fI"
if not defined MSVC6DIR set "MSVC6DIR=%ROOT%\tools\msvc600"
set "VC98=%MSVC6DIR%\VC98"
if not exist "%VC98%\Bin\CL.EXE" (
    echo Set MSVC6DIR to the MSVC 6.0 kit directory.
    exit /b 1
)
set "PATH=%VC98%\Bin;%MSVC6DIR%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC98%\Include"
set "LIB=%VC98%\Lib"
set "OUT=%ROOT%\out\host\wdm\guest"
if not exist "%OUT%\." mkdir "%OUT%" || exit /b 1
"%VC98%\Bin\CL.EXE" /nologo /c /W3 /WX /O2 /MT ^
    /I"%ROOT%\src\core\calib" /I"%ROOT%\src\core\store" ^
    /Fo"%OUT%\rdcprobe-cfg.obj" "%ROOT%\src\core\touch\core\twcfg.c"
if errorlevel 1 exit /b 1
"%VC98%\Bin\CL.EXE" /nologo /c /W3 /WX /O2 /MT /I"%ROOT%\src\include" ^
    /Fo"%OUT%\rdchdiag.obj" "%ROOT%\src\core\diag\rdchdiag.c"
if errorlevel 1 exit /b 1
"%VC98%\Bin\CL.EXE" /nologo /c /W3 /WX /O2 /MT /I"%ROOT%\src\include" ^
    /Fo"%OUT%\rdchlive.obj" "%ROOT%\src\core\status\rdchlive.c"
if errorlevel 1 exit /b 1
"%VC98%\Bin\CL.EXE" /nologo /c /W3 /WX /O2 /MT /I"%ROOT%\src\core\store" ^
    /Fo"%OUT%\calib.obj" "%ROOT%\src\core\calib\calib.c"
if errorlevel 1 exit /b 1
for %%F in (inifmt rdchcrc) do (
    "%VC98%\Bin\CL.EXE" /nologo /c /W3 /WX /O2 /MT ^
        /Fo"%OUT%\%%F.obj" "%ROOT%\src\core\store\%%F.c"
    if errorlevel 1 exit /b 1
)
"%VC98%\Bin\CL.EXE" /nologo /W4 /WX /O2 /MT /D_WIN32_WINNT=0x0500 /I"%ROOT%\src\include" ^
    /Fo"%OUT%\rdcprobe.obj" /Fe"%OUT%\rdcprobe.exe" "%~dp0rdcprobe.c" ^
    "%OUT%\rdcprobe-cfg.obj" "%OUT%\rdchdiag.obj" "%OUT%\rdchlive.obj" ^
    "%OUT%\calib.obj" "%OUT%\inifmt.obj" "%OUT%\rdchcrc.obj" user32.lib advapi32.lib /link /subsystem:console,5.00 /machine:x86
if errorlevel 1 exit /b 1
"%VC98%\Bin\CL.EXE" /nologo /W3 /O2 /MT /D_WIN32_WINNT=0x0500 ^
    /Fo"%OUT%\tdevinst.obj" /Fe"%OUT%\TDEVINST.EXE" "%~dp0tdevinst.c" ^
    user32.lib advapi32.lib setupapi.lib /link /subsystem:console,5.00 /machine:x86
exit /b %errorlevel%
