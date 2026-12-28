/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tvendor.h - the vendor packet USB touch panels (record 0030, section 8.2): each family's
 * packet decoder, its raw range and report size, and the shared multi-packet assembler,
 * ported from Linux v6.12 drivers/input/touchscreen/usbtouchscreen.c.
 *
 * From usbtouchscreen.c:
 *
 * Copyright (C) 2004-2007 by Daniel Ritz <daniel.ritz@gmx.ch>
 * Copyright (C) by Todd E. Johnson (mtouchusb.c)
 *
 * Driver is based on touchkitusb.c
 * - ITM parts are from itmtouch.c
 * - 3M parts are from mtouchusb.c
 * - PanJit parts are from an unmerged driver by Lanslott Gish
 * - DMC TSC 10/25 are from Holger Schurig, with ideas from an unmerged
 *   driver from Marius Vollmer
 *
 * Bytes in, frames out: no allocation, no C library, no floating point, no 64-bit arithmetic.
 */
#ifndef TVENDOR_H
#define TVENDOR_H

#include "../core/twcore.h"

/* the families (usbtouch_device_info of usbtouchscreen.c) */
#define TV_EGALAX           0       /* egalax_dev_info */
#define TV_ETOUCH           1       /* etouch_dev_info */
#define TV_PANJIT           2       /* panjit_dev_info */
#define TV_MTOUCH           3       /* mtouch_dev_info */
#define TV_ITM              4       /* itm_dev_info */
#define TV_ETURBO           5       /* eturbo_dev_info */
#define TV_GUNZE            6       /* gunze_dev_info */
#define TV_DMC              7       /* dmc_tsc10_dev_info */
#define TV_IRTOUCH          8       /* irtouch_dev_info */
#define TV_IRTOUCH_HIRES    9       /* irtouch_hires_dev_info */
#define TV_IDEALTEK         10      /* idealtek_dev_info */
#define TV_GTOUCH           11      /* general_touch_dev_info */
#define TV_GOTOP            12      /* gotop_dev_info */
#define TV_JASTEC           13      /* jastec_dev_info */
#define TV_E2I              14      /* e2i_dev_info */
#define TV_ZYTRONIC         15      /* zytronic_dev_info */
#define TV_TC45             16      /* tc45usb_dev_info */
#define TV_NEXIO            17      /* nexio_dev_info */
#define TV_ELO              18      /* elo_dev_info */
#define TV_NFAMILIES        19

/* tv_family.flags */
#define TV_FF_BULK          0x01    /* the input endpoint is a bulk one (NEXIO) */
#define TV_FF_IRQ_ALWAYS    0x02    /* read even while nothing is open (irq_always: watchdog) */
#define TV_FF_DYNRANGE      0x04    /* the range comes from the first touch packet (NEXIO) */
#define TV_FF_PRESSURE      0x08    /* the family reports pressure (max_press set) */

/* the assembler buffer: the largest rept_size of a multi-packet family (eGalax, EasyTouch) */
#define TV_BUFMAX           16

struct tv_family {
    const char *name;               /* the profile's decoder name (record 0030, section 8.2) */
    tw_u8  id;                      /* TV_* */
    tw_u8  flags;                   /* TV_FF_* */
    tw_u16 xmin, xmax, ymin, ymax;  /* raw range (min_xc ... of the Linux device info) */
    tw_u16 pmax;                    /* max_press, 0 none */
    tw_u16 rept_size;               /* the read size of the Linux driver */
    tw_u8  multi;                   /* packets assembled by the shared assembler (get_pkt_len) */
    tw_u8  need;                    /* bytes the packet decoder reads (a shorter packet is dropped) */
};

/* caller-owned decoder state; no allocation */
struct tv_state {
    const struct tv_family *f;
    tw_u8  buf[TV_BUFMAX];          /* usbtouch->buffer of usbtouch_process_multi */
    tw_u16 buf_len;
    tw_u8  touch;                   /* usbtouch->touch */
    tw_u8  ack;                     /* NEXIO: a touch packet came; the driver sends tv_nexio_ack */
    tw_u32 x, y;                    /* usbtouch->x, y: the latest sample, raw (ITM's lift reuses it) */
    tw_u32 press;                   /* usbtouch->press: the latest sample's pressure, raw */
    tw_u32 dxmax, dymax;            /* NEXIO: the range set by the first touch packet */
    tw_u32 packets;                 /* packets that gave a frame */
    tw_u32 dropped;                 /* reads or packets dropped: too short, too long, flushed */
    tw_u32 lost;                    /* frames that did not fit in the caller's array */
};

/* the raw sample of one frame (record 0030, section 8.1): the coordinates before scaling, for
   the calibration capture and the native report, and the pressure, which no frame field carries */
struct tv_sample {
    tw_u32 x, y;                    /* raw, in the family's range (a lift: the last position) */
    tw_u32 press;                   /* raw, 0 to tv_family.pmax */
    tw_u8  has_pressure;            /* the family reports pressure (TV_FF_PRESSURE) */
};

/* NEXIO: the acknowledgement the driver sends on the bulk OUT pipe after each touch packet */
extern const tw_u8 tv_nexio_ack[2];

/* the family of a profile's decoder name, NULL unknown */
const struct tv_family *tv_find(const char *name);
/* the family of an id, NULL unknown */
const struct tv_family *tv_family_of(int id);

void tv_reset(struct tv_state *s, const struct tv_family *f);

/* one USB read (len bytes): the frames it gives, 0 to max, into out[]. Each frame has
   app Touch Screen; touching: n 1, contact id 0, TW_CF_TIP | TW_CF_RANGE, X and Y scaled
   from the family's raw range to 0 - 65535 (clamped); lifted: n 0 (as twser.c). samples, when
   not NULL, gets each frame's own raw sample at the same index (max entries too). */
int tv_input(struct tv_state *s, const tw_u8 *data, tw_u32 len, struct tw_frame *out,
             struct tv_sample *samples, int max);

/* a raw value scaled from [min, max] to 0 - 65535, clamped */
tw_u16 tv_scale(tw_u32 v, tw_u32 min, tw_u32 max);

#endif
