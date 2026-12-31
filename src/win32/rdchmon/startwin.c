/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The Windows side of monstart.c, on a thread of its own: neither the walk
 * through the devices nor the open box holds up the scrolling or the tray.
 * What NT 3.1 to 4.0 lack is looked up at run time, on 2000 to 7 only. */
#include <windows.h>
#include <setupapi.h>
#include "monstart.h"
#include "startwin.h"
#include "instdir.h"
#include "rdchver.h"

/* cfgmgr32.h is not in every kit. */
#define DN_HAS_PROBLEM_ 0x400UL
/* No parent key of its own: a volatile key makes missing parents volatile. */
#define TOLD_KEY "Software\\RdcHidMonStart"

typedef HDEVINFO (WINAPI *devs_fn)(const GUID *, PCSTR, HWND, DWORD);
typedef BOOL (WINAPI *info_fn)(HDEVINFO, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *property_fn)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL (WINAPI *id_fn)(HDEVINFO, PSP_DEVINFO_DATA, PSTR, DWORD, PDWORD);
typedef BOOL (WINAPI *destroy_fn)(HDEVINFO);
typedef DWORD (WINAPI *status_fn)(ULONG *, ULONG *, DWORD, ULONG);
typedef VOID (WINAPI *debug_fn)(LPCSTR);

static HANDLE thread, stop;
static DWORD begun;
/* The box was closed for Setup or Windows, or for the program's own end. Its
 * return value does not tell that from an answer. */
static int cut;
static volatile int ended;
static HMODULE setup, cfg;
static DWORD thread_id;
static unsigned system_major;
static HDEVINFO set = INVALID_HANDLE_VALUE;
static devs_fn devs;
static info_fn info;
static property_fn property;
static id_fn instance_id;
static destroy_fn destroy;
static status_fn node_status;

/* Not before the first look, so that a logon is not made slower. */
static int load(void)
{
    if (!setup && (setup = LoadLibraryA("setupapi.dll")) != NULL) {
        devs = (devs_fn)GetProcAddress(setup, "SetupDiGetClassDevsA");
        info = (info_fn)GetProcAddress(setup, "SetupDiEnumDeviceInfo");
        property = (property_fn)GetProcAddress(setup, "SetupDiGetDeviceRegistryPropertyA");
        instance_id = (id_fn)GetProcAddress(setup, "SetupDiGetDeviceInstanceIdA");
        destroy = (destroy_fn)GetProcAddress(setup, "SetupDiDestroyDeviceInfoList");
    }
    if (!cfg && (cfg = LoadLibraryA("cfgmgr32.dll")) != NULL)
        node_status = (status_fn)GetProcAddress(cfg, "CM_Get_DevNode_Status");
    return devs && info && property && instance_id && destroy && node_status;
}

static int start_wait(void *ctx, unsigned ms)
{
    DWORD past = GetTickCount() - begun;
    (void)ctx;
    return WaitForSingleObject(stop, ms > past ? ms - past : 0) == WAIT_TIMEOUT;
}

/* 0 only for a value that is 0 or not there. */
static int setup_value(HKEY key, const char *name)
{
    DWORD value = 0, type, size = sizeof value;
    LONG status = RegQueryValueExA(key, name, NULL, &type, (BYTE *)&value, &size);
    if (status == ERROR_FILE_NOT_FOUND) return 0;
    return status != ERROR_SUCCESS || type != REG_DWORD || value;
}

/* Setup holds this mutex for its whole run (real_lock in realsys.c). Its
 * access list refuses a plain user, which shows that it is there as well.
 * It is only opened: one made here would be in Setup's way. */
