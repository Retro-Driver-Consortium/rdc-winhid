<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Windows 95, 98 and Me Setup host checks

These are the host readings of the 9x Setup engine of record 0033: the
switch parser, the engine for both folders, the planner it calls, and the
device install helper `RDCHDI.EXE`. All of them run on the build machine
with Open Watcom 2 and a fake system; none is a reading on Windows 95, 98
or Me. `src/vxd/test/test.cmd` runs the three suites below after the
planner's own test.

## Suites

| Suite | Runner | What it covers | Read |
|---|---|---|---|
| `t_s9xargs` | `test.cmd` (built from `installer/test/t_s9xargs.c` and `s9xargs.c`) | Every switch of record 0033 section 3.1, `/ADD:` and `/DROP:` with their refusals, the retired switches, repeats, conflicts, `/list` over `/yes`, `/log` and its path, case | 110 passed, 0 failed |
| `t_s9x` (95) | `installer/test/run-s9x.cmd` | The engine against the fake system for the 95 folder: component detection, the "whose file" table on install and removal, a newer live file kept, the platform Setup record, kit hashes, the wrong folder, the lock, undo of a failed device install, `WININIT.INI` deferral, the post-install check, the Have Disk fallback, removal refusals and retry, a bound SMBus original and one bound by an INF with no loader, the class key a restore's helper job writes undone with a failed removal, `RDCHCF32.EXE` and its Start menu items, the record and the saved sets as generations, a stop at every change of the installs and removals record 0033 section 11 names, each also with a registry that keeps only what was flushed, a helper job that does not end, the status program and its Startup item, the choice by device kind (record 0033 section 5.1): the rows, every change among six selections, `/NOTP` and `TouchEnable`, the locked, waiting and held kinds, a serial screen selected before its port is set and one whose port is set, the only pointer changed between a serial screen and an I2C mouse with a stop at every change, the I2C bus asked for beside a PS/2 device, the dialog's clicks, `/purge`, and a stop at every change of a kind change both ways | 108784 passed, 0 failed |
| `t_s9x` (98-me) | `installer/test/run-s9x.cmd` | The same for the 98-me folder | 100699 passed, 0 failed |
| `t_s9xwin` | `installer/test/run-s9x.cmd` | The Win32 table on the build machine: a rename that never replaces, a copy at each size around its block, with its date, the lock, per-job file names, a helper that outlives the unattended wait and the refusal of every change after it. Each copy keeps its helper jobs in a temporary folder of its own, so copies may run at once | 67 passed, 0 failed |
| `t_rdchup` | `installer/test/run-s9x.cmd` and `test.cmd` | The planner's install and uninstall plans, an SMBus controller bound by an INF with no loader among them | 165 passed, 0 failed |
| `t_rdchdi` | `installer/di/test/run.cmd` | The helper's pure part: the command line, the job file and each refusal, the `section` job with and without `FLAGS nocopy` and its GenInstall flags, the result lines and their count, the seven editions, the verdicts, the error names and the `setupx.h` values read again from both DDKs' headers | 556 checks, 0 failures |
| `check_imports.py --self-test` | `installer/di/test/run.cmd` | The helper's import checker against altered allow lists and export tables | 6 of 6 cases as expected |

## Builds and imports

`src/vxd/installer/build9x.cmd` built `95/SETUP.EXE` and
`98-me/SETUP.EXE` and one `RDCHDI.EXE` copied beside each, exit 0. The
helper's stamp `RDCHDI <id>` matched the `RDCH_BUILD` of the build's
`buildid.h`, and both copies were the same bytes.

Each `SETUP.EXE` imports 86 routines, every one on
`s9x-imports.allow` and exported by Windows 95 retail, PE subsystem
version 3.10 (`check-imports9x.py`):

