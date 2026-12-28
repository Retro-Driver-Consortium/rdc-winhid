<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Quick save worker host checks

The Open Watcom Win32 host suite passed on the Windows build host. The
standard and early window runs passed 9441 and 9437 checks,
respectively, and the output-limit run passed 52. The suite ran the
quick-save command with fake disk, pipe, console and absent
standard-output handles. It cut the save
at file boundaries through archive close and before publication, with
no final folder or archive after each cut. The next save skipped the
leftover staging directory and published both outputs under a new name.
The ZIP checks read and extracted a stored archive.

The Settings fixture ran with both window builds. Each created the
five-choice combo, read the stored selection and wrote a per-user DWORD.
The fixtures covered invalid values and a selection change that must
leave the stored value alone. Resizing to 120 and 149 pixels laid out
the controls with a clamped height.

The Settings close fixture used events to hold the worker in flight.
Closing signalled cancellation and left the window alive until the
worker event was signalled. The next timer tick closed the window and
released both handles. An altered copy with the cancellation signal
removed failed the fixture.

The GCC C89 RDCHMON host suite passed with MinGW-w64 GCC on Windows.
The fake process exercised busy state, exit results, line endings and
overlong output. Timeout and
Setup quit closed the pipe without another worker wait or read. The
timed-out child stayed live and held the slot until signalled. The
suite rejected six altered copies, covering termination, a wait after
termination, a slot freed at termination, key mapping, path trimming
and a second request during a save. Fake DIOC replies covered 95 versus
98 and Me source selection, short replies, pad readiness, touch
activity, a missing fit and overflow.

NT RDCHMON built with MSVC 6.0 and Open Watcom. RDCHCF32 and RDCHCFN
built with Open Watcom and passed both manifest checks. All three images
retain the baseline x86 GUI subsystem version 3.10. Against the
24cfa0e4 builds, NT RDCHMON adds eight static imports, RDCHCF32 adds
eight, and RDCHCFN keeps its import list. The NT RDCHMON additions
appear in the NT 3.1 export lists. The RDCHCF32 additions appear in the
NT 3.51 export lists. The 9x RDCHMON built with Open Watcom as an x86
GUI subsystem 4.0 image. Its 68 static imports were verified against
the named exports of the Windows 95 RTM OEM retail DLLs.

The earlier client-selection defect is fixed. NT 3.51 and later now
launch RDCHCF32. A single NT 4.0 guest reading of Settings, Calibrate,
Quick save and Diagnostics is owed. The 98 SE and Me tray quick-save
readings with the USB touch model are owed. The 9x tray
probes the record 0013 Status DIOC. A complete zero-row census shows
`No device`. With no present rows, it shows
`Unavailable` when the primary RDCHID source is missing, omits
RDCHCAP_STATUS, or fails the Status request. An absent optional USB
source alone does not mark a successful RDCHID reply unavailable.
The RDCTOUCH source is opened directly on 98 and Me and through the
rdc-winwdm `\\.\WDMKIT` gateway on 95. The tray fixture read a hosted
USB screen through a fake gateway on 95 and closed the gateway binding
before the handle; an altered copy that skipped the gateway was rejected.

The Windows host fixture ran the next save's staging sweep with a
stale lock beside a stale staging directory and ZIP temporary file.
All three disappeared, and a standalone stale lock also disappeared.
A held lock preserved its directory and ZIP temporary file. The fixture
rejected altered copies that required a new lock file, skipped lock
entries, or ignored an unsuccessful lock open. The 9x guest legs still
owe confirmation that FILE_FLAG_DELETE_ON_CLOSE removes a terminated
child's lock. If the lock file survives termination, the next sweep
opens it exclusively and removes it with any remaining staging files.

## NT 3.51 import floor

The rebuilt Open Watcom RDCHCF32 passed the NT 3.51 static import check.
All 182 named imports across five DLLs matched the retail NT 3.51 export
lists in [src/win32/nt351](../../src/win32/nt351/README.md). The image
had no static SHELL32 imports. No runtime fallbacks were needed. The
Windows 95 client import check and the NT 3.1 checks for RDCHCFN and
NT RDCHMON passed. This was a host check of PE imports. An NT 3.51
guest launch is still owed.

| Retail NT 3.51 DLL | SHA-256 |
| --- | --- |
| kernel32.dll | `78c9331410cdbfa3ecc9fae20a89f919580824a218bb4c05b734b53192f9f21e` |
| user32.dll | `a99c97503b767c00515caa975adaceeb2466014b969252c23e485786745c1848` |
| gdi32.dll | `8f04b7f6fc29ce5410f658d7327130f13c071c2447d26b8927e750decfc2e801` |
| advapi32.dll | `691d044ad2a155c61b68340ca5c6564543d03e1b7e5bd80f6dccb5eaccfff143` |
| comdlg32.dll | `a2e5a768728a688742ff25a286b4bd8975a3c4d2b9e7fc3dfa8b88332dc01230` |
| shell32.dll | `635dc42b2e219c286c8dc11fbcc0b12260baba7695abdc0ece8b85e12215f4a7` |

