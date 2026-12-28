/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "monstream.h"
#include "inifmt.h"
#include "calib.h"

int mon_stream_running(const struct mon_stream *s)
{
    return s->id && s->state == RDCH_STREAM_RUNNING;
}

void mon_stream_forget(struct mon_stream *s)
{
    s->id = 0;
    s->owner = 0;
}

void mon_stream_start(struct mon_stream *s, const void *owner, rdch_u32 id, rdch_u32 now)
{
    s->owner = owner;
    s->id = id;
    s->started = now;
    s->consecutive = 0;
    s->state = RDCH_STREAM_RUNNING;
}

static void finish(struct mon_stream *s, enum rdch_stream_state state, rdch_u32 now)
{
    s->state = state;
    s->ended = now;
}

void mon_stream_tick(struct mon_stream *s, rdch_u32 now)
{
    if (!s->id) return;
    if (mon_stream_running(s) && now - s->started >= RDCH_STREAM_MS)
        finish(s, RDCH_STREAM_NO_FRAMES, s->started + RDCH_STREAM_MS);
    if (!mon_stream_running(s) && now - s->ended >= RDCH_STREAM_KEEP_MS)
        mon_stream_forget(s);
}

void mon_stream_cancel(struct mon_stream *s, rdch_u32 now)
{
    if (mon_stream_running(s)) finish(s, RDCH_STREAM_CANCELLED, now);
}

void mon_stream_port_busy(struct mon_stream *s, rdch_u32 now)
{
    if (mon_stream_running(s)) finish(s, RDCH_STREAM_PORT_BUSY, now);
}

void mon_stream_frame(struct mon_stream *s, int decoded, rdch_u32 now)
{
    mon_stream_tick(s, now);
    if (!mon_stream_running(s)) return;
    if (decoded < 0) s->consecutive = 0;
    else if (decoded == 2 && ++s->consecutive == 3) finish(s, RDCH_STREAM_VERIFIED, now);
}

void mon_stream_detected(struct mon_stream *s, rdch_u32 now)
{
    /* the three good packets the detection took are the check's three */
    mon_stream_tick(s, now);
    if (mon_stream_running(s)) finish(s, RDCH_STREAM_VERIFIED, now);
}

int mon_serial_start_record(struct rdch_cal_record *record, const rdch_u8 *bytes, int size,
                            int backup, unsigned protocol, rdch_u32 baud)
{
    return size > 0 &&
           rdch_cal_decode(record, bytes, size, !backup) == RDCH_SEAL_VALID &&
           record->mode != 4 && (!backup || rdch_cal_matches_port(record, protocol, baud));
}

/* Apply confirms the canonical sealed value written by the client. The
 * capture core exchanges its 64-byte payload, not the registry envelope. */
int mon_serial_readback(const rdch_u8 *bytes, int size,
                        const rdch_u8 *expected, rdch_u8 *actual)
{
    unsigned i;

    if (size != RDCH_SEAL_BYTES || !rdch_seal_decode(actual, bytes, size, 0))
        return 0;
    for (i = 0; i < RDCH_CAL_BYTES; ++i)
        if (actual[i] != expected[i]) return 0;
    return 1;
}

/* The shared decoder distinguishes noise, a partial packet, and an accepted
 * packet (including non-touch ELO responses) through its counters. */
int mon_serial_byte(struct tw_ser *s, tw_u8 byte, struct tw_frame *frame)
{
    tw_u32 good = s->good, bad = s->bad;
    if (tw_ser_byte(s, byte, frame)) return 2;
    if (s->bad != bad) return -1;
    return s->good != good ? 1 : 0;
}
