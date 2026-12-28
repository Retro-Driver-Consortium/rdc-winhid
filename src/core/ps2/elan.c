/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * elan.c - native protocols of PS/2 touch pads, after Linux
 * (drivers/input/mouse/synaptics.c, elantech.c, alps.c, psmouse-base.c):
 *
 *   Synaptics  identify / model / capabilities / extended capability
 *              queries, absolute mode with W mode (finger count, palm width),
 *              advanced gesture mode (a second contact: semi-mt, or the real
 *              position on image sensors), ClickPads, the pass-through port
 *              (trackpoint), stick buttons wired to the pad
 *   Elantech   hardware versions 1 (elan_v1.c), 2 (semi-mt), 3 (two
 *              contacts, head / tail packets) and 4 (five contacts,
 *              status / head / motion packets), ClickPads ("buttonpads"),
 *              trackpoint packets
 *   ALPS       v2 (one contact), v3 (Pinnacle, Rushmore) and v5 (Dolphin)
 *              with two-finger bitmap packets (semi-mt), v7 (two contacts,
 *              button pads), trackstick packets, bare PS/2
 *              packets of a v2 DualPoint stick or an external mouse
 *
 * Detection order as in psmouse-base.c: Synaptics, ALPS, Elantech.  Other
 * pads are in the files of record 0027.
 *
 * Contacts go to the touch pad engine (ptp.c: pointer, taps, two finger and
 * edge scrolling, ClickPad buttons); trackpoint motion is relative, the
 * middle button with motion scrolls, a middle press without motion clicks.
 *
 * Detection may run at the interrupt level of the controller (the Windows
 * 2000 / XP filter): nothing here logs or allocates; what was found is in
 * P->Info for the caller's log.
 */
#include "ps2priv.h"
#include "elan-stick.h"

/* ------------------------------------------------------------------ */
/* Elantech                                                           */
/* ------------------------------------------------------------------ */
/* v1 and v2 use sliced queries, v3 and v4 use the F8 prefix. */
static BOOLEAN ElanQuery(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Q, UCHAR *R)
{
    BOOLEAN prefix = P->Ver >= 3 ? Ps2Arg(Io, 0xF8, Q) : Ps2Sliced(Io, Q);

    if (!prefix || !Ps2ReadStatus(P, Io, R)) return FALSE;
#ifdef PS2_DOS9X
    if (P->Ver >= 3) Ps2DosQuery(2, Q, R);
    else Ps2DosSynQuery(Q, R);
#endif
    return TRUE;
}

/* Q(03) and Q(04) are optional on v4 (D-PS-19, D-PS-22). An acknowledged
   reply cut short owns its tail: a sleepable owner waits the D-PS-23
   interval and reads the tail before any further command. A completed
   reply is used. A tail that does not arrive keeps the debt, and detection
   stops for the owner's rollback. */
static BOOLEAN ElanOptionalQuery(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Q, UCHAR *R)
{
    wh_s32 status = P->Probe.status;
    wh_u8 uncertain = P->Probe.route_uncertain;
    UCHAR used;

    if (ElanQuery(P, Io, Q, R)) return TRUE;
    if (!P->Probe.reply_missing || P->Probe.reply_missing > 3 ||
        wh_stall_us(PS2PAD_AUX_PORT, 10000) != WH_OK) return FALSE;
    for (used = (UCHAR)(3 - P->Probe.reply_missing); used < 3; used++) {
        if (wh_ps2_read(Io, 1, R + used) != WH_OK) break;
    }
    P->Probe.reply_missing = (wh_u8)(3 - used);
    if (used < 3) return FALSE;
    P->Probe.route_uncertain = uncertain;
    P->Probe.status = status;
#ifdef PS2_DOS9X
    Ps2DosQuery(2, Q, R);
#endif
    return TRUE;
}

BOOLEAN Ps2ElanWrite(const PS2PAD *P, const PS2PAD_IO *Io, UCHAR Reg, UCHAR Val)
{
    switch (P->Ver) {
    case 2:
        return (BOOLEAN)(Ps2Arg(Io, 0xF8, 0x11) && Ps2Arg(Io, 0xF8, Reg) && Ps2Arg(Io, 0xF8, Val) && Ps2Cmd(Io, 0xE6));
    case 3:
        return (BOOLEAN)(Ps2Arg(Io, 0xF8, 0x00) && Ps2Arg(Io, 0xF8, Reg) && Ps2Arg(Io, 0xF8, Val) && Ps2Cmd(Io, 0xE6));
    case 4:
        return (BOOLEAN)(Ps2Arg(Io, 0xF8, 0x00) && Ps2Arg(Io, 0xF8, Reg) && Ps2Arg(Io, 0xF8, 0x00) && Ps2Arg(Io, 0xF8, Val) &&
                         Ps2Cmd(Io, 0xE6));
    }
    return FALSE;
}

