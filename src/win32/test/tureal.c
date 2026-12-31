/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of uireal.c: the settings window's look at a PC, over a registry
 * held in memory and drivers that answer as made up here. */
#include "client.h"
#include "uireal.h"
#include "uifind.h"
#include "calcli/calstat.h"
#include "store/winapi.h"
#include "rdchreload.h"
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>
#include "treg.inc"

struct cf_app app;
const char *const cf_services[] = { "rdcps2", "rdcsmb", "rdchidi", "platps2", NULL };

/* ---- Windows' registry calls, on the one in memory ---- */
#define DYN 7
static unsigned root_of(HKEY key, unsigned access)
{
    return key == HKEY_CURRENT_USER ? UR_USER : key == HKEY_DYN_DATA ? DYN :
           access & 0x100 ? UR_MACHINE64 : UR_MACHINE;
}

static LONG WINAPI reg_open(HKEY from, LPCSTR path, DWORD options, REGSAM access, PHKEY key)
{
    char whole[UI_PATH * 2];
    unsigned i, n;

    (void)options;
    if ((DWORD)from & 0x80000000UL) {
        if (fake_open(NULL, root_of(from, access), path, access, 0, key) == ERROR_SUCCESS)
            return ERROR_SUCCESS;
        /* A key with only keys below it is there too. */
        n = (unsigned)strlen(path);
        for (i = 0; i < key_count; ++i)
            if (keys[i].root == root_of(from, access) && !strnicmp(keys[i].path, path, n) &&
                keys[i].path[n] == '\\') {
                *key = (HKEY)(key_add(keys[i].root, path) + 1);
                return ERROR_SUCCESS;
            }
        return ERROR_FILE_NOT_FOUND;
    }
    sprintf(whole, "%s\\%s", keys[(unsigned)from - 1].path, path);
    return fake_open(NULL, keys[(unsigned)from - 1].root, whole, access, 0, key);
}

static LONG WINAPI reg_query(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    DWORD kind;

    (void)reserved;
    return fake_query(NULL, key, name, type ? type : &kind, data, size);
}

static LONG WINAPI reg_enum(HKEY key, DWORD index, LPSTR name, LPDWORD size, LPDWORD reserved,
                            LPSTR cls, LPDWORD cls_size, PFILETIME time)
{
    unsigned from = (unsigned)key - 1, i, n = (unsigned)strlen(keys[from].path);

    (void)reserved; (void)cls; (void)cls_size; (void)time;
    for (i = 0; i < key_count; ++i)
        if (keys[i].root == keys[from].root && !strnicmp(keys[i].path, keys[from].path, n) &&
            keys[i].path[n] == '\\' && !strchr(keys[i].path + n + 1, '\\') && !index--) {
            strcpy(name, keys[i].path + n + 1);
            *size = (DWORD)strlen(name);
            return ERROR_SUCCESS;
        }
    return ERROR_NO_MORE_ITEMS;
}

static LONG WINAPI reg_close(HKEY key) { (void)key; return ERROR_SUCCESS; }

static LONG WINAPI reg_create(HKEY from, LPCSTR path, DWORD reserved, LPSTR cls, DWORD options, REGSAM access,
                              LPSECURITY_ATTRIBUTES security, PHKEY key, LPDWORD made)
{
    (void)reserved; (void)cls; (void)options; (void)security; (void)made;
    return fake_open(NULL, root_of(from, access), path, access, 1, key);
}

static LONG WINAPI reg_set(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE *data, DWORD size)
{
    (void)reserved;
    return fake_set(NULL, key, name, type, data, size);
}

/* ---- the drivers ---- */
#define HANDLES 0x7000
static struct {
    int there, live, level_only, busy, broken;
    DWORD caps;
    struct rdch_st_row row[4];
    unsigned rows, lives;
    struct rdch_live_row live_row[2];
    const char *waits;
    unsigned reloads, opened;
} driver[UF_COUNT];

HANDLE cal_device_open(enum cal_source source, int write)
{
    if (!driver[source].there || (write && denied)) return INVALID_HANDLE_VALUE;
    ++driver[source].opened;
    return (HANDLE)(HANDLES + source);
}

void cal_device_close(enum cal_source source, HANDLE handle)
{
    (void)handle;
    --driver[source].opened;
}

static HANDLE WINAPI open_file(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
                               DWORD how, DWORD flags, HANDLE like)
{
    (void)share; (void)security; (void)how; (void)flags; (void)like;
    if (!strcmp(path, "\\\\.\\RdcTPadL")) return cal_device_open((enum cal_source)UF_USBPAD, access != 0);
    if (!strcmp(path, "\\\\.\\RdcUsbPad")) return cal_device_open((enum cal_source)UF_GAMEPAD, access != 0);
    return INVALID_HANDLE_VALUE;
}

