# NT host guest checks

Replaced: SD card readers live in rdc-mmcwin. The SD card reader readings,
findings and test rows in this record are history; the code they read was
removed from this repository.

The NT 4.0 SP1 NTFS teardown stop (STOP 0xA, seen in 1 of 4 runs) is a
known issue of that system with the SD placeholder that read it, kept here
with the readings.

The maintainer's decision for `wt/nthost` is "Fix P1/P2, record P3, merge".
This is an exception to the every-Low-before-merge rule for this branch
only. These P3 findings came from reading the code. Each needs a guest
reading to establish what happens through the installed driver or records
the disposition of a fix.

| Location | Scenario | Guest reading or disposition |
|---|---|---|
| `src/host/nt/blkvirt.c:275` | A class device releases its claim with pass-through or internal eject queued. The claim drain also completes those requests with NO DEVICE although the target is still attached. | Queue an independent control request across a class release and record its completion and target state. |
| `src/input/ps2nt/ntps2.c:892` | A pad starts reporting immediately after its F4 ACK. The give-back drain can mistake FA, FE or FC motion bytes for replies and lose alignment of the first packet. | Capture the first packet and the input events during PS/2 hand-back. |
| `src/i2c/i2chidnt/i2cctrl.c:1102`, `src/common/winusbnt/aml.c:781` | With an ownership list and `I2cHidAml=0`, the raw scan cannot resolve a ResourceSource path. An owned pad at a firmware-described address outside the usual probes may be lost. | Boot with both settings and record the controller route and whether that HID is found. |
| `src/storage/rtsxpcint/rtsxpci.c:2090`, `docs/design/0002-nt-host.md:205` | A transient Realtek wake failure detaches the target. A later wake republishes it, so another target can take its previous slot while the reader is down. | Observe slot identity and class-device behavior across a failed wake and recovery. |
| `src/host/nt/test/hosttest.py:45`, `docs/design/0002-nt-host.md:216` | Separate module fixtures stub adjacent layers. They cannot establish the integrated ordering of reader restore, card restore, input restore and worker release. | Trace the order on a guest wake with a queued write and changed media. |
| `src/input/ps2nt/ntps2.c:518`, `src/input/ps2nt/ntps2.c:591` | With a polled keyboard and IRQ12 connected, keyboard LED and typematic commands run under AUX interrupt synchronization. The ACK loop can stall for 100 ms per read there. | Delay the keyboard ACK and measure interrupt and input latency with the AUX port interrupt-driven. |
| `src/common/winusbnt/pcibar.h:14`, `src/storage/rtsxpcint/rtsxpci.c:2074`, `src/storage/sdhcint/sdhci.c:434`, `src/i2c/i2chidnt/i2cctrl.c:1701` | A hot-plug bridge can reuse a saved BDF during sleep. Wake may restore the previous function's BAR and enable decoding if the replacement's BAR is clear. | Trace reads and writes at a reused BDF through sleep, resume and PnP rediscovery. |
| `src/common/winusbnt/aml.c:907`, `src/common/winusbnt/aml.c:918` | A PCI_Config region defined on the root bridge itself can fail address resolution because the lookup expects a downstream device. | Run a guest with a root-bridge PCI_Config field and record the resolved address or evaluation failure. |
| `src/i2c/i2chidnt/i2cctrl.c:1258` | AmdFixed can probe an AMD fixed base hidden by firmware when no ACPI controller registered that address and the ownership setting permits it. | Boot with a firmware-hidden base and record its owner and whether the attempted MMIO is safe. |
| `src/smbus/smbtpnt/smbus.c:132`, `src/smbus/smbtpnt/smbus.c:449`, `src/smbus/smbtpnt/smbus.c:771` | Firmware and the driver can contend for the FCH CD6/CD7 index pair. A timed-out transaction can retain the hand-off, leaving the IMC asleep until the original decode and idle status return. | Trace the index accesses and IMC sleep/wake hand-off through suspend and a failed decode or stuck transfer. |
| `src/input/ps2nt/ntps2.c:473`, `src/input/ps2nt/ntps2.c:772` | Releasing held AUX bytes after re-arm can splice the tail of an old packet into the first packet in the restored protocol. | Capture AUX bytes and translated input across re-arm with an old partial packet outstanding. |
| `src/smbus/smbtpnt/smbus.c:433`, `src/smbus/smbtpnt/smbus.c:791`, `src/smbus/smbtpnt/smbtp.c:1464`, `src/smbus/smbtpnt/smbtp.c:1478` | Firmware reacquires Intel INUSE after the restore probe releases it and holds it through the pad's startup transfer. The busy timeout can free an SMBus-only pad after the direct scan has finished. | Trace INUSE, the startup transfer and input availability through wake on a guest with an SMBus-only pad. |
| `src/host/nt/ntscsi.c:892`, `src/host/nt/ntscsi.c:1016` | A claimed slot rejects SYNCHRONIZE CACHE, MODE SELECT, VERIFY, SEND DIAGNOSTIC and vendor commands from user-mode pass-through. The reviewed gate refused kernel pass-through from a sibling partition. V1 authorizes a sibling of a known claimant on the same driver. | On an NT 4.0 guest, trace user-mode requests through disk.sys and kernel requests through a partition device. Record the requestor mode and whether the port can identify the claimant and sibling. |
| `src/host/nt/ntscsi.c` | Inspection of retail NT 3.1, 3.5 and 3.51 kernels, including their final service packs, shows that the legacy locked-page mapper requests fatal PTE allocation without testing MDL_MAPPING_CAN_FAIL. NT 4.0 RTM, SP3 and SP6 test that flag. The port uses fallible cached page aliases for locked MDLs on NT 3.x. | On NT 3.51 and 4.0, run class reads and writes that span noncontiguous locked pages and verify BUSY recovery when mapping fails under PTE pressure. |
| `src/i2c/i2chidnt/i2cctrl.c:1996`, `:2052`, `:2090`, `src/i2c/i2chidnt/i2chid.c:547` | PCI decoding returns after the eight worker attempts have expired and the retained HIDs have been freed. A second wake can restore the controller with no HIDs left to restart. | Delay decode beyond the retry budget and record whether a second sleep/wake without reboot restores input. |
| `src/host/nt/blkvirt.c:289`, `:595`, `src/host/nt/ntscsi.c:825` | A legacy RELEASE or REMOVE completes synchronously with BUSY during a command or drain. The old claim remains, so a later exclusive claim can still return BUSY after the slot goes idle. | Trace retail class2 release during teardown, including a release sent immediately after command completion, and record whether the class driver reissues it. |
| `src/host/nt/ntscsi.c:371`, `:407`, `:817`, `src/host/nt/blkvirt.c:289` | A concurrent command or drain can make a claim fail with BUSY during class initialization or rescan, or leave a stale claim after release. NtScsiShutdown ignores the result and depends on the worker and drain completions having stopped first. | Trace class2 ScsiClassClaimDevice and classpnp on installed drivers for retries, disk creation and stale claims. Trace worker join and completion ordering before shutdown. |
| `src/common/winusbnt/aml.c:906`, `:962` | A SystemMemory OperationRegion over PCIe ECAM can reach an unowned function's configuration outside the PCI_Config BDF check. The gate observed the read path. Authority is checked per field, and the address policy still permits firmware memory outside inventoried controller ranges. Routed SystemMemory writes use the same range policy. | Trace a firmware ECAM read and check which ranges the guest reports and guards. |
| `src/storage/sdcard/sdcard.c:394`, `:727`, `:746` | A card with working detect that never initializes is retried after each two-second backoff. Each attempt can hold the shared worker through the ACMD41 timeout. Wake during backoff returns SD_ETIMEOUT from SdRestoreReset and defers recovery to a later poll. | Measure worker latency with a persistently failing card and trace wake within two seconds of a failure through the next eligible poll. |
| `src/i2c/i2chidnt/i2cctrl.c:1310`, `src/common/winusbnt/aml.c:2518`, `:2542` | `AmlBeginRestricted` can return FALSE (a frame already active) and both callers ignore it; the paired `AmlEndRestricted` would then pop the caller's frame. Latent: the scopes are stack locals today. | None; code inspection only, kept for the next change to the scopes. |
| `src/host/nt/ntscsi.c:1010` | PREVENT sent through pass-through on a still-unclaimed slot can run before the class claims it; the application's later ALLOW is then denied and the latch stays set until class2 sends ALLOW or the media or reset state changes. The window is narrow. | Send PREVENT during class initialisation of a card reader and read the eject result afterwards. |
| `src/i2c/i2chidnt/i2chid.c:381`, `:391` | If the pad answers the presence read but `Probe` fails to read its descriptor, the candidate is not un-prepared, so its power and reset stay on, unlike the NACK path. | Use a pad that answers but returns a bad descriptor; check its power and reset state afterwards. |
| L1 / P3 (split L3), `src/host/nt/padif.h:15`, `src/i2c/i2chidnt/i2cbus.h:51`, `src/i2c/i2chidnt/i2cctrl.c:1727` | The pad and I2C provider reference counts are bookkeeping. The images never unload and an open table holds a file reference. Any future unload path must check outstanding references. | Both headers document the lifetime. Exercise any future unload path with an open pad or I2C table. |
| L2 / P3 (split L3), `src/host/nt/padif.c`, `src/host/nt/i2cif.c:13`, `src/i2c/i2chidnt/i2cbus.h:56` | Exact Version equality rejects a pad or I2C table with a bumped version even if the requested prefix fits. | Both contracts define Version as the major number. Append compatible fields by increasing Size. Exercise older clients with the first provider that appends fields. |
| L3, `src/input/ps2nt/ntps2.c:842`, `:1069` | After a failed take-over and restore, each PS/2 worker pass can retry reset and setup under the aux mutex without a backoff. Add backoff using the same timing pattern as the SMBus GiveBackFailedAt retry and log the failure once. | Make the pad stop replying during restore and measure retry spacing, time holding the aux mutex and worker delay. |
| L5, `src/host/nt/test/tpadif.c`, `src/smbus/smbtpnt/smbtp.c` | The fixture drives give-back through Suspend and Resume, which NT 3.1-4.0 never calls. Exercise the installed path from Failed or StartPad through QueueGiveBack and RestartPad to the Ps2GiveBack hook. | Trace the hand-back and restored input after persistent polling failures. |

