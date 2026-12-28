# NT input delivery host checks

The NT host suite used MSVC 6.0, the NT 4.0 DDK and WDK 7.1
against platform pin 0becd7e. The WDM fixture uses the pinned host
dispatch, simulated lower stacks and class callbacks. The keyboard
fixture exercises the real port input code with a fake kbdclass
connection.

- PS/2. Before the fix, retrying part of a batch repeated the button
  transitions at the channel. The fixed callback reports the same
  consumption as the class, with no repeated observations when the
  class queue is full, when the retry contains fewer packets, or
  when a new packet follows the remaining tail. Both mutations that
  lost the routed prefix failed the fixture.
- Composite HID over I2C. The baseline sent a second Left Ctrl make
  when the physical key and pinch overlapped and could break while
  one source held Ctrl. The fixed port sent one make and one final
  break with physical Ctrl held before pinch and pressed during
  pinch. All three mutations of the combined state and physical
  route failed. Source inspection found that the SMBus child has
  only a synthetic pinch producer. Its existing gesture and
  power fixtures also passed.
- Keyboard port power. The baseline PDO handler left S0 and D0
  blocked when a filter sat below the port. Successful S0 and D0
  through the filter reopened both the HID over I2C and SMBus
  routes. The fixture also checked that removal unlinked the
  association. All four mutations of lookup, system and device
  power completion, and removal failed.

The final suite reported 510 passing steps, zero failures and
331 of 331 mutations caught. The combined WDM fixture passed
2001 checks. The WDM keyboard-port fixture passed 141 checks
on the default run, and all eight named variants passed.
Legacy, x86 WDM and amd64 WDM builds passed their import and
link-map checks.

These are host observations. The pin clone, clean-clone and
staged-addition fixtures were excluded from final verification
because they require Git writes.

## Legacy pinch, wheel routing and grab access

The driver fixtures used MSVC 6.0 and the NT 4.0 DDK with platform pin
0becd7e. Against the prior driver, the added assertions failed for
the unmarked maximum-allowed grab, unsupported wheel axes, large
mouse motion and retry of declined physical Ctrl.

After the change the legacy input fixture passed 208 checks. The WDM
input fixture passed 241 checks on Vista and 7 profiles and 238 on
each of the seven other profiles. Both fixtures checked every
WheelMode on NT 3.51, NT 4.0 SP2 and SP3, XP, Vista and 7, with class
packets and a pending channel wait. The legacy control fixture passed
268 checks. The WDM SMBus and HID over I2C control fixtures passed 489
and 488 checks, respectively. The control and helper dispatch
fixture passed 182 checks, including 808h observation through an
unmarked file and refusal of 809h on a reduced-access duplicate.

The focused mutation run caught the planted access, routing, Ctrl and
arithmetic regressions. The WDK 7.1 x86 and amd64 compilers built the
affected WDM objects for each image. The MSVC 6.0 input objects had
no new wide-integer runtime helper references.

The legacy worker in the platform pin calls the image service at
PASSIVE_LEVEL on a wake or after a wait of at most 200 ms once
started. The PS/2, SMBus and HID over I2C service passes all call
NtInputService. The fixture exercised the retry directly with a fake
class callback. Full image builds, the complete suite and guest
readings remain for integration.
