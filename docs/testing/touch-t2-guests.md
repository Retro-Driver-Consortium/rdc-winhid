<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Touch T2 on Windows XP, Vista and 7: guest readings

Record 0002 sections 23 (control device) and 24 (troubleshooting functions), on the native
RDCTOUCH.SYS images. Every reading below is an emulator reading: QEMU 11.1 with the
usb-mtouch and usb-mpen models on a UHCI controller, Windows' own USB and HID drivers, and
the host playing the gestures. Each was run once, on one virtual machine image. Nothing here
is a reading on real hardware.

The guest leg is `src/wdm/test/guest/TLEG.CMD` (install, the automatic start with every
gesture, then `TouchNative` 2 with the control device, the troubleshooting functions and the
pen), with one step added by the rig: a standard-user reading (below). The rig, which plugs
the devices, plays the gestures and reads COM1, is kept outside this repository.

## What each reading checks

- `install`, `install-pen`, `driver-file`: the test INF bound to the touch device and the
  pen, and RDCTOUCH.SYS in the drivers folder.
- `caps-auto`, `caps-translate`, `caps-pen`: the HID capabilities in each start.
- `ctlheld`: the control device answers while a press-and-hold is in progress.
- `ctldeny`: a request the control device must refuse is refused.
- `ctlset-hold-off`, `ctlset-hold-on`, `holdoff-buttons`, `holdon-buttons`: `TouchHold`
  set through the control device takes effect on the next press-and-hold (left button with
  it off, right button with it on).
- `level2`, `diag-mark`, `diag`, `level1`: the log level raised, the diagnostic marker
  written, the diagnostics read with a tap and a pinch played, the level restored.
- `ctl-replug`, `ctl-after-replug`: a handle opened before an unplug is refused afterwards,
  and the control device lists the device again after it is plugged back in.
- `stduser-ctl-read`, `stduser-diag-read`, `stduser-probe`: a standard user account made for
  the reading reads the settings and the diagnostics through the control device. The probe
  confirms the account's token is not an administrator's.

A step passes when its exit line on COM1 is 0 (for the standard-user steps, the value the
line asks for) and its CHECK line, where it has one, says PASS.

## Readings

| Reading | System | Machine | Result |
|---|---|---|---|
| xp-5 | Windows XP | test machine A (TCG) | Every step passed. E0 END reached |
| xpx64-5 | Windows XP x64 | test machine A (TCG) | Every step passed. E0 END reached |
| 7-5 | Windows 7 x86 | test machine A (TCG) | Every step passed. E0 END reached |
| 7x64-8 | Windows 7 x64 | test machine B (WHPX) | Every step passed, including the test-signing set-up. E0 END reached |
| vistax64-6 | Windows Vista x64 | test machine B (WHPX) | Every step passed, including the test-signing set-up. E0 END reached |

All five readings used the native images from before the anchor, in the package built
from branch `wt/winhidf-touch` at 41ae8b64. The anchor changed both native images.

SHA-256 of the files in the readings:

| File | SHA-256 |
|---|---|
| RDCTOUCH.SYS (x86) | cf973e5048fc462bb376884fc18d1a7de8fe161db3f5e2c015c3f3837092c6b1 |
| rdctouch.sys (amd64, test-signed) | 67cf5ef266982f1a911e63b8444775547dec2bde258b31d3a0eacec2da4f476c |
| RDCTOUCH-TEST.INF | 823a7e16ed8ca98dad5baf18a6d0877deacaf0deca220d7c643fdfcba9b9dfc2 |
| rdcprobe.exe | c8ef855a550a34419c4d60914b900672ee4888362a7cc89280a98cf1a921f8cf |
| TDEVINST.EXE (x86) | e8978f69921c5a0d0996f41449a142dab70786e7b9bf4dbf03071f1d007966d8 |
| TDEVINST.EXE (amd64) | c9cf4ecd7354856f5724beb904c1bfa37846dc521546b2a19cb6b7a0b484925a |

## The native anchor (record 0002, section 6.3)

Two readings of `wt/winhidf-touch` 6789342b, each run once on test machine A with QEMU 11.1, usb-mtouch
and usb-mpen: XP (winhidf-t2-xp-7) and Windows 7 x64 (winhidf-t2-7x64-10). Each completed the
guest leg with every check passing. After the last touch device was unplugged, the guest
waited until the device tree no longer listed VID_1209&PID_0005, then read
`sc query rdctouch` six times over about 5 s: all six read `STATE : 4 RUNNING`
(`E0 CHECK unplug-loaded PASS`). After the replug, the tree command exited 0 and listed
`USB Touch Device (RDC)` and its HID collections, all with problem 0
(`E0 CHECK replug-tree PASS`), and the control device answered
(`E0 EXIT ctl-after-replug 0`). The earlier anchor readings winhidf-t2-xp-6 and
winhidf-t2-7x64-9 (cba2e3d0) read the service state as soon as the control link had gone,
before removal was shown to be finished; these two replace them.

