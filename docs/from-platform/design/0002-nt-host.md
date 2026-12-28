# 0002: the Windows NT host, platnt.sys

Status: agreed, except the SD card reader parts (the block layer, the
placeholder disk, `platsd.sys`, their guest legs): replaced, SD card readers
live in rdc-mmcwin, and those parts are kept as history.

## 1. What this record decides

In WINUSB 1.4 the NT-line modules carried here (`i2chidnt`, `smbtpnt`,
`ps2nt`, `pcirelocnt`, `sdhcint`, `rtsxpcint`, with `common/winusbnt` and
`storage/sdcard`) were built into `winusbnt.sys` and called its OS layer
(`ntos.c`, `usbos.h`), its shared helpers (`usbutil.c`, `usbcore.c`), its HID
input layer (`usbhid.c`, `hidparse.c`, `ntinput.c`) and its disk slots
(`usbmsc.c`, `ntscsi.c`). This record defines `platnt.sys`, a host of this
repository that carries them without WINUSB's USB code: what the modules
expect (section 2), what the host provides and where each part comes from
(section 3), the block layer (section 4), Plug and Play ownership on 2000 and
XP (section 5), the builds (section 6), load and install (section 7), tests
(section 8), the order of work (section 9).

Systems, as WINUSB's NT line (the maintainers: "match WINUSB"; "every driver
should support the same range of OS where it makes sense"): Windows NT 3.1,
3.5, 3.51 and 4.0 (x86), Windows 2000 and XP (x86), XP x64. Each driver runs
on all of them, with these exceptions, each for a reason the README's support
table repeats:

- `pcirelocnt` runs on NT 3.1 to 4.0 only. On XP x64 a 64-bit kernel maps
  memory above 4 GB, so nothing needs moving. On 2000 and XP x86 the Plug and
  Play manager owns every function's resources, and a BAR moved behind its
  back would disagree with what it assigned; there the host moves nothing
  (`UsbPciRelocateBar` answers 0 and the module skips the function, logged),
  and the remedy is the firmware's "Above 4G decoding" setting, which the
  README names.
