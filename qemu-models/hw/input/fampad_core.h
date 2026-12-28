/*
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * fampad_core.h - scripted PS/2 touch pads of many families, the device side
 * of the wire, shared by the QEMU model (fampad.c) and the host fixtures
 * (src/core/ps2/test/famdev.c).  Plain C89 with no QEMU dependency.
 *
 * The identification replies, the mode commands and the packet layouts are
 * the ones Linux v6.12 expects in drivers/input/mouse/alps.c, alps.h,
 * synaptics.c, synaptics.h, elantech.c, elantech.h, focaltech.c,
 * cypress_ps2.c, cypress_ps2.h, sentelic.c, sentelic.h, lifebook.c, byd.c,
 * psmouse-base.c and psmouse.h: every encoder here inverts the matching
 * Linux decoder.  The notices of those files:
 *   alps.c          Copyright (c) 2003 Neil Brown, (c) 2003-2005 Peter
 *                   Osterlund, (c) 2004 Dmitry Torokhov, (c) 2005 Vojtech
 *                   Pavlik, (c) 2009 Sebastian Kapfer (GPL-2.0-only)
 *   alps.h          Copyright (c) 2003 Peter Osterlund, (c) 2005 Vojtech
 *                   Pavlik (GPL-2.0-only)
 *   synaptics.c     2003 Dmitry Torokhov, 2003 Peter Osterlund, Copyright
 *                   (C) 2001 Stefan Gmeiner, (c) 1997 C. Scott Ananian,
 *                   (c) 1998-2000 Bruce Kalk (GPL-2.0-only)
 *   synaptics.h     (GPL-2.0-only)
 *   elantech.c, elantech.h
 *                   Copyright (C) 2007-2009 Arjan Opmeer (GPL-2.0-only)
 *   focaltech.c     Copyright (c) 2014 Red Hat Inc., (c) 2014 Mathias
 *                   Gottschlag (GPL-2.0-or-later)
 *   cypress_ps2.c   Copyright (c) 2012 Cypress Semiconductor Corporation
 *                   (GPL-2.0-only)
 *   cypress_ps2.h   (GPL-2.0)
 *   sentelic.c, sentelic.h
 *                   Copyright (C) 2005-2007 Asia Vital Components Co., Ltd.,
 *                   (C) 2005-2012 Tai-hwa Liang, Sentelic Corporation
 *                   (GPL-2.0-or-later)
 *   lifebook.c      Copyright (c) 2005 Vojtech Pavlik, (c) 2005 Kenan Esau
 *                   (GPL-2.0-only)
 *   byd.c           Copyright (C) 2015 Chris Diamand, Richard Pospesel, Tai
 *                   Chi Minh Ralph Eastwood, Martin Wimpress, Jay Kuri
 *                   (GPL-2.0-only)
 *   psmouse-base.c  Copyright (c) 1999-2002 Vojtech Pavlik, (c) 2003-2004
 *                   Dmitry Torokhov (GPL-2.0-only)
 *   psmouse.h       (GPL-2.0)
 * This file is distributed under the GNU GPL, version 2 only.
 *
 * Until a family's own mode command arrives the device is a plain
 * IntelliMouse (the sample-rate knock 200, 100, 80 gives ID 3), and it
 * answers the probes of the other families as such a mouse does: Status
 * Request reports the real resolution and rate, unknown commands get
 * Resend (FE), an invalid rate or resolution gets FE and then Error (FC).
 */
#ifndef FAMPAD_CORE_H
#define FAMPAD_CORE_H

enum {
    FAM_PLAIN,
    FAM_ALPS_V1,
    FAM_ALPS_V3,            /* Pinnacle */
    FAM_ALPS_V3R,           /* Rushmore */
    FAM_ALPS_V4,
    FAM_ALPS_V5,            /* Dolphin */
    FAM_ALPS_V6,
    FAM_ALPS_V7,
    FAM_ALPS_V8,            /* SS4; SS5 with FAM_OPT_SS5 */
    FAM_SYN_OLD,
    FAM_ELAN_V1,
    FAM_FOCALTECH,
    FAM_CYPRESS,
    FAM_SENTELIC,
    FAM_LIFEBOOK,
    FAM_BYD,
    FAM_COUNT
};

#define FAM_OPT_SS5         0x01u   /* ALPS v8: SS5 (E7 73 03 28) */
#define FAM_OPT_BUTTONPAD   0x02u   /* ALPS v7, v8: one-button ClickPad */
#define FAM_OPT_DUALPOINT   0x04u   /* ALPS v3, v3r, v6, v7, v8 (SS5): stick */
#define FAM_OPT_NO_IMPS     0x08u   /* ignore the IntelliMouse knock */
#define FAM_OPT_LIFEBOOK6   0x10u   /* Lifebook: E8 08 selects 6-byte packets */

#define FAM_OUT_SIZE    96
#define FAM_HIST        24
#define FAM_REGS        40
#define FAM_FINGERS     5
#define FAM_REPLY       12

typedef struct {
    unsigned char cmd, arg, has_arg;
} FamOp;

typedef struct {
    unsigned short addr, value;
    unsigned char used;
} FamReg;

