/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchdiag.h"

static void zero_bytes(void *dst, rdch_u32 n)
{
    rdch_u8 *p = dst;
    while (n--)
        *p++ = 0;
}

static void copy_bytes(void *dst, const void *src, rdch_u32 n)
{
    rdch_u8 *d = dst;
    const rdch_u8 *s = src;
    while (n--)
        *d++ = *s++;
}

static void copy_text(char *dst, const char *src, unsigned n)
{
    while (n && *src) {
        *dst++ = *src++;
        --n;
    }
    zero_bytes(dst, n);
}

static int same_text(const char *a, const char *b, unsigned n)
{
    while (n--) {
        if (*a != *b)
            return 0;
        if (!*a)
            return 1;
        ++a;
        ++b;
    }
    return 1;
}

rdch_u16 rdch_get16(const rdch_u8 *src)
{
    return (rdch_u16)(src[0] | ((rdch_u16)src[1] << 8));
}

rdch_u32 rdch_get32(const rdch_u8 *src)
{
    return (rdch_u32)rdch_get16(src) |
           ((rdch_u32)rdch_get16(src + 2) << 16);
}

void rdch_put16(rdch_u8 *dst, rdch_u16 value)
{
    dst[0] = (rdch_u8)value;
    dst[1] = (rdch_u8)(value >> 8);
}

void rdch_put32(rdch_u8 *dst, rdch_u32 value)
{
    rdch_put16(dst, (rdch_u16)value);
    rdch_put16(dst + 2, (rdch_u16)(value >> 16));
}

static void write_identity(rdch_u8 *dst, const struct rdch_identity *id)
{
    rdch_put32(dst + RDCH_RF_DRIVER, id->driver);
    rdch_put32(dst + RDCH_RF_FUNCTION, id->function);
    rdch_put32(dst + RDCH_RF_PCI_LOC, id->pci_loc);
    rdch_put32(dst + RDCH_RF_BUS_ADDR, id->bus_addr);
    copy_text((char *)dst + RDCH_RF_PNP_HID, id->pnp_hid, RDCH_PNP_SIZE);
    copy_text((char *)dst + RDCH_RF_ACPI_PATH, id->acpi_path, RDCH_PATH_SIZE);
}

static void read_identity(struct rdch_identity *id, const rdch_u8 *src)
{
    id->driver = rdch_get32(src + RDCH_RF_DRIVER);
    id->function = rdch_get32(src + RDCH_RF_FUNCTION);
    id->pci_loc = rdch_get32(src + RDCH_RF_PCI_LOC);
    id->bus_addr = rdch_get32(src + RDCH_RF_BUS_ADDR);
    copy_text(id->pnp_hid, (const char *)src + RDCH_RF_PNP_HID, RDCH_PNP_SIZE);
    copy_text(id->acpi_path, (const char *)src + RDCH_RF_ACPI_PATH, RDCH_PATH_SIZE);
}

static void refusal_header(rdch_u8 *dst, const struct rdch_identity *id,
                           rdch_u32 driver_ver, rdch_u32 uptime_ms)
{
    zero_bytes(dst, RDCH_RF_SIZE);
    rdch_put32(dst + RDCH_RF_MAGIC, RDCH_RF_MAGIC_RHRF);
    rdch_put32(dst + RDCH_RF_VERSION, RDCH_DIAG_VERSION);
    rdch_put32(dst + RDCH_RF_BYTES, RDCH_RF_SIZE);
    write_identity(dst, id);
    rdch_put32(dst + RDCH_RF_DRIVER_VER, driver_ver);
    rdch_put32(dst + RDCH_RF_UPTIME_MS, uptime_ms);
}