The stale host-test totals and case tables identified in the same pass
were corrected under R14.

## Split input and I2C

| Location | Scenario | Guest reading or disposition |
|---|---|---|
| P3 (L1, follow-up L2), `src/host/nt/img_smb.c`, `src/host/nt/ntservice.c` | If platps2 is configured but never runs (Start 3, unreadable service key, missing or unreadable Start, or failed DriverEntry), both automatic discovery and the explicit SMBus probe stay held for the boot. With i8042prt disabled, the pad and the i8042 keyboard have no driver. A running platps2 that reports it is not driving an aux device releases only the explicit probe. A Start value of 3 for i8042prt also holds automatic discovery. | With i8042prt disabled, boot with an unavailable platps2 and verify that both probes stay held with and without an explicit SMBus address. Repeat with either PS/2 service set to demand start and observe input before and after starting it. |
| P3 (L4, late platps2 start), `src/host/nt/img_smb.c`, `src/smbus/smbtpnt/smbtp.c` | With platps2 absent at boot and i8042prt disabled, platsmb can attach the pad on SMBus. Installing and manually starting platps2 without a reboot can then enable PS/2 reporting. Notification triggers hand-off, but TakeOver finds the SMBus address already known and refuses, so PS/2 reset and setup restore reporting while SMBus still reports. This requires a non-standard start without reboot. On NT 3.1-4.0, mouclass normally does not connect to the newly started port. | Trace hand-off refusal and both report paths after a manual start. Install platps2 and reboot for the normal hand-off. |
| P3 (L5), `src/host/nt/ntmain.c:304`, `src/host/nt/img_i2c.c:17` | Each image runs its own BootWaitMs pass. The I2C provider only services wake retries, so its default pass adds idle time during startup. | PLATI2C.REG and PLATI2C.INI set BootWaitMs to 0. The common loop still sleeps 100 ms on its first pass. Time startup with all four split input and I2C images installed. |
| P3 (L6), `src/host/nt/platscan.c:19` | Split plati2c always allows the usual fallback addresses on eligible controllers. The combined host can skip them with I2cHid=2. | Documented on the I2C user page in the platform repository (`docs/using/plat-i2c.md`). Time discovery on a controller with no responders if guest data is needed. |
| P3 (L7), `src/host/nt/img_hidi.c:18`, `src/host/nt/img_i2c.c:23` | With plati2c absent, plathidi retries the provider lookup on every service pass. | The HID image logs the missing interface once. The fixture covers retry, failed-start close and stop-before-close. Boot with plati2c absent and verify the log and input behavior after installing the provider. |
| P3 (hidden P2SB), `src/i2c/i2chidnt/gpio.c`, `src/host/nt/ntos.c` | On NT 3.5 through 4.0, HalSetBusDataByOffset can refuse the write to offset 0xE1 because a hidden P2SB reads as PCI_INVALID_VENDORID. A failed unhide leaves the bridge hidden and GPIO polled. The host fixture models the NT 3.1 raw configuration port path. | On a guest with the bridge modeled or on a board with hidden P2SB and no SBRG, record the write result, vendor ID, BAR and GPIO polling on NT 3.1, 3.5, 3.51 and 4.0. |
| P3 (P2SB aperture), `src/i2c/i2chidnt/gpio.c`, `src/host/nt/platclaim.c` | The hidden path claims 16 MB at 0xFD000000 before reading the BAR. Apollo Lake and Gemini Lake normally use 0xD0000000, so the driver rejects that BAR and polls. The 0xFD000000 claim stays in the resource list for the boot after any mismatch or unreadable BAR and can conflict with another driver's claim. | Record the BAR and retained resource claim on Apollo Lake or Gemini Lake, and test another claimant in 0xFD000000-0xFDFFFFFF after rejection. |
| P3 (L5, SMBus override with a PS/2 mouse), `src/smbus/smbtpnt/smbtp.c:1160-1163`, `src/smbus/smbtpnt/smbtp.c:1218-1221`, `src/host/nt/img_smb.c:71-89` | With a plain PS/2 mouse on the aux port and a separate SMBus-only pad, the combined `platnt` image (`Ps2=2`, `i8042prt` disabled) refuses take-over because the mouse is neither Synaptics nor ELAN. The explicit `SmbusTouchpad` override now stays held, so the mouse remains on PS/2 and the SMBus-only pad stays undriven. The split `platps2` and `platsmb` images also hold the override after refusal. Both fail safe. | Guest reading needed. Boot with the mouse attached and an explicit SMBus address and record the refused take-over, held override and input from both devices. Repeat with no aux device to check that the override probes the pad. |

