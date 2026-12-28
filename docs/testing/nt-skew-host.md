<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT input skew host checks

Used MSVC 6.0, the NT 4.0 DDK and WDK 7.1 on Windows against the
pinned platform checkout. The standalone pin check passed for 73
referenced files.

The host suite exited zero with 324 passing steps and no failures.
It ran 23 host executables in 31 runs and caught all 210 mutations.
All three legacy input images and all six WDM input images passed
their build, map and import checks. The x86 and amd64 touch
minidriver builds also passed. A temporary launcher omitted the
Git-writing fixture block, so pin clone, pin clean clone and pin
staged addition were not run.

## Before the changes

With `acpi.c` still in the legacy PS/2 source list, the ordinary
optimized link discarded its unused functions. A second link of that
same source list with `/INCLUDE:_AcpiInit@0` and
`/INCLUDE:_AcpiTable@4` put both functions in the map from
`acpi.obj`. The map check rejected the link output with
`map scan: ACPI symbols present in legacy rdcps2: AcpiInit, AcpiTable`.

Built the refusal fixtures against the previous image code. The legacy
pad fixture failed when it expected no input port for PS/2 with
`platnt` or `platps2`, and for SMBus with the combined driver object
present. The legacy HID fixture failed when it expected no port or
provider activity with `platnt` present. The WDM fixture failed each
`platnt` AddDevice case and the PS/2 UpperFilters case. The legacy
positive control still created its ports.

## With the changes

The legacy PS/2 map has neither ACPI symbol. The legacy SMBus map
still contains both symbols for the firmware ID whitelist.

- `tpadif` passed 424 checks. The refused legacy PS/2 and SMBus
  images made no input-port creation calls and released the platform
  references. The same inputs without a conflicting driver still
  started.
- `thidiimg` passed 1892 checks. Refused legacy HID left the provider
  and input ports idle. The normal provider retry and shutdown still ran.
- `twdm` passed 768 checks. A named device or live driver object left
  all three WDM images unattached. A case-insensitive exact `platps2`
  entry refused the same mouse. A different PDO, a prefix-only match
  and a value of the wrong registry type still attached.

The fixtures stub the platform probes and registry. No guest or hardware
run was performed. The pinned combined driver has an anonymous shutdown
device. Its driver object can be looked up on NT 4.0 and later. Detection
of that build on NT 3.x needs a named marker in the platform image.

## WDM instance key and per-image AddDevice checks

The WDM fixture places UpperFilters in the Enum instance key and leaves
Device Parameters empty. It models two instances of the same device ID,
each with a distinct driver key. The registry instance names include the
parent prefix Windows can add to a bus-relative instance ID.

With the original wdmps2.c, the updated fixture built and failed
"platps2 blocks only the matching mouse". With the instance key lookup,
the same mouse was refused, the sibling still attached, and the prefix
and registry-type controls still attached. The fixture checked release
of the Enum handles, the returned ID, the query IRP and the device
reference.

The PS/2 build ran 758 checks. The SMBus and HID-over-I2C builds each
ran 8 skew checks with their own image define. Both the named-device
and live-driver-object platnt probes left zero FDOs created. PS/2 returned
STATUS_SUCCESS. SMBus and HID over I2C returned STATUS_UNSUCCESSFUL.
The copy that opened Device Parameters failed the matching-mouse check.
Swapping the two AddDevice statuses failed the status check in each of
the three builds.

The NT host suite exited zero with 351 passing steps, 34 runs of 26 host
executables, and all 220 mutations caught. All three legacy input
images, all six WDM input images and both touch minidriver builds
passed their build, map and import checks. The separate pin check
passed for 72 referenced files. The pin clone, pin clean clone and
pin staged addition fixtures were omitted because they require Git
writes. These were host checks. No guest or hardware run was performed.
