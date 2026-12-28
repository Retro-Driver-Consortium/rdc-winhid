/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHEELROUTE_H
#define WHEELROUTE_H

#define PLAT_WHEEL_DELTA 120L
/* 273 * 120 = 32760: the largest multiple of the detent that the signed
   delta word of WM_MOUSEWHEEL carries. */
#define PLAT_WHEEL_MAX_NOTCHES 273

/* The Win32 GetVersion high bit identifies the consumer Windows line. */
static int wheel_native_version(unsigned long version)
{
    unsigned int minor = (unsigned int)((version >> 8) & 0xff);
    return (version & 0x80000000UL) && (version & 0xff) == 4 &&
           (minor == 10 || minor == 90);
}

/* GetProcessVersion returns the expected major version in the high word. */
static int wheel_native_process_version(unsigned long version)
{
    return (version >> 16) >= 4;
}

/* The signed delta of the next native wheel event for the *notches
   detents still to send, and those detents taken off *notches. One event
   carries every detent of a notification, up to PLAT_WHEEL_MAX_NOTCHES.
   With one event per detent, a program got only part of a notification's
   detents on Windows Me, and on Windows 98 part of them late (record 0025
   section 2.1). Zero when nothing is left. */
static long wheel_native_batch(int *notches, int invert)
{
    int n = *notches;

    if (n > PLAT_WHEEL_MAX_NOTCHES) n = PLAT_WHEEL_MAX_NOTCHES;
    if (n < -PLAT_WHEEL_MAX_NOTCHES) n = -PLAT_WHEEL_MAX_NOTCHES;
    *notches -= n;
    return (invert ? -(long)n : (long)n) * PLAT_WHEEL_DELTA;
}

/* The scroll lines of `notches` detents at `lines` lines each, held within the
   helper's 16-bit count: the mouse driver merges notifications it has not yet
   handed over, so `notches` can be anything up to 32767, and a fast touch pad
   scroll speed makes a large one reachable. */
#define WHEEL_LINES_MAX 32767L

static int wheel_lines(int notches, int lines)
{
    long n = (long)notches * lines;

    if (n > WHEEL_LINES_MAX) n = WHEEL_LINES_MAX;
    if (n < -WHEEL_LINES_MAX) n = -WHEEL_LINES_MAX;
    return (int)n;
}

typedef void (*wheel_native_proc)(long delta);
typedef void (*wheel_scroll_proc)(int step);

/* One notification of `notches` detents on the route chosen for it: the
   native route sends wheel_native_batch events, the other one scroll
   step per detent. */
static void wheel_route(int notches, int native, int invert,
                        wheel_native_proc send_native, wheel_scroll_proc scroll_step)
{
    int step = notches > 0 ? 1 : -1;

    if (native) {
        while (notches) send_native(wheel_native_batch(&notches, invert));
        return;
    }
    while (notches) {
        scroll_step(step);
        notches -= step;
    }
}

#endif