## Split boot images

| Image | Scenario | Guest reading needed |
|---|---|---|
| `src/host/nt/inf/PLATSD.REG:10`, `src/host/nt/ntscsi.c:95` | Boot NT 3.1 from `atdisk` IDE and from a SCSI miniport, and boot NT 4.0 from `atapi` and from a SCSI miniport. Use a partitioned card and check with the platsd tag absent from, then appended to, the existing `SCSI miniport` list. | Confirm the effective tag order from the guest reading, including how unlisted tags sort. On stock NT 3.1 IDE, confirm that `atdisk` in `Primary disk` keeps `Harddisk0` in both runs. Record the port and Harddisk numbers, assigned drive letters and whether the intended boot volume is used. Trace port creation before disk class initialization. |
| `platsd.sys` | Disk class binding | Record inquiry, claim and partition enumeration for an SDHCI reader booted with media and with an empty slot. Check reads and writes through the mounted partition. |
| `src/host/nt/ntmain.c:115`, `src/host/nt/img_sd.c:63` | Shut down with a mounted, dirty FAT volume on the SD card. | On the next boot, run CHKDSK, check that the volume is clean and verify the last written file contents. |
| `platsd.sys` | Card replacement while a volume is mounted | Swap two distinguishable card images with the volume mounted. Trace volume verification, UNIT ATTENTION and the disposition of queued writes. |
| `src/host/nt/inf/PLATREL.REG:10` | Guest reading of `ServiceGroupOrder\List` on retail NT 3.1, 3.5, 3.51 and 4.0. `Boot Bus Extender` may be absent. | Record the list and whether any group precedes `SCSI miniport`. Trace platrel relative to the boot miniports and system-start PCI consumers. Record the BAR and bridge windows before and after the move, and repeat with the service disabled. |

