<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID diagnostics host readings

Record 0007, slices 4a and 4. Open Watcom 2 and NASM ran on the Windows host
against the pinned platform checkout. The portable suites ran under WSL
with GCC. These are host and binary readings.

## Slice 4a fail-before evidence

- The OMF external-symbol check rejected the pre-conversion RDCHID
  link response. The references included the host, devnode code,
  PS/2, SMBus, pointing engine and staged PCI accessors. An intermediate
  run still found kprintf in the pointing engine and SMBus objects
  through the old DBG and DBG2 macros.
- Inserting `kprintf("%02x", kbd_save[0])` into the keyboard sink made
  the keyboard check fail. The injected call was removed before building.

## Slice 4a passing readings

| Command | Result |
|---|---|
| `src/vxd/test/test.cmd` | RDCHID life 72 checks, control numbers 11, move-check life 1041, Have Disk 162, Windows 3.x recovery 16, HID mouse and options 101, DOS ring 244, DOS loader 69 and core I2C 29, all passed. Wheel, ownership, resolver, layout, lifecycle, INF and settings checks passed. |
| `src/vxd/test/run.cmd` | 120 checks passed. |
| `sh src/core/diag/test/build.sh` | 671 checks passed, plus the Open Watcom compile-only check. |
| `sh src/vxd/test/build.sh` | 31 coexistence checks passed. |
| `src/vxd/build.cmd` | Both log checks passed. The DDB checker found 6D42h and three services. The linked image passed the map check. |
| `src/vxd/build-win.cmd` | Both linked helpers requested 6D42h. |
| `src/dos/build.cmd` and `src/dos/build-win.cmd` | Both passed before and after. SHA-256 matched for all nine outputs below. |
| `scripts/check-platform-pin.ps1` | Passed for all 73 pinned files as run by the builds. |

The life test exercised the startup banner, missing and malformed
settings, level 0, a DWORD above 2 and the /D debug copy flag.
The OMF check reads every object named in the link response and
exempts shared winlib. The generated PCI source uses the same RDCHID
log levels. The keyboard source check allows literal-only messages
in the controller code and the paths that queue and force keys.

The tuple macros reduce to the original kprintf, DBG or DBG2 call in
the move-check build, with the same argument list. The two installer
hashes were taken by the build before it removed the temporary outputs.

| Move-check output | SHA-256 before and after |
|---|---|
| PLATCORE.BIN | 559beddfecc952299312d196f19d770f2b7483dd712ab9995148cfaee1213326 |
| PLATDRV.SYS | d8981624ef94518c8e3ebecd990fb1b8885b96288039664dd612d260115af46f |
| PLAT.386 | 2ecc35b45c66acf837c040bd7f805569ce46db03536b578d9e5e407f6de8c985 |
| PLAT.VXD | af1c6c1e419c07db572bdf90443d51674edb124685058aface11ffc2f0090a18 |
| PLATMOU.DRV | cdd0466c37504035b547d4644d45971a29270d7ba30d301ee199ba4aafc7396e |
| PLATMO12.DRV | 19262edaf18721c08893bbed9cfd04d77dac4aabbe6705af194a27eefd5b08f8 |
| PLATWHL.EXE | d9549078dd71634ee33196106954f93f448c7e08f3b3f57b11294972e7d9631d |
| PLATINST.EXE | 5de08a307bb9eae43052951ce201223f168ddd23a2b742e742055098c7d75a9b |
| PLATUNIN.EXE | fe16464aa93efd298d39fff093d082ee61d6332cbee8c9d95727bff8fa78c957 |

## Slice 4 fail-before evidence

- With the prior DIOC and INT 2Fh entries, the new life tests reported
  85 checks and 13 failures. All five control codes were missing. Both
  modes of the API rejected the four read requests.
- Taking out the registry admission gate, flush, and clear operation
  produced 147 life checks and 5 failures. The fixture caught the early
  write, the loss of deferral at Init_Complete, the missing flush, and
  the missing deferred clear.
