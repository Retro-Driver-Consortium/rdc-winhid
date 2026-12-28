<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0016: The device report: descriptors, binding, calibration and the saves from the status program

Status: Proposed. The maintainers answered questions 1, 3, 9 and 11 of section 14. The other questions each have a recommended option. The maintainers approved the user-visible strings in section 12 and the strings list of slice R1b. No code is written until this design is agreed.

## 1. What this record decides

The maintainers asked that winhid's own tools save, as one local file, everything a maintainer needs about the keyboards, pointing devices, touch screens and pens in a problem report, so that no user has to be asked for Linux commands again. Two field dumps had to be obtained that way, from the ThinkPad P14s Gen 1 and the Panasonic CF-F3, and they set the bar: USB ids and descriptors, the raw HID report descriptor and its parse, the ACPI ids, the SMBus and PS/2 identities, the bus path, and what each driver made of them. A field report usually arrives for one of three cases, and the report covers each: a device that failed to start, a device that no winhid driver binds, and a machine on which winhid found nothing.

Records 0006 and 0007 (section 10) already give the report, the snapshot and the quick save of `RDCHCF32.EXE`. Record 0011, section 3.4, gives their privacy rule. This record extends them; it does not add a second report. It decides:

1. What the report holds, in which order, per device and transport (section 4). This includes the raw descriptors with their parse and the findings drawn from them (section 4.3), the last refused start of each driver (section 4.7), the USB devices winhid does not serve (section 4.8) and the platform inventory (section 4.9).
2. How the drivers supply it: new typed blocks in the existing Get snapshot answer (805h), a driver-scope snapshot and one capability bit (section 5). No new control function is added.
3. What each system and driver can supply (section 6).
4. The layout rules: plain text, the same layout on every system, a stable order for diffing, and a bounded size (section 7).
5. The privacy rules that change (section 8).
6. Where the saves are reached: `RDCHCF32.EXE`, `RDCHCFN.EXE`, the status programs of record 0013, and the DOS and Windows 3.x clients (section 3).
7. The code structure (section 9), the tests (section 10), the slices (section 11), the strings (section 12) and the amendments (section 13).

## 2. What exists and what is missing

