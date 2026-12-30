# 0017 - Windows 95, 98 and Me: an SMBus touch pad is not set up again after a removal
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Fixed after release 0.0.1.0, read on an emulator. Not tried on the
reporting machine.

**Observed** (a ThinkPad P14s Gen 1 with Windows 98 SE, read from its Setup log
and its reports). A first installation set the touch pad up over SMBus. After a
removal and a restart, two installations, the first with release 0.0.1.0, left
the SMBus controller out ("Not present, left as it is") and ended without a
word about it on the screen. The pad then worked over PS/2 with fewer features.
The saved report listed the controller without a name.

**Reproduced on an emulator** (95 OSR2, 98 SE and Me with an SMBus RMI4 pad),
with release 0.0.1.0 and with a later build: the removal deletes `DeviceDesc`, `Class`,
`ClassGUID`, `Mfg` and `Driver` from the controller's key under `Enum`. After the
restart Windows neither names the controller again nor asks for a driver, and
Device Manager does not list it. The next Setup asks the device installer for
it and gets "not present". With `Class` = `Unknown` alone put back, the same
Setup sets it up; with `DeviceDesc` alone it does not
([readings](../testing/setup9x-smbus-again.md)).

So every such computer lost its SMBus pad when RDC WinHID was removed and
installed again. A controller that had a driver before did not get it back at
the removal either, as the job for it asks for the same list: read on 98 SE
with an INF made for the test.

**Change.** A removal writes the controller's name and class back, those it had
before Setup or Windows' own, and no longer deletes them. An installation
writes them to a controller an earlier removal left without. A controller that
is there and still cannot be set up is named in the manual steps at the end
([record 0033](../design/0033-9x-setup-engine.md), section 8).
