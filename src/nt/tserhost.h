/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef TSERHOST_H
#define TSERHOST_H

#ifndef RDCTSER_TEST
#include <ntddk.h>
#endif

static NTSTATUS NTAPI RdcSerialHostQuery(ULONG RelativeTo, const WCHAR *Path,
    PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context, PVOID Environment)
{
    static const WCHAR debugPort[] = L"DebugPort";
    unsigned i;

    /* The pinned host queries one DWORD per call before programming its UART. */
    if (QueryTable[0].Flags == RTL_QUERY_REGISTRY_DIRECT && QueryTable[0].Name) {
        for (i = 0; QueryTable[0].Name[i] == debugPort[i]; i++) {
            if (!debugPort[i]) {
                *(ULONG *)QueryTable[0].EntryContext = 0;
                return STATUS_SUCCESS;
            }
        }
    }
    return RtlQueryRegistryValues(RelativeTo, Path, QueryTable, Context, Environment);
}

/* Redirect only the pinned NT host's registry queries in RDCTSER. */
#define RtlQueryRegistryValues RdcSerialHostQuery

#endif
