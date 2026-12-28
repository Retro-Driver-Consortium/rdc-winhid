/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcupad: the Nintendo Switch Pro Controller on USB.
 *
 * The USB commands, subcommands, calibration addresses and layout and the
 * input report follow Linux drivers/hid/hid-nintendo.c v6.12 (joycon_init,
 * joycon_send_usb, joycon_send_subcmd, joycon_request_calibration,
 * joycon_read_stick_calibration, joycon_parse_report), SPDX GPL-2.0+.
 * That file's notice:
 *
 * Copyright (c) 2019-2021 Daniel J. Ogorchock <djogorchock@gmail.com>
 * Portions Copyright (c) 2020 Nadia Holmquist Pedersen <nadia@nhp.sh>
 * Copyright (c) 2022 Emily Strickland <linux@emily.st>
 * Copyright (c) 2023 Ryan McClelland <rymcclel@gmail.com>
 *
 * The pad says nothing useful until the USB handshake is done. Each step
 * waits for the pad's answer and is sent again after a timeout (the driver's
 * start, XpNsTimeout) or, once the transfers run on their own, after
 * XP_NS_PATIENCE other reports. As in Linux the pad goes on without the
 * baud rate change and without calibration when those are not answered.
 * The rumble motors stay off and the motion sensors are not enabled.
 */
#include "rdcupdco.h"

enum {
    NS_IDLE,
    NS_HANDSHAKE,       /* 80 02, answered 81 02 */
    NS_BAUD,            /* 80 03, answered 81 03 */
    NS_HANDSHAKE2,      /* 80 02 */
    NS_FACTORY,         /* flash read, factory stick calibration */
    NS_USER,            /* flash read, the user's calibration */
    NS_MODE,            /* report mode 0x30 */
    NS_RUN
};

#define NS_USB_CMD      0x80
#define NS_USB_REPLY    0x81
#define NS_OUT_SUBCMD   0x01
#define NS_IN_REPLY     0x21
#define NS_IN_FULL      0x30
#define NS_SUB_MODE     0x03
#define NS_SUB_FLASH    0x10
#define NS_SUB_LIGHTS   0x30

#define NS_FACTORY_ADDR 0x603DUL    /* left 9 bytes, then right 9 */
#define NS_FACTORY_LEN  18
#define NS_USER_ADDR    0x8010UL    /* B2 A1, left 9, B2 A1, right 9 */
#define NS_USER_LEN     22

/* What XpNsNext still has to send, one bit each, sent from bit 0 up. */
#define NS_S_CMD        0x01        /* the step's own packet */
#define NS_S_NOTIMEOUT  0x02        /* 80 04: stay on USB; never answered */
#define NS_S_FACTORY    0x04
#define NS_S_LIGHTS     0x08

static void DefaultCal(XP_NS_AXIS *a)
{
    a->Centre = 2000;
    a->Above = 1500;
    a->Below = 1500;
}

void XpNsReset(XP_NS *ns)
{
    unsigned i;
    ns->Step = NS_IDLE;
    ns->Send = 0;
    ns->Waited = 0;
    ns->Tries = 0;
    ns->Count = 0;
    ns->Player = 0;
    for (i = 0; i < 4; i++)
        DefaultCal(&ns->Axis[i]);
}

void XpNsStart(XP_NS *ns, unsigned player)
{
    ns->Step = NS_HANDSHAKE;
    ns->Send = NS_S_CMD;
    ns->Waited = 0;
    ns->Tries = 0;
    ns->Player = (XU8)(player % 4);
}

void XpNsIdle(XP_NS *ns)
{
    ns->Step = NS_IDLE;
    ns->Send = 0;
}

int XpNsDone(const XP_NS *ns)
{
    return ns->Step == NS_RUN;
}

/* Output report 0x01: packet number, both motors at rest, the subcommand. */
static unsigned Subcommand(XP_NS *ns, XU8 *out, XU8 sub, const XU8 *arg, unsigned n)
{
    static const XU8 rest[8] = { 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40 };
    unsigned i;
    out[0] = NS_OUT_SUBCMD;
    out[1] = (XU8)(ns->Count++ & 0x0F);
    for (i = 0; i < 8; i++)
        out[2 + i] = rest[i];
    out[10] = sub;
    for (i = 0; i < n; i++)
        out[11 + i] = arg[i];
    return 11 + n;
}

static unsigned FlashRead(XP_NS *ns, XU8 *out, XU32 addr, XU8 len)
{
    XU8 arg[5];
    arg[0] = (XU8)addr;
    arg[1] = (XU8)(addr >> 8);
    arg[2] = 0;
    arg[3] = 0;
    arg[4] = len;
    return Subcommand(ns, out, NS_SUB_FLASH, arg, 5);
}

static unsigned UsbCommand(XU8 *out, XU8 cmd)
{
    out[0] = NS_USB_CMD;
    out[1] = cmd;
    return 2;
}