- The WSL snapshot tests initially failed to compile due to the missing
  builder, reader and block definitions.

## Slice 4 passing readings

| Command | Result |
|---|---|
| `src/vxd/test/test.cmd` | RDCHID life 150 checks, control numbers 11, move-check life 1041, Have Disk 162, Windows 3.x recovery 16, HID mouse and options 101, DOS ring 244, DOS loader 69 and core I2C 29 passed. Owner, resolver, layout, lifecycle, INF and settings checks passed. |
| `src/vxd/test/run.cmd` | 120 checks passed. |
| `sh src/core/diag/test/build.sh` | 686 checks passed, plus the Open Watcom compile-only check. |
| `sh src/core/touch/test/host/build.sh` | 13 gesture scripts, 187 touch checks, 1505 descriptor and contact checks, 1201 settings checks, 36 settings-map entries, 17 pad parity fixtures, 434 touch-host checks and 72 hybrid checks passed. The touch-host and protocol mutation checks passed. |
| `sh src/vxd/test/build.sh` | 31 coexistence checks passed. |
| `src/vxd/build.cmd` and `src/vxd/build-win.cmd` | RDCHID and both Win16 helpers built. Log, map, DDB and helper identity checks passed. |
| `src/dos/build.cmd` and `src/dos/build-win.cmd` | Both passed. All nine SHA-256 hashes still matched the table above. |
| `scripts/check-platform-pin.ps1` | Passed for all 73 pinned files. |

Registry stubs exercised a PS/2 IRQ attach refusal, Init_Complete,
a successful first start without writes, reload and clear of an earlier
slot, a failed flush and its retry. The event wrote the slot and
Overwritten. A simulated poll call queued the clear without entering
the registry. The assembled DDB dispatched DIOC and both modes of the
16-bit API with short, exact and larger buffers. The PM selector mapping
and the VMM registry services were stubbed. Tests checked version and
size fields, the ring's unknown drop count, range checking and registry
writes for Set level, and a 16-packet history at level 2. Lowering the
level discarded the capture. This was a host reading.

The snapshot's query blocks carry a byte for the operation, a byte
for the payload length, a little-endian word for the command or
register, then the bytes read. In the PS/2 block operation 0 is an
auxiliary identify, 1 a sliced query, 2 an ELAN query, 3 an ELAN register
read, 4 an ALPS report and 5 an acknowledged mode selection. For SMBus
operation 1 is a host command response and 2 is an RMI register read.
The controller block carries three little-endian words. PS/2 stores
command byte, status and last auxiliary response. SMBus stores host
status, PCI host config and host notify. FFFFFFFFh is unknown. The PS/2
state block carries protocol, state, reason, route and the six range
and resolution values in evidence order. Each raw report starts with
its byte count. Entries are oldest first.

### Decision points and drafts

- Reasons 30, 31 and 32 cover missing aux response, incomplete reset
  and pad protocol fallback. The current VxD has no separate decision
  for reason 33. Its packet decoders resynchronize, and the PS/2
  reprogram helper is called by the DOS host.
- Reasons 40, 41, 44 and 47 cover unsupported or unavailable SMBus
  hosts, the firmware semaphore, missing responses and a missing RMI
  sensor. The fork has no separate SMBus ID list, model blacklist,
  PS/2 release handshake after accepting a hand-off, or boot-loader
  discriminator for reasons 42, 43, 45 and 46.
- Reasons 61, 62 and 63 cover resources, interrupt attachment and
  memory. Reasons 60 and 64 refer to a lower driver or class-driver
  connection that this VxD does not make.
