/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calibfeed.h"

unsigned rdch_cap_frame_flags(const struct tw_frame *f, int broken)
{
    unsigned flags = 0, touching = f->physical_flags, i;

    for (i = 0; i < f->n; ++i)
        touching |= f->c[i].flags;
    if (touching & TW_CF_TIP)
        flags |= RDCH_CAP_DOWN;
    if (touching & TW_CF_RANGE)
        flags |= RDCH_CAP_IN_RANGE;
    if (touching & TW_CF_ERASER)
        flags |= RDCH_CAP_WRONG_TOOL;
    if (f->physical_contacts > 1 || f->n > 1)
        flags |= RDCH_CAP_MULTIPLE;
    if (broken || (touching & TW_CF_NOCONF))
        flags |= RDCH_CAP_DISCONTINUITY;
    return flags;
}

static unsigned frame_bit(const struct tw_frame *f)
{
    if (f->app == TW_APP_TOUCHSCREEN)
        return 1U << RDCH_ST_KIND_SCREEN;
    return f->app == TW_APP_PEN ? 1U << RDCH_ST_KIND_PEN : 0;
}

int rdch_cap_feed_skip(struct rdch_cap_feed *feed, const struct tw_frame *f)
{
    unsigned bit = frame_bit(f);

    if (rdch_cap_valid_lift(rdch_cap_frame_flags(f, 0))) {
        feed->down &= ~bit;
        feed->hold &= ~bit;
    } else {
        feed->down |= bit;
        feed->hold |= bit;
    }
    return 1;
}

int rdch_cap_feed_frame(struct rdch_cap_feed *feed, struct rdch_cap *cap,
                        const struct tw_frame *f, int broken)
{
    unsigned kind, bit, flags = rdch_cap_frame_flags(f, broken);
    int up = rdch_cap_valid_lift(flags);

    if (f->app == TW_APP_TOUCHSCREEN)
        kind = RDCH_ST_KIND_SCREEN;
    else if (f->app == TW_APP_PEN)
        kind = RDCH_ST_KIND_PEN;
    else
        return 0;
    bit = 1U << kind;
    if (up)
        feed->down &= ~bit;
    else
        feed->down |= bit;
    if (cap->lease.value && cap->lease.kind == kind) {
        /* A touch held from a capture boundary is no sample until it lifts. */
        if (feed->hold & bit) {
            if (!up)
                return 1;
            feed->hold &= ~bit;
        }
        /* The sample can find the lease expired. That touch is then the one
         * the capture left on the screen, and it is held by leave. */
        rdch_cap_sample(cap, (rdch_u16)(f->n ? f->c[0].x : 0),
                        (rdch_u16)(f->n ? f->c[0].y : 0), flags);
        return 1;
    }
    if (feed->hold & bit) {
        if (up)
            feed->hold &= ~bit;
        return 1;
    }
    return 0;
}

int rdch_cap_feed_enter(const struct rdch_cap_feed *feed, unsigned kind)
{
    return !(feed->down & (1U << kind));
}

void rdch_cap_feed_leave(struct rdch_cap_feed *feed, unsigned kind)
{
    unsigned bits = kind ? 1U << kind :
                    (1U << RDCH_ST_KIND_SCREEN) | (1U << RDCH_ST_KIND_PEN);

    feed->hold |= feed->down & bits;
}