static unsigned StepPacket(XP_NS *ns, XU8 *out)
{
    XU8 mode = NS_IN_FULL;
    switch (ns->Step) {
    case NS_HANDSHAKE:
    case NS_HANDSHAKE2: return UsbCommand(out, 0x02);
    case NS_BAUD:       return UsbCommand(out, 0x03);
    case NS_FACTORY:    return FlashRead(ns, out, NS_FACTORY_ADDR, NS_FACTORY_LEN);
    case NS_USER:       return FlashRead(ns, out, NS_USER_ADDR, NS_USER_LEN);
    case NS_MODE:       return Subcommand(ns, out, NS_SUB_MODE, &mode, 1);
    }
    return 0;
}

unsigned XpNsNext(XP_NS *ns, XU8 *out)
{
    XU8 light;
    if (ns->Send & NS_S_CMD) {
        ns->Send &= (XU8)~NS_S_CMD;
        return StepPacket(ns, out);
    }
    if (ns->Send & NS_S_NOTIMEOUT) {
        ns->Send &= (XU8)~NS_S_NOTIMEOUT;
        return UsbCommand(out, 0x04);
    }
    if (ns->Send & NS_S_FACTORY) {
        ns->Send &= (XU8)~NS_S_FACTORY;
        return StepPacket(ns, out);
    }
    if (ns->Send & NS_S_LIGHTS) {
        ns->Send &= (XU8)~NS_S_LIGHTS;
        light = (XU8)(1 << ns->Player);
        return Subcommand(ns, out, NS_SUB_LIGHTS, &light, 1);
    }
    return 0;
}

/* Two 12-bit values packed into three bytes. */
static void Pair(const XU8 *p, XU16 *a, XU16 *b)
{
    *a = (XU16)(p[0] | ((p[1] & 0x0F) << 8));
    *b = (XU16)((p[1] >> 4) | (p[2] << 4));
}

/* A stick's 9 calibration bytes: for the left stick the distance above the
 * centre, the centre, the distance below; for the right one the centre,
 * below, above. An implausible block keeps what is there. */
static void SetCal(XP_NS *ns, const XU8 *raw, int left)
{
    XP_NS_AXIS x, y;
    unsigned stick = left ? 0 : 2;
    Pair(raw + (left ? 0 : 6), &x.Above, &y.Above);
    Pair(raw + (left ? 3 : 0), &x.Centre, &y.Centre);
    Pair(raw + (left ? 6 : 3), &x.Below, &y.Below);
    if (!x.Above || !x.Below || x.Below > x.Centre || x.Centre + x.Above > 4095 ||
        !y.Above || !y.Below || y.Below > y.Centre || y.Centre + y.Above > 4095)
        return;
    ns->Axis[stick] = x;
    ns->Axis[stick + 1] = y;
}

static XS16 Stick12(XU16 v, const XP_NS_AXIS *a)
{
    XS32 d = (XS32)v - (XS32)a->Centre;
    if (d >= 0) {
        if (d >= (XS32)a->Above)
            return 32767;
        return (XS16)((d * 32767L) / (XS32)a->Above);
    }
    if (-d >= (XS32)a->Below)
        return -32768;
    return (XS16)-((-d * 32768L) / (XS32)a->Below);
}

/* Bytes 3 to 11 of the reports 0x30 and 0x21. The face buttons go by their
 * place on the pad, as on the other pads: B below is button 1. */
static void Input(const XP_NS *ns, const XU8 *data, XP_PAD *pad)
{
    XU16 b = 0, x, y;
    XU8 d = 0, k;
    k = data[3];
    if (k & 0x01) b |= XP_B_X;          /* Y, left */
    if (k & 0x02) b |= XP_B_Y;          /* X, top */
    if (k & 0x04) b |= XP_B_A;          /* B, bottom */
    if (k & 0x08) b |= XP_B_B;          /* A, right */
    if (k & 0x40) b |= XP_B_RB;         /* R */
    pad->RT = (XU16)((k & 0x80) ? 255 : 0);     /* ZR */
    k = data[4];
    if (k & 0x01) b |= XP_B_BACK;       /* minus */
    if (k & 0x02) b |= XP_B_START;      /* plus */
    if (k & 0x04) b |= XP_B_RS;
    if (k & 0x08) b |= XP_B_LS;
    if (k & 0x10) b |= XP_B_GUIDE;      /* HOME */
    k = data[5];
    if (k & 0x01) d |= XP_D_DOWN;
    if (k & 0x02) d |= XP_D_UP;
    if (k & 0x04) d |= XP_D_RIGHT;
    if (k & 0x08) d |= XP_D_LEFT;
    if (k & 0x40) b |= XP_B_LB;         /* L */
    pad->LT = (XU16)((k & 0x80) ? 255 : 0);     /* ZL */
    pad->Buttons = b;
    pad->Dpad = d;
    pad->TriggerMax = 255;
    /* The pad's Y grows upwards; the report's grows downwards. */
    Pair(data + 6, &x, &y);
    pad->LX = Stick12(x, &ns->Axis[0]);
    pad->LY = (XS16)~Stick12(y, &ns->Axis[1]);
    Pair(data + 9, &x, &y);
    pad->RX = Stick12(x, &ns->Axis[2]);
    pad->RY = (XS16)~Stick12(y, &ns->Axis[3]);
    pad->Present = 1;
}

