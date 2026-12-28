<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Slice 4 single host readings

The initial commands below ran from the winhid root. For the WSL commands,
TMPDIR was the permitted scratch directory, and p was the supplied
platform checkout's src directory in WSL syntax. For the Windows
commands, PLATFORMDIR, WATCOM and NASM were the supplied checkout
and kits, TEMP and TMP were the permitted scratch directory, and
DDK30INC and DDK31INC were the public 3.0 and 3.1 DDK include
directories. These are host and binary-inspection readings.

## Static image

```powershell
cmd.exe /d /c src\vxd\build-386.cmd
python -B src/vxd/test/s4ddb.py . out/386/RDCHID.386 "$env:PLATFORMDIR/src/common/winusb9x/vxdsvc.inc" "$env:DDK30INC" "$env:DDK31INC"
python -B src/vxd/test/winmouseps2.py
```

The static check initially exited 1 because the static entry was
absent. The initial build linked RDCHID.386 with 10 preload pages.
The linked DDB was 6D42h, RDCHID, version 1.0, SDK 0300h, and order
A0000001h. The singleton export, locked objects, absence of imports,
and encoded VMM, VPICD, and VKD service ordinals passed against both
DDK header tables. The existing Win16 branch fixture passed all
seven cases, including BIOS fallback for synchronous status zero.

The changed shared translation unit also compiled as a 9x object.

```powershell
$env:INCLUDE = "$env:WATCOM/h"
& "$env:WATCOM/binnt64/wcc386.exe" -q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei -nt=_LTEXT -nc=CODE -DWIN9X -DPKG_HID -Isrc/dos/core -Isrc/include -Isrc/vxd "-I$env:PLATFORMDIR/src/common/winusb9x" "-fo=$env:TMP/s4-smbtp-9x.obj" src/core/smbus/dos9x/smbtp.c
```

The compiler returned zero and wrote a 14873-byte object.

## Lifecycle and ownership

```sh
gcc -std=c89 -Wall -Wextra -Werror -o "$TMPDIR/ts4owner" src/vxd/test/ts4owner.c src/vxd/s4owner.c
"$TMPDIR/ts4owner"

gcc -std=c99 -Wall -Wextra -Werror -D__cdecl= -I src/vxd -I src/vxd/test -I src/dos/core -I src/include -I "$p/common/winusb9x" -I "$p/host/9x/vxd" -I "$p/host/9x/inc" src/vxd/test/ts4host.c src/vxd/s4owner.c -o "$TMPDIR/ts4host"
"$TMPDIR/ts4host"
```

The owner fixture initially failed to compile before its header and
implementation existed. It subsequently printed
`S4 owner fixture passed`. Cases included /NOSMB, unsupported pad
kind, failed identification, owner-only events, runtime return, failed
PS/2 restart and teardown. The lifecycle fixture initially failed the
occupied IRQ check. With the check in place it printed
`S4 static lifecycle and pointer callback fixture passed`. It covered
system-VM registration, the occupied IRQ refusal, exclusive claim
with no platform, callback preservation and delivery, the pre-existing
platform guard, timeout rollback, startup timer failure and exit cleanup.

## i801 and shared paths

```sh
gcc -std=c99 -Wall -Wextra -Werror -DS4_STATIC -I src/vxd/test -I src/dos/core -I src/include -I src/core/smbus/dos9x -I "$p/common/winusb9x" src/vxd/test/ts4smb.c -o "$TMPDIR/ts4smb"
"$TMPDIR/ts4smb"

gcc -std=c99 -Wall -Wextra -Werror -Wno-sign-compare -D__cdecl= -DPKG_HID -DWIN9X -I src/vxd/test -I src/dos/core -I src/include -I src/core/smbus/dos9x -I src/vxd -I "$p/common/winusb9x" src/vxd/test/tsmbwait.c -o "$TMPDIR/tsmbwait"
"$TMPDIR/tsmbwait"

gcc -std=c99 -DTEST_KBC -I src/dos/core -I src/include src/core/ps2/dos9x/test/ps2test.c -o "$TMPDIR/s4ps2test"
"$TMPDIR/s4ps2test"
```

