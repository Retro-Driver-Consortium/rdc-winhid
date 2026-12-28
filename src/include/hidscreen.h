/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RDCHID.VXD service HID_Screen_Touch (record 0040): the pointer of a USB touch
   screen on Windows 95, from RDCTOUCH.SYS to the mouse client of RDCHID.VXD. */
#ifndef HIDSCREEN_H
#define HIDSCREEN_H

#define HID_SCREEN_TOUCH       3           /* service of HID_VXD_ID */
#define HID_SCREEN_ABI         1

/* c->op */
#define HID_SCREEN_OPEN        1           /* c->source receives an id */
#define HID_SCREEN_REPORT      2
#define HID_SCREEN_CLOSE       3           /* releases the buttons; always taken */
#define HID_SCREEN_RELEASE    4           /* the same, and the source stays open */

/* Returned in EAX. Anything else, the value the caller left there among it,
   is a refusal. */
#define HID_SCREEN_OK          0x5455A001UL
#define HID_SCREEN_REFUSED     0x5455A002UL /* no such source, another mouse driver, ABI */
#define HID_SCREEN_BUSY        0x5455A003UL /* a button change cannot be queued yet */
#define HID_SCREEN_CLOSED      0x5455A004UL /* RDCHID.VXD is closing */

struct hid_screen_call {
    unsigned long size, version, op, source;
    unsigned long absolute;             /* 1: x, y are 0 to 65535 of the screen */
    long x, y, dz, dw;
    unsigned long buttons;              /* bit 0 left, 1 right, 2 middle */
};

#endif
