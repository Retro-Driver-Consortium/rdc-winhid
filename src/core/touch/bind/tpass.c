/* SPDX-License-Identifier: GPL-2.0-or-later */
/* tpass.c - see tpass.h. Items and tags are those of HID 1.11, section 6.2.2. */
#include "tpass.h"

#define MAIN    0
#define GLOBAL  1
#define LOCAL   2

#define M_INPUT      0x08
#define M_OUTPUT     0x09
#define M_COLLECTION 0x0A
#define M_FEATURE    0x0B
#define M_END        0x0C

#define G_PAGE  0
#define G_LMIN  1
#define G_LMAX  2
#define G_PMIN  3
#define G_PMAX  4
#define G_UEXP  5
#define G_UNIT  6
#define G_SIZE  7
#define G_ID    8
#define G_COUNT 9
#define G_PUSH  10
#define G_POP   11

/* Roles of a top-level collection, the table of record 0030, section 6. No bit: not presented. */
#define ROLE_SERVED  1
#define ROLE_PASS    2
#define ROLE_RELEASE 4          /* its reports are held keys */
#define ROLE_NEED_ID 8          /* it has a report under the id set before it */

struct item {
    const tw_u8 *at;
    tw_u32 raw, whole;          /* whole: the item's bytes with its prefix */
    tw_u8 type, tag, size;
    tw_u8 is_long, opens;       /* opens: the Collection item of a top-level collection */
    int data;                   /* TP_INPUT, TP_OUTPUT or TP_FEATURE, else -1 */
    tw_u32 off;                 /* of a data item: its first bit in the report */
};

static void clear(void *p, tw_u32 n)
{
    tw_u8 *b = (tw_u8 *)p;
    while (n--) *b++ = 0;
}

static void walk_start(struct tp_walk *w, const tw_u8 *p, tw_u32 len)
{
    clear(w, sizeof(*w));
    w->p = p;
    w->end = p + len;
}

static int page_of(const struct tp_walk *w, tw_u32 *page)
{
    *page = w->s.g[G_PAGE].raw;
    return *page != 0 && *page <= 0xFFFFUL;
}

/* The usage before the Collection item walked last; 0 for none. */
static tw_u32 opening_usage(const struct tp_walk *w)
{
    if (!w->usages) return 0;
    return w->usage_size == 4 ? w->usage : (w->usage_page << 16) | w->usage;
}

/* One usage, whose page is the same when it is read at the item and at the Collection. */
static int opening_clear(const struct tp_walk *w)
{
    tw_u32 page;
    if (w->usages != 1 || w->ranged) return 0;
    return w->usage_size == 4 || (page_of(w, &page) && page == w->usage_page);
}

static void main_done(struct tp_walk *w)
{
    w->usages = 0;
    w->ranged = 0;
}

/* The next item, with its effect on the state: 1, 0 at the end, or minus a result. The usages
 * before a main item stay readable until the next call. */
