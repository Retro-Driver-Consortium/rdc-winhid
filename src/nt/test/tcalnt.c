/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of calnt.c: the NT calibration producer against a fake registry,
 * console session and clock. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ntdrv.h"
#include "rdchctl.h"
#include "rdchstat.h"

#define KeGetCurrentIrql FakeIrql
#define RtlInitUnicodeString FakeInitString
#define RtlEqualUnicodeString FakeEqualString
#define ZwOpenKey FakeOpenKey
#define ZwEnumerateKey FakeEnumerateKey
#define ZwQueryKey FakeQueryKey
#define ZwQueryValueKey FakeQueryValue
#define ZwClose FakeClose
#define OsAlloc FakeAlloc
#define OsFree FakeFree
#define OsTimeMs FakeTimeMs

static KIRQL FakeIrql(void);
static VOID FakeInitString(PUNICODE_STRING Out, PCWSTR Text);
static BOOLEAN FakeEqualString(PUNICODE_STRING Left, PUNICODE_STRING Right, BOOLEAN Fold);
static NTSTATUS FakeOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes);
static NTSTATUS FakeEnumerateKey(HANDLE Key, ULONG Index, KEY_INFORMATION_CLASS Class,
                                 PVOID Out, ULONG Size, PULONG Used);
static NTSTATUS FakeQueryValue(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class,
                               PVOID Out, ULONG Size, PULONG Used);
static NTSTATUS FakeClose(HANDLE Key);
static NTSTATUS FakeQueryKey(HANDLE Key, KEY_INFORMATION_CLASS Class, PVOID Out, ULONG Size,
                             PULONG Used);
static void *FakeAlloc(ULONG Size);
static void FakeFree(void *Block);
static ULONG FakeTimeMs(void);

#include "calnt.c"

UNICODE_STRING NtRegistryPath;

static unsigned Checks, Failures, Releases, Fits, Depth, BadDepth, Allocations;
static struct rdch_cal_record FitRecord;
static int FitSet, FitRefused, Active = 1;
static ULONG Now = 1000, Epoch = 7;

/* The one binding key of the fake store. */
static struct {
    int calibration, present;
    WCHAR name[200];
    UCHAR data[RDCH_SEAL_BYTES], backup[RDCH_SEAL_BYTES];
    ULONG size, backup_size;
} Store;

#define CHECK(x) Check((x) != 0, #x, __LINE__)

static void Check(int Ok, const char *Text, int Line)
{
    ++Checks;
    if (!Ok) {
        ++Failures;
        printf("FAIL calnt: line %d: %s\n", Line, Text);
    }
}

static KIRQL FakeIrql(void) { return PASSIVE_LEVEL; }

void UsbMemCpy(void *D, const void *S, ULONG L) { memcpy(D, S, L); }
void UsbMemSet(void *D, int V, ULONG L) { memset(D, V, L); }

static VOID FakeInitString(PUNICODE_STRING Out, PCWSTR Text)
{
    USHORT n = 0;

    while (Text[n]) ++n;
    Out->Buffer = (PWSTR)Text;
    Out->Length = (USHORT)(n * sizeof(WCHAR));
    Out->MaximumLength = (USHORT)(Out->Length + sizeof(WCHAR));
}

static BOOLEAN FakeEqualString(PUNICODE_STRING Left, PUNICODE_STRING Right, BOOLEAN Fold)
{
    ULONG i, n = Left->Length / sizeof(WCHAR);

    if (Left->Length != Right->Length) return FALSE;
    for (i = 0; i < n; ++i) {
        WCHAR a = Left->Buffer[i], b = Right->Buffer[i];
        if (Fold && a >= 'a' && a <= 'z') a -= 32;
        if (Fold && b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return FALSE;
    }
    return TRUE;
}

/* 1 service key, 2 Parameters, 3 Calibration, 4 the binding key. */
static NTSTATUS FakeOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    ULONG parent = (ULONG)Attributes->RootDirectory;

    (void)Access;
    if (parent == 3 && !Store.present) return STATUS_OBJECT_NAME_NOT_FOUND;
    if (parent == 2 && !Store.calibration) return STATUS_OBJECT_NAME_NOT_FOUND;
    *Key = (HANDLE)(parent + 1);
    return STATUS_SUCCESS;
}

