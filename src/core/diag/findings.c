/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "findings.h"

static void number(struct rdch_out *o, const char *text, rdch_u32 n)
{
    rdch_out_text(o, text);
    rdch_out_number(o, n);
}

static void id_text(struct rdch_out *o, unsigned id)
{
    rdch_out_hex(o, id, 2);
    rdch_out_text(o, "h");
}

static void fault_line(struct rdch_out *o, const struct rdch_hid *h, unsigned kind,
                       const char *text)
{
    if (h->fault_at[kind] == UINT_MAX) return;
    number(o, text, h->fault_at[kind]);
    rdch_out_text(o, ".\r\n");
}

static void parse_faults(struct rdch_out *o, const struct rdch_hid *h)
{
    fault_line(o, h, RDCH_HID_UNCLOSED, "Collections not closed: ");
    fault_line(o, h, RDCH_HID_END, "End Collection without Collection at offset ");
    fault_line(o, h, RDCH_HID_POP, "Pop without Push at offset ");
    fault_line(o, h, RDCH_HID_TRUNCATED, "An item runs past the end at offset ");
    if (h->fault_at[RDCH_HID_BITS] != UINT_MAX) {
        rdch_out_text(o, "Report ");
        id_text(o, h->fault_id);
        rdch_out_text(o, " is longer than 65535 bits.\r\n");
    }
    fault_line(o, h, RDCH_HID_ITEM, "Invalid short item at offset ");
    fault_line(o, h, RDCH_HID_ID_WIDTH, "Invalid Report ID size at offset ");
    fault_line(o, h, RDCH_HID_ZERO_ID, "Report ID 0 at offset ");
    if (h->fault_at[RDCH_HID_MIXED] != UINT_MAX)
        rdch_out_text(o, "Reports with and without a Report ID.\r\n");
    fault_line(o, h, RDCH_HID_OUTSIDE, "A main item outside any application collection at offset ");
    fault_line(o, h, RDCH_HID_DEPTH_LIMIT, "Collection depth limit at offset ");
    fault_line(o, h, RDCH_HID_PUSH_LIMIT, "Push depth limit at offset ");
    fault_line(o, h, RDCH_HID_ID_LIMIT, "Report ID limit at offset ");
    fault_line(o, h, RDCH_HID_FIELD_LIMIT, "Field limit at offset ");
    fault_line(o, h, RDCH_HID_LOCAL, "Invalid or excessive local usages at offset ");
    fault_line(o, h, RDCH_HID_APP_LIMIT, "Application limit at offset ");
}

static rdch_u32 contact_count(const struct rdch_hid_application *app, rdch_u32 id,
                              const struct rdch_snapshot_block *features)
{
    rdch_u32 off, value;
    unsigned bit, i, length;
    if (!app) return RDCH_UNKNOWN;
    if (app->maximum_size &&
        rdch_sn_block_read(features, RDCH_SN_FEATURES) == RDCH_READ_OK) {
        for (off = 0; off < features->length; off += RDCH_SN_FEAT_DATA + length) {
            const rdch_u8 *p = features->data + off;
            length = p[RDCH_SN_FEAT_LENGTH];
            if (rdch_get16(p + RDCH_SN_FEAT_USAGE) != 0x55 ||
                p[RDCH_SN_FEAT_ID] != app->maximum_id ||
                rdch_get32(p + RDCH_SN_FEAT_STATUS) ||
                (rdch_u32)app->maximum_bit + app->maximum_size > length * 8U) continue;
            p += RDCH_SN_FEAT_DATA;
            if (app->maximum_id && p[0] != app->maximum_id) continue;
            value = 0;
            for (i = 0; i < app->maximum_size; ++i) {
                bit = app->maximum_bit + i;
                if (p[bit / 8] & (1U << (bit % 8))) value |= 1UL << i;
            }
            return value;
        }
    }
    if (app->contact_max || !app->fingers || app->finger_inputs != app->fingers ||
        app->finger_id > 255 || (id != RDCH_UNKNOWN && app->finger_id != id))
        return RDCH_UNKNOWN;
    return app->fingers;
}

