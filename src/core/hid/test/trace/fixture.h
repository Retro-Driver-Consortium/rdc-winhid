/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>

static unsigned char Descriptor[8192];
static unsigned char Report[64];

static unsigned ReadBytes(unsigned char *buffer, unsigned capacity)
{
    unsigned len, i, value;

    if (scanf("%u", &len) != 1 || len > capacity) exit(2);
    for (i = 0; i < len; i++) {
        if (scanf("%x", &value) != 1 || value > 255) exit(2);
        buffer[i] = (unsigned char)value;
    }
    return len;
}

static void Bytes(const char *name, const unsigned char *buffer, unsigned len)
{
    unsigned i;

    printf("%s %u", name, len);
    for (i = 0; i < len; i++) printf(" %02x", buffer[i]);
    putchar('\n');
}
