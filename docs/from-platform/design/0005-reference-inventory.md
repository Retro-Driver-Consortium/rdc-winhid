# 0005: what has and has not been carried over from the reference sources

Status: proposed. An inventory, not a design: it changes no code and decides
nothing by itself; the maintainers set the priorities from it.

## 1. Sources and how to read this record

Read only, never copied from:

- USBWIN 1.3 (`WINUSB` up to 1.2), the source tree and manuals in
  rdc-usb-windows `temp/USBWIN-1.3` (the same tree is also under
  `temp/outside`). It holds the USB stack, the PS/2, I2C, SMBus and PCI
  platform modules, the DOS, Windows 3.x and 95/98/ME hosts and the NT line
  (`src/nt`). Its manuals name three sibling packages: WINDISK (disks),
  AUDIOWIN (audio) and WINUDF (the UDF file system).
- AUDIOWIN 1.3 and BTWIN 1.0, source trees under rdc-usb-windows
  `temp/outside`. No WINDISK source tree is there; the disk drivers are
  separate repositories (section 4).
- WINUSB 1.4-pre, as cited in
  [winusb-1.4-evaluation.md](../testing/winusb-1.4-evaluation.md). It is not
  on the Desktop; its snapshots are rdc-usb-core `external/WINUSB` and
  `external/USBNT`, and rdc-usb-dos `candidate/winusb-1.4-pre`.

Homes are the RDC repositories checked out beside this one: rdc-usb-core,
rdc-usb-windows, rdc-usb-function-drivers (FD), rdc-usb-dos, rdc-winwdm,
rdc-nvmewin, and the copy of AHCIWIN under rdc-usb-windows `temp`. A name
search of their trees found the files named below; where nothing was found
the cell says "no rdc home". Rows say "carried" when the source was brought
across (byte for byte or rewritten), "partly" when only some of it was, and
"not carried" otherwise. "Built" means it builds from source in its
repository; "read" means a guest reading is recorded there. Detail beyond
the rows is in each repository's own records, which this record does not
repeat.

## 2. Scope of this repository

Maintainers' decision: rdc-platform-drivers holds platform drivers that are
not USB, not disks, not audio and not card readers. Disk drivers (IDE, SATA
AHCI, NVMe, CD and DVD, eMMC), audio drivers (HD Audio, AC'97, Intel SST and
SOF, the MIDI synthesizer, Sound Blaster emulation) and SD card readers are
out of scope here. The SD card readers live in rdc-mmcwin. This record lists
them so nothing is lost track of; no platform driver is proposed as the home
of any of them.

## 3. Platform drivers (this repository)

