@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem The Setup window with a pretend engine, by both compilers: WIZDEMO9.EXE
rem (Open Watcom, as the 95 to Me Setup) and WIZDEMON.EXE (MSVC 6, as the NT
rem Setups). It is not part of a release.
setlocal EnableExtensions
for %%I in ("%~dp0..\..\..\..") do set "ROOT=%%~fI"
if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not defined MSVC6DIR set "MSVC6DIR=%ROOT%\tools\msvc600"
set "OUT=%~1"
if not defined OUT set "OUT=%ROOT%\out\host\wizdemo"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
set "WIZ=%ROOT%\src\win32\setupwiz"
set "UI=%ROOT%\src\win32\ui"
pushd "%OUT%" || exit /b 1
setlocal
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h\nt;%WATCOM%\h"
> demo9.lnk echo system nt_win
>> demo9.lnk echo option nodefaultlibs, quiet, start='_DemoEntry@0', stack=262144
>> demo9.lnk echo runtime windows=3.10
>> demo9.lnk echo name WIZDEMO9.EXE
for %%F in (wizwin wizpage wiztext wizart wizbrowse demo\pretend demo\wizdemo) do (
  wcc386 -q -bt=nt -mf -5r -s -zl -ox -wx -we -fo=%%~nF.obj "%WIZ%\%%F.c" || goto fail
  >> demo9.lnk echo file %%~nF.obj
)
wcc386 -q -bt=nt -mf -5r -s -zl -ox -wx -we -fo=uikit.obj "%UI%\uikit.c" || goto fail
>> demo9.lnk echo file uikit.obj
for %%L in (kernel32 user32 gdi32) do >> demo9.lnk echo library '%WATCOM%\lib386\nt\%%L.lib'
wrc -q -bt=nt -r -i="%WIZ%\demo" -fo=demo9.res "%WIZ%\demo\wizdemo.rc" || goto fail
wlink @demo9.lnk || goto fail
wrc -q demo9.res WIZDEMO9.EXE || goto fail
endlocal
set "PATH=%MSVC6DIR%\VC98\Bin;%MSVC6DIR%\Common\MSDev98\Bin;%PATH%"
set "INCLUDE=%MSVC6DIR%\VC98\Include"
set "LIB=%MSVC6DIR%\VC98\Lib"
if not exist nt mkdir nt || goto fail
cl /nologo /c /O1 /Gy /W3 /WX /Gs4096 /Font\ "%WIZ%\wizwin.c" "%WIZ%\wizpage.c" "%WIZ%\wiztext.c" "%WIZ%\wizart.c" "%WIZ%\wizbrowse.c" "%WIZ%\demo\pretend.c" "%WIZ%\demo\wizdemo.c" "%UI%\uikit.c" || goto fail
rc /fo nt\demo.res "%WIZ%\demo\wizdemo.rc" || goto fail
link /nologo /nodefaultlib /entry:DemoEntry /subsystem:windows,3.10 /out:WIZDEMON.EXE nt\*.obj nt\demo.res kernel32.lib user32.lib gdi32.lib || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