static BOOL WINAPI close_file(HANDLE handle)
{
    if ((unsigned)handle - HANDLES >= UF_COUNT) return CloseHandle(handle);     /* the mutex */
    cal_device_close((enum cal_source)((unsigned)handle - HANDLES), handle);
    return TRUE;
}

static DWORD answer(unsigned n, DWORD code, BYTE *out, DWORD size)
{
    struct rdch_live_arm arm = { 1, 0, 1, 1 };
    struct rdch_reload r;

    if (code == RDCHCTL_GET_VERSION) {
        rdch_put32(out, 0x100);
        rdch_put32(out + 4, driver[n].caps | RDCHCAP_VALID);
        return 8;
    }
    if (code == RDCHCTL_LIVE && driver[n].caps & RDCHCAP_LIVE)
        return rdch_live_answer(driver[n].live_row, driver[n].lives, &arm, 0, out, size);
    if (code == RDCHCTL_RELOAD && driver[n].caps & RDCHCAP_RELOAD) {
        if (driver[n].broken) {
            SetLastError(ERROR_READ_FAULT);
            return 0;
        }
        if (driver[n].busy) {
            SetLastError(ERROR_BUSY);
            return 0;
        }
        ++driver[n].reloads;
        rdch_reload_init(&r, 0x7f);
        if (driver[n].waits) rdch_reload_wait(&r, driver[n].waits, 0, RDCH_RL_WAIT_RESTART);
        return rdch_reload_answer(&r, out, size);
    }
    SetLastError(ERROR_INVALID_FUNCTION);
    return 0;
}

static BOOL WINAPI control(HANDLE handle, DWORD code, LPVOID in, DWORD in_size, LPVOID out, DWORD size,
                           LPDWORD got, LPOVERLAPPED ov)
{
    (void)in; (void)in_size; (void)ov;
    *got = answer((unsigned)handle - HANDLES, code, out, size);
    return *got != 0;
}

int cal_pipe_call(void *context, rdch_u32 code, const rdch_u8 *in, unsigned length, rdch_u8 *out,
                  unsigned capacity, unsigned *written)
{
    (void)context; (void)in; (void)length;
    *written = answer(UF_SERIAL, code, out, capacity);
    return *written ? CAL_OK : CAL_UNSUPPORTED;
}

int cal_status_read(struct cal_status *status, enum cal_source source, HANDLE *handle)
{
    unsigned i;

    (void)handle;
    memset(status, 0, sizeof(*status));
    for (i = 0; i < driver[source].rows; ++i) status->rows[status->count++] = driver[source].row[i];
    return driver[source].there;
}

/* ---- of the client ---- */
int cf_join(char *out, const char *dir, const char *name)
{
    char text[CF_PATH * 2];

    sprintf(text, "%s%s%s", dir, *dir && dir[strlen(dir) - 1] == '\\' ? "" : "\\", name);
    if (strlen(text) >= CF_PATH) return 0;
    strcpy(out, text);
    return 1;
}
void cf_zero(void *p, unsigned n) { memset(p, 0, n); }
LONG cf_dword(HKEY key, const char *name, DWORD *value)
{
    DWORD type, size = 4;

    return fake_query(NULL, key, name, &type, (BYTE *)value, &size);
}
int cf_reg_text(HKEY key, const char *name, char *text, DWORD size)
{
    DWORD type;

    text[0] = 0;
    return fake_query(NULL, key, name, &type, (BYTE *)text, &size) == ERROR_SUCCESS;
}
int cf_service_key(const char *service, const char *below, HKEY *key)
{
    char path[CF_PATH];

    sprintf(path, "%s\\%s%s%s", CF_SERVICES, service, below ? "\\" : "", below ? below : "");
    return (int)reg_open(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, key);
}
int cf_legacy_log_scale(const char *service) { return !strncmp(service, "plat", 4); }
int cf_level(DWORD *level) { *level = 1; return 1; }
static DWORD set_level = 99;
int cf_set_level(DWORD level) { set_level = level; return 1; }
static unsigned helper_starts;
void cf_start_status_program(void) { ++helper_starts; }
static struct cf_viewed viewed[6];
static unsigned views;
int cf_view_list(void (*each)(void *, const struct cf_viewed *), void *context)
{
    unsigned i;

    for (i = 0; i < views; ++i) each(context, &viewed[i]);
    return 1;
}
static int native_64;
static int native(void) { return native_64; }
static struct rdch_winapi made_up;
#define rdch_winapi_real made_up
int cf_ui_action(void *c, HWND w, unsigned a, const struct ui_device *d, unsigned p)
{
    (void)c; (void)w; (void)a; (void)d; (void)p;
    return 0;
}
int cf_ui_keys(const char *text) { return *text != 0; }

