<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID.VXD Status host checks

The Open Watcom lifecycle fixture used the assembled VxD DDB control
entry and the shared Status core. It checked that admission exposes the
capability even with no rows, that the tray reads the complete empty
census as No device, and that closed admission clears the capability and
rejects Status without writing output. It also checked the
short-buffer retry header and overflow bit, and full responses for a
PS/2 pad, SMBus pad, and the screen and pen of a single I2C device.
The production tray decoder read the VxD reply and selected Touching
with the pad also present. The fixture checked that the PM and V86
version path leaves the DIOC-only capability clear.

The I2C lifecycle fixture bound a device, forced it into mouse
fallback, stopped it, and bound it again. The mouse collection is
outside the census, so the fallback retired both rows. The tray decoder
read the empty reply as No device. A pad that then took the vacant slot
kept its row and generation through the fallen-back device's poll and
stop. Rebinding published a new generation. Closing driver admission
made the old endpoint refuse Status. The Open Watcom suite rejected two
altered I2C clients, one that kept the fallen-back rows and one that
kept the vacated slot. The GCC shell suite rejected twelve altered copies.
The cases cover capability in an empty census and after closure,
acceptance after endpoint closure, undersized output, missing overflow,
an omitted collection, stale I2C and pad rows after stop, generation
reuse and acceptance of a nested Status copy.
The GCC check verified serial screen state and rejected a missing serial start and a serial row shown while the port is not served.

The Open Watcom and NASM build checked stack use, runtime imports, the
link map, and the DDB export. The module tests and keyboard log
inventory checks passed. The Windows 95, 98 and Me guest readings
remain owed.
