/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of the touch pad page: the settings (padset.c), the search for
 * pads and sticks (padfind.c) and the window (padpage.c), over a registry
 * held in memory. "tpadpage show <case> <file.bmp>" saves the page's picture. */
#include "client.h"
#include "padpage.h"
#include <commctrl.h>
#include "showrow.h"
#include "calcli/callink.h"
#include "calcli/calstat.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;

static void check(int ok, const char *what)
{
    ++checks;
    if (!ok) {
        ++failures;
        printf("FAIL: %s\n", what);
    }
}

/* ------------------------------------------------------------- registry */

#define KEYS 64
#define VALUES 128

static char keys[KEYS][160];
static unsigned key_count;
static struct value {
    unsigned key;
    char name[40];
    DWORD type, size;
    BYTE data[1100];
} values[VALUES];
static unsigned value_count, writes, deletes;
static int denied, set_fails;

static void reg_clear(void)
{
    key_count = value_count = writes = deletes = 0;
    denied = set_fails = 0;
}

static int key_find(const char *path)
{
    unsigned i;
    for (i = 0; i < key_count; ++i)
        if (!lstrcmpiA(keys[i], path)) return (int)i;
    return -1;
}

static unsigned key_add(const char *path)
{
    int i = key_find(path);
    if (i >= 0) return (unsigned)i;
    strcpy(keys[key_count], path);
    return key_count++;
}

static struct value *value_find(unsigned key, const char *name)
{
    unsigned i;
    for (i = 0; i < value_count; ++i)
        if (values[i].key == key && !lstrcmpiA(values[i].name, name)) return &values[i];
    return NULL;
}

static void put(const char *path, const char *name, DWORD type, const void *data, DWORD size)
{
    unsigned key = key_add(path);
    struct value *v = value_find(key, name);
    if (!v) v = &values[value_count++];
    v->key = key;
    strcpy(v->name, name);
    v->type = type;
    v->size = size;
    memcpy(v->data, data, size);
}

static void put_number(const char *path, const char *name, DWORD number)
{
    put(path, name, REG_DWORD, &number, 4);
}

static void put_text(const char *path, const char *name, const char *text)
{
    put(path, name, REG_SZ, text, (DWORD)strlen(text) + 1);
}

static struct value *named(const char *path, const char *name)
{
    int key = key_find(path);
    return key < 0 ? NULL : value_find((unsigned)key, name);
}

/* The stored number, or 0xfeedface where there is none. */
static DWORD stored(const char *path, const char *name)
{
    struct value *v = named(path, name);
    DWORD number = 0;
    if (!v) return 0xfeedfaceUL;
    memcpy(&number, v->data, 4);
    return number;
}

static DWORD stored_type(const char *path, const char *name)
{
    struct value *v = named(path, name);
    return v ? v->type : 0;
}

static const char *stored_text(const char *path, const char *name)
{
    struct value *v = named(path, name);
    return v ? (const char *)v->data : "(none)";
}

static LONG fake_open(void *context, const char *path, REGSAM access, int create, HKEY *key)
{
    int i = key_find(path);
    (void)context;
    if (i < 0 && !create) return ERROR_FILE_NOT_FOUND;
    if (denied && (access & (KEY_SET_VALUE | KEY_CREATE_SUB_KEY))) return ERROR_ACCESS_DENIED;
    if (i < 0) i = (int)key_add(path);
    *key = (HKEY)(UINT_PTR)(i + 1);
    return ERROR_SUCCESS;
}

static void fake_close(void *context, HKEY key)
{
    (void)context;
    (void)key;
}

static LONG fake_query(void *context, HKEY key, const char *name, DWORD *type, BYTE *data,
                       DWORD *size)
{
    struct value *v = value_find((unsigned)(UINT_PTR)key - 1, name);
    (void)context;
    if (!v) return ERROR_FILE_NOT_FOUND;
    if (type) *type = v->type;
    if (v->size > *size) {
        *size = v->size;
        return ERROR_MORE_DATA;
    }
    memcpy(data, v->data, v->size);
    *size = v->size;
    return ERROR_SUCCESS;
}

static LONG fake_set(void *context, HKEY key, const char *name, DWORD type, const BYTE *data,
                     DWORD size)
{
    unsigned k = (unsigned)(UINT_PTR)key - 1;
    (void)context;
    if (set_fails) return ERROR_WRITE_FAULT;
    ++writes;
    put(keys[k], name, type, data, size);
    return ERROR_SUCCESS;
}

static LONG fake_remove(void *context, HKEY key, const char *name)
{
    struct value *v = value_find((unsigned)(UINT_PTR)key - 1, name);
    (void)context;
    if (!v) return ERROR_FILE_NOT_FOUND;
    ++deletes;
    *v = values[--value_count];
    return ERROR_SUCCESS;
}

static const struct padset_registry fake = {
    NULL, fake_open, fake_close, fake_query, fake_set, fake_remove
};

/* --------------------------------------------- what padfind.c asks for */

struct cf_app app;
static BYTE status_bytes[3][8];
static unsigned status_size[3], vxd_size;
static BYTE vxd_bytes[8];

void cf_zero(void *p, unsigned n)
{
    memset(p, 0, n);
}

int cf_join(char *out, const char *dir, const char *name)
{
    char text[CF_PATH * 2];
    if (strlen(dir) + strlen(name) + 2 > CF_PATH) return 0;
    wsprintfA(text, "%s\\%s", dir, name);
    strcpy(out, text);
    return 1;
}

static LONG WINAPI mock_open(HKEY root, LPCSTR path, DWORD options, REGSAM access, PHKEY key)
{
    char full[CF_PATH];
    int i;
    (void)options;
    (void)access;
    if (root == HKEY_DYN_DATA) wsprintfA(full, "DYN\\%s", path);
    else if (root == HKEY_LOCAL_MACHINE) strcpy(full, path);
    else wsprintfA(full, "%s\\%s", keys[(UINT_PTR)root - 1], path);
    i = key_find(full);
    if (i < 0) return ERROR_FILE_NOT_FOUND;
    *key = (HKEY)(UINT_PTR)(i + 1);
    return ERROR_SUCCESS;
}

static LONG WINAPI mock_close(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}

/* The subkeys of an opened key, one level down. */
static LONG WINAPI mock_enum(HKEY root, DWORD index, LPSTR name, LPDWORD size, LPDWORD reserved,
                             LPSTR cls, LPDWORD cls_size, PFILETIME time)
{
    const char *parent = keys[(UINT_PTR)root - 1];
    size_t n = strlen(parent);
    unsigned i;
    (void)reserved; (void)cls; (void)cls_size; (void)time;
    for (i = 0; i < key_count; ++i)
        if (!strncmp(keys[i], parent, n) && keys[i][n] == '\\' && !strchr(keys[i] + n + 1, '\\') &&
            !index--) {
            strcpy(name, keys[i] + n + 1);
            *size = (DWORD)strlen(name);
            return ERROR_SUCCESS;
        }
    return ERROR_NO_MORE_ITEMS;
}

int cf_reg_text(HKEY key, const char *name, char *text, DWORD size)
{
    struct value *v = value_find((unsigned)(UINT_PTR)key - 1, name);
    if (!v || v->type != REG_SZ || v->size > size) return 0;
    memcpy(text, v->data, v->size);
    return 1;
}

LONG cf_dword(HKEY key, const char *name, DWORD *value)
{
    struct value *v = value_find((unsigned)(UINT_PTR)key - 1, name);
    if (!v || v->size != 4) return ERROR_FILE_NOT_FOUND;
    memcpy(value, v->data, 4);
    return ERROR_SUCCESS;
}

int cf_service_key(const char *service, const char *subkey, HKEY *key)
{
    char path[CF_PATH];
    wsprintfA(path, "System\\CurrentControlSet\\Services\\%s", service);
    if (subkey) {
        strcat(path, "\\");
        strcat(path, subkey);
    }
    return (int)mock_open(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, key);
}