static char files[8][CF_PATH];
static unsigned file_count;
static DWORD WINAPI file_attributes(LPCSTR path)
{
    unsigned i;

    for (i = 0; i < file_count; ++i)
        if (!lstrcmpiA(files[i], path)) return FILE_ATTRIBUTE_NORMAL;
    return 0xffffffffUL;
}

/* ---- the joysticks of Windows ---- */
static UINT WINAPI joys(void) { return 3; }
static UINT WINAPI joy_what(UINT n, JOYCAPSA *caps, UINT size)
{
    (void)size;
    memset(caps, 0, sizeof(*caps));
    caps->wMid = 0x45e;
    caps->wPid = n == 1 ? 0x28e : 0x111;
    caps->wXmax = 80000;
    caps->wYmax = 65535;
    caps->wZmin = 100;
    caps->wZmax = 300;
    caps->wCaps = JOYCAPS_HASZ;
    return n > 1;
}
static UINT WINAPI joy_where(UINT n, JOYINFOEX *info)
{
    (void)n;
    info->dwXpos = 40000;
    info->dwYpos = 0;
    info->dwZpos = 200;
    info->dwButtons = 5;
    return 0;
}
static HMODULE WINAPI load(LPCSTR name) { return strcmp(name, "WINMM.DLL") ? (HMODULE)NULL : (HMODULE)16; }
static FARPROC WINAPI proc(HMODULE module, LPCSTR name)
{
    (void)module;
    return !strcmp(name, "joyGetNumDevs") ? (FARPROC)(DWORD)joys : !strcmp(name, "joyGetDevCapsA") ? (FARPROC)(DWORD)joy_what :
           !strcmp(name, "joyGetPosEx") ? (FARPROC)(DWORD)joy_where : NULL;
}

#define RegOpenKeyExA reg_open
#define RegQueryValueExA reg_query
#define RegEnumKeyExA reg_enum
#define RegCloseKey reg_close
#define RegCreateKeyExA reg_create
#define RegSetValueExA reg_set
#define CreateFileA open_file
#define CloseHandle close_file
#define DeviceIoControl control
#define GetFileAttributesA file_attributes
#define LoadLibraryA load
#define GetProcAddress proc
/* Never the registry of the PC the test runs on. */
#define ui_windows_registry fake
#include "uireal.c"

/* ---- the tests ---- */
#define SV "System\\CurrentControlSet\\Services\\"
#define EN "System\\CurrentControlSet\\Enum\\"
static struct ui_model m;
static const struct ui_env *env;

/* The program ends: Windows takes back what it held. */
static void ended(void)
{
    while (trial_owner && ReleaseMutex(trial_owner)) {}
    if (trial_owner) CloseHandle(trial_owner);
    trial_owner = NULL;
    trials_held = 0;
    memset(trial_of, 0, sizeof(trial_of));
}

static void pc(unsigned major, unsigned minor, int nine_x)
{
    ended();
    clear();
    memset(driver, 0, sizeof(driver));
    memset(&app, 0, sizeof(app));
    memset(&m, 0, sizeof(m));
    app.os.dwMajorVersion = major;
    app.os.dwMinorVersion = minor;
    app.vxd = nine_x;
    strcpy(app.os.szCSDVersion, "Service Pack 6");
    strcpy(app.program, "C:\\RDC");
    strcpy(app.system, "C:\\WINDOWS\\SYSTEM");
    file_count = views = helper_starts = 0;
    native_64 = 0;
    rdch_winapi_real.native64 = native;
    env = ui_real_env(1);
}

static void add_row(unsigned n, rdch_u32 id, unsigned kind)
{
    struct rdch_st_row *r = &driver[n].row[driver[n].rows++];

    driver[n].there = 1;
    memset(r, 0, sizeof(*r));
    r->id = id;
    r->generation = 1;
    r->kind = (rdch_u16)kind;
    r->state = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED;
}

static void add_live(unsigned n, rdch_u32 id, rdch_u16 kind)
{
    driver[n].there = 1;
    driver[n].caps |= RDCHCAP_LIVE | RDCHCAP_RELOAD;
    rdch_live_row(&driver[n].live_row[driver[n].lives++], id, 1, kind, 1);
}

static struct ui_store *store(unsigned kind)
{
    return ui_store_of(&m, kind);
}

static int all_closed(void)
{
    unsigned i, open = 0;

    for (i = 0; i < UF_COUNT; ++i) open += driver[i].opened;
    return !open;
}

static LONG change(struct ui_store *s, unsigned field, DWORD value)
{
    struct ui_result result;

    s->now[field] = value;
    ui_apply(&m, env, &result);
    return result.failed ? ERROR_WRITE_FAULT : ERROR_SUCCESS;
}

