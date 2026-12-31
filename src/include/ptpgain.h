/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the touch pad engines of NT and of Windows 95, 98 and Me share. */
#ifndef RDC_PTPGAIN_H
#define RDC_PTPGAIN_H

/* TouchpadAccel: the percent for a finger that moves V counts in one report, of
   1600 counts across the pad at a TouchpadSpeed of 100. */
#define PTP_GAIN(V) ((V) >= 33 ? 220 : (V) < 3 ? 70 + (V) * 10 : 100 + ((V) - 3) * 4)

/* TouchpadPinch, in tenths of a millimetre: two fingers have pinched, have
   scrolled, and one wheel step of a zoom. */
#define PTP_PINCH_MM10  (1000 / 12)
#define PTP_PAN_MM10    (1000 / 25)
#define PTP_ZOOM_MM10   50
/* Ctrl stays down this long after a zoom step. On Windows 95, 98 and Me a wheel step
   reaches the window late, as for a touch screen's zoom (TW_CTRL_HOLD_9X). */
#define PTP_CTRL_MS     150
#define PTP_CTRL_9X_MS  1500

#endif
