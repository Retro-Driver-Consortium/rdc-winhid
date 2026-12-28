/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "monstatus.h"
#include "rdchstat.h"
#include "rdchctl.h"

static void put_row(rdch_u8 *row, rdch_u32 id, unsigned kind, rdch_u32 state, unsigned caps)
{
    memset(row, 0, RDCH_ST_ENTRY_SIZE);
    rdch_put32(row, id);
    rdch_put32(row + 4, 1);
    rdch_put16(row + 8, kind);
    rdch_put32(row + 12, state);
    rdch_put16(row + 22, caps);
}

static unsigned block(rdch_u8 *b, unsigned count)
{
    unsigned size = RDCH_ST_HEADER_SIZE + count * RDCH_ST_ENTRY_SIZE;
    memset(b, 0, RDCH_ST_HEADER_SIZE);
    rdch_put16(b, RDCH_ST_VERSION);
    rdch_put16(b + 2, RDCH_ST_HEADER_SIZE);
    rdch_put16(b + 4, size);
    rdch_put16(b + 6, RDCH_ST_ENTRY_SIZE);
    rdch_put16(b + 8, RDCH_ST_F_STATUS);
    rdch_put16(b + 10, count);
    rdch_put32(b + 12, 1);
    return size;
}

/* The pad and the stick of one device, as its two rows. */
static unsigned used(struct mon_use *use, unsigned pad_bits, unsigned stick_bits)
{
    enum { ON = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED };
    rdch_u8 b[RDCH_ST_HEADER_SIZE + 2 * RDCH_ST_ENTRY_SIZE];
    rdch_u8 *r = b + RDCH_ST_HEADER_SIZE;
    unsigned rank = NO_DEVICE, size = block(b, 2);
    int present = 0, missing = 0, pad = 0, incomplete = 0;
    struct mon_kinds k;

    put_row(r, 1, RDCH_ST_KIND_PAD, ON | pad_bits, 0);
    put_row(r + RDCH_ST_ENTRY_SIZE, 1, RDCH_ST_KIND_STICK, ON | stick_bits, 0);
    memset(&k, 0, sizeof k);
    assert(mon_status_reply(b, size, &rank, &present, &missing, &pad, &incomplete, &k));
    return mon_in_use(use, k.active);
}

static void in_use(void)
{
    enum { T = RDCH_ST_S_TOUCHING };
    struct mon_use use;

    memset(&use, 0, sizeof use);
    assert(used(&use, T, 0) == RDCH_ST_KIND_PAD);
    assert(used(&use, 0, 0) == 0);
    assert(used(&use, 0, T) == RDCH_ST_KIND_STICK);
    assert(used(&use, 0, 0) == 0);
    /* The later start wins and stays; its end gives the other back. */
    assert(used(&use, T, 0) == RDCH_ST_KIND_PAD);
    assert(used(&use, T, T) == RDCH_ST_KIND_STICK);
    assert(used(&use, T, T) == RDCH_ST_KIND_STICK);
    assert(used(&use, T, 0) == RDCH_ST_KIND_PAD);
    assert(used(&use, 0, 0) == 0);
    assert(used(&use, 0, T) == RDCH_ST_KIND_STICK);
    assert(used(&use, T, T) == RDCH_ST_KIND_PAD);
    assert(used(&use, T, T) == RDCH_ST_KIND_PAD);
    assert(used(&use, 0, 0) == 0);
    /* Both within one read: the first in menu order. */
    assert(used(&use, T, T) == RDCH_ST_KIND_PAD);
    assert(used(&use, RDCH_ST_S_TOUCHING | RDCH_ST_S_CALIBRATING, 0) == 0);
    /* A pen in range is in use. */
    memset(&use, 0, sizeof use);
    assert(mon_in_use(&use, 1U << RDCH_ST_KIND_PEN) == RDCH_ST_KIND_PEN);
}

