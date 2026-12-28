/* tptest.c - DOS test program of the touchpad tests (tests/qemu/w3tp.py): what a DOS
 * program sees of the mouse through INT 33h (CTMOUSE or another DOS mouse driver) and of
 * the keyboard through INT 16h. It resets the mouse driver (INT 33h AX=0, as EDIT does) and
 * then for the number of seconds given on the command line writes to COM1:
 *   M x=<x> y=<y> b=<buttons> p=<left presses>/<right presses> r=<left releases>/<right releases>
 *       whenever one of them changes (positions in the driver's virtual screen),
 *   K <scan code> <character>   for every key read (INT 16h AH=10h).
 * "TPTEST-READY" at the start, "TPTEST-DONE" at the end.
 *
 * Built with OpenWatcom: wcl -q -bt=dos -ms tptest.c. Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#include <dos.h>
#include <conio.h>
#include <bios.h>
#include <stdio.h>
#include <stdlib.h>

static void com_puts(const char *s)
{
    while (*s) {
        unsigned n = 0;
        while (!(inp(0x3FD) & 0x20) && ++n) ;
        outp(0x3F8, *s++);
    }
}

static unsigned long ticks(void)
{
    return *(unsigned long far *)MK_FP(0x40, 0x6C);
}

int main(int argc, char **argv)
{
    union REGS r;
    char line[96];
    int secs = argc > 1 ? atoi(argv[1]) : 60;
    unsigned long end;
    int x = -1, y = -1, b = -1, pl = 0, pr = 0, rl = 0, rr = 0, opl = -1, opr = -1, orl = -1, orr = -1;
    outp(0x3FB, 0x80); outp(0x3F8, 1); outp(0x3F9, 0); outp(0x3FB, 0x03); outp(0x3FC, 0x03);
    r.x.ax = 0;
    int86(0x33, &r, &r);
    sprintf(line, "TPTEST mouse driver %s, %d buttons\r\n", r.x.ax == 0xFFFF ? "present" : "missing", r.x.bx);
    com_puts(line);
    r.x.ax = 1;                                 /* show the pointer */
    int86(0x33, &r, &r);
    com_puts("TPTEST-READY\r\n");
    end = ticks() + (unsigned long)secs * 182UL / 10UL;
    while (ticks() < end) {
        int nx, ny, nb;
        r.x.ax = 3;
        int86(0x33, &r, &r);
        nb = r.x.bx; nx = r.x.cx; ny = r.x.dx;
        r.x.ax = 5; r.x.bx = 0; int86(0x33, &r, &r); pl += r.x.bx;
        r.x.ax = 5; r.x.bx = 1; int86(0x33, &r, &r); pr += r.x.bx;
        r.x.ax = 6; r.x.bx = 0; int86(0x33, &r, &r); rl += r.x.bx;
        r.x.ax = 6; r.x.bx = 1; int86(0x33, &r, &r); rr += r.x.bx;
        if (nx != x || ny != y || nb != b || pl != opl || pr != opr || rl != orl || rr != orr) {
            x = nx; y = ny; b = nb; opl = pl; opr = pr; orl = rl; orr = rr;
            sprintf(line, "M x=%d y=%d b=%d p=%d/%d r=%d/%d\r\n", x, y, b, pl, pr, rl, rr);
            com_puts(line);
        }
        if (_bios_keybrd(_NKEYBRD_READY)) {
            unsigned k = _bios_keybrd(_NKEYBRD_READ);
            sprintf(line, "K %02x %02x\r\n", k >> 8, k & 0xFF);
            com_puts(line);
        }
        r.x.ax = 0x1680;                        /* idle */
        int86(0x2F, &r, &r);
    }
    r.x.ax = 2;
    int86(0x33, &r, &r);
    com_puts("TPTEST-DONE\r\n");
    return 0;
}
