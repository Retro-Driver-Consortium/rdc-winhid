# NT HID report handling

`hidparse.c` parses HID report descriptors using `src/core/hid/hidwalk.c`.
`hidin.c` translates keyboard, mouse and digitizer reports using the NT
portability layer. `src/core/hid/hidkeyboard.c` handles keyboard layouts,
key transitions and typematic. The NT image builds supply `usbinput.h`
from `src/nt`.

`test/thidin.c` exercises the NT and shared HID units. Run it with the
[NT host suite](../../../nt/README.md#host-tests).