- Drafts are `vxd: device %u, %s`, and `vxd: %s` or `smb: %s` (`smbtp: %s` until RDCHID took the `smb:` prefix of record 0007, 8.1; the move-check build keeps `smbtp:`)
  with the short refusal names from record 0006, section 4.4. Device
  model labels use protocol names in the probe, including `PS/2 mouse`,
  `ALPS v2` and `Synaptics RMI4`. The startup banner was already listed in
  record 0007, section 12.

The Windows 95, 98 SE and Me readings remain under roadmap task 3.9-R.

## Diagnostic follow-up fail-before readings

From the worktree root in PowerShell, set `WATCOM`, `NASM` and
`PLATFORMDIR` to the local kits and pinned checkout. Run the block
below to replay the host failures. Run it without another build in
progress. The source swaps are restored from the saved working-tree
bytes after each invocation. The baseline commit is read with `git show`.

```powershell
$env:GIT_OPTIONAL_LOCKS = '0'
$env:PYTHONDONTWRITEBYTECODE = '1'
$env:TEMP = (New-Item -ItemType Directory -Force out/host/replay-tmp).FullName
$env:TMP = $env:TEMP
$replay = @'
from pathlib import Path
import subprocess
import sys

base = "dd0c1e971809c1c2f8ea6f9b2ace17aa8ba9238b"
mode = sys.argv[1]
saved = {}
test = ["cmd", "/d", "/c", r"src\vxd\test\test.cmd"]
checker = [sys.executable, "-B", "src/vxd/test/logcheck.py", "keyboard", "."]
diag = "src/vxd/vxddiag.c"
inf = "src/vxd/inf/PLATDEV.INF"
kbc = "src/core/ps2/dos9x/kbc.c"
logcheck = "src/vxd/test/logcheck.py"


def replace(name, old, new):
    path = Path(name)
    data = path.read_bytes()
    assert data.count(old) == 1, name
    saved.setdefault(path, data)
    path.write_bytes(data.replace(old, new))


def restore_base(name):
    path = Path(name)
    data = subprocess.check_output(["git", "show", base + ":" + name])
    saved[path] = path.read_bytes()
    path.write_bytes(data if path.suffix == ".py" else
                     data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))


try:
    if mode == "legacy":
        for name in (diag, kbc, "src/vxd/platvxd.c", "src/vxd/vxdent.asm",
                     "src/vxd/coexist.c", "src/vxd/coexist.h", "src/vxd/vxddiag.h",
                     "src/include/hidid.h", "src/include/hidid.inc"):
            restore_base(name)
    elif mode == "inf":
        replace(inf, b"DebugLevel,3,01,00,00,00", b"DebugLevel,0x00010003,1")
        test = [sys.executable, "-B", "src/vxd/test/hdrcheck.py"]
    elif mode == "registry-gate":
        replace(diag, b"hid_diag_ready && hid_refusal_slots.dirty", b"hid_refusal_slots.dirty")
    elif mode == "dioc":
        anchor = b"    if (p->code != RDCHCTL_GET_VERSION) {"
        replace(diag, anchor, b"    if (p->code == RDCHCTL_GET_LOG) return ERROR_NOT_SUPPORTED;\r\n" + anchor)
    elif mode == "reserved-dioc":
        anchor = b"    if (p->code != RDCHCTL_GET_VERSION) {"
        replace(diag, anchor, b"    if (p->code == RDCHCTL_TOUCH_810 || p->code == RDCHCTL_TOUCH_811 ||\r\n"
                              b"        p->code == RDCHCTL_TOUCH_812) return 0;\r\n" + anchor)
    elif mode == "keyboard":
        anchor = b"void kbc_kbd_restore(void)\r\n{"
        for call in (b"hid_diag_query(HID_PS2_DIAG, 0, 0, kbd_save, kbd_nsave);",
                     b"hid_diag_controller(HID_PS2_DIAG, 0, kbd_save[0]);",
                     b"hid_diag_report(HID_PS2_DIAG, kbd_save, kbd_nsave);"):
            replace(kbc, anchor, anchor + b"\r\n    " + call)
            restore_base(logcheck)
            assert subprocess.run(checker).returncode == 0
            path = Path(logcheck)
            path.write_bytes(saved.pop(path))
            assert subprocess.run(checker).returncode == 1
            path = Path(kbc)
            path.write_bytes(saved.pop(path))
        test = checker
    else:
        raise SystemExit("unknown replay mode")
    raise SystemExit(subprocess.run(test).returncode)
finally:
    for path, data in saved.items():
        path.write_bytes(data)
'@
$replay | python -B - legacy
$replay | python -B - inf
$replay | python -B - registry-gate
$replay | python -B - dioc
$replay | python -B - reserved-dioc
$replay | python -B - keyboard
```

