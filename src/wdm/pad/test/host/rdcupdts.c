/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * Host tests of rdcupad's portable cores (rdcupdxu.c, rdcupdgi.c,
 * rdcupddt.c, rdcupdcf.c, rdcupdrp.c). Built by scripts/test-pads.ps1.
 *
 *   rdcupdts            run every test; exit 0 only if all pass
 *   rdcupdts ids SET    print the INF ids of SET (x360, x360w, gip), one
 *                     USB\VID_vvvv&PID_pppp per line, for check-padinf.ps1
 *
 * The configuration descriptors here are synthetic, shaped as design 5.1
 * expects each family; M0's captured descriptors are to replace them.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../rdcupdco.h"

static int failures, checks;

static void Check(int ok, int line, const char *expression)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL %s:%d: %s\n", __FILE__, line, expression);
    }
}

#define CHECK(c) Check((c) != 0, __LINE__, #c)

/* ------------------------------------------------------------------ */
/* A small HID report descriptor reader, independent of rdcupdrp.c, to   */
/* check what a HID parser would see.                                  */

typedef struct FIELD {
    unsigned ReportId, BitOffset, Size, Page, Usage, Const, Null;
    long LogMin, LogMax;
} FIELD;

typedef struct HIDINFO {
    unsigned Collections, Depth, TopUsage[8];
    unsigned ReportBits[8];     /* by report id 0..4 */
    unsigned NumFields;
    FIELD Field[160];
    int Error;
} HIDINFO;

static long ItemValue(const XU8 *d, unsigned size, int sign)
{
    unsigned long v = 0;
    unsigned i;
    for (i = 0; i < size; i++)
        v |= (unsigned long)d[i] << (8 * i);
    if (sign && size && size < 4 && (v & (1UL << (8 * size - 1))))
        v |= ~0UL << (8 * size);
    return (long)v;
}

static void HidRead(const XU8 *d, unsigned len, HIDINFO *h)
{
    unsigned pos = 0, page = 0, rsize = 0, rcount = 0, rid = 0;
    long lmin = 0, lmax = 0;
    unsigned usages[32], nu = 0, umin = 0, umax = 0, hasRange = 0;
    memset(h, 0, sizeof(*h));
    while (pos < len) {
        XU8 pre = d[pos];
        unsigned size = (pre & 3) == 3 ? 4 : (pre & 3);
        unsigned tag = pre & 0xFC;
        const XU8 *data = d + pos + 1;
        long sv, uv;
        if (pos + 1 + size > len) { h->Error = 1; return; }
        sv = ItemValue(data, size, 1);
        uv = ItemValue(data, size, 0);
        switch (tag) {
        case 0x04: page = (unsigned)uv; break;
        case 0x14: lmin = sv; break;
        case 0x24: lmax = sv; break;
        case 0x34: case 0x44: case 0x54: case 0x64: break;  /* physical, unit */
        case 0x74: rsize = (unsigned)uv; break;
        case 0x94: rcount = (unsigned)uv; break;
        case 0x84: rid = (unsigned)uv; if (rid >= 8) h->Error = 1; break;
        case 0x08: if (nu < 32) usages[nu++] = (unsigned)uv; break;
        case 0x18: umin = (unsigned)uv; hasRange = 1; break;
        case 0x28: umax = (unsigned)uv; hasRange = 1; break;
        case 0xA0:
            if (h->Depth == 0) {
                if (h->Collections < 8 && nu)
                    h->TopUsage[h->Collections] = usages[0];
                h->Collections++;
            }
            h->Depth++;
            nu = 0; hasRange = 0;
            break;
        case 0xC0:
            if (h->Depth == 0) h->Error = 1; else h->Depth--;
            break;
        case 0x80: {
            unsigned i;
            for (i = 0; i < rcount; i++) {
                FIELD *f;
                if (h->NumFields >= 160) { h->Error = 1; return; }
                f = &h->Field[h->NumFields++];
                f->ReportId = rid;
                f->BitOffset = h->ReportBits[rid];
                f->Size = rsize;
                f->Page = page;
                f->Const = (unsigned)(uv & 1);
                f->Null = (unsigned)((uv >> 6) & 1);
                f->LogMin = lmin;
                f->LogMax = lmax;   /* a 4-byte item is not sign-extended */
                if (hasRange)
                    f->Usage = umin + i <= umax ? umin + i : umax;
                else if (nu)
                    f->Usage = usages[i < nu ? i : nu - 1];
                else
                    f->Usage = 0;
                h->ReportBits[rid] += rsize;
            }
            nu = 0; hasRange = 0;
            break;
        }
        default:
            h->Error = 2;
            break;
        }
        pos += 1 + size;
    }
    if (h->Depth != 0) h->Error = 3;
}

static unsigned long Bits(const XU8 *r, unsigned off, unsigned size)
{
    unsigned long v = 0;
    unsigned i;
    for (i = 0; i < size; i++)
        if (r[(off + i) / 8] & (1u << ((off + i) % 8)))
            v |= 1UL << i;
    return v;
}

/* Value of the field with page/usage in report id rid; -1 if absent. */
/* An axis expectation on the 0..65535 scale as the report carries it. */
#define AX(x) ((x) < 0 ? (long)(x) : (long)(x) >> 1)

static long FieldValue(const HIDINFO *h, unsigned rid, unsigned page,
                       unsigned usage, const XU8 *report)
{
    unsigned i;
    const XU8 *body = rid ? report + 1 : report;
    for (i = 0; i < h->NumFields; i++) {
        const FIELD *f = &h->Field[i];
        if (f->ReportId == rid && f->Page == page && f->Usage == usage && !f->Const) {
            long v = (long)Bits(body, f->BitOffset, f->Size);
            /* A signed field reads as its offset from Logical Minimum, so
             * the checks below keep the 0..65535 scale of WinMM. */
            if (f->LogMin < 0) {
                if (f->Size < 32 && (v & (1L << (f->Size - 1))))
                    v -= 1L << f->Size;
                v -= f->LogMin;
            }
            return v;
        }
    }
    return -1;
}

/* ------------------------------------------------------------------ */

static void TestX360(void)
{
    XU8 p[20];
    XP_PAD pad;
    memset(p, 0, sizeof(p));
    XpPadReset(&pad, 255);
    p[0] = 0x00; p[1] = 0x14;
    p[2] = 0x01 | 0x08 | 0x10 | 0x80;   /* up, right, Start, RS */
    p[3] = 0x10 | 0x80 | 0x02 | 0x04;   /* A, Y, RB, Guide */
    p[4] = 200; p[5] = 7;
    p[6] = 0xFF; p[7] = 0x7F;           /* LX 32767 */
    p[8] = 0xFF; p[9] = 0x7F;           /* LY 32767 (up) */
    p[10] = 0x00; p[11] = 0x80;         /* RX -32768 */
    p[12] = 0x00; p[13] = 0x80;         /* RY -32768 (down) */
    CHECK(XpX360Parse(p, 20, &pad) == XP_EV_DATA);
    CHECK(pad.Dpad == (XP_D_UP | XP_D_RIGHT));
    CHECK(pad.Buttons == (XP_B_START | XP_B_RS | XP_B_A | XP_B_Y | XP_B_RB | XP_B_GUIDE));
    CHECK(pad.LT == 200 && pad.RT == 7 && pad.TriggerMax == 255);
    CHECK(pad.LX == 32767 && pad.LY == -32768);
    CHECK(pad.RX == -32768 && pad.RY == 32767);
    /* Not pad data, or too short: untouched. */
    p[0] = 0x01;
    CHECK(XpX360Parse(p, 20, &pad) == 0);
    p[0] = 0x00;
    CHECK(XpX360Parse(p, 13, &pad) == 0);
    CHECK(pad.LT == 200);
    /* Builders. */
    {
        XU8 o[16];
        CHECK(XpX360Led(o, XpLedForPlayer(0)) == 3 && o[0] == 1 && o[1] == 3 && o[2] == 2);
        CHECK(XpLedForPlayer(5) == 3);
        CHECK(XpX360Rumble(o, 0x11, 0x22) == 8 && o[1] == 8 && o[3] == 0x11 && o[4] == 0x22);
    }
}