The static i801 fixture initially reported zero for busy, timeout,
foreign semaphore, AUXCTL and ELAN with the shared driver alone.
The foreign Host Notify check also failed before the static guard.
The final fixture returned zero with
`S4 i801: busy 1 timeout 1 foreign semaphore 1 AUXCTL 1 ELAN 1 notify 1 retire 1`.
The existing 9x SMBus fixture passed the frozen-clock host acquisition,
transaction kill and owner retirement cases. The existing PS/2
fixture printed `8042 command byte: ok` and `ps2: ok`. Its build
emitted format-width warnings in inherited diagnostic calls on the
WSL host.

For the existing RMI4 and ELAN model, the two stale include paths
were resolved in a scratch copy. Its mock firmware enabled the host
before the positive probe and the fixture expected zero PCI I/O
enable writes. The original fixture source was left in place.

```powershell
$path = 'src/core/smbus/dos9x/test/smbtest.c'
$model = [IO.File]::ReadAllText((Join-Path (Get-Location).Path $path)).
    Replace('../../../core/ptp.c','ptp.c').
    Replace('../../../core/smbtp.c','smbtp.c').
    Replace('    granted_port = BASE;', "    granted_port = BASE;`r`n    pcicfg[0x40] = 1;").
    Replace('pci_io_enables == 1','pci_io_enables == 0')
[IO.File]::WriteAllText((Join-Path $env:TEMP 's4-rmi.c'), $model, [Text.Encoding]::ASCII)
```

```sh
gcc -std=c99 -Wno-format -DS4_STATIC -I src/dos/core -I src/include -I src/core/engine/dos9x -I src/core/smbus/dos9x -I src/core/smbus/dos9x/test "$TMPDIR/s4-rmi.c" -o "$TMPDIR/s4-rmi"
"$TMPDIR/s4-rmi"
```

The RMI4 model read x motion 122, y motion 0, and scroll -8. The
ELAN model read x motion 108 and saw Host Notify. The run ended
with `smbus: ok`.

Direct RDCHID delivery through an existing VMD registration and
Q28 per-VM delivery remain open. Without a detected older owner, the
occupied-IRQ result permits the existing Win16 BIOS/VMD path. Startup
in both VMMs, IRQ suppression and exit to DOS still need guest readings.

## Static admission and lifecycle

The initial static build and the DDB, locked-object and service-ordinal
check passed against the public 3.0 and 3.1 DDK tables. The image linked
with 10 preload pages. The binary check found the inherited controller
diagnostic in the unfixed image and confirmed its absence with tracing
disabled for the static input modules. The host fixture builds once with production
admission and once with a modeled qualified route (-DQUALIFY_POINTER).
The initial GCC fixture used the same flags and include paths listed
above for ts4host. The modeled build added -DQUALIFY_POINTER. The
following invocations select each case independently.

```sh
for case in q28 plat-v86-present plat-v86-irq-busy profile; do
    "$TMPDIR/ts4host-default" "$case" || exit
done
for case in replay-partial replay-zero runtime runtime-retire owner-return exit rollback ccb-exit ccb-ambiguous; do
    "$TMPDIR/ts4host-qualify" "$case" || exit
done
```

| Case | Unfixed host | Initial static host |
| --- | --- | --- |
| q28 | Claimed free IRQ 12 without a per-VM feed. | Refused both free and occupied IRQ 12 before starting PS/2. |
| plat-v86-present, plat-v86-irq-busy | Looked up the PLAT V86 entry. | Both cases find the same V86 entry and block the claim. The second case also models occupied IRQ 12. Neither makes a PLAT PM call. |
| profile | Applied SYSTEM.INI flags. | Ignored them. |
| replay-partial, replay-zero | Failed to deliver the retained release on retry. | Delivered the original sequence once and in order after VKD accepted the remainder. |
| runtime | Left the SMBus runtime timer stopped after a failed rearm. | Rearmed from the next VM event and polled SMBus. |
| runtime-retire | Left SMBus running without a timer when the retry also failed. | Retired the route and delivered the held-button release. |
| owner-return | Returned to PS/2 and released the delivered buttons. | Same result. |
| exit | Discarded the release during normal system-VM termination. | Stopped the route and delivered the release during system-VM termination. |
| rollback, ccb-exit | Overwrote keyboard-side state. | Restored auxiliary bits while preserving the changed keyboard-side state. |
| ccb-ambiguous | Wrote the startup byte regardless of current state. | Declined the auxiliary write when the command-byte replies disagreed. |

