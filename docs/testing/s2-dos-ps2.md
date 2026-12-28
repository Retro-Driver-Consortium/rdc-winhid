<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Slice 2 DOS PS/2 host readings

Single readings on Windows with WSL. The assembly execution fixtures
substitute host stubs for DOS, BIOS, XMS, VCPI and privileged operations.
The hardware fixture models the controller, device and PIC. There are no
guest or hardware readings.

From the checkout root in WSL, set out to a writable scratch directory.
The 32-bit build uses the DOS core's word sizes for the shared structures.

```sh
export TMPDIR="$out"
plat=${PLATFORMDIR:-../plat-dev}
for mode in arrived resident; do
    case "$mode" in
        arrived) set -- -DTEST_ARRIVED ;;
        resident) set -- -DRDCH_DOS_RESIDENT ;;
    esac
    gcc -m32 -D__cdecl= "$@" -fno-builtin -ffunction-sections \
        -fdata-sections -Wl,--gc-sections \
        -I"$plat"/src/common/winusb9x -I"$plat"/src/host/9x/core \
        -I"$plat"/src/host/9x/inc \
        -Isrc/dos/core -Isrc/include -Isrc/core/ps2/dos9x \
        -o "$out/ownership" src/dos/test/rdchdos.c
    if [ "$mode" = arrived ]; then
        status=0
        "$out/ownership" || status=$?
        test "$status" -eq 1 || exit 1
    else
        "$out/ownership" || exit 1
        for case in time bound drain reset close settle acquire program quiet \
                    yield log foreign init write handoff vectors end masked stall \
                    own guard keep noowner joint xambig unsettled; do
            "$out/ownership" "$case" || exit 1
        done
    fi
done
python3 -B src/dos/test/rdch_loader.py "$out"
python3 -B src/dos/test/rdch_routes.py "$out"
python3 -B src/dos/test/rdch_rollback.py "$out"
python3 -B src/dos/test/rdch_entry.py "$out"
python3 -B src/dos/test/hid_map.py
python3 -I -B src/vxd/test/logcheck.py keyboard .
```

| Reading | Observed result |
|---|---|
| Ownership against the arrived DOS core | Exit 1 at the controller restore assertion for a rejected pad probe. |
| Ownership against the PS/2 resident core | Exit 0. Disabled and conflicting routes left the pad unclaimed. Ambiguity, probe rejection, stream-start failure and controller commit failure retained the fallback. A responsive reset failure allowed enhanced entry without reprogramming. A failed controller-route restore retained DOS ownership. The fixture also covered PIC restoration, IRQ data admission, BIOS and mailbox packets, standard-mode parking, and replay across handover. The publication-order assertion failed before ownership was moved after PIC setup. |
| Resident admission and linked headers | Exit 0. Occupied slots, known duplicate and peer answers, slot exhaustion and malformed image metadata were covered. The assembled SYS and linked BIN headers passed the separate binary checks. |
| BIOS and Windows routes | Exit 0. The fixture covered successful and failed C2h calls, the Win30Fix XMS dispatch, mailbox registration, standard entry and exit, enhanced startup veto, DOS quiescence, exit, and a replaced IRQ vector on return. The absent static-image case exited 5 before the SIS presence check was added. |
| Loader rollback | Exit 0. Partial and full hook lists unwound in reverse order. A repeated rollback left no hook work. The XMS stub observed unlock before free and a retry after a transient error. A permanently failed unlock preserved the ownership state. A failed release of the temporary filler left both live handles available for reverse cleanup. Before the rollback correction this fixture exited 1. |
| Real and VCPI call dispatch | Exit 0. The test covered unavailable entry, invalid index, failed A20, raw selection, VCPI selection, failed VCPI entry, and return to the caller. It exited 2 before the VCPI eligibility check was added. |

The cases below were run individually against the original and updated
resident sources.

