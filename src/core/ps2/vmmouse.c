/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * vmmouse.c - VMware absolute virtual mouse, record 0027 section 7. The
 * backdoor commands, their values and the queue records follow Linux v6.12
 * drivers/input/mouse/vmmouse.c and vmmouse.h, with that driver's notice:
 *
 * Driver for Virtual PS/2 Mouse on VMware and QEMU hypervisors.
 *
 * Copyright (C) 2014, VMware, Inc. All Rights Reserved.
 *
 * Twin device code is hugely inspired by the ALPS driver.
 * Authors:
 *   Dmitry Torokhov <dmitry.torokhov@gmail.com>
 *   Thomas Hellstrom <thellstrom@vmware.com>
 *
 * The gate, the deferred queue read, the fallback and the delivery are this
 * repository's.
 */
#include "ps2priv.h"

static BOOLEAN Starts(const char *Text)
{
    static const char name[] = "VMware";
    int i;

    for (i = 0; name[i]; i++) {
        if (Text[i] != name[i]) return FALSE;
    }
    return TRUE;
}

BOOLEAN Ps2VmwareListed(const WH_PS2_IDENTITY *Id)
{
    return (BOOLEAN)(Starts(Id->manufacturer) || Starts(Id->product));
}

#if PS2_FAM_VMMOUSE

#define VMW_MAGIC               0x564D5868UL
#define VMW_PORT                0x5658UL

#define VMW_CMD_GETVERSION      10UL
#define VMW_CMD_DATA            39UL
#define VMW_CMD_STATUS          40UL
#define VMW_CMD_COMMAND         41UL
#define VMW_CMD_RESTRICT        86UL

#define VMMOUSE_ENABLE          0x45414552UL
#define VMMOUSE_DISABLE         0x000000F5UL
#define VMMOUSE_ABSOLUTE        0x53424152UL
#define VMMOUSE_RESTRICT_CPL0   1UL
#define VMMOUSE_VERSION_ID      0x3442554AUL
#define VMMOUSE_STATUS_ERROR    0xFFFF0000UL
#define VMMOUSE_REL             0x00010000UL    /* flags of a queued record */
#define VMMOUSE_LEFT            0x20UL
#define VMMOUSE_RIGHT           0x10UL
#define VMMOUSE_MIDDLE          0x08UL

#ifdef PS2_DOS9X
/* per service: DOS and 9x read in the interrupt's path */
#define VMMOUSE_RECORDS         16
#else
#define VMMOUSE_RECORDS         255             /* per service, as Linux */
#endif
#define VMMOUSE_GAP_MS          40

/* One backdoor command: B is its argument; R gets the registers back. */
static BOOLEAN Call(ULONG Command, ULONG B, wh_u32 R[WH_VMW_REGS])
{
    R[WH_VMW_EAX] = VMW_MAGIC;
    R[WH_VMW_EBX] = (wh_u32)B;
    R[WH_VMW_ECX] = (wh_u32)Command;
    R[WH_VMW_EDX] = VMW_PORT;
    R[WH_VMW_ESI] = R[WH_VMW_EDI] = 0;
    return (BOOLEAN)(wh_vmw_backdoor(R) == WH_OK);
}

/* Nothing but the answer of the processor or of the firmware opens the port
   (section 7): on any other machine no IN reaches it. A processor that names
   its hypervisor is believed over the system strings. */
static BOOLEAN IsVmware(const WH_PS2_IDENTITY *Id)
{
    wh_u32 sig[3];

    if (wh_ps2_hypervisor(sig) == WH_OK)
        return (BOOLEAN)(sig[0] == 0x61774D56UL && sig[1] == 0x4D566572UL &&   /* "VMwa" "reVM" */
                         sig[2] == 0x65726177UL);                             /* "ware" */
    return (BOOLEAN)(Id && Ps2VmwareListed(Id));
}

static void Disable(void)
{
    wh_u32 r[WH_VMW_REGS];

    (void)Call(VMW_CMD_COMMAND, VMMOUSE_DISABLE, r);
    (void)Call(VMW_CMD_STATUS, 0, r);
}

/* vmmouse_enable: the version id is the first thing an enabled device queues. */
static BOOLEAN Enable(void)
{
    wh_u32 r[WH_VMW_REGS];

    if (!Call(VMW_CMD_COMMAND, VMMOUSE_ENABLE, r) || !Call(VMW_CMD_STATUS, 0, r) ||
        !(r[WH_VMW_EAX] & 0xFFFF) || !Call(VMW_CMD_DATA, 1, r) || r[WH_VMW_EAX] != VMMOUSE_VERSION_ID) {
        Disable();
        return FALSE;
    }
    (void)Call(VMW_CMD_RESTRICT, VMMOUSE_RESTRICT_CPL0, r);
    if (!Call(VMW_CMD_COMMAND, VMMOUSE_ABSOLUTE, r)) {
        Disable();
        return FALSE;
    }
    return TRUE;
}