| Replay | Result |
|---|---|
| `legacy` | 252 checks, 37 failures. The answer copy caught eight writes before interrupt restore, two missing allocation-failure responses, and five range failures. The two invalid DIOC count pointers are exercised only when input range validation is present, to avoid dereferencing those addresses on the baseline. The DebugLevel reader caught the rejected binary level. The command-byte check caught three command-byte and keyboard-queue failures. The refusal text check caught three stale refusal messages and three missing cause changes in the log. The reserved touch functions caught all six PM/V86 register failures. Get version caught six failures across the service, DIOC and PM/V86. |
| `inf` | The settings check rejected the former DebugLevel row. |
| `registry-gate` | 254 checks, one failure. A refusal queued work before Init_Complete. |
| `dioc` | 241 checks, three failures. The short, allocation-failure and minimum-buffer Get log requests failed when DIOC 802h was refused. |
| `reserved-dioc` | 254 checks, three failures. Each of DIOC 810h through 812h was caught returning success. |
| `keyboard` | The old checker accepted all three mutations. The current checker rejected diagnostic query, controller and report calls that took keyboard data. |

The touch get-config code 813h (8D42204Ch) was added after these mutation runs. The control-number check covers its formula (21 checks) and the reserved-function life test checks its DIOC refusal (RDCHID life 255 checks).

## Diagnostic follow-up passing readings

| Command | Result |
|---|---|
| `src/vxd/test/test.cmd` | RDCHID life 255 checks, control numbers 21, move-check life 1041, Have Disk 162, Windows 3.x recovery 16, HID mouse and options 101, DOS ring 244, DOS module loader 69 and core I2C 29. The wheel, capability and layout mutations, owner, resolver, header, INF and settings checks passed. |
| `src/vxd/test/run.cmd` | 120 checks passed. |
| `sh src/vxd/test/build.sh` | 36 coexistence checks passed under WSL. |
| `sh src/core/diag/test/build.sh` | 685 checks passed under WSL, plus the Open Watcom compile-only check. |
| `src/vxd/build.cmd` | RDCHID linked with 30 preload pages. Both log checks, the DDB check (6D42h and three services) and the map check passed. |
| `src/vxd/build-win.cmd` | Both helpers built and looked up 6D42h. |
| `src/dos/build.cmd` and `src/dos/build-win.cmd` | Both passed. All nine output hashes matched the earlier move-check table, including the two temporary installer images. |
| `scripts/check-platform-pin.ps1` | All 73 pinned files passed. |

The assembled host fixture exercised Get version with eight- and
twelve-byte DIOC buffers, PM and V86 API registers, and the DDB service.
It changed local options and the coexistence gate during the test. The
four diagnostic answers were compared against a caller-buffer sentinel
at interrupt restore. Range cases covered the kernel boundary, wrap,
and the DIOC count pointer. Patch 0004 verification is recorded in
`qemu-synpad.md`.

## COM1 and I2C snapshot checks

Before the log change, the level-2 report fixture saw the COM1 output
with interrupts masked. The RDCHID lifecycle run reported one failure
in 380 checks. It passed all 380 after the ring and start-head updates
were kept under interrupt exclusion and the UART copy was sent after
interrupt restore.

