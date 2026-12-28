/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "../../core/twcore.h"

/* HID 1.11 section 6.2.2: valid X/Y first, then large report items. */
#define PREFIX 0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, \
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x75, 8, 0x95, 2, 0x81, 2
static const tw_u8 large[] = {
    PREFIX, 0x75, 1, 0x96, 0, 4, 0x81, 1,
    0x06, 0, 0xFF, 0x09, 1, 0x75, 8, 0x96, 0, 1, 0xB1, 2, 0xC0
};
static const tw_u8 vendor[] = {
    PREFIX, 0x06, 0, 0xFF, 0x09, 1, 0x75, 1, 0x96, 1, 16, 0xB1, 2, 0xC0
};
static const tw_u8 maximum[] = {
    PREFIX, 0x06, 0, 0xFF, 0x19, 1, 0x2A, 0xFF, 0xFF,
    0x75, 1, 0x96, 0xFF, 0xFF, 0xB1, 2, 0xC0
};
static const tw_u8 count[] = {
    PREFIX, 0x97, 0xFF, 0xFF, 0xFF, 0xFF, 0x81, 1, 0xC0
};
static const tw_u8 total[] = {
    PREFIX, 0x76, 0x80, 0x00, 0x95, 255, 0x81, 1, 0x81, 1, 0x81, 1, 0xC0
};
static const tw_u8 product[] = {
    PREFIX, 0x77, 0, 0, 0, 0x80, 0x95, 2, 0x81, 1, 0xC0
};

/* Ignored item sizes do not constrain the touch engine's offset table. */
static const tw_u8 offsets[] = {
    PREFIX, 0x77, 0, 0, 0, 0x80, 0x95, 2, 0x91, 1,
    0x75, 1, 0x96, 0xF0, 0x7F, 0x81, 1,
    0x05, 0x0D, 0x19, 0x54, 0x29, 0x56, 0x95, 3, 0x81, 2, 0xC0
};
static const tw_u8 ranges[] = {
    /* A gapped Pen usage range puts Tip Switch at bit eight. */
    0x05, 0x0D, 0x09, 2, 0xA1, 1,
    0x19, 0x3A, 0x29, 0x42, 0x75, 1, 0x95, 9, 0x81, 2,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x75, 8, 0x95, 2, 0x81, 2, 0xC0,
    /* A repeated X inside a Finger collection uses the last occurrence. */
    0x05, 0x0D, 0x09, 4, 0xA1, 1, 0x09, 0x22, 0xA1, 2,
    0x05, 1, 0x09, 0x30, 0x75, 8, 0x95, 16, 0x81, 2,
    0x09, 0x31, 0x95, 1, 0x81, 2, 0xC0, 0xC0,
    /* Extra mouse buttons take space before the relative axes. */
    0x05, 1, 0x09, 2, 0xA1, 1,
    0x05, 9, 0x19, 1, 0x29, 5, 0x75, 1, 0x95, 5, 0x81, 2,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x75, 8, 0x95, 2, 0x81, 6, 0xC0
};

/* A Windows 8 finger with two X and two Y items: the touch point, then the contact region. */
static const tw_u8 pairs[] = {
    0x05, 0x0D, 0x09, 4, 0xA1, 1, 0x09, 0x22, 0xA1, 2,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x75, 8, 0x95, 2, 0x81, 2,
    0x09, 0x30, 0x09, 0x31, 0x81, 2, 0xC0, 0xC0
};

/* The same pair listed twice in ONE item (X, Y, X, Y with count 4). */
static const tw_u8 pairs1[] = {
    0x05, 0x0D, 0x09, 4, 0xA1, 1, 0x09, 0x22, 0xA1, 2,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x09, 0x30, 0x09, 0x31, 0x75, 8, 0x95, 4, 0x81, 2, 0xC0, 0xC0
};

/* A listed X, Y, X with count 5: the count repeats of X must not replace the listed X. */
static const tw_u8 pairs2[] = {
    0x05, 0x0D, 0x09, 4, 0xA1, 1, 0x09, 0x22, 0xA1, 2,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x09, 0x30, 0x75, 8, 0x95, 5, 0x81, 2, 0xC0, 0xC0
};

