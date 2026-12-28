/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * twcdesc.h - the report descriptor RDCTOUCH.SYS gives a protocol tablet (record 0030,
 * section 8.5) and its reports: a pen with pressure beside a relative mouse for a tablet
 * left in mouse mode, or a multi-contact touch screen. The touch core reads them like any
 * HID device's (translate mode), and native mode presents them as the device's own.
 * Plain C89, no C library.
 */
#ifndef TWCDESC_H
#define TWCDESC_H

#include "twacom.h"

#define TWC_ID_PEN          1
#define TWC_ID_TOUCH        2
#define TWC_ID_MOUSE        3
#define TWC_ID_MAXIMUM      4   /* the Contact Count Maximum feature */

#define TWC_PEN_BYTES       8   /* reports with their ids */
#define TWC_MOUSE_BYTES     5
#define TWC_REPORT_MAX      (2 + 7 * TWC_MAXCONTACTS)
#define TWC_DESC_MAX        720

/* the descriptor of a started function; the length, -1 when max is too small */
int twc_desc(const struct twc_state *s, tw_u8 *buf, int max);
/* One decoded pen or touch frame as an input report (TWC_REPORT_MAX bytes of room); its
   length. An eraser on the surface keeps Tip Switch for the gesture core (translate mode
   makes it the right button) and drops it in native mode, as a HID pen reports it. */
int twc_report(const struct twc_state *s, int kind, const struct twc_out *o, int native,
               tw_u8 *report);
/* a frame of the placeholder mouse (parsed by the touch core) as report TWC_ID_MOUSE */
int twc_mouse_report(const struct tw_frame *f, tw_u8 *report);
/* everything up, at the last positions; 0 when nothing was ever down or in range. Which of
   it the system still holds down is the caller's knowledge; a second lift is harmless. */
int twc_release(const struct twc_state *s, tw_u8 *report);

#endif
