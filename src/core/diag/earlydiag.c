/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchearlydiag.h"

struct early_function {
    enum rdch_early_function function;
    const char *name;
    enum rdch_early_reason missing_reason;
};

static const struct early_function functions[] = {
    { RDCH_EARLY_PS2, "ps2", RDCH_EARLY_REASON_PS2_NO_DEVICE },
    { RDCH_EARLY_SMBUS, "smbus", RDCH_EARLY_REASON_SMBUS_NO_HOST },
    { RDCH_EARLY_I2C, "i2c", RDCH_EARLY_REASON_PLATFORM_ABSENT },
    { RDCH_EARLY_SERIAL, "serial touch", RDCH_EARLY_REASON_SERIAL_NO_ANSWER },
    /* Record 0007 section 6: a coexistence refusal only, so no device cause. */
    { RDCH_EARLY_PAD, "touch pad", RDCH_EARLY_REASON_NONE }
};

struct early_reason {
    enum rdch_early_reason reason;
    unsigned step;
    const char *text;
    unsigned detail_count;
    unsigned functions; /* The functions whose start can fail this way. */
};

#define FN(f) (1U << (f))
#define FN_ALL (FN(RDCH_EARLY_PS2) | FN(RDCH_EARLY_SMBUS) | FN(RDCH_EARLY_I2C) | \
                FN(RDCH_EARLY_SERIAL) | FN(RDCH_EARLY_PAD))
#define FN_I2C FN(RDCH_EARLY_I2C)
#define FN_SMB FN(RDCH_EARLY_SMBUS)
#define FN_PS2 FN(RDCH_EARLY_PS2)
#define FN_HOLD (FN_PS2 | FN_SMB | FN_I2C | FN(RDCH_EARLY_PAD))