| Component (reference file) | What it does and its systems | State here | Gap |
|---|---|---|---|
| PS/2 mouse and touch pads (`ps2tp.c`, `ps2.c`, `kbc.c`) | PS/2 mouse (wheel, 5 buttons), Synaptics and ELAN pads on the 8042; DOS, Windows 1.x to 3.x, 95/98/ME | Carried (`src/input/ps2tp`), built into the 9x host (`PLATCORE.BIN`, `PLAT.386`, `PLAT.VXD`, `PLATMOU.DRV`, `PLATMO12.DRV`). Read: PS/2 mouse on 95 OSR2, 98 SE and Me ([9x readings](../testing/9x-guest-readings.md)) | No reading on DOS, Windows 1.x to 3.x, or of a touch pad on any system; 3.x 386 enhanced mode (`PLAT.386`) built, not read |
| PS/2 on NT (`ntps2.c`, `wdmps2.c`, `ps2pad.c`) | NT 3.x and 4.0 keyboard and mouse, pad filter on `i8042prt` for 2000/XP | Carried (`src/input/ps2nt`, `src/host/nt`); built (`platps2.sys`, x86 and x64 WDM images); host tests only | No guest reading on any NT; retail Have Disk checks pending (issue record) |
| `kbc.c` (the 8042 from the mouse side) | Commands to the auxiliary port | Carried (`src/input/ps2tp/kbc.c`) | Read only as part of the 9x PS/2 mouse readings. rdc-usb-dos leaves a PS/2 keyboard and mouse working beside USB and does not drive them (its record D4) |
| SMBus touch pads (`smbtp.c`, `smbus.c`, `smbtpdec.c`) | Pads on Intel i801 SMBus | Carried (`src/smbus`), built (`platsmb.sys`, 9x modules); host tests | No guest reading on any system |
| I2C HID (`dwi2c.c`, `i2c.c`, `gpio.c`, `i2chid.c`) | DesignWare I2C controllers of the Intel LPSS, HID over I2C touch pads and screens, GPIO interrupt pads | Carried (`src/i2c`, `src/host/nt`), built (`plati2c.sys`, `plathidi.sys`, 9x modules); host tests | No guest reading here. WINUSB 1.4's record: NT 3.1 in QEMU with an I2C pad. 2000/XP retail checks pending |
| `acpi.c`, `aml.c` | Reads DSDT/SSDT for the I2C HID and GPIO devices; guarded AML on NT | Carried (`src/common/winusb9x`, `src/common/winusbnt`); host tests | No guest reading of AML on any retail system (issue record) |
| `ptp.c` | Precision touch pad parsing over I2C (USB use is in the USB repositories) | Carried (`src/common`) | Same as I2C HID |
| `gpio.c` | Intel GPIO pads (Sunrise Point to Panther Lake, Bay and Cherry Trail) for I2C HID interrupts | Carried with `i2chid` | Same as I2C HID. rdc-usb-windows has no GPIO driver of its own |
| PCI relocation (`pci.c`, `w4gplat.c`, `win4g.asm`, `pcireloc.c`) | Moves PCI resources below 4 GB: DOS, 95/98/ME (`WIN4G.VXD`), NT 3.x to 4.0 | `win4g`: carried, built, image in `free/`, byte for byte WINUSB's; no reading. `pcirelocnt`: carried, built into `platrel.sys`; host tests | No reading of either on any guest. On DOS and Windows 1.x to 3.x the move is built into `PLATCORE.BIN` (`pci_relocate_all` at DOS boot unless `/NORELOC`), no reading. rdc-usb-dos leaves PCI relocation out of its driver |
| `pcihp.c` (PCI hot plug behind Thunderbolt) | PCI Express hot plug for USB4 tunnels | Not here: rdc-usb-core `src/usb4/tbt_pcihp.c`, `rdcupcihp.c`; host suite of 325 checks; a guest xHCI hot plug reading is in rdc-usb-windows `docs/testing/pcihp-xhci.md` | Belongs to the USB4 stack, not platform scope |
| `ecbt.c` (ThinkPad Bluetooth radio through the embedded controller) | Switches on the EC's radio bit so a Bluetooth controller appears on USB, on systems with no ACPI in the OS | No rdc home found. Only in the BTWIN and USBWIN reference trees | Not carried. Bluetooth has no RDC repository checked out here |

Platform drivers already here and the systems with no reading, as of this
record: every driver has host tests. Guest readings exist only for the 9x
PS/2 mouse (95 OSR2, 98 SE, Me). Nothing here has a reading on DOS, Windows
1.x to 3.x, NT 3.1 to 4.0 (for input and PCI), or 2000, XP and XP x64.

## 4. Out of scope here: disks, audio and card readers

