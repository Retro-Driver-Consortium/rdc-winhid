<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCTOUCH

RDCTOUCH.SYS is the USB touch HID minidriver for Windows 2000 through 7.
The x86 and amd64 NT images secure the named control device as described
in design record 0002, section 23.1. The x86-legacy image uses the WDM 1.0
import surface for the 98, Me and hosted paths. Translation uses the
touch engine and report builder in ../core/touch/core. Native mode uses the device's reports and
is selected at device start by the service's TouchNative setting. The INF
writes 0 (automatic) as the default and sets TouchNativeAuto to 1 for the
Windows 7 workstation Models decorations (NTx86.6.1.1 and NTamd64.6.1.1).
Automatic uses translation on the fallback models. Values 1 and 2
explicitly select native and translate mode, respectively. The settings
table is ../include/touch-settings.tsv.

The USB configuration exposed by the lower stack must contain one HID
interface at alternate setting zero and one interrupt-IN endpoint.
This covers a single-interface device or a single-interface composite
function. Only a PDO with the whole-device USB VID/PID hardware ID
permits a device-wide deselect on orderly stop or powered removal.
Composite functions leave the configuration to the USB parent.
Native input accepts padding within the read buffer and forwards only
the descriptor's report length. It drops reports with an unknown input ID,
reports shorter than the descriptor requires, and lengths beyond the read
buffer. The first invalid report is logged at each start. While touch is
disabled or calibrating, each decoded touch screen, pen, touch pad or
mouse collection forwards through its own contact and button releases.
Idle collections stop immediately. Other collections continue forwarding.
Native mode exposes the vendor collection only when the device uses
numbered reports and leaves IDs F0h, F1h and F2h free. The named control device (Win32 `\\.\RdcTouch`)
serves configuration, contacts and troubleshooting requests as described
in design record 0002, sections 23 and 24. The driver creates it when the
first touch device is added and deletes it when the last one is removed.
The native images stay loaded until restart (design record 0002, section 6.3).

On a started device, a request to leave D0 or repeat D0 closes the USB
submission gate. The worker drains submissions and cancels the interrupt
read before forwarding the power IRP. Admission waits for lower
completion. If the native image's extended completion registration is
refused, the driver keeps a reference on its driver object until system
restart, sets the plain completion routine and sends the request down.
Windows 2000 and the compatibility image use the plain routine.
The compatibility image retains the return windows described in
design record 0002, section 6.3. A D0 request
from a confirmed lower state goes down in the caller's context if the
queue is empty and nothing is below. A USB pipe
error triggers a WDM 1.0 reset-and-clear-stall URB before retrying. A cancellation that the driver did not initiate counts
as a read failure and retries after 100 ms without a pipe reset. A
successful interrupt transfer clears the failure count. Three consecutive
failures halt the reader and complete pending HID reads as disconnected.
A definite disconnect stops the reader immediately and latches the device
as gone until the next start. Successful D0 recovery can restart a reader
halted by retry exhaustion while the device is still started and
connected. HID reads wait for reprogramming and pending resets, and
queued releases precede new translated input.

- rdctouch.c and rdctouch.inf arrived from TOUCHWIN 1.0 as twwdm.c and
  touchwin.inf. The vendor HID collection carries TWCTL's protocol.
- ntcrt.c arrived from TOUCHWIN 1.0. The WDK links its own static compiler
  helpers, including memcpy and memset from libcntpr, so this build leaves
  ntcrt.c out.
- The build checks each native image against its own import allow list
  (x86-imports.allow or amd64-imports.allow) and the target exports.
  The compatibility image passes the WDM 1.0 allow list
  (wdm10-imports.allow) and the Windows 98 first edition and 98 SE export
  checks. It has equal section and file alignments. All images build the
  configuration URB locally and import no names from USBD.SYS.

