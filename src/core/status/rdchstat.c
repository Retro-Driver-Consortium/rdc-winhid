/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchstat.h"

#define ACTIVITY_BITS (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE)
#define STATE_MASK 0xffUL
#define REASON_MASK (0x3ffUL & ~(RDCH_ST_R_RESERVED | RDCH_ST_R_DISPLAY_BINDING_MISMATCH))
#define CAP_MASK 0x7fU

static void put16(rdch_u8 *out, rdch_u16 value)
{
    out[0] = (rdch_u8)value;
    out[1] = (rdch_u8)(value >> 8);
}

static void put32(rdch_u8 *out, rdch_u32 value)
{
    put16(out, (rdch_u16)value);
    put16(out + 2, (rdch_u16)(value >> 16));
}

static int validate_row(const struct rdch_st_row *row)
{
    if (row->id == 0)
        return RDCH_ST_E_ID;
    if (row->generation == 0)
        return RDCH_ST_E_GENERATION;
    if (!RDCH_ST_KNOWN_KIND(row->kind))
        return RDCH_ST_E_KIND;
    if (row->state & ~STATE_MASK)
        return RDCH_ST_E_STATE;
    if (row->reason & ~REASON_MASK)
        return RDCH_ST_E_REASON;
    if (row->caps & ~CAP_MASK)
        return RDCH_ST_E_CAPS;
    if (row->fit_required > 1 || row->cal_valid > 1)
        return RDCH_ST_E_BOOLEAN;
    if (row->kind == RDCH_ST_KIND_PAD &&
        (row->fit_required || row->cal_valid ||
         (row->caps & ~RDCH_ST_CAP_MANUAL_PAD_TOGGLE)))
        return RDCH_ST_E_PAD;
    /* A stick has no calibration, capability or pen state (section 14.1). */
    if (row->kind == RDCH_ST_KIND_STICK &&
        (row->fit_required || row->cal_valid || row->caps ||
         (row->state & (RDCH_ST_S_PEN_IN_RANGE | RDCH_ST_S_CALIBRATING |
                        RDCH_ST_S_NATIVE))))
        return RDCH_ST_E_STICK;
    return 0;
}

static int later(const struct rdch_st_row *a, const struct rdch_st_row *b)
{
    return a->id > b->id || (a->id == b->id && a->kind > b->kind);
}

static int same_row(const struct rdch_st_row *a, const struct rdch_st_row *b)
{
    return a->id == b->id && a->generation == b->generation &&
           a->kind == b->kind && a->state == b->state &&
           a->reason == b->reason && a->fit_required == b->fit_required &&
           a->cal_valid == b->cal_valid && a->caps == b->caps;
}

static rdch_u32 next_revision(rdch_u32 revision, rdch_u32 view)
{
    revision = (revision + 1) & 0x7fffffffUL;
    return view | (revision ? revision : 1);
}

void rdch_st_init(struct rdch_st_state *S, rdch_u16 header_flags)
{
    static const struct rdch_st_row empty = { 0, 0, 0, 0, 0, 0, 0, 0 };
    rdch_u16 i;

    for (i = 0; i < RDCH_ST_MAX_ROWS; ++i) {
        S->rows[i] = empty;
        S->withheld[i] = empty;
    }
    S->count = 0;
    S->header_flags = (rdch_u16)(header_flags & RDCH_ST_F_CAPTURE_ABI);
    S->overflow = 0;
    S->revision = 1;
    S->withheld_revision = 0x80000001UL;
}

int rdch_st_update(struct rdch_st_state *S, struct rdch_st_row *Rows,
                   rdch_u32 Count)
{
    struct rdch_st_row row;
    rdch_u32 i, j;
    rdch_u16 count;
    rdch_u8 overflow;
    int error, full_changed, withheld_changed;

    for (i = 0; i < Count; ++i) {
        error = validate_row(&Rows[i]);
        if (error)
            return error;
    }
    for (i = 1; i < Count; ++i) {
        row = Rows[i];
        j = i;
        while (j && later(&Rows[j - 1], &row)) {
            Rows[j] = Rows[j - 1];
            --j;
        }
        Rows[j] = row;
    }
    /* Invalid rows beyond the publication cap still reject the update. */
    for (i = 1; i < Count; ++i) {
        if (Rows[i - 1].id == Rows[i].id && Rows[i - 1].kind == Rows[i].kind)
            return RDCH_ST_E_DUPLICATE;
    }

    overflow = Count > RDCH_ST_MAX_ROWS;
    count = overflow ? RDCH_ST_MAX_ROWS : (rdch_u16)Count;
    full_changed = withheld_changed = count != S->count ||
                                      overflow != S->overflow;
    /* Compare wire fields without depending on native structure padding. */
    for (i = 0; i < count; ++i) {
        if (!full_changed && !same_row(&S->rows[i], &Rows[i]))
            full_changed = 1;
        S->rows[i] = row = Rows[i];
        row.state &= ~ACTIVITY_BITS;
        if (!withheld_changed && !same_row(&S->withheld[i], &row))
            withheld_changed = 1;
        S->withheld[i] = row;
    }
    S->count = count;
    S->overflow = overflow;
    if (full_changed)
        S->revision = next_revision(S->revision, 0);
    if (withheld_changed)
        S->withheld_revision = next_revision(S->withheld_revision, 0x80000000UL);
    return 0;
}

