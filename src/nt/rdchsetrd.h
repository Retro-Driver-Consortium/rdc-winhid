/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHSETRD_H
#define RDCHSETRD_H

/* Load at driver entry. Lookups use resident data and run at any IRQL. */
#ifndef USB_HARNESS
void RdcSetLoad(PUNICODE_STRING RegistryPath, const WCHAR *ServiceName);
void RdcApplyLevel(void);
void RdcInitLevel(void);
void RdcSetLevel(ULONG Level);
#ifdef RDC_NT_SERIAL
ULONG RdcLevelRead(void);
#endif
ULONG RdcLogLevel(void);
/* Record 0048: the stored values again. FALSE: they cannot be read, and nothing
   changed. PASSIVE_LEVEL, one call at a time. */
struct rdch_reload;
BOOLEAN RdcSetReload(struct rdch_reload *R);
#endif
/* Another number when settings changed, and odd while they do. What works with a
   copy of one compares it at a moment when nothing is held or touched, and then
   reads its settings again. */
extern volatile ULONG RdcSetSerial;
/* Around the reading of several that belong together: all of one Reload. The values
   change at DISPATCH_LEVEL and without a wait, so another processor's reader is
   soon through. For DISPATCH_LEVEL and below. */
#define RDC_SET_READ(Serial) do { while (((Serial) = RdcSetSerial) & 1) ;
#define RDC_SET_READ_END(Serial) } while ((Serial) != RdcSetSerial)
ULONG RdcGetConfig(const char *Name, ULONG Default);

#endif
