<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0003. Deliver horizontal wheel input on Vista and Windows 7

Status: Accepted.

The NT pointer port sends AC Pan to mouclass on Vista (6.0) and Windows 7
(6.1). Use the existing PsGetVersion kernel export lookup at port
initialization. Drop Pan on other or unknown versions. This supplies the
native horizontal wheel part of record 0001, row G2. Earlier systems still
await the helper in row B3.

Send a horizontal-only record after any motion, buttons and vertical wheel
record in the same delivery. MOUSE_HWHEEL (0x0800) is the flag from the
WDK 7.1 ntddmou.h mouse button flags. ButtonData is the signed Pan detent
count times 120, positive to the right. Keep the current MouseInvertWheel
handling for relative events and keep existing vertical wheel handling.

Exercise the class callback in the NT host suite for both supported
versions, older and unknown versions, both directions, inversion, and
reports containing both axes. Verify that the old implementation and four
altered copies fail the host assertions.
