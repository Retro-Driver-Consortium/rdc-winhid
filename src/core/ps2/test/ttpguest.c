/* SPDX-License-Identifier: GPL-2.0-only */
/* The TrackPoint behind a touch pad, tpguest.c over a scripted pad (record
 * 0027, section 9). The wrapped packets follow Linux v6.12
 * drivers/input/mouse/synaptics.c, the guest's commands
 * drivers/input/mouse/trackpoint.c. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../ps2priv.h"
#include "../tpguest.h"

enum phase { IDLE, COMMAND, WRITE_LOC, WRITE_VALUE, TOGGLE_LOC, TOGGLE_MASK };

typedef struct _PAD {
    unsigned Sent;              /* every byte to the pad */
    UCHAR Byte, Last;           /* the sliced guest byte, and the command before an argument */
    UCHAR Out[256];
    unsigned Next, Ready;
    unsigned Guest;             /* guest bytes */
    unsigned CutFrom;           /* the guest is silent from this byte on, and still takes it */
    BOOLEAN Reports;            /* the pad reports a finger before each guest reply */
    UCHAR Reg[256], Location;
    enum phase Phase;
} PAD;

static ULONG Clock;

ULONG Ps2ProbeTimeMs(void) { return Clock; }

BOOLEAN Ps2Cmd(const PS2PAD_IO *Io, UCHAR C) { return Io->Send(Io->Ctx, C); }
BOOLEAN Ps2Arg(const PS2PAD_IO *Io, UCHAR C, UCHAR A) { return (BOOLEAN)(Ps2Cmd(Io, C) && Ps2Cmd(Io, A)); }
BOOLEAN Ps2Sliced(const PS2PAD_IO *Io, UCHAR C)
{
    int i;

    if (!Ps2Cmd(Io, 0xE6)) return FALSE;
    for (i = 6; i >= 0; i -= 2) if (!Ps2Arg(Io, 0xE8, (UCHAR)((C >> i) & 3))) return FALSE;
    return TRUE;
}

int UsbFormat(char *Buf, int Size, const char *Fmt, ...)
{
    (void)Fmt;
    if (Size > 0) Buf[0] = 0;
    return 0;
}

static void Put(PAD *P, const UCHAR *Bytes, unsigned Count)
{
    if (P->Next == P->Ready) P->Next = P->Ready = 0;
    if (P->Ready + Count > sizeof(P->Out)) return;
    memcpy(P->Out + P->Ready, Bytes, Count);
    P->Ready += Count;
}

static void Reply(PAD *P, UCHAR Byte)
{
    static const UCHAR Finger[] = { 0x90, 0x44, 0x30, 0xC0, 0x55, 0x66 };
    UCHAR frame[6] = { 0x84, 0, 0, 0xC4, 0, 0 };

    if (P->CutFrom && P->Guest >= P->CutFrom) return;
    if (P->Reports) Put(P, Finger, sizeof(Finger));
    frame[1] = Byte;
    Put(P, frame, sizeof(frame));
}

static void GuestByte(PAD *P, UCHAR Byte)
{
    ++P->Guest;
    switch (P->Phase) {
    case IDLE:
        if (Byte == 0xE1) { Reply(P, 0xFA); Reply(P, 1); Reply(P, 0x0E); return; }
        if (Byte == 0xE2) { P->Phase = COMMAND; break; }
        if (Byte == 0xF4) break;
        Reply(P, 0xFE);
        return;
    case COMMAND:
        P->Phase = Byte == 0x81 ? WRITE_LOC : Byte == 0x47 ? TOGGLE_LOC : IDLE;
        if (P->Phase == IDLE) { Reply(P, 0xFA); Reply(P, P->Reg[Byte]); return; }
        break;
    case WRITE_LOC:
    case TOGGLE_LOC:
        P->Location = Byte;
        P->Phase = P->Phase == WRITE_LOC ? WRITE_VALUE : TOGGLE_MASK;
        break;
    case WRITE_VALUE:
        P->Reg[P->Location] = Byte;
        P->Phase = IDLE;
        break;
    case TOGGLE_MASK:
        P->Reg[P->Location] ^= Byte;
        P->Phase = IDLE;
        break;
    }
    Reply(P, 0xFA);
}

static BOOLEAN Send(void *Ctx, UCHAR Byte)
{
    PAD *p = (PAD *)Ctx;

    ++p->Sent;
    if (p->Last == 0xE8) {
        p->Byte = (UCHAR)(p->Byte << 2 | Byte);
        p->Last = 0;
    } else if (p->Last == 0xF3) {
        if (Byte == 0x28) GuestByte(p, p->Byte);
        p->Last = 0;
    } else {
        p->Last = Byte;
    }
    return TRUE;
}

static int Read(void *Ctx, ULONG Ms)
{
    PAD *p = (PAD *)Ctx;

    if (p->Next == p->Ready) {
        Clock += Ms;
        return -1;
    }
    return p->Out[p->Next++];
}

static unsigned Checks, Failures;

static void Check(int Result, const char *Name)
{
    ++Checks;
    if (!Result) {
        ++Failures;
        printf("FAIL %s\n", Name);
    }
}

int main(void)
{
    PAD pad;
    PS2PAD p;
    PS2PAD_IO io;
    TP_SETTINGS s;
    TP_INFO guest;

    io.Ctx = &pad;
    io.Send = Send;
    io.Read = Read;
    memset(&s, 0, sizeof(s));
    TpSetting(&s, TP_SET_SPEED, 0x77, 0);

    memset(&p, 0, sizeof(p));
    p.Proto = PS2PAD_SYNAPTICS;
    p.Stick = 1;
    memset(&pad, 0, sizeof(pad));
    pad.Reg[TP_EXT_BTN] = 0x33;
    pad.Reg[TP_TOGGLE_SOURCE_TAG] = TP_MASK_SOURCE_TAG;
    pad.Reports = TRUE;
    Check(Ps2StickSetup(&p, &io, &s, &guest) && guest.Variant == TP_VARIANT_IBM && guest.Applied == 1 &&
          pad.Reg[TP_REG_SPEED] == 0x77 && pad.Reg[TP_TOGGLE_SOURCE_TAG] == 0 && p.GuestNamed,
          "the guest is set up between the pad's own reports");

    memset(&pad, 0, sizeof(pad));
    pad.CutFrom = 6;
    Check(!Ps2StickSetup(&p, &io, &s, &guest) && guest.Variant == TP_VARIANT_IBM,
          "a guest that stops answering gets no Enable");
    memset(&pad, 0, sizeof(pad));
    pad.CutFrom = 1;
    Check(Ps2StickSetup(&p, &io, &s, &guest) && guest.Variant == 0 && !p.GuestNamed,
          "no TrackPoint behind the port");

    p.Stick = 0;
    p.GuestNamed = 1;
    memset(&pad, 0, sizeof(pad));
    Check(Ps2StickSetup(&p, &io, &s, &guest) && pad.Sent == 0 && guest.Variant == 0 && !p.GuestNamed,
          "a pad without the port gets no byte");
    p.Proto = PS2PAD_ALPS;
    p.Ver = 2;
    p.Stick = 1;
    p.AFlags = 0xFFFF;
    memset(&pad, 0, sizeof(pad));
    Check(Ps2StickSetup(&p, &io, &s, &guest) && pad.Sent == 0 && guest.Variant == 0,
          "an ALPS v2 pad gets no byte: its pass-through mode leads to the glidepad");

    printf("RESULT ttpguest %s (%u checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
