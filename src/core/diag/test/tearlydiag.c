/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>

#include "rdchearlydiag.h"

static unsigned failures;
static struct rdch_early_diag dos;
static struct rdch_early_diag enhanced;
static rdch_u8 answer[RDCH_LG_SIZE + RDCH_HEAD_SIZE + RDCH_LOG_RING_SIZE];

#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++failures; } \
} while (0)

static void test_log(void)
{
    const struct rdch_early_observation observation = {
        { RDCH_EARLY_PS2, RDCH_UNKNOWN, 0, 8, 0, 0 }, RDCH_PROTOCOL_PS2,
        RDCH_STATE_SERVED, RDCH_ROUTE_PS2, RDCH_EARLY_REASON_NONE
    };
    struct rdch_early_device invalid = { (enum rdch_early_function)77, 0, 0, 0, 0, 0 };
    unsigned i;
    rdch_u32 n;
    static const char retry[] = "DRAFT: ps2 #00: retry\n";
    static const char stopped[] = "DRAFT: ps2 #00: stopped\n";

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    rdch_early_init(&enhanced, RDCH_DRV_CORE386, 8, RDCH_LEVEL_NORMAL);
    CHECK(!rdch_early_event(&enhanced, &observation.device, RDCH_EARLY_START));
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_publish(&enhanced, &observation));
    CHECK(!rdch_early_event(&dos, &observation.device, RDCH_EARLY_START));
    CHECK(!rdch_early_event(&enhanced, &observation.device, RDCH_EARLY_RETRY));
    CHECK(rdch_early_event(&enhanced, &observation.device, RDCH_EARLY_START));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 9) == RDCH_LG_SIZE);
    CHECK(rdch_get32(answer + RDCH_LG_DRIVER) == RDCH_DRV_DOS);
    CHECK(rdch_get32(answer + RDCH_LG_DRIVER_VER) == 7);
    CHECK(rdch_get32(answer + RDCH_LG_UPTIME_MS) == 9);
    CHECK(rdch_get32(answer + RDCH_LG_RING_SIZE) == 16384);
    CHECK(rdch_get32(answer + RDCH_LG_RING_BYTES) == 0);
    CHECK(rdch_get32(answer + RDCH_LG_HEAD_BYTES) == 0);
    CHECK(rdch_early_log(&enhanced, answer, sizeof(answer), 0) > RDCH_LG_SIZE);
    CHECK(rdch_get32(answer + RDCH_LG_DRIVER) == RDCH_DRV_CORE386);
    CHECK(rdch_get32(answer + RDCH_LG_DRIVER_VER) == 8);
    CHECK(!rdch_early_set_level(&dos, 3));
    CHECK(!rdch_early_event(&dos, &observation.device, RDCH_EARLY_START));
    CHECK(rdch_early_set_level(&dos, RDCH_LEVEL_DIAG));
    CHECK(!rdch_early_event(&dos, &observation.device, (enum rdch_early_event)77));
    CHECK(!rdch_early_event(&dos, &invalid, RDCH_EARLY_START));

    for (i = 0; i < 1200; ++i)
        CHECK(rdch_early_event(&dos, &observation.device, RDCH_EARLY_RETRY));
    CHECK(rdch_early_event(&dos, &observation.device, RDCH_EARLY_STOP));
    CHECK(rdch_early_set_level(&dos, RDCH_LEVEL_OFF));
    CHECK(!rdch_early_event(&dos, &observation.device, RDCH_EARLY_START));
    memset(answer, 0x5a, sizeof(answer));
    CHECK(!rdch_early_log(&dos, answer, RDCH_LG_SIZE - 1, 0));
    CHECK(answer[0] == 0x5a);
    CHECK(rdch_early_log(&dos, answer, RDCH_LG_SIZE + 1, 0) == RDCH_LG_SIZE);
    CHECK(answer[RDCH_LG_SIZE] == 0x5a);
    n = rdch_get32(answer + RDCH_LG_BYTES);
    CHECK(n == RDCH_LG_SIZE + (2048 / (sizeof(retry) - 1)) *
          (sizeof(retry) - 1) + 16384);
    CHECK(rdch_early_log(&dos, answer, n, 0) == n);
    CHECK(rdch_get32(answer + RDCH_LG_FLAGS) == (RDCH_LG_F_FULL | RDCH_LG_F_HEAD_FULL));
    CHECK(rdch_get32(answer + RDCH_LG_LEVEL_READ) == RDCH_LEVEL_OFF);
    CHECK(rdch_get32(answer + RDCH_LG_LEVEL) == RDCH_LEVEL_OFF);
    CHECK(!memcmp(answer + RDCH_LG_SIZE, retry, sizeof(retry) - 1));
    CHECK(!memcmp(answer + n - (sizeof(stopped) - 1), stopped, sizeof(stopped) - 1));
    i = (16384 - (sizeof(stopped) - 1)) % (sizeof(retry) - 1);
    CHECK(!memcmp(answer + rdch_get32(answer + RDCH_LG_RING_OFFSET),
                  retry + (sizeof(retry) - 1) - i, i));
}

