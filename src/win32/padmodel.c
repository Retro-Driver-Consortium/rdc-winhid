/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "padmodel.h"

/* RDCHID's switch for the same thing as StickMiddleScroll 0. */
#define NO_SCROLL "NOSTICKSCROLL"

/* docs/using/nt-settings.md and usb-touch-pad.md: default, highest value. */
static const struct {
    unsigned long standard, high;
} fields[PADSET_FIELDS] = {
    { 1, 1 },   /* TouchpadTap */
    { 1, 1 },   /* TouchpadTapDrag */
    { 0, 1 },   /* TouchpadDragLock */
    { 1, 1 },   /* TouchpadSwipe */
    { 0, 1 },   /* TouchpadPinch */
    { 1, 1 },   /* TouchpadAccel */
    { 2, 2 },   /* TouchpadScroll */
    { 2, 2 },   /* TouchpadEdgeScroll */
    { 100, 1000 },   /* TouchpadSpeed */
    { 100, 1000 },   /* TouchpadScrollSpeed */
    { 1, 1 },   /* StickMiddleScroll */
    { PADSET_UNSET, 255 },   /* StickSensitivity */
    { PADSET_UNSET, 255 },   /* StickSpeed */
    { 1, 1 },   /* TouchpadTwoFingerRight */
    { 1, 1 }    /* TouchpadCornerRight */
};

/* The power-on values of the two the page shows. */
#define POWER_ON_SENSITIVITY 128
#define POWER_ON_STICKSPEED 97

unsigned padmodel_fields(unsigned place, int pad, int stick, const struct padset_system *os)
{
    unsigned mask = 0;
    int pinch;

    if (pad) mask |= PADSET_PAD_FIELDS;
    /* The stick settings are read by the PS/2 and SMBus drivers alone. */
    if (stick && (place == PADSET_PS2 || place == PADSET_SMBUS ||
                          place == PADSET_RDCHID))
        mask |= PADSET_STICK_FIELDS;
    if (place == PADSET_RDCHID) return mask & PADSET_RDCHID_FIELDS;
    /* A pinch needs wheel messages and a way to hold Ctrl (nt-settings.md):
     * Windows NT 4.0 and later, SMBus from Windows 2000, PS/2 not on
     * Windows 2000. */
    pinch = os->win9x ? 1 : os->major >= 4;
    /* The first wheel messages of NT 4.0 came with Service Pack 3. */
    if (!os->win9x && os->major == 4 && os->pack < 3 && place != PADSET_USB) pinch = 0;
    if (!os->win9x && place == PADSET_SMBUS && os->major < 5) pinch = 0;
    if (!os->win9x && place == PADSET_PS2 && os->major == 5 && os->minor == 0) pinch = 0;
    if (!pinch) mask &= ~PADSET_BIT(PADSET_PINCH);
    return mask;
}

void padset_defaults(struct padset_values *values)
{
    unsigned i;

    for (i = 0; i < PADSET_FIELDS; ++i) values->value[i] = fields[i].standard;
    values->value[PADSET_SENSITIVITY] = POWER_ON_SENSITIVITY;
    values->value[PADSET_STICKSPEED] = POWER_ON_STICKSPEED;
}

#define HALF 90         /* positions on each side of a pad speed's 100 percent:
                           steps of 1 below it and of 10 above */

static int pad_speed(unsigned field)
{
    return field == PADSET_SPEED || field == PADSET_SCROLLSPEED;
}

int padmodel_steps(unsigned field)
{
    return pad_speed(field) ? 2 * HALF : (int)fields[field].high;
}

unsigned long padmodel_at(unsigned field, int position)
{
    if (!pad_speed(field)) return (unsigned long)position;
    if (position <= HALF) return 10 + (unsigned long)position;
    return 100 + 10UL * (unsigned long)(position - HALF);
}

int padmodel_position(unsigned field, unsigned long value)
{
    if (!pad_speed(field)) return (int)value;
    if (value <= 100) return (int)(value - 10);
    return HALF + (int)((value - 100 + 5) / 10);
}

static int separator(char c)
{
    return c == ' ' || c == '\t' || c == ',';
}

/* A word as src/dos/core/hostopt.c reads it: a leading / or -, any case, and
 * a value after a colon. */
static int is_no_scroll(const char *word, unsigned length)
{
    const char *name = NO_SCROLL;

    if (length && (*word == '/' || *word == '-')) {
        ++word;
        --length;
    }
    for (; *name; ++name, ++word, --length) {
        char c;
        if (!length) return 0;
        c = *word;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (c != *name) return 0;
    }
    return !length || *word == ':';
}

/* Removes the switch and the separators after it; everything else stays as
 * it was written. Returns the number of switches found. */
unsigned padmodel_drop_no_scroll(char *text)
{
    char *in = text, *out = text, *start;
    unsigned found = 0;

    while (*in) {
        if (separator(*in)) {
            *out++ = *in++;
            continue;
        }
        start = in;
        while (*in && !separator(*in)) ++in;
        if (is_no_scroll(start, (unsigned)(in - start))) {
            ++found;
            while (separator(*in)) ++in;
            if (!*in)
                while (out > text && separator(out[-1])) --out;
        } else {
            while (start < in) *out++ = *start++;
        }
    }
    *out = 0;
    return found;
}
