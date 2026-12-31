/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Live data of RDCHID.VXD (record 0047, vxdlive.inc) over the rows of
 * vxdstatus.inc; the modules are stand-ins here. Built with altered copies by
 * status-mutants.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdchstat.h"
#include "rdchlive.h"
#include "rdchreload.h"

typedef rdch_u32 u32;
typedef rdch_u8 u8;
#define HID_LIVE
#define HID_PS2_DIAG 1
#define HID_SMB_DIAG 2
#include "../vxdslot.h"
#include "../vxdlive.h"
#define HID_STATUS_PAD    (1U << RDCH_ST_KIND_PAD)
#define HID_STATUS_SCREEN (1U << RDCH_ST_KIND_SCREEN)
#define HID_STATUS_PEN    (1U << RDCH_ST_KIND_PEN)
#define HID_STATUS_STICK  (1U << RDCH_ST_KIND_STICK)
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_NOT_SUPPORTED 50
#define ERROR_INVALID_PARAMETER 87
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_BUSY 170

static unsigned hid_snap_in_progress;
static int hid_snap_closed;
static int off, heap, no_heap, calibrating, mice, serial_serving = 1;
static u32 now_ms = 1000;
static u32 irq_save(void) { return (u32)off++; }
static void irq_restore(u32 f) { off = (int)f; }
static int sertouch_serving(void) { return serial_serving; }
static u32 plat_ms(void) { return now_ms; }
static void *vmm_heap_alloc(u32 n) { if (no_heap) return NULL; ++heap; return malloc(n); }
static void vmm_heap_free(void *p) { --heap; free(p); }
static void vxdcal_status(unsigned index, struct rdch_st_row *row)
{
    if (calibrating && index == 2 + HID_STATUS_I2C_SLOTS) row->state |= RDCH_ST_S_CALIBRATING;
}

/* Who was asked for the row, and that no interrupt can come between. */
static void ask(struct rdch_live_row *row, int who, int active)
{
    row->hw_buttons = (rdch_u32)who;
    row->sent_buttons = (rdch_u32)active;
    row->events = (rdch_u32)(off != 0);
}
void ps2_live(struct rdch_live_row *row, int active, rdch_u32 now) { (void)now; ask(row, 1, active); }
void smbtp_live(struct rdch_live_row *row, int active, rdch_u32 now) { (void)now; ask(row, 2, active); }
void hi2c_live(unsigned slot, struct rdch_live_row *row, int active, rdch_u32 now)
{
    (void)now;
    ask(row, 100 + (int)slot, active);
}
void sertouch_live(struct rdch_live_row *row, int active, rdch_u32 now) { (void)now; ask(row, 3, active); }
unsigned ps2_live_mouse(struct rdch_live_row *row, rdch_u32 now)
{
    (void)now;
    if (!mice) return 0;
    rdch_live_row(row, RDCH_LV_ID_MOUSE, 1, RDCH_LV_KIND_MOUSE, 1);
    return 1;
}
unsigned hi2c_live_more(struct rdch_live_row *rows, unsigned max, rdch_u32 now)
{
    unsigned n;

    (void)now;
    for (n = 0; n < max && (int)n < mice; ++n) rdch_live_row(&rows[n], RDCH_LV_ID_KEYBOARD + 1 + n, 1, RDCH_LV_KIND_KEYBOARD, 1);
    return n;
}

/* Record 0048: platvxd.c's part, and the stick's. */
static int reload_error, reload_changed, scroll_waits, reload_calls;
static rdch_u32 reload_took = RDCH_RL_G_PAD | RDCH_RL_G_STICK;
rdch_u32 hid_reload_read(struct rdch_reload *r)
{
    ++reload_calls;
    rdch_reload_init(r, RDCH_RL_G_PAD);
    r->changed = (rdch_u16)reload_changed;
    if (reload_changed) r->took = reload_took;
    rdch_reload_wait(r, "StickSpeed", 0, RDCH_RL_WAIT_RESTART);
    return (rdch_u32)reload_error;
}
int ps2tp_scroll_waits(void) { return scroll_waits == 1; }
int ps2_stick_held(void) { return scroll_waits == 2; }
int smbtp_stick_held(void) { return scroll_waits == 3; }
static int pad_waits, edge_held;
int ps2tp_edge_held(void) { return edge_held; }
int ptp_settings_wait(void) { return pad_waits; }