int Ps2Vmmouse(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx, const WH_PS2_IDENTITY *Id)
{
    wh_u32 r[WH_VMW_REGS];

    (void)Io;
    if (!Out || !P->OutAbs || !IsVmware(Id)) return PS2PAD_NONE;
    /* vmmouse_detect: the backdoor names itself */
    if (!Call(VMW_CMD_GETVERSION, VMW_MAGIC ^ 0xFFFFFFFFUL, r) || r[WH_VMW_EBX] != VMW_MAGIC ||
        r[WH_VMW_EAX] == 0xFFFFFFFFUL) return PS2PAD_NONE;
    /* No absolute pointer behind it: the next probe meets a plain mouse. */
    if (!Enable()) return PS2PAD_NONE;
    P->Probe.family = PS2PAD_VMMOUSE;
    Ps2PadName(P, "VMware mouse");
    P->Proto = PS2PAD_VMMOUSE;
    P->PktSize = 3;
    P->Count = 0;
    P->Out = Out;
    P->OutCtx = Ctx;
    P->Fam.Vmmouse.Active = 1;
    P->Fam.Vmmouse.Due = 0;
    P->Fam.Vmmouse.Buttons = 0;
    UsbFormat(P->Info, sizeof(P->Info), "VMware mouse: absolute pointer");
    return P->Proto;
}

/* The device is left the relative PS/2 mouse it also is; a button the queue
   reported down is released. */
static void Fail(PS2PAD *P)
{
    P->Fam.Vmmouse.Active = 0;
    Disable();
    P->Count = 0;
    if (P->Fam.Vmmouse.Buttons) wh_emit_pointer(P, 0, 0, 0, 0, 0);
    P->Fam.Vmmouse.Buttons = 0;
}

void Ps2VmmouseByte(PS2PAD *P, UCHAR B, ULONG Now)
{
    if (P->Count && Now - P->LastByteMs > VMMOUSE_GAP_MS) {
        P->Count = 0;
        P->WireErrors++;
    }
    P->LastByteMs = Now;
    if (!P->Count && !(B & 0x08)) {         /* bit 3 of a first byte is always set */
        P->WireErrors++;
        P->Resyncs++;
        return;
    }
    P->Pkt[P->Count++] = B;
    if (P->Count < 3) return;
    P->Count = 0;
    P->WirePackets++;
    if (P->Fam.Vmmouse.Active) {
        /* The packet only says that the queue has something. */
        P->Fam.Vmmouse.Due = 1;
    } else {
        LONG x = (LONG)P->Pkt[1] - (P->Pkt[0] & 0x10 ? 256 : 0);
        LONG y = (LONG)P->Pkt[2] - (P->Pkt[0] & 0x20 ? 256 : 0);

        wh_emit_pointer(P, x, -y, 0, 0, (UCHAR)(P->Pkt[0] & 7));
    }
}

/* A trigger may be among the lost bytes, and the queue still holds what it
   announced. */
void Ps2VmmouseLost(PS2PAD *P)
{
    P->Count = 0;
    P->Fam.Vmmouse.Due = P->Fam.Vmmouse.Active;
}

/* vmmouse_report_events */
void Ps2VmmouseService(PS2PAD *P)
{
    wh_u32 r[WH_VMW_REGS];
    int left = VMMOUSE_RECORDS;

    if (!P->Fam.Vmmouse.Due) return;
    P->Fam.Vmmouse.Due = 0;
    while (left--) {
        ULONG flags, queued;
        LONG x, y;
        SHORT wheel;
        UCHAR buttons;

        /* the adapter may give the backdoor back from its interrupt hook */
        if (!P->Fam.Vmmouse.Active) return;
        if (!Call(VMW_CMD_STATUS, 0, r) ||
            (r[WH_VMW_EAX] & VMMOUSE_STATUS_ERROR) == VMMOUSE_STATUS_ERROR) {
            Fail(P);
            return;
        }
        queued = r[WH_VMW_EAX] & 0xFFFF;
        if (!queued) return;
        if (queued % 4 || !Call(VMW_CMD_DATA, 4, r)) {
            Fail(P);
            return;
        }
        flags = r[WH_VMW_EAX];
        x = (LONG)r[WH_VMW_EBX];
        y = (LONG)r[WH_VMW_ECX];
        wheel = (SHORT)-(signed char)(r[WH_VMW_EDX] & 0xFF);
        buttons = (UCHAR)((flags & VMMOUSE_LEFT ? 1 : 0) | (flags & VMMOUSE_RIGHT ? 2 : 0) |
                          (flags & VMMOUSE_MIDDLE ? 4 : 0));
        P->Packets++;
        if (flags & VMMOUSE_REL) {
            wh_emit_pointer(P, x, -y, wheel, 0, buttons);
        } else {
            if (x < 0 || x > 0xFFFF) x = x < 0 ? 0 : 0xFFFF;
            if (y < 0 || y > 0xFFFF) y = y < 0 ? 0 : 0xFFFF;
            P->OutAbs(P->OutAbsCtx, buttons, (ULONG)x, (ULONG)y, wheel);
        }
        P->Fam.Vmmouse.Buttons = buttons;
    }
    P->Fam.Vmmouse.Due = 1;                 /* more is queued than one pass takes */
}

void Ps2VmmouseStop(PS2PAD *P)
{
    if (!P->Fam.Vmmouse.Active) return;
    P->Fam.Vmmouse.Active = 0;
    P->Fam.Vmmouse.Due = 0;
    Disable();
}
#endif