static rdch_u16 get16(const rdch_u8 *in)
{
    /* Unsigned before the shift, for 16-bit int readers. */
    return (rdch_u16)((rdch_u16)in[0] | ((rdch_u16)in[1] << 8));
}

static rdch_u32 get32(const rdch_u8 *in)
{
    return (rdch_u32)get16(in) | ((rdch_u32)get16(in + 2) << 16);
}

int rdch_st_decode(struct rdch_st_reply *R, const rdch_u8 *Bytes, rdch_u32 Size)
{
    struct rdch_st_state checked;
    const rdch_u8 *head = Bytes;
    struct rdch_st_row *r;
    rdch_u32 id, previous_id = 0;
    rdch_u16 i, kind, previous_kind = 0, flags, count;

    R->count = R->unknown = 0;
    if (!Bytes || Size < RDCH_ST_HEADER_SIZE || Size > RDCH_ST_MAX_BLOCK ||
        get16(Bytes) != RDCH_ST_VERSION ||
        get16(Bytes + 2) != RDCH_ST_HEADER_SIZE || get16(Bytes + 4) != Size ||
        get16(Bytes + 6) != RDCH_ST_ENTRY_SIZE || !get32(Bytes + 12))
        return 0;
    flags = get16(Bytes + 8);
    count = get16(Bytes + 10);
    if (!(flags & RDCH_ST_F_STATUS) || (flags & ~15U) ||
        count > RDCH_ST_MAX_ROWS ||
        Size != RDCH_ST_HEADER_SIZE + (rdch_u32)count * RDCH_ST_ENTRY_SIZE)
        return 0;
    Bytes += RDCH_ST_HEADER_SIZE;
    for (i = 0; i < count; ++i, Bytes += RDCH_ST_ENTRY_SIZE) {
        id = get32(Bytes);
        kind = get16(Bytes + 8);
        /* Structure applies to every row, known or not; kind zero is never
         * a kind (record 0013, section 14.2). */
        if (!id || !get32(Bytes + 4) || !kind || get16(Bytes + 10) ||
            (i && (id < previous_id || (id == previous_id && kind <= previous_kind)))) {
            R->count = R->unknown = 0;
            return 0;
        }
        previous_id = id;
        previous_kind = kind;
        if (!RDCH_ST_KNOWN_KIND(kind)) {
            R->unknown_id[R->unknown] = id;
            R->unknown_kind[R->unknown++] = kind;
            continue;
        }
        r = &R->rows[R->count++];
        r->id = id;
        r->generation = get32(Bytes + 4);
        r->kind = kind;
        r->state = get32(Bytes + 12);
        r->reason = get32(Bytes + 16);
        r->fit_required = Bytes[20];
        r->cal_valid = Bytes[21];
        r->caps = get16(Bytes + 22);
    }
    /* Validate the rows as sent, then apply the withheld view. */
    rdch_st_init(&checked, flags);
    if (rdch_st_update(&checked, R->rows, R->count) != 0) {
        R->count = R->unknown = 0;
        return 0;
    }
    if (flags & RDCH_ST_F_WITHHELD)
        for (i = 0; i < R->count; ++i)
            R->rows[i].state &= ~ACTIVITY_BITS;
    R->flags = flags;
    R->revision = get32(head + 12);
    return 1;
}

rdch_u32 rdch_st_answer(const struct rdch_st_state *S, int Active,
                        rdch_u8 *Out, rdch_u32 Capacity)
{
    const struct rdch_st_row *row;
    rdch_u16 flags, total, i;

    /* A short answer includes the header only when the whole header fits. */
    if (Capacity < RDCH_ST_HEADER_SIZE)
        return 0;

    total = (rdch_u16)(RDCH_ST_HEADER_SIZE + RDCH_ST_ENTRY_SIZE * S->count);
    flags = (rdch_u16)(RDCH_ST_F_STATUS | S->header_flags);
    if (!Active)
        flags |= RDCH_ST_F_WITHHELD;
    if (S->overflow)
        flags |= RDCH_ST_F_OVERFLOW;

    put16(Out, RDCH_ST_VERSION);
    put16(Out + 2, RDCH_ST_HEADER_SIZE);
    put16(Out + 4, total);
    put16(Out + 6, RDCH_ST_ENTRY_SIZE);
    put16(Out + 8, flags);
    put16(Out + 10, S->count);
    put32(Out + 12, Active ? S->revision : S->withheld_revision);
    if (Capacity < total)
        return RDCH_ST_HEADER_SIZE;

    row = Active ? S->rows : S->withheld;
    Out += RDCH_ST_HEADER_SIZE;
    for (i = 0; i < S->count; ++i, ++row, Out += RDCH_ST_ENTRY_SIZE) {
        put32(Out, row->id);
        put32(Out + 4, row->generation);
        put16(Out + 8, row->kind);
        put16(Out + 10, 0);
        put32(Out + 12, row->state);
        put32(Out + 16, row->reason);
        Out[20] = row->fit_required;
        Out[21] = row->cal_valid;
        put16(Out + 22, row->caps);
    }
    return total;
}
