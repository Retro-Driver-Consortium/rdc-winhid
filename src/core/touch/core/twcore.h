/*
 * twcore.h - the portable core of TOUCHWIN: the HID digitizer report descriptor parser
 * (touch screens, multitouch, pens, touch pads, the mouse collection of a device in mouse
 * mode), the contact tracker and gesture engine, calibration and settings.
 *
 * Plain C89 (Open Watcom for the VxDs, MinGW for the NT drivers, GCC for the host tests):
 * no floating point, no 64-bit arithmetic, no C library beyond what each platform has.
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#ifndef TWCORE_H
#define TWCORE_H

#include "../../store/rdchword.h"

#ifndef TW_TYPES_DEFINED
#define TW_TYPES_DEFINED
typedef unsigned char  tw_u8;
typedef unsigned short tw_u16;
typedef unsigned long  tw_u32;
typedef signed char    tw_s8;
typedef short          tw_s16;
typedef long           tw_s32;
#endif

#ifndef NULL
#define NULL ((void *)0)
#endif

#define TW_VERSION_MAJOR    1
#define TW_VERSION_MINOR    0
#define TW_VERSION_STR      "1.0"

#define TW_MAXSLOTS     10          /* contacts in one report (or one frame) */
#define TW_MAXDIGI      3           /* digitizer / pointer collections of one interface */
#define TW_MAXFEAT      8           /* feature reports whose length is kept */

/* ---- report descriptor ---- */

/* application collections */
#define TW_APP_NONE         0
#define TW_APP_TOUCHSCREEN  1       /* Digitizers 0Dh: Touch Screen 04h */
#define TW_APP_TOUCHPAD     2       /* Touch Pad 05h */
#define TW_APP_PEN          3       /* Pen 02h, Digitizer 01h */
#define TW_APP_MOUSE        4       /* Generic Desktop: Mouse 02h, Pointer 01h (mouse mode) */

struct tw_field {
    tw_s16 off;                     /* bit offset in the report (after the report id), -1 none */
    tw_u8  size;                    /* bits */
    tw_u8  sign;                    /* logical minimum below 0 */
    tw_s32 lmin, lmax;
};

struct tw_slot {                    /* the fields of one contact */
    struct tw_field tip, range, conf, id, x, y, w, h, press;
};

struct tw_digi {
    tw_u8  app;                     /* TW_APP_* */
    tw_u8  repid;                   /* input report id, 0 none */
    tw_u8  nslots;                  /* contacts per report */
    tw_u8  rel;                     /* mouse collection: relative X / Y */
    struct tw_slot s[TW_MAXSLOTS];
    struct tw_field count;          /* Contact Count */
    struct tw_field scan;           /* Scan Time */
    struct tw_field btn[3];         /* pen: barrel, eraser, invert; touch pad / mouse: buttons 1-3 */
    struct tw_field wheel;          /* mouse collection: wheel */
    tw_u16 inbits;                  /* bits of the input report (without the id) */
};

/* ---- frames ---- */
#define TW_CF_TIP       0x01        /* touching */
#define TW_CF_RANGE     0x02        /* pen in range (hovering when not touching) */
#define TW_CF_BARREL    0x04
#define TW_CF_ERASER    0x08
#define TW_CF_NOCONF    0x10        /* not confident (a palm): ignored */
/* Frame physical_flags only: a capture boundary fell inside this frame. */
#define TW_CF_CUT       0x20

struct tw_contact {
    tw_u16 id;
    tw_u8  flags;                   /* TW_CF_* */
    tw_u8  press;                   /* pressure 0 - 255, 0 unknown too */
    tw_u16 x, y;                    /* 0 - 65535 across the digitizer */
    tw_u16 w, h;                    /* contact size, 0 unknown (0 - 65535 too) */
};

struct tw_frame {
    tw_u8 physical_flags, physical_contacts;
    tw_u8  app;                     /* TW_APP_* of the collection */
    tw_u8  n;
    tw_u8  buttons;                 /* touch pad / mouse buttons, bit 0 left */
    tw_u8  rel;                     /* mouse collection: dx, dy relative */
    tw_s16 dx, dy, wheel;
    struct tw_contact c[TW_MAXSLOTS];
};

struct tw_partial {
    struct tw_frame frame;
    tw_u32 epoch;
    tw_u8 expect, got;
};

