/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Record 0047, section 5: the rows of Status with what each module knows of
 * its device, then the mice and keyboards. The memory is taken for one answer;
 * it would be 13 KB of locked memory otherwise. */
struct hid_live_work {
    struct rdch_live_row rows[RDCH_LV_MAX_ROWS + 1];
    u8 block[RDCH_LV_MAX_BLOCK];
};

rdch_u32 hid_live_answer(u8 *out, rdch_u32 capacity, rdch_u32 *written)
{
    static struct rdch_st_row status[HID_STATUS_ROWS];  /* with interrupts off */
    struct hid_live_work *w;
    unsigned i, count, n = 0;
    u32 f, used, now = plat_ms();

    if (written) *written = 0;
    if (!out || capacity < RDCH_LV_HEADER_SIZE) return ERROR_INSUFFICIENT_BUFFER;
    w = vmm_heap_alloc(sizeof(*w));
    if (!w) return ERROR_NOT_ENOUGH_MEMORY;
    f = irq_save();
    if (hid_snap_closed) {
        irq_restore(f);
        vmm_heap_free(w);
        return ERROR_NOT_SUPPORTED;
    }
    ++hid_snap_in_progress;
    /* One session has the console here. */
    rdch_live_ask(&rdch_live, now, 1);
    count = hid_status_rows(status, now);
    for (i = 0; i < count && n <= RDCH_LV_MAX_ROWS; ++i) {
        const struct rdch_st_row *st = &status[i];
        struct rdch_live_row *row = &w->rows[n++];
        int active = (st->state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE)) != 0;

        rdch_live_row(row, st->id, st->generation, st->kind, (st->state & RDCH_ST_S_ENABLED) != 0);
        if (st->state & RDCH_ST_S_CALIBRATING) row->flags |= RDCH_LV_S_BUSY;
        else if (st->id == 1) ps2_live(row, active, now);
        else if (st->id == 2) smbtp_live(row, active, now);
        else if (st->id == HID_STATUS_SERIAL + 1) sertouch_live(row, active, now);
        else hi2c_live(st->id, row, active, now);
    }
    if (n <= RDCH_LV_MAX_ROWS) n += ps2_live_mouse(&w->rows[n], now);
    if (n <= RDCH_LV_MAX_ROWS) n += hi2c_live_more(&w->rows[n], RDCH_LV_MAX_ROWS + 1 - n, now);
    irq_restore(f);
    used = rdch_live_answer(w->rows, n, &rdch_live, now, w->block, capacity);
    memcpy(out, w->block, used);
    if (written) *written = used;
    vmm_heap_free(w);
    f = irq_save();
    --hid_snap_in_progress;
    irq_restore(f);
    return 0;
}

/* Record 0048: the settings read again, one request at a time. */
rdch_u32 hid_reload_answer(rdch_u8 *out, rdch_u32 capacity, rdch_u32 *written)
{
    static u8 busy;
    static struct rdch_reload r;
    static struct rdch_st_row rows[HID_STATUS_ROWS];
    unsigned i, count;
    rdch_u32 f, result, state = 0, used;

    if (written) *written = 0;
    if (!out || capacity < RDCH_RL_HEADER_SIZE) return ERROR_INSUFFICIENT_BUFFER;
    f = irq_save();
    if (busy || hid_snap_closed) {
        irq_restore(f);
        return hid_snap_closed ? ERROR_NOT_SUPPORTED : ERROR_BUSY;
    }
    busy = 1;
    ++hid_snap_in_progress;
    count = hid_status_rows(rows, plat_ms());
    for (i = 0; i < count; i++) state |= rows[i].state;
    irq_restore(f);
    /* A calibration keeps its lease. */
    result = (state & RDCH_ST_S_CALIBRATING) ? ERROR_BUSY : hid_reload_read(&r);
    if (!result) {
        if (((r.took & RDCH_RL_G_STICK) && (ps2tp_scroll_waits() || ps2_stick_held() || smbtp_stick_held())) || ((r.took & RDCH_RL_G_PAD) && (ptp_settings_wait() || ps2tp_edge_held())))
            r.flags |= RDCH_RL_F_LATER;
        used = rdch_reload_answer(&r, out, capacity);
        if (written) *written = used;
    }
    f = irq_save();
    busy = 0;
    --hid_snap_in_progress;
    irq_restore(f);
    return result;
}
