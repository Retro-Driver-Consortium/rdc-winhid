/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "usbdump.h"

static void hex(struct rdch_out *o, const char *label, unsigned n, unsigned width)
{
    rdch_out_text(o, label);
    rdch_out_hex(o, n, width);
    rdch_out_text(o, "h");
}

static void number(struct rdch_out *o, const char *label, unsigned n)
{
    rdch_out_text(o, label);
    rdch_out_number(o, n);
}

static void device(struct rdch_out *o, const rdch_u8 *p)
{
    hex(o, "USB device, bcdUSB ", rdch_get16(p + 2), 4);
    hex(o, ", class ", p[4], 2);
    hex(o, ", subclass ", p[5], 2);
    hex(o, ", protocol ", p[6], 2);
    number(o, ", EP0 max packet ", p[7]);
    rdch_out_text(o, "\r\n");
    hex(o, "  VID ", rdch_get16(p + 8), 4);
    hex(o, ", PID ", rdch_get16(p + 10), 4);
    hex(o, ", bcdDevice ", rdch_get16(p + 12), 4);
    number(o, ", manufacturer index ", p[14]);
    number(o, ", product index ", p[15]);
    number(o, ", serial index ", p[16]);
    number(o, ", configurations ", p[17]);
    rdch_out_text(o, "\r\n");
}

static void config_finding(struct rdch_out *o, int *valid, const char *message)
{
    *valid = 0;
    rdch_out_text(o, message);
    rdch_out_text(o, "\r\n");
}

static int config_findings(struct rdch_out *o, const rdch_u8 *cfg,
                           unsigned complete, unsigned length, unsigned flags, int unique)
{
    rdch_u8 interfaces[32] = {0}, addresses[32] = {0};
    unsigned off, previous, i, bit, count = 0, endpoints = 0;
    unsigned declared = rdch_get16(cfg + 2);
    const rdch_u8 *setting = 0;
    int valid = 1;
    for (off = 9; off < complete; off += cfg[off]) {
        const rdch_u8 *p = cfg + off;
        switch (p[1]) {
        case 4:
            if (setting && endpoints != setting[4])
                config_finding(o, &valid, "USB endpoint count does not match bNumEndpoints.");
            setting = p;
            endpoints = 0;
            for (i = 0; i < sizeof addresses; ++i) addresses[i] = 0;
            bit = 1U << (p[2] % 8);
            if (!(interfaces[p[2] / 8] & bit)) {
                interfaces[p[2] / 8] |= (rdch_u8)bit;
                ++count;
            } else if (!unique) {
                for (previous = 9; previous < off; previous += cfg[previous])
                    if (cfg[previous + 1] == 4 && cfg[previous + 2] == p[2] &&
                        cfg[previous + 3] == p[3]) {
                        config_finding(o, &valid, "Duplicate USB interface and alternate setting.");
                        break;
                    }
            }
            break;
        case 5:
            if (!setting) {
                config_finding(o, &valid, "USB endpoint appears before an interface.");
                break;
            }
            ++endpoints;
            bit = 1U << (p[2] % 8);
            if (addresses[p[2] / 8] & bit)
                config_finding(o, &valid, "Duplicate USB endpoint address in one interface setting.");
            addresses[p[2] / 8] |= (rdch_u8)bit;
            break;
        case 0x0b:
            if (!p[3])
                config_finding(o, &valid, "USB interface association declares no interfaces.");
            break;
        case 0x21:
            if (setting && setting[5] == 3 &&
                (p[0] < 9 || p[0] != 6U + 3U * p[5]))
                config_finding(o, &valid, "USB HID subordinate descriptor count does not match its length.");
            break;
        }
    }
    if (flags & RDCH_SN_CFG_CUT) {
        rdch_out_text(o, RDCH_OUT_CUT_NOTE);
        valid = 0;
    } else if (length < declared) {
        number(o, "The configuration is ", length);
        number(o, " bytes; wTotalLength declares ", declared);
        rdch_out_text(o, ".\r\n");
        valid = 0;
    } else {
        if (setting && endpoints != setting[4])
            config_finding(o, &valid, "USB endpoint count does not match bNumEndpoints.");
        if (count != cfg[4])
            config_finding(o, &valid, "USB interface count does not match bNumInterfaces.");
    }
    return valid;
}

