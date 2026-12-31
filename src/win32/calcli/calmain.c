/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calstore.h"
#include "calmain.h"
#include "calui.h"
#include "calsetup.h"
#include "../../nt/setup/calrecord.h"
#include "rdchbind.h"
#include "../rdchmon/serialwire.h"
#include <shellapi.h>

#define CAL_MAX_CHOICES (CAL_SOURCE_COUNT * RDCH_ST_MAX_ROWS)

struct cal_choice {
    enum cal_source source;
    struct rdch_st_row row;
};

struct cal_run {
    struct cal_choice selected;
    struct cal_session session;
    const char *root;
    enum cal_result result;
    int other_pointer, require_revision, publication_failed, fit_required;
    int confirm_blank, blank_confirmed, needs_pointer;
    int started, gate_busy, reported, key_conflict;
    int repair_changed;          /* /REPAIR wrote the store or the driver */
    unsigned peer_count;
    struct cal_choice peer_rows[CAL_MAX_CHOICES];
    rdch_u32 peer_revisions[CAL_MAX_CHOICES], selected_revision, check_id;
    /* The verified check that detected an auto controller, not yet saved. */
    rdch_u32 detected_check;
};

/* Dialogs and calibration windows this run has put on the screen. */
static unsigned shown;
static int no_screen;            /* the run found no touch screen at all */
static int census_partial;       /* a driver that is there did not list its devices */

static const char *const names[] = {
    "RDCHID.VXD", "RDCPS2", "RDCSMB", "RDCHIDI", "RDCTOUCH.SYS", "RDCTSER", "Serial Touch Screen (RDC)"
};

static const char *registry_root(enum cal_source source, const struct cal_identity *id)
{
    unsigned store = id->store;
    if (source == CAL_SERIAL && store == CAL_STORE_SERIAL) return RDCH_SERIAL_ROOT;
    if (store == CAL_STORE_HOSTED && source == CAL_USB)
        return cal_hosted_root(id->registry_path, !app.vxd && app.os.dwMajorVersion < 5);
    if (store == CAL_STORE_9X && app.vxd &&
        (source == CAL_VXD || (source == CAL_USB && app.os.dwMinorVersion != 0)))
        return CF_MACHINE_KEY;
    if (store != CAL_STORE_NT || app.vxd) return NULL;
    if (source == CAL_USB && app.os.dwMajorVersion >= 5)
        return CF_SERVICES "\\rdctouch\\Parameters";
    if (source == CAL_I2C) return CF_SERVICES "\\rdchidi\\Parameters";
    if (source == CAL_TSER) return CF_SERVICES "\\rdctser\\Parameters";
    return NULL;
}

static HANDLE open_source(enum cal_source source, int write)
{
    if (source == CAL_VXD && app.device != INVALID_HANDLE_VALUE) return app.device;
    return cal_device_open(source, write);
}

static void close_source(enum cal_source source, HANDLE handle)
{
    if (source != CAL_VXD || handle != app.device) cal_device_close(source, handle);
}

static enum cal_result identity(struct cal_session *s, const struct cal_link *link,
                                const struct rdch_st_row *r)
{
    return cal_session_open(s, link, r->id, r->generation, r->kind,
                            r->kind == RDCH_ST_KIND_PEN ? CAL_PEN : CAL_FINGER);
}

static unsigned census(struct cal_choice *choices, HANDLE *serial)
{
    enum cal_source source;
    unsigned count = 0, i;
    struct cal_status status;
    HANDLE handle, *active;

    census_partial = 0;
    for (source = CAL_VXD; source < CAL_SOURCE_COUNT; ++source) {
        active = &handle;
        if (source == CAL_SERIAL && serial) active = serial;
        else handle = open_source(source, 0);
        if (*active == INVALID_HANDLE_VALUE) {
            DWORD error = GetLastError();
            /* Only an absent driver says nothing is missed. 95's gateway to the
               USB screens can be there and refuse. */
            if ((error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND &&
                 error != ERROR_NOT_SUPPORTED) ||
                (source == CAL_USB && app.vxd && app.os.dwMajorVersion == 4 &&
                 !app.os.dwMinorVersion && error != ERROR_FILE_NOT_FOUND &&
                 error != ERROR_PATH_NOT_FOUND)) census_partial = 1;
            continue;
        }
        if (!cal_status_read(&status, source, active)) census_partial = 1;
        else {
            if (status.flags & (RDCH_ST_F_OVERFLOW | RDCH_ST_F_WITHHELD)) census_partial = 1;
            for (i = 0; i < status.count; ++i) {
                choices[count].source = source;
                choices[count++].row = status.rows[i];
            }
        }
        if (active == &handle) close_source(source, handle);
    }
    return count;
}

int cal_has_offer(void)
{
    struct cal_choice *rows = GlobalAlloc(GMEM_FIXED, CAL_MAX_CHOICES * sizeof *rows);
    unsigned i, count;
    if (!rows) return 0;
    count = census(rows, NULL);
    for (i = 0; i < count; ++i)
        if (cal_offered(&rows[i].row)) break;
    GlobalFree(rows);
    return i != count;
}

static int same_text(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

/* Reject a folded spelling before touching a binding. An absent matching
   subkey is allowed on the creation path. */
static int spelling(HKEY root, const char *binding, int required)
{
    DWORD i, length;
    LONG error;
    char name[256];
    int exact = 0;
    for (i = 0;; ++i) {
        length = sizeof name;
        error = RegEnumKeyExA(root, i, name, &length, NULL, NULL, NULL, NULL);
        if (error == ERROR_NO_MORE_ITEMS) return exact || !required;
        if (error == ERROR_MORE_DATA) return -1;
        if (error != ERROR_SUCCESS || length >= sizeof name) return -1;
        if (lstrcmpiA(name, binding) == 0) {
            if (!same_text(name, binding) || exact) return 0;
            exact = 1;
        }
    }
}

static int spelling_at(const char *path, const char *binding, REGSAM view)
{
    HKEY key;
    LONG error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | view, &key);
    int ok;
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return 1;
    if (error != ERROR_SUCCESS) return -1;
    ok = spelling(key, binding, 0);
    return RegCloseKey(key) == ERROR_SUCCESS ? ok : -1;
}

static int read_bound_fit(const char *root, const struct cal_identity *id,
                          struct rdch_cal_record *fit)
{
    HKEY parent, key;
    char path[512];
    BYTE bytes[RDCH_SEAL_BYTES];
    DWORD length = sizeof bytes, type;
    int ok = 0;

    if (lstrlenA(root) + sizeof "\\Calibration" > sizeof path)
        return 0;
    lstrcpyA(path, root);
    lstrcatA(path, "\\Calibration");
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ |
                      (id->store == CAL_STORE_SERIAL && rdch_winapi_real.native64() ? 0x100 : 0), &parent) != ERROR_SUCCESS)
        return 0;
    if (spelling(parent, id->binding, 1) == 1 &&
        RegOpenKeyExA(parent, id->binding, 0, KEY_QUERY_VALUE |
                      (id->store == CAL_STORE_SERIAL && rdch_winapi_real.native64() ? 0x100 : 0), &key) == ERROR_SUCCESS) {
        ok = RegQueryValueExA(key, "TouchCalData", NULL, &type, bytes, &length) == ERROR_SUCCESS &&
             type == REG_BINARY && rdch_cal_decode(fit, bytes, length, 1) == RDCH_SEAL_VALID &&
             fit->revision == id->revision && fit->mode == 2 && spelling(parent, id->binding, 1) == 1;
        if (!ok) {
            length = sizeof bytes;
            ok = RegQueryValueExA(key, "TouchCalBackup", NULL, &type, bytes, &length) == ERROR_SUCCESS &&
                 type == REG_BINARY && rdch_cal_decode(fit, bytes, length, 0) == RDCH_SEAL_VALID &&
                 fit->revision == id->revision && fit->mode == 2 && spelling(parent, id->binding, 1) == 1;
        }
        RegCloseKey(key);
    }
    RegCloseKey(parent);
    return ok;
}

struct query_value {
    enum rdch_bind_value state;
    rdch_u32 revision;
    DWORD size;
    BYTE bytes[RDCH_SEAL_BYTES];
};

static void query_value(HKEY binding, const char *name, int canonical,
                        struct query_value *out)
{
    DWORD type = 0;
    LONG error;
    enum rdch_bind_open read;

    cf_zero(out, sizeof(*out));
    out->size = sizeof(out->bytes);
    error = RegQueryValueExA(binding, name, NULL, &type, out->bytes, &out->size);
    read = error == ERROR_SUCCESS ? RDCH_BIND_OK : error == ERROR_MORE_DATA ?
           RDCH_BIND_OVERSIZE : error == ERROR_FILE_NOT_FOUND ? RDCH_BIND_MISSING : RDCH_BIND_ERROR;
    out->state = rdch_bind_classify(read, type == REG_BINARY, out->size,
                                   out->bytes, canonical, &out->revision);
}

static int query_pair(const char *root, const struct cal_identity *id,
                      struct query_value values[2])
{
    char path[512];
    HKEY parent, binding;
    LONG error;
    int ok, exact;
    REGSAM view = id->store == CAL_STORE_SERIAL && rdch_winapi_real.native64() ? 0x100 : 0;

