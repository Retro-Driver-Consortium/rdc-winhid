/* SPDX-License-Identifier: GPL-2.0-or-later */
/* gateengine.h - a stand-in for the touch pad engine in the gate fixtures:
   the first contact moves the pointer by its steps, the pad's button presses. */
#ifndef GATEENGINE_H
#define GATEENGINE_H

volatile ULONG RdcSetSerial;             /* ptp.c counts the settings read again */

static PTP_OUT EngOut;
static void *EngCtx;
static LONG EngX, EngY;
static int EngDown;

void PtpInitPad(PTP_STATE *s, LONG a, LONG b, LONG c, LONG d, ULONG flags, PTP_OUT out, void *ctx)
{
    (void)s; (void)a; (void)b; (void)c; (void)d; (void)flags;
    EngOut = out;
    EngCtx = ctx;
    EngDown = 0;
}
void PtpPadResolution(PTP_STATE *s, LONG x, LONG y) { (void)s; (void)x; (void)y; }
void PtpFrame(PTP_STATE *s, const PTP_TOUCH *t, ULONG n, UCHAR buttons)
{
    (void)s;
    EngOut(EngCtx, buttons, n && EngDown ? t->X - EngX : 0, n && EngDown ? t->Y - EngY : 0, 0, 0);
    EngDown = n != 0;
    if (n) {
        EngX = t->X;
        EngY = t->Y;
    }
}
void PtpRelative(PTP_STATE *s, UCHAR b, LONG x, LONG y, SHORT w)
{ (void)s; (void)b; (void)x; (void)y; (void)w; }
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }
BOOLEAN PtpBusy(const PTP_STATE *s) { (void)s; return 0; }

#endif
