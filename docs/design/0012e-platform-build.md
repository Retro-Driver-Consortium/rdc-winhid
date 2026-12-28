# 0012e Platform dependencies and common build contract

Record 0018 section 3.4 retired the local mixed-image builds in R5. Build descriptions for those images describe the earlier layout.

Supplement of record [0012-common-core.md](0012-common-core.md): line-by-line comparison of the two copies of platform bindings and their build wiring;
source keys below; line numbers are of the tree at the base commit.

This inventory covers production C, headers and included C fragments in
`src/core` and the shared headers in `src/include`. Paths in the first
table are relative to `src/core`. "Pinned" means
`src/platform.commit` identifies f139a250c55abbdce392c8dc21e0405e7c70c574;
references to the platform repository are to that revision.
Record 0001 section 20 governs the source layout and driver boundaries.
The DOS line currently exercises 32-bit protected-mode driver code.
The shipped core targets are flat 32-bit. The build also checks C89
source portability with one 16-bit compile and link fixture.

## Source keys

| Key | Source |
|---|---|
| `TSV` | `docs/provenance/source-files.tsv` |
| `engine/dos9x/ptp.c` | `src/core/engine/dos9x/ptp.c` |
| `engine/nt/ptp.c` | `src/core/engine/nt/ptp.c` |
| `hdrcheck.py` | `src/vxd/test/hdrcheck.py` |
| `hid/nt/hidin.c` | `src/core/hid/nt/hidin.c` |
| `hid/nt/hidparse.c` | `src/core/hid/nt/hidparse.c` |
| `hidin.c` | `src/core/hid/nt/hidin.c` |
| `hidlog.c` | `src/vxd/hidlog.c` |
| `hidtrace.h` | `src/include/hidtrace.h` |
| `hosttest.py` | `src/nt/test/hosttest.py` |
| `i2c-client.inc` | `src/core/i2chid/dos9x/i2c-client.inc` |
| `i2c.c` | `src/core/i2chid/dos9x/i2c.c` |
| `i2chid.c` | `src/core/i2chid/nt/i2chid.c` |
| `i2chid/dos9x/i2c.c` | `src/core/i2chid/dos9x/i2c.c` |
| `i2chid/nt/i2chid.c` | `src/core/i2chid/nt/i2chid.c` |
| `i2chid/nt/i2chid.h` | `src/core/i2chid/nt/i2chid.h` |
| `i2ctouch-mutants.sh` | `src/core/i2chid/dos9x/test/i2ctouch-mutants.sh` |
| `logcheck.py` | `src/vxd/test/logcheck.py` |
| `modtest.py` | `src/vxd/test/modtest.py` |
| `platdos.c` | `src/dos/platdos.c` |
| `platutil.c` | Pinned platform `src/host/nt/platutil.c` |
| `ps2.c` | `src/core/ps2/dos9x/ps2.c` |
| `ps2/dos9x/kbc.c` | `src/core/ps2/dos9x/kbc.c` |
| `ps2/dos9x/ps2.c` | `src/core/ps2/dos9x/ps2.c` |
| `ps2/dos9x/ps2tp.c` | `src/core/ps2/dos9x/ps2tp.c` |
| `ps2/nt/ps2pad.c` | `src/core/ps2/nt/ps2pad.c` |
| `ps2/tpoint.c` | `src/core/ps2/tpoint.c` |
| `ps2/tpoint.h` | `src/core/ps2/tpoint.h` |
| `rdchdiag.h` | `src/include/rdchdiag.h` |
| `smbtp.c (NT platforms)` | `src/core/smbus/nt/smbtp.c` |
| `smbtp.c (VxD PCI accessors)` | `src/core/smbus/dos9x/smbtp.c` |
| `smbtp.h` | `src/core/smbus/nt/smbtp.h` |
| `smbtpdec.c` | `src/core/smbus/nt/smbtpdec.c` |
| `smbus/dos9x/smbtp.c` | `src/core/smbus/dos9x/smbtp.c` |
| `smbus/nt/smbtp.c` | `src/core/smbus/nt/smbtp.c` |
| `smbus/nt/smbtpdec.c` | `src/core/smbus/nt/smbtpdec.c` |
| `smbus/nt/smbus.c` | `src/core/smbus/nt/smbus.c` |
| `src/common/winusb9x/core.h` | Pinned platform `src/common/winusb9x/core.h` |
| `src/common/winusb9x/pci.c` | Pinned platform `src/common/winusb9x/pci.c` |
| `src/common/winusb9x/winlib.c` | Pinned platform `src/common/winusb9x/winlib.c` |
| `src/host/nt/i2cif.c` | Pinned platform `src/host/nt/i2cif.c` |
| `src/host/nt/ntos.c` | Pinned platform `src/host/nt/ntos.c` |
| `src/host/nt/platutil.c` | Pinned platform `src/host/nt/platutil.c` |
| `src/i2c/i2chid/i2cif.h` | Pinned platform `src/i2c/i2chid/i2cif.h` |
| `src/i2c/i2chidnt/i2cbus.h` | Pinned platform `src/i2c/i2chidnt/i2cbus.h` |
| `stage.py (NT staging)` | `src/nt/test/stage.py` |
| `stage.py (VxD staging)` | `src/vxd/test/stage.py` |
| `statecheck.py` | `src/vxd/test/statecheck.py` |
| `test.cmd (VxD staging)` | `src/vxd/test/test.cmd` |
| `touch.h` | `src/include/touch.h` |
| `touch/core/twcore.h` | `src/core/touch/core/twcore.h` |
| `touch/core/twgest.c` | `src/core/touch/core/twgest.c` |
| `touch/core/twproto.h` | `src/core/touch/core/twproto.h` |
| `touch/host/touchhost.c` | `src/core/touch/host/touchhost.c` |
| `touch/test/host/build.sh` | `src/core/touch/test/host/build.sh` |
| `tt4model-mutants.sh` | `src/core/touch/test/host/tt4model-mutants.sh` |
| `ttouchhost-mutants.sh` | `src/core/touch/test/host/ttouchhost-mutants.sh` |
| `twcfg.c` | `src/core/touch/core/twcfg.c` |
| `twcore.h` | `src/core/touch/core/twcore.h` |
| `usbos.h` | Pinned platform `src/host/nt/usbos.h` |
| `vxddiag.c` | `src/vxd/vxddiag.c` |

## E.1 Current primitive inventory and ownership