void rdch_refusal_write(rdch_u8 *dst, const struct rdch_refusal *record)
{
    rdch_u32 i, count = record->value_count;

    if (count > RDCH_RF_VALUE_MAX)
        count = RDCH_RF_VALUE_MAX;
    refusal_header(dst, &record->id, record->driver_ver, record->uptime_ms);
    rdch_put32(dst + RDCH_RF_STEP, record->step);
    rdch_put32(dst + RDCH_RF_REASON, record->reason);
    rdch_put32(dst + RDCH_RF_STATUS, record->status);
    rdch_put32(dst + RDCH_RF_DETAIL, record->detail);
    rdch_put32(dst + RDCH_RF_DETAIL2, record->detail2);
    rdch_put32(dst + RDCH_RF_FLAGS, record->flags);
    rdch_put32(dst + RDCH_RF_ATTEMPT, record->attempt);
    rdch_put32(dst + RDCH_RF_WAITED_MS, record->waited_ms);
    rdch_put32(dst + RDCH_RF_WAIT_LIMIT_MS, record->wait_limit_ms);
    rdch_put32(dst + RDCH_RF_PCI_ID, record->pci_id);
    rdch_put32(dst + RDCH_RF_PCI_CLASS, record->pci_class);
    rdch_put32(dst + RDCH_RF_BUS_SPEED_KHZ, record->bus_speed_khz);
    rdch_put32(dst + RDCH_RF_INTERRUPT, record->irq_line);
    rdch_put32(dst + RDCH_RF_HID_IDS, record->hid_ids);
    rdch_put32(dst + RDCH_RF_HID_VERSION, record->hid_version);
    rdch_put32(dst + RDCH_RF_PS2_ID, record->ps2_id);
    rdch_put32(dst + RDCH_RF_ACPI_STA, record->acpi_sta);
    rdch_put32(dst + RDCH_RF_VALUE_COUNT, count);
    copy_text((char *)dst + RDCH_RF_PNP_CID, record->pnp_cid, RDCH_PNP_SIZE);
    for (i = 0; i < count; ++i) {
        rdch_u8 *pair = dst + RDCH_RF_VALUES + i * RDCH_RF_VALUE_SIZE;
        rdch_put32(pair, record->values[i].code);
        rdch_put32(pair + 4, record->values[i].value);
    }
    copy_text((char *)dst + RDCH_RF_TEXT, record->text, RDCH_RF_TEXT_SIZE);
}

/* Earlier drivers could persist a scan byte in the retired value. */
int rdch_refusal_remove_ccb(rdch_u8 *raw)
{
    rdch_u32 count = rdch_get32(raw + RDCH_RF_VALUE_COUNT);
    rdch_u32 i, kept = 0;
    rdch_u8 *values = raw + RDCH_RF_VALUES;

    for (i = 0; i < count; ++i) {
        rdch_u8 *pair = values + i * RDCH_RF_VALUE_SIZE;
        if (rdch_get32(pair) == RDCH_VALUE_KBC_COMMAND_BYTE) continue;
        if (kept != i) copy_bytes(values + kept * RDCH_RF_VALUE_SIZE, pair, RDCH_RF_VALUE_SIZE);
        ++kept;
    }
    if (kept == count) return 0;
    zero_bytes(values + kept * RDCH_RF_VALUE_SIZE, (count - kept) * RDCH_RF_VALUE_SIZE);
    rdch_put32(raw + RDCH_RF_VALUE_COUNT, kept);
    return 1;
}