static void test_records(void)
{
    struct rdch_early_device device = { RDCH_EARLY_PS2, RDCH_UNKNOWN, 0, 0, 0, 0 };
    struct rdch_early_observation observation = {
        { RDCH_EARLY_PS2, RDCH_UNKNOWN, 0, 0, 0, 0 }, RDCH_PROTOCOL_PS2,
        RDCH_STATE_SERVED, RDCH_ROUTE_PS2, RDCH_EARLY_REASON_NONE
    };
    struct rdch_refusal refusal;
    struct rdch_evidence entry;
    rdch_u32 overwritten;
    unsigned i;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    rdch_early_init(&enhanced, RDCH_DRV_CORE386, 8, RDCH_LEVEL_OFF);
    CHECK(!rdch_early_started(&dos, &device, 0));
    for (i = 0; i < RDCH_RF_SLOTS + 1; ++i) {
        device.bus_addr = i;
        device.detection_id = i;
        CHECK(rdch_early_refuse(&dos, &device, RDCH_EARLY_UNAVAILABLE, 0, i));
    }
    CHECK(!rdch_early_refuse(&dos, &device, (enum rdch_early_failure)77, 0, 0));
    CHECK(rdch_early_refuse(&enhanced, &device, RDCH_EARLY_CONFLICT, 0, 10));
    CHECK(rdch_early_refusals(&dos, answer, RDCH_LG_SIZE + 1, 11, &overwritten) == RDCH_LG_SIZE);
    CHECK(overwritten == 1 && rdch_get32(answer + RDCH_LG_REFUSALS) == 8);
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 11, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SLOTS * RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.id.bus_addr == 8 && refusal.id.driver == RDCH_DRV_DOS);
    CHECK(refusal.reason == RDCH_REASON_PS2_NO_DEVICE);
    CHECK(rdch_early_started(&dos, &device, 12));
    CHECK(!rdch_early_started(&dos, &device, 13));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 14, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SLOTS * RDCH_RF_SIZE);
    CHECK(rdch_get32(answer + RDCH_LG_SIZE + RDCH_RF_STEP) == RDCH_STEP_CLEARED);
    CHECK(rdch_early_refusals(&enhanced, answer, sizeof(answer), 14, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(overwritten == 0);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.reason == RDCH_REASON_OTHER_DRIVER && refusal.id.driver == RDCH_DRV_CORE386);
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 14) == RDCH_LG_SIZE);

    CHECK(rdch_early_publish(&dos, &observation));
    observation.device.bus_addr = 1;
    observation.device.detection_id = 1;
    CHECK(rdch_early_publish(&dos, &observation));

    observation.device.bus_addr = 0;
    observation.device.detection_id = 0;
    observation.state = RDCH_STATE_STOPPED;
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_evidence(&dos, 0, answer, RDCH_EV_SIZE) == RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&entry, answer, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(entry.index == 0 && entry.state == RDCH_STATE_STOPPED);
    CHECK(!rdch_early_evidence(&dos, 2, answer, sizeof(answer)));

    observation.state = RDCH_STATE_SERVED;
    for (i = 2; i < RDCH_EV_MAX; ++i) {
        observation.device.bus_addr = i;
        observation.device.detection_id = i;
        CHECK(rdch_early_publish(&dos, &observation));
    }
    observation.device.bus_addr = RDCH_EV_MAX;
    observation.device.detection_id = RDCH_EV_MAX;
    CHECK(!rdch_early_publish(&dos, &observation));

    observation.device.bus_addr = 1;
    observation.device.detection_id = 1;
    observation.state = RDCH_STATE_STOPPED;
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_evidence(&dos, 1, answer, RDCH_EV_SIZE) == RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&entry, answer, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(entry.index == 1 && entry.bus_addr == 1 && entry.state == RDCH_STATE_STOPPED);
    CHECK(!rdch_early_evidence(&dos, 0, answer, RDCH_EV_SIZE - 1));
    CHECK(!rdch_early_evidence(&dos, RDCH_EV_MAX, answer, sizeof(answer)));
    CHECK(!rdch_early_evidence(&enhanced, 0, answer, sizeof(answer)));
    observation.route = 99;
    CHECK(!rdch_early_publish(&enhanced, &observation));
    CHECK(rdch_early_evidence(&dos, RDCH_EV_MAX - 1, answer, RDCH_EV_SIZE) == RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&entry, answer, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(entry.index == RDCH_EV_MAX - 1 && entry.protocol == RDCH_PROTOCOL_PS2);
    CHECK(entry.bus_addr == RDCH_EV_MAX - 1 && entry.state == RDCH_STATE_SERVED);
    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_NORMAL);
    CHECK(!rdch_early_evidence(&dos, 0, answer, sizeof(answer)));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 0, &overwritten) == RDCH_LG_SIZE);
    CHECK(overwritten == 0);
}

static void test_evidence_reason(void)
{
    struct rdch_early_observation observation = {
        { RDCH_EARLY_I2C, 2, 0x15, 0, 0, 0 }, RDCH_PROTOCOL_I2C_TOUCHPAD,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PLATFORM_I2C, RDCH_EARLY_REASON_NONE
    };
    struct rdch_evidence entry = { 0 };

    rdch_early_init(&enhanced, RDCH_DRV_CORE386, 8, RDCH_LEVEL_OFF);
    CHECK(!rdch_early_publish(&enhanced, &observation));
    observation.reason = RDCH_EARLY_REASON_PLATFORM_ABSENT;
    CHECK(rdch_early_publish(&enhanced, &observation));
    CHECK(rdch_early_evidence(&enhanced, 0, answer, RDCH_EV_SIZE) == RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&entry, answer, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(entry.state == RDCH_STATE_DECLINED && entry.reason == RDCH_REASON_PLATFORM_ABSENT);

    observation.device.pci_loc = 3;
    observation.device.detection_id = 1;
    observation.state = RDCH_STATE_FALLBACK;
    observation.reason = RDCH_EARLY_REASON_INTERRUPT_POLLED;
    CHECK(rdch_early_publish(&enhanced, &observation));
    observation.reason = (enum rdch_early_reason)77;
    CHECK(!rdch_early_publish(&enhanced, &observation));
    CHECK(rdch_early_evidence(&enhanced, 1, answer, RDCH_EV_SIZE) == RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&entry, answer, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(entry.index == 1 && entry.pci_loc == 3 &&
          entry.state == RDCH_STATE_FALLBACK && entry.reason == RDCH_REASON_INTERRUPT_POLLED);

    observation.state = RDCH_STATE_SERVED;
    observation.reason = RDCH_EARLY_REASON_NONE;
    CHECK(rdch_early_publish(&enhanced, &observation));
    CHECK(rdch_early_evidence(&enhanced, 1, answer, RDCH_EV_SIZE) == RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&entry, answer, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(entry.index == 1 && entry.state == RDCH_STATE_SERVED && entry.reason == 0);
    CHECK(!rdch_early_evidence(&enhanced, 2, answer, sizeof(answer)));
}

static void test_handoff(void)
{
    struct rdch_early_observation observation = {
        { RDCH_EARLY_PS2, RDCH_UNKNOWN, 0, 0, 0, 0 }, RDCH_PROTOCOL_PS2,
        RDCH_STATE_FALLBACK, RDCH_ROUTE_PS2, RDCH_EARLY_REASON_PS2_PROTOCOL_LOST
    };
    static const char first[] = "DRAFT: ps2 #00: detected\n";
    static const char second[] = "DRAFT: i2c #01: detected\n";
    static const char third[] = "DRAFT: i2c #02: detected\n";
    struct rdch_evidence entry = { 0 };
    rdch_u32 before, offset;
    unsigned i;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_DIAG);
    CHECK(rdch_early_publish(&dos, &observation));
    observation.device.function = RDCH_EARLY_I2C;
    observation.device.pci_loc = 2;
    observation.protocol = RDCH_PROTOCOL_I2C_TOUCHPAD;
    observation.state = RDCH_STATE_SERVED;
    observation.route = RDCH_ROUTE_PLATFORM_I2C;
    observation.reason = RDCH_EARLY_REASON_NONE;
    for (i = 1; i < RDCH_EV_MAX; ++i) {
        observation.device.bus_addr = i;
        observation.device.detection_id = i;
        CHECK(rdch_early_publish(&dos, &observation));
    }
    before = rdch_early_log(&dos, answer, sizeof(answer), 0);
    offset = rdch_get32(answer + RDCH_LG_RING_OFFSET);
    CHECK(rdch_get32(answer + RDCH_LG_RING_BYTES) ==
          sizeof(first) - 1 + (RDCH_EV_MAX - 1) * (sizeof(second) - 1));
    CHECK(!memcmp(answer + RDCH_LG_SIZE, first, sizeof(first) - 1));
    CHECK(!memcmp(answer + offset, first, sizeof(first) - 1));
    CHECK(!memcmp(answer + offset + sizeof(first) - 1, second, sizeof(second) - 1));

    CHECK(!memcmp(answer + offset + sizeof(first) + sizeof(second) - 2,
                  third, sizeof(third) - 1));

    observation.device.detection_id = 0;
    observation.device.function = RDCH_EARLY_SMBUS;
    observation.device.pci_loc = 0x123;
    observation.device.bus_addr = 0x2c;
    observation.protocol = RDCH_PROTOCOL_ELAN_SMBUS;
    observation.route = RDCH_ROUTE_PS2_TO_SMBUS;
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_evidence(&dos, 0, answer, sizeof(answer)) == RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&entry, answer, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(entry.index == 0 && entry.function == RDCH_FN_SMBUS &&
          entry.pci_loc == 0x123 && entry.bus_addr == 0x2c &&
          entry.protocol == RDCH_PROTOCOL_ELAN_SMBUS && entry.state == RDCH_STATE_SERVED &&
          entry.route == RDCH_ROUTE_PS2_TO_SMBUS && entry.reason == 0);
    CHECK(!rdch_early_evidence(&dos, RDCH_EV_MAX, answer, sizeof(answer)));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 0) == before);

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_NORMAL);
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 0) == RDCH_LG_SIZE);
    CHECK(rdch_early_set_level(&dos, RDCH_LEVEL_DIAG));
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 0) == RDCH_LG_SIZE);
}