static void TestX360w(void)
{
    XU8 p[29], o[12];
    XP_PAD pad;
    unsigned ev;
    XpPadReset(&pad, 255);
    memset(p, 0, sizeof(p));
    /* Connect: 08 80 */
    p[0] = 0x08; p[1] = 0x80;
    ev = XpX360wParse(p, 2, &pad);
    CHECK(ev == XP_EV_CONNECT && pad.Present == 1);
    CHECK(XpX360wParse(p, 2, &pad) == 0);       /* no change, no event */
    /* Pad data: 00 01 00 f0 | 00 13 <xusb body> */
    memset(p, 0, sizeof(p));
    p[1] = 0x01; p[3] = 0xF0;
    p[4] = 0x00; p[5] = 0x13;
    p[6] = 0x02;                /* down */
    p[7] = 0x20;                /* B */
    p[8] = 255;                 /* LT */
    ev = XpX360wParse(p, 29, &pad);
    CHECK(ev == XP_EV_DATA);
    CHECK(pad.Dpad == XP_D_DOWN && pad.Buttons == XP_B_B && pad.LT == 255);
    CHECK(pad.LY == -1);        /* ~0 */
    CHECK(XpX360wParse(p, 17, &pad) == 0);      /* too short for a body */
    /* Disconnect: 08 00 resets to centred. */
    memset(p, 0, sizeof(p));
    p[0] = 0x08;
    ev = XpX360wParse(p, 2, &pad);
    CHECK(ev == XP_EV_DISCONNECT && pad.Present == 0 && pad.Buttons == 0 && pad.LT == 0 && pad.LY == 0);
    /* Data while absent is ignored. */
    memset(p, 0, sizeof(p));
    p[1] = 0x01; p[7] = 0x20;
    CHECK(XpX360wParse(p, 29, &pad) == 0 && pad.Buttons == 0);
    CHECK(XpX360wPresence(o) == 12 && o[0] == 0x08 && o[2] == 0x0F && o[3] == 0xC0 && o[11] == 0);
    CHECK(XpX360wLed(o, 6) == 12 && o[2] == 0x08 && o[3] == 0x46);
    CHECK(XpX360wPowerOff(o) == 12 && o[2] == 0x08 && o[3] == 0xC0 && o[0] == 0);
    CHECK(XpX360wRumble(o, 1, 2) == 12 && o[1] == 1 && o[5] == 1 && o[6] == 2);
}

static unsigned InitSeq(XU16 vid, XU16 pid, XU8 cmds[16])
{
    unsigned cursor = 0, n = 0, len;
    XU8 pkt[XP_PKT_LEN];
    while ((len = XpGipNextInit(vid, pid, &cursor, pkt)) != 0 && n < 16) {
        cmds[n++] = pkt[0];
        if (pkt[0] == 0x05 && pkt[3] == 0x0f) cmds[n - 1] = 0x55;  /* s_init */
        if (pkt[0] == 0x09 && pkt[8] == 0x1D) cmds[n - 1] = 0x91;  /* rumble begin */
        if (pkt[0] == 0x09 && pkt[8] == 0x00) cmds[n - 1] = 0x90;  /* rumble end */
        if (pkt[0] == 0x4d) cmds[n - 1] = 0x4d;
        CHECK(pkt[2] == 0 || pkt[0] == 0x4d);    /* byte 2 is the caller's sequence */
    }
    return n;
}

static void TestGip(void)
{
    XU8 c[16], p[64], ack[XP_PKT_LEN];
    unsigned n, ackLen, ev;
    XP_PAD pad;

    n = InitSeq(0x045E, 0x0B12, c);         /* Series X|S */
    CHECK(n == 3 && c[0] == 0x05 && c[1] == 0x0a && c[2] == 0x06);
    n = InitSeq(0x045E, 0x02EA, c);         /* One S */
    CHECK(n == 4 && c[0] == 0x05 && c[1] == 0x55 && c[2] == 0x0a && c[3] == 0x06);
    n = InitSeq(0x045E, 0x0B00, c);         /* Elite 2 */
    CHECK(n == 5 && c[1] == 0x55 && c[2] == 0x4d);
    n = InitSeq(0x0E6F, 0x0165, c);         /* Titanfall 2: Hori ack-id first */
    CHECK(n == 4 && c[0] == 0x01 && c[1] == 0x05);
    n = InitSeq(0x24C6, 0x543A, c);         /* PowerA: rumble begin, end last */
    CHECK(n == 5 && c[3] == 0x91 && c[4] == 0x90);
    {
        unsigned cursor = 0;
        XU8 pkt[XP_PKT_LEN];
        CHECK(XpGipNextInit(0x045E, 0x0B12, &cursor, pkt) == 5);
        CHECK(pkt[0] == 0x05 && pkt[1] == 0x20 && pkt[3] == 0x01 && pkt[4] == 0x00);
        CHECK(XpGipNextInit(0x045E, 0x0B12, &cursor, pkt) == 7);
        CHECK(pkt[0] == 0x0a && pkt[4] == 0 && pkt[5] == 1 && pkt[6] == 0x14);
    }

    XpPadReset(&pad, 1023);
    memset(p, 0, sizeof(p));
    p[0] = 0x20; p[1] = 0x00; p[2] = 0x05; p[3] = 0x0e;
    p[4] = 0x04 | 0x10 | 0x40;          /* Menu, A, X */
    p[5] = 0x08 | 0x10 | 0x40;          /* right, LB, LS */
    p[6] = 0xFF; p[7] = 0x03;           /* LT 1023 */
    p[8] = 0x00; p[9] = 0x02;           /* RT 512 */
    p[10] = 0x34; p[11] = 0x12;         /* LX 0x1234 */
    p[12] = 0x00; p[13] = 0x00;         /* LY 0 -> -1 */
    p[14] = 0x01; p[15] = 0x80;         /* RX -32767 */
    p[16] = 0xFF; p[17] = 0xFF;         /* RY -1 -> 0 */
    ev = XpGipParse(p, 18, &pad, ack, &ackLen);
    CHECK(ev == XP_EV_DATA && ackLen == 0);
    CHECK(pad.Buttons == (XP_B_START | XP_B_A | XP_B_X | XP_B_LB | XP_B_LS));
    CHECK(pad.Dpad == XP_D_RIGHT);
    CHECK(pad.LT == 1023 && pad.RT == 512 && pad.TriggerMax == 1023);
    CHECK(pad.LX == 0x1234 && pad.LY == -1 && pad.RX == -32767 && pad.RY == 0);
    CHECK(XpGipParse(p, 17, &pad, ack, &ackLen) == 0);

    /* Guide with the ack request: 07 30 SS 02 01 5b */
    memset(p, 0, sizeof(p));
    p[0] = 0x07; p[1] = 0x30; p[2] = 0x2A; p[3] = 0x02; p[4] = 0x01; p[5] = 0x5B;
    ev = XpGipParse(p, 6, &pad, ack, &ackLen);
    CHECK(ev == (XP_EV_DATA | XP_EV_ACK));
    CHECK(ackLen == 13 && ack[0] == 0x01 && ack[1] == 0x20 && ack[2] == 0x2A &&
          ack[3] == 0x09 && ack[5] == 0x07 && ack[6] == 0x20 && ack[7] == 0x02);
    CHECK(pad.Buttons & XP_B_GUIDE);
    /* Guide survives an input report, which carries no Guide bit. */
    memset(p, 0, sizeof(p));
    p[0] = 0x20;
    XpGipParse(p, 18, &pad, ack, &ackLen);
    CHECK((pad.Buttons & XP_B_GUIDE) && !(pad.Buttons & XP_B_A));
    /* Guide release without the ack flag. */
    memset(p, 0, sizeof(p));
    p[0] = 0x07; p[1] = 0x20;
    ev = XpGipParse(p, 6, &pad, ack, &ackLen);
    CHECK(ev == XP_EV_DATA && ackLen == 0 && !(pad.Buttons & XP_B_GUIDE));
    /* Announce, and unknown commands. */
    memset(p, 0, sizeof(p));
    p[0] = 0x02; p[1] = 0x20;
    CHECK(XpGipParse(p, 32, &pad, ack, &ackLen) == XP_EV_ANNOUNCE);
    p[0] = 0x03;
    CHECK(XpGipParse(p, 32, &pad, ack, &ackLen) == 0);
    CHECK(XpGipParse(p, 3, &pad, ack, &ackLen) == 0);
}