enum rdch_read_result rdch_refusal_read(struct rdch_refusal *record,
                                       const rdch_u8 *src, rdch_u32 size)
{
    rdch_u32 bytes, i;

    if (size < 12 || rdch_get32(src + RDCH_RF_MAGIC) != RDCH_RF_MAGIC_RHRF)
        return RDCH_READ_INVALID;
    bytes = rdch_get32(src + RDCH_RF_BYTES);
    if (bytes < 12 || bytes > size)
        return RDCH_READ_INVALID;
    if (rdch_get32(src + RDCH_RF_VERSION) != RDCH_DIAG_VERSION)
        return RDCH_READ_UNKNOWN;
    if (bytes < RDCH_RF_SIZE || bytes > RDCH_RF_LIMIT)
        return RDCH_READ_INVALID;
    if (rdch_get32(src + RDCH_RF_VALUE_COUNT) > RDCH_RF_VALUE_MAX)
        return RDCH_READ_INVALID;

    read_identity(&record->id, src);
    record->driver_ver = rdch_get32(src + RDCH_RF_DRIVER_VER);
    record->uptime_ms = rdch_get32(src + RDCH_RF_UPTIME_MS);
    record->step = rdch_get32(src + RDCH_RF_STEP);
    record->reason = rdch_get32(src + RDCH_RF_REASON);
    record->status = rdch_get32(src + RDCH_RF_STATUS);
    record->detail = rdch_get32(src + RDCH_RF_DETAIL);
    record->detail2 = rdch_get32(src + RDCH_RF_DETAIL2);
    record->flags = rdch_get32(src + RDCH_RF_FLAGS);
    record->attempt = rdch_get32(src + RDCH_RF_ATTEMPT);
    record->waited_ms = rdch_get32(src + RDCH_RF_WAITED_MS);
    record->wait_limit_ms = rdch_get32(src + RDCH_RF_WAIT_LIMIT_MS);
    record->pci_id = rdch_get32(src + RDCH_RF_PCI_ID);
    record->pci_class = rdch_get32(src + RDCH_RF_PCI_CLASS);
    record->bus_speed_khz = rdch_get32(src + RDCH_RF_BUS_SPEED_KHZ);
    record->irq_line = rdch_get32(src + RDCH_RF_INTERRUPT);
    record->hid_ids = rdch_get32(src + RDCH_RF_HID_IDS);
    record->hid_version = rdch_get32(src + RDCH_RF_HID_VERSION);
    record->ps2_id = rdch_get32(src + RDCH_RF_PS2_ID);
    record->acpi_sta = rdch_get32(src + RDCH_RF_ACPI_STA);
    record->value_count = rdch_get32(src + RDCH_RF_VALUE_COUNT);
    copy_text(record->pnp_cid, (const char *)src + RDCH_RF_PNP_CID, RDCH_PNP_SIZE);
    for (i = 0; i < record->value_count; ++i) {
        const rdch_u8 *pair = src + RDCH_RF_VALUES + i * RDCH_RF_VALUE_SIZE;
        record->values[i].code = rdch_get32(pair);
        record->values[i].value = rdch_get32(pair + 4);
    }
    zero_bytes(record->values + i, (RDCH_RF_VALUE_MAX - i) * sizeof(record->values[0]));
    copy_text(record->text, (const char *)src + RDCH_RF_TEXT, RDCH_RF_TEXT_SIZE);
    return RDCH_READ_OK;
}

int rdch_same_identity(const struct rdch_identity *a, const struct rdch_identity *b)
{
    return a->driver == b->driver && a->function == b->function &&
           a->pci_loc == b->pci_loc && a->bus_addr == b->bus_addr &&
           same_text(a->acpi_path, b->acpi_path, RDCH_PATH_SIZE) &&
           same_text(a->pnp_hid, b->pnp_hid, RDCH_PNP_SIZE);
}

unsigned rdch_find_refusal(const struct rdch_slots *slots, const struct rdch_identity *id,
                           const rdch_u32 *detection_ids, rdch_u32 detection_id)
{
    struct rdch_identity existing;
    unsigned i;

    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if ((slots->present & (1U << i)) &&
            (!detection_ids || detection_ids[i] == detection_id)) {
            read_identity(&existing, slots->record[i]);
            if (rdch_same_identity(&existing, id))
                return i;
        }
    }
    return RDCH_RF_SLOTS;
}

static unsigned replacement_slot(const struct rdch_slots *slots)
{
    unsigned i, oldest = 0;

    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if (!(slots->present & (1U << i)) ||
            rdch_get32(slots->record[i] + RDCH_RF_STEP) == RDCH_STEP_CLEARED)
            return i;
        if (rdch_get32(slots->record[i] + RDCH_RF_UPTIME_MS) <
            rdch_get32(slots->record[oldest] + RDCH_RF_UPTIME_MS))
            oldest = i;
    }
    return oldest;
}