- `ps2nt` is `ntps2.c` on NT 3.1 to 4.0 (the host serves the i8042 in place of
  a disabled `i8042prt`) and `wdmps2.c` on 2000, XP and XP x64 (an upper
  filter of `i8042prt`'s mouse), as in WINUSB.

The DOS, Windows 1.x to 3.x and 95, 98, ME line is record 0001's host; the
card readers on that line are record 0003.

## 2. What the modules expect

Checked by compiling every module (with WINUSB 1.4's NT headers, MSVC 6.0,
NT 4.0 DDK headers) and listing the external symbols left undefined after the
modules' own definitions. `aml.c` was compiled the same way with its `ULL`
constants allowed (section 10).

| Group | Symbols | Where WINUSB had them |
|---|---|---|
| OS services | `OsAlloc`, `OsFree`, `OsDmaAlloc`, `OsDmaFree`, `OsMapMmio`, `OsUnmapMmio`, `OsPciRead`, `OsPciWrite`, `OsIn8`, `OsOut8` (and the 16/32-bit forms), `OsStallUs`, `OsSleepMs`, `OsTimeMs`, `OsRaise`, `OsLower`, `OsLock`, `OsUnlock`, `OsGetConfig`, `OsWakeWorker` | `ntos.c` (NT 3.1-4.0; with `USB_WDM` for 2000/XP); declared in `usbos.h` |
| Helpers | `UsbLog`, `UsbFormat`, `UsbMemSet`, `UsbMemCpy`, `UsbMemCmp`, `UsbPollWantMs` | `usbutil.c`, `usbcore.c` |
| PCI | `UsbPciExt` (extended configuration space through MCFG), `UsbPciRelocateBar`, `UsbPciRelocateAll` (around `pcireloc.c`) | `usbcore.c` 1395-1440 and 1437 on |
| HID input | `HidParseMouse`, `HidParseMouse2`, `HidParsePtp`, `HidParseKeyboard`, `HidKbdToBoot`, `HidKbdLedReport`, `HidGetField` | `hidparse.c` (a HID report descriptor parser, not USB) |
| | `HidExtAdd`, `HidExtSecond`, `HidExtReport`, `HidExtMouse`, `HidExtRemove` | `usbhid.c` 1092-1211, with the report translation they call (`KbdReport`, `MouseReport`, the typematic `HidTick`, `HidSetLeds`, `HidSetTypematic`, the counts) |
| Input ports | `OsKbdInput`, `OsMouseInput`; the keyboard and pointer port devices for `kbdclass` and `mouclass` | `ntinput.c` (NT 3.1-4.0); `wdmbus.c`'s `Keyboard` and `Mouse` children (2000/XP) |
| Block | `MscVirtAttach`, `MscVirtDetach`, `MscVirtSetKind`, `MscVirtMediaChange`, `BlkSense` | `usbmsc.c` 2930-3058 and its slot machinery; `ntscsi.c`, the virtual SCSI port, with `OsScsiMediaChange` (`ntscsi.c` 174-200) |
| Counts | `I2cHidCount`, `SdHostCount`, `SmbHostCount`, `SmbTpCount` | Defined by the modules |

Entries the host calls (WINUSB's `usbcore.c` 2009-2085 and `ntmain.c`): the
PCI scan calls `SdhciProbe`, `RtsxPciProbe`, `I2cPciProbe` (by bus, device,
function); then `I2cHidInit` (which also finds ACPI-only I2C controllers),
`SmbusInit` (the SMBus hosts on bus 0 and the pads that already answer
there), `NtPs2Init`; the worker calls `I2cHidService`, `SdHostService`,
`RtsxPciService`, `SmbusService`, `NtPs2Service`; the poll timer
`NtPs2Poll`; shutdown `I2cHidShutdown`, `SmbusShutdown` (`usbcore.c` 1332-1335,
2072-2074, 2305-2306). On NT 3.1-4.0 `ntps2.c` hands a PS/2 pad with an SMBus
side to `smbtpnt` (`SmbusTouchpadTakeOver`, `ntps2.c` 239). On 2000 and XP
`wdmps2.c` has no such hand-over: there `SmbusInit` takes only pads already in
SMBus mode, and the others stay on PS/2 under `wdmps2.c`, as in WINUSB
(`wdmmain.c` 963-968).

## 3. What the host provides

`src/host/nt/`. Two kinds of file:

- **Arrived from WINUSB 1.4, then reduced.** Each file arrives whole, byte for
  byte, in a commit of its own that names its source path and SHA-256
  (AGENTS.md). Later commits cut it to what the modules need, each cut with
  its reason in the commit message; the file does not build between its
  arrival and its reduction, and `build.cmd` lists only files that are ready.
- **Written new:** where WINUSB's code is USB code (the disk slots), or glue.

| File | Kind | Content after reduction |
|---|---|---|
| `ntos.c` | Arrived, adapted | WINUSB's OS layer: pool, DMA memory, registry (`OsGetConfig` under `Services\platnt\Parameters`), PCI through `HalGetBusData`, MMIO mapping, locks, events, the log ring, NT 3.1 export lookups. One adaptation for x64: `NtAtomicAdd` and `NtAtomicSwap` (`ntos.c` 578-617) use x86 inline assembly whenever `_MSC_VER` is defined, which the amd64 compiler rejects; under `_M_AMD64` they call `InterlockedExchangeAdd` and `InterlockedExchange`, exported by every x64 kernel |
| `ntdrv.h`, `usbos.h`, `winusbnt.h`, `usbinput.h` | Arrived, reduced | The types and declarations of section 2; the USB device, pipe and controller types cut. The modules include them by these names and stay unchanged |
| `ntmain.c` | Arrived, reduced | NT 3.1-4.0: `DriverEntry`, the worker thread, the poll timer (8 ms), unload; the USB controller start and interrupt code cut |
| `platutil.c` | New, from ranges | `UsbLog`, `UsbFormat`, `UsbMem*` and `UsbPciExt`, `UsbPciRelocateBar`, `UsbPciRelocateAll` with the `RL_*` macros: WINUSB's `usbutil.c` and `usbcore.c` arrive whole under `src/host/nt/arrived/` first; `platutil.c` is then written by copying the named functions, each copy listed in its head with source lines; `usbutil.c` and `usbcore.c` are removed in the same commit. `platutil.c` `#include`s `pcireloc.c` as WINUSB's `usbcore.c` did |
| `platscan.c` | New | The PCI scan of section 2 (class 08 05, Realtek 10EC, Intel 0C 80). Relocation, NT 3.1-4.0 only: by default (`PciReloc=1`) only the BARs of functions the host drives are moved, by the modules' own `UsbPciRelocateBar` calls; `PciReloc=2` runs `UsbPciRelocateAll` first, WINUSB's behaviour, which also moves other functions and bridge windows; `PciReloc=0` moves nothing |
| `hidparse.c` | Arrived whole | WINUSB's HID report descriptor parser |
| `hidin.c` | New, from ranges | From `usbhid.c` (arrived whole under `arrived/`, then removed as `usbutil.c`): `KbdReport`, `MouseReport`, the typematic, LEDs, counts, `HidExt*`; the USB attach, arm, reset and detach not copied |
| `ntinput.c` | Arrived, reduced | NT 3.1-4.0: the keyboard and pointer port devices (`\Device\KeyboardPortN`, `\Device\PointerPortN`) and their IOCTLs; the control device and its USB, video and Thunderbolt IOCTLs cut |
| `ntscsi.c` | Arrived whole | The virtual SCSI port `disk.sys` binds to, with `OsScsiMediaChange` |
| `blkvirt.c` | New | Section 4 |
| `wdmmain.c`, `wdmbus.c`, `wdm.h` | Arrived, reduced | 2000/XP: section 5 |
| `platnt.rc` | New | Version resource |

## 4. The block layer (`blkvirt.c`)

Written new, from SPC-3 (sense data, UNIT ATTENTION) and the SCSI port
interface `ntscsi.c` uses; no code of `usbmsc.c`. It implements
`MscVirtAttach`, `MscVirtDetach`, `MscVirtSetKind`, `MscVirtMediaChange`,
`BlkSense`, and `UsbScsiQueue`, `UsbScsiGetSlot`, `UsbScsiFreeze`,
`UsbScsiPlaceholder`, `UsbScsiSlotHost`, which `ntscsi.c` calls.

- **Slots.** Up to `SCSI_MAX_SLOTS` (8). A slot holds a target pointer, a
  generation number, the stored sense data, `UnitAttention`, `MediaGen`, and
  a queue of SRBs. One spin lock guards every slot's fields and queue.
- **Submission.** `UsbScsiQueue` (any IRQL up to DISPATCH) appends the SRB to
  its slot's queue, records the slot's generation in it, and wakes the
  worker. A slot with no target completes the SRB at once with
  `SRB_STATUS_SELECTION_TIMEOUT`.
- **Execution.** Only the worker thread runs commands, one at a time per
  slot, in queue order; it calls the target's `Command` without the lock
  held. An SRB whose recorded generation is not the slot's current one is
  completed with CHECK CONDITION 6/28/00 (as under "Media change"; the removable
  path turns it into a verify and a reissue) without reaching the target.
  On NT 3.1 to 4.0 slots with the placeholder on (section 4.1) the fence of
  4.1 and its statuses apply instead.
- **Status.** `BLK_OK`: `SRB_STATUS_SUCCESS`, `DataTransferLength` set to
  what was done (`SRB_STATUS_DATA_OVERRUN` for a short transfer, as
  `ntscsi.c` expects). `BLK_FAILED`: `SCSISTAT_CHECK_CONDITION`; the sense is
  copied to `SenseInfoBuffer` with `SRB_STATUS_AUTOSENSE_VALID` when the SRB
  has one, and is always stored for a following REQUEST SENSE, which the
  layer answers itself and then clears. `BLK_ERROR`: `SRB_STATUS_ERROR`.
  `BLK_NODEV`: `SRB_STATUS_NO_DEVICE`, and the slot is detached.
- **Media change.** `MscVirtMediaChange` increments `MediaGen` and the
  slot's generation, so every SRB queued before the change (a write meant
  for the old card among them) is completed by the worker with CHECK
  CONDITION, sense 6/28/00, without reaching the target; it sets
  `UnitAttention` (the next command but INQUIRY and REQUEST SENSE gets CHECK
  CONDITION 6/28/00 once), and calls `OsScsiMediaChange(slot)`, which marks
  every mounted volume on the slot `DO_VERIFY_VOLUME` (`ntscsi.c` 174-200), so
  the file system verifies the volume before using cached data, as WINUSB did
  (`usbmsc.c` 2999-3058).
  On placeholder slots (NT 3.1 to 4.0, `MaxPartitions` above 0) the fixed-disk
  rules of 4.1 replace the 6/28/00 completion above: overtaken commands fail
  with the 4.1 statuses, never 6/28/00. With `MaxPartitions` = 0 the slot
  reports the target's own RMB (removable), so the class driver's removable
  path turns 6/28/00 into a verify and this section applies as written.
  Contract: no data command reaches a new card until the slot's generation
  has been bumped. See "Interface and call sites" and "Target reports"
  in section 4.1.
- **Detach and reuse.** `MscVirtDetach` takes the target out and increments
  the generation under the lock; every queued SRB is completed with
  `SRB_STATUS_SELECTION_TIMEOUT` by the worker; `OsScsiMediaChange` is called
  so mounted volumes verify and fail. A slot is given to a new target only
  when its queue is empty and no command is running on it.
- **Shutdown and unload.** The worker completes every queued SRB with
  `SRB_STATUS_NO_DEVICE` before it exits; no SRB is left pending.

### 4.1 Placeholder medium (NT 3.1 to 4.0)

The idea, a synthetic partition table served to the disk class so that it makes
a slot's partition devices at start, and its `MaxPartitions` setting, come
from WINUSB 1.4 (a permitted reference, used here at the level of the idea
only). This section is written anew from the SCSI-2 command set, the MBR and
extended-partition formats and the guest readings below; nothing of
`usbmsc.c` is carried. `UsbScsiPlaceholder(Parts)` stops being a no-op on the
NT 3.1 to 4.0 builds. `Parts` is the `MaxPartitions` value: default 4, at
most 24; 0 turns the placeholder off (the slot then behaves as before). Windows 2000 and later never call it; their path (one
PDO per socket, record 0004 3.4) lets the disk class read the layout again on
a media change.

**Why, and what the guest reading showed.** On NT 3.1 to 4.0 the disk class
makes a slot's partition devices once, from the table it reads when the slot
starts. A slot that starts empty, or with a card that has fewer partitions
than a later card, would never show the later partitions. The layer therefore
presents every slot, from its first start, as one virtual disk whose table is
its own and fixed, and maps that disk onto whatever card is in the reader.
The guest reading (NT 3.5, 3.51 and 4.0 under QEMU, a static image of this
table with a FAT16 volume in window 3) found:

- With INQUIRY RMB=1 (removable) the disk class made no partition devices and
  assigned no letters on any of the three systems.
- With RMB=0 it made one partition device per window, assigned a letter to
  each, and the FAT16 volume in a later window mounted and read.
- The reading used 5 windows, not the default of 4. The windows took the
  letters from D: onward. On 3.51 and 4.0 the clean boot showed A:, C: and
  D:, and the reading boot gave D: to a window; the rig did not record what
  the clean D: was (presumably QEMU's empty CD-ROM), and in the RMB=1 runs
  the clean D: also had no letter after the disk was attached although no
  window took one. So what happens to an existing CD-ROM letter is not
  explained by this reading; the leg "letters with a CD-ROM", with the
  device's type and name recorded in both boots, is owed. With 24 windows
  the letters D: to Z: were all used and one window had none.
- NT 3.1 could not be read: QEMU emulates no SCSI adapter that matches the
  stock miniports of NT 3.1. NT 3.1 is inferred from NT 3.5, whose disk class
  is the same line; a reading on real hardware is owed.

**Decision: RMB=0, 4 windows by default.** Every slot of an NT 3.1 to 4.0 image answers INQUIRY as a
fixed direct-access disk, whatever the card or target reports. The cost is
that the disk class no longer treats the disk as removable media: it does not
poll for a media change and does not take the removable-media verify path on
its own. Media change therefore rests on this layer's own path (section 4, "Media
change"): `OsScsiMediaChange`, which marks the mounted volumes of the slot
`DO_VERIFY_VOLUME`, and the fence below. The one-shot UNIT ATTENTION 6/28/00
is kept, but on a fixed disk the class driver treats it as an ordinary
retryable error, not as a verify request; it must never be what keeps an old
write off a new card.

**Fence (the safety property).** No data command reaches a new card until
the slot's generation has been bumped, and after the bump no command issued
before the change, and no command for a window that has not been verified
since the change, reaches the new card by a retry of the class driver. The
property is stated for the retry path; the opener below has a stated hole.
- Overtaken commands. A command the change overtakes (queued or running for
  an older generation) fails with a status the class driver does not retry
  on a fixed disk: a WRITE with DATA PROTECT 7/27/00, a READ or VERIFY with
  NOT READY 2/3A/00 (medium not present); never with 6/28/00. A fenced or
  overtaken SRB without autosense (no sense buffer, or a pass-through) fails
  with `SRB_STATUS_SELECTION_TIMEOUT`, not with a bare CHECK CONDITION, which
  the class driver retries.
- Basis. That the class driver does not retry 7/27/00 and 2/3A/00 on a
  fixed disk is taken from the public NT 4.0 DDK class driver sample
  (the disk class retry rules for SRB status and sense) and for
  `SRB_STATUS_SELECTION_TIMEOUT` (no retry) from the same sample; for NT 3.1
  and 3.5 it is inferred. Legs (5) and (6) on 3.51 are the reading for the
  claim.
- Interface and call sites. `MscVirtMediaChange(T)` gains a reason argument:
  CHANGED (a different card or a physical swap), ABSENT (no card) or SAME (the
  same card, the session rebuilt). The 9x adapter may ignore the reason (its
  pending flag behaves as before). On placeholder slots CHANGED and ABSENT
  bump the generation and fence; SAME does neither (the target's `Usable`
  already keeps commands waiting until `Ready` is set again). Every call site
  of `sdcard.c` and its class:
  - `SdPoll` on an insert or remove seen at the switch: CHANGED or ABSENT
    (a removed and reinserted card is a change even when its identity
    matches, because writes in flight during the removal cannot have
    completed). The adaptation commit ADDS this call at the switch change,
    before the new card is initialised; the existing post-init signal on an
    identity change stays.
  - `TryCardInit` with `changed` true: CHANGED (unchanged by the adaptation).
  - `TryCardInit` signalling only because `Notify` is set, the identity being
    the same (`SdRestoreReset`, wake, with the eject latch set or not): SAME
    (the adaptation passes the reason; the call is otherwise unchanged).
    `SD_ENOMEDIUM`, `SdRestoreReset` with no card, and the failure path of
    `SdResumeCard` (`UpdateTarget(c, TRUE)` on the existing target): ABSENT.
    The in-band re-init after more than six errors is not SAME: it reads the
    identity again and signals CHANGED only when the identity differs (an
    unreadable identity is "unidentified" under "Target reports", not a
    signal).
  - `SdEndReset`: classified by identity as the two lines above.
  - `UpdateTarget` publishing a new target: a new target, not a media change
    on the old one.
  The change to `sdcard.c` applies to all hosts (the file is shared); only
  the placeholder layer acts on the reason. Commands that reach the card
  while it is being initialised need no new state: the passive worker
  already serialises polls and target I/O, and `TryCardInit` keeps `Ready`
  clear until the generation has advanced, so `Usable` holds them.
- Target reports (no switch event). On placeholder slots a target sense on a
  READ, WRITE or VERIFY is mapped by what it means:
  - 2/3A/00 (no medium, the switch open or `SD_ENOMEDIUM`): card absent,
    bump the generation and fence (writes 7/27/00, reads 2/3A/00).
  - Present but unidentified (an init failed, for instance after more than
    six errors): no bump. The target reports it with the distinct 2/04/01
    and not 2/3A/00 on placeholder slots only (selected through the
    `UsbScsiPlaceholder` flag or an internal block-layer status); every other
    host (9x, and the removable path on 2000 and XP) keeps 2/3A/00. The
    existing 2/04/02 that `SdScsi` returns during a reset is "hold, no bump"
    in the same episode. No 2/04/xx reaches the class driver on a placeholder
    slot (the class driver would retry 2/04/01 by itself; that is moot under
    the never-pass rule). The worker parks the command at the head of its
    slot's queue, keeping order and returning to serve other slots. Nothing
    is held at DISPATCH_LEVEL. `UsbScsiQueue` only appends queued work, and
    parking happens in the worker. `WorkerThread` runs the host service and
    then the block service, so `SdPoll` can retry failed initialization
    every `INIT_RETRY_MS` (2 s), allowing about four attempts within the
    10 s limit. An episode starts at the first not-ready report and ends
    when the identity is known, the deadline is reached, or the switch
    changes. The deadline counts per episode. If the card is still
    unidentified at the deadline, count it as absent, bump the generation
    and fence. The parked and later commands for the window complete
    immediately as absent until a known identity or switch event. A
    command never waits through a second episode.
  - 6/28/00, 6/29/00 and 2/04 with a readable identity: the identity (CID
    and capacity) is compared with the mounted one. The target signals
    CHANGED synchronously or returns a confirmed change to the layer
    before any data I/O on a different card. A same-card report leaves the
    generation and fence alone, and the layer
    parks the command while the target re-initialises and retries within
    `MEDIA_TRIES` x `MEDIA_RETRY_MS` (three tries at 200 ms, about 0.5 s).
    If it still fails the command is
    completed with `SRB_STATUS_BUSY`, which the class driver retries (a
    bounded burst, about 15 attempts with the public sample's retry count,
    inferred for 3.1 and 3.5); after that the request fails as not ready or
    busy: a hard-error popup for a user request, "delayed write failed" for the
    lazy writer, as with any device error that persists. Pass-through
    callers see BUSY directly.
  A target's 6/xx is never passed to the class driver on a placeholder slot.
- Window fence. After each media change every window (empty windows
  included) is fenced until it is opened: while fenced, every READ, WRITE and
  VERIFY to the window other than the opener fails with the statuses above.
  The table area (sectors 0 to 63) is generated by the layer and never
  fenced.
- Opener. A window is opened by a READ under the current generation whose
  range includes the window's sector 0 and that completes successfully. A
  pass-through SRB (the port builds them and can tell) never opens a
  window. The expected reader is the file system's verify or mount (expected,
  pending legs (1) to (3)). The remaining hole is stated: any read of the
  window's sector 0 that is not the new verify or mount (a raw read through the
  whole-disk device, an old read dispatched before the flag was set and queued
  after the bump, a read that only spans sector 0) opens the window early, and then only requests that skip the
  `DO_VERIFY_VOLUME` check (dispatched just before the flag was set, or sent
  with override) can still reach the card. Tightening it to "the window's
  class device no longer has `DO_VERIFY_VOLUME` set" is a candidate that needs
  a reading of when the file systems clear the flag.