static void TestDevtab(void)
{
    unsigned i, n = XpDeviceCount(), x360 = 0, w = 0, gip = 0, xid = 0, ds3 = 0, ns = 0;
    for (i = 0; i < n; i++) {
        const XP_DEVICE *d = XpDeviceAt(i);
        if (i) {
            const XP_DEVICE *p = XpDeviceAt(i - 1);
            CHECK(((XU32)p->Vid << 16 | p->Pid) < ((XU32)d->Vid << 16 | d->Pid));
        }
        CHECK(d->Name && d->Name[0]);
        CHECK(d->Family >= XP_FAM_X360 && d->Family <= XP_FAM_NSPRO);
        CHECK(XpFindDevice(d->Vid, d->Pid) == d);
        if (d->Family == XP_FAM_X360) x360++;
        if (d->Family == XP_FAM_X360W) w++;
        if (d->Family == XP_FAM_GIP) gip++;
        if (d->Family == XP_FAM_XID) xid++;
        if (d->Family == XP_FAM_DS3) ds3++;
        if (d->Family == XP_FAM_NSPRO) ns++;
    }
    CHECK(w == 3);
    CHECK(x360 > 100 && gip > 50);
    CHECK(XpFindDevice(0x045E, 0x0719) && XpFindDevice(0x045E, 0x0719)->Family == XP_FAM_X360W);
    CHECK(XpFindDevice(0x045E, 0x0B12) && XpFindDevice(0x045E, 0x0B12)->Family == XP_FAM_GIP);
    CHECK(XpFindDevice(0x2DC8, 0x3106) && XpFindDevice(0x2DC8, 0x3106)->Family == XP_FAM_X360);
    CHECK(xid == 59 && ds3 == 1 && ns == 1);
    CHECK(XpFindDevice(0x057E, 0x2009) && (XpFindDevice(0x057E, 0x2009)->Flags & XP_F_TRIGBTN));
    CHECK(XpFindDevice(0x054C, 0x0268) && XpFindDevice(0x054C, 0x0268)->Family == XP_FAM_DS3);
    CHECK(XpFindDevice(0x045E, 0x0202) && XpFindDevice(0x045E, 0x0202)->Family == XP_FAM_XID);
    CHECK(XpFindDevice(0x045E, 0x0289) && XpFindDevice(0x045E, 0x0289)->Family == XP_FAM_XID);
    CHECK((XpFindDevice(0x0738, 0x4540)->Flags & XP_F_DPADBTN) != 0);
    CHECK(XpFindDevice(0x0000, 0x0000) == 0 && XpFindDevice(0xFFFF, 0xFFFF) == 0);
    CHECK((XpFindDevice(0x0738, 0x4A01)->Flags & XP_F_TRIGBTN) != 0);
    CHECK((XpFindDevice(0x366C, 0x0005)->Flags & XP_F_DELAYINIT) != 0);
    CHECK((XpFindDevice(0x31E3, 0x1100)->Flags & XP_F_NOINF) != 0);
    CHECK(XpX360cCount() == 25);
    for (i = 0; i < XpX360cCount(); i++) {
        XU16 v, p, v2, p2;
        unsigned j;
        const XP_DEVICE *d;
        XpX360cAt(i, &v, &p);
        CHECK(XpIsX360c(v, p));
        for (j = 0; j < i; j++) {
            XpX360cAt(j, &v2, &p2);
            CHECK(v != v2 || p != p2);
        }
        d = XpFindDevice(v, p);
        CHECK(!d || d->Family == XP_FAM_X360);
    }
    CHECK(!XpIsX360c(0x2DC8, 0x3106));
}

static void TestXid(void)
{
    XU8 r[20];
    XP_PAD p;
    memset(r, 0, sizeof(r));
    r[1] = 0x14;
    XpPadReset(&p, 255);
    CHECK(XpXidParse(r, sizeof(r), &p) == XP_EV_DATA);
    CHECK(p.Present && p.Buttons == 0 && p.Dpad == 0 && p.LX == 0 && p.TriggerMax == 255);
    CHECK(p.LY == -1 && p.RY == -1);            /* ~0, as the 360 pads */

    r[2] = 0xF9;                                /* up, right, start, back, both sticks */
    r[4] = 1; r[5] = 0xFF; r[6] = 40; r[7] = 200;
    XpXidParse(r, sizeof(r), &p);
    CHECK(p.Dpad == (XP_D_UP | XP_D_RIGHT));
    CHECK(p.Buttons == (XP_B_A | XP_B_B | XP_B_X | XP_B_Y | XP_B_START | XP_B_BACK | XP_B_LS | XP_B_RS));

    memset(r + 2, 0, sizeof(r) - 2);
    r[8] = 255;                                 /* Black */
    XpXidParse(r, sizeof(r), &p);
    CHECK(p.Buttons == XP_B_RB);
    r[8] = 0; r[9] = 255;                       /* White */
    XpXidParse(r, sizeof(r), &p);
    CHECK(p.Buttons == XP_B_LB);

    r[9] = 0; r[10] = 17; r[11] = 255;
    r[12] = 0x00; r[13] = 0x80;                 /* LX -32768 */
    r[14] = 0xFF; r[15] = 0x7F;                 /* LY up, turned over */
    r[16] = 0x34; r[17] = 0x12;
    r[18] = 0x00; r[19] = 0x80;
    XpXidParse(r, sizeof(r), &p);
    CHECK(p.LT == 17 && p.RT == 255 && p.Buttons == 0);
    CHECK(p.LX == -32768 && p.LY == -32768 && p.RX == 0x1234 && p.RY == 32767);

    CHECK(XpXidParse(r, 19, &p) == 0);
    {
        XP_OPTIONS o;
        XpOptionsUnset(&o);
        o.GuideButton = 1;                  /* the INF's value */
        XpOptionsResolve(&o, XP_F_NOGUIDE);
        CHECK(o.GuideButton == 0);
    }
    r[0] = 1;
    CHECK(XpXidParse(r, sizeof(r), &p) == 0);
}

static void TestDs3(void)
{
    XU8 r[49], out[XP_DS3_OUT_LEN];
    XP_PAD p;
    memset(r, 0, sizeof(r));
    r[0] = 1;
    r[6] = r[7] = r[8] = r[9] = 128;
    XpPadReset(&p, 255);
    CHECK(XpDs3Parse(r, sizeof(r), &p) == XP_EV_DATA);
    CHECK(p.Present && p.Buttons == 0 && p.Dpad == 0 && p.LT == 0 && p.TriggerMax == 255);
    CHECK(p.LX == 0 && p.LY == 0 && p.RX == 0 && p.RY == 0);
    r[2] = 0x1F;                        /* select, L3, R3, start, up */
    r[3] = 0xFF;
    r[4] = 1;
    XpDs3Parse(r, sizeof(r), &p);
    CHECK(p.Dpad == XP_D_UP && p.Buttons == 0x07FF);
    r[2] = 0xE0; r[3] = 0; r[4] = 0;    /* right, down, left */
    XpDs3Parse(r, sizeof(r), &p);
    CHECK(p.Buttons == 0 && p.Dpad == (XP_D_RIGHT | XP_D_DOWN | XP_D_LEFT));
    r[3] = 0x40;                        /* cross alone is A */
    XpDs3Parse(r, sizeof(r), &p);
    CHECK(p.Buttons == XP_B_A);
    r[3] = 0x10;                        /* triangle alone is Y */
    XpDs3Parse(r, sizeof(r), &p);
    CHECK(p.Buttons == XP_B_Y);
    r[6] = 0; r[7] = 255; r[8] = 255; r[9] = 0;
    r[18] = 9; r[19] = 255;
    XpDs3Parse(r, sizeof(r), &p);
    CHECK(p.LX == -32768 && p.LY == 32767 && p.RX == 32767 && p.RY == -32768);
    CHECK(p.LT == 9 && p.RT == 255);
    CHECK(XpDs3Parse(r, 48, &p) == 0);
    r[1] = 0xFF;
    CHECK(XpDs3Parse(r, sizeof(r), &p) == 0);
    r[1] = 0; r[0] = 2;
    CHECK(XpDs3Parse(r, sizeof(r), &p) == 0);
    CHECK(XpDs3Out(out, 0) == 35 && out[0] == 1 && out[9] == 0x02);
    CHECK(out[2] == 0 && out[4] == 0);                      /* motors off */
    CHECK(out[10] == 0xFF && out[29] == 0x32 && out[30] == 0 && out[34] == 0);
    XpDs3Out(out, 5);
    CHECK(out[9] == 0x04);
}

