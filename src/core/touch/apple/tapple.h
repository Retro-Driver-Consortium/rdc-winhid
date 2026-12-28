/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tapple.h - the Apple USB trackpads of record 0032: the bcm5974 families (the built-in
 * trackpads of the Apple notebooks) and the Magic Trackpad 2 over USB. Their configuration,
 * their packet decoders and their mode switches, producing contact frames for the touch pad
 * engine (ptp.c: PtpInitPad, PtpFrame).
 *
 * Ported from Linux v6.12 drivers/input/mouse/bcm5974.c and drivers/hid/hid-magicmouse.c
 * (the functions are named in tapple.c).
 *
 * From bcm5974.c:
 *
 * Apple USB BCM5974 (Macbook Air and Penryn Macbook Pro) multitouch driver
 *
 * Copyright (C) 2008	   Henrik Rydberg (rydberg@euromail.se)
 * Copyright (C) 2015      John Horan (knasher@gmail.com)
 *
 * The USB initialization and package decoding was made by
 * Scott Shawcroft as part of the touchd user-space driver project:
 * Copyright (C) 2008	   Scott Shawcroft (scott.shawcroft@gmail.com)
 *
 * The BCM5974 driver is based on the appletouch driver:
 * Copyright (C) 2001-2004 Greg Kroah-Hartman (greg@kroah.com)
 * Copyright (C) 2005      Johannes Berg (johannes@sipsolutions.net)
 * Copyright (C) 2005	   Stelian Pop (stelian@popies.net)
 * Copyright (C) 2005	   Frank Arnold (frank@scirocco-5v-turbo.de)
 * Copyright (C) 2005	   Peter Osterlund (petero2@telia.com)
 * Copyright (C) 2005	   Michael Hanselmann (linux-kernel@hansmi.ch)
 * Copyright (C) 2006	   Nicolas Boichat (nicolas@boichat.ch)
 *
 * From hid-magicmouse.c:
 *
 *   Apple "Magic" Wireless Mouse driver
 *
 *   Copyright (c) 2010 Michael Poole <mdpoole@troilus.org>
 *   Copyright (c) 2010 Chase Douglas <chase.douglas@canonical.com>
 *
 * Bytes in, frames out: no allocation, no C library, no floating point, no 64-bit arithmetic.
 */
#ifndef TAPPLE_H
#define TAPPLE_H

#include "../core/twcore.h"

#define TA_MAX_CONTACTS     10      /* PTP_MAX_CONTACTS of the touch pad engine */
#define TA_BCM_MAX_FINGERS  16      /* MAX_FINGERS of bcm5974.c */
#define TA_MT2_MAX_POINTS   15      /* the npoints limit of magicmouse_raw_event */

/* tp_type of bcm5974.c */
#define TA_TYPE1            0       /* plain trackpad */
#define TA_TYPE2            1       /* button integrated in trackpad */
#define TA_TYPE3            2       /* additional header fields (WELLSPRING8) */
#define TA_TYPE4            3       /* additional header field for pressure data */

/* caps of bcm5974.c */
#define TA_HAS_INTEGRATED_BUTTON 1

/* the decoder kinds */
#define TA_KIND_NONE        0
#define TA_KIND_BCM5974     1
#define TA_KIND_MT2         2

/* USB ids */
#define TA_VID_APPLE        0x05ac
#define TA_PID_MAGICTRACKPAD2 0x0265    /* USB_DEVICE_ID_APPLE_MAGICTRACKPAD2 */

/* Magic Trackpad 2 constants of hid-magicmouse.c */
#define TA_MT2_USB_REPORT_ID 0x02       /* TRACKPAD2_USB_REPORT_ID */
#define TA_DOUBLE_REPORT_ID  0xf7       /* DOUBLE_REPORT_ID */
#define TA_MT2_MIN_X        (-3678)     /* TRACKPAD2_MIN_X */
#define TA_MT2_MAX_X        3934
#define TA_MT2_MIN_Y        (-2478)
#define TA_MT2_MAX_Y        2587
#define TA_MT2_DIM_X        16000       /* TRACKPAD2_DIMENSION_X, hundredths of a mm */
#define TA_MT2_DIM_Y        11490
#define TA_MT2_READ         296         /* two 147-byte reports behind a double report header */

/* struct bcm5974_param */
struct ta_param {
    tw_s16 snratio;                 /* signal-to-noise ratio */
    tw_s16 min;                     /* device minimum reading */
    tw_s16 max;                     /* device maximum reading */
};

