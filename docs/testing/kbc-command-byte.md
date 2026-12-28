# PS/2 controller command byte

## Task 5.11 decision rule

DOS and 9x use the same rule. ADh disables the keyboard interface before
the pending output is drained. A keyboard byte already in flight, or bytes
already buffered by the controller, can still precede the 20h reply. Aux
bytes go through the existing aux path.

Treat successive non-aux bytes separated by less than 3 ms as a burst.
The controller reply follows the already buffered bytes, so return the
burst prefix through the keyboard queue. Bound the burst to eight prefix
bytes plus a possible reply. The current code rejects bits 7 and 3
of the command byte. The IBM PS/2 Hardware Interface Technical Reference,
Keyboard Controller Command Byte, lists both bits as reserved. Bit 3 can
report AT inhibit override. A controller returning bit 3 set cannot
complete PS/2 setup, even when both reads agree.

After the first quiet interval, issue 20h once more with the keyboard
still disabled. The confirmation must be a single non-aux byte followed
by 3 ms of quiet. Accept only matching candidates with bits 7 and 3
clear. Extra bytes on confirmation make its source uncertain.
Each request waits up to 30 ms for the first byte. No reply to either
request yields a timeout. A missing confirmation, conflicting tails,
either rejected bit, or an overlong burst makes the command byte ambiguous.
An unresolved tail is withheld because it could be a controller reply.

After an unsuccessful read, drain outstanding output within a bounded
window before reopening the keyboard. Cleanup waits for IBF before
sending AEh, checks that IBF clears afterward, and retries once. Return
classified keyboard bytes when the reopen succeeds. A controller whose
input buffer stays busy through cleanup is treated as dead hardware.

For an ambiguous reply, setup leaves the command byte untouched and
declines the attempt without a persistent refusal or a missing-controller
diagnostic. Diagnostics in the keyboard path use fixed text.

**Open.** Accept bit 3 when the two candidates agree and both quiet
intervals pass. Keep rejecting bit 7 and ambiguous replies. Update the
host cases to cover both a confirmed bit 3 and an ambiguous reply
involving bit 3.

## Initial host checks

Single host reading under WSL, from the repository root. Set out to a
writable scratch directory before running the commands.

```sh
export TMPDIR="$out"
for mode in dos 9x; do
    case "$mode" in
        dos) set -- -DTEST_KBC ;;
        9x)  set -- -DPKG_HID ;;
    esac
    gcc -D__cdecl= -Wno-format "$@" \
        -Isrc/dos/core -Isrc/include -Isrc/vxd \
        -I"${PLATFORMDIR:-../plat-dev}"/src/common/winusb9x \
        -o "$out/ps2test-$mode" src/core/ps2/dos9x/test/ps2test.c
    "$out/ps2test-$mode"
done
```

Before the driver change both builds exited 1. Each failed the new checks
for an in-flight scan, rejection of bits 3 and 7, two in-flight scans,
no reply, a missing confirmation, and conflicting candidates. After the
change both builds exited 0 and reported "8042 command byte: ok" and
"ps2: ok". The harness checks that a failed transaction leaves the saved
byte and aux setup untouched, releases the keyboard, and replays only the
classified keyboard prefix. The reading covers the host models.

## Cleanup and DOS handoff host checks

Single host readings from the integrated tree. Repeating the DOS and 9x
build and run commands above gave exit 0 for each suite. Both reported
"8042 command byte: ok" and "ps2: ok". The added cases exercise draining
outstanding output, retrying keyboard enable, and bounding cleanup
when the input buffer stays busy. Both suites exited 1 when run
against the original driver with these fixtures.

The DOS handoff fixture gave exit 0 and reported "DOS PS/2 handoff: ok".
The fixture exited 1 against the original driver. It covers retry before
parking the pad in standard mode and refusing enhanced-mode entry
when the pad reset fails. Run from the
repository root under WSL with the same scratch directory.

