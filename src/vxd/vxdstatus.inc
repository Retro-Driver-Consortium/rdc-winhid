/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Record 0013 section 3. Slot zero and one are PS/2 and SMBus.
 * The interrupt lock orders slot changes with DIOC snapshots. */
#define HID_STATUS_SERIAL (HID_STATUS_I2C_FIRST + HID_STATUS_I2C_SLOTS)
#define HID_STATUS_SLOTS (HID_STATUS_SERIAL + 1)
/* A pad slot can carry its stick; an I2C slot a screen and a pen; the serial slot one screen. */
#define HID_STATUS_ROWS (2 * HID_STATUS_SERIAL + 1)
/* Record 0013, section 14.1: a stick sends nothing at rest. */
#define HID_STATUS_STICK_MS 300
#define HID_STATUS_STICK_AHEAD_MS 1000

static struct hid_status_slot {
    u32 generation;
    unsigned kinds;
    u32 state, reason;
    u32 activity[RDCH_ST_KIND_PEN + 1];
    u32 stick_ms;
    u8 stick_seen;
} hid_status_slots[HID_STATUS_SLOTS];
static struct rdch_st_state hid_status;

static void hid_status_start(unsigned index, unsigned kinds)
{
    struct hid_status_slot *slot = &hid_status_slots[index];

    if (!++slot->generation) ++slot->generation;
    slot->kinds = kinds;
    slot->state = RDCH_ST_S_ENABLED;
    slot->reason = 0;
    memset(slot->activity, 0, sizeof(slot->activity));
    slot->stick_seen = 0;
}

u32 hid_status_generation(unsigned index)
{
    return index < HID_STATUS_SLOTS ? hid_status_slots[index].generation : 0;
}

int hid_status_available(void)
{
    u32 f = irq_save();
    int available = !hid_snap_closed;
    irq_restore(f);
    return available;
}

void hid_status_pad_start(unsigned function)
{
    u32 f = irq_save();
    hid_status_start(function == HID_PS2_DIAG ? 0 : 1, HID_STATUS_PAD);
    irq_restore(f);
}

void hid_status_stick_found(unsigned function)
{
    u32 f = irq_save();
    struct hid_status_slot *slot = &hid_status_slots[function == HID_PS2_DIAG ? 0 : 1];
    /* The stick joins the pad's generation; it is not a restart. */
    if (slot->kinds) slot->kinds |= HID_STATUS_STICK;
    irq_restore(f);
}

void hid_status_stick_lost(unsigned function)
{
    u32 f = irq_save();
    hid_status_slots[function == HID_PS2_DIAG ? 0 : 1].kinds &= ~HID_STATUS_STICK;
    hid_status_slots[function == HID_PS2_DIAG ? 0 : 1].stick_seen = 0;  /* no use outlasts it */
    irq_restore(f);
}

void hid_status_stick_start(unsigned function)
{
    u32 f = irq_save();
    hid_status_start(function == HID_PS2_DIAG ? 0 : 1, HID_STATUS_STICK);
    irq_restore(f);
}

void hid_status_stick_activity(unsigned function)
{
    u32 now = plat_ms(), f = irq_save();
    struct hid_status_slot *slot = &hid_status_slots[function == HID_PS2_DIAG ? 0 : 1];
    slot->stick_ms = now;
    slot->stick_seen = 1;
    irq_restore(f);
}

void hid_status_pad_stop(unsigned function)
{
    u32 f = irq_save();
    hid_status_slots[function == HID_PS2_DIAG ? 0 : 1].kinds = 0;
    irq_restore(f);
}

void hid_status_pad_activity(unsigned function, int touching)
{
    u32 f = irq_save();
    hid_status_slots[function == HID_PS2_DIAG ? 0 : 1].activity[RDCH_ST_KIND_PAD] =
        RDCH_ST_S_ACTIVITY_AVAILABLE | (touching ? RDCH_ST_S_TOUCHING : 0);
    irq_restore(f);
}

void hid_status_serial_start(void)
{
    u32 f = irq_save();
    hid_status_start(HID_STATUS_SERIAL, HID_STATUS_SCREEN);
    irq_restore(f);
}

void hid_status_serial_stop(void)
{
    u32 f = irq_save();
    hid_status_slots[HID_STATUS_SERIAL].kinds = 0;
    irq_restore(f);
}

/* The serial screen has a row only while its port is served; turning
 * the screen off in the settings closes the port and removes the row. */
void hid_status_serial_activity(int calibrating, int touching)
{
    u32 f = irq_save();
    struct hid_status_slot *s = &hid_status_slots[HID_STATUS_SERIAL];

    s->state = RDCH_ST_S_ENABLED | (calibrating ? RDCH_ST_S_CALIBRATING : 0);
    s->reason = calibrating ? RDCH_ST_R_CAPTURE : 0;
    s->activity[RDCH_ST_KIND_SCREEN] = RDCH_ST_S_ACTIVITY_AVAILABLE |
        (!calibrating && touching ? RDCH_ST_S_TOUCHING : 0);
    irq_restore(f);
}