| ID | Sites and primitive | Definition and recommended boundary |
|---|---|---|
| D-X-01 | `engine/dos9x/ptp.c:156-361,388-426,502-568,617-655`: zero/copy, clock, interrupt save/restore, relative pointer default and alternate sink, tuple logging. The clock can be report-derived before timers run on host time. `engine/nt/ptp.c:64-125,196-207,290-303,719-730,787-792`: settings, memory, lock, clock, text logging via UsbLog, decoded fields, pointer/context and pinch callbacks. | PLATFORM NEED, HOOK `wh_now_ms` and output sinks. Initialization should receive validated settings, reporting/ticking can receive a sampled clock. Normalize wrap semantics and preserve device-clock selection. Scope locking to the adapter's state and queue, including the DOS/9x timer path and NT one-time settings publication. Keep Ctrl-route selection and cleanup on the host side. |
| D-X-02 | `ps2/dos9x/kbc.c:39-159,176-231`: direct byte reads/writes, microsecond waits, atomic sample of status/data, bounded flush, optional stray/key sink, controller evidence and fixed logging. `ps2/dos9x/ps2.c:53-81,284-356,575-601,668-728,802-807,876-935`: IRQ12, physical EOI, VM timeouts/priority events, VTD periods, interrupt masking, INT 15h, owner/port coexistence and device recovery. | PLATFORM NEED, HOOK `wh_ps2_send/read` and keep 8042 arbitration and scheduling in adapters. Port primitives are pinned `src/common/winusb9x/core.h:24-41` (Watcom IN/OUT and flags). VMM/VPICD/VTD calls use pinned `src/host/9x/vxd/vxd.h`, local `src/vxd/vxdent.asm` thunks and platform service definitions; `src/vxd/build.cmd:53` redirects two schedule calls to local wrappers. DOS 8042/IRQ and polling are `src/dos/platdos.c:234,332-433,583-599`; DOS does not compile VxD ps2.c. NT legacy owns `src/nt/ps2/ntps2.c`; WDM PS/2 filter uses i8042prt's mouse hooks in `src/nt/wdm/wdmps2.c`. |
| D-X-03 | `ps2/dos9x/ps2tp.c:63-128,183-193,288-293,347-354,551-560,643,795-867,958-960,1025`: ps2io cmd/read, time/delay/IRQ, string/memory, existing PTP and pointer sinks, probe/query/refusal/report evidence. `ps2/nt/ps2pad.c:39-61,124-144,222-231,307,806,1248-1262,1507-1513`: PS2_PAD_IO Send/Read, output, engine, formatting, time, memory. `ps2/tpoint.c:39-42,166` uses the same NT-shaped callbacks and UsbFormat; declarations in `ps2/tpoint.h:105-131`. NT SMBus companion identification also consumes PS/2 Send/Read and handover callbacks (`smbus/nt/smbtp.c:1195-1218,1681`, `smbtpdec.c:19-35`). | PLATFORM NEED, HOOK `wh_ps2_send/read`, diagnostic events and pointer delivery. Preserve command result, timeout, and current ownership across probe and handback. The VxD aux-state machine and DOS/NT controller implementation stay with their hosts. `src/include/ps2reg.h:51,120,138` has ambient strlen/strncmp/memcpy dependencies inside reusable helpers. |
| D-X-04 | `smbus/dos9x/smbtp.c:93-121,131-286,334-351,485-587,635,705-762,786-807`: PCI fill/config read/enable/write, authorization, byte registers, delay/clock, memory/string, PTP, release of aux buttons, logs and report/query evidence. `smbus/nt/smbus.c:117-172,207-240,307-413,469-541,612,709`: resource claim callback, window byte I/O including volatile MMIO, PCI and FCH indirect PM windows, PM enter/leave, map/unmap, allocator, sleep/stall, time, formatting/log. | PLATFORM NEED, HOOK `wh_smb_read8/write8` on an already authorized window and, where required, a PM gate on that window. The adapter manages PCI discovery/programming, policy, its mappings and access, and hands claims back to the platform claim owner. Claim release and retained exclusion stay with that owner even when both run in the same image. DOS release has no SMBus pad. VxD `plat_smbus_allowed` at `src/vxd/platvxd.c:119` delegates to PnP authorization at `src/vxd/pnp.c:410` on 9x. Legacy NT installs Claim with `src/nt/platsmb.c:86`; WDM windows/ownership come from `src/nt/wdm/wdmsmb.c` through `smbtp.h:28-51`. |
| D-X-05 | `smbus/nt/smbtp.c:160-216,273,332-415,492-543,581-602,699-830,947-1050,1097-1167,1273-1298,1374-1547,1615-1760`: registry policy, memory/format/log, ACPI lookup, WDM PnP IDs and pointer/pinch sinks, hosted pad allocation, synchronous and split SMBus transactions, worker time/sleep/stall, PS/2 ownership and host lifetime. `smbtpdec.c:19-35,186-240,413`: PS/2 callbacks, zero, explicit endian reads. | PLATFORM NEED, HOOK validated settings, firmware identity and ownership in the host, `wh_smb_block` and related transactions between pad protocol and controller. Use local core endian and memory helpers. NT legacy AcpiInit/AcpiTable use pinned `src/common/winusbnt/acpi.c` linked by `src/nt/build.py:104`; WDM uses collected device/PnP IDs rather than this ACPI scan. |
| D-X-06 | `i2chid/dos9x/i2c.c:115-183,225-287,313-371,423-487,507-590,665-752,789-875,889-1245`: owner xfer and GPIO, IRQ serialization, host ms/delay, configuration, allocator/memory/strings, pointer/keyboard sinks, old controller/ACPI/PCI calls and stop/suspend/pump. `i2c-client.inc:68-170,190-304,330-439,535-765,786-975`: inventory/refcounts/registration, lifecycle/retry, same buffers/clock/IRQ and refusal/evidence. | PLATFORM NEED, HOOK the target/bus operations in E.4. In the legacy branch direct `acpi_hid_i2c`, `acpi_hid_i2c_owner`, `i2c_bus_get/pci/mode/owner/revoke/off/off_one`, `i2c_pci_class`, `i2c_resolve`, `i2c_xfer/poll` and `i2cif_*` are pinned platform services, even when linked into one legacy image. Keep that compatibility adapter out of the common protocol. In PKG_HID, use only the external table and local reporting/diagnostic services. |
| D-X-07 | `i2chid/nt/i2chid.c:72-189,202-275,312-361,373-425,463-551,591-678,699-748,792-952`: I2C_BUS operations, clock/sleep, memory/format/log, OS configuration, HID/engine lifetime, optional WDM mouse/key/pinch output. `i2chid/nt/i2chid.h:10-38` also exposes NT input event types and WDM vs legacy entry points. | PLATFORM NEED, HOOK the E.4 target operations and a sink context. Keep kernel API types, class child lifetime, status mappings and WDM power/state work in NT adapters. |
| D-X-08 | `hid/nt/hidparse.c:95-96,210`: zero and parser callback. `hid/nt/hidin.c:134-142,216-295,342-415,635-714,787-859,893-1040,1068-1140`: emit key/pointer, timestamps, locks, allocator, configuration, LED callback, worker wake, touch lifetime, log, WDM callback/fallback, kernel export/version lookup. The equivalent DOS/9x simple mouse parser is outside core at `src/dos/core/hidmouse.c`; also used by the VxD. | PLATFORM NEED, HOOK `wh_emit_pointer/key` and deferred `wh_request_work`. Keep class callbacks, queue ownership, synthetic Ctrl and worker LED delivery distinct from parsing. `NtKernelExport` is pinned `src/host/nt/ntos.c`; the OS-version decision at `hidin.c:945-977` belongs in the NT adapter. |
| D-X-09 | `touch/core/twgest.c:48-71,159-174,745`: caller time, log and event callbacks; `twcfg.c:235-286` provides integer-only formatting with stdarg. `touch/host/touchhost.c:19-43,81-128,152-177,230-235`: serialized event sink, keyboard scan mapping, host-supplied time and config reader plus explicit found flag. `twhid.c`, `twser.c` and `descbuild.c` parse/encode memory data; serial byte reception and USB IOCTL/URB plumbing belong to adapters. | PLATFORM NEED, HOOK event delivery/configuration at attach. `src/vxd/platvxd.c:1928` supplies registry values; `hidin.c:960-1038` bridges NT settings; `src/wdm/rdctouch.c:115-193,284-359,384-466,852-995,1077-1082` supplies registry reads, queued HID input reports, timing, synchronization and nonpaged memory. RDCTOUCH uses its own engine/descriptor path, not NT's I2C class callbacks. |
| D-X-10 | `diag/rdchdiag.c` and `src/include/rdchdiag.h:369-450`: caller-owned byte buffers, explicit byte encoding, optional log-copy callback; evidence, refusal, log and snapshot storage. `src/include/hidtrace.h:5-14` selects HID_LOG or legacy kprintf/DBG/DBG2; the `i2c.c:817` kprintf is on the legacy side. | PLATFORM NEED, HOOK fixed-arity typed diagnostics. `src/vxd/hidlog.h` gates and formats tuples, `hidlog.c:27-151` captures/stages and can drain to serial, and `vxddiag.c:469-1109` records or publishes probe, controller/query/report, I2C refusal/lifecycle and aux evidence. DOS legacy sink is `plat_putc` in `src/dos/platdos.c:86`; VxD equivalent `src/vxd/platvxd.c:229`. NT code currently calls UsbLog; pinned `src/host/nt/platutil.c:211-239` formats and emits using the host's logging implementation. Core diagnostics serialization itself can remain pure. |

