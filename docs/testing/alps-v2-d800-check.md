# ALPS v2 pad check on a Dell Latitude D800 or D600

This procedure exercises the ALPS v2 DualPoint touch pad and pointing
stick in native absolute mode and checks relative mouse fallback.
The Latitude D800 pad answers the E7 report with 63 03 C8 and the D600
answers with 22 02 14. Record the laptop model and BIOS and Windows
versions. Keep a second mouse or a working keyboard available.

1. On Windows 98 SE or Me, follow the [RDCHID install guide](../using/rdchid-install.md)
   and restart. On Windows 2000 or XP, use the [RDCPS2 filter install](../using/nt-settings.md#ps2-filter-on-windows-2000-through-7)
   with `RDCPS2.INF` and restart.
2. Move the pointer with the pad and the stick. Try the left, right
   and middle buttons on both, a tap on the pad and a drag along
   the right edge to scroll. Press a button while pushing the stick
   and release while touching the pad. Repeat with the pad and stick
   roles reversed. The button should release in both cases.
3. Record speed and any jumps, freezes or loss of the pointer after
   restart. Slow relative motion without tapping or edge scrolling
   can indicate mouse emulation. On NT, use diagnostic logging with
   a serial port base as described in [NT settings](../using/nt-settings.md#for-development).
   Look for a detection line beginning with ALPS v2.
4. Follow the applicable driver's removal steps, restart, and check
   that the stock mouse still works in relative mode.

See the [historical platform emulator readings](alps-v2-readings.md)
for the emulated ALPS v2 and relative fallback cases.
