<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT image names and package defaults host checks

Ran the NT host suite on Windows using MSVC 6.0, the NT 4.0 DDK,
WDK 7.1 and the pinned platform checkout. The run exited zero with 324
passing steps, zero failures and three steps omitted. The suite's local-clone fixture
was omitted because it clones and stages a file in Git. The three readings
not run were pin clone, pin clean clone and pin staged addition. The
suite's read-only pin check and the separate
`scripts/check-platform-pin.ps1 -PlatformDir <pinned checkout>` check passed
for 73 files. The suite staged 84 fixture files.

Before the rename, `python scripts/check_names.py` exited 1 with 36
diagnostics. It found the retired package and service names, six PLAT
providers and manufacturers, six descriptions without the RDC suffix, and
the retired SMBus child ID. After the rename the check exited zero.
Separate fixtures rejected a different provider, a description missing the
suffix, and the retired SMBus child ID, service and binary names.

The original `check_settings.py --report-missing` output listed 59 names
across 271 image-format entries. The replacement check reads each of the
12 files independently, including the child INFs. The packages gained
these values, counted by file.

| Package stem | INF | REG | REGINI |
|---|---:|---:|---:|
| RDCPS2 | 37 | 44 | 44 |
| RDCSMB | 20 | 34 | 34 |
| RDCSMOU | 20 | - | - |
| RDCHIDI | 16 | 21 | 21 |
| RDCHIDK | 58 | - | - |
| RDCHIDM | 58 | - | - |

The suite checked the descriptions, hardware IDs and service bindings
in both model architectures and compared every package's DWORD defaults
with the settings tables. All packages use the winhid `DebugLevel` of 1.
Deleting `I2cHid` from a copy of RDCHIDK.INF made the strict check fail
and the reporting option list that omission with a zero exit. The check
also rejected an unknown value, a PS/2 value in the HID over I2C INF,
and a stale generated settings header.

The suite ran 23 host executables across 31 invocations. It caught all
210 altered copies in the mutation checks. The legacy pad fixture passed
370 checks, including both hand-off device names. The WDM fixture passed
657 checks, including the RDCSMB mouse child. The three renamed images
passed the build, map and import checks for legacy NT and for x86 and
amd64 WDM. Both RDCTOUCH builds passed. The six WDM INF outputs were
checked on each architecture against the templates with DriverVer filled.

## Earlier version resource

The current source is `src/nt/rdchid.rc`, a fork that sets `ProductName`
to `RDC WinHID`.

The earlier run read the resource strings from all nine renamed binaries.
The platform resource used each image's description for `FileDescription`,
`Retro Driver Consortium` for `CompanyName`, and `rdc-platform-drivers`
for `ProductName`.

## Service names and guest scripts

With the original INFs the standalone names check exited 1. It found
six mismatches between the service display name and the display names
written by other packages for RDCHIDI and RDCSMB. With the revised
packages the names check passed. Restoring the SMBus mouse's device
description as its service display name failed in the child INF and in
the legacy REG and REGINI cases.

The guest script fixture originally accepted the retired `PLATHIDI`
child prefix. The revised check accepted `RDCHIDI\Keyboard` alongside
the platform's `PLATI2C\HID` parent, then exited 1 and named the script
and retired prefix when the fixture restored `PLATHIDI`.

The focused check on the current worktree passed the names scan, all
seven INF model and service checks, and the planted guest and SMBus
service-name cases.

No guest or hardware run was performed.