### Legacy SD placeholder

Use disposable card overlays. Except where listed otherwise, check retail
NT 3.51 and 4.0. Record mount results, letters, sense codes and the card
sectors changed by each write or repair test. For insert, swap and removal
record verify calls, popup count and text, and event log entries. For
removal and swap require no bugcheck, popup loop, or write to the new
card beyond its own mount. Record sectors written by that mount.

| Guest leg | Evidence to collect |
|---|---|
| NT 3.1 premise on real hardware | Compare RMB=1 and RMB=0. Record partition devices and drive letters at boot and after assignment, and mount and read FAT16 in window 3. |
| FAT16 in window 3 with all entries type 0x07 | Boot and mount the FAT16 volume, then read it through the assigned letter. The earlier static-image FAT16 leg used type 0x06 for that window. |
| Empty boot, then FAT16 insert | Open every empty window letter to establish RAW mounts, insert the card, reopen and read. Record whether a restart is needed. |
| Empty boot, then NTFS insert | Repeat the RAW-mount sequence with NTFS. Record whether a restart is needed. |
| FAT16 to NTFS swap | Swap a mounted FAT16 volume for NTFS and record remount or restart with the fixed-disk fence. |
| Removal with open volume and reinsertion | Confirm access fails and no write reaches the slot while empty. Reinsert and check mount and read. |
| Replacement in mounted window 2 | Test FAT16 and NTFS with the file-system cache active. Verify that old cached data cannot be written to the replacement during remount. |
| Swap during large copy to window 2 | Test FAT16 and NTFS. Compare the replacement overlay before and after. Identify any writes from the new volume's own mount. |
| Swap within one second of writing a small file | Test FAT16 and NTFS with dirty pages waiting on the lazy writer. Compare the replacement overlay before and after as in the large-copy leg. |
| Standby and resume during a copy | Run on an NT 4.0 system with an OEM APM HAL if available. Record unsupported systems as not applicable. Check file contents and run chkdsk. |
| Same-card target reset during a copy | Inject a reset through `SdBeginReset` and `SdRestoreReset`. Record how the reset was injected, verify the copy, and check that chkdsk is clean. |
| Removal wait and dirty card at boot | Measure the interval from closing files to the final writes under load. Boot with a FAT16 card previously pulled dirty and record autochk, any latch, and the overlay changes. |
| Disk Administrator | Record whether it opens without a repair or signature prompt. Delete a window and commit against a disposable overlay, record the refused write and check that all windows still work. |
| FAT32 format refusal | Attempt formatting and confirm no sector on the card changes. |
| Formatting a mounted FAT16 card | Run NTFS quick format, NTFS full format and FAT format on separate overlays. Diff the sectors written before refusal or latching. Record whether the full format's VERIFY pass latches before any write. |
| XP-formatted NTFS | Try mount and chkdsk on NT 3.51 and 4.0 before and after SP4. Check the card overlay for unexpected writes. |
| FAT16 hidden sectors | Use the card's own hidden-sector value in windows 0 and 3. Mount and run `chkdsk /f`, then compare the boot sector byte for byte. |
| FAT16 and NTFS repair | Run `chkdsk /f` on each file system. Record whether repair reaches the window latch, including on an NTFS backup-boot-sector probe, and what it writes before and after. |
| CD-ROM and letters | At the default of 4 and at 24 windows, record drive letters, type and device name in the clean boot and with the card reader. Include the CD-ROM in both snapshots. |