| Fixture and case | Before | After |
|---|---|---|
| Ownership `time` | Exited 1. The first poll at 2 ms parked the pad. | The pad stays active on the first poll. |
| Ownership `bound` | Exited 1. Parking kept retrying after the third failure. | The DOS route parks after three failed attempts. |
| Ownership `drain` | Exited 1. Reset was sent without waiting for quiet. | Each attempt consumes at most 32 aux bytes. Continuing output across both attempts prevents reset. A responsive controller permits enhanced entry without native reprogramming. |
| Ownership `reset` | Exited 1 after the first incorrect BAT. | Each reset requires four milliseconds of aux quiet. The second reset succeeds after a valid BAT and ID. |
| Ownership `close` and `settle` | Each exited 1. The close budget was too short. | A persistent IBF stall refuses enhanced entry and keeps the DOS pad route. A transient stall closes successfully and releases saved replay after keyboard enable completes. |
| Ownership `acquire` and `program` | Each exited 1 after an ambiguous command byte. | Acquisition and reprogramming each retry ambiguity once. |
| BIOS and Windows routes, stalled D2h | Exited 9. The data write was attempted with IBF set. | Returns carry with the entry queued. A later attempt delivers it once and advances the tail across the ring boundary. |
| Windows routes with pending replay | Exited 10 with the final controller output still pending. | Startup succeeds after the 250 ms budget, including with pending spill and on the path without a static image. |
| Two ambiguous shutdown reads (`quiet`) | Exited 1 with a shutdown refusal. | A responsive controller permits startup. A persistent close failure still refuses entry. |
| DOS pad reacquisition (`yield`) | Exited 1 when two ambiguous replies left no retry pending. | DOS polling waits for replay to drain. After two ambiguous replies it skips reacquisition at 999 ms and succeeds at 1000 ms. |
| Pending foreign aux output | Exited 1 after entering destructive setup. | Pending aux output stays with the foreign route. With open PIC masks, the confirmed keyboard-disabled transaction identifies a live foreign route before aux programming. In-flight keyboard and aux output are replayed. |
| INIT unwind and later cleanup | Exited 5 with the DOS handle still held. | Failed unlock, free and close retain the outstanding records. The installed device advertises its signature and accepts another cleanup request. The fixture reuses the transient loader PSP and handle. Cleanup closes the private file and restores the caller PSP and critical-error vector. |
| Resident protected-mode stack | Exited 1 because an image with less than 24 KB beyond the loaded file passed. | Admission rejects short or mismatched stack metadata. The linked header and map agree on the 24 KB stack following BSS. |
| COM1 debug copy (`log`) | Exited 1 with no COM1 setup or output. | COM1 initializes to 115200 8N1 and receives a copy of the output when requested. Port E9h continues to receive it. |

The loader stops DOS polling before enhanced startup and gives real-mode
IRQs up to 250 ms to deliver queued output, including a final injection.
The shutdown entry accepts argument 1 to refill the resident ring from
the spill queue. Queue state and output-buffer status control this drain.
A controller failure still refuses startup and writes the base DRAFT
message to the active BIOS display even without /S. Other startup vetoes
leave that message off the display.

An inactive installation from a failed INIT responds to INT 2Fh with its
assigned multiplex ID in AH. AL=00h returns AL=FFh, BX='RD', CX='CH'
and a null ES:DI. The device header continues to answer this installation
check after cleanup.

AL=0Bh is a private RDCHDRV.SYS bootstrap request outside the Q40 public
ABI. On finding its inactive resident, the loader issues the call with
AH set to that multiplex ID, AL=0Bh, EDX='RH3C' for the package image
identity, DI=1 for the RDCHCORE header layout revision, and ESI='RCLN'
for the private loader token. The loader clears BX and CX to avoid
requesting cleanup from an older resident that accepts the discovery
signature. The inactive resident checks all three credentials before
checking DOS state or calling cleanup. AX=2 refuses a credential
mismatch without action. AX=1 means the request needs another attempt
because DOS or cleanup is busy, or a resource could not be released.
AX=0 means the tracked XMS handles and private DOS file are released.
The loader still reports the duplicate installation.

The core file is opened in a private PSP kept inside the resident
extent. DOS INT 21h AH=26h initializes the PSP and the driver installs
an empty job file table at PSP:18h with the count and pointer at
PSP:32h and PSP:34h. The open uses the no-inherit flag. File operations
switch the current PSP for the duration of the DOS call and restore
the caller afterward. A temporary critical-error handler returns Fail
while the private PSP is current, so DOS returns to the driver on a hard
error. The deferred close can run after the transient loader exits and
DOS reuses its PSP.

