<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0032: Apple USB trackpads (roadmap task 8.17)

Status: Proposed

## As built (read this first; it replaces what differs below)

- Host driver: `RDCUTPAD.SYS` of record 0034 (question Q1, option (b)), not `RDCTOUCH.SYS`. The Apple pads are a family of its table (`src/core/usbpad/ufam.h`); `RDCTOUCH.SYS`, its profile table, `touch-ids.txt` and record 0030's program runner are not used. Sections 5, 9, 11.2 (profile rows) and questions Q5, Q6, Q9, Q11 and Q12 therefore do not apply.
- The group is untried: no trackpad has been read, in hardware or as a model. Its ids are in INFs of their own (`rdcutapl.inf` for Windows 2000 to 7, `rdcutap9.inf` for 98 SE and Me, `rdcutapw.inf` for 95), which no Setup takes unasked, and in no other INF. Every id names one interface (section 3.3), never the composite device.
- The mode switches are plain class control requests (`ta_bcm_mode_read`, `ta_bcm_mode_write`, `ta_mt2_mode`). No SET_IDLE goes to these pads.
- A failed switch fails no start (section 6.1's refusal is withdrawn): the pad stays in mouse mode, its mouse reports are passed on as pointer input, and the switch is asked again as a precision touch pad's Input Mode is. The switch back runs at stop, sleep, removal with the device present and shutdown.
- Contacts are decoded whatever `TouchpadGestures` says; 0 only keeps the driver from switching the pad (and switches a bcm5974 pad back).
- The way back to the system's mouse driver: a bcm5974 pad is switched off at stop, from the feature read at start when the read at stop fails. No way back to mouse mode is known for the Magic Trackpad 2 (Linux sends none): after the driver is taken off it, the pad may send no mouse reports until it has been unplugged and plugged in again. That this restores them is not read.
- TYPE1 (WELLSPRING, WELLSPRING2): the separate button endpoint is not read (question Q2) until a descriptor shows which interface holds it; their ids are not listed while their button is dead.
- Mouse mode is read as the interface's report descriptor says, as the system's driver does: the report of its mouse collection, by ID and length. Only when no descriptor can be read are the two layouts guessed (boot layout, or report ID 2 in front), and then a touch report cut off at four to eight bytes can be taken for a mouse report.
- A Magic Trackpad 2 that stalls the switch is taken as switched, as Linux does, and is not asked again: one that stayed in mouse mode all the same is a plain pointer until it is plugged in again.
- A switch back that fails is tried three times. A pad that refuses all three stays switched until it is unplugged.

Roadmap task 8.17 (device list row U25, extending rows U6 to U8): the built-in trackpads of the Apple notebooks that `bcm5974` serves, and the Magic Trackpad 2 over USB, served through the USB touch pad path of task 8.5 and the one touch pad engine `ptp.c` (record 0002, section 5.1). The maintainers decided that task 8.5 covers these devices over USB through WDM (record 0012, section 13, item 22). This record says which devices, which interface of each, how each is started and stopped, how its reports become the engine's contact frames, which driver hosts it and what can be built before task 8.5. It uses the binding model of record 0030 unchanged where that record covers a case, and says where it needs more.

Citations `linux:` are to Linux v6.12: `drivers/input/mouse/bcm5974.c`, `drivers/hid/hid-magicmouse.c`, with `drivers/hid/hid-ids.h`, `drivers/hid/hid-apple.c` and `drivers/hid/hid-quirks.c` read for ids and interface rules only. A statement about how a Windows version behaves that this repository has not read is marked as a reading owed (section 11.3).

## 1. What this record decides

1. The devices and their ids (section 3).
2. The interface each family is served on, and its binding under record 0030 (section 4).
3. The profile rows, the decoder names and the role (section 5).
4. The start, stop and recovery programs: the bcm5974 mode switch and its restore, and the Magic Trackpad 2 mode switch (section 6).
5. The decoders and their bounds (section 7).
6. The frames the decoders give the touch pad engine: contacts, buttons, pressure and size (section 8).
7. The host driver and the dependency on task 8.5 (section 9).
8. The systems, tests, provenance, strings, questions and slices (sections 10 to 15).

## 2. What this rests on

- Record 0030: the id list grammar with `&MI_nn` ids (3.2), the reservation rule (3.4), the profile table `src/include/touch-profiles.tsv` with its `transport`, `decoder` and `start` columns (4.1), function selection of composite nodes (5.1, `tb_select`), start programs run by `tb_run` (4.4, `src/core/touch/bind/tbind.h`), and the Touch Pad role, which goes to `ptp.c` once task 8.5 has made that path in `RDCTOUCH.SYS` (section 6).
- Record 0002, section 5.1: pads on every bus are served by `ptp.c`; its contact interface is `PtpInitPad`, `PtpFrame` and `PtpTick` (`src/core/engine/nt/ptp.h`). Record 0012b plans the portable engine header that replaces it; its contact seam keeps stable contact identifiers, Y down, at most ten contacts and the buttons apart from the contacts.
- Record 0020: how a WDM HID minidriver of this repository is built and packaged (`src/wdm`, its INFs per system level, the release layout of task 8.7).
- Device list rows U6 to U8 (the generic HID touch pad paths of USBWIN 1.3) and U25 (this task). USBWIN 1.3 has no Apple trackpad code; nothing is taken from it here.

## 3. Devices and ids

### 3.1 The bcm5974 families

From `bcm5974_table` and `bcm5974_config_table` in `linux:bcm5974.c`. Each family has three product ids (ANSI, ISO and JIS keyboards); the vendor is 05ACh.

| Family (`bcm5974.c` name) | Products (ANSI, ISO, JIS) | Linux comment | Layout | Button | Trackpad endpoint | Mode switch |
|---|---|---|---|---|---|---|
| WELLSPRING | 0223, 0224, 0225 | MacbookAir1.1 | TYPE1 | Separate (endpoint 84h, 4 bytes) | 81h | Yes |
| WELLSPRING2 | 0230, 0231, 0232 | MacbookProPenryn | TYPE1 | Separate (84h) | 81h | Yes |
| WELLSPRING3 | 0236, 0237, 0238 | Macbook5,1 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING4 | 023F, 0240, 0241 | MacbookAir3,2 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING4A | 0242, 0243, 0244 | MacbookAir3,1 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING5 | 0245, 0246, 0247 | MacbookPro8 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING6A | 0249, 024A, 024B | MacbookAir4,1 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING6 | 024C, 024D, 024E | MacbookAir4,2 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING5A | 0252, 0253, 0254 | MacbookPro8,2 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING7 | 0262, 0263, 0264 | MacbookPro10,1 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING7A | 0259, 025A, 025B | MacbookPro10,2 | TYPE2 | Integrated | 81h | Yes |
| WELLSPRING8 | 0290, 0291, 0292 | MacbookAir6,2 | TYPE3 | Integrated | 83h | None (`bcm5974_wellspring_mode` returns at once for TYPE3) |
| WELLSPRING9 | 0272, 0273, 0274 | MacbookPro12,1 | TYPE4 | Integrated | 83h | Yes, the TYPE4 message |

That is 13 families and 39 ids. The T2 ids of `hid-ids.h` (`USB_DEVICE_ID_APPLE_WELLSPRINGT2_*`, 027Ah to 0280h and 0340h) are not in `bcm5974_table` and are out of scope: Linux serves no trackpad of theirs through `bcm5974.c`, and the machines are past this repository's systems.

### 3.2 Magic Trackpad 2 over USB

`magic_mice` in `linux:hid-magicmouse.c` lists `HID_USB_DEVICE(USB_VENDOR_ID_APPLE, USB_DEVICE_ID_APPLE_MAGICTRACKPAD2)`, 05AC:0265. Linux v6.12's `hid-ids.h` has no other USB product id for a Magic Trackpad; 05AC:0324 is not in it, so this record does not list it (Q4). The first Magic Trackpad (030Eh) is Bluetooth only in `magic_mice` and is out of scope with the other Bluetooth devices (row U24). The Magic Mouse ids are mice, not pads, and are not part of this task.

### 3.3 Interface numbers, and what is listed

The interface numbers come from the model lines of `AmtPtpDevice.inf` of the mac-precision-touchpad project (`github.com/imbushuo/mac-precision-touchpad`, `src/AmtPtpDeviceUniversalPkg/AmtPtpDevice.inf`, SHA-256 `d2c6dc0a889eb347a28888fa171cc457bd19c96051a4c5304c1c8cb99ed8508b`, GPL-2.0). Only the ids and numbers are taken, as facts; nothing of the file is copied and it is not tracked. None is read from a device.

| Interface | Products |
|---|---|
| `MI_01` | 0236-0238, 0245-0247, 0249-024E, 0252-0254, 0259-025B, 0262-0264, 0265 (Magic Trackpad 2) |
| `MI_02` | 0272-0274, 0290, 0291 |

Not listed: 0223-0225 and 0230-0232 (TYPE1), 023F-0244 and 0292 (that source names no interface for them). The family still decodes them for a binding made by hand.

The mode request of the TYPE2 families names interface 0 and that of TYPE4 interface 2, whatever interface the trackpad is. Whether the Windows composite parent forwards a request that names another interface than the child's is not read; where it does not, the pad stays in mouse mode.

## 4. Interfaces and binding

### 4.1 Which interface

Both families are composite USB devices; the trackpad is one HID class interface of several.

- **bcm5974.** `BCM5974_DEVICE` matches the vendor and product, interface class 3 (HID) and interface protocol 2 (mouse). The keyboard of the same device is another interface, served on Linux by `hid-apple.c` (its `apple_devices` table lists the same product ids), and `hid-quirks.c` puts every bcm5974 id in `hid_mouse_ignore_list` so that the HID layer leaves the mouse interface to `bcm5974`. The trackpad interface therefore is the one with class 3 and protocol 2.
- **Magic Trackpad 2.** `magicmouse_probe` returns before the mode switch on a USB interface whose HID device type is not `HID_TYPE_USBMOUSE`, the type the USB HID transport gives an interface with protocol 2. The trackpad interface therefore is again the one with class 3 and protocol 2; the other interfaces stay with the generic HID driver.

The interface numbers are not in the Linux sources: Linux matches by class and protocol, not by number. They are readings owed, from a configuration descriptor of each family (11.3, R1).

### 4.2 The binding

Each served id is a function id of record 0030, 3.2, qualified by revision: `USB\VID_05AC&PID_pppp&REV_rrrr&MI_nn`, with `nn` the trackpad interface of 4.1 and one line for each revision `rrrr` (bcdDevice) whose device, configuration and report descriptor dumps are recorded (R1), as record 0030, 4.1's coverage rule requires. A revisionless line, which would bind revisions nobody has read, is shipped only by a maintainer decision recorded with it (Q11). No whole-device id of these products is listed: they have more than one interface, and a whole-device binding would take the keyboard (record 0030, 5.1, second row). The reservation rule of record 0030, 3.4 then leaves the keyboard function and every other sibling to its own driver. A family's lines enter `touch-ids.txt` only when its dumps are recorded and its decoder, start program and host tests are in the build (record 0030, 4.3); until then this record lists no shipped id.

The driver checks the Linux predicate itself at start: the selected interface must be class 3, protocol 2 (`ta_match_interface`), and the trackpad endpoint of a bcm5974 family must be the family's `tp_ep`. A function that fails either is refused, so that a wrong `nn` in the list shows as a refusal and not as a pad that reads the keyboard.

### 4.3 What a function node must reach

Linux opens the trackpad endpoint, and for TYPE1 the button endpoint, by address on the whole device, and sends the bcm5974 mode switch to interface `um_req_idx` (0 for TYPE1 to TYPE3, 2 for TYPE4), which is not necessarily the trackpad interface. Under Windows a function node reaches only its own interface's pipes, through its parent. Two facts are therefore owed per system (11.3):

- **R2, the button endpoint of TYPE1.** Whether endpoint 84h of WELLSPRING and WELLSPRING2 belongs to the trackpad interface or to a sibling. If it is the trackpad interface's, the selection needs a second interrupt IN on the vendor transport (5.3). If it is a sibling's, a function node cannot read it, and the separate left button of those two families is not served (Q2).
- **R3, the mode request's interface.** Whether the composite parent (`usbccgp.sys` on 2000 to 7, the parents of 98 SE and of rdc-usb-windows) forwards a class request with recipient interface whose `wIndex` names another interface than the function's own, unchanged, or rewrites or refuses it. If it is refused or rewritten, the bcm5974 families other than WELLSPRING8 cannot be switched from a function node (Q3).

The Magic Trackpad 2's mode switch is a `SET_REPORT` to its own interface (`hid_hw_raw_request` on the trackpad's HID device), which the function node sends as any HID class request; that the parent delivers it unchanged, the status a refusing device returns and that a replay is harmless are reading R6.

