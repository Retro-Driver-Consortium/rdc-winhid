/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include "hidwalk.h"

typedef struct {
    unsigned Count;
    int Failed;
} OBSERVATION;

static void Observe(void *ctx, const HP_ITEM *it)
{
    OBSERVATION *seen = ctx;

    if (seen->Count == 0) {
        if (!it->AppExplicit || it->AppUsage != 0x00010002UL ||
            it->AppNo != 2 || it->Size != 256 || it->BitOff != 0)
            seen->Failed = 1;
    } else if (seen->Count == 1) {
        if (it->Size != 40 || it->BitOff != 256 || it->G->LogMin != -8)
            seen->Failed = 1;
    } else if (it->AppNo != 3 || it->AppExplicit || it->AppUsage) {
        seen->Failed = 1;
    }
    seen->Count++;
}

static void ObserveCapped(void *ctx, const HP_ITEM *it)
{
    OBSERVATION *seen = ctx;

    if (it->NUsages != 32 || UsageAt(it, 39) != 32) seen->Failed = 1;
    seen->Count++;
}

int main(void)
{
    static const wh_u8 desc[] = {
        0x05, 1, 0x09, 1, 0xA1, 0,        /* physical collection */
        0x09, 2, 0xA1, 1,                  /* nested Mouse application */
        0x76, 0, 1, 0x95, 1, 0x81, 1,     /* 256-bit padding */
        0x75, 40, 0x15, 0xFF,
        0xA4, 0x15, 0xFE, 0xA4, 0x15, 0xFD, 0xA4, 0x15, 0xFC,
        0xA4, 0x15, 0xFB, 0xA4, 0x15, 0xFA, 0xA4, 0x15, 0xF9,
        0xA4, 0x15, 0xF8, 0xA4, 0x15, 0xF7, 0xA4, 0x15, 0xF6,
        0xB4, 0xB4, 0x09, 0x30, 0x81, 6,
        0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xB4, 0xC0, 0x81, 1, 0xC0
    };
    static const wh_u8 raw[] = {0x78, 0x56, 0x34, 0x12, 0xFF};
    wh_u8 numbered[4 * 17 + 4], local[2 * 40 + 14], ids;
    HP_REPORT reports[HID_WALK_REPORTS];
    OBSERVATION seen = {0, 0};
    int count, i;
    unsigned pos = 0;

    if (HidWalk(desc, sizeof(desc), Observe, &seen, reports, &count, &ids) != HID_PARSE_OK ||
        seen.Failed || seen.Count != 3 || count != 1 || ids || reports[0].Bits[0] != 336 ||
        GetBits(raw, sizeof(raw), 0, 40) != 0x12345678UL) {
        fputs("Walker depth, collection or field width failed\n", stderr);
        return 1;
    }

    numbered[pos++] = 0x75;
    numbered[pos++] = 8;
    numbered[pos++] = 0x95;
    numbered[pos++] = 1;
    for (i = 1; i <= 17; i++) {
        numbered[pos++] = 0x85;
        numbered[pos++] = (wh_u8)(i == 17 ? 15 : i);
        numbered[pos++] = 0x81;
        numbered[pos++] = 2;
    }
    if (HidWalk(numbered, pos, NULL, NULL, reports, &count, &ids) != HID_WALK_ID_OVERFLOW ||
        !ids || count != HID_WALK_REPORTS || reports[15].Id != 15 ||
        reports[15].Bits[0] != 16) {
        fputs("Walker report index overflow failed\n", stderr);
        return 1;
    }
    seen.Count = 0;
    if (HidWalkBounded(desc, sizeof(desc), Observe, &seen, reports, &count, &ids) != HID_PARSE_OK ||
        seen.Failed || seen.Count != 3) {
        fputs("Bounded walker nesting or Push/Pop failed\n", stderr);
        return 1;
    }
    pos = 0;
    local[pos++] = 0x85;
    local[pos++] = 2;
    local[pos++] = 0x75;
    local[pos++] = 8;
    local[pos++] = 0x81;                  /* zero count */
    local[pos++] = 2;
    local[pos++] = 0x85;
    local[pos++] = 1;
    local[pos++] = 0x95;
    local[pos++] = 40;
    for (i = 1; i <= 40; i++) {
        local[pos++] = 0x09;
        local[pos++] = (wh_u8)i;
    }
    local[pos++] = 0x81;
    local[pos++] = 2;
    seen.Count = 0;
    if (HidWalkBounded(local, pos, ObserveCapped, &seen, reports, &count, &ids) != HID_PARSE_OK ||
        seen.Failed || seen.Count != 1 || count != 2 || reports[1].Id != 1 ||
        reports[1].Bits[0] != 320) {
        fputs("Bounded walker usage cap or empty-item skip failed\n", stderr);
        return 1;
    }
    if (GetBits(raw, 4, 32, 8) != 0 || GetBits(raw, 5, 32, 8) != 0xFF) {
        fputs("Bit reader used a byte beyond the received length\n", stderr);
        return 1;
    }
    if (GetBits(raw, 1, (hid_u32)-1, 2) != 0) {
        fputs("Bit offset wrapped\n", stderr);
        return 1;
    }
    puts("Walker bounds passed");
    return 0;
}