static void Pack(XU8 *p, unsigned a, unsigned b)
{
    p[0] = (XU8)a;
    p[1] = (XU8)((a >> 8) | (b << 4));
    p[2] = (XU8)(b >> 4);
}

/* One report to the state machine; returns the packets it then sends, the
 * first two bytes of each (the subcommand for report 0x01). */
static unsigned NsStep(XP_NS *ns, const XU8 *r, unsigned len, XP_PAD *p, unsigned *sent)
{
    XU8 out[64];
    unsigned n, count = 0;
    if (r)
        XpNsParse(ns, r, len, p);
    while ((n = XpNsNext(ns, out)) != 0 && count < 4)
        sent[count++] = out[0] == 0x01 ? 0x100u | out[10] : ((unsigned)out[0] << 8) | out[1];
    return count;
}

static void TestNs(void)
{
    XP_NS ns;
    XP_PAD p;
    XU8 r[64], a2[2] = { 0x81, 0x02 }, a3[2] = { 0x81, 0x03 };
    unsigned sent[4], i, n;

    XpNsReset(&ns);
    XpPadReset(&p, 255);
    CHECK(NsStep(&ns, a2, 2, &p, sent) == 0);       /* not started: silent */
    XpNsStart(&ns, 1);
    CHECK(NsStep(&ns, 0, 0, &p, sent) == 1 && sent[0] == 0x8002);
    CHECK(NsStep(&ns, a3, 2, &p, sent) == 0);       /* not this step's answer */
    CHECK(NsStep(&ns, a2, 2, &p, sent) == 1 && sent[0] == 0x8003);
    CHECK(NsStep(&ns, a3, 2, &p, sent) == 1 && sent[0] == 0x8002);
    n = NsStep(&ns, a2, 2, &p, sent);
    CHECK(n == 2 && sent[0] == 0x8004 && sent[1] == 0x110);

    /* Factory calibration: left above, centre, below; right centre, below,
     * above. */
    memset(r, 0, sizeof(r));
    r[0] = 0x21; r[13] = 0x90; r[14] = 0x10; r[15] = 0x3D; r[16] = 0x60; r[19] = 18;
    Pack(r + 20, 1000, 1100); Pack(r + 23, 2000, 2100); Pack(r + 26, 900, 800);
    Pack(r + 29, 1800, 1900); Pack(r + 32, 700, 600); Pack(r + 35, 1200, 1300);
    Pack(r + 6, 2000, 2000); Pack(r + 9, 2000, 2000);
    CHECK(NsStep(&ns, r, 49, &p, sent) == 1 && sent[0] == 0x110);
    CHECK(ns.Axis[0].Centre == 2000 && ns.Axis[0].Above == 1000 && ns.Axis[0].Below == 900);
    CHECK(ns.Axis[1].Centre == 2100 && ns.Axis[1].Above == 1100 && ns.Axis[1].Below == 800);
    CHECK(ns.Axis[2].Centre == 1800 && ns.Axis[2].Below == 700 && ns.Axis[2].Above == 1200);
    CHECK(ns.Axis[3].Centre == 1900 && ns.Axis[3].Below == 600 && ns.Axis[3].Above == 1300);

    /* The user's calibration replaces only the stick that carries the magic. */
    memset(r, 0, sizeof(r));
    r[0] = 0x21; r[13] = 0x90; r[14] = 0x10; r[15] = 0x10; r[16] = 0x80; r[19] = 22;
    r[20] = 0xB2; r[21] = 0xA1;
    Pack(r + 22, 1500, 1500); Pack(r + 25, 2048, 2048); Pack(r + 28, 1500, 1500);
    Pack(r + 33, 1000, 1000); Pack(r + 36, 500, 500); Pack(r + 39, 500, 500);  /* no magic */
    CHECK(NsStep(&ns, r, 49, &p, sent) == 1 && sent[0] == 0x103);
    CHECK(ns.Axis[0].Centre == 2048 && ns.Axis[0].Above == 1500 && ns.Axis[2].Centre == 1800);

    memset(r, 0, sizeof(r));
    r[0] = 0x21; r[13] = 0x80; r[14] = 0x03;
    CHECK(NsStep(&ns, r, 49, &p, sent) == 1 && sent[0] == 0x130);   /* the lights */

    /* Input. */
    memset(r, 0, sizeof(r));
    r[0] = 0x30;
    Pack(r + 6, 2048, 2048); Pack(r + 9, 1800, 1900);
    CHECK(XpNsParse(&ns, r, 49, &p) == XP_EV_DATA);
    CHECK(p.Buttons == 0 && p.Dpad == 0 && p.LT == 0 && p.RT == 0);
    CHECK(p.LX == 0 && p.LY == -1 && p.RX == 0 && p.RY == -1);
    r[3] = 0x04; XpNsParse(&ns, r, 49, &p); CHECK(p.Buttons == XP_B_A);
    r[3] = 0x08; XpNsParse(&ns, r, 49, &p); CHECK(p.Buttons == XP_B_B);
    r[3] = 0x01; XpNsParse(&ns, r, 49, &p); CHECK(p.Buttons == XP_B_X);
    r[3] = 0x02; XpNsParse(&ns, r, 49, &p); CHECK(p.Buttons == XP_B_Y);
    r[3] = 0xC0; r[4] = 0x1F; r[5] = 0xC0;
    XpNsParse(&ns, r, 49, &p);
    CHECK(p.Buttons == (XP_B_LB | XP_B_RB | XP_B_BACK | XP_B_START | XP_B_LS | XP_B_RS | XP_B_GUIDE));
    CHECK(p.LT == 255 && p.RT == 255);
    r[3] = 0; r[4] = 0x20; r[5] = 0x0F;             /* capture is left out */
    XpNsParse(&ns, r, 49, &p);
    CHECK(p.Buttons == 0 && p.Dpad == (XP_D_UP | XP_D_DOWN | XP_D_LEFT | XP_D_RIGHT));
    Pack(r + 6, 4095, 4095); Pack(r + 9, 0, 0);
    XpNsParse(&ns, r, 49, &p);
    CHECK(p.LX == 32767 && p.LY == -32768 && p.RX == -32768 && p.RY == 32767);
    CHECK(XpNsParse(&ns, r, 11, &p) == 0);

    /* A step is sent again after XP_NS_PATIENCE other reports. */
    XpNsStart(&ns, 0);
    CHECK(NsStep(&ns, 0, 0, &p, sent) == 1);
    for (i = 1; i < XP_NS_PATIENCE; i++)
        CHECK(NsStep(&ns, a3, 2, &p, sent) == 0);
    CHECK(NsStep(&ns, a3, 2, &p, sent) == 1 && sent[0] == 0x8002);

    /* Timeouts: the handshake is asked again and then given up; baud and
     * calibration are left out after three. */
    XpNsReset(&ns);
    XpNsStart(&ns, 0);
    NsStep(&ns, 0, 0, &p, sent);
    for (i = 1; i < XP_NS_TRIES; i++) {
        CHECK(XpNsTimeout(&ns) == 1);
        CHECK(NsStep(&ns, 0, 0, &p, sent) == 1 && sent[0] == 0x8002);
    }
    CHECK(XpNsTimeout(&ns) == 0);
    XpNsStart(&ns, 0);
    NsStep(&ns, a2, 2, &p, sent);
    CHECK(XpNsTimeout(&ns) == 1 && XpNsTimeout(&ns) == 1 && XpNsTimeout(&ns) == 1);
    CHECK(NsStep(&ns, 0, 0, &p, sent) == 1 && sent[0] == 0x8002);     /* past the baud rate */
    NsStep(&ns, a2, 2, &p, sent);
    for (i = 0; i < 6; i++)
        XpNsTimeout(&ns);
    CHECK(NsStep(&ns, 0, 0, &p, sent) == 1 && sent[0] == 0x103);      /* past both reads */
    memset(r, 0, sizeof(r));
    r[0] = 0x21; r[13] = 0x80; r[14] = 0x03;
    CHECK(!XpNsDone(&ns));
    NsStep(&ns, r, 49, &p, sent);
    CHECK(XpNsDone(&ns) && XpNsTimeout(&ns) == 0);
    XpNsIdle(&ns);
    CHECK(!XpNsDone(&ns) && XpNsTimeout(&ns) == 0);

    /* A flash answer for another address is not this step's. */
    XpNsStart(&ns, 0);
    NsStep(&ns, a2, 2, &p, sent); NsStep(&ns, a3, 2, &p, sent); NsStep(&ns, a2, 2, &p, sent);
    memset(r, 0, sizeof(r));
    r[0] = 0x21; r[13] = 0x90; r[14] = 0x10; r[15] = 0x3D; r[16] = 0x60; r[17] = 1; r[19] = 18;
    CHECK(NsStep(&ns, r, 49, &p, sent) == 0);

    /* Implausible calibration keeps the default. */
    XpNsReset(&ns);
    XpNsStart(&ns, 0);
    NsStep(&ns, a2, 2, &p, sent); NsStep(&ns, a3, 2, &p, sent); NsStep(&ns, a2, 2, &p, sent);
    memset(r, 0, sizeof(r));
    r[0] = 0x21; r[13] = 0x90; r[14] = 0x10; r[15] = 0x3D; r[16] = 0x60; r[19] = 18;
    CHECK(NsStep(&ns, r, 49, &p, sent) == 1);
    CHECK(ns.Axis[0].Centre == 2000 && ns.Axis[3].Above == 1500);
}

