/* SPDX-License-Identifier: GPL-2.0-only */
/* ELAN v3/v4 stick payload from elan.c (after Linux elantech.c). */
#ifndef RDC_ELAN_STICK_H
#define RDC_ELAN_STICK_H

static int ElanStickMotion(const unsigned char *p, int *x, int *y)
{
    unsigned long signature = (unsigned long)(p[0] & 0xF8) |
                              ((unsigned long)p[1] << 8) |
                              ((unsigned long)p[2] << 16) |
                              ((unsigned long)p[3] << 24);

    switch (signature) {
    case 0x06000030UL:
    case 0x16008020UL:
    case 0x26800010UL:
    case 0x36808000UL:
        break;
    default:
        return 0;
    }
    if (p[4] == 0x80 || p[5] == 0x80 ||
        (p[1] >> 7) == (p[4] >> 7) || (p[2] >> 7) == (p[5] >> 7))
        return 0;                           /* misreported coordinates */
    *x = (int)p[4] - ((p[1] ^ 0x80) << 1);
    *y = ((p[2] ^ 0x80) << 1) - (int)p[5];
    return 1;
}

#endif