static BOOLEAN ElanReady(PS2PAD *P, const PS2PAD_IO *Io)
{
    UCHAR r[3];
    unsigned try, used;

    for (try = 0; try < 6; try++) {
        used = 3;
        if (Ps2Arg(Io, 0xF8, (UCHAR)(P->Ver == 2 ? 0x10 : 0x00)) &&
            Ps2Arg(Io, 0xF8, 0x10) && Ps2Cmd(Io, 0xE9)) {
            for (used = 0; used < 3; used++) {
                if (wh_ps2_read(Io, 50, r + used) != WH_OK) break;
            }
            if (used == 3) {
#ifdef PS2_DOS9X
                Ps2DosQuery(3, 0x10, r);
#endif
                return TRUE;
            }
        }
        if (try < 5 && wh_stall_us(PS2PAD_AUX_PORT, 10000) != WH_OK) {
            if (used == 3) return TRUE;
        } else {
            /* Only an acknowledged status query can have trailing reply bytes. */
            for (; used < 3; used++) {
                if (wh_ps2_read(Io, 1, r + used) != WH_OK) break;
            }
        }
        if (used < 3) {
            /* Do not start a command while the acknowledged status reply owns bytes. */
            P->Probe.reply_missing = (wh_u8)(3 - used);
            P->Probe.route_uncertain = 1;
            P->Probe.status = WH_PENDING;
            return FALSE;
        }
    }
    return TRUE;
}

static BOOLEAN ElanSignature(const UCHAR *R)
{
    static const UCHAR rates[] = { 200, 100, 80, 60, 40, 20, 10 };
    int i;

    if (R[0] == 0) return FALSE;
    if (R[1] == 0) return TRUE;
    if ((R[0] & 0x0F) >= 0x06 && (R[1] & 0xAF) == 0x0F && R[2] < 40) return TRUE;
    for (i = 0; i < (int)sizeof(rates); i++) {
        if (R[2] == rates[i]) return FALSE;
    }
    return TRUE;
}

static LONG ElanResolution(UCHAR V)
{
    return ((LONG)V * 10 + 790) * 10 / 254;
}

/* Linux elantech_query_info: has_middle_button. Byte 0 bit 2 is a constant 1
   in v2 packets, v3 head and tail packets and most v4 packets, so on every
   other pad Linux drops the middle button that it would report. */
static BOOLEAN ElanHasMiddle(const PS2PAD *P)
{
    WH_PS2_IDENTITY id;

    if ((P->Fw & 0x0F2000UL) == 0x0F2000UL && (P->Fw & 0xFF) && !(P->Fw & 0x001000)) return TRUE;
    UsbMemSet(&id, 0, sizeof(id));
    return (BOOLEAN)(wh_ps2_identity(PS2PAD_AUX_PORT, &id) == WH_OK && Ps2TextHolds(id.manufacturer, "FUJITSU") &&
                     (Ps2TextHolds(id.product, "CELSIUS H730") || Ps2TextHolds(id.product, "CELSIUS H760") ||
                      Ps2TextHolds(id.product, "CELSIUS H780")));
}

#if PS2_FAM_ELAN_V1
static int ElanV1(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    P->Probe.status = WH_IO;
    if (!ElanQuery(P, Io, 0x02, P->ECap) || !Ps2ElanV1Setup(P, Io)) {
        UsbFormat(P->Info, sizeof(P->Info), "Elantech v1 (firmware %06x): set-up failed, relative mode", P->Fw);
        return PS2PAD_NONE;
    }
#ifndef PS2_DOS9X
    UsbFormat(P->Info, sizeof(P->Info), "Elantech v1, firmware %06x, caps %02x %02x %02x, x %d..%d y %d..%d",
           P->Fw, P->ECap[0], P->ECap[1], P->ECap[2], P->MinX, P->MaxX, P->MinY, P->MaxY);
    Ps2PadName(P, "Elantech v1");
#endif
    P->Proto = PS2PAD_ELANTECH;
    Ps2PadStart(P, 0, Out, Ctx);
    P->PktSize = 4;
    return P->Proto;
}
#endif