static void Advance(XP_NS *ns, XU8 step, XU8 send)
{
    ns->Step = step;
    ns->Send = send;
    ns->Waited = 0;
    ns->Tries = 0;
}

/* The step's answer has not come: ask again, or go on without a step the
 * pad can do without. */
static void Retry(XP_NS *ns)
{
    ns->Waited = 0;
    if (ns->Tries < 255)
        ns->Tries++;
    if (ns->Tries < XP_NS_OPTIONAL_TRIES) {
        ns->Send |= NS_S_CMD;
        return;
    }
    switch (ns->Step) {
    case NS_BAUD:    Advance(ns, NS_HANDSHAKE2, NS_S_CMD); break;
    case NS_FACTORY: Advance(ns, NS_USER, NS_S_CMD); break;
    case NS_USER:    Advance(ns, NS_MODE, NS_S_CMD); break;
    default:         ns->Send |= NS_S_CMD; break;
    }
}

int XpNsTimeout(XP_NS *ns)
{
    if (ns->Step == NS_IDLE || ns->Step == NS_RUN)
        return 0;
    if ((ns->Step == NS_HANDSHAKE || ns->Step == NS_HANDSHAKE2 || ns->Step == NS_MODE) &&
        ns->Tries + 1 >= XP_NS_TRIES)
        return 0;
    Retry(ns);
    return 1;
}

/* A flash read's answer: ack at 13, subcommand at 14, address at 15, length
 * at 19, the bytes from 20. */
static int FlashData(const XU8 *data, unsigned len, XU32 addr, unsigned n)
{
    return len >= 20 + n && data[14] == NS_SUB_FLASH && (data[13] & 0x80) &&
        data[15] == (XU8)addr && data[16] == (XU8)(addr >> 8) && data[17] == 0 && data[18] == 0 &&
        data[19] == n;
}

unsigned XpNsParse(XP_NS *ns, const XU8 *data, unsigned len, XP_PAD *pad)
{
    unsigned ev = 0;
    int answered = 0;
    if (len < 2)
        return 0;
    if ((data[0] == NS_IN_FULL || data[0] == NS_IN_REPLY) && len >= 12) {
        Input(ns, data, pad);
        ev = XP_EV_DATA;
    }
    switch (ns->Step) {
    case NS_HANDSHAKE:
        if (data[0] == NS_USB_REPLY && data[1] == 0x02) {
            Advance(ns, NS_BAUD, NS_S_CMD);
            answered = 1;
        }
        break;
    case NS_BAUD:
        if (data[0] == NS_USB_REPLY && data[1] == 0x03) {
            Advance(ns, NS_HANDSHAKE2, NS_S_CMD);
            answered = 1;
        }
        break;
    case NS_HANDSHAKE2:
        if (data[0] == NS_USB_REPLY && data[1] == 0x02) {
            Advance(ns, NS_FACTORY, NS_S_NOTIMEOUT | NS_S_FACTORY);
            answered = 1;
        }
        break;
    case NS_FACTORY:
        if (data[0] == NS_IN_REPLY && FlashData(data, len, NS_FACTORY_ADDR, NS_FACTORY_LEN)) {
            SetCal(ns, data + 20, 1);
            SetCal(ns, data + 29, 0);
            Advance(ns, NS_USER, NS_S_CMD);
            answered = 1;
        }
        break;
    case NS_USER:
        if (data[0] == NS_IN_REPLY && FlashData(data, len, NS_USER_ADDR, NS_USER_LEN)) {
            if (data[20] == 0xB2 && data[21] == 0xA1)
                SetCal(ns, data + 22, 1);
            if (data[31] == 0xB2 && data[32] == 0xA1)
                SetCal(ns, data + 33, 0);
            Advance(ns, NS_MODE, NS_S_CMD);
            answered = 1;
        }
        break;
    case NS_MODE:
        if (data[0] == NS_IN_REPLY && len >= 15 && data[14] == NS_SUB_MODE && (data[13] & 0x80)) {
            Advance(ns, NS_RUN, NS_S_LIGHTS);
            answered = 1;
        }
        break;
    default:
        return ev;
    }
    if (!answered && ++ns->Waited >= XP_NS_PATIENCE)
        Retry(ns);
    return ev;
}
