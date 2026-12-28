<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT input guest readings

Emulator readings of the PS/2 image `rdcps2.sys` and of `RDCHMON.EXE`,
batches B1 and B3 of records 0008 (section 8) and 0009 (section 7). No
real hardware was used. The first packages were built from commit
28d1478. After the faults below were fixed, NT 3.1 was read, and NT 3.51
and 4.0 were read again, with images built from later commits. NT 3.51
and NT 4.0 SP1 passed access, pad and keys with the a61da15 image as they
had with the first.

| File | Built from | SHA-256 |
|---|---|---|
| `rdcps2.sys`, NT 3.1 to 4.0 | 28d1478 | `e05046f5e4a158f518776275505e40f7dc815c6b930a3c77449ab5c876a4e78e` |
| `rdcps2.sys`, NT 3.1 to 4.0, alignment 0x200 | cfca157 | `6ca1fac122a5b49989e5681bbabe294071e84a6e0795aaf33a108eff6e4a626d` |
| `rdcps2.sys`, NT 3.1 to 4.0, alignment 0x200, no kernel mutex | a61da15 | `fd8e6364c11ac65650c1088a234ce190e008144008dd681ca7d27cb1683d4f0c` |
| `rdcps2.sys`, WDM x86 | 28d1478 | `83da68367f1cbfccd3f9be192ea1013072d8b3c22f1fdfa941a9910bd124b75a` |
| `rdcps2.sys`, WDM x64, test-signed for the emulator | 28d1478 | `246306411070b3d96abc68b2d3754de6689de1a895e812e1fa2c618c6c0119f4` |
| `RDCHMON.EXE` | 28d1478 | `4338c578197f4cd4f09d6316bc9deb41789c04e1218f4f750c7ef934178267f7` |
| `RDCHMON.EXE`, Esc hot key on NT 3.x | cfca157 | `5be21e18dce7cfa828a10deb9099816fc573f7cc8edb7a8b1c11b1a3f2a103d8` |
| `RDCHMON.EXE`, Esc hot key on NT 3.x | a61da15 | `0aeb561434545c7b306b80f9e8bc5379ce27c8b12428da0ddd65c7486a84ef39` |

The sources of the WDM images have not changed since 28d1478. The two
later `RDCHMON.EXE` builds come from the same source.

The emulator was QEMU 11.1.2 (x86_64, software emulation) with the
Synaptics pad model of [qemu-synpad.md](qemu-synpad.md), profile NAV50,
or with QEMU's own five-button PS/2 mouse. Its SHA-256 is
`d41f41b9445e3834b26e76e344e714a8cf44302ddab06fd8ca91a003b0e9f17c`. The
host sent the touches, buttons and keys. A probe program in the guest
logged what reached a window, and opened the control device as each kind
of user. On NT 3.x and 4.0 the stock `i8042prt` was set to disabled, so
the typed logon went through the driver.

## Access to the control device (B1)

Each role ran as a process of its own with that user's token. The
standard user was a temporary local account, a member of Users only.
Each role opened the device with five access masks and tried Get
version, Set level and the mouse grab (IOCTL 809h) on every handle.

| System | Checks | Administrator and SYSTEM | Standard user |
|---|---|---|---|
| NT 3.1 (build 528) | 40 of 40, administrator only | as on NT 3.51, for the administrator | not read |
| NT 3.51 (build 1057) | 99 of 99 | Set level and grab work on every handle opened for writing or with `MAXIMUM_ALLOWED` | write opens fail with error 5; read and `MAXIMUM_ALLOWED` opens work, Set level and grab on them fail with error 5 |
| NT 4.0 SP1 | 99 of 99 | the same | the same |
| XP SP3 x86 | 99 of 99 | the same | the same |
| XP x64 SP2 | 99 of 99 | the same | the same |
| 7 x64 SP1 | 82 of 82 | the same; the grab was not tried as SYSTEM | the same; also for an administrator's filtered token |

On NT 3.1 the probe could not run as SYSTEM: its service did not start
there, so the SYSTEM and standard user roles were not read.

The change of the create check from `DesiredAccess` to
`OriginalDesiredAccess` was read against a control: the same image with
the older check. The control passed the same 99 checks on NT 4.0 SP1 and
on XP SP3. So the field was not reduced on these systems. The change is
hardening. NT 3.51 and 7 x64 have no control reading.

## Pad and keyboard (B1)