- Re-arming. Each command the fence rejects marks the window's mounted volume
  `DO_VERIFY_VOLUME` again through `OsScsiMediaChange`, which marks all
  mounted volumes cached for the slot. The next volume request triggers
  a verify (and the sector-0 read) instead of another hard error. If the file system's verify issues a fenced
  command before its sector-0 read, re-arming while the verify runs ends in at
  most one further verify, or a dismount and remount whose mount reads sector
  0 first; legs (1) to (4) count verify calls and popups to show there is no
  loop. On a fixed disk the file
  systems turn a failed read into a hard-error popup ("no disk in drive")
  and an NTFS log-write failure may stop the system; neither is read yet.
  Legs (4) to (6) pass only with no bugcheck, no popup loop (count the
  popups, record the text and the event log entries) and no byte changed
  on the new card other than by the new volume's own mount (the FAT dirty
  bit, the NTFS log; record those sectors). The user page says what users
  see in the fallback: drive D: shows "no disk" or is inaccessible until
  restart.
- The one-shot UNIT ATTENTION is kept, as a retry only.

**Letter budget.** With RMB=0 every window gets a drive letter at start, with
or without a card, one per window per socket. At the default, a one-socket
reader takes 4 letters and a two-socket reader 8, and a CD-ROM or other
device that had a letter in the first-free range moves up. `MaxPartitions`
(registry value of the platsd service, effective at the next start; 0 turns
the placeholder off) lowers this; 1 gives one letter per socket. The code
default is 4 and the class-device cache stays sized for 24. The README and the user page state the
budget and the shift.

