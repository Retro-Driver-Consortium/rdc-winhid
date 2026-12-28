# Hosted RDCTOUCH.SYS on Windows NT 3.1 to 4.0

This rig reads RDCTOUCH.SYS hosted by rdc-winwdm's `WDMHOST.SYS` on
Windows NT 3.1, 3.5, 3.51 and 4.0 (design record 0002, sections 7, 23
and 24; roadmap 5t.9). The image is the x86-legacy WDM 1.0 build, the
same image as the Windows 95 package's. It runs over rdc-usb-windows
0.2.0.0's NT 3-4 USB stack and the `HIDCLASS.SYS` stand-in of
rdc-usb-function-drivers, with the QEMU `usb-mtouch` touch screen.
The model has the fixed test-only ID 1209:0005
(`src/include/touch-ids.txt`).

## Files

| File | What it is |
|---|---|
| `stage.py` | Checks both kits and writes a new stage folder with `inputs.json` |
| `build-probe.cmd` | Builds `HNTPROBE.EXE` with MSVC 6 (Win32 GUI, subsystem 3.10, no C runtime) |
| `hntprobe.c` | The guest probe. It runs one phase script and writes each reading to COM1 |
| `run_legs.py` | Runs a leg (`run`), checks the inputs (`run --check`) or judges a saved run (`judge`) |
| `judge.py` | The checks over `evidence.json` |
| `test_judge.py` | The no-guest self-test, with planted faults |
| `leg.ps1` | The guest queue wrapper: `leg.ps1 SYSTEM HOST-ORDER`, SYSTEM one of `nt31`, `nt35`, `nt351` and `nt40` |

## Stage

Build RDCTOUCH.SYS from the worktree, or take an x86-legacy image
whose hash matches a build of the same `src/wdm`, `src/include` and
`src/core`. Build the probe and run its import check, then stage
into a new folder.

    python -B src/wdm/build.py x86-legacy --output-root OUT
    tests\guests\hosted-nt-readings\build-probe.cmd MSVC6-DIR PROBE-DIR
    python -B src/win32/check-imports.py --nt31 PROBE-DIR\HNTPROBE.EXE
    python -B tests/guests/hosted-nt-readings/stage.py STAGE --winwdm WINWDM-RELEASE --usb USB-RELEASE --touch OUT/x86-legacy/rdctouch/rdctouch.sys --touch-source "..." --probe PROBE-DIR/HNTPROBE.EXE

`--winwdm` is the folder of the rdc-winwdm 1.6 release and `--usb` that
of the rdc-usb-windows 0.2.0.0 release. `judge.py` pins the SHA-256 of
each release's own list (`SHA256SUMS` and `SHA256.TXT`). `stage.py`
refuses another list and checks every file against it. A file that is
not listed, a listed file that is missing or a wrong digest stops the
stage. It checks both kits again after the copy. The stage refuses an RDCTOUCH.SYS that is not the
x86-legacy native image and a probe that fails the NT 3.1 import
check. `inputs.json` records the worktree commit, whether the driver
sources were clean, the image's source and the digest of each staged
file. `binding.json` holds the RDCTOUCH binding.

## The binding

The rig writes the binding WinHID Setup will write. Setup is not
used. The rig copies RDCTOUCH.SYS to
`%SystemRoot%\System32\drivers\RDCTOUCH.SYS`. It makes
`HKLM\System\CurrentControlSet\Services\WDMHOST\Drivers\RDCTOUCH`
with these values:

- `ImagePath` (REG_SZ) `\SystemRoot\System32\drivers\RDCTOUCH.SYS`
- `HardwareIds` (REG_MULTI_SZ) with the IDs tagged `hosted` in
  `touch-ids.txt` (design record 0030, section 3.3), then the test-only `USB\VID_1209&PID_0005` for
  this rig alone
- `Start` (REG_DWORD) 3

The `Parameters` subkey gets the `RDC_95Params` defaults of
`src/wdm/rdctoucw.inf` as REG_DWORD values, with `TouchNative` 0
(translate). `TouchNativeAuto`, from that INF's separate
`RDC_95TranslateDefault` section, is not written. No
`Services\RDCTOUCH` key is made.

The two kits are installed by their own Setups, unattended:

- rdc-winwdm runs `nt3-4\nt4\SETUP.EXE /S` on NT 4.0. On NT 3.x it
  runs `nt3-4\SETUP.EXE /S`, then `nt3-4\host\HOSTCTL.EXE host register`
  (rdc-winwdm `docs/using/install.md`).