Run python src/wdm/build.py from the repository root with WINDDK71DIR
pointing to WinDDK 7.1 and pefile installed for PE header handling. The
default builds x86, amd64 and x86-legacy. Pass one of those names to build
that target. The build writes images and maps under
`out/host/wdm/<target>/rdctouch`. The default build publishes the stamped
`package/nt/rdctouch.inf` alongside the x86 `rdctouch.sys` and
`AMD64/rdctouch.sys`. The NT INF uses class HIDClass. Windows 2000
selects the undecorated RDC Models and the RDC_Install.NT install.

USB touch on Windows 98 SE is in release 1, as decided by the maintainers,
once the touch and pen unplug resets are fixed and the fix is read on 98 SE
(roadmap task 5t.5a).
The Physical range fixed the divide-by-zero on Windows 98 first edition,
and its dgphys-1 reading passed. Windows 98 first edition stays outside
release 1 for USB touch. Windows Me stays outside release 1: rule R1 covers
its unplug, and the hang at the pen's installation is still open.
The first-edition fault was exception 00 in VxD MOUHID(02)+84C, called
from NTKERN(01)+E23D. On Windows 98 SE, surprise
removal of the touch device reset the system: the class driver re-sent a
read from its completion and the read dispatch completed it at once with
a not-connected status, until the stack ran out. The read dispatch now
keeps such reads queued (record 0002 section 25.7); its guest readings
are owed. In two Windows Me readings with the worker running, the pen
installation following the touch device installation did not return. That
hang happens before any unplug, and its cause is not found.

The combined or x86-legacy build publishes the release package for Windows
98 SE as `package/98`: `rdctch9x.inf` with the shipped IDs beside the legacy
image under its installed name, `rdctouch.sys`. The release carries both in
`98-me/`, and the 9x Setup offers USB touch from them on 98 SE alone (design
record 0033). The build retains `--test-9x-package` for guest testing. With it
the combined or x86-legacy
build also publishes the stamped `package/9x/rdctch9x.inf` beside
the current legacy image as `rdctch9x.sys`. An ordinary build removes
any previous build-owned `package/9x`. If a maintainer has placed a link
at `package` or `package/9x`, an ordinary build removes the link and stops
with an error. The link target stays intact. If package cleanup cannot
remove a read-only package file, the build stops with an operating
system error. The x86-legacy compiler output also holds `rdctouch.sys`
for the hosted WDM 1.0 path. The legacy
target writes its checked names to `../include/winwdm-imports-touch.txt`
for the hosted-driver check in design record 0002, section 7.1.

The binding sections list the shipped IDs from `../include/touch-ids.txt`.
They cover the ELAN touch screen (USB\VID_04F3&PID_2D4A) and the
Panasonic CF-F3 internal touch screen (USB\VID_0430&PID_056A). Both Windows 7
workstation sections use RDC7_Install. The other bindings use
RDC_Install.
The list's grammar (optional `&REV_rrrr` and `&MI_nn` parts, package
tags) is that of design record 0030, section 3.2; `check_ids.py` and the
profile generator read it through `../include/touch_ids.py`. The hosted
95 INF binds the ids tagged `hosted` (record 0030, section 3.3), today
the CF-F3 alone.

After the combined build, `python src/wdm/mktestinf.py` stages the NT
test package in `out/host/wdm/test-nt`.

The 9x staging package is for guest readings. `python src/wdm/mktestinf.py --test-9x-package` stages
that package in `out/host/wdm/test-9x`. Staging requires the checked package under
`package/nt` or `package/9x` and an empty destination. A build removes
its target package first and publishes it after all checks pass. A
single native target build leaves the NT package absent. A package folder
that holds a file the build did not write stops the build, and the file
stays. Run one build at a time for one output folder: two builds into
the same folder can mix their images. Both test INFs add the test-only
IDs and a null install for the TWCTL collection.

The arrived files retain their GPL-2.0-only notices. Repository additions
are GPL-2.0-or-later. See ../../NOTICE.md and ../../LICENSE.

`pad/` holds `RDCUPAD.SYS`, the USB game pad HID minidriver for Windows 98 SE to XP and x64 (design record 0020), with its own build (`pad/build.py`) and tests (`pad/test/padtest.py`).
