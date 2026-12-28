/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../core/diag/hiddump.h"
#include "wh_transport.h"

#define HID_ID_MAX (RDCH_SN_ID_ROUTE_DATA + 10 + RDCH_SN_ID_ACPI_SIZE)
#define HID_DESC_MAX (RDCH_SN_DESC_DATA + RDCH_SN_REPORT_DESC_MAX)
#define HID_REPORT_RECORD (RDCH_SN_REPORT_DATA + RDCH_SN_REPORT_MAX)
#define HID_REPORT_BYTES (RDCH_SN_REPORT_COUNT * HID_REPORT_RECORD)

struct hid_i2c_snapshot {
    unsigned refs, report_bytes, identity_bytes, capture_length;
    int has_hid;
    u32 owner, capture_id, generation;
    char acpi_segment[RDCH_PATH_SIZE];
    int keyboard_free, valid_layout, numbered, touch, fallback;
    unsigned fallback_length;
    u32 fallback_id;
    u8 fallback_binding[RDCH_SN_BINDING_SIZE];
    /* A screen with a pen: the pen collection's binding, active while the touch
       host takes pen reports. */
    int pen, pen_bound;
    unsigned pen_length;
    u32 pen_id;
    u8 pen_binding[RDCH_SN_BINDING_SIZE];
    char bus_path[sizeof(((struct acpi_hidi2c *)0)->resource[0].path)];
    u8 identity[HID_ID_MAX], hid[RDCH_SN_HID_DESC_SIZE];
    u8 binding[RDCH_SN_BINDING_SIZE], transfer[RDCH_SN_TRANSFER_SIZE];
    u8 refused[RDCH_SN_REF_BLOCKS];
    u16 lengths[256];
    unsigned count, next;
    u8 reports[HID_REPORT_BYTES];
    u8 descriptor[HID_DESC_MAX];
};

static struct hid_i2c_snapshot *hid_i2c_snapshots[RDCH_EV_MAX], *hid_last_refused;
static u32 hid_snap_platform[RDCH_SN_PLATFORM_SIZE / 4], hid_snap_options;
static struct { u32 owner; int claimed; } hid_snap_controllers[RDCH_SN_INVENTORY_COUNT];
static unsigned hid_snap_controller_count, hid_snap_in_progress;
static int hid_snap_closed;

struct hid_snap_inventory_row {
    u8 entry[RDCH_SN_INVENTORY_ENTRY], path[RDCH_SN_PATH_SIZE];
    char resource[sizeof(((struct acpi_hidi2c *)0)->resource[0].path)];
};
static struct hid_snap_inventory_row hid_snap_rows[RDCH_SN_INVENTORY_COUNT];
static unsigned hid_snap_row_count;

