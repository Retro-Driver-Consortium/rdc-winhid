/*
 * twntser.c - TOUCHWIN.SYS (NT 3.1 - 4.0): a serial touch screen controller (ELO, MicroTouch,
 * PenMount, eGalax; src/core/twser.c) on one of NT's serial ports (serial.sys).
 *
 * Parameters\Serial (REG_SZ) "COMn [BAUD] [auto|elo|mtouch|penmount|egalax]" (TWCTL serial),
 * optionally Parameters\SerialDevice (REG_SZ) for another device than \Device\Serial<n-1>.
 * A system thread opens the port, sets the speed, 8N1, DTR / RTS and read time-outs (at most
 * 50 ms a read), and turns what comes into frames for a gesture engine of its own; the pointer
 * and Ctrl go out through USBWIN's ports as for the USB touch screens (twnt.c's Emit).
 *
 * The description above is upstream's. See record 0002, section 26.2.
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#include "rdctser.h"
#ifndef RDCTSER_TEST
#include <ntddser.h>

/* The NT 4 DDK header omits this native I/O declaration. */
NTSYSAPI NTSTATUS NTAPI ZwDeviceIoControlFile(
    HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context,
    PIO_STATUS_BLOCK Io, ULONG Code, PVOID Input, ULONG InputLength,
    PVOID Output, ULONG OutputLength);
/* The Zw event calls are absent on NT 3.1. Only the kernel-mode
 * system reader calls these native entries. */
NTSYSAPI NTSTATUS NTAPI NtCreateEvent(PHANDLE Event, ACCESS_MASK Access,
    POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State);
NTSYSAPI NTSTATUS NTAPI NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable,
    PLARGE_INTEGER Timeout);
#endif

#define SERIAL_IDLE_MS 250
/* This many packet errors with no good packet between them end a detected
 * protocol: noise was taken for a controller, or the controller changed. */
#define SERIAL_LOST_ERRORS 48

static KEVENT Quit, Started, FileGate, CloseRequested;
static PKTHREAD Reader, Closer;
static HANDLE SerialFile;
static struct tw_ser Serial;
static const RDC_SERIAL_PORT *Port;
static void *Engine;

static BOOLEAN Stopping(LONG Delay)
{
    LARGE_INTEGER wait;

    wait.QuadPart = -(LONGLONG)Delay * 10000;
    return KeWaitForSingleObject(&Quit, Executive, KernelMode, FALSE, &wait)
           == STATUS_SUCCESS;
}

static void LockSerialFile(void)
{
    KeWaitForSingleObject(&FileGate, Executive, KernelMode, FALSE, NULL);
}

static void UnlockSerialFile(void)
{
    KeSetEvent(&FileGate, IO_NO_INCREMENT, FALSE);
}

/* Called with FileGate held. */
static HANDLE TakeFile(void)
{
    HANDLE file = SerialFile;

    SerialFile = NULL;
    return file;
}

static NTSTATUS CompleteIo(HANDLE Event, PIO_STATUS_BLOCK Io, NTSTATUS Status)
{
    if (Status != STATUS_PENDING) return Status;
    NtWaitForSingleObject(Event, FALSE, NULL);
    return Io->Status;
}

static NTSTATUS SerialControl(HANDLE Event, ULONG Code, PVOID Input, ULONG InputSize,
                              PVOID Output, ULONG OutputSize)
{
    IO_STATUS_BLOCK io;
    NTSTATUS status = STATUS_CANCELLED;

    LockSerialFile();
    if (!Stopping(0))
        status = ZwDeviceIoControlFile(SerialFile, Event, NULL, NULL, &io,
                                      Code, Input, InputSize, Output, OutputSize);
    UnlockSerialFile();
    return CompleteIo(Event, &io, status);
}

