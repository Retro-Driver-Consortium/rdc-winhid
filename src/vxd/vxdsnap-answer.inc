/* SPDX-License-Identifier: GPL-2.0-or-later */
#define HID_INVENTORY_MAX (8 + RDCH_SN_INVENTORY_COUNT * RDCH_SN_INVENTORY_ENTRY +                             RDCH_SN_PATH_COUNT * RDCH_SN_PATH_SIZE)
#define HID_REFUSED_MAX (RDCH_SN_REF_BLOCKS + 3 * RDCH_SN_BLOCK_SIZE +                          HID_ID_MAX + RDCH_SN_HID_DESC_SIZE + HID_DESC_MAX)
#include "rdchid-build.h"

#define HID_LEGACY_REPORT_BYTES (HID_CAPTURE_REPORTS * (1 + HID_CAPTURE_REPORT_SIZE))
typedef char hid_legacy_answer_fits[(RDCH_SN_SIZE + 7 * RDCH_SN_BLOCK_SIZE + 4 + 40 + 12 +
    HID_CAPTURE_QUERIES + HID_LEGACY_REPORT_BYTES + HID_ID_MAX + RDCH_SN_BINDING_SIZE <= RDCH_SN_MAX) ? 1 : -1];
typedef char hid_i2c_answer_fits[(RDCH_SN_SIZE + 8 * RDCH_SN_BLOCK_SIZE + HID_ID_MAX +
    RDCH_SN_HID_DESC_SIZE + HID_DESC_MAX + RDCH_SN_BINDING_SIZE + RDCH_SN_TRANSFER_SIZE +
    RDCH_SN_CAL_STORE_SIZE + HID_REPORT_BYTES <= RDCH_SN_MAX) ? 1 : -1];
typedef char hid_refused_block_fits[(HID_REFUSED_MAX <= RDCH_SN_REFUSED_MAX) ? 1 : -1];
typedef char hid_driver_answer_fits[(RDCH_SN_SIZE + 4 * RDCH_SN_BLOCK_SIZE +
    RDCH_SN_DRV_PATH + RDCH_SN_PLATFORM_SIZE + HID_REFUSED_MAX + HID_INVENTORY_MAX <= RDCH_SN_MAX) ? 1 : -1];

struct hid_snap_work {
    struct rdch_snapshot_block blocks[8];
    u8 identity[HID_ID_MAX], binding[RDCH_SN_BINDING_SIZE], transfer[RDCH_SN_TRANSFER_SIZE];
    u8 entry[RDCH_EV_SIZE];
    u8 state[40], regs[12], id[4], calibration[RDCH_SN_CAL_STORE_SIZE];
    u8 driver[RDCH_SN_DRV_PATH], platform[RDCH_SN_PLATFORM_SIZE];
    union {
        struct {
            u8 queries[HID_CAPTURE_QUERIES], reports[HID_LEGACY_REPORT_BYTES];
        } legacy;
        u8 reports[HID_REPORT_BYTES];
        struct {
            u8 refused[HID_REFUSED_MAX], inventory[HID_INVENTORY_MAX];
        } scope;
    } payload;
};

static unsigned hid_snap_inventory(struct hid_snap_work *work, unsigned count)
{
    unsigned i;
    u8 *dst = work->payload.scope.inventory;
    u8 *p = dst + RDCH_SN_INV_ENTRIES;
    for (i = 0; i < count; ++i, p += RDCH_SN_INVENTORY_ENTRY) {
        const struct hid_snap_inventory_row *row = &hid_snap_rows[i];
        u32 f = irq_save();
        memcpy(p, row->entry, RDCH_SN_INVENTORY_ENTRY);
        irq_restore(f);
    }
    rdch_put32(dst, count);
    rdch_put32(p, 0);
    return (unsigned)(p - dst) + 4;
}