unsigned rdch_store_refusal(struct rdch_slots *slots, const struct rdch_refusal *record,
                            unsigned i)
{
    rdch_u32 attempt = 1;

    if (i == RDCH_RF_SLOTS) {
        i = replacement_slot(slots);
        if (slots->present & (1U << i))
            ++slots->overwritten;
    } else if (rdch_get32(slots->record[i] + RDCH_RF_STEP) != RDCH_STEP_CLEARED) {
        attempt = rdch_get32(slots->record[i] + RDCH_RF_ATTEMPT);
        if (attempt != RDCH_UNKNOWN)
            ++attempt;
    }
    rdch_refusal_write(slots->record[i], record);
    rdch_put32(slots->record[i] + RDCH_RF_ATTEMPT, attempt);
    slots->present |= 1U << i;
    slots->dirty |= 1U << i;
    slots->current |= 1U << i;
    return i;
}

unsigned rdch_record_refusal(struct rdch_slots *slots, const struct rdch_refusal *record)
{
    return rdch_store_refusal(slots, record, rdch_find_refusal(slots, &record->id, 0, 0));
}

static void forget_reasons(struct rdch_once *once, const struct rdch_identity *id)
{
    unsigned i = 0;
    while (i < once->count) {
        if (rdch_same_identity(&once->entry[i].id, id)) {
            --once->count;
            copy_bytes(&once->entry[i], &once->entry[once->count],
                       sizeof(once->entry[i]));
        } else {
            ++i;
        }
    }
}

int rdch_clear_refusal(struct rdch_slots *slots, const struct rdch_identity *id,
                       unsigned i, rdch_u32 driver_ver, rdch_u32 uptime_ms)
{
    rdch_u8 *raw;

    if (i == RDCH_RF_SLOTS ||
        rdch_get32(slots->record[i] + RDCH_RF_STEP) == RDCH_STEP_CLEARED)
        return 0;
    raw = slots->record[i];
    refusal_header(raw, id, driver_ver, uptime_ms);
    rdch_put32(raw + RDCH_RF_INTERRUPT, RDCH_UNKNOWN);
    rdch_put32(raw + RDCH_RF_ACPI_STA, RDCH_UNKNOWN);
    slots->dirty |= 1U << i;
    slots->current |= 1U << i;
    return 1;
}

int rdch_record_started(struct rdch_slots *slots, struct rdch_once *once,
                        const struct rdch_identity *id, rdch_u32 driver_ver,
                        rdch_u32 uptime_ms)
{
    forget_reasons(once, id);
    return rdch_clear_refusal(slots, id, rdch_find_refusal(slots, id, 0, 0),
                              driver_ver, uptime_ms);
}

int rdch_first_reason(struct rdch_once *once, const struct rdch_identity *id,
                      rdch_u32 reason)
{
    unsigned i;

    for (i = 0; i < once->count; ++i) {
        if (once->entry[i].reason == reason && rdch_same_identity(&once->entry[i].id, id))
            return 0;
    }
    if (once->count == RDCH_ONCE_MAX)
        return 0;
    copy_bytes(&once->entry[i].id, id, sizeof(*id));
    once->entry[i].reason = reason;
    ++once->count;
    return 1;
}