/* ---- configuration descriptors ---- */

typedef struct CB { XU8 b[512]; unsigned n; } CB;

static void Cfg(CB *c) { memset(c, 0, sizeof(*c)); c->n = 9; c->b[0] = 9; c->b[1] = 2; c->b[4] = 0; c->b[5] = 1; c->b[7] = 0xA0; c->b[8] = 250; }
static void If(CB *c, XU8 num, XU8 alt, XU8 neps, XU8 cl, XU8 sc, XU8 pr)
{
    XU8 *d = c->b + c->n;
    d[0] = 9; d[1] = 4; d[2] = num; d[3] = alt; d[4] = neps; d[5] = cl; d[6] = sc; d[7] = pr; d[8] = 0;
    c->n += 9;
    if (alt == 0) c->b[4]++;
}
static void Ep(CB *c, XU8 addr, XU8 attr, XU16 mps, XU8 interval)
{
    XU8 *d = c->b + c->n;
    d[0] = 7; d[1] = 5; d[2] = addr; d[3] = attr; d[4] = (XU8)mps; d[5] = (XU8)(mps >> 8); d[6] = interval;
    c->n += 7;
}
static void Vend(CB *c, XU8 type, XU8 len)
{
    XU8 *d = c->b + c->n;
    unsigned i;
    d[0] = len; d[1] = type;
    for (i = 2; i < len; i++) d[i] = (XU8)i;
    c->n += len;
}
static void Done(CB *c) { c->b[2] = (XU8)c->n; c->b[3] = (XU8)(c->n >> 8); }