static NTSTATUS Configure(HANDLE Event, ULONG Baud)
{
    SERIAL_BAUD_RATE speed;
    SERIAL_LINE_CONTROL line;
    SERIAL_TIMEOUTS timeouts;
    SERIAL_HANDFLOW handflow;
    ULONG purge = SERIAL_PURGE_RXCLEAR | SERIAL_PURGE_TXCLEAR;
    NTSTATUS status;
    unsigned i;
    struct {
        ULONG Code;
        PVOID Data;
        ULONG Size;
    } requests[] = {
        { IOCTL_SERIAL_SET_BAUD_RATE, &speed, sizeof(speed) },
        { IOCTL_SERIAL_SET_LINE_CONTROL, &line, sizeof(line) },
        { IOCTL_SERIAL_SET_TIMEOUTS, &timeouts, sizeof(timeouts) },
        { IOCTL_SERIAL_SET_HANDFLOW, &handflow, sizeof(handflow) },
        { IOCTL_SERIAL_PURGE, &purge, sizeof(purge) }
    };

    speed.BaudRate = Baud;
    line.StopBits = STOP_BIT_1;
    line.Parity = NO_PARITY;
    line.WordLength = 8;
    RtlZeroMemory(&timeouts, sizeof(timeouts));
    timeouts.ReadTotalTimeoutConstant = 50;
    RtlZeroMemory(&handflow, sizeof(handflow));
    handflow.ControlHandShake = SERIAL_DTR_CONTROL;
    handflow.FlowReplace = SERIAL_RTS_CONTROL;
    for (i = 0; i < sizeof(requests) / sizeof(requests[0]); i++) {
        status = SerialControl(Event, requests[i].Code, requests[i].Data, requests[i].Size, NULL, 0);
        if (!NT_SUCCESS(status)) return status;
    }
    return STATUS_SUCCESS;
}

static BOOLEAN IsLineError(NTSTATUS Status)
{
    return Status == STATUS_DEVICE_DATA_ERROR || Status == STATUS_DATA_ERROR ||
           Status == STATUS_PARITY_ERROR || Status == STATUS_DATA_OVERRUN ||
           Status == STATUS_CRC_ERROR;
}

