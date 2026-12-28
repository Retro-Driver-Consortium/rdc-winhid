/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "calrecord.h"
#include "realsys.h"

static int dword(const char *path, const char *name, unsigned view, unsigned long *value)
{
    HKEY key;
    DWORD type, size = sizeof(*value);
    LONG status;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE | view, &key) != ERROR_SUCCESS)
        return 0;
    status = RegQueryValueExA(key, name, NULL, &type, (BYTE *)value, &size);
    RegCloseKey(key);
    return status == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(*value) && *value;
}

rdch_u32 real_calrecord_hosted_boot(void)
{
    unsigned long boot;
    return dword(CAL_SETUP_HOSTED_STATUS, "BootNonce", 0, &boot) ? boot : 0;
}

static unsigned calibration_view(const struct real_system *r)
{
    return r->os_major >= 5 && rdch_winapi_real.native64() ? 0x100 : 0;
}

static enum setup_status facts(void *ctx, struct setup_system *s)
{
    const struct real_system *r = ctx;
    unsigned view = calibration_view(r);

    s->family = r->family;
    s->os = r->os;
    s->arch = r->arch;
    s->native_view = r->arch == ARCH_X86 || (r->arch == ARCH_AMD64 && view);
    /* The record reader verifies the private directory and each file. */
    s->administrator = 1;
    s->root = r->system_root;
    if (!s->native_view ||
        !dword("Software\\RDC\\WinHid", "InstallationIdentity", view, &s->identity))
        return PORT_FAILURE;
    s->record_present = 1;
    return PORT_OK;
}

int real_calrecord_public_open(struct real_calrecord *c, struct real_system *r)
{
    struct setup_system s;
    real_zero(c, sizeof(*c));
    if (r->os_major < 5 || facts(r, &s) != PORT_OK)
        return 0;
    c->system = r;
    c->identity = s.identity;
    return 1;
}

static enum setup_status read_control(void *ctx, unsigned long *boot, unsigned long *control)
{
    (void)ctx;
    *boot = 0;
    return dword("SYSTEM\\Select", "Current", 0, control) && *control <= 999
           ? PORT_OK : PORT_FAILURE;
}

rdch_u32 real_calrecord_boot(struct real_calrecord *c, int establish)
{
    unsigned long scope = c->work->progress[c->work->active].calibration.scope;

    if (c->system->os_major < 5 && (scope & CMP_HOSTED))
        return real_calrecord_hosted_boot();
    return real_calibration_witness(c->system, calibration_view(c->system), establish);
}

static enum setup_status already_locked(void *ctx)
{
    (void)ctx;
    return PORT_OK;
}

static void keep_lock(void *ctx)
{
    (void)ctx;
}

int real_calrecord_open(struct real_calrecord *c, struct real_system *r,
                        struct setup_workspace *work)
{
    char path[SETUP_ROOT];

    real_zero(c, sizeof(*c));
    if (!real_calibration_target(r, path))
        return 0;
    c->system = r;
    c->work = work;
    real_calibration_read_port(r, &c->ports, &c->apply);
    c->apply.lock = already_locked;
    c->apply.unlock = keep_lock;
    c->apply.facts = facts;
    c->ports.restart.boot = read_control;
    return 1;
}

int real_calrecord_load(void *context, struct cal_finish *step, rdch_u32 *boot)
{
    struct real_calrecord *c = context;
    struct setup_workspace *w = c->work;
    const struct setup_progress *j;
    const struct setup_calibration *s;

    if (!setup_calibration_read(&c->apply, w) ||
        (c->mutex && w->inventory.identity != c->identity))
        return 0;
    c->identity = w->inventory.identity;
    j = &w->progress[w->active];
    s = &j->calibration;
    c->stamp.sequence = j->sequence;
    c->stamp.checksum = j->checksum;
    *boot = s->stage ? real_calrecord_boot(c, 0) : 0;
    step->generation = s->generation;
    step->stage = (enum cal_finish_stage)s->stage;
    step->outcome = (enum cal_exit)s->outcome;
    step->last_attempt = s->last_attempt;
    step->permit = s->permit;
    step->restart_boundary = s->restart_boundary;
    step->ordinary_first_use = s->ordinary_first_use;
    return 1;
}

