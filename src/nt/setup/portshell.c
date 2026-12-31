/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <ddeml.h>
#include <objbase.h>
#include <shlobj.h>
#include "setupreal.h"
#include "progdde.h"

#define DDE_WAIT 2000
#define DDE_TEXT 16384
#define REPARSE_ATTRIBUTE 0x400
#define NATIVE_VIEW 0x100

static const char startup[] = "Startup";
static const char pg[] = "Program Manager\\";
static const char sm[] = "Start Menu\\";
static const char resume[] = "RdcHidSetup-";
static const char startup_resume[] = "RDC WinHID";

static void zero(void *out, unsigned n)
{
    unsigned char *p = out;
    while (n--)
        *p++ = 0;
}

static int bounded(const char *s, unsigned n)
{
    while (n--)
        if (!*s++)
            return 1;
    return 0;
}

static int add(char *out, unsigned cap, const char *s)
{
    unsigned n = lstrlenA(out);
    if (n + (unsigned)lstrlenA(s) >= cap)
        return 0;
    lstrcpyA(out + n, s);
    return 1;
}

static void copy_prefix(char *out, const char *text, unsigned size)
{
    while (size--)
        *out++ = *text++;
    *out = 0;
}

static int starts(const char *s, const char *prefix)
{
    while (*prefix)
        if (*s++ != *prefix++)
            return 0;
    return 1;
}

static int field(const char *s, const char *forbidden)
{
    const char *p;
    for (; *s; ++s) {
        if ((unsigned char)*s < 32 || (unsigned char)*s >= 127)
            return 0;
        for (p = forbidden; *p; ++p)
            if (*s == *p)
                return 0;
    }
    return 1;
}

