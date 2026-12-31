@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
setlocal EnableExtensions DisableDelayedExpansion
for %%I in ("%~dp0..\..\..") do set "ROOT=%%~fI"
if not defined WATCOM set "WATCOM=%ROOT%\tools\watcom"
if not exist "%WATCOM%\h" exit /b 1
set "PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%"
set "INCLUDE=%WATCOM%\h;%WATCOM%\h\nt"
if not defined RDCH_WIN32_TEST_OUT set "RDCH_WIN32_TEST_OUT=%ROOT%\out\win32\test"
for %%I in ("%RDCH_WIN32_TEST_OUT%") do set "OUT=%%~fI"
rem The suite builds the client images and objects it checks into its own directory, emptied first, so it never
rem reads an earlier build's output and leaves the shipped images alone.
set "RDCH_WIN32_OUT=%OUT%\client"
set "RDCH_WIN32_OBJ=%OUT%\client\obj"
set "RDCH_MON9X_OUT=%OUT%\client\9x"
set "RDCH_I2C_TRACE="
set "RDCH_REPORT_GOLDEN=%~dp0golden\report-full.txt"
set "RDCH_REPORT_PARTIAL_GOLDEN=%~dp0golden\report-r4-partial.txt"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
pushd "%OUT%" || exit /b 1
if /i "%~1"=="baseline" (
  set "SOURCES=baseline.c"
) else (
  set SOURCES=report.obj "%ROOT%\src\win32\privacy.c" zip.obj
)
if /i "%~1"=="baseline" (
  python -B "%~dp0baseline.py" || goto fail
)
python -B "%~dp0check-setupallow.py" || goto fail
python -B "%~dp0check-open.py" || goto fail
python -B "%ROOT%\src\win32\rdchmon\make-inuse-icons.py" --check || goto fail
if exist "%RDCH_WIN32_OUT%" rd /s /q "%RDCH_WIN32_OUT%"
if exist "%RDCH_WIN32_OUT%" goto fail
call "%ROOT%\src\win32\build.cmd" || goto fail
if /i "%~1"=="baseline" (
  python -B "%~dp0check-subsystem.py" || goto fail
) else (
  python -B "%~dp0check-subsystem.py" "%RDCH_WIN32_OUT%\RDCHCFN.EXE" "%RDCH_WIN32_OUT%\RDCHCF32.EXE" || goto fail
)
python -B "%ROOT%\src\win32\gen-usb-report-ids.py" usb-report-ids.inc || goto fail
set CORE=%ROOT%\src\core\diag
set ALLOC=-fi="%~dp0inventory-alloc.h"
rem No test program can reach the registry, a driver or the desktop of this PC (guard.c).
python -B "%~dp0guard.py" selftest --watcom "%WATCOM%" --out "%CD%" || goto fail
call :compile tcfg.exe || goto fail
.\tcfg.exe || goto fail
wcl386 -zq -bt=nt -l=nt -wx -we -i="%ROOT%\src\win32" -i="%ROOT%\src\include" -i="%ROOT%\src\core\diag" -fe=tsavefile.exe "%~dp0tsavefile.c" guard.obj || goto fail
python -B "%~dp0guard.py" check tsavefile.exe || goto fail
.\tsavefile.exe || goto fail
python -B "%~dp0checkzip.py" sample.zip || goto fail
python -B "%~dp0check-strings.py" || goto fail
python -B "%~dp0test_hosted.py" --watcom "%WATCOM%" --temp-root "%CD%" || goto fail
wcl386 -zq -bt=nt -l=nt -wx -we -fe=tcpl.exe "%~dp0tcpl.c" guard.obj user32.lib || goto fail
python -B "%~dp0guard.py" check tcpl.exe || goto fail
.\tcpl.exe || goto fail
python -B "%~dp0test_ui.py" --watcom "%WATCOM%" --temp-root "%CD%" || goto fail
python -B "%ROOT%\src\win32\calcli\test\test_exit5.py" --watcom "%WATCOM%" --temp-root "%CD%" || goto fail
python -B "%ROOT%\src\win32\calcli\test\test_window.py" --watcom "%WATCOM%" --temp-root "%CD%" || goto fail
python -B "%ROOT%\src\win32\calcli\test\test_alloc.py" --watcom "%WATCOM%" --objects "%RDCH_WIN32_OBJ%" --temp-root "%CD%" || goto fail
python -B "%ROOT%\src\win32\rdchmon\test\test_token_level.py" --watcom "%WATCOM%" --temp-root "%CD%" || goto fail
if /i not "%~1"=="baseline" (
  rem Record 0013, section 14: per-type switch and selection alterations.
  python -B "%~dp0pertype-mutant.py" "%ROOT%" client case-sensitive || goto fail
  call :reject_pertype_mutant case-sensitive "-dRDCH_CLIENT_MUTANT" "FAIL type switches match their fixed names in any case" || goto fail
  python -B "%~dp0pertype-mutant.py" "%ROOT%" view wrong-type || goto fail
  call :reject_pertype_mutant wrong-type "-dRDCH_VIEW_MUTANT" "FAIL Devices list: of two pads the switch finds" || goto fail
  python -B "%~dp0pertype-mutant.py" "%ROOT%" view last-entry || goto fail
  call :reject_pertype_mutant last-entry "-dRDCH_VIEW_MUTANT" "FAIL Devices list: of two pads the switch finds" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    clear_quick_staging(root);'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '    if (!*root) clear_quick_staging(root);'), encoding='ascii')" || goto fail
  call :compile tstale-mutant.exe "-dRDCH_SAVE_MUTANT" "-i=." || goto fail
  .\tstale-mutant.exe stale > stale-mutant.log
  if not errorlevel 1 goto fail
  findstr /l /c:"quick-save cleanup removes stale item" stale-mutant.log >nul || goto fail
  echo Rejected quick-save alteration: skip stale cleanup
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = 'NULL, OPEN_ALWAYS,'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, 'NULL, CREATE_NEW,'), encoding='ascii')" || goto fail
  call :reject_stale_mutant create-new "quick-save cleanup removes stale item" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '        ext = lstrlenA(suffix);'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '        if (lstrcmpiA(suffix, \x22.LCK\x22) == 0) continue;\n' + old), encoding='ascii')" || goto fail
  call :reject_stale_mutant skip-lock "quick-save cleanup removes stale lock" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '        if (lstrcmpiA(suffix, \x22.LCK\x22) == 0) DeleteFileA(path);\n'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, ''), encoding='ascii')" || goto fail
  call :reject_stale_mutant leave-stale-lock "quick-save cleanup removes stale lock" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = 'if (lock == INVALID_HANDLE_VALUE) continue;'; assert s.count(old) == 2; Path('save-mutant.c').write_text(s.replace(old, 'if (lock == INVALID_HANDLE_VALUE) lock = NULL;', 1), encoding='ascii')" || goto fail
  call :reject_stale_mutant ignore-lock "quick-save cleanup preserves protected item" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    remove_quick_staging(folder);\n    result = CF_FAILED;'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '    result = CF_FAILED;'), encoding='ascii')" || goto fail
  call :reject_publish_mutant leave-staging "Quick save removes its staging folder and staged archive after a failed folder rename" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '        DeleteFileA(path);\n        goto unpublished;'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '        goto unpublished;'), encoding='ascii')" || goto fail
  call :reject_publish_mutant leave-staged-zip "Quick save removes its staging folder and staged archive after a failed folder rename" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    if (result == CF_DONE) note_folder(final, 1, 1);\n'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, ''), encoding='ascii')" || goto fail
  call :reject_publish_mutant readme-without-archive-note "Quick save notes a missing archive in the published README" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    if (result == CF_DONE) note_folder(folder, 1, 1);\n'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, ''), encoding='ascii')" || goto fail
  call :reject_publish_mutant readme-without-zip-note "Quick save notes an archive that could not be written in the README" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    DeleteFileA(path);\n    if (result == CF_DONE) note_folder(final, 1, 1);'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '    if (result == CF_DONE) note_folder(final, 1, 1);'), encoding='ascii')" || goto fail
  call :reject_publish_mutant keep-staged-zip "Quick save notes a missing archive in the published README" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    GlobalFree(a);\n    return result;'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '    return result;'), encoding='ascii')" || goto fail
  call :reject_publish_mutant keep-archive-state "Quick save frees what it allocates after a successful save" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = 'note_folder(final, 1, 1)'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, 'note_folder(final, 1, 0)'), encoding='ascii')" || goto fail
  call :reject_publish_mutant report-without-archive-note "Quick save ends the published report with the note for a missing archive" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    if (report_done && result != CF_DONE) note_folder(folder, 0, 1);\n'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, ''), encoding='ascii')" || goto fail
  call :reject_publish_mutant report-without-part-note "Quick save ends a complete report with the note when another part is missing" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    if (report_done && result != CF_DONE) note_folder(folder, 0, 1);\n'; late = '    if (MoveFileA(path, final_zip)) goto done;'; assert s.count(old) == 1 and s.count(late) == 1; s = s.replace(old, '').replace(late, '    if (MoveFileA(path, final_zip)) {\n        if (report_done && result != CF_DONE) note_folder(final, 0, 1);\n        goto done;\n    }'); Path('save-mutant.c').write_text(s, encoding='ascii')" || goto fail
  call :reject_publish_mutant report-note-after-zip "Quick save archives the report with the note when another part is missing" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '++tries == 10'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '++tries == 1'), encoding='ascii')" || goto fail
  call :reject_publish_mutant note-without-retry "Quick save notes the README after a reader lets it go" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '        SetEndOfFile(file);'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '        (void)(0 && SetEndOfFile(file));'), encoding='ascii')" || goto fail
  call :reject_publish_mutant short-note-kept "Quick save cuts a short note back so the README reads as before" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\save.c').read_text(encoding='ascii'); old = '    if (MoveFileA(folder, final)) goto done;\nunpublished:'; assert s.count(old) == 1; Path('save-mutant.c').write_text(s.replace(old, '    if (MoveFileA(folder, final)) goto done;\n    result = CF_FAILED;\n    goto done;\nunpublished:'), encoding='ascii')" || goto fail
  call :reject_publish_mutant folder-only-skips-cleanup "Quick save before XP removes its staging folder after a failed folder rename" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\window.c').read_text(encoding='ascii'); old = '        SetEvent(window_child.stop);'; assert s.count(old) == 1; Path('window-close-mutant.c').write_text(s.replace(old, ''), encoding='ascii')" || goto fail
  call :compile tclose-mutant.exe "-dRDCH_WINDOW_CLOSE_MUTANT" "-i=." || goto fail
  .\tclose-mutant.exe close > close-mutant.log
  if not errorlevel 1 goto fail
  findstr /l /c:"quick close signals cancellation" close-mutant.log >nul || goto fail
  echo Rejected quick-save alteration: skip close cancellation
  call :compile tlimits.exe "-dRDCH_OUT_DESCRIPTOR_CAP=3072" "-dRDCH_OUT_DEVICE_CAP=4096" "-dCF_USB_ITEM_LIMIT=3" || goto fail
  .\tlimits.exe limits || goto fail
  call :compile tcfnearly.exe "-dRDCH_WINDOW_EARLY" || goto fail
  .\tcfnearly.exe || goto fail
  python -B "%ROOT%\src\win32\rdchmon\test\test_sertouch.py" --watcom "%WATCOM%" --temp-root "%CD%" || goto fail
  call :montray tmontray.exe || goto fail
  .\tmontray.exe || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = 'WaitForSingleObject(quick_thread, 0) == WAIT_OBJECT_0)\n            quick_complete();\n        return 1;'; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, old.replace(', 0)', ', 1000)')), encoding='ascii')" || goto fail
  call :reject_tray_mutant wait-on-completion "FAIL quick-save completion leaves a running worker to the timer" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = 'mon_quick_key_match(&quick_key, (unsigned long)lp)'; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, 'quick_key.registered'), encoding='ascii')" || goto fail
  call :reject_tray_mutant stale-hot-key "FAIL a hot key queued before a key change starts no save" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = 's->handle = source_hosted(i) ? gateway_open(&error) :'; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, 's->handle = source_hosted(i) && 0 ? gateway_open(&error) :'), encoding='ascii')" || goto fail
  call :reject_tray_mutant no-95-gateway "FAIL Windows 95 reads a hosted USB screen through the gateway" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = '    if (mon_menu_calibrate(&kinds_now)) AppendMenuA('; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, '    AppendMenuA('), encoding='ascii')" || goto fail
  call :reject_tray_mutant calibrate-always-in-menu "FAIL the tray menu lists the present types and no Calibrate without capture" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = 'tray_system ? RDC_SET_ShowStatus_DEFAULT : 0);'; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, '0);'), encoding='ascii')" || goto fail
  call :reject_tray_mutant absent-status-hidden "FAIL an absent ShowStatus shows the icon at logon" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = 'if (window_ok) small_window(icon);'; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, 'small_window(icon);'), encoding='ascii')" || goto fail
  call :reject_tray_mutant window-at-logon "FAIL a refused icon at logon is tried again and opens no window" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = 'tray_system = major >= 4;'; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, 'tray_system = major >= 3;'), encoding='ascii')" || goto fail
  call :reject_tray_mutant tray-on-nt3 "FAIL without a tray nothing opens by itself" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = 'if (show != startup_show) startup_apply(show);'; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, 'startup_apply(show);'), encoding='ascii')" || goto fail
  call :reject_tray_mutant choice-reapplied "FAIL an unchanged choice leaves Exit in force" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\montray.c').read_text(encoding='ascii'); old = 'startup_show ? MF_CHECKED : 0'; assert s.count(old) == 1; Path('montray-mutant.c').write_text(s.replace(old, '0'), encoding='ascii')" || goto fail
  call :reject_tray_mutant choice-not-checked "FAIL the icon\'s menu has the startup choice, checked" || goto fail
  call :mon9x tmon9x.exe || goto fail
  .\tmon9x.exe || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\mon9x.c').read_text(encoding='ascii'); old = 'ExitProcess(exit_code());'; assert s.count(old) == 1; Path('mon9x-mutant.c').write_text(s.replace(old, '{ (void)exit_code; PostMessageA(FindWindowA(class_name, class_name), WM_CLOSE, 0, 0); ExitProcess(0); }'), encoding='ascii')" || goto fail
  call :reject_mon9x_mutant single-post-exit-0 "FAIL /EXIT returns 1 when the queue stays full" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\mon9x.c').read_text(encoding='ascii'); old = 'posted = mon_quick_post(&e, exit_post, exit_now, exit_pause);'; assert s.count(old) == 1; Path('mon9x-mutant.c').write_text(s.replace(old, 'posted = exit_post(&e); (void)exit_now; (void)exit_pause;'), encoding='ascii')" || goto fail
  call :reject_mon9x_mutant no-retry "FAIL /EXIT retries a full queue" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\mon9x.c').read_text(encoding='ascii'); old = 'if (!show && !needed(HIBYTE(version))) {'; assert s.count(old) == 1; Path('mon9x-mutant.c').write_text(s.replace(old, 'if (!show && !needed(0)) {'), encoding='ascii')" || goto fail
  call :reject_mon9x_mutant always-stays "FAIL 98 ends at once with the icon off and no hot key" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\mon9x.c').read_text(encoding='ascii'); old = 'if (minor < 10) return 1;'; assert s.count(old) == 1; Path('mon9x-mutant.c').write_text(s.replace(old, '(void)minor;'), encoding='ascii')" || goto fail
  call :reject_mon9x_mutant wheel-forgotten "FAIL 95 stays for its wheel with the icon off" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\mon9x.c').read_text(encoding='ascii'); old = 'show != 0 || sound ||'; assert s.count(old) == 1; Path('mon9x-mutant.c').write_text(s.replace(old, 'show != 0 ||'), encoding='ascii')" || goto fail
  call :reject_mon9x_mutant ends-with-sound "FAIL 98 stays for the sound of touches" || goto fail
  call :monwheel tmonwheel.exe || goto fail
  .\tmonwheel.exe || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\monwheel.c').read_text(encoding='ascii'); old = 'if (minor >= 10) return;'; assert s.count(old) == 1; Path('monwheel-mutant.c').write_text(s.replace(old, '(void)minor;'), encoding='ascii')" || goto fail
  call :reject_monwheel_mutant on-98-too "FAIL Windows 98 and Me start no wheel thread" || goto fail
  python -B -c "from pathlib import Path; s = Path(r'%ROOT%\src\win32\rdchmon\monwheel.c').read_text(encoding='ascii'); old = ' < PAUSE_MS && stopped(PAUSE_MS)'; assert s.count(old) == 1; Path('monwheel-mutant.c').write_text(s.replace(old, ' < PAUSE_MS && stopped(0)'), encoding='ascii')" || goto fail
  call :reject_monwheel_mutant spin "FAIL empty answers at once do not spin" || goto fail
)
popd
exit /b 0
:fail
popd
exit /b 1

:reject_stale_mutant
call :compile tstale-mutant.exe "-dRDCH_SAVE_MUTANT" "-i=." || exit /b 1
.\tstale-mutant.exe stale > stale-%~1.log
if not errorlevel 1 exit /b 1
findstr /l /c:"%~2" stale-%~1.log >nul || exit /b 1
echo Rejected quick-save alteration: %~1
exit /b 0

:reject_pertype_mutant
call :compile tpertype-mutant.exe "%~2" "-i=." || exit /b 1
.\tpertype-mutant.exe pertype > pertype-%~1.log
if not errorlevel 1 exit /b 1
rem Status 1 is the fixture's own failure; a fault is no reading.
if errorlevel 2 exit /b 1
findstr /l /c:"%~3" pertype-%~1.log >nul || exit /b 1
echo Rejected per-type alteration: %~1
exit /b 0

:reject_publish_mutant
call :compile tpublish-mutant.exe "-dRDCH_SAVE_MUTANT" "-i=." || exit /b 1
.\tpublish-mutant.exe publish > publish-%~1.log
if not errorlevel 1 exit /b 1
findstr /l /c:"%~2" publish-%~1.log >nul || exit /b 1
echo Rejected quick-save alteration: %~1
exit /b 0

:compile
for %%F in (report zip usbview hidclass hosted) do (
  wcc386 -q -bt=nt -ze -wx -we %~2 %~3 %~4 -i="%ROOT%\src\include" -i="%CORE%" -i="%ROOT%\src\core\status" -i="%ROOT%\src\core\calib" -i="%ROOT%\src\core\store" %ALLOC% "%ROOT%\src\win32\%%F.c" || exit /b 1
)
wcl386 -dCF_STACK_RESERVE=262144 -i=. -q -bt=nt -ze -wx -we -fe=%~1 %~2 %~3 %~4 -i="%ROOT%\src\win32" -i="%ROOT%\src\include" -i="%CORE%" -i="%ROOT%\src\core\status" -i="%ROOT%\src\core\calib" -i="%ROOT%\src\core\store" "%~dp0tcfg.c" %SOURCES% "%ROOT%\src\win32\savefile.c" hidclass.obj usbview.obj hosted.obj "%ROOT%\src\win32\rdchmon\monlogic.c" "%CORE%\rdchdiag.c" "%CORE%\snapblk.c" "%CORE%\snapexport.c" "%CORE%\hiddump.c" "%CORE%\usbdump.c" "%CORE%\rptout.c" "%CORE%\findings.c" "%CORE%\sha256.c" "%ROOT%\src\win32\reportstore.c" "%ROOT%\src\core\store\inifmt.c" "%ROOT%\src\core\store\rdchcrc.c" "%ROOT%\src\core\store\rdchbind.c" "%ROOT%\src\win32\calcli\calstat.c" "%ROOT%\src\win32\calcli\callink.c" "%ROOT%\src\win32\calcli\calui_logic.c" "%ROOT%\src\win32\calcli\calpipe.c" "%ROOT%\src\win32\rdchmon\serialwire.c" "%ROOT%\src\win32\rdchmon\monquick.c" "%ROOT%\src\win32\rdchmon\quickwin.c" "%ROOT%\src\core\status\rdchstat.c" "%ROOT%\src\core\calib\calib.c" guard.obj advapi32.lib user32.lib gdi32.lib comdlg32.lib uuid.lib || exit /b 1
python -B "%~dp0guard.py" check %~1
exit /b %errorlevel%

:montray
wcl386 -q -bt=nt -ze -wx -we -dMON_9X=1 -fe=%~1 %~2 -i=. -i="%ROOT%\src\win32\rdchmon" -i="%ROOT%\src\include" -i="%CORE%" -i="%ROOT%\src\core\status" -i="%ROOT%\src\core\calib" -i="%ROOT%\src\core\store" -i="%ROOT%\src\core\touch\core" "%ROOT%\src\win32\rdchmon\test\tmontray.c" "%ROOT%\src\win32\rdchmon\monpop.c" "%ROOT%\src\win32\rdchmon\monquick.c" "%ROOT%\src\win32\rdchmon\quickwin.c" "%ROOT%\src\win32\rdchmon\monstatus.c" "%ROOT%\src\core\status\rdchstat.c" "%CORE%\rdchdiag.c" guard.obj advapi32.lib user32.lib gdi32.lib || exit /b 1
python -B "%~dp0guard.py" check %~1
exit /b %errorlevel%

:mon9x
wcl386 -q -bt=nt -ze -wx -we -dMON_9X=1 -fe=%~1 %~2 -i=. -i="%ROOT%\src\win32\rdchmon" -i="%ROOT%\src\win32" -i="%ROOT%\src\include" -i="%CORE%" -i="%ROOT%\src\core\status" "%ROOT%\src\win32\rdchmon\test\tmon9x.c" "%ROOT%\src\win32\rdchmon\monquick.c" guard.obj advapi32.lib user32.lib || exit /b 1
python -B "%~dp0guard.py" check %~1
exit /b %errorlevel%

:monwheel
wcl386 -q -bt=nt -ze -wx -we -dMON_9X=1 -fe=%~1 %~2 -i=. -i="%ROOT%\src\win32\rdchmon" -i="%ROOT%\src\win32" -i="%ROOT%\src\include" "%ROOT%\src\win32\rdchmon\test\tmonwheel.c" guard.obj advapi32.lib user32.lib || exit /b 1
python -B "%~dp0guard.py" check %~1
exit /b %errorlevel%

:reject_monwheel_mutant
call :monwheel tmonwheel-mutant.exe "-dRDCH_MONWHEEL_MUTANT" || exit /b 1
.\tmonwheel-mutant.exe > monwheel-%~1.log
if not errorlevel 1 exit /b 1
findstr /l /c:"%~2" monwheel-%~1.log >nul || exit /b 1
echo Rejected tray alteration: %~1
exit /b 0

:reject_mon9x_mutant
call :mon9x tmon9x-mutant.exe "-dRDCH_MON9X_MUTANT" || exit /b 1
.\tmon9x-mutant.exe > mon9x-%~1.log
if not errorlevel 1 exit /b 1
findstr /l /c:"%~2" mon9x-%~1.log >nul || exit /b 1
echo Rejected tray alteration: %~1
exit /b 0

:reject_tray_mutant
call :montray tmontray-mutant.exe "-dRDCH_MONTRAY_MUTANT" || exit /b 1
.\tmontray-mutant.exe > montray-%~1.log
if not errorlevel 1 exit /b 1
findstr /l /c:"%~2" montray-%~1.log >nul || exit /b 1
echo Rejected tray alteration: %~1
exit /b 0