static void xp(void)
{
    struct ui_store *s;
    struct ui_device d;
    BYTE bytes[RDCH_LV_MAX_BLOCK];
    struct rdch_live_head head;
    static struct rdch_live_row row;
    DWORD got;

    pc(5, 1, 0);
    key_add(UR_MACHINE, SV "rdcps2\\Parameters");
    key_add(UR_MACHINE, SV "rdchidi\\Parameters");
    add_row(UF_PS2, 1, RDCH_ST_KIND_PAD);
    add_live(UF_PS2, 1, RDCH_LV_KIND_PAD);
    add_live(UF_PS2, 0x100, RDCH_LV_KIND_MOUSE);
    put_number(UR_MACHINE, SV "rdcupad\\Enum", "Count", 1);
    put_text(UR_MACHINE, SV "rdcupad\\Enum", "0", "USB\\VID_045E&PID_028E\\1234");
    put_text(UR_MACHINE, EN "USB\\VID_045E&PID_028E\\1234", "Driver", "{745a}\\0004");
    put_number(UR_MACHINE, "System\\CurrentControlSet\\Control\\Class\\{745a}\\0004", "RdcUsbPadLayout", 2);
    key_add(UR_MACHINE, EN "USB\\VID_045E&PID_028E\\1234\\Device Parameters");
    env->find(env->context, &m);
    check(all_closed(), "every handle is closed again");
    s = store(US_GAME);
    check(s && s->loaded[U_LAYOUT] == 2 && s->writable, "2000 to 7: a game pad's own class key");
    check(change(s, U_LAYOUT, 1) == ERROR_SUCCESS &&
          stored(UR_MACHINE, "System\\CurrentControlSet\\Control\\Class\\{745a}\\0004", "RdcUsbPadLayout") == 1 &&
          s->waits[U_LAYOUT] == UW_REPLUG, "changed there, for the next time it is plugged in");
    put_number(UR_MACHINE, EN "USB\\VID_045E&PID_028E\\1234\\Device Parameters", "RdcUsbPadDeadzone", 77);
    env->find(env->context, &m);
    s = store(US_GAME);
    check(s && s->loaded[U_DEADZONE] == 77 && s->loaded[U_LAYOUT] == 1,
          "2000 to 7: this pad's own values win over its class key's");
    memset(&d, 0, sizeof(d));
    for (got = 0; got < m.devices; ++got)
        if (m.device[got].kind == UD_GAME) d = m.device[got];
    check(d.live && d.id == 2, "the joystick of Windows with our pad's numbers");
    got = env->live(env->context, &d, bytes, sizeof(bytes));
    check(got && rdch_live_head(&head, bytes, got) && head.count == 1 && rdch_live_read(&row, bytes, got, 0) &&
          row.axes[0] == 32767 && row.axes[2] == 32767 && row.axis_mask == 7 && row.hw_buttons == 5 &&
          row.pov == RDCH_LV_POV_CENTRED, "and its place, from 0 to 65535");

    s = store(US_PAD);
    driver[UF_PS2].waits = "TouchpadPinch";
    s->now[PADSET_PINCH] = 1;
    check(change(s, PADSET_TAP, 0) == ERROR_SUCCESS && driver[UF_PS2].reloads == 1 &&
          s->waits[PADSET_TAP] == UW_NOW && s->waits[PADSET_PINCH] == UW_RESTART && !s->ask,
          "the driver says what still waits");
    driver[UF_PS2].busy = 1;
    change(s, PADSET_TAP, 1);
    check(s->ask, "a driver in a calibration is asked again later");
    driver[UF_PS2].busy = 0;
    change(s, PADSET_TAP, 1);
    check(!s->ask && driver[UF_PS2].reloads == 2, "and then it is");
    driver[UF_PS2].caps &= ~RDCHCAP_RELOAD;
    env->find(env->context, &m);
    s = store(US_PAD);
    change(s, PADSET_TAP, 0);
    check(!s->ask && s->waits[PADSET_TAP] == UW_RESTART, "an older driver: after a restart");
    check(all_closed(), "every handle is closed again after Apply");
}

/* The status program of 2000 to 7 takes a serial screen's direction itself. */
static void serial_screen(void)
{
    struct ui_store *s;

    pc(5, 1, 0);
    add_row(UF_SERIAL, 1, RDCH_ST_KIND_SCREEN);
    driver[UF_SERIAL].caps = RDCHCAP_LIVE;
    env->find(env->context, &m);
    s = store(US_TOUCH);
    check(s && change(s, U_ROTATION, 90) == ERROR_SUCCESS && !s->ask && s->waits[U_ROTATION] == UW_NOW,
          "a serial screen's direction counts at once: the question comes");
}

