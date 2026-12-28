/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../hiddump.h"
#include "../usbdump.h"
#include "../findings.h"
#include "../snapexport.h"
#include "../sha256.h"
#include "p14s.h"
#include "cff3.h"

static struct rdch_hid hid;
static struct rdch_sn_export export_work;
static struct rdch_usb usb;
static struct rdch_usb_input input;
static const struct rdch_usb_input packet64 = {64,0,0};
static struct rdch_out out;
static char output[400000], previous[400000];
static unsigned used;

static void collect(void *context, const char *p, unsigned n)
{
    (void)context;
    assert(n < sizeof output - used);
    memcpy(output + used, p, n);
    used += n;
    output[used] = 0;
}

static void begin(rdch_u32 cap)
{
    used = 0;
    output[0] = 0;
    rdch_out_init(&out, collect, NULL, cap);
}

static void fixture(const rdch_u8 *p, unsigned n, int p14s)
{
    rdch_u8 device[] = {18,1,0,2,0,0,0,64,0,0,0,0,0,1,1,2,0,1};
    rdch_u8 config[] = {9,2,34,0,1,1,0,128,50,
        9,4,0,0,1,3,0,0,0,9,33,17,1,0,1,34,0,0,
        7,5,129,3,8,0,4};
    rdch_u8 binding[RDCH_SN_BINDING_SIZE] = {0};
    struct rdch_snapshot_block b = {RDCH_SN_BINDING, sizeof binding, 0};
    b.data = binding;
    device[8] = p14s ? 0xf3 : 0x30;
    device[9] = 4;
    device[10] = p14s ? 0x4a : 0x6a;
    device[11] = p14s ? 0x2d : 5;
    rdch_put16(config + 25, (rdch_u16)n);
    config[31] = (rdch_u8)(p14s ? 64 : 8);
    rdch_put32(binding + RDCH_SN_BIND_READ, p14s ? 128 : 8);
    rdch_put32(binding + RDCH_SN_BIND_PAGE, 13);
    rdch_put32(binding + RDCH_SN_BIND_USAGE, 4);
    rdch_put32(binding + RDCH_SN_BIND_CONTACTS, p14s ? 10 : 0);
    rdch_put32(binding + RDCH_SN_BIND_ID, p14s ? 1 : 0);
    rdch_put32(binding + RDCH_SN_BIND_SERVED, p14s ? 10 : 1);
    rdch_put32(binding + RDCH_SN_BIND_IGNORED, p14s ? 2 : 0);
    begin(sizeof output - 1);
    rdch_usb_dump(&out, &usb, device, sizeof device, config, sizeof config, 0);
    rdch_out_dump(&out, p, n, 0);
    rdch_hid_dump(&out, &hid, p, n);
    rdch_usb_select(&usb, &input, NULL);
    rdch_findings(&out, &hid, n, n, 0, &input, &b, NULL);
    assert(hid.input_bytes[p14s ? 1 : 0] == (p14s ? 116 : 7));
    assert(hid.ids_used == p14s && hid.contacts == (p14s ? 10 : 0));
    assert(hid.physical_styli == (p14s ? 0 : 1));
    assert(input.packet == (p14s ? 64 : 8));
    if (p14s) {
        assert(hid.contact_max && hid.contact_max_id == 10);
        assert(!hid.device_mode && !hid.in_range && !hid.pen);
        assert(strstr(output, "Vendor FF01") && strstr(output, "Vendor FF00"));
        assert(strstr(output, "Input report 01h is 116 bytes; the interrupt IN endpoint carries 64: one report takes 2 transfers."));
        assert(strstr(output, "The driver reads 128 bytes (2 packets) for input report 01h of 116 bytes."));
    } else {
        assert(!strstr(output, "one report takes"));
        assert(strstr(output, "8 bytes (1 packet) for input report of 7 bytes."));
    }
}

static void golden(const char *path, const rdch_u8 *p, unsigned n, int p14s,
                   int update)
{
    FILE *file;
    unsigned i, length;
    fixture(p, n, p14s);
    length = used;
    memcpy(previous, output, length);
    fixture(p, n, p14s);
    assert(used == length && !memcmp(previous, output, used));
    file = fopen(path, update ? "wb" : "rb");
    assert(file);
    if (update) {
        assert(fwrite(output, 1, used, file) == used);
    } else {
        assert(fread(previous, 1, sizeof previous, file) == used);
        assert(!memcmp(previous, output, used));
    }
    assert(!fclose(file));
    for (i = 0; i < n; ++i) {
        rdch_u8 prefix[sizeof p14s_descriptor];
        memcpy(prefix + sizeof prefix - i, p, i);
        rdch_hid_dump(NULL, &hid, prefix + sizeof prefix - i, i);
    }
}

static void privacy(void)
{
    static const rdch_u8 descriptor[] = {
        5,1,9,2,0xa1,1,0x75,8,0x95,1,
        0x85,1,9,0x30,0x81,2,
        0x85,2,5,7,9,4,0x81,2,
        0x85,3,5,12,9,1,0x81,2,
        0x85,4,5,1,9,0x81,0x81,2,
        0x85,5,9,0x30,0x81,2,
        0x85,6,9,0x30,0x81,2,
        0x85,7,9,0x30,0x81,2,
        0x85,8,0x1b,0x7f,0,1,0,0x2b,0x90,0,1,0,0x81,2,0xc0,
        5,1,9,6,0xa1,1,0x85,5,9,0x30,0x81,2,0xc0,
        5,1,9,7,0xa1,1,0x85,6,9,0x30,0x91,2,0xc0,
        5,12,9,1,0xa1,1,0x85,7,5,1,9,0x30,0x81,2,0xc0
    };
    rdch_u8 p[129] = {0}, record[132];
    rdch_u8 desc[RDCH_SN_DESC_DATA + sizeof descriptor] = {0};
    rdch_u8 bind[RDCH_SN_BINDING_SIZE] = {0};
    struct rdch_snapshot_block original = {12,sizeof desc,0}, b = {17,sizeof bind,0};
    rdch_u32 id;
    unsigned i;
    original.data = desc;
    b.data = bind;
    memcpy(desc + RDCH_SN_DESC_DATA, descriptor, sizeof descriptor);
    rdch_put32(desc, sizeof descriptor);
    rdch_put32(bind + RDCH_SN_BIND_PAGE, 1);
    rdch_put32(bind + RDCH_SN_BIND_USAGE, 2);
    for (i = 1; i <= 8; ++i) {
        rdch_put32(bind + RDCH_SN_BIND_ID, i);
        assert(rdch_hid_capture_length(&hid, &original, &b, &id) == (i == 1 ? 2 : 0));
    }
    assert(rdch_sn_report_write(record, sizeof record, p, sizeof p, 0) == 132);
    assert(rdch_get16(record + 2) == RDCH_SN_REPORT_CUT);
    begin(40);
    rdch_out_text(&out, "01234567890123456789012345678901234567890123456789");
    rdch_out_text(&out, "another line");
    assert(out.cut && strstr(output, "Cut at the size limit.\r\n"));
    assert(!strstr(strstr(output, "Cut at") + 1, "Cut at"));
    assert(used <= 40 && !strcmp(output + used - 24, "Cut at the size limit.\r\n"));
    memset(previous, 'x', 143);
    previous[143] = 0;
    begin(200);
    rdch_out_text(&out, previous);
    assert(!out.cut && strstr(output, "\r\n") == output + 120 && used == 145);
}

static void sha(const char *message, unsigned n, rdch_u32 copies, const char *hex)
{
    static const unsigned steps[] = {1,63,64,65};
    struct rdch_sha256 hash;
    rdch_u8 digest[32];
    char actual[65];
    unsigned i, j, k, chunk;
    rdch_u32 left;
    char piece[65];
    for (i = 0; i < sizeof steps / sizeof steps[0]; ++i) {
        rdch_sha256_init(&hash);
        left = copies * n;
        j = 0;
        while (left) {
            chunk = left < steps[i] ? (unsigned)left : steps[i];
            for (k = 0; k < chunk; ++k) {
                piece[k] = message[j++];
                if (j == n) j = 0;
            }
            rdch_sha256_update(&hash, (const rdch_u8 *)piece, chunk);
            left -= chunk;
        }
        rdch_sha256_final(&hash, digest);
        for (j = 0; j < 32; ++j) sprintf(actual + 2 * j, "%02x", digest[j]);
        assert(!strcmp(actual, hex));
    }
}

static void findings(void)
{
    rdch_u8 binding[RDCH_SN_BINDING_SIZE] = {0};
    struct rdch_snapshot_block b = {RDCH_SN_BINDING, sizeof binding, 0};
    b.data = binding;
    rdch_put32(binding + RDCH_SN_BIND_ID, 1);
    rdch_put32(binding + RDCH_SN_BIND_PAGE, 13);
    rdch_put32(binding + RDCH_SN_BIND_USAGE, 4);
    rdch_put32(binding + RDCH_SN_BIND_CONTACTS, 10);
    rdch_put32(binding + RDCH_SN_BIND_READ, 64);
    rdch_put32(binding + RDCH_SN_BIND_SERVED, 5);
    rdch_put32(binding + RDCH_SN_BIND_IGNORED, 2);
    rdch_hid_dump(NULL, &hid, p14s_descriptor, sizeof p14s_descriptor);
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof p14s_descriptor, 1000, 0, &packet64, &b, NULL);
    assert(strstr(output, "The report descriptor is 945 bytes; 1000 were declared."));
    assert(strstr(output, "Not judged: the length of input report 01h is not known."));
    assert(!strstr(output, "one report takes") && !strstr(output, "The driver reads"));
    assert(strstr(output, "10 contacts declared; the driver serves 5."));
    assert(!strstr(output, "No In Range usage."));
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof p14s_descriptor, sizeof p14s_descriptor,
                  0, &packet64, &b, NULL);
    assert(strstr(output, "the interrupt IN endpoint carries 64: one report takes 2 transfers."));
    assert(strstr(output, "The driver reads 64 bytes; input report 01h is 116 bytes."));
    assert(strstr(output, "No Device Mode feature.") && strstr(output, "No In Range usage."));
    assert(strstr(output, "Vendor collections: FF00:0001, FF01:0001. The driver ignored 2 collections."));
    begin(sizeof output - 1);
    rdch_hid_dump(NULL, &hid, p14s_descriptor, sizeof p14s_descriptor - 1);
    assert(hid.input_bytes[1] == 116 && hid.contacts == 10 && hid.vendor_count == 2);
    rdch_findings(&out, &hid, sizeof p14s_descriptor - 1, 1000, RDCH_SN_DESC_CUT, &packet64, &b, NULL);
    assert(strstr(output, "The report descriptor is 944 bytes; 1000 were declared.\r\n"
                          "Cut at the size limit.\r\nAfter the cut, not judged.\r\n"));
    assert(strstr(output, "Not judged: the length of input report 01h is not known.\r\n"));
    assert(!strstr(output, "one report takes") && !strstr(output, "The driver reads"));
}