static void test_refusal_fields(void)
{
    const struct rdch_early_device device = { RDCH_EARLY_SMBUS, 0x123, 0x2c, 0, 0, 0 };
    struct rdch_refusal refusal = { 0 };
    rdch_u32 overwritten;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    CHECK(rdch_early_refuse(&dos, &device, RDCH_EARLY_UNAVAILABLE, 0, 1));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 1, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.step == RDCH_STEP_HANDOFF && refusal.reason == RDCH_REASON_SMBUS_NO_HOST);
    CHECK(!strcmp(refusal.text, "no SMBus host controller"));
}

static void test_fallback_refusal(void)
{
    const struct rdch_early_device device = { RDCH_EARLY_PS2, RDCH_UNKNOWN, 0, 0, 0, 0 };
    struct rdch_refusal refusal = { 0 };
    struct rdch_early_details details;
    rdch_u32 overwritten;

    details.reason = RDCH_EARLY_REASON_PS2_PROTOCOL_LOST;
    details.data.ps2_recovery.protocol = RDCH_PROTOCOL_ELAN;
    details.data.ps2_recovery.resets = 2;

    rdch_early_init(&enhanced, RDCH_DRV_CORE386, 8, RDCH_LEVEL_OFF);
    CHECK(!rdch_early_fallback(&enhanced, &device, RDCH_EARLY_REASON_NONE, 0, 0));
    CHECK(rdch_early_refusals(&enhanced, answer, sizeof(answer), 0, &overwritten) ==
          RDCH_LG_SIZE);
    CHECK(rdch_early_fallback(&enhanced, &device, RDCH_EARLY_REASON_PS2_PROTOCOL_LOST, &details, 1));
    CHECK(rdch_early_refusals(&enhanced, answer, sizeof(answer), 1, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.step == RDCH_STEP_PROTOCOL && refusal.reason == RDCH_REASON_PS2_PROTOCOL_LOST);
    CHECK(refusal.flags == RDCH_RF_F_FALLBACK && refusal.attempt == 1);
    CHECK(!strcmp(refusal.text, "pad left its protocol"));
    CHECK(rdch_early_started(&enhanced, &device, 2));
    CHECK(rdch_early_refusals(&enhanced, answer, sizeof(answer), 2, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.step == RDCH_STEP_CLEARED && refusal.reason == 0 && refusal.flags == 0 &&
          refusal.text[0] == 0 && refusal.uptime_ms == 2);
    CHECK(!rdch_early_started(&enhanced, &device, 3));
}

static void test_refusal_log(void)
{
    const struct rdch_early_observation observation = {
        { RDCH_EARLY_PS2, RDCH_UNKNOWN, RDCH_UNKNOWN, 7, 0, 0 }, RDCH_PROTOCOL_PS2,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PS2, RDCH_EARLY_REASON_SETTING
    };
    const struct rdch_early_device *device = &observation.device;
    const struct rdch_early_details details = {
        RDCH_EARLY_REASON_SETTING, { { RDCH_VALUE_PS2, 0 } }
    };
    static const char refused[] = "DRAFT: ps2 #00: refused: switched off by a setting\n";
    rdch_u32 overwritten, offset;
    struct rdch_refusal refusal;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_NORMAL);
    CHECK(rdch_early_refuse(&dos, device, RDCH_EARLY_DISABLED, &details, 0));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 0) == RDCH_LG_SIZE);
    CHECK(rdch_early_started(&dos, device, 0));
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_refuse(&dos, device, RDCH_EARLY_DISABLED, &details, 0));
    CHECK(rdch_early_refuse(&dos, device, RDCH_EARLY_DISABLED, &details, 1));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 1, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(overwritten == 0);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.attempt == 2 && refusal.reason == RDCH_REASON_SETTING);
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 1) ==
          RDCH_LG_SIZE + 4 * (sizeof(refused) - 1));
    offset = rdch_get32(answer + RDCH_LG_RING_OFFSET);
    CHECK(!memcmp(answer + offset, refused, sizeof(refused) - 1));
    CHECK(rdch_early_started(&dos, device, 2));
    CHECK(rdch_early_refuse(&dos, device, RDCH_EARLY_DISABLED, &details, 3));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 3) ==
          RDCH_LG_SIZE + 6 * (sizeof(refused) - 1));
}

static void check_wire_details(unsigned reason, rdch_u32 detail, rdch_u32 detail2)
{
    rdch_u32 overwritten;
    const rdch_u8 *wire = answer + RDCH_LG_SIZE;

    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 1, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(rdch_get32(wire + RDCH_RF_REASON) == reason);
    CHECK(rdch_get32(wire + RDCH_RF_DETAIL) == detail);
    CHECK(rdch_get32(wire + RDCH_RF_DETAIL2) == detail2);
}