static int status_copy(const BYTE *from, unsigned n, void *out, DWORD *got)
{
    memcpy(out, from, n);
    *got = n;
    return n != 0;
}

int cf_ioctl(DWORD code, const DWORD *value, void *out, DWORD size, DWORD *got)
{
    (void)code; (void)value; (void)size;
    return status_copy(vxd_bytes, vxd_size, out, got);
}

HANDLE cal_device_open(enum cal_source source, int write)
{
    (void)write;
    if (source < CAL_PS2 || source > CAL_I2C || !status_size[source - CAL_PS2])
        return INVALID_HANDLE_VALUE;
    return (HANDLE)(UINT_PTR)source;
}

void cal_device_close(enum cal_source source, HANDLE handle)
{
    (void)source;
    (void)handle;
}

static BOOL WINAPI mock_control(HANDLE handle, DWORD code, LPVOID in, DWORD in_size, LPVOID out,
                                DWORD out_size, LPDWORD got, LPOVERLAPPED overlapped)
{
    unsigned i = (unsigned)(UINT_PTR)handle - CAL_PS2;
    (void)code; (void)in; (void)in_size; (void)out_size; (void)overlapped;
    return status_copy(status_bytes[i], status_size[i], out, got);
}

static int refused_rows;

/* The test's Status answer is a list of row kinds. */
int cal_status_decode(struct cal_status *status, const rdch_u8 *bytes, unsigned size)
{
    unsigned i;
    status->count = size;
    for (i = 0; i < size; ++i) {
        memset(&status->rows[i], 0, sizeof(status->rows[i]));
        status->rows[i].kind = bytes[i];
        if (refused_rows) status->rows[i].reason = RDCH_ST_R_BINDING_REFUSED;
    }
    return 1;
}

/* --------------------------------------------------- what the page asks */

static unsigned boxes;
static char last_box[200];
static int box_answer = IDYES;

static int WINAPI mock_box(HWND w, LPCSTR text, LPCSTR title, UINT flags)
{
    (void)w; (void)title; (void)flags;
    ++boxes;
    lstrcpynA(last_box, text, sizeof(last_box));
    return box_answer;
}

/* As Windows 95 and 98 may answer for a class that is there already: it
 * fails and leaves no error. */
static ATOM mock_register(const WNDCLASSA *cls)
{
    ATOM atom = RegisterClassA(cls);
    if (!atom) SetLastError(0);
    return atom;
}

static int test_no_work_area;

static BOOL WINAPI mock_work_area(UINT action, UINT param, PVOID value, UINT flags)
{
    if (action == SPI_GETWORKAREA && test_no_work_area) return FALSE;
    return SystemParametersInfoA(action, param, value, flags);
}

#define SystemParametersInfoA mock_work_area
#define RegisterClassA mock_register
#define RegOpenKeyExA mock_open
#define RegCloseKey mock_close
#define RegEnumKeyExA mock_enum
#define DeviceIoControl mock_control
#define MessageBoxA mock_box
#include "../padfind.c"
#include "../padpage.c"
#undef RegisterClassA
#undef RegOpenKeyExA
#undef RegCloseKey
#undef RegEnumKeyExA
#undef DeviceIoControl
#undef MessageBoxA

#define PS2 "System\\CurrentControlSet\\Services\\rdcps2\\Parameters"
#define PS2SERVICE "System\\CurrentControlSet\\Services\\rdcps2"
#define I2C "System\\CurrentControlSet\\Services\\rdchidi\\Parameters"
#define SMB "System\\CurrentControlSet\\Services\\rdcsmb\\Parameters"
#define USB "System\\CurrentControlSet\\Services\\rdcutpad\\Parameters"
#define MACHINE "Software\\RDC\\WinHid"
#define CLASS0 "System\\CurrentControlSet\\Services\\Class\\HIDClass\\0000"
#define CLASS1 "System\\CurrentControlSet\\Services\\Class\\HIDClass\\0001"
#define CLASS2 "System\\CurrentControlSet\\Services\\Class\\HIDClass\\0002"

static struct padset_system nt_system(unsigned major, unsigned minor)
{
    struct padset_system os = { 0 };
    os.major = major;
    os.minor = minor;
    os.pack = 6;
    return os;
}

static struct padset_system vxd_system(void)
{
    struct padset_system os = { 4, 10, 1, 0 };
    return os;
}

static struct padset_device device(unsigned place, int pad, int stick,
                                   const struct padset_system *os)
{
    struct padset_device d;
    memset(&d, 0, sizeof(d));
    d.place = place;
    d.pad = pad;
    d.stick = stick;
    if (padset_key(place, os, d.key[0])) d.keys = 1;
    return d;
}

static void test_places(void)
{
    struct padset_system xp = nt_system(5, 1), nt4 = nt_system(4, 0), me = vxd_system();
    char path[PADSET_PATH];

    check(padset_key(PADSET_PS2, &xp, path) && !strcmp(path, PS2), "PS/2 key");
    check(padset_key(PADSET_SMBUS, &xp, path) && !strcmp(path, SMB), "SMBus key");
    check(padset_key(PADSET_I2C, &nt4, path) && !strcmp(path, I2C), "I2C key");
    check(padset_key(PADSET_USB, &xp, path) && !strcmp(path, USB), "USB pad key on 2000 to 7");
    check(padset_key(PADSET_USB, &nt4, path) &&
          !strcmp(path, "System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCUTPAD\\Parameters"),
          "USB pad key under rdc-winwdm's host");
    check(!padset_key(PADSET_USB, &me, path), "USB pads on 9x have no fixed key");
    check(padset_key(PADSET_RDCHID, &me, path) && !strcmp(path, MACHINE), "RDCHID key");
    check(!padset_key(PADSET_RDCHID, &xp, path), "no RDCHID place on NT");
}

static unsigned offered(unsigned place, int pad, int stick, struct padset_system os)
{
    struct padset_device d = device(place, pad, stick, &os);
    return padset_fields(&d, &os);
}

static void test_fields(void)
{
    unsigned pinch = PADSET_BIT(PADSET_PINCH);

    check(offered(PADSET_PS2, 1, 0, nt_system(6, 1)) == PADSET_PAD_FIELDS, "a pad has no stick fields");
    check(offered(PADSET_PS2, 0, 1, nt_system(6, 1)) == PADSET_STICK_FIELDS, "a stick has no pad fields");
    check(offered(PADSET_I2C, 1, 1, nt_system(6, 1)) == PADSET_PAD_FIELDS, "I2C reads no stick value");
    check(offered(PADSET_USB, 1, 1, nt_system(5, 1)) == PADSET_PAD_FIELDS, "USB reads no stick value");
    check(!(offered(PADSET_PS2, 1, 0, nt_system(5, 0)) & pinch), "no PS/2 pinch on 2000");
    check(offered(PADSET_PS2, 1, 0, nt_system(5, 1)) & pinch, "PS/2 pinch on XP");
    check(offered(PADSET_PS2, 1, 0, nt_system(4, 0)) & pinch, "PS/2 pinch on NT 4.0");
    check(!(offered(PADSET_PS2, 1, 0, nt_system(3, 51)) & pinch), "no pinch on NT 3.51");
    {
        struct padset_system old = nt_system(4, 0);
        old.pack = 2;
        check(!(offered(PADSET_PS2, 1, 0, old) & pinch), "no pinch on NT 4.0 before SP3");
    }
    check(!(offered(PADSET_SMBUS, 1, 0, nt_system(4, 0)) & pinch), "no SMBus pinch on NT 4.0");
    check(offered(PADSET_SMBUS, 1, 0, nt_system(5, 0)) & pinch, "SMBus pinch on 2000");
    check(offered(PADSET_USB, 1, 0, vxd_system()) & pinch, "USB pad pinch on 9x");
    check(offered(PADSET_RDCHID, 1, 1, vxd_system()) == PADSET_RDCHID_FIELDS, "RDCHID fields");
    check(!(PADSET_RDCHID_FIELDS & (pinch | PADSET_BIT(PADSET_DRAGLOCK) | PADSET_BIT(PADSET_ACCEL))),
          "RDCHID has no drag lock, pinch or acceleration");
}