Before the snapshot change, an I2C evidence entry returned SMBus
blocks. All three unsupported-result assertions failed in the
401-check lifecycle run, covering DIOC and both protected-mode and V86
calls. All 401 passed after the unsupported result was returned with no
blocks written. The final lifecycle run passed all 403 checks.

## Serial output from a caller with interrupts masked

With the previous wrapper, four new serial checks failed in the
415-check lifecycle run. The masked caller sent bytes before the event,
so the event did not send them with interrupts enabled. The burst also
wrote directly to COM1 and produced no overflow notice. The same run
had one independent I2C failure.

The final lifecycle run passed 487 checks. The COM1 mock saw no polls or
writes from the masked caller and verified the event's exact line with
interrupts enabled. A 12-line burst let ten lines fit in the 2 KB queue
and produced the exact notice for two dropped lines once across two drains.

The RDCHID build passed the map, DDB and both log checks. Under WSL the
coexistence suite passed 36 checks and the diagnostic codec suite passed
685 checks plus its Watcom compile-only check. The final 9x host suite
also passed 101 HID mouse and options checks, 244 DOS ring checks,
69 DOS loader checks, 1041 move-check lifecycle checks, 162 Have Disk
checks, 21 control number checks, 16 Windows 3.x recovery checks and
29 core I2C checks. The ownership, resolver, interface, wheel, header
contract and INF checks passed. The external snapshot header comparison
was skipped because no snapshot header was supplied. These are host
readings.

## Log ring and callback scheduling

The Watcom lifecycle suite reproduced 30 failures in 518 checks with
the new fixtures against the starting driver. It caught the locked log
formatter, a registry write in the priority event, repeated I2C
registration without a timeout, calibration waiting on a frozen clock,
poll and key work after system VM termination, and a refused unload
disarming the PS/2 aux poller. The diagnostics wrapper also caught the
locked formatter and verified ring wrap, short copies, and the order of
absorbed winlib lines.

The final Watcom lifecycle suite passed 521 RDCHID checks and all 1041
move-check lifecycle checks. The WSL coexistence suite passed 36 checks,
and the WSL diagnostics suite passed 685 checks and the Watcom
compile-only check. The VxD build passed the log import check. The DOS
build reproduced the four move-check binaries byte for byte against
the SHA-256 inventory in [DOS and 9x move build](dos9x-move-build.md).
These were host runs.

## Callbacks during a transfer, pointer route and wheel startup

The Watcom lifecycle suite injects detach, suspend, shutdown and a
detach followed by an attach from inside a poll, a GPIO read, a setup
transfer and an inventory call, for a mouse, a touch pad and a touch
screen. Freed blocks are poisoned and their guards checked. Against the
earlier client the suite ended in a memory fault in the first of these
cases that shut the bus down. The reset test charges 20 ms for each
transfer and reads 1000 ms as the recorded wait. With a foreign
`mouse.drv` the earlier VxD started the SMBus and I2C clients.

The suite passed 1566 RDCHID checks, the coexistence suite 40 and the
installer plan 71, which include the `WIN.INI` `load=` cases. The
move-check binaries kept their SHA-256 values. These were host runs.

## Interrupt refusals across a restart, unload and the report parts

With an earlier refusal 34 or 23 on the disk, the earlier VxD cleared it
as soon as the PS/2 port was enabled, before any interrupt had arrived.
The new restart test failed on that and on the clear it queued. A touch
Ctrl held through an unload left its release in the key queue, the
pointer functions stayed on when a client unregistered while a foreign
`mouse.drv` was configured, and a serial drain read past a queue that shutdown had emptied. Each test
failed first and then passed.

The client's tests failed first on a personal file name directly under a
known folder, on the missing SMBus controller of 9x, and on the one-byte
static `Start` value. The install plan's tests failed on a `mouse.drv=`
value with a folder, on an entry that only contains a wheel helper's
name, and on the `Diagnostics` key left behind by an uninstall that
keeps the settings.