static int walk(struct tp_walk *w, struct item *it, int *after_main)
{
    tw_u8 b;
    tw_u32 i, left = (tw_u32)(w->end - w->p);

    if (*after_main) main_done(w);
    *after_main = 0;
    if (!left) return 0;
    it->at = w->p;
    b = *w->p;
    it->is_long = b == 0xFE;
    it->opens = 0;
    it->data = -1;
    it->raw = it->off = 0;
    if (it->is_long) {
        if (left < 3 || (tw_u32)w->p[1] + 3 > left) return -TP_ITEM;
        it->whole = (tw_u32)w->p[1] + 3;
        it->type = 3;
        it->tag = 15;
        it->size = 0;
        w->p += it->whole;
        return 1;
    }
    it->size = (tw_u8)((b & 3) == 3 ? 4 : b & 3);
    it->type = (tw_u8)((b >> 2) & 3);
    it->tag = (tw_u8)(b >> 4);
    it->whole = 1UL + it->size;
    if (it->whole > left) return -TP_ITEM;
    for (i = 0; i < it->size; i++) it->raw |= (tw_u32)w->p[1 + i] << (8 * i);
    w->p += it->whole;

    if (it->type == GLOBAL) {
        if (it->tag < TP_GLOBALS) {
            if (it->tag == G_ID) {
                if (!it->raw || it->raw > 255) return -TP_ITEM;
                w->s.inherited = 0;
            }
            w->s.g[it->tag].raw = it->raw;
            w->s.g[it->tag].size = it->size;
            w->s.g[it->tag].set = 1;
        } else if (it->tag == G_PUSH) {
            if (w->sp == TP_STACK) return -TP_ITEM;
            w->stack[w->sp++] = w->s;
        } else if (it->tag == G_POP) {
            if (!w->sp) return -TP_ITEM;
            w->s = w->stack[--w->sp];
        }
        return 1;
    }
    if (it->type == LOCAL) {
        if (it->tag <= 1) {
            if (!w->usages) {
                w->usage = it->raw;
                w->usage_size = it->size;
                w->usage_page = w->s.g[G_PAGE].raw;
            }
            w->usages++;
        }
        if (it->tag == 1 || it->tag == 2 || it->tag == 10) w->ranged = 1;
        return 1;
    }
    if (it->type != MAIN) return 1;
    *after_main = 1;
    if (it->tag == M_COLLECTION) {
        if (!w->depth++) {
            if (w->coll == 255) return -TP_ITEM;
            w->coll++;
            w->s.inherited = 1;
            it->opens = 1;
        }
    } else if (it->tag == M_END) {
        if (!w->depth) return -TP_ITEM;
        w->depth--;
    } else if (it->tag == M_INPUT || it->tag == M_OUTPUT || it->tag == M_FEATURE) {
        tw_u32 size = w->s.g[G_SIZE].raw, count = w->s.g[G_COUNT].raw;
        tw_u16 *bits;
        if (!w->depth) return -TP_ITEM;
        it->data = it->tag == M_INPUT ? TP_INPUT : it->tag == M_OUTPUT ? TP_OUTPUT : TP_FEATURE;
        bits = &w->bits[it->data][w->s.g[G_ID].raw];
        it->off = *bits;
        /* Checked before multiplying. */
        if (size && count) {
            if (size > (0xFFFFUL - *bits) / count) return -TP_ITEM;
            *bits = (tw_u16)(*bits + size * count);
        }
    }
    return 1;
}

static tw_u8 role_of(tw_u32 usage, tw_u32 type, int mode)
{
    if (type != 1) return 0;                    /* not an application collection */
    switch (usage) {
    case 0x000D0001UL:                          /* Digitizer */
    case 0x000D0002UL:                          /* Pen */
    case 0x000D0004UL:                          /* Touch Screen */
    case 0x000D0005UL:                          /* Touch Pad */
    case 0x00010001UL:                          /* Pointer: the engine's mouse path */
        return ROLE_SERVED;
    case 0x00010002UL:                          /* Mouse */
        return mode ? ROLE_SERVED : ROLE_PASS;
    case 0x00010006UL:                          /* Keyboard */
    case 0x00010080UL:                          /* System Control */
    case 0x000C0001UL:                          /* Consumer Control */
        return ROLE_PASS | ROLE_RELEASE;
    }
    return 0;                                   /* vendor collections among them */
}

/* The roles, the owner of each report id, and what makes the layout unsupported. */
static int admit(const struct tp_in *in, struct tp_work *w)
{
    struct tp_walk *a = &w->a;
    struct item it;
    int st, after = 0, base = 0, pass = 0, numberless = 0, shared = 0, t;
    unsigned id;

    clear(w->role, sizeof(w->role));
    clear(w->owner, sizeof(w->owner));
    clear(w->served, sizeof(w->served));
    clear(w->zero_key, sizeof(w->zero_key));
    walk_start(a, in->rd, in->rdlen);
    while ((st = walk(a, &it, &after)) > 0) {
        tw_u8 *role = &w->role[a->coll];
        if (it.opens) {
            *role = role_of(opening_usage(a), it.raw, in->mode);
            base = a->sp;
            if (*role & ROLE_PASS) {
                if (!opening_clear(a)) return TP_ITEM;
                pass = 1;
            }
            continue;
        }
        if (it.data >= 0) {
            tw_u8 *owner;
            id = (unsigned)a->s.g[G_ID].raw;
            if (!id) numberless = 1;
            owner = &w->owner[it.data][id];
            if (!*owner) *owner = (tw_u8)a->coll;
            else if (*owner != a->coll && ((*role | w->role[*owner]) & ROLE_PASS)) shared = 1;
            if (*role & ROLE_SERVED) w->served[id] = 1;
            if (a->s.inherited) *role |= ROLE_NEED_ID;
            if (it.data == TP_INPUT && !(it.raw & 3) && !a->s.g[G_LMIN].raw &&
                a->usages && (a->usage & 0xFFFFUL))
                w->zero_key[id] = 1;
        }
        /* The End Collection of a pass-through collection is still its own item. */
        if (!(*role & ROLE_PASS) || (!a->depth && !(it.type == MAIN && it.tag == M_END))) continue;
        if (it.type == 3 || (it.type == GLOBAL && it.tag > G_POP) ||
            (it.type == MAIN && it.data < 0 && it.tag != M_COLLECTION && it.tag != M_END))
            return TP_ITEM;
        if (it.type == GLOBAL && it.tag == G_POP && a->sp < base) return TP_PUSH_POP;
        if (!a->depth && a->sp != base) return TP_PUSH_POP;
    }
    if (st < 0) return -st;
    if (a->depth) return TP_ITEM;
    if (!pass) return TP_NONE;
    if (numberless) return TP_UNNUMBERED;
    for (t = 0; t < TP_TYPES; t++)
        for (id = 0; id < 256; id++)
            if ((w->role[w->owner[t][id]] & ROLE_PASS) && w->served[id]) shared = 1;
    if (shared) return TP_SHARED_ID;
    return TP_OK;
}