| File | SHA-256 |
|---|---|
| RDCTOUCH.SYS (x86) | 26ef1a86e550452c8af1b1cb636bba067ff4b86b22cc17a4361b04473b85537a |
| rdctouch.sys (amd64, test-signed) | 4277472fe8a14839f886fdc3a851bd3881aa867d0f927d1e374d56c2414e3805 |
| TLEG.CMD (with the rig's standard-user step) | cbc44e2ba975ade3101b4c17970c206d0b9dc791593650436239d687c0b584c1 |

Windows 2000, where plain completions depend on the anchor alone, has no reading.

## Readings of the reviewed head

Two readings of `wt/winhidf-touch` ad42f52f, each run once on test machine A with QEMU 11.1, usb-mtouch
and usb-mpen: XP (winhidf-t2-xp-10) and Windows 7 x64 (winhidf-t2-7x64-13). Each completed
the guest leg with every check passing: `driver-file`, `same-load`, `unplug-loaded` (six
reads of `sc query rdctouch`, all `STATE : 4 RUNNING`), `replug-tree` and `ctl-replug`. The
package the guests installed from has the hashes below. The host cases cover the pen
priority, its timeout and the recovery rules; the guests do not exercise them. They
replace the readings of 6789342b for the code of the driver.

| File | SHA-256 |
|---|---|
| RDCTOUCH.SYS (x86) | 70392783d85464659a1135c2df045a09ab92f60ddc413fbcda702dfb2e531f1c |
| rdctouch.sys (amd64, test-signed) | ea3750f64144a971652f3151baa9cf02bd7ab29bcdff6d0380850370295c404a |
| RDCTOUCH-TEST.INF | 823a7e16ed8ca98dad5baf18a6d0877deacaf0deca220d7c643fdfcba9b9dfc2 |
| TLEG.CMD (with the rig's standard-user step) | abf73b74318df42c2f8b5318f4ba991ffe8b78d27ab683157d8930a51b255d53 |

## Readings after the Physical range

Two readings of `wt/winhid-phys` 0138fbcb (the absolute pointer's X and Y now declare Physical
Minimum 0 and Maximum 32767), each run once on test machine A with QEMU 11.1, usb-mtouch and usb-mpen: XP
(winhidf-t2-xp-11) and Windows 7 x64 (winhidf-t2-7x64-14). Each completed the guest leg with every
check passing (`driver-file`, `same-load`, `unplug-loaded` with six `STATE : 4 RUNNING` reads,
`replug-tree`, `ctl-replug`). Compared with the readings before the change (winhidf-t2-xp-10 and
winhidf-t2-7x64-13): the caps files of the three collections are identical, and the pointer events
(`events-auto`, `events-translate`, `events-pen`, `events-holdon`, `events-holdoff`) carry the same
coordinates, with only timestamps and the order of one move report differing. The package the guests
installed from has the hashes below.

| File | SHA-256 |
|---|---|
| RDCTOUCH.SYS (x86) | 3b132d5a61ff93bedc2938cede460ac07af0c00de22f49a3040769126c300456 |
| rdctouch.sys (amd64, test-signed) | 81249d308cc946dbf9b6ebbbaec62b788742094887fcec2b1de32c4d6c204bf5 |
| TLEG.CMD (with the rig's standard-user step) | abf73b74318df42c2f8b5318f4ba991ffe8b78d27ab683157d8930a51b255d53 |

## Defects the earlier readings found

- The probe treated the end of the control device's list as a failure. Past the last index
  the driver returns STATUS_NO_SUCH_DEVICE, which arrives as Win32 error 2 on XP and 7. The
  probe now accepts 2, 433 and 55 there. This was a probe defect, not a driver defect.
- Earlier Windows 7 and Vista readings did not reach their legs. The guest images had passed
  their activation grace at the host's date (black desktop, a "not genuine" balloon), and
  the rig's screen templates no longer matched. The rig now starts these guests with an
  earlier guest clock (QEMU `-rtc base=...,clock=vm`). It types its set-up command without
  a check per character and lets the set-up's line on COM1 decide. When it cannot recognise
  the Run box for the shut down, it uses the ACPI power button.

## Not read

- Windows 2000 and Vista x86 have no reading of this package.
- Each reading ran once.
