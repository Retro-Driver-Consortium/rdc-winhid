/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "realsys.h"
#include "setupreal.h"

/* Printed on every line so that a reading names the probe behind it. */
#define PROBE_REVISION 8

/* 1, 2 or 3 builds a probe whose acquisition round of that number closes
 * its handle without ReleaseMutex. Its second-thread check must then
 * report PORT_CONFLICT. 0 builds the ordinary probe. */
#ifndef A1_SUPPRESS_RELEASE
#define A1_SUPPRESS_RELEASE 0
#endif

#define ROUNDS 3

static struct real_system sys, abandoner, other, keeper;
static struct setup_request request;
/* A worker thread could not be created, joined, read or closed. */
static int thread_error;
/* A worker may still run. Its handles are left to process teardown. */
static int join_failed;
/* A handle close or release failed during teardown. */
static int teardown_error;

/* Exits owning the lock, so the next wait on it reports abandonment. */
static DWORD WINAPI abandon_lock(LPVOID unused)
{
    (void)unused;
    return (DWORD)real_lock(&abandoner);
}

/* A thread other than the owner, because a mutex is recursive for its owner.
 * A failed cleanup is reported as PORT_FAILURE, never as its lock result. */
static DWORD WINAPI second_caller(LPVOID unused)
{
    enum setup_status locked = real_lock(&other);
    (void)unused;
    if (!real_unlock_checked(&other))
        return (DWORD)PORT_FAILURE;
    return (DWORD)locked;
}

/* Returns the lock result of the worker, or PORT_FAILURE on any thread
 * API error. Each error is recorded and stops the later rounds. */
static enum setup_status run_thread(LPTHREAD_START_ROUTINE routine)
{
    DWORD id, code = (DWORD)PORT_FAILURE;
    HANDLE thread;

    if (thread_error)
        return PORT_FAILURE;
    thread = CreateThread(NULL, 0, routine, NULL, 0, &id);
    if (!thread) {
        thread_error = 1;
        return PORT_FAILURE;
    }
    if (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0) {
        /* The worker may still be running. Touch nothing it uses. */
        thread_error = join_failed = 1;
        return PORT_FAILURE;
    }
    if (!GetExitCodeThread(thread, &code) || code > (DWORD)PORT_PROMPT) {
        thread_error = 1;
        code = (DWORD)PORT_FAILURE;
    }
    if (!CloseHandle(thread)) {
        thread_error = 1;
        code = (DWORD)PORT_FAILURE;
    }
    return (enum setup_status)code;
}

/* Releases ownership taken through the closed owner handle, using the
 * keeper handle to the same mutex. */
static int release_through_keeper(void)
{
    return ReleaseMutex(keeper.lock) != 0;
}

/* One acquisition. Either ownership result is released once on the single
 * path out, whatever preparation returned. The second thread then reports
 * its lock result in *worker. */
static int lock_round(unsigned round, enum setup_mode mode, enum setup_status *locked,
                      enum setup_status *prepared, enum setup_status *worker)
{
    int suppressed = 0;
    request.mode = mode;
    *prepared = PORT_FAILURE;
    *worker = PORT_FAILURE;
    *locked = real_lock(&sys);
    if (sys.lock)
        *prepared = real_prepare_restart_boot(&sys);
    request.mode = SETUP_PREVIEW;
    if (sys.lock && round == A1_SUPPRESS_RELEASE) {
        /* Keep the close and the bookkeeping, omit only ReleaseMutex. */
        if (!CloseHandle(sys.lock)) {
            /* The owner handle is still valid, so release through it. */
            (void)real_unlock_checked(&sys);
            teardown_error = 1;
            return 0;
        }
        sys.lock = NULL;
        suppressed = 1;
    } else if (!real_unlock_checked(&sys)) {
        /* The production release, which the second thread then checks. */
        teardown_error = 1;
        return 0;
    }
    *worker = run_thread(second_caller);
    /* Recovery release, so later rounds start from a free mutex. */
    if (suppressed && !release_through_keeper()) {
        teardown_error = 1;
        return 0;
    }
    /* One verdict for the ordinary and the suppression builds. */
    return *worker == PORT_OK;
}

/* An omitted release must fail the second-thread check. Closing the owner's
 * handle without ReleaseMutex leaves the mutex owned by this thread while
 * the keeper handle holds the object. Ownership is released on every exit
 * after a successful acquisition. */
static int omitted_release_detected(enum setup_status *owned, enum setup_status *released)
{
    *owned = *released = PORT_FAILURE;
    if (real_lock(&sys) != PORT_OK) {
        if (!real_unlock_checked(&sys))
            teardown_error = 1;
        return 0;
    }
    if (!CloseHandle(sys.lock)) {
        /* The owner handle is kept, so the release can still use it. The
         * failed close is reported whatever the recovery returns. */
        teardown_error = 1;
        (void)real_unlock_checked(&sys);
        return 0;
    }
    sys.lock = NULL;
    *owned = run_thread(second_caller);
    if (!release_through_keeper()) {
        teardown_error = 1;
        return 0;
    }
    if (*owned != PORT_CONFLICT)
        return 0;
    *released = run_thread(second_caller);
    return *released == PORT_OK;
}