/* Record 0006, sections 4.3 and 4.4. */
static const struct early_reason reasons[] = {
    { RDCH_EARLY_REASON_SETTING, RDCH_STEP_SETTING, "switched off by a setting", 0, FN_ALL },
    { RDCH_EARLY_REASON_OTHER_DRIVER, RDCH_STEP_COEXISTENCE, "served by another driver", 0, FN_ALL },
    { RDCH_EARLY_REASON_PLATFORM_ABSENT, RDCH_STEP_PLATFORM, "the platform's I2C driver is not running", 0, FN_I2C },
    { RDCH_EARLY_REASON_PLATFORM_INPUT_ACTIVE, RDCH_STEP_COEXISTENCE, "the platform's input driver is active", 1, FN_HOLD },
    /* Record 0007 section 9: an I2C device or the PS/2 aux port without its interrupt. */
    { RDCH_EARLY_REASON_INTERRUPT_POLLED, RDCH_STEP_RESOURCES, "no interrupt: polled", 0, FN_I2C | FN_PS2 },
    { RDCH_EARLY_REASON_PS2_NO_INTERRUPT, RDCH_STEP_RESOURCES, "no interrupt from the PS/2 mouse port", 0, FN_PS2 },
    { RDCH_EARLY_REASON_PS2_NO_DEVICE, RDCH_STEP_IDENTIFY, "no device on the PS/2 mouse port", 0, FN_PS2 },
    { RDCH_EARLY_REASON_PS2_PROTOCOL, RDCH_STEP_PROTOCOL, "pad protocol not entered", 0, FN_PS2 },
    { RDCH_EARLY_REASON_PS2_PROTOCOL_LOST, RDCH_STEP_PROTOCOL, "pad left its protocol", 0, FN_PS2 },
    { RDCH_EARLY_REASON_SMBUS_NO_HOST, RDCH_STEP_HANDOFF, "no SMBus host controller", 0, FN_SMB },
    { RDCH_EARLY_REASON_SERIAL_NO_ANSWER, RDCH_STEP_IDENTIFY, "serial touch port could not be opened, configured or read", 0, FN(RDCH_EARLY_SERIAL) },
    { RDCH_EARLY_REASON_PLATFORM_TOO_OLD, RDCH_STEP_PLATFORM, "the platform's I2C driver is too old", 2, FN_I2C },
    { RDCH_EARLY_REASON_PCI_NOT_FOUND, RDCH_STEP_CONTROLLER, "PCI function not found", 0, FN_I2C | FN_SMB },
    { RDCH_EARLY_REASON_CONTROLLER_OPEN, RDCH_STEP_CONTROLLER, "controller does not open", 1, FN_I2C | FN_SMB },
    { RDCH_EARLY_REASON_ACPI_OWNER_UNCERTAIN, RDCH_STEP_ACPI, "ACPI device has no certain owner", 1, FN_I2C },
    { RDCH_EARLY_REASON_ACPI_INCOMPLETE, RDCH_STEP_ACPI, "ACPI tables not fully read", 2, FN_I2C },
    { RDCH_EARLY_REASON_ACPI_LIST_FULL, RDCH_STEP_ACPI, "ACPI device list is full", 1, FN_I2C },
    { RDCH_EARLY_REASON_ACPI_NOT_PRESENT, RDCH_STEP_ACPI, "ACPI says the device is not present", 0, FN_I2C },
    { RDCH_EARLY_REASON_HID_DESC_ADDR, RDCH_STEP_ACPI, "HID descriptor address not read", 1, FN_I2C },
    { RDCH_EARLY_REASON_HID_DESC_INVALID, RDCH_STEP_IDENTIFY, "HID descriptor not valid", 2, FN_I2C },
    { RDCH_EARLY_REASON_HID_RESET, RDCH_STEP_POWER, "no answer to the reset", 0, FN_I2C },
    { RDCH_EARLY_REASON_HID_SETUP, RDCH_STEP_IDENTIFY, "HID device setup failed", 2, FN_I2C },
    { RDCH_EARLY_REASON_PS2_RESET, RDCH_STEP_POWER, "the PS/2 device did not finish its reset", 1, FN_PS2 },
    { RDCH_EARLY_REASON_SMBUS_FIRMWARE, RDCH_STEP_HANDOFF, "SMBus host in use by the firmware", 1, FN_SMB },
    { RDCH_EARLY_REASON_SMBUS_PAD_ID, RDCH_STEP_HANDOFF, "pad id not on the SMBus list", 0, FN_SMB },
    { RDCH_EARLY_REASON_SMBUS_PAD_MODEL, RDCH_STEP_HANDOFF, "pad model does not work on SMBus", 1, FN_SMB },
    { RDCH_EARLY_REASON_SMBUS_NO_ANSWER, RDCH_STEP_HANDOFF, "pad does not answer on SMBus", 0, FN_SMB },
    { RDCH_EARLY_REASON_SMBUS_PS2_NOT_RELEASED, RDCH_STEP_HANDOFF, "PS/2 side of the pad not released", 1, FN_SMB },
    { RDCH_EARLY_REASON_BOOT_LOADER, RDCH_STEP_IDENTIFY, "pad in boot loader mode", 0, FN_SMB },
    { RDCH_EARLY_REASON_NO_SENSOR, RDCH_STEP_IDENTIFY, "pad reports no sensor", 0, FN_SMB },
};

static const struct early_reason *find_reason(enum rdch_early_reason reason)
{
    unsigned i;

    for (i = 0; i < sizeof(reasons) / sizeof(reasons[0]); ++i) {
        if (reasons[i].reason == reason)
            return &reasons[i];
    }
    return 0;
}

static const struct early_function *find_function(enum rdch_early_function function)
{
    unsigned i;

    for (i = 0; i < sizeof(functions) / sizeof(functions[0]); ++i) {
        if (functions[i].function == function)
            return &functions[i];
    }
    return 0;
}

void rdch_early_init(struct rdch_early_diag *diag, rdch_u32 driver,
                     rdch_u32 version, rdch_u32 level)
{
    rdch_ring_init(&diag->ring);
    rdch_log_init(&diag->head, level);
    diag->refusals.present = diag->refusals.dirty = diag->refusals.current = 0;
    diag->refusals.overwritten = 0;
    diag->line_count = diag->history_count = 0;
    diag->evidence.count = 0;
    diag->driver = driver;
    diag->driver_ver = version;
}