```sh
export TMPDIR="$out"
plat=${PLATFORMDIR:-../plat-dev}/src
testsrc=src/core/ps2/dos9x/test
set -- -m32 -D__cdecl= -fno-builtin -ffunction-sections -fdata-sections \
    -Isrc/dos/core -Isrc/include -Isrc/core/ps2/dos9x \
    -I"$plat/common/winusb9x" -I"$plat/host/9x/core" \
    -I"$plat/host/9x/inc" -I"$plat/i2c/i2chid"
gcc "$@" -Wl,--gc-sections -o "$out/dos_handoff" "$testsrc/dos_handoff.c"
"$out/dos_handoff"
for src in src/core/i2chid/dos9x/i2c.c "$plat/i2c/i2chid/i2cif.c"; do
    obj=${src##*/}
    gcc "$@" -DDOS_I2C_REDIRECT -include src/dos/core/dosi2ctrace.h \
        -c "$src" -o "$out/${obj%.c}.o"
done
gcc "$@" -Wl,--gc-sections -DPLAT_DOS_CORE -DNO_SMBUS \
    -o "$out/dos_handoff_kbc" "$testsrc/dos_handoff_kbc.c" src/dos/core/corent.c \
    "$out/i2c.o" "$out/i2cif.o"
"$out/dos_handoff_kbc"
```

The RDCHID lifecycle reading below also covers the bounded retry of poll
setup and retry of a failed device reset before releasing the port.

## VxD lifecycle host checks

Single host readings from the integrated tree.

| Command | Result |
|---|---|
| `wsl -e sh src/vxd/test/build.sh` | Exit 0, 42 coexistence checks passed. |
| `python -I -B src/vxd/test/logcheck.py keyboard .` | Exit 0. The keyboard paths have no format arguments. The original driver exited 1. |
| `tvxdlife.exe` | Exit 0, 1047 checks passed. |
| `thidlife.exe` | Exit 0, 3759 checks passed. Seven checks failed against the original driver. |
| `tvxdlife31.exe` | Exit 0, 16 enhanced-mode poll recovery checks passed. |

The lifecycle binaries were built in a scratch directory using the
lifecycle build commands in `src/vxd/test/test.cmd`. The sibling platform
checkout's HEAD differs from `src/platform.commit`. The referenced
`src/common/winusb9x`, `src/host/9x` and `src/i2c/i2chid` trees had
no differences from the pinned commit for these builds. The full
`src/vxd/test/test.cmd` gate remains pending on a checkout at the pin.

The lifecycle model injects late keyboard output on the first request.
It checks a quiet confirmation, an aux byte routed to the stray handler
during confirmation, delayed extra output during the quiet window, and
two unanswered requests. With ambiguity returned by `kbc_begin`, the
RDCHID CONFIG_START and standalone registration fixtures observe release
of the IRQ and INT 15h hook, no refusal and no missing-controller message.
Both paths retry successfully. CONFIG_START also checks that the driver
skips aux programming on the ambiguous attempt.

## Bounded cleanup and handoff host checks

Single host readings from the bounded implementation, using the build
inputs above.

| Check | Result |
|---|---|
| DOS and 9x command-byte host builds | Both exited 0 and reported "8042 command byte: ok" and "ps2: ok". |
| Keyboard log check | Exit 0. Keyboard paths have no format arguments. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Legacy VxD lifecycle | Exit 0, 1047 checks passed. |
| Enhanced-mode VxD lifecycle | Exit 0, 16 checks passed. |
| RDCHID lifecycle | Exit 0, 3758 checks passed. |
| DOS pad reset and handoff | Exit 0. A failed reset keeps DOS ownership. A later successful reset permits handoff. |
| DOS startup entry | Exit 0. A failed shutdown returns nonzero CX and leaves DOS ownership in place. Successful shutdown sets the handover flag. |