    cf_zero(values, 2 * sizeof(*values));
    if (lstrlenA(root) + sizeof "\\Calibration" > sizeof(path))
        return 0;
    lstrcpyA(path, root);
    lstrcatA(path, "\\Calibration");
    error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | view, &parent);
    if (error != ERROR_SUCCESS)
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    exact = spelling(parent, id->binding, 1);
    ok = 0;
    if (exact == 1 &&
        RegOpenKeyExA(parent, id->binding, 0, KEY_QUERY_VALUE | view, &binding) == ERROR_SUCCESS) {
        query_value(binding, "TouchCalData", 1, &values[0]);
        query_value(binding, "TouchCalBackup", 0, &values[1]);
        ok = RegCloseKey(binding) == ERROR_SUCCESS && spelling(parent, id->binding, 1) == 1;
    } else if (exact == 0)
        ok = spelling(parent, id->binding, 0) == 1 && spelling(parent, id->binding, 1) == 0;
    return RegCloseKey(parent) == ERROR_SUCCESS && ok;
}

static int query_unchanged(const struct query_value a[2], const struct query_value b[2])
{
    unsigned i, j;
    for (i = 0; i < 2; ++i) {
        if (a[i].state != b[i].state)
            return 0;
        if (a[i].state != RDCH_BIND_V)
            continue;
        if (a[i].size != b[i].size)
            return 0;
        for (j = 0; j < a[i].size; ++j)
            if (a[i].bytes[j] != b[i].bytes[j])
                return 0;
    }
    return 1;
}

static enum cal_query_store hosted_publication(const char *binding, rdch_u32 revision, unsigned saved_size)
{
    char path[sizeof(CAL_SETUP_HOSTED_STATUS) + 193];
    rdch_u8 bytes[12];
    rdch_u32 boot = real_calrecord_hosted_boot();
    DWORD size = sizeof(bytes), type;
    HKEY key;
    LONG status;

    lstrcpyA(path, CAL_SETUP_HOSTED_STATUS "\\");
    lstrcatA(path, binding);
    if (!boot || RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return CAL_QUERY_STORE_PENDING;
    status = RegQueryValueExA(key, "Publication", NULL, &type, bytes, &size);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || type != REG_BINARY || boot != real_calrecord_hosted_boot())
        return CAL_QUERY_STORE_PENDING;
    return cal_setup_hosted_publication(boot, revision, bytes, size, saved_size);
}

static enum cal_query_store query_store(const char *root, const struct cal_identity *id,
    const struct cal_store_port *port, int hosted, rdch_u32 *revision)
{
    struct query_value a[2], b[2];
    struct rdch_cal_record fit;

    if (!query_pair(root, id, a) || !query_pair(root, id, b) ||
        !query_unchanged(a, b) || a[0].state == RDCH_BIND_U || a[1].state == RDCH_BIND_U)
        return CAL_QUERY_STORE_UNKNOWN;
    if (a[0].state != RDCH_BIND_V) {
        if (a[1].state == RDCH_BIND_V)
            return CAL_QUERY_STORE_RECOVERY;
        return a[0].state == RDCH_BIND_A && a[1].state == RDCH_BIND_A ?
               CAL_QUERY_STORE_EMPTY : CAL_QUERY_STORE_DAMAGED;
    }
    if (rdch_cal_decode(&fit, a[0].bytes, a[0].size, 1) != RDCH_SEAL_VALID)
        return CAL_QUERY_STORE_DAMAGED;
    if (!fit.mode || (port && !rdch_cal_matches_port(&fit, port->protocol, port->baud)))
        return CAL_QUERY_STORE_EMPTY;
    *revision = fit.revision;
    if (fit.revision == id->revision)
        return CAL_QUERY_STORE_USABLE;
    return hosted ? hosted_publication(id->binding, fit.revision, a[0].size) : CAL_QUERY_STORE_APPLY;
}

int cal_rotation_needed(enum cal_source source, const struct rdch_st_row *row)
{
    unsigned rotation = cal_display_rotation();
    struct cal_link link;
    struct cal_session session;
    struct rdch_cal_record record;
    const char *root;
    HANDLE handle;
    int needs = 0;

    if (rotation == RDCH_CAL_UNBOUND || !cal_offered(row)) return 0;
    handle = open_source(source, 1);
    if (handle == INVALID_HANDLE_VALUE) return 0;
    cal_device_link(&link, source, &handle);
    if (identity(&session, &link, row) == CAL_OK &&
        rdch_bind_parse(session.identity.binding, session.identity.binding_len) != RDCH_BIND_UNKNOWN) {
        root = registry_root(source, &session.identity);
        if (root && read_bound_fit(root, &session.identity, &record))
            needs = cal_needed(row, &record, rotation);
    }
    close_source(source, handle);
    return needs;
}

static int serial_rotation_needed(const struct cal_run *run)
{
    struct rdch_cal_record record;
    unsigned rotation = cal_display_rotation();

    return rotation != RDCH_CAL_UNBOUND &&
           read_bound_fit(run->root, &run->session.identity, &record) &&
           cal_needed(&run->selected.row, &record, rotation);
}

static int same_owner(const struct cal_choice *a, const struct cal_choice *b)
{
    return a->source == b->source && a->row.id == b->row.id &&
           a->row.generation == b->row.generation;
}

static int can_share(const struct cal_run *run, enum cal_source source)
{
    return source == run->selected.source ||
           (run->session.identity.store == CAL_STORE_9X && app.os.dwMinorVersion != 0 &&
            (source == CAL_VXD || source == CAL_USB));
}

static int scan_peers(struct cal_run *run)
{
    enum cal_source source;
    struct cal_choice row;
    struct cal_status status;
    struct cal_session fresh;
    struct cal_link link;
    HANDLE handle, *active;
    const char *root;
    DWORD error;
    unsigned i, j;
    int ok, selected_seen = 0;

    run->peer_count = 0;
    run->fit_required = 0;
    for (source = CAL_VXD; source < CAL_SOURCE_COUNT; ++source) {
        if (!can_share(run, source)) continue;
        if (source == run->selected.source) {
            active = run->session.link.ctx;
        } else {
            active = &handle;
            handle = open_source(source, 1);
            if (handle == INVALID_HANDLE_VALUE) {
                error = GetLastError();
                if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
                    continue;
                return 0;
            }
        }
        cal_device_link(&link, source, active);
        ok = cal_status_read(&status, source, active) && !(status.flags & RDCH_ST_F_OVERFLOW);
        for (i = 0; ok && i < status.count; ++i) {
            row.source = source;
            row.row = status.rows[i];
            if (!(row.row.state & RDCH_ST_S_PRESENT)) continue;
            if (same_owner(&row, &run->selected)) {
                if (row.row.kind == run->selected.row.kind) selected_seen = 1;
                if (row.row.fit_required) run->fit_required = 1;
                continue;
            }
            if (!(row.row.caps & (RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET))) continue;
            for (j = 0; j < run->peer_count && !same_owner(&row, &run->peer_rows[j]); ++j)
                ;
            if (j != run->peer_count) {
                if (row.row.fit_required) run->peer_rows[j].row.fit_required = 1;
                continue;
            }
            ok = identity(&fresh, &link, &row.row) == CAL_OK;
            if (!ok) break;
            if (!same_text(fresh.identity.binding, run->session.identity.binding))
                continue;
            root = registry_root(source, &fresh.identity);
            if (!root) {
                ok = 0;
                break;
            }
            if (!lstrcmpiA(root, run->root)) {
                run->peer_rows[j] = row;
                run->peer_revisions[j] = fresh.identity.revision;
                ++run->peer_count;
            }
        }
        if (source != run->selected.source) close_source(source, handle);
        if (!ok) return 0;
    }
    return selected_seen;
}

static REGSAM binding_view(const struct cal_run *run)
{
    return run->session.identity.store == CAL_STORE_SERIAL && rdch_winapi_real.native64() ?
           RDCH_REG_NATIVE64 : 0;
}

static int live_spelling(const struct cal_run *run)
{
    char path[512];
    unsigned n = lstrlenA(run->root);
    static const char suffix[] = "\\Calibration";
    if (n + sizeof suffix > sizeof path) return -1;
    CopyMemory(path, run->root, n);
    CopyMemory(path + n, suffix, sizeof suffix);
    return spelling_at(path, run->session.identity.binding, binding_view(run));
}

static enum cal_store_outcome check_binding(void *context)
{
    struct cal_run *run = context;
    int exact = live_spelling(run);
    if (!exact) run->key_conflict = 1;
    return exact < 0 ? CAL_STORE_UNAVAILABLE :
           exact ? CAL_STORE_OK : CAL_STORE_KEY_CONFLICT;
}

static enum cal_store_outcome create_binding(void *context, const char *path)
{
    struct cal_run *run = context;
    HKEY root = HKEY_LOCAL_MACHINE, key;
    DWORD disposition;
    LONG error;
    REGSAM view = binding_view(run);
    enum cal_store_outcome outcome = check_binding(context);