static void TestConfig(void)
{
    CB c;
    XP_CONFIG k;
    unsigned i;

    /* Wired 360 pad: pad, headset, unknown, security. */
    Cfg(&c);
    If(&c, 0, 0, 2, 0xFF, 0x5D, 0x01); Vend(&c, 0x21, 17);
    Ep(&c, 0x81, 3, 32, 4); Ep(&c, 0x01, 3, 32, 8);
    If(&c, 1, 0, 4, 0xFF, 0x5D, 0x03); Vend(&c, 0x21, 27);
    Ep(&c, 0x82, 3, 32, 2); Ep(&c, 0x02, 3, 32, 4); Ep(&c, 0x83, 3, 32, 64); Ep(&c, 0x03, 3, 32, 16);
    If(&c, 2, 0, 1, 0xFF, 0x5D, 0x02); Vend(&c, 0x21, 9);
    Ep(&c, 0x84, 3, 32, 16);
    If(&c, 3, 0, 0, 0xFF, 0xFD, 0x13); Vend(&c, 0x41, 6);
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == 0);
    CHECK(k.NumInterfaces == 4 && k.AllVendor && k.Family == XP_FAM_X360);
    CHECK(k.NumChannels == 1 && k.ChanIface[0] == 0 && k.ChanIn[0] == 0x81 && k.ChanOut[0] == 0x01);
    CHECK(k.Iface[1].NumEndpoints == 4 && k.Iface[3].NumEndpoints == 0);
    CHECK(k.ConfigValue == 1);
    {
        /* SELECT_CONFIGURATION sets: all four interfaces hold 7 endpoints
         * (over xHCI98 3.1.0.0's 4 per device); the pad's own, 2. */
        XU8 idx[XP_MAX_IF];
        unsigned eps, n;
        n = XpSelectSet(&k, 0, idx, &eps);
        CHECK(n == 4 && eps == 7 && idx[0] == 0 && idx[3] == 3);
        n = XpSelectSet(&k, 1, idx, &eps);
        CHECK(n == 1 && eps == 2 && idx[0] == 0);
    }
    /* Truncated, bad total, endpoint count mismatch. */
    CHECK(XpParseConfig(c.b, c.n - 1, &k) == XP_CFG_EBAD);
    c.b[2]--;
    CHECK(XpParseConfig(c.b, c.n, &k) == XP_CFG_EBAD);
    c.b[2]++;
    c.b[9 + 4] = 3;     /* interface 0 declares 3 endpoints */
    CHECK(XpParseConfig(c.b, c.n, &k) == XP_CFG_EBAD);
    c.b[9 + 4] = 2;
    c.b[9 + 9 + 17] = 0;    /* zero-length descriptor */
    CHECK(XpParseConfig(c.b, c.n, &k) == XP_CFG_EBAD);

    /* Receiver: four slots of pad + headset interfaces. */
    Cfg(&c);
    for (i = 0; i < 4; i++) {
        If(&c, (XU8)(2 * i), 0, 2, 0xFF, 0x5D, 0x81); Vend(&c, 0x21, 20);
        Ep(&c, (XU8)(0x81 + 2 * i), 3, 32, 1); Ep(&c, (XU8)(0x01 + 2 * i), 3, 32, 8);
        If(&c, (XU8)(2 * i + 1), 0, 2, 0xFF, 0x5D, 0x82); Vend(&c, 0x21, 20);
        Ep(&c, (XU8)(0x82 + 2 * i), 3, 32, 2); Ep(&c, (XU8)(0x02 + 2 * i), 3, 32, 4);
    }
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == 0);
    CHECK(k.Family == XP_FAM_X360W && k.NumChannels == 4 && k.NumInterfaces == 8);
    {
        XU8 idx[XP_MAX_IF];
        unsigned eps, n = XpSelectSet(&k, 1, idx, &eps);
        /* the four pad slots only, still 8 endpoints: over xHCI98 3.1.0.0's cap */
        CHECK(n == 4 && idx[0] == 0 && idx[1] == 2 && idx[3] == 6 && eps == 8);
    }
    CHECK(k.ChanIface[3] == 6 && k.ChanIn[3] == 0x87 && k.ChanOut[3] == 0x07);

    /* GIP: data, audio with alternate settings, a third interface. */
    Cfg(&c);
    If(&c, 0, 0, 2, 0xFF, 0x47, 0xD0);
    Ep(&c, 0x02, 3, 64, 4); Ep(&c, 0x82, 3, 64, 4);
    If(&c, 1, 0, 0, 0xFF, 0x47, 0xD0);
    If(&c, 1, 1, 2, 0xFF, 0x47, 0xD0);
    Ep(&c, 0x03, 1, 228, 1); Ep(&c, 0x83, 1, 64, 1);
    If(&c, 2, 0, 0, 0xFF, 0x47, 0xD0);
    If(&c, 2, 1, 2, 0xFF, 0x47, 0xD0);
    Ep(&c, 0x04, 2, 64, 0); Ep(&c, 0x84, 2, 64, 0);
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == 0);
    CHECK(k.Family == XP_FAM_GIP && k.NumChannels == 1 && k.NumInterfaces == 3);
    CHECK(k.ChanIn[0] == 0x82 && k.ChanOut[0] == 0x02);
    CHECK(k.Iface[1].NumEndpoints == 0 && k.Iface[2].NumEndpoints == 0);

    /* Original Xbox pad: class 58/42/00, taken whole. */
    Cfg(&c);
    If(&c, 0, 0, 2, 0x58, 0x42, 0x00);
    Ep(&c, 0x81, 3, 32, 4); Ep(&c, 0x02, 3, 32, 4);
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == 0);
    CHECK(k.Family == XP_FAM_XID && k.AllVendor && k.NumChannels == 1);
    CHECK(k.ChanIn[0] == 0x81 && k.ChanOut[0] == 0x02);

    /* Class 0x58 of another subclass is not that pad. */
    Cfg(&c);
    If(&c, 0, 0, 2, 0x58, 0x00, 0x00);
    Ep(&c, 0x81, 3, 32, 4); Ep(&c, 0x02, 3, 32, 4);
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == XP_CFG_ENOPAD);
    CHECK(!k.AllVendor);

    /* A HID interface is the pad's only when the ids name a HID family. */
    Cfg(&c);
    If(&c, 0, 0, 2, 0x03, 0x00, 0x00);
    Ep(&c, 0x02, 3, 64, 1); Ep(&c, 0x81, 3, 64, 1);
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == XP_CFG_ENOPAD);
    CHECK(XpParseConfigFor(c.b, c.n, &k, XP_FAM_X360) == XP_CFG_ENOPAD);
    CHECK(XpParseConfigFor(c.b, c.n, &k, XP_FAM_DS3) == 0);
    CHECK(k.Family == XP_FAM_DS3 && k.AllVendor && k.ChanIn[0] == 0x81 && k.ChanOut[0] == 0x02);

    /* A second interface beside a pad known by its ids: not taken whole. */
    Cfg(&c);
    If(&c, 0, 0, 2, 0x03, 0x00, 0x00);
    Ep(&c, 0x02, 3, 64, 1); Ep(&c, 0x81, 3, 64, 1);
    If(&c, 1, 0, 1, 0x03, 0x01, 0x01);
    Ep(&c, 0x83, 3, 8, 10);
    Done(&c);
    CHECK(XpParseConfigFor(c.b, c.n, &k, XP_FAM_DS3) == 0 && !k.AllVendor);

    /* GIP triple on interface 1 only: not driven. */
    Cfg(&c);
    If(&c, 1, 0, 2, 0xFF, 0x47, 0xD0);
    Ep(&c, 0x02, 3, 64, 4); Ep(&c, 0x82, 3, 64, 4);
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == XP_CFG_ENOPAD);

    /* A composite keyboard + XInput: parsed, AllVendor false. */
    Cfg(&c);
    If(&c, 0, 0, 1, 0x03, 0x01, 0x01);
    Ep(&c, 0x81, 3, 8, 10);
    If(&c, 1, 0, 2, 0xFF, 0x5D, 0x01);
    Ep(&c, 0x82, 3, 32, 4); Ep(&c, 0x02, 3, 32, 8);
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == 0);
    CHECK(!k.AllVendor && k.Family == XP_FAM_X360 && k.ChanIface[0] == 1);

    /* A pad interface whose endpoints are bulk: not driven. */
    Cfg(&c);
    If(&c, 0, 0, 2, 0xFF, 0x5D, 0x01);
    Ep(&c, 0x81, 2, 64, 0); Ep(&c, 0x01, 2, 64, 0);
    Done(&c);
    CHECK(XpParseConfig(c.b, c.n, &k) == XP_CFG_ENOPAD);

    /* Not a configuration descriptor. */
    c.b[1] = 1;
    CHECK(XpParseConfig(c.b, c.n, &k) == XP_CFG_EBAD);
}

/* ---- report descriptor and reports ---- */

static void CheckDescriptor(const XP_OPTIONS *o, unsigned cols)
{
    XU8 d[XP_REPORT_DESC_MAX];
    unsigned n = XpBuildReportDescriptor(o, cols, d, sizeof(d)), i, axes = 0, buttons = 0, hats = 0;
    HIDINFO h;
    XP_LAYOUT lay;
    XpLayoutOf(o, &lay);
    CHECK(n > 0);
    HidRead(d, n, &h);
    CHECK(h.Error == 0);
    CHECK(h.Collections == cols);
    for (i = 0; i < cols && i < 8; i++)
        CHECK(h.TopUsage[i] == o->TopUsage);
    for (i = 0; i <= cols; i++) {
        unsigned rid = cols > 1 ? i : 0;
        if (cols > 1 && i == 0) { CHECK(h.ReportBits[0] == 0); continue; }
        if (cols == 1 && i > 0) break;
        CHECK(h.ReportBits[rid] == lay.ReportLen * 8);
    }
    for (i = 0; i < h.NumFields; i++) {
        const FIELD *f = &h.Field[i];
        if (f->ReportId > 1) continue;      /* collection 1 suffices */
        if (f->Const) continue;
        /* 98 SE's parser reads a value field as signed in its report size:
         * the logical range must fit that (98 SE leg). */
        if (f->Page == 1)
            CHECK(f->LogMin >= -(1L << (f->Size - 1)) && f->LogMax <= (1L << (f->Size - 1)) - 1);
        if (f->Page == 1 && f->Usage >= 0x30 && f->Usage <= 0x35) {
            CHECK(f->Size == 16 && f->LogMin == 0 && f->LogMax == 32767);
            CHECK(f->Usage == lay.AxisUsage[axes]);
            axes++;
        } else if (f->Page == 1 && f->Usage == 0x39) {
            CHECK(f->Size == 4 && f->LogMax == 7 && f->Null);
            hats++;
        } else if (f->Page == 9) {
            CHECK(f->Size == 1 && f->Usage == buttons + 1);
            buttons++;
        } else {
            CHECK(0);
        }
    }
    CHECK(axes == lay.NumAxes && hats == 1 && buttons == lay.NumButtons);
}

static void TestDescriptors(void)
{
    XP_OPTIONS o;
    unsigned layout, tb, g, top, cols;
    for (layout = 0; layout < 3; layout++)
        for (tb = 0; tb < 2; tb++)
            for (g = 0; g < 2; g++)
                for (top = 4; top <= 5; top++)
                    for (cols = 1; cols <= 4; cols++) {
                        XpOptionsUnset(&o);
                        o.Layout = layout; o.TriggerButtons = tb; o.GuideButton = g; o.TopUsage = top;
                        XpOptionsResolve(&o, 0);
                        CheckDescriptor(&o, cols);
                    }
    XpOptionsUnset(&o);
    XpOptionsResolve(&o, 0);
    CHECK(XpBuildReportDescriptor(&o, 0, 0, 0) == 0);
    CHECK(XpBuildReportDescriptor(&o, 5, 0, 0) == 0);
    {
        XU8 small[20];
        CHECK(XpBuildReportDescriptor(&o, 1, small, sizeof(small)) == 0);
    }
}