int main(int argc, char **argv)
{
    struct tw_hid h;
    int n;
    if (argc != 2) return 2;
    if (!strcmp(argv[1], "large")) {
        n = tw_hid_parse(&h, large, sizeof(large));
        if (n != 1 || h.d[0].inbits != 1040 || tw_hid_feature_len(&h, 0) != 256) {
            fprintf(stderr, "FAIL parser rejected or misread valid large counts\n");
            return 1;
        }
        puts("PASS parser accepts 1024 x 1-bit Input and 256 x 8-bit Feature");
        return 0;
    }
    if (!strcmp(argv[1], "vendor")) {
        n = tw_hid_parse(&h, vendor, sizeof(vendor));
        if (n != 1 || h.feat_bits[0] != 4097 || tw_hid_feature_len(&h, 0) != 513) {
            fprintf(stderr, "FAIL parser rejected or misread 4097-bit Feature\n");
            return 1;
        }
        puts("PASS parser accepts 4097 x 1-bit vendor Feature");
        return 0;
    }
    if (!strcmp(argv[1], "maximum")) {
        n = tw_hid_parse(&h, maximum, sizeof(maximum));
        if (n != 1 || h.feat_bits[0] != 65535U || tw_hid_feature_len(&h, 0) != 8192) {
            fprintf(stderr, "FAIL parser rejected or misread 65535-bit Feature\n");
            return 1;
        }
        puts("PASS parser accepts 65535 x 1-bit vendor Feature");
        return 0;
    }
    if (!strcmp(argv[1], "offsets")) {
        n = tw_hid_parse(&h, offsets, sizeof(offsets));
        if (n != 1 || h.d[0].inbits != 32771U || h.d[0].count.off != -1 ||
            h.d[0].scan.off != -1 || h.d[0].s[0].y.off != 8) {
            fprintf(stderr, "FAIL field offsets above 32767 or untracked output\n");
            return 1;
        }
        puts("PASS oversized offsets are skipped and tracked lengths are preserved");
        return 0;
    }
    if (!strcmp(argv[1], "ranges")) {
        n = tw_hid_parse(&h, ranges, sizeof(ranges));
        if (n != 3 || h.d[0].s[0].tip.off != 8 ||
            h.d[1].nslots != 1 || h.d[1].s[0].x.off != 120 ||
            h.d[1].s[0].y.off != 128 || h.d[2].btn[0].off != 0 ||
            h.d[2].btn[1].off != 1 || h.d[2].btn[2].off != 2 ||
            h.d[2].s[0].x.off != 5 || h.d[2].s[0].y.off != 13 || !h.d[2].rel) {
            fprintf(stderr, "FAIL gapped usage, repeated Finger field or mouse buttons\n");
            return 1;
        }
        puts("PASS usage gaps, repeated Finger fields and mouse button ranges");
        return 0;
    }
    if (!strcmp(argv[1], "pairs")) {
        n = tw_hid_parse(&h, pairs, sizeof(pairs));
        if (n != 1 || h.d[0].s[0].x.off != 0 || h.d[0].s[0].y.off != 8) {
            fprintf(stderr, "FAIL a later X/Y pair replaced the finger's touch point\n");
            return 1;
        }
        puts("PASS the first X and Y of a finger are its position");
        return 0;
    }
    if (!strcmp(argv[1], "pairs1")) {
        n = tw_hid_parse(&h, pairs1, sizeof(pairs1));
        if (n != 1 || h.d[0].s[0].x.off != 0 || h.d[0].s[0].y.off != 8) {
            fprintf(stderr, "FAIL a second pair in one item replaced the finger's touch point\n");
            return 1;
        }
        puts("PASS the first pair of one item is the finger position");
        return 0;
    }
    if (!strcmp(argv[1], "pairs2")) {
        n = tw_hid_parse(&h, pairs2, sizeof(pairs2));
        if (n != 1 || h.d[0].s[0].x.off != 0 || h.d[0].s[0].y.off != 8) {
            fprintf(stderr, "FAIL a count repeat replaced a listed usage's field\n");
            return 1;
        }
        puts("PASS count repeats do not replace a listed usage");
        return 0;
    }
    if (!strcmp(argv[1], "count")) n = tw_hid_parse(&h, count, sizeof(count));
    else if (!strcmp(argv[1], "total")) n = tw_hid_parse(&h, total, sizeof(total));
    else if (!strcmp(argv[1], "product")) n = tw_hid_parse(&h, product, sizeof(product));
    else return 2;
    if (n != 0) {
        fprintf(stderr, "FAIL parser accepted invalid %s\n", argv[1]);
        return 1;
    }
    printf("PASS parser rejects invalid %s\n", argv[1]);
    return 0;
}