    if (outcome != CAL_STORE_OK)
        return outcome;
    if (run->session.identity.store != CAL_STORE_9X) {
        char prefix[512];
        unsigned n = lstrlenA(run->root);

        if (n >= sizeof prefix || (unsigned)lstrlenA(path) <= n || path[n] != '\\')
            return CAL_STORE_UNAVAILABLE;
        CopyMemory(prefix, path, n);
        prefix[n] = '\0';
        if (lstrcmpiA(prefix, run->root))
            return CAL_STORE_UNAVAILABLE;

        /* Anchor creation at the installed root so a missing Parameters
         * key never gets created as an intermediate component. */
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, run->root, 0, KEY_CREATE_SUB_KEY | view,
                          &root) != ERROR_SUCCESS)
            return CAL_STORE_UNAVAILABLE;
        path += n + 1;
    }
    error = RegCreateKeyExA(root, path, 0, NULL, REG_OPTION_NON_VOLATILE,
                            KEY_QUERY_VALUE | view, NULL, &key, &disposition);
    if (root != HKEY_LOCAL_MACHINE && RegCloseKey(root) != ERROR_SUCCESS) {
        if (error == ERROR_SUCCESS) RegCloseKey(key);
        return CAL_STORE_UNCONFIRMED;
    }
    if (error != ERROR_SUCCESS)
        return CAL_STORE_UNAVAILABLE;
    if (RegCloseKey(key) != ERROR_SUCCESS)
        return CAL_STORE_UNCONFIRMED;
    outcome = check_binding(context);
    if (outcome != CAL_STORE_OK)
        return outcome;
    return disposition == REG_CREATED_NEW_KEY ? CAL_STORE_OK : CAL_STORE_STALE;
}

static enum rdch_reg_auth live_identity(void *context, const char *binding, rdch_u32 *revision)
{
    struct cal_run *run = context;
    struct cal_session fresh;
    const char *root;
    rdch_u32 next;

    if (check_binding(run) != CAL_STORE_OK)
        return RDCH_REG_AUTH_UNKNOWN;
    run->result = identity(&fresh, &run->session.link, &run->selected.row);
    if (run->result != CAL_OK) return RDCH_REG_AUTH_DENIED;
    root = registry_root(run->selected.source, &fresh.identity);
    if (fresh.identity.store != run->session.identity.store ||
        !root || lstrcmpiA(root, run->root) || !same_text(binding, fresh.identity.binding) ||
        (run->require_revision && fresh.identity.revision != run->session.identity.revision)) {
        run->result = CAL_STALE;
        return RDCH_REG_AUTH_DENIED;
    }
    run->selected_revision = fresh.identity.revision;
    if (!scan_peers(run) ||
        !rdch_revision_next(run->peer_revisions, run->peer_count, fresh.identity.revision, &next))
        return RDCH_REG_AUTH_UNKNOWN;
    *revision = next == 1 ? (rdch_u32)0xffffffffUL : next - 1;
    if (next == 1 && fresh.identity.revision != *revision) {
        unsigned i;
        for (i = 0; i < run->peer_count && run->peer_revisions[i] != *revision; ++i)
            ;
        if (i == run->peer_count) *revision = 0;
    }
    return RDCH_REG_AUTH_OK;
}

static void pointer_census(struct cal_run *, const struct cal_choice *, unsigned);

static enum rdch_reg_auth authorize(void *context, unsigned flag, const rdch_u8 *bytes,
                                    rdch_u32 *token)
{
    struct cal_run *run = context;
    struct rdch_cal_record record;
    unsigned i;

    if (check_binding(run) != CAL_STORE_OK) return RDCH_REG_AUTH_UNKNOWN;
    if (rdch_cal_decode(&record, bytes, RDCH_CAL_BYTES, 1) != RDCH_SEAL_VALID)
        return RDCH_REG_AUTH_DENIED;
    if (run->selected_revision &&
        rdch_revision_compare(record.revision, run->selected_revision) != 1)
        return RDCH_REG_AUTH_UNKNOWN;
    for (i = 0; i < run->peer_count; ++i) {
        rdch_u32 live = run->peer_revisions[i];
        if (live && !(flag == RDCH_CAP_REAPPLY && record.revision == live) &&
            rdch_revision_compare(record.revision, live) != 1)
            return RDCH_REG_AUTH_UNKNOWN;
    }
    if (!record.points &&
        (flag == RDCH_CAP_RESET || flag == RDCH_CAP_REPAIR || flag == RDCH_CAP_REAPPLY)) {
        struct cal_choice *rows = GlobalAlloc(GMEM_FIXED, CAL_MAX_CHOICES * sizeof *rows);
        unsigned count;
        int required = run->fit_required;
        if (!rows) return RDCH_REG_AUTH_UNKNOWN;
        count = census(rows, NULL);
        for (i = 0; i < run->peer_count; ++i)
            if (run->peer_rows[i].row.fit_required) required = 1;
        pointer_census(run, rows, count);
        GlobalFree(rows);
        if (required) {
            if (!run->other_pointer) {
                run->needs_pointer = 1;
                run->result = CAL_REFUSED;
                return RDCH_REG_AUTH_DENIED;
            }
            if (flag != RDCH_CAP_RESET && !run->blank_confirmed) {
                run->confirm_blank = 1;
                return RDCH_REG_AUTH_DENIED;
            }
        }
    }
    run->started = 1;
    run->result = cal_session_save(&run->session, &record, record.revision,
                                   (enum rdch_cap_save)flag, run->check_id);
    if (run->result != CAL_OK) return RDCH_REG_AUTH_DENIED;
    *token = run->session.write;
    return RDCH_REG_AUTH_OK;
}

static void end(void *context, rdch_u32 token)
{
    struct cal_run *run = context;
    if (run->session.write == token) cal_session_end(&run->session);
}

static void end_capture(void *context)
{
    struct cal_run *run = context;
    if (run->session.lease) cal_session_end(&run->session);
}

static const char *setup_root(enum cal_source source, const struct cal_identity *id)
{
    const char *hosted = cal_hosted_root(NULL, 1);
    const char *root = registry_root(source, id);

    if (source == CAL_USB && !app.vxd && app.os.dwMajorVersion < 5)
        return id->store == CAL_STORE_HOSTED && root && !lstrcmpiA(root, hosted) ? hosted : NULL;
    return id->store == CAL_STORE_HOSTED ? NULL : root;
}

static int serial_port(void *context, const struct rdch_ini *ini, struct cal_store_port *port)
{
    struct cal_run *run = context;
    char config[128];
    HKEY key;
    int read;
    REGSAM view = run->selected.source == CAL_SERIAL && rdch_winapi_real.native64() ? 0x100 : 0;

    if (ini || RegOpenKeyExA(HKEY_LOCAL_MACHINE, run->root, 0,
                             KEY_QUERY_VALUE | view, &key) != ERROR_SUCCESS)
        return 0;
    read = cf_reg_text(key, "SerialTouch", config, sizeof config);
    RegCloseKey(key);
    return read && cal_setup_serial_port_of(config, run->session.identity.binding, port);
}

static int setup_serial_port(struct cal_run *run, const char *setting, struct cal_store_port *port)
{
    struct cal_store_port installed;

    return cal_setup_serial_port_of(setting, run->session.identity.binding, &installed) &&
           serial_port(run, NULL, port) &&
           port->protocol == installed.protocol && port->baud == installed.baud;
}

struct setup_choices {
    char bindings[CAL_MAX_CHOICES][193];
    char first_hosted[193];
    const char *serial;
};

/* The family supplies the installed producer mask. A restart mask
 * requires authoritative deferred publication evidence for that source. */
static int serial_undetected(enum cal_source source, const struct rdch_st_row *row)
{
    return cal_serial_undetected(row, source == CAL_SERIAL || source == CAL_TSER) &&
           (source == CAL_SERIAL || source == CAL_TSER || source == CAL_VXD);
}

static int observe_setup(unsigned source_mask, unsigned hosted_mask,
                         struct cal_choice *offer, unsigned *offered,
                         struct setup_choices *choices, int ordinary)
{
    struct query_census {
        struct {
            char root[260], binding[193];
            rdch_u32 revision;
            enum cal_query_store store;
        } locators[CAL_MAX_CHOICES];
        enum cal_source sources[CAL_MAX_CHOICES];
        struct rdch_st_row rows[CAL_MAX_CHOICES];
        struct cal_query_row observations[CAL_MAX_CHOICES];
        struct cal_run route;
    } *census;
    struct cal_status status;
    struct cal_link link;
    struct cal_store_port port;
    const struct cal_store_port *config;
    enum cal_source source;
    unsigned count = 0, i, group, peer;
    HANDLE handle;
    enum cal_exit result;

