@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem Host test of the wizard's pages and texts, with MSVC 6 (MSVC6DIR).
setlocal
if not defined MSVC6DIR set "MSVC6DIR=%~dp0..\..\..\..\tools\msvc600"
set "OUT=%~1"
if not defined OUT set "OUT=%~dp0..\..\..\..\out\host\setupwiz"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
set "PATH=%MSVC6DIR%\VC98\Bin;%MSVC6DIR%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%MSVC6DIR%\VC98\Include"
set "LIB=%MSVC6DIR%\VC98\Lib"
pushd "%OUT%" || exit /b 1
cl /nologo /W3 /WX /Fet_wizflow.exe "%~dp0t_wizflow.c" "%~dp0..\wizflow.c" || (popd & exit /b 1)
.\t_wizflow.exe || (popd & exit /b 1)
cl /nologo /W3 /WX /Fet_wizraise.exe "%~dp0t_wizraise.c" user32.lib || (popd & exit /b 1)
.\t_wizraise.exe || (popd & exit /b 1)
cl /nologo /W3 /WX /Fet_wizradio.exe "%~dp0t_wizradio.c" user32.lib || (popd & exit /b 1)
.\t_wizradio.exe || (popd & exit /b 1)
rc /fo t_wizready.res "%~dp0t_wizready.rc" || (popd & exit /b 1)
cl /nologo /W3 /WX /Fet_wizready.exe "%~dp0t_wizready.c" "%~dp0..\wizflow.c" t_wizready.res user32.lib gdi32.lib || (popd & exit /b 1)
.\t_wizready.exe || (popd & exit /b 1)
popd