static void logs(void)
{
    struct ui_store *s;
    struct ui_result result;

    pc(4, 0, 0);
    put_number(UR_MACHINE, SV "rdcps2\\Parameters", "DebugLevel", 2);
    key_add(UR_MACHINE, SV "rdchidi\\Parameters");
    key_add(UR_MACHINE, SV "platps2\\Parameters");
    env->find(env->context, &m);
    s = store(US_USER);
    check(m.log_drivers && !strcmp(m.log_drivers[0], "rdcps2") && !strcmp(m.log_drivers[1], "rdchidi") &&
          !m.log_drivers[2] && s->loaded[U_LOGLEVEL] == 2, "the drivers with a log level");
    ui_log_choose(&m, s, 1);
    env->find(env->context, &m);
    s = store(US_USER);
    writes = 0;
    ui_apply(&m, env, &result);
    check(!writes && s->loaded[U_LOGDRIVER] == 1 && s->loaded[U_LOGLEVEL] == 1,
          "Look again and Apply write no log level by themselves");
    s->now[U_LOGLEVEL] = 0;
    ui_apply(&m, env, &result);
    check(stored(UR_MACHINE, SV "rdchidi\\Parameters", "DebugLevel") == 0 &&
          stored(UR_MACHINE, SV "rdcps2\\Parameters", "DebugLevel") == 2 && result.waits == UW_RESTART,
          "a new level goes to its driver and waits for the next start");
    pc(4, 10, 1);
    driver[UF_VXD].there = 1;
    env->find(env->context, &m);
    s = store(US_USER);
    s->now[U_LOGLEVEL] = 2;
    ui_apply(&m, env, &result);
    check(set_level == 2 && result.waits == UW_NOW, "9x: the driver takes it at once");
}

static void windows_98(void)
{
    struct ui_store *s;

    pc(4, 10, 1);
    strcpy(files[file_count++], "C:\\WINDOWS\\SYSTEM\\RDCWHL.EXE");
    put_text(DYN, "Config Manager\\Enum\\C100", "HardWareKey", "USB\\VID_045E&PID_028E\\1");
    put_text(UR_MACHINE, "Enum\\USB\\VID_045E&PID_028E\\1", "Driver", "HIDClass\\0002");
    put_text(UR_MACHINE, SV "Class\\HIDClass\\0002", "NTMPDriver", "rdcupad.sys");
    put_number(UR_MACHINE, "Enum\\USB\\VID_045E&PID_028E\\1", "RdcUsbPadDeadzone", 77);
    put_text(DYN, "Config Manager\\Enum\\C200", "HardWareKey", "USB\\VID_06CB&PID_0001\\1");
    put_text(UR_MACHINE, "Enum\\USB\\VID_06CB&PID_0001\\1", "Driver", "HIDClass\\0005");
    put_text(UR_MACHINE, SV "Class\\HIDClass\\0005", "NTMPDriver", "rdcutpad.sys");
    put_text(UR_MACHINE, SV "Class\\HIDClass\\0006", "NTMPDriver", "rdcutpad.sys");
    put_text(UR_MACHINE, SV "Class\\HIDClass\\0007", "NTMPDriver", "hidusb.sys");
    env->find(env->context, &m);

    s = store(US_GAME);
    check(s && s->loaded[U_DEADZONE] == 77, "9x: a game pad's own values win over its class key's");
    s = store(US_PAD);
    check(s && change(s, PADSET_TAP, 0) == ERROR_SUCCESS &&
          stored(UR_MACHINE, SV "Class\\HIDClass\\0005", "TouchpadTap") == 0 &&
          stored(UR_MACHINE, SV "Class\\HIDClass\\0006", "TouchpadTap") == 0 &&
          stored(UR_MACHINE, SV "Class\\HIDClass\\0007", "TouchpadTap") == NONE,
          "9x: an unplugged USB pad's key is written too, another driver's is not");
    s = store(US_USER);
    s->now[U_SOUND] = 1;
    s->now[U_SHOWSTATUS] = 0;
    change(s, U_QUICKKEY, 0);
    check(helper_starts == 1 && stored(UR_USER, "Software\\RDC\\WinHid", "TouchSound") == 1,
          "the sound starts the status program");
}