    choices->first_hosted[0] = 0;
    if (!source_mask)
        return CAL_SKIP;
    census = (struct query_census *)GlobalAlloc(GMEM_FIXED, sizeof(*census));
    if (!census)
        return CAL_FAIL;
    for (source = CAL_VXD; source < CAL_SOURCE_COUNT; ++source) {
        if (!(source_mask & (1U << source)))
            continue;
        handle = open_source(source, 1);
        if (handle == INVALID_HANDLE_VALUE) {
            result = CAL_UNAVAILABLE_EXIT;
            goto done;
        }
        result = CAL_FAIL;
        if (!cal_status_read(&status, source, &handle) ||
            (status.flags & (RDCH_ST_F_OVERFLOW | RDCH_ST_F_WITHHELD)))
            goto close;
        cal_device_link(&link, source, &handle);
        for (i = 0; i < status.count; ++i) {
            const struct rdch_st_row *row = &status.rows[i];
            if (!row->fit_required || !(row->state & RDCH_ST_S_PRESENT) ||
                (row->state & RDCH_ST_S_NATIVE) ||
                (row->kind != RDCH_ST_KIND_SCREEN && row->kind != RDCH_ST_KIND_PEN) ||
                (row->caps & RDCH_ST_CAP_OPTIONAL_FIT) ||
                (row->caps & (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE)) !=
                             (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE))
                continue;
            {
                enum cal_result known = identity(&census->route.session, &link, row);

                if (known == CAL_REFUSED && serial_undetected(source, row)) {
                    /* No binding and so no record yet: it needs calibration. */
                    census->locators[count].root[0] = census->locators[count].binding[0] = 0;
                    census->locators[count].revision = 0;
                    census->locators[count].store = CAL_QUERY_STORE_EMPTY;
                    group = count;
                    goto observed;
                }
                if (known != CAL_OK)
                    goto close;
            }
            census->route.selected.source = source;
            census->route.root = setup_root(source, &census->route.session.identity);
            if (!census->route.root)
                goto close;
            config = NULL;
            if (source == CAL_SERIAL || source == CAL_TSER) {
                if (!setup_serial_port(&census->route, choices->serial, &port))
                    goto close;
                config = &port;
            }
            for (group = 0; group < count; ++group)
                if (!lstrcmpiA(census->locators[group].root, census->route.root) &&
                    same_text(census->locators[group].binding, census->route.session.identity.binding))
                    break;
            if ((hosted_mask & (1U << source)) && !choices->first_hosted[0])
                lstrcpyA(choices->first_hosted, census->route.session.identity.binding);
            if (group == count) {
                lstrcpyA(census->locators[group].root, census->route.root);
                lstrcpyA(census->locators[group].binding, census->route.session.identity.binding);
                census->locators[group].revision = 0;
                census->locators[group].store = query_store(census->route.root, &census->route.session.identity,
                    config, (hosted_mask & (1U << source)) != 0, &census->locators[group].revision);
            } else if (census->locators[group].revision &&
                       census->locators[group].revision == census->route.session.identity.revision) {
                census->locators[group].store = CAL_QUERY_STORE_USABLE;
                for (peer = group; peer < count; ++peer)
                    if (census->observations[peer].group == group + 1)
                        census->observations[peer].store = CAL_QUERY_STORE_USABLE;
            }
            if (group != count)
                census->locators[count].root[0] = 0;
observed:
            census->sources[count] = source;
            census->rows[count] = *row;
            census->observations[count].status = &census->rows[count];
            census->observations[count].group = group + 1;
            census->observations[count].in_scope = census->observations[count].qualified = 1;
            census->observations[count].configured_serial = config != NULL && !ordinary;
            census->observations[count].store = census->locators[group].store;
            ++count;
        }
        result = CAL_DONE;
close:
        close_source(source, handle);
        if (result != CAL_DONE)
            goto done;
    }
    result = cal_query_result(census->observations, count, 1, 1);
    if (offer && result == CAL_DONE) {
        for (i = 0; i < count; ++i) {
            if (!cal_query_offer_row(census->observations, count, i))
                continue;
            group = census->observations[i].group - 1;
            offer[*offered].source = census->sources[i];
            offer[*offered].row = census->rows[i];
            lstrcpyA(choices->bindings[*offered], census->locators[group].binding);
            ++*offered;
        }
    }
done:
    GlobalFree(census);
    return result;
}

static int box(const char *message, UINT style)
{
    ++shown;
    return MessageBoxA(NULL, message, CAL_TITLE, style | MB_SETFOREGROUND);
}

/* On Windows 7 a screen can be Windows' own to read, with its own calibration. */
static const char *no_calibration(void)
{
    DWORD v = GetVersion();
    return LOBYTE(LOWORD(v)) == 6 && HIBYTE(LOWORD(v)) >= 1 ?
           "Calibration is unavailable for this touch screen. If Windows reads it as a touch screen, calibrate it in "
           "Control Panel, Tablet PC Settings." :
           "Calibration is unavailable for this touch screen.";
}

static void pointer_census(struct cal_run *run, const struct cal_choice *rows, unsigned count)
{
    unsigned i;
    run->other_pointer = 0;
    for (i = 0; i < count; ++i) {
        const struct cal_choice *r = &rows[i];
        const char *root = NULL;
        struct cal_session peer;
        struct cal_link link;
        HANDLE handle;
        if (!(r->row.state & RDCH_ST_S_PRESENT) ||
            same_owner(r, &run->selected))
            continue;
        if (r->row.kind == RDCH_ST_KIND_SCREEN || r->row.kind == RDCH_ST_KIND_PEN) {
            handle = open_source(r->source, 1);
            if (handle != INVALID_HANDLE_VALUE) {
                cal_device_link(&link, r->source, &handle);
                if (identity(&peer, &link, &r->row) == CAL_OK)
                    root = registry_root(r->source, &peer.identity);
                close_source(r->source, handle);
            }
            if (root && !lstrcmpiA(root, run->root) &&
                same_text(peer.identity.binding, run->session.identity.binding)) {
                continue;
            }
        }
        /* A stick keeps delivering like a pad (record 0013, section 14.1). */
        if ((r->row.state & RDCH_ST_S_ENABLED) &&
            (r->row.kind == RDCH_ST_KIND_PAD || r->row.kind == RDCH_ST_KIND_STICK ||
             root || (r->row.state & RDCH_ST_S_NATIVE)))
            run->other_pointer = 1;
    }
}

static void options(struct cal_options *opts, struct cal_store *store,
                    const struct cal_store_snapshot *baseline)
{
    struct rdch_cal_record prior;
    HKEY key;
    DWORD value;
    cf_zero(opts, sizeof *opts);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, store->location.registry_root, 0,
                     KEY_QUERY_VALUE | (store->kind == CAL_STORE_SERIAL &&
                         rdch_winapi_real.native64() ? 0x100 : 0), &key) == ERROR_SUCCESS) {
        if (cf_dword(key, "TouchCalHold", &value) == ERROR_SUCCESS && value >= 100 && value <= 2000)
            opts->hold_ms = value;
        if (cf_dword(key, "TouchCalTimeout", &value) == ERROR_SUCCESS && value >= 5 && value <= 30)
            opts->target_seconds = value;
        RegCloseKey(key);
    }
    opts->tuple = store->tuple;
    if (store->serial) {
        opts->protocol = (rdch_u16)baseline->port.protocol;
        if (baseline->present && rdch_cal_decode(&prior, baseline->record, RDCH_CAL_BYTES, 1) ==
                RDCH_SEAL_VALID && prior.verified == baseline->port.baud &&
                prior.protocol == opts->protocol)
            opts->verified = prior.verified;
    }
}

static int capture(struct cal_run *run, struct cal_store *store,
                   const struct cal_store_snapshot *baseline,
                   enum cal_store_outcome *outcome)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    struct cal_options opts;
    struct rdch_cal_record record;
    enum cal_key key;

    options(&opts, store, baseline);
    if (!cal_window_open(&view, &ui, &clock)) {
        box("Calibration cannot use this video mode.", MB_OK);
        return CAL_FAIL;
    }
    ++shown;
    key = cal_window_ready(&view, 0);
    while (key != CAL_KEY_CANCEL) {
        run->result = cal_session_capture(&run->session, &clock, &ui, &opts, &record);
        if (run->session.begin_attempted) run->started = 1;
        if (run->result == CAL_PREVIEW_RETRY) continue;
        if (run->result != CAL_RETRY_OR_CANCEL) break;
        key = cal_window_ready(&view, 1);
    }
    if (key == CAL_KEY_CANCEL) run->result = view.changed ? CAL_DISPLAY_CHANGED : CAL_CANCELLED;
    if (run->result == CAL_OK) *outcome = cal_store_commit(store, &record, baseline);
    end_capture(run);
    cal_window_close(&view);
    if (*outcome == CAL_STORE_STALE && run->result == CAL_OK) run->result = CAL_STALE;
    if (run->result == CAL_CANCELLED) return CAL_CANCEL;
    return *outcome == CAL_STORE_OK && run->result == CAL_OK ? CAL_DONE : CAL_FAIL;
}

static int store_ok(enum cal_store_outcome outcome)
{
    return outcome == CAL_STORE_OK || outcome == CAL_STORE_RESTORED_FROM_BACKUP;
}

struct cal_publish_context {
    struct cal_run *run;
    struct cal_store *store;
    const struct cal_store_snapshot *baseline;
};

static enum cal_result apply_peers(void *context)
{
    struct cal_publish_context *publish = context;
    struct cal_run *run = publish->run;
    struct cal_store *store = publish->store;
    struct rdch_cal_record record;
    struct cal_session fresh;
    struct cal_link link;
    HANDLE handle;
    const char *root;
    enum cal_result result, overall = CAL_OK;
    unsigned i;

