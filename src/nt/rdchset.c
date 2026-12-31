/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ntdrv.h"
#include "platver.h"
#include "rdchsetrd.h"
#include "../core/status/rdchreload.h"

#define RDC_SET_RESTART 0
#define RDC_SET_NOW     1
#define RDC_SET_PINCH   2

typedef struct {
    const char *Name;
    const WCHAR *WideName;
    ULONG Min, Max, Default;
    ULONG Images;
    BOOLEAN Unset;                  /* a value outside the range means not set */
    BOOLEAN AsStored;               /* its reader checks the range; FFFFFFFF is not set */
    UCHAR When;                     /* record 0048: what a stored change needs */
} RDC_SET_ROW;

#define RDC_SET_DEFINE_TABLE
#include "rdchset.h"

typedef struct {
    ULONG Raw, Value;
    BOOLEAN Present, Logged;
} RDC_SET_VALUE;

#define SET_COUNT (sizeof(RdcSetTable) / sizeof(RdcSetTable[0]))
static RDC_SET_VALUE Cache[SET_COUNT];
static ULONG DebugRead = RDC_SET_DebugLevel_DEFAULT;
#ifdef RDC_NT_SERIAL
volatile ULONG RdcSetSerial = 0;        /* of the other images: ptp.c */
#endif
#if defined(USB_WDM) && (RDC_SET_IMAGE == RDC_SET_IMAGE_SMB || RDC_SET_IMAGE == RDC_SET_IMAGE_HIDI)
#define PINCH_CHILD
static BOOLEAN PinchStart;              /* a pad then has the keyboard device that holds Ctrl */
#endif

/* Broken: the value may be there and could not be read. */
static BOOLEAN QueryDword(HANDLE Key, const WCHAR *Name, ULONG *Value, BOOLEAN *Broken)
{
    struct {
        KEY_VALUE_PARTIAL_INFORMATION Info;
        ULONG Extra;
    } data;
    UNICODE_STRING name;
    ULONG used;
    NTSTATUS status;

    if (Key == NULL) return FALSE;
    RtlInitUnicodeString(&name, Name);
    status = ZwQueryValueKey(Key, &name, KeyValuePartialInformation,
                             &data, sizeof(data), &used);
    if (!NT_SUCCESS(status) && status != STATUS_OBJECT_NAME_NOT_FOUND &&
        status != STATUS_BUFFER_OVERFLOW && status != STATUS_BUFFER_TOO_SMALL) *Broken = TRUE;
    if (!NT_SUCCESS(status) || data.Info.Type != REG_DWORD ||
        data.Info.DataLength != sizeof(*Value) ||
        used < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(*Value))
        return FALSE;
    /* An actual FFFFFFFF DWORD must still be distinguishable from absence. */
    RtlCopyMemory(Value, data.Info.Data, sizeof(*Value));
    return TRUE;
}

static BOOLEAN ReadDword(HANDLE Parameters, HANDLE Service, const WCHAR *Name, ULONG *Value, BOOLEAN *Broken)
{
    return QueryDword(Parameters, Name, Value, Broken) || QueryDword(Service, Name, Value, Broken);
}

#define SERVICE_PATH_CHARS 256
static WCHAR SetPath[SERVICE_PATH_CHARS];       /* where the settings were read; empty: not known */