static void lines(void)
{
    pc(4, 10, 1);
    add_row(UF_VXD, 1, RDCH_ST_KIND_PAD);
    add_row(UF_VXD, UF_VXD_SERIAL, RDCH_ST_KIND_SCREEN);
    views = 5;
    memset(viewed, 0, sizeof(viewed));
    viewed[0].name = "Standard keyboard";
    viewed[0].who = CF_BY_WINDOWS;
    viewed[0].source = CF_NO_SOURCE;
    viewed[1].name = "PS/2 Port Mouse";
    viewed[1].who = CF_BY_RDC;
    viewed[1].pointer = 1;
    viewed[2].name = "USB pad";
    viewed[2].who = CF_BY_NONE;
    viewed[2].state = 28;
    viewed[2].source = CF_NO_SOURCE;
    viewed[3].kind = RDCH_ST_KIND_SCREEN;
    viewed[3].row = UF_VXD_SERIAL;
    viewed[3].said = "needs calibration";
    viewed[4].kind = RDCH_ST_KIND_REFUSAL;
    viewed[4].row = 5;
    viewed[4].said = "refused by the driver";
    env->find(env->context, &m);
    check(m.lines == 5 && m.line[0].device == UI_NO_STORE && !strcmp(m.line[0].driver, "Windows") &&
          m.line[1].device == 0 && !strcmp(m.line[1].state, "working") &&
          !strcmp(m.line[2].state, "not working (28)"), "General: Devices");
    check(!strcmp(m.line[3].name, "A device") && !strcmp(m.line[3].state, "refused by the driver") &&
          !strcmp(m.line[4].name, "Serial touch screen") && !strcmp(m.line[4].state, "needs calibration"),
          "a refusal has a line, and a device that Windows does not list");
}

static void directions(void)
{
    struct ui_store *s;
    DWORD old[U_FIELDS];

    pc(4, 0, 0);
    key_add(UR_MACHINE, SV "rdchidi\\Parameters");
    add_row(UF_I2C, 1, RDCH_ST_KIND_SCREEN);
    driver[UF_I2C].caps = RDCHCAP_RELOAD;
    env->find(env->context, &m);
    s = store(US_TOUCH);
    memcpy(old, s->loaded, sizeof(old));
    check(env->trial(env->context, &m, s, UI_TRIAL_KEEP), "the old direction is noted");
    change(s, U_ROTATION, 90);
    /* Another window starts meanwhile: it is another program with its own handle. */
    check(ui_turn_back(&m, env, s, old) && stored(UR_MACHINE, SV "rdchidi\\Parameters", "TouchRotation") == NONE &&
          s->loaded[U_ROTATION] == 0 && driver[UF_I2C].reloads == 2, "put back as it was, and the driver knows");
    env->trial(env->context, &m, s, UI_TRIAL_FORGET);
    env->trial(env->context, &m, s, UI_TRIAL_KEEP);
    change(s, U_ROTATION, 180);
    ended();
    env = ui_real_env(1);
    env->find(env->context, &m);
    check(ui_real_recovered() == 1 && store(US_TOUCH)->loaded[U_ROTATION] == 0 &&
          driver[UF_I2C].reloads == 4, "the next start puts it back and the driver knows");
}