/* Record 0013, section 14.5. */
static void per_type(void)
{
    enum { ON = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED };
    rdch_u8 b[RDCH_ST_HEADER_SIZE + 4 * RDCH_ST_ENTRY_SIZE];
    rdch_u8 *r = b + RDCH_ST_HEADER_SIZE;
    unsigned rank = NO_DEVICE, size, kinds[4], last, kept;
    int present = 0, missing = 0, pad = 0, incomplete = 0;
    struct mon_kinds k;
    char tip[128];

    size = block(b, 4);
    put_row(r, 1, RDCH_ST_KIND_PAD, ON, 0);
    put_row(r + RDCH_ST_ENTRY_SIZE, 1, RDCH_ST_KIND_STICK, ON, 0);
    put_row(r + 2 * RDCH_ST_ENTRY_SIZE, 1, 9, ON | RDCH_ST_S_TOUCHING, 0xffff);
    put_row(r + 3 * RDCH_ST_ENTRY_SIZE, 2, RDCH_ST_KIND_PAD, ON, 0);
    memset(&k, 0, sizeof k);
    assert(mon_status_reply(b, size, &rank, &present, &missing, &pad, &incomplete, &k));
    /* The unknown kind counts as nothing, not even its touching bit. */
    assert(rank == READY && present && pad && !incomplete);
    assert(k.present[RDCH_ST_KIND_PAD] == 2 && k.present[RDCH_ST_KIND_STICK] == 1);
    assert(!k.touched && !k.capture);
    assert(mon_menu_kinds(&k, kinds) == 2 && kinds[0] == RDCH_ST_KIND_PAD &&
           kinds[1] == RDCH_ST_KIND_STICK);
    assert(!strcmp(mon_kind_label(RDCH_ST_KIND_STICK), "TrackPoint"));

    /* A ready stick alone reads as a pointing device in use. */
    size = block(b, 1);
    put_row(r, 1, RDCH_ST_KIND_STICK, ON, 0);
    rank = NO_DEVICE;
    pad = 0;
    assert(mon_status_reply(b, size, &rank, &present, &missing, &pad, &incomplete, NULL));
    assert(rank == READY && pad == 1);
    put_row(r, 1, RDCH_ST_KIND_STICK, ON | RDCH_ST_S_TOUCHING, 0);
    memset(&k, 0, sizeof k);
    assert(mon_status_reply(b, size, &rank, &present, &missing, &pad, &incomplete, &k));
    assert(rank == TOUCHING && k.touched == RDCH_ST_KIND_STICK);
    size = block(b, 4);
    put_row(r, 1, RDCH_ST_KIND_PAD, ON, 0);
    put_row(r + RDCH_ST_ENTRY_SIZE, 1, RDCH_ST_KIND_STICK, ON, 0);
    put_row(r + 2 * RDCH_ST_ENTRY_SIZE, 1, 9, ON | RDCH_ST_S_TOUCHING, 0xffff);
    put_row(r + 3 * RDCH_ST_ENTRY_SIZE, 2, RDCH_ST_KIND_PAD, ON, 0);

    /* A malformed unknown row refuses the whole reply. */
    rdch_put32(r + 2 * RDCH_ST_ENTRY_SIZE + 4, 0);
    memset(&k, 0, sizeof k);
    assert(!mon_status_reply(b, size, &rank, &present, &missing, &pad, &incomplete, &k));
    assert(!k.present[RDCH_ST_KIND_PAD]);

    /* Last used: the touched kind is kept while present and shown while ready. */
    memset(&k, 0, sizeof k);
    kept = 0;
    k.present[RDCH_ST_KIND_PAD] = k.ready[RDCH_ST_KIND_PAD] = 1;
    k.present[RDCH_ST_KIND_SCREEN] = k.ready[RDCH_ST_KIND_SCREEN] = 1;
    assert(mon_last_used(&kept, &k, 1) == RDCH_ST_KIND_PAD && !kept);
    k.touched = RDCH_ST_KIND_SCREEN;
    last = mon_last_used(&kept, &k, 1);
    assert(last == RDCH_ST_KIND_SCREEN && kept == RDCH_ST_KIND_SCREEN);
    k.touched = 0;
    assert(mon_last_used(&kept, &k, 1) == RDCH_ST_KIND_SCREEN);
    /* Present but disabled: kept, not shown. */
    k.ready[RDCH_ST_KIND_SCREEN] = 0;
    assert(mon_last_used(&kept, &k, 1) == RDCH_ST_KIND_PAD && kept == RDCH_ST_KIND_SCREEN);
    k.ready[RDCH_ST_KIND_SCREEN] = 1;
    assert(mon_last_used(&kept, &k, 1) == RDCH_ST_KIND_SCREEN);
    /* Gone: an incomplete census keeps it, a complete one forgets it. */
    k.present[RDCH_ST_KIND_SCREEN] = k.ready[RDCH_ST_KIND_SCREEN] = 0;
    assert(mon_last_used(&kept, &k, 0) == RDCH_ST_KIND_PAD && kept == RDCH_ST_KIND_SCREEN);
    assert(mon_last_used(&kept, &k, 1) == RDCH_ST_KIND_PAD && !kept);
    /* Nothing enabled: no kind is latched. */
    memset(&k, 0, sizeof k);
    k.present[RDCH_ST_KIND_PEN] = 1;
    k.present[RDCH_ST_KIND_STICK] = 1;
    assert(!mon_last_used(&kept, &k, 1) && !kept);
    k.ready[RDCH_ST_KIND_STICK] = 1;
    assert(mon_last_used(&kept, &k, 1) == RDCH_ST_KIND_STICK);

    /* Icon by kind at Ready; other ranks keep theirs. */
    assert(mon_icon(READY, RDCH_ST_KIND_PAD) == 207 && mon_icon(READY, RDCH_ST_KIND_STICK) == 208 &&
           mon_icon(READY, RDCH_ST_KIND_SCREEN) == 209 && mon_icon(READY, RDCH_ST_KIND_PEN) == 210);
    assert(mon_icon(READY, 0) == 203 && mon_icon(TOUCHING, RDCH_ST_KIND_PAD) == 211 &&
           mon_icon(TOUCHING, RDCH_ST_KIND_STICK) == 212 &&
           mon_icon(TOUCHING, RDCH_ST_KIND_SCREEN) == 213 &&
           mon_icon(PEN, RDCH_ST_KIND_PEN) == 214 && mon_icon(NO_DEVICE, 0) == 206);
    assert(mon_icon(TOUCHING, 0) == 201 && mon_icon(PEN, 0) == 201 &&
           mon_icon(DISABLED, RDCH_ST_KIND_PAD) == 204 && mon_icon(FAULT, RDCH_ST_KIND_PAD) == 205);

    /* Calibrate follows a screen or pen with capture. */
    size = block(b, 2);
    put_row(r, 3, RDCH_ST_KIND_SCREEN, ON, RDCH_ST_CAP_CAPTURE);
    put_row(r + RDCH_ST_ENTRY_SIZE, 3, RDCH_ST_KIND_PEN, ON, RDCH_ST_CAP_CAPTURE);
    memset(&k, 0, sizeof k);
    assert(mon_status_reply(b, size, &rank, &present, &missing, &pad, &incomplete, &k) &&
           mon_menu_calibrate(&k));
    put_row(r, 3, RDCH_ST_KIND_SCREEN, ON, 0);
    put_row(r + RDCH_ST_ENTRY_SIZE, 3, RDCH_ST_KIND_PEN, ON, 0);
    memset(&k, 0, sizeof k);
    assert(mon_status_reply(b, size, &rank, &present, &missing, &pad, &incomplete, &k) &&
           !mon_menu_calibrate(&k));
    /* A withheld reply shows no activity even if a producer sent it. */
    put_row(r, 3, RDCH_ST_KIND_SCREEN, ON | RDCH_ST_S_TOUCHING, 0);
    rdch_put16(b + 8, RDCH_ST_F_STATUS | RDCH_ST_F_WITHHELD);
    rank = NO_DEVICE;
    memset(&k, 0, sizeof k);
    assert(mon_status_reply(b, size, &rank, &present, &missing, &pad, &incomplete, &k) &&
           rank == READY && !k.touched);
    rdch_put16(b + 8, RDCH_ST_F_STATUS);

    /* Tooltip: the device line fits, or is cut with "..." below the state. */
    memset(&k, 0, sizeof k);
    k.present[RDCH_ST_KIND_PAD] = 2;
    k.present[RDCH_ST_KIND_STICK] = 1;
    k.present[RDCH_ST_KIND_SCREEN] = 1;
    mon_tip(tip, 128, "Keyboards and Pointing Devices (RDC)\nPad active", &k);
    assert(!strcmp(tip, "Keyboards and Pointing Devices (RDC)\nPad active\n"
                        "Touch pad (2), TrackPoint, Touch screen"));
    mon_tip(tip, 64, "Keyboards and Pointing Devices (RDC)\nPad active", &k);
    assert(strlen(tip) == 63 &&
           !strncmp(tip, "Keyboards and Pointing Devices (RDC)\nPad active\nTouch pad (2", 60) &&
           !strcmp(tip + 60, "..."));
    mon_tip(tip, 64, "Keyboards and Pointing Devices (RDC)\nIn use by another session", &k);
    assert(!strcmp(tip, "Keyboards and Pointing Devices (RDC)\nIn use by another session"));
    /* No room even for "...": the device line is left out, the state kept. */
    mon_tip(tip, 64, "Keyboards and Pointing Devices (RDC)\nSome sources unavailable", &k);
    assert(!strcmp(tip, "Keyboards and Pointing Devices (RDC)\nSome sources unavailable"));
    memset(&k, 0, sizeof k);
    mon_tip(tip, 64, "Keyboards and Pointing Devices (RDC)\nNo touch device", &k);
    assert(!strcmp(tip, "Keyboards and Pointing Devices (RDC)\nNo touch device"));
    /* The tray tooltip is one line within the 63 characters of Windows 98. */
    memset(&k, 0, sizeof k);
    k.present[RDCH_ST_KIND_PAD] = 2;
    k.present[RDCH_ST_KIND_STICK] = 1;
    k.present[RDCH_ST_KIND_SCREEN] = 1;
    mon_line(tip, 64, NULL, "Pad active", &k);
    assert(!strcmp(tip, "RDC WinHID: Touch pad (2), TrackPoint, Touch screen"));
    k.present[RDCH_ST_KIND_STICK] = k.present[RDCH_ST_KIND_SCREEN] = 2;
    k.present[RDCH_ST_KIND_PEN] = 2;
    mon_line(tip, 64, NULL, "Pad active", &k);
    assert(!strcmp(tip, "RDC WinHID: Touch pad, TrackPoint, Touch screen, Pen"));
    mon_line(tip, 64, "In use by another session", "Pad active", &k);
    assert(!strcmp(tip, "RDC WinHID: In use by another session"));
    mon_line(tip, 64, "Some sources unavailable", "Touch ready", &k);
    assert(!strcmp(tip, "RDC WinHID: Some sources unavailable"));
    memset(&k, 0, sizeof k);
    mon_line(tip, 64, NULL, "Touch ready", &k);
    assert(!strcmp(tip, "RDC WinHID: Touch ready"));
    puts("PASS per-type tray kinds, icon, menu and tooltip");
}

