/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdchdiag.h"
#include "hidlog.h"

static unsigned checks, failures;

#define CHECK(expr) do { \
    ++checks; \
    if (!(expr)) { \
        ++failures; \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
    } \
} while (0)

static void check_table(const unsigned *actual, const unsigned *expected,
                        unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i) {
        if (actual[i] != expected[i])
            fprintf(stderr, "Offset %u: got %u, expected %u\n",
                    i, actual[i], expected[i]);
        CHECK(actual[i] == expected[i]);
    }
}

static void test_offsets(void)
{
    static const unsigned rf[] = {
        RDCH_RF_MAGIC, RDCH_RF_VERSION, RDCH_RF_BYTES, RDCH_RF_DRIVER,
        RDCH_RF_DRIVER_VER, RDCH_RF_UPTIME_MS, RDCH_RF_FUNCTION,
        RDCH_RF_STEP, RDCH_RF_REASON, RDCH_RF_STATUS, RDCH_RF_DETAIL,
        RDCH_RF_DETAIL2, RDCH_RF_FLAGS, RDCH_RF_ATTEMPT, RDCH_RF_WAITED_MS,
        RDCH_RF_WAIT_LIMIT_MS, RDCH_RF_PCI_LOC, RDCH_RF_PCI_ID,
        RDCH_RF_PCI_CLASS, RDCH_RF_BUS_ADDR, RDCH_RF_BUS_SPEED_KHZ,
        RDCH_RF_INTERRUPT, RDCH_RF_HID_IDS, RDCH_RF_HID_VERSION,
        RDCH_RF_PS2_ID, RDCH_RF_ACPI_STA, RDCH_RF_VALUE_COUNT,
        RDCH_RF_RESERVED, RDCH_RF_PNP_HID, RDCH_RF_PNP_CID,
        RDCH_RF_ACPI_PATH, RDCH_RF_VALUES, RDCH_RF_TEXT, RDCH_RF_SIZE
    };
    static const unsigned rf_expected[] = {
        0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60,
        64, 68, 72, 76, 80, 84, 88, 92, 96, 100, 104, 108, 112, 128,
        144, 192, 256, 320
    };
    static const unsigned ev[] = {
        RDCH_EV_BYTES, RDCH_EV_VERSION, RDCH_EV_INDEX, RDCH_EV_FUNCTION,
        RDCH_EV_PROTOCOL, RDCH_EV_STATE, RDCH_EV_REASON, RDCH_EV_ROUTE,
        RDCH_EV_CAPS, RDCH_EV_CONTACTS, RDCH_EV_BUTTONS, RDCH_EV_X_MIN,
        RDCH_EV_X_MAX, RDCH_EV_Y_MIN, RDCH_EV_Y_MAX, RDCH_EV_X_RES,
        RDCH_EV_Y_RES, RDCH_EV_WIDTH, RDCH_EV_HEIGHT, RDCH_EV_FW1,
        RDCH_EV_FW2, RDCH_EV_FW3, RDCH_EV_FW4, RDCH_EV_COMPANION,
        RDCH_EV_COMPANION_ADDR, RDCH_EV_COMPANION_PCI, RDCH_EV_PCI_LOC,
        RDCH_EV_PCI_ID, RDCH_EV_BUS_ADDR, RDCH_EV_INTERRUPT,
        RDCH_EV_ACPI_STA, RDCH_EV_RESERVED, RDCH_EV_PNP_ID, RDCH_EV_MODEL,
        RDCH_EV_ACPI_PATH, RDCH_EV_AUX_LOST_EDGES, RDCH_EV_RESERVED_TAIL, RDCH_EV_SIZE
    };
    static const unsigned ev_expected[] = {
        0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60,
        64, 68, 72, 76, 80, 84, 88, 92, 96, 100, 104, 108, 112, 116,
        120, 124, 128, 144, 176, 224, 228, 256
    };
    static const unsigned lg[] = {
        RDCH_LG_MAGIC, RDCH_LG_VERSION, RDCH_LG_BYTES, RDCH_LG_DRIVER,
        RDCH_LG_DRIVER_VER, RDCH_LG_LEVEL, RDCH_LG_LEVEL_READ,
        RDCH_LG_FLAGS, RDCH_LG_RING_SIZE, RDCH_LG_DROPPED,
        RDCH_LG_HEAD_OFFSET, RDCH_LG_HEAD_BYTES, RDCH_LG_RING_OFFSET,
        RDCH_LG_RING_BYTES, RDCH_LG_REFUSALS, RDCH_LG_UPTIME_MS,
        RDCH_LG_SIZE
    };
    static const unsigned lg_expected[] = {
        0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60,
        64
    };

    check_table(rf, rf_expected, sizeof(rf_expected) / sizeof(rf_expected[0]));
    check_table(ev, ev_expected, sizeof(ev_expected) / sizeof(ev_expected[0]));
    check_table(lg, lg_expected, sizeof(lg_expected) / sizeof(lg_expected[0]));
    CHECK(RDCH_REASON_PS2_NO_INTERRUPT == 34 && RDCH_STEP_RESOURCES == 6);
}

