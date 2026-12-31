/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "../img_tser.c"

#define CHECK(e) do { if (!(e)) { printf("FAIL %d: %s\n", __LINE__, #e); exit(1); } } while (0)
#define FILE_TOKEN ((HANDLE)1)
#define SERVICE_TOKEN ((HANDLE)2)
#define KEY_TOKEN ((HANDLE)3)
#define DIAG_TOKEN ((HANDLE)5)
#define CAL_TOKEN ((HANDLE)6)
#define BIND_TOKEN ((HANDLE)7) /* and the next one */
#define BUSY ((NTSTATUS)0xc0000043)

static HANDLE thread, closer, blocked, released, events[7], pendingEvent;
static PIO_STATUS_BLOCK pendingIo;
static HANDLE unloadWaiting;
static int ignoreCleanup, timedJoins;
static DWORD readerId, closerId;
static int eventCount, opens, controls, reads, closed, deleted, joined, closerJoined;
static int downs, ups, keys, moves, serviceCalls, openFail, setupFail, override, hang;
static int missing, unregistered, commQueries, repeatedErrors, recoveryWaits, fragment;
static int exitRace, pendingSetup, previousReader, cancelled, rawReads, rawWrites;
static char debuggerLine[128];
static NTSTATUS lineError, commResult;
static ULONG now, expectedBaud, levelRead, storedWrites;
static ULONG storedOverwritten;
static int extendedRefusal;
static struct rdch_slots stored;
static unsigned silent;
static int late, controlInstalled;
static int debugCopies;
static const WCHAR *setting;
static VOID (NTAPI *run)(PVOID);
ULONG UsbDebugLevel;

ULONG RdcLogLevel(void)
{
    return UsbDebugLevel;
}

/* The stored fits: Parameters\Calibration\<binding>\TouchCalData. */
static struct { WCHAR name[32]; UCHAR data[RDCH_SEAL_BYTES]; } fits[2];
static unsigned fitCount;
static ULONG loadTakes = 5;
static int purged, purgeFails;
/* Run once by the reader between a read and the delivery lock. */
static void (*beforeGate)(void);
/* The X slope of the fits stored next, in Q13, and the last pointer X. */
static long fitSlope = 8192, lastX;
/* A test that hands the reader its bytes one read at a time. */
static int scripted, scriptSize;
static NTSTATUS scriptStatus;
static UCHAR scriptBytes[64];
static HANDLE scriptGo, scriptIdle;

static void StoreFit(const char *binding, unsigned protocol, ULONG baud, unsigned points,
                     ULONG revision)
{
    struct rdch_cal_record record;
    unsigned i, at;
    WCHAR name[32];

    memset(&record, 0, sizeof(record));
    if (points) {
        record.mode = 2;
        record.points = (rdch_u16)points;
        record.q[0] = fitSlope;
        record.q[4] = 8192;
        record.rotation = 0xffff;
    }
    record.protocol = (rdch_u16)protocol;
    record.verified = baud;
    record.revision = revision;
    for (i = 0; binding[i]; ++i) name[i] = (WCHAR)binding[i];
    name[i] = 0;
    for (at = 0; at < fitCount && wcscmp(fits[at].name, name); ++at) ;
    CHECK(at < 2);
    if (at == fitCount) fitCount++;
    wcscpy(fits[at].name, name);
    CHECK(rdch_cal_encode(fits[at].data, RDCH_SEAL_BYTES, &record));
}

/* The fit the cases without their own need: a serial route has no pointer
 * without one. */
static void DefaultFit(void)
{
    fitCount = 0;
    StoreFit("SER_COM12_ELO", TW_SER_ELO, 19200, 4, 1);
}

ULONG NtStatusConsoleEpoch(PULONG session) { if (session) *session = 0; return 2; }
BOOLEAN NtStatusCallerActive(PIRP irp, ULONG console) { (void)irp; (void)console; return TRUE; }
BOOLEAN RtlEqualUnicodeString(const UNICODE_STRING *a, const UNICODE_STRING *b, BOOLEAN fold)
{
    return a->Length == b->Length &&
           !(fold ? _wcsnicmp : wcsncmp)(a->Buffer, b->Buffer, a->Length / sizeof(WCHAR));
}
NTSTATUS ZwQueryKey(HANDLE key, int cls, void *buffer, ULONG cap, ULONG *used)
{
    KEY_BASIC_INFORMATION *info = buffer;
    size_t index = (char *)key - (char *)BIND_TOKEN;

    CHECK(index < fitCount && cls == KeyBasicInformation);
    info->NameLength = (ULONG)(wcslen(fits[index].name) * sizeof(WCHAR));
    *used = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + info->NameLength;
    CHECK(*used <= cap);
    memcpy(info->Name, fits[index].name, info->NameLength);
    return STATUS_SUCCESS;
}
NTSTATUS ZwEnumerateKey(HANDLE key, ULONG index, int cls, void *buffer, ULONG cap, ULONG *used)
{
    KEY_BASIC_INFORMATION *info = buffer;

    CHECK(key == CAL_TOKEN && cls == KeyBasicInformation);
    if (index >= fitCount) return STATUS_NO_MORE_ENTRIES;
    info->NameLength = (ULONG)(wcslen(fits[index].name) * sizeof(WCHAR));
    *used = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + info->NameLength;
    CHECK(*used <= cap);
    memcpy(info->Name, fits[index].name, info->NameLength);
    return STATUS_SUCCESS;
}

static DWORD WINAPI Run(LPVOID ctx) { run(ctx); return 99; }
NTSTATUS PsCreateSystemThread(HANDLE *out, ULONG access, void *a, void *p, void *id,
                              VOID (NTAPI *fn)(PVOID), PVOID ctx)
{
    HANDLE *object = !previousReader && !closer ? &closer : &thread;
    DWORD *tid = object == &closer ? &closerId : &readerId;

    CHECK(!*object && !p);
    run = fn;
    *object = CreateThread(NULL, 0, Run, ctx, CREATE_SUSPENDED, tid);
    CHECK(*object != NULL);
    CHECK(DuplicateHandle(GetCurrentProcess(), *object, GetCurrentProcess(),
                          out, access, FALSE, DUPLICATE_SAME_ACCESS));
    ResumeThread(*object);
    return STATUS_SUCCESS;
}
void PsTerminateSystemThread(NTSTATUS status) { ExitThread((DWORD)status); }
PKTHREAD KeGetCurrentThread(void)
{
    return GetCurrentThreadId() == closerId ? closer : thread;
}
NTSTATUS ObReferenceObjectByPointer(void *p, ULONG a, void *type, int mode)
{ CHECK(p == KeGetCurrentThread()); return STATUS_SUCCESS; }
void ObDereferenceObject(void *p)
{ CHECK((p == thread && joined) || (p == closer && closerJoined)); }
void KeInitializeEvent(KEVENT *e, int type, BOOLEAN state)
{
    e->Handle = CreateEvent(NULL, type == NotificationEvent, state, NULL);
    CHECK(e->Handle != NULL && eventCount < sizeof(events) / sizeof(events[0]));
    events[eventCount++] = e->Handle;
}
void KeSetEvent(KEVENT *e, int i, BOOLEAN wait) { CHECK(SetEvent(e->Handle)); }
NTSTATUS KeWaitForSingleObject(void *o, int reason, int mode, BOOLEAN alert, LARGE_INTEGER *wait)
{
    DWORD result;

    if (beforeGate && o == &SerialGate && GetCurrentThreadId() == readerId) {
        void (*run)(void) = beforeGate;

        beforeGate = NULL;
        run();
    }
    if (o == thread || o == closer) {
        if (ignoreCleanup && o == thread && WaitForSingleObject(o, 0) == WAIT_TIMEOUT) {
            if (wait) {
                CHECK(wait->QuadPart == -50000000);
                timedJoins++;
                return STATUS_TIMEOUT;
            }
            CHECK(SetEvent(unloadWaiting));
        }
        result = WaitForSingleObject(o, previousReader || !wait ? INFINITE : 1000);
        if (result == WAIT_TIMEOUT) return STATUS_TIMEOUT;
        CHECK(result == WAIT_OBJECT_0);
        if (o == thread) joined++;
        else closerJoined++;
        return STATUS_SUCCESS;
    }
    if (wait && wait->QuadPart == -500000) {
        CHECK(repeatedErrors && (reads == 2 || reads == 3) && commQueries == reads);
        CHECK(++recoveryWaits == reads - 1);
    }
    if (wait && wait->QuadPart == -10000000 && missing) return STATUS_TIMEOUT;
    result = WaitForSingleObject(((KEVENT *)o)->Handle,
                wait ? (DWORD)(-wait->QuadPart / 10000) : 5000);
    return result == WAIT_OBJECT_0 ? STATUS_SUCCESS : STATUS_TIMEOUT;
}
NTSTATUS NtCreateEvent(HANDLE *event, ULONG access, OBJECT_ATTRIBUTES *attributes,
                       int type, BOOLEAN state)
{
    CHECK(GetCurrentThreadId() == readerId && type == SynchronizationEvent && !state);
    *event = CreateEvent(NULL, FALSE, FALSE, NULL);
    CHECK(*event != NULL);
    return STATUS_SUCCESS;
}
NTSTATUS NtWaitForSingleObject(HANDLE event, BOOLEAN alert, LARGE_INTEGER *timeout)
{
    CHECK(!alert && !timeout && GetCurrentThreadId() == readerId);
    CHECK(WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0);
    return STATUS_SUCCESS;
}
void RtlInitUnicodeString(PUNICODE_STRING name, const WCHAR *text)
{
    name->Buffer = (PWSTR)text;
    name->Length = (USHORT)(wcslen(text) * sizeof(WCHAR));
    name->MaximumLength = (USHORT)(name->Length + sizeof(WCHAR));
}
NTSTATUS ZwOpenFile(HANDLE *file, ULONG access, OBJECT_ATTRIBUTES *a, PIO_STATUS_BLOCK io,
                    ULONG sharing, ULONG options)
{
    opens++;
    CHECK(GetCurrentThreadId() == readerId && !sharing &&
          options == (ULONG)(previousReader ? FILE_SYNCHRONOUS_IO_NONALERT : 0));
    CHECK(!wcscmp(a->Name->Buffer, override ? L"\\Device\\Serial7" : L"\\DosDevices\\COM12"));
    if (missing && opens == 1) return STATUS_OBJECT_NAME_NOT_FOUND;
    if (openFail) return BUSY;
    *file = FILE_TOKEN;
    return STATUS_SUCCESS;
}
static NTSTATUS BlockIo(HANDLE Event, PIO_STATUS_BLOCK Io);