static NTSTATUS FakeEnumerateKey(HANDLE Key, ULONG Index, KEY_INFORMATION_CLASS Class,
                                 PVOID Out, ULONG Size, PULONG Used)
{
    PKEY_BASIC_INFORMATION info = Out;
    ULONG n = 0;

    (void)Key; (void)Class; (void)Size;
    if (Index || !Store.present) return STATUS_NO_MORE_ENTRIES;
    while (Store.name[n]) ++n;
    info->NameLength = n * sizeof(WCHAR);
    memcpy(info->Name, Store.name, info->NameLength);
    *Used = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + info->NameLength;
    return STATUS_SUCCESS;
}

static NTSTATUS FakeQueryValue(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class,
                               PVOID Out, ULONG Size, PULONG Used)
{
    PKEY_VALUE_PARTIAL_INFORMATION info = Out;
    int backup = Name->Length == 14 * sizeof(WCHAR);
    const UCHAR *data = backup ? Store.backup : Store.data;
    ULONG size = backup ? Store.backup_size : Store.size;

    (void)Key; (void)Class; (void)Size;
    if (!size) return STATUS_OBJECT_NAME_NOT_FOUND;
    info->TitleIndex = 0;
    info->Type = REG_BINARY;
    info->DataLength = size;
    memcpy(info->Data, data, size);
    *Used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + size;
    return STATUS_SUCCESS;
}

static NTSTATUS FakeClose(HANDLE Key) { (void)Key; return STATUS_SUCCESS; }

static int Renamed;     /* the opened key is not the one that was found */

static NTSTATUS FakeQueryKey(HANDLE Key, KEY_INFORMATION_CLASS Class, PVOID Out, ULONG Size,
                             PULONG Used)
{
    NTSTATUS status = FakeEnumerateKey(Key, 0, Class, Out, Size, Used);

    if (NT_SUCCESS(status) && Renamed) ((PKEY_BASIC_INFORMATION)Out)->Name[0] ^= 0x20;
    return status;
}
static void *FakeAlloc(ULONG Size) { ++Allocations; return malloc(Size); }
static void FakeFree(void *Block) { --Allocations; free(Block); }
static ULONG FakeTimeMs(void) { return Now; }

ULONG NtStatusConsoleEpoch(PULONG Session)
{
    if (Session) *Session = 0;
    return Epoch;
}

BOOLEAN NtStatusCallerActive(PIRP Irp, ULONG Console)
{
    (void)Irp; (void)Console;
    return (BOOLEAN)Active;
}

static int HandoffAtLock;
static void Lock(void)
{
    if (Depth++) BadDepth = 1;
    if (HandoffAtLock) { HandoffAtLock = 0; ++Epoch; }
}
static void Unlock(void) { if (Depth-- != 1) BadDepth = 1; }

static void Release(void *Context, unsigned Kind)
{
    (void)Context; (void)Kind;
    ++Releases;
}

static BOOLEAN Fit(void *Context, const struct rdch_cal_record *Record)
{
    (void)Context;
    if (FitRefused) return FALSE;
    ++Fits;
    FitSet = Record != NULL;
    if (Record) FitRecord = *Record;
    return TRUE;
}

static unsigned Cleanups;
static int NotReady;

static void Cleanup(void *Context, const void *Owner)
{
    (void)Context; (void)Owner;
    ++Cleanups;
}

static BOOLEAN Ready(void *Context)
{
    (void)Context;
    return (BOOLEAN)!NotReady;
}

static const NT_CAL_OPS Ops = { Release, Fit, NULL, NULL, NULL, Cleanup, Ready };

static UCHAR Reply[512];
static ULONG Used;

static void Put16(UCHAR *p, unsigned v) { p[0] = (UCHAR)v; p[1] = (UCHAR)(v >> 8); }
static void Put32(UCHAR *p, ULONG v) { Put16(p, v); Put16(p + 2, v >> 16); }

/* One control request; returns the NTSTATUS. The result word of the reply is
 * Result(). */