/* Match the pinned host's NtOsInit fallback for an absent loader path. */
static void InitServicePath(PUNICODE_STRING Path, WCHAR Buffer[SERVICE_PATH_CHARS],
                            const WCHAR *ServiceName)
{
    static const WCHAR prefix[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\";
    ULONG prefixLength = sizeof(prefix) / sizeof(prefix[0]) - 1;
    ULONG i = 0;

    if (ServiceName != NULL) {
        RtlCopyMemory(Buffer, prefix, sizeof(prefix));
        while (prefixLength + i + 1 < SERVICE_PATH_CHARS && ServiceName[i]) {
            Buffer[prefixLength + i] = ServiceName[i];
            i++;
        }
    }
    Buffer[prefixLength + i] = 0;
    RtlInitUnicodeString(Path, i && !ServiceName[i] ? Buffer : L"");
}

/* PASSIVE_LEVEL. FALSE: the stored values are not known. */
static BOOLEAN ReadAll(PUNICODE_STRING Path, RDC_SET_VALUE *Values, ULONG *Debug)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attributes;
    HANDLE service = NULL, parameters = NULL;
    ULONG i, flags = OBJ_CASE_INSENSITIVE;
    BOOLEAN broken = FALSE;
    NTSTATUS status;

#ifdef USB_WDM
    flags |= OBJ_KERNEL_HANDLE;
#endif
    *Debug = RDC_SET_DebugLevel_DEFAULT;
    if (Path->Length != 0) {
        InitializeObjectAttributes(&attributes, Path, flags, NULL, NULL);
        if (NT_SUCCESS(ZwOpenKey(&service, KEY_READ, &attributes))) {
            RtlInitUnicodeString(&name, L"Parameters");
            InitializeObjectAttributes(&attributes, &name, flags, service, NULL);
            status = ZwOpenKey(&parameters, KEY_QUERY_VALUE, &attributes);
            if (!NT_SUCCESS(status)) {
                parameters = NULL;
                if (status != STATUS_OBJECT_NAME_NOT_FOUND) broken = TRUE;
            }
        } else {
            service = NULL;
        }
    }
    if (service == NULL) broken = TRUE;
    /* The host still consumes DebugLevel for its own startup. Its cache
       treats FFFFFFFF as absent and its missing value is LOG_INFO. */
    ReadDword(parameters, service, L"DebugLevel", Debug, &broken);
    for (i = 0; i < SET_COUNT; i++) {
        const RDC_SET_ROW *row = &RdcSetTable[i];
        RDC_SET_VALUE *value = &Values[i];

        if (!(row->Images & RDC_SET_IMAGE)) continue;
        value->Present = ReadDword(parameters, service, row->WideName, &value->Raw, &broken);
        if (row->Unset && (value->Raw < row->Min || value->Raw > row->Max)) value->Present = FALSE;
        if (row->AsStored && value->Raw == 0xFFFFFFFFUL) value->Present = FALSE;
        if (!value->Present) continue;
        value->Value = value->Raw;
        if (row->AsStored) continue;
        if (value->Value < row->Min) value->Value = row->Min;
        if (value->Value > row->Max) value->Value = row->Max;
    }
    if (parameters != NULL) ZwClose(parameters);
    if (service != NULL) ZwClose(service);
    return (BOOLEAN)!broken;
}

/* The number the driver works with. No row of a default has FFFFFFFF in its range. */
static ULONG InForce(const RDC_SET_ROW *Row, const RDC_SET_VALUE *Value)
{
    return Value->Present ? Value->Value : Row->Default;
}

void RdcSetLoad(PUNICODE_STRING RegistryPath, const WCHAR *ServiceName)
{
    WCHAR servicePath[SERVICE_PATH_CHARS];
    UNICODE_STRING fallback;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    if (RegistryPath == NULL || RegistryPath->Length == 0) {
        InitServicePath(&fallback, servicePath, ServiceName);
        RegistryPath = &fallback;
    }
    SetPath[0] = 0;
    if (RegistryPath->Length < sizeof(SetPath)) {
        RtlCopyMemory(SetPath, RegistryPath->Buffer, RegistryPath->Length);
        SetPath[RegistryPath->Length / sizeof(WCHAR)] = 0;
    }
    (void)ReadAll(RegistryPath, Cache, &DebugRead);
#ifdef PINCH_CHILD
    {
        ULONG i;

        for (i = 0; i < SET_COUNT; i++)
            if (RdcSetTable[i].When == RDC_SET_PINCH) PinchStart = (BOOLEAN)(InForce(&RdcSetTable[i], &Cache[i]) != 0);
    }
#endif
}

