/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ufam.h - touch pads that no precision touch pad descriptor describes (design record
 * 0034, section 2; record 0032): a family names its devices, its class control requests
 * and how its reads become contacts. No operating system calls.
 *
 * The driver asks the table for a family by the device's ids before it reads any report
 * descriptor. For a family it sends neither SET_IDLE nor Input Mode: it calls open, then
 * runs ctl(UFAM_START) where it would set the mode (at start, after a return to D0 and
 * after a pipe reset) and ctl(UFAM_STOP) where it would put the mouse mode back (sleep,
 * stop and removal with the device present, once the reads have ended). A START that fails
 * fails no start of the device: the pad stays in mouse mode and is asked again. A STOP that
 * fails is tried again, from step 0. The driver gives the report descriptor, when it can
 * read one, to upad_family_mouse after open. upad_tick,
 * upad_release, upad_take and the presented descriptor are upad's, as for every pad.
 */
#ifndef UFAM_H
#define UFAM_H

#include "upad.h"

#define UFAM_START      0
#define UFAM_STOP       1
#define UFAM_DATA_MAX   64      /* a control transfer's data, either direction */

/* ufam_setup.flags */
#define UFAM_SF_STALL_OK    1   /* a stall is this request's success */
#define UFAM_SF_OPTIONAL    2   /* any failure goes on to the next step, with no reply */
#define UFAM_SF_OWN_IFACE   4   /* the driver puts its own interface number into wIndex */

struct ufam_setup {
    UCHAR   bmRequestType;      /* class, to an interface; bit 7 = IN */
    UCHAR   bRequest;
    USHORT  wValue;
    USHORT  wIndex;             /* may name another interface than the bound one */
    USHORT  wLength;            /* at most UFAM_DATA_MAX */
    UCHAR   flags;              /* UFAM_SF_* */
};

struct ufam {
    int     (*match)(USHORT vid, USHORT pid, UCHAR cls, UCHAR subclass, UCHAR protocol);
    ULONG   state_size;         /* per device, zeroed by the driver before open */
    ULONG   read_len;           /* the largest interrupt transfer; a short packet ends one */
    ULONG   (*read_len_of)(const void *state);  /* NULL, or the opened device's own */
    /* calls upad_open_pad; 0, or -1 to refuse the start */
    int     (*open)(UPAD *p, void *state, USHORT vid, USHORT pid);
    /* step counts from 0 within one op; reply is the data of the previous step's IN
       request (NULL, 0 at step 0 or after an OUT). Returns 1: issue *setup (data holds
       the OUT bytes), 0: done, -1: failed. The driver zeroes *setup before each call.
     * A transfer that fails, or moves fewer bytes than wLength, ends the op as failed
     * unless its flags say otherwise. ctl runs on the driver's worker alone and changes
     * nothing that input reads: reports may arrive while it runs. */
    int     (*ctl)(void *state, int op, int step, const UCHAR *reply, ULONG reply_len,
                   struct ufam_setup *setup, UCHAR *data);
    /* one interrupt transfer; gives its contacts to PtpFrame(&p->Ptp, ...) */
    void    (*input)(UPAD *p, void *state, const UCHAR *rep, ULONG len);
};

/* The table, ended by a NULL. */
extern const struct ufam *const UpadFamilies[];

#endif
