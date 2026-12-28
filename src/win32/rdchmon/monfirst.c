/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "../../nt/setup/calrecord.h"

void mon_first_use(void)
{
    static DWORD last;
    static int attempted;
    struct real_calrecord record;
    struct real_system system;
    DWORD now = GetTickCount();
    HANDLE guard;
    int allowed;

    if (attempted || (last && now - last < 5000))
        return;
    last = now;
    if (real_open(&system, rdch_winapi_real.native64() ? SETUP_NT_X64 : SETUP_NT_X86) ||
        !real_calrecord_console() || !real_calrecord_public_open(&record, &system))
        return;
    guard = real_calibration_public_lock(&system);
    if (!guard)
        return;
    allowed = real_calibration_disposition(&system, record.identity);
    CloseHandle(guard);
    /* The child rechecks disposition after acquiring admission. */
    if (allowed)
        attempted = real_calibration_first_use(&system);
}
