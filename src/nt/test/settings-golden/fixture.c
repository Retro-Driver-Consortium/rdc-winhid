/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "usbinput.h"
#include "ptp.h"

typedef __WCHAR_TYPE__ WCHAR;
typedef WCHAR *PWSTR;
typedef const WCHAR *PCWSTR;
typedef void VOID;
#define NTAPI
typedef LONG NTSTATUS;
typedef void *HANDLE;
typedef struct {
    USHORT Length, MaximumLength;
    PWSTR Buffer;
} UNICODE_STRING, *PUNICODE_STRING;
typedef struct {
    UNICODE_STRING *Name;
} OBJECT_ATTRIBUTES;
typedef struct {
    ULONG TitleIndex, Type, DataLength;
    UCHAR Data[2048];
} KEY_VALUE_PARTIAL_INFORMATION;
typedef struct {
    PVOID QueryRoutine;
    ULONG Flags;
    PWSTR Name;
    PVOID EntryContext;
    ULONG DefaultType;
    PVOID DefaultData;
    ULONG DefaultLength;
} RTL_QUERY_REGISTRY_TABLE;

#define NT_SUCCESS(status) ((status) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL (-1)
#define STATUS_NOT_IMPLEMENTED (-3)
#define STATUS_OBJECT_NAME_NOT_FOUND (-2)
#define RTL_REGISTRY_ABSOLUTE 0
#define RTL_REGISTRY_SERVICES 2
#define RTL_QUERY_REGISTRY_DIRECT 0x20
#define REG_SZ 1
#define REG_DWORD 4
#define REG_MULTI_SZ 7
#define KeyValuePartialInformation 2
#define OBJ_CASE_INSENSITIVE 0x40
#define KEY_QUERY_VALUE 1
#define RtlZeroMemory(dst, len) memset(dst, 0, len)
#define RtlCopyMemory memcpy
#define InitializeObjectAttributes(attrs, name, flags, root, sd) ((attrs)->Name = (name))

static const char *Driver, *Name, *Path, *Input, *Phase;
static ULONG Type, Value, DefaultValue;
static const char *FixtureName(void) { return Name; }
static const char *EnumId, *Payload;
static int Matched, Queried, Taken, ClassWrite;
static char Observation[128];
static const char EnumRoot[] = "\\Registry\\Machine\\System\\CurrentControlSet\\";
static const char Services[] = "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\";

static void narrow(char *dst, const WCHAR *src)
{
    while ((*dst++ = (char)*src++) != 0) {}
}

static void widen(WCHAR *dst, const char *src)
{
    while ((*dst++ = (unsigned char)*src++) != 0) {}
}

static int matches(const WCHAR *path, const WCHAR *name)
{
    char p[256], n[128];
    narrow(p, path);
    narrow(n, name);
    if (strcasecmp(Name, n) == 0 && strcmp(Path, p) == 0) {
        Matched++;
        return 1;
    }
    return 0;
}

