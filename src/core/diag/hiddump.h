/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_HIDDUMP_H
#define RDCH_HIDDUMP_H
#include "rptout.h"

#define RDCH_HID_DEPTH 16
#define RDCH_HID_PUSH 8
#define RDCH_HID_IDS 64
#define RDCH_HID_FIELDS 512
#define RDCH_HID_APPS 64
#define RDCH_HID_USAGES 128

enum rdch_hid_fault {
    RDCH_HID_UNCLOSED, RDCH_HID_END, RDCH_HID_POP, RDCH_HID_TRUNCATED,
    RDCH_HID_BITS, RDCH_HID_ZERO_ID, RDCH_HID_MIXED, RDCH_HID_OUTSIDE,
    RDCH_HID_DEPTH_LIMIT, RDCH_HID_PUSH_LIMIT, RDCH_HID_ID_LIMIT,
    RDCH_HID_FIELD_LIMIT, RDCH_HID_LOCAL, RDCH_HID_APP_LIMIT, RDCH_HID_ID_WIDTH,
    RDCH_HID_ITEM, RDCH_HID_FAULTS
};

struct rdch_hid_report {
    rdch_u16 bits;
    rdch_u8 id, too_long, feature_unsafe;
};

struct rdch_hid_application {
    rdch_u32 usage;
    rdch_u16 fingers, finger_inputs, finger_id, maximum_bit;
    rdch_u8 input_seen[32], in_range[32];
    rdch_u8 device_mode, contact_max, maximum_id, maximum_size;
};

struct hid_global {
    rdch_u32 page, logical_min, logical_max, physical_min, physical_max;
    rdch_u32 unit, unit_exp, size, count;
    unsigned id;
};

struct hid_usage {
    rdch_u32 low, high;
    unsigned set;
};

struct hid_local {
    struct hid_usage usage[RDCH_HID_USAGES];
    unsigned count, set, pending;
    int open, sensitive, invalid;
};

struct hid_collection {
    rdch_u32 usage;
    unsigned kind, app, finger_id;
    int sensitive;
};

struct hid_walk {
    struct hid_global global, pushed[RDCH_HID_PUSH];
    struct hid_local local;
    struct hid_collection path[RDCH_HID_DEPTH];
    unsigned depth, push, fields, epoch, last_epoch;
    unsigned selected_type, selected_id, selected_bits, idless_offset;
    int stopped, replay, selected_overflow, lengths_unknown;
    rdch_u8 *binding;
};

/* A caller can keep this workspace in a far allocation in the large model. */
struct rdch_hid {
    struct hid_walk walk;
    struct rdch_hid_report report[3][RDCH_HID_IDS];
    rdch_u16 input_bytes[256];
    rdch_u8 input_policy[256], input_app[256], input_seen[256], input_valid[256];
    struct rdch_hid_application app[RDCH_HID_APPS];
    unsigned apps, roots, root_bytes;
    rdch_u32 root_usage[RDCH_HID_APPS];
    int invalid_roots, invalid_main;
    unsigned reports[3], fault_at[RDCH_HID_FAULTS], fault_id;
    unsigned contacts, physical_styli, vendor_count, contact_max_id;
    rdch_u32 vendors[RDCH_HID_FIELDS];
    int original_valid, keyboard, unsupported, ids_used, digitizer, contact_max, device_mode, in_range, pen;
};

void rdch_hid_dump(struct rdch_out *, struct rdch_hid *, const rdch_u8 *, unsigned);
const struct rdch_hid_application *rdch_hid_application(const struct rdch_hid *,
    const rdch_u8 *binding);
int rdch_hid_feature_safe(const struct rdch_hid *, unsigned id, unsigned bytes);
unsigned rdch_hid_capture_length(struct rdch_hid *, const struct rdch_snapshot_block *,
    const struct rdch_snapshot_block *, rdch_u32 *id);
void rdch_hid_binding_fields(struct rdch_hid *, const rdch_u8 *, unsigned, rdch_u8 *);
#endif
