/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "monstatus.h"
#include "rdchstat.h"
#include "rdchctl.h"

/* RDCHID and RDCTOUCH; on 95 RDCTOUCH is hosted behind the WDMKIT gateway. */
unsigned mon_9x_source_count(unsigned minor)
{
    (void)minor;
    return 2;
}

int mon_9x_hosted(unsigned minor, unsigned index)
{
    return index == 1 && minor < 10;
}

const char *mon_9x_source(unsigned index)
{
    return index ? "\\\\.\\RdcTouch" : "\\\\.\\RDCHID";
}

int mon_status_cap(const rdch_u8 *bytes, unsigned got)
{
    const rdch_u32 required = RDCHCAP_VALID | RDCHCAP_STATUS;
    return (got == 8 || got == 12) && (rdch_get32(bytes + 4) & required) == required;
}

unsigned mon_status_rank(unsigned rank, int present, int incomplete)
{
    return incomplete && !present ? UNAVAILABLE : rank;
}

void mon_status_row(const rdch_u8 *row, unsigned *best, int *present, int *missing, int *pad)
{
    rdch_u32 state = rdch_get32(row + 12), reason = rdch_get32(row + 16);
    unsigned kind = rdch_get16(row + 8), rank;
    if (state & RDCH_ST_S_PRESENT) {
        *present = 1;
        if (row[20] && !row[21]) *missing = 1;
    }
    if ((state & (RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED | RDCH_ST_S_CALIBRATING)) ==
        (RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED) && (state & RDCH_ST_S_TOUCHING))
        rank = TOUCHING;
    else if (kind == RDCH_ST_KIND_PEN &&
        (state & (RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED | RDCH_ST_S_CALIBRATING)) ==
        (RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED) && (state & RDCH_ST_S_PEN_IN_RANGE))
        rank = PEN;
    else if ((state & (RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED |
              RDCH_ST_S_FAULT_OR_REFUSED | RDCH_ST_S_CALIBRATING)) ==
                    (RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED)) {
        rank = READY;
        /* A ready stick is a pointing device in use, as a pad (0013 s14.5). */
        if (kind == RDCH_ST_KIND_PAD || kind == RDCH_ST_KIND_STICK) *pad = 1;
    } else if (kind == RDCH_ST_KIND_PAD && (state & RDCH_ST_S_PRESENT) &&
               (reason & (RDCH_ST_R_MANUAL_OFF | RDCH_ST_R_EXTERNAL_MOUSE)))
        rank = DISABLED;
    else if (state & RDCH_ST_S_FAULT_OR_REFUSED) rank = FAULT;
    else if (state & RDCH_ST_S_PRESENT) rank = NOT_READY;
    else return;
    if (rank < *best) *best = rank;
}

static void mon_zero_row(rdch_u8 *row)
{
    unsigned i;
    for (i = 0; i < RDCH_ST_ENTRY_SIZE; ++i) row[i] = 0;
}

static const unsigned menu_order[4] = {
    RDCH_ST_KIND_PAD, RDCH_ST_KIND_STICK, RDCH_ST_KIND_SCREEN, RDCH_ST_KIND_PEN
};

void mon_kinds_row(const rdch_u8 *row, struct mon_kinds *k)
{
    rdch_u32 state = rdch_get32(row + 12);
    unsigned kind = rdch_get16(row + 8);
    if (!RDCH_ST_KNOWN_KIND(kind) || kind == RDCH_ST_KIND_REFUSAL ||
        !(state & RDCH_ST_S_PRESENT))
        return;
    if (k->present[kind] < 255) ++k->present[kind];
    if ((state & RDCH_ST_S_ENABLED) && k->ready[kind] < 255) ++k->ready[kind];
    if ((state & RDCH_ST_S_ENABLED) && !(state & RDCH_ST_S_CALIBRATING) &&
        (state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE))) {
        if (!k->touched) k->touched = kind;
        k->active |= 1U << kind;
    }
    if ((kind == RDCH_ST_KIND_SCREEN || kind == RDCH_ST_KIND_PEN) &&
        (rdch_get16(row + 22) & RDCH_ST_CAP_CAPTURE))
        k->capture = 1;
}

unsigned mon_in_use(struct mon_use *u, unsigned active)
{
    unsigned i, kind, best = 0;

    /* Backwards, so that the first in menu order is the latest of those that
       start within one read. */
    for (i = 4; i-- > 0;) {
        kind = menu_order[i];
        if (active & ~u->active & (1U << kind)) u->since[kind] = ++u->count;
    }
    u->active = active;
    for (i = 0; i < 4; ++i) {
        kind = menu_order[i];
        if ((active & (1U << kind)) && (!best || u->since[kind] > u->since[best])) best = kind;
    }
    return best;
}

unsigned mon_last_used(unsigned *kept, const struct mon_kinds *k, int complete)
{
    unsigned i;
    if (k->touched) *kept = k->touched;
    /* Only a complete census can show that the kept kind is gone. */
    else if (*kept && !k->present[*kept] && complete) *kept = 0;
    if (*kept && k->ready[*kept]) return *kept;
    for (i = 0; i < 4; ++i)
        if (k->ready[menu_order[i]]) return menu_order[i];
    return 0;
}