| Component | What it does and its systems | Where it is now | State and gap |
|---|---|---|---|
| SD, SDHC, SDXC card readers (`sdhci.c`, `rtsxpci.c`, `sdcard.c`; `MMCSDNT`) | PCI card readers, 95/98/ME, NT 3.1 to XP x64 | rdc-mmcwin (its own repository, not checked out here). The code and records that were in this repository are history here | Moved. This repository's NT 3.51 and 4.0 SP1 placeholder readings and the NT 4.0 SP1 NTFS teardown stop are kept as history in the issue record |
| eMMC (`MMCSDNT`) | MMC/eMMC on SD host controllers | MMCSDNT is the sibling driver named in rdc-nvmewin's README; presumed to be rdc-mmcwin, not checked (no checkout) | Not checked here |
| NVMe (`nvme.c`, `nvmehp.c`, NVMENT) | NVMe SSDs: 95/98/ME, NT 3.1 to Windows 7 | rdc-nvmewin (checked out), release 3.6 | Carried, built, released; its README states its test coverage. USB4 NVMe over rdc-usb-windows is separate |
| SATA AHCI (`AHCIWIN`, formerly AHCINT), including AHCI CD/DVD | SATA disks and ATAPI drives: 95/98/ME, NT 3.1 to Windows 7 | A copy under rdc-usb-windows `temp/rdc-ahciwin` (not a checkout of its own repository) | Not in the RDC USB repositories; see its README |
| IDE/PATA (`IDENT`), including IDE CD/DVD (`cdrom.c` for ATAPI) | PATA disks and optical drives | No tree found in any repository checked out here | No rdc home found |
| USB CD/DVD (`cdrom.c` USB side, `wincd.asm`) | USB optical drives | FD (`docs/testing/cdrom-*.md`) and rdc-usb-dos `RDCUCD.SYS` (`src/cdrom`) | Carried and read in rdc-usb-dos (MS-DOS 6.22, FreeDOS); not platform scope |
| HD Audio, AC'97, Intel SST and SOF (`AUDIOWIN`) | PCI audio: DOS, Windows 3.x, 95/98/ME, NT 3.1 to Windows 7 | Reference tree only: rdc-usb-windows `temp/outside/AUDIOWIN-1.3` | No rdc home; not platform scope |
| General MIDI synthesizer (`synth.c`, `synthtab.h`, `gensynth.py`) | 32-voice FM synthesizer | Placed by FD record 0001 in the audio core ("carried, with the sound work"); rdc-usb-dos D37 | Not built in either; no reading |
| Sound Blaster 16 emulation (`aeng.c`, `winstor.asm` parts, `dsvxd.c`) | SB 1.x to 16 emulation and the DirectSound HAL for DOS boxes on 95/98/ME | Reference tree only (USBWIN and AUDIOWIN); rdc-usb-dos has WINUSB 1.4's interface header in `candidate` | No rdc home; not platform scope |
| UDF (`WINUDF`) | UDF file system | Not looked for; it is not in the three trees | Not part of this inventory |

## 5. USB and system pieces of the reference, for completeness

| Component | What it does | Where it is now | State |
|---|---|---|---|
| USB host cores (`uhci.c`, `ohci.c`, `ehci.c`, `xhci.c`, `usb.c`, `hub.c`) | The four host controller types, enumeration, hubs | rdc-usb-core (all four cores), embedded by rdc-usb-windows and rdc-usb-dos | Carried, rewritten against a host contract. rdc-usb-windows ships `rdcuxhci.sys`, `rdcuehci.sys`, `rdcucm.sys` (98 SE to 10; 95 and NT via rdc-winwdm); UHCI and OHCI ship in the DOS driver |
| Thunderbolt and USB4 (`tbt.c`, `nhi.c`, `icm.c`, `pcihp.c`) | Connection manager and hot plug | rdc-usb-core `src/usb4`, rdc-usb-windows `rdcucm.sys` | Carried, read on 98 SE (NVMe in a USB4 enclosure, in the rdc-usb-windows README) |
| HID, mass storage and UAS, USB audio, UVC, serial (`hid.c`, `msc.c`, `uaudio.c`, `uvc.c`, `userial.c`) | Class drivers | rdc-usb-function-drivers; the monolithic forms in rdc-usb-dos | Carried per FD's README table (98 SE to 10); audio experimental; 95 and NT 3.x to 4.0 planned for FD release 2; no 3.x enhanced mode driver built in rdc-usb-dos |
| WDM bridge for 98/ME (`usbwdm.c`, `usbwinw.c`, `usbd.c`, `wbsvc.asm`) | USB WDM drivers on 98/ME | rdc-usb-windows (its own WDM drivers) and rdc-winwdm | Replaced by those, not carried as such |
| 9x VxD parts (`vxdent.asm`, `platvxd.c`, `pnp.c`, `pnpusb.c`, `pnpblk.c`, `pdr`) | Plug and Play VxD and I/O supervisor port driver | The PS/2, I2C, SMBus and PCI parts are here (`src/host/9x`, `PLAT.VXD`). `pdr/winpdr.c` was carried and built as `PLAT.PDR`; it served only the card readers and is removed with them. The USB parts are in rdc-usb-windows' VxD and rdc-usb-dos' `src/vxd` (folders hold a README only) | Partly. No 9x IOS port driver for disks is carried anywhere |
| Bluetooth (`ecbt.c`, BTWIN) | Bluetooth on USB | No rdc home found | Not carried |