## 5. Profiles

### 5.1 The rows

The profile table gets its Apple rows once their lines are in `touch-ids.txt`, in the columns of record 0030, 4.1, with the `class` column `03` (the trackpad interfaces are HID class, 4.1). A shipped Apple row serves its product's interface at every revision (`bcd` `*`), because the binding itself is bounded by the revision-qualified ids of 4.2, and covers the one class the function presents, as 4.1's coverage rule asks. The test-only rows are the other way round: one test id, 1209:000A, has one row per model family, each with its own bcdDevice range, so that the revision selects the family. The class-aware generator of record 0030 reads them:

| vid | pid | mi | bcd | class | transport | decoder | quirks | start | group | source |
|---|---|---|---|---|---|---|---|---|---|---|
| 05AC | each id of 3.1 | `nn` of R1 | * | 03 | vendor | bcm5974 | - | bcm5974 | none | `linux:bcm5974.c` `bcm5974_table` (`BCM5974_DEVICE`: class 3, protocol 2) and the descriptor of R1 |
| 05AC | 0265 | `nn` of R1 | * | 03 | vendor | magictrackpad2 | - | magictrackpad2 | none | `linux:hid-magicmouse.c` `magic_mice` (`HID_USB_DEVICE`, `HID_TYPE_USBMOUSE`) and the descriptor of R1 |
| 1209 | 000A | 01 | 0001-0001 | 03 | vendor | bcm5974-wellspring | - | bcm5974 | none | test-only QEMU usb-applepad bcm5974 model, family WELLSPRING (TYPE1) |
| 1209 | 000A | 01 | 0003-0003 | 03 | vendor | bcm5974-wellspring3 | - | bcm5974 | none | test-only QEMU usb-applepad bcm5974 model, family WELLSPRING3 (TYPE2) |
| 1209 | 000A | 01 | 0008-0008 | 03 | vendor | bcm5974-wellspring8 | - | bcm5974 | none | test-only QEMU usb-applepad bcm5974 model, family WELLSPRING8 (TYPE3) |
| 1209 | 000A | 01 | 0009-0009 | 03 | vendor | bcm5974-wellspring9 | - | bcm5974 | none | test-only QEMU usb-applepad bcm5974 model, family WELLSPRING9 (TYPE4) |
| 1209 | 000B | 01 | * | 03 | vendor | magictrackpad2 | - | magictrackpad2 | none | test-only QEMU usb-applepad Magic Trackpad 2 model |