- rdc-usb-windows runs `tools\rdcuinst\RDCUINST.EXE /yes /nopause`. Its
  NT route writes the `Drivers` keys of `rdcuxhci` and of `rdcuhdu`
  for `USB\Class_03`, and copies `hidclass.sys`. The leg keeps
  `rdcuhdu` installed. The host's hardware-ID-first ranking must give
  the touch device to RDCTOUCH (rdc-winwdm `src/host/hbus.c`,
  `functionFor`).

Both Setups accept exit 0 or 3 (restart needed).

## The host's start

Mouclass connects only to the pointer ports that exist when it
starts. The stand-in makes its pointer port when the first minidriver
registers, inside the host's start. rdc-usb-function-drivers record
0032, section 8, asks rdc-winwdm (W5) for a host start ahead of the
"Pointer Class" group. rdc-winwdm 1.6 does not give one: `HOSTCTL
boot` sets `Start` 1 and no group. rdc-usb-windows leaves the host on
demand start. With only what the kits write, the host starts after
mouclass, so touch can reach the stand-in without moving the cursor.

The host order has no default. Each leg names one:

- `as-installed`: `WDMHOST` stays as both kits' Setups leave it, `Start`
  3 with no group. After the logon the leg runs `HOSTCTL start`. This is
  what a user gets by installing the kits.
- `hostctl-boot`: the leg runs `HOSTCTL boot`, as a user can by hand:
  `Start` 1 with no group.
- `rig-group`: the leg runs `HOSTCTL boot` and then writes `Group`
  "Pointer Port" on `Services\WDMHOST` itself, as a stand-in for W5. No
  released kit writes it. A pass with this order shows that the rest of
  the route works. It does not show that touch moves the cursor on a
  user's install.

The judge checks that `WDMHOST` has the `Start` and `Group` of the order
the leg names. `result.json` and the verdict carry the order and that
meaning. All other checks are the same for each order, so while W5 is
owed a leg of the first two orders is expected to fail `tap`, `drag` and
`tap-after-replug`. The control boot also saves the system's
`ServiceGroupOrder` list.

## The leg