int main(void)
{
    rdch_u8 reply[RDCH_ST_HEADER_SIZE + RDCH_ST_ENTRY_SIZE] = {0};
    rdch_u8 *row = reply + RDCH_ST_HEADER_SIZE;
    unsigned rank = NO_DEVICE;
    int present = 0, missing = 0, pad = 0, incomplete = 0;

    assert(mon_9x_source_count(0) == 2 && mon_9x_source_count(3) == 2);
    assert(mon_9x_source_count(10) == 2 && mon_9x_source_count(90) == 2);
    /* Windows 95 reaches a hosted RDCTOUCH screen through the gateway. */
    assert(mon_9x_hosted(0, 1) && mon_9x_hosted(3, 1));
    assert(!mon_9x_hosted(0, 0) && !mon_9x_hosted(10, 1) && !mon_9x_hosted(90, 1));
    assert(!strcmp(mon_9x_source(0), "\\\\.\\RDCHID"));
    assert(!strcmp(mon_9x_source(1), "\\\\.\\RdcTouch"));

    rdch_put32(reply + 4, RDCHCAP_VALID);
    assert(!mon_status_cap(reply, 8));
    rdch_put32(reply + 4, RDCHCAP_VALID | RDCHCAP_STATUS);
    assert(mon_status_cap(reply, 8) && mon_status_cap(reply, 12));
    assert(!mon_status_cap(reply, 0) && !mon_status_cap(reply, 7));

    rdch_put16(reply, RDCH_ST_VERSION);
    rdch_put16(reply + 2, RDCH_ST_HEADER_SIZE);
    rdch_put16(reply + 4, RDCH_ST_HEADER_SIZE);
    rdch_put16(reply + 6, RDCH_ST_ENTRY_SIZE);
    rdch_put16(reply + 8, RDCH_ST_F_STATUS);
    rdch_put32(reply + 12, 1);
    assert(mon_status_reply(reply, RDCH_ST_HEADER_SIZE, &rank, &present, &missing, &pad, &incomplete, NULL));
    assert(!present && !missing && !pad && !incomplete);
    assert(mon_status_rank(rank, present, incomplete) == NO_DEVICE);
    assert(!mon_status_reply(reply, 0, &rank, &present, &missing, &pad, &incomplete, NULL));
    assert(mon_status_rank(rank, present, 1) == UNAVAILABLE);

    rdch_put16(reply + 4, sizeof reply);
    rdch_put16(reply + 8, RDCH_ST_F_STATUS | RDCH_ST_F_OVERFLOW);
    rdch_put16(reply + 10, 1);
    rdch_put32(reply + 12, 1);
    rdch_put32(row, 1);
    rdch_put32(row + 4, 1);
    rdch_put16(row + 8, RDCH_ST_KIND_PAD);
    rdch_put32(row + 12, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED);
    assert(!mon_status_reply(reply, sizeof reply - 1, &rank, &present, &missing, &pad, &incomplete, NULL));
    assert(rank == NO_DEVICE && !present && !missing && !pad && !incomplete);
    assert(mon_status_rank(rank, present, 1) == UNAVAILABLE);
    rdch_put16(reply + 4, RDCH_ST_HEADER_SIZE);
    assert(!mon_status_reply(reply, sizeof reply, &rank, &present, &missing, &pad, &incomplete, NULL));
    rdch_put16(reply + 4, sizeof reply);
    rdch_put16(reply + 8, RDCH_ST_F_OVERFLOW);
    assert(!mon_status_reply(reply, sizeof reply, &rank, &present, &missing, &pad, &incomplete, NULL));
    rdch_put16(reply + 8, RDCH_ST_F_STATUS | RDCH_ST_F_OVERFLOW);
    assert(mon_status_reply(reply, sizeof reply, &rank, &present, &missing, &pad, &incomplete, NULL));
    assert(rank == READY && present && !missing && pad && incomplete);

    rdch_put16(row + 8, RDCH_ST_KIND_SCREEN);
    rdch_put32(row + 12, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED | RDCH_ST_S_TOUCHING);
    row[20] = 1;
    assert(mon_status_reply(reply, sizeof reply, &rank, &present, &missing, &pad, &incomplete, NULL));
    assert(rank == TOUCHING && present && missing);
    puts("PASS 9x source selection and Status DIOC replies");
    per_type();
    in_use();
    return 0;
}
