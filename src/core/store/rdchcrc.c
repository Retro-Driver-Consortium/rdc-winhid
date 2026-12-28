/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchcrc.h"

/* Record 0013 section 7.2. Four reflected bits per lookup keep the
 * table small for resident code.
 */
static const rdch_u32 crc_nibble[16] = {
    0x00000000UL, 0x1db71064UL, 0x3b6e20c8UL, 0x26d930acUL,
    0x76dc4190UL, 0x6b6b51f4UL, 0x4db26158UL, 0x5005713cUL,
    0xedb88320UL, 0xf00f9344UL, 0xd6d6a3e8UL, 0xcb61b38cUL,
    0x9b64c2b0UL, 0x86d3d2d4UL, 0xa00ae278UL, 0xbdbdf21cUL
};

rdch_u32 rdch_crc32(rdch_u32 crc, const void *data, rdch_u32 len)
{
    const rdch_u8 *bytes = (const rdch_u8 *)data;

    crc ^= 0xffffffffUL;
    while (len != 0) {
        crc ^= *bytes++;
        crc = (crc >> 4) ^ crc_nibble[crc & 15U];
        crc = (crc >> 4) ^ crc_nibble[crc & 15U];
        --len;
    }
    return crc ^ 0xffffffffUL;
}