/* Device, action and cause come from fixed tables. */
static void write_line(struct rdch_early_diag *diag, const char *device, const char *action,
                       unsigned index, const char *cause)
{
    static const char prefix[] = "DRAFT: ";
    char line[48 + RDCH_RF_TEXT_SIZE];
    unsigned n = 0;
    const char *p;

    for (p = prefix; *p; ++p) line[n++] = *p;
    while (*device) line[n++] = *device++;
    line[n++] = ' ';
    line[n++] = '#';
    line[n++] = (char)('0' + index / 10);
    line[n++] = (char)('0' + index % 10);
    line[n++] = ':';
    line[n++] = ' ';
    while (*action) line[n++] = *action++;
    if (cause) {
        unsigned i;
        line[n++] = ':';
        line[n++] = ' ';
        for (i = 0; i < RDCH_RF_TEXT_SIZE - 1 && cause[i]; ++i)
            line[n++] = cause[i];
    }
    line[n++] = '\n';
    rdch_log_capture(&diag->head, line, n);
    rdch_ring_append(&diag->ring, line, n);
}

static unsigned device_index(const struct rdch_early_diag *diag, rdch_u32 detection_id)
{
    unsigned i;

    for (i = 0; i < diag->evidence.count; ++i) {
        if (diag->detection_ids[i] == detection_id)
            return i;
    }
    return RDCH_EV_MAX;
}

static void remove_line(struct rdch_early_diag *diag, unsigned index)
{
    unsigned i;

    if (diag->lines[index].cleared)
        --diag->history_count;
    --diag->line_count;
    for (i = index; i < diag->line_count; ++i)
        diag->lines[i] = diag->lines[i + 1];
}

static void discard_unindexed_lines(struct rdch_early_diag *diag)
{
    unsigned i = 0;

    while (i < diag->line_count) {
        if (device_index(diag, diag->lines[i].detection_id) == RDCH_EV_MAX)
            remove_line(diag, i);
        else
            ++i;
    }
}

static void emit_pending(struct rdch_early_diag *diag, unsigned index)
{
    unsigned i = 0;

    if (!rdch_log_allows(&diag->head, RDCH_LEVEL_NORMAL))
        return;
    while (i < diag->line_count) {
        struct rdch_early_line *line = &diag->lines[i];

        if (line->pending && line->detection_id == diag->detection_ids[index]) {
            const struct early_function *info = find_function(line->function);
            const struct early_reason *reason = find_reason(line->reason);

            write_line(diag, info->name, line->fallback ? "fallback" : "refused", index, reason->text);
            line->pending = 0;
            if (line->cleared) {
                remove_line(diag, i);
                continue;
            }
        }
        ++i;
    }
}

int rdch_early_set_level(struct rdch_early_diag *diag, rdch_u32 level)
{
    unsigned i;

    if (!rdch_log_set_level(&diag->head, level))
        return 0;
    for (i = 0; i < diag->evidence.count; ++i)
        emit_pending(diag, i);
    return 1;
}

/* ACPI 6.x section 20.2.2: a name character is an upper-case letter, a
 * digit or '_', and a segment does not start with a digit. Device ids use
 * the same characters. */
static int name_char(unsigned c, int lead)
{
    return (c >= 'A' && c <= 'Z') || c == '_' || (!lead && c >= '0' && c <= '9');
}

/* Return the number of characters before the zero padding, or 5 when the
 * word holds a character outside the schema or a character after padding. */
static unsigned name_length(rdch_u32 word, int segment)
{
    unsigned i, n = 4;

    for (i = 0; i < 4; ++i) {
        unsigned c = (unsigned)(word >> (8 * i)) & 0xffU;

        if (c == 0) {
            if (n == 4)
                n = i;
        } else if (n != 4 || !name_char(c, segment && i == 0)) {
            return 5;
        }
    }
    return n;
}

static int valid_path(const struct rdch_early_acpi_path *path)
{
    unsigned i, end = RDCH_EARLY_PATH_SEGS;

    if (!path)
        return 1;
    for (i = 0; i < RDCH_EARLY_PATH_SEGS; ++i) {
        unsigned n = name_length(path->seg[i], 1);

        if (end == RDCH_EARLY_PATH_SEGS && n == 0)
            end = i;
        else if (end != RDCH_EARLY_PATH_SEGS ? n != 0 : n != 4)
            return 0;
    }
    return end != 0;
}