struct tw_hid {
    int    ndigi;
    struct tw_digi d[TW_MAXDIGI];
    int    anyid;                   /* the descriptor uses report ids */
    /* features */
    tw_u8  maxc_id;                 /* Contact Count Maximum (55h) */
    struct tw_field maxc;
    tw_u8  mode_id;                 /* Device Mode / Input Mode (52h) of the configuration collection (0Eh) */
    struct tw_field mode;
    tw_u8  devid_id;                /* Device Identifier (53h) */
    struct tw_field devid;
    tw_u8  sel_id;                  /* touch pad: Surface Switch (57h), Button Switch (58h) */
    struct tw_field surf, bsw;
    tw_u8  nfeat;
    tw_u8  feat_id[TW_MAXFEAT];
    tw_u16 feat_bits[TW_MAXFEAT];
    struct tw_partial partial[TW_MAXDIGI];
};

/* parse a report descriptor: the number of digitizer / pointer collections found (0: not ours) */
int tw_hid_parse(struct tw_hid *h, const tw_u8 *rd, int n);
/* the first collection of a kind, -1 none */
int tw_hid_find(const struct tw_hid *h, int app);
/* a digitizer that TOUCHWIN serves: a touch screen, a pen, or a touch pad */
int tw_hid_is_touch(const struct tw_hid *h);
/* bytes of a feature report (with its id byte when the descriptor has ids), 0 unknown */
int tw_hid_feature_len(const struct tw_hid *h, tw_u8 id);
/* build the Device Mode feature report (2 multi-input, 0 mouse; touch pads: 3) and, for touch
   pads, the selective reporting one: bytes into buf (id first when the device uses ids), 0 none */
int tw_hid_mode_report(const struct tw_hid *h, int mode, tw_u8 *buf, int max);
int tw_hid_select_report(const struct tw_hid *h, tw_u8 *buf, int max);
/* the Contact Count Maximum of a feature report read from the device, 0 unknown */
int tw_hid_maxc_value(const struct tw_hid *h, const tw_u8 *rep, int len);
tw_s32 tw_hid_get(const tw_u8 *r, tw_u32 len, const struct tw_field *f);

/* Match an input report ID to a decoded collection, or return -1. */
int tw_hid_collection(const struct tw_hid *h, tw_u8 id);
/* Restart assembly after an input discontinuity. */
void tw_hid_restart(struct tw_hid *h);

/* one input report: 1 when a frame is complete in *f (hybrid mode: after its last report) */
int tw_hid_input_epoch(struct tw_hid *h, const tw_u8 *r, tw_u32 len,
                       struct tw_frame *f, tw_u32 epoch, tw_u32 *frame_epoch);
int tw_hid_input(struct tw_hid *h, const tw_u8 *r, tw_u32 len, struct tw_frame *f);

/* ---- settings ---- */
#define TWF_HOLD        0x0001      /* press and hold: right click */
#define TWF_TWOTAP      0x0002      /* two-finger tap: right click */
#define TWF_SCROLL      0x0004      /* two-finger scroll: wheel */
#define TWF_ZOOM        0x0008      /* pinch: Ctrl + wheel */
#define TWF_NATURAL     0x0010      /* scrolling moves the content with the fingers */
#define TWF_HSCROLL     0x0020      /* horizontal scrolling (tilt wheel / AC Pan) */
#define TWF_DBLSNAP     0x0040      /* the second tap of a double tap at the first one's place */
#define TWF_NATIVE      0x0100      /* Windows 7 and later: leave the device to Windows' touch support */
#define TWF_PENHOLD     0x0200      /* press and hold with a pen too */
#define TWF_MULTI       0x0400      /* three / four finger taps and swipes (their actions below) */
#define TWF_FEEDBACK    0x0800      /* visual feedback (TWCTL's helper draws it: tap, press and hold) */
#define TWF_DEFAULT     (TWF_HOLD | TWF_TWOTAP | TWF_SCROLL | TWF_ZOOM | TWF_NATURAL | TWF_HSCROLL | TWF_DBLSNAP | \
                         TWF_MULTI | TWF_FEEDBACK)

/* actions of the three / four finger gestures (tw_config.tap3 ...) */
#define TWA_NONE        0
#define TWA_MIDDLE      1           /* a middle click */
#define TWA_NEXTAPP     2           /* Alt + Tab */
#define TWA_PREVAPP     3           /* Alt + Shift + Tab */
#define TWA_START       4           /* Ctrl + Esc: the Start menu (Windows 3.x / NT 3.x: the Task List) */
#define TWA_DESKTOP     5           /* Windows + D: the desktop */
#define TWA_BACK        6           /* Alt + Left: back (browsers, Explorer) */
#define TWA_FORWARD     7           /* Alt + Right: forward */
#define TWA_CLOSE       8           /* Alt + F4 */
#define TWA_TASKVIEW    9           /* Windows + Tab (Vista: Flip 3D, 10: Task View) */
#define TWA_RIGHT       10          /* a right click */
#define TWA_LAST        10
/* swipe directions (tw_config.sw3[], sw4[]) */
#define TWD_LEFT        0
#define TWD_RIGHT       1
#define TWD_UP          2
#define TWD_DOWN        3

