/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host fixture for the A1 guest probe cleanup reporting. The probe source is
 * included with its lock and handle calls replaced by fakes. Worker threads
 * run synchronously. */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "../realsys.h"
#include "../setupreal.h"

#define OWNER ((HANDLE)7)
#define WORKER ((HANDLE)9)

static int release_fails, close_fails, unlock_fails;
static int owned, abandoned;
static DWORD worker_code;
static unsigned long boot_token;
#define SERIAL ((HANDLE)5)
static char reported[256];
static unsigned exit_status;
static jmp_buf ended;

static HANDLE WINAPI fake_serial_open(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                      DWORD how, DWORD flags, HANDLE template_)
{
    (void)name; (void)access; (void)share; (void)sa; (void)how; (void)flags; (void)template_;
    return SERIAL;
}

static BOOL WINAPI fake_serial_write(HANDLE handle, LPCVOID text, DWORD size, LPDWORD written,
                                     LPOVERLAPPED overlapped)
{
    (void)overlapped;
    if (handle != SERIAL || size >= sizeof(reported))
        return FALSE;
    memcpy(reported, text, size);
    reported[size] = 0;
    *written = size;
    return TRUE;
}

static void WINAPI fake_exit(UINT status)
{
    exit_status = status;
    longjmp(ended, 1);
}

static BOOL WINAPI fake_release(HANDLE handle)
{
    (void)handle;
    if (release_fails)
        return FALSE;
    owned = 0;
    return TRUE;
}

static BOOL WINAPI fake_close(HANDLE handle)
{
    if (handle == WORKER || handle == SERIAL)
        return TRUE;
    if (close_fails < 2)
        return !close_fails;
    /* Only the first close fails. */
    close_fails = 0;
    return FALSE;
}

static HANDLE WINAPI fake_thread(LPSECURITY_ATTRIBUTES sa, DWORD stack,
                                 LPTHREAD_START_ROUTINE routine, LPVOID arg,
                                 DWORD flags, LPDWORD id)
{
    (void)sa;
    (void)stack;
    (void)flags;
    *id = 1;
    worker_code = routine(arg);
    return WORKER;
}

static DWORD WINAPI fake_wait(HANDLE handle, DWORD timeout)
{
    (void)handle;
    (void)timeout;
    return WAIT_OBJECT_0;
}

static BOOL WINAPI fake_exit_code(HANDLE handle, LPDWORD code)
{
    (void)handle;
    *code = worker_code;
    return TRUE;
}

#define CreateFileA fake_serial_open
#define WriteFile fake_serial_write
#define ExitProcess fake_exit
#define ReleaseMutex fake_release
#define CloseHandle fake_close
#define CreateThread fake_thread
#define WaitForSingleObject fake_wait
#define GetExitCodeThread fake_exit_code
#ifndef TEST_PROBE_SOURCE
#define TEST_PROBE_SOURCE "../../../../tests/guests/a1-boot-readings/a1probe.c"
#endif
#include TEST_PROBE_SOURCE
#undef CreateFileA
#undef WriteFile
#undef ExitProcess
#undef ReleaseMutex
#undef CloseHandle
#undef CreateThread
#undef WaitForSingleObject
#undef GetExitCodeThread

/* The probe's own handles are the owner handle. Another caller sees a
 * conflict while this thread owns the mutex. */
enum setup_status real_lock(void *ctx)
{
    struct real_system *s = ctx;
    if (s == &other)
        return owned ? PORT_CONFLICT : PORT_OK;
    s->lock = OWNER;
    owned = 1;
    if (s == &abandoner)
        abandoned = 1;
    else if (abandoned) {
        abandoned = 0;
        return PORT_PENDING;
    }
    return PORT_OK;
}

int real_unlock_checked(struct real_system *s)
{
    if (s->lock && !unlock_fails)
        owned = 0;
    s->lock = NULL;
    return !unlock_fails;
}

enum setup_status real_restart_boot(void *ctx, unsigned long *boot, unsigned long *control)
{
    (void)ctx;
    *boot = boot_token;
    *control = 0;
    return boot_token ? PORT_OK : PORT_PENDING;
}

enum setup_status real_prepare_restart_boot(void *ctx)
{
    struct real_system *s = ctx;
    if (s->request->mode == SETUP_PREVIEW)
        return PORT_FAILURE;
    boot_token = 0x51;
    return PORT_OK;
}

int real_nt_version(unsigned long version, unsigned long *major, unsigned long *minor,
                    unsigned long *build, enum setup_os *os)
{
    (void)version;
    *major = 4;
    *minor = *build = 0;
    *os = OS_NT40;
    return 1;
}

static unsigned failures;
#define CHECK(expr) do { \
    if (!(expr)) { \
        printf("FAIL %s\n", #expr); \
        ++failures; \
    } \
} while (0)

static void reset(void)
{
    memset(&sys, 0, sizeof(sys));
    memset(&other, 0, sizeof(other));
    memset(&keeper, 0, sizeof(keeper));
    memset(&abandoner, 0, sizeof(abandoner));
    release_fails = close_fails = unlock_fails = owned = abandoned = 0;
    boot_token = 0;
    reported[0] = 0;
    exit_status = 99;
    thread_error = join_failed = teardown_error = 0;
}

/* The whole probe: its exit status and the line on COM1. */
static int probe_reports(unsigned status, unsigned teardown)
{
    char part[64];
    if (!setjmp(ended))
        BootProbeEntry();
    sprintf(part, " status %u token ", status);
    if (exit_status != status || !strstr(reported, part)) {
        printf("exit %u: %s", exit_status, reported);
        return 0;
    }
    sprintf(part, " threads 0 join 0 teardown %u NT ", teardown);
    return strstr(reported, part) != NULL;
}

int main(void)
{
    enum setup_status held, freed;

    reset();
    CHECK(probe_reports(0, 0));
    reset();
    release_fails = 1;
    CHECK(probe_reports(8, 1) && teardown_error == 1);
    reset();
    close_fails = 2;
    CHECK(probe_reports(7, 1) && teardown_error == 1);

    reset();
    CHECK(open_keeper() && !teardown_error);
    CHECK(omitted_release_detected(&held, &freed) && held == PORT_CONFLICT &&
          freed == PORT_OK && !teardown_error);

    reset();
    release_fails = 1;
    CHECK(!open_keeper() && teardown_error == 1);

    reset();
    CHECK(open_keeper());
    close_fails = 1;
    /* The owner close fails and the recovery release through it succeeds. */
    CHECK(!omitted_release_detected(&held, &freed) && !owned && teardown_error == 1);

    printf("A1 probe cleanup failures: %u\n", failures);
    return failures != 0;
}