static void TestOptions(void)
{
    XP_OPTIONS o;
    XpOptionsUnset(&o);
    XpOptionsResolve(&o, 0);
    CHECK(o.Layout == 0 && o.TriggerButtons == 0 && o.TriggerThreshold == 30 &&
          o.TopUsage == 5 && o.GuideButton == 1 && o.Deadzone == 0);
    XpOptionsUnset(&o);
    o.Layout = 1;
    XpOptionsResolve(&o, 0);
    CHECK(o.TriggerButtons == 1);
    XpOptionsUnset(&o);
    XpOptionsResolve(&o, XP_F_TRIGBTN);
    CHECK(o.TriggerButtons == 1 && o.Layout == 0);
    XpOptionsUnset(&o);
    o.Layout = 7; o.TriggerButtons = 9; o.TriggerThreshold = 999; o.TopUsage = 3;
    o.GuideButton = 0; o.Deadzone = 99999;
    XpOptionsResolve(&o, 0);
    CHECK(o.Layout == 0 && o.TriggerButtons == 1 && o.TriggerThreshold == 254 &&
          o.TopUsage == 5 && o.GuideButton == 0 && o.Deadzone == 32767);
}

static void TestHat(void)
{
    CHECK(XpHatOf(0) == 8);
    CHECK(XpHatOf(XP_D_UP) == 0);
    CHECK(XpHatOf(XP_D_UP | XP_D_RIGHT) == 1);
    CHECK(XpHatOf(XP_D_RIGHT) == 2);
    CHECK(XpHatOf(XP_D_DOWN | XP_D_RIGHT) == 3);
    CHECK(XpHatOf(XP_D_DOWN) == 4);
    CHECK(XpHatOf(XP_D_DOWN | XP_D_LEFT) == 5);
    CHECK(XpHatOf(XP_D_LEFT) == 6);
    CHECK(XpHatOf(XP_D_UP | XP_D_LEFT) == 7);
    CHECK(XpHatOf(XP_D_UP | XP_D_DOWN) == 8);
    CHECK(XpHatOf(XP_D_LEFT | XP_D_RIGHT | XP_D_UP) == 0);
}

static void TestReports(void)
{
    XP_OPTIONS o;
    XP_PAD pad;
    XU8 d[XP_REPORT_DESC_MAX], r[XP_REPORT_MAX];
    HIDINFO h;
    unsigned n, rn;

    /* Layout 0 on a 360 pad: rest state. */
    XpOptionsUnset(&o);
    XpOptionsResolve(&o, 0);
    n = XpBuildReportDescriptor(&o, 1, d, sizeof(d));
    HidRead(d, n, &h);
    XpPadReset(&pad, 255);
    rn = XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(rn == 13);
    CHECK(FieldValue(&h, 0, 1, 0x30, r) == AX(32768));
    CHECK(FieldValue(&h, 0, 1, 0x31, r) == AX(32768));
    CHECK(FieldValue(&h, 0, 1, 0x32, r) == AX(32768));
    CHECK(FieldValue(&h, 0, 1, 0x33, r) == AX(32768));
    CHECK(FieldValue(&h, 0, 1, 0x34, r) == AX(32768));
    CHECK(FieldValue(&h, 0, 1, 0x35, r) == AX(-1));
    CHECK(FieldValue(&h, 0, 1, 0x39, r) == 8);
    CHECK(FieldValue(&h, 0, 9, 1, r) == 0);
    /* Full LT: 32768 + 255*128; full RT: 32768 - 255*128. */
    pad.LT = 255;
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 1, 0x32, r) == AX(32768 + 255 * 128));
    pad.LT = 0; pad.RT = 255;
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 1, 0x32, r) == AX(32768 - 255 * 128));
    /* 10-bit: * 32. */
    pad.TriggerMax = 1023; pad.LT = 1023; pad.RT = 0;
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 1, 0x32, r) == AX(32768 + 1023 * 32));
    /* Sticks: extremes, Y up is 0. */
    XpPadReset(&pad, 255);
    pad.LX = -32768; pad.LY = -32768; pad.RX = 32767; pad.RY = 32767;
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 1, 0x30, r) == AX(0) && FieldValue(&h, 0, 1, 0x31, r) == AX(0));
    CHECK(FieldValue(&h, 0, 1, 0x33, r) == AX(65535) && FieldValue(&h, 0, 1, 0x34, r) == AX(65535));
    /* Buttons in design order, Guide 11. */
    XpPadReset(&pad, 255);
    pad.Buttons = XP_B_A | XP_B_Y | XP_B_START | XP_B_RS | XP_B_GUIDE;
    pad.Dpad = XP_D_DOWN | XP_D_LEFT;
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 9, 1, r) == 1 && FieldValue(&h, 0, 9, 2, r) == 0);
    CHECK(FieldValue(&h, 0, 9, 4, r) == 1 && FieldValue(&h, 0, 9, 8, r) == 1);
    CHECK(FieldValue(&h, 0, 9, 10, r) == 1 && FieldValue(&h, 0, 9, 11, r) == 1);
    CHECK(FieldValue(&h, 0, 9, 12, r) == -1);
    CHECK(FieldValue(&h, 0, 1, 0x39, r) == 5);
    CHECK((r[10] & 0xF0) == 0);         /* hat padding */
    CHECK((r[12] & 0xF8) == 0);         /* button padding (11 buttons) */

    /* Layout 2 with trigger buttons, report ids (receiver slot 3). */
    XpOptionsUnset(&o);
    o.Layout = 2; o.TriggerButtons = 1; o.TriggerThreshold = 30;
    XpOptionsResolve(&o, 0);
    n = XpBuildReportDescriptor(&o, 4, d, sizeof(d));
    HidRead(d, n, &h);
    XpPadReset(&pad, 255);
    pad.LT = 31; pad.RT = 30;
    rn = XpBuildReport(&o, &pad, 3, r, sizeof(r));
    CHECK(rn == 1 + 12 + 1 + 2 && r[0] == 3);
    CHECK(FieldValue(&h, 3, 1, 0x32, r) == AX((31L * 65535) / 255));
    CHECK(FieldValue(&h, 3, 1, 0x35, r) == AX((30L * 65535) / 255));
    CHECK(FieldValue(&h, 3, 9, 12, r) == 1);    /* LT 31 > 30 */
    CHECK(FieldValue(&h, 3, 9, 13, r) == 0);    /* RT 30 is not > 30 */
    pad.LT = 255;
    XpBuildReport(&o, &pad, 3, r, sizeof(r));
    CHECK(FieldValue(&h, 3, 1, 0x32, r) == AX(65535));

    /* Layout 1: right stick on Z/Rz, trigger buttons by default. */
    XpOptionsUnset(&o);
    o.Layout = 1;
    XpOptionsResolve(&o, 0);
    n = XpBuildReportDescriptor(&o, 1, d, sizeof(d));
    HidRead(d, n, &h);
    XpPadReset(&pad, 1023);
    pad.RX = -100; pad.RY = 100; pad.RT = 1023;
    rn = XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(rn == 11);
    CHECK(FieldValue(&h, 0, 1, 0x32, r) == AX(32668) && FieldValue(&h, 0, 1, 0x35, r) == AX(32868));
    CHECK(FieldValue(&h, 0, 1, 0x33, r) == AX(-1));
    CHECK(FieldValue(&h, 0, 9, 13, r) == 1 && FieldValue(&h, 0, 9, 12, r) == 0);

    /* Guide off: triggers become buttons 11, 12. */
    XpOptionsUnset(&o);
    o.GuideButton = 0; o.TriggerButtons = 1;
    XpOptionsResolve(&o, 0);
    n = XpBuildReportDescriptor(&o, 1, d, sizeof(d));
    HidRead(d, n, &h);
    XpPadReset(&pad, 255);
    pad.Buttons = XP_B_GUIDE; pad.LT = 255;
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 9, 11, r) == 1 && FieldValue(&h, 0, 9, 12, r) == 0);
    CHECK(FieldValue(&h, 0, 9, 13, r) == -1);

    /* Deadzone: inside cut to centre, outside untouched. */
    XpOptionsUnset(&o);
    o.Deadzone = 8000;
    XpOptionsResolve(&o, 0);
    n = XpBuildReportDescriptor(&o, 1, d, sizeof(d));
    HidRead(d, n, &h);
    XpPadReset(&pad, 255);
    pad.LX = 5000; pad.LY = -6000;      /* radius 7810 */
    pad.RX = 6000; pad.RY = 6000;       /* radius 8485 */
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 1, 0x30, r) == AX(32768) && FieldValue(&h, 0, 1, 0x31, r) == AX(32768));
    CHECK(FieldValue(&h, 0, 1, 0x33, r) == AX(38768) && FieldValue(&h, 0, 1, 0x34, r) == AX(38768));
    pad.LX = -32768; pad.LY = -32768;
    o.Deadzone = 32767;
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 1, 0x30, r) == AX(0));

    /* Buffer too small. */
    CHECK(XpBuildReport(&o, &pad, 0, r, 12) == 0);
    CHECK(XpBuildReport(&o, &pad, 1, r, 13) == 0);
}