static NTSTATUS RunPort(HANDLE Event)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io;
    LARGE_INTEGER offset = {0};
    HANDLE file;
    NTSTATUS status = STATUS_SUCCESS;
    ULONG last = 0, lastByte = 0, opened, began = OsTimeMs();
    BOOLEAN recognized = FALSE, configured, broken = FALSE;
    unsigned tries, recoveredErrors = 0, badRun = 0;
    ULONG releases;
    unsigned purgeFailed = 0;

    RtlInitUnicodeString(&name, Port->Path);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    for (tries = 0; tries < 30; tries++) {
        if (Stopping(0)) return status;
        status = ZwOpenFile(&file, FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE,
                            &attributes, &io, 0, 0);
        if (NT_SUCCESS(status)) break;
        /* Serial can start later in the boot order. A busy port stays with its owner. */
        if (status != STATUS_OBJECT_NAME_NOT_FOUND &&
            status != STATUS_OBJECT_PATH_NOT_FOUND && status != STATUS_NO_SUCH_DEVICE)
            break;
        if (tries == 29 || Stopping(1000)) break;
    }

    if (!NT_SUCCESS(status)) {
        if (!Stopping(0)) RdcSerialRefused(status, OsTimeMs() - began);
        return status;
    }
    LockSerialFile();
    if (Stopping(0)) {
        UnlockSerialFile();
        ZwClose(file);
        return STATUS_SUCCESS;
    }
    SerialFile = file;
    UnlockSerialFile();

    opened = OsTimeMs();
    status = Configure(Event, Port->Baud);
    if (!NT_SUCCESS(status) && !Stopping(0))
        RdcSerialRefused(status, OsTimeMs() - opened);
    configured = NT_SUCCESS(status) && !Stopping(0);
    if (configured) {
        /* Before the port is seen as open: a capture can begin from then on. */
        releases = RdcSerialReleases();
        RdcSerialOpened();
        while (!Stopping(0)) {
            UCHAR bytes[64];
            ULONG i, now;
            BOOLEAN released = FALSE;
            struct tw_frame frame;

            io.Information = 0;
            /* Serialize submission with handle removal, then wait outside the gate
             * so cleanup can cancel the pending read. */
            LockSerialFile();
            status = STATUS_CANCELLED;
            if (!Stopping(0))
                status = ZwReadFile(SerialFile, Event, NULL, NULL, &io,
                                    bytes, sizeof(bytes), &offset, NULL);
            UnlockSerialFile();
            status = CompleteIo(Event, &io, status);
            if (Stopping(0)) break;
            if (status != STATUS_TIMEOUT && !NT_SUCCESS(status)) {
                SERIAL_STATUS comm;

                if (!IsLineError(status)) break;
                Serial.n = 0;
                broken = TRUE;
                /* Query and clear the line error before starting another read. */
                status = SerialControl(Event, IOCTL_SERIAL_GET_COMMSTATUS, NULL, 0, &comm, sizeof(comm));
                if (!NT_SUCCESS(status)) break;
                io.Information = 0;
                /* A persistent line fault can complete reads without waiting. */
                if (recoveredErrors < 2) recoveredErrors++;
                if (recoveredErrors == 2 && Stopping(50)) break;
            } else {
                recoveredErrors = 0;
            }
            RdcSerialLock();
            /* Read under the gate: never before a time a request recorded. */
            now = OsTimeMs();
            if (RdcSerialReleases() != releases) {
                releases = RdcSerialReleases();
                released = TRUE;
                io.Information = 0;
                Serial.n = 0;
            }
            if (Serial.n && now - lastByte >= SERIAL_IDLE_MS) {
                Serial.n = 0;
                broken = TRUE;
            }
            if (broken) RdcSerialBroken(now);
            broken = FALSE;
            for (i = 0; i < io.Information; i++) {
                int before = Serial.proto;
                int decoded = mon_serial_byte(&Serial, bytes[i], &frame);
                int accepted = decoded == 2;

                if (!recognized && (accepted || before != Serial.proto)) {
                    RdcSerialDiscovered(Serial.proto);
                    recognized = TRUE;
                }
                if (decoded < 0) RdcSerialBroken(now);
                if (decoded) RdcSerialByte(decoded, now);
                if (decoded > 0) badRun = 0;
                if (decoded < 0 && Port->Protocol == TW_SER_AUTO &&
                    ++badRun >= SERIAL_LOST_ERRORS && RdcSerialLost()) {
                    /* Refused during a capture: the run goes on. */
                    badRun = 0;
                    tw_ser_init(&Serial, TW_SER_AUTO);
                    recognized = FALSE;
                }
                if (accepted) {
                    RdcSerialFrameLogged();
                    /* The silence timers read the clock as it is: a fit loaded
                     * on detection can have taken long. A check keeps now. */
                    last = OsTimeMs();
                    TouchHostFrame(Engine, &frame, now);
                }
            }
            if (io.Information) lastByte = OsTimeMs();
            if (Serial.down && OsTimeMs() - last > SERIAL_IDLE_MS) {
                /* Except where silence is the lift, this is a lost packet. */
                BOOLEAN missed = (BOOLEAN)!tw_ser_quiet_lift(Serial.proto);

                if (missed) RdcSerialBroken(now);
                RdcSerialSynthetic(missed);
                if (tw_ser_idle(&Serial, &frame)) TouchHostFrame(Engine, &frame, now);
                RdcSerialSynthetic(FALSE);
            }
            /* A binding loaded above can have taken a clock tick. */
            RdcSerialTick(OsTimeMs());
            TouchHostTick(Engine, now);
            RdcSerialUnlock();
            if (released) {
                /* The port may hold the start of a packet from before the
                 * release, queued since the read that was discarded. */
                ULONG purge = SERIAL_PURGE_RXCLEAR;

                /* Where it fails, the release is taken again after the next
                 * read, but a port that cannot purge keeps its input. */
                if (NT_SUCCESS(SerialControl(Event, IOCTL_SERIAL_PURGE, &purge,
                                             sizeof(purge), NULL, 0)))
                    purgeFailed = 0;
                else if (++purgeFailed < 3)
                    --releases;
            }
            NtInputService();
        }
    }
    if (!NT_SUCCESS(status) && !Stopping(0)) {
        /* Report terminal read failures after the port was configured. */
        if (configured) RdcSerialRefused(status, OsTimeMs() - opened);
    }
    RdcSerialLock();
    TouchHostReset(Engine);
    RdcSerialClosed();
    RdcSerialUnlock();
    NtInputService();
    LockSerialFile();
    file = TakeFile();
    UnlockSerialFile();
    if (file != NULL) ZwClose(file);
    return Stopping(0) ? STATUS_SUCCESS : status;
}