- **Transport `vendor`.** Both interfaces are HID class, but in their multitouch modes their reports are not the reports of their report descriptors (the bcm5974 packets have no report id and are up to 526 bytes; the Magic Trackpad 2 sends report 02h, which `magicmouse_probe` registers itself with `hid_register_report`). The decoder reads the packets; no report descriptor is parsed. Record 0030's vendor rule already admits interface class 3 (`tb_select`).
- **Decoder names.** `bcm5974` takes its family from the product id, as `bcm5974_get_config` does. `bcm5974-<family>` (the family in lower case, for example `bcm5974-wellspring3`) names a family directly, for the test-only rows, whose product ids are not Apple's; the one test id 1209:000A carries a bcdDevice per family (0001, 0003, 0008, 0009), each with its row and its `test-only USB\VID_1209&PID_000A&REV_rrrr&MI_01` line, so that each model variant reaches its own family's profile. `magictrackpad2` has one layout. The generator's `DECODERS` set gains these names with the slice that adds the first row (A2, section 15); the decoder code reads them through `ta_bcm_find`.
- **Start names.** `bcm5974` is the program of 6.1, `magictrackpad2` that of 6.2.
- **The role.** A function whose profile decoder is one of these is a touch pad: its frames go to `ptp.c`, never to the touch engine. The decoder name implies the role; no column is added (Q5).

### 5.2 Read sizes

The read size is the decoder's: `tp_datalen` for the bcm5974 trackpad endpoint (header plus 16 finger blocks: 474, 478, 486 and 526 bytes for TYPE1 to TYPE4), `bt_datalen` (4) for the TYPE1 button endpoint, and, for the Magic Trackpad 2, 296 bytes: two of the largest report `magicmouse_raw_event` accepts (12 + 15 x 9 = 147 bytes) behind the two bytes of a double report (F7h). That size is an assumption: `magicmouse_probe` registers report F7h only for the first-generation trackpad and 02h for the USB Magic Trackpad 2, so whether the USB device sends double reports at all is not shown by the Linux source; the parser of 7.2 stays, bounded, and the size is settled by the transfer capture R5 (a configuration descriptor cannot show the largest transfer). The bcm5974 sizes are Linux's URB lengths; R5 records the real transfers of those families too. These are interrupt transfers of more than one packet; the read ends at the device's short packet, as the URB does on Linux.

### 5.3 What `tbind` needs that it does not have

- A second interrupt IN on the vendor transport, named by address in the profile, for TYPE1 if R2 finds endpoint 84h on the trackpad interface. `tb_select` today refuses a second IN of a kind (`TB_SEL_EXTRA_ENDPOINT`).
- An interrupt OUT on the vendor transport that the driver does not use, if R1 finds one on either trackpad interface; the `hid` transport admits one today, the `vendor` transport does not.
- The bcm5974 mode switch reads a feature, changes one byte and writes it back (6.1). `tb_run` has no step that patches an OUT from the last IN; this record runs the switch as two programs with `ta_bcm_mode_patch` between them, so `tbind` is not changed for it (Q6).

These are changes to `src/core/touch/bind` in slice A2, each with its host tests; this record's code does not edit `tbind`.