static void test_wire_details(void)
{
    static struct rdch_early_diag saved;
    struct rdch_early_device device = { RDCH_EARLY_PS2, RDCH_UNKNOWN, 0, 0, 0, 0 };
    struct rdch_early_details details = {
        RDCH_EARLY_REASON_SETTING, { { RDCH_VALUE_DISABLE_MOUSE, 1 } }
    };
    struct rdch_early_outcome outcome = {
        RDCH_EARLY_REASON_PS2_PROTOCOL, RDCH_EARLY_DECLINE, 0, 0, 0
    };
    struct rdch_early_observation observation = {
        { RDCH_EARLY_PS2, RDCH_UNKNOWN, 0, 0, 0, 0 }, RDCH_PROTOCOL_PS2,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PS2, RDCH_EARLY_REASON_PS2_PROTOCOL
    };
    rdch_u32 overwritten;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    CHECK(!rdch_early_refuse(&dos, &device, RDCH_EARLY_DISABLED, 0, 1));
    CHECK(!rdch_early_fallback(&dos, &device, RDCH_EARLY_REASON_PS2_PROTOCOL, &details, 1));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 1, &overwritten) == RDCH_LG_SIZE);

    CHECK(rdch_early_refuse(&dos, &device, RDCH_EARLY_DISABLED, &details, 1));
    check_wire_details(RDCH_REASON_SETTING, RDCH_VALUE_DISABLE_MOUSE, 1);
    details.reason = RDCH_EARLY_REASON_PS2_PROTOCOL;
    details.data.ps2_probe.protocol = RDCH_PROTOCOL_ELAN;
    details.data.ps2_probe.response = 0xfe;
    outcome.details = &details;
    CHECK(!rdch_early_record(&dos, &device, &outcome, 2));
    check_wire_details(RDCH_REASON_SETTING, RDCH_VALUE_DISABLE_MOUSE, 1);
    CHECK(rdch_early_fallback(&dos, &device, RDCH_EARLY_REASON_PS2_PROTOCOL, &details, 2));
    check_wire_details(RDCH_REASON_PS2_PROTOCOL, RDCH_PROTOCOL_ELAN, 0xfe);
    CHECK(rdch_get32(answer + RDCH_LG_SIZE + RDCH_RF_FLAGS) == RDCH_RF_F_FALLBACK);
    CHECK(!rdch_early_publish(&dos, &observation));
    CHECK(!rdch_early_evidence(&dos, 0, answer, sizeof(answer)));
    observation.state = RDCH_STATE_FALLBACK;
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_evidence(&dos, 0, answer, sizeof(answer)) == RDCH_EV_SIZE);
    CHECK(rdch_get32(answer + RDCH_EV_REASON) == RDCH_REASON_PS2_PROTOCOL);
    CHECK(rdch_get32(answer + RDCH_EV_STATE) == RDCH_STATE_FALLBACK);
    CHECK(rdch_get32(answer + RDCH_EV_COMPANION_ADDR) == RDCH_UNKNOWN);
    CHECK(rdch_get32(answer + RDCH_EV_COMPANION_PCI) == RDCH_UNKNOWN);
    memcpy(&saved, &dos, sizeof(saved));
    outcome.disposition = RDCH_EARLY_FALLBACK;
    device.function = RDCH_EARLY_I2C;
    CHECK(!rdch_early_record(&dos, &device, &outcome, 3));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    device.function = RDCH_EARLY_PS2;
    observation.device.function = RDCH_EARLY_I2C;
    CHECK(!rdch_early_publish(&dos, &observation));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    observation.device.function = RDCH_EARLY_PS2;
    observation.protocol = RDCH_PROTOCOL_I2C_KEYBOARD;
    CHECK(!rdch_early_publish(&dos, &observation));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    observation.protocol = RDCH_PROTOCOL_ELAN;
    CHECK(!rdch_early_publish(&dos, &observation));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    observation.protocol = RDCH_PROTOCOL_PS2;
    observation.route = RDCH_ROUTE_PLATFORM_I2C;
    CHECK(!rdch_early_publish(&dos, &observation));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    details.reason = RDCH_EARLY_REASON_PS2_PROTOCOL_LOST;
    details.data.ps2_recovery.protocol = RDCH_PROTOCOL_ELAN;
    details.data.ps2_recovery.resets = 4;
    CHECK(rdch_early_fallback(&dos, &device, RDCH_EARLY_REASON_PS2_PROTOCOL_LOST, &details, 3));
    check_wire_details(RDCH_REASON_PS2_PROTOCOL_LOST, RDCH_PROTOCOL_ELAN, 4);

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    device.function = RDCH_EARLY_SERIAL;
    device.bus_addr = 2;
    details.reason = RDCH_EARLY_REASON_SERIAL_NO_ANSWER;
    details.data.com_port = 2;
    CHECK(rdch_early_refuse(&dos, &device, RDCH_EARLY_UNAVAILABLE, &details, 4));
    check_wire_details(RDCH_REASON_SERIAL_NO_ANSWER, 2, 0);
}

static void test_device_lines(void)
{
    struct rdch_early_observation observation = {
        { RDCH_EARLY_I2C, 2, 0x15, 41, 0, 0 }, RDCH_PROTOCOL_I2C_TOUCHPAD,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PLATFORM_I2C,
        RDCH_EARLY_REASON_PLATFORM_ABSENT
    };
    static const char lines[] =
        "DRAFT: i2c #00: detected\n"
        "DRAFT: i2c #01: detected\n"
        "DRAFT: i2c #01: refused: served by another driver\n"
        "DRAFT: i2c #00: refused: the platform's I2C driver is not running\n"
        "DRAFT: i2c #00: stopped\n";
    const struct rdch_early_device first = observation.device;
    rdch_u32 offset, overwritten;
    struct rdch_refusal refusal;

    rdch_early_init(&enhanced, RDCH_DRV_CORE386, 8, RDCH_LEVEL_DIAG);
    CHECK(rdch_early_publish(&enhanced, &observation));
    observation.device.bus_addr = 0x16;
    observation.device.detection_id = 99;
    observation.reason = RDCH_EARLY_REASON_OTHER_DRIVER;
    CHECK(rdch_early_publish(&enhanced, &observation));
    CHECK(rdch_early_refuse(&enhanced, &observation.device, RDCH_EARLY_CONFLICT, 0, 1));
    CHECK(rdch_early_refuse(&enhanced, &first, RDCH_EARLY_UNAVAILABLE, 0, 2));
    CHECK(rdch_early_event(&enhanced, &first, RDCH_EARLY_STOP));
    CHECK(rdch_early_log(&enhanced, answer, sizeof(answer), 3) > RDCH_LG_SIZE);
    offset = rdch_get32(answer + RDCH_LG_RING_OFFSET);
    CHECK(rdch_get32(answer + RDCH_LG_RING_BYTES) == sizeof(lines) - 1);
    CHECK(!memcmp(answer + offset, lines, sizeof(lines) - 1));
    CHECK(rdch_early_refusals(&enhanced, answer, sizeof(answer), 3, &overwritten) ==
          RDCH_LG_SIZE + 2 * RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.id.bus_addr == 0x16 && refusal.reason == RDCH_REASON_OTHER_DRIVER);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE + RDCH_RF_SIZE, RDCH_RF_SIZE) ==
          RDCH_READ_OK);
    CHECK(refusal.id.bus_addr == 0x15 && refusal.reason == RDCH_REASON_PLATFORM_ABSENT);
}


static const struct rdch_early_acpi_path tpd0 = { {
    RDCH_EARLY_NAME('_', 'S', 'B', '_'), RDCH_EARLY_NAME('I', '2', 'C', '0'),
    RDCH_EARLY_NAME('T', 'P', 'D', '0')
} };
static const struct rdch_early_pnp_id syna3602 = { {
    RDCH_EARLY_NAME('S', 'Y', 'N', 'A'), RDCH_EARLY_NAME('3', '6', '0', '2')
} };
static const char tpd0_text[] = "\\_SB_.I2C0.TPD0";