Shared implementations and constraints:

- DOS/VxD time and delay are `src/dos/platdos.c:99-121` (calibrated TSC, with a BIOS-tick-derived time base at platdos.c:697) and
  `src/vxd/platvxd.c:279-310` (VMM time with calibrated TSC and port 80h delay fallback).
  Pinned `src/common/winusb9x/winlib.c:7-85,193,267,388-399` supplies
  memory/string helpers, ksnprintf, mdelay and zeroed pool allocation.
  Some libc-spelled calls can also resolve through compiler/library support;
  verify actual object and map symbols. Keep pure string/byte operations in
  common C using explicit buffer lengths. The pool, port I/O, privilege and
  interrupts remain platform work.
- NT/NT-WDM pinned `src/host/nt/ntos.c:95,270-330,389-429,471-525,564,692,763`
  owns OsGetConfig, alloc/free, stall/time/sleep, PCI, port/MMIO/map, spin
  lock/IRQL, dynamic exports and worker wake. `usbos.h:66-100` selects
  inline volatile MMIO or out-of-line accessors. Pinned `platutil.c:38-72`
  supplies UsbMemCpy/Set/Cmp. `src/nt/rdchset.c:120-155` owns typed settings
  reads and defaults. Keep string names and registry paths in settings
  adapters. DOS/VxD opts from `src/dos/core/hostopt.c` and the shared control
  block (i2c.c:813,966,1092; ps2.c:16-20,109,711) are host policy inputs.
- DOS pointer delivery uses `src/dos/platdos.c:540-580`, key delivery
  `:234-269`; VxD uses `src/vxd/platvxd.c:352-390,468-513` and
  `src/vxd/pnpin.c`. NT legacy uses `src/nt/ntinput.c:548-573,1228,1356-1379`,
  and `src/nt/rdchentry.c:43-52` bridges pinch to the agent. NT-WDM uses
  local WdmHidKeyboard/Mouse/Pinch/PinchWheel and WdmSmbMouse/Pinch/PinchWheel
  in `src/nt/wdm/{wdmhidi,wdmsmb}.c`, with per-device output contexts.
  Preserve button state and relative/absolute distinction, signed wheel/pan,
  E0/E1 and make/break semantics, and return delivery acceptance where the
  pinch release path depends on it.
- `src/include/hidi2c.h:5-15` leaks the pinned 9x table type.
  `hidtrace.h:5-14` leaks VxD logging. `touch.h:28-33` re-exports the
  TOUCHWIN core types and callback. `rdchdiag.h:5-16` chooses the 32-bit
  type using limits.h. `rdchctl.h`, `rdchset.h`, `hidid.h` and
  `hidid.inc` provide control/settings constants and IDs, with their ABI
  consumers outside core. `hidi2c.h` should become a VxD private header
  or an adapter-only header. Keep those public control and settings values
  stable. `ps2reg.h` needs explicit portable byte helpers declared before use.
- Data model is a dependency. Pinned 9x `core.h` supplies u8/u16/u32 and
  compiler pragmas, NT headers supply UCHAR/USHORT/ULONG/LONG/BOOLEAN and
  IRQL; `touch/core/twcore.h:16-21` currently uses long for 32-bit data,
  which is 64-bit on LP64 hosts. `touch/core/twproto.h:35-90` explicitly
  packs its structures at 2; DOS/VxD compilation uses -zp4 for its own
  ABI. Preserve external structure offsets using size/offsetof checks in
  adapter builds. Decode/encode bus words as bytes; no unaligned typed
  loads or C structure overlay of wire data.

Adapter regression anchors:

- `ps2/dos9x/kbc.c:39-134,145-231` uses ports 64h/60h, polls IBF
  with 2 us stalls and read loops with 50 us stalls. Setup sends ADh,
  flushes, reads the command byte via 20h and 30 ms wait, writes it via
  60h and enables AUX via A8h. PKG_HID additionally drains potential
  preceding key bytes with 3 ms gaps and rejects reserved bits 88h
  in the apparent command byte. AUX commands use D4h followed by the
  command, expect FAh, and retry FEh up to three total attempts
  (30 ms per read). Restore uses 60h, retries once on failure, sends
  AEh and restores queued keys. Preserve routing of non-AUX data;
  only the controller status or an AUX response may enter diagnostics.