struct sink {
    tw_u8 *out;
    tw_u32 len, cap;
};

/* Past the limit only the length grows, and never wraps: a descriptor is at most 64 KB. */
static void put(struct sink *s, tw_u8 b)
{
    if (s->out && s->len < s->cap) s->out[s->len] = b;
    s->len++;
}

static void put_bytes(struct sink *s, const tw_u8 *p, tw_u32 n)
{
    while (n--) put(s, *p++);
}

static void put_item(struct sink *s, unsigned prefix, tw_u32 raw, unsigned size)
{
    put(s, (tw_u8)(prefix | (size == 4 ? 3 : size)));
    while (size--) {
        put(s, (tw_u8)raw);
        raw >>= 8;
    }
}

static int put_id(struct sink *s, struct tp_map *map, tw_u32 id)
{
    if (!map->up[id]) {
        unsigned next = TP_ID_FIRST + map->ids;
        if (next > TP_ID_LAST) return TP_IDS;
        map->up[id] = (tw_u8)next;
        map->down[next] = (tw_u8)id;
        map->ids++;
    }
    put_item(s, G_ID << 4 | GLOBAL << 2, map->up[id], 1);
    return TP_OK;
}

/* The state in effect at the collection's start. A generated collection may have left any
 * other value, so what the device never set is written as its default, 0; a Usage Page, Report
 * Size or Report Count of 0 is no valid item and is left to the parse-back check. */
static int put_state(struct sink *s, struct tp_map *map, const struct tp_state *st, int need_id)
{
    int tag;
    for (tag = 0; tag < TP_GLOBALS; tag++) {
        if (tag == G_ID) continue;
        if (st->g[tag].set)
            put_item(s, (unsigned)tag << 4 | GLOBAL << 2, st->g[tag].raw, st->g[tag].size);
        else if (tag != G_PAGE && tag != G_SIZE && tag != G_COUNT)
            put_item(s, (unsigned)tag << 4 | GLOBAL << 2, 0, 1);
    }
    return need_id ? put_id(s, map, st->g[G_ID].raw) : TP_OK;
}

static tw_s32 as_signed(tw_u32 v, unsigned bits);

static tw_s32 logical(const struct tp_state *s, int tag)
{
    return s->g[tag].size ? as_signed(s->g[tag].raw, 8U * s->g[tag].size) : 0;
}

