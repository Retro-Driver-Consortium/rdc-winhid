# references

Specifications and other third-party documents are not tracked. This file records where each one is fetched: file name, version, SHA-256 and URL. A fact taken from one cites its section and page. Copies are kept by the maintainers outside the tree.

To check a copy: `sha256sum <file>`, or `certutil -hashfile <file> SHA256`.

## Specifications

The documents this repository's records rest on. A row whose SHA-256 and URL are not filled in has been read through the maintainers' copy and is waiting for its hash and address to be recorded; no value is guessed.

| Document | Used by | SHA-256 | URL |
|---|---|---|---|
| Device Class Definition for HID, 1.11 (USB-IF) | Descriptor parser, report fields (`src/core/touch`, record 0002 section 6) | to record | to record |
| HID Usage Tables (USB-IF), the version the digitizer and generic desktop pages are read from | Usages the engine and `rdcprobe` name | to record | to record |
| HID over I2C Protocol Specification, 1.0 (Microsoft) | I2C HID function (record 0001, section 8) | to record | to record |
| Universal Serial Bus Specification, 2.0 | Control requests of `RDCTOUCH.SYS` (GET_DESCRIPTOR, SET_IDLE, class requests) | to record | to record |
| Microsoft Learn: HIDD_ATTRIBUTES, HIDP_CAPS, SP_DEVICE_INTERFACE_DATA, "Syntax" and "Remarks" | `rdcprobe.c` structure layouts | not a file | Microsoft Learn pages, read online |

## Install media and kits

The compilers and kits the builds use (MSVC 6.0, the NT 4.0 DDK, WDK 7.1, the Windows 98 SE DDK, Open Watcom 2, NASM) are listed in [build-and-test](../build-and-test.md); their file names and SHA-256 values are recorded in `tools/README.md` when the kits are placed there.

## Reference source

USBWIN 1.3 and WINUSB 1.4 are read-only reference trees held by the maintainers (record 0001, section 15, and `docs/legal-provenance.md`). They are not tracked and no file of theirs is copied here.
