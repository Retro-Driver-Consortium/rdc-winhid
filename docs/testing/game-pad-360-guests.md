<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Xbox 360-protocol pads on Windows XP and 7: guest readings

Record 0020, section 2. Emulator readings: QEMU 11.1 under WHPX, a simulated pad (`src/wdm/pad/test/sim/rdcupdem.py`) over usbredir on `piix3-usb-uhci`, Windows XP SP3 x86 and Windows 7 SP1 x86. No real pad. Each is single. The package was Setup, the x86 `rdcupadx.inf`, `rdcupad.sys` and a catalog signed with a throwaway certificate.

| System | What was done | Read |
|---|---|---|
| 7 | wired pad `045E:028E`, no RDC package | Windows' own `xnacc.inf`, "XBOX 360 Controller For Windows", running. `xnacc.inf` names `USB\Vid_045E&Pid_028E` and `USB\MS_COMP_XUSB10` |
| 7 | pad `0E6F:0201` that reports the compatible ID XUSB10 | `xnacc.inf`, driver rank 00FF2000 |
| 7 | receiver `045E:0719`, no RDC package | problem 28, no driver |
| 7 | Setup with the receiver | one "USB game pad" row, unticked; ticked and installed: "Wireless Game Pad Receiver (RDC)" and four game controllers running; rank of `rdcupadx.inf` 00FF1001 |
| 7 | then the pad `0E6F:0201` | only `xnacc.inf` matches it |
| 7 | then the wired pad `045E:028E` | both INFs match; `xnacc.inf` rank 00FF0001 is ahead of ours, 00FF1001, and serves the pad |
| 7 | Setup again with that pad | "Another driver uses it.", the box cannot be ticked |
| XP | wired pad `045E:028E`, no RDC package | no driver |
| XP | Setup, ticked, installed | "Game Pad (RDC)" and its game controller running |
| XP | shut down with that pad connected | shut down and started again |

## Input

Setup and the x86 pad driver built from one head, the pad installed by Setup, its input read by a small program that prints each change of `joyGetPosEx` while the simulated pad walks a fixed pattern: each button alone, the hat four ways, each stick axis to both ends, each trigger. The sequence of states seen was compared with the pattern's. Single runs.

| System | Pad | Read |
|---|---|---|
| XP | wired `045E:028E` | A, B, X, Y, the shoulder buttons, Back, Start, the stick presses and Guide are buttons 1 to 11; the hat is the POV; left stick on X and Y (up is low Y), right stick on U and R; the triggers on Z, one each way. The same after unplug and plug, and after a restart |
| XP | receiver `045E:0719`, one pad | the same on the first of its four game controllers, nothing on the others; then two pads, each controller delivering |
| 7 | receiver `045E:0719` | the same |

In the first seconds after XP's restart the program missed some states; a whole cycle later in the same reading was exact. No state landed on a wrong axis or button. On Windows 2000 `joyGetPosEx` gives the right stick's left-right on V and its up-down on U.

## Over rdc-usb-windows' pad driver

A simulated Xbox One pad `045E:02EA`, rdc-usb-windows' pad INF of 0.2.2.0 installed first (with the `rdcupad.sys` of 0.1.8.0; on XP with one line added so that a test catalog covers x86). XP x86 and Windows 2000 SP4 (TCG, one processor). Single runs.

| Step | XP | 2000 |
|---|---|---|
| Before Setup | the input walks the pattern; `rdcupad.sys` is rdc-usb-windows' | the same |
| Setup | the pad's row names that driver, unticked; ticked and installed | the same |
| After Setup | the input walks the pattern; `rdcupad.sys` is this package's | the same |
| After a restart | the same | the same |
| Removal, then restart | the pad is on rdc-usb-windows' INF and `rdcupad.sys` again, no `rdcupad.sys.was`; the input walks the pattern | the same |

At the removal XP asked once, "has not passed Windows Logo testing" for rdc-usb-windows' package, and 2000 once, "Digital Signature Not Found"; neither asked about replacing a newer file, since Setup moves its own `rdcupad.sys` aside for that install.

## Last round

| System | Pad | Read |
|---|---|---|
| XP | wired `045E:028E` | installed; the input walks the pattern, also after a restart; removed, restarted: no driver, no `rdcupad.sys` |
| XP | receiver `045E:0719`, two pads | the two pads sent different patterns; each game controller walked its own, and never the other's at the same time |
| Vista SP2 x86 | wired `045E:028E`, no RDC package | Windows' own `xnacc.inf` |
| Vista SP2 x86 | receiver `045E:0719` | installed by Setup; the input walks the pattern. In a second run, removed by Setup and restarted: the receiver has no driver, as before Setup; no `rdcupad` service, no `rdc*` file in `System32\drivers`, and no `oem*.inf` names `RDCUPAD` |

## Removal, then restart

The pad is connected, installed by Setup, removed by `SETUP /uninstall` with "Restart now". The guest was QEMU with `-action reboot=shutdown`, which ends the emulator when Windows restarts; it was then started again on the same disk. Three runs of each, single otherwise.

| System | Simulated pad | Read |
|---|---|---|
| XP | wired `045E:028E` | restart reached in 8 to 11 s; Windows started; the pad has no driver information; no `rdcupad` service |
| XP | receiver `045E:0719` | the same |
| 7 | receiver `045E:0719` | restart reached in 3 to 5 s; Windows started; the pad has no driver information; no `rdcupad` service (read in three further runs) |
| 7 | wired `045E:028F`, with an earlier INF that listed it | the same |
| XP, TCG, restart in place | wired `045E:028E` | Windows restarted and reached the desktop; the Found New Hardware wizard opened for the pad |

## A restart in place under WHPX

With no pad and no package, XP and 7 told to restart under WHPX with a reset in place did not come back: QEMU logged "WHPX: Unexpected VP exit code 4" and stopped the guest ("paused"). The same restart reached the desktop under TCG, and ended QEMU with `-action reboot=shutdown`. Earlier readings here that stayed on "Windows is shutting down..." after a removal were restarts in place under WHPX. A power-off was not affected.

Not read: any x64 system, Server 2003, a replug on another port on XP.