#include <vxdstatus.inc>
#include <vxdlive.inc>

#define CHECK(test, label) do { if (!(test)) { puts(label); return 1; } } while (0)

static u8 block[RDCH_LV_MAX_BLOCK + 1];
static struct rdch_live_head head;
static struct rdch_live_row row[RDCH_LV_MAX_ROWS];

static int read_rows(void)
{
    u32 written = 0;
    unsigned i;

    memset(block, 0xA5, sizeof(block));
    if (hid_live_answer(block, RDCH_LV_MAX_BLOCK, &written) || !rdch_live_head(&head, block, written) ||
        block[written] != 0xA5 || off || heap || hid_snap_in_progress) return -1;
    for (i = 0; i < head.count; ++i)
        if (!rdch_live_read(&row[i], block, written, i)) return -1;
    return head.count;
}

int main(void)
{
    u32 written = 9;
    unsigned slot, i;

    CHECK(hid_live_answer(block, RDCH_LV_HEADER_SIZE - 1, &written) == ERROR_INSUFFICIENT_BUFFER && !written, "live: buffer below the header");
    CHECK(hid_live_answer(NULL, sizeof(block), &written) == ERROR_INSUFFICIENT_BUFFER, "live: no buffer");
    no_heap = 1;
    CHECK(hid_live_answer(block, sizeof(block), &written) == ERROR_NOT_ENOUGH_MEMORY && !written, "live: no memory");
    no_heap = 0;
    hid_snap_closed = 1;
    CHECK(hid_live_answer(block, sizeof(block), &written) == ERROR_NOT_SUPPORTED && !heap && !off, "live: a closed driver");
    hid_snap_closed = 0;
    CHECK(!rdch_live.on, "live: a refused request collects nothing");
    CHECK(read_rows() == 0 && head.period && rdch_live.on, "live: no device");
    hid_status_pad_start(HID_PS2_DIAG);
    hid_status_stick_found(HID_PS2_DIAG);
    hid_status_pad_start(HID_SMB_DIAG);
    slot = hid_status_i2c_start(HID_STATUS_SCREEN | HID_STATUS_PEN);
    hid_status_serial_start();
    CHECK(read_rows() == 6, "live: a row for each of Status");
    CHECK(row[0].id == 1 && row[0].kind == RDCH_LV_KIND_PAD && row[0].hw_buttons == 1 &&
          row[1].id == 1 && row[1].kind == RDCH_LV_KIND_STICK && row[1].hw_buttons == 1 &&
          row[2].id == 2 && row[2].hw_buttons == 2, "live: PS/2 and SMBus rows by their modules");
    CHECK(row[3].id == slot && row[3].kind == RDCH_LV_KIND_SCREEN && row[3].hw_buttons == 100 + slot &&
          row[4].id == slot && row[4].kind == RDCH_LV_KIND_PEN && row[4].hw_buttons == 100 + slot, "live: the I2C device by its slot");
    CHECK(row[5].kind == RDCH_LV_KIND_SCREEN && row[5].hw_buttons == 3, "live: the serial screen by its module");
    for (i = 0; i < 6; ++i) CHECK(row[i].events && (row[i].flags & RDCH_LV_S_ENABLED), "live: rows are read with interrupts off");
    CHECK(!row[4].sent_buttons, "live: a device at rest");
    hid_status_i2c_activity(slot, 0, 0, RDCH_ST_S_PEN_IN_RANGE);
    CHECK(read_rows() == 6 && row[4].sent_buttons && !row[3].sent_buttons, "live: a pen in range is active");
    calibrating = 1;
    CHECK(read_rows() == 6 && (row[5].flags & RDCH_LV_S_BUSY) && !row[5].hw_buttons && row[0].hw_buttons == 1, "live: a calibration has the screen");
    calibrating = 0;
    mice = 2;
    CHECK(read_rows() == 9 && row[6].kind == RDCH_LV_KIND_MOUSE && row[8].kind == RDCH_LV_KIND_KEYBOARD, "live: mice and keyboards after them");
    mice = 200;
    CHECK(read_rows() == RDCH_LV_MAX_ROWS && (head.flags & RDCH_LV_F_OVERFLOW), "live: more devices than rows");
    {
        u8 status[2][RDCH_ST_MAX_BLOCK];
        u32 n[2];

        CHECK(!hid_status_answer(status[0], RDCH_ST_MAX_BLOCK, &n[0]) && read_rows() == RDCH_LV_MAX_ROWS &&
              !hid_status_answer(status[1], RDCH_ST_MAX_BLOCK, &n[1]) && n[0] == n[1] &&
              !memcmp(status[0], status[1], n[0]), "live: Status is the same after it");
    }
    {
        static u8 answer[RDCH_RL_MAX_BLOCK];
        struct rdch_reload_head h;
        char name[RDCH_RL_NAME_SIZE];
        u32 n = 9;

        CHECK(hid_reload_answer(answer, RDCH_RL_HEADER_SIZE - 1, &n) == ERROR_INSUFFICIENT_BUFFER && !n && !reload_calls,
              "reload: buffer below the header");
        calibrating = 1;
        CHECK(hid_reload_answer(answer, sizeof(answer), &n) == ERROR_BUSY && !n && !reload_calls,
              "reload: a calibration keeps its lease");
        calibrating = 0;
        CHECK(!hid_reload_answer(answer, sizeof(answer), &n) && rdch_reload_head(&h, answer, n) && h.waiting == 1 &&
              !(h.flags & RDCH_RL_F_LATER) && rdch_reload_read(name, answer, n, 0) == RDCH_RL_WAIT_RESTART,
              "reload: one after the other");
        reload_changed = 2;
        hid_status_i2c_activity(slot, 0, 0, 0);
        hid_status_pad_activity(HID_PS2_DIAG, 0);
        for (scroll_waits = 1; scroll_waits < 4; scroll_waits++)
            CHECK(!hid_reload_answer(answer, sizeof(answer), &n) && rdch_reload_head(&h, answer, n) && h.changed == 2 &&
                  (h.flags & RDCH_RL_F_LATER), "reload: the stick's button is held");
        scroll_waits = 0;
        pad_waits = 1;
        CHECK(!hid_reload_answer(answer, sizeof(answer), &n) && rdch_reload_head(&h, answer, n) && (h.flags & RDCH_RL_F_LATER),
              "reload: a drag is locked");
        pad_waits = 0;
        edge_held = 1;
        CHECK(!hid_reload_answer(answer, sizeof(answer), &n) && rdch_reload_head(&h, answer, n) && (h.flags & RDCH_RL_F_LATER),
              "reload: a finger scrolls at the edge");
        reload_took = RDCH_RL_G_START;
        CHECK(!hid_reload_answer(answer, sizeof(answer), &n) && rdch_reload_head(&h, answer, n) && h.changed && !(h.flags & RDCH_RL_F_LATER),
              "reload: another setting is in force");
        edge_held = 0;
        reload_error = 30;
        CHECK(hid_reload_answer(answer, sizeof(answer), &n) == 30 && !n, "reload: a failed read has no answer");
        reload_error = 0;
        hid_snap_closed = 1;
        CHECK(hid_reload_answer(answer, sizeof(answer), &n) == ERROR_NOT_SUPPORTED && !n, "reload: a closed driver");
        hid_snap_closed = 0;
        CHECK(!off && !hid_snap_in_progress, "reload: locks given back");
    }
    puts("RDCHID live rows passed");
    return 0;
}
