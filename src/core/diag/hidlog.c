/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchdiag.h"

#define RING_MASK (RDCH_LOG_RING_BYTES - 1U)

void rdch_ring_init(struct rdch_log_ring *ring)
{
    ring->pos = ring->bytes = 0;
}

void rdch_ring_append(struct rdch_log_ring *ring, const char *text, rdch_u32 n)
{
    rdch_u32 i = n > RDCH_LOG_RING_BYTES ? n - RDCH_LOG_RING_BYTES : 0;
    rdch_u32 pos = (ring->pos + i) & RING_MASK;

    for (; i < n; ++i) {
        ring->text[pos] = text[i];
        pos = (pos + 1) & RING_MASK;
    }
    ring->pos = pos;
    if (n > RDCH_LOG_RING_BYTES - ring->bytes)
        ring->bytes = RDCH_LOG_RING_BYTES;
    else
        ring->bytes += n;
}

rdch_u32 rdch_ring_copy(const struct rdch_log_ring *ring, char *dst, rdch_u32 max)
{
    rdch_u32 n = max < ring->bytes ? max : ring->bytes;
    rdch_u32 start = ring->pos - n;
    rdch_u32 i;

    for (i = 0; i < n; ++i)
        dst[i] = ring->text[(start + i) & RING_MASK];
    return n;
}