The GCC owner, static i801 and SMBus wait fixtures passed. The DOS
PS/2 fixture passed with the inherited GCC format-width warnings.
The Open Watcom PKG_HID PS/2 fixture passed. The lifecycle gates
using the pinned platform sources passed 1047 checks for tvxdlife,
162 for the Have Disk fixture, 3762 for thidlife, and 16 for
tvxdlife31. The keyboard log and Win16 PS/2 branch checks passed.

## Controller and callback regression fixtures

The GCC host fixture includes the shared controller code with modeled
8042 I/O, VMM services, PS/2 reset and VKD acceptance. No keyboard bytes
are printed. The qualified build enables the test gate only. The
production build keeps the gate closed. The compiler and include flags
for both builds are as above.

```sh
for case in q28 plat-v86-present plat-v86-irq-busy winusb-v86-present profile; do
    "$TMPDIR/ts4host-default" "$case" || exit
done
for case in replay-partial replay-zero runtime runtime-retire owner-return \
    exit rollback ccb-exit ccb-ambiguous ccb-key ccb-late \
    owner-return-backpressure rollback-replay rollback-idle no-idle \
    no-event-timer unregister-held probe-fallback probe-fallback-replay \
    exit-backpressure exit-backpressure-event exit-backpressure-final \
    ccb-retry runtime-retire-ambiguous restore-write restore-close \
    registration-backpressure no-priority-event startup-rollback-write \
    focus-event focus-exit deferred-event registration-outcome \
    registration-cancel giveback-limit giveback-cancel; do
    "$TMPDIR/ts4host-qualify" "$case" || exit
done
"$TMPDIR/ts4host-qualify" registration-outcome queued
"$TMPDIR/ts4host-qualify" registration-outcome filtered
python3 -B src/vxd/test/winmouseps2.py "$TMPDIR/ts4host-default"
```

| Case | Before | After |
| --- | --- | --- |
| ccb-key | An in-flight keyboard byte caused setup to fail and was lost. | The shared transaction classified it, completed setup and replayed it once. |
| ccb-late | Registration failed with a pending controller reply. | The shared failure path drained the late reply while the keyboard interface was inhibited. |
| plat-v86-present, plat-v86-irq-busy, winusb-v86-present | PM status allowed BIOS programming despite an older owner that could intercept it. | Claim stays closed and the actual PM result selects leave-alone in the Win16 branch fixture. |
| probe-fallback, probe-fallback-replay | A failed SMBus identification followed by working PS/2 setup registered only if VKD replay was empty. | Both cases register. With backpressure the route waits for replay, restarts and delivers PS/2 motion. |
| exit-backpressure | Zero acceptance at system-VM termination stranded replay. | A subsequent idle callback completes replay. Separate event and System_Exit cases also accept the retained input. |
| ccb-retry | A transient fresh-read failure after PS/2 stop lost the saved auxiliary bits. | With aux disabled at entry, a second fresh validated transaction restores its original bits and preserves the changed keyboard-side bits. |
| runtime-retire, runtime-retire-ambiguous | The consumer received no route-loss indication. | The consumer receives route loss after the release. Modeled BIOS motion resumes with valid give-back, while ambiguous give-back retains the snapshot and selects leave-alone. |
| owner-return-backpressure | Partial VKD acceptance stranded the route in Returning. | SMBus stops and releases the held level. PS/2 remains quiescent until replay drains, then resets and restarts. |
| rollback-replay | Rollback canceled the only wakeup with replay pending. | System-VM idle can drain replay after rollback. |
| no-event-timer | The route remained live with no wakeup. | IRQ 12, transport and pointer admission retire immediately. System-VM idle delivers the final release and route loss, allowing modeled BIOS motion to resume. It also drains replay. A foreign VM callback does neither. |
| unregister-held | Unregister during callback delivery lost the held level. | The release arrives before unregister returns. |
| Priority event cancellation | The linked thunk failed the argument check. | The linked thunk loads ESI from the event-handle argument and EBX from the VM argument before calling the service. |

The rollback-idle case also drains replay after both wakeup allocations
fail during startup rollback. The no-idle case refuses qualified
registration before touching aux when VMM declines the idle callback.
The ccb-exit and rollback cases verify restoration of aux bits and
preservation of live non-clock keyboard bits. As in slice 0, the shared
transaction temporarily inhibits and then reopens the keyboard interface.

