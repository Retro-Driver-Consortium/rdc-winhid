rem SPDX-License-Identifier: GPL-2.0-or-later
@echo off
setlocal EnableExtensions DisableDelayedExpansion
for %%I in ("%~dp0..\..\..\..") do set "ROOT=%%~fI"
if not defined PLATFORMDIR set "PLATFORMDIR=%ROOT%\..\plat-dev"
for %%I in ("%PLATFORMDIR%") do set "PLATFORMDIR=%%~fI"
set "COMMON=%PLATFORMDIR%\src\common\winusb9x"
if not exist "%COMMON%\winapi.h" (
    echo Set PLATFORMDIR to the pinned platform checkout.
    exit /b 1
)

if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not defined MSVC6DIR set "MSVC6DIR=%ROOT%\tools\msvc600"
for %%I in ("%WATCOM%") do set "WATCOM=%%~fI"
for %%I in ("%MSVC6DIR%") do set "MSVC6DIR=%%~fI"
set "PLATGEN_WCC_EXE=%WATCOM%\binnt64\wcc386.exe"
if not exist "%PLATGEN_WCC_EXE%" set "PLATGEN_WCC_EXE=%WATCOM%\binnt\wcc386.exe"
set "PLATGEN_WCC16_EXE=%WATCOM%\binnt64\wcc.exe"
if not exist "%PLATGEN_WCC16_EXE%" set "PLATGEN_WCC16_EXE=%WATCOM%\binnt\wcc.exe"
set "VC98=%MSVC6DIR%\VC98"

set "OUT=%ROOT%\out\host-platgen"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
pushd "%OUT%" || exit /b 1
set "TEMP=%OUT%"
set "TMP=%OUT%"
set "SOURCE=%ROOT%\src\core\platgen\platgen.c"

call :watcom
set "WCC_RESULT=%ERRORLEVEL%"
call :msvc
set "CL_RESULT=%ERRORLEVEL%"
call :watcom16 dos
set "WCC_DOS_RESULT=%ERRORLEVEL%"
call :watcom16 windows -zw
set "WCC_WIN_RESULT=%ERRORLEVEL%"
popd
echo wcc386 exit %WCC_RESULT%
echo cl exit %CL_RESULT%
echo wcc DOS exit %WCC_DOS_RESULT%
echo wcc Windows exit %WCC_WIN_RESULT%
if not "%WCC_RESULT%"=="0" exit /b 1
if not "%CL_RESULT%"=="0" exit /b 1
if not "%WCC_DOS_RESULT%"=="0" exit /b 1
if not "%WCC_WIN_RESULT%"=="0" exit /b 1
exit /b 0

:watcom
setlocal
if not exist "%PLATGEN_WCC_EXE%" (
    echo Set WATCOM to the Open Watcom kit.
    exit /b 1
)
set "INCLUDE=%WATCOM%\h"
"%PLATGEN_WCC_EXE%" -q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei -nt=_LTEXT -nc=CODE ^
    -I"%ROOT%\src\include" -I"%COMMON%" -I"%PLATFORMDIR%\include" -fo="%OUT%\platgen-wcc386.obj" "%SOURCE%"
exit /b %ERRORLEVEL%

:watcom16
setlocal
if not exist "%PLATGEN_WCC16_EXE%" (
    echo Set WATCOM to the Open Watcom kit.
    exit /b 1
)
set "INCLUDE=%WATCOM%\h"
if "%~1"=="windows" set "INCLUDE=%INCLUDE%;%WATCOM%\h\win"
"%PLATGEN_WCC16_EXE%" -q -ml %~2 -bt=%~1 -wx -we -zl -s ^
    -I"%ROOT%\src\include" -I"%COMMON%" -I"%PLATFORMDIR%\include" -fo="%OUT%\platgen-wcc-%~1.obj" "%SOURCE%"
exit /b %ERRORLEVEL%

:msvc
setlocal
if not exist "%VC98%\Bin\CL.EXE" (
    echo Set MSVC6DIR to the MSVC 6.0 kit.
    exit /b 1
)
set "PATH=%VC98%\Bin;%MSVC6DIR%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%VC98%\Include"
"%VC98%\Bin\CL.EXE" /nologo /TC /c /W4 /WX /Zl /I"%ROOT%\src\include" /I"%COMMON%" /I"%PLATFORMDIR%\include" ^
    /Fo"%OUT%\platgen-cl.obj" "%SOURCE%"
exit /b %ERRORLEVEL%
