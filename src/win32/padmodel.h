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
 * Windows 95, 98 and Me. A field not named here is not offered there. */
#define PADSET_RDCHID_FIELDS \
    ((PADSET_PAD_FIELDS | PADSET_STICK_FIELDS) & \
     ~(PADSET_BIT(PADSET_DRAGLOCK) | PADSET_BIT(PADSET_PINCH) | PADSET_BIT(PADSET_ACCEL)))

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

/* What is to be done with a stored value. */
enum padset_action { PADSET_KEEP, PADSET_WRITE, PADSET_DELETE, PADSET_REFUSE };

unsigned padmodel_fields(unsigned place, int pad, int stick, const struct padset_system *);
const char *padset_name(unsigned field);
void padset_range(unsigned field, unsigned long *low, unsigned long *high);
/* A number setting's slider has the positions 0 to padmodel_steps(field). A pad
 * speed has 100 percent in the middle, 10 to 100 left of it in steps of 5 and
 * 100 to 1000 right of it in steps of 50; a stick value is the position. A
 * value between two steps gets the nearer position. */
int padmodel_steps(unsigned field);
unsigned long padmodel_at(unsigned field, int position);
int padmodel_position(unsigned field, unsigned long value);
/* Every field at the driver's default, a stick value not set. */
void padmodel_absent(struct padset_values *);
/* What Restore defaults puts on the page. */
void padset_defaults(struct padset_values *);
/* A stored number of the right type: 1 and *value when the driver takes it. */
int padmodel_takes(unsigned field, unsigned place, unsigned long number, unsigned long *value);
enum padset_action padmodel_change(unsigned field, unsigned place, unsigned long before,
                                   unsigned long after, int defaults);
/* The stick settings the page does not show: the name and power-on value of
 * the index'th, and 0 after the last. Restore defaults writes them. */
int padmodel_hidden(unsigned index, const char **name, unsigned long *power_on);
/* RDCHID's Options text: removes the switch that turns middle scrolling off
 * and leaves everything else as written. Returns how many it removed. */
unsigned padmodel_drop_no_scroll(char *text);
#endif
