/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: test/fakeinf.c infsetup.c portinf_select.c portinf_trust.c portinf_api.c portinf_logic.c setuplog.c setupview.c */
/* s5-tests: setup_install_remove setup_repeat setup_maker setup_maker_gone setup_maker_later setup_maker_filter setup_maker_filters setup_maker_cut setup_missing setup_inf_held setup_unattended setup_holds setup_loaded_image setup_blank setup_upgrade setup_declined setup_refused setup_tried setup_owed setup_rolled_back setup_stripped setup_i2c_moment setup_devices setup_compiled setup_trust setup_newer setup_given_back setup_kept setup_test_mode setup_copy_fails setup_empty setup_token_away setup_cut_upgrade setup_cut_install setup_cut_remove setup_cut_maker setup_cut_left setup_cut_choice setup_cut_recorded setup_left_rolled_back setup_child_refused setup_refusals setup_untried_keys setup_fault setup_smbus setup_smbus_none setup_cut_smbus setup_fault_smbus setup_listed setup_i2c setup_i2c_none setup_i2c_same setup_i2c_two setup_i2c_hubs setup_i2c_ctrls setup_i2c_used setup_i2c_left setup_cut_i2c setup_fault_i2c_1 setup_fault_i2c_2 setup_fault_i2c_3 setup_fault_i2c_4 setup_fault_i2c_5 setup_fault_i2c_6 setup_fault_i2c_7 setup_fault_i2c_8 setup_elan setup_elan_once setup_cut_elan setup_touch setup_cut_touch setup_touchpad setup_cut_touchpad setup_screens setup_cut_screens setup_screens_windows setup_worker_pair setup_programs setup_pages setup_pads setup_untried_touch setup_untried_apple setup_held setup_hidfiles setup_serial setup_serial_window setup_serial_refused setup_cut_serial setup_log */
/* s5-sweeps: setup_cut_install setup_cut_remove setup_cut_maker setup_cut_elan setup_cut_i2c setup_cut_touch setup_cut_touchpad setup_cut_screens setup_cut_smbus */
#include <windows.h>
#include <setupapi.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../infsetup.h"
#include "../../../include/rdchver.h"
#include "../setuplog.h"
#include "../portinf_x86.h"
#include "fakeinf.h"
/* setuplog.c reads the registry of this PC for the start lines. */
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")

/* Host fixture of infsetup.c (record 0011, section 7.6.8): the PS/2 mouse
 * installed and given back over the fake PnP world, a registry and a
 * service manager of its own. A cut ends the process at any call, and the
 * registry then holds everything written, or only what was flushed, for
 * each of the two hives. After it the mouse must be able to start, and a
 * second run must finish or clean up. */

static int errors;
static const char *current;
#define CHECK(e) do { if (!(e)) { ++errors; printf("%s FAIL %d\n", current, __LINE__); } } while (0)
#define RECORD "Software\\RDC\\WinHid\\Setup"
#define SERVICE "SYSTEM\\CurrentControlSet\\Services\\"
#define PENDING "SYSTEM\\CurrentControlSet\\Control\\Session Manager"
#define MOUSE "{4D36E96F-E325-11CE-BFC1-08002BE10318}"

/* --- registry ---------------------------------------------------------- */

struct value {
    char path[128], name[32];           /* an empty name is the key itself */
    DWORD type, size;
    unsigned char data[1200];
};
#define VALUES 256
struct registry {
    struct value value[VALUES];
    unsigned count;
};
static struct registry live, disk;
static struct fakeinf_device device_disk[FAKEINF_DEVICES];
static char keys[512][128];
static unsigned opened;

static int system_hive(const char *path)
{
    return !_strnicmp(path, "SYSTEM\\", 7);
}

static int below(const char *path, const char *key)
{
    size_t n = strlen(key);
    return !_strnicmp(path, key, n) && (!path[n] || path[n] == '\\');
}

static struct value *find(const char *path, const char *name)
{
    unsigned i;
    for (i = 0; i < live.count; ++i)
        if (!_stricmp(live.value[i].path, path) && !_stricmp(live.value[i].name, name))
            return &live.value[i];
    return NULL;
}

static struct value *add(const char *path, const char *name)
{
    struct value *v = find(path, name);
    if (v)
        return v;
    if (live.count == VALUES) {
        printf("registry full\n");
        exit(3);
    }
    v = &live.value[live.count++];
    memset(v, 0, sizeof(*v));
    strcpy(v->path, path);
    strcpy(v->name, name);
    return v;
}

static int key_there(const char *path)
{
    unsigned i;
    for (i = 0; i < live.count; ++i)
        if (below(live.value[i].path, path))
            return 1;
    return 0;
}

static void drop(struct registry *r, unsigned i)
{
    memmove(&r->value[i], &r->value[i + 1], (r->count - i - 1) * sizeof(r->value[0]));
    --r->count;
}

/* Copy one hive from one state to the other. */
static void copy_hive(struct registry *to, const struct registry *from, int system)
{
    unsigned i;
    for (i = to->count; i--;)
        if (system_hive(to->value[i].path) == system)
            drop(to, i);
    for (i = 0; i < from->count; ++i)
        if (system_hive(from->value[i].path) == system)
            to->value[to->count++] = from->value[i];
}

static LONG key_handle(const char *path, PHKEY key)
{
    if (opened == sizeof(keys) / sizeof(keys[0]))
        return ERROR_NOT_ENOUGH_MEMORY;
    strcpy(keys[opened], path);
    *key = (HKEY)(DWORD)(0x5000 + opened++);
    return ERROR_SUCCESS;
}

static const char *key_path(HKEY key)
{
    DWORD k = (DWORD)key;
    return k >= 0x5000 && k < 0x5000 + opened ? keys[k - 0x5000] : NULL;
}

typedef LONG (WINAPI *P_Open)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
typedef LONG (WINAPI *P_Query)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG (WINAPI *P_Close)(HKEY);
static P_Open inner_open;
static P_Query inner_query;
static P_Close inner_close;

static LONG WINAPI r_open(HKEY root, LPCSTR path, DWORD options, REGSAM access, PHKEY key)
{
    if (root != HKEY_LOCAL_MACHINE || strstr(path, "Driver Signing"))
        return inner_open(root, path, options, access, key);
    if (fakeinf_take("RegOpenKeyExA"))
        return ERROR_ACCESS_DENIED;
    return key_there(path) ? key_handle(path, key) : ERROR_FILE_NOT_FOUND;
}

static LONG WINAPI r_query(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data,
                           LPDWORD size)
{
    const char *path = key_path(key);
    const struct value *v;
    if (!path)
        return inner_query(key, name, reserved, type, data, size);
    if (fakeinf_take("RegQueryValueExA"))
        return ERROR_ACCESS_DENIED;
    v = find(path, name);
    if (!v)
        return ERROR_FILE_NOT_FOUND;
    *type = v->type;
    if (*size < v->size) {
        *size = v->size;
        return ERROR_MORE_DATA;
    }
    memcpy(data, v->data, v->size);
    *size = v->size;
    return ERROR_SUCCESS;
}

static LONG WINAPI r_close(HKEY key)
{
    return key_path(key) ? ERROR_SUCCESS : inner_close(key);
}

static int no_mark;                     /* the restart mark cannot be written */

static LONG WINAPI r_create(HKEY root, LPCSTR path, DWORD reserved, LPSTR klass, DWORD options,
                            REGSAM access, LPSECURITY_ATTRIBUTES security, PHKEY key, LPDWORD made)
{
    if (fakeinf_take("RegCreateKeyExA") ||
        (no_mark && !_stricmp(path, "SYSTEM\\CurrentControlSet\\Control\\RDCWinHidRestart")))
        return ERROR_ACCESS_DENIED;
    add(path, "");
    return key_handle(path, key);
}

static LONG WINAPI r_set(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE *data,
                         DWORD size)
{
    struct value *v;
    if (fakeinf_take("RegSetValueExA"))
        return ERROR_ACCESS_DENIED;
    v = add(key_path(key), name);
    v->type = type;
    v->size = size;
    memcpy(v->data, data, size);
    return ERROR_SUCCESS;
}

static LONG WINAPI r_enum_key(HKEY key, DWORD index, LPSTR name, DWORD size)
{
    const char *path = key_path(key);
    char last[8][128];
    size_t n;
    unsigned i, k, seen = 0;
    if (fakeinf_take("RegEnumKeyA"))
        return ERROR_ACCESS_DENIED;
    if (!path)                          /* a key of a device */
        return ERROR_NO_MORE_ITEMS;
    n = strlen(path);
    for (i = 0; i < live.count && seen < 8; ++i)
        if (below(live.value[i].path, path) && live.value[i].path[n]) {
            strcpy(last[seen], live.value[i].path + n + 1);
            for (k = 0; last[seen][k] && last[seen][k] != '\\'; ++k)
                ;
            last[seen][k] = 0;
            for (k = 0; k < seen && strcmp(last[k], last[seen]); ++k)
                ;
            if (k == seen && seen++ == index) {
                strcpy(name, last[index]);
                return ERROR_SUCCESS;
            }
        }
    return ERROR_NO_MORE_ITEMS;
}

static LONG WINAPI r_enum_value(HKEY key, DWORD index, LPSTR name, LPDWORD chars, LPDWORD reserved,
                                LPDWORD type, LPBYTE data, LPDWORD size)
{
    unsigned i;
    if (fakeinf_take("RegEnumValueA"))
        return ERROR_ACCESS_DENIED;
    if (!key_path(key)) {               /* a key of a device */
        DWORD k = (DWORD)key;
        /* The driver key: what Windows wrote, then what somebody added. The
         * hardware key: one value. */
        const char *is = k >= 0x1800 ? (index ? NULL : "Kept") :
                         index == 0 ? "InfPath" : index == 1 ? "ProviderName" :
                         index == 2 && fakeinf.device[k - 0x1000].driver_values ? "Kept" : NULL;
        if (!is)
            return ERROR_NO_MORE_ITEMS;
        strcpy(name, is);
        *chars = (DWORD)strlen(is);
        *type = REG_DWORD;
        return ERROR_SUCCESS;
    }
    for (i = 0; i < live.count; ++i)
        if (live.value[i].name[0] && !_stricmp(live.value[i].path, key_path(key)) && !index--) {
            strcpy(name, live.value[i].name);
            *chars = (DWORD)strlen(name);
            *type = live.value[i].type;
            if (size)                   /* as Windows: the data may be left out */
                *size = live.value[i].size;
            if (data)
                memcpy(data, live.value[i].data, live.value[i].size);
            return ERROR_SUCCESS;
        }
    return ERROR_NO_MORE_ITEMS;
}

static LONG WINAPI r_delete(HKEY root, LPCSTR path)
{
    unsigned i;
    if (fakeinf_take("RegDeleteKeyA"))
        return ERROR_ACCESS_DENIED;
    if (!key_there(path))
        return ERROR_FILE_NOT_FOUND;
    for (i = live.count; i--;)
        if (!_stricmp(live.value[i].path, path))
            drop(&live, i);
        else if (below(live.value[i].path, path))
            return ERROR_ACCESS_DENIED;
    return ERROR_SUCCESS;
}

static LONG WINAPI r_delete_value(HKEY key, LPCSTR name)
{
    unsigned i;
    if (fakeinf_take("RegDeleteValueA"))
        return ERROR_ACCESS_DENIED;
    for (i = 0; i < live.count; ++i)
        if (!_stricmp(live.value[i].path, key_path(key)) && !_stricmp(live.value[i].name, name)) {
            drop(&live, i);
            return ERROR_SUCCESS;
        }
    return ERROR_FILE_NOT_FOUND;
}

static LONG WINAPI r_flush(HKEY key)
{
    int system = system_hive(key_path(key));
    if (fakeinf_take("RegFlushKey"))
        return ERROR_ACCESS_DENIED;
    copy_hive(&disk, &live, system);
    if (system)
        memcpy(device_disk, fakeinf.device, sizeof(device_disk));
    return ERROR_SUCCESS;
}

/* --- services and the kernel32 move ------------------------------------- */

/* The drivers of these tests; a service handle is 2 and its index. */
enum { PS2, SMB, I2C, HIDI, TOUCH, TPAD, PAD, DRIVERS };
static const char *const driver[DRIVERS] = { "RDCPS2", "RDCSMB", "plati2c", "RDCHIDI", "RDCTOUCH", "RDCUTPAD",
                                             "RDCUPAD" };
static int loaded;                      /* its image cannot be replaced */
static char image[DRIVERS][MAX_PATH];
static struct { char from[MAX_PATH], to[MAX_PATH]; int over; } waiting[32];
static unsigned waits;
static HANDLE mapped[DRIVERS];          /* the images of the running drivers */

static int marked(int which)
{
    char path[128];
    sprintf(path, SERVICE "%s", which < DRIVERS ? driver[which] : "-");
    return find(path, "DeleteFlag") != NULL;
}

static int driver_of(const char *name)
{
    int i;
    for (i = 0; i < DRIVERS && _stricmp(driver[i], name); ++i)
        ;
    return i;
}

static SC_HANDLE WINAPI s_manager(LPCSTR machine, LPCSTR database, DWORD access)
{
    return fakeinf_take("OpenSCManagerA") ? NULL : (SC_HANDLE)1;
}

static SC_HANDLE WINAPI s_open(SC_HANDLE manager, LPCSTR name, DWORD access)
{
    char path[128];
    if (fakeinf_take("OpenServiceA"))
        return NULL;
    sprintf(path, SERVICE "%s", name);
    if (!find(path, "ImagePath")) {
        SetLastError(ERROR_SERVICE_DOES_NOT_EXIST);
        return NULL;
    }
    return (SC_HANDLE)(2 + driver_of(name));
}

static SC_HANDLE WINAPI s_create(SC_HANDLE manager, LPCSTR name, LPCSTR display, DWORD access,
                                 DWORD type, DWORD start, DWORD error, LPCSTR image, LPCSTR group,
                                 LPDWORD tag, LPCSTR depend, LPCSTR account, LPCSTR password)
{
    char path[128];
    struct value *v;
    if (fakeinf_take("CreateServiceA"))
        return NULL;
    sprintf(path, SERVICE "%s", name);
    if (find(path, "ImagePath")) {
        SetLastError(marked(driver_of(name)) ? ERROR_SERVICE_MARKED_FOR_DELETE : ERROR_SERVICE_EXISTS);
        return NULL;
    }
    CHECK(type == SERVICE_KERNEL_DRIVER && start == SERVICE_DEMAND_START &&
          error == SERVICE_ERROR_NORMAL);
    add(path, "");
    v = add(path, "ImagePath");
    v->type = REG_SZ;
    v->size = (DWORD)strlen(image) + 1;
    memcpy(v->data, image, v->size);
    return (SC_HANDLE)(2 + driver_of(name));
}

static void forget_service(int which)
{
    char path[128];
    unsigned i;
    sprintf(path, SERVICE "%s", driver[which]);
    for (i = live.count; i--;)
        if (below(live.value[i].path, path))
            drop(&live, i);
}

/* The service of a running driver goes when Windows stops. */
static BOOL WINAPI s_delete(SC_HANDLE service)
{
    char path[128];
    if (fakeinf_take("DeleteService"))
        return FALSE;
    if ((int)service - 2 >= DRIVERS)
        exit(3);
    if (marked((int)service - 2)) {
        SetLastError(ERROR_SERVICE_MARKED_FOR_DELETE);
        return FALSE;
    }
    if (mapped[(int)service - 2]) {
        sprintf(path, SERVICE "%s", driver[(int)service - 2]);
        add(path, "DeleteFlag");
    } else
        forget_service((int)service - 2);
    return TRUE;
}

static BOOL WINAPI s_change(SC_HANDLE service, DWORD type, DWORD start, DWORD error, LPCSTR image,
                            LPCSTR group, LPDWORD tag, LPCSTR depend, LPCSTR account,
                            LPCSTR password, LPCSTR display)
{
    if (fakeinf_take("ChangeServiceConfigA"))
        return FALSE;
    CHECK(type == SERVICE_NO_CHANGE && start == SERVICE_NO_CHANGE && error == SERVICE_NO_CHANGE &&
          !image && !group && !depend);
    if (marked((int)service - 2)) {
        SetLastError(ERROR_SERVICE_MARKED_FOR_DELETE);
        return FALSE;
    }
    return TRUE;
}

static BOOL WINAPI s_close(SC_HANDLE handle)
{
    return TRUE;
}

/* The list Windows works through at the next start. */
static void pending_value(void)
{
    static char list[2 * 8 * (MAX_PATH + 5) + 1];
    struct value *v = add(PENDING, "PendingFileRenameOperations");
    unsigned i, n = 0;
    for (i = 0; i < waits; ++i) {
        n += (unsigned)sprintf(list + n, "\\??\\%s", waiting[i].from) + 1;
        if (waiting[i].to[0])
            n += (unsigned)sprintf(list + n, "%s\\??\\%s", waiting[i].over ? "!" : "", waiting[i].to);
        list[n++] = 0;
    }
    list[n++] = 0;
    v->type = REG_MULTI_SZ;
    v->size = n;
    if (n > sizeof(v->data))
        exit(3);
    memcpy(v->data, list, n);
}

static BOOL WINAPI k_move(LPCSTR from, LPCSTR to, DWORD flags)
{
    int i, busy = 0;
    if (fakeinf_take("MoveFileExA"))
        return FALSE;
    if (flags & 4) {
        if (waits == 32) {
            printf("more deletes at restart than the fixture holds\n");
            exit(3);
        }
        strcpy(waiting[waits].from, from);
        waiting[waits].over = (flags & MOVEFILE_REPLACE_EXISTING) != 0;
        strcpy(waiting[waits++].to, to ? to : "");
        pending_value();
        return TRUE;
    }
    for (i = 0; i < DRIVERS; ++i)
        busy |= mapped[i] && !_stricmp(to, image[i]);
    if (loaded || busy) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (GetFileAttributesA(to) != (DWORD)-1)
        DeleteFileA(to);
    return MoveFileA(from, to);
}

static char base[MAX_PATH];

/* The system volume, which the engine writes out: a file stands for it. */
static HANDLE WINAPI k_volume(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                              DWORD disposition, DWORD flags, HANDLE model)
{
    char name[MAX_PATH];
    if (strncmp(path, "\\\\.\\", 4))
        return CreateFileA(path, access, share, sa, disposition, flags, model);
    sprintf(name, "%s\\volume", base);
    return CreateFileA(name, access, share, sa, OPEN_ALWAYS, flags, model);
}

static BOOL WINAPI k_volume_flush(HANDLE volume)
{
    if (fakeinf_take("FlushFileBuffers"))
        return FALSE;
    return TRUE;
}

static void WINAPI k_sleep(DWORD ms) { }

static void *resolve(const char *module, const char *name)
{
    static const struct {
        const char *name;
        void *fn;
    } own[] = {
        { "RegOpenKeyExA", (void *)r_open }, { "RegQueryValueExA", (void *)r_query },
        { "RegCloseKey", (void *)r_close }, { "RegCreateKeyExA", (void *)r_create },
        { "RegSetValueExA", (void *)r_set }, { "RegEnumKeyA", (void *)r_enum_key },
        { "RegEnumValueA", (void *)r_enum_value }, { "RegDeleteKeyA", (void *)r_delete },
        { "RegDeleteValueA", (void *)r_delete_value },
        { "RegFlushKey", (void *)r_flush }, { "OpenSCManagerA", (void *)s_manager },
        { "OpenServiceA", (void *)s_open }, { "CreateServiceA", (void *)s_create },
        { "ChangeServiceConfigA", (void *)s_change }, { "DeleteService", (void *)s_delete }, { "CloseServiceHandle", (void *)s_close },
        { "MoveFileExA", (void *)k_move }, { "Sleep", (void *)k_sleep },
        { "CreateFileA", (void *)k_volume }, { "FlushFileBuffers", (void *)k_volume_flush }
    };
    unsigned i;
    for (i = 0; i < sizeof(own) / sizeof(own[0]); ++i)
        if (!strcmp(own[i].name, name))
            return own[i].fn;
    return NULL;
}

/* A folder the user chose (record 0050) in the place of Windows' own, and
 * whether the registry names it. The installation goes nowhere else. */
static int elsewhere, folder_named;
static struct real_system r;
#define CHOSEN "Chosen dir\\RDC"

int real_folder_prepare(struct real_system *s)
{
    char *slash;
    if (!elsewhere)
        return 1;
    /* As portdir.c: an installation that is there stays where it is. */
    if (!folder_named && find(RECORD, "State"))
        return 0;
    folder_named = 1;
    slash = strrchr(s->install_dir, '\\');
    *slash = 0;
    CreateDirectoryA(s->install_dir, NULL);
    *slash = '\\';
    CreateDirectoryA(s->install_dir, NULL);
    return 1;
}

int real_folder_forget(struct real_system *s)
{
    (void)s;
    folder_named = 0;
    return 1;
}

int real_folder_exposed(const struct real_system *s)
{
    (void)s;
    return 0;
}

const char *real_folder_line(const struct real_system *s)
{
    (void)s;
    return "";
}

/* The status program runs: asked to end, was its file still there? */
static int tray_runs, tray_ended_first;

int real_stop_status(const struct real_system *sys)
{
    char path[MAX_PATH];
    if (tray_runs < 0) {                /* one that cannot be ended */
        tray_runs = 0;
        return -1;
    }
    if (!tray_runs)
        return 0;
    tray_runs = 0;
    sprintf(path, "%s\\RDCHMON.EXE", sys->install_dir);
    tray_ended_first = GetFileAttributesA(path) != (DWORD)-1;
    return 1;
}

/* The Start menu: the names of the items that are there. */
static char menu[8][40];

static int menu_held;

int real_menu_there(const struct real_system *r, const char *name)
{
    unsigned i;
    for (i = 0; i < 8; ++i)
        if (!strcmp(menu[i], name))
            return 1;
    return 0;
}

enum setup_status real_menu_item(struct real_system *r, const char *name, const char *target,
                                 const char *args, int remove)
{
    unsigned i, empty = 8;
    if (fakeinf_take("menu item") || (menu_held && remove))
        return PORT_FAILURE;
    for (i = 0; i < 8; ++i) {
        if (!strcmp(menu[i], name)) {
            if (remove)
                menu[i][0] = 0;
            return remove ? PORT_OK : PORT_NO_CHANGE;
        }
        if (!menu[i][0] && empty == 8)
            empty = i;
    }
    if (!remove)
        strcpy(menu[empty], name);
    return PORT_OK;
}

int real_setup_access(const struct real_system *r, struct setup_system *s)
{
    return 1;
}

enum setup_status real_lock(void *ctx)
{
    return PORT_OK;
}

/* What the boot.ini reader says: a debugger on COM2, or an unreadable file. */
static int boot_debugger;

int setup_boot_debug_ports(struct setup_system *s, const char *root)
{
    if (boot_debugger < 0)
        return 0;
    if (boot_debugger) {
        strcpy(s->serial_links[0].com, "COM2");
        s->serial_links[0].flags = SERIAL_DEBUGGER;
        s->serial_link_count = 1;
    }
    return 1;
}

/* --- the world ---------------------------------------------------------- */

static const char our_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=Mouse\r\nClassGUID=" MOUSE "\r\n"
    "Provider=%%P%%\r\nDriverVer=01/01/2001,%s\r\nCatalogFile = rdcps2.cat\r\n"
    "[Manufacturer]\r\n%%P%%=RDC,NTamd64\r\n[RDC]\r\n%%D%%=RDCPS2.Mouse,*PNP0F13\r\n"
    "[RDC.NTamd64]\r\n%%D%%=RDCPS2.Mouse,*PNP0F13\r\n"
    "[RDCPS2.Mouse.NT]\r\nInclude=msmouse.inf\r\nNeeds=PS2_Inst\r\nCopyFiles=C\r\n"
    "[C]\r\nrdcps2.sys\r\n"
    "[RDCPS2.Mouse.NT.Services]\r\nAddService=i8042prt,0x00000002,S\r\n"
    "[RDCPS2.Mouse.NT.HW]\r\nAddReg=F\r\n"
    "[RDCPS2.Mouse.NTamd64]\r\nInclude=msmouse.inf\r\nNeeds=PS2_Inst\r\nCopyFiles=C\r\n"
    "[RDCPS2.Mouse.NTamd64.Services]\r\nAddService=i8042prt,0x00000002,S\r\n"
    "[RDCPS2.Mouse.NTamd64.HW]\r\nAddReg=F\r\n"
    "[F]\r\nHKR,,UpperFilters,0x00010008,\"RDCPS2\"\r\n"
    "[S]\r\nServiceType=1\r\n[Strings]\r\nP=\"Retro Driver Consortium\"\r\nD=\"Pad\"\r\n";
static const char other_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=Mouse\r\nClassGUID=" MOUSE "\r\n"
    "Provider=%s\r\nDriverVer=01/01/2001,5.1.2600.0\r\n"
    "[Manufacturer]\r\n%s=M,NTamd64\r\n[M]\r\nMouse=PS2_Inst,*PNP0F13\r\n"
    "[M.NTamd64]\r\nMouse=PS2_Inst,*PNP0F13\r\n"
    "[PS2_Inst]\r\nX=1\r\n[PS2_Inst.Services]\r\nAddService=i8042prt,0x00000002,S\r\n"
    "[PS2_Inst.HW]\r\nAddReg=F\r\n[F]\r\n%s\r\n[S]\r\nServiceType=1\r\n";

/* The SMBus function, its child, and an INF of Windows that names the
 * function without a driver. */
#define SYSTEM "{4D36E97D-E325-11CE-BFC1-08002BE10318}"
#define SMBUS_ID "PCI\\VEN_8086&DEV_2930"
#define I2C_ID "PCI\\VEN_8086&DEV_9D60"
#define PAD_ID "USB\\VID_045E&PID_028E"
static const char smbus_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=%s\r\nClassGUID=%s\r\n"
    "Provider=%%P%%\r\nDriverVer=01/01/2001,1.0.0.0\r\nCatalogFile = %s.cat\r\n"
    "[Manufacturer]\r\n%%P%%=RDC,NTamd64\r\n[RDC]\r\n%%D%%=%s,%s\r\n"
    "[%s.NT]\r\nCopyFiles=C\r\n[C]\r\n%s\r\n"
    "[%s.NT.Services]\r\nAddService=%s,0x00000002,S\r\n"
    "[S]\r\nServiceType=1\r\n[Strings]\r\nP=\"Retro Driver Consortium\"\r\nD=\"Pad\"\r\n";
static const char smbus_x64[] =
    "[RDC.NTamd64]\r\n%%D%%=%s,%s\r\n[%s.NTamd64]\r\nCopyFiles=C\r\n"
    "[%s.NTamd64.Services]\r\nAddService=%s,0x00000002,S\r\n";
static const char machine_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=System\r\nClassGUID=" SYSTEM "\r\n"
    "Provider=Microsoft\r\nDriverVer=01/01/2001,7.0.0.0\r\n"
    "[Manufacturer]\r\nChipset=M,NTamd64\r\n[M]\r\nSMBus=NO_DRV," SMBUS_ID "\r\n"
    "[M.NTamd64]\r\nSMBus=NO_DRV," SMBUS_ID "\r\n"
    "[NO_DRV]\r\nX=1\r\n[NO_DRV.Services]\r\nAddService=,0x00000002\r\n";

/* Two USB touch screens on Windows' own HID driver, and the touch INF with
 * a Windows 7 section of its own. */
#define HIDCLASS "{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}"
#define TOUCH_ID "USB\\VID_04F3&PID_2D4A"
static const char input_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=HIDClass\r\nClassGUID=" HIDCLASS "\r\n"
    "Provider=Microsoft\r\nDriverVer=07/01/2001,5.1.2600.0\r\n"
    "[Manufacturer]\r\nMicrosoft=M,NTamd64\r\n[M]\r\nHID=HID_Inst,USB\\Class_03\r\n"
    "[M.NTamd64]\r\nHID=HID_Inst,USB\\Class_03\r\n"
    "[HID_Inst]\r\nX=1\r\n[HID_Inst.Services]\r\nAddService=HidUsb,0x00000002,S\r\n[S]\r\nServiceType=1\r\n";
static const char touch_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=HIDClass\r\nClassGUID=" HIDCLASS "\r\n"
    "Provider=%P%\r\nDriverVer=01/01/2001,1.0.0.0\r\nCatalogFile = rdctouch.cat\r\n"
    "[Manufacturer]\r\n%P%=RDC, NTx86, NTamd64, NTx86.6.1.1, NTamd64.6.1.1, NTx86.6.2, NTamd64.6.2\r\n"
    "[RDC]\r\n%D%=RDC_Install," TOUCH_ID "\r\n%D%=RDC_Install,USB\\RDCTOUCH_PICK\r\n[RDC.NTx86]\r\n%D%=RDC_Install," TOUCH_ID "\r\n%D%=RDC_Install,USB\\RDCTOUCH_PICK\r\n"
    "[RDC.NTamd64]\r\n%D%=RDC_Install," TOUCH_ID "\r\n%D%=RDC_Install,USB\\RDCTOUCH_PICK\r\n[RDC.NTx86.6.1.1]\r\n%D%=RDC7_Install," TOUCH_ID "\r\n%D%=RDC7_Install,USB\\RDCTOUCH_PICK\r\n"
    "[RDC.NTamd64.6.1.1]\r\n%D%=RDC7_Install," TOUCH_ID "\r\n%D%=RDC7_Install,USB\\RDCTOUCH_PICK\r\n"
    "[RDC.NTx86.6.2]\r\n[RDC.NTamd64.6.2]\r\n"
    "[RDC_Install.NT]\r\nInclude=input.inf\r\nNeeds=HID_Inst.NT\r\nCopyFiles=C\r\n"
    "[RDC7_Install.NT]\r\nInclude=input.inf\r\nNeeds=HID_Inst.NT\r\nCopyFiles=C\r\n"
    "[C]\r\nrdctouch.sys\r\n"
    "[RDC_Install.NT.Services]\r\nAddService=RDCTOUCH,0x00000002,S\r\n"
    "[RDC7_Install.NT.Services]\r\nAddService=RDCTOUCH,0x00000002,S\r\n"
    "[S]\r\nServiceType=1\r\n[Strings]\r\nP=\"Retro Driver Consortium\"\r\nD=\"Touch\"\r\n";

/* A vendor panel of the untried ids, which Windows has no driver for. */
#define UTRY_ID "USB\\VID_0637&PID_0001"
static int untried_there;
static unsigned utry;

/* The trackpad interface of an Apple notebook, a mouse under Windows' own
 * driver, and the untried INF that names it. */
#define APPLE_ID "USB\\VID_05AC&PID_0262&MI_01"
static int apple_there;
static unsigned apple;
static const char apple_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=HIDClass\r\nClassGUID=" HIDCLASS "\r\n"
    "Provider=%P%\r\nDriverVer=01/01/2001,1.0.0.0\r\nCatalogFile = rdcutapl.cat\r\n"
    "[Manufacturer]\r\n%P%=RDC, NTx86, NTamd64\r\n"
    "[RDC]\r\n%D%=RDCUTPAD," APPLE_ID "\r\n[RDC.NTx86]\r\n%D%=RDCUTPAD," APPLE_ID "\r\n"
    "[RDC.NTamd64]\r\n%D%=RDCUTPAD," APPLE_ID "\r\n"
    "[RDCUTPAD.NT]\r\nInclude=input.inf\r\nNeeds=HID_Inst.NT\r\nCopyFiles=C\r\n[C]\r\nrdcutpad.sys\r\n"
    "[RDCUTPAD.NT.Services]\r\nAddService=rdcutpad,0x00000002,S\r\n"
    "[S]\r\nServiceType=1\r\n[Strings]\r\nP=\"Retro Driver Consortium\"\r\nD=\"Pad\"\r\n";

/* A USB touch pad on Windows' own HID driver, and the touch pad INF, which
 * names no device. */
#define TPAD_ID "USB\\VID_1209&PID_000C"
#define PAD_PART "HID_DEVICE_UP:000D_U:0005|HID_DEVICE"
/* A touch screen or pen that no INF names. */
#define SCREEN_ID "USB\\VID_1209&PID_0005"
#define SCREEN_PART "HID_DEVICE_UP:000D_U:0004|HID_DEVICE"
#define PEN_PART "HID_DEVICE_UP:000D_U:0002|HID_DEVICE"
#define MOUSE_PART "HID_DEVICE_UP:0001_U:0002|HID_DEVICE"
static const char tpad_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=HIDClass\r\nClassGUID=" HIDCLASS "\r\n"
    "Provider=%P%\r\nDriverVer=01/01/2001,1.0.0.0\r\nCatalogFile = rdcutpad.cat\r\n"
    "[Manufacturer]\r\n%P%=RDC, NTx86, NTamd64\r\n"
    "[RDC]\r\n%D%=RDCUTPAD,USB\\RDCUTPAD_PICK\r\n[RDC.NTx86]\r\n%D%=RDCUTPAD,USB\\RDCUTPAD_PICK\r\n"
    "[RDC.NTamd64]\r\n%D%=RDCUTPAD,USB\\RDCUTPAD_PICK\r\n"
    "[RDCUTPAD.NT]\r\nInclude=input.inf\r\nNeeds=HID_Inst.NT\r\nCopyFiles=C\r\n[C]\r\nrdcutpad.sys\r\n"
    "[RDCUTPAD.NT.Services]\r\nAddService=rdcutpad,0x00000002,S\r\n"
    "[S]\r\nServiceType=1\r\n[Strings]\r\nP=\"Retro Driver Consortium\"\r\nD=\"Pad\"\r\n";

/* A PKCS #7 SignedData with one SHA-1 signer and nothing else. */
static const unsigned char signed_data[] = {
    0x30, 0x42, 0x06, 0x09, 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x07,
    0x02, 0xA0, 0x35, 0x30, 0x33, 0x02, 0x01, 0x01, 0x31, 0x0B, 0x30, 0x09,
    0x06, 0x05, 0x2B, 0x0E, 0x03, 0x02, 0x1A, 0x05, 0x00, 0x30, 0x04, 0x06,
    0x02, 0x2A, 0x03, 0x31, 0x1B, 0x30, 0x19, 0x02, 0x01, 0x01, 0x30, 0x05,
    0x30, 0x00, 0x02, 0x01, 0x01, 0x30, 0x09, 0x06, 0x05, 0x2B, 0x0E, 0x03,
    0x02, 0x1A, 0x05, 0x00, 0x30, 0x00, 0x04, 0x00
};

static char base[MAX_PATH], package[MAX_PATH];
static struct real_system r;
static struct setup_args args;
static struct inf_setup_result result;
static char text[65536];
static int answer, asked, warned;       /* warned: the plan names a driver that stops */
static unsigned mouse;
static int x64;                         /* the native worker on an x64 system */

/* The SMBus function of a pad that also answers there. pad 1: its child
 * appears once RDCSMB runs; 2: none does; 3: another driver has it; 4: the
 * mouse has no pad's ID; 5: a driverless INF of Windows names it, as machine.inf of Windows 7. */
static int pad;
static unsigned smbus, child;
static struct fakeinf_device smbus_as_new;

static int gamepad;                     /* a USB game pad without a driver */
static int refused_mouse;               /* the problem with which the PS/2 driver does not start */
static int elan_offered;                /* windows that had the ELAN tick row */
static int blind_mouse;                 /* its status cannot be read while it has our filter */
static int watch_chosen;                /* note what the record says at each bind */
static char chosen_at_bind[64], kept_at_bind[64];
static int note_broken;                 /* the note of the filters read as none */
static int watch_filters;               /* note the filters on record at each bind */
static char noted_at_bind[64];
static unsigned noted_first;            /* the call after which the note was first seen */
static int has_filter(const char *name);
static unsigned padusb;
static int keys_only;                   /* the HID device on I2C is a keyboard alone */

/* A HID device on an I2C controller. i2c 1: a touch screen with keys; 2:
 * the bus driver finds nothing; 3: another installation's bus driver runs
 * there; 4: a controller the bus driver does not know; 5: another
 * installation's bus driver, on another controller only. */
static int i2c;
static unsigned bus, empty_bus;
static int same_inf;                    /* that installation published our very INF */
static int two_buses;                   /* another controller first, with nothing on it */
/* A HID device that shows no keyboard or pointer, as a sensor hub or one that
 * does not answer: 1 ahead of the pad, 2 behind it, 3 on a controller ahead,
 * 4 alone. 5: a second pad and no hub. 6: on a controller ahead, and the
 * pad's controller waits for the restart. 7: as 6, but that controller's
 * driver does not go in. */
static int hubs;
static unsigned hub, second;
/* Two controllers, a pad on the first (1), on the second (2), on both (3) or
 * on neither (4). The bus driver serves those that have it when it starts: a
 * later one shows its devices after the next start. */
static int ctrls;
static unsigned pad_on[2];
static int ctrl_up[2], ctrl_late[2];
static struct fakeinf_device bus_as_new;
static unsigned firmware;
static int touch;                       /* so many USB touch screens; -1: on another maker's driver */
static int tpads;                       /* the screens are touch pads */
static int unlisted;                    /* 1 a touch screen that no INF names, 2 a pen */
static int untried_pens;                /* the screens carry an untried id */
/* An ELAN screen on the bus: its node is there after a start with the bus setting. */
static int elan_screen, elan_made;
static int bus_read = -1;               /* the bus driver's setting as it loaded */
static unsigned elan_node;
#define ELAN_SETTING SERVICE "plati2c\\Parameters"
static char plan[65536];                 /* the text of the last question */
static int take_all;                    /* every run has /USB */
static int clicks, chosen;               /* clicks on the window's box still to come, and calls of it */
static int refused;                     /* our driver does not start on them */
static unsigned screen[2];
/* The HID devices of the screens: two each, and one of a screen of the same
 * kind that another port had. Each remembers which driver of the screen it
 * was made for. */
static unsigned part[5];
static int early;                       /* Windows finds removed parts before the driver changes */

/* The devices drivers make. */
static struct kid {
    unsigned device, parent;
    const char *service;                /* the parent's, when it runs */
    int ran, quiet;                     /* quiet: it never appears */
    struct fakeinf_device as_new;
} kid[12];
static unsigned kids;

static void start_image(int which)
{
    if (!mapped[which])
        mapped[which] = CreateFileA(image[which], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (mapped[which] == INVALID_HANDLE_VALUE)
        mapped[which] = NULL;
}

static unsigned make_kid(const char *id, unsigned parent, const char *hardware, const char *guid,
                         const char *service, int quiet)
{
    struct kid *k = &kid[kids++];
    k->device = (unsigned)fakeinf_device(id, (int)parent, hardware, "", guid, 1);
    k->parent = parent;
    k->service = service;
    k->ran = 0;
    k->quiet = quiet;
    fakeinf.device[k->device].vetoes = 1;
    k->as_new = fakeinf.device[k->device];
    fakeinf.device[k->device].exists = 0;
    return k->device;
}

/* Windows keeps which service a device of a system class had, and gives a
 * device without one that service again at the next start. */
#define CRITICAL "SYSTEM\\CurrentControlSet\\Control\\CriticalDeviceDatabase"
static void keep_critical(unsigned device, const char *name, const char *service)
{
    const struct fakeinf_device *d = &fakeinf.device[device];
    char path[128];
    struct value *v;
    sprintf(path, CRITICAL "\\%s", name);
    if (!device || !d->driver_key || strcmp(d->service, service) || find(path, "Service"))
        return;
    v = add(path, "Service");
    v->type = REG_SZ;
    v->size = (DWORD)strlen(service) + 1;
    strcpy((char *)v->data, service);
}

static void start_critical(unsigned device, const char *name)
{
    struct fakeinf_device *d = &fakeinf.device[device];
    char path[128];
    const struct value *v;
    sprintf(path, CRITICAL "\\%s", name);
    v = find(path, "Service");
    if (device && v && !d->service[0])
        strcpy(d->service, (const char *)v->data);
}

/* Windows makes the parts that are missing for what the screen shows now. */
/* Under our driver a touch pad shows a mouse alone. */
static void name_part(unsigned i)
{
    struct fakeinf_device *d = &fakeinf.device[part[i]];
    if (tpads)
        d->hardware_len = fakeinf_multi(!(i % 2) && !strcmp(fakeinf.device[screen[i / 2]].service, "HidUsb") ?
                                        PAD_PART : MOUSE_PART, d->hardware, sizeof(d->hardware));
}

static void find_parts(unsigned device)
{
    unsigned i;
    struct fakeinf_device *d;
    for (i = 0; i < 4; ++i)
        if (touch > (int)(i / 2) && screen[i / 2] == device && !fakeinf.device[part[i]].exists) {
            d = &fakeinf.device[part[i]];
            d->exists = d->present = d->driver_key = 1;
            strcpy(d->inf_section, fakeinf.device[device].service);
            name_part(i);
        }
}

/* What Windows does after each step: a child comes and goes with its
 * parent's driver, and a started driver's image is in use. A child that
 * was removed stays away until its parent starts again. */
static void tick(unsigned ordinal, const char *what)
{
    unsigned i;
    struct fakeinf_device *d, *p;
    int runs;
    if (watch_chosen && !strcmp(what, "DIF_INSTALLDEVICE")) {
        struct value *v = find(RECORD "\\Devices\\000", "Choosing");
        strcpy(chosen_at_bind, v ? (const char *)v->data : "");
        v = find(RECORD "\\Devices\\000", "Chosen");
        strcpy(kept_at_bind, v ? (const char *)v->data : "");
    }
    if (watch_filters && !strcmp(what, "DIF_INSTALLDEVICE")) {
        struct value *v = find(RECORD "\\Devices\\000", "PresentUpper");
        if (v)
            strcpy(noted_at_bind, (const char *)v->data);
    }
    if (watch_filters) {
        struct value *v = find(RECORD "\\Devices\\000", "PresentInf");
        if (v && !noted_first)
            noted_first = ordinal - 1;
        note_broken |= v && !strcmp((const char *)v->data, "-");
    }
    for (i = 0; ctrls && i < 2; ++i) {
        unsigned c = i ? bus : empty_bus;
        d = &fakeinf.device[c];
        if (!ctrl_up[i] && d->driver_key && !strcmp(d->service, "plati2c")) {
            ctrl_late[i] = ctrl_up[!i];
            ctrl_up[i] = 1;
        }
    }
    d = &fakeinf.device[bus];
    if (elan_screen && i2c && bus_read < 0 && d->driver_key && !strcmp(d->service, "plati2c")) {
        struct value *v = find(ELAN_SETTING, "I2cProtocolNodes");
        bus_read = v && *(DWORD *)v->data;
        if (bus_read && !elan_made) {
            elan_node = make_kid("PLATI2C\\ELAN0001\\1", bus, "PLATI2C\\ELAN0001", SYSTEM, "plati2c", 0);
            /* A touch screen: its pointer is a child of its own. */
            make_kid("RDCHIDI\\MOUSE\\9", elan_node, "RDCHIDI\\Mouse", MOUSE, "RDCHIDI", 0);
            elan_made = 1;
        }
    }
    for (i = 0; i < kids; ++i) {
        d = &fakeinf.device[kid[i].device];
        p = &fakeinf.device[kid[i].parent];
        runs = p->exists && p->present && p->driver_key && !strcmp(p->service, kid[i].service) &&
               !(ctrls && ((kid[i].parent == bus && ctrl_late[1]) ||
                           (kid[i].parent == empty_bus && ctrl_late[0])));
        if (runs && !kid[i].ran) {
            start_image(driver_of(kid[i].service));
            if (!d->exists && !kid[i].quiet)
                *d = kid[i].as_new;
        }
        if (d->exists)
            d->present = runs;
        kid[i].ran = runs;
    }
    if (refused && screen[0] && (!_stricmp(fakeinf.device[screen[0]].service, "RDCUTPAD") ||
                                 !_stricmp(fakeinf.device[screen[0]].service, "RDCTOUCH")))
        fakeinf.device[screen[0]].problem = 10;
    if (refused_mouse && has_filter("RDCPS2"))
        fakeinf.device[mouse].problem = (unsigned)refused_mouse;
    if (blind_mouse)
        fakeinf.device[mouse].status_fails = has_filter("RDCPS2");
    if (refused && gamepad && !_stricmp(fakeinf.device[padusb].service, "RDCUPAD"))
        fakeinf.device[padusb].problem = 10;
    /* Also between our removal of them and the bind, as at a prompt. */
    if (early && (!strcmp(what, "SetupDiSetSelectedDriverA") ||
                  !strcmp(what, "DIF_INSTALLDEVICE") || !strcmp(what, "DiInstallDevice")))
        for (i = 0; (int)i < touch; ++i)
            find_parts(screen[i]);
    keep_critical(smbus, "smbus", "RDCSMB");
    keep_critical(bus, "other", "plati2c");
}

static void u_clear(void) { text[0] = 0; }
static int empty_named;                 /* lines about an empty INF */
static int used_named;                  /* lines that a driver stays for another */
static int flag_errors;                 /* lines about the flags of a node */
static void u_text(const char *t)
{
    flag_errors += !strcmp(t, "Device flags error");
    empty_named += !strcmp(t, "Empty file, not removed");
    used_named += !strcmp(t, "Another installation uses the driver");
    if (strlen(text) + strlen(t) < sizeof(text))
        strcat(text, t);
}
static int u_log(void) { return 1; }
static int bound_at_question;           /* Windows binds the pad while a question stands */
static void pad_driver(const char *inf, const char *service);
static void rdc_package_pad(const char *provider);
static char *rename_asked;      /* a device's name that Windows changes after the question */
static int asks_installs;        /* what the last question's plan does, by its items */
static int go_to = -1, back_once;       /* the user chooses this task, or goes back, once */
static int u_show(int question)
{
    unsigned n;
    asks_installs = setup_view.plan.items != 0;
    for (n = 0; n < setup_view.plan.items; ++n)
        if (setup_view.plan.item[n].what == WP_REMOVE)
            asks_installs = 0;
    if (question && back_once) {
        back_once = 0;
        return 4;
    }
    asked += question;
    if (question && bound_at_question == 1)
        pad_driver("xusb21.inf", "xusb21");
    if (question && bound_at_question == 2) {
        fakeinf_driver_key(padusb, NULL, NULL, NULL, NULL, NULL);
        strcpy(fakeinf.device[padusb].service, "xusb21");
    }
    if (question)
        warned = strstr(strcpy(plan, text), "This driver stops working") != NULL;
    if (question && rename_asked)
        strcpy(rename_asked, "Renamed");
    return question ? answer : 1;
}
/* What the user does in the window's serial row, once: the list text to
 * take, or "" to clear the box. */
static const char *serial_pick;
static int offered_serial;              /* the box as the window first had it */
static char offered_port[32];
static const char *edit_at_question;    /* set by hand while the window stands */
static void set_by_hand(const char *value);

static unsigned unpick;                 /* kinds of the Devices page to untick */
static unsigned pick;                   /* and to tick, first */
static struct setup_device_row *shown(enum setup_device_kind kind);
static struct setup_devices shown_rows; /* as the window last got them */

/* The user ticks every device it has not itself cleared; with hands_off it
 * ticks nothing. */
static int hands_off, cancelling;
static int stuck_ticks;                /* untried rows ticked with no device */
static int tick_elan;                  /* tick the ELAN row, once */
static int row_said_untried;           /* a row of the page that says it was never tried */
static int one_pick, one_unpick;       /* of each kind picked or cleared, the first alone */
static char cleared[SETUP_DEVICE_ROWS][SETUP_DEVICE_ID];
static unsigned clears;

static unsigned cleared_at(const char *instance)
{
    unsigned i;
    for (i = 0; i < clears && strcmp(cleared[i], instance); ++i)
        ;
    return i;
}

static int tick_all(struct setup_devices *devices)
{
    unsigned i;
    int changed = 0;
    for (i = 0; i < devices->count; ++i) {
        struct setup_device_row *row = &devices->row[i];
        if (row->found && row->can_leave && !row->selected && !row->windows_screen &&
            cleared_at(row->instance) == clears) {
            row->selected = 1;
            changed = 1;
        }
    }
    return changed;
}

static unsigned pages;                  /* the window in this run; a plan that never settles ends */

static int u_choose(int question, struct inf_setup_choice *c)
{
    unsigned i;
    int changed = 0;
    if (++pages > 50) {
        CHECK(pages != 51);
        return 0;
    }
    if (go_to >= 0) {
        setup_view.task = go_to;
        go_to = -1;
        return 3;
    }
    if (c->devices) {
        shown_rows = *c->devices;
        if (!hands_off && tick_all(c->devices))
            return 2;
        for (i = 0; pick && i < c->devices->count; ++i) {
            struct setup_device_row *row = &c->devices->row[i];
            if (row->found && row->can_leave && !row->selected && (pick & (1U << row->kind))) {
                row->selected = 1;
                changed = 1;
                if (one_pick)
                    pick &= ~(1U << row->kind);
            }
        }
        pick = 0;
        if (changed)
            return 2;
        for (i = 0; i < c->devices->count; ++i) {
            struct setup_device_row *row = &c->devices->row[i];
            if (row->found && row->can_leave && row->selected && (unpick & (1U << row->kind))) {
                if (cleared_at(row->instance) == clears)
                    strcpy(cleared[clears++], row->instance);
                row->selected = 0;
                changed = 1;
                if (one_unpick)
                    unpick &= ~(1U << row->kind);
            }
        }
        unpick = 0;
        if (changed)
            return 2;
    }
    chosen += c->screens_offered;
    {
        int u;
        for (u = 0; u < c->untried_count; ++u) {
            stuck_ticks += c->untried[u].on && !c->untried[u].found;
            elan_offered += strstr(c->untried[u].label, "ELAN") != NULL;
        }
        for (u = 0; u < c->untried_count; ++u)
            row_said_untried |= strstr(c->untried[u].label, "Untried") != NULL ||
                                strstr(c->untried[u].description, "been tried") != NULL;
        for (u = 0; u < c->untried_count; ++u)
            if (tick_elan && c->untried[u].usable && strstr(c->untried[u].label, "ELAN")) {
                tick_elan = 0;
                c->untried[u].on = 1;
                return 2;
            }
    }
    if (cancelling && !question)
        return 0;
    offered_serial = c->serial;
    strcpy(offered_port, c->serial_choice);
    if (question && edit_at_question)
        set_by_hand(edit_at_question);
    if (serial_pick) {
        c->serial = serial_pick[0] != 0;
        if (c->serial)
            strcpy(c->serial_choice, serial_pick);
        serial_pick = NULL;
        return 2;
    }
    if (!clicks || !c->screens_offered)
        return u_show(question);
    --clicks;
    c->screens = !c->screens;
    return 2;
}
static int steps_seen, asks_open;
static void u_step(int step, int kind)
{
    (void)kind;
    steps_seen |= 1 << step;
}
static void u_windows_asks(int on)
{
    asks_open += on ? 1 : -1;
}
static struct inf_setup_ui ui = { u_clear, u_text, u_log, u_show, u_choose, NULL, NULL, &setup_view, NULL,
                                  u_step, u_windows_asks };

static void put_file(const char *dir, const char *name, const char *data)
{
    static char old[4096];
    char path[MAX_PATH];
    FILE *file;
    size_t n;
    sprintf(path, "%s\\%s", dir, name);
    /* A cut can leave a read handle open, so the same text stays. */
    file = fopen(path, "rb");
    if (file) {
        n = fread(old, 1, sizeof(old), file);
        fclose(file);
        if (n == strlen(data) && !memcmp(old, data, n))
            return;
    }
    if (!fakeinf_write_file(path, data)) {
        printf("cannot write %s\n", path);
        exit(3);
    }
}

static int programs;                    /* the package has the programs too */

static void put_programs(const char *version)
{
    char path[MAX_PATH];
    if (!programs)
        return;
    put_file(package, "SETUP.EXE", version[0] == '2' ? "setup two" : "setup one");
    put_file(package, "RDCHMON.EXE", "status");
    put_file(package, "RDCHID.CPL", "panel");
    put_file(base, "readme.txt", "read me");
    put_file(base, "SETTINGS.TXT", "settings");
    sprintf(path, "%s\\tools", base);
    CreateDirectoryA(path, NULL);
    put_file(path, "RDCHCF32.EXE", "client");
    if (x64) {
        put_file(package, "RDCH64.EXE", version[0] == '2' ? "worker 2" : "worker 1");
        put_file(base, "SHA256.TXT", version[0] == '2' ? "digests 2" : "digests 1");
    }
}

static void put_package(const char *version, const char *sys)
{
    static const struct {
        const char *cat, *cat64, *section, *id, *sys, *service;
        int mouse;
    } packs[] = {
        { "rdcsmb", "rdcsmb", "RDCSMB.Install", SMBUS_ID, "rdcsmb.sys", "RDCSMB", 0 },
        { "rdcsmou", "rdcsmb", "RDCSMOU.Install", "RDCSMB\\Mouse", "rdcsmb.sys", "RDCSMB", 1 },
        { "plati2c", "plati2c", "Install", I2C_ID, "plati2c.sys", "plati2c", 0 },
        { "rdchidi", "rdchidi", "RDCHIDI.Install", "PLATI2C\\HID", "rdchidi.sys", "RDCHIDI", 0 },
        { "rdchidk", "rdchidi", "RDCHIDK.Install", "RDCHIDI\\Keyboard", "rdchidi.sys", "RDCHIDI", 0 },
        { "rdchidm", "rdchidi", "RDCHIDM.Install", "RDCHIDI\\Mouse", "rdchidi.sys", "RDCHIDI", 1 },
        { "rdchidu", "rdchidi", "RDCHIDI.Install", "PLATI2C\\ELAN0001", "rdchidi.sys", "RDCHIDI", 0 },
        { "rdcupad2", "rdcupad2", "RDCUPAD", PAD_ID, "rdcupad.sys", "RDCUPAD", 0 },
        { "rdcupadx", "rdcupadx", "RDCUPAD", PAD_ID, "rdcupad.sys", "RDCUPAD", 0 }
    };
    unsigned i;
    static char inf[4096];
    char path[MAX_PATH];
    FILE *file;
    /* Each version in a folder of its own: a cut can leave files open. */
    sprintf(package, "%s\\pkg%c%s", base, version[0], x64 ? "x" : "");
    CreateDirectoryA(package, NULL);
    strcpy(r.package_dir, package);
    /* What Windows has taken stays registered. */
    for (i = 0; i < FAKEINF_CATALOGS; ++i)
        if (!fakeinf.catalog[i].registered)
            memset(&fakeinf.catalog[i], 0, sizeof(fakeinf.catalog[i]));
    sprintf(inf, our_inf, version);
    put_file(package, "RDCPS2.INF", inf);
    put_file(package, "rdcps2.sys", sys);
    fakeinf_catalog_add("rdcps2.cat", package, "RDCPS2.INF|rdcps2.sys", FAKEINF_PUBLISHER, 1);
    put_file(package, "rdcsmb.sys", "smbus driver");
    put_file(package, "plati2c.sys", "bus driver");
    put_file(package, "rdchidi.sys", "hid driver");
    put_file(package, "rdcupad.sys", "pad driver");
    for (i = 0; i < sizeof(packs) / sizeof(packs[0]); ++i) {
        sprintf(inf, smbus_inf, packs[i].mouse ? "Mouse" : "System", packs[i].mouse ? MOUSE : SYSTEM,
                x64 ? packs[i].cat64 : packs[i].cat, packs[i].section, packs[i].id, packs[i].section, packs[i].sys,
                packs[i].section, packs[i].service);
        sprintf(inf + strlen(inf), smbus_x64, packs[i].section, packs[i].id, packs[i].section,
                packs[i].section, packs[i].service);
        sprintf(path, "%s.INF", packs[i].cat);
        _strupr(path);
        put_file(package, path, inf);
        if (x64)
            continue;
        sprintf(inf, "%s|%s", path, packs[i].sys);
        sprintf(path, "%s.cat", packs[i].cat);
        fakeinf_catalog_add(path, package, inf, FAKEINF_PUBLISHER, 1);
    }
    if (x64) {
        fakeinf_catalog_add("rdcsmb.cat", package, "RDCSMB.INF|RDCSMOU.INF|rdcsmb.sys", FAKEINF_PUBLISHER, 1);
        fakeinf_catalog_add("plati2c.cat", package, "PLATI2C.INF|plati2c.sys", FAKEINF_PUBLISHER, 1);
        fakeinf_catalog_add("rdcupadx.cat", package, "RDCUPADX.INF|rdcupad.sys", FAKEINF_PUBLISHER, 1);
        fakeinf_catalog_add("rdchidi.cat", package, "RDCHIDI.INF|RDCHIDK.INF|RDCHIDM.INF|RDCHIDU.INF|rdchidi.sys",
                            FAKEINF_PUBLISHER, 1);
    }
    put_programs(version);
    put_file(package, "RDCTOUCH.INF", touch_inf);
    if (x64) {
        /* The x64 image lies in a folder of its own. */
        sprintf(path, "%s\\rdctouch.sys", package);
        DeleteFileA(path);
        sprintf(path, "%s\\AMD64", package);
        CreateDirectoryA(path, NULL);
        put_file(path, "rdctouch.sys", "touch driver");
        fakeinf_catalog_add("rdctouch.cat", package, "RDCTOUCH.INF|AMD64\\rdctouch.sys", FAKEINF_PUBLISHER, 1);
    } else {
        put_file(package, "rdctouch.sys", "touch driver");
        fakeinf_catalog_add("rdctouch.cat", package, "RDCTOUCH.INF|rdctouch.sys", FAKEINF_PUBLISHER, 1);
    }
    {
        /* The INF of the untried ids: the touch INF with their models and its own catalog. */
        static char untried[sizeof(touch_inf) + 512];
        const char *from = touch_inf;
        char *to = untried, *at;
        /* A model line of the listed screen names the panel; the line Setup picks by goes. */
        while (*from) {
            const char *end = strstr(from, "\r\n") + 2;
            const char *id = strstr(from, TOUCH_ID);
            if (id && id < end) {
                memcpy(to, from, (size_t)(id - from));
                to += id - from;
                strcpy(to, UTRY_ID "\r\n");
                to += strlen(to);
            } else if (!strstr(from, "RDCTOUCH_PICK") || strstr(from, "RDCTOUCH_PICK") >= end) {
                memcpy(to, from, (size_t)(end - from));
                to += end - from;
            }
            from = end;
        }
        *to = 0;
        at = strstr(untried, "rdctouch.cat");
        memcpy(at, "rdctchu.cat ", 12);
        put_file(package, "RDCTCHU.INF", untried);
        fakeinf_catalog_add("rdctchu.cat", package, x64 ? "RDCTCHU.INF|AMD64\\rdctouch.sys" :
                            "RDCTCHU.INF|rdctouch.sys", FAKEINF_PUBLISHER, 1);
        sprintf(path, "%s\\rdctchu.cat", package);
        if (GetFileAttributesA(path) == (DWORD)-1) {
            file = fopen(path, "wb");
            if (!file || fwrite(signed_data, 1, sizeof(signed_data), file) != sizeof(signed_data) ||
                fclose(file))
                exit(3);
        }
    }
    put_file(package, "RDCUTPAD.INF", tpad_inf);
    put_file(package, "RDCUTAPL.INF", apple_inf);
    put_file(package, "rdcutpad.sys", "touch pad driver");
    fakeinf_catalog_add("rdcutpad.cat", package, "RDCUTPAD.INF|rdcutpad.sys", FAKEINF_PUBLISHER, 1);
    fakeinf_catalog_add("rdcutapl.cat", package, "RDCUTAPL.INF|rdcutpad.sys", FAKEINF_PUBLISHER, 1);
    {
        sprintf(path, "%s\\rdcutapl.cat", package);
        if (GetFileAttributesA(path) == (DWORD)-1) {
            file = fopen(path, "wb");
            if (!file || fwrite(signed_data, 1, sizeof(signed_data), file) != sizeof(signed_data) ||
                fclose(file))
                exit(3);
        }
    }
    for (i = 0; i < sizeof(packs) / sizeof(packs[0]) + 3; ++i) {
        sprintf(path, "%s\\%s.cat", package, !i ? "rdcps2" : i == 1 ? "rdctouch" : i == 2 ? "rdcutpad" : packs[i - 3].cat);
        if (GetFileAttributesA(path) != (DWORD)-1)
            continue;
        file = fopen(path, "wb");
        if (!file || fwrite(signed_data, 1, sizeof(signed_data), file) != sizeof(signed_data) ||
            fclose(file))
            exit(3);
    }
}

static void stop_driver(void);

static void start_options(const char *options)
{
    struct value *v = add("SYSTEM\\CurrentControlSet\\Control", "SystemStartOptions");
    v->type = REG_SZ;
    v->size = (DWORD)strlen(options) + 1;
    strcpy((char *)v->data, options);
}

static const char *const program_files[] = {
    "RDCHID\\SETUP.EXE", "RDCHID\\RDCHMON.EXE", "RDCHID\\RDCHCF32.EXE", "System32\\RDCHID.CPL",
    "RDCHID\\README.TXT", "RDCHID\\SETTINGS.TXT", "RDCHID\\RDCH64.EXE", "RDCHID\\SHA256.TXT",
    "RDCHID\\SHA256.NEW"      /* only while an upgrade replaces the two before it */
};
#define PANEL 3                         /* there is no 64-bit panel */

/* Where a program is, in the chosen folder or in the default one. */
static void program_at(char *path, unsigned i, int in_chosen)
{
    if (in_chosen && !strncmp(program_files[i], "RDCHID", 6))
        sprintf(path, "%s\\" CHOSEN "%s", base, program_files[i] + 6);
    else
        sprintf(path, "%s\\%s", base, program_files[i]);
}

static void clear_programs(void)
{
    char path[MAX_PATH];
    unsigned i;
    for (i = 0; i < 18; ++i) {
        program_at(path, i % 9, i > 8);
        DeleteFileA(path);
    }
    sprintf(path, "%s\\RDCHID", base);
    RemoveDirectoryA(path);
    sprintf(path, "%s\\" CHOSEN, base);
    RemoveDirectoryA(path);
    folder_named = 0;
}

/* maker: the mouse runs on a touch pad maker's INF with its own filter. */
static void world(unsigned long major, unsigned long minor, int maker)
{
    static char inf[4096];
    char dir[MAX_PATH];
    unsigned i;
    void *(*own)(const char *, const char *) = resolve;
    clears = 0;
    hands_off = cancelling = 0;
    fakeinf_process_gone();
    stop_driver();
    if (!fakeinf_init(base, major, minor))
        exit(3);
    fakeinf.resolve = NULL;
    inner_open = (P_Open)real_resolve("advapi32.dll", "RegOpenKeyExA", OS_OTHER);
    inner_query = (P_Query)real_resolve("advapi32.dll", "RegQueryValueExA", OS_OTHER);
    inner_close = (P_Close)real_resolve("advapi32.dll", "RegCloseKey", OS_OTHER);
    fakeinf.resolve = own;
    fakeinf.service_pack = 4;
    fakeinf.policy_machine = 0;
    fakeinf.policy_user = fakeinf.policy_group = -1;
    fakeinf.next_oem = 0;
    sprintf(dir, "%s\\System32\\drivers", base);
    CreateDirectoryA(dir, NULL);
    sprintf(image[PS2], "%s\\rdcps2.sys", dir);
    sprintf(image[SMB], "%s\\rdcsmb.sys", dir);
    sprintf(image[I2C], "%s\\plati2c.sys", dir);
    sprintf(image[HIDI], "%s\\rdchidi.sys", dir);
    sprintf(image[TOUCH], "%s\\rdctouch.sys", dir);
    sprintf(image[TPAD], "%s\\rdcutpad.sys", dir);
    sprintf(image[PAD], "%s\\rdcupad.sys", dir);
    for (i = 0; i < DRIVERS; ++i)
        DeleteFileA(image[i]);
    memset(&live, 0, sizeof(live));
    memset(menu, 0, sizeof(menu));
    if (programs)
        clear_programs();
    loaded = opened = 0;
    waits = 0;
    elan_made = 0;
    bus_read = -1;
    if (elan_screen)
        add("SYSTEM\\CurrentControlSet\\Enum\\ACPI\\ELAN0001", "Class");
    put_file(dir, "hidclass.sys", "Windows' own");
    put_file(dir, "hidparse.sys", "Windows' own");
    add(SERVICE "i8042prt", "ImagePath");
    if (x64)
        start_options(" TESTSIGNING  NOEXECUTE=OPTIN");
    sprintf(dir, "%s\\Inf", base);
    sprintf(inf, other_inf, "Microsoft", "Microsoft", "X=1");
    put_file(dir, "msmouse.inf", inf);
    sprintf(inf, "%s\\chipset.inf", dir);
    DeleteFileA(inf);
    sprintf(inf, "%s\\machine.inf", dir);
    DeleteFileA(inf);
    fakeinf_class(MOUSE, "mouclass", NULL);
    mouse = (unsigned)(pad && pad != 4 ?
        fakeinf_device("ACPI\\LEN0036\\4&1", -1, "ACPI\\LEN0036|*LEN0036", "*PNP0F13", MOUSE, 1) :
        fakeinf_device("ACPI\\PNP0F13\\4&1", -1, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE, 1));
    smbus = child = bus = kids = 0;
    if (pad) {
        smbus = (unsigned)fakeinf_device(SMBUS_ID "\\3&1&FB", -1, SMBUS_ID, "PCI\\CC_0C05", SYSTEM, 1);
        smbus_as_new = fakeinf.device[smbus];
        child = make_kid("RDCSMB\\MOUSE\\1", smbus, "RDCSMB\\Mouse", MOUSE, "RDCSMB", pad == 2);
        if (pad == 3) {
            fakeinf_driver_key(smbus, "msmouse.inf", "Other", SMBUS_ID, "1.0.0.0", "Other");
            strcpy(fakeinf.device[smbus].service, "Other");
        }
        if (pad == 5) {
            put_file(dir, "machine.inf", machine_inf);
            fakeinf_driver_key(smbus, "machine.inf", "NO_DRV", SMBUS_ID, "7.0.0.0", "Microsoft");
        }
    }
    if (i2c) {
        unsigned hid;
        if (two_buses) {
            empty_bus = (unsigned)fakeinf_device(I2C_ID "\\3&1&A0", -1, I2C_ID, "", SYSTEM, 1);
            make_kid("PLATI2C\\HID\\0", empty_bus, "PLATI2C\\HID", SYSTEM, "plati2c", 1);
        }
        hub = second = 0;
        pad_on[0] = pad_on[1] = 0;
        ctrl_up[0] = ctrl_up[1] = ctrl_late[0] = ctrl_late[1] = 0;
        if (ctrls) {
            empty_bus = (unsigned)fakeinf_device(I2C_ID "\\3&1&A0", -1, I2C_ID, "", SYSTEM, 1);
            if (ctrls == 1 || ctrls == 3) {
                pad_on[0] = make_kid("PLATI2C\\HID\\3", empty_bus, "PLATI2C\\HID", SYSTEM, "plati2c", 0);
                make_kid("RDCHIDI\\MOUSE\\3", pad_on[0], "RDCHIDI\\Mouse", MOUSE, "RDCHIDI", 0);
            }
        }
        if (hubs == 3 || hubs == 6 || hubs == 7) {
            empty_bus = (unsigned)fakeinf_device(I2C_ID "\\3&1&A0", -1, I2C_ID, "", SYSTEM, 1);
            hub = make_kid("PLATI2C\\HID\\2", empty_bus, "PLATI2C\\HID", SYSTEM, "plati2c", 0);
        }
        bus = i2c == 4 ?
            (unsigned)fakeinf_device("PCI\\VEN_1234&DEV_0001\\3&1&A8", -1, "PCI\\VEN_1234&DEV_0001", "", SYSTEM, 1) :
            /* As Windows lists it: the ID without a subsystem is a compatible one. */
            (unsigned)fakeinf_device(I2C_ID "\\3&1&A8", -1, I2C_ID "&SUBSYS_00000000", I2C_ID, SYSTEM, 1);
        fakeinf.device[bus].bind_waits = hubs == 6;
        fakeinf.device[bus].bind_fails = hubs == 7;
        bus_as_new = fakeinf.device[bus];
        if (hubs == 1 || hubs == 4)
            hub = make_kid("PLATI2C\\HID\\2", bus, "PLATI2C\\HID", SYSTEM, "plati2c", 0);
        hid = hubs == 4 || ctrls == 1 || ctrls == 4 ? 0 : make_kid("PLATI2C\\HID\\1", bus, "PLATI2C\\HID", SYSTEM, "plati2c", i2c == 2);
        if (hid) {
            make_kid("RDCHIDI\\KEYBOARD\\1", hid, "RDCHIDI\\Keyboard", SYSTEM, "RDCHIDI", 0);
            if (!keys_only)
                make_kid("RDCHIDI\\MOUSE\\1", hid, "RDCHIDI\\Mouse", MOUSE, "RDCHIDI", 0);
        }
        if (ctrls)
            pad_on[1] = hid;
        if (hubs == 2)
            hub = make_kid("PLATI2C\\HID\\2", bus, "PLATI2C\\HID", SYSTEM, "plati2c", 0);
        if (hubs == 5) {
            second = make_kid("PLATI2C\\HID\\3", bus, "PLATI2C\\HID", SYSTEM, "plati2c", 0);
            make_kid("RDCHIDI\\MOUSE\\2", second, "RDCHIDI\\Mouse", MOUSE, "RDCHIDI", 0);
        }
        /* The firmware's own entry, which Windows lists with the controller's. */
        firmware = make_kid("ACPI\\PNP0C50\\1", bus, "ACPI\\PNP0C50", "", "plati2c", i2c == 2);
        if (i2c == 3 || i2c == 5)
            add(SERVICE "plati2c", "ImagePath");
        if (i2c == 3) {
            fakeinf_driver_key(bus, "chipset.inf", "Install", I2C_ID, "1.0.0.0", "PLAT");
            strcpy(fakeinf.device[bus].service, "plati2c");
        }
    }
    if (gamepad)
        padusb = (unsigned)fakeinf_device(PAD_ID "\\1", -1, PAD_ID,
                                          gamepad == 2 ? "USB\\DevClass_00|USB\\COMPOSITE" : "",
                                          SYSTEM, 1);
    if (untried_there)
        utry = (unsigned)fakeinf_device(UTRY_ID "\\1", -1, UTRY_ID, "USB\\Class_FF", SYSTEM, 1);
    if (apple_there) {
        apple = (unsigned)fakeinf_device(APPLE_ID "\\1", -1, APPLE_ID, "USB\\Class_03", HIDCLASS, 1);
        fakeinf_driver_key(apple, "input.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Microsoft");
        strcpy(fakeinf.device[apple].service, "HidUsb");
    }
    put_file(dir, "input.inf", input_inf);
    fakeinf_class(HIDCLASS, "", "");
    for (i = 0; i < 2; ++i) {
        char id[64];
        if (i >= (unsigned)(touch < 0 ? 1 : touch))
            break;
        sprintf(id, "%s\\S%u", untried_pens ? UTRY_ID : tpads ? TPAD_ID : unlisted ? SCREEN_ID : TOUCH_ID, i);
        screen[i] = (unsigned)fakeinf_device(id, -1, untried_pens ? UTRY_ID : tpads ? TPAD_ID : unlisted ? SCREEN_ID : TOUCH_ID,
                                             "USB\\Class_03", HIDCLASS, 1);
        fakeinf_driver_key(screen[i], touch < 0 ? "eeti.inf" : "input.inf", "HID_Inst", "USB\\Class_03",
                           "5.1.2600.0", touch < 0 ? "Eeti" : "Microsoft");
        strcpy(fakeinf.device[screen[i]].service, touch < 0 ? "Eeti" : "HidUsb");
        if (touch > 0) {
            struct value *v;
            sprintf(id, "SYSTEM\\CurrentControlSet\\Enum\\%s\\S%u", tpads ? TPAD_ID : unlisted ? SCREEN_ID : TOUCH_ID, i);
            v = add(id, "ParentIdPrefix");
            v->type = REG_SZ;
            v->size = (DWORD)sprintf((char *)v->data, "6&%u&0", i) + 1;
        }
    }
    for (i = 0; touch > 0 && i < 5; ++i) {
        char id[64];
        if (i < 4 && i / 2 >= (unsigned)touch)
            continue;
        sprintf(id, i % 2 ? "HID\\%s\\6&%u&0&0000" : "HID\\%s&Col01\\6&%u&0&0000",
                tpads ? "Vid_1209&Pid_000c" : unlisted ? "Vid_1209&Pid_0005" : "Vid_04f3&Pid_2d4a", i / 2);
        part[i] = (unsigned)fakeinf_device(id, i < 4 ? (int)screen[i / 2] : -1,
                                           i % 2 ? MOUSE_PART :
                                           tpads ? PAD_PART : unlisted == 2 ? PEN_PART : SCREEN_PART, "", HIDCLASS, i < 4);
        fakeinf_driver_key(part[i], "input.inf", "HidUsb", "HID_DEVICE", "5.1.2600.0", "Microsoft");
    }
    fakeinf.enumerated = find_parts;
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    if (maker) {
        sprintf(inf, other_inf, "Maker", "Maker", "HKR,,UpperFilters,0x00010000,\"MakTP\"");
        put_file(dir, "oem0.inf", inf);
        add(SERVICE "MakTP", "ImagePath");
        fakeinf_driver_key(mouse, "oem0.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Maker");
        fakeinf_device_filters(mouse, 1, "MakTP");
        fakeinf.next_oem = 1;
    } else
        fakeinf_driver_key(mouse, "msmouse.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Microsoft");
    put_package("1.0.0.0", "driver one");
    sprintf(dir, "%s\\Inf\\oem20.inf", base);
    DeleteFileA(dir);
    if (same_inf) {
        sprintf(inf, "%s\\PLATI2C.INF", package);
        CHECK(CopyFileA(inf, dir, FALSE));
        fakeinf_driver_key(bus, "oem20.inf", "Install", I2C_ID, "1.0.0.0", "PLAT");
    }
    disk = live;
    memcpy(device_disk, fakeinf.device, sizeof(device_disk));
    memset(&r, 0, sizeof(r));
    r.family = x64 ? SETUP_NT_X64 : SETUP_NT_X86;
    r.arch = x64 ? ARCH_AMD64 : ARCH_X86;
    fakeinf.amd64 = x64;
    r.os_major = major;
    r.os_minor = minor;
    strcpy(r.system_root, base);
    strcpy(r.package_dir, package);
    sprintf(r.install_dir, "%s\\%s", base, elsewhere ? CHOSEN : "RDCHID");
    memset(&args, 0, sizeof(args));
    answer = 1;
    asked = 0;
}

static void run(enum setup_operation operation, enum setup_mode mode)
{
    args.request.family = r.family;
    args.request.operation = operation;
    args.request.mode = mode;
    fakeinf.ordinal = fakeinf.traced = 0;
    opened = chosen = pages = 0;
    if (take_all)
        args.usb = 1;
    if (!fakeinf.hook)
        fakeinf.hook = tick;
    memset(&setup_view, 0, sizeof(setup_view));
    inf_setup_run(&r, &args, &ui, &result);
    CHECK(!fakeinf.open_lists && !fakeinf.open_infs && !fakeinf.open_keys);
}

static int has_filter(const char *name)
{
    const struct fakeinf_device *d = &fakeinf.device[mouse];
    unsigned i;
    for (i = 0; i < d->upper_len && d->upper[i]; i += (unsigned)strlen(d->upper + i) + 1)
        if (!_stricmp(d->upper + i, name))
            return 1;
    return 0;
}

static int state(const char *name)
{
    const struct value *v = find(RECORD, "State");
    return name ? v && !strcmp((const char *)v->data, name) : !key_there(RECORD);
}

/* The pad's side of the SMBus: driven by ours, or as it was. */
static int smbus_is(int ours)
{
    const struct fakeinf_device *d = &fakeinf.device[smbus], *m = &fakeinf.device[child];
    if (!smbus)
        return !key_there(SERVICE "RDCSMB") && GetFileAttributesA(image[SMB]) == (DWORD)-1;
    if (ours && (pad == 1 || pad == 5))
        return d->driver_key && !strncmp(d->inf_path, "oem", 3) && !strcmp(d->service, "RDCSMB") &&
               m->present && m->driver_key && !strncmp(m->inf_path, "oem", 3) &&
               !strcmp(m->service, "RDCSMB") && find(SERVICE "RDCSMB", "ImagePath") &&
               GetFileAttributesA(image[SMB]) != (DWORD)-1;
    return d->exists && !m->driver_key && !(m->exists && m->present) &&
           !strcmp(d->service, pad == 3 ? "Other" : "") &&
           (pad == 5 ? d->driver_key && !strcmp(d->inf_path, "machine.inf") : pad == 3 || !d->driver_key) &&
           !key_there(SERVICE "RDCSMB") && GetFileAttributesA(image[SMB]) == (DWORD)-1;
}

static int runs(unsigned device, const char *service)
{
    const struct fakeinf_device *d = &fakeinf.device[device];
    return d->exists && d->present && d->driver_key && !strncmp(d->inf_path, "oem", 3) &&
           !strcmp(d->service, service);
}

/* The I2C side: driven by ours, or as it was. */
static int bus_is(int ours)
{
    const struct fakeinf_device *d = &fakeinf.device[bus];
    unsigned i, k = 0;
    int others = i2c == 3 || i2c == 5;
    if (GetFileAttributesA(image[I2C]) != (DWORD)-1 && !(ours && i2c == 1))
        return 0;
    if (key_there(SERVICE "plati2c") != (others || (ours && i2c == 1)))
        return 0;
    if (ours && (i2c == 1 || i2c == 3)) {
        for (i = 0; i < kids; ++i)
            if (!strcmp(kid[i].service, "plati2c") || !strcmp(kid[i].service, "RDCHIDI"))
                k += runs(kid[i].device, "RDCHIDI");
        return k == 3 && (i2c == 3 ? !strcmp(d->inf_path, same_inf ? "oem20.inf" : "chipset.inf") : runs(bus, "plati2c")) &&
               find(SERVICE "RDCHIDI", "ImagePath") && GetFileAttributesA(image[HIDI]) != (DWORD)-1;
    }
    for (i = 0; i < kids; ++i)
        k += !strcmp(kid[i].service, "plati2c") || !strcmp(kid[i].service, "RDCHIDI") ?
             fakeinf.device[kid[i].device].driver_key : 0;
    return !k && !key_there(SERVICE "RDCHIDI") && GetFileAttributesA(image[HIDI]) == (DWORD)-1 &&
           (!bus || (d->exists && !strcmp(d->service, i2c == 3 ? "plati2c" : "") &&
                     d->driver_key == (i2c == 3)));
}

/* Every part of a screen is one of its present driver. */
static int parts_fit(void)
{
    unsigned i;
    for (i = 0; (int)(i / 2) < touch && i < 4; ++i)
        if (!fakeinf.device[part[i]].exists ||
            _stricmp(fakeinf.device[part[i]].inf_section, fakeinf.device[screen[i / 2]].service))
            return 0;
    return 1;
}

static int touch_is(int ours)
{
    const char *name = driver[tpads ? TPAD : TOUCH];
    unsigned i;
    for (i = 0; i < (unsigned)(touch < 0 ? 1 : touch); ++i)
        if (ours ? !runs(screen[i], tpads ? "rdcutpad" : name) :
                   strcmp(fakeinf.device[screen[i]].inf_path, touch < 0 ? "eeti.inf" : "input.inf") ||
                   strcmp(fakeinf.device[screen[i]].service, touch < 0 ? "Eeti" : "HidUsb"))
            return 0;
    for (i = 0; touch > 0 && i < 5; ++i)
        if ((i == 4 || (int)(i / 2) < touch) &&
            (!fakeinf.device[part[i]].exists || (i == 4 && fakeinf.device[part[i]].removals) ||
             _stricmp(fakeinf.device[part[i]].inf_section, ours && i < 4 ? name : "HidUsb")))
            return 0;
    return key_there(SERVICE "RDCTOUCH") == (ours && touch && !tpads) &&
           (GetFileAttributesA(image[TOUCH]) != (DWORD)-1) == (ours && touch && !tpads) &&
           key_there(SERVICE "RDCUTPAD") == (ours && touch && tpads) &&
           (GetFileAttributesA(image[TPAD]) != (DWORD)-1) == (ours && touch && tpads);
}

#define RUN "Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define REMOVE_ENTRY "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDC WinHID"

/* The entry's name carries the version: Windows 2000 shows nothing else. */
static int arp_name_versioned(void)
{
    const struct value *v = find(REMOVE_ENTRY, "DisplayName");
    return v && !strcmp((const char *)v->data, "RDC WinHID " RDCH_PRODUCT_VERSION);
}

static int programs_are(int there)
{
    char path[MAX_PATH];
    unsigned i, n = 0;
    there &= programs;
    for (i = 0; i < (x64 ? 8U : 6U); ++i) {
        program_at(path, i, elsewhere);
        if ((GetFileAttributesA(path) != (DWORD)-1) != (there && !(x64 && i == PANEL)))
            return 0;
    }
    if (folder_named != (there && elsewhere))
        return 0;
    /* Nothing in the default folder beside a chosen one, and nothing left of it. */
    sprintf(path, "%s\\%s", base, there && !elsewhere ? CHOSEN : "RDCHID");
    if (programs && (elsewhere || !there) && GetFileAttributesA(path) != (DWORD)-1)
        return 0;
    program_at(path, 8, elsewhere);
    if (GetFileAttributesA(path) != (DWORD)-1)
        return 0;
    for (i = 0; i < 8; ++i)
        n += menu[i][0] != 0;
    return (n != 0) == there && (find(RUN, "RdcHidMon") != NULL) == there &&
           (find(REMOVE_ENTRY, "UninstallString") != NULL) == there &&
           (!there || arp_name_versioned());
}

static int installed(void)
{
    const struct fakeinf_device *d = &fakeinf.device[mouse];
    return smbus_is(1) && bus_is(1) && touch_is(1) && programs_are(1) && d->driver_key && !strncmp(d->inf_path, "oem", 3) &&
           !strcmp(d->provider, "Retro Driver Consortium") && has_filter("RDCPS2") &&
           !has_filter("MakTP") && !d->lower_len && state("installed") &&
           find(SERVICE "RDCPS2", "ImagePath") && GetFileAttributesA(image[PS2]) != (DWORD)-1;
}

static unsigned published(void)
{
    char path[MAX_PATH];
    unsigned i, n = 0;
    for (i = 0; i < FAKEINF_PUBLISHED; ++i) {
        sprintf(path, "%s\\Inf\\%s", base, fakeinf.published[i].name);
        n += fakeinf.published[i].exists && GetFileAttributesA(path) != (DWORD)-1;
    }
    return n;
}

static int elan_value(void);

static int original(int maker)
{
    const struct fakeinf_device *d = &fakeinf.device[mouse];
    return (!elan_screen || elan_value() != 1) &&
        smbus_is(0) && bus_is(0) && touch_is(0) && programs_are(0) && !published() && d->exists && !strcmp(d->inf_path, maker ? "oem0.inf" : "msmouse.inf") &&
           !strcmp(d->service, "i8042prt") && !has_filter("RDCPS2") &&
           has_filter("MakTP") == maker && !d->lower_len && state(NULL) &&
           !key_there(SERVICE "RDCPS2") && GetFileAttributesA(image[PS2]) == (DWORD)-1;
}

/* Windows Vista and 7 x64 load a driver file that a registered catalog
 * names. */
static int admitted(void)
{
    char hash[FAKEINF_HASH];
    unsigned i, m;
    if (!x64 || r.os_major < 6)
        return 1;
    if (!fakeinf_sha1_file(image[PS2], hash))
        return 0;
    for (i = 0; i < FAKEINF_CATALOGS; ++i)
        if (fakeinf.catalog[i].exists && fakeinf.catalog[i].registered)
            for (m = 0; m < fakeinf.catalog[i].members; ++m)
                if (!strcmp(fakeinf.catalog[i].member[m].tag, hash))
                    return 1;
    return 0;
}

/* What Windows needs at the next start: the function driver, and for each
 * filter its service and, for ours, a whole image. */
static int mouse_starts(void)
{
    const struct fakeinf_device *d = &fakeinf.device[mouse];
    char path[128];
    unsigned i;
    if (!d->exists || strcmp(d->service, "i8042prt") || (has_filter("RDCPS2") && has_filter("MakTP")))
        return 0;
    for (i = 0; i < d->upper_len && d->upper[i]; i += (unsigned)strlen(d->upper + i) + 1) {
        sprintf(path, SERVICE "%s", d->upper + i);
        if (!find(path, "ImagePath"))
            return 0;
        if (!_stricmp(d->upper + i, "RDCPS2") && (GetFileAttributesA(image[PS2]) == (DWORD)-1 || !admitted()))
            return 0;
    }
    return 1;
}

static void stop_driver(void)
{
    int i;
    for (i = 0; i < DRIVERS; ++i) {
        if (mapped[i])
            CloseHandle(mapped[i]);
        mapped[i] = NULL;
    }
}

/* Windows starts again: queued file work in its order, then the drivers
 * the mouse names. Its image cannot be written or deleted after that. */
static void next_start(void)
{
    unsigned i;
    fakeinf_process_gone();
    stop_driver();
    for (i = 0; i < waits; ++i)
        if (GetFileAttributesA(waiting[i].from) != (DWORD)-1) {
            if (waiting[i].to[0]) {
                if (waiting[i].over)
                    DeleteFileA(waiting[i].to);
                MoveFileA(waiting[i].from, waiting[i].to);
            } else
                if (!DeleteFileA(waiting[i].from))
                    RemoveDirectoryA(waiting[i].from);
        }
    waits = 0;
    for (i = live.count; i--;)
        if (!_stricmp(live.value[i].path, PENDING) ||
            !_stricmp(live.value[i].path, "SYSTEM\\CurrentControlSet\\Control\\RDCWinHidRestart"))
            drop(&live, i);
    /* The controllers that have the bus driver start together. */
    for (i = 0; ctrls && i < 2; ++i) {
        const struct fakeinf_device *d = &fakeinf.device[i ? bus : empty_bus];
        ctrl_up[i] = d->driver_key && !strcmp(d->service, "plati2c");
        ctrl_late[i] = 0;
    }
    for (i = 0; i < DRIVERS; ++i)
        if (marked((int)i))
            forget_service(i);
    loaded = 0;
    fakeinf_boot();
    /* A removed function is detected again. */
    if (smbus && (!fakeinf.device[smbus].exists || !fakeinf.device[smbus].driver_key))
        fakeinf.device[smbus] = smbus_as_new;
    if (bus && (!fakeinf.device[bus].exists || !fakeinf.device[bus].driver_key))
        fakeinf.device[bus] = bus_as_new;
    start_critical(smbus, "smbus");
    start_critical(bus, "other");
    bus_read = -1;                      /* the drivers load anew */
    for (i = 0; (int)i < touch; ++i)
        find_parts(screen[i]);
    /* Read on Windows 2000, XP and 7 after a removal and a restart: under
     * Windows' own driver the touch pad collection is an entry of its own,
     * &Col01, with its own ID; under ours there is one mouse without &Col. One
     * entry stands for both here, so it gets the ID its parent's driver gives.
     * It keeps the driver it had, which is worse than what was read: Setup has
     * to put that right. */
    for (i = 0; (int)(i / 2) < touch && i < 4; ++i)
        if (fakeinf.device[part[i]].exists)
            name_part(i);
    for (i = 0; i < kids; ++i)
        kid[i].ran = 0;
    tick(0, "");
    if (has_filter("RDCPS2"))
        start_image(PS2);
}

/* --- cuts and faults ---------------------------------------------------- */

static unsigned cut_at;
static jmp_buf dead;

static void hook(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (cut_at && ordinal == cut_at)
        longjmp(dead, 1);
}

static void blank_file_at(const char *path)
{
    static char zero[4096];
    DWORD size, done;
    HANDLE file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;
    size = GetFileSize(file, NULL);
    CHECK(size <= sizeof(zero) && WriteFile(file, zero, size, &done, NULL));
    CloseHandle(file);
}

static void blank_newest(void)
{
    char path[MAX_PATH];
    unsigned i;
    for (i = FAKEINF_PUBLISHED; i--;)
        if (fakeinf.published[i].exists) {
            sprintf(path, "%s\\Inf\\%s", base, fakeinf.published[i].name);
            blank_file_at(path);
            return;
        }
}

static int kept;                        /* a cut leaves the INF's bytes */

/* lost: bit 0 the unflushed SOFTWARE hive, bit 1 the SYSTEM hive. */
static int cut_run(enum setup_operation operation, unsigned at, int lost)
{
    int cut = 0;
    disk = live;
    memcpy(device_disk, fakeinf.device, sizeof(device_disk));
    fakeinf.hook = hook;
    cut_at = at;
    if (setjmp(dead))
        cut = 1;
    else
        run(operation, SETUP_INTERACTIVE);
    cut_at = 0;
    fakeinf.hook = NULL;
    if (cut || lost) {
        if (lost & 1)
            copy_hive(&live, &disk, 0);
        if (lost & 2) {
            copy_hive(&live, &disk, 1);
            if (!find(PENDING, "PendingFileRenameOperations"))
                waits = 0;
            memcpy(fakeinf.device, device_disk, sizeof(device_disk));
        }
    }
    /* A cut inside the publication leaves the INF its size only, or whole
     * and without its catalog. */
    if (cut && !kept && !strncmp(fakeinf.trace[fakeinf.traced - 1], "SetupCopyOEMInfA", 16))
        blank_newest();
    return cut;
}

/* "tinf_engine NAME K/N" runs every N-th cut of the sweeps below, from the
 * K-th on: the N parts together are the whole, and run side by side. */
static unsigned sweep_part, sweep_parts = 1;

static void cuts(enum setup_operation operation, int maker)
{
    /* The last three are for a touch screen alone, with wider steps. */
    static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 6, 1 }, { 6, 1 },
                                                { 5, 0 }, { 6, 0 }, { 5, 2 } };
    unsigned at, os, after, step;
    int lost, before = errors;
    /* With the SMBus or I2C side or a touch screen a run is long: some of the
     * calls, on Windows XP and 7, a touch screen on 2000, Vista and XP x64
     * too, with everything written and with both hives lost. */
    for (os = pad || i2c || touch ? 1 : 0; os < (touch ? 7U : 4U); ++os)
        for (x64 = os == 3 || os == 6, lost = 0; lost < 4; lost += pad || i2c || touch ? 3 : 1)
            for (step = i2c ? 11 : os > 3 ? 5 : pad ? 3 : touch ? 2 : 1,
                 at = (pad || i2c || touch ? os + lost : 1) + sweep_part * step;
                 errors < before + 8; at += step * sweep_parts) {
                int cut;
                for (after = 0; after < 2; ++after) {
                    world(systems[os][0], systems[os][1], maker);
                    if (operation == SETUP_UNINSTALL) {
                        run(SETUP_INSTALL, SETUP_INTERACTIVE);
                        next_start();
                    }
                    cut = cut_run(operation, at, lost);
                    /* The last cut comes after the end of the run. */
                    if (!cut && !lost)
                        break;
                    next_start();
                    CHECK(mouse_starts() && (early || parts_fit()));
                    run(after ? SETUP_UNINSTALL : SETUP_INSTALL, SETUP_INTERACTIVE);
                    next_start();
                    if (after ? !original(maker) : !installed()) {
                        ++errors;
                        printf("%s FAIL cut %u lost %d os %lu after %u: %s %s\n", current, at, lost,
                               systems[os][1], after, result.report, fakeinf.device[mouse].inf_path);
                    }
                    if (after)
                        continue;
                    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                    next_start();
                    if (!original(maker)) {
                        ++errors;
                        printf("%s FAIL cut %u lost %d os %lu: not given back: %s\n", current, at,
                               lost, systems[os][1], result.report);
                    }
                }
                if (!cut)
                    break;
            }
    CHECK(at > 50);
    x64 = 0;
}

/* A first run cut anywhere in the writing of its record: once that names the
 * cleared row or any device, a later unattended run leaves the row. */
static void setup_cut_left(void)
{
    unsigned at;
    int lost, cut, held = 0;
    gamepad = 1;
    for (lost = 0; lost < 2; ++lost)
        for (at = 1, cut = 1; cut; ++at) {
            int recorded;
            world(5, 0, 0);
            unpick = 1U << DEVICE_PS2;
            cut = cut_run(SETUP_INSTALL, at, lost);
            unpick = 0;
            recorded = key_there(RECORD "\\Devices") || find(RECORD "\\Left", fakeinf.device[mouse].id);
            if (!cut || (recorded && state("installed")))
                continue;
            next_start();
            run(SETUP_INSTALL, SETUP_UNATTENDED);
            if (!recorded)
                continue;
            CHECK(result.code == EXIT_RESTART || result.code == EXIT_DONE ||
                  (find(RECORD, "Choosing") && result.code == EXIT_REFUSED));
            ++held;
            if (has_filter("RDCPS2")) {
                printf("%s FAIL cut %u lost %d: the mouse cleared in the window is taken\n", current, at, lost);
                ++errors;
                break;
            }
        }
    CHECK(held > 2);
}

/* Windows takes the packages without a question, also before a first
 * installation: an unattended run can then go on. */
static void signed_packages(void)
{
    unsigned i;
    for (i = 0; i < FAKEINF_CATALOGS; ++i)
        fakeinf.catalog[i].trust = FAKEINF_WHQL;
}

/* Two rows cleared, a first run cut anywhere: once anything of its record is
 * on the disk, an unattended run takes neither. What it could not learn it
 * leaves to an attended run. */
static void setup_cut_choice(void)
{
    unsigned at;
    int lost, cut, held = 0, served = 0;
    gamepad = pad = 1;
    for (lost = 0; lost < 2; ++lost)
        for (at = 1, cut = 1; cut; ++at) {
            int recorded;
            world(5, 1, 0);
            signed_packages();
            unpick = (1U << DEVICE_PS2) | (1U << DEVICE_USB_PAD);
            cut = cut_run(SETUP_INSTALL, at, lost);
            unpick = 0;
            recorded = key_there(RECORD);
            if (!cut || !recorded || state("installed"))
                continue;
            next_start();
            /* A listing changes nothing of it. */
            run(SETUP_UNINSTALL, SETUP_PREVIEW);
            CHECK(key_there(RECORD));
            run(SETUP_INSTALL, SETUP_UNATTENDED);
            ++held;
            served += result.code == EXIT_DONE || result.code == EXIT_RESTART;
            if (has_filter("RDCPS2") || runs(padusb, "RDCUPAD")) {
                printf("%s FAIL cut %u lost %d: a row cleared in the window is taken\n",
                       current, at, lost);
                ++errors;
                break;
            }
            /* The window asks again, and its answer holds. */
            next_start();
            pick = 1U << DEVICE_USB_PAD;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            pick = 0;
            CHECK(runs(padusb, "RDCUPAD") && !find(RECORD, "Choosing"));
        }
    /* Some of the unattended runs went on and installed the rest. */
    CHECK(held > 4 && served > 0);
    gamepad = pad = 0;
}

/* The same for a mouse an earlier run recorded and did not come to bind,
 * cleared in the window of the next run and that one cut. */
static void setup_cut_recorded(void)
{
    unsigned at, bind = 0, k;
    int lost, cut = 1, held = 0, ahead = 0;
    pad = 1;                            /* a second row, which stays */
    world(5, 1, 0);
    signed_packages();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    for (k = 1; k <= fakeinf.traced && !bind; ++k)
        if (!strcmp(fakeinf.trace[k - 1], "DIF_INSTALLDEVICE"))
            bind = k;
    CHECK(bind);
    for (lost = 0; lost < 2; ++lost)
    for (at = 1, cut = 1; cut && !errors; ++at) {
        world(5, 1, 0);
        signed_packages();
        CHECK(cut_run(SETUP_INSTALL, bind, 0));
        next_start();
        unpick = 1U << DEVICE_PS2;
        cut = cut_run(SETUP_INSTALL, at, lost);
        unpick = 0;
        if (!cut || (!find(RECORD, "Choosing") &&
                     !find(RECORD "\\Left", fakeinf.device[mouse].id)))
            continue;
        next_start();
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        ++held;
        ahead += lost && !find(RECORD "\\Left", fakeinf.device[mouse].id);
        CHECK(!has_filter("RDCPS2"));
    }
    /* Where what was not flushed is lost, the mark is on the disk before the
     * list changes: there is a cut that leaves the mark alone. */
    CHECK(held > 2 && ahead > 0);
    pad = 0;
}

/* A first installation that fails and is taken back keeps what was left out:
 * no unattended run installs it. */
static void setup_left_rolled_back(void)
{
    gamepad = 1;
    world(5, 1, 0);
    signed_packages();
    fakeinf.device[padusb].bind_fails = 1;
    unpick = 1U << DEVICE_PS2;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    unpick = 0;
    CHECK(result.code == EXIT_FAILED && !has_filter("RDCPS2") && !state("installing"));
    CHECK(find(RECORD "\\Left", fakeinf.device[mouse].id));
    fakeinf.device[padusb].bind_fails = 0;
    next_start();
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(runs(padusb, "RDCUPAD") && !has_filter("RDCPS2"));
    gamepad = 0;
}

/* The pointer a controller shows: its refusal is the user's, and a trust error
 * of a package Windows takes without a question is not. */
static void setup_child_refused(void)
{
    unsigned at = 0, i, n, installs;
    int asked;
    pad = 1;
    for (asked = 0; asked < 2; ++asked) {
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        for (i = 1, n = 0, at = 0; i <= fakeinf.traced; ++i)
            if (!strcmp(fakeinf.trace[i - 1], "DIF_INSTALLDEVICE") && ++n == 3)
                at = i;
        CHECK(at);
        world(5, 1, 0);
        fakeinf.fault_at = at;
        fakeinf.fault_error = 0x800B0109UL;
        fakeinf.policy_machine = asked;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        fakeinf.policy_machine = 0;
        CHECK(!strstr(result.report, "did not get your permission") == !asked);
        installs = fakeinf.device[child].installs;
        next_start();
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK((fakeinf.device[child].installs == installs) == !!asked);
        if (asked) {
            next_start();
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(fakeinf.device[child].installs > installs &&
                  !find(RECORD "\\Left", fakeinf.device[child].id));
        }
    }
    /* Cut with the pointer recorded and not bound, then refused when asked
     * again: no unattended run tries it. The first turn finds that call. */
    for (i = 0, at = 0; i < 2; ++i) {
        unsigned k, cut_at_bind;
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        for (k = 1, n = 0, cut_at_bind = 0; k <= fakeinf.traced; ++k)
            if (!strcmp(fakeinf.trace[k - 1], "DIF_INSTALLDEVICE") && ++n == 3)
                cut_at_bind = k;
        world(5, 1, 0);
        CHECK(cut_run(SETUP_INSTALL, cut_at_bind, 0));
        next_start();
        fakeinf.fault_at = i ? at : 0;
        fakeinf.fault_error = 0x800B0109UL;
        fakeinf.policy_machine = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        fakeinf.policy_machine = 0;
        for (k = 1; !i && k <= fakeinf.traced; ++k)
            if (!strcmp(fakeinf.trace[k - 1], "DIF_INSTALLDEVICE"))
                at = k;
    }
    CHECK(at && strstr(result.report, "did not get your permission"));
    installs = fakeinf.device[child].installs;
    next_start();
    signed_packages();
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_DONE || result.code == EXIT_RESTART);
    CHECK(fakeinf.device[child].installs == installs);
    pad = 0;
}

/* What the user refused is never installed unasked: at a first installation
 * that is taken back, for a device a cut run had recorded, and behind a
 * controller. */
/* Installed, then the mouse runs another driver again: Windows' own after an
 * upgrade of Windows, or a maker's with its filter. The next run binds ours
 * again. */
static void maker_driver(void);
static void other_driver(int maker)
{
    world(5, 1, !maker);
    if (maker)
        fakeinf.next_oem = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    if (maker)
        maker_driver();
    else {
        fakeinf_driver_key(mouse, "msmouse.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Microsoft");
        fakeinf.device[mouse].upper_len = 0;
        strcpy(fakeinf.device[mouse].service, "i8042prt");
    }
}

static void refuse_at(unsigned at)
{
    fakeinf.fault_at = at;
    fakeinf.fault_error = 0x800B0109UL;
    fakeinf.policy_machine = at != 0;
}

/* Refused there. The driver from before was never replaced, so it is not
 * installed again: only its filters come back. A cut at any call from the
 * refusal to the end of the run leaves the mouse on that driver, and what the
 * cut left out is put right by the runs after it. */
static void refused_rebind(int maker)
{
    const char *inf = maker ? "oem0.inf" : "msmouse.inf";
    unsigned first, last, at, installs, bare = 0, back = 0;
    int lost;
    other_driver(maker);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    first = fakeinf_trace_find("DIF_INSTALLDEVICE", 1);
    CHECK(first);
    /* The run that is not cut. */
    other_driver(maker);
    refuse_at(first);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    refuse_at(0);
    last = fakeinf.traced;
    CHECK(last > first && !fakeinf_trace_find("DIF_INSTALLDEVICE", first + 1));
    CHECK(!strcmp(fakeinf.device[mouse].inf_path, inf) && has_filter("MakTP") == maker);
    signed_packages();
    next_start();
    installs = fakeinf.device[mouse].installs;
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(fakeinf.device[mouse].installs == installs);
    for (lost = 0; lost < 4; ++lost) {
        int kept_before = 0;
        for (at = first + 1; at <= last && !errors; ++at) {
            int kept_now, whole;
            other_driver(maker);
            refuse_at(first);
            CHECK(cut_run(SETUP_INSTALL, at, lost));
            refuse_at(0);
            next_start();
            CHECK(mouse_starts() && !strcmp(fakeinf.device[mouse].inf_path, inf) && !has_filter("RDCPS2"));
            /* The refusal is on the disk before anything of the driver goes
             * back, and stays there. */
            kept_now = find(RECORD "\\Left", fakeinf.device[mouse].id) != NULL;
            whole = has_filter("MakTP") == maker;
            CHECK(kept_now || !kept_before);
            CHECK(kept_now || !maker || !whole || (lost & 2));
            kept_before = kept_now;
            bare += kept_now && !whole;
            back += kept_now && whole;
            signed_packages();
            installs = fakeinf.device[mouse].installs;
            run(SETUP_INSTALL, SETUP_UNATTENDED);
            CHECK(!kept_now || (fakeinf.device[mouse].installs == installs && !has_filter("RDCPS2")));
            next_start();
            CHECK(mouse_starts());
            /* The removal gives the maker's driver from before Setup back, or
             * leaves the one that came later, each with its filter. */
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            next_start();
            CHECK(mouse_starts() && !strcmp(fakeinf.device[mouse].inf_path, "oem0.inf") && !has_filter("RDCPS2") &&
                  has_filter("MakTP") && state(NULL));
            if (errors)
                printf("maker %d lost %d cut at %u of %u to %u\n", maker, lost, at, first, last);
        }
    }
    CHECK(back && (!maker || bare));
}

/* The same for a recorded controller that another driver serves again. */
static void refused_controller(void)
{
    unsigned first = 0, installs, i;
    i2c = 1;
    for (i = 0; i < 2; ++i) {           /* the first turn finds the call */
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        fakeinf_driver_key(bus, NULL, NULL, NULL, NULL, NULL);
        fakeinf.device[bus].service[0] = 0;
        fakeinf.fault_at = first;
        fakeinf.fault_error = 0x800B0109UL;
        fakeinf.policy_machine = i;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        fakeinf.policy_machine = 0;
        if (!i)
            first = fakeinf_trace_find("DIF_INSTALLDEVICE", 1);
    }
    CHECK(first && strstr(result.report, "did not get your permission"));
    CHECK(find(RECORD "\\Left", fakeinf.device[bus].id));
    next_start();
    signed_packages();
    installs = fakeinf.device[bus].installs;
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(fakeinf.device[bus].installs == installs);
    i2c = 0;
}

static void setup_refusals(void)
{
    unsigned at, k, n, i;
    int recorded;
    refused_rebind(0);
    refused_rebind(1);
    refused_controller();
    for (recorded = 0; recorded < 2; ++recorded) {
        unsigned first = 0, again = 0;
        for (i = 0; i < 2; ++i) {       /* the first turn finds the calls */
            world(5, 1, 0);
            if (i && recorded) {
                CHECK(cut_run(SETUP_INSTALL, first, 0));
                next_start();
            }
            fakeinf.fault_at = i ? (recorded ? again : first) : 0;
            fakeinf.fault_error = 0x800B0109UL;
            fakeinf.policy_machine = 1;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            fakeinf.fault_at = 0;
            fakeinf.policy_machine = 0;
            if (!i) {
                first = again = fakeinf_trace_find("DIF_INSTALLDEVICE", 1);
                if (recorded) {         /* the call of the run after the cut */
                    world(5, 1, 0);
                    CHECK(cut_run(SETUP_INSTALL, first, 0));
                    next_start();
                    run(SETUP_INSTALL, SETUP_INTERACTIVE);
                    again = fakeinf_trace_find("DIF_INSTALLDEVICE", 1);
                }
            }
        }
        CHECK(first && again && strstr(result.report, "did not get your permission"));
        CHECK(!has_filter("RDCPS2") && find(RECORD "\\Left", fakeinf.device[mouse].id));
        next_start();
        signed_packages();
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(!has_filter("RDCPS2"));
    }
    /* A child, at a first installation where nothing else stays. */
    pad = 1;
    for (i = 0, at = 0; i < 2; ++i) {
        world(5, 1, 0);
        fakeinf.fault_at = i ? at : 0;
        fakeinf.fault_error = 0x800B0109UL;
        fakeinf.policy_machine = 1;
        unpick = 1U << DEVICE_PS2;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        unpick = 0;
        fakeinf.fault_at = 0;
        fakeinf.policy_machine = 0;
        for (k = 1, n = 0; !i && k <= fakeinf.traced; ++k)
            if (!strcmp(fakeinf.trace[k - 1], "DIF_INSTALLDEVICE") && ++n == 2)
                at = k;
    }
    CHECK(at && find(RECORD "\\Left", fakeinf.device[child].id));
    {
        unsigned installs = fakeinf.device[child].installs;
        next_start();
        signed_packages();
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(fakeinf.device[child].installs == installs);
    }
    pad = 0;
}

/* The node of an untried panel that had no driver goes only with a removal,
 * and only where its keys held nothing before. */
static void setup_untried_keys(void)
{
    static const unsigned long systems[][3] = { { 5, 1, 0 }, { 6, 1, 1 } };
    unsigned i, removals;
    int how;
    untried_there = 1;
    for (i = 0; i < 2; ++i)
        for (how = 0; how < 7; ++how) {
            x64 = systems[i][2] != 0;
            world(systems[i][0], systems[i][1], 0);
            fakeinf.device[utry].hardware_values = how == 0;
            args.untried_touch = 1;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(runs(utry, "RDCTOUCH"));
            args.untried_touch = 0;
            next_start();
            removals = fakeinf.device[utry].removals;
            if (how == 0) {             /* values there before: it stays */
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                CHECK(fakeinf.device[utry].removals == removals && !runs(utry, "RDCTOUCH") &&
                      result.code == EXIT_RESTART);
            } else if (how == 1) {      /* /restore, then the removal */
                fakeinf.device[utry].problem = 10;
                args.restore = 1;
                run(SETUP_INSTALL, SETUP_INTERACTIVE);
                args.restore = 0;
                fakeinf.device[utry].problem = 0;
                CHECK(fakeinf.device[utry].removals == removals && !runs(utry, "RDCTOUCH"));
                next_start();
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                CHECK(fakeinf.device[utry].removals == removals + 1);
            } else if (how == 6) {      /* disabled in a hardware profile */
                char path[256];
                sprintf(path, "SYSTEM\\CurrentControlSet\\Hardware Profiles\\0001\\"
                        "System\\CurrentControlSet\\Enum\\%s", fakeinf.device[utry].id);
                add(path, "CSConfigFlags");
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                CHECK(fakeinf.device[utry].removals == removals && !runs(utry, "RDCTOUCH") &&
                      result.code == EXIT_RESTART);
            } else if (how >= 4) {      /* something written there since */
                if (how == 4)
                    fakeinf.device[utry].hardware_values = 1;
                else
                    fakeinf.device[utry].driver_values = 1;
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                CHECK(fakeinf.device[utry].removals == removals && !runs(utry, "RDCTOUCH") &&
                      result.code == EXIT_RESTART);
            } else {
                /* The null driver fails: nothing is removed, and a later run
                 * can try again. The first turn finds that call. */
                unsigned at = 0, k;
                int turn;
                for (turn = 0; turn < 2; ++turn) {
                    world(systems[i][0], systems[i][1], 0);
                    fakeinf.device[utry].hardware_values = how == 3;
                    args.untried_touch = 1;
                    run(SETUP_INSTALL, SETUP_INTERACTIVE);
                    args.untried_touch = 0;
                    next_start();
                    removals = fakeinf.device[utry].removals;
                    fakeinf.device[utry].problem = how == 2 ? 10 : 0;
                    args.restore = how == 2;
                    fakeinf.fault_at = turn ? at : 0;
                    fakeinf.fault_error = ERROR_ACCESS_DENIED;
                    run(how == 2 ? SETUP_INSTALL : SETUP_UNINSTALL, SETUP_INTERACTIVE);
                    fakeinf.fault_at = 0;
                    args.restore = 0;
                    for (k = 1; !turn && k <= fakeinf.traced; ++k)
                        if (!strcmp(fakeinf.trace[k - 1], i ? "DiInstallDevice" : "DIF_INSTALLDEVICE"))
                            at = k;
                }
                CHECK(at && fakeinf.device[utry].removals == removals && result.code == EXIT_FAILED);
                args.restore = how == 2;
                run(how == 2 ? SETUP_INSTALL : SETUP_UNINSTALL, SETUP_INTERACTIVE);
                args.restore = 0;
                CHECK(fakeinf.device[utry].removals == removals && !runs(utry, "RDCTOUCH"));
            }
        }
    x64 = 0;
    untried_there = 0;
}

/* The image of an installed driver is replaced: Windows can load it at any
 * start after that. */
static void setup_cut_upgrade(void)
{
    unsigned at;
    int lost, cut, before = errors;
    x64 = 1;
    for (lost = 0; lost < 8; ++lost)
        for (kept = lost >> 2, at = 1; errors < before + 8; ++at) {
            world(6, 1, 0);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            put_package("2.0.0.0", "driver two");
            cut = cut_run(SETUP_INSTALL, at, lost & 3);
            next_start();
            CHECK(mouse_starts());
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            CHECK(mouse_starts());
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            if (!installed() || strcmp(fakeinf.device[mouse].driver_version, "2.0.0.0") || published() != 1) {
                ++errors;
                printf("%s FAIL cut %u lost %d: %s\n", current, at, lost, result.report);
            }
            if (!cut)
                break;
        }
    x64 = kept = 0;
}

static void setup_cut_install(void) { cuts(SETUP_INSTALL, 0); }
static void setup_cut_remove(void) { cuts(SETUP_UNINSTALL, 0); }
static void setup_cut_maker(void)
{
    cuts(SETUP_INSTALL, 1);
    cuts(SETUP_UNINSTALL, 1);
}

/* A failed call leaves a mouse that starts, and the next run finishes. */
/* Everything went but the I2C bus driver, with its package and controller. */
static int all_but_bus(void)
{
    const struct fakeinf_device *d = &fakeinf.device[mouse];
    return smbus_is(0) && touch_is(0) && programs_are(0) && state(NULL) && published() == 1 &&
           runs(bus, "plati2c") && find(SERVICE "plati2c", "ImagePath") &&
           GetFileAttributesA(image[I2C]) != (DWORD)-1 &&
           !key_there(SERVICE "RDCHIDI") && GetFileAttributesA(image[HIDI]) == (DWORD)-1 &&
           !key_there(SERVICE "RDCPS2") && GetFileAttributesA(image[PS2]) == (DWORD)-1 &&
           !strcmp(d->inf_path, "msmouse.inf") && !d->upper_len && !d->lower_len;
}

static unsigned fault_part;             /* which calls of every I2C_PARTS */
#define I2C_PARTS 8u                    /* parts that run side by side */

static void faults(void)
{
    unsigned at, calls;
    int unread;                         /* a service could not say whether it asks for the bus */
    const char *failed;
    int remove, before = errors;
    for (remove = 0; remove < 3; ++remove)
        /* at 0 counts the calls of a run without a fault. */
        for (at = calls = 0; at <= calls && errors < before + 8;
             at += !at ? 1 + fault_part : i2c ? I2C_PARTS : pad ? 5 : 1) {
            world(5, 1, 0);
            if (remove) {
                run(SETUP_INSTALL, SETUP_INTERACTIVE);
                next_start();
            }
            fakeinf.fault_at = at;
            fakeinf.fault_error = ERROR_ACCESS_DENIED;
            args.request.operation = remove ? SETUP_UNINSTALL : SETUP_INSTALL;
            fakeinf.ordinal = fakeinf.traced = opened = 0;
            fakeinf.hook = tick;
            used_named = 0;
            inf_setup_run(&r, &args, &ui, &result);
            unread = remove && at && used_named && !strcmp(fakeinf.trace[at - 1], "RegOpenKeyExA");
            if (!at)
                calls = fakeinf.ordinal;
            fakeinf.fault_at = 0;
            failed = at ? fakeinf.trace[at - 1] : "";
            /* Windows keeps a package that a device uses: so stays the rest. */
            if (remove && !strcmp(failed, "SetupUninstallOEMInfA"))
                CHECK(find(SERVICE "RDCPS2", "ImagePath") && !marked(PS2) && state("removing"));
            CHECK(mouse_starts());
            next_start();
            if (remove < 2) {
                run(SETUP_INSTALL, SETUP_INTERACTIVE);
                CHECK(installed());
                next_start();
            }
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            next_start();
            if (unread ? !all_but_bus() : !original(0)) {
                ++errors;
                printf("%s FAIL fault %u remove %d: %s: %s\n", current, at, remove, failed, result.report);
            }
        }
}

static void setup_fault(void) { faults(); }
/* A removal that cannot open an entry of a key it lists, Windows' critical
 * devices among them, does not take the entry for somebody else's. */
static void setup_listed(void)
{
    static unsigned at[64];
    unsigned i, n = 0;
    pad = 1;
    for (i = 0; i <= n; ++i) {
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        fakeinf.fault_at = i ? at[i - 1] : 0;
        fakeinf.fault_error = ERROR_ACCESS_DENIED;
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        if (!i) {
            unsigned k;
            for (k = 1; k < fakeinf.traced && n < 64; ++k)
                if (!strcmp(fakeinf.trace[k - 1], "RegEnumKeyA") && !strcmp(fakeinf.trace[k], "RegOpenKeyExA"))
                    at[n++] = k + 1;
            CHECK(n && n < 64);
        }
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
    }
    pad = 0;
}

static void setup_fault_smbus(void)
{
    pad = 1;
    faults();
    pad = 0;
}

/* A pad that also answers on the SMBus: its function and the child it makes
 * are bound in the same run, and both go again. */
static void setup_smbus(void)
{
    static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 6, 0 }, { 6, 1 } };
    unsigned i;
    for (i = 0; i < 10; ++i) {
        pad = i < 4 || i > 7 ? 1 : 5;
        x64 = i > 7;
        world(systems[i > 7 ? i - 6 : i % 4][0], systems[i > 7 ? i - 6 : i % 4][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && installed() && asked == 1 && published() == 3);
        next_start();
        CHECK(installed() && mouse_starts());
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_DONE && installed() && published() == 3);
        /* An INF of Windows' own that comes back asks nothing. */
        run(SETUP_UNINSTALL, i & 1 ? SETUP_UNATTENDED : SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART);
        /* Windows is not told to look for a driver for the function. */
        CHECK(fakeinf.device[smbus].exists && !fakeinf.device[smbus].removals);
        next_start();
        CHECK(original(0));
    }
    pad = x64 = 0;
}

/* No child: the function goes back and only the mouse's driver stays. A
 * function in use, or a mouse without a pad's ID: nothing is tried. */
static void setup_smbus_none(void)
{
    for (pad = 2; pad < 5; ++pad) {
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && published() == 1);
        CHECK(!fakeinf.device[smbus].installs == (pad != 2) && !result.report[0] == (pad != 2));
        next_start();
        CHECK(installed());
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
    }
    pad = 0;
}

/* A HID device on an I2C controller: the bus driver, the device and its
 * keyboard and pointer in one run, and all of it goes again. Another
 * installation's bus driver is used where it runs and never touched. */
/* The null driver request of the next run fails with this error. */
static DWORD null_error;
static void refuse_null(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (!strcmp(what, "bind:none")) {
        fakeinf.fault_at = ordinal;
        fakeinf.fault_error = null_error;
    }
}

/* After the null driver the flags of its node cannot be read, or written. */
static const char *refused_flags;
static void refuse_flags(unsigned ordinal, const char *what)
{
    static int bound;
    tick(ordinal, what);
    if (!strcmp(what, "bind:none"))
        bound = 1;
    else if (bound && !strcmp(what, refused_flags)) {
        bound = 0;
        fakeinf.fault_at = ordinal;
        fakeinf.fault_error = ERROR_ACCESS_DENIED;
    }
}

static void setup_i2c(void)
{
    static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 6, 1 } };
    unsigned i, j;
    for (i = 0; i < 8; ++i) {
        i2c = i < 3 || i > 5 ? 1 : 3;
        x64 = i > 5;
        world(systems[i > 5 ? 2 : i % 3][0], i == 7 ? 0 : systems[i > 5 ? 2 : i % 3][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && installed() && asked == 1);
        CHECK(published() == (i2c == 1 ? 5U : 4U) && !result.report[0]);
        /* XP would ask for its driver. Beside another installation's bus
         * driver it is not ours to settle. */
        CHECK(fakeinf.device[firmware].installs == (i2c == 1 ? 1U : 0U));
        next_start();
        CHECK(installed() && mouse_starts());
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_DONE && installed());
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && !fakeinf.device[bus].removals);
        /* The other installation's driver goes on showing its device, which
         * Windows would ask about if it were found anew. */
        CHECK(!fakeinf.device[firmware - 3].removals == (i2c == 3));
        next_start();
        CHECK(original(0));
        /* The entry the removal left is marked to be set up again. */
        if (i2c == 1) {
            fakeinf.device[firmware].config = 0x21;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(installed() && fakeinf.device[firmware].config == 1);
            /* Windows XP's refusal of a node a removal left takes the mark
             * away too; another failure keeps it. */
            for (j = 0; j < 2; ++j) {
                /* A fresh machine: the fake holds only so many INFs. */
                world(systems[i > 5 ? 2 : i % 3][0], i == 7 ? 0 : systems[i > 5 ? 2 : i % 3][1], 0);
                run(SETUP_INSTALL, SETUP_INTERACTIVE);
                next_start();
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                next_start();
                fakeinf.device[firmware].config = 0x21;
                null_error = j ? ERROR_ACCESS_DENIED : 0xE0000219UL;
                fakeinf.hook = refuse_null;
                run(SETUP_INSTALL, SETUP_INTERACTIVE);
                fakeinf.hook = tick;
                fakeinf.fault_at = 0;
                CHECK(installed() && fakeinf.device[firmware].config == (j ? 0x21U : 1U));
            }
            /* Flags that cannot be read or written leave the mark, and the
             * log says so. */
            for (j = 0; i == 1 && j < 2; ++j) {
                world(5, 1, 0);
                run(SETUP_INSTALL, SETUP_INTERACTIVE);
                next_start();
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                next_start();
                fakeinf.device[firmware].config = 0x21;
                refused_flags = j ? "SetupDiSetDeviceRegistryPropertyA" :
                                    "SetupDiGetDeviceRegistryPropertyA";
                flag_errors = 0;
                fakeinf.hook = refuse_flags;
                run(SETUP_INSTALL, SETUP_INTERACTIVE);
                fakeinf.hook = tick;
                fakeinf.fault_at = 0;
                CHECK(installed() && fakeinf.device[firmware].config == 0x21 && flag_errors == 1);
            }
        }
    }
    x64 = 0;
    /* A notebook without a PS/2 pointer. */
    i2c = 1;
    world(5, 1, 0);
    fakeinf.device[mouse].present = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && bus_is(1) && state("installed") && published() == 4);
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(bus_is(0) && state(NULL) && !published());
    /* Another installation's bus driver is there: the packages for its
     * devices are checked all the same. */
    i2c = 3;
    world(5, 1, 0);
    fakeinf.device[mouse].present = 0;
    for (i = 0; strcmp(fakeinf.catalog[i].name, "rdchidi.cat"); ++i)
        ;
    fakeinf.catalog[i].trust = FAKEINF_UNTRUSTED;
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT && state(NULL));
    CHECK(GetFileAttributesA(image[HIDI]) == (DWORD)-1);
    /* The controller's maker installs a driver after an interruption. */
    i2c = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    find(RECORD, "State")->size = sizeof("installing");
    strcpy((char *)find(RECORD, "State")->data, "installing");
    fakeinf_driver_key(bus, "msmouse.inf", "Other", I2C_ID, "1.0.0.0", "Other");
    strcpy(fakeinf.device[bus].service, "Other");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && !strcmp(fakeinf.device[bus].service, "Other"));
    fakeinf_driver_key(bus, "chipset.inf", "Install", I2C_ID, "1.0.0.0", "PLAT");
    strcpy(fakeinf.device[bus].service, "plati2c");
    find(RECORD, "State")->size = sizeof("installing");
    strcpy((char *)find(RECORD, "State")->data, "installing");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!strcmp(fakeinf.device[bus].inf_path, "chipset.inf"));
    /* Nor does the removal take the driver from under it. */
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(state(NULL) && key_there(SERVICE "plati2c") && !marked(I2C));
    next_start();
    CHECK(GetFileAttributesA(image[I2C]) != (DWORD)-1);
    i2c = 0;
}

/* The bus driver finds nothing, does not know the controller, or belongs to
 * another installation: the mouse's driver is installed all the same. */
static void refuse_withdrawal(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (!strcmp(what, "SetupUninstallOEMInfA"))
        fakeinf.fault_at = ordinal;
}

static void setup_i2c_none(void)
{
    static const int modes[] = { 2, 4, 5 };
    unsigned i;
    /* The packages nothing needs cannot be withdrawn: the drivers are in,
     * and the work is not said to be done until a later run withdraws them. */
    i2c = 2;
    world(5, 1, 0);
    fakeinf.device[mouse].present = 0;
    fakeinf.hook = refuse_withdrawal;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.reason == REASON_EVIDENCE && !result.restart && strstr(result.report, "A driver package stays") && state("installed"));
    fakeinf.hook = tick;
    fakeinf.fault_at = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && !published() && state("installed"));
    for (i = 0; i < 3; ++i) {
        i2c = modes[i];
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && published() == 1);
        CHECK(!fakeinf.device[bus].installs == (i2c != 2) && !result.report[0]);
        next_start();
        CHECK(installed());
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
    }
    i2c = 0;
}

/* The other installation's INF is byte for byte ours: it stays, with its
 * driver and its file. */
static void setup_i2c_same(void)
{
    char path[MAX_PATH];
    i2c = 3;
    same_inf = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed() && published() == 4);
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && installed());
    CHECK(shown(DEVICE_I2C) && shown(DEVICE_I2C)->found);
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    sprintf(path, "%s\\Inf\\oem20.inf", base);
    CHECK(original(0) && GetFileAttributesA(path) != (DWORD)-1);
    i2c = same_inf = 0;
}

/* Something that is not ours came to use the bus Setup installed: another
 * driver on a device it made, a service that asks for it, the platform's
 * HID driver put in by hand, or another installer's controller. The removal
 * leaves the bus, says so, and takes the rest of ours. */
static void setup_i2c_used(void)
{
    char path[MAX_PATH];
    unsigned i, k, other = 0;
    struct value *v;
    for (i = 0; i < 5; ++i) {
        i2c = 1;
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(installed());
        if (i == 0) {
            other = (unsigned)fakeinf_device("PLATI2C\\HID\\9", (int)bus, "PLATI2C\\HID", "", SYSTEM, 1);
            fakeinf_driver_key(other, "vendor.inf", "Install", "PLATI2C\\HID", "1.0.0.0", "Vendor");
            strcpy(fakeinf.device[other].service, "Vendor");
        } else if (i == 1) {
            v = add(SERVICE "Vendor", "DependOnService");
            v->type = REG_MULTI_SZ;
            v->size = sizeof("plati2c\0");
            memcpy(v->data, "plati2c\0", v->size);
        } else if (i == 2)
            add(SERVICE "plathidi", "ImagePath");
        else if (i == 4) {
            /* A device of the bus had another driver before ours, which the
             * removal gives back to it. */
            sprintf(path, "%s\\Inf", base);
            put_file(path, "vendor.inf", "[Version]\r\nProvider=Vendor\r\n");
            for (k = 0; k < live.count; ++k)
                if (!_stricmp(live.value[k].name, "Instance") &&
                    !_stricmp((char *)live.value[k].data, "PLATI2C\\HID\\1"))
                    break;
            CHECK(k < live.count);
            strcpy(path, live.value[k].path);
            v = add(path, "Inf");
            v->type = REG_SZ;
            v->size = sizeof("vendor.inf");
            memcpy(v->data, "vendor.inf", v->size);
            v = add(path, "Unbound");
            v->type = REG_DWORD;
            v->size = 4;
            memset(v->data, 0, 4);
        } else {
            other = (unsigned)fakeinf_device("PCI\\VEN_1234&DEV_0002\\1", -1, "PCI\\VEN_1234&DEV_0002", "", SYSTEM, 1);
            fakeinf_driver_key(other, "chipset.inf", "Install", "PCI\\VEN_1234&DEV_0002", "1.0.0.0", "PLAT");
            strcpy(fakeinf.device[other].service, "plati2c");
        }
        used_named = 0;
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && used_named);
        CHECK(key_there(SERVICE "plati2c") && GetFileAttributesA(image[I2C]) != (DWORD)-1);
        /* What uses it can only run where our controller keeps the driver. */
        if (i != 3)
            CHECK(!strcmp(fakeinf.device[bus].service, "plati2c") && published() >= 1);
        else
            CHECK(!strcmp(fakeinf.device[other].service, "plati2c") &&
                  strcmp(fakeinf.device[bus].service, "plati2c"));
        next_start();
        /* Our own driver was in use until this start. */
        CHECK(!key_there(SERVICE "RDCHIDI") && GetFileAttributesA(image[HIDI]) == (DWORD)-1);
        CHECK(key_there(SERVICE "plati2c") && GetFileAttributesA(image[I2C]) != (DWORD)-1);
        /* Ours goes, at the restart where it was loaded. */
        CHECK(!key_there(SERVICE "RDCHIDI") && GetFileAttributesA(image[HIDI]) == (DWORD)-1);
    }
    /* A device of the bus on our driver whose driver key turns unreadable
     * after the first scan may be another's: the removal stops. The second
     * open of its key is the bus walk's. */
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(installed());
    other = (unsigned)fakeinf_device("PLATI2C\\HID\\9", (int)bus, "PLATI2C\\HID", "", SYSTEM, 1);
    fakeinf_driver_key(other, "vendor.inf", "Install", "PLATI2C\\HID", "1.0.0.0", "Vendor");
    strcpy(fakeinf.device[other].service, "RDCHIDI");
    fakeinf.device[other].key_closed = 2;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && result.reason == REASON_EVIDENCE);
    CHECK(key_there(SERVICE "plati2c") && !fakeinf.device[other].key_closed);
    i2c = 0;
}

/* An input driver of another installation came to a device of our bus driver:
 * the removal leaves it the bus driver, whether it runs there already or is
 * the one that the device gets when ours goes. */
static const char hand_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=System\r\nClassGUID=" SYSTEM "\r\n"
    "Provider=PLAT\r\nDriverVer=01/01/2001,1.0.0.0\r\n"
    "[Manufacturer]\r\nPLAT=M,NTamd64\r\n[M]\r\nHID=HID_Inst,PLATI2C\\HID\r\n"
    "[M.NTamd64]\r\nHID=HID_Inst,PLATI2C\\HID\r\n"
    "[HID_Inst]\r\nX=1\r\n[HID_Inst.Services]\r\nAddService=plathidi,0x00000002,S\r\n[S]\r\nServiceType=1\r\n";

static void setup_i2c_left(void)
{
    char dir[MAX_PATH], path[MAX_PATH];
    unsigned i, hid;
    i2c = 1;
    for (i = 0; i < 4; ++i) {
        x64 = i / 2;
        world(x64 ? 6 : 5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed());
        next_start();
        hid = firmware - 3;
        sprintf(dir, "%s\\Inf", base);
        put_file(dir, "plathidi.inf", hand_inf);
        /* Not there yet: Windows makes it when it installs the driver. */
        if (i % 2) {
            add(SERVICE "plathidi", "ImagePath");
            fakeinf_driver_key(hid, "plathidi.inf", "HID_Inst", "PLATI2C\\HID", "1.0.0.0", "PLAT");
            strcpy(fakeinf.device[hid].service, "plathidi");
        }
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && state(NULL));
        next_start();
        CHECK(!strcmp(fakeinf.device[hid].service, "plathidi") && fakeinf.device[hid].present);
        CHECK(runs(bus, "plati2c") && published() == 1 && find(SERVICE "plati2c", "ImagePath") &&
              GetFileAttributesA(image[I2C]) != (DWORD)-1);
        CHECK(!key_there(SERVICE "RDCHIDI") && GetFileAttributesA(image[HIDI]) == (DWORD)-1);
        sprintf(path, "%s\\plathidi.inf", dir);
        DeleteFileA(path);
    }
    x64 = i2c = 0;
}

/* Nothing answers on the first of two controllers. The other one is still
 * known to an installed Setup, which has no packages beside it. */
static void setup_i2c_two(void)
{
    char path[MAX_PATH];
    unsigned i;
    i2c = two_buses = 1;
    world(5, 1, 0);
    /* The pad's controller comes second: nothing goes back until the run
     * after the restart. */
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && result.reason == REASON_PENDING &&
          fakeinf.device[empty_bus].driver_key);
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed() && !fakeinf.device[empty_bus].driver_key && !result.report[0]);
    for (i = 0; i < live.count; ++i)    /* the record is done with it */
        CHECK(strcmp(live.value[i].name, "Instance") ||
              strcmp((char *)live.value[i].data, fakeinf.device[empty_bus].id));
    next_start();
    sprintf(path, "%s\\none", base);
    CreateDirectoryA(path, NULL);
    strcpy(r.package_dir, path);
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0));
    i2c = two_buses = 0;
}

static unsigned hid_of(void)
{
    unsigned i;
    for (i = 0; i < kids; ++i)
        if (!strcmp(fakeinf.device[kid[i].device].id, "PLATI2C\\HID\\1"))
            return kid[i].device;
    return 0;
}

/* The keyboard and mouse of a HID device run our driver. */
static int kids_run(unsigned parent)
{
    unsigned i, n = 0;
    for (i = 0; i < kids; ++i)
        if (kid[i].parent == parent) {
            if (!runs(kid[i].device, "RDCHIDI"))
                return 0;
            ++n;
        }
    return n != 0;
}

/* More than one HID device on the I2C side: each with a keyboard or pointer
 * gets our driver whatever the others show and in whatever order. */
static void forget_empty(const char *id)
{
    unsigned i;
    for (i = live.count; i--;)
        if (strstr(live.value[i].path, "\\Empty") && !strcmp(live.value[i].name, id))
            drop(&live, i);
}

static void setup_i2c_hubs(void)
{
    static const unsigned long systems[][2] = { { 5, 1 }, { 6, 1 } };
    unsigned i;
    unsigned tried;
    int ran;
    i2c = 1;
    for (i = 0; i < 14; ++i) {
        hubs = (int)(i % 7) + 1;
        world(systems[i / 7][0], systems[i / 7][1], 0);
        if (hubs == 3 || hubs >= 6)
            CHECK(empty_bus < bus);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        ran = result.code;
        if (hubs == 7) {
            /* A controller that failed was not looked at: the packages stay,
             * and the next run finds what is on it. */
            CHECK(ran == EXIT_FAILED && GetFileAttributesA(image[HIDI]) != (DWORD)-1);
            fakeinf.device[bus].bind_fails = 0;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(result.code == EXIT_RESTART);
            next_start();
            CHECK(runs(hid_of(), "RDCHIDI") && kids_run(hid_of()));
        } else
            CHECK(ran == EXIT_RESTART);
        /* A device that showed nothing is not removed: it would be found anew. */
        if (hub && hubs != 7)
            CHECK(!fakeinf.device[hub].removals && !fakeinf.device[hub].service[0]);
        /* The packages stay for a controller that was not looked at yet. */
        if (hubs == 6)
            CHECK(GetFileAttributesA(image[HIDI]) != (DWORD)-1 && published() == 5);
        next_start();
        if (hubs == 4) {
            /* Nothing of the HID driver stays for a sensor hub alone. */
            CHECK(!key_there(SERVICE "RDCHIDI") && published() == 2 &&
                  GetFileAttributesA(image[HIDI]) == (DWORD)-1 && !fakeinf.device[hub].driver_key);
        } else if (hubs < 6) {
            CHECK(runs(bus, "plati2c") && runs(hid_of(), "RDCHIDI") && kids_run(hid_of()) &&
                  find(SERVICE "RDCHIDI", "ImagePath") && GetFileAttributesA(image[HIDI]) != (DWORD)-1);
            if (hubs == 5)
                CHECK(runs(second, "RDCHIDI") && kids_run(second));
            else
                CHECK(!runs(hub, "RDCHIDI") && !fakeinf.device[hub].driver_key);
        }
        /* A repair. It leaves alone a device that showed nothing: without a
         * driver, without a message and without another restart. */
        tried = hub ? fakeinf.device[hub].installs : 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_DONE || result.code == EXIT_RESTART);
        if (hub)
            CHECK(result.code == EXIT_DONE && !result.report[0] && fakeinf.device[hub].installs == tried &&
                  !fakeinf.device[hub].driver_key && !fakeinf.device[hub].service[0]);
        next_start();
        if (hubs == 1 || hubs == 3) {
            /* The node an earlier build left: our service and no driver. */
            strcpy(fakeinf.device[hub].service, "RDCHIDI");
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(result.code == EXIT_DONE && !result.report[0] && !fakeinf.device[hub].service[0]);
            next_start();
            /* A maker's driver on it stays. */
            strcpy(fakeinf.device[hub].service, "VENDORHUB");
            fakeinf_driver_key(hub, "oem9.inf", "Hub", "PLATI2C\\HID", "5.1.2600.0", "Vendor");
            tried = fakeinf.device[hub].installs;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(result.code == EXIT_DONE && !result.report[0] && fakeinf.device[hub].installs == tried &&
                  !strcmp(fakeinf.device[hub].service, "VENDORHUB"));
            fakeinf.device[hub].service[0] = 0;
            fakeinf.device[hub].driver_key = 0;
            next_start();
            /* And with nothing remembered about it. */
            strcpy(fakeinf.device[hub].service, "RDCHIDI");
            forget_empty(fakeinf.device[hub].id);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(!strstr(result.report, "earlier driver") && !fakeinf.device[hub].driver_key);
            next_start();
        }
        if (hubs == 4)
            CHECK(published() == 2);
        else
            CHECK(runs(hid_of(), "RDCHIDI") && kids_run(hid_of()) &&
                  (hubs != 5 || runs(second, "RDCHIDI")));
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART);
        next_start();
        CHECK(!key_there(SERVICE "RDCHIDI") && !key_there(SERVICE "plati2c") &&
              GetFileAttributesA(image[HIDI]) == (DWORD)-1 && GetFileAttributesA(image[I2C]) == (DWORD)-1 &&
              !published());
    }
    i2c = hubs = 0;
}

static void kid_quiet(unsigned device, int quiet)
{
    unsigned i;
    for (i = 0; i < kids; ++i)
        if (kid[i].device == device)
            kid[i].quiet = quiet;
}

static int pads_run(void)
{
    unsigned i;
    for (i = 0; i < 2; ++i)
        if (pad_on[i] && !(runs(pad_on[i], "RDCHIDI") && kids_run(pad_on[i])))
            return 0;
    return 1;
}

/* A controller Setup gives the bus driver after another one runs it cannot be
 * judged: it keeps it, and one more run after the restart finishes. */
static void setup_i2c_ctrls(void)
{
    static const unsigned long systems[][2] = { { 5, 1 }, { 6, 1 } };
    unsigned i;
    i2c = 1;
    for (i = 0; i < 24; ++i) {
        int how = (int)(i / 8);             /* 0 as asked, 1 run again at once, 2 removed */
        ctrls = (int)(i % 4) + 1;
        world(systems[i / 4 % 2][0], systems[i / 4 % 2][1], 0);
        CHECK(empty_bus < bus);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && result.reason == REASON_PENDING &&
              strstr(result.report, "run Setup again"));
        /* Nothing is given back while a restart is owed. */
        CHECK(fakeinf.device[bus].driver_key && fakeinf.device[empty_bus].driver_key);
        if (how == 1) {
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(result.code == EXIT_RESTART && result.reason == REASON_PENDING &&
                  fakeinf.device[bus].driver_key);
        }
        if (how != 2) {
            next_start();
            /* Windows asked about the late device and was told no, or left
             * it unfinished. */
            if (pad_on[1])
                fakeinf.device[pad_on[1]].config = i % 8 < 4 ? 0x40 : 0x400;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            /* No third run, and nothing stays on a controller with nothing. */
            CHECK((result.code == EXIT_RESTART || result.code == EXIT_DONE) &&
                  result.reason != REASON_PENDING && !strstr(result.report, "run Setup again"));
            next_start();
            CHECK(pads_run());
            CHECK(!fakeinf.device[empty_bus].driver_key == !pad_on[0]);
            CHECK(!fakeinf.device[bus].driver_key == !pad_on[1]);
            /* Later repairs ask for no restart either. */
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(result.code != EXIT_FAILED && result.reason != REASON_PENDING &&
                  !strstr(result.report, "run Setup again") && pads_run());
            next_start();
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(result.reason != REASON_PENDING && pads_run());
        }
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(!fakeinf.device[empty_bus].driver_key && !fakeinf.device[bus].driver_key &&
              !key_there(SERVICE "RDCHIDI") && !key_there(SERVICE "plati2c") && !published());
    }
    /* Without the mark the late controller does not get its driver, so that
     * no later run takes it for an empty one. */
    ctrls = 2;
    world(5, 1, 0);
    no_mark = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && !fakeinf.device[bus].driver_key);
    no_mark = 0;
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code != EXIT_FAILED);
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(pads_run());
    /* Windows asks for the restart as it binds the late controller: the run
     * after it is asked for all the same. */
    ctrls = 3;
    world(5, 1, 0);
    fakeinf.device[bus].bind_waits = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && result.reason == REASON_PENDING &&
          strstr(result.report, "run Setup again"));
    fakeinf.device[bus].bind_waits = 0;
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(pads_run());
    /* A pad that comes to a controller found empty before: the repair asks
     * for no other run, keeps the driver there, and the pad shows after the
     * next start. */
    ctrls = 3;
    world(5, 1, 0);
    kid_quiet(pad_on[0], 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(!fakeinf.device[empty_bus].driver_key);
    kid_quiet(pad_on[0], 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.reason != REASON_PENDING && fakeinf.device[empty_bus].driver_key);
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(pads_run());
    i2c = ctrls = 0;
}

/* USB touch screens: each goes from Windows' own HID driver to ours and
 * back. One on another maker's driver keeps it. */
static void setup_touch(void)
{
    static const unsigned long systems[][3] = { { 5, 1, 0 }, { 6, 0, 0 }, { 6, 1, 0 }, { 5, 2, 1 }, { 6, 1, 1 }, { 5, 0, 0 } };
    unsigned i;
    for (i = 0; i < 6; ++i) {
        touch = 2;
        early = i == 1;
        x64 = systems[i][2] != 0;
        world(systems[i][0], systems[i][1], 0);
        /* Windows 7 keeps them without the switch. */
        args.usb = systems[i][0] == 6 && systems[i][1] == 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && installed() && asked == 1 && published() == 2);
        CHECK(!result.report[0]);
        if (systems[i][0] == 5) {
            /* What Windows copied is on the disk before the device names it,
             * and it is not copied again. */
            unsigned files = fakeinf_trace_find("DIF_INSTALLDEVICEFILES", 1);
            unsigned out = files ? fakeinf_trace_find("FlushFileBuffers", files) : 0;
            CHECK(out && out < fakeinf_trace_find("DIF_INSTALLDEVICE", files + 1));
            CHECK(!fakeinf.late_copies);
            /* The second screen: the first runs our driver, so nothing is
             * copied over it. */
            CHECK(!fakeinf_trace_find("DIF_INSTALLDEVICEFILES", files + 1));
        }
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
    }
    x64 = early = 0;
    /* A volume that cannot be written out: no bind, or one that is not done,
     * and the next run makes it good. */
    for (i = 0; i < 3; ++i) {
        unsigned at, k;
        touch = 2;
        world(i == 2 ? 6 : 5, 1, 0);
        args.usb = i == 2;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        /* The flush before the touch screen's bind, and the one before the
         * record says installed, on 5.1 and 6.0. */
        k = fakeinf_trace_find("DIF_INSTALLDEVICEFILES", 1);
        at = k ? fakeinf_trace_find("FlushFileBuffers", k) : 0;
        if (i)
            for (at = 0, k = 1; k <= fakeinf.traced; ++k)
                if (!strcmp(fakeinf.trace[k - 1], "FlushFileBuffers"))
                    at = k;
        CHECK(at);
        /* The last one is behind every bind. */
        CHECK(!i || (!fakeinf_trace_find("DIF_INSTALLDEVICE", at) &&
                     !fakeinf_trace_find("DiInstallDevice", at)));
        world(i == 2 ? 6 : 5, 1, 0);
        args.usb = i == 2;
        fakeinf.fault_at = at;
        fakeinf.fault_error = ERROR_ACCESS_DENIED;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        CHECK(result.code == EXIT_FAILED && !state("installed"));
        /* Our own driver is not bound after the failed flush. */
        k = fakeinf_trace_find("DIF_INSTALLDEVICE", at);
        CHECK(i || !k || (fakeinf_trace_find("DIF_ALLOW_INSTALL", at) &&
                          fakeinf_trace_find("DIF_ALLOW_INSTALL", at) < k));
        next_start();
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed());
    }
    touch = -1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(has_filter("RDCPS2") && !strcmp(fakeinf.device[screen[0]].service, "Eeti"));
    touch = 0;
}

/* The untried ids: never taken unless asked, then installed, kept and given back. */
static void setup_untried_touch(void)
{
    static const unsigned long systems[][3] = { { 5, 1, 0 }, { 6, 1, 0 }, { 6, 1, 1 } };
    unsigned i;
    untried_there = 1;
    for (i = 0; i < 3; ++i) {
        x64 = systems[i][2] != 0;
        world(systems[i][0], systems[i][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!fakeinf.device[utry].driver_key);
        next_start();
        args.untried_touch = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(runs(utry, "RDCTOUCH") && !result.report[0]);
        next_start();
        /* A later run without the switch keeps what the record holds. */
        args.untried_touch = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(runs(utry, "RDCTOUCH"));
        next_start();
        /* /restore gives a panel that does not start back without finding it
         * anew: our package is still there for it. */
        {
            unsigned removals = fakeinf.device[utry].removals;
            fakeinf.device[utry].problem = 10;
            args.restore = 1;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            args.restore = 0;
            CHECK(fakeinf.device[utry].removals == removals && !runs(utry, "RDCTOUCH"));
            fakeinf.device[utry].problem = 0;
            next_start();
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
        }
        /* Another one that appears opens unticked, and can be ticked. */
        {
            unsigned n, rows = 0;
            unsigned more = (unsigned)fakeinf_device(UTRY_ID "\\2", -1, UTRY_ID, "USB\\Class_FF", SYSTEM, 1);
            hands_off = cancelling = 1;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            for (n = 0; n < shown_rows.count; ++n)
                if (!strcmp(shown_rows.row[n].instance, fakeinf.device[more].id)) {
                    CHECK(!shown_rows.row[n].selected && shown_rows.row[n].can_leave);
                    ++rows;
                }
            CHECK(rows == 1 && !fakeinf.device[more].driver_key);
            hands_off = cancelling = 0;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(runs(more, "RDCTOUCH"));
            next_start();
        }
        {
            unsigned removals = fakeinf.device[utry].removals;
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            /* Removed for Windows to find anew, not kept under our name. */
            CHECK(fakeinf.device[utry].removals == removals + 1);
        }
        next_start();
        CHECK(!fakeinf.device[utry].driver_key && original(0));
    }
    x64 = 0;
    /* One on its maker's driver is taken only after a question. */
    world(5, 0, 0);
    fakeinf_driver_key(utry, "eeti.inf", "HID_Inst", UTRY_ID, "5.1.2600.0", "Eeti");
    strcpy(fakeinf.device[utry].service, "Eeti");
    args.untried_touch = 1;
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT &&
          !strcmp(fakeinf.device[utry].service, "Eeti"));
    args.untried_touch = 0;
    untried_there = 0;
    /* One that shows a pen by its HID parts is not taken with the screens
     * Windows' driver serves: only when the untried ids are asked for. */
    untried_pens = 1;
    unlisted = 2;
    touch = 1;
    inf_setup_tablet = 0;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!strcmp(fakeinf.device[screen[0]].service, "HidUsb"));
    args.usb = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!strcmp(fakeinf.device[screen[0]].service, "HidUsb"));
    args.usb = 0;
    next_start();
    args.untried_touch = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(screen[0], "RDCTOUCH"));
    args.untried_touch = 0;
    untried_pens = unlisted = touch = 0;
}

/* The untried Apple trackpads: the same, by their own switch and INF. */
static void setup_untried_apple(void)
{
    static const unsigned long systems[][3] = { { 5, 1, 0 }, { 6, 1, 1 } };
    unsigned i;
    apple_there = 1;
    for (i = 0; i < 2; ++i) {
        x64 = systems[i][2] != 0;
        world(systems[i][0], systems[i][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!strcmp(fakeinf.device[apple].service, "HidUsb"));
        next_start();
        /* the touch switch is not this one */
        args.untried_touch = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!strcmp(fakeinf.device[apple].service, "HidUsb"));
        args.untried_touch = 0;
        next_start();
        args.untried_apple = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(runs(apple, "rdcutpad") && !result.report[0]);
        next_start();
        args.untried_apple = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(runs(apple, "rdcutpad"));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(!strcmp(fakeinf.device[apple].service, "HidUsb"));
    }
    x64 = 0;
    apple_there = 0;
}

/* USB touch pads: found by their touch pad collection, as the INF names no
 * device, and given the driver and Windows' own back. */
static void setup_touchpad(void)
{
    static const unsigned long systems[][3] = { { 5, 0, 0 }, { 5, 1, 0 }, { 5, 2, 0 }, { 6, 0, 0 }, { 6, 1, 0 },
                                                { 5, 2, 1 }, { 6, 0, 1 }, { 6, 1, 1 } };
    unsigned i, k;
    int hub;
    tpads = 1;
    for (i = 0; i < 8; ++i) {
        touch = i % 2 ? 2 : 1;
        early = i == 1;
        x64 = systems[i][2] != 0;
        world(systems[i][0], systems[i][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && installed() && asked == 1 && published() == 2);
        CHECK(!result.report[0] && !fakeinf.late_copies);
        CHECK(!strcmp(fakeinf.device[screen[0]].matching_id, "USB\\RDCUTPAD_PICK"));
        next_start();
        /* It is still ours although it shows no touch pad any more. */
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_DONE && installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
    }
    /* A driver that does not start leaves the pad with Windows' own, on both
     * ways to install. */
    refused = touch = 1;
    x64 = early = 0;
    for (i = 0; i < 2; ++i) {
        world(i ? 6 : 5, 1, 0);
        strcpy(fakeinf.device[screen[0]].desc, "  Vendor pad");
        rename_asked = fakeinf.device[screen[0]].desc;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        rename_asked = NULL;
        CHECK(result.code == EXIT_FAILED && !strcmp(fakeinf.device[screen[0]].service, "HidUsb"));
        /* The page and the message after it call the pad the same. */
        CHECK(strstr(plan, "\n  Vendor pad\r\n") &&
              strstr(result.report, "The driver was not installed for: Vendor pad\r\n"));
    }
    refused = 0;
    /* A pad with a keyboard on its own interface stays with Windows' own
     * driver, one with a vendor's collection does not. */
    for (i = 0; i < 2; ++i) {
        touch = 1;
        world(5, 1, 0);
        fakeinf.device[part[1]].hardware_len =
            fakeinf_multi(i ? "HID_DEVICE_UP:FF00_U:0001|HID_DEVICE" : "HID_DEVICE_UP:0001_U:0006|HID_DEVICE",
                          fakeinf.device[part[1]].hardware, sizeof(fakeinf.device[0].hardware));
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && !fakeinf.device[screen[0]].installs == !i);
    }
    /* The HID class ends a collection's list with more NULs than one and gives
     * an empty list of compatible IDs, and the pad is behind five hubs. */
    world(5, 1, 0);
    for (k = 0; k < 2; ++k) {
        fakeinf.device[part[k]].hardware_len += 2;
        fakeinf.device[part[k]].compatible_len = 2;
    }
    hub = (int)fakeinf.device[screen[0]].parent - 1;
    for (k = 0; k < 5; ++k) {
        char id[64];
        sprintf(id, "USB\\VID_05E3&PID_0608&MI_00\\8&3375F558&0&%04u", k + 1);
        hub = fakeinf_device(id, hub, "USB\\VID_05E3&PID_0608", "USB\\Class_09", "", 1);
    }
    fakeinf.device[screen[0]].parent = (unsigned)hub + 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && fakeinf.device[screen[0]].installs);
    /* A HID device whose own chain is too long to read, beside one whose
     * collections cannot be read, is no matter of a pad elsewhere. */
    world(5, 1, 0);
    hub = -1;
    for (k = 0; k < 12; ++k) {
        char id[128];
        sprintf(id, "USB\\VID_05E3&PID_0608\\%090u", k + 1);
        hub = fakeinf_device(id, hub, "USB\\VID_05E3&PID_0608", "USB\\Class_09", "", 1);
    }
    hub = fakeinf_device("HID\\VID_1209&PID_0001\\7&1&0&0000", hub, "HID_DEVICE_UP:0001_U:0006|HID_DEVICE", "", HIDCLASS, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && fakeinf.device[screen[0]].installs);
    /* A maker's driver on one of its collections keeps the pad with it, and so
     * does one that cannot be read. */
    for (i = 0; i < 2; ++i) {
        world(5, 1, 0);
        fakeinf_driver_key(part[0], i ? "" : "oem7.inf", "HidUsb", "HID_DEVICE", "5.1.2600.0", "Maker");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!fakeinf.device[screen[0]].installs);
    }
    /* Also a pad the record knows and that was given back since, by a removal
     * of ours that did not end too. */
    for (i = 0; i < 3; ++i) {
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        if (i) {
            struct value *v = find(RECORD, "State");
            v->size = (DWORD)sprintf((char *)v->data, "removing") + 1;
        }
        fakeinf_driver_key(screen[0], "input.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Microsoft");
        strcpy(fakeinf.device[screen[0]].service, "HidUsb");
        fakeinf_driver_key(part[0], i == 2 ? "" : "oem7.inf", "HidUsb", "HID_DEVICE", "5.1.2600.0", "Maker");
        fakeinf.device[part[0]].hardware_len = fakeinf_multi(PAD_PART, fakeinf.device[part[0]].hardware,
                                                             sizeof(fakeinf.device[0].hardware));
        k = fakeinf.device[screen[0]].installs;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(fakeinf.device[screen[0]].installs == k);
    }
    /* Without one the pad of such a removal is taken again after a restart. */
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    {
        struct value *v = find(RECORD, "State");
        v->size = (DWORD)sprintf((char *)v->data, "removing") + 1;
    }
    fakeinf_driver_key(screen[0], "input.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Microsoft");
    strcpy(fakeinf.device[screen[0]].service, "HidUsb");
    next_start();
    k = fakeinf.device[screen[0]].installs;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(fakeinf.device[screen[0]].installs == k + 1);
    next_start();
    CHECK(installed());
    /* An empty list with something behind its end is damaged, not empty. */
    world(5, 1, 0);
    memcpy(fakeinf.device[part[1]].compatible, "\0X\0", 4);
    fakeinf.device[part[1]].compatible_len = 4;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!fakeinf.device[screen[0]].installs);
    /* A mouse of the same class is no touch pad. */
    world(5, 1, 0);
    for (k = 0; k < 2; ++k)
        fakeinf.device[part[k]].hardware_len = fakeinf_multi(MOUSE_PART, fakeinf.device[part[k]].hardware,
                                                             sizeof(fakeinf.device[0].hardware));
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && published() == 1 && !fakeinf.device[screen[0]].installs);
    /* A maker's driver put on the pad after the record was written: Setup
     * asks as on the first day, and the removal brings that driver back. */
    for (i = 0; i < 3; ++i) {
        char dir[MAX_PATH], inf[1024];
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        if (i == 2) {
            /* The record holds an earlier version from the same INF. */
            struct value *v;
            char name[96];
            sprintf(name, RECORD "\\Devices\\000");
            for (k = 0; k < 4 && ((v = find(name, "Instance")) == NULL ||
                                  _stricmp((char *)v->data, fakeinf.device[screen[0]].id)); ++k)
                name[sizeof(RECORD "\\Devices\\00") - 1]++;
            v = find(name, "Inf");
            CHECK(v != NULL);
            if (v)
                v->size = (DWORD)sprintf((char *)v->data, "oem9.inf") + 1;
        }
        if (i) {
            struct value *v = find(RECORD, "State");
            v->size = (DWORD)sprintf((char *)v->data, "installing") + 1;
        }
        sprintf(dir, "%s\\Inf", base);
        sprintf(inf, "%s", input_inf);
        memcpy(strstr(inf, "Provider=Microsoft") + 9, "PadMaker5", 9);
        put_file(dir, "oem9.inf", inf);
        fakeinf_driver_key(screen[0], "oem9.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "PadMaker5");
        strcpy(fakeinf.device[screen[0]].service, "HidUsb");
        for (k = 0; k < 2; ++k)
            fakeinf_driver_key(part[k], "input.inf", "HidUsb", "HID_DEVICE", "5.1.2600.0", "Microsoft");
        fakeinf.device[part[0]].hardware_len = fakeinf_multi(PAD_PART, fakeinf.device[part[0]].hardware,
                                                             sizeof(fakeinf.device[0].hardware));
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT);
        asked = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(asked == 1 && strstr(plan, "This driver stops working while RDC WinHID is installed"));
        CHECK(!strcmp(fakeinf.device[screen[0]].matching_id, "USB\\RDCUTPAD_PICK"));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(!strcmp(fakeinf.device[screen[0]].inf_path, "oem9.inf"));
        sprintf(inf, "%s\\oem9.inf", dir);
        DeleteFileA(inf);
    }
    touch = tpads = 0;
}

static int left_alone(void)
{
    return !fakeinf.device[screen[0]].installs && !strcmp(fakeinf.device[screen[0]].service, "HidUsb");
}

/* USB touch screens and pens that no INF names: found by their collection,
 * given the driver and Windows' own back. */
static void setup_screens(void)
{
    static const unsigned long systems[][3] = { { 5, 0, 0 }, { 5, 1, 0 }, { 5, 2, 0 }, { 6, 0, 0 }, { 5, 2, 1 }, { 6, 0, 1 } };
    static const char *const others[] = { "HID_DEVICE_UP:0001_U:0006|HID_DEVICE", "HID_DEVICE_UP:000D_U:0005|HID_DEVICE",
                                          "HID_DEVICE_UP:FF00_U:0001|HID_DEVICE", "HID_DEVICE_UP:0001_U:0001|HID_DEVICE" };
    unsigned i;
    inf_setup_tablet = 0;
    for (i = 0; i < 6; ++i) {
        unlisted = 1 + i % 2;
        touch = i % 2 ? 2 : 1;
        early = i == 1;
        x64 = systems[i][2] != 0;
        world(systems[i][0], systems[i][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && installed() && !chosen);
        CHECK(!result.report[0] && !fakeinf.late_copies);
        CHECK(strstr(plan, "If you connect another USB touch screen later, run Setup again.") != NULL);
        CHECK(!strcmp(fakeinf.device[screen[0]].matching_id, "USB\\RDCTOUCH_PICK"));
        next_start();
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_DONE && installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
    }
    x64 = early = 0;
    touch = unlisted = 1;
    /* A driver that does not start leaves the screen with Windows' own. */
    refused = 1;
    for (i = 0; i < 2; ++i) {
        world(i ? 6 : 5, i ? 0 : 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_FAILED && !strcmp(fakeinf.device[screen[0]].service, "HidUsb"));
    }
    refused = 0;
    /* A keyboard or a touch pad on the same interface keeps the device with
     * Windows; a vendor's collection or a pointer does not. */
    for (i = 0; i < 4; ++i) {
        world(5, 1, 0);
        fakeinf.device[part[1]].hardware_len = fakeinf_multi(others[i], fakeinf.device[part[1]].hardware,
                                                             sizeof(fakeinf.device[0].hardware));
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && left_alone() == (i < 2));
    }
    /* Its maker's driver on one of the collections, or on the device. */
    world(5, 1, 0);
    fakeinf_driver_key(part[0], "oem7.inf", "HidUsb", "HID_DEVICE", "5.1.2600.0", "Maker");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && left_alone());
    world(5, 1, 0);
    fakeinf_driver_key(screen[0], "oem7.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Maker");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && !fakeinf.device[screen[0]].installs && !warned);
    touch = unlisted = 0;
}

/* Where Windows itself serves touch screens, only the user's word gives one
 * our driver. */
static void setup_screens_windows(void)
{
    static const unsigned long systems[][3] = { { 5, 1, 0 }, { 6, 0, 0 }, { 6, 1, 0 }, { 6, 1, 1 } };
    unsigned i;
    inf_setup_tablet = 0;
    touch = unlisted = 1;
    for (i = 0; i < 4; ++i) {
        inf_setup_tablet = i < 2;
        x64 = systems[i][2] != 0;
        world(systems[i][0], systems[i][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && left_alone() && chosen == 1);
        CHECK(strstr(plan, "Windows itself serves this USB touch screen."));
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(left_alone() && !chosen);
        /* On and off again, with no driver on the screen: nothing of the plan before stays. */
        world(systems[i][0], systems[i][1], 0);
        fakeinf_driver_key(screen[0], NULL, NULL, NULL, NULL, NULL);
        fakeinf.device[screen[0]].service[0] = 0;
        clicks = 2;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(chosen == 3 && !fakeinf.device[screen[0]].installs);
        /* On, off and on again: the last one counts. */
        world(systems[i][0], systems[i][1], 0);
        clicks = 3;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && installed() && chosen == 4 && !result.report[0]);
        /* It stays ours on a run without the box. */
        next_start();
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(result.code == EXIT_DONE && installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
        world(systems[i][0], systems[i][1], 0);
        args.usb = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        args.usb = 0;
        CHECK(result.code == EXIT_RESTART && installed());
        /* The user gives it back in Device Manager: that word stands. */
        next_start();
        fakeinf_driver_key(screen[0], "input.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Microsoft");
        strcpy(fakeinf.device[screen[0]].service, "HidUsb");
        fakeinf.device[part[0]].hardware_len = fakeinf_multi(SCREEN_PART, fakeinf.device[part[0]].hardware,
                                                             sizeof(fakeinf.device[0].hardware));
        fakeinf.device[screen[0]].installs = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(left_alone() && chosen == 1);
        /* The models the INF names are as the others: shown and not ticked,
         * left by an unattended run, taken with /USB and then installed. */
        unlisted = 0;
        world(systems[i][0], systems[i][1], 0);
        {
            const struct setup_device_row *row;
            run(SETUP_INSTALL, SETUP_UNATTENDED);
            CHECK(left_alone());
            world(systems[i][0], systems[i][1], 0);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            row = shown(DEVICE_USB_SCREEN);
            CHECK(left_alone() && row && row->found && !row->selected && row->can_leave && row->windows_screen);
            world(systems[i][0], systems[i][1], 0);
            args.usb = 1;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            args.usb = 0;
            CHECK(result.code == EXIT_RESTART && installed());
            next_start();
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            row = shown(DEVICE_USB_SCREEN);
            CHECK(result.code == EXIT_DONE && installed() && row && row->selected && !row->can_leave);
        }
        unlisted = 1;
    }
    /* From Windows 8 on the INF has no model: neither a box nor /USB takes a
     * screen, listed or not, and the row says why. */
    for (i = 0; i < 6; ++i) {
        const struct setup_device_row *row;
        x64 = i & 1;
        unlisted = i < 3;
        world(i % 3 == 2 ? 10 : 6, i % 3 == 0 ? 2 : i % 3 == 1 ? 3 : 0, 0);
        args.usb = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        args.usb = 0;
        row = shown(DEVICE_USB_SCREEN);
        CHECK(left_alone() && !fakeinf.device[screen[0]].installs &&
              !strstr(result.report, "USB touch screen"));
        CHECK(row && row->found && !row->can_leave && !row->windows_screen &&
              strstr(row->reason, "Windows itself serves"));
    }
    unlisted = 1;
    /* Without a question, where Windows takes the package without one. */
    x64 = 0;
    inf_setup_tablet = 1;
    for (i = 0; i < 2; ++i) {
        world(5, 0, 0);
        args.usb = (int)i;
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(result.code == EXIT_RESTART && (i ? installed() : left_alone()));
    }
    args.usb = 0;
    inf_setup_tablet = 0;
    touch = unlisted = 0;
}

/* The programs, their Start menu items, the status program at logon and the
 * Add or Remove Programs entry come and go with the drivers. */
/* The version of an installed file of the 64-bit part, 0 without one. */
static int part_version(unsigned file)
{
    char path[MAX_PATH], text_of[16];
    FILE *in;
    size_t n;
    program_at(path, (unsigned)file, elsewhere);
    in = fopen(path, "rb");
    if (!in)
        return 0;
    n = fread(text_of, 1, sizeof(text_of), in);
    fclose(in);
    return n ? text_of[n - 1] : 0;
}

/* Wherever an upgrade is cut, one inventory is that of the worker. */
static void setup_worker_pair(void)
{
    unsigned at, seen = 0;
    int cut;
    programs = x64 = 1;
    for (at = 1; !errors; ++at) {
        world(6, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        put_package("2.0.0.0", "driver two");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(part_version(6) == '1' && part_version(7) == '1' && !part_version(8));
        cut = cut_run(SETUP_INSTALL, at, 0);
        CHECK(part_version(6) == part_version(7) || part_version(6) == part_version(8));
        seen |= part_version(6) == '2' && part_version(7) == '1';
        if (!cut)
            break;
    }
    CHECK(seen && installed() && part_version(6) == '2' && part_version(7) == '2');
    /* Another program reads the 64-bit part, or the inventory: that one is
     * replaced at the next start. From the fourth turn on it cannot even be
     * read meanwhile. */
    for (at = 0; at < 8; ++at) {
        char path[MAX_PATH];
        HANDLE held;
        world(6, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        put_package("2.0.0.0", "driver two");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        program_at(path, 6 + at % 2, elsewhere);
        held = CreateFileA(path, GENERIC_READ, at < 4 ? FILE_SHARE_READ : 0, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(held != INVALID_HANDLE_VALUE);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CloseHandle(held);
        CHECK(result.code == EXIT_RESTART && state("installed"));
        CHECK(part_version(6) == (at % 2 ? '2' : '1') && part_version(7) == '1');
        CHECK(part_version(6) == part_version(7) || part_version(6) == part_version(8));
        next_start();
        CHECK(part_version(6) == '2' && part_version(7) == '2');
        run(at / 2 % 2 ? SETUP_UNINSTALL : SETUP_INSTALL, SETUP_INTERACTIVE);
        if (at / 2 % 2)
            next_start();
        CHECK(at / 2 % 2 ? original(0) : installed());
    }
    x64 = programs = 0;
}

/* The product's entries in Add/Remove Programs, under any key. */
static unsigned remove_entries(void)
{
    static const char key[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDC";
    unsigned i, n = 0;
    for (i = 0; i < live.count; ++i)
        n += !strncmp(live.value[i].path, key, sizeof(key) - 1) &&
             !strcmp(live.value[i].name, "UninstallString");
    return n;
}

static void older_entry(const char *name, const char *text_of)
{
    struct value *v = find(REMOVE_ENTRY, name);
    CHECK(v != NULL);
    if (v) {
        strcpy((char *)v->data, text_of);
        v->size = (DWORD)strlen(text_of) + 1;
    }
}

static void programs_of(void)
{
    const struct value *shown;
    char path[MAX_PATH], text_of[32];
    FILE *file;
    unsigned at;
    int k, cut, lost, before = errors;
    HANDLE running;
    programs = 1;
    for (k = 0; k < 2; ++k) {
        x64 = k;
        world(k ? 6 : 5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed() && !result.report[0]);
        next_start();
        put_package("2.0.0.0", "driver two");
        /* The update names the older version's entry anew and makes no other. */
        older_entry("DisplayName", "RDC WinHID 0.0.1.0");
        older_entry("DisplayVersion", "0.0.1.0");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed() && remove_entries() == 1);
        shown = find(REMOVE_ENTRY, "DisplayVersion");
        CHECK(shown && !strcmp((const char *)shown->data, RDCH_PRODUCT_VERSION));
        program_at(path, 0, elsewhere);
        file = fopen(path, "rb");
        CHECK(file && fread(text_of, 1, 9, file) == 9 && !memcmp(text_of, "setup two", 9));
        if (file)
            fclose(file);
        next_start();
        /* The status program is ended while its file is still there. */
        tray_runs = 1;
        tray_ended_first = 0;
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(!tray_runs && tray_ended_first);
        next_start();
        CHECK(original(0) && !remove_entries());
    }
    /* The installed Setup removes itself: its file goes at the next start,
     * and no installation comes before that. */
    x64 = 0;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    program_at(path, 0, elsewhere);
    running = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(running != INVALID_HANDLE_VALUE);
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && state(NULL));
    CloseHandle(running);
    /* The driver and its service are gone already: only the program waits. */
    stop_driver();
    for (at = 0; at < DRIVERS; ++at)
        if (marked((int)at))
            forget_service(at);
    for (at = 0; at < waits;)
        if (strstr(waiting[at].from, "SETUP.EXE") || strstr(waiting[at].from, elsewhere ? CHOSEN : "RDCHID"))
            ++at;
        else {
            DeleteFileA(waiting[at].from);
            /* The folder goes after its files, as they were asked for. */
            --waits;
            memmove(waiting + at, waiting + at + 1, (waits - at) * sizeof(waiting[0]));
        }
    pending_value();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_PENDING);
    next_start();
    CHECK(original(0));
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed());
    /* An item that cannot be removed keeps the record. */
    next_start();
    menu_held = 1;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && state("removing"));
    menu_held = 0;
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0));
    for (k = 0; k < 2; ++k)
        for (lost = 0; lost < 4; lost += 3)
            for (at = 1 + lost; errors < before + 8; at += 7) {
                world(5, 1, 0);
                if (k) {
                    run(SETUP_INSTALL, SETUP_INTERACTIVE);
                    next_start();
                }
                cut = cut_run(k ? SETUP_UNINSTALL : SETUP_INSTALL, at, lost);
                next_start();
                run(k ? SETUP_UNINSTALL : SETUP_INSTALL, SETUP_INTERACTIVE);
                next_start();
                if (k ? !original(0) : !installed()) {
                    ++errors;
                    printf("%s FAIL cut %u lost %d remove %d: %s\n", current, at, lost, k, result.report);
                }
                if (!cut)
                    break;
            }
    programs = 0;
}

static void set_text(const char *path, const char *name, const char *data);
static struct wiz_item *view_has(struct wiz_item *list, unsigned count, int what, int thing, int kind)
{
    for (; count; --count, ++list)
        if (list->what == what && list->thing == thing && (thing != WH_DEVICE || list->kind == kind))
            return list;
    return NULL;
}

/* What the window gets as codes, and the tasks it can choose. */
/* Windows opens no device: out of memory, not unknown. */
static void no_open(unsigned ordinal, const char *what)
{
    if (!strcmp(what, "SetupDiOpenDeviceInfoA"))
        fakeinf.fault_at = ordinal;
}

static void setup_pages(void)
{
    static const unsigned systems[][2] = { { 5, 1 }, { 6, 1 } };
    unsigned i, at;
    for (i = 0; i < 2; ++i) {
        programs = 1;
        world(systems[i][0], systems[i][1], 0);
        steps_seen = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(setup_view.state.was == WW_NOTHING && setup_view.state.task == WT_INSTALL && setup_view.first &&
              setup_view.state.only_add && setup_view.state.found);
        CHECK(view_has(setup_view.plan.item, setup_view.plan.items, WP_INSTALL, WH_DEVICE, WK_PS2) &&
              view_has(setup_view.plan.item, setup_view.plan.items, WP_INSTALL, WH_FOLDER, 0) &&
              (setup_view.plan.notes & WN_RESTART) && (setup_view.plan.notes & WN_SILENT) &&
              !setup_view.plan.nothing);
        CHECK(!(setup_view.plan.notes & WN_LOGO) == !strstr(plan, "Logo testing") &&
              !(setup_view.plan.notes & WN_ASKS) == !strstr(plan, "Continue the installation there"));
        CHECK(result.code == EXIT_RESTART && !setup_view.nothing_changed && !asks_open &&
              (steps_seen & (1 << WZ_DRIVERS)) && (steps_seen & (1 << WZ_PROGRAMS)) && !setup_view.result.items);
        CHECK(!find(RECORD, "First"));
        next_start();
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(setup_view.state.was == WW_SAME && setup_view.plan.nothing && !setup_view.first &&
              view_has(setup_view.state.item, setup_view.state.items, 0, WH_DEVICE, WK_PS2));
        /* One of its items gone from the Start menu is a change. */
        for (at = 0; at < 8 && strcmp(menu[at], "Read Me"); ++at)
            ;
        CHECK(at < 8);
        menu[at & 7][0] = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!setup_view.plan.nothing && real_menu_there(NULL, "Read Me"));
        next_start();
        /* A repair installs a driver again that seems to work. */
        {
            unsigned before = fakeinf.device[mouse].installs;
            go_to = WT_REPAIR;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(!setup_view.plan.nothing && setup_view.task == WT_REPAIR &&
                  fakeinf.device[mouse].installs > before && installed() && !setup_view.state.no_repair);
            next_start();
        }
        /* Windows refuses it: the driver works as before, and the page says so. */
        strcpy(fakeinf.device[mouse].fails_from, "oem0.inf");
        go_to = WT_REPAIR;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed() && result.code == EXIT_PENDING &&
              view_has(setup_view.result.item, setup_view.result.items, WI_NOT, WH_DEVICE, WK_PS2));
        fakeinf.device[mouse].fails_from[0] = 0;
        next_start();
        /* A repair without its devices still has the programs. */
        fakeinf.device[mouse].present = 0;
        for (at = 0; at < 8 && strcmp(menu[at], "Read Me"); ++at)
            ;
        menu[at & 7][0] = 0;
        go_to = WT_REPAIR;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(real_menu_there(NULL, "Read Me") && installed());
        next_start();
        /* A device Windows cannot open is not taken for an unplugged one. */
        fakeinf.hook = no_open;
        fakeinf.fault_error = ERROR_NOT_ENOUGH_MEMORY;
        for (at = 0; at < 8 && strcmp(menu[at], "Read Me"); ++at)
            ;
        menu[at & 7][0] = 0;
        go_to = WT_REPAIR;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed() && result.code == EXIT_PENDING && real_menu_there(NULL, "Read Me"));
        fakeinf.hook = NULL;
        fakeinf.fault_at = 0;
        fakeinf.fault_error = 0;
        fakeinf.device[mouse].present = 1;
        next_start();
        /* The removal of the first page, back once, then taken. */
        go_to = WT_REMOVE;
        back_once = 1;
        answer = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_REFUSED && installed() && setup_view.nothing_changed);
        answer = 1;
        go_to = WT_REMOVE;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && !installed() && setup_view.task == WT_REMOVE && !find(RECORD, "State") &&
              view_has(setup_view.plan.item, setup_view.plan.items, WP_REMOVE, WH_DEVICE, WK_PS2));
        next_start();
        programs = 0;
        /* A first installation that was cut can be taken back. */
        for (at = 40; at < 400; at += 40) {
            world(systems[i][0], systems[i][1], 0);
            if (!cut_run(SETUP_INSTALL, at, 0))
                break;
            if (!find(RECORD, "State") || strcmp((const char *)find(RECORD, "State")->data, "installing"))
                continue;
            go_to = WT_UNDO;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(setup_view.state.was == WW_CUT_INSTALL && !setup_view.state.no_undo);
            CHECK(result.code == EXIT_RESTART && !installed() && !find(RECORD, "State"));
        }
        /* A cut update is only finished. */
        world(systems[i][0], systems[i][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        set_text(RECORD, "State", "installing");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(setup_view.state.was == WW_CUT_INSTALL && setup_view.state.no_undo &&
              setup_view.state.task == WT_FINISH);
    }
}

static void setup_programs(void)
{
    programs_of();
    elsewhere = 1;
    programs_of();
    elsewhere = 0;
}

/* The setting the ELAN row writes: 1, or -1 where it is not there. */
static int elan_value(void)
{
    struct value *v = find(ELAN_SETTING, "I2cProtocolNodes");
    return v ? (int)*(DWORD *)v->data : -1;
}

/* The ELAN row: nothing without the tick, the setting written and the node bound after a
 * restart, and removal puts the earlier value back. */
static void setup_elan(void)
{
    static const unsigned long systems[][3] = { { 5, 1, 0 }, { 6, 1, 0 }, { 6, 1, 1 } };
    unsigned i, before, kept, other;
    elan_screen = 1;
    i2c = 1;
    for (i = 0; i < 3; ++i)
        for (before = 0; before < 2; ++before)
        for (kept = 0; kept < 2; ++kept) {
            x64 = systems[i][2] != 0;
            world(systems[i][0], systems[i][1], 0);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(elan_value() == -1 && !elan_made);
            next_start();
            if (before) {
                struct value *v = add(ELAN_SETTING, "I2cProtocolNodes");
                v->type = REG_DWORD;
                v->size = 4;
                *(DWORD *)v->data = 0;
            }
            args.untried_elan = 1;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(elan_value() == 1 && result.code == EXIT_RESTART);
            next_start();
            CHECK(elan_made);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(runs(elan_node, "RDCHIDI"));
            next_start();
            /* The record keeps the choice without the switch. */
            args.untried_elan = 0;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(elan_value() == 1 && runs(elan_node, "RDCHIDI"));
            {
                unsigned j, rows = 0;
                for (j = 0; j < shown_rows.count; ++j)
                    if (strstr(shown_rows.row[j].instance, "ELAN0001")) {
                        CHECK(shown_rows.row[j].kind == DEVICE_I2C);
                        ++rows;
                    }
                CHECK(rows == 1);
            }
            next_start();
            if (kept) {
                /* Another driver uses the bus, which then stays. */
                other = (unsigned)fakeinf_device("PLATI2C\\HID\\9", (int)bus, "PLATI2C\\HID", "", SYSTEM, 1);
                fakeinf_driver_key(other, "vendor.inf", "Install", "PLATI2C\\HID", "1.0.0.0", "Vendor");
                strcpy(fakeinf.device[other].service, "Vendor");
            }
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            next_start();
            if (kept)
                /* The setting is as it was before. */
                CHECK(elan_value() == (before ? 0 : -1));
            else
                /* The bus driver that was Setup's went with its settings. */
                CHECK(elan_value() == -1 && original(0));
        }
    /* A controller with the ELAN node alone stays ours when Setup is run
     * again before the restart. */
    x64 = 0;
    ctrls = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    args.untried_elan = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(elan_value() == 1 && result.code == EXIT_RESTART);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && !strcmp(fakeinf.device[bus].service, "plati2c"));
    ctrls = 0;
    args.untried_elan = 0;
    /* The panel's firmware node: given the null driver only with the tick and
     * only where nothing has settled it, also in a run that must restart, and
     * forgotten by the removal. */
    for (kept = 0; kept < 5; ++kept) {
        unsigned node;
        x64 = 0;
        args.untried_elan = 0;
        world(5, 1, 0);
        node = (unsigned)fakeinf_device("ACPI\\ELAN0001\\1", (int)bus, "ACPI\\ELAN0001", "", "", 1);
        args.untried_elan = kept != 1;
        fakeinf.device[mouse].bind_waits = kept == 2;
        if (kept == 3) {
            fakeinf_driver_key(node, "vendor.inf", "Install", "ACPI\\ELAN0001", "1.0.0.0", "Vendor");
            strcpy(fakeinf.device[node].service, "Vendor");
        }
        if (kept == 4)
            fakeinf.device[node].config = 0x40; /* settled by Windows itself */
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(fakeinf.device[node].installs == (kept == 0 || kept == 2 ? 1U : 0U));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(fakeinf.device[node].removals == (kept == 0 || kept == 2 ? 1U : 0U));
        fakeinf.device[mouse].bind_waits = 0;
    }
    args.untried_elan = 0;
    /* On another installation's bus nothing is written and no tick is kept. */
    x64 = 0;
    i2c = 3;
    world(5, 1, 0);
    args.untried_elan = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(elan_value() == -1 && !find(RECORD, "UntriedElan"));
    /* A value of all ones comes back as it was. */
    i2c = 1;
    args.untried_elan = 0;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    {
        struct value *v = add(ELAN_SETTING, "I2cProtocolNodes");
        v->type = REG_DWORD;
        v->size = 4;
        *(DWORD *)v->data = 0xFFFFFFFF;
    }
    args.untried_elan = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(elan_value() == 1);
    next_start();
    other = (unsigned)fakeinf_device("PLATI2C\\HID\\9", (int)bus, "PLATI2C\\HID", "", SYSTEM, 1);
    fakeinf_driver_key(other, "vendor.inf", "Install", "PLATI2C\\HID", "1.0.0.0", "Vendor");
    strcpy(fakeinf.device[other].service, "Vendor");
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(find(ELAN_SETTING, "I2cProtocolNodes"));
    CHECK(!row_said_untried);
    args.untried_elan = x64 = 0;
    i2c = elan_screen = 0;
}

/* A first installation takes the panel in the same run: by the switch, and in
 * the window where only the DSDT names it yet. Removal leaves nothing. */
static void setup_elan_once(void)
{
    static const char dsdt[] = "\x10\x20_HID\x0D" "ELAN0001";
    struct value *v;
    unsigned i, window;
    i2c = elan_screen = 1;
    for (window = 0; window < 2; ++window) {
        world(5, 1, 0);
        if (window) {
            /* Windows lists no node yet. */
            unsigned q;
            for (q = live.count; q--;)
                if (strstr(live.value[q].path, "ACPI\\ELAN0001"))
                    drop(&live, q);
            v = add("HARDWARE\\ACPI\\DSDT\\OEM\\TABLE\\00000001", "00000000");
            v->type = REG_BINARY;
            v->size = sizeof(dsdt);
            memcpy(v->data, dsdt, sizeof(dsdt));
            tick_elan = 1;
        } else
            args.untried_elan = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!tick_elan && elan_value() == 1 && elan_made && runs(elan_node, "RDCHIDI"));
        CHECK(!key_there("SYSTEM\\CurrentControlSet\\Control\\RDCWinHidRestart"));
        args.untried_elan = 0;
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0) && !key_there(SERVICE "plati2c"));
        CHECK(!find("Software\\RDC\\WinHid\\Retained\\plati2c", "I2cProtocolNodes"));
    }
    /* A longer ID in the table is another device. */
    world(5, 1, 0);
    {
        static const char other[] = "\x0D" "ELAN00012";
        unsigned q;
        for (q = live.count; q--;)
            if (strstr(live.value[q].path, "ACPI\\ELAN0001"))
                drop(&live, q);
        v = add("HARDWARE\\ACPI\\DSDT\\OEM\\TABLE\\00000001", "00000000");
        v->type = REG_BINARY;
        v->size = sizeof(other);
        memcpy(v->data, other, sizeof(other));
        tick_elan = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(tick_elan && elan_value() == -1);
        tick_elan = 0;
    }
    /* A controller that waits for the start: the run after it binds the panel,
     * without the switch. */
    world(5, 1, 0);
    fakeinf.device[bus].bind_waits = 1;
    args.untried_elan = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && strstr(result.report, "run Setup again"));
    args.untried_elan = 0;
    fakeinf.device[bus].bind_waits = 0;
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(elan_node, "RDCHIDI"));
    /* Every call of the first run refused once: the next run or the removal
     * repairs it. */
    for (i = 1; i < 2000 && errors < 8; ++i) {
        unsigned after;
        int done = 0;
        for (after = 0; after < 2; ++after) {
            world(5, 1, 0);
            args.untried_elan = 1;
            fakeinf.fault_at = i;
            fakeinf.fault_error = ERROR_ACCESS_DENIED;
            args.request.operation = SETUP_INSTALL;
            fakeinf.hook = tick;
            fakeinf.ordinal = fakeinf.traced = opened = pages = 0;
            inf_setup_run(&r, &args, &ui, &result);
            done = fakeinf.ordinal < i;
            fakeinf.fault_at = 0;
            fakeinf.open_lists = fakeinf.open_infs = fakeinf.open_keys = 0;
            args.untried_elan = 0;
            next_start();
            run(after ? SETUP_UNINSTALL : SETUP_INSTALL, SETUP_INTERACTIVE);
            if (after)
                next_start();
            if (after ? !original(0) || key_there(SERVICE "plati2c") :
                        !state("installed") || !runs(bus, "plati2c") || !has_filter("RDCPS2") || !programs_are(1) ||
                        (find(RECORD, "UntriedElan") && (elan_value() != 1 || !runs(elan_node, "RDCHIDI")))) {
                ++errors;
                printf("%s FAIL fault %u after %u %s: %s\n", current, i, after, fakeinf.trace[i - 1], result.report);
            }
        }
        if (done)
            break;
    }
    args.untried_elan = 0;
    i2c = elan_screen = 0;
}

/* A run cut after its record was written goes on with the tick, without the switch. */
static void elan_cut_choice(void)
{
    unsigned at;
    int cut = 1;
    for (at = 1; cut; at += 3) {
        world(5, 1, 0);
        args.untried_elan = 1;
        cut = cut_run(SETUP_INSTALL, at, 0);
        args.untried_elan = 0;
        next_start();
        if (!find(RECORD, "State"))
            continue;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(elan_value() == 1);
    }
}

static void setup_cut_elan(void)
{
    elan_screen = 1;
    i2c = 1;
    args.untried_elan = 1;
    cuts(SETUP_INSTALL, 0);
    cuts(SETUP_UNINSTALL, 0);
    elan_cut_choice();
    args.untried_elan = 0;
    i2c = elan_screen = 0;
}

static void setup_cut_i2c(void)
{
    i2c = 1;
    cuts(SETUP_INSTALL, 0);
    cuts(SETUP_UNINSTALL, 0);
    i2c = 0;
}

/* Every call of a run is refused once, by one part or another. */
static void fault_i2c(unsigned part)
{
    i2c = 1;
    fault_part = part;
    faults();
    fault_part = i2c = 0;
}
static void setup_fault_i2c_1(void) { fault_i2c(0); }
static void setup_fault_i2c_2(void) { fault_i2c(1); }
static void setup_fault_i2c_3(void) { fault_i2c(2); }
static void setup_fault_i2c_4(void) { fault_i2c(3); }
static void setup_fault_i2c_5(void) { fault_i2c(4); }
static void setup_fault_i2c_6(void) { fault_i2c(5); }
static void setup_fault_i2c_7(void) { fault_i2c(6); }
static void setup_fault_i2c_8(void) { fault_i2c(7); }

static void setup_cut_touch(void)
{
    /* The second time Windows finds the parts again before the driver
     * changes, and only the rerun can make that good. */
    touch = 1;
    /* With /USB: Windows 7 keeps the screens without it. */
    take_all = !tpads;
    for (early = 0; early < 2; ++early) {
        cuts(SETUP_INSTALL, 0);
        cuts(SETUP_UNINSTALL, 0);
    }
    early = touch = take_all = 0;
}

static void setup_cut_touchpad(void)
{
    tpads = 1;
    setup_cut_touch();
    tpads = 0;
}

static void setup_cut_screens(void)
{
    unlisted = 1;
    setup_cut_touch();
    unlisted = 0;
}

static void setup_cut_smbus(void)
{
    pad = 1;
    cuts(SETUP_INSTALL, 0);
    cuts(SETUP_UNINSTALL, 0);
    pad = 0;
}

/* --- single readings ---------------------------------------------------- */

static void setup_install_remove(void)
{
    static const char long_name[] = "A PS/2 pointing device whose maker gave it a name that runs well "
                                    "past the eighty characters a row of the Devices page keeps";
    char line[256];
    static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 5, 2 }, { 6, 0 }, { 6, 1 },
                                                { 5, 2 }, { 6, 0 }, { 6, 1 } };
    unsigned i;
    for (i = 0; i < 8; ++i) {
        x64 = i > 4;
        world(systems[i][0], systems[i][1], 0);
        strcpy(fakeinf.device[mouse].desc, "PS/2 Compatible Mouse");
        /* One system with a FriendlyName longer than a Devices row holds. */
        if (i == 1)
            strcpy(fakeinf.device[mouse].friendly, long_name);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        /* A page shows 60 characters of a name at most. */
        sprintf(line, "  %.*s%s\r\n    ", i == 1 ? 57 : 60, i == 1 ? long_name : "PS/2 Compatible Mouse",
                i == 1 ? "..." : "");
        CHECK(strstr(plan, line));
        CHECK(asks_installs == 1);
        CHECK(result.code == EXIT_RESTART && installed() && asked == 1 && !result.report[0]);
        CHECK(!fakeinf_trace_find("DiInstallDevice", 1) == (systems[i][0] == 5) &&
              !fakeinf_trace_find("DIF_INSTALLDEVICE", 1) == (systems[i][0] == 6));
        next_start();
        CHECK(mouse_starts());
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && asked == 2 && !fakeinf.port_question &&
              !fakeinf.quiet);
        /* The button does not say Install for a removal. */
        CHECK(!asks_installs);
        /* The removal ends at the next start; nothing is installed over it. */
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_REFUSED && result.reason == REASON_PENDING);
        next_start();
        CHECK(original(0));
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_REFUSED && result.reason == REASON_REQUEST);
    }
    x64 = 0;
    /* Forty failures with long names: every one keeps its line. */
    {
        static char report[INF_SETUP_REPORT];
        static const char what[] = "The driver was not installed for";
        const char *at;
        unsigned n = 0;
        report[0] = 0;
        for (i = 0; i < 40; ++i)
            CHECK(inf_report_line(report, what, long_name));
        for (at = report; (at = strstr(at, what)) != NULL; at += sizeof(what) - 1)
            ++n;
        CHECK(n == 40 && strstr(report, long_name) && strlen(report) < INF_SETUP_REPORT);
    }
}

static void setup_repeat(void)
{
    unsigned installs;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    installs = fakeinf.device[mouse].installs;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed() && fakeinf.device[mouse].installs == installs);
    /* A preview changes nothing. */
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_PREVIEW);
    CHECK(result.code == EXIT_DONE && original(0) && !asked);
    answer = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CANCELLED && original(0));
}

/* The maker's filter is gone before Windows binds another driver. */
static unsigned filter_seen;
static void bind_hook(unsigned ordinal, const char *what)
{
    if (!strcmp(what, "DIF_INSTALLDEVICE") && has_filter("MakTP"))
        ++filter_seen;
}

static void setup_maker(void)
{
    filter_seen = 0;
    world(5, 0, 1);
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT && original(1));
    world(5, 1, 1);
    fakeinf.hook = bind_hook;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.hook = NULL;
    CHECK(installed() && asked == 1 && !filter_seen);
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(1));
}

/* The mouse runs on a maker's driver, as after that maker's own installer. */
static void maker_driver(void)
{
    static char inf[4096];
    char dir[MAX_PATH];
    sprintf(dir, "%s\\Inf", base);
    sprintf(inf, other_inf, "Maker", "Maker", "HKR,,UpperFilters,0x00010000,\"MakTP\"");
    put_file(dir, "oem0.inf", inf);
    add(SERVICE "MakTP", "ImagePath");
    fakeinf_driver_key(mouse, "oem0.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Maker");
    fakeinf_device_filters(mouse, 1, "MakTP");
}

/* No driver can be installed any more. */
static void no_install(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (!strcmp(what, "DIF_ALLOW_INSTALL")) {
        fakeinf.fault_at = ordinal;
        fakeinf.fault_error = ERROR_DISK_FULL;
    }
}

/* Every second write of a filter list fails: they come upper, lower. */
static unsigned filter_writes;
static void lower_stays(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (!strcmp(what, "SetupDiSetDeviceRegistryPropertyA") && !(++filter_writes & 1)) {
        fakeinf.fault_at = ordinal;
        fakeinf.fault_error = ERROR_ACCESS_DENIED;
    }
}

/* The user installs a maker's driver over ours. Only a question replaces it,
 * and the removal brings that one back. */
static void setup_maker_later(void)
{
    struct value *v;
    int maker;
    for (maker = 0; maker < 2; ++maker) {
        world(5, 0, maker);
        fakeinf.next_oem = 1;           /* the first name is the maker's */
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed());
        next_start();
        maker_driver();
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT &&
              has_filter("MakTP") && !has_filter("RDCPS2") && state("installed"));
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(warned && installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_UNATTENDED);
        CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT && installed());
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(1));
    }
    /* A maker's INF that lies in Windows' folder under its own name asks too. */
    world(5, 0, 1);
    strcpy(fakeinf.device[mouse].inf_path, "maker.inf");
    fakeinf_driver_key(mouse, "maker.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Maker");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(installed());
    run(SETUP_UNINSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT && installed());
    /* Ours cannot be installed over it, nor the maker's again: that one was
     * never replaced, and has its filter back. */
    world(5, 1, 0);
    fakeinf.next_oem = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    maker_driver();
    fakeinf.hook = no_install;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.hook = NULL;
    fakeinf.fault_at = 0;
    CHECK(result.code == EXIT_FAILED && !strcmp(fakeinf.device[mouse].inf_path, "oem0.inf") &&
          has_filter("MakTP") && !has_filter("RDCPS2"));
    /* Its filters are on the disk before their note goes. */
    CHECK(device_disk[mouse].upper_len);
    /* Its lower filter cannot be taken out: the upper one, which was, is back. */
    world(5, 1, 0);
    fakeinf.next_oem = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    maker_driver();
    fakeinf_device_filters(mouse, 0, "MakTP");
    filter_writes = 0;
    fakeinf.hook = lower_stays;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.hook = NULL;
    fakeinf.fault_at = 0;
    CHECK(filter_writes > 1 && !strcmp(fakeinf.device[mouse].inf_path, "oem0.inf") && has_filter("MakTP") &&
          fakeinf.device[mouse].lower_len);
    /* After a cut the maker's driver is back. The user has agreed. */
    world(5, 0, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    v = find(RECORD, "State");
    v->size = (DWORD)sprintf((char *)v->data, "installing") + 1;
    maker_driver();
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_RESTART && installed());
    /* A touch screen its maker drives since is left to it. */
    touch = 1;
    world(5, 0, 0);
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(installed());
    next_start();
    fakeinf_driver_key(screen[0], "eeti.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Eeti");
    strcpy(fakeinf.device[screen[0]].service, "Eeti");
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_DONE && !strcmp(fakeinf.device[screen[0]].service, "Eeti"));
    touch = 0;
}

/* A maker's program puts its filter beside ours on the mouse, which stays on
 * our INF. Only a question takes it out, and it is back after the removal. */
static void setup_maker_filter(void)
{
    struct value *v;
    int rerun;
    for (rerun = 0; rerun < 3; ++rerun) {
        world(5, 0, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed());
        next_start();
        add(SERVICE "MakTP", "ImagePath");
        add(SERVICE "MakLow", "ImagePath");
        fakeinf_device_filters(mouse, 1, "RDCPS2|MakTP");
        if (rerun == 1)
            fakeinf_device_filters(mouse, 0, "MakLow");
        if (rerun) {
            run(SETUP_INSTALL, SETUP_UNATTENDED);
            CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT &&
                  has_filter("MakTP") && has_filter("RDCPS2") && state("installed"));
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(warned && installed());
            next_start();
        }
        if (rerun == 2) {
            /* The user has agreed: a run after a cut goes on. */
            v = find(RECORD, "State");
            v->size = (DWORD)sprintf((char *)v->data, "installing") + 1;
            fakeinf_device_filters(mouse, 1, "RDCPS2|MakTP");
            run(SETUP_INSTALL, SETUP_UNATTENDED);
            CHECK(result.code == EXIT_RESTART && installed());
            next_start();
        }
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(has_filter("MakTP") && !has_filter("RDCPS2") && state(NULL) && !published() &&
              !strcmp(fakeinf.device[mouse].inf_path, "msmouse.inf") &&
              !strcmp(fakeinf.device[mouse].lower, rerun == 1 ? "MakLow" : ""));
    }
}

/* The mouse had long lists of filters, and as long ones came beside ours: the
 * removal brings all of them back. */
static void setup_maker_filters(void)
{
    static const char *const names[] = {
        "FirstMakerUpperFilterDriverA01", "FirstMakerUpperFilterDriverA02", "FirstMakerUpperFilterDriverA03",
        "OtherMakerUpperFilterDriverB01", "OtherMakerUpperFilterDriverB02", "OtherMakerUpperFilterDriverB03"
    };
    char path[128], list[256];
    unsigned i;
    int rerun;
    for (rerun = 0; rerun < 2; ++rerun) {
        world(5, 0, 0);
        for (i = 0; i < 6; ++i) {
            sprintf(path, SERVICE "%s", names[i]);
            add(path, "ImagePath");
        }
        sprintf(list, "%s|%s|%s", names[0], names[1], names[2]);
        fakeinf_device_filters(mouse, 1, list);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(warned && installed());
        next_start();
        sprintf(list, "RDCPS2|%s|%s|%s", names[3], names[4], names[5]);
        fakeinf_device_filters(mouse, 1, list);
        if (rerun) {
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(warned && installed());
            next_start();
        }
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && state(NULL));
        next_start();
        for (i = 0; i < 6; ++i)
            CHECK(has_filter(names[i]));
        CHECK(!has_filter("RDCPS2") && !strcmp(fakeinf.device[mouse].inf_path, "msmouse.inf"));
        /* The merged list, over 112 bytes, is one that Setup reads again. */
        CHECK(fakeinf.device[mouse].upper_len > SETUP_DATA);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(warned && installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && state(NULL));
        next_start();
        for (i = 0; i < 6; ++i)
            CHECK(has_filter(names[i]));
    }
}

static void no_inf(const char *name)
{
    char path[MAX_PATH];
    sprintf(path, "%s\\%s", package, name);
    CHECK(DeleteFileA(path));
}

/* The package lacks an INF: the devices that need it stay as they are, and
 * the others are installed. */
static void setup_missing(void)
{
    unsigned i;
    const struct fakeinf_device *m;
    touch = 2;
    world(5, 1, 0);
    m = &fakeinf.device[mouse];
    no_inf("RDCPS2.INF");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK((result.code == EXIT_DONE || result.code == EXIT_RESTART) && state("installed"));
    CHECK(touch_is(1) && !m->installs && !strcmp(m->inf_path, "msmouse.inf") &&
          !key_there(SERVICE "RDCPS2") && strstr(result.report, "RDCPS2.INF"));
    next_start();
    put_package("1.0.0.0", "driver one");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed() && !result.report[0]);
    /* Without it in a later package the mouse keeps our driver. */
    next_start();
    no_inf("RDCPS2.INF");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && installed());
    touch = 0;
    /* Nothing else is there to install. */
    world(5, 1, 0);
    no_inf("RDCPS2.INF");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && original(0) &&
          strstr(result.report, "RDCPS2.INF"));
    /* A USB driver without its INF cannot look: the folder is named, not
     * the computer. With the folder whole, that nothing was found is all
     * that is said. */
    touch = 0;
    for (i = 0; i < 2; ++i) {
        unsigned roles = inf_setup_roles;
        inf_setup_roles = 1U << X86_TOUCH;
        world(5, 1, 0);
        if (!i)
            no_inf("RDCTOUCH.INF");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_REFUSED);
        if (!i)
            CHECK(result.reason == REASON_SOURCE && strstr(result.report, "RDCTOUCH.INF") &&
                  !strstr(result.report, "No supported"));
        else
            CHECK(result.reason == REASON_EVIDENCE && result.explained &&
                  strstr(result.report, "No supported"));
        inf_setup_roles = roles;
    }
    /* The INF of a device that the controller's driver makes. */
    pad = 1;
    world(5, 1, 0);
    no_inf("RDCSMOU.INF");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && state("installed") && smbus_is(0) && has_filter("RDCPS2"));
    pad = 0;
    i2c = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    no_inf("RDCHIDK.INF");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && installed() && published() == 5);
    i2c = 0;
}

/* The maker's INF or service went away meanwhile: Windows' own driver. */
static void setup_maker_gone(void)
{
    char path[MAX_PATH];
    unsigned i;
    world(5, 1, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    sprintf(path, "%s\\Inf\\oem0.inf", base);
    DeleteFileA(path);
    for (i = live.count; i--;)
        if (below(live.value[i].path, SERVICE "MakTP"))
            drop(&live, i);
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0));
    /* Its INF does not name the device: it was chosen by hand, and is again. */
    for (i = 0; i < 3; ++i) {
        char dir[MAX_PATH], inf[1024], *at;
        world(5, 1, 1);
        if (i == 2) {
            /* It names the device too, but for another model of its own. */
            sprintf(dir, "%s\\Inf", base);
            sprintf(inf, "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=Mouse\r\nClassGUID=" MOUSE "\r\nProvider=Maker\r\n"
                    "DriverVer=01/01/2001,5.1.2600.0\r\n[Manufacturer]\r\nMaker=M\r\n[M]\r\nPlain=Plain_Inst,*PNP0F13\r\n"
                    "Mouse=PS2_Inst,*PNPAAAA\r\n[Plain_Inst]\r\nX=1\r\n[Plain_Inst.Services]\r\nAddService=i8042prt,2,S\r\n"
                    "[PS2_Inst]\r\nX=1\r\n[PS2_Inst.Services]\r\nAddService=i8042prt,2,S\r\n[PS2_Inst.HW]\r\nAddReg=F\r\n"
                    "[F]\r\nHKR,,UpperFilters,0x00010000,\"MakTP\"\r\n[S]\r\nServiceType=1\r\n");
            put_file(dir, "oem0.inf", inf);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            next_start();
            CHECK(original(1) && !strcmp(fakeinf.device[mouse].inf_section, "PS2_Inst"));
            continue;
        }
        sprintf(dir, "%s\\Inf", base);
        sprintf(inf, other_inf, "Maker", "Maker", "HKR,,UpperFilters,0x00010000,\"MakTP\"");
        while ((at = strstr(inf, "*PNP0F13")) != NULL)
            memcpy(at, "*PNPAAAA", 8);
        /* Another model of it is not taken for the one that was there. */
        while (i && (at = strstr(inf, "PS2_Inst")) != NULL)
            memcpy(at, "PSX_Inst", 8);
        put_file(dir, "oem0.inf", inf);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(!i));
    }
    /* A filter beside the maker's own comes back with its service only. */
    for (i = 0; i < 2; ++i) {
        world(5, 1, 1);
        if (i)
            add(SERVICE "Extra", "ImagePath");
        fakeinf_device_filters(mouse, 1, "MakTP|Extra");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed() && !has_filter("Extra"));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(1) && has_filter("Extra") == (int)i);
    }
}

/* The installation was cut and Windows gave the mouse its own driver: a
 * removal still brings the maker's back. */
static void setup_maker_cut(void)
{
    struct value *v;
    world(5, 1, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    v = find(RECORD, "State");
    v->size = (DWORD)sprintf((char *)v->data, "installing") + 1;
    fakeinf_driver_key(mouse, "msmouse.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Microsoft");
    fakeinf_device_filters(mouse, 1, NULL);
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(1));
}

/* Windows 2000 cannot delete an INF that somebody reads: the driver file
 * and the service stay with it, and the next run finishes. */
static void setup_inf_held(void)
{
    char path[MAX_PATH];
    HANDLE file;
    world(5, 0, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    sprintf(path, "%s\\Inf\\oem0.inf", base);
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && result.report[0] && state("removing") && !waits);
    CHECK(find(SERVICE "RDCPS2", "ImagePath") && !marked(PS2));
    CloseHandle(file);
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0));
}

/* From XP on Windows takes only what it trusts without a question, so an
 * unattended run changes nothing and says so; under Windows 2000 the policy
 * decides. Once all is in place an unattended run has nothing to ask. */
static void setup_unattended(void)
{
    int k;
    world(5, 0, 0);
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_RESTART && installed() && !asked);
    run(SETUP_UNINSTALL, SETUP_UNATTENDED);
    next_start();
    CHECK(original(0));
    for (k = 0; k < 2; ++k) {
        world(5, 1, 0);
        fakeinf.policy_machine = k;
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CONSENT && original(0));
        CHECK(strstr(result.report, "without a question") && !fakeinf.quiet);
    }
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed() && !fakeinf_trace_find("SetupSetNonInteractiveMode", 1));
    next_start();
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_DONE && installed() && !fakeinf.quiet);
    run(SETUP_UNINSTALL, SETUP_UNATTENDED);
    next_start();
    CHECK(original(0));
}

static void setup_holds(void)
{
    char path[MAX_PATH];
    world(5, 1, 0);
    add(SERVICE "platps2", "ImagePath");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_OLD_PLATFORM_INPUT && state(NULL));
    world(5, 1, 0);
    put_file(package, "rdcps2.sys", "damaged");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && original(0));
    world(5, 1, 0);
    fakeinf.device[mouse].present = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_EVIDENCE && state(NULL));
    /* Installed already, but the image beside Setup is damaged. */
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    put_file(package, "rdcps2.sys", "damaged");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && installed() && !waits);
    /* An INF of another package keeps its place. */
    world(5, 1, 0);
    sprintf(path, "%s\\Inf", base);
    put_file(path, "oem7.inf", "[Version]\r\nProvider=Retro Driver Consortium\r\n");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    sprintf(path, "%s\\Inf\\oem7.inf", base);
    CHECK(original(0) && GetFileAttributesA(path) != (DWORD)-1);
    DeleteFileA(path);
}

/* The cut took the bytes of the published INF and left its size. The device
 * still names it. The rerun publishes a good one and the blank one goes,
 * also when Windows does not take the blank one back itself. */
static void setup_blank(void)
{
    static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 6, 1 } };
    char path[MAX_PATH], other[MAX_PATH];
    HANDLE file;
    DWORD done;
    char zero[512];
    unsigned i, after;
    memset(zero, 0, sizeof(zero));
    for (i = 0; i < 6; ++i)
        for (after = 0; after < 2; ++after) {
            world(systems[i % 3][0], systems[i % 3][1], 0);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            sprintf(path, "%s\\Inf\\oem0.inf", base);
            file = CreateFileA(path, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, 0, NULL);
            CHECK(file != INVALID_HANDLE_VALUE && WriteFile(file, zero, sizeof(zero), &done, NULL));
            CloseHandle(file);
            /* Blank as well, but no name of ours. */
            sprintf(other, "%s\\Inf\\oem9.inf", base);
            CopyFileA(path, other, FALSE);
            fakeinf.uninstall_refuses = i / 3;
            run(after ? SETUP_UNINSTALL : SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(GetFileAttributesA(path) == (DWORD)-1);
            CHECK(after || installed());
            fakeinf.uninstall_refuses = 0;
            next_start();
            if (!after) {
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                next_start();
            }
            CHECK(original(0) && GetFileAttributesA(other) != (DWORD)-1);
            DeleteFileA(other);
        }
}

/* A loaded image that cannot be replaced: nothing that needs the new one
 * happens before the restart. */
static void setup_loaded_image(void)
{
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    put_package("2.0.0.0", "driver two");
    loaded = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && result.reason == REASON_PENDING && result.restart &&
          state("installing") && !strcmp(fakeinf.device[mouse].driver_version, "1.0.0.0"));
    CHECK(mouse_starts());
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed() && !strcmp(fakeinf.device[mouse].driver_version, "2.0.0.0"));
    /* A service that cannot be made after an image was left for the next
     * start: the run fails and still asks for that start. */
    {
        unsigned at = 0, some = 0;
        pad = 1;
        for (;;) {
            world(5, 1, 0);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            put_package("2.0.0.0", "driver two");
            loaded = 1;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            at = fakeinf_trace_find("CreateServiceA", at + 1);
            if (!at)
                break;
            world(5, 1, 0);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            put_package("2.0.0.0", "driver two");
            loaded = 1;
            fakeinf.fault_at = at;
            fakeinf.fault_error = ERROR_ACCESS_DENIED;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            fakeinf.fault_at = 0;
            if (result.code == EXIT_FAILED && waits) {
                some = 1;
                CHECK(result.restart && strstr(result.report, "Restart Windows, then run Setup again"));
            }
        }
        CHECK(some);
        pad = 0;
    }
}

/* Windows asks about the driver and the user says no: nothing stays, and a
 * maker's driver is untouched. */
/* Declined at a later question, after other devices had their driver: the
 * result does not say that nothing changed. */
static void declined_later(void)
{
    unsigned at = 0;
    int some = 0;
    pad = 1;
    for (;;) {
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        at = fakeinf_trace_find("SetupCopyOEMInfA", at + 1);
        if (!at)
            break;
        world(5, 1, 0);
        fakeinf.fault_at = at;
        fakeinf.fault_error = 0x800B0109UL;
        fakeinf.policy_machine = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        if (result.reason == REASON_CANCELLED)
            CHECK(original(0));
        else if (strstr(result.report, "Some changes were already made")) {
            CHECK(result.code == EXIT_PENDING && result.reason == REASON_EVIDENCE && result.explained);
            some = 1;
        }
    }
    CHECK(some);
    pad = 0;
}

/* An I2C controller that had our driver for a moment, by each of the calls
 * after it was put there: Windows gives it our service again, and Setup knows
 * it for its own by the record and installs it on the next run. */
static void setup_i2c_moment(void)
{
    struct setup_device_row *row;
    unsigned at, k, kept = 0;
    i2c = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    /* The mouse's, then the controller's. */
    at = fakeinf_trace_find("DIF_INSTALLDEVICE", 1);
    at = at ? fakeinf_trace_find("DIF_INSTALLDEVICE", at + 1) : 0;
    CHECK(at);
    for (k = 1; at && k <= 40; ++k) {
        world(5, 1, 0);
        fakeinf.fault_at = at + k;
        fakeinf.fault_error = ERROR_ACCESS_DENIED;
        /* As in faults(): a handle whose closing fails is not a leak. */
        args.request.operation = SETUP_INSTALL;
        fakeinf.hook = tick;
        fakeinf.ordinal = fakeinf.traced = opened = 0;
        inf_setup_run(&r, &args, &ui, &result);
        fakeinf.fault_at = 0;
        fakeinf.open_lists = fakeinf.open_infs = fakeinf.open_keys = 0;
        kept += !runs(bus, "plati2c") && state("installing");
        next_start();
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        for (row = shown_rows.row; row < shown_rows.row + shown_rows.count; ++row)
            if (!strcmp(row->instance, fakeinf.device[bus].id))
                CHECK(row->selected && !strstr(row->reason, "Another driver"));
        CHECK(installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
    }
    /* Some of them took the driver off the controller again. */
    CHECK(kept);
    i2c = 0;
}

/* A device added on a later run and refused at Windows' question is not shown
 * as installed: it can be ticked again, and an unattended run leaves it. */
static void setup_refused(void)
{
    struct setup_device_row *row;
    unsigned at = 0, i;
    /* The first time to find the calls that are refused after it: the copy of
     * the package, and the installation on the device. */
    static const char *const call[] = { "SetupCopyOEMInfA", "DIF_INSTALLDEVICE" };
    unsigned k;
    for (k = 0; k < 2; ++k) {
        for (i = 0; i < 2; ++i) {
            gamepad = 0;
            world(5, 1, 0);
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            gamepad = 1;
            padusb = (unsigned)fakeinf_device(PAD_ID "\\1", -1, PAD_ID, "", SYSTEM, 1);
            hands_off = 1;
            pick = 1U << DEVICE_USB_PAD;
            if (i) {
                fakeinf.fault_at = at;
                fakeinf.fault_error = 0x800B0109UL;
                fakeinf.policy_machine = 1;
            }
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            fakeinf.fault_at = 0;
            if (!i)
                at = fakeinf_trace_find(call[k], 1);
            CHECK(at && !pick && (i ? !runs(padusb, "RDCUPAD") : runs(padusb, "RDCUPAD")));
        }
        CHECK(k || strstr(result.report, "Windows did not get your permission"));
        fakeinf.policy_machine = 0;
        next_start();
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(!runs(padusb, "RDCUPAD"));
        next_start();
        hands_off = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        row = shown(DEVICE_USB_PAD);
        CHECK(row && row->found && !row->selected && row->can_leave && !row->reason[0]);
        row = shown(DEVICE_PS2);
        CHECK(row && row->selected && !row->can_leave);
        pick = 1U << DEVICE_USB_PAD;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(runs(padusb, "RDCUPAD"));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0) && !fakeinf.device[padusb].driver_key);
    }
    gamepad = 0;
    /* A controller refused at its package or at the device is free on the next
     * run. setup_fault_smbus has the one that had our driver for a moment. */
    pad = 1;
    for (k = 0; k < 2; ++k) {
        world(5, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        at = 0;
        for (i = 1; i <= fakeinf.traced; ++i)
            if (!strcmp(fakeinf.trace[i - 1], call[k]))
                at = i;                 /* the pad's comes after the mouse's */
        CHECK(at);
        if (k)                          /* its controller's, before its pointer's */
            for (i = 1, at = 0; i <= fakeinf.traced && at < 2; ++i)
                if (!strcmp(fakeinf.trace[i - 1], call[k]) && ++at == 2)
                    break;
        at = k ? i : at;
        world(5, 1, 0);
        fakeinf.fault_at = at;
        fakeinf.fault_error = 0x800B0109UL;
        fakeinf.policy_machine = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        fakeinf.policy_machine = 0;
        CHECK(!installed());
        next_start();
        hands_off = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        row = shown(DEVICE_SMBUS);
        CHECK(row && row->found && !row->selected && row->can_leave);
        hands_off = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0));
    }
    pad = 0;
    /* A touch pad whose maker's driver could not come back keeps its record. */
    touch = tpads = 1;
    world(5, 1, 0);
    fakeinf_driver_key(screen[0], "oem9.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Maker");
    refused = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    refused = 0;
    CHECK(!runs(screen[0], "RDCUTPAD") && strcmp(fakeinf.device[screen[0]].inf_path, "oem9.inf"));
    for (i = 0; i < live.count; ++i)
        if (!strcmp(live.value[i].name, "Instance") && strstr(live.value[i].path, RECORD) &&
            !strcmp((char *)live.value[i].data, fakeinf.device[screen[0]].id))
            break;
    CHECK(i < live.count);
    touch = tpads = 0;
}

static struct setup_device_row *shown(enum setup_device_kind kind)
{
    unsigned i;
    for (i = 0; i < shown_rows.count; ++i)
        if (shown_rows.row[i].kind == kind)
            return &shown_rows.row[i];
    return NULL;
}

/* No row says "Installed already" for a device that does not run our driver. */
static int rows_true(void)
{
    const struct setup_device_row *row;
    unsigned i;
    for (i = 0; i < shown_rows.count; ++i) {
        row = &shown_rows.row[i];
        if (!strstr(row->reason, "Installed already"))
            continue;
        if (row->kind == DEVICE_USB_PAD && !runs(padusb, "RDCUPAD"))
            return 0;
        if (row->kind == DEVICE_PS2 && !has_filter("RDCPS2"))
            return 0;
    }
    return 1;
}

/* A game pad added on a later run, or on the first, with every call of that
 * run refused once: the next window offers one that did not get the driver
 * with a tick that can be cleared, and never as installed. */
static void setup_tried(void)
{
    struct setup_device_row *row;
    unsigned at, calls, first, seen = 0;
    int clear;
    for (first = 0; first < 2; ++first)
        for (clear = 0; clear < 2; ++clear)
            for (at = calls = 0; at <= calls && errors < 8; ++at) {
                gamepad = 0;
                world(5, 1, 0);
                if (!first) {
                    run(SETUP_INSTALL, SETUP_INTERACTIVE);
                    next_start();
                }
                gamepad = 1;
                padusb = (unsigned)fakeinf_device(PAD_ID "\\1", -1, PAD_ID, "", SYSTEM, 1);
                fakeinf.fault_at = at;
                fakeinf.fault_error = ERROR_ACCESS_DENIED;
                args.request.operation = SETUP_INSTALL;
                fakeinf.hook = tick;
                fakeinf.ordinal = fakeinf.traced = opened = pages = 0;
                inf_setup_run(&r, &args, &ui, &result);
                if (!at)
                    calls = fakeinf.ordinal;
                fakeinf.fault_at = 0;
                fakeinf.open_lists = fakeinf.open_infs = fakeinf.open_keys = 0;
                next_start();
                /* The window as it opens, and nothing done. */
                memset(&shown_rows, 0, sizeof(shown_rows));
                hands_off = cancelling = 1;
                answer = 0;
                run(SETUP_INSTALL, SETUP_INTERACTIVE);
                hands_off = cancelling = 0;
                answer = 1;
                row = shown(DEVICE_USB_PAD);
                if (!rows_true()) {
                    ++errors;
                    printf("%s FAIL first %u fault %u %s: shown as installed\n", current, first, at,
                           at ? fakeinf.trace[at - 1] : "");
                }
                if (row && !runs(padusb, "RDCUPAD") && row->selected && find(RECORD, "State")) {
                    CHECK(row->can_leave && !row->reason[0]);
                    ++seen;
                    if (clear) {
                        unpick = 1U << DEVICE_USB_PAD;
                        run(SETUP_INSTALL, SETUP_INTERACTIVE);
                        CHECK(!runs(padusb, "RDCUPAD"));
                        clears = 0;
                    } else
                        run(SETUP_INSTALL, SETUP_INTERACTIVE);
                } else
                    run(SETUP_INSTALL, SETUP_INTERACTIVE);
                next_start();
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                next_start();
                if (!original(0) || fakeinf.device[padusb].driver_key) {
                    ++errors;
                    printf("%s FAIL first %u fault %u clear %d: not given back: %s\n", current, first, at,
                           clear, result.report);
                }
            }
    CHECK(seen > 4);
    gamepad = 0;
}

static const char maker_pad_inf[] =
    "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=HIDClass\r\nClassGUID=" HIDCLASS "\r\n"
    "Provider=Maker\r\nDriverVer=01/01/2001,5.1.2600.0\r\n"
    "[Manufacturer]\r\nMaker=M\r\n[M]\r\nPad=HID_Inst,USB\\Class_03\r\n"
    "[HID_Inst]\r\nX=1\r\n[HID_Inst.Services]\r\nAddService=MakTP,0x00000002,S\r\n[S]\r\nServiceType=1\r\n";

/* A touch pad on its maker's driver, and ours does not start on it. */
static void owed_world(void)
{
    char dir[MAX_PATH];
    world(5, 1, 0);
    sprintf(dir, "%s\\Inf", base);
    put_file(dir, "oem9.inf", maker_pad_inf);
    add(SERVICE "MakTP", "ImagePath");
    fakeinf_driver_key(screen[0], "oem9.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Maker");
    strcpy(fakeinf.device[screen[0]].service, "MakTP");
    fakeinf.next_oem = 10;
}

static int pad_has(const char *inf)
{
    return !strcmp(fakeinf.device[screen[0]].inf_path, inf);
}

/* A first installation whose driver does not start, where the maker's driver
 * cannot be put back either, keeps its record, and a later removal tries
 * that driver again; also after a later run has completed the record with
 * the pad left out. Then every call of the first run is refused once: the
 * removal that follows gives the maker's driver back. */
static void setup_owed(void)
{
    unsigned at, calls, second = 0, i, n;
    int later;
    touch = tpads = 1;
    refused = 1;
    owed_world();
    /* The pad alone: with a mouse that took ours a record stays anyway. */
    unpick = 1U << DEVICE_PS2;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    clears = 0;
    /* What was left out stays, and nothing else of the record. */
    CHECK(pad_has("oem9.inf") && !key_there(RECORD "\\Devices") && find(RECORD "\\Left", fakeinf.device[mouse].id));
    /* Ours on the pad, then the maker's again. */
    for (i = 0, n = 0; i < fakeinf.traced && n < 2; ++i)
        if (!strcmp(fakeinf.trace[i], "DIF_INSTALLDEVICE"))
            ++n, second = i + 1;
    CHECK(n == 2);
    for (later = 0; later < 2; ++later) {
        owed_world();
        fakeinf.fault_at = second;
        fakeinf.fault_error = ERROR_ACCESS_DENIED;
        unpick = 1U << DEVICE_PS2;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        clears = 0;
        CHECK(result.code == EXIT_FAILED && pad_has("input.inf") && state("installing"));
        next_start();
        if (later) {
            unpick = 1U << DEVICE_USB_TOUCHPAD;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            clears = 0;
            CHECK(pad_has("input.inf") && state("installed"));
            next_start();
        }
        /* Also where a cut came before Windows' choice was written. */
        {
            unsigned j;
            for (j = live.count; j--;)
                if (!strcmp(live.value[j].name, "Chosen"))
                    drop(&live, j);
        }
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(pad_has("oem9.inf") && !key_there(RECORD));
    }
    for (at = 1, calls = 1; calls && errors < 8; ++at) {
        owed_world();
        fakeinf.fault_at = at;
        fakeinf.fault_error = ERROR_ACCESS_DENIED;
        args.request.operation = SETUP_INSTALL;
        unpick = 1U << DEVICE_PS2;
        fakeinf.hook = tick;
        fakeinf.ordinal = fakeinf.traced = opened = pages = 0;
        inf_setup_run(&r, &args, &ui, &result);
        calls = fakeinf.ordinal >= at;  /* the last one comes after the end */
        fakeinf.fault_at = 0;
        fakeinf.open_lists = fakeinf.open_infs = fakeinf.open_keys = 0;
        clears = unpick = 0;
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        if (!pad_has("oem9.inf")) {
            ++errors;
            printf("%s FAIL fault %u %s: %s on %s: %s\n", current, at, fakeinf.trace[at - 1],
                   key_there(RECORD) ? "record" : "no record", fakeinf.device[screen[0]].inf_path,
                   result.report);
        }
    }
    CHECK(at > second);
    refused = touch = tpads = 0;
}

/* In a completed installation a pad back on Windows' own driver is not shown
 * as installed, also where its entry names a maker's driver. */
static void setup_rolled_back(void)
{
    struct setup_device_row *row;
    touch = tpads = 1;
    owed_world();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(state("installed") && !pad_has("oem9.inf"));
    next_start();
    fakeinf_driver_key(screen[0], "input.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Microsoft");
    strcpy(fakeinf.device[screen[0]].service, "HidUsb");
    next_start();
    hands_off = cancelling = 1;
    answer = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    hands_off = cancelling = 0;
    answer = 1;
    row = shown(DEVICE_USB_TOUCHPAD);
    CHECK(row && row->selected && row->can_leave && !row->reason[0]);
    /* Or without any. */
    fakeinf.device[screen[0]].driver_key = 0;
    fakeinf.device[screen[0]].service[0] = 0;
    fakeinf.device[screen[0]].inf_path[0] = 0;
    next_start();
    hands_off = cancelling = 1;
    answer = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    hands_off = cancelling = 0;
    answer = 1;
    row = shown(DEVICE_USB_TOUCHPAD);
    CHECK(row && !strstr(row->reason, "Installed already"));
    touch = tpads = 0;
}

/* A first installation that leaves a maker's pad without any driver. */
static unsigned stripped;
static void strip(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (ordinal == stripped) {
        fakeinf.device[screen[0]].driver_key = 0;
        fakeinf.device[screen[0]].service[0] = 0;
        fakeinf.device[screen[0]].inf_path[0] = 0;
    }
}

static void setup_stripped(void)
{
    unsigned i;
    touch = tpads = 1;
    owed_world();
    unpick = 1U << DEVICE_PS2;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    clears = 0;
    for (i = 0; i < fakeinf.traced && strcmp(fakeinf.trace[i], "DIF_INSTALLDEVICE"); ++i)
        ;
    CHECK(i < fakeinf.traced);
    stripped = i + 1;
    owed_world();
    unpick = 1U << DEVICE_PS2;
    fakeinf.fault_at = stripped;
    fakeinf.fault_error = ERROR_ACCESS_DENIED;
    fakeinf.hook = strip;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.fault_at = 0;
    fakeinf.hook = NULL;
    clears = 0;
    CHECK(result.code == EXIT_FAILED);
    CHECK(pad_has("oem9.inf") || key_there(RECORD));
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(pad_has("oem9.inf"));
    touch = tpads = 0;
}

/* The Devices page: a row for each device and each kind served, and one left
 * out stays on its driver through the install, an upgrade and the removal. */
static void setup_devices(void)
{
    struct setup_device_row *row;
    gamepad = 1;
    world(5, 1, 0);
    unpick = 1U << DEVICE_USB_PAD;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && has_filter("RDCPS2") && !runs(padusb, "RDCUPAD"));
    row = shown(DEVICE_USB_PAD);
    CHECK(row && row->found && !row->selected && row->can_leave && row->instance[0] &&
          row->hardware_id[0] && row->name[0]);
    row = shown(DEVICE_PS2);
    CHECK(row && row->found && row->selected);
    row = shown(DEVICE_SMBUS);
    CHECK(row && !row->found && !row->selected && row->name[0]);
    next_start();
    /* A later run keeps it out, without asking the window for it again. */
    put_package("2.0.0.0", "driver two");
    run(SETUP_UPGRADE, SETUP_INTERACTIVE);
    CHECK(!runs(padusb, "RDCUPAD"));
    row = shown(DEVICE_USB_PAD);
    CHECK(row && row->found && !row->selected && row->can_leave);
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0) && !key_there(RECORD) && !fakeinf.device[padusb].driver_key);

    /* The PS/2 mouse left out keeps Windows' driver. */
    world(5, 1, 0);
    unpick = 1U << DEVICE_PS2;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && !strcmp(fakeinf.device[mouse].inf_path, "msmouse.inf") &&
          !strcmp(fakeinf.device[mouse].service, "i8042prt") && !has_filter("RDCPS2") && runs(padusb, "RDCUPAD"));
    row = shown(DEVICE_PS2);
    CHECK(row && row->found && !row->selected && row->can_leave);
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0) && !has_filter("RDCPS2"));

    /* A screen Windows serves: ticked, left out, and ticked again. */
    inf_setup_tablet = 1;
    touch = unlisted = 1;
    world(5, 1, 0);
    pick = unpick = 1U << DEVICE_USB_SCREEN;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!pick && !unpick && !fakeinf.device[screen[0]].installs);
    row = shown(DEVICE_USB_SCREEN);
    CHECK(row && row->found && !row->selected && row->can_leave);
    next_start();
    pick = 1U << DEVICE_USB_SCREEN;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!pick && fakeinf.device[screen[0]].installs);
    row = shown(DEVICE_USB_SCREEN);
    CHECK(row && row->selected);
    touch = unlisted = 0;
    inf_setup_tablet = -1;

    /* /USB ticks a screen an earlier run left out. */
    inf_setup_tablet = 1;
    touch = unlisted = 1;
    world(5, 1, 0);
    pick = unpick = 1U << DEVICE_USB_SCREEN;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!fakeinf.device[screen[0]].installs);
    next_start();
    hands_off = 1;
    args.usb = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    args.usb = 0;
    CHECK(fakeinf.device[screen[0]].installs);
    touch = unlisted = 0;
    inf_setup_tablet = -1;

    /* One not ticked in the window stays with Windows in an unattended run. */
    inf_setup_tablet = 1;
    touch = unlisted = 1;
    world(5, 1, 0);
    hands_off = 1;
    pick = 1U << DEVICE_PS2;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(has_filter("RDCPS2"));
    next_start();
    args.usb = 1;
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    args.usb = 0;
    CHECK(result.code == EXIT_DONE && !fakeinf.device[screen[0]].installs);
    /* A later run that is cut does not lose it. */
    {
        unsigned at;
        int cut = 1;
        for (at = 1; cut; ++at) {
            next_start();
            hands_off = 1;
            cut = cut_run(SETUP_INSTALL, at, 0);
            CHECK(find(RECORD "\\Left", fakeinf.device[screen[0]].id));
        }
    }
    touch = unlisted = 0;
    inf_setup_tablet = -1;

    /* Of two screens Windows serves the one ticked is taken, and the other
     * is left, also by a later unattended run with /USB. */
    inf_setup_tablet = 1;
    unlisted = 1;
    touch = 2;
    world(5, 1, 0);
    hands_off = one_pick = 1;
    pick = 1U << DEVICE_USB_SCREEN;
    strcpy(fakeinf.device[screen[0]].desc, "Panel");
    strcpy(fakeinf.device[screen[1]].desc, "Panel");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    one_pick = 0;
    CHECK(strstr(plan, "Not selected: it keeps its driver."));
    /* Two of one model are numbered. */
    CHECK(strstr(plan, "\n  Panel (1)\r\n") && strstr(plan, "\n  Panel (2)\r\n"));
    /* The one whose row is ticked. */
    for (row = shown_rows.row; row < shown_rows.row + shown_rows.count; ++row) {
        unsigned n;
        for (n = 0; n < 2; ++n)
            if (!strcmp(row->instance, fakeinf.device[screen[n]].id))
                CHECK(row->selected == (fakeinf.device[screen[n]].installs != 0));
    }
    next_start();
    args.usb = 1;
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK((fakeinf.device[screen[0]].installs != 0) != (fakeinf.device[screen[1]].installs != 0));
    /* Both ticked by the switch, and one cleared: that one is left. */
    world(5, 1, 0);
    args.usb = hands_off = one_unpick = 1;
    unpick = 1U << DEVICE_USB_SCREEN;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    one_unpick = args.usb = 0;
    CHECK((fakeinf.device[screen[0]].installs != 0) != (fakeinf.device[screen[1]].installs != 0));
    touch = unlisted = 0;
    inf_setup_tablet = -1;

    /* It does not tick a touch pad. */
    tpads = touch = 1;
    world(5, 1, 0);
    hands_off = cancelling = 1;
    args.usb = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    args.usb = 0;
    row = shown(DEVICE_USB_TOUCHPAD);
    CHECK(row && row->found && !row->selected);
    tpads = touch = 0;

    /* A bus another installation runs is shown, not ticked. */
    i2c = 1;
    world(5, 1, 0);
    fakeinf_driver_key(bus, "other.inf", "Install", "PCI\\VEN_8086&DEV_9D60", "1.0.0.0", "Other");
    strcpy(fakeinf.device[bus].service, "plati2c");
    hands_off = cancelling = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    row = shown(DEVICE_I2C);
    CHECK(row && row->found && !row->selected && row->can_leave);

    /* Once chosen it is shown installed, and another one that appears since
     * is not. */
    i2c = 3;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    {
        unsigned late = (unsigned)fakeinf_device(I2C_ID "\\3&1&B0", -1, I2C_ID, "", SYSTEM, 1), n, rows = 0;
        fakeinf_driver_key(late, "chipset.inf", "Install", I2C_ID, "1.0.0.0", "PLAT");
        strcpy(fakeinf.device[late].service, "plati2c");
        hands_off = cancelling = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        for (n = 0; n < shown_rows.count; ++n) {
            row = &shown_rows.row[n];
            if (!strcmp(row->instance, fakeinf.device[bus].id)) {
                CHECK(row->selected && !row->can_leave);
                ++rows;
            } else if (!strcmp(row->instance, fakeinf.device[late].id)) {
                CHECK(!row->selected && row->can_leave);
                ++rows;
            }
        }
        CHECK(rows == 2);
        /* Its device is away for one run, and it is chosen all the same when
         * that is back. */
        for (n = 0; n < fakeinf.devices && strcmp(fakeinf.device[n].id, "PLATI2C\\HID\\1"); ++n)
            ;
        CHECK(n < fakeinf.devices);
        fakeinf.device[n].exists = 0;
        hands_off = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_DONE);
        next_start();
        CHECK(fakeinf.device[n].exists);
        hands_off = cancelling = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        for (n = 0, rows = 0; n < shown_rows.count; ++n)
            if (!strcmp(shown_rows.row[n].instance, fakeinf.device[bus].id))
                rows += shown_rows.row[n].selected && !shown_rows.row[n].can_leave;
        CHECK(rows == 1);
    }

    /* A record of the controller alone, from before the other installation
     * took it over, does not choose it. */
    i2c = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    {
        unsigned n;
        for (n = 0; n < live.count; ++n)
            if (!strcmp(live.value[n].name, "Instance") && strstr(live.value[n].path, RECORD) &&
                !strcmp((char *)live.value[n].data, "PLATI2C\\HID\\1")) {
                strcpy((char *)live.value[n].data, "-");
                live.value[n].size = 2;
            }
    }
    fakeinf_driver_key(bus, "oem20.inf", "Install", I2C_ID, "1.0.0.0", "PLAT");
    strcpy(fakeinf.device[bus].service, "plati2c");
    hands_off = cancelling = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    for (row = shown_rows.row; row < shown_rows.row + shown_rows.count; ++row)
        if (!strcmp(row->instance, fakeinf.device[bus].id))
            break;
    CHECK(row < shown_rows.row + shown_rows.count && !row->selected && row->can_leave);

    /* The ELAN row and its switch tick no controller; with one ticked the
     * row can be ticked. */
    elan_screen = i2c = 1;
    world(5, 1, 0);
    hands_off = tick_elan = args.untried_elan = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(tick_elan && elan_value() == -1 && !runs(bus, "plati2c") && !key_there(RECORD));
    row = shown(DEVICE_I2C);
    CHECK(row && row->found && !row->selected && row->can_leave);
    args.untried_elan = 0;
    world(5, 1, 0);
    hands_off = 1;
    pick = 1U << DEVICE_I2C;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!tick_elan && elan_value() == 1 && runs(bus, "plati2c"));
    /* The tick leaves a controller out that the user left out. */
    ctrls = 4;
    world(5, 1, 0);
    hands_off = 1;
    pick = 1U << DEVICE_I2C;
    tick_elan = one_pick = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!tick_elan && elan_value() == 1 && runs(empty_bus, "plati2c") != runs(bus, "plati2c"));
    ctrls = one_pick = 0;
    elan_screen = i2c = 0;

    /* A switch for untried devices with none there ticks no row. */
    world(5, 1, 0);
    hands_off = cancelling = 1;
    stuck_ticks = 0;
    args.untried_apple = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    args.untried_apple = 0;
    CHECK(!stuck_ticks);

    /* All left out: nothing is installed, and it is said. */
    world(5, 1, 0);
    unpick = ~0U;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && original(0) && !key_there(RECORD) &&
          strstr(result.report, "No device is selected"));
    unpick = 0;
    gamepad = 0;

    /* A first install opens with nothing ticked, and Cancel there ends it
     * as cancelled. */
    gamepad = 1;
    world(5, 1, 0);
    hands_off = cancelling = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    row = shown(DEVICE_PS2);
    CHECK(row && row->found && !row->selected && row->can_leave);
    row = shown(DEVICE_USB_PAD);
    CHECK(row && row->found && !row->selected && row->can_leave);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_CANCELLED && original(0) &&
          !key_there(RECORD));
    /* One tick installs that device alone. */
    world(5, 1, 0);
    hands_off = 1;
    pick = 1U << DEVICE_PS2;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!pick && has_filter("RDCPS2") && !runs(padusb, "RDCUPAD"));
    /* A device that is new on a later run is not ticked, and an unattended
     * run after that one leaves it too. */
    gamepad = 0;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    gamepad = 1;
    padusb = (unsigned)fakeinf_device(PAD_ID "\\1", -1, PAD_ID, "", SYSTEM, 1);
    hands_off = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    row = shown(DEVICE_USB_PAD);
    CHECK(row && row->found && !row->selected && !runs(padusb, "RDCUPAD"));
    next_start();
    run(SETUP_INSTALL, SETUP_UNATTENDED);
    CHECK(result.code == EXIT_DONE && !runs(padusb, "RDCUPAD"));
    gamepad = 0;

    /* A maker's screen is shown and cannot be ticked. */
    touch = unlisted = 1;
    world(5, 1, 0);
    fakeinf_driver_key(screen[0], "eeti.inf", "HID_Inst", "USB\\Class_03", "5.1.2600.0", "Eeti");
    strcpy(fakeinf.device[screen[0]].service, "Eeti");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    row = shown(DEVICE_USB_SCREEN);
    CHECK(row && row->found && !row->selected && !row->can_leave && !row->windows_screen &&
          row->reason[0] && !strcmp(row->driver, "eeti.inf"));
    touch = unlisted = 0;
}

/* A first installation that the user refused keeps the refused device and
 * nothing else of its record; that is then taken away for original(). */
static int left_refused(void)
{
    unsigned i;
    int only = find(RECORD "\\Left", fakeinf.device[mouse].id) && !find(RECORD, "State") &&
               !key_there(RECORD "\\Devices");
    for (i = live.count; i--;)
        if (below(live.value[i].path, RECORD))
            drop(&live, i);
    return only;
}

static void setup_declined(void)
{
    unsigned at;
    int maker;
    declined_later();
    for (maker = 0; maker < 2; ++maker) {
        world(5, 1, maker);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        at = fakeinf_trace_find("SetupCopyOEMInfA", 1);
        world(5, 1, maker);
        fakeinf.fault_at = at;
        fakeinf.fault_error = 0x800B0109UL;
        fakeinf.policy_machine = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        CHECK(at && result.code == EXIT_REFUSED && result.reason == REASON_CANCELLED);
        CHECK(left_refused());
        CHECK(original(maker) && !fakeinf.device[mouse].installs && result.report[0]);
        CHECK(!fakeinf_trace_find("SetupCopyOEMInfA", at + 1));
    }
    /* A later device that fails for another reason is not the user's refusal. */
    gamepad = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    at = fakeinf_trace_find("SetupCopyOEMInfA", 1);
    world(5, 1, 0);
    fakeinf.device[padusb].bind_fails = 1;
    fakeinf.fault_at = at;
    fakeinf.fault_error = 0x800B0109UL;
    fakeinf.policy_machine = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.fault_at = 0;
    CHECK(strstr(result.report, "did not get your permission"));
    CHECK(strstr(result.report, "The driver was not installed for"));
    gamepad = 0;
}

static void setup_upgrade(void)
{
    world(5, 1, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    put_package("2.0.0.0", "driver two");
    /* The running image is replaced at the next start, the rest after it. */
    run(SETUP_UPGRADE, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && result.reason == REASON_PENDING);
    next_start();
    run(SETUP_UPGRADE, SETUP_INTERACTIVE);
    CHECK(installed() && !strcmp(fakeinf.device[mouse].driver_version, "2.0.0.0"));
    CHECK(published() == 1);
    next_start();
    /* Windows does not take the older package back: not done until it does. */
    world(5, 1, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    put_package("2.0.0.0", "driver two");
    run(SETUP_UPGRADE, SETUP_INTERACTIVE);
    next_start();
    fakeinf.hook = refuse_withdrawal;
    run(SETUP_UPGRADE, SETUP_INTERACTIVE);
    CHECK(installed() && published() == 2);
    next_start();
    fakeinf.hook = refuse_withdrawal;
    run(SETUP_UPGRADE, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.reason == REASON_EVIDENCE && published() == 2 &&
          strstr(result.report, "An older driver package stays"));
    fakeinf.hook = tick;
    fakeinf.fault_at = 0;
    run(SETUP_UPGRADE, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && published() == 1 && installed());
    next_start();
    /* An older package does not go over a newer one, and still removes it. */
    put_package("1.0.0.0", "driver one");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && installed() &&
          !strcmp(fakeinf.device[mouse].driver_version, "2.0.0.0"));
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(1));
}

/* A package whose signer Windows does not know: 5.x follows its policy, 6.x
 * x86 asks, 6.x x64 needs the certificate, and Test Mode as well. */
static void setup_trust(void)
{
    unsigned i;
    for (i = 0; i < 4; ++i) {
        x64 = i == 3;
        world(i ? 6 : 5, i == 1 ? 0 : 1, 0);
        fakeinf.policy_machine = 1;
        fakeinf.catalog[0].trust = FAKEINF_UNTRUSTED;
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        CHECK(result.code == EXIT_REFUSED && result.reason == (x64 ? REASON_SOURCE : REASON_CONSENT) &&
              original(0) && state(NULL));
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        if (x64)
            CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && original(0) &&
                  strstr(result.report, "certificate") && state(NULL));
        else
            CHECK(result.code == EXIT_RESTART && installed());
    }
    /* Trusted, but Windows does not run in Test Mode. */
    world(6, 1, 0);
    start_options(" NOEXECUTE=OPTIN");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && original(0) &&
          strstr(result.report, "Test Mode") && state(NULL));
    start_options(" NOTESTSIGNING /TESTSIGNINGX");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && original(0));
    start_options("TestSigning");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && installed());
    /* As Vista writes them. */
    world(6, 0, 0);
    start_options("/TESTSIGNING /NOEXECUTE=OPTIN");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && installed());
    /* XP x64 has no such mode. */
    world(5, 2, 0);
    start_options("");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && installed());
    x64 = 0;
}

static void switch_on(const char *path, const char *name, DWORD to)
{
    struct value *v = add(path, name);
    v->type = REG_DWORD;
    v->size = sizeof(to);
    memcpy(v->data, &to, sizeof(to));
}

#define SECURE_BOOT "SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State"
#define MEMORY_INTEGRITY "SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\" \
                         "HypervisorEnforcedCodeIntegrity"
#define KEEP "Keep Test Mode on as long as RDC WinHID is installed."
#define BOOT_TEXT "Windows does not load these drivers while Secure Boot is on. To use them, turn " \
    "Secure Boot off in the computer's BIOS or UEFI settings, then run Setup again. Secure Boot " \
    "protects Windows against changed startup files. If BitLocker protects this PC, have its " \
    "recovery key ready first. Turn it off only if you accept that."
#define HVCI_TEXT "Windows does not load these drivers while Memory integrity is on. To use them, " \
    "open Windows Security, Device security, Core isolation, and turn Memory integrity off. " \
    "Restart Windows, then run Setup again. Memory integrity protects Windows against harmful " \
    "drivers. Turn it off only if you accept that."
#define KEPT "Windows runs this device with its own driver."
#define KEYBOARD "{4D36E96B-E325-11CE-BFC1-08002BE10318}"

static int pad_on_ours(void)
{
    return !_stricmp(fakeinf.device[screen[0]].service, "rdcutpad");
}

/* The PS/2 keyboard's node beside the mouse's. */
static unsigned ps2_keyboard(void)
{
    unsigned k = (unsigned)fakeinf_device("ACPI\\PNP0303\\4&1", -1, "ACPI\\PNP0303|*PNP0303", "",
                                          KEYBOARD, 1);
    fakeinf_driver_key(k, "keyboard.inf", "STANDARD_Inst", "*PNP0303", "5.1.2600.0", "Microsoft");
    strcpy(fakeinf.device[k].service, "i8042prt");
    return k;
}

static int keyboard_as_found(unsigned k)
{
    const struct fakeinf_device *d = &fakeinf.device[k];
    return !d->installs && !d->removals && !d->upper_len && !d->lower_len &&
           !strcmp(d->inf_path, "keyboard.inf") && !strcmp(d->service, "i8042prt");
}

/* Windows 8, 8.1, 10 and 11: the PS/2 mouse or pad and a USB touch pad are
 * served where Windows would load their drivers, nothing is changed where it
 * would not, the keyboard's node is never ours, and I2C stays with Windows. */
static void setup_newer(void)
{
    static const unsigned long systems[][2] = { { 6, 2 }, { 6, 3 }, { 10, 0 } };
    unsigned i, k;
    for (i = 0; i < 6; ++i) {
        unsigned long major = systems[i / 2][0], minor = systems[i / 2][1];
        x64 = i & 1;
        world(major, minor, 0);
        k = ps2_keyboard();
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && installed() && keyboard_as_found(k));
        CHECK(result.keep_test_mode == x64 && !strstr(plan, KEEP) == !x64);
        next_start();
        CHECK(installed() && mouse_starts() && keyboard_as_found(k));
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(original(0) && keyboard_as_found(k) && !result.keep_test_mode);
        /* The switches off are as absent. */
        world(major, minor, 0);
        switch_on(SECURE_BOOT, "UEFISecureBootEnabled", 0);
        switch_on(MEMORY_INTEGRITY, "Enabled", 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed() && result.keep_test_mode == x64);
        world(major, minor, 0);
        switch_on(SECURE_BOOT, "UEFISecureBootEnabled", 1);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && original(0) &&
              strstr(result.report, BOOT_TEXT) && state(NULL));
        world(major, minor, 0);
        switch_on(MEMORY_INTEGRITY, "Enabled", 1);
        run(SETUP_INSTALL, SETUP_UNATTENDED);
        /* 32-bit Windows has no memory integrity: the value refuses nothing. */
        if (x64)
            CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && original(0) &&
                  strstr(result.report, HVCI_TEXT) && state(NULL));
        else
            CHECK(!strstr(result.report, HVCI_TEXT));
        world(major, minor, 0);
        switch_on(SECURE_BOOT, "UEFISecureBootEnabled", 1);
        add(SECURE_BOOT, "UEFISecureBootEnabled")->type = REG_SZ;
        switch_on(MEMORY_INTEGRITY, "Enabled", 1);
        add(MEMORY_INTEGRITY, "Enabled")->type = REG_SZ;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed());
        /* A driver that does not start during the installation, refused
         * or blocked, is given back; the keyboard's node is left alone. */
        for (k = 0; k < 2; ++k) {
            unsigned node;
            world(major, minor, 0);
            node = ps2_keyboard();
            refused_mouse = k ? 48 : 39;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            refused_mouse = 0;
            CHECK(result.code == EXIT_FAILED && !has_filter("RDCPS2") && keyboard_as_found(node) &&
                  !strcmp(fakeinf.device[mouse].inf_path, "msmouse.inf"));
        }
        /* A USB touch pad beside the mouse. */
        tpads = touch = 1;
        world(major, minor, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && pad_on_ours() && has_filter("RDCPS2"));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(!pad_on_ours() && !has_filter("RDCPS2"));
        tpads = touch = 0;
        /* The I2C controller keeps Windows' answer, and the row says so. */
        i2c = 1;
        world(major, minor, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && has_filter("RDCPS2") && bus_is(0) &&
              !fakeinf.device[firmware].installs && strstr(result.report, KEPT));
        {
            const struct setup_device_row *row = shown(DEVICE_I2C);
            CHECK(row && row->found && !row->selected && !row->can_leave && !strcmp(row->reason, KEPT));
        }
        i2c = 0;
    }
    /* No ELAN row where no I2C controller can be chosen; 7 has it. */
    i2c = elan_screen = 1;
    for (i = 0; i < 2; ++i) {
        elan_offered = 0;
        world(i ? 10 : 6, i ? 0 : 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!elan_offered == (int)i);
    }
    i2c = elan_screen = 0;
    /* 64-bit Windows out of Test Mode, as on Vista and 7. */
    x64 = 1;
    world(10, 0, 0);
    start_options(" NOEXECUTE=OPTIN");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SOURCE && original(0) &&
          strstr(result.report, "Test Mode") && state(NULL));
    /* Removal does not ask what Windows would load now. */
    x64 = 0;
    world(10, 0, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    switch_on(SECURE_BOOT, "UEFISecureBootEnabled", 1);
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0));
    /* An upgrade or a large update of Windows that keeps ours: the next run
     * changes nothing. One that set the mouse back to Windows' driver: the row
     * is ticked and, not running ours, not said to be installed, and the run
     * installs it again. */
    world(10, 0, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && installed() && !result.keep_test_mode);
    fakeinf_driver_key(mouse, "msmouse.inf", "PS2_Inst", "*PNP0F13", "10.0.19041.1", "Microsoft");
    fakeinf.device[mouse].upper_len = 0;
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    {
        const struct setup_device_row *row = shown(DEVICE_PS2);
        CHECK(row && row->selected && !strstr(row->reason, "Installed already."));
    }
    CHECK(result.code == EXIT_RESTART && installed());
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0));
    /* Installed on 7 with I2C, then Windows upgraded: the I2C drivers are
     * neither updated nor rebound, and the removal still gives all back. */
    i2c = 1;
    world(6, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed());
    next_start();
    r.os_major = 10;
    r.os_minor = 0;
    put_package("2.0.0.0", "driver two");
    run(SETUP_UPGRADE, SETUP_INTERACTIVE);
    {
        /* Ours from before is not said to be Windows' own. */
        const struct setup_device_row *row = shown(DEVICE_I2C);
        CHECK(!strstr(result.report, KEPT) && !strcmp(fakeinf.device[bus].driver_version, "1.0.0.0"));
        CHECK(row && !row->selected && !row->can_leave && strstr(row->reason, "Installed already."));
    }
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0));
    i2c = 0;
}

static int unread_said;

static void unread_line(const char *line)
{
    unread_said += strstr(line, "A Windows setting could not be read: ") != NULL;
}

/* What a start check, a give-back and a failed rebind may claim and undo. */
static void setup_given_back(void)
{
    static const int later[] = { 14, 21, 38 }, failed[] = { 22, 28 };
    unsigned i;
    /* After a bind every problem is "did not start" but those that ask for
     * a restart. */
    for (i = 0; i < 3; ++i) {
        world(10, 0, 0);
        refused_mouse = later[i];
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        refused_mouse = 0;
        CHECK(result.code == EXIT_RESTART && installed());
    }
    for (i = 0; i < 2; ++i) {
        world(10, 0, 0);
        refused_mouse = failed[i];
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        refused_mouse = 0;
        CHECK(result.code == EXIT_FAILED && !has_filter("RDCPS2") &&
              !strcmp(fakeinf.device[mouse].inf_path, "msmouse.inf"));
    }
    /* One that was on ours already is not taken back for a code such as
     * that of a disabled device. */
    world(10, 0, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    fakeinf.device[mouse].problem = 22;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && installed());
    /* A node that cannot be read: not said to have started, not taken back. */
    world(10, 0, 0);
    blind_mouse = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    blind_mouse = 0;
    CHECK(result.code == EXIT_RESTART && result.reason == REASON_PENDING && has_filter("RDCPS2"));
    fakeinf.device[mouse].status_fails = 0;
    next_start();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK((result.code == EXIT_DONE || result.code == EXIT_RESTART) && installed());
    /* A setting that cannot be read is named in the log. */
    world(10, 0, 0);
    switch_on("SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State", "UEFISecureBootEnabled", 1);
    add("SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State", "UEFISecureBootEnabled")->type = REG_SZ;
    unread_said = 0;
    ui.detail = unread_line;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    ui.detail = NULL;
    CHECK(installed() && unread_said);
    /* A recorded mouse that an upgrade set back to Windows' driver, and whose
     * driver then does not start: Windows' driver again, not the maker's from
     * before the upgrade. The removal still gives the maker's back. */
    world(10, 0, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed());
    next_start();
    fakeinf_driver_key(mouse, "msmouse.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Microsoft");
    fakeinf.device[mouse].upper_len = 0;
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    refused_mouse = 39;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    refused_mouse = 0;
    CHECK(result.code == EXIT_FAILED && !has_filter("RDCPS2") &&
          !strcmp(fakeinf.device[mouse].inf_path, "msmouse.inf") &&
          !strcmp(fakeinf.device[mouse].driver_version, "5.1.2600.0") && !fakeinf.device[mouse].upper_len &&
          !fakeinf.device[mouse].lower_len && !strstr(result.report, "could not be given back"));
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(result.code == EXIT_RESTART && original(1));
    /* A maker's driver that does not install again while it is there: the
     * record stays, also on a second try, until it goes in. */
    world(5, 1, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    strcpy(fakeinf.device[mouse].fails_from, "oem0.inf");
    for (i = 0; i < 2; ++i) {
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_FAILED && state("removing") &&
              strstr(result.report, "The driver could not be given back for"));
        next_start();
    }
    fakeinf.device[mouse].fails_from[0] = 0;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(result.code == EXIT_RESTART && original(1));
    /* Where Windows chose another maker's driver, a second removal does not
     * take that for the user's own choice: the record names it. The fake
     * chooses no such driver itself, so the choice is written here. */
    world(5, 1, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    fakeinf_driver_key(mouse, "oem7.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Other");
    fakeinf.device[mouse].upper_len = 0;
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    {
        struct value *v = add(RECORD "\\Devices\\000", "Chosen");
        v->type = REG_SZ;
        v->size = sizeof("oem7.inf");
        memcpy(v->data, "oem7.inf", sizeof("oem7.inf"));
    }
    strcpy(fakeinf.device[mouse].fails_from, "oem0.inf");
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && state("removing"));
    next_start();
    fakeinf.device[mouse].fails_from[0] = 0;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(result.code == EXIT_RESTART && original(1));
    /* A recorded pad on a composite device is not bound again, and the
     * removal gives it back. */
    gamepad = 1;
    world(6, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(padusb, "RDCUPAD"));
    next_start();
    {
        static const char both[] = "USB\\DevClass_00\0USB\\COMPOSITE\0";
        memcpy(fakeinf.device[padusb].compatible, both, sizeof(both));
        fakeinf.device[padusb].compatible_len = sizeof(both);
    }
    i = fakeinf.device[padusb].installs;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(fakeinf.device[padusb].installs == i && runs(padusb, "RDCUPAD"));
    /* Also not where Windows has taken it back meanwhile. */
    fakeinf.device[padusb].driver_key = 0;
    fakeinf.device[padusb].service[0] = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(fakeinf.device[padusb].installs == i && !runs(padusb, "RDCUPAD"));
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(!fakeinf.device[padusb].driver_key && original(0));
    /* /restore takes a blocked driver (48) too. */
    world(6, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    fakeinf.device[padusb].problem = 48;
    args.restore = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(setup_view.task == WT_GIVE_BACK && setup_view.plan.items == 1 &&
          view_has(setup_view.plan.item, setup_view.plan.items, WP_REMOVE, WH_DEVICE, WK_GAMEPAD));
    args.restore = 0;
    CHECK(!runs(padusb, "RDCUPAD"));
    gamepad = 0;
}

/* A recorded mouse of another maker, ours on it. */
static void maker_world(void)
{
    world(5, 1, 1);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
}

/* A later product's driver and filter on the mouse, over the record. */
static void over_other(void)
{
    char dir[MAX_PATH], inf[1024];
    maker_world();
    sprintf(dir, "%s\\Inf", base);
    sprintf(inf, other_inf, "Other", "Other", "");             /* the filter is its product's */
    put_file(dir, "oem7.inf", inf);
    add(SERVICE "Later", "ImagePath");
    fakeinf_driver_key(mouse, "oem7.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Other");
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    fakeinf.device[mouse].upper_len = 0;
    fakeinf_device_filters(mouse, 1, "Later");
}

/* What the record keeps: a lookup that fails, a stop around Windows' own
 * choice, and a later install over another product's driver or filter. */
static void setup_kept(void)
{
    static const char *const lookups[] = { "SetupDiBuildDriverInfoList", "SetupDiEnumDriverInfoA",
        "SetupDiGetDriverInfoDetailA", "SetupDiGetDriverInstallParamsA" };
    static unsigned at[64];
    unsigned i, j, n = 0;
    /* Each lookup of a removal failing once: the maker's driver comes back,
     * or the record stays. */
    maker_world();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    for (i = 0; i < fakeinf.traced && n < 64; ++i)
        for (j = 0; j < 4; ++j)
            if (!strcmp(fakeinf.trace[i], lookups[j]))
                at[n++] = i + 1;
    CHECK(n > 0 && n < 64);
    for (i = 0; i < n; ++i) {
        maker_world();
        fakeinf.fault_at = at[i];
        fakeinf.fault_error = ERROR_ACCESS_DENIED;
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        fakeinf.fault_at = 0;
        next_start();
        CHECK(original(1) || state("removing"));
    }
    /* Where the maker's INF offers no driver for the device any more, the
     * removal finishes with Windows' own; with a failed lookup that is not
     * known, and the record stays. */
    for (j = 0; j < 3; ++j) {
        unsigned first = 0;
        for (i = 0; i < 2; ++i) {
            char dir[MAX_PATH], inf[1024], *found;
            maker_world();
            sprintf(dir, "%s\\Inf", base);
            sprintf(inf, other_inf, "Maker", "Maker", "HKR,,UpperFilters,0x00010000,\"MakTP\"");
            while ((found = strstr(inf, "*PNP0F13")) != NULL)
                memcpy(found, "*PNPAAAA", 8);
            while ((found = strstr(inf, "PS2_Inst")) != NULL)
                memcpy(found, "PSX_Inst", 8);
            put_file(dir, "oem0.inf", inf);
            fakeinf.fault_at = i ? first : 0;
            fakeinf.fault_error = ERROR_ACCESS_DENIED;
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            fakeinf.fault_at = 0;
            if (!i) {
                unsigned k;
                for (k = 0; k < fakeinf.traced && !first; ++k)
                    if (!strcmp(fakeinf.trace[k], lookups[j]))
                        first = k + 1;
                CHECK(first && result.code == EXIT_RESTART && !key_there(RECORD));
            } else
                CHECK(result.code == EXIT_FAILED && state("removing"));
        }
    }
    /* Before Windows chooses another driver the record says so. */
    maker_world();
    strcpy(fakeinf.device[mouse].fails_from, "oem0.inf");
    watch_chosen = 1;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    watch_chosen = 0;
    CHECK(result.code == EXIT_FAILED && !strcmp(chosen_at_bind, "msmouse.inf"));
    /* A driver that the user installed since is not the one named: it stays. */
    maker_world();
    fakeinf_driver_key(mouse, "oem7.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Other");
    fakeinf.device[mouse].upper_len = 0;
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    {
        struct value *v = add(RECORD "\\Devices\\000", "Chosen");
        v->type = REG_SZ;
        v->size = sizeof("msmouse.inf");
        memcpy(v->data, "msmouse.inf", sizeof("msmouse.inf"));
    }
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && !strcmp(fakeinf.device[mouse].inf_path, "oem7.inf"));
    /* A stop after the bind: the named one is not the user's own. */
    maker_world();
    fakeinf_driver_key(mouse, "oem7.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Other");
    fakeinf.device[mouse].upper_len = 0;
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    {
        struct value *v = add(RECORD "\\Devices\\000", "Chosen");
        v->type = REG_SZ;
        v->size = sizeof("oem7.inf");
        memcpy(v->data, "oem7.inf", sizeof("oem7.inf"));
    }
    strcpy(fakeinf.device[mouse].fails_from, "oem0.inf");
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && state("removing"));
    /* The last confirmed choice stays named while the next is made. */
    maker_world();
    strcpy(fakeinf.device[mouse].fails_from, "oem0.inf");
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    watch_chosen = 1;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    watch_chosen = 0;
    CHECK(result.code == EXIT_FAILED && !strcmp(kept_at_bind, "msmouse.inf") &&
          !strcmp(chosen_at_bind, "msmouse.inf"));
    /* A removal that stays pending says so each time and does not stop a new
     * installation, after which the maker's driver still comes back. */
    maker_world();
    strcpy(fakeinf.device[mouse].fails_from, "oem0.inf");
    for (i = 0; i < 2; ++i) {
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_FAILED &&
              strstr(result.report, "The driver could not be given back for"));
        next_start();
    }
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK((result.code == EXIT_DONE || result.code == EXIT_RESTART) && installed());
    next_start();
    fakeinf.device[mouse].fails_from[0] = 0;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(result.code == EXIT_RESTART && original(1));
    /* An install over Windows' driver with another product's filter, or over
     * another maker's driver, leaves the first record as it is. */
    for (i = 0; i < 2; ++i) {
        maker_world();
        add(SERVICE "Extra", "ImagePath");
        fakeinf_driver_key(mouse, i ? "oem7.inf" : "msmouse.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0",
                           i ? "Other" : "Microsoft");
        fakeinf.device[mouse].upper_len = 0;
        if (!i)
            fakeinf_device_filters(mouse, 1, "Extra");
        strcpy(fakeinf.device[mouse].service, "i8042prt");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK((result.code == EXIT_DONE || result.code == EXIT_RESTART) && installed());
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(result.code == EXIT_RESTART && !strcmp(fakeinf.device[mouse].inf_path, "oem0.inf"));
    }
    /* So does a first record of Windows' driver with a product's filter. */
    world(5, 1, 0);
    add(SERVICE "Extra", "ImagePath");
    add(SERVICE "Later", "ImagePath");
    fakeinf_device_filters(mouse, 1, "Extra");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(installed());
    next_start();
    fakeinf_driver_key(mouse, "msmouse.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Microsoft");
    fakeinf.device[mouse].upper_len = 0;
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    fakeinf_device_filters(mouse, 1, "Later");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    {
        unsigned used;
        int extra = 0;
        for (used = 0; used < fakeinf.device[mouse].upper_len && fakeinf.device[mouse].upper[used];
             used += (unsigned)strlen(fakeinf.device[mouse].upper + used) + 1)
            extra |= !strcmp(fakeinf.device[mouse].upper + used, "Extra");
        CHECK(result.code == EXIT_RESTART && extra);
    }
    /* A later install over another maker's driver with a filter notes the
     * filter before it takes it out. */
    over_other();
    watch_filters = 1;
    noted_at_bind[0] = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    watch_filters = 0;
    CHECK(!strcmp(noted_at_bind, "Later") && !find(RECORD "\\Devices\\000", "PresentInf"));
    /* After a cut that left that driver without it, a removal gives the
     * filter back, and so does a next install whose driver does not go in. */
    for (i = 0; i < 2; ++i) {
        over_other();
        fakeinf.device[mouse].upper_len = 0;
        {
            static const char path[] = RECORD "\\Devices\\000";
            struct value *v = add(path, "PresentInf");
            v->type = REG_SZ;
            v->size = sizeof("oem7.inf");
            memcpy(v->data, "oem7.inf", sizeof("oem7.inf"));
            v = add(path, "PresentUpper");
            v->type = REG_MULTI_SZ;
            v->size = sizeof("Later\0");
            memcpy(v->data, "Later\0", sizeof("Later\0"));
        }
        if (i) {
            strcpy(fakeinf.device[mouse].fails_from, "oem1.inf");         /* ours, published */
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            fakeinf.device[mouse].fails_from[0] = 0;
            CHECK(result.code == EXIT_FAILED);
        } else {
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            CHECK(result.code == EXIT_RESTART);
        }
        next_start();
        CHECK(!strcmp(fakeinf.device[mouse].inf_path, "oem7.inf") &&
              fakeinf.device[mouse].upper_len && !strcmp(fakeinf.device[mouse].upper, "Later"));
    }
    /* A cut between the two lists: the one that is left does not hide the
     * noted one. */
    over_other();
    fakeinf.device[mouse].upper_len = 0;
    fakeinf_device_filters(mouse, 0, "Later");
    {
        static const char path[] = RECORD "\\Devices\\000";
        struct value *v = add(path, "PresentInf");
        v->type = REG_SZ;
        v->size = sizeof("oem7.inf");
        memcpy(v->data, "oem7.inf", sizeof("oem7.inf"));
        v = add(path, "PresentUpper");
        v->type = REG_MULTI_SZ;
        v->size = sizeof("Later\0");
        memcpy(v->data, "Later\0", sizeof("Later\0"));
    }
    strcpy(fakeinf.device[mouse].fails_from, "oem1.inf");         /* ours, published */
    watch_filters = 1;
    note_broken = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    watch_filters = 0;
    CHECK(!note_broken);
    fakeinf.device[mouse].fails_from[0] = 0;
    CHECK(result.code == EXIT_FAILED && fakeinf.device[mouse].upper_len &&
          !strcmp(fakeinf.device[mouse].upper, "Later"));
    /* A note that cannot be written: the device is not touched. */
    {
        unsigned k, first = 0;
        for (k = 0; k < 2; ++k) {
            over_other();
            fakeinf.fault_at = k ? first : 0;
            fakeinf.fault_error = ERROR_ACCESS_DENIED;
            watch_filters = !k;
            noted_first = 0;
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            fakeinf.fault_at = watch_filters = 0;
            if (!k)
                first = noted_first;
        }
        CHECK(first && result.code == EXIT_FAILED && fakeinf.device[mouse].upper_len &&
              !strcmp(fakeinf.device[mouse].upper, "Later") &&
              !strcmp(fakeinf.device[mouse].inf_path, "oem7.inf"));
    }
}

/* The Test Mode sentence: 64-bit Vista and 7 with a driver to install, not
 * XP x64, not x86, not a removal, not a run that installs nothing. */
static void setup_test_mode(void)
{
    static const unsigned long systems[][3] = { { 6, 0, 1 }, { 6, 1, 1 }, { 5, 2, 1 }, { 6, 0, 0 },
                                                { 6, 1, 0 }, { 5, 1, 0 } };
    unsigned i;
    for (i = 0; i < 6; ++i) {
        int due = i < 2;
        x64 = systems[i][2] != 0;
        world(systems[i][0], systems[i][1], 0);
        answer = 0;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!strstr(plan, KEEP) == !due);
        answer = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && installed() && result.keep_test_mode == due);
        next_start();
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_DONE && !result.keep_test_mode && !strstr(plan, KEEP));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(!result.keep_test_mode && !strstr(plan, KEEP));
    }
    /* A run that failed part way, with one of ours installed, still says it;
     * one that left none does not. */
    x64 = refused = gamepad = 1;
    world(6, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && result.keep_test_mode);
    gamepad = 0;
    tpads = touch = 1;
    world(10, 0, 0);
    refused_mouse = 39;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    refused_mouse = 0;
    CHECK(result.code == EXIT_FAILED && !result.keep_test_mode);
    x64 = refused = tpads = touch = 0;
}

/* A cut left the empty file with which SetupAPI takes a name. It can be
 * another installer's: an interrupted run names it, and it stays. */
static void setup_empty(void)
{
    char path[MAX_PATH], dir[MAX_PATH];
    int k;
    sprintf(dir, "%s\\Inf", base);
    sprintf(path, "%s\\oem8.inf", dir);
    for (k = 0; k < 3; ++k) {
        world(5, 1, 0);
        put_file(dir, "oem8.inf", "");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(installed() && GetFileAttributesA(path) != (DWORD)-1);
        next_start();
        if (k) {
            struct value *v = find(RECORD, "State");
            v->size = (DWORD)sprintf((char *)v->data, k == 1 ? "installing" : "removing") + 1;
        }
        empty_named = 0;
        run(k == 1 ? SETUP_INSTALL : SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(GetFileAttributesA(path) != (DWORD)-1 && empty_named == (k != 0));
        DeleteFileA(path);
    }
}

/* After a cut the new INF is there without its catalog, and Windows then
 * refuses to take it: the running driver keeps its image. */
static void setup_copy_fails(void)
{
    unsigned at, k;
    x64 = kept = 1;
    for (at = 1; at < 400; ++at) {
        world(6, 1, 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        put_package("2.0.0.0", "driver two");
        if (!cut_run(SETUP_INSTALL, at, 0))
            break;
        if (strcmp(fakeinf.trace[fakeinf.traced - 1], "SetupCopyOEMInfA:catalog"))
            continue;
        next_start();
        fakeinf.copy_fails = 1;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_FAILED);
        next_start();
        CHECK(mouse_starts());
        fakeinf.copy_fails = 0;
        for (k = 0; k < 2; ++k) {
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
        }
        CHECK(installed() && mouse_starts());
        at = 1000;
    }
    CHECK(at == 1001);
    x64 = kept = 0;
}

/* A mouse that is away, on the stock INF and with our filter in its list. */
static void setup_token_away(void)
{
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    fakeinf_driver_key(mouse, "msmouse.inf", "PS2_Inst", "*PNP0F13", "5.1.2600.0", "Microsoft");
    fakeinf_device_filters(mouse, 1, "RDCPS2");
    fakeinf.device[mouse].present = 0;
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && !fakeinf.device[mouse].exists && state(NULL) && !published());
}

/* A cut spoiled the compiled copy of the stock INF. Without the INF itself
 * the mouse stays as it is, and a later run finishes. */
static void setup_compiled(void)
{
    char path[MAX_PATH], away[MAX_PATH], inf[MAX_PATH];
    int k;
    sprintf(inf, "%s\\Inf", base);
    for (k = 0; k < 4; ++k) {
        world(k == 1 ? 6 : 5, 1, k == 2);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        put_file(inf, "msmouse.pnf", k == 3 ? "ERR" : "BAD");
        if (k == 2) {
            sprintf(path, "%s\\oem0.inf", inf);
            DeleteFileA(path);
        }
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART);
        next_start();
        sprintf(path, "%s\\msmouse.pnf", inf);
        CHECK(!strcmp(fakeinf.device[mouse].inf_path, "msmouse.inf") && state(NULL) && !published() &&
              GetFileAttributesA(path) == (DWORD)-1);
    }
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    sprintf(path, "%s\\msmouse.inf", inf);
    sprintf(away, "%s\\msmouse.sav", inf);
    MoveFileA(path, away);
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && state("removing") && fakeinf.device[mouse].exists && !has_filter("RDCPS2"));
    next_start();
    CHECK(mouse_starts());
    MoveFileA(away, path);
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(original(0));
}

#define every_role ((1U << X86_ROLE_COUNT) - 1U)

/* A game pad is bound and given back. */
/* The pad as another driver's installation left it. */
static void pad_driver(const char *inf, const char *service)
{
    fakeinf_driver_key(padusb, inf, "Install", PAD_ID, "1.0.0.0", "Microsoft");
    strcpy(fakeinf.device[padusb].service, service);
}

/* A driver that Windows binds after the plan was made and before the change. */
/* The pad's entry says which INF it ran before. */
static int pad_recorded_over(const char *inf)
{
    char name[] = RECORD "\\Devices\\000";
    unsigned i;
    for (i = 0; i < 6; ++i, ++name[sizeof(name) - 2]) {
        const struct value *v = find(name, "Instance");
        if (v && !_stricmp((const char *)v->data, PAD_ID "\\1")) {
            v = find(name, "Inf");
            return v && !strcmp((const char *)v->data, inf);
        }
    }
    return 0;
}

static void pad_binds_late(unsigned ordinal, const char *what)
{
    (void)ordinal;
    if (!strcmp(what, "SetupCopyOEMInfA"))
        pad_driver("xusb21.inf", "xusb21");
    tick(ordinal, what);
}

/* The record holds an entry of this instance. */
static int pad_recorded(const char *instance)
{
    char name[] = RECORD "\\Devices\\000";
    unsigned i;
    for (i = 0; i < 6; ++i, ++name[sizeof(name) - 2]) {
        const struct value *v = find(name, "Instance");
        if (v && !_stricmp((const char *)v->data, instance))
            return 1;
    }
    return 0;
}

static void pad_binding_late(unsigned ordinal, const char *what)
{
    (void)ordinal;
    if (!strcmp(what, "SetupCopyOEMInfA")) {
        fakeinf_driver_key(padusb, NULL, NULL, NULL, NULL, NULL);
        strcpy(fakeinf.device[padusb].service, "xusb21");
    }
    tick(ordinal, what);
}

/* rdc-usb-windows' own pad driver: our service and provider name, an INF this Setup never
 * published. Or a maker's, on the same service. */
static void rdc_package_pad(const char *provider)
{
    char dir[MAX_PATH], inf[1024];
    sprintf(dir, "%s\\Inf", base);
    sprintf(inf, "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=HIDClass\r\nClassGUID=" HIDCLASS "\r\n"
                 "Provider=%%P%%\r\nDriverVer=12/24/2026,0.2.2.0\r\n[Manufacturer]\r\n%%P%%=M,NTamd64\r\n"
                 "[M]\r\nPad=Install," PAD_ID "\r\n[M.NTamd64]\r\nPad=Install," PAD_ID "\r\n[Install]\r\nX=1\r\n[Install.Services]\r\n"
                 "AddService=RDCUPAD,0x00000002,S\r\n[S]\r\nServiceType=1\r\n[Strings]\r\nP=\"%s\"\r\n",
            provider);
    put_file(dir, "oem9.inf", inf);
    fakeinf_driver_key(padusb, "oem9.inf", "Install", PAD_ID, "0.2.2.0", provider);
    strcpy(fakeinf.device[padusb].service, "RDCUPAD");
    fakeinf.next_oem = 10;
}

static void rdc_package_binds_late(unsigned ordinal, const char *what)
{
    (void)ordinal;
    if (!strcmp(what, "SetupCopyOEMInfA"))
        rdc_package_pad("Retro Driver Consortium");
    tick(ordinal, what);
}

/* Binds directly before the first record write after the window: the plan is
 * made and no driver file is copied yet. */
static const char *late_provider;
static void binds_before_copy(unsigned ordinal, const char *what)
{
    if (late_provider && pages && !strcmp(what, "RegFlushKey")) {
        rdc_package_pad(late_provider);
        late_provider = NULL;
    }
    tick(ordinal, what);
}

static int image_holds(const char *text)
{
    char have[32];
    FILE *file = fopen(image[PAD], "rb");
    size_t n;
    if (!file)
        return 0;
    n = fread(have, 1, sizeof(have), file);
    fclose(file);
    return n == strlen(text) && !memcmp(have, text, n);
}

/* What the other package's install finds under the driver's name, and then
 * brings. */
static int found_ours;
static void other_copies(unsigned ordinal, const char *what)
{
    char aside[MAX_PATH + 8];
    sprintf(aside, "%s.was", image[PAD]);
    /* The pad's own install is the one with our file moved beside. */
    if (!strcmp(what, "DIF_INSTALLDEVICE") && GetFileAttributesA(aside) != (DWORD)-1) {
        found_ours |= GetFileAttributesA(image[PAD]) != (DWORD)-1;
        fakeinf_write_file(image[PAD], "theirs");
    }
    tick(ordinal, what);
}

/* The power goes at one of the calls between the move of our file and the
 * other package's own copy. */
static unsigned bare_calls;
static void cut_while_bare(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (GetFileAttributesA(image[PAD]) == (DWORD)-1 && ++bare_calls == cut_at)
        longjmp(dead, 1);
}

static void other_goes(unsigned ordinal, const char *what)
{
    if (!strcmp(what, "DIF_INSTALLDEVICE")) {
        char path[MAX_PATH];
        sprintf(path, "%s\\Inf\\oem9.inf", base);
        DeleteFileA(path);
    }
    binds_before_copy(ordinal, what);
}

/* An earlier driver file of ours, or rdc-usb-windows': other bytes, our name as a version
 * resource writes it. The name lies across the reader's buffers. */
static void marked_image(void)
{
    static const char name[] = "Retro Driver Consortium";
    FILE *file = fopen(image[PAD], "wb");
    unsigned i;
    if (!file) {
        printf("cannot write %s\n", image[PAD]);
        exit(3);
    }
    for (i = 0; i < 1001; ++i)
        fputc('R', file);
    for (i = 0; name[i]; ++i) {
        fputc(name[i], file);
        fputc(0, file);
    }
    fclose(file);
}

static void setup_pads(void)
{
    static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 6, 1 } };
    unsigned i;
    gamepad = 1;
    for (i = 0; i < 3; ++i) {
        x64 = i == 2;
        world(systems[i][0], systems[i][1], 0);
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(result.code == EXIT_RESTART && runs(padusb, "RDCUPAD") && !result.report[0]);
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(!fakeinf.device[padusb].driver_key && original(0));
    }
    /* A composite device with that VID and PID is more than a game pad: Windows
     * keeps it whole. */
    gamepad = 2;
    x64 = 0;
    world(6, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!fakeinf.device[padusb].installs && !runs(padusb, "RDCUPAD") && !result.report[0]);
    gamepad = 1;
    /* One whose driver does not start only after the restart is given back by
     * the next run. */
    x64 = 0;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    refused = 1;
    fakeinf.device[padusb].problem = 10;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_FAILED && !runs(padusb, "RDCUPAD"));
    refused = 0;
    /* That does not keep it out for good. */
    next_start();
    fakeinf.device[padusb].exists = fakeinf.device[padusb].present = 1;
    fakeinf.device[padusb].problem = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(padusb, "RDCUPAD"));
    /* /restore: a device that works, or is away, is left as it is. */
    next_start();
    args.restore = 1;
    asked = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && !asked && runs(padusb, "RDCUPAD"));
    fakeinf.device[padusb].problem = 10;
    fakeinf.device[padusb].present = 0;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && !asked && !_stricmp(fakeinf.device[padusb].service, "RDCUPAD"));
    fakeinf.device[padusb].present = 1;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    args.restore = 0;
    CHECK((result.code == EXIT_DONE || result.code == EXIT_RESTART) && asked == 1 &&
          !runs(padusb, "RDCUPAD"));
    /* The question has its heading and names the device once, by the name the
     * window shows. */
    CHECK(strstr(plan, "Setup gives these devices back") &&
          strstr(plan, "    USB game pad\r\n") &&
          !strstr(strstr(plan, "USB game pad") + 1, "USB game pad") &&
          !strstr(plan, fakeinf.device[padusb].id));
    /* XP and later: a pad that another driver serves stays with it, ticked or not, and is
     * named; the window cannot tick it. */
    for (i = 1; i < 3; ++i) {
        x64 = i == 2;
        world(systems[i][0], systems[i][1], 0);
        pad_driver("xusb21.inf", "xusb21");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!fakeinf.device[padusb].installs && !strcmp(fakeinf.device[padusb].inf_path, "xusb21.inf"));
        CHECK(shown(DEVICE_USB_PAD) && !shown(DEVICE_USB_PAD)->selected &&
              !shown(DEVICE_USB_PAD)->can_leave &&
              !strcmp(shown(DEVICE_USB_PAD)->reason, "Another driver uses it."));
    }
    /* On 2000 a maker's driver is replaced. */
    x64 = 0;
    world(5, 0, 0);
    pad_driver("oem7.inf", "HidUsb");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(padusb, "RDCUPAD") && strcmp(fakeinf.device[padusb].inf_path, "oem7.inf"));
    /* Windows' plain HID driver serves no pad of this list: DualShock 3 and Switch Pro. */
    x64 = 0;
    world(5, 1, 0);
    pad_driver("input.inf", "HidUsb");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(padusb, "RDCUPAD") && pad_recorded(PAD_ID "\\1"));
    /* A maker's INF on the same service keeps its pad. */
    world(5, 1, 0);
    pad_driver("oem7.inf", "HidUsb");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!fakeinf.device[padusb].installs && !strcmp(fakeinf.device[padusb].inf_path, "oem7.inf"));
    world(5, 1, 0);
    pad_driver("input.inf", "HidUsb");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    /* A driver that came after ours keeps the pad, on a later run and on the removal. */
    pad_driver("xusb21.inf", "xusb21");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!strcmp(fakeinf.device[padusb].service, "xusb21"));
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(!strcmp(fakeinf.device[padusb].inf_path, "xusb21.inf") && !key_there(RECORD));
    /* One that Windows binds while Setup asks keeps that driver, on 2000 too. */
    for (i = 0; i < 2; ++i) {
        world(systems[i][0], systems[i][1], 0);
        fakeinf.hook = pad_binds_late;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.hook = NULL;
        CHECK(!fakeinf.device[padusb].installs && !strcmp(fakeinf.device[padusb].service, "xusb21"));
        /* Its entry is marked, not taken out: the numbering keeps no gap. */
        CHECK(!pad_recorded(PAD_ID "\\1") && pad_recorded("-"));
    }
    /* rdc-usb-windows' pad driver is one of ours: taken over and given back, on 2000, XP and
     * x64. Cleared, it stays. With its INF gone the pad ends as one with no driver. A maker's
     * package on the same service is passed over. */
    for (i = 0; i < 3; ++i) {
        char dir[MAX_PATH];
        x64 = i == 2;
        world(systems[i][0], systems[i][1], 0);
        rdc_package_pad("Retro Driver Consortium");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(runs(padusb, "RDCUPAD") && strcmp(fakeinf.device[padusb].inf_path, "oem9.inf") &&
              pad_recorded(PAD_ID "\\1"));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(!strcmp(fakeinf.device[padusb].inf_path, "oem9.inf") && runs(padusb, "RDCUPAD") &&
              !key_there(RECORD) && !result.report[0]);
        /* Their install brought no file here: ours is back under its name. */
        CHECK(image_holds("pad driver"));
        world(systems[i][0], systems[i][1], 0);
        rdc_package_pad("Retro Driver Consortium");
        unpick = 1U << DEVICE_USB_PAD;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!fakeinf.device[padusb].installs && !strcmp(fakeinf.device[padusb].inf_path, "oem9.inf"));
        world(systems[i][0], systems[i][1], 0);
        rdc_package_pad("Retro Driver Consortium");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        next_start();
        sprintf(dir, "%s\\Inf\\oem9.inf", base);
        DeleteFileA(dir);
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(!fakeinf.device[padusb].driver_key && !key_there(RECORD));
        world(systems[i][0], systems[i][1], 0);
        rdc_package_pad("Maker");
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!fakeinf.device[padusb].installs && !strcmp(fakeinf.device[padusb].inf_path, "oem9.inf"));
        CHECK(shown(DEVICE_USB_PAD) && !shown(DEVICE_USB_PAD)->can_leave);
        /* One that Windows binds after the plan was made is recorded before it is taken. */
        world(systems[i][0], systems[i][1], 0);
        fakeinf.hook = rdc_package_binds_late;
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        fakeinf.hook = NULL;
        CHECK(runs(padusb, "RDCUPAD") && strcmp(fakeinf.device[padusb].inf_path, "oem9.inf"));
        CHECK(pad_recorded_over("oem9.inf"));
        next_start();
        run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
        next_start();
        CHECK(!strcmp(fakeinf.device[padusb].inf_path, "oem9.inf"));
    }
    x64 = 0;
    /* rdc-usb-windows' driver put over ours by its own Setup: the next run records it anew. */
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    rdc_package_pad("Retro Driver Consortium");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(padusb, "RDCUPAD") && pad_recorded_over("oem9.inf"));
    next_start();
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(!strcmp(fakeinf.device[padusb].inf_path, "oem9.inf"));
    /* A pad that another maker takes after the plan does not get our driver file. */
    world(5, 1, 0);
    DeleteFileA(image[PAD]);
    late_provider = "Maker";
    fakeinf.hook = binds_before_copy;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.hook = NULL;
    CHECK(!late_provider && !strcmp(fakeinf.device[padusb].inf_path, "oem9.inf") &&
          GetFileAttributesA(image[PAD]) == (DWORD)-1);
    /* What was ours at the plan does not speak for what is bound now. */
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    marked_image();
    late_provider = "Maker";
    fakeinf.hook = binds_before_copy;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.hook = NULL;
    CHECK(!late_provider && !strcmp(fakeinf.device[padusb].inf_path, "oem9.inf") && !image_holds("pad driver") &&
          strstr(result.report, "Another driver uses it"));
    /* A maker's file under our driver's name stays, whether a listed pad uses it or not, and
     * the result says so. One of ours, or rdc-usb-windows', is written over. */
    world(5, 1, 0);
    fakeinf_write_file(image[PAD], "maker");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!fakeinf.device[padusb].installs && image_holds("maker") &&
          strstr(result.report, "Another driver uses it"));
    world(5, 1, 0);
    marked_image();
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(padusb, "RDCUPAD") && image_holds("pad driver"));
    /* A maker's file put there since is not deleted by the removal. */
    next_start();
    fakeinf_write_file(image[PAD], "maker");
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    next_start();
    CHECK(image_holds("maker") && !key_there(RECORD));
    /* A maker's pad on our service would load our file: no pad driver is placed then. */
    world(5, 1, 0);
    DeleteFileA(image[PAD]);
    {
        unsigned second = (unsigned)fakeinf_device(PAD_ID "\\2", -1, PAD_ID, "", SYSTEM, 1);
        fakeinf_driver_key(second, "oem8.inf", "Install", PAD_ID, "1.0.0.0", "Maker");
        strcpy(fakeinf.device[second].service, "RDCUPAD");
    }
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!fakeinf.device[padusb].installs && GetFileAttributesA(image[PAD]) == (DWORD)-1);
    /* Our file is out of the way when rdc-usb-windows' driver goes back, and leaves at the
     * restart. */
    world(5, 1, 0);
    rdc_package_pad("Retro Driver Consortium");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    found_ours = 0;
    fakeinf.hook = other_copies;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    fakeinf.hook = NULL;
    CHECK(!found_ours && image_holds("theirs"));
    {
        unsigned k;
        int goes = 0;
        for (k = 0; k < waits; ++k)
            goes |= strstr(waiting[k].from, "rdcupad.sys.was") != NULL && !waiting[k].to[0];
        CHECK(goes);
    }
    next_start();
    CHECK(image_holds("theirs"));
    /* The driver has its file at the next start wherever the power goes meanwhile. */
    {
        static unsigned at, calls;
        static int kind, came;
        static char left[MAX_PATH + 8];
        /* 1: what is not flushed of the SYSTEM hive goes too. 2: no restart, Setup is run again. */
        for (kind = 0; kind < 3; ++kind) for (at = calls = 0; at <= calls; ++at) {
            world(5, 1, 0);
            sprintf(left, "%s.was", image[PAD]);
            rdc_package_pad("Retro Driver Consortium");
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            bare_calls = 0;
            cut_at = at;
            disk = live;
            memcpy(device_disk, fakeinf.device, sizeof(device_disk));
            if (!setjmp(dead)) {
                fakeinf.hook = cut_while_bare;
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            } else
                fakeinf.open_lists = fakeinf.open_infs = fakeinf.open_keys = 0;
            fakeinf.hook = NULL;
            cut_at = 0;
            if (at && kind == 1) {
                copy_hive(&live, &disk, 1);
                if (!find(PENDING, "PendingFileRenameOperations"))
                    waits = 0;
                memcpy(fakeinf.device, device_disk, sizeof(device_disk));
            }
            if (at && kind == 2) {
                if (GetFileAttributesA(image[PAD]) == (DWORD)-1) {
                    marked_image();             /* as a real driver, it names us */
                    DeleteFileA(left);
                    MoveFileA(image[PAD], left);
                }
                run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
                next_start();
                CHECK(GetFileAttributesA(image[PAD]) != (DWORD)-1 && GetFileAttributesA(left) == (DWORD)-1);
                continue;
            }
            if (!at) {
                calls = bare_calls;
                /* Their install brought no file: ours was back at once. */
                CHECK(image_holds("pad driver"));
            }
            came = kind == 1 && at == calls;    /* theirs is there when the power goes */
            if (came)
                fakeinf_write_file(image[PAD], "theirs");
            next_start();
            CHECK(image_holds(came ? "theirs" : "pad driver") && (GetFileAttributesA(left) != (DWORD)-1) == came);
            if (came) {
                DeleteFileA(left);
                continue;
            }
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            next_start();
            CHECK(image_holds("pad driver") && !strcmp(fakeinf.device[padusb].inf_path, "oem9.inf") &&
                  !key_there(RECORD));
        }
        CHECK(calls > 0);
    }
    /* A file of somebody's beside it is not written over; one of ours is. */
    {
        static char aside[MAX_PATH + 8];
        static int ours;
        for (ours = 0; ours < 2; ++ours) {
            world(5, 1, 0);
            sprintf(aside, "%s.was", image[PAD]);
            rdc_package_pad("Retro Driver Consortium");
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            next_start();
            if (ours) {
                marked_image();
                CopyFileA(image[PAD], aside, FALSE);
                fakeinf_write_file(image[PAD], "pad driver");
            } else
                fakeinf_write_file(aside, "somebody's");
            run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
            next_start();
            CHECK((GetFileAttributesA(aside) != (DWORD)-1) == !ours && image_holds("pad driver") &&
                  !strcmp(fakeinf.device[padusb].inf_path, "oem9.inf"));
            DeleteFileA(aside);
        }
    }
    /* A first installation that fails keeps the record of a driver that came after the plan,
     * until that driver is back. */
    world(5, 1, 0);
    unpick = 1U << DEVICE_PS2;                  /* the pad is all there is to install */
    late_provider = "Retro Driver Consortium";
    refused = 1;
    fakeinf.hook = other_goes;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.hook = NULL;
    refused = 0;
    CHECK(!late_provider && result.code == EXIT_FAILED && pad_recorded_over("oem9.inf"));
    /* One that cannot be read at the change is not touched. */
    world(5, 1, 0);
    fakeinf.hook = pad_binding_late;
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    fakeinf.hook = NULL;
    CHECK(!fakeinf.device[padusb].installs && !strcmp(fakeinf.device[padusb].service, "xusb21"));
    /* A driver that Windows binds while the removal asks stays. */
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    bound_at_question = 1;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    bound_at_question = 0;
    CHECK(!strcmp(fakeinf.device[padusb].service, "xusb21") &&
          !strcmp(fakeinf.device[padusb].inf_path, "xusb21.inf"));
    /* One that is being bound then, with no INF named yet, is not touched either. */
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    next_start();
    bound_at_question = 2;
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    bound_at_question = 0;
    CHECK(!strcmp(fakeinf.device[padusb].service, "xusb21") && !fakeinf.device[padusb].driver_key &&
          strstr(result.report, "The device stays as it is"));
    gamepad = x64 = 0;
}

/* The shipped roles: a found device that gets no driver is named. */
static void setup_held(void)
{
    static const char pads[] = "Not possible now: Driver for USB game pads.";
    static const char keys[] = "Not possible now: Driver for I2C keyboards.";
    /* A Setup without the keyboard and game pad roles. */
    inf_setup_roles = every_role & ~((1U << X86_HIDK) | (1U << X86_PAD2) | (1U << X86_PADX));
    gamepad = i2c = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && !fakeinf.device[padusb].driver_key);
    CHECK(strstr(result.report, pads) && strstr(result.report, keys));
    gamepad = 0;
    keys_only = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(strstr(result.report, keys) && !strstr(result.report, "not a keyboard or pointing device"));
    keys_only = i2c = 0;
    /* The shipped roles hold neither back. */
    inf_setup_roles = 0;
    gamepad = i2c = 1;
    world(5, 1, 0);
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(runs(padusb, "RDCUPAD") && !result.report[0]);
    gamepad = i2c = 0;
}

/* Windows' HID drivers are not there and Windows does not bring them: a
 * HID minidriver is never bound, and the file step is not skipped. */
static void setup_hidfiles(void)
{
    static const char *const gone[] = { "hidclass.sys", "hidparse.sys" };
    static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 5, 2 } };
    char path[MAX_PATH];
    unsigned i, k;
    gamepad = 1;
    for (i = 0; i < 3; ++i)
        for (k = 0; k < 2; ++k) {
            world(systems[i][0], systems[i][1], 0);
            sprintf(path, "%s\\System32\\drivers\\%s", base, gone[k]);
            CHECK(DeleteFileA(path));
            run(SETUP_INSTALL, SETUP_INTERACTIVE);
            CHECK(!runs(padusb, "RDCUPAD") && !fakeinf.device[padusb].driver_key);
            CHECK(strstr(result.report, "hidclass.sys"));
            CHECK(fakeinf_trace_find("DIF_INSTALLDEVICEFILES", 1));
        }
    gamepad = 0;
    touch = 1;
    world(5, 1, 0);
    sprintf(path, "%s\\System32\\drivers\\hidclass.sys", base);
    CHECK(DeleteFileA(path));
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(!runs(screen[0], "RDCTOUCH") && strstr(result.report, "hidclass.sys"));
    touch = 0;
    touch = tpads = 1;
    for (i = 0; i < 2; ++i) {
        world(5, i, 0);
        sprintf(path, "%s\\System32\\drivers\\hidparse.sys", base);
        CHECK(DeleteFileA(path));
        run(SETUP_INSTALL, SETUP_INTERACTIVE);
        CHECK(!strcmp(fakeinf.device[screen[0]].service, "HidUsb") && strstr(result.report, "hidparse.sys"));
    }
    touch = tpads = 0;
}

#define SERIAL_PARAMETERS "Software\\RDC\\WinHid\\Serial\\Parameters"
#define SERIAL_FIT SERIAL_PARAMETERS "\\Calibration\\serial-com2"

static void set_text(const char *path, const char *name, const char *data)
{
    struct value *v = add(path, name);
    v->type = REG_SZ;
    v->size = (DWORD)strlen(data) + 1;
    strcpy((char *)v->data, data);
}

static const char *edit_at_step;

/* Registry Editor, while Setup works on a driver. */
static void hand_edit(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (edit_at_step && strstr(what, "SetupCopyOEMInfA")) {
        set_text("Software\\RDC\\WinHid\\Serial\\Parameters", "SerialTouch", edit_at_step);
        edit_at_step = NULL;
    }
}

static void r_gone(const char *path, const char *name)
{
    struct value *v = find(path, name);
    if (v)
        drop(&live, (unsigned)(v - live.value));
}

static void unplug(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (strstr(what, "SetupCopyOEMInfA"))
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM9");
}

static void unplug_writing(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (strstr(what, "RegSetValue"))
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM9");
}

static int left_pending;

/* Whether a removal ever notes a write to put back. */
static void note_leaving(unsigned ordinal, const char *what)
{
    tick(ordinal, what);
    if (find("Software\\RDC\\WinHid\\Setup\\Serial", "Pending"))
        left_pending = 1;
}

static void set_by_hand(const char *value)
{
    set_text("Software\\RDC\\WinHid\\Serial\\Parameters", "SerialTouch", value);
}

static int holds(const char *path, const char *name, const char *data)
{
    struct value *v = find(path, name);
    return data ? v && v->type == REG_SZ && !strcmp((char *)v->data, data) : !v;
}

static int has_item(const char *name)
{
    unsigned i;
    for (i = 0; i < 8; ++i)
        if (!strcmp(menu[i], name))
            return 1;
    return 0;
}

/* A PC with two serial ports and, with alone, nothing else to drive. */
static void serial_world(unsigned long major, unsigned long minor, int alone)
{
    world(major, minor, 0);
    set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial0", "COM1");
    set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM2");
    set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial2", "COM3");
    if (alone)
        fakeinf.device[mouse].exists = fakeinf.device[mouse].present = 0;
}

static void serial_run(enum setup_operation operation, int serial, const char *choice, int purge)
{
    args.serial = serial;
    strcpy(args.request.serial, choice);
    args.request.purge = purge;
    run(operation, SETUP_INTERACTIVE);
    args.serial = 0;
    args.request.serial[0] = 0;
    args.request.purge = 0;
}

/* The reader has its port and starts at the next logon. */
static int serial_is(const char *port)
{
    return holds(SERIAL_PARAMETERS, "SerialTouch", port) && state("installed") && programs_are(1) &&
           has_item("Calibrate touch screen") && find("Software\\RDC\\WinHid", "TouchHoldTime") &&
           find("Software\\RDC\\WinHid", "TouchEnable");
}

static int serial_gone(void)
{
    return state(NULL) && programs_are(0) && holds(SERIAL_PARAMETERS, "SerialTouch", NULL) &&
           !key_there("Software\\RDC\\WinHid\\Setup");
}

#define SERIAL_RECORD_KEY "Software\\RDC\\WinHid\\Setup\\Serial"

/* A change of port that is cancelled in Windows' own question, and one
 * whose reader cannot be installed. */
static void serial_not_changed(unsigned long major, unsigned long minor)
{
    char path[MAX_PATH];
    unsigned at = 0;
    int pass;
    for (pass = 0; pass < 2; ++pass) {
        serial_world(major, minor, 0);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        next_start();
        put_package("2.0.0.0", "driver two");
        if (pass) {
            fakeinf.fault_at = at;
            fakeinf.fault_error = 0x800B0109UL;
            fakeinf.policy_machine = 1;
        }
        serial_run(SETUP_UPGRADE, 1, "COM3", 0);
        fakeinf.fault_at = 0;
        if (!pass)
            at = fakeinf_trace_find("SetupCopyOEMInfA", 1);
    }
    CHECK(at && result.reason == REASON_CANCELLED &&
          holds(SERIAL_PARAMETERS, "SerialTouch", "COM2") &&
          holds(SERIAL_RECORD_KEY, "Port", "COM2") && holds(SERIAL_RECORD_KEY, "Pending", NULL));
    serial_run(SETUP_UPGRADE, 0, "", 0);
    CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM2"));

    /* A port that goes while Windows installs a driver: the failed choice
     * is not applied by a later run. */
    serial_world(major, minor, 0);
    fakeinf.hook = unplug;
    serial_run(SETUP_INSTALL, 1, "COM2", 0);
    CHECK(result.code == EXIT_FAILED && holds(SERIAL_PARAMETERS, "SerialTouch", NULL) &&
          !find("Software\\RDC\\WinHid", "TouchHoldTime") &&
          holds(SERIAL_RECORD_KEY, "Port", NULL) && holds(SERIAL_RECORD_KEY, "Pending", NULL));
    set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM2");
    next_start();
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL));

    /* A port that goes during a repair that writes nothing. */
    serial_world(major, minor, 0);
    serial_run(SETUP_INSTALL, 1, "COM2", 0);
    next_start();
    fakeinf.hook = unplug_writing;
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(result.code == EXIT_PENDING && result.reason == REASON_SERIAL);

    serial_world(major, minor, 1);
    set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
    sprintf(path, "%s\\RDCHMON.EXE", package);
    CHECK(DeleteFileA(path));
    serial_run(SETUP_INSTALL, 1, "COM3", 0);
    CHECK(result.code == EXIT_FAILED && holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
    put_package("1.0.0.0", "driver one");
}

static void setup_serial(void)
{
    static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 6, 1 } };
    unsigned i;
    programs = 1;
    for (i = 0; i < 3; ++i) {
        x64 = i == 2;
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        CHECK(result.code == EXIT_RESTART && !result.report[0] && serial_is("COM2"));
        CHECK(strstr(text, "Driver for serial touch screens\r\n    COM2\r\n"));
        next_start();
        /* A later run keeps the choice and changes nothing. */
        serial_run(SETUP_UPGRADE, 0, "", 0);
        CHECK(result.code == EXIT_DONE && serial_is("COM2"));
        serial_run(SETUP_INSTALL, 1, "COM3 9600 pm6000", 0);
        CHECK(result.code == EXIT_RESTART && serial_is("COM3 9600 penmount6000"));
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(result.code == EXIT_RESTART && serial_gone());
        /* Calibration and settings stay without /purge. */
        CHECK(find(SERIAL_FIT, "TouchCalData") && find("Software\\RDC\\WinHid", "TouchHoldTime"));

        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(serial_gone() && !key_there("Software\\RDC\\WinHid\\Serial") &&
              !find("Software\\RDC\\WinHid", "TouchHoldTime") && !find("Software\\RDC\\WinHid", "TouchEnable"));

        /* What was there before Setup comes back, and a value of the user's
         * own stays as it is. */
        serial_world(systems[i][0], systems[i][1], 1);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
        add("Software\\RDC\\WinHid", "TouchHoldTime")->type = REG_DWORD;
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        serial_run(SETUP_INSTALL, 1, "COM3", 0);
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo") && find("Software\\RDC\\WinHid", "TouchHoldTime"));
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM2 mtouch");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(result.code == EXIT_DONE && serial_is("COM2 mtouch"));
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM2 mtouch"));

        /* Beside another device: /noserial takes only the screen out. */
        serial_world(systems[i][0], systems[i][1], 0);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        next_start();
        CHECK(serial_is("COM2") && has_filter("RDCPS2"));
        next_start();
        serial_run(SETUP_INSTALL, -1, "", 0);
        CHECK(!asks_installs && strstr(plan, "Continue?") && !strstr(plan, "Install?") &&
              strstr(plan, "Removed: driver for serial touch screens"));
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL) && !has_item("Calibrate touch screen") &&
              has_filter("RDCPS2") && programs_are(1) && !find("Software\\RDC\\WinHid\\Setup\\Serial", "Port"));
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        next_start();
        CHECK(original(0));

        /* /noserial where serial touch is the only thing. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        CHECK(asks_installs && strstr(plan, "Install?"));
        /* The record of a cut run: a removal is still headed as one. */
        CHECK(find(RECORD, "State") != NULL);
        if (find(RECORD, "State")) {
            find(RECORD, "State")->size = sizeof("installing");
            strcpy((char *)find(RECORD, "State")->data, "installing");
        }
        serial_run(SETUP_INSTALL, -1, "", 0);
        CHECK(!strstr(plan, "An earlier installation was interrupted"));
        CHECK(!asks_installs && strstr(plan, "Remove?") && !strstr(plan, "Install?") &&
              strstr(plan, "Setup removes the driver for serial touch screens."));
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL) && !has_item("Calibrate touch screen") &&
              state("installed"));

        serial_not_changed(systems[i][0], systems[i][1]);

        /* A port that is gone does not stop an upgrade. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM9");
        serial_run(SETUP_UPGRADE, 0, "", 0);
        CHECK(result.code == EXIT_PENDING && result.reason == REASON_SERIAL &&
              strstr(result.report, "serial port") && serial_is("COM2"));
        /* Two changes cut before their write: Setup's first value is still
         * its own. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM1", 0);
        set_text(SERIAL_RECORD_KEY, "Port", "COM3");
        set_text(SERIAL_RECORD_KEY, "Pending", "COM1|COM3");
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL));
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM1", 0);
        set_text(SERIAL_RECORD_KEY, "Port", "COM2");
        set_text(SERIAL_RECORD_KEY, "Pending", "COM1|COM2");
        serial_run(SETUP_INSTALL, 1, "COM3", 0);
        CHECK(serial_is("COM3"));
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL));
        /* A value set by hand back to an earlier one of Setup's stays. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM1", 0);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1");
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM1"));
        /* So does one set while a cut change waits. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_RECORD_KEY, "Port", "COM3");
        set_text(SERIAL_RECORD_KEY, "Pending", "COM2|COM3");
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
        /* A cut change is completed by a run without the switch. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "COM2|COM3");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(serial_is("COM3"));
        /* A purge keeps the calibration of a screen set up before Setup. */
        serial_world(systems[i][0], systems[i][1], 1);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(find(SERIAL_FIT, "TouchCalData") && holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
        /* The window shows the port a cut change goes on with. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "COM2|COM3");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(offered_serial == 1 && !strcmp(offered_port, "COM3") && serial_is("COM3"));
        /* A value set by hand while the question stands stays. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "COM2|COM3");
        edit_at_question = "COM1 elo";
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
        edit_at_question = NULL;
        CHECK(!find(SERIAL_RECORD_KEY, "Pending") && holds(SERIAL_RECORD_KEY, "Port", "COM2"));
        /* What the given-up change would have written is not Setup's. */
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM3");
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM3"));
        /* A cut change in an unfinished installation is completed too. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "COM2|COM3");
        set_text("Software\\RDC\\WinHid\\Setup", "State", "installing");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(serial_is("COM3"));
        /* A removal cut after the port was given back, then Setup again. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text("Software\\RDC\\WinHid\\Setup", "State", "removing");
        set_text(SERIAL_RECORD_KEY, "Pending", "|COM2");
        r_gone(SERIAL_PARAMETERS, "SerialTouch");
        /* A port that is away at first is taken once it is there again. */
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM9");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL));
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM2");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(serial_is("COM2"));
        /* A value set by hand while that question stands stays. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text("Software\\RDC\\WinHid\\Setup", "State", "removing");
        set_text(SERIAL_RECORD_KEY, "Pending", "|COM2");
        r_gone(SERIAL_PARAMETERS, "SerialTouch");
        edit_at_question = "COM1 elo";
        serial_run(SETUP_INSTALL, 0, "", 0);
        edit_at_question = NULL;
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
        /* A screen set up by hand after /noserial keeps its calibration. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        serial_run(SETUP_INSTALL, -1, "", 0);
        CHECK(result.code == EXIT_RESTART);
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(find(SERIAL_FIT, "TouchCalData"));
        /* So does one set up by hand between two runs. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(find(SERIAL_FIT, "TouchCalData") && holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
        /* One set up by hand before a new choice is the one given back. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_INSTALL, 1, "COM3", 0);
        CHECK(serial_is("COM3"));
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(find(SERIAL_FIT, "TouchCalData") && holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
        /* A cut after the port was written, and the port away at the rerun. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text("Software\\RDC\\WinHid\\Setup", "State", "installing");
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM9");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(result.code == EXIT_PENDING && result.reason == REASON_SERIAL);
        /* A value deleted between two choices does not come back. */
        serial_world(systems[i][0], systems[i][1], 1);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        r_gone(SERIAL_PARAMETERS, "SerialTouch");
        serial_run(SETUP_INSTALL, 1, "COM3", 0);
        serial_run(SETUP_INSTALL, -1, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL));
        /* A cut removal run again as an installation with the port away. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text("Software\\RDC\\WinHid\\Setup", "State", "removing");
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial1", "COM9");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(result.code == EXIT_PENDING && result.reason == REASON_SERIAL);
        /* A port that goes while Windows works is not written. */
        serial_world(systems[i][0], systems[i][1], 0);
        fakeinf.hook = unplug;
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        fakeinf.hook = NULL;
        CHECK(result.code == EXIT_FAILED && holds(SERIAL_PARAMETERS, "SerialTouch", NULL));
        /* A cut write whose port is away is not reported as done. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "COM2|COM3");
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial2", "COM9");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(result.code == EXIT_PENDING && result.reason == REASON_SERIAL &&
              holds(SERIAL_PARAMETERS, "SerialTouch", "COM2"));
        /* Another driver's restart does not hide it. */
        serial_world(systems[i][0], systems[i][1], 0);
        serial_run(SETUP_INSTALL, 0, "", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "|COM3");
        set_text("HARDWARE\\DEVICEMAP\\SERIALCOMM", "\\Device\\Serial2", "COM9");
        put_package("2.0.0.0", "driver two");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(result.code == EXIT_PENDING && result.reason == REASON_SERIAL && result.restart);
        /* A reader the user switched off stays off after a cut removal. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "");
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "") && state(NULL));
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "");
        fakeinf.hook = note_leaving;
        left_pending = 0;
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        fakeinf.hook = NULL;
        CHECK(!left_pending);
        /* The /purge of a removal given up does not stay. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        add(SERIAL_RECORD_KEY, "Purge")->type = REG_DWORD;
        add(SERIAL_RECORD_KEY, "Purge")->size = 4;
        add(SERIAL_RECORD_KEY, "Purge")->data[0] = 1;
        set_text("Software\\RDC\\WinHid\\Setup", "State", "removing");
        serial_run(SETUP_INSTALL, 0, "", 0);
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(serial_gone() && find(SERIAL_FIT, "TouchCalData"));
        /* A calibration made between two choices is kept by a purge. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        serial_run(SETUP_INSTALL, -1, "", 0);
        set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_INSTALL, 1, "COM3", 0);
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(find(SERIAL_FIT, "TouchCalData") && holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
        /* /noserial ends a first choice whose write was cut. */
        serial_world(systems[i][0], systems[i][1], 0);
        serial_run(SETUP_INSTALL, 0, "", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "|COM2");
        serial_run(SETUP_INSTALL, -1, "", 0);
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL));
        /* A cut first choice: a switchless run of an unfinished installation
         * completes it, the cleared box ends it, and a cut /noserial stays. */
        serial_world(systems[i][0], systems[i][1], 0);
        serial_run(SETUP_INSTALL, 0, "", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "|COM2 19200 penmount3000");
        set_text("Software\\RDC\\WinHid\\Setup", "State", "installing");
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(serial_is("COM2 19200 penmount3000"));
        serial_world(systems[i][0], systems[i][1], 0);
        serial_run(SETUP_INSTALL, 0, "", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "COM1 19200 penmount6000|COM2 19200 penmount3000");
        serial_pick = "";
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL) && !find(SERIAL_RECORD_KEY, "Pending"));
        serial_world(systems[i][0], systems[i][1], 0);
        serial_run(SETUP_INSTALL, 0, "", 0);
        set_text(SERIAL_RECORD_KEY, "Pending", "|COM2");
        add(SERIAL_RECORD_KEY, "Off")->type = REG_DWORD;
        add(SERIAL_RECORD_KEY, "Off")->size = 4;
        add(SERIAL_RECORD_KEY, "Off")->data[0] = 1;
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", NULL) && !find(SERIAL_RECORD_KEY, "Pending"));
        /* A value set by hand while the drivers go in stays. */
        serial_world(systems[i][0], systems[i][1], 0);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        /* Before a restart, so that no loaded image ends the run early. */
        set_text(SERIAL_RECORD_KEY, "Pending", "COM2|COM3");
        put_package("2.0.0.0", "driver two");
        edit_at_step = "COM1 elo";
        fakeinf.hook = hand_edit;
        serial_run(SETUP_INSTALL, 0, "", 0);
        fakeinf.hook = NULL;
        CHECK(!edit_at_step && !find(SERIAL_RECORD_KEY, "Pending"));
        CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo"));
        /* A cut removal with /purge is still a purge. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        add(SERIAL_FIT, "TouchCalData");
        add(SERIAL_RECORD_KEY, "Purge")->type = REG_DWORD;
        add(SERIAL_RECORD_KEY, "Purge")->size = 4;
        add(SERIAL_RECORD_KEY, "Purge")->data[0] = 1;
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(serial_gone() && !find(SERIAL_FIT, "TouchCalData"));
        /* Calibration of before Setup also stays after /noserial, and where
         * the value had been cleared. */
        serial_world(systems[i][0], systems[i][1], 1);
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        serial_run(SETUP_INSTALL, -1, "", 0);
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(find(SERIAL_FIT, "TouchCalData"));
        /* A cut /noserial /purge is still a purge when it goes on. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        add(SERIAL_FIT, "TouchCalData");
        add(SERIAL_RECORD_KEY, "Off")->type = REG_DWORD;
        add(SERIAL_RECORD_KEY, "Off")->size = 4;
        add(SERIAL_RECORD_KEY, "Off")->data[0] = 2;
        serial_run(SETUP_INSTALL, 0, "", 0);
        CHECK(!find(SERIAL_FIT, "TouchCalData") && holds(SERIAL_PARAMETERS, "SerialTouch", NULL));
        /* A purge leaves calibration that Setup never had to do with. */
        serial_world(systems[i][0], systems[i][1], 0);
        add(SERIAL_FIT, "TouchCalData");
        serial_run(SETUP_INSTALL, 0, "", 0);
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(find(SERIAL_FIT, "TouchCalData"));
        /* /noserial then a purge: the settings Setup wrote go. */
        serial_world(systems[i][0], systems[i][1], 0);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        serial_run(SETUP_INSTALL, -1, "", 0);
        serial_run(SETUP_UNINSTALL, 0, "", 1);
        CHECK(!key_there("Software\\RDC\\WinHid\\Serial") && !find("Software\\RDC\\WinHid", "TouchHoldTime"));
        /* The window of a removal has no boxes. */
        serial_world(systems[i][0], systems[i][1], 1);
        serial_run(SETUP_INSTALL, 1, "COM2", 0);
        serial_pick = "";
        serial_run(SETUP_UNINSTALL, 0, "", 0);
        CHECK(serial_pick && serial_gone());
        serial_pick = NULL;
    }
    x64 = 0;
    programs = 0;
}

static void refused_port(const char *choice)
{
    serial_run(SETUP_INSTALL, 1, choice, 0);
    CHECK(result.code == EXIT_REFUSED && holds(SERIAL_PARAMETERS, "SerialTouch", NULL) && state(NULL) &&
          !find(RUN, "RdcHidMon") && !find("Software\\RDC\\WinHid", "TouchHoldTime"));
}

/* The same through the window, which a run without switches shows. */
static void setup_serial_window(void)
{
    programs = 1;
    serial_world(5, 1, 1);
    serial_pick = "COM2 auto";
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(result.code == EXIT_RESTART && serial_is("COM2 auto"));
    /* Untouched: the box is set and the value stays as the user set it. */
    set_text(SERIAL_PARAMETERS, "SerialTouch", "COM2 elo");
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(offered_serial == 1 && result.code == EXIT_DONE && serial_is("COM2 elo"));
    serial_pick = "COM3 elo";
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(serial_is("COM3 elo"));
    /* Clearing the box gives back the value the user had set, and its item. */
    serial_pick = "";
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(holds(SERIAL_PARAMETERS, "SerialTouch", "COM2 elo") && has_item("Calibrate touch screen"));
    /* A port that cannot be used installs nothing. */
    serial_world(5, 1, 1);
    serial_pick = "COM4 auto";
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SERIAL && state(NULL) &&
          holds(SERIAL_PARAMETERS, "SerialTouch", NULL));
    /* It is said in the window, from which the user can go back. */
    CHECK(asked == 1 && strstr(plan, "No touch screen can be used on this serial port."));
    serial_world(5, 1, 0);
    serial_pick = "COM4 auto";
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(result.code == EXIT_REFUSED && result.reason == REASON_SERIAL && state(NULL) && original(0));
    /* Nothing found and the box left alone. */
    serial_world(5, 1, 1);
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(!offered_serial && result.code == EXIT_REFUSED && result.reason == REASON_EVIDENCE && state(NULL));
    /* A change of a device row alone does not ask for the port again, which
     * the debugger has taken in the meantime. */
    serial_world(5, 1, 1);
    serial_pick = "COM2 auto";
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(serial_is("COM2 auto"));
    /* A game pad is plugged in afterwards. */
    next_start();
    gamepad = 1;
    padusb = (unsigned)fakeinf_device(PAD_ID "\\1", -1, PAD_ID, "", SYSTEM, 1);
    start_options(" NOEXECUTE=OPTIN DEBUG DEBUGPORT=COM2 BAUDRATE=115200");
    unpick = 1U << DEVICE_USB_PAD;
    serial_run(SETUP_INSTALL, 0, "", 0);
    CHECK(shown(DEVICE_USB_PAD) && shown(DEVICE_USB_PAD)->found && !shown(DEVICE_USB_PAD)->selected &&
          result.code != EXIT_REFUSED && !runs(padusb, "RDCUPAD") &&
          !strstr(plan, "No touch screen can be used on this serial port."));
    gamepad = 0;
    programs = 0;
}

static void setup_serial_refused(void)
{
    int port, part;
    programs = 1;
    serial_world(5, 1, 1);
    refused_port("COM4");
    CHECK(result.reason == REASON_SERIAL);
    serial_world(5, 1, 1);
    start_options(" NOEXECUTE=OPTIN DEBUG DEBUGPORT=COM2 BAUDRATE=115200");
    refused_port("COM2");
    serial_run(SETUP_INSTALL, 1, "COM1", 0);
    CHECK(result.code == EXIT_RESTART);
    /* From Vista on only a port the options name is told this way. */
    serial_world(6, 1, 1);
    start_options(" DEBUG DEBUGPORT=COM1");
    refused_port("COM1");
    serial_run(SETUP_INSTALL, 1, "COM2", 0);
    CHECK(result.code == EXIT_RESTART);
    serial_world(5, 1, 1);
    start_options(" DEBUG");
    refused_port("COM1");
    refused_port("COM2");
    serial_run(SETUP_INSTALL, 1, "COM3", 0);
    CHECK(result.code == EXIT_RESTART);
    serial_world(6, 1, 1);
    start_options(" NODEBUG DEBUGPORT=COM2");
    serial_run(SETUP_INSTALL, 1, "COM2", 0);
    CHECK(result.code == EXIT_RESTART);
    /* Another boot entry of boot.ini, or a file that cannot be read. */
    boot_debugger = 1;
    serial_world(5, 1, 1);
    refused_port("COM2");
    boot_debugger = -1;
    serial_world(5, 0, 1);
    refused_port("COM2");
    /* Vista and 7 have no boot.ini. */
    serial_world(6, 0, 1);
    serial_run(SETUP_INSTALL, 1, "COM2", 0);
    CHECK(result.code == EXIT_RESTART);
    boot_debugger = 0;
    /* A serial mouse on the port, or one whose port cannot be told. */
    serial_world(5, 1, 1);
    port = fakeinf_device("ACPI\\PNP0501\\2", -1, "*PNP0501", "", SYSTEM, 1);
    part = fakeinf_device("SERENUM\\PNP0F0C\\3", port, "SERENUM\\PNP0F0C", "", MOUSE, 1);
    strcpy(fakeinf.device[part].service, "sermouse");
    set_text("SYSTEM\\CurrentControlSet\\Enum\\ACPI\\PNP0501\\2\\Device Parameters", "PortName", "COM2");
    refused_port("COM2");
    serial_run(SETUP_INSTALL, 1, "COM1", 0);
    CHECK(result.code == EXIT_RESTART);
    serial_world(5, 1, 1);
    part = fakeinf_device("ROOT\\*PNP0F0C\\0000", -1, "*PNP0F0C", "", MOUSE, 1);
    strcpy(fakeinf.device[part].service, "sermouse");
    refused_port("COM2");
    programs = 0;
}

/* A run that was cut is completed by the next one, and the port is given
 * back afterwards. */
static void setup_cut_serial(void)
{
    static const unsigned long systems[][2] = { { 5, 0 }, { 6, 1 } };
    unsigned at, os, what;
    int lost, cut, before = errors;
    programs = 1;
    /* what: 0 install, 1 change of port, 2 removal, 3 /noserial, 4 a change
     * that is not run again, 5 one finished by a run without the switch,
     * 6 a removal followed by an installation without it. */
    for (os = 0; os < 2; ++os)
        for (x64 = os == 1, what = 0; what < 7; ++what)
            for (lost = 0; lost < 4; ++lost)
                /* Every call where nothing is lost; wider steps with a lost hive. */
                for (at = 1; errors < before + 8; at += lost ? 3 : 1) {
                    serial_world(systems[os][0], systems[os][1], 1);
                    set_text(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo");
                    if (what) {
                        serial_run(SETUP_INSTALL, 1, "COM2", 0);
                        next_start();
                    }
                    args.serial = what == 2 || what == 6 ? 0 : what == 3 ? -1 : 1;
                    strcpy(args.request.serial, what == 0 ? "COM2" : what == 2 || what == 3 || what == 6 ? "" : "COM3");
                    cut = cut_run(what == 2 || what == 6 ? SETUP_UNINSTALL : SETUP_INSTALL, at, lost);
                    args.serial = 0;
                    args.request.serial[0] = 0;
                    if (!cut && !lost)
                        break;
                    next_start();
                    /* The same command again. */
                    if (what == 4)
                        serial_run(SETUP_UNINSTALL, 0, "", 0);
                    else if (what == 5) {
                        serial_run(SETUP_INSTALL, 0, "", 0);
                        next_start();
                        if (!state("installed") || (!find(SERIAL_RECORD_KEY, "Port") ||
                            !holds(SERIAL_PARAMETERS, "SerialTouch",
                                   (char *)find(SERIAL_RECORD_KEY, "Port")->data))) {
                            ++errors;
                            printf("%s FAIL cut %u lost %d os %lu what %u: %s\n", current, at, lost,
                                   systems[os][0], what, result.report);
                        }
                        serial_run(SETUP_UNINSTALL, 0, "", 0);
                    } else if (what == 6) {
                        /* A cut at the very end has taken the choice with it. */
                        if (!state(NULL) && find(SERIAL_RECORD_KEY, "Port")) {
                            serial_run(SETUP_INSTALL, 0, "", 0);
                            next_start();
                            if (!serial_is("COM2")) {
                                ++errors;
                                printf("%s FAIL cut %u lost %d os %lu what %u: %s\n", current, at, lost,
                                       systems[os][0], what, result.report);
                            }
                            serial_run(SETUP_UNINSTALL, 0, "", 0);
                        } else if (!state(NULL))
                            serial_run(SETUP_UNINSTALL, 0, "", 0);
                    } else if (what == 2) {
                        if (!state(NULL))
                            serial_run(SETUP_UNINSTALL, 0, "", 0);
                    } else {
                        serial_run(SETUP_INSTALL, what == 3 ? -1 : 1, what == 0 ? "COM2" : what == 1 ? "COM3" : "", 0);
                        next_start();
                        if (what == 3 ? !holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo") :
                                        !serial_is(what == 1 ? "COM3" : "COM2")) {
                            ++errors;
                            printf("%s FAIL cut %u lost %d os %lu what %u: %s\n", current, at, lost,
                                   systems[os][0], what, result.report);
                        }
                        serial_run(SETUP_UNINSTALL, 0, "", 0);
                    }
                    next_start();
                    if (!holds(SERIAL_PARAMETERS, "SerialTouch", "COM1 elo") || !state(NULL) || !programs_are(0)) {
                        ++errors;
                        printf("%s FAIL cut %u lost %d os %lu what %u: not given back: %s\n", current, at,
                               lost, systems[os][0], what, result.report);
                    }
                    if (!cut)
                        break;
                }
    CHECK(at > 1);
    x64 = 0;
    programs = 0;
}

/* What an install and a removal write to RDCHINST.LOG beyond the report,
 * through setuplog.c. With SETUP_SAMPLE_LOG set the lines are printed. */
static void setup_log_lines_of_a_run(void)
{
    static char text[256 * 1024];
    char path[MAX_PATH];
    HANDLE file;
    DWORD got = 0;
    const char *removal;

    sprintf(path, "%s\\RDCHINST.LOG", base);
    file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CHECK(file != INVALID_HANDLE_VALUE);
    programs = 1;
    world(5, 1, 0);
    setup_log_to(file);
    ui.detail = setup_log_line;
    ui.describe = setup_log_describe;
    setup_log_start("0.0.1.0", "", "D:\\NT-X86");
    run(SETUP_INSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART && installed());
    setup_log_end(result.code, result.reason, 1, result.restart, 0);
    next_start();
    setup_log_line("---- removal ----");
    setup_log_start("0.0.1.0", " /uninstall", "D:\\NT-X86");
    run(SETUP_UNINSTALL, SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_RESTART);
    setup_log_end(result.code, result.reason, 1, result.restart, 0);
    ui.detail = NULL;
    ui.describe = NULL;
    setup_log_to(NULL);
    SetFilePointer(file, 0, NULL, FILE_BEGIN);
    CHECK(ReadFile(file, text, sizeof(text) - 1, &got, NULL));
    text[got] = 0;
    CloseHandle(file);
    removal = strstr(text, "---- removal ----");
    CHECK(strstr(text, "Start: no earlier installation"));
    CHECK(strstr(text, "Found: ") && strstr(text, "; problem ") && strstr(text, "Chosen: "));
    CHECK(strstr(text, "Registry: set HKLM\\") && strstr(text, "Copy: ") &&
          strstr(text, "Service: create ") && strstr(text, "Device: ") &&
          strstr(text, "Filters: "));
    CHECK(removal && strstr(removal, "Start: over installed version ") &&
          strstr(removal, "Delete: ") && strstr(removal, "Service: delete ") &&
          strstr(removal, "Registry: delete "));
    if (getenv("SETUP_SAMPLE_LOG"))
        fputs(text, stdout);
    programs = 0;
}

int main(int argc, char **argv)
{
    static const struct {
        const char *name;
        void (*test)(void);
    } tests[] = {
        { "setup_install_remove", setup_install_remove }, { "setup_repeat", setup_repeat },
        { "setup_maker", setup_maker }, { "setup_maker_gone", setup_maker_gone },
        { "setup_maker_later", setup_maker_later }, { "setup_maker_filter", setup_maker_filter }, { "setup_maker_filters", setup_maker_filters }, { "setup_missing", setup_missing },
        { "setup_maker_cut", setup_maker_cut }, { "setup_inf_held", setup_inf_held },
        { "setup_unattended", setup_unattended }, { "setup_holds", setup_holds },
        { "setup_loaded_image", setup_loaded_image }, { "setup_blank", setup_blank }, { "setup_upgrade", setup_upgrade }, { "setup_declined", setup_declined }, { "setup_refused", setup_refused }, { "setup_tried", setup_tried }, { "setup_owed", setup_owed }, { "setup_rolled_back", setup_rolled_back }, { "setup_stripped", setup_stripped }, { "setup_i2c_moment", setup_i2c_moment }, { "setup_devices", setup_devices },
        { "setup_compiled", setup_compiled }, { "setup_trust", setup_trust }, { "setup_newer", setup_newer }, { "setup_given_back", setup_given_back }, { "setup_kept", setup_kept }, { "setup_test_mode", setup_test_mode }, { "setup_copy_fails", setup_copy_fails }, { "setup_empty", setup_empty }, { "setup_token_away", setup_token_away },
        { "setup_cut_upgrade", setup_cut_upgrade },
        { "setup_cut_left", setup_cut_left }, { "setup_cut_choice", setup_cut_choice }, { "setup_cut_recorded", setup_cut_recorded }, { "setup_left_rolled_back", setup_left_rolled_back }, { "setup_child_refused", setup_child_refused }, { "setup_refusals", setup_refusals }, { "setup_untried_keys", setup_untried_keys },
        { "setup_cut_install", setup_cut_install }, { "setup_cut_remove", setup_cut_remove },
        { "setup_smbus", setup_smbus }, { "setup_smbus_none", setup_smbus_none },
        { "setup_cut_smbus", setup_cut_smbus }, { "setup_fault_smbus", setup_fault_smbus }, { "setup_listed", setup_listed },
        { "setup_i2c", setup_i2c }, { "setup_i2c_none", setup_i2c_none },
        { "setup_i2c_same", setup_i2c_same }, { "setup_i2c_two", setup_i2c_two }, { "setup_i2c_hubs", setup_i2c_hubs }, { "setup_i2c_ctrls", setup_i2c_ctrls }, { "setup_i2c_used", setup_i2c_used }, { "setup_i2c_left", setup_i2c_left },
        { "setup_cut_i2c", setup_cut_i2c }, { "setup_elan", setup_elan }, { "setup_elan_once", setup_elan_once }, { "setup_cut_elan", setup_cut_elan }, { "setup_touch", setup_touch }, { "setup_cut_touch", setup_cut_touch }, { "setup_touchpad", setup_touchpad }, { "setup_cut_touchpad", setup_cut_touchpad },
        { "setup_screens", setup_screens }, { "setup_cut_screens", setup_cut_screens }, { "setup_screens_windows", setup_screens_windows }, { "setup_worker_pair", setup_worker_pair }, { "setup_programs", setup_programs }, { "setup_pages", setup_pages }, { "setup_fault_i2c_1", setup_fault_i2c_1 }, { "setup_fault_i2c_2", setup_fault_i2c_2 }, { "setup_fault_i2c_3", setup_fault_i2c_3 }, { "setup_fault_i2c_4", setup_fault_i2c_4 }, { "setup_fault_i2c_5", setup_fault_i2c_5 }, { "setup_fault_i2c_6", setup_fault_i2c_6 }, { "setup_fault_i2c_7", setup_fault_i2c_7 }, { "setup_fault_i2c_8", setup_fault_i2c_8 }, { "setup_cut_maker", setup_cut_maker }, { "setup_fault", setup_fault }, { "setup_pads", setup_pads }, { "setup_untried_touch", setup_untried_touch }, { "setup_untried_apple", setup_untried_apple },
        { "setup_held", setup_held }, { "setup_hidfiles", setup_hidfiles },
        { "setup_serial", setup_serial }, { "setup_serial_window", setup_serial_window }, { "setup_serial_refused", setup_serial_refused },
        { "setup_cut_serial", setup_cut_serial }, { "setup_log", setup_log_lines_of_a_run }
    };
    unsigned i;
    int total = 0;
    GetCurrentDirectoryA(sizeof(base) - 32, base);
    sprintf(base + strlen(base), "\\w%lu", GetCurrentProcessId());
    CreateDirectoryA(base, NULL);
    inf_setup_roles = every_role;
    if (argc > 2 && (sscanf(argv[2], "%u/%u", &sweep_part, &sweep_parts) != 2 || sweep_part >= sweep_parts))
        return 2;
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], tests[i].name))
            continue;
        current = tests[i].name;
        errors = 0;
        tests[i].test();
        if (!errors)
            printf("%s ok\n", current);
        total += errors;
    }
    return total != 0;
}
