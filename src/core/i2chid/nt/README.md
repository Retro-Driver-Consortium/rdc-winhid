# NT HID over I2C

`i2chid.c` and `i2chid.h` implement the HID client of the platform I2C bus
interface. The NT image builds supply the portability and platform headers.

`test/ti2cpm.c` and `test/ti2cstart.c` use the pinned platform controller
and legacy adapter as fixtures. The
[NT host suite](../../../nt/README.md#host-tests) stages them together.