The steps are in the step format of record 0030, 4.4 (`tb_step` with its flags, replay marks, timeout and capture), with these values: the bcm5974 read required and exact, the writes required with all their bytes, the Magic Trackpad 2 switch optional; every switch step `always` (6.1 and 6.2, with Q10), a timeout of 5000 ms (the `usb_control_msg` timeout of `bcm5974_wellspring_mode`; `hid_hw_raw_request` uses the USB HID transport's default for the Magic Trackpad 2, also 5000 ms), no capture.

## 6. Start, stop and recovery

### 6.1 bcm5974

`bcm5974_wellspring_mode(dev, on)`, called with `on` true from `bcm5974_start_traffic` (at open and at resume) and with `on` false from `bcm5974_pause_traffic` (at close and at suspend, after the reads are killed), and from the error path of a start whose reads fail to start:

1. `GET_REPORT` of a feature: `bmRequestType` A1h (class, interface, in), `bRequest` 01h (`BCM5974_WELLSPRING_MODE_READ_REQUEST_ID`), `wValue` `um_req_val`, `wIndex` `um_req_idx`, `um_size` bytes; a reply of any other length fails the switch.
2. Byte `um_switch_idx` of the reply is set to `um_switch_on` or `um_switch_off`; the other bytes are written back as read.
3. `SET_REPORT` of the feature: 21h, 09h (`BCM5974_WELLSPRING_MODE_WRITE_REQUEST_ID`), the same value, index and length; a short write fails the switch.

| Message (`USBMSG_TYPEn`) | `um_size` | `um_req_val` | `um_req_idx` | `um_switch_idx` | on | off |
|---|---|---|---|---|---|---|
| TYPE1, TYPE2, TYPE3 | 8 | 0300h | 0 | 0 | 01h | 08h |
| TYPE4 | 2 | 0302h | 2 | 1 | 01h | 00h |

TYPE3 (WELLSPRING8) sends nothing. Here the read is one const `tb_step` per message (`ta_bcm_mode_read`), the write is built by `ta_bcm_mode_write` around the bytes `ta_bcm_mode_patch` makes from the reply, and each is run by `tb_run` as a required step; a failed read, a reply of the wrong length or a failed write refuses the start with the reason "mode switch failed" (a draft, section 13). Linux's 5 second timeout is the driver's control request timeout.

- **Order at start**, as `bcm5974_start_traffic`: the switch on, then the reads. If the reads cannot be started, the switch off, as its error path does.
- **Stop, suspend and removal** while the device is present: the reads are aborted first and both readers drained (TYPE1 has two, section 9), then the switch off, as `bcm5974_pause_traffic`; the switch off is a stop program of the same read and write, run by `tb_run`, which record 0030 has no name for and which runs only here. A failure of the switch off is logged and does not hold the stop. A surprise removal sends nothing.
- **Recovery** (resume, a pipe reset, a reader recovery): the switch on reruns, as `bcm5974_resume` restarts traffic. In record 0030, 4.4's terms the read and the write are marked `always`. That record's `always` covers HID class requests to the function's own interface; where R3 shows that `um_req_idx` names a sibling interface (the keyboard's), the steps still change only the trackpad's mode, which is why Linux sends them at every start, but they fall outside the categories of 4.4 and Q10 asks the maintainers to admit them as `always`. Whether such a request disturbs the sibling's own driver is part of reading R3. With option (b) of Q10 they are `whole`; record 0030, 4.4 never sends a `whole` step on a function node and does not admit a profile with a required `whole` step on a function node at all, so every family whose `um_req_idx` names a sibling (by R3) would have no function-node profile and could not be served. The integration and the shipping of those families therefore depend on Q10 (a) (slices A3 and A5).
- **The keyboard function.** `hid-apple.c` sends no mode request for these products; the keyboard keeps its own driver and is not touched by the start or the stop.

### 6.2 Magic Trackpad 2

`magicmouse_enable_multitouch` on a USB Magic Trackpad 2 sends `feature_mt_trackpad2_usb`, the two bytes 02h 01h, as a `SET_REPORT` of feature report 02h (`hid_hw_raw_request` with `HID_FEATURE_REPORT`, `HID_REQ_SET_REPORT`): 21h, 09h, `wValue` 0302h, `wIndex` the trackpad interface, 2 bytes. `ta_mt2_program` builds the step for an interface number. `magicmouse_probe` accepts `-EIO` from it, because some devices answer the switch with an invalid report id and switch anyway, and fails the probe on any other negative return. Here:

1. The step is optional for `tb_run`, so that the program goes on, and the host judges its status with `ta_mt2_mode_verdict` from the status its `log` callback received: success is accepted; a stall (`TB_IO_STALL`) is tolerated, as the device's refusal answer; a timeout, a transfer error, a short write or a disconnect refuses the start with "mode switch failed", as the probe fails on Linux. That a stall is the wire form of the answer Linux sees as `-EIO` is an assumption, read on a real device (R6); if R6 shows another status, the verdict follows it.
2. After an accepted or tolerated switch, the host reads, and the decoder counts the reports that are not touch reports (`foreign`). When no touch report has come and `TA_MT2_CONFIRM_REPORTS` (8) other reports have (`ta_mt2_unconfirmed`), the device stayed in mouse mode: the host sends the switch once more, and when the count is reached again it refuses with "trackpad mode not confirmed" and ends as release 1's reader failure. The pointer is then not served by this function; the mouse-mode reports are not translated, because the presented descriptor is the translate descriptor and the device's own mouse descriptor is not passed through (record 0030, 6.1 passes through collections beside a served one, not a device left in another mode). A device that sends nothing at all is not refused: it is an idle pad.