After the changes the 9x suite passed 1618 RDCHID lifecycle checks, 1041
move-check lifecycle checks, 82 install plan checks, 162 Have Disk checks
and the other suites listed above; under WSL the coexistence and
diagnostics suites passed; the client passed 143 checks and the ZIP
checks. The seven move-check binaries kept their SHA-256 values. These
were host runs.

## Polling evidence, final I2C failures and restores by instance

Each of these failed first. After the first real aux interrupt the
evidence still said that the port was polled, with a plain mouse and
with a pad in mouse mode, before and after reason 23 was recorded. A
controller that never opened, and a setup held up through its last
retry, left no record. The uninstall plan restored the PS/2 export whole
although one of its two instances had another driver. The report kept a
folder name that follows a space, warned about packet lines from an
earlier answer than the one it printed, read the platform's NT log
levels on winhid's scale, and passed over a missing `Start` value.

After the changes the 9x suite passed 2007 RDCHID lifecycle checks and
92 install plan checks, and the client 150. The seven move-check
binaries kept their SHA-256 values. These were host runs.

## I2C refusals that end or are final, record origin and the install backup

Each failed first. A described I2C device that did not answer at its
hint, gave invalid data everywhere, had no usable resource or found no
free slot left no refusal record. The refusal for an absent platform
stayed after the platform had arrived and the device was served, and an
incomplete inventory was recorded at once although its retry succeeded.
The client called a refusal of this start an earlier one when no device
matched it. The filter kept relative folders and `DomainName` values.
The install plan took a platform PS/2 export without its Enum `Driver`
value, which the uninstall plan then refused.

After the changes the 9x suite passed 2087 RDCHID lifecycle checks and
102 install plan checks, and the client 158. The move-check binaries
kept their SHA-256 values. These were host runs.

## Other addresses, sleep after a cancelled setup, and partial saves

Each failed first. A held-up first address of an I2C device kept its
second address from being tried. A device powered on when its owner was
stopped during setup got no sleep command. A second refusal for the
missing mouse interrupt printed the diagnosis again. The install plan
took over from a platform whose log said that it served an I2C pad when
no controller devnode was started, named `RDCMOU.DRV` in `SYSTEM.INI`
without copying it on a machine with no PS/2 mouse devnode, and refused
an upgrade without `Old386Mouse`. The client kept paths from the root of
the current drive and USB instance serials, and a quick save in which
every write failed returned 3.

After the changes the 9x suite passed 2296 RDCHID lifecycle checks and
111 install plan checks, and the client 165. The move-check binaries
kept their SHA-256 values. These were host runs.

## Late diagnostics, sleep after a read, and setting types

Each failed first. After a dynamic load with interrupts off the
diagnostics never became ready. A device whose read was in flight at a
host stop got no sleep command. Uninstall left a `run=` entry for the
removed wheel helper, `RDCHID.VXD` itself and the saved originals. The
client kept numeric USB serials, account SIDs and paths with forward
slashes, showed `Ps2Poll` stored as text like a valid value, and looked up
an NT driver's version in the wrong folder.

After the changes the 9x suite passed 2511 RDCHID lifecycle checks and
119 install plan checks, and the client 239. The move-check binaries
kept their SHA-256 values. These were host runs.

## One state for each I2C device, settings refusals and the VxD-only install

Each failed first. An I2C device refused under one controller or address
and served later under another kept its refusal and a second evidence
entry. A sleep command held back by a transfer reached a device that a
resume had started again. A refusal after a read descriptor had no HID
ids. A function switched off by an option left no refusal. With another
mouse driver in `SYSTEM.INI` the install plan still rebound the SMBus
controller and set the platform's switches. The client kept the folder
name after a known folder and a comma inside quotes, and split an IPv6
address that begins like a MAC address.