static void hid_snap_row(u32 kind, u32 location, u32 pci, unsigned address,
                         unsigned reg, unsigned outcome, unsigned reason,
                         const struct acpi_hidi2c *a, const char *hid, const u8 *identity,
                         const char *resource, u32 irq)
{
    struct hid_snap_inventory_row *row;
    const char *path = a ? a->seg : "";
    unsigned i, match, unresolved;
    u8 *p;
    u32 f = irq_save();
    match = unresolved = hid_snap_row_count;
    for (i = 0; i < hid_snap_row_count; ++i) {
        u32 previous;
        row = &hid_snap_rows[i];
        p = row->entry;
        if (rdch_get32(p + RDCH_SN_INV_ENTRY_KIND) != kind ||
            rdch_get16(p + RDCH_SN_INV_ENTRY_ADDRESS) != (u16)address ||
            strncmp((const char *)row->path, path, RDCH_SN_PATH_SIZE) ||
            strncmp(row->resource, resource ? resource : "", sizeof(row->resource)) ||
            (kind == RDCH_SN_INV_ACPI &&
             strncmp((const char *)p + RDCH_SN_INV_ENTRY_HID, hid, 16))) continue;
        previous = rdch_get32(p + RDCH_SN_INV_ENTRY_PCI_LOCATION);
        if (previous == location) match = i;
        else if (kind == RDCH_SN_INV_I2C && location != I2C_OWN_UNKNOWN &&
                 a && resource && previous == I2C_OWN_UNKNOWN)
            unresolved = i;
    }
    if (match == hid_snap_row_count) match = unresolved;
    else if (unresolved < hid_snap_row_count) {
        /* A failed resolved probe can already have created the destination row. */
        --hid_snap_row_count;
        for (i = unresolved; i < hid_snap_row_count; ++i)
            hid_snap_rows[i] = hid_snap_rows[i + 1];
        if (match > unresolved) --match;
    }
    i = match;
    if (i < RDCH_SN_INVENTORY_COUNT) {
        row = &hid_snap_rows[i];
        p = row->entry;
        if (i == hid_snap_row_count) ++hid_snap_row_count;
        memset(row, 0, sizeof(*row));
        rdch_put32(p + RDCH_SN_INV_ENTRY_KIND, kind);
        rdch_put32(p + RDCH_SN_INV_ENTRY_OUTCOME, outcome);
        rdch_put32(p + RDCH_SN_INV_ENTRY_REASON, reason);
        rdch_put32(p + RDCH_SN_INV_ENTRY_PCI_LOCATION, location);
        rdch_put32(p + RDCH_SN_INV_ENTRY_PCI_ID, pci);
        rdch_put16(p + RDCH_SN_INV_ENTRY_ADDRESS, (u16)address);
        rdch_put16(p + RDCH_SN_INV_ENTRY_REGISTER, (u16)reg);
        rdch_put32(p + RDCH_SN_INV_ENTRY_SPEED, a ? a->speed / 1000 : RDCH_UNKNOWN);
        rdch_put32(p + RDCH_SN_INV_ENTRY_IRQ, irq);
        rdch_put32(p + RDCH_SN_INV_ENTRY_CID_COUNT, RDCH_UNKNOWN);
        rdch_put32(p + RDCH_SN_INV_ENTRY_STA, RDCH_UNKNOWN);
        rdch_put32(p + RDCH_SN_INV_ENTRY_PATH, RDCH_UNKNOWN);
        if (hid) strlcpy((char *)p + RDCH_SN_INV_ENTRY_HID, hid, 16);
        strlcpy((char *)row->path, path, sizeof(row->path));
        if (resource) strlcpy(row->resource, resource, sizeof(row->resource));
        if (identity) memcpy(p + RDCH_SN_INV_ENTRY_IDENTITY, identity, 2);
    }
    irq_restore(f);
}

u32 hid_snap_i2c_pci(u32 owner)
{
    return owner <= 0xffffUL ? pci_rd32((unsigned)(owner >> 8),
               (unsigned)((owner >> 3) & 31), (unsigned)(owner & 7), 0) : RDCH_UNKNOWN;
}

void hid_snap_i2c_candidate(const struct acpi_hidi2c *a, const char *resource, u32 owner,
                            unsigned address, unsigned reg, unsigned reason)
{
    hid_snap_row(RDCH_SN_INV_I2C, owner, hid_snap_i2c_pci(owner), address, reg,
                 RDCH_SN_INV_NOT_TAKEN, reason, a, a ? a->hid : NULL, NULL,
                 resource, RDCH_UNKNOWN);
}

void hid_snap_i2c_taken(const struct acpi_hidi2c *a, const char *resource, u32 owner,
                        u32 pci, unsigned address, unsigned reg, u32 irq)
{
    if (!hid_snap_closed)
        hid_snap_row(RDCH_SN_INV_I2C, owner, pci, address, reg, RDCH_SN_INV_TAKEN,
                     0, a, a ? a->hid : NULL, NULL, resource, irq);
}

void hid_snap_smb_inventory(unsigned kind, u32 bdf, u32 pci, unsigned address,
                            unsigned outcome, unsigned reason, const u8 *identity)
{
    hid_snap_row(kind, bdf, pci, address, 0xffffU, outcome, reason, NULL, NULL, identity, NULL, RDCH_UNKNOWN);
}