static int input_decoded(const struct rdch_hid *h,
                         const struct rdch_hid_application *app, rdch_u32 id)
{
    unsigned i;
    if (h->unsupported) return 0;
    for (i = 0; i < RDCH_HID_FAULTS; ++i)
        if (h->fault_at[i] != UINT_MAX) return 0;
    return id < 256 && h->input_bytes[id] &&
           (app->input_seen[id / 8] & (1U << (id % 8)));
}

static void report_id(struct rdch_out *o, unsigned id)
{
    if (!id) return;
    rdch_out_text(o, " ");
    id_text(o, id);
}

/* HID over I2C 1.0, section 5.1. */
void rdch_i2c_hid_findings(struct rdch_out *o, const struct rdch_snapshot_block *descriptor)
{
    if (rdch_sn_block_read(descriptor, RDCH_SN_HID_DESC) != RDCH_READ_OK) return;
    if (rdch_get16(descriptor->data) != RDCH_SN_HID_DESC_SIZE)
        rdch_out_text(o, "HID over I2C wHIDDescLength is not 30.\r\n");
    if (rdch_get16(descriptor->data + 2) != 0x0100)
        rdch_out_text(o, "HID over I2C bcdVersion is not 0100h.\r\n");
}

void rdch_snapshot_drop_notes(struct rdch_out *o, const struct rdch_snapshot *s)
{
    if (s->flags & RDCH_SN_F_DROPPED_25)
        rdch_out_text(o, "Dropped to fit the answer: the reports.\r\n");
    if (s->flags & RDCH_SN_F_DROPPED_13)
        rdch_out_text(o, "Dropped to fit the answer: the presented descriptor.\r\n");
}

static void short_length_text(struct rdch_out *o, rdch_u32 length, rdch_u32 expected)
{
    number(o, "The report descriptor is ", length);
    number(o, " bytes; ", expected);
    rdch_out_text(o, " were declared.\r\n");
}

void rdch_findings_short(struct rdch_out *o, rdch_u32 length, rdch_u32 expected)
{
    rdch_out_text(o, "Findings\r\n");
    short_length_text(o, length, expected);
}