/* USB 2.0, section 9.6; HID 1.11, section 6.2.1. */
static int usb_dump(struct rdch_out *o, struct rdch_usb *u, const rdch_u8 *dev,
                  unsigned dev_length, const rdch_u8 *cfg, unsigned length,
                  unsigned flags, int verified)
{
    unsigned i, off = 0, n, type, packet, complete = 0;
    int hid = 0;
    u->config = cfg;
    u->length = 0;
    if (dev_length && !rdch_usb_device_valid(dev, dev_length)) return 0;
    if (verified) complete = length;
    else if (length) {
        if (length < 9) return 0;
        if (!rdch_usb_config_valid(cfg, length, rdch_get16(cfg + 2), flags, &complete)) return 0;
    }
    if (dev_length) {
        device(o, dev);
        rdch_out_dump(o, dev, dev_length, 0);
    }
    while (off < complete) {
        const rdch_u8 *p = cfg + off;
        n = p[0];
        type = p[1];
        if (!off) {
            number(o, "USB configuration ", p[5]);
            number(o, ", total length ", rdch_get16(p + 2));
            number(o, ", interfaces ", p[4]);
            number(o, ", string index ", p[6]);
            hex(o, ", attributes ", p[7], 2);
            number(o, ", bMaxPower ", p[8]);
        } else if (type == 4 && n >= 9) {
            hid = p[5] == 3;
            number(o, "Interface ", p[2]);
            number(o, ", alternate ", p[3]);
            number(o, ", endpoints ", p[4]);
            hex(o, ", class ", p[5], 2);
            hex(o, ", subclass ", p[6], 2);
            hex(o, ", protocol ", p[7], 2);
            number(o, ", string index ", p[8]);
        } else if (type == 0x21 && hid && n >= 9 && n == 6U + 3U * p[5]) {
            hex(o, "HID descriptor, bcdHID ", rdch_get16(p + 2), 4);
            number(o, ", country ", p[4]);
            number(o, ", descriptors ", p[5]);
            rdch_out_text(o, "\r\n");
            for (i = 0; i < p[5]; ++i) {
                hex(o, "  Descriptor type ", p[6 + 3 * i], 2);
                packet = rdch_get16(p + 7 + 3 * i);
                number(o, ", wDescriptorLength ", packet);
                if (i + 1 < p[5]) rdch_out_text(o, "\r\n");
            }
        } else if (type == 5 && n >= 7) {
            static const char *const types[] = {"Control", "Isochronous", "Bulk", "Interrupt"};
            unsigned transfer = p[3] & 3U;
            packet = rdch_get16(p + 4);
            hex(o, "Endpoint ", p[2], 2);
            rdch_out_text(o, ", ");
            rdch_out_text(o, types[transfer]);
            number(o, ", wMaxPacketSize ", packet);
            number(o, ", bInterval ", p[6]);
        } else {
            hex(o, "Descriptor type ", type, 2);
            number(o, ", length ", n);
        }
        rdch_out_text(o, "\r\n");
        off += n;
    }
    rdch_out_dump(o, cfg, length, 0);
    if (length && config_findings(o, cfg, complete, length, flags, verified)) u->length = complete;
    return 1;
}

int rdch_usb_dump(struct rdch_out *o, struct rdch_usb *u, const rdch_u8 *dev,
                  unsigned dev_length, const rdch_u8 *cfg, unsigned length, unsigned flags)
{
    return usb_dump(o, u, dev, dev_length, cfg, length, flags, 0);
}

void rdch_usb_dump_verified(struct rdch_out *o, struct rdch_usb *u, const rdch_u8 *dev,
                            const rdch_u8 *cfg, unsigned length)
{
    usb_dump(o, u, dev, 18, cfg, length, 0, 1);
}

static void candidate(unsigned value, unsigned *selected, int *seen, int *disagree)
{
    if (*seen && *selected != value) *disagree = 1;
    *selected = value;
    *seen = 1;
}

void rdch_usb_select(const struct rdch_usb *u, struct rdch_usb_input *input,
                     const struct rdch_snapshot_block *identity)
{
    unsigned interface = RDCH_SN_USB_UNKNOWN, alternate = RDCH_SN_USB_UNKNOWN;
    rdch_u8 hid_interfaces[32] = {0};
    unsigned endpoint = RDCH_SN_USB_UNKNOWN, config = 0;
    unsigned off, n, i, packet = 0, report = 0;
    int match = 0, packet_seen = 0, report_seen = 0, packet_diff = 0, report_diff = 0;
    int have_packet = 0, have_report = 0, bound = 0, hid = 0;
    input->packet = 0;
    input->report_length = 0;
    input->setting_unknown = 0;
    if (rdch_sn_block_read(identity, RDCH_SN_IDENTITY) == RDCH_READ_OK) {
        const rdch_u8 *p = identity->data;
        if (rdch_get32(p + RDCH_SN_ID_ROUTE) != RDCH_ROUTE_USB) return;
        p += RDCH_SN_ID_ROUTE_DATA;
        interface = p[RDCH_SN_ID_USB_INTERFACE];
        alternate = p[RDCH_SN_ID_USB_ALTERNATE];
        endpoint = p[RDCH_SN_ID_USB_ENDPOINT];
        config = p[RDCH_SN_ID_USB_CONFIG];
        bound = 1;
    }
    if (!u->length || (bound && config != u->config[5])) {
        input->setting_unknown = 1;
        return;
    }
    for (off = 9; off < u->length; off += u->config[off]) {
        const rdch_u8 *p = u->config + off;
        if (p[1] == 4 && p[5] == 3)
            hid_interfaces[p[2] / 8] |= (rdch_u8)(1U << (p[2] % 8));
    }
    for (off = 9; off <= u->length; off += n) {
        const rdch_u8 *p = u->config + off;
        if (off == u->length || p[1] == 4) {
            if (match && !have_packet) candidate(0, &packet, &packet_seen, &packet_diff);
            if (match && !have_report) candidate(0, &report, &report_seen, &report_diff);
            if (off == u->length) break;
            hid = p[5] == 3;
            match = (bound ? interface == p[2] :
                    (hid_interfaces[p[2] / 8] & (1U << (p[2] % 8))) != 0) &&
                    (alternate == RDCH_SN_USB_UNKNOWN || alternate == p[3]);
            have_packet = have_report = 0;
        }
        n = p[0];
        if (!match || !hid) continue;
        if (p[1] == 0x21) {
            for (i = 0; i < p[5]; ++i)
                if (p[6 + 3 * i] == 0x22) {
                    candidate(rdch_get16(p + 7 + 3 * i), &report, &report_seen, &report_diff);
                    have_report = 1;
                }
        } else if (p[1] == 5 && (p[2] & 0x80) && (p[3] & 3U) == 3 &&
                   (endpoint == RDCH_SN_USB_UNKNOWN || endpoint == p[2])) {
            candidate(rdch_get16(p + 4) & 0x7ffU, &packet, &packet_seen, &packet_diff);
            have_packet = 1;
        }
    }
    if (!packet_diff) input->packet = packet;
    if (!report_diff) input->report_length = report;
    input->setting_unknown = packet_diff || report_diff || !packet || !report;
}