void hid_snap_ps2_passthrough(unsigned outcome, unsigned reason, const u8 *identity)
{
    hid_snap_row(RDCH_SN_INV_PASSTHROUGH, RDCH_UNKNOWN, RDCH_UNKNOWN, WH_PS2_AUX_PORT,
                 0xffffU, outcome, reason, NULL, NULL, identity, NULL, 12);
}

void hid_snap_ps2_acpi(const char *hid)
{
    if (*hid)
        hid_snap_row(RDCH_SN_INV_ACPI, RDCH_UNKNOWN, RDCH_UNKNOWN, 0xffffU, 0xffffU,
                     RDCH_SN_INV_NOT_TRIED, 0, NULL, hid, NULL, NULL, RDCH_UNKNOWN);
}


static void hid_snap_block(struct rdch_snapshot_block *b, unsigned type,
                           const u8 *data, unsigned length)
{
    b->type = type;
    b->data = data;
    b->length = length;
}

static unsigned hid_snap_identity(u8 *dst, u32 route, u32 address, u32 pci,
                                  u32 speed, unsigned reg, u32 sta,
                                  const char *hid, const char *path)
{
    unsigned fixed = RDCH_SN_ID_ROUTE_DATA;
    memset(dst, 0, HID_ID_MAX);
    rdch_put32(dst + RDCH_SN_ID_ROUTE, route);
    if (route == RDCH_ROUTE_PLATFORM_I2C) {
        rdch_put16(dst + fixed + RDCH_SN_ID_I2C_ADDRESS, (u16)address);
        rdch_put32(dst + fixed + RDCH_SN_ID_I2C_SPEED, speed);
        rdch_put16(dst + fixed + RDCH_SN_ID_I2C_REGISTER, (u16)reg);
        fixed += 8;
    } else if (route == RDCH_ROUTE_SMBUS || route == RDCH_ROUTE_PS2_TO_SMBUS) {
        rdch_put16(dst + fixed + RDCH_SN_ID_SMB_ADDRESS, (u16)address);
        rdch_put32(dst + fixed + RDCH_SN_ID_SMB_PCI, pci);
        fixed += 6;
    } else if (route == RDCH_ROUTE_PS2) {
        rdch_put32(dst + fixed + RDCH_SN_ID_PS2_PORT, address);
        rdch_put32(dst + fixed + RDCH_SN_ID_PS2_IRQ, pci);
        fixed += RDCH_SN_ID_PS2_SIZE;
    }
    dst += fixed;
    if (hid) strlcpy((char *)dst + RDCH_SN_ID_ACPI_HID, hid, 16);
    if (path) strlcpy((char *)dst + RDCH_SN_ID_ACPI_PATH, path, RDCH_SN_PATH_SIZE);
    rdch_put32(dst + RDCH_SN_ID_ACPI_STA, sta);
    return fixed + RDCH_SN_ID_ACPI_SIZE;
}

void hid_snap_release(struct hid_i2c_snapshot *snap)
{
    unsigned refs;
    u32 f;
    if (!snap) return;
    f = irq_save();
    refs = --snap->refs;
    irq_restore(f);
    if (!refs) vmm_heap_free(snap);
}

struct hid_i2c_snapshot *hid_snap_i2c_new(const struct acpi_hidi2c *acpi,
    u32 owner, const char *path, unsigned address, unsigned reg, const u8 *hid,
    const u8 *report, unsigned declared, int status)
{
    struct hid_i2c_snapshot *snap = vmm_heap_alloc(sizeof(*snap));
    unsigned kept = report ? MIN(declared, RDCH_SN_REPORT_DESC_MAX) : 0;
    if (!snap) return NULL;
    memset(snap, 0, sizeof(*snap));
    snap->refs = 1;
    snap->owner = owner;
    if (path) strlcpy(snap->bus_path, path, sizeof(snap->bus_path));
    if (acpi) strlcpy(snap->acpi_segment, acpi->seg, sizeof(snap->acpi_segment));
    snap->identity_bytes = hid_snap_identity(snap->identity, RDCH_ROUTE_PLATFORM_I2C,
        address, owner, acpi ? acpi->speed / 1000 : RDCH_UNKNOWN, reg, RDCH_UNKNOWN,
        acpi ? acpi->hid : NULL, NULL);
    if (hid) {
        memcpy(snap->hid, hid, sizeof(snap->hid));
        snap->has_hid = 1;
    }
    rdch_put32(snap->descriptor + RDCH_SN_DESC_DECLARED, declared);
    rdch_put32(snap->descriptor + RDCH_SN_DESC_FLAGS,
        status ? RDCH_SN_DESC_FAILED : kept < declared && report ? RDCH_SN_DESC_CUT : 0);
    rdch_put32(snap->descriptor + RDCH_SN_DESC_STATUS, status);
    if (kept) memcpy(snap->descriptor + RDCH_SN_DESC_DATA, report, kept);
    if (declared || report || status) snap->report_bytes = RDCH_SN_DESC_DATA + kept;
    return snap;
}