int Ps2Elantech(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    UCHAR r[3];
    ULONG flags = 0;

    P->CompanionAddress = 0;

#ifndef PS2_DOS9X
    Ps2Cmd(Io, 0xF6);
    if (!Ps2Cmd(Io, 0xF5)) return PS2PAD_NONE;
#endif
    if (!Ps2Cmd(Io, 0xE6) || !Ps2Cmd(Io, 0xE6) || !Ps2Cmd(Io, 0xE6) || !Ps2ReadStatus(P, Io, r)) {
        return PS2PAD_NONE;
    }
    if (r[0] != 0x3C || r[1] != 0x03 || (r[2] != 0xC8 && r[2] != 0x00)) {
        return PS2PAD_NONE;
    }
    if (!ElanQuery(P, Io, 0x01, r)) {
        P->Probe.family = PS2PAD_ELANTECH;
        if (P->Probe.status != WH_PENDING) P->Probe.status = WH_IO;
        return PS2PAD_NONE;
    }
    if (!ElanSignature(r)) return PS2PAD_NONE;
    P->Fw = Ps2Be3(r);
    P->IcVer = (UCHAR)((P->Fw >> 16) & 0x0F);
    P->Ver = (UCHAR)(P->IcVer == 2 || P->IcVer == 4 ? 2 : P->IcVer == 5 ? 3 : P->IcVer >= 6 ? 4 : 0);
    if (P->Fw < 0x020030 || P->Fw == 0x020600) P->Ver = 1;
    P->Probe.family = PS2PAD_ELANTECH;
    P->Probe.version = P->Ver;
    P->Probe.identity = P->Fw;
    P->Probe.status = P->Ver < 2 ? WH_UNSUPPORTED : WH_IO;
#ifdef PS2_DOS9X
    Ps2DosElanIdentify(P);
#else
    Ps2PadName(P, "Elantech");
#endif
#if PS2_FAM_ELAN_V1
    if (P->Ver == 1) return ElanV1(P, Io, Out, Ctx);
#elif !defined(PS2_DOS9X)
    if (P->Ver == 1) {
        UsbFormat(P->Info, sizeof(P->Info), "Elantech v1 (firmware %06x): relative mode", P->Fw);
        P->Ver = 0;
        return PS2PAD_NONE;
    }
#endif
    if (P->Ver < 2 || !ElanQuery(P, Io, 0x02, P->ECap)) return PS2PAD_NONE;
    if (P->Ver == 3) {
        if (!ElanQuery(P, Io, 0x03, P->ESamples)) return PS2PAD_NONE;
        if (P->ESamples[1] == 0x74) {
            P->Probe.status = WH_UNSUPPORTED;
#ifndef PS2_DOS9X
            UsbFormat(P->Info, sizeof(P->Info), "Elantech v3 with a broken absolute mode: relative mode");
#endif
            return PS2PAD_NONE;
        }
    } else if (P->Ver == 4) {
        if (ElanOptionalQuery(P, Io, 0x03, r)) P->ESamples[1] = r[1];
        else if (P->Probe.reply_missing) return PS2PAD_NONE;
    }
    P->Stick = (UCHAR)(P->Ver >= 3 && (P->ECap[0] & 0x80) != 0);
    P->ClickPad = (UCHAR)(P->Ver >= 3 && (P->Fw & 0x001000));
    P->Crc = (UCHAR)((P->Fw & 0x4000) != 0);
    P->ElanMiddle = ElanHasMiddle(P);
    P->MinX = P->MinY = 0;
    if (P->Ver == 2) {
        if (P->Fw == 0x020800 || P->Fw == 0x020B00 || P->Fw == 0x020030) {
            P->MaxX = 1152;
            P->MaxY = 768;
        } else {
            int k = (P->Fw > 0x020800 && P->Fw < 0x020900) ? 1 : 2;
            if (!ElanQuery(P, Io, 0x00, r)) return PS2PAD_NONE;
            if ((P->Fw >> 16) == 0x14 && (r[1] & 0x10)) {
                if (!ElanQuery(P, Io, 0x03, r)) return PS2PAD_NONE;
                P->MaxX = ((LONG)P->ECap[1] - k) * r[1] / 2;
                P->MaxY = ((LONG)P->ECap[2] - k) * r[2] / 2;
            } else if (P->Fw == 0x040216) {
                P->MaxX = 819; P->MaxY = 405;
            } else if (P->Fw == 0x040219 || P->Fw == 0x040215) {
                P->MaxX = 900; P->MaxY = 500;
            } else {
                P->MaxX = (P->ECap[1] - k) * 64;
                P->MaxY = (P->ECap[2] - k) * 64;
            }
        }
    } else {
        if (!ElanQuery(P, Io, 0x00, r)) return PS2PAD_NONE;
        P->MaxX = ((r[0] & 0x0F) << 8) | r[1];
        P->MaxY = ((r[0] & 0xF0) << 4) | r[2];
        P->XRes = P->YRes = 31;
        if (P->Ver == 4) {
            if (!P->Probe.synchronized && ElanOptionalQuery(P, Io, 0x04, r)) {
                P->XRes = ElanResolution((UCHAR)(r[1] & 0x0F));
                P->YRes = ElanResolution((UCHAR)(r[1] >> 4));
                if (r[2] == 2 || r[2] == 4) P->CompanionAddress = 0x15;
            } else if (P->Probe.reply_missing) {
                return PS2PAD_NONE;
            }
            if ((P->Fw & 0x0F2000UL) == 0x0F2000UL && (P->Fw & 0xFF))
                P->CompanionAddress = 0x15;
        }
    }
    if (P->MaxX <= 0 || P->MaxY <= 0) return PS2PAD_NONE;
    /* absolute mode */
    if (P->Ver == 2) {
        if (!Ps2ElanWrite(P, Io, 0x10, 0x54) || !Ps2ElanWrite(P, Io, 0x11, 0x88) || !Ps2ElanWrite(P, Io, 0x21, 0x60)) {
            return PS2PAD_NONE;
        }
    } else if (P->Ver == 3) {
        if (!Ps2ElanWrite(P, Io, 0x10, 0x0B)) return PS2PAD_NONE;
    } else {
        if (!Ps2ElanWrite(P, Io, 0x07, 0x01)) return PS2PAD_NONE;
    }
    if (P->Ver < 4 && !ElanReady(P, Io)) return PS2PAD_NONE;
#ifndef PS2_DOS9X
    UsbFormat(P->Info, sizeof(P->Info), "Elantech v%u, firmware %06x, caps %02x %02x %02x, x 0..%d y 0..%d%s%s", P->Ver,
           P->Fw, P->ECap[0], P->ECap[1], P->ECap[2], P->MaxX, P->MaxY, P->ClickPad ? ", ClickPad" : "",
           P->Stick ? ", trackpoint" : "");
    Ps2PadName(P, P->Ver == 2 ? "Elantech v2" : P->Ver == 3 ? "Elantech v3" : "Elantech v4");
#endif
    if (P->Ver == 2) flags |= PTP_PAD_SEMIMT;
    if (P->ClickPad) flags |= PTP_PAD_CLICKPAD;
    P->Proto = PS2PAD_ELANTECH;
    Ps2PadStart(P, flags, Out, Ctx);
    return P->Proto;
}

