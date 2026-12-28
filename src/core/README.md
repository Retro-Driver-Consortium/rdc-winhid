# src/core: the logic a host compiles into itself

The folders here hold device logic with no operating system calls, for the Windows
drivers and for a host outside Windows, such as a 32-bit DOS core (flat, Open Watcom)
and its 386 enhanced mode VxD. `scripts/check_core.py` holds the reusable units to
that: each compiles by itself with Open Watcom wcc386 and with the NT compiler (the
watcom set with wcc386 alone),
includes no operating system header, uses no floating point, and calls nothing but
the host interface listed below. Run it after any change here:

    python scripts/check_core.py            (WATCOM and MSVC6DIR name the kits)
    python scripts/check_core.py --report   (which unit is in which set, and why not)

A new `.c` file under `src/core` joins the set whose folder pattern names it (`ps2`,
`usbpad`, `touch/apple`), else the portable set, and must pass as it is; `test`
folders and `host` of `src/core` are not units. `test/hostex.c` is a worked example of a host.

## The sets

A set is a group of units, the switches they are built with and the calls their host
provides. Include paths: every header folder of `src/core` outside `nt`, `dos9x`,
`host` and `test`, `src/include`, and what the set adds.

| Set | Switches | Extra include folders | The host provides |
|---|---|---|---|
| portable | none | none | nothing but the compiler's own string routines |
| dos-ps2 | `PS2_DOS9X`, `RDCH_DOS_RESIDENT`, `WH_PS2_HOST_SEND_ONCE`, `PS2_FAM_*=1` | `core/host`, `dos/core` | `ksnprintf`, `strlcpy`, `plat_ms`, `plat_udelay`, `plat_mouse`, `irq_save`, `irq_restore`, `inb`, `outb`, `kbc_aux_frame_pending`, `dos_aux_drop_frame` |
| usbpad | `USB_HARNESS`, `RDC_WDM_PINCH` | `core/host`, `nt`, `core/engine/nt`, `core/hid/nt` | `OsTimeMs`, `OsGetConfig`, `RdcGetConfig`, `OsLock`, `OsUnlock`, `UsbMemSet`, `UsbMemCpy`, `UsbLog` |
| watcom | none, wcc386 alone | none | nothing |
| gamepad | none | `wdm/pad` | nothing but the compiler's own string routines |

