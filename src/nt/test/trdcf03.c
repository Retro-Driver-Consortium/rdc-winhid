/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of the F03 quiet mark (record 0027, section 10): rdcf03.c against
 * a registry in which a volatile key lasts until the next boot.
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "ntdrv.h"

#define ZwOpenKey FakeOpenKey
#define ZwCreateKey FakeCreateKey
#define ZwSetValueKey FakeSetValueKey
#define ZwQueryValueKey FakeQueryValueKey
#define ZwClose FakeClose
#undef RtlInitUnicodeString
#define RtlInitUnicodeString FakeInitString

#define PATH L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCSMB"
#define SERVICE ((HANDLE)1)
#define PARAMETERS ((HANDLE)2)
#define MARK ((HANDLE)3)

UNICODE_STRING NtRegistryPath;
static BOOLEAN HaveParameters, HaveMark, MarkVolatile, ParametersVolatile, HaveValue;
static ULONG MarkValue;
static NTSTATUS OpenStatus, CreateStatus, SetStatus, QueryStatus;
static int Handles, Opens;

static VOID NTAPI FakeInitString(PUNICODE_STRING String, PCWSTR Text)
{
    String->Buffer = (PWSTR)Text;
    String->Length = (USHORT)(wcslen(Text) * sizeof(WCHAR));
    String->MaximumLength = (USHORT)(String->Length + sizeof(WCHAR));
}

static BOOLEAN Is(PUNICODE_STRING Name, const WCHAR *Text)
{
    return (BOOLEAN)(Name->Length == wcslen(Text) * sizeof(WCHAR) &&
                     !memcmp(Name->Buffer, Text, Name->Length));
}

static NTSTATUS NTAPI FakeOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    (void)Access;
    ++Opens;
    *Key = NULL;
    if (Attributes->RootDirectory == NULL && Is(Attributes->ObjectName, PATH)) {
        *Key = SERVICE;
    } else if (Attributes->RootDirectory == SERVICE && Is(Attributes->ObjectName, L"Parameters\\F03Quiet")) {
        if (!NT_SUCCESS(OpenStatus)) return OpenStatus;
        if (!HaveParameters) return STATUS_OBJECT_PATH_NOT_FOUND;
        if (!HaveMark) return STATUS_OBJECT_NAME_NOT_FOUND;
        *Key = MARK;
    } else {
        return STATUS_INVALID_PARAMETER;
    }
    ++Handles;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FakeCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes,
                                    ULONG TitleIndex, PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    (void)Access; (void)TitleIndex; (void)Class; (void)Disposition;
    *Key = NULL;
    if (Attributes->RootDirectory == SERVICE && Is(Attributes->ObjectName, L"Parameters")) {
        if (!HaveParameters) ParametersVolatile = (BOOLEAN)(Options == REG_OPTION_VOLATILE);
        HaveParameters = TRUE;
        *Key = PARAMETERS;
    } else if (Attributes->RootDirectory == PARAMETERS && Is(Attributes->ObjectName, L"F03Quiet")) {
        if (!NT_SUCCESS(CreateStatus)) return CreateStatus;
        if (!HaveMark) MarkVolatile = (BOOLEAN)(Options == REG_OPTION_VOLATILE);
        HaveMark = TRUE;
        *Key = MARK;
    } else {
        return STATUS_INVALID_PARAMETER;
    }
    ++Handles;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FakeSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG TitleIndex, ULONG Type,
                                      PVOID Data, ULONG Size)
{
    (void)TitleIndex;
    if (!NT_SUCCESS(SetStatus)) return SetStatus;
    if (Key != MARK || !Is(Name, L"Quiet") || Type != REG_DWORD || Size != 4) return STATUS_INVALID_PARAMETER;
    HaveValue = TRUE;
    MarkValue = *(ULONG *)Data;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FakeQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class,
                                        PVOID Data, ULONG Size, PULONG Result)
{
    PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)Data;

    if (!NT_SUCCESS(QueryStatus)) return QueryStatus;
    if (Key != MARK || !Is(Name, L"Quiet") || Class != KeyValuePartialInformation ||
        Size < sizeof(*info) + sizeof(ULONG)) return STATUS_INVALID_PARAMETER;
    if (!HaveValue) return STATUS_OBJECT_NAME_NOT_FOUND;
    info->TitleIndex = 0;
    info->Type = REG_DWORD;
    info->DataLength = 4;
    memcpy(info->Data, &MarkValue, 4);
    *Result = sizeof(*info);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FakeClose(HANDLE Key)
{
    (void)Key;
    --Handles;
    return STATUS_SUCCESS;
}