static void test_pending_identity(void)
{
    struct rdch_early_observation first = {
        { RDCH_EARLY_I2C, RDCH_UNKNOWN, 0x15, 41, &tpd0, &syna3602 }, RDCH_PROTOCOL_I2C_TOUCHPAD,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PLATFORM_I2C,
        RDCH_EARLY_REASON_PLATFORM_ABSENT
    };
    struct rdch_early_observation second = first;
    struct rdch_refusal refusal;
    rdch_u32 overwritten, offset;
    static const char lines[] =
        "DRAFT: i2c #00: refused: the platform's I2C driver is not running\n"
        "DRAFT: i2c #00: refused: served by another driver\n"
        "DRAFT: i2c #01: refused: the platform's I2C driver is not running\n";

    second.device.detection_id = 99;
    rdch_early_init(&enhanced, RDCH_DRV_CORE386, 8, RDCH_LEVEL_NORMAL);
    CHECK(rdch_early_refuse(&enhanced, &first.device, RDCH_EARLY_UNAVAILABLE, 0, 1));
    CHECK(rdch_early_refusals(&enhanced, answer, sizeof(answer), 1, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.flags == RDCH_RF_F_PLATFORM_ABSENT);
    CHECK(!strcmp(refusal.id.acpi_path, tpd0_text));
    CHECK(!memcmp(refusal.id.pnp_hid, "SYNA3602", 8));
    CHECK(rdch_early_refuse(&enhanced, &first.device, RDCH_EARLY_UNAVAILABLE, 0, 1));
    CHECK(rdch_early_refuse(&enhanced, &first.device, RDCH_EARLY_CONFLICT, 0, 2));
    CHECK(rdch_early_refuse(&enhanced, &second.device, RDCH_EARLY_UNAVAILABLE, 0, 2));
    CHECK(rdch_early_publish(&enhanced, &first));
    CHECK(rdch_early_publish(&enhanced, &second));
    CHECK(rdch_early_publish(&enhanced, &first));
    CHECK(!rdch_early_event(&enhanced, &second.device, RDCH_EARLY_STOP));
    CHECK(rdch_early_evidence(&enhanced, 1, answer, sizeof(answer)) == RDCH_EV_SIZE);
    CHECK(!strcmp((const char *)answer + RDCH_EV_ACPI_PATH, tpd0_text));
    CHECK(!memcmp(answer + RDCH_EV_PNP_ID, "SYNA3602", 8));
    CHECK(rdch_early_log(&enhanced, answer, sizeof(answer), 3) > RDCH_LG_SIZE);
    offset = rdch_get32(answer + RDCH_LG_RING_OFFSET);
    CHECK(rdch_get32(answer + RDCH_LG_RING_BYTES) == sizeof(lines) - 1);
    CHECK(!memcmp(answer + offset, lines, sizeof(lines) - 1));
    CHECK(rdch_early_started(&enhanced, &first.device, 4));
    CHECK(!rdch_early_started(&enhanced, &first.device, 4));
    CHECK(rdch_early_refusals(&enhanced, answer, sizeof(answer), 4, &overwritten) ==
          RDCH_LG_SIZE + 2 * RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE + RDCH_RF_SIZE, RDCH_RF_SIZE) ==
          RDCH_READ_OK);
    CHECK(refusal.reason == RDCH_REASON_PLATFORM_ABSENT && refusal.attempt == 1);
    CHECK(!strcmp(refusal.id.acpi_path, tpd0_text));
    CHECK(rdch_early_started(&enhanced, &second.device, 5));
}
static void test_pending_capacity(void)
{
    struct rdch_early_observation obs = {
        { RDCH_EARLY_I2C, RDCH_UNKNOWN, 0x15, 0, 0, 0 }, RDCH_PROTOCOL_I2C_TOUCHPAD,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PLATFORM_I2C, RDCH_EARLY_REASON_OTHER_DRIVER
    };
    const struct rdch_early_device first = obs.device;
    static const char line[] = "DRAFT: i2c #00: refused: served by another driver\n";
    unsigned i;
    rdch_u32 offset;

    rdch_early_init(&dos, RDCH_DRV_DOS, 8, RDCH_LEVEL_NORMAL);
    for (i = 0; i < RDCH_EV_MAX; ++i) {
        obs.device.detection_id = RDCH_EV_MAX + i;
        CHECK(rdch_early_refuse(&dos, &obs.device, RDCH_EARLY_CONFLICT, 0, 1));
    }
    for (i = 0; i < RDCH_EV_MAX; ++i) {
        obs.device.detection_id = i;
        CHECK(rdch_early_publish(&dos, &obs));
    }
    for (i = 0; i < RDCH_ONCE_MAX; ++i) {
        obs.device.detection_id = RDCH_EV_MAX + i;
        CHECK(!rdch_early_publish(&dos, &obs));
        CHECK(rdch_early_refuse(&dos, &obs.device, RDCH_EARLY_CONFLICT, 0, 2));
    }
    CHECK(rdch_early_refuse(&dos, &first, RDCH_EARLY_CONFLICT, 0, 3));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 4) > RDCH_LG_SIZE);
    offset = rdch_get32(answer + RDCH_LG_RING_OFFSET);
    CHECK(rdch_get32(answer + RDCH_LG_RING_BYTES) == sizeof(line) - 1);
    CHECK(!memcmp(answer + offset, line, sizeof(line) - 1));

    rdch_early_init(&dos, RDCH_DRV_DOS, 8, RDCH_LEVEL_NORMAL);
    obs.device = first;
    CHECK(rdch_early_refuse(&dos, &first, RDCH_EARLY_UNAVAILABLE, 0, 1));
    CHECK(rdch_early_started(&dos, &first, 2));
    for (i = 0; i < RDCH_ONCE_MAX; ++i) {
        CHECK(rdch_early_refuse(&dos, &first, RDCH_EARLY_CONFLICT, 0, 1));
        CHECK(rdch_early_started(&dos, &first, 2));
    }
    CHECK(rdch_early_refuse(&dos, &first, RDCH_EARLY_CONFLICT, 0, 3));
    CHECK(rdch_early_publish(&dos, &obs));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 5) > RDCH_LG_SIZE);
    offset = rdch_get32(answer + RDCH_LG_RING_OFFSET);
    CHECK(rdch_get32(answer + RDCH_LG_RING_BYTES) ==
          (RDCH_ONCE_MAX + 1) * (sizeof(line) - 1));
    for (i = 0; i <= RDCH_ONCE_MAX; ++i)
        CHECK(!memcmp(answer + offset + i * (sizeof(line) - 1), line, sizeof(line) - 1));
    CHECK(rdch_early_refuse(&dos, &first, RDCH_EARLY_CONFLICT, 0, 6));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 7) > RDCH_LG_SIZE);
    CHECK(rdch_get32(answer + RDCH_LG_RING_BYTES) ==
          (RDCH_ONCE_MAX + 1) * (sizeof(line) - 1));
}