/* struct bcm5974_config, with the family's name for the decoder column */
struct ta_bcm_config {
    const char *name;               /* "wellspring", "wellspring2", ... */
    tw_u16 ansi, iso, jis;          /* the product ids of this device */
    tw_u8  caps;                    /* TA_HAS_INTEGRATED_BUTTON */
    tw_u8  bt_ep;                   /* the endpoint of the button interface */
    tw_u8  bt_datalen;              /* data length of the button interface */
    tw_u8  tp_ep;                   /* the endpoint of the trackpad interface */
    tw_u8  tp_type;                 /* TA_TYPE1 .. TA_TYPE4 */
    tw_u16 tp_header;               /* bytes in header block */
    tw_u16 tp_datalen;              /* data length of the trackpad interface */
    tw_u16 tp_button;               /* offset to button data */
    tw_u16 tp_fsize;                /* bytes in single finger block */
    tw_u16 tp_delta;                /* offset from header to finger struct */
    tw_u16 um_size;                 /* usb control message length */
    tw_u16 um_req_val;              /* usb control message value */
    tw_u16 um_req_idx;              /* usb control message index */
    tw_u8  um_switch_idx;           /* usb control message mode switch index */
    tw_u8  um_switch_on;            /* usb control message mode switch on */
    tw_u8  um_switch_off;           /* usb control message mode switch off */
    struct ta_param p;              /* finger pressure limits */
    struct ta_param w;              /* finger width limits */
    struct ta_param x;              /* horizontal limits */
    struct ta_param y;              /* vertical limits */
    struct ta_param o;              /* orientation limits */
};

/* One contact, the fields of the engine's PTP_TOUCH in its order (Id, X, Y); the host copies
   them. Y grows towards the user. */
struct ta_touch {
    tw_u32 id;                      /* stays the same while the finger is on the pad */
    tw_s32 x, y;
};

/* What the engine does not take, kept beside each contact as Linux reports it. */
struct ta_size {
    tw_s32 touch_major, touch_minor;    /* ABS_MT_TOUCH_MAJOR, _MINOR */
    tw_s32 width_major, width_minor;    /* ABS_MT_WIDTH_MAJOR, _MINOR (bcm5974 only) */
    tw_s32 orientation;                 /* ABS_MT_ORIENTATION */
    tw_s32 pressure;                    /* ABS_MT_PRESSURE (Magic Trackpad 2 only) */
};

struct ta_frame {
    tw_u8  n;                       /* contacts down, 0 to TA_MAX_CONTACTS */
    tw_u8  buttons;                 /* bit 0: the one physical button */
    tw_u8  pressure;                /* bcm5974: ABS_PRESSURE of report_synaptics_data */
    tw_u8  width;                   /* bcm5974: ABS_TOOL_WIDTH */
    struct ta_touch t[TA_MAX_CONTACTS];
    struct ta_size  s[TA_MAX_CONTACTS];
};

/* the engine's initialisation (PtpInitPad, PtpPadResolution) */
#define TA_PAD_CLICKPAD     0x01    /* PTP_PAD_CLICKPAD */

struct ta_range {
    tw_s32 minx, maxx, miny, maxy;
    tw_u32 flags;                   /* TA_PAD_* */
    tw_s32 xres, yres;              /* units per mm, 0 unknown */
};

/* a signed 64-bit value as two halves, for the tracker's costs */
struct ta_wide {
    tw_u32 hi, lo;
};

/* caller-owned decoder state; no allocation. The tracker's cost matrix and the frame being
   built live here and not on the stack, which in a driver is small. */
struct ta_state {
    tw_u8  kind;                    /* TA_KIND_* */
    const struct ta_bcm_config *cfg;    /* bcm5974 */
    tw_u8  bt_button;               /* TYPE1: the last button endpoint state */
    struct ta_frame last;           /* the last frame given (a TYPE1 button repeats it) */
    tw_u32 next_id;                 /* bcm5974 tracker: the next new identifier */
    tw_u32 frames;                  /* frames given */
    tw_u32 dropped;                 /* reads or reports dropped: malformed, other report ids */
    tw_u32 ignored;                 /* bcm5974 control responses (2-byte packets) */
    tw_u32 lost;                    /* contacts past TA_MAX_CONTACTS, or duplicate ids */
    tw_u32 foreign;                 /* Magic Trackpad 2: reports other than touch reports
                                       since the last frame (mouse mode, battery) */
    struct ta_frame work;
    struct ta_wide cost[TA_MAX_CONTACTS][TA_MAX_CONTACTS];
};

