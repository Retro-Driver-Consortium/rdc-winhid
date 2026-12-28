<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0030: USB touch and pen binding framework (roadmap task 8.16)

Status: Accepted. The maintainers took section 9, items 1 to 3, into release 1 (the id list grammar and tags, and the Setup cleanup prefix taken from the bound id); the questions of section 14 stay open.

Roadmap task 8.16 (device list rows U9 to U13, U19 to U21, U26 and U27). The task stays in release 2. The maintainers asked for its design to be set now, so that the binding and ownership model of the release 1 touch code does not have to be reworked later. This record says what the framework is, what release 1 must already hold for it (section 9), and what lands in release 2. It extends record 0002 (sections 5.2, 6, 7, 22 and 25) and record 0015; where it and those records differ, this record says so.

Citations `touchwin:` are to the TOUCHWIN 1.0 reference tree (record 0002). Citations `linux:` are to the Linux v6.12 files the roadmap names: `drivers/input/touchscreen/usbtouchscreen.c`, `drivers/hid/hid-multitouch.c`, `drivers/hid/wacom_wac.c`, `drivers/hid/wacom_wac.h`, `drivers/hid/wacom_sys.c`, `drivers/hid/wacom.h`, `drivers/hid/hid-input.c`, `drivers/hid/hid-core.c`, with `drivers/hid/hid-ids.h` and `drivers/hid/hid-quirks.c` for the ids they use. Code is taken from those sources under the rules of `docs/legal-provenance.md` (section 12). A statement about how a Windows version behaves that this repository has not read is marked as a reading owed (section 11.2).

## 1. What this record decides

1. The terms: a binding, a function, a profile, a role and a group (section 2).
2. Where bindings come from, what reserving an id means for the other installers, and that no binding is class-wide (section 3).
3. The profile table: one table in `src/core`, keyed by USB identity, that tells `RDCTOUCH.SYS` how to serve a bound function (section 4).
4. Function selection: whole single-interface devices as today, and functions of composite devices (section 5).
5. Roles: what each top-level collection of a function goes to, and the pass-through of collections that are not touch (section 6).
6. Groups: a pen and a touch function of one device that arbitrate (section 7).
7. Vendor packet panels (non-HID formats) and Wacom vendor modes: their transport, decoders, start programs and presentation (section 8).
8. What release 1 must hold now: the id list grammar, the per-package subsets and the scope of Setup's collection cleanup (section 9).
9. The per-system matrix, tests, provenance, strings, questions, slices and the contracts owed by other repositories (sections 10 to 16).

## 2. Terms

- **Binding.** The choice Windows makes of the driver for a device node: an INF Models line (98 and later) or a hosted-driver key (95, NT 3.1 to 4.0) that names a hardware id. A binding decides only that `RDCTOUCH.SYS` is loaded for that node.
- **Function.** What one device node presents: the whole device when it has one interface, or one function of a composite device when the parent driver makes a child node whose hardware ids end in `&MI_nn`.
- **Profile.** What `RDCTOUCH.SYS` does with a bound function: its transport (HID or vendor packets), its decoder, its quirks, its start program and its group policy. The driver chooses the profile from the function's USB identity (section 4), never from the INF.
- **Role.** The consumer of one top-level collection of a function: the touch engine, the touch pad engine, pass-through, or dropped (section 6).
- **Group.** Two functions of one physical device whose roles arbitrate across functions, such as the pen interface and the touch interface of one tablet (section 7).

## 3. Bindings

### 3.1 Sources of a binding

| Source | Systems | What it binds | State |
|---|---|---|---|
| B1. The shipped id list, `src/include/touch-ids.txt` | Each package, for its subset of the list (3.3) | Exact hardware ids of the forms of 3.2: a whole device `USB\VID_vvvv&PID_pppp[&REV_rrrr]`, or a function `USB\VID_vvvv&PID_pppp[&REV_rrrr]&MI_nn` | Release 1 holds two whole-device ids. Release 2 adds the ids of the profile table (section 4.3) |
| B2. A binding the user confirms for an unlisted model | 2000 to 7 and 98 SE (Q1); the hosted routes are not offered B2 by this record | The exact hardware id of one unlisted HID function whose descriptor has a Touch Screen or Pen application collection | Question Q1 (section 14) |

No binding is class-wide. The INFs never match `USB\Class_03`, a subclass or a protocol, and the hosted keys never name a class id. A class match would take over keyboards, mice and devices Windows serves better (`AGENTS.md`, "Do not take over a device Windows serves better"), and a HID minidriver that refuses a device after binding leaves the device with no driver, because it cannot hand it back to `hidusb.sys`. USBWIN 1.3's hook served any digitizer by its descriptor (device list row U12, "The hook contains no VID:PID allowlist"); B2 is how this record proposes to keep that floor without a class match, and Q1 asks the maintainers to decide it.

### 3.2 The id list grammar

`touch-ids.txt` stays the one list from which the INFs, the hosted keys and the reservations of the other installers are made (record 0002, F3 and C5). Its grammar becomes:

- an empty line, or a comment line, beginning `#`;
- a shipped id line: `USB\VID_vvvv&PID_pppp`, optionally followed by `&REV_rrrr`, then optionally by `&MI_nn` (the forms of the USB hardware ids Windows gives whole devices and functions), with `vvvv`, `pppp` and `rrrr` four hexadecimal digits and `nn` two, optionally followed by one space and a comma-separated list of package tags (3.3);
- a test-only line: `test-only ` followed by a shipped id line.

Ids compare without regard to case. A `&REV_rrrr` id binds and reserves only that revision of the model; an id without it binds every revision. A whole-device id of a device whose configuration has more than one interface is not listed (5.1). The list carries no profile or quirk column: the consumers in the other repositories read ids and tags and nothing else, and profiles live in the table of section 4.

### 3.3 Packages and their subsets

Each package binds only the ids qualified for it. The tags are:

| Tag | Package | Release 1 ids |
|---|---|---|
| (none) | `RDCTOUCH.INF` (2000 to 7) and `RDCTCH9X.INF` (98 and Me): every shipped id | 04F3:2D4A, 0430:056A |
| `hosted` | `RDCTOUCW.INF` (hosted 95) and the hosted-driver keys WinHID Setup writes on NT 3.1 to 4.0 (record 0011, section 7.6.9) | 0430:056A |

Release 1 keeps the hosted subset it has (the CF-F3 alone, the set `check_ids.py` holds today as `HOSTED_95_IDS`); the tag moves that set from the check script into the list, where the other repositories can read it. An id gains the `hosted` tag when its hosted reading is recorded. A later package level that needs its own subset adds its own tag in the same way.

### 3.4 What reserving an id means

Every shipped id is reserved for `RDCTOUCH.SYS`, whatever its tags. For the other installers (F3 and C5), reserved means: a device node any of whose hardware ids equals a reserved id is never offered, bound, or re-bound by them, through an exact, a compatible or a class match, when they stage, install or reapply bindings. A function node of a composite device has its own `&MI_nn` hardware ids; reserving `&MI_01` therefore leaves `&MI_00` of the same device to its own driver, and a whole-device id reserves no function node. On 98 and later the system's own HID INF matches by compatible id, which ranks below the exact hardware id of `RDCTOUCH.INF` and `RDCTCH9X.INF`; that ranking is the reservation there and is read in the guest batch (11.2). The check of 11.3 tests that a reservation leaves sibling functions available in the INF and id fixtures.

### 3.5 The INFs

The INFs list their package's ids (3.3) in their Models sections, as today, with `&MI_nn` ids written as they are. They keep one install section per system level and no per-profile section: the profile is the driver's choice (section 4), so a new panel is a list line and a table row, not a new INF section. The automatic native policy (`TouchNativeAuto`, record 0002, section 6.2) is unchanged.

## 4. Profiles

### 4.1 The table

The profile table is `src/include/touch-profiles.tsv`, a tab-separated text file with one row per USB identity. `src/core/touch/bind/gen_tbprof.py` turns it into `src/core/touch/bind/tbprof.inc`, which the lookup in `src/core/touch/bind/tbind.c` reads. Columns:

| Column | Holds |
|---|---|
| `vid`, `pid` | The device ids |
| `mi` | `whole` (the whole-device node only), `any` (the whole-device node or any function node), or an interface number `00` to `FF` (that function node only) |
| `bcd` | An inclusive bcdDevice range, or `*` |
| `class` | The interface class the row serves (two hexadecimal digits, `03` for HID), or `*` |
| `transport` | `hid` (a HID class interface with a report descriptor) or `vendor` (an interface whose reports are not HID reports, section 8) |
| `decoder` | `hid` (the `twhid.c` parser), or a decoder name of section 8.2 or 8.4 |
| `quirks` | Names of quirk flags (section 4.2), comma-separated, or `-` |
| `start` | The start program name (section 4.4), or `-` for the default of the transport |
| `group` | `none`, or `pen-touch:<tag>` (section 7) |
| `source` | Where the row comes from: the `linux:` file and table entry, a record, or an issue; test rows begin `test-only` |

Rows for one VID and PID must not overlap: two rows whose `mi` scopes intersect (`any` intersects every scope; `whole` and a number do not intersect), whose `class` values intersect (`*` intersects every class) and whose `bcd` ranges intersect are rejected by the generator. A row is not a binding: a device is served only when it is also bound (section 3).

**Coverage of a binding.** A binding by hardware id applies to every revision, interface class and interface layout that Windows can present under that id, and a table check cannot show that a revision nobody has read works. A shipped id is therefore bounded by its evidence: descriptor dumps (device, configuration and report descriptors) recorded in `docs/issues/` or `docs/testing/`, together with rows that serve what the dumps show. A shipped id carries `&REV_rrrr` for each revision whose dump is recorded, so that it binds only the revisions read. An id without `&REV_` is shipped only by a maintainer decision recorded with it, which accepts that unread revisions bind too; the release 1 ids (04F3:2D4A, 0430:056A) are such decisions (records 0002, section 16.4, and 0015). The default profile admits no id by itself: an id with no row is shippable only when its dumps show a HID digitizer the default profile serves. Where one VID and PID presents both a HID and a vendor interface class (the eGalax 0EEF:0001 and 0EEF:0002 entries of `linux:usbtouchscreen.c`, 5.2), each class needs its rows and dumps; otherwise its ids are not listed. The generator checks the form: the rows of a shipped id cover its revision (or 0000 to FFFF for a revisionless id) for its `mi` scope and for each `class` its evidence names. The lookup takes the interface class of the selected interface, so the HID and vendor variants reach their own rows.

**Evidence per shipped row.** A Linux table entry is not evidence by itself: Linux matches carry the bus, the HID group and, for `usbtouchscreen.c`, the interface class, which a VID and PID do not, and a Linux class predicate says only which interfaces Linux takes, not what Windows can bind. A row may be added from a Linux entry alone, naming the entry and its predicates in its `source`; its id becomes a shipped id of `touch-ids.txt` only with the dump evidence above. Without it, the row serves B2 bindings (Q1) and test fixtures only. For each package the record of the slice that adds a shipped id says whether Windows serves the device on that system already; where it does (a HID digitizer on Windows 7), the id is bound there only under the native policy of record 0002, section 6.2, as the release 1 ids are.