static int valid_id(const struct rdch_early_pnp_id *id)
{
    unsigned n;

    if (!id)
        return 1;
    n = name_length(id->word[1], 0);
    return name_length(id->word[0], 0) == 4 && (n == 3 || n == 4);
}

static int valid_device(const struct rdch_early_device *device)
{
    return find_function(device->function) && valid_path(device->acpi_path) &&
           valid_id(device->pnp_hid);
}

static unsigned put_name(char *dst, rdch_u32 word)
{
    unsigned i;

    for (i = 0; i < 4 && (word >> (8 * i)) & 0xffU; ++i)
        dst[i] = (char)((word >> (8 * i)) & 0xffU);
    return i;
}

/* Fits RDCH_PATH_SIZE: a backslash and nine segments with eight dots. */
static void write_path(char *dst, const struct rdch_early_acpi_path *path)
{
    unsigned i, n = 0;

    if (!path)
        return;
    dst[n++] = '\\';
    for (i = 0; i < RDCH_EARLY_PATH_SEGS && path->seg[i]; ++i) {
        if (i)
            dst[n++] = '.';
        n += put_name(dst + n, path->seg[i]);
    }
}

static void write_id(char *dst, const struct rdch_early_pnp_id *id)
{
    if (id)
        put_name(dst + put_name(dst, id->word[0]), id->word[1]);
}

int rdch_early_event(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                     enum rdch_early_event event)
{
    static const char *const actions[] = { "started", "stopped", "retry" };
    const struct early_function *info = find_function(device->function);
    unsigned index;
    unsigned level = event == RDCH_EARLY_START ? RDCH_LEVEL_NORMAL : RDCH_LEVEL_DIAG;

    if (!info || !valid_device(device) || (unsigned)event >= sizeof(actions) / sizeof(actions[0]) ||
        !rdch_log_allows(&diag->head, level))
        return 0;
    index = device_index(diag, device->detection_id);
    if (index == RDCH_EV_MAX)
        return 0;
    write_line(diag, info->name, actions[event], index, 0);
    return 1;
}

static void set_identity(struct rdch_identity *id, const struct rdch_early_diag *diag,
                         const struct rdch_early_device *device)
{
    id->driver = diag->driver;
    id->function = device->function;
    id->pci_loc = device->pci_loc;
    id->bus_addr = device->bus_addr;
    write_path(id->acpi_path, device->acpi_path);
    write_id(id->pnp_hid, device->pnp_hid);
}

static int valid_protocol(rdch_u32 protocol)
{
    return protocol >= RDCH_PROTOCOL_PS2 && protocol <= RDCH_PROTOCOL_SERIAL_TOUCH;
}

static int encode_details(struct rdch_refusal *record, const struct early_reason *info,
                          const struct rdch_early_details *details)
{
    enum rdch_early_reason reason = info->reason;

    switch (reason) {
    case RDCH_EARLY_REASON_SETTING:
    case RDCH_EARLY_REASON_PS2_PROTOCOL:
    case RDCH_EARLY_REASON_PS2_PROTOCOL_LOST:
    case RDCH_EARLY_REASON_SERIAL_NO_ANSWER:
        if (!details || details->reason != reason)
            return 0;
        break;
    case RDCH_EARLY_REASON_SMBUS_NO_ANSWER:
        record->detail = record->id.bus_addr & 0xffffUL;
        return details == 0;
    default:
        if (info->detail_count == 0)
            return details == 0;
        if (!details || details->reason != reason)
            return 0;
        record->detail = details->data.bus_probe.detail;
        if (info->detail_count == 2)
            record->detail2 = details->data.bus_probe.detail2;
        return 1;
    }
    switch (reason) {
    case RDCH_EARLY_REASON_SETTING:
        if (details->data.setting.code < RDCH_VALUE_I2C_HID ||
            details->data.setting.code > RDCH_VALUE_DISABLE_KEYBOARD)
            return 0;
        record->detail = details->data.setting.code;
        record->detail2 = details->data.setting.value;
        break;
    case RDCH_EARLY_REASON_PS2_PROTOCOL:
        if (!valid_protocol(details->data.ps2_probe.protocol) ||
            details->data.ps2_probe.response > 0xffUL)
            return 0;
        record->detail = details->data.ps2_probe.protocol;
        record->detail2 = details->data.ps2_probe.response;
        break;
    case RDCH_EARLY_REASON_PS2_PROTOCOL_LOST:
        if (!valid_protocol(details->data.ps2_recovery.protocol))
            return 0;
        record->detail = details->data.ps2_recovery.protocol;
        record->detail2 = details->data.ps2_recovery.resets;
        break;
    case RDCH_EARLY_REASON_SERIAL_NO_ANSWER:
        if (details->data.com_port < 1 || details->data.com_port > 4)
            return 0;
        record->detail = details->data.com_port;
        break;
    default:
        return 0;
    }
    return 1;
}