Both PS/2 command-byte variants, both DOS C handoff fixtures and the DOS
startup entry fixture passed using the commands in
[kbc-command-byte.md](kbc-command-byte.md). The startup entry fixture
takes `"$out" nasm ld` as its arguments. The keyboard log check and
the host map gate also passed.

DRAFT user wording

- Cannot hand over PS/2. The keyboard controller is not responding.
- Driver cleanup did not complete

Wording decided by the maintainers

- Cannot hand over PS/2. Another program is using the pointing device.
- Cannot hand over PS/2. The driver could not be reached.
- RDCHDRV.SYS requires a 386 or later.

## Partial image builds and map

In PowerShell, set WATCOM, NASM and PLATFORMDIR to the supplied kits
and checkout. Set out to a writable scratch directory. Run each image
build independently. The full DOS build and guest queue were not run.

```powershell
cmd /d /c src\dos\build-hid.cmd loader
cmd /d /c src\dos\build-hid.cmd core
```

Both invocations exited 1 at the strict platform check. The
supplied platform checkout was ahead of the pin. The following
read-only comparison had exit 0 and printed no changed paths. The
partial commands below use those matching framework inputs directly.

```powershell
$pin = (Get-Content src/platform.commit).Trim()
git --no-optional-locks -C "$env:PLATFORMDIR" diff --name-only $pin -- src/common/winusb9x src/host/9x/inc
```

```powershell
$env:TMP = $out
$env:TEMP = $out
$env:INCLUDE = "$env:WATCOM/h"
$wat = "$env:WATCOM/binnt64"
$nas = "$env:NASM/nasm.exe"
$cf = @('-DRDCH_DOS_RESIDENT','-q','-bt=windows','-mf','-s','-zl','-ox','-wx','-we','-zp4','-ei','-zm',
        '-Isrc/dos/core','-Isrc/include',
        "-I$env:PLATFORMDIR/src/common/winusb9x",
        "-I$env:PLATFORMDIR/src/host/9x/inc",'-Isrc/core/ps2/dos9x')
$inputFiles = @{
    rdchdos='src/dos/core/rdchdos.c'; hostopt='src/dos/core/hostopt.c'
    winlib="$env:PLATFORMDIR/src/common/winusb9x/winlib.c"
    ptp='src/core/engine/dos9x/ptp.c'
    ps2tp='src/core/ps2/dos9x/ps2tp.c'; kbc='src/core/ps2/dos9x/kbc.c'
}
foreach ($name in $inputFiles.Keys) {
    & "$wat/wcc386.exe" @cf "-fo=$out/$name.obj" $inputFiles[$name]
}
& $nas -f obj -o "$out/rdchentry.obj" src/dos/rdchentry.asm
@"
format raw bin
name RDCHCORE.BIN
option offset=0x80004000
option nodefaultlibs, quiet, eliminate, start=_rdchcore_header, map=rdchcore.map
disable 1023
order clname CODE segment _HDR clname DATA clname FILEEND clname BSS segment _BSSHEAD clname STACK clname ZZEND
file rdchentry.obj, rdchdos.obj, hostopt.obj, winlib.obj, ptp.obj, ps2tp.obj, kbc.obj
library '$env:WATCOM/lib386/dos/clib3r.lib'
"@ | Set-Content -Encoding ascii "$out/rdchcore.lnk"
Push-Location $out
& "$wat/wlink.exe" '@rdchcore.lnk'
Pop-Location
python -B src/dos/check-hid-map.py "$out/rdchcore.map"
$nokbc = python -B src/dos/nokbc-option.py "$env:PLATFORMDIR"
if ($LASTEXITCODE -ne 0) { throw 'Could not read OPT_NOKBC from winapi.h.' }
& $nas -f bin "-DOPT_NOKBC=$nokbc" -Isrc/dos/ -Isrc/include/ "-I$env:PLATFORMDIR/src/host/9x/inc/" -l "$out/rdchdrv.lst" -o "$out/RDCHDRV.SYS" src/dos/rdchdrv.asm
python -B src/dos/test/hid_map.py
python -B scripts/check_log_keys.py
```