Decision of the maintainers, over the evidence rule above: the vendor panels of `linux:usbtouchscreen.c` and
the Wacom pen tablets without touch are listed in 0.0.1.0 with the tag `untried`. Such an id has no dump and
no reading on a real unit. It is in no ordinary INF and reserved against no other driver; it is in
`RDCTCHU.INF` and `RDCTCH9U.INF` alone, which Setup uses only when the user ticks the untried row. A profile
row is required for it and an evidence row is not. Left out: the placeholder vendor ids 0123 and 1234, NEXIO
(its data interface's number is not known) and every Wacom model with touch (a whole device id would take a
composite device's parent).

### 4.2 Lookup, the default profile and quirks

`tb_lookup(vid, pid, mi, bcd, class)` returns the most specific row: a numbered `mi` or `whole` before `any`, a `bcd` range before `*`, a named `class` before `*`. A bound function with no row gets the default profile: transport `hid`, decoder `hid`, no quirks, the default HID start program, group `none`. The default profile is what `RDCTOUCH.SYS` does in release 1, so the P14s (04F3:2D4A) and the CF-F3 (0430:056A) need no row; they have rows only to name their source.

The quirk flags are hid-multitouch behaviours a listed panel needs, ported from `linux:hid-multitouch.c` (the `MT_QUIRK_*` flags, the `MT_CLS_*` classes that set them, and the slot and validity rules of `mt_process_slot`, `mt_need_to_apply_feature` and `mt_release_contacts`): `not-seen-up`, `valid-inrange`, `valid-confidence`, `always-valid`, `slot-contact-id`, `slot-contact-number`, `contact-id-minus-one`, `ignore-duplicates`, `contact-count-accurate`, `no-area`, `hovering`, `force-get-feature` and `sticky-fingers`. Each flag arrives with the first table row that needs it and its host test; an unused flag is not added. Their code is a file of its own (`src/core/touch/core/twmtq.c`, ported, section 12), called from `twhid.c` through one hook; the hook's addition to the arrived `twhid.c` is a commit of its own that says why. The default profile sets no flag, and its frames are held to the release 1 fixtures (11.1).

### 4.3 What release 2 lists

The release 2 candidates, from the Linux tables named, each admitted under 4.1's evidence rule:

- HID multitouch screens that Windows before 7 does not serve, from `mt_devices` in `linux:hid-multitouch.c`: the touch screen classes (`MT_CLS_3M`, `MT_CLS_EGALAX`, `MT_CLS_EGALAX_SERIAL`, `MT_CLS_PANASONIC`, `MT_CLS_GENERALTOUCH_TWOFINGERS`, `MT_CLS_GENERALTOUCH_PWT_TENFINGERS`, `MT_CLS_FLATFROG`, `MT_CLS_NSMU`, `MT_CLS_SERIAL`, `MT_CLS_CONFIDENCE`, `MT_CLS_DUAL_INRANGE_CONTACTID` and the other screen classes) with the ids that use them. Touch pad classes are roadmap task 8.5's.
- The vendor packet panels of `usbtouch_devices` in `linux:usbtouchscreen.c`: every family in section 8.2.
- Wacom tablets and Tablet PC digitizers of `wacom_ids` in `linux:wacom_wac.c`, for the families of section 8.4.

A family's ids enter `touch-ids.txt` only when its decoder, start program and host tests are in the build and its evidence is recorded.

### 4.4 Start programs

A start program is the ordered list of requests the driver sends after it selects the function and before it reads. A step is one of:

- a HID class `SET_REPORT` or `GET_REPORT` of a feature (HID 1.11, section 7.2), with the report id and bytes;
- a vendor, class or standard control request to the device, the interface or an endpoint, with its direction, request, value, index and length (USB 2.0, section 9.3);
- a bulk OUT or bulk IN transfer on the function's bulk pipes (NEXIO, 8.2);
- a wait, in milliseconds;
- a check of the bytes the last IN returned, with the number of times the step and the steps it checks are retried.

Each step is marked required or optional. A required step that fails refuses the start with a reason in `RdcHidRefusal` (record 0006); an optional one is logged and the program goes on. A disconnect stops the program at once with the disconnect status. A step may keep the bytes of its IN reply for the device report (the 3M controller id, 8.3) before the next transfer reuses the buffer, and every transfer step has a timeout. Each step carries one of three replay marks, which say when it runs again after a resume, a pipe reset or a reader recovery: `start` (only at start; never replayed), `always` (replayed on every node: requests addressed to the function's own interface or endpoints, HID class requests to the interface, bulk transfers on the function's own pipes), and `whole` (replayed only on a whole-device node: requests addressed to the device, such as a controller reset or a vendor mode of the device, which on a function node would reach a sibling function's device too). A `whole` step is never sent on a function node, at start or on recovery, because on a function node it would reach the sibling functions of the device. Steps that depend on another step (a wait after it, a check of its reply) carry the same mark and are skipped with it. A profile whose program has a required `whole` step is not admitted on a function node: its rows have `mi` scope `whole`, and the generator rejects such a program on a numbered or `any` scope. A family that needs a device-wide request and can also appear as a function gets a second, function-safe program only when a reading shows that the function works without the request. When a recovery on a whole-device node would need a step the program cannot replay, the driver serves the device as it is and logs it; a reader that then keeps failing ends as release 1's reader failure does. The step format is one (`tb_step` in `src/core/touch/bind/tbind.h`), and the vendor, Wacom and Apple start data are written in it.

**The default HID program** is release 1's start, step for step, so that the default profile keeps its observable behaviour. `ProgramInput` runs, in this order:

1. when the descriptor has a Device Mode or Input Mode feature, `SET_REPORT` with 2 for a touch screen or pen and 3 for a touch pad (optional, `always`); on failure one retry after 75 ms; a disconnect stops at once; a final failure records the mode refusal (`WriteModeRefusal`) and the fallback of section 6;
2. the selective reporting feature, when present (optional, `always`);
3. `SET_IDLE(0)` (optional, `always`).

Then `Start` alone, after the program, reads the Contact Count Maximum feature when the descriptor has one and validates it (marked `start`; its value bounds the contacts). Recovery reruns steps 1 to 3 and does not read the maximum again, as release 1. The regression cases of 11.1 hold this order: on the P14s (Contact Count Maximum, no mode feature) `SET_IDLE(0)` and then the maximum's `GET_REPORT`; on the CF-F3 (no startup feature access, record 0015) `SET_IDLE(0)` alone. Start programs are data in `src/core/touch/bind` and in the decoder folders, run by one interpreter (`tb_run`) in the driver, so that a profile adds no driver code of its own.

## 5. Function selection

### 5.1 The rule

TOUCHWIN's minidriver took the HID interface of the configuration its node's lower stack exposed (`touchwin:src/wdm/twwdm.c`, its configuration step). Release 1 validates the configuration descriptor the lower stack returns, requires it to hold exactly one interface (`ValidateConfig`), submits `SELECT_CONFIGURATION` with that interface, and only then decides from the node's hardware ids whether it owns the configuration and may deselect it at removal (`WholeDevice`). Release 2 adds the function node case:

| The node | The descriptor the lower stack returns | The driver does |
|---|---|---|
| Whole device (its hardware ids include `USB\VID_vvvv&PID_pppp` with no `&MI_`) | One interface | As release 1: select it; own the configuration (deselect at removal) |
| Whole device | More than one interface | Refuse, as release 1 |
| Function node (its hardware ids end in `&MI_nn`) | Only the function's interfaces (a parent that cuts the descriptor down) | Serve interface `nn` from that descriptor |
| Function node | The device's full configuration | Serve interface `nn` alone |

On a function node the interface set is interface `nn` only. The driver never claims further interfaces from an Interface Association Descriptor on its own: an `&MI_nn` id names one interface, and whether a parent folds an IAD's interfaces into one child is the parent's decision, which shows as the cut-down descriptor of the third row (with those interfaces in it) and is read per system (11.2). The touch and pen functions this record serves are single HID or vendor interfaces; a descriptor that groups a served interface with others under an IAD is served for interface `nn` only and the rest are left alone.

**Reads on a function node.** The driver needs the device descriptor (VID, PID, bcdDevice, serial string index), the configuration descriptor and, for the calibration identity, the serial string (5.3). On a function node it reads them with standard `GET_DESCRIPTOR` requests through its lower stack, as release 1 does on a whole device; these are read-only and the parent answers or forwards them. That each parent does is a reading owed (11.2). The string queries of the HID class (`IOCTL_HID_GET_STRING` and the indexed form) are forwarded there too, as on a whole device: they are the same read-only request. A failed string read leaves the calibration identity without a serial, as release 1 does for a device without one; a failed device or configuration descriptor read refuses the start, as release 1. Every other request addressed to the device (SET requests, vendor and class requests to the device, resets) is barred on a function node (4.4).

The selection request on a function node is `SELECT_CONFIGURATION` built from the descriptor the parent returned, naming only the served interface, submitted to the function's own lower stack; the parent returns the pipe handles of that interface in the URB, as it does for whole devices. That a parent accepts this request and returns the handles is a reading owed per system (2000, XP, Vista, 7, 98 SE; the hosted routes under C6). The parent owns the configuration: on a function node the driver never deselects, sends no request addressed to the device as a whole other than the standard descriptor reads above, and at stop and removal it only aborts its pipes and completes its requests. Pipe reset (`URB_FUNCTION_RESET_PIPE`) on the function's own pipes stays allowed.

The served interface must exist at alternate setting zero; a function interface with alternate settings is served at setting zero, which the selection names explicitly. A whole device with alternate settings is refused, as release 1.

### 5.2 The interface of each transport

- `hid`: interface class 3, one HID descriptor with one report descriptor entry, one interrupt IN endpoint and an optional interrupt OUT endpoint, which the driver does not use (as `ValidateConfig` today).
- `vendor`: an interface whose class the profile names, with one interrupt IN endpoint, or with one bulk IN and one bulk OUT endpoint for NEXIO. `linux:usbtouchscreen.c` lists `USB_DEVICE_INTERFACE_CLASS` entries with no driver data for 0EEF:0001 and 0EEF:0002 ahead of their vendor entries, so that their HID class interfaces are left to the HID drivers and only their other interfaces get the vendor decoder; the `egalax` rows for those ids therefore match a non-HID interface class only, and their HID class interfaces take the `hid` transport with the `MT_CLS_EGALAX` quirks where `hid-multitouch.c` lists the id. No report descriptor is requested on the vendor transport.

### 5.3 What does not change

The calibration identity already names the interface: `ReadCalibrationId` builds it from VID, PID, interface number and the serial string when there is one (`rdch_bind_usb`). Two functions of one device therefore keep separate calibrations, and the release 1 keys stay valid; the identity is not a physical-device identifier and is not used for groups (section 7). The `\\.\RdcTouch` slots, the status rows (kinds screen, pen and pad) and the device report blocks are per node, as today. The device report gains one block type for the profile (its table row and source) in release 2; block types are additive (record 0016).

## 6. Roles

The roles of the collections of one function, in translate mode:

| Collection | Role |
|---|---|
| Touch Screen (0Dh:04h), Pen (0Dh:02h), Digitizer (0Dh:01h) | The touch engine, as release 1 |
| Touch Pad (0Dh:05h) | The touch pad engine `ptp.c` (record 0002, section 5.1), once roadmap task 8.5 has made that path in `RDCTOUCH.SYS`; until then a function whose only served collection is a touch pad is refused with the reason "touch pad" |
| A Mouse collection beside a digitizer, on a device with a Device Mode or Input Mode feature (the device's mouse mode) | The touch engine's mouse path (`TW_APP_MOUSE` frames of `twhid.c`, as release 1 serves it): while the mode is set, the device sends digitizer reports and the mouse collection is idle; when the mode cannot be set, or a recovery loses it, the device's mouse reports reach the engine and the presented pointer as release 1 delivers them. It is not passed through |
| Keyboard, Consumer Control, System Control, and a Mouse with no mode feature | Pass-through (6.1) |
| Vendor collections (Usage Page FF00h to FFFFh) and any collection not named here | Not presented, as release 1. Models that release 1 serves have vendor collections, and their presented descriptor must not change. A profile row has no way to ask for them; the first model that needs one brings that with its slice |
| Device Configuration (0Dh:0Eh) and the certification features | Read by the driver; not presented |

The roles are fixed at start, when the presented descriptor is built, because the HID class enumerates the collections from it. Both the digitizer collections and the mouse-mode collection are parsed at start, so a recovery that cannot restore the mode needs no new descriptor: the device's mouse reports are served through the engine's mouse path, the mode refusal is recorded as release 1 does, and the digitizer reports resume when a later recovery restores the mode.

### 6.1 Pass-through

Release 1's translate mode presents only the descriptor `descbuild` makes (reports 1 to 3 and the vendor collection F0h to F2h); every other collection of the device is lost, and the keyboard LED output of report 2 is acknowledged without being sent to the device. In release 2 the collections whose role is pass-through are presented too, under this contract:

- **Layout admitted.** The device's descriptor is numbered (it has Report ID items), and every report id of the pass-through collections belongs, for each report type it is used with (input, output, feature), to exactly one top-level collection, and to no served collection. An unnumbered descriptor, or one where a pass-through report id is shared with another top-level collection, is an unsupported layout.
- **Descriptor.** The driver reconstructs each pass-through top-level collection from the parser's effective state, not by copying bytes that depend on items before it. At the collection's start it writes the global items in effect (Usage Page, Logical and Physical Minimum and Maximum, Unit Exponent, Unit, Report Size, Report Count, and the Report ID, renumbered) explicitly, then the collection's items in order, with each Report ID item renumbered into 04h to EFh by first appearance. A Push inside the collection is copied with its matching Pop; a Pop with no Push inside the same collection, or a Push left open at the collection's end, makes the layout unsupported. The presented descriptor is `descbuild`'s, then the pass-through collections, then the vendor collection when eligible. The reconstruction is checked by parsing it back: for each report of the collection, the presented descriptor must give the same effective field state as the device's descriptor gives, field by field (the usages and usage ranges, the main item flags, Report Size and Count, Logical and Physical Minimum and Maximum, Unit and Unit Exponent, and the bit position within the report) and the same application usage and collection nesting, including the usage set before the opening `Collection` item; else the layout is unsupported. The check is run on the whole presented descriptor, after the generated collections.
- **Lengths.** The presented report length of a pass-through id is the device's report length for that id and type; the id byte is the renumbered one. The class gets the presented descriptor's lengths; the driver keeps the device's lengths per id and type for the transfers.
- **Transfers.** An input report from the interrupt pipe whose id is a pass-through id is forwarded to the class with its id rewritten. `IOCTL_HID_GET_FEATURE`, `IOCTL_HID_SET_FEATURE`, `IOCTL_HID_GET_INPUT_REPORT` where the class sends it, `IOCTL_HID_SET_OUTPUT_REPORT` and `IOCTL_HID_WRITE_REPORT` for a pass-through id are sent to the device as the matching HID class request (`GET_REPORT` or `SET_REPORT` of the type) with the device's id and length. The keyboard LED output of the driver's own report 2 stays local, as release 1.
- **Ids shared across report types.** A pass-through report id that a served collection also uses, for any report type, is an unsupported layout, even when the two uses are of different types.
- **Keys held at a reset.** When the reader resets or the console session changes, the driver queues one all-zero input report for each report id of a Keyboard, Consumer Control or System Control collection whose last delivered report was not all zero. An id is left out when an all-zero report would itself name a control: an input array whose Logical Minimum is 0 and whose first usage is not 0.
- **Console session change.** Reports queued in one console session are not delivered in another. While a key of a pass-through collection is held, the driver looks for a change on its timer, so that the key ends even when the device sends nothing.
- **Input queue.** It keeps 32 reports of the device and, beside them, up to 32 all-zero reports of a reset (65 slots with the one that finds it full), and a device with more than 32 pass-through input report ids is an unsupported layout, so one reset can release every held id. When it is full, the first of these makes room: two reports of one id that differ in relative fields alone become one with the sums; a report without relative fields gives way to a later one of its id; a report's relative fields are added to a later one of its id with other buttons; the same with a sum held to the field's declared logical range, where what is past it is lost. That is the limit of a full queue: motion is lost only while 32 reports of the device wait unread, and nothing is kept back for a later report. A device with more than 32 relative fields keeps all its collections; the reports whose fields are past that number are dropped last, for a later one of their id. The last state of each id is always kept, and the all-zero reports a reset queues are never dropped.
- **Touch disabled.** Pass-through keeps forwarding while the touch setting is disabled, because these collections are not touch input.
- **Unsupported layout, or no room.** When the layout is not admitted, the reconstruction does not parse back equal, the pass-through ids do not fit 04h to EFh, or the presented descriptor would exceed the driver's limit, the driver presents release 1's descriptor alone, logs the reason, and the device report shows it. The pointer, the keyboard report of the engine and the vendor collection keep working, because they never depend on pass-through (and the device's mouse mode is served through the engine, section 6). The binding is still made. Whether losing those functions disqualifies a model from the shipped list is decided per model in the record of the slice that adds it.

Native mode is unchanged: the device's own descriptor goes up whole, with the vendor collection appended where eligible (record 0002, section 6.2).

## 7. Groups

### 7.1 Within one function

Release 1 arbitrates a pen and a touch collection of one interface in the translated path (`TrackPenOwner`, `ExpirePenOwner`): while the pen is in range or touching, touch gestures do not start and the pen owns the pointer, with an expiry when the pen stops reporting. That rule stays as it is.

### 7.2 Across functions of one device

Several Wacom tablets present the pen and the touch surface as two interfaces of one device; `linux:wacom_sys.c` pairs them in `wacom_add_shared_data` after `wacom_get_hdev_data` finds the sibling by the HID physical path and then by a sibling heuristic. Here only a positively established common parent forms a group:

- **Forming.** Two started function nodes form a group when their profile rows carry the same `pen-touch:<tag>`, one has a served pen collection and the other a served touch screen collection, and the system shows that both are children of one composite parent. The evidence is the device instance id each node's lower stack returns to `IRP_MN_QUERY_ID` (`BusQueryInstanceID`) sent by the driver to its own lower stack: the two must carry the same parent prefix and differ only in the function part. How each parent forms those ids is read per system (11.2), and a system whose form is not read forms no group. Matching ids, serial numbers or locations alone never form a group. When the evidence is missing or more than one partner qualifies, each function runs alone and the driver logs it ("group not formed", a draft, section 13).
- **Forms accepted.** One: `level&hash&number&ffff` in hexadecimal digits, the function part of exactly four, the others of at most eight. It is the parent prefix Plug and Play makes per parent device, then the function number of a composite parent. Any other answer names no parent and forms no group: a bare function number, a port or location number, a serial number, or no answer. The query's answer itself has not been read. The registry of Windows XP and of Windows 7 (x86, an emulated composite audio device) shows the function node without the unique id capability (Capabilities a4h and a0h, bit 10h clear) and with the instance id `6&3ad99a2e&0&0000` under its parent's `ParentIdPrefix` `6&3ad99a2e&0`: Plug and Play added the prefix, so the system's composite parent answers the query with the function number alone and no group forms there. A composite parent whose ids Plug and Play completes with the prefix may answer the query with the function number alone; on such a system no group forms, and the reading of 11.2 decides whether another source of the full instance id is needed.
- **Members.** A node whose served collections are both a pen and a touch screen, a node in native mode and a whole-device node are never members. A frame of the device's mouse mode is not arbitrated. A node with touch disabled gives no output and does not take the ownership.
- **Output owed after the lift.** The engine ends a tap's click and a gesture's keys on a timer after the last contact's lift. That is part of the release. The member keeps the ownership until the HID class has read all of its output, so that no output of the new owner reaches the system first. A class that has not read it 1000 ms after the lift loses that output, but for the release of a button or key it was given, and the ownership returns to none. This is a deliberate exception to the release coming before the new owner's output: a node whose output nobody reads must not take the pointer from the other. A reader that halts gives the ownership up at once.
- **Members already in use.** Two members that both own when they would become a group stay alone until one of them releases, and form it then, so a group never has two owners.
- **Arbitration**, following `linux:wacom_wac.c` (`wacom_tpc_pen`, `delay_pen_events`, `wacom_tpc_single_touch`, `wacom_tpc_mt_touch` and their use of `shared->stylus_in_proximity` and `shared->touch_down`). The group holds one owner: none, pen or touch. Ownership is taken only from none: a pen frame in range takes it for the pen, a touch frame with a contact down takes it for touch. A member that does not own drops its frames whole (a later frame carries the current state) and so never has output to release; there is no forced lift of either member. The owner returns to none only through its own member: the pen member when it reports out of range, the touch member when it reports no contact down, either member when it stops, is suspended or is removed, and the pen member also by the expiry release 1 uses (`ExpirePenOwner`: only after it has seen repeating reports, after 200 ms without one, ending the gesture as part of the expiry). The touch member has no silence expiry, because a stationary contact may send no report. The member giving up ownership first emits its release (the lift, or `EndGesture` for the pen) from its own path, then clears the owner under the group lock; the other member can take ownership only at its next frame after that, so the release is published before any output of the new owner. The owner is read and changed under the group lock at the start of each frame.
- **Ownership.** Each member keeps its own engine, settings, calibration identity, status rows and presented descriptor; the group adds only the two flags above, kept in a group record of the driver under the driver's group spin lock. Lock order: a member's device lock, then the group lock; the group lock is never held while a member lock is acquired. When a member stops, is suspended or is removed, it clears its flags under the group lock and leaves the group, and the other member runs alone from its next frame.

### 7.3 Groups of separate devices

Two separate USB devices are never grouped, even a pen and a touch screen of one machine: nothing relates them, and each runs alone as in release 1.

## 8. Vendor packet panels and Wacom vendor modes

### 8.1 The transport

A `vendor` function has no report descriptor. The driver:

1. selects the interface of the profile (5.2) and takes its interrupt IN pipe, or its bulk IN and bulk OUT pipes for NEXIO;
2. runs the profile's start program (8.3), which may use the bulk pipes;
3. reads packets and gives each read to the profile's decoder, which returns zero or more single-contact frames normalised to 0 to 65535 from its raw range, each with its own sample (raw coordinates and pressure, `struct tv_sample`, in an array parallel to the frames), which the decoders' host tests check. The driver uses the frames alone: the calibration capture takes the normalised coordinates, as on a HID panel, because the fit is applied to them, and no pressure is presented for a touch panel;
4. gives each frame to the engine as a HID frame is given today, so that gestures, calibration capture, status rows and settings apply unchanged: `src/core/touch/bind/tbpanel.c` holds the report descriptor of a single-contact panel (8.5), the driver parses it in place of the device's, and writes each frame as an input report of it, which goes through the same input path as a HID panel's. The coordinates lose their lowest bit there (0 to 32767); the raw ranges of section 8.2's families have 15 bits or fewer. That descriptor is not the device's, so the device report never shows it as one: it shows the profile and the panel's own counts;
5. for NEXIO, sends the acknowledgement the decoder asks for (`tv_nexio_ack`) on the bulk OUT pipe after the packet that needs it, from a request the driver makes for each, one at a time; a new acknowledgement waits until the previous one completes, each packet getting its own, and a failed one (its transfer, no memory for its request, or a transfer the panel has not taken within 2 seconds, which the worker then cancels) is counted and logged and starts a reader recovery, because a panel that waits for it sends nothing more and a stalled OUT pipe stays halted; the recovery resets both pipes and runs the start program, and those still owed are dropped with it. The same recovery follows a power change the device did not take when it cancelled an acknowledgement. Stop, a power change and a reader recovery cancel it with the reads.

When one read holds more packets than the driver keeps frames for (16), the later frames are counted as lost and, when the decoder ends lifted, the lift is still delivered.

The presented descriptor in translate mode is `descbuild`'s, as for HID panels. Native mode on Windows 7 is section 8.5.

### 8.2 The decoders

The decoders are in `src/core/touch/vendor/`. Their packet code is ported from `linux:usbtouchscreen.c`: each family's `*_read_data`, `*_get_pkt_len` and device info (raw range, report size), `usbtouch_process_pkt`, and the multi-packet assembler `usbtouch_process_multi`, which becomes one shared assembler. The ported files keep the copyright notices of `usbtouchscreen.c` and say GPL-2.0-only (section 12). The decoder interface (bytes in, frames out, no allocation, no C library) follows TOUCHWIN's serial decoder `touchwin:src/core/twser.c`, which turns serial packets of the same vendors into frames for the same engine. Where the port departs from the Linux code to stay within the read's bytes, the file says so at the place.

| Decoder | Family (`usbtouchscreen.c`) | Packet and range | Start |
|---|---|---|---|
| `egalax` | eGalax (`egalax_dev_info`) | Multi-packet; 5-byte reports of type 80h, diagnostic packets of type 0Ah skipped; 0 to 7FFh | `egalax_init`: a vendor OUT of the "check active" diagnostic packet, three tries on a stall |
| `etouch` | EasyTouch | Multi-packet; report types 80h and B0h; 0 to 7FFh | None |
| `panjit` | PanJit | 8-byte; 0 to FFFh | None |
| `mtouch` | 3M MicroTouch (0596:0001) | 11-byte; X from bytes 7 and 8, Y from bytes 9 and 10, 0 to 4000h (the Linux default, `hwcalib_xy` off) | `mtouch_init`: the controller id read (vendor IN 0Ah, 16 bytes), reset (vendor 07h, value 1), 150 ms, asynchronous report on (vendor 01h, value 1, index 1), three tries on a stall |
| `itm` | ITM | 8-byte; touch from the pressure byte | None |
| `eturbo` | eTurboTouch | Multi-packet | None |
| `gunze` | Gunze | 4-byte | None |
| `dmc` | DMC TSC-10 | 5-byte | `dmc_tsc10_init` with its reply checks |
| `irtouch`, `irtouch-hires` | IRTOUCH and its high-resolution variant | 8-byte | None |
| `idealtek` | IdealTEK | Multi-packet; ASCII and binary packets | None |
| `gtouch` | General Touch | 7-byte | None |
| `gotop` | GoTop | 4-byte | None |
| `jastec` | JASTEC | 4-byte | None |
| `e2i` | e2i | 6-byte; pressure from the first word | `e2i_init`: request 01h, type 02h, index 0081h (a standard `CLEAR_FEATURE` of endpoint 81h) |
| `zytronic` | Zytronic | 5-byte command and touch packets | None |
| `tc45` | ETT TC45USB (TC5UH, TC4UM) | 5-byte | None |
| `nexio` | NEXIO | Bulk; the NEXIO frame with its header, decoded within the read's bytes | `nexio_init`: the bulk command sequence with its replies |
| `elo` | Elo (04E7:0020) | 8-byte | None |

The 3M decoder takes the Linux default path. The `hwcalib_xy` path (bytes 3 to 6, 0 to FFFFh, Y inverted) is the controller's own calibration; it is not carried, because the calibration program of record 0002, section 15 calibrates the raw coordinates on every panel, and the axes, inversion and swap are the existing `TouchSwapXY`, `TouchInvertX`, `TouchInvertY` settings. The `swap_xy` parameter is not carried for the same reason.

### 8.3 Start programs of the vendor families

The start column above becomes start-program data (4.4) in `src/core/touch/vendor/tvstart.c`, written in the `tb_step` format, with the request values of the Linux functions named; the host tests run those tables through `tb_run` against a scripted device. `tb_run` carries the step semantics they need: requests to the device, the interface and an endpoint (the e2i `CLEAR_FEATURE` of endpoint 81h), tries on a stall only, an exact reply length, a check with alternative accepted replies (DMC TSC-10), the NEXIO reply length read from the reply, and the reply kept for the device report. Replay marks: the eGalax, 3M and DMC requests are addressed to the device and are `whole`; the e2i endpoint request and the NEXIO bulk sequence are `always`, except NEXIO's two empty reads, which are `start`: a started panel answers a read only when it has something to say, so a recovery begins with the init command (how a real panel takes the command again, and whether it answers the empty reads when the driver is stopped and started without a bus reset, is not read). The driver sends the e2i `CLEAR_FEATURE` as the pipe reset of its own IN pipe (`URB_FUNCTION_RESET_PIPE`), which clears the endpoint's halt with the same request and resets the host's data toggle with the device's. A step that names no timeout has 5 seconds, the default of `usbtouchscreen.c`'s control requests. The 3M controller id reply is kept for the device report (firmware major and minor, as `mtouch_get_fw_revision` reads them) and is not otherwise used.

### 8.4 Wacom

Three kinds of Wacom device, by `linux:wacom_wac.c` and `wacom_sys.c`:

1. **Generic HID Wacom devices** (`HID_GENERIC` in `wacom_ids`): their descriptors carry digitizer usages partly on Wacom's vendor pages FF0Dh and FF0Ch. `wacom_equivalent_usage` (in `wacom_wac.c`) maps usages of those pages onto the Digitizers page or Wacom's digitizer sub-page, and keeps a named set of Wacom usages as they are. The quirk `wacom-usage` ports that function into the parser hook of 4.2, so that the mapped usages reach `twhid.c` as Digitizers usages and the kept ones are ignored. The start program is the default HID program with the input mode feature `wacom_hid_set_device_mode` writes, where the descriptor has it.
2. **Protocol tablets** (the `GRAPHIRE`, `WACOM_G4`, `PTU`, `PL`, `DTU`, `DTUS`, `INTUOS`, `INTUOS3`, `INTUOS4`, `BAMBOO_PT` and `TABLETPC` families of `wacom_ids`): HID class interfaces whose report descriptor is a vendor or boot-mouse placeholder. They start in a mouse mode. The start program writes the mode feature (report 2 with value 2 for the pen tablets up to `BAMBOO_PT`, per `_wacom_query_tablet_data`) and reads it back. Linux's `wacom_set_device_mode` repeats the write and read up to `WAC_MSG_RETRIES` (5) more times while byte 1 of the reply differs from the report id, and returns success when it runs out; the read-back rule here is intentional and stricter in what it records: up to six write and read pairs, the check is byte 1 equal to the mode value written, a pair that matches ends the step, and six mismatches end it as an optional failure that is logged and served (as Linux serves the device). After the step, each input report is classified. Where the placeholder descriptor's mouse report and the family's protocol packets differ in report id or length, the id and length decide, in both read-back states: a report with the mouse report's id and length goes to the engine's mouse path (the read-back state is recorded for the device report, not used for routing); every other report goes to the family's own discriminator, as its Linux function dispatches: by report id for the pen families (report 2 for most, as `wacom_graphire_irq` and `wacom_intuos_irq` test it), by report length and then report id for the Tablet PC families (`wacom_tpc_irq` takes the 5-byte single-touch and 14-byte packets by length before it looks at the id); a report the family's discriminator takes goes to the decoder; any other report is dropped and counted. Where the two forms share report id and length, the profile is admitted only with a packet discriminator inside the report (as the family's Linux function uses, for example the tool or proximity bits it tests) that separates them, and an input trace of the device taken after a confirmed and after an unconfirmed read-back, at start and at recovery, showing that it does; for such a profile that discriminator decides every report of the shared form in both read-back states, and the read-back state is not used for routing. Otherwise the profile is withheld. In native mode (8.5) the presented descriptor of a protocol tablet carries, beside its pen and touch collections, the relative mouse report of `descbuild` (report 3 of record 0002, section 5.3), used only for mouse-mode reports, so that the fallback has a presented path there too. Host fixtures keep the tablet in mouse mode after six mismatches, in translate and in native presentation, and show the pointer moving; a Tablet PC fixture checks the length discriminator with packets of 5, 14 and other lengths; a fixture with a shared form sends both packet types in each read-back state, in both presentations, and checks that the packet discriminator routes each one; a fixture with distinct forms sends a mouse report after a confirmed read-back and checks that it reaches the mouse path. The decoders `wacom-graphire`, `wacom-intuos`, `wacom-pl`, `wacom-ptu`, `wacom-dtu`, `wacom-tpc` and `wacom-bamboo` in `src/core/touch/wacom/` are ported from `wacom_graphire_irq`, `wacom_intuos_irq` (with `wacom_intuos_inout` and `wacom_intuos_general`), `wacom_pl_irq`, `wacom_ptu_irq`, `wacom_dtu_irq`, `wacom_tpc_irq` (with `wacom_tpc_pen`, `wacom_tpc_single_touch` and `wacom_tpc_mt_touch`) and `wacom_bpt_irq` (with `wacom_bpt_pen` and `wacom_bpt_touch`), with the `input_report_*` calls replaced by frame fields.
3. **Touch interfaces of pen-and-touch tablets** (`BAMBOO_PT`, `INTUOSHT` and the multitouch Tablet PC families): Tablet PC touch is a touch screen (touch engine, with the mode report 3 with value 4 that `_wacom_query_tablet_data` writes for multitouch Tablet PC touch), and its pen interface is grouped with it under section 7. The Bamboo and Intuos touch surfaces are touch pads, refused with the reason "touch pad" until roadmap task 8.5; while they are refused they form no group, and their pen interfaces run alone.

**Pen data.** `tw_contact` (an arrived TOUCHWIN structure linked into the release 1 images) is not changed. Pen data the engine does not take is kept beside the frame in a structure of the Wacom decoders (`struct twc_pen`: pressure and its maximum, tilt X and Y, tool type, tool serial number, wheel, express key bits), filled per frame. The translate route uses the contact as today; the native route of 8.5 encodes pressure, tilt and the barrel and eraser state from `twc_pen`. Tool serial numbers, wheel and express keys are kept for the device report and are not presented in this task.

The protocol pen tablets of kind 2 and the Tablet PC digitizers (pen and touch screen) come first; kind 1 follows with the first such device in the list. Wireless receivers, Bluetooth tablets, LED and OLED control, remote pairing and the battery and wireless paths of `wacom_wac.c` are out of scope for this task.

As built. The families are the pen tablets of `wacom_graphire_irq` and `wacom_bpt_pen` and the Tablet PC digitizers of `wacom_tpc_irq`, with their single, two-finger and multi-contact touch packets; the profile transport is `wacom` (a HID interface read as Wacom packets). The models and their ranges are a table of `src/core/touch/wacom/twacom.c`; a descriptor that states the ranges wins. Intuos, Cintiq and DTU families have no decoder. The Bamboo and Intuos touch surfaces are not decoded: their packets are dropped. The presented descriptor (`twcdesc.c`) carries no tilt, because these packets report none. The middle button and wheel of the Graphire puck are not presented, and touch frames hold ten contacts, the gesture core's limit. In translate mode an eraser on the surface also reports Tip Switch, so that the gesture core makes it the right button; native mode reports it as a HID pen does.

### 8.5 Native presentation of vendor and Wacom frames

On Windows 7 in native mode a vendor or protocol function has no device descriptor Windows can use. `src/core/touch/bind/tbpanel.c` holds native descriptors, each one top-level collection with its own report id:

- **Single-contact Touch Screen** (vendor panels, Tablet PC single touch): Tip Switch, In Range, Contact Identifier, X, Y, Contact Count, and the Contact Count Maximum feature with value 1, which the driver answers itself. This is the descriptor of 8.1.
- **Multicontact Touch Screen** (Tablet PC multitouch, `wacom_tpc_mt_touch`): the same per-contact fields for the decoder's contact limit, Contact Count, and Contact Count Maximum with that limit, in the layout of release 1's native P14s path (parallel mode, one report per frame).
- **Pen**: Tip Switch, Barrel Switch, Eraser, Invert, In Range, X, Y, Tip Pressure, X Tilt and Y Tilt.

X and Y are logical 0 to 32767, encoded from the normalised 0 to 65535 coordinates by halving, as report 1 of record 0002, section 5.3 is; their physical extent is the profile's panel size where the source gives one, else omitted. Tip Pressure is logical 0 to the decoder's pressure maximum; tilt is logical -64 to 63 degrees with its unit. Whether Windows 7's own touch and pen input accept these descriptors and what it does with them is a guest result (11.2). Translate mode on other systems is unchanged.

## 9. What release 1 must hold now

Decision of the maintainers: items 1 to 3 below are in release 1.

Nothing in this record changes how release 1 serves the P14s or the CF-F3, and `RDCTOUCH.SYS` is not changed for release 1. Release 1 already holds:

- the calibration identity with the interface number (5.3), so the stored calibrations stay valid under function nodes;
- the settings names and meaning, which no profile changes (Q4);
- per-node status kinds, control slots and additive device report blocks;
- the default profile as release 1's behaviour (4.2 and 4.4), so the release 1 code becomes the default profile's path in release 2.

Three contracts cannot wait, because other repositories and the release 1 Setup are written against them before release 1 ships:

1. **The id list grammar and the reservation rule (3.2 and 3.4).** The other repositories write their reservation readers against record 0002's F3 grammar, which allows revisionless whole-device ids only. Release 1 takes the grammar of 3.2 and the rule of 3.4 now: `src/include/touch_ids.py` is the one reader of the grammar, and `src/wdm/check_ids.py`, `src/wdm/mktestinf.py`, `src/wdm/test/tids.py` and the settings client's id generator (`src/win32/gen-usb-report-ids.py`) accept and test `&REV_rrrr` and `&MI_nn` ids (with a round trip of a `&REV_rrrr&MI_nn` test-only id through `mktestinf.py` and a fixture where reserving one function leaves its sibling available), F3 and C5 of record 0002 cite 3.2 and 3.4, and the list's own comment says it. No shipped id is added.
2. **Per-package subsets (3.3).** The `hosted` tag replaces `HOSTED_95_IDS` in `check_ids.py`; the CF-F3 line carries it; the hosted subset of release 1 stays the CF-F3 alone.
3. **The scope of Setup's collection cleanup (record 0002, section 22).** Setup and the settings client remove the collection devices of the node they bind, mode-switch or unbind, matched by that node's `ParentIdPrefix` as section 22 says. The node is one of whose hardware ids equals the bound id, or the one whose instance id is given: an instance id does not show the revision, so a `&REV_rrrr` id is checked against the node's hardware ids. The instance id prefix they match is derived from the bound hardware id, not from the VID and PID alone: `HID\VID_vvvv&PID_pppp&COL` for a whole-device id and `HID\VID_vvvv&PID_pppp&MI_nn&COL` for a function id, so that cleanup of one function never removes the collections of a sibling function bound to another driver. The function form is what the HID class is expected to make for a function node and is verified in the guest batch (11.2) before any release ships a function id. Before it removes anything, Setup verifies both: the collection's instance id begins with the derived prefix, and its component after the last backslash begins with the target node's `ParentIdPrefix` followed by `&`, as record 0002, section 22 and its reference helper (`src/wdm/test/guest/tdevinst.c`) match whole-device children today. When the target's `ParentIdPrefix` cannot be read, or no collection verifies, Setup removes nothing, re-enumerates nothing, and reports the manual step of section 22. Release 1 has whole-device ids only; its Setup and settings client owe the derivation and the verification for both forms, and a function-id case in their tests, as part of their own slices of record 0011; nothing else in their cleanup changes. What exists with this record is the reference helper and its host test (`src/wdm/test/guest/tdevinst.c`, `tdevid.h`, `src/wdm/test/tdevid.sh`).

The profile lookup, function selection, pass-through, groups, vendor transport and Wacom decoders land in release 2. New `src/core` files that no release 1 image links may be committed before release 1 ships; release 1's builds and checks must stay unchanged by them.

## 10. Systems

A cell names a route this record plans; it is claimed only when its reading is recorded (11.2).

| System | Function nodes | Vendor packet and Wacom profiles | Native presentation (8.5) | Readings owed |
|---|---|---|---|---|
| Windows 2000 | The system's composite parent | Yes | No (translate) | The descriptor a function node returns, the selection (5.1), the instance id form (7.2) |
| XP | `usbccgp.sys` | Yes | No (translate) | The same |
| XP x64, Server 2003, Vista | `usbccgp.sys` | Planned | No (translate) | Not in the guest batch of 11.2; not claimed until read, at the release gate matrix or a later batch |
| Windows 7 | `usbccgp.sys` | Yes | Yes, with `TouchNative` | The same, and the native descriptors under Windows 7's own touch and pen input |
| 98 SE | The system's composite parent, where it makes one | Yes | No | The same, under record 0002, section 25's qualification |
| 98 first edition, Me | As 98 SE | Not claimed | No | Follow record 0002's USB touch state for these systems (outside release 1); no reading is planned by this record until that state changes |
| 95 hosted, NT 3.1 to 4.0 hosted | rdc-usb-windows's per-function nodes (C6) | Yes, over its `usbd.sys` (C7) | No | C6 and C7 readings |
| DOS, Windows 1.x to 3.x | Waits on rdc-usb-dos (record 0002, section 6.5) | | | |

## 11. Tests

### 11.1 Host tests

- `src/core/touch/bind/test`: the table generator (columns, scopes, overlap rejection) and the lookup (numbered and `whole` before `any`, ranges, default); function selection against configuration descriptor fixtures (single interface; whole multi-interface refused; function node with a full and with a cut-down descriptor; an IAD around the served interface, served alone; alternate settings; vendor class; bulk endpoints; malformed and truncated lengths); the interpreter against a scripted device (required and optional steps, retries, read-back checks, stall, disconnect, bulk steps, recovery subsets on whole and function nodes); the default HID program against release 1's request sequences for the P14s descriptor and the CF-F3 descriptor.
- `src/core/touch/vendor/test` and `src/core/touch/wacom/test`: per decoder, synthetic packet streams built from the formats of section 8 (down, move, up, corners, split packets for the multi-packet families, skipped diagnostic packets, truncated, oversized and garbage reads), the normalised frames, and each start program against the Linux request values.
- Wacom: a protocol tablet that stays in mouse mode after six read-back mismatches, its pointer served through the engine's mouse path (8.4).
- The generator: a `whole` step required in a program on a numbered or `any` scope is rejected (4.4); a shipped id whose rows leave a `bcd` gap is rejected (4.1).
- The quirks: per flag, a descriptor and report fixture whose frames differ with and without it; the default profile's frames unchanged against the release 1 fixtures (`tp14s.c`, `tcff3.c`, `twtest.c`).
- Pass-through: descriptor fixtures with a keyboard and a consumer collection beside a touch screen in the same interface (with the keyboard's LED output report), with a Report ID set before the collection, with global state carried into a collection, with Push and Pop inside a collection and a Pop of state pushed outside it (refused), with a shared report id (refused), unnumbered (refused) and overflowing (refused); the parse-back comparison; the presented descriptor and its lengths; the forwarding of input, feature, input-report and output (LED) requests with the ids rewritten.
- Groups: forming from instance id pairs, refusal without evidence, two candidate partners, two identical serial-less tablets on two parents (no group across them), a member leaving, suspend, the arbitration sequences of 7.2 in both orders, a stationary touch contact that sends no report keeping ownership, the pen expiry after repeating reports, and the release of the giving-up member published before the first output of the new owner.
- Native descriptors: the three descriptors parsed back by `twhid.c` and the encoded reports for corner, pressure and tilt values.
- Planted faults for each new check.

### 11.2 Emulator readings (QEMU) and what each shows

New models in `qemu-models/hw/usb/` (QEMU device code, GPL-2.0-only beside the existing touch models), each with a test-only id of pid.codes' test range listed as a test-only line of `touch-ids.txt` and a test-only row of the profile table before the guest batch: 1209:0007, a vendor packet panel whose family is a property (eGalax with its start, 3M MicroTouch with its start, one single-packet family, and NEXIO on bulk pipes with its acknowledgements); 1209:0008, a composite device with a pen interface, a touch screen interface and a keyboard interface, with and without an IAD; 1209:0009, a Wacom protocol tablet with the mode switch and the read-back, as one device and as a pen and touch pair on two interfaces.

| Reading | Systems | Expected observation |
|---|---|---|
| Function node selection | 2000, XP, 7 x64, 98 SE; hosted 95 and NT 4.0 under C6 | Which descriptor the function node returns; the selection succeeds; the touch function under `RDCTOUCH.SYS` and the keyboard function under its own driver, both working after start, stop, unplug and replug, and after a reader recovery of the touch function |
| Reservation | The same | No other installer or the system's own HID INF takes the reserved function; the sibling function keeps its driver (3.4) |
| Collection cleanup | XP, 7 x64 | Binding or mode change of the touch function removes its `&MI_nn&COL` children only (9, item 3) |
| Vendor panel | XP, 7 x64, 98 SE; hosted 95 and NT 4.0 under C7 | Each family's start requests as the model logs them; pointer movement, tap and drag; NEXIO acknowledgements equal to packets, and the model's count of start steps out of order or missing and of acknowledgements nothing was owed at zero |
| Pass-through | XP, 7 x64 | On the composite model's touch interface carrying a keyboard collection: its keys reach the system and its LED output reaches the model; after a rebind (unbind, bind) and a mode change with the collection cleanup of section 9, item 3, the same; the overflow case presents the translated collections alone with the pointer working |
| Groups | XP, 7 x64 | The pen and touch pair forms a group; the arbitration in both orders; two identical tablets form two groups, not one across them; a member's unplug leaves the other working |
| Native presentation | 7 x64 | Windows 7 touch input with the single-contact and multicontact descriptors; pen input with pressure |

The readings run in one batch after the host tests and reviews pass. A route of section 10 with no reading recorded is not claimed in `docs/using/` or the README.

### 11.3 Checks of the repository

`src/include/touch_ids.py` holds the id list grammar and tags (3.2, 3.3); `check_ids.py` holds each INF's Models to its package subset; `gen_tbprof.py`, which arrives with the profile table in release 2, holds that table to the list (4.1); `tids.py` has the grammar, subset and reservation fixtures of 9, item 1; and `tdevid.sh` tests the cleanup derivation of 9, item 3. The text, provenance and names checks cover the new files.

### 11.4 Roadmap 8.16a

The CF-F3 is served by release 1's default path (record 0015) and needs nothing of this record. Its roadmap line says it depends on the 8.16 binding framework; that dependency is the release 1 grammar of section 9 only, and the line should say so (Q6).

## 12. Provenance

Each arriving file carries its records in its own arrival commit, under `docs/legal-provenance.md`:

- **Files ported from Linux v6.12** (`src/core/touch/vendor/tvendor.c`, `tvendor.h`, `tvstart.c`, `tvstart.h` from `usbtouchscreen.c`; `src/core/touch/core/twmtq.c` from `hid-multitouch.c`; the files of `src/core/touch/wacom/` from `wacom_wac.c`, `wacom_wac.h`, `wacom_sys.c` and `wacom.h`): each keeps the Linux file's copyright notices, carries the licence statement this section gives (GPL-2.0-only for the files of tasks 8.14 and 8.16, which include the Wacom ports; for task 8.17 as Q8 decides), names the Linux file and the functions taken, and has in its arrival commit a `NOTICE.md` row, a `docs/legal-provenance.md` entry with the SHA-256 of each Linux file it follows, and a `docs/provenance/source-files.tsv` row with the Linux paths and the file's own SHA-256 at arrival (the column the inventory keeps for every arrival). The upstream files say GPL-2.0-or-later; the GPL-2.0-only statement is the maintainers' rule for files that follow Linux, written into roadmap tasks 8.14 and 8.16; for task 8.17 it applies only if Q8 is answered (a). Under Q8 (a) the `AGENTS.md` and `docs/legal-provenance.md` exception is extended to files that follow a Linux source under the roadmap's rule; under (b) the task 8.17 ports change to GPL-2.0-or-later, and the 8.14 and 8.16 ports still need the same extension of the exception, which Q8 asks for in both answers. The first ports of this record and of records 0031 and 0032 arrived on the lane branch before their rows; the rows were added on the same branch before any merge, and Q7 asks the maintainers how that is settled. From then on each arrival carries its rows in its own commit; `hid-input.c`, `hid-core.c`, `hid-ids.h` and `hid-quirks.c` are read for usages and ids only.
- **Fixtures** (packet streams, descriptors) written here from the formats are GPL-2.0-or-later and say which Linux function's format they exercise; they copy no Linux code.
- **TOUCHWIN 1.0 files** (`twhid.c`, `descbuild.c`, `rdctouch.c`): their notices and rows stay; a change to one is a commit of its own that says why. Linux-derived code is not put into them; they call the ported files through a hook (4.2).
- **USBWIN 1.3.** No USBWIN file is planned by this record; a file taken later has its `NOTICE.md` and `source-files.tsv` rows with its `usbwin:src/` path and SHA-256, and files that say they follow Linux are not taken from it.
- **Files written here** (the table, the generator, the lookup, the interpreter, the tests) carry GPL-2.0-or-later. The profile table cites the Linux id tables in its `source` column.

## 13. Strings

No new Device Manager string: every binding shows the existing name of `RDCTOUCH.SYS`. The refusal and log texts "touch pad", "group not formed" and the pass-through fallback reason appear in the device report and logs, which users can save and read; they are drafts until the maintainers approve them, collected in the lane's draft list with the slice that adds them. Q1's option (a) needs Setup and client wording, drafted with that slice and held for approval.

## 14. Questions for the maintainers

- **Q1. Unlisted HID digitizers (USBWIN 1.3 floor, row U12).** Answered for touch pads: Setup recognises a USB touch pad by its HID touch pad collection and gives exactly that device to the touch pad driver (record 0034, section 4). For touch screens and pens it is answered the same way: Setup knows the device by its Touch Screen or Pen collection and gives it to `RDCTOUCH.SYS` (record 0002, section 25.8, which takes the place of the separate B2 record). The options as they were put: The parity gap needs a maintainer decision either way. (a) Recommended: Setup and the settings client offer, on 2000 to 7 and on 98 SE, to bind `RDCTOUCH.SYS` to an unlisted HID model whose descriptor has a Touch Screen or Pen application collection (B2). Because Windows binds by hardware id, such a binding is model-wide, and its admission, staging and removal need a design of their own: B2 gets its own design record before slice S8 is built, and is not offered until that record is agreed. That record must at least: bound the staged match as a shipped id is (4.1), with the revision-qualified id of the inspected unit (and `&MI_nn` on a function node); stage only after the inspected node passes function selection (5), the profile it would get, and the default program's start in a dry run, and withhold the offer when that cannot be shown; say that other layouts under the same revision and interface number are not qualified, and how the offer says so; identify the nodes a B2 binding owns by the staged INF on every sweep, present and non-present, so that nodes bound by a shipped INF are never touched; make removal a resumable sequence under Setup's progress record (record 0011) whose retry re-enumerates and clears references again, so that a unit arriving or returning between the sweeps and the INF withdrawal is handled, with the withdrawal route record 0011 uses (`SetupUninstallOEMInf` with flags zero on XP and later); cover units that took the binding through Plug and Play while Setup was not running; and carry the guest cases (two units, one unplugged at removal, one arriving during removal, an interrupted removal). Hosted 95 and NT 3.1 to 4.0 are outside B2; their bindings are rdc-usb-windows's hosted keys (C4). Windows 7 is offered only under the native policy. (b) Only listed ids are served, and the gap stays recorded in `docs/device-list.md`.
- **Q2. Pass-through (6.1).** (a) Recommended: in release 2, as section 6.1 says. (b) Keep dropping the other collections.
- **Q3. Native presentation (8.5).** (a) Recommended: Windows 7 only, with `TouchNative`, as record 0002 has native mode. (b) Also Vista and XP Tablet PC Edition for pens.
- **Q4. No new setting.** (a) Recommended: no profile-specific setting; a profile is the driver's choice, and a wrong row is a defect fixed in the table. (b) A `TouchProfile` override value in the device's driver key, written by the INF and documented in `docs/using/`.
- **Q5. Record number.** This record takes 0030 so that it does not collide with records drafted on other branches; it keeps its number when it merges.
- **Q7. Provenance of the first ports.** The first ports of records 0030, 0031 and 0032 arrived on the lane branch before their `NOTICE.md`, legal-provenance and inventory rows, which were added on the same branch before any merge. (a) Recommended: the maintainers squash each arrival with its row commit when they merge the branch, so that on the release branch every file arrives with its rows, as the rule asks. (b) The maintainers record an exception for these files in `docs/legal-provenance.md`.
- **Q8. The licence statement of the Linux ports.** Roadmap tasks 8.14 and 8.16 say that files following Linux carry the GPL-2.0-only statement; task 8.17's line does not, and `AGENTS.md` names the GPL-2.0-only exception only for files following a GPL-2.0-only source. (a) Recommended: add the same sentence to task 8.17's line, and extend the `AGENTS.md` and `docs/legal-provenance.md` exception to files that follow a Linux source under the roadmap's rule. (b) Files ported for task 8.17 carry GPL-2.0-or-later, as their upstream files do; the extension of the `AGENTS.md` and `docs/legal-provenance.md` exception for the 8.14 and 8.16 ports is made in either answer.
- **Q6. Roadmap 8.16a.** (a) Recommended: its line names section 9 of this record as its only 8.16 dependency. (b) Keep it under the whole framework.

## 15. Slices

Each slice is host-tested and reviewed; slices on separate files run in parallel. The guest readings of 11.2 run in one batch at the end.

| Slice | Content | Release |
|---|---|---|
| S0 | Section 9: the grammar, tags and reservation fixtures; record 0002's F3 and C5 text; the Setup cleanup derivation (with the Setup lanes) | 1 |
| S1 | `src/core/touch/bind`: the profile table, its generator and the lookup; function selection; the start-program interpreter and the default HID program; host tests | 2 |
| S2 | `RDCTOUCH.SYS` seams: Configure through function selection, the start program in place of the fixed `ProgramInput`, the profile in the device report | 2 |
| S3 | The vendor decoders of section 8.2 with their start programs and host tests; the vendor transport in `RDCTOUCH.SYS`; the QEMU vendor panel model | 2 |
| S4 | The hid-multitouch quirks (4.2) and their rows | 2 |
| S5 | Pass-through (6.1) | 2 |
| S6 | Groups (7) and the Wacom decoders (8.4); the QEMU composite and Wacom models | 2 |
| S7 | Native presentation (8.5) | 2 |
| S8 | Q1, if chosen: the B2 design record (Q1), then the offer and binding in Setup and the clients | 2 |
| S9 | The guest batch of 11.2 and the record of its readings; the `touch-ids.txt` rows of 4.3 | 2 |

## 16. What other repositories owe

- **F3 and C5 (record 0002, section 7)** read the grammar and tags of 3.2 and 3.3 and apply the reservation of 3.4: no offer, binding or re-binding of a node with a reserved hardware id through any match, while sibling function nodes stay theirs. Check, on each side: their reader against this repository's id fixtures, and the composite reading of 11.2.
- **C4 (record 0002)** stages hosted-driver keys only for ids tagged `hosted`, in the form the list gives them: a `&REV_rrrr` id is matched against the node's revision-qualified hardware id and binds only that revision.
- **C6 (rdc-usb-windows, new).** On 95 and NT 3.1 to 4.0 its hub gives each whole-device node the hardware ids `USB\VID_vvvv&PID_pppp&REV_rrrr` and `USB\VID_vvvv&PID_pppp`, makes a node per function of a composite device with the hardware ids `USB\VID_vvvv&PID_pppp&REV_rrrr&MI_nn` and `USB\VID_vvvv&PID_pppp&MI_nn` and an instance id that shows the common parent (7.2), accepts a function node's `SELECT_CONFIGURATION` naming its interface and returns that interface's pipe handles (5.1), and its installer writes the hosted-driver keys of `RDCTOUCH.SYS` for the `hosted` `&MI_nn` ids. Check, on that side: the composite model (1209:0008), the touch function under `RDCTOUCH.SYS` and the keyboard function under its own driver; and two revisions of the same model and interface, of which only the listed revision binds.
- **C7 (rdc-usb-windows, new).** Its `usbd.sys` serves, for a hosted minidriver, vendor and standard control requests to the device, the interface and an endpoint, and bulk IN and OUT transfers, beside the URB functions of C3. Check: the vendor panel model (1209:0007) with the eGalax and 3M start programs and the NEXIO bulk start and acknowledgements on 95 OSR2 and NT 4.0.