static void queue_refusal_line(struct rdch_early_diag *diag,
                               const struct rdch_early_device *device,
                               const struct rdch_refusal *record)
{
    unsigned i, index;
    struct rdch_early_line *line;

    if (!rdch_log_allows(&diag->head, RDCH_LEVEL_NORMAL))
        return;
    index = device_index(diag, device->detection_id);
    if (index == RDCH_EV_MAX && diag->evidence.count == RDCH_EV_MAX)
        return;
    for (i = 0; i < diag->line_count; ++i) {
        line = &diag->lines[i];
        if (!line->cleared && line->detection_id == device->detection_id &&
            line->reason == record->reason)
            return;
    }
    if (diag->line_count - diag->history_count == RDCH_ONCE_MAX)
        return;
    line = &diag->lines[diag->line_count++];
    line->detection_id = device->detection_id;
    line->function = record->id.function;
    line->reason = record->reason;
    line->fallback = (record->flags & RDCH_RF_F_FALLBACK) != 0;
    line->pending = 1;
    line->cleared = 0;
    if (index != RDCH_EV_MAX)
        emit_pending(diag, index);
}

static int cause_fits(const struct early_reason *info, enum rdch_early_function function)
{
    return (unsigned)function < 8 * sizeof(unsigned) && (info->functions & FN(function)) != 0;
}

static int fallback_only(enum rdch_early_reason reason)
{
    return reason == RDCH_EARLY_REASON_INTERRUPT_POLLED ||
           reason == RDCH_EARLY_REASON_PS2_PROTOCOL;
}

int rdch_early_record(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                      const struct rdch_early_outcome *outcome, rdch_u32 uptime_ms)
{
    const struct early_reason *info = find_reason(outcome->reason);
    struct rdch_refusal record = { 0 };
    unsigned i, slot;

    if (!info || !valid_device(device) || !cause_fits(info, device->function) ||
        (outcome->disposition != RDCH_EARLY_DECLINE && outcome->disposition != RDCH_EARLY_FALLBACK) ||
        (fallback_only(info->reason) &&
         outcome->disposition != RDCH_EARLY_FALLBACK) ||
        (info->reason == RDCH_EARLY_REASON_PS2_PROTOCOL && device->function != RDCH_EARLY_PS2))
        return 0;
    set_identity(&record.id, diag, device);
    if (!encode_details(&record, info, outcome->details))
        return 0;
    record.driver_ver = diag->driver_ver;
    record.uptime_ms = uptime_ms;
    record.step = info->step;
    record.reason = info->reason;
    if (outcome->disposition == RDCH_EARLY_FALLBACK)
        record.flags |= RDCH_RF_F_FALLBACK;
    if (info->reason == RDCH_EARLY_REASON_PLATFORM_ABSENT)
        record.flags |= RDCH_RF_F_PLATFORM_ABSENT;
    record.waited_ms = outcome->waited_ms;
    record.wait_limit_ms = outcome->wait_limit_ms;
    record.irq_line = RDCH_UNKNOWN;
    record.acpi_sta = RDCH_UNKNOWN;
    for (i = 0; i < sizeof(record.text) - 1 && info->text[i]; ++i)
        record.text[i] = info->text[i];
    slot = rdch_find_refusal(&diag->refusals, &record.id, diag->refusal_ids, device->detection_id);
    slot = rdch_store_refusal(&diag->refusals, &record, slot);
    diag->refusal_ids[slot] = device->detection_id;
    queue_refusal_line(diag, device, &record);
    return 1;
}