static void robustness(void)
{
    static const rdch_u8 items[] = {
        5,1,9,2,0xa1,1,0xa4,5,9,0x19,1,0x29,3,0x75,1,0x95,3,0x81,2,
        0xb4,0x91,0,0xb1,0,0xc0,0x0c,
        0xfe,17,0xff,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16
    };
    static const rdch_u8 faults[] = {
        0xc0,0xb4,0x81,0,0x85,0,0x85,1,0x76,0xff,0xff,0x95,2,0x81,0,0xa1,1,0xfe,2,1
    };
    rdch_u8 limit[1600];
    unsigned n, i;
    begin(sizeof output - 1);
    rdch_hid_dump(&out, &hid, items, sizeof items);
    assert(hid.input_bytes[0] == 1 && !hid.report[1][0].bits && !hid.report[2][0].bits);
    assert(strstr(output, "Long item FFh, length 17"));
    assert(strstr(output, "Button 1 ..") && strstr(output, "Button 3"));
    assert(strstr(output, "Reserved item"));
    assert(hid.fault_at[RDCH_HID_ITEM] == 25);
    for (i = 0; i < RDCH_HID_FAULTS; ++i)
        if (i != RDCH_HID_ITEM) assert(hid.fault_at[i] == UINT_MAX);
    begin(sizeof output - 1);
    rdch_hid_dump(&out, &hid, faults, sizeof faults);
    for (i = RDCH_HID_UNCLOSED; i <= RDCH_HID_OUTSIDE; ++i)
        assert(hid.fault_at[i] != UINT_MAX);
    rdch_findings(&out, &hid, sizeof faults, 100, RDCH_SN_DESC_CUT, NULL, NULL, NULL);
    assert(strstr(output, "Cut at the size limit."));
    assert(strstr(output, "After the cut, not judged.") && !strstr(output, "Pop without Push"));
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof faults, sizeof faults, 0, NULL, NULL, NULL);
    assert(strstr(output, "Pop without Push") && strstr(output, "An item runs past the end"));
    n = 0;
    for (i = 0; i < RDCH_HID_DEPTH + 1; ++i) {
        limit[n++] = 0xa1; limit[n++] = 1;
    }
    for (i = 0; i < RDCH_HID_DEPTH + 1; ++i) limit[n++] = 0xc0;
    begin(sizeof output - 1);
    rdch_hid_dump(&out, &hid, limit, n);
    assert(hid.fault_at[RDCH_HID_DEPTH_LIMIT] == 2 * RDCH_HID_DEPTH);
    assert(strstr(output, "[16]") && strstr(output, "End Collection"));
    for (i = 0; i < RDCH_HID_PUSH + 1; ++i) limit[i] = 0xa4;
    rdch_hid_dump(NULL, &hid, limit, i);
    assert(hid.fault_at[RDCH_HID_PUSH_LIMIT] == RDCH_HID_PUSH);
    n = 0;
    limit[n++] = 0xa1; limit[n++] = 1;
    for (i = 1; i <= RDCH_HID_IDS + 1; ++i) {
        limit[n++] = 0x85; limit[n++] = (rdch_u8)i;
        limit[n++] = 0x81; limit[n++] = 0;
    }
    limit[n++] = 0xc0;
    rdch_hid_dump(NULL, &hid, limit, n);
    assert(hid.reports[0] == RDCH_HID_IDS && hid.fault_at[RDCH_HID_ID_LIMIT] != UINT_MAX);
    n = 2;
    for (i = 0; i <= RDCH_HID_FIELDS; ++i) {
        limit[n++] = 0x81; limit[n++] = 0;
    }
    limit[n++] = 0xc0;
    rdch_hid_dump(NULL, &hid, limit, n);
    assert(hid.fault_at[RDCH_HID_FIELD_LIMIT] == 2 + 2 * RDCH_HID_FIELDS);
}

static unsigned char payload[16][160];
static rdch_u8 src[RDCH_SN_MAX], dst[RDCH_SN_MAX], padding[RDCH_SN_MAX];


static int has_bytes(const rdch_u8 *p, unsigned n, const char *canary)
{
    unsigned i, k = (unsigned)strlen(canary);
    for (i = 0; i + k <= n; ++i)
        if (!memcmp(p + i, canary, k)) return 1;
    return 0;
}

static unsigned exported(struct rdch_snapshot_block *b, unsigned count)
{
    struct rdch_snapshot s = {0,0,RDCH_FN_USB_TOUCH,0,2};
    rdch_u32 n = rdch_snapshot_write(src, sizeof src, &s, b, count);
    return (unsigned)rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n);
}

static void export_reports(void)
{
    static const rdch_u8 descriptor[] = {
        5,1,9,2,0xa1,1,0x85,1,0x75,8,0x95,4,9,0x30,0x81,2,0xc0,
        5,1,9,6,0xa1,1,0x85,1,9,0x30,0x81,2,0xc0,
        5,13,9,4,0xa1,1,0x85,2,9,0x42,0x81,2,0xc0
    };
    static rdch_u8 prefix[RDCH_SN_DESC_DATA + RDCH_SN_REPORT_DESC_MAX];
    rdch_u8 desc[RDCH_SN_DESC_DATA + sizeof descriptor] = {0};
    rdch_u8 bind[RDCH_SN_BINDING_SIZE] = {0};
    rdch_u8 report[] = {5,0,0,0,1,'K','E','Y','S'};
    rdch_u8 xfer[RDCH_SN_TRANSFER_SIZE] = "Typing count";
    struct rdch_snapshot_block b[] = {
        {12,sizeof desc,0},{17,sizeof bind,0},{25,sizeof report,0},{18,sizeof xfer,0}
    };
    unsigned n, i, dropped;
    struct rdch_snapshot s = {0,0,RDCH_FN_USB_TOUCH,0,2};
    struct rdch_snapshot_block producer[4];
    rdch_u32 id;
    b[0].data = desc;
    b[1].data = bind;
    b[2].data = report;
    b[3].data = xfer;
    memcpy(desc + RDCH_SN_DESC_DATA, descriptor, sizeof descriptor);
    rdch_put32(desc, sizeof descriptor);
    rdch_put32(bind + RDCH_SN_BIND_PAGE, 1);
    rdch_put32(bind + RDCH_SN_BIND_USAGE, 2);
    rdch_put32(bind + RDCH_SN_BIND_ID, 1);
    rdch_put32(bind + RDCH_SN_BIND_FLAGS, RDCH_SN_BIND_KEYBOARD);
    n = exported(b, 4);
    assert(n && !has_bytes(dst, n, "KEYS") && !has_bytes(dst, n, "Typing count"));
    memcpy(producer, b, sizeof b);
    assert(rdch_sn_prepare(&s, producer, 4, &dropped, &hid) == 2 && !dropped);
    s.level = 1;
    rdch_put32(src + 28, s.level);
    n = (unsigned)rdch_sn_reserialize(&export_work, dst, sizeof dst, src, rdch_get32(src + 8));
    assert(n && !has_bytes(dst, n, "Typing count"));
    memcpy(prefix + RDCH_SN_DESC_DATA, descriptor, 17);
    prefix[RDCH_SN_DESC_DATA + 17] = 6;
    prefix[RDCH_SN_DESC_DATA + 18] = 1;
    for (i = RDCH_SN_DESC_DATA + 20; i < sizeof prefix; i += 2) {
        prefix[i] = 5;
        prefix[i + 1] = 1;
    }
    b[0].data = prefix;
    b[0].length = sizeof prefix;
    rdch_put32(prefix, RDCH_SN_REPORT_DESC_MAX + sizeof descriptor - 17);
    rdch_put32(prefix + RDCH_SN_DESC_FLAGS, RDCH_SN_DESC_CUT);
    assert(rdch_sn_block_read(&b[0], RDCH_SN_REPORT_DESC) == RDCH_READ_OK);
    assert(!rdch_hid_capture_length(&hid, &b[0], &b[1], &id));
    n = exported(b, 3);
    assert(n && !has_bytes(dst, n, "KEYS"));
    rdch_put32(prefix, RDCH_SN_REPORT_DESC_MAX);
    rdch_put32(prefix + RDCH_SN_DESC_FLAGS, 0);
    assert(rdch_hid_capture_length(&hid, &b[0], &b[1], &id) == 5);
    b[0].data = desc;
    b[0].length = sizeof desc;
    report[4] = 2;
    rdch_put32(bind + RDCH_SN_BIND_ID, 2);
    n = exported(b, 3);
    assert(n && !has_bytes(dst, n, "KEYS"));
    rdch_put32(bind + RDCH_SN_BIND_PAGE, 13);
    rdch_put32(bind + RDCH_SN_BIND_USAGE, 4);
    n = exported(b, 3);
    assert(n && has_bytes(dst, n, "KEYS"));
    rdch_put32(desc + RDCH_SN_DESC_STATUS, 1);
    n = exported(b, 3);
    assert(n && !has_bytes(dst, n, "KEYS"));
    rdch_put32(desc + RDCH_SN_DESC_STATUS, 0);
    report[0] = 4;
    --b[2].length;
    n = exported(b, 3);
    assert(n == RDCH_SN_SIZE + 2 * RDCH_SN_BLOCK_SIZE + sizeof desc + sizeof bind);
}

static void feature_gate(void)
{
    static const rdch_u8 prefix[] = {0x05,0x0D,0x09,5,0xA1,1,0x85,3,0x75,8,0x95,1};
    static const rdch_u8 vendor[] = {0x06,0,0xFF,0x09,1,0xB1,2};
    struct rdch_hid hid;
    rdch_u8 desc[32];
    unsigned n = sizeof prefix;

    memcpy(desc, prefix, n);
    desc[n] = 0xB1; desc[n + 1] = 1; desc[n + 2] = 0xC0; /* Constant padding. */
    rdch_hid_dump(NULL, &hid, desc, n + 3);
    assert(rdch_hid_feature_safe(&hid, 3, 2));

    desc[n++] = 0x09; desc[n++] = 0x55; /* Contact Count Maximum. */
    desc[n] = 0xB1; desc[n + 1] = 2; desc[n + 2] = 0xC0;
    rdch_hid_dump(NULL, &hid, desc, n + 3);
    assert(rdch_hid_feature_safe(&hid, 3, 2));
    assert(!rdch_hid_feature_safe(&hid, 3, 1));
    assert(!rdch_hid_feature_safe(&hid, 3, 3));

    desc[n + 3] = 0x75; /* Truncated global item after the complete feature. */
    rdch_hid_dump(NULL, &hid, desc, n + 4);
    assert(!rdch_hid_feature_safe(&hid, 3, 2));

    desc[n + 3] = 0xFE; desc[n + 4] = 0; desc[n + 5] = 1; /* Long item. */
    rdch_hid_dump(NULL, &hid, desc, n + 6);
    assert(hid.unsupported && !rdch_hid_feature_safe(&hid, 3, 2));

    desc[n] = 0xB2; desc[n + 1] = 2; desc[n + 2] = 1; desc[n + 3] = 0xC0;
    rdch_hid_dump(NULL, &hid, desc, n + 4);
    assert(!rdch_hid_feature_safe(&hid, 3, 2)); /* Buffered Bytes. */

    desc[n] = 0xB1;
    memcpy(desc + n + 2, vendor, sizeof vendor);
    desc[n + 2 + sizeof vendor] = 0xC0;
    rdch_hid_dump(NULL, &hid, desc, n + 3 + sizeof vendor);
    assert(!rdch_hid_feature_safe(&hid, 3, 3));
}

static void export_features(void)
{
    rdch_u8 feat[] = {1,6,0,255,0x55,0,0,0,0,0,0,0,'V','E','N','D','O','R'};
    struct rdch_snapshot_block b = {16,sizeof feat,0};
    b.data = feat;
    assert(exported(&b, 1) == RDCH_SN_SIZE);
    feat[2] = 13;
    feat[3] = 0;
    assert(has_bytes(dst, exported(&b, 1), "VENDOR"));
    feat[6] = 1;
    assert(exported(&b, 1) == RDCH_SN_SIZE);
}

static void descriptor_validation(void)
{
    rdch_u8 dev[18] = {18,1,0,2,0,0,0,64,0,0,0,0,0,1,0,0,0,1};
    rdch_u8 cfg[] = {9,0,0,0,0,0,0,0,9,2,9,0,0,1,0,128,0};
    rdch_u8 desc[13] = {1};
    rdch_u8 refused[RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE + sizeof dev] = {0};
    struct rdch_snapshot_block b = {14,sizeof dev,0};
    b.data = dev;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_OK);
    dev[0] = 17;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
    rdch_put32(refused + RDCH_SN_REF_BLOCKS, b.type);
    rdch_put32(refused + RDCH_SN_REF_BLOCKS + 4, sizeof dev);
    memcpy(refused + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE, dev, sizeof dev);
    b.type = 23; b.data = refused; b.length = sizeof refused;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
    b.type = 15; b.data = cfg; b.length = sizeof cfg;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_OK);
    cfg[9] = 3;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
    cfg[9] = 2; cfg[0] = 8; cfg[10] = 8;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
    b.type = 12; b.data = desc; b.length = sizeof desc;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_OK);
    desc[0] = 2;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_OK);
    desc[4] = 1;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
    b.type = 13; desc[0] = 0; desc[4] = 0;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
}

static void report_records(void)
{
    rdch_u8 record[5] = {0};
    struct rdch_snapshot_block b = {25,4,0};
    b.data = record;
    assert(!rdch_sn_report_write(record, sizeof record, record + 4, 0, 0));
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
    assert(!rdch_sn_report_write(record, sizeof record, record + 4, 1, 2));
    record[0] = 1; record[2] = 2; b.length = 5;
    assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
}

static void usage_fields(void)
{
    static const rdch_u8 desc[] = {
        5,1,9,2,0xa1,1,0x15,0xff,0x25,1,0x75,8,0x95,2,
        9,0x30,9,0x31,0x81,2,
        0x19,0x30,0x29,0x31,0x19,0x32,0x29,0x33,0x81,0,
        0xa9,1,9,0x30,9,0x31,0xa9,0,0xa9,1,9,0x32,0xa9,0,0x81,2,0xc0
    };
    begin(sizeof output - 1);
    rdch_hid_dump(&out, &hid, desc, sizeof desc);
    assert(strstr(output, "Bit 0, size 8, count 2, usage 01h Generic Desktop:30h X, 01h Generic Desktop:31h Y"));
    assert(strstr(output, "32h Z .. "));
    assert(strstr(output, "33h Rx"));
    assert(strstr(output, "{01h Generic Desktop:30h X, 01h Generic Desktop:31h Y} / {01h Generic Desktop:32h Z}"));
    assert(strstr(output, "Logical -1..1, physical -1..1"));
}