The watcom set holds host calls written in Watcom inline assembly (the VMware backdoor
of the PS/2 decoder); a host that links them defines what `wh_transport.h` names for
them. `smbus/rmif*.c` (the SMBus pass-through to a pad's stick) and
`smbus/dos9x/smbf*.c` (that stick's packets), where present, are built in the dos-ps2
set, whose TrackPoint unit they call; the host gives the transport the RMI register
access, the wait and the millisecond clock of its timeouts (`RMIF03_BUS`).

`host/core.h` and `host/winusbnt.h` declare what a host gives the two sets that need
headers. Three headers a set needs still lie outside `src/core`: `src/dos/core/usb.h`
(the engine's and the PS/2 glue's declarations), `src/nt/usbinput.h` (HID layouts)
and `src/nt/rdchsetrd.h` (`RdcGetConfig`); the gamepad set's own headers,
`rdcupdco.h` and `rdcupbr.h`, lie with its files in `src/wdm/pad`. The check holds a
set to its host list as a whole, not unit by unit: `inb` and `outb` are meant for
`kbc.c` alone.

## Units

Sizes are what Open Watcom makes of them for flat 32-bit code, rounded; "stack" is
the largest single frame in the folder, not a call chain.

| Files | What they do | Entry points | Code / data / bss, stack |
|---|---|---|---|
| `ps2/ps2.c`, `synaptics.c`, `synold.c`, `elan*.c`, `alps*.c`, `focaltech.c`, `cypress.c`, `sentelic.c`, `lifebook.c`, `byd.c`, `vmmouse.c` | PS/2 pad detection, mode set-up and packet decoding, one caller-owned `PS2PAD` for each pad | `Ps2PadDetect`, `Ps2PadByte`, `Ps2PadService`, `Ps2PadTickAt` (`ps2.h`) | with the rows below to `kbc.c`: 43 KB / 2.5 KB / 1.5 KB, 200 bytes |
| `ps2/mouse.c`, `tpoint.c`, `tpguest.c`, `ps2opt.c` | plain PS/2 mouse; TrackPoint settings; defaults of the optional host calls | `Ps2Mouse*` (`mouse.h`), `Tp*` (`tpoint.h`), `Ps2StickSetup` | |
| `ps2/dos9x/ps2tp.c` | the DOS and 9x glue: probe the aux port, run the pad, feed the engine; one pad | `ps2tp_probe`, `ps2tp_byte`, `ps2tp_tick`, `ps2tp_off` (`dos/core/usb.h`) | |
| `ps2/dos9x/kbc.c` | the 8042 seen from the mouse side; only for a host that owns the controller | `kbc_begin`, `kbc_cmd`, `kbc_read`, `kbc_end` | |
| `engine/dos9x/ptp.c` | the gesture engine of the DOS flavour: HID precision touch pads and decoded contacts to pointer events | `ptp_new`, `ptp_feature`, `ptp_input`, `ptp_new_abs`, `ptp_contacts`, `ptp_tick`, `ptp_free` | 8 KB / 0 / 6.5 KB (six pads), 540 bytes |
| `engine/nt/ptp.c` | the gesture engine of the NT flavour, with drag lock and pinch; caller-owned state | `PtpParse`, `PtpInit`, `PtpReport`, `PtpFrame`, `PtpTick` (`ptp.h`) | 10 KB / 0.2 KB / 0, 200 bytes |
| `usbpad` | a USB precision touch pad from its report descriptor to the reports of the device presented; caller-owned `UPAD` | `upad_open`, `upad_input`, `upad_tick`, `upad_take` (`upad.h`) | 4 KB / 0.2 KB / 0, 160 bytes |
| `hid` | report descriptor walk and fields, keyboard layout and translation, held keys | `HidWalk`, `HidGetField`, `HidParseKeyboard`, `HidKbdDiff`, `kbdhold_*` | 8 KB / 0.6 KB / 0, 570 bytes |
| `hid/nt/hidparse.c` | mouse, touch screen and touch pad layouts from a descriptor | `HidParseMouse`, `HidParsePtp` (`usbinput.h`) | 3 KB / 0 / 0, 860 bytes |
| `touch/core` | touch screens and pens: HID and serial protocols, gestures, settings, calibration arithmetic, the presented descriptor | `tw_hid_*`, `tw_engine_*`, `tw_ser_*`, `tw_config_*`, `TouchBuildDescriptor` | 22 KB / 1.6 KB / 0, 360 bytes |
| `touch/host` | the touch core behind one call interface | `TouchHostInit`, `TouchHostReport`, `TouchHostTick` | 2 KB / 1.6 KB / 0, 140 bytes |
| `calib` | calibration capture, fit and apply (integer) | `rdch_cap_*`, `rdch_cal_*`, `rdch_load_*` | 15 KB / 0.7 KB / 0, 710 bytes |
| `store` | the settings and calibration file format, its safe rewrite over host file calls, checksums, receipts | `rdch_ini_*`, `rdch_store_*`, `rdch_reg_*`, `rdch_recover` | 44 KB / 1 KB / 0, 1.4 KB |
| `status` | the status block the clients read | `rdch_st_*` | 3 KB / 0 / 0, 1.6 KB |
| `kinds` | which device kinds are on: switches, defaults, names | `rk_*` | 8 KB / 3.5 KB / 0, 260 bytes |
| `diag` | logs, snapshots, HID and USB dumps | `rdch_log_*`, `hiddump.h`, `usbdump.h` | 33 KB / 7.5 KB / 0, 300 bytes |
| `../wdm/pad/rdcup{dcf,ddt,dgi,did,dxu,ds3,dns,drp,brc}.c` | USB game pads: device table, start sequences, packet decoding, the HID report; caller-owned state | `XpFindDevice`, `Xp*Parse`, `XpGipNextInit`, `XpNs*` (`rdcupdco.h`) | 8 KB / 12 KB / 0, 70 bytes |

## What a host provides beyond the calls

- **Time**: milliseconds (`plat_ms`, `OsTimeMs`, or the argument of the `*At` calls),
  and a tick every 10 to 50 ms while a gesture or a timer is pending.
- **Transport**: PS/2 bytes through `struct ps2io` (`ps2tp.c`) or `PS2PAD_IO`
  (`wh_transport.h`); USB and I2C HID reports as byte arrays with the report ID first
  when the descriptor uses report IDs,
  and the feature reports the unit asks for. The I2C and SMBus transports are not in
  these sets yet (below).
- **Settings**: `OsGetConfig` and `RdcGetConfig` answer by name; a host that stores
  settings or calibration in a file uses `store` and supplies its file calls.
- **Output**: `plat_mouse` (DOS flavour), a `PTP_OUT` callback (NT flavour) or the
  reports of `upad_take`.

## Call rules

- Nothing here allocates, waits on an operating system or sleeps. `ps2` set-up calls
  busy-wait through the host's read and stall calls, and belong to the host's
  initialisation or work loop, not to its interrupt handler. Calls through function
  pointers a host hands in are the host's own; the check does not see them.
- Calls for one instance (`PS2PAD`, `UPAD`, `PTP_STATE`, an engine slot) are serialized
  by the host. Different caller-owned instances are independent; the DOS engine's slots
  share one pool and its interrupt guard, so calls for them are serialized together.
- One of a kind: `ps2tp.c` and `kbc.c` hold their state themselves (one aux port, one
  8042). The DOS engine holds its pads in a fixed array (`MAXPTP`) and takes
  `irq_save` where a tick and a report can meet.
- Integer arithmetic only.

## Licences

Each file's head says its licence, and for a file that arrived from another project
its row in `NOTICE.md`. The repository is GPL-2.0-or-later. The touch core files from
TOUCHWIN and the PS/2 files that follow Linux drivers are marked GPL-2.0-only in
their heads or rows. A file with no licence line of its own is covered by its
`NOTICE.md` row or by `docs/from-platform/NOTICE.md`.

## Which files to take

Take the units of the sets you need, their headers, `src/include`, and the three
headers named above; write your own `core.h` and `winusbnt.h` from those in `host`.
A DOS core for PS/2 pads takes the dos-ps2 set; USB precision touch pads the usbpad
set; USB game pads the gamepad set; touch screens `touch` and `calib`.

## Worked example

`test/hostex.c` gives the DOS flavour of the engine a report descriptor and the input
reports of `test/hostex-trace.txt` (made for the simulated pad of `usbpad/test`, not
recorded from hardware) and prints the pointer events: motion, a tap, a two finger
scroll. It is some eighty lines and shows the whole host side of that unit:

    pad = ptp_new(PadDesc, sizeof(PadDesc));
    ...
    ptp_tick();                        /* every 10 ms */
    ptp_input(pad, report, length);    /* plat_mouse() is called from here and from ptp_tick */

The check builds it, runs it and compares its output with `test/hostex.txt`.

## Device logic that is not yet fit to take (later work)

| Where | What | State | Estimate |
|---|---|---|---|
| `src/wdm/pad` (the files of the gamepad set) | game pad logic outside `src/core` | fits as it is; moving it changes paths in the build scripts, tests and provenance rows | small, half a day |
| `src/dos/core/usb.h`, `src/nt/usbinput.h`, `src/nt/rdchsetrd.h` | headers the sets need | move into `src/core` | small, some hours |
| `src/nt/padids.c` | PnP id text of a PS/2 device | fits as it is | small |
| `smbus/dos9x/smbtp.c`, `smbus/nt/smbtp.c`, `smbtpdec.c`, `smbus.c` | SMBus pads (Synaptics RMI4, ELAN): two separate copies of the set-up and decoding; the DOS one needs the platform's PCI and SMBus headers, the NT one is one driver with its kernel code | large: one decoder and init unit over a host transport call | 3 to 5 days |
| `i2chid/dos9x/i2c.c`, `i2chid/nt/i2chid.c` | I2C HID: the protocol (descriptors, reset, power, reports) is written twice, each inside its host | large: one protocol unit over a host I2C call | 3 to 5 days |
| `engine/dos9x/ptp.c`, `engine/nt/ptp.c` | two gesture engines with different features and output | large: one engine, all hosts tested again | a week |
| `src/wdm/rdctouch.c` | USB touch: which presentation and pass-through a device gets, native report handling, beside the kernel work | large: take the decisions into `touch` | 3 to 4 days |
| `src/wdm/usbpad/rdcutpub.c` | USB touch pad start and stop order, beside the URB code | small to large, by how much a host wants | 1 to 2 days |
| `src/vxd/sertouch.c`, `src/nt/twntser.c`, `src/win32/sertouch.c` | serial touch: the port, line settings and automatic detection order around `touch/core/twser.c` | small change: one detection policy over host port calls | 1 to 2 days |
| `src/vxd/vxdcal.c`, `src/nt/calnt.c` | who may capture and when a fit is taken, around `calib` | large: host glue for the most part | 2 days |
| `src/nt/rdchset.c`, `src/include/rdchset.h` | the settings' ranges | small: one table in `src/core` | half a day |
