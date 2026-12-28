/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "rdchstat.h"

typedef rdch_u32 u32;
typedef rdch_u8 u8;
#define HID_PS2_DIAG 1
#define HID_SMB_DIAG 2
#include "../vxdslot.h"
#define HID_STATUS_PAD    (1U << RDCH_ST_KIND_PAD)
#define HID_STATUS_SCREEN (1U << RDCH_ST_KIND_SCREEN)
#define HID_STATUS_PEN    (1U << RDCH_ST_KIND_PEN)
#define HID_STATUS_STICK  (1U << RDCH_ST_KIND_STICK)
#define ERROR_NOT_SUPPORTED 50
#define ERROR_INVALID_PARAMETER 87
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_BUSY 170

static unsigned hid_snap_in_progress;
static int hid_snap_closed;
static u32 irq_save(void) { return 0; }
static void irq_restore(u32 f);
static int probe_busy;
static u32 nested_result, nested_written;
static int serial_serving = 1;
static int sertouch_serving(void) { return serial_serving; }
static u32 now_ms;
static u32 plat_ms(void) { return now_ms; }

/* The calibration producer fills its members of each row (tvxdcal.c). */
static void vxdcal_status(unsigned index, struct rdch_st_row *row)
{
    if (index == 2 + HID_STATUS_I2C_SLOTS && row->kind == RDCH_ST_KIND_SCREEN)
        row->fit_required = 1;
}

#include <vxdstatus.inc>

static void irq_restore(u32 f)
{
    u8 data[RDCH_ST_HEADER_SIZE];

    (void)f;
    if (probe_busy && hid_snap_in_progress) {
        probe_busy = 0;
        nested_written = 1;
        nested_result = hid_status_answer(data, sizeof(data), &nested_written);
    }
}

#define CHECK(test, label) do { if (!(test)) { puts(label); return 1; } } while (0)

