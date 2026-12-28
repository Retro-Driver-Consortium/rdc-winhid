<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0040: Windows 95: winhid moves the pointer for USB touch screens

Status: Proposed

Adds to [record 0002](0002-touch.md), section 25.8, and [record 0007](0007-rdchid-vxd.md).
Setup offers these screens (`S9X_USB_SCREENS_95` is 1; maintainers: in
release 1).

## The fault it avoids

The HID class of rdc-usb-windows on Windows 95 posts an absolute pointer
through VMOUSE. There the first touch after a start can press at the old
place and leave the button down.

## The route

RDCTOUCH.SYS hands the decoded pointer to RDCHID.VXD, and RDCMOU.DRV gives
it to USER, as for serial and I2C touch screens.

- A source is opened only where the mouse client is registered or SYSTEM.INI
  is read to name RDCMOU.DRV.
- At the start of a device, RDCTOUCH.SYS hosted on rdc-winwdm on Windows 95,
  and not in native mode, asks VMM for the DDB of RDCHID.VXD and reads its
  service count. With the service there and a source opened, the report
  descriptor has the keyboard collection and the vendor collection alone, so
  no HID class has a pointer to post. Otherwise the descriptor is as before
  and the pointer goes through HID.
- Keys (Ctrl of a pinch, the hold keys) stay on the HID keyboard collection.
  A wheel that no reader takes goes to the VxD with the pointer report.
- The pointer collections' two button levels become one level per screen.
- No change is needed in rdc-usb-windows 0.2.2.0 or rdc-winwdm 1.8: the
  image makes its two VxD calls as their hidclass.sys does.

## Service HID_Screen_Touch (index 3 of RDCHID.VXD)

ESI points to `struct hid_screen_call` (`src/include/hidscreen.h`); EAX
returns the result. It is callable at interrupt time.

| Operation | Does | Results |
|---|---|---|
| Open | gives a source id; ids are not used twice; 4 sources | OK, refused, closed |
| Report | position (0 to 65535) or motion, wheel, buttons of one source | OK, busy, refused, closed |
| Close | releases the source's buttons; taken at any time | OK |
| Release | the same, and the source stays open | OK |

- Refused: another mouse driver owns the pointer (coexistence check, or
  SYSTEM.INI as far as it has been read with no client registered), another
  size or version, an id that is not open, or no free source. Closed: Windows
  is ending or RDCHID.VXD is stopping.
- A button change goes to USER at the position it was made, also when motion
  of another mouse arrives before it is delivered; that motion follows it.
- Busy: the report changes the buttons held, and either the queue of button
  changes is full or motion or a wheel that this source gave is not delivered
  yet, so its reports stay in order. Nothing is taken then, so no press or
  release is lost. Another mouse alone never puts a change off: what it moved
  or turned follows the change, or goes with it for a report in relative
  motion. So a mouse that keeps moving does not hold a touch or a lift back.
  RDCTOUCH.SYS
  keeps the report and asks again after one tick. With no mouse client
  registered nothing drains the queue, and nothing is kept back. When
  RDCTOUCH.SYS's own queue fills behind such a report, it drops the oldest
  plain move, not a button change.
- The buttons of every source are dropped at the exit messages and when the
  coexistence check blocks the pointer.
- While a source is open RDCHID.VXD refuses a dynamic unload. It is loaded
  statically.

## Releases in RDCTOUCH.SYS

| Event | What releases |
|---|---|
| Lift, capture, reload, a gesture dropped | the releases owed, sent in order as reports |
| Reader halted or device gone | release, the source stays open |
| Power down | release, the source stays open |
| Stop, remove, surprise removal, failed start | close |

## Setup on 95

The route of a USB touch screen needs
`RDCHID.VXD`, `mouse.drv` and the screen's own driver
(`rdchkind.tsv`), so Setup installs RDCHID.VXD and RDCMOU.DRV with it and asks
for a restart. No PS/2 or SMBus binding follows from it. With another mouse
driver in SYSTEM.INI the screen is not offered and keeps the driver it has.
A removal gives the screen back before the files go, and a deselection keeps
RDCHID.VXD and RDCMOU.DRV until the screen is given back. A PS/2 mouse that
was not selected works on under RDCMOU.DRV, as beside a serial screen.

## Limits

- With the queue of button changes full (15 not yet delivered), a release is
  only the new level; a press of the same button by another mouse before
  delivery hides both, as between any two mice.
- Changing the mouse driver after Setup leaves the pointer of the screen
  without a taker: run Setup again.
- Keys and wheel travel by different paths, so the order of the Ctrl of a
  pinch against its wheel is not fixed.
- Before the restart that loads RDCHID.VXD, the pointer goes through HID.

## Tests

Host: the service through the VxD's table (ids, releases, busy, refusals,
exit, unload), the driver's route with a model of the service, Setup with the
switch on both ways and with another mouse driver.

Guests (95 RTM and OSR2, with rdc-usb-windows 0.2.2.0 and rdc-winwdm 1.8),
not run yet: the first touch after a start, 6 starts each; drag, double tap,
press and hold; a USB mouse and keyboard beside it, the mouse moving during a
touch; unplug while held; restart; calibration with the calibration program;
removal of winhid.