/* Two USB screens of 98 that were turned differently; one key fails. */
static void two_screens(void)
{
#define C1 SV "Class\\HIDClass\\0008"
#define C2 SV "Class\\HIDClass\\0009"
    static DWORD old[U_FIELDS];
    struct ui_store *s;
    unsigned i;

    pc(4, 10, 1);
    add_row(UF_TOUCH, 1, RDCH_ST_KIND_SCREEN);
    driver[UF_TOUCH].caps = RDCHCAP_RELOAD;
    put_text(UR_MACHINE, C1, "NTMPDriver", "rdctouch.sys");
    put_text(UR_MACHINE, C2, "NTMPDriver", "rdctouch.sys");
    put_number(UR_MACHINE, C2 "\\Parameters", "TouchRotation", 180);
    env->find(env->context, &m);
    s = store(US_TOUCH);
    check(s && s->differs[U_ROTATION], "two screens, turned differently");
    if (!s) return;
    memcpy(old, s->loaded, sizeof(old));
    s->now[U_ROTATION] = 90;
    env->trial(env->context, &m, s, UI_TRIAL_KEEP);
    change(s, U_ROTATION, 90);
    denied_path = C2 "\\Parameters";
    writes = 0;
    check(!ui_turn_back(&m, env, s, old) && stored(UR_MACHINE, C1 "\\Parameters", "TouchRotation") == NONE &&
          stored(UR_MACHINE, C2 "\\Parameters", "TouchRotation") == 90 &&
          named(UR_MACHINE, C2 "\\Parameters", "SettingsTrial"), "what cannot be put back stays noted");
    check(!trials_held, "and holds no other window up");
    check(driver[UF_TOUCH].reloads == 2 && s->noted == 1, "each has a whole direction: the driver is told");
    /* The second write of a key fails: a mixture. */
    denied_path = NULL;
    put_number(UR_MACHINE, C2 "\\Parameters", "TouchInvertX", 1);
    fail_at = 2;
    i = driver[UF_TOUCH].reloads;
    check(!ui_turn_back(&m, env, s, old) && s->noted == 2 && driver[UF_TOUCH].reloads == i,
          "a mixture is kept from the driver");
    fail_at = 1;
    env->find(env->context, &m);
    s = store(US_TOUCH);
    check(s->noted == 2 && driver[UF_TOUCH].reloads == i && ui_real_recovered() < 0, "also when Look again fails");
    fail_at = 3;
    check(change(s, U_TAPSLOP, 2000) != ERROR_SUCCESS && driver[UF_TOUCH].reloads == i,
          "and stays so when another setting is applied");
    fail_at = 0;
    /* A new trial puts the noted one back first. */
    denied_path = NULL;
    env->trial(env->context, &m, s, UI_TRIAL_KEEP);
    env->trial(env->context, &m, s, UI_TRIAL_BACK);
    check(stored(UR_MACHINE, C2 "\\Parameters", "TouchRotation") == 180 && s->loaded[U_ROTATION] == 0,
          "each screen has its own direction again");
    env->trial(env->context, &m, s, UI_TRIAL_FORGET);
    env->trial(env->context, &m, s, UI_TRIAL_FORGET);
    /* A note that turns up later, with a screen that was away. */
    env->trial(env->context, &m, s, UI_TRIAL_KEEP);
    change(s, U_ROTATION, 270);
    ended();
    env->find(env->context, &m);
    check(ui_real_recovered() == 1 && stored(UR_MACHINE, C2 "\\Parameters", "TouchRotation") == 180,
          "Look again finds a note too");
    env->find(env->context, &m);
    check(!ui_real_recovered(), "and tells it once");
    /* An edge that suits the one screen and not the other. */
    put_number(UR_MACHINE, C1 "\\Parameters", "TouchXMax", 60000);
    put_number(UR_MACHINE, C2 "\\Parameters", "TouchXMax", 50000);
    env->find(env->context, &m);
    s = store(US_TOUCH);
    change(s, U_XMIN, 50000);
    check(stored(UR_MACHINE, C2 "\\Parameters", "TouchXMin") == 50000 &&
          stored(UR_MACHINE, C2 "\\Parameters", "TouchXMax") == 60000, "an edge goes with the one across from it");
}

/* One driver of 98 reads the direction and the start-up settings alike. */
static void half_turned(void)
{
    static DWORD old[U_FIELDS];
    struct ui_result result;
    struct ui_store *s, *start;
    unsigned i;

    pc(4, 10, 1);
    add_row(UF_VXD, 1, RDCH_ST_KIND_SCREEN);
    driver[UF_VXD].caps = RDCHCAP_RELOAD;
    key_add(UR_MACHINE, "Software\\RDC\\WinHid");
    env->find(env->context, &m);
    s = store(US_TOUCH);
    start = store(US_START);
    memcpy(old, s->loaded, sizeof(old));
    s->now[U_ROTATION] = 90;
    s->now[U_INVERTX] = 1;
    env->trial(env->context, &m, s, UI_TRIAL_KEEP);
    for (i = U_MRATE; i <= U_WHEELMODE && !ui_shown(&m, start, i); ++i) {}
    start->now[i] = !start->loaded[i];
    fail_at = 2;
    ui_apply(&m, env, &result);
    check(result.failed && s->half && start->ask && !driver[UF_VXD].reloads,
          "half a turn keeps the other settings from the driver too");
    check(ui_turn_back(&m, env, s, old) && driver[UF_VXD].reloads == 1, "until it is put back");
    ui_ask_drivers(&m, env, &result);
    check(!start->ask && driver[UF_VXD].reloads == 2, "and then they reach it");
    start->half = 1;
    check(ui_turn_back(&m, env, s, old) && s->ask && driver[UF_VXD].reloads == 2,
          "one direction put back is not told while another place has half of its own");
    start->half = 0;
    ui_ask_drivers(&m, env, &result);
    check(!s->ask && driver[UF_VXD].reloads == 3, "and is once that is over");
    env->trial(env->context, &m, s, UI_TRIAL_FORGET);

    /* The next start puts this screen back, and cannot do so for another. */
    add_row(UF_TOUCH, 1, RDCH_ST_KIND_SCREEN);
    put_text(UR_MACHINE, C1, "NTMPDriver", "rdctouch.sys");
    env->find(env->context, &m);
    for (i = 0; i < m.stores; ++i) {
        s = &m.store[i];
        if (s->kind != US_TOUCH) continue;
        s->now[U_ROTATION] = 90;
        s->now[U_INVERTX] = 1;
        env->trial(env->context, &m, s, UI_TRIAL_KEEP);
    }
    put_number(UR_MACHINE, "Software\\RDC\\WinHid", "TouchRotation", 90);
    put_number(UR_MACHINE, C1 "\\Parameters", "TouchRotation", 90);
    ended();
    denied_path = C1 "\\Parameters";
    i = driver[UF_VXD].reloads;
    env->find(env->context, &m);
    check(ui_mixed(&m) && stored(UR_MACHINE, "Software\\RDC\\WinHid", "TouchRotation") == NONE &&
          driver[UF_VXD].reloads == i, "a mixture elsewhere holds the driver up at the start too");
    denied_path = NULL;
    env->find(env->context, &m);
    check(!ui_mixed(&m) && driver[UF_VXD].reloads == i + 1, "with the other one mended it is told");

    /* Another window could not put a direction back: this one has not seen it. */
    s = store(US_TOUCH);
    s->now[U_ROTATION] = 90;
    s->now[U_INVERTX] = 1;
    env->trial(env->context, &m, s, UI_TRIAL_KEEP);
    put_number(UR_MACHINE, places.key[places.first[s - m.store]].path, "TouchRotation", 90);
    ended();
    memcpy(s->now, s->loaded, sizeof(s->now));
    i = driver[UF_VXD].reloads;
    s = store(US_START);
    s->ask = 1;
    ui_ask_drivers(&m, env, &result);
    check(s->ask && driver[UF_VXD].reloads == i, "what another window left half turned holds the driver up");
    env->find(env->context, &m);
    check(!store(US_START)->ask && driver[UF_VXD].reloads > i, "until Look again has put it back");

    /* A driver that cannot read the registry just now is asked again. */
    s = store(US_START);
    for (i = U_MRATE; i <= U_WHEELMODE && !ui_shown(&m, s, i); ++i) {}
    driver[UF_VXD].there = 0;
    change(s, i, !s->loaded[i]);
    check(s->ask, "a driver that could not be asked is asked again");
    driver[UF_VXD].there = 1;
    driver[UF_VXD].broken = 1;
    ui_ask_drivers(&m, env, &result);
    check(s->ask, "one that cannot read the registry too");
    driver[UF_VXD].broken = 0;
    ui_ask_drivers(&m, env, &result);
    check(!s->ask && !trial_owner, "and then it was; no window is held up meanwhile");
}

