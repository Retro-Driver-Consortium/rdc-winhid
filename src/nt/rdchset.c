/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ntdrv.h"
#include "platver.h"
#include "rdchsetrd.h"

typedef struct {
    const char *Name;
    const WCHAR *WideName;
    ULONG Min, Max;
    ULONG Images;
    BOOLEAN Unset;                  /* a value outside the range means not set */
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

static BOOLEAN QueryDword(HANDLE Key, const WCHAR *Name, ULONG *Value)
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
    if (!NT_SUCCESS(status) || data.Info.Type != REG_DWORD ||
        data.Info.DataLength != sizeof(*Value) ||
        used < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(*Value))
        return FALSE;
    /* An actual FFFFFFFF DWORD must still be distinguishable from absence. */
    RtlCopyMemory(Value, data.Info.Data, sizeof(*Value));
    return TRUE;
}

static BOOLEAN ReadDword(HANDLE Parameters, HANDLE Service, const WCHAR *Name, ULONG *Value)
{
    return QueryDword(Parameters, Name, Value) || QueryDword(Service, Name, Value);
}

#define SERVICE_PATH_CHARS 256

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

void RdcSetLoad(PUNICODE_STRING RegistryPath, const WCHAR *ServiceName)
{
    WCHAR servicePath[SERVICE_PATH_CHARS];
    UNICODE_STRING name, fallback;
    OBJECT_ATTRIBUTES attributes;
    HANDLE service = NULL, parameters = NULL;
    ULONG i, flags = OBJ_CASE_INSENSITIVE;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
#ifdef USB_WDM
    flags |= OBJ_KERNEL_HANDLE;
#endif
    DebugRead = RDC_SET_DebugLevel_DEFAULT;
    if (RegistryPath == NULL || RegistryPath->Length == 0) {
        InitServicePath(&fallback, servicePath, ServiceName);
        RegistryPath = &fallback;
    }
    if (RegistryPath->Length != 0) {
        InitializeObjectAttributes(&attributes, RegistryPath, flags, NULL, NULL);
        if (NT_SUCCESS(ZwOpenKey(&service, KEY_READ, &attributes))) {
            RtlInitUnicodeString(&name, L"Parameters");
            InitializeObjectAttributes(&attributes, &name, flags, service, NULL);
            if (!NT_SUCCESS(ZwOpenKey(&parameters, KEY_QUERY_VALUE, &attributes)))
                parameters = NULL;
        } else {
            service = NULL;
        }
    }
    /* The host still consumes DebugLevel for its own startup. Its cache
       treats FFFFFFFF as absent and its missing value is LOG_INFO. */
    ReadDword(parameters, service, L"DebugLevel", &DebugRead);
    for (i = 0; i < SET_COUNT; i++) {
        const RDC_SET_ROW *row = &RdcSetTable[i];
        RDC_SET_VALUE *value = &Cache[i];

        if (!(row->Images & RDC_SET_IMAGE)) continue;
        value->Present = ReadDword(parameters, service, row->WideName, &value->Raw);
        if (row->Unset && (value->Raw < row->Min || value->Raw > row->Max)) value->Present = FALSE;
        if (!value->Present) continue;
        value->Value = value->Raw;
        if (value->Value < row->Min) value->Value = row->Min;
        if (value->Value > row->Max) value->Value = row->Max;
    }
    if (parameters != NULL) ZwClose(parameters);
    if (service != NULL) ZwClose(service);
}

ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    ULONG i;

    for (i = 0; i < SET_COUNT; i++) {
        const char *a = Name, *b = RdcSetTable[i].Name;

        if (!Cache[i].Present) continue;
        while (*a && *a == *b) {
            a++;
            b++;
        }
        if (*a == *b) return Cache[i].Value;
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