NTSTATUS ZwDeviceIoControlFile(HANDLE file, HANDLE e, void *apc, void *ctx, PIO_STATUS_BLOCK io,
                               ULONG code, void *input, ULONG size, void *out, ULONG outsize)
{
    static const ULONG codes[] = { IOCTL_SERIAL_SET_BAUD_RATE, IOCTL_SERIAL_SET_LINE_CONTROL,
        IOCTL_SERIAL_SET_TIMEOUTS, IOCTL_SERIAL_SET_HANDFLOW, IOCTL_SERIAL_PURGE };
    CHECK(file == FILE_TOKEN && !closed && (e != NULL || previousReader));
    if (scripted && code == IOCTL_SERIAL_PURGE && controls == 5) {
        CHECK(size == sizeof(ULONG) && *(ULONG *)input == SERIAL_PURGE_RXCLEAR);
        purged++;
        if (purgeFails) {
            purgeFails--;
            return STATUS_DEVICE_DATA_ERROR;
        }
        return STATUS_SUCCESS;
    }
    if (code == IOCTL_SERIAL_GET_COMMSTATUS) {
        if (scripted) {
            RtlZeroMemory(out, outsize);
            io->Information = outsize;
            return STATUS_SUCCESS;
        }
        CHECK(lineError && controls == 5);
        commQueries++;
        CHECK((reads == (fragment ? 2 : 1) && commQueries == 1) ||
              (repeatedErrors && ((reads <= 3 && commQueries == reads) ||
                                  (reads == 6 && commQueries == 4))));
        CHECK(input == NULL && size == 0 && out != NULL && outsize == sizeof(SERIAL_STATUS));
        RtlZeroMemory(out, outsize);
        ((SERIAL_STATUS *)out)->Errors = SERIAL_ERROR_FRAMING;
        io->Information = outsize;
        return commResult;
    }
    CHECK(controls < 5 && code == codes[controls++]);
    if (code == IOCTL_SERIAL_SET_BAUD_RATE)
        CHECK(((SERIAL_BAUD_RATE *)input)->BaudRate == expectedBaud);
    if (code == IOCTL_SERIAL_SET_LINE_CONTROL) {
        SERIAL_LINE_CONTROL *line = input;
        CHECK(line->WordLength == 8 && line->Parity == NO_PARITY && line->StopBits == STOP_BIT_1);
    }
    if (code == IOCTL_SERIAL_SET_TIMEOUTS) {
        SERIAL_TIMEOUTS *t = input;
        CHECK(t->ReadIntervalTimeout == 0 && t->ReadTotalTimeoutMultiplier == 0 &&
              t->ReadTotalTimeoutConstant == 50);
    }
    if (code == IOCTL_SERIAL_SET_HANDFLOW) {
        SERIAL_HANDFLOW *flow = input;
        CHECK(size == sizeof(*flow) && flow->ControlHandShake == SERIAL_DTR_CONTROL &&
              flow->FlowReplace == SERIAL_RTS_CONTROL && flow->XonLimit == 0 && flow->XoffLimit == 0);
    }
    if (code == IOCTL_SERIAL_PURGE)
        CHECK(size == sizeof(ULONG) && *(ULONG *)input == (SERIAL_PURGE_RXCLEAR | SERIAL_PURGE_TXCLEAR));
    if (pendingSetup == controls) return BlockIo(e, io);
    return setupFail == controls ? BUSY : STATUS_SUCCESS;
}
static void Packet(UCHAR *b, int down, UCHAR xHigh)
{
    unsigned i;
    b[0] = 'U'; b[1] = 'T'; b[2] = down ? 1 : 4;
    b[3] = 0; b[4] = xHigh; b[5] = 0; b[6] = 8; b[7] = 0x80; b[8] = 0;
    b[9] = 0xaa;
    for (i = 0; i < 9; i++) b[9] += b[i];
}
static NTSTATUS BlockIo(HANDLE event, PIO_STATUS_BLOCK io)
{
    CHECK(!pendingIo);
    pendingIo = io;
    pendingEvent = event;
    CHECK(SetEvent(blocked));
    if (previousReader) {
        CHECK(WaitForSingleObject(released, INFINITE) == WAIT_OBJECT_0);
        return io->Status;
    }
    return STATUS_PENDING;
}