| Wanted (from the field dumps) | Today | This record |
|---|---|---|
| USB VID, PID, bcdDevice, interface class, and endpoints with max packet and interval | Windows' view gives the hardware id only. RDCTOUCH keeps the device and configuration descriptors but answers no snapshot | RDCTOUCH, and every winhid USB HID minidriver, serves them as snapshot blocks. For USB devices winhid does not serve, the client reads them through the hub (section 4.8) |
| The raw HID report descriptor, in hex | Nowhere. RDCTOUCH keeps it; RDCHID.VXD drops the I2C one after start | Every winhid HID driver keeps it and serves it as a block. For other USB devices it is read best effort through the hub |
| The descriptors of a device whose start was refused | Lost: RDCTOUCH frees them at teardown, and on 2000 to 7 the image may unload | The driver captures its last refused start and serves it at the driver scope. RDCTOUCH and RDCHIDI also keep it in the registry beside the refusal record (section 4.7) |
| The parse: collections, usages, ranges, report sizes, features | Nowhere | The client parses the bytes with one shared decoder (section 4.3) |
| The descriptor the driver presents to the HID class (RDCTOUCH translate mode) | Nowhere | A block of its own beside the device's |
| A report longer than the endpoint (P14s: a 116-byte report on a 64-byte endpoint, read as 128 bytes) | Not visible | A finding line drawn from the descriptors and the reader's buffer (section 4.3) |
| ACPI `_HID`, the `_CID` list, `_STA`, the path; the PS/2 mouse node's vendor id (P14s `LEN2068`) | One 16-byte PNP id and the path, only for devices winhid took | A driver-scope platform inventory from the platform's ACPI reader and winhid's probes, also for nodes winhid did not take (section 4.9); `_CID` in the identity block |
| The SMBus controllers and the addresses probed (P14s: RMI4 at 2Ch) | Refusal values only | The inventory lists each controller and each probed address with its outcome |
| PS/2 identity (Synaptics, ALPS, ELAN, TrackPoint) and the TrackPoint behind RMI4 F03 | Snapshot blocks 1 to 5, in the snapshot files only; F03 not named | In the report. The F03 pass-through device's own PS/2 identity is an inventory entry |
| The PS/2 keyboard identity (P14s: AB83h) | Nothing | An inventory entry where the driver owns the keyboard port (section 4.9) |
| The USB route: port path, parent hub, host controller, and the stack serving it | Nothing | Read by the client from Windows' parent chain (section 4.8) |
| Serial pointer port and protocol | Nothing | A serial block (section 5.2) |
| The binding: which winhid driver, its version, its file hash | File name, version and start type | Adds the SHA-256 of the file, the build id the running driver reports and the file's build id |
| Touch calibration state | Nothing in the report (record 0011, 3.4 allowed presence only) | The status rows, the store's health, and the fit in force with its terms (maintainers' answer to question 3) |
| Platform pairing: platform driver version, interface version, capability word | Refusal values 24 and 25 only | A driver-scope platform block |
| HID devices Windows serves (not winhid's) | Hardware id and status | Their HID class parse through `HID.DLL`, and for USB devices their USB descriptors through the hub (sections 4.4 and 4.8) |

## 3. Where it lives

One writer: the report and quick save code of `RDCHCF32.EXE` (record 0007, section 10), moved so that every client builds the same text (section 9). The status programs start that writer; they do not carry a second copy.

| System | Window and menu | One-shot command | Status program entry |
|---|---|---|---|
| 95, 98, Me; 2000 to 7; NT 3.51 and 4.0 | `RDCHCF32.EXE`, File menu: `Save Report...` (Ctrl+S), `Save Snapshot...`, `Quick save (report + snapshot)` (record 0007, 10.2, approved) | `RDCHCF32 /report <file>`, `/snapshot [<folder>]`, `/quicksave` | `RDCHMON.EXE` tray menu and its fallback window: `Quick save (report + snapshot)`, and `Diagnostics`, which opens the `RDCHCF32` window (record 0013, section 4; question 8) |
| NT 3.1 and 3.5 | `RDCHCFN.EXE` window, File menu as above | `RDCHCFN /report <file>`, `/snapshot [<folder>]`, `/quicksave` | `RDCHMON.EXE` status window: the same two items, using `RDCHCFN` |
| Windows 3.x enhanced mode | `RDCHCFGW.EXE`, File > Save Report | `RDCHCFGW /REPORT [dir]` | `RDCTHLPW.EXE` window menu: `Save Report`, which starts `RDCHCFGW /REPORT` into its default folder |
| Windows 3.x real and standard mode | `RDCHCFGW.EXE` as above | as above | `RDCHCFGW /STATUS` window menu: `Save Report` |
| DOS; Windows 1.x and 2.x after exit | `RDCHCFG.EXE` Devices screen, `F5 Save report` (record 0006, 12, approved) | `RDCHCFG /REPORT [dir]`; also in a 9x or 3.x enhanced-mode DOS box, through the V86 entry (record 0013, 3.2) | none (`/STATE` prints a token only) |

**The quick save from a status program.** `RDCHMON` starts `<client> /quicksave` from its own installation folder, with no window. It uses `RDCHCFN` on NT 3.1 and 3.5 and `RDCHCF32` on NT 3.51 and later and on 95, 98 and Me. Standard output is an anonymous pipe. Standard input and error go to NUL when it can be opened and otherwise have no handles. The client writes the saved folder followed by CRLF to redirected standard output (record 0007, 10.1).

The worker moves from idle to running, then to done or timed out. The pipe carries one nonempty path that fits in `CF_PATH` including its terminator. The worker removes CRLF or LF and also accepts a path that ends at process exit with no line ending. A missing or oversized path on exit 0 is a failure. The worker posts completion to the window thread, which owns and displays the result text. The slot returns to idle after the process is signalled:

- On the tray, a balloon on Windows 2000 and later or on 9x when the running shell supports it. Otherwise the result appears in the status window.
- Exit code 0 with a valid path gives `The report is saved in %s.` (record 0006, 12). Exit codes 1 and 2, a start failure or a timeout give `The files could not be saved.` (record 0007, 10.5). Exit code 3 gives the incomplete note.

One quick save runs at a time. The menu item is grey while it runs. The worker waits in short steps and reads only available pipe bytes. After 10 minutes or a Setup quit request the worker calls `TerminateProcess` and closes the pipe immediately, without another worker wait or pipe read. An outstanding device request may delay child exit, and a timed-out child takes the save-failure path. The tray keeps the process handle and refuses another save until the process is signalled. It closes the handle when signalled or at exit. The save stages the folder as `<name>.TMP` and the archive as `<name>.zip.tmp`, then publishes the final names after writing and closing the files. A kill between the two publication renames can leave the complete final folder beside its staged `<name>.zip.tmp`. The next save sweeps that staged archive. A final-named ZIP is published only after it is complete. If the folder rename fails, the save tries to remove its staging folder, the files in it and its staged ZIP, touches no final-named item and fails, so the Documents fallback runs. An item held open by another program stays for the next sweep. If only the archive is missing, because the staged ZIP could not be written or its rename failed, the save tries to remove the staged ZIP, ends the README and the report, where they were written as complete, with `Some parts could not be saved.`, and returns the incomplete result. A complete report gets the same line when a snapshot or the README is missing, because the incomplete message points to the end of the report. Each line is written with the file open without sharing, so no reader sees part of it while it is written. After a failed write the save tries to cut the file back to its old end; if that also fails, part of the line can remain. Opening is tried ten times, 100 ms apart, while another program holds the file. A file still held then keeps its old text, and only the result reports the missing part. A killed save can leave a staging item (and the user is told `The files could not be saved.`). Before staging in either Reports location, the next save removes abandoned timestamp-named staging folders and their files and staged ZIPs in that parent. An exclusive temporary lock per timestamp protects both staged items until publication finishes. The sweep explicitly deletes an abandoned lock after closing its exclusive handle because 9x can leave the lock on disk. Cleanup skips in-use or undeletable items and preserves published and unrelated names. The host fixture checks both parents, live and undeletable items, and rejected cleanup mutations. On 95, 98 and Me the Settings window also starts the hidden child and uses the same bound. Closing Settings signals the worker to cancel and closes the window after the worker ends. On NT the Settings window saves in process. A synchronous Windows 98 SE or Me device call cannot be cancelled inside the client, so the parent terminating the child at the limit is its only bound.

**Where the quick save writes on Vista and 7.** `RDCHCF32.EXE` and `RDCHCFN.EXE` carry an application manifest that declares `requestedExecutionLevel` `asInvoker` (as record 0013, section 4 already requires for `RDCHCF32`). Windows therefore does not virtualize their writes. An unelevated child cannot write under the installation folder in `Program Files`, and so saves in the documents folder (record 0007, 10.5), where the user can see the files. R1 added the RDCHCF32 manifest. R5 adds the RDCHCFN manifest with the same subsystem version as before. The build reads back both manifests.

**A key for the quick save** (maintainers' answer to question 9). When the pointing device fails, the keyboard is what is left. `RDCHMON` registers one global key when the per-user setting `QuickSaveKey` is not 0. The values are:

- 0: off, the default.
- 1: Ctrl+Alt+F12.
- 2: Ctrl+Shift+F12.
- 3: Ctrl+Alt+F10.
- 4: Ctrl+Alt+F9.

It is a per-user setting (`src/include/rdchset.tsv`, documented in `docs/using/status.md`). RDCHMON reads it at startup and on settings changes and unregisters the key on exit. The setting applies to 95, 98 and Me and to NT 3.1 through Windows 7. The Settings control is in the RDCHCF32 and RDCHCFN main windows. It writes the selected DWORD to the per-user settings key and uses the existing WM_SETTINGCHANGE refresh path. When registration fails, the status window detail shows `Another program uses this key. Choose another in Settings.` once. Windows 3.x and DOS have no key.

Nothing is sent anywhere. Every save is the user's own action into a local file or folder (record 0006, 6.4).

## 4. What the report holds

### 4.1 The parts, in order

This replaces the part list of record 0007, 10.3. Each part is on the disk before the next is read (unchanged), and nothing is written twice.

1. **System.** As record 0007, 10.3, part 1: program version, system version with service pack and architecture, SMBIOS maker, model and BIOS version, time, minutes since start, what made the report, and each driver's log level.
   Read each available source's live level from a log header before asking
   for full logs. Use the registry value when the driver supplies no
   level. An available source without a readable level is labeled unreadable.
2. **Devices.** As record 0007, 10.3, part 2: Windows' entries with status, problem code and upper filters, and winhid's devices with state, reason and evidence. Then the **status rows** of record 0013, 3.1, decoded per source: id, kind, state, reason, fit required, calibration valid and capabilities; an unavailable source and its reason; and whether activity was withheld from this caller.
3. **Device detail** (new; section 4.2). One block per device winhid lists, in the order of section 7. Then the HID devices Windows serves (section 4.4).
4. **USB devices winhid does not serve** (new; section 4.8).
5. **Platform inventory** (new; section 4.9).
6. **Refusal records.** As record 0007, 10.3, part 3. Each refused start that a driver captured (section 4.7) follows the refusal record it belongs to.
7. **Drivers.** As record 0007, 10.3, part 4, adding for each driver:
   - the file's size and SHA-256 (section 4.6);
   - the build id the running driver reports beside the file's version and build id, with a line when they differ (the file was replaced and the system not restarted);
   - its capability word, decoded;
   - the driver-scope platform and driver blocks (section 5.3);
   - its log, written once.
8. **Settings.** As record 0007, 10.3, part 5.
9. **Calibration store** (new; section 4.5).
10. **Coexistence.** As record 0007, 10.3, part 6.
11. **Setup log.** As record 0007, 10.3, part 7 (`Setup log unavailable.` until task 5.8).
12. `End of the report.`, with `Incomplete:` and the missing parts where there are any.

The volatile lines stay where they are: the time, minutes since start, uptime stamps in logs, transfer counters and activity bits. Everything else is a function of the devices and the installation, so two reports of the same machine differ only where something changed.

### 4.2 Device detail

Each device's block starts with one heading line, `Device <k>: <driver image> index <n>, <transport>`, where k follows the snapshot set numbering of record 0007, 10.4. The sub-parts follow in a fixed order, each only where the transport has it. A missing sub-part is never left out silently: it shows `not kept by this driver` or `not read on this system`.

1. **Identity.**
   - Transport and route.
   - USB: VID, PID, bcdDevice, interface number, and class, subclass
     and protocol, followed by the verified USB route (4.8 and 11.1).
     Windows USB location and PCI location are separate fields.
     Missing PCI evidence does not suppress the port path, PCI ID
     or controller service supported by independent evidence.
   - I2C: bus address, speed and HID descriptor register.
   - SMBus: address.
   - PS/2: aux port and interrupt.
   - Serial: port base, interrupt and line settings.
   - The ACPI `_HID`, the `_CID` list, `_STA` and the path. On Windows 95,
     98, Me, Windows 3.x and DOS, block 10's `_CID`, `_STA` and ACPI path
     are `pending platform interface` (the platform ACPI identity request,
     record 0009 slice L). The pinned interface gives I2C candidates a
     `_HID` and an ACPI name segment. The segment identifies a candidate
     internally.
   - The PCI location and id of the host controller (I2C, SMBus) or of the companion.
   - The companion pairing: a pad's PS/2 side and its SMBus or I2C side (record 0006, section 5).
2. **Binding.**
   - The winhid driver and its version, with the device's state and reason.
   - The collection the driver bound: application usage page and usage, and Report ID.
   - The mode: translate, native, absolute mouse or pad.
   - The contact layout it found: the count, and the fields found with their bit offsets and sizes.
   - The length of its read buffer.
   - What it ignored: vendor and unused collections.
   - For a USB touch function whose driver keeps block 26, a **Profile** sub-part follows: the row that serves it (ids, interface, class, decoder, start program, quirks, source), what the device sends, and for a vendor packet panel its counters and the controller firmware. A driver without the block adds no line, because the block came after the drivers that already answer.
3. **USB descriptors.** The device descriptor and the whole configuration descriptor, each decoded field by field, then in hex. The decode covers interfaces, the HID class descriptor, endpoints with address, type, max packet and interval, and any other descriptor by type and length. String descriptor indexes are shown; no string is read (question 6).
4. **HID descriptor** (HID over I2C). The 30 bytes decoded, then in hex.
5. **Report descriptor.** Its length as read and as declared, then the hex, the item list, the report table and the findings (section 4.3).
6. **Presented descriptor.** Where the driver gives the operating system's HID class a descriptor of its own (RDCTOUCH translate mode): the same content as sub-part 5.
7. **Features read at start.** Each feature report the driver reads by design (Contact Count Maximum, Device Mode, Pad Type and the like): Report ID, usage, length, bytes, and the result of the request.
8. **Protocol state.** The decoded PS/2, SMBus (RMI4 or ELAN) and serial blocks (record 0007, 10.4, and section 5.2): identity and capability queries, model and mode bytes, the RMI4 page description table, the function list and F03 pass-through, the 8042 status and the host controller registers.
9. **Transfers.** The driver's counters (section 5.2, block 18). A device with a keyboard collection has none (section 8).
10. **Calibration in force.** The fit the driver applies (section 4.5).
11. **Reports.** The last 16 reports of the device's pointer and touch collections (block 25), or packets for PS/2 and SMBus (blocks 5 and 9), at log level 2 only, under record 0011, 3.4's level 2 rule. Never a keyboard report and never a report of a collection shared with a keyboard (section 8).

### 4.3 The descriptor parse and the findings

One decoder, `src/core/diag/hiddump.c`, turns the bytes into three listings. It is written from the HID 1.11 specification (sections 6.2.2 and 6.2.2.4 to 6.2.2.8) and the HID Usage Tables. It reads only the bytes it is given and is not the drivers' parser, so a fault in a driver's parse shows as a difference between the binding (4.2, part 2) and this listing. The same decoder reads the descriptors of sections 4.7 and 4.8.

- **Item list.** One line per item, holding:
  - the byte offset;
  - the item's bytes;
  - the item name and its value, indented by collection depth (`0000  05 0D        Usage Page (Digitizers)`).

  Indentation stops at depth 8; deeper items carry their depth as a number. Long items are listed by tag and length, with their data on continuation lines of 16 bytes. Usage names come from a fixed table for the pages winhid handles (Generic Desktop, Digitizers, Button, the Consumer usages of the pointer pages, and the vendor range as `Vendor FFxx`). The number is always printed (question 10).
- **Report table.** For each report type (Input, Output, Feature) and Report ID: the total length in bits and bytes, counting the id byte when the descriptor uses ids. Then one line per main item field, holding:
  - bit offset, size and count;
  - usage or usage range;
  - logical and physical minimum and maximum;
  - unit and exponent;
  - the flags: Data or Constant, Array or Variable, Absolute or Relative, Null.

  The collection path (`Digitizers.Touch Screen > Digitizers.Finger`) heads each run of fields.
- **Findings.** Lines that state what a maintainer would otherwise work out by hand:
  - F1, a report longer than the interrupt IN endpoint's max packet: `Input report <id> is <n> bytes; the interrupt IN endpoint carries <m>: one report takes <t> transfers.` For the P14s this is 116 bytes, 64, two transfers.
  - F2, a report longer than the driver's read buffer (from the binding): `The driver reads <m> bytes; input report <id> is <n> bytes.` Where the buffer is a whole number of packets covering the report, the line instead says so: `The driver reads <m> bytes (<t> packets) for input report <id> of <n> bytes.` For the P14s this is 128, 2 and 116.
  - F3, the descriptor is shorter than declared, or cut at the kept limit.
  - F4, parse faults:
    - unbalanced collections;
    - a Pop without a Push;
    - an item that runs past the end;
    - report size times count above 65535 bits;
    - Report ID 0;
    - ids used in one report and not in another;
    - a main item outside any application collection.
  - F5, more contacts declared than the driver serves: `10 contacts declared; the driver serves <n>.`
  - F6, the digitizer facts that decide the driver's path: no Contact Count Maximum feature, no Device Mode (Input Mode) feature, no In Range usage, and whether a pen collection is present.
  - F7, observed vendor collections and the binding's aggregate ignored-collection count, when known.

**A cut descriptor.** When block 12 says the bytes were cut at the kept limit (section 5.2), only F3 is judged. F1, F2, F4, F5, F6 and F7 are not judged, because the cut makes them false; the report says `After the cut, not judged.` once. The item list and the report table stop at the cut.

The decoder's state is bounded: 16 collection levels, 8 Push levels, 64 report IDs per type, 512 fields, 64 application collections and 128 local usage entries per Main item. Beyond each bound it lists the remaining items and records a parse fault (F4). It streams the item list and keeps only the local usage entries for the current Main item.

### 4.4 HID devices Windows serves

On 98, Me and 2000 to 7, the report lists the HID collections Windows has, whatever driver serves them, where `HID.DLL` and SetupAPI's device interface functions load. They are loaded at run time, like `COMCTL32`, so the import list of record 0007, 10.7 is unchanged. The device is opened with no access rights and shared read and write, which the HID class allows for keyboards and mice too; on 98 and Me this is owed a guest reading (section 10).

- **Input collections** are listed in full: Generic Desktop pointer, mouse, joystick, game pad, keyboard, keypad and multi-axis; Digitizers; and Consumer Control. Each entry holds:
  - the VID, PID and version (`HidD_GetAttributes`);
  - the capabilities (`HidP_GetCaps`);
  - the link collections;
  - value capabilities: usage, Report ID, link index, bit size, count,
    logical and physical ranges, and units;
  - button capabilities: usage or usage range, Report ID and link index.
    The public `HIDP_BUTTON_CAPS` supplies usage ranges and has no report
    size, report count, numeric logical or physical bounds, or unit fields.
    Keep both ends of a usage range and omit bit offsets;
  - the hardware id, without its instance part.
- **Other HID collections** (security keys, power devices, vendor collections) are counted by usage page and not listed (section 8).

The HID class gives programs neither the raw report descriptor nor bit offsets, so F1 and F2 cannot be judged from this part. For USB devices, sections 4.8 and 11.1 govern descriptor disclosure. On 95, NT 3.x and NT 4.0 there is no HID class outside rdc-winwdm's hosted stack, and the part says `not read on this system`.

A verified winhid-owned HID class collection is listed by its hardware ID.
Use `see Device <k>` when its ordinal is verified and stable under 11.1,
or section 12's `The matching Device entry could not be identified.`
when the reference is withheld.

### 4.5 Calibration

Three views, so a disagreement between them is visible:

1. **The status rows** (part 2): fit required and calibration valid, for each screen and pen row.
2. **The fit in force** (device detail, sub-part 10), from the driver's calibration block (section 5.2, block 22). It shows:
   - mode and number of points;
   - the rotation it is bound to;
   - the fit's integer terms (maintainers' answer to question 3);
   - whether the record's CRC is valid.
3. **The store** (part 9). The stores are those of record 0013, section 7:
   - `HKLM\Software\RDC\WinHid\Calibration\<id>`, for RDCHID.VXD and for RDCTOUCH on 98 and Me (record 0013, section 7.4);
   - the owning service's `Parameters\Calibration\<id>`;
   - on NT 3.1 to 4.0, `Services\WDMHOST\Drivers\RDCTOUCH\Parameters\Calibration\<id>`;
   - on 95, `Parameters\Calibration\<id>` in each live USB or HID devnode's
     `Services\Class\<class>\<nnnn>` software key with `NTMPDriver=RDCTOUCH.SYS`.
     The report lists each candidate store because the registry does not
     identify the first devnode that supplied DriverEntry's RegistryPath;
   - the modern serial key `HKLM\Software\RDC\WinHid\Serial\Parameters\Calibration\<id>` owned by the RDCHMON machine agent;
   - the DOS and 3.x `RDCHID.INI` tuple and `TouchCalData`.

   Each binding is read with the store's own read-only validator (`src/core/store`; there is no second reader). The report shows:
   - whether canonical and backup are present and valid;
   - whether the binding is damaged, and how (the validator's result code);
   - mode and points;
   - the fit's terms;
   - whether the CRC is valid;
   - whether the store's revision is the same as the driver's, or differs.

   The producer uses its own binding and store within its authorization
   boundary to compare the canonical record's revision with the one in force.
   It computes the state at passive level, outside spin locks, with the
   binding ID and state rule of record 0013 section 7.4: 0 when the device has
   no binding, its route has no RDC store (DOS and Windows 3.x producers until
   they can read the store), or its reads did not settle or raced a new fit, 1 or 2 by revision when there is a valid canonical
   record or no saved record at all, and 3 when the saved calibration could not
   be checked.
   The client reads the stores independently for health and fit terms, with
   completeness reported per owner and store kind. It prints the comparison
   from block 22. A different revision gives the line
   `The saved calibration is not the one in use.` Unknown state (including an older
   block length) gives `The saved and in-use calibrations could not be compared.`
   State 3 gives `The saved calibration could not be checked.`
   A matching revision adds no line.

   A binding is named by its position in the store (`binding 1`).
   If the displayed fit comes from the backup, the report labels it.

Reading the store takes no lock and writes nothing. A store that changes
during a read is read once more and is then shown as changed while read
if it changes again. On DOS, RDCHCFG /REPORT skips the startup journal
recovery of record 0013, section 8, and reports a pending journal as the
validator finds it.

**Never exported** are the CRC value, revision numbers, binding identity,
tokens, key names and capture samples (record 0013, section 10, as amended
in section 13).

### 4.6 The binding and the hash

The client hashes each winhid image it lists (the drivers, `RDCHMON`, the clients and `RDCTAPI`) with SHA-256. The code is this repository's own, follows FIPS 180-4, and is host tested with the FIPS example vectors. It hashes the file the system loads the image from:

- **NT:** the service's `ImagePath`, in each of its forms:
  - `\SystemRoot\...`;
  - a path relative to the Windows folder (`System32\drivers\...`);
  - `\??\<drive>:\...`;
  - an absent value, which means the default `System32\drivers\<service>.sys`.
- **x64 Windows (XP x64, Vista x64, 7 x64):** the 32-bit client turns file system redirection off for the open (`Wow64DisableWow64FsRedirection` and `Wow64RevertWow64FsRedirection`, found with `GetProcAddress`, so the import list is unchanged) and turns it back on at once. This is how it reads `System32\drivers` rather than `SysWOW64\drivers`. Whether the client runs under WOW64 is decided with `IsWow64Process`, also found with `GetProcAddress`. Between Disable and Revert the thread only opens the file: no DLL is loaded and no function that may load one is called, because with redirection off `HID.DLL`, `COMCTL32` or SetupAPI would load from the 64-bit folder and fail. The hash and version are read from the open handle after Revert. Platform images use the same handle-based version lookup with hashing disabled. When the client runs under WOW64 and Disable fails, the file shows `<unreadable>`; the redirected file, which can be a different file with the same name, is never hashed.
- **9x:** the VxD's `StaticVxD` or `SYSTEM.INI` registration, or the
  `DevLoader` of a class key referenced by a live hardware node. The
  same live association locates RDCTOUCH through `NTMPDriver` on 95, 98
  and Me. For a bare name, 98 and Me use `<windows>\SYSTEM32\DRIVERS` as
  NTKERN does. On 95 the host looks in that directory first, then
  `<windows>\SYSTEM`. VxD version resources are read from the open image's
  LE resource extent. Unresolved images are reported as unreadable.
- **DOS:** a CONFIG.SYS driver has no environment block. The resident (`RDCHDRV.SYS`) therefore records its own path from the `DEVICE=` line at initialisation (at most 80 bytes), and serves it in block 21. Modules record the path they were loaded from.

The report prints the file name and the hash, never the folder. The hash names the build exactly, and the release's `SHA256.TXT` holds the same values. Each image also carries a build id: the first eight hexadecimal digits of the commit it was built from, written by the build into a generated header. The id is placed in the image's version resource where the format has one (NT, WDM, VxD and the Win32 and Win16 programs), and is reported by the running driver in block 21. A rebuilt file with the same version is therefore still told apart. A file that cannot be read shows `<unreadable>` and marks the part incomplete.

### 4.7 The last refused start

A device whose start a driver refuses is the device a report is most often for. Each HID producer captures its last refused start:

- the identity block;
- the USB device descriptor and configuration descriptor (up to 1024 bytes);
- the HID descriptor (I2C);
- the report descriptor (up to 4096 bytes);
- the refusal step, reason and detail.

This is block 23 at the driver scope (section 5.3). On 2000 to 7, Windows may unload an image whose every start failed (RDCTOUCH, RDCHIDI; record 0008, section 6). There the capture is also written, at passive level and before the start request completes, as one bounded `REG_BINARY` value, `RdcHidRefusedStart`, beside the refusal record:

- RDCTOUCH: in the device's driver key, beside `RdcHidRefusal`. The same applies to the 98 and Me build, whose image also unloads.
- RDCHIDI: in `Services\RDCHIDI\Diagnostics`.

The value holds a snapshot answer (`RHSN`, flag `RDCH_SN_F_REFUSED`) with the blocks above: the 32-byte header, one 8-byte block header and block 23 of at most 8192 bytes, so the value is at most 8232 bytes. Each refused start of the same device replaces it. A start that succeeds deletes it on 2000 to 7. On 98 and Me, where the WDM 1.0 RDCTOUCH image runs under NTKERN, a start that succeeds empties a nonempty value and leaves an empty or absent value alone. The client treats a zero-byte value as absent. Uninstall removes it with the key (record 0008, section 6).

RDCTOUCH clears the live block when its owning device completes a successful start.
A capture write retries up to three times, 100 ms apart, for
`STATUS_INSUFFICIENT_RESOURCES`, `STATUS_NO_MEMORY`, `STATUS_DEVICE_BUSY`,
`STATUS_IO_TIMEOUT`, `STATUS_REGISTRY_IO_FAILED` or `STATUS_RETRY` from opening
the key or writing the value. A failed clear is retried by the worker up to
three times. The first worker attempt runs when Start wakes it, with 100 ms
between attempts. Stop makes a final clear if one is still pending.
The level 1 log line is `refused-start capture %s failed, status %8x`.

The client reads the capture both from the driver and from the registry. The live one wins when both describe the same event for the same owner.
A saved capture can match only a refusal read from its own registry key.
I2C matches use the start step, reason, details, uptime, ACPI path, HID and
bus address. Coalescing a saved and live record also requires the same
controller location. Ambiguous captures are shown independently. The report shows the capture, decoded through section 4.3, under its refusal record in part 6. The VxD, `RDCHID.386` and the DOS resident do not unload on a refused start and keep the capture in memory only.

### 4.8 USB devices winhid does not serve

On 98 SE, Me and 2000 to 7, the client reads USB devices through Windows' USB hub driver. This route needs no driver of winhid's on the device:

1. Host controllers are found as `\\.\HCD0` to `\\.\HCD9` and, on XP and later, through the host controller device interface.
2. The root hub is reached by name (`IOCTL_USB_GET_ROOT_HUB_NAME`), and each external hub by its connection name.
3. For each port, `IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX` (the non-EX form on 98 SE, Me and 2000) gives the device descriptor, the speed and the open pipes' endpoint descriptors.
4. For devices that pass the HID-evidence or device-class gate in 11.1, `IOCTL_USB_GET_DESCRIPTOR_FROM_NODE_CONNECTION` with type 02h reads the configuration header and then the selected configuration.
5. The same request with type 22h, `wIndex` set to the interface number and the length from the HID class descriptor's `wDescriptorLength`, is best effort and only for eligible unserved interfaces. The DDK hub path uses the device recipient (HID 1.11, 7.1.1). See 11.1 for the connection states, exact buffer contract and error handling.
6. No string descriptor is requested (question 6).

**Which devices are listed:** section 11.1 specifies the ownership and
disclosure gates. A permitted input application may qualify an unserved
HID interface for validated device and configuration data. HID class
fallback requires a verified association to that same physical node
and interface. Only a complete, permitted report parse allows report
descriptor details. VID/PID membership in winhid's ID lists separately
permits validated USB identity and route. Other known collections are
counted by usage page; unresolved interfaces count as `usage unknown`.
Verified served interfaces link to their Device entries. Section 11.1
specifies which findings can be produced by each source.

**The USB route,** for these devices and for winhid's own (sub-part 1 of 4.2), is read from Windows' parent chain:
- the port path as hub port numbers;
- the parent hub;
- the host controller's PCI id and location;
- the stack serving the controller, by its service name: Microsoft's `usbuhci`, `usbohci`, `usbehci` or `usbxhci`; an RDC controller driver; or rdc-winwdm's hosted stack on 95 and NT 3.1 to 4.0.

Location text is kept only in the `Port_#nnnn.Hub_#nnnn` form.

**Access.** The hubs are opened as Microsoft's USB view sample opens them. Whether an unelevated user on Vista and 7 may send these requests is owed a guest reading. Where Windows refuses, the part says `Windows refused this request without administrator rights.` and the rest of the report is unaffected.

**98 SE and Me.** The Windows 98 DDK's USB view sample uses the same `\\.\HCDn` route and the same requests. The part is built the same way there. On 98 SE, a guest reading with a USB mouse served by Windows found the hub driver answering every request of the route: the controller key, the root hub name, the hub information, the non-EX connection information with its pipe, the device key and both type 02h configuration reads. The type 22h report descriptor request failed with ERROR_CRC and no data (11.1, step 6). That reading ran the earlier key check, which reported both key replies as malformed (11.1, step 4); the current client's report on 98 SE is not yet read in a guest. Still owed: on 98 SE, the mouse rerun with the current client and the RDCTOUCH and CF-F3 touch cases; on Me, the mouse, RDCTOUCH and CF-F3 touch reruns with the client that attributes children through their parent's driver key. Until each is read, the part on those systems says what was refused.

**95, NT 3.x and NT 4.0.** USB is served by rdc-winwdm there. Its hub route is not this record's to assume, so the part says `not read on this system`. RDCTOUCH under rdc-winwdm still serves its own devices' descriptors (block 14 and 15).

A controller under one of RDC's own USB stacks that does not answer these requests is shown as not answering. The report does not name another tool.

### 4.9 The platform inventory

On Windows 95, 98, Me, Windows 3.x and DOS, block 24's ACPI input-node
entries are `pending platform interface` (the platform ACPI identity
request, record 0009 slice L). The candidate rows and locally known
nodes form a partial inventory. The driver-scope snapshot sets
`RDCH_SN_ACPI_PARTIAL` (flag bit 16) and uses `RDCH_UNKNOWN` for an
unavailable candidate `_CID` count, `_STA` or path index. A zero
`_CID` count denotes a known empty list. A started I2C row shows its
resolved interrupt or polling. Block 20 counts the current controllers
announced to this client and those for which it holds references.

The report also covers machines where winhid took nothing. For that, each driver with a probe serves a driver-scope inventory (block 24, section 5.3), and the report lists all entries in part 5. Each entry holds a kind, an outcome and the fields of its kind:

| Kind | Fields | From |
|---|---|---|
| ACPI input node | `_HID`, the first two `_CID` ids and their count, `_STA`, path; for the PS/2 keyboard and mouse nodes (`PNP03xx`, `PNP0F13` and vendor ids such as `LEN2068`) | the platform's ACPI reader (RDCHID.VXD, `RDCHID.386` and the DOS resident through the platform; RDCPS2 and RDCSMB through the platform's optional ACPI id query on NT 3.1 to 4.0; Windows' ACPI enumerator's ids on 2000 to 7) |
| I2C HID candidate | `_HID`, the first two `_CID` ids, address, speed, HID descriptor register, interrupt, the controller's PCI id and location, the outcome and the reason it was not taken, and the identity evidence of record 0013 section 7.4 (the controller path result and the `_HID`, `_CID` and `_STA` source flags; the report prints a result of 0 as "not queried" and a zero flag byte as "not supplied") | RDCHID.VXD, RDCHIDI, the DOS I2C module |
| SMBus controller | PCI id and location, whether winhid claimed it and why not | RDCHID.VXD, RDCSMB, the DOS SMBus module |
| SMBus address probed | address, outcome (no answer, RMI4 found, ELAN found, not tried) and the reason | as above |
| Pass-through device | the PS/2 identity of the device behind RMI4 F03 or an ELAN or Synaptics pass-through port (the TrackPoint's identity bytes, read through the pass-through at start) | the PS/2 and SMBus drivers that open the pass-through |
| PS/2 keyboard | the answer to Read ID (F2h), read at start: after F2h the driver takes the acknowledge FAh, then exactly two bytes within the answer window. It accepts ABh followed by 83h, 84h, 85h or 86h, or, when the controller translates, ABh followed by 41h or C1h. Bytes that arrive before FAh, or that break this form, are replayed to the keyboard path as keys (the replay rule of record 0007, section 9); the bytes of an accepted answer are never replayed. On any other form the id is recorded as not read | where the driver owns the keyboard port: the DOS resident, `RDCHID.386`, RDCHID.VXD when it owns it |

On NT the keyboard port is `i8042prt`'s, and winhid's PS/2 image is a mouse-side filter that never sees the keyboard's Read ID answer. There the report names the keyboard by Windows' view and says the identity is not read. That is a limit of the port's ownership, and it is stated in `docs/using/`.

Where the platform is not installed, the ACPI kinds say `the platform is not installed`. Entries are kept from the start and change only when a probe runs again. There are at most 32 entries per driver.

## 5. What the drivers supply

### 5.1 No new function: Get snapshot grows

The snapshot answer of record 0007, 10.4 (`RHSN`, version 1, typed blocks that a reader skips when it does not know them) carries everything. New blocks are added, the header stays at version 1, and old clients skip the new blocks. A separate "get report descriptor" control function was weighed and rejected. It would need its own size protocol, its own access rule and its own capability bit on every transport, where the snapshot already has all three.

**Capability bit 13, `RDCHCAP_SNAPSHOT_DETAIL` (00002000h).** Set by a driver whose Get snapshot (805h; PM/V86 and DOS function 34h) does both of the following:

- serves every device it lists, USB and I2C included, with the blocks of 5.2 that its transport has;
- accepts the driver scope (5.3).

A driver sets it only together with `RDCHCAP_GET_SNAPSHOT`. A client never asks for index FFFFFFFFh without bit 13. A client that sees bit 11 without bit 13 reads the snapshot as before and says `not kept by this driver` for the missing sub-parts. The edit to `rdchctl.h` is made once, together with the store lane's bit 26.

### 5.2 The new blocks

All integers are little-endian. A block's length is its payload length, and a block is never padded. Each byte copy is bounded by the kept size; a block whose copy was cut says so in its flags.

| Type | Name | Payload | Producers |
|---|---|---|---|
| 10 | `RDCH_SN_IDENTITY` | u32 route; u32 flags; then the route's fixed fields:<br>USB: u16 VID, PID, bcdDevice; u8 interface, class, subclass, protocol, configuration value, speed, active alternate setting, bound interrupt IN endpoint address (0xFF for unknown speed, alternate setting or endpoint).<br>I2C: u16 address; u32 speed in kHz; u16 descriptor register.<br>SMBus: u16 address; u32 host PCI location.<br>Serial: u16 port base; u8 interrupt; u32 baud; u8 data bits, parity, stop bits.<br>Then, on every route: 16 bytes `_HID`, 2 x 16 bytes `_CID`, u32 `_STA`, 48 bytes ACPI path | every producer |
| 11 | `RDCH_SN_HID_DESC` | the HID over I2C descriptor as read (30 bytes) | I2C HID: RDCHID.VXD, RDCHIDI.SYS, the DOS I2C module |
| 12 | `RDCH_SN_REPORT_DESC` | u32 declared length; u32 flags (bit 0 cut at the kept limit, bit 1 read failed, bit 2 read now and not at start); u32 status of the read; then the bytes (at most 4096); cut and read failed can both be set | every HID producer |
| 13 | `RDCH_SN_PRESENTED_DESC` | as block 12: the descriptor the driver gives the operating system's HID class | RDCTOUCH translate mode; any later driver that builds one |
| 14 | `RDCH_SN_USB_DEVICE` | the device descriptor (18 bytes) | winhid USB HID minidrivers |
| 15 | `RDCH_SN_USB_CONFIG` | u32 declared total length; u32 flags (bit 0 cut at the 1024-byte producer limit); then the configuration descriptor with every interface, class and endpoint descriptor (at most 1024 bytes). An unflagged short read keeps the checked prefix and may end in a partial child. The decoder lists complete children and reports the length mismatch. | winhid USB HID minidrivers |
| 16 | `RDCH_SN_FEATURES` | per feature read at start: u8 Report ID, u8 length, u16 usage page, u16 usage, u16 reserved, u32 status, then the bytes (at most 64, with zero length when the payload is withheld); at most 8 entries | HID producers that read features at start |
| 17 | `RDCH_SN_BINDING` | u32 mode; u32 application usage page and usage; u32 input Report ID; u32 read buffer length; u32 longest input report the driver computed; u32 contacts declared; u32 contacts served; then for each found field (tip, in range, contact id, X, Y, width, height, pressure, contact count, scan time, buttons) u16 bit offset and u16 bit size (0 when absent); u32 ignored collections count; u32 flags (bit 0 the device has a keyboard collection) | HID producers |
| 18 | `RDCH_SN_TRANSFER` | u32 counters: transfers completed, reports delivered, transfers dropped as shorter than the report, transfers dropped as longer than the report, transfers dropped with an unknown id, read failures; u32 last failure status; u32 longest transfer seen. A transfer of the wrong length is dropped whole (record 0002, 16.4); none is joined to another. On I2C such transfers are counted, not dropped: the engines take them as Linux i2c-hid and the Windows I2C HID driver do, truncated or padded to the report, whether or not diagnostic storage is available. Not served for a device with a keyboard collection | USB, I2C and serial producers |
| 19 | `RDCH_SN_SERIAL` | the controller protocol, the stream check state (record 0013, 5.4), bytes, frames, framing errors, resynchronisations | RDCTSER.SYS, the modern serial owner, RDCHID.VXD and the DOS serial module |
| 22 | `RDCH_SN_CALIB` | u32 mode, points, revision, record CRC, rotation, flags (required, valid, CRC valid, pending Apply). Older lengths are 24 through 88 bytes, with up to 16 u32 fit terms after the flags (record 0013, section 6.1). The 92-byte layout places a u32 store state after the flags and before 16 u32 fit term slots. State 0 is unknown, 1 is the same revision, 2 is a different revision, and 3 means the saved calibration could not be checked (record 0013 section 7.4: a damaged or unreadable canonical, a store that could not be opened, a case-only key conflict, or a missing canonical with backup evidence). Older blocks imply state 0. Unused slots are zero. Mode 2 uses slots 0 through 5 for the signed Q13 affine coefficients a, b, c, d, e and f, in that order. Mode 4 packs the native RawXMin, RawXMax, RawYMin, RawYMax and oriented TouchXMin, TouchXMax, TouchYMin, TouchYMax bounds of record 0013 section 6.1 into slots 0 through 3 as u16 pairs (low half first), and puts zero-extended tuple flags in slot 4. Both views print the bounds separately and the tuple flags after them. In the 92-byte form both the revision and record CRC must be zero, including on the read path. The client keeps the state and also zeroes these words in raw saves of older forms. | touch producers |
| 25 | `RDCH_SN_HID_REPORTS` | level 2 only: the last 16 input reports of the bound pointer or touch collection, each u16 length, u16 flags (bit 0 cut at 128 bytes), then the bytes (at most 128 each). A Report ID is excluded when any of its input fields has a usage on the Keyboard/Keypad page (07h) or the Consumer page (0Ch), or Generic Desktop System Control (80h) or its usages, whatever application collection holds it, and when it is shared with a keyboard, keypad or consumer collection. The data fields of a kept HID report use known pointer, button or digitizer usages. Vendor-page usages (FF00h to FFFFh) and unrecognized usages exclude that Report ID. Serial touch reports require a serial identity, a valid block 19 and no keyboard binding. A device with no input Report ID left after that has no block 25 | HID and serial touch producers |
| 26 | `RDCH_SN_PROFILE` | the profile that serves a USB touch function (record 0030, section 5.3), 116 bytes: u16 VID and PID; u16 interface scope of the row (FFFFh whole device, FFFEh any); u16 interface class of the row (FFFFh any); u8 transport (1 HID, 2 vendor packets, 3 vendor packets on bulk pipes); u8 interface of the node; u8 class of the served interface; u8 flags (bit 0 the default profile, bit 1 a test-only row, bit 2 the class of the served interface was read; without it the class byte is zero; bit 3 the node is the whole device, with the interface byte zero; bit 4 its hardware ids were not read, so that the node is unknown and the interface byte zero); u32 quirk flags; then the decoder name (16 bytes), the start program name (16 bytes) and the row's source (48 bytes), each printable ASCII and padded with at least one NUL; then, for a vendor packet panel and zero otherwise, u32 packets that gave a frame, u32 reads or packets dropped, u32 frames beyond the room of one read, u32 failed acknowledgements, and for a 3M controller u8 1, u8 firmware major, u8 firmware minor, u8 zero. A row's source is text of this repository, never device data | RDCTOUCH |

RDCTOUCH puts 0xFF in block 10's USB interface, class, subclass and protocol
fields until the USB configuration has been validated.

Types 20, 21, 23 and 24 are the driver-scope blocks of 5.3. Below log level 2, nothing in blocks 10 to 24 is withheld, since none holds a report's contents. Packet and report blocks (5, 9 and 25) are served at level 2 only.

Block 25 needs a complete, successful parse of block 12 and a block 17
that identifies the application collection and input Report ID. The
producer and export each check the entire descriptor for exclusions
and require an exact wire length for uncut records. A CUT record holds
exactly the first 128 bytes of an eligible input report whose wire length
exceeds 128. Numbered records must begin with the bound id.
Export omits the entire block when any check fails. Block 18 requires
a complete successful original descriptor without a Keyboard or Keypad
application or any Keyboard/Keypad page usage, and one binding block
with its keyboard flag clear. Export saves
block 5 only for PS/2 and block 9 only for SMBus, and withholds both
when any binding block carries that flag.

Export checks the function and index together. A device answer holds
blocks 1 to 19, 22, 25 and 26. An answer for index FFFFFFFFh has function
zero and holds blocks 20, 21, 23 and 24. A repeated block type is
ambiguous and all copies of that type are omitted. Block 26 is exported
for USB touch functions only.

Export accepts block 16 only with zero reserved fields and Digitizers
page usages 52h, 55h, 57h, 58h, 59h and 60h. Any other entry makes the
whole block invalid.

**The size of one answer.** One device's answer is at most `RDCH_SN_MAX` = 16384 bytes. Each producer proves its own maximum with a compile-time sum of its per-block maxima, level 2 blocks included, against `RDCH_SN_MAX`. For RDCTOUCH that sum is:

| Part | Bytes |
|---|---|
| Header | 32 |
| 14 block headers | 112 |
| Two descriptors of 4108 | 8216 |
| Configuration | 1032 |
| Identity | 160 |
| Features | 576 |
| Binding | 120 |
| Transfers | 32 |
| Calibration | 92 |
| Reports | 2080 |
| **Total** | **12452** |

If an answer would exceed its maximum, the producer drops optional blocks with flag `RDCH_SN_F_DROPPED` (header flag bit 1), in this order: block 25 first (level 2 reports, which can be captured again), then block 13 (the presented descriptor, the evidence for faults in translate mode). The client names each dropped block in the device detail: `Dropped to fit the answer: <block>.` It never answers a request that has room for `RDCH_SN_MAX` with only a header. The VxD's answer limit `HID_SNAPSHOT_MAX` is replaced by `RDCH_SN_MAX`.
Header flag bits 8 and 9 identify dropped blocks 25 and 13 respectively.
An ordinary save caps the saved header level at 1. When the producer level
was 2, the saver sets bit 10 (`RDCH_SN_F_ORDINARY`) and the text identifies the
ordinary export policy. Producer drop indications are preserved independently.

**The client's buffer.** The client asks with an `RDCH_SN_MAX` buffer. On a header-only answer whose needed size is at most `RDCH_SN_MAX`, it retries once. Any other short answer marks that device's snapshot incomplete; it never drops the device. The text sidecar records the driver, driver device index, function and needed size for a short answer.

**An old client with a new driver.** `RDCHCF32` assumes a driver of its own release (record 0007, 10.2), so this mix is same-release only. A previous client given an answer above its 4096-byte buffer reports that device's snapshot as not available, as it does today. A test shows that, and that blocks 10 to 25 are skipped by the previous reader.

### 5.3 The driver scope

Get snapshot with the index FFFFFFFFh answers for the driver itself, with `function` 0 in the header. Every producer compares indexes unsigned, so FFFFFFFFh never indexes an array.

| Type | Name | Payload |
|---|---|---|
| 20 | `RDCH_SN_PLATFORM` | u32 each: platform interface version; platform capability word; platform driver version; result of the pairing (0 when paired, else the refusal reason of record 0006, 4.4); I2C controllers in the platform's table; I2C controllers claimed by winhid |
| 21 | `RDCH_SN_DRIVER` | u32 driver code; u32 version; u32 build id (section 4.6); u32 image flavour (DOS, 3.x enhanced mode, 9x VxD, NT 3.x and 4.0, 2000 to 7 x86, x64, 98 and Me WDM, hosted under rdc-winwdm); u32 options word as read; u32 devices listed; u32 uptime in ms; then, on DOS, the resident's or module's path (at most 80 bytes; printed as the file name only) |
| 23 | `RDCH_SN_REFUSED_START` | the last refused start (section 4.7): u32 step, reason, detail, detail2, uptime in ms; then nested blocks 10, 11, 12, 14 and 15 as they were read, in the same type, length and payload form; at most 8192 bytes |
| 24 | `RDCH_SN_INVENTORY` | u32 count, then up to 32 entries of 100 bytes: u32 kind, outcome, reason, PCI location, PCI id; u16 address, descriptor register; u32 speed in kHz, interrupt, `_STA`, path index, `_CID` count; 16 bytes `_HID`; 2 x 16 bytes `_CID` (the first two); 8 bytes of identity (the PS/2 answer bytes of the keyboard and pass-through kinds; for an I2C HID kind, the identity evidence of record 0013 section 7.4: byte 0 the controller path result, 0 not queried, 1 present, 2 absent, 3 invalid, 4 truncated, 5 ambiguous; bytes 1, 2 and 3 the source flags of `_HID`, `_CID` and `_STA` as the platform reports them, bit 0 literal, 1 returned, 2 method, 3 written, 4 evaluated; bytes 4 to 7 zero). Then the path table: u32 count, then 48-byte ACPI paths, at most 32, which the entries name by index |

Blocks 21 and 23 use milliseconds since system start, modulo 2^32, as in
record 0006. Block 23 uses the same timestamp as its refusal record.

A driver with no platform pairing (RDCPS2, RDCTOUCH) answers without block 20; a driver with no probe answers without block 24. The driver-scope answer's maximum is 32 (header) + 32 (four block headers) + 24 (block 20) + 108 (block 21) + 8192 (block 23) + 4744 (block 24: 4 + 32 x 100 + 4 + 32 x 48), which is 13132 bytes. It is under `RDCH_SN_MAX` and is proved at compile time as in 5.2.

### 5.4 Keeping and copying what is served

- **RDCTOUCH** already keeps, for each slot (`DEVX`), the device, configuration and report descriptors and the descriptor it presents. It adds the counters, the build id, and the refused-start capture with its registry value. It answers Get snapshot by slot index, copying under the slot lock as Status does, and sets bits 11 and 13. Record 0002, section 24's "Get snapshot returns STATUS_INVALID_DEVICE_REQUEST" is replaced. The reader's buffer and its drop rule are those of record 0002, 16.4.
- **RDCHID.VXD:**
  - **Keeping.** For I2C it keeps the HID descriptor and the report descriptor it reads at start, in the locked heap, and serves the I2C row that record 0007, 10.4 left unbuilt. PS/2 and SMBus add blocks 10 and 17 where they apply, and the inventory. Serial adds block 19 with its module.
  - **Copying.** The kept descriptors are immutable after start. A snapshot takes a hold on them under the device lock, then copies them to the caller with interrupts enabled. A device that goes away while a hold exists is unlinked under the same lock, and its memory is freed by the last holder.
  - **Bounds.** Nothing larger than 256 bytes is staged on the ring 0 stack. Interrupts stay off only for the small fixed blocks and the hold, never for a descriptor copy.
- **NT images** (`RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS`, `RDCTSER.SYS`): the snapshot comes with the control functions of task 2.9 and 5t.11, and this record gives their content.
  - RDCHIDI keeps its descriptors in paged pool and builds the answer in two phases at passive level. Phase 1 copies the small fixed fields under the evidence spin lock. Phase 2 copies the descriptors under the device's remove lock and an `ERESOURCE`, never under a spin lock.
  - RDCHIDI writes its refused-start capture as 4.7 says.
- **DOS resident:**
  - **Re-reading I2C descriptors** (question 7). The I2C module re-reads the HID descriptor and the report descriptor on request, under its own bus lock, between input transactions, instead of keeping 4 KB per device in resident memory.
  - **The pause.** A 4 KB read holds the bus about 0.1 s at 400 kHz and about 0.4 s at 100 kHz; the pointer pauses for that time, which is said in `docs/using/`.
  - **Timing.** The read has a hard limit of 1 s. On plain DOS the module measures it by the BIOS tick count in the BIOS data area (55 ms resolution, so the limit is 1 s plus one tick). Under 3.x enhanced mode the module's loop runs in V86 mode inside nested execution and cannot call VMM services, and the tick it sees is virtualized: the `.386` passes the request a deadline in VMM system time and offers a time read service through its V86 API (a function that returns `Get_System_Time`), which the module's re-read loop calls on each step and stops at the deadline. The `.386`'s own wait uses `Get_System_Time` directly. While a transaction runs, the request is refused, and the client retries at most three times, 100 ms apart.
  - **The device's interrupt.** An I2C HID device's interrupt is level-triggered and stays asserted while a report waits. For the whole re-read the device's line is masked after the last input transaction completes: on plain DOS the module masks it at the PIC; under 3.x enhanced mode the `.386` masks it with `VPICD_Physically_Mask` before the forward and unmasks it with `VPICD_Physically_Unmask` after it, since a PIC write by the resident in a nested call only changes the system VM's virtual mask; where the platform routes the interrupt through GPIO, the module masks it at the GPIO on both. When the bus is released the line is unmasked and serves the pending report through the normal path, so no interrupt is taken while the bus is held and no report is lost.
  - **Marking.** The block is marked `read now, not at start` (block 12, flag bit 2).
  - **Windows 3.x enhanced mode.** `RDCHID.386` forwards a snapshot request for a module's device to the resident in the system VM by nested V86 execution, never from an interrupt. The module takes its own bus lock; the `.386` holds no lock across the call.
    - A caller in the system VM (RDCHCFGW through the PM entry): the API handler nests directly (`Begin_Nest_V86_Exec`, the resident's function 34h, `End_Nest_Exec`). A PM API call is a safe point for nested execution, and scheduling an event for the system VM would deadlock, since the system VM is the caller.
    - A caller in another VM (RDCHCFG in a DOS box, through the V86 entry): the handler schedules a system-VM event with `Call_Priority_VM_Event` and the flags record 0007, section 8.1 uses (6Bh: `PEF_WAIT_FOR_STI`, `PEF_WAIT_NOT_CRIT` and `PEF_WAIT_NOT_NESTED_EXEC`, so the event never nests into the resident while the system VM is already in nested execution) and blocks the caller on a semaphore with interrupts allowed (`Wait_Semaphore` with `Block_Enable_Ints`). The event nests into the resident with a buffer in the locked heap, signals the semaphore, and the handler copies the buffer to the caller's mapped buffer. A second request while one is pending is refused as busy.
    - Both wait at most the 1 s limit plus 100 ms by VMM system time. Past it, the caller gets the busy result and the buffer is freed by whichever of the event and the handler finishes last.
  - PS/2 and serial devices are handled as in the VxD.
- **Later winhid HID drivers** (USB touch pads and game pads, task 8.5) follow the same rule as RDCTOUCH. A driver is not done until it sets bit 13.

## 6. What each system and driver can supply

| System | winhid devices: detail | HID devices Windows serves | USB devices not served | Calibration store | Hashes |
|---|---|---|---|---|---|
| DOS (and DOS boxes under 3.x) | the resident and modules, function 34h | none | none (USB is rdc-usb-dos's) | `RDCHID.INI` | resident and modules, from their recorded paths |
| Windows 3.x | `RDCHID.386` PM entry, function 34h | none | none | `RDCHID.INI` | `.386`, drivers, clients |
| 95 | RDCHID.VXD; RDCTOUCH hosted (`WK_GATE_OPEN`) | none | `not read on this system` | registry, including live RDCTOUCH class keys | all |
| 98 SE, Me | RDCHID.VXD; RDCTOUCH through `\\.\RdcTouch` | `HID.DLL` parse (zero-access open owed a guest reading) | the hub route (98 SE answered with a USB mouse; rest owed, 4.8) | registry | all |
| NT 3.1 to 4.0 | the NT images' control devices (task 2.9); RDCTOUCH hosted | none | `not read on this system` | registry, including the WDMHOST RDCTOUCH key | all |
| 2000 to 7 | the NT images' control devices; RDCTOUCH | `HID.DLL` parse | the hub route | registry, with the native view on x64 | all, with redirection off on x64 |

Where a driver of an earlier release answers without bit 13, the report says so for each sub-part and is not incomplete for it. A driver that advertises bit 13 and then fails a snapshot marks the part incomplete. The report never waits for a driver's snapshot work. Without bit 13, an NT image's devices show `not kept by this driver`, so the report ships whether or not slice R6 has landed.

## 7. Layout rules

- **Plain text.** ASCII, CRLF, lines of at most 120 characters. Hex is written at 16 bytes a line, offset first. Indentation is capped at depth 8 (4.3).
- **The same layout on every system.** Every client makes the text with the same C code (section 9). A system that cannot read a sub-part prints the same heading followed by `not read on this system`.
- **A stable order for diffing.** The report uses public keys for ordering:
  - Devices are sorted by driver code (`RDCH_DRV_*`), then transport, then route address, then index.
    The USB order and its limited use of the live index are specified in 11.1:
    - USB: VID, PID, interface, known controller PCI coordinates (unavailable last), numeric port path,
      then the remaining public detail fields excluding live slots. The live slot orders otherwise identical
      rows. Both views withhold individual references to those tied rows (11.1);
    - I2C: the controller's PCI location, then the address;
    - SMBus: the address;
    - PS/2: the port;
    - serial: the port base.
  - Windows' entries are sorted by hardware id (case folded), then location (port path or ACPI path), then class.
  - HID collections of 4.4 are sorted by VID, PID, usage page, usage, public location, public hardware ID
    and rendered capability tuples (11.1).
  - USB devices of 4.8 are sorted by known PCI coordinates (unavailable last), then numeric port path,
    PCI model ID, service, sanitized location, USB VID/PID/revision, interface and row state. Section 11.1
    specifies failure keys and the rendered-row tie-break.
  - Inventory entries are sorted by kind, then PCI location, then address, then `_HID`.
  - Settings are sorted by key path, then value name.

  Numbers have a fixed width per field. No handle, pointer or kernel address is ever printed.
- **Bounded size.**
  - R1 kept descriptors use the 4096-byte estimate of about 360 KB
    (items, report table and hex). R4 hub descriptors can be 65535 bytes;
    their full analysis and bounded render are separate (11.1).
  - One device's detail is at most 1 MB, with two descriptors, the USB part and the rest.
  - The whole report is at most 8 MB.

  Past a bound, the writer writes `Cut at the size limit.`, names the part in `Incomplete:` and goes on with the next part.
- **DOS files.** The DOS form (8.3 names, record 0006, 6.2) writes parts 1, 2 and 4 to 12 to `REPORT.TXT` and each device's detail to `DEVICEk.TXT`. The user can therefore copy them to separate diskettes; the same bounds apply.

## 8. Privacy

Record 0011, section 3.4, and record 0013, section 10, are amended as follows. Otherwise they apply unchanged.

- **Descriptor bytes are model data.** The device, configuration, HID and report descriptors are the same bytes for every unit of a model. They hold no serial number: a string index is a number, and the report never reads or exports the string (question 6). A producer reads the serial only inside its adapter to build its binding (record 0013, section 7.4). They are allowed in the ordinary report, as hex and decoded, through fixed validators per block type and length. This applies wherever they come from: a driver's block, a refused-start capture, or the hub route of 4.8. An unknown block or a block with invalid framing is omitted. Descriptor semantic faults are findings. A USB configuration child with type 03h is omitted with its block because it could contain a string.
- **Ordinary log exports.** Driver log Save and `/log` to a file or
  standard output use the ordinary filter even when the source is already
  at level 2. The level 2 export rule requires separate affirmative consent.
- **The snapshot's raw files.** The `.Rk` files are written from a list the client re-serializes, holding only known block types that passed their validators. In that list the client zeroes the calibration revision and CRC fields (block 22) and the DOS path (block 21). The driver's bytes are never copied whole. Packet and report blocks (5, 9, 25) are in `.Rk` only at level 2, under the level 2 rule.
- **Keyboards.**
  - No keyboard report, nor any report of a collection shared with a keyboard, is kept by a producer or written by a client, at any level (blocks 5, 9 and 25).
  - A device with a keyboard collection has no transfer counters (block 18), so two reports cannot show how much was typed between them. Serial touch has no keyboard collection. A matching serial function and identity allow its counters.
  - The PS/2 keyboard's Read ID answer is an identity, not key activity.
- **Features.** Only the features of block 16 (read by design, named usages) are shown. No vendor feature is read for the report.
- **Calibration** (maintainers' answer to question 3). Allowed: mode, points, rotation, flags and the fit's terms (screen geometry), the store's health, the seal CRC outcome, and block 22's producer-computed store state. The producer compares revisions inside its authorization boundary. No binding-derived identifier crosses the snapshot read path. The CRC value, revision numbers, binding identity, tokens, key names and capture samples are never exported.
- **The HID class parse.** The capabilities of input collections only (4.4). Other HID devices are counted by usage page. The device interface path is never written, since it holds the instance.
- **The hub route.** Apply the ownership, classification and disclosure gates of 11.1 before writing descriptors or findings. No string is requested, and no hub or device name is written (hub names hold instances).
- **The platform inventory.** ACPI ids, paths and `_STA`, PCI ids and locations, bus addresses and probe outcomes are device facts. No ACPI table is written whole (record 0006, 6.4).
- **Hashes, versions and build ids** of winhid's own files. Folders are not printed.
- **The bus path.** The ACPI path and the PCI location are allowed, as they already are as evidence. Windows' USB location text is allowed only in the form `Port_#nnnn.Hub_#nnnn`, and USB controller service names are allowed by name.

The privacy tests of record 0011, 3.4 gain a canary for each of the following:

- a USB serial number in a device's instance id;
- an `iSerialNumber` string that a fake device would answer (it is never asked for);
- a vendor feature;
- a store key name;
- a binding identity recovered from any exported field;
- the CRC and revision values;
- an interface path;
- a hub name;
- a DOS folder;
- a keyboard report and a typing count on a composite device;
- a non-input HID collection's details.

## 9. Code structure

- **`src/core/diag/`** gains the shared, OS-free text code. It is C89 and is built by the Win32 clients (Open Watcom 2 and MSVC 6.0), `RDCHCFN`, the Win16 client and the DOS client (16-bit Open Watcom). The files are:
  - `rptout.c`: the output primitives of `src/win32/report.c` (text, number, hex, dump and the size cap);
  - `snaptext.c`: the snapshot decoder `cf_snapshot`, moved from `src/win32/report.c` and extended with the new blocks and the re-serializer of 8;
  - `hiddump.c`: section 4.3;
  - `usbdump.c`: the USB descriptor decoder;
  - `inventory.c`: section 4.9's text;
  - `sha256.c`;
  - `findings.c`: F1 to F7, from the decoded blocks.

  The block writers join `rdchdiag.c`, beside `rdch_snapshot_write`.
- **16-bit memory budget** (DOS and Win16):
  - The name tables and fixed strings are far constant data or live in the code segment.
  - The item list streams.
  - The report table state (512 fields of 24 bytes, 64 ids for each of 3 types) and the 16 KB answer buffer are far allocations.
  - The client fetches and writes one device at a time.
  - The report code's near data stays below 8 KB of DGROUP.

  R7 checks the DGROUP size. The HID walker needs about 1.9 KB of stack in the 16-bit large model.
- **`src/win32/`** keeps the system readers (`winreport.c`, `inventory.c`). It gains `hidclass.c` (4.4), `usbview.c` (4.8), the calibration store view (which calls the store core's read-only validator), the hash file reader with its redirection rule, and the manifests of `RDCHCF32` and `RDCHCFN`.
- **`src/win32/rdchmon/`** gains the menu items, the child process with its pipe and time limit, the result window and the key.
- **The drivers:** section 5.4.
- **The checks.** `scripts/check_names.py`, the resource string check and `check_log_keys.py` learn the new strings and the new report sinks. Each client's import check covers `RDCHCFN` too.

## 10. Tests

Host tests, each failing before its code:

- **A golden report from fake drivers.** A fake control layer under the Win32 report code answers Get version, Get diagnostics, Get log, List devices, Status and Get snapshot, at the device and driver scopes, from fixtures. A fake hub layer answers the requests of 4.8, and a fake registry holds refused-start values. The fixtures:
  - RDCTOUCH with the P14s panel (ELAN 04F3:2D4A), built from the bytes of `src/core/touch/test/host/tp14s.c`: a 116-byte report and a 64-byte interrupt IN endpoint, with a 128-byte read;
  - RDCTOUCH with the CF-F3 panel (0430:056A): a 105-byte descriptor and an 8-byte endpoint;
  - the CF-F3 again, served by Windows' `hidusb` and read through the fake hub (4.8);
  - a device that stalls the type 22h request;
  - an I2C HID touch screen as the QEMU model presents it;
  - an RMI4 SMBus pad with an F03 TrackPoint, and the inventory with LEN2068, the SMBus controller and address 2Ch;
  - an ALPS v2 PS/2 pad;
  - a Synaptics PS/2 pad;
  - an ELAN PS/2 pad;
  - a serial touch screen;
  - a composite I2C keyboard and pad;
  - a refused RDCTOUCH start for each `StartRefused` detail, read after a simulated image unload from the registry value;
  - a driver of the previous release, without bit 13.

  The clock, uptime and build ids are fixed. The report is compared byte for byte with a checked-in golden file. The P14s finding F1 (116 bytes, 64, two transfers) and the F2 read line (128 bytes, 2 packets) are also asserted on their own lines. The decoder's report length is asserted equal to the length the touch core's reader takes for the same bytes.
- **Determinism.** Shuffling enumeration with indexes held fixed gives
  byte-for-byte identical reports. The separate slot-renumbering test
  normalizes only the existing slot fields specified in 11.1. A
  separate tied-row case verifies that individual references are withheld
  even when another part independently distinguishes the tied devices.
- **The decoder.** Covers:
  - every item type;
  - long items;
  - Push and Pop;
  - nested and unbalanced collections;
  - usage ranges;
  - ids and no ids;
  - zero-length reports;
  - every F4 fault;
  - each bound of 4.3;
  - a cut descriptor, with only F3 judged.

  Descriptors cut at every byte offset never read past their end; this runs under the host's address checker where the build has one.
- **The blocks.**
  - Writer and reader round trip.
  - Every block cut at every length.
  - Unknown types skipped.
  - Each producer's compile-time maximum, the dropped-block order, and no header-only answer at `RDCH_SN_MAX`.
  - The client's retry once.
  - The driver scope index, with an FFFFFFFFh index never used as an array index in any producer.
  - A driver with bit 11 and without bit 13.
  - The previous client's 4096-byte buffer against a new answer.
  - `.Rk` re-serialized without unknown blocks or zeroed fields.
- **Producers.**
  - RDCTOUCH's host harness answers Get snapshot per slot across replug and stop: no block after stop, and the slot generation of record 0013 unchanged.
  - Its refused start writes and clears the registry value.
  - The VxD's I2C row keeps its descriptors, copies them with interrupts on, and frees them through the last hold, also when the device goes mid-copy.
  - RDCHIDI copies in two phases at passive level.
  - The DOS module's re-read takes and releases the bus lock, refuses while a transaction runs, and ends at its time limit.
  - The `.386` forward, once with a caller in the system VM (direct nesting) and once with a caller in a DOS box (semaphore, system-VM event, copy), with the time limit run on a fake VMM clock and never on a fake tick; neither runs from an interrupt.
  - A level-triggered I2C interrupt line held asserted through a whole re-read: the line is masked for the re-read, no interrupt is taken while the bus is held, and the pending report is served once after unmasking.
  - The keyboard Read ID: genuine back-to-back FA AB 83 and, translated, FA AB 41 are accepted with nothing replayed; a key pressed before FAh and one pressed between the two id bytes are replayed and the id is recorded as not read in the second case; any other second byte is not read.
  - A device that never answers during a re-read: on plain DOS the BIOS tick ends it; under 3.x enhanced mode, with a system-VM caller and with a DOS-box caller, the module's loop stops at the `.386`'s deadline through the time read service, the system VM is not frozen, and the line is unmasked.
  - Block 25 with a Report ID whose pointer collection holds Keyboard, Consumer and System Control usages: excluded; a report cut at 128 bytes is marked.
  - The hub route with a security key and a power device: counted, not listed.
  - Redirection: no DLL load between Disable and Revert; Disable failing under WOW64 gives `<unreadable>`.
- **Size caps.** A report driven over each cap ends the part with `Cut at the size limit.` and the right `Incomplete:` line. The 16-bit builds stay within the DGROUP budget.
- **The privacy canaries** of section 8.
- **SHA-256** with the FIPS 180-4 example vectors and a file read in pieces. Each `ImagePath` form, and the redirection off and back on, run on a fake file layer.
- **The status program.** Fake process operations exercise idle, running and done, the second-request refusal, exit codes 0 through 3, missing and oversized paths, CRLF, LF and no line ending, and failure to start. A fake clock and a child whose process and pipe stay live after termination is requested cover the deadline and Setup quit, with the worker returning without a wait or pipe read after termination and with the slot held until the process is signalled. Interrupted saves are cut at file boundaries, including the archive. The key fixtures cover 0 through 4, a changed setting, one registration failure indication and unregistration. The client fixtures cover redirected, console and absent output handles, and reading and writing the quick-save key, including invalid values that read as Off. The builds read back both manifests.

Guest legs, only what host tests cannot show, with one reading of each at the release gate:

- **98 SE, with the USB touch model:**
  - RDCTOUCH's snapshot through `\\.\RdcTouch`;
  - the `HID.DLL` zero-access open on 98;
  - the hub route on 98, with the touch model's id removed from the list;
  - the quick save from the tray.
- **Me, with the USB touch model:** the hub route, the `HID.DLL` open, and the quick save from the tray.
- **XP:** the hub route against Windows' `hidusb`, with the CF-F3-shaped model.
- **7 x64, with the USB touch model:**
  - the same as XP on x64, with redirection off for the hashes and the native registry view;
  - the hub route as an unelevated user;
  - the quick save landing in the documents folder;
  - a balloon;
  - a refused start read after the image unloads.
- **NT 4.0 with the I2C model:** through RDCHIDI, once R6 lands.
- **MS-DOS with the I2C model:** the re-read under the bus lock, and `/REPORT` leaving a pending journal untouched.

## 11. Slices and coordination

| Slice | Scope | After |
|---|---|---|
| R1 | the shared text code in `src/core/diag` (decoder, blocks, findings, inventory text, SHA-256); the fake control, hub and registry layers and the golden fixtures; RDCHCF32 and RDCHCFN with the new part order, the hashes and their redirection rule, the manifests and the import checks. The calibration store view joins after the store core merges | this record; the store core (record 0013, S1d) for the store view |
| R2 | RDCTOUCH: Get snapshot, counters, build id, refused-start capture and its registry value | R1's block writers; the P14s descriptor lane's merge (its reader) |
| R3 | RDCHID.VXD: the I2C row, the identity, binding, platform and inventory blocks, the refused-start capture, the hold rule | R1; the platform input removal lane's merge (it changes `platvxd.c`, `pnp.c`, `vxdhost.h`) |
| R4 | `hidclass.c` (4.4) and `usbview.c` (4.8) | R1 |
| R5 | Partial pending the 98 SE tray quick-save reading. NT and 9x RDCHMON have the tray item, bounded child, result and hot key. Both Settings clients have the key control, and RDCHCFN carries the manifest. | R1 and record 0013, S3 |
| R6 | task 2.9 in the NT images (`RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS`): the control functions of record 0008, section 6, with section 5's blocks, the inventory and RDCHIDI's refused-start capture | R1's writers |
| R7 | the DOS and Win16 clients, the DOS I2C re-read, the `.386` forward, the DOS path record; the 16-bit build of the store's validator; the DGROUP budget check | task 5.10; record 0013, S4; the store core |

Coordination, with main sequencing the merges:

- **P14s descriptor lane.** It owns RDCTOUCH's reader, which reads whole packets and accepts only exact-length reports. Block 17's read buffer and block 18's drop counters follow it, and R2 rebases on its merge.
- **Store lane.** It owns `src/core/store`. R1's store view and R7 call its read-only validator. It also adds bit 26 to `rdchctl.h`; bit 13 is added in the same header edit, sequenced by main.
- **Platform input removal lane.** R3 follows its merge.
- **Client follow-up.** In the report client slice, print the draft
  `pending platform interface` for these block 10 fields and for the
  general ACPI input inventory indicated by `RDCH_SN_ACPI_PARTIAL`.
- **RDCHCF32 calibration work (record 0013, S6).** R1 moves code out of `src/win32/report.c`, so it is sequenced against any lane on `RDCHCF32`.
- **Merging.** Each slice merges only after full builds of every client and image it touches, at exit 0: Open Watcom 2 Win32, MSVC 6.0, `RDCHCFN`, Win16 and DOS for R1; the NT, WDM and VxD builds for R2, R3 and R6.

### 11.1 Slice R4 design

**Files and ownership.**

- `src/win32/hidclass.c` loads HID.DLL, enumerates present HID interfaces,
  reads their class metadata and writes the HID collections at the end of
  Device detail. It keeps only the join and usage facts needed by USB.
- `src/win32/usbview.c` walks controllers and hub ports, validates the USB
  answers, selects interfaces for display and writes part 4. It owns the
  physical USB walk and the per-device descriptor scratch space.
- `src/win32/reportpnp.h` declares the private reader tables and records
  below. `src/win32/inventory.c` supplies the common runtime PnP reader,
  hardware-id validation and parent/route lookup. The existing Devices
  and Platform inventory output stays in its current parts.
- `src/win32/reportabi.h` is the private ABI header used by both readers
  in Open Watcom 2 and MSVC 6.0. Declare the USB and HID types, GUIDs
  and IOCTLs from the public Windows 98 DDK and Windows 7 WDK contracts.
  Apply `#pragma pack(1)` where the public USB declarations use it and
  restore the incoming packing afterward. Use the public HID packing.
  Declare ABI structure fields whose public types are enums (including
  `USB_CONNECTION_STATUS`) as `ULONG`. Use `ULONG` for enum arguments
  in the HID function-table typedefs so both compilers use the required
  four-byte width.
  Build-time typedef-array assertions check both connection structures'
  `PipeList` offset (35), `USB_DESCRIPTOR_REQUEST.SetupPacket` size (8)
  and `Data` offset (12), and `HIDD_ATTRIBUTES` size (12) and member
  offsets (`Size` 0, `VendorID` 4, `ProductID` 6, `VersionNumber` 8).
  Assert the element sizes for API-written arrays: `USB_PIPE_INFO` (11),
  `HIDP_CAPS` (64), `HIDP_VALUE_CAPS` (72), `HIDP_BUTTON_CAPS` (72)
  and `HIDP_LINK_COLLECTION_NODE` (20), with `UserContext` at offset 16.
  Assert the x86 `cbSize` values
  supplied to SetupAPI: `SP_DEVICE_INTERFACE_DATA` (28),
  `SP_DEVINFO_DATA` (28) and `SP_DEVICE_INTERFACE_DETAIL_DATA_A` (5).
- `src/win32/winreport.c` owns report-lifetime state and joins it to the
  sorted R1 detail rows. Capture snapshots and obtain PnP route metadata
  before the existing detail sort. Keep the USB order of VID, PID and
  interface, adding known controller PCI coordinates (unavailable last)
  and numeric port path before a tie-break by the remaining public
  detail fields with live slot fields excluded. Use the existing slot tie-break only between
  otherwise identical rows. Mark that tied group before assigning
  ordinals. Finalize the R1 device ordinal once and use
  `cf_device_number` for every published reference. Read HID capabilities in
  `CF_READ_DETAIL` and make hub requests in `CF_READ_OTHER_USB`, after the
  preceding part is flushed. Share the R4 work budget between parts.
  Add a route argument at the report text
  boundary in `report.c`/`report.h` for 4.2 and share that formatter
  with 4.8. Extend the private detail visitor in `client.h` and
  `save.c` so the text sidecar receives the same sanitized route.
  The raw `.Rk` contains only validated driver blocks.
- `src/core/diag/hiddump.c` supplies the existing parser workspace and a
  no-output pass proving complete structure, scope and usage
  classification. `usbdump.c` supplies the validated configuration
  walk, decode and endpoint selection. `findings.c` handles the hub
  findings with explicit source and completeness inputs. Reuse R1's
  output primitives and report limits. Build the two readers in the
  Win32 clients and extend `src/win32/test/tcfg.c`, `test/test.cmd` and
  the `test/golden/` report fixtures. DOS, Win16 and DGROUP do not apply.

**USBWIN 1.3 comparison.** Record 0009, section 9 records the
maintainers' USBWIN reuse and citation decision. No new source arrives
in R4.

| Reference | SHA-256 of inspected file | Decision |
|---|---|---|
| `usbwin:src/win/usbtree.c` | `5bfa06e71493a83b7f6d8462b4368846a75f647dc2cecfa88742e233ad2453f3` | Use the tree/detail view as a parity reference. Its `wincall`, `detail_dev` and `detail_hc` depend on DOS/VxD requests and the USBWIN node layout, including names, serials and activity. The Win16 tree UI and its descriptor handoff do not fit the Win32 reader or the report's privacy boundary. Reuse the in-tree R1 formatter and write the Windows hub walk from the public USB DDK contracts. |
| `usbwin:src/nt/tools/usbmon.c` | `3452f6401ec722acead158b530b4a6acaa0bf7bcf51c297940d957f07c066df1` | `OpenUsbWin` opens the private control device for read/write. `LetterBus` and `NtVolumeBus` probe storage, including zero-access opens. Those volume paths and IOCTLs do not apply to HID or USB hubs. The helper has already arrived for RDCHMON under the existing provenance rows. R4 takes no helper code, UI or resources. |

The hash references record the comparison. If a later amendment selects
code for copying, record the upstream identity and first-arrival SHA-256,
preserve its notices and land the unchanged arrival with its
`usbwin:<path>` in `NOTICE.md`,
`docs/legal-provenance.md` and `docs/provenance/source-files.tsv`. Adapt it
in a separate commit. The R4 readers, joins and fixtures are new.

**Reader tables and bounds.** Use C89 records with fixed-width fields
where the values are stored or decoded. API arguments use the public
DDK/SDK types and ABI. The report passes one context and three tables:

- HID has `HidD_GetHidGuid`, `HidD_GetAttributes`,
  `HidD_GetPreparsedData`, `HidD_FreePreparsedData`, `HidP_GetCaps`,
  `HidP_GetLinkCollectionNodes`, `HidP_GetValueCaps` and
  `HidP_GetButtonCaps`.
- PnP has `SetupDiGetClassDevsA`, `SetupDiEnumDeviceInterfaces`,
  `SetupDiGetDeviceInterfaceDetailA`, `SetupDiEnumDeviceInfo`,
  `SetupDiGetDeviceRegistryPropertyA` and `SetupDiDestroyDeviceInfoList`.
  The parent lookup uses `CM_Get_Parent`, `CM_Get_Device_IDA` and
  `CM_Get_DevNode_Registry_PropertyA` from the runtime configuration
  manager as specified below. Device instance
  identifiers are private lookup keys only. Missing optional parent
  functions affect route and joins only.
- I/O has open, overlapped IOCTL, event wait, completion, cancellation
  and close calls, with desired access, sharing, disposition, open flags,
  input and output sizes, actual byte count and the immediate error
  captured. It is shared by HID and hub opens. HID class calls below
  read class metadata and issue no USB device requests.
  Test the production bindings through injectable load, resolve and
  unload calls with a module/export and unload ledger. The three data
  tables then exercise validation and selection with raw returned
  lengths and statuses and a ledger of handles, requests and frees.
  Missing required HID or HID-enumeration exports disable that reader;
  missing optional CM parent exports remove only their evidence.
  Hub discovery still runs when PnP enrichment is unavailable.

| Record or buffer | Fields and limits |
|---|---|
| Detail joins | One per R1 row, at most 96 (6 sources x 16). Existing ordinal and source, live state, transport, VID/PID/bcdDevice, interface and bound usage when known, optional private PnP node index, route and validity bits. Missing fields have explicit validity, including interface 0 and PCI address 0. |
| PnP and route | At most 4096 PnP nodes indexed per report. Enumerate only present USB and HID enumerator nodes for the index. Add PCI controller parent chains reached from a discovered controller interface or a USB root-hub node. Resolve and cache parents and their properties lazily as joins or routes need them, with at most 32 distinct DEVINSTs per lookup. Other ancestors may be inspected on demand without indexing their enumerators. Route has controller and parent-hub indexes (u16, FFFFh absent), PCI vendor/device (u16 each) and bus/device/function (u8 each), separate validity bits, optional USB controller service (64 bytes including NUL), depth (u8), seven one-based u8 port numbers, and location text (21 bytes including NUL). The parent hub is rendered by its numeric path, with an empty path for the root. Names and keys used internally have 4096 bytes including terminator. Hardware-id property buffer is 4096 bytes, and the selected public hardware id is at most 255 ASCII bytes plus NUL. Interface-detail calls have a 4096-byte cap including the ABI header. |
| HID collections | At most 1024 distinct present interfaces. Each record keeps the private node index, optional USB physical node and interface number, VID/PID/bcdDevice, top-level page and usage, the public hardware id for input collections only, and read/classification status. Full data for listed rows includes one `HIDD_ATTRIBUTES` and one `HIDP_CAPS`, up to 256 `HIDP_LINK_COLLECTION_NODE` records, and up to 512 `HIDP_VALUE_CAPS` and 512 `HIDP_BUTTON_CAPS` records across Input, Output and Feature for that collection. Keep actual counts per type and per array. The opaque preparsed block is owned by HID.DLL and freed before the handle closes; it is never copied or interpreted. |
| Hub walk | Up to 64 distinct controllers including HCD0..9 probes, 256 distinct hubs including roots, 255 ports per hub, 4096 port queries in total, and 1024 connected device rows including external hubs. Keep a visited hub set, an ordered stack up to seven port hops from a root, and one connection buffer sized to the official EX or legacy fixed prefix plus 32 `USB_PIPE_INFO` records. Each saved connection holds the 18 device descriptor bytes, speed, active configuration, USB address, hub flag, port route, private node join and a validity/status field. Keep at most 32 open pipes per connection, with their validated endpoint descriptors. |
| USB scratch | Use one 4096-byte aligned name reply buffer, including its fixed header and terminator. One descriptor request buffer holds the public `USB_DESCRIPTOR_REQUEST` prefix plus 65535 payload bytes. Keep one 65535-byte configuration and one 65535-byte report payload for analysis, with actual and declared lengths as u32. The configuration walk uses at most 256 interface numbers, with a 256-bit alternate-setting map per interface, and yields at most 256 active or unambiguous HID interface candidates per device. Reuse one `rdch_hid` workspace with the bounds in 4.3 and a separate 64-entry root usage list including collection type. These hub byte limits are the USB request's wLength limit; the smaller limits on kept driver blocks still apply to snapshots. |
| Counts and state | Per-section 65536-entry u32 usage-page counts and one u32 unknown-usage count. Track complete, unsupported, refused, stalled, timed out, missing or changed, malformed and cut at the request or row that produced the result. Arrays and scratch live in checked Win32 heap allocations. Keep only bounded metadata between parts; never keep descriptor or preparsed blobs for the entire tree. |

**Ordering and work limits.** Sort HID by VID/PID, usage page and usage,
then public location, public hardware ID and rendered capability
tuples. Sort USB by known PCI coordinates (unavailable last), then
numeric port path, PCI model ID, service, sanitized location, USB
VID/PID/revision, interface and row state. Use the public stage and
status for failure rows, including the HCD number for alias-only
failures. Break remaining ties by the complete permitted rendered
row, compared as bytes, including references and omission lines.
Use these keys before selecting rows wherever available. Stage equal
public-key groups in bounded text scratch within the report ceiling;
discard a group that cannot be completed within the remaining limits,
rather than select by discovery order. Identical emitted rows may
exchange places. Private keys and discovery indexes never break ties.
A limit encountered before discovery completes marks coverage
incomplete; a shuffled incomplete scan need not discover the same
devices. The shuffle within all limits compares every byte. In the
separate slot-renumbering test, normalize only the slot number in
`Device <k>: <driver image> index <n>, <transport>` and the preexisting
`Device index: <n>` roster line and `Driver device index: <n>`
protocol-state line where they carry the same remapped live slot; never normalize ordinals, links, interface numbers, or
port paths. Assert linked identity and ordinal independently where the
public sort keys determine the ordinal. In a tied R1 group, the live
slot can decide which physical device receives each ordinal. Withhold
all individual references to that group in both the HID and hub views,
even if a private join uniquely associates the devices with distinct
public rows in those views. Use section 12's
`The matching Device entry could not be identified.` and retain verified
RDC ownership for suppression of duplicate details and hub report requests.

Use one report-wide allowance of 8192 external R4 read calls (including
opens, enumerations, property/capability reads, retries and connection
rechecks) and 16 MiB of descriptor work. Reserve 4096 calls for part 4.
All earlier R4 work, including PnP indexing and route lookups before
the detail sort, shares the other 4096. Part 4 can also use any unused
calls from that earlier share. Charge the requested payload before
each descriptor IOCTL, and the bytes to be visited before each
validation, classification or rendering pass over a descriptor, using
checked arithmetic. Cleanup calls are exempt. Check both allowances
before starting the next read or pass. Exhaustion of the earlier share
stops those reads and leaves part 4's reserve available. Exhaustion
of the part 4 call reserve plus carried-over calls, or of the 16 MiB
descriptor work allowance, stops all further R4 reads. Every part that
skips reads because of exhaustion, including a later part, prints section
12's `Stopped at the read limit.` once and is named in `Incomplete:`.
Keep completed, verified rows and discard pending associations that
still need a recheck. Other report parts retain the R1 output reservations.

Hub report rendering uses at most 4096 item rows plus the existing
360 KiB descriptor text ceiling, and the part stays within the shared report
limit. A completely fetched and classified descriptor may have a
deliberately cut render. Reserve the actual and declared lengths in
the prefix. A full hub reply has equal lengths and no short-read F3.
For an eligible short reply, reserve its measured lengths and F3
before later output can be cut, and omit the report dump entirely.
Stop at a line boundary and use the existing cut and after-cut notes
when rendering is capped. Skip further findings for that descriptor. Once the sink caps a part,
stop its reads immediately and continue with later parts. Rendering
completeness never changes the acquisition status.

**Device request deadline.** Open every R4 controller and hub handle
with `FILE_FLAG_OVERLAPPED` and submit every device IOCTL with its own
`OVERLAPPED` and event. On `ERROR_IO_PENDING`, wait at most 2 seconds,
then get the completion result without waiting again. On expiry call
`CancelIo` on the issuing thread and record section 12's `timed out`
status with the request stage and available public context. Stop
all R4 reads and rechecks for the save, discard unverified staged
output, mark the current part incomplete and continue with later
report parts. Cancellation is best effort. Close the device handle
without waiting for cancellation. Keep the request's event,
`OVERLAPPED` and input/output storage alive until completion is observed
or the process exits. Keep at most one such outstanding request per
process. Before a later save, poll it without waiting and reclaim it
if complete. While it is still pending, skip the R4 reads, mark each
skipped part incomplete and report the outstanding request's
`timed out` status with its stage. An abandoned IRP can keep an
interactive RDCHCF32 process alive after its window closes.
Accept synchronous returns. The 2-second wait bounds only a pending
request. A synchronous return after a blocking `DeviceIoControl` on
98 SE or Me has no request deadline. The section 3 child timeout still
applies to quick save.

**4.4, HID collections.**

1. Gate on 98/Me or NT 5.0 through 6.1. Windows 95 and NT 3.x/4.0
   write `not read on this system` without probing. Load HID.DLL and
   SetupAPI at run time, resolve the required exports, get the HID
   interface GUID and pass `DIGCF_PRESENT | DIGCF_DEVICEINTERFACE` to
   `SetupDiGetClassDevsA` with that GUID. If the class
   reader is unavailable on a supported system, print section 12's
   `HID class information is unavailable.` and mark Device detail incomplete.
2. Enumerate until `ERROR_NO_MORE_ITEMS`. Initialize
   `SP_DEVICE_INTERFACE_DATA.cbSize` to its ABI sizeof. A null,
   zero-length detail probe must fail with `ERROR_INSUFFICIENT_BUFFER`
   and give a usable required size within the cap. Set the ANSI
   `SP_DEVICE_INTERFACE_DETAIL_DATA_A.cbSize` and
   `SP_DEVINFO_DATA.cbSize` to their respective ABI sizeof values for
   the read; validate the result against the allocation. Validate the termination and retain each distinct
   interface once. Parse the typed hardware-ID multi-string and keep
   its first valid model ID, stripping any instance component.
   Accept only the hardware token grammar, bounded ASCII components
   and separators. Keep the devnode for the join. Never use a friendly
   name or the interface path as the printed fallback.
3. Open the interface with access 0, `FILE_SHARE_READ | FILE_SHARE_WRITE`
   and `OPEN_EXISTING`. Zero `HIDD_ATTRIBUTES` and set `Size` to its
   ABI sizeof before calling `HidD_GetAttributes`. The HidD attribute,
   preparsed-data and free calls return BOOLEAN; require nonzero and a
   nonnull acquired preparsed pointer before calling `HidP_GetCaps`.
   The HidP calls return NTSTATUS; require `HIDP_STATUS_SUCCESS`
   before consuming their output.
   Classify using the top-level usage: Generic Desktop (01h) usages
   01h, 02h, 04h through 08h, all Digitizers (0Dh), and Consumer (0Ch)
   usage 01h. Count other known pages only. A failed caps read is
   unknown, even when attributes or an ID identify the model. Keep
   enough class metadata to establish other and unknown counts and to
   join USB interfaces. No report-data API is exposed by the table.
4. For a listed input collection, try the ownership join below first.
   A verified RDC-owned collection outputs only the public hardware id
   and section 12's `see Device <device_number>` or
   `The matching Device entry could not be identified.` when an
   individual reference is withheld.
   Otherwise write attributes, top-level
   usage, capability lengths and counts, link collections, then Input,
   Output and Feature value/button capabilities. Keep the returned
   link indexes, parents and collection types. For capability ranges
   keep both ends and the range flag, never expand the range. For
   values include Report ID, usage page, link index, bit size, count,
   signed logical and physical ranges, and units/exponent. Button
   capabilities have usage ranges. The API supplies no button report
   size, report count, numeric logical or physical bounds, or units. Use the
   reported lengths including the class's Report ID convention and
   section 12's HID class explanatory line. Use section 12's R4
   HID attributes and capabilities list for `Hardware ID: <id>`,
   the HID VID/PID/version and unreadable variants, the three
   report lengths, link collection counts and entries, and value
   and button capability counts and entries. Use the existing
   `Usage page: <value>`, `Usage: <value>` and Logical/physical/unit
   formats in section 12.
5. Use an in/out ULONG for link nodes and an in/out USHORT for each
   Input, Output or Feature value/button capability group. Initialize
   each to the usable allocated element count based on HIDP_CAPS and
   the remaining cap. A reported zero-count group emits zero with no
   array call. For a nonzero group over budget or any failed group, emit
   `Link collections: unavailable`, `<type> value capabilities: unavailable`
   or `<type> button capabilities: unavailable`, with `Input`, `Output`
   or `Feature` substituted for `<type>`. On success reject counts
   larger than the supplied capacity, invalid indexes and malformed
   ranges. Discard the whole failed or rejected group and preserve
   independent groups. If a discovered path vanishes on open
   (`ERROR_FILE_NOT_FOUND`, `ERROR_PATH_NOT_FOUND` or
   `ERROR_DEVICE_NOT_CONNECTED`), emit section 12's
   `HID collection status: changed while read` once, omit the
   vanished collection and mark Device detail incomplete. Other open
   or metadata failures emit `Some HID collection information could not be read.`
   once and also mark Device detail incomplete. Do not name an
   unclassified collection. Free preparsed data on every acquired path, close the
   handle, destroy the device info set and release runtime libraries.
   Print the existing other-collection summary by ascending usage
   page and the unknown-usage count if nonzero.

**4.8, USB ports and route.**

1. Gate on 98 SE/Me and 2000 through 7. On 95, 98 before SE and
   NT 3.x/4.0 use the same unsupported note and issue no hub request.
   The hosted stack's kept driver blocks remain available. Probe `\\.\HCD0` through
   `\\.\HCD9` even across missing names. On XP and later also enumerate
   present host-controller interfaces with the same SetupDi interface
   enumeration flags and detail ABI as the HID reader. Use `OPEN_EXISTING` with
   `GENERIC_WRITE` and `FILE_SHARE_WRITE` for controller and hub
   handles, with `FILE_FLAG_OVERLAPPED` as specified above. Handle
   missing aliases and vanished discovered paths as in step 3.
   For other open failures use section 12's
   `USB controller could not be opened.` or `USB hub could not be opened.`
   Access denied also gets `Windows refused this request without administrator rights.`
   Keep the asInvoker manifest and the same access on every supported
   OS, with no elevation or stronger retry. Use `reportabi.h` for the
   request structures.
2. Read `IOCTL_USB_GET_ROOT_HUB_NAME`; obtain external hub names with
   `IOCTL_USB_GET_NODE_CONNECTION_NAME`. Validate the fixed prefix,
   returned and actual lengths, character-width alignment and
   termination, with one size retry within the name cap. Convert only
   a complete name to an openable path, using a lossless conversion
   on ANSI entry points. Deduplicate controller aliases by the linked
   devnode or normalized root-hub name and guard each external hub
   against revisits. Close the controller handle after its driver-key
   and root-hub name reads. Read each hub's own ports in numeric order,
   starting with `IOCTL_USB_GET_NODE_INFORMATION` for the port count.
   Finish that hub's direct-port requests and rechecks, including
   collecting downstream hub names, and close its handle before
   recursing in numeric port order. Open a hub handle only for the hub
   being visited, reopening a previously discovered path only when
   recursing into that hub. Never hold an ancestor handle across a
   recursive visit. The query-remove veto window is the controller's
   own queries or the hub's own port pass, including local descriptor
   reads and publication rechecks. An outstanding timed-out request
   may still be pending after its handle closes. Continue with siblings
   after ordinary branch failures. Controller and parent metadata
   comes from the PnP chain, with the hub walk as independent physical
   port evidence.
3. Read `IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX` on XP through
   7. Retry once with `IOCTL_USB_GET_NODE_CONNECTION_INFORMATION`
   only after a failed EX call with `ERROR_INVALID_FUNCTION` or
   `ERROR_NOT_SUPPORTED`. These are the reader's only unsupported
   IOCTL errors. On 2000 and 98 SE/Me start with legacy. Validate
   returned size against capacity and the fixed prefix at
   `PipeList`, and check `ConnectionIndex` before using the reply.
   Apply the following state table, based on the public
   `USB_CONNECTION_STATUS` and the captured Win32 outcome:

   | Evidence | Result |
   |---|---|
   | Valid prefix, `NoDeviceConnected` | Ordinary empty port; no row. |
   | `DeviceConnected`, valid connection and pipe array | Continue; EX proves only low, full or high speed as defined in the 7 WDK. Legacy distinguishes low from non-low. An unknown speed field stays unavailable. |
   | `DeviceConnected`, valid prefix but more pipes declared than the returned complete slots or the 32-pipe limit | Retain validated identity/route as partial evidence; discard the whole pipe list. Do not infer an alternate or endpoint from a prefix. Continue only with independently proved associations. |
   | `DeviceFailedEnumeration`, `DeviceGeneralFailure`, `DeviceCausedOvercurrent`, `DeviceNotEnoughPower`, `DeviceNotEnoughBandwidth`, `DeviceHubNestedTooDeeply`, `DeviceInLegacyHub`, `DeviceEnumerating`, `DeviceReset`, or unknown status | Partial port result with stage and status; no descriptor request for that port. |
   | Failed call after any allowed retry, malformed prefix or impossible returned size | Partial port result with stage and generic, refusal or malformed status as appropriate. No retry on denial, malformed success or unrelated failures. |

   In the connection state table, the listed enumeration, failure,
   and unknown states map in order to section 12's statuses from
   `failed enumeration` through `unknown`. Use `incomplete pipe list`
   for pipe truncation, `malformed` for an invalid reply, `refused`
   for denial and `failed` for another request error. A partial port
   leaves its siblings eligible unless the deadline or work limit
   stops reads. On HCD opens,
   `ERROR_FILE_NOT_FOUND` and `ERROR_PATH_NOT_FOUND` mean absent
   aliases; `ERROR_ACCESS_DENIED` yields an open failure with the
   refusal line even if no controller interface is available. Other
   open errors are partial failures. For a discovered controller
   interface or hub, `ERROR_FILE_NOT_FOUND`, `ERROR_PATH_NOT_FOUND`
   and `ERROR_DEVICE_NOT_CONNECTED` give section 12's
   `USB connection status: changed while read` at `controller open`
   or `hub open`. Drop the vanished path and its dependent rows,
   continue with independent paths and mark part 4 incomplete.
4. Resolve a physical devnode using
   `IOCTL_USB_GET_NODE_CONNECTION_DRIVERKEY_NAME`; resolve a
   controller from its interface devnode or the validated
   `USB_HCD_DRIVERKEY_NAME` reply to `IOCTL_GET_HCD_DRIVERKEY_NAME`
   (the 98 DDK USBView and 7 WDK request name). Match the key to a
   unique present devnode. The 98 DDK USBView converts these two key
   replies as NUL-terminated strings. On 98 SE, with a USB mouse,
   the hub driver returned 6 bytes for the controller key and then
   24 bytes at the declared size, and 10 bytes for the device key
   and then 28 bytes at the declared size. The trace did not record
   either key's characters, terminator offset or final WCHAR. The
   class key Configuration Manager gave for the mouse's USB devnode,
   `HID\0000`, is 9 WCHARs with its terminator, one fewer than the
   28-byte reply holds. On 98 SE and Me the client therefore accepts
   at most one WCHAR after the first NUL, within the exact declared
   and returned size, and converts only through that NUL. This is a
   tolerance for an unread payload, not a known padding format. A
   later 98 SE and Me guest reading must log both replies' bytes and
   confirm the terminator offset, the trailing WCHAR's value, and
   that each key equals the `CM_DRP_DRIVER` value of the controller
   or device it selects. On 2000 to 7 the terminator must end the
   reply, and hub path names end with it on every system.
   On every OS use `inventory.c`'s binder
   order for each of `CM_Get_Parent`, `CM_Get_Device_IDA` and
   `CM_Get_DevNode_Registry_PropertyA`: try CFGMGR32.DLL first,
   then SETUPAPI.DLL for a missing export, independently of the
   SetupDi probes. On the
   legacy path compare the returned driver key to `CM_DRP_DRIVER`
   on the indexed present devnodes when the CM property export is
   available, or use `SPDRP_DRIVER` on their SetupDi records.
   Use the right namespace for each property call:

   | Property | SetupDi property | CM property | Type |
   |---|---|---|---|
   | Driver key | `SPDRP_DRIVER` | `CM_DRP_DRIVER` | REG_SZ |
   | Model IDs | `SPDRP_HARDWAREID` | `CM_DRP_HARDWAREID` | REG_MULTI_SZ |
   | Compatible IDs | `SPDRP_COMPATIBLEIDS` | `CM_DRP_COMPATIBLEIDS` | REG_MULTI_SZ |
   | Service | `SPDRP_SERVICE` | `CM_DRP_SERVICE` | REG_SZ |
   | Windows location | `SPDRP_LOCATION_INFORMATION` | `CM_DRP_LOCATION_INFORMATION` | REG_SZ |
   | PCI bus | `SPDRP_BUSNUMBER` (NT) | `CM_DRP_BUSNUMBER` | REG_DWORD |
   | PCI address | `SPDRP_ADDRESS` (NT) | `CM_DRP_ADDRESS` (NT) | REG_DWORD |

   Use only the 98 DDK's property set on 98 SE/Me: neither SetupDi
   numeric property nor CM address is defined there. On NT use
   SetupDi properties with CM as an available alternative on the
   same node. Check BOOL and immediate Win32 error for SetupDi;
   use `CR_SUCCESS` and in/out ULONG byte length for CM. Bound size
   probes/retries and require the specified type, exact DWORD length
   or complete string termination as appropriate. Missing export,
   unsupported/absent, denied, malformed, and conflicting data
   give unavailable evidence; preserve a request failure where
   coverage is impaired. Never use a numeric property ID from the
   other namespace. PCI location requires validated PCI identity,
   bus 0..255 and PCI address with device (high word) 0..31 and
   function (low word) 0..7. Keep PCI ID, complete BDF, service and
   verified USB route independently. A missing address does not
   invalidate a PCI model ID or a route.

   Walk parents through verified USB interface ancestry to the
   physical node and up through the hubs. Accept the sanitized port
   location at each hop and bind the chain to the hub walk only if
   available evidence agrees. Never borrow another branch. Accept
   known services and bounded ASCII service tokens. Use section 12's
   R4 USB route entries for `Port path`, `Parent hub`, `Host controller`,
   `Controller service`, `Windows USB location`, `PCI location` and
   `USB speed`, including their field-specific unavailable lines.
5. For every `IOCTL_USB_GET_DESCRIPTOR_FROM_NODE_CONNECTION`, use
   the public `USB_DESCRIPTOR_REQUEST` and take the prefix length
   from the offset of `Data`. Check payload against USHORT and
   check prefix plus payload against allocation and DWORD before
   narrowing. Zero that entire span, set `ConnectionIndex`,
   `wValue`, `wIndex` and `wLength`, and pass the same buffer and
   exact prefix-plus-payload length as both input and output to
   DeviceIoControl, as in both passes of 98 DDK USBView
   GetConfigDescriptor. Leave `SetupPacket.bmRequest` and
   `bRequest` zero on input. USBHUB uses the device-descriptor URB
   and USBD supplies 80h and 06h in that path. Those input bytes
   cannot select an interface recipient. Require a successful
   return count between the prefix and the requested total
   inclusive before subtracting the prefix; reject oversized
   replies and short prefixes independently.

   Before any type 02h request, including a recheck, require a HID
   child or a validated `USB\Class_03` compatible ID on the joined
   physical node or its USB interface child, or a VID/PID on a winhid
   ID list. Match `USB\Class_03` case-insensitively as a token prefix,
   ending at the end of the ID or before `&` (for example
   `USB\CLASS_03` on 98 and `USB\Class_03&SubClass_...` on XP and
   later). Use the device class fallback only if PnP evidence for the
   node cannot be read (no join, CM or SetupDi missing, or a property
   read failed). Then a validated `bDeviceClass` of 00h, 03h or EFh
   admits type 02h. A joined node with readable PnP evidence, no HID
   child, no matching compatible ID and no winhid ID-list entry skips
   both the header and the body. The gate authorizes acquisition only.
   Use steps 6 through 8 for disclosure and counts.

   First request each eligible configuration header with
   `wValue = (02h << 8) | index`, `wIndex = 0`, `wLength = 9`.
   Require exactly nine payload bytes, bLength 9, type 02h,
   wTotalLength at least 9, and nonzero bConfigurationValue.
   Check all indices below the validated bNumConfigurations. A
   nonzero current value must match exactly one validated header
   with no unread or invalid header that could conceal a duplicate.
   For current value zero, allow index zero only with one validated
   configuration and no inference about active pipes. Request the
   same index and wIndex with wLength equal to the chosen wTotalLength.
   Require an identical repeated header and exactly that payload
   size for a usable configuration. A short reply cannot qualify
   any interface. Validate all child lengths/types, unique interface
   and alternate pairs, and the declared distinct interface count
   before using interface evidence. Reject a configuration with a
   string child (03h) or framing that cannot exclude one. Semantic
   faults beyond those used in the selection can be reported by
   the shared decoder where permitted.
6. After configuration selection, resolve known RDC ownership per
   interface before making any type 22h request. Stage the IDs and
   verified cross-reference or ambiguity note for each known RDC
   interface. Also withhold requests where evidence cannot separate
   a candidate from a known RDC binding. Keep independently
   identified Windows-owned siblings eligible. For each remaining
   verified unserved HID interface, select its active alternate,
   or one unambiguous setting if no active alternate is established.
   Where settings disagree, require a unique match to the complete
   pipe evidence. Use the unique nonzero type 22h length from the
   selected type 21h descriptor, with `wValue = 22h << 8`,
   `wIndex = bInterfaceNumber`, `wLength = wDescriptorLength`
   and the same buffer contract. No configuration or alternate
   change and no raw USB transfer fallback. Capture the immediate
   failure. The public descriptor reply has no stall field, so the
   adapter emits the access refusal on denial, the deadline status
   on timeout, and `The USB request failed.` on other request failures. Only a source that explicitly proves a stall may
   produce the approved device-refusal line. The 98 SE hub path has
   returned ERROR_CRC with zero bytes for a type 22h request after
   successful type 02h reads. That outcome is reported as
   `Descriptor read status: failed` with `The USB request failed.`.
   It establishes failure of the read for that device through this
   path. Exercise the normalized confirmed-stall
   policy outcome separately from the production adapter.
7. Classify report data in a no-output pass. Positive proof requires
   exactly the requested payload, all items framed and consumed,
   a balanced collection and global stack, no parser limit or
   unclassified item affecting structure or usage, and an established
   application usage for every top-level collection with all Main
   items valid in their scope. A top-level non-application,
   unscoped Input/Output/Feature, malformed root or unused tail
   defeats the proof. An ordinary eligible input interface has a
   permitted root under 4.4 in a complete parse or a positive class
   fallback as specified below. It may show validated device and
   configuration data. Raw report bytes, item/field tables and
   parsed-descriptor findings require complete proof from the report
   bytes themselves, including at least one fully classified permitted
   top-level application and permission for every root. A full-length
   stream with no roots gives no report-descriptor disclosure, even
   with positive class fallback. A fully classified mixed descriptor gets
   section 12's `The report descriptor includes collections whose details are withheld.`
   and other-page counts. Incomplete classification
   has unknown usage unless proven by the class fallback. A short
   reply may yield F3 lengths under the rule below, but its bytes
   and prefix usages never prove eligibility.
8. Count other known collections by page and unresolved interfaces
   once each. Use section 12's other-collection summary and
   `<n> (usage unknown)`. Separately, a VID/PID on a winhid ID list permits
   validated USB identity and route and applicable omission status,
   even with no HID interface. It gives no descriptor disclosure
   by itself. Generate the list from `src/include/touch-ids.txt` and
   the USB model IDs in `src/wdm/pad/rdcupad*.inf`. A missing named
   source is a build error. Add a touch pad source when its list enters
   the tree. Output a physical configuration once
   in part 4 only if an unserved input interface is positively
   eligible. On a split-ownership device it may also appear in
   Device detail from the served driver's validated block. Known
   served interfaces get the IDs and link or ambiguity note in
   part 4; they never cause a hub descriptor dump. An RDC controller
   without supported Windows replies gets section 12's
   `The USB controller did not answer these requests.`
   Render only public route, identities, permitted descriptors
   and usage totals.

**Ownership, fallback and errors.** Join only current served or
served-with-fewer-features R1 rows. Require the Windows devnode to
have the corresponding RDC service or a verified RDC stack binding.
Use an existing per-device association when available, otherwise
require a unique candidate in both directions using transport, model
IDs and every known discriminator (revision, interface, proven route
and bound usage as applicable). Join non-USB HID collections only
with verified transport, RDC ownership and a unique R1 association.
A model VID/PID alone cannot establish ownership. Current RDCTOUCH
evidence and blocks do not carry a per-instance port key. If two
same-model RDC units cannot be distinguished from those records,
withhold the links and the duplicate descriptor details for the
known RDC-owned interfaces, and print section 12's
`The matching Device entry could not be identified.` A same-model Windows-owned peer remains eligible. The R4
design does not add a control or snapshot field. For hub fallback,
require a positive join to the same physical devnode and interface,
with matching VID/PID and compatible revision and route when known.
When the class interface number is unavailable, accept that class
group only with a proved association to that same physical node
and a complete configuration proving a single HID interface number,
with no conflicting mapping. Require complete class evidence for
the group used; a missing or contradictory association or class read
leaves eligibility unknown. Never use a model-only candidate count
or take a collection from a same-model peer. The ID-list exception
in step 8 is independent. Class fallback establishes interface
eligibility only, without granting any report-descriptor disclosure.

Apply section 8 before every sink. No serial or string descriptor
requests, even when the string indexes are nonzero. No USB names,
instance ids, driver keys, interface paths, raw registry text, live
reports, features or transfer counters. Emit Windows USB location
text only if it is exactly `Port_#nnnn.Hub_#nnnn` (case folded to
this spelling, four decimal digits in each field). Port paths are
numeric, with root-hub, parent-hub and controller evidence from
the bounded route. Names and private keys are freed with the report.

Reject size overflow, torn replies and incompatible repeats without
discarding independent verified rows. For part 4, stage a physical
device's rows, omissions and usage-count deltas together in bounded
scratch before committing any of them. Hold at most one device's
pending render within the existing text limits, reuse the descriptor
scratch for its interfaces, and count the staging bytes against the
remaining part and report allowances. Transfer verified output to the
public-key ordering buffer only after the device passes the publication
check. A descriptor render cut can still pass this check. If a part
cap or exhausted work allowance prevents the check, discard the pending
device output and mark the part incomplete.

After the last descriptor request for the device, or after gathering
the evidence if there was no descriptor request, check the live port
again before publication. Require the same connected state, route,
device address, active configuration value and device descriptor.
Repeat the device driver-key request and resolve it to a unique present
physical devnode again when a private join was used. Recheck the
current interface-to-node mapping and the service or stack binding
and other evidence used to decide RDC ownership or a Device link.
For class fallback, verify again the present HID interface group,
its physical-node and interface association and the usage evidence
that supplied eligibility. Build one present HID interface index and
cache node-to-physical candidate ancestry by DevInst on demand for the
USB report. Recheck the target collections' ancestry and capabilities
when verifying each row, and release the index when the USB report
finishes. Read the hub's chain to the controller once per hub walk and
stop child ancestry checks at the physical node already read for the
current evidence pass.
If the join used the single HID
interface exception, also revalidate the configuration evidence
proving that exception and the absence of a conflicting mapping.
For alternate selection or F1 based on pipes, require current complete
pipe evidence with the same validated matches and selection, including
the speed evidence used for F1. Charge all rechecks to the shared
allowances. An optional fact unused by a row creates no dependency.

Treat missing, changed or contradictory required evidence as
unresolved. Discard every staged row and count that depended on the
failed evidence, including an earlier sibling's pending output where
it shares that dependency. A failed connection or physical-node check
invalidates all output depending on that connection or node. Use section 12's
`USB connection status: changed while read` for detected changes.
Report missing required evidence with `USB request stage: connection recheck`
and `The USB request failed.` or the approved access-refusal line
when applicable. Any
replacement context or unknown count must be supported by the current
evidence. Mark unresolved coverage incomplete. This check governs
the pending hub output, including its reuse of HID facts from the
preceding part. Public APIs can detect only changes they expose.
Do not turn an access denial or missing answer into an empty
successful enumeration. Use section 12's `USB request stage: <stage>` and the listed stage
values with the available `USB controller alias: HCD<n>`,
`Port path: <path>` and `Interface: <value>`. Use
`USB connection status: <status>` for connection and open results
and `Descriptor read status: <value>` for descriptor results,
with their respective R4 status values and composite formats in
section 12. Include the approved access-refusal line on denial. The production adapter cannot identify a stall from a generic
type 22h error. Supported-path failures and unresolved coverage mark
the part incomplete through R1. In the normalized confirmed-stall
case the descriptor omission remains explicit and coverage is complete
only if valid class fallback resolves the usage. Unsupported systems,
absent aliases, ordinary empty ports and privacy exclusions do not
mark a report incomplete. Preserve R1's fatal sink/flush behavior
and release every acquired resource on all exits.

**Findings.** The HID class view emits no raw-descriptor findings or
invented offsets. F1, F4 and F6 use only completely classified and
permitted hub report data. For F1 match the selected interface and
alternate's interrupt IN endpoint uniquely to validated pipe evidence.
Use the USB 2.0 endpoint encoding (section 9.6.6, table 9-13):
wMaxPacketSize bits 10..0 give the bytes per transaction. For a
proved high-speed interrupt endpoint, bits 12..11 encode zero, one
or two additional transactions, so bytes per service interval are
the packet bytes times one, two or three respectively. Pass the
per-transaction bytes to F1, which counts packets rather than polling
intervals. Suppress F1 for reserved bits or transaction encoding,
invalid size or speed combinations, or ambiguous endpoint matches.
When speed is unproved and multiplier bits are set, suppress F1.
Use F3 only for independently measured actual and declared lengths
at an otherwise eligible interface, including a short reply, without
deriving anything from unclassified bytes. On the hub path the declared
length is the request length, so a full reply has no short-read F3.
A cut after a full read preserves both equal lengths and skips later
findings. A later output cut after an eligible short read preserves
its measured lengths and F3 without including any partial dump.
F2, F5 and F7 require driver evidence and are absent from hub output.
Keep R1 findings for the served driver's own descriptor.

**Fixtures and goldens.** Add `test/thidclass.inc` and
`test/tusbview.inc` to the report harness. Extend
`test/golden/report-full.txt` and add `report-r4-partial.txt` under
the same golden directory. Freeze the R1 volatile fields. Compare
the full report bytes and assert the following independently so
that each substituted behavior fails at the relevant boundary.

| Fixture | Check and mutant it catches |
|---|---|
| Win32 HID mouse, keyboard, digitizer and Consumer Control with nested and ranged caps | Full golden contains both HID length and cap types, signed ranges and link indexes. The fake rejects read/write HID opens and catches padding/cbSize errors, range expansion and fabricated bit offsets. |
| Security key, power and vendor HID collections, and a mixed USB input/vendor report descriptor | Page counts and withheld report bytes catch output before usage classification or output of a mixed raw report. Canaries are attached to the private paths and excluded caps. |
| CF-F3 under hidusb and the P14s under RDCTOUCH | Full golden shows the CF-F3 report read on the proper interface and the served P14s link once per view. R1's served P14s F1/F2 lines remain. This catches copying a served descriptor twice, assuming interface zero and emitting hub F2/F5/F7. A hub variant with a known longer input than its selected endpoint asserts F1 independently. A split P14s/composite variant asserts from the request ledger that the served interface is never queried with type 22h even if the golden would match; assert the Windows sibling request and shared configuration placement in both parts. |
| Two identical RDC devices, an identical Windows-owned peer, and a distinct same-model interface of a composite device | Unique links resolve to R1 ordinals; ambiguous links are withheld and the Windows-owned peer remains listed. Catches first-VID/PID match, collection-to-whole-device suppression and fallback from the wrong interface. |
| HCD alias gaps, duplicate XP interface alias, root hub and two external hubs | Golden numeric route, parent hub, allowed location, controller PCI and service. Catches stopping at the first alias gap, duplicate enumeration and reversing the parent path. The handle ledger rejects holding the controller during a hub visit or any ancestor hub during recursion. Shuffle PnP/HID enumeration with fixed R1 indexes and compare every byte. Separately renumber slots as specified above and check referenced identity and ordinal independently. |
| 2000 legacy, XP EX, each unsupported EX error, denial, malformed EX and pipe truncation | Assert exact connection requests, speed and prefix-only partial result on too many pipes. Independently reject fallback on denial and decoding a partial pipe list. Empty, failed enumeration and other connection statuses assert separate outcomes and catch swallowing a failed port. |
| 98 SE/Me alias controller with driver key and PCI model ID but no address | Assert the public HCD driver-key request, typed CM driver-key join, PCI ID and verified port path with unavailable PCI location. Use distinct namespace property-number sentinels to catch querying a different property as the address. |
| Multiple configurations with configuration value distinct from index, two HID alternates and nonzero string indexes | Assert same buffer, zero initialization, exact lengths on both sides, port, request fields and descriptor sequence for both type 02h passes and type 22h. Independently reject prefix-only input, oversized output, mismatched second headers, unread or duplicate value candidates, another alternate's endpoint and any string request. |
| ID-listed non-HID and high-bandwidth interrupt IN | Assert the non-HID identity/route row and no raw descriptor details. Reject a mutant dropping the ID-list exception. For the endpoint use a valid high-speed word with nonzero transaction bits and assert F1's masked packet bytes and packet count. Reject the raw-word mutant and assert suppression for reserved encodings and ambiguous pipes. |
| Generic type 22h failure and normalized confirmed stall | Adapter fixture returns a generic Win32 failure and asserts the generic line, independently rejecting a mutant that turns it into a stall. A separate policy fixture injects confirmed stall with a valid same-interface fallback and asserts the explicit refusal and omission. |
| Same-model peer or second interface blocked, with the only readable collection elsewhere | No target eligibility or descriptor disclosure; assert unknown coverage and reject the mutant that authorizes the target from the unrelated collection. Also exercise a positive physically joined single-HID-interface fallback. |
| Permitted first collection followed by malformed, disallowed or truncated collection and valid same-interface class fallback | No report bytes, item/field table or parsed findings. Assert eligibility and report classification separately, with F3 lengths only for the eligible short reply. Reject mutants that export or fully classify a short or malformed prefix or dump a fully classified mixed report. |
| Full-length Global-only report with valid same-interface class fallback | The fallback permits validated device and configuration data. Assert no report bytes, item/field tables or parsed findings. Reject disclosure based on an empty set of roots. |
| Two interfaces on a USB device with the same final connection tuple | After the last descriptor request, vary the physical driver-key/devnode join, HID interface association or ownership evidence, and separately the pipe evidence used for both siblings' alternate selection or F1. Assert that both reads were staged, dependent output and its count deltas from both siblings are discarded, and another verified device remains. Repeat with required evidence missing. |
| Slot-only R1 tie linked privately to distinguishable rows in another part | Swap the live slots of otherwise identical detail rows independently of the fixed-slot shuffle. Assert the normalized report bytes match and both views withhold individual references while retaining verified RDC ownership. |
| Absent versus denied HCD aliases without controller interfaces; denied hub or request; unsupported OS gates | Partial golden and call ledger reject conflating absence with denial, elevation retries and 95/NT 3.x/4.0 probes. |
| Missing required versus optional parent exports | Exercise production load and resolve with an unload ledger. Exercise both CM DLLs exporting the same function and SETUPAPI supplying a missing CFGMGR32 export on each OS path. Mutants that reverse their priority, allow a missing required export or disable the whole reader on an optional parent export fail separately. |
| Attributes Size, failed arrays, zero groups and oversized successful counts | The fake rejects incorrect HIDD_ATTRIBUTES.Size and incorrect count widths. Assert the exact zero count and no call for each zero group. Separately assert the exact unavailable line for each failed, over-budget or rejected link, value or button group across the applicable report types, with no partial entries and independent groups retained. Mutants accepting a successful count beyond capacity fail separately for each array kind. |
| Malformed names and ID lists, spoofed USB location, string child, malformed descriptor framing, short reads and a replug | Canary absence in ordinary and explicit output, F3 where permitted and no stale join. Catches unbounded reads, raw copies, partial descriptors passed off as complete and loss of readable sibling records. |
| Two controllers with unavailable PCI location, identical numeric paths and distinct records | Shuffle aliases and enumeration and compare every byte, including tied public keys resolved by emitted content and applicable failure rows. |
| Each count/byte limit at and one over, combined work across devices, parent cycle, repeated hub and injected allocation/fetch failure | Assert exhaustion before the next call, including the final rechecks, and retention of later report parts. Reject resetting budgets per device and issuing more requests after the sink caps. Check the balanced cleanup ledger. |
| Device request that stays pending after cancellation | Assert overlapped opens and submissions, the 2-second wait, issuing-thread cancellation, exact `timed out` stage/status, retained request storage, no further R4 reads and an incomplete part 4. Assert that parts 5 onward are written. Reject synchronous submission and a mutant that waits for completion after cancellation. |
| Storage device with `bDeviceClass` 00h and interface class 08h, no HID evidence or ID-list entry | With a readable PnP join, assert no type 02h header or body and no type 22h request. Use the same device unjoined and assert that the class fallback admits type 02h. Include a class 08h peer with positive HID evidence. Reject a mutant that fetches configurations for every connected port. |
| Busy USB/HID enumerators and unrelated present nodes | Only indexed enumerators and lazily visited controller chains consume index entries. Assert the pre-part-4 call ceiling of 4096 and that part 4 can still read after that share is exhausted. Separately exhaust the part 4 reserve plus carried-over calls or the 16 MiB descriptor work allowance and assert that every part that skips reads is incomplete and prints `Stopped at the read limit.` once. |
| Present HID interface, controller interface and downstream hub that vanish before open | Assert each reader's exact changed status and incomplete part, with no stale rows and readable siblings retained. Reject ordinary absence and generic-open-failure mutants. |
| Full-length report with render cut | Assert both equal lengths, the cut note, absence of short-read F3 and no later findings. |
| Eligible nonempty short read with a later output cut | Assert measured actual and declared lengths, F3 retained through the cut, and absence of a partial report dump. |
| Full emitted wording and ledger | Assert complete HID attribute, route, request-context, omission/status, failure and fallback lines, including all unavailable variants. Check every fixed literal and token against the exact approved and Awaiting approval (slice R4) entries in section 12. |

**Imports and owed readings.** Use ANSI Win32 entry points that the
clients already import for loading, opening, I/O and memory. Resolve
HID.DLL, SetupAPI and configuration manager exports at run time.
Use `reportabi.h` in both toolchains. Resolve overlapped-I/O entry
points at run time where they are outside the existing allowlist,
including `CancelIo` where needed. If a required entry point is missing
on a supported system, mark part 4 incomplete with
`The USB request failed.` and issue no device IOCTLs. Keep all existing
static import allowlists. Run the existing import check on
every affected Win32 build, including the early NT image. Compare
the static PE import sets before and after for each build, against
its existing allowlist. Exercise each missing required export and
the optional parent exports through the production binder. Check the resource
string ledger against the exact entries in section 12 before adding
new literals to product code.

- 98 SE and Me, each with a keyboard or mouse and a Windows-owned
  USB touch model: record the actual zero-access HID open,
  attributes, preparsed/caps results and observed share behavior.
  With the touch model left to Windows, record HCD discovery, root
  and downstream hub opens, port count, legacy connection information,
  type 2 header/body and 22h responses, including returned lengths
  and refusals. For each WDM `DeviceIoControl`, record whether the
  call returns pending or synchronously and its elapsed time. For
  pending calls, record the completion or timeout and the elapsed wait.
  Accept synchronous returns and record that the request has no
  deadline where the call returns synchronously after blocking.
  Exercise an external hub where the fixture permits.
- Windows 2000 with a Windows-owned USB touch device and an external
  hub where available: record HCD alias and controller driver-key
  discovery, root and downstream hub opens, legacy connection
  information, type 02h header/body and type 22h results, returned
  sizes and refusals. The call ledger must show no EX request.
- XP with the CF-F3-shaped model under hidusb: establish the
  controller-interface and EX path, the report descriptor read or
  refusal, and the parent-chain route against the observed topology.
- Vista x86 and 7 x64, each as a standard unelevated user: record
  controller and hub open outcomes and each hub request's result
  separately, including type 2 and 22h. Verify that the same save
  continues with the later parts after denial. An elevated run, if
  recorded separately, cannot stand in for the unelevated reading.

These are proposed guest legs. Record the actual system and stack,
device, observed calls and result under `docs/testing/` when the legs
run. The R4 wording is draft until approved in section 12.

## 12. User-visible strings

The maintainers approved this wording and the strings list of slice R1b.
HID item and usage names are specification terms and are outside this list.

The slice R2 finding `The report descriptor read failed.` and the level 1 log line of section 4.7 are approved too.

The slice R3 reason 48 short text `TrackPoint pass-through not opened` is approved too.

Awaiting approval (slice R3): the report note `pending platform interface`.

Awaiting approval (the profile sub-part of section 4.2): `Packets with a frame:`, `Packets dropped:`, `Frames lost:`, `Failed acknowledgements:`, `Row interface:`, `whole device`, `any`, `Row interface class:`, `Interface class:`, `unknown`, `Unknown`, `HID reports`, `Vendor packets`, `Vendor packets on bulk pipes`, `Device sends:`, `Decoder:`, `Start program:`, `Quirks:`, `Source:`, `No profile row names this device; the default profile is used.`, `A test-only profile row.`, `Controller firmware:`, `Profile`.

- **Report headings:** `Device detail`, `Device <device_number>: <image> index <index>, <transport>`, `Identity`, `Binding`, `USB descriptors`, `HID descriptor`, `Report descriptor`, `Presented descriptor`, `Features read at start`, `Protocol state`, `Transfers`, `Calibration in force`, `Reports`, `Status`, `HID devices Windows serves`, `USB devices winhid does not serve`, `USB route`, `Platform inventory`, `Refused start`, `Calibration store`.
- **Report notes:** `Dropped to fit the answer: the presented descriptor.`, `Dropped to fit the answer: the reports.`, `usage unknown`, `not kept by this driver`, `not read on this system`, `see Device <device_number>`, `Cut at the size limit.`, `After the cut, not judged.`, `changed while read`, `read now, not at start`, `The device refused this request.`, `Windows refused this request without administrator rights.`, `The HID class gives programs neither the report descriptor nor bit offsets; this is its reading of the device.`, `<n> other HID collections (usage pages <list>).`, `the platform is not installed`, `The running driver is build <running_build>; the file is build <file_build>. Restart to use the file.`, `The saved calibration is not the one in use.`, `CRC valid`, `CRC not valid`, `The keyboard's identity is not read on this system.`
- **Ordinary saves:**
  - `Reports are not saved in this file.`
  - `The log level is 2: pointer and touch reports are in the log; this file leaves them out.`
- **Log levels:**
  - `<driver> log level: <level>`
  - `<driver> log level: <unreadable>`
  - `The log level is 2: pointer and touch reports are in the log.`
  - `Pointer and touch reports may be in the log.`
- **Calibration comparison:**
  - `Calibration comparison for device: <device_number>`
  - `The saved and in-use calibrations could not be compared.`
  - `The saved calibration could not be checked.`
- **Calibration store:**
  - `Serial touch store`
  - `binding <index>`
  - `Saved calibration: <outcome>`
  - `Backup calibration: <outcome>`
  - `Saved calibration CRC: <outcome>`
  - `Backup calibration CRC: <outcome>`
  - `valid`
  - `not valid`
  - `unavailable`
  - `<unreadable>`
  - `damaged (format)`
  - `damaged (check value)`
  - `invalid calibration`
  - `damaged value (type or size)`
  - `absent`
  - `No stored calibration.`
  - `Calibration store could not be read.`
  - `Fit from the backup calibration.`
  - `Mode: <n>`
  - `Points: <n>`
  - `Fit term: <value>`
  - `Flags: <value>`
- **Binding identity:**
  - `RDCHID.VXD and RDCTOUCH.SYS`
  - `USB binding`
  - `I2C binding`
  - `Serial binding`
  - `unrecognized binding <ordinal>`
- **Image details:**
  - `File: <driver_file>`
  - `File: RDCTOUCH.SYS`
  - `File: renamed driver file`
  - `Size: <size> bytes`
  - `SHA-256: <hash>`
  - `SHA-256: <unreadable>`
  - `File version: <version>`
  - `File version: <unreadable>`
  - `File build: <build>`
  - `File build: <unreadable>`
- **I2C identity evidence (platform inventory):**
  - `Controller path: <not queried|present|absent|invalid|truncated|ambiguous>`
  - `_HID source: <flags>`
  - `_CID source: <flags>`
  - `_STA source: <flags>`
  - flags: `literal`, `returned`, `method`, `written`, `evaluated`, or `not supplied`
- **Refusals:**
  - `Refused start with no matching refusal record`
- **Findings:**
  - `Input report <id> is <n> bytes; the interrupt IN endpoint carries <m>: one report takes <t> transfers.`
  - `The driver reads <m> bytes; input report <id> is <n> bytes.`
  - `The driver reads <m> bytes (<t> packet) for input report <id> of <n> bytes.`
  - `The driver reads <m> bytes (<t> packets) for input report <id> of <n> bytes.`
  - `<n> contacts declared; the driver serves <m>.`
  - `Collection depth limit at offset <offset>.`
  - `End Collection without Collection at offset <offset>.`
  - `Field limit at offset <offset>.`
  - `Push depth limit at offset <offset>.`
  - `Report ID limit at offset <offset>.`
  - `The report descriptor is <n> bytes; <m> were declared.`
  - `The HID descriptor declares <n> bytes; the report descriptor block declares <m>.`
  - `Collections not closed: <count>`
  - `Pop without Push at offset <offset>.`
  - `An item runs past the end at offset <offset>.`
  - `Report <id> is longer than 65535 bits.`
  - `Report ID 0 at offset <offset>.`
  - `Invalid Report ID size at offset <offset>.`
  - `Reports with and without a Report ID.`
  - `A main item outside any application collection at offset <offset>.`
  - `No Contact Count Maximum feature.`
  - `No Device Mode feature.`
  - `No In Range usage.`
  - `A pen collection.`
  - `Vendor collections: <list>.`
  - `Vendor collections: <list>. The driver ignored <n> collections.`
  - `The driver ignored <n> collections.`
  - `Not judged: the length of input report <id> is not known.`
  - `Invalid short item at offset <offset>.`
  - `Incomplete: the snapshot needs <size> bytes.`
  - `Not judged: the active setting is not known.`
  - `1 contact declared.`, `<n> contacts declared.`
  - `Invalid or excessive local usages at offset <offset>.`
  - `Application limit at offset <offset>.`
  - `The configuration is <n> bytes; wTotalLength declares <m>.`
  - `USB endpoint count does not match bNumEndpoints.`
  - `USB interface count does not match bNumInterfaces.`
  - `Duplicate USB endpoint address in one interface setting.`
  - `Duplicate USB interface and alternate setting.`
  - `USB endpoint appears before an interface.`
  - `USB interface association declares no interfaces.`
  - `USB HID subordinate descriptor count does not match its length.`
  - `HID over I2C wHIDDescLength is not 30.`
  - `HID over I2C bcdVersion is not 0100h.`
- **Inventory outcomes:** `taken`, `not taken`, `no answer`, `RMI4 found`, `ELAN found`, `not tried`, with the reason short names of record 0006, 4.4 (approved).
- **Status program:**
  - Already approved: `Quick save (report + snapshot)` (record 0007, 10.2), `Diagnostics` (record 0013, 11), and the result text `The report is saved in <path>.` (record 0006, 12).
  - From record 0007, 10.5: `The files could not be saved.`
  - New: `Saved with parts missing. See the end of the report.`, `A quick save is running.`
  - A save from the status icon or its key ends with a notice, not a window: `Saved to %s.`, followed by ` Click to open the folder.` where the notice takes a click, and on a new line `Not saved: %s. See the end of the report.` where parts are missing. A balloon holds 255 characters: the list of parts gives way, ending `...`, and the path is never cut; a text still too long goes to the program's own notice. A balloon is used where the shell shows one, the icon is there and the user has not switched balloon tips off; otherwise the program's own notice at the tray corner, which takes no focus and closes by itself. The small window is used only without a tray or when that notice cannot be made.
  - A part no save on a system can have does not count as missing: on Windows 95 to Me the SMBIOS strings and the DOS USB driver query, on Windows 98 and Me a HID collection's hardware ID, and a build stamp in a file that carries none.
- **Settings:** `Quick-save key:`, `Off`, `Ctrl+Alt+F12`, `Ctrl+Shift+F12`, `Ctrl+Alt+F10`, `Ctrl+Alt+F9`, `Another program uses this key. Choose another in Settings.`
- **Win16 and early status menus:** `Save Report`.
- **Registry value name:** `RdcHidRefusedStart`.
- **User documentation:** RDCTOUCH writes RdcHidRefusedStart (REG_BINARY, at most 8232 bytes) beside RdcHidRefusal when it refuses to start a device. The value holds the USB descriptors and the report descriptor that the driver read before it refused, for the device report. Each refused start replaces it. A later successful start deletes the value on Windows 2000 to 7. On Windows 98 and Me, RDCTOUCH runs under NTKERN and empties the value after a successful start. The device report treats an empty value as absent.

- **Image resource labels:**
  - `Build`

- **HID decoder labels:**
  - `Items`
  - `Report table`
  - `<offset>  <item_bytes>  Long item <tag>h, length <length>`
  - `<offset>  <item_bytes>  Reserved item`

- **Device detail and protocol labels:**
  - `Baud: <value>`
  - `Bytes: <bytes>`
  - `Class: <value>`
  - `Command register: <value>`
  - `Contacts served: <value>`
  - `Data bits: <value>`
  - `Data register: <value>`
  - `Declared length: <value>`
  - `Descriptor read status: <value>`
  - `Frames: <value>`
  - `Framing errors: <value>`
  - `HID descriptor register: <value>`
  - `Ignored collections: <value>`
  - `Input register: <value>`
  - `Interface: <value>`
  - `Last failure status: <value>`
  - `Length as read: <value>`
  - `Length: <value>`
  - `Long transfers: <value>`
  - `Longest input report: <value>`
  - `Longest transfer: <value>`
  - `Maximum input length: <value>`
  - `Maximum output length: <value>`
  - `Output register: <value>`
  - `PID: <product_id>`
  - `Parity: <parity>`
  - `Port base: <value>`
  - `Port: <port>`
  - `Read buffer: <value>`
  - `Read failures: <value>`
  - `Report descriptor length: <value>`
  - `Report descriptor register: <value>`
  - `Report ID: <report_id>`
  - `Reports delivered: <value>`
  - `Resynchronisations: <value>`
  - `Rotation: <value>`
  - `Short transfers: <value>`
  - `Speed (kHz): <value>`
  - `Stop bits: <value>`
  - `Stream check: <value>`
  - `Subclass: <value>`
  - `Transfers completed: <value>`
  - `USB configuration descriptor`
  - `USB device descriptor`
  - `Unknown report IDs: <value>`
  - `Unknown transport`
  - `Usage page: <value>`
  - `Usage: <value>`
  - `VID: <vendor_id>`
  - `Why: <reason>`
  - `_CID: <compatible_id>`
  - `_HID: <hardware_id>`
  - `bcdDevice: <value>`
  - `bcdVersion: <value>`

- **USB transfer types:**
  - `Bulk`
  - `Control`
  - `Interrupt`
  - `Isochronous`

- **Status, platform and driver labels:**
  - `ACPI input node`
  - `Activity available`
  - `Activity available to this caller.`
  - `Activity unavailable`
  - `Activity withheld.`
  - `Binding refused`
  - `Calibrating`
  - `Calibration valid: <value>`
  - `Capture`
  - `Capture-ready with delivery off`
  - `Device fault`
  - `Devices listed: <value>`
  - `Enabled`
  - `External mouse`
  - `Fault or refused`
  - `Fit required: <value>`
  - `Get diagnostics`
  - `Get log`
  - `Get snapshot`
  - `I2C HID candidate`
  - `I2C controllers claimed: <value>`
  - `I2C controllers: <value>`
  - `INI writer gate`
  - `Image flavour: <value>`
  - `Kind: <value>`
  - `List devices`
  - `Manual off`
  - `Manual pad toggle`
  - `Mouse capture`
  - `Mouse wait`
  - `Native`
  - `Optional fit`
  - `Options word: <value>`
  - `PS/2 keyboard`
  - `Pad policy`
  - `Pass-through device`
  - `Pen in range`
  - `Platform capabilities: <value>`
  - `Platform interface: <value>`
  - `Platform pairing: <value>`
  - `Platform version: <value>`
  - `Pointer delivery`
  - `Policy unavailable`
  - `RDCHCF32.EXE`
  - `RDCHCFN.EXE`
  - `RDCHMON.EXE`
  - `RDCTAPI.DLL`
  - `Reset`
  - `Running build: <value>`
  - `SMBus address probed`
  - `SMBus controller`
  - `Serial stream unverified`
  - `Shared tuple`
  - `Snapshot detail`
  - `Status could not be read.`
  - `Status id: <value>`
  - `Status table overflow.`
  - `Status unavailable, error: <value>`
  - `Status unavailable.`
  - `Stream check`
  - `Supported functions: <value>`
  - `Touch functions`
  - `Touching`
  - `USB touch`
  - `Unknown inventory entry`
  - `Unknown outcome`
  - `Wheel wait`
  - `Wheel zoom`
  - `_CID count: <value>`
  - `none`
  - `pad`
  - `screen`

- **USB descriptor line formats:**
  - `USB device, bcdUSB <version>h, class <class>h, subclass <subclass>h, protocol <protocol>h, EP0 max packet <n>`
  - `  VID <vid>h, PID <pid>h, bcdDevice <version>h, manufacturer index <index>, product index <index>, serial index <index>, configurations <n>`
  - `USB configuration <n>, total length <n>, interfaces <n>, string index <index>, attributes <flags>h, bMaxPower <n>`
  - `Interface <n>, alternate <n>, endpoints <n>, class <class>h, subclass <subclass>h, protocol <protocol>h, string index <index>`
  - `HID descriptor, bcdHID <version>h, country <n>, descriptors <n>`
  - `  Descriptor type <type>h, wDescriptorLength <n>`
  - `Endpoint <address>h, <transfer_type>, wMaxPacketSize <n>, bInterval <n>`
  - `Descriptor type <type>h, length <n>`

- **HID field and binding line formats:**
  - `    Bit <offset>, size <size>, count <count>, usage <first> .. <last> (through <end>) (last usage repeats <n>)`
  - `      Logical <logical_min>..<logical_max>, physical <physical_min>..<physical_max>, unit <unit>h, exponent <exponent>`
  - `      <data_kind>, <field_kind>, <position_kind>, Null (<flags>h)`
  - `<type> report <id>h: <n> bits, <n> bytes`
  - `<type> report <id>h: more than 65535 bits`
  - `<field>, bit offset <offset>, bits <size>`

**Awaiting approval (slice R4)**

The following report strings, values and composite formats are drafts
for maintainer approval.

- **HID attributes and capabilities**
  - `HID class information is unavailable.`
  - `Some HID collection information could not be read.`
  - `HID collection status: changed while read`
  - `Hardware ID: <id>`
  - `Hardware ID: <unreadable>`
  - `HID VID: <four hex digits>h`
  - `HID PID: <four hex digits>h`
  - `HID version: <four hex digits>h`
  - `HID VID: <unreadable>`
  - `HID PID: <unreadable>`
  - `HID version: <unreadable>`
  - `Input report length: <n> bytes`
  - `Output report length: <n> bytes`
  - `Feature report length: <n> bytes`
  - `Link collections: <n>`
  - `Link collections: unavailable`
  - `Link collection <n>: parent <n>, type <n>, usage page <page>h, usage <usage>h`
  - `<type> value capabilities: <n>`
  - `<type> value capabilities: unavailable`
  - `<type> button capabilities: <n>`
  - `<type> button capabilities: unavailable`
  - `  Report <id>h, link <n>, usage page <page>h, usage <usage>h`
  - `  Report <id>h, link <n>, usage page <page>h, usages <first>h..<last>h`
  - `    Bit size <size>, count <count>`
- **USB route fields and values**
  - `Port path: <path>`
  - `Port path: not read on this system`
  - `Parent hub: <path>`
  - `Parent hub: Root hub`
  - `Parent hub: not read on this system`
  - `Host controller: <pci_id>`
  - `Host controller: not read on this system`
  - `Controller service: <service>`
  - `Controller service: not read on this system`
  - `Windows USB location: <location>`
  - `Windows USB location: not read on this system`
  - `PCI location: <value>`
  - `PCI location: not read on this system`
  - `USB speed: <speed>`
  - `USB speed: not read on this system`
  - `low speed`
  - `full speed`
  - `high speed`
  - `non-low speed`
- **Reader messages and request context**
  - `USB controller could not be opened.`
  - `USB hub could not be opened.`
  - `The USB controller did not answer these requests.`
  - `The USB request failed.`
  - `<n> (usage unknown)`
  - `The report descriptor includes collections whose details are withheld.`
  - `The matching Device entry could not be identified.`
  - `USB controller alias: HCD<n>`
  - `USB request stage: <stage>`
  - `USB connection status: <status>`
- **Read limit note**
  - `Stopped at the read limit.`
- **Descriptor read status lines**
  - `Descriptor read status: absent`
  - `Descriptor read status: short`
  - `Descriptor read status: malformed`
  - `Descriptor read status: failed`
  - `Descriptor read status: refused`
  - `Descriptor read status: stalled`
  - `Descriptor read status: changed while read`
  - `Descriptor read status: timed out`
- **USB request stage values**
  - `controller open`
  - `controller driver key`
  - `root hub name`
  - `hub open`
  - `hub information`
  - `connection information`
  - `connection recheck`
  - `downstream hub name`
  - `device driver key`
  - `configuration header`
  - `configuration body`
  - `report descriptor`
- **USB connection status values**
  - `failed enumeration`
  - `general failure`
  - `overcurrent`
  - `insufficient power`
  - `insufficient bandwidth`
  - `hub nested too deeply`
  - `device in legacy hub`
  - `enumerating`
  - `reset`
  - `unknown`
  - `incomplete pipe list`
  - `malformed`
  - `failed`
  - `refused`
  - `changed while read`
  - `timed out`
- **Composite formats**
  - Use the existing Logical/physical/unit format with value caps and
    `Input`, `Output` and `Feature` for `<type>`. Print 0 for a zero-count
    capability group and `unavailable` for a failed, rejected or
    over-budget group. Omit entries for either case.
  - Reuse `Interface: <value>`, VID, PID, bcdDevice, Device reference
    and length formats where applicable. Use a decimal interface
    number for report-descriptor request context.
  - A failed request prints its stage, available public context (alias,
    port path, interface) and its status or refusal line. Use the HID
    collection status line once for a vanished HID path and the USB
    connection status line at the open stage for a vanished controller
    or hub path. Use the connection or descriptor status line on a
    timeout according to the request kind.
  - Alias numbers and port numbers are decimal. Separate port path
    components with periods. Format `<pci_id>` as four hex digits
    each for PCI vendor and device, separated by a colon. Windows USB
    location uses only `Port_#nnnn.Hub_#nnnn`. `PCI location: <value>` uses eight hex digits for
    `(bus << 8) | (device << 3) | function`. Use `Parent hub: Root hub`
    for a proved root parent and only the listed values for speed.
    Use the existing `usage unknown` token in the unknown count.
  - Use the listed descriptor status lines for omitted or short
    descriptors. A successful zero-payload reply is `absent`. A
    nonempty payload below the declared length is `short`. A dump
    capped after a complete read uses the existing cut text and
    retains the original length and acquisition status.

## 13. What this amends

1. Record 0006, 6.3 and record 0007, 10.3: the part list is section 4.1's. "The report holds no raw device state: that is the snapshot's" is replaced by section 4.2: the report holds the decoded snapshot, and the raw files stay in the snapshot set, re-serialized (section 8).
2. Record 0006, 7.1: winhid's report reads, through the hub, the descriptors of USB devices with a HID interface or a winhid id, and the route of those devices (section 4.8). It lists no other device of the USB tree and names no other tool.
3. Record 0007, 8.4 and 10.4: Get snapshot serves I2C devices, with the blocks of 5.2, the driver scope of 5.3 and capability bit 13. `HID_SNAPSHOT_MAX` and the client's 4096-byte buffer give way to `RDCH_SN_MAX` and the retry rule.
4. Record 0002, section 24: RDCTOUCH serves Get snapshot, sets bits 11 and 13, and writes `RdcHidRefusedStart`.
5. Record 0008, section 6: the NT images' snapshots carry section 5's blocks. RDCHIDI writes `RdcHidRefusedStart` in `Diagnostics`, which uninstall removes with the key.
6. Record 0010 and task 5.10: the DOS and Win16 reports hold section 4's parts, split as section 7 says. The DOS I2C module re-reads its descriptors on request. `RDCHID.386` forwards module snapshots. `RDCHDRV.SYS` records its path.
7. Record 0011, section 3.4: amended by section 8, including the fit's terms in the report (maintainers' answer to question 3).
8. Record 0013, section 4: the status programs' menu items and the quick save (section 3), `QuickSaveKey` off by default (maintainers' answer to question 9), and the `asInvoker` manifest on `RDCHCFN` too. The resource builds with the NT 3.1 subsystem and the NT 3.1 import floor. NT 3.1 and 3.5 ignore it.
9. Record 0013, section 10: "binding, revision, tokens and IDs are never exported" is kept, with one exception: the report exports the fit's terms, mode, points and rotation, the store's health, CRC valid or invalid, and revision the same or different (section 8).
10. `src/include/rdchctl.h`: `RDCHCAP_SNAPSHOT_DETAIL`. `src/include/rdchdiag.h`: block types 10 to 26, `RDCH_SN_MAX`, `RDCH_SN_F_DROPPED` and `RDCH_SN_F_REFUSED`.
11. Roadmap: task 5.13 covers R1 to R5 and R7, in release 1 (maintainers' answer to question 1). R6 is carried out under task 2.9, already in release 1. R2 also serves task 5t.11.

## 14. Questions for the maintainers

Questions 1, 3, 9 and 11 have the maintainers' answers. Each other question has a recommended option, which is the working answer under the maintainers' standing instruction until they decide otherwise.

1. **Release.** (a) In winhid release 1, since release 1 includes the status program and the report is how its problems come back. (b) After release 1. **Maintainers' answer: (a), release 1.**
2. **Record form.** (a) This new record, amending 0006, 0007, 0011 and 0013. (b) An amendment section inside record 0013. Recommended: (a). The report is the subject of records 0006 and 0007; 0013 gains only its menu items.
3. **Calibration in the report.** (a) Status flags, the store's health, and the fit's integer terms. (b) Record 0011, 3.4 as it stood: presence and eligibility only. **Maintainers' answer: (a), the fit's terms are in the report.** This amends record 0011, 3.4 and record 0013, section 10 (section 8). The report gives the outcome of the seal CRC check and the producer's revision comparison.
4. **Descriptor bytes in the ordinary report.** (a) Allowed, as validated typed blocks (section 8). (b) Only in the snapshot's raw files. Recommended: (a). The field dumps needed exactly these bytes.
5. **USB and HID devices winhid does not serve.** (a) The HID class's parse through `HID.DLL` where it exists (4.4), and, for USB devices, the device and configuration descriptors with the pipes, and a best-effort report descriptor, through the hub (4.8). (b) Hardware ids only. Recommended: (a). The HID class gives programs no raw report descriptor, but the hub route gives the USB descriptors, and the report descriptor where the device answers a request sent to the device. On 98 SE the hub route has answered a guest reading with a USB mouse; the other 98 SE and Me cases are owed (4.8).
6. **USB strings.** (a) No string descriptor is read, from a driver or through the hub; indexes only. (b) Read the manufacturer and product strings. Recommended: (a). Some devices stall on string requests, and Windows' view already names the device.
7. **DOS I2C descriptors.** (a) Re-read on request under the module's bus lock, with the pause and limits of 5.4. (b) A resident copy, up to 4 KB of conventional or upper memory per device. Recommended: (a).
8. **Status program menu.** (a) `Quick save (report + snapshot)` in the tray menu and fallback window; `Diagnostics` opens the client window with File > Save Report. (b) Also a `Save Report...` item with its own Save dialog in the status program. Recommended: (a): one Save dialog, one writer.
9. **A quick-save key.** (a) `QuickSaveKey`, off by default, with four keys offered. (b) No key. **Maintainers' answer: (a), the `QuickSaveKey` setting, off by default.**
10. **Item and usage names.** (a) Names from the HID specification and usage tables in a fixed table, checked as specification terms rather than wording, with the number always printed. (b) Numbers only. Recommended: (a).
11. **The NT snapshots in release 1.** Task 2.9 (the NT images' control functions) is already in release 1. This record adds to it the snapshot content: blocks 10, 17, 20, 21 and 24, RDCHIDI's kept descriptors, and its refused-start capture. (a) Carry that content in release 1 as slice R6. (b) Task 2.9 without it. Either way the report itself does not wait for R6: without bit 13, an NT image's devices show `not kept by this driver`. **Maintainers' answer: (a), carried out as slice R6 by the report lane.**

## 9x client stack and registry reads

The client keeps variable report work and large fixed scratch objects on
the heap, or in the caller's allocated workspace. Failure to acquire
scratch space uses the existing incomplete or failed result for the
operation. The 9x registry walk formats each leaf outside its recursive
enumerator. Inventory text is terminated within the supplied buffer.
The Devices section builds its USB PnP index only for served USB rows.
The later USB section can acquire the index for its own reads.

The 9x entry point touches the reserved stack in page order with bounded
recursion and leaves space for the loader and the entry frame. The build
checks both client images for large fixed stack allocations. Report
contents, the import floors and the stack reserve stay the same.
Host fixtures cover registry termination, allocation failures, and the
USB index gate. The 98 SE and Me report runs cover startup and collection.
