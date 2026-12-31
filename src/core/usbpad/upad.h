/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * upad.h - a USB touch pad (design record 0034), with no operating system calls:
 * recognise the pad from its report descriptor, make the feature report that puts it in
 * touch pad mode, turn its input reports into gestures (ptp.c) and encode the result as
 * the reports of the descriptor the driver presents.
 *
 * The caller serializes every call for one UPAD. The host gives OsTimeMs, OsGetConfig,
 * RdcGetConfig, UsbMemSet, UsbMemCpy, UsbLog, OsLock and OsUnlock, as ptp.c needs them.
 */
#ifndef UPAD_H
#define UPAD_H

#include "usbinput.h"
#include "ptp.h"
#ifdef PTP_LIVE
#include "rdchlive.h"
#endif

#define UPAD_QUEUE          32          /* events the presented device has not yet read */
#define UPAD_GAP_MS         100         /* between two button changes, for a host that wants it (Gap) */
#define UPAD_ID_MOUSE       1
#define UPAD_ID_KEYBOARD    2
#define UPAD_REPORT_MAX     9           /* the longest report upad_take returns */
#define UPAD_NO_MOUSE       0xFFFFFFFFUL

typedef struct _UPAD_EVENT {
    UCHAR   Keyboard;                   /* 1: a Ctrl key report, Buttons = 0 or 1 */
    UCHAR   Buttons;                    /* bit 0 left, 1 right, 2 middle, 3 back, 4 forward */
    LONG    Dx, Dy, Wheel, Pan;
} UPAD_EVENT;

typedef struct _UPAD {
    PTP_STATE           Ptp;
    HID_PTP_LAYOUT      Layout;
    PTP_HID_BUTTONS     Buttons;
    HID_MOUSE_LAYOUT    Mouse;          /* the mouse collection: a pad in mouse mode */
    UCHAR               HaveMouse;
    UCHAR               Plain;          /* no touch pad mode: the mouse collection alone is served */
    UCHAR               Gestures;       /* TouchpadGestures: the mode is set and contacts read */
    UCHAR               Pinch;          /* the keyboard collection is presented */
    UCHAR               EngineButtons;  /* as last queued by each source */
    UCHAR               MouseButtons;
    UCHAR               Ctrl;
    UCHAR               SentButtons;    /* as the host was last told */
    UCHAR               SentCtrl;
    UCHAR               Gap;            /* set after upad_open: see upad_pending */
    UCHAR               Nudge;          /* steps left that repeat the released state */
    ULONG               ChangeMs;       /* when the last button change or step left */
    ULONG               InputLen;       /* the longest input report, its ID included */
    UCHAR               PadType;        /* the Pad Type feature, 0 not read */
    /* a family's pad (ufam.h): no descriptor layout, contacts given to the engine */
    UCHAR               Contacts;
    LONG                MinX, MaxX, MinY, MaxY, XRes, YRes;
    ULONG               PadFlags;
    ULONG               MouseLen;       /* a family's mouse report, its ID included; 0 the descriptor was
                                           not read, UPAD_NO_MOUSE it names none */
    ULONG               Head, Count;
    ULONG               Lost;           /* motion events merged or dropped on a full queue */
    void               *ZoomContext;
    UCHAR             (*Zoom)(void *Context, SHORT Detents);   /* the host's, set after upad_open, or NULL: it
                                           takes a pinch's detents, or says 0 */
    UPAD_EVENT          Queue[UPAD_QUEUE];
    UCHAR               Taken;          /* the report at hand: 1 contacts, 2 mouse */
#ifdef PTP_LIVE
    struct rdch_live_data Live;         /* record 0047 */
    ULONG   LivePeriod;                 /* a whole frame of contacts was taken in this one */
    ULONG   ButtonPeriod;               /* that, or a report of the pad in mouse mode */
#endif
} UPAD;

/* 0: a precision touch pad with an Input Mode feature, or a device with a relative mouse,
   which is served as a plain mouse (Plain); -1: neither (the caller refuses the start).
   Zeroes *p first. */
int     upad_open(UPAD *p, const UCHAR *Desc, ULONG Len);

/* A pad a family decodes (ufam.h): the engine takes contacts from PtpFrame, with these
   ranges (Y down), PTP_PAD_* flags and units per mm (0 unknown). Zeroes *p first. */
void    upad_open_pad(UPAD *p, LONG MinX, LONG MaxX, LONG MinY, LONG MaxY, ULONG Flags,
                      LONG XRes, LONG YRes);

/* A family's pad: the mouse collection of its report descriptor says what its mouse mode
   sends, as the system's driver reads it; with no relative mouse in it no report is one. */
void    upad_family_mouse(UPAD *p, const UCHAR *Desc, ULONG Len);
/* Passes on a transfer that is that mouse report (p->MouseLen not 0); 0 when it is not. */
int     upad_family_report(UPAD *p, const UCHAR *Rep, ULONG Len);

/* Without it: a boot report, passed on as it is. Buttons: bit 0 left,
   1 right, 2 middle. */
void    upad_mouse(UPAD *p, UCHAR Held, LONG Dx, LONG Dy);

/* Input of the interface that upad_open's reader drops: a keyboard, or anything else that is
   not a touch pad, its configuration, a mouse or vendor-defined. */
#define UPAD_OTHER_KEYBOARD 1
#define UPAD_OTHER_INPUT    2
UCHAR   upad_other_input(const UCHAR *Desc, ULONG Len);

/* The feature report that sets Input Mode 3, or 0 (mouse) with TouchpadGestures 0, report
   ID first (0 when the descriptor uses none); the length, or 0 when it does not fit. */
ULONG   upad_mode_report(const UPAD *p, UCHAR *Out, ULONG Max);

/* The Pad Type feature: its report ID and length in bytes with the ID, 0 when the pad has
   none; upad_pad_type takes the reply of GET_REPORT, report ID first. */
ULONG   upad_pad_type_report(const UPAD *p, UCHAR *Id);
void    upad_pad_type(UPAD *p, const UCHAR *Reply, ULONG Len);

/* One interrupt IN transfer, report ID first when the descriptor uses them. */
void    upad_input(UPAD *p, const UCHAR *Rep, ULONG Len);
void    upad_tick(UPAD *p);             /* every 10 to 50 ms while upad_busy */
int     upad_busy(const UPAD *p);
/* Stop, removal, reset: every button and Ctrl goes up, the fingers are forgotten. */
void    upad_release(UPAD *p);

/* The next report for the host, its length (0 none, or Max too small). */
ULONG   upad_take(UPAD *p, UCHAR *Out, ULONG Max);
/* Windows 95's HID class posts every button change it has in one go, and VMOUSE keeps only
   the first while one is pending: a press with its release right behind it stays a press. So
   with Gap set a button change waits until UPAD_GAP_MS after the one before, and what is
   queued behind it waits too. The class gives no notice of a delivery, so after a release the
   pointer also goes one step and back, each a gap later: any motion makes the class post the
   buttons as they are, a release that was lost all the same included. */
int     upad_pending(const UPAD *p);
/* With Gap: a report or a step is still owed, so that upad_tick has to come. */
int     upad_owed(const UPAD *p);

#ifdef PTP_LIVE
/* Live data (record 0047): after each input report, for the count of touches; and the
   pad's part of a row. */
void    upad_live_input(UPAD *p);
void    upad_live(const UPAD *p, struct rdch_live_row *Row, ULONG Now);
#endif

/* The presented report descriptor; the length, 0 when Max is too small. */
ULONG   upad_report_descriptor(const UPAD *p, UCHAR *Out, ULONG Max);

#endif