static void fill_refusal(struct rdch_refusal *r)
{
    unsigned i;
    memset(r, 0, sizeof(*r));
    r->id.driver = 0x01020300UL + 12;
    r->driver_ver = 0x01020300UL + 16;
    r->uptime_ms = 0x01020300UL + 20;
    r->id.function = 0x01020300UL + 24;
    r->step = 0x01020300UL + 28;
    r->reason = 0x01020300UL + 32;
    r->status = 0x01020300UL + 36;
    r->detail = 0x01020300UL + 40;
    r->detail2 = 0x01020300UL + 44;
    r->flags = 0x01020300UL + 48;
    r->attempt = 0x01020300UL + 52;
    r->waited_ms = 0x01020300UL + 56;
    r->wait_limit_ms = 0x01020300UL + 60;
    r->id.pci_loc = 0x01020300UL + 64;
    r->pci_id = 0x01020300UL + 68;
    r->pci_class = 0x01020300UL + 72;
    r->id.bus_addr = 0x01020300UL + 76;
    r->bus_speed_khz = 0x01020300UL + 80;
    r->irq_line = 0x01020300UL + 84;
    r->hid_ids = 0x01020300UL + 88;
    r->hid_version = 0x01020300UL + 92;
    r->ps2_id = 0x01020300UL + 96;
    r->acpi_sta = 0x01020300UL + 100;
    r->value_count = 8;
    strcpy(r->id.pnp_hid, "SYNA3602");
    strcpy(r->pnp_cid, "PNP0C50");
    strcpy(r->id.acpi_path, "\\_SB.PCI0.I2C1.TPD0");
    strcpy(r->text, "short name");
    for (i = 0; i < 8; ++i) {
        r->values[i].code = i + 1;
        r->values[i].value = 0xabcd0000UL + i;
    }
}

static void check_refusal(const struct rdch_refusal *r)
{
    unsigned i;
    CHECK(r->id.driver == 0x01020300UL + 12);
    CHECK(r->driver_ver == 0x01020300UL + 16);
    CHECK(r->uptime_ms == 0x01020300UL + 20);
    CHECK(r->id.function == 0x01020300UL + 24);
    CHECK(r->step == 0x01020300UL + 28);
    CHECK(r->reason == 0x01020300UL + 32);
    CHECK(r->status == 0x01020300UL + 36);
    CHECK(r->detail == 0x01020300UL + 40);
    CHECK(r->detail2 == 0x01020300UL + 44);
    CHECK(r->flags == 0x01020300UL + 48);
    CHECK(r->attempt == 0x01020300UL + 52);
    CHECK(r->waited_ms == 0x01020300UL + 56);
    CHECK(r->wait_limit_ms == 0x01020300UL + 60);
    CHECK(r->id.pci_loc == 0x01020300UL + 64);
    CHECK(r->pci_id == 0x01020300UL + 68);
    CHECK(r->pci_class == 0x01020300UL + 72);
    CHECK(r->id.bus_addr == 0x01020300UL + 76);
    CHECK(r->bus_speed_khz == 0x01020300UL + 80);
    CHECK(r->irq_line == 0x01020300UL + 84);
    CHECK(r->hid_ids == 0x01020300UL + 88);
    CHECK(r->hid_version == 0x01020300UL + 92);
    CHECK(r->ps2_id == 0x01020300UL + 96);
    CHECK(r->acpi_sta == 0x01020300UL + 100);
    CHECK(r->value_count == 8);
    CHECK(strcmp(r->id.pnp_hid, "SYNA3602") == 0);
    CHECK(strcmp(r->pnp_cid, "PNP0C50") == 0);
    CHECK(strcmp(r->id.acpi_path, "\\_SB.PCI0.I2C1.TPD0") == 0);
    CHECK(strcmp(r->text, "short name") == 0);
    for (i = 0; i < 8; ++i) {
        CHECK(r->values[i].code == i + 1);
        CHECK(r->values[i].value == 0xabcd0000UL + i);
    }
}