The lifecycle fixtures cover one ambiguous poll setup followed by a
successful retry, two ambiguous poll setups followed by release without
a refusal, and one ambiguous acquisition while releasing the pad. The
loader fixture is `src/core/ps2/dos9x/test/dos_handoff_entry.py`. Pass a
writable output directory, an assembler and a linker with 32-bit ELF
support. It can also take an alternate loader source as the last argument.

## Final reply drain and DOS replay handoff

Single host readings using the commands above. The DOS and 9x command-byte
builds each exited 1 before the fix when a first request held the input
buffer busy for 350,000 us. The buffer cleared during the final reply
drain, but cleanup skipped keyboard enable and discarded the saved prefix.
With the fix, both builds exited 0 and reported "8042 command byte: ok"
and "ps2: ok". The fixture checks that keyboard enable leaves the input
buffer and that the saved prefix is replayed.

The DOS handoff fixture exited 1 before the fix because shutdown reported
success with replay still queued after a successful reset. With the fix,
it exited 0 and reported "DOS PS/2 handoff: ok". It covers pending replay
in the resident ring, moving spill entries into that ring, and handoff
after replay drains without resetting the pad again.

| Check | Single host reading |
|---|---|
| DOS startup entry | Exit 0, "DOS startup entry: ok". |
| Keyboard log check | Exit 0. Keyboard paths have no format arguments. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Legacy VxD lifecycle | Exit 0, 1047 checks passed. |
| Legacy VxD Have Disk fixture | Exit 0, 162 checks passed. |

The sibling platform checkout's HEAD differed from the repository pin.
The referenced platform trees listed above matched the pin.

## 5.11 review fixes

Single host readings using the builds and commands above, with the
platform input trees matching the pin.

| Check | Result |
|---|---|
| DOS and 9x command-byte host builds | Each exited 0 with "8042 command byte: ok" and "ps2: ok". Each exited 1 before the final status check was added. The input buffer cleared at the end of the last wait during close, and the fixed code reopened the keyboard and replayed the saved prefix. |
| DOS pad reset and handoff | Exit 0. Before the changes the fixture exited 1. It checks one retry in pad setup and reprogramming, a four-millisecond aux quiet window after F5, one reset retry after a bad BAT, and handoff with a responsive controller despite an unresponsive pad or an ambiguous command byte. A persistently busy controller refuses entry and still finishes the session. Buffered replay can be refilled without another shutdown. Standard-mode parking stops after three failed attempts. |
| DOS startup entry | Exit 0. Before the resident drain the fixture exited 1. It checks the refusal message, termination chaining with and without a completed handoff, interrupt-enabled replay with refill, and handoff after the 250 ms budget with replay still pending. |
| Keyboard log check | Exit 0. Keyboard paths use literal text without format arguments. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Legacy VxD lifecycle | Exit 0, 1047 checks passed. |
| Enhanced-mode VxD lifecycle | Exit 0, 16 checks passed. |
| RDCHID lifecycle | Exit 0, 3761 checks passed. Before the changes seven checks failed. A single ambiguous read now permits CONFIG_START to succeed. Two ambiguous reads still decline without a refusal. A hard second poll failure follows the refusal path, and pad cleanup during release runs outside the interrupt mask. |

The Windows 3.1 and 95 DDK descriptions of INT 2Fh Function 1605h
specify that a nonzero CX causes Windows to issue Function 1606h before
returning to DOS. The loader calls the previous INT 2Fh handler on
1605h before attempting its own handoff. On a dead-controller refusal
it displays the message, returns CX=1 and leaves handover clear.
On 1606h the loader chains to that previous handler without resuming
the DOS core. After a successful handoff, 1606h resumes the core and
then chains. The fixture supplies 1606h itself. No guest was run.

DRAFT messages

- Cannot hand over PS/2. The keyboard controller is not responding.
- dos: Windows standard mode drives the PS/2 mouse, touchpad reset failed

## DOS close, replay and PS/2 release order

Single host readings using the commands above. The input trees used by
the builds matched the platform pin. The DOS C fixtures use a 32-bit
build so the resident ring and the aux extension have their DOS offsets.

