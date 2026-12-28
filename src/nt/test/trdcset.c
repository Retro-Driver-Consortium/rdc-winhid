/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of the "not set" rows of the NT settings reader (record 0027,
 * section 9): rdchset.c with the Stick rows as the installer writes them, out
 * of range, and set. The clamped rows are covered by thidiimg.c.
 */
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "ntdrv.h"

#define ZwOpenKey FakeOpenKey
#define ZwQueryValueKey FakeQueryValue
#define ZwClose FakeClose
#undef RtlInitUnicodeString
#define RtlInitUnicodeString FakeInitString
#undef KeGetCurrentIrql
#define KeGetCurrentIrql() PASSIVE_LEVEL

ULONG UsbDebugLevel;
void UsbLog(ULONG Level, const char *Fmt, ...) { (void)Level; (void)Fmt; }
void UsbMemCpy(void *To, const void *From, ULONG Bytes) { memcpy(To, From, Bytes); }

static const struct { const WCHAR *Name; ULONG Value; } Values[] = {
    { L"StickSpeed", 0xFFFFFFFFUL },            /* the installer's not set */
    { L"StickReach", 256 },                     /* out of range */
    { L"StickPressSelect", 2 },
    { L"StickJenks", 135 },                     /* set, equal to the power-on value */
    { L"StickMiddleButton", 0 },
    { L"StickInertia", 0 },
    { L"StickDragHyst", 255 },
    { L"WheelMode", 99 },                       /* a row with a default is clamped */
    { L"Ps2Byd", 1 }
};

static VOID NTAPI FakeInitString(PUNICODE_STRING String, PCWSTR Text)
{
    String->Buffer = (PWSTR)Text;
    String->Length = (USHORT)(wcslen(Text) * sizeof(WCHAR));
    String->MaximumLength = (USHORT)(String->Length + sizeof(WCHAR));
}

static NTSTATUS NTAPI FakeOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    (void)Access;
    *Key = Attributes->RootDirectory == NULL ? (HANDLE)1 : (HANDLE)2;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FakeQueryValue(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class,
                                     PVOID Data, ULONG Length, PULONG Used)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)Data;
    unsigned i;

    (void)Class; (void)Length;
    for (i = 0; Key == (HANDLE)2 && i < sizeof(Values) / sizeof(Values[0]); i++) {
        if (wcscmp(Name->Buffer, Values[i].Name)) continue;
        value->Type = REG_DWORD;
        value->DataLength = sizeof(ULONG);
        memcpy(value->Data, &Values[i].Value, sizeof(ULONG));
        *Used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS NTAPI FakeClose(HANDLE Key) { (void)Key; return STATUS_SUCCESS; }

#include "rdchset.c"

static int Failures, Checks;

static void Check(int Result, const char *Name)
{
    ++Checks;
    if (!Result) ++Failures;
    printf("%s %s\n", Result ? "ok  " : "FAIL", Name);
}

int __cdecl main(void)
{
    UNICODE_STRING path;

    FakeInitString(&path, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\TEST");
    RdcSetLoad(&path, L"TEST");
    Check(RdcGetConfig("StickSpeed", 7777) == 7777, "the installer's value is not set");
    Check(RdcGetConfig("StickReach", 7777) == 7777 && RdcGetConfig("StickPressSelect", 7777) == 7777,
          "a value outside the range is not set");
    Check(RdcGetConfig("StickJenks", 7777) == 135 && RdcGetConfig("StickMiddleButton", 7777) == 0,
          "a value in the range is set");
    Check(RdcGetConfig("StickInertia", 7777) == 0 && RdcGetConfig("StickDragHyst", 7777) == 255,
          "the ends of the range are set");
    Check(RdcGetConfig("StickThresh", 7777) == 7777, "an absent value is not set");
    Check(RdcGetConfig("WheelMode", 7777) == RDC_SET_WheelMode_MAX, "other rows are clamped");
    Check(RdcGetConfig("Ps2Byd", 0) == (RDC_SET_IMAGE == RDC_SET_IMAGE_PS2),
          "Ps2Byd reaches the PS/2 driver from the registry");
    printf("RESULT trdcset %s (%d checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
