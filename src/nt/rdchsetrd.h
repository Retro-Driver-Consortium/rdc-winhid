/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHSETRD_H
#define RDCHSETRD_H

/* Load once at driver entry. Lookups use resident data and run at any IRQL. */
#ifndef USB_HARNESS
void RdcSetLoad(PUNICODE_STRING RegistryPath, const WCHAR *ServiceName);
void RdcApplyLevel(void);
void RdcInitLevel(void);
void RdcSetLevel(ULONG Level);
#ifdef RDC_NT_SERIAL
ULONG RdcLevelRead(void);
#endif
ULONG RdcLogLevel(void);
#endif
ULONG RdcGetConfig(const char *Name, ULONG Default);

#endif