int real_calrecord_admit(void *context)
{
    struct real_calrecord *c = context;
    char name[35];
    return rdch_win_setup_name(&rdch_winapi_real, c->identity, name) &&
           rdch_win_setup_mutex(name, 1, &c->mutex);
}

void real_calrecord_leave(void *context)
{
    struct real_calrecord *c = context;
    rdch_winapi_real.release(c->mutex);
    CloseHandle(c->mutex);
    c->mutex = NULL;
}

int real_calrecord_checkpoint(void *context, const struct cal_finish *step)
{
    struct real_calrecord *c = context;
    struct setup_calibration next = c->work->progress[c->work->active].calibration;
    unsigned long boot;

    if (!c->mutex)
        return 0;
    next.stage = step->stage;
    next.outcome = step->outcome;
    next.last_attempt = step->last_attempt;
    next.permit = step->permit;
    next.restart_boundary = step->restart_boundary;
    next.ordinary_first_use = step->ordinary_first_use;
    boot = next.permit ? real_calrecord_boot(c, 0) : 0;
    if (!setup_calibration_checkpoint(&c->apply, c->work, &c->stamp, &next, boot))
        return 0;
    c->stamp.sequence = c->work->progress[c->work->active].sequence;
    c->stamp.checksum = c->work->progress[c->work->active].checksum;
    return 1;
}

int real_calrecord_console(void)
{
    typedef BOOL (WINAPI *object_info)(HANDLE, int, LPVOID, DWORD, LPDWORD);
    typedef BOOL (WINAPI *session_id)(DWORD, DWORD *);
    typedef DWORD (WINAPI *console_id)(void);
    object_info info = (object_info)real_resolve("user32.dll", "GetUserObjectInformationA", OS_NT31);
    struct rdch_reg_os os;
    char name[64];
    DWORD used, session;
    HWINSTA station = GetProcessWindowStation();
    HDESK desktop = GetThreadDesktop(GetCurrentThreadId());

    if (!rdch_winreg_os(&rdch_winapi_real, &os) || os.win9x ||
        (os.major == 4 && os.terminal_server != 0) || !station || !desktop)
        return 0;
    if (os.major >= 5) {
        session_id process_session = (session_id)real_resolve("kernel32.dll", "ProcessIdToSessionId", OS_OTHER);
        console_id active = (console_id)real_resolve("kernel32.dll", "WTSGetActiveConsoleSessionId", OS_OTHER);
        if (!process_session || !active ||
            !process_session(GetCurrentProcessId(), &session) || active() != session)
            return 0;
    }
    if (info)
        return info(station, 2 /* UOI_NAME */, name, sizeof(name), &used) &&
               !lstrcmpiA(name, "WinSta0") &&
               info(desktop, 2 /* UOI_NAME */, name, sizeof(name), &used) &&
               !lstrcmpiA(name, "Default");
    return 0;
}

const char *real_calrecord_serial(const struct setup_generation *g, int modern)
{
    const char *key = modern ? "Software\\RDC\\WinHid\\Serial\\Parameters" :
                               "Services\\RDCTSER\\Parameters";
    const struct setup_entry *e;
    unsigned i, n;

    for (i = 0; i < g->count; ++i) {
        e = &g->entries[i];
        if (e->owners == CMP_SERIAL && (e->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
            e->object.kind == OBJ_VALUE && !lstrcmpA(e->object.name, key) &&
            !lstrcmpA(e->object.value, "SerialTouch") && e->installed.presence == STATE_PRESENT &&
            e->installed.type == SETUP_SZ && e->installed.length > 1 &&
            e->installed.length <= sizeof(e->installed.bytes)) {
            for (n = 0; n < e->installed.length && e->installed.bytes[n]; ++n)
                ;
            return n + 1 == e->installed.length ? (const char *)e->installed.bytes : NULL;
        }
    }
    return NULL;
}