static void delimiter_facts(void)
{
    static const rdch_u8 descriptor[] = {
        5,13,9,4,0xa1,1,0x85,1,0x75,8,0x95,1,9,0x42,0x81,2,
        0x85,3,0x95,2,0xa9,1,9,0x52,9,0x54,0xa9,0,0xa9,1,9,0x54,9,0x55,0xa9,0,0xb1,2,0xc0
    };
    static const rdch_u8 keyboard[] = {
        5,1,9,2,0xa1,1,0x75,8,0x95,1,0xa9,1,9,0x30,0xa9,0,
        0xa9,1,9,0x31,0x0b,4,0,7,0,0xa9,0,0x81,2,0xc0
    };
    rdch_u8 wire[RDCH_SN_DESC_DATA + sizeof keyboard] = {0};
    rdch_u8 binding[RDCH_SN_BINDING_SIZE] = {0};
    rdch_u8 feature[] = {3,3,13,0,0x55,0,0,0,0,0,0,0,3,4,10};
    struct rdch_snapshot_block b = {17,sizeof binding,0}, f = {16,sizeof feature,0};
    struct rdch_snapshot_block d = {12,sizeof wire,0};
    rdch_u32 id;
    b.data = binding;
    f.data = feature;
    d.data = wire;
    rdch_hid_dump(NULL, &hid, descriptor, sizeof descriptor);
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof descriptor, sizeof descriptor, 0, NULL, NULL, &f);
    assert(strstr(output, "10 contacts declared.") && !strstr(output, "No Device Mode"));
    rdch_put32(wire, sizeof keyboard);
    memcpy(wire + RDCH_SN_DESC_DATA, keyboard, sizeof keyboard);
    rdch_put32(binding + RDCH_SN_BIND_PAGE, 1);
    rdch_put32(binding + RDCH_SN_BIND_USAGE, 2);
    assert(!rdch_hid_capture_length(&hid, &d, &b, &id));
    wire[RDCH_SN_DESC_DATA + 23] = 0x0c;
    assert(!rdch_hid_capture_length(&hid, &d, &b, &id));
    wire[RDCH_SN_DESC_DATA + 23] = 1;
    wire[RDCH_SN_DESC_DATA + 21] = 0x32;
    assert(rdch_hid_capture_length(&hid, &d, &b, &id) == 1);
}

static void usb_alternates(void)
{
    static const rdch_u8 cfg[] = {
        9,2,66,0,1,1,0,128,50,
        9,4,0,0,2,3,0,0,0,9,33,17,1,0,1,34,16,0,
        7,5,129,3,8,0,4,7,5,130,3,16,0,4,
        9,4,0,1,1,3,0,0,0,9,33,17,1,0,1,34,64,0,
        7,5,129,3,64,0,4
    };
    begin(sizeof output - 1);
    assert(rdch_usb_dump(&out, &usb, NULL, 0, cfg, sizeof cfg, 0));
    rdch_usb_select(&usb, &input, NULL);
    assert(!input.packet && !input.report_length && input.setting_unknown);
    rdch_hid_dump(NULL, &hid, p14s_descriptor, sizeof p14s_descriptor);
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof p14s_descriptor, sizeof p14s_descriptor,
                  0, &input, NULL, NULL);
    assert(strstr(output, "Not judged: the active setting is not known."));
    assert(!strstr(output, "one report takes"));
    {
        rdch_u8 id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_SIZE + RDCH_SN_ID_ACPI_SIZE] = {0};
        struct rdch_snapshot_block b = {10,sizeof id,0};
        b.data = id;
        rdch_put32(id, RDCH_ROUTE_USB);
        id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_CONFIG] = 1;
        id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_ENDPOINT] = 129;
        rdch_usb_select(&usb, &input, &b);
        assert(input.packet == 8 && input.report_length == 16 && !input.setting_unknown);
        id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_ENDPOINT] = 130;
        rdch_usb_select(&usb, &input, &b);
        assert(input.packet == 16 && input.report_length == 16);
        id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_ALTERNATE] = 1;
        id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_CONFIG] = 1;
        id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_ENDPOINT] = 129;
        rdch_usb_select(&usb, &input, &b);
        assert(input.packet == 64 && input.report_length == 64);
    }
}

static void bound_facts(void)
{
    static const rdch_u8 desc[] = {
        5,13,9,4,0xa1,1,0x85,1,0x75,8,0x95,1,9,0x32,0x81,1,0xc0,
        9,2,0xa1,1,0x85,2,9,0x32,0x81,2,9,0x55,0xb1,2,0xc0
    };
    static const rdch_u8 serial[] = {
        5,13,9,4,0xa1,1,9,0x22,0xa1,2,0x85,1,0x75,8,0x95,1,9,0x42,0x81,2,0xc0,
        0x85,3,9,0x55,0xb1,2,0xc0
    };
    rdch_u8 wire[RDCH_SN_BINDING_SIZE] = {0};
    rdch_u8 feature[] = {3,2,13,0,0x55,0,0,0,0,0,0,0,3,10};
    struct rdch_snapshot_block b = {17,sizeof wire,0}, f = {16,sizeof feature,0};
    b.data = wire;
    f.data = feature;
    rdch_put32(wire + RDCH_SN_BIND_PAGE, 13);
    rdch_put32(wire + RDCH_SN_BIND_USAGE, 4);
    rdch_put32(wire + RDCH_SN_BIND_ID, 1);
    rdch_put32(wire + RDCH_SN_BIND_CONTACTS, 10);
    rdch_put32(wire + RDCH_SN_BIND_SERVED, 5);
    rdch_hid_dump(NULL, &hid, desc, sizeof desc);
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof desc, sizeof desc, 0, NULL, &b, NULL);
    assert(strstr(output, "10 contacts declared; the driver serves 5."));
    assert(strstr(output, "No Contact Count Maximum feature."));
    assert(strstr(output, "No In Range usage."));
    assert(strstr(output, "A pen collection."));
    rdch_hid_dump(NULL, &hid, serial, sizeof serial);
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof serial, sizeof serial, 0, NULL, NULL, &f);
    assert(strstr(output, "10 contacts declared."));
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof serial, sizeof serial, 0, NULL, NULL, NULL);
    assert(!strstr(output, "contact declared."));
    rdch_put32(wire + RDCH_SN_BIND_CONTACTS, RDCH_UNKNOWN);
    begin(sizeof output - 1);
    rdch_findings(&out, &hid, sizeof serial, sizeof serial, 0, NULL, &b, &f);
    assert(strstr(output, "10 contacts declared; the driver serves 5."));
}

static void blocks(void)
{
    static const unsigned lengths[] = {122,30,13,13,18,17,13,84,32,24,24,28,24,20,8,5};
    struct rdch_snapshot_block b[21], view;
    struct rdch_snapshot s, read;
    rdch_u32 n, end, offset;
    unsigned i, cut, seen;
    for (i = 0; i < 16; ++i) {
        b[i].type = 10 + i;
        b[i].length = lengths[i];
        b[i].data = payload[i];
    }
    rdch_put32(payload[0], RDCH_ROUTE_USB);
    payload[1][0] = 30;
    payload[1][3] = 1;
    payload[2][0] = 1;
    payload[3][0] = 1;
    payload[4][0] = 18;
    payload[4][1] = 1;
    payload[4][3] = 2;
    payload[4][7] = 64;
    payload[4][17] = 1;
    payload[5][0] = 9;
    payload[5][8] = 9;
    payload[5][9] = 2;
    payload[5][10] = 9;
    payload[5][13] = 1;
    payload[5][15] = 128;
    payload[6][RDCH_SN_FEAT_LENGTH] = 1;
    payload[6][RDCH_SN_FEAT_PAGE] = 13;
    payload[6][RDCH_SN_FEAT_USAGE] = 0x55;
    rdch_put16(payload[15] + RDCH_SN_REPORT_LENGTH, 1);
    for (i = 0; i < 16; ++i) {
        n = rdch_sn_block_write(dst, sizeof dst, &b[i]);
        assert(n == RDCH_SN_BLOCK_SIZE + lengths[i]);
        offset = RDCH_SN_SIZE;
        memcpy(src + offset, dst, (size_t)n);
        assert(rdch_snapshot_next(&view, src, offset + n, &offset) == RDCH_READ_OK);
        assert(rdch_sn_block_read(&view, b[i].type) == RDCH_READ_OK);
        assert(rdch_sn_block_read(&view, b[i].type + 1) == RDCH_READ_INVALID);
        assert(!memcmp(view.data, b[i].data, lengths[i]));
        for (cut = 0; cut < n; ++cut) {
            offset = RDCH_SN_SIZE;
            assert(rdch_snapshot_next(&view, src, offset + cut, &offset) == RDCH_READ_INVALID);
        }
        for (cut = 0; cut < lengths[i]; ++cut) {
            view = b[i];
            view.length = cut;
            if ((i == 2 || i == 3) && cut == RDCH_SN_DESC_DATA)
                assert(rdch_sn_block_read(&view, view.type) == RDCH_READ_OK);
            else assert(rdch_sn_block_read(&view, view.type) == RDCH_READ_INVALID);
        }
    }
    /* Include a nested descriptor in a refused start and cut every byte. */
    b[13].length = RDCH_SN_REF_BLOCKS +
                   rdch_sn_block_write(payload[13] + RDCH_SN_REF_BLOCKS,
                                       sizeof payload[13] - RDCH_SN_REF_BLOCKS, &b[0]);
    assert(rdch_sn_block_read(&b[13], RDCH_SN_REFUSED_START) == RDCH_READ_OK);
    for (cut = RDCH_SN_REF_BLOCKS + 1; cut < b[13].length; ++cut) {
        view = b[13];
        view.length = cut;
        assert(rdch_sn_block_read(&view, view.type) == RDCH_READ_INVALID);
    }
    b[11].length += 4;
    memcpy(payload[11] + RDCH_SN_DRV_PATH, "path", 4);
    rdch_put32(payload[12] + RDCH_SN_CAL_REVISION, 0x11223344UL);
    rdch_put32(payload[12] + RDCH_SN_CAL_CRC, 0x55667788UL);
    b[16].type = 37;
    b[16].length = 1;
    b[16].data = padding;
    b[17] = b[4];
    --b[17].length;
    b[18].type = RDCH_SN_PS2_PACKETS;
    b[18].length = 1;
    b[18].data = padding;
    b[19] = b[18];
    b[19].type = RDCH_SN_SMB_REPORTS;
    b[20] = b[4];
    memset(&s, 0, sizeof s);
    s.index = RDCH_SN_SCOPE_DRIVER;
    s.level = 2;
    n = rdch_snapshot_write(src, sizeof src, &s, b, 21);
    assert(rdch_get32(src + 16) == 0xffffffffUL);
    for (i = 1; i <= 2; ++i) {
        rdch_put32(src + 28, i);
        end = rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n);
        assert(rdch_snapshot_read(&read, dst, end, &offset) == RDCH_READ_OK);
        assert(read.index == RDCH_SN_SCOPE_DRIVER && read.level == i);
        offset = RDCH_SN_SIZE;
        seen = 0;
        while (offset < end) {
            assert(rdch_snapshot_next(&view, dst, end, &offset) == RDCH_READ_OK);
            assert(rdch_sn_block_read(&view, view.type) == RDCH_READ_OK);
            if (view.type == RDCH_SN_DRIVER)
                assert(!memcmp(view.data + RDCH_SN_DRV_PATH, padding, 4));
            ++seen;
        }
        assert(seen == 4);
    }
    s.index = 0;
    s.function = RDCH_FN_USB_TOUCH;
    end = exported(b + 12, 1);
    offset = RDCH_SN_SIZE;
    assert(rdch_snapshot_next(&view, dst, end, &offset) == RDCH_READ_OK);
    assert(view.type == RDCH_SN_CALIB && offset == end);
    {
        rdch_u8 extended[RDCH_SN_CAL_STORE_SIZE] = {0};
        struct rdch_snapshot_block input;
        input.type = RDCH_SN_CALIB;
        input.length = sizeof extended;
        input.data = extended;
        rdch_put32(extended + RDCH_SN_CAL_STORE_STATE, RDCH_SN_CAL_STORE_DIFFERENT);
        assert(exported(&input, 1) == RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + sizeof extended);
        assert(rdch_get32(dst + RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + RDCH_SN_CAL_STORE_STATE) ==
               RDCH_SN_CAL_STORE_DIFFERENT);
        rdch_put32(extended + RDCH_SN_CAL_REVISION, 1);
        assert(rdch_sn_block_read(&input, RDCH_SN_CALIB) != RDCH_READ_OK);
        rdch_put32(extended + RDCH_SN_CAL_REVISION, 0);
        rdch_put32(extended + RDCH_SN_CAL_CRC, 1);
        assert(rdch_sn_block_read(&input, RDCH_SN_CALIB) != RDCH_READ_OK);
        rdch_put32(extended + RDCH_SN_CAL_CRC, 0);
        rdch_put32(extended + RDCH_SN_CAL_STORE_STATE, RDCH_SN_CAL_STORE_DAMAGED + 1);
        assert(rdch_sn_block_read(&input, RDCH_SN_CALIB) != RDCH_READ_OK);
        assert(exported(&input, 1) == RDCH_SN_SIZE);
    }
    assert(!rdch_get32(view.data + RDCH_SN_CAL_REVISION));
    assert(!rdch_get32(view.data + RDCH_SN_CAL_CRC));
}