struct tw_config {
    tw_u16 flags;                   /* TWF_* */
    tw_u16 hold_ms;                 /* press and hold time (900) */
    tw_u16 twotap_ms;               /* longest two-finger tap (350) */
    tw_u16 tap_ms;                  /* touch pads: longest tap (220) */
    tw_u16 dbl_ms;                  /* double tap time (500) */
    tw_u16 slop;                    /* movement that is no tap / hold, 1/65536 of the screen (1000) */
    tw_u16 dbl_slop;                /* double tap: distance of the two taps (2500) */
    tw_u16 scroll_step;             /* finger travel per wheel notch (2600) */
    tw_u16 zoom_pct;                /* finger distance change per zoom notch, percent (15) */
    tw_u16 pad_speed;               /* touch pads: mickeys for a full pad width (1600) */
    tw_u8  rotate;                  /* 0, 1 (90 degrees clockwise), 2 (180), 3 (270) */
    tw_u8  swap, invx, invy;
    tw_u16 xmin, xmax, ymin, ymax;  /* the digitizer range that maps onto the screen (0 - 65535) */
    tw_u16 ctrl_hold;               /* ms Ctrl stays down after a zoom (0): for wheels that reach the
                                       window late (USBWIN's WINWHEEL on Windows 3.x / 9x, TW_CTRL_HOLD_9X) */
    tw_u8  tap3, tap4;              /* TWA_* of a three / four finger tap */
    tw_u8  sw3[4], sw4[4];          /* ... of a three / four finger swipe, TWD_* order */
};

void tw_config_default(struct tw_config *c);
/* a setting by its name (INI / registry value names below): 1 known, 0 not */
int tw_config_set(struct tw_config *c, const char *name, tw_s32 v);
tw_s32 tw_config_get(const struct tw_config *c, const char *name);
extern const char *const tw_config_names[];     /* NULL terminated */

/* calibration: raw 0 - 65535 (after rotation / swap / invert) to the screen's 0 - 65535 */
void tw_cal_orient(const struct tw_config *c, tw_u16 *x, tw_u16 *y);
int tw_cal_fit_valid(const struct tw_config *c);
void tw_cal_scale(const struct tw_config *c, tw_u16 *x, tw_u16 *y);
/* the range from the raw points measured at two targets each placed `inset' (1/65536) from the
   screen edges: the top left and the bottom right target */
void tw_cal_compute(struct tw_config *c, tw_u16 rx0, tw_u16 ry0, tw_u16 rx1, tw_u16 ry1, tw_u16 inset);

/* ---- gestures ---- */
#define TW_BTN_LEFT     0x01
#define TW_BTN_RIGHT    0x02
#define TW_BTN_MIDDLE   0x04
/* modifiers held (tw_out.keys): the bits of a HID keyboard report's left modifiers */
#define TW_KEY_CTRL     0x01
#define TW_KEY_SHIFT    0x02
#define TW_KEY_ALT      0x04
#define TW_KEY_WIN      0x08
/* another key held with them (tw_out.key) */
#define TW_K_NONE       0
#define TW_K_TAB        1
#define TW_K_ESC        2
#define TW_K_LEFT       3
#define TW_K_RIGHT      4
#define TW_K_UP         5
#define TW_K_DOWN       6
#define TW_K_D          7
#define TW_K_F4         8
#define TW_KEY_MS       40          /* ms between the steps of a key combination */
/* a key's codes: HID usage (page 7), PC set 1 make code (E0 keys | 100h), Windows virtual key;
   m: a TW_KEY_* bit (one) instead of k */
tw_u8  tw_key_usage(int k);
tw_u16 tw_key_scan(int k);
tw_u8  tw_key_vk(int k);
tw_u16 tw_mod_scan(int m);
tw_u8  tw_mod_vk(int m);
#define TW_CLICK_MS     30          /* a click: the button down this long (pointer ports that keep
                                       only the latest state would lose a down and up at once) */
#define TW_CTRL_HOLD_9X 1500        /* ZoomCtrlHold's default on Windows 3.x / 9x */
#define TW_CTRL_SETTLE  150         /* ms between Ctrl and the first zoom notch: the keyboard path of
                                       some systems (Windows 9x VKD) is slower than the pointer's */

