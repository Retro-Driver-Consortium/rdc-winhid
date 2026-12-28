<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT settings host checks

Ran the NT host suite on Windows with MSVC 6.0, the NT 4.0 DDK and WDK
7.1. A temporary launcher skipped the pin clone, checked the pinned
checkout directly and supplied a simulated staged-addition status to
the pin check. The separate PowerShell pin check passed with 73 files.
The suite exited zero with 313 PASS and 0 FAIL step lines, including
210 individual mutation checks.

## Before and after

Before the driver changes, the new WDM I2C fixture failed
`I2cHid 0 starts no client and never touches the bus`. It started a
mouse client and changed the controller's state. Three subsequent
assertions also failed in that run. The settings fixture could not
compile against the old tree because the reader declarations were
absent.

The legacy I2C fixture passed 134 checks, including mode 0 with no
inventory access and one log line, mode 2 with declared candidates
only, and mode 1 with fallback allowed by the bus. The WDM fixture
passed 35 checks, including no bus access and one log line in mode 0
and normal startup of the declared target in mode 2.

The HID entry fixture passed 1882 checks. It supplied values in
Parameters and in the service key, observed precedence, absence and
clamping in both directions, and counted the registry calls at
PASSIVE_LEVEL. Its shared entry read the cache at DISPATCH_LEVEL and
verified that lookup and an elevated load made no registry calls.
It also checked missing, zero, one, two, and two out-of-range debug
levels, the raw log level carried in the banner, one range warning
per setting, and the shared entry's failure status. The image's port
creation was forced to fail during Init while the shared entry
succeeded. The wrapper still returned success.

All three legacy images and all six WDM builds passed the link, map
and import checks. The legacy maps named `DriverEntry` as the entry
and the WDM maps named `GsDriverEntry`. The maps placed
`PlatDriverEntry` in the corresponding shared host object.

The settings checker rejected an unknown Parameters name and a PS/2
name in the HID service's INF section in a temporary copy. The
generator check rejected a changed header. The unmodified header
matched the tables byte for byte.

## Settings review checks

Ran two NT host suites concurrently on Windows with MSVC 6.0, the NT
4.0 DDK and WDK 7.1. Each exited zero with 323 PASS and 0 FAIL step
lines, including 216 individual mutation checks. Both runs used
separate staging, build and TEMP/TMP directories. The HID entry
fixture passed 1882 assertions in each run, including the missing
DebugLevel case.

The read-only platform pin and header-fork checks passed. The
`pin clone`, `pin clean clone` and `pin staged addition` steps were
left out of both runs because they depend on Git writes.

Before the checker fix, `RdcGetConfig("DebugLevel", 0)` and
`OsGetConfig(RDC_SET_TouchNative, 0)` each produced exit 0 without a
diagnostic in the planted fixtures. After the fix, each produced exit
1 and named the setting and its assigned reader.

## Current wording status

- `i2c: I2cHid is 0; HID over I2C is off` and the whole
  [NT input settings page](../using/nt-settings.md) remain drafts.

## Earlier wording status

Record 0008, section 9 approved these lines, which the initial host record listed as drafts.

- `nt: %s %u.%u.%u.%u, log level %u (as read %u)`
- `nt: setting %s is %u, outside %u to %u; %u is used`

## Earlier package omissions

The current packages supply the settings for their builds and leave reserved names unwritten.
Legacy PS/2 and HID over I2C packages supply `ClockCheck`. The legacy
SMBus packages omit it because their image has no call to `NtClockCheck`.

The original checker reported the following omissions. REG and REGINI
reported the same names for each image. The list included names reserved
for later gesture, helper and stick work.

Every image and format reports these names.

`StickEnable`, `StickGain`, `StickMiddleScroll`, `TouchpadAccel`,
`TouchpadDragLock`, `TouchpadEdgeScroll`, `TouchpadPinch`,
`TouchpadScroll`, `TouchpadScrollSpeed`, `TouchpadSpeed`, `TouchpadSwipe`,
`TouchpadTap`, `TouchpadTapDrag`, `TouchpadTapTime`, `WheelMode`.

- HID over I2C INF also omits `I2cHid`.
- HID over I2C REG and REGINI also omit `BootWaitMs`, `ClockCheck`, `I2cHid`,
  `NoPollTimer`, `TimerResolution`, `TouchNative`.