static enum setup_status preview_read(unsigned long *token, unsigned long *control)
{
    request.mode = SETUP_PREVIEW;
    *token = 0;
    return real_restart_boot(&sys, token, control);
}

static int open_keeper(void)
{
    enum setup_status kept = real_lock(&keeper);
    if (keeper.lock && !ReleaseMutex(keeper.lock)) {
        kept = PORT_FAILURE;
        teardown_error = 1;
    }
    return kept == PORT_OK;
}

static int run_probe(unsigned long *first, unsigned long *second, unsigned long *control,
                     enum setup_status *locked, enum setup_status *prepared,
                     enum setup_status *workers, enum setup_status *owned,
                     enum setup_status *released)
{
    /* A fresh boot has no token, and preview never creates one. */
    if (preview_read(first, control) != PORT_PENDING ||
        preview_read(second, control) != PORT_PENDING || *first || *second)
        return 1;
    /* The keeper handle keeps one mutex object across every round, so a
     * check never opens a newly created mutex. */
    if (!open_keeper())
        return 8;
    /* Preparation failure: preview cannot prepare under the lock. */
    if (!lock_round(1, SETUP_PREVIEW, &locked[0], &prepared[0], &workers[0]) ||
        locked[0] != PORT_OK || prepared[0] != PORT_FAILURE ||
        preview_read(first, control) != PORT_PENDING || *first)
        return 3;
    /* Abandoned acquisition: ownership passes with PORT_PENDING. */
    if (run_thread(abandon_lock) != PORT_OK ||
        !lock_round(2, SETUP_UNATTENDED, &locked[1], &prepared[1], &workers[1]) ||
        locked[1] != PORT_PENDING || prepared[1] != PORT_OK ||
        preview_read(first, control) != PORT_OK || !*first)
        return 4;
    /* Normal acquisition reuses the token of this boot. */
    if (!lock_round(3, SETUP_UNATTENDED, &locked[2], &prepared[2], &workers[2]) ||
        locked[2] != PORT_OK || prepared[2] != PORT_OK)
        return 5;
    if (preview_read(second, control) != PORT_OK || *second != *first)
        return 6;
    return omitted_release_detected(owned, released) ? 0 : 7;
}

void WINAPI BootProbeEntry(void)
{
    unsigned long first = 0, second = 0, control = 0;
    enum setup_status locked[ROUNDS], prepared[ROUNDS], workers[ROUNDS];
    enum setup_status owned = PORT_FAILURE, released = PORT_FAILURE;
    char line[256];
    DWORD written = 0;
    int length, delivered, known;
    unsigned i, status = 11;
    HANDLE serial = CreateFileA("COM1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);

    if (serial == INVALID_HANDLE_VALUE)
        ExitProcess(2);
    for (i = 0; i < ROUNDS; ++i)
        locked[i] = prepared[i] = workers[i] = PORT_FAILURE;
    /* The volatile token is the boot evidence of NT 3.1 to 5.x only. NT 6
     * reads the event log, so this probe does not apply there. */
    known = real_nt_version(GetVersion(), &sys.os_major, &sys.os_minor, &sys.os_build, &sys.os);
    if (known && sys.os_major >= 6)
        status = 13;
    else if (known) {
        sys.request = &request;
        abandoner = other = keeper = sys;
        status = (unsigned)run_probe(&first, &second, &control, locked, prepared, workers,
                                     &owned, &released);
        /* After a failed join a worker may still use its handles. */
        if (!join_failed) {
            if (abandoner.lock && !CloseHandle(abandoner.lock))
                teardown_error = 1;
            abandoner.lock = NULL;
        }
        if (keeper.lock && !CloseHandle(keeper.lock))
            teardown_error = 1;
        keeper.lock = NULL;
        /* A thread error voids the lock checks that depended on it. */
        if (thread_error)
            status = 9;
        else if (teardown_error && !status)
            status = 10;
    }
    length = wsprintfA(line, "A1 probe %u suppress %u status %u token %08lX repeat %08lX "
                       "control %lu locks %u %u %u prepared %u %u %u workers %u %u %u "
                       "omitted %u %u threads %u join %u teardown %u NT %lu.%lu\r\n",
                       PROBE_REVISION, A1_SUPPRESS_RELEASE, status, first, second, control,
                       locked[0], locked[1], locked[2], prepared[0], prepared[1], prepared[2],
                       workers[0], workers[1], workers[2], owned, released,
                       thread_error, join_failed, teardown_error,
                       sys.os_major, sys.os_minor);
    delivered = length > 0 && WriteFile(serial, line, (DWORD)length, &written, NULL) &&
                written == (DWORD)length;
    if (!CloseHandle(serial))
        delivered = 0;
    ExitProcess(delivered ? status : 12);
}