static void test_load(void)
{
    struct padset_system xp = nt_system(5, 1), me = vxd_system();
    struct padset_device d = device(PADSET_PS2, 1, 1, &xp);
    struct padset_values v;
    DWORD two = 2;

    reg_clear();
    padset_load(&fake, &d, &xp, &v);
    check(v.value[PADSET_TAP] == 1 && v.value[PADSET_TAPDRAG] == 1 && v.value[PADSET_DRAGLOCK] == 0 &&
          v.value[PADSET_SCROLL] == 2 && v.value[PADSET_EDGE] == 2 && v.value[PADSET_SPEED] == 100 &&
          v.value[PADSET_SCROLLSPEED] == 100 && v.value[PADSET_ACCEL] == 1 &&
          v.value[PADSET_SWIPE] == 1 && v.value[PADSET_PINCH] == 0 && v.value[PADSET_MIDDLE] == 1 &&
          v.value[PADSET_SENSITIVITY] == PADSET_UNSET && v.value[PADSET_STICKSPEED] == PADSET_UNSET,
          "a missing key gives the drivers' defaults");
    put_number(PS2, "TouchpadTap", 0);
    /* The bytes of 300, but not a number's type. */
    put(PS2, "TouchpadSpeed", REG_SZ, "\x2c\x01\0", 4);
    put_number(PS2, "TouchpadScrollSpeed", 5);
    put_number(PS2, "TouchpadScroll", 7);
    put(PS2, "TouchpadEdgeScroll", REG_BINARY, &two, 4);
    put_number(PS2, "StickSensitivity", 200);
    put_number(PS2, "StickSpeed", PADSET_UNSET);
    put_number(PS2SERVICE, "TouchpadTapDrag", 0);
    put_number(PS2SERVICE, "TouchpadTap", 1);
    padset_load(&fake, &d, &xp, &v);
    check(v.value[PADSET_TAP] == 0, "a stored value is read, Parameters before the service key");
    check(v.value[PADSET_SPEED] == 100, "a value of the wrong type reads as the default");
    check(v.value[PADSET_SCROLLSPEED] == 100 && v.value[PADSET_SCROLL] == 2,
          "a value out of range reads as the default");
    check(v.value[PADSET_SENSITIVITY] == 200 && v.value[PADSET_STICKSPEED] == PADSET_UNSET,
          "stick values: set and not set");
    check(v.value[PADSET_TAPDRAG] == 0, "a value missing under Parameters comes from the service key");
    put_number(PS2, "TouchpadDragLock", 2);
    padset_load(&fake, &d, &xp, &v);
    check(v.value[PADSET_DRAGLOCK] == 1, "any number in a yes or no value is yes");

    d = device(PADSET_RDCHID, 1, 1, &me);
    reg_clear();
    put(MACHINE, "TouchpadScroll", REG_BINARY, &two, 4);
    put_number(MACHINE, "TouchpadTap", 0);
    put_number(MACHINE, "TouchpadEdgeScroll", 1);
    padset_load(&fake, &d, &me, &v);
    check(v.value[PADSET_SCROLL] == 2 && v.value[PADSET_TAP] == 0, "9x takes DWORD and binary");
    check(v.value[PADSET_EDGE] == 2, "RDCHID's edge value 1 reads as the default");
    put_text(MACHINE, "Options", "/D -nostickscroll /COM1");
    padset_load(&fake, &d, &me, &v);
    check(v.value[PADSET_MIDDLE] == 0, "the switch in Options shows middle scrolling off");
    put_text(MACHINE, "Options", "/NOSTICKSCROLLX /D");
    padset_load(&fake, &d, &me, &v);
    check(v.value[PADSET_MIDDLE] == 1, "another switch is not that one");
}