static void test_selected_cause(void)
{
    struct rdch_early_observation observation = {
        { RDCH_EARLY_I2C, 2, 0x15, 0, 0, 0 }, RDCH_PROTOCOL_I2C_TOUCHPAD,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PLATFORM_I2C, RDCH_EARLY_REASON_INTERRUPT_POLLED
    };
    struct rdch_early_device device = { RDCH_EARLY_I2C, 2, 0x15, 0, 0, 0 };
    struct rdch_early_outcome outcome = {
        RDCH_EARLY_REASON_HID_RESET, RDCH_EARLY_DECLINE, 0, 500, 500
    };
    struct rdch_refusal refusal;
    rdch_u32 overwritten;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    CHECK(rdch_early_record(&dos, &device, &outcome, 1));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 1, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.reason == RDCH_REASON_HID_RESET && refusal.step == RDCH_STEP_POWER);
    CHECK(refusal.flags == 0 && refusal.waited_ms == 500 && refusal.wait_limit_ms == 500);
    CHECK(!strcmp(refusal.text, "no answer to the reset"));
    outcome.disposition = RDCH_EARLY_FALLBACK;
    CHECK(rdch_early_record(&dos, &device, &outcome, 1));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 1, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(refusal.reason == RDCH_REASON_HID_RESET && refusal.flags == RDCH_RF_F_FALLBACK);
    outcome.disposition = (enum rdch_early_disposition)99;
    CHECK(!rdch_early_record(&dos, &device, &outcome, 1));

    outcome.reason = RDCH_EARLY_REASON_INTERRUPT_POLLED;
    outcome.disposition = RDCH_EARLY_DECLINE;
    CHECK(!rdch_early_record(&dos, &device, &outcome, 1));
    outcome.disposition = RDCH_EARLY_FALLBACK;
    CHECK(rdch_early_record(&dos, &device, &outcome, 1));
    check_wire_details(RDCH_REASON_INTERRUPT_POLLED, 0, 0);
    CHECK(!rdch_early_publish(&dos, &observation));
    observation.state = RDCH_STATE_FALLBACK;
    CHECK(rdch_early_publish(&dos, &observation));

    device.function = RDCH_EARLY_SMBUS;
    device.bus_addr = 0x2c;
    outcome.reason = RDCH_EARLY_REASON_SMBUS_NO_ANSWER;
    outcome.disposition = RDCH_EARLY_FALLBACK;
    outcome.waited_ms = 80;
    outcome.wait_limit_ms = 60;
    CHECK(rdch_early_record(&dos, &device, &outcome, 2));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 2, &overwritten) ==
          RDCH_LG_SIZE + 2 * RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE + RDCH_RF_SIZE, RDCH_RF_SIZE) ==
          RDCH_READ_OK);
    CHECK(refusal.reason == RDCH_REASON_SMBUS_NO_ANSWER && refusal.step == RDCH_STEP_HANDOFF);
    CHECK(refusal.flags == RDCH_RF_F_FALLBACK && refusal.detail == 0x2c);
    CHECK(refusal.waited_ms == 80 && refusal.wait_limit_ms == 60);
    CHECK(!strcmp(refusal.text, "pad does not answer on SMBus"));
}

static void test_handoff_lines(void)
{
    struct rdch_early_observation observation = {
        { RDCH_EARLY_PS2, RDCH_UNKNOWN, RDCH_UNKNOWN, 13, 0, 0 },
        RDCH_PROTOCOL_PS2, RDCH_STATE_DECLINED, RDCH_ROUTE_PS2, RDCH_EARLY_REASON_OTHER_DRIVER
    };
    static const char ps2[] = "DRAFT: ps2 #00: refused: served by another driver\n";
    static const char smbus[] = "DRAFT: smbus #00: refused: served by another driver\n";
    rdch_u32 offset;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_NORMAL);
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_refuse(&dos, &observation.device, RDCH_EARLY_CONFLICT, 0, 1));
    observation.device.function = RDCH_EARLY_SMBUS;
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_refuse(&dos, &observation.device, RDCH_EARLY_CONFLICT, 0, 2));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 2) == RDCH_LG_SIZE + 2 * (sizeof(ps2) - 1));
    offset = rdch_get32(answer + RDCH_LG_RING_OFFSET);
    CHECK(!memcmp(answer + offset, ps2, sizeof(ps2) - 1));
    CHECK(rdch_early_started(&dos, &observation.device, 3));
    CHECK(rdch_early_refuse(&dos, &observation.device, RDCH_EARLY_CONFLICT, 0, 4));
    CHECK(rdch_early_log(&dos, answer, sizeof(answer), 4) ==
          RDCH_LG_SIZE + 2 * (sizeof(ps2) + sizeof(smbus) - 2));
    offset = rdch_get32(answer + RDCH_LG_RING_OFFSET);
    CHECK(!memcmp(answer + offset + sizeof(ps2) - 1, smbus, sizeof(smbus) - 1));
}

static void test_refusal_association(void)
{
    struct rdch_early_observation observation = {
        { RDCH_EARLY_I2C, RDCH_UNKNOWN, 0x15, 0, 0, 0 },
        RDCH_PROTOCOL_I2C_TOUCHPAD, RDCH_STATE_DECLINED, RDCH_ROUTE_PLATFORM_I2C,
        RDCH_EARLY_REASON_OTHER_DRIVER
    };
    struct rdch_refusal first, second;
    rdch_u32 overwritten;
    unsigned i;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        observation.device.detection_id = 100 + i;
        CHECK(rdch_early_publish(&dos, &observation));
    }
    for (i = RDCH_RF_SLOTS; i != 0; --i) {
        observation.device.detection_id = 99 + i;
        CHECK(rdch_early_refuse(&dos, &observation.device,
              i == RDCH_RF_SLOTS ? RDCH_EARLY_CONFLICT : RDCH_EARLY_UNAVAILABLE, 0,
              RDCH_RF_SLOTS - i));
    }
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 10, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SLOTS * RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&first, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(rdch_refusal_read(&second, answer + RDCH_LG_SIZE + RDCH_RF_SIZE, RDCH_RF_SIZE) ==
          RDCH_READ_OK);
    CHECK(rdch_same_identity(&first.id, &second.id) && first.reason != second.reason);
    for (i = 0; i < RDCH_RF_SLOTS; ++i)
        CHECK(rdch_early_refusal_evidence(&dos, i) == RDCH_RF_SLOTS - 1 - i);
    CHECK(rdch_early_refusal_evidence(&dos, RDCH_RF_SLOTS) == RDCH_UNKNOWN);

    observation.device.detection_id = 500;
    CHECK(rdch_early_refuse(&dos, &observation.device, RDCH_EARLY_UNAVAILABLE, 0, 11));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 11, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SLOTS * RDCH_RF_SIZE);
    CHECK(overwritten == 1 && rdch_get32(answer + RDCH_LG_SIZE + RDCH_RF_UPTIME_MS) == 11);
    CHECK(rdch_early_refusal_evidence(&dos, 0) == RDCH_UNKNOWN);
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_refusal_evidence(&dos, 0) == RDCH_RF_SLOTS);
    CHECK(rdch_early_refusal_evidence(&dos, 1) == RDCH_RF_SLOTS - 2);
}