void rdch_evidence_write(rdch_u8 *dst, const struct rdch_evidence *entry)
{
    zero_bytes(dst, RDCH_EV_SIZE);
    rdch_put32(dst + RDCH_EV_BYTES, RDCH_EV_SIZE);
    rdch_put32(dst + RDCH_EV_VERSION, RDCH_DIAG_VERSION);
    rdch_put32(dst + RDCH_EV_INDEX, entry->index);
    rdch_put32(dst + RDCH_EV_FUNCTION, entry->function);
    rdch_put32(dst + RDCH_EV_PROTOCOL, entry->protocol);
    rdch_put32(dst + RDCH_EV_STATE, entry->state);
    rdch_put32(dst + RDCH_EV_REASON, entry->reason);
    rdch_put32(dst + RDCH_EV_ROUTE, entry->route);
    rdch_put32(dst + RDCH_EV_CAPS, entry->caps);
    rdch_put32(dst + RDCH_EV_CONTACTS, entry->contacts);
    rdch_put32(dst + RDCH_EV_BUTTONS, entry->buttons);
    rdch_put32(dst + RDCH_EV_X_MIN, entry->x_min);
    rdch_put32(dst + RDCH_EV_X_MAX, entry->x_max);
    rdch_put32(dst + RDCH_EV_Y_MIN, entry->y_min);
    rdch_put32(dst + RDCH_EV_Y_MAX, entry->y_max);
    rdch_put32(dst + RDCH_EV_X_RES, entry->x_res);
    rdch_put32(dst + RDCH_EV_Y_RES, entry->y_res);
    rdch_put32(dst + RDCH_EV_WIDTH, entry->width);
    rdch_put32(dst + RDCH_EV_HEIGHT, entry->height);
    rdch_put32(dst + RDCH_EV_FW1, entry->fw1);
    rdch_put32(dst + RDCH_EV_FW2, entry->fw2);
    rdch_put32(dst + RDCH_EV_FW3, entry->fw3);
    rdch_put32(dst + RDCH_EV_FW4, entry->fw4);
    rdch_put32(dst + RDCH_EV_COMPANION, entry->companion);
    rdch_put32(dst + RDCH_EV_COMPANION_ADDR, entry->companion_addr);
    rdch_put32(dst + RDCH_EV_COMPANION_PCI, entry->companion_pci);
    rdch_put32(dst + RDCH_EV_PCI_LOC, entry->pci_loc);
    rdch_put32(dst + RDCH_EV_PCI_ID, entry->pci_id);
    rdch_put32(dst + RDCH_EV_BUS_ADDR, entry->bus_addr);
    rdch_put32(dst + RDCH_EV_INTERRUPT, entry->irq_line);
    rdch_put32(dst + RDCH_EV_ACPI_STA, entry->acpi_sta);
    rdch_put32(dst + RDCH_EV_AUX_LOST_EDGES, entry->aux_lost_edges);
    copy_text((char *)dst + RDCH_EV_PNP_ID, entry->pnp_id, RDCH_PNP_SIZE);
    copy_text((char *)dst + RDCH_EV_MODEL, entry->model, RDCH_EV_MODEL_SIZE);
    copy_text((char *)dst + RDCH_EV_ACPI_PATH, entry->acpi_path, RDCH_PATH_SIZE);
}

enum rdch_read_result rdch_evidence_read(struct rdch_evidence *entry,
                                        const rdch_u8 *src, rdch_u32 size)
{
    rdch_u32 bytes;

    if (size < 8)
        return RDCH_READ_INVALID;
    bytes = rdch_get32(src + RDCH_EV_BYTES);
    if (bytes < 8 || bytes > size)
        return RDCH_READ_INVALID;
    if (rdch_get32(src + RDCH_EV_VERSION) != RDCH_DIAG_VERSION)
        return RDCH_READ_UNKNOWN;
    if (bytes < RDCH_EV_SIZE || bytes > RDCH_RF_LIMIT)
        return RDCH_READ_INVALID;
    entry->index = rdch_get32(src + RDCH_EV_INDEX);
    entry->function = rdch_get32(src + RDCH_EV_FUNCTION);
    entry->protocol = rdch_get32(src + RDCH_EV_PROTOCOL);
    entry->state = rdch_get32(src + RDCH_EV_STATE);
    entry->reason = rdch_get32(src + RDCH_EV_REASON);
    entry->route = rdch_get32(src + RDCH_EV_ROUTE);
    entry->caps = rdch_get32(src + RDCH_EV_CAPS);
    entry->contacts = rdch_get32(src + RDCH_EV_CONTACTS);
    entry->buttons = rdch_get32(src + RDCH_EV_BUTTONS);
    entry->x_min = rdch_get32(src + RDCH_EV_X_MIN);
    entry->x_max = rdch_get32(src + RDCH_EV_X_MAX);
    entry->y_min = rdch_get32(src + RDCH_EV_Y_MIN);
    entry->y_max = rdch_get32(src + RDCH_EV_Y_MAX);
    entry->x_res = rdch_get32(src + RDCH_EV_X_RES);
    entry->y_res = rdch_get32(src + RDCH_EV_Y_RES);
    entry->width = rdch_get32(src + RDCH_EV_WIDTH);
    entry->height = rdch_get32(src + RDCH_EV_HEIGHT);
    entry->fw1 = rdch_get32(src + RDCH_EV_FW1);
    entry->fw2 = rdch_get32(src + RDCH_EV_FW2);
    entry->fw3 = rdch_get32(src + RDCH_EV_FW3);
    entry->fw4 = rdch_get32(src + RDCH_EV_FW4);
    entry->companion = rdch_get32(src + RDCH_EV_COMPANION);
    entry->companion_addr = rdch_get32(src + RDCH_EV_COMPANION_ADDR);
    entry->companion_pci = rdch_get32(src + RDCH_EV_COMPANION_PCI);
    entry->pci_loc = rdch_get32(src + RDCH_EV_PCI_LOC);
    entry->pci_id = rdch_get32(src + RDCH_EV_PCI_ID);
    entry->bus_addr = rdch_get32(src + RDCH_EV_BUS_ADDR);
    entry->irq_line = rdch_get32(src + RDCH_EV_INTERRUPT);
    entry->acpi_sta = rdch_get32(src + RDCH_EV_ACPI_STA);
    entry->aux_lost_edges = rdch_get32(src + RDCH_EV_AUX_LOST_EDGES);
    copy_text(entry->pnp_id, (const char *)src + RDCH_EV_PNP_ID, RDCH_PNP_SIZE);
    copy_text(entry->model, (const char *)src + RDCH_EV_MODEL, RDCH_EV_MODEL_SIZE);
    copy_text(entry->acpi_path, (const char *)src + RDCH_EV_ACPI_PATH, RDCH_PATH_SIZE);
    return RDCH_READ_OK;
}

