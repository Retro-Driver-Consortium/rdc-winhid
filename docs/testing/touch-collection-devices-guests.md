<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Touch: stale collection devices and the report 1 range, guest readings

Record 0002 section 22 and section 5.3. Every reading below is an emulator
reading (QEMU 11.1 with the usb-mtouch model, UHCI controller, Windows' own USB
and HID drivers) and a single reading: each was run once, on one virtual
machine image, with the rig's gestures played by the host. Nothing here is a
reading on real hardware. The guest script is `src/wdm/test/guest/TLEG.CMD`
(three starts: install, translate by the driver's automatic mode, then
`TouchNative` 2 and the pen); the helper is `src/wdm/test/guest/tdevinst.c`.
The rig that plugs the device, plays `gestures.txt` and reads the guest's
serial output is the one of the touch guest readings, kept outside this
repository; the readings' serial logs were kept in a scratch folder and are not
tracked.

What was read in each: `HID\VID_1209&PID_0005&COLnn` devices and their status
and names (the tree listing), and the window messages the probe saw for the 12
gestures. The tap of the gesture file is at 12000, 14000 of 0 to 32767: on
1024x768 it must arrive at 375,328; on 800x600 at 292 or 293, 256 (the system's own rounding).

| Reading | System | Driver and helper | Result |
|---|---|---|---|
| xp-2 | Windows XP | product-id attempt (translate mode reported the device's product id with bit 15 inverted); no removal step | The HID attributes read back the changed id, the collection devices kept the old names, COL01 and COL02 stayed "HID-compliant device" with no driver, no gesture arrived |
| xp-5 | Windows XP | same build, with the removal step | The reading did not reach its leg (the guest's set-up screen was not recognised); no result |
| xp-6 | Windows XP | translate mode without the product id change, removal step on install (helper build 39e508c5) | COL01 "HID-compliant mouse" and COL02 "HID Keyboard Device" started; the 12 gestures arrive in the automatic and translate starts, the tap at 375,328; the pen's pointer events arrive. The pen's COL02 showed a problem code in the listing taken straight after install and was started later |
| 2000-5 | Windows 2000 | same | COL01 to COL04 have drivers, all gestures, the tap at 375,328 |
| vista-5 | Windows Vista | same | COL01 mouse and COL02 keyboard, all gestures in both starts, the tap at 292,256 on 800x600, pen events |
| 7-5 | Windows 7 | same, no removal at the change to translate | Defect read: native start works; after `TouchNative` 2 collection 1 stays a touch device (status 01802000) and collection 2 the input configuration device; no translate input; no pen input |
| 7-7 | Windows 7 | removal step also at the change to translate and for the pen (helper build f55b5178) | Collection 1 mouse and 2 keyboard in translate; all gestures (tap at 292,256 on 800x600); pen events. The helper listed present devices only: it removed 2 of the pen's collections, the others kept stale entries |
| xp-8 | Windows XP | final helper (scoped by ParentIdPrefix, present or not) | The helper's log shows all four collection devices of the touch device and of the pen removed (DIF_REMOVE answered OK) and the USB device re-enumerated (answer 0), at install and at the pen's start; afterwards COL01 mouse, COL02 keyboard; 12 gestures, tap at 375,328; pen events |
| 7-9 | Windows 7 | final helper | Native start; after `TouchNative` 2 and the helper (its log shows the four collection devices of each removed, present or not, and the re-enumeration answered 0): COL01 mouse, COL02 keyboard; 12 gestures; pen events |
| xp-10 | Windows XP | final helper after review fixes (a full instance id takes one device; prefix terminated; wait and restart-flag results reported) | As xp-8: COL01 mouse, COL02 keyboard, 12 gestures in both starts, tap at 375,328, pen events; the helper's last line reads "removed 4 from 1 device(s) of 1 found" |
| xp-12 | Windows XP | final helper (exit code 3 for a restart, instance id length, list-end check; TDEVINST 0ce61067) | COL01 mouse, COL02 keyboard, 12 gestures in both starts, tap at 375,328, pen events; both helper runs exited 0 ("removed 4 from 1 device(s) of 1 found") |
| 2000-11 | Windows 2000 | final helper | As xp-12: COL01 mouse, COL02 keyboard, all gestures in both starts, tap at 375,328, pen events; helper exit 0 |
| vista-13 | Windows Vista | final helper | As xp-12: COL01 mouse, COL02 keyboard, all gestures in both starts (800x600, tap at 292,256), pen events; helper exit 0. A first Vista reading, vista-11, did not reach its leg (set-up screen not recognised) |

(xp-8 and 7-9 used the helper before its review fixes (5f7ac8cf...), xp-10 the helper after the first review fixes (c0980ec7...); xp-12, 2000-11 and vista-13 are the readings of the final helper (0ce61067...). Windows 7 has no reading of the final helper. A Windows 7 reading, 7-8,
did not reach its leg: the set-up screen was not recognised; it was run
again as 7-9.)

SHA-256 of the files in the readings:

| Reading | RDCTOUCH.SYS | TDEVINST.EXE |
|---|---|---|
| xp-2 | 65c11fb4780c3335c861bbd310b8738a9d3dbc3c2b1e6ad8782bfe8496c9c6bd | 606ad14d20ee35487a7591fb42c5db5dd5be0104cc48bfb780675b7c78d5102f |
| xp-6, 2000-5, vista-5, 7-5 | 42a3fc8c9532222967a3f4509681b376a1b2dd905d90f6322d13c802a120c59d | 39e508c531442aa2f27824113080f2cdfde8d3c950fd17197512c4f10cff6bbc |
| 7-7 | 42a3fc8c9532222967a3f4509681b376a1b2dd905d90f6322d13c802a120c59d | f55b5178d43d5ab357db38bdfb9ef7ce7267380ae245e69eb8481cade8a3696a |
| xp-8, 7-9 | c699823c176da79e4ef50903ca3162c979141f1a0b458c0eea9683de4b3a071b | 5f7ac8cf8e0dc37d7d1ee1157ab4aae504100acb3b51ad9d69601ee8a08b6b9b |
| xp-10 | c699823c176da79e4ef50903ca3162c979141f1a0b458c0eea9683de4b3a071b | c0980ec77bd9fa565ab42f7c06779c72372bb4009bbc8e10212e018dce0e83be |
| xp-12, 2000-11, vista-13 | f472bbccaf53cd711b9cd58e60bb7c9ddf9b3eb5da759033e25f9a9c32f35bd7 | 0ce61067f28b3c6d8f94156bb1a562d5cc3fc0b26f03bc0ef60bbfa247176b44 |

The xp-2 image is the product-id build; the others have the driver of the
current tree (its binary differs between the groups below: a rebuild). xp-6, 2000-5, vista-5
and 7-5 used a helper that removes the collection devices present at the time
of the call; 7-7 the same with a refresh-only mode.

Host checks of the range change: `tdescbuild` 1505 checks, 0 failed (touch host
build); the NT host suite passes with the platform checkout at the pinned
commit (a first and a second run each stopped on one `*_mutant.exe` link
error, which a third run did not repeat).

Absent USB parent and stale HID child under a present parent are different cases: the helper handles only the second (it looks for present USB devices). Not read: Windows 98 and Me (no collection devices of this kind there), a
reading on real hardware, two identical devices on two ports, a device that is
not present while the helper runs, and a reboot-needed removal.
