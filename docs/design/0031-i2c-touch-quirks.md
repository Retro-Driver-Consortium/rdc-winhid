<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0031: I2C touch quirks, power sequencing and the ELAN and Goodix protocols (roadmap task 8.14)

Status: Accepted. The maintainers agreed it as it stands; the open review points on the delivery of Goodix panel keys on Windows 2000 to 7 (section 8.4) are settled in the code review of slice G2.

Roadmap task 8.14 (device list rows I17 and I27 to I32). It extends the HID over I2C route of record 0002, section 21, and the common core of record 0012 (supplement 0012d). It reuses the quirk and start-program ideas of record 0030 for the I2C bus. Where this record and those records differ, this record says so.

Citations `linux:` are to the Linux v6.12 files under `drivers/`: `hid/i2c-hid/i2c-hid-core.c`, `hid/i2c-hid/i2c-hid-acpi.c`, `hid/i2c-hid/i2c-hid-of-elan.c`, `hid/i2c-hid/i2c-hid-of-goodix.c`, `hid/i2c-hid/i2c-hid-dmi-quirks.c`, `hid/hid-multitouch.c`, `hid/wacom_wac.c` and `hid/wacom_sys.c`, `hid/hid-quirks.c`, `input/touchscreen/elants_i2c.c`, `input/touchscreen/goodix.c` and `goodix.h`. `hid/hid-ids.h` and `hid/hid-core.c` are read for ids and the group scan. Code is taken under `docs/legal-provenance.md` (section 15). A statement about Windows or about rdc-platform-drivers that this repository has not read is marked as a reading owed (section 14.2).

## 1. What this record decides

1. The terms, the two I2C routes, and the platform services each route uses (section 2 and 3).
2. The I2C HID quirk table: its key, its flags, its lookup, and what each flag changes in the two cores (section 4).
3. Power and reset sequencing: ACPI methods and GPIO on the systems served, and the Device Tree timing data of the ELAN and Goodix HID panels (section 5).
4. ACPI matches: the HID over I2C ids, the ignore list, the `_DSM` descriptor address, and how one ACPI node chooses between the HID route and a protocol decoder (section 6).
5. The non-HID ELAN (`elants_i2c.c`) and Goodix (`goodix.c`) touch screen protocols as decoders behind the I2C route (sections 7 and 8).
6. hid-multitouch quirks for I2C screens and Precision Touchpads, shared with record 0030's `twmtq.c` (section 9).
7. Wacom I2C pens (section 10).
8. Vendor feature access and the delivery of collections that are not touch, mouse or keyboard (section 11).
9. The per-system matrix, tests, readings owed, provenance, strings, questions, slices and the contracts owed by rdc-platform-drivers (sections 12 to 19).

## 2. Terms

- **HID route.** The HID over I2C function that exists today: `src/core/i2chid/nt/i2chid.c` in `RDCHIDI.SYS` (NT 3.1 to 4.0) and the function driver (2000 to 7), and `src/core/i2chid/dos9x/i2c.c` in the winhid VxD (95, 98, Me), the 3.x enhanced mode VxD and `RDCHI2C.MOD` on DOS (record 0018). It reads the HID descriptor and the report descriptor and gives each top-level collection to one consumer (record 0002, section 5.2).
- **Protocol route.** New: an ACPI I2C node whose device speaks a vendor protocol, not HID over I2C. The same I2C function opens the target through the platform interface and gives each read to a protocol decoder, which returns `tw_frame` values for the touch host (`src/core/touch/host/touchhost.c`, record 0002, section 21.1). This record has two decoders: ELAN (section 7) and Goodix (section 8).
- **Quirk.** A behaviour of the route chosen by the device's identity (HID descriptor VID and PID, ACPI id, or the system's DMI strings), never by a setting (Q7).
- **Step program.** An ordered list of transport, GPIO, ACPI and wait steps (`src/core/i2chid/quirks/i2cseq.h`), the I2C counterpart of record 0030's start programs (section 4.4 there). Programs are data in `src/core`; each core runs them with its own bus calls.
- **Platform service.** A call of the rdc-platform-drivers interface: the NT `I2C_BUS` table (`include/i2c/nt/i2cbus.h`) and the 9x flat `i2c_bus_if` tables (`include/i2c/9x/i2cif.h`), as `src/include/platform-files.txt` lists them.

## 3. Platform services

### 3.1 What the pinned platform gives

From the pinned headers (`src/platform.commit`):

| Service | NT (`I2C_BUS`) | 9x flat (`i2c_bus_if`, v2 and v3) |
|---|---|---|
| I2C write, read, write-read | `Write`, `Read`, `WriteRead` | `xfer`, `target_xfer` |
| Polled or interrupt-gated input | `Poll`, `Gpio(I2C_GPIO_INTERRUPT)` reads the asserted level | `target_poll`, `gpio_get` and `target_gpio` |
| Reset line | `Gpio(I2C_GPIO_RESET_ASSERT, RESET_RELEASE, HAS_RESET)` | `target_gpio` with an operation byte; `gpio_set` by controller path and pin |
| ACPI methods | `Evaluate`: `_STA`, `_CRS` (into `AML_CRS`, with every `GpioInt` and `GpioIo` and its polarity), `_DSM` (the HID descriptor register), `_PS0`, `_PS3`, `_INI` | `target_evaluate` (a method byte, `_STA` result) |
| Identity | `NtPlatI2cAcpiIdentity` and `IOCTL_PLAT_I2C_ACPI_IDENTITY`: `_HID`, up to four `_CID`, `_STA`, path | v3 `acpi_identity` and `acpi_input_nodes` (node kinds keyboard, mouse, HID over I2C) |
| Inventory | `Inventory`, `Open` by firmware candidate or fallback address | `inventory`, `target_inventory`: PNP0C50 and ACPI0C50 devices only (`struct acpi_hidi2c`) |

What the cores use today: `SET_POWER`, `RESET` and the HID registers over the transfer calls; a reset pulse (5 ms asserted, 10 ms after release, `PulseReset` in the NT core); `_PS0`, `_PS3` and, on NT 3.1 to 4.0, `_INI`; the interrupt level to gate reads.

### 3.2 What is not there

There is no regulator interface (the Linux `vcc33`, `vccio`, `vdd`, `AVDD28` supplies), no way to drive the interrupt line as an output or to switch it back to input, no evaluation of a named method other than the fixed list, no query of whether a method exists, no SMBIOS (DMI) strings, no GPIO addressed by its `_CRS` index on 9x (the 9x inventory keeps one `GpioInt` pin, `gpin` and `gctl`), and no inventory of ACPI I2C nodes that are not PNP0C50 or ACPI0C50. On ACPI systems the regulators are firmware's: `_PS0` and `_PS3` and their power resources switch them, which is what `elants_i2c_power_on` assumes when it has no reset line ("assume platform firmware controls regulators"). The rest is owed by rdc-platform-drivers as the contracts of section 19; nothing here carries a GPIO, ACPI or bus-controller access of its own (`AGENTS.md`).

## 4. The I2C HID quirk table

### 4.1 The table

`src/core/i2chid/quirks/i2cquirk.c` holds `i2c_hid_quirks` of `linux:i2c-hid-core.c` as data, keyed by the HID descriptor's `wVendorID` and `wProductID`, with `I2CQ_ANY` (FFFFh, `(__u16)HID_ANY_ID`) for any product:

| VID:PID | Flags | Linux name |
|---|---|---|
| 0911:5288 | `NO_IRQ_AFTER_RESET` | `I2C_VENDOR_ID_HANTICK`, `I2C_PRODUCT_ID_HANTICK_5288` |
| 103C:184F | `NO_IRQ_AFTER_RESET` | `I2C_VENDOR_ID_ITE`, `I2C_DEVICE_ID_ITE_VOYO_WINPAD_A15` |
| 2386:3118 | `NO_IRQ_AFTER_RESET` | `I2C_VENDOR_ID_RAYDIUM`, `I2C_PRODUCT_ID_RAYDIUM_3118` |
| 044E:any | `RESET_ON_RESUME` | `USB_VENDOR_ID_ALPS_JP` |
| 06CB:7A13 | `RESET_ON_RESUME` | `I2C_VENDOR_ID_SYNAPTICS`, `I2C_PRODUCT_ID_SYNAPTICS_SYNA2393` |
| 048D:837A | `BAD_INPUT_SIZE` | `USB_VENDOR_ID_ITE`, `I2C_DEVICE_ID_ITE_LENOVO_LEGION_Y720` |
| 0488:1063 | `NO_SLEEP_ON_SUSPEND` | `I2C_VENDOR_ID_CIRQUE`, `I2C_PRODUCT_ID_CIRQUE_1063` |
| 04F3:any | `NO_WAKEUP_AFTER_RESET`, `BOGUS_IRQ` | `USB_VENDOR_ID_ELAN` |
| 27C6:0D42 | `DELAY_WAKEUP_AFTER_RESUME` | `I2C_VENDOR_ID_GOODIX`, `I2C_DEVICE_ID_GOODIX_0D42` |