static void test_refusal(void)
{
    struct rdch_refusal input, output;
    rdch_u8 bytes[337];
    unsigned i;

    rdch_put32(bytes + 1, 0x89abcdefUL);
    CHECK(memcmp(bytes + 1, "\xef\xcd\xab\x89", 4) == 0);
    CHECK(rdch_get32(bytes + 1) == 0x89abcdefUL);
    CHECK(rdch_get16(bytes + 2) == 0xabcdU);

    fill_refusal(&input);
    memset(bytes, 0xa5, sizeof(bytes));
    rdch_refusal_write(bytes, &input);
    CHECK(memcmp(bytes, "RHRF\x01\0\0\0\x40\x01\0\0", 12) == 0);
    for (i = 12; i <= 100; i += 4)
        CHECK(rdch_get32(bytes + i) == 0x01020300UL + i);
    CHECK(rdch_get32(bytes + 104) == 8);
    CHECK(rdch_get32(bytes + 108) == 0);
    CHECK(memcmp(bytes + 112, "SYNA3602\0\0\0\0\0\0\0", 16) == 0);
    CHECK(memcmp(bytes + 128, "PNP0C50", 8) == 0);
    CHECK(memcmp(bytes + 144, "\\_SB.PCI0.I2C1.TPD0", 20) == 0);
    for (i = 0; i < 8; ++i) {
        CHECK(rdch_get32(bytes + 192 + 8 * i) == i + 1);
        CHECK(rdch_get32(bytes + 196 + 8 * i) == 0xabcd0000UL + i);
    }
    CHECK(memcmp(bytes + 256, "short name", 11) == 0);
    CHECK(bytes[319] == 0 && bytes[320] == 0xa5);
    CHECK(rdch_refusal_read(&output, bytes, 320) == RDCH_READ_OK);
    check_refusal(&output);

    CHECK(rdch_refusal_read(&output, bytes, 11) == RDCH_READ_INVALID);
    CHECK(rdch_refusal_read(&output, bytes, 319) == RDCH_READ_INVALID);
    rdch_put32(bytes + 8, 319);
    CHECK(rdch_refusal_read(&output, bytes, 320) == RDCH_READ_INVALID);

    rdch_put32(bytes + 8, sizeof(bytes));
    CHECK(rdch_refusal_read(&output, bytes, sizeof(bytes)) == RDCH_READ_OK);
    check_refusal(&output);
    CHECK(bytes[336] == 0xa5);
    rdch_put32(bytes + 4, 2);
    output.reason = 54321;
    CHECK(rdch_refusal_read(&output, bytes, sizeof(bytes)) == RDCH_READ_UNKNOWN);
    CHECK(output.reason == 54321 && bytes[4] == 2 && bytes[336] == 0xa5);
    bytes[0] = 'X';
    CHECK(rdch_refusal_read(&output, bytes, sizeof(bytes)) == RDCH_READ_INVALID);
}

static void test_slots(void)
{
    struct rdch_slots slots;
    struct rdch_once once;
    struct rdch_refusal r, readback;
    unsigned i;

    memset(&slots, 0, sizeof(slots));
    memset(&once, 0, sizeof(once));
    fill_refusal(&r);
    CHECK(!rdch_record_started(&slots, &once, &r.id, 1, 2));
    CHECK(slots.dirty == 0 && slots.present == 0);
    for (i = 0; i < 8; ++i) {
        r.id.bus_addr = i;
        r.uptime_ms = 100 - i;
        CHECK(rdch_record_refusal(&slots, &r) == i);
    }
    CHECK(slots.overwritten == 0 && slots.dirty == 0xff && slots.present == 0xff);
    slots.dirty = 0;
    r.id.bus_addr = 2;
    r.uptime_ms = 200;
    CHECK(rdch_record_refusal(&slots, &r) == 2);
    CHECK(slots.dirty == 4 && slots.overwritten == 0);
    CHECK(rdch_get32(slots.record[2] + 52) == 2);
    r.id.bus_addr = 9;
    CHECK(rdch_record_refusal(&slots, &r) == 7);
    CHECK(slots.overwritten == 1);
    CHECK(rdch_get32(slots.record[7] + 52) == 1);

    r.id.bus_addr = 3;
    slots.dirty = 0;
    CHECK(rdch_record_started(&slots, &once, &r.id, 123, 456));
    CHECK(slots.dirty == 8 && slots.overwritten == 1);
    CHECK(rdch_refusal_read(&readback, slots.record[3], 320) == RDCH_READ_OK);
    CHECK(rdch_same_identity(&readback.id, &r.id));
    CHECK(readback.step == 0 && readback.reason == 0 && readback.flags == 0);
    CHECK(readback.driver_ver == 123 && readback.uptime_ms == 456);
    slots.dirty = 0;
    CHECK(!rdch_record_started(&slots, &once, &r.id, 1, 2));
    CHECK(slots.dirty == 0);
    CHECK(rdch_record_refusal(&slots, &r) == 3);
    CHECK(rdch_get32(slots.record[3] + 52) == 1 && slots.overwritten == 1);

    r.id.bus_addr = 1;
    CHECK(rdch_record_started(&slots, &once, &r.id, 1, 2));
    r.id.bus_addr = 5;
    CHECK(rdch_record_started(&slots, &once, &r.id, 1, 2));
    CHECK(rdch_record_refusal(&slots, &r) == 5); /* Match before any cleared slot. */
    r.id.bus_addr = 10;
    CHECK(rdch_record_refusal(&slots, &r) == 1);
    CHECK(slots.overwritten == 2);
}

