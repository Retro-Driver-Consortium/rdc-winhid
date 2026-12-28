/* SPDX-License-Identifier: GPL-2.0-or-later */
/* tgroup.c - see tgroup.h. */
#include "tgroup.h"

static int hex(tw_u16 c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int tg_parent_of(const tw_u16 *id, unsigned max, struct tg_parent *parent)
{
    unsigned at, digits = 0, field = 0, end = 0;
    tw_u16 function = 0;

    parent->text[0] = 0;
    parent->function = 0;
    for (at = 0; ; at++) {
        int v;
        if (at >= max) return 0;
        if (id[at] == '&' || !id[at]) {
            if (!digits || (field < 3 && digits > 8)) return 0;
            if (!id[at]) break;
            if (++field > 3) return 0;
            if (field == 3) end = at;
            digits = 0;
        } else {
            v = hex(id[at]);
            if (v < 0) return 0;
            digits++;
            if (field == 3) function = (tw_u16)(function << 4 | v);
        }
        if (field < 3) {
            if (at + 1 >= TG_PARENT_MAX) return 0;
            parent->text[at] = (char)(id[at] == '&' ? '&' : "0123456789ABCDEF"[hex(id[at])]);
        }
    }
    if (field != 3 || digits != 4) {
        parent->text[0] = 0;
        return 0;
    }
    parent->text[end] = 0;
    parent->function = function;
    return 1;
}

static int same_text(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int related(const struct tg_member *a, const struct tg_member *b)
{
    return same_text(a->tag, b->tag) && same_text(a->parent.text, b->parent.text);
}

/* Pair the members related to m, or part them. A member in the middle of a gesture keeps the
 * ownership until its own release, so that none loses the release it owes. A pair has one owner,
 * so two members that both own are paired when one of them releases. */
static int pair(struct tg_member *list, const struct tg_member *m)
{
    struct tg_member *p, *pen = NULL, *touch = NULL;
    unsigned pens = 0, touches = 0;

    for (p = list; p; p = p->next) {
        if (!related(p, m)) continue;
        p->partner = NULL;
        if (p->kind == TG_PEN) {
            pen = p;
            pens++;
        } else {
            touch = p;
            touches++;
        }
    }
    if (!pens || !touches) return TG_ALONE;
    if (pens > 1 || touches > 1 || pen->parent.function == touch->parent.function) return TG_MANY;
    if (pen->owns && touch->owns) return TG_WAITS;
    pen->partner = touch;
    touch->partner = pen;
    return TG_FORMED;
}

int tg_join(struct tg_member **list, struct tg_member *m)
{
    if (!m->joined) {
        m->joined = 1;
        m->owns = 0;
        m->next = *list;
        *list = m;
    }
    return pair(*list, m);
}

void tg_leave(struct tg_member **list, struct tg_member *m)
{
    struct tg_member **p;

    if (!m->joined) return;
    for (p = list; *p != m; p = &(*p)->next) {}
    *p = m->next;
    m->next = m->partner = NULL;
    m->joined = m->owns = 0;
    pair(*list, m);
}

int tg_frame(struct tg_member *m, int active)
{
    if (m->owns) return 1;
    if (m->partner && (m->partner->owns || !active)) return 0;
    if (active) m->owns = 1;
    return 1;
}

int tg_release(struct tg_member *list, struct tg_member *m)
{
    if (!m->owns) return TG_ALONE;
    m->owns = 0;
    if (!m->joined || m->partner) return TG_ALONE;
    return pair(list, m) == TG_FORMED ? TG_FORMED : TG_ALONE;
}