static BOOLEAN SameName(const char *A, const char *B)
{
    while (*A && *A == *B) {
        A++;
        B++;
    }
    return (BOOLEAN)(*A == *B);
}

/* Record 0048, section 4. The caller's gate serializes the calls. The lookups go
   on meanwhile: the engines read their set again when they see the new serial,
   and once more when it changed while they read (RDC_SET_READ). */
BOOLEAN RdcSetReload(struct rdch_reload *R)
{
    static RDC_SET_VALUE fresh[SET_COUNT];
    static BOOLEAN take[SET_COUNT];
    KIRQL old;
    UNICODE_STRING path;
    ULONG i, debug, was = DebugRead;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !SetPath[0]) return FALSE;
    RtlInitUnicodeString(&path, SetPath);
    if (!ReadAll(&path, fresh, &debug)) return FALSE;
    rdch_reload_init(R, 0);
    for (i = 0; i < SET_COUNT; i++) {
        const RDC_SET_ROW *row = &RdcSetTable[i];
        UCHAR when = row->When;

        take[i] = FALSE;
        if (!(row->Images & RDC_SET_IMAGE)) continue;
        R->groups |= rdch_reload_group(row->Name);
        if (InForce(row, &fresh[i]) == InForce(row, &Cache[i])) continue;
        if (when == RDC_SET_PINCH) {
            when = RDC_SET_NOW;
#ifdef PINCH_CHILD
            if (!PinchStart) when = RDC_SET_RESTART;
#endif
        }
        if (when == RDC_SET_RESTART) {
            rdch_reload_wait(R, row->Name, 0, RDCH_RL_WAIT_RESTART);
            continue;
        }
        take[i] = TRUE;
        ++R->changed;
        /* Of the mouse's only the swap waits for the buttons. */
        if (rdch_reload_group(row->Name) != RDCH_RL_G_MOUSE || SameName(row->Name, RDC_SET_MouseSwapButtons))
            R->took |= rdch_reload_group(row->Name);
    }
    if (R->changed) {
        /* A reader on another processor waits for the end; none can interrupt. */
        KeRaiseIrql(DISPATCH_LEVEL, &old);
        ++RdcSetSerial;
        for (i = 0; i < SET_COUNT; i++) if (take[i]) Cache[i] = fresh[i];
        ++RdcSetSerial;
        KeLowerIrql(old);
    }
    DebugRead = debug;
    if (debug != was) RdcInitLevel();
    return TRUE;
}

ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    ULONG i;

    for (i = 0; i < SET_COUNT; i++) {
        if (Cache[i].Present && SameName(Name, RdcSetTable[i].Name)) return Cache[i].Value;
    }
    return Default;
}

void RdcSetLevel(ULONG Level)
{
    UsbDebugLevel = Level * 2;
}

#ifdef RDC_NT_SERIAL
ULONG RdcLevelRead(void)
{
    return DebugRead;
}
#endif

void RdcInitLevel(void)
{
    RdcSetLevel(DebugRead > RDC_SET_DebugLevel_MAX ? RDC_SET_DebugLevel_MAX : DebugRead);
}

ULONG RdcLogLevel(void)
{
    return UsbDebugLevel / 2;
}

void RdcApplyLevel(void)
{
    ULONG i;

#ifndef USB_WDM
    RdcInitLevel();
#endif
    UsbLog(LOG_ERR, "nt: %s %u.%u.%u.%u, log level %u (as read %u)\n",
           PLAT_IMAGE_NAME, PLAT_FILE_VERSION, RdcLogLevel(), DebugRead);
    for (i = 0; i < SET_COUNT; i++) {
        RDC_SET_VALUE *value = &Cache[i];
        const RDC_SET_ROW *row = &RdcSetTable[i];

        if (value->Present && !value->Logged && value->Value != value->Raw) {
            UsbLog(LOG_ERR, "nt: setting %s is %u, outside %u to %u; %u is used\n",
                   row->Name, value->Raw, row->Min, row->Max, value->Value);
            value->Logged = TRUE;
        }
    }
}
