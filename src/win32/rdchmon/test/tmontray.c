/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The 9x tray's quick-save completion and hot key, with the worker thread,
 * its wait and the hot-key registration replaced. */
#define _WIN32_IE 0x0500
#define NTDDI_VERSION 0x05000000
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "rdchstat.h"
#include "rdchctl.h"

#define WORKER ((HANDLE)0x5157)
static DWORD worker_wait = 0xffffffffUL;
static unsigned threads, failures;
static int worker_done;
static char balloon[256];

static DWORD WINAPI fake_wait(HANDLE handle, DWORD ms)
{
    if (handle != WORKER) return WaitForSingleObject(handle, ms);
    worker_wait = ms;
    return worker_done ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

static BOOL WINAPI fake_close_source(HANDLE handle);

static BOOL WINAPI fake_close(HANDLE handle)
{
    return handle == WORKER || fake_close_source(handle) || CloseHandle(handle);
}

static HANDLE WINAPI fake_thread(LPSECURITY_ATTRIBUTES security, SIZE_T size,
                                 LPTHREAD_START_ROUTINE start, LPVOID arg, DWORD flags,
                                 LPDWORD id)
{
    (void)security;
    (void)size;
    (void)start;
    (void)arg;
    (void)flags;
    *id = 0;
    ++threads;
    return WORKER;
}

static BOOL WINAPI fake_register(HWND wnd, int id, UINT mods, UINT vk)
{
    (void)wnd;
    (void)id;
    (void)mods;
    (void)vk;
    return TRUE;
}

/* ShowStatus of the current user, the only value these cases hold. */
static int show_there, key_opens_fail;
static DWORD show_value, show_writes;
/* The user's EnableBalloonTips set to 0. */
static int tips_off;

static LONG WINAPI fake_open(HKEY parent, LPCSTR name, DWORD options, REGSAM access, PHKEY key)
{
    (void)parent; (void)name; (void)options; (void)access;
    if (key_opens_fail) return ERROR_FILE_NOT_FOUND;
    *key = (HKEY)0x5160;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_key_create(HKEY parent, LPCSTR name, DWORD reserved, LPSTR cls,
                                   DWORD options, REGSAM access, LPSECURITY_ATTRIBUTES security,
                                   PHKEY key, LPDWORD disposition)
{
    (void)reserved; (void)cls; (void)options; (void)access; (void)security; (void)disposition;
    if (parent != HKEY_CURRENT_USER || lstrcmpA(name, "Software\\RDC\\WinHid")) return ERROR_ACCESS_DENIED;
    *key = (HKEY)0x5160;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_query(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data,
                              LPDWORD size)
{
    (void)key; (void)reserved;
    if (tips_off && !lstrcmpA(name, "EnableBalloonTips")) {
        *type = REG_DWORD;
        *size = sizeof(DWORD);
        memset(data, 0, sizeof(DWORD));
        return ERROR_SUCCESS;
    }
    if (!show_there || lstrcmpA(name, "ShowStatus")) return ERROR_FILE_NOT_FOUND;
    *type = REG_DWORD;
    *size = sizeof show_value;
    memcpy(data, &show_value, sizeof show_value);
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_set(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE *data,
                            DWORD size)
{
    (void)key; (void)reserved;
    if (lstrcmpA(name, "ShowStatus") || type != REG_DWORD || size != sizeof show_value)
        return ERROR_ACCESS_DENIED;
    memcpy(&show_value, data, sizeof show_value);
    show_there = 1;
    ++show_writes;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_key_close(HKEY key) { (void)key; return ERROR_SUCCESS; }

/* The shell's icon calls and the small window. */
static unsigned adds, deletes, windows_asked;
static int refuse_add;
static char balloon[256];

static char tooltip[128];
/* The title of the last balloon and of the last notice of our own. */
static char heading[64], pop_heading[64];

static BOOL WINAPI fake_notify(DWORD message, PNOTIFYICONDATAA data)
{
    if (message != NIM_DELETE && (data->uFlags & NIF_TIP)) lstrcpynA(tooltip, data->szTip, sizeof tooltip);
    if (message == NIM_MODIFY && (data->uFlags & NIF_INFO)) lstrcpynA(balloon, data->szInfo, sizeof balloon);
    if (message == NIM_MODIFY && (data->uFlags & NIF_INFO) && data->szInfo[0])
        lstrcpynA(heading, data->szInfoTitle, sizeof heading);
    if (message == NIM_ADD) { ++adds; return !refuse_add; }
    if (message == NIM_DELETE) ++deletes;
    return TRUE;
}

static FARPROC WINAPI fake_proc(HMODULE module, LPCSTR name)
{
    if (!lstrcmpA(name, "Shell_NotifyIconA")) return (FARPROC)fake_notify;
    return GetProcAddress(module, name);
}

static unsigned icon_asked;
/* RDCHID's pad and stick rows, with these state bits beside present. */
static int two_rows;
static unsigned long pad_bits, stick_bits;

static HICON WINAPI fake_icon(HINSTANCE instance, LPCSTR name)
{
    (void)instance;
    icon_asked = (unsigned)(UINT_PTR)name;
    return (HICON)0x5161;
}

static int real_windows;

static HWND WINAPI fake_window(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y,
                               int width, int height, HWND parent, HMENU menu, HINSTANCE inst,
                               LPVOID param)
{
    ++windows_asked;
    /* The cases that measure the small window make a real one. */
    return real_windows ? CreateWindowExA(ex, cls, title, style, x, y, width, height,
                                          parent, menu, inst, param) : NULL;
}

static BOOL WINAPI fake_unregister(HWND wnd, int id)
{
    (void)wnd;
    (void)id;
    return TRUE;
}

/* The 9x Status sources: RDCHID with an empty census and, on 95, RDCTOUCH
 * behind the WDMKIT gateway with one present screen. */
#define RDCHID_HANDLE ((HANDLE)0x5158)
#define GATE_HANDLE ((HANDLE)0x5159)
static unsigned gate_opens, gate_closes, link_opens;
static int gate_bound, version_fails;

static HANDLE WINAPI fake_create(LPCSTR name, DWORD access, DWORD share,
                                 LPSECURITY_ATTRIBUTES security, DWORD how, DWORD flags,
                                 HANDLE templ)
{
    (void)access; (void)share; (void)security; (void)how; (void)flags; (void)templ;
    if (!lstrcmpA(name, "\\\\.\\RDCHID")) return RDCHID_HANDLE;
    if (!lstrcmpA(name, "\\\\.\\WDMKIT")) return GATE_HANDLE;
    /* The saved report is a real file. */
    if (strstr(name, "REPORT.TXT"))
        return CreateFileA(name, access, share, security, how, flags, templ);
    ++link_opens;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return INVALID_HANDLE_VALUE;
}

static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *p, unsigned long v) { put16(p, (unsigned)v); put16(p + 2, (unsigned)(v >> 16)); }

static BOOL WINAPI fake_ioctl(HANDLE handle, DWORD code, LPVOID in, DWORD in_size, LPVOID out,
                              DWORD out_size, LPDWORD got, LPOVERLAPPED overlapped)
{
    unsigned char *o = out;
    unsigned rows = handle == GATE_HANDLE ? 1 : two_rows ? 2 : 0;
    (void)overlapped;
    *got = 0;
    if (handle == GATE_HANDLE && code == 0x83372800UL && version_fails) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    if (handle == GATE_HANDLE && code == 0x83372800UL && out_size >= 16) {
        memset(o, 0, 16);
        o[0] = 1;
        *got = 16;
        return TRUE;
    }
    if (handle == GATE_HANDLE && code == 0x83372804UL) {
        const unsigned char *r = in;
        if (in_size != 13 || r[0] || r[1] || r[2] || r[3] || memcmp(r + 4, "RdcTouch", 9)) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        ++gate_opens;
        gate_bound = 1;
        return TRUE;
    }
    if (handle == GATE_HANDLE && code == 0x83372808UL) {
        ++gate_closes;
        gate_bound = 0;
        return TRUE;
    }
    if (handle == GATE_HANDLE && !gate_bound) {
        SetLastError(ERROR_INVALID_FUNCTION);
        return FALSE;
    }
    if (code == 0x8d422000UL && out_size >= 8) {
        put32(o, 0);
        put32(o + 4, RDCHCAP_VALID | RDCHCAP_STATUS);
        *got = 8;
        return TRUE;
    }
    if (code == 0x8d422050UL) {
        unsigned size = RDCH_ST_HEADER_SIZE + rows * RDCH_ST_ENTRY_SIZE;
        memset(o, 0, size);
        put16(o, RDCH_ST_VERSION);
        put16(o + 2, RDCH_ST_HEADER_SIZE);
        put16(o + 4, size);
        put16(o + 6, RDCH_ST_ENTRY_SIZE);
        put16(o + 8, RDCH_ST_F_STATUS);
        put16(o + 10, rows);
        put32(o + 12, 1);
        if (rows == 2) {
            unsigned i;
            for (i = 0; i < 2; ++i) {
                unsigned char *row = o + RDCH_ST_HEADER_SIZE + i * RDCH_ST_ENTRY_SIZE;
                put32(row, 1);
                put32(row + 4, 1);
                put16(row + 8, i ? RDCH_ST_KIND_STICK : RDCH_ST_KIND_PAD);
                put32(row + 12, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED |
                      RDCH_ST_S_ACTIVITY_AVAILABLE | (i ? stick_bits : pad_bits));
            }
        } else if (rows) {
            unsigned char *row = o + RDCH_ST_HEADER_SIZE;
            put32(row, 1);
            put32(row + 4, 1);
            put16(row + 8, RDCH_ST_KIND_SCREEN);
            put32(row + 12, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED | RDCH_ST_S_ACTIVITY_AVAILABLE);
        }
        *got = size;
        return TRUE;
    }
    SetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

static unsigned closed_bound;

static BOOL WINAPI fake_close_source(HANDLE handle)
{
    if (handle == GATE_HANDLE && gate_bound) ++closed_bound;
    return handle == RDCHID_HANDLE || handle == GATE_HANDLE;
}

#include "../monpop.h"

/* The real notice, with its title kept. */
static int fake_pop(HINSTANCE inst, HWND wnd, UINT message, const char *head, const char *text)
{
    lstrcpynA(pop_heading, head, sizeof pop_heading);
    return mon_pop_show(inst, wnd, message, head, text);
}

#define mon_pop_show fake_pop
#define CreateFileA fake_create
#define DeviceIoControl fake_ioctl
#define WaitForSingleObject fake_wait
#define CreateThread fake_thread
#define RegisterHotKey fake_register
#define UnregisterHotKey fake_unregister
#define CloseHandle fake_close
#define RegOpenKeyExA fake_open
#define RegCreateKeyExA fake_key_create
#define RegQueryValueExA fake_query
#define RegSetValueExA fake_set
#define RegCloseKey fake_key_close
#define GetProcAddress fake_proc
#define LoadIconA fake_icon
#define CreateWindowExA fake_window
#ifdef RDCH_MONTRAY_MUTANT
#include "montray-mutant.c"
#else
#include "../montray.c"
#endif
#undef CreateWindowExA
#undef LoadIconA
#undef GetProcAddress
#undef RegCloseKey
#undef RegSetValueExA
#undef RegQueryValueExA
#undef RegCreateKeyExA
#undef RegOpenKeyExA
#undef CloseHandle
#undef UnregisterHotKey
#undef RegisterHotKey
#undef CreateThread
#undef WaitForSingleObject
#undef DeviceIoControl
#undef CreateFileA

void mon_zero(void *ptr, unsigned size)
{
    unsigned char *p = ptr;
    while (size--) *p++ = 0;
}

static void check(int ok, const char *name)
{
    if (!ok) ++failures;
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
}

/* No window is visible in a session without a desktop of its own, such as a
 * network logon. */
static void check_seen(int ok, const char *name)
{
    USEROBJECTFLAGS flags;
    DWORD size;

    if (GetUserObjectInformationA(GetProcessWindowStation(), UOI_FLAGS, &flags, sizeof flags, &size) &&
        !(flags.dwFlags & WSF_VISIBLE))
        printf("SKIP %s: only in a session at the PC itself\n", name);
    else
        check(ok, name);
}

static void start_tray(unsigned major, unsigned minor, int explicit_show, int there, DWORD value)
{
    hide_view();
    adds = deletes = windows_asked = 0;
    show_there = there;
    show_value = value;
    mon_tray_start((HWND)1, GetModuleHandleA(NULL), major, minor, explicit_show, stop);
}

/* The startup item of the menu: 0 absent, 1 unchecked, 2 checked. */
static int startup_item(int popup)
{
    HMENU menu = CreatePopupMenu();
    UINT state;

    if (!menu) return -1;
    menu_items(menu, popup);
    state = GetMenuState(menu, MENU_STARTUP, MF_BYCOMMAND);
    DestroyMenu(menu);
    return state == (UINT)-1 ? 0 : (state & MF_CHECKED) ? 2 : 1;
}

/* Record 0013, section 4: ShowStatus at logon and afterwards. */
static void startup_cases(void)
{
    start_tray(4, 0, 0, 0, 0);
    check(adds == 1 && added && !windows_asked, "an absent ShowStatus shows the icon at logon");
    key_opens_fail = 1;
    start_tray(4, 10, 0, 0, 0);
    key_opens_fail = 0;
    check(adds == 1 && added, "an absent settings key shows the icon at logon");
    start_tray(4, 0, 0, 1, 0);
    mon_tray_tick();
    check(!adds && !visible && !windows_asked, "ShowStatus 0 shows nothing at logon");
    start_tray(4, 0, 0, 1, 7);
    check(added, "an out-of-range ShowStatus is the default");
    refuse_add = 1;
    start_tray(4, 0, 0, 0, 0);
    mon_tray_tick();
    check(adds == 2 && !added && !windows_asked,
          "a refused icon at logon is tried again and opens no window");
    refuse_add = 0;
    mon_tray_tick();
    check(added, "the icon appears once the shell takes it");
    refuse_add = 1;
    start_tray(4, 0, 1, 0, 0);
    check(windows_asked, "/STATUS opens the small window where the icon is refused");
    start_tray(3, 51, 0, 0, 0);
    mon_tray_tick();
    check(!adds && !windows_asked && !visible, "without a tray nothing opens by itself");
    start_tray(3, 51, 0, 1, 1);
    check(windows_asked, "without a tray ShowStatus 1 still opens the window");
    refuse_add = 0;

    start_tray(4, 0, 0, 0, 0);
    show_there = 1;
    show_value = 0;
    mon_tray_setting((HKEY)0x5160);
    check(deletes == 1 && !added && !visible, "switching off removes the icon at once");
    show_value = 1;
    mon_tray_setting((HKEY)0x5160);
    check(added && adds == 2, "switching on shows the icon at once");
    show_command(MENU_EXIT);
    mon_tray_setting((HKEY)0x5160);
    check(!added && !visible, "an unchanged choice leaves Exit in force");
    start_tray(4, 0, 1, 1, 0);
    mon_tray_setting((HKEY)0x5160);
    check(added && visible, "an unchanged choice leaves /STATUS in force");

    start_tray(4, 0, 0, 0, 0);
    check(startup_item(1) == 2, "the icon's menu has the startup choice, checked");
    check(startup_item(0) == 0, "the small window's menu has no startup choice");
    show_writes = 0;
    show_command(MENU_STARTUP);
    check(show_writes == 1 && !show_value && deletes == 1 && !added,
          "unticking in the menu stores 0 and removes the icon");
    check(startup_item(1) == 1, "the startup choice is then unchecked");
    mon_tray_setting((HKEY)0x5160);
    check(!added, "the stored 0 does not bring the icon back");
    start_tray(3, 51, 0, 0, 0);
    check(startup_item(1) == 0, "without a tray the menu has no startup choice");
    hide_view();
}

static char executed[64], executed_file[MAX_PATH];

static HINSTANCE WINAPI fake_execute(HWND w, LPCSTR verb, LPCSTR file, LPCSTR args,
                                     LPCSTR folder, INT show)
{
    (void)w; (void)verb; (void)folder; (void)show;
    lstrcpynA(executed_file, file, sizeof executed_file);
    lstrcpynA(executed, args ? args : "", sizeof executed);
    return (HINSTANCE)33;
}

/* The four device entries of the menu each open their own place. */
static void kind_cases(void)
{
    static const struct { unsigned kind; const char *args, *name; } cases[] = {
        { RDCH_ST_KIND_PAD, "/touchpad", "Touch pad starts the client at the touch pad" },
        { RDCH_ST_KIND_STICK, "/trackpoint", "TrackPoint starts the client at the TrackPoint" },
        { RDCH_ST_KIND_SCREEN, "/touchscreen", "Touch screen starts the client at the screen" },
        { RDCH_ST_KIND_PEN, "/pen", "Pen starts the client at the pen" }
    };
    execute_fn before = execute;
    unsigned i;

    execute = fake_execute;
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        executed[0] = 0;
        show_command(MENU_KIND + cases[i].kind);
        check(!strcmp(executed, cases[i].args), cases[i].name);
    }
    execute = before;
}

static HWND tray_window;

static void end_save(enum mon_quick_result result, const char *folder)
{
    quick.state = QUICK_DONE;
    quick.result = result;
    lstrcpyA(quick.path, folder);
    quick_thread = WORKER;
    worker_done = 1;
    mon_tray_message(TRAY_QUICK_DONE, 0, 0);
    worker_done = 0;
}

/* The two starts of a save, from the icon's menu and from the key. */
static void start_save(int key)
{
    if (key) mon_tray_message(WM_HOTKEY, QUICK_KEY_ID, MAKELPARAM(3, 0x78));
    else show_command(MENU_QUICK);
}

static const char *clicked(void)
{
    executed_file[0] = 0;
    mon_tray_message(TRAY_EVENT, 0, MON_NIN_CLICK);
    return executed_file;
}

static const char *pop_clicked(int x, int y)
{
    MSG msg;

    executed_file[0] = 0;
    SendMessageA(mon_pop_window, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    while (PeekMessageA(&msg, tray_window, TRAY_EVENT, TRAY_EVENT, PM_REMOVE))
        mon_tray_message(msg.message, msg.wParam, msg.lParam);
    return executed_file;
}

static void write_report(const char *folder)
{
    char path[MAX_PATH + 16], text[512];
    HANDLE file;
    DWORD done;

    CreateDirectoryA(folder, NULL);
    wsprintfA(path, "%s\\REPORT.TXT", folder);
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    memset(text, 'x', sizeof text);
    WriteFile(file, text, sizeof text, &done, NULL);
    lstrcpyA(text, "\r\nEnd of the report.\r\nIncomplete: System\r\n");
    WriteFile(file, text, (DWORD)lstrlenA(text), &done, NULL);
    CloseHandle(file);
}

static void remove_report(const char *folder)
{
    char path[MAX_PATH + 16];

    wsprintfA(path, "%s\\REPORT.TXT", folder);
    DeleteFileA(path);
    RemoveDirectoryA(folder);
}

/* The pop-up that cannot be made leaves the small window as the last way. */
static void pop_fails_case(void)
{
    WNDCLASSA cls;

    mon_zero(&cls, sizeof cls);
    cls.lpfnWndProc = DefWindowProcA;
    cls.hInstance = instance;
    cls.lpszClassName = "RdcHidNotice";
    RegisterClassA(&cls);
    tray_system = 1;
    added = visible = balloons = 0;
    windows_asked = 0;
    fallback = NULL;
    real_windows = 1;
    detail = indicator = NULL;
    start_save(1);
    end_save(QUICK_SAVED, "C:\\one");
    check(windows_asked && !mon_pop_window, "a notice that cannot be made leaves the window");
    {
        char shown[64] = "";

        if (detail) GetWindowTextA(detail, shown, sizeof shown);
        check(!strcmp(shown, "Saved to C:\\one."), "the window promises no click");
        check(detail && (GetWindowLongA(detail, GWL_STYLE) & SS_NOPREFIX),
              "the window shows a folder's ampersand");
    }
    if (fallback) DestroyWindow(fallback);
    fallback = detail = indicator = NULL;
    real_windows = 0;
    quick_detail = 0;
    UnregisterClassA("RdcHidNotice", instance);
}

/* A status window that is open stays as it is, behind what is in front of it. */
static void open_window_case(void)
{
    HWND front, w;
    char shown[64];
    int above = 0;

    real_windows = 1;
    fallback = detail = indicator = NULL;
    small_window(NULL);
    real_windows = 0;
    front = CreateWindowExA(0, "STATIC", "", WS_POPUP | WS_VISIBLE, 0, 0, 9, 9,
                            NULL, NULL, NULL, NULL);
    SetWindowTextA(detail, "status");
    tray_system = 1;
    added = visible = balloons = 0;
    start_save(1);
    end_save(QUICK_SAVED, "C:\\one");
    for (w = GetWindow(fallback, GW_HWNDPREV); w; w = GetWindow(w, GW_HWNDPREV))
        if (w == front) above = 1;
    GetWindowTextA(detail, shown, sizeof shown);
    check_seen(IsWindowVisible(fallback) && above && !strcmp(shown, "status") && !quick_detail,
               "an open status window is left as it is and not brought forward");
    mon_pop_close();
    DestroyWindow(front);
    DestroyWindow(fallback);
    fallback = detail = indicator = NULL;
}

static void balloon_cases(void)
{
    static const char one[] = "Saved to C:\\one. Click to open the folder.";
    static const char *const starts[] = { "from the menu", "by the key" };
    char name[96], folder[MAX_PATH], want[640];
    int key, before;

    tray_system = 1;
    visible = added = balloons = balloon_clicks = 1;
    notify = fake_notify;
    windows_asked = 0;
    for (key = 0; key < 2; ++key) {
        start_save(key);
        end_save(QUICK_SAVED, "C:\\one");
        wsprintfA(name, "a save %s shows its folder in a balloon", starts[key]);
        check(!strcmp(balloon, one) && !mon_pop_window, name);
        wsprintfA(name, "the balloon of a save %s is titled RDC WinHID", starts[key]);
        check(!strcmp(heading, "RDC WinHID"), name);
        wsprintfA(name, "its click opens that folder, %s", starts[key]);
        check(!strcmp(clicked(), "C:\\one"), name);
        start_save(key);
        end_save(QUICK_SAVED, "C:\\two");
        wsprintfA(name, "a later balloon opens its own folder, %s", starts[key]);
        check(!strcmp(clicked(), "C:\\two"), name);
    }
    start_save(1);
    before = threads;
    start_save(1);
    check(threads == before && !strcmp(balloon, "A quick save is running.") && !*clicked(),
          "a second key press while a save runs says so and opens nothing");
    end_save(QUICK_SAVED, "C:\\one");
    check(!strcmp(balloon, one) && !strcmp(clicked(), "C:\\one"),
          "the running save still ends with its balloon");
    start_save(1);
    end_save(QUICK_FAILED, "");
    check(!strcmp(balloon, "The files could not be saved.") && !*clicked(),
          "a failed save by the key says so and opens nothing");

    balloon_clicks = 0;
    start_save(0);
    end_save(QUICK_SAVED, "C:\\one");
    check(!balloon[0] && mon_pop_window && !strcmp(pop_clicked(5, 30), "C:\\one"),
          "Windows 2000 gets the notice of our own, which opens the folder");
    start_save(0);
    end_save(QUICK_FAILED, "");
    check(!balloon[0] && mon_pop_window, "a failed save on Windows 2000 shows our notice too");
    mon_pop_close();
    balloon_clicks = 1;

    GetTempPathA(sizeof folder, folder);
    lstrcatA(folder, "rdch-tmontray-");
    while (lstrlenA(folder) < 90) lstrcatA(folder, "a");
    write_report(folder);
    start_save(0);
    end_save(QUICK_INCOMPLETE, folder);
    wsprintfA(want, "Saved to %s. Click to open the folder.", folder);
    check(!strcmp(balloon, want), "a save with parts missing says only where it is");
    check(!strcmp(clicked(), folder), "a save with parts missing opens its folder");
    write_report(folder);
    {
        char path[MAX_PATH + 16];
        HANDLE held;

        wsprintfA(path, "%s\\REPORT.TXT", folder);
        held = CreateFileA(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        start_save(0);
        end_save(QUICK_INCOMPLETE, folder);
        check(held != INVALID_HANDLE_VALUE && !strcmp(balloon, want),
              "a report another program holds is a written report");
        CloseHandle(held);
    }
    remove_report(folder);
    start_save(0);
    end_save(QUICK_INCOMPLETE, folder);
    check(!strcmp(balloon, "The files could not be saved.") && !*clicked(),
          "a save without its report is a failed save");

    while (lstrlenA(folder) < 230) lstrcatA(folder, "b");
    start_save(0);
    end_save(QUICK_SAVED, "C:\\one");
    start_save(0);
    end_save(QUICK_SAVED, folder);
    check(!balloon[0] && mon_pop_window,
          "a path a balloon cannot hold goes to the notice whole, and the balloon before goes");
    check(!windows_asked, "no save with a balloon opens a window");
    mon_pop_close();
    tips_off = 1;
    start_save(1);
    end_save(QUICK_SAVED, "C:\\one");
    check(!balloon[0] && mon_pop_window, "with balloon tips off the notice is shown");
    tips_off = 0;
    mon_pop_close();
}

static void notice_cases(void)
{
    static const struct { int added, balloons, key; const char *name; } cases[] = {
        { 0, 1, 0, "a hidden icon gives the notice from the menu" },
        { 0, 1, 1, "a hidden icon gives the notice for the key" },
        { 1, 0, 0, "a shell without balloons gives the notice from the menu" },
        { 1, 0, 1, "a shell without balloons gives the notice for the key" }
    };
    RECT work, at, close;
    unsigned i;
    int before;

    tray_system = balloon_clicks = 1;
    notify = fake_notify;
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    windows_asked = 0;
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        added = visible = cases[i].added;
        balloons = cases[i].balloons;
        balloon[0] = 0;
        start_save(cases[i].key);
        end_save(QUICK_SAVED, "C:\\one");
        check(!balloon[0] && mon_pop_window, cases[i].name);
        check_seen(IsWindowVisible(mon_pop_window), "that notice is on the screen");
        check(!strcmp(pop_heading, "RDC WinHID"), "the notice is titled RDC WinHID");
        if (!mon_pop_window) continue;
        GetWindowRect(mon_pop_window, &at);
        check(at.left >= work.left && at.top >= work.top && at.right <= work.right &&
              at.bottom <= work.bottom, "the notice is inside the work area");
        check(GetActiveWindow() != mon_pop_window && GetFocus() != mon_pop_window &&
              SendMessageA(mon_pop_window, WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE,
              "the notice takes no focus");
        check(!strcmp(pop_clicked(5, 30), "C:\\one") && !mon_pop_window,
              "a click on the notice opens the folder and closes it");
    }
    added = visible = 0;
    start_save(1);
    end_save(QUICK_SAVED, "C:\\one");
    if (mon_pop_window) SendMessageA(mon_pop_window, WM_TIMER, 1, 0);
    check(!mon_pop_window, "the notice goes away by itself");
    start_save(1);
    end_save(QUICK_SAVED, "C:\\one");
    if (mon_pop_window) {
        GetClientRect(mon_pop_window, &close);
        check(!*pop_clicked(close.right - 8, 8) && !mon_pop_window,
              "the close box closes the notice and opens nothing");
    }
    start_save(1);
    end_save(QUICK_FAILED, "");
    check(mon_pop_window && !*pop_clicked(5, 30), "a failed save by the key shows the notice");
    start_save(1);
    before = threads;
    start_save(1);
    check(threads == before && mon_pop_window && !*pop_clicked(5, 30),
          "a second key press without an icon shows the notice");
    end_save(QUICK_SAVED, "C:\\one");
    mon_pop_close();
    check(!windows_asked, "no save with a notice opens a window");
}

/* A click still queued when the next save ends opens its own folder. */
static void late_click_case(void)
{
    MSG msg;

    tray_system = balloon_clicks = 1;
    added = visible = balloons = 0;
    start_save(1);
    end_save(QUICK_SAVED, "C:\\one");
    /* Behind more of the pointer's messages than any fixed count. */
    {
        unsigned i;

        for (i = 0; i < 40; ++i) PostMessageA(tray_window, TRAY_EVENT, 0, WM_MOUSEMOVE);
    }
    if (mon_pop_window) SendMessageA(mon_pop_window, WM_LBUTTONUP, 0, MAKELPARAM(5, 30));
    executed_file[0] = 0;
    start_save(1);
    end_save(QUICK_SAVED, "C:\\two");
    check(!strcmp(executed_file, "C:\\one"), "a queued click opens the folder of its own notice");
    executed_file[0] = 0;
    while (PeekMessageA(&msg, tray_window, TRAY_EVENT, TRAY_EVENT, PM_REMOVE))
        mon_tray_message(msg.message, msg.wParam, msg.lParam);
    check(!executed_file[0], "and is answered once");
    mon_pop_close();
}

static void place_cases(void)
{
    static const RECT screen = { 0, 0, 640, 480 };
    static const struct { RECT work; long x, y; const char *name; } cases[] = {
        { { 0, 0, 640, 452 }, 320, 352, "taskbar at the bottom" },
        { { 0, 28, 640, 480 }, 320, 28, "taskbar at the top" },
        { { 62, 0, 640, 480 }, 62, 380, "taskbar at the left" },
        { { 0, 0, 578, 480 }, 258, 380, "taskbar at the right" }
    };
    POINT at;
    unsigned i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        mon_pop_place(&screen, &cases[i].work, 320, 100, &at);
        check(at.x == cases[i].x && at.y == cases[i].y, cases[i].name);
    }
}

/* Without a tray the small window holds the whole text and promises no click. */
static void window_cases(void)
{
    char folder[MAX_PATH], want[640], shown[640];
    RECT client, box, text;
    HDC dc;

    GetTempPathA(sizeof folder, folder);
    lstrcatA(folder, "rdch-tmontray");
    write_report(folder);
    wsprintfA(want, "Saved to %s.", folder);
    tray_system = added = balloons = 0;
    real_windows = 1;
    fallback = detail = indicator = NULL;
    mon_zero(&kinds_now, sizeof kinds_now);
    kinds_now.present[RDCH_ST_KIND_PAD] = kinds_now.present[RDCH_ST_KIND_STICK] = 1;
    kinds_now.present[RDCH_ST_KIND_SCREEN] = kinds_now.present[RDCH_ST_KIND_PEN] = 1;
    end_save(QUICK_INCOMPLETE, folder);
    shown[0] = 0;
    if (detail) GetWindowTextA(detail, shown, sizeof shown);
    check(!strcmp(shown, want) && !mon_pop_window, "the small window names the folder of a save with parts missing");
    if (detail) {
        /* The temporary folder can be longer than any folder of a save. */
        lstrcpyA(want, "Saved to C:\\PROGRAMS\\TOOLS\\RDCWINHID\\Reports\\19991231-235959.");
        result_detail(want);
        GetClientRect(fallback, &client);
        GetWindowRect(detail, &box);
        MapWindowPoints(NULL, fallback, (POINT *)&box, 2);
        text = box;
        dc = GetDC(detail);
        SelectObject(dc, GetStockObject(SYSTEM_FONT));
        DrawTextA(dc, want, -1, &text, DT_CALCRECT | DT_WORDBREAK);
        ReleaseDC(detail, dc);
        check(box.bottom <= client.bottom && text.bottom <= box.bottom &&
              text.right <= box.right, "the small window shows the whole of it");
    }
    if (fallback) DestroyWindow(fallback);
    fallback = detail = indicator = NULL;
    real_windows = 0;
    quick_detail = 0;
    remove_report(folder);
    end_save(QUICK_INCOMPLETE, "");
    check(1, "a save without a folder ends");
}

static void save_cases(void)
{
    execute_fn run = execute;
    HWND was = owner;

    tray_window = CreateWindowExA(0, "STATIC", "", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    owner = tray_window;
    execute = fake_execute;
    quick_thread = NULL;
    quick.state = QUICK_IDLE;
    child.process = NULL;
    mon_tray_key(4);
    pop_fails_case();
    balloon_cases();
    notice_cases();
    late_click_case();
    open_window_case();
    place_cases();
    window_cases();
    execute = run;
    owner = was;
    DestroyWindow(tray_window);
}

/* The icon over the pad and the stick of one device. */
static void icon_cases(void)
{
    static const struct { int pad, stick; unsigned icon; const char *name; } steps[] = {
        { 1, 0, 211, "a touched pad shows its picture in use" },
        { 0, 0, 207, "let go, the pad's white picture returns" },
        { 0, 1, 212, "a moved stick shows its picture in use" },
        { 0, 0, 208, "let go, the stick's white picture returns" },
        { 1, 0, 211, "the pad again" },
        { 1, 1, 212, "of two in use the later start wins" },
        { 1, 1, 212, "and stays while both are" },
        { 1, 0, 211, "the other returns when it is let go" },
        { 0, 0, 207, "then the white picture of the last used" }
    };
    unsigned i;

    two_rows = 1;
    visible = added = 1;
    balloons = 0;
    notify = fake_notify;
    quick_thread = NULL;
    child.process = NULL;
    for (i = 0; i < source_count; ++i) {
        sources[i].handle = INVALID_HANDLE_VALUE;
        sources[i].tried = GetTickCount();
        sources[i].incomplete = 0;
    }
    sources[0].handle = RDCHID_HANDLE;
    for (i = 0; i < sizeof steps / sizeof steps[0]; ++i) {
        pad_bits = steps[i].pad ? RDCH_ST_S_TOUCHING : 0;
        stick_bits = steps[i].stick ? RDCH_ST_S_TOUCHING : 0;
        mon_tray_tick();
        check(icon_asked == steps[i].icon, steps[i].name);
    }
    check(!strcmp(tooltip, "RDC WinHID: Touch pad, TrackPoint"),
          "the tooltip is one line that names the devices");
    sources[0].handle = INVALID_HANDLE_VALUE;
    two_rows = 0;
}

int main(void)
{
    stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    owner = (HWND)1;
    quick_thread = WORKER;
    check(stop && mon_tray_message(TRAY_QUICK_DONE, 0, 0) && !worker_wait &&
          quick_thread == WORKER, "quick-save completion leaves a running worker to the timer");
    check(mon_tray_message(WM_SYSCOMMAND, SC_CLOSE, 0) &&
          mon_tray_message(WM_SYSCOMMAND, SC_CLOSE | 2, 0),
          "Alt+F4 on the hidden window does not end the program");
    check(!mon_tray_message(WM_CLOSE, 0, 0) && !mon_tray_message(WM_SYSCOMMAND, SC_MINIMIZE, 0) &&
          !mon_tray_message(WM_ENDSESSION, TRUE, 0),
          "WM_CLOSE, session end and other system commands reach the window");
    quick_thread = NULL;
    mon_tray_key(1);
    mon_tray_key(4);
    check(mon_tray_message(WM_HOTKEY, QUICK_KEY_ID, MAKELPARAM(3, 0x7b)) && !threads,
          "a hot key queued before a key change starts no save");
    check(mon_tray_message(WM_HOTKEY, QUICK_KEY_ID, MAKELPARAM(3, 0x78)) && threads == 1,
          "the registered hot key starts a quick save");
    /* A save whose only missing part is the archive exits 3, and the
     * quick-save fixture checks that the report then ends with the note.  One
     * that names no folder has no report to show. */
    added = balloons = balloon_clicks = 1;
    notify = fake_notify;
    quick.state = QUICK_DONE;
    quick.result = QUICK_INCOMPLETE;
    quick.path[0] = 0;
    quick_thread = WORKER;
    worker_done = 1;
    check(mon_tray_message(TRAY_QUICK_DONE, 0, 0) && !quick_thread &&
          !strcmp(balloon, "The files could not be saved."),
          "an incomplete save that names no folder is a failed save");

    {
        unsigned rank = NO_DEVICE, i;
        int present = 0, missing = 0, pad = 0, incomplete = 0;
        struct mon_kinds kinds;
        mon_zero(&kinds, sizeof kinds);
        tray_minor = 0;
        source_count = mon_9x_source_count(tray_minor);
        for (i = 0; i < source_count; ++i) {
            sources[i].device = mon_9x_source(i);
            sources[i].handle = INVALID_HANDLE_VALUE;
            sources[i].tried = GetTickCount() - TRAY_RETRY_MS;
        }
        poll_sources(&rank, &present, &missing, &pad, &incomplete, &kinds);
        check(present && !incomplete && rank != NO_DEVICE && gate_opens == 1 && !link_opens &&
              kinds.present[RDCH_ST_KIND_SCREEN],
              "Windows 95 reads a hosted USB screen through the gateway");
        source_close(1);
        check(gate_closes == 1 && !closed_bound && sources[1].handle == INVALID_HANDLE_VALUE,
              "Windows 95 closes the gateway binding before the handle");
        source_close(0);
        version_fails = 1;
        rank = NO_DEVICE;
        present = missing = pad = incomplete = 0;
        for (i = 0; i < source_count; ++i) sources[i].tried = GetTickCount() - TRAY_RETRY_MS;
        poll_sources(&rank, &present, &missing, &pad, &incomplete, &kinds);
        check(!present && incomplete && sources[1].handle == INVALID_HANDLE_VALUE,
              "a failed gateway version check leaves the Windows 95 census incomplete");
        source_close(0);
        version_fails = 0;
    }
    /* Record 0013, section 14.5: the real menu, by present type. */
    {
        HMENU menu = CreatePopupMenu();
        int calibrate = 0, n, i;
        mon_zero(&kinds_now, sizeof kinds_now);
        kinds_now.present[RDCH_ST_KIND_PAD] = kinds_now.present[RDCH_ST_KIND_STICK] = 1;
        if (menu) menu_items(menu, 0);
        n = menu ? GetMenuItemCount(menu) : 0;
        for (i = 0; i < n; ++i)
            if (GetMenuItemID(menu, i) == MENU_CALIBRATE) calibrate = 1;
        check(n > 3 && GetMenuItemID(menu, 0) == MENU_KIND + RDCH_ST_KIND_PAD &&
              GetMenuItemID(menu, 1) == MENU_KIND + RDCH_ST_KIND_STICK &&
              GetMenuItemID(menu, 3) == MENU_SETTINGS && !calibrate,
              "the tray menu lists the present types and no Calibrate without capture");
        if (menu) DestroyMenu(menu);
        menu = CreatePopupMenu();
        kinds_now.capture = 1;
        calibrate = 0;
        if (menu) menu_items(menu, 0);
        n = menu ? GetMenuItemCount(menu) : 0;
        for (i = 0; i < n; ++i)
            if (GetMenuItemID(menu, i) == MENU_CALIBRATE) calibrate = 1;
        check(calibrate, "the tray menu offers Calibrate with a capture-capable screen");
        if (menu) DestroyMenu(menu);
        mon_zero(&kinds_now, sizeof kinds_now);
    }
    startup_cases();
    kind_cases();
    save_cases();
    icon_cases();
    if (stop) CloseHandle(stop);
    return failures != 0;
}