int rdch_evidence_add(struct rdch_evidence_table *table, const struct rdch_evidence *entry)
{
    if (table->count == RDCH_EV_MAX)
        return 0;
    rdch_evidence_write(table->entry[table->count], entry);
    rdch_put32(table->entry[table->count] + RDCH_EV_INDEX, table->count);
    ++table->count;
    return 1;
}

void rdch_log_init(struct rdch_log_head *head, rdch_u32 level_read)
{
    head->level_read = level_read;
    head->level = level_read > RDCH_LEVEL_MAX ? RDCH_LEVEL_MAX : level_read;
    head->bytes = 0;
    head->full = 0;
}

int rdch_log_set_level(struct rdch_log_head *head, rdch_u32 level)
{
    if (level > RDCH_LEVEL_MAX)
        return 0;
    head->level = level;
    return 1;
}

int rdch_log_allows(const struct rdch_log_head *head, rdch_u32 level)
{
    return level != RDCH_LEVEL_OFF && level <= head->level;
}

void rdch_log_capture(struct rdch_log_head *head, const char *line, rdch_u32 n)
{
    rdch_u32 left = RDCH_HEAD_SIZE - head->bytes;

    if (head->full || head->level == RDCH_LEVEL_OFF)
        return;
    if (n > left) {
        head->full = 1;
        return;
    }
    if (n == left) head->full = 1;
    copy_bytes(head->text + head->bytes, line, n);
    head->bytes += n;
}