## 6. Windows 3.x helpers and DOS pieces

| Reference file | Does | rdc-usb-dos equivalent | State |
|---|---|---|---|
| `winmouse.asm` (`WINMOUSE.DRV`, `WINMOU12.DRV`) | Windows 3.x mouse driver; the 1.x and 2.x one linked in by the installer | `RDCUMOUS.DRV` (`src/mouse`); the 1.x and 2.x driver is partly (the installer's link-in follows). This repository also builds `PLATMOU.DRV` and `PLATMO12.DRV` from `win/winmouse.asm` | Built in both; read for the wheel helper on Windows 3.0 real and standard mode and 3.1 standard mode (`dos-host-win3-autoscroll.md`) in rdc-usb-dos. 386 enhanced mode is not built there; here `PLAT.386` is built, not read |
| `winwheel.c` (`WINWHEEL.EXE`) | Wheel and tilt helper | `RDCUWHL.EXE`; this repository builds `PLATWHL.EXE` from the same source | Built in both; read in rdc-usb-dos as above |
| `winbeep.c` (`WINBEEP.DRV`) | Windows 3.0 sound driver (beeps) | `RDCUBEEP.DRV` (`src/sound`) | Built; no recorded reading found |
| `winsound.c`, `winsndlb.asm` (`WINSOUND.DRV`) | MMSYSTEM sound driver for 3.1 | None | Not carried (sound not yet) |
| `winmix.c` (`WINMIX.EXE`) | Volume mixer | `RDCUMIX.EXE` | Built |
| `wincam.c`, `camjpeg.c` (`WINCAM.EXE`) | Camera viewer | `RDCUCAM`, `rdcujpeg.c` (decoder carried) | Partly: the decoder is built; cameras "not yet" in rdc-usb-dos |
| `wincomm.c` (`WINCOMM.DRV`) | Communications driver for serial ports | `RDCUCOMM.DRV` (`src/comm`) | Built; installed with `/COMM` |
| `usbtree.c` (`USBTREE.EXE`) | Device tree viewer | `RDCUTR16.EXE`, `RDCUTRDO.EXE`; the 32-bit tree in rdc-usb-windows | Carried |
| `wingrp.c` | Program Manager groups | `rdcugrp.c` | Carried |
| `win30fix.asm` (`WIN30FIX.COM`) | Starts Windows 3.0 standard mode with extra memory | Placed by rdc-usb-dos record 0001 | Check that record for its state |
| `uwboot*.asm` (`UWBOOT`) | Boots DOS from a USB disk the BIOS cannot start | `RDCUBOOT.BIN`, `RDCUMKB.EXE` (`src/boot`) | Built, with `dos-boot-*` readings in rdc-usb-dos |
| `winstor.asm`, `platdos.c` (`USBWIN.SYS`, DOS front end) | DOS driver | `RDCUDOS.SYS` (`src/dos`); this repository builds `PLATDRV.SYS` and `PLATCORE.BIN` from the same sources | Carried and built in both; read on MS-DOS 6.22 and FreeDOS in rdc-usb-dos; neither has an SD or NVMe path |
| `wincd.asm` | DOS CD driver | `RDCUCD.SYS` | Built, read |
| `dskbench.c`, `audtest.c`, `usbxfer.c`, `wininfo.c` | DOS tools | `RDCUBNCH.EXE`, `RDCUWAPI.COM`, `RDCUTRDO.EXE`; audio test in `tests/dostool` | `audtest` is a test program only |

## 7. For the maintainers' priorities

Gaps that stay in this repository's scope: guest readings of the platform
drivers on the systems listed at the end of section 3; the DOS and Windows
1.x to 3.x PS/2, I2C and PCI move readings; the NT 2000/XP WDM image checks; the 3.x enhanced
mode `PLAT.386` reading; `ecbt` has no home. The rest of the gaps belong to
other repositories or to no repository.