**Virtual disk.** 512-byte sectors, `Parts` windows of `W` sectors each. `W`
is the largest power of two such that `64 + Parts * W` does not exceed
2^32 - 1, so READ CAPACITY (10) can report the whole disk: 1 TiB for 1
window, 512 GiB for 2 and 3, 256 GiB for 4 to 7 (the default is 256 GiB),
down to 64 GiB at 24. The geometry fields are for the old tools only: CHS
values are saturated to FE FF FF beyond the CHS range and the LBA fields are
authoritative; GET_DRIVE_GEOMETRY and Disk Administrator show the virtual
disk's size, and raw imaging of the physical drive stops after the windows.

**Table layout (exact).** Every window is a logical partition.
- Sector 0 is the MBR: a disk signature that is non-zero, stable across boots
  and unique per slot (the constant 0x504C4154 mixed with the slot number: a
  clash with a real disk's signature in the same machine is possible only by
  chance among 2^32 values; Disk Administrator would then try to rewrite one
  of them, which is refused with 7/27/00 on this disk and reported on every
  run, and the README says so), one entry (the
  extended container, type 0x05, from sector 1 to the end of the last window),
  and the 55AA signature.
- EBR `k` (`k` = 0 to `Parts` - 1) is sector `1 + k`: one entry for logical
  window `k` (type 0x07, starting at the EBR-relative offset that reaches
  sector `64 + k * W`, length `W`) and, for all but the last, a link entry
  (type 0x05) whose start, relative to the container base (sector 1), is
  `k + 1` and whose length extends through the end of window `k + 1`. These
  link entries overlap the earlier windows' sectors; NT parses them (read),
  and the Disk Administrator leg adds "opens without a repair or signature
  prompt".
