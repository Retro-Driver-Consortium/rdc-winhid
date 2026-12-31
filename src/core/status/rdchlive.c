/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchlive.h"

struct rdch_live_arm rdch_live = { 0, 0, 0, 0 };

/* No library call: every image links this file. */
static void zero(void *at, unsigned bytes)
{
    rdch_u8 *p = (rdch_u8 *)at;

    while (bytes--) *p++ = 0;
}

static int known_kind(rdch_u16 kind)
{
    return kind >= RDCH_LV_KIND_PAD && kind <= RDCH_LV_KIND_LAST && kind != 4;
}

static rdch_i32 add(rdch_i32 a, rdch_i32 b)
{
    return (rdch_i32)((rdch_u32)a + (rdch_u32)b);
}

void rdch_live_ask(struct rdch_live_arm *Arm, rdch_u32 Now, rdch_u32 Epoch)
{
    if (!Arm->on || Now - Arm->asked >= RDCH_LV_WINDOW_MS || Arm->epoch != Epoch) {
        rdch_u32 period = Arm->period + 1;

        Arm->epoch = Epoch;
        Arm->period = period ? period : 1;
    }
    Arm->asked = Now;
    Arm->on = 1;
}

/* 0 when nobody asks any more: the next event then stops at RDCH_LIVE_ON. A
 * request on another processor writes its time first: one that came since
 * that was read keeps the collection on.
 * A clock read before the request looks like a long time after it. */
static int begin(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now)
{
    rdch_u32 asked = Arm->asked, period = Arm->period, since = Now - asked;

    if (since >= RDCH_LV_WINDOW_MS && since < 0x80000000UL) {
        Arm->on = 0;
        if (Arm->asked == asked) return 0;
        Arm->on = 1;
    }
    if (D->period != period) {
        zero(D, sizeof(*D));
        D->period = period;
    }
    return 1;
}

void rdch_live_stop(struct rdch_live_arm *Arm)
{
    Arm->on = 0;
}

void rdch_live_input(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now)
{
    if (!begin(Arm, D, Now)) return;
    ++D->events;
    D->last_ms = Now;
}

void rdch_live_pointer(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now,
                       rdch_u32 Buttons, rdch_i32 Dx, rdch_i32 Dy, rdch_i32 Wheel, rdch_i32 Pan)
{
    rdch_u32 down;
    unsigned i;

    if (!begin(Arm, D, Now)) return;
    down = Buttons & ~D->sent;
    for (i = 0; i < 5; i++)
        if (down & (1UL << i)) ++D->presses[i];
    D->sent = Buttons;
    D->dx = Dx;
    D->dy = Dy;
    D->sum_x = add(D->sum_x, Dx);
    D->sum_y = add(D->sum_y, Dy);
    D->wheel = add(D->wheel, Wheel);
    D->pan = add(D->pan, Pan);
    ++D->events;
    D->last_ms = Now;
}

void rdch_live_touch(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now,
                     rdch_u32 Fingers)
{
    if (!begin(Arm, D, Now)) return;
    if (Fingers && !D->fingers) ++D->touches;
    if (!Fingers && D->fingers) ++D->lifts;
    D->fingers = (rdch_u16)Fingers;
    ++D->events;
    D->last_ms = Now;
}

void rdch_live_key(struct rdch_live_arm *Arm, struct rdch_live_data *D, rdch_u32 Now)
{
    if (!begin(Arm, D, Now)) return;
    if (D->events && Now / RDCH_LV_KEY_STEP_MS == D->last_ms / RDCH_LV_KEY_STEP_MS) return;
    ++D->events;
    D->last_ms = Now;
}

void rdch_live_row(struct rdch_live_row *Row, rdch_u32 Id, rdch_u32 Generation, rdch_u16 Kind,
                   int Enabled)
{
    zero(Row, sizeof(*Row));
    Row->id = Id;
    Row->generation = Generation;
    Row->kind = Kind;
    Row->flags = Enabled ? RDCH_LV_S_ENABLED : 0;
    Row->age_ms = RDCH_LV_AGE_UNKNOWN;
    Row->pov = RDCH_LV_POV_CENTRED;
}

