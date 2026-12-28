/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tgroup.h - the group of a pen function and a touch screen function of one composite device
 * (record 0030, section 7.2): which two members form one, and which of them has the pointer.
 *
 * No allocation, no locking and no C library. The caller holds one lock, the group lock, around
 * every call that takes a member.
 */
#ifndef RDC_TGROUP_H
#define RDC_TGROUP_H

#include "../core/twcore.h"

#define TG_PEN      1               /* a served pen collection and no touch screen */
#define TG_TOUCH    2               /* a served touch screen collection and no pen */

#define TG_PARENT_MAX 28

/* The part of a function's instance id that names its parent, in upper case. */
struct tg_parent {
    char text[TG_PARENT_MAX];
    tw_u16 function;
};

struct tg_member {
    const char *tag;                /* the profile row's pen-touch tag; NULL: never a member */
    tw_u8 kind;                     /* TG_PEN or TG_TOUCH */
    tw_u8 joined;
    tw_u8 owns;                     /* kept without a partner too, for one that joins later */
    struct tg_parent parent;
    struct tg_member *next, *partner;
};

/*
 * Read a device instance id, max characters at most with its NUL, into its parent part and its
 * function part. Returns 0 unless the id is of the form
 *
 *     level&hash&number&ffff
 *
 * in hexadecimal digits, the function of exactly 4 and the others of at most 8: the id Plug and
 * Play makes of the parent's own prefix and the function number a composite parent gives. The
 * prefix is made per parent device, so two functions with the same one have one parent. An id
 * without it (the bare function number, a port number, a serial number) names no parent.
 */
int tg_parent_of(const tw_u16 *id, unsigned max, struct tg_parent *parent);

#define TG_ALONE  0                 /* no partner yet */
#define TG_FORMED 1
#define TG_MANY   2                 /* more than one partner qualifies: each runs alone */
#define TG_WAITS  3                 /* both are in a gesture: paired at the first release */

/* Add a started member, with tag, kind and parent set. A member already there stays as it is.
 * The members of one tag and parent are paired when they are one pen and one touch. */
int tg_join(struct tg_member **list, struct tg_member *m);
/* Take a member out, with what it owns. The other runs alone from its next frame. */
void tg_leave(struct tg_member **list, struct tg_member *m);

/* At the start of a frame: active for a pen in range or a contact down. Returns 0 for a frame to
 * drop whole. An active frame takes the ownership no one has. */
int tg_frame(struct tg_member *m, int active);
/* After the member's release has reached the system. Returns TG_FORMED when that pairs it with a
 * member that was in a gesture of its own, else TG_ALONE. */
int tg_release(struct tg_member *list, struct tg_member *m);

#endif