- `KERNEL32.DLL` (49): AllocConsole, CloseHandle, CreateDirectoryA,
  CreateFileA, CreateProcessA, CreateThread, DeleteFileA,
  DeviceIoControl, ExitProcess, FindClose, FindFirstFileA,
  FindNextFileA, FlushFileBuffers, FreeLibrary, GetCommandLineA,
  GetCurrentThreadId, GetExitCodeProcess, GetFileAttributesA,
  GetFileSize, GetFileTime, GetFileType, GetLastError,
  GetModuleFileNameA, GetModuleHandleA, GetProcAddress, GetProcessHeap,
  GetStdHandle, GetSystemDirectoryA, GetSystemTime, GetTempPathA,
  GetTickCount, GetWindowsDirectoryA, HeapAlloc, HeapFree, HeapReAlloc,
  LoadLibraryA, MoveFileA, MultiByteToWideChar, OpenProcess, ReadFile,
  RemoveDirectoryA, SetFileAttributesA, SetFilePointer, SetFileTime,
  SetLastError, Sleep, SystemTimeToFileTime, WaitForSingleObject,
  WriteFile
- `ADVAPI32.DLL` (10): RegCloseKey, RegCreateKeyExA, RegDeleteKeyA,
  RegDeleteValueA, RegEnumKeyExA, RegEnumValueA, RegFlushKey,
  RegOpenKeyExA, RegQueryValueExA, RegSetValueExA
- `USER32.DLL` (24): AttachThreadInput, BringWindowToTop,
  CheckDlgButton, CreateDialogParamA, CreateWindowExA, DestroyWindow,
  DialogBoxParamA, DispatchMessageA, EnableWindow, EndDialog,
  ExitWindowsEx, GetDlgItem, GetForegroundWindow, GetLastActivePopup,
  GetSystemMetrics, GetWindowThreadProcessId, IsDialogMessageA,
  MessageBoxA, PeekMessageA, SendMessageTimeoutA, SetDlgItemTextA,
  SetForegroundWindow, SetWindowTextA, ShowWindow
- `VERSION.DLL` (3): GetFileVersionInfoA, GetFileVersionInfoSizeA,
  VerQueryValueA

The checker also lists the six names the Start menu items load at run
time with `LoadLibraryA` and `GetProcAddress`, none of them imported:
`OLE32.DLL` CoCreateInstance, CoInitialize, CoUninitialize and
`SHELL32.DLL` SHGetMalloc, SHGetPathFromIDListA,
SHGetSpecialFolderLocation.

It lists GetShortPathNameA as well, which Setup looks up in the loaded
`KERNEL32.DLL`: NT 3.1 does not export it. Against the export tables of
NT 3.1 and NT 3.5 in rdc-usb-windows `docs/gap-analysis/user-exports.csv`
every `KERNEL32`, `USER32` and `ADVAPI32` import of both images is there on
both; the table has no rows for `VERSION.DLL`. An image that still imports
GetShortPathNameA and GetSystemTimeAsFileTime fails the check, and so does
a list that marks an imported name runtime.

`RDCHDI.EXE` imports 33 entries, each on `rdchdi.allow` and defined
under its name on all seven editions (`di/check_imports.py`):

- `KERNEL` (9): GETVERSION, WAITEVENT, GETMODULEFILENAME, OPENFILE,
  _LCLOSE, _LREAD, _LWRITE, LSTRLEN, INITTASK
- `SETUPX` (19): IPOPEN, IPCLOSE, CTLGETLDDPATH, SUREGCLOSEKEY,
  SUREGOPENKEY, SUREGQUERYVALUEEX, GENINSTALL, VCPOPEN, VCPCLOSE,
  VCPUICALLBACKPROC, DIBUILDCOMPATDRVLIST, DIBUILDCLASSDRVLIST,
  DICREATEDEVICEINFO, DIDESTROYDEVICEINFOLIST, DICALLCLASSINSTALLER,
  DIGETINFCLASS, DIGETCLASSDEVSEX, DIBUILDDRIVERINDEX, CTLSETLDDPATH