/* Note the relative fields of an input item, or that the id has some there is no room for. */
static void note_relative(struct tp_map *map, const struct tp_walk *w, const struct item *it)
{
    tw_u32 size = w->s.g[G_SIZE].raw, count = w->s.g[G_COUNT].raw, i;
    tw_u32 top;
    tw_s32 lo = logical(&w->s, G_LMIN), hi = logical(&w->s, G_LMAX);

    /* Data, Variable, Relative. */
    if (it->data != TP_INPUT || (it->raw & 7) != 6 || !size || !count) return;
    if (size > 32 || count > TP_RELS - map->rels) {
        map->unsummed[map->up[w->s.g[G_ID].raw]] = 1;
        return;
    }
    if (lo >= 0 && w->s.g[G_LMAX].raw) {
        /* An unsigned field, whose maximum may be written with its top bit set: 0 to FFh. */
        top = 0xFFFFFFFFUL >> (32 - size);
        if (top > w->s.g[G_LMAX].raw) top = w->s.g[G_LMAX].raw;
        lo = 0;
    } else {
        top = 0x7FFFFFFFUL >> (32 - size);
        if (lo >= 0 || lo < -(tw_s32)top - 1) lo = -(tw_s32)top - 1;
        if (hi > 0 && (tw_u32)hi < top) top = (tw_u32)hi;
    }
    for (i = 0; i < count; i++) {
        struct tp_rel *r = &map->rel[map->rels++];
        r->id = map->up[w->s.g[G_ID].raw];
        r->size = (tw_u8)size;
        r->off = (tw_u16)(it->off + i * size);
        r->lo = lo;
        r->hi = top;
    }
}

static int emit(const struct tp_in *in, struct sink *s, struct tp_map *map, struct tp_work *w)
{
    static const tw_u8 neutral[] = { 0x35, 0, 0x45, 0, 0x55, 0, 0x65, 0 };
    struct tp_walk *a = &w->a;
    struct item it;
    int after = 0, st;

    put_bytes(s, in->base, in->baselen);
    walk_start(a, in->rd, in->rdlen);
    while ((st = walk(a, &it, &after)) > 0) {
        tw_u8 role = w->role[a->coll];
        if (!(role & ROLE_PASS)) continue;
        if (it.opens) {
            map->collections++;
            st = put_state(s, map, &a->s, role & ROLE_NEED_ID);
            if (st) return st;
            put_item(s, 0x08, opening_usage(a), 4);
            put_bytes(s, it.at, it.whole);
        } else if (a->depth || (it.type == MAIN && it.tag == M_END)) {
            if (it.type == GLOBAL && it.tag == G_ID) {
                st = put_id(s, map, it.raw);
                if (st) return st;
            } else {
                put_bytes(s, it.at, it.whole);
                note_relative(map, a, &it);
            }
        }
    }
    if (st < 0) return -st;
    if (in->vendorlen) {
        /* The vendor collection sets no physical range and no unit of its own. */
        put_bytes(s, neutral, sizeof(neutral));
        put_bytes(s, in->vendor, in->vendorlen);
    }
    return TP_OK;
}

static int lengths(struct tp_map *map, const struct tp_work *w)
{
    int t;
    unsigned id, inputs = 0;
    for (id = 1; id < 256; id++) {
        tw_u8 up = map->up[id];
        if (!up) continue;
        for (t = 0; t < TP_TYPES; t++) {
            tw_u16 bits = w->a.bits[t][id];
            if (bits && (w->role[w->owner[t][id]] & ROLE_PASS))
                map->bytes[t][up] = (tw_u16)((bits + 7UL) / 8 + 1);
        }
        if (map->bytes[TP_INPUT][up] && !w->zero_key[id] &&
            (w->role[w->owner[TP_INPUT][id]] & ROLE_RELEASE))
            map->release[up] = 1;
        if (map->bytes[TP_INPUT][up]) inputs++;
    }
    return inputs > TP_QLEN ? TP_IDS : TP_OK;
}

int tp_build(const struct tp_in *in, tw_u8 *out, tw_u32 cap, struct tp_map *map,
             struct tp_work *w)
{
    struct sink s;
    int st;

    clear(map, sizeof(*map));
    s.out = out;
    s.len = 0;
    s.cap = cap;
    st = admit(in, w);
    if (st == TP_OK) st = emit(in, &s, map, w);
    if (st == TP_OK && s.len > cap) st = TP_ROOM;
    if (st == TP_OK) {
        map->len = s.len;
        st = lengths(map, w);
        if (st == TP_OK && out) st = tp_check(in, out, s.len, map, w);
    }
    if (st != TP_OK) clear(map, sizeof(*map));
    return st;
}

/* The value as HID reads it: sign extended from the item's size. */
static int same_value(const struct tp_state *a, const struct tp_state *b, int tag)
{
    tw_u32 x = a->g[tag].raw, y = b->g[tag].raw;
    if (x != y) return 0;
    if (a->g[tag].size == 1 && (x & 0x80)) x |= 0xFFFFFF00UL;
    if (a->g[tag].size == 2 && (x & 0x8000UL)) x |= 0xFFFF0000UL;
    if (b->g[tag].size == 1 && (y & 0x80)) y |= 0xFFFFFF00UL;
    if (b->g[tag].size == 2 && (y & 0x8000UL)) y |= 0xFFFF0000UL;
    return x == y;
}