static unsigned hid_snap_descriptors(const struct hid_i2c_snapshot *snap,
                                     struct rdch_snapshot_block *blocks)
{
    unsigned count = 0;
    hid_snap_block(blocks + count++, RDCH_SN_IDENTITY, snap->identity, snap->identity_bytes);
    if (snap->has_hid)
        hid_snap_block(blocks + count++, RDCH_SN_HID_DESC, snap->hid, sizeof(snap->hid));
    if (snap->report_bytes)
        hid_snap_block(blocks + count++, RDCH_SN_REPORT_DESC, snap->descriptor, snap->report_bytes);
    return count;
}

void hid_snap_i2c_bind(struct hid_i2c_snapshot *snap, unsigned protocol, int report_id,
                       unsigned read_length, unsigned contacts, int fallback_id, int pen_id)
{
    struct rdch_hid *hid;
    struct rdch_snapshot_block blocks[3], binding;
    const struct rdch_hid_application *app;
    unsigned i, longest = 0;
    u32 usage;
    u8 *b;
    if (!snap) return;
    snap->touch = protocol == RDCH_PROTOCOL_I2C_TOUCHSCREEN || protocol == RDCH_PROTOCOL_I2C_PEN;
    b = snap->binding;
    usage = protocol == RDCH_PROTOCOL_I2C_TOUCHPAD ? 0xD0005UL :
            protocol == RDCH_PROTOCOL_I2C_TOUCHSCREEN ? 0xD0004UL :
            protocol == RDCH_PROTOCOL_I2C_PEN ? 0xD0002UL : 0x10002UL;
    rdch_put32(b + RDCH_SN_BIND_MODE, 2);
    rdch_put32(b + RDCH_SN_BIND_PAGE, usage >> 16);
    rdch_put32(b + RDCH_SN_BIND_USAGE, (u16)usage);
    rdch_put32(b + RDCH_SN_BIND_READ, read_length);
    rdch_put32(b + RDCH_SN_BIND_CONTACTS, RDCH_UNKNOWN);
    rdch_put32(b + RDCH_SN_BIND_SERVED, contacts);
    rdch_put32(b + RDCH_SN_BIND_ID, RDCH_UNKNOWN);
    hid = vmm_heap_alloc(sizeof(*hid));
    if (!hid) return;
    rdch_hid_dump(NULL, hid, snap->descriptor + RDCH_SN_DESC_DATA,
                  snap->report_bytes - RDCH_SN_DESC_DATA);
    rdch_put32(b + RDCH_SN_BIND_ID, (u32)report_id);
    hid_snap_descriptors(snap, blocks);
    hid_snap_block(&binding, RDCH_SN_BINDING, b, RDCH_SN_BINDING_SIZE);
    snap->capture_length = rdch_hid_capture_length(hid, blocks + 2, &binding, &snap->capture_id);
    snap->valid_layout = hid->original_valid;
    snap->keyboard_free = snap->valid_layout && !hid->keyboard;
    snap->numbered = hid->ids_used;
    app = rdch_hid_application(hid, b);
    if (app && app->finger_inputs)
        rdch_put32(b + RDCH_SN_BIND_CONTACTS, app->finger_inputs);
    if (hid->keyboard || !hid->original_valid) {
        rdch_put32(b + RDCH_SN_BIND_FLAGS, RDCH_SN_BIND_KEYBOARD);
        snap->capture_length = 0;
    }
    for (i = 0; i < 256; ++i) {
        snap->lengths[i] = hid->input_bytes[i];
        if (snap->lengths[i] > longest) longest = snap->lengths[i];
    }
    rdch_put32(b + RDCH_SN_BIND_LONGEST, longest);
    if (hid->apps) rdch_put32(b + RDCH_SN_BIND_IGNORED, hid->apps - 1);
    rdch_hid_binding_fields(hid, snap->descriptor + RDCH_SN_DESC_DATA,
                             snap->report_bytes - RDCH_SN_DESC_DATA, b);
    if (fallback_id >= 0) {
        b = snap->fallback_binding;
        memcpy(b, snap->binding, RDCH_SN_BIND_FIELDS);
        rdch_put32(b + RDCH_SN_BIND_PAGE, 1);
        rdch_put32(b + RDCH_SN_BIND_USAGE, 2);
        rdch_put32(b + RDCH_SN_BIND_ID, (u32)fallback_id);
        rdch_put32(b + RDCH_SN_BIND_CONTACTS, 0);
        rdch_put32(b + RDCH_SN_BIND_SERVED, 0);
        rdch_put32(b + RDCH_SN_BIND_FLAGS, rdch_get32(snap->binding + RDCH_SN_BIND_FLAGS));
        if (hid->apps) rdch_put32(b + RDCH_SN_BIND_IGNORED, hid->apps - 1);
        binding.data = b;
        snap->fallback_length = rdch_hid_capture_length(hid, blocks + 2, &binding, &snap->fallback_id);
        if (!snap->keyboard_free) snap->fallback_length = 0;
        rdch_hid_binding_fields(hid, snap->descriptor + RDCH_SN_DESC_DATA,
                                 snap->report_bytes - RDCH_SN_DESC_DATA, b);
    }
    if (snap->touch && contacts && pen_id >= 0) {
        b = snap->pen_binding;
        memcpy(b, snap->binding, RDCH_SN_BIND_FIELDS);
        rdch_put32(b + RDCH_SN_BIND_PAGE, 0xD);
        rdch_put32(b + RDCH_SN_BIND_USAGE, 2);
        rdch_put32(b + RDCH_SN_BIND_ID, (u32)pen_id);
        rdch_put32(b + RDCH_SN_BIND_CONTACTS, RDCH_UNKNOWN);
        rdch_put32(b + RDCH_SN_BIND_SERVED, 0);
        if (hid->apps) rdch_put32(b + RDCH_SN_BIND_IGNORED, hid->apps - 1);
        binding.data = b;
        snap->pen_length = rdch_hid_capture_length(hid, blocks + 2, &binding, &snap->pen_id);
        if (!snap->keyboard_free) snap->pen_length = 0;
        rdch_hid_binding_fields(hid, snap->descriptor + RDCH_SN_DESC_DATA,
                                 snap->report_bytes - RDCH_SN_DESC_DATA, b);
        snap->pen_bound = 1;
    }
    vmm_heap_free(hid);
}

