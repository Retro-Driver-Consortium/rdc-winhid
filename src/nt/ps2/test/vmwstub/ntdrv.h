/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The few kernel names src/nt/vmwhost.c uses, for tvmwtools.c. */
#ifndef VMWSTUB_NTDRV_H
#define VMWSTUB_NTDRV_H
#include <wchar.h>
typedef long NTSTATUS;
typedef unsigned char BOOLEAN;
typedef void *HANDLE;
typedef struct { const wchar_t *Buffer; } UNICODE_STRING;
typedef struct { const UNICODE_STRING *Name; unsigned long Flags; } OBJECT_ATTRIBUTES;
#define OBJ_CASE_INSENSITIVE 0x40
#define KEY_READ 0x20019
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)-1)
#define STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)-2)
#define RtlInitUnicodeString(u, s) ((u)->Buffer = (s))
#define InitializeObjectAttributes(a, n, f, r, sd) ((a)->Name = (n), (a)->Flags = (f))
NTSTATUS ZwOpenKey(HANDLE *Key, unsigned long Access, OBJECT_ATTRIBUTES *Attributes);
NTSTATUS ZwClose(HANDLE Key);
#endif
