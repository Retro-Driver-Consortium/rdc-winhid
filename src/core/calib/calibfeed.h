/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALIBFEED_H
#define RDCH_CALIBFEED_H

#include "calibcap.h"
#include "../touch/core/twcore.h"

/* The frame side of capture for owners that deliver decoded frames. One per
 * struct rdch_cap, under the same delivery lock. Bits are indexed by
 * RDCH_ST_KIND_SCREEN and RDCH_ST_KIND_PEN. Zero initialized is valid. */
struct rdch_cap_feed {
    unsigned down;  /* the tool was on the screen at its last frame */
    unsigned hold;  /* no delivery until that tool has lifted */
};

/* RDCH_CAP_* sample flags of a frame (record 0013, section 5.1). broken
 * marks a frame that lost data or continuity. */
unsigned rdch_cap_frame_flags(const struct tw_frame *f, int broken);
/* Call for every finger or pen frame before it is mapped. Returns 1 when
 * the frame belongs to a capture, or to a touch that was on the screen when
 * a capture or a new fit ended, and must not be delivered. */
int rdch_cap_feed_frame(struct rdch_cap_feed *, struct rdch_cap *,
                        const struct tw_frame *f, int broken);
/* A frame begun before a capture started or ended: it is neither a sample
 * nor input, and a touch it shows is held until it lifts. Returns 1. */
int rdch_cap_feed_skip(struct rdch_cap_feed *, const struct tw_frame *f);
/* For the host's enter callback: nonzero when the tool is up. */
int rdch_cap_feed_enter(const struct rdch_cap_feed *, unsigned kind);
/* For the host's leave callback; kind 0 means all collections. */
void rdch_cap_feed_leave(struct rdch_cap_feed *, unsigned kind);

#endif
