<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT Status dispatch host checks

This record covers slice S1b of design record 0013. The focused tcontrol
runner used MSVC 6.0 and the NT 4.0 DDK. The fixtures supply control
requests and synthetic provider rows through the real dispatch.

The first legacy run failed on the Status capability and replies. The
first WDM runs reached the Status assertions and stopped on an access
violation in the existing PnP fixture. Its shared device was marked as
a keyboard port without the pinch extension required by that port.
With the corrected fixture and the original dispatch, all three
executables exited 1 on the Status assertions.

With Status enabled, the legacy PS/2 fixture passed 916 checks, WDM
SMBus passed 1138 and WDM HID over I2C passed 1137. The checks covered
the empty block, pad layout, active and withheld revisions, buffers of
15 and 16 bytes and a full reply, a handle with zero desired access,
invalid rows, and stale handles. Legacy staleness was simulated by
marking the control device deleted. WDM staleness followed removal.

The three legacy images and the six WDM x86 and amd64 images linked
with the regular build steps, using the NT 4.0 DDK and WDK 7.1.
The import-floor and link-map checks passed. The log argument check
passed. The structural log check reported inventory seals and new
references for the lane to review. No guest or physical device was
used in these checks.

## Legacy ProductSuite and I2C digitizer activity

The MSVC 6.0 host run passed tinputops and tinputops_wdm with 222 and
257 checks. The legacy registry fixture exercised absent key and path,
absent and zero-length values, whole-entry case-insensitive matching,
and unreadable or malformed values. All eleven ProductSuite mutations
failed their respective assertions.

The focused thidin, thidin_wdm, ti2cstatus, ti2cpm and ti2cstart runs
passed. With the touch engine disabled, synthetic I2C reports through
the real legacy input path published screen contact, pen tip and hover.
The fixture observed tracked-contact lift, pen departure, console epoch
invalidation, cached packet rejection, reset and sleep. All six legacy
digitizer mutations failed their assertions.

The legacy NT build, both WDM I2C builds, the legacy RDCTOUCH build and
the log inventory check exited 0. The focused control runner exited 0
for legacy PS/2, WDM SMBus and WDM HID over I2C with 989, 1203 and 1202
checks. These runs used host fixtures and build checks.