int main(void)
{
    u8 data[RDCH_ST_MAX_BLOCK];
    u8 *row = data + RDCH_ST_HEADER_SIZE;
    u32 written, original;
    unsigned slot;

    CHECK(hid_status_available(), "missing cap without rows");
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          written == RDCH_ST_HEADER_SIZE && !rdch_get16(data + 10) &&
          rdch_get16(data + 8) == (RDCH_ST_F_STATUS | RDCH_ST_F_CAPTURE_ABI),
          "missing empty Status reply or its capture flag");
    hid_status_pad_start(HID_PS2_DIAG);
    hid_status_pad_start(HID_SMB_DIAG);
    slot = hid_status_i2c_start(HID_STATUS_SCREEN | HID_STATUS_PEN);
    CHECK(hid_status_available(), "missing cap with live rows");
    CHECK(hid_status_answer(data, RDCH_ST_HEADER_SIZE - 1, &written) ==
          ERROR_INSUFFICIENT_BUFFER && !written, "subheader buffer accepted");
    CHECK(!hid_status_answer(data, RDCH_ST_HEADER_SIZE, &written) &&
          written == RDCH_ST_HEADER_SIZE && (rdch_get16(data + 8) & RDCH_ST_F_OVERFLOW),
          "missing short-buffer overflow flag");
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get16(data + 10) == 4 &&
          rdch_get32(row) == 1 && rdch_get32(row + RDCH_ST_ENTRY_SIZE) == 2 &&
          rdch_get16(row + 2 * RDCH_ST_ENTRY_SIZE + 8) == RDCH_ST_KIND_SCREEN &&
          rdch_get16(row + 3 * RDCH_ST_ENTRY_SIZE + 8) == RDCH_ST_KIND_PEN,
          "missing owned collection");
    probe_busy = 1;
    CHECK(!hid_status_answer(data, sizeof(data), &written) && !probe_busy &&
          nested_result == ERROR_BUSY && !nested_written && !hid_snap_in_progress,
          "nested Status copy accepted");
    row += 2 * RDCH_ST_ENTRY_SIZE;
    original = rdch_get32(row + 4);
    hid_status_i2c_restart(slot);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get32(row + 4) != original, "generation reused on restart or replug");
    original = rdch_get32(row + 4);
    hid_status_i2c_stop(slot);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get16(data + 10) == 2, "stale row after stop");
    CHECK(hid_status_i2c_start(HID_STATUS_PAD) == slot &&
          !hid_status_answer(data, sizeof(data), &written) &&
          rdch_get32(row + 4) != original, "generation reused on restart or replug");
    hid_status_i2c_stop(slot);
    {
        /* Every I2C slot has its own place in an array of the I2C size. */
        unsigned slots[HID_STATUS_I2C_SLOTS], i;
        for (i = 0; i < HID_STATUS_I2C_SLOTS; ++i) {
            slots[i] = hid_status_i2c_start(HID_STATUS_SCREEN);
            CHECK(slots[i] && HID_STATUS_I2C_LOCAL(slots[i]) == i, "I2C slot place");
        }
        CHECK(!hid_status_i2c_start(HID_STATUS_SCREEN), "I2C slot beyond the table");
        for (i = 0; i < HID_STATUS_I2C_SLOTS; ++i) hid_status_i2c_stop(slots[i]);
    }
    hid_status_pad_stop(HID_PS2_DIAG);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get16(data + 10) == 1 &&
          rdch_get32(data + RDCH_ST_HEADER_SIZE) == 2, "stale pad row after stop");
    hid_status_pad_stop(HID_SMB_DIAG);
    CHECK(hid_status_available() && !hid_status_answer(data, sizeof(data), &written) &&
          written == RDCH_ST_HEADER_SIZE && !rdch_get16(data + 10), "last pad row retained");
    row = data + RDCH_ST_HEADER_SIZE;
    hid_status_serial_start();
    hid_status_serial_activity(0, 1);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get16(data + 10) == 1 && rdch_get32(row) == 7 &&
          rdch_get32(row + 4) && rdch_get16(row + 8) == RDCH_ST_KIND_SCREEN &&
          rdch_get32(row + 12) == (RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED |
                                  RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING),
          "missing serial screen after start");
    original = rdch_get32(row + 4);
    serial_serving = 0;
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          written == RDCH_ST_HEADER_SIZE && !rdch_get16(data + 10),
          "serial screen shown while not served");
    serial_serving = 1;
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get16(data + 10) == 1 && rdch_get32(row + 4) == original,
          "serial screen lost after serving resumes");
    hid_status_serial_activity(1, 1);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get32(row + 12) == (RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED |
                                  RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_CALIBRATING) &&
          rdch_get32(row + 16) == RDCH_ST_R_CAPTURE, "missing serial capture state");
    hid_status_serial_stop();
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          written == RDCH_ST_HEADER_SIZE && !rdch_get16(data + 10),
          "stale serial screen after stop");
    hid_status_serial_start();
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get16(data + 10) == 1 && rdch_get32(row + 4) != original &&
          !(rdch_get32(row + 12) & RDCH_ST_S_TOUCHING), "stale serial state after restart");
    hid_status_serial_stop();

    /* Record 0013, section 14: the pad's stick shares its ID and generation. */
    hid_status_pad_start(HID_PS2_DIAG);
    hid_status_stick_found(HID_PS2_DIAG);
    row = data + RDCH_ST_HEADER_SIZE;
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get16(data + 10) == 2 && rdch_get32(row) == 1 &&
          rdch_get16(row + 8) == RDCH_ST_KIND_PAD &&
          rdch_get32(row + RDCH_ST_ENTRY_SIZE) == 1 &&
          rdch_get16(row + RDCH_ST_ENTRY_SIZE + 8) == RDCH_ST_KIND_STICK &&
          rdch_get32(row + 4) == rdch_get32(row + RDCH_ST_ENTRY_SIZE + 4),
          "stick missing beside its pad");
    CHECK(!(rdch_get32(row + RDCH_ST_ENTRY_SIZE + 12) & RDCH_ST_S_TOUCHING),
          "stick touching without motion");
    now_ms = 1000;
    hid_status_stick_activity(HID_PS2_DIAG);
    now_ms = 1299;
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          (rdch_get32(row + RDCH_ST_ENTRY_SIZE + 12) & RDCH_ST_S_TOUCHING) &&
          !(rdch_get32(row + 12) & RDCH_ST_S_TOUCHING), "stick motion not shown");
    now_ms = 1300;
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          !(rdch_get32(row + RDCH_ST_ENTRY_SIZE + 12) & RDCH_ST_S_TOUCHING),
          "stick active window");
    /* A frame stamped after the reader's clock still counts. */
    now_ms = 5000;
    hid_status_stick_activity(HID_PS2_DIAG);
    now_ms = 4990;
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          (rdch_get32(row + RDCH_ST_ENTRY_SIZE + 12) & RDCH_ST_S_TOUCHING),
          "stick frame newer than the read");
    /* A restart forgets the stamp. */
    hid_status_pad_start(HID_PS2_DIAG);
    hid_status_stick_found(HID_PS2_DIAG);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          !(rdch_get32(row + RDCH_ST_ENTRY_SIZE + 12) & RDCH_ST_S_TOUCHING),
          "stick kept its stamp over a restart");
    /* A stamp half the clock range old must not look new again. */
    now_ms = 6000;
    hid_status_stick_activity(HID_PS2_DIAG);
    now_ms = 6000 + 0x80000000UL;
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          !(rdch_get32(row + RDCH_ST_ENTRY_SIZE + 12) & RDCH_ST_S_TOUCHING),
          "stick revived by a wrapped clock");
    now_ms = 6000;
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          !(rdch_get32(row + RDCH_ST_ENTRY_SIZE + 12) & RDCH_ST_S_TOUCHING),
          "stick revived by a wrapped clock");
    hid_status_pad_stop(HID_PS2_DIAG);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          !rdch_get16(data + 10), "stick row kept after stop");
    hid_status_stick_found(HID_PS2_DIAG);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          !rdch_get16(data + 10), "stick without its pad");
    hid_status_stick_start(HID_PS2_DIAG);
    CHECK(!hid_status_answer(data, sizeof(data), &written) &&
          rdch_get16(data + 10) == 1 && rdch_get32(row) == 1 &&
          rdch_get16(row + 8) == RDCH_ST_KIND_STICK, "stick reported as pad");
    hid_status_pad_stop(HID_PS2_DIAG);

    hid_snap_closed = 1;
    CHECK(!hid_status_available(), "cap accepted after admission closed");
    CHECK(hid_status_answer(data, sizeof(data), &written) == ERROR_NOT_SUPPORTED &&
          !written, "stale endpoint accepted");
    puts("VxD Status slot and buffer checks passed");
    {
        unsigned n, found = 0, serial = 2 + HID_STATUS_I2C_SLOTS;
        u32 generation;

        hid_snap_closed = 0;
        hid_status_serial_start();
        generation = hid_status_generation(serial);
        hid_status_serial_start();
        CHECK(hid_status_generation(serial) == generation + 1 &&
              !hid_status_generation(serial + 1), "wrong Status generation");
        CHECK(!hid_status_answer(data, sizeof(data), &written), "missing calibration reply");
        for (n = 0; n < rdch_get16(data + 10); ++n) {
            u8 *r = data + RDCH_ST_HEADER_SIZE + n * RDCH_ST_ENTRY_SIZE;
            if (rdch_get32(r) == serial + 1) found = r[20];
        }
        CHECK(found == 1, "calibration members missing from the row");
    }
    return 0;
}
