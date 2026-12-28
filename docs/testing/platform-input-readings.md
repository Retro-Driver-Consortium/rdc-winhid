# Input readings from the platform drivers

These readings describe the platform builds named by the original
records.

- [9x guest readings](../from-platform/testing/9x-guest-readings.md)
  cover installation, first start, mouse input and removal with the
  original PLAT installer. The [ALPS and install readings](alps-v2-readings.md)
  cover additional emulator runs.
- The [9x module tests](../from-platform/testing/9x-module-tests.md)
  used the WINUSB 1.4 fixtures. PS/2 passed 44 checks and SMBus passed
  14 checks with Open Watcom 2. The x86 GCC HID test recorded pointer
  motion 240, 0, wheel -4 and one press each on the left and right
  buttons. Its run read 179 input reports, five empty, from the fixture.
- The [NT host tests](../from-platform/testing/nt-host-tests.md#split-ps2-and-smbus-images-record-0004-section-9-step-1)
  on MSVC 6.0 and the NT 4.0 DDK recorded 64 mock PS/2-to-SMBus hand-off
  checks and 80 SMBus power checks. They also exercised queued pointer
  data, button release, keyboard delivery during hand-off and PS/2
  input after refusal or hand-back. The same record has WDM sections
  for the PS/2 filter, SMBus and HID over I2C.
