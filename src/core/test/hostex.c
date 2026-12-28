/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * hostex.c - the smallest host of the touch pad engine (src/core/engine/dos9x/ptp.c):
 * a report descriptor and a trace of input reports go in, pointer events come out.
 * scripts/check_core.py builds and runs it and compares what it prints with hostex.txt:
 *
 *     hostex hostex-trace.txt
 *
 * A trace line is a time in milliseconds and the bytes of one report, in hexadecimal,
 * the report ID first. The pad is the simulated one of ../usbpad/test/padrd.h; a real
 * host takes the descriptor and the reports from its transport, and first sends the
 * feature reports ptp_feature() gives, which put a real pad in touch pad mode.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "usb.h"
#include "../usbpad/test/padrd.h"

/* ---- what the host provides ---- */

static u32 now;

u32 plat_ms(void) { return now; }

/* one thread here: nothing to keep out */
u32 irq_save(void) { return 0; }
void irq_restore(u32 flags) { (void)flags; }

void plat_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    printf("%5lu ms  move %4d %4d  wheel %2d %2d  buttons %d\n", now, dx, dy, dz, dw, buttons);
}

int ksnprintf(char *out, size_t size, const char *format, ...)
{
    va_list list;
    int n;
    va_start(list, format);
    n = _vsnprintf(out, size, format, list);
    va_end(list);
    return n;
}

/* ---- the program ---- */

int main(int argc, char **argv)
{
    struct ptp *pad;
    FILE *trace;
    char line[256];

    if (argc != 2 || (trace = fopen(argv[1], "r")) == NULL) {
        printf("usage: hostex TRACE\n");
        return 2;
    }
    pad = ptp_new(PadDesc, sizeof(PadDesc));
    if (pad == NULL) {
        printf("the descriptor is not a touch pad\n");
        fclose(trace);
        return 1;
    }
    while (fgets(line, sizeof(line), trace) != NULL) {
        u8 report[64];
        int length = 0;
        char *p = line, *end;
        unsigned long stamp;

        if (line[0] == '#' || line[0] == '\n') continue;
        stamp = strtoul(p, &end, 10);
        /* time passes: the engine's timers, every 10 ms */
        while (now + 10 <= stamp) {
            now += 10;
            ptp_tick();
        }
        now = stamp;
        for (p = end; length < (int)sizeof(report); p = end) {
            unsigned long byte = strtoul(p, &end, 16);
            if (end == p) break;
            report[length++] = (u8)byte;
        }
        ptp_input(pad, report, length);
    }
    fclose(trace);
    ptp_free(pad);
    return 0;
}