static void test_identity(void)
{
    struct rdch_refusal r;
    struct rdch_identity other;

    fill_refusal(&r);
    other = r.id;
    other.pnp_hid[15] = '!';
    CHECK(rdch_same_identity(&other, &r.id));
    other.driver++;
    CHECK(!rdch_same_identity(&other, &r.id));
    other.driver--;
    other.function++;
    CHECK(!rdch_same_identity(&other, &r.id));
    other.function--;
    other.pci_loc++;
    CHECK(!rdch_same_identity(&other, &r.id));
    other.pci_loc--;
    other.bus_addr++;
    CHECK(!rdch_same_identity(&other, &r.id));
    other.bus_addr--;
    other.acpi_path[3] = 'X';
    CHECK(!rdch_same_identity(&other, &r.id));
    other.acpi_path[3] = r.id.acpi_path[3];
    other.pnp_hid[1] = 'X';
    CHECK(!rdch_same_identity(&other, &r.id));
}

static void test_once(void)
{
    struct rdch_once once;
    struct rdch_slots slots;
    struct rdch_refusal r;
    unsigned i;

    memset(&once, 0, sizeof(once));
    memset(&slots, 0, sizeof(slots));
    fill_refusal(&r);
    for (i = 1; i <= 14; ++i) {
        CHECK(rdch_first_reason(&once, &r.id, i));
        CHECK(!rdch_first_reason(&once, &r.id, i));
    }
    r.id.bus_addr++;
    CHECK(rdch_first_reason(&once, &r.id, 1));
    CHECK(rdch_first_reason(&once, &r.id, 2));
    CHECK(once.count == 16);
    CHECK(!rdch_first_reason(&once, &r.id, 3));
    CHECK(!rdch_first_reason(&once, &r.id, 3));
    r.reason = 3;
    CHECK(rdch_record_refusal(&slots, &r) == 0);
    CHECK(rdch_get32(slots.record[0] + 32) == 3);
    CHECK(rdch_record_started(&slots, &once, &r.id, 1, 2));
    CHECK(once.count == 14 && rdch_first_reason(&once, &r.id, 1));
    r.id.bus_addr--;
    CHECK(!rdch_first_reason(&once, &r.id, 1));
    CHECK(!rdch_record_started(&slots, &once, &r.id, 1, 2));
    CHECK(once.count == 1 && rdch_first_reason(&once, &r.id, 1));
}

static void fill_evidence(struct rdch_evidence *e)
{
    e->index = 0x01020300UL + 8;
    e->function = 0x01020300UL + 12;
    e->protocol = 0x01020300UL + 16;
    e->state = 0x01020300UL + 20;
    e->reason = 0x01020300UL + 24;
    e->route = 0x01020300UL + 28;
    e->caps = 0x01020300UL + 32;
    e->contacts = 0x01020300UL + 36;
    e->buttons = 0x01020300UL + 40;
    e->x_min = 0x01020300UL + 44;
    e->x_max = 0x01020300UL + 48;
    e->y_min = 0x01020300UL + 52;
    e->y_max = 0x01020300UL + 56;
    e->x_res = 0x01020300UL + 60;
    e->y_res = 0x01020300UL + 64;
    e->width = 0x01020300UL + 68;
    e->height = 0x01020300UL + 72;
    e->fw1 = 0x01020300UL + 76;
    e->fw2 = 0x01020300UL + 80;
    e->fw3 = 0x01020300UL + 84;
    e->fw4 = 0x01020300UL + 88;
    e->companion = 0x01020300UL + 92;
    e->companion_addr = 0x01020300UL + 96;
    e->companion_pci = 0x01020300UL + 100;
    e->pci_loc = 0x01020300UL + 104;
    e->pci_id = 0x01020300UL + 108;
    e->bus_addr = 0x01020300UL + 112;
    e->irq_line = 0x01020300UL + 116;
    e->acpi_sta = 0x01020300UL + 120;
    e->aux_lost_edges = 5;
    strcpy(e->pnp_id, "PNP0F13");
    strcpy(e->model, "PS/2 mouse");
    strcpy(e->acpi_path, "\\_SB.PCI0.I2C1.TPD0");
}

