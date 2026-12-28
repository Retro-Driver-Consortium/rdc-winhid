<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT host checks for the R5 platform split

MSVC 6.0 with the NT 4.0 DDK built legacy `rdchidi.sys` against
platform `6c6b3b86` and `83a6883`. Both builds passed the module and
import checks with 58 imports, all present on NT 3.1 through 4.0.
WDK 7.1 built both WDM architectures against both checkouts. The
x86 image passed with 79 imports present on Windows 2000. The amd64
image passed with 72 imports present on Windows XP x64.

The platform input hashes were refreshed in the NT host suite's private
copy of the staging table. The focused checks against `83a6883` observed
the following.

| Fixture | Observation |
|---|---|
| `tpadif` | 497 checks passed, including legacy I2C open and close and the combined-image pad comparison. |
| `twdm_hidi` | 10 checks passed for the WDM I2C fixture. |
| `ti2cpm` | 174 checks passed, including report framing, post-resume delivery and partial input allocation cleanup. |
| `ti2cstart` | 37 checks passed, including WDM input attachment, oversized input frames and the report-descriptor length limit. |
| `tsmblegacy` | Live resource reports were restored after a conflict. A failed restore blocked further access and new claims. The FCH port-selection fixture passed against the real SMBus client. |

Three changes planted in private copies each caused the target fixture
to fail. Rejecting exactly 8192 bytes failed `ti2cstart`. Skipping
resource report restoration failed `tsmblegacy report-restore`. Leaving
claims open after restoration failed tripped `tsmblegacy report-lost`.

## Merged platform check

Against platform `43c8746c71eae51b4a9bf66bc52f746cb752e11f`, MSVC 6.0
and the NT 4.0 DDK built legacy `rdchidi.sys` with 58 allowed imports.
WDK 7.1 built the x86 and amd64 WDM images with 79 and 72 allowed
imports respectively. All three images passed both map scans.

The focused NT host run refreshed the staging hashes in its private
copy and passed `tpadif` (497 checks), `twdm_hidi` (10), `ti2cpm`
(176), `ti2cstart` (37) and all 18 `tsmblegacy` runs. The combined
pad cases ran from the winhid-owned image fixture. The composite
mouse and keyboard case received all eight boot bytes on the separate
keyboard handle. Routing those bytes to the mouse in a private
mutation made `ti2cpm` exit 1 at the new routing assertion.

The direct full NT host invocation stopped in staging with seven
platform hash mismatches. The hash dry run also identified eleven
changes in the VxD staging table. Both worktree tables kept their
platform hashes.

With private staging, the PS/2, HID, SMBus and legacy quick modes all
passed. The local TLEG batch fixtures also passed.

## Resource report and ACPI staging checks

With the same platform preview, the focused NT host fixtures passed again
with private staging. The SMBus fixture captured the conflicting
two-port report and compared the restore attempt with the initial report,
including when the restore failed. The lost-report scenario also checked
that a bind at the unused BDF 16 left the slot empty and issued no PCI,
I/O or resource report calls. Removing the fresh-bind guard in a private
copy failed the empty-slot assertion. Corrupting the address high word
only during restoration failed the report comparison in both scenarios.

Open Watcom built and ran the staged VxD `acpitest` with a private staging
table. It identified both synthetic HID-over-I2C devices, and the compile
reported no missing includes after staging the ACPI identity types header.

The hash refresh command updated both private tables and a second dry run
found no changes. A wrong platform revision, a missing platform manifest
input and a malformed row in the VxD table each left both tables unchanged.
A planted failure replacing the second table restored the first.