int mon_menu_calibrate(const struct mon_kinds *k)
{
    return k->capture;
}

unsigned mon_icon(unsigned rank, unsigned kind)
{
    /* 201 stands in for touching and in range only for a kind not known. */
    static const unsigned icons[] = {201, 201, 203, 204, 205, 206, 206, 205};
    unsigned i;
    if (rank == READY || rank == TOUCHING || rank == PEN)
        for (i = 0; i < 4; ++i)
            if (menu_order[i] == kind) return (rank == READY ? 207 : 211) + i;
    return icons[rank];
}

unsigned mon_menu_kinds(const struct mon_kinds *k, unsigned out[4])
{
    unsigned i, n = 0;
    for (i = 0; i < 4; ++i)
        if (k->present[menu_order[i]]) out[n++] = menu_order[i];
    return n;
}

const char *mon_kind_label(unsigned kind)
{
    switch (kind) {
    case RDCH_ST_KIND_PAD: return "Touch pad";
    case RDCH_ST_KIND_STICK: return "TrackPoint";
    case RDCH_ST_KIND_SCREEN: return "Touch screen";
    case RDCH_ST_KIND_PEN: return "Pen";
    default: return "";
    }
}

static unsigned put_text(char *out, unsigned at, unsigned size, const char *s)
{
    while (*s && at + 1 < size) out[at++] = *s++;
    out[at] = 0;
    return at;
}

/* The present kinds in menu order; returns the length. */
static unsigned kinds_line(char *line, unsigned size, const struct mon_kinds *k, int counts)
{
    char digits[4];
    unsigned i, n, at = 0, kinds[4], count = mon_menu_kinds(k, kinds);

    line[0] = 0;
    for (i = 0; i < count; ++i) {
        if (i) at = put_text(line, at, size, ", ");
        at = put_text(line, at, size, mon_kind_label(kinds[i]));
        if (counts && k->present[kinds[i]] > 1) {
            n = k->present[kinds[i]];
            digits[0] = (char)(n >= 100 ? '0' + n / 100 : 0);
            digits[1] = (char)(n >= 10 ? '0' + n / 10 % 10 : 0);
            digits[2] = (char)('0' + n % 10);
            digits[3] = 0;
            at = put_text(line, at, size, " (");
            at = put_text(line, at, size, digits[0] ? digits :
                          digits[1] ? digits + 1 : digits + 2);
            at = put_text(line, at, size, ")");
        }
    }
    return at;
}

void mon_line(char *out, unsigned size, const char *attention, const char *state,
              const struct mon_kinds *k)
{
    char line[96];
    unsigned used, at;

    if (!size) return;
    out[0] = 0;
    used = put_text(out, 0, size, "RDC WinHID: ");
    if (attention) {
        put_text(out, used, size, attention);
        return;
    }
    at = kinds_line(line, sizeof line, k, 1);
    /* The counts go first where the line would not fit. */
    if (used + at >= size) at = kinds_line(line, sizeof line, k, 0);
    put_text(out, used, size, at ? line : state);
}

void mon_tip(char *out, unsigned size, const char *head, const struct mon_kinds *k)
{
    char line[96];
    unsigned n, at, used;

    if (!size) return;
    out[0] = 0;
    used = put_text(out, 0, size, head);
    at = kinds_line(line, sizeof line, k, 1);
    if (!at) return;
    if (used + 1 + at < size) {
        out[used] = '\n';
        put_text(out, used + 1, size, line);
    } else if (used + 1 + 3 < size) {
        /* Cut the device line, never the state line above it. */
        out[used] = '\n';
        n = size - used - 2 - 3;
        line[n] = 0;
        used = put_text(out, used + 1, size, line);
        put_text(out, used, size, "...");
    }
}

int mon_status_reply(const rdch_u8 *bytes, unsigned got, unsigned *rank, int *present,
                     int *missing, int *pad, int *incomplete, struct mon_kinds *kinds)
{
    struct rdch_st_reply checked;
    const struct rdch_st_row *r;
    rdch_u8 row[RDCH_ST_ENTRY_SIZE];
    unsigned j;
    /* Decode the whole reply before using any row and use only the decoded
       rows, which carry the withheld view (record 0013, section 14.2). */
    if (!rdch_st_decode(&checked, bytes, got)) return 0;
    for (j = 0; j < checked.count; ++j) {
        r = &checked.rows[j];
        mon_zero_row(row);
        rdch_put32(row, r->id);
        rdch_put32(row + 4, r->generation);
        rdch_put16(row + 8, r->kind);
        rdch_put32(row + 12, r->state);
        rdch_put32(row + 16, r->reason);
        row[20] = r->fit_required;
        row[21] = r->cal_valid;
        rdch_put16(row + 22, r->caps);
        mon_status_row(row, rank, present, missing, pad);
        if (kinds) mon_kinds_row(row, kinds);
    }
    if (checked.flags & RDCH_ST_F_OVERFLOW) *incomplete = 1;
    return 1;
}