#define EP_BAD      0
#define EP_V2       1
#define EP_V3HEAD   2
#define EP_V3TAIL   3
#define EP_STICK    4
#define EP_STATUS   5
#define EP_HEAD     6
#define EP_MOTION   7
#define EP_DEBOUNCE 8

static int ElanType(const PS2PAD *P)
{
    const UCHAR *p = P->Pkt;

    switch (P->Ver) {
    case 2:
        if (p[0] == 0x84 && p[1] == 0xFF && p[2] == 0xFF && p[3] == 0x02 && p[4] == 0xFF && p[5] == 0xFF)
            return EP_DEBOUNCE;
        if (P->Fw >= 0x020800)
            return ((p[0] & 0x0C) == 0x04 && (p[3] & 0x0F) == 0x02) ? EP_V2 : EP_BAD;
        if ((p[0] & 0xC0) == 0x80)
            return ((p[0] & 0x0C) == 0x0C && (p[3] & 0x0E) == 0x08) ? EP_V2 : EP_BAD;
        return ((p[0] & 0x3C) == 0x3C && (p[1] & 0xF0) == 0 && (p[3] & 0x3E) == 0x38 && (p[4] & 0xF0) == 0) ?
               EP_V2 : EP_BAD;
    case 3:
        if (p[0] == 0xC4 && p[1] == 0xFF && p[2] == 0xFF && p[3] == 0x02 && p[4] == 0xFF && p[5] == 0xFF)
            return EP_DEBOUNCE;
        if (P->Stick && (p[3] & 0x0F) == 0x06) return EP_STICK;
        if (P->Crc) {
            if ((p[3] & 0x09) == 0x08) return EP_V3HEAD;
            if ((p[3] & 0x09) == 0x09) return EP_V3TAIL;
        } else {
            if ((p[0] & 0x0C) == 0x04 && (p[3] & 0xCF) == 0x02) return EP_V3HEAD;
            if ((p[0] & 0x0C) == 0x0C && (p[3] & 0xCE) == 0x0C) return EP_V3TAIL;
        }
        return EP_BAD;
    default: {
        BOOLEAN ok;
        if (P->Stick && (p[3] & 0x0F) == 0x06) return EP_STICK;
        if (P->Crc) ok = (BOOLEAN)((p[3] & 0x08) == 0);
        else if (P->IcVer == 7 && P->ESamples[1] == 0x2A) ok = (BOOLEAN)((p[3] & 0x1C) == 0x10);
        else ok = (BOOLEAN)((p[0] & 0x08) == 0 && (p[3] & 0x1C) == 0x10);
        if (!ok) return EP_BAD;
        switch (p[3] & 0x03) {
        case 0: return EP_STATUS;
        case 1: return EP_HEAD;
        case 2: return EP_MOTION;
        }
        return EP_BAD;
    }
    }
}