The compilations, link, real map gate, loader assembly, map fixture
and keyboard log check each exited 0. The map fixture rejects the
forbidden subsystem symbols, unexpected objects and libraries, and
missing objects or entry symbols. The real map lists the seven DOS
core objects and the arithmetic helpers i8d and i8m. The image files
were 16144 bytes for RDCHDRV.SYS and 22237 bytes for RDCHCORE.BIN.
The assembly listing puts the resident DOS boundary at 1F4Eh.

The Windows 3.x mouse and static front ends need the new installation
signature in their producing slices. The guest tests still need to
check actual boot, XMS or VCPI entry, live BIOS ownership, and Windows
real, standard and enhanced delivery. No roadmap completion was claimed.

The updated resident images also built with Open Watcom under WSL
using the same compiler flags, object list and linker response file.
Use `binl64/wcc386` and `binl64/wlink` with the Linux kit, and `nasm`
for both assembly commands. The referenced framework input paths
matched the platform pin. The map gate and the linked SYS and BIN
header checks passed. After building both images into `"$out"`, run
`python3 -B src/dos/test/rdch_loader.py "$out" --images`.

All fixtures under `src/dos/test`, both base DOS C handoff fixtures
and the base startup-entry fixture passed. Both PS/2 variants, both
keyboard log checks and all 42 VxD coexistence checks passed. The
arrived ownership control returned its expected exit 1. Windows Git
confirmed that the referenced framework input paths match the pin.
The full DOS build remains unverified at the strict platform pin,
and there was no guest run.

## Admission, handoff and failed-INIT follow-up

Single host readings with the same fixture commands and the referenced
framework inputs matching the pin.

| Check | Before | After |
|---|---|---|
| Foreign route | Exited 1 when the route check issued its own command-byte reads. | The shared transaction confirms the route without changing its aux bits. The DOS command-byte fixture also checks replay of in-flight keyboard and aux output and bounded cleanup of ambiguous output before reopening. |
| INIT admission | Exited 1 with no retry armed after pending aux output. | The pending output remains available to its owner. With an idle unclaimed route, polling waits until the one-second deadline and then acquires the pad. |
| Tolerated reset failure | Exited 1 after native reprogramming before enhanced entry. | Continuing output across both drain budgets permits handoff on a responsive controller with no native reprogramming. |
| Controller-route write failure | Exited 1 after handing Windows the DOS route. | Enhanced entry is refused and DOS retains ownership. |
| Deferred file cleanup | The rollback executable exited 3 when the opener PSP and handle were reused. | Cleanup closes through the resident PSP, restores the caller PSP and critical-error vector, and leaves the reused handle alone. |
| Enhanced startup notice | The route executable exited 4 with no controller message on the active display. | The fixture reads the base message after a controller failure and sees no output after a peer or delivery veto. |

The ownership suite and all named cases, admission, routes, rollback,
call dispatch, map fixture, both PS/2 command-byte variants, both DOS
C handoff fixtures, the base startup entry and both keyboard log checks
passed. The arrived ownership control exited 1 at the expected restore
assertion. All 42 VxD coexistence checks passed. The partial Open Watcom
and NASM images passed the real map gate and the linked header checks.
The supplied platform checkout still differs from the pin. The strict
full build and guest and hardware execution remain unverified.

Pad admission, parking and retry state are stored in memory. The
resident image suppresses pad and controller traces from the shared
controller, protocol and gesture code, since controller ambiguity
can defer those operations. The screen notice is reserved for an
enhanced startup controller failure.

## Standard-mode parking and resident recovery

Single host readings with the same fixture commands.