/* A cause must belong to the device's function, and the pair of state and
 * reason must name the cause that section 5 asks for. A rejected call
 * leaves both stores unchanged. */
static void test_cause_function(void)
{
    static struct rdch_early_diag saved;
    struct rdch_early_device device = { RDCH_EARLY_I2C, RDCH_UNKNOWN, 0x15, 0, 0, 0 };
    struct rdch_early_observation observation = {
        { RDCH_EARLY_I2C, RDCH_UNKNOWN, 0x15, 0, 0, 0 }, RDCH_PROTOCOL_I2C_MOUSE,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PLATFORM_I2C, RDCH_EARLY_REASON_SMBUS_NO_ANSWER
    };
    struct rdch_early_outcome outcome = {
        RDCH_EARLY_REASON_SMBUS_NO_ANSWER, RDCH_EARLY_DECLINE, 0, 0, 0
    };
    static const struct { enum rdch_early_function function; enum rdch_early_reason reason; } wrong[] = {
        { RDCH_EARLY_I2C, RDCH_EARLY_REASON_SMBUS_NO_ANSWER },
        { RDCH_EARLY_I2C, RDCH_EARLY_REASON_PS2_NO_DEVICE },
        { RDCH_EARLY_PS2, RDCH_EARLY_REASON_PLATFORM_ABSENT },
        { RDCH_EARLY_PS2, RDCH_EARLY_REASON_SMBUS_NO_HOST },
        { RDCH_EARLY_SMBUS, RDCH_EARLY_REASON_HID_RESET },
        { RDCH_EARLY_SERIAL, RDCH_EARLY_REASON_PS2_PROTOCOL_LOST },
        { RDCH_EARLY_SERIAL, RDCH_EARLY_REASON_ACPI_NOT_PRESENT },
        { RDCH_EARLY_PAD, RDCH_EARLY_REASON_SMBUS_PAD_ID },
        { RDCH_EARLY_PAD, RDCH_EARLY_REASON_PS2_NO_DEVICE },
        { RDCH_EARLY_PAD, RDCH_EARLY_REASON_PS2_RESET },
        { RDCH_EARLY_PAD, RDCH_EARLY_REASON_PS2_PROTOCOL_LOST },
        { RDCH_EARLY_I2C, RDCH_EARLY_REASON_PS2_NO_INTERRUPT },
        { RDCH_EARLY_SMBUS, RDCH_EARLY_REASON_INTERRUPT_POLLED }
    };
    unsigned i;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_DIAG);
    memcpy(&saved, &dos, sizeof(saved));
    CHECK(!rdch_early_publish(&dos, &observation));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    CHECK(!rdch_early_record(&dos, &device, &outcome, 1));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    for (i = 0; i < sizeof(wrong) / sizeof(wrong[0]); ++i) {
        device.function = wrong[i].function;
        observation.device.function = wrong[i].function;
        observation.reason = wrong[i].reason;
        outcome.reason = wrong[i].reason;
        CHECK(!rdch_early_record(&dos, &device, &outcome, 1));
        outcome.disposition = RDCH_EARLY_FALLBACK;
        CHECK(!rdch_early_record(&dos, &device, &outcome, 1));
        outcome.disposition = RDCH_EARLY_DECLINE;
        CHECK(!rdch_early_publish(&dos, &observation));
        CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    }

    /* Served by another driver names its cause. */
    device.function = RDCH_EARLY_I2C;
    observation.device.function = RDCH_EARLY_I2C;
    observation.state = RDCH_STATE_OTHER_DRIVER;
    observation.reason = RDCH_EARLY_REASON_NONE;
    CHECK(!rdch_early_publish(&dos, &observation));
    observation.reason = RDCH_EARLY_REASON_SETTING;
    CHECK(!rdch_early_publish(&dos, &observation));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    observation.reason = RDCH_EARLY_REASON_OTHER_DRIVER;
    CHECK(rdch_early_publish(&dos, &observation));

    /* The same causes on their own functions are accepted. */
    device.function = RDCH_EARLY_SMBUS;
    device.detection_id = 1;
    outcome.reason = RDCH_EARLY_REASON_SMBUS_NO_ANSWER;
    CHECK(rdch_early_record(&dos, &device, &outcome, 2));
    device.function = RDCH_EARLY_SERIAL;
    CHECK(rdch_early_refuse(&dos, &device, RDCH_EARLY_CONFLICT, 0, 4));

    /* Record 0007 section 6: the touch pad function carries coexistence
     * causes only; the PS/2 hardware causes belong to the PS/2 function. */
    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    device.function = RDCH_EARLY_PAD;
    memcpy(&saved, &dos, sizeof(saved));
    CHECK(!rdch_early_refuse(&dos, &device, RDCH_EARLY_UNAVAILABLE, 0, 3));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    CHECK(rdch_early_refuse(&dos, &device, RDCH_EARLY_CONFLICT, 0, 3));
    {
        struct rdch_early_details which;

        which.reason = RDCH_EARLY_REASON_PLATFORM_INPUT_ACTIVE;
        which.data.bus_probe.detail = RDCH_FN_TOUCHPAD;
        which.data.bus_probe.detail2 = 0;
        outcome.reason = RDCH_EARLY_REASON_PLATFORM_INPUT_ACTIVE;
        outcome.details = &which;
        CHECK(rdch_early_record(&dos, &device, &outcome, 3));
        check_wire_details(RDCH_REASON_PLATFORM_INPUT_ACTIVE, RDCH_FN_TOUCHPAD, 0);
        outcome.details = 0;
    }

    /* The PS/2 aux port without its interrupt: polled as a fallback
     * (reason 23) or declined (reason 34), as ps2.c records on 9x. */
    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_OFF);
    device.function = RDCH_EARLY_PS2;
    device.detection_id = 2;
    CHECK(rdch_early_fallback(&dos, &device, RDCH_EARLY_REASON_INTERRUPT_POLLED, 0, 5));
    check_wire_details(RDCH_REASON_INTERRUPT_POLLED, 0, 0);
    outcome.reason = RDCH_EARLY_REASON_PS2_NO_INTERRUPT;
    outcome.disposition = RDCH_EARLY_DECLINE;
    CHECK(rdch_early_record(&dos, &device, &outcome, 6));
    check_wire_details(RDCH_REASON_PS2_NO_INTERRUPT, 0, 0);
    observation.device = device;
    observation.protocol = RDCH_PROTOCOL_PS2;
    observation.route = RDCH_ROUTE_PS2;
    observation.state = RDCH_STATE_FALLBACK;
    observation.reason = RDCH_EARLY_REASON_INTERRUPT_POLLED;
    CHECK(rdch_early_publish(&dos, &observation));
    observation.state = RDCH_STATE_DECLINED;
    observation.reason = RDCH_EARLY_REASON_PS2_NO_INTERRUPT;
    CHECK(rdch_early_publish(&dos, &observation));
}