static void ElanStick(PS2PAD *P)
{
    int x, y;

    if (ElanStickMotion(P->Pkt, &x, &y))
        Ps2Stick(P, (UCHAR)(P->Pkt[0] & 7), x, y);
}

static UCHAR ElanButtons(const PS2PAD *P)
{
    if (P->ClickPad) {
        return (UCHAR)((P->Pkt[0] & 0x03) ? 1 : 0);
    }
    return (UCHAR)(P->Pkt[0] & (P->ElanMiddle ? 0x07 : 0x03));
}

static LONG ElanBoundAxis(LONG position, LONG maximum)
{
    if (position < 0) return 0;
    if (position > maximum) return maximum;
    return position;
}

static LONG ElanMoveAxis(LONG position, LONG maximum, UCHAR raw, int scale)
{
    LONG delta = (raw & 0x80) ? (LONG)raw - 256 : raw;

    return ElanBoundAxis(position + delta * scale, maximum);
}

/* Nonzero when the ID names a known active slot and the slot moved. */
static int ElanV4Move(PS2PAD *P, int id, UCHAR dx, UCHAR dy, int weight)
{
    if (id < 0 || id >= 5 || !((P->MtDown & P->MtValid) & (1 << id))) return 0;
    P->MtX[id] = ElanMoveAxis(P->MtX[id], P->MaxX, dx, weight);
    P->MtY[id] = ElanMoveAxis(P->MtY[id], P->MaxY, dy, -weight);
    return 1;
}

static void ElanV4Frame(PS2PAD *P)
{
#ifdef PS2_DOS9X
    PTP_TOUCH *t = P->DosElanContacts;
#else
    PTP_TOUCH t[5];
#endif
    ULONG n = 0;
    int i;

    for (i = 0; i < 5; i++) {
        if ((P->MtDown & P->MtValid) & (1 << i)) {
            t[n].Id = (ULONG)i;
            t[n].X = P->MtX[i];
            t[n].Y = P->MtY[i];
            n++;
        }
    }
    Ps2EngineFrame(P, t, n, ElanButtons(P));
}

