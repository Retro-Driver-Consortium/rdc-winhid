/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * twacom.h - Wacom protocol tablets and Tablet PC digitizers on USB (record 0030, section
 * 8.4): the model table, the packet decoders and the mode switch, ported from Linux v6.12
 * drivers/hid/wacom_wac.c and wacom_sys.c.
 *
 * From wacom_wac.h:
 *
 *  Copyright (c) 2000-2004 Vojtech Pavlik	<vojtech@ucw.cz>
 *  Copyright (c) 2000 Andreas Bach Aaen	<abach@stofanet.dk>
 *  Copyright (c) 2000 Clifford Wolf		<clifford@clifford.at>
 *  Copyright (c) 2000 Sam Mosel		<sam.mosel@computer.org>
 *  Copyright (c) 2000 James E. Blair		<corvus@gnu.org>
 *  Copyright (c) 2000 Daniel Egger		<egger@suse.de>
 *  Copyright (c) 2001 Frederic Lepied		<flepied@mandrakesoft.com>
 *  Copyright (c) 2004 Panagiotis Issaris	<panagiotis.issaris@mech.kuleuven.ac.be>
 *  Copyright (c) 2002-2011 Ping Cheng		<pingc@wacom.com>
 *  Copyright (c) 2014 Benjamin Tissoires	<benjamin.tissoires@redhat.com>
 *
 * Bytes in, samples out: no allocation, no C library, no floating point, no 64-bit arithmetic.
 */
#ifndef TWACOM_H
#define TWACOM_H

#include "../core/twcore.h"
#include "../bind/tbind.h"

/* the pen packet families (wacom_features.type of wacom_wac.c) */
#define TWC_GRAPHIRE    0   /* wacom_graphire_irq: PenPartner2, Graphire, Volito, old Bamboo */
#define TWC_BAMBOO      1   /* wacom_bpt_pen: Bamboo Pen and Touch, Intuos (2013), One by Wacom */
#define TWC_TPC         2   /* wacom_tpc_irq: the Tablet PC digitizers (ISDv4) */

/* the touch packets of a Tablet PC digitizer */
#define TWC_T_NONE      0
#define TWC_T_SINGLE    1   /* wacom_tpc_single_touch */
#define TWC_T_2FG       2   /* wacom_tpc_mt_touch, 14 bytes */
#define TWC_T_MT        3   /* wacom_mt_touch, 11 bytes a contact (MTSCREEN) */
#define TWC_T_MTTPC     4   /* wacom_mt_touch, 7 bytes a contact (MTTPC, MTTPC_B) */

#define TWC_PEN_REPORT  2   /* WACOM_REPORT_PENABLED, and the pen mode feature */
#define TWC_MAXCONTACTS 10
#define TWC_RAW_MAX     64  /* the longest packet read */
#define TWC_PROGRAM_MAX 4

struct twc_model {
    tw_u16 vid, pid;
    tw_u16 bcd;             /* 0: every bcdDevice */
    tw_u8  family;          /* TWC_GRAPHIRE, TWC_BAMBOO, TWC_TPC */
    tw_u8  touch;           /* TWC_T_* */
    tw_u8  mtmode;          /* the touch function needs report 3 value 4 (type > TABLETPC) */
    tw_u16 xmax, ymax, pmax;/* the pen's ranges; a descriptor that states them wins */
};

/* one packet's meaning */
#define TWC_NONE        0   /* nothing to report */
#define TWC_PEN         1
#define TWC_TOUCH       2
#define TWC_MOUSE       3   /* a report of the placeholder mouse: the caller's parser reads it */

struct twc_contact {
    tw_u16 id;
    tw_u8  down;
    tw_u16 x, y;            /* raw */
};

struct twc_out {
    tw_u8  range, tip, barrel, rubber;      /* pen */
    tw_u16 x, y, press;                     /* pen, raw */
    tw_u8  n;                               /* touch: contacts of this frame */
    struct twc_contact c[TWC_MAXCONTACTS];
};

struct twc_state {
    const struct twc_model *m;
    tw_u8  is_touch;        /* this function is the touch one */
    tw_u8  mouse_id, mouse_len;             /* the placeholder's mouse report, 0 none */
    tw_u8  ncontacts;       /* the contacts the presented touch descriptor holds */
    tw_u16 xmax, ymax, pmax;/* of this function */
    /* reader state */
    tw_u8  range, rubber, down;             /* pen in range, its tool, 2FG contacts down */
    tw_u8  seen;                            /* the pen has been in range */
    tw_u8  moused;                          /* a mouse mode report has come */
    tw_u16 x, y;
    tw_u8  left;            /* contacts still to come of a multi-packet frame */
    tw_u8  got;             /* contacts gathered of it */
    struct twc_contact gather[TWC_MAXCONTACTS];
    struct twc_contact last[TWC_MAXCONTACTS];   /* contacts seen down, the most recent first: a
                                                   frame the system never took may have lifted one */
    tw_u8  nlast;
    tw_u8  mode[16];        /* the mode feature as written (the program's steps point here) */
    tw_u8  mode_len;        /* its bytes: the descriptor's length of the report, else 2 */
    tw_u32 packets, dropped;
};

/* the model of a device, NULL unknown */
const struct twc_model *twc_find(tw_u16 vid, tw_u16 pid, tw_u16 bcd);
/* the family a profile's decoder name stands for, -1 none */
int twc_family(const char *decoder);

/* The state of one function, from its model and its parsed report descriptor (the device's
   own, which gives the ranges and the placeholder mouse). 0 when this function cannot be
   served: the touch function of a tablet whose touch surface is a touch pad, or a Tablet PC
   touch function whose ranges are not stated. longest is the longest input report of the
   descriptor in bytes: a Bamboo touch interface has 20 or 64 (wacom_setup_device_quirks). */
int twc_start(struct twc_state *s, const struct twc_model *m, const struct tw_hid *device,
              tw_u32 longest);
/* forget a partial frame and the tool (after a recovery); what a release names is kept */
void twc_reset(struct twc_state *s);

/* the longest packet of the function, whatever its descriptor states */
tw_u32 twc_packet(const struct twc_state *s);

/* one input report: TWC_* and, for a pen or a touch frame, *o */
int twc_input(struct twc_state *s, const tw_u8 *data, tw_u32 len, struct twc_out *o);

/* The mode switch as a start program for tb_run (wacom_set_device_mode): the feature write and
   read-back, six tries, optional and replayed always. Returns the steps written (0 when the
   function needs none), -1 when max is too small. */
int twc_program(const struct twc_state *s, struct tb_step *steps, int max, tw_u8 iface);

#endif