| Check | Result |
|---|---|
| DOS and 9x command-byte host builds | Both exited 0 with "8042 command byte: ok" and "ps2: ok". The 9x fixture exited 1 with the former ambiguity log. It checks that declined command-byte setup emits no log or diagnostic record. |
| DOS pad reset and handoff | Exit 0. The fixture requires F5, drain and quiet before FF. It checks that continuing output across both drain caps prevents FF. It also checks standard-mode timing from 2 ms, two replay polls in the same millisecond, and preservation of the core queue entry when IBF stalls after D2. The fixture exited 1 against the former code. |
| DOS handoff with the controller code | Exit 0. After a successful pad reset and a 200002 us stall, AE completed and the saved prefix was replayed before suspension. A 300002 us stall exhausted the close budget and entry was refused with the pad still owned. The fixture exited 1 against the former code. |
| DOS startup entry | Exit 0. The fixture runs the resident drain and models a stall after D2, the final OBF staying set, and a stall that outlasts the handoff budget. It exited 1 with the former drain and with the final OBF wait bypassed. |
| DOS driver build inputs | The changed controller and platform sources compiled with the DOS build flags. The resident loader assembled. |
| Keyboard log check | Exit 0. Keyboard paths use literal text without format arguments. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Legacy VxD lifecycle | Exit 0, 1047 checks passed. |
| Enhanced-mode VxD lifecycle | Exit 0, 16 checks passed. |
| RDCHID lifecycle | Exit 0, 3762 checks passed. The held button produced a release edge before the outer controller lock. Moving the actual release inside that lock failed the assertion. |

## DOS ambiguity retries and replay timing

Single host readings using the builds and commands above.

| Check | Result |
|---|---|
| DOS pad reset and handoff | Exit 1 before the fixes and exit 0 afterward. The fixture checks silent rejection of a two-byte group, delayed retry of declined setup and parking, reprogramming without a protocol-loss message after a BIOS call, and preservation of fresh aux output across a resident drain. |
| DOS handoff with the controller code | Exit 1 before the closing sample and exit 0 afterward. A 299999 us stall now allows keyboard enable, replay and suspension. A 300002 us stall still causes refusal. |
| DOS and 9x command-byte host builds | Both exited 0 with "8042 command byte: ok" and "ps2: ok". |
| Keyboard log and log key checks | Both exited 0. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Legacy VxD lifecycle and Have Disk fixture | Exit 0, 1047 lifecycle checks and 162 Have Disk checks passed. The lifecycle fixture keeps its forced IBF timeouts busy through the extra status sample in each wait. |

## DOS parking ownership and controller deadline

After two ambiguous setup reads DOS waits at least one second before
retrying. A pending setup stays deferred while Windows standard mode runs
without the mailbox or aux client. Once DOS or one of those clients owns
the path, the poll can retry.

An active DOS pad gets a three-second grace period for the standard-mode
client to claim it. Once parking starts, two ambiguous reads defer the
next attempt for one second without restarting the grace period or counting
as a reset failure. BIOS and protocol recovery do not reprogram the pad
during this wait. A BIOS reprogram request stays pending across ambiguous
reads and subsequent acquisition failures. Protocol-loss detection stays
suppressed while it is pending. A completed reprogram clears the request.
If reprogramming fails after acquisition, DOS releases the pad and clears
the request. Parking or handing the pad over also clears it.

Single host readings with platform inputs checked against the pin.

| Check | Result |
|---|---|
| DOS pad reset and handoff | Before the fix, DOS reprogrammed the pad 152 ms into the parking wait, claimed the pad during unclaimed standard mode, and discarded fresh aux output after a resident drain followed by a refill. It also attempted another controller acquisition within the parking wait. The fixture exited 1 before the fix and 0 afterward. |
| DOS and 9x command-byte host builds | Both exited 1 with the earlier controller code because it refused a command when IBF cleared at 100000 us. Both exited 0 with the closing sample. A command is still refused at 100001 us. |
| DOS handoff with the controller code | Exit 0 before and after the DOS changes. |
| Keyboard log and log key checks | Both exited 0. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Watcom VxD lifecycle and Have Disk fixture | Exit 0. Legacy lifecycle passed 1047 checks, RDCHID passed 3762, enhanced mode passed 16, and Have Disk passed 162. |