static enum rdch_read_result nested_block(const struct rdch_snapshot_block *b)
{
    static rdch_u8 wire[RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE +
                        RDCH_SN_DESC_DATA + RDCH_SN_REPORT_DESC_MAX];
    struct rdch_snapshot_block refused = {23,0,0};
    rdch_put32(wire + RDCH_SN_REF_BLOCKS, b->type);
    rdch_put32(wire + RDCH_SN_REF_BLOCKS + 4, b->length);
    memcpy(wire + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE, b->data, (size_t)b->length);
    refused.length = RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE + b->length;
    refused.data = wire;
    return rdch_sn_block_read(&refused, 23);
}

static void review_case(unsigned test)
{
    static rdch_u8 cfg[RDCH_SN_CFG_DATA + RDCH_SN_CONFIG_MAX];
    static rdch_u8 desc[RDCH_SN_DESC_DATA + RDCH_SN_REPORT_DESC_MAX];
    static rdch_u8 refused[RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE + sizeof desc];
    static const rdch_u8 header[] = {9,2,9,0,0,1,0,128,50};
    static const rdch_u8 nested[] = {
        5,13,9,4,0xa1,1,0x85,1,0x75,8,0x95,1,9,0x42,0x81,2,
        0x85,2,9,0x32,0x81,2,9,2,0xa1,1,9,0x55,0xb1,2,0xc0,0xc0
    };
    static const rdch_u8 numbered[] = {
        5,1,9,2,0xa1,1,0x75,8,0x95,1,9,0x30,0x81,2,0x85,1,0xc0
    };
    static const rdch_u8 alternates[] = {
        9,2,43,0,1,1,0,128,50,9,4,0,0,1,3,0,0,0,
        9,33,17,1,0,1,34,100,0,7,5,129,3,8,0,4,9,4,0,1,0,3,0,0,0
    };
    rdch_u8 identity[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_SIZE + RDCH_SN_ID_ACPI_SIZE] = {0};
    rdch_u8 bind[RDCH_SN_BINDING_SIZE] = {0};
    rdch_u8 variant[sizeof numbered + 4];
    rdch_u8 *p = cfg + RDCH_SN_CFG_DATA;
    struct rdch_snapshot_block b = {15,0,0}, r = {23,0,0}, found;
    struct rdch_snapshot_block binding = {17,sizeof bind,0}, duplicate[2];
    struct rdch_snapshot snap = {0,0,RDCH_FN_USB_TOUCH,0,2};
    struct rdch_usb_input selected = {8,100,0};
    rdch_u32 offset, n;
    unsigned i;

    b.data = cfg;
    r.data = refused;
    binding.data = bind;
    memcpy(p, header, sizeof header);
    rdch_put32(cfg, 13);
    rdch_put16(p + 2, 13);
    p[9] = 4; p[10] = 3; p[11] = 'S';
    b.length = RDCH_SN_CFG_DATA + 13;
    begin(sizeof output - 1);
    switch (test) {
    case 2:
        assert(rdch_sn_block_read(&b, 15) == RDCH_READ_INVALID);
        assert(nested_block(&b) == RDCH_READ_INVALID);
        assert(!rdch_usb_dump(&out, &usb, NULL, 0, p, 13, 0) && !*output);
        break;
    case 3:
        rdch_put32(cfg, 1027);
        rdch_put32(cfg + RDCH_SN_CFG_FLAGS, RDCH_SN_CFG_CUT);
        rdch_put16(p + 2, 1027);
        for (i = 9; i < 1020; i += p[i]) {
            p[i] = (rdch_u8)(1020 - i > 255 ? 255 : 1020 - i);
            p[i + 1] = 0xff;
        }
        p[1020] = 7; p[1021] = 0xfe;
        b.length = sizeof cfg;
        assert(rdch_sn_block_read(&b, 15) == RDCH_READ_OK);
        assert(rdch_usb_dump(&out, &usb, NULL, 0, p, (unsigned)(b.length - RDCH_SN_CFG_DATA),
                             (unsigned)rdch_get32(b.data + RDCH_SN_CFG_FLAGS)));
        assert(strstr(output, "Cut at the size limit.\r\n"));
        assert(!strstr(output, "The configuration is 1024 bytes; wTotalLength declares "));
        assert(!usb.length);
        rdch_usb_select(&usb, &selected, NULL);
        assert(selected.setting_unknown && !selected.packet && !selected.report_length);
        rdch_hid_dump(NULL, &hid, p14s_descriptor, sizeof p14s_descriptor);
        rdch_findings(&out, &hid, sizeof p14s_descriptor, sizeof p14s_descriptor,
                      0, &selected, NULL, NULL);
        assert(strstr(output, "Not judged: the active setting is not known."));
        assert(!strstr(output, "one report takes"));
        assert(!strstr(output, "Descriptor type FEh"));
        assert(nested_block(&b) == RDCH_READ_OK);
        rdch_put32(cfg + RDCH_SN_CFG_FLAGS, 0);
        rdch_put32(cfg, 9);
        rdch_put16(p + 2, 9);
        p[4] = 1;
        b.length = RDCH_SN_CFG_DATA + 9;
        assert(rdch_sn_block_read(&b, 15) == RDCH_READ_OK);
        memcpy(p, alternates, sizeof alternates);
        rdch_put32(cfg, sizeof alternates);
        b.length = RDCH_SN_CFG_DATA + sizeof alternates;
        assert(rdch_sn_block_read(&b, 15) == RDCH_READ_OK);
        p[23] = 2;
        assert(rdch_sn_block_read(&b, 15) == RDCH_READ_OK);
        p[23] = 1;
        p[13] = 2;
        assert(rdch_sn_block_read(&b, 15) == RDCH_READ_OK);
        break;
    case 4:
        b.type = 12; b.data = desc; b.length = sizeof desc;
        rdch_put32(desc, RDCH_SN_REPORT_DESC_MAX + 1);
        rdch_put32(desc + RDCH_SN_DESC_FLAGS, RDCH_SN_DESC_CUT);
        rdch_put32(desc + RDCH_SN_DESC_STATUS, 1);
        assert(rdch_sn_block_read(&b, 12) == RDCH_READ_INVALID);
        assert(nested_block(&b) == RDCH_READ_INVALID);
        rdch_put32(desc + RDCH_SN_DESC_FLAGS, RDCH_SN_DESC_CUT | RDCH_SN_DESC_FAILED);
        assert(rdch_sn_block_read(&b, 12) == RDCH_READ_OK);
        assert(nested_block(&b) == RDCH_READ_OK);
        --b.length;
        assert(rdch_sn_block_read(&b, 12) == RDCH_READ_INVALID);
        assert(nested_block(&b) == RDCH_READ_INVALID);
        ++b.length;
        rdch_put32(desc, RDCH_SN_REPORT_DESC_MAX);
        assert(rdch_sn_block_read(&b, 12) == RDCH_READ_INVALID);
        rdch_put32(desc, RDCH_SN_REPORT_DESC_MAX + 1);
        rdch_put32(desc + RDCH_SN_DESC_FLAGS, RDCH_SN_DESC_FAILED);
        b.length = RDCH_SN_DESC_DATA + 8;
        assert(rdch_sn_block_read(&b, 12) == RDCH_READ_OK);
        assert(nested_block(&b) == RDCH_READ_OK);
        b.type = 11; b.length = RDCH_SN_HID_DESC_SIZE - 1;
        memset(desc, 0, RDCH_SN_HID_DESC_SIZE);
        assert(rdch_sn_block_read(&b, 11) == RDCH_READ_INVALID);
        assert(nested_block(&b) == RDCH_READ_INVALID);
        b.length = RDCH_SN_HID_DESC_SIZE;
        assert(rdch_sn_block_read(&b, 11) == RDCH_READ_OK);
        assert(nested_block(&b) == RDCH_READ_OK);
        break;
    case 6:
        rdch_hid_dump(NULL, &hid, numbered, sizeof numbered);
        assert(hid.ids_used && hid.fault_at[RDCH_HID_MIXED] != UINT_MAX);
        assert(hid.input_bytes[0] == 1 && !hid.input_valid[0]);
        memcpy(variant, numbered, 6);
        variant[6] = 0xa4; variant[7] = 0x85; variant[8] = 1; variant[9] = 0xb4;
        memcpy(variant + 10, numbered + 6, sizeof numbered - 9);
        variant[sizeof numbered + 1] = 0xc0;
        rdch_hid_dump(NULL, &hid, variant, sizeof numbered + 2);
        assert(hid.fault_at[RDCH_HID_MIXED] != UINT_MAX);
        variant[6] = 0x86; variant[7] = 1; variant[8] = 0;
        memcpy(variant + 9, numbered + 6, sizeof numbered - 9);
        variant[sizeof numbered] = 0xc0;
        rdch_hid_dump(NULL, &hid, variant, sizeof numbered + 1);
        assert(hid.ids_used && hid.fault_at[RDCH_HID_ID_WIDTH] != UINT_MAX);
        variant[6] = 0x85; variant[7] = 0;
        memcpy(variant + 8, numbered + 6, sizeof numbered - 9);
        variant[sizeof numbered - 1] = 0xc0;
        rdch_hid_dump(NULL, &hid, variant, sizeof numbered);
        assert(hid.ids_used && hid.fault_at[RDCH_HID_ZERO_ID] != UINT_MAX);
        break;
    case 7:
        assert(rdch_usb_dump(&out, &usb, NULL, 0, alternates, sizeof alternates, 0));
        b.type = 10; b.length = sizeof identity; b.data = identity;
        rdch_put32(identity, RDCH_ROUTE_USB);
        p = identity + RDCH_SN_ID_ROUTE_DATA;
        p[RDCH_SN_ID_USB_CONFIG] = 2;
        p[RDCH_SN_ID_USB_ENDPOINT] = 129;
        rdch_usb_select(&usb, &input, &b);
        assert(!input.packet && !input.report_length && input.setting_unknown);
        p[RDCH_SN_ID_USB_CONFIG] = 1;
        p[RDCH_SN_ID_USB_ALTERNATE] = 255;
        rdch_usb_select(&usb, &input, &b);
        assert(!input.packet && !input.report_length && input.setting_unknown);
        break;
    case 8:
        rdch_hid_dump(NULL, &hid, nested, sizeof nested);
        rdch_findings(&out, &hid, 80, 80, 0, &selected, NULL, NULL);
        assert(strstr(output, "The HID descriptor declares 100 bytes; the report descriptor block declares 80."));
        assert(strstr(output, "80 bytes; 100 were declared."));
        begin(sizeof output - 1);
        rdch_findings(&out, &hid, 80, 0, 0, &selected, NULL, NULL);
        assert(strstr(output, "80 bytes; 100 were declared.") && !strstr(output, "block declares"));
        break;
    case 10:
    case 14:
        rdch_put32(bind + RDCH_SN_BIND_PAGE, 13);
        rdch_put32(bind + RDCH_SN_BIND_USAGE, 4);
        rdch_put32(bind + RDCH_SN_BIND_ID, 1);
        rdch_put32(bind + RDCH_SN_BIND_IGNORED, 2);
        rdch_hid_dump(NULL, &hid, nested, sizeof nested);
        rdch_findings(&out, &hid, sizeof nested, sizeof nested, 0, NULL, &binding, NULL);
        if (test == 10) {
            assert(strstr(output, "No In Range usage."));
            assert(strstr(output, "No Contact Count Maximum feature."));
            assert(strstr(output, "A pen collection."));
            rdch_put32(bind + RDCH_SN_BIND_ID, 3);
            begin(sizeof output - 1);
            rdch_findings(&out, &hid, sizeof nested, sizeof nested, 0, NULL, &binding, NULL);
            assert(!strstr(output, "No In Range usage.") && !strstr(output, "No Contact Count Maximum"));
        } else assert(strstr(output, "The driver ignored 2 collections."));
        break;
    case 13:
        r.length = RDCH_SN_REF_BLOCKS;
        n = rdch_snapshot_write(src, sizeof src, &snap, &r, 1);
        n = rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n);
        assert(n <= RDCH_SN_SIZE);
        n = rdch_snapshot_write(src, sizeof src, &snap, &binding, 1);
        rdch_put32(src + 16, RDCH_SN_SCOPE_DRIVER);
        assert(!rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n));
        snap.index = RDCH_SN_SCOPE_DRIVER;
        snap.function = 0;
        n = rdch_snapshot_write(src, sizeof src, &snap, &binding, 1);
        assert(rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n) == RDCH_SN_SIZE);
        duplicate[0] = duplicate[1] = r;
        n = rdch_snapshot_write(src, sizeof src, &snap, duplicate, 2);
        assert(rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n) == RDCH_SN_SIZE);
        break;
    case 16:
        b.type = 12; b.data = desc; b.length = sizeof desc;
        rdch_put32(desc, RDCH_SN_REPORT_DESC_MAX + 1);
        rdch_put32(desc + RDCH_SN_DESC_FLAGS, RDCH_SN_DESC_CUT);
        memcpy(desc + RDCH_SN_DESC_DATA, p14s_descriptor, sizeof p14s_descriptor - 1);
        for (i = RDCH_SN_DESC_DATA + sizeof p14s_descriptor - 1; i < sizeof desc; i += 2) {
            desc[i] = 5; desc[i + 1] = 1;
        }
        n = rdch_snapshot_write(src, sizeof src, &snap, &b, 1);
        n = rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n);
        offset = RDCH_SN_SIZE;
        assert(rdch_snapshot_next(&found, dst, n, &offset) == RDCH_READ_OK);
        assert(rdch_sn_block_read(&found, 12) == RDCH_READ_OK);
        rdch_hid_dump(NULL, &hid, found.data + RDCH_SN_DESC_DATA,
                      (unsigned)(found.length - RDCH_SN_DESC_DATA));
        assert(hid.input_bytes[1] == 116 && hid.contacts == 10 && hid.vendor_count == 2);
        rdch_put32(bind + RDCH_SN_BIND_PAGE, 13);
        rdch_put32(bind + RDCH_SN_BIND_USAGE, 4);
        rdch_put32(bind + RDCH_SN_BIND_ID, 1);
        rdch_put32(bind + RDCH_SN_BIND_CONTACTS, 10);
        rdch_put32(bind + RDCH_SN_BIND_SERVED, 5);
        rdch_put32(bind + RDCH_SN_BIND_READ, 64);
        rdch_findings(&out, &hid, (unsigned)(found.length - RDCH_SN_DESC_DATA),
                      rdch_get32(found.data), rdch_get32(found.data + RDCH_SN_DESC_FLAGS),
                      &packet64, &binding, NULL);
        assert(strstr(output, "The report descriptor is 4096 bytes; 4097 were declared.\r\n"
                              "Cut at the size limit.\r\nAfter the cut, not judged.\r\n"));
        assert(strstr(output, "Not judged: the length of input report 01h is not known.\r\n"));
        assert(!strstr(output, "one report takes") && !strstr(output, "The driver reads"));
        begin(sizeof output - 1);
        rdch_findings(&out, &hid, RDCH_SN_REPORT_DESC_MAX, 5000,
                      RDCH_SN_DESC_CUT | RDCH_SN_DESC_FAILED, &packet64, &binding, NULL);
        assert(strstr(output, "The report descriptor read failed."));
        assert(strstr(output, "After the cut, not judged."));
        assert(!strstr(output, "one report takes") && !strstr(output, "The driver reads"));
        break;
    }
}