One overlay of the installed system's disk is used. QEMU runs with
TCG, `qemu-xhci` at 00:05.0 and `usb-mtouch` (serial HNT0001) on its
first port from power-on. COM1 goes to `<boot>-serial.log` and the
debug console (port E9h, the host's log) to `<boot>-debug.log`. The
medium is the stage's `medium` folder as a FAT16 disk on IDE 1, with
the two phase scripts written per system. At each boot the rig logs
on as Administrator and types `X:\HNTPROBE.EXE X: X:\SCRIPT` into the
Run box. It tries drives D to G until the probe's start line is on
COM1.

1. **Control boot.** Both Setups run, then `HOSTCTL start`, `hold`,
   `tree` and `log`. The probe reads the host's service state, the
   `Drivers` keys and the absent `Drivers\RDCTOUCH`. It opens
   `\\.\RdcTouch`, which must fail. It then stages RDCTOUCH as above
   and sets the host's start. It reads the keys back and shuts Windows
   down (`ExitWindowsEx`).
2. **Reading boot.** The host starts as the host order has it and the
   device is already on the bus. The probe reads the service state, the
   `Drivers` keys (`HostStatus`, `HostDevices`) and `HOSTCTL tree` and
   `log`. It opens `\\.\RdcTouch` and sends Get version and Status.
   For each touch it shows a full-screen window, puts the cursor in the
   middle of the screen, away from every touch, writes `touch-wait`
   and records the cursor and the button messages. The rig plays the
   touch with QMP `qom-set` on the device's `script`: a tap, a drag,
   then a tap after the replug. On `plug-wait unplug` the rig sends
   `device_del`. The probe waits for the control device to lose its
   started screen row. On `plug-wait replug` the rig plugs the device
   back on the same port (`device_add`). The probe waits for a started
   row and lists the visible dialogs before and after. Then it shuts
   Windows down.

After the probe's power-off line, a clean shutdown is either QEMU
exiting with code 0 or a screen unchanged across two dumps 5 s apart
(NT's "safe to turn off" screen). In both cases the host's
`host: shutdown:` line must be on the debug console after the line.
The rig waits up to 180 s.

## The checks

`judge.py` names each check. `test_judge.py` plants one fault or more
for each check:

- `kit-files`: each file the guest was given, hashed from the leg's own
  medium, matches the released list of its kit, and that list has the
  pinned digest. RDCTOUCH.SYS and the probe match the staged ones. The
  saved run keeps the digests and both lists.
- `phases-complete`: both scripts ended with no probe failure.
- `install-winwdm`, `install-usb`: the Setups' exits. The `rdcuxhci`
  and `rdcuhdu` keys are there.
- `control-host-running`, `control-node-seen`: WDMHOST runs and the
  1209:0005 node is enumerated in the control boot.
- `control-no-rdctouch`: no RDCTOUCH key, no node on RDCTOUCH, no
  RDCTOUCH start, and `\\.\RdcTouch` does not open.
- `staged-image`, `binding-keys`, `host-start`: the copied image's
  SHA-256 and the keys read back. WDMHOST has the `Start` and `Group` of
  the host order. For `rig-group` the system's `ServiceGroupOrder` has
  "Pointer Port" before "Pointer Class".
- `reading-host-running`, `host-status`: WDMHOST runs. `HostStatus`
  is 0 and `HostDevices` is 1 or more. The host writes both once, after
  its start's device starts (rdc-winwdm `src/host/hmain.c`,
  `reportAll`). A touch device whose enumeration ends after that
  report is counted only at the next start.
- `function-driver`: up to the unplug, every `node N child of P:
  USB\VID_1209&PID_0005 ... -> DRIVER` line of the host names RDCTOUCH.
  The last such node has `node N RDCTOUCH start device -> 0`, and no
  other driver, failed start or removal is logged for it.
- `generic-not-claiming`: `rdcuhdu` is still installed and is never
  the node's function driver.
- `control-device`: `\\.\RdcTouch` opens. Get version gives 0x100
  with the valid, USB touch and Status bits and driver 7. The Status
  header is version 1 (16-byte header, 24-byte rows) and not
  withheld. A screen row is present and enabled with no fault.
- `action-order`: the rig did the tap, the drag, the unplug, the replug
  and the second tap, once each and in that order.
- `tap`, `drag`, `tap-after-replug`: the rig played that touch once and
  QEMU accepted it. There is one button press and release each. The
  cursor starts away from the touch and ends where the finger was
  lifted. The tap's press, release and final cursor land within 3 % of
  the screen's width of the mapped point. The device's 0 to 32767
  maps onto the whole screen. The drag presses near its start, moves
  at least three times with the button held across half its span or
  more, and releases near its end.
- `unplug`, `replug`: QMP's `device_del` and `device_add`. The
  control device loses its started row, and the host completes the first
  node's removal before the replug.
  Then the owner check of `function-driver` holds again for the lines
  after the replug, and the control device has a
  started row again.
- `no-new-prompt`: the same dialogs before the unplug and after the
  replug.
- `control-shutdown`, `reading-shutdown`: the clean shutdown above.

The calibration Save to `Drivers\RDCTOUCH\Parameters` and its reload
after a restart are not read.

## Run and recheck

    python -B test_judge.py
    $env:GUESTQ_MACHINE='local'; $env:GUESTQ_ID='hnt-check'; $env:GUESTQ_DRYRUN='1'; $env:GUESTQ_PORTBASE='0'
    powershell -File STAGE/leg.ps1 nt40 rig-group

The dry run checks every staged digest and the medium's kits. It also
checks the bases and the `usb-mtouch` QEMU build (its SHA-256 is fixed
in `run_legs.py`). It writes and checks the phase scripts. It starts
no guest. This PC takes only the dry run. Submit the real legs to test machine A
or test machine B with `GUESTQ_RROOT` set. The queue root must have
`bases/nt31-base.img`, `nt35-base.img`, `nt351-base.img`,
`nt40-std-pic.img` and `vm/mtouchmodel/run2`. Each job writes to
`vm/whtouchnt/<GUESTQ_ID>`: the overlay, the logs, `qmp` replies in
`evidence.json`, the screens, then `result.json`. Recheck a saved run
offline:

    python -B run_legs.py judge WORK

A run recorded with another binding needs `--binding` and the digest its
guest record gives:

    python -B run_legs.py judge WORK --binding SHA256

The exit code is 0 when every check passes. It is 1 when a check
fails, 2 when a boot did not complete, and 4 for an input or rig error.

## Local folders

The input check on a local PC (`GUESTQ_MACHINE=local`) reads its folders from
the environment. `RDC_VM` is the root of the guest images (default
`C:/rdc-vm`). Base images are looked for first in the folder `RDC_VM_BASES`
(default `extra/bases` under `RDC_VM`), then in `bases` under `RDC_VM`.
