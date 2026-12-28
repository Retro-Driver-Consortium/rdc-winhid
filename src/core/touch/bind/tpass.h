/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tpass.h - the pass-through collections of a touch function in translate mode (record 0030,
 * section 6.1): which top-level collections pass, their reconstruction behind the generated
 * collections with renumbered report ids, the parse-back check, the device's report lengths,
 * and the queue of their input reports.
 *
 * No allocation, no locking and no C library. The caller serializes the queue.
 */
#ifndef RDC_TPASS_H
#define RDC_TPASS_H

#include "../core/twcore.h"

#define TP_INPUT    0
#define TP_OUTPUT   1
#define TP_FEATURE  2
#define TP_TYPES    3

/* The presented ids of pass-through reports; the generated collections use the others. */
#define TP_ID_FIRST 0x04
#define TP_ID_LAST  0xEF

/* Results of tp_build and tp_check. */
#define TP_OK         0
#define TP_NONE       1     /* the device has no pass-through collection */
#define TP_UNNUMBERED 2     /* a report without a report id */
#define TP_SHARED_ID  3     /* a pass-through report id is also another collection's */
#define TP_PUSH_POP   4     /* a Push or a Pop reaches across a pass-through collection's edge */
#define TP_ITEM       5     /* a malformed item, or one whose meaning is ambiguous */
#define TP_IDS        6     /* more report ids than TP_ID_FIRST to TP_ID_LAST, or more input
                               reports than the queue keeps one of each of */
#define TP_ROOM       7     /* the presented descriptor is longer than the caller's limit */
#define TP_MISMATCH   8     /* the presented descriptor does not parse back equal */
#define TP_RESULTS    9

struct tp_in {
    const tw_u8 *rd;            /* the device's report descriptor */
    tw_u32 rdlen;
    const tw_u8 *base;          /* the generated collections, presented first */
    tw_u32 baselen;
    const tw_u8 *vendor;        /* presented last; vendorlen 0 for none */
    tw_u32 vendorlen;
    int mode;                   /* the device has a Device Mode feature: a Mouse is the engine's */
};

#define TP_QLEN 32
#define TP_RELS 32

/* A relative field of an input report, whose value is lost when its report is dropped. */
struct tp_rel {
    tw_u8 id, size;             /* the presented id, and the bits */
    tw_u16 off;                 /* bit offset after the id */
    tw_s32 lo;                  /* the logical range, with 0 in it; lo 0: an unsigned field */
    tw_u32 hi;
};

struct tp_map {
    tw_u32 len;                 /* bytes of the whole presented descriptor */
    tw_u16 collections, ids;
    tw_u8 up[256];              /* device id to presented id, 0 for none */
    tw_u8 down[256];            /* presented id to device id, 0 for none */
    tw_u16 bytes[TP_TYPES][256]; /* by presented id: report bytes with the id, 0 for none */
    tw_u8 release[256];         /* by presented id: a held input is ended by an all-zero report */
    struct tp_rel rel[TP_RELS];
    unsigned rels;
    tw_u8 unsummed[256];        /* by presented id: it has relative fields rel does not hold */
};

#define TP_GLOBALS 10
#define TP_STACK   4

struct tp_state {
    struct {
        tw_u32 raw;             /* the item's data, zero extended */
        tw_u8 size, set;
    } g[TP_GLOBALS];            /* by global item tag */
    tw_u8 inherited;            /* the report id was set before the collection */
};

struct tp_walk {
    const tw_u8 *p, *end;
    struct tp_state s, stack[TP_STACK];
    int sp;
    unsigned depth, coll;       /* coll counts the top-level collections, the first is 1 */
    unsigned usages;            /* usages before the next main item, a range counts as one */
    int ranged;                 /* a usage range or a delimiter was among them */
    tw_u32 usage, usage_page;   /* the first usage, and the page in effect at it */
    tw_u8 usage_size;
    tw_u16 bits[TP_TYPES][256];
};

/* Scratch of one tp_build: some 5 KB, so not for a kernel stack. */
struct tp_work {
    struct tp_walk a, b;
    tw_u8 role[256];            /* by top-level collection */
    tw_u8 owner[TP_TYPES][256]; /* by device id: the first top-level collection using it */
    tw_u8 served[256];          /* by device id: a served collection uses it for some type */
    tw_u8 zero_key[256];        /* by device id: an all-zero input report names a control */
};

/* Write the presented descriptor and its map. With out NULL only the map is made, whose len
 * the caller allocates for a second call; the parse-back check runs in that second call. Any
 * result but TP_OK leaves the map empty, and what out holds is not to be used. */
int tp_build(const struct tp_in *in, tw_u8 *out, tw_u32 cap, struct tp_map *map,
             struct tp_work *w);

/* The parse-back check, over the roles the last tp_build left in w. */
int tp_check(const struct tp_in *in, const tw_u8 *out, tw_u32 len, const struct tp_map *map,
             struct tp_work *w);

/* A fixed line for the log. */
const char *tp_reason(int result);

/* The presented id of the device's report, 0 when that id and type do not pass through. */
tw_u8 tp_presented(const struct tp_map *map, int type, tw_u8 device_id);

/* The device's reports, one more that finds them full, and a reset's own reports. */
#define TP_SLOTS (2 * TP_QLEN + 1)

struct tp_queue {
    tw_u8 *data;                /* TP_SLOTS times stride bytes, the caller's */
    tw_u32 stride;
    tw_u16 len[TP_SLOTS];       /* by slot */
    tw_u8 order[TP_SLOTS];      /* the slots, oldest first, then the free ones */
    unsigned count, holding;    /* holding: the ids in held */
    unsigned kept;              /* a reset's own reports, first in order and never dropped */
    tw_u8 held[256];            /* by presented id, only those of tp_map.release: the last
                                   delivered report was not zero */
};

/* The longest pass-through input report, the stride of the queue; 0 when there is none. */
tw_u32 tp_stride(const struct tp_map *map);
void tp_queue_init(struct tp_queue *q, tw_u8 *data, tw_u32 stride);
/* Queue the device's input report under its presented id. A full queue makes room by the first of
 * these that some id allows, so the last state of each id is always kept:
 *   two reports that differ in relative fields alone become one with the sums;
 *   a report without relative fields gives way to a later one of its id;
 *   a report's relative fields are added to a later one of its id with other buttons;
 *   the same, with a sum held to the logical range and what is past it lost;
 *   a report whose relative fields the map does not hold gives way to a later one of its id.
 * Returns 1 when it made room, 0 when it had it, -1 for a report that does not pass through. */
int tp_queue_put(struct tp_queue *q, const struct tp_map *map, const tw_u8 *report, tw_u32 len);
/* The oldest report, NULL when there is none; tp_queue_pop once it is delivered. */
const tw_u8 *tp_queue_peek(const struct tp_queue *q, tw_u32 *len);
/* The bytes tp_queue_peek gave stay as they are until the next tp_queue_put or tp_queue_reset. */
void tp_queue_pop(struct tp_queue *q, const struct tp_map *map);
/* Drop what waits, then queue an all-zero report for each held id: the queue has room for all. */
void tp_queue_reset(struct tp_queue *q, const struct tp_map *map);

#endif