void rdch_live_fill(struct rdch_live_row *Row, const struct rdch_live_arm *Arm,
                    const struct rdch_live_data *D, rdch_u32 Now)
{
    unsigned i;
    rdch_u32 age;

    if (!D->events || D->period != Arm->period) return;
    /* The clock may have been read before the last event. */
    age = Now - D->last_ms;
    if (Row->kind == RDCH_LV_KIND_KEYBOARD) {
        rdch_u32 events = D->events;

        /* A step shows when its quarter of a second is over, whenever in it the key came. */
        if (age >= 0x80000000UL || Now / RDCH_LV_KEY_STEP_MS == D->last_ms / RDCH_LV_KEY_STEP_MS) --events;
        if (!events) return;
        Row->flags |= RDCH_LV_S_DATA;
        Row->events = events;
        return;
    }
    Row->flags |= RDCH_LV_S_DATA;
    Row->age_ms = age < 0x80000000UL ? age : 0;
    Row->events = D->events;
    Row->touches = D->touches;
    Row->lifts = D->lifts;
    Row->sent_buttons = D->sent;
    for (i = 0; i < 5; i++) Row->presses[i] = D->presses[i];
    Row->dx = D->dx;
    Row->dy = D->dy;
    Row->sum_x = D->sum_x;
    Row->sum_y = D->sum_y;
    Row->wheel = D->wheel;
    Row->pan = D->pan;
}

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

static rdch_u16 get16(const rdch_u8 *in)
{
    return (rdch_u16)((rdch_u16)in[0] | ((rdch_u16)in[1] << 8));
}

static rdch_u32 get32(const rdch_u8 *in)
{
    return (rdch_u32)get16(in) | ((rdch_u32)get16(in + 2) << 16);
}

static void put_head(rdch_u8 *out, rdch_u16 flags, rdch_u32 count, rdch_u32 period, rdch_u32 now)
{
    zero(out, RDCH_LV_HEADER_SIZE);
    put16(out, RDCH_LV_VERSION);
    put16(out + 2, RDCH_LV_HEADER_SIZE);
    put32(out + 4, RDCH_LV_HEADER_SIZE + count * RDCH_LV_ENTRY_SIZE);
    put16(out + 8, RDCH_LV_ENTRY_SIZE);
    put16(out + 10, (rdch_u16)count);
    put16(out + 12, flags);
    put16(out + 14, RDCH_LV_FIXED_SIZE);
    put16(out + 16, RDCH_LV_CONTACT_SIZE);
    put32(out + 20, period);
    put32(out + 24, now);
}

rdch_u32 rdch_live_withheld(rdch_u8 *Out, rdch_u32 Capacity)
{
    if (Capacity < RDCH_LV_HEADER_SIZE) return 0;
    put_head(Out, RDCH_LV_F_LIVE | RDCH_LV_F_WITHHELD, 0, 0, 0);
    return RDCH_LV_HEADER_SIZE;
}

static void put_contact(rdch_u8 *out, const struct rdch_live_contact *c)
{
    put32(out, (rdch_u32)c->x);
    put32(out + 4, (rdch_u32)c->y);
    put16(out + 8, c->screen_x);
    put16(out + 10, c->screen_y);
    put16(out + 12, c->width);
    put16(out + 14, c->height);
    put16(out + 16, c->pressure);
    put16(out + 18, c->id);
    put16(out + 20, c->flags);
}

