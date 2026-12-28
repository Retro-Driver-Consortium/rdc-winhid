<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHIDI settings on Windows NT

RDCHIDI serves firmware-described HID devices through the platform I2C
driver. On NT 3.1 to 4.0, Setup installs both
([how](nt-settings.md#i2c-touch-pads-and-touch-screens-on-windows-nt-31-to-40)).
The stock PS/2 stack can continue to serve attached PS/2 devices.

## Calibration

A touch screen or pen on I2C can be calibrated with
`RDCHCF32 /CALIBRATE` (`RDCHCFN /CALIBRATE` on NT 3.1 and 3.5), by an
administrator at the console. On NT 3.1 to 4.0 Setup adds the item
**Calibrate touch screen**. Calibration is optional: without a saved
fit the screen uses its factory alignment, and resetting the
calibration returns to it. The fit is stored under the RDCHIDI
service's `Parameters\Calibration` key. It needs firmware that names
the I2C controller in ACPI; without that name the screen still works
and cannot be calibrated. Some laptops, ThinkPads most often, are like
that.

## Windows 2000 through 7

Install with "I2C touch pad, touch screen or keyboard" ticked and restart
Windows. Setup installs the I2C controller driver and this driver.

### ELAN I2C touch screens on Windows 2000 to 7

The ELAN row says "Not found" at first. Run Setup again, tick "Untried ELAN I2C
touch screens", install and restart.

On Windows XP, if the Found New Hardware wizard opens after the first restart,
click Cancel.

On Windows 2000, if a wizard says during the second Setup run that it cannot
find a driver for an unknown device, choose "Skip driver installation" and
continue. If Windows says "Digital Signature Not Found" after the last restart,
click Yes.

After the restart that follows the second Setup run, Windows XP shows the Found
New Hardware wizard three times, for HID over I2C Device, Keyboard and Mouse
(RDC). In each, choose "No, not this time" and click Next, leave "Install the
software automatically" and click Next. If Windows says that the software has
not passed Windows Logo testing, click Continue Anyway. Then click Finish.

At the end, Setup may ask you to run it again. You do not need to.

### Installing by hand

The steps below are for installing by hand.

1. Keep a working keyboard and pointer, and install the I2C controller
   driver (`PLATI2C.INF`) first. Keep each package complete, with its
   catalog file.
2. Take `RDCHIDI.INF`, `RDCHIDK.INF`, `RDCHIDM.INF`, `rdchidi.sys` and
   their catalog files from the `nt-x86` or `nt-x64` folder of the package
   into one folder.
3. In Device Manager, use **Update Driver** and **Have Disk** on the
   controller's `PLATI2C\HID` child. Select
   **HID over I2C Device (RDC)** from `RDCHIDI.INF`.
4. The report descriptor determines whether the device supplies a
   Keyboard child, a Mouse child or both. For unconfigured children,
   use **Have Disk** with `RDCHIDK.INF` or `RDCHIDM.INF`.
   The packages use the stock keyboard and mouse class drivers.
5. Restart Windows. If new children appear after restart, bind them
   and restart again. Check keys, motion, buttons and scrolling.

The HID function opens the target identified by its own child device
and retries if the bus interface or target is temporarily unavailable.
It sends HID SET_POWER(SLEEP) before the controller powers down and
before a private _PS3. The controller resumes first. The client worker
retries if the controller is still returning not-ready. The HID device
does not provide a system wake route.

Leave the firmware ACPI HID devnode, such as a PNP0C50-compatible
device, without a separate driver. The platform may evaluate _PS0,
_PS3 and _DSM privately and leaves _INI to Windows. Private AML
mutexes cannot serialize shared operation-region access with
Windows ACPI evaluation, so updates there can race.

### Removal

Uninstall the Keyboard and Mouse children before uninstalling their
HID over I2C Device (RDC). Repeat for other I2C HID devices before
removing the controller. Before restarting, identify this driver's
OEM INF copies in the Windows INF folder by their original package
names and remove the corresponding `oemN.inf` and `oemN.pnf`.
Restart Windows.

## Settings

Use the [NT input settings](nt-settings.md) for the RDCHIDI Parameters
key, defaults and ranges, including wheel and child-port options.

The [touch settings table](../../src/include/touch-settings.tsv) lists the
defaults, ranges and action codes for the screen and pen engine. It covers
`TouchHoldTime`, calibration and orientation, the tap and scroll settings,
the three- and four-finger actions, and `TouchZoomCtrlHold`.

Before Vista, horizontal scrolling goes to RDCHMON. The driver
drops it when RDCHMON is absent or `WheelMode` is 1. Set
`TouchHorizontalScroll` to 0 to turn off horizontal scrolling on every
system. A screen pinch requires native Windows wheel messages and
WheelMode 0 or 1.

A screen or pen with a mouse collection uses the legacy pointer path if
the device declines the Device Mode switch. A screen or pen with no mouse
collection can use the engine without a Device Mode feature. On Windows 7
the WDM driver reads `TouchNative` and always translates input.
`TouchFeedback` has no effect yet. `SerialTouch` is not a setting of RDCHIDI;
see [serial touch](nt-settings.md#serial-touch-on-nt-31-through-7).
