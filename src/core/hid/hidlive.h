/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Live data of the devices of hidin.c (record 0047), under the image's lock. */
#ifndef HIDLIVE_H
#define HIDLIVE_H

struct rdch_live_row;
void    HidExtLiveTouch(void *Handle, ULONG Fingers);
/* Record 0048: the touch screens and pens with the settings read again. */
void    HidExtReload(void);
void    HidExtLiveStick(void *Handle, UCHAR Buttons, LONG Dx, LONG Dy);
void    HidExtLiveFill(void *Handle, struct rdch_live_row *Row, ULONG Now);
void    HidExtLiveScreen(void *Handle, struct rdch_live_row *Row, BOOLEAN Active, ULONG Now);
/* The mice and keyboards, which have no Status row. */
ULONG   HidLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now);

#endif