## DOS pad status and log checks

A collector can call `plat_aux_status` to read the DOS pad's memory-only
state. The `started` output is set while the DOS aux path is active. The
`parked` output is set after DOS parks the pad for unclaimed Windows
standard mode, including the fallback after three failed attempts. It
clears when DOS can resume startup. The return value starts at zero and
retains the last typed failure observed at the DOS call sites after any
immediate acquisition retry. It remains available after a later successful
operation. `kbc_end` returns void, so its close result does not update this
status. Controller failures retain their `KBC_*` outcome. Pad
setup or reprogramming failure is recorded as `KBC_FAILED`. DOS startup,
parking and reprogramming fallback do not emit these state changes to the
log.

Single host readings using the commands above. The DOS handoff fixture
runs the shared PS/2 probe and gesture engine with the Synaptics host
device model. It compares the captured DOS log byte for byte at each
startup and parking checkpoint and after standard-mode exit, using the
same poll schedule for quiet, transient and sustained ambiguous
acquisitions. DOS keeps the latest PS/2 probe and gesture engine setup
diagnostics in separate memory buffers.

| Check | Result |
|---|---|
| DOS pad reset and handoff | With the legacy trace route, the modeled probe made the fixture exit 1 because captured log bytes differed at startup and after standard-mode exit. With the DOS memory route, the fixture exited 0. The captured logs matched at every checkpoint and the fixture observed both in-memory diagnostics after successful startup and restart. The fixture also checks that `KBC_FAILED` leaves the BIOS request pending after two ambiguous replies and that the next successful acquisition reprograms the pad without a protocol-loss line. |
| DOS and 9x command-byte host builds and DOS handoff with the controller code | Exit 0 before and after the DOS fix. |
| Keyboard log and log key checks | Both exited 0. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Legacy VxD lifecycle and Have Disk fixture | Exit 0, 1047 lifecycle checks and 162 Have Disk checks passed. |

## DOS protocol-loss recovery after standard-mode exit

Single host readings with the modeled Synaptics pad. Each run starts
the shared probe and decoder and presents four identical three-byte
relative packets just before standard-mode exit. Quiet and transient
acquisitions leave DOS to restart the parked pad. Sustained ambiguity
keeps the DOS decoder active, so it sees the relative bytes and
reprograms the pad at exit. DOS counts that protocol-loss detection
in memory.

| Check | Result |
|---|---|
| DOS pad reset and handoff | Exit 1 before the change because the sustained run emitted a protocol-loss message. Exit 0 afterward. Quiet, transient and sustained logs matched byte for byte at the checkpoints and after exit. Only the sustained run recorded a protocol loss and reprogrammed the active pad. |
| DOS and 9x command-byte host builds and DOS handoff with the controller code | All exited 0. |
| Keyboard log and log key checks | Both exited 0. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Watcom legacy VxD lifecycle and Have Disk fixture | Exit 0, 1047 lifecycle checks and 162 Have Disk checks passed. |

## DOS diagnostic traffic and resident replay wrap

Single host readings with the modeled Synaptics pad and 8042. The DOS
handoff fixture uses the /D debug level and feeds identical contact and
release packets on the quiet, transient and sustained schedules. The
captured log differed before the change and matched byte for byte at
each checkpoint afterward. The sustained case recorded a gesture trace
in memory while the pad was still active.