/* The next item that is not a global one. */
static int step(struct tp_walk *w, struct item *it, int *after)
{
    int st;
    while ((st = walk(w, it, after)) > 0)
        if (it->type != GLOBAL) break;
    return st;
}

/* The walk's next Collection item of a top-level collection with nothing but global items and
 * the usage before it. */
static int to_opening(struct tp_walk *w, struct item *it, int *after)
{
    int st;
    while ((st = step(w, it, after)) > 0) {
        if (it->opens) return 1;
        if (it->type != LOCAL) return 0;
    }
    return 0;
}

/* One item of each side, neither a global one: the same item, under the same state. */
static int same_item(const struct tp_walk *a, const struct item *x, const struct tp_walk *b,
                     const struct item *y, const struct tp_map *map)
{
    tw_u32 id;
    int tag;
    if (x->type != y->type || x->tag != y->tag || x->raw != y->raw || x->size != y->size ||
        a->depth != b->depth)
        return 0;
    if (x->type == LOCAL && x->tag <= 2 && x->size != 4)
        return a->s.g[G_PAGE].raw == b->s.g[G_PAGE].raw;
    if (x->data < 0) return 1;
    for (tag = 0; tag < TP_GLOBALS; tag++)
        if (tag != G_ID && !same_value(&a->s, &b->s, tag)) return 0;
    id = a->s.g[G_ID].raw;
    if (map) id = map->up[id];
    if (!id || id != b->s.g[G_ID].raw) return 0;
    return x->off == y->off;
}

/* The rest of a on b, item by item, both to their ends. */
static int same_rest(struct tp_walk *a, struct tp_walk *b, int *after_a, int *after_b)
{
    struct item x, y;
    int sa, sb;
    for (;;) {
        sa = step(a, &x, after_a);
        sb = step(b, &y, after_b);
        if (sa < 0 || sb < 0 || sa != sb) return 0;
        if (!sa) return !a->depth && !b->depth && !a->sp && !b->sp;
        if (!same_item(a, &x, b, &y, NULL)) return 0;
    }
}

int tp_check(const struct tp_in *in, const tw_u8 *out, tw_u32 len, const struct tp_map *map,
             struct tp_work *w)
{
    struct tp_walk *a = &w->a, *b = &w->b;
    struct item x, y;
    int after_a = 0, after_b = 0, st, sp;

    if (len < in->baselen + in->vendorlen) return TP_MISMATCH;
    /* The generated collections. */
    walk_start(a, in->base, in->baselen);
    walk_start(b, out, in->baselen);
    if (!same_rest(a, b, &after_a, &after_b)) return TP_MISMATCH;

    /* Each pass-through collection, against the device's. */
    walk_start(a, in->rd, in->rdlen);
    after_a = 0;
    b->end = out + len - in->vendorlen;
    while ((st = walk(a, &x, &after_a)) > 0) {
        if (!x.opens || !(w->role[a->coll] & ROLE_PASS)) continue;
        if (!to_opening(b, &y, &after_b)) return TP_MISMATCH;
        if (!opening_clear(b) || opening_usage(a) != opening_usage(b) || x.raw != y.raw)
            return TP_MISMATCH;
        sp = b->sp;
        while (a->depth) {
            if (step(a, &x, &after_a) <= 0 || step(b, &y, &after_b) <= 0 ||
                !same_item(a, &x, b, &y, map))
                return TP_MISMATCH;
        }
        if (b->sp != sp) return TP_MISMATCH;
    }
    if (st < 0 || step(b, &y, &after_b)) return TP_MISMATCH;

    /* The vendor collection, against the one that follows the generated collections alone. */
    walk_start(a, in->base, in->baselen);
    after_a = 0;
    while ((st = walk(a, &x, &after_a)) > 0) ;
    if (st < 0) return TP_MISMATCH;
    a->p = in->vendor;
    a->end = in->vendorlen ? in->vendor + in->vendorlen : in->vendor;
    b->end = out + len;
    return same_rest(a, b, &after_a, &after_b) ? TP_OK : TP_MISMATCH;
}