static void fit_arithmetic(void)
{
    struct rdch_snapshot s = {0,0,RDCH_FN_USB_TOUCH,0,2};
    struct rdch_snapshot_block fit[3];
    unsigned i, cut, dropped;
    for (i = 0; i < 3; ++i) {
        fit[0].type = RDCH_SN_REPORT_DESC;
        fit[0].length = RDCH_SN_MAX - RDCH_SN_SIZE - RDCH_SN_BLOCK_SIZE - i;
        fit[0].data = padding;
        fit[1].type = RDCH_SN_PRESENTED_DESC;
        fit[1].length = 0;
        fit[1].data = NULL;
        fit[2].type = RDCH_SN_HID_REPORTS;
        fit[2].length = 5;
        fit[2].data = NULL;
        if (i == 1) fit[0].length -= RDCH_SN_BLOCK_SIZE;
        if (i == 2) fit[0].length += 3;
        s.flags = 0;
        cut = rdch_sn_fit(&s, fit, 3, &dropped);
        if (i == 2) assert(cut == RDCH_SN_FIT_ERROR);
        else {
            assert(cut == i + 1 && (s.flags & RDCH_SN_F_DROPPED));
            assert(s.flags == (2U | 256U | (i ? 0U : 512U)));
            assert(dropped == (i ? RDCH_SN_DROP_REPORTS :
                               RDCH_SN_DROP_REPORTS | RDCH_SN_DROP_PRESENTED));
        }
    }
}


static void fit_wire(void)
{
    static rdch_u8 original[RDCH_SN_DESC_DATA + RDCH_SN_REPORT_DESC_MAX];
    static rdch_u8 config[RDCH_SN_CFG_DATA + RDCH_SN_CONFIG_MAX];
    static rdch_u8 binding[RDCH_SN_BINDING_SIZE];
    static rdch_u8 reports[RDCH_SN_REPORT_COUNT * (RDCH_SN_REPORT_DATA + RDCH_SN_REPORT_MAX)];
    static const rdch_u8 mouse[] = {
        5,1,9,2,0xa1,1,0x85,1,0x75,8,0x95,127,9,0x30,0x81,2,0xc0,6,1,0
    };
    static const rdch_u8 config_header[] = {
        9,2,0,4,1,1,0,128,50,9,4,0,0,1,3,0,0,0,
        9,33,17,1,0,1,34,0,16,7,5,129,3,128,0,4
    };
    struct rdch_snapshot_block blocks[] = {
        {12,sizeof original,0}, {15,sizeof config,0}, {17,sizeof binding,0},
        {13,sizeof original,0}, {25,sizeof reports,0}
    }, fitted[5];
    struct rdch_snapshot snap = {0,0,RDCH_FN_USB_TOUCH,0,2}, read;
    rdch_u32 n, end;
    unsigned i, j, count, dropped;
    blocks[0].data = blocks[3].data = original;
    blocks[1].data = config;
    blocks[2].data = binding;
    blocks[4].data = reports;
    rdch_put32(original, RDCH_SN_REPORT_DESC_MAX);
    memcpy(original + RDCH_SN_DESC_DATA, mouse, sizeof mouse);
    for (i = RDCH_SN_DESC_DATA + sizeof mouse; i < sizeof original; i += 2) {
        original[i] = 5;
        original[i + 1] = 1;
    }
    rdch_put32(config, RDCH_SN_CONFIG_MAX);
    memcpy(config + RDCH_SN_CFG_DATA, config_header, sizeof config_header);
    for (i = RDCH_SN_CFG_DATA + sizeof config_header; i < sizeof config; i += j) {
        j = sizeof config - i;
        if (j > 255) j = 255;
        config[i] = (rdch_u8)j;
        config[i + 1] = 0xff;
    }
    rdch_put32(binding + RDCH_SN_BIND_PAGE, 1);
    rdch_put32(binding + RDCH_SN_BIND_USAGE, 2);
    rdch_put32(binding + RDCH_SN_BIND_ID, 1);
    for (i = 0; i < sizeof reports; i += RDCH_SN_REPORT_DATA + RDCH_SN_REPORT_MAX) {
        rdch_put16(reports + i, RDCH_SN_REPORT_MAX);
        reports[i + RDCH_SN_REPORT_DATA] = 1;
    }
    memcpy(fitted, blocks, sizeof blocks);
    count = rdch_sn_prepare(&snap, fitted, 5, &dropped, &hid);
    assert(count == 5 && !dropped);
    n = rdch_snapshot_write(src, sizeof src, &snap, fitted, count);
    assert(n > 11000 && n == rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n));

    /* Both optional blocks fit in a valid device answer at their limits.
     * Exercise wire flags independently of the over-budget arithmetic. */
    for (i = 0; i < 2; ++i) {
        snap.flags = RDCH_SN_F_DROPPED | RDCH_SN_F_DROPPED_25;
        if (i) snap.flags |= RDCH_SN_F_DROPPED_13;
        n = rdch_snapshot_write(src, sizeof src, &snap, blocks, i ? 3 : 4);
        assert(n == rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n));
        assert(rdch_snapshot_read(&read, dst, n, &end) == RDCH_READ_OK && end == n);
        begin(sizeof output - 1);
        rdch_snapshot_drop_notes(&out, &read);
        assert(!strcmp(output, i ? "Dropped to fit the answer: the reports.\r\nDropped to fit the answer: the presented descriptor.\r\n" :
                                  "Dropped to fit the answer: the reports.\r\n"));
    }
}