The controller handoff fixture uses the same post-reset stall in both
runs. Quiet acquisition reaches reset and refuses handover when keyboard
close exhausts its budget. Late keyboard input makes both acquisitions
ambiguous and handover proceeds without a reset. The earlier real-suspend
reading failed when the late-input run emitted the PLAT shutdown line.
The current fixture links the DOS core, the local I2C HID implementation
and the pinned I2C interface, with empty ACPI and PCI inventories. Both
runs start with discovery cached. Only the successful handoff invalidates
the cache and calls core_resume, following the separately exercised
loader gate. The fixture requires a new ACPI scan and the discovery
summary in the DOS memory trace after resume. It also checks refusal
when the controller input buffer stays busy from the start.

The replay fixture starts at tail zero with 19 resident entries and
two spill entries. It models draining the resident queue,
refilling it at session end and draining one more entry before the
next C observation. The fresh aux byte was discarded before the change
and remained pending afterward.

| Check | Result |
|---|---|
| DOS handoff and DOS handoff with controller code | Both exited 1 before the diagnostic and replay fixes and 0 afterward. |
| DOS controller handoff with real suspend | Exit 1 with the suspend diagnostic and 0 without it. |
| DOS startup entry | Exit 0. Refusal still displays the loader notice and skips resume. |
| Watcom DOS and 9x command-byte host builds | Both exited 0. |
| Keyboard log and log key checks | Both exited 0. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Watcom legacy VxD lifecycle and Have Disk fixture | Exit 0, 1047 lifecycle checks and 162 Have Disk checks passed. |

## DOS suspend and resume diagnostic audit

The loader reaches ent_shutdown and ent_resume through FN_SHUTDOWN and
FN_RESUME. The DOS core excludes PKG_HID, WIN9X and SMBus. Successful
shutdown parks the aux path and reaches core_suspend. Return to DOS
reaches core_resume, which pumps the I2C interface and restarts legacy
I2C before aux startup. A later core_poll can retry I2C discovery or
aux startup. The source search covered kprintf, HID_LOG, HID_LOG_DEBUG,
HID_LOG_DEBUG2, DBG and DBG2 in the entry points and their callees, including
the pinned platform files and the failed allocation paths.

| Source and diagnostic sites | DOS disposition |
|---|---|
| corent.c, immediate PLAT shutdown in core_suspend and PLAT resume in core_resume | Compiled out under PLAT_DOS_CORE. The separate core_shutdown diagnostic, initial core and PCI summaries and ready line, and the PnP attachment line sit outside these DOS entry paths. |
| kbc.c, cannot enable the keyboard interface, restore the command byte or write the aux command byte | Existing dos_kbc_log memory trace. All three sites use fixed text. |
| ps2tp.c, Synaptics old absolute format and capabilities; ALPS mouse mode and capabilities; Elantech capabilities | Existing dos_ps2_probe_log memory trace. |
| ptp.c, HID touchpad description and raw pad geometry, plus three-finger swipe, buttons, pad press and release, tap, drag end, wheel and touch end diagnostics from input processing | Existing dos_ptp_probe_log memory trace for both probe and input. |
| i2c.c, ACPI discovery count, missing controller, HID identity and descriptor address, unreadable interrupt line at setup and after sampling, interrupt line following the device, and unsuitable HID report | dos_i2c_trace memory trace. The touch engine host line requires WIN9X. The four owner refusal calls in the same file are outside the DOS legacy discovery branch and also use the memory trace in the DOS object. |
| hidmouse.c, selected pointer type and button count | dos_i2c_trace memory trace. |
| Pinned i2cif.c, interface lifecycle queue full | dos_i2c_trace memory trace. |
| Pinned dwi2c.c, wrong component type, absent ACPI register address, ACPI controller start failure and success, non-LPSS controller, and PCI-path controller start failure and success | dos_i2c_trace memory trace. |
| Pinned acpi.c, both RSDP debug summaries, missing RSDP, table signature and length, I2C device resource debug line, HID-over-I2C inventory detail | dos_i2c_trace memory trace, including ACPI lookup and the controller timing-table walk. |
| Pinned gpio.c, sideband base, controller absent or unknown, both missing register address cases, missing community address, community mapping, both unmapped-pin diagnostics, GPIO mode switch, VAL and PADCTRL0 pin values, native function lock, non-GPIO mode and generic pin value | dos_i2c_trace memory trace. The write-only messages in atom_set and gpio_set are outside these paths. |
| Pinned pci.c, unavailable configuration mechanism, BAR above 4G unusable, no free BAR space, BAR relocation, and power transition to D0 | dos_i2c_trace memory trace. The four bulk-relocation diagnostics and other diagnostics in the DOS PCI object also use the memory trace. |
| Pinned winlib.c, exhausted pool and bad free | dos_i2c_trace memory trace. The DOS build selects the two calls in the pinned file and keeps the public kprintf symbol. |
| platdos.c, exhausted MMIO mapping window | dos_i2c_trace memory trace. The TSC line belongs to ent_init. The entry session and keyboard replay functions emit no text. |
| Pinned modload.c and evring.c | The ring resume and module suspend and resume dispatchers emit no text. The module refusal line belongs to mod_load. The module kprintf service is for separately supplied modules, whose callbacks are outside the built-in DOS core. |
| winstor.asm, enhanced-mode refusal notice | Existing loader notice remains visible. Refusal uses controller close failure or a busy controller, with no predicate on keyboard byte values. |

