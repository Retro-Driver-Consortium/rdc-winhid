# usb-hid-touch

`usb-hid-touch` is a USB HID digitizer for the rdc-winhid HID tests: the three
absolute pointer devices QEMU had no model for.  It is opt-in (a new device
type), so no stock device changes.

```
-device usb-hid-touch[,kind=ptp|touch|pen][,input-mode=N][,scan-time=N][,caps=N][,debug=on|off]
```

## Kinds

| kind | what it is | report descriptor |
|---|---|---|
| `ptp` | a Windows Precision Touchpad | five fingers (tip switch, confidence, contact id, X/Y), contact count, scan time, one button on input report 1; a Device Capabilities feature report (report 2) and an Input Mode feature report (report 3) for the driver's mode switch |
| `touch` | a multi-touch screen | five fingers (tip switch, confidence, contact id, X/Y) and a contact count on input report 1 |
| `pen` | a pen digitizer | tip, barrel and eraser switches, in-range, tip pressure and X/Y on input report 1 |

`kind` defaults to `ptp`.  All three are one interface (class 3, subclass 0,
protocol 0), one interrupt IN endpoint (endpoint 1, 64 bytes), full- and
high-speed (bcdUSB 0x0200), vendor 0627, product 0002.

## How a test uses it

Put it on any USB controller and set the frame from the monitor; the current
frame is served on every interrupt IN poll (there is no NAK and no wakeup
edge to manage):

```
qemu-system-x86_64 -machine q35 -accel tcg -m 1G \
  -device qemu-xhci -device usb-hid-touch,id=pad,kind=ptp
```

then on the monitor:

```
qom-set /machine/peripheral/pad touch "500:500 600:600 b=1"
```

`touch` takes a frame, space-separated, in per mille of the surface
(0..1000, y downwards, clamped):

* `x:y` -- one finger (up to five; extra fingers are ignored);
* `b=N` -- the button mask.  `ptp`: bit 0 is the pad's button (the click).
  `touch`: bit 0 is the touch click.  `pen`: bit 0 tip, bit 1 barrel, bit 2
  eraser;
* `p=N` -- the pen's pressure, in per mille (`pen` only).

An empty string lifts every finger.  `qom-get .../pad touch` returns the
current frame in the same syntax.  `input-mode` (0 mouse, the default; 3 touchpad,
which Windows writes) is read and written by the HID GET_REPORT / SET_REPORT
feature requests and can also be set with `-device` or `qom-set`; a change
first sends one release report (no contacts, button up) in the old collection,
then the new collection reports nothing until every finger is lifted (an empty
`touch` frame).  In mode 0 the pad
sends the mouse report (id 4: button 1 and the first finger's relative
movement); in mode 3 the touchpad report (id 1).  `scan-time` (a 16-bit
offset in 100 us units added to the running scan clock) and `caps` (Device
Capabilities byte: low nibble contact count maximum 1..5, default 5; high
nibble button type, 0 depressible, 1 pressure pad) are likewise validated
qom-set properties; `reports` (read-only) counts the interrupt IN frames served.
Feature report 5 is the 256-byte certification status, all zero.  A test
that watches the report bytes can read them with a trace of the HCD or a
guest HID reader.

Coordinates scale as follows: `x:y` per mille to 0..4095 for the touchpad and
screen; to 0..10000 for the pen X/Y; pressure per mille to 0..4095.

## What it does not emulate

* Contact tracking across frames, lift reporting (confidence-only contacts),
  gestures; the mouse mode moves by the first finger's position change per
  report, and the certification status is zeros, not Microsoft's blob.
  The physical size is 4.00 x 2.50 inches.
* HID boot protocol, a second (mouse) interface, and SuperSpeed; the device
  is not migratable.
* The touch parser accepts the tp-ps2pad `x:y ... b=N` syntax; its PS/2
  `s=dx:dy[:b]` trackpoint form is not a USB device's and is ignored.

## Source ported

The precision touchpad descriptor is WINUSB 1.4's HID over I2C test
device, `test/qemu/i2c_hid_dev.c` (read from rdc-usb-core's
`external/USBNT/test/qemu/i2c_hid_dev.c`, SHA-256
`1730d9c38273b135e3bb95b34ae96a00b3d06ceaf62665fe8ec5e5e6e838465c`), lines
101-126 (`FINGER` and `rd_ptp`), 146-155 (`rd_tpad`), 157-167 (`rd_touch`) and
211-281 (`make_report` for `K_PTP`/`K_TPAD`/`K_TOUCH`), GPL-2.0-or-later.  The
`rd_ptp` descriptor was extended with the Scan Time usage (0x56) and a Device
Capabilities feature report (0x5e), and the report widened to five contact
slots.  The `touch` frame syntax and its parser follow WINUSB 1.4's
`test/qemu/tp-ps2pad.patch` (read from rdc-usb-core's
`external/USBNT/test/qemu/tp-ps2pad.patch`, SHA-256
`5cae2ebbc0867d8a8193dcd03b415a99b82cf17385d0c0b35ccd9ba3a62e3bd1`), the
`touch` comment and `set_touch` (patch lines 71-79 and 504-535),
GPL-2.0-or-later.
