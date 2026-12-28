/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Middle-button scrolling for a stick whose packets reach the NT driver
 * outside a pad decoder (record 0001, section 19.3): while the middle button
 * is held, motion turns into wheel detents; a press released without a
 * detent is a middle click. The pad decoders' sticks use Ps2Stick. */
#ifndef RDC_STICKSCROLL_H
#define RDC_STICKSCROLL_H

#define STICK_SCROLL_STEP 12    /* stick counts per wheel detent */

typedef struct _STICK_SCROLL {
    unsigned char Held, Scrolled;
    long Acc;
} STICK_SCROLL;

/* Middle is the button's state. While it is held the motion is taken and the
 * return value is the wheel detents (away from the user is positive). *Click
 * is set on the release of a press that never scrolled: the caller reports a
 * middle press and release. The caller never reports the held button. */
static __inline int StickScrollStep(STICK_SCROLL *S, int Middle, long *Dx, long *Dy, int *Click)
{
    int wheel = 0;

    *Click = 0;
    if (Middle && !S->Held) {
        S->Held = 1;
        S->Scrolled = 0;
        S->Acc = 0;
    }
    if (!S->Held) return 0;
    if (!Middle) {
        S->Held = 0;
        *Click = !S->Scrolled;
        return 0;
    }
    S->Acc += *Dy;
    while (S->Acc >= STICK_SCROLL_STEP) { wheel--; S->Acc -= STICK_SCROLL_STEP; S->Scrolled = 1; }
    while (S->Acc <= -STICK_SCROLL_STEP) { wheel++; S->Acc += STICK_SCROLL_STEP; S->Scrolled = 1; }
    *Dx = 0;
    *Dy = 0;
    return wheel;
}

#endif
