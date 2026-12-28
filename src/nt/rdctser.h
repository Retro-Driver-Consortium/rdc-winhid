/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCTSER_H
#define RDCTSER_H
#ifdef RDCTSER_TEST
#include "tserstub.h"
#else
#include "ntdrv.h"
#endif
#include "../core/touch/host/touchhost.h"
#include "../win32/rdchmon/monstream.h"

typedef struct {
    WCHAR Path[64];
    ULONG Baud, Number;
    int Protocol;
} RDC_SERIAL_PORT;

NTSTATUS RdcSerialStart(const RDC_SERIAL_PORT *Settings, void *Host);
BOOLEAN RdcSerialStop(ULONG TimeoutMs);
void RdcSerialDrain(void);
void NtSerialDeletePorts(void);

/* The reader and the control path share this PASSIVE_LEVEL gate. */
void RdcSerialLock(void);
void RdcSerialUnlock(void);
void RdcSerialOpened(void);
void RdcSerialDiscovered(int Protocol);
/* AUTO: the controller to take from its first touching packet. */
int RdcSerialPreferred(void);
void RdcSerialFrameLogged(void);
void RdcSerialRefused(NTSTATUS Status, ULONG Waited);
void RdcSerialClosed(void);
/* Calibration (record 0013), all with the gate held. A decoder result of
 * mon_serial_byte, a loss of data or continuity, and the reader's timer.
 * RdcSerialLost asks to drop a detected protocol; FALSE keeps it. */
void RdcSerialByte(int Decoded, ULONG Now);
void RdcSerialBroken(ULONG Now);
void RdcSerialTick(ULONG Now);
BOOLEAN RdcSerialLost(void);
/* The frames passed while set stand for a lift that was not received. */
void RdcSerialSynthetic(BOOLEAN Set);
/* A count of the releases, gate held. The reader discards what it has
 * received when it first sees a new one, at most 50 ms later and so before
 * anyone can answer the release by touch: no packet is on both sides. */
ULONG RdcSerialReleases(void);
NTSTATUS RdcSerialIoctl(ULONG Code, UCHAR *Buffer, ULONG In, ULONG Out, PULONG Used);
#endif