/* Called under the evidence lock when the matching device starts in full. */
static struct hid_i2c_snapshot *hid_snap_clear_refused(const struct rdch_evidence *device,
                                                       u32 owner, const char *path)
{
    struct hid_i2c_snapshot *refused = hid_last_refused;

    if (device->state != RDCH_STATE_SERVED || !refused) return NULL;
    if (device->acpi_path[0]) {
        if (!hid_i2c_named_match(refused->acpi_segment, refused->owner,
                                 refused->owner == I2C_OWN_UNKNOWN,
                                 device->acpi_path, owner, owner != I2C_OWN_UNKNOWN))
            return NULL;
    } else if (refused->acpi_segment[0] || owner != refused->owner ||
               device->bus_addr != rdch_get16(refused->identity + RDCH_SN_ID_ROUTE_DATA)) {
        return NULL;
    }
    if (owner == I2C_OWN_NONE && refused->owner == owner && path && path[0] &&
        refused->bus_path[0] && strncmp(path, refused->bus_path, sizeof(refused->bus_path)))
        return NULL;
    hid_last_refused = NULL;
    return refused;
}

void hid_snap_i2c_refuse(struct hid_i2c_snapshot *snap, unsigned step, unsigned reason,
                         u32 detail, u32 detail2)
{
    struct hid_i2c_snapshot *old;
    u32 f;
    if (!snap) return;
    rdch_put32(snap->refused + RDCH_SN_REF_STEP, step);
    rdch_put32(snap->refused + RDCH_SN_REF_REASON, reason);
    rdch_put32(snap->refused + RDCH_SN_REF_DETAIL, detail);
    rdch_put32(snap->refused + RDCH_SN_REF_DETAIL2, detail2);
    rdch_put32(snap->refused + RDCH_SN_REF_UPTIME, vmm_system_time());
    f = irq_save();
    if (hid_snap_closed) {
        irq_restore(f);
        hid_snap_release(snap);
        return;
    }
    old = hid_last_refused;
    hid_last_refused = snap;
    irq_restore(f);
    hid_snap_release(old);
}

