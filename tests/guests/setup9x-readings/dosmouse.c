/* SPDX-License-Identifier: GPL-2.0-or-later
   What a DOS box's INT 33h says: whether a mouse is there, then its position
   every half second for ten seconds. Built as a DOS program. */
#include <dos.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    union REGS r;
    FILE *out = fopen(argc > 1 ? argv[1] : "C:\\E0\\DOS.LOG", "w");
    FILE *ready = fopen("C:\\E0\\DOS.RDY", "w");
    int i;

    if (!out || !ready) return 1;
    fclose(ready);
    r.w.ax = 0;
    int86(0x33, &r, &r);
    fprintf(out, "reset %04X buttons %u\n", r.w.ax, r.w.bx);
    r.w.ax = 4;
    r.w.cx = 320;
    r.w.dx = 100;
    int86(0x33, &r, &r);
    for (i = 0; i < 20; i++) {
        delay(500);
        r.w.ax = 3;
        int86(0x33, &r, &r);
        fprintf(out, "at %u %u buttons %u\n", r.w.cx, r.w.dx, r.w.bx);
    }
    fclose(out);
    return 0;
}