| Check | Before | After |
|---|---|---|
| Standard-mode parking | Ownership exited 1 because the saved command byte disabled the aux clock and the saved PIC masks disabled IRQ 12 and the cascade. | The aux clock and interrupt stay enabled, with the current PIC masks preserved. |
| Repeated standard-mode close failure (`handoff`) | Ownership exited 1 because the DOS route remained active after three failed closes. | Three failed command-byte closes clear the route and stop IRQ 12 decoder input. On standard-mode exit a new INT 33h owner delays recovery. Polling acquires the pad when the owner leaves. |
| Deferred and enhanced acquisition (`vectors`) | Ownership exited 1 because the deferred INIT retry entered the controller after the live IRQ 12 vector changed. | A changed IRQ 12 vector blocks the deferred retry with the PIC inputs masked. A live INT 33h handler blocks enhanced return. Acquisition succeeds after the IRQ 12 vector is restored and INT 33h clears. |
| Failed setup restore (`end`) | Ownership exited 1 because no restore retry was armed. | Failed command-byte writes keep the saved byte pending and cause enhanced startup to return the controller failure. Polling restores the byte and reopens the keyboard even with replay queued. |
| Foreign aux replay | The routes executable exited 11 when masked IRQ 12 held a saved keyboard entry behind foreign aux output. | Keyboard replay proceeds while IRQ 12 is masked. The foreign bytes follow in capture order once IRQ 12 is unmasked. |
| INIT unwind with a covered handler | The rollback executable exited 6 after restoring all vectors. | Rollback leaves the changed IVT entry intact, unwinds the other vectors, and returns a resident extent for the covered handler. |
| Enhanced startup notice | The notice check exited 3 because an unavailable core call displayed the controller message. | A return of -1 vetoes startup silently. A return of 1 vetoes startup and displays the DRAFT controller message. |

The resident ownership suite and all named cases, admission, routes,
rollback, call dispatch, map fixture, both command-byte variants, both
base DOS C handoff fixtures, the base startup-entry fixture, both keyboard
log checks, and all 42 VxD coexistence checks passed. The arrived ownership
control exited 1 at its expected restore assertion. The Open Watcom and
NASM partial images passed the real map gate and linked header checks.
The strict pinned full build and guest and hardware behavior remain
unverified.

## Private failed-INIT cleanup

Single host readings using the fixture commands above.

| Fixture | Before | After |
|---|---|---|
| Loader rollback | Exited 7 when the mismatched package request released retained resources. | Exited 0. Wrong package identity, wrong header revision and missing loader token each return AX=2 with the XMS handles, lock state and file handle preserved. The matching loader receives AX=1 on an incomplete release and AX=0 on a successful retry. |
| Resident admission | Exited 1 because the loader sent no private request to the inactive duplicate. | Exited 0. The loader sends the private registers only for the inactive duplicate and refuses both active and inactive duplicates. |

All six fixtures under `src/dos/test` passed, including the named
ownership cases and the linked image checks. The arrived ownership
control returned its expected exit 1. Both command-byte variants,
both base DOS C handoff fixtures, the base startup-entry fixture and
the linked map gate passed.

## Enhanced exit, controller rollback and foreign replay

Single host readings with the resident fixture commands above.

| Check | Before | After |
|---|---|---|
| Handoff with an input-buffer stall after the fallback write (`stall`) | Ownership exited 1 with DOS still published after the write disabled the aux route. | The keyboard reopen completes before the fallback write. A stall after that write refuses enhanced entry and leaves rollback pending with DOS pad delivery off. Polling waits while an INT 33h owner is live, then restores the native protocol and enabled aux route before publishing DOS ownership. |
| Enhanced exit and delayed ownership recovery (`vectors` and Windows routes) | The routes fixture found DOS polling still disabled after a replaced IRQ 12 vector. The ownership fixture exited 1 because the blocked resume left no acquisition retry. | The 1606h exit clears handover and enables DOS polling with a changed IRQ 12 or INT 15h vector, a live INT 33h owner, or an unavailable core. The poll entry retries resume and proceeds once the route and core are available. The ownership fixture verifies that acquisition issues no controller commands during a conflict and succeeds after INT 33h is cleared. |
| Masked foreign aux route (`masked`) | Ownership exited 1 after entering setup and consuming the pending aux byte with IRQ 12 masked. | IRQ 12 and cascade masks each leave pending aux output alone. With either line masked, a confirmed enabled aux route also prevents pad probing. |
| Foreign replay and a replaced route | The routes fixture exited 12 when a saved aux byte was injected after the IRQ 12 vector changed. | A vector change drops queued aux output even while IRQ 12 is masked. Changing the INT 33h owner also drops it. The ordinary replay case still delivers both queued bytes in order after unmasking. Unsent foreign bytes expire at enhanced handoff. |
| Legacy controller objects | The DOS and 9x move-check objects both differed from their pre-split counterparts. | Both object pairs compare byte for byte. The resident option alone selects unclaimed-route setup. |