/* the family of a product id (bcm5974_get_config), NULL unknown */
const struct ta_bcm_config *ta_bcm_config_of(tw_u16 pid);
/* the family of a profile decoder name: "bcm5974" by the product id, "bcm5974-<family>" by
   name; NULL unknown */
const struct ta_bcm_config *ta_bcm_find(const char *decoder, tw_u16 pid);
/* the table and its row count */
const struct ta_bcm_config *ta_bcm_configs(int *n);

/* the interface Linux serves: class 3 (HID), protocol 2 (mouse) (BCM5974_DEVICE;
   HID_TYPE_USBMOUSE for the Magic Trackpad 2) */
int ta_match_interface(tw_u8 cls, tw_u8 protocol);

/* raw2int: a little-endian 16-bit value at p, signed */
tw_s32 ta_raw2int(const tw_u8 *p);

void ta_bcm_reset(struct ta_state *s, const struct ta_bcm_config *c);
void ta_mt2_reset(struct ta_state *s);
void ta_range_of(const struct ta_state *s, struct ta_range *r);

/* bcm5974: one read of len bytes from endpoint ep (tp_ep or, for TYPE1, bt_ep). Returns 1 and
   fills *out with the frame, or 0 when the read gives none (ignored or dropped). The two
   endpoints of TYPE1 share the state: the host calls this and delivers the frame under one
   serialization for both readers, never concurrently (record 0032, section 9). */
int ta_bcm_input(struct ta_state *s, tw_u8 ep, const tw_u8 *data, tw_u32 len,
                 struct ta_frame *out);

/* Magic Trackpad 2: one read of len bytes (the report id first). Returns the frames written
   to out[], 0 to max (a double report gives two). */
int ta_mt2_input(struct ta_state *s, const tw_u8 *data, tw_u32 len, struct ta_frame *out,
                 int max);

/* ---- mode switches (record 0032, section 6) ---- */

/* One class request on the control pipe; the caller transfers it. bmRequestType bit 7 set:
   an IN of wLength bytes, else an OUT of data[0..wLength). A transfer that moves fewer bytes
   than wLength failed. The recipient is an interface and wIndex may name another one than
   the trackpad's (bcm5974 TYPE4). */
#define TA_CTL_MAX          8
#define TA_MODE_TIMEOUT_MS  5000    /* the usb_control_msg timeout of the Linux driver */
struct ta_ctl {
    tw_u8  bmRequestType, bRequest;
    tw_u16 wValue, wIndex, wLength;
    tw_u8  data[TA_CTL_MAX];
};

/* bcm5974_wellspring_mode, step 1: the GET_REPORT of the family's message. 1, or 0 for
   TYPE3, which needs no switch. */
int ta_bcm_mode_read(const struct ta_bcm_config *c, struct ta_ctl *ctl);
/* step 2: the SET_REPORT of the reply (reply_len must be um_size) with byte um_switch_idx
   set to um_switch_on (on) or um_switch_off. 1; 0 for TYPE3; -1 on a reply of the wrong
   length. */
int ta_bcm_mode_write(const struct ta_bcm_config *c, const tw_u8 *reply, tw_u32 reply_len,
                      int on, struct ta_ctl *ctl);

/* magicmouse_enable_multitouch over USB: the SET_REPORT to interface iface */
void ta_mt2_mode(tw_u8 iface, struct ta_ctl *ctl);

/* The verdict on that switch (record 0032, section 6.2) from how the transfer ended. A
   stall is the refusal some devices answer and switch anyway (the -EIO magicmouse_probe
   accepts): tolerated. Any other failure, a short write included, refuses the start. */
#define TA_XFER_OK          0
#define TA_XFER_STALL       1
#define TA_XFER_FAILED      2
#define TA_MODE_OK          0
#define TA_MODE_TOLERATED   1
#define TA_MODE_REFUSE      2
int ta_mt2_mode_verdict(int xfer);

/* Touch mode not confirmed: no touch report has come since the reset and
   TA_MT2_CONFIRM_REPORTS other reports have. The host sends the switch once more and then
   refuses with "trackpad mode not confirmed". */
#define TA_MT2_CONFIRM_REPORTS 8
int ta_mt2_unconfirmed(const struct ta_state *s);

#endif