void rdch_findings(struct rdch_out *o, const struct rdch_hid *h, unsigned length,
                   rdch_u32 declared, rdch_u32 flags, const struct rdch_usb_input *usb,
                   const struct rdch_snapshot_block *binding,
                   const struct rdch_snapshot_block *features)
{
    unsigned i, n, in_packet = usb ? usb->packet : 0;
    rdch_u32 read, served = RDCH_UNKNOWN, contacts, packets, id = RDCH_UNKNOWN;
    rdch_u32 ignored = RDCH_UNKNOWN, expected = declared;
    int decoded = 0, complete, ignored_any;
    const struct rdch_hid_application *app;
    const rdch_u8 *b = 0;
    rdch_out_text(o, "Findings\r\n");
    if (usb && usb->report_length) {
        expected = usb->report_length;
        if (declared && expected != declared) {
            number(o, "The HID descriptor declares ", expected);
            number(o, " bytes; the report descriptor block declares ", declared);
            rdch_out_text(o, ".\r\n");
        }
    }
    if (length < expected || length < declared) {
        if (length >= expected) expected = declared;
        short_length_text(o, length, expected);
    }
    if (flags & RDCH_SN_DESC_FAILED)
        rdch_out_text(o, "The report descriptor read failed.\r\n");
    if (flags & RDCH_SN_DESC_CUT) {
        rdch_out_text(o, RDCH_OUT_CUT_NOTE "After the cut, not judged.\r\n");
    }
    complete = length >= expected && length >= declared &&
               !(flags & (RDCH_SN_DESC_CUT | RDCH_SN_DESC_FAILED));
    if (rdch_sn_block_read(binding, RDCH_SN_BINDING) == RDCH_READ_OK)
        b = binding->data;
    app = rdch_hid_application(h, b);
    if (usb && usb->setting_unknown)
        rdch_out_text(o, "Not judged: the active setting is not known.\r\n");
    if (b) id = rdch_get32(b + RDCH_SN_BIND_ID);
    for (i = 0; i < 256; ++i) {
        if (!complete || !h->input_valid[i]) {
            if (h->input_seen[i] || id == i) {
                rdch_out_text(o, "Not judged: the length of input report ");
                id_text(o, i);
                rdch_out_text(o, " is not known.\r\n");
            }
            continue;
        }
        n = h->input_bytes[i];
        if (!n || !in_packet || n <= in_packet) continue;
        packets = ((rdch_u32)n + in_packet - 1) / in_packet;
        rdch_out_text(o, "Input report");
        report_id(o, i);
        number(o, " is ", n);
        number(o, " bytes; the interrupt IN endpoint carries ", in_packet);
        number(o, ": one report takes ", packets);
        rdch_out_text(o, " transfers.\r\n");
    }
    if (flags & RDCH_SN_DESC_CUT) return;
    contacts = RDCH_UNKNOWN;
    if (b) {
        id = rdch_get32(b + RDCH_SN_BIND_ID);
        read = rdch_get32(b + RDCH_SN_BIND_READ);
        n = complete && id < 256 && h->input_valid[id] ? h->input_bytes[id] : 0;
        if (n && read < n) {
            number(o, "The driver reads ", read);
            rdch_out_text(o, " bytes; input report");
            report_id(o, (unsigned)id);
            number(o, " is ", n);
            rdch_out_text(o, " bytes.\r\n");
        } else if (n && in_packet && read != RDCH_UNKNOWN && read % in_packet == 0) {
            number(o, "The driver reads ", read);
            packets = read / in_packet;
            number(o, " bytes (", packets);
            rdch_out_text(o, packets == 1 ? " packet) for input report" :
                                            " packets) for input report");
            report_id(o, (unsigned)id);
            number(o, " of ", n);
            rdch_out_text(o, " bytes.\r\n");
        }
        contacts = rdch_get32(b + RDCH_SN_BIND_CONTACTS);
        served = rdch_get32(b + RDCH_SN_BIND_SERVED);
        ignored = rdch_get32(b + RDCH_SN_BIND_IGNORED);
    }
    parse_faults(o, h);
    if (app && complete) {
        if (!b) {
            for (i = 0; i < 256; ++i) {
                if (!(app->input_seen[i / 8] & (1U << (i % 8)))) continue;
                if (id != RDCH_UNKNOWN) {
                    id = RDCH_UNKNOWN;
                    break;
                }
                id = i;
            }
        }
        decoded = input_decoded(h, app, id);
    }
    if (contacts == RDCH_UNKNOWN && decoded) contacts = contact_count(app, id, features);
    if (contacts != RDCH_UNKNOWN && served < contacts) {
        rdch_out_number(o, contacts);
        number(o, " contacts declared; the driver serves ", served);
        rdch_out_text(o, ".\r\n");
    } else if (!b && contacts && contacts != RDCH_UNKNOWN) {
        rdch_out_number(o, contacts);
        rdch_out_text(o, contacts == 1 ? " contact declared.\r\n" : " contacts declared.\r\n");
    }
    if (decoded && (app->usage >> 16) == 13) {
        if (!app->contact_max) rdch_out_text(o, "No Contact Count Maximum feature.\r\n");
        if (!app->device_mode) rdch_out_text(o, "No Device Mode feature.\r\n");
        if (!(app->in_range[id / 8] & (1U << (id % 8)))) rdch_out_text(o, "No In Range usage.\r\n");
    }
    if (h->pen) rdch_out_text(o, "A pen collection.\r\n");
    ignored_any = ignored != RDCH_UNKNOWN && ignored != 0;
    if (h->vendor_count) {
        rdch_out_text(o, "Vendor collections: ");
        for (i = 0; i < h->vendor_count; ++i) {
            if (i) rdch_out_text(o, ", ");
            rdch_out_hex(o, h->vendors[i] >> 16, 4);
            rdch_out_text(o, ":");
            rdch_out_hex(o, h->vendors[i] & 0xffffUL, 4);
        }
        rdch_out_text(o, ".");
        if (ignored_any) rdch_out_text(o, " ");
    }
    if (ignored_any) {
        number(o, "The driver ignored ", ignored);
        rdch_out_text(o, " collections.");
    }
    if (h->vendor_count || ignored_any) rdch_out_text(o, "\r\n");
}