The DOS I2C trace also covers the selected discovery objects at initial
startup. The DOS build keeps the messages in a bounded memory buffer and
uses the same route during deferred retries. The VxD objects use their
original log routes.

| Check | Result |
|---|---|
| DOS controller handoff through production I2C restart | Exit 1 before routing discovery to memory, on the byte comparison. Exit 0 with the DOS memory trace. Quiet and late-input captures match byte for byte. |
| DOS and 9x ps2test builds and DOS handoff fixture | Both controller builds exited 0 under WSL and Watcom. The handoff fixture exited 0 under WSL. |
| DOS startup entry | Exit 0. The loader notice appears on refusal and resume is skipped. |
| Keyboard log and log key checks | Both exited 0, with the pinned platform files included in the latter. |
| VxD coexistence host suite | Exit 0, 42 checks passed. |
| Watcom legacy VxD lifecycle and Have Disk fixture | Exit 0, 1047 lifecycle checks and 162 Have Disk checks passed. |
| Pinned allocator diagnostic routes | Exit 0 in a host probe. Pool exhaustion and bad free reached the DOS memory trace. A normal diagnostic reached the public log and output sink. |
| Watcom DOS core and link check | Production core compiled and linked with the pinned inputs. The link check passed. |

## Accepted limits

- Setup rollback with a stuck input buffer during keyboard close is an unhandled double fault.
- A failed PS/2 release at critical exit with a stuck input buffer is an unhandled double fault.
- A failed INT 15h unhook during PnP release is an unhandled double fault of the release path, in the same limit as a stuck input buffer.
- Poll setup that fails on both attempts because the input buffer stays stuck is an unhandled double fault.
- A 20h reply that appears after cleanup has exhausted its budget on a stuck input buffer is an unhandled double fault.
- Poll suspension with a failed release and retry timer allocation failure is an unhandled double fault.
- DOS enhanced-mode entry is refused if keyboard close exhausts its recovery
  budget, during setup or after the pad reset. The keyboard interface can
  then stay disabled in DOS until restart. An input buffer that stays busy
  for longer than that budget is treated as a dead controller.
- Cleanup rechecks the input buffer once after its two keyboard-enable
  attempts. The DOS hand-over adds one more wait for keyboard enable.
  An input buffer that is still busy at the closing sample of the last of these waits is treated as a dead controller.
- Hand-over sends F5h before the reset whether or not its acknowledgement is
  read, because a packet byte already in flight is often read in its place.
  The reset follows a 4 ms aux quiet window. If the pad did not take F5h,
  stream bytes can make the reset reply unreadable; the attempt then counts
  as failed and the pad is left in its mouse mode or to the next owner's
  reset.