After the changes the 9x suite passed 2707 RDCHID lifecycle checks and
124 install plan checks, and the client 385. The move-check binaries
kept their SHA-256 values. These were host runs.

## The platform's arrival, restores that add only, and the Devices page

Each failed first. The check after `HID_Plat_Arrived` used the DDB address
of a platform that had unloaded since. A refused event left the arrival
without a retry, and a platform that never appeared was looked up without
end. `RDCMOU.DRV` unregistered during a check left RDCHID with the
hardware. The options had no effect on the recorded reason beside WINUSB
or another mouse driver. The install plan took winhid's own binding for
an original, and a restore left the `DevLoader` value that the original
did not have. The client wrote a raw snapshot before it had checked it,
left the evidence out of the Devices page, and kept compact MAC addresses
and disk serial fields.

After the changes the 9x suite passed 2734 RDCHID lifecycle checks, 42
coexistence checks and 141 install plan checks, and the client 394. The
move-check binaries kept their SHA-256 values. These were host runs.

## Refused events, late devices and names in the ANSI code page

Each failed first. A refused arrival event was retried without end. A
reinstall could not bind a PS/2 mouse that Windows had found after the
first install. The client kept a user name that differed from the
configured one in the case of a letter outside ASCII, the end of a USB
instance after a semicolon, and gave a clipped setup log without a line
end as complete. The rig asked for a file that it no longer stages, as a
probe on a guest machine showed.

After the changes the 9x suite passed 2750 RDCHID lifecycle checks and
149 install plan checks, and the client 410. The move-check binaries
kept their SHA-256 values. These were host runs.

## Guessed registers, a reset counter and the order of the report

Each failed first. A device found by the platform's address probe was
given up when register 0001h was not acknowledged. No memory for the
inventory at the last retry left no record. After a reset of the
processor's counter with a stopped VMM clock the millisecond clock
jumped. Two restored PS/2 instances could share one class key, and names
in quotes in the INI files were not recognised. The report asked for the
whole log before its first part was on the disk, `/log` at level 2 had no
warning, and DNS suffixes were kept.

After the changes the 9x suite passed 2786 RDCHID lifecycle checks and
160 install plan checks, and the client 416. The move-check binaries
kept their SHA-256 values. These were host runs.

## Two fingers on a pad without the multi-finger bit

A guest run showed that two fingers moved the pointer and never scrolled
on the NAV50 profile. That pad has the advanced gesture mode but not the
multi-finger capability bit, and the decoder wanted the bit. The packet
decoder's host test now runs with the RDCHID build's own code. It failed
on the NAV50 pad in both directions, on a jump at the first position of
the second finger, and on edge scrolling for a pad that reports one
finger only, which the NT driver has. After the change a two-finger
movement gives wheel steps in both directions and no pointer movement.

A 98 SE report from a guest showed `<path>` for every class driver. Such
references and other public forms now stay. The client passed 551 checks.
The move-check binaries kept their SHA-256 values.

## Drags at the edge, a busy bus and class keys in use

Each failed first. Edge scrolling on a pad that reports one finger took
over a drag with the button held or after a tap. A sleep command that met
a busy bus was dropped. An uninstall could write over the class key of a
device that had another driver by then, and a reinstall over winhid's own
mouse driver passed without its saved originals. A clipped setup log kept
the continued lines of a DNS search list whose heading was cut off.

After the changes the 9x suite passed 2921 RDCHID lifecycle checks and
165 install plan checks, and the client 561. The move-check binaries
kept their SHA-256 values. These were host runs.

## Quoted options, the restored class key and what the client leaves out

Each failed first. A quoted `Options=` line lost its last switch in the
direct reader, and a quoted path to `RDCMOU.DRV` was taken for another
driver. A probed address without a descriptor left no record. An
uninstall deleted the extra binding values from another class key than
the one it restored, and a blank in the system folder's path ended the
install. The client left out I2C HID nodes without a class on 9x, hid the
end of long rows in its window, kept host and server names, and lost a
whole line at the cut of a long setup log.