The object comparison compiled the pre-split controller source and the
current source in turn from the same scratch filename. Both used the
legacy DOS compiler options `-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`
and the same include paths. The 9x move-check variant added
`-nt=_LTEXT -nc=CODE`. Each compilation used `-zld` to omit source
dependency timestamps. Both object comparisons exited 0.

All six DOS fixtures, including the named ownership cases, passed. The
arrived ownership control exited 1 at the expected restore assertion.
The DOS, resident DOS and 9x command-byte builds passed. The resident
command-byte build uses the DOS fixture command with
`-DRDCH_DOS_RESIDENT` added. Both base DOS C handoff fixtures, the base
startup-entry fixture, both keyboard log checks and all 42 VxD
coexistence checks passed. The partial images passed the linked map and
header checks. The supplied platform checkout differs from the pin, with
matching referenced framework inputs. The strict full build and guest
and hardware execution remain unverified.

## Incomplete hand-over and route conflicts at enhanced startup

Single host readings with the resident fixture commands above.

| Check | Before | After |
|---|---|---|
| Return after an incomplete hand-over (`own`) | Ownership exited 1. After two ambiguous command-byte reads at hand-over left the DOS aux route enabled, the return treated that route as foreign and left the pad off with no retry. | The core records the route it left. On return, with the IRQ 12 and INT 15h vectors still its own, it reacquires the enabled route and keeps the original aux bits for the next hand-over. A failed pad reset that closes with the DOS route enabled returns the same way. A replaced IRQ 12 vector still blocks the return until it is restored. |
| Route conflict at enhanced startup (`guard`) | Ownership exited 1. A replaced IRQ 12 vector with a pending command-byte restore returned the controller failure without any controller access. | The core returns 2 for a route conflict, which the loader treats as a silent veto, and keeps the pending restore or rollback. Once the vector is restored, the restore completes and startup proceeds. A pad that does not take its protocol during a pending rollback on a responsive controller no longer returns the controller failure, and the hand-over completes. |
| Silent veto from the core (Windows routes) | Not covered. | A core return of 2 vetoes startup without the controller message, leaves handover clear and keeps DOS polling. |

All named ownership cases, admission, routes, rollback, call dispatch,
the map fixture, the DOS, resident DOS and 9x command-byte builds, both
base DOS C handoff fixtures, the base startup-entry fixture, both
keyboard log checks, all 42 VxD coexistence checks and the VxD life
test against the pinned platform export passed. The arrived ownership
control exited 1 at its expected restore assertion. Both images built
with Open Watcom and NASM against the pinned platform export without
the checkout pin check; the map gate and linked header checks passed.
The strict full build and guest and hardware execution remain
unverified.

## Route reachability, return from enhanced mode and INIT admission

Host readings, single, with the resident fixture commands above.

| Check | Before | After |
|---|---|---|
| Return after a clean hand-over with the aux route left enabled (`keep`) | Ownership exited 1: the enabled route was treated as foreign and the pad stayed off with no retry. | The return takes the route through the claimed transaction and keeps the aux bits and PIC masks saved before DOS. |
| Enabled aux route at INIT (`noowner`) | Ownership exited 1: no retry and no acquisition. | With IRQ 12 masked the route is left alone and retried; once both lines are open it is taken and its aux bits kept for hand-over. A route with captured aux output (`foreign`) is retried. |
| Incomplete hand-over follow-ups (`own`) | Ownership exited 1 at the PIC check. | IRQ 12 and the cascade stay open after the route is left enabled. A failed reacquisition is retried. After reacquisition and a pad given up by reprogramming, the next hand-over issues no controller transaction. A return whose probe fails, or that never reached the controller, puts back the aux bits found before DOS. |
| Close failure with an immediate rollback (`joint`) | Ownership exited 1 with the controller failure. | The hand-over is retried once and completes. |
| Startup refusals (Windows routes) | The routes executable had no case for a live pad behind a replaced vector; dropping the loader's route check passed every gate. | With the pad live, an IRQ 12 handler without a sharing header refuses startup with the route message and no core call; a sharing header that leads to the resident's handler, and an INT 15h program that passes the probe on, do not refuse. An INT 15h program that does not pass it refuses with the route message. Core results 2 and -1 show the route and core messages. |
| Keyboard bytes after the hand-over budget (Windows routes) | The resident queue kept an entry not delivered within the budget. | The entry is dropped at the end of the budget; the core drops its spill queue on resume. |

