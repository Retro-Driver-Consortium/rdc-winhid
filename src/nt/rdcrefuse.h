/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCREFUSE_H
#define RDCREFUSE_H

#define RDC_REFUSE_PLATFORM 3
#define RDC_REFUSE_FILTER   4
#define RDC_PLATFORM_PS2    1
#define RDC_PLATFORM_NT     3

/* These probes run at PASSIVE_LEVEL from legacy Init or WDM AddDevice. */
BOOLEAN RdcDevicePresent(const WCHAR *Name);
BOOLEAN RdcRefusePlatNt(const char *Image);
void RdcRefuseControl(ULONG Reason, ULONG Detail, NTSTATUS Status);
void RdcRefuse(ULONG Reason, ULONG Detail, const char *Peer, const char *Image);

#if defined(RDC_NT_SERIAL) || defined(RDCTSER_TEST)
struct rdch_slots;
void RdcRefusalLoad(struct rdch_slots *Slots);
void RdcRefusalFlush(struct rdch_slots *Slots);
#endif

#ifdef USB_WDM
BOOLEAN RdcPs2FilterConflict(PDEVICE_OBJECT Pdo);
#endif

#endif