After the changes the 9x suite passed 2928 RDCHID lifecycle checks and
172 install plan checks, and the client 592. The move-check binaries
kept their SHA-256 values. These were host runs.

## One click too many at the edge, and one budget for the sleep command

Each failed first. A short edge scroll also clicked. The number of sleep
tries on a busy bus depended on how the stop began. The client took the
second byte of a double-byte character for a path separator, and kept
wireless profile names and the host names of network tools.

After the changes the 9x suite passed 3239 RDCHID lifecycle checks and
172 install plan checks, and the client 603. The move-check binaries
kept their SHA-256 values. These were host runs.

## Devices of one name, vendor SMBus drivers and split fields

Each failed first. Two I2C devices named TPD0 below two controllers were
taken for one. A touch screen that fell back to its mouse collection
still showed as a served touch screen. A burst of more than 256 bytes
from the shared winlib log lost its beginning. The install plan replaced
a vendor's SMBus controller driver. The client kept a private value that
stood on the line after its field, and had no warning beside the level in
System.

After the changes the 9x suite passed 3284 RDCHID lifecycle checks and
177 install plan checks, the diagnostics suite 689, and the client 610.
The move-check binaries kept their SHA-256 values. These were host runs.

Later host runs replace the stored command byte with a reserved snapshot
word set to RDCH_UNKNOWN. The decoded snapshot omits that word. At that
stage, HID over I2C report lines showed only the input length in the ring
and serial copy.

In the subsequent host run, the I2C ring and serial checks both failed
against the length-only driver and passed after removal of the I2C line.
The PS/2 aux and SMBus pad packet checks passed in the same lifecycle
suite. The client fixture also passed its packet filtering and wrapped
ring checks, and the guest judge's host fixtures rejected old I2C report
lines in the saved log or report.

## PS/2 mouse ownership log

The RDCHID lifecycle test checked the log ring after successful PS/2
callback registration. Against the original driver, four checks for
vxd: mouse driven by RDCHID failed. With the build-specific name, all
3772 RDCHID lifecycle checks passed. The move-check lifecycle tests
passed with the PLAT wording.

The host builds for RDCHID and the DOS and VxD move-check images passed.
The log key check passed with the pinned platform checkout. The name
and settings checks passed.
## Lifecycle after the serial touch join

The Windows host suite passed 5,659 RDCHID lifecycle checks and 2,713
standalone serial touch checks. It also passed 1,041 move-check lifecycle,
162 Have Disk, 21 control number, 16 Windows 3.x recovery, 101 HID and
option, 244 DOS ring, 69 DOS module loader, 29 core I2C and 181 installer
checks. The INF checks verified two RDCHID device bindings, 80 no-clobber
defaults, and the SerialTouch installer contract in 52 cases and 44 altered
copies. The earlier readings in this record are from before the join.

The RDCHID fixture kept separate arrival, polling and key timeouts. The
arrival cases preserved the previous decision while Appy waited or a
DevLoader read was incomplete. A failed dynamic serial stop reopened
admission. Successful exit retired input, arrival and diagnostic work.
The diagnostics fixture checked that the COM1 log copy queued under the
interrupt lock and drained once after interrupts were restored.

## Serial touch on the 0.0.1.0 base

With the pinned platform inputs, the Windows host runner passed 6175
RDCHID lifecycle checks and 1084 move-check lifecycle checks. The WSL
host runner passed the coexistence, I2C, S4 and serial touch suites.
Each of the six altered RDCHID lifecycle builds failed its expected
check. The portable touch host suite passed 447 checks, including the
HID collection and serial frame paths.

The production VxD compiled and linked and passed the map and snapshot
stack checks. The log-key inventory check rejected the existing seals
and serial call-site entries after the join. These are host readings.