On NT 3.1, NT 3.51, NT 4.0 SP1, XP SP3, XP x64 SP2 and 7 x64 SP1 the
pad entered its native mode, the pointer moved in both directions, a tap
and the physical left and right buttons gave one press and release each,
and the keys A, B and C arrived. On NT 3.1 the typed logon went through
the driver. On XP SP3, XP x64 and 7 x64 the two-finger scroll gave
`WM_MOUSEWHEEL`. On NT 4.0 SP1 it gave none, as designed: Windows has no
wheel message before SP3, and the driver keeps the wheel for RDCHMON. The
driver logs at level 2 held no error line and no key value. On the x64
systems the package was signed with a test certificate, for the emulator
only.

On XP SP3 with `TouchpadDragLock` and `TouchpadPinch` on and RDCHMON
running, a dragged button stayed down while the finger was lifted and put
down again, and a tap released it. A pinch gave `WM_MOUSEWHEEL` with the
Ctrl flag. The key A, typed during the pinch, arrived. Afterwards Ctrl was
up and A arrived without it.

## RDCHMON (B3)

The NT 3.51 column is the reading with the hot key (`RDCHMON.EXE` from
cfca157, `rdcps2.sys` 6ca1fac1); the NT 3.1 column used the images from
a61da15. On NT 3.1 only the five-button mouse was read.

| Step | NT 3.1 | NT 3.51 | NT 4.0 SP1 | XP SP3 |
|---|---|---|---|---|
| Two fingers up and down | not run | `WM_VSCROLL`, both directions | `WM_VSCROLL`, both directions | `WM_MOUSEWHEEL` from Windows |
| Two fingers sideways | not run | `WM_HSCROLL` | `WM_HSCROLL` | `WM_HSCROLL` |
| Mouse wheel | `WM_VSCROLL`, both directions | `WM_VSCROLL`, both directions | `WM_VSCROLL`, both directions | not run |
| Buttons 4 and 5 | Alt+Left and Alt+Right once each, Alt up afterwards | the same | the same | Windows' own button messages (`XButtons` is 0) |
| Middle click, autoscroll, left click | scrolls without further input, stops; the click does not reach the program | the same | the same | the same |
| The next left click | arrives | arrives | arrives | arrives |
| Middle button held and dragged | scrolls while held, stops at the release | the same | the same | the same |
| Esc during autoscroll | stops, no shortcut | stops, no shortcut | stops | stops |
| Button 4 during autoscroll | stops, no shortcut | stops, no shortcut | stops, no shortcut | stops, no shortcut |
| After `RDCHMON /exit` | no helper messages | no helper messages | no helper messages | not run |

In the first NT 3.51 reading, with `RDCHMON.EXE` from 28d1478, Esc did
not stop the autoscroll (see below).

## Faults found

- **NT 3.1: the driver does not load.** The image was installed and the
  guest restarted, but the driver wrote nothing to its debug port and no
  keyboard worked. The image had a section alignment of 0x20, which NT 3.1
  is known to refuse. The same image runs on NT 3.51. The build now links
  with 0x200 and checks it (record 0008, 5.3).
- **NT 3.1: stop 0x0D.** With the alignment fixed the driver loaded, and
  NT 3.1 stopped with `MUTEX_LEVEL_NUMBER_VIOLATION` after the keyboard
  class connected. The image held one kernel mutex. Which acquisition
  tripped the check was not established (record 0008). The image now uses a
  synchronization event, and the build fails if a legacy image imports
  `KeInitializeMutex`. With that image NT 3.1 passed the pad, keyboard,
  access and RDCHMON readings above.
- **NT 3.51: Esc does not stop an autoscroll.** The helper polled the key
  state. The probable cause is that NT 3.x does not report it while
  another program has the focus; this was not tested on its own. The helper
  now uses a hot key there (record 0009, 4.3). With it, Esc stopped the
  autoscroll on NT 3.1 and NT 3.51.

## Readings owed

- NT 3.1: access as SYSTEM and as a standard user, and the pad under
  RDCHMON (two-finger scroll).
- NT 3.x: a shortcut sent while the user holds Alt.
- 7 x64: the mouse grab as SYSTEM.
- 2000: everything. Two base images stopped before the driver was
  installed: one at its logon, one at a box that asks for a restart to
  finish installing new devices.
- XP with `rdcsmb.sys`: the pad ids from the PS/2 node. The base image did
  not start on the machine type that has the SMBus controller. The emulator
  has no SMBus pad, so a working pad there cannot be read in it.
- NT 4.0 SP3 or later: the wheel messages from Windows.
- RDCHMON with a read-only handle, as a standard user.
- The TrackPoint: the driver code for it is not in these images.