static DWORD WINAPI other_window(void *context)
{
    /* As in another program: a handle and a count of its own, one mutex. */
    HANDLE owner = trial_owner;
    int held = trials_held;

    trial_owner = NULL;
    trials_held = 0;
    env = ui_real_env(1);
    env->find(env->context, &m);
    *(int *)context = ui_real_recovered();
    if (trial_owner) CloseHandle(trial_owner);
    trial_owner = owner;
    trials_held = held;
    return 0;
}

static void two_windows(void)
{
    HANDLE thread;
    DWORD id;
    int seen = 9;

    pc(4, 0, 0);
    key_add(UR_MACHINE, SV "rdchidi\\Parameters");
    add_row(UF_I2C, 1, RDCH_ST_KIND_SCREEN);
    env->find(env->context, &m);
    env->trial(env->context, &m, store(US_TOUCH), UI_TRIAL_KEEP);
    thread = CreateThread(NULL, 0, other_window, &seen, 0, &id);
    WaitForSingleObject(thread, 10000);
    check(seen == 0 && named(UR_MACHINE, SV "rdchidi\\Parameters", "SettingsTrial"),
          "a second window leaves a direction on trial alone");
    env->trial(env->context, &m, store(US_TOUCH), UI_TRIAL_FORGET);
}

static void pages(void)
{
    pc(5, 1, 0);
    check(ui_real_recall(UD_PAD) == P_NONE, "no page was used yet");
    ui_real_keep(UD_PAD, P_PAD_SPEED);
    ui_real_keep(UD_MOUSE, P_MOUSE_WHEEL);
    check(ui_real_recall(UD_PAD) == P_PAD_SPEED && ui_real_recall(UD_MOUSE) == P_MOUSE_WHEEL &&
          ui_real_recall(UD_KEYS) == P_NONE, "each kind's last page");
}

unsigned ui_page_kind(unsigned page)
{
    return page <= P_PAD_GESTURES ? UD_PAD : page >= P_MOUSE_LIVE && page <= P_MOUSE_SIDE ? UD_MOUSE : UD_KINDS;
}

int main(void)
{
    /* The stores' own test uses these two. */
    (void)stored_type(0, "", "");
    (void)stored_text(0, "", "");
    xp();
    serial_screen();
    logs();
    windows_98();
    lines();
    directions();
    two_screens();
    half_turned();
    two_windows();
    pages();
    printf("Settings window on a PC: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