static NTSTATUS Call(void *File, ULONG Code, ULONG Id, ULONG Generation, unsigned Flags,
                     ULONG Token, const UCHAR *Record)
{
    static UCHAR buffer[512];
    IRP irp;
    IO_STACK_LOCATION stack;
    ULONG in = Record ? 88 : 24;
    NTSTATUS status;

    memset(&irp, 0, sizeof(irp));
    memset(&stack, 0, sizeof(stack));
    memset(buffer, 0, sizeof(buffer));
    Put16(buffer, 1);
    Put16(buffer + 2, in - 24);
    Put32(buffer + 4, Id);
    Put32(buffer + 8, Generation);
    Put16(buffer + 12, RDCH_ST_KIND_SCREEN);
    Put16(buffer + 14, Flags);
    Put32(buffer + 16, Token);
    if (Record) memcpy(buffer + 24, Record, 64);
    if (Code == RDCHCTL_CAL_STREAM) {
        in = Flags == 1 ? 28 : 24;
        Put16(buffer + 2, in - 24);
    }
    irp.AssociatedIrp.SystemBuffer = buffer;
    stack.FileObject = File;
    stack.Parameters.DeviceIoControl.IoControlCode = Code;
    stack.Parameters.DeviceIoControl.InputBufferLength = in;
    stack.Parameters.DeviceIoControl.OutputBufferLength = sizeof(buffer);
    status = NtCalIoctl(&irp, &stack);
    Used = NT_SUCCESS(status) ? (ULONG)irp.IoStatus.Information : 0;
    memcpy(Reply, buffer, sizeof(Reply));
    return status;
}

static unsigned Result(void) { return Reply[20]; }
static ULONG Token(void) { return Get32(Reply + 16); }

static void Record(UCHAR *Out, unsigned Mode, unsigned Protocol, ULONG Verified, ULONG Revision)
{
    struct rdch_cal_record r;

    memset(&r, 0, sizeof(r));
    r.mode = (rdch_u16)Mode;
    if (Mode == 2) {
        r.points = 4;
        r.q[0] = -8192;
        r.q[2] = 8192;
        r.q[4] = 8192;
    }
    r.protocol = (rdch_u16)Protocol;
    r.verified = Verified;
    r.rotation = (rdch_u16)(Mode == 2 ? RDCH_CAL_UNBOUND : 0);
    r.revision = Revision;
    CHECK(rdch_cal_encode(Out, RDCH_CAL_BYTES, &r));
}

/* What the client does between Save and Apply. */
static void Commit(const UCHAR *Data)
{
    Store.calibration = Store.present = 1;
    CHECK(rdch_seal_encode(Store.data, Data));
    Store.size = RDCH_SEAL_BYTES;
}

static struct tw_frame Frame(int Down, unsigned x, unsigned y)
{
    struct tw_frame f;

    memset(&f, 0, sizeof(f));
    f.app = TW_APP_TOUCHSCREEN;
    if (Down) {
        f.n = 1;
        f.c[0].flags = TW_CF_TIP | TW_CF_RANGE;
        f.c[0].x = (tw_u16)x;
        f.c[0].y = (tw_u16)y;
    }
    return f;
}

static BOOLEAN Feed(NT_CAL *Cal, int Down)
{
    struct tw_frame f = Frame(Down, 100, 200);
    BOOLEAN consumed;

    Lock();
    consumed = NtCalFrame(Cal, &f, FALSE);
    Unlock();
    return consumed;
}

static struct rdch_st_row Row(NT_CAL *Cal)
{
    struct rdch_st_row row;

    memset(&row, 0, sizeof(row));
    row.kind = RDCH_ST_KIND_SCREEN;
    NtCalRow(Cal, &row);
    return row;
}

static void Start(NT_CAL *Cal, ULONG Id, ULONG Generation, const char *Binding,
                  ULONG Protocol, ULONG Baud, BOOLEAN Required)
{
    NT_CAL_START s;

    s.Id = Id;
    s.Generation = Generation;
    s.Kinds = 1UL << RDCH_ST_KIND_SCREEN;
    s.Binding = Binding;
    s.Protocol = Protocol;
    s.Baud = Baud;
    s.Required = Required;
    Lock();
    NtCalStart(Cal, &Ops, Cal, &s);
    Unlock();
}

static void Stop(NT_CAL *Cal)
{
    Lock();
    NtCalStop(Cal);
    Unlock();
}