int rdch_early_refuse(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                      enum rdch_early_failure failure, const struct rdch_early_details *details,
                      rdch_u32 uptime_ms)
{
    const struct early_function *info = find_function(device->function);
    struct rdch_early_outcome outcome = { RDCH_EARLY_REASON_NONE, RDCH_EARLY_DECLINE, 0, 0, 0 };

    if (!info || !valid_device(device))
        return 0;
    switch (failure) {
    case RDCH_EARLY_DISABLED:
        outcome.reason = RDCH_EARLY_REASON_SETTING;
        break;
    case RDCH_EARLY_CONFLICT:
        outcome.reason = RDCH_EARLY_REASON_OTHER_DRIVER;
        break;
    case RDCH_EARLY_UNAVAILABLE:
        if (info->missing_reason == RDCH_EARLY_REASON_NONE)
            return 0;
        outcome.reason = info->missing_reason;
        break;
    default:
        return 0;
    }
    outcome.details = details;
    return rdch_early_record(diag, device, &outcome, uptime_ms);
}

int rdch_early_fallback(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                        enum rdch_early_reason reason, const struct rdch_early_details *details,
                        rdch_u32 uptime_ms)
{
    struct rdch_early_outcome outcome = { RDCH_EARLY_REASON_NONE, RDCH_EARLY_FALLBACK, 0, 0, 0 };

    outcome.reason = reason;
    outcome.details = details;
    return rdch_early_record(diag, device, &outcome, uptime_ms);
}

int rdch_early_started(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                       rdch_u32 uptime_ms)
{
    struct rdch_identity id = { 0 };
    unsigned i = 0, slot;

    if (!valid_device(device))
        return 0;
    while (i < diag->line_count) {
        struct rdch_early_line *line = &diag->lines[i];

        if (line->detection_id == device->detection_id) {
            if (!line->pending) {
                remove_line(diag, i);
                continue;
            }
            /* A successful start rearms logging without losing a decision
             * that still needs its first detection index. */
            if (!line->cleared) {
                line->cleared = 1;
                ++diag->history_count;
            }
        }
        ++i;
    }
    /* Keep publication order while bounding the history independently. */
    for (i = 0; diag->history_count > RDCH_ONCE_MAX;) {
        if (diag->lines[i].cleared)
            remove_line(diag, i);
        else
            ++i;
    }
    set_identity(&id, diag, device);
    slot = rdch_find_refusal(&diag->refusals, &id, diag->refusal_ids, device->detection_id);
    return rdch_clear_refusal(&diag->refusals, &id, slot, diag->driver_ver, uptime_ms);
}

/* Record 0006 section 5: STATE and REASON name the owner and the cause. */
static int valid_reason(rdch_u32 state, enum rdch_early_reason reason,
                        enum rdch_early_function function)
{
    const struct early_reason *info;

    if (state == RDCH_STATE_OTHER_DRIVER)
        return reason == RDCH_EARLY_REASON_OTHER_DRIVER;
    if (reason == RDCH_EARLY_REASON_NONE)
        return state != RDCH_STATE_DECLINED && state != RDCH_STATE_FALLBACK;
    info = find_reason(reason);
    if (!info || !cause_fits(info, function))
        return 0;
    if (fallback_only(reason))
        return state == RDCH_STATE_FALLBACK;
    return state != RDCH_STATE_SERVED;
}