Guest reading, single, on the second build machine's DOS images (MS-DOS
6.22 and FreeDOS 1.4) under QEMU TCG with the stock PS/2 mouse, so the
pad stays unclaimed; a test program printed the vectors, followed
interrupt-sharing headers from INT 74h and sent the INT 15h probe.

| System and configuration | INT 74h | INT 15h |
|---|---|---|
| MS-DOS 6.22, default CONFIG.SYS (default STACKS), SMARTDRV | A DOS stack handler with a sharing header leads to the resident's handler. | Covered by SMARTDRV without a sharing header; the probe reached the resident. |
| MS-DOS 6.22, STACKS=0,0 | The resident's handler. | Covered by SMARTDRV; the probe reached the resident. |
| MS-DOS 6.22, default, a chaining INT 15h program after the driver | As the default. | Covered by the program; the probe reached the resident. |
| FreeDOS 1.4, default | A kernel stack handler with a sharing header leads to the resident's handler. | The resident's handler. |
| FreeDOS 1.4, a chaining INT 15h program | As the default. | Covered by the program; the probe reached the resident. |

Without the driver, MS-DOS 6.22 also routes INT 74h through the DOS stack
handler, which shows the handler is installed after the device drivers.
In every case the 1605h and 1606h broadcasts were accepted with the pad
unclaimed. The refusal paths with a live pad were not read on a guest.

## Adaptation to the landed task 5.11 base

The slice was replayed onto the base that carries task 5.11 and slice 4.
The shared controller change kept its own commit; in `kbc.c` the
resident route check follows the slice 4 aux snapshot in the same
transaction, and the resident command-byte cases sit after the landed
deadline cases in `ps2test.c`. The PS/2 core follows the landed base
where the two differ:

| Base behaviour | Core change | Reading |
|---|---|---|
| An ambiguous command byte during standard-mode parking is retried after a second and is not counted as one of the three attempts. | The same in the core's parking. | Ownership `xambig` exited 1 before (the pad parked after three ambiguous stops) and 0 after. |
| A reprogramming after BIOS calls that cannot start its transaction stays pending; a protocol-loss reprogramming that meets an ambiguous command byte is tried again. | The same in the core's poll. | Ownership `unsettled` exited 1 before (no second attempt) and 0 after. |
| The record's wording for the CPU refusal. | The loader's refusal uses it. | The wording decided by the maintainers, listed above. |
| The closing input-buffer sample of `kbc_wait_in`. | Used as landed; the ownership fixture stubs the wait. | Both base DOS C handoff fixtures passed. |

Not taken into this slice: the base's in-memory diagnostic strings and
failure status (slice 6 collectors), and its protocol-loss counter.

All gates above passed on the new base, including the VxD life test with
the pinned platform export; the arrived ownership control exited 1 at
its expected restore assertion.

## Route walk, probe answer and probe points

Single host readings with the Windows routes fixture, which now also
runs the INT 28h handler.

| Check | Before | After |
|---|---|---|
| Sharing-header walk | A header without the short jump or the KB signature, and a chain of eight headers, were not exercised. | Each refuses startup with the route message and no core call; a chain of seven headers reaches the resident's handler. |
| Probe answer | An answer that swapped only BX was not exercised. | It counts as not reached and refuses startup with the route message. |
| Probe at enhanced exit | Not exercised. | A changed INT 15h vector that passes the probe on lets the resume proceed. |
| Probe at DOS idle | Not exercised; a failed probe was repeated at every INT 28h. | A changed vector is probed once and recorded when reached. A vector whose probe failed is not probed again while it stays the same. The cache check exited 1 before the change. |