/* The end-to-end path a driver takes: packet, parser, report. */
/* 98 SE's joyhid refuses Rx/Ry (guest legs): on 9x the right stick
 * moves to Rz/Slider (layout 0), Slider/Dial (layout 2); NT keeps Rx/Ry.
 * The descriptor and the report agree on the new usages. */
static void TestWin9xUsages(void)
{
    static const XU8 nt0[5] = { 0x30, 0x31, 0x32, 0x33, 0x34 };
    static const XU8 w90[5] = { 0x30, 0x31, 0x32, 0x35, 0x36 };
    static const XU8 nt2[6] = { 0x30, 0x31, 0x33, 0x34, 0x32, 0x35 };
    static const XU8 w92[6] = { 0x30, 0x31, 0x36, 0x37, 0x32, 0x35 };
    static const XU8 l1[4] = { 0x30, 0x31, 0x32, 0x35 };
    XP_OPTIONS o;
    XP_LAYOUT lay;
    XP_PAD pad;
    XU8 d[XP_REPORT_DESC_MAX], r[XP_REPORT_MAX];
    HIDINFO h;
    unsigned layout, w, i, n;
    for (layout = 0; layout < 3; layout++)
        for (w = 0; w < 2; w++) {
            const XU8 *want = layout == 0 ? (w ? w90 : nt0) : layout == 2 ? (w ? w92 : nt2) : l1;
            XpOptionsUnset(&o);
            o.Layout = layout;
            o.Win9x = w;
            XpOptionsResolve(&o, 0);
            XpLayoutOf(&o, &lay);
            for (i = 0; i < lay.NumAxes; i++)
                CHECK(lay.AxisUsage[i] == want[i]);
            n = XpBuildReportDescriptor(&o, 1, d, sizeof(d));
            CHECK(n > 0);
            HidRead(d, n, &h);
            CHECK(h.Error == 0);
            for (i = 0; i < h.NumFields; i++)
                if (h.Field[i].Page == 1 && !h.Field[i].Const)
                    CHECK(h.Field[i].Usage != 0x33 || !w);
            /* the right stick's X reaches its usage in the report */
            XpPadReset(&pad, 255);
            pad.RX = 32767;
            n = XpBuildReport(&o, &pad, 0, r, sizeof(r));
            CHECK(n == lay.ReportLen);
            if (layout != 1)
                CHECK(FieldValue(&h, 0, 1, layout == 0 ? (w ? 0x35 : 0x33) : (w ? 0x36 : 0x33), r) == AX(65535));
        }
}

/* Windows 98 First Edition reads four axes: any layout becomes the one with
 * both sticks whole, the triggers its buttons. */
static void TestFourAxes(void)
{
    static const XU32 layouts[] = { 0, 1, 2, XP_OPT_UNSET };
    XP_OPTIONS o;
    XP_LAYOUT lay;
    unsigned i;
    for (i = 0; i < 4; i++) {
        XpOptionsUnset(&o);
        CHECK(o.FourAxes == 0);
        o.Layout = layouts[i];
        o.Win9x = o.FourAxes = 1;
        XpOptionsResolve(&o, 0);
        XpLayoutOf(&o, &lay);
        CHECK(o.Layout == 1 && o.TriggerButtons == 1 && lay.NumAxes == 4 && lay.NumButtons == 13);
    }
}

static void TestPipeline(void)
{
    XP_OPTIONS o;
    XP_PAD pad;
    XU8 d[XP_REPORT_DESC_MAX], r[XP_REPORT_MAX], p[20], ack[XP_PKT_LEN];
    HIDINFO h;
    unsigned n, ackLen;

    XpOptionsUnset(&o);
    XpOptionsResolve(&o, 0);
    n = XpBuildReportDescriptor(&o, 1, d, sizeof(d));
    HidRead(d, n, &h);
    XpPadReset(&pad, 1023);
    memset(p, 0, sizeof(p));
    p[0] = 0x20; p[4] = 0x20; p[5] = 0x01; p[8] = 0xFF; p[9] = 0x03;
    p[12] = 0xFF; p[13] = 0x7F;         /* LY raw 32767 (up) */
    CHECK(XpGipParse(p, 18, &pad, ack, &ackLen) == XP_EV_DATA);
    XpBuildReport(&o, &pad, 0, r, sizeof(r));
    CHECK(FieldValue(&h, 0, 9, 2, r) == 1);             /* B */
    CHECK(FieldValue(&h, 0, 1, 0x39, r) == 0);          /* up */
    CHECK(FieldValue(&h, 0, 1, 0x32, r) == AX(32768 - 1023 * 32));
    CHECK(FieldValue(&h, 0, 1, 0x31, r) == AX(0));          /* stick up */
}

static int PrintIds(const char *set)
{
    unsigned i, n = XpDeviceCount(), fam;
    if (!strcmp(set, "x360c")) {
        /* The ids x360c lists, for the INF check to hold its own list to. */
        for (i = 0; i < XpX360cCount(); i++) {
            XU16 v, p;
            XpX360cAt(i, &v, &p);
            printf("USB\\VID_%04X&PID_%04X\n", v, p);
        }
        return 0;
    }
    if (!strcmp(set, "x360")) fam = XP_FAM_X360;
    else if (!strcmp(set, "x360w")) fam = XP_FAM_X360W;
    else if (!strcmp(set, "gip")) fam = XP_FAM_GIP;
    else if (!strcmp(set, "xid")) fam = XP_FAM_XID;
    else if (!strcmp(set, "ds3")) fam = XP_FAM_DS3;
    else if (!strcmp(set, "nspro")) fam = XP_FAM_NSPRO;
    else return 2;
    for (i = 0; i < n; i++) {
        const XP_DEVICE *d = XpDeviceAt(i);
        if (d->Family != fam || (d->Flags & XP_F_NOINF))
            continue;
        printf("USB\\VID_%04X&PID_%04X\n", d->Vid, d->Pid);
    }
    return 0;
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcupdtsBody)
{
    if (argc == 3 && !strcmp(argv[1], "ids"))
        return PrintIds(argv[2]);
    TestX360();
    TestX360w();
    TestGip();
    TestXid();
    TestDs3();
    TestNs();
    TestDevtab();
    TestConfig();
    TestOptions();
    TestHat();
    TestDescriptors();
    TestReports();
    TestPipeline();
    TestWin9xUsages();
    TestFourAxes();
    printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
