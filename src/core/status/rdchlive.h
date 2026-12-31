/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHLIVE_H
#define RDCHLIVE_H

#include "rdchdiag.h"

/* Live input data (record 0047): the newest state of each device a driver
 * serves, for a window that shows it. One read-only call, no queue.
 *
 * The block grows by appending: a later driver may give a longer header, a
 * longer entry and further flags and kinds in Version 1. A reader takes the
 * header and entry sizes from the block and ignores what it does not know. */
#define RDCH_LV_VERSION      1U
#define RDCH_LV_HEADER_SIZE  32U
#define RDCH_LV_FIXED_SIZE   128U
#define RDCH_LV_CONTACT_SIZE 24U
#define RDCH_LV_CONTACTS     10U
#define RDCH_LV_ENTRY_SIZE   (RDCH_LV_FIXED_SIZE + RDCH_LV_CONTACTS * RDCH_LV_CONTACT_SIZE)
#define RDCH_LV_MAX_ROWS     16U
#define RDCH_LV_MAX_BLOCK    (RDCH_LV_HEADER_SIZE + RDCH_LV_MAX_ROWS * RDCH_LV_ENTRY_SIZE)

/* Kinds 1, 2, 3 and 5 are those of Status, with the same id and generation. */
#define RDCH_LV_KIND_PAD      1U
#define RDCH_LV_KIND_SCREEN   2U
#define RDCH_LV_KIND_PEN      3U
#define RDCH_LV_KIND_STICK    5U
#define RDCH_LV_KIND_MOUSE    6U
#define RDCH_LV_KIND_GAMEPAD  7U
#define RDCH_LV_KIND_KEYBOARD 8U
#define RDCH_LV_KIND_LAST     RDCH_LV_KIND_KEYBOARD
/* Ids of the kinds without a Status row, apart from those of Status. */
#define RDCH_LV_ID_MOUSE     0x100U
#define RDCH_LV_ID_KEYBOARD  0x200U

/* Header flags. */
#define RDCH_LV_F_LIVE       (1U << 0)
#define RDCH_LV_F_WITHHELD   (1U << 2)      /* not the console's session: no rows */
#define RDCH_LV_F_OVERFLOW   (1U << 3)

/* Entry flags. */
#define RDCH_LV_S_ENABLED    (1UL << 0)     /* the driver delivers this device's input */
#define RDCH_LV_S_DATA       (1UL << 1)     /* input has arrived in this period */
#define RDCH_LV_S_RANGE      (1UL << 2)     /* the four range fields */
#define RDCH_LV_S_CONTACTS   (1UL << 3)     /* the route knows its contacts: zero means none */
#define RDCH_LV_S_PRESSURE   (1UL << 4)     /* pressures are the device's own */
#define RDCH_LV_S_SIZE       (1UL << 5)     /* contact sizes are the device's own */
#define RDCH_LV_S_SCREEN_POS (1UL << 6)     /* contacts carry the place on the screen */
#define RDCH_LV_S_BOX        (1UL << 7)     /* two positions are the corners of a box */
#define RDCH_LV_S_CLICKPAD   (1UL << 8)     /* the pad is its own button */
#define RDCH_LV_S_NATIVE     (1UL << 9)     /* Windows' touch support has the device */
#define RDCH_LV_S_BUSY       (1UL << 10)    /* a calibration has it: no contacts */
#define RDCH_LV_S_IBM_STICK  (1UL << 11)    /* the stick takes the TrackPoint settings */
#define RDCH_LV_S_HW_BUTTONS (1UL << 12)    /* the hardware buttons are known */

/* Contact flags. */
#define RDCH_LV_C_TOUCH      (1U << 0)      /* on the surface; clear: a pen in range */
#define RDCH_LV_C_NO_SCREEN  (1U << 1)

/* Hardware buttons of a pen. Of a pad, stick or mouse: bit 0 left, 1 right,
 * 2 middle, 3 and 4 the side buttons. */
#define RDCH_LV_PEN_BARREL   (1UL << 1)
#define RDCH_LV_PEN_ERASER   (1UL << 2)

#define RDCH_LV_AGE_UNKNOWN  0xffffffffUL
#define RDCH_LV_AXES         6U             /* X, Y, Z, R, U, V: 0 to 65535 */
#define RDCH_LV_POV_CENTRED  0xffffU

/* Collection lasts this long after the last request. */
#define RDCH_LV_WINDOW_MS    1000U
/* A keyboard's count goes up by one for each step of this length, counted by
 * the driver's clock, in which a key came, and does so when the step is over:
 * it tells neither how many keys came nor when. */