static int local_path(const char *p)
{
    const char *part;
    if (!bounded(p, MAX_PATH) || lstrlenA(p) < 4 ||
        !((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) ||
        p[1] != ':' || p[2] != '\\' || !field(p + 3, ":/*?\"<>|"))
        return 0;
    part = p + 3;
    for (p = part; ; ++p) {
        if (*p && *p != '\\')
            continue;
        if (p == part || p[-1] == '.' || p[-1] == ' ')
            return 0;
        if (!*p)
            return 1;
        part = p + 1;
    }
}

static const char *group_name(const struct setup_object *o)
{
    const char *p;
    if (o->kind != OBJ_SHELL || !bounded(o->name, sizeof(o->name)) ||
        !bounded(o->value, sizeof(o->value)))
        return NULL;
    if (starts(o->name, pg))
        p = o->name + sizeof(pg) - 1;
    else if (starts(o->name, sm))
        p = o->name + sizeof(sm) - 1;
    else
        return NULL;
    if (!lstrcmpA(p, "RDC WinHID")) {
        if (o->value[0] && lstrcmpA(o->value, "RDC WinHID Settings") &&
            lstrcmpA(o->value, "Read Me") && lstrcmpA(o->value, "Uninstall RDC WinHID") &&
            lstrcmpA(o->value, "Touchpad settings") &&
            lstrcmpA(o->value, "Calibrate touch screen"))
            return NULL;
    } else if (lstrcmpA(p, startup) ||
               (o->value[0] && lstrcmpA(o->value, "RDCHMON") && lstrcmpA(o->value, startup_resume))) {
        return NULL;
    }
    return p;
}

static int snapshot(struct setup_snapshot *s, unsigned type, const char *cmd)
{
    unsigned n = lstrlenA(cmd) + 1;
    if (n > sizeof(s->bytes))
        return 0;
    zero(s, sizeof(*s));
    s->presence = STATE_PRESENT;
    s->type = type;
    s->length = n;
    lstrcpyA((char *)s->bytes, cmd);
    return 1;
}

static int make_command(char *buf, unsigned cap, const char *target, const char *args)
{
    buf[0] = 0;
    return add(buf, cap, "\"") && add(buf, cap, target) && add(buf, cap, "\"") &&
           (!*args || (add(buf, cap, " ") && add(buf, cap, args)));
}

static int args_valid(const char *args)
{
    return !*args || !lstrcmpA(args, "/upgrade") || !lstrcmpA(args, "/uninstall") ||
           !lstrcmpA(args, "/touchpad") || !lstrcmpA(args, "/calibrate") ||
           !lstrcmpA(args, "/shellitems");
}

static int split(const char *cmd, char *target, char *args)
{
    const char *end;
    unsigned n;
    int quoted = *cmd == '"';
    if (quoted)
        ++cmd;
    for (end = cmd; *end && *end != (quoted ? '"' : ' '); ++end)
        ;
    n = (unsigned)(end - cmd);
    if (!n || n >= MAX_PATH || (quoted && *end != '"'))
        return 0;
    copy_prefix(target, cmd, n);
    if (quoted)
        ++end;
    if (*end && (*end++ != ' ' || !*end))
        return 0;
    if (!args_valid(end))
        return 0;
    lstrcpyA(args, end);
    return 1;
}

static int joined(char *out, const char *dir, const char *leaf)
{
    if (!bounded(dir, MAX_PATH))
        return 0;
    lstrcpyA(out, dir);
    return add(out, MAX_PATH, "\\") && add(out, MAX_PATH, leaf);
}

static int logical_command(const struct real_system *r, const struct setup_object *o,
                           const char *target, const char *args, struct setup_snapshot *s)
{
    char cmd[SETUP_DATA], full[MAX_PATH];
    const char *file, *expected = "";
    if (!lstrcmpA(o->value, startup_resume))
        return local_path(target) && args_valid(args) &&
               make_command(cmd, sizeof(cmd), target, args) && snapshot(s, SETUP_COMMAND, cmd);
    if (!lstrcmpA(o->value, "Read Me"))
        file = "README.TXT";
    else if (!lstrcmpA(o->value, "Uninstall RDC WinHID")) {
        file = "SETUP.EXE";
        expected = "/uninstall";
    } else if (!lstrcmpA(o->value, "RDCHMON"))
        file = "RDCHMON.EXE";
    else {
        file = r->os == OS_NT31 || r->os == OS_NT35 ? "RDCHCFN.EXE" : "RDCHCF32.EXE";
        if (!lstrcmpA(o->value, "Touchpad settings"))
            expected = "/touchpad";
        else if (!lstrcmpA(o->value, "Calibrate touch screen"))
            expected = "/calibrate";
    }
    if (!joined(full, r->install_dir, file) || lstrcmpiA(full, target) ||
        lstrcmpA(expected, args))
        return 0;
    lstrcpyA(cmd, file);
    if (*args && (!add(cmd, sizeof(cmd), " ") || !add(cmd, sizeof(cmd), args)))
        return 0;
    return snapshot(s, SETUP_COMMAND, cmd);
}

static int same_command(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    return a->presence == b->presence && a->type == b->type && a->length == b->length &&
           (a->presence == STATE_ABSENT || !lstrcmpA((const char *)a->bytes,
                                                   (const char *)b->bytes));
}

static int physical_command(const struct real_system *r, const struct setup_object *o,
                            const struct setup_snapshot *s, char *target, char *args)
{
    char file[MAX_PATH];
    struct setup_snapshot roundtrip;
    if (s->type != SETUP_COMMAND || !s->length || s->length > sizeof(s->bytes) ||
        !bounded((const char *)s->bytes, s->length) ||
        !split((const char *)s->bytes, file, args))
        return 0;
    if (!lstrcmpA(o->value, startup_resume))
        lstrcpyA(target, file);
    else if (!joined(target, r->install_dir, file))
        return 0;
    return local_path(target) && logical_command(r, o, target, args, &roundtrip) &&
           same_command(&roundtrip, s);
}

static int absent_error(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

static int ordinary_path(const char *path)
{
    char part[MAX_PATH], root[4], *p;
    DWORD attr;
    if (!local_path(path))
        return 0;
    copy_prefix(root, path, 3);
    if (GetDriveTypeA(root) != DRIVE_FIXED)
        return 0;
    lstrcpyA(part, path);
    for (p = part + 3; ; ++p) {
        char c = *p;
        if (c && c != '\\')
            continue;
        *p = 0;
        attr = GetFileAttributesA(part);
        *p = c;
        if (attr == (DWORD)-1)
            return absent_error(GetLastError());
        if ((attr & REPARSE_ATTRIBUTE) || (c && !(attr & FILE_ATTRIBUTE_DIRECTORY)))
            return 0;
        if (!c)
            return 1;
    }
}

static int flush_handle(const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, 0, NULL);
    BOOL ok;
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    ok = FlushFileBuffers(h);
    return CloseHandle(h) && ok;
}

static int flush_volume(const char *path)
{
    char device[] = "\\\\.\\C:";
    device[4] = path[0];
    return flush_handle(device);
}

static LONG open_machine_key(const struct real_system *r, const char *name,
                             REGSAM access, HKEY *key)
{
    if (r->os_major >= 5 && r->arch == ARCH_AMD64 && sizeof(void *) == 4) {
        typedef LONG (WINAPI *open_key)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
        open_key open;
        if (r->os_major == 5 && r->os_minor < 2)
            return ERROR_NOT_SUPPORTED;
        open = (open_key)real_resolve("advapi32.dll", "RegOpenKeyExA", OS_OTHER);
        if (!open)
            return ERROR_NOT_SUPPORTED;
        return open(HKEY_LOCAL_MACHINE, name, 0, access | NATIVE_VIEW, key);
    }
    return RegOpenKeyExA(HKEY_LOCAL_MACHINE, name, 0, access, key);
}

static int link_path(const struct real_system *r, const char *group,
                     const char *name, char *path)
{
    static const char key_name[] =
        "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders";
    HKEY key;
    DWORD bytes = MAX_PATH, type = 0;
    LONG error;
    int is_startup = !lstrcmpA(group, startup);
    if (r->os_major < 4)
        return 0;
    error = open_machine_key(r, key_name, KEY_QUERY_VALUE, &key);
    if (error != ERROR_SUCCESS)
        return 0;
    error = RegQueryValueExA(key, is_startup ? "Common Startup" : "Common Programs",
                            NULL, &type, (BYTE *)path, &bytes);
    RegCloseKey(key);
    if (error != ERROR_SUCCESS || type != REG_SZ || !bytes || bytes > MAX_PATH ||
        !bounded(path, bytes) || (unsigned)lstrlenA(path) + 1 != bytes ||
        !ordinary_path(path))
        return 0;
    return (is_startup || (add(path, MAX_PATH, "\\") && add(path, MAX_PATH, group))) &&
           (!*name || (add(path, MAX_PATH, "\\") && add(path, MAX_PATH, name) &&
                       add(path, MAX_PATH, ".lnk"))) && ordinary_path(path);
}

typedef UINT (WINAPI *shell_init_fn)(LPDWORD, PFNCALLBACK, DWORD, DWORD);
typedef HSZ (WINAPI *shell_string_fn)(DWORD, LPCSTR, int);
typedef BOOL (WINAPI *shell_free_string_fn)(DWORD, HSZ);
typedef HCONV (WINAPI *shell_connect_fn)(DWORD, HSZ, HSZ, PCONVCONTEXT);
typedef BOOL (WINAPI *shell_disconnect_fn)(HCONV);
typedef BOOL (WINAPI *shell_uninit_fn)(DWORD);
typedef HDDEDATA (WINAPI *shell_transaction_fn)(LPBYTE, DWORD, HCONV, HSZ, UINT, UINT, DWORD, LPDWORD);
typedef DWORD (WINAPI *shell_data_fn)(HDDEDATA, LPBYTE, DWORD, DWORD);
typedef BOOL (WINAPI *shell_free_data_fn)(HDDEDATA);
typedef UINT (WINAPI *shell_info_fn)(HCONV, DWORD, PCONVINFO);
typedef UINT (WINAPI *shell_error_fn)(DWORD);
typedef DWORD (WINAPI *shell_owner_fn)(HWND, LPDWORD);

struct dde {
    DWORD instance, start;
    HCONV conversation;
    shell_init_fn init;
    shell_string_fn string;
    shell_free_string_fn free_string;
    shell_connect_fn connect;
    shell_disconnect_fn disconnect;
    shell_uninit_fn uninit;
    shell_transaction_fn transaction;
    shell_data_fn data;
    shell_free_data_fn free_data;
    shell_info_fn info;
    shell_error_fn error;
    shell_owner_fn owner;
#ifndef SETUP_INF_ENGINE
    int blind; /* No group's items may be asked for. */
#endif
};

static HDDEDATA CALLBACK dde_callback(UINT type, UINT format, HCONV conv,
                                       HSZ first, HSZ second, HDDEDATA data,
                                       UINT_PTR param, UINT_PTR other)
{
    (void)type; (void)format; (void)conv; (void)first; (void)second;
    (void)data; (void)param; (void)other;
    return NULL;
}

#ifndef SETUP_INF_ENGINE
/* Program Manager did not answer in PROGDDE_CONNECT_WAIT: it is not talked to
 * again in this run. */
static int shell_unreachable;

int real_shell_unreachable(void)
{
    return shell_unreachable;
}
#endif

#ifndef PROGDDE
#define PROGDDE progdde_resolve
#endif

static int dde_open(struct dde *d)
{
    HSZ name;
    HWND window, partner;
    DWORD pid = 0, peer = 0;
    CONVINFO info;

    zero(d, sizeof(*d));
#ifndef SETUP_INF_ENGINE
    /* NT 3.50's Program Manager reads past a group's end when it writes out
     * that group's items, and can die of it. It is asked for the group names
     * alone, and its acknowledgement is all that a change is judged by. */
    d->blind = (BYTE)GetVersion() == 3 && (BYTE)(GetVersion() >> 8) == 50;
#endif
    d->init = (shell_init_fn)PROGDDE("DdeInitializeA");
    d->string = (shell_string_fn)PROGDDE("DdeCreateStringHandleA");
    d->free_string = (shell_free_string_fn)PROGDDE("DdeFreeStringHandle");
    d->connect = (shell_connect_fn)PROGDDE("DdeConnect");
    d->disconnect = (shell_disconnect_fn)PROGDDE("DdeDisconnect");
    d->uninit = (shell_uninit_fn)PROGDDE("DdeUninitialize");
    d->transaction = (shell_transaction_fn)PROGDDE("DdeClientTransaction");
    d->data = (shell_data_fn)PROGDDE("DdeGetData");
    d->free_data = (shell_free_data_fn)PROGDDE("DdeFreeDataHandle");
    d->info = (shell_info_fn)PROGDDE("DdeQueryConvInfo");
    d->error = (shell_error_fn)PROGDDE("DdeGetLastError");
    d->owner = (shell_owner_fn)real_resolve("user32.dll", "GetWindowThreadProcessId", OS_NT31);
    if (!d->init || !d->string || !d->free_string || !d->connect ||
        !d->disconnect || !d->uninit || !d->transaction || !d->data ||
        !d->free_data || !d->info || !d->error || !d->owner)
        return 0;
    window = FindWindowA("Progman", NULL);
    if (!window || !d->owner(window, &pid) || !pid ||
#ifndef SETUP_INF_ENGINE
        shell_unreachable ||
#endif
        d->init(&d->instance, dde_callback, APPCMD_CLIENTONLY, 0) != DMLERR_NO_ERROR)
        return 0;
    name = d->string(d->instance, "PROGMAN", CP_WINANSI);
    if (name) {
        d->conversation = d->connect(d->instance, name, name, NULL);
        d->free_string(d->instance, name);
    }
    zero(&info, sizeof(info));
    info.cb = sizeof(info);
    if (d->conversation && d->info(d->conversation, QID_SYNC, &info)) {
        partner = info.hwndPartner;
        if (partner == window && d->owner(partner, &peer) && peer == pid &&
            FindWindowA("Progman", NULL) == window) {
            d->start = GetTickCount();
            return 1;
        }
    }
#ifndef SETUP_INF_ENGINE
    if (!d->conversation)
        shell_unreachable = progdde_timed_out();
#endif
    if (d->conversation)
        d->disconnect(d->conversation);
    d->uninit(d->instance);
    return 0;
}

static void dde_close(struct dde *d)
{
    d->disconnect(d->conversation);
    d->uninit(d->instance);
}

/* The logon run leaves what it cannot make yet to the next one: a dialog of
 * Program Manager's stayed open (2), or an item was not there when read back
 * (1). defer_run is set for that run alone. */
static int defer_run, run_deferred;
/* The run is reported, whatever it left: the list could not be saved, an
 * item went to the other group, or the helper may be gone. */
static int told;
/* Creates that an earlier logon run sent and did not read back. */
static DWORD unread_before;

/* A dialog of Program Manager's disables its window. */
static int progman_dialog(void)
{
    HWND window = FindWindowA("Progman", NULL);
    return window != NULL && !IsWindowEnabled(window);
}

static HDDEDATA transact(struct dde *d, char *data, HSZ item, UINT type)
{
    DWORD elapsed = GetTickCount() - d->start;
    if (elapsed >= DDE_WAIT)
        return NULL;
#ifndef SETUP_INF_ENGINE
    /* A dialog can open between two requests: the logon run sends nothing
     * more then. */
    if (defer_run && progman_dialog()) {
        run_deferred = 2;
        return NULL;
    }
#endif
    return d->transaction((BYTE *)data, data ? lstrlenA(data) + 1 : 0,
                                d->conversation, item, data ? 0 : CF_TEXT,
                                type, DDE_WAIT - elapsed, NULL);
}

static int request(struct dde *d, const char *item, char *out)
{
    HSZ name = d->string(d->instance, item, CP_WINANSI);
    HDDEDATA reply;
    DWORD n = 0;
    if (!name)
        return 0;
    reply = transact(d, NULL, name, XTYP_REQUEST);
    d->free_string(d->instance, name);
    if (reply) {
        n = d->data(reply, NULL, 0, 0);
        if (n >= DDE_TEXT || d->data(reply, (BYTE *)out, n, 0) != n)
            n = 0;
        d->free_data(reply);
    }
    return n && bounded(out, n);
}

static int execute_group(struct dde *d, const char *operation, const char *name)
{
    char macro[64];
    macro[0] = 0;
    return add(macro, sizeof(macro), "[") && add(macro, sizeof(macro), operation) &&
           add(macro, sizeof(macro), "(\"") && add(macro, sizeof(macro), name) &&
           add(macro, sizeof(macro), "\")]") && transact(d, macro, 0, XTYP_EXECUTE) != NULL;
}

static char *line_end(char *p)
{
    while (*p && *p != '\r' && *p != '\n')
        ++p;
    return p;
}

static char *next_line(char *p)
{
    if (*p == '\r')
        ++p;
    if (*p == '\n')
        ++p;
    return p;
}

/* PROGMAN requests return line-oriented CF_TEXT with comma-separated fields. */
static const char *column(const char *p, char *out, unsigned cap)
{
    unsigned n = 0;
    int quoted = *p == '"';
    int closed = !quoted;
    if (quoted)
        ++p;
    while (*p) {
        if ((!quoted && *p == ',') || (quoted && *p == '"' &&
            (!p[1] || p[1] == ','))) {
            if (quoted) {
                ++p;
                closed = 1;
            }
            break;
        }
        if (quoted && *p == '"' && p[1] == '"')
            ++p;
        if (n + 1 >= cap)
            return NULL;
        out[n++] = *p++;
    }
    if (!closed)
        return NULL;
    out[n] = 0;
    return *p == ',' ? p + 1 : p;
}

struct group_state {
    int present;
    unsigned count;
    char backing[MAX_PATH];
    char command[4 * MAX_PATH + 8]; /* Row of the matched item after its name. */
};

static enum setup_status dde_parse_groups(struct dde *d, const struct setup_object *o,
                                          const char *group, struct group_state *state,
                                          struct setup_snapshot *s, char *data)
{
    char name[MAX_PATH], *p, *end, *next;
    const char *rest;
    unsigned matches = 0, declared = 0;
    char common[MAX_PATH];
    lstrcpyA(common, group);
    if (!add(common, sizeof(common), " (Common)"))
        return PORT_CONFLICT;
    if (!request(d, "Groups", data))
        return PORT_FAILURE;
    for (p = data; *p; p = next) {
        end = line_end(p);
        next = next_line(end);
        *end = 0;
        if (!lstrcmpiA(p, common))
            return PORT_CONFLICT;
        if (!lstrcmpiA(p, group))
            ++matches;
    }
    if (!matches)
        return PORT_OK;
    if (matches != 1)
        return PORT_CONFLICT;
#ifndef SETUP_INF_ENGINE
    if (d->blind) {
        /* The group is there; its items read as absent. */
        state->present = 1;
        state->count = 1;
        if (!o->value[0])
            snapshot(s, SETUP_SZ, group);
        return PORT_OK;
    }
#endif
    if (!request(d, group, data))
        return PORT_FAILURE;
    state->present = 1;
    end = line_end(data);
    p = next_line(end);
    *end = 0;
    rest = column(data, name, sizeof(name));
    if (!rest || lstrcmpiA(name, group))
        return PORT_CONFLICT;
    rest = column(rest, state->backing, sizeof(state->backing));
    if (!rest || *rest < '0' || *rest > '9')
        return PORT_CONFLICT;
    for (; *rest >= '0' && *rest <= '9'; ++rest) {
        if (declared >= DDE_TEXT)
            return PORT_CONFLICT;
        declared = declared * 10 + *rest - '0';
    }
    if (*rest == ',') {
        /* NT 3.51 includes a scope after the group index. */
        rest = column(rest + 1, name, sizeof(name));
        if (!rest || (*rest && lstrcmpA(rest, "0")))
            return PORT_CONFLICT;
    } else if (*rest)
        return PORT_CONFLICT;
    matches = 0;
    for (; *p; p = next) {
        end = line_end(p);
        next = next_line(end);
        *end = 0;
        if (!*p)
            continue;
        ++state->count;
        rest = column(p, name, sizeof(name));
        if (!rest || !*name)
            return PORT_CONFLICT;
        if (o->value[0] && !lstrcmpiA(name, o->value)) {
            if (++matches != 1)
                return PORT_CONFLICT;
            /* An overlong row cannot match a saved command. */
            state->command[0] = 0;
            if ((unsigned)lstrlenA(rest) < sizeof(state->command))
                lstrcpyA(state->command, rest);
        }
    }
    if (declared != state->count)
        return PORT_CONFLICT;
    /* A DDE item row does not provide a qualified, restorable snapshot. */
    if (matches)
        return PORT_PENDING;
    if (!o->value[0])
        snapshot(s, SETUP_SZ, group);
    return PORT_OK;
}

static enum setup_status dde_read(struct dde *d, const struct setup_object *o,
                                  const char *group, struct group_state *state,
                                  struct setup_snapshot *s)
{
    HANDLE heap = GetProcessHeap();
    char *data;
    enum setup_status status;
    zero(state, sizeof(*state));
    if (!heap)
        return PORT_FAILURE;
    data = HeapAlloc(heap, 0, DDE_TEXT);
    if (!data)
        return PORT_FAILURE;
    status = dde_parse_groups(d, o, group, state, s, data);
    HeapFree(heap, 0, data);
    return status;
}

static int dde_backing(const struct real_system *r, const struct group_state *state)
{
    return ordinary_path(state->backing) &&
           ((state->backing[0] | 32) == (r->system_root[0] | 32));
}

static int dde_write_group(struct dde *d, const struct real_system *r,
                           const char *group, const struct group_state *state,
                           const struct setup_snapshot *s)
{
    if (!lstrcmpA(group, startup))
        return 0;
    if (s->presence == STATE_ABSENT)
        return !state->count && dde_backing(r, state) && flush_handle(state->backing) &&
               execute_group(d, "DeleteGroup", group);
    return execute_group(d, "CreateGroup", group);
}

static enum setup_status menu_read(const struct setup_object *o, const char *path,
                                   const char *group, struct setup_snapshot *s)
{
    DWORD attr = GetFileAttributesA(path);
    if (attr == (DWORD)-1)
        return absent_error(GetLastError()) ? PORT_OK : PORT_FAILURE;
    /* Target and arguments alone cannot identify an owned shortcut. */
    if (o->value[0])
        return attr & FILE_ATTRIBUTE_DIRECTORY ? PORT_CONFLICT : PORT_PENDING;
    return (attr & FILE_ATTRIBUTE_DIRECTORY) && snapshot(s, SETUP_SZ, group)
           ? PORT_OK : PORT_CONFLICT;
}

static enum setup_status shell_read(void *context, const struct setup_object *o,
                                    struct setup_snapshot *s)
{
    struct real_system *r = context;
    const char *group = group_name(o);
    struct group_state state;
    struct dde d;
    char path[MAX_PATH];
    enum setup_status status;
    zero(s, sizeof(*s));
    s->presence = STATE_ABSENT;
    if (!group)
        status = PORT_CONFLICT;
    else if (starts(o->name, sm))
        status = link_path(r, group, o->value, path) ? menu_read(o, path, group, s)
                                                      : PORT_FAILURE;
    else if (r->os_major > 4 || !dde_open(&d))
        status = PORT_FAILURE;
    else {
        status = dde_read(&d, o, group, &state, s);
        dde_close(&d);
    }
    if (status != PORT_OK) {
        zero(s, sizeof(*s));
        s->presence = STATE_UNKNOWN;
    }
    return status;
}

static enum setup_status menu_write(const struct setup_object *o, const char *group,
                                    const char *path, const struct setup_snapshot *s)
{
    struct setup_snapshot now;
    enum setup_status status;
    zero(&now, sizeof(now));
    now.presence = STATE_ABSENT;
    status = menu_read(o, path, group, &now);
    if (status != PORT_OK || same_command(&now, s))
        return status;
    if (!lstrcmpA(group, startup))
        return PORT_CONFLICT;
    if (s->presence == STATE_ABSENT) {
        if (!flush_volume(path))
            return PORT_FAILURE;
        return RemoveDirectoryA(path) ? PORT_OK : PORT_FAILURE;
    }
    return CreateDirectoryA(path, NULL) ? PORT_OK : PORT_FAILURE;
}

static enum setup_status shell_write(void *context, const struct setup_object *o,
                                      const struct setup_snapshot *s)
{
    struct real_system *r = context;
    const char *group = group_name(o);
    struct setup_snapshot now, expected;
    struct group_state state;
    struct dde d;
    char path[MAX_PATH], target[MAX_PATH], args[MAX_PATH];
    enum setup_status status;
    if (!group || (s->presence != STATE_ABSENT &&
        (s->presence != STATE_PRESENT || !s->length || s->length > sizeof(s->bytes) ||
         !bounded((const char *)s->bytes, s->length))))
        return PORT_CONFLICT;
    if (o->value[0]) {
        if (s->presence == STATE_ABSENT)
            return shell_read(context, o, &now);
        /* A new item also needs exact post-write readback and an inverse. */
        return physical_command(r, o, s, target, args) ? PORT_PENDING : PORT_CONFLICT;
    }
    if (s->presence == STATE_PRESENT &&
        (!snapshot(&expected, SETUP_SZ, group) || !same_command(s, &expected)))
        return PORT_CONFLICT;
    if (starts(o->name, sm))
        return link_path(r, group, o->value, path) ? menu_write(o, group, path, s)
                                                   : PORT_FAILURE;
    if (r->os_major > 4 || !dde_open(&d))
        return PORT_FAILURE;
    zero(&now, sizeof(now));
    now.presence = STATE_ABSENT;
    status = dde_read(&d, o, group, &state, &now);
    if (status == PORT_OK && !same_command(&now, s)) {
        if (s->presence == STATE_PRESENT && now.presence == STATE_PRESENT)
            status = PORT_CONFLICT;
        else if (!dde_write_group(&d, r, group, &state, s))
            status = PORT_FAILURE;
    }
    dde_close(&d);
    return status;
}

static enum setup_status shell_flush(void *context, const struct setup_object *o)
{
    struct real_system *r = context;
    const char *group = group_name(o);
    struct group_state state;
    struct setup_snapshot now;
    struct dde d;
    char path[MAX_PATH];
    DWORD attr;
    enum setup_status status;
    if (!group)
        return PORT_CONFLICT;
    if (starts(o->name, sm)) {
        if (!link_path(r, group, o->value, path))
            return PORT_FAILURE;
        attr = GetFileAttributesA(path);
        if (attr == (DWORD)-1) {
            if (!absent_error(GetLastError()))
                return PORT_FAILURE;
        } else if (o->value[0] && ((attr & FILE_ATTRIBUTE_DIRECTORY) || !flush_handle(path)))
            return PORT_FAILURE;
        return flush_volume(path) ? PORT_OK : PORT_FAILURE;
    }
    if (r->os_major > 4 || !dde_open(&d))
        return PORT_FAILURE;
    zero(&now, sizeof(now));
    status = dde_read(&d, o, group, &state, &now);
    dde_close(&d);
    if (status != PORT_OK)
        return status;
    if (state.present && (!dde_backing(r, &state) || !flush_handle(state.backing)))
        return PORT_FAILURE;
    return RegFlushKey(HKEY_CURRENT_USER) == ERROR_SUCCESS &&
           RegFlushKey(HKEY_LOCAL_MACHINE) == ERROR_SUCCESS &&
           flush_volume(r->system_root) ? PORT_OK : PORT_FAILURE;
}

static enum setup_status shell_affected(void *context, const struct setup_object *o,
                                        unsigned index, struct setup_entry *entry)
{
    struct setup_object parent;
    struct setup_snapshot s;
    enum setup_status status;
    (void)index;
    (void)entry;
    if (!group_name(o))
        return PORT_CONFLICT;
    if (!o->value[0])
        return PORT_NO_CHANGE;
    parent = *o;
    parent.value[0] = 0;
    status = shell_read(context, &parent, &s);
    if (status != PORT_OK)
        return status;
    /* The item writer never creates or removes its parent group. */
    return PORT_NO_CHANGE;
}

static const char product[] = "RDC WinHID";
/* Draft */
static const char helper_name[] = "RDC WinHID Setup";
/* The device-type item names are Draft. */
static const char *const shell_names[] = {
    "", "RDC WinHID Settings", "Read Me", "Uninstall RDC WinHID",
    "Touchpad settings", "Calibrate touch screen", "RDCHMON", helper_name
};
enum { PRODUCT, SETTINGS, README, REMOVE, TOUCHPAD, CALIBRATE, MONITOR, HELPER };
/* Items the plan selects by device type; a created one whose type is gone
 * stays listed until it is removed. */
#define DEVICE_ITEMS ((1UL << TOUCHPAD) | (1UL << CALIBRATE))

struct shell_item {
    char group[32], name[32];
    char target[MAX_PATH], args[MAX_PATH], directory[MAX_PATH];
};

/* added lists the entries the plan of transaction created, so its reverse
 * leaves those an earlier install created. prior_pending is the helper
 * state before that plan. group is the backing field Program Manager
 * returned for the created product group. */
struct shell_record {
    DWORD format, route, pending, wanted, created;
    DWORD transaction, added, prior_pending, prior_wanted, unsettled;
    DWORD sid[17];
    struct shell_item items[SETUP_SHELL_ITEMS];
    char paths[SETUP_SHELL_ITEMS][MAX_PATH];
    char group[MAX_PATH];
};

static int quoted(char *out, unsigned cap, const char *value)
{
    char byte[2];
    byte[1] = 0;
    if (!add(out, cap, "\""))
        return 0;
    for (; *value; ++value) {
        if ((unsigned char)*value < ' ')
            return 0;
        byte[0] = *value;
        if (!add(out, cap, byte) || (*value == '"' && !add(out, cap, byte)))
            return 0;
    }
    return add(out, cap, "\"");
}

/* rest begins with value as a whole field. */
static int field_is(const char *rest, const char *value)
{
    char head[4 * MAX_PATH + 8];
    unsigned n = lstrlenA(value);
    if (n >= sizeof(head) || (unsigned)lstrlenA(rest) < n)
        return 0;
    copy_prefix(head, rest, n);
    return !lstrcmpiA(head, value) && (!rest[n] || rest[n] == ',');
}

static int has_blank(const char *s)
{
    while (*s && *s != ' ')
        ++s;
    return *s != 0;
}

/* The command of a Program Manager item. NT 3.1 to 3.51 refuse an AddItem
 * whose command holds doubled quotes, so a path is quoted only where a blank
 * in it needs that. */
static int program_command(char *out, unsigned cap, const struct shell_item *item)
{
    char args[MAX_PATH];
    unsigned n;
    if (has_blank(item->target))
        return make_command(out, cap, item->target, item->args);
    lstrcpyA(args, item->args);
    n = lstrlenA(args);
    if (n > 2 && args[0] == '"' && args[n - 1] == '"' && !has_blank(args)) {
        lstrcpyA(args, item->args + 1);
        args[n - 2] = 0;
    }
    out[0] = 0;
    return add(out, cap, item->target) &&
           (!*args || (add(out, cap, " ") && add(out, cap, args)));
}

/* The command field of an item row names the saved command. The NT 3.1
 * reading returned an unquoted command quoted as a field; how embedded
 * quotes come back is owed, so accept the field as sent, quoted, or
 * quoted with doubled embedded quotes. */
static int listed_command(const char *rest, const struct shell_item *item)
{
    char command[2 * MAX_PATH + 4], form[4 * MAX_PATH + 8];
    if (!program_command(command, sizeof(command), item))
        return 0;
    if (field_is(rest, command))
        return 1;
    form[0] = 0;
    if (add(form, sizeof(form), "\"") && add(form, sizeof(form), command) &&
        add(form, sizeof(form), "\"") && field_is(rest, form))
        return 1;
    form[0] = 0;
    return quoted(form, sizeof(form), command) && field_is(rest, form);
}

static enum setup_status group_lookup(struct dde *d, const struct shell_item *item,
                                      struct group_state *state)
{
    struct setup_object o;
    struct setup_snapshot snap;
    zero(&o, sizeof(o));
    lstrcpyA(o.value, item->name);
    return dde_read(d, &o, item->group, state, &snap);
}

static int scoped(char *out, unsigned cap, const char *verb, const char *group,
                  const char *parameter, const char *tail)
{
    out[0] = 0;
    return add(out, cap, "[") && add(out, cap, verb) && add(out, cap, "(") &&
           quoted(out, cap, group) && add(out, cap, parameter) && add(out, cap, tail);
}

/* Program Manager can answer late, most of all right after one of its
 * dialogs closes, and one DDE_WAIT then covers neither the change nor its
 * readback. The readback gets its own time and is read again until it shows
 * the change, DDE_READS times at most; reading changes nothing. */
/* Program Manager said no, or the group is not there: waiting changes nothing. */
static int dde_refused;
/* A create found the name taken: by a group, or by an item with Setup's own
 * command (1), which a list that was lost no longer has. */
static int dde_ours;

#define DDE_READS 6
#define DDE_READ_STEP 1000

static enum setup_status read_back(struct dde *d, const struct shell_item *item,
                                   struct group_state *state, int remove)
{
#ifndef SETUP_INF_ENGINE
    enum setup_status status;
    unsigned left = DDE_READS;
    for (;;) {
        d->start = GetTickCount();
        status = group_lookup(d, item, state);
        if (((status == PORT_OK || status == PORT_PENDING) &&
             (!item->name[0] ? state->present : status == PORT_PENDING) != remove) ||
            status == PORT_CONFLICT || !--left)
            return status;
        Sleep(DDE_READ_STEP);
    }
#else
    (void)remove;
    return group_lookup(d, item, state);
#endif
}

#ifndef SETUP_INF_ENGINE
/* NT 3.50's Program Manager keeps each personal group as one value of the
 * user's key: a header, a table of item offsets (0 = a free slot), and for each
 * item the offsets of its name and command in UTF-16. After the size the header
 * gives there can be a list of tags: each has its kind, its item's slot, its
 * length and its data, as an item's program folder; the last is GROUP_LAST. A
 * freed slot goes with its tags: the next item in it would take them over. */
#define GROUP_KEY "UNICODE Program Groups\\"
#define GROUP_VALUE 65536UL
#define GROUP_MAGIC 0x43554D50UL
#define GROUP_SLOTS 0x38UL
#define GROUP_TAG 12UL
#define GROUP_LAST 0xFFFFU

static DWORD group_word(const unsigned char *p)
{
    return p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24);
}