static void put_row(rdch_u8 *out, const struct rdch_live_row *row)
{
    rdch_u16 contacts;
    unsigned i;

    zero(out, RDCH_LV_ENTRY_SIZE);
    put32(out, row->id);
    put32(out + 4, row->generation);
    put16(out + 8, row->kind);
    put32(out + 12, row->flags);
    put32(out + 28, row->events);
    put16(out + 118, RDCH_LV_POV_CENTRED);
    if (row->kind == RDCH_LV_KIND_KEYBOARD) {
        /* Only that keys arrive (record 0047, section 6). */
        put32(out + 12, row->flags & (RDCH_LV_S_ENABLED | RDCH_LV_S_DATA));
        put32(out + 32, RDCH_LV_AGE_UNKNOWN);
        return;
    }
    contacts = row->contacts > RDCH_LV_CONTACTS ? RDCH_LV_CONTACTS : row->contacts;
    put16(out + 10, contacts);
    put16(out + 16, row->fingers);
    put16(out + 18, row->max_contacts);
    put32(out + 20, row->hw_buttons);
    put32(out + 24, row->sent_buttons);
    put32(out + 32, row->age_ms);
    put32(out + 36, row->touches);
    put32(out + 40, row->lifts);
    for (i = 0; i < 5; i++) put16(out + 44 + 2 * i, row->presses[i]);
    put16(out + 54, row->gesture);
    put16(out + 56, row->gesture_seq);
    put16(out + 58, row->pressure_max);
    put16(out + 60, row->width_mm10);
    put16(out + 62, row->height_mm10);
    put32(out + 64, (rdch_u32)row->x_min);
    put32(out + 68, (rdch_u32)row->x_max);
    put32(out + 72, (rdch_u32)row->y_min);
    put32(out + 76, (rdch_u32)row->y_max);
    put32(out + 80, (rdch_u32)row->dx);
    put32(out + 84, (rdch_u32)row->dy);
    put32(out + 88, (rdch_u32)row->sum_x);
    put32(out + 92, (rdch_u32)row->sum_y);
    put32(out + 96, (rdch_u32)row->wheel);
    put32(out + 100, (rdch_u32)row->pan);
    for (i = 0; i < RDCH_LV_AXES; i++) put16(out + 104 + 2 * i, row->axes[i]);
    put16(out + 116, row->axis_mask);
    put16(out + 118, row->pov);
    for (i = 0; i < contacts; i++)
        put_contact(out + RDCH_LV_FIXED_SIZE + i * RDCH_LV_CONTACT_SIZE, &row->c[i]);
}

rdch_u32 rdch_live_answer(const struct rdch_live_row *Rows, rdch_u32 Count,
                          const struct rdch_live_arm *Arm, rdch_u32 Now,
                          rdch_u8 *Out, rdch_u32 Capacity)
{
    rdch_u16 flags = RDCH_LV_F_LIVE;
    rdch_u32 i, total;

    if (Capacity < RDCH_LV_HEADER_SIZE) return 0;
    if (Count > RDCH_LV_MAX_ROWS) {
        Count = RDCH_LV_MAX_ROWS;
        flags |= RDCH_LV_F_OVERFLOW;
    }
    put_head(Out, flags, Count, Arm->period, Now);
    total = RDCH_LV_HEADER_SIZE + Count * RDCH_LV_ENTRY_SIZE;
    if (Capacity < total) return RDCH_LV_HEADER_SIZE;
    for (i = 0; i < Count; i++)
        put_row(Out + RDCH_LV_HEADER_SIZE + i * RDCH_LV_ENTRY_SIZE, &Rows[i]);
    return total;
}