void hid_snap_i2c_fallback(int index)
{
    struct hid_i2c_snapshot *snap;
    u32 f = irq_save();
    if (index >= 0 && (unsigned)index < hid_evidence.count) {
        snap = hid_i2c_snapshots[index];
        if (snap) {
            snap->fallback = 1;
            snap->count = snap->next = 0;
            ++snap->generation;
        }
    }
    irq_restore(f);
}

static void hid_snap_increment(u8 *base, unsigned offset)
{
    rdch_put32(base + offset, rdch_get32(base + offset) + 1);
}

#ifdef RDCH_I2C_TRACE
int hid_snap_i2c_trace_allowed(const struct hid_i2c_snapshot *snap)
{
    return snap && snap->keyboard_free;
}
#endif

void hid_snap_i2c_transfer(int index, const u8 *report, unsigned length, int status)
{
    struct hid_i2c_snapshot *snap;
    unsigned id, expected, offset = RDCH_SN_XFER_DELIVERED;
    u32 f = irq_save();
    snap = index >= 0 && (unsigned)index < hid_evidence.count ? hid_i2c_snapshots[index] : NULL;
    if (!snap || !snap->valid_layout) {
        irq_restore(f);
        return;
    }
    if (status) {
        if (snap->keyboard_free) {
            hid_snap_increment(snap->transfer, RDCH_SN_XFER_FAILURES);
            rdch_put32(snap->transfer + RDCH_SN_XFER_STATUS, status);
        }
    } else {
        if (snap->keyboard_free) {
            hid_snap_increment(snap->transfer, RDCH_SN_XFER_COMPLETED);
            if (length > rdch_get32(snap->transfer + RDCH_SN_XFER_LONGEST))
                rdch_put32(snap->transfer + RDCH_SN_XFER_LONGEST, length);
        }
        id = snap->numbered && report && length ? report[0] : 0;
        expected = snap->lengths[id];
        offset = !length ? RDCH_SN_XFER_SHORT : !report ? RDCH_SN_XFER_LONG :
                 !expected ? RDCH_SN_XFER_UNKNOWN_ID : length < expected ? RDCH_SN_XFER_SHORT :
                 length > expected ? RDCH_SN_XFER_LONG : RDCH_SN_XFER_DELIVERED;
        if (snap->keyboard_free && offset != RDCH_SN_XFER_DELIVERED)
            hid_snap_increment(snap->transfer, offset);
    }
    irq_restore(f);
}

/* The touch host took a report of its screen (pen 0) or its pen (pen 1). A change of
   collection changes the binding, and the reports of the other one are cleared. */
void hid_snap_i2c_touch_collection(int index, int pen)
{
    struct hid_i2c_snapshot *snap;
    u32 f = irq_save();
    snap = index >= 0 && (unsigned)index < hid_evidence.count ? hid_i2c_snapshots[index] : NULL;
    if (snap && snap->pen_bound && !snap->fallback && snap->pen != (pen != 0)) {
        snap->pen = pen != 0;
        snap->count = snap->next = 0;
        ++snap->generation;
    }
    irq_restore(f);
}