/* Whether the UTF-16 string at offset at is text, letters of either case. */
static int group_text(const unsigned char *data, DWORD size, DWORD at, const char *text)
{
    WCHAR wide[2 * MAX_PATH + 4];
    int i, n = MultiByteToWideChar(CP_ACP, 0, text, -1, wide, 2 * MAX_PATH + 4);
    for (i = 0; i < n; ++i, at += 2) {
        WCHAR a = wide[i], b;
        if (at >= size || size - at < 2)
            return 0;
        b = (WCHAR)(data[at] | (data[at + 1] << 8));
        if (a >= 'a' && a <= 'z')
            a -= 'a' - 'A';
        if (b >= 'a' && b <= 'z')
            b -= 'a' - 'A';
        if (a != b)
            return 0;
    }
    return n > 0;
}

/* Whether the string at offset at ends with tail. */
static int group_ends(const unsigned char *data, DWORD size, DWORD at, const char *tail)
{
    DWORD end = at, length = (DWORD)lstrlenA(tail);
    while (end < size && size - end >= 2 && (data[end] || data[end + 1]))
        end += 2;
    return end < size && size - end >= 2 && (end - at) / 2 >= length &&
           group_text(data, size, end - 2 * length, tail);
}

/* The size of the group without the tags of slot, or 0 where they are not
 * understood. */
static DWORD drop_tags(unsigned char *data, DWORD size, DWORD slot)
{
    DWORD at = group_word(data + 4), length, i;
    if (at == size)
        return size;
    if (at < GROUP_SLOTS || at > size)
        return 0;
    while (size - at >= GROUP_TAG) {
        if ((data[at] | (data[at + 1] << 8)) == GROUP_LAST)
            return size;
        length = data[at + 8] | (data[at + 9] << 8);
        if (length < GROUP_TAG || (length & 3) || length > size - at)
            return 0;
        if (group_word(data + at + 4) == slot) {
            size -= length;
            for (i = at; i < size; ++i)
                data[i] = data[i + length];
        } else {
            at += length;
        }
    }
    return 0;
}

/* The number of items in the stored group, or -1 where it is not understood.
 * own and other count those of item's name with and without its command.
 * take: the ones with its command are taken out of the stored group.
 * EXACT: nothing is taken, and the whole command has to be the item's. */
#define EXACT 2
static int stored_items(const struct shell_item *item, unsigned *own, unsigned *other, int take)
{
    char key_name[sizeof(GROUP_KEY) + MAX_PATH], command[2 * MAX_PATH + 4], moved[3 * MAX_PATH + 8];
    DWORD size = GROUP_VALUE, type = 0, slots, at, i;
    unsigned char *data;
    const char *tail = command, *p;
    HKEY key;
    int count = -1;
    *own = *other = 0;
    lstrcpyA(key_name, GROUP_KEY);
    if (!add(key_name, sizeof(key_name), item->group) ||
        (item->name[0] && !program_command(command, sizeof(command), item)) ||
        RegOpenKeyExA(HKEY_CURRENT_USER, key_name, 0, KEY_QUERY_VALUE | (take == 1 ? KEY_SET_VALUE : 0),
                      &key) != ERROR_SUCCESS)
        return -1;
    /* NT 3.50 stores the program under the item's working directory where
     * it was given in the system one: it is counted from its file name on.
     * What is taken out has the whole command, in either form on NT 3.50. */
    moved[0] = 0;
    if (item->name[0] && (!take || (BYTE)(GetVersion() >> 8) == 50)) {
        for (p = item->target; *p; ++p)
            if (*p == '\\')
                tail = command + (p + 1 - item->target);
        if (take && (!add(moved, sizeof(moved), item->directory) || !add(moved, sizeof(moved), "\\") ||
                     !add(moved, sizeof(moved), tail)))
            moved[0] = 0;
    }
    data = HeapAlloc(GetProcessHeap(), 0, GROUP_VALUE);
    if (data && RegQueryValueExA(key, "", NULL, &type, data, &size) == ERROR_SUCCESS &&
        type == REG_BINARY && size >= GROUP_SLOTS && size <= GROUP_VALUE &&
        group_word(data) == GROUP_MAGIC &&
        group_text(data, size, group_word(data + 0x24), item->group)) {
        slots = data[0x30] | (data[0x31] << 8);
        if (GROUP_SLOTS + 4 * slots <= size) {
            count = 0;
            for (i = 0; i < slots && count >= 0; ++i) {
                at = group_word(data + GROUP_SLOTS + 4 * i);
                if (!at)
                    continue;
                if (at >= size || size - at < 0x20) {
                    count = -1;
                    break;
                }
                ++count;
                if (item->name[0] &&
                    group_text(data, size, group_word(data + at + 0x14), item->name)) {
                    if (take ?
                            group_text(data, size, group_word(data + at + 0x18), command) ||
                            (moved[0] && group_text(data, size, group_word(data + at + 0x18), moved)) :
                            group_ends(data, size, group_word(data + at + 0x18), tail)) {
                        ++*own;
                        if (take == 1) {
                            data[GROUP_SLOTS + 4 * i] = data[GROUP_SLOTS + 4 * i + 1] =
                                data[GROUP_SLOTS + 4 * i + 2] = data[GROUP_SLOTS + 4 * i + 3] = 0;
                            size = drop_tags(data, size, i);
                            if (!size) {
                                count = -1;
                                break;
                            }
                        }
                    } else
                        ++*other;
                }
            }
        }
    }
    /* Program Manager 3.5 and 3.51 write a delete only when Windows ends. */
    if (take == 1 && count > 0 && *own &&
        (RegSetValueExA(key, "", 0, REG_BINARY, data, size) != ERROR_SUCCESS ||
         RegFlushKey(key) != ERROR_SUCCESS))
        count = -1;
    if (data)
        HeapFree(GetProcessHeap(), 0, data);
    RegCloseKey(key);
    return count;
}

/* Names a person may have used too: such an item goes only where every one of
 * the name has Setup's command. */
static int shared_name(const struct shell_item *item)
{
    return !lstrcmpiA(item->name, "Read Me") || !lstrcmpiA(item->name, "Touchpad settings");
}