Recorded readings (retail NT 4.0 SP1, SDHCI with 4 windows):

| Leg | Reading |
|---|---|
| Empty boot, then FAT16 insert | Windows 1 and 2 mount FAT, windows 3 and 4 stay RAW, payload verified, `chkdsk` 0, no popup, no restart. Only last-access-date bytes change. |
| Empty boot, then NTFS insert | The volume mounts and `HELLO.TXT` opens, plain tool and `cmd` alike, with the IDE and `MaxPartitions` 0 controls unchanged. The driver marks a window for verify only for a request in flight at a medium change. These readings come from a kit in which a partition window's own sector-0 read could not yet retire that mark, so the retire is not observed here; a reading on the corrected driver is owed. Concurrent opens of windows 3 and 4 during the mount do not mark window 2. |
| FAT16 to NTFS swap | Window 2 remounts as NTFS. The "Wrong Volume" popup for the old volume appears once and is genuine. The only card writes are the NTFS mount's own metadata (`$LogFile`, MFT records 24 and 25, root index buffers, one FAT last-access date). |
| NTFS to FAT16 swap during a large copy, and within one second of a small write | The copy fails with error 1006, window 2 remounts as FAT with the new card's own content, `chkdsk` 0, no popup, no bugcheck, and no write from the old volume reaches the new card. |
| Reset to a fresh card image mid-run, then copy (leg 8, rebuilt reset image) | Install and run exit 0, `chkdsk` 0, no bugcheck, no popup. Both payloads verify, the final card image matches the reset payloads, windows 1 and 2 mount FAT. |

Recorded readings (retail NT 3.51, SDHCI with 4 windows):