int rdch_live_head(struct rdch_live_head *Head, const rdch_u8 *Bytes, rdch_u32 Size)
{
    rdch_u32 header, entry, fixed, contact;

    zero(Head, sizeof(*Head));
    if (!Bytes || Size < RDCH_LV_HEADER_SIZE || get16(Bytes) != RDCH_LV_VERSION) return 0;
    header = get16(Bytes + 2);
    entry = get16(Bytes + 8);
    fixed = get16(Bytes + 14);
    contact = get16(Bytes + 16);
    if (header < RDCH_LV_HEADER_SIZE || (header & 3) || fixed < RDCH_LV_FIXED_SIZE || (fixed & 3) ||
        contact < RDCH_LV_CONTACT_SIZE || (contact & 3) ||
        entry < fixed || !(get16(Bytes + 12) & RDCH_LV_F_LIVE) ||
        get32(Bytes + 4) != header + entry * (rdch_u32)get16(Bytes + 10)) return 0;
    Head->total = get32(Bytes + 4);
    Head->count = get16(Bytes + 10);
    Head->flags = get16(Bytes + 12);
    Head->period = get32(Bytes + 20);
    Head->now_ms = get32(Bytes + 24);
    return Size == Head->total;
}

int rdch_live_read(struct rdch_live_row *Row, const rdch_u8 *Bytes, rdch_u32 Size, unsigned Index)
{
    struct rdch_live_head head;
    const rdch_u8 *in, *c;
    rdch_u32 entry, fixed, contact;
    rdch_u16 count;
    unsigned i;

    zero(Row, sizeof(*Row));
    if (!rdch_live_head(&head, Bytes, Size) || Index >= head.count) return 0;
    entry = get16(Bytes + 8);
    fixed = get16(Bytes + 14);
    contact = get16(Bytes + 16);
    in = Bytes + get16(Bytes + 2) + entry * Index;
    count = get16(in + 10);
    if (!get32(in) || !get32(in + 4) || !known_kind(get16(in + 8)) ||
        count > (entry - fixed) / contact) return 0;
    if (count > RDCH_LV_CONTACTS) count = RDCH_LV_CONTACTS;
    Row->id = get32(in);
    Row->generation = get32(in + 4);
    Row->kind = get16(in + 8);
    Row->contacts = count;
    Row->flags = get32(in + 12);
    Row->fingers = get16(in + 16);
    Row->max_contacts = get16(in + 18);
    Row->hw_buttons = get32(in + 20);
    Row->sent_buttons = get32(in + 24);
    Row->events = get32(in + 28);
    Row->age_ms = get32(in + 32);
    Row->touches = get32(in + 36);
    Row->lifts = get32(in + 40);
    for (i = 0; i < 5; i++) Row->presses[i] = get16(in + 44 + 2 * i);
    Row->gesture = get16(in + 54);
    Row->gesture_seq = get16(in + 56);
    Row->pressure_max = get16(in + 58);
    Row->width_mm10 = get16(in + 60);
    Row->height_mm10 = get16(in + 62);
    Row->x_min = (rdch_i32)get32(in + 64);
    Row->x_max = (rdch_i32)get32(in + 68);
    Row->y_min = (rdch_i32)get32(in + 72);
    Row->y_max = (rdch_i32)get32(in + 76);
    Row->dx = (rdch_i32)get32(in + 80);
    Row->dy = (rdch_i32)get32(in + 84);
    Row->sum_x = (rdch_i32)get32(in + 88);
    Row->sum_y = (rdch_i32)get32(in + 92);
    Row->wheel = (rdch_i32)get32(in + 96);
    Row->pan = (rdch_i32)get32(in + 100);
    for (i = 0; i < RDCH_LV_AXES; i++) Row->axes[i] = get16(in + 104 + 2 * i);
    Row->axis_mask = get16(in + 116);
    Row->pov = get16(in + 118);
    for (i = 0; i < count; i++) {
        c = in + fixed + i * contact;
        Row->c[i].x = (rdch_i32)get32(c);
        Row->c[i].y = (rdch_i32)get32(c + 4);
        Row->c[i].screen_x = get16(c + 8);
        Row->c[i].screen_y = get16(c + 10);
        Row->c[i].width = get16(c + 12);
        Row->c[i].height = get16(c + 14);
        Row->c[i].pressure = get16(c + 16);
        Row->c[i].id = get16(c + 18);
        Row->c[i].flags = get16(c + 20);
    }
    return 1;
}