static NTSTATUS RtlQueryRegistryValues(ULONG relative, PWSTR path,
                                      RTL_QUERY_REGISTRY_TABLE *table,
                                      PVOID context, PVOID environment)
{
    int selected;
    char key[256], name[128];
    ULONG companion;
    (void)context;
    (void)environment;
    if (relative != RTL_REGISTRY_ABSOLUTE || table[0].Flags != RTL_QUERY_REGISTRY_DIRECT ||
        table[0].DefaultType != REG_DWORD || table[0].DefaultLength != sizeof(ULONG) ||
        table[1].Name != NULL)
        abort();

    selected = matches(path, table[0].Name);
    narrow(key, path);
    narrow(name, table[0].Name);
    if (!selected && !strcmp(Driver, "platsmb") && strncmp(Name, "SmbOwned", 8) == 0 &&
        strlen(Name) == 9 && !strcmp(name, "SmbOwnedCount") &&
        strstr(key, "\\Parameters") != NULL) {
        companion = 8;
        memcpy(table[0].EntryContext, &companion, sizeof(companion));
        return STATUS_SUCCESS;
    }
    if (!selected && !strcmp(name, Name) && strstr(key, "\\Parameters") == NULL &&
        !strncmp(Input, "precedence-", 11)) {
        companion = 7;
        memcpy(table[0].EntryContext, &companion, sizeof(companion));
        return STATUS_SUCCESS;
    }
    /* A DIRECT string destination would need a UNICODE_STRING. Keep the
       DWORD slot intact and model a failed query at that boundary. */
    if (selected && Type != 0 && Type != REG_DWORD)
        return STATUS_UNSUCCESSFUL;
    memcpy(table[0].EntryContext, selected && Type ? &Value : table[0].DefaultData,
           sizeof(ULONG));
    if (selected && Type) Queried = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS ZwOpenKey(HANDLE *key, ULONG access, OBJECT_ATTRIBUTES *attrs)
{
    char p[256];
    (void)access;
    narrow(p, attrs->Name->Buffer);
    if (strcmp(p, Path) == 0 && strcmp(Input, "no-key") == 0) {
        Matched++;
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    *key = attrs->Name->Buffer;
    return STATUS_SUCCESS;
}

static NTSTATUS ZwQueryValueKey(HANDLE key, UNICODE_STRING *name, ULONG kind,
                                PVOID buffer, ULONG size, ULONG *bytes)
{
    KEY_VALUE_PARTIAL_INFORMATION *data = buffer;
    int selected = matches(key, name->Buffer);
    char value_name[128];
    const char *value = Payload;
    (void)kind;
    narrow(value_name, name->Buffer);
    data->Type = Type;
    if (EnumId != NULL) {
        if (!selected) {
            if (!strcmp(value_name, "HardwareID") &&
                (!strcmp(Name, "UpperFilters") || !strcmp(Name, "Service"))) {
                value = "id";
                data->Type = REG_MULTI_SZ;
            } else if (!strcmp(value_name, "UpperFilters") || !strcmp(value_name, "Service")) {
                value = "driver";
                data->Type = !strcmp(value_name, "Service") ? REG_SZ : REG_MULTI_SZ;
            } else {
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }
        }
        if (selected && Type == 0) return STATUS_OBJECT_NAME_NOT_FOUND;
        if (data->Type == REG_SZ || data->Type == REG_MULTI_SZ) {
            WCHAR wide[128] = {0};
            if (!strcmp(value, "id")) value = EnumId;
            else if (!strcmp(value, "driver")) value = Driver;
            else if (!strcmp(value, "other")) value = "unrelated";
            widen(wide, value);
            data->DataLength = (strlen(value) + (data->Type == REG_MULTI_SZ ? 2 : 1)) * sizeof(WCHAR);
            memcpy(data->Data, wide, data->DataLength);
        }
    } else if (!selected || Type == 0) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (data->Type == REG_DWORD || EnumId == NULL) {
        data->DataLength = sizeof(Value);
        memcpy(data->Data, &Value, sizeof(Value));
    }
    *bytes = 3 * sizeof(ULONG) + data->DataLength;
    if (*bytes > size) abort();
    Queried |= selected;
    return STATUS_SUCCESS;
}

static void ZwClose(HANDLE key) { (void)key; }

static NTSTATUS RtlWriteRegistryValue(ULONG relative, PWSTR path, PWSTR name,
                                     ULONG type, PVOID data, ULONG length)
{
    char full[256], subkey[128];
    narrow(subkey, path);
    snprintf(full, sizeof(full), "%s%s", Services, subkey);
    if (strcmp(full, Path) == 0) {
        if (relative != RTL_REGISTRY_SERVICES || type != REG_DWORD ||
            length != sizeof(ULONG) || name == NULL) abort();
        ClassWrite = 1;
        snprintf(Observation, sizeof(Observation), "%lu", *(ULONG *)data);
    }
    return STATUS_SUCCESS;
}

/* tinputops.c supplies the matching no-op and registry stub. The generated
   include also brings in the portable memory/lock/allocation stubs from thidin.c. */
#include "stubs.inc"
#include "readers.inc"

static int find_slot(void)
{
    int i;
    for (i = 0; Config[i].Name != NULL; ++i)
        if (!strcmp(Config[i].Name, Name)) return i;
    return -1;
}

static void result(ULONG value)
{
    snprintf(Observation, sizeof(Observation), "%lu", value);
}

static void reset(void)
{
    int i;
    for (i = 0; Config[i].Name != NULL; ++i) {
        Config[i].Value = 0;
        Config[i].Present = FALSE;
    }
    MouSpeed = -1;
    TouchHold = 0xffffffffUL;
    Matched = Queried = Taken = ClassWrite = 0;
    strcpy(Observation, "-");
}

#include "decisions.inc"
#include "observe.inc"

int main(void)
{
    char driver[16], variant[16], name[64], key[64], kind[24], payload[32];
    WCHAR service[256];
    char path[256], root[256];
    char row[512];
    while (fgets(row, sizeof(row), stdin)) {
        int slot;
        const char *decision;
        if (sscanf(row, "%15s %15s %63s %63s %23s %31s",
                   driver, variant, name, key, kind, payload) != 6) return 2;
        Driver = driver;
        Name = name;
        Input = kind;
        Payload = payload;
        EnumId = NULL;
        snprintf(root, sizeof(root), "%s%s", Services, Driver);
        if (!strcmp(key, "parameters")) snprintf(path, sizeof(path), "%s%s\\Parameters", Services, Driver);
        else if (!strcmp(key, "service")) strcpy(path, root);
        else if (!strncmp(key, "Enum\\", 5)) snprintf(path, sizeof(path), "%s%s", EnumRoot, key);
        else snprintf(path, sizeof(path), "%s%s", Services, key);
        Path = path;
        Type = !strcmp(kind, "dword") || !strcmp(kind, "precedence-u32") ? REG_DWORD :
               !strcmp(kind, "sz") || !strcmp(kind, "precedence-sz") ? REG_SZ :
               !strcmp(kind, "multi") ? REG_MULTI_SZ : 0;
        Value = Type == REG_DWORD ? strtoul(payload, NULL, 0) : 0x31;
        reset();
        widen(service, root);
        RtlInitUnicodeString(&NtRegistryPath, service);
        ReadConfig();
        slot = find_slot();
        decision = observe(variant, key, slot);
        printf("%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t",
               Driver, variant, Name, path, kind, payload, Phase, decision);
        if (Taken && slot >= 0) printf("%lu\t", DefaultValue);
        else printf("-\t");
        if (slot >= 0 && Config[slot].Present) printf("%lu", Config[slot].Value);
        else if (Queried && slot < 0 && Type == REG_DWORD) printf("%lu", Value);
        else if (Queried && EnumId != NULL && Type != 0) printf("%s", Payload);
        else printf("-");
        printf("\t%s\t%s\n", Observation, Taken ? "used" : Matched ? "stored only" : "unread");
    }
    return ferror(stdin) || ferror(stdout) ? 2 : 0;
}
