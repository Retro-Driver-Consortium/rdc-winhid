/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "monio.h"

static BOOL Issue(MON_DEVICE_IO *d, MON_REQUEST *io, DWORD code,
                  void *in, DWORD inBytes, void *out, DWORD outBytes, DWORD *got)
{
    ResetEvent(io->Block.hEvent);
    if (DeviceIoControl(d->Dev, code, in, inBytes, out, outBytes, got, &io->Block))
        return TRUE;
    io->Pending = GetLastError() == ERROR_IO_PENDING;
    return io->Pending;
}

BOOL MonIoResult(MON_DEVICE_IO *d, MON_REQUEST *io, DWORD *got)
{
    BOOL ok = GetOverlappedResult(d->Dev, &io->Block, got, FALSE);
    DWORD error = ok ? ERROR_SUCCESS : GetLastError();

    if (error != ERROR_IO_INCOMPLETE) {
        io->Pending = FALSE;
        ResetEvent(io->Block.hEvent);
        if (!ok) SetLastError(error);
    }
    return ok;
}

static BOOL WaitControl(MON_DEVICE_IO *d, HANDLE stop, DWORD *got)
{
    HANDLE events[2];

    if (!d->ControlIo.Pending) return TRUE;
    events[0] = stop;
    events[1] = d->ControlIo.Block.hEvent;
    if (WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
        return MonIoResult(d, &d->ControlIo, got);
    /* Only a completed request can identify an older peer. */
    SetLastError(ERROR_OPERATION_ABORTED);
    return FALSE;
}

BOOL MonReadCaps(MON_DEVICE_IO *d, HANDLE stop, DWORD *caps)
{
    DWORD got;

    if (!Issue(d, &d->ControlIo, RDCHCTL_GET_VERSION, NULL, 0,
               d->VersionReply, sizeof(d->VersionReply), &got) ||
        !WaitControl(d, stop, &got)) return FALSE;
    if (got < 2 * sizeof(DWORD) || !(d->VersionReply[1] & RDCHCAP_VALID)) return FALSE;
    *caps = d->VersionReply[1];
    return TRUE;
}

BOOL MonSetCapture(MON_DEVICE_IO *d, HANDLE stop, ULONG flags, ULONG *inForce)
{
    DWORD got;
    DWORD code = d->CanGrab ? RDCHCTL_MOUSE_GRAB : RDCHCTL_MOUSE_CAPTURE;

    if (d->NoButtons) {
        *inForce = 0;
        return TRUE;
    }
    if (code == RDCHCTL_MOUSE_CAPTURE) flags &= ~RDCHMON_CAP_GRAB;
    if (!Issue(d, &d->ControlIo, code, &flags, sizeof(flags),
               &d->CaptureReply, sizeof(d->CaptureReply), &got) ||
        !WaitControl(d, stop, &got)) {
        if (code != RDCHCTL_MOUSE_GRAB || GetLastError() != ERROR_INVALID_FUNCTION)
            return FALSE;
        d->CanGrab = FALSE;
        d->NoButtons = TRUE;
        *inForce = 0;
        return TRUE;
    }
    if (got != 0 && got != sizeof(d->CaptureReply)) return FALSE;
    *inForce = got ? d->CaptureReply : flags;
    return TRUE;
}

static BOOL IssueWait(MON_DEVICE_IO *d, MON_REQUEST *io, DWORD code, void *out, DWORD bytes)
{
    DWORD got;

    if (!Issue(d, io, code, NULL, 0, out, bytes, &got)) return FALSE;
    if (!io->Pending) SetEvent(io->Block.hEvent);
    return TRUE;
}

BOOL MonIssueWheel(MON_DEVICE_IO *d, DWORD bytes)
{
    return IssueWait(d, &d->WheelIo, RDCHCTL_WHEEL_WAIT, &d->Wheel, bytes);
}

BOOL MonIssueMouse(MON_DEVICE_IO *d)
{
    return IssueWait(d, &d->MouseIo, RDCHCTL_MOUSE_WAIT, &d->Mouse, sizeof(d->Mouse));
}

BOOL MonMouseReply(const RDCHMON_MOUSE *mouse, DWORD got, ULONG capture,
                   BOOL *reapply, BOOL *lost)
{
    if (got < 2 * sizeof(ULONG)) return FALSE;
    *lost = mouse->Count == 0;
    /* For a nonzero reply, retry only when base capture is missing. */
    *reapply = !mouse->Flags || ((capture & ~RDCHMON_CAP_GRAB) & ~mouse->Flags);
    return TRUE;
}

LONG MonWheelZoom(const RDCHMON_WHEEL *wheel, DWORD requested, DWORD got)
{
    return requested == sizeof(*wheel) && got == sizeof(*wheel) ? wheel->Zoom : 0;
}

BOOL MonOpenDevice(MON_DEVICE_IO *d, const char *name)
{
    d->Dev = CreateFileA(name, GENERIC_READ | FILE_WRITE_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    d->CanGrab = d->Dev != INVALID_HANDLE_VALUE;
    d->NoButtons = FALSE;
    if (!d->CanGrab)
        d->Dev = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                             OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    return d->Dev != INVALID_HANDLE_VALUE;
}

static void Drain(MON_REQUEST *io)
{
    if (io->Pending) {
        WaitForSingleObject(io->Block.hEvent, INFINITE);
        io->Pending = FALSE;
    }
}

void MonCloseDevice(MON_DEVICE_IO *d)
{
    if (d->Dev == INVALID_HANDLE_VALUE) return;
    /* Cleanup cancels the driver waits. Completion still owns the buffers
       and OVERLAPPED blocks until their events are signalled. */
    CloseHandle(d->Dev);
    d->Dev = INVALID_HANDLE_VALUE;
    Drain(&d->WheelIo);
    Drain(&d->MouseIo);
    Drain(&d->ControlIo);
}

/* A deleted control device keeps its name while a handle is open
   (record 0008, 5.5). Retry every five seconds until it opens. */
BOOL MonReopenDevice(MON_DEVICE_IO *d, const char *name, HANDLE stop)
{
    MonCloseDevice(d);
    while (WaitForSingleObject(stop, 5000) == WAIT_TIMEOUT)
        if (MonOpenDevice(d, name)) return TRUE;
    return FALSE;
}
