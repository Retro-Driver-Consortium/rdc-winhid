<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0020: USB game pads - rdcupad.sys moves here from rdc-usb-function-drivers

Status: Proposed

Roadmap task 8.3. The maintainers decided that the USB game pad driver moves into this repository for the first release, and that rdc-usb-function-drivers keeps shipping it until a release of this repository carries it.

## 1. What changes

- `rdcupad.sys`, "Game Pad (RDC)", the WDM HID minidriver of rdc-usb-function-drivers (its record 0018; derived from usb-wdm-free's `xpad98`), arrives in `src/wdm/pad/` as it stands: a move, not a rewrite. Its behaviour, ids, settings, strings and INFs are those of the function-drivers release it comes from. Nothing is added to the driver or its device table.
- This repository becomes the one home of USB game pads. Tasks 8.4 (the Windows 95 VJOYD bridge and the Windows NT 4.0 joystick bridge) and 8.15 (NT 3.1, 3.50 and 3.51 and more pad families) build on it.
- rdc-usb-function-drivers retires its copy in a later change of its own, after a release of this repository carries the driver. Until then both repositories hold the same sources and the same ids, with the same INF names and service name.

## 2. What it serves

| INF | Systems | Ids |
|---|---|---|
| `rdcupad9.inf` | Windows 98 SE and ME | The Xbox 360-protocol wired pads, the wireless receiver, the Xbox One and Series pads |
| `rdcupad2.inf` | Windows 2000 | The same |
| `rdcupadx.inf` | Windows XP and later (x86 and x64) | The Xbox One and Series pads; the 360-protocol wired pads and the receiver on XP, Server 2003 and XP x64; of those only Microsoft's `045E:028E`, `0291`, `02A9` and `0719` on Vista and 7; none on Windows 8 and later |

Microsoft's own driver serves a 360-protocol pad wherever it is there, and is never replaced.

- Windows Vista and 7 have it in the box (`xnacc.inf`, "XBOX 360 Controller For Windows"): it names `USB\VID_045E&PID_028E` and the compatible ID `USB\MS_COMP_XUSB10` that other makers' pads report. It does not name the wireless receiver. Windows XP has no such driver until Microsoft's is installed. Windows 8 and later have one.
- In `rdcupadx.inf` a 360 id is written as a compatible ID, behind the hardware id `USB\RDCUPAD_360` that no device has: `%X360%=RDCUPAD,USB\RDCUPAD_360,USB\VID_045E&PID_028E`. A device's hardware ID matched against an INF's compatible ID ranks behind the same match against its hardware ID, so an INF of Microsoft's that names the pad ranks ahead of an equally or less trusted one whatever the dates. On XP an unsigned driver ranks behind every signed one in any case.
- It does not rank behind Microsoft's match by the device's compatible ID (`MS_COMP_XUSB10`). No line that names a vendor and product id can. So Vista and 7 read models of their own with Microsoft's ids alone (`045E:028E`, which `xnacc.inf` names, and the receiver ids, which it does not; `045E:028F` is left out as it names it neither): a pad of another maker is left to Windows there, served or not.
- Windows 8 and later read models with no 360 line. `build.py` writes the `.6.0` and `.6.2` models sections from the one list.
- `rdcupad2.inf`: its undecorated `[Models]` is read by Windows 2000 alone: its `[Manufacturer]` line adds the empty decorated sections `[Models.NTx86.5.1]` and `[Models.NTamd64.5.2]`, which XP and later (and x64) take in its place. This was chosen over a separate folder because the packaging, the checks and Setup then stay as they are (one `nt-x86` folder, Setup still picks the INF by system), and over a 5.0-only section because Windows 2000 reads no decorated models section while a later decorated one overrides the undecorated one on the systems that read both. `padtest.py` holds both sections to empty.

`rdcupadx.inf` stays in Windows' INF folder once any pad was set up, so on XP a 360 pad with no driver that is plugged in later is given ours by Windows itself. A pad that runs Microsoft's driver keeps it on another port, and Windows Update can still offer Microsoft's driver for a pad that runs ours. The driver takes no rumble, no force feedback and no XInput. Windows 95 and NT 3.1 to 4.0 are task 8.4 and task 8.15. Pad families added later are in `0020-supplement-pad-families.md`.

## 3. Where it goes

- Sources, INFs, host tests, the pad simulator and the guest tools: `src/wdm/pad/` (`test/host`, `test/sim`, `test/guest`).
- Build: `src/wdm/pad/build.py` (x86 with MSVC 6.0 and the Windows 2000 DDK, one image for Windows 98 SE to XP; amd64 with WDK 7.1), the toolchains and flags the function-drivers build uses, so the images are those of that build apart from the version resource. Output in `out/host/pad/`. Unsigned. A build is made apart and swapped into its output folder whole; a folder with a file in use stays as it was and the build says so, and no file or catalog of an earlier build survives in it. The reference check of the function-drivers build against the Windows 98 DDK's own import libraries is not carried (no such kit is here); the imports are held to the two retail export inventories of `src/wdm` instead.
- Tests: `src/wdm/pad/test/padtest.py` (host tests under MSVC 6.0 and Open Watcom 2, the INF check against the device table, the simulator test, the altered copies).
- Release layout: `98-me/` (`RDCUPAD.SYS`, `RDCUPAD9.INF`), `nt-x86/` (`RDCUPAD.SYS`, `RDCUPAD2.INF`, `RDCUPADX.INF`, `rdcupad2.cat`, `rdcupadx.cat`) and `nt-x64/` (`RDCUPAD.SYS`, `RDCUPADX.INF`, `rdcupadx.cat`), as `scripts/release-layout.txt` lists them. Each INF has its own catalog, named after it, as the other NT drivers do; they are signed at the release cut.
- `rdcupadx.inf` is one source text; the build writes it once per architecture, with only that architecture's models and `Manufacturer` entries (`Models,NTx86,NTx86.6.0,NTx86.6.2` in `nt-x86`, the same with `NTamd64` in `nt-x64`; section 2). The first of them has no `TargetOSVersion`, so the INF applies to XP and every later system. Pointing a driver search at the other architecture's folder finds no device in it, where one INF for both would copy that folder's image of the wrong machine.
- Version: the image carries the version resource of this repository's WDM images; the INFs carry the stamped `DriverVer` and, on Windows 2000 and later, the catalog line, as the other NT INFs here do.

## 4. Setup (record 0018, section 3.5 applies unchanged)

The platform part is not needed: the driver reaches nothing of the I2C bus, GPIO or ACPI.

This repository's Setup on Windows 98 SE, ME, 2000 and later:

- Detects a supported pad: a present USB device whose hardware id is in the INF of the system (`USB\VID_xxxx&PID_xxxx`, the lists of `rdcupad9.inf`, `rdcupad2.inf` and `rdcupadx.inf`). On Windows XP and later the ids are those of the models section the system reads (section 2). There a pad is taken only when no driver is bound to it, or Windows' own HID driver (`HidUsb` from `input.inf`, as a DualShock 3 or Switch Pro Controller has): a pad with any other driver, Microsoft's above all, is shown as "Another driver uses it." and cannot be ticked. The wireless receiver is one device and is taken or left whole. The exception is the pad driver of rdc-usb-windows: a pad on service `RDCUPAD` whose driver key has the ProviderName "Retro Driver Consortium", under an INF this Setup did not publish, is one of ours. It is offered, on 2000 as on XP and later; when the user takes it, its INF is recorded, and the removal installs it again if that INF is still there (on XP, Windows can ask about an untested driver; this package's `rdcupad.sys` is moved aside for that install, so that Windows has no newer file to ask about, deleted at the restart, and moved back if the other driver did not go in; before the move Windows is told to move it back at the next start if the name is free then, on disk, so that a power cut before the other driver has brought its file leaves no pad without one (limits: a file that Windows had only begun to copy, or that the other installation put there before it failed while the way back was blocked, stays under the name; on FAT a cut inside the one rename to `rdcupad.sys.was` is not covered; a cut after the other driver went in can leave `rdcupad.sys.was` behind); a file already there under the name `rdcupad.sys.was` that does not name Retro Driver Consortium stays, and then nothing is moved) (with the INF gone Windows is asked for another driver, and with none the pad ends without one). A pad on service `RDCUPAD` under any other provider's INF is passed over. The binding is read again directly before the change and before a removal gives a pad back: a pad that has got another driver meanwhile, or whose binding was read before and cannot be read then, is not touched. That reading is made before `rdcupad.sys` is copied and again at the bind, and it compares the service too: a pad that is left alone gets no file of this package, and while a maker's pad runs on service `RDCUPAD` no pad driver is placed at all. Nor is a file under the name `rdcupad.sys` written over, moved or deleted whose bytes are not this package's and whose version resource does not name Retro Driver Consortium. A pad left for one of these reasons is named in the result as "Another driver uses it". A removal that cannot read a pad's binding or service leaves the pad as it is and says so.

Setup installs from this package's INF alone, as it does for every device: a pad with no driver gets this one even where Windows has a better driver staged that it has not bound yet.
- On Windows 98 SE and ME, preselects the game pad component when a supported pad is present, offers it unticked otherwise, and the user may select it with no pad present. On Windows 2000 and later the row of a present pad starts unticked, the user ticks it, and with no pad present there is nothing to set up.
- Installs by the INF of the system (`rdcupad9.inf` on 98 SE and ME, `rdcupad2.inf` on 2000, `rdcupadx.inf` on XP and later) on the target device node where a pad is present, on Windows 98 SE and ME with the staged driver otherwise; the Windows 98 SE and ME install is the Setup rule for 9x (SetupX on the device node, a Have Disk fallback only, a hash check after it); an upgrade of a driver in use on Windows Me goes by the rename-based startup block of record 0018, section 3.5, as it does for the other drivers. It never picks `rdcupad2.inf` on XP or later: that INF is in the folder but is not for those systems.
- Does not downgrade a newer `rdcupad.sys` that an installation of its own put there, and says so. The driver of rdc-usb-windows is not looked at for this: its file version is below this one's.

The game pad is not touched by the pointer, keyboard or touch bindings of Setup, and Setup does not remove another vendor's pad driver. The removal gives a pad that had no driver back with none, unless Windows has a driver for it by then, which it takes instead.

## 5. Tests

Host: the function-drivers suite, moved with the driver (`padtest.py`). Guest: single readings on Windows 98 SE and Windows XP (x86) with a USB game pad model, recorded in `docs/testing/` as emulator readings; x64 only when a rig exists. A check the guests cannot show needs no guest run.

## 6. Names and provenance

The provider, the suffix and the strings are the maintainers' and are those of the source repository; no string is new. `NOTICE.md`, `docs/legal-provenance.md` and `docs/provenance/source-files.tsv` carry the rows of the moved files, with the upstream usb-wdm-free paths, commit and Linux notices they arrived with.