static void test_save(void)
{
    struct padset_system xp = nt_system(5, 1), me = vxd_system();
    struct padset_device d = device(PADSET_PS2, 1, 1, &xp);
    struct padset_values before, after;
    DWORD one = 1;

    reg_clear();
    put_number(PS2, "TouchpadSpeed", 5000);
    put_text(PS2, "TouchpadAccel", "yes");
    padset_load(&fake, &d, &xp, &before);
    after = before;
    check(padset_save(&fake, &d, &xp, &before, &after, 0) == ERROR_SUCCESS && !writes,
          "nothing changed writes nothing");
    check(stored(PS2, "TouchpadSpeed") == 5000 && stored_type(PS2, "TouchpadAccel") == REG_SZ,
          "values the user did not change are kept");
    after.value[PADSET_TAP] = 0;
    check(padset_save(&fake, &d, &xp, &before, &after, 0) == ERROR_SUCCESS && writes == 1 &&
          stored(PS2, "TouchpadTap") == 0 && stored_type(PS2, "TouchpadTap") == REG_DWORD,
          "only the changed value is written");
    after = before;
    after.value[PADSET_SPEED] = 1001;
    check(padset_save(&fake, &d, &xp, &before, &after, 0) == ERROR_INVALID_PARAMETER,
          "a number above the range is refused");
    after.value[PADSET_SPEED] = 9;
    check(padset_save(&fake, &d, &xp, &before, &after, 0) == ERROR_INVALID_PARAMETER,
          "a number below the range is refused");

    reg_clear();
    after = before;
    after.value[PADSET_SENSITIVITY] = 150;
    check(padset_save(&fake, &d, &xp, &before, &after, 0) == ERROR_SUCCESS &&
          stored(PS2, "StickSensitivity") == 150, "a missing Parameters key is created");
    before = after;
    after.value[PADSET_SENSITIVITY] = PADSET_UNSET;
    check(padset_save(&fake, &d, &xp, &before, &after, 0) == ERROR_SUCCESS &&
          stored(PS2, "StickSensitivity") == PADSET_UNSET, "a cleared stick value is written as not set");

    reg_clear();
    put_number(PS2, "StickInertia", 40);
    put_number(PS2, "StickReach", PADSET_UNSET);
    put_number(PS2, "TouchpadTap", 0);
    put_number(PS2, "DebugLevel", 2);
    padset_load(&fake, &d, &xp, &before);
    padset_defaults(&after);
    check(padset_save(&fake, &d, &xp, &before, &after, 1) == ERROR_SUCCESS, "restore saves");
    check(stored(PS2, "TouchpadTap") == 1 && stored(PS2, "StickSensitivity") == 128 &&
          stored(PS2, "StickSpeed") == 97, "restore writes the defaults and power-on values");
    check(stored(PS2, "StickInertia") == 6, "restore resets a hidden stick value that is set");
    check(stored(PS2, "StickReach") == 10 && stored(PS2, "StickZTime") == 38 &&
          stored(PS2, "StickExtDevice") == 1 && stored(PS2, "StickPressSelect") == 0,
          "restore writes the power-on values where none was set");
    check(stored(PS2, "DebugLevel") == 2, "restore keeps other values");

    reg_clear();
    key_add(PS2);
    put_number(PS2SERVICE, "StickInertia", 40);
    padset_load(&fake, &d, &xp, &before);
    padset_defaults(&after);
    check(padset_save(&fake, &d, &xp, &before, &after, 1) == ERROR_SUCCESS &&
          stored(PS2, "StickInertia") == 6, "restore overrides a stick value of the service key");

    reg_clear();
    key_add(PS2SERVICE);
    denied = 1;
    check(padset_access(&fake, &d, &xp) == ERROR_ACCESS_DENIED,
          "no rights to create a missing Parameters key");

    /* RDCHID. */
    d = device(PADSET_RDCHID, 1, 1, &me);
    reg_clear();
    put_text(MACHINE, "Options", "/D  /NoStickScroll, /FUTURE:1 /nostickscroll");
    put(MACHINE, "TouchpadTap", REG_BINARY, &one, 4);
    put_number(MACHINE, "TouchpadAccel", 0);
    padset_load(&fake, &d, &me, &before);
    after = before;
    after.value[PADSET_TAP] = 0;
    check(padset_save(&fake, &d, &me, &before, &after, 0) == ERROR_SUCCESS &&
          stored(MACHINE, "TouchpadTap") == 0 && stored_type(MACHINE, "TouchpadTap") == REG_BINARY,
          "a binary value stays binary");
    check(!strcmp(stored_text(MACHINE, "Options"), "/D  /NoStickScroll, /FUTURE:1 /nostickscroll"),
          "Options is left alone when middle scrolling is not turned on");
    before = after;
    after.value[PADSET_MIDDLE] = 1;
    check(padset_save(&fake, &d, &me, &before, &after, 0) == ERROR_SUCCESS &&
          !strcmp(stored_text(MACHINE, "Options"), "/D  /FUTURE:1") &&
          stored(MACHINE, "StickMiddleScroll") == 1,
          "turning middle scrolling on removes that switch and nothing else");
    before = after;
    padset_defaults(&after);
    put_number(MACHINE, "StickSensitivity", 700);
    check(padset_save(&fake, &d, &me, &before, &after, 1) == ERROR_SUCCESS &&
          stored(MACHINE, "TouchpadTap") == 0xfeedfaceUL &&
          stored(MACHINE, "StickMiddleScroll") == 0xfeedfaceUL,
          "restore deletes RDCHID's values");
    check(stored(MACHINE, "StickSensitivity") == 128 && stored(MACHINE, "StickSpeed") == 97,
          "restore writes the stick's power-on values for RDCHID");
    before = after;
    before.value[PADSET_SENSITIVITY] = 200;
    after.value[PADSET_SENSITIVITY] = PADSET_UNSET;
    check(padset_save(&fake, &d, &me, &before, &after, 0) == ERROR_SUCCESS &&
          stored(MACHINE, "StickSensitivity") == 0xfeedfaceUL, "a cleared RDCHID value is deleted");
    check(stored(MACHINE, "TouchpadAccel") == 0 &&
          !strcmp(stored_text(MACHINE, "Options"), "/D  /FUTURE:1"),
          "restore keeps what RDCHID does not take");
    reg_clear();
    put_number(MACHINE, "StickSensitivity", 700);
    padset_load(&fake, &d, &me, &before);
    after = before;
    check(padset_save(&fake, &d, &me, &before, &after, 0) == ERROR_SUCCESS && !deletes &&
          stored(MACHINE, "StickSensitivity") == 700, "an unknown stick value is kept");

    /* USB pads on 9x: one key each, never created. */
    reg_clear();
    memset(&d, 0, sizeof(d));
    d.place = PADSET_USB;
    d.pad = 1;
    d.keys = 2;
    strcpy(d.key[0], CLASS0);
    strcpy(d.key[1], CLASS1);
    key_add(CLASS0);
    key_add(CLASS1);
    padset_load(&fake, &d, &me, &before);
    after = before;
    after.value[PADSET_SPEED] = 250;
    check(padset_save(&fake, &d, &me, &before, &after, 0) == ERROR_SUCCESS &&
          stored(CLASS0, "TouchpadSpeed") == 250 && stored(CLASS1, "TouchpadSpeed") == 250,
          "every USB pad's key gets the value");
    reg_clear();
    put_number(CLASS0, "TouchpadSpeed", 100);
    put_number(CLASS1, "TouchpadSpeed", 250);
    padset_load(&fake, &d, &me, &before);
    padset_defaults(&after);
    check(padset_save(&fake, &d, &me, &before, &after, 1) == ERROR_SUCCESS &&
          stored(CLASS1, "TouchpadSpeed") == 100, "restore reaches a second pad's own value");
    reg_clear();
    check(padset_save(&fake, &d, &me, &before, &after, 0) == ERROR_FILE_NOT_FOUND && !key_count,
          "a class key that is gone is not created");

    d = device(PADSET_PS2, 1, 0, &xp);
    reg_clear();
    key_add(PS2);
    check(padset_access(&fake, &d, &xp) == ERROR_SUCCESS, "access with rights");
    after = before;
    after.value[PADSET_TAP] = !before.value[PADSET_TAP];
    denied = 1;
    check(padset_access(&fake, &d, &xp) == ERROR_ACCESS_DENIED, "access without rights");
    check(padset_save(&fake, &d, &xp, &before, &after, 0) == ERROR_ACCESS_DENIED && !writes,
          "no rights, no write");
    denied = 0;
    set_fails = 1;
    check(padset_save(&fake, &d, &xp, &before, &after, 0) == ERROR_WRITE_FAULT,
          "a failed write is reported");
}

/* ---------------------------------------------------------------- search */

static void search_system(unsigned major, unsigned minor, int vxd)
{
    memset(&app, 0, sizeof(app));
    app.os.dwMajorVersion = major;
    app.os.dwMinorVersion = minor;
    app.vxd = vxd;
    app.caps = vxd ? RDCHCAP_STATUS : 0;
    memset(status_size, 0, sizeof(status_size));
    vxd_size = 0;
}