NTSTATUS ZwReadFile(HANDLE f, HANDLE e, void *a, void *c, PIO_STATUS_BLOCK io,
                    void *out, ULONG size, void *off, void *key)
{
    UCHAR b[10];
    CHECK(f == FILE_TOKEN && !closed && (e != NULL || previousReader) &&
          controls == 5 && size >= sizeof(b));
    if (scripted) {
        CHECK(SetEvent(scriptIdle));
        CHECK(WaitForSingleObject(scriptGo, 5000) == WAIT_OBJECT_0);
        CHECK((ULONG)scriptSize <= size);
        RtlCopyMemory(out, scriptBytes, scriptSize);
        io->Information = scriptSize;
        return scriptStatus;
    }
    now += 50;
    io->Information = 0;
    reads++;
    if (silent && reads <= (int)silent) {
        if (reads == (int)silent && !late) return BlockIo(e, io);
        return STATUS_TIMEOUT;
    }
    if (late) {
        /* The detected touch, its lift, and the next touch. */
        if (reads <= (int)silent + 7) {
            Packet(b, reads != (int)silent + 5, 8);
            RtlCopyMemory(out, b, sizeof(b));
            io->Information = sizeof(b);
        } else return BlockIo(e, io);
        return STATUS_SUCCESS;
    }
    if (fragment) {
        Packet(b, 1, 8);
        switch (reads) {
        case 1:
            RtlCopyMemory(out, b, 4);
            io->Information = 4;
            return STATUS_TIMEOUT;
        case 2:
            if (fragment == 2) return lineError;
            return STATUS_TIMEOUT;
        case 3:
            if (fragment == 3) now += 150;
            RtlCopyMemory(out, b + 4, 6);
            io->Information = 6;
            return STATUS_SUCCESS;
        default:
            CHECK(Recognized == (fragment == 1));
            return BUSY;
        }
    }
    if (repeatedErrors) {
        /* Three errors, two normal reads, then an isolated error. */
        if (reads == 3) CHECK(recoveryWaits == 1);
        if (reads > 3) CHECK(recoveryWaits == 2);
        if (reads <= 3 || reads == 6) return lineError;
        CHECK(commQueries == (reads < 6 ? 3 : 4));
    } else {
        if (reads == 1 && lineError) return lineError;
        CHECK(commQueries == (lineError != 0));
    }
    switch (reads - 1 - commQueries) {
    case 0:
        Packet(b, 1, 8);
        RtlCopyMemory(out, b, 4);
        io->Information = 4;
        return STATUS_TIMEOUT;
    case 1:
        Packet(b, 1, 8);
        RtlCopyMemory(out, b + 4, 6);
        io->Information = 6;
        return STATUS_SUCCESS;
    case 2:
        Packet(b, hang, (UCHAR)(hang ? 12 : 8));
        RtlCopyMemory(out, b, 10);
        io->Information = 10;
        return STATUS_SUCCESS;
    case 3:
        if (hang) {
            CHECK(downs == 1 && ups == 0);
            return BlockIo(e, io);
        }
        return STATUS_TIMEOUT;
    default:
        CHECK(ups == 1);
        return BUSY;
    }
}
NTSTATUS ZwClose(HANDLE h)
{
    if (h == FILE_TOKEN) {
        CHECK(!closed++ && (GetCurrentThreadId() == readerId || GetCurrentThreadId() == closerId));
        if (pendingIo && !ignoreCleanup) {
            CHECK(GetCurrentThreadId() == closerId);
            pendingIo->Status = STATUS_CANCELLED;
            pendingIo = NULL;
            cancelled++;
            CHECK(SetEvent(pendingEvent ? pendingEvent : released));
        }
        if (exitRace) CHECK(SetEvent(released));
    } else if (h != KEY_TOKEN && h != SERVICE_TOKEN && h != DIAG_TOKEN &&
               h != CAL_TOKEN && h != BIND_TOKEN && h != (HANDLE)8) CHECK(CloseHandle(h));
    return STATUS_SUCCESS;
}
NTSTATUS ZwOpenKey(HANDLE *h, ULONG access, OBJECT_ATTRIBUTES *a)
{
    unsigned i;

    if (a->Root == CAL_TOKEN) {
        for (i = 0; i < fitCount; ++i)
            if (!wcsncmp(a->Name->Buffer, fits[i].name, a->Name->Length / sizeof(WCHAR))) {
                *h = (HANDLE)((char *)BIND_TOKEN + i);
                return STATUS_SUCCESS;
            }
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (!wcscmp(a->Name->Buffer, L"Calibration")) {
        if (!fitCount) return STATUS_OBJECT_NAME_NOT_FOUND;
        *h = CAL_TOKEN;
        return STATUS_SUCCESS;
    }
    if (wcsstr(a->Name->Buffer, L"Diagnostics")) {
        CHECK(!wcscmp(a->Name->Buffer,
              L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCTSER\\Diagnostics"));
        if (!stored.present) return STATUS_OBJECT_NAME_NOT_FOUND;
        *h = DIAG_TOKEN;
    } else *h = a->Root || wcsstr(a->Name->Buffer, L"Parameters") ? KEY_TOKEN : SERVICE_TOKEN;
    return STATUS_SUCCESS;
}
NTSTATUS ZwQueryValueKey(HANDLE h, UNICODE_STRING *n, int cls, void *buffer, ULONG cap, ULONG *used)
{
    KEY_VALUE_PARTIAL_INFORMATION *info = buffer;
    const WCHAR *value = NULL;
    if (h == DIAG_TOKEN) {
        if (!wcscmp(n->Buffer, L"Overwritten")) {
            info->Type = REG_DWORD;
            info->DataLength = sizeof(ULONG);
            RtlCopyMemory(info->Data, &storedOverwritten, sizeof(ULONG));
        } else {
            unsigned slot = n->Buffer[7] - L'0';

            CHECK(slot < RDCH_RF_SLOTS && !wcsncmp(n->Buffer, L"Refusal", 7));
            if (!(stored.present & (1U << slot))) return STATUS_OBJECT_NAME_NOT_FOUND;
            info->Type = REG_BINARY;
            info->DataLength = extendedRefusal ? RDCH_RF_LIMIT : RDCH_RF_SIZE;
            if (FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + info->DataLength > cap)
                return STATUS_BUFFER_TOO_SMALL;
            RtlCopyMemory(info->Data, stored.record[slot], RDCH_RF_SIZE);
            if (extendedRefusal) {
                RtlZeroMemory(info->Data + RDCH_RF_SIZE, RDCH_RF_LIMIT - RDCH_RF_SIZE);
                rdch_put32(info->Data + RDCH_RF_BYTES, RDCH_RF_LIMIT);
            }
        }
        *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + info->DataLength;
        CHECK(*used <= cap);
        return STATUS_SUCCESS;
    }
    if (h == BIND_TOKEN || h == (HANDLE)8) {
        /* Loading a fit takes time. */
        if (GetCurrentThreadId() == readerId) now += loadTakes;
        if (wcscmp(n->Buffer, L"TouchCalData")) return STATUS_OBJECT_NAME_NOT_FOUND;
        info->Type = REG_BINARY;
        info->DataLength = RDCH_SEAL_BYTES;
        *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + info->DataLength;
        CHECK(*used <= cap);
        RtlCopyMemory(info->Data, fits[(char *)h - (char *)BIND_TOKEN].data, RDCH_SEAL_BYTES);
        return STATUS_SUCCESS;
    }
    CHECK(h == KEY_TOKEN);
    if (!wcscmp(n->Buffer, L"SerialTouch")) value = setting;
    if (!wcscmp(n->Buffer, L"SerialDevice") && override) value = L"\\Device\\Serial7";
    if (!value) return STATUS_OBJECT_NAME_NOT_FOUND;
    info->Type = REG_SZ;
    info->DataLength = (ULONG)((wcslen(value) + 1) * sizeof(WCHAR));
    *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + info->DataLength;
    CHECK(*used <= cap);
    RtlCopyMemory(info->Data, value, info->DataLength);
    return STATUS_SUCCESS;
}
NTSTATUS NtInputCreate(PDRIVER_OBJECT d) { d->DeviceObject = (PDEVICE_OBJECT)4; return STATUS_SUCCESS; }
NTSTATUS NtInputIoctl(PDEVICE_OBJECT d, PIRP i) { return STATUS_SUCCESS; }
void NtInputRegisterOps(const NT_INPUT_OPS *ops) { CHECK(ops->Wheel()); }
void NtInputService(void)
{
    serviceCalls++;
    if (exitRace && !PortOpen) {
        CHECK(SetEvent(blocked));
        CHECK(WaitForSingleObject(released, 5000) == WAIT_OBJECT_0);
    }
}
void NtSerialDeletePorts(void)
{
    if (thread) CHECK(joined == 1 && closed == (!openFail));
    deleted++;
}
NTSTATUS IoRegisterShutdownNotification(PDEVICE_OBJECT d) { return STATUS_SUCCESS; }
void IoUnregisterShutdownNotification(PDEVICE_OBJECT d) { unregistered++; }
void KeInitializeSpinLock(KSPIN_LOCK *lock) { *lock = 0; }
void KeAcquireSpinLock(KSPIN_LOCK *lock, KIRQL *old) { *old = 0; }
void KeReleaseSpinLock(KSPIN_LOCK *lock, KIRQL old) {}
void *ExAllocatePool(int pool, ULONG size) { return malloc(size); }
ULONG KeQueryTimeIncrement(void) { return 100000; }
void WRITE_PORT_UCHAR(PUCHAR port, UCHAR value) { rawWrites++; }
UCHAR READ_PORT_UCHAR(PUCHAR port) { rawReads++; return 0x20; }
NTSTATUS RtlQueryRegistryValues(ULONG relative, const WCHAR *path,
                                PRTL_QUERY_REGISTRY_TABLE table, PVOID ctx, PVOID env)
{
    CHECK(table[0].Flags == RTL_QUERY_REGISTRY_DIRECT && !table[1].Name);
    if (!wcscmp(table[0].Name, L"DebugPort")) *(ULONG *)table[0].EntryContext = 0x3f8;
    else *(ULONG *)table[0].EntryContext = *(ULONG *)table[0].DefaultData;
    return STATUS_SUCCESS;
}
void NtKernelInit(PDRIVER_OBJECT d) {}
void RdcSetLoad(PUNICODE_STRING path, const WCHAR *service) {}
ULONG RdcLevelRead(void) { return levelRead; }
void RdcSetLevel(ULONG level) { UsbDebugLevel = level * 2; }
void RdcCtlInstall(PDRIVER_OBJECT d) { CHECK(!controlInstalled++); }
void RdcCtlRemove(void) { CHECK(controlInstalled == 1); controlInstalled = 0; }
void DbgPrint(const char *format, const char *line)
{
    CHECK(!strcmp(format, "%s") && !strchr(line, '\xa5'));
    CHECK(strlen(line) < sizeof(debuggerLine));
    strcpy(debuggerLine, line);
    debugCopies++;
}

NTSTATUS RtlCreateRegistryKey(ULONG root, WCHAR *path)
{
    CHECK(root == RTL_REGISTRY_SERVICES && !wcscmp(path, L"RDCTSER\\Diagnostics"));
    return STATUS_SUCCESS;
}
NTSTATUS RtlWriteRegistryValue(ULONG root, WCHAR *path, WCHAR *name, ULONG type,
                              void *data, ULONG size)
{
    CHECK(root == RTL_REGISTRY_SERVICES && !wcscmp(path, L"RDCTSER\\Diagnostics"));
    if (!wcscmp(name, L"Overwritten")) {
        CHECK(type == REG_DWORD && size == sizeof(ULONG));
        storedOverwritten = *(ULONG *)data;
    } else {
        unsigned slot = name[7] - L'0';

        CHECK(slot < RDCH_RF_SLOTS && !wcsncmp(name, L"Refusal", 7));
        CHECK(type == REG_BINARY && size == RDCH_RF_SIZE);
        stored.present |= 1U << slot;
        RtlCopyMemory(stored.record[slot], data, size);
        storedWrites++;
    }
    return STATUS_SUCCESS;
}
ULONG OsTimeMs(void) { return now; }
void *OsAlloc(ULONG bytes) { return malloc(bytes); }
void OsFree(void *p) { free(p); }
void OsMouseInput(const USB_MOUSE_EVENT *m)
{
    CHECK(m->Absolute && m->X > 0 && m->Y > 0);
    moves++;
    lastX = m->X;
    if (m->ButtonFlags & 1) downs++;
    if (m->ButtonFlags & 2) ups++;
}
void OsKbdInput(const USB_KEY_EVENT *k, ULONG n)
{
    CHECK(n == 1 && k->MakeCode == 0x1d && k->Flags == (keys ? UKEY_BREAK : UKEY_MAKE));
    keys++;
}

static UCHAR reply[RDCH_LG_SIZE + RDCH_HEAD_SIZE + 8192];

static void CheckPreviousStart(void)
{
    DRIVER_OBJECT driver = {0};
    UNICODE_STRING service;
    ULONG used, i;

    eventCount = storedWrites = 0;
    setting = L"";
    RtlInitUnicodeString(&service, L"RDCTSER");
    CHECK(NT_SUCCESS(DriverEntry(&driver, &service)) && controlInstalled);
    CHECK(RdcSerialIoctl(RDCHCTL_GET_DIAGNOSTICS, reply, 0, sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(used == RDCH_LG_SIZE + RDCH_RF_SIZE &&
          rdch_get32(reply + RDCH_LG_REFUSALS) == 1 &&
          rdch_get32(reply + RDCH_LG_FLAGS) & RDCH_LG_F_ORIGIN &&
          !(rdch_get32(reply + RDCH_LG_FLAGS) >> RDCH_LG_ORIGIN_SHIFT));
    CHECK(rdch_get32(reply + RDCH_LG_SIZE + RDCH_RF_REASON) == 55 && !storedWrites);
    driver.DriverUnload(&driver);
    CHECK(NtRegistryPath.Buffer == NULL);
    for (i = 0; i < (ULONG)eventCount; i++) CloseHandle(events[i]);
}

static void CheckRefusal(ULONG reason, NTSTATUS status)
{
    struct rdch_refusal record;
    ULONG used;

    CHECK(RdcSerialIoctl(RDCHCTL_GET_DIAGNOSTICS, reply, 0, sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(rdch_get32(reply + RDCH_LG_REFUSALS) == 1);
    CHECK(rdch_refusal_read(&record, reply + RDCH_LG_SIZE, used - RDCH_LG_SIZE) == RDCH_READ_OK);
    CHECK(record.reason == reason && record.status == (ULONG)status && !record.wait_limit_ms);
    CHECK(record.id.driver == RDCH_DRV_TSER && record.id.function == RDCH_FN_SERIAL_TOUCH);
    CHECK(rdch_get32(stored.record[0] + RDCH_RF_REASON) == reason);
    if (reason) {
        CHECK(storedWrites > 0);
        CHECK(record.detail == 12 && record.step == RDCH_STEP_IDENTIFY);
        CHECK(!record.flags);
        CHECK(!strcmp(record.text, "serial touch port could not be opened, configured or read"));
    } else CHECK(record.step == RDCH_STEP_CLEARED);
}

static void CheckIdle(void)
{
    struct rdch_st_row row;
    ULONG used;

    CHECK(now == silent * 50 && reads == (int)silent && !moves && !downs);
    CHECK(!storedWrites && !stored.present);
    CHECK(RdcSerialIoctl(RDCHCTL_GET_DIAGNOSTICS, reply, 0, sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(rdch_get32(reply + RDCH_LG_REFUSALS) == 0);
    CHECK(NtStatusRows(&row, 1) == 1 && row.state == RDCH_ST_S_PRESENT);
    CHECK(row.reason == (RDCH_ST_R_ACTIVITY_UNAVAILABLE | RDCH_ST_R_SERIAL_STREAM_UNVERIFIED));
    CHECK(RdcSerialIoctl(RDCHCTL_LIST_DEVICES, reply, 0, sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(used == RDCH_EV_SIZE && rdch_get32(reply + RDCH_EV_STATE) == RDCH_STATE_STOPPED);
    CHECK(rdch_get32(reply + RDCH_EV_REASON) == 0);
}

static void CheckControls(void)
{
    struct rdctctl_header header = { sizeof(header), RDCTCTL_VERSION, 0, 0 };
    struct tw_cmd cmd = {0};
    struct tw_info info;
    struct tw_touch contact;
    struct rdch_st_row row;
    struct rdch_st_state state;
    ULONG used, i, count;
    int copies = debugCopies;

    CHECK(RdcSerialIoctl(RDCHCTL_LIST_DEVICES, reply, 0, sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(used == RDCH_EV_SIZE && rdch_get32(reply + RDCH_EV_STATE) == RDCH_STATE_SERVED);
    CHECK(rdch_get32(reply + RDCH_EV_FUNCTION) == RDCH_FN_SERIAL_TOUCH);
    rdch_st_init(&state, 0);
    count = NtStatusRows(&row, 1);
    CHECK(count == 1 && rdch_st_update(&state, &row, count) == 0);
    RtlCopyMemory(reply, &header, sizeof(header));
    CHECK(RdcSerialIoctl(RDCHCTL_TOUCH_810, reply, sizeof(header), sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(used == sizeof(header) + sizeof(info));
    RtlCopyMemory(&info, reply + sizeof(header), sizeof(info));
    CHECK(info.ndev == 1 && info.maxc == 1 && info.pid == TW_SER_ELO && (info.flags & TWI_SERIAL));
    CHECK(RdcSerialIoctl(RDCHCTL_TOUCH_812, reply, sizeof(header), sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(used == sizeof(header) + sizeof(contact));
    RtlCopyMemory(&contact, reply + sizeof(header), sizeof(contact));
    CHECK(contact.n == 1 && (contact.flags & TWI_SERIAL));
    cmd.magic = TW_MAGIC;
    cmd.op = TWC_GETCFG;
    RtlCopyMemory(reply + sizeof(header), &cmd, sizeof(cmd));
    CHECK(RdcSerialIoctl(RDCHCTL_TOUCH_811, reply, sizeof(header) + sizeof(cmd),
                         sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(used == sizeof(header) + sizeof(cmd));
    cmd.op = TWC_RELOAD;
    RtlCopyMemory(reply + sizeof(header), &cmd, sizeof(cmd));
    CHECK(RdcSerialIoctl(RDCHCTL_TOUCH_811, reply, sizeof(header) + sizeof(cmd),
                         sizeof(reply), &used) == STATUS_SUCCESS && used == sizeof(header));
    CHECK(RdcSerialIoctl(RDCHCTL_GET_LOG, reply, 0, RDCH_LG_SIZE - 1, &used) == STATUS_BUFFER_TOO_SMALL);
    CHECK(RdcSerialIoctl(RDCHCTL_GET_LOG, reply, 0, RDCH_LG_SIZE, &used) == STATUS_SUCCESS);
    CHECK(used == RDCH_LG_SIZE && rdch_get32(reply + RDCH_LG_BYTES) > used);
    rdch_put32(reply, 3);
    CHECK(RdcSerialIoctl(RDCHCTL_SET_LEVEL, reply, 4, 0, &used) == STATUS_INVALID_PARAMETER);
    rdch_put32(reply, 0);
    CHECK(RdcSerialIoctl(RDCHCTL_SET_LEVEL, reply, 4, 0, &used) == STATUS_SUCCESS);
    RdcSerialLock();
    TserLog(1, "off");
    RdcSerialUnlock();
    CHECK(debugCopies == copies && UsbDebugLevel == 0);
    rdch_put32(reply, 2);
    CHECK(RdcSerialIoctl(RDCHCTL_SET_LEVEL, reply, 4, 0, &used) == STATUS_SUCCESS);
    RdcSerialLock();
    for (i = 0; i < 9000; ++i) TserLog(2, "x");
    TserLog(2, "end");
    RdcSerialUnlock();
    CHECK(RdcSerialIoctl(RDCHCTL_GET_LOG, reply, 0, sizeof(reply), &used) == STATUS_SUCCESS);
    CHECK(used == sizeof(reply) && rdch_get32(reply + RDCH_LG_RING_BYTES) == 8192);
    CHECK(rdch_get32(reply + RDCH_LG_HEAD_BYTES) == 2048 &&
          (rdch_get32(reply + RDCH_LG_FLAGS) & RDCH_LG_F_FULL));
    CHECK(rdch_get32(reply + RDCH_LG_DROPPED) > 0 && !memcmp(reply + used - 3, "end", 3));
    CHECK(!memcmp(reply + RDCH_LG_SIZE, "tser: serial touch settings loaded", 34));
}

static DWORD WINAPI RequestUnload(LPVOID Context)
{
    PDRIVER_OBJECT driver = Context;

    driver->DriverUnload(driver);
    return 0;
}

/* Record 0048: another port waits for a restart, the touch settings do not. */
static void CheckReload(void)
{
    static struct rdch_reload r;
    const WCHAR *port = setting;
    int device = override, before = ups;

    rdch_reload_init(&r, 0);
    NtReload(&r);
    CHECK(!r.waiting && ups == before);
    setting = L"COM12 9600 elo";
    rdch_reload_init(&r, 0);
    NtReload(&r);
    CHECK(r.waiting == 1 && !strcmp(r.entry[0].name, "SerialTouch") && r.entry[0].wait == RDCH_RL_WAIT_RESTART);
    setting = port;
    override = !device;
    rdch_reload_init(&r, 0);
    NtReload(&r);
    CHECK(r.waiting == 1 && !strcmp(r.entry[0].name, "SerialDevice") && r.entry[0].wait == RDCH_RL_WAIT_RESTART);
    override = device;
    rdch_reload_init(&r, 0);
    r.changed = 1;
    NtReload(&r);
    /* The finger's button goes up before the new values are taken. */
    CHECK(!r.waiting && ups == before + !silent);
}

static void Case(int busy, int badSetup, int stop)
{
    DRIVER_OBJECT driver = {0};
    UNICODE_STRING service;
    unsigned i;
    RtlInitUnicodeString(&service, L"RDCTSER");
    closerJoined = cancelled = timedJoins = 0;
    opens = controls = reads = closed = deleted = joined = eventCount = 0;
    moves = downs = ups = unregistered = serviceCalls = 0;
    now = storedWrites = 0;
    levelRead = busy ? 0 : 1;
    commQueries = recoveryWaits = 0;
    ShutdownPort = NULL;
    Engine = NULL;
    openFail = busy; setupFail = badSetup; hang = stop;
    setting = silent ? L"COM12 19200 auto" : L"COM12 19200 elo";
    expectedBaud = 19200;
    blocked = CreateEvent(NULL, TRUE, FALSE, NULL);
    released = CreateEvent(NULL, TRUE, FALSE, NULL);
    CHECK(NT_SUCCESS(DriverEntry(&driver, &service)));
    if (hang || exitRace || pendingSetup) CHECK(WaitForSingleObject(blocked, 5000) == WAIT_OBJECT_0);
    else CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    if (busy || badSetup || !NT_SUCCESS(commResult) || (!silent && !hang && !pendingSetup))
        CheckRefusal(55, !NT_SUCCESS(commResult) ? commResult : BUSY);
    if (busy) CHECK(!Ring.bytes && !Head.bytes);
    if (silent && !late) CheckIdle();
    if (hang && !ignoreCleanup && (!silent || late)) {
        CheckRefusal(0, STATUS_SUCCESS);
        CHECK(storedWrites == 1);
        CheckControls();
        CheckReload();
    }
    if ((hang && ignoreCleanup != 2) || exitRace || pendingSetup) {
        struct { IO_STATUS_BLOCK IoStatus; IO_STACK_LOCATION Stack; } shutdown = {0};
        shutdown.Stack.MajorFunction = IRP_MJ_SHUTDOWN;
        if (previousReader) {
            puts("old reader reached shutdown with a pending read");
            fflush(stdout);
        }
        CHECK(Dispatch(driver.DeviceObject, (PIRP)&shutdown) == STATUS_SUCCESS);
        if (ignoreCleanup) {
            CHECK(timedJoins == 1 && closed == 1 && !joined && closerJoined == 1);
            CHECK(!deleted && !unregistered && Engine && NtRegistryPath.Buffer && pendingIo);
            CHECK(!strcmp(debuggerLine, "tser: serial shutdown join timed out\n"));
            goto unload;
        }
        CHECK(closed == 1 && joined == 1 && closerJoined == 1 && deleted == 0);
        CHECK(cancelled == (hang || pendingSetup) && !pendingIo);
        if (hang || pendingSetup) {
            DWORD status;

            CHECK(GetExitCodeThread(thread, &status) && status == STATUS_SUCCESS);
        }
        if (pendingSetup) CHECK(!storedWrites);
        if (hang && !late) CHECK(ups == (silent ? 0 : 1));
    }
unload:
    if (ignoreCleanup) {
        void *engine = Engine;
        void *path = NtRegistryPath.Buffer;
        HANDLE unloadThread;

        unloadWaiting = CreateEvent(NULL, TRUE, FALSE, NULL);
        CHECK(unloadWaiting);
        unloadThread = CreateThread(NULL, 0, RequestUnload, &driver, 0, NULL);
        CHECK(unloadThread && WaitForSingleObject(unloadWaiting, 5000) == WAIT_OBJECT_0);
        CHECK(WaitForSingleObject(unloadThread, 0) == WAIT_TIMEOUT);
        CHECK(timedJoins == (ignoreCleanup == 1 ? 2 : 1));
        CHECK(!deleted && !unregistered && !joined && Engine == engine &&
              NtRegistryPath.Buffer == path && pendingIo);
        CHECK(!strcmp(debuggerLine, "tser: serial unload waiting for rundown\n"));
        pendingIo->Status = STATUS_CANCELLED;
        pendingIo = NULL;
        CHECK(SetEvent(pendingEvent));
        CHECK(WaitForSingleObject(unloadThread, 5000) == WAIT_OBJECT_0);
        CloseHandle(unloadThread);
        CloseHandle(unloadWaiting);
    } else {
        driver.DriverUnload(&driver);
    }
    CHECK(NtRegistryPath.Buffer == NULL);
    CHECK(opens == (missing ? 2 : 1) && deleted == 1 && joined == 1 && unregistered == 1);
    CHECK(closed == !busy &&
          controls == (busy ? 0 : badSetup ? badSetup : pendingSetup ? pendingSetup : 5));
    if (busy || badSetup || pendingSetup) CHECK(!reads && !moves);
    else if (!silent && !fragment) {
        CHECK(commQueries == (repeatedErrors ? 4 : (lineError != 0)));
        CHECK(recoveryWaits == (repeatedErrors ? 2 : 0));
        if (!NT_SUCCESS(commResult)) CHECK(reads == 1 && !moves);
        else CHECK(reads == (hang ? 4 : 5) + commQueries && moves >= 3 &&
                   downs == 1 && ups == 1 && serviceCalls >= (hang ? 4 : 5));
    }
    for (i = 0; i < (unsigned)eventCount; i++) CloseHandle(events[i]);
    CloseHandle(blocked);
    CloseHandle(released);
    CloseHandle(thread);
    CloseHandle(closer);
    thread = closer = NULL;
    readerId = closerId = 0;
}

static void CheckDebugPort(void)
{
    static const char marker[] = "tser: touch control marker\n";
    UNICODE_STRING path;
    char line[sizeof(marker)];
    int before = debugCopies, initWrites;

    RtlInitUnicodeString(&path, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCTSER");
    NtOsInit(&path, L"RDCTSER");
    initWrites = rawWrites;
    rdch_log_init(&Head, 1);
    rdch_ring_init(&Ring);
    TserLog(1, marker);
    if (rawWrites || rawReads)
        printf("UART writes during init %d, while logging %d; debugger lines %d\n",
               initWrites, rawWrites - initWrites, debugCopies - before);
    CHECK(rawWrites == 0 && rawReads == 0);
    CHECK(debugCopies == before + 1 && !strcmp(debuggerLine, marker));
    CHECK(OsLogRead(line, sizeof(marker) - 1) == sizeof(marker) - 1 &&
          !memcmp(line, marker, sizeof(marker) - 1));
    CHECK(rdch_ring_copy(&Ring, line, sizeof(marker) - 1) == sizeof(marker) - 1 &&
          !memcmp(line, marker, sizeof(marker) - 1));
    OsFree(NtRegistryPath.Buffer);
    RtlZeroMemory(&NtRegistryPath, sizeof(NtRegistryPath));
    CloseHandle(events[--eventCount]);
}

/* ---- calibration (record 0013, sections 5.4 and 7.4) ---- */

static DRIVER_OBJECT calDriver;
static UCHAR cal[512];
static rdch_u32 checkId;

static void Feed(const void *bytes, int size, NTSTATUS status, ULONG wait)
{
    now += wait;
    if (size) memcpy(scriptBytes, bytes, size);
    scriptSize = size;
    scriptStatus = status;
    CHECK(SetEvent(scriptGo));
    if (status != BUSY) CHECK(WaitForSingleObject(scriptIdle, 5000) == WAIT_OBJECT_0);
}

static void Elo(int down)
{
    UCHAR b[10];

    Packet(b, down, 8);
    Feed(b, sizeof(b), STATUS_SUCCESS, 10);
}

static void Mtouch(int down)
{
    UCHAR b[5];

    b[0] = down ? 0xc0 : 0x80;
    b[1] = 0; b[2] = 0x40; b[3] = 0; b[4] = 0x40;
    Feed(b, sizeof(b), STATUS_SUCCESS, 10);
}

/* Bytes no protocol takes as a packet. */
static void Noise(unsigned count)
{
    static const UCHAR junk[] = { 0x22, 0x13, 0x7f, 0x05, 0x31, 0x6a, 0x09, 0x44 };

    while (count) {
        unsigned n = count < sizeof(junk) ? count : sizeof(junk);

        Feed(junk, n, STATUS_SUCCESS, 10);
        count -= n;
    }
}

/* A touch that lasts, its lift. */
static void Tap(void)
{
    Elo(1); Elo(1); Elo(0);
    /* A click's release can follow later. */
    Feed(NULL, 0, STATUS_TIMEOUT, 600);
    Feed(NULL, 0, STATUS_TIMEOUT, 600);
}

static char files[2], *file = &files[0];
static ULONG room = sizeof(cal);

static void Feed(const void *bytes, int size, NTSTATUS status, ULONG wait);

static unsigned Call(ULONG code, unsigned flags, rdch_u32 token, const void *extra,
                     unsigned size)
{
    IRP irp = {0};
    IO_STACK_LOCATION stack = {0};

    memset(cal, 0, sizeof(cal));
    rdch_put16(cal, 1);
    rdch_put16(cal + 2, (rdch_u16)size);
    rdch_put32(cal + 4, 1);
    rdch_put32(cal + 8, 1);
    rdch_put16(cal + 12, RDCH_ST_KIND_SCREEN);
    rdch_put16(cal + 14, (rdch_u16)flags);
    rdch_put32(cal + 16, token);
    if (size) memcpy(cal + 24, extra, size);
    irp.AssociatedIrp.SystemBuffer = cal;
    stack.Parameters.DeviceIoControl.IoControlCode = code;
    stack.Parameters.DeviceIoControl.InputBufferLength = 24 + size;
    stack.Parameters.DeviceIoControl.OutputBufferLength = room;
    stack.FileObject = file;
    CHECK(NtCalIoctl(&irp, &stack) == STATUS_SUCCESS);
    /* The read outstanding across a release runs out before the next touch. */
    if (scripted && GetCurrentThreadId() != readerId && !rdch_get16(cal + 20) &&
        (code == RDCHCTL_CAL_BEGIN || code == RDCHCTL_CAL_END ||
         (code == RDCHCTL_CAL_STREAM && flags == 1) ||
         code == RDCHCTL_CAL_SAVE || code == RDCHCTL_CAL_APPLY) &&
        WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) {
        UCHAR reply_bytes[sizeof(cal)];

        memcpy(reply_bytes, cal, sizeof(cal));
        Feed(NULL, 0, STATUS_TIMEOUT, 10);
        memcpy(cal, reply_bytes, sizeof(cal));
    }
    return rdch_get16(cal + 20);
}

static unsigned Stream(unsigned command, rdch_u32 revision)
{
    UCHAR expected[4];

    rdch_put32(expected, revision);
    return Call(RDCHCTL_CAL_STREAM, command, command == 1 ? 0 : checkId, expected,
                command == 1 ? 4 : 0);
}

static unsigned CheckState(void)
{
    CHECK(Stream(2, 0) == RDCH_CAP_OK);
    return rdch_get32(cal + 24);
}

static void Binding_is(const char *binding)
{
    unsigned result = Call(RDCHCTL_CAL_IDENTITY, 0, 0, NULL, 0);

    if (!binding) {
        CHECK(result == RDCH_CAP_REFUSED);
        return;
    }
    CHECK(result == RDCH_CAP_OK && rdch_get16(cal + 24) == strlen(binding));
    CHECK(rdch_get16(cal + 26) == 3 && !memcmp(cal + 32, binding, strlen(binding)));
}

static struct rdch_st_row Row(void)
{
    struct rdch_st_row row;

    CHECK(NtStatusRows(&row, 1) == 1);
    return row;
}

static void CalOpen(const WCHAR *text)
{
    UNICODE_STRING service;

    memset(&calDriver, 0, sizeof(calDriver));
    RtlInitUnicodeString(&service, L"RDCTSER");
    closerJoined = cancelled = timedJoins = opens = controls = reads = closed = 0;
    deleted = joined = eventCount = moves = downs = ups = unregistered = 0;
    now = 1000;
    silent = hang = late = fragment = openFail = setupFail = 0;
    levelRead = 1;
    ShutdownPort = NULL;
    Engine = NULL;
    setting = text;
    expectedBaud = 19200;
    scripted = 1;
    scriptGo = CreateEvent(NULL, FALSE, FALSE, NULL);
    scriptIdle = CreateEvent(NULL, FALSE, FALSE, NULL);
    blocked = released = NULL;
    CHECK(NT_SUCCESS(DriverEntry(&calDriver, &service)));
    CHECK(WaitForSingleObject(scriptIdle, 5000) == WAIT_OBJECT_0);
}

static void CalClose(void)
{
    unsigned i;

    Feed(NULL, 0, BUSY, 0);
    CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    calDriver.DriverUnload(&calDriver);
    for (i = 0; i < (unsigned)eventCount; i++) CloseHandle(events[i]);
    CloseHandle(scriptGo);
    CloseHandle(scriptIdle);
    CloseHandle(thread);
    CloseHandle(closer);
    thread = closer = NULL;
    readerId = closerId = 0;
    scripted = 0;
}

static void Record_for(UCHAR *bytes, unsigned points, ULONG revision, ULONG baud)
{
    struct rdch_cal_record record;

    memset(&record, 0, sizeof(record));
    if (points) {
        record.mode = 2;
        record.points = (rdch_u16)points;
        record.q[0] = record.q[4] = 8192;
        record.rotation = 0xffff;
    }
    record.protocol = TW_SER_ELO;
    record.verified = baud;
    record.revision = revision;
    CHECK(rdch_cal_encode(bytes, RDCH_CAL_BYTES, &record));
}

/* Live data (record 0047), with a verified fit and the finger up. */
static struct rdch_live_row LiveRow(void)
{
    struct rdch_live_row live;
    struct rdch_st_row row = Row();

    CHECK(NtLiveRows(&live, 0) == 0);
    CHECK(NtLiveRows(&live, 1) == 1);
    CHECK(live.id == row.id && live.generation == row.generation && live.kind == row.kind);
    return live;
}

static void CheckLive(void)
{
    struct rdch_live_row live;
    int movesNow = moves, downsNow = downs, upsNow = ups;

    CHECK(!rdch_live.on);
    Tap();
    live = LiveRow();
    CHECK(!live.touches && !live.events && !live.contacts && !(live.flags & RDCH_LV_S_DATA));
    rdch_live_ask(&rdch_live, now, 1);
    Elo(1); Elo(1);
    live = LiveRow();
    CHECK((live.flags & RDCH_LV_S_ENABLED) && live.touches == 1 && !live.lifts && live.contacts == 1 &&
          (live.c[0].flags & RDCH_LV_C_TOUCH) && live.c[0].x == 32775 && live.c[0].screen_x == 32775);
    Elo(0);
    live = LiveRow();
    CHECK(live.touches == 1 && live.lifts == 1 && !live.contacts);
    rdch_live_ask(&rdch_live, now, 1);
    Tap();
    live = LiveRow();
    CHECK(live.touches == 2 && live.presses[0]);
    rdch_live.on = 0;
    moves = movesNow, downs = downsNow, ups = upsNow;
}

static rdch_u32 lateToken;
static void LateStart(void);
static void LateBegin(void)
{
    CHECK(Call(RDCHCTL_CAL_BEGIN, 1, 0, NULL, 0) == RDCH_CAP_OK);
    lateToken = rdch_get32(cal + 16);
}

/* auto with nothing stored: detection, the check, both saves, capture, a
 * line error, another controller and the first one back. */
static void CheckAuto(void)
{
    struct rdch_st_row row;
    UCHAR record[RDCH_CAL_BYTES];
    rdch_u32 lease, write;
    int before;

    fitCount = 0;
    CalOpen(L"COM12 19200 auto");
    row = Row();
    CHECK(row.fit_required && !row.cal_valid && !(row.state & RDCH_ST_S_ENABLED));
    CHECK((row.caps & (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_CAPTURE_READY)) ==
          (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_CAPTURE_READY));
    CHECK(row.reason & RDCH_ST_R_SERIAL_STREAM_UNVERIFIED);
    Binding_is(NULL);
    CHECK(Stream(1, 0) == RDCH_CAP_OK);
    checkId = rdch_get32(cal + 16);
    CHECK(checkId && rdch_get32(cal + 24) == RDCH_STREAM_MS && CheckState() == RDCH_STREAM_RUNNING);
    CHECK(Row().state & RDCH_ST_S_CALIBRATING);
    Noise(64);
    Binding_is(NULL);
    CHECK(!moves);
    Elo(1); Elo(1); Elo(1);
    Binding_is("SER_COM12_ELO");
    Elo(1); Elo(1);
    CHECK(CheckState() == RDCH_STREAM_RUNNING);
    Elo(1);
    CHECK(CheckState() == RDCH_STREAM_VERIFIED);
    Elo(0);
    CHECK(!moves);

    Record_for(record, 0, 1, 19200);
    CHECK(Call(RDCHCTL_CAL_SAVE, RDCH_CAP_VERIFY, checkId, record, sizeof(record)) == RDCH_CAP_OK);
    write = rdch_get32(cal + 24);
    StoreFit("SER_COM12_ELO", TW_SER_ELO, 19200, 0, 1);
    CHECK(Call(RDCHCTL_CAL_APPLY, 0, write, NULL, 0) == RDCH_CAP_OK);
    row = Row();
    CHECK(!(row.reason & RDCH_ST_R_SERIAL_STREAM_UNVERIFIED) && !row.cal_valid);
    CHECK(row.caps & RDCH_ST_CAP_CAPTURE_READY);
    CHECK(Stream(1, 1) == RDCH_CAP_REFUSED);

    CHECK(Call(RDCHCTL_CAL_BEGIN, 1, 0, NULL, 0) == RDCH_CAP_OK);
    lease = rdch_get32(cal + 16);
    {
        struct rdctctl_header header = { sizeof(header), RDCTCTL_VERSION, 0, 0 };
        ULONG used;

        RtlCopyMemory(reply, &header, sizeof(header));
        CHECK(RdcSerialIoctl(RDCHCTL_TOUCH_812, reply, sizeof(header), sizeof(reply), &used) ==
              STATUS_DEVICE_BUSY);
    }
    Elo(0); Elo(1); Elo(0);
    CHECK(Call(RDCHCTL_CAL_READ, 0, lease, NULL, 0) == RDCH_CAP_OK);
    CHECK(rdch_get16(cal + 24) == 3 && !moves && !downs);
    /* A line error breaks the sample run and keeps the controller. */
    Feed(NULL, 0, STATUS_PARITY_ERROR, 10);
    CHECK(Call(RDCHCTL_CAL_READ, 0, lease, NULL, 0) == RDCH_CAP_OK);
    CHECK(rdch_get16(cal + 24) == 1 &&
          (rdch_get16(cal + 32 + 8) & RDCH_CAP_DISCONTINUITY));
    Binding_is("SER_COM12_ELO");
    /* Noise during a capture does not end it. */
    Noise(80);
    CHECK(Call(RDCHCTL_CAL_READ, 0, lease, NULL, 0) == RDCH_CAP_OK);
    Binding_is("SER_COM12_ELO");
    Record_for(record, 4, 2, 19200);
    CHECK(Call(RDCHCTL_CAL_SAVE, RDCH_CAP_SAVE_FIT, lease, record, sizeof(record)) == RDCH_CAP_OK);
    write = rdch_get32(cal + 24);
    CHECK(!moves);
    /* With the write token held a run of errors is kept, not forgotten. */
    Noise(96);
    Binding_is("SER_COM12_ELO");
    StoreFit("SER_COM12_ELO", TW_SER_ELO, 19200, 4, 2);
    CHECK(Call(RDCHCTL_CAL_APPLY, 0, write, NULL, 0) == RDCH_CAP_OK);
    CHECK(Row().cal_valid);
    /* The run of errors that the write token held off counts on. */
    Noise(1);
    Binding_is(NULL);
    Elo(1); Elo(1); Elo(1); Elo(0);
    Binding_is("SER_COM12_ELO");
    CHECK(Row().cal_valid && !moves);
    Tap();
    CHECK(moves && downs == 1 && ups == 1);
    CheckLive();
    rdch_live_ask(&rdch_live, now, 1);
    CHECK(Call(RDCHCTL_CAL_BEGIN, 1, 0, NULL, 0) == RDCH_CAP_OK);
    {
        struct rdch_live_row live = LiveRow();

        CHECK((live.flags & RDCH_LV_S_BUSY) && !live.touches && !live.contacts);
    }
    CHECK(Call(RDCHCTL_CAL_END, 0, rdch_get32(cal + 16), NULL, 0) == RDCH_CAP_OK);
    rdch_live.on = 0;

    /* A packet half received when a capture begins is no sample of it. */
    {
        UCHAR b[10];
        rdch_u32 token;

        Packet(b, 1, 8);
        Feed(b, 4, STATUS_SUCCESS, 10);
        purged = 0;
        purgeFails = 1;
        CHECK(Call(RDCHCTL_CAL_BEGIN, 1, 0, NULL, 0) == RDCH_CAP_OK);
        token = rdch_get32(cal + 16);
        Feed(b + 4, 6, STATUS_SUCCESS, 10);
        /* The port's queue went with the release, on the second try. */
        CHECK(purged == 2);
        /* A port that cannot purge is not asked for ever. */
        purged = 0;
        purgeFails = 10;
        CHECK(Call(RDCHCTL_CAL_END, 0, token, NULL, 0) == RDCH_CAP_OK);
        for (before = 0; before < 6; ++before) Feed(NULL, 0, STATUS_TIMEOUT, 10);
        CHECK(purged == 3);
        purgeFails = 0;
        CHECK(Call(RDCHCTL_CAL_BEGIN, 1, 0, NULL, 0) == RDCH_CAP_OK);
        token = rdch_get32(cal + 16);
        CHECK(Call(RDCHCTL_CAL_READ, 0, token, NULL, 0) == RDCH_CAP_OK);
        {
            unsigned n = rdch_get16(cal + 24);

            while (n--) CHECK(!(rdch_get16(cal + 32 + 12 * n + 8) & RDCH_CAP_DOWN));
        }
        Elo(0);
        /* Nor is a packet the reader took before the capture and had not
         * yet parsed. */
        CHECK(Call(RDCHCTL_CAL_END, 0, token, NULL, 0) == RDCH_CAP_OK);
        beforeGate = LateBegin;
        Elo(0);
        CHECK(!beforeGate);
        CHECK(Call(RDCHCTL_CAL_READ, 0, lateToken, NULL, 0) == RDCH_CAP_OK);
        CHECK(rdch_get16(cal + 24) == 0);
        CHECK(Call(RDCHCTL_CAL_END, 0, lateToken, NULL, 0) == RDCH_CAP_OK);
        Elo(0);
        CHECK(Call(RDCHCTL_CAL_BEGIN, 1, 0, NULL, 0) == RDCH_CAP_OK);
        token = rdch_get32(cal + 16);
        /* A capture ends under a finger whose lift is then lost: the silent
         * frame is no lift, so the next touch is held to its own. */
        Elo(1);
        CHECK(Call(RDCHCTL_CAL_END, 0, token, NULL, 0) == RDCH_CAP_OK);
        before = moves;
        Feed(NULL, 0, STATUS_TIMEOUT, 300);
        Feed(NULL, 0, STATUS_TIMEOUT, 300);
        Tap();
        CHECK(moves == before);
        Tap();
        CHECK(moves > before && downs == 2 && ups == 2);
    }

    /* Another controller on the port: the ELO fit is not applied to it. */
    before = moves;
    Noise(47);
    Binding_is("SER_COM12_ELO");
    Noise(1);
    Binding_is(NULL);
    CHECK(!Row().cal_valid);
    Mtouch(1); Mtouch(1); Mtouch(1);
    Binding_is("SER_COM12_MTOUCH");
    Mtouch(0); Mtouch(1); Mtouch(1); Mtouch(0);
    CHECK(moves == before && !Row().cal_valid);
    /* The first one again: its packets are errors to the other protocol. */
    Noise(48);
    Binding_is(NULL);
    Elo(1); Elo(1); Elo(1);
    Binding_is("SER_COM12_ELO");
    CHECK(Row().cal_valid);
    Elo(1); Elo(0);
    CHECK(moves == before);
    Tap();
    CHECK(moves > before && downs == 3 && ups == 3);
    CalClose();
    puts("auto: detect, check, save, capture, line error, controller change passed");
}

/* A stored fit is looked up when detection succeeds and used from the next
 * touch; a fit of another protocol never is. */
static void CheckAutoStored(void)
{
    fitCount = 0;
    fitSlope = 4096;
    StoreFit("SER_COM12_ELO", TW_SER_ELO, 19200, 4, 7);
    /* Two controllers with a stored fit: neither is preferred. */
    StoreFit("SER_COM12_MTOUCH", TW_SER_MTOUCH, 19200, 4, 7);
    fitSlope = 8192;
    CalOpen(L"COM12 19200 auto");
    Binding_is(NULL);
    CHECK(Stream(1, 0) == RDCH_CAP_OK);
    checkId = rdch_get32(cal + 16);
    {
        unsigned i;

        for (i = 0; i < 45; ++i) Feed(NULL, 0, STATUS_TIMEOUT, 50);
    }
    CHECK(CheckState() == RDCH_STREAM_NO_FRAMES);
    /* The lift is among the detection packets, so no frame shows it. */
    Elo(1); Elo(1); Elo(0);
    CHECK(Stream(2, 0) == RDCH_CAP_STALE);
    CHECK(!moves);
    /* Silence ends the hold. */
    Feed(NULL, 0, STATUS_TIMEOUT, 300);
    Feed(NULL, 0, STATUS_TIMEOUT, 300);
    CHECK(!moves);
    Tap();
    CHECK(moves && downs == 1 && ups == 1);
    /* Half the width: the fit is in the engine, not only on record. */
    CHECK(lastX > 15000 && lastX < 18000);
    CalClose();

    /* One stored fit: its controller's first two touching packets name it,
     * and that touch already moves the pointer through the fit. */
    fitCount = 0;
    fitSlope = 4096;
    StoreFit("SER_COM12_ELO", TW_SER_ELO, 19200, 4, 7);
    fitSlope = 8192;
    moves = downs = ups = 0;
    CalOpen(L"COM12 19200 auto");
    Binding_is(NULL);
    Elo(1); Elo(1);
    Binding_is("SER_COM12_ELO");
    CHECK(moves && lastX > 15000 && lastX < 18000);
    Elo(0);
    /* A click's release can follow later. */
    Feed(NULL, 0, STATUS_TIMEOUT, 600);
    Feed(NULL, 0, STATUS_TIMEOUT, 600);
    CHECK(downs == 1 && ups == 1);
    CalClose();

    /* Detected on a finger that stays down, the fit's load taking a tick. */
    fitCount = 0;
    StoreFit("SER_COM12_ELO", TW_SER_ELO, 19200, 4, 7);
    StoreFit("SER_COM12_MTOUCH", TW_SER_MTOUCH, 19200, 4, 7);
    CalOpen(L"COM12 19200 auto");
    Elo(1); Elo(1); Elo(1);
    Elo(1); Elo(1);
    CHECK(!moves);
    CalClose();

    /* The same in one read, with a load longer than the hold's silence. */
    fitCount = 0;
    StoreFit("SER_COM12_ELO", TW_SER_ELO, 19200, 4, 7);
    StoreFit("SER_COM12_MTOUCH", TW_SER_MTOUCH, 19200, 4, 7);
    CalOpen(L"COM12 19200 auto");
    {
        UCHAR four[40];
        unsigned i;

        for (i = 0; i < 4; ++i) Packet(four + 10 * i, 1, 8);
        loadTakes = 300;
        Feed(four, sizeof(four), STATUS_SUCCESS, 10);
        loadTakes = 5;
    }
    /* An empty read after it is no silence of 250 ms. */
    Feed(NULL, 0, STATUS_TIMEOUT, 50);
    Elo(1); Elo(1);
    CHECK(!moves);
    CalClose();

    fitCount = 0;
    StoreFit("SER_COM12_MTOUCH", TW_SER_MTOUCH, 19200, 4, 7);
    CalOpen(L"COM12 19200 auto");
    Elo(1); Elo(1); Elo(1); Elo(0);
    Tap();
    CHECK(!moves && !Row().cal_valid);
    CalClose();
    puts("auto: stored fit from the next touch, never one of another protocol");
}

/* A named controller: no binding change, no pointer before a fit, a fit of
 * another baud rate is not valid, and the check without frames. */
static void LateStart(void)
{
    now += 5;
    CHECK(Stream(1, 0) == RDCH_CAP_OK);
    checkId = rdch_get32(cal + 16);
}

static void CheckNamed(void)
{
    struct rdch_st_row row;
    UCHAR record[RDCH_CAL_BYTES];
    unsigned i;

    fitCount = 0;
    StoreFit("SER_COM12_ELO", TW_SER_ELO, 9600, 4, 3);
    CalOpen(L"COM12 19200 elo");
    Binding_is("SER_COM12_ELO");
    row = Row();
    CHECK(row.fit_required && !row.cal_valid && !(row.caps & RDCH_ST_CAP_CAPTURE_READY));
    CHECK(Call(RDCHCTL_CAL_BEGIN, 1, 0, NULL, 0) == RDCH_CAP_REFUSED);
    Tap();
    Noise(200);
    Binding_is("SER_COM12_ELO");
    CHECK(!moves);
    /* Packets read before a check starts are not its evidence. */
    {
        UCHAR three[30];

        Packet(three, 1, 8);
        Packet(three + 10, 1, 8);
        Packet(three + 20, 0, 8);
        beforeGate = LateStart;
        Feed(three, sizeof(three), STATUS_SUCCESS, 10);
        CHECK(!beforeGate && CheckState() == RDCH_STREAM_RUNNING);
        CHECK(Stream(3, 0) == RDCH_CAP_OK);
    }
    Binding_is("SER_COM12_ELO");
    CHECK(Stream(1, rdch_get32(cal + 28)) == RDCH_CAP_OK);
    checkId = rdch_get32(cal + 16);
    for (i = 0; i < 45; ++i) Feed(NULL, 0, STATUS_TIMEOUT, 50);
    CHECK(CheckState() == RDCH_STREAM_NO_FRAMES);
    /* Another handle neither reads the result nor replaces it. */
    file = &files[1];
    CHECK(Stream(2, 0) == RDCH_CAP_STALE);
    CHECK(Stream(1, 3) == RDCH_CAP_BUSY);
    /* Its own handle's close forgets it; another's does not. */
    NtCalCleanup((PFILE_OBJECT)&files[1]);
    CHECK(Stream(1, 3) == RDCH_CAP_BUSY);
    NtCalCleanup((PFILE_OBJECT)&files[0]);
    CHECK(Stream(1, 0) == RDCH_CAP_OK);
    checkId = rdch_get32(cal + 16);
    file = &files[0];
    CHECK(Stream(2, 0) == RDCH_CAP_STALE);
    NtCalCleanup((PFILE_OBJECT)&files[1]);
    CHECK(Stream(1, 0) == RDCH_CAP_OK);
    checkId = rdch_get32(cal + 16);
    for (i = 0; i < 45; ++i) Feed(NULL, 0, STATUS_TIMEOUT, 50);
    CHECK(CheckState() == RDCH_STREAM_NO_FRAMES);
    Record_for(record, 0, 4, 19200);
    CHECK(Call(RDCHCTL_CAL_SAVE, RDCH_CAP_VERIFY, checkId, record, sizeof(record)) == RDCH_CAP_INVALID);
    Record_for(record, 0, 4, 0);
    CHECK(Call(RDCHCTL_CAL_SAVE, RDCH_CAP_VERIFY, checkId, record, sizeof(record)) == RDCH_CAP_OK);
    CalClose();
    CHECK(!moves);
    puts("named controller: fenced without a fit, no detection change, silent check");
}

/* A result found before the port failed is not saved afterwards; a reply
 * buffer too short for the reply is refused. */
static void CheckLostPort(void)
{
    UCHAR record[RDCH_CAL_BYTES];
    unsigned i;

    fitCount = 0;
    CalOpen(L"COM12 19200 elo");
    CHECK(Stream(1, 0) == RDCH_CAP_OK);
    checkId = rdch_get32(cal + 16);
    for (i = 0; i < 45; ++i) Feed(NULL, 0, STATUS_TIMEOUT, 50);
    CHECK(CheckState() == RDCH_STREAM_NO_FRAMES);
    room = 31;
    {
        IRP irp = {0};
        IO_STACK_LOCATION stack = {0};

        rdch_put16(cal + 14, 2);
        rdch_put32(cal + 16, checkId);
        rdch_put16(cal + 2, 0);
        irp.AssociatedIrp.SystemBuffer = cal;
        stack.Parameters.DeviceIoControl.IoControlCode = RDCHCTL_CAL_STREAM;
        stack.Parameters.DeviceIoControl.InputBufferLength = 24;
        stack.Parameters.DeviceIoControl.OutputBufferLength = room;
        stack.FileObject = file;
        CHECK(NtCalIoctl(&irp, &stack) == STATUS_BUFFER_TOO_SMALL);
    }
    room = sizeof(cal);
    Feed(NULL, 0, BUSY, 0);
    CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    Record_for(record, 0, 1, 0);
    CHECK(Call(RDCHCTL_CAL_SAVE, RDCH_CAP_VERIFY, checkId, record, sizeof(record)) ==
          RDCH_CAP_STALE);
    calDriver.DriverUnload(&calDriver);
    for (i = 0; i < (unsigned)eventCount; i++) CloseHandle(events[i]);
    CloseHandle(scriptGo);
    CloseHandle(scriptIdle);
    CloseHandle(thread);
    CloseHandle(closer);
    thread = closer = NULL;
    readerId = closerId = 0;
    scripted = 0;
    puts("lost port: a finished check is forgotten, a short reply refused");
}

/* The port belongs to another driver: the check says so. */
static void CheckBusyPort(const WCHAR *text, ULONG revision)
{
    UNICODE_STRING service;
    unsigned i;

    fitCount = 0;
    /* A verified port with a fit, when a revision is given. */
    if (revision) StoreFit("SER_COM12_ELO", TW_SER_ELO, 19200, 4, revision);
    memset(&calDriver, 0, sizeof(calDriver));
    RtlInitUnicodeString(&service, L"RDCTSER");
    opens = controls = reads = closed = deleted = joined = closerJoined = eventCount = 0;
    openFail = 1;
    ShutdownPort = NULL;
    Engine = NULL;
    setting = text;
    CHECK(NT_SUCCESS(DriverEntry(&calDriver, &service)));
    CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    CHECK(!(Row().caps & RDCH_ST_CAP_CAPTURE_READY));
    if (revision) {
        CHECK(Call(RDCHCTL_CAL_BEGIN, 1, 0, NULL, 0) == RDCH_CAP_REFUSED);
    } else {
        CHECK(Stream(1, 0) == RDCH_CAP_OK);
        checkId = rdch_get32(cal + 16);
        CHECK(CheckState() == RDCH_STREAM_PORT_BUSY);
    }
    calDriver.DriverUnload(&calDriver);
    openFail = 0;
    for (i = 0; i < (unsigned)eventCount; i++) CloseHandle(events[i]);
    CloseHandle(thread);
    CloseHandle(closer);
    thread = closer = NULL;
    readerId = closerId = 0;
    puts("busy port: the stream check ends with port in use");
}

int main(int argc, char **argv)
{
    RDC_SERIAL_PORT port;
    WCHAR valid[] = L"COM12 penmount", bad[] = L"COM0", overflow[] = L"COM9 4294967296";
    struct touchhost_event event = {0};
    if (argc == 2 && !strcmp(argv[1], "previous-reader")) {
        previousReader = 1;
        silent = 1;
        Case(0, 0, 1);
        return 0;
    }
    DefaultFit();
    CheckDebugPort();
    CHECK(ParsePort(valid, &port) && port.Baud == 19200 && port.Protocol == TW_SER_PENMOUNT);
    CHECK(!ParsePort(bad, &port) && !ParsePort(overflow, &port));
    Case(1, 0, 0);
    CheckPreviousStart();
    extendedRefusal = 1;
    CheckPreviousStart();
    extendedRefusal = 0;
    Case(0, 3, 0);
    pendingSetup = 2;
    Case(0, 0, 0);
    pendingSetup = 0;
    override = 1;
    missing = 1;
    Case(0, 0, 0);
    override = missing = 0;
    lineError = STATUS_DEVICE_DATA_ERROR;
    Case(0, 0, 0);
    repeatedErrors = 1;
    Case(0, 0, 0);
    repeatedErrors = 0;
    lineError = STATUS_PARITY_ERROR;
    commResult = STATUS_NO_SUCH_DEVICE;
    Case(0, 0, 0);
    lineError = commResult = 0;
    fragment = 1;
    Case(0, 0, 0);
    fragment = 2;
    lineError = STATUS_PARITY_ERROR;
    Case(0, 0, 0);
    fragment = 3;
    lineError = 0;
    Case(0, 0, 0);
    fragment = 0;
    Case(0, 0, 1);
    exitRace = 1;
    Case(0, 0, 0);
    exitRace = 0;
    override = 1;
    ignoreCleanup = 1;
    Case(0, 0, 1);
    ignoreCleanup = 2;
    Case(0, 0, 1);
    override = ignoreCleanup = 0;
    puts("override ignoring cleanup: bounded shutdown and unload held until reader exit");
    RtlZeroMemory(&stored, sizeof(stored));
    silent = 1201;
    Case(0, 0, 1);
    silent = 0;
    Case(1, 0, 0);
    silent = 1201;
    late = 1;
    Case(0, 0, 1);
    late = 0;
    CheckAuto();
    CheckAutoStored();
    CheckNamed();
    CheckLostPort();
    CheckBusyPort(L"COM12 19200 auto", 0);
    CheckBusyPort(L"COM12 19200 elo", 3);
    event.kind = TOUCHHOST_KEY;
    event.data.key.scan = 0x1d;
    event.data.key.make = 1;
    Emit(NULL, &event);
    event.data.key.make = 0;
    Emit(NULL, &event);
    CHECK(keys == 2);
    puts("close cancelled pending read and setup; racing reader exit closed exactly once");
    puts("nonzero DebugPort left the UART untouched and reached debugger and rings");
    puts("serial open, setup, read recovery, framed touch, timeout, key sink and stop during drag passed");
    puts("consecutive recovered line errors waited and a good read reset the count");
    puts("persistent refusals, idle stream, late recognition, control and ring passed");
    return 0;
}