static void regression(unsigned test)
{
    static const rdch_u8 mouse[] = {
        5,1,9,2,0xa1,1,0x85,1,0x75,8,0x95,127,9,0x30,0x81,2,0xc0
    };
    static const rdch_u8 keys[] = {5,1,9,6,0xa1,1,0x85,2,5,7,9,4,0x81,2,0xc0};
    static const rdch_u8 composite[] = {
        9,2,43,0,2,1,0,128,50,
        9,4,0,0,1,3,0,0,0, 9,0x21,0x11,1,0,1,0x22,17,0,
        7,5,0x81,3,8,0,10,
        9,4,1,0,0,0xfe,1,1,0, 9,0x21,0x0d,0,0,0,4,0x10,1
    };
    static const rdch_u8 mixed[] = {
        5,1,9,2,0xa1,1,0x75,8,0x95,8,9,0x30,0x81,2,
        0x85,2,9,0x31,0x81,2,0xc0
    };
    static const rdch_u8 bad[][5] = {
        {0xa2,1,0}, {0xc1,0}, {0xa5,0}, {0x0c}, {0x0d,0}, {0x82,2,0x80}
    };
    rdch_u8 desc[RDCH_SN_DESC_DATA + sizeof mouse + sizeof keys + 5] = {0};
    rdch_u8 bind[RDCH_SN_BINDING_SIZE] = {0}, xfer[RDCH_SN_TRANSFER_SIZE] = "Typing count";
    rdch_u8 cfg[RDCH_SN_CFG_DATA + sizeof composite + 7] = {0};
    rdch_u8 record[RDCH_SN_REPORT_DATA + 128], data[129] = {1};
    struct rdch_snapshot_block b[] = {
        {12,0,0},{17,sizeof bind,0},{18,sizeof xfer,0}
    };
    struct rdch_snapshot_block c = {15,0,0};
    struct rdch_snapshot s = {0,0,RDCH_FN_USB_TOUCH,0,2};
    struct rdch_usb_input small = {8,0,0};
    unsigned n, i, j, drop;
    rdch_u32 id;
    rdch_u8 *p = desc + RDCH_SN_DESC_DATA, *q = cfg + RDCH_SN_CFG_DATA;
    b[0].data = desc;
    b[1].data = bind;
    b[2].data = xfer;
    c.data = cfg;
    memcpy(p, mouse, sizeof mouse);
    b[0].length = RDCH_SN_DESC_DATA + sizeof mouse;
    rdch_put32(desc, sizeof mouse);
    rdch_put32(bind + RDCH_SN_BIND_PAGE, 1);
    rdch_put32(bind + RDCH_SN_BIND_USAGE, 2);
    rdch_put32(bind + RDCH_SN_BIND_ID, 1);
    switch (test) {
    case 1:
        assert(has_bytes(dst, exported(b, 3), "Typing count"));
        memcpy(p + sizeof mouse, keys, sizeof keys);
        b[0].length += sizeof keys;
        rdch_put32(desc, sizeof mouse + sizeof keys);
        assert(!has_bytes(dst, exported(b, 3), "Typing count"));
        p[sizeof mouse + 3] = 4;
        assert(!has_bytes(dst, exported(b, 3), "Typing count"));
        p[sizeof mouse + 9] = 1;
        assert(has_bytes(dst, exported(b, 3), "Typing count"));
        assert(!has_bytes(dst, exported(b + 1, 2), "Typing count"));
        rdch_put32(desc, sizeof mouse + sizeof keys + 1);
        assert(!has_bytes(dst, exported(b, 3), "Typing count"));
        rdch_put32(desc, sizeof mouse + sizeof keys);
        b[1] = b[2];
        assert(!has_bytes(dst, exported(b, 2), "Typing count"));
        break;
    case 2:
    case 3:
    case 11:
    case 12:
        memcpy(q, composite, sizeof composite);
        c.length = RDCH_SN_CFG_DATA + sizeof composite;
        q[2] = sizeof composite;
        if (test == 2) {
            rdch_put32(cfg, q[2]);
            begin(sizeof output - 1);
            assert(rdch_usb_dump(&out, &usb, NULL, 0, q, sizeof composite,
                                 (unsigned)rdch_get32(c.data + RDCH_SN_CFG_FLAGS)));
            rdch_usb_select(&usb, &input, NULL);
            assert(input.packet == 8 && input.report_length == 17);
            assert(strstr(output, "Descriptor type 21h, length 9"));
            assert(rdch_sn_block_read(&c, 15) == RDCH_READ_OK);
            assert(nested_block(&c) == RDCH_READ_OK);
            assert(exported(&c, 1) == RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + c.length);
            break;
        }
        q[44] = 0x24;
        if (test == 3) {
            q[13] = 2;
            c.length -= 9;
        } else if (test == 11) {
            q[13] = 2;
            memmove(q + 41, q + 34, sizeof composite - 34);
            memcpy(q + 34, q + 27, 7);
            q[2] += 7;
            c.length += 7;
        } else {
            q[4] = 1;
            q[36] = 0;
        }
        rdch_put32(cfg, q[2]);
        assert(rdch_sn_block_read(&c, 15) == RDCH_READ_OK);
        assert(nested_block(&c) == RDCH_READ_OK);
        assert(exported(&c, 1) == RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + c.length);
        if (test == 3) {
            begin(sizeof output - 1);
            assert(rdch_usb_dump(&out, &usb, NULL, 0, q, (unsigned)(c.length - RDCH_SN_CFG_DATA),
                                 (unsigned)rdch_get32(c.data + RDCH_SN_CFG_FLAGS)));
            assert(strstr(output, "USB endpoint count does not match bNumEndpoints."));
            assert(!usb.length);
        }
        break;
    case 4:
        for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
            n = 1 + (bad[i][0] & 3);
            if (i == 0) {
                memcpy(p + 4, bad[i], n);
                memcpy(p + 4 + n, mouse + 6, sizeof mouse - 6);
                j = sizeof mouse + 1;
            } else {
                memcpy(p, mouse, sizeof mouse - 1);
                memcpy(p + sizeof mouse - 1, bad[i], n);
                j = sizeof mouse - 1 + n;
                if (i != 1) p[j++] = 0xc0;
            }
            rdch_put32(desc, j);
            b[0].length = RDCH_SN_DESC_DATA + j;
            assert(!rdch_hid_capture_length(&hid, b, b + 1, &id));
        }
        break;
    case 5:
        delimiter_facts();
        break;
    case 6:
        rdch_hid_dump(NULL, &hid, mixed, sizeof mixed);
        assert(hid.fault_at[RDCH_HID_MIXED] != UINT_MAX);
        begin(sizeof output - 1);
        rdch_put32(bind + RDCH_SN_BIND_ID, 0);
        rdch_put32(bind + RDCH_SN_BIND_READ, 7);
        rdch_findings(&out, &hid, sizeof mixed, sizeof mixed, 0, &small, b + 1, NULL);
        assert(!strstr(output, "The driver reads"));
        assert(strstr(output, "Not judged: the length of input report 00h is not known."));
        assert(!strstr(output, "Input report is ") && strstr(output, "Input report 02h is 9 bytes"));
        break;
    case 7:
    case 13:
    case 14:
        b[0].type = RDCH_SN_PRESENTED_DESC;
        s.flags = RDCH_SN_F_DROPPED | RDCH_SN_F_DROPPED_13;
        if (test == 14) {
            s.index = RDCH_SN_SCOPE_DRIVER;
            s.function = 0;
        }
        n = rdch_snapshot_write(src, sizeof src, &s, b, test == 14 ? 0 : 1);
        if (test == 13) assert(rdch_sn_fit(&s, b, 1, &drop) == 1 && !s.flags);
        else assert(rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n) &&
                    !rdch_get32(dst + 24));
        break;
    case 9:
    case 15:
        data[127] = 0x5a;
        n = test == 9 ? 129 : 128;
        p[11] = (rdch_u8)(n - 1);
        b[2].type = RDCH_SN_HID_REPORTS;
        b[2].data = record;
        b[2].length = rdch_sn_report_write(record, sizeof record, data, n, 0);
        assert(b[2].length == sizeof record);
        assert(rdch_get16(record + RDCH_SN_REPORT_FLAGS) == (n == 129 ? RDCH_SN_REPORT_CUT : 0));
        assert(rdch_sn_prepare(&s, b, 3, &drop, &hid) == 3);
        n = exported(b, 3);
        assert(n && !memcmp(dst + n - sizeof record, record, sizeof record));
        record[RDCH_SN_REPORT_DATA] = 2;
        assert(exported(b, 3) == n - sizeof record - RDCH_SN_BLOCK_SIZE);
        record[RDCH_SN_REPORT_DATA] = 1;
        record[RDCH_SN_REPORT_FLAGS] ^= RDCH_SN_REPORT_CUT;
        assert(exported(b, 3) == n - sizeof record - RDCH_SN_BLOCK_SIZE);
        break;
    case 16:
        rdch_hid_dump(NULL, &hid, mouse, sizeof mouse);
        begin(sizeof output - 1);
        rdch_findings(&out, &hid, sizeof mouse, sizeof mouse, 0, NULL, b + 1, NULL);
        assert(!strstr(output, "The driver ignored 0 collections."));
        break;
    }
}


static int exported_block(rdch_u32 end, rdch_u32 type, struct rdch_snapshot_block *b)
{
    rdch_u32 offset = RDCH_SN_SIZE;
    assert(end >= offset);
    while (offset < end) {
        assert(rdch_snapshot_next(b, dst, end, &offset) == RDCH_READ_OK);
        if (b->type == type) return 1;
    }
    return 0;
}

static rdch_u32 export_answer(const struct rdch_snapshot *s,
                             const struct rdch_snapshot_block *b, unsigned count)
{
    struct rdch_snapshot wire = *s;
    rdch_u32 n;
    wire.level = 2;
    n = rdch_snapshot_write(src, sizeof src, &wire, b, count);
    assert(n >= RDCH_SN_SIZE);
    rdch_put32(src + 28, s->level);
    return rdch_sn_reserialize(&export_work, dst, sizeof dst, src, n);
}

static void short_config(int nested_scope)
{
    static const rdch_u8 data[] = {
        9,2,41,0,1,1,0,128,50, 9,4,0,0,1,3,0,0,0,
        9,0x21,0x11,1,0,1,0x22,7,0, 7,5,0x81,3,8,0,4,
        7,0xff,0,0
    };
    static const rdch_u8 desc[] = {7,0,0,0,0,0,0,0,0,0,0,0,5,13,9,4,0xa1,1,0xc0};
    rdch_u8 cfg[RDCH_SN_CFG_DATA + sizeof data] = {0};
    rdch_u8 refused[RDCH_SN_REF_BLOCKS + 2 * RDCH_SN_BLOCK_SIZE +
                    sizeof cfg + sizeof desc] = {0};
    struct rdch_snapshot s = {0,0,RDCH_FN_USB_TOUCH,0,2};
    struct rdch_snapshot_block config = {RDCH_SN_USB_CONFIG,0,0};
    struct rdch_snapshot_block report = {RDCH_SN_REPORT_DESC,sizeof desc,desc};
    struct rdch_snapshot_block capture = {RDCH_SN_REFUSED_START,0,0};
    struct rdch_snapshot_block view, kept_config;
    rdch_u32 end, offset;
    unsigned length, first, second;

    config.data = cfg;
    capture.data = refused;
    rdch_put32(cfg + RDCH_SN_CFG_DECLARED, 41);
    memcpy(cfg + RDCH_SN_CFG_DATA, data, sizeof data);
    for (length = 34; length <= sizeof data; length += 4) {
        config.length = RDCH_SN_CFG_DATA + length;
        if (nested_scope) {
            s.index = RDCH_SN_SCOPE_DRIVER;
            s.function = 0;
            /* Write the wire fixture without pre-validating its configuration. */
            rdch_put32(refused + RDCH_SN_REF_BLOCKS, config.type);
            rdch_put32(refused + RDCH_SN_REF_BLOCKS + 4, config.length);
            memcpy(refused + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE,
                   cfg, (size_t)config.length);
            first = RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE + (unsigned)config.length;
            second = rdch_sn_block_write(refused + first, sizeof refused - first, &report);
            assert(second);
            capture.length = first + second;
            end = export_answer(&s, &capture, 1);
            assert(exported_block(end, RDCH_SN_REFUSED_START, &view));
            assert(view.length == capture.length);
            offset = RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + RDCH_SN_REF_BLOCKS;
            assert(rdch_snapshot_next(&kept_config, dst, end, &offset) == RDCH_READ_OK);
            assert(rdch_snapshot_next(&view, dst, end, &offset) == RDCH_READ_OK);
            assert(view.type == RDCH_SN_REPORT_DESC && view.length == sizeof desc);
            assert(!memcmp(view.data, desc, sizeof desc));
        } else {
            end = export_answer(&s, &config, 1);
            assert(exported_block(end, RDCH_SN_USB_CONFIG, &kept_config));
        }
        assert(kept_config.type == RDCH_SN_USB_CONFIG && kept_config.length == config.length);
        assert(!memcmp(kept_config.data, cfg, (size_t)config.length));
        begin(sizeof output - 1);
        assert(rdch_usb_dump(&out, &usb, NULL, 0, kept_config.data + RDCH_SN_CFG_DATA, length,
                             (unsigned)rdch_get32(kept_config.data + RDCH_SN_CFG_FLAGS)));
        assert(strstr(output, "Endpoint 81h"));
        assert(!strstr(output, "Descriptor type FFh"));
        assert(!strstr(output, "The configuration was cut"));
        assert(strstr(output, length == 34 ?
                      "The configuration is 34 bytes; wTotalLength declares 41.\r\n" :
                      "The configuration is 38 bytes; wTotalLength declares 41.\r\n"));
        assert(!usb.length);
    }
}

