@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Host test of the pages of the Setup window, with MSVC 6 (MSVC6DIR).
setlocal
if not defined MSVC6DIR set "MSVC6DIR=%~dp0..\..\..\..\tools\msvc600"
set "OUT=%~1"
if not defined OUT set "OUT=%~dp0..\..\..\..\out\host\wizpage"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
set "PATH=%MSVC6DIR%\VC98\Bin;%MSVC6DIR%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%MSVC6DIR%\VC98\Include"
set "LIB=%MSVC6DIR%\VC98\Lib"
pushd "%OUT%" || exit /b 1
cl /nologo /W3 /WX /Fet_wizpage.exe "%~dp0t_wizpage.c" "%~dp0pretend.c" "%~dp0..\wizpage.c" "%~dp0..\wiztext.c" "%~dp0..\wizart.c" "%~dp0..\wizbrowse.c" "%~dp0..\..\ui\uikit.c" "%~dp0nowindow.c" user32.lib gdi32.lib || (popd & exit /b 1)
.\t_wizpage.exe %2 || (popd & exit /b 1)
cl /nologo /W3 /WX /Fet_wizwin.exe "%~dp0t_wizwin.c" "%~dp0..\wizwin.c" "%~dp0..\wizpage.c" "%~dp0..\wiztext.c" "%~dp0..\wizart.c" "%~dp0..\wizbrowse.c" "%~dp0..\..\ui\uikit.c" user32.lib gdi32.lib /link /subsystem:console,3.10 || (popd & exit /b 1)
.\t_wizwin.exe || (popd & exit /b 1)
popd