static void log_header(rdch_u8 *dst, const struct rdch_log_head *head,
                       const struct rdch_log_info *info, rdch_u32 head_bytes,
                       rdch_u32 ring_bytes, rdch_u32 refusals)
{
    rdch_u32 flags = info->flags & (RDCH_LG_F_DEBUG_COPY | RDCH_LG_F_TEST);

    if (info->ring_size &&
        (info->ring_bytes == info->ring_size ||
         (info->ring_total != RDCH_UNKNOWN && info->ring_total >= info->ring_size)))
        flags |= RDCH_LG_F_FULL;
    if (head->full)
        flags |= RDCH_LG_F_HEAD_FULL;

    rdch_put32(dst + RDCH_LG_MAGIC, RDCH_LG_MAGIC_RHLG);
    rdch_put32(dst + RDCH_LG_VERSION, RDCH_DIAG_VERSION);
    rdch_put32(dst + RDCH_LG_BYTES, RDCH_LG_SIZE + head_bytes + ring_bytes +
                                  refusals * RDCH_RF_SIZE);
    rdch_put32(dst + RDCH_LG_DRIVER, info->driver);
    rdch_put32(dst + RDCH_LG_DRIVER_VER, info->driver_ver);
    rdch_put32(dst + RDCH_LG_LEVEL, head->level);
    rdch_put32(dst + RDCH_LG_LEVEL_READ, head->level_read);
    rdch_put32(dst + RDCH_LG_FLAGS, flags);
    rdch_put32(dst + RDCH_LG_RING_SIZE, info->ring_size);
    rdch_put32(dst + RDCH_LG_DROPPED, RDCH_UNKNOWN);
    rdch_put32(dst + RDCH_LG_HEAD_OFFSET, head_bytes ? RDCH_LG_SIZE : 0);
    rdch_put32(dst + RDCH_LG_HEAD_BYTES, head_bytes);
    rdch_put32(dst + RDCH_LG_RING_OFFSET, ring_bytes ? RDCH_LG_SIZE + head_bytes : 0);
    rdch_put32(dst + RDCH_LG_RING_BYTES, ring_bytes);
    rdch_put32(dst + RDCH_LG_REFUSALS, refusals);
    rdch_put32(dst + RDCH_LG_UPTIME_MS, info->uptime_ms);
}

rdch_u32 rdch_log_prefix(rdch_u8 *dst, rdch_u32 size,
                         const struct rdch_log_head *head,
                         const struct rdch_log_info *info)
{
    rdch_u32 offset = RDCH_LG_SIZE + head->bytes;

    if (size < RDCH_LG_SIZE)
        return 0;
    log_header(dst, head, info, head->bytes, info->ring_bytes, 0);
    if (size < offset || size - offset < info->ring_bytes)
        return RDCH_LG_SIZE;
    copy_bytes(dst + RDCH_LG_SIZE, head->text, head->bytes);
    return offset + info->ring_bytes;
}

rdch_u32 rdch_log_answer(rdch_u8 *dst, rdch_u32 size, const struct rdch_log_head *head,
                        const struct rdch_log_info *info, rdch_log_copy_fn copy)
{
    rdch_u32 written = rdch_log_prefix(dst, size, head, info);
    rdch_u32 offset = RDCH_LG_SIZE + head->bytes;
    rdch_u32 ring_bytes = info->ring_bytes;

    if (written > RDCH_LG_SIZE && ring_bytes) {
        copy((char *)dst + offset, ring_bytes, &ring_bytes);
        if (ring_bytes != info->ring_bytes)
            log_header(dst, head, info, head->bytes, ring_bytes, 0);
        return offset + ring_bytes;
    }
    return written;
}

rdch_u32 rdch_diagnostics_answer(rdch_u8 *dst, rdch_u32 size,
                                const struct rdch_log_head *head,
                                const struct rdch_log_info *info,
                                const struct rdch_slots *slots)
{
    unsigned i, count = 0;
    rdch_u32 offset = RDCH_LG_SIZE, origin = info->flags & RDCH_LG_F_ORIGIN;

    if (size < RDCH_LG_SIZE)
        return 0;
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if (slots->present & (1U << i))
            ++count;
    }
    log_header(dst, head, info, 0, 0, count);
    if (size >= RDCH_LG_SIZE + count * RDCH_RF_SIZE) {
        count = 0;
        for (i = 0; i < RDCH_RF_SLOTS; ++i) {
            if (slots->present & (1U << i)) {
                if (origin && (slots->current & (1U << i)))
                    origin |= 1UL << (RDCH_LG_ORIGIN_SHIFT + count);
                ++count;
                copy_bytes(dst + offset, slots->record[i], RDCH_RF_SIZE);
                offset += RDCH_RF_SIZE;
            }
        }
    }
    rdch_put32(dst + RDCH_LG_FLAGS, rdch_get32(dst + RDCH_LG_FLAGS) | origin);
    return offset;
}

