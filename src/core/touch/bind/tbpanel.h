/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tbpanel.h - the report descriptor RDCTOUCH.SYS gives a single-contact panel that has none
 * (record 0030, sections 8.1 and 8.5). A vendor packet decoder's frames are written as reports
 * of this descriptor, so the touch core reads them like any HID panel's, and native mode
 * presents the descriptor as the device's own. Plain C89, no C library.
 */
#ifndef TBPANEL_H
#define TBPANEL_H

#include "../core/twcore.h"

#define TB_PANEL_INPUT      1       /* Report ID of the contact */
#define TB_PANEL_MAXIMUM    2       /* Report ID of the Contact Count Maximum feature */
#define TB_PANEL_BYTES      8       /* the input report with its id */
#define TB_PANEL_DESC_BYTES 77

extern const tw_u8 tb_panel_desc[TB_PANEL_DESC_BYTES];

/* The last position, kept so that a lift carries it. Zero it at start. */
struct tb_panel {
    tw_u16 x, y;
};

/* Write one frame of a vendor decoder (n 0 or 1, coordinates 0 to 65535) as an input report. */
void tb_panel_report(struct tb_panel *p, const struct tw_frame *f, tw_u8 *report);

#endif