void hid_snap_i2c_deliver(int index, const u8 *report, unsigned length, int calibrating)
{
    struct hid_i2c_snapshot *snap;
    unsigned id;
    u32 f = irq_save();
    snap = index >= 0 && (unsigned)index < hid_evidence.count ? hid_i2c_snapshots[index] : NULL;
    if (snap && snap->keyboard_free) {
        hid_snap_increment(snap->transfer, RDCH_SN_XFER_DELIVERED);
        id = snap->numbered && length ? report[0] : 0;
        if (calibrating) {
            snap->count = snap->next = 0;
            ++snap->generation;
        } else if (length &&
                   length == (snap->fallback ? snap->fallback_length :
                              snap->pen ? snap->pen_length : snap->capture_length) &&
                   id == (snap->fallback ? snap->fallback_id :
                          snap->pen ? snap->pen_id : snap->capture_id) &&
                   hid_log_head()->level == RDCH_LEVEL_DIAG) {
            rdch_sn_report_write(snap->reports + snap->next * HID_REPORT_RECORD,
                                 HID_REPORT_RECORD, report, length, 0);
            snap->next = (snap->next + 1) % RDCH_SN_REPORT_COUNT;
            if (snap->count < RDCH_SN_REPORT_COUNT) ++snap->count;
            ++snap->generation;
        }
    }
    irq_restore(f);
}

void hid_snapshot_options(u32 options)
{
    hid_snap_options = options;
}

void hid_snap_pairing(u32 version, u32 caps, u32 interface, u32 reason)
{
    u32 f = irq_save();
    hid_snap_platform[0] = interface;
    hid_snap_platform[1] = caps;
    hid_snap_platform[2] = version;
    hid_snap_platform[3] = reason;
    irq_restore(f);
}

void hid_snap_pairing_facts(u32 version, u32 caps)
{
    u32 f = irq_save();
    if (hid_snap_platform[RDCH_SN_PLAT_VERSION / 4] != version ||
        hid_snap_platform[RDCH_SN_PLAT_CAPS / 4] != caps)
        hid_snap_pairing(version, caps, 0, RDCH_REASON_PLATFORM_TOO_OLD);
    irq_restore(f);
}

void hid_snap_pairing_result(u32 reason)
{
    u32 f = irq_save();
    hid_snap_platform[RDCH_SN_PLAT_PAIRING / 4] = reason;
    irq_restore(f);
}

void hid_snap_controller(u32 owner, int claimed)
{
    unsigned i;
    u32 f = irq_save();
    for (i = 0; i < hid_snap_controller_count && hid_snap_controllers[i].owner != owner; ++i) ;
    if (claimed < 0) {
        if (i < hid_snap_controller_count)
            hid_snap_controllers[i] = hid_snap_controllers[--hid_snap_controller_count];
    } else if (i < RDCH_SN_INVENTORY_COUNT) {
        hid_snap_controllers[i].owner = owner;
        hid_snap_controllers[i].claimed = claimed;
        if (i == hid_snap_controller_count) ++hid_snap_controller_count;
    }
    irq_restore(f);
}

void hid_snap_controllers_clear(void)
{
    u32 f = irq_save();
    hid_snap_controller_count = 0;
    irq_restore(f);
}

static void hid_snap_shutdown(void)
{
    unsigned i;
    struct hid_i2c_snapshot *old[RDCH_EV_MAX], *refused;
    u32 f = irq_save();
    refused = hid_last_refused;
    hid_last_refused = NULL;
    memcpy(old, hid_i2c_snapshots, sizeof(old));
    memset(hid_i2c_snapshots, 0, sizeof(hid_i2c_snapshots));
    hid_snap_controller_count = hid_snap_row_count = 0;
    memset(hid_snap_platform, 0, sizeof(hid_snap_platform));
    irq_restore(f);

    hid_snap_release(refused);
    for (i = 0; i < RDCH_EV_MAX; ++i) hid_snap_release(old[i]);
}