- `smbus/dos9x/smbtp.c:131-246` distinguishes pre-start busy, timeout,
  status errors and byte/block transfers. The waits use 10 us stalls,
  with 5 ms busy and 30 ms transaction time bounds, plus poll caps
  where applicable. Timeout kill writes 02h to HSTCNT, stalls 100 us
  and writes 00h. The block path enables E32B, clears PEC, loads
  address/command/count/data in order, resets the FIFO index by
  reading HSTCNT and clears E32B on exit. Capture ordered writes and
  cleanup in adapter fixtures, including NT FCH's PM window lifetime.
- The common I2C buffer seam takes little-endian register bytes in
  order. Reset command is [cmd_lo cmd_hi 00 01]; a zero length
  completes an outstanding reset only under the current gating
  rules, with a 1000 ms expiry on both lines. Feature SET_REPORT is
  [cmd_lo cmd_hi 30h|id_nibble 03h [extended_id] data_lo data_hi
  len_lo len_hi payload], where id_nibble is min(id,15), the optional
  extended ID is present for id >= 15, and length counts its own two
  bytes. The DOS/9x helper inserts the payload ID, whereas the NT
  SetFeature caller supplies it in the report for numbered reports.
  NT checks its 80-byte command buffer and missing DataReg; the
  DOS/9x helper uses a 64-byte array and bounds its copying loop
  after computing size. The shared interface should reject a
  non-fitting request before any write. See `i2chid/dos9x/i2c.c:29-32,
  188-243,611-634` and `i2chid/nt/i2chid.c:14-16,74-149,193-239`.

## E.2 Proposed headers and execution contract

D-X-11 (PLATFORM NEED, HOOK). Use one C89 header set and the
[0012f hook catalogue](0012f-hooks.md) for the declarations, results,
directions and execution contexts. All shipped and planned images run
core code in flat 32-bit mode. DOS32 is the protected-mode .MOD target
and DOS input requires a 386 or later. The real-mode loader and event
ring belong to the DOS adapter. Use ordinary C pointers in the core
headers and the platform toolchain's normal calling convention. One
wcc -ml compile and link check exercises source portability; E.5
defines its scope.

```c
/* src/include/wh_types.h */
#include <limits.h>
#if CHAR_BIT != 8 || UCHAR_MAX != 255U || SCHAR_MIN != (-127 - 1) || SCHAR_MAX != 127
#error Unsupported byte width
#endif
#if USHRT_MAX != 65535U || SHRT_MIN != (-32767 - 1) || SHRT_MAX != 32767
#error Unsupported short width
#endif
typedef unsigned char wh_u8;
typedef signed char wh_s8;
typedef unsigned short wh_u16;
typedef signed short wh_s16;
#if ULONG_MAX == 4294967295UL && LONG_MAX == 2147483647L && LONG_MIN == (-2147483647L - 1)
typedef unsigned long wh_u32;
typedef signed long wh_s32;
#elif UINT_MAX == 4294967295UL && INT_MAX == 2147483647L && INT_MIN == (-2147483647L - 1)
typedef unsigned int wh_u32;
typedef signed int wh_s32;
#else
#error No 32-bit integer type
#endif
typedef char wh_assert_byte[(sizeof(wh_u8) == 1 && sizeof(wh_s8) == 1) ? 1 : -1];
typedef char wh_assert_short[(sizeof(wh_u16) == 2 && sizeof(wh_s16) == 2) ? 1 : -1];
typedef char wh_assert_long[(sizeof(wh_u32) == 4 && sizeof(wh_s32) == 4) ? 1 : -1];
```

- Use direct link-time logical hook names and thin adapters for native
  intrinsics and provider table calls. Keep explicit instance and sink
  cookies for independent routes. The owner serializes entry, output
  and teardown per instance. Each subject instance has its own deadline
  slot. The adapter can multiplex those deadlines on a native timer.
- Prefix every externally linked core definition, including data
  tables, with wh_. Keep implementation-only functions and data static.
  Check each shipping image's link map against the core object list
  and reject unprefixed core definitions or duplicate core symbol
  providers. Normalize only documented compiler decoration. Include
  core definitions from linked archives and check input object symbol
  tables alongside the map for duplicates that the linker could hide
  through archive selection or folding. Identify each definition by
  its supplying object or archive member. Leave adapter entry points,
  compiler helper imports and versioned platform exports under their
  own existing link and import checks.
- Keep NT core code and reachable data nonpaged and VxD core code
  locked in _LTEXT. Allocate at attach; serialize per instance and
  drain before freeing. No sleeping under an IRQ mask or spin lock.
  On the NT PS/2 filter path pass a DIRQL-safe sampled time into the
  core. Keep OsTimeMs, timer and worker requests at permitted lower
  IRQL. See 0012f for the entry and caller restrictions.
- Fixed-arity diagnostic event IDs carry audited fields. Keyboard
  events stay out of generic payloads. Format at the adapter or client
  edge. An optional aux-only evidence path requires positive AUX
  classification before any captured byte crosses that seam.

D-X-12 (FIX-IN-ONE, FIX-BOTH extend keyboard log checks). The current
`scripts/check_log_keys.py:13-49,65-99,139-212` explicitly names strict
keyboard files and requires them to exist; other non-test .c/.h files
under src are automatically scanned, with optional pinned .c entries
from platform-files.txt. It tokenizes, checks full allowlisted argument
expressions and literal formats on strict paths, and uses identifier
patterns on other paths. It recognizes HID_LOG tuples and several direct
sinks, formatters and file writes. It skips .inc, and identifier matching
alone cannot track renamed/aliased data. Update the explicit entries
for HID/I2C/engine moves, include production .inc (and inspect adapter
macros and included/expanded calls), and require strict rules for
keyboard-capable files by default. Add wh_diag as a checked sink with
per-event schema, no bare references/sink casts, and only audited
expressions reaching metadata fields.

`src/vxd/test/logcheck.py:31-49,54-116` inspects OMF EXTDEFs from
the link response (only winlib.obj exempt from the kprintf check)
and separately checks keyboard source regions with literal-only
messages plus exact controller-evidence exceptions. Update its kbc.c
path and legitimate function/argument anchors when the 8042 adapter
moves. Keep the object test in `src/vxd/build.cmd:76-77`, add the
merged object set and scan both normal and legacy adapters, including
mixed HID I2C and any common include. Extend negative fixtures with
raw byte, renamed alias, report slice, modifier state, .inc, macro
wrapper and indirect sink cases. Retain positive fixtures for fixed
messages and legal metadata. Do not pass raw HID input to formatted
diagnostics during setup failure, IRQ recovery or dry-run probing.

## E.3 Build and check references