- Sectors 1 to 63 hold only the EBRs and zeros; window `k` starts at sector
  `64 + k * W`. No EBR lies inside window data.
- The table area (sectors 0 to 63) is generated by the layer and never
  stored; every write into it fails with CHECK CONDITION 7/27/00 (write
  protected). All entries carry type 0x07; the file system recognises its own
  boot sector, not the type byte (a guest leg with all windows 0x07 is owed,
  the reading above used 0x06 on the FAT16 window).

**Card table (what the card's own table means).** The layer reads the card's
table once per media change.
- A sector 0 that looks like a boot sector (jump byte EB or E9, 512 bytes per
  sector, a power-of-two sectors per cluster, a non-zero FAT count) makes the
  whole card window 0. Otherwise the MBR entries are checked: status 00 or
  80, a non-zero type, a start above 0, and start plus length within the card.
  Entries that fail are ignored.
- Counted partitions are the valid MBR entries in slot order, then the logical
  partitions of the chain of an extended entry (types 05, 0F, 85), in chain
  order; the extended entries themselves are not counted. Type EE (a GPT
  protective entry) counts as one ordinary partition that never mounts. This
  is the order the disk class is expected to use for primary then logical
  numbering (public format knowledge, not a reading; whether 2000 and XP
  number the same card the same way is unchecked).
- The chain is bounded: at most 64 records, each link strictly after the
  previous record and inside the card; a loop or a link outside the card ends
  the chain.
- The first `Parts` partitions are visible; the rest are not.

**Mapping and timing.** The target is asked only for sectors of the real card.
- A read or write of window `n`, sector `o`, goes to counted partition `n`,
  sector `o`. Past the partition's length, or in a window with no partition,
  the command fails with CHECK CONDITION 5/21/00 (LOGICAL BLOCK ADDRESS OUT OF
  RANGE).
- The worker reads the table under the slot's generation, after the UNIT
  ATTENTION and before it serves any window command. An absent or ejected
  (latched) card gives the no-card form. A present but unidentified card
  follows the episode rules under "Target reports". A failed read of sector 0 or of an EBR (a medium error) is not "no table":
  window commands fail with the target's sense until the next media change, so
  a damaged first sector never maps the whole card at offset 0.
- Each socket's target must exist before the disk class reads its adapter's
  inquiry data at start. A socket probed later gets no disk until the next
  restart, which is the empty-at-start case this section exists for; the SD
  driver publishes a target for every socket whether or not a card is present.

**Write gate.** The placeholder serves existing volumes; it never creates one.
- Writes go to window `n` only when counted partition `n` exists, its boot
  sector (read with the table) has the form of a FAT12, FAT16 or NTFS boot
  sector, and its declared size fits the real partition. The check is of the
  form only: FAT12/16 means a cluster count below 65525, root entries above
  0 and 16-bit sectors per FAT above 0; NTFS means the OEM ID "NTFS    ",
  512 bytes per sector, and the MFT and mirror LCNs inside the declared size.
  It cannot tell the NTFS version (a volume made by 2000 or XP passes, and
  NT 3.x and NT 4.0 before SP4 do not mount it, so RAW mounts that window and
  it is writable; a guest leg with an XP-formatted card is owed).
  Otherwise every write to that window fails with 7/27/00 and is logged. This
  covers unformatted, FAT32 and exFAT cards (most SDHC and SDXC cards do not
  mount on NT 3.1 to 4.0 and are read-only here) and windows with no
  partition.
- A write to window sector 0 that changes any of these fields fails with
  7/27/00: OEM ID, bytes per sector, sectors per cluster, reserved sectors,
  FAT count, root entries, total sectors (16 and 32 bit), sectors per FAT and
  hidden sectors; for NTFS also total sectors, the MFT and mirror LCNs and
  the cluster size. The card's hidden-sectors value is its own offset on the
  card and differs from the window's start; the rule compares against the
  card's own boot sector, so a mount and `chkdsk /f` must leave sector 0
  unchanged (guest leg with a real-card hidden-sectors value in window 0 and
  in window 3). A format that writes sector 0 last is not stopped by this
  rule; the latch below and the destroyed-card statement cover it.
- The first write or VERIFY that reaches or passes the real end of a window
  latches that window read-only until the next media change, and is logged.
  A window whose real partition is larger than `W` is read-only from the start
  (its file system declares more sectors than the window), and is logged.
- Formatting an NT-mountable card on NT 3.1 to 4.0 destroys its contents. A
  format sizes the volume to the window, not to the real partition: an NTFS
  format writes its structures inside the real partition (the old volume is
  gone), then reaches the real end and fails or latches; a FAT format to the
  window size is refused because FAT16 stops at 4 GiB. The README says to
  format cards on another system. Guest legs: NTFS quick format, NTFS full
  format and FAT format of a FAT16 window, diffing the card image to record
  what was written before the refusal or latch (and whether a full format's
  VERIFY pass latches before any write).
- chkdsk and the latch: `chkdsk /f` on a FAT16 window and on an NTFS window
  (3.51 and 4.0) must not trip the latch on a legitimate run; if NTFS
  repair writes a backup boot sector at an offset from the partition length,
  the leg records what the latch does to a repair in progress.

**Commands.** Every command the disk class and pass-through can send, in
virtual-disk terms:
- READ and WRITE (6), (10) and (12); READ CAPACITY (10) and (16): the
  virtual disk's size, whether or not a card is present;
- VERIFY (10): mapped and range-checked like READ (counted for the latch
  above), never passed to the target unmapped (the SD target's VERIFY does no
  range check);
- SYNCHRONIZE CACHE, START STOP UNIT, PREVENT ALLOW MEDIUM REMOVAL: passed to
  the target when a card is present, answered GOOD otherwise;
- READ FORMAT CAPACITIES: the virtual disk;
- MODE SENSE (6) and (10): the write-protect bit is set without a card and
  follows the card's switch with one;
- INQUIRY (RMB=0), TEST UNIT READY (GOOD even without a card; it never
  reports NOT READY while the slot is attached), REQUEST SENSE: as section 4;
- SCSI_PASS_THROUGH sees the virtual disk like the class driver does.
Without a card, READ of the table area is as above, READ of a window returns
zeros and any WRITE fails with 7/27/00.

**Insert and removal.** `MscVirtMediaChange` raises the UNIT ATTENTION as
section 4 says, drops the cached card table and marks mounted volumes
`DO_VERIFY_VOLUME`, and fences every window. The expected behaviour is that
the verify reads the boot sector through the mapping, which opens the fence,
and the file system mounts the new volume or fails the old one; this is
unproven on a fixed disk (see below). `MscVirtDetach` does the same and
returns the slot to the no-card form.

**Start empty, then insert (unproven).** With the slot empty at start, an
open of a window letter mounts RAW on zeros. When a card is inserted,
`OsScsiMediaChange` marks that RAW volume `DO_VERIFY_VOLUME` and everything
depends on the verify failing the volume so that the I/O manager mounts the
file system. Whether RAW and the file systems verify a volume on fixed media
that way is not established; the reading so far used a static image present
at boot. Guest legs on 3.51 and 4.0, before the code is committed: (1) start
empty, open each window letter, insert a FAT16 card and open the letter: it
mounts and reads; (2) the same with an NTFS card; (3) start with a FAT16 card
and swap it for an NTFS card; (4) remove the card with the volume open (access
fails, no write reaches the slot), reinsert it (it mounts again); (5) a large
copy to window 2 with the card swapped in the middle, imaging the new card
before and after (nothing changes except what the new volume's own mount
writes, for example the FAT dirty bit or the NTFS log; record those
sectors); (6) a small file written and the card swapped within one second, with
the same check; (5) and (6) on FAT16 and NTFS; (7) standby and resume
during a copy: NT 3.1 to 3.51 have no standby and NT 4.0 has it only with OEM
APM HALs, so if no tested release supports it (7) is "not applicable", not a
pass; (8) an injected same-card reset during a copy, run through
`SdBeginReset` and `SdRestoreReset` (the leg names its injection when the
guest plan is written: a debug IOCTL that runs the reset path, or a QEMU-side
fault), which is the call site of the SAME reason: afterwards the card is
consistent (chkdsk clean) and no write was lost. Fallback if (1) fails: a window
needs a restart after the first insert (stated to users), with the fence
keeping the data safe; if (3) fails the same applies to a swap. Decision
rule: if any of legs (4) to (8) on 3.51 or 4.0 changes a byte on the new
card other than through the new volume's own mount, or bugchecks, the
feature ships disabled by default (`MaxPartitions` = 0) with the warning; a
popup loop (more than one further verify or popup per rejected command) is
fixed first through the re-arming, and ships disabled until it is; if (1) or
(3) fails but the rest pass it ships on with the restart fallback. Scope: the
outcome is per NT release family, not per system: a failure on either 3.51 or
4.0 disables the default for NT 3.1 to 4.0 alike, and NT 3.1 and 3.5, which have
no legs, follow the stricter of the two results (inferred) until they are
read. The code default, the README and the user page follow the outcome (the
default stays 4 or becomes 0 together).
User page: the value is `MaxPartitions`, REG_DWORD, under the platsd
service's Parameters key (the key the other platsd values use), 0 to 24,
effective at the next start; a value above 24 is treated as 24. At 0 each
slot is one removable disk as before: no letters for windows, and a card
inserted after start is not seen until restart. Above 0 the letter budget
applies. Fallback wording: "after inserting a card into a slot that was
empty at start, or swapping cards, restart before using the card's drive
letters".

**Removal and use (README and user page).** A fixed disk gets no
removable-media handling from the file systems: dirty FAT, directory and log
pages wait for the lazy writer and there is no safe-removal step for this
slot. The procedure: close the files, wait the stated number of seconds
(the README names the figure once the leg below reads it), then remove the
card. Do not put the paging file, a temporary directory or a profile on a
card slot; pulling such a card stops the system or loses data. A card pulled
dirty and present at the next start is repaired by autochk before logon under
the gate and the latch: guest leg, a FAT16 card pulled with its dirty bit set
and present at the next start, recording what autochk does and the card
afterwards. The windows take drive letters before persistent network
connections, so a mapped drive whose letter a window now uses does not
reconnect, and windows without a card appear as inaccessible drives.

**Limits (README).**
- A card partition larger than `W` shows only its first `W` sectors and is
  read-only (in practice an NTFS volume larger than `W`: 256 GiB at the
  default of 4 windows, 64 GiB at 24). A card with more than `Parts`
  partitions shows the first `Parts`.
- NTFS keeps a backup boot sector at the volume end (4.0) or middle (3.x);
  recovery probes that aim at the partition end or middle land past the real
  partition and fail, so that recovery and the backup check are lost.
- A card swapped for another whose boot sector and serial match is taken by the
  file system as the same volume (the generic behaviour, as with floppies).
- Without a switch event two cases are taken as the same card: a card with
  the same CID and capacity on a broken card-detect line, and a swap faster
  than the 500 ms sampling of `SdPoll` in which no command fails during the
  swap. Old cached writes then land on the new card. This is the same-serial
  limit at the card level. A compare of the card's sector 0 and EBR chain with
  the cached card table on same-card events is an optional second identity.
- Disk Administrator writes the layout through the disk class; creating or
  deleting a window is refused with 7/27/00 and the README warns not to use
  it on a card slot. A guest leg records what the disk class does after the
  refused write.
- GET_DRIVE_GEOMETRY and tools show the virtual disk, not the card.

**Tests.**
- Host tests in `tmedchange`: a modelled fixed-disk class driver that resends
  any SRB whose status the real one retries on a non-removable device (6/28/00
  up to four times and the bare CHECK CONDITION without sense). Cases: a
  write queued, running, dispatched before the change but queued after it,
  and reported by the target itself (a write that finds a swap before
  `MscVirtMediaChange`, and a new card initialised before an old-generation
  write runs); a whole-disk read of window sector 0 before the verify, then
  an old-dispatched write (the stated hole, pinned); pass-through never
  opens a window; `SdRestoreReset` with the same CID and queued writes on a
  placeholder slot (every write reaches the card once, no generation bump,
  reason SAME) and with a different CID (bump); one failed init followed by a
  success with the same CID loses no write (unidentified, no bump) and an
  identity still unknown after the limit counts as absent. Tests cover
  all three ends of an episode: a known identity, the deadline, and a
  switch event. The reason and the identity test are mutation-checked; a poll-driven init that succeeds at 4 s
  with the same CID loses no write and another slot is served during the
  hold; a 9x `tblkvirt` test of an insert whose
  first init fails and later succeeds (still registered, the post-init signal
  kept); a read of sector 0 queued after the
  bump but dispatched earlier opens the window early (pinned); with `MaxPartitions` = 0 the slot reports the target's RMB
  and section 4 applies. Each case checks that nothing reaches the new card;
  the fence, the status mapping and the target-report mapping are each
  mutation-checked.
- Host tests in `tblkvirt` and `tmedchange`: table generation for 1, 2, 4, 5
  and 24 windows (MBR and EBR chain parse back to the same windows, the
  signature is stable and differs per slot, the EBR sectors are read-only);
  the card table rules (boot sector as sector 0, valid and invalid entries,
  extended chain bounds and loops, type EE, more than `Parts` partitions,
  failed read of sector 0 or an EBR); mapping and the 5/21 sense; every
  command of the list in virtual-disk terms; the write gate (unformatted,
  FAT32, window sector 0 change, size, the latch on a write and on VERIFY at
  or past the end, the read-only larger-than-`W` window); the no-card
  answers; insert, removal and replacement sequences with the unit attention,
  and a card replaced while a write is queued. Each guard is mutation-checked.
- Guest legs (owed): the premise reading above on real hardware for NT 3.1; a
  FAT16 volume in window 3 with all windows type 0x07; legs (1) to (8) of
  "Start empty, then insert" (replacement while mounted included);
  Disk Administrator delete-a-window refused and the windows still working;
  format refused on a FAT32 card with nothing written; the letters at the
  default and at 24 on a machine with a CD-ROM.

## 5. Plug and Play on 2000, XP and XP x64

WINUSB's `wdmmain.c` and `wdmbus.c` arrive whole and are reduced to:

- **Function devices of PCI functions.** `PLATNT.INF` lists the Intel LPSS
  I2C functions (`PCI\VEN_8086&CC_0C80`), the SD readers (`PCI\CC_0805`,
  Realtek `PCI\VEN_10EC&DEV_xxxx` of `rtsxpci.c`'s table), so that the host,
  not another driver, owns them; their START_DEVICE only records the
  function as started, once the PCI bus driver below has completed its
  START_DEVICE with the function's resources. The modules are not started per
  function: they keep global state and find their hardware themselves, by
  configuration space, as on NT 3.x. The host's start runs on the worker
  behind a barrier: when the root device `ROOT\PLATNT` has started, the
  worker runs the scan of `platscan.c` once every candidate function in
  configuration space (the classes and ids the INF lists) has a started
  `platnt` devnode, or 30 seconds after the root start, whichever is first.
  The scan probes only functions whose `platnt` devnode has started; a
  function driven by another service never starts under `platnt` and is never
  touched. Then `I2cHidInit` runs, which also finds the ACPI-only I2C
  controllers. A function that starts after the barrier is not used until
  the next boot (logged). Tested: root first, functions first, and a
  function bound to another driver.
- **Controllers that are not PCI functions.** `I2cHidInit` also maps the
  I2C controllers that the firmware shows only in ACPI (`AcpiScan`) and the
  fixed AMD FCH controllers (`AmdFixed`); `SmbusInit` probes the SMBus
  functions of bus 0. So the INF also lists those ACPI ids (`INT33C2`,
  `INT33C3`, `INT3432`, `INT3433`, `80860F41`, `808622C1`, `INT3446`,
  `INT3447`, `AMD0010`, `AMDI0010`, `AMDI0510`, as `i2chid.c`'s table) and the
  SMBus class (`PCI\CC_0C05`), and the barrier counts them: their candidates
  are the devnodes present under `Enum\ACPI` with those ids and the SMBus
  functions in configuration space. The two scans run only when every
  candidate has started under `platnt` (or at the 30-second limit, with the
  ones not started left out: the host passes `I2cHidInit` and `SmbusInit` a
  list of the controllers it owns through `OsGetConfig`-style settings it
  fills before the call, `I2cOwned` and `SmbOwned`, which an adaptation commit
  of `i2chid.c` and `smbtp.c` reads to skip the others; tested with one
  controller owned by another driver).
- **Stop and remove.** The modules keep global state and have no
  per-function remove. So QUERY_STOP and QUERY_REMOVE of a started function
  are refused (as WINUSB refused them for a controller in use); Disable takes
  effect at the next boot. These are built-in functions of the system board,
  not hot-pluggable; the INF marks them not removable. A SURPRISE_REMOVAL of
  one (only a hot-plug bridge could cause it) stops the worker and with it
  every module, logs it and asks for a restart; no per-function exclusion is
  attempted. At system shutdown the worker stops first, then
  `I2cHidShutdown`, then the devices.
- **Power.** On a system sleep (S1-S4) the worker is paused before the
  devices power down and the poll stops. WINUSB's NT modules have no resume
  path (`I2cHidShutdown`, `i2chid.c` 1742-1761, marks devices dead and
  `I2cHidInit` does not revive them, 1386-1388; `SdCardChanged`, `sdcard.c`
  494-496, only forces a poll). So adaptation commits, each with its own host
  test, add resume entries:
  - `i2chid.c`: `I2cHidSuspend` (input released, devices kept) and
    `I2cHidResume` (each kept device's controller and HID descriptor set up
    again and its input added back; a device that no longer answers is
    removed);
  - `smbtp.c` (with `smbus.c`): `SmbusSuspend`, called with the worker
    paused, which waits for a transfer the last `SmbusService` pass started
    to finish (or times it out and resets the host as `smbus.c` does after a
    failed transfer), gives back the AMD semaphore, the selected port and the
    IMC hand-off and the Intel INUSE semaphore, and releases the pads'
    input; and `SmbusResume`, which sets each host up again, switches each
    kept pad to SMBus again as at its first start, and adds its input back
    (a pad that no longer answers goes back to PS/2 as when it stops
    answering). Tested with a suspend between a transfer's start and its
    collection;
  - `sdhci.c` and `rtsxpci.c`: `SdhciResume` and `RtsxPciResume`, which set
    each reader up again as its probe does, without new targets;
  - `sdcard.c`: `SdResume`, which runs the reset lifecycle (`SdBeginReset`,
    `SdRestoreReset`, `SdEndReset`) on every card and then calls
    `MscVirtMediaChange` whatever the card's state, so a card kept, removed
    or replaced during the sleep is read again from scratch. When the restore
    fails, `SdResume` does not leave the card resetting (`SdEndReset` with a
    failure keeps `Resetting` set, `sdcard.c` 564-571): it clears
    `Resetting`, `Ready` and `Present`, so the next poll sees a card
    inserted and initialises it from the start; tested with an initialisation
    that fails once and then a card reinserted.
  Before sleep the host calls `SmbusSuspend` and `I2cHidSuspend`. On wake
  it calls `RtsxPciResume`, `SdhciResume`, `SdResume`, `SmbusResume` and
  `I2cHidResume`, then lets the worker run. Tested on the host with fakes (a
  pad and a card kept across a suspend; a card replaced during it), and in a
  guest later.
- **The bus.** A root device `ROOT\PLATNT` (made by `platinst.exe`, as
  WINUSB's `usbinst` made `WINUSB\Bus`) enumerates the children
  `PLATNT\Keyboard`, `PLATNT\Mouse` and `PLATNT\Disk&...`, with private
  hardware ids and no compatible ids, as WINUSB's (`wdmbus.c` 1098-1140).
  `PLATKBD.INF` and `PLATMOU.INF` (Keyboard and Mouse classes) install
  `platnt` as the function driver of those children, with `kbdclass` and
  `mouclass` above it as the classes' upper filters, as WINUSB's generated
  `winukbd.inf` and `winumou.inf` did (`src/nt/build/mkinf.py` 131-144);
  the function device answers the port IOCTLs.
- **The PS/2 filter.** `platinst /ps2` adds `platnt` to the `i8042prt`
  mouse's `UpperFilters` (`wdmps2.c`).

  The bus and filter installation via `platinst` is superseded by record 0004
  [section 6](0004-split-by-function.md#6-install-and-removal) and
  the maintainers' decisions in [section 10](0004-split-by-function.md#10-decided-by-the-maintainers).

## 6. Builds

The `free/host/nt/` image folders below are superseded by record 0004
[section 6](0004-split-by-function.md#6-install-and-removal) and
the maintainers' decisions in [section 10](0004-split-by-function.md#10-decided-by-the-maintainers).

- **NT 3.1 to 4.0 (x86):** MSVC 6.0 with the NT 4.0 DDK: `cl` with the DDK's
  defines (`-Gz -Zp8 -D_X86_=1 -Di386=1 -DSTD_CALL ...`), `link -driver
  -subsystem:native,3.10 -entry:DriverEntry@8` against the DDK's
  `ntoskrnl.lib` and `hal.lib`; `src/host/nt/build.cmd nt4`. After the link,
  the imports are checked against the list of exports NT 3.1 has (WINUSB's
  rule, `ntos.c` head).
- **2000 and XP (x86), XP x64:** the Windows Driver Kit 7.1 (`WinDDK71`),
  `wxp` x86 and `wnet` amd64 environments, `-DUSB_WDM=1`; `build.cmd w2k` and
  `build.cmd x64`. The x86 image is checked to import nothing Windows 2000
  lacks; it serves 2000 and XP.
- Images under `free/host/nt/nt3-4/`, `free/host/nt/w2k-xp/`,
  `free/host/nt/xp-x64/` with `SHA256.TXT`.

## 7. Load and install

The `PLATNT.INF` and `platinst` procedures below are superseded by record 0004
[section 6](0004-split-by-function.md#6-install-and-removal) and
the maintainers' decisions in [section 10](0004-split-by-function.md#10-decided-by-the-maintainers).

- **NT 3.1 to 4.0:** a system-start kernel service `platnt` (`Start=1`,
  `Group=Pointer Port`, so it loads before `kbdclass` and `mouclass`
  connect). Installed by `PLATNT.INF` `[DefaultInstall]` (NT 4.0's SetupAPI)
  and by `PLATNT.REG` with copy instructions for NT 3.x. `kbdclass` and
  `mouclass` take the host's port devices as further ports
  (`ConnectMultiplePorts=1` in their `Parameters`, as WINUSB set it).
  `i8042prt` stays enabled unless the user chooses the PS/2 touch pad path
  (the INF's second section sets `i8042prt` `Start=4`, and the host's `Ps2`
  setting then serves the i8042). Settings in `Services\platnt\Parameters`:
  `I2cHid`, `Ps2`, `Ps2Touchpad`, `SmbTp`, `PciReloc`, `Sd`, `LogLevel`.
- **2000, XP, XP x64:** section 5's INFs and `platinst.exe` (`/install`,
  `/ps2`, `/remove`). Uninstall: `platinst /remove`, then the devices'
  drivers back to Windows' own.
- **Coexistence:** the host does not run beside WINUSB's `winusbnt.sys` or an
  RDC USB driver that serves the same functions: one driver per PCI function
  (the INF match decides on 2000/XP; on NT 3.x/4.0 the host leaves a function
  alone whose `Services` entry another driver claims, as `ntps2.c` already
  leaves the i8042 to `i8042prt`).

## 8. Tests

- **Host tests** (MSVC 6.0 console, on the build machine): the modules'
  `tptp.c`, `tps2pad.c`, `tsmbtp.c`, `taml.c` built through the same staging
  tree record 0001 defines for the 9x line (a script that lays out the
  modules and the host's headers under WINUSB's paths from a mapping file,
  so the tests build unedited), plus a header-contract check: a file that
  declares every prototype of section 2 exactly as WINUSB's headers do,
  compiled against the host's reduced headers. `hidparse.c` and `hidin.c`
  with the report descriptors of a keyboard, a mouse, a precision touchpad, a
  touch screen and a pen. `blkvirt.c` against a fake target and a fake
  `ntscsi.c` side: concurrent submission from two threads, CHECK CONDITION
  with and without a sense buffer, REQUEST SENSE, media change giving UNIT
  ATTENTION once and one `OsScsiMediaChange` call, a media change with writes
  queued (none reaches the target), detach with SRBs queued
  (all complete, none reach the next target), slot reuse, shutdown drain.
- **Build checks:** every image links with no undefined symbol; the NT 3.x
  image imports only the allowed list; the x64 image builds clean at `/W3`.
- **Guest** (later, asked for separately): NT 4.0 and XP in QEMU with the
  QEMU models carried here (I2C HID, SMBus pads, PS/2 pads) and QEMU's
  `sdhci-pci`, including a card replaced while its volume is mounted.

## 9. Order of work

1. The staging-tree script and header-contract check; the modules' host
   tests build.
2. Arrival commits (whole files), then reductions: `ntos.c` (with the x64
   adaptation), headers, `ntmain.c`, `platutil.c`, `platscan.c`,
   `hidparse.c`, `hidin.c`, `ntinput.c`: touch pads and I2C HID on NT 3.1-4.0.
3. `ntscsi.c`, `blkvirt.c` with its host tests: the card readers on NT
   3.1-4.0.
4. The WDM files, `wdmps2.c` and the INFs: 2000, XP, XP x64.
   [Record 0004](0004-split-by-function.md#6-install-and-removal) replaces
   the NT installer originally planned here with per-driver INFs.

## 10. Decided by the maintainers

1. **`aml.c` under MSVC 6.0.** Its lines with `ULL` constants (38) are
   rejected by MSVC 6.0. One commit of its own writes them with a cast
   (`(ULONGLONG)0xFFF`), with its reason in the commit and in
   `common/winusbnt/README.md` (maintainers' decision).

## 11. Questions

1. **Overlap with rdc-usb-windows.** It carries `ntos.c`, `ntmain.c` and other
   OS-side files of WINUSB 1.4 adapted to its own contract. This host carries
   its own copies so that it stays independent of the USB stack. Proposed as
   is.
2. **Name.** `platnt.sys`, service `platnt`. Proposed as is.