- PS/2 INF also omits `DisableKeyboard`, `DisableMouse`, `MouseInvertWheel`,
  `Ps2`, `Ps2Touchpad`, `ReportWheel`, `StickDragHyst`, `StickDriftTime`,
  `StickExtDevice`, `StickInertia`, `StickJenks`, `StickMiddleButton`,
  `StickMinDrag`, `StickPressSelect`, `StickReach`, `StickSensitivity`,
  `StickSkipBack`, `StickSpeed`, `StickThresh`, `StickTwoHand`,
  `StickUpThresh`, `StickZTime`.
- PS/2 REG and REGINI also omit `BootWaitMs`, `ClockCheck`, `DisableKeyboard`,
  `DisableMouse`, `MouseAccel`, `MouseInvertWheel`, `MouseSpeed`,
  `MouseSwapButtons`, `NoPollTimer`, `Ps2MouseRate`, `Ps2MouseResolution`,
  `ReportWheel`, `StickDragHyst`, `StickDriftTime`, `StickExtDevice`,
  `StickInertia`, `StickJenks`, `StickMiddleButton`, `StickMinDrag`,
  `StickPressSelect`, `StickReach`, `StickSensitivity`, `StickSkipBack`,
  `StickSpeed`, `StickThresh`, `StickTwoHand`, `StickUpThresh`, `StickZTime`,
  `TimerResolution`.
- SMBus INF also omits `DisableMouse`, `MouseInvertWheel`, `ReportWheel`,
  `Smbus`, `SmbusTouchpad`.
- SMBus REG and REGINI also omit `BootWaitMs`, `ClockCheck`, `DisableMouse`,
  `MouseAccel`, `MouseInvertWheel`, `MouseSpeed`, `MouseSwapButtons`,
  `NoPollTimer`, `ReportWheel`, `SmbOwned0`, `SmbOwned1`, `SmbOwned2`,
  `SmbOwned3`, `SmbOwned4`, `SmbOwned5`, `SmbOwned6`, `SmbOwned7`,
  `SmbOwnedCount`, `TimerResolution`.

No guest or hardware run was performed.

## Empty loader registry path

Ran the NT host suite with the pinned platform, MSVC 6.0, the NT 4.0
DDK and WDK 7.1. Both runs omitted the three pin fixture steps that
require Git writes. The read-only platform pin and header checks ran.

Before the fix, the HID entry fixture failed for NULL and zero-length
loader paths because both left the settings at their defaults. The
suite recorded 322 PASS and 1 FAIL. After the fix, both paths read
values from Parameters and the fallback service key. The over-long
and unterminated service names used defaults without registry calls.
The fixture passed 2416 checks and the suite recorded 323 PASS and
0 FAIL.

## Reader and package checks

In an earlier focused run, the checker accepted a WDM package write for
an image excluded by a qualified systems field. The generator and checker
also accepted an unknown image and a WDM image outside the row's NT images.
The next run rejected each case and reported the separate child INF's
missing `MouseInvertWheel` value.

A subsequent run showed the checker accepting an unknown reader, missing
`TouchpadPinch` and `TouchEnable` readers, and installer writes and source
calls using a reserved row. With the strengthened check the generator and
checker rejected the unknown reader, and the checker named the missing
readers and rejected the reserved writes and calls. It also rejected a
reserved row outside the documentation section for settings with no
effect yet.

With the previous checker, deleting the legacy `Ps2MouseRate` consumer,
putting the helper's `HelperTimer` in a driver INF, and writing the
WDM-only `TouchNative` in the legacy HID REG file all returned exit 0.
The build-specific check returned exit 1 for each and named the package,
setting, image and target systems. Moving the `MouseInvertWheel` call
under `USB_WDM` left its INF coverage intact and made the checker reject
the legacy writes. The strict check passed on the unmodified packages.

The focused legacy HID entry fixture used MSVC 6.0, the NT 4.0 DDK and
the pinned platform. Before the table change it found 18 registry queries
for `TouchNative`. After the change it passed 2890 checks with no legacy
query for that name. No guest or hardware run was performed.

## Legacy ClockCheck reader

Ran the settings checker fixtures on Windows. Before the fix, all
four new fixtures failed because the checker accepted the SMBus REG
and REGINI writes and accepted removal of the call in either legacy
PS/2 or HID over I2C. The call removal left lookalikes in a string,
a comment and a WDM-only branch. The focused run recorded 23 PASS
and 4 FAIL. After the fix it recorded 27 PASS and 0 FAIL. The package
default and staged layout hash checks also passed.

In the pinned host, both entry points call `NtOsInit`, which reads
`DebugPort`. Both entry points read `DebugLevel`. The shared legacy
entry reads `BootWaitMs`, `NoPollTimer` and `TimerResolution` for all
three legacy images.