#define TW_OUT_ABS      0x01        /* x, y: an absolute position (0 - 65535) */
#define TW_OUT_REL      0x02        /* dx, dy: relative motion (mickeys) */

struct tw_out {
    tw_u8  flags;                   /* TW_OUT_* */
    tw_u8  buttons;                 /* TW_BTN_* held */
    tw_u8  keys;                    /* TW_KEY_* held */
    tw_u8  key;                     /* TW_K_* held, 0 none */
    tw_u16 x, y;
    tw_s16 dx, dy;
    tw_s16 wheel, hwheel;           /* notches (each WHEEL_DELTA, 120); hwheel > 0: to the right */
};

typedef void (*tw_emit_fn)(void *ctx, const struct tw_out *o);
typedef void (*tw_log_fn)(void *ctx, const char *line);

struct tw_track {
    tw_u16 id;
    tw_u8  used, seen;
    tw_u16 x, y, x0, y0;            /* now, and where it went down (screen) */
    tw_u32 t0;
};

struct tw_stats {
    tw_u32 frames, taps, dbltaps, holds, twotaps, drags, scrolls, zooms, notches;
    tw_u32 multis;                  /* three / four finger gestures */
    tw_u16 rawx, rawy;              /* oriented in mode 0, source coordinates in mode 2 */
    tw_u16 scrx, scry;              /* ... and on the screen */
    tw_u8  rawdown;                 /* the last contact touches */
    tw_u8  maxn;                    /* most contacts seen at once */
    tw_u32 rawseq;                  /* frames with a contact */
};

/* gesture states */
#define TWS_IDLE    0
#define TWS_PEND    1               /* one finger down: tap, hold or drag decides */
#define TWS_DRAG    2               /* left button held, moving */
#define TWS_HELD    3               /* the hold time passed: right click on release */
#define TWS_TWO     4               /* two fingers: tap, scroll or zoom decides */
#define TWS_SCROLL  5
#define TWS_ZOOM    6
#define TWS_WAIT    7               /* a gesture ended: until every finger is up */
#define TWS_PEN     8               /* a pen touches / hovers */
#define TWS_PAD     9               /* touch pad: one finger moves the pointer */
#define TWS_MULTI   10              /* three or more fingers: a tap or a swipe decides */

/* gesture events for the feedback (tw_engine.ev) */
#define TWE_TAP     1
#define TWE_DTAP    2               /* a double tap's second tap */
#define TWE_RCLICK  3               /* press and hold released: the right click */
#define TWE_HELD    4               /* the hold time reached (the finger is still down) */
#define TWE_TWOTAP  5
#define TWE_DRAG    6
#define TWE_SCROLL  7
#define TWE_ZOOM    8
#define TWE_MULTI   9               /* a three / four finger tap or swipe (evn fingers, evact) */

struct tw_engine {
    struct tw_config cfg;
    tw_emit_fn emit;
    tw_log_fn log;
    void *ctx;
    struct tw_track t[TW_MAXSLOTS];
    int    state;
    int    p0, p1;                  /* the tracks of the gesture's first and second finger */
    tw_u32 tstate;                  /* when the state began */
    tw_u8  buttons, keys;
    tw_u16 px, py;                  /* the pointer */
    tw_u16 gx, gy;                  /* where the gesture's first finger went down */
    tw_s32 d0, dref;                /* two fingers: distance at the start / at the last zoom notch */
    tw_s32 cx0, cy0, accx, accy;    /* two fingers: centroid at the start, scroll travel */
    tw_u32 lasttap;                 /* double tap snapping */
    tw_u16 tapx, tapy;
    tw_s32 padx, pady;              /* touch pad: last position, remainder */
    tw_s32 remx, remy;
    tw_u8  padmoved;
    tw_u8  maxn;                    /* fingers seen in the current gesture */
    tw_u32 tctrl;                   /* when Ctrl went down (zoom notches wait TW_CTRL_SETTLE ms) */
    tw_u8  uppend;                  /* a click's button goes up at upat (tw_engine_tick) */
    tw_u8  ctrlpend;                /* Ctrl goes up at ctrlat (ZoomCtrlHold) */
    tw_u32 ctrlat;
    tw_u32 upat;
    tw_u8  key;                     /* TW_K_* held */
    tw_u8  kn, ki;                  /* a key combination's steps: kq[ki .. kn - 1], one each TW_KEY_MS */
    tw_u16 kq[8];                   /* keys | key << 8 */
    tw_u32 kat;
    tw_u8  mswiped;                 /* three or more fingers: a swipe was done */
    tw_u8  ev, evn, evact;          /* the last gesture event (TWE_*), its fingers, its action */
    tw_u16 evseq, evx, evy;
    tw_u32 lastframe;
    struct tw_stats st;
    tw_u16 fit_mode;
    rdch_i32 fit_q[6];
};