static void test_find(void)
{
    struct padpage_setup s;

    reg_clear();
    search_system(5, 1, 0);
    padpage_find(&s);
    check(!s.count, "no driver, no page");
    status_bytes[0][0] = RDCH_ST_KIND_STICK;
    status_size[0] = 1;
    status_bytes[2][0] = RDCH_ST_KIND_SCREEN;
    status_size[2] = 1;
    put_number("System\\CurrentControlSet\\Services\\rdcutpad\\Enum", "Count", 0);
    padpage_find(&s);
    check(s.count == 1 && s.device[0].place == PADSET_PS2 && s.device[0].stick && !s.device[0].pad,
          "a stick is found; a touch screen and an unplugged USB pad are not");
    put_number("System\\CurrentControlSet\\Services\\rdcutpad\\Enum", "Count", 1);
    padpage_find(&s);
    check(s.count == 2 && s.device[1].place == PADSET_USB && !strcmp(s.device[1].key[0], USB),
          "a plugged USB pad is found on 2000 to 7");

    reg_clear();
    search_system(5, 1, 0);
    status_bytes[1][0] = RDCH_ST_KIND_PAD;
    status_size[1] = 1;
    refused_rows = 1;
    padpage_find(&s);
    check(!s.count, "a refused pad is not offered");
    refused_rows = 0;

    /* A pointing stick alone: offered, with the stick's lines only. */
    reg_clear();
    search_system(5, 1, 0);
    status_bytes[0][0] = RDCH_ST_KIND_STICK;
    status_size[0] = 1;
    padpage_find(&s);
    check(s.count == 1 && s.device[0].stick && !s.device[0].pad &&
          padset_fields(&s.device[0], &s.system) == PADSET_STICK_FIELDS &&
          padpage_touchpad(&s) < 0, "a machine with only a stick gets a page");

    /* An SMBus pad with a stick behind it. */
    search_system(6, 1, 0);
    status_bytes[1][0] = RDCH_ST_KIND_PAD;
    status_bytes[1][1] = RDCH_ST_KIND_STICK;
    status_size[1] = 2;
    padpage_find(&s);
    check(s.count == 1 && s.device[0].place == PADSET_SMBUS && s.device[0].pad &&
          s.device[0].stick && (padset_fields(&s.device[0], &s.system) & PADSET_STICK_FIELDS) ==
          PADSET_STICK_FIELDS && padpage_touchpad(&s) == 0, "an SMBus pad with its stick");

    reg_clear();
    search_system(4, 0, 0);
    put_number("System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCUTPAD\\Parameters",
               "TouchpadTap", 1);
    key_add("System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCUTPAD");
    padpage_find(&s);
    check(s.count == 1 && s.device[0].place == PADSET_USB, "the hosted USB pad driver is found");

    reg_clear();
    search_system(4, 10, 1);
    vxd_bytes[0] = RDCH_ST_KIND_PAD;
    vxd_size = 1;
    key_add("DYN\\Config Manager\\Enum");
    put_text("DYN\\Config Manager\\Enum\\C0", "HardWareKey", "USB\\A\\1");
    put_text("DYN\\Config Manager\\Enum\\C1", "HardWareKey", "USB\\B\\1");
    put_text("Enum\\USB\\A\\1", "Driver", "HIDClass\\0000");
    put_text("Enum\\USB\\B\\1", "Driver", "HIDClass\\0001");
    put_text(CLASS0, "NTMPDriver", "rdcutpad.sys");
    put_text(CLASS1, "NTMPDriver", "rdctouch.sys");
    key_add("System\\CurrentControlSet\\Services\\Class\\HIDClass");
    put_text(CLASS2, "NTMPDriver", "rdcutpad.sys");
    padpage_find(&s);
    check(s.count == 2 && s.device[0].place == PADSET_RDCHID && s.device[0].pad &&
          s.device[1].place == PADSET_USB && s.device[1].keys >= 1 &&
          !strcmp(s.device[1].key[0], CLASS0), "9x: RDCHID's pad and the USB pad's own key");
    check(s.device[1].keys == 2 && !strcmp(s.device[1].key[1], CLASS2),
          "9x: an unplugged USB pad's key is written too");

    memset(&s, 0, sizeof(s));
    check(padpage_touchpad(&s) < 0, "/touchpad without a pad");
    s.count = 3;
    s.device[0].place = PADSET_PS2;
    s.device[0].stick = 1;
    s.device[1].place = PADSET_I2C;
    s.device[1].pad = 1;
    s.device[2].place = PADSET_USB;
    s.device[2].pad = 1;
    check(padpage_touchpad(&s) == 1, "/touchpad passes over a stick");
    s.device[2].place = PADSET_SMBUS;
    check(padpage_touchpad(&s) == 2, "/touchpad takes the SMBus pad first");

    memset(&s, 0, sizeof(s));
    s.system = nt_system(5, 0);
    check(padpage_stick(&s) < 0, "/trackpoint without a stick");
    s.count = 3;
    s.device[0].place = PADSET_PS2;
    s.device[0].pad = 1;
    s.device[1].place = PADSET_I2C;
    s.device[1].stick = 1;
    check(padpage_stick(&s) < 0, "/trackpoint passes over a stick with nothing to set");
    s.device[2].place = PADSET_PS2;
    s.device[2].stick = 1;
    check(padpage_stick(&s) == 2, "/trackpoint finds the stick with settings");
    /* Two sticks: the Devices list selects the first, and the page agrees. */
    s.device[0].place = PADSET_PS2;
    s.device[0].stick = 1;
    s.device[2].place = PADSET_SMBUS;
    check(padpage_stick(&s) == 0, "/trackpoint takes the first stick, as the list does");
}

/* The Devices list selects a row that comes into view, in the list the window
 * has after it shrank. */
static void test_show_row(void)
{
    typedef void (WINAPI *init_fn)(void);
    HMODULE common = LoadLibraryA("COMCTL32.DLL");
    init_fn init = common ? (init_fn)GetProcAddress(common, "InitCommonControls") : NULL;
    HWND list;
    LVITEMA item;
    char text[8];
    int i, top;

    list = CreateWindowExA(0, "LISTBOX", "", WS_POPUP | LBS_NOINTEGRALHEIGHT, 0, 0, 200, 100,
                           NULL, NULL, GetModuleHandleA(NULL), NULL);
    for (i = 0; i < 60; ++i) SendMessageA(list, LB_ADDSTRING, 0, (LPARAM)"row");
    show_row(list, 0, 30);
    check(SendMessageA(list, LB_GETCURSEL, 0, 0) == 30 &&
          SendMessageA(list, LB_GETTOPINDEX, 0, 0) == 30, "a list box row is selected at the top");
    DestroyWindow(list);
    check(init != NULL, "the common controls are there");
    if (!init) return;
    init();
    list = CreateWindowExA(0, WC_LISTVIEWA, "", WS_POPUP | LVS_REPORT | LVS_NOCOLUMNHEADER |
                           LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0, 0, 200, 100,
                           NULL, NULL, GetModuleHandleA(NULL), NULL);
    {
        LVCOLUMNA column;
        memset(&column, 0, sizeof(column));
        column.mask = LVCF_WIDTH;
        column.cx = 150;
        SendMessageA(list, LVM_INSERTCOLUMNA, 0, (LPARAM)&column);
    }
    strcpy(text, "row");
    for (i = 0; i < 60; ++i) {
        memset(&item, 0, sizeof(item));
        item.mask = LVIF_TEXT;
        item.iItem = i;
        item.pszText = text;
        SendMessageA(list, LVM_INSERTITEMA, 0, (LPARAM)&item);
    }
    show_row(list, 1, 30);
    top = (int)SendMessageA(list, LVM_GETTOPINDEX, 0, 0);
    check(SendMessageA(list, LVM_GETITEMSTATE, 30, LVIS_SELECTED) == LVIS_SELECTED,
          "a list view row is selected");
    check(top == 30, "a list view row is shown at the top");
    DestroyWindow(list);
}

/* ------------------------------------------------------------------ page */

static struct padpage_setup setup_page(struct padset_system os, unsigned place, int pad,
                                       int stick)
{
    struct padpage_setup s;
    memset(&s, 0, sizeof(s));
    s.registry = &fake;
    s.system = os;
    s.count = 1;
    s.device[0] = device(place, pad, stick, &os);
    if (!s.device[0].keys) {
        strcpy(s.device[0].key[0], place == PADSET_USB ? CLASS0 : MACHINE);
        s.device[0].keys = 1;
    }
    return s;
}

static void press(unsigned id)
{
    SendMessageA(padpage_window, WM_COMMAND, id, 0);
}

