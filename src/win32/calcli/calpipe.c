/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "callink.h"
#include "../rdchmon/serialwire.h"

typedef BOOL (WINAPI *session_fn)(HANDLE, PULONG);
typedef DWORD (WINAPI *console_fn)(void);
typedef BOOL (WINAPI *cancel_fn)(HANDLE);
typedef BOOL (WINAPI *peek_fn)(HANDLE, LPVOID, DWORD, LPDWORD, LPDWORD, LPDWORD);

HANDLE cal_pipe_open(void)
{
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    session_fn server = (session_fn)GetProcAddress(kernel, "GetNamedPipeServerSessionId");
    console_fn active = (console_fn)GetProcAddress(kernel, "WTSGetActiveConsoleSessionId");
    ULONG id = 0;
    int known, retry;
    DWORD started = GetTickCount(), elapsed, waited;
    HANDLE pipe;

    for (retry = 0;; ++retry) {
        pipe = CreateFileA(RDCH_SERIAL_PIPE, FILE_READ_DATA | FILE_WRITE_DATA, 0, NULL,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED |
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
        if (pipe != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_PIPE_BUSY || retry == 8) return INVALID_HANDLE_VALUE;
        elapsed = GetTickCount() - started;
        if (elapsed >= 2000) return INVALID_HANDLE_VALUE;
        waited = 2000 - elapsed;
        if (!WaitNamedPipeA(RDCH_SERIAL_PIPE, waited < 250 ? waited : 250) &&
            GetLastError() != ERROR_SEM_TIMEOUT)
            return INVALID_HANDLE_VALUE;
    }
    known = server && active && server(pipe, &id);
    if (!rdch_pipe_server(server != NULL, known, id, active ? active() : ~0UL)) {
        CloseHandle(pipe);
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    return pipe;
}

/* The client opens with data rights only. Peek uses the pipe's message
 * type even when the client handle is in byte-read mode. */
static int reply_size(HANDLE pipe, peek_fn peek, DWORD *size)
{
    DWORD start = GetTickCount();

    do {
        if (!peek(pipe, NULL, 0, NULL, NULL, size)) return 0;
        if (*size) return 1;
        Sleep(10);
    } while (GetTickCount() - start < 1000);
    return 0;
}

static int transfer(HANDLE pipe, OVERLAPPED *ov, cancel_fn cancel, int write,
                    BYTE *bytes, unsigned size)
{
    DWORD done;
    BOOL ok;

    while (size) {
        ResetEvent(ov->hEvent);
        ok = write ? WriteFile(pipe, bytes, size, &done, ov) :
                     ReadFile(pipe, bytes, size, &done, ov);
        if (!ok) {
            if (GetLastError() != ERROR_IO_PENDING) return 0;
            if (WaitForSingleObject(ov->hEvent, 1000) != WAIT_OBJECT_0) {
                cancel(pipe);
                GetOverlappedResult(pipe, ov, &done, TRUE);
                return 0;
            }
            if (!GetOverlappedResult(pipe, ov, &done, FALSE)) return 0;
        }
        if (!done || done > size || (write && done != size)) return 0;
        size -= (unsigned)done;
        bytes += done;
    }
    return 1;
}

int cal_pipe_call(void *ctx, rdch_u32 op, const rdch_u8 *in, unsigned length,
                  rdch_u8 *out, unsigned capacity, unsigned *written)
{
    rdch_u8 message[RDCH_SERIAL_MESSAGE];
    HANDLE *connection = ctx;
    HANDLE pipe = *connection;
    OVERLAPPED ov;
    unsigned status;
    DWORD size;
    int result = CAL_UNSUPPORTED, valid = 0;
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    cancel_fn cancel = (cancel_fn)GetProcAddress(kernel, "CancelIo");
    peek_fn peek = (peek_fn)GetProcAddress(kernel, "PeekNamedPipe");

    *written = 0;
    if (length > RDCH_SERIAL_MESSAGE - RDCH_SERIAL_REQUEST ||
        capacity > RDCH_SERIAL_MESSAGE - RDCH_SERIAL_REPLY ||
        (length && !in) || (capacity && !out))
        return CAL_MALFORMED;
    if (pipe == INVALID_HANDLE_VALUE || !cancel || !peek) return result;
    cf_zero(&ov, sizeof ov);
    ov.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent) return result;
    rdch_put32(message, op);
    rdch_put16(message + 4, (rdch_u16)length);
    rdch_put16(message + 6, (rdch_u16)capacity);
    if (length) CopyMemory(message + RDCH_SERIAL_REQUEST, in, length);
    if (transfer(pipe, &ov, cancel, 1, message, length + RDCH_SERIAL_REQUEST) &&
        reply_size(pipe, peek, &size)) {
        if (size > sizeof message) {
            result = CAL_MALFORMED;
        } else if (transfer(pipe, &ov, cancel, 0, message, (unsigned)size)) {
            if (rdch_pipe_reply(message, (unsigned)size, capacity, &status, written)) {
                if (*written) CopyMemory(out, message + RDCH_SERIAL_REPLY, *written);
                result = status;
                valid = 1;
            } else {
                *written = 0;
                result = CAL_MALFORMED;
            }
        }
    }
    cf_zero(message, sizeof message);
    CloseHandle(ov.hEvent);
    /* A late reply cannot be distinguished from the next transaction. */
    if (!valid) {
        CloseHandle(pipe);
        *connection = INVALID_HANDLE_VALUE;
    }
    return result;
}