static void PublishThread(PKTHREAD *Thread)
{
    /* Hold the thread object across termination so unload can join the real thread. */
    *Thread = KeGetCurrentThread();
    ObReferenceObjectByPointer(*Thread, 0, NULL, KernelMode);
    KeSetEvent(&Started, IO_NO_INCREMENT, FALSE);
}

static VOID NTAPI SerialThread(PVOID Context)
{
    HANDLE event;
    NTSTATUS status;

    (void)Context;
    PublishThread(&Reader);
    status = NtCreateEvent(&event, EVENT_MODIFY_STATE | SYNCHRONIZE,
                           NULL, SynchronizationEvent, FALSE);
    if (NT_SUCCESS(status)) {
        status = RunPort(event);
        ZwClose(event);
    } else if (!Stopping(0)) {
        RdcSerialRefused(status, 0);
    }
    PsTerminateSystemThread(status);
}

static VOID NTAPI CloseThread(PVOID Context)
{
    HANDLE CloseFile;

    (void)Context;
    PublishThread(&Closer);
    KeWaitForSingleObject(&CloseRequested, Executive, KernelMode, FALSE, NULL);
    /* Keep a stalled submission off the shutdown thread. Both system
     * threads share the system process handle table on NT 3.1. */
    LockSerialFile();
    CloseFile = TakeFile();
    UnlockSerialFile();
    if (CloseFile != NULL) ZwClose(CloseFile);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS StartThread(VOID (NTAPI *Routine)(PVOID))
{
    HANDLE thread;
    NTSTATUS status;

    status = PsCreateSystemThread(&thread, THREAD_ALL_ACCESS, NULL, NULL, NULL,
                                  Routine, NULL);
    if (NT_SUCCESS(status)) {
        KeWaitForSingleObject(&Started, Executive, KernelMode, FALSE, NULL);
        ZwClose(thread);
    }
    return status;
}

static BOOLEAN JoinThread(PKTHREAD *Thread, PLARGE_INTEGER Timeout)
{
    if (*Thread == NULL) return TRUE;
    if (KeWaitForSingleObject(*Thread, Executive, KernelMode, FALSE, Timeout)
        != STATUS_SUCCESS) return FALSE;
    ObDereferenceObject(*Thread);
    *Thread = NULL;
    return TRUE;
}

NTSTATUS RdcSerialStart(const RDC_SERIAL_PORT *Settings, void *Host)
{
    NTSTATUS status;

    Port = Settings;
    Engine = Host;
    tw_ser_init(&Serial, Port->Protocol);
    tw_ser_prefer(&Serial, RdcSerialPreferred());
    KeInitializeEvent(&Quit, NotificationEvent, FALSE);
    KeInitializeEvent(&Started, SynchronizationEvent, FALSE);
    KeInitializeEvent(&FileGate, SynchronizationEvent, TRUE);
    KeInitializeEvent(&CloseRequested, NotificationEvent, FALSE);
    status = StartThread(CloseThread);
    if (!NT_SUCCESS(status)) return status;
    status = StartThread(SerialThread);
    if (!NT_SUCCESS(status)) {
        KeSetEvent(&CloseRequested, IO_NO_INCREMENT, FALSE);
        JoinThread(&Closer, NULL);
    }
    return status;
}

BOOLEAN RdcSerialStop(ULONG TimeoutMs)
{
    LARGE_INTEGER wait;
    ULONG began, elapsed;

    if (Reader == NULL && Closer == NULL) return TRUE;
    began = OsTimeMs();
    KeSetEvent(&Quit, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&CloseRequested, IO_NO_INCREMENT, FALSE);
    wait.QuadPart = -(LONGLONG)TimeoutMs * 10000;
    if (!JoinThread(&Closer, &wait)) return FALSE;
    elapsed = OsTimeMs() - began;
    wait.QuadPart = elapsed < TimeoutMs ? -(LONGLONG)(TimeoutMs - elapsed) * 10000 : 0;
    return JoinThread(&Reader, &wait);
}

void RdcSerialDrain(void)
{
    JoinThread(&Closer, NULL);
    JoinThread(&Reader, NULL);
}