static int start_busy(void *ctx)
{
    HKEY key;
    int busy;
    HANDLE mutex = OpenMutexA(SYNCHRONIZE, FALSE, "Global\\RDCNTSetup");
    (void)ctx;
    if (mutex) {
        CloseHandle(mutex);
        return 1;
    }
    if (GetLastError() != ERROR_FILE_NOT_FOUND ||
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\Setup", 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 1;
    busy = setup_value(key, "SystemSetupInProgress") || setup_value(key, "OOBEInProgress");
    RegCloseKey(key);
    return busy;
}

/* An absent property is empty text. */
static int text(SP_DEVINFO_DATA *node, DWORD which, char *out, DWORD size)
{
    DWORD type;
    out[0] = 0;
    if (property(set, node, which, &type, (BYTE *)out, size - 1, NULL)) {
        out[size - 1] = 0;
        return type == REG_SZ;
    }
    out[0] = 0;
    return GetLastError() == ERROR_INVALID_DATA;
}

static int start_device(void *ctx, unsigned index, struct mon_start_device *d)
{
    SP_DEVINFO_DATA node;
    ULONG status = 0, problem = 0;
    (void)ctx;
    if (!load()) return -1;
    if (set == INVALID_HANDLE_VALUE) set = devs(NULL, NULL, NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return -1;
    node.cbSize = sizeof node;
    if (!info(set, index, &node)) return GetLastError() == ERROR_NO_MORE_ITEMS ? 0 : -1;
    /* A device that went away during the walk has no service to read. */
    if (!text(&node, SPDRP_SERVICE, d->service, sizeof d->service)) d->service[0] = 0;
    if (!mon_start_ours(d->service)) return 1;
    if (!instance_id(set, &node, d->id, sizeof d->id, NULL)) return -1;
    if ((!text(&node, SPDRP_FRIENDLYNAME, d->name, sizeof d->name) || !d->name[0]) &&
        !text(&node, SPDRP_DEVICEDESC, d->name, sizeof d->name))
        d->name[0] = 0;
    d->readable = node_status(&status, &problem, node.DevInst, 0) == 0;
    d->problem = status & DN_HAS_PROBLEM_ ? problem : 0;
    return 1;
}

static void start_done(void *ctx)
{
    (void)ctx;
    if (set != INVALID_HANDLE_VALUE) destroy(set);
    set = INVALID_HANDLE_VALUE;
}

/* The mark outlives this program and goes with the logon: its name holds the
 * logon's own number, which no two logons since the start of Windows share,
 * and its key is never written to the disk. */
static HKEY mark(const char *id, char name[MON_START_ID + 20])
{
    TOKEN_STATISTICS token;
    HANDLE handle;
    HKEY key;
    DWORD got;
    BOOL known = FALSE;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &handle)) {
        known = GetTokenInformation(handle, TokenStatistics, &token, sizeof token, &got);
        CloseHandle(handle);
    }
    if (!known || RegCreateKeyExA(HKEY_CURRENT_USER, TOLD_KEY, 0, NULL, REG_OPTION_VOLATILE,
                                  KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &key, &got) != ERROR_SUCCESS)
        return NULL;
    wsprintfA(name, "%08lX%08lX ", token.AuthenticationId.HighPart, token.AuthenticationId.LowPart);
    lstrcatA(name, id);
    return key;
}

/* Without a mark the run itself still shows each device once. */
static int start_told(void *ctx, const char *id)
{
    char name[MON_START_ID + 20];
    HKEY key = mark(id, name);
    DWORD one = 1;
    int told;
    (void)ctx;
    if (!key) return 0;
    told = RegQueryValueExA(key, name, NULL, NULL, NULL, NULL) == ERROR_SUCCESS;
    if (!told) RegSetValueExA(key, name, 0, REG_DWORD, (const BYTE *)&one, sizeof one);
    RegCloseKey(key);
    return told;
}

static void start_untell(void *ctx, const char *id)
{
    char name[MON_START_ID + 20];
    HKEY key = mark(id, name);
    (void)ctx;
    if (!key) return;
    RegDeleteValueA(key, name);
    RegCloseKey(key);
}

/* Runs in the box's own message loop. The quit message ends the box. */
static VOID CALLBACK watch(HWND wnd, UINT msg, UINT id, DWORD now)
{
    (void)wnd; (void)msg; (void)id; (void)now;
    if (cut || !start_busy(NULL)) return;
    cut = 1;
    PostQuitMessage(0);
}

/* SETUP /restore of the installed copy, which asks again before it gives a
 * device back. From Vista on Windows asks for an administrator first. */