void tw_engine_init(struct tw_engine *e, const struct tw_config *c, tw_emit_fn emit, tw_log_fn log, void *ctx);
struct rdch_cal_record;
/* A valid mode 0 record clears the fit. Rejected records leave it intact. */
int tw_cal_set_fit(struct tw_engine *e, const struct rdch_cal_record *record);
void tw_cal_map(struct tw_engine *e, tw_u16 *x, tw_u16 *y);
void tw_engine_config(struct tw_engine *e, const struct tw_config *c);
/* a frame of a collection (TW_APP_*), at time now (ms, any origin, wrapping) */
void tw_engine_frame(struct tw_engine *e, const struct tw_frame *f, tw_u32 now);
/* timers (press and hold): call every 10 - 50 ms while a finger is down */
void tw_engine_tick(struct tw_engine *e, tw_u32 now);
/* every button and key up (device gone) */
void tw_engine_reset(struct tw_engine *e);
/* a finger is down (the platform's tick may stop when none is) */
int tw_engine_busy(const struct tw_engine *e);
/* press and hold: 0 - 1000 of the hold time while a still finger waits for it, 1000 when reached */
int tw_engine_hold(const struct tw_engine *e, tw_u32 now);

struct tw_info;
void tw_info_fill(struct tw_info *i, const struct tw_engine *e);

/* ---- serial touch screen controllers (twser.c) ---- */
#define TW_SER_AUTO     0
#define TW_SER_ELO      1           /* ELO SmartSet 10-byte packets, 9600 baud */
#define TW_SER_MTOUCH   2           /* MicroTouch / 3M Format Tablet, 9600 baud */
#define TW_SER_PENMOUNT 3           /* PenMount 9000, 19200 baud */
#define TW_SER_EGALAX   4           /* eGalax / TouchKit serial, 9600 baud */
#define TW_SER_ELO6B    5           /* ELO legacy E281A-4002 6-byte packets, 9600 baud */
#define TW_SER_ELO4B    6           /* ELO legacy E271-140 4-byte packets, 9600 baud */
#define TW_SER_ELO3B    7           /* ELO legacy E261-280 3-byte packets, 9600 baud */
#define TW_SER_PM6000   8           /* PenMount 6000, 19200 baud */
#define TW_SER_PM3000   9           /* PenMount 3000 (two contacts, the first is the pointer), 38400 baud */
#define TW_SER_N        10

struct tw_ser {
    tw_u8  proto;                   /* TW_SER_* (AUTO until one is recognized) */
    tw_u8  detected;                /* AUTO found proto */
    tw_u8  prefer;                  /* AUTO: the controller found before, or TW_SER_AUTO */
    tw_u32 heard;                   /* AUTO: bytes received */
    tw_u8  down;                    /* the last report touched */
    tw_u8  score[TW_SER_N];
    tw_u16 x, y;
    int    n;                       /* bytes of the packet so far */
    tw_u8  buf[32];
    tw_u32 good, bad, packets;      /* packets, bytes thrown away, touch reports */
    tw_u8  act[2], ptr;             /* PenMount 3000: the slots touching, the pointer's slot (FFh none) */
    tw_u16 sx[2], sy[2];            /* ... and their positions */
};

void tw_ser_init(struct tw_ser *s, int proto);
/* after init: one touching packet of proto names it while AUTO */
void tw_ser_prefer(struct tw_ser *s, int proto);
/* the one AUTO candidate has() answers for (its fit is stored), else TW_SER_AUTO */
int tw_ser_remembered(int (*has)(void *ctx, int proto), void *ctx);
/* a received byte: 1 when *f is a frame (one contact, or none: lifted) */
int tw_ser_byte(struct tw_ser *s, tw_u8 b, struct tw_frame *f);
/* nothing came for a while (about 200 ms) while touching: the lift (1, *f) */
int tw_ser_idle(struct tw_ser *s, struct tw_frame *f);
/* 1 when proto reports no lift and its lift is the controller going quiet (ELO4B): the idle lift
   is then the normal end of a touch, not a lost untouch packet */
int tw_ser_quiet_lift(int proto);
const char *tw_ser_name(int proto);
int tw_ser_proto(const char *name);         /* -1 unknown */
tw_u32 tw_ser_baud(int proto);

/* ---- small helpers ---- */
int tw_fmt(char *buf, int max, const char *fmt, ...);  /* %u %d %x %s %c, width digits */
int tw_stricmp(const char *a, const char *b);

#endif