Both host builds passed all 29 cases in total. The Win16 decision
fixture passed 13 cases, including three production PM results and
route-loss decisions for valid give-back, unresolved give-back and a
duplicate notice. The packaged and old Windows mouse sources assembled.
The image linked with 10 preload pages. The linked DDB, locked objects,
service ordinals and cancellation arguments passed using the public
3.0 and 3.1 DDK headers. Both keyboard log checks passed.

The GCC owner, static i801, SMBus wait, DOS PS/2 and PKG_HID PS/2
fixtures passed. The GCC PS/2 builds had inherited format-width
warnings. The scratch RMI4 and ELAN model passed with the adjustments
above. Coexistence passed 42 checks, the I2C core fixture passed 29,
and the C-only Windows 3.x poll fixture passed 16. With Open Watcom, the PKG_HID PS/2
and SMBus wait fixtures passed, along with tvxdlife (1047 checks),
Have Disk (162), RDCHID life (3762) and Windows 3.x poll recovery (16).

Shared edits are in commits of their own, apart from the static feature

- src/core/smbus/dos9x/smbtp.c carries the static-only changes, with
  ts4smb.c. Its WIN9X output matched the slice base with and without
  PKG_HID after removing preprocessor line markers and blank lines.
- src/core/ps2/dos9x/kbc.c carries the static-only snapshot and checked
  restore hooks, with s4kbc.h.
- src/dos/win/winmouse.asm, hidid.h and hidid.inc carry the route-loss
  callback, and src/vxd/test/winmouseps2.py exercises the shared Win16
  decisions for the static PM status and route-loss callback.

## Checked give-back and deferred delivery

The qualified GCC host included the shared controller transaction
and modeled port I/O, VMM wakeups, VKD focus and Win16 callback
effects. The startup, runtime write and close recovery, focus event
and exit, deferred event, and two PM admission invocations failed
before the driver changes. The added Win16 decision for give-back
completion also failed before the consumer change.

| Case | Before | After |
| --- | --- | --- |
| startup-rollback-write | The first command-byte write changed the aux bits, A8h and both rollback writes timed out, and PM function 4 permitted BIOS programming. | The original aux bits survive. Function 4 and READY report leave-alone until a checked runtime restore succeeds and notifies the client. |
| restore-write, restore-close | After the leave-alone notice, clearing the fault during normal use left the route disabled. | A timer-driven event retries the write case, and system-VM idle retries the close case. Each sends completion after checked give-back, and modeled BIOS motion resumes. |
| giveback-limit, giveback-cancel | | Repeated failure stops automatic attempts after eight timed retries and preserves the leave-alone status. Unregister cancels the callback even when later rollback succeeds. |
| focus-event, focus-exit | VKD received the queued input while the focus VM was creating or could not execute. | The event and termination paths leave replay queued until the focus VM can run. |
| deferred-event, no-priority-event | Two timeouts retired the route even with an allocated event. | An allocated event survives five more timeouts and dispatches normally. Two failed allocations still retire the route and system-VM idle completes cleanup. |
| registration-outcome, registration-backpressure, registration-cancel | PM function 1 differed with empty and backpressured replay. | Empty, queued and filtered input give the same PENDING result and eventual successful READY. Repeated registration while blocked starts no controller transaction. Unregister cancels queued registration. |
| Win16 give-back completion | The retired route ignored the completion and stayed quiet. | The waiting client enables BIOS on the success notice. A duplicate without a waiting or active route stays quiet. |

All 43 static host invocations and 14 Win16 decisions passed. The
production fixture kept Q28 closed. The owner and static i801
fixtures, SMBus wait and retirement, DOS and PKG_HID PS/2, and the
scratch-adjusted RMI4 and ELAN model passed. The GCC PS/2 builds
emitted inherited format-width warnings. Coexistence passed 42 checks,
I2C core passed 29 and Windows 3.x poll recovery passed 16.

Open Watcom passed the PS/2 and SMBus wait fixtures, VxD lifecycle
(1047 checks), Have Disk (162), RDCHID controls (21), RDCHID lifecycle
(3762) and Windows 3.x poll recovery (16). The 9x SMBus object compiled.
WIN9X preprocessing of the shared controller and SMBus files matched
the slice base in both legacy and PKG_HID configurations after removing
line markers and blank lines.