/* The collector takes discovery names as ACPI name segments and id words,
 * never as free text, and refuses a value outside that schema. */
static void test_identity_schema(void)
{
    static struct rdch_early_diag saved;
    static const struct rdch_early_acpi_path deep = { {
        RDCH_EARLY_NAME('_', 'S', 'B', '_'), RDCH_EARLY_NAME('P', 'C', 'I', '0'),
        RDCH_EARLY_NAME('I', '2', 'C', '1'), RDCH_EARLY_NAME('A', 'B', 'C', 'D'),
        RDCH_EARLY_NAME('A', 'B', 'C', 'D'), RDCH_EARLY_NAME('A', 'B', 'C', 'D'),
        RDCH_EARLY_NAME('A', 'B', 'C', 'D'), RDCH_EARLY_NAME('A', 'B', 'C', 'D'),
        RDCH_EARLY_NAME('T', 'P', 'D', '0')
    } };
    static const struct rdch_early_pnp_id pnp0c50 = { {
        RDCH_EARLY_NAME('P', 'N', 'P', '0'), RDCH_EARLY_NAME('C', '5', '0', 0)
    } };
    static const struct rdch_early_acpi_path bad_path[] = {
        { { 0 } },
        { { RDCH_EARLY_NAME('_', 'S', 'B', 'a') } },
        { { RDCH_EARLY_NAME('1', 'S', 'B', '_') } },
        { { RDCH_EARLY_NAME('_', 'S', 'B', 0) } },
        { { RDCH_EARLY_NAME('_', 'S', 'B', '_'), 0, RDCH_EARLY_NAME('T', 'P', 'D', '0') } }
    };
    static const struct rdch_early_pnp_id bad_id[] = {
        { { 0, 0 } },
        { { RDCH_EARLY_NAME('P', 'N', 'P', 0), RDCH_EARLY_NAME('C', '5', '0', '0') } },
        { { RDCH_EARLY_NAME('P', 'N', 'P', '0'), RDCH_EARLY_NAME('C', 0, '0', 0) } },
        { { RDCH_EARLY_NAME('p', 'n', 'p', '0'), 0 } },
        { { RDCH_EARLY_NAME('P', 'N', 'P', 0x80), 0 } }
    };
    struct rdch_early_observation observation = {
        { RDCH_EARLY_I2C, RDCH_UNKNOWN, 0x2c, 3, &deep, &pnp0c50 }, RDCH_PROTOCOL_I2C_TOUCHPAD,
        RDCH_STATE_DECLINED, RDCH_ROUTE_PLATFORM_I2C, RDCH_EARLY_REASON_HID_RESET
    };
    struct rdch_early_details details;
    struct rdch_early_device device = { RDCH_EARLY_PS2, RDCH_UNKNOWN, 0, 4, 0, 0 };
    struct rdch_refusal refusal;
    rdch_u32 overwritten;
    unsigned i;

    rdch_early_init(&dos, RDCH_DRV_DOS, 7, RDCH_LEVEL_DIAG);
    CHECK(rdch_early_publish(&dos, &observation));
    CHECK(rdch_early_refuse(&dos, &observation.device, RDCH_EARLY_UNAVAILABLE, 0, 1));
    CHECK(rdch_early_refusals(&dos, answer, sizeof(answer), 1, &overwritten) ==
          RDCH_LG_SIZE + RDCH_RF_SIZE);
    CHECK(rdch_refusal_read(&refusal, answer + RDCH_LG_SIZE, RDCH_RF_SIZE) == RDCH_READ_OK);
    CHECK(!strcmp(refusal.id.acpi_path,
                  "\\_SB_.PCI0.I2C1.ABCD.ABCD.ABCD.ABCD.ABCD.TPD0"));
    CHECK(!strcmp(refusal.id.pnp_hid, "PNP0C50"));

    memcpy(&saved, &dos, sizeof(saved));
    for (i = 0; i < sizeof(bad_path) / sizeof(bad_path[0]); ++i) {
        observation.device.acpi_path = &bad_path[i];
        CHECK(!rdch_early_publish(&dos, &observation));
        CHECK(!rdch_early_refuse(&dos, &observation.device, RDCH_EARLY_CONFLICT, 0, 2));
        CHECK(!rdch_early_started(&dos, &observation.device, 2));
        CHECK(!rdch_early_event(&dos, &observation.device, RDCH_EARLY_STOP));
    }
    observation.device.acpi_path = &deep;
    for (i = 0; i < sizeof(bad_id) / sizeof(bad_id[0]); ++i) {
        observation.device.pnp_hid = &bad_id[i];
        CHECK(!rdch_early_publish(&dos, &observation));
        CHECK(!rdch_early_refuse(&dos, &observation.device, RDCH_EARLY_CONFLICT, 0, 2));
    }
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));

    /* The mouse-port answer is one byte and the COM port a port number. */
    details.reason = RDCH_EARLY_REASON_PS2_PROTOCOL;
    details.data.ps2_probe.protocol = RDCH_PROTOCOL_SYNAPTICS;
    details.data.ps2_probe.response = 0x100;
    CHECK(!rdch_early_fallback(&dos, &device, RDCH_EARLY_REASON_PS2_PROTOCOL, &details, 3));
    details.data.ps2_probe.protocol = 99;
    details.data.ps2_probe.response = 0xfa;
    CHECK(!rdch_early_fallback(&dos, &device, RDCH_EARLY_REASON_PS2_PROTOCOL, &details, 3));
    details.reason = RDCH_EARLY_REASON_SETTING;
    details.data.setting.code = RDCH_VALUE_ACPI_STA;
    details.data.setting.value = 0;
    CHECK(!rdch_early_refuse(&dos, &device, RDCH_EARLY_DISABLED, &details, 3));
    device.function = RDCH_EARLY_SERIAL;
    details.reason = RDCH_EARLY_REASON_SERIAL_NO_ANSWER;
    details.data.com_port = 0;
    CHECK(!rdch_early_refuse(&dos, &device, RDCH_EARLY_UNAVAILABLE, &details, 3));
    details.data.com_port = 5;
    CHECK(!rdch_early_refuse(&dos, &device, RDCH_EARLY_UNAVAILABLE, &details, 3));
    CHECK(!memcmp(&saved, &dos, sizeof(saved)));
    details.data.com_port = 4;
    CHECK(rdch_early_refuse(&dos, &device, RDCH_EARLY_UNAVAILABLE, &details, 3));
}

int main(void)
{
    test_log();
    test_records();
    test_evidence_reason();
    test_handoff();
    test_refusal_fields();
    test_fallback_refusal();
    test_refusal_log();
    test_device_lines();
    test_wire_details();
    test_pending_identity();
    test_pending_capacity();
    test_selected_cause();
    test_handoff_lines();
    test_refusal_association();
    test_cause_function();
    test_identity_schema();
    if (!failures)
        puts("Slice 6 collector host tests passed");
    return failures != 0;
}