static unsigned hid_snap_legacy(struct hid_snap_work *work, struct rdch_snapshot *snapshot,
                                const u8 *entry, u32 generation)
{
    struct rdch_snapshot_block *b = work->blocks;
    const struct hid_capture *capture = &hid_snapshots[snapshot->index];
    unsigned count = 0, used, i, length = 0;
    u32 f, protocol = rdch_get32(entry + RDCH_EV_PROTOCOL);
    u32 route = rdch_get32(entry + RDCH_EV_ROUTE);
    int ps2 = snapshot->function == HID_PS2_DIAG;
    int pad = !ps2 || protocol == RDCH_PROTOCOL_SYNAPTICS ||
              protocol == RDCH_PROTOCOL_ALPS || protocol == RDCH_PROTOCOL_ELAN;

    if (!route) route = ps2 ? RDCH_ROUTE_PS2 : RDCH_ROUTE_SMBUS;
    if (ps2 && route == RDCH_ROUTE_PS2_TO_SMBUS) route = RDCH_ROUTE_PS2;
    i = hid_snap_identity(work->identity, route,
        ps2 ? 2 : rdch_get32(entry + RDCH_EV_BUS_ADDR),
        ps2 ? rdch_get32(entry + RDCH_EV_INTERRUPT) : rdch_get32(entry + RDCH_EV_PCI_LOC), RDCH_UNKNOWN, 0,
        rdch_get32(entry + RDCH_EV_ACPI_STA),
        entry[RDCH_EV_ACPI_PATH] ? (const char *)entry + RDCH_EV_PNP_ID : NULL,
        NULL);
    hid_snap_block(b + count++, RDCH_SN_IDENTITY, work->identity, i);
    memset(work->binding, 0, sizeof(work->binding));
    rdch_put32(work->binding + RDCH_SN_BIND_MODE, 2);
    rdch_put32(work->binding + RDCH_SN_BIND_PAGE, pad ? 13 : 1);
    rdch_put32(work->binding + RDCH_SN_BIND_USAGE, pad ? 5 : 2);
    rdch_put32(work->binding + RDCH_SN_BIND_CONTACTS, rdch_get32(entry + RDCH_EV_CONTACTS));
    rdch_put32(work->binding + RDCH_SN_BIND_SERVED, rdch_get32(entry + RDCH_EV_CONTACTS));
    hid_snap_block(b + count++, RDCH_SN_BINDING, work->binding, sizeof(work->binding));
    if (!ps2 && snapshot->function != HID_SMB_DIAG) return count;
    if (ps2) {
        rdch_put32(work->id, rdch_get32(entry + RDCH_EV_FW1));
        hid_snap_block(b + count++, RDCH_SN_PS2_ID, work->id, sizeof(work->id));
        memcpy(work->state, entry + RDCH_EV_PROTOCOL, 16);
        memcpy(work->state + 16, entry + RDCH_EV_X_MIN, 24);
        hid_snap_block(b + count++, RDCH_SN_PS2_STATE, work->state, sizeof(work->state));
    }
    f = irq_save();
    if (generation != hid_capture_generation) {
        irq_restore(f);
        return count;
    }
    snapshot->flags = capture->flags;
    for (i = 0; i < 3; ++i) rdch_put32(work->regs + 4*i, capture->regs[i]);
    used = capture->used;
    irq_restore(f);
    hid_snap_block(b + count++, ps2 ? RDCH_SN_PS2_8042 : RDCH_SN_SMB_HOST,
                   work->regs, sizeof(work->regs));
    for (i = 0; i < used; i += 128) {
        f = irq_save();
        if (generation != hid_capture_generation) {
            irq_restore(f);
            return count;
        }
        memcpy(work->payload.legacy.queries + i, capture->queries + i, MIN(128, used - i));
        irq_restore(f);
    }
    hid_snap_block(b + count++, ps2 ? RDCH_SN_PS2_QUERY :
                   protocol == RDCH_PROTOCOL_RMI4_SMBUS ? RDCH_SN_SMB_RMI : RDCH_SN_SMB_ELAN,
                   work->payload.legacy.queries, used);
    if (snapshot->level == RDCH_LEVEL_DIAG) {
        unsigned records, first;
        u32 report_generation;
        f = irq_save();
        report_generation = capture->report_generation;
        records = capture->report_count;
        first = capture->report_next + HID_CAPTURE_REPORTS - records;
        irq_restore(f);
        for (i = 0; i < records; ++i) {
            unsigned slot = (first + i) % HID_CAPTURE_REPORTS, n;
            f = irq_save();
            if (generation != hid_capture_generation ||
                report_generation != capture->report_generation) {
                irq_restore(f);
                return count;
            }
            n = capture->report_len[slot];
            work->payload.legacy.reports[length++] = (u8)n;
            memcpy(work->payload.legacy.reports + length, capture->reports[slot], n);
            length += n;
            irq_restore(f);
        }
        if (length) hid_snap_block(b + count++, ps2 ? RDCH_SN_PS2_PACKETS : RDCH_SN_SMB_REPORTS,
                                   work->payload.legacy.reports, length);
    }
    return count;
}

