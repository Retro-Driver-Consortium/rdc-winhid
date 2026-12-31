/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Live input data of RDCHID.VXD (record 0047). HID_LIVE, set by build.cmd,
 * adds it. Each module fills the rows of its devices, with interrupts off,
 * from what it keeps anyway and from the counters it kept while a program
 * asked. */
#ifndef VXDLIVE_H
#define VXDLIVE_H

#ifdef HID_LIVE
#include "../core/status/rdchlive.h"

struct ptp;
/* Active: Status shows the row touched or in range. */
void ptp_live(const struct ptp *p, struct rdch_live_row *row, int active, rdch_u32 now);
void ps2_live(struct rdch_live_row *row, int active, rdch_u32 now);      /* pad or stick */
unsigned ps2_live_mouse(struct rdch_live_row *row, rdch_u32 now);        /* rows: 0 or 1 */
void ps2tp_live(struct rdch_live_row *row, int active, rdch_u32 now);
void smbtp_live(struct rdch_live_row *row, int active, rdch_u32 now);
void hi2c_live(unsigned slot, struct rdch_live_row *row, int active, rdch_u32 now);
unsigned hi2c_live_more(struct rdch_live_row *rows, unsigned max, rdch_u32 now); /* mice, keyboards */
void hi2c_touch_reload(void);           /* record 0048 */
int hi2c_pointers(void);
struct rdch_reload;
rdch_u32 hid_reload_read(struct rdch_reload *r);     /* platvxd.c: 0, or an error, and then nothing changed */
int ps2tp_scroll_waits(void);
int ps2_stick_held(void);
int smbtp_stick_held(void);
int ptp_settings_wait(void);
int ps2tp_edge_held(void);
void sertouch_live(struct rdch_live_row *row, int active, rdch_u32 now);
rdch_u32 hid_live_answer(unsigned char *out, rdch_u32 capacity, rdch_u32 *written);
#endif

#endif
