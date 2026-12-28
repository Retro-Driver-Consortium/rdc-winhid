/* SPDX-License-Identifier: GPL-2.0-or-later */
/* tbpanel.c - see tbpanel.h. */
#include "tbpanel.h"

/* HID 1.11 section 6.2.2 and the digitizer usages (page 0Dh) of the HID usage tables. X and Y
 * are logical 0 to 32767, as report 1 of record 0002, section 5.3. The panel's size is not
 * known, so no physical extent is given.
 */
const tw_u8 tb_panel_desc[TB_PANEL_DESC_BYTES] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01,             /* Digitizers, Touch Screen, application */
    0x85, TB_PANEL_INPUT,
    0x09, 0x22, 0xA1, 0x02,                         /*   Finger, logical */
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, /*     Tip Switch, In Range */
    0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03,                         /*     padding */
    0x09, 0x51, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,     /* Contact Identifier */
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x7F,           /* X, Y */
    0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0xC0,
    0x05, 0x0D, 0x09, 0x54, 0x25, 0x7F,             /*   Contact Count */
    0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x85, TB_PANEL_MAXIMUM, 0x09, 0x55, 0x25, 0x01, 0xB1, 0x02,     /* Contact Count Maximum */
    0xC0
};

void tb_panel_report(struct tb_panel *p, const struct tw_frame *f, tw_u8 *report)
{
    int down = f->n && (f->c[0].flags & TW_CF_TIP);
    if (f->n) {
        p->x = (tw_u16)(f->c[0].x >> 1);
        p->y = (tw_u16)(f->c[0].y >> 1);
    }
    report[0] = TB_PANEL_INPUT;
    report[1] = (tw_u8)(down ? 3 : 0);
    report[2] = 0;
    report[3] = (tw_u8)p->x;
    report[4] = (tw_u8)(p->x >> 8);
    report[5] = (tw_u8)p->y;
    report[6] = (tw_u8)(p->y >> 8);
    report[7] = 1;
}
