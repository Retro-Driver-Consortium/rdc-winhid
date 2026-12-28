# Names to avoid

The names an output of this repository must not take, and what was read to find them. The repository's new shipped names carry the `rdc` prefix where the format allows (record 0001, section 6); this file keeps the names found in use elsewhere.

## The names to avoid

| Name | Where it was found |
|---|---|
| `RDCU.EXE` | "Remote Computer Description Updater", a program of another author; recorded by rdc-usb-windows (`docs/names-to-avoid.md` there), whose `rdcu` prefix this repository does not use |
| `RDCHOST.DLL` | Windows XP SP3 x86 and XP x64 SP2 install images, as rdc-usb-windows records it; a name beginning `rdc` |
| `RDCAMERADRIVER.DLL`, `RDCAMERADRIVER.INF`, `RDCAMERAMEDIASOURCE.DLL` | Windows 10 and Windows 11 images, as rdc-usb-windows records it |
| `RDCPCI5.SYS` | RDC Semiconductor's Windows 98 driver for its R6040 Ethernet controller, as rdc-usb-windows records it |

No output of this repository is named as any of these files.

## Names this repository ships

`RDCTOUCH.SYS` and its INF `rdctouch.inf` (the USB touch driver), `RDCHIDC.SYS` (planned), the settings program "RDC WinHID Settings" and its Control Panel applet, and `SETUP.EXE` per Windows level (the name `SETUP.EXE` is the installer convention, not a driver name). The guest-only programs `rdcprobe.exe` and the test INF are not shipped.

## What was read, and what is owed

The four collisions above were read by rdc-usb-windows from its install media and driver packs; they are repeated here, not read again. A check of this repository's own names against install media and driver packs (`RDCTOUCH.SYS`, `RDCHIDC.SYS`, the program and applet names) has not been run; it is owed before the first release, and its result is recorded here with the media and packs read.