const char *tp_reason(int result)
{
    static const char *const text[TP_RESULTS] = {
        "other collections of the device are presented",
        "the device has no other collections",
        "other collections left out: reports without an ID",
        "other collections left out: a report ID is shared",
        "other collections left out: Push or Pop crosses a collection",
        "other collections left out: an item is not understood",
        "other collections left out: too many report IDs",
        "other collections left out: the descriptor is too long",
        "other collections left out: the copy does not match"
    };
    return result >= 0 && result < TP_RESULTS ? text[result] : text[TP_MISMATCH];
}

tw_u8 tp_presented(const struct tp_map *map, int type, tw_u8 device_id)
{
    tw_u8 up = map->up[device_id];
    return (tw_u8)(up && map->bytes[type][up] ? up : 0);
}

/* ---------------------------------------------------------------- the input queue */

tw_u32 tp_stride(const struct tp_map *map)
{
    tw_u32 longest = 0;
    unsigned id;
    for (id = 0; id < 256; id++)
        if (map->bytes[TP_INPUT][id] > longest) longest = map->bytes[TP_INPUT][id];
    return longest;
}

void tp_queue_init(struct tp_queue *q, tw_u8 *data, tw_u32 stride)
{
    unsigned i;
    clear(q, sizeof(*q));
    q->data = data;
    q->stride = stride;
    for (i = 0; i < TP_SLOTS; i++) q->order[i] = (tw_u8)i;
}

static tw_u8 id_at(const struct tp_queue *q, unsigned place)
{
    return q->data[q->order[place] * q->stride];
}

/* Take the entry at a place out; its slot becomes the first free one. */
static void take(struct tp_queue *q, unsigned place)
{
    tw_u8 slot = q->order[place];
    if (place < q->kept) q->kept--;
    q->count--;
    for (; place < q->count; place++) q->order[place] = q->order[place + 1];
    q->order[q->count] = slot;
}

/* The value of the low bits of v, two's complement. */
static tw_s32 as_signed(tw_u32 v, unsigned bits)
{
    tw_u32 mask = 0xFFFFFFFFUL >> (32 - bits);
    if (!(v >> (bits - 1) & 1)) return (tw_s32)v;
    return -(tw_s32)(mask - v) - 1;
}

/* The bits of a field. */
static tw_u32 field(const tw_u8 *data, const struct tp_rel *r)
{
    tw_u32 v = 0, i, bit;
    for (i = 0; i < r->size; i++) {
        bit = (tw_u32)r->off + i;
        v |= (tw_u32)(data[bit >> 3] >> (bit & 7) & 1) << i;
    }
    return v;
}

static void set_field(tw_u8 *data, const struct tp_rel *r, tw_u32 v)
{
    tw_u32 i, bit;
    for (i = 0; i < r->size; i++) {
        bit = (tw_u32)r->off + i;
        data[bit >> 3] = (tw_u8)((data[bit >> 3] & ~(1 << (bit & 7))) |
                                 (int)(v >> i & 1) << (bit & 7));
    }
}

/* The sum of two fields' bits, held to the range. *cut is set when that loses some. */
static tw_u32 sum(const struct tp_rel *r, tw_u32 a, tw_u32 b, int *cut)
{
    tw_s32 x, y, hi = (tw_s32)r->hi;
    if (!r->lo) {
        if (b <= r->hi && a <= r->hi - b) return a + b;
        *cut = 1;
        return r->hi;
    }
    x = as_signed(a, r->size);
    y = as_signed(b, r->size);
    if (y > 0 && x > hi - y) {
        *cut = 1;
        return r->hi;
    }
    if (y < 0 && x < r->lo - y) {
        *cut = 1;
        return (tw_u32)r->lo;
    }
    return (tw_u32)(x + y);
}

/* Whether two reports of one id are the same outside the relative fields. */
static int same_state(const struct tp_map *map, tw_u8 id, const tw_u8 *a, const tw_u8 *b, tw_u32 len)
{
    tw_u32 at, bit;
    unsigned i, differ;
    for (at = 0; at < len; at++) {
        differ = (unsigned)(a[at] ^ b[at]);
        for (i = 0; differ && i < map->rels; i++) {
            const struct tp_rel *r = &map->rel[i];
            if (r->id != id) continue;
            for (bit = 0; bit < 8; bit++)
                if (at * 8 + bit >= r->off && at * 8 + bit < (tw_u32)r->off + r->size)
                    differ &= ~(1U << bit);
        }
        if (differ) return 0;
    }
    return 1;
}