static void check_evidence(const struct rdch_evidence *e)
{
    CHECK(e->index == 0x01020300UL + 8);
    CHECK(e->function == 0x01020300UL + 12);
    CHECK(e->protocol == 0x01020300UL + 16);
    CHECK(e->state == 0x01020300UL + 20);
    CHECK(e->reason == 0x01020300UL + 24);
    CHECK(e->route == 0x01020300UL + 28);
    CHECK(e->caps == 0x01020300UL + 32);
    CHECK(e->contacts == 0x01020300UL + 36);
    CHECK(e->buttons == 0x01020300UL + 40);
    CHECK(e->x_min == 0x01020300UL + 44);
    CHECK(e->x_max == 0x01020300UL + 48);
    CHECK(e->y_min == 0x01020300UL + 52);
    CHECK(e->y_max == 0x01020300UL + 56);
    CHECK(e->x_res == 0x01020300UL + 60);
    CHECK(e->y_res == 0x01020300UL + 64);
    CHECK(e->width == 0x01020300UL + 68);
    CHECK(e->height == 0x01020300UL + 72);
    CHECK(e->fw1 == 0x01020300UL + 76);
    CHECK(e->fw2 == 0x01020300UL + 80);
    CHECK(e->fw3 == 0x01020300UL + 84);
    CHECK(e->fw4 == 0x01020300UL + 88);
    CHECK(e->companion == 0x01020300UL + 92);
    CHECK(e->companion_addr == 0x01020300UL + 96);
    CHECK(e->companion_pci == 0x01020300UL + 100);
    CHECK(e->pci_loc == 0x01020300UL + 104);
    CHECK(e->pci_id == 0x01020300UL + 108);
    CHECK(e->bus_addr == 0x01020300UL + 112);
    CHECK(e->irq_line == 0x01020300UL + 116);
    CHECK(e->acpi_sta == 0x01020300UL + 120);
    CHECK(e->aux_lost_edges == 5);
    CHECK(strcmp(e->pnp_id, "PNP0F13") == 0);
    CHECK(strcmp(e->model, "PS/2 mouse") == 0);
    CHECK(strcmp(e->acpi_path, "\\_SB.PCI0.I2C1.TPD0") == 0);
}

static void test_evidence(void)
{
    struct rdch_evidence input, output;
    struct rdch_evidence_table table;
    rdch_u8 bytes[257];
    unsigned i;

    fill_evidence(&input);
    memset(bytes, 0xa5, sizeof(bytes));
    rdch_evidence_write(bytes, &input);
    CHECK(rdch_get32(bytes) == 256 && rdch_get32(bytes + 4) == 1);
    for (i = 8; i <= 120; i += 4)
        CHECK(rdch_get32(bytes + i) == 0x01020300UL + i);
    CHECK(rdch_get32(bytes + 124) == 0);
    CHECK(memcmp(bytes + 128, "PNP0F13", 8) == 0);
    CHECK(memcmp(bytes + 144, "PS/2 mouse", 11) == 0);
    CHECK(memcmp(bytes + 176, "\\_SB.PCI0.I2C1.TPD0", 20) == 0);
    CHECK(rdch_get32(bytes + RDCH_EV_AUX_LOST_EDGES) == 5);
    for (i = RDCH_EV_RESERVED_TAIL; i < 256; ++i)
        CHECK(bytes[i] == 0);
    CHECK(bytes[256] == 0xa5);
    CHECK(rdch_evidence_read(&output, bytes, 255) == RDCH_READ_INVALID);
    CHECK(rdch_evidence_read(&output, bytes, 256) == RDCH_READ_OK);
    check_evidence(&output);
    rdch_put32(bytes, 257);
    CHECK(rdch_evidence_read(&output, bytes, 257) == RDCH_READ_OK);
    rdch_put32(bytes + 4, 2);
    CHECK(rdch_evidence_read(&output, bytes, 257) == RDCH_READ_UNKNOWN);

    memset(&table, 0, sizeof(table));
    for (i = 0; i < 16; ++i) {
        input.bus_addr = i + 0x20;
        CHECK(rdch_evidence_add(&table, &input));
        CHECK(rdch_get32(table.entry[i] + 8) == i);
        CHECK(rdch_get32(table.entry[i] + 112) == i + 0x20);
    }
    CHECK(!rdch_evidence_add(&table, &input) && table.count == 16);
}

static void test_head(void)
{
    struct rdch_log_head head;
    char text[2048];
    unsigned level, message;

    for (level = 0; level <= 5; ++level) {
        rdch_log_init(&head, level);
        CHECK(head.level_read == level);
        CHECK(head.level == (level < 2 ? level : 2));
        for (message = 0; message <= 5; ++message) {
            CHECK(rdch_log_allows(&head, message) ==
                  (message != 0 && message <= level && message <= 2));
        }
    }
    rdch_log_init(&head, RDCH_UNKNOWN);
    CHECK(head.level == 2 && head.level_read == RDCH_UNKNOWN);
    CHECK(!rdch_log_set_level(&head, 3) && head.level == 2);
    CHECK(rdch_log_set_level(&head, 0) && head.level == 0);
    rdch_log_capture(&head, "discarded", 9);
    CHECK(head.bytes == 0);
    CHECK(rdch_log_set_level(&head, 1) && head.level == 1);
    memset(text, 'a', sizeof(text));
    head.text[2047] = 0;
    rdch_log_capture(&head, text, sizeof(text) - 1);
    CHECK(head.bytes == 2047 && !head.full);
    rdch_log_capture(&head, "beyond", 6);
    CHECK(head.bytes == 2047 && head.full);
    rdch_log_capture(&head, "z", 1);
    CHECK(memcmp(head.text, text, 2047) == 0 && head.text[2047] == 0);
    rdch_log_init(&head, 2);
    rdch_log_capture(&head, text, sizeof(text));
    CHECK(head.bytes == 2048 && head.full);
}

static unsigned copies;
static const char ring[] = "old\nnew\n";