The SHELL32 hash records the extraction. No image imports SHELL32 statically.

The Windows host rerun simulated a standalone stale lock whose
delete-on-close was ignored in each Reports location. The sweep removed
both locks. An altered copy that omitted the explicit delete left both
locks behind and failed. The Win32 suite passed all 9451 regular,
9447 early-window and 52 output-limit checks.

The NT floor fixtures first accepted RDCHCFN and RDCHCF32 against copies
of the NT 3.1 and NT 3.51 export lists, respectively. After CreateFileA
was removed from each copied list, the checker returned a failure and
named the missing import for both images.

## Publication failures

A failed publication keeps the README, the result code and the disk in
step with the smallest change. The README stays inside the archive, so
it is still written before the archive. A failed folder rename removes
the staging folder, its files and the staged ZIP, all of which this save
created under its lock, and never touches a final-named item. These
removals are best effort: an item another program holds without delete
sharing, such as a scanner, stays for the next sweep. The save
then fails and the Documents fallback runs. When only the archive is
missing, either because the staged ZIP could not be written or because
the ZIP rename failed after the folder was published, the save removes
the staged ZIP where it can and returns the incomplete result. If the README and the
report were written as complete, the save appends the README's existing
incomplete line, `Some parts could not be saved.`, to both, in the
staging folder before publication or in the published folder after it.
The tray's incomplete message points to the end of the report, so a
complete report also gets the line when a snapshot or the README is
missing. No new wording is needed. The line is written with the file
open without sharing. After a failed or short write the save tries to
cut the file back to the old end; if the cut-back fails too, part of the
line can remain, and the result is still incomplete. Opening is tried
ten times with nine 100 ms pauses while another program holds the file. A file still held keeps its old text and the
result is still incomplete; this part is best effort.

The Windows host fixture ran real-disk saves in a temporary Reports
folder. A clean save published the folder and archive, left no staging
item or lock, and freed every block it allocated. A foreign folder
planted at the final name before the folder rename left that folder and
its file intact and removed the staging folder and staged ZIP. A
foreign ZIP planted before the ZIP rename stayed intact, the staged ZIP
was removed, and the published README and report ended with the incomplete line.
A staged ZIP that could not be created gave the same lines. A settings
file that could not be created ended the complete report with the
line, and the report inside the archive carried it too. A README held with read sharing for every retry kept its text
while the report gained the line. A README whose reader closed it at
the third pause gained the line. A note write cut short was cut back,
and the README read as before. When the cut-back failed as well, the
README kept the partial line, its handle was closed and the result
stayed incomplete. Before XP the save published the folder
alone, and a failed folder rename there removed the staging folder.
The rename classifier matches the destination's trailing `.zip`, and
the suite passed with its output under a folder named `host.zip`. A cut
between the two renames left the final folder beside its staged ZIP.
After its lock closed, the next save removed the staged ZIP and kept
the published folder. The pre-fix save.c failed the three failure-path
checks. The suite rejected altered copies that left the staging folder,
left the staged ZIP after either rename failure, omitted either README
note or either report note, wrote the report note only after the
archive, did not retry the open, kept a short note,
skipped cleanup on the folder-only branch, or skipped the archive state
release. The tray fixture checked that an incomplete result shows the
approved message that points to the end of the report.

## Tray completion, hot key and exit

The tray host fixture built the 9x tray with a fake worker thread and
hot-key registration. A completion message with the worker still
running waited with a zero timeout and left the worker to the timer.
After the key changed from Ctrl+Alt+F12 to Ctrl+Alt+F9, a queued
Ctrl+Alt+F12 message started no save and Ctrl+Alt+F9 started one. The
pre-fix montray.c failed both checks, and altered copies with a
one-second wait or with the registration test alone were rejected. The
GCC suite checked the key match and the 9x /EXIT post retry. The retry
posts again every 100 ms, accepts a post at the five-second deadline and
then fails, so Setup sees exit 1 when WM_CLOSE never reaches the tray.
Exit 0 means only that WM_CLOSE is queued or no tray runs; the tray and
its quick-save child may still be closing. It rejected altered copies
that ignored the key, ignored the modifiers, posted once or reported
success on a full queue. A second Open Watcom fixture ran the 9x
RDCHMON entry with /EXIT against a fake window, queue, clock and process
exit. It covered no tray, an immediate post, a post after three pauses,
a queue full past the deadline and a failed pause event. It rejected a
caller that posted once and exited 0 and a caller without the retry.

The behaviour of a quick save held on a blocked hub request (the
timeout, the unsignalled timed-out child and the busy slot) is covered
by the host fixtures and by the kill legs only. No guest recipe can hold
a hub request, so the 98 SE and Me tray legs do not include the
ten-minute hold. The kill legs block a probe after REPORT.TXT opens and
terminate it from the guest.