| Leg | Reading |
|---|---|
| Empty boot, then FAT16 insert | Windows 1 and 2 mount FAT, windows 3 and 4 stay RAW, payload verified, `chkdsk` 0, no popup, no bugcheck and no tool crash. |

Recorded readings on the corrected driver (opener retire by CDB LBA, debug level 3; NT 4.0 SP1 and NT 3.51):

| Leg | Reading |
|---|---|
| NT 4.0 empty boot, then FAT16 insert | Exit 0, `chkdsk` 0, no popup, no bugcheck. |
| NT 4.0 NTFS to NTFS | Window 2 mounts NTFS and `HELLO.TXT` opens, no popup, no bugcheck, `chkdsk` 0. The mount's writes are the same 49 sectors as before the fix (12 outside the rig's mount-write list, the existing rig flag), so the leg's own exit is 1 for that flag alone. |
| NT 4.0 FAT16 to NTFS, then NTFS to FAT16 swap during a copy | Phase 1 shows the one genuine Wrong Volume popup and the same 49 NTFS mount sectors. Phase 2 copy fails with 1006, window 2 remounts as FAT with the new card's content (the single retried volume read is the one accepted case), no popup, no bugcheck, `chkdsk` 0, exit 0. |
| NT 3.51 empty boot, then FAT16 insert | Exit 0, `chkdsk` 0, no popup, no bugcheck. |

Recorded readings on the same corrected driver, second round (debug level 3; NT 4.0 SP1 and NT 3.51):

| Leg | Reading |
|---|---|
| NT 4.0 and NT 3.51 FAT16 insert with a window read in flight (leg 7) | The log shows "pending verify set" once and "pending verify cleared by opener" once, and no mounted volume marked. Windows 1 and 2 mount FAT, `chkdsk` 0, no popup, no bugcheck. The opener retire is exercised in a guest on both systems. |
| NT 4.0 NTFS to NTFS | Exit 0, `chkdsk` 0, no popup, no bugcheck. The 49 mount sectors (13 metadata, 36 `$LogFile`) are all counted as mount writes. |
| NT 4.0 reset to a fresh card image mid-run, then copy (leg 8, test reset image) | Exit 0, `chkdsk` 0, no popup, no bugcheck, both payloads verify and match the final card image. |
| NT 4.0 FAT16 to NTFS, then NTFS to FAT16 swap during a copy | Phase 1: the one genuine Wrong Volume popup, the 49 NTFS mount sectors. Phase 2 ended in STOP 0xA, see the known issue below. A run of the same legs on the same driver (same kit, same debug level) had completed without it in three of four runs. |