static void copy_ring(char *dst, rdch_u32 max, rdch_u32 *outlen)
{
    CHECK(max == sizeof(ring) - 1);
    ++copies;
    memcpy(dst, ring, max);
    *outlen = max;
}

static void test_answers(void)
{
    struct rdch_log_head head;
    struct rdch_log_info info;
    struct rdch_slots slots;
    struct rdch_refusal r;
    rdch_u8 bytes[64 + 320 * 2 + 1];
    unsigned i;

    rdch_log_init(&head, 5);
    rdch_log_capture(&head, "start\n", 6);
    info.driver = RDCH_DRV_VXD;
    info.driver_ver = 0x01000000UL;
    info.uptime_ms = 87654;
    info.flags = RDCH_LG_F_DEBUG_COPY | RDCH_LG_F_TEST;
    info.ring_bytes = 8;
    info.ring_size = 16;
    info.ring_total = 8;
    memset(bytes, 0xa5, sizeof(bytes));
    CHECK(rdch_log_answer(bytes, 63, &head, &info, copy_ring) == 0);
    for (i = 0; i < 78; ++i)
        CHECK(bytes[i] == 0xa5);
    CHECK(rdch_log_answer(bytes, 77, &head, &info, copy_ring) == 64);
    CHECK(rdch_get32(bytes + 8) == 78);
    CHECK(rdch_get32(bytes + RDCH_LG_VERSION) == RDCH_DIAG_VERSION);
    CHECK(rdch_get32(bytes + RDCH_LG_DRIVER) == RDCH_DRV_VXD);
    CHECK(rdch_get32(bytes + RDCH_LG_DRIVER_VER) == 0x01000000UL);
    CHECK(rdch_get32(bytes + RDCH_LG_LEVEL) == 2 && rdch_get32(bytes + RDCH_LG_LEVEL_READ) == 5);
    for (i = 64; i < 78; ++i)
        CHECK(bytes[i] == 0xa5);
    CHECK(copies == 0);
    CHECK(rdch_log_answer(bytes, 78, &head, &info, copy_ring) == 78);
    CHECK(copies == 1 && bytes[78] == 0xa5);
    CHECK(memcmp(bytes, "RHLG\x01\0\0\0", 8) == 0);
    CHECK(rdch_get32(bytes + 12) == RDCH_DRV_VXD);
    CHECK(rdch_get32(bytes + 16) == 0x01000000UL);
    CHECK(rdch_get32(bytes + 20) == 2 && rdch_get32(bytes + 24) == 5);
    CHECK(rdch_get32(bytes + 28) == (RDCH_LG_F_DEBUG_COPY | RDCH_LG_F_TEST));
    CHECK(rdch_get32(bytes + 32) == 16 && rdch_get32(bytes + 36) == RDCH_UNKNOWN);
    CHECK(rdch_get32(bytes + 40) == 64 && rdch_get32(bytes + 44) == 6);
    CHECK(rdch_get32(bytes + 48) == 70 && rdch_get32(bytes + 52) == 8);
    CHECK(rdch_get32(bytes + 56) == 0 && rdch_get32(bytes + 60) == 87654);
    CHECK(memcmp(bytes + 64, "start\nold\nnew\n", 14) == 0);

    info.ring_total = 16;
    CHECK(rdch_log_answer(bytes, 64, &head, &info, copy_ring) == 64);
    CHECK(rdch_get32(bytes + 28) & RDCH_LG_F_FULL);
    info.ring_total = 27;
    rdch_log_capture(&head, (const char *)bytes, sizeof(bytes));
    rdch_log_capture(&head, (const char *)bytes, sizeof(bytes));
    rdch_log_capture(&head, (const char *)bytes, sizeof(bytes));
    CHECK(rdch_log_answer(bytes, 64, &head, &info, copy_ring) == 64);
    CHECK(rdch_get32(bytes + 28) == (RDCH_LG_F_FULL | RDCH_LG_F_HEAD_FULL |
                                    RDCH_LG_F_DEBUG_COPY | RDCH_LG_F_TEST));
    info.ring_total = RDCH_UNKNOWN;
    info.ring_size = 8;
    CHECK(rdch_log_answer(bytes, 64, &head, &info, copy_ring) == 64);
    CHECK(rdch_get32(bytes + 28) & RDCH_LG_F_FULL);

    memset(&slots, 0, sizeof(slots));
    fill_refusal(&r);
    CHECK(rdch_record_refusal(&slots, &r) == 0);
    r.id.bus_addr++;
    CHECK(rdch_record_refusal(&slots, &r) == 1);
    CHECK(rdch_diagnostics_answer(bytes, 703, &head, &info, &slots) == 64);
    CHECK(rdch_get32(bytes + 8) == 704 && rdch_get32(bytes + 56) == 2);
    bytes[704] = 0xa5;
    CHECK(rdch_diagnostics_answer(bytes, 704, &head, &info, &slots) == 704);
    CHECK(rdch_get32(bytes + 40) == 0 && rdch_get32(bytes + 44) == 0);
    CHECK(rdch_get32(bytes + 48) == 0 && rdch_get32(bytes + 52) == 0);
    CHECK(memcmp(bytes + 64, slots.record[0], 320) == 0);
    CHECK(memcmp(bytes + 384, slots.record[1], 320) == 0 && bytes[704] == 0xa5);
}

