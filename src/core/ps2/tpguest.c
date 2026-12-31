/* SPDX-License-Identifier: GPL-2.0-only */
/* The pass-through route of Linux v6.12 drivers/input/mouse/synaptics.c: the
 * guest behind wrapped packets. The DOS and 9x adapter has its own copy in
 * ps2tp.c. The pad's own reports read meanwhile are dropped here: each carries
 * the whole state of the pad and its buttons, and the decoder behind them has
 * just been set up empty, so no press or release depends on them.
 * The ALPS v2 pass-through mode is no such route: Linux's alps.c sends the
 * glidepad's tapping and absolute mode commands through it, so a register
 * write there would reach the glidepad and not the stick. */
#include "ps2priv.h"
#include "tpguest.h"

typedef struct {
    const PS2PAD_IO *Port;
    unsigned Count;
    UCHAR Frame[6];
} SYN_GUEST;

/* Synaptics PS/2 TouchPad Interfacing Guide, Pass-Through: a guest byte is
 * byte 1 of a six-byte W=3 packet. */
static int SynGuestRead(void *Ctx, ULONG Ms)
{
    SYN_GUEST *g = (SYN_GUEST *)Ctx;
    UCHAR *frame = g->Frame;
    ULONG start = Ps2ProbeTimeMs();
    unsigned scanned, n;

    for (scanned = 0; scanned < 24; scanned++) {
        ULONG elapsed = Ps2ProbeTimeMs() - start;
        int b;

        if (elapsed >= Ms || (b = g->Port->Read(g->Port->Ctx, Ms - elapsed)) < 0) return -1;
        frame[g->Count++] = (UCHAR)b;
        while (g->Count && ((frame[0] & 0xC0) != 0x80 ||
               (g->Count >= 4 && (frame[3] & 0xC0) != 0xC0))) {
            g->Count--;
            for (n = 0; n < g->Count; n++) frame[n] = frame[n + 1];
        }
        if (g->Count != 6) continue;
        g->Count = 0;
        if ((frame[0] & 0xFC) == 0x84 && (frame[3] & 0xCC) == 0xC4) return frame[1];
    }
    return -1;
}

static BOOLEAN SynGuestSend(void *Ctx, UCHAR Byte)
{
    SYN_GUEST *g = (SYN_GUEST *)Ctx;
    unsigned tries;
    int reply;

    for (tries = 0; tries < 3; tries++) {
        if (!Ps2Sliced(g->Port, Byte) || !Ps2Arg(g->Port, 0xF3, 0x28)) return FALSE;
        reply = SynGuestRead(g, 50);
        if (reply == 0xFA) return TRUE;
        if (reply != 0xFE) break;
    }
    return FALSE;
}

BOOLEAN Ps2StickSetup(PS2PAD *P, const PS2PAD_IO *Io, const TP_SETTINGS *Settings,
                      TP_INFO *Guest)
{
    Guest->Variant = 0;
#ifndef PS2_DOS9X
    P->GuestNamed = 0;
#endif
    if (P->Proto == PS2PAD_SYNAPTICS && P->Stick) {
        SYN_GUEST g;
        PS2PAD_IO guest;

        g.Port = Io;
        g.Count = 0;
        guest.Ctx = &g;
        guest.Send = SynGuestSend;
        guest.Read = SynGuestRead;
        if (TpDetectRoute(TP_SYNAPTICS_PASS, NULL, &guest, 0, Guest)) {
#ifndef PS2_DOS9X
            P->GuestNamed = 1;
#endif
            (void)TpStart(&guest, Guest, Settings);
        }
        return (BOOLEAN)!(Guest->Start & TP_START_LOST);
    }
    return TRUE;
}