#define MERGE_SAME  0           /* only relative fields differ, and the sums fit */
#define REPLACE     1           /* no relative field */
#define MERGE_FIT   2           /* the sums fit */
#define MERGE_CUT   3           /* what is past the range is lost */
#define DROP        4           /* the relative fields are not known */
#define ROOM_WAYS   5

/* Make the entry at place i, and the next one of its id at place j, one entry. */
static int join(struct tp_queue *q, const struct tp_map *map, unsigned i, unsigned j, int way)
{
    const tw_u8 *from = q->data + q->order[i] * q->stride;
    tw_u8 *to = q->data + q->order[j] * q->stride, id = from[0];
    int cut = 0, relative = 0;
    unsigned k;

    if (map->unsummed[id]) {
        if (way != DROP) return 0;
        take(q, i);
        return 1;
    }
    for (k = 0; k < map->rels; k++) {
        if (map->rel[k].id != id) continue;
        relative = 1;
        sum(&map->rel[k], field(from + 1, &map->rel[k]), field(to + 1, &map->rel[k]), &cut);
    }
    if (relative == (way == REPLACE)) return 0;
    if (cut && way != MERGE_CUT) return 0;
    if (way == MERGE_SAME && !same_state(map, id, from + 1, to + 1, q->len[q->order[i]] - 1UL))
        return 0;
    for (k = 0; k < map->rels; k++) {
        const struct tp_rel *r = &map->rel[k];
        if (r->id == id) set_field(to + 1, r, sum(r, field(from + 1, r), field(to + 1, r), &cut));
    }
    take(q, i);
    return 1;
}

/* One of the device's reports fewer. tp_build admits at most TP_QLEN input ids, so TP_QLEN + 1
 * reports have two of one id and one of the ways always finds a pair. */
static void make_room(struct tp_queue *q, const struct tp_map *map)
{
    unsigned i, j;
    int way;
    for (way = 0; way < ROOM_WAYS; way++)
        for (i = q->kept; i < q->count; i++) {
            for (j = i + 1; j < q->count && id_at(q, j) != id_at(q, i); j++) ;
            if (j < q->count && join(q, map, i, j, way)) return;
        }
}

/* A slot for a report at the end of the queue. */
static tw_u8 *reserve(struct tp_queue *q, tw_u32 len)
{
    tw_u8 slot = q->order[q->count++];
    q->len[slot] = (tw_u16)len;
    return q->data + slot * q->stride;
}

int tp_queue_put(struct tp_queue *q, const struct tp_map *map, const tw_u8 *report, tw_u32 len)
{
    tw_u8 id, *to;
    tw_u32 i;
    if (!len) return -1;
    id = tp_presented(map, TP_INPUT, report[0]);
    if (!id || len != map->bytes[TP_INPUT][id] || len > q->stride) return -1;
    to = reserve(q, len);
    to[0] = id;
    for (i = 1; i < len; i++) to[i] = report[i];
    if (q->count - q->kept <= TP_QLEN) return 0;
    make_room(q, map);
    return 1;
}

const tw_u8 *tp_queue_peek(const struct tp_queue *q, tw_u32 *len)
{
    if (!q->count) return NULL;
    *len = q->len[q->order[0]];
    return q->data + q->order[0] * q->stride;
}

void tp_queue_pop(struct tp_queue *q, const struct tp_map *map)
{
    const tw_u8 *report;
    tw_u32 len = 0, i;
    tw_u8 any = 0;
    report = tp_queue_peek(q, &len);
    if (!report) return;
    for (i = 1; i < len; i++) any |= report[i];
    if (map->release[report[0]]) {
        q->holding -= q->held[report[0]];
        q->held[report[0]] = (tw_u8)(any != 0);
        q->holding += q->held[report[0]];
    }
    take(q, 0);
}

void tp_queue_reset(struct tp_queue *q, const struct tp_map *map)
{
    unsigned id;
    q->count = 0;
    /* A held id stays marked until its all-zero report is delivered. */
    for (id = 1; id < 256; id++) {
        tw_u32 len = map->bytes[TP_INPUT][id];
        tw_u8 *to;
        if (!q->held[id]) continue;
        to = reserve(q, len);
        clear(to, len);
        to[0] = (tw_u8)id;
    }
    q->kept = q->count;
}