unsigned hid_status_i2c_start(unsigned kinds)
{
    unsigned i;
    if (kinds) {
        for (i = HID_STATUS_I2C_FIRST; i < HID_STATUS_SERIAL; ++i) {
            if (!hid_status_slots[i].kinds) {
                hid_status_start(i, kinds);
                return i + 1;
            }
        }
    }
    return 0;
}

void hid_status_i2c_stop(unsigned slot)
{
    if (slot) hid_status_slots[slot - 1].kinds = 0;
}

void hid_status_i2c_restart(unsigned slot)
{
    if (slot) hid_status_start(slot - 1, hid_status_slots[slot - 1].kinds);
}

void hid_status_i2c_activity(unsigned slot, u32 pad, u32 screen, u32 pen)
{
    struct hid_status_slot *s;
    if (!slot) return;
    s = &hid_status_slots[slot - 1];
    s->activity[RDCH_ST_KIND_PAD] = pad;
    s->activity[RDCH_ST_KIND_SCREEN] = screen;
    s->activity[RDCH_ST_KIND_PEN] = pen;
}

/* With interrupts off. */
static unsigned hid_status_rows(struct rdch_st_row *rows, u32 now)
{
    unsigned i, kind, count = 0;

    for (i = 0; i < HID_STATUS_SLOTS; ++i) {
        struct hid_status_slot *s = &hid_status_slots[i];
        /* A frame can land after the clock read; an expired stamp is
           forgotten so a wrapped clock cannot revive it. */
        int fresh = s->stick_seen && (now - s->stick_ms < HID_STATUS_STICK_MS ||
                                      s->stick_ms - now < HID_STATUS_STICK_AHEAD_MS);
        if (!fresh)
            s->stick_seen = 0;
        /* A suspended poll keeps the port open but serves no input. */
        if (i == HID_STATUS_SERIAL && !sertouch_serving()) continue;
        for (kind = RDCH_ST_KIND_PAD; kind <= RDCH_ST_KIND_LAST; ++kind) {
            struct rdch_st_row *row;
            if (kind == RDCH_ST_KIND_REFUSAL || !(s->kinds & (1U << kind))) continue;
            row = &rows[count++];
            memset(row, 0, sizeof(*row));
            row->id = i + 1;
            row->generation = s->generation;
            row->kind = (rdch_u16)kind;
            row->state = RDCH_ST_S_PRESENT | s->state;
            row->reason = s->reason;
            /* The activity table ends at the pen; a stick has its window. */
            if (kind == RDCH_ST_KIND_STICK)
                row->state |= RDCH_ST_S_ACTIVITY_AVAILABLE |
                              (fresh ? RDCH_ST_S_TOUCHING : 0);
            else
                row->state |= s->activity[kind];
            if (!(row->state & RDCH_ST_S_ACTIVITY_AVAILABLE))
                row->reason |= RDCH_ST_R_ACTIVITY_UNAVAILABLE;
            vxdcal_status(i, row);
        }
    }
    return count;
}

static u32 hid_status_answer(u8 *out, u32 capacity, u32 *written)
{
    static struct rdch_st_row rows[HID_STATUS_ROWS];
    static u8 block[RDCH_ST_HEADER_SIZE + HID_STATUS_ROWS * RDCH_ST_ENTRY_SIZE];
    static int copying;
    unsigned count;
    u32 f, used, now = plat_ms();

    if (written) *written = 0;
    f = irq_save();
    if (hid_snap_closed) {
        irq_restore(f);
        return ERROR_NOT_SUPPORTED;
    }
    if (!out || capacity < RDCH_ST_HEADER_SIZE) {
        irq_restore(f);
        return ERROR_INSUFFICIENT_BUFFER;
    }
    if (copying) {
        irq_restore(f);
        return ERROR_BUSY;
    }
    count = hid_status_rows(rows, now);
    /* A client offers capture, Save and Reset only when the reply says this
     * image has them: the serial client asks nothing else. */
    if (!hid_status.revision) rdch_st_init(&hid_status, RDCH_ST_F_CAPTURE_ABI);
    if (rdch_st_update(&hid_status, rows, count)) {
        irq_restore(f);
        return ERROR_INVALID_PARAMETER;
    }
    used = rdch_st_answer(&hid_status, 1, block, capacity);
    /* Keep the encoded snapshot pinned while copying to caller memory. */
    copying = 1;
    ++hid_snap_in_progress;
    irq_restore(f);
    if (used < rdch_get16(block + 4)) block[8] |= RDCH_ST_F_OVERFLOW;
    memcpy(out, block, used);
    if (written) *written = used;
    f = irq_save();
    --hid_snap_in_progress;
    copying = 0;
    irq_restore(f);
    return 0;
}
