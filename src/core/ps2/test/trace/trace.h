/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PS2_TRACE_H
#define PS2_TRACE_H

#include <stdio.h>

#ifdef PS2_TRACE_DDK
/* Load the platform header with DDK types before enabling the engine stub. */
#include "winusbnt.h"
#define USB_HARNESS
#endif

#ifdef USB_HARNESS
int UsbFormat(char *buffer, int size, const char *format, ...);
#endif

#define TRACE_POINTER(route, dx, dy, wheel, pan, buttons) \
    printf("%s dx=%d dy=%d wheel=%d pan=%d buttons=%d\n", \
           route, dx, dy, wheel, pan, buttons)

static __inline void trace_reply(const char *event, int byte, unsigned time)
{
    if (byte < 0)
        printf("%s timeout time=%u\n", event, time);
    else
        printf("%s %02X time=%u\n", event, (unsigned)byte, time);
}

static __inline void trace_bytes(const unsigned char *data, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; i++) printf(" %02X", data[i]);
    putchar('\n');
}

#endif