Known issue on NT 4.0 SP1: the NTFS to FAT16 swap during a large copy can end
in STOP 0xA (IRQL_NOT_LESS_OR_EQUAL, address in `ntoskrnl.exe`, raised at
SYNCH_LEVEL from a worker thread running `Ntfs.sys` code a few seconds after
the reinsertion, after the leg's own checks had finished). The stack is NTFS
tearing down the invalidated volume, not driver code. With the earlier broad
verify marking, every fence rejection on windows 3 and 4 set the verify flag
on window 2 again (12 times in the final scan) and the leg ended in this stop.
After marking was limited to the device that issued the fenced request, the
same leg completed in some runs and ended in the same stop in another (the
medium change itself marks both mounted volumes, as designed). So the narrower
marking does not remove the fault, it only makes it less likely. No guest with
a later service pack was available, so it is recorded as an NT 4.0 SP1 NTFS
teardown issue that the driver's medium-change marking can trigger.
On the corrected driver the swap leg ran four times on NT 4.0 SP1: three runs completed with exit 0, `chkdsk` 0 and no bugcheck, and one ended in the stop above.

### Remaining boot image findings

| Location | Scenario | Guest reading or disposition |
|---|---|---|
| P3 (L1), `src/host/nt/ntos.c:354`, `src/host/nt/ntos.c:378`, `src/storage/rtsxpcint/rtsxpci.c:1882`, `src/storage/rtsxpcint/rtsxpci.c:1892`, `src/storage/rtsxpcint/rtsxpci.c:1945`, `src/i2c/i2chidnt/gpio.c` | On MP NT 3.1 the raw CF8/CFC spin lock is per image. Two CPUs running different images, or an image and the HAL, can interleave a config address and data access and write the wrong function. This includes plati2c's P2SB hide or unhide write to offset 0xE1. Sharing the lock across images would require an exported object. | Trace simultaneous accesses on an MP guest with a Realtek card and another PCI consumer, including a P2SB hide and unhide cycle. Check whether the HAL exposes a usable serialized configuration path. |
| P3 (L2), `src/pci/pcirelocnt/pcireloc.c:344`, `src/pci/pcirelocnt/pcireloc.c:383` | A claimed SD BAR sits behind a bridge without a 32-bit window or is too large to move without Resizable BAR. The boot entry fixture stubs out the relocation itself. | `tpcireloc` exercises the real local path and checks that it refuses the move, restores the original BAR and command register, and leaves bridge windows and Resizable BAR alone. |
| P3 (L3), `src/pci/pcirelocnt/pcireloc.c:152`, `src/pci/pcirelocnt/pcireloc.c:477` | A 64-bit prefetchable bridge window with base-upper zero and limit-upper nonzero straddles 4 GB. The global mover can close the window and cut off live 32-bit prefetchable BARs. | Trace a populated straddling window through the global move. The close test needs to distinguish a nonzero upper base from a nonzero upper limit, or account for the live 32-bit BARs downstream. |
| P3 (L4), `src/host/nt/inf/PLATSD.REG:1`, `src/host/nt/inf/PLATREL.REG:1` | The boot and input REGEDIT4 files cannot be imported by the NT 3.x registry editors. | Verify REG import on NT 4.0, REGINI on NT 3.x where available, and manual entry in Regedt32. Follow the platform manual NT install guide (`docs/using/nt3-4-install.md` in the platform repository). |
| P3 (L5), `docs/using/platsd.md:44` | A card used for the system, boot or paging volume would depend on the unverified boot order and card lifecycle. | The SD user page forbids those uses. |


## PS/2 WDM

| Scenario | Guest reading needed |
|---|---|
| Have Disk on retail Windows 2000, XP and XP x64 | Select PLATPS2.INF on an existing PS/2 mouse. Verify that SetupAPI retains the stock i8042prt service, picks the architecture's SYS and installs the device upper filter. Uninstall in Device Manager, delete the PLAT OEM INF and PNF, and confirm the stock mouse after a restart. Verify Code 39 recovery by removing the platps2 entry from the instance's UpperFilters. |
| Filter attach order | Capture the stack and the mouse connect and hook IOCTLs. Verify that platps2 sits between mouclass and i8042prt and leaves keyboard input and plain mouse input working. |
| Native touch pad detection and sleep/resume | Trace the Windows 2000 ACK fallback. On XP, verify detection uses the saved interrupt object both at start and after return to D0. Check pointer, buttons, taps and wheel output before sleep and after resume. Confirm that the worker stays paused until the powered devices are ready. |
| Surprise removal | Use a guest that can deliver surprise removal of the filtered devnode. Verify that platps2 stops native input and worker service, logs the restart requirement and handles final removal. Check that other images keep running. |

## SMBus WDM

| Scenario | Guest reading needed |
|---|---|
| Controller and Mouse Have Disk on Windows 2000, XP and XP x64 | Confirm SetupAPI selects PLATSMB.INF for the PCI function and PLATSMOU.INF for PLATSMB\Mouse, picks the matching SYS and attaches stock mouclass above the child. Trace child then parent uninstall and delete both PLAT oemN.inf/.pnf pairs before restart. Verify redetection and restore the original controller driver where one exists. |
| Intel i801 resources and the start barrier | Record the raw and translated START_DEVICE ranges. Keep an additional SMBus controller on its other driver and verify it is neither touched nor counted at the start barrier. |
| FCH resource claims | On Windows 2000, XP and XP x64, exercise FCH with ACPI MMIO decode enabled and disabled. Trace the PM window claim and the replacement claim with SMBus and optional IMC. With PNP0C02 reserving an overlapping range, record whether Windows reports a conflict on each OS. If Windows refuses PM MMIO, confirm the indexed fallback. With both PM claims refused, confirm the log, successful devnode start and lack of a PLAT Mouse child. Trace indexed pairs and PortSel over sleep, including altered PM decode. |
| Input with and without platps2 | Check a pad already in SMBus mode, a dual-mode pad still reporting on PS/2, and the i8042 keyboard with i8042prt enabled. With both images installed, record the class connections and check for duplicate input with Smbus=1 on an ACPI-listed Synaptics pad. Set Smbus=0 and confirm PS/2 input with the SMBus probe disabled. |
| Sleep and removal | Record input, each function's D0 restore and polling after wake. Check that FCH claims survive sleep and are released after teardown. Trace the Mouse stack's system power requests and the class driver's device power requests. Surprise-remove a controller where supported and confirm the SMBus worker stops, its children are withdrawn, the restart requirement is logged and PS/2 continues to work. |

## I2C and HID over I2C WDM

| Check | Guest evidence still needed |
|---|---|
| Controller binding | Install PLATI2C.INF on Windows 2000, XP and XP x64. Check an ACPI-matched controller and an Intel PCI controller with paired BAR 0 descriptors. Note any firmware or OS that omits a usable range. |
| HID enumeration and binding | Confirm that two firmware HID devices on one controller have distinct instance IDs, that a second controller can use the same address, and that keyboard-only, mouse-only and composite reports create the expected ports. Install each stock-class child package and confirm its class connection. |
| Power order and late readiness | Trace HID SET_POWER(SLEEP) before the client's _PS3 or before controller D3 for raw ACPI. Check controller D0 before client restart and recovery of a target that initially returns not-ready. Verify key releases, pointer reports and scrolling after wake. Confirm that input does not wake the system. |
| AML method tracing | On Windows 2000, XP and XP x64, trace startup, sleep and resume for an ACPI controller and a PCI controller with an ACPI companion. Attribute controller _PS0 and _PS3 to acpi.sys and check for no private controller power calls or private _INI. Confirm that private _PS0, _PS3 and _DSM target the firmware HID node, which acpi.sys leaves unstarted. Exercise concurrent firmware events and record shared operation-region accesses. |
| Controller power on a non-ACPI HAL | On Windows 2000 and XP with a Standard PC or MPS HAL and a supported PCI LPSS controller, confirm \Driver\ACPI is absent and trace private companion _PS0 at target open and after D0, and _PS3 before D3. On the ACPI HAL, confirm plati2c leaves those methods to acpi.sys. Check that the HID resumes on both HALs. |
| GPIO claims | On Windows 2000, XP and XP x64, check the ACPI GPIO window with no other owner and with a PNP0C02 reservation over the same range. Record whether Windows reports a conflict on each OS. When a claim is refused, confirm polling, unchanged reset lines and successful controller start. Check that P2SB stays hidden, GPIO is accessible during input after resume and shutdown releases the claim. |
| Removal and coexistence | Exercise orderly Device Manager removal and surprise removal where supported. Verify that the children disappear and another input stack continues to work. Delete the four matching OEM INF and PNF pairs before restart and check that the PLAT drivers do not rebind and the firmware ACPI HID devnode remains unbound. |

## SD WDM

| Check | Guest evidence still needed |
|---|---|
| PCI and disk class binding | Install on retail Windows 2000, XP and XP x64. On XP SP2 and later use Have Disk and explicitly select PLATSD.INF. Record which reader INF SetupAPI selects and the stock `GenDisk` binding for both an empty socket and a socket with media. Verify the disk and partition stacks. Test a standard SDHCI function and a supported Realtek PCIe reader. |
| Assigned resources | Compare raw BARs to translated START_DEVICE windows, including multiple sockets and a 64-bit BAR on XP x64. On x86 verify that a window above 4 GB is skipped. Keep a reader bound to its original driver and verify it imposes no start-barrier wait. |
| Media and transfers | Record PCI Command Bus Master Enable after START and verify a DMA read and write on both an SDHCI and a Realtek reader. Test write protection, empty-slot startup and later insertion. Replace a mounted card with a different card and verify that a pending write cannot reach the replacement. Record drive-letter and partition discovery without a placeholder medium. |
| Power and shutdown | Trace resource retention over sleep, D0 restore before worker I/O, card replacement during sleep, and dirty-volume flushes through shutdown. Verify the last written data after restart. |
| Orderly stop and restart | With a disk child started, trigger a parent rebalance and verify that QUERY_STOP returns STATUS_DEVICE_BUSY while QUERY_REMOVE is still accepted by the parent after the disk stack accepts removal. Verify that pending I/O continues. Dismount and stop the children, then exercise a controller stop and restart. Verify continued I/O on a second controller and immediate service after Disable/Enable, a rescan, or a late reader installation. |
| Surprise removal and uninstall | Exercise surprise removal where supported, including pending I/O. Verify retirement of the affected claims and PDOs, continued I/O on another controller, and restoration of the stock package after removing the PLAT OEM INF and PNF. |