static int ticked(unsigned field)
{
    return SendMessageA(control_of[field], BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static void tick(unsigned field, int on)
{
    SendMessageA(control_of[field], BM_SETCHECK, on, 0);
}

static const char *text_of(HWND w)
{
    static char text[200];
    GetWindowTextA(w, text, sizeof(text));
    return text;
}

static int visible(HWND w)
{
    return (GetWindowLongA(w, GWL_STYLE) & WS_VISIBLE) != 0;
}

static int enabled(unsigned field)
{
    return IsWindowEnabled(control_of[field]) != 0;
}

static void close_page(void)
{
    if (padpage_window) DestroyWindow(padpage_window);
}

/* No two controls of the page answer the same Alt letter. */
static unsigned letters[26], clashes;

static BOOL CALLBACK letter(HWND w, LPARAM unused)
{
    const char *text = text_of(w);
    const char *at = strchr(text, '&');
    (void)unused;
    if (at && at[1]) {
        unsigned c = (unsigned)((at[1] | 0x20) - 'a');
        if (c < 26 && letters[c]++) ++clashes;
    }
    return TRUE;
}

/* a key as the window's message loop passes it on */
static void key(unsigned field, unsigned code)
{
    MSG m;

    SetFocus(control_of[field]);
    memset(&m, 0, sizeof(m));
    m.hwnd = control_of[field];
    m.message = WM_KEYDOWN;
    m.wParam = code;
    m.lParam = 1;
    if (!IsDialogMessageA(padpage_window, &m)) DispatchMessageA(&m);
    m.message = WM_KEYUP;
    m.lParam = 0xC0000001UL;
    if (!IsDialogMessageA(padpage_window, &m)) DispatchMessageA(&m);
}

/* Every word and number of the slider rows fits its place, and no part of a
 * row covers another. */
static int rows_fit(void)
{
    static const unsigned field[] = { PADSET_SPEED, PADSET_SCROLLSPEED, PADSET_SENSITIVITY, PADSET_STICKSPEED };
    HWND part[6];
    RECT r, o, both;
    unsigned i, a, b;
    int ok = 1;

    for (i = 0; i < 4; ++i) {
        part[0] = label_of[field[i]];
        part[1] = low_of[field[i]];
        part[2] = control_of[field[i]];
        part[3] = high_of[field[i]];
        part[4] = number_of[field[i]];
        part[5] = unset_of[field[i]];
        for (a = 0; a < 6; ++a) {
            if (!part[a] || !visible(part[a])) continue;
            GetWindowRect(part[a], &r);
            if (a != 2) {
                HDC dc = GetDC(part[a]);
                HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageA(part[a], WM_GETFONT, 0, 0));
                const char *text = a != 4 ? text_of(part[a]) : i < 2 ? "1000%" : "Default";
                if (text_width(dc, text) > r.right - r.left) ok = 0;
                SelectObject(dc, old);
                ReleaseDC(part[a], dc);
            } else if (r.right - r.left < 40)
                ok = 0;
            for (b = a + 1; b < 6; ++b)
                if (part[b] && visible(part[b])) {
                    GetWindowRect(part[b], &o);
                    if (IntersectRect(&both, &r, &o)) ok = 0;
                }
        }
    }
    return ok;
}

static int says(unsigned field, const char *text)
{
    return !strcmp(text_of(number_of[field]), text);
}

/* The number settings' sliders, with the trackbar and with the scroll bar. */
static void test_sliders(int bar)
{
    struct padpage_setup s;
    HINSTANCE module = GetModuleHandleA(NULL);
    char name[32];
    unsigned i;
    int rising = 1;

    for (i = 1; i <= 180; ++i)
        if (padmodel_at(PADSET_SPEED, i) <= padmodel_at(PADSET_SPEED, i - 1) ||
            padmodel_position(PADSET_SPEED, padmodel_at(PADSET_SPEED, i)) != (int)i) rising = 0;
    check(padmodel_steps(PADSET_SPEED) == 180 && padmodel_at(PADSET_SPEED, 0) == 10 &&
          padmodel_at(PADSET_SPEED, 90) == 100 && padmodel_at(PADSET_SPEED, 180) == 1000 && rising,
          "a pad speed has 100 in the middle");
    check(padmodel_at(PADSET_SPEED, 91) == 110, "a pad speed above 100 moves in steps of 10");
    check(padmodel_steps(PADSET_STICKSPEED) == 255 && padmodel_at(PADSET_STICKSPEED, 97) == 97,
          "a stick value is its position");

    reg_clear();
    put_number(PS2, "TouchpadSpeed", 173);
    put_number(PS2, "StickSpeed", 200);
    no_trackbar = !bar;
    s = setup_page(nt_system(5, 1), PADSET_PS2, 1, 1);
    padpage_open(module, NULL, &s);
    GetClassNameA(control_of[PADSET_SPEED], name, sizeof(name));
    check(!lstrcmpiA(name, bar ? "msctls_trackbar32" : "ScrollBar"), "the slider's class");
    check(says(PADSET_SPEED, "173%") && thumb_at[PADSET_SPEED] == 97, "a value off the steps shows exactly");
    check((SendMessageA(control_of[PADSET_SPEED], WM_GETDLGCODE, VK_RIGHT, 0) & DLGC_WANTARROWS) &&
          (SendMessageA(control_of[PADSET_STICKSPEED], WM_GETDLGCODE, VK_RIGHT, 0) & DLGC_WANTARROWS),
          "the sliders ask for the arrow keys");
    check(rows_fit(), "the slider rows fit");
    close_page();
    no_stock_font = 1;
    padpage_open(module, NULL, &s);
    check(own_font != NULL && rows_fit(), "the slider rows fit where there is no GUI font");
    close_page();
    no_stock_font = 0;
    padpage_open(module, NULL, &s);
    tick(PADSET_TAP, 0);
    press(ID_APPLY);
    check(stored(PS2, "TouchpadSpeed") == 173 && writes == 1, "and is left as it was");
    key(PADSET_SPEED, VK_RIGHT);
    check(says(PADSET_SPEED, "180%"), "right arrow: the next step");
    key(PADSET_SPEED, VK_LEFT);
    key(PADSET_SPEED, VK_LEFT);
    check(says(PADSET_SPEED, "160%"), "left arrow");
    key(PADSET_SPEED, VK_HOME);
    check(says(PADSET_SPEED, "10%"), "Home");
    key(PADSET_SPEED, VK_END);
    check(says(PADSET_SPEED, "1000%"), "End");
    key(PADSET_SPEED, VK_PRIOR);
    check(says(PADSET_SPEED, "850%"), "Page Up");
    key(PADSET_SPEED, VK_NEXT);
    check(says(PADSET_SPEED, "1000%"), "Page Down");
    check(says(PADSET_STICKSPEED, "200"), "a stored stick value");
    press(ID_UNSET + PADSET_STICKSPEED);
    check(says(PADSET_STICKSPEED, "Default") && thumb_at[PADSET_STICKSPEED] == 97,
          "the Reset button unsets, the thumb at the power-on value");
    check(!strcmp(text_of(unset_of[PADSET_STICKSPEED]), "Reset") &&
          !strcmp(text_of(unset_of[PADSET_SENSITIVITY]), "Reset"), "the buttons say Reset");
    key(PADSET_SENSITIVITY, VK_RIGHT);
    check(says(PADSET_SENSITIVITY, "129"), "moving an unset thumb sets a value");
    press(ID_APPLY);
    check(stored(PS2, "TouchpadSpeed") == 1000 && stored(PS2, "StickSensitivity") == 129 &&
          stored(PS2, "StickSpeed") == PADSET_UNSET, "the moved sliders are written");
    check(GetNextDlgTabItem(padpage_window, control_of[PADSET_SENSITIVITY], FALSE) ==
              unset_of[PADSET_SENSITIVITY] &&
          GetNextDlgTabItem(padpage_window, unset_of[PADSET_SENSITIVITY], FALSE) == control_of[PADSET_STICKSPEED],
          "tab order: slider, its Reset button, the next slider");
    close_page();
    denied = 1;
    s = setup_page(nt_system(6, 1), PADSET_PS2, 1, 1);
    padpage_open(module, NULL, &s);
    check(!enabled(PADSET_SPEED) && !enabled(PADSET_STICKSPEED) && !IsWindowEnabled(unset_of[PADSET_STICKSPEED]) &&
          !IsWindowEnabled(number_of[PADSET_SPEED]) && !IsWindowEnabled(low_of[PADSET_SPEED]),
          "no rights: the sliders are greyed");
    close_page();
    denied = 0;
    no_trackbar = 0;
}

/* NT 3.51 sends Esc and Enter as Cancel and OK with a list still open. */
static void test_list_keys(void)
{
    static const WPARAM commands[] = { IDCANCEL, IDOK };
    struct padpage_setup s;
    unsigned i;

    reg_clear();
    s = setup_page(nt_system(5, 0), PADSET_PS2, 1, 1);
    for (i = 0; i < 2; ++i) {
        padpage_open(GetModuleHandleA(NULL), NULL, &s);
        SetFocus(control_of[PADSET_EDGE]);
        SendMessageA(control_of[PADSET_EDGE], CB_SHOWDROPDOWN, TRUE, 0);
        SendMessageA(padpage_window, WM_COMMAND, commands[i], 0);
        check(padpage_window && !SendMessageA(control_of[PADSET_EDGE], CB_GETDROPPEDSTATE, 0, 0),
              i ? "Enter closes an open list alone" : "Esc closes an open list alone");
        if (!padpage_window) continue;
        SendMessageA(padpage_window, WM_COMMAND, commands[i], 0);
        check(!padpage_window, "with the list closed the key closes the page");
        close_page();
    }
}

static void test_page(void)
{
    struct padpage_setup s;
    HINSTANCE module = GetModuleHandleA(NULL);

    reg_clear();
    put_number(PS2, "TouchpadTap", 0);
    put_number(PS2, "TouchpadSpeed", 150);
    s = setup_page(nt_system(5, 0), PADSET_PS2, 1, 1);
    check(padpage_open(module, NULL, &s) != NULL, "the page opens");
    {
        /* Labels and boxes take the window's own colour, edit fields do not. */
        HDC dc = GetDC(padpage_window);
        LRESULT face = SendMessageA(padpage_window, WM_CTLCOLORSTATIC, (WPARAM)dc, (LPARAM)effect_note);
        check(GetBkColor(dc) == GetSysColor(COLOR_BTNFACE), "a label is painted on the window's colour");
        SetBkColor(dc, RGB(1, 2, 3));
        SendMessageA(padpage_window, WM_CTLCOLORBTN, (WPARAM)dc,
                     (LPARAM)control_of[PADSET_TAP]);
        check(GetBkColor(dc) == GetSysColor(COLOR_BTNFACE), "a check box too");
        check(SendMessageA(padpage_window, WM_CTLCOLORSTATIC, (WPARAM)dc,
                           (LPARAM)control_of[PADSET_SPEED]) == face,
              "a trackbar's ground is painted like a label");
        ReleaseDC(padpage_window, dc);
    }
    check(!ticked(PADSET_TAP) && ticked(PADSET_TAPDRAG), "boxes show the stored values");
    check(!strcmp(text_of(number_of[PADSET_SPEED]), "150%") &&
          !strcmp(text_of(number_of[PADSET_SENSITIVITY]), "Default"), "values show; an unset one says Default");
    check(visible(control_of[PADSET_PINCH]) && !enabled(PADSET_PINCH), "2000 PS/2: pinch greyed");
    {
        RECT r, last, note;
        GetWindowRect(padpage_window, &r);
        check(r.bottom - r.top <= 440 && r.right - r.left <= 640, "the page fits 640 by 480");
        /* NT 3.1: the middle of the screen. */
        SendMessageA(padpage_window, WM_CLOSE, 0, 0);
        test_no_work_area = 1;
        padpage_open(module, NULL, &s);
        test_no_work_area = 0;
        GetWindowRect(padpage_window, &r);
        check(r.left == (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2 &&
              r.top == (GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) / 2,
              "the page is in the middle of a screen with no work area");
        GetWindowRect(control_of[PADSET_ACCEL], &last);
        GetWindowRect(effect_note, &note);
        check(last.bottom <= note.top, "the last line ends above the note");
    }
    check(!strcmp(text_of(control_of[PADSET_TWORIGHT]), "Tw&o-finger tap: right-click") &&
          !strcmp(text_of(control_of[PADSET_CORNERRIGHT]), "Press &bottom right corner: right-click") &&
          visible(control_of[PADSET_TWORIGHT]) && visible(control_of[PADSET_CORNERRIGHT]) &&
          ticked(PADSET_TWORIGHT) && ticked(PADSET_CORNERRIGHT), "the two right-click boxes, ticked");
    {
        unsigned a, b, over = 0;
        RECT x, y, both;
        for (a = 0; a < PADSET_FIELDS; ++a)
            for (b = a + 1; b < PADSET_FIELDS; ++b) {
                if (!visible(control_of[a]) || !visible(control_of[b]) || a == PADSET_SCROLL || b == PADSET_SCROLL ||
                    a == PADSET_EDGE || b == PADSET_EDGE) continue;
                GetWindowRect(control_of[a], &x);
                GetWindowRect(control_of[b], &y);
                if (IntersectRect(&both, &x, &y)) ++over;
            }
        check(!over, "no two settings overlap");
    }
    EnumChildWindows(padpage_window, letter, 0);
    check(!clashes, "every Alt letter is used once");
    check(!strcmp(text_of(effect_note), "Changes take effect after you restart Windows."),
          "the effect of a kernel driver's setting");
    press(ID_APPLY);
    check(!writes && !boxes, "Apply without a change writes nothing");
    tick(PADSET_TAP, 1);
    SendMessageA(control_of[PADSET_SCROLL], CB_SETCURSEL, 1, 0);
    press(ID_APPLY);
    check(writes == 2 && stored(PS2, "TouchpadTap") == 1 && stored(PS2, "TouchpadScroll") == 1,
          "Apply writes the changed values");
    writes = 0;
    press(ID_DEFAULTS);
    check(!writes && !strcmp(text_of(number_of[PADSET_SPEED]), "100%") &&
          !strcmp(text_of(number_of[PADSET_SENSITIVITY]), "128"),
          "Restore defaults fills the page and writes nothing yet");
    press(IDCANCEL);
    check(!padpage_window && !writes && stored(PS2, "TouchpadSpeed") == 150, "Cancel writes nothing");

    /* /trackpoint: the focus starts on the first stick setting. */
    s.stick = 1;
    padpage_open(module, NULL, &s);
    check(GetFocus() == control_of[PADSET_MIDDLE], "the focus is on the first stick setting");
    close_page();
    s.stick = 0;
    padpage_open(module, NULL, &s);
    check(GetFocus() == pick, "otherwise on the device list");
    close_page();

    /* The keyboard, as the window's message loop passes it on. */
    padpage_open(module, NULL, &s);
    {
        MSG m;
        memset(&m, 0, sizeof(m));
        m.hwnd = control_of[PADSET_TAP];
        m.message = WM_SYSCHAR;
        m.wParam = 'd';
        m.lParam = 1L << 29;
        check(IsDialogMessageA(padpage_window, &m) && !ticked(PADSET_TAPDRAG),
              "Alt+D clicks Tap and drag");
        m.message = WM_KEYDOWN;
        m.wParam = VK_ESCAPE;
        m.lParam = 1;
        IsDialogMessageA(padpage_window, &m);
        check(!padpage_window, "Esc closes the page");
    }

    padpage_open(module, NULL, &s);
    set_fails = 1;
    tick(PADSET_SWIPE, 0);
    boxes = 0;
    press(IDOK);
    check(padpage_window && boxes == 1 && !strcmp(last_box, "The settings could not be saved."),
          "a failed save is said and the page stays");
    set_fails = 0;
    close_page();
    padpage_open(module, NULL, &s);
    tick(PADSET_SWIPE, 0);
    tick(PADSET_TWORIGHT, 0);
    tick(PADSET_CORNERRIGHT, 0);
    press(IDOK);
    check(!padpage_window && stored(PS2, "TouchpadSwipe") == 0, "OK writes and closes");
    check(stored(PS2, "TouchpadTwoFingerRight") == 0 && stored(PS2, "TouchpadCornerRight") == 0,
          "the two right-click settings are written");

    /* Without administrator rights. */
    denied = 1;
    s = setup_page(nt_system(6, 1), PADSET_PS2, 1, 0);
    padpage_open(module, NULL, &s);
    check(!enabled(PADSET_TAP) && !enabled(PADSET_SPEED) && !IsWindowEnabled(apply_button) &&
          !IsWindowEnabled(defaults_button), "no rights: the controls are greyed");
    check(!strcmp(text_of(rights_note), "Changing these settings needs administrator rights.") &&
          visible(elevate_button), "no rights on 7: said, with the button");
    writes = 0;
    press(IDOK);
    check(!padpage_window && !writes, "no rights: OK only closes");
    s = setup_page(nt_system(5, 1), PADSET_PS2, 1, 0);
    padpage_open(module, NULL, &s);
    check(!visible(elevate_button), "no elevation button before Vista");
    close_page();
    denied = 0;

    /* RDCHID. */
    reg_clear();
    put_text(MACHINE, "Options", "/NOSTICKSCROLL");
    put_number(MACHINE, "TouchpadEdgeScroll", 0);
    s = setup_page(vxd_system(), PADSET_RDCHID, 1, 1);
    padpage_open(module, NULL, &s);
    check(!visible(control_of[PADSET_DRAGLOCK]) && !visible(control_of[PADSET_PINCH]) &&
          !visible(control_of[PADSET_ACCEL]) && visible(control_of[PADSET_TAP]),
          "what RDCHID does not read is not shown");
    check(SendMessageA(control_of[PADSET_EDGE], CB_GETCOUNT, 0, 0) == 2, "no edge scroll On");
    SendMessageA(control_of[PADSET_EDGE], CB_SETCURSEL, 1, 0);
    check(!ticked(PADSET_MIDDLE), "the old switch shows as off");
    tick(PADSET_MIDDLE, 1);
    press(ID_APPLY);
    check(stored(MACHINE, "TouchpadEdgeScroll") == 2, "Automatic is stored as 2");
    check(!stored_text(MACHINE, "Options")[0] && stored(MACHINE, "StickMiddleScroll") == 1,
          "middle scrolling on removes the switch");
    close_page();

    /* A stick alone, and the USB pad's note. */
    reg_clear();
    s = setup_page(nt_system(5, 1), PADSET_SMBUS, 0, 1);
    padpage_open(module, NULL, &s);
    check(!visible(control_of[PADSET_TAP]) && !visible(pad_title) &&
          visible(control_of[PADSET_MIDDLE]) && visible(stick_title), "a stick alone: no pad lines");
    close_page();
    s = setup_page(nt_system(5, 1), PADSET_USB, 1, 0);
    padpage_open(module, NULL, &s);
    check(!strncmp(text_of(effect_note), "All USB touch pads", 18) && !visible(stick_title),
          "a USB pad's effect note");
    close_page();

    /* Two devices: a change is offered before the other one is shown. */
    reg_clear();
    s = setup_page(nt_system(5, 1), PADSET_PS2, 1, 0);
    s.count = 2;
    s.device[1] = device(PADSET_I2C, 1, 0, &s.system);
    s.first = 1;
    padpage_open(module, NULL, &s);
    check(current == 1 && SendMessageA(pick, CB_GETCURSEL, 0, 0) == 1,
          "the page opens at the device asked for");
    close_page();
    s.first = 0;
    padpage_open(module, NULL, &s);
    tick(PADSET_TAP, 0);
    SendMessageA(pick, CB_SETCURSEL, 1, 0);
    boxes = 0;
    box_answer = IDYES;
    SendMessageA(padpage_window, WM_COMMAND, MAKEWPARAM(ID_DEVICE, CBN_SELCHANGE), (LPARAM)pick);
    check(boxes == 1 && stored(PS2, "TouchpadTap") == 0 && ticked(PADSET_TAP),
          "Yes applies to the first device and shows the second");
    tick(PADSET_TAP, 0);
    SendMessageA(pick, CB_SETCURSEL, 0, 0);
    box_answer = IDNO;
    SendMessageA(padpage_window, WM_COMMAND, MAKEWPARAM(ID_DEVICE, CBN_SELCHANGE), (LPARAM)pick);
    check(stored(I2C, "TouchpadTap") == 0xfeedfaceUL && !ticked(PADSET_TAP), "No drops the change");
    close_page();
}

/* The page opens again after each way of closing it. */
static void test_reopen(void)
{
    static const UINT message[] = { WM_COMMAND, WM_COMMAND, WM_CLOSE };
    static const WPARAM command[] = { IDCANCEL, IDOK, 0 };
    struct padpage_setup s;
    HINSTANCE module = GetModuleHandleA(NULL);
    MSG m;
    unsigned i;
    int opened = 1, closed = 1;

    reg_clear();
    s = setup_page(nt_system(5, 1), PADSET_PS2, 1, 1);
    for (i = 0; i < 4; ++i) {
        if (!padpage_open(module, NULL, &s)) {
            opened = 0;
            break;
        }
        if (i == 3) {
            /* Esc, through the dialog keys of the message loop */
            SetFocus(pick);
            memset(&m, 0, sizeof(m));
            m.hwnd = pick;
            m.message = WM_KEYDOWN;
            m.wParam = VK_ESCAPE;
            m.lParam = 1;
            if (!IsDialogMessageA(padpage_window, &m)) DispatchMessageA(&m);
        } else
            SendMessageA(padpage_window, message[i], command[i], 0);
        if (padpage_window) closed = 0;
    }
    check(closed, "Cancel, OK, the close box and Esc close the page");
    check(opened, "the page opens again after it is closed");
    close_page();
}

/* --------------------------------------------------------------- picture */

static int save_picture(const char *path)
{
    typedef BOOL (WINAPI *print_fn)(HWND, HDC, UINT);
    print_fn print = (print_fn)GetProcAddress(GetModuleHandleA("user32.dll"), "PrintWindow");
    RECT r;
    HDC screen, memory;
    HBITMAP bitmap;
    BITMAPINFO info;
    BITMAPFILEHEADER head;
    static BYTE pixels[1024 * 768 * 4];
    MSG m;
    DWORD got, bytes;
    HANDLE file;
    int width, height, i;

    for (i = 0; i < 50; ++i) {
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
        Sleep(10);
    }
    GetWindowRect(padpage_window, &r);
    width = r.right - r.left;
    height = r.bottom - r.top;
    if (!print || width > 1024 || height > 768) return 0;
    screen = GetDC(NULL);
    memory = CreateCompatibleDC(screen);
    bitmap = CreateCompatibleBitmap(screen, width, height);
    SelectObject(memory, bitmap);
    print(padpage_window, memory, 0);
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    bytes = (DWORD)width * height * 4;
    GetDIBits(memory, bitmap, 0, height, pixels, &info, DIB_RGB_COLORS);
    memset(&head, 0, sizeof(head));
    head.bfType = 0x4d42;
    head.bfOffBits = sizeof(head) + sizeof(info.bmiHeader);
    head.bfSize = head.bfOffBits + bytes;
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    WriteFile(file, &head, sizeof(head), &got, NULL);
    WriteFile(file, &info.bmiHeader, sizeof(info.bmiHeader), &got, NULL);
    WriteFile(file, pixels, bytes, &got, NULL);
    CloseHandle(file);
    return 1;
}

static int picture(const char *what, const char *path)
{
    struct padpage_setup s;

    reg_clear();
    if (!strcmp(what, "vxd"))
        s = setup_page(vxd_system(), PADSET_RDCHID, 1, 1);
    else if (!strcmp(what, "denied")) {
        denied = 1;
        key_add(I2C);
        s = setup_page(nt_system(6, 1), PADSET_I2C, 1, 0);
    } else
        s = setup_page(nt_system(5, 1), PADSET_PS2, 1, 1);
    return padpage_open(GetModuleHandleA(NULL), NULL, &s) && save_picture(path) ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "show")) return picture(argv[2], argv[3]);
    test_places();
    test_fields();
    test_load();
    test_save();
    test_find();
    test_reopen();
    test_page();
    test_list_keys();
    test_sliders(1);
    test_sliders(0);
    /* GetVersion: NT 3.5, NT 3.51, Windows 95, NT 4.0. */
    check(!trackbar_usable(0x04213203UL) && trackbar_usable(0x04213303UL) &&
          trackbar_usable(0xC3B60004UL) && trackbar_usable(0x05650004UL),
          "NT 3.5 gets the scroll bar, later systems the trackbar");
    test_show_row();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