static unsigned hid_snap_i2c_answer(struct hid_snap_work *work, struct rdch_snapshot *snapshot,
                                   const struct hid_i2c_snapshot *snap)
{
    struct rdch_snapshot_block *b = work->blocks;
    unsigned count = hid_snap_descriptors(snap, b);
    unsigned i, length = 0, records, first, expected;
    int fallback, pen;
    u32 generation, f;
    f = irq_save();
    fallback = snap->fallback;
    pen = !fallback && snap->pen;
    expected = fallback ? snap->fallback_length : pen ? snap->pen_length : snap->capture_length;
    memcpy(work->transfer, snap->transfer, sizeof(work->transfer));
    records = snap->count;
    first = snap->next + RDCH_SN_REPORT_COUNT - records;
    generation = snap->generation;
    irq_restore(f);
    hid_snap_block(b + count++, RDCH_SN_BINDING,
                   fallback ? snap->fallback_binding : pen ? snap->pen_binding : snap->binding,
                   sizeof(snap->binding));
    if (snap->keyboard_free)
        hid_snap_block(b + count++, RDCH_SN_TRANSFER, work->transfer, sizeof(work->transfer));
    if (snap->touch && !fallback) {
        memset(work->calibration, 0, sizeof(work->calibration));
        rdch_put32(work->calibration + RDCH_SN_CAL_MODE, RDCH_UNKNOWN);
        rdch_put32(work->calibration + RDCH_SN_CAL_POINTS, RDCH_UNKNOWN);
        rdch_put32(work->calibration + RDCH_SN_CAL_ROTATION, RDCH_UNKNOWN);
        rdch_put32(work->calibration + RDCH_SN_CAL_STORE_STATE, RDCH_SN_CAL_STORE_UNKNOWN);
        hid_snap_block(b + count++, RDCH_SN_CALIB, work->calibration, sizeof(work->calibration));
    }
    if (snapshot->level == RDCH_LEVEL_DIAG && records) {
        unsigned record_size = RDCH_SN_REPORT_DATA + MIN(expected, RDCH_SN_REPORT_MAX);
        for (i = 0; i < records; ++i) {
            unsigned slot = (first + i) % RDCH_SN_REPORT_COUNT;
            f = irq_save();
            if (generation != snap->generation) {
                irq_restore(f);
                return count;
            }
            memcpy(work->payload.reports + length, snap->reports + slot * HID_REPORT_RECORD,
                   record_size);
            irq_restore(f);
            length += record_size;
        }
        hid_snap_block(b + count++, RDCH_SN_HID_REPORTS, work->payload.reports, length);
    }
    return count;
}

static unsigned hid_snap_driver_answer(struct hid_snap_work *work, unsigned devices,
                                      const struct hid_i2c_snapshot *refused)
{
    unsigned i, count = 0, bytes, inventory = 0;
    u32 f = irq_save(), claimed = 0;
    for (i = 0; i < hid_snap_controller_count; ++i)
        claimed += hid_snap_controllers[i].claimed != 0;
    inventory = hid_snap_row_count;
    memcpy(work->platform, hid_snap_platform, sizeof(work->platform));
    rdch_put32(work->platform + RDCH_SN_PLAT_CONTROLLERS, hid_snap_controller_count);
    rdch_put32(work->platform + RDCH_SN_PLAT_CLAIMED, claimed);
    irq_restore(f);
    memset(work->driver, 0, sizeof(work->driver));
    rdch_put32(work->driver + RDCH_SN_DRV_CODE, RDCH_DRV_VXD);
    rdch_put32(work->driver + RDCH_SN_DRV_VERSION, (u32)HID_VERSION << 16);
    rdch_put32(work->driver + RDCH_SN_DRV_BUILD, RDCH_BUILD_ID);
    rdch_put32(work->driver + RDCH_SN_DRV_FLAVOUR, RDCH_SN_IMAGE_VXD);
    rdch_put32(work->driver + RDCH_SN_DRV_OPTIONS, hid_snap_options);
    rdch_put32(work->driver + RDCH_SN_DRV_DEVICES, devices);
    rdch_put32(work->driver + RDCH_SN_DRV_UPTIME, vmm_system_time());
    hid_snap_block(work->blocks + count++, RDCH_SN_PLATFORM, work->platform, sizeof(work->platform));
    hid_snap_block(work->blocks + count++, RDCH_SN_DRIVER, work->driver, sizeof(work->driver));
    if (refused) {
        struct rdch_snapshot_block nested[3];
        u8 *p = work->payload.scope.refused;
        unsigned descriptors = hid_snap_descriptors(refused, nested);
        memcpy(p, refused->refused, sizeof(refused->refused));
        bytes = sizeof(refused->refused);
        for (i = 0; i < descriptors; ++i)
            bytes += rdch_sn_block_write(p + bytes, HID_REFUSED_MAX - bytes, nested + i);
        hid_snap_block(work->blocks + count++, RDCH_SN_REFUSED_START, p, bytes);
    }
    bytes = hid_snap_inventory(work, inventory);
    hid_snap_block(work->blocks + count++, RDCH_SN_INVENTORY, work->payload.scope.inventory, bytes);
    return count;
}