The flag bits keep the Linux bit numbers (`BIT(0)` to `BIT(6)`), so a device report value reads the same as the Linux one. `i2cq_lookup` ports `i2c_hid_lookup_quirk`: every row is tested and the last matching row wins (the Linux loop has no break). The device report shows the flags (record 0016 block types are additive).

### 4.2 What each flag does, and what the cores do today

`i2cq_plan` turns the flags into the numbers a core needs (`struct i2cq_plan`), and `i2cq_input` ports the length classification of `i2c_hid_get_input`. The cores do not use them yet; slice Q1 (section 18) wires them in.

| Flag | Linux (`i2c-hid-core.c`) | NT core today | 9x and DOS core today | Proposed |
|---|---|---|---|---|
| (none) after `PWR_ON` | `i2c_hid_set_power`: 60 ms after a successful `PWR_ON` | 10 ms | 1 ms | Q1 |
| (none) after reset | `i2c_hid_finish_hwreset`: `PWR_ON` again after the reset completes, unless `NO_WAKEUP_AFTER_RESET` | Never sent | Never sent | Q2 |
| `NO_IRQ_AFTER_RESET` | Wait 100 ms, then treat the reset as complete; otherwise wait up to 1000 ms for the zero-length input, then go on with a warning | Waits 50 ms, polls up to 20 times 10 ms apart, then goes on whether or not the reset was acknowledged | The `PKG_HID` build refuses the device when no acknowledgement comes within 1000 ms (`HID_SETUP_RESET_TIMEOUT`) | With the flag: wait 100 ms and go on, in both cores. So the 9x and DOS core can serve the listed devices that it now refuses |
| `BOGUS_IRQ` | An input length of FFFFh is ignored | FFFFh ignored for every device (record 0002, section 21.5) | The same | No change; the flag is shown in the device report |
| `BAD_INPUT_SIZE` | A length above `wMaxInputLength` or below 2 is replaced by `wMaxInputLength` | Dropped; reads are capped at 512 bytes; a length below 3 is dropped | Dropped (`len > d->inlen`); a length below 3 is dropped | With the flag: a length above the read budget (`wMaxInputLength` capped by the core's buffer) becomes that budget; FFFFh and lengths below 3 keep the cores' rules and are never clamped (`i2cq_input`) |
| `NO_SLEEP_ON_SUSPEND` | No `SET_POWER(SLEEP)` at suspend | `I2cHidDeviceSleep` sends it | Stop sends it | With the flag: not sent |
| `RESET_ON_RESUME` | Resume resets the device; without the flag resume sends only `PWR_ON` | Wake restarts the device in full (`RestartHid`: power, reset, descriptors, mode) for every device | The owner restart runs the full start for every device | Q3 |
| `DELAY_WAKEUP_AFTER_RESUME` | 1500 ms before the resume wake | None | None | With the flag: 1500 ms before the first command after resume |

Linux also retries the start reset three more times, 1000 ms apart, when the reset command fails (`i2c_hid_parse`), and retries the first read after 400 to 500 us (`i2c_hid_probe_address`). The NT core has its own presence wait (300 ms, 5 ms steps); these stay as they are.

Slice Q1 as built in the NT core: a flag acts only on a device that has a row, and a device without one sees the same transfers and waits as before. Q1 and Q2 of section 17 (60 ms after `PWR_ON`, `PWR_ON` after reset) are therefore not applied. With `NO_IRQ_AFTER_RESET` the core waits 100 ms and reads for no answer; with `BAD_INPUT_SIZE` the read budget stands for an oversized length; with `NO_SLEEP_ON_SUSPEND` no `SET_POWER(SLEEP)` is sent at suspend (stop sends it as before); with `DELAY_WAKEUP_AFTER_RESUME` the restart waits 1500 ms before its first command. `NO_WAKEUP_AFTER_RESET`, `BOGUS_IRQ` and `RESET_ON_RESUME` are what the core does for every device. The ignore list and the route choice of section 6 are not built.

The ELAN protocol node is made only when `Services\PLATI2C\Parameters\I2cProtocolNodes` is nonzero; Setup
writes it only for the untried ELAN row. With the value absent or 0, the default, the walk differs from the
one without this part by: one comparison with `ELAN0001` for each ACPI node that is not HID compatible, four
queries for a protocol node for each active controller at start, and on 9x one look at an empty list for each
fallback open. No ACPI method is evaluated for it, the value is read only for an `ELAN0001` node, and the HID
candidates, their order and their opening are unchanged. The maintainers accept that cost.

### 4.3 DMI rows and descriptor overrides

`linux:i2c-hid-dmi-quirks.c` adds two kinds of row keyed by the system's DMI strings:

- `i2c_hid_dmi_quirk_table`: one row, "dynabook K50/FR" (system vendor "Dynabook Inc."), ELAN 04F3:2DCD, `HID_QUIRK_X_INVERT` and `HID_QUIRK_Y_INVERT`. The table's device id also names the Win 8 multitouch group, but `i2c_hid_get_dmi_quirks` compares only the vendor and product after the DMI match, and so does the port; the integration adds no group test. `i2cq_dmi_quirks` holds it as data and compares the strings exactly (`DMI_EXACT_MATCH`); the caller supplies the strings. The inversion maps to the touch host's axis inversion (`TouchInvertX`, `TouchInvertY` are user settings; this one is applied under them, so a user setting still inverts the result).
- `i2c_hid_dmi_desc_override_table`: SIPODEV SP1064 touch pads (`SYNA3602:00`) on fourteen systems that have no HID descriptor and no report descriptor; Linux injects both. Not carried in this task: the descriptors are long, the devices are touch pads that `ptp.c` serves, and both need the DMI contract (P5). Slice Q6 carries them once P5 exists.

The DMI strings are a platform service (P5). Until it exists, `i2cq_dmi_quirks` is called with no strings and returns no flags.

## 5. Power and reset sequencing

### 5.1 On the systems served

Every system this repository serves is a PC with ACPI firmware, or with none (DOS, 3.x and NT 3.1 to 4.0 machines may predate ACPI; the platform then has no I2C candidates). On ACPI firmware the panel's power is switched by `_PS0` and `_PS3`, and the reset line, when firmware lists one, is a `GpioIo` of `_CRS`. The NT core already runs, in this order (`PowerUp`, `PulseReset`, record 0012d): reset asserted for 5 ms, reset released, 10 ms, then `_INI` (NT 3.1 to 4.0 only) and `_PS0`, each optional when firmware has none; at stop and sleep, reset asserted then `_PS3` (`PowerDown`, `I2cHidDeviceSleep`). This order is release 1's and stays the sequence of the HID route; this record changes nothing in it. A quirk changes only the HID commands around it: `NO_SLEEP_ON_SUSPEND` drops the `SET_POWER(SLEEP)` command alone, and the reset assertion and `_PS3` after it stay as they are. `linux:i2c-hid-acpi.c` itself does only `acpi_device_fix_up_power` at probe (which evaluates `_PS0`) and `_PS3`-equivalent D3cold at shutdown.

### 5.2 The Device Tree timing data

`linux:i2c-hid-of-elan.c` and `linux:i2c-hid-of-goodix.c` are Device Tree drivers: they match only `compatible` strings (`elan,ekth6915`, `elan,ekth6a12nay`, `ilitek,ili9882t`, `ilitek,ili2901`, `goodix,gt7375p`) and have no ACPI match table. On ACPI systems Linux reaches the same panels through `i2c-hid-acpi.c`, where firmware does the power sequencing. Their timing data is carried as data (`i2cq_of_power` in `i2cquirk.c`):

| Compatible | Post power (ms) | Post reset release (ms) | Post reset assert at power down (ms) | Descriptor register | Main supply |
|---|---|---|---|---|---|
| `elan,ekth6915` | 1 | 300 | 0 | 0001h | `vcc33` |
| `elan,ekth6a12nay` | 10 | 300 | 0 | 0001h | `vcc33` |
| `ilitek,ili9882t` | 1 | 200 | 65 | 0001h | none (panel follower) |
| `ilitek,ili2901` | 10 | 100 | 0 | 0001h | `vcc33` |
| `goodix,gt7375p` | 10 | 180 | (not used) | 0001h | `vdd`, `mainboard-vddio` |

`i2cq_of_power_up` and `i2cq_of_power_down` turn a row into a step program, following `elan_i2c_hid_power_up` and `elan_i2c_hid_power_down`, and `goodix_i2c_hid_power_up` and `goodix_i2c_hid_power_down` (including their `no-reset-on-power-off` and `goodix,no-reset-during-suspend` property paths, given by the caller). A supply step is `I2CS_SUPPLY_ON` or `I2CS_SUPPLY_OFF`. A program may hold two of them (main and IO supply). The rule for every program of this record, on ACPI firmware: the power transition is the whole node's and the core owns it, not the program. The core keeps one powered flag per node, issues `_PS0` once before the first step or transfer of an attach, and `_PS3` once after the last step of a failed attach or detach, each only when the flag changes; whether a suspend and resume also cycle power is the route's, in its table (ELAN 7.4: with a reset line yes, without one no; Goodix 8.3: no); a supply step never issues an ACPI call itself and stands for that transition (P6). A power-up that fails unwinds by running the row's power-down program and then the core's one `_PS3`; a power-down step that fails is logged and the rest still runs. No ACPI node is mapped to a row without firmware evidence (Q4), so none of this changes the release 1 order of 5.1.

### 5.3 The protocol decoders

The ELAN and Goodix protocol decoders have their own power and reset programs (sections 7.4 and 8.3). They use the reset line the platform already drives and, for Goodix, the interrupt line as an output (P3).

## 6. ACPI matches

### 6.1 The HID route

`linux:i2c-hid-acpi.c` matches `ACPI0C50` and `PNP0C50` (by `_HID` or `_CID`, as `acpi_match_device_ids` compares every id of the node), refuses the ids of `i2c_hid_acpi_blacklist` (`CHPN0001`, the Chipone ICN8505, which has `_CID PNP0C50` but is not HID compatible; `IDEA5002`, which causes interrupt storms and spurious wakeups), and takes the HID descriptor register from `_DSM` (UUID 3CDFF6F7-4267-4555-AD05-B30A3D8938DE, revision 1, function 1, an integer). Without the `_DSM` integer Linux does not bind. The cores already match PNP0C50 and ACPI0C50 and evaluate the `_DSM` (rows I1 and I2), and they also try the usual registers and addresses when `_DSM` is missing (row I3, mode 1 of `I2cHid`). That fallback stays; the ignore list is added (`i2cq_acpi_ignored`), and an ignored node is skipped with a log line (draft, section 16).

### 6.2 One node, one route

`i2cq_acpi_route(ids, n, dsm)` decides the route of one ACPI node. `dsm` is the `_DSM` result, one of `I2CQ_DSM_OK` (an integer), `I2CQ_DSM_ABSENT` (no `_DSM`, or not function 1), `I2CQ_DSM_FAILED` (refused or failed) and `I2CQ_DSM_DEFERRED` (not answered yet). A HID compatible node, not ignored, whose `_DSM` failed or is deferred gets `I2CQ_ROUTE_DEFER`: the core sends no reset, makes no power transition and probes no register for it until the answer comes. Otherwise, in this order:

1. The node matches `PNP0C50` or `ACPI0C50`, is not on the ignore list, and its `_DSM` gave a register: the HID route.
2. The node's `_HID` or a `_CID` is an ELAN protocol id (`ELAN0001`, `elants_acpi_id`) or a Goodix one (`GDIX1001`, `GDIX1002`, `GDX9110`, `goodix_acpi_match`): that protocol route. `elants_acpi_is_hid_device` refuses a node that is HID compatible and has the `_DSM` integer, which step 1 already took. `goodix.c` has no such check; step 1 puts the HID route first for Goodix too, so one node is never served twice.
3. The node matches `PNP0C50` or `ACPI0C50`, is not ignored, and has no `_DSM` method: the HID route with the cores' register fallback (a departure from Linux, which refuses; the cores keep the behaviour of rows I2 and I3).
4. An ignored node: no route.

The route is chosen once per node from all its ids, so a node with an ELAN or Goodix `_HID` and a `PNP0C50` `_CID` gets one route and, on 2000 to 7, one child (P1). The address of a node that is ignored, deferred or taken by a protocol route is never probed by the usual-address fallback (row I3), and when the inventory is incomplete the fallback does not run at all, as records 0004 and 0012d already have it for unresolved devices. On NT the core today powers a target before it tries the provider's register hints, and the 9x inventory carries a cached descriptor register while its flat `target_evaluate` has no `_DSM` operation; slice Q1 therefore waits on P2 for both cores, not only on the answers to Q1 to Q3.

The ELAN I2C touch pads of `drivers/input/mouse/elan_i2c_core.c` (`ELAN0000` and others) are not part of this task.

### 6.3 Windows binding evidence

The NT function driver on 2000 to 7 binds the platform's child nodes `PLATI2C\HID` (`src/nt/inf/RDCHIDI.INF`), not ACPI ids. A protocol node needs a child id of its own from the platform (P1). Before the HID or protocol route serves an ACPI id on 2000 to 7, a reading records which in-box INF of each system names one of the route's ids, `ACPI\PNP0C50`, `ACPI\ACPI0C50`, `ACPI\ELAN0001`, `ACPI\GDIX1001`, `ACPI\GDIX1002` or `ACPI\GDX9110`, as a hardware or compatible id (expected none before Windows 8; not read; the matrix is that of 14.2), so that no device Windows serves better is taken over (`AGENTS.md`).

## 7. The ELAN protocol decoder (elants)

`src/core/touch/elants/telan.c` ports the packet and command code of `linux:elants_i2c.c`. The bus I/O stays in each core; the file holds the command bytes, the reply checks, the info parsers and the report state machine.

### 7.1 Identity and chips

ACPI `ELAN0001` is the EKTH3500 family (`elants_acpi_id`). The EKTF3624 is a Device Tree and I2C-id match only (`elan,ektf3624`, `ektf3624`); on ACPI systems it is reached only through a firmware evidence reading (Q5). The decoder takes the chip as a parameter (`TE_EKTH3500`, `TE_EKTF3624`).

### 7.2 Start

From `elants_i2c_initialize`, as a step program with three tries:

1. software reset: write `77 77 77 77`; wait 30 ms (the comment: at least 10 and no more than 40 ms before fastboot);
2. fastboot: write `4D 61 69 6E`;
3. wait 50 ms (`BOOT_TIME_DELAY_MS`), read 4 bytes: `55 55 55 55` is the hello packet (operational), `55 55 80 80` the recovery packet (the controller is in its boot loader and has no usable firmware); anything else is invalid and the next try starts.

Then the queries, each one combined write and read (a repeated START) of 4 or 6 bytes and exactly the reply length, a reply of any other length being a failed try (`te_query_reply_ok`; only such a reply reaches the parsers), with the reply's first byte checked against the command (`53` to `52`, `5B` to `9B`, `96` to `95`, `elants_i2c_execute_command`): firmware id (`53 F0 00 01`, retried while it reads FFFFh), boot code version (`53 10 00 01`), firmware version (`53 00 00 01`, retried while 0000h or FFFFh), test version (`53 E0 00 01`), and the panel information: for EKTH3500 the trace counts (`5B 00 00 00 00 00`, 17 bytes), the oversampling rate (`53 D6 00 01`) and the physical scan and drive sizes (`53 D7 00 01`, `53 D8 00 01`); for EKTF3624 the X and Y sizes (`53 60 00 00`, `53 63 00 00`) with the fixed range 0 to 2239 and 0 to 1407. The version value is the first four reply bytes, big-endian, shifted right 4 (`elants_i2c_parse_version`). `te_info_ekth` computes the range as `(rows - 1) * osr` and `(cols - 1) * osr` (`ELAN_TS_RESOLUTION`); with a zero row, column or rate count Linux leaves the range unset (0); the port uses 0 to FFFh then, so that the scaling has a range (the file says so). Linux divides the range by the physical size without checking it for zero; the port gives a resolution of 0 when the size is 0 (the file says so).

A device in recovery is not served: the firmware update path (`elants_i2c_fw_update` and its IAP pages) is not carried (no vendor firmware is used, `AGENTS.md`), and the device report shows "recovery". The recalibration command (`elants_i2c_calibrate`) is not carried: no setting or client offers it.

### 7.3 Reports

`te_input` takes one read (Linux reads 169 bytes, `MAX_PACKET_SIZE`) and ports `elants_i2c_irq` with `elants_i2c_event` and `elants_i2c_mt_event`:

- the 4-byte header's type: `55` (hello) and `52` (a late reply) are skipped; `64 64 64 64` (wait) moves to the queue-header state, any other `64` packet is invalid; `62` is one 10-finger packet whose length is byte 2 (a length other than 55, or 40 on EKTF3624, is refused: Linux passes it on unchecked); `63` is 1 to 3 packets of `byte 2 / byte 1` bytes each (55, or 40 on EKTF3624 as its old format); `66` is the same as `63` on EKTF3624 and skipped on EKTH3500; in the queue-header state everything but `63` is skipped;
- a packet's checksum is the 8-bit sum of its bytes 0 to 33, checked against byte 34; a bad checksum or a type other than `62` drops the packet;
- the contacts: byte 2 low nibble is the count, byte 1 with bits 4 and 5 of byte 2 the 10-bit slot mask; slot `i` has 12-bit X and Y from bytes `3 + 3i` to `5 + 3i`, pressure at `45 + i` and width at `35 + i`; the 40-byte EKTF3624 packet has 4-bit widths, two per byte, used as pressure too; byte 33 bit 0 clear marks every contact a palm.

Each good packet gives one frame: the touch screen collection, one contact per set slot (id the slot number), `TW_CF_TIP | TW_CF_RANGE`, and `TW_CF_NOCONF` for a palm; X and Y scaled from the panel range to 0 to 65535; a slot not in the frame is up (the engine's tracker releases it). Pressure and width are kept in the decoder state per slot, not in the contact. Where Linux reads a fixed 169-byte buffer, the port reads only within the bytes it was given and drops a packet that does not fit (the file says so at the place).

### 7.4 Power, suspend and resume

`elants_i2c_power_on` with a reset line: supplies on, 5 ms, reset released, 20 ms; without one, nothing (firmware powers the panel). `elants_i2c_power_off`: reset asserted, supplies off. Suspend: with a reset line, power off; without one, the sleep command `54 50 00 01` (three tries); on a wake-capable device nothing. Resume: power on and the whole start again; without a reset line, `54 58 00 01` (three tries); on a wake-capable device the software reset. None of these is sent in recovery (`-EBUSY`). The programs are data in `telan.c`; whether a core has a wake-capable device is a reading owed (the cores do not arm wake today).

Who issues each ACPI call. On an ACPI system Linux's I2C bus powers the node to D0 before probe and to D3cold after remove (`dev_pm_domain_attach` and `_detach`, outside `elants_i2c.c`); the driver's programs only add the reset and supply steps. The ELAN core here does the same, with exactly one transition each way, per layout:

| Layout | Attach | Failed attach | Suspend | Resume | Detach |
|---|---|---|---|---|---|
| With a reset line | `_PS0` once by the core, then `te_power_on` (its supply steps issue nothing), then the start | `te_power_off` (reset asserted; its supply steps issue nothing), then `_PS3` once by the core | `te_power_off`, then `_PS3` once by the core | `_PS0` once by the core, `te_power_on`, the whole start | as failed attach |
| Without a reset line | `_PS0` once by the core; `te_power_on` does nothing (every step needs a reset line); then the start | `_PS3` once by the core | `te_suspend` (the sleep command); power is kept, no `_PS3` | `te_resume_no_reset` (the active command); no `_PS0` | `_PS3` once by the core |

This is the rule of section 5.2 (the core's powered flag, one transition each way, supply steps issuing nothing) applied to ELAN, and the protocol ownership of section 8.3. Counted ACPI calls: with a reset line, attach 1 `_PS0`, failed attach 1 `_PS3`, suspend 1 `_PS3`, resume 1 `_PS0`, detach 1 `_PS3`; without one, attach 1 `_PS0`, failed attach 1 `_PS3`, suspend and resume none, detach 1 `_PS3`. Slice E2's host fixture counts them for both layouts.

Slice E2 as built (NT): the platform lists `ELAN0001` nodes that are not HID compatible apart from the HID candidates, opens them as `I2C_PROTOCOL` + n (`i2cbus.h`) and, on 2000 to 7, gives each a child (`PLATI2C\ELAN0001`). A HID compatible node stays on the HID route whatever its `_HID`, so step 2 of section 6.2 reaches only nodes without a HID id, and the nodes of the HID route are listed as before.

## 8. The Goodix protocol decoder

Decision of the maintainers: no Goodix protocol decoder is carried and the platform opens no Goodix node,
because nothing binds it and a node without a driver would be shown. This section stays as the
description for a later slice.

`src/core/touch/goodix/tgoodix.c` ports the report and configuration code of `linux:goodix.c` and `goodix.h`.

### 8.1 Identity and chips

ACPI `GDIX1001`, `GDIX1002` and `GDX9110`. The address is 5Dh or 14h; the reset sequence selects it by the level of the interrupt line while reset rises (high selects 14h). The product id is the first four bytes at register 8140h as text, the version the little-endian word at 8144h (`goodix_read_version`). The id chooses the chip data (`goodix_get_chip_data`, default GT9x): GT1x (`1151`, `1158`, `5663`, `5688`, `917S`, `9286`) configuration at 8050h, 240 bytes, 16-bit checksum; GT911 (`911`, `9271`, `9110`, `9111`, `927`, `928`) at 8047h, 186 bytes; GT967 (`912`, `9147`, `967`) at 8047h, 228 bytes; GT9x at 8047h, 240 bytes, both with the 8-bit checksum.

### 8.2 Configuration

`goodix_read_config`: X and Y maximum from configuration bytes 1 to 4 (little-endian; the range is 0 to the value minus 1), the contact limit from byte 5 (low nibble), the interrupt trigger from byte 6 (rising, falling, low or high). When the read fails, or a maximum or the limit is zero, the defaults are 0 to 4095 and ten contacts (Linux first retries after a controller reset when it can drive both lines; the program does that too). The configuration checks (`goodix_check_cfg_8` and `_16`: a two's complement byte or big-endian word sum and the "config fresh" byte) are carried for the resume path, which writes the configuration back after a reset. Loading a configuration file from disk (`goodix_<id>_cfg.bin`) and uploading firmware to flashless controllers (`goodix_fwupload.c`, not in the reference set) are not carried: no vendor file is used.

### 8.3 Lines, reset and resume

`goodix_add_acpi_gpio_mappings` decides from the `_CRS` GPIO list how the interrupt line is reached; `tg_pin_plan` ports it: a `GpioInt` first among two or three entries, or last of two, gives both lines by index; one `GpioIo` and the methods `INTI` and `INTO` gives the reset line and the methods for the interrupt line; two `GpioIo` on a Bay Trail SoC gives reset then interrupt; one `GpioInt` alone means `_PS0` does the reset, after which the interrupt line is set to input explicitly (Linux maps it for that reason) and is not driven (`fw_reset`); anything else is unexpected: Linux attempts the `_PS0` power fix-up and refuses the GPIO mapping, and no route is served from that layout (`ps0` set, `fw_reset` clear). The Cherry Trail interrupt override (`soc_intel_is_cht`) is a platform matter (P7).

The reset (`goodix_reset_no_int_sync` and `goodix_int_sync`): reset low, 20 ms; interrupt line output, high for address 14h and low for 5Dh; at least 100 us (1 ms here); reset high; at least 5 ms (6 ms); on a non-ACPI board the reset line back to input; then the interrupt line low for 50 ms and back to input. The I2C test reads one byte of 8140h twice, 20 ms apart. Suspend: interrupt line low for 5 ms, the screen-off command (write 05h to 8040h), 58 ms. Resume: interrupt line high for 2 to 5 ms, the 50 ms sync, then the configuration version (byte 0 of the configuration register) compared with the stored one; a difference or a failed read resets the controller and writes the stored configuration back, with 10 ms for it to take effect. Without a drivable interrupt line nothing is sent at suspend or resume. These sequences need P3 and P4; until they exist the Goodix route is served only where `tg_pin_plan` gives `fw_reset`. A suspend that fails after the interrupt line was driven returns the line to input and restores input service before it reports the failure (Linux re-requests its interrupt). The interrupt trigger of the configuration (byte 6) is given to the platform with the line (P3); where the platform cannot set it, the core polls the report register every 8 ms while touched and 30 ms otherwise, as the HID route's poll does, and a poll that finds the buffer not ready is not an error.

Power ownership. A protocol route is not the HID route of 5.1, so it owns its node's power itself, in the core that serves it. Before any reset, GPIO step or I2C transfer, the core runs `_PS0` once (where firmware has it: Linux enables `AVDD28` and `VDDIO` before the Goodix reset and the bus test, `goodix_ts_probe`). Then, with a drivable plan (`TG_PIN_ACPI_GPIO` or `TG_PIN_ACPI_METHOD`), the reset program runs only when the bus test or the configuration read fails, as Linux retries after a reset (`reset_controller_at_probe` stays false on ACPI); with `fw_reset`, the interrupt line is set to input after `_PS0`. A failed attach unwinds in reverse: on the drivable layouts the interrupt line back to input (on the `fw_reset` layout as its row in the table below says), then `_PS3` once (Linux disables the supplies, `goodix_disable_regulators`); the reset line is left as it is on ACPI boards (`GPIOD_ASIS`). The input service of the node (its interrupt gate or poll, and any read in flight) is stopped and drained before any step that drives the interrupt line (reset, suspend, resume) and restarted only after the line is input again, as Linux frees its interrupt first. The ELAN route follows the same ownership; its per-layout transitions are the table of section 7.4.

Suspend and resume per layout. Linux's Goodix driver keeps the controller powered across suspend and puts it to sleep through the interrupt line; the rule of section 5.2 is applied with that, as this table, which is the rule for Goodix:

| Layout (`tg_pin_plan`) | Attach | Failed attach | Suspend | Resume | Detach |
|---|---|---|---|---|---|
| Drivable lines (`TG_PIN_ACPI_GPIO`, `TG_PIN_ACPI_METHOD`) | `_PS0` once; bus test, reset only after a failed test or configuration read; interrupt line input | interrupt line input, `_PS3` once | input service drained; `tg_suspend_program` (interrupt line low, screen-off command, 58 ms); power kept, no ACPI call; the interrupt line stays an output, low, until resume; on a failed command the line goes back to input and input service is restored, as Linux does | `tg_resume_program` (line high, then the 50 ms sync, line input), the configuration check, reset and restore only as described below; no ACPI call; input service restarted | input service drained, interrupt line input, `_PS3` once |
| `_PS0` resets (`fw_reset`) | `_PS0` once (it resets the controller); interrupt line set to input; bus test | `_PS3` once; the interrupt line was set to input at attach, so nothing drives it; if that setting failed, the attach has already failed and the setting is not retried before `_PS3` (the line is the platform's again once the node is closed) | input service stopped (Linux disables its interrupt); power kept, no ACPI call, no line driven, no command | input service restarted; no ACPI call, so no reset | `_PS3` once |
| Not served (`TG_PIN_NONE` without `fw_reset`, unexpected layouts) | no route | | | | |

Counted ACPI calls: both served layouts make one `_PS0` at attach, one `_PS3` at failed attach or detach, and none at suspend or resume. Slice G2's host fixture counts them for both layouts, with the line states of the table.

Restoring the configuration at resume is allowed only for a complete read of the chip's configuration length that, once its checksum is prepared, passes the same check the write uses (`tg_restore_ok`; Linux checks in `goodix_send_cfg`). For GT1x, `goodix_check_cfg_16` sums the word at 236, which takes in the checksum's own high byte at 237, so a prepared image passes only when that byte is unchanged by the preparation; an image that fails is not written, and the resume resets the controller and reads the configuration again. A failed or short start read gives the default geometry and never a configuration to write. The host tests run that prepare-and-check sequence with a nonzero high byte.

### 8.4 Reports

`goodix_ts_read_input_report` reads the status byte, the first contact and the key byte from 814Eh (`1 + size + 1` bytes), and when more than one contact is down, the rest in a second read that continues the same register range. Bit 7 of the status is "buffer ready" (Linux polls for 20 ms, then gives up: a spurious interrupt after a finger up); the low nibble is the count, above the configuration's limit a protocol error; bit 4 "have key". After the report the driver writes 0 to 814Eh. `tg_first_read`, `tg_second_read` and `tg_ack` give those requests as data; `tg_input` decodes the contiguous register image:

- the standard 8-byte contact: id in byte 0 low nibble, X, Y and width as little-endian words at bytes 1, 3 and 5;
- the 9-byte contact (`goodix_ts_report_touch_9b`): id in byte 1, X, Y and width at bytes 3, 5 and 7. Linux selects it by DMI only (`nine_bytes_report`: Lenovo Yoga Book X90 and X91), not by chip; the GT1x and GT9x chips differ in their configuration (8.1), not in the report. The decoder takes the contact size from its caller, and the DMI rows wait on P5;
- a pen: one contact whose first byte has bit 7 set (`goodix_ts_report_pen_down`): X, Y and pressure at bytes 2, 4 and 6 of the image (4, 6 and 8 for the 9-byte layout), the key byte's bits 4 and 5 the two stylus buttons;
- keys: when "have key" is set, the byte after the contacts has one bit per key, key 0 the Windows key (Linux `KEY_LEFTMETA`) and keys 1 to 6 F1 to F6.

Frames: a pen report gives a pen collection frame with one contact (tip, in range, barrel from button 1); the first report after a pen gives an empty pen frame before the touch frame, so the pen lifts; every other report gives a touch screen frame with its contacts (X and Y scaled from the configuration range). Pressure, width and the second stylus button are kept in the decoder state.

Keys. The seven key bits are seven separate keys (bit 0 the Windows key, bits 1 to 6 F1 to F6), any of which can be held together. They do not go through `tw_out`, which carries only modifiers and one non-modifier key.

The panel keys and the engine's gesture keys are two independent keyboard sources. The panel source sends a make for each bit of `keys_pressed` and a break for each bit of `keys_released` after each `tg_input` call (a pen report releases the held keys there, `goodix_ts_release_keys`). The engine sends its shortcut sequences from `tw_out` as it does today (record 0002, section 21.1). Nothing merges, defers or counts holders between the two: each source sends its own events as it decides, the same as two physical keyboards on one system, and an overlap of the same key (the panel's Windows key or F4 with a gesture that uses it) behaves as the system treats the same key held on two keyboards. Where the two sources enter the system:
- NT 2000 to 7: the engine's keys go, as today, to the function's keyboard child (`RDCHIDI\Keyboard`, `dev->Keyboard` in `src/nt/wdm/wdmhidi.c`, through `HidExtSetKbdOutput` and `WdmHidKeyboard`). The panel keys get a second keyboard child of their own, with its own hardware id (a draft name, `RDCHIDI\PanelKeys`, written by the function driver's INF like the first), created through `WdmCreateChild` when the Goodix route attaches (Linux declares the seven keys on every Goodix panel, `goodix_configure_dev`, and the configuration does not say which a panel has), and removed with the device. `DisableKeyboard`, which gates the first child (`EnableKeyboard` in `wdmhidi.c`), gates this one too: with it set, the child is not created and the panel keys are not delivered. One rule covers delivery to the panel-key child. The route keeps a delivered bitmap: the panel keys whose make the class has consumed and whose break it has not. It is updated only from what the class actually took: an event counts as delivered only when it is within the count the class callback reports consumed for that batch. The child can deliver input when it is started, connected to `kbdclass` and enabled by it (the port's enable count above zero). Whenever delivery becomes possible (the first enable, a re-enable, and after a batch the class consumed only in part), the route reconciles: it sends a break for each key delivered but no longer held by the panel and a make for each key held but not delivered, from the panel's current state (`tg_state.keys`), and nothing else. While delivery is possible, each panel edge is sent as it comes and the bitmap follows what is consumed; an edge the class did not take is left to the next reconciliation. While delivery is not possible, nothing is sent and nothing is queued; the panel state goes on changing, and a tap completed in that time is not delivered. Before the last disable of the child takes effect, and at stop or removal, the route sends a break for every delivered key. At the last disable, a cleanup break the class does not consume keeps its delivered bit, and the break is sent again at each later chance to deliver (the next enable reconciles it with the rest). At stop and removal there is no later chance: a cleanup break the class does not consume clears its delivered bit and is logged, and that key's release then rests on the system releasing the keys of a keyboard device that is removed (a reading owed in slice G2). A break of a key not in the bitmap is never sent. The panel events go only to that child, so `kbdclass` sees two keyboard devices and Windows treats an overlap of the same key as it treats two keyboards. The second child is a change of the function driver in `src/nt/wdm`, made in slice G2 with its INF line and the import list check; no other route creates it.
- NT 3.1 to 4.0 (`RDCHIDI.SYS`): the private keyboard port is one keyboard device. The panel's `USB_KEY_EVENT` records and the engine's go to it in the order they are made, and the system sees one source. Nothing merges them: with the panel holding F4, a gesture's F4 make and break reach the system as a second F4 make and then a break, so F4 is up for the system while the panel still holds it, and the panel's later break is a break of a key already up. What NT 3.1 to 4.0 does with that stream is a reading owed.
- 95, 98, Me: the VxD's keyboard service is one keyboard input to VKD; the same holds, and the behaviour of the same stream is a reading owed.

Each source releases only its own keys: at suspend, detach or loss of the device the core calls `tg_release_keys` and sends a break for each bit it returns; the engine releases its keys as it does today.

Slice G2 has host cases for: each source alone (a panel key make and break; a gesture shortcut with no panel key held); F1 and F2 held together and released one at a time by reports; the release of the panel's held keys at suspend and at detach (one break for each held bit, none for a key not held); the delivery rule on 2000 to 7 (the child connected but not yet enabled, then enabled: a key held at the enable gets one make then, a tap completed before it nothing; a key released while the child is disabled on the same connection, then re-enabled: one break at the disable, nothing at the re-enable; a key pressed while disabled and held at the re-enable: one make at the re-enable; a batch of three makes of which the class consumes one: the other two sent at the next reconciliation, each key made once; stop with keys delivered: one break each, none for a key not delivered; the class rejecting a cleanup break at the last disable: the bit stays and the break is sent at the next enable; the class rejecting a cleanup break at stop: the bit cleared and the log line written); `DisableKeyboard` set (no panel-key child, no panel key event, the engine's keys unchanged); and one overlap at the system boundary: panel F4 make, then the Close gesture (Alt make, F4 make, F4 break, Alt break), then the panel F4 break, with the events each endpoint receives (2000 to 7: the panel child gets F4 make and break, the engine child the four Close events; NT 3.1 to 4.0 and 9x: the one port gets all six in that order). A model reading repeats the F1 and F2 case and the overlap on 2000, XP, 7, NT 4.0 and 98 SE, recording what the system did.

The keys go to the keyboard sink in slice G2, with the X inversion of `inverted_x_screen` (Cube I15-TC) waiting on P5.

## 9. hid-multitouch quirks on I2C

### 9.1 The rows

The `mt_devices` rows of `linux:hid-multitouch.c` whose bus is I2C or any, in table order (Linux takes the first match, `hid_match_id`):

| VID:PID | Group | Class |
|---|---|---|
| 04F3:313A, 04F3:3148 | Win 8 | `MT_CLS_WIN_8_FORCE_MULTI_INPUT` |
| 04F3:32AE | Win 8 | `MT_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU` |
| 27C6:01E8, 01E9, 01E0 (GT7868Q) | any | `MT_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU` |
| 347D:7853, 35CC:0104 | Win 8 | `MT_CLS_VTL` |
| 1FD2:7010 | generic | `MT_CLS_LG` |
| 1B96:1B05 | Win 8 | `MT_CLS_NSMU` |
| 06CB:8323 | Win 8 | `MT_CLS_RAZER_BLADE_STEALTH` |
| 06CB:CD7E, CDDC, CE08, CE09 | Win 8 | `MT_CLS_WIN_8_FORCE_MULTI_INPUT` |
| 0416:C168 | Win 8 | `MT_CLS_WIN_8_NO_STICKY_FINGERS` |
| 18D1:5028 | any | `MT_CLS_GOOGLE` |
| 0457:any | any | `MT_CLS_SIS` |
| any | multitouch | `MT_CLS_DEFAULT` |
| any | Win 8 | `MT_CLS_WIN_8` |

`i2cq_mt_class` returns the class and its `MT_QUIRK_*` bits (the Linux bit numbers, `BIT(0)` to `BIT(22)`); `i2cq_hid_group` ports the part of `hid_scan_report` that sets the multitouch group (a non-constant input with the Contact Identifier usage) and the Win 8 group (a feature with usage FF0000C5h, 256 by 8 bits, or FF0000C6h, 1 by 8 bits), and the Wacom group for vendor 056Ah. Usage Minimum and Maximum ranges are taken as ranges (Linux expands them into single usages; the test is the same). The scan keeps up to 32 Usage items or ranges per main item; a main item with more is not scanned and the scan reports itself incomplete, and a core then applies no class row from section 9.1 (the device keeps the default behaviour of record 0002). Both cases have fixtures. `MT_QUIRK_CONFIDENCE`, which Linux adds for Win 8 classes on touch screens and pads with a Confidence usage, is the caller's, as it depends on the field.

### 9.2 Who uses them

The bits are one namespace with record 0030's quirks (section 4.2 there): `twmtq.c` consumes them for USB and I2C touch screens, through the one hook into `twhid.c`. The I2C table is a separate table because Linux matches the bus. For touch pads (`ptp.c`, record 0002, section 5.1) the bits that matter are `NOT_SEEN_MEANS_UP`, `CONTACT_CNT_ACCURATE`, `STICKY_FINGERS` and `WIN8_PTP_BUTTONS`; `ptp.c` takes them through a hook of its own in slice M2. `FORCE_MULTI_INPUT` (one input device per application in Linux) has no meaning on a route that delivers one pointer and is ignored. `DISABLE_WAKEUP` follows the wake path of section 4.2. `FORCE_GET_FEATURE` (the VTL class) is part of the mode write, not of the diagnostic reads of section 11: as `mt_need_to_apply_feature` does, the core reads the selected Input Mode feature report with `GET_REPORT` immediately before it writes the mode with `SET_REPORT`, the read's result is not used, and a failed read does not stop the write. Only the first Input Mode feature is written ("Some elan panels wrongly declare 2 input mode features"). Slice M2 has a host fixture that checks the command order (`GET_REPORT` of that report id, then `SET_REPORT`) for a VTL row, and none for other classes.

### 9.3 The GT7868Q descriptor fix

`mt_report_fixup`: for 27C6:01E8, 01E9 and 01E0, byte 607 of the report descriptor is 15h (Logical Minimum) where 25h (Logical Maximum) is meant; Linux changes it when it is 15h and logs otherwise. `i2cq_rdesc_fixup` does the same on the descriptor the core read, before any parser sees it.

## 10. Wacom I2C pens

`wacom_ids` ends with `I2C_DEVICE_WACOM(HID_ANY_ID)`: every Wacom I2C device is `HID_GENERIC` ("Wacom HID"), the first kind of record 0030, section 8.4. The route needs:

- the usage mapping `wacom_equivalent_usage` (0030's `wacom-usage` quirk, one port shared by both buses), so that the Wacom pages FF0Dh and FF0Ch reach `twhid.c` as Digitizers usages;
- the Input Mode feature: `wacom_hid_set_device_mode` writes 2 into the Input Mode usage found in the descriptor (`wacom_feature_mapping`), which is what `tw_hid_mode_report` already sends for a screen or pen;
- the pen data the engine does not take (pressure, tilt, twist, distance, tool type, serial number, the third barrel button, `WACOM_HID_WD_REPORT_VALID`): 0030's `struct twc_pen` beside the frame, kept for the device report. The I2C route is translate mode only (record 0002, section 21.3), so pressure and tilt are not presented to the system.

The protocol tablets, battery, LED and touch-ring paths are not I2C and stay with record 0030.

## 11. Vendor features and other collections

Today the HID route serves Mouse, Keyboard, Touch Pad, Touch Screen and Pen collections, and the rest of an I2C device's collections are not delivered: Consumer and System Control (row I16), vendor collections and game pads (rows I17 and I32), and feature reports other than the mode, selective reporting and Contact Count Maximum. No I2C game pad is in the Linux tables read (`hid-quirks.c` lists only the ASUS I2C keyboard and touch pad for its special drivers). This record proposes:

- **Feature reads for the device report.** The NT core already issues one `GET_REPORT` at start, for the touch pad type feature (`ReadPadType`); that read keeps its purpose and its place. The diagnostic reads come later: the route reads each further feature report of the descriptor once with `GET_REPORT` (HID over I2C 1.0, section 7.2.2) and puts its bytes in the device report, at most eight reports (`TW_MAXFEAT`), each at most the descriptor's feature length and never more than 256 bytes. Schedule: they become eligible only after the first input report of this start has been delivered to its consumer (a read that `i2cq_input` classifies as a report, given to the engine or pointer path); empty polls, reset acknowledgements and bogus reads do not count, so an idle device gets no diagnostic read until it is first used. After that, one read per service pass, and only in a pass with no input pending (the interrupt line deasserted, or an empty poll); a pass with input serves the input and leaves the next read to a later pass. Input that arrives while a diagnostic read is in flight is read in the next pass, after that one bounded transfer ends; no second diagnostic read starts while input is pending. Deadline: each read is one transfer under the transport's own bounded deadline. The 9x bus has one (`I2C_XFER_TIMEOUT_MS`, 20 ms); the NT `Write` and `WriteRead` take no timeout argument, so a bounded deadline on them is a platform contract (P8), and until P8 is stated the NT core does not run the diagnostic reads. A failed, short, timed out or not-ready read is recorded and ends the diagnostic reads for this start; none is retried, and input service goes on. The 9x and DOS core has no `GET_REPORT` path yet; it is added in slice V1. Writes stay limited to the features this repository sets (mode, selective reporting, Wacom Input Mode).
- **Other collections** (Q6): record 0030, section 6.1 is written for `RDCTOUCH.SYS`, a USB minidriver already hosted by the HID class. The function driver here is a child of the platform's I2C bus that delivers to `mouclass` and `kbdclass`, so presenting further collections needs its own design: a child device for the HID class, its PnP ids and INF, the minidriver registration, power and removal ownership between the function driver and that child, and the pass-through transfers. (a) Recommended: a design record of its own (slice V2), with a QEMU `i2c_hid_dev.c` game pad kind as its fixture and a reading in which the game pad collection reaches the system's game controller panel on 2000, XP and 7, as its gate; until it is accepted, those collections are not delivered and the device report lists them. On 95, 98, Me, NT 3.1 to 4.0, 3.x and DOS they are not delivered and `docs/using/` says so. (b) Not delivered anywhere.

## 12. Systems

A cell is a planned route; it is claimed only when its reading is recorded (14.2).

| System | Quirk table (4) | ACPI route choice (6) | ELAN and Goodix decoders (7, 8) | mt quirks (9) | Readings owed |
|---|---|---|---|---|---|
| DOS, Windows 1.x to 3.x (`RDCHI2C.MOD`, 3.x enhanced VxD) | Yes (the shared 9x and DOS core) | Yes | When the platform's DOS inventory gives protocol nodes (P1) | With `twmtq.c` | Reset quirk and decoder start on the DOS model |
| 95, 98, Me (winhid VxD) | Yes | Yes | With P1, P3 | Yes | The same on 98 SE and Me |
| NT 3.1 to 4.0 (`RDCHIDI.SYS`) | Yes | Yes | With P1, P3, P4 | Yes | NT 4.0 and 3.51 |
| 2000 to 7 (function driver) | Yes | Yes, and the child id of P1 | With P1 to P4 | Yes | 2000, XP, 7; the in-box INF reading of 6.3 |

## 13. What can be built now

In `src/core`, with no I/O and no change to any arrived or existing file:

- `src/core/i2chid/quirks/i2cseq.h`: the step program format.
- `src/core/i2chid/quirks/i2cquirk.h`, `i2cquirk.c`: the quirk table and lookup (4.1), the plan and input classification (4.2), the DMI row (4.3), the Device Tree timing data and its programs (5.2), the ACPI ignore list and route choice (6), the I2C mt rows, the group scan and the GT7868Q fix (9).
- `src/core/touch/elants/telan.h`, `telan.c`: commands, replies, info parsers, start and power programs, the report state machine (7).
- `src/core/touch/goodix/tgoodix.h`, `tgoodix.c`: chip data, version and configuration parsers and checks, the pin plan, the reset, suspend and resume programs, the read requests and the report decoder (8).

The core wiring (slices Q1, E2, G2) changes the two I2C cores and waits on the contracts that each needs.

## 14. Tests

### 14.1 Host tests

- `src/core/i2chid/quirks/test`: the lookup (exact rows, any-product rows, last row wins, no row), the plan per flag, the input classification (reset acknowledgement, empty poll, FFFFh ignored for every device, lengths below 3 never clamped, oversized lengths clamped to the read budget under `BAD_INPUT_SIZE`), the route choice (each step of 6.2, each `_DSM` result, mixed `_HID` and `_CID` nodes, ignored ids, case), the DMI row (exact strings only), the Device Tree programs, the mt rows (table order, groups), the group scan (multitouch, Win 8 by each certification usage, usage ranges, more usages than kept, constant inputs, truncated items, Push and Pop), and the GT7868Q fix.
- `src/core/touch/elants/test`: hello, recovery and invalid packets; reply checks; version and info parsers (with zero counts and zero sizes); single, normal and EKTF3624 normal2 and old-format packets; the wait and queue-header states; bad checksum, unknown type, bad count, mismatched length, truncated reads; palms; scaling at the corners.
- `src/core/touch/goodix/test`: chip data by id, version, configuration ranges and defaults, both checksums, the pin plan cases, the reset program for both addresses, the read requests, 8- and 9-byte contacts, pen down and up, keys, buffer not ready, too many contacts, truncated images.
- Each suite plants three or four faults (altered copies that must build and fail a named check).

### 14.2 Readings owed

- QEMU: the `i2c_hid_dev.c` model gains properties for a device that does not acknowledge reset, one that answers FFFFh to an empty poll, and one with an oversized length; two new I2C models speak the ELAN and Goodix protocols with the ACPI nodes of 6.2 (`ELAN0001`; `GDIX1001` with a `GpioInt` and a `GpioIo`, and with `INTI` and `INTO`). Each is an emulator reading on the systems of section 12, recorded in `docs/testing/`. Acceptance cases, each with its observable result: a mixed node (`ELAN0001` with `_CID PNP0C50`, with and without the `_DSM`) gets one route and, on 2000 to 7, one child; the model at an ignored, a deferred and a protocol-owned address logs no transfer from the usual-address fallback, also with an incomplete inventory, where the fallback logs no transfer at all; the diagnostic reads of section 11 (the model logs one `GET_REPORT` per feature, the first only after the first input report is delivered; an initially idle model logs none until it is touched; a touch that arrives while a diagnostic read is in flight is delivered in the next pass, before any further diagnostic read; a model property that stalls one read ends the reads, and input continues); the VTL command order (`GET_REPORT` before `SET_REPORT`); start with each reset quirk (device served, reset logged as acknowledged or timed); suspend and resume order (the commands the model logs, in order, and input after resume); the ELAN and Goodix starts and reports (pointer movement and lift); Goodix keys pressed and released (the Windows key and F1 seen and released; F1 and F2 held together and released one at a time, each break seen; the keys released at suspend); and, on 98 SE and Me, the pointer installation and first-touch order of record 0005 rerun unchanged after slice Q1.
- Windows: the in-box INF reading of 6.3 for `ACPI\PNP0C50`, `ACPI\ACPI0C50`, `ACPI\ELAN0001`, `ACPI\GDIX1001`, `ACPI\GDIX1002`, `ACPI\GDX9110` and the same ids as compatible ids (`*PNP0C50` forms), on 2000, XP, Server 2003, Vista and 7. NT 3.50 and Server 2003 stay as the device list has them: unclaimed until the 4.5 matrix extension reads them.
- rdc-platform-drivers: how its inventories present a non-HID node, and its `_DSM` evaluation on a node that is not PNP0C50 (the route choice of 6.2 needs the `_DSM` result for an `ELAN0001` with `_CID PNP0C50`).
- Real hardware: none in the maintainers' bench lists has an ELAN or Goodix protocol panel or a listed quirk device; a field report adds one (`docs/issues/`).

## 15. Provenance

- **Files ported from Linux v6.12** (`i2cquirk.c`, `i2cquirk.h` from `i2c-hid-core.c`, `i2c-hid-acpi.c`, `i2c-hid-of-elan.c`, `i2c-hid-of-goodix.c`, `i2c-hid-dmi-quirks.c`, `hid-multitouch.c` and `hid-core.c`; `telan.c`, `telan.h` from `elants_i2c.c`; `tgoodix.c`, `tgoodix.h` from `goodix.c` and `goodix.h`): each keeps the copyright notices of the files it takes from, says GPL-2.0-only, names the Linux files and functions, and has its `NOTICE.md` row, its `docs/legal-provenance.md` entry and its `docs/provenance/source-files.tsv` row with the SHA-256 of each Linux file. `hid-ids.h` is read for ids only.
- **Files written here** (`i2cseq.h`, the tests and their build scripts) say GPL-2.0-or-later.
- No vendor driver, firmware, configuration file or descriptor dump is used. TOUCHWIN and USBWIN files are not changed by this record.

## 16. Strings

No new installer line. One new Device Manager name, for the panel-key keyboard child of 8.4 on 2000 to 7, drafted with slice G2 and ending in ` (RDC)`; no other new Device Manager name. Log and device report texts are drafts until the maintainers approve them, collected with the slice that adds them: "quirks %08lx", "ACPI device %s ignored", "ELAN touch screen, firmware %04x", "ELAN recovery mode, not used", "Goodix touch screen %s, version %04x", "Goodix lines not drivable, reset by firmware", "Goodix key %s release not delivered at stop", and the "recovery" state of the device report.

## 17. Questions for the maintainers

- **Q1. The wait after `SET_POWER(ON)`.** (a) Recommended: 60 ms in both cores, as Linux (whose comment records that Windows waits 1 ms and that several devices fail without a longer wait). (b) Keep 10 ms on NT and 1 ms on the 9x and DOS core.
- **Q2. `PWR_ON` after reset.** (a) Recommended: send it after the reset completes, except with `NO_WAKEUP_AFTER_RESET`, as Linux (some SIS devices need it). (b) Keep not sending it.
- **Q3. Resume.** (a) Recommended: keep the full restart on resume for every device (tested behaviour, re-sends the mode), and apply `NO_SLEEP_ON_SUSPEND` and `DELAY_WAKEUP_AFTER_RESUME`; record Linux's reason against resets (Raydium and SIS) as a field reading owed. (b) Follow Linux: `PWR_ON` only, a reset only with `RESET_ON_RESUME`.
- **Q4. Device Tree timing on ACPI.** (a) Recommended: carry the data and programs, bind no ACPI node to them without firmware evidence. (b) Apply the ELAN 300 ms post-reset wait to every 04F3 HID device.
- **Q5. EKTF3624 on ACPI.** (a) Recommended: not served until an ACPI id is evidenced. (b) Serve `ELAN0001` nodes whose replies match EKTF3624.
- **Q6. Other collections (section 11).** (a) Recommended as written there. (b) Not delivered anywhere.
- **Q7. No new setting.** (a) Recommended: quirks are the driver's choice, as record 0030's Q4. (b) An `I2cHidQuirks` override value, written by the installation files and documented.
- **Q8. Record number.** This record takes 0031; it keeps its number when it merges.
- **Q9. Release.** The roadmap puts task 8.14 in release 2, and this record follows it. (a) Recommended: keep it there. (b) Move Q1 into release 1, with its gate.

## 18. Slices

| Slice | Content | Waits on |
|---|---|---|
| Q0 | Section 13 core files with their host tests | Nothing |
| Q1 | The quirk plan and input classification in both I2C cores; the ignore list; the route choice; the device report block | Q1 to Q3 answers, P2 |
| Q6 | The DMI row and the SIPODEV descriptor overrides | P5 |
| E2 | The ELAN route in both cores | P1, P2, P6 |
| G2 | The Goodix route in both cores, with keys | P1 to P4, P6; P7 for the Bay Trail and Cherry Trail layouts |
| M2 | The mt quirks in `twmtq.c` (with record 0030 S4) and the `ptp.c` hook; the `FORCE_GET_FEATURE` read before the mode write; the GT7868Q fix in the cores | 0030 S4 |
| W2 | Wacom I2C usage mapping and pen data | 0030 S6 |
| V1 | The feature reads of section 11 | P8 on NT |
| V2 | The other collections: its own design record (section 11) | Q6 answer |
| R | The readings of 14.2 in one batch | The slices above |

Release: the roadmap lists task 8.14 under Release 2, and every slice here is release 2. Q0 adds files that no image links, so it changes nothing that release 1 ships. Gates, each a recorded reading of 14.2 before the slice's route is claimed: Q1, the reset-quirk starts, the route-choice and fallback-exclusion cases and the record 0005 rerun on 98 SE and Me; E2 and G2, their protocol models' start, report, key and suspend and resume cases; M2, the VTL command order and the class rows on the screen and pad models; V1, the diagnostic-read cases; Q6, W2 and V2, the readings their own records name.

## 19. What rdc-platform-drivers owes

- **P1. Protocol nodes in the inventories.** The NT and 9x inventories and `acpi_input_nodes` list ACPI I2C nodes whose `_HID` or `_CID` is `ELAN0001`, `GDIX1001`, `GDIX1002` or `GDX9110`, with their address, speed and GPIO resources, as a node kind of their own; on 2000 to 7 the bus makes a child per node with a hardware id of its own (the name is the platform's), which this repository's INF binds. Check: the QEMU nodes of 14.2.
- **P2. `_DSM` and identity on every node.** `Evaluate(I2C_DSM)` on NT and a `_DSM` operation of the flat 9x `target_evaluate`, and the identity query, work on every HID and protocol node before any reset, power transition or register probe, and return one of: an integer, method absent, refused or failed, or not ready, so that 6.2 can choose (the 9x inventory's cached `descreg` alone cannot tell absent from failed).
- **P3. The interrupt line as an output.** Address a GPIO by its `_CRS` index on NT and 9x; drive the interrupt line low or high and return it to input, raw (without the active-low inversion, `gpiod_direction_output_raw`), whether it is a `GpioInt` or, on Bay Trail, a `GpioIo` used as the interrupt line; set it to input on request after `_PS0` (the one-`GpioInt` layout); and take the trigger mode of the Goodix configuration for that line, or say that it cannot (8.3).
- **P4. Named methods.** Report whether a node has a method (`INTI`, `INTO`), evaluate `INTI` with no argument and `INTO` with one integer argument (`acpi_evaluate_object`, `acpi_execute_simple_method`).
- **P5. DMI strings.** The SMBIOS system vendor, product name and product version, for 4.3 and 8.4.
- **P6. Supplies.** State that on ACPI firmware a power transition of a node is one `_PS0` or one `_PS3` (or the platform's own answer) that the client issues through `Evaluate`, so that the rule of 5.2 holds: the core makes the one transition and supply steps issue nothing (7.4, 8.3).
- **P7. SoC identity.** Whether the system is Bay Trail or Cherry Trail, for 8.3.
- **P8. A transfer deadline on NT.** State the longest time a `Write`, `Read` or `WriteRead` of the NT `I2C_BUS` can take before it returns `I2C_TIMEOUT`, as the 9x bus states `I2C_XFER_TIMEOUT_MS` (section 11).
