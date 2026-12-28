/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "quickwin.h"

static int quick_create(void *ctx)
{
    struct quick_child *child = ctx;
    SECURITY_ATTRIBUTES security = {sizeof security, NULL, TRUE};
    STARTUPINFOA start;
    PROCESS_INFORMATION process;
    HANDLE read, write, nul, self = GetCurrentProcess();
    char command[] = "RDCHCF32.EXE /quicksave";
    BOOL created = FALSE;
    unsigned i;

    if (!CreatePipe(&read, &write, &security, 0))
        return 0;
    if (DuplicateHandle(self, read, self, &child->read, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
        CloseHandle(read);
        nul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          &security, OPEN_EXISTING, 0, NULL);
        for (i = 0; i < sizeof start; ++i) ((BYTE *)&start)[i] = 0;
        start.cb = sizeof start;
        start.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        start.wShowWindow = SW_HIDE;
        start.hStdOutput = write;
        start.hStdInput = start.hStdError = nul == INVALID_HANDLE_VALUE ? NULL : nul;
        created = CreateProcessA(child->path, command, NULL, NULL, TRUE, child->flags,
                                 NULL, NULL, &start, &process);
        if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
        if (!created) CloseHandle(child->read);
    } else CloseHandle(read);
    CloseHandle(write);
    if (!created) return 0;
    CloseHandle(process.hThread);
    child->process = process.hProcess;
    return 1;
}

static int quick_wait(void *ctx, unsigned ms, unsigned *code)
{
    struct quick_child *child = ctx;
    DWORD status = WaitForSingleObject(child->process, ms), exit_code;
    if (status == WAIT_TIMEOUT) return 0;
    if (status != WAIT_OBJECT_0 || !GetExitCodeProcess(child->process, &exit_code)) return -1;
    *code = (unsigned)exit_code;
    return 1;
}

static unsigned quick_now(void *ctx)
{
    (void)ctx;
    return (unsigned)GetTickCount();
}

static int quick_cancelled(void *ctx)
{
    struct quick_child *child = ctx;
    return child->stop && WaitForSingleObject(child->stop, 0) == WAIT_OBJECT_0;
}

static unsigned quick_read(void *ctx, char *bytes, unsigned capacity)
{
    struct quick_child *child = ctx;
    DWORD ready, got;
    if (!PeekNamedPipe(child->read, NULL, 0, NULL, &ready, NULL) || !ready) return 0;
    if (ready > capacity) ready = capacity;
    return ReadFile(child->read, bytes, ready, &got, NULL) ? (unsigned)got : 0;
}

static void quick_terminate(void *ctx)
{
    struct quick_child *child = ctx;
    TerminateProcess(child->process, 2);
}

static void quick_close(void *ctx, int retain)
{
    struct quick_child *child = ctx;
    CloseHandle(child->read);
    if (!retain) {
        CloseHandle(child->process);
        child->process = NULL;
    }
}

void mon_quick_child_run(struct mon_quick *quick, struct quick_child *child)
{
    static const struct mon_quick_process ops = {
        quick_create, quick_wait, quick_now, quick_cancelled, quick_read,
        quick_terminate, quick_close
    };
    mon_quick_run(quick, &ops, child);
}

void mon_quick_child_reap(struct mon_quick *quick, struct quick_child *child, int exiting)
{
    if (child->process && (exiting || WaitForSingleObject(child->process, 0) == WAIT_OBJECT_0)) {
        CloseHandle(child->process);
        child->process = NULL;
    }
    mon_quick_finish(quick, child->process != NULL);
}