static void config_review(unsigned test)
{
    static const rdch_u8 panel[] = {
        9,2,34,0,1,1,0,128,50, 9,4,0,0,1,3,0,0,0,
        9,0x21,0x11,1,0,1,0x22,7,0, 7,5,0x81,3,8,0,4
    };
    static const rdch_u8 companion[] = {6,0x30,0,0,8,0};
    static const rdch_u8 otg[] = {3,9,3};
    rdch_u8 cfg[RDCH_SN_CFG_DATA + sizeof panel + 16] = {0};
    rdch_u8 desc[] = {7,0,0,0,0,0,0,0,0,0,0,0,5,13,9,4,0xa1,1,0xc0};
    rdch_u8 hid_desc[RDCH_SN_HID_DESC_SIZE] = {29,0,1,1};
    rdch_u8 refused[RDCH_SN_REF_BLOCKS + 2 * RDCH_SN_BLOCK_SIZE +
                    sizeof cfg + sizeof desc] = {0};
    rdch_u8 *p = cfg + RDCH_SN_CFG_DATA;
    struct rdch_snapshot s = {0,0,RDCH_FN_USB_TOUCH,0,2};
    struct rdch_snapshot_block b[] = {{15,0,0},{12,sizeof desc,0}};
    struct rdch_snapshot_block r = {23,0,0}, view, nested;
    rdch_u32 end, offset;
    unsigned length = sizeof panel, first, second;
    const char *finding = NULL;
    memcpy(p, panel, sizeof panel);
    if (test == 1) {
        p[13] = 2;
        p[4] = 2;
        finding = "USB interface count does not match bNumInterfaces.";
    } else if (test == 2) {
        memcpy(p + length, companion, sizeof companion);
        length += sizeof companion;
    } else if (test == 3) {
        memcpy(p + length, otg, sizeof otg);
        length += sizeof otg;
    } else if (test == 4) {
        memcpy(p + length, panel + 27, 7);
        p[13] = 2;
        length += 7;
        finding = "Duplicate USB endpoint address in one interface setting.";
    } else if (test == 5) {
        memcpy(p + length, panel + 9, 9);
        p[length + 4] = 0;
        length += 9;
        finding = "Duplicate USB interface and alternate setting.";
    } else if (test == 6) {
        b[0].type = RDCH_SN_HID_DESC;
        b[0].data = hid_desc;
        b[0].length = sizeof hid_desc;
        s.function = RDCH_FN_I2CHID;
        assert(rdch_sn_block_read(b, b[0].type) == RDCH_READ_OK);
        assert(nested_block(b) == RDCH_READ_OK);
        assert(exported_block(export_answer(&s, b, 1), b[0].type, &view));
        assert(!memcmp(view.data, hid_desc, sizeof hid_desc));
        begin(sizeof output - 1);
        rdch_i2c_hid_findings(&out, &view);
        assert(strstr(output, "HID over I2C wHIDDescLength is not 30."));
        assert(strstr(output, "HID over I2C bcdVersion is not 0100h."));
        hid_desc[0] = RDCH_SN_HID_DESC_SIZE;
        hid_desc[2] = 0;
        begin(sizeof output - 1);
        rdch_i2c_hid_findings(&out, b);
        assert(!*output);
        return;
    } else if (test == 7) {
        p[23] = 2;
        finding = "USB HID subordinate descriptor count does not match its length.";
    } else {
        rdch_put16(p + 31, 0x1400);
    }
    rdch_put16(p + 2, (rdch_u16)length);
    rdch_put32(cfg, length);
    b[0].data = cfg;
    b[0].length = RDCH_SN_CFG_DATA + length;
    b[1].data = desc;
    end = export_answer(&s, b, 2);
    assert(exported_block(end, RDCH_SN_USB_CONFIG, &view));
    assert(view.length == b[0].length && !memcmp(view.data, cfg, (size_t)view.length));
    assert(exported_block(end, RDCH_SN_REPORT_DESC, &view));
    assert(view.length == sizeof desc && !memcmp(view.data, desc, sizeof desc));
    first = rdch_sn_block_write(refused + RDCH_SN_REF_BLOCKS,
                               sizeof refused - RDCH_SN_REF_BLOCKS, b);
    second = rdch_sn_block_write(refused + RDCH_SN_REF_BLOCKS + first,
                                sizeof refused - RDCH_SN_REF_BLOCKS - first, b + 1);
    assert(first && second);
    r.data = refused;
    r.length = RDCH_SN_REF_BLOCKS + first + second;
    s.index = RDCH_SN_SCOPE_DRIVER;
    s.function = 0;
    assert(exported_block(export_answer(&s, &r, 1), r.type, &view));
    assert(view.length == r.length && !memcmp(view.data, refused, (size_t)view.length));
    offset = RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + RDCH_SN_REF_BLOCKS + first;
    assert(rdch_snapshot_next(&nested, dst, RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + view.length,
                              &offset) == RDCH_READ_OK);
    assert(nested.type == RDCH_SN_REPORT_DESC && nested.length == sizeof desc);
    assert(!memcmp(nested.data, desc, sizeof desc));
    begin(sizeof output - 1);
    assert(rdch_usb_dump(&out, &usb, NULL, 0, p, length,
                         (unsigned)rdch_get32(b[0].data + RDCH_SN_CFG_FLAGS)));
    rdch_usb_select(&usb, &input, NULL);
    if (finding) {
        assert(strstr(output, finding));
        assert(input.setting_unknown && !input.packet && !input.report_length);
    } else {
        assert(!input.setting_unknown && input.report_length == 7);
        assert(input.packet == (test == 8 ? 1024 : 8));
    }
    if (test == 1) assert(strstr(output, "USB endpoint count does not match bNumEndpoints."));
    if (test == 2) assert(strstr(output, "Descriptor type 30h, length 6"));
    if (test == 3) assert(strstr(output, "Descriptor type 09h, length 3"));
}

static void level_review(void)
{
    rdch_u8 desc[] = {17,0,0,0,0,0,0,0,0,0,0,0,
        5,1,9,2,0xa1,1,0x85,1,0x75,8,0x95,1,9,0x30,0x81,2,0xc0};
    rdch_u8 bind[RDCH_SN_BINDING_SIZE] = {0};
    rdch_u8 packet[] = {2,0x11,0x22}, report[] = {2,0,0,0,1,0x33};
    struct rdch_snapshot_block b[] = {{12,sizeof desc,0},{17,sizeof bind,0},
        {25,sizeof report,0},{5,sizeof packet,0},{9,sizeof packet,0}}, view;
    struct rdch_snapshot s = {0,0,RDCH_FN_PS2,0,0};
    unsigned marked, level, route;
    rdch_u32 n;
    b[0].data = desc;
    b[1].data = bind;
    b[2].data = report;
    b[3].data = b[4].data = packet;
    rdch_put32(bind + RDCH_SN_BIND_PAGE, 1);
    rdch_put32(bind + RDCH_SN_BIND_USAGE, 2);
    rdch_put32(bind + RDCH_SN_BIND_ID, 1);
    for (marked = 0; marked <= 1; ++marked) {
        rdch_put32(bind + RDCH_SN_BIND_FLAGS, marked ? RDCH_SN_BIND_KEYBOARD : 0);
        for (route = 0; route <= 1; ++route) {
            s.function = route ? RDCH_FN_SMBUS : RDCH_FN_PS2;
            for (level = 0; level <= 2; ++level) {
                s.level = level;
                n = export_answer(&s, b, 5);
                assert(exported_block(n, RDCH_SN_BINDING, &view));
                assert(exported_block(n, RDCH_SN_HID_REPORTS, &view) == (level == 2));
                assert(exported_block(n, RDCH_SN_PS2_PACKETS, &view) == (level == 2 && !marked && !route));
                assert(exported_block(n, RDCH_SN_SMB_REPORTS, &view) == (level == 2 && !marked && route));
            }
        }
    }
}

static void profile_review(void)
{
    rdch_u8 profile[RDCH_SN_PROFILE_SIZE] = {0};
    struct rdch_snapshot_block b = {RDCH_SN_PROFILE,sizeof profile,0}, view;
    struct rdch_snapshot s = {0,0,RDCH_FN_USB_TOUCH,0,0};
    unsigned level;
    rdch_u32 n;
    b.data = profile;
    rdch_put16(profile + RDCH_SN_PROF_VID, 0x1209);
    rdch_put16(profile + RDCH_SN_PROF_MI, 0xFFFF);
    profile[RDCH_SN_PROF_TRANSPORT] = 1;
    memcpy(profile + RDCH_SN_PROF_DECODER, "hid", 3);
    profile[RDCH_SN_PROF_START] = '-';
    memcpy(profile + RDCH_SN_PROF_SOURCE, "record 0015", 11);
    for (level = 0; level <= 2; ++level) {
        s.level = level;
        n = export_answer(&s, &b, 1);
        assert(exported_block(n, RDCH_SN_PROFILE, &view));
        assert(view.length == sizeof profile && !memcmp(view.data, profile, sizeof profile));
    }
    s.function = RDCH_FN_PS2;
    n = export_answer(&s, &b, 1);
    assert(!exported_block(n, RDCH_SN_PROFILE, &view));
    s.function = RDCH_FN_USB_TOUCH;
    profile[RDCH_SN_PROF_DECODER + 1] = 0x81;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    profile[RDCH_SN_PROF_DECODER + 1] = 'i';
    profile[RDCH_SN_PROF_START + RDCH_SN_PROF_TEXT - 1] = 'x';
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    profile[RDCH_SN_PROF_START + RDCH_SN_PROF_TEXT - 1] = 0;
    memset(profile + RDCH_SN_PROF_SOURCE, 'x', RDCH_SN_PROF_SOURCE_MAX);
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    memset(profile + RDCH_SN_PROF_SOURCE, 0, RDCH_SN_PROF_SOURCE_MAX);
    profile[RDCH_SN_PROF_FLAGS] = 0x80;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    profile[RDCH_SN_PROF_FLAGS] = 0;
    profile[RDCH_SN_PROF_NODE_CLASS] = 0xFF;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    profile[RDCH_SN_PROF_FLAGS] = RDCH_SN_PROF_F_CLASS;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) == RDCH_READ_OK);
    profile[RDCH_SN_PROF_NODE_MI] = 0xFF;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) == RDCH_READ_OK);
    profile[RDCH_SN_PROF_FLAGS] |= RDCH_SN_PROF_F_WHOLE;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    profile[RDCH_SN_PROF_NODE_MI] = 0;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) == RDCH_READ_OK);
    profile[RDCH_SN_PROF_FLAGS] |= RDCH_SN_PROF_F_NODE;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    profile[RDCH_SN_PROF_FLAGS] &= ~RDCH_SN_PROF_F_WHOLE;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) == RDCH_READ_OK);
    rdch_put16(profile + RDCH_SN_PROF_CLASS, 0x1FF);
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    rdch_put16(profile + RDCH_SN_PROF_CLASS, 0xFFFF);
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) == RDCH_READ_OK);
    rdch_put16(profile + RDCH_SN_PROF_MI, 0x100);
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    rdch_put16(profile + RDCH_SN_PROF_MI, 0xFFFE);
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) == RDCH_READ_OK);
    profile[RDCH_SN_PROF_FLAGS] = RDCH_SN_PROF_F_DEFAULT | RDCH_SN_PROF_F_CLASS;
    profile[RDCH_SN_PROF_TRANSPORT] = 4;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    profile[RDCH_SN_PROF_TRANSPORT] = 2;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) == RDCH_READ_OK);
    profile[RDCH_SN_PROF_FIRMWARE + 1] = 4;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
    profile[RDCH_SN_PROF_FIRMWARE] = 1;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) == RDCH_READ_OK);
    b.length--;
    assert(rdch_sn_block_read(&b, RDCH_SN_PROFILE) != RDCH_READ_OK);
}

static void serial_review(unsigned test)
{
    rdch_u8 identity[RDCH_SN_ID_ROUTE_DATA + 10 + RDCH_SN_ID_ACPI_SIZE] = {0};
    rdch_u8 serial[RDCH_SN_SERIAL_SIZE] = {0}, bind[RDCH_SN_BINDING_SIZE] = {0};
    rdch_u8 xfer[RDCH_SN_TRANSFER_SIZE] = {0}, report[] = {2,0,0,0,0x81,0x22};
    struct rdch_snapshot s = {0,0,RDCH_FN_SERIAL_TOUCH,0,2};
    struct rdch_snapshot_block b[] = {{10,sizeof identity,0},{18,sizeof xfer,0},
        {25,sizeof report,0},{19,sizeof serial,0},{17,sizeof bind,0}}, view, prepared[5];
    unsigned i, count, dropped, transfer, reports, other_blocks;
    rdch_u32 n;
    b[0].data = identity;
    b[1].data = xfer;
    b[2].data = report;
    b[3].data = serial;
    b[4].data = bind;
    rdch_put32(identity, RDCH_ROUTE_SERIAL);
    for (i = 0; i < 7; ++i) {
        if (test == 1 && i != 0) continue;
        if (test == 2 && i == 0) continue;
        s.level = i == 3 ? 1 : 2;
        s.function = i == 4 ? RDCH_FN_USB_TOUCH : RDCH_FN_SERIAL_TOUCH;
        report[0] = i == 5 ? 3 : 2;
        rdch_put32(identity, i == 6 ? RDCH_ROUTE_PS2 : RDCH_ROUTE_SERIAL);
        b[0].length = sizeof identity - (i == 6 ? 10 : 0);
        rdch_put32(bind + RDCH_SN_BIND_FLAGS, i == 2 ? RDCH_SN_BIND_KEYBOARD : 0);
        count = 4;
        if (i == 1) --count;
        if (i == 2) ++count;
        other_blocks = count - 2;
        transfer = i != 4 && i != 6;
        reports = i == 0;
        n = export_answer(&s, b, count);
        assert(exported_block(n, RDCH_SN_TRANSFER, &view) == (int)transfer);
        assert(exported_block(n, RDCH_SN_HID_REPORTS, &view) == (int)reports);
        memcpy(prepared, b, sizeof b);
        count = rdch_sn_prepare(&s, prepared, count, &dropped, &hid);
        assert(count == other_blocks + transfer + reports && !dropped);
    }
}