#define RDCH_LV_KEY_STEP_MS  250U

struct rdch_live_contact {
    rdch_i32 x, y;                  /* the device's units, within the ranges */
    rdch_u16 screen_x, screen_y;    /* 0 to 65535 after calibration */
    rdch_u16 width, height;         /* 0: not known */
    rdch_u16 pressure;
    rdch_u16 id;
    rdch_u16 flags;
};

struct rdch_live_row {
    rdch_u32 id, generation;
    rdch_u16 kind, contacts;        /* contacts: entries of c */
    rdch_u32 flags;
    rdch_u16 fingers, max_contacts; /* fingers: counted, perhaps without a place */
    rdch_u32 hw_buttons, sent_buttons;
    rdch_u32 events, age_ms, touches, lifts;
    rdch_u16 presses[5];            /* of the sent buttons, bit 0 to 4 */
    rdch_u16 gesture, gesture_seq;  /* TWE_* of a screen, 0: none known */
    rdch_u16 pressure_max;
    rdch_u16 width_mm10, height_mm10;
    rdch_i32 x_min, x_max, y_min, y_max;
    rdch_i32 dx, dy;                /* the last motion sent */
    rdch_i32 sum_x, sum_y, wheel, pan;  /* of the period, wrapping */
    rdch_u16 axes[RDCH_LV_AXES], axis_mask, pov;
    struct rdch_live_contact c[RDCH_LV_CONTACTS];
};

/* ---- the producer ---- */

/* One a driver image. All zero to begin with. */
struct rdch_live_arm {
    volatile rdch_u32 on, asked, period;
    rdch_u32 epoch;
};

/* One a device, beside its state; all zero to begin with and again when the
 * device is set up. The producer's own lock covers it. */
struct rdch_live_data {
    rdch_u32 period, events, last_ms, touches, lifts, sent;
    rdch_i32 dx, dy, sum_x, sum_y, wheel, pan;
    rdch_u16 presses[5];
    rdch_u16 fingers;
};

/* This driver's. */
extern struct rdch_live_arm rdch_live;

/* The input path asks this first, before it reads a clock: 0 means that no
 * program wants the data, and nothing else is to be done. */
#define RDCH_LIVE_ON(arm) ((arm)->on != 0)

/* A program with the right to the data asks. Epoch: the console epoch of
 * Status; a change starts a new period, so that nothing collected for one
 * session reaches the next. */
void rdch_live_ask(struct rdch_live_arm *Arm, rdch_u32 Now, rdch_u32 Epoch);
/* The console went to another session: nothing more until the next request,
 * which starts a new period. */
void rdch_live_stop(struct rdch_live_arm *Arm);

/* The input path, only behind RDCH_LIVE_ON. */
void rdch_live_pointer(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now,
                       rdch_u32 Buttons, rdch_i32 Dx, rdch_i32 Dy, rdch_i32 Wheel, rdch_i32 Pan);
void rdch_live_touch(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now,
                     rdch_u32 Fingers);
void rdch_live_input(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now);
/* A key report came. There is no parameter for which. */
void rdch_live_key(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now);

/* An empty row, then what was collected for it in this period. */
void rdch_live_row(struct rdch_live_row *Row, rdch_u32 Id, rdch_u32 Generation, rdch_u16 Kind,
                   int Enabled);
void rdch_live_fill(struct rdch_live_row *Row, const struct rdch_live_arm *Arm,
                    const struct rdch_live_data *D, rdch_u32 Now);

/* Bytes of the answer; 0 below the header's size. A buffer too small for the
 * rows gets the header alone, whose total is the size to ask with. Out may be
 * the caller's buffer. A keyboard row gives its count and nothing else,
 * whatever it holds. */
rdch_u32 rdch_live_answer(const struct rdch_live_row *Rows, rdch_u32 Count,
                          const struct rdch_live_arm *Arm, rdch_u32 Now,
                          rdch_u8 *Out, rdch_u32 Capacity);
rdch_u32 rdch_live_withheld(rdch_u8 *Out, rdch_u32 Capacity);

/* ---- the reader ---- */

struct rdch_live_head {
    rdch_u32 total, period, now_ms;
    rdch_u16 flags, count;
};

/* 1 for a whole block; Head is filled for a header alone too, with 0. */
int rdch_live_head(struct rdch_live_head *Head, const rdch_u8 *Bytes, rdch_u32 Size);
/* Entry Index of a block rdch_live_head took: 0 for a malformed one, and for
 * one of a kind this build does not define. */
int rdch_live_read(struct rdch_live_row *Row, const rdch_u8 *Bytes, rdch_u32 Size, unsigned Index);

#endif
