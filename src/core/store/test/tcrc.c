/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include "rdchcrc.h"

static void check(int ok, const char *name)
{
    if (!ok) {
        fprintf(stderr, "FAIL CRC: %s\n", name);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    static const char digits[] = "123456789";
    static const rdch_u8 high[] = { 0x80, 0xff, 0x00, 0x7f };
    rdch_u32 crc;
    unsigned split;

    check(sizeof(rdch_u8) == 1 && sizeof(rdch_u16) == 2 &&
          sizeof(rdch_u32) == 4 && sizeof(rdch_i32) == 4,
          "storage widths");
    check(((rdch_u32)1 << 31) == 0x80000000UL && (rdch_i32)-1 < 0,
          "wide shifts and signed word");
    crc = rdch_crc32(0, digits, 9);
    check(crc == 0xcbf43926UL, "known answer");
    for (split = 0; split <= 9; ++split)
        check(rdch_crc32(rdch_crc32(0, digits, split), digits + split,
                         9 - split) == crc, "split update");
    check(rdch_crc32(0, 0, 0) == 0, "empty input");
    check(rdch_crc32(crc, 0, 0) == crc, "empty continuation");
    check(rdch_crc32(0, high, sizeof(high)) == 0xb23f3167UL,
          "unsigned octets");
    puts("PASS CRC");
    return EXIT_SUCCESS;
}