| ID | Build or check | Current path dependencies and change |
|---|---|---|
| D-X-13 | `src/dos/build.cmd:33-45,63-101,110-185,191-194` | CORE points at src/dos/core, ENGINE/I2C/SMBUS/PS2TP at their dos9x roots, TOUCH at touch. wcc386 builds the DOS flat PLATCORE.BIN at 80004000h with linked pinned winlib/pci/acpi, i2cif/dwi2c/gpio, evring/modload, DOS host and tests its link map. DOS has kbc/ps2tp and checks no smbtp symbols. This script also builds legacy VxD variants, names i2c.c twice (plain and WIN9X i2c9x), and links different object lists. Update DOS, legacy VxD compile and response-file lists together, including include paths and output cleanup. |
| D-X-14 | `src/vxd/build.cmd:26-61,73-89` | RDCHID build uses wcc386 -mf -zp4 -DWIN9X -DPKG_HID and NASM, pinned winlib and staged PCI accessors, dos9x ptp, smbtp, kbc, ps2tp, ps2 and explicit i2chid/dos9x/i2c.c, touch/host and touch/core, diag/rdchdiag.c, plus DOS core glue and local coexist/log/diag/PnP. Change input lists, includes, ps2 schedule redirects and link/object audits together. clib3r.lib is the existing compiler-helper library; preserve current link checks and verify newly emitted helpers. |
| D-X-15 | `src/dos/build-win.cmd:26-46,76-122`, `src/vxd/build-win.cmd:13-32` | DOS/Windows client and installer pieces (NASM and 16-bit wcc for WinWheel/installer) and VxD Windows helper build. Shared include/pin use, no per-platform core compilation in these scripts today. Update these only for moved public headers/ABI consumers; do not count their wcc use as engine proof. `src/dos/check-movecheck.cmd` and `cleanup-build.py` depend on legacy output names. |
| D-X-16 | `src/nt/build.py:74-154,175-188,208-226,265-272,326-339` | src/nt/build.cmd wraps this MSVC 6/NT4 DDK build; image source lists contain core/hid/nt, core/ps2/nt, core/smbus/nt, core/i2chid/nt and touch host/core. ptp.c is requested by pinned historical name common/winusbnt/ptp.c and resolved to local engine/nt. Include roots give engine/nt, ps2/nt, smbus/nt and i2chid/nt explicitly. Per-image module ownership, symbol lists, pinned source resolution, link libraries and import allowlists must follow the new objects. `src/nt/platform_paths.py:24-36,49-54,111-120` follows both path-map stages and validates whether an input is local or pinned. |
| D-X-17 | `src/nt/build_wdm.py:17-57` and `src/wdm/build.py:18-27,77-104` | NT-WDM reuses the NT compiler/source resolution logic with WDK and image-specific flags/import libraries. Explicit NT HID, PS2, SMBus and I2C rows plus historical ptp alias and reused TOUCH_SOURCES must migrate. RDCTOUCH's separate WDM build compiles only touch/core twhid, twgest, twcfg, descbuild with rdctouch.c. Update that CORE root only if these files are relocated, and preserve its map/import checks. |
| D-X-18 | `src/vxd/test/{test.cmd:17-32,60-137,stage.py:40-103,layout.txt,modtest.py:260-268,351-366,statecheck.py:48,logcheck.py:106-116,hdrcheck.py:32,198-228}` | Update all dos9x input variables and staged mappings/hashes (and any new mapping for i2c-client.inc), tests that compile from the staged core names, header snapshot and state/log source anchors. `src/vxd/test/build.sh` is a separate GCC coexistence test with pinned headers and no per-platform core source path. |
| D-X-19 | `src/nt/test/{stage.py:15-18,layout.txt,hosttest.py:48-84,803-806,911,1086-1089,1164-1165,1274,1399-1405,2462-2472}` | Update stage map/hashes, tests and mutants keyed by old git paths, include paths and stage aliases. Explicit paths include NT PTP/HID/I2C logging, settings/pinch, ALPS/TrackPoint, touch host/model and WDM lifecycle. `src/core/ps2/nt/test/talpsmodel.c:11` includes the DOS/9x ALPS model directly. |
| D-X-20 | `src/core/ps2/dos9x/test/ps2test.c:30-34`, `src/core/smbus/dos9x/test/smbtest.c:164-165`, `src/core/i2chid/dos9x/test/i2ctest.c:108-109,238-242` | Direct includes of implementation or staged core aliases plus I2C_TEST_SOURCE. Update both in-place and staged paths; retain static-function white-box tests explicitly if needed. `i2ctouch-mutants.sh:14-23` names the DOS/9x engine and staged sources. `src/core/diag/test/build.sh:31,61-69` has DOS/9x SMBus and PS/2 include dirs for the native object builds. |
| D-X-21 | `src/core/touch/test/host/build.sh:15-76`, `ttouchhost-mutants.sh:24`, `tt4model-mutants.sh:25-26` in that test folder, `src/include/touch.h:28` | tparity specifically names both engine paths and the host shim; build/mutants and public header reference touch/core and touch/host. Keep existing paths if those single-copy touch files stay put. Include the test judges with direct core references when affected, for example `tests/guests/rdchid-readings/test_judge.py:3533` names diag/rdchdiag.c. |
| D-X-22 | `scripts/check_settings.py:225-243`, `scripts/check_log_keys.py:13-49,192-212`, `scripts/check_names.py`, `scripts/check-platform-pin.ps1` | Settings hard-codes hid/nt/hidin.c, smbus/nt/smbtp.c and touch/host/touchhost.c, and globs core/*/nt. Point specialized checks at the new policy readers and scan all production common directories, including C fragments, without losing installer verification. Keyboard changes in E.2. Names checks installer names, and the pin script reads the manifest and pin, not hard-coded subject paths. AGENTS.md names scripts/build-all.cmd and other checks as policy. This tree has no scripts/build-all.cmd; concrete current wrappers/checks are the ones listed here. |

## E.4 Pinned platform seam

D-X-23 (PLATFORM NEED, HOOK target operations). Keep the external
interfaces versioned and intact. The wh_* names in 0012f are logical
winhid hook names. Use platform record 0007 sections 10.2 and 10.5
at design-record revision `053f307`. Keep `src/platform.commit` at its
current pin until step 1b delivers and verifies the relevant headers.
Behind wh_i2c_* use include/plat_i2c_bus.h
(PLAT_I2C_BUS). PLAT_I2C_BUS_NT_V1 aliases native NT I2C_BUS v1 and
is never cast to the logical table. Behind wh_smb_* use PCI
configuration read/write and claim-checked SMBus window accessors
in include/plat_smb_bus.h. The platform owns include/plat_types.h and
its hook header include/plat_ops.h. Winhid keeps wh_types.h and
wh_transport.h. The type header sets stay independent, and the adapter
converts scalars, records and results at the binding.

The existing interfaces below describe the baseline before step 1b. Section
10.2 of platform record 0007 covers I2C_IF v1 on DOS and VxD, and
section 10.5 keeps Version at 1 and uses the size-advertised I2C_IF
v2 suffix for the added target operations. On DOS/9x the platform
logical table computes the result and no-byte-issued flag from the
native code and the provider's revocation state. Winhid passes the
flag through. At the pinned client boundary both native -2 and -3
give logical NOT_READY (-23) with the flag set. Identified revocation
also gives NOT_READY, with the flag cleared after a command was issued
and set when no byte was issued. Ordinary -1 gives ERR (-21). The
logical table has no BUSY result.
The flag establishes byte-issue certainty for retrying the current
request. Check readiness separately and reacquire the target on loss
before any retry. Retry only when the flag is set or device-specific
recovery establishes replay safety. If progress is unknown, discard
partial output and recover device state or surface failure.
Preserve explicit unsupported operations. See also winhid record 0001
section 9.3 and platform record 0006 section 2.2. The platform layout
move changes pinned paths, including src/i2c/i2chid/i2cif.h to
include/i2c/9x/i2cif.h. After verifying the step 1b delivery
(platform record 0007 section 12), update the pin and manifest before
switching S3/S4 consumers to the new headers. Record the pinned I2C
client binding contract in the manifest (platform record 0007 section
10.5). Require logical NOT_READY (-23) with the no-byte-issued flag
set for each of native -2 and -3, and logical NOT_READY with the flag
cleared for revocation after a command was issued.

- Legacy NT `src/nt/img_hidi.c:11-29,67-77` acquires a file-backed
  I2C_BUS v1 via pinned `src/host/nt/i2cif.c:10-19,55-95`.
  NtI2cOpen opens the platform device and gets and validates its table;
  NtI2cClose drops the reference and file. NT-WDM
  `src/nt/wdm/wdmhidi.c:20-74,188-209` gets a candidate/controller and
  I2C_BUS in the WDM interface query, checks version/size and retains
  the interface until teardown. V1 is pinned
  `src/i2c/i2chidnt/i2cbus.h:10-81`. Reference/Release are interface
  lifetime. Inventory produces controller/candidate counts and fallback
  permission; Open resolves the selected pair or authorized fallback
  address into I2C_TARGET plus target info; Close ends that lifetime.
  Write/Read/WriteRead are the byte seam for zero-write, zero-read or
  combined requests, with Fast on read/combined. Evaluate and Gpio
  cover firmware power/init and interrupt/reset operations. Poll with
  START/COLLECT/DRAIN and State must preserve pending/idle/deferred
  and revocation distinctions. Attached publishes a successful target.
- Exact NT clients: `i2chid.c:74-189` sends descriptor/register
  commands, feature GET/SET and LEDs; `:202-234` reset wait uses
  interrupt level and two-byte read; `:373-425` drives reset assert,
  release, HAS_RESET and _INI/_PS0/_PS3; `:475-551` attaches,
  opens/closes and inventories; `:699-748,799-891,949-952` checks
  state, starts/collects/drains and powers down. Move the packet
  computation and protocol state above this boundary; keep firmware
  enumeration and power ordering on the target adapter side or present
  them via explicit capabilities and status. No BIOS/AML parser in core.
- RDCHID on 9x: `src/vxd/platvxd.c:2490-2555` looks up the platform
  VxD services, checks capabilities and table size/version/required
  entries and takes the interface through PLAT_GET_BUS_INTERFACE.
  Pinned `src/i2c/i2chid/i2cif.h:6-49` defines i2c_bus_if v1:
  owner/image addref/release, inventory with total and completeness,
  open_bus(path or BDF), xfer(handle,address,w,wn,r,rn), gpio_get/set,
  register/unregister_client. The table has no Evaluate, per-target
  Close, Fast selector or NT Poll triad. The client consumes gpio_get;
  gpio_set is validated as an interface entry and is not a direct
  HID call. Inventory carries firmware descriptors, owner scope and
  resolved descriptor/interrupt metadata. The owner and image refs
  protect the table and handles. Attach/detach/suspend/resume/shutdown
  are notifications, not transfer calls.
- Exact 9x clients: `i2c-client.inc:190-223,581-646,690-732,786-927`
  consumes that table, validates owner mapping and balances refs. At
  `i2c.c:120-156`, owner xfer checks the published handle/state around
  the transfer; `:362-373` samples GPIO, and `:1150-1217` services
  reports and retries. `i2c.c:810-875,916-1140,1229-1245` is the
  legacy direct-linked ACPI/controller path. Its symbols come from
  pinned 9x acpi.c, dwi2c.c, gpio.c and i2cif.c according to the
  legacy build lists. Do not infer that RDCHID links those controller
  objects from their presence in the manifest.
- DOS A-prime in record 0001 sections 7.5, 9.3 and 23 uses a 32-bit
  winhid .MOD within the platform loader's protected-mode core. The
  same-core bus calls belong above that core's controller service.
  Cross-loader output is a one-way event ring (not a far-call ABI).
  In this tree `src/dos/winstor.asm:1918-1925,1965-1997,2108-2189`
  and `src/dos/core/corent.c:55,128,165,186-229` show module-loader
  and event-ring infrastructure, and `src/dos/build.cmd:65-98` shows
  direct-linked legacy I2C; it does not build a separate production
  HID .MOD. Keep the intended module adapter and legacy build
  distinct. The manifest includes pinned winmod.h/inc, modload and
  evring, winring.h, their tests and the service/capability IDs; give
  the future module the same wh_transport surface without embedding
  a controller. The real-mode loader uses the event ring boundary.
- Common client seam: consume one normalized candidate after the host
  claims/validates the controller. The NT adapter uses Inventory/Open
  then the target. The current 9x v1 transfer path passes
  owner+path/handle+address and its inventory metadata. The DOS
  same-core adapter resolves the same metadata through its local
  services. For S4, the DOS/9x I2C_IF v2 suffix provides provider-owned
  target open and close and target-bound Write, Read and WriteRead. All
  three use the address, speed, grant and generation the provider
  captured at open. The common target state machine
  owns descriptor reads, HID reset/power wire commands, feature and LED
  transactions, input lengths, retry deadlines and report delivery to
  parsing. START/COLLECT/DRAIN can map to completion of a synchronous
  read only where that adapter can preserve the contract, including
  quiesce and no poll re-entry. Avoid a second bus inventory API
  inside protocol code; the host supplies candidate records one at a
  time, keeping bus-controller claim, unregister/refcount and close
  on its side. Prove short/partial I/O, stale handle, suspend during
  setup and removal during pending work on each adapter. Reuse the
  caller's Poll START buffer immediately after return for inline OK
  and PENDING. Verify inline bytes before reuse, and collect a pending
  read into a separate buffer. Check that pending work and removal
  leave the reused buffer alone, including when the adapter uses
  private staging. Assert logical NOT_READY (-23) with the no-byte-issued
  flag set for each of native DOS/9x NOT_READY (-2) and BUSY (-3), and
  cleared for revocation after a command was issued.
- Gate the first extension-dependent build under task 8.34 using
  platform record 0007 section 10.5. Test Write, Read and WriteRead at
  distinct target speeds, after target retirement and under a
  target-open reservation where required. Run the Evaluate cases
  through the pinned client and assert the results at its boundary
  for raw targets, absent methods, ordinary evaluation failure,
  unsupported methods, policy refusal and successful execution.
  Assert native optional-power success for eligible raw targets and
  absent or ordinarily failed methods, native _STA NO_TARGET for
  absence or ordinary failure, logical UNSUPPORTED for unavailable
  methods and logical DENIED for policy refusal. On live WDM raw and
  AML-backed targets, assert native v1 _INI NO_TARGET and logical _INI
  DENIED through their respective bindings, with zero AML execution
  for both projections on both target types.

D-X-24 (PLATFORM NEED, HOOK authorized SMBus windows). On VxD the
exact pinned PCI accessors used by `smbtp.c:103-118` are pci_fill,
pci_rd32, pci_rd8, pci_enable and pci_wr8 plus PCI_BDF from the PCI
header. Pinned `src/common/winusb9x/pci.c:9-65,841` implements the
accessors. `src/vxd/pci-accessors.py:13-30` stages those sections,
checks pinned log shapes and strips BAR relocation. The legacy
combined build links the full pinned pci.c. On NT the accessors are
OsPciRead/Write in pinned `src/host/nt/ntos.c:389-429`, called at
`smbus/nt/smbus.c:351-396` and `smbtp.c:1162`. The legacy claim
callback and WDM assigned-window/PM paths precede port/MMIO access.
Keep FCH PM register lock/ownership separate from the common bus
transactions. No SMBus pad build on DOS. Pin/manifest also list
framework headers/objects, ACPI/GPIO implementations and tests for
the legacy builds and platform fixtures; being listed is not the
same as being a run-time client call. Use pin changes for changes
to shared upstream APIs, with a design decision first.

## E.5 Shared fixture matrix and compiler checks

D-X-25 (DRIFT, FIX-BOTH one fixture runner). The current runners use
different compilation and staging paths. Preserve their fixture
coverage while establishing a single protocol replay interface.

| Area | Existing fixtures and mutants | Cases to add before consolidation |
|---|---|---|
| Engine/HID | Watcom flat tests from `src/vxd/test/test.cmd` (mouse parser and host/options) and 9x ps2test/smbtest/i2ctest combinations, with mocked tp.h; `src/nt/test/hosttest.py:62-84` builds tptp and tptp_wdm, thidin and thidin_wdm, including NT arithmetic and HID delivery mutants. GCC tparity uses both engines in `touch/test/host/build.sh:32-35`. | One replay of identical contacts and HID descriptors/reports against all adapters, including drag-lock/pinch routing, rejected Ctrl release, raw-to-absolute axis limits, bidirectional wheel/pan and mass storage of no key data in diagnostics. Cross-check device-clock wrap and 16-bit truncation. |
| PS/2 | 9x ps2test (normal and PKG_HID, Synaptics/ELAN/ALPS/relative framing), VxD aux poll/lifecycle host mocks; NT tps2pad, talpsmodel, ttpoint, tps2give, tpadids and mutants. Shared ALPS wire/model fixtures presently included across trees. | Same command/reply and malformed/lost-byte transcripts through the callbacks and the DOS32 shim. Add parity for stick packet/buttons and power or PS/2-to-SMBus handback, timeouts and queued non-AUX byte retention. Native ISR/VPICD proof remains adapter-specific. |
| SMBus | 9x smbtest fakes PCI and port writes including authorization, Synaptics/RMI and ELAN. NT tsmbtp exercises decode, tsmbown/tsmbstart run legacy/WDM ownership, tsmbpm/tsmbpm_pinch exercise hand-back/resume; hosttest.py runs SMBus mutants. | Same RMI/ELAN replay for block count, NACK/busy/kill, truncation, F03, F30/F3A, register descriptor bounds, release after failed takeover. Model WDM FCH PM/MMIO claims and 9x I/O independently. Use a host shim for SMBus fixtures; DOS32 production excludes SMBus. |
| I2C HID | 9x i2ctest, modtest and tvxdi2c.inc life tests; NT ti2cpm and ti2cstart plus HID fixtures/lifecycle and mutants. `i2ctouch-mutants.sh:54-76` checks feature type, initial mode, native 9x BUSY and mode retry, numbering, header stripping, ticks, absolute/wheel/pan/key output, removal, reset completion/expiry and mode-less cases. Pinned interface harnesses also test owners, resolve and lifecycle. | Share one transport transcript for descriptors, short replies, reset zero vs idle, GPIO and unwired poll, mode retry, feature/LED operations, revoked or stale targets, no descriptor replay after suspend/removal, and ref balance. Assert logical NOT_READY (-23) with the no-byte-issued flag set for each of native DOS/9x NOT_READY (-2) and BUSY (-3), and cleared for revocation after a command was issued. Test table validation, ACPI methods and async drain in each supporting adapter's own suite. |
| Touch/diag | GCC C89 build runs twtest, tdescbuild, tsettings, tparity, ttouchhost, thidbounds, thidhybrid and descriptor bounds mutants. ttouchhost-mutants covers settings, collection/hybrid transitions, output order and reset releases; tt4model-mutants covers IRQ, empty-poll/reset, liftoff, pen and GET_REPORT/mode model behaviour. `diag/test/build.sh` builds tdiag with VxD logging and can compile/check Watcom objects. NT host suite additionally tests RDCTOUCH lifecycle. | Replay parser and engine fixtures on the flat toolchains, compare descriptor bytes and diagnostic layouts, and test malformed and overflowing lengths. Exercise log checks on both adapter and common .inc code. |

- Store fixtures as static read-only byte records with explicit little
  endian byte order and widths. Steps describe clock advance, expected
  register write/order, expected transfer and result, emitted
  pointer/key/diagnostic events and memory/hold balances. Capture
  unconsumed steps and unexpected operations. Same corpus compiled
  into each executable, same expected output; express an allowed
  platform capability separately with its own assertions.
- Build the identical common translation units with PLATFORM_DOS32,
  PLATFORM_VXD32, PLATFORM_NT and PLATFORM_WDM and platform shims.
  Run the shared corpus with wcc386 and MSVC, including packing and
  signedness checks. Supply deterministic time, scripted bus/8042
  operations, a bounded arena, allocation faults, captured events,
  interleaved cancellation and fake configuration. Use the per-build
  expected-difference manifest for capability differences. Keep real
  adapter, imports, image and guest evidence separate from mock replay.
- Keep one wcc -ml compile and link check with a fixture shim and C89
  width assertions, including sizeof(int) == 2 on that compiler.
  It exercises 16-bit integer promotions as a source portability
  check. G1 runs the wcc386 flat corpus and the PS/2 leg through the
  real DOS32 adapter. Assert 32-bit int for these flat driver builds
  and retain host width checks on LP64.

- Port each mutant to the merged path and require exactly one
  intended substitution, a successful mutant build, baseline pass,
  and failure for the designated assertion. Execute equivalent
  protocol mutants across every applicable profile. Keep source
  policy/log negative fixtures and model mutants as separate suites.
- Arithmetic checks: distinguish lengths/offsets from results and use
  checked capacity before conversion to wh_u16; promote *before*
  shifts and multiplies. Examples to audit include `i2chid/nt/i2chid.c:96`,
  `smbus/nt/smbtpdec.c:210-240`, `touch/core/{twhid,twcfg}.c` bit
  extraction/calibration, `twcore.h:316-317` packed key state and
  `engine/dos9x/ptp.c:388-389` casts back to int. Absolute axes must
  preserve 65535 and signed relative limits must be deliberate.
  Ensure fixed-point products, signed minima, negation, signed right
  shift, and wrap have explicit portable semantics. No floating-point
  operations were found in production core. stdarg is used by tw_fmt;
  existing formatting and string/byte helper dependencies are
  enumerated above. Watch compiler helpers for 32-bit division,
  shifts, structure copies and any wider arithmetic in NT builds.
- Measure stack in descriptor parsing (global state stack, per-report
  arrays, temporary frames), touch host initialization and I2C scan
  plus feature/report buffers. Allocate bounded parser workspace at
  attach from an arena, avoid copying whole engine states on stack,
  and avoid all allocation in IRQ/tick paths. Size per-device state
  and the resident data/code segments from actual Watcom maps.
  Keep the diagnostic tables, large descriptor tables and unused
  transport objects out of the smallest image. Measure the DOS32 IRQ12
  stack under the load and nesting defined in 0012f.

## E.6 Source ownership and provenance

D-X-26 (FIX-BOTH preserve origins and local history). The path map
has both historical platform-to-winhid arrows and later local
relocations. Keep both legible; add successor rows rather than
rewriting the source identity or arrival hash, and update path
resolution so staging can find the intended local file without an
ambiguous many-to-one copy. Suggested source ownership:

| Destination | Owns | Keep in adapters |
|---|---|---|
| `src/core/engine/` | One contact/gesture state machine for the PTP lane, fixed-point math, tick and output event formation | Setting source, injection/agent routing, serialization |
| `src/core/hid/` | Descriptor walking and field extraction, pointer/key report decoding and report bookkeeping | OS key/class port, LED worker wiring, attach/remove |
| `src/core/ps2/` | Aux wire commands through callbacks, probe/decode per protocol and common packet sync; isolated TrackPoint files | 8042 arbitration/multiplexing, IRQ/timers, takeover and host ownership |
| `src/core/smbus/` | Register transaction sequencing on a claimed window, RMI and ELAN wire logic and decode | PCI/PnP/ACPI discovery, FCH mapping and PM policy, PS/2 handover |
| `src/core/i2chid/` | Descriptor, command/reset/report/poll state machine on a target | Controller inventory/claim/refcount, WDM power and 9x owner/mod lifecycle |
| `src/core/touch/` and `src/core/diag/` | Existing single-copy gesture/serial/touch descriptor/host logic and evidence serialization, retained as units with their existing notices | WDM URBs and HID requests, reports/classes, logging and diagnostic publication |

- `docs/provenance/source-files.tsv:26-30` records both moved ptp.c
  origins and the separate partial USBWIN 1.3 NT drag-lock/pinch
  arrival. `NOTICE.md:24,35` and `docs/legal-provenance.md:13`
  record the maintainer terms, exact source ranges for the partial
  arrival and its upstream SHA-256. Retain those as two distinct
  NT inputs plus the DOS/9x input if all are used. The USBWIN 1.3
  helper/export lists are independent and keep their existing rows.
- TSV `:102-103,132` identifies NT HID sources/fixture, including
  hidin.c's older arrived usbhid.c name. `:142-149` identifies the
  DOS/9x I2C whole-file fork and fixtures plus NT i2chid sources and
  fixtures. The later local i2c-client.inc split follows that history.
  `:152-173` covers PS/2 both lanes and fixtures/models. `:174-187`
  covers both SMBus lanes, including the NT bus, decoder, PCI table,
  header and host fixtures. Map the predecessor and surviving portions
  of each file explicitly. `docs/from-platform/NOTICE.md` supplies
  the WINUSB 1.4 and Linux statements carried through the platform.
- `docs/provenance/path-map.txt:26-30,141-176,189-212,295-315`
  traces platform origins and local moves (including old src/nt/ps2,
  src/nt/smbus and HID/I2C paths). `docs/legal-provenance.md:23-29`
  records T1b/T1c ownership. Preserve first-arrival hashes and make
  the successor mapping explicit per file or retained section;
  do not use a hash of the merged work as an arrival hash.
- `NOTICE.md:41-55` records Linux protocol lineage for both SMBus
  copies (RMI, ELAN, i801, piix4), PS/2 (Synaptics, ELAN, ALPS,
  psmouse), ALPS v2 tables and ALPS v2/v7 fixtures, and individual
  model/test terms. Carry the original file notices and row
  descriptions, including details about what follows Linux. The
  TrackPoint module/header/fixture are separately GPL-2.0-only
  (`NOTICE.md:79-81`, TSV `:210-212`, record 0001 section 19.9,
  Linux v6.12 trackpoint.c/.h plus JYT NDT reference ce8010f1).
  Keep them in separately licensed translation units and headers
  with those exact SPDX notices; no blanket licence change.
- `NOTICE.md:18-20,61-63` and TSV `:188-199` record TOUCHWIN
  imports twcfg.c, twcore.h, twgest.c, twhid.c, twproto.h, twser.c,
  twtest.c, dev-mtouch.c and the WDM minidriver/INF/ntcrt sources.
  Preserve original GPLv2-only notices, the separate QEMU notice,
  upstream identities/hashes and the Linux HID multitouch and
  serial-protocol notices. Keep the already shared touch engine
  separate from PTP while the maintainers decide any further
  combination and its file-level notices. No legal conclusion.
- Review the destination paths and retained code ranges in NOTICE,
  legal provenance, source-files.tsv and path-map together. Record
  migration in a pure move followed by separately recorded content
  edits as record 0001 section 20 specifies. Apply the source and
  fixture notices even when a test runner or build stages the files
  under different names.

This is a source inventory. It records existing fixture wiring and
proposed gates. No build, mutant or guest reading was run.

At f139a25 the move-check builds keep the prefix I2C interface. If a
suspended owner fails to restart, retire any newly opened controller
while its hardware is still available, then detach the revoked client
grant in software. The owner and VxD fixtures check disabled hardware
and a software detach after restart failure.