static unsigned lines, irq_depth, printf_calls;
static const char *winlib_line;
static char winlib_burst[401];
u32 dbg_level;

u32 irq_save(void) { return irq_depth++; }
void irq_restore(u32 flags) { irq_depth = flags; }
static unsigned serial_bytes;
static int serial_clear_on_write, serial_bad_byte;

void plat_putc(char byte)
{
    ++serial_bytes;
    if (byte != 'a') serial_bad_byte = 1;
    if (serial_clear_on_write) {
        serial_clear_on_write = 0;
        hid_log_serial_clear();
    }
}
void hid_queue_diagnostics(void) {}
void log_init(void) { winlib_line = NULL; }

void log_copy(char *dst, u32 max, u32 *n)
{
    u32 size = winlib_line ? (u32)strlen(winlib_line) : 0;
    *n = MIN(max, size);
    if (*n) memcpy(dst, winlib_line + size - *n, *n);
}


/* Host stand-ins for the two winlib entry points. Test inputs fit tmp. */
int ksnprintf(char *dst, u32 size, const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    int length;
    u32 n;

    ++lines;
    va_start(ap, fmt);
    length = vsprintf(tmp, fmt, ap);
    va_end(ap);
    n = (u32)length < size ? (u32)length : size - 1;
    memcpy(dst, tmp, n);
    dst[n] = 0;
    return length;
}

void kprintf(const char *fmt, ...)
{
    if (irq_depth || strcmp(fmt, "%s") == 0) ++printf_calls;
}

static void test_wrapper(void)
{
    static char ring[16384];
    char long_line[240];
    u32 n;
    unsigned i;
    unsigned value = 0, level;

    CHECK(hid_log_head()->level == 1);
    for (level = 0; level <= 2; ++level) {
        hid_log_init(level);
        lines = 0;
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: %u%%\n", ++value));
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: %s\n", "trace"));
        CHECK(lines == (level == 0 ? 0U : level == 2 ? 2U : 1U));
        CHECK(value == level);
        if (level == 0)
            CHECK(hid_log_head()->bytes == 0);
        if (level == 1) {
            hid_log_copy(ring, sizeof(ring), &n);
            CHECK(n == 8 && memcmp(ring, "vxd: 1%\n", 8) == 0);
            CHECK(n == 8 && memcmp(ring, hid_log_head()->text, 8) == 0);
        }
    }
    hid_log_init(2);
    CHECK(hid_log_set_level(0));
    CHECK(!hid_log_set_level(3) && hid_log_head()->level == 0);
    CHECK(hid_log_set_level(2));
    memset(long_line, 'a', sizeof(long_line));
    long_line[sizeof(long_line) - 1] = 0;
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "%s", long_line));
    hid_log_copy(ring, sizeof(ring), &n);
    CHECK(n == 199 && hid_log_head()->bytes == 199);
    CHECK(n == 199 && memcmp(ring, hid_log_head()->text, 199) == 0);
    CHECK(printf_calls == 0);
    if (!printf_calls) puts("PASS hid_log_emit makes no kprintf calls");

    hid_log_init(2);
    hid_log_emit("A", 1);
    winlib_line = "winlib";
    hid_log_emit("B", 1);
    winlib_line = "!";
    hid_log_copy(ring, sizeof(ring), &n);
    CHECK(n == 9 && !memcmp(ring, "AwinlibB!", 9));
    hid_log_copy(ring, 3, &n);
    CHECK(n == 3 && !memcmp(ring, "bB!", 3));
    memset(winlib_burst, 'w', sizeof(winlib_burst) - 1);
    winlib_burst[0] = '<';
    winlib_burst[sizeof(winlib_burst) - 2] = '>';
    winlib_line = winlib_burst;
    hid_log_copy(ring, sizeof(ring), &n);
    CHECK(n == 9 + 400 && ring[9] == '<' && ring[n - 1] == '>');

    hid_log_init(2);
    for (i = 0; i < 130; ++i) {
        memset(long_line, 'A' + i % 26, 128);
        hid_log_emit(long_line, 128);
    }
    hid_log_copy(ring, sizeof(ring), &n);
    CHECK(n == sizeof(ring) && ring[0] == 'C' && ring[n - 1] == 'Z');
}