static void policy_review(unsigned test)
{
    rdch_u8 control[] = {5,1,9,2,0xa1,1,0x85,1,0x75,8,0x95,1,9,0x30,0x81,2,0xc0};
    rdch_u8 range[] = {5,1,9,2,0xa1,1,0x85,1,0x75,8,0x95,1,
        0x1b,0x30,0,1,0,0x2b,0x31,0,7,0,0x81,1,0xc0};
    rdch_u8 desc[RDCH_SN_DESC_DATA + sizeof range] = {0};
    rdch_u8 bind[RDCH_SN_BINDING_SIZE] = {0}, xfer[RDCH_SN_TRANSFER_SIZE] = {0};
    rdch_u8 report[] = {2,0,0,0,1,0x55};
    struct rdch_snapshot_block b[] = {{12,0,0},{17,sizeof bind,0},{18,sizeof xfer,0},
        {25,sizeof report,0}}, view;
    rdch_u32 n;
    unsigned policy;
    b[0].data = desc;
    b[1].data = bind;
    b[2].data = xfer;
    b[3].data = report;
    rdch_put32(bind + RDCH_SN_BIND_PAGE, 1);
    rdch_put32(bind + RDCH_SN_BIND_USAGE, 2);
    rdch_put32(bind + RDCH_SN_BIND_ID, 1);
    memcpy(desc + RDCH_SN_DESC_DATA, control, sizeof control);
    rdch_put32(desc, sizeof control);
    b[0].length = RDCH_SN_DESC_DATA + sizeof control;
    n = exported(b, 4);
    assert(exported_block(n, RDCH_SN_HID_REPORTS, &view));
    assert(exported_block(n, RDCH_SN_TRANSFER, &view));
    policy = export_work.hid.input_policy[1];
    if (test == 1 || test == 5 || test == 6) {
        control[13] = test == 1 ? 0xa0 : test == 5 ? 0x81 : 1;
        control[15] = 3;
        if (test == 6) {
            static const rdch_u8 consumer[] = {5,12,9,1,0x81,3,0xc0};
            memcpy(desc + RDCH_SN_DESC_DATA, control, 12);
            memcpy(desc + RDCH_SN_DESC_DATA + 12, consumer, sizeof consumer);
            rdch_put32(desc, 12 + sizeof consumer);
            b[0].length = RDCH_SN_DESC_DATA + 12 + sizeof consumer;
        }
    }
    else if (test == 2) {
        memcpy(desc + RDCH_SN_DESC_DATA, range, sizeof range);
        rdch_put32(desc, sizeof range);
        b[0].length = RDCH_SN_DESC_DATA + sizeof range;
    } else if (test == 3) {
        static const rdch_u8 keyboard[] = {5,1,9,6,0xa1,1,0x85,1,0x75,8,0x95,1,
            5,12,9,1,0x81,2,0xc0};
        memcpy(desc + RDCH_SN_DESC_DATA, keyboard, sizeof keyboard);
        rdch_put32(desc, sizeof keyboard);
        b[0].length = RDCH_SN_DESC_DATA + sizeof keyboard;
    } else {
        control[3] = 5;
        rdch_put32(bind + RDCH_SN_BIND_USAGE, 5);
    }
    if (test == 1 || test == 4 || test == 5)
        memcpy(desc + RDCH_SN_DESC_DATA, control, sizeof control);
    n = exported(b, 4);
    assert(!exported_block(n, RDCH_SN_HID_REPORTS, &view));
    if (test == 2) {
        /* The invalid range independently disqualifies capture. Check its policy too. */
        assert(export_work.hid.input_policy[1] != policy);
    }
    if (test == 3) assert(!exported_block(n, RDCH_SN_TRANSFER, &view));
    if (test == 4) assert(!export_work.hid.input_policy[1]);
}

static void vendor_review(void)
{
    rdch_u8 desc[RDCH_SN_DESC_DATA + sizeof p14s_descriptor + 3] = {0};
    rdch_u8 bind[RDCH_SN_BINDING_SIZE] = {0}, record[RDCH_SN_REPORT_DATA + 65] = {0};
    rdch_u8 *p = desc + RDCH_SN_DESC_DATA;
    struct rdch_snapshot_block b[] = {{12,RDCH_SN_DESC_DATA + sizeof p14s_descriptor,0},
        {17,sizeof bind,0},{25,0,0}}, view;
    static const rdch_u8 ids[] = {2,4};
    unsigned i, j, start, report_start, report_end, expected;
    rdch_u32 n;
    b[0].data = desc;
    b[1].data = bind;
    b[2].data = record;
    rdch_put32(bind + RDCH_SN_BIND_PAGE, 13);
    rdch_put32(bind + RDCH_SN_BIND_USAGE, 4);
    for (i = 0; i < sizeof ids; ++i) {
        rdch_put32(desc, sizeof p14s_descriptor);
        memcpy(p, p14s_descriptor, sizeof p14s_descriptor);
        for (j = 7; j + 1 < sizeof p14s_descriptor; ++j)
            if (p[j] == 0x85 && p[j + 1] == ids[i]) break;
        report_start = j;
        start = j - 7;
        for (; j < sizeof p14s_descriptor && p[j] != 0xc0; ++j) {}
        report_end = j;
        assert(report_end < sizeof p14s_descriptor && p[start] == 6 &&
               p[report_end - 4] == 9);
        expected = i == 0 ? 65 : 20;
        rdch_put32(bind + RDCH_SN_BIND_ID, ids[i]);
        rdch_put16(record, (rdch_u16)expected);
        record[RDCH_SN_REPORT_DATA] = ids[i];
        b[2].length = RDCH_SN_REPORT_DATA + expected;
        n = exported(b, 3);
        assert(!exported_block(n, RDCH_SN_HID_REPORTS, &view));

        /* Keep the P14s input fields and put them under a Touch Screen application. */
        p[start + 1] = 13; p[start + 2] = 0; p[start + 4] = 4;
        memmove(p + report_start + 3, p + report_start, report_end - report_start + 1);
        p[report_start] = 6;
        p[report_start + 1] = p14s_descriptor[start + 1];
        p[report_start + 2] = p14s_descriptor[start + 2];
        memmove(p, p + start, report_end - start + 4);
        b[0].length = RDCH_SN_DESC_DATA + report_end - start + 4;
        rdch_put32(desc, b[0].length - RDCH_SN_DESC_DATA);
        n = exported(b, 3);
        assert(!exported_block(n, RDCH_SN_HID_REPORTS, &view));
        p[8] = 1; p[9] = 0;
        p[b[0].length - RDCH_SN_DESC_DATA - 4] = 0x30;
        n = exported(b, 3);
        assert(exported_block(n, RDCH_SN_HID_REPORTS, &view));
        b[0].length = RDCH_SN_DESC_DATA + sizeof p14s_descriptor;
    }
}

static void sha_length_carry(void)
{
    struct rdch_sha256 hash;
    const rdch_u8 byte = 0;
    rdch_sha256_init(&hash);
    hash.bits_lo = 0xfffffff0UL;
    rdch_sha256_update(&hash, &byte, 1);
    assert(hash.bits_hi == 0 && hash.bits_lo == 0xfffffff8UL);
    rdch_sha256_update(&hash, &byte, 1);
    assert(hash.bits_hi == 1 && hash.bits_lo == 0);
}

static void boundary_review(unsigned test)
{
    rdch_u8 exact[] = {0xfe,1,0,0x55}, short_item[] = {0xfe,1,0};
    rdch_u8 refused[RDCH_SN_REF_BLOCKS + 2 * (RDCH_SN_BLOCK_SIZE + RDCH_SN_HID_DESC_SIZE)] = {0};
    rdch_u8 i2c[RDCH_SN_HID_DESC_SIZE] = {30,0,0,1};
    rdch_u8 inventory[8 + RDCH_SN_INVENTORY_ENTRY] = {0};
    struct rdch_snapshot s = {0,0,RDCH_FN_I2CHID,0,0};
    struct rdch_snapshot_block b = {11,sizeof i2c,0};
    unsigned n, dropped;
    rdch_u32 end;
    b.data = i2c;
    if (test == 1) {
        rdch_hid_dump(NULL, &hid, exact, sizeof exact);
        assert(hid.fault_at[RDCH_HID_TRUNCATED] == UINT_MAX);
        begin(sizeof output - 1);
        rdch_hid_dump(&out, &hid, short_item, sizeof short_item);
        assert(hid.fault_at[RDCH_HID_TRUNCATED] == 0);
    } else if (test == 2) {
        end = rdch_snapshot_write(src, sizeof src, &s, &b, 1);
        assert(end == RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + sizeof i2c);
        assert(rdch_sn_reserialize(&export_work, dst, end, src, end) == end);
        assert(!rdch_sn_reserialize(&export_work, dst, end - 1, src, end));
    } else if (test == 3) {
        n = rdch_sn_block_write(refused + RDCH_SN_REF_BLOCKS,
                                sizeof refused - RDCH_SN_REF_BLOCKS, &b);
        assert(n && rdch_sn_block_write(refused + RDCH_SN_REF_BLOCKS + n, n, &b) == n);
        b.type = RDCH_SN_REFUSED_START;
        b.data = refused;
        b.length = RDCH_SN_REF_BLOCKS + n;
        assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_OK);
        b.length += n;
        assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
    } else if (test == 4) {
        b.type = RDCH_SN_INVENTORY;
        b.data = inventory;
        b.length = sizeof inventory;
        rdch_put32(inventory, 1);
        rdch_put32(inventory + RDCH_SN_INV_ENTRIES + RDCH_SN_INV_ENTRY_PATH, RDCH_UNKNOWN);
        assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_OK);
        rdch_put32(inventory + RDCH_SN_INV_ENTRIES + RDCH_SN_INV_ENTRY_PATH, 0);
        assert(rdch_sn_block_read(&b, b.type) == RDCH_READ_INVALID);
    } else {
        b.type = RDCH_SN_HID_REPORTS;
        assert(rdch_sn_fit(&s, &b, 1, &dropped) == 0 && !dropped);
        assert(rdch_sn_fit(&s, &b, 0, &dropped) == 0 && !dropped);
        b.type = RDCH_SN_HID_DESC;
        b.length = RDCH_SN_MAX;
        assert(rdch_sn_fit(&s, &b, 1, &dropped) == RDCH_SN_FIT_ERROR && !dropped);
        b.length = RDCH_UNKNOWN;
        assert(rdch_sn_fit(&s, &b, 1, &dropped) == RDCH_SN_FIT_ERROR && !dropped);
    }
}

#include "exportcases.h"

static void export_privacy_boundaries(void)
{
    enum export_case test;
    unsigned n;
    for (test = EXPORT_KEYBOARD; test < EXPORT_CASES; ++test) {
        n = export_case_wire(src, sizeof src, test);
        assert(n > RDCH_SN_SIZE);
        n = rdch_sn_reserialize_level(&export_work, dst, sizeof dst, src, n, RDCH_LEVEL_NORMAL);
        assert(export_case_clean(dst, n, test));
    }
}

int main(int argc, char **argv)
{
    int update = argc == 2 && !strcmp(argv[1], "--update-golden");
    static const unsigned review[] = {2,3,4,6,7,8,10,13,14,16};
    unsigned i;
    if (argc == 2 && !update) {
        if (!strncmp(argv[1], "regression-", 11)) regression((unsigned)atoi(argv[1] + 11));
        else if (!strcmp(argv[1], "export-reports")) export_reports();
        else if (!strcmp(argv[1], "feature-gate")) feature_gate();
        else if (!strcmp(argv[1], "export-features")) export_features();
        else if (!strcmp(argv[1], "descriptors")) descriptor_validation();
        else if (!strcmp(argv[1], "records")) report_records();
        else if (!strcmp(argv[1], "usages")) usage_fields();
        else if (!strcmp(argv[1], "findings")) findings();
        else if (!strcmp(argv[1], "facts")) bound_facts();
        else if (!strcmp(argv[1], "usb")) usb_alternates();
        else if (!strcmp(argv[1], "fit")) fit_arithmetic();
        else if (!strncmp(argv[1], "config-review-", 14)) config_review((unsigned)atoi(argv[1] + 14));
        else if (!strcmp(argv[1], "short-config")) short_config(0);
        else if (!strcmp(argv[1], "short-config-nested")) short_config(1);
        else if (!strcmp(argv[1], "level-review")) level_review();
        else if (!strncmp(argv[1], "serial-review-", 14)) serial_review((unsigned)atoi(argv[1] + 14));
        else if (!strncmp(argv[1], "policy-review-", 14)) policy_review((unsigned)atoi(argv[1] + 14));
        else if (!strcmp(argv[1], "vendor-review")) vendor_review();
        else if (!strncmp(argv[1], "boundary-review-", 16)) boundary_review((unsigned)atoi(argv[1] + 16));
        else if (!strcmp(argv[1], "blocks")) blocks();
        else if (atoi(argv[1])) review_case((unsigned)atoi(argv[1]));
        else return 2;
        return 0;
    }
    for (i = 0; i < sizeof review / sizeof review[0]; ++i) review_case(review[i]);
    export_privacy_boundaries();
    usb_alternates();
    bound_facts();
    export_reports();
    feature_gate();
    export_features();
    descriptor_validation();
    report_records();
    usage_fields();
    for (i = 1; i <= 16; ++i) regression(i);
    golden("src/core/diag/test/golden/p14s.txt", p14s_descriptor,
           sizeof p14s_descriptor, 1, update);
    golden("src/core/diag/test/golden/cff3.txt", cff3_descriptor,
           sizeof cff3_descriptor, 0, update);
    privacy();
    findings();
    robustness();
    blocks();
    fit_arithmetic();
    fit_wire();
    sha("abc", 3, 1, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, 1,
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    sha("a", 1, 1000000UL, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    for (i = 1; i <= 8; ++i) config_review(i);
    short_config(0);
    short_config(1);
    level_review();
    profile_review();
    serial_review(1);
    serial_review(2);
    for (i = 1; i <= 6; ++i) policy_review(i);
    vendor_review();
    for (i = 1; i <= 5; ++i) boundary_review(i);
    sha_length_carry();
    puts("PASS report core");
    return 0;
}