- **Stop.** Linux sends no switch back at removal (`magicmouse_remove` stops the hardware only), and none is sent here.
- **Recovery.** Linux sends the switch once, at probe. Here it reruns on recovery (marked `always`: a HID class request to the function's own interface, record 0030, 4.4), because a device that lost power during a suspend starts again in mouse mode, and the confirmation of item 2 starts again. Whether a resumed device keeps its mode (R4) and whether the replay is harmless on a device already switched (R6) are readings owed.
- The battery report and the report descriptor fixup of `magicmouse_report_fixup` concern the Linux HID battery path and the generic descriptor; neither is used here.

## 7. The decoders

`src/core/touch/apple/tapple.c` and `tapple.h`, ported from the two Linux files (section 12), bytes in, frames out: no allocation, no C library, no floating point, no 64-bit arithmetic, C89.

### 7.1 bcm5974 layouts

From the `HEADER_`, `BUTTON_`, `FSIZE_` and `DELTA_` macros and `struct tp_finger` (fourteen little-endian 16-bit fields: origin, abs_x, abs_y, rel_x, rel_y, tool_major, tool_minor, orientation, touch_major, touch_minor, two unused, pressure, multi):

| Layout | Header bytes | Button byte | Finger block | Delta | Read size |
|---|---|---|---|---|---|
| TYPE1 | 26 | none (separate endpoint) | 28 | 0 | 474 |
| TYPE2 | 30 | 15 | 28 | 0 | 478 |
| TYPE3 | 38 | 23 | 28 | 0 | 486 |
| TYPE4 | 46 | 31 | 30 | 2 | 526 |

`report_tp_state`: a packet of exactly 2 bytes is the control response and is ignored (`bcm5974_irq_trackpad`); a packet shorter than the header, or whose length past the header is not a whole number of finger blocks, is dropped. Finger `i` starts at header + delta + i x block. A finger whose `touch_major` is 0 is skipped. X is `abs_x`, Y is `y.min + y.max - abs_y` (Y down), each read with `raw2int` (a signed 16-bit little-endian value). The integrated button is the byte at the button offset, nonzero pressed, read when the family has `HAS_INTEGRATED_BUTTON`. TYPE1's button comes from the 4-byte button endpoint packet, byte 1 (`report_bt_state`); a packet of another length is dropped.

Bounds not in the Linux driver, whose URB buffer is `tp_datalen` long: a read longer than `tp_datalen` is dropped as malformed; contacts beyond the engine's ten are counted as lost.

**Contact identifiers.** The bcm5974 packets carry no finger identifier; Linux assigns slots with `input_mt_assign_slots` (with `INPUT_MT_TRACK` and no distance limit), which is in `drivers/input/input-mt.c`, not a file of this task, and which solves the assignment over the whole frame. The decoder keeps the engine's contract (stable identifiers) with its own tracker, written here: the contacts of a frame are assigned to the previous frame's so that the sum of the pair costs is least, over the whole frame at once (the Hungarian method, at most ten by ten), and a contact left over gets a new identifier. The cost is the exact squared distance of the positions the decoder gives, with no clamp or scale: two positions differ by less than 2^17 on each axis, so a cost is below 2^35, and the costs, their sums and the assignment's potentials are exact 64-bit values made of two 32-bit halves. Their order therefore holds over the whole accepted range, including positions past the family's declared range (two still contacts beyond the same limit keep their identifiers). A pair-by-pair nearest match is not enough: two fingers 100 units apart that both move 60 units the same way would trade identifiers. Nor is the sum of the axis distances: two fingers at 0 and 100 moving to 120 and 220 cost 240 kept and 240 swapped, a tie, where the squared cost is 28800 kept and 48800 swapped. It is not a port of `input_mt_assign_slots`; its host tests hold the identifiers of fingers moving together (with the tie above and a long move from -1000 and 0 to 3000 and 4000), opposite corners of the range, contacts past the range, two still contacts beyond the same limit listed the other way, the extremes of `raw2int`, a reordered frame, a lift and an arrival, and run with a 32-bit `long` as the driver targets have it.

### 7.2 Magic Trackpad 2 layout

`magicmouse_raw_event`, case `TRACKPAD2_USB_REPORT_ID` (02h): at least 12 bytes, a whole number of 9-byte touch blocks after the 12-byte prefix, at most 15 blocks; `clicks` is byte 1, its bit 0 the button. `magicmouse_emit_touch`, the `USB_DEVICE_ID_APPLE_MAGICTRACKPAD2` branch, per block `t`:

- identifier `t[8] & 0Fh`; X the signed 13-bit value `t[0] | (t[1] & 1Fh) << 8`; Y the negated signed 13-bit value `(t[1] >> 5) | t[2] << 3 | (t[3] & 03h) << 11`;
- size `t[6]`, touch major `t[4]`, minor `t[5]` (each reported shifted left by 2), pressure `t[7]` (0 to 253), orientation `(t[8] >> 5) - 4` (reported negated);
- down when `t[3] & C0h` is 80h; a block that is not down is not a contact of the frame.

`DOUBLE_REPORT_ID` (F7h): byte 1 is the length of the first report, which starts at byte 2; the second follows it. Linux reads them with no bound check; here a first length past the read drops the read, and a nested F7h is dropped. Other report ids (mouse mode, battery) are counted and dropped. Two blocks with the same identifier in one report keep the first. Linux's bit arithmetic shifts into the sign bit of an `int`; the port builds the same values with masks and an explicit sign extension.

### 7.3 Ranges

| Family | X | Y | Resolution (units per mm) |
|---|---|---|---|
| bcm5974 | `x.min` to `x.max` of the family (for example -4824 to 5342) | `y.min` to `y.max` | Not given by `bcm5974.c` |
| Magic Trackpad 2 | -3678 to 3934 (`TRACKPAD2_MIN_X`, `TRACKPAD2_MAX_X`) | -2478 to 2587 | 47 by 44, the integer values `input_abs_set_res` receives from `TRACKPAD2_RES_X` and `TRACKPAD2_RES_Y` (dimensions 160.00 by 114.90 mm) |

### 7.4 Counters

The decoder state counts frames, dropped reads (malformed, wrong report id, mouse-mode reports), ignored control responses and lost contacts. The host shows them in the device report block of the profile (record 0030, 5.3); they are not settings.

## 8. Frames to the touch pad engine

The engine's contact is `PTP_TOUCH` (`Id`, `X`, `Y`: an unsigned and two signed 32-bit values), with the buttons apart (`PtpFrame(S, T, N, Buttons)`). The decoders write `struct ta_touch` (`id`, `x`, `y`: `tw_u32`, `tw_s32`, `tw_s32`), the same fields in the same order, and the host copies them into `PTP_TOUCH`, so that the core files need no engine or platform header; when record 0012b's portable `ptp.h` lands, the host passes them to its contact type the same way.

- **Initialisation.** `PtpInitPad(S, MinX, MaxX, MinY, MaxY, Flags, Out, Ctx)` with the ranges of 7.3 (`ta_range`). Flags: `PTP_PAD_CLICKPAD` for a bcm5974 family with `HAS_INTEGRATED_BUTTON` (`INPUT_PROP_BUTTONPAD` in `setup_events_to_report`) and for the Magic Trackpad 2 (`INPUT_PROP_BUTTONPAD` in `magicmouse_setup_input`); none for TYPE1, whose button is separate. Neither family is semi-mt or one-finger. Where 7.3 gives a resolution, `PtpPadResolution(S, 47, 44)` gives the engine the physical size.
- **Frames.** One frame per decoded report: the down contacts (at most ten), Y down, stable identifiers; an empty frame on lift. Buttons: bit 0, the one physical button (the ClickPad's press, TYPE1's separate button). The engine's ClickPad rules (bottom right corner right, two fingers right) apply, as for every ClickPad.
- **Pressure and size.** The engine takes neither. Each frame keeps them beside the contacts (`struct ta_size`: touch major and minor, tool major and minor, orientation, pressure as Linux reports them) and the frame-wide pressure and width of `report_synaptics_data` for bcm5974; the host keeps them for the device report and the status program's pad row. A later palm rule in the engine (none is planned by this record) would read them from there.
- **Timing.** The host calls `PtpTick` while `PtpBusy`, as for every pad.
- **The Magic Trackpad 2's emulated scroll wheel and three buttons** in `magicmouse_emit_touch` and `magicmouse_emit_buttons` are for the Magic Mouse and the first trackpad only; Linux does not use them for the Magic Trackpad 2, and the engine's own scrolling applies.

## 9. The host driver and task 8.5

**Recommended host: `RDCTOUCH.SYS`, through its profile table, with the touch pad role of record 0030, section 6**, once task 8.5 has made that role: the function is bound by its `&MI_nn` id, `tb_select` selects it, `tb_run` runs the start program, the reader gives each read to the decoder, and the decoder's frames go to `ptp.c` instead of the touch engine. The presented descriptor is the translate descriptor of record 0002, 5.3 (report 3, the relative mouse with wheel and pan). No new image, INF section or service: the Apple ids are list lines and table rows, as record 0030, 3.5 has it. The alternative, a separate USB touch pad minidriver of task 8.5, carries the same decoders and programs; which host task 8.5 chooses is its record's decision (Q1).

**Serialization.** The decoder state of a function is used by one caller at a time, as the engine's state is (`PtpFrame`: never concurrently for one state). TYPE1 has two readers, the trackpad endpoint and the button endpoint, which share the state (the button packet republishes the last contacts with the new button): the host decodes and delivers frames from both under one serialization (one lock, or both completions queued to one deferred routine), so that a button frame never carries stale contacts and never undoes a newer button edge. Before a reset of the state, a stop, the switch off or a recovery, both readers are cancelled and drained.

**What depends on task 8.5.** The touch pad role in the host driver (the `ptp.c` link in a WDM image, the pad settings read there, the report 3 path, the pad status row), and with it every guest reading. Record 0012's slice S5 (task 8.35) shares the HID walker and engine with the USB pads; these decoders do not use the HID walker.

**What is built before task 8.5.** The decoders, the start, stop and patch data, and their host tests (slice A1, this record's code); none is linked into a release image until the host slice. They are new `src/core` files that no release image links, as record 0030, section 9 allows.

## 10. Systems

A cell names a route this record plans; it is claimed only when its reading is recorded.

| System | Route | Readings owed |
|---|---|---|
| Windows 2000, XP, XP x64, Server 2003, Vista, 7 (x86 and x64 where they exist) | `RDCTOUCH.SYS` on the trackpad function node of `usbccgp.sys` (on 2000, the system's composite parent) | R1 to R7; on 7 also whether Apple's own Boot Camp driver is installed and what Setup does then (Q7) |
| 98 SE | `RDCTOUCH.SYS` under record 0002, section 25's qualification, on the function node the 98 SE composite parent makes | R3, R4 and R6 there; no `9x` line while 98 first edition and Me are not claimed (section 10) |
| 98 first edition, Me | Not claimed, as record 0030, section 10 | None planned |
| 95 hosted, NT 3.1 to 4.0 hosted | Over rdc-usb-windows: its per-function nodes (record 0030, C6) and its class control requests (C7, with the interface-recipient request of R3) | C6, C7, R3 and R6 on that side |
| DOS, Windows 1.x to 3.x | Waits on rdc-usb-dos (task 8.5) | |

**Package gate.** A binding is per package, not per system, while a reservation is not: record 0030, 3.4 reserves every shipped id for `RDCTOUCH.SYS` on every installer, whatever its tags. An Apple id shipped for one package level only is therefore still reserved where that level's package does not bind it: on the hosted systems, rdc-usb-windows's installers would leave the trackpad function, which works there as a HID mouse in its power-on mode, with no driver of theirs. This record keeps record 0030's rule and draws the consequence: an Apple id is shipped only when it is qualified for every package level whose installers would otherwise serve that function, which today means `nt5` and `hosted` together (98 SE is not affected: there the reservation is the INF ranking, and an id absent from `RDCTCH9X.INF` leaves the system's HID mouse driver its compatible match); the A5 check rejects an Apple line tagged `nt5` without `hosted`. Whether the reservation should instead follow the tags is Q12. The binding: `RDCTOUCH.INF` installs on 2000 to 7 and `RDCTCH9X.INF` on 98 and Me, and an untagged line of `touch-ids.txt` is bound by both (record 0030, 3.3). An Apple id therefore enters a package only when its readings (R3, R6 and the pad behaviour) pass on every system that package installs on and the parents those systems use; one system failing keeps the id out of the whole package. The lines carry explicit package tags, so that an id qualified for one package is not bound by the other: record 0030, 3.3 lets a package level that needs its own subset add its own tag, and this record asks for two that restrict a line to the packages named (`nt5` for `RDCTOUCH.INF`, `9x` for `RDCTCH9X.INF`, beside `hosted`), with `check_ids.py` applying them (Q9). Until then no Apple line is shipped. 98 first edition and Me are not claimed (the row above), so a `9x` line cannot be qualified before record 0002 qualifies those systems or `RDCTCH9X.INF` is split by edition; until then Apple ids are `nt5` and `hosted` only.

**The systems each package gate needs.** The readings of 11.3 marked "every system of the package" run on each of these; an emulator reading is recorded as one, and a reading not recorded keeps the id out of that package:

| Package (tag) | Systems | Parent of the function node |
|---|---|---|
| `RDCTOUCH.INF` (`nt5`) | 2000; XP; XP x64; Server 2003 (x86 and x64); Vista (x86 and x64); 7 (x86 and x64) | The composite parent of 2000; `usbccgp.sys` on the others |
| `RDCTCH9X.INF` (`9x`) | 98 SE; 98 first edition and Me once claimed | The 98 SE composite parent |
| Hosted (`hosted`) | 95 at the levels rdc-usb-windows hosts; NT 3.1, 3.5, 3.51 and 4.0 | rdc-usb-windows (C6, C7) |

The bcm5974 machines are Apple notebooks of the years these systems ran on through Boot Camp (2000 to 7); the Magic Trackpad 2 is an external device for any PC with USB. No maintainer device of either family is recorded; real-device readings are owed and are named in the slice that adds a shipped id.

## 11. Tests

### 11.1 Host tests (slice A1)

`src/core/touch/apple/test/tatest.c` with `build.sh`, built with `gcc -std=c89 -pedantic -Wall -Wextra -Werror`, run with and without the address and undefined behaviour sanitizers where present:

- the configuration table against the Linux values (ids, endpoints, layout sizes, messages, ranges) and the family lookup by product id and by decoder name;
- per layout TYPE1 to TYPE4, synthetic packets with one, two and three fingers, negative coordinates (`raw2int`), a finger with `touch_major` 0 skipped, the integrated button, the TYPE1 button endpoint, the lift, the 2-byte control response, the synaptics pressure and width;
- identifier tracking: a moving finger keeps its identifier, two fingers moving together keep theirs, a reordered frame, a lifted finger's identifier is not reused by the next arrival, fingers arrive and leave;
- Magic Trackpad 2 reports: one, two and three contacts, X and Y signs and extremes, pressure, the button, contacts not down, duplicate identifiers, the double report, a nested double report, mouse-mode and other report ids;
- malformed and truncated reads of every layout (shorter than the header, a partial finger block, longer than the read size, a double report whose length passes the read);
- the mode programs run through `tb_run` against a scripted device: the read, patch and write values of each message against the Linux values, the on and off bytes, TYPE3's empty program, a short reply refused, a short write refused, the Magic Trackpad 2 step, the verdict on success, stall, short write, timeout and a failed run, and the confirmation after a stall (touch reports follow, or the device stays in mouse mode);
- planted faults (sed-altered copies that must build and fail a named check).

### 11.2 QEMU models (slice A4)

One new model file `qemu-models/hw/usb/dev-applepad.c` (QEMU device code, GPL-2.0-only beside the existing touch models), with two pid.codes test ids. 1209:000B has one test-only line of `touch-ids.txt` and one test-only row of the profile table; 1209:000A has one revision-qualified test-only line (`&REV_0001`, `&REV_0003`, `&REV_0008`, `&REV_0009`, each with `&MI_01`) and one row per family (5.1). All are in place before the guest batch:

- **1209:000A**, a composite of a boot keyboard (interface 0), a bcm5974 trackpad (interface 1, class 3, protocol 2) and, for TYPE4, a third HID interface (interface 2, class 3, a vendor collection), whose family is a property (default WELLSPRING3; WELLSPRING, WELLSPRING8 and WELLSPRING9 as further values; the model's bcdDevice follows the family, 0001, 0003, 0008 or 0009, so that the profile rows of 5.1 select the family's settings, and its trackpad endpoint is the family's `tp_ep`, 81h or 83h; WELLSPRING with its button endpoint on interface 1 or, by a second property, on its own interface, the two cases of R2). The TYPE1 and TYPE2 families start in HID mouse mode with a boot mouse report descriptor, answer the mode read and write of 6.1 only on `wIndex` 0, and send the family's packets after the switch on and mouse reports after the switch off; TYPE4 does the same on `wIndex` 2; TYPE3 sends its packets from the start, as Linux sends it no switch (whether a real WELLSPRING8 does is reading R7). A request on another `wIndex` is stalled and logged. The model logs every mode request with its `wIndex`, its direction and the byte written, so that R3 sees index 0 (TYPE1, TYPE2) and index 2 (TYPE4), each with the switch on at start and recovery and the switch off at stop. Every guest run first checks, in the device report's profile block (record 0030, 5.3), that the selected row is the variant's family (its decoder name and revision); a run whose block names another family is void.
- **1209:000B**, a Magic Trackpad 2 model: a composite with the trackpad on interface 1 (class 3, protocol 2) and a vendor HID interface beside it; it sends mouse reports until it receives the feature report 02h 01h, then report 02h touch reports. Properties: answer the switch with a stall and switch anyway; answer with a stall and stay in mouse mode; time out; and send double reports (F7h). The first two hold the verdict and the confirmation of 6.2 in a guest; the last exercises the bounded parser only and is no evidence that the device sends them (R5).

### 11.3 Readings

| Reading | Systems | Expected observation |
|---|---|---|
| R1. Descriptor dumps | Real devices of each family and revision the list will ship, on any system | The device, configuration and report descriptors: bcdDevice (the `&REV_` of 4.2), the interface numbers, classes, protocols and endpoints of 4.1, the trackpad interface's report descriptor; recorded in `docs/testing/` with the device |
| R5. Transfer capture | The same devices, with a USB trace or the driver's logged read lengths, in touch mode with ten fingers and a button press | The largest transfer of each endpoint (the read sizes of 5.2), and whether a USB Magic Trackpad 2 sends double reports (F7h) |
| R6. Magic Trackpad 2 switch from a function node | Every system of the package (section 10); hosted under C6 and C7 | The `SET_REPORT` reaches the device through the parent, unchanged; the status a real device returns when it refuses (the `-EIO` case of 6.2); that a replay of the switch on a switched device leaves it in touch mode |
| R7. WELLSPRING8 at power-on | A real WELLSPRING8 | That it sends touch packets with no mode switch, as Linux's TYPE3 rule implies |
| R2. TYPE1 button endpoint | A WELLSPRING or WELLSPRING2 descriptor | Which interface holds endpoint 84h |
| R3. Interface-recipient request to a sibling | Every system of the package (section 10); hosted under C7 | The model's log, from interface 1's function node, of the switch on at start and at recovery and the switch off at stop, with `wIndex` 0 (TYPE1, TYPE2) and with `wIndex` 2 (TYPE4): forwarded unchanged, rewritten or refused; the sibling functions still work under their own drivers |
| R4. Magic Trackpad 2 after resume | Every system of the package that suspends USB devices (section 10) | Whether the model, and a real device, keep touch mode across a suspend: one run with the replay of the switch withheld (a test build or setting of the rig, not a shipped setting) and the reports traced from the first read after resume, and one run with the replay, so that a kept mode and a successful replay are told apart |
| Pad behaviour | Every system of the package (section 10) | Pointer motion, tap, two-finger scroll, ClickPad press and right corner, the keyboard function under its own driver; the switch off logged at stop and at a removal with the device present |

The readings run in one batch after task 8.5's host path exists and the host tests and reviews pass. A route of section 10 with no reading recorded is not claimed in `docs/using/` or the README.

## 12. Provenance

- `src/core/touch/apple/tapple.c` and `tapple.h` are ported from `linux:bcm5974.c` (`bcm5974_config_table` with its macros and `struct tp_finger`, `bcm5974_get_config`, `raw2int`, `report_bt_state`, `report_tp_state`, `report_finger_data`, `report_synaptics_data`, `bcm5974_wellspring_mode`, the order of `bcm5974_start_traffic` and `bcm5974_pause_traffic`) and `linux:hid-magicmouse.c` (the `TRACKPAD2_*` constants, `magicmouse_raw_event` for report ids 02h and F7h, `magicmouse_emit_touch` for the Magic Trackpad 2, the USB bytes of `magicmouse_enable_multitouch`). They keep the copyright notices of both files, say GPL-2.0-only as record 0030, section 12 has the files ported from Linux (the upstream files say GPL-2.0-or-later), name the Linux files and functions, and in the commit that adds them to a release image carry a `NOTICE.md` row, a `docs/legal-provenance.md` entry and a `docs/provenance/source-files.tsv` row with the Linux paths and the SHA-256 of each Linux file. The contact tracker in `tapple.c` is written here and says so where it is.
- `hid-ids.h`, `hid-apple.c` and `hid-quirks.c` are read for ids and interface rules only; no code is taken from them.
- The host tests and their build script are written here from the formats, GPL-2.0-or-later, and copy no Linux code.
- The QEMU model is new QEMU device code, GPL-2.0-only, with its rows when it lands.
- No USBWIN 1.3 or TOUCHWIN 1.0 file is used. No Apple driver, package or document is used or tracked.

## 13. Strings

No new Device Manager string: the binding shows the existing name of `RDCTOUCH.SYS`. The refusal and log texts "mode switch failed", "mode switch back failed", "not the trackpad interface" and "trackpad mode not confirmed" (6.2) appear in the device report and logs; they are drafts until the maintainers approve them, collected in the lane's draft list with the host slice. Setup's component text for the Apple ids, if task 8.5 gives touch pads one, is drafted with that slice.

## 14. Questions for the maintainers

- **Q1. Host driver.** (a) Recommended: `RDCTOUCH.SYS` with the touch pad role of record 0030, section 6, through its profile table, as section 9 says. (b) A separate USB touch pad minidriver of task 8.5 carrying these decoders. Task 8.5's record makes the final choice; this record's code serves either.
- **Q2. TYPE1's separate button, if R2 finds it on a sibling interface.** (a) Recommended: serve WELLSPRING and WELLSPRING2 without the physical button (taps and the engine's tap-to-click still work), and say so in `docs/using/`. (b) Do not list those six ids.
- **Q3. The mode request, if R3 finds that a parent refuses or rewrites it.** (a) Recommended: list only the families whose readings pass on every system of a package, under the package gate of section 10 (WELLSPRING8 needs no switch). (b) Bind the whole device and pass the keyboard through, which record 0030, 5.1 refuses today and would need its own record.
- **Q4. Magic Trackpad 2 ids.** (a) Recommended: 05AC:0265 only, as Linux v6.12 lists. (b) Add a later id (such as 05AC:0324) when a Linux version this repository references lists it with its layout.
- **Q5. Role in the profile table.** (a) Recommended: the decoder name implies the touch pad role; no new column. (b) A `role` column in `touch-profiles.tsv`.
- **Q6. The read, patch and write of the bcm5974 switch.** (a) Recommended: two `tb_run` programs with `ta_bcm_mode_patch` between, as section 6.1; `tbind` unchanged. (b) A patch step kind in `tb_run`, so that the switch is one program.
- **Q7. Windows 7 with Apple's own driver installed.** (a) Recommended: Setup does not offer the binding on a node that Apple's driver serves, and says why; the user may bind it by hand. (b) Offer it as on any other node.
- **Q8. Record number.** This record takes 0032 so that it does not collide with records drafted on other branches; it keeps its number when it merges.
- **Q9. Package tags that restrict a line (section 10).** (a) Recommended: record 0030, 3.3 gains the tags `nt5` and `9x`; a line carrying either is bound only by the packages it names (and by the hosted packages when it also carries `hosted`), and an untagged line keeps today's meaning. (b) Decorated Models sections per system level in `RDCTOUCH.INF`, as record 0020 does for Windows 2000, with the gate per system instead of per package.
- **Q10. Replay of the bcm5974 switch to a sibling interface (section 6.1).** (a) Recommended: admit interface-recipient class requests that change only the served function's mode as `always`, named per profile, so the switch reruns after a resume on a function node. (b) Mark them `whole`: record 0030, 4.4 then admits no function-node profile for those families, so they are not served. Slices A3 and A5 of those families wait for this answer.
- **Q11. Revisionless Apple ids.** (a) Recommended: ship only revision-qualified ids (`&REV_rrrr`) of the revisions whose dumps are recorded, accepting that a Magic Trackpad 2 whose firmware update changes its bcdDevice stops binding until its revision is read and listed. (b) A maintainer decision per family to ship it revisionless, recorded with its line.
- **Q12. Reservation and package tags (section 10).** Record 0030, 3.4 reserves a shipped id on every installer whatever its tags. (a) Recommended: keep that rule; an Apple id ships only when qualified for both `nt5` and `hosted`, so that no hosted system loses the HID mouse binding of the trackpad function. (b) Ask record 0030 for a package-scoped reservation (a tagged id reserved only by the installers of the packages that bind it), with an id fixture in which an id qualified only for `nt5` leaves the hosted binding available.

## 15. Slices

| Slice | Content | Depends on |
|---|---|---|
| A1 | `src/core/touch/apple`: the decoders, the mode data and the host tests | Nothing |
| A2 | `tbind`: the vendor transport's second interrupt IN (if R2) and unused interrupt OUT (if R1); the generator's decoder names; the Apple steps in the extended step format (5.3); the test-only rows and lines of 1209:000A and 1209:000B | A1, record 0030 S1 with the class-aware profile schema and the extended step format of its 4.1 and 4.4 |
| A3 | The host: the decoders and programs in the touch pad role of the host task 8.5 chooses, the stop and removal order of 6.1, the counters in the device report | Task 8.5's host path, A2; Q10 (a) for the families whose switch names a sibling interface |
| A4 | The QEMU model of 11.2 | A1 |
| A5 | The readings of 11.3; the package tags of Q9 and the check of Q12 (a); the shipped lines and rows of the families whose readings pass under the package gate of section 10; the INF and Setup lines with task 8.5's packaging | A3, A4, Q9, Q10, Q11, Q12, real devices for R1, R2, R5, R6 and R7 |
