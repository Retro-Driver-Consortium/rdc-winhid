# DOS and 9x HID over I2C

This folder holds the DOS and 9x HID over I2C module (`i2c.c`) and its host test (`test/i2ctest.c`, `test/tp.h`).

Recorded forks from rdc-platform-drivers at 4dbd3ec

- `i2c.c` from `src/i2c/i2chid/i2c.c`

The forked files arrived byte-identical. The move-check builds still use
the fork's direct-controller path. In the RDCHID build, `i2c.c` and
`i2c-client.inc` use the bus table supplied by PLAT service 1 (design
record 0007, section 7). The client takes an image reference before
registering, takes owner references on attach, and sends HID sleep
before releasing an owner on hardware detach. The VxD retries a
registration that is not ready from its system VM event. Its own poll
timer drives the report and touch engines.

The client requires PLAT 0122h or later, the bus-table capability, and
both platform input capability bits clear. At the pin, Step A PLAT.VXD
reports 0122h and 80000012h (VALID, BUS, INTREE_I2C).
`src/vxd/coexist.c` holds winhid's I2C client because INTREE_I2C is set.
RDCHID's `/NOHIDI` disables its HID over I2C client before it calls service 1. PLAT's `/NOI2C` disables the
platform I2C driver that supplies the bus table. Only entries flagged as
probed by a complete platform inventory are eligible for legacy descriptor
probing.

On Windows 95, 98 and Me the module tries the touch host after the
precision touchpad path and before the HID mouse parser. The touch
host owns a screen or pen only after a successful mode switch.

With `WATCOM` set to the Open Watcom 2 kit, run
`python -B src/vxd/test/modtest.py --i2c` from the repository root
to build and run the standalone module host test. Run
`src/vxd/test/test.cmd` to exercise the RDCHID client against stub tables
and the pinned platform's `i2cif.c` with a mocked controller. Then run
`sh src/core/i2chid/dos9x/test/i2ctouch-mutants.sh` with GCC to check
altered copies of the glue against the same fixtures.

With `HID_I2C_ASK_FIRST` (off by default; for a DOS module, whose device
may be a keyboard the firmware types) a device's report descriptor is read
before its power is set and before RESET. One with neither a pad nor a
pointer is left as found: no SET_POWER, no RESET, no SLEEP. So is one that
can send letters, though it is a pad too: it may be the PC's keyboard. Other
keys, as of a number block, do not matter. A device whose
report descriptor cannot be read by then is powered and reset as without
the option, since a pad may sleep at the start; it gets no SLEEP until it
has turned out to be a pad or a pointer, and where it is neither it is left
powered on and not tried again before the PC starts anew. A device that
tells another report descriptor after its RESET is judged once more by that
one. Host test:
`PLATFORMDIR=... sh src/core/i2chid/dos9x/test/askfirst.sh OUT`.

`HID_I2C_MODULE_KBD`, off by default and used with `HID_I2C_ASK_FIRST`,
gives a DOS module the keyboards. Its host says whether one is wanted
(`plat_kbd_wanted`); without that a device that can send letters is left as
found. When the host does not want it any more, it is let go with no SLEEP.
While one is wanted no failed set-up is final, since the device may be the
PC's only keyboard: it is made again about once a second, without end, in
short steps from the poll and with no SLEEP (`later_poll`).
A keyboard that stops answering, or any device after `hid_i2c_again` (a
resume), is powered and reset again in place, with no wait in a poll. Host
test: `PLATFORMDIR=... sh src/core/i2chid/dos9x/test/modkbd.sh OUT`.

`HID_I2C_ASK_TOUCH`, off by default, lets the touch engine's own parser
admit a screen or a pen that the pointer's does not; the module links
`twhid.c` then. It has no host test here.