static int snapshot_keeps(rdch_u32 type, rdch_u32 level)
{
    return level == RDCH_LEVEL_DIAG ||
           (type != RDCH_SN_PS2_PACKETS && type != RDCH_SN_SMB_REPORTS &&
            type != RDCH_SN_HID_REPORTS);
}

rdch_u32 rdch_snapshot_write(rdch_u8 *dst, rdch_u32 size,
                             const struct rdch_snapshot *snapshot,
                             const struct rdch_snapshot_block *blocks, unsigned count)
{
    rdch_u32 needed = RDCH_SN_SIZE, offset = RDCH_SN_SIZE;
    unsigned i;

    if (size < RDCH_SN_SIZE)
        return 0;
    for (i = 0; i < count; ++i) {
        if (!snapshot_keeps(blocks[i].type, snapshot->level))
            continue;
        if (needed > RDCH_UNKNOWN - RDCH_SN_BLOCK_SIZE ||
            blocks[i].length > RDCH_UNKNOWN - needed - RDCH_SN_BLOCK_SIZE ||
            (blocks[i].length && !blocks[i].data))
            return 0;
        needed += RDCH_SN_BLOCK_SIZE + blocks[i].length;
    }
    rdch_put32(dst, RDCH_SN_MAGIC_RHSN);
    rdch_put32(dst + 4, RDCH_DIAG_VERSION);
    rdch_put32(dst + 8, needed);
    rdch_put32(dst + 12, snapshot->driver);
    rdch_put32(dst + 16, snapshot->index);
    rdch_put32(dst + 20, snapshot->function);
    rdch_put32(dst + 24, snapshot->flags);
    rdch_put32(dst + 28, snapshot->level);
    if (size < needed)
        return RDCH_SN_SIZE;
    for (i = 0; i < count; ++i) {
        if (!snapshot_keeps(blocks[i].type, snapshot->level))
            continue;
        rdch_put32(dst + offset, blocks[i].type);
        rdch_put32(dst + offset + 4, blocks[i].length);
        copy_bytes(dst + offset + RDCH_SN_BLOCK_SIZE, blocks[i].data, blocks[i].length);
        offset += RDCH_SN_BLOCK_SIZE + blocks[i].length;
    }
    return offset;
}

enum rdch_read_result rdch_snapshot_next(struct rdch_snapshot_block *block,
                                         const rdch_u8 *src, rdch_u32 bytes,
                                         rdch_u32 *offset)
{
    rdch_u32 start = *offset;

    if (start < RDCH_SN_SIZE || start > bytes || bytes - start < RDCH_SN_BLOCK_SIZE)
        return RDCH_READ_INVALID;
    block->type = rdch_get32(src + start);
    block->length = rdch_get32(src + start + 4);
    start += RDCH_SN_BLOCK_SIZE;
    if (block->length > bytes - start)
        return RDCH_READ_INVALID;
    block->data = src + start;
    *offset = start + block->length;
    return RDCH_READ_OK;
}

enum rdch_read_result rdch_snapshot_read(struct rdch_snapshot *snapshot,
                                         const rdch_u8 *src, rdch_u32 size,
                                         rdch_u32 *bytes)
{
    struct rdch_snapshot_block block;
    rdch_u32 length, offset = RDCH_SN_SIZE;

    if (size < RDCH_SN_SIZE || rdch_get32(src) != RDCH_SN_MAGIC_RHSN)
        return RDCH_READ_INVALID;
    length = rdch_get32(src + 8);
    if (length < RDCH_SN_SIZE || length > size)
        return RDCH_READ_INVALID;
    if (rdch_get32(src + 4) != RDCH_DIAG_VERSION)
        return RDCH_READ_UNKNOWN;
    while (offset < length) {
        if (rdch_snapshot_next(&block, src, length, &offset) != RDCH_READ_OK)
            return RDCH_READ_INVALID;
    }
    snapshot->driver = rdch_get32(src + 12);
    snapshot->index = rdch_get32(src + 16);
    snapshot->function = rdch_get32(src + 20);
    snapshot->flags = rdch_get32(src + 24);
    snapshot->level = rdch_get32(src + 28);
    *bytes = length;
    return RDCH_READ_OK;
}
