# 0006: troubleshooting information and logging

Status: Accepted (the maintainers' blanket agreement of records; the questions of section 14 are answered). This record changes no code. The maintainers decided that it is designed now, and that it is built with task 3.2 (the winhid VxD) and the NT package tasks, and on the client side with the settings program's tasks (record 0001, section 11). It amends record 0001 where section 13 below says so.

It is modelled on what rdc-usb-windows already has: the USB Tree's report (its `docs/using/usb-tree.md`, "The report", and `docs/using/tree-command-line.md`), the start-failure record its controller drivers write (`RdcUsbStartFailure`, its `src/include/rdcu_sfr.h`: a versioned `REG_BINARY` in the controller's driver key, read after Windows has unloaded a failed driver) and the log rings its Tree reads through the controller's own device. Those files were read for reference; nothing is copied from them. The layouts below are this repository's own.

## 1. What this record decides

1. A driver log on every system: a ring per driver with a fixed size budget, the levels, how the client reads it, the debug copy kept for development, and what an overflow loses (section 3).
2. A refusal record for every device or controller winhid declines, fails to start or serves only in a reduced way, kept where it can be read after a restart (section 4).
3. The detection evidence the drivers keep for each device (section 5).
4. The report: a Save report button on the settings program's Devices page and the command lines `/report`, `/log` and `/settings`, with the DOS program's form, and what a report never holds (section 6).
5. How this lives beside rdc-usb-windows' USB Tree and beside the platform's input code (section 7).
6. The roadmap tasks (section 11), the checks and tests (sections 9 and 10), and the strings (section 12).

## 2. What exists today

- **NT 3.1 to 7** (`RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS`): the shared host file `ntos.c` (referenced from the pinned platform checkout, record 0001, 7.3) keeps the last 32 KB of each image's log in a non-paged ring (`OsLogStr`, `OsLogRead`), and copies each line to the kernel debugger, or to a serial port when `DebugPort` holds its base address. `platutil.c` (also shared) drops lines above `DebugLevel` (`UsbLog`). Nothing outside the driver reads the ring yet: the NT control device is task 2.5.
- **95, 98, Me, Windows 3.x enhanced mode and DOS** (the VxD and the DOS core): the shared `winlib.c` keeps a 16 KB ring of everything `kprintf` prints (`log_copy`), with no level, and copies each line to the debug port when the `/D` option is given (`/COM1` for the serial port, `/S` for the screen; `hostopt.c`). The DOS core answers the API's log function (`WINF_LOG`, `corent.c`).
- **`RDCTOUCH.SYS`**: `DbgPrint` only.
- **Refusals** are log lines only. The I2C owner start refusals of record 0004 (I2C owner start diagnostics) are logged once per PCI owner and reason, in a list of eight. Nothing is kept across a restart, and a failed Plug and Play start on 2000 and later leaves nothing once Windows unloads the driver.
- **Detection** results are log lines only (record 0001, 11.4, "Probe results in the logs only").

## 3. The driver log

### 3.1 The rings and their budget

One ring per driver image, not per device; each line names its device. Sizes are fixed at build; nothing is allocated when a line is written.

| System family | Driver | Ring | Start head | Where |
|---|---|---|---|---|
| DOS, Windows 1.x to 3.x real and standard mode | `RDCHDRV.SYS` with `RDCHCORE.BIN` | 16 KB | 2 KB | The 32-bit core's extended memory; no conventional memory |
| Windows 3.x enhanced mode | `RDCHID.386` | 16 KB | 2 KB | Locked VxD data |
| 95, 98, Me | `RDCHID.VXD` | 16 KB | 2 KB | Locked VxD data |
| NT 3.1 to 4.0 | `RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS` | 32 KB each | 4 KB each | Non-paged pool, the shared `ntos.c` ring |
| 2000 to 7, x86 and x64 | the same three images | 32 KB each | 4 KB each | Non-paged pool, the shared `ntos.c` ring |
| 98 to 7 (and 95, NT 3.1 to 4.0 hosted) | `RDCTOUCH.SYS` | 16 KB | 2 KB | Its own, non-paged |
| NT, serial touch | `RDCTSER.SYS` | 8 KB | 2 KB | Its own, non-paged |

The budget for a host is the sum of the drivers it loads: on NT 3.1 to 7, 108 KB of non-paged memory with all three images, 136 KB with both touch drivers too; on 95, 98 and Me, 18 KB for the VxD and 36 KB with `RDCTOUCH.SYS`; on DOS, 18 KB of extended memory. The 16 KB and 32 KB rings are the shared files' sizes and stay as they are (a change there is the platform's).

**The start head.** Each driver also keeps the first lines winhid's own code writes after it starts (its settings, the probe of each device, each decision), up to the head's size; then the head stops filling and is never overwritten. The start is what is most often asked for and what a long run overwrites first. The head is winhid's code, in the wrapper of 3.2; lines that shared framework code writes go to the ring only.

### 3.2 Levels

