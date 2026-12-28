/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_TOUCH_DESCBUILD_H
#define RDC_TOUCH_DESCBUILD_H

#include "twcore.h"

#define TOUCH_REPORT_ABSOLUTE 1
#define TOUCH_REPORT_KEYBOARD 2
#define TOUCH_REPORT_RELATIVE 3
#define TOUCH_ABSOLUTE_BYTES 8
#define TOUCH_KEYBOARD_BYTES 9
#define TOUCH_RELATIVE_BYTES 6
#define TOUCH_POINTER_BYTES TOUCH_ABSOLUTE_BYTES

/* Length query with NULL. A short buffer returns 0 without a partial descriptor. */
unsigned TouchBuildDescriptor(tw_u8 *buf, unsigned capacity);

/* At least TOUCH_POINTER_BYTES available. Copy the output event into pending.
 * Call once even for zero motion, then repeat with the same pending event
 * until its relative fields for this report are zero. Queue each report in
 * order before starting the next event. Return bytes including the ID.
 * REL selects report 3 (ID, buttons, dx, dy, wheel, AC Pan) and consumes
 * dx, dy, wheel and hwheel. Other events select report 1, retain the absolute
 * position, and consume wheel and hwheel. Buttons and keys are retained.
 */
/* In a built descriptor, turns the relative mouse collection into one of no
   usage, which no mouse driver takes; collections, ids and lengths stay.
   1 when the collection was found. */
int TouchUnclaimRelative(tw_u8 *descriptor, unsigned length);
unsigned TouchEncodePointer(struct tw_out *pending, tw_u8 *buf);
/* The same for the HID mouse path of Windows 98 and 98 SE. An absolute
   report with a wheel leaves a relative remainder in pending. */
unsigned TouchEncodePointer98(struct tw_out *pending, tw_u8 *buf, int first_edition);

/* At least TOUCH_KEYBOARD_BYTES available. Send on key/modifier changes,
 * including release. The caller tracks the previous keyboard state.
 */
unsigned TouchEncodeKeyboard(const struct tw_out *out, tw_u8 *buf);
/* The keyboard collection alone, for a system where the pointer does not go
   through HID (record 0040). As TouchBuildDescriptor otherwise. */
unsigned TouchBuildKeyboardDescriptor(tw_u8 *buf, unsigned capacity);

#endif
