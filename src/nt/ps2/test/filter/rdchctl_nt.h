/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The mouse channel of src/nt/rdchctl_nt.h, for the fixture tfltgate.c. */
#ifndef RDCHCTL_NT_H
#define RDCHCTL_NT_H
typedef struct { ULONG Epoch; unsigned short Observed, Suppressed; } RDC_MOUSE_ROUTE;
BOOLEAN NtMouseInvertWheel(void);
void NtChannelMouse(RDC_MOUSE_ROUTE *Route, unsigned short *Flags, LONG Wheel, LONG *Pan);
void RdcApplyLevel(void);
#endif
