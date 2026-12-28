# RDCTOUCH.SYS: vendor packet panels and the HID touch screen, guest readings (record 0030)

Emulator readings (QEMU 11.1.2, TCG), one run each, with the test package and test-only ids. No real panel has been read.

## Vendor packet panels (`usb-vtouch`, 1209:0007)

Each run installs the test INF on the panel, then takes the four families (eGalax, 3M MicroTouch, Gunze, NEXIO) with TouchNative automatic and with TouchNative 2: a tap, a drag and a tap, and the model's counters. The last step unplugs NEXIO and plugs it in again. A family passes when the model was started, counts no fault and no owed request, 18 packets reached the host, and for NEXIO every packet was acknowledged.

| Run | System | Driver sources | Result |
|---|---|---|---|
| `xp-panel-b1` | Windows XP x86 | b8f0c8f7 | All nine passes; presses, releases and drag end points delivered to the test window |
| `2000-panel-b3` | Windows 2000 | b8f0c8f7 | All nine passes; the same |
| `7-panel-1` | Windows 7 x86 | 41401f50 | All nine passes; the same |

`rdcprobe diag` ends with exit 1 in these runs because the run does not set the diagnostic level it asks for; its report is printed all the same.

## HID touch screen and pen (`usb-mtouch`, 1209:0005 and 1209:0006)

| Run | System | Driver sources | Result |
|---|---|---|---|
| `xp-2` | Windows XP x86 | 41401f50 | Every check passed, the unplug and replug ones among them |
| `2000-b3` | Windows 2000 | b8f0c8f7 | Every check passed but `unplug-loaded`: the check reads the service state with `sc`, which Windows 2000 does not have, so the state after the unplug is not read |

## Composite functions and their instance ids

A QEMU `usb-audio` device, a composite one, on Windows XP x86 and Windows 7 x86: the function node `MI_00` has the Capabilities value A4h (XP) and A0h (7), without the unique id bit, and the instance id `6&3ad99a2e&0&0000` under its parent's `ParentIdPrefix` `6&3ad99a2e&0`. Record 0030, section 7.2, says what follows for pen and touch groups.

## Not read

The pass-through of section 6.1 and the groups of section 7 have no guest reading. Windows 98 SE did not reach the panel reading: the run stopped in the rig's setup, at its desktop check. Windows 7 x64 needs a signed test package, which was not made.