- `USER` (5): INITAPP, ISWINDOW, GLOBALADDATOM, GLOBALDELETEATOM,
  GLOBALGETATOMNAME

`FLAGS nocopy` on the section job changed no import: it changes the
flags passed to the GenInstall the helper already called.

## Altered copies

The helper's first five altered copies ran against 534 checks, the
last three against 555 (one check more now). Each altered copy was a scratch copy of the source with one rule taken
out, built and run outside the checkout and deleted after judging.

| Altered rule | Suite | Failing checks |
|---|---|---:|
| `/list` does not win over `/yes` | `t_s9xargs` | 3 |
| No repeat check | `t_s9xargs` | 12 |
| Switches compared with case | `t_s9xargs` | 4 |
| `/log` path not checked | `t_s9xargs` | 2 |
| Kit hash check skipped | `t_s9x` (95) | 2 |
| Newer live file not kept | `t_s9x` (95) | 1 |
| File ownership check skipped at removal | `t_s9x` (95) | 2 |
| Platform Setup record ignored at install | `t_s9x` (95) | 1 |
| Platform Setup record ignored at removal | `t_s9x` (95) | 2 |
| Section job's SECTION line optional | `t_rdchdi` | 2 |
| Section job without its INF line | `t_rdchdi` | 11 |
| Section name not checked | `t_rdchdi` | 4 |
| The five editions of the arrived helper | `t_rdchdi` | 8 |
| 4.03.1214 not taken as Windows 95 | `t_rdchdi` | 1 |
| `nocopy` keeps GENINSTALL_DO_FILES | `t_rdchdi` | 2 |
| FLAGS refused on a section job | `t_rdchdi` | 5 |
| Any flag word taken on a section job | `t_rdchdi` | 6 |
| Bound SMBus original needs a loader (planner check) | `t_rdchup` | 3 |
| Bound SMBus original needs a loader (planner preflight) | `t_rdchup` | 3 |
| Bound SMBus node with a loader but no driver not refused | `t_rdchup` | 1 |
| Bound SMBus original needs a loader (old planner) | `t_s9x` (98-me) | 7 |
| Class key of a restore's helper job not journalled | `t_s9x` (98-me) | 1 |
| "RDC WinHID Settings" not made | `t_s9x` (98-me) | 5 |
| Another vendor's USB binding taken over | `t_s9x` (95) | 2 |
| A failed job's new class key not journalled | `t_s9x` (95) | 2 |
| A saved original changed before the lock not noticed | `t_s9x` (95) | 1 |
| The platform's Setup record written before the lock not noticed | `t_s9x` (95) | 1 |
| Class sharing checked on the planning snapshot only | `t_s9x` (95) | 1 |
| SMBus binding cleared without the helper | `t_s9x` (95) | 2 |
| An INF copy that was there before claimed | `t_s9x` (95) | 2 |
| Deselected I2C row removed without the platform check | `t_s9x` (95) | 3 |
| Manifest paths not checked | `t_s9x` (95) | 7 |
| `/vxdonly` retry deselects the USB row | `t_s9x` (98-me) | 2 |
| Applied binding identity not compared at handback | `t_s9x` (95) | 1 |
| Device row dropped when its INF cannot be read | `t_s9x` (95) | 1 |
| Kept foreign file counts as installed | `t_s9x` (95) | 1 |
| I2C files without a bound controller count as installed | `t_s9x` (95) | 2 |
| Failed restore drops its row | `t_s9x` (95) | 1 |
| `/verify` takes a staged copy for the file | `t_s9x` (95) | 2 |
| Record reader without recovery | `t_s9x` (95) | 6 |
| A save deletes the old generation first | `t_s9x` (95) | 1 |
| Files not recorded before they are placed | `t_s9x` (95) | 1 |
| Hash of the bytes in place not recognised | `t_s9x` (95) | 1 |
| Staging name taken without a check | `t_s9x` (95) | 3 |
| Queued rename cancelled without a hash check | `t_s9x` (95) | 2 |
| Undo entry linked before its path is set | `t_s9x` (95) | 1 |
| Long INF path sent to the helper | `t_s9x` (95) | 1 |
| Helper that did not end reported as failed | `t_s9x` (95) | 1 |
| `/verify` keeps its value under `Run` | `t_s9x` (95) | 1 |
| Applied keys not written | `t_s9x` (95) | 18 |
| Applied keys not read | `t_s9x` (95) | 17 |
| Run goes on after a pending probe | `t_s9x` (95) | 1 |
| No text for a pending job | `t_s9x` (95) | 4 |
| Pending static job falls back to the INF reader | `t_s9x` (95) | 1 |
| Device row not written before its job | `t_s9x` (95) | 2 |
| `/verify` keeps the replaced hash | `t_s9x` (95) | 2 |
| `RDCHPS.SET` read without its generations | `t_s9x` (95) | 6 |
| `RDCHSMB.INI` read without its generations | `t_s9x` (95) | 6 |
| Legacy backup rewritten as a generation | `t_s9x` (95) | 2 |
| Legacy side copy not read | `t_s9x` (95) | 1 |
| Settings program on the planner's VxD-only plan | `t_s9x` (95) | 1 |
| `/verify` ignores a failed record write | `t_s9x` (95) | 1 |
| Torn first `.NEW` read as an unreadable record | `t_s9x` (95) | 1 |
| Kit bytes in the install directory not claimed | `t_s9x` (95) | 1 |
| Interrupted job not read back at handback | `t_s9x` (95) | 1 |
| Interrupted jobs not settled before a rerun | `t_s9x` (95) | 1 |
| Restored original named as changed | `t_s9x` (95) | 1 |
| Saved sets deleted without settling | `t_s9x` (95) | 4 |
| Removal goes on after a pending handback | `t_s9x` (95) | 1 |
| Older record not read back at `/verify` | `t_s9x` (95) | 2 |
| Live files written with no line queued | `t_s9x` (95) | 2 |
| The three files replaced one by one | `t_s9x` (95) | 2 |
| INI files written in place | `t_s9x` (95) | 4 |
| Cancel swaps the hashes of a finished file | `t_s9x` (95) | 2 |
| Queued work not noticed | `t_s9x` (95) | 2 |
| Own files written in place | `t_s9x` (95) | 2 |
| Every new INF is the job's | `t_s9x` (95) | 3 |
| Any INF adopted | `t_s9x` (95) | 1 |
| Not-found fails the handback | `t_s9x` (95) | 1 |
| Setup's own lines recovered | `t_s9x` (95) | 1 |
| WININIT.INI written in place | `t_s9x` (95) | 2 |
| A torn INF copy is another INF | `t_s9x` (95) | 1 |
| Rollback writes in place | `t_s9x` (95) | 1 |
| A failed rollback deletes the saved original | `t_s9x` (95) | 2 |
| A key deleted before it is restored | `t_s9x` (95) | 1 |
| Recovered work not written out | `t_s9x` (95) | 2 |
| Rollback file by file | `t_s9x` (95) | 2 |
| Rollback not recorded ahead | `t_s9x` (95) | 2 |
| WININIT.INI always renamed | `t_s9x` (95) | 2 |
| Any class key named after a job is new | `t_s9x` (95) | 1 |
| Binding compared by loader and class only | `t_s9x` (95) | 1 |
| Unresolved work forgotten at /verify | `t_s9x` (95) | 1 |
| Rollback drops the queue it needs | `t_s9x` (95) | 3 |
| A queued replacement taken back | `t_s9x` (95) | 4 |
| A long queue worked beside | `t_s9x` (95) | 1 |
| Shared SMBus key cleaned | `t_s9x` (95) | 3 |
| The driver goes under a device that uses it | `t_s9x` (95) | 2 |
| A held deselection forgotten | `t_s9x` (95) | 1 |
| VxD-only clears unresolved work | `t_s9x` (95) | 2 |
| Untouched keys put back over a change | `t_s9x` (95) | 1 |
| A taken-over class key deleted | `t_s9x` (95) | 1 |
| A replaced INF claimed | `t_s9x` (95) | 1 |
| A failed handback removes the device | `t_s9x` (95) | 2 |
| The platform's bus INF deleted | `t_s9x` (95) | 1 |
| A queued move not noticed | `t_s9x` (95) | 1 |
| A saved copy not told from other files | `t_s9x` (95) | 1 |
| USB without the settings program | `t_s9x` (95) | 1 |
| A device out of Setup's hands waited for | `t_s9x` (95) | 1 |
| USB beside a foreign mouse driver | `t_s9x` (95) | 2 |
| The registry never flushed | `t_s9x` (95) | 1 |
| Files deleted before the flush | `t_s9x` (95) | 1 |
| INI files changed before the flush | `t_s9x` (95) | 1 |
| The helper's keys not flushed | `t_s9x` (95) | 1 |
| Lost originals refused | `t_s9x` (95) | 3 |
| An absent SMBus controller fails the removal | `t_s9x` (95) | 1 |
| An unreadable original INF taken as there | `t_s9x` (95) | 1 |
| A changed saved copy deleted | `t_s9x` (95) | 1 |
| An unqueued stage waited for | `t_s9x` (95) | 1 |
| WININIT.INI grows | `t_s9x` (95) | 1 |
| END taken for the end | `t_s9xwin` | 1 |
| A marker with no process ignored | `t_s9xwin` | 2 |
| The marker's age ignored | `t_s9xwin` | 2 |
| A copy with a new date | `t_s9xwin` | 6 |
| A broken file taken for someone's | `t_s9x` (95) | 2 |
| A later change taken for a broken file | `t_s9x` (95) | 1 |
| The removal keeps a broken file | `t_s9x` (95) | 1 |
| Unknown bytes replaced without a copy | `t_s9x` (95) | 8 |
| A rollback deletes the kept copy | `t_s9x` (95) | 1 |
| A removal that waits for a lost original | `t_s9x` (95) | 1 |
| A newer bus file replaced | `t_s9x` (95) | 1 |
| The kept copies not named | `t_s9x` (95) | 1 |
| Emptied file taken for someone's | `t_s9x` (95) | 2 |
| Emptied record taken for a damaged one | `t_s9x` (95) | 2 |
| `WININIT.INI` deleted with its lines | `t_s9x` (95) | 1 |
| File deleted with its clusters | `t_s9xwin` | 1 |
| Emptied marker waited for | `t_s9xwin` | 1 |
| Empty `PLAT.VXD` taken for a platform | `t_s9x` (95) | 2 |
| Empty file taken for an original | `t_s9x` (95) | 1 |
| Empty `WININIT.INI` hides its whole copy | `t_s9x` (95) | 1 |
| Empty legacy file hides its side copy | `t_s9x` (95) | 1 |
| Cleared bindings stay | `t_s9x` (95), `t_kinds_changes` alone | 5 |
| Cleared kind keeps the settings program | `t_s9x` (95), `t_kinds_changes` alone | 8 |
| Mouse driver taken out before the bindings and SYSTEM.INI | `t_s9x` (95), `t_kinds_interrupted` alone | 2 |
| A removed file leaves the record at once | `t_s9x` (95), `t_kinds_interrupted` alone | 1 |
| Start menu item made before the record names it | `t_s9x` (95), `t_kinds_interrupted` alone | 2 |
| Item taken out by a stopped run not made again | `t_s9x` (95), `t_kinds_interrupted` alone | 2 |
| `/NOTP` not written | `t_s9x` (95), `t_kinds_notp` alone | 2 |
| `/NOTP` of the user claimed | `t_s9x` (95), `t_kinds_notp` alone | 5 |
| `/NOTP` stays when touch pads come back | `t_s9x` (95), `t_kinds_notp` alone | 2 |
| Exclusions stay at the removal | `t_s9x` (95), `t_kinds_notp` alone | 1 |
| Replaced `TouchEnable` not saved | `t_s9x` (95), `t_kinds_touch_enable` alone | 2 |
| Choice recorded before the end | `t_s9x` (95), `t_kinds_record` alone | 2 |
| Choice not recorded | `t_s9x` (95), `t_kinds_first_run` alone | 3 |
| Declined kinds not recorded | `t_s9x` (95), `t_kinds_notp` alone | 2 |
| Ticks fed back as the choice | `t_s9x` (95), `t_kinds_dialog` alone | 1 |
| A locked row takes a click | `t_s9x` (95), `t_kinds_dialog` alone | 1 |
| Waiting kinds give no result 4 | `t_s9x` (95), `t_kinds_waiting` alone | 2 |
| Every row cleared does nothing | `t_s9x` (95), `t_kinds_all_off` alone | 2 |
| Locked program dropped | `t_s9x` (95), `t_kinds_locked` alone | 1 |
| Bus taken out under a held controller | `t_s9x` (95), `t_kinds_smbus` alone | 1 |
| Wheel helper installed for any kind | `t_s9x` (95), `t_kinds_serial` alone | 1 |
| Another mouse driver takes the install out | `t_s9x` (95), `t_kinds_record` alone | 1 |
| Unfinished first install taken as a choice | `t_s9x` (95), `t_kinds_record` alone | 6 |
| `/purge` keeps the settings | `t_s9x` (95), `t_kinds_purge` alone | 1 |
| Older platform input hidden by the choice | `t_s9x` (95), `t_kinds_old_platform` alone | 1 |
| No port greys the touch row | `t_s9x` (95), `t_kinds_serial_later` alone | 4 |
| Serial route beside a USB screen that waits | `t_s9x` (95), `t_kinds_serial_later` alone | 1 |
| Touch row does not name the port | `t_s9x` (95), `t_kinds_serial_later` alone | 3 |
| Kind named with `/add:` not planned on I2C | `t_s9x` (95), `t_kinds_i2c_asked` alone | 2 |
| Every pointer kind planned on I2C when one is named | `t_s9x` (95), `t_kinds_i2c_asked` alone | 2 |
| I2C planned beside PS/2 unasked | `t_s9x` (95), `t_kinds_i2c_asked` alone | 3 |
| Row claims an I2C device nobody saw | `t_s9x` (95), `t_kinds_i2c_asked` alone | 1 |
| Kinds left out turned off before the devices are bound | `t_s9x` (95), `t_kinds_only_pointer` alone | 2 |
| Kinds served again turned on after the old driver goes | `t_s9x` (95), `t_kinds_only_pointer` alone | 2 |

One altered copy passed every check: the record not written again before
each handback job of a removal. A stop there leaves a row for a device
already handed back, which the rerun finds bound by its own driver and
drops, so that write is not shown to be needed by these suites.

No test shows these: the flush before a Start menu item and the
one before Setup reports its result, which come after another flush; the
real `RegFlushKey`, which only the guest readings call; and that a marker
listing that breaks off is taken for a running helper.

The import checkers were judged the same way: `check-imports9x.py`
failed an allow list without ExitWindowsEx, an image of subsystem
version 4.0 and an allow list naming `SHELL32.DLL`; the helper's
checker failed each of its five altered cases in its self-test. The
build's stamp comparison failed a wrong id, an image whose stamp was
changed and an id that is only a prefix of the stamp.

## Release layout

`scripts/test_package.py` ran 56 tests, 4 skipped, OK, with the
`RDCHDI.EXE`, `PLAT.VXD` and `PLATDEV.INF` draft rows of both 9x
folders in the layout and its independent payload table.
