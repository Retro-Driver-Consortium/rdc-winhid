/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "uireal.h"
#include "uifind.h"
#include "../client.h"
#include "../calcli/calstat.h"
#include "../rdchmon/serialwire.h"
#include "../store/winapi.h"
#include "rdchreload.h"
#include <mmsystem.h>

#define CLASS_KEYS "System\\CurrentControlSet\\Services\\Class\\"
#define CONFIG_ENUM "Config Manager\\Enum"
#define PIPE_ROOM (RDCH_SERIAL_MESSAGE - RDCH_SERIAL_REPLY)
#define LEVEL_DEFAULT 1
#define LIST_BYTES (RDCH_EV_MAX * RDCH_EV_SIZE)

static struct ui_facts facts;
static struct ui_places places;
static struct ui_model before;
static int other_user, found_once, recovered;
static const char *log_driver[UI_LOGS + 1];
static BYTE log_waits[UI_LOGS];

/* ---- a driver's control device ---- */
static HANDLE open_source(unsigned source, int write)
{
    if (source < UF_USBPAD) return cal_device_open((enum cal_source)source, write);
    return CreateFileA(source == UF_USBPAD ? "\\\\.\\RdcTPadL" : "\\\\.\\RdcUsbPad",
                       write ? GENERIC_WRITE : 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
}

static void close_source(unsigned source, HANDLE handle)
{
    if (handle == INVALID_HANDLE_VALUE) return;
    if (source < UF_USBPAD) cal_device_close((enum cal_source)source, handle);
    else CloseHandle(handle);
}

/* Bytes of the answer, 0 for none; *error says why. */
static DWORD call(unsigned source, HANDLE *handle, DWORD code, BYTE *out, DWORD size, DWORD *error)
{
    DWORD got = 0;
    unsigned written = 0;
    int result;

    *error = ERROR_SUCCESS;
    if (source == UF_SERIAL) {
        result = cal_pipe_call(handle, code, NULL, 0, out, size > PIPE_ROOM ? PIPE_ROOM : size,
                               &written);
        if (result != CAL_OK) *error = result == CAL_BUSY ? ERROR_BUSY : ERROR_NOT_SUPPORTED;
        return result == CAL_OK ? written : 0;
    }
    if (DeviceIoControl(*handle, code, NULL, 0, out, size, &got, NULL) && got <= size) return got;
    *error = GetLastError();
    return 0;
}

static void read_items(struct ui_source *s, unsigned source, HANDLE *handle)
{
    BYTE *bytes = GlobalAlloc(GMEM_FIXED, LIST_BYTES);
    struct rdch_evidence e;
    DWORD got, at, error;

    if (!bytes) return;
    got = call(source, handle, RDCHCTL_LIST_DEVICES, bytes, LIST_BYTES, &error);
    for (at = 0; at + RDCH_EV_SIZE <= got && s->items < UF_ITEMS; at += RDCH_EV_SIZE) {
        struct ui_item_seen *i = &s->item[s->items];

        if (rdch_evidence_read(&e, bytes + at, RDCH_EV_SIZE) != RDCH_READ_OK ||
            (e.state != RDCH_STATE_SERVED && e.state != RDCH_STATE_FALLBACK)) continue;
        i->protocol = e.protocol;
        i->state = e.state;
        i->contacts = e.contacts;
        i->x_min = e.x_min;
        i->x_max = e.x_max;
        i->y_min = e.y_min;
        i->y_max = e.y_max;
        i->width = e.width;
        i->height = e.height;
        lstrcpynA(i->model, e.model, sizeof(i->model));
        ++s->items;
    }
    GlobalFree(bytes);
}

static void read_live(struct ui_source *s, unsigned source, HANDLE *handle)
{
    BYTE *bytes = GlobalAlloc(GMEM_FIXED, RDCH_LV_MAX_BLOCK);
    struct rdch_live_row *row = GlobalAlloc(GMEM_FIXED, sizeof(*row));
    struct rdch_live_head head;
    DWORD got, error;
    unsigned i;

    if (bytes && row) {
        got = call(source, handle, RDCHCTL_LIVE, bytes, RDCH_LV_MAX_BLOCK, &error);
        if (got && rdch_live_head(&head, bytes, got)) {
            s->caps |= RDCHCAP_LIVE;
            for (i = 0; i < head.count && s->lives < RDCH_LV_MAX_ROWS; ++i) {
                if (!rdch_live_read(row, bytes, got, i)) continue;
                s->live[s->lives].id = row->id;
                s->live[s->lives].generation = row->generation;
                s->live[s->lives].flags = row->flags;
                s->live[s->lives++].kind = row->kind;
            }
        }
    }
    if (row) GlobalFree(row);
    if (bytes) GlobalFree(bytes);
}

static void ask(unsigned source)
{
    struct ui_source *s = &facts.source[source];
    HANDLE handle = open_source(source, 0);
    struct cal_status *status;
    BYTE bytes[12];
    DWORD got, error;
    unsigned i;

    if (handle == INVALID_HANDLE_VALUE) return;
    s->there = 1;
    if (source != UF_SERIAL) {
        got = call(source, &handle, RDCHCTL_GET_VERSION, bytes, sizeof(bytes), &error);
        if (got >= 8 && rdch_get32(bytes + 4) & RDCHCAP_VALID) s->caps = rdch_get32(bytes + 4);
    }
    status = source < UF_USBPAD ? GlobalAlloc(GPTR, sizeof(*status)) : NULL;
    if (status) {
        if (cal_status_read(status, (enum cal_source)source, &handle))
            for (i = 0; i < status->count && s->rows < RDCH_ST_MAX_ROWS; ++i)
                s->row[s->rows++] = status->rows[i];
        GlobalFree(status);
    }
    /* The reader of the serial screen serves one request a connection. */
    if (source == UF_SERIAL) {
        close_source(source, handle);
        handle = open_source(source, 0);
        if (handle == INVALID_HANDLE_VALUE) return;
    }
    if (s->caps & RDCHCAP_LIST_DEVICES) read_items(s, source, &handle);
    if (s->caps & RDCHCAP_LIVE || source == UF_SERIAL) read_live(s, source, &handle);
    close_source(source, handle);
}

/* ---- the USB drivers' keys ---- */
static void add_key(struct ui_keys *k, const char *path, int over)
{
    unsigned i;

    for (i = 0; i < k->count; ++i)
        if (!lstrcmpiA(k->path[i], path)) return;
    if (k->count == UF_KEYS || lstrlenA(path) >= UI_PATH) return;
    k->over[k->count] = (BYTE)over;
    lstrcpyA(k->path[k->count++], path);
}

/* Windows 95, 98 and Me: whose class key it is. hardware: the devnode's own
 * key, of which the game pad driver reads values too. */
static void class_key(const char *driver, const char *hardware)
{
    char path[CF_PATH], image[64];
    HKEY key;
    int found;

    if (!cf_join(path, CLASS_KEYS, driver) ||
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    found = cf_reg_text(key, "NTMPDriver", image, sizeof(image));
    RegCloseKey(key);
    if (!found) return;
    if (!lstrcmpiA(image, "rdcutpad.sys")) add_key(&facts.pad_key, path, 0);
    if (!lstrcmpiA(image, "rdctouch.sys")) add_key(&facts.touch_key, path, 0);
    if (!lstrcmpiA(image, "rdcupad.sys")) {
        add_key(&facts.game_key, path, 0);
        if (hardware) add_key(&facts.game_key, hardware, 1);
    }
}

static void devnodes(void)
{
    char name[CF_PATH], hardware[CF_PATH], path[CF_PATH], driver[CF_PATH];
    DWORD i, length;
    HKEY root, key;
    int found;

    if (RegOpenKeyExA(HKEY_DYN_DATA, CONFIG_ENUM, 0, KEY_READ, &root) != ERROR_SUCCESS) return;
    for (i = 0; ; ++i) {
        length = sizeof(name);
        if (RegEnumKeyExA(root, i, name, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        if (RegOpenKeyExA(root, name, 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        found = cf_reg_text(key, "HardWareKey", hardware, sizeof(hardware));
        RegCloseKey(key);
        if (!found || !cf_join(path, "Enum", hardware) ||
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        found = cf_reg_text(key, "Driver", driver, sizeof(driver));
        RegCloseKey(key);
        if (found) class_key(driver, path);
    }
    RegCloseKey(root);
}

/* Devices that are installed but not here now read their own key when they
 * come back, and all of a kind are to have the same settings. */
static void installed_keys(void)
{
    static const char *const classes[] = { "HIDClass", "HID" };
    char path[CF_PATH], name[64], driver[CF_PATH];
    DWORD i, length;
    unsigned c;
    HKEY root;

    for (c = 0; c < sizeof(classes) / sizeof(classes[0]); ++c) {
        if (!cf_join(path, CLASS_KEYS, classes[c]) ||
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &root) != ERROR_SUCCESS) continue;
        for (i = 0; ; ++i) {
            length = sizeof(name);
            if (RegEnumKeyExA(root, i, name, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (cf_join(driver, classes[c], name)) class_key(driver, NULL);
        }
        RegCloseKey(root);
    }
}

static int service_there(const char *service)
{
    HKEY key;

    if (cf_service_key(service, NULL, &key) != ERROR_SUCCESS) return 0;
    RegCloseKey(key);
    return 1;
}

/* Windows 2000 and later: the devices a service drives now. */
static DWORD driven(const char *service, HKEY *key)
{
    DWORD count = 0;

    if (cf_service_key(service, "Enum", key) != ERROR_SUCCESS) return 0;
    if (cf_dword(*key, "Count", &count) == ERROR_SUCCESS && count) return count;
    RegCloseKey(*key);
    return 0;
}

static void game_keys(void)
{
    char name[12], instance[CF_PATH], path[CF_PATH], driver[CF_PATH], own[CF_PATH];
    DWORD count, i;
    HKEY list, key;

    count = driven("rdcupad", &list);
    if (!count) return;
    facts.game_pad = 1;
    for (i = 0; i < count && i < UF_KEYS / 2; ++i) {
        wsprintfA(name, "%lu", i);
        if (!cf_reg_text(list, name, instance, sizeof(instance)) ||
            !cf_join(path, "System\\CurrentControlSet\\Enum", instance) ||
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        if (!cf_reg_text(key, "Driver", driver, sizeof(driver))) driver[0] = 0;
        RegCloseKey(key);
        if (!driver[0] || !cf_join(own, "System\\CurrentControlSet\\Control\\Class", driver) ||
            !cf_join(path, path, "Device Parameters")) continue;
        add_key(&facts.game_key, own, 0);
        add_key(&facts.game_key, path, 1);
    }
    RegCloseKey(list);
}

static void find_usb(void)
{
    HKEY key;

    if (app.vxd) {
        devnodes();
        facts.usb_pad = facts.pad_key.count != 0;
        facts.game_pad = facts.game_key.count != 0;
        facts.usb_touch = facts.touch_key.count != 0;
        installed_keys();
        /* One that is not here now is not shown by itself. */
        return;
    }
    if (app.os.dwMajorVersion >= 5) {
        if (driven("rdcutpad", &key)) {
            facts.usb_pad = 1;
            RegCloseKey(key);
        }
        facts.usb_touch = service_there("rdctouch");
        game_keys();
        return;
    }
    /* rdc-winwdm's host keeps no list of devices: shown once installed. */
    facts.usb_pad = service_there("WDMHOST\\Drivers\\RDCUTPAD");
    facts.usb_touch = service_there("WDMHOST\\Drivers\\RDCTOUCH");
    facts.game_pad = service_there("WDMHOST\\Drivers\\RDCUPAD");
}

/* "Service Pack 6" gives 6. */
static unsigned service_pack(const char *text)
{
    unsigned pack = 0;

    while (*text && (*text < '0' || *text > '9')) ++text;
    while (*text >= '0' && *text <= '9') pack = pack * 10 + (unsigned)(*text++ - '0');
    return pack;
}

static int file_there(const char *folder, const char *name)
{
    char path[CF_PATH];

    return cf_join(path, folder, name) && GetFileAttributesA(path) != 0xffffffffUL;
}

static void find_joysticks(void);

/* ---- the release of a file: its product version. The file version of the
 * programs is a count of its own. ---- */
typedef DWORD (WINAPI *info_size_fn)(LPSTR, LPDWORD);
typedef BOOL (WINAPI *info_fn)(LPSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *info_value_fn)(LPVOID, LPSTR, LPVOID *, PUINT);

static void file_version(HMODULE dll, char *path, char *out)
{
    info_size_fn info_size = dll ? (info_size_fn)GetProcAddress(dll, "GetFileVersionInfoSizeA") : NULL;
    info_fn info = dll ? (info_fn)GetProcAddress(dll, "GetFileVersionInfoA") : NULL;
    info_value_fn value = dll ? (info_value_fn)GetProcAddress(dll, "VerQueryValueA") : NULL;
    VS_FIXEDFILEINFO *fixed;
    DWORD zero, size;
    UINT length;
    void *bytes;

    lstrcpyA(out, "-");
    if (!info_size || !info || !value) return;
    size = info_size(path, &zero);
    bytes = size ? GlobalAlloc(GPTR, size) : NULL;
    if (!bytes) return;
    if (info(path, 0, size, bytes) && value(bytes, "\\", (void **)&fixed, &length) &&
        length >= sizeof(*fixed))
        wsprintfA(out, "%u.%u.%u.%u", HIWORD(fixed->dwProductVersionMS), LOWORD(fixed->dwProductVersionMS),
                  HIWORD(fixed->dwProductVersionLS), LOWORD(fixed->dwProductVersionLS));
    GlobalFree(bytes);
}

/* The drivers of 64-bit Windows are in its own System32, which this 32-bit
 * program sees only while the redirection of file names is off. */
typedef BOOL (WINAPI *wow_off_fn)(PVOID *);
typedef BOOL (WINAPI *wow_on_fn)(PVOID);

static int real_names(PVOID *was, int off)
{
    HMODULE kernel = GetModuleHandleA("KERNEL32.DLL");
    wow_off_fn disable = (wow_off_fn)GetProcAddress(kernel, "Wow64DisableWow64FsRedirection");
    wow_on_fn revert = (wow_on_fn)GetProcAddress(kernel, "Wow64RevertWow64FsRedirection");

    if (!disable || !revert) return 0;
    return off ? disable(was) != 0 : revert(*was) != 0;
}

static void find_releases(void)
{
    HMODULE dll = LoadLibraryA("VERSION.DLL");
    PVOID was = NULL;
    int real = real_names(&was, 1);
    char folder[CF_PATH], path[CF_PATH];
    unsigned i;

    for (i = 0; i < UF_COUNT; ++i) {
        const char *in = i == UF_VXD ? app.system : i == UF_SERIAL ? app.program : folder;

        if (!facts.source[i].there) continue;
        if (!cf_join(folder, app.vxd ? app.windows : app.system, app.vxd ? "SYSTEM32\\DRIVERS" : "DRIVERS") ||
            !cf_join(path, in, ui_driver_file(i))) continue;
        file_version(dll, path, facts.source[i].release);
        if (facts.source[i].release[0] == '-') facts.source[i].release[0] = 0;
    }
    if (real) real_names(&was, 0);
    if (dll) FreeLibrary(dll);
}

/* Once a driver has said so, also while it cannot be opened. */
static BYTE can_reload[UF_COUNT];

static void gather(void)
{
    static const struct {
        const char *service;
        BYTE image;
    } driver[] = {
        { "rdcps2", UI_IMAGE_PS2 }, { "rdcsmb", UI_IMAGE_SMB }, { "rdchidi", UI_IMAGE_HIDI },
        { "rdctser", UI_IMAGE_TSER }
    };
    unsigned i;

    cf_zero(&facts, sizeof(facts));
    facts.system.major = app.os.dwMajorVersion;
    facts.system.minor = app.os.dwMinorVersion;
    facts.system.win9x = app.vxd;
    facts.system.pack = service_pack(app.os.szCSDVersion);
    facts.foreign = other_user;
    facts.native64 = rdch_winapi_real.native64() != 0;
    facts.helper = file_there(app.program, "RDCHMON.EXE") && !app.vxd;
    facts.wheel = app.vxd && file_there(app.system, "RDCWHL.EXE");
    if (!app.vxd)
        for (i = 0; i < sizeof(driver) / sizeof(driver[0]); ++i)
            if (service_there(driver[i].service)) facts.images |= driver[i].image;
    for (i = 0; i < UF_COUNT; ++i) {
        ask(i);
        if (facts.source[i].caps & RDCHCAP_VALID) can_reload[i] = (facts.source[i].caps & RDCHCAP_RELOAD) != 0;
    }
    find_usb();
    find_joysticks();
    find_releases();
}

/* ---- the lines of General: Devices ---- */
struct lines {
    struct ui_model *m;
    DWORD used;                 /* a bit per device that has its line */
};

static int line_fits(const struct cf_viewed *v, const struct ui_device *d)
{
    if (d->source != v->source || d->helper_only) return 0;
    if (v->row) return d->id == v->row;
    if (v->source >= UF_USBPAD) return 1;
    if (v->keyboard) return d->kind == UD_KEYS;
    if (v->pointer) return d->kind == UD_PAD || d->kind == UD_STICK || d->kind == UD_MOUSE;
    return d->kind == UD_SCREEN || d->kind == UD_PEN;
}

static unsigned status_device(unsigned kind)
{
    return kind == RDCH_ST_KIND_PAD ? UD_PAD : kind == RDCH_ST_KIND_STICK ? UD_STICK :
           kind == RDCH_ST_KIND_SCREEN ? UD_SCREEN : kind == RDCH_ST_KIND_PEN ? UD_PEN : UD_KINDS;
}

static void add_line(void *context, const struct cf_viewed *v)
{
    static const char *const who[] = { "RDC WinHID", "Windows", "other", "none", "-" };
    struct lines *lines = context;
    struct ui_model *m = lines->m;
    struct ui_line *l;
    unsigned i;

    if (v->said) {
        /* It goes to its device, or gets a line where there is none. */
        for (i = 0; i < m->devices; ++i)
            if (m->device[i].source == v->source && m->device[i].id == v->row &&
                m->device[i].kind == status_device(v->kind)) {
                m->device[i].says = v->said;
                return;
            }
        if (m->lines == UI_LINES) return;
        l = &m->line[m->lines++];
        lstrcpyA(l->name, ui_kind_name(status_device(v->kind)));
        lstrcpyA(l->driver, who[CF_BY_RDC]);
        lstrcpyA(l->state, v->said);
        l->device = UI_NO_STORE;
        return;
    }
    if (m->lines == UI_LINES) return;
    l = &m->line[m->lines++];
    lstrcpynA(l->name, v->name, sizeof(l->name));
    lstrcpyA(l->driver, who[v->who]);
    l->device = UI_NO_STORE;
    if (v->off) lstrcpyA(l->state, "switched off");
    else if (v->state > 0) wsprintfA(l->state, "not working (%d)", v->state);
    else lstrcpyA(l->state, v->state == CF_WORKING ? "working" :
                            v->state == CF_NOT_WORKING ? "not working" : "-");
    if (v->who != CF_BY_RDC) return;
    for (i = 0; i < m->devices; ++i)
        if (!(lines->used >> i & 1) && line_fits(v, &m->device[i])) {
            lines->used |= 1UL << i;
            l->device = (BYTE)i;
            return;
        }
}

static void add_lines(struct ui_model *m)
{
    struct lines lines;
    struct ui_line *l;
    unsigned i, k;

    lines.m = m;
    lines.used = 0;
    if (!cf_view_list(add_line, &lines) && m->lines < UI_LINES) {
        l = &m->line[m->lines++];
        lstrcpyA(l->name, "Some devices could not be read.");
        l->device = UI_NO_STORE;
    }
    /* What a driver tells of and Windows' list has no line for. */
    for (i = 0; i < m->devices && m->lines < UI_LINES; ++i) {
        const struct ui_device *d = &m->device[i];

        if (d->kind == UD_GENERAL || d->helper_only || lines.used >> i & 1) continue;
        l = &m->line[m->lines++];
        lstrcpyA(l->name, d->name);
        lstrcpyA(l->driver, "RDC WinHID");
        lstrcpyA(l->state, "working");
        l->device = (BYTE)i;
    }
    for (i = 0; i < m->lines; ++i) {
        l = &m->line[i];
        if (l->device == UI_NO_STORE) continue;
        for (k = 0; k < 3; ++k) lstrcpyA(l->detail[k], m->device[l->device].fact[k]);
        if (m->device[l->device].says) lstrcpyA(l->state, m->device[l->device].says);
        else if (m->device[l->device].needs_calibration) lstrcpyA(l->state, "needs calibration");
    }
}

/* ---- the log's level ---- */
static void find_logs(struct ui_model *m)
{
    const char *was[UI_LOGS];
    BYTE waited[UI_LOGS];
    unsigned i, n = 0;
    DWORD level;
    HKEY key;

    /* A driver may be new or gone since the last look. */
    for (i = 0; i < UI_LOGS; ++i) {
        was[i] = log_waits[i] ? log_driver[i] : NULL;
        waited[i] = log_waits[i];
        log_waits[i] = 0;
    }
    if (app.vxd) {
        log_driver[n++] = "RDCHID.VXD";
        m->log_loaded[0] = cf_level(&level) ? level : LEVEL_DEFAULT;
    } else {
        for (i = 0; cf_services[i] && n < UI_LOGS; ++i) {
            if (cf_legacy_log_scale(cf_services[i]) || !service_there(cf_services[i])) continue;
            level = LEVEL_DEFAULT;
            if (cf_service_key(cf_services[i], "Parameters", &key) == ERROR_SUCCESS) {
                if (cf_dword(key, "DebugLevel", &level) != ERROR_SUCCESS || level > RDCH_LEVEL_MAX)
                    level = LEVEL_DEFAULT;
                RegCloseKey(key);
            }
            m->log_loaded[n] = level;
            log_driver[n++] = cf_services[i];
        }
    }
    log_driver[n] = NULL;
    for (i = 0; i < n * UI_LOGS; ++i)
        if (was[i % UI_LOGS] && !lstrcmpA(was[i % UI_LOGS], log_driver[i / UI_LOGS]))
            log_waits[i / UI_LOGS] = waited[i % UI_LOGS];
    m->log_drivers = log_driver;
    for (i = 0; i < UI_LOGS; ++i) m->log_name[i] = i < n ? log_driver[i] : NULL;
    for (i = 0; i < UI_LOGS; ++i) m->log_now[i] = m->log_loaded[i];
}

static LONG save_level(const struct ui_model *m, const struct ui_store *s)
{
    unsigned n = (unsigned)s->now[U_LOGDRIVER];
    DWORD level = s->now[U_LOGLEVEL];
    char path[CF_PATH];
    HKEY key;
    LONG rc;

    (void)m;
    if (n >= UI_LOGS || !log_driver[n]) return ERROR_INVALID_PARAMETER;
    if (app.vxd) return cf_set_level(level) ? ERROR_SUCCESS : ERROR_WRITE_FAULT;
    if (!cf_join(path, CF_SERVICES, log_driver[n]) || !cf_join(path, path, "Parameters"))
        return ERROR_INVALID_PARAMETER;
    rc = RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE,
                         NULL, &key, NULL);
    if (rc != ERROR_SUCCESS) return rc;
    rc = RegSetValueExA(key, "DebugLevel", 0, REG_DWORD, (const BYTE *)&level, sizeof(level));
    RegCloseKey(key);
    if (rc == ERROR_SUCCESS) log_waits[n] = 1;
    return rc;
}

/* ---- struct ui_env ---- */
/* While a new direction is on trial in one window of this program, another
 * one that starts leaves the old values alone. The mutex goes with its owner. */
static HANDLE trial_owner;
static int trials_held;
static BYTE trial_of[UI_STORES];        /* the stores with one */

static int own_trial(void)
{
    DWORD wait;

    /* The registry is one for all sessions; systems before 2000 have one
     * name space and may refuse the backslash. */
    if (!trial_owner)
        trial_owner = CreateMutexA(NULL, FALSE, !app.vxd && app.os.dwMajorVersion >= 5 ?
                                   "Global\\RdcHidTrial" : "RdcHidTrial");
    if (!trial_owner) return 0;         /* another user's: its window is there */
    wait = WaitForSingleObject(trial_owner, 0);
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) return 1;
    if (!trials_held) {
        CloseHandle(trial_owner);
        trial_owner = NULL;
    }
    return 0;
}

/* It exists only while it is held: another account may not open it. */
static void end_trial(void)
{
    ReleaseMutex(trial_owner);
    if (trials_held) return;
    CloseHandle(trial_owner);
    trial_owner = NULL;
}

static void recover(struct ui_model *m)
{
    unsigned i;
    int one;

    if (trials_held || !own_trial()) return;
    for (i = 0; i < m->stores; ++i) {
        one = ui_store_recover(&ui_windows_registry, &places, m, &m->store[i]);
        if (one < 0 || (one && !recovered)) recovered = one;
        ui_note_left(&m->store[i], one);
        if (one > 0 || m->store[i].noted == 1) m->store[i].ask = 1;
    }
    end_trial();
}

static int real_reload(void *, struct ui_model *, struct ui_store *);

static void real_find(void *context, struct ui_model *m)
{
    unsigned i;
    int first = !found_once;

    found_once = 1;
    before = *m;
    gather();
    ui_arrange(m, &places, &facts);
    find_logs(m);
    recovered = 0;
    recover(m);
    for (i = 0; i < m->stores; ++i) {
        struct ui_store *s = &m->store[i];

        if (s->kind == US_USER) {
            s->loaded[U_LOGDRIVER] = 0;
            s->loaded[U_LOGLEVEL] = m->log_loaded[0];
        }
        ui_store_access(&ui_windows_registry, &places, m, s);
        ui_store_load(&ui_windows_registry, &places, m, s);
    }
    if (!first) ui_carry_over(m, &before);
    /* An old direction is back in its place: the driver is told. */
    for (i = 0; i < m->stores; ++i)
        if (m->store[i].ask && real_reload(context, m, &m->store[i])) m->store[i].ask = m->store[i].goes_back = 0;
    add_lines(m);
}

static void real_load(void *context, struct ui_model *m, struct ui_store *s)
{
    (void)context;
    ui_store_load(&ui_windows_registry, &places, m, s);
}

/* Until the driver says otherwise: what a change of this setting waits for. */
static unsigned usual_wait(const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    if (s->kind == US_USER)
        /* RDCWHL.EXE reads WIN.INI when Windows starts it. */
        return m->system.win9x && ((field >= U_WLINES && field <= U_XBUTTONS && field != U_WTARGET) ||
                                   field == UI_FAULT_TEXT + UT_NOAUTO) ? UW_RESTART : UW_NOW;
    if (s->kind == US_GAME) return UW_REPLUG;
    if (s->kind == US_PAD && s->place == PADSET_USB) return UW_REPLUG;
    if (s->kind == US_TOUCH && s->place == UP_USB) return UW_REPLUG;
    /* The status program reads them again by itself. */
    if (s->kind == US_TOUCH && s->place == UP_SERIAL) return UW_NOW;
    /* The status program looks at its keys by itself. */
    if (s->kind == US_SERIAL && ui_nt(m) && m->system.major >= 5) return UW_NOW;
    if (field == U_FASTTIMER) return UW_NOW;
    return UW_RESTART;
}

static LONG real_save(void *context, struct ui_model *m, struct ui_store *s, unsigned field)
{
    LONG rc;

    (void)context;
    if (field == U_LOGLEVEL) return save_level(m, s);
    rc = ui_store_save(&ui_windows_registry, &places, m, s, field);
    if (rc != ERROR_SUCCESS) return rc;
    /* A text has no mark of its own on the page. */
    if (field < U_FIELDS) s->waits[field] = (BYTE)usual_wait(m, s, field);
    else if (usual_wait(m, s, field) != UW_NOW) s->waits[U_MIDDLE] = UW_RESTART;
    return ERROR_SUCCESS;
}

/* The answer of one driver joined with that of the store's other ones. 1:
 * asked, or it cannot be asked at all; 0: to be asked again. */
static int reload_one(const struct ui_model *m, struct ui_store *s, unsigned source, int *known)
{
    BYTE bytes[RDCH_RL_MAX_BLOCK];
    char name[RDCH_RL_NAME_SIZE];
    struct rdch_reload_head head;
    HANDLE handle = open_source(source, 1);
    DWORD got, error;
    unsigned i, f, wait;

    /* One that can do it is asked again when something is in the way: a
     * calibration, or a registry it cannot read. */
    if (handle == INVALID_HANDLE_VALUE) return !(can_reload[source]);
    got = call(source, &handle, RDCHCTL_RELOAD, bytes, sizeof(bytes), &error);
    close_source(source, handle);
    if (!got) return error != ERROR_BUSY && !(can_reload[source]);
    if (!rdch_reload_head(&head, bytes, got) || !(head.flags & RDCH_RL_F_DONE)) return 0;
    if (!*known)
        for (f = 0; f < U_FIELDS; ++f) s->waits[f] = UW_NOW;
    *known = 1;
    for (i = 0; i < head.waiting; ++i) {
        wait = rdch_reload_read(name, bytes, got, i);
        if (!wait) break;
        wait = wait == RDCH_RL_WAIT_DEVICE ? UW_REPLUG : UW_RESTART;
        for (f = 0; f < U_FIELDS; ++f)
            if (ui_shown(m, s, f) && ui_defs[f].name && !lstrcmpA(ui_defs[f].name, name) &&
                s->waits[f] < wait) s->waits[f] = (BYTE)wait;
    }
    return 1;
}

typedef BOOL (WINAPI *notify_setting_fn)(HWND, UINT, WPARAM, LPARAM);

/* The status program looks at its settings again, and starts when one of
 * them needs it. */
static void tell_helper(const struct ui_store *s)
{
    notify_setting_fn notify = (notify_setting_fn)GetProcAddress(GetModuleHandleA("USER32.DLL"),
                                                                 "SendNotifyMessageA");

    if (notify) notify(HWND_BROADCAST, WM_SETTINGCHANGE, 0, 0);
    if (s->now[U_SHOWSTATUS] || s->now[U_QUICKKEY] || s->now[U_SOUND] || s->now[U_SOUNDLIFT])
        cf_start_status_program();
}

/* may: no other window has a direction on trial. */
static int ask_drivers(struct ui_model *m, struct ui_store *s, int may)
{
    static const BYTE place[] = { UF_PS2, UF_SMB, UF_I2C, UF_USBPAD, UF_VXD, UF_TSER, UF_SERIAL };
    int known = 0, good = 1;
    unsigned i;

    switch (s->kind) {
    case US_PAD:
    case US_STICK:
        return reload_one(m, s, place[s->place], &known);
    case US_TOUCH:
        return reload_one(m, s, s->place == UP_USB ? UF_TOUCH : place[s->place], &known);
    case US_MOUSE:
    case US_START:
        if (m->system.win9x) return reload_one(m, s, UF_VXD, &known);
        for (i = UF_PS2; i <= UF_TSER; ++i)
            if (i != UF_TOUCH && (facts.source[i].there || can_reload[i]) && !reload_one(m, s, i, &known)) good = 0;
        return good;
    case US_GAME:
        return reload_one(m, s, UF_GAMEPAD, &known);
    case US_SERIAL:
        return m->system.win9x ? reload_one(m, s, UF_VXD, &known) : 1;
    case US_USER:
        tell_helper(s);
        for (i = 0; i < UI_LOGS && log_driver[i]; ++i) {
            struct ui_store *level;
            unsigned source;

            if (!log_waits[i]) continue;
            if (ui_mixed(m) || !may) {
                /* At the latest: its registry has it. */
                s->waits[U_LOGLEVEL] = UW_RESTART;
                good = 0;
                continue;
            }
            for (source = UF_PS2; source < UF_COUNT; ++source)
                if (!lstrcmpiA(log_driver[i], ui_driver_service(source))) break;
            /* A level waits in no store; the note is that of U_LOGLEVEL. */
            level = GlobalAlloc(GPTR, sizeof(*level));
            if (!level) continue;
            level->kind = US_USER;
            level->waits[U_LOGLEVEL] = UW_RESTART;
            if (source < UF_COUNT && !reload_one(m, level, source, &known)) good = 0;
            else log_waits[i] = 0;
            s->waits[U_LOGLEVEL] = level->waits[U_LOGLEVEL];
            known = 0;
            GlobalFree(level);
        }
        return good;
    }
    return 1;
}

static int real_reload(void *context, struct ui_model *m, struct ui_store *s)
{
    int good, held = trials_held, may = held || own_trial();
    unsigned i;

    (void)context;
    /* Another window may be writing a direction just now, which the driver
     * would read too. */
    if (!may && s->kind != US_USER) return 0;
    /* Nor may one read what another window could not put back. */
    if (may)
        for (i = 0; i < m->stores; ++i)
            if (!trial_of[i] && ui_store_noted(&ui_windows_registry, &places, m, &m->store[i]) == 2) m->store[i].noted = 2;
    if (s->kind != US_USER && ui_mixed(m)) {
        if (!held) end_trial();
        return 0;
    }
    good = ask_drivers(m, s, may);
    if (may && !held) end_trial();
    return good;
}

/* The direction as it is in the registry now; edits of other settings stay. */
static void read_direction(struct ui_model *m, struct ui_store *s, int edits)
{
    static struct ui_store was;
    unsigned f;

    was = *s;
    ui_store_load(&ui_windows_registry, &places, m, s);
    for (f = 0; f < U_FIELDS; ++f) {
        if (!ui_direction(f)) {
            s->loaded[f] = was.loaded[f];
            s->differs[f] = was.differs[f];
        }
        /* What was not changed follows the registry. */
        if (!ui_direction(f) || (edits && ui_edited(&was, f))) {
            s->now[f] = was.now[f];
            s->force[f] = was.force[f];
        }
    }
}

static int real_trial(void *context, struct ui_model *m, struct ui_store *s, int step)
{
    int done, held = trial_of[s - m->store];

    (void)context;
    if (step != UI_TRIAL_FORGET && (step == UI_TRIAL_KEEP || !held) && !own_trial())
        return step == UI_TRIAL_KEEP ? 0 : s->noted ? -(int)s->noted : -1;
    if (step == UI_TRIAL_KEEP) {
        /* One that could not be put back before goes first. */
        done = ui_store_recover(&ui_windows_registry, &places, m, s);
        ui_note_left(s, done);
        if (done > 0) read_direction(m, s, 1);
        if (done >= 0 && ui_store_trial(&ui_windows_registry, &places, m, s, 1)) {
            ++trials_held;
            trial_of[s - m->store] = 1;
            return 1;
        }
        end_trial();
        return 0;
    }
    if (step == UI_TRIAL_BACK) {
        done = ui_store_recover(&ui_windows_registry, &places, m, s);
        /* The note stays, and Look again or another window may try again. */
        if (done < 0 && held) {
            --trials_held;
            trial_of[s - m->store] = 0;
        }
        if (done < 0 || !held) end_trial();
        if (done > 0) read_direction(m, s, 0);
        return done;
    }
    done = ui_store_trial(&ui_windows_registry, &places, m, s, 0);
    if (held) {
        --trials_held;
        trial_of[s - m->store] = 0;
        end_trial();
    }
    return done;
}

/* ---- game pads of Windows 98 and later: their driver has no control device,
 * so the joystick functions of Windows show them ---- */
typedef UINT (WINAPI *joy_count_fn)(void);
typedef UINT (WINAPI *joy_caps_fn)(UINT, JOYCAPSA *, UINT);
typedef UINT (WINAPI *joy_read_fn)(UINT, JOYINFOEX *);
static joy_caps_fn joy_caps;
static joy_read_fn joy_read;
static int joysticks;

/* "...VID_045E&PID_028E..." */
static int usb_ids(const char *path, WORD *vid, WORD *pid)
{
    unsigned k, n, digit;
    WORD id[2];

    for (; *path; ++path) {
        for (k = 0; k < 2; ++k) {
            const char *p = path + 9 * k;

            for (n = 0; n < 4 && p[n] && (p[n] & ~32) == (k ? "PID_" : "VID_")[n]; ++n) {}
            if (n < 3 || p[3] != '_') break;
            for (id[k] = 0, n = 4; n < 8; ++n) {
                digit = (BYTE)p[n];
                digit = digit >= '0' && digit <= '9' ? digit - '0' :
                        (digit | 32) >= 'a' && (digit | 32) <= 'f' ? (digit | 32) - 'a' + 10 : 16;
                if (digit == 16) break;
                id[k] = (WORD)(id[k] << 4 | digit);
            }
            if (n < 8) break;
        }
        if (k == 2) {
            *vid = id[0];
            *pid = id[1];
            return 1;
        }
    }
    return 0;
}

/* 1 + the place of its driver key, 0 for a stick that is not ours. Two pads of
 * one model cannot be told apart: each gets one of the two. */
static unsigned our_stick(const JOYCAPSA *caps, const struct ui_source *s)
{
    WORD vid, pid;
    unsigned i, k;

    for (i = 1; i < facts.game_key.count; ++i) {
        if (!facts.game_key.over[i] || !usb_ids(facts.game_key.path[i], &vid, &pid) ||
            caps->wMid != vid || caps->wPid != pid) continue;
        for (k = 0; k < s->lives && s->live[k].pad != i; ++k) {}
        if (k == s->lives) return i;
    }
    return 0;
}

static void find_joysticks(void)
{
    struct ui_source *s = &facts.source[UF_GAMEPAD];
    HMODULE dll;
    joy_count_fn joy_count;
    JOYCAPSA caps;
    JOYINFOEX info;
    UINT i, count;
    unsigned pad;

    joysticks = 0;
    if (!facts.game_pad || s->caps & RDCHCAP_LIVE) return;
    dll = LoadLibraryA("WINMM.DLL");    /* kept: the Live thread uses it */
    if (!dll) return;
    joy_count = (joy_count_fn)GetProcAddress(dll, "joyGetNumDevs");
    joy_caps = (joy_caps_fn)GetProcAddress(dll, "joyGetDevCapsA");
    joy_read = (joy_read_fn)GetProcAddress(dll, "joyGetPosEx");
    if (!joy_count || !joy_caps || !joy_read) return;
    count = joy_count();
    for (i = 0; i < count && i < 16 && s->lives < RDCH_LV_MAX_ROWS; ++i) {
        info.dwSize = sizeof(info);
        info.dwFlags = JOY_RETURNALL;
        if (joy_caps(i, &caps, sizeof(caps)) || joy_read(i, &info)) continue;
        pad = our_stick(&caps, s);
        if (!pad) continue;
        s->live[s->lives].id = i + 1;
        s->live[s->lives].generation = 1;
        s->live[s->lives].flags = 0;
        s->live[s->lives].pad = (WORD)pad;
        s->live[s->lives++].kind = RDCH_LV_KIND_GAMEPAD;
        joysticks = 1;
    }
    if (joysticks) s->caps |= RDCHCAP_LIVE;
}

static rdch_u16 axis(DWORD at, UINT low, UINT high)
{
    DWORD span = high - low;

    if (high <= low || at <= low) return 0;
    if (at >= high) return 65535;
    for (at -= low; span > 65535; span >>= 1) at >>= 1;
    return (rdch_u16)(at * 65535 / span);
}

/* A Live answer of one joystick, on the Live thread. */
static DWORD joystick_live(const struct ui_device *d, BYTE *out, DWORD size)
{
    static struct rdch_live_row row;
    static const struct rdch_live_arm arm = { 1, 0, 1, 1 };
    JOYCAPSA caps;
    JOYINFOEX info;
    int here;

    info.dwSize = sizeof(info);
    info.dwFlags = JOY_RETURNALL;
    here = !joy_caps(d->id - 1, &caps, sizeof(caps)) && !joy_read(d->id - 1, &info);
    if (here) {
        rdch_live_row(&row, d->id, d->generation, RDCH_LV_KIND_GAMEPAD, 1);
        row.flags |= RDCH_LV_S_HW_BUTTONS | RDCH_LV_S_DATA;
        row.hw_buttons = info.dwButtons;
        row.axis_mask = 3;
        row.axes[0] = axis(info.dwXpos, caps.wXmin, caps.wXmax);
        row.axes[1] = axis(info.dwYpos, caps.wYmin, caps.wYmax);
        if (caps.wCaps & JOYCAPS_HASZ) {
            row.axis_mask |= 4;
            row.axes[2] = axis(info.dwZpos, caps.wZmin, caps.wZmax);
        }
        if (caps.wCaps & JOYCAPS_HASR) {
            row.axis_mask |= 8;
            row.axes[3] = axis(info.dwRpos, caps.wRmin, caps.wRmax);
        }
        if (caps.wCaps & JOYCAPS_HASU) {
            row.axis_mask |= 16;
            row.axes[4] = axis(info.dwUpos, caps.wUmin, caps.wUmax);
        }
        if (caps.wCaps & JOYCAPS_HASV) {
            row.axis_mask |= 32;
            row.axes[5] = axis(info.dwVpos, caps.wVmin, caps.wVmax);
        }
        row.pov = caps.wCaps & JOYCAPS_HASPOV ? (rdch_u16)info.dwPOV : RDCH_LV_POV_CENTRED;
    }
    return rdch_live_answer(&row, here, &arm, GetTickCount(), out, size);
}

/* The Live thread's own: nothing else touches these two. */
static HANDLE live_handle = INVALID_HANDLE_VALUE;
static unsigned live_source;

static DWORD real_live(void *context, const struct ui_device *d, BYTE *out, DWORD size)
{
    DWORD got, error;

    (void)context;
    if (d->source >= UF_COUNT) return 0;
    if (d->source == UF_GAMEPAD && joysticks) return joystick_live(d, out, size);
    if (live_handle != INVALID_HANDLE_VALUE && live_source != d->source) {
        close_source(live_source, live_handle);
        live_handle = INVALID_HANDLE_VALUE;
    }
    if (live_handle == INVALID_HANDLE_VALUE) {
        live_source = d->source;
        live_handle = open_source(live_source, 0);
        if (live_handle == INVALID_HANDLE_VALUE) return 0;
    }
    got = call(live_source, &live_handle, RDCHCTL_LIVE, out, size, &error);
    /* A handle to a device that went away gives no more; the pipe serves
     * other programs too. */
    if (!got || live_source == UF_SERIAL) {
        close_source(live_source, live_handle);
        live_handle = INVALID_HANDLE_VALUE;
    }
    return got;
}

static const struct ui_env real = {
    NULL, real_find, real_load, real_save, real_reload, real_trial, real_live, cf_ui_action,
    cf_ui_keys
};

const struct ui_env *ui_real_env(int user)
{
    other_user = !user;
    found_once = recovered = 0;
    cf_zero(can_reload, sizeof(can_reload));
    return &real;
}

int ui_real_recovered(void)
{
    return recovered;
}

/* ---- the page used last ---- */
#define LAST_PAGES "LastPages"

static int last_pages(BYTE page[UD_KINDS])
{
    DWORD type, size = UD_KINDS;
    HKEY key;
    LONG rc;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, CF_MACHINE_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    rc = RegQueryValueExA(key, LAST_PAGES, NULL, &type, page, &size);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS && type == REG_BINARY && size == UD_KINDS;
}

unsigned ui_real_recall(unsigned kind)
{
    BYTE page[UD_KINDS];

    if (!last_pages(page) || page[kind] >= P_COUNT || ui_page_kind(page[kind]) != kind)
        return P_NONE;
    return page[kind];
}

void ui_real_keep(unsigned kind, unsigned shown)
{
    BYTE page[UD_KINDS];
    unsigned i;
    HKEY key;

    if (!last_pages(page))
        for (i = 0; i < UD_KINDS; ++i) page[i] = P_NONE;
    if (page[kind] == shown) return;
    page[kind] = (BYTE)shown;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, CF_MACHINE_KEY, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS) return;
    RegSetValueExA(key, LAST_PAGES, 0, REG_BINARY, page, UD_KINDS);
    RegCloseKey(key);
}

/* ---- About ---- */
static const char *windows_name(void)
{
    DWORD major = app.os.dwMajorVersion, minor = app.os.dwMinorVersion;

    if (app.vxd) return minor < 10 ? "Windows 95" : minor < 90 ? "Windows 98" : "Windows Me";
    if (major < 5) return "Windows NT";
    if (major == 5) return !minor ? "Windows 2000" : minor == 1 ? "Windows XP" : "Windows Server 2003";
    if (major == 6) return !minor ? "Windows Vista" : minor == 1 ? "Windows 7" : "Windows";
    return "Windows";
}

void ui_real_about(struct ui_start *start)
{
    /* where: s the system folder, d its drivers folder, p this program's */
    static const struct {
        const char *name, *what;
        char where;
    } known[] = {
        { "RDCHID.VXD", "Touch pad, stick, mouse, I2C, serial", 's' },
        { "RDCMOU.DRV", "Mouse driver", 's' }, { "RDCWHL.EXE", "Wheel program", 's' },
        { "rdcps2.sys", "PS/2 pad, stick, mouse, keyboard", 'd' },
        { "rdcsmb.sys", "Pad and stick on SMBus", 'd' }, { "rdchidi.sys", "I2C devices", 'd' },
        { "rdctser.sys", "Serial touch screen", 'd' },
        { "plati2c.sys", "I2C controller", 'd' }, { "PLAT.VXD", "I2C controller", 's' },
        { "rdctouch.sys", "USB touch screen, pen", 'd' }, { "rdcutpad.sys", "USB touch pad", 'd' },
        { "rdcupad.sys", "Game pad", 'd' }, { "RDCHMON.EXE", "Status icon", 'p' },
#ifdef CAL_NT31
        { "RDCHCFN.EXE", "This window", 'p' }
#else
        { "RDCHCF32.EXE", "This window", 'p' }
#endif
    };
    static char version[sizeof(known) / sizeof(known[0])][24], windows[CF_PATH], folder[CF_PATH + 24];
    static const char *file[sizeof(known) / sizeof(known[0])][3];
    char drivers[CF_PATH], path[CF_PATH];
    HMODULE dll = LoadLibraryA("VERSION.DLL");
    PVOID was = NULL;
    int real = real_names(&was, 1);
    unsigned i, n = 0;

    if (!cf_join(drivers, app.vxd ? app.windows : app.system, app.vxd ? "SYSTEM32\\DRIVERS" : "DRIVERS"))
        drivers[0] = 0;
    for (i = 0; i < sizeof(known) / sizeof(known[0]); ++i) {
        const char *in = known[i].where == 's' ? app.system : known[i].where == 'd' ? drivers :
                         app.program;

        if (known[i].where == 's' && !app.vxd) continue;
        if (!in[0] || !cf_join(path, in, known[i].name) || GetFileAttributesA(path) == 0xffffffffUL)
            continue;
        file_version(dll, path, version[n]);
        file[n][0] = known[i].name;
        file[n][1] = version[n];
        file[n++][2] = known[i].what;
    }
    if (real) real_names(&was, 0);
    if (dll) FreeLibrary(dll);
    wsprintfA(windows, "Windows:  %s %lu.%lu.%u %s", windows_name(), app.os.dwMajorVersion,
              app.os.dwMinorVersion, LOWORD(app.os.dwBuildNumber), app.os.szCSDVersion);
    wsprintfA(folder, "Installed in:  %s", app.program);
    start->version = "RDC WinHID " RDCH_PRODUCT_VERSION;
    start->windows = windows;
    start->folder = folder;
    start->files = n;
    start->file = (const char *const (*)[3])file;
}