static NT_CAL Screen, Twin, Serial;
static FILE_OBJECT FileA, FileB;
static const char Binding[] = "I2C_V04F3_P3022_2C_C%5C%5FSB%5F%2EPCI0%2EI2C1";

static void HidScreen(void)
{
    UCHAR record[RDCH_CAL_BYTES];
    ULONG token, i;

    Start(&Screen, 1, 5, Binding, 0, 0, FALSE);
    for (i = 0; Binding[i]; ++i) Store.name[i] = Binding[i];
    CHECK(!FitSet);
    CHECK(Row(&Screen).caps == (RDCH_ST_CAP_OPTIONAL_FIT | RDCH_ST_CAP_CAPTURE |
                                RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET));
    CHECK(!Row(&Screen).cal_valid && !Row(&Screen).fit_required);
    CHECK(!Feed(&Screen, 1) && !Feed(&Screen, 0));

    Active = 0;
    CHECK(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 5, 1, 0, NULL) == STATUS_ACCESS_DENIED);
    Active = 1;
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_IDENTITY, 1, 5, 0, 0, NULL)) && !Result());
    CHECK(Reply[24] == strlen(Binding) && Reply[26] == 3 &&
          !memcmp(Reply + 32, Binding, strlen(Binding)));

    Releases = 0;
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 5, 1, 0, NULL)) && !Result());
    token = Token();
    CHECK(token && Releases);
    CHECK(Row(&Screen).state & RDCH_ST_S_CALIBRATING);
    CHECK(Feed(&Screen, 1));
    Now += 20;
    CHECK(Feed(&Screen, 0));
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_READ, 1, 5, 0, token, NULL)) && !Result());
    CHECK(Reply[24] == 2 && Reply[36] == 100 && Reply[38] == 200);
    /* The other handle has neither the lease nor the right to start one. */
    CHECK(NT_SUCCESS(Call(&FileB, RDCHCTL_CAL_READ, 1, 5, 0, token, NULL)) && Result() == 6);
    CHECK(NT_SUCCESS(Call(&FileB, RDCHCTL_CAL_BEGIN, 1, 5, 1, 0, NULL)) && Result() == 5);

    /* Save, then Apply before the store holds the record: refused. */
    Record(record, 2, 0, 0, 1);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_SAVE, 1, 5, 0, token, record)) && !Result());
    token = Get32(Reply + 24);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_APPLY, 1, 5, 0, token, NULL)) && Result() == 8);
    CHECK(!FitSet && !Row(&Screen).cal_valid);

    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 5, 1, 0, NULL)) && !Result());
    token = Token();
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_SAVE, 1, 5, 0, token, record)) && !Result());
    token = Get32(Reply + 24);
    Commit(record);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_APPLY, 1, 5, 0, token, NULL)) && !Result());
    CHECK(FitSet && FitRecord.q[0] == -8192 && Row(&Screen).cal_valid);

    /* The fit survives a restart of the slot. */
    Stop(&Screen);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_IDENTITY, 1, 5, 0, 0, NULL)) && Result() == 6);
    FitSet = 0;
    Start(&Screen, 1, 6, Binding, 0, 0, FALSE);
    CHECK(FitSet && FitRecord.revision == 1 && Row(&Screen).cal_valid);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 5, 1, 0, NULL)) && Result() == 6);

    /* A rejected record keeps the one in force. */
    Record(record, 0, 0, 0, 2);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_SAVE, 1, 6, 1, 0, record)) && !Result());
    token = Get32(Reply + 24);
    Commit(record);
    FitRefused = 1;
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_APPLY, 1, 6, 0, token, NULL)) && Result() == 8);
    FitRefused = 0;
    CHECK(Row(&Screen).cal_valid);

    /* Reset removes the fit. */
    Record(record, 0, 0, 0, 3);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_SAVE, 1, 6, 1, 0, record)) && !Result());
    token = Get32(Reply + 24);
    Commit(record);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_APPLY, 1, 6, 0, token, NULL)) && !Result());
    CHECK(!FitSet && !Row(&Screen).cal_valid);

    /* A finger held while a fit is applied gives no input until it lifts. */
    Record(record, 0, 0, 0, 4);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_SAVE, 1, 6, 1, 0, record)) && !Result());
    token = Get32(Reply + 24);
    Commit(record);
    CHECK(!Feed(&Screen, 1));
    Releases = 0;
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_APPLY, 1, 6, 0, token, NULL)) && !Result());
    CHECK(Releases && Feed(&Screen, 1) && Feed(&Screen, 0));
    CHECK(!Feed(&Screen, 1) && !Feed(&Screen, 0));

    /* A finger capture leaves the pen row's activity, and a status read
     * after a console handoff shows no capture. */
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL)) && !Result());
    {
        struct rdch_st_row pen;

        memset(&pen, 0, sizeof(pen));
        pen.kind = RDCH_ST_KIND_PEN;
        pen.state = RDCH_ST_S_PEN_IN_RANGE;
        NtCalRow(&Screen, &pen);
        CHECK(pen.state & RDCH_ST_S_PEN_IN_RANGE);
    }
    ++Epoch;
    CHECK(!(Row(&Screen).state & RDCH_ST_S_CALIBRATING));

    /* A fit that loads under a finger already down gives no input until it
     * lifts. */
    Stop(&Screen);
    Start(&Screen, 1, 6, Binding, 0, 0, FALSE);
    Lock(); NtCalHeld(&Screen, 1U << RDCH_ST_KIND_SCREEN); Unlock();
    CHECK(!Row(&Screen).cal_valid && !Feed(&Screen, 1) && !Feed(&Screen, 0));
    Record(record, 2, 0, 0, 5);
    Commit(record);
    Stop(&Screen);
    Start(&Screen, 1, 6, Binding, 0, 0, FALSE);
    Releases = 0;
    Lock(); NtCalHeld(&Screen, 1U << RDCH_ST_KIND_SCREEN); Unlock();
    CHECK(Row(&Screen).cal_valid && Releases);
    CHECK(Feed(&Screen, 1) && Feed(&Screen, 0) && !Feed(&Screen, 1) && !Feed(&Screen, 0));

    /* A finger left on the screen by an abandoned capture gives no input
     * until it lifts. */
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL)) && !Result());
    CHECK(Feed(&Screen, 1));
    Lock(); NtCalTick(); Unlock();
    CHECK(Row(&Screen).state & RDCH_ST_S_CALIBRATING);
    Releases = Cleanups = 0;
    NtCalCleanup(&FileB);
    CHECK(Cleanups == 1);
    CHECK(Row(&Screen).state & RDCH_ST_S_CALIBRATING);
    NtCalCleanup(&FileA);
    CHECK(Releases && !(Row(&Screen).state & RDCH_ST_S_CALIBRATING));
    CHECK(Feed(&Screen, 1) && Feed(&Screen, 0));
    CHECK(!Feed(&Screen, 1) && !Feed(&Screen, 0));

    /* Inactivity and a console handoff end the lease from the worker. */
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL)) && !Result());
    Now += 6000;
    Lock(); NtCalTick(); Unlock();
    CHECK(!(Row(&Screen).state & RDCH_ST_S_CALIBRATING));
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL)) && !Result());
    ++Epoch;
    Lock(); NtCalTick(); Unlock();
    CHECK(!(Row(&Screen).state & RDCH_ST_S_CALIBRATING));

    /* A console handoff while the call waits for the lock is not admitted,
     * and one during a capture ends it before the next frame. */
    HandoffAtLock = 1;
    CHECK(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL) == STATUS_ACCESS_DENIED);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL)) && !Result());
    ++Epoch;
    CHECK(!Feed(&Screen, 0) && !(Row(&Screen).state & RDCH_ST_S_CALIBRATING));
    /* A frame skipped at a capture boundary holds its touch until it lifts. */
    {
        struct tw_frame f = Frame(1, 5, 5);
        CHECK(rdch_cap_feed_skip(&Screen.Feed, &f));
        CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL)) && !Result());
        i = Token();
        CHECK(Feed(&Screen, 1));
        CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_READ, 1, 6, 0, i, NULL)) && !Reply[24]);
        CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_END, 1, 6, 0, i, NULL)) && !Result());
        CHECK(Feed(&Screen, 1) && Feed(&Screen, 0) && !Feed(&Screen, 1) && !Feed(&Screen, 0));
    }
    CHECK(Call(&FileA, RDCHCTL_CAL_STREAM, 9, 1, 7, 5, NULL) == STATUS_INVALID_PARAMETER);

    NotReady = 1;
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL)) && Result() == 10);
    NotReady = 0;
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_STREAM, 9, 1, 1, 0, NULL)) && Used == 24 &&
          Result() == 6 && !Token());

    /* A key renamed between the search and the open is not read. */
    Stop(&Screen);
    Renamed = 1;
    Start(&Screen, 1, 6, Binding, 0, 0, FALSE);
    CHECK(!FitSet && Row(&Screen).caps == RDCH_ST_CAP_OPTIONAL_FIT);
    Renamed = 0;
    Stop(&Screen);
    Start(&Screen, 1, 6, Binding, 0, 0, FALSE);

    /* Two slots with one binding share the record: one capture at a time. */
    Start(&Twin, 2, 1, Binding, 0, 0, FALSE);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 6, 1, 0, NULL)) && !Result());
    CHECK(NT_SUCCESS(Call(&FileB, RDCHCTL_CAL_BEGIN, 2, 1, 1, 0, NULL)) && Result() == 5);
    Stop(&Twin);
    Stop(&Screen);

    /* An unidentified device has no capture. */
    Start(&Screen, 1, 7, NULL, 0, 0, FALSE);
    CHECK(Row(&Screen).caps == RDCH_ST_CAP_OPTIONAL_FIT);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 7, 1, 0, NULL)) && Result() == 10);
    Stop(&Screen);
}