    if (!store->attempted_valid ||
        rdch_cal_decode(&record, store->attempted.record, RDCH_CAL_BYTES, 1) != RDCH_SEAL_VALID)
        return CAL_INVALID;
    for (i = 0; i < run->peer_count; ++i) {
        const struct cal_choice *peer = &run->peer_rows[i];
        if (!record.points && peer->row.fit_required) {
            struct cal_choice *rows = GlobalAlloc(GMEM_FIXED, CAL_MAX_CHOICES * sizeof *rows);
            unsigned count;
            if (!rows) return CAL_INVALID;
            count = census(rows, NULL);
            pointer_census(run, rows, count);
            GlobalFree(rows);
        }
        if (!cal_store_confirm_apply(store) || live_spelling(run) != 1)
            return CAL_INVALID;
        handle = open_source(peer->source, 1);
        if (handle == INVALID_HANDLE_VALUE) return CAL_UNAUTHORIZED;
        cal_device_link(&link, peer->source, &handle);
        result = identity(&fresh, &link, &peer->row);
        if (result == CAL_OK) {
            root = registry_root(peer->source, &fresh.identity);
            if (!root || lstrcmpiA(root, run->root) ||
                !same_text(fresh.identity.binding, store->binding)) {
                result = CAL_STALE;
            } else if (fresh.identity.revision != record.revision) {
                if (fresh.identity.revision &&
                    rdch_revision_compare(record.revision, fresh.identity.revision) != 1) {
                    result = CAL_STALE;
                } else if (!record.points && peer->row.fit_required && !run->other_pointer) {
                    result = CAL_REFUSED;
                } else {
                    result = cal_session_save(&fresh, &record, record.revision, RDCH_CAP_REAPPLY, 0);
                    if (result == CAL_OK) {
                        if (!cal_store_confirm_apply(store) || live_spelling(run) != 1) {
                            cal_session_end(&fresh);
                            close_source(peer->source, handle);
                            return CAL_INVALID;
                        }
                        result = cal_session_apply(&fresh);
                    }
                    cal_session_end(&fresh);
                }
            }
        }
        close_source(peer->source, handle);
        if (result != CAL_OK && (overall == CAL_OK || overall == CAL_DEFERRED))
            overall = result;
    }
    return overall;
}

static enum cal_store_readback target_readback(void *context)
{
    struct cal_publish_context *publish = context;
    return cal_store_classify_readback(publish->store, publish->baseline);
}

static enum cal_store_outcome pending_apply(struct cal_run *run, struct cal_store *store,
                                            const struct cal_store_snapshot *baseline)
{
    struct cal_store_snapshot current;
    enum cal_store_outcome outcome;
    rdch_u32 revision;

    outcome = cal_store_snapshot(store, &current, CAL_SNAPSHOT_KEEP);
    if (outcome != CAL_STORE_OK) return outcome;
    if (live_identity(run, current.binding, &revision) != RDCH_REG_AUTH_OK)
        return CAL_STORE_UNCONFIRMED;
    if (rdch_revision_compare(baseline->revision, run->selected_revision) != 1)
        return CAL_STORE_STALE;
    return cal_store_reapply(store, baseline);
}

static rdch_u32 stream_clock(void *unused)
{
    (void)unused;
    return GetTickCount();
}

static const char stream_text[] = "Touch and move on the screen to check the serial stream.";

static void stream_sleep(void *unused, rdch_u32 delay)
{
    MSG message;

    (void)unused;
    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&message);
    Sleep(delay);
}