static u32 hid_snapshot_answer(u32 index, u8 *dst, u32 size)
{
    struct rdch_snapshot snapshot = { RDCH_DRV_VXD, 0, 0, 0, 0 };
    struct hid_snap_work *work;
    struct hid_i2c_snapshot *snap = NULL;
    const u8 *entry = NULL;
    unsigned devices, count;
    u32 f, written, generation;
    u8 *answer;
    int scope = index == RDCH_SN_SCOPE_DRIVER;

    f = irq_save();
    if (hid_snap_closed) {
        irq_restore(f);
        return 0;
    }
    ++hid_snap_in_progress;
    irq_restore(f);
    work = vmm_heap_alloc(sizeof(*work) + size);
    if (!work) {
        f = irq_save();
        --hid_snap_in_progress;
        irq_restore(f);
        return 0;
    }
    answer = (u8 *)(work + 1);
    f = irq_save();
    devices = hid_evidence.count;
    generation = hid_capture_generation;
    snapshot.index = index;
    snapshot.level = hid_log_head()->level;
    if (scope) snap = hid_last_refused;
    else if (index < devices) {
        memcpy(work->entry, hid_evidence.entry[index], sizeof(work->entry));
        entry = work->entry;
        snapshot.function = rdch_get32(entry + RDCH_EV_FUNCTION);
        snap = hid_i2c_snapshots[index];
    }
    if (snap) ++snap->refs;
    irq_restore(f);

    if (scope) {
        snapshot.flags |= RDCH_SN_ACPI_PARTIAL;
        count = hid_snap_driver_answer(work, devices, snap);
    }
    else if (snap) count = hid_snap_i2c_answer(work, &snapshot, snap);
    else if (index >= devices) count = 0;
    else if (snapshot.function == RDCH_FN_SERIAL_TOUCH)
        count = 0;
    else if (snapshot.function == HID_I2C_DIAG) {
        unsigned n = hid_snap_identity(work->identity, RDCH_ROUTE_PLATFORM_I2C,
            rdch_get32(entry + RDCH_EV_BUS_ADDR), RDCH_UNKNOWN, RDCH_UNKNOWN,
            rdch_get32(entry + RDCH_EV_FW3) ? (unsigned)(rdch_get32(entry + RDCH_EV_FW3) >> 16) : 0xffffU,
            rdch_get32(entry + RDCH_EV_ACPI_STA), (const char *)entry + RDCH_EV_PNP_ID,
            NULL);
        hid_snap_block(work->blocks, RDCH_SN_IDENTITY, work->identity, n);
        count = 1;
    } else count = hid_snap_legacy(work, &snapshot, entry, generation);
    written = (count || snapshot.function == RDCH_FN_SERIAL_TOUCH) ? rdch_snapshot_write(answer, size, &snapshot, work->blocks, count) : 0;
    hid_snap_release(snap);
    if (written) memcpy(dst, answer, written);
    vmm_heap_free(work);
    f = irq_save();
    --hid_snap_in_progress;
    irq_restore(f);
    return written;
}

static u32 hid_snapshot_control(u32 index, u8 *out, u32 size, u32 *written, u32 *needed)
{
    u32 f = irq_save();
    int valid = !hid_snap_closed && (index == RDCH_SN_SCOPE_DRIVER || index < hid_evidence.count);
    irq_restore(f);
    if (!valid) return ERROR_INVALID_PARAMETER;
    if (size < RDCH_SN_SIZE) {
        *needed = RDCH_SN_SIZE;
        return ERROR_INSUFFICIENT_BUFFER;
    }
    *written = hid_snapshot_answer(index, out, MIN(size, RDCH_SN_MAX));
    if (!*written) return ERROR_NOT_ENOUGH_MEMORY;
    *needed = rdch_get32(out + 8);
    return 0;
}
