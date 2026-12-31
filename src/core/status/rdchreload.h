/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHRELOAD_H
#define RDCHRELOAD_H

#include "rdchdiag.h"

/* "Read the settings again" (record 0048). A program that has written the
 * driver's settings sends RDCHCTL_RELOAD with no input, on a handle opened
 * for writing. The answer names the settings whose stored value is not in
 * force yet. It is the state after the request, not the difference to the
 * one before: a setting that waits is named by every answer until it is in
 * force or its old value is stored again.
 *
 * The block grows by appending, as that of record 0047: a reader takes the
 * header and entry sizes from the block. */
#define RDCH_RL_VERSION     1U
#define RDCH_RL_HEADER_SIZE 32U
#define RDCH_RL_ENTRY_SIZE  32U
#define RDCH_RL_NAME_SIZE   28U             /* a zero always ends the name */
#define RDCH_RL_MAX_WAITING 64U
#define RDCH_RL_MAX_BLOCK   (RDCH_RL_HEADER_SIZE + RDCH_RL_MAX_WAITING * RDCH_RL_ENTRY_SIZE)

/* Header flags. */
#define RDCH_RL_F_DONE      (1U << 0)       /* the settings were read */
#define RDCH_RL_F_LATER     (1U << 1)       /* some take effect when the touch or the button ends */
#define RDCH_RL_F_OVERFLOW  (1U << 2)       /* more wait than are named; the groups have them all */

/* What a setting waits for. A reader takes an unknown value as 1. */
#define RDCH_RL_WAIT_RESTART 1U             /* a restart of Windows */
#define RDCH_RL_WAIT_DEVICE  2U             /* the device's next start: plugged in again, or a restart */

/* Groups of settings, for a page that shows one. */
#define RDCH_RL_G_PAD       (1UL << 0)      /* Touchpad* */
#define RDCH_RL_G_STICK     (1UL << 1)      /* Stick* */
#define RDCH_RL_G_TOUCH     (1UL << 2)      /* the other Touch*: gestures, native mode, on and off */
#define RDCH_RL_G_DIRECTION (1UL << 3)      /* TouchRotation, SwapXY, InvertX and Y, X and Y Min and Max */
#define RDCH_RL_G_MOUSE     (1UL << 4)      /* Mouse*, WheelMode, ReportWheel */
#define RDCH_RL_G_GAMEPAD   (1UL << 5)      /* those of the game pad driver */
#define RDCH_RL_G_START     (1UL << 6)      /* everything else: read when the driver starts */

struct rdch_reload {
    rdch_u16 flags, changed, waiting;       /* changed: settings whose new value was taken over */
    rdch_u32 groups, restart, device;       /* the driver's groups; those with a setting that waits */
    rdch_u32 took;                          /* those with one that can wait for a touch or a button; not in the answer */
    struct {
        const char *name;
        rdch_u16 wait;
    } entry[RDCH_RL_MAX_WAITING];
};

/* The group of a setting by its name; the game pad driver names its own. */
rdch_u32 rdch_reload_group(const char *Name);

/* The producer: an empty answer, then each setting that waits. The name is
 * kept by reference until the answer is written. Group: 0 for the name's. */
void rdch_reload_init(struct rdch_reload *R, rdch_u32 Groups);
void rdch_reload_wait(struct rdch_reload *R, const char *Name, rdch_u32 Group, rdch_u16 Wait);
/* Bytes written; 0 below the header's size. A buffer too small for the names
 * gets the header alone, whose total is the size to ask with. The request
 * has taken effect all the same, and asking again does no harm. */
rdch_u32 rdch_reload_answer(const struct rdch_reload *R, rdch_u8 *Out, rdch_u32 Capacity);

/* The reader. */
struct rdch_reload_head {
    rdch_u32 total, groups, restart, device;
    rdch_u16 flags, changed, waiting;
};
/* 1 for a whole block; Head is filled for a header alone too, with 0. */
int rdch_reload_head(struct rdch_reload_head *Head, const rdch_u8 *Bytes, rdch_u32 Size);
/* Setting Index of the waiting ones: its name into Name (RDCH_RL_NAME_SIZE
 * bytes) and what it waits for; 0 for a malformed block. */
rdch_u16 rdch_reload_read(char *Name, const rdch_u8 *Bytes, rdch_u32 Size, unsigned Index);

#endif
