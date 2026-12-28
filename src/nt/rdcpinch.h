/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_PINCH_H
#define RDC_PINCH_H

typedef struct _RDC_CTRL_STATE {
    BOOLEAN Down;                       /* accepted by kbdclass */
    BOOLEAN PhysicalDown;
    BOOLEAN SyntheticDown;
    BOOLEAN BreakPending;
} RDC_CTRL_STATE;

#ifdef RDC_WDM_PINCH
#include "wdm/wdm.h"

typedef struct _RDC_PINCH_POWER {
    ULONG_PTR Request;
    BOOLEAN Sleeping;
    BOOLEAN Previous;
} RDC_PINCH_POWER;

/* Extra storage following the pinned host's NT_PORT_STATE on keyboard ports. */
typedef struct _RDC_PINCH_PORT {
    RDC_CTRL_STATE Ctrl;
    RDC_PINCH_POWER DevicePower;
    RDC_PINCH_POWER SystemPower;
    LIST_ENTRY PowerLink;               /* entry wrapper association, under its spin lock */
} RDC_PINCH_PORT;

enum { RDC_PINCH_EXTENSION_BYTES = sizeof(RDC_PINCH_PORT) };
C_ASSERT(RDC_PINCH_EXTENSION_BYTES >= sizeof(RDC_PINCH_PORT));

/* The pinned AddDevice puts the input port state between WDM_EXT and
   the role bytes (record 0008, section 7.3). */
static __inline RDC_PINCH_PORT *RdcPinchOf(PDEVICE_OBJECT Dev)
{
    WDM_EXT *ext = (WDM_EXT *)Dev->DeviceExtension;
    NT_PORT_STATE *port = (NT_PORT_STATE *)(ext + 1);

    return (RDC_PINCH_PORT *)(port + 1);
}

BOOLEAN NtInputPortPinch(PDEVICE_OBJECT Dev, const USB_KEY_EVENT *Event);
void NtInputRetryPinchBreak(PDEVICE_OBJECT Dev);
void NtInputPinchPowerStart(PDEVICE_OBJECT Dev, ULONG_PTR Request, BOOLEAN System, BOOLEAN Down);
void NtInputPinchPowerDone(PDEVICE_OBJECT Dev, ULONG_PTR Request, BOOLEAN System, BOOLEAN Down,
                           NTSTATUS Status);
#endif

/* Caller holds the connection lock at DISPATCH_LEVEL. A full kbdclass
   queue can decline an input packet by leaving Consumed at zero. */
static __inline BOOLEAN NtInputSendCtrl(NT_CLASS_SERVICE Service, PDEVICE_OBJECT ClassDevice,
                        BOOLEAN Down, BOOLEAN *Held)
{
    KEYBOARD_INPUT_DATA data;
    ULONG consumed = 0;

    if (*Held == Down) return TRUE;
    if (Service == NULL || ClassDevice == NULL) return FALSE;
    RtlZeroMemory(&data, sizeof(data));
    data.MakeCode = 0x1D;               /* translated set 1, Left Ctrl */
    data.Flags = Down ? KEY_MAKE : KEY_BREAK;
    Service(ClassDevice, &data, &data + 1, &consumed);
    if (consumed != 0) *Held = Down;
    return (BOOLEAN)(*Held == Down);
}

#endif
