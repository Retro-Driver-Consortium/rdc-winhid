# Architecture

How the code of rdc-winhid is divided, what each part owns and the interfaces between the parts, as the repository will stand once the code has moved in and as the roadmap plans it after that. The decisions and their reasons are in [design record 0001](design/0001-scope-layout-and-move.md); this page is the map.

## Purpose and scope

rdc-winhid serves the keyboards, mice and touch pads that are not on USB: PS/2 (the 8042), SMBus, and HID over I2C. It holds the drivers, the touch pad engine that turns finger contacts into pointer, scroll and click events, the host code each system needs to load the drivers, and the configuration client. It depends on rdc-platform-drivers in three ways: build inputs (the framework files and the PCI accessors, referenced from a pinned checkout); mandatory at run time only for the I2C HID function (the I2C bus interface, GPIO and ACPI methods, and the platform's PCI claim result); and optional with a fallback (the ACPI id query for SMBus pads on NT 3.1 and 4.0, with `Smbus` 2 or an address when the platform is absent). USB HID is in rdc-usb-function-drivers and rdc-usb-dos.

DOS and Windows 1.x to 3.x are outside this repository ([record 0046](design/0046-winhid-without-dos.md)). The folder `src/dos` keeps only the pieces the Windows 95, 98 and Me build takes from it; its README lists them.

## The parts

| Part | Folder | Does |
|---|---|---|
| Engine | `src/core/engine` | Contacts in, pointer, wheel and button events out; the gestures; reads its settings |
| Functions | `src/core/{ps2,smbus,i2chid}/dos9x`, `src/nt/{ps2,smbus,i2chid}` | Find the device, speak its protocol, decode to contacts or reports; one driver per function and system line |
| Hosts | `src/vxd`, `src/nt` | Load the functions on each system; own the way input leaves the machine (the pointer port, the keyboard path); the control interface |
| Clients | `src/win32` | The configuration programs and the per-user agent |
| Installers | `src/vxd/installer`, `src/nt` | Place the files, write every setting the drivers read, switch services |
| Shared headers | `src/include` | Setting keys and defaults, the control interface block, the contact interface |

## The systems and what each loads

| System | Host | Functions | Input leaves by | Client |
|---|---|---|---|---|
| 95 | A VxD, loaded as the devnodes' loader | PS/2, SMBus pads, I2C HID | The callback into the mouse driver; `VKD_Force_Keys` | 9x applet and agent |
| 98 first edition, 98 SE, ME | A VxD for PS/2 and SMBus pads; for I2C HID a WDM HID minidriver (`RDCHIDC.SYS`) on the system's HID class, with a platform VxD that creates the devnodes | PS/2, SMBus pads, I2C HID | PS/2 and SMBus: the callback into the mouse driver; I2C: `kbdhid` and `mouhid` above the minidriver | 9x applet and agent |
| NT 3.1 to 4.0 | One system-start driver per function, from the shared image framework | PS/2 (in place of `i8042prt`), SMBus pads, I2C HID | Private keyboard and pointer ports for `kbdclass` and `mouclass` | NT applet (4.0), agent |
| 2000, XP, XP x64, Vista, 7 | Plug and Play drivers | A filter on the `i8042prt` mouse; the SMBus function driver; I2C HID: the moved private `Keyboard` and `Mouse` children first (Stage 2), then the HID class minidriver `RDCHIDC.SYS` (Stage 4) | PS/2 and SMBus: the filter and the `Mouse` child; I2C: `kbdhid` and `mouhid` above the minidriver | NT applet and agent |

## Interfaces

- **Platform interface.** The I2C bus interface (open a target, write, read, write then read, the HID device list, ACPI methods, GPIO lines) and an ACPI query, from rdc-platform-drivers. How a driver gets it per system is in record 0001, section 9. Without it only the I2C HID function does not start.
- **Contact interface.** What a function gives the engine: contacts with identifier, tip, position, confidence and the pad's size and units, or relative motion for a pointing stick. Record 0001, section 3 and 10.
- **Control interface.** One request block, the same on every system, carried by `DeviceIoControl`: list devices, get and set settings, reload, enable, a contact snapshot. Record 0001, section 12.4.
- **Shared files.** The framework files both repositories use are referenced from a pinned platform checkout at build time (`src/platform.commit`); the shipped images need the platform only for the I2C HID function.
- **Settings.** One table of names and defaults; stored per system as the record's 12.2 says; the drivers read the machine values, the agent applies the user's.

## What is not here

The I2C controller, GPIO, ACPI table reader, PCI relocation (rdc-platform-drivers); USB HID (rdc-usb-function-drivers, rdc-usb-dos); Windows 8 and later (out of scope for the first release).