static int stream_cancel(void)
{
    return (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
}

/* The stream check with its instruction left on the screen while it waits. */
static enum cal_result watch_stream(struct cal_run *run, rdch_u32 *check, int *verified)
{
    enum cal_result result;
    struct cal_clock clock;
    /* The icon grows with the display scale, as the caption and text do. */
    int scale = GetSystemMetrics(SM_CXICON), width, height;
    HWND note;
    RECT inside;

    clock.ctx = NULL;
    clock.now_ms = stream_clock;
    clock.sleep_ms = stream_sleep;
    if (scale < 32) scale = 32;
    width = 420 * scale / 32;
    height = 100 * scale / 32;
    note = CreateWindowExA(WS_EX_TOPMOST, "STATIC", CAL_TITLE,
                           WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_VISIBLE,
                           (GetSystemMetrics(SM_CXSCREEN) - width) / 2,
                           (GetSystemMetrics(SM_CYSCREEN) - height) / 2, width, height,
                           NULL, NULL, app.instance, NULL);
    if (note) {
        GetClientRect(note, &inside);
        /* The whole client area: the parent is a static too and would draw
         * its title there. */
        CreateWindowExA(0, "STATIC", stream_text, WS_CHILD | WS_VISIBLE | SS_CENTER,
                        0, 0, inside.right, inside.bottom, note, NULL, app.instance, NULL);
        SetForegroundWindow(note);
        UpdateWindow(note);
    }
    result = cal_session_stream(&run->session, &clock, stream_cancel, check, verified);
    if (note) DestroyWindow(note);
    return result;
}

static int verify_serial(struct cal_run *run, struct cal_store *store,
                         const struct cal_store_snapshot *baseline,
                         enum cal_store_outcome *outcome, int *verified)
{
    struct rdch_cal_record record;

    if (run->detected_check) {
        /* Record 0013, section 5.4: the completed check is the one saved. */
        /* Kept until the store takes it, so a busy store retries with it. */
        run->check_id = run->detected_check;
        run->result = CAL_OK;
        *verified = 1;
    } else {
        if (box(stream_text, MB_OKCANCEL) != IDOK)
            return CAL_CANCEL;
        run->started = 1;
        run->result = watch_stream(run, &run->check_id, verified);
        if (run->result == CAL_STREAM_LOST) {
            box("Calibration is unavailable for this touch screen.", MB_OK);
            run->reported = 1;
        }
        if (run->result != CAL_OK)
            return run->result == CAL_CANCELLED ? CAL_CANCEL : CAL_FAIL;
    }
    cal_stream_record(&record, store->tuple, baseline->port.protocol,
                      *verified ? baseline->port.baud : 0);
    *outcome = cal_store_verify(store, &record, baseline);
    run->check_id = 0;
    if (store_ok(*outcome) && (!store->token || !store->attempted_valid))
        *outcome = CAL_STORE_UNCONFIRMED;
    if (store_ok(*outcome)) run->detected_check = 0;
    return store_ok(*outcome) ? CAL_DONE : CAL_FAIL;
}

/* The controller is on auto and nothing has been detected: a stream check
 * makes the producer name it. CAL_DONE leaves the identity read. */
static int detect_serial(struct cal_run *run, const struct cal_link *link)
{
    rdch_u32 check;
    int verified;

    if (box(stream_text, MB_OKCANCEL) != IDOK)
        return CAL_CANCEL;
    run->started = 1;
    run->result = watch_stream(run, &check, &verified);
    if (run->result == CAL_CANCELLED)
        return CAL_CANCEL;
    if (run->result == CAL_SERIAL_PORT_BUSY) {
        box("The serial port is in use. Try again.", MB_OK);
        run->reported = 1;
        return CAL_FAIL;
    }
    /* Refused or stale: the producer found the controller or verified the
       stream on its own meanwhile, which the identity then says. */
    if (run->result == CAL_OK || run->result == CAL_REFUSED || run->result == CAL_STALE) {
        run->result = identity(&run->session, link, &run->selected.row);
        /* The caller handles every other identity result. */
        if (run->result != CAL_REFUSED) {
            if (verified) run->detected_check = check;
            return CAL_DONE;
        }
        /* Still no controller: without a frame there is nothing to save.
           No frames is said only of a check that ran. */
        box(verified || !check ? "Calibration is unavailable for this touch screen." :
            "No valid frames.", MB_OK);
        run->reported = 1;
        return CAL_FAIL;
    }
    box("Calibration is unavailable for this touch screen.", MB_OK);
    run->reported = 1;
    return CAL_FAIL;
}

static int transact(struct cal_run *run, enum cal_command command, int verify_only)
{
    struct transaction_work {
        struct cal_store store;
        struct cal_store_snapshot baseline;
    } *work;
    struct cal_store *store;
    struct cal_store_snapshot *baseline;
    struct cal_store_location location;
    enum cal_store_outcome outcome;
    struct cal_publish_context publish;
    enum cal_result applied = CAL_OK;
    struct cal_publication publication = {CAL_DONE, NULL};
    rdch_u32 revision;
    int result = CAL_DONE;
    int restored = 0, resume_after_restore = 0, verified = -1;
    struct cal_options serial_options;

    work = GlobalAlloc(GMEM_FIXED, sizeof *work);
    if (!work) return CAL_FAIL;
    store = &work->store;
    baseline = &work->baseline;
    cf_zero(&location, sizeof location);
    location.registry_root = run->root;
    location.identity = live_identity;
    location.authorize = authorize;
    location.end = end;
    location.port = serial_port;
    location.context = run;
    location.check_binding = check_binding;
    location.end_capture = end_capture;
    location.create_binding = create_binding;
    outcome = cal_store_open(store, run->session.identity.binding,
                             (enum cal_store_kind)run->session.identity.store,
                             run->session.identity.registry_path, &rdch_winapi_real,
                             &location, NULL, NULL);
    if (outcome != CAL_STORE_OK) goto finish;
    if (command == CAL_CMD_REPAIR) {
        outcome = cal_store_repair(store, run->session.identity.binding);
        restored = outcome == CAL_STORE_RESTORED_FROM_BACKUP;
        if (store_ok(outcome) && !store->token) {
            /* Clean canonical may be durable from an earlier interrupted Apply. */
            outcome = cal_store_snapshot(store, baseline, CAL_SNAPSHOT_RECOVER);
            if (store_ok(outcome) && !store->token && baseline->present && baseline->sealed) {
                if (live_identity(run, baseline->binding, &revision) != RDCH_REG_AUTH_OK) {
                    outcome = CAL_STORE_UNCONFIRMED;
                } else if (baseline->revision == run->selected_revision) {
                    store->attempted = *baseline;
                    store->attempted_valid = 1;
                } else if (rdch_revision_compare(baseline->revision, run->selected_revision) == 1) {
                    run->repair_changed = 1;
                    outcome = cal_store_reapply(store, baseline);
                } else {
                    outcome = CAL_STORE_UNCONFIRMED;
                }
            }
        }
        run->repair_changed |= (int)store->changed;
    } else {
        outcome = cal_store_snapshot(store, baseline, run->require_revision ?
                                     CAL_SNAPSHOT_KEEP : CAL_SNAPSHOT_RECOVER);
        restored = outcome == CAL_STORE_RESTORED_FROM_BACKUP;
        resume_after_restore = restored && store->token;
        if (store_ok(outcome) && !store->token) {
            if (cal_store_release(store) != CAL_STORE_OK) {
                result = CAL_FAIL;
                goto done;
            }
            run->require_revision = 1;
            if (command == CAL_CMD_RESET)
                outcome = cal_store_reset(store, baseline);
            else if (!verify_only && baseline->present && baseline->sealed &&
                     rdch_revision_compare(baseline->revision, run->session.identity.revision) == 1 &&
                     box("Apply saved calibration", MB_YESNO) == IDYES)
                outcome = pending_apply(run, store, baseline);
            else {
                options(&serial_options, store, baseline);
                if (store->serial && !serial_options.verified && (!verify_only || baseline->present))
                    result = verify_serial(run, store, baseline, &outcome, &verified);
                else if (!verify_only)
                    result = capture(run, store, baseline, &outcome);
            }
        }
    }
    if (!store_ok(outcome) && result != CAL_CANCEL) result = CAL_FAIL;
    if (outcome == CAL_STORE_STALE && run->result == CAL_OK) run->result = CAL_STALE;
    if (result == CAL_DONE && store->attempted_valid) {
        if (check_binding(run) != CAL_STORE_OK || !cal_store_confirm_apply(store)) {
            outcome = CAL_STORE_UNCONFIRMED;
            applied = CAL_INVALID;
        } else if (store->token) {
            applied = cal_session_apply(&run->session);
        }
        publish.run = run;
        publish.store = store;
        publish.baseline = command == CAL_CMD_REPAIR ? NULL : baseline;
        publication = cal_publish(applied, &outcome, apply_peers, target_readback, &publish);
        run->publication_failed = publication.exit_code == CAL_FAIL;
        if (run->publication_failed) run->result = applied;
        result = publication.exit_code;
    }
    if (cal_store_release(store) != CAL_STORE_OK) result = CAL_FAIL;
    cal_session_end(&run->session);

finish:
    if (run->result == CAL_DISPLAY_CHANGED || run->confirm_blank) {
        result = CAL_FAIL;
        goto done;
    }
    if (run->key_conflict || outcome == CAL_STORE_KEY_CONFLICT) {
        box("Calibration store damaged. Run the matching Setup and choose Repair.", MB_OK);
        run->reported = 1;
        result = CAL_FAIL;
        goto done;
    }
    if (outcome == CAL_STORE_UNAVAILABLE) {
        box(app.vxd ? "Calibration store unavailable. Restart Windows and try again." :
            "Calibration store unavailable. Restart the computer and try again.", MB_OK);
        run->reported = 1;
        result = cal_unavailable_exit(run->started);
        goto done;
    }
    if (result == CAL_FAIL && outcome == CAL_STORE_UNCONFIRMED && !publication.message &&
        run->result != CAL_BUSY) {
        box("Calibration save could not be confirmed.", MB_OK);
        run->reported = 1;
    }
    if (publication.message) box(publication.message, MB_OK);
    if ((result == CAL_DONE || result == CAL_RESTART) && restored)
        box("Calibration restored from backup.", MB_OK);
    if (result == CAL_RESTART) box(app.vxd ? "Restart Windows" : "Restart the computer", MB_OK);
    if (result == CAL_FAIL && outcome == CAL_STORE_BUSY) run->gate_busy = 1;
    if (result == CAL_FAIL && outcome == CAL_STORE_DAMAGED && command != CAL_CMD_REPAIR) {
        run->reported = 1;
#ifdef CAL_NT31
        box("Calibration store damaged. Run RDCHCFN /REPAIR.", MB_OK);
#else
        box("Calibration store damaged. Run RDCHCF32 /REPAIR.", MB_OK);
#endif
    }
    if (result == CAL_DONE && verified == 0) {
        box("No valid frames.", MB_OK);
        run->reported = 1;
        result = CAL_FAIL;
        goto done;
    }
    if (result == CAL_DONE && (resume_after_restore ||
        (verified == 1 && !verify_only) || (command == CAL_CMD_REPAIR && store->serial))) {
        struct cal_session fresh;
        run->result = identity(&fresh, &run->session.link, &run->selected.row);
        if (run->result != CAL_OK) {
            result = CAL_FAIL;
            goto done;
        }
        if (fresh.identity.store != run->session.identity.store ||
            !same_text(fresh.identity.binding, run->session.identity.binding) ||
            (store->attempted_valid && fresh.identity.revision != store->attempted.revision) ||
            !registry_root(run->selected.source, &fresh.identity) ||
            lstrcmpiA(registry_root(run->selected.source, &fresh.identity), run->root)) {
            run->result = CAL_STALE;
            result = CAL_FAIL;
            goto done;
        }
        run->session.identity.revision = fresh.identity.revision;
        run->require_revision = 1;
        /* A check made before this write belongs to the old revision. */
        run->detected_check = 0;
        GlobalFree(work);
        if (command == CAL_CMD_REPAIR)
            return transact(run, CAL_CMD_CAPTURE, 1);
        return transact(run, command, verify_only);
    }
done:
    GlobalFree(work);
    return result;
}

#ifndef CAL_NT31
typedef BOOL (WINAPI *cal_execute_fn)(SHELLEXECUTEINFOA *);

static int elevate(const struct cal_args *args, HANDLE *child)
{
    HWND owner;
    BOOL started;
    DWORD failure;
    HANDLE token;
    DWORD state = 0, size, exit_code;
    HMODULE shell;
    cal_execute_fn execute;
    SHELLEXECUTEINFOA launch;
    char path[MAX_PATH];
    DWORD n;

    if (app.vxd || app.os.dwMajorVersion < 6) return -1;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return CAL_FAIL;
    /* TOKEN_INFORMATION_CLASS TokenElevation (Vista). */
    n = GetTokenInformation(token, (TOKEN_INFORMATION_CLASS)20, &state, sizeof state, &size);
    CloseHandle(token);
    if (!n) return CAL_FAIL;
    if (state) return -1;
    if (args->elevated) {
        box("Access denied", MB_OK);
        return CAL_UNAVAILABLE_EXIT;
    }
    n = GetModuleFileNameA(NULL, path, sizeof path);
    if (!n || n >= sizeof path) return CAL_FAIL;
    shell = LoadLibraryA("SHELL32.DLL");
    if (!shell) return CAL_FAIL;
    execute = (cal_execute_fn)GetProcAddress(shell, "ShellExecuteExA");
    cf_zero(&launch, sizeof launch);
    launch.cbSize = sizeof launch;
    launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    launch.lpVerb = "runas";
    launch.lpFile = path;
    launch.lpParameters = args->command == CAL_CMD_REPAIR ? "/REPAIR /ELEVATED" :
                          args->command == CAL_CMD_RESET ? "/RESET /ELEVATED" :
                          args->setup ? "/CALIBRATE /ELEVATED /SETUP" : "/CALIBRATE /ELEVATED";
    launch.nShow = SW_SHOWNORMAL;
    /* A program with no window gets its elevation question as a button on
     * the task bar, and this one would wait for it without a sign. */
    owner = CreateWindowExA(WS_EX_TOOLWINDOW, "STATIC", CAL_TITLE, WS_POPUP | WS_VISIBLE,
                            0, 0, 0, 0, NULL, NULL, app.instance, NULL);
    if (owner) SetForegroundWindow(owner);
    launch.hwnd = owner;
    started = execute && execute(&launch);
    failure = started ? 0 : GetLastError();
    if (owner) DestroyWindow(owner);
    if (!started) {
        exit_code = execute && failure == ERROR_CANCELLED ? CAL_CANCEL : CAL_FAIL;
    } else if (!launch.hProcess) {
        exit_code = CAL_FAIL;
    } else if (child) {
        *child = launch.hProcess;
        exit_code = CAL_DONE;
    } else {
        if (WaitForSingleObject(launch.hProcess, INFINITE) != WAIT_OBJECT_0 ||
            !GetExitCodeProcess(launch.hProcess, &exit_code) || exit_code > CAL_ALREADY_USABLE)
            exit_code = CAL_FAIL;
        else
            ++shown; /* the elevated run has told the person */
        CloseHandle(launch.hProcess);
    }
    FreeLibrary(shell);
    return (int)exit_code;
}
#endif

/* The drivers list devices, and no screen or pen among them is there. Nothing
   listed at all, or a driver that did not answer, says nothing about one. */
static int no_touch_screen(const struct cal_choice *rows, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i)
        if ((rows[i].row.state & RDCH_ST_S_PRESENT) &&
            (rows[i].row.kind == RDCH_ST_KIND_SCREEN || rows[i].row.kind == RDCH_ST_KIND_PEN))
            return 0;
    return count != 0 && !census_partial;
}

