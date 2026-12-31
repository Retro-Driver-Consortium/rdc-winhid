/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchreload.h"

static void put16(rdch_u8 *out, rdch_u16 value)
{
    out[0] = (rdch_u8)value;
    out[1] = (rdch_u8)(value >> 8);
}

static rdch_u16 get16(const rdch_u8 *in)
{
    return (rdch_u16)((rdch_u16)in[0] | ((rdch_u16)in[1] << 8));
}

static void put32(rdch_u8 *out, rdch_u32 value)
{
    put16(out, (rdch_u16)value);
    put16(out + 2, (rdch_u16)(value >> 16));
}

static rdch_u32 get32(const rdch_u8 *in)
{
    return (rdch_u32)get16(in) | ((rdch_u32)get16(in + 2) << 16);
}

/* The settings tables write each name in one way, so case counts. */
static int begins(const char *name, const char *with)
{
    while (*with && *name == *with) {
        ++name;
        ++with;
    }
    return !*with;
}

rdch_u32 rdch_reload_group(const char *Name)
{
    static const char *const direction[] = {
        "TouchRotation", "TouchSwapXY", "TouchInvert", "TouchXM", "TouchYM"
    };
    unsigned i;

    if (begins(Name, "Touchpad")) return RDCH_RL_G_PAD;
    if (begins(Name, "Stick")) return RDCH_RL_G_STICK;
    for (i = 0; i < sizeof(direction) / sizeof(direction[0]); i++)
        if (begins(Name, direction[i])) return RDCH_RL_G_DIRECTION;
    if (begins(Name, "Touch")) return RDCH_RL_G_TOUCH;
    if (begins(Name, "Mouse") || begins(Name, "WheelMode") || begins(Name, "ReportWheel"))
        return RDCH_RL_G_MOUSE;
    return RDCH_RL_G_START;
}

void rdch_reload_init(struct rdch_reload *R, rdch_u32 Groups)
{
    R->flags = RDCH_RL_F_DONE;
    R->changed = R->waiting = 0;
    R->groups = Groups;
    R->restart = R->device = R->took = 0;
}

void rdch_reload_wait(struct rdch_reload *R, const char *Name, rdch_u32 Group, rdch_u16 Wait)
{
    if (!Group) Group = rdch_reload_group(Name);
    R->groups |= Group;
    if (Wait == RDCH_RL_WAIT_DEVICE) R->device |= Group;
    else R->restart |= Group;
    if (R->waiting == RDCH_RL_MAX_WAITING) {
        R->flags |= RDCH_RL_F_OVERFLOW;
        return;
    }
    R->entry[R->waiting].name = Name;
    R->entry[R->waiting++].wait = Wait;
}

rdch_u32 rdch_reload_answer(const struct rdch_reload *R, rdch_u8 *Out, rdch_u32 Capacity)
{
    rdch_u32 total = RDCH_RL_HEADER_SIZE + (rdch_u32)R->waiting * RDCH_RL_ENTRY_SIZE;
    unsigned i, k;

    if (Capacity < RDCH_RL_HEADER_SIZE) return 0;
    put16(Out, RDCH_RL_VERSION);
    put16(Out + 2, RDCH_RL_HEADER_SIZE);
    put32(Out + 4, total);
    put16(Out + 8, R->flags);
    put16(Out + 10, R->changed);
    put16(Out + 12, R->waiting);
    put16(Out + 14, RDCH_RL_ENTRY_SIZE);
    put32(Out + 16, R->groups);
    put32(Out + 20, R->restart);
    put32(Out + 24, R->device);
    put32(Out + 28, 0);
    if (Capacity < total) return RDCH_RL_HEADER_SIZE;
    Out += RDCH_RL_HEADER_SIZE;
    for (i = 0; i < R->waiting; i++, Out += RDCH_RL_ENTRY_SIZE) {
        const char *name = R->entry[i].name;

        for (k = 0; k < RDCH_RL_ENTRY_SIZE; k++) Out[k] = 0;
        for (k = 0; k < RDCH_RL_NAME_SIZE - 1 && name[k]; k++) Out[k] = (rdch_u8)name[k];
        put16(Out + RDCH_RL_NAME_SIZE, R->entry[i].wait);
    }
    return total;
}

int rdch_reload_head(struct rdch_reload_head *Head, const rdch_u8 *Bytes, rdch_u32 Size)
{
    rdch_u32 header, entry;

    Head->total = Head->groups = Head->restart = Head->device = 0;
    Head->flags = Head->changed = Head->waiting = 0;
    if (!Bytes || Size < RDCH_RL_HEADER_SIZE || get16(Bytes) != RDCH_RL_VERSION) return 0;
    header = get16(Bytes + 2);
    entry = get16(Bytes + 14);
    if (header < RDCH_RL_HEADER_SIZE || entry < RDCH_RL_ENTRY_SIZE ||
        !(get16(Bytes + 8) & RDCH_RL_F_DONE) ||
        get32(Bytes + 4) != header + entry * (rdch_u32)get16(Bytes + 12)) return 0;
    Head->total = get32(Bytes + 4);
    Head->flags = get16(Bytes + 8);
    Head->changed = get16(Bytes + 10);
    Head->waiting = get16(Bytes + 12);
    Head->groups = get32(Bytes + 16);
    Head->restart = get32(Bytes + 20);
    Head->device = get32(Bytes + 24);
    return Size == Head->total;
}

rdch_u16 rdch_reload_read(char *Name, const rdch_u8 *Bytes, rdch_u32 Size, unsigned Index)
{
    struct rdch_reload_head head;
    const rdch_u8 *in;
    rdch_u16 wait;
    unsigned k;

    Name[0] = 0;
    if (!rdch_reload_head(&head, Bytes, Size) || Index >= head.waiting) return 0;
    in = Bytes + get16(Bytes + 2) + (rdch_u32)get16(Bytes + 14) * Index;
    if (!in[0] || in[RDCH_RL_NAME_SIZE - 1]) return 0;
    for (k = 0; k < RDCH_RL_NAME_SIZE; k++) {
        if (in[k] && (in[k] < 0x20 || in[k] > 0x7e)) {
            Name[0] = 0;
            return 0;
        }
        Name[k] = (char)in[k];
        if (!in[k]) break;
    }
    wait = get16(in + RDCH_RL_NAME_SIZE);
    return (rdch_u16)(wait == RDCH_RL_WAIT_DEVICE ? wait : RDCH_RL_WAIT_RESTART);
}