#ifndef SETUP_INF_ENGINE
/* An item that is gone from the Startup group must not come back after a power
 * cut: it would name a program that is not there any more. The same for the
 * product group of NT 3.50, which stays. It is done before the item leaves
 * Setup's list. Where it fails, Windows still writes the group when it ends. */
static void stored_forget(const struct shell_item *item)
{
    unsigned own, other;
    if (!shared_name(item) || (stored_items(item, &own, &other, 0) > 0 && !other))
        (void)stored_items(item, &own, &other, 1);
}
#endif

/* One change without any readback. A command Program Manager refuses fails;
 * one it does not answer stays listed as for any other. A group that is there
 * is taken as it is. Nothing is replaced: an add can stand beside an item of
 * the same name, save that no "Read Me" is sent where the stored group already
 * has it with its command. An item is deleted by its name, whatever it holds by
 * now, and every copy of the name goes, so that one sent twice does not stay.
 * A person may have used the names "Read Me" and "Touchpad settings": those
 * go only where every item of the name has Setup's command, and are deleted
 * no more often than the stored group counts them, as it can trail an item
 * added since. Which of two goes first cannot be known. The group they
 * are in can be one that an earlier installation left, which nothing marks as
 * Setup's. The group itself always stays: whether the live one is empty cannot
 * be asked, and the stored one can lack an item a person added since. */
static enum setup_status dde_blind(struct dde *d, const struct shell_item *item,
                                   const char *backing, char *identity, int remove,
                                   int *created)
{
    struct group_state state;
    struct shell_item group = *item;
    char command[2 * MAX_PATH + 4], line[4 * MAX_PATH + 128];
    enum setup_status status;
    int is_group = !item->name[0];
    unsigned own, other, most = 0;      /* 0: until refused */
    *created = 0;
    if (remove && is_group)
        return PORT_OK;
    group.name[0] = 0;
    status = group_lookup(d, &group, &state);
    if (status != PORT_OK)
        return status;
    if (remove && !state.present)
        return PORT_NO_CHANGE;
    if (remove && shared_name(item) &&
        (stored_items(item, &own, &other, 0) < 0 || other || !(most = own)))
        return PORT_OK;
    /* Only "Read Me": the stored value can trail a delete made in this
     * session, and only a removal, which asks for a restart, deletes it. */
    if (!remove && !lstrcmpiA(item->name, "Read Me") && state.present &&
        stored_items(item, &own, &other, 0) >= 0 && own) {
        *created = 1;
        return PORT_OK;
    }
    if (is_group) {
        /* No backing name can be read: "-" for a group Setup made. */
        lstrcpyA(identity, "-");
        if (state.present) {
            lstrcpyA(identity, "?");
            *created = TRUE;
            return PORT_OK;
        }
        if (!scoped(line, sizeof(line), "CreateGroup", item->group, ",", "") ||
            !quoted(line, sizeof(line), backing) || !add(line, sizeof(line), ",0)]"))
            return PORT_FAILURE;
    } else {
        if (!state.present ||
            !scoped(line, sizeof(line), "ShowGroup", group.group, "", ",1,0)]")) {
            dde_refused = 1;
            return PORT_FAILURE;
        }
        d->start = GetTickCount();
        if (!transact(d, line, 0, XTYP_EXECUTE)) {
            dde_refused = d->error(d->instance) == DMLERR_NOTPROCESSED;
            return PORT_FAILURE;
        }
        if (remove) {
            if (!scoped(line, sizeof(line), "DeleteItem", item->name, "", ")]"))
                return PORT_FAILURE;
        } else {
            if (!program_command(command, sizeof(command), item) ||
                !scoped(line, sizeof(line), "AddItem", command, ",", "") ||
                !quoted(line, sizeof(line), item->name) ||
                !add(line, sizeof(line), ",,,,,") ||
                !quoted(line, sizeof(line), item->directory) ||
                !add(line, sizeof(line), ")]"))
                return PORT_FAILURE;
        }
    }
    d->start = GetTickCount();
    if (transact(d, line, 0, XTYP_EXECUTE)) {
        unsigned more = 8;
        /* Refused once no further copy has the name. The entry stays listed
         * while that is not seen. */
        if (remove)
            for (;;) {
                unsigned waits = 60;
                /* A dialog that opens now is waited out: the first copy is
                 * gone, and the helper's was what brings the next run. */
                while (progman_dialog() && waits--)
                    Sleep(2000);
                if (most && !--most)
                    break;
                d->start = GetTickCount();
                if (!transact(d, line, 0, XTYP_EXECUTE)) {
                    if (d->error(d->instance) != DMLERR_NOTPROCESSED ||
                        (defer_run && progman_dialog()))
                        return PORT_FAILURE;
                    break;
                }
                if (!--more)
                    return PORT_FAILURE;
            }
        *created = !remove;
        return PORT_OK;
    }
    if (d->error(d->instance) == DMLERR_NOTPROCESSED) {
        /* Gone already, save for the helper in its own run: that run was
         * started by the item, so it is still there to be tried again. */
        if (remove &&
            !(defer_run && !lstrcmpA(item->args, "/shellitems")))
            return PORT_NO_CHANGE;
        dde_refused = 1;
        return PORT_FAILURE;
    }
    if (!remove)
        *created = 1;
    return PORT_FAILURE;
}
#endif

/* identity holds the backing field of a created group. A group whose
 * field differs is another group under the product name and is kept. */
static enum setup_status dde_simple(struct dde *d, const struct shell_item *item,
                                    const char *backing, char *identity, int remove,
                                    int *created)
{
    struct group_state state;
    char command[2 * MAX_PATH + 4], macro[4 * MAX_PATH + 128];
#ifndef SETUP_INF_ENGINE
    enum setup_status status;
    int is_group = !item->name[0];
    if (d->blind)
        return dde_blind(d, item, backing, identity, remove, created);
    status = group_lookup(d, item, &state);
#else
    enum setup_status status = group_lookup(d, item, &state);
    int is_group = !item->name[0];
#endif
    *created = 0;
    if (status != PORT_OK && status != PORT_PENDING)
        return status;
    if (!remove && (is_group ? state.present : status == PORT_PENDING)) {
        dde_ours = is_group || listed_command(state.command, item);
        return PORT_CONFLICT;
    }
    if (remove && (!state.present || (!is_group && status == PORT_OK)))
        return PORT_NO_CHANGE;
    if (is_group) {
        if (remove && state.count)
            return PORT_PENDING;
#ifndef SETUP_INF_ENGINE
        /* A record from NT 3.50 names no backing: the group stays. */
        if (remove && (identity[0] == '-' || identity[0] == '?') && !identity[1])
            return PORT_OK;
#endif
        if (remove && lstrcmpiA(state.backing, identity)) {
            *created = -1;
            return PORT_CONFLICT;
        }
        if (remove) {
            if (!scoped(macro, sizeof(macro), "DeleteGroup", item->group, "", ",0)]"))
                return PORT_FAILURE;
        } else if (!scoped(macro, sizeof(macro), "CreateGroup", item->group, ",", "") ||
                   !quoted(macro, sizeof(macro), backing) || !add(macro, sizeof(macro), ",0)]"))
            return PORT_FAILURE;
    } else {
        if (!state.present) {
            dde_refused = 1;
            return PORT_FAILURE;
        }
        if (!scoped(macro, sizeof(macro), "ShowGroup", item->group, "", ",1,0)]"))
            return PORT_FAILURE;
        if (!transact(d, macro, 0, XTYP_EXECUTE)) {
            dde_refused = d->error(d->instance) == DMLERR_NOTPROCESSED;
            return PORT_FAILURE;
        }
        status = group_lookup(d, item, &state);
        if (!state.present || (status != PORT_OK && status != PORT_PENDING))
            return PORT_FAILURE;
        if (status == PORT_PENDING && !remove)
            return PORT_CONFLICT;
        if (status == PORT_OK && remove)
            return PORT_NO_CHANGE;
        if (!program_command(command, sizeof(command), item))
            return PORT_FAILURE;
        if (remove) {
            /* A same-name item with another command is not the listed item. */
            if (!listed_command(state.command, item)) {
                *created = -1;
                return PORT_CONFLICT;
            }
            if (!scoped(macro, sizeof(macro), "DeleteItem", item->name, "", ")]"))
                return PORT_FAILURE;
        } else if (!scoped(macro, sizeof(macro), "AddItem", command, ",", "") ||
                   !quoted(macro, sizeof(macro), item->name) ||
                   !add(macro, sizeof(macro), ",,,,,") ||
                   !quoted(macro, sizeof(macro), item->directory) ||
                   !add(macro, sizeof(macro), ")]"))
            return PORT_FAILURE;
    }
    d->start = GetTickCount();
    if (transact(d, macro, 0, XTYP_EXECUTE)) {
        *created = !remove;
    } else if (d->error(d->instance) != DMLERR_NOTPROCESSED) {
        /* An unacknowledged create may still land, so it stays listed.
         * Removal tolerates a listed entry that readback shows absent. The
         * logon run reads an unacknowledged delete back: the helper may be
         * gone. */
        if (!remove)
            *created = 1;
        else if (!defer_run)
            return PORT_FAILURE;
    } else {
        dde_refused = 1;
        if (!remove)
            return PORT_FAILURE;
    }
    status = read_back(d, item, &state, remove);
    if (status != PORT_OK && status != PORT_PENDING)
        return PORT_FAILURE;
    if (is_group && !remove && state.present)
        lstrcpyA(identity, state.backing);
    return (is_group ? state.present : status == PORT_PENDING) != remove
           ? PORT_OK : PORT_FAILURE;
}

typedef HRESULT (WINAPI *shell_init_com_fn)(LPVOID);
typedef void (WINAPI *shell_uninit_com_fn)(void);
typedef HRESULT (WINAPI *shell_create_com_fn)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
typedef int (WINAPI *shell_wide_fn)(UINT, DWORD, LPCSTR, int, LPWSTR, int);