static unsigned candidates(const struct cal_args *args, const struct cal_choice *rows,
                           unsigned count, unsigned *indices, const char **choices,
                           char labels[][64])
{
    unsigned i, used = 0;
    for (i = 0; i < count; ++i) {
        const struct cal_choice *r = &rows[i];
        if (!cal_listed(&r->row, args->command == CAL_CMD_RESET,
                        r->source == CAL_SERIAL || r->source == CAL_TSER) ||
            !(r->row.state & RDCH_ST_S_PRESENT) ||
            (r->row.kind != RDCH_ST_KIND_SCREEN && r->row.kind != RDCH_ST_KIND_PEN) ||
            (r->row.state & RDCH_ST_S_NATIVE) ||
            (args->command == CAL_CMD_CAPTURE && !cal_offered(&r->row)) ||
            (args->setup && !cal_needed(&r->row, NULL, RDCH_CAL_UNBOUND)))
            continue;
        wsprintfA(labels[used], "%s %lu (%s)", names[r->source], (DWORD)r->row.id,
                  r->row.kind == RDCH_ST_KIND_PEN ? "pen" : "screen");
        choices[used] = labels[used];
        indices[used++] = i;
    }
    return used;
}

static int run_command(struct cal_args args, HANDLE *child,
                       struct cal_choice *rows, unsigned count, const struct setup_choices *scope)
{
    int handoff = scope != NULL;
    const char *binding = NULL;
    struct cal_store_port port;
    struct command_work {
        const char *choices[CAL_MAX_CHOICES];
        char labels[CAL_MAX_CHOICES][64];
        unsigned indices[CAL_MAX_CHOICES];
        struct cal_run run;
    } *work;
    unsigned used, attempt;
    struct cal_run *run;
    struct cal_link link;
    HANDLE handle;
    int result, selected, retried_busy = 0;
    const char *heading = "Choose a touch screen";

    if (child) *child = NULL;
    if (args.command == CAL_CMD_NONE) return -1;
    if (args.command == CAL_CMD_INVALID_SETUP) return CAL_FAIL;
    if (args.command == CAL_CMD_USAGE) {
        box("/CALIBRATE [/ELEVATED] [/SETUP]\r\n/REPAIR\r\n/RESET", MB_OK);
        return CAL_FAIL;
    }
    work = GlobalAlloc(GMEM_FIXED, sizeof *work);
    if (!work) return CAL_FAIL;
    if (!handoff)
        count = census(rows, NULL);
    used = candidates(&args, rows, count, work->indices, work->choices, work->labels);
    if (!used) {
        if (args.setup) {
            args.setup = 0;
            used = candidates(&args, rows, count, work->indices, work->choices, work->labels);
            for (attempt = 0; attempt < used; ++attempt)
                if (rows[work->indices[attempt]].row.fit_required &&
                    rows[work->indices[attempt]].row.cal_valid)
                    break;
            result = attempt < used ? CAL_ALREADY_USABLE : CAL_SKIP;
        } else {
            result = CAL_SKIP;
            no_screen = !handoff && no_touch_screen(rows, count);
        }
        goto done;
    }
#ifndef CAL_NT31
    if (!handoff) {
        result = elevate(&args, child);
        if (result >= 0) goto done;
    }
#endif
    cal_dpi_aware();
    if (used == 2 && rows[work->indices[0]].source == rows[work->indices[1]].source &&
        rows[work->indices[0]].row.id == rows[work->indices[1]].row.id)
        heading = "Choose finger or pen";
    selected = cal_window_choose(heading, work->choices, used);
    if (used > 1 && selected != -2) ++shown;
    if (selected < 0) {
        result = selected == -1 ? CAL_CANCEL : CAL_FAIL;
        /* Setup's runs have no last word of their own below. */
        if (selected == -2 && (handoff || args.setup))
            box("Calibration is unavailable for this touch screen.", MB_OK);
        goto done;
    }

    run = &work->run;
    run->selected = rows[work->indices[selected]];
    if (scope)
        binding = scope->bindings[work->indices[selected]];
    handle = open_source(run->selected.source, 1);
    if (handle == INVALID_HANDLE_VALUE) {
        box("Access denied", MB_OK);
        result = CAL_UNAVAILABLE_EXIT;
        goto done;
    }
    cal_device_link(&link, run->selected.source, &handle);
    run->started = 0;
    run->detected_check = 0;
    run->repair_changed = 0;
    for (attempt = 0;;) {
        run->require_revision = run->publication_failed = 0;
        run->gate_busy = run->reported = run->key_conflict = 0;
        run->check_id = 0;
        run->confirm_blank = run->needs_pointer = 0;
        run->blank_confirmed = 0;
        run->result = identity(&run->session, &link, &run->selected.row);
        if (run->result == CAL_REFUSED &&
            serial_undetected(run->selected.source, &run->selected.row)) {
            result = detect_serial(run, &link);
            if (result != CAL_DONE)
                break;
        }
        if (run->result != CAL_OK) {
            result = run->result == CAL_STALE ? CAL_FAIL :
                     run->result == CAL_REFUSED ? CAL_SKIP : cal_unavailable_exit(run->started);
            /* A refusal after the chooser would otherwise end without a word. */
            if (result == CAL_UNAVAILABLE_EXIT ||
                (result == CAL_SKIP && ((!scope && !args.setup) || shown)))
                box(run->result == CAL_UNAUTHORIZED ? "Access denied" : no_calibration(), MB_OK);
            break;
        }
        run->root = scope ? setup_root(run->selected.source, &run->session.identity) :
                           registry_root(run->selected.source, &run->session.identity);
        /* An empty scoped binding is a screen not yet detected at the query. */
        if (scope && (!run->root || (binding[0] && !same_text(binding, run->session.identity.binding)) ||
                      ((run->selected.source == CAL_SERIAL || run->selected.source == CAL_TSER) &&
                       !setup_serial_port(run, scope->serial, &port)))) {
            /* The screen or its port settings are not what Setup recorded. */
            box("Calibration is unavailable for this touch screen.", MB_OK);
            result = cal_unavailable_exit(run->started);
            break;
        }
        if (!run->root) {
            box("Calibration store unavailable.", MB_OK);
            result = cal_unavailable_exit(run->started);
            break;
        }
        count = census(rows, run->selected.source == CAL_SERIAL ? &handle : NULL);
        pointer_census(run, rows, count);
        if (scan_peers(run) && run->peer_count)
            box("This calibration is shared with another device of the same model.", MB_OK);
        if (args.command == CAL_CMD_RESET && run->selected.row.fit_required && !run->other_pointer) {
            run->result = CAL_REFUSED;
            run->needs_pointer = 1;
            result = CAL_FAIL;
            break;
        }
        if (args.command == CAL_CMD_CAPTURE &&
            (run->selected.source == CAL_SERIAL ?
             serial_rotation_needed(run) :
             cal_rotation_needed(run->selected.source, &run->selected.row)))
            box("Needs calibration", MB_OK);
        result = transact(run, args.command, 0);
        if (run->confirm_blank) {
            if (box("This screen will stop working as a pointer. Continue?", MB_YESNO) != IDYES) {
                result = CAL_CANCEL;
                break;
            }
            run->confirm_blank = 0;
            run->blank_confirmed = 1;
            run->result = CAL_OK;
            result = transact(run, args.command, 0);
        }
        if (run->publication_failed || run->reported) break;
        if (result == CAL_FAIL && run->gate_busy) {
            if (retried_busy) {
                box(app.vxd ?
                    "Calibration store still busy. Close the program using the calibration store or restart Windows and try again." :
                    "Calibration store still busy. Close the program using the calibration store or restart the computer and try again.",
                    MB_OK);
                break;
            }
            retried_busy = 1;
            if (box("Calibration store busy. Try again.", MB_RETRYCANCEL) == IDRETRY)
                continue;
            result = CAL_CANCEL;
            break;
        }
        if (result != CAL_FAIL || run->result != CAL_STALE || attempt != 0) break;
        ++attempt;
        run->detected_check = 0;
        if (box("Another program changed the calibration. Run calibration again?", MB_YESNO) != IDYES) {
            result = CAL_CANCEL;
            break;
        }
        count = census(rows, run->selected.source == CAL_SERIAL ? &handle : NULL);
        for (used = 0; used < count; ++used)
            if (same_owner(&rows[used], &run->selected) &&
                rows[used].row.kind == run->selected.row.kind &&
                (rows[used].row.state & RDCH_ST_S_PRESENT))
                break;
        if (used == count) {
            box("The touch screen was disconnected.", MB_OK);
            result = cal_unavailable_exit(run->started);
            run->reported = 1;
            break;
        }
        run->selected = rows[used];
    }
    close_source(run->selected.source, handle);
    if (result == CAL_FAIL && !run->publication_failed && !run->reported) {
        if (run->result == CAL_DISPLAY_CHANGED)
            box("The display changed. Start calibration again.", MB_OK);
        else if (run->result == CAL_TIMEOUT || run->result == CAL_EXPIRED)
            box("Calibration timed out. The old settings are kept.", MB_OK);
        else if (run->needs_pointer)
            box("This touch screen needs its calibration to work. Calibrate it again instead.", MB_OK);
        else if (run->result == CAL_SERIAL_PORT_BUSY)
            box("The serial port is in use. Try again.", MB_OK);
        else if (run->result == CAL_BUSY)
            box("The touch screen is busy. Try again.", MB_OK);
        else if (!run->gate_busy) {
            if (args.command == CAL_CMD_RESET)
                box("Calibration could not be reset.", MB_OK);
            else
                box("Calibration could not be saved.", MB_OK);
        }
    } else if (result == CAL_DONE && args.command == CAL_CMD_CAPTURE && !args.setup) {
        box("Calibration saved.", MB_OK);
    } else if (result == CAL_DONE && args.command == CAL_CMD_RESET && !args.setup) {
        box("Calibration reset.", MB_OK);
    } else if (result == CAL_DONE && args.command == CAL_CMD_REPAIR && !shown &&
               !run->repair_changed) {
        box("Nothing to repair.", MB_OK);
    }
done:
    GlobalFree(work);
    return result;
}