/* returns FALSE for a packet that is not one (resynchronise) */
BOOLEAN Ps2ElanPacket(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
#ifdef PS2_DOS9X
    PTP_TOUCH *t = P->DosElanContacts;
#else
    PTP_TOUCH t[4];
#endif
    int type = ElanType(P), fingers, id;
    LONG ymax = P->MaxY;

#ifdef PS2_DOS9X
    if (type != EP_BAD) Ps2DosReport(p, 6);
#endif
    if (P->Ver == 3 && (type != EP_V3HEAD && type != EP_V3TAIL))
        P->ElanHeadPending = 0;
    switch (type) {
    case EP_BAD:
        return FALSE;
    case EP_DEBOUNCE:
        return TRUE;
    case EP_STICK:
        ElanStick(P);
        return TRUE;
    case EP_V2:
        fingers = (p[0] & 0xC0) >> 6;
        if (fingers == 3 && (p[3] & 0x80)) fingers = 4;
        if (fingers == 2) {
            t[0].Id = 0;
            t[0].X = (LONG)((((p[0] & 0x10) << 4) | p[1]) << 2);
            t[0].Y = ymax - (LONG)((((p[0] & 0x20) << 3) | p[2]) << 2);
            t[1].Id = 1;
            t[1].X = (LONG)((((p[3] & 0x10) << 4) | p[4]) << 2);
            t[1].Y = ymax - (LONG)((((p[3] & 0x20) << 3) | p[5]) << 2);
            Ps2Frame(P, t, 2, 2, ElanButtons(P));
        } else {
            t[0].Id = 0;
            t[0].X = ((p[1] & 0x0F) << 8) | p[2];
            t[0].Y = ymax - (((p[4] & 0x0F) << 8) | p[5]);
            Ps2Frame(P, t, (ULONG)fingers, 1, ElanButtons(P));
        }
        return TRUE;
    case EP_V3HEAD:
    case EP_V3TAIL:
        fingers = (p[0] & 0xC0) >> 6;
        if (fingers == 2) {
            if (type == EP_V3HEAD) {
                P->MtX[0] = ((p[1] & 0x0F) << 8) | p[2];
                P->MtY[0] = ymax - (((p[4] & 0x0F) << 8) | p[5]);
#ifndef PS2_DOS9X
                P->PendingEpoch = P->PacketEpoch;
#endif
                P->ElanHeadPending = 1;
                return TRUE;                            /* the tail packet follows */
            }
            if (!P->ElanHeadPending) return TRUE;
#ifndef PS2_DOS9X
            if (P->PendingEpoch != P->PacketEpoch) P->PacketEpoch = 0;
#endif
            P->ElanHeadPending = 0;
            t[0].Id = 0;
            t[0].X = P->MtX[0];
            t[0].Y = P->MtY[0];
            t[1].Id = 1;
            t[1].X = ((p[1] & 0x0F) << 8) | p[2];
            t[1].Y = ymax - (((p[4] & 0x0F) << 8) | p[5]);
            Ps2Frame(P, t, 2, 2, ElanButtons(P));
        } else {
            t[0].Id = 0;
            t[0].X = ((p[1] & 0x0F) << 8) | p[2];
            t[0].Y = ymax - (((p[4] & 0x0F) << 8) | p[5]);
            P->ElanHeadPending = 0;
            Ps2Frame(P, t, (ULONG)fingers, 1, ElanButtons(P));
        }
        return TRUE;
    case EP_STATUS:
        P->MtDown = (UCHAR)(p[1] & 0x1F);
        P->MtValid &= P->MtDown;
        ElanV4Frame(P);
        return TRUE;
    case EP_HEAD:
        id = ((p[3] & 0xE0) >> 5) - 1;
        if (id < 0 || id >= 5) return TRUE;
        P->MtX[id] = ElanBoundAxis(((p[1] & 0x0F) << 8) | p[2], P->MaxX);
        P->MtY[id] = ElanBoundAxis(ymax - (((p[4] & 0x0F) << 8) | p[5]), P->MaxY);
        P->MtValid |= (UCHAR)(1 << id);
        P->MtDown |= (UCHAR)(1 << id);
        ElanV4Frame(P);
        return TRUE;
    case EP_MOTION: {
        int sid = ((p[3] & 0xE0) >> 5) - 1, weight = (p[0] & 0x10) ? 5 : 1;
        int moved;
        id = ((p[0] & 0xE0) >> 5) - 1;
        /* A framed motion packet naming no known slot is consumed without a
           frame, as both earlier decoders did: its button bits are not news. */
        moved = ElanV4Move(P, id, p[1], p[2], weight);
        moved |= ElanV4Move(P, sid, p[4], p[5], weight);
        if (moved) ElanV4Frame(P);
        return TRUE;
    }
    }
    return TRUE;
}