static void start_restore(void)
{
    typedef HINSTANCE (WINAPI *execute_fn)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, int);
    static char image[MAX_PATH + 16];
    HMODULE shell;
    execute_fn execute;
    char *leaf;
    /* The installed copy by the place Setup names, not the one beside this
     * program: a copy of the monitor somewhere else must not choose what gets
     * the administrator's rights. The system folder, because a terminal server
     * gives each user a Windows folder of their own. */
    if (instdir_named(image)) {
        lstrcatA(image, "\\SETUP.EXE");
    } else {
        UINT n = GetSystemDirectoryA(image, MAX_PATH);
        if (!n || n >= MAX_PATH) return;
        for (leaf = image + n; leaf > image && leaf[-1] != '\\'; --leaf) ;
        if (leaf == image) return;
        lstrcpyA(leaf, "RDCHID\\SETUP.EXE");
    }
    shell = LoadLibraryA("shell32.dll");
    if (!shell) return;
    execute = (execute_fn)GetProcAddress(shell, "ShellExecuteA");
    if (execute)
        execute(NULL, system_major >= 6 ? "runas" : NULL, image, "/restore", NULL, SW_SHOWNORMAL);
    /* The library stays: the start can still be under way. */
}

static int start_show(void *ctx, const struct mon_start_device *d)
{
    static char box[MON_START_ID + 320];
    UINT timer;
    MSG msg;
    int shown;
    (void)ctx;
    /* An earlier box can have left its quit message. */
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) ;
    lstrcpyA(box, "Windows could not start the RDC WinHID driver for this device. "
                  "Run Setup again. If the device still does not work, remove RDC WinHID: "
                  "the device then goes back to Windows.");
    lstrcatA(box, "\n\n");
    lstrcatA(box, d->name[0] ? d->name : d->id);
    /* Yes is not the default: a stray Enter changes nothing. */
    lstrcatA(box, "\n\nGive this device back to Windows now?");
    cut = 0;
    timer = SetTimer(NULL, 0, 1000, (TIMERPROC)watch);
    if (!timer) return 0;
    shown = MessageBoxA(NULL, box, "RDC WinHID Monitor " RDCH_PRODUCT_VERSION,
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING | MB_SETFOREGROUND);
    KillTimer(NULL, timer);
    if (shown == IDYES && !cut && !ended)
        start_restore();
    return shown != 0 && !cut && !ended;
}

/* For a debugger or DebugView; this program keeps no log file. No instance
 * ID: it can hold a serial number. */
static void start_log(void *ctx, enum mon_start_result result, const struct mon_start_device *d)
{
    static const char *const words[] = {
        "message shown", "message already shown in this logon",
        "message not shown or closed again", "no longer failing, no message",
        "status not readable, no message", "Setup or Windows installation running, no message",
        "no driver failed to start"
    };
    char line[192];
    debug_fn debug = (debug_fn)GetProcAddress(GetModuleHandleA("kernel32.dll"), "OutputDebugStringA");
    (void)ctx;
    if (!debug) return;
    if (result <= START_CLOSED)
        wsprintfA(line, "RDCHMON start check: %s, %s, code %lu\r\n", words[result], d->service, d->problem);
    else
        wsprintfA(line, "RDCHMON start check: %s\r\n", words[result]);
    debug(line);
}

static DWORD WINAPI start_worker(void *ctx)
{
    static const struct mon_start_ops ops = {
        start_wait, start_busy, start_device, start_done, start_told, start_untell,
        start_show, start_log
    };
    (void)ctx;
    mon_start_run(&ops, NULL);
    return 0;
}

void mon_start_begin(HANDLE event, unsigned major, unsigned minor)
{
    if (!mon_start_system(major, minor)) return;
    begun = GetTickCount();
    system_major = major;
    /* The worker's own handle: the caller closes the other one at the end. */
    if (!DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(), &stop, SYNCHRONIZE, FALSE, 0))
        return;
    thread = CreateThread(NULL, 0, start_worker, NULL, 0, &thread_id);
    if (!thread) CloseHandle(stop);
}

/* The quit message closes an open box; it is sent again in case the box was
 * still to come. A worker that is still busy after that keeps all it uses
 * until the process is gone. */
void mon_start_end(void)
{
    unsigned i;
    if (!thread) return;
    ended = 1;                  /* before the first message */
    for (i = 0; i < 20; ++i) {
        PostThreadMessageA(thread_id, WM_QUIT, 0, 0);
        if (WaitForSingleObject(thread, 100) != WAIT_OBJECT_0) continue;
        CloseHandle(thread);
        CloseHandle(stop);
        if (cfg) FreeLibrary(cfg);
        if (setup) FreeLibrary(setup);
        thread = NULL;
        return;
    }
}