#include "rdcf03.c"

static int Failures, Checks;

static void Check(int Result, const char *Name)
{
    ++Checks;
    if (!Result) ++Failures;
    printf("%s %s\n", Result ? "ok  " : "FAIL", Name);
}

/* a driver just loaded: its own data is new */
static void Reload(void) { Known = Marked = FALSE; }

static void Boot(void)
{
    if (MarkVolatile) HaveMark = MarkVolatile = HaveValue = FALSE;
    Reload();
}

int __cdecl main(void)
{
    FakeInitString(&NtRegistryPath, PATH);
    HaveParameters = TRUE;
    Check(!RdcF03Quiet() && Handles == 0, "no key: F03 may open");
    Opens = 0;
    Check(!RdcF03Quiet() && Opens == 0, "the registry is read once");
    Check(RdcF03Arm() && HaveMark && MarkValue == 1 && Handles == 0, "the mark is written before the commands");
    Check(MarkVolatile, "the key is volatile");
    Reload();
    Check(RdcF03Quiet() && !RdcF03Arm() && Handles == 0, "a set-up that never ended leaves the mark");
    Reload();
    MarkValue = 0;
    Check(!RdcF03Quiet() && RdcF03Arm(), "the mark is written again");
    RdcF03Finish(FALSE);
    Check(!RdcF03Quiet() && MarkValue == 0 && Handles == 0, "a finished set-up takes the mark back");
    Reload();
    Check(!RdcF03Quiet() && Handles == 0, "a taken back mark lets the next instance open F03");
    Check(RdcF03Arm(), "the next set-up");
    RdcF03Finish(TRUE);
    Check(RdcF03Quiet() && MarkValue == 1 && !RdcF03Arm(), "the mark holds while the driver runs");
    Reload();
    Check(RdcF03Quiet() && Handles == 0, "the mark holds after an unload and reload");
    Boot();
    Check(!RdcF03Quiet() && Handles == 0, "the next boot starts without the mark");

    HaveParameters = FALSE;
    Reload();
    Check(!RdcF03Quiet(), "no Parameters key: F03 may open");
    Check(RdcF03Arm() && HaveParameters && !ParametersVolatile && MarkVolatile && Handles == 0,
          "Parameters is created as a lasting key");
    Boot();
    CreateStatus = STATUS_INSUFFICIENT_RESOURCES;
    Check(!RdcF03Arm() && !RdcF03Quiet() && Handles == 0, "a refused key lets no command be sent");
    CreateStatus = STATUS_SUCCESS;
    SetStatus = STATUS_INSUFFICIENT_RESOURCES;
    Check(!RdcF03Arm() && !RdcF03Quiet() && Handles == 0, "a refused value lets no command be sent");
    SetStatus = STATUS_SUCCESS;
    Check(RdcF03Arm(), "the registry takes the mark again");
    SetStatus = STATUS_INSUFFICIENT_RESOURCES;
    RdcF03Finish(FALSE);
    SetStatus = STATUS_SUCCESS;
    Check(!RdcF03Quiet() && RdcF03Arm(), "a mark left behind does not stop this instance");
    RdcF03Finish(FALSE);
    Reload();
    QueryStatus = STATUS_INSUFFICIENT_RESOURCES;
    Check(RdcF03Quiet() && Handles == 0, "an unreadable value does not clear F03");
    QueryStatus = STATUS_SUCCESS;
    Reload();
    OpenStatus = STATUS_INSUFFICIENT_RESOURCES;
    Check(RdcF03Quiet() && Handles == 0, "an unreadable registry does not clear F03");
    OpenStatus = STATUS_SUCCESS;
    Reload();
    NtRegistryPath.Length = 0;
    Check(!RdcF03Quiet() && !RdcF03Arm() && Handles == 0, "no service path");
    printf("RESULT trdcf03 %s (%d checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