static const GUID shell_link_id = { 0x00021401, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID shell_link_a = { 0x000214EE, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID shell_persist = { 0x0000010B, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

/* A loaded link whose target, arguments or directory differ. */
#define LINK_DIFFERS S_FALSE

static HRESULT link_access(shell_create_com_fn create, const WCHAR *path,
                           const struct shell_item *item, int save)
{
    IShellLinkA *link;
    IPersistFile *file;
    WIN32_FIND_DATAA found;
    char value[MAX_PATH];
    HRESULT hr = create(&shell_link_id, NULL, CLSCTX_INPROC_SERVER, &shell_link_a,
                        (void **)&link);
    if (FAILED(hr))
        return hr;
    hr = link->lpVtbl->QueryInterface(link, &shell_persist, (void **)&file);
    if (SUCCEEDED(hr)) {
        if (save) {
            hr = link->lpVtbl->SetPath(link, item->target);
            if (SUCCEEDED(hr))
                hr = link->lpVtbl->SetArguments(link, item->args);
            if (SUCCEEDED(hr))
                hr = link->lpVtbl->SetWorkingDirectory(link, item->directory);
            if (SUCCEEDED(hr))
                hr = file->lpVtbl->Save(file, path, TRUE);
        } else {
            hr = file->lpVtbl->Load(file, path, STGM_READ);
            if (SUCCEEDED(hr) &&
                (link->lpVtbl->GetPath(link, value, MAX_PATH, &found, SLGP_RAWPATH) != S_OK ||
                 lstrcmpiA(value, item->target) ||
                 link->lpVtbl->GetArguments(link, value, MAX_PATH) != S_OK ||
                 lstrcmpA(value, item->args) ||
                 link->lpVtbl->GetWorkingDirectory(link, value, MAX_PATH) != S_OK ||
                 lstrcmpiA(value, item->directory)))
                hr = LINK_DIFFERS;
        }
        file->lpVtbl->Release(file);
    }
    link->lpVtbl->Release(link);
    return hr;
}

/* Save (and read back) or only read back the link at path under COM. */
static HRESULT link_session(const struct shell_item *item, const char *path, int save)
{
    shell_init_com_fn init;
    shell_uninit_com_fn uninit;
    shell_create_com_fn create;
    shell_wide_fn wide_path;
    WCHAR wide[MAX_PATH];
    HRESULT hr;
    init = (shell_init_com_fn)real_resolve("ole32.dll", "CoInitialize", OS_NT40);
    uninit = (shell_uninit_com_fn)real_resolve("ole32.dll", "CoUninitialize", OS_NT40);
    create = (shell_create_com_fn)real_resolve("ole32.dll", "CoCreateInstance", OS_NT40);
    wide_path = (shell_wide_fn)real_resolve("kernel32.dll", "MultiByteToWideChar", OS_NT31);
    if (!init || !uninit || !create || !wide_path ||
        !wide_path(CP_ACP, 0, path, -1, wide, MAX_PATH) || FAILED(init(NULL)))
        return E_FAIL;
    hr = save ? link_access(create, wide, item, 1) : S_OK;
    if (SUCCEEDED(hr))
        hr = link_access(create, wide, item, 0);
    uninit();
    return hr;
}

/* A power cut soon after the shell saved a link can leave its name with an
 * empty file or with zeros (read on Windows 7). */
static int blank_link(const char *path)
{
    BYTE data[256];
    DWORD got = 0, i;
    BOOL ok;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        ok = ReadFile(h, data, sizeof(data), &got, NULL);
        for (i = 0; ok && i < got; ++i)
            ok = !data[i];
    } while (ok && got);
    CloseHandle(h);
    return ok;
}

/* The file starts as a link does: the size of its header and its class. */
static int link_header(const char *path)
{
    DWORD head[2] = { 0, 0 }, got = 0;
    BOOL ok;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    ok = ReadFile(h, head, sizeof(head), &got, NULL);
    CloseHandle(h);
    return ok && got == sizeof(head) && head[0] == 0x4c && head[1] == 0x21401;
}

/* The names a link is staged under. A file of somebody else keeps the name
 * it has, and the next one is used. */
#define STAGES 3

static int stage_name(char *stage, const char *path, unsigned n)
{
    static const char *const ends[STAGES] = { ".new", ".ne1", ".ne2" };
    stage[0] = 0;
    return add(stage, MAX_PATH, path) && add(stage, MAX_PATH, ends[n]);
}

/* Whether a staged link of this item is left beside it. A stage that is
 * neither blank, as a cut leaves it, nor loads as the item is not Setup's
 * write. */
static int own_stage(const struct shell_item *item, const char *path, char *stage)
{
    unsigned n;
    DWORD attr;
    for (n = 0; n < STAGES; ++n) {
        if (!stage_name(stage, path, n))
            return -1;
        attr = GetFileAttributesA(stage);
        if (attr == (DWORD)-1) {
            if (!absent_error(GetLastError()))
                return -1;
        } else if (!(attr & FILE_ATTRIBUTE_DIRECTORY) &&
                   (blank_link(stage) || link_session(item, stage, 0) == S_OK))
            return 1;
    }
    return 0;
}

static int drop_stages(const struct shell_item *item, const char *path)
{
    char stage[MAX_PATH];
    unsigned n;
    for (n = 0; n < STAGES; ++n) {
        int own = own_stage(item, path, stage);
        if (own <= 0)
            return !own;
        if (!DeleteFileA(stage))
            return 0;
    }
    return !own_stage(item, path, stage);
}

/* Delete what a cut left at the staged names: a blank file, this item's
 * link, or a link that does not load any more. A readable link and any other
 * file of somebody else stay. */
static void drop_torn_stages(const struct shell_item *item, const char *path)
{
    char stage[MAX_PATH];
    unsigned n;
    HRESULT hr;
    for (n = 0; n < STAGES; ++n) {
        if (!stage_name(stage, path, n) || GetFileAttributesA(stage) == (DWORD)-1)
            continue;
        hr = link_session(item, stage, 0);
        if (blank_link(stage) || hr == S_OK || (hr != LINK_DIFFERS && link_header(stage)))
            DeleteFileA(stage);
    }
}

/* The first staged name that is free, made by this run: only such a file is
 * written, and deleted again after a failure. */
static int reserve_stage(const char *path, char *stage)
{
    HANDLE h;
    unsigned n;
    for (n = 0; n < STAGES && stage_name(stage, path, n); ++n) {
        h = CreateFileA(stage, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE)
            return CloseHandle(h) != 0;
        /* A folder of that name answers access denied. */
        if (GetFileAttributesA(stage) == (DWORD)-1)
            return 0;
    }
    return 0;
}

/* A new link is saved and checked under a staged name beside the item,
 * then published by a rename that does not replace. A same-name link that
 * appears meanwhile is kept and the stage is dropped. */
static enum setup_status link_publish(const struct shell_item *item, const char *path,
                                      int *created)
{
    char stage[MAX_PATH];
    DWORD error;
    /* A stage an interrupted run left goes first. */
    if (!drop_stages(item, path) || !reserve_stage(path, stage))
        return PORT_FAILURE;
    if (link_session(item, stage, 1) != S_OK) {
        DeleteFileA(stage);
        return PORT_FAILURE;
    }
    /* A cut after the rename must not leave a link that nothing can read. */
    if (!flush_handle(stage)) {
        DeleteFileA(stage);
        return PORT_FAILURE;
    }
    if (!MoveFileA(stage, path)) {
        error = GetLastError();
        DeleteFileA(stage);
        return error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS
               ? PORT_CONFLICT : PORT_FAILURE;
    }
    *created = 1;
    return link_session(item, path, 0) == S_OK ? PORT_OK : PORT_FAILURE;
}

static enum setup_status menu_simple(const struct shell_item *item, const char *path,
                                     int remove, int *created)
{
    DWORD attr;
    HRESULT hr;
    *created = 0;
    /* Removal is settled only once no staged link of the item remains. */
    if (remove && item->name[0] && !drop_stages(item, path))
        return PORT_FAILURE;
    attr = GetFileAttributesA(path);
    if (attr == (DWORD)-1) {
        if (!absent_error(GetLastError()))
            return PORT_FAILURE;
        if (remove)
            return PORT_NO_CHANGE;
    } else {
        if (!remove)
            return PORT_CONFLICT;
        if (!!(attr & FILE_ATTRIBUTE_DIRECTORY) != !item->name[0])
            return PORT_CONFLICT;
        if (!item->name[0]) {
            if (!RemoveDirectoryA(path))
                return PORT_PENDING;
        } else {
            /* A replaced link at the saved path is not deleted. */
            hr = link_session(item, path, 0);
            if (hr == LINK_DIFFERS) {
                *created = -1;
                return PORT_CONFLICT;
            }
            if (hr != S_OK || !DeleteFileA(path))
                return PORT_FAILURE;
        }
        return GetFileAttributesA(path) == (DWORD)-1 && absent_error(GetLastError())
               ? PORT_OK : PORT_FAILURE;
    }
    if (!item->name[0]) {
        *created = CreateDirectoryA(path, NULL) != 0;
        return *created ? PORT_OK : PORT_FAILURE;
    }
    return link_publish(item, path, created);
}

static int account_sid(DWORD *sid)
{
    typedef BOOL (WINAPI *query_fn)(HANDLE, TOKEN_INFORMATION_CLASS, LPVOID, DWORD, PDWORD);
    union {
        TOKEN_USER user;
        DWORD space[24];
    } token_user;
    HANDLE token;
    DWORD bytes;
    BOOL ok;
    query_fn query = (query_fn)real_resolve("advapi32.dll", "GetTokenInformation", OS_NT31);
    if (!query || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return 0;
    ok = query(token, TokenUser, &token_user, sizeof(token_user), &bytes);
    CloseHandle(token);
    if (!ok || !IsValidSid(token_user.user.User.Sid) ||
        GetLengthSid(token_user.user.User.Sid) > 17 * sizeof(DWORD))
        return 0;
    {
        DWORD i, size = GetLengthSid(token_user.user.User.Sid);
        for (i = 0; i < size; ++i)
            ((BYTE *)sid)[i] = ((const BYTE *)token_user.user.User.Sid)[i];
    }
    return 1;
}

static int same_account(const struct shell_record *rec)
{
    DWORD sid[17];
    return account_sid(sid) && IsValidSid((PSID)rec->sid) &&
           EqualSid((PSID)sid, (PSID)rec->sid);
}

#define SHELL_LIST_FORMAT 4
#define NO_LIST 2 /* prior_pending: the plan created the list. */

static int shell_work_list(const struct real_system *r, struct shell_record *rec, int monitor,
                           DWORD devices, unsigned long transaction)
{
    unsigned i;
    const char *client = r->os <= OS_NT35 ? "RDCHCFN.EXE" : "RDCHCF32.EXE";
    char readme[MAX_PATH];
    zero(rec, sizeof(*rec));
    rec->format = SHELL_LIST_FORMAT;
    rec->transaction = transaction;
    rec->prior_pending = NO_LIST;
    rec->route = r->os == OS_NT40 ? SHELL_START_MENU : SHELL_PROGRAM_MANAGER;
    rec->wanted = ((1UL << TOUCHPAD) - 1) | (devices & DEVICE_ITEMS);
    if (monitor)
        rec->wanted |= 1UL << MONITOR;
    if (rec->route == SHELL_PROGRAM_MANAGER) {
        if (!account_sid(rec->sid))
            return 0;
        rec->pending = 1;
        rec->wanted |= 1UL << HELPER;
    }
    for (i = 0; i < SETUP_SHELL_ITEMS; ++i) {
        lstrcpyA(rec->items[i].group, i < MONITOR ? product : startup);
        lstrcpyA(rec->items[i].name, shell_names[i]);
        if (!local_path(r->install_dir))
            return 0;
        lstrcpyA(rec->items[i].directory, r->install_dir);
    }
    if (!joined(readme, r->install_dir, "README.TXT") ||
        !quoted(rec->items[README].args, MAX_PATH, readme) ||
        !joined(rec->items[README].target, r->system_root, "SYSTEM32\\NOTEPAD.EXE") ||
        !joined(rec->items[SETTINGS].target, r->install_dir, client) ||
        !joined(rec->items[REMOVE].target, r->install_dir, "SETUP.EXE") ||
        !joined(rec->items[TOUCHPAD].target, r->install_dir, client) ||
        !joined(rec->items[CALIBRATE].target, r->install_dir, client) ||
        !joined(rec->items[MONITOR].target, r->install_dir, "RDCHMON.EXE") ||
        !joined(rec->items[HELPER].target, r->install_dir, "SETUP.EXE"))
        return 0;
    lstrcpyA(rec->items[REMOVE].args, "/uninstall");
    lstrcpyA(rec->items[TOUCHPAD].args, "/touchpad");
    lstrcpyA(rec->items[CALIBRATE].args, "/calibrate");
    lstrcpyA(rec->items[HELPER].args, "/shellitems");
    return 1;
}

static int shell_list_valid(const struct real_system *r, const struct shell_record *rec)
{
    unsigned i;
    if (rec->format != SHELL_LIST_FORMAT || rec->pending > 1 || rec->prior_pending > NO_LIST ||
        rec->route != (DWORD)(r->os == OS_NT40 ? SHELL_START_MENU : SHELL_PROGRAM_MANAGER) ||
        (rec->wanted & ~((1UL << SETUP_SHELL_ITEMS) - 1)) ||
        (rec->prior_wanted & ~((1UL << SETUP_SHELL_ITEMS) - 1)) ||
        (rec->created & ~rec->wanted & ~DEVICE_ITEMS) ||
        (rec->added & ~rec->created) || (rec->unsettled & ~rec->created) ||
        !bounded(rec->group, sizeof(rec->group)))
        return 0;
    for (i = 0; i < SETUP_SHELL_ITEMS; ++i) {
        const struct shell_item *item = &rec->items[i];
        if (!bounded(item->group, sizeof(item->group)) ||
            lstrcmpA(item->group, i < MONITOR ? product : startup) ||
            !bounded(item->name, sizeof(item->name)) || lstrcmpA(item->name, shell_names[i]) ||
            !bounded(item->target, sizeof(item->target)) || (i && !local_path(item->target)) ||
            !bounded(item->args, sizeof(item->args)) ||
            !bounded(item->directory, sizeof(item->directory)) ||
            lstrcmpiA(item->directory, r->install_dir))
            return 0;
        if (rec->route == SHELL_START_MENU && (rec->created & (1UL << i)) &&
            (!bounded(rec->paths[i], MAX_PATH) || !local_path(rec->paths[i])))
            return 0;
    }
    return 1;
}

/* Items whose unacknowledged create this process sent. */
static DWORD sent_unsettled;

#ifndef SETUP_INF_ENGINE
/* 1 when Setup's item stands in the other of its two groups, -1 without an
 * answer. Nothing is changed there: nothing proves which group a delete
 * would reach. */
static int in_other_group(struct dde *d, const struct shell_item *item, unsigned i)
{
    struct group_state state;
    struct shell_item other = *item;
    enum setup_status status;
    lstrcpyA(other.group, i < MONITOR ? startup : product);
    state.command[0] = 0;
    d->start = GetTickCount();
    status = group_lookup(d, &other, &state);
    if ((status == PORT_PENDING || status == PORT_CONFLICT) &&
        listed_command(state.command, &other))
        return 1;
    return status == PORT_FAILURE ? -1 : 0;
}
#endif

enum shell_work { SCHEDULE_SHELL = 1, RUN_SHELL, REMOVE_SHELL, REVERSE_SHELL };

#ifndef SETUP_INF_ENGINE
/* NT 3.50 cannot be asked whether a create without an answer landed. The
 * logon run sends such an item again, and a run that schedules the helper
 * sends the helper. The entry stays listed meanwhile. */
static DWORD sent_anew(const struct real_system *r, const struct shell_record *rec,
                       const struct dde *d, unsigned i)
{
    DWORD bit = 1UL << i;
    if (rec->route != SHELL_PROGRAM_MANAGER || !d->blind || !(rec->created & rec->unsettled & bit) || (sent_unsettled & bit) ||
        !rec->items[i].name[0])
        return 0;
    return (i == HELPER ? r->shell_work_kind == SCHEDULE_SHELL : defer_run) ? bit : 0;
}
#endif

static enum setup_status change_item(struct real_system *r, struct shell_record *rec,
                                      struct dde *d, unsigned i, int remove)
{
    DWORD bit = 1UL << i;
    enum setup_status status;
    int created = 0;
    struct shell_item *item = &rec->items[i];
    char backing[MAX_PATH];
#ifndef SETUP_INF_ENGINE
    DWORD again = remove ? 0 : sent_anew(r, rec, d, i);

    if (remove ? !(rec->created & bit) : (!(rec->wanted & bit) || (rec->created & bit & ~again)))
        return PORT_NO_CHANGE;
#else

    if (remove ? !(rec->created & bit)
               : (!(rec->wanted & bit) || (rec->created & bit)))
        return PORT_NO_CHANGE;
#endif
    if (rec->route == SHELL_PROGRAM_MANAGER) {
        /* Windows' drive, whatever folder was chosen: the record is there. */
        if (!joined(backing, r->system_root, "RDCHID\\RDCWHID.GRP"))
            return PORT_FAILURE;
#ifndef SETUP_INF_ENGINE
        /* Nothing is sent while a dialog is open: Program Manager can then
         * put an item into another group than the one asked for. */
        if (defer_run && (run_deferred == 2 || !real_shell_wait(r))) {
            run_deferred = 2;
            return PORT_NO_CHANGE;
        }
#endif
        d->start = GetTickCount();
        dde_refused = 0;
#ifndef SETUP_INF_ENGINE
        rec->created &= ~again;
#endif
        dde_ours = 0;
        status = dde_simple(d, item, backing, rec->group, remove, &created);
        if (!remove && status == PORT_CONFLICT && !created && dde_ours) {
            /* A group that is there takes the items, and a removal leaves it
             * where it is. An item of Setup's own is listed again. */
            if (!item->name[0])
                return PORT_NO_CHANGE;
            created = 1;
            status = PORT_OK;
        }
#ifndef SETUP_INF_ENGINE
        if (created <= 0)
            rec->created |= again;
        else if (status == PORT_OK)
            rec->unsettled &= ~again;
#endif
        if (defer_run && status == PORT_FAILURE && !dde_refused && run_deferred != 2) {
            run_deferred = 1;
#ifndef SETUP_INF_ENGINE
            /* An add that went to the other group would go there at every
             * logon: that is told. */
            if (!remove && item->name[0] && in_other_group(d, item, i) == 1)
                told = 1;
            /* Missing again at a later logon: that is told, and tried on. */
            if (!remove && (unread_before & bit))
                told = 1;
#endif
        }
    } else {
        if ((!remove && !link_path(r, item->group, item->name, rec->paths[i])) ||
            !ordinary_path(rec->paths[i]))
            return PORT_FAILURE;
        status = menu_simple(item, rec->paths[i], remove, &created);
    }
    /* On removal a kept replacement (created < 0) leaves the list and is
     * reported. Any other conflict leaves the removal unestablished. */
    if (remove && status == PORT_CONFLICT && created >= 0)
        status = PORT_FAILURE;
    /* An unacknowledged create can still land, so an absent read in the
     * session that sent it does not end its entry. */
    if (remove && status == PORT_NO_CHANGE && (rec->unsettled & bit))
        return PORT_PENDING;
    if (created > 0 || (remove && (status == PORT_OK || status == PORT_NO_CHANGE || created < 0))) {
#ifndef SETUP_INF_ENGINE
        if (remove && status != PORT_CONFLICT && rec->route == SHELL_PROGRAM_MANAGER &&
            r->shell_work_kind != RUN_SHELL &&
            (i == HELPER || i == MONITOR || (d->blind && i != PRODUCT)))
            stored_forget(item);
#endif
        rec->created ^= bit;
        if (remove) {
            rec->added &= ~bit;
            rec->unsettled &= ~bit;
        } else {
            rec->added |= bit;
            /* A link is a file of this process and cannot land later. */
            if (status != PORT_OK && rec->route == SHELL_PROGRAM_MANAGER) {
                rec->unsettled |= bit;
                sent_unsettled |= bit;
            }
        }
        if (real_shell_record(r, rec, sizeof(*rec), 1) != PORT_OK) {
            told = 1;
            return PORT_FAILURE;
        }
    }
    return status;
}

/* Settle the unacknowledged creates of an earlier session. That session's
 * conversation has ended, so Program Manager has handled every execute it
 * sent; a readback now shows the item or proves it absent for good. */
static enum setup_status settle_listed(struct real_system *r, struct shell_record *rec,
                                       struct dde *d)
{
    struct group_state state;
    enum setup_status status, result = PORT_OK;
    DWORD bit, before = rec->unsettled;
    unsigned i;
    for (i = 0; i < SETUP_SHELL_ITEMS; ++i) {
        bit = 1UL << i;
        if (!(rec->unsettled & bit) || (sent_unsettled & bit))
            continue;
#ifndef SETUP_INF_ENGINE
        if (d->blind) {
            /* Nothing tells whether it landed: the logon run adds it again,
             * which can stand beside one that did. The helper stays listed, so that
             * it is still deleted. */
            /* A group is looked for among the names. A wanted item stays
             * unsettled until the logon run has sent it again, whatever
             * other runs come between; the helper runs that run itself. */
            if (rec->items[i].name[0]) {
                if (i == HELPER ? r->shell_work_kind != SCHEDULE_SHELL :
                    r->shell_work_kind == REMOVE_SHELL || r->shell_work_kind == REVERSE_SHELL ||
                    !(rec->wanted & bit))
                    rec->unsettled &= ~bit;
            } else {
                status = group_lookup(d, &rec->items[i], &state);
                if (status != PORT_OK) {
                    result = PORT_FAILURE;
                } else {
                    rec->unsettled &= ~bit;
                    if (!state.present) {
                        rec->created &= ~bit;
                        rec->added &= ~bit;
                    }
                }
            }
            continue;
        }
#endif
        status = group_lookup(d, &rec->items[i], &state);
        if (status == PORT_PENDING || (!rec->items[i].name[0] && status == PORT_OK && state.present))
            rec->unsettled &= ~bit;
        else if (status == PORT_OK) {
            rec->unsettled &= ~bit;
            rec->created &= ~bit;
            rec->added &= ~bit;
        } else if (status != PORT_CONFLICT || result == PORT_FAILURE)
            result = PORT_FAILURE;
        else
            result = PORT_CONFLICT;
    }
    if (rec->unsettled != before && real_shell_record(r, rec, sizeof(*rec), 1) != PORT_OK) {
        told = 1;
        return PORT_FAILURE;
    }
    return result;
}

/* The log tells what became of an item. */
static void shell_note(struct real_system *r, unsigned i, enum setup_status status)
{
    r->shell_seen |= 1U << i;
    r->shell_status[i] = status;
}

static enum setup_status shell_change(struct real_system *r, struct shell_record *rec,
                                      struct dde *d, unsigned i, int remove)
{
    enum setup_status status = change_item(r, rec, d, i, remove);
    if (status != PORT_NO_CHANGE)
        shell_note(r, i, status);
    return status;
}

#ifndef SETUP_INF_ENGINE
/* Whether a helper that Setup's list does not name is Setup's: PORT_PENDING
 * where every item of its name has the whole command, PORT_OK where there is
 * none, PORT_CONFLICT where one has another command. NT 3.50 tells only what
 * is stored. */
static enum setup_status helper_there(struct dde *d, const struct shell_item *item)
{
    struct group_state state;
    enum setup_status status;
    unsigned own, other;
    if (d->blind) {
        if (stored_items(item, &own, &other, EXACT) < 0)
            return PORT_FAILURE;
        return other ? PORT_CONFLICT : own ? PORT_PENDING : PORT_OK;
    }
    d->start = GetTickCount();
    status = group_lookup(d, item, &state);
    if (status == PORT_PENDING && !listed_command(state.command, item))
        return PORT_CONFLICT;
    return status;
}
#endif

static enum setup_status shell_report(enum setup_status prior, enum setup_status next)
{
    if (prior == PORT_FAILURE || next == PORT_FAILURE)
        return PORT_FAILURE;
    if (prior == PORT_PENDING || next == PORT_PENDING)
        return PORT_PENDING;
    if (prior == PORT_CONFLICT || next == PORT_CONFLICT)
        return PORT_CONFLICT;
    return PORT_OK;
}


/* Whether the product folder holds anything other than keep. Contents
 * that cannot be listed count as held. */
static int folder_held(const char *dir, const char *keep)
{
    WIN32_FIND_DATAA entry;
    char pattern[MAX_PATH];
    const char *leaf = keep, *p;
    HANDLE find;
    int held = 0;
    pattern[0] = 0;
    if (!add(pattern, sizeof(pattern), dir) || !add(pattern, sizeof(pattern), "\\*"))
        return 1;
    for (p = keep; *p; ++p)
        if (*p == '\\')
            leaf = p + 1;
    find = FindFirstFileA(pattern, &entry);
    if (find == INVALID_HANDLE_VALUE)
        return !absent_error(GetLastError());
    do {
        if (lstrcmpA(entry.cFileName, ".") && lstrcmpA(entry.cFileName, "..") &&
            (!*keep || lstrcmpiA(entry.cFileName, leaf)))
            held = 1;
    } while (!held && FindNextFileA(find, &entry));
    if (!held && GetLastError() != ERROR_NO_MORE_FILES)
        held = 1;
    FindClose(find);
    return held;
}

/* Whether the created product group or folder holds anything other than
 * the listed Uninstall item. Its staged link, which an interrupted run can
 * leave, is dropped first; one that is not Setup's counts as content. */
static int container_held(struct shell_record *rec, struct dde *d)
{
    struct group_state state;
    enum setup_status status;
    if (!(rec->created & (1UL << PRODUCT)))
        return 0;
    /* A drive letter that now leads elsewhere holds nothing of Setup's. */
    if (rec->route != SHELL_PROGRAM_MANAGER && ordinary_path(rec->paths[REMOVE]))
        (void)drop_stages(&rec->items[REMOVE], rec->paths[REMOVE]);
    if (rec->route != SHELL_PROGRAM_MANAGER)
        return folder_held(rec->paths[PRODUCT], rec->paths[REMOVE]);
#ifndef SETUP_INF_ENGINE
    /* Its items cannot be asked for: the group is left in any case. */
    if (d->blind)
        return 0;
#endif
    status = group_lookup(d, &rec->items[REMOVE], &state);
    if (status != PORT_OK && status != PORT_PENDING)
        return 1;
    return state.present && state.count > (status == PORT_PENDING ? 1U : 0U);
}

/* Remove the listed entries in mask. The Uninstall item stays for a retry
 * until every other entry is gone and the product container holds nothing
 * else, and the container goes last. */
static enum setup_status remove_listed(struct real_system *r, struct shell_record *rec,
                                       struct dde *d, DWORD mask)
{
    const DWORD remove_bit = 1UL << REMOVE;
    enum setup_status result = PORT_OK;
    unsigned i;
    for (i = SETTINGS; i < SETUP_SHELL_ITEMS; ++i)
        if (i != REMOVE && (mask & (1UL << i)))
            result = shell_report(result, shell_change(r, rec, d, i, 1));
    if ((mask & remove_bit) && (rec->created & remove_bit)) {
        if (result == PORT_FAILURE || result == PORT_PENDING)
            return result;
        if (container_held(rec, d)) {
            r->shell_seen |= 1U << REMOVE;
            r->shell_status[REMOVE] = PORT_PENDING;
            return PORT_PENDING;
        }
        result = shell_report(result, shell_change(r, rec, d, REMOVE, 1));
    }
    /* The container stays while an entry in it is unresolved. */
    if ((mask & (1UL << PRODUCT)) && !(rec->created & remove_bit) &&
        result != PORT_FAILURE && result != PORT_PENDING)
        result = shell_report(result, shell_change(r, rec, d, PRODUCT, 1));
    return result;
}

/* Remove the created device-type items the list no longer wants. */
static enum setup_status retire_unwanted(struct real_system *r, struct shell_record *rec,
                                         struct dde *d)
{
    enum setup_status result = PORT_OK;
    unsigned i;
    for (i = TOUCHPAD; i <= CALIBRATE; ++i)
        if (rec->created & ~rec->wanted & (1UL << i))
            result = shell_report(result, shell_change(r, rec, d, i, 1));
    return result;
}

#ifndef SETUP_INF_ENGINE
/* Before the logon run calls the work done: every wanted item is read from
 * its own group, whatever the list says of it. */
static enum setup_status confirm_items(struct real_system *r, struct shell_record *rec,
                                       struct dde *d)
{
    struct group_state state;
    enum setup_status status, result = PORT_OK;
    DWORD bit, before = rec->created;
    unsigned i;
    if (d->blind)
        return PORT_OK;
    for (i = 0; i <= MONITOR && run_deferred != 2; ++i) {
        bit = 1UL << i;
        if (!(rec->wanted & bit))
            continue;
        if (rec->items[i].name[0]) {
            int stray = in_other_group(d, &rec->items[i], i);
            if (stray > 0)
                result = shell_report(result, PORT_CONFLICT);
            else if (stray < 0 && run_deferred != 2)
                run_deferred = 1;
        }
        d->start = GetTickCount();
        status = group_lookup(d, &rec->items[i], &state);
        if (status != PORT_OK && status != PORT_PENDING) {
            result = shell_report(result, status);
            if (status == PORT_FAILURE && run_deferred != 2)
                run_deferred = 1;
        } else if (!(rec->items[i].name[0] ? status == PORT_PENDING : state.present)) {
            if (rec->created & bit) {
                rec->created &= ~bit;
                rec->added &= ~bit;
                rec->unsettled &= ~bit;
                if (run_deferred != 2)
                    run_deferred = 1;
            }
        } else if (rec->items[i].name[0] && !listed_command(state.command, &rec->items[i]))
            result = shell_report(result, PORT_CONFLICT);
    }
    if (rec->created != before && real_shell_record(r, rec, sizeof(*rec), 1) != PORT_OK) {
        told = 1;
        return PORT_FAILURE;
    }
    return result;
}
#endif

static enum setup_status process_shell_work(struct real_system *r, enum shell_work work,
                                            int monitor, DWORD devices,
                                            unsigned long transaction)
{
    struct shell_record *rec;
    struct dde d;
    HANDLE heap = GetProcessHeap();
    enum setup_status result, status;
    unsigned i;
    DWORD mask = ~0UL;
    int program_manager = r->os < OS_NT40;
    int opened = 0;
    int failed = 0;
    int unlisted = 0;

    if (!heap || r->os < OS_NT31 || r->os > OS_NT40)
        return PORT_FAILURE;
    rec = HeapAlloc(heap, 0, sizeof(*rec));
    if (!rec)
        return PORT_FAILURE;
    result = real_shell_record(r, rec, sizeof(*rec), 0);
    if (result == PORT_NO_CHANGE) {
        if (work != SCHEDULE_SHELL)
            goto done;
        result = PORT_FAILURE;
        if (!shell_work_list(r, rec, monitor, devices, transaction) ||
            real_shell_record(r, rec, sizeof(*rec), 1) != PORT_OK)
            goto done;
    } else if (result == PORT_CONFLICT || (result == PORT_OK && !shell_list_valid(r, rec))) {
        /* A damaged list, or one saved for another route or directory, names
         * nothing that can be deleted. Removal reports it and erases the list
         * so that it does not hold the driver removal. */
        result = PORT_FAILURE;
        if (work == REMOVE_SHELL) {
            result = PORT_CONFLICT;
            goto erase;
        }
        goto done;
    } else if (result != PORT_OK) {
        /* An unreadable list (I/O or access failure) holds the work; the
         * next run retries it. */
        result = PORT_FAILURE;
        goto done;
    } else if (work == SCHEDULE_SHELL && rec->transaction != transaction) {
        /* A later plan over an existing list reverses only what it adds. */
        rec->transaction = transaction;
        rec->added = 0;
        rec->prior_pending = rec->pending;
        rec->prior_wanted = rec->wanted;
        result = real_shell_record(r, rec, sizeof(*rec), 1);
        if (result != PORT_OK)
            goto done;
    }
    /* Only Program Manager can complete a create of an earlier session. */
    if (rec->route != SHELL_PROGRAM_MANAGER)
        rec->unsettled = 0;
    if (work == SCHEDULE_SHELL &&
        (rec->wanted & DEVICE_ITEMS) != (devices & DEVICE_ITEMS)) {
        /* The plan's device types changed. On NT 3.x the helper adds and
         * removes the items at the next logon of the saved account. */
        rec->wanted = (rec->wanted & ~DEVICE_ITEMS) | (devices & DEVICE_ITEMS);
        if (program_manager)
            rec->pending = 1;
        result = real_shell_record(r, rec, sizeof(*rec), 1);
        if (result != PORT_OK)
            goto done;
    }
    if (work == REVERSE_SHELL) {
        if (rec->transaction != transaction) {
            result = PORT_NO_CHANGE;
            goto done;
        }
#ifndef SETUP_INF_ENGINE
        /* The power can go when Program Manager has the helper and Setup's
         * list does not name it yet. The helper would stay without its
         * program, so a first installation that had begun with it looks. */
        if (rec->route == SHELL_PROGRAM_MANAGER && r->shell == SHELL_PROGRAM_MANAGER && rec->pending &&
            rec->prior_pending == NO_LIST && !rec->created && same_account(rec))
            unlisted = 1;
#endif
        /* The helper an earlier install scheduled is still owed. */
        mask = rec->added;
        if (rec->prior_pending != NO_LIST && rec->prior_pending)
            mask &= ~(1UL << HELPER);
        rec->added &= mask;
        rec->pending = rec->prior_pending == NO_LIST ? 0 : rec->prior_pending;
        if (rec->prior_pending != NO_LIST)
            rec->wanted = rec->prior_wanted;
        /* A run that is cut off before the helper is gone looks again. */
        result = unlisted ? PORT_OK : real_shell_record(r, rec, sizeof(*rec), 1);
        if (result != PORT_OK)
            goto done;
        if (rec->prior_pending == NO_LIST && !rec->created && !unlisted)
            goto erase;
        if (!mask && !unlisted) {
            result = PORT_OK;
            goto done;
        }
    }
    if (work == REMOVE_SHELL && rec->pending) {
        rec->pending = 0;
        result = real_shell_record(r, rec, sizeof(*rec), 1);
        if (result != PORT_OK)
            goto done;
    }
#ifndef SETUP_INF_ENGINE
    /* Program Manager stores a delete when Windows ends. After a power cut
     * the helper is there again, although its entry has gone. */
    if (program_manager && (work == RUN_SHELL || work == REMOVE_SHELL) &&
        !(rec->created & (1UL << HELPER)) && same_account(rec)) {
        unsigned own, other;
        if (stored_items(&rec->items[HELPER], &own, &other, 0) > 0 && own && !other) {
            rec->wanted |= 1UL << HELPER;
            rec->created |= 1UL << HELPER;
        }
    }
#endif
    /* With nothing listed, no account owes cleanup. */
    if (work == REMOVE_SHELL && !rec->created)
        goto erase;
    if (program_manager && !same_account(rec)) {
        result = PORT_PENDING;
        goto done;
    }
    if (work == RUN_SHELL && !rec->pending && !(rec->created & (1UL << HELPER))) {
        result = PORT_NO_CHANGE;
        goto done;
    }
    if (program_manager) {
        if (r->shell != SHELL_PROGRAM_MANAGER) {
            result = PORT_FAILURE;
            goto done;
        }
#ifndef SETUP_INF_ENGINE
        if (defer_run && !real_shell_wait(r)) {
            run_deferred = 2;
            goto done;
        }
#endif
        if (!dde_open(&d)) {
#ifndef SETUP_INF_ENGINE
            /* The logon run leaves its items to the next logon. What else it
             * has to finish is done by then. */
            if (defer_run && shell_unreachable) {
                run_deferred = 2;
                goto done;
            }
#endif
#ifndef SETUP_INF_ENGINE
            /* Nothing says that it is there: that does not hold the undo. */
            if (unlisted) {
                shell_note(r, HELPER, PORT_FAILURE);
                goto erase;
            }
#endif
            result = PORT_FAILURE;
            goto done;
        }
        opened = 1;
        unread_before = rec->unsettled;
        status = settle_listed(r, rec, &d);
        if (status != PORT_OK) {
            /* Two rows of one name stay: that is told, not waited for. */
            result = PORT_FAILURE;
            if (defer_run && status == PORT_FAILURE && run_deferred != 2)
                run_deferred = 1;
            goto done;
        }
    } else if (r->shell != SHELL_START_MENU || work == RUN_SHELL) {
        result = PORT_FAILURE;
        goto done;
    }
#ifndef SETUP_INF_ENGINE
    if (unlisted) {
        status = helper_there(&d, &rec->items[HELPER]);
        if (status != PORT_PENDING) {
            if (status != PORT_OK)
                shell_note(r, HELPER, status);
            goto erase;
        }
        rec->created |= 1UL << HELPER;
        rec->added |= 1UL << HELPER;
        mask |= 1UL << HELPER;
    }
#endif
    if (work == REMOVE_SHELL || work == REVERSE_SHELL) {
        result = remove_listed(r, rec, &d, mask);
        if (!rec->created && (result == PORT_OK || result == PORT_CONFLICT) &&
            (work == REMOVE_SHELL || rec->prior_pending == NO_LIST))
            goto erase;
    } else if (program_manager && work == SCHEDULE_SHELL) {
        result = rec->pending ? shell_change(r, rec, &d, HELPER, 0) : PORT_NO_CHANGE;
        if (rec->pending && (result == PORT_OK || result == PORT_NO_CHANGE))
            result = PORT_PENDING;
    } else {
        result = PORT_OK;
        if (work != RUN_SHELL || rec->pending) {
            result = retire_unwanted(r, rec, &d);
            status = shell_change(r, rec, &d, PRODUCT, 0);
            result = shell_report(result, status);
            if (status == PORT_OK || status == PORT_NO_CHANGE)
                for (i = SETTINGS; i < MONITOR; ++i)
                    result = shell_report(result, shell_change(r, rec, &d, i, 0));
            result = shell_report(result, shell_change(r, rec, &d, MONITOR, 0));
            /* Every item had its attempt. A reset before this leaves the
             * work and the helper to the next logon. */
#ifndef SETUP_INF_ENGINE
            if (work == RUN_SHELL && !run_deferred)
                result = shell_report(result, confirm_items(r, rec, &d));
#endif
            if (work == RUN_SHELL && !run_deferred) {
                /* The next logon does not try these again: a dialog that
                 * holds the helper's removal does not hide them. */
                failed = result != PORT_OK && result != PORT_NO_CHANGE;
                /* What failed is told now and not tried again. */
                if (failed) {
                    rec->pending = 0;
                    if (real_shell_record(r, rec, sizeof(*rec), 1) != PORT_OK) {
                        result = PORT_FAILURE;
                        goto done;
                    }
                }
            }
        }
        if (work == RUN_SHELL && !run_deferred) {
            status = shell_change(r, rec, &d, HELPER, 1);
            result = shell_report(result, status);
#ifndef SETUP_INF_ENGINE
            /* Only a helper read in its group brings the next logon. */
            if (defer_run && status == PORT_FAILURE) {
                struct group_state state;
                d.start = GetTickCount();
                if (group_lookup(&d, &rec->items[HELPER], &state) != PORT_PENDING)
                    told = 1;
            }
#endif
            /* A helper read as gone ends the work, whatever held the
             * reading for a while: no later logon would run. */
            if (!(rec->created & (1UL << HELPER)))
                run_deferred = 0;
            /* The work stays until the helper is gone: a logon that only
             * has to remove it does not read the items. */
            if (rec->pending && !run_deferred) {
                rec->pending = 0;
                if (real_shell_record(r, rec, sizeof(*rec), 1) != PORT_OK) {
                    told = 1;
                    result = PORT_FAILURE;
                }
            }
        }
    }
    goto done;
erase:
    if (real_shell_record(r, rec, sizeof(*rec), -1) != PORT_OK)
        result = PORT_FAILURE;
    else if (work == REVERSE_SHELL)
        result = PORT_OK;
done:
    if (defer_run && run_deferred && !failed && !told)
        result = PORT_DEFERRED;
    if (opened)
        dde_close(&d);
    HeapFree(heap, 0, rec);
    return result;
}

static enum setup_status shell_work(struct real_system *r, enum shell_work work, int monitor,
                                    DWORD devices, unsigned long transaction)
{
    r->shell_work_kind = work;
    r->shell_seen = 0;
    defer_run = work == RUN_SHELL;
    run_deferred = 0;
    told = 0;
    r->shell_result = process_shell_work(r, work, monitor, devices, transaction);
    defer_run = 0;
    return r->shell_result;
}

#ifndef SETUP_INF_ENGINE
/* Program Manager answers no DDE while one of its dialogs is open, which
 * disables its window: the logon helper waits for that before it reads or
 * takes anything, and otherwise leaves its work to the next logon. */
#define SHELL_BUSY_WAIT 120000
#define SHELL_BUSY_STEP 2000

int real_shell_wait(struct real_system *r)
{
    DWORD began = GetTickCount();
    if (r->os < OS_NT31 || r->os >= OS_NT40)
        return 1;
    while (progman_dialog()) {
        if (GetTickCount() - began >= SHELL_BUSY_WAIT)
            return 0;
        Sleep(SHELL_BUSY_STEP);
    }
    return 1;
}
#endif

enum setup_status real_shell_helper(struct real_system *r)
{
    typedef DWORD (WINAPI *module_name_fn)(HMODULE, LPSTR, DWORD);
    char installed[MAX_PATH], image[MAX_PATH];
    DWORD length;
    enum setup_status status;
    module_name_fn module_name =
        (module_name_fn)real_resolve("kernel32.dll", "GetModuleFileNameA", OS_NT31);
    if (r->os < OS_NT31 || r->os >= OS_NT40 || !module_name)
        return PORT_FAILURE;
    length = module_name(NULL, image, sizeof(image));
    if (!length || length >= sizeof(image) ||
        !joined(installed, r->install_dir, "SETUP.EXE") || lstrcmpiA(installed, image))
        return PORT_FAILURE;
    status = real_lock(r);
    /* An abandoned lock needs record inspection first, as in setupcal.c.
     * The item stays and the helper retries at the next logon. */
    if (status == PORT_PENDING)
        real_unlock(r);
    if (status != PORT_OK)
        return status;
    status = shell_work(r, RUN_SHELL, 0, 0, 0);
    real_unlock(r);
    return status;
}

#ifndef SETUP_INF_ENGINE
/* The rows of item's name in its group: with Setup's command, and with
 * another one. 0 when the group could not be read. */
static int count_rows(struct dde *d, const struct shell_item *item, unsigned *own, unsigned *other)
{
    char *data = HeapAlloc(GetProcessHeap(), 0, DDE_TEXT), *p, *end, *next, name[MAX_PATH];
    const char *rest;
    int read;
    *own = *other = 0;
    if (!data)
        return 0;
    d->start = GetTickCount();
    read = request(d, item->group, data);
    for (p = data; read && *p; p = next) {
        end = line_end(p);
        next = next_line(end);
        *end = 0;
        /* The first row is the group's own. */
        if (p == data)
            continue;
        rest = column(p, name, sizeof(name));
        if (rest && !lstrcmpiA(name, item->name)) {
            if (listed_command(rest, item))
                ++*own;
            else
                ++*other;
        }
    }
    HeapFree(GetProcessHeap(), 0, data);
    return read;
}

/* Setup's own item stands more than once: one stays. With another item of the
 * name in the group nothing is deleted, as the name alone does not say which
 * one goes. 0 when Program Manager did not delete one. */
static int drop_doubles(struct dde *d, const struct shell_item *item)
{
    char line[4 * MAX_PATH + 128];
    unsigned own, other;
    if (!count_rows(d, item, &own, &other))
        return 0;
    if (own < 2 || other)
        return 1;
    d->start = GetTickCount();
    if (!scoped(line, sizeof(line), "ShowGroup", item->group, "", ",1,0)]") ||
        !transact(d, line, 0, XTYP_EXECUTE) ||
        !scoped(line, sizeof(line), "DeleteItem", item->name, "", ")]"))
        return 0;
    while (own-- > 1) {
        d->start = GetTickCount();
        if (!transact(d, line, 0, XTYP_EXECUTE))
            return 0;
    }
    return 1;
}

/* Setup was run again over an installation that is complete: the menu items
 * that could not be made then, or are gone since, are made now, and one that
 * stands twice stands once. PORT_NO_CHANGE when all was in order. Items that
 * wait for the next logon are left to it. */
enum setup_status real_shell_repair(struct real_system *r)
{
    static struct shell_record rec;
    struct dde d;
    struct group_state state;
    enum setup_status status;
    DWORD bit, gone = 0;
    int unread = 0;
    unsigned i;
    int start_menu = r->os == OS_NT40, monitor;
    if (r->os < OS_NT31 || r->os > OS_NT40)
        return PORT_NO_CHANGE;
    status = real_lock(r);
    if (status == PORT_PENDING)
        real_unlock(r);
    if (status != PORT_OK)
        return PORT_NO_CHANGE;
    status = PORT_NO_CHANGE;
    if (real_shell_record(r, &rec, sizeof(rec), 0) != PORT_OK || !shell_list_valid(r, &rec) || rec.pending ||
        r->shell != (start_menu ? SHELL_START_MENU : SHELL_PROGRAM_MANAGER) ||
        (!start_menu && !same_account(&rec)))
        goto done;
    if (start_menu) {
        for (i = 0; i <= MONITOR; ++i)
            if ((rec.created & (1UL << i)) && GetFileAttributesA(rec.paths[i]) == (DWORD)-1 &&
                absent_error(GetLastError()))
                gone |= 1UL << i;
    } else {
        /* Unread items are not said to be in order. */
        if (!real_shell_wait(r) || !dde_open(&d)) {
            status = PORT_FAILURE;
            goto done;
        }
        for (i = 0; i <= MONITOR && !d.blind; ++i) {
            bit = 1UL << i;
            if (!(rec.wanted & rec.created & bit))
                continue;
            d.start = GetTickCount();
            status = group_lookup(&d, &rec.items[i], &state);
            if (status == PORT_OK && (rec.items[i].name[0] || !state.present))
                gone |= bit;
            else if (status == PORT_CONFLICT && rec.items[i].name[0])
                unread |= !drop_doubles(&d, &rec.items[i]);
            else if (status == PORT_FAILURE)
                unread = 1;
        }
        dde_close(&d);
        status = unread ? PORT_FAILURE : PORT_NO_CHANGE;
    }
    rec.created &= ~gone;
    rec.added &= ~gone;
    rec.unsettled &= ~gone;
    if (!(rec.wanted & ~rec.created & ~(1UL << HELPER)))
        goto done;
    if (!start_menu)
        rec.pending = 1;
    if (real_shell_record(r, &rec, sizeof(rec), 1) != PORT_OK) {
        status = PORT_FAILURE;
        goto done;
    }
    monitor = (rec.wanted & (1UL << MONITOR)) != 0;
    status = start_menu ? shell_work(r, SCHEDULE_SHELL, monitor, rec.wanted & DEVICE_ITEMS, rec.transaction) :
             shell_work(r, RUN_SHELL, monitor, 0, 0);
    /* What could not be made is tried again at the next run, not at a logon:
     * no helper brings that one. */
    if (!start_menu && real_shell_record(r, &rec, sizeof(rec), 0) == PORT_OK && rec.pending &&
        !(rec.created & (1UL << HELPER))) {
        rec.pending = 0;
        (void)real_shell_record(r, &rec, sizeof(rec), 1);
    }
    if (unread)
        status = PORT_FAILURE;
    if (status == PORT_NO_CHANGE || (status == PORT_CONFLICT && (rec.wanted & ~rec.created & ~(1UL << HELPER)) == 0))
        status = PORT_OK;
done:
    real_unlock(r);
    return status;
}
#endif

int real_shell_monitor(struct real_system *r)
{
    struct shell_record *rec;
    HANDLE heap = GetProcessHeap();
    enum setup_status status;
    int made = 0;

    if (!heap)
        return 0;
    rec = HeapAlloc(heap, 0, sizeof(*rec));
    if (!rec)
        return 0;
    status = real_lock(r);
    if (status == PORT_PENDING)
        real_unlock(r);
    if (status == PORT_OK) {
        made = real_shell_record(r, rec, sizeof(*rec), 0) == PORT_OK && shell_list_valid(r, rec) &&
               (rec->wanted & rec->created & (1UL << MONITOR)) != 0;
        real_unlock(r);
    }
    HeapFree(heap, 0, rec);
    return made;
}

/* NT 3.x: a removal that waits for its restart reaches the shell items only
 * after it, so the Startup helper is put back to finish it at the next
 * logon. Its removal of the items takes the helper with them. */
/* NT 4.0 deletes its RunOnce value before it runs it, so a logon without an
 * administrator, or a power cut, uses the continuation up. A value of its own
 * under Run stays until a run has finished the change. */
void real_shell_retry(struct real_system *r, int on)
{
    static const char name[] = "RdcHidFinish";
    char image[SETUP_ROOT], line[SETUP_ROOT + 32];
    HKEY key;
    if (r->os != OS_NT40 || !joined(image, r->install_dir, "SETUP.EXE") ||
        open_machine_key(r, "Software\\Microsoft\\Windows\\CurrentVersion\\Run", KEY_SET_VALUE,
                         &key) != ERROR_SUCCESS)
        return;
    if (on) {
        wsprintfA(line, "\"%s\" /shellitems /nopause /unattended", image);
        (void)RegSetValueExA(key, name, 0, REG_SZ, (const BYTE *)line, (DWORD)lstrlenA(line) + 1);
    } else
        (void)RegDeleteValueA(key, name);
    RegCloseKey(key);
}

enum setup_status real_shell_finish_later(struct real_system *r)
{
    struct shell_record *rec;
    struct dde d;
    HANDLE heap = GetProcessHeap();
    enum setup_status status;

    if (r->os < OS_NT31 || r->os >= OS_NT40 || !heap)
        return PORT_FAILURE;
    rec = HeapAlloc(heap, 0, sizeof(*rec));
    if (!rec)
        return PORT_FAILURE;
    status = real_lock(r);
    if (status == PORT_PENDING)
        real_unlock(r);
    if (status == PORT_OK) {
        status = PORT_FAILURE;
        if (real_shell_record(r, rec, sizeof(*rec), 0) == PORT_OK && shell_list_valid(r, rec) &&
            rec->route == SHELL_PROGRAM_MANAGER && r->shell == SHELL_PROGRAM_MANAGER &&
            same_account(rec) && dde_open(&d)) {
            if (settle_listed(r, rec, &d) == PORT_OK) {
                rec->pending = 1;
                rec->wanted = rec->wanted | (1UL << HELPER);
                if (real_shell_record(r, rec, sizeof(*rec), 1) == PORT_OK) {
#ifndef SETUP_INF_ENGINE
                    /* Nothing tells whether a listed helper is there: it is sent
                     * again, and its removal takes every copy. */
                    if (d.blind) {
                        rec->created &= ~(1UL << HELPER);
                        rec->added &= ~(1UL << HELPER);
                        rec->unsettled &= ~(1UL << HELPER);
                    }
#endif
                    status = change_item(r, rec, &d, HELPER, 0);
                    if (status == PORT_NO_CHANGE)
                        status = PORT_OK;
                }
            }
            dde_close(&d);
        }
        real_unlock(r);
    }
    HeapFree(heap, 0, rec);
    return status;
}

static enum setup_status simple_shell_step(void *context, const struct setup_plan *p,
                                           enum setup_shell_work work, unsigned long transaction)
{
    struct real_system *r = context;
    unsigned i, k;
    int monitor = 0;
    DWORD devices = 0;
    /* The planner's items name the monitor and the device types. */
    for (i = 0; i < p->count; ++i)
        if (p->steps[i].object.kind == OBJ_SHELL && !p->steps[i].retirement) {
            if (!lstrcmpA(p->steps[i].object.value, "RDCHMON"))
                monitor = 1;
            for (k = TOUCHPAD; k <= CALIBRATE; ++k)
                if (!lstrcmpA(p->steps[i].object.value, shell_names[k]))
                    devices |= 1UL << k;
        }
    return shell_work(r, work == SHELL_LIST_CREATE ? SCHEDULE_SHELL :
                         work == SHELL_LIST_REMOVE ? REMOVE_SHELL : REVERSE_SHELL,
                      monitor, devices, transaction);
}

static int image_identity(const char *path, BY_HANDLE_FILE_INFORMATION *info)
{
    HANDLE h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, 0, NULL);
    BOOL ok;
    if (h == INVALID_HANDLE_VALUE)
        return absent_error(GetLastError()) ? 0 : -1;
    ok = GetFileInformationByHandle(h, info);
    return CloseHandle(h) && ok && !(info->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
           ? 1 : -1;
}

static int independent_image(const char *installed, const char *candidate)
{
    BY_HANDLE_FILE_INFORMATION original, worker;
    int status;
    if (!ordinary_path(candidate) || !lstrcmpiA(installed, candidate) ||
        image_identity(candidate, &worker) != 1 || worker.nNumberOfLinks != 1)
        return 0;
    status = image_identity(installed, &original);
    return status == 0 || (status == 1 &&
           (worker.dwVolumeSerialNumber != original.dwVolumeSerialNumber ||
            worker.nFileIndexHigh != original.nFileIndexHigh ||
            worker.nFileIndexLow != original.nFileIndexLow));
}

static enum setup_status shell_trigger(void *context, unsigned long id, enum setup_operation op,
                                       struct setup_object *o, struct setup_snapshot *s)
{
    struct real_system *r = context;
    char image[MAX_PATH], cmd[SETUP_DATA], *p;
    const char *args;
    unsigned i;
    DWORD attr;
    struct setup_snapshot existing;
    HKEY run_once;
    /* Program Manager continuation needs an exact Startup item route. */
    if (r->shell != SHELL_START_MENU || r->os_major < 4 ||
        op < SETUP_INSTALL || op > SETUP_UNINSTALL)
        return PORT_NO_CHANGE;
    /* NT 4.0 and earlier finish without a question, whatever the change. */
    args = r->os == OS_NT40 ? "/shellitems" :
           op == SETUP_UNINSTALL ? "/uninstall" : (op == SETUP_UPGRADE ? "/upgrade" : "");
    if (!joined(image, r->install_dir, "SETUP.EXE"))
        return PORT_NO_CHANGE;
    if (op == SETUP_UNINSTALL && r->fact_self_remove_ready) {
        if (!independent_image(image, r->continuation_image))
            return PORT_NO_CHANGE;
        lstrcpyA(image, r->continuation_image);
    }
    if (!ordinary_path(image))
        return PORT_NO_CHANGE;
    attr = GetFileAttributesA(image);
    if (attr == (DWORD)-1 || (attr & FILE_ATTRIBUTE_DIRECTORY) ||
        !make_command(cmd, sizeof(cmd), image, args))
        return PORT_NO_CHANGE;

    zero(o, sizeof(*o));
    o->kind = OBJ_VALUE;
    lstrcpyA(o->name, "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce");
    /* NT 4.0 runs a value without "!" after deleting it, so a change with a
     * second restart can register the same name again from that run. */
    lstrcpyA(o->value, "!");
    lstrcpyA(o->value + (r->os == OS_NT40 ? 0 : 1), resume);
    p = o->value + lstrlenA(o->value);
    for (i = 0; i < 8; ++i)
        *p++ = "0123456789ABCDEF"[(id >> (28 - i * 4)) & 15];
    *p = 0;

    /* Setting an exact value must not implicitly create its parent key. */
    if (open_machine_key(r, o->name, KEY_QUERY_VALUE | KEY_SET_VALUE,
                         &run_once) != ERROR_SUCCESS)
        return PORT_NO_CHANGE;
    RegCloseKey(run_once);
    if (real_registry_read(r, o, &existing) != PORT_OK ||
        existing.presence != STATE_ABSENT || !snapshot(s, SETUP_SZ, cmd))
        return PORT_NO_CHANGE;
    return PORT_OK;
}

/* An item write here returns before any shell request is made, so no
 * earlier write of an item can publish later. On NT 3.1 to 4.0 the shell
 * list answers: an unacknowledged Program Manager create stays unsettled
 * until a later session reads it back, and an NT 4.0 link until no staged
 * link of it remains and its published name reads. */
static enum setup_status shell_settle(void *context, const struct setup_object *o)
{
    struct real_system *r = context;
    struct shell_record *rec;
    HANDLE heap;
    enum setup_status status;
    char stage[MAX_PATH];
    unsigned i;
    DWORD attr, error;
    if (!o->value[0] || !group_name(o))
        return PORT_CONFLICT;
    if (!r || r->os < OS_NT31 || r->os > OS_NT40)
        return PORT_OK;
    heap = GetProcessHeap();
    rec = heap ? HeapAlloc(heap, 0, sizeof(*rec)) : NULL;
    if (!rec)
        return PORT_FAILURE;
    status = real_shell_record(r, rec, sizeof(*rec), 0);
    if (status == PORT_NO_CHANGE)
        status = PORT_OK;
    else if (status == PORT_OK && shell_list_valid(r, rec)) {
        if (rec->route != SHELL_PROGRAM_MANAGER)
            rec->unsettled = 0;
        for (i = SETTINGS; i < SETUP_SHELL_ITEMS && lstrcmpA(rec->items[i].name, o->value); ++i)
            ;
        if (i < SETUP_SHELL_ITEMS && (rec->unsettled & (1UL << i)))
            status = PORT_PENDING;
        else if (i < SETUP_SHELL_ITEMS && rec->route == SHELL_START_MENU &&
                 (rec->created & (1UL << i))) {
            attr = GetFileAttributesA(rec->paths[i]);
            error = GetLastError();
            if (own_stage(&rec->items[i], rec->paths[i], stage) ||
                (attr == (DWORD)-1 && !absent_error(error)))
                status = PORT_PENDING;
        }
    } else
        status = PORT_FAILURE;
    HeapFree(heap, 0, rec);
    return status;
}

void real_fill_shell(struct real_system *r, struct setup_shell_port *p)
{
    (void)r;
    p->read = shell_read;
    p->write = shell_write;
    p->flush = shell_flush;
    p->affected = shell_affected;
    p->settle = shell_settle;
}

void real_fill_trigger(struct real_system *r, struct setup_apply_port *p)
{
    p->trigger = shell_trigger;
    p->trigger_unattended = r->os == OS_NT40;
    if (r->os >= OS_NT31 && r->os <= OS_NT40)
        p->simple_shell = simple_shell_step;
}

/* One Start menu item of Setup on Windows 2000 and later. An item that is
 * there already with the same command stays, one with another is not
 * touched. The group goes with its last item. */
int real_menu_there(const struct real_system *r, const char *name)
{
    char path[MAX_PATH];
    return link_path(r, "RDC WinHID", name, path) && GetFileAttributesA(path) != (DWORD)-1;
}

enum setup_status real_menu_item(struct real_system *r, const char *name, const char *target,
                                 const char *args, int remove)
{
    static struct shell_item item, group;
    char path[MAX_PATH], folder[MAX_PATH];
    enum setup_status status;
    int created;
    zero(&item, sizeof(item));
    zero(&group, sizeof(group));
    if (!add(item.group, sizeof(item.group), "RDC WinHID") ||
        !add(item.name, sizeof(item.name), name) || !add(item.target, MAX_PATH, target) ||
        !add(item.args, MAX_PATH, args) || !add(item.directory, MAX_PATH, r->install_dir) ||
        !link_path(r, item.group, "", folder) || !link_path(r, item.group, name, path))
        return PORT_FAILURE;
    /* In this folder only our own items have these names. */
    drop_torn_stages(&item, path);
    if (blank_link(path))
        DeleteFileA(path);
    if (!remove) {
        if (GetFileAttributesA(folder) == (DWORD)-1 && !CreateDirectoryA(folder, NULL))
            return PORT_FAILURE;
        if (GetFileAttributesA(path) != (DWORD)-1 && link_session(&item, path, 0) == S_OK)
            return PORT_NO_CHANGE;
    }
    status = menu_simple(&item, path, remove, &created);
    if (remove)
        RemoveDirectoryA(folder);
    else if (status == PORT_OK)
        (void)flush_handle(path);
    return status;
}
