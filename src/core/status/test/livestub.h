/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The live data core for a fixture that includes a driver's source, and what
 * hidin.c and ptp.c would give for it. After the driver's source. */
#ifndef LIVESTUB_H
#define LIVESTUB_H

#define zero live_zero
#define put16 live_put16
#define put32 live_put32
#define get16 live_get16
#define get32 live_get32
#define add live_add
#include "rdchlive.c"
#undef zero
#undef put16
#undef put32
#undef get16
#undef get32
#undef add

static void *LiveHandle;                /* of the last call of each */
static ULONG LiveFingers, LiveTouchCalls;
static BOOLEAN LiveTouched;

void HidExtLiveTouch(void *Handle, ULONG Fingers)
{
    LiveHandle = Handle;
    LiveFingers = Fingers;
    ++LiveTouchCalls;
}

static LONG LiveStickX, LiveStickY;
static UCHAR LiveStickButtons, LiveStickMiddle;

void HidExtLiveStick(void *Handle, UCHAR Buttons, LONG Dx, LONG Dy)
{
    if (!Handle) return;
    LiveStickX += Dx;
    LiveStickY += Dy;
    LiveStickMiddle |= (UCHAR)(Buttons & 4);
    LiveStickButtons = Buttons;
}

void HidExtLiveFill(void *Handle, struct rdch_live_row *Row, ULONG Now)
{
    LiveHandle = Handle;
    Row->events = Now;
}

#ifdef LIVESTUB_HID
void HidExtLiveScreen(void *Handle, struct rdch_live_row *Row, BOOLEAN Active, ULONG Now)
{
    LiveHandle = Handle;
    LiveTouched = Active;
    Row->events = Now;
}

ULONG HidLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now)
{
    (void)Rows; (void)Max; (void)Now;
    return 0;
}
#endif

#ifndef LIVESTUB_PTP
void PtpLive(const PTP_STATE *S, struct rdch_live_row *Row, BOOLEAN Touched)
{
    LiveTouched = Touched;
    Row->x_max = S->MaxX;
}
#endif

#endif