typedef struct {
    /* configuration */
    int family;
    unsigned opts;
    unsigned long fw;           /* family identity, see fam_init */

    /* output to the host, oldest first */
    unsigned char out[FAM_OUT_SIZE];
    unsigned head, count;
    unsigned char last[FAM_REPLY];
    unsigned last_len;          /* last transmission, for host Resend */

    /* the PS/2 mouse */
    int enabled, remote, scale21, wrap, rate, res, id;
    int pending;                /* E8, F3 or a vendor command awaiting its byte */
    int retry;                  /* the pending argument was refused once */
    unsigned char knock[3];
    FamOp hist[FAM_HIST];
    unsigned nhist;

    /* family state */
    int native;                 /* nonzero: the family's own packets */
    int submode;                /* packet variant (Cypress pressure, Lifebook 6) */
    int cmd_mode;               /* ALPS: 1 command mode, 2 v6 monitor mode */
    int nib_state;              /* ALPS: 1 address, 2 write data */
    int nib_count;
    unsigned nib_word;
    unsigned addr;
    int mon_active, mon_count;
    unsigned char mon_nib[9];
    int passthrough;
    unsigned char mode;         /* Synaptics mode byte */
    FamReg regs[FAM_REGS];
    int fsp_stage;              /* Sentelic: 1 after the first byte of a pair */
    unsigned char fsp_first;
    int fsp_read, fsp_latch, fsp_write, fsp_page_write;
    unsigned char fsp_addr, fsp_value, fsp_page, fsp_addr_read;
    int byd_session;
    int v4_frag;

    /* the fault switch, see fam_fail */
    unsigned fail_at, fail_count;
    int fail_silent;
    int fail_stage;             /* 1 identified, 2 and then reset, 3 counting */
    int fail_ec;                /* ALPS: the EC report went out */
    int fail_on;                /* no command is taken until a reset */
    unsigned long failures;

    /* the contacts: per mille of the pad, y downwards */
    int fingers, x[FAM_FINGERS], y[FAM_FINGERS], z, buttons;
    int lift_pending, rel_x, rel_y, sent_buttons, byd_down, byd_x, byd_y;

    /* counters for readings */
    unsigned long commands, resets, modesets, packets;
} FamDev;

/* family from its model name (alps-v1 ... byd, plain); -1 if unknown */
int fam_family(const char *name);
const char *fam_family_name(int family);

/* fw: 0 selects the family default.  Synaptics: the identity query reply
 * (minor, 47h, model and major); Elantech: the firmware version; Cypress:
 * the third byte of the ID reply; Sentelic: the version register. */
void fam_init(FamDev *d, int family, unsigned opts, unsigned long fw);
void fam_power_on(FamDev *d);

/* A set-up that fails.  Off after fam_init.  With at from 1 the pad stops at
 * that host byte of its set-up, arguments counted: it refuses it (FE) or,
 * with silent, does not answer it, and does the same with every later byte
 * up to a reset (FF), which works and leaves a plain mouse.  The count
 * starts once the pad has been identified and is about to be set up:
 *   ALPS, older Synaptics, Cypress: after the identification that follows
 *     the reset between the two identifications
 *   Elantech v1: after the firmware version; Sentelic: after register 0
 *   FocalTech: after the size register, so that 1 to 9 fail the switch to
 *     the native mode (focaltech_switch_protocol)
 *   BYD: after the reset that follows byd_detect
 * The Lifebook refuses its only mode command by itself and a plain mouse has
 * no set-up; fam_fail returns 0 for both and changes nothing. */
int fam_fail(FamDev *d, unsigned at, int silent);

/* one byte written by the host to the aux device */
void fam_write(FamDev *d, int byte);
/* the next byte to the host, or -1 */
int fam_read(FamDev *d);
unsigned fam_pending(const FamDev *d);
/* data reporting is on in stream mode with no command in progress */
int fam_streaming(const FamDev *d);
int fam_native(const FamDev *d);

/* the contacts: count, then x, y pairs in per mille (y downwards; missing
 * pairs repeat the last one given), pressure 0 to 255 (0: 60), buttons
 * (bit 0 left, 1 right, 2 middle) */
void fam_touch(FamDev *d, int fingers, const int *xy, int pairs, int z, int buttons);
/* one stream report of the current state when streaming; 1 if queued */
int fam_report(FamDev *d);
/* relative motion (PS/2 counts, y up): a plain packet, or the Lifebook's
 * touch pad packet in absolute mode */
int fam_move(FamDev *d, int dx, int dy, int buttons);
/* DualPoint stick motion (PS/2 counts, y up) */
int fam_stick(FamDev *d, int dx, int dy, int buttons);
/* BYD gesture packet: the fourth byte */
int fam_gesture(FamDev *d, int code);
/* stream report period in milliseconds */
int fam_period_ms(const FamDev *d);
/* the coordinate range Linux reports after decoding (y downwards) */
void fam_range(const FamDev *d, int *xmin, int *xmax, int *ymin, int *ymax);
/* a register of the pad (ALPS, Elantech, Sentelic); -1 if not modelled */
int fam_reg(const FamDev *d, unsigned addr);
/* sizeof(FamDev), for callers that allocate it from another language */
unsigned fam_size(void);

#endif