Both keyboard log checks passed. The static entry and both packaged
and old Windows mouse sources assembled. The static image linked with
10 preload pages and passed DDB, locked-object, import,
cancellation-argument and service-ordinal checks against the public
Windows 3.0 and 3.1 DDKs.

## Successor, registration wakeup, exit and Host Notify

The commands ran from the winhid root under WSL with GCC. p was the src
directory of a `git archive` export of the platform pin. The fixture
flags are those listed above for ts4host and ts4smb.

```sh
for case in giveback-successor exit-late-giveback exit-crash-giveback \
    registration-wakeup registration-no-wakeup; do
    "$TMPDIR/ts4host-qualify" "$case" || exit
done
"$TMPDIR/ts4host-qualify" registration-no-wakeup queued
"$TMPDIR/ts4smb"
python3 -B src/vxd/test/winmouseps2.py "$TMPDIR/ts4host-default" "$TMPDIR/ts4host-qualify"
```

Each new case failed against the driver before its change and passed
after it.

| Case | Before | After |
| --- | --- | --- |
| giveback-successor | With IRQ 12 virtualized by another device after RDCHID's release, a deferred give-back wrote the controller and announced BIOS readiness. | The deferred attempt finds IRQ 12 virtualized, drops the snapshot and makes no controller access through idle, event, timer, unregister and exit. Function 4 and READY report leave-alone. |
| exit-late-giveback, exit-crash-giveback | A deferred give-back at Sys_Critical_Exit, or at a System_Exit without Sys_VM_Terminate, opened a controller transaction and queued keyboard input that no replay could deliver. | No controller access at those messages. The modeled keyboard byte stays in the controller. |
| registration-wakeup | A failed event allocation left function 1 PENDING with no timeout armed. | The request arms a timeout. Its ticks retry the event, which then completes registration with READY. |
| registration-no-wakeup | With both allocations refused, function 1 returned PENDING with no wakeup. | Function 1 refuses at once with no registration kept, and function 4 permits BIOS setup. |
| registration-no-wakeup queued | Wakeups armed for queued keyboard input turned the same refusal into PENDING. | The same refusal as with no queued input. |
| ts4smb foreign notify, foreign poll | A refused probe while a foreign agent held the semaphore, and a poll during a foreign transaction, each cleared the pending notification. | Both leave it pending. A successful probe clears a stale notification after identifying the pad, and a poll with the semaphore free clears its own. |

The rollback-idle and registration-backpressure cases now refuse the
wakeups after registration, because registration itself needs one.
The ts4host win16-register case answers function 1 and function 4 for
a given BX. winmouseps2.py derives the BX that Enable passes and runs
it. The Windows 3.x branch gets FFFFh and then the BIOS route, and the
Windows 95 branch gets PENDING. That is the record 0010 disposition
for the front end, not a new 3.x binding.

All 49 static host invocations and 16 Win16 decisions passed. The
production fixture kept Q28 closed. The owner, static i801 and SMBus
wait fixtures passed. ps2test passed for DOS (TEST_KBC) and 9x (PKG_HID)
with the inherited format-width warnings, and both DOS handoff fixtures
passed. The scratch-adjusted RMI4 and ELAN model passed with Host Notify
seen. Coexistence passed 42 checks, I2C core 29 and the C-only Windows
3.x poll fixture 16. Both keyboard log checks passed.

With Open Watcom, the PKG_HID PS/2 and SMBus wait fixtures passed, along
with tvxdlife (1047 checks), Have Disk (162), RDCHID controls (21),
RDCHID life (3762) and Windows 3.x poll recovery (16). The 9x SMBus
object compiled. WIN9X preprocessing of kbc.c and smbtp.c matched the
slice base in legacy and PKG_HID configurations. The static entry and
the packaged and old Windows mouse sources assembled. The static image
linked with 10 preload pages and passed the DDB, locked-object, import
and service-ordinal checks against the public Windows 3.0 and 3.1 DDKs.

## Init-time services, idle client and termination

The commands and flags are as in the previous section. The run counts
`registration-no-wakeup queued` with the other invocations.