static void SerialScreen(void)
{
    static const char name[] = "SER_COM1_ELO";
    UCHAR record[RDCH_CAL_BYTES];
    ULONG i;

    memset(&Store, 0, sizeof(Store));
    for (i = 0; name[i]; ++i) Store.name[i] = name[i];
    /* No record: nothing is delivered and capture waits for verification. */
    Start(&Serial, 1, 1, name, 1, 9600, TRUE);
    CHECK(!FitSet && Row(&Serial).fit_required && !Row(&Serial).cal_valid);
    CHECK(Row(&Serial).caps & RDCH_ST_CAP_CAPTURE_READY);
    CHECK(Feed(&Serial, 1) && Feed(&Serial, 0));
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 1, 1, 0, NULL)) && Result() == 10);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_SAVE, 1, 1, 2, 9, record)) && Result() != 0);
    Stop(&Serial);

    /* A verified fit delivers; one verified at another speed does not. */
    Record(record, 2, 1, 9600, 4);
    Commit(record);
    Start(&Serial, 1, 2, name, 1, 9600, TRUE);
    CHECK(FitSet && Row(&Serial).cal_valid && !Feed(&Serial, 1) && !Feed(&Serial, 0));
    CHECK(!(Row(&Serial).caps & RDCH_ST_CAP_CAPTURE_READY));
    /* A fit of another speed is not saved for this port. */
    CHECK(NtCalReload(TRUE));
    CHECK(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 2, 1, 0, NULL) == STATUS_DEVICE_BUSY);
    CHECK(NtCalReload(FALSE));
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_BEGIN, 1, 2, 1, 0, NULL)) && !Result());
    /* Its lease keeps a Reload out, and a refused one holds nothing back. */
    CHECK(!NtCalReload(TRUE));
    i = Token();
    Record(record, 2, 1, 19200, 5);
    CHECK(NT_SUCCESS(Call(&FileA, RDCHCTL_CAL_SAVE, 1, 2, 0, i, record)) && Result() == 8);
    Stop(&Serial);
    Start(&Serial, 1, 3, name, 1, 19200, TRUE);
    CHECK(!FitSet && !Row(&Serial).cal_valid && Feed(&Serial, 1));
    Stop(&Serial);
}

int __cdecl main(void)
{
    static WCHAR path[] = L"\\Registry\\Machine\\Services\\RDCHIDI";

    FakeInitString(&NtRegistryPath, path);
    NtCalInit(Lock, Unlock);
    HidScreen();
    SerialScreen();
    CHECK(!BadDepth && !Depth && !Allocations);
    printf("RESULT tcalnt %s (%u checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