struct setup_command {
    struct real_calrecord record;
    struct real_system system;
    struct cal_args args;
    struct cal_choice rows[CAL_MAX_CHOICES];
    struct setup_choices choices;
    unsigned count;
    char image[SETUP_ROOT];
};

static int setup_command_load(void *ctx, struct cal_finish *step, rdch_u32 *boot)
{
    struct setup_command *c = ctx;
    char current[SETUP_ROOT];
    DWORD length;

    if (!real_calrecord_console() || !real_calrecord_load(&c->record, step, boot) ||
        !real_calibration_image(&c->system, &c->record.work->inventory, c->image))
        return 0;
    if (c->args.handoff == CAL_SETUP_RUN) {
        if (!setup_calibration_permitted(c->record.work, *boot))
            return 0;
    }
    length = GetModuleFileNameA(NULL, current, sizeof(current));
    return length && length < sizeof(current) && !lstrcmpiA(current, c->image);
}

static enum cal_exit setup_command_observe(void *ctx)
{
    struct setup_command *c = ctx;
    unsigned scope = c->record.work->progress[c->record.work->active].calibration.scope;
    unsigned sources = 0;

    if (scope & CMP_HIDI) sources |= 1U << CAL_I2C;
    if (scope & CMP_HOSTED) sources |= 1U << CAL_USB;
    if (scope & CMP_SERIAL)
        sources |= 1U << (c->system.os_major >= 5 ? CAL_SERIAL : CAL_TSER);
    c->count = 0;
    c->choices.serial = real_calrecord_serial(&c->record.work->inventory, c->system.os_major >= 5);
    if (c->system.os_major < 5 && (scope & CMP_HOSTED) && !real_calrecord_hosted_boot())
        return CAL_UNAVAILABLE_EXIT;
    return (enum cal_exit)observe_setup(sources,
        c->system.os_major < 5 ? sources & (1U << CAL_USB) : 0, c->rows, &c->count, &c->choices, 0);
}

static void record_hosted_attribution(const char *binding)
{
    HKEY key;
    DWORD n, type;
    LONG status;
    char existing[193];

    if (!*binding ||
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, CAL_SETUP_HOSTED_ROOT, 0,
                      KEY_QUERY_VALUE | KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return;
    n = sizeof(existing);
    status = RegQueryValueExA(key, CAL_SETUP_HOSTED_ATTRIBUTION, NULL, &type, (BYTE *)existing, &n);
    if (status == ERROR_FILE_NOT_FOUND)
        status = RegSetValueExA(key, CAL_SETUP_HOSTED_ATTRIBUTION, 0, REG_SZ,
                                (const BYTE *)binding, lstrlenA(binding) + 1);
    if (status == ERROR_SUCCESS)
        RegFlushKey(key);
    RegCloseKey(key);
}

static enum cal_exit setup_command_run(void *ctx)
{
    struct setup_command *c = ctx;
    int result;
    /* Run has claimed under admission and completed its read-only census. */
    record_hosted_attribution(c->choices.first_hosted);
    result = run_command(c->args, NULL, c->rows, c->count, &c->choices);
    if (result == CAL_FAIL && !shown)
        box("Calibration is unavailable for this touch screen.", MB_OK);
    return (enum cal_exit)result;
}

static void setup_command_apply_or_recover(void *ctx)
{
    (void)ctx;
    box("Open Settings to apply saved calibration or repair the calibration store.", MB_OK);
}

static int setup_command_admit(void *ctx)
{
    struct setup_command *c = ctx;
    return real_calrecord_admit(&c->record);
}

static void setup_command_leave(void *ctx)
{
    struct setup_command *c = ctx;
    real_calrecord_leave(&c->record);
}

static enum cal_exit first_use(struct setup_command *c)
{
    static const char *const choices[] = { "Calibrate now", "Later" };
    enum cal_exit result = CAL_UNAVAILABLE_EXIT;
    char module[SETUP_ROOT], settings[128];
    const char *root = "Software\\RDC\\WinHid\\Serial\\Parameters";
    HKEY key;
    HANDLE guard;
    DWORD length;
    int choice, configured = 0;

    if (!real_calrecord_console() || !real_calrecord_public_open(&c->record, &c->system) ||
        !real_calibration_public_image(&c->system, c->image))
        return result;
    length = GetModuleFileNameA(NULL, module, sizeof(module));
    if (!length || length >= sizeof(module) || lstrcmpiA(module, c->image))
        return result;
    guard = real_calibration_public_lock(&c->system);
    if (!guard)
        return result;
    if (real_calibration_disposition(&c->system, c->record.identity) &&
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, root, 0, KEY_QUERY_VALUE |
                      (rdch_winapi_real.native64() ? 0x100 : 0), &key) == ERROR_SUCCESS) {
        configured = cf_reg_text(key, "SerialTouch", settings, sizeof(settings));
        RegCloseKey(key);
    }
    if (configured) {
        c->count = 0;
        c->choices.serial = settings;
        result = (enum cal_exit)observe_setup(1U << CAL_SERIAL, 0, c->rows, &c->count, &c->choices, 1);
        if (result == CAL_DONE) {
            cal_dpi_aware();
            choice = cal_window_choose("This touch screen needs calibrating before it can be used.",
                                       choices, sizeof(choices) / sizeof(choices[0]));
            result = choice == 0 ? (shown = 0, setup_command_run(c)) :
                     choice == 1 ? CAL_SKIP : choice == -2 ? CAL_FAIL : CAL_CANCEL;
            /* The person asked for this run: it does not end without a word. */
            if ((choice == 0 || choice == -2) && !shown && result != CAL_DONE &&
                result != CAL_CANCEL)
                box("Calibration is unavailable for this touch screen.", MB_OK);
        }
    }
    CloseHandle(guard);
    return result;
}

static int setup_command(struct cal_args args)
{
    static const struct cal_setup_client_ops ops = {
        setup_command_admit, setup_command_leave, setup_command_load,
        setup_command_observe, setup_command_run, &real_calibration_receipts,
        setup_command_apply_or_recover
    };
    struct setup_command *c;
    struct setup_workspace *work;
    struct cal_finish step;
    rdch_u32 boot;
    unsigned i;
    char path[SETUP_ROOT];
    enum cal_exit result = CAL_UNAVAILABLE_EXIT;

    if (app.vxd || (args.handoff != CAL_SETUP_FIRST_USE && args.route != CAL_ROUTE_NT))
        return CAL_UNAVAILABLE_EXIT;
    c = VirtualAlloc(NULL, sizeof(*c), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    work = VirtualAlloc(NULL, sizeof(*work), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (c && work && !real_open(&c->system, app.os.dwMajorVersion < 5 ? SETUP_NT34 :
                                rdch_winapi_real.native64() ? SETUP_NT_X64 : SETUP_NT_X86) &&
        (args.handoff == CAL_SETUP_FIRST_USE ||
         (real_calibration_target(&c->system, path) &&
          args.target_length == (unsigned)lstrlenA(path)))) {
        c->args = args;
        c->args.setup = 1;
        if (args.handoff != CAL_SETUP_FIRST_USE) {
            for (i = 0; i < args.target_length; ++i)
                c->image[i] = args.target[i];
            c->image[i] = 0;
        }
        if (args.handoff == CAL_SETUP_FIRST_USE)
            result = first_use(c);
        else if (!lstrcmpiA(path, c->image) && real_calrecord_open(&c->record, &c->system, work) &&
                 (args.handoff == CAL_SETUP_QUERY || setup_command_load(c, &step, &boot)))
            result = cal_setup_client(&ops, c, &c->system,
                                      args.handoff == CAL_SETUP_RUN, args.attempt);
    }
    if (work) VirtualFree(work, 0, MEM_RELEASE);
    if (c) VirtualFree(c, 0, MEM_RELEASE);
    return result;
}

int cal_command_line(const char *line, HANDLE *child)
{
    struct cal_args args = cal_parse(line);
    struct cal_choice *rows;
    int result;

    if (child) *child = NULL;
    if (args.command == CAL_CMD_INVALID_SETUP)
        return CAL_FAIL;
    if (args.handoff != CAL_SETUP_NONE)
        return setup_command(args);
    if (args.command == CAL_CMD_NONE) return -1;
    shown = 0;
    no_screen = 0;
    rows = GlobalAlloc(GMEM_FIXED, CAL_MAX_CHOICES * sizeof *rows);
    result = CAL_FAIL;
    if (rows) {
        result = run_command(args, child, rows, 0, 0);
        GlobalFree(rows);
    }
    /* No run a person started ends without a window or a sentence, whatever
     * path it took. Setup's own runs stay silent unless they failed. */
    if ((!args.setup || result == CAL_FAIL) && !shown && result != CAL_DONE &&
        result != CAL_CANCEL)
        box(no_screen ? "No touch screen was found." :
                        "Calibration is unavailable for this touch screen.", MB_OK);
    return result;
}