```sh
for case in init-services idle-client idle-foreign-vm exit exit-backpressure \
    exit-backpressure-event exit-backpressure-final; do
    "$TMPDIR/ts4host-qualify" "$case" || exit
done
"$TMPDIR/ts4host-default" q28
"$TMPDIR/ts4smb"
```

| Case | Before | After |
| --- | --- | --- |
| init-services, q28 | The INT 15h hook and the idle callback were requested after initialization. Hook_V86_Int_Chain is available during initialization only (3.1 VDAG). | A qualified image installs both at Device_Init, once each, and ps2.c's later hook request reports that result. The production image calls neither. |
| idle-client | The idle callback used the EBP it was given as the client pointer. | It reads the system VM's CB_Client_Pointer. The modeled callback sees that client. |
| idle-foreign-vm | With another VM current, idle completed registration through nested execution. | Replay still runs. READY and controller start wait for an idle pass with the system VM current. |
| exit, exit-backpressure, -event, -final | Sys_VM_Terminate called the Win16 client with the held button release. | No Win16 call at termination. The release is dropped, as at System_Exit. |
| ts4smb refused probe, semaphore free | The only refused-probe check also held the semaphore, so early clearing at setup went unseen. | A probe refused because the pad does not answer, with the semaphore free, must leave the notification pending. |

Each ts4host case failed against the driver before its change, with the
production build built for the comparison so that ps2.c's hook request
reaches the modeled service. The ts4smb check passes on this branch and
fails when setup clears the notification before identification.

All 52 static host invocations and 16 Win16 decisions passed, with the
remaining gates as in the previous section. The Open Watcom static build
linked with 10 preload pages and passed the DDB, locked-object and
service-ordinal checks, including Get_Cur_VM_Handle. The Watcom lifecycle
suites passed with the counts above.

Seven altered copies of the driver were each caught. They dropped the
successor check, allowed a deferred give-back at exit, acknowledged Host
Notify without the semaphore, reused a replay wakeup for registration,
ignored the focus VM flags, cleared Host Notify before identification,
and enabled BIOS from a leave-alone route-loss notice.

## Readings on the landed task 5.11 base

The slice was replayed onto the task 5.11 controller code without
conflicts. That code's kbc_wait_in takes one closing sample after its
50000 polls. The ts4host restore-write fault therefore models two full
waits (2 x 50001 busy samples) so that both merged-byte writes still
time out. No driver code changed. The DOS handoff fixtures were built
with the recipe in [task 5.11's test record](kbc-command-byte.md).

All 53 static host invocations, 16 Win16 decisions and the remaining
GCC gates above passed. Open Watcom passed tvxdlife (1047 checks), Have
Disk (162), RDCHID controls (21), RDCHID life (3762) and Windows 3.x
poll recovery (16). The static image linked with 10 preload pages and
passed the DDB, locked-object and service-ordinal checks. WIN9X
preprocessing of kbc.c and smbtp.c matched the base in legacy and
PKG_HID configurations.

## Outstanding integration

The standalone-front-end milestone is partial. No dedicated
enhanced-mode front end builds the static image path
in item 4.8. The DOS Windows builder still builds PLATMOU with the PLAT
ID, and winstor.asm still names PLAT.386. The builder that uses the
RDCHID PM ID is the 9x builder. The modeled Win16 branch reads cover
the fallback decision. Assembly and paired delivery remain outstanding.

Q28 remains open for the per-VM INT 33h feed and VMD hand-over on both
VMMs. Production IRQ 12 admission stays closed. Q33 remains open for
the validated Setup-supplied RDCHID.INI path. SYSTEM.INI Options remains
ignored. For both PLAT and legacy WINUSB, verifying a registered callback
for the RDC front end and confirming shared delivery remain open.
Their detected API presence selects leave-alone and blocks BIOS
programming through this front end.

Positive standalone PS/2 and SMBus delivery, paired delivery, BIOS
motion after retirement, actual VKD timing and replay, VMM idle
release timing, and the return to DOS still need guest readings.
The host fixture supplies another acceptance opportunity after zero
progress. A real exit that reaches Sys_Critical_Exit with VKD still
refusing input has no qualified give-back path. A route still active at
Sys_Critical_Exit gets its release transaction, and keyboard bytes that
transaction reads have no replay. No guest jobs were
submitted.
