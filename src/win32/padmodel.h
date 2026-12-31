/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The touch pad and pointing stick settings themselves: names, ranges,
 * defaults, which device and system has each, and what a change means. No
 * system headers, so that another program can use them. */
#ifndef CF_PADMODEL_H
#define CF_PADMODEL_H

/* One set of values per storage place. */
enum padset_place {
    PADSET_PS2, PADSET_SMBUS, PADSET_I2C, PADSET_USB, PADSET_RDCHID, PADSET_PLACES
};

enum padset_field {
    PADSET_TAP, PADSET_TAPDRAG, PADSET_DRAGLOCK, PADSET_SWIPE, PADSET_PINCH, PADSET_ACCEL,
    PADSET_SCROLL, PADSET_EDGE, PADSET_SPEED, PADSET_SCROLLSPEED,
    PADSET_MIDDLE, PADSET_SENSITIVITY, PADSET_STICKSPEED, PADSET_TWORIGHT, PADSET_CORNERRIGHT,
    PADSET_FIELDS
};
#define PADSET_BIT(field) (1U << (field))
#define PADSET_PAD_FIELDS \
    (PADSET_BIT(PADSET_TAP) | PADSET_BIT(PADSET_TAPDRAG) | PADSET_BIT(PADSET_DRAGLOCK) | \
     PADSET_BIT(PADSET_SWIPE) | PADSET_BIT(PADSET_PINCH) | PADSET_BIT(PADSET_ACCEL) | \
     PADSET_BIT(PADSET_SCROLL) | PADSET_BIT(PADSET_EDGE) | PADSET_BIT(PADSET_SPEED) | \
     PADSET_BIT(PADSET_SCROLLSPEED) | PADSET_BIT(PADSET_TWORIGHT) | \
     PADSET_BIT(PADSET_CORNERRIGHT))
#define PADSET_STICK_FIELDS \
    (PADSET_BIT(PADSET_MIDDLE) | PADSET_BIT(PADSET_SENSITIVITY) | PADSET_BIT(PADSET_STICKSPEED))

/* What RDCHID.VXD reads for its PS/2, SMBus and I2C pads and sticks on
 * Windows 95, 98 and Me: all of them. */
#define PADSET_RDCHID_FIELDS (PADSET_PAD_FIELDS | PADSET_STICK_FIELDS)

/* A stick value the driver was never given: the stick keeps its own. */
#define PADSET_UNSET 0xffffffffUL

struct padset_values {
    unsigned long value[PADSET_FIELDS];
};

struct padset_system {
    unsigned major, minor;
    int win9x;
    /* The service pack; only Windows NT 4.0's matters here. */
    unsigned pack;
};

unsigned padmodel_fields(unsigned place, int pad, int stick, const struct padset_system *);
/* A number setting's slider has the positions 0 to padmodel_steps(field). A pad
 * speed has 100 percent in the middle, 10 to 100 left of it in steps of 5 and
 * 100 to 1000 right of it in steps of 50; a stick value is the position. A
 * value between two steps gets the nearer position. */
int padmodel_steps(unsigned field);
unsigned long padmodel_at(unsigned field, int position);
int padmodel_position(unsigned field, unsigned long value);
/* What Page defaults puts on the page. */
void padset_defaults(struct padset_values *);
/* RDCHID's Options text: removes the switch that turns middle scrolling off
 * and leaves everything else as written. Returns how many it removed. */
unsigned padmodel_drop_no_scroll(char *text);
#endif
