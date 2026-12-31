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

/* Record 0048: one more stored value, and what fails to be read. */
static const WCHAR *Extra;
static ULONG ExtraValue;
static NTSTATUS OpenStatus, ParametersStatus, QueryStatus = STATUS_OBJECT_NAME_NOT_FOUND;

static VOID NTAPI FakeInitString(PUNICODE_STRING String, PCWSTR Text)
{
    String->Buffer = (PWSTR)Text;
    String->Length = (USHORT)(wcslen(Text) * sizeof(WCHAR));
    String->MaximumLength = (USHORT)(String->Length + sizeof(WCHAR));
}

static NTSTATUS NTAPI FakeOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    NTSTATUS status = Attributes->RootDirectory == NULL ? OpenStatus : ParametersStatus;

    (void)Access;
    if (!NT_SUCCESS(status)) return status;
    *Key = Attributes->RootDirectory == NULL ? (HANDLE)1 : (HANDLE)2;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FakeQueryValue(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class,
                                     PVOID Data, ULONG Length, PULONG Used)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)Data;
    unsigned i;

    (void)Class; (void)Length;
    if (Key == (HANDLE)2 && Extra != NULL && !wcscmp(Name->Buffer, Extra)) {
        value->Type = REG_DWORD;
        value->DataLength = sizeof(ULONG);
        memcpy(value->Data, &ExtraValue, sizeof(ULONG));
        *Used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    for (i = 0; Key == (HANDLE)2 && i < sizeof(Values) / sizeof(Values[0]); i++) {
        if (wcscmp(Name->Buffer, Values[i].Name)) continue;
        value->Type = REG_DWORD;
        value->DataLength = sizeof(ULONG);
        memcpy(value->Data, &Values[i].Value, sizeof(ULONG));
        *Used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    return QueryStatus;
}

static NTSTATUS NTAPI FakeClose(HANDLE Key) { (void)Key; return STATUS_SUCCESS; }

/* The values change at DISPATCH_LEVEL between an odd serial and an even one. */
extern volatile ULONG RdcSetSerial;
static KIRQL Irql;
static ULONG Raised, WrongIrql;
static void FakeRaise(KIRQL To, KIRQL *Old) { *Old = Irql; Irql = To; Raised++; WrongIrql += (RdcSetSerial & 1) != 0; }
static void FakeLower(KIRQL To) { Irql = To; WrongIrql += (RdcSetSerial & 1) != 0; }
#undef KeRaiseIrql
#undef KeLowerIrql
#define KeRaiseIrql FakeRaise
#define KeLowerIrql FakeLower

#include "rdchset.c"
#include "../../core/status/rdchreload.c"
volatile ULONG RdcSetSerial;

static int Failures, Checks;

static void Check(int Result, const char *Name)
{
    ++Checks;
    if (!Result) ++Failures;
    printf("%s %s\n", Result ? "ok  " : "FAIL", Name);
}

static struct rdch_reload Answer;
static UNICODE_STRING Path;

static ULONG Named(const char *Name)
{
    ULONG i, n = 0;

    for (i = 0; i < Answer.waiting; i++) n += !strcmp(Answer.entry[i].name, Name);
    return n;
}

/* Record 0048, section 5: for every row a changed value is in force after the
   call or named by the answer, never neither and never both. */
static void Reload(void)
{
    ULONG i, serial, before, works, when, rows = 0, now = 0;
    BOOLEAN each = TRUE, again = TRUE, back = TRUE, unread = TRUE, taken;

    Check(RdcSetReload(&Answer) && !Answer.changed && !Answer.waiting, "nothing changed, nothing named");
    for (i = 0; i < SET_COUNT && each; i++) {
        const RDC_SET_ROW *row = &RdcSetTable[i];

        if (!(row->Images & RDC_SET_IMAGE)) continue;
        ++rows;
        before = RdcGetConfig(row->Name, 7777);
        serial = RdcSetSerial;
        /* another one than works now */
        works = InForce(row, &Cache[i]);
        ExtraValue = row->Max;
        if (ExtraValue == 0xFFFFFFFFUL || ExtraValue == works) ExtraValue = row->Min;
        if (ExtraValue == works) ExtraValue = row->Min + 1;
        when = row->When;
        if (when == RDC_SET_PINCH) {
            when = RDC_SET_NOW;
#ifdef PINCH_CHILD
            when = RDC_SET_RESTART;     /* it was off at the start */
#endif
        }
        Extra = row->WideName;
        if (!RdcSetReload(&Answer)) each = FALSE;
        taken = (BOOLEAN)(Answer.changed != 0);
        if (taken) {
            ++now;
            if (Answer.changed != 1 || Answer.waiting || RdcGetConfig(row->Name, 7777) != ExtraValue ||
                RdcSetSerial == serial || when != RDC_SET_NOW) each = FALSE;
        } else if (Answer.waiting != 1 || Named(row->Name) != 1 || Answer.entry[0].wait != RDCH_RL_WAIT_RESTART ||
                   RdcGetConfig(row->Name, 7777) != before || RdcSetSerial != serial || when != RDC_SET_RESTART) {
            each = FALSE;
        }
        if (!each) printf("row %s\n", row->Name);
        if (!RdcSetReload(&Answer) || Answer.changed || Answer.waiting != (taken ? 0 : 1)) again = FALSE;
        /* a value that cannot be read is not one that is not there */
        QueryStatus = STATUS_ACCESS_DENIED;
        before = RdcGetConfig(row->Name, 7777);
        serial = RdcSetSerial;
        Extra = NULL;
        if (RdcSetReload(&Answer) || RdcGetConfig(row->Name, 7777) != before || RdcSetSerial != serial) unread = FALSE;
        QueryStatus = STATUS_OBJECT_NAME_NOT_FOUND;
        if (!RdcSetReload(&Answer) || Answer.waiting) back = FALSE;
    }
    Check(Raised && !WrongIrql && Irql == PASSIVE_LEVEL && !(RdcSetSerial & 1), "the values change at once");
    Check(each, "each row is in force or named, and never both");
    Check(again, "the next answer names what still waits and nothing else");
    Check(unread, "a value that cannot be read changes nothing");
    Check(back, "a value stored back leaves the answer");
    Check(rows > 20 && now > 10 && rows - now > 5, "both kinds of rows");
    Extra = L"MouseInvertWheel";
    ExtraValue = 1;
    OpenStatus = STATUS_ACCESS_DENIED;
    Check(!RdcSetReload(&Answer), "no service key");
    OpenStatus = STATUS_SUCCESS;
    ParametersStatus = STATUS_ACCESS_DENIED;
    Check(!RdcSetReload(&Answer) && RdcGetConfig("MouseInvertWheel", 0) == 0, "a Parameters key that cannot be opened");
    ParametersStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Extra = NULL;
    Check(RdcSetReload(&Answer) && Named("StickJenks") == 1 && RdcGetConfig("StickJenks", 7777) == 135,
          "without the key every value is absent, and the stick's waits");
    ParametersStatus = STATUS_SUCCESS;
    (void)RdcSetReload(&Answer);
    Extra = L"DebugLevel";
    ExtraValue = 2;
    Check(RdcSetReload(&Answer) && UsbDebugLevel == 4, "the log level");
    ExtraValue = 9;
    Check(RdcSetReload(&Answer) && UsbDebugLevel == 4, "the log level is clamped");
    Extra = NULL;
    Check(RdcSetReload(&Answer) && UsbDebugLevel == 2, "and its default");
#ifdef PINCH_CHILD
    Extra = L"TouchpadPinch";
    ExtraValue = 1;
    RdcSetLoad(&Path, L"TEST");
    Extra = NULL;
    Check(RdcSetReload(&Answer) && Answer.changed == 1 && !Answer.waiting && !RdcGetConfig("TouchpadPinch", 0),
          "pinch off");
    Extra = L"TouchpadPinch";
    Check(RdcSetReload(&Answer) && Answer.changed == 1 && !Answer.waiting && RdcGetConfig("TouchpadPinch", 0) == 1,
          "and on again where the pad has its keyboard device");
    Extra = NULL;
#endif
}

int __cdecl main(void)
{
    FakeInitString(&Path, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\TEST");
    RdcSetLoad(&Path, L"TEST");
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
    Reload();
    printf("RESULT trdcset %s (%d checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