static void test_wrapper_large_append(void)
{
    static char line[RDCH_VXD_RING_SIZE + 5];
    static char ring[RDCH_VXD_RING_SIZE];
    u32 n;
    unsigned i;

    hid_log_set_serial(0);
    hid_log_init(RDCH_LEVEL_NORMAL);
    for (i = 0; i < sizeof(line) - 1; ++i)
        line[i] = (char)('a' + i % 23);
    hid_log_emit(line, sizeof(line));
    hid_log_copy(ring, sizeof(ring), &n);
    CHECK(n == sizeof(ring));
    CHECK(!memcmp(ring, line + 4, sizeof(ring)));
    CHECK(hid_log_head()->full && !hid_log_head()->bytes);

    hid_log_emit("end", 3);
    hid_log_copy(ring, sizeof(ring), &n);
    CHECK(n == sizeof(ring));
    CHECK(!memcmp(ring, line + 7, sizeof(ring) - 3));
    CHECK(!memcmp(ring + sizeof(ring) - 3, "end", 3));
    CHECK(hid_log_head()->full && !hid_log_head()->bytes);
}

static void test_serial_clear_during_drain(void)
{
    char line[257];

    memset(line, 'a', 128);
    memset(line + 128, 'b', 128);
    line[256] = 0;
    hid_log_init(RDCH_LEVEL_NORMAL);
    hid_log_serial_clear();
    hid_log_set_serial(1);
    serial_bytes = serial_bad_byte = 0;
    serial_clear_on_write = 1;
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "%s", line));
    CHECK(hid_log_serial_pending());
    hid_log_serial_drain();
    CHECK(serial_bytes == 128 && !serial_bad_byte);
    CHECK(!hid_log_serial_pending());
    hid_log_serial_clear();
    hid_log_set_serial(0);
    if (!failures) puts("PASS: serial clear during drain sends only the first chunk and leaves nothing pending");
}

static void test_snapshot(void)
{
    static const rdch_u8 ident[] = { 0, 0x47, 0x13 };
    static const rdch_u8 packets[] = { 3, 8, 1, 2 };
    struct rdch_snapshot source = { RDCH_DRV_VXD, 2, RDCH_FN_PS2, 0, RDCH_LEVEL_NORMAL };
    struct rdch_snapshot answer;
    struct rdch_snapshot_block blocks[] = {
        { RDCH_SN_PS2_ID, sizeof(ident), ident },
        { 0xf00, 0, NULL },
        { RDCH_SN_PS2_PACKETS, sizeof(packets), packets }
    };
    struct rdch_snapshot_block block;
    rdch_u8 buffer[100];
    rdch_u32 bytes, offset;

    memset(buffer, 0xcc, sizeof(buffer));
    CHECK(rdch_snapshot_write(buffer, 31, &source, blocks, 3) == 0);
    CHECK(buffer[0] == 0xcc && buffer[31] == 0xcc);
    CHECK(rdch_snapshot_write(buffer, 32, &source, blocks, 3) == 32);
    CHECK(rdch_get32(buffer + 8) == 51 && buffer[32] == 0xcc);
    CHECK(rdch_snapshot_read(&answer, buffer, 32, &bytes) == RDCH_READ_INVALID);
    CHECK(rdch_snapshot_write(buffer, 51, &source, blocks, 3) == 51);
    CHECK(rdch_snapshot_read(&answer, buffer, 51, &bytes) == RDCH_READ_OK && bytes == 51);
    CHECK(answer.driver == RDCH_DRV_VXD && answer.index == 2 &&
          answer.function == RDCH_FN_PS2 && answer.level == RDCH_LEVEL_NORMAL);
    offset = 32;
    CHECK(rdch_snapshot_next(&block, buffer, bytes, &offset) == RDCH_READ_OK &&
          block.type == RDCH_SN_PS2_ID && block.length == 3 && !memcmp(block.data, ident, 3));
    CHECK(rdch_snapshot_next(&block, buffer, bytes, &offset) == RDCH_READ_OK &&
          block.type == 0xf00 && !block.length && offset == bytes);

    source.level = RDCH_LEVEL_DIAG;
    CHECK(rdch_snapshot_write(buffer, sizeof(buffer), &source, blocks, 3) == 63);
    CHECK(rdch_snapshot_read(&answer, buffer, sizeof(buffer), &bytes) == RDCH_READ_OK && bytes == 63);
    offset = 51;
    CHECK(rdch_snapshot_next(&block, buffer, bytes, &offset) == RDCH_READ_OK &&
          block.type == RDCH_SN_PS2_PACKETS && block.length == 4 &&
          !memcmp(block.data, packets, 4) && offset == bytes);
    rdch_put32(buffer + 55, RDCH_UNKNOWN);
    CHECK(rdch_snapshot_read(&answer, buffer, bytes, &bytes) == RDCH_READ_INVALID);
    rdch_put32(buffer + 4, 2);
    CHECK(rdch_snapshot_read(&answer, buffer, sizeof(buffer), &bytes) == RDCH_READ_UNKNOWN);
}

int main(void)
{
    test_snapshot();
    test_offsets();
    test_refusal();
    test_identity();
    test_slots();
    test_once();
    test_evidence();
    test_head();
    test_answers();
    test_wrapper();
    test_wrapper_large_append();
    test_serial_clear_during_drain();
    printf("tdiag: %u passed, %u failed\n", checks - failures, failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
