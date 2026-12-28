@echo off
rem build.cmd - build the legacy NT input images with MSVC 6.0 and the NT 4.0 DDK.
rem Usage: build.cmd IMAGE [-PlatformDir checkout]
rem IMAGE is rdcps2, rdcsmb, rdchidi or all.
rem The all target also builds and checks RDCHMON.EXE.
python "%~dp0build.py" %*
exit /b %errorlevel%