int rdch_early_publish(struct rdch_early_diag *diag,
                       const struct rdch_early_observation *observation)
{
    const struct early_function *info = find_function(observation->device.function);
    struct rdch_evidence entry = { 0 };
    unsigned i;

    if (!info || !valid_device(&observation->device) ||
        observation->protocol > RDCH_PROTOCOL_SERIAL_TOUCH ||
        observation->route > RDCH_ROUTE_SERIAL ||
        observation->state < RDCH_STATE_SERVED || observation->state > RDCH_STATE_STOPPED ||
        !valid_reason(observation->state, observation->reason, observation->device.function) ||
        (observation->reason == RDCH_EARLY_REASON_PS2_PROTOCOL &&
         (observation->device.function != RDCH_EARLY_PS2 ||
          observation->protocol != RDCH_PROTOCOL_PS2 || observation->route != RDCH_ROUTE_PS2)))
        return 0;
    entry.function = observation->device.function;
    entry.protocol = observation->protocol;
    entry.state = observation->state;
    entry.reason = observation->reason;
    entry.route = observation->route;
    entry.pci_loc = observation->device.pci_loc;
    entry.bus_addr = observation->device.bus_addr;
    entry.irq_line = RDCH_UNKNOWN;
    entry.acpi_sta = RDCH_UNKNOWN;
    entry.companion_addr = RDCH_UNKNOWN;
    entry.companion_pci = RDCH_UNKNOWN;
    write_path(entry.acpi_path, observation->device.acpi_path);
    write_id(entry.pnp_id, observation->device.pnp_hid);
    i = device_index(diag, observation->device.detection_id);
    if (i != RDCH_EV_MAX) {
        entry.index = i;
        rdch_evidence_write(diag->evidence.entry[i], &entry);
    } else {
        i = diag->evidence.count;
        if (!rdch_evidence_add(&diag->evidence, &entry))
            return 0;
        diag->detection_ids[i] = observation->device.detection_id;
        if (diag->evidence.count == RDCH_EV_MAX)
            discard_unindexed_lines(diag);
        if (rdch_log_allows(&diag->head, RDCH_LEVEL_DIAG))
            write_line(diag, info->name, "detected", i, 0);
    }
    emit_pending(diag, i);
    return 1;
}

static void get_log_info(struct rdch_log_info *info, const struct rdch_early_diag *diag,
                         rdch_u32 uptime_ms)
{
    info->driver = diag->driver;
    info->driver_ver = diag->driver_ver;
    info->uptime_ms = uptime_ms;
    info->flags = 0;
    info->ring_size = RDCH_LOG_RING_SIZE;
    info->ring_bytes = diag->ring.bytes;
    info->ring_total = RDCH_UNKNOWN;
}

rdch_u32 rdch_early_log(const struct rdch_early_diag *diag, rdch_u8 *dst,
                        rdch_u32 size, rdch_u32 uptime_ms)
{
    struct rdch_log_info info;
    rdch_u32 written;

    get_log_info(&info, diag, uptime_ms);
    written = rdch_log_prefix(dst, size, &diag->head, &info);
    if (written > RDCH_LG_SIZE)
        rdch_ring_copy(&diag->ring, (char *)dst + RDCH_LG_SIZE + diag->head.bytes,
                       info.ring_bytes);
    return written;
}

rdch_u32 rdch_early_refusals(const struct rdch_early_diag *diag, rdch_u8 *dst,
                             rdch_u32 size, rdch_u32 uptime_ms, rdch_u32 *overwritten)
{
    struct rdch_log_info info;

    get_log_info(&info, diag, uptime_ms);
    info.flags = RDCH_LG_F_ORIGIN;
    *overwritten = diag->refusals.overwritten;
    return rdch_diagnostics_answer(dst, size, &diag->head, &info, &diag->refusals);
}

rdch_u32 rdch_early_refusal_evidence(const struct rdch_early_diag *diag, unsigned ordinal)
{
    unsigned slot;

    /* Match the slot order used by rdch_diagnostics_answer. */
    for (slot = 0; slot < RDCH_RF_SLOTS; ++slot) {
        if (diag->refusals.present & (1U << slot)) {
            if (ordinal == 0) {
                unsigned index = device_index(diag, diag->refusal_ids[slot]);

                return index == RDCH_EV_MAX ? RDCH_UNKNOWN : index;
            }
            --ordinal;
        }
    }
    return RDCH_UNKNOWN;
}

rdch_u32 rdch_early_evidence(const struct rdch_early_diag *diag, unsigned index,
                             rdch_u8 *dst, rdch_u32 size)
{
    unsigned i;

    if (index >= diag->evidence.count || size < RDCH_EV_SIZE)
        return 0;
    for (i = 0; i < RDCH_EV_SIZE; ++i)
        dst[i] = diag->evidence.entry[index][i];
    return RDCH_EV_SIZE;
}
