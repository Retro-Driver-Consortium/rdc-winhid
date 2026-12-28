/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "setupreal.h"

static int source_terminated(const char *name, unsigned limit)
{
    while (limit--)
        if (!*name++)
            return 1;
    return 0;
}

typedef ULONGLONG (WINAPI *ticks64_fn)(void);

#define EVENT_BUFFER 65536U
#define EVENT_BATCHES 32U
#define BOOT_EVENT 12
#define BOOT_WINDOW 1200000000UL /* Two minutes in FILETIME units. */

static int time_before(ULARGE_INTEGER a, ULARGE_INTEGER b)
{
    return a.HighPart < b.HighPart ||
           (a.HighPart == b.HighPart && a.LowPart < b.LowPart);
}

static ULARGE_INTEGER time_subtract(ULARGE_INTEGER a, ULARGE_INTEGER b)
{
    ULARGE_INTEGER result;
    result.LowPart = a.LowPart - b.LowPart;
    result.HighPart = a.HighPart - b.HighPart - (a.LowPart < b.LowPart);
    return result;
}

/* Both callers use factors small enough for a 16-bit limb product. */
static ULARGE_INTEGER time_scale(ULARGE_INTEGER time, DWORD factor)
{
    ULARGE_INTEGER result;
    DWORD low = (time.LowPart & 0xffffUL) * factor;
    DWORD high = (time.LowPart >> 16) * factor + (low >> 16);

    result.LowPart = (high << 16) | (low & 0xffffUL);
    result.HighPart = time.HighPart * factor + (high >> 16);
    return result;
}

static int current_boot_event(const EVENTLOGRECORD *event, ULARGE_INTEGER epoch,
                              ULARGE_INTEGER now)
{
    const char *source = (const char *)(event + 1);
    ULARGE_INTEGER time, difference;
    DWORD low;

    if ((event->EventID & 0xffffUL) != BOOT_EVENT ||
        event->Length <= sizeof(*event) ||
        !source_terminated(source, event->Length - sizeof(*event)) ||
        lstrcmpiA(source, "Microsoft-Windows-Kernel-General"))
        return 0;
    time.LowPart = event->TimeGenerated;
    time.HighPart = 0;
    time = time_scale(time_scale(time, 1000), 10000);
    low = time.LowPart;
    time.LowPart += 0xd53e8000UL;
    time.HighPart += 0x019db1deUL + (time.LowPart < low);
    difference = time_before(time, epoch) ? time_subtract(epoch, time) : time_subtract(time, epoch);
    if (time_before(now, time) || difference.HighPart || difference.LowPart > BOOT_WINDOW)
        return -1;
    return 1;
}

/* A preview writes nothing, so it cannot mark the boot. Without a mark no
 * Setup ran in this boot, and whatever a record holds is from an earlier
 * one. The preview's plan is never applied. */
#define UNMARKED_BOOT 0xffffffffUL

static enum setup_status boot_evidence(const struct real_system *sys, DWORD *id)
{
    ticks64_fn ticks;
    SYSTEMTIME clock;
    FILETIME stamp;
    ULARGE_INTEGER first, last, now, elapsed, epoch;
    HANDLE log;
    BYTE *buffer;
    DWORD bytes, needed, offset, token = 0;
    unsigned batch;
    EVENTLOGRECORD *event;
    int match, found = 0;
    enum setup_status result = PORT_PENDING;

    /* Classic EventLog start events can recur within one kernel session. */
    if (sys->os_major < 6) {
        *id = real_setup_boot_witness(sys, 0);
        if (!*id && sys->request && sys->request->mode == SETUP_PREVIEW && real_setup_boot_unmarked())
            *id = UNMARKED_BOOT;
        return *id ? PORT_OK : PORT_PENDING;
    }
    ticks = (ticks64_fn)real_resolve("KERNEL32.DLL", "GetTickCount64", OS_OTHER);
    if (!ticks)
        return PORT_PENDING;
    first.QuadPart = ticks();
    GetSystemTime(&clock);
    last.QuadPart = ticks();
    elapsed = time_subtract(last, first);
    if (elapsed.HighPart || elapsed.LowPart > 1000 ||
        !SystemTimeToFileTime(&clock, &stamp))
        return PORT_PENDING;
    now.HighPart = stamp.dwHighDateTime;
    now.LowPart = stamp.dwLowDateTime;
    if (last.HighPart > 0xffffffffUL / 10000 - 1)
        return PORT_PENDING;
    elapsed = time_scale(last, 10000);
    if (time_before(now, elapsed))
        return PORT_PENDING;
    epoch = time_subtract(now, elapsed);

    log = OpenEventLogA(NULL, "System");
    if (!log)
        return PORT_PENDING;
    buffer = HeapAlloc(GetProcessHeap(), 0, EVENT_BUFFER);
    if (!buffer) {
        CloseEventLog(log);
        return PORT_FAILURE;
    }
    /* Bound the log scan. Busy, unreadable or cleared logs can leave a hold. */
    for (batch = 0; batch < EVENT_BATCHES; ++batch) {
        if (!ReadEventLogA(log, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_BACKWARDS_READ,
                           0, buffer, EVENT_BUFFER, &bytes, &needed) ||
            !bytes || bytes > EVENT_BUFFER)
            break;
        offset = 0;
        while (bytes - offset >= sizeof(*event)) {
            event = (EVENTLOGRECORD *)(buffer + offset);
            if (event->Length < sizeof(*event) || event->Length > bytes - offset ||
                event->Length % sizeof(DWORD)) {
                result = PORT_PENDING;
                break;
            }
            match = current_boot_event(event, epoch, now);
            if (match < 0)
                break;
            if (match && found) {
                result = PORT_PENDING;
                break;
            }
            if (match) {
                found = 1;
                token = event->TimeGenerated ^ (event->RecordNumber * 16777619UL);
                if (token)
                    result = PORT_OK;
            }
            offset += event->Length;
        }
        if (offset != bytes && bytes - offset < sizeof(*event))
            result = PORT_PENDING;
        if (found || offset != bytes)
            break;
    }
    HeapFree(GetProcessHeap(), 0, buffer);
    CloseEventLog(log);
    if (result == PORT_OK)
        *id = token;
    return result;
}

enum setup_status real_prepare_restart_boot(void *context)
{
    const struct real_system *sys = context;

    if (sys->os_major >= 6)
        return PORT_OK;
    if (!sys->lock || !sys->request || sys->request->mode == SETUP_PREVIEW)
        return PORT_FAILURE;
    return real_setup_boot_witness(sys, 1) ? PORT_OK : PORT_PENDING;
}

enum setup_status real_restart_boot(void *context, unsigned long *boot,
                                      unsigned long *control)
{
    HKEY key;
    DWORD length = sizeof(DWORD), type = 0, current, id;
    LONG error;
    enum setup_status result;

    result = boot_evidence(context, &id);
    if (result != PORT_OK)
        return result;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\Select", 0,
                      KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return PORT_FAILURE;
    error = RegQueryValueExA(key, "Current", NULL, &type, (BYTE *)&current, &length);
    RegCloseKey(key);
    if (error != ERROR_SUCCESS || type != REG_DWORD || length != sizeof(DWORD) ||
        !current || current > 999)
        return PORT_FAILURE;
    *boot = id;
    *control = current;
    return PORT_OK;
}
