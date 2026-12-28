<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Serial touch on Windows 95, 98 and Me

RDCHID.VXD uses VCOMM to open one serial touch screen. Install
RDCMOU.DRV for absolute pointer delivery. Leave the port enabled in
Windows and close any other software that uses it.

## Set the port

Setup cannot find a serial touch screen; name its port in Setup. In the
Setup window, tick "Serial touch screen", then choose the port and the
controller. To run without windows use
`SETUP.EXE /yes /serial=COMn[,baud][,controller]`, for example
`SETUP.EXE /yes /serial=COM2`. The controller `auto` is the default. `/noserial`,
or clearing the box, removes the port. Restart Windows after Setup.

Serial touch needs the RDC WinHID mouse driver. With another maker's, Setup
says "SYSTEM.INI names another mouse driver." and does not add the port;
restore Windows' own mouse driver and run Setup again.

Setup refuses a port that Windows does not have, a port of a serial mouse or
a modem, and COM1 while `/COM1` reserves it. Removing RDC WinHID puts back
what `SerialTouch` held before Setup,
if the value is still the one Setup wrote. A value you set yourself is kept until
you give a switch or change the box.

## The value

Set `SerialTouch` (REG_SZ) under `HKLM\Software\RDC\WinHid` and restart
Windows. An empty value leaves serial touch off. The format is
`COMn [baud] [auto|elo|mtouch|penmount|egalax|elo6b|elo4b|elo3b|penmount6000|penmount3000]`.
For example, `COM2 penmount` selects PenMount 9000 at 19200 baud. The
default controller is `auto`. `elo` is the ELO SmartSet format; `elo6b`,
`elo4b` and `elo3b` are the older ELO 6-, 4- and 3-byte formats.
`penmount6000` and `penmount3000` are the PenMount 6000 and 3000
formats. ELO in every format, MicroTouch and eGalax use 9600 baud by
default, as does `auto`; PenMount 9000 and 6000 use 19200 baud and
PenMount 3000 uses 38400 baud. `auto` recognizes ELO SmartSet,
MicroTouch and eGalax only: specify any other controller explicitly. The port uses 8 data
bits, no parity, one stop bit and DTR and RTS asserted.

Use the same `Touch*` settings key as [HID over I2C touch](winhid-touch-i2c.md)
for tap timing, press and hold and orientation. A serial screen moves no
pointer until it is calibrated: run `RDCHCF32 /CALIBRATE`, touch the screen
when asked, then touch the four targets. The calibration stays after a
restart. With the controller left at `auto`, touch the screen once before
calibrating so that the driver can tell which controller it is. With the
controller left at `auto`, a short first touch after each start may do
nothing while the driver recognises the controller. Naming the controller in
Setup avoids this. These serial
controllers report one contact. A still hold produces a right click when
the finger lifts. The touch control path can reload the registry while the
port is open. If RDCHID cannot read the settings key or `SerialTouch`,
it keeps the current port, settings and calibration. A synchronous
reload returns `ERROR_READ_FAULT` (30). A queued reload reports the read
fault in the driver log. At startup a read fault leaves serial touch off
and is logged. A missing key or an absent or unusable `SerialTouch`
value selects no port.

With `TouchEnable` set to 0, RDCHID closes the port and the touch control
functions are unavailable. Restart Windows after setting `TouchEnable`
back to 1.
If `SerialTouch` names no port, or the port is closed, restart Windows
after changing `SerialTouch` to apply the new setting.

These shared settings have no effect on a serial screen.

- `TouchNative` chooses native delivery on hosts that support it.
  `TouchFeedback` has no effect yet.
- Pen press and hold uses `TouchPenHold`. Serial controllers report finger input.
- Two-finger gestures use `TouchTwoFingerTap`, `TouchTwoFingerTapTime`,
  `TouchTwoFingerScroll`, `TouchScrollStep`, `TouchNaturalScroll`,
  `TouchHorizontalScroll`, `TouchPinchZoom`, `TouchZoomStep` and
  `TouchZoomCtrlHold`.
- Three- and four-finger gestures use `TouchMultiFinger`,
  `TouchThreeFingerTap`, `TouchThreeFingerLeft`, `TouchThreeFingerRight`,
  `TouchThreeFingerUp`, `TouchThreeFingerDown`, `TouchFourFingerTap`,
  `TouchFourFingerLeft`, `TouchFourFingerRight`, `TouchFourFingerUp` and
  `TouchFourFingerDown`.

> Press and hold needs a controller that keeps sending packets while the
> finger rests, because 250 ms of silence counts as a lift.

> On COM1, refusal 55 with status 0 can also mean that RDCHID could not
> read the platform driver's options during 60 seconds of polling.

`/COM1` alone in RDCHID's or PLAT's options reserves COM1 and causes
refusal 56, with or without `/D`. If the port is busy or missing,
refusal 55 records the COM number and the VCOMM error. RDCHID retries about every two seconds for up to one minute and clears
the refusal when the port opens. If a USB-to-serial adapter drops out,
RDCHID closes the failed handle and starts a new retry window.

RDCHID combines the serial, I2C, PS/2 and platform pointer button levels.
A button stays down until all sources holding it release it.

A known foreign mouse driver keeps the serial port closed with refusal 2
unless an RDC mouse client registers. If that route is lost, RDCHID
releases held serial buttons and keys and makes serial touch controls
unavailable.