One setting on every system, `DebugLevel` (record 0001, 12.1), with one meaning. Three levels, matching rdc-usb-windows (maintainers' decision, which replaced the five levels this record first had; record 0007, section 15):

| Level | Kept |
|---|---|
| 0 | Off: nothing in the ring or the head. The refusal records and the evidence (sections 4 and 5) are kept at every level. One exception: the few error lines that the platform's `winlib.c` prints itself have no level, and `RDCHID.VXD` puts them in its ring at level 0 too (record 0007, section 11, slice 4a). |
| 1 | Normal (default): errors (refusals, failures, a device that stopped answering), and information (settings read, each device found and how, each decision). |
| 2 | Diagnostic: also protocol steps, retries, state changes, and per-report lines (pointer and touch reports). |

- **NT:** `UsbDebugLevel`, read from `DebugLevel` in the image's `Parameters` key, as today.
- **95, 98, Me:** `DebugLevel` in `HKLM\Software\RDC\WinHid` (record 0001, 12.2). winhid's own code logs through a wrapper with a level (`hid_log(level, ...)`) that calls `kprintf` only when the level allows; the shared `kprintf` stays as it is. `/D` in the `Options` value keeps its present meaning: copy every line to the debug port.
- **DOS and Windows 3.x:** `DebugLevel` in `RDCHID.INI`; `/D` on the `DEVICE=` line as today.
- **Live change:** the control interface's set call (record 0001, 12.4) changes the level at once and the client also writes the setting, so it holds at the next start.
- **No typed keys in any log.** Keyboard reports, scan codes and key states are never logged at any level, by any driver: only counts and errors ("12 reports, 0 errors"). Pointer and touch reports appear at level 2 only. A report made at level 2 says so in its first part.

### 3.3 The debug copy (development)

The copy to the kernel debugger or a serial port is for maintainers, not users: the client offers no control for it.

- **NT:** each line that passes the level goes to the kernel debugger (`DbgPrint`); with `DebugPort` set to a serial port's base address (`3F8` for COM1), it goes to that port instead. The installation files write `DebugPort` as 0 (the settings rule of `AGENTS.md`); `docs/using/` lists it under "For development". This keeps record 0002, section 9 ("`DebugPort` is not a user setting here").
- **9x, DOS and 3.x:** `/D` with `/COM1` or `/S` as today, from the `Options` value or the `DEVICE=` line.
- **`RDCTOUCH.SYS`:** `DbgPrint` of each line that passes the level.
- **`RDCTSER.SYS`:** uses the shared kernel debugger copy. It accepts the installed `DebugPort` setting for compatibility and forces the host query to zero before UART initialization. COM numbering cannot establish that the touch UART and the debug UART are distinct. The pinned host also retains its internal log. The serial control replies expose the 8 KB ring and 2 KB head.

### 3.4 How the client reads it

Through the one control interface of record 0001, 12.4, which gains the functions of section 8 (get the diagnostics header, get the log, list the devices with their evidence, set the level). The answer has the same layout on every system (section 8.1); only the transport differs:

| System | Transport |
|---|---|
| NT 3.1 to 4.0 | The image's own control device (named after the image, record 0001, 12.4), `DeviceIoControl`. A standard user may read; setting the level needs an administrator. |
| 2000 to 7 | The device interface each instance registers (12.4). Every instance of an image answers with the image's one log. With no instance started (each start failed), the log cannot be read; the refusal records (section 4) carry the reason. |
| 95, 98, Me | `DeviceIoControl` to `RDCHID.VXD` (the Win32 program); the VxD's INT 2Fh API for a 16-bit or DOS-box caller. |
| DOS, Windows 1.x to 3.x | INT 2Fh on winhid's multiplex id (record 0001, 7.5): the log function (`WINF_LOG`, as the core has it) and the new ones. A real-mode caller gives a buffer in conventional memory. |
| `RDCTOUCH.SYS` | Its own control path (record 0002, sections 6.4 and 23), the same functions. |
| `RDCTSER.SYS` | The shared NT control path on `\Device\RdcTser` (record 0002, section 26.2). |

### 3.5 Overflow

- The ring overwrites its oldest bytes; a write never blocks, waits or fails. The head never wraps.
- The answer says when the ring has filled (`RDCH_LG_F_FULL`: older lines may have been overwritten). It gives the count of bytes lost where the host keeps one (`Dropped`); the shared rings keep no running total today, so the word reads "not known" until the platform exports one (an optional request to the platform, not a condition of this record).
- A refusal is logged once per device and reason until that device starts, the rule of record 0004 made general; the in-memory list holds 16 entries per driver and, when full, further pairs are not logged again (they are still recorded, section 4).
- Refusals and evidence are not in the ring, so an overflow loses text only.
- At level 2 the ring may fill within seconds; the client's level control says so (section 12).

## 4. The refusal record

### 4.1 When it is written

For every device or controller a winhid driver declines, fails to start, or serves only in a reduced way (a fallback), at the moment the decision is made. Examples:

- I2C: "ACPI device has no certain owner", "ACPI tables not fully read", the platform's controller driver missing or too old, a HID descriptor that does not read, a device that does not answer its reset.
- PS/2: a pad whose protocol was not entered, served as a plain mouse (a fallback).
- SMBus: a hand-off refused: the pad's id not on the list, a model that does not work on SMBus, the SMBus side not answering, the PS/2 side not released, the pad in boot loader mode.
- Any: switched off by a setting, served by another driver (record 0001, decision 24), the platform's input driver still active (7.7), Windows refusing the start (the driver below, resources, the interrupt).

### 4.2 Where it is kept

| System | Place | Written |
|---|---|---|
| NT 3.1 to 7 (`RDCPS2`, `RDCSMB`, `RDCHIDI`, `RDCTSER`) | `HKLM\SYSTEM\CurrentControlSet\Services\<image>\Diagnostics`, values `Refusal0` to `Refusal7` (`REG_BINARY`), and `Overwritten` (`REG_DWORD`) | At `PASSIVE_LEVEL` (a work item where the decision is made higher). The service key outlives a failed Plug and Play start, which unloads the driver. |
| `RDCTOUCH.SYS` (98 to 7, and hosted) | The device's driver key, one value `RdcHidRefusal` (`REG_BINARY`) | One devnode per touch device, as rdc-usb-windows' `RdcUsbStartFailure` |
| 95, 98, Me | `HKLM\Software\RDC\WinHid\Diagnostics`, values `Refusal0` to `Refusal7` and `Overwritten` | From the VxD's own event after `Init_Complete`, never in the interrupt or poll path; the key is flushed after the write |
| DOS, Windows 1.x to 3.x | The core's memory, eight records; the client writes them into the settings file's `[Diagnostics]` section when it saves a report (6.4) | No file write from the resident driver (a driver cannot use DOS file calls at `CONFIG.SYS` time, and later only with InDOS rules); see question 1 |

**Slots.** The record's identity (driver, function, PCI location, bus address, ACPI path or PnP id) chooses the slot: the slot holding that identity, else the first empty or cleared slot, else the oldest (lowest uptime at write); an overwrite of a different identity adds 1 to `Overwritten`.

**Clearing.** A start that succeeds, where the slot of its identity holds a refusal, writes the cleared record (step 0) over it; for RDCHID's PS/2 port a refusal about the missing interrupt waits for that interrupt (record 0007, section 9). No value is ever deleted (NTKERN on 98 has no `ZwDeleteValueKey`), and a machine where nothing was ever refused sees no write at all. A fallback that later succeeds in full (a pad that enters its protocol after a resume) clears the same way.

**Uninstall** removes the `Diagnostics` key and `RdcHidRefusal` with the rest. On 95, 98 and Me it removes `Diagnostics` even when the other settings are kept.

### 4.3 The layout, version 1

Little-endian 32-bit words at fixed offsets, then ASCII fields NUL-padded; a reader takes bytes, never a structure overlay. A layout change is a new version; a reader of version N reads a longer record of its own version by the fields it knows. 320 bytes (the limit is 512). Shared byte for byte by the drivers, the clients and the host tests in `src/include/rdchdiag.h` (no DDK or Windows type).

| Offset | Field | Meaning |
|---|---|---|
| 0 | `MAGIC` | `RHRF` (52h 48h 52h 46h) |
| 4 | `VERSION` | 1 |
| 8 | `BYTES` | The record's length, 320 |
| 12 | `DRIVER` | Which binary wrote it (`RDCH_DRV_*`: DOS core, `RDCHID.386`, `RDCHID.VXD`, `RDCPS2`, `RDCSMB`, `RDCHIDI`, `RDCTOUCH`, `RDCTSER`) |
| 16 | `DRIVER_VER` | The driver's version, a byte per field from the most significant |
| 20 | `UPTIME_MS` | Milliseconds since the system started, at the write (DOS: since the driver loaded) |
| 24 | `FUNCTION` | PS/2, SMBus, I2C HID, USB touch, serial touch |
| 28 | `STEP` | Section 4.4; 0 is a cleared record |
| 32 | `REASON` | Section 4.4 |
| 36 | `STATUS` | The system's own code where one applies: NTSTATUS, CONFIGRET, the core's result |
| 40 | `DETAIL` | The reason's own code (4.4) |
| 44 | `DETAIL2` | A second code (4.4) |
| 48 | `FLAGS` | `FALLBACK` (served in a reduced way), `RETRYING` (the driver tries again), `PLATFORM_ABSENT`, `TEST` (a test build wrote it) |
| 52 | `ATTEMPT` | Refusals of this identity in a row, from 1 |
| 56 | `WAITED_MS` | How long the failing step waited before it gave up (4.5) |
| 60 | `WAIT_LIMIT_MS` | The limit that applied to that wait |
| 64 | `PCI_LOC` | The controller's bus, device and function (`bus << 8 | dev << 3 | fn`); FFFFFFFFh none |
| 68 | `PCI_ID` | Vendor, then device in the high half |
| 72 | `PCI_CLASS` | Class, subclass and interface |
| 76 | `BUS_ADDR` | The I2C or SMBus address (low half); for I2C the HID descriptor register in the high half (`RDCHID.VXD` gives the address alone, since the field is part of the identity and the register can be a guess); FFFFFFFFh none |
| 80 | `BUS_SPEED_KHZ` | The I2C or SMBus speed used |
| 84 | `INTERRUPT` | The line or GPIO pin; bit 31 GPIO, bit 30 polled; FFFFFFFFh none |
| 88 | `HID_IDS` | The HID descriptor's vendor id, then product id in the high half |
| 92 | `HID_VERSION` | The HID descriptor's version id |
| 96 | `PS2_ID` | The aux device id and, for a pad, the identify bytes |
| 100 | `ACPI_STA` | The device's `_STA`; FFFFFFFFh not read |
| 104 | `VALUE_COUNT` | Pairs in use at 192 |
| 108 | reserved | 0 |
| 112 | `PNP_HID` | 16 bytes: the ACPI `_HID` or the devnode's PnP id (`SYNA3602`, `PNP0F13`) |
| 128 | `PNP_CID` | 16 bytes: the first `_CID` (`PNP0C50`) |
| 144 | `ACPI_PATH` | 48 bytes: the device's ACPI path (`\_SB.PCI0.I2C1.TPD0`); `RDCHID.VXD` writes the device's ACPI name segment there, and for a device on a controller that firmware owns it puts the controller's resource-source path, NUL-padded, in bytes 160 to 191 and sets byte 159 to 1 (also when that path is empty), so a restart can tell two such devices apart; a record with byte 159 zero and a nonempty path there is read as firmware-owned too; no released version wrote a firmware refusal with byte 159 zero and an empty path, so such a record is not looked for |
| 192 | `VALUES` | Eight pairs of (code, value): the key values the failing step read (4.6) |
| 256 | `TEXT` | 64 bytes: the reason's short name (section 12), for a reader that does not know the code |

### 4.4 Steps and reasons

Steps say where the start stopped; reasons say why. The client shows both by name and keeps unknown numbers as numbers.

| Step | Name |
|---|---|
| 0 | Cleared |
| 1 | Setting (a setting switched it off) |
| 2 | Coexistence (another driver, version skew, record 0001, 7.7) |
| 3 | Platform (the platform's I2C interface) |
| 4 | Controller (the PCI function, opening it) |
| 5 | ACPI (inventory, ownership, `_STA`, `_CRS`, `_DSM`) |
| 6 | Resources (interrupt, GPIO, ports) |
| 7 | Identify (the device's identification) |
| 8 | Protocol (the pad's protocol or mode) |
| 9 | Hand-off (between PS/2 and SMBus) |
| 10 | Power (reset, `_PS0`, resume) |
| 11 | System (Windows refused) |
| 12 | Other |

| Reason | Step | Short name (draft) | `DETAIL`, `DETAIL2` |
|---|---|---|---|
| 1 | 1 | switched off by a setting | the setting's value code (4.6), its value |
| 2 | 2 | served by another driver | 0 |
| 3 | 2 | the platform's input driver is active | which (PS/2, SMBus, the development image `platnt`) |
| 4 | 2 | another touch pad filter on this mouse | 0 |
| 10 | 3 | the platform's I2C driver is not running | 0 |
| 11 | 3 | the platform's I2C driver is too old | its version, the version needed |
| 12 | 4 | PCI function not found | 0 |
| 13 | 4 | controller does not open | the platform's result |
| 14 | 5 | ACPI device has no certain owner | candidate owners counted |
| 15 | 5 | ACPI tables not fully read | tables read, tables listed |
| 16 | 5 | ACPI device list is full | the list's size |
| 17 | 5 | ACPI says the device is not present | 0 |
| 18 | 5 | HID descriptor address not read | the `_DSM` result |
| 20 | 7 | HID descriptor not valid | the field found wrong, its value; from `RDCHID.VXD` FFFFFFFFh, then the transfer result (0 when the read worked and the data was not valid) |
| 21 | 10 | no answer to the reset | 0 |
| 22 | 7 | HID device setup failed | the setup step (1 power, 2 reset, 3 report descriptor, 4 feature report, 5 no served function, 6 memory), its result |
| 23 | 6 | no interrupt: polled | 0 (a fallback) |
| 30 | 7 | no device on the PS/2 mouse port | 0 |
| 31 | 10 | the PS/2 device did not finish its reset | the last byte answered |
| 32 | 8 | pad protocol not entered | the protocol tried (4.6), the last byte answered (a fallback: a plain mouse) |
| 33 | 8 | pad left its protocol | the protocol, resets tried |
| 40 | 9 | no SMBus host controller | 0 |
| 41 | 9 | SMBus host in use by the firmware | the host status register |
| 42 | 9 | pad id not on the SMBus list | 0 (stays on PS/2; `Smbus` 2 tries it) |
| 43 | 9 | pad model does not work on SMBus | which rule (ForcePad, board revision, older IC) |
| 44 | 9 | pad does not answer on SMBus | the address |
| 45 | 9 | PS/2 side of the pad not released | the last byte answered |
| 46 | 7 | pad in boot loader mode | 0 |
| 47 | 7 | pad reports no sensor | 0 |
| 50 | 7 | not a touch collection this driver serves | the usage page, the usage |
| 51 | 8 | device mode not set | the report id |
| 55 | 7 | serial touch port could not be opened, configured or read | the port (VCOMM error in STATUS on 9x, NTSTATUS on NT) |
| 56 | 6 | serial touch would use the debug copy port | the COM port (reserved by `/COM1` with or without `/D`) |
| 60 | 11 | the driver below refused the start | 0 |
| 61 | 11 | no resources | 0 |
| 62 | 11 | interrupt not connected | the interrupt |
| 63 | 11 | no memory | 0 |
| 64 | 11 | the system's keyboard or mouse class did not connect | 0 |
| 99 | 12 | other | where (a code per driver) |

New reasons take new numbers in `rdchdiag.h`; a number is never reused.

### 4.5 Time waited

`WAITED_MS` and `WAIT_LIMIT_MS` say how long the failing step waited: the wait for the platform's ACPI inventory, the HID reset answer, the PS/2 reset's completion, the SMBus pad's answer and its retries, a deferred controller stop, and serial touch retry expiry (60 s limit on 9x). A step that does not wait gives 0 and 0.

### 4.6 Key values read

Up to eight pairs (code, value), codes in `rdchdiag.h`: the settings that decided (`I2cHid`, `Smbus`, `SmbusTouchpad`, `Ps2`, `Ps2Touchpad`, `DisableMouse`, `DisableKeyboard`, `TouchEnable` (29)); the ACPI values (`_STA`, the `_CRS` I2C address and speed, the `_DSM` descriptor register, tables read against tables listed, owner candidates); the PS/2 identify bytes, the Synaptics capabilities and extended capabilities, the ELAN firmware, the ALPS signature, the protocol tried; the SMBus host's status and configuration registers and host notify; the platform's version and capability word.

## 5. Detection evidence

Each driver keeps, in memory, one entry per device it found, whether it serves it or not, in detection order (the `n` of the `Device<n>` settings, record 0001, 12.1). The control interface lists them (section 8); the driver also writes one level-2 line per device at detection, which the start head keeps.

Entry, version 1, 256 bytes, in `rdchdiag.h`, by the rules of 4.3:

| Offset | Field | Meaning |
|---|---|---|
| 0 | `BYTES`, `VERSION` | 256, 1 |
| 8 | `INDEX` | Detection order |
| 12 | `FUNCTION` | As 4.3 |
| 16 | `PROTOCOL` | Plain PS/2, IntelliMouse, Explorer, Synaptics, ALPS (with its version), ELAN (with its version), TrackPoint, Synaptics RMI4 over SMBus, ELAN over SMBus, I2C HID touch pad, mouse, keyboard, touch screen, pen, USB touch, serial touch (with its controller) |
| 20 | `STATE` | Served; served in a reduced way (fallback); declined; served by another driver; left to Windows; stopped |
| 24 | `REASON` | The reason of 4.4 behind the state (0 when served in full) |
| 28 | `ROUTE` | The path chosen: PS/2 aux port, SMBus, PS/2 handed to SMBus, I2C through the platform, USB, serial |
| 32 | `CAPS` | Flags: clickpad, separate buttons, middle button, multitouch, palm width, pressure, stick pass-through, horizontal wheel, hybrid reporting, pen |
| 36 | `CONTACTS` | Most contacts (fingers) reported |
| 40 | `BUTTONS` | Buttons |
| 44 | `X_MIN`, `X_MAX`, `Y_MIN`, `Y_MAX` | The logical range |
| 60 | `X_RES`, `Y_RES` | Units per millimetre, 0 unknown |
| 68 | `WIDTH`, `HEIGHT` | Size in tenths of a millimetre, 0 unknown (the engine's assumed size is flagged in `CAPS`) |
| 76 | `FW1` to `FW4` | Firmware ids by protocol: Synaptics identity, capabilities, extended capabilities, model; ELAN firmware, hardware, bus, sample version; ALPS signatures and version; TrackPoint ROM id and variant; RMI4 product and firmware ids; I2C HID vendor and product, version, descriptor register and length, report descriptor length; serial touch controller code in `FW1` (0 `TW_SER_AUTO`, automatic detection; 1 `TW_SER_ELO`, ELO SmartSet; 2 `TW_SER_MTOUCH`, MicroTouch / 3M Format Tablet; 3 `TW_SER_PENMOUNT`, PenMount 9000; 4 `TW_SER_EGALAX`, eGalax / TouchKit) |
| 92 | `COMPANION` | The pad's other bus: none, SMBus, I2C |
| 96 | `COMPANION_ADDR`, `COMPANION_PCI` | Its address and its host's PCI location |
| 104 | `PCI_LOC`, `PCI_ID`, `BUS_ADDR`, `INTERRUPT`, `ACPI_STA` | As 4.3 |
| 124 | reserved | 0 |
| 128 | `PNP_ID` | 16 bytes, as 4.3 |
| 144 | `MODEL` | 32 bytes: a model line the driver builds from the ids ("Synaptics, firmware 8.2"), never a vendor's text |
| 176 | `ACPI_PATH` | 48 bytes |
| 224 | `AUX_LOST_EDGES` | PS/2 aux bytes recovered after a lost interrupt edge (record 0007, section 9), 0 on other paths |
| 228 | reserved | 28 bytes, 0 |

Ownership is the pair `STATE` and `REASON`, with `ROUTE`: which driver serves the device and why, including the decision between a pad's PS/2 and SMBus or I2C sides.

## 6. The report

Amended by record 0007, section 10 (maintainers' decision): on 95 to 7 and NT 3.51 and 4.0 the report is one text file (`/report <file>`); the folder with the zip of 6.3 is the quick save (`/quicksave`), which also holds a snapshot of each device (`/snapshot`, a fifth control function). The Devices page, the log viewer and the saves are in the first release. What 6.3 and 6.4 say a report holds and never holds applies to each.

### 6.1 The settings program (95 to 7, NT 3.51 and 4.0)

The Devices page (record 0001, 11.3) shows, for each device, its evidence (section 5) and, for a declined or reduced one, its refusal record in words; records from an earlier start (not in the driver's current list) are marked so. On 95 to 7 and NT 3.51 and 4.0 the saves, the log viewer and the level control are placed as record 0007, 10.2 has them (the File menu, and the level control on the Devices page). The same is reached from the command line of the settings program (`RDCHCF32.EXE`, approved, question 3):

- `/report <file>` writes the report as one text file (record 0007, 10.3); `/quicksave` writes the folder of 6.3 with the snapshot (record 0007, 10.5). Neither shows a window.
- `/log [<file>]` writes every winhid driver's log (head and ring) to the file, or to standard output.
- `/settings [<file>]` writes the settings as each driver reads them, and the current user's, to the file or standard output.

Exit codes: 0 done, 1 refused (nothing written), 2 failed, 3 done with parts missing (the report's last line names them).

Where the program does not run (NT 3.1 and 3.5, if Stage 2 finds it cannot), `docs/using/` gives the steps to save the `Diagnostics` keys with the system's registry editor.

### 6.2 The DOS and Windows 3.x program

`RDCHCFG.EXE` (approved, 12.6) takes `/REPORT [dir]`, `/LOG [file]` and `/SETTINGS [file]` with the same meanings; its text-mode Devices screen has a Save report key. `RDCHCFGW.EXE` has File > Save Report. The DOS form writes 8.3 names into a directory (default `RDCHREP` in the current directory) and no archive. Saving a report also writes the in-memory refusal records into `RDCHID.INI`'s `[Diagnostics]` section (`Refusal0=` to `Refusal7=` as hexadecimal), so they can be read after a restart (4.2; question 1).

### 6.3 What the report holds

A folder; on XP and later also a zip of the same files beside it, which the program writes itself in the stored form (no compression library; question 2). Files:

1. `REPORT.TXT`, in this order: the program's version, the Windows (or DOS) version with its service pack and processor architecture, the computer's maker, model and BIOS version from SMBIOS, the time and the minutes since the system started, and the log level of each driver (with a line when it is 2); each winhid driver: its file, version, start type and state, and the platform's I2C controller driver's presence and version where I2C is in use; the devices with their evidence; the refusal records, decoded, each with whether it is from the current start, followed by its bytes in hexadecimal; Windows' own view of the pointing and keyboard devices (on 2000 and later the Mouse, Keyboard and HID classes and the ACPI HID over I2C devices with their status and problem code and upper filters; on 9x the same from the registry's `Enum` tree; on NT 3.x and 4.0 the services in the `Pointer Port` and `Keyboard Port` groups and `HARDWARE\DEVICEMAP`); the coexistence state (the platform's input services and their saved Start values, `SYSTEM.INI`'s `mouse.drv=` and `mouse=` file names on 9x and 3.x, rdc-usb-dos's driver found or not; the parts still owed by other repositories are listed in record 0007, section 14); then "End of the report.", with "Incomplete:" and the missing parts where any.
2. `SETTINGS.TXT`: each driver's settings key or file as read, the per-user values of the user making the report, and `Device<n>` subkeys or sections.
3. `LOG-<driver>.TXT`: one per driver, the head, then the ring, oldest first, with the answer's flags (full, bytes lost where known).
4. `SETUP.TXT`: winhid's own installer log where there is one, the last 256 KB of it, filtered as 6.4 says.
5. `README.TXT`: what each file is, and "Read the report before you share it.".

Each part is on the disk before the next is read, so a driver that does not answer leaves the earlier parts.

### 6.4 What a report never holds

- No user name, computer name, domain or workgroup name. Text copied from elsewhere (the installer's log) has the user's profile folder replaced by `%USERPROFILE%`, and the user name and computer name by `<user>` and `<computer>`.
- No network names: no network path (`\\server\share` becomes `<network path>`), no mapped drive's target, no wireless network name, no address of any kind (IP, MAC).
- No path beyond what is needed: the Windows and system folders by their variables (`%SystemRoot%`), winhid's own files by name. Below a known Windows folder only a file name with the extension VXD, DRV, EXE, SYS, INF, 386, DLL, PDR, MPD, CAT, PNF, COM or INI is kept. Directly in the program's folder such a name is kept when it begins with `RDC` or `PLAT`, and the program's own output names are kept. Any other end of a path becomes `<path>`. A path outside quotes counts as ended at a space only when no slash follows before the next path or the end of the line; otherwise all of the rest is replaced. A relative path with a folder in it becomes `<path>` whole; so does a path from the root of the current drive; registry paths and hardware ids stay. The instance part of a USB, USBSTOR or HID id is replaced unless Windows generated it (it holds an `&`), and so is an account's SID. A field for a domain or workgroup under any of its common names (`DomainName`, `LogonDomain` and the like) is treated as its value, and so are the DNS suffixes and the lines that continue a suffix search list.
- No serial numbers or unique ids: not the SMBIOS serial numbers, UUID or asset tags, not a USB serial number string, not a disk's.
- No licence data: no product key, and no ACPI table whole: only the decoded values of the devices in question (path, `_HID`, `_CID`, `_STA`, the I2C and interrupt resources). The MSDM and SLIC tables are never read.
- No value whose name marks a secret: the name rule of rdc-usb-windows' report (its `docs/using/usb-tree.md`, "The report") is applied to every registry value listed, written in this repository's own code from that description.
- No typed keys (3.2), and no other user's settings.
- Nothing is sent anywhere: the report is a folder the user chooses to share.

**Setup's log.** The `Setup log` section holds, for each of Setup's logs, its name and the lines of the last run the user started with Setup's own runs after it (`/verify`, `/shellitems`), masked as the rest of the report is (the bullets above; Setup's line of switch names stays as it is), the newest log last. The logs are `RDCHINST.LOG` in the root of the system drive and in a temporary folder (on NT also `RDCH00nn.LOG` in Windows' `Temp`), at most the four newest and the newest 64 KB of each; a log that `/log` named elsewhere is not looked for. More than one is usual on NT 3.x and 4.0, where Setup finishes at the next logon. With none the section says `No setup log.`. On NT only administrators may read the log: the section then names it and says `Setup log unavailable.`. Neither counts as incomplete; another failed read does. The DOS report writes no `SETUP.TXT`. No report uses the allow-list below; its code and tests stay, unreachable from the report.

**Copied setup text: the allow-list (maintainers' decision).** Setup's log (`SETUP.TXT` and the report's `Setup log` section) is written by winhid's Setup but holds values it reads from the machine, which cannot be listed in advance; a list of known private forms always misses one. So this text is filtered by what may stay, in three steps:

1. **Before cutting.** Case ignored, in long and 8.3 forms: the Windows folder, the system folder and the user's profile folder become their variables (`%SystemRoot%`, `%USERPROFILE%`), the user, computer and domain names become `<user>`, `<computer>` and `<domain>`, and `\\server\share` paths become `<network path>`. The marks of form 8 are then matched whole and kept; a variable stays joined to the path that follows it without a blank, and that word is judged by form 5, while the `<...>` marks stand alone. For Setup's log the whole allow-list paragraph takes the place of the path rules of the bullets above.
2. **Cutting.** The rest of each line is cut into words at blanks (space and tab) and at the separators `:`, `=`, `,`, `;`, `(`, `)`, `[`, `]`, `"`, `'` and at a `.` followed by a blank, a separator or the end of the line; the blanks and separators stay. Three or more runs of the digits 0 to 9 and the letters A to F, joined only by `:`, `-` or `.` with no blank between them, form one word, taken as the longest such chain (an address, a MAC address, a dotted id), and are judged as one word; so is a piece of text that holds two or more `:` among hexadecimal digits and nothing else (an IPv6 address, `::1` included). A piece of text (blank-delimited, or a whole quoted text, which is always one piece) that holds a drive path is kept only when the whole piece is exactly a form 5 path after step 1 (the variable alone, or the variable with a listed subfolder and a listed file name), optionally followed by one `:`, `,` or `;`; from any other drive path, and from any word the filter cannot classify as one of the forms, to the end of the line everything is withheld. A kept form 5 path's file name is an 8.3 name of letters, digits and `_` (`RDC*`, `PLAT*`, `OEMn.INF`, or a name with a listed extension) holding no other form (no address, no number run of more than 5 digits). The printable ASCII check comes before any case folding.
3. **Keeping.** A word stays only when it is one of the forms below, and only when every other word of the same blank-delimited piece of text stays too: a piece of text between blanks (quotes included) of which any word is withheld is withheld whole, so that no part of an address, a path, a quoted name or a device instance survives as a number. Each run of withheld pieces, with the blanks between them, becomes `<private field>`. Case is ignored in every form except the marks.

The kept forms, and why each holds nothing private:

1. **The fixed text of the setup messages.** A line that matches a message of winhid's Setup message table (task 5.8) as a pattern keeps the message's fixed text; each value the message inserts is judged by forms 2 to 8 alone, so a user or computer named like a message word is still withheld. The table is read at build time; a check fails the build when the fixed text of a message holds `\` at the start of a word, `@`, or a run of more than 5 digits. Until the table exists no line matches and only forms 2 to 8 stay.
2. **Numbers.** A decimal number of at most 5 digits; a hexadecimal number of at most 8 digits written `0x...`, or starting with a decimal digit and ending in `h` (`0FFh`). They are status and error codes, flags, counts, IRQs and ports. Eight hexadecimal digits can hold a disk signature: that is accepted, since a 32-bit status code needs them. Longer runs are withheld.
3. **Versions and dates.** Two to four numbers joined by dots, the first of at most 2 digits and the others of at most 5 (`4.10.2222`); four only when one of them is above 255 (`4.10.0.2222`), or when they are the value of a version slot of a form 1 message; standing alone, `0.0.1.0` is withheld like `10.0.0.1`. A date `yyyy-mm-dd` and a time of exactly three runs `hh:mm:ss` in valid ranges. They name a release and a moment, not a person or a machine.
4. **Device ids.** `PCI\VEN_xxxx&DEV_xxxx` with its `SUBSYS`, `REV` and `CC` parts, `ACPI\` with a PnP or ACPI id, `*PNPxxxx`, `PNPxxxx`, `ACPIxxxx`, `HID\VID_xxxx&PID_xxxx` and `USB\VID_xxxx&PID_xxxx` with their `MI`, `COL` and `REV` parts, the enumerators `ROOT`, `BIOS`, `ISAPNP` and `ACPI` with a kept id, and an instance that Windows generated: `n&hex&n` or `n&hex&n&n` (decimal n, at most 8 hexadecimal digits), a decimal number of at most 4 digits, or the 9x PCI form `BUS_xx&DEV_xx&FUNC_xx`. They name a kind of device that many people own. Any other instance part (a USB serial number) is withheld.
5. **File names.** winhid's and the platform's own names: `RDC` or `PLAT` followed by at most 5 letters or digits, with an extension of the list below or `REG`, `TXT` or `LOG`; `OEMn.INF`, which Windows numbers; and a file name with the extension VXD, DRV, EXE, SYS, INF, 386, DLL, PDR, MPD, CAT, PNF, COM or INI whose folder is one of `%SystemRoot%`, `%SystemRoot%\SYSTEM`, `\SYSTEM32`, `\SYSTEM32\DRIVERS`, `\SYSTEM\IOSUBSYS`, `\SYSTEM\VMM32`, `\INF`, `\INF\OTHER`, written with the variable. Any other folder, the program's own folder included, and the file names in it are withheld.
6. **Registry and configuration names.** `HKEY_LOCAL_MACHINE`, `HKLM`, `HKEY_DYN_DATA` with `Config Manager\Enum`; the key paths below `System\CurrentControlSet\Services` (with `Class\{GUID}\nnnn`, the 9x `Class\<class name>\nnnn` for the class names of form 7, `VxD\<name>`), below `Enum` with a kept device id, and `Software\RDC\WinHid`, judged part by part between `\` (a GUID in a key path stays only when it is one of form 7's); the value names of record 0007 section 4 (the binding values, `DevLoader`, `Driver`, `OldMouseDesc` and the like) and the settings names the report already lists; the section and key names of winhid's own INFs, read from them at build time; the `SYSTEM.INI` and `WIN.INI` names `[boot]`, `[386Enh]`, `[PLATDRV]`, `[RDCHID]`, `mouse.drv`, `mouse`, `load`, `run`, `Old386Mouse` and `OldMouse`; Windows' input service names (`i8042prt`, `mouclass`, `kbdclass`, `mouhid`, `kbdhid`, `hidusb`, `sermouse`) and the driver names of record 0007 section 12; the symbolic error names `ERROR_*`, `CR_*` and `REG_*`. They name where a driver is registered and what failed, not whose machine it is.
7. **Class GUIDs and names** of the Mouse, Keyboard, HID, System and Ports classes, fixed by Windows.
8. **The marks and variables** the report writes: `%SystemRoot%`, `%USERPROFILE%`, `<user>`, `<computer>`, `<domain>`, `<path>`, `<network path>`, `<address or identifier>`, `<private field>`.

A word that holds `@`, a character outside printable ASCII, `\\` at its start, or a `/` or `\` outside the forms 1 and 4 to 6, is never kept; nor is a word longer than 64 characters, except a key path of form 6. Windows' own error sentences and device descriptions are withheld; their error numbers stay, which is accepted as enough to diagnose. The filter's own output put through it again is unchanged. The judge of the guest readings applies the same list to the copied text it receives: any word of the report's setup text outside the forms fails its privacy check. The earlier tests of private forms (paths, network names, addresses, e-mail addresses, product keys, user, computer and domain names) stay as cases the allow-list must withhold, with IPv4 and MAC addresses, a long dotted id, a USB serial with `&`, the word `each`, and a 97-character class key.

## 7. Living beside the USB Tree and the platform's input code

### 7.1 rdc-usb-windows' USB Tree

The tools stay fully separate (question 4): they are not merged, share no code, do not call each other and do not point to each other. Neither report names the other tool, and the Tree is not asked for a line about winhid. The formats only look alike: rdc-usb-windows' headers are not copied here and this repository's are not copied there. `RDCTOUCH.SYS` is this repository's; the USB host controller under it is the Tree's. winhid's report names the USB touch device by its USB ids and says nothing about the USB tree. The only mention is passive: the package's readme (`README.TXT` of winhid's package, not of the report) says that USB controllers have their own report in the USB Tree of rdc-usb-windows, where that is installed (draft, section 12).

### 7.2 The platform's input code

While the input code is in both repositories (until the platform's removal, Step A and Step B, record 0001, section 14), the platform's copy gets nothing from this record: no records, no evidence, no new control functions. winhid's report lists the platform's input drivers that are present (their file, version and state, and the Start values winhid saved for them) and reads no log of theirs. The I2C controller is the platform's: its own refusals are its own. winhid records only its side: the platform's driver missing or too old (reasons 10 and 11), an inventory entry it declined (reasons 14 to 18), with the platform's version in the values.

## 8. The control functions and the log answer

### 8.1 Functions added to the request block of record 0001, 12.4

The numbers are assigned in record 0007, section 8.4, for every system; the layouts are fixed here.

| Function | Answer |
|---|---|
| Get diagnostics | The log answer's header alone (8.2), and the driver's in-memory refusal records (version 1 records, 4.3) |
| Get log | The log answer (8.2). A buffer too small for the header fails with nothing written; one too small for the whole answer gets the header alone, `BYTES` the size needed |
| List devices | The evidence entries (section 5), at most 16 per driver |
| Set level | A level from 0 to 2; anything else is refused; administrators only on NT |

### 8.2 The log answer, version 1

| Offset | Field | Meaning |
|---|---|---|
| 0 | `MAGIC` | `RHLG` |
| 4 | `VERSION` | 1 |
| 8 | `BYTES` | The whole answer; in a header alone, the size to ask for |
| 12 | `DRIVER`, `DRIVER_VER` | As 4.3 |
| 20 | `LEVEL`, `LEVEL_READ` | The level applied, and as read from the setting |
| 28 | `FLAGS` | `FULL` (the ring has wrapped or is exactly full), `HEAD_FULL`, `DEBUG_COPY` (a debug copy is on), `TEST`; in Get diagnostics also `ORIGIN` (bit 4): bits 8 to 15 are valid, and bit 8 + i is set when record i of the answer was written during this start. A record read from the registry has its bit clear until it is written again. Get log leaves them clear, and a driver that does not set `ORIGIN` leaves the program to match records to devices |
| 32 | `RING_SIZE` | The ring's size |
| 36 | `DROPPED` | Bytes lost to wrapping; FFFFFFFFh not known |
| 40 | `HEAD_OFFSET`, `HEAD_BYTES` | The start head's text |
| 48 | `RING_OFFSET`, `RING_BYTES` | The ring's text, oldest first |
| 56 | `REFUSALS` | In-memory refusal records that follow the text (get diagnostics) |
| 60 | `UPTIME_MS` | At the answer |
| 64 | | Header end; text is ASCII, lines end in LF |

## 9. Checks

- The settings check (task 1.4) takes the values a driver writes itself (`Diagnostics` with its values, `RdcHidRefusal`, `[Diagnostics]` in `RDCHID.INI`) from a list in `docs/using/`, "What the drivers write themselves", and does not ask an installation file to write them. `DebugPort` is written as 0 by each NT installation file.
- The resource string check covers the strings of section 12.
- `rdchdiag.h` is checked by the host tests against the drivers' and clients' use (section 10).

## 10. Tests

**Host tests** (no guest needed): the record builder and reader (every field, a longer record of the same version, an unknown version passed over as bytes), the slot choice and `Overwritten`, the clear rule (no write where nothing was refused), the log answer with short buffers, the head that stops filling, the wrapper's level filter, the once-per-reason rule at 16 entries, and the report's privacy filter (profile path, user and computer names, network paths, the secret-name rule, serial numbers left out) on fixed inputs.

**Guest readings** (the `-R` tasks of section 11), with the QEMU models: a refusal forced on each family and read after a restart (I2C with the platform's controller driver absent; a PS/2 pad model told not to enter its protocol; an SMBus pad model that does not answer on SMBus; on 2000 and later an I2C child whose start fails, read after Windows unloads the driver); the log read through each transport at levels 0, 1 and 2, with a full ring; a report from the button and from `/report`, its contents checked against 6.3 and 6.4. A change a guest cannot show (the record codec, the filter) needs no guest run.

## 11. Roadmap tasks

Added to `docs/roadmap.md`:

- **2.9** NT drivers (`RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS`, NT 3.1 to 7, x86 and x64): the log wrapper with levels and the start head, the refusal records in `Services\<image>\Diagnostics`, the evidence, the control functions of section 8 on the control device of 2.5; the packages write `DebugLevel` and `DebugPort` and remove `Diagnostics` at uninstall. With 2.5 and the NT package tasks.
- **2.9-R** Reading in guests: NT 3.51 and 4.0 (control device), XP x86 and 7 x64 (device interface; a failed I2C child read after Windows unloads the driver).
- **3.9** `RDCHID.VXD` (95, 98, Me): the same, with the records in `HKLM\Software\RDC\WinHid\Diagnostics`, `DeviceIoControl` and the INT 2Fh API. With 3.2.
- **3.9-R** Reading in guests: 95, 98 SE and Me.
- **3.10** The DOS core and `RDCHID.386`: the same, with the records in memory and the INT 2Fh functions. Deferred with DOS and 3.x.
- **3.10-R** Reading: MS-DOS, FreeDOS, Windows 3.1 enhanced mode. Deferred with 3.10.
- **5.9** The settings program: the Devices page's evidence and records, Save report, View log, the level control, `/report`, `/log`, `/settings`, the zip, the privacy filter; 95 to 7 first, then NT 3.51 and 4.0. With 5.3 and 5.7.
- **5.9-R** Reading in guests: 98 SE, XP and 7 x64, and NT 4.0: a report from the button and from the command line, a record from the previous start shown.
- **5.10** `RDCHCFG.EXE` and `RDCHCFGW.EXE`: `/REPORT`, `/LOG`, `/SETTINGS`, the Save report key and menu item, the `[Diagnostics]` section. Deferred with DOS and 3.x.
- **5.10-R** Reading: MS-DOS, FreeDOS, Windows 3.1. Deferred with 5.10.
- **5t.11** `RDCTOUCH.SYS` and `RDCTSER.SYS`: their rings, levels, `RdcHidRefusal` (the touch driver) and `Diagnostics` (the serial one), and the functions of section 8 on their control paths. With T2, T3, T5 and T7.
- **5t.11-R** Reading in guests: XP and 98 SE with the USB touch model; NT 4.0 with the serial one.

## 12. User-visible strings (approved)

Approved by the maintainers, exactly as written here. A string changed or added later is a draft: it is marked `(draft)` in this section and stays out of a release until it is approved (`AGENTS.md`).

- Devices page: `Save report...`; states `Served`, `Served with fewer features`, `Not started`, `Served by another driver`, `Left to Windows`, `Stopped`; `Why:` before a reason; `(from an earlier start)` after a record that is not the current start's.
- Extras page: `View log...`; under the level control `Level 2 fills the log quickly; use it only to report a problem.`
- Report: the reason short names of the table in 4.4; `Read the report before you share it.`; `The report is saved in %s.`; `End of the report.`; `Incomplete:`; `The log level is 2: pointer and touch reports are in the log.`
- Command line: `/report`, `/log`, `/settings` (DOS: `/REPORT`, `/LOG`, `/SETTINGS`) and their one-line help each: `Saves a report for a problem in a file.`, `Writes the drivers' logs.`, `Writes the settings as the drivers read them.`
- DOS screen: `F5 Save report`; default directory `RDCHREP`.
- The package's readme (not the report): `USB controllers have their own report: use the USB Tree of rdc-usb-windows, where it is installed.`
- Report file names: on 95 to 7 and NT 3.51 and 4.0 those of record 0007, 10.3 to 10.5 (`rdchcf32-report.txt`; the quick save's `REPORT.TXT`, the snapshot sets, `RDCHSET.TXT`, `README.TXT`); the DOS form keeps `REPORT.TXT`, `SETTINGS.TXT`, `LOG-<driver>.TXT`, `SETUP.TXT`, `README.TXT`.
- Registry names: `Diagnostics`, `Refusal0` to `Refusal7`, `Overwritten`, `RdcHidRefusal`; the `[Diagnostics]` section.

## 13. What this amends

- Record 0001, 11.3: the Devices page gains the evidence, the records and Save report; the Extras page's log level gains View log.
- Record 0001, 11.4: the row "Detection and device list" is served by the evidence of section 5 on every system.
- Record 0001, 12.4: the request block gains the functions of section 8.
- Record 0001, 12.1: `DebugLevel` has the meaning of 3.2 on every system; `DebugPort` is a development value on NT.
- Record 0004: its once-per-owner-and-reason rule and its reasons are kept, and become reasons 12 to 16 and 22 here with records written beside the log lines.

## 14. Questions for the maintainers (answered)

The user chose:

1. **Refusal records on DOS after a restart:** (a). The core keeps them in memory; the DOS program writes them into `RDCHID.INI` when a report is saved. Nothing is written automatically, and no `AUTOEXEC.BAT` line is added.
2. **The report's form:** (a). A folder on every system, and on XP and later also a stored zip of it. Replaced on 95 to 7 and NT 3.51 and 4.0 by the maintainers' later decision in record 0007, section 15: one text file for the report, and the folder with the zip as the quick save.
3. **The settings program's file name:** `RDCHCF32.EXE`, approved: one 32-bit program, which also serves 64-bit Windows.
4. **A pointer from the USB Tree:** none. The tools stay fully separate; winhid's report does not name the Tree either. The only mention is passive, in winhid's package readme (7.1).
5. **Pointer and touch reports in the log:** at the top level only (level 4 of the five levels then; level 2 since the maintainers chose three levels, section 3.2), and the report says so. Keyboard data is never logged.
