/* SPDX-License-Identifier: GPL-2.0-or-later */
#define _WIN32_IE 0x0500
#define NTDDI_VERSION 0x05000000
#include "monserial.h"
#include "monstatus.h"
#include <shellapi.h>
#include "montray.h"
#include "monpop.h"
#include "quickwin.h"
#include "startwin.h"
#include "rdchver.h"
#include "../facecolor.h"
#include "rdchset.h"
#include "../winregdword.h"
#ifndef MON_9X
#define MON_9X 0
#endif

#define TRAY_EVENT (WM_USER + 83)
#define TRAY_QUICK_DONE (WM_USER + 84)
#define QUICK_KEY_ID 5
/* The original structure takes 64 characters; Shell32 5.0 takes 128. */
#define TRAY_TIP_SIZE 64
#define TRAY_TIP_SIZE_V2 128
#define TRAY_RETRY_MS 5000UL

enum { MENU_SETTINGS = 1, MENU_CALIBRATE, MENU_QUICK, MENU_DIAGNOSTICS, MENU_ABOUT, MENU_EXIT, MENU_STARTUP };
/* One entry per present device type: MENU_KIND + its Status kind. */
#define MENU_KIND 20

typedef BOOL (WINAPI *notify_fn)(DWORD, PNOTIFYICONDATAA);
typedef HINSTANCE (WINAPI *execute_fn)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT);

struct tray_source {
    const char *device, *service;
    HANDLE handle;
    DWORD tried;
    int incomplete;
};

#if MON_9X
static struct tray_source sources[2];
static unsigned source_count;
/* Record 0013 section 3: on Windows 95 RDCTOUCH is reached through the
 * rdc-winwdm gateway (winwdm docs/using/vmm-gateway.md, version 1). */
#define TRAY_WK_VERSION 0x83372800UL
#define TRAY_WK_OPEN    0x83372804UL
#define TRAY_WK_CLOSE   0x83372808UL
static unsigned tray_minor = 10;

static int source_hosted(unsigned index)
{
    return mon_9x_hosted(tray_minor, index);
}

/* Bind a WDMKIT handle to a hosted driver's device (a name of at most 11
 * characters) with no access bits; *error gets the reason when no handle is
 * returned. */
HANDLE mon_gate_open(const char *name, DWORD *error)
{
    BYTE request[4 + 12], version[16];
    DWORD got, size = 4 + (DWORD)lstrlenA(name) + 1;
    unsigned i;
    HANDLE handle = CreateFileA("\\\\.\\WDMKIT", 0, 0, NULL, OPEN_EXISTING, 0, NULL);

    if (handle == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
        return handle;
    }
    mon_zero(version, sizeof version);
    mon_zero(request, sizeof request);
    for (i = 0; name[i]; ++i) request[4 + i] = (BYTE)name[i];
    /* WDMKIT is present, so a failed or wrong version is never absence. */
    if (!DeviceIoControl(handle, TRAY_WK_VERSION, NULL, 0, version, sizeof version, &got, NULL) ||
        got != sizeof version || rdch_get32(version) != 1)
        *error = ERROR_NOT_SUPPORTED;
    else if (DeviceIoControl(handle, TRAY_WK_OPEN, request, size, NULL, 0, &got, NULL))
        return handle;
    else
        *error = GetLastError();
    CloseHandle(handle);
    return INVALID_HANDLE_VALUE;
}

void mon_gate_close(HANDLE handle)
{
    DWORD got;

    DeviceIoControl(handle, TRAY_WK_CLOSE, NULL, 0, NULL, 0, &got, NULL);
    CloseHandle(handle);
}

static HANDLE gateway_open(DWORD *error)
{
    return mon_gate_open("RdcTouch", error);
}
#else
#define source_hosted(index) 0
static struct tray_source sources[] = {
    {"\\\\.\\RDCPS2", "SYSTEM\\CurrentControlSet\\Services\\rdcps2", INVALID_HANDLE_VALUE},
    {"\\\\.\\RDCSMB", "SYSTEM\\CurrentControlSet\\Services\\rdcsmb", INVALID_HANDLE_VALUE},
    {"\\\\.\\RDCHIDI", "SYSTEM\\CurrentControlSet\\Services\\rdchidi", INVALID_HANDLE_VALUE},
    {"\\\\.\\RdcTouch", "SYSTEM\\CurrentControlSet\\Services\\rdctouch", INVALID_HANDLE_VALUE},
    {"\\\\.\\RDCTSER", "SYSTEM\\CurrentControlSet\\Services\\rdctser", INVALID_HANDLE_VALUE}
};
#define source_count (sizeof sources / sizeof sources[0])
#endif

/* The tooltip keeps the product text; windows name the program. */
static const char title[] = "Keyboards and Pointing Devices (RDC)";
/* Heads the quick save's notice, a balloon or our own. */
static const char notice_title[] = "RDC WinHID";
static const char program[] = "RDC WinHID Monitor " RDCH_PRODUCT_VERSION;
static const char *const labels[] = {
    "Touching", "Pen in range", "Touch ready", "Pad disabled", "Error or refused",
    "Not ready", "No touch device", "Unavailable"
};
static HWND owner, fallback, detail, indicator;
static HINSTANCE instance;
static HMODULE shell;
static notify_fn notify;
static execute_fn execute;
static UINT restart, show_message;
static int visible, added, modern, balloons, have_uac, balloon_clicks;
/* Record 0013, section 4: a system with a tray, ShowStatus as last read,
   and whether the small window may stand in for a refused icon. */
static int tray_system, startup_show, window_ok;
static int quick_detail;
static HANDLE quick_thread, stop;
static struct mon_quick quick;
static struct mon_quick_key quick_key;
static const char saved[] = "Saved to %s.";
static const char click_line[] = " Click to open the folder.";
static const char failed[] = "The files could not be saved.";
/* Room for the folder and the sentences around it. */
#define QUICK_TEXT_SIZE 640
/* What a balloon holds, the NUL included. */
#define BALLOON_SIZE 256
/* The folder a click on the notice now showing opens; empty for a notice
 * that names none. */
static char notice_folder[MON_QUICK_PATH];
static const char busy[] = "A quick save is running.";
static char tip[TRAY_TIP_SIZE_V2];
/* Record 0013, section 14.5. */
static struct mon_kinds kinds_now;
static unsigned last_kind, kept_kind, menu_signature;
static struct mon_use in_use;

static void result_detail(const char *text);
static void show_command(unsigned command);
static void source_close(unsigned index);
static void small_window(HICON icon);
static void small_size(int tall);

static struct quick_child child;

static int client_path(char *path, unsigned capacity)
{
    DWORD size = GetModuleFileNameA(NULL, path, capacity);
    char *end, *prev;
    if (!size || size >= capacity) return 0;
    end = path + size;
    do {
        prev = CharPrevA(path, end);
        if (prev == end) return 0;
        if (*prev == '\\') break;
        end = prev;
    } while (end != path);
    if (end == path || (unsigned)(end - path) + sizeof "RDCHCF32.EXE" > capacity)
        return 0;
    lstrcpyA(end, modern ? "RDCHCF32.EXE" : "RDCHCFN.EXE");
    return 1;
}

static int quick_cancelled(void)
{
    return WaitForSingleObject(stop, 0) == WAIT_OBJECT_0;
}

static DWORD WINAPI quick_worker(void *ctx)
{
    child.stop = stop;
    child.flags = !MON_9X && balloons ? 0x08000000UL : 0;
    if (client_path(child.path, sizeof child.path)) mon_quick_child_run(&quick, &child);
    PostMessageA((HWND)ctx, TRAY_QUICK_DONE, 0, 0);
    return 0;
}

static LRESULT CALLBACK fallback_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT answer;
    if (face_color(msg, wp, lp, &answer)) return answer;
    if (msg == WM_CLOSE) {
        if (quick_detail) {
            quick_detail = 0;
            ShowWindow(wnd, SW_HIDE);
            if (detail) small_size(0);
            return 0;
        }
        show_command(MENU_EXIT);
        return 0;
    }
    if (msg == WM_COMMAND) {
        show_command(LOWORD(wp));
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static unsigned tip_size(void)
{
    return balloons ? TRAY_TIP_SIZE_V2 : TRAY_TIP_SIZE;
}

static unsigned menu_shape(void)
{
    unsigned kinds[4], i, n = mon_menu_kinds(&kinds_now, kinds);
    unsigned shape = mon_menu_calibrate(&kinds_now) ? 1 : 0;
    for (i = 0; i < n; ++i) shape |= 1U << kinds[i];
    return shape;
}

static const char startup_label[] = "Show the status icon when Windows starts";

/* startup: the icon's own menu, which also holds the ShowStatus choice. */
static void menu_items(HMENU menu, int startup)
{
    unsigned kinds[4], i, n = mon_menu_kinds(&kinds_now, kinds);
    for (i = 0; i < n; ++i)
        AppendMenuA(menu, MF_STRING, MENU_KIND + kinds[i], mon_kind_label(kinds[i]));
    if (n) AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(menu, MF_STRING, MENU_SETTINGS, "Settings");
    /* Calibrate only with a screen or pen that offers capture (section 1). */
    if (mon_menu_calibrate(&kinds_now)) AppendMenuA(menu, MF_STRING, MENU_CALIBRATE, "Calibrate");
    AppendMenuA(menu, MF_STRING | ((quick_thread || child.process) ? MF_GRAYED : 0), MENU_QUICK,
                "Quick save (report + snapshot)");
    AppendMenuA(menu, MF_STRING, MENU_DIAGNOSTICS, "Diagnostics");
    if (startup && tray_system)
        AppendMenuA(menu, MF_STRING | (startup_show ? MF_CHECKED : 0), MENU_STARTUP, startup_label);
    AppendMenuA(menu, MF_STRING, MENU_ABOUT, "About");
    AppendMenuA(menu, MF_STRING, MENU_EXIT, "Exit");
}

static void icon_data(NOTIFYICONDATAA *data)
{
    mon_zero(data, sizeof *data);
    /* Use the original 64-character structure on early Shell versions; Shell32
       5.0 reads the 128-character tip from the version 2 structure. */
#if MON_9X
    data->cbSize = balloons ? FIELD_OFFSET(NOTIFYICONDATAA, dwInfoFlags) + sizeof data->dwInfoFlags :
                              FIELD_OFFSET(NOTIFYICONDATAA, szTip) + TRAY_TIP_SIZE;
#else
    data->cbSize = balloons ? sizeof *data : FIELD_OFFSET(NOTIFYICONDATAA, szTip) + TRAY_TIP_SIZE;
#endif
    data->hWnd = owner;
    data->uID = 1;
}

/* The small window, larger while it shows a long result: a path without spaces
 * does not fit its usual width. */
static void small_size(int tall)
{
    SetWindowPos(fallback, NULL, 0, 0, tall ? 520 : 385, tall ? 250 : 150,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    MoveWindow(detail, 49, 9, tall ? 450 : 315, tall ? 160 : 84, TRUE);
}

static void result_detail(const char *text)
{
    quick_detail = 1;
    small_window(LoadIconA(instance, MAKEINTRESOURCEA(205)));
    if (detail) {
        small_size(lstrlenA(text) > 40);
        SetWindowTextA(detail, text);
    }
}

/* The icon's balloon set to text; an empty text takes a balloon away. */
static int balloon_set(const char *text)
{
    NOTIFYICONDATAA data;

    if (!added || !balloons || lstrlenA(text) >= (int)sizeof data.szInfo) return 0;
    icon_data(&data);
#if MON_9X
    data.cbSize = FIELD_OFFSET(NOTIFYICONDATAA, dwInfoFlags) + sizeof data.dwInfoFlags;
#else
    data.cbSize = sizeof data;
#endif
    data.uFlags = NIF_INFO;
    lstrcpyA(data.szInfo, text);
    lstrcpyA(data.szInfoTitle, notice_title);
    return notify(NIM_MODIFY, &data) != 0;
}

/* The user's switch for balloons (XP and later): with it off the shell takes
 * the call and shows nothing. */
static int balloons_off(void)
{
    static const char name[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
    HKEY key;
    DWORD value = 1, type = 0, size = sizeof value;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, name, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExA(key, "EnableBalloonTips", NULL, &type, (BYTE *)&value,
                         &size) != ERROR_SUCCESS || type != REG_DWORD)
        value = 1;
    RegCloseKey(key);
    return !value;
}

static void open_notice_folder(void)
{
    if (notice_folder[0] && execute)
        execute(owner, "open", notice_folder, NULL, NULL, SW_SHOWNORMAL);
}

/* A click already queued belongs to the notice just withdrawn, and neither
 * the shell nor our notice says which one it was: every one is answered while
 * its folder is still held.  Of the icon's other messages the last that asks
 * for the menu is put back; the rest only report the pointer. */
static void answer_queued_clicks(void)
{
    MSG msg;
    WPARAM wp = 0;
    LPARAM menu = 0;

    while (PeekMessageA(&msg, owner, TRAY_EVENT, TRAY_EVENT, PM_REMOVE)) {
        if (msg.lParam == MON_NIN_CLICK) open_notice_folder();
        else if (msg.lParam == WM_RBUTTONUP || msg.lParam == WM_CONTEXTMENU ||
                 msg.lParam == WM_LBUTTONUP) {
            wp = msg.wParam;
            menu = msg.lParam;
        }
    }
    if (menu) PostMessageA(owner, TRAY_EVENT, wp, menu);
}

/* A balloon where one can be shown and reports its click, else the program's
 * own notice at the tray corner, else (a system without a tray) the small window.  balloon is the
 * text for the shell, NULL where it cannot hold it; plain is the text for the
 * window, which takes no click. */
static void show_notice(const char *balloon, const char *text, const char *plain,
                        const char *folder)
{
    /* Every notice replaces the one before, whichever kind that was, so that
     * a click always belongs to the folder kept here. */
    mon_pop_close();
    balloon_set("");
    answer_queued_clicks();
    /* A folder is a quick save's path, which fits. */
    lstrcpyA(notice_folder, folder ? folder : "");
    if (balloon && balloon_clicks && !balloons_off() && balloon_set(balloon)) return;
    if (tray_system && mon_pop_show(instance, owner, TRAY_EVENT, notice_title, text)) return;
    result_detail(plain);
}

static void show_result(const char *text)
{
    show_notice(text, text, text, NULL);
}

/* The message of a finished save. */
static void save_text(char *out, const char *folder, int click)
{
    wsprintfA(out, saved, folder);
    if (click) lstrcatA(out, click_line);
}

/* The folder is never cut: a text the shell cannot hold goes to our own
 * notice whole. */
static void save_notice(const char *folder)
{
    char text[QUICK_TEXT_SIZE], plain[QUICK_TEXT_SIZE];

    /* A balloon and our own notice take a click; the small window does not. */
    save_text(text, folder, 1);
    save_text(plain, folder, 0);
    show_notice(lstrlenA(text) < BALLOON_SIZE ? text : NULL, text, plain, folder);
}

static void quick_menu(void)
{
    if (fallback) {
        EnableMenuItem(GetMenu(fallback), MENU_QUICK,
                       MF_BYCOMMAND | ((quick_thread || child.process) ? MF_GRAYED : MF_ENABLED));
        DrawMenuBar(fallback);
    }
}

/* A save with parts missing counts as saved where its report was written. */
static int report_written(const char *folder)
{
    static const char name[] = "\\REPORT.TXT";
    char path[MON_QUICK_PATH + sizeof name];
    HANDLE file;

    if (!folder[0]) return 0;
    lstrcpyA(path, folder);
    lstrcatA(path, name);
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
    /* A report another program holds is written all the same. */
    if (file == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_SHARING_VIOLATION;
    CloseHandle(file);
    return 1;
}

static void quick_complete(void)
{
    CloseHandle(quick_thread);
    quick_thread = NULL;
    mon_quick_child_reap(&quick, &child, 0);
    quick_menu();
    if (quick_cancelled()) return;
    if (quick.result == QUICK_SAVED ||
        (quick.result == QUICK_INCOMPLETE && report_written(quick.path)))
        save_notice(quick.path);
    else show_result(failed);
}

static int register_key(void *ctx, unsigned mods, unsigned vk)
{
    return RegisterHotKey((HWND)ctx, QUICK_KEY_ID, mods, vk) != 0;
}

static void unregister_key(void *ctx)
{
    UnregisterHotKey((HWND)ctx, QUICK_KEY_ID);
}

void mon_tray_key(DWORD setting)
{
    if (owner && mon_quick_key_update(&quick_key, (unsigned)setting, owner,
                                      register_key, unregister_key))
        result_detail("Another program uses this key. Choose another in Settings.");
}

int mon_tray_pending(void)
{
    return quick_thread != NULL;
}

/* The view goes; wheel, hot key and the other duties stay. */
static void hide_view(void)
{
    NOTIFYICONDATAA data;
    unsigned i;

    visible = 0;
    if (added) {
        icon_data(&data);
        notify(NIM_DELETE, &data);
        added = 0;
    }
    if (fallback) ShowWindow(fallback, SW_HIDE);
    for (i = 0; i < source_count; ++i) source_close(i);
}

static void show_view(int window)
{
    unsigned i;

    window_ok = window;
    visible = 1;
    for (i = 0; i < source_count; ++i)
        sources[i].tried = GetTickCount() - TRAY_RETRY_MS;
    mon_tray_tick();
}

/* Absent means shown where there is a tray, and hidden where there is none. */
static int read_startup(HKEY key)
{
    DWORD value = ReadDword(key, RDC_SET_ShowStatus,
                            tray_system ? RDC_SET_ShowStatus_DEFAULT : 0);

    if (value > RDC_SET_ShowStatus_MAX) value = tray_system ? RDC_SET_ShowStatus_DEFAULT : 0;
    return value == 1;
}

static void startup_apply(int show)
{
    startup_show = show;
    if (show) show_view(!tray_system);
    else hide_view();
}

/* Only a change acts, so /STATUS and Exit hold until the choice is altered. */
void mon_tray_setting(HKEY key)
{
    int show;

    if (!owner) return;
    show = read_startup(key);
    if (show != startup_show) startup_apply(show);
}

static void toggle_startup(void)
{
    DWORD value = !startup_show;
    HKEY key;
    LONG result;

    if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\RDC\\WinHid", 0, NULL,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    result = RegSetValueExA(key, RDC_SET_ShowStatus, 0, REG_DWORD,
                            (const BYTE *)&value, sizeof value);
    RegCloseKey(key);
    if (result == ERROR_SUCCESS) startup_apply((int)value);
}

static void show_command(unsigned command)
{
    HANDLE token;
    DWORD elevated = 0, size;
    char path[MAX_PATH];
    DWORD thread_id;
    const char *verb = NULL, *args = NULL;

    if (command == MENU_STARTUP) {
        toggle_startup();
        return;
    }
    if (command == MENU_QUICK) {
        if (quick_cancelled()) return;
        if (quick_thread || !mon_quick_begin(&quick)) {
            show_result(busy);
            return;
        }
        quick_detail = 0;
        quick_thread = CreateThread(NULL, 0, quick_worker, owner, 0, &thread_id);
        if (!quick_thread) {
            mon_quick_finish(&quick, 0);
            show_result(failed);
        }
        quick_menu();
        return;
    }
    if (command == MENU_ABOUT) {
        MessageBoxA(owner, program, program, MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (command == MENU_EXIT) {
        hide_view();
        return;
    }
    if (command > MENU_KIND && command <= MENU_KIND + RDCH_ST_KIND_LAST) {
        /* Each type opens its own place in the client. */
        if (!execute || !client_path(path, sizeof path)) return;
        args = command == MENU_KIND + RDCH_ST_KIND_PAD ? "/touchpad" :
               command == MENU_KIND + RDCH_ST_KIND_STICK ? "/trackpoint" :
               command == MENU_KIND + RDCH_ST_KIND_SCREEN ? "/touchscreen" :
               command == MENU_KIND + RDCH_ST_KIND_PEN ? "/pen" : NULL;
        execute(owner, NULL, path, args, NULL, SW_SHOWNORMAL);
        return;
    }
    if (!execute || command < MENU_SETTINGS || command > MENU_DIAGNOSTICS) return;
    if (!client_path(path, sizeof path)) return;
    if (command == MENU_CALIBRATE) {
        args = "/CALIBRATE";
        if (have_uac) {
            if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
                GetTokenInformation(token, (TOKEN_INFORMATION_CLASS)20,
                                    &elevated, sizeof elevated, &size);
                CloseHandle(token);
            }
            if (!elevated) {
                verb = "runas";
                args = "/CALIBRATE /ELEVATED";
            }
        }
    }
    if (command == MENU_DIAGNOSTICS) args = "/DIAGNOSTICS";
    execute(owner, verb, path, args, NULL, SW_SHOWNORMAL);
}

static void small_window(HICON icon)
{
    HMENU menu;
    if (!fallback) {
        menu = CreateMenu();
        if (!menu) return;
        menu_items(menu, 0);
        fallback = CreateWindowExA(0, "RdcHidStatus", program,
                    WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                    CW_USEDEFAULT, CW_USEDEFAULT, 385, 150, NULL, menu, instance, NULL);
        if (!fallback) {
            DestroyMenu(menu);
            return;
        }
        indicator = CreateWindowExA(0, "STATIC", NULL, WS_CHILD | WS_VISIBLE | SS_ICON,
                                    9, 9, 32, 32, fallback, NULL, instance, NULL);
        /* A folder's & is shown as it is. */
        detail = CreateWindowExA(0, "STATIC", tip, WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
                                 49, 9, 315, 84, fallback, NULL, instance, NULL);
    }
    if (indicator) SendMessageA(indicator, STM_SETICON, (WPARAM)icon, 0);
    if (!IsWindowVisible(fallback)) ShowWindow(fallback, SW_SHOWNORMAL);
}

static void source_close(unsigned index)
{
    struct tray_source *s = &sources[index];

    if (s->handle == INVALID_HANDLE_VALUE) return;
#if MON_9X
    if (source_hosted(index)) {
        DWORD got;
        DeviceIoControl(s->handle, TRAY_WK_CLOSE, NULL, 0, NULL, 0, &got, NULL);
    }
#endif
    CloseHandle(s->handle);
    s->handle = INVALID_HANDLE_VALUE;
}

static void poll_sources(unsigned *rank, int *present, int *missing, int *pad, int *incomplete,
                         struct mon_kinds *kinds)
{
    unsigned i;
    DWORD got, now = GetTickCount();
    rdch_u8 bytes[RDCH_ST_MAX_BLOCK];
#if !MON_9X
    HKEY key;
#endif

    for (i = 0; i < source_count; ++i) {
        struct tray_source *s = &sources[i];
        if (s->handle == INVALID_HANDLE_VALUE && now - s->tried >= TRAY_RETRY_MS) {
#if MON_9X
            DWORD share = i ? FILE_SHARE_READ | FILE_SHARE_WRITE : 0, error = 0;
            s->tried = now;
            s->handle = source_hosted(i) ? gateway_open(&error) :
                CreateFileA(s->device, 0, share, NULL, OPEN_EXISTING, 0, NULL);
            if (s->handle == INVALID_HANDLE_VALUE) {
                if (!source_hosted(i)) error = GetLastError();
                /* RDCHID is the primary 9x source. RDCTOUCH is optional; on 95
                 * a missing WDMKIT or RdcTouch link means no hosted screen, and
                 * a gateway that fails its version check leaves the census
                 * incomplete. */
                s->incomplete = i == 0 ||
                    (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND);
            }
#else
            LONG opened = RegOpenKeyExA(HKEY_LOCAL_MACHINE, s->service, 0, KEY_QUERY_VALUE, &key);
            s->tried = now;
            s->incomplete = opened != ERROR_FILE_NOT_FOUND && opened != ERROR_PATH_NOT_FOUND;
            if (opened == ERROR_SUCCESS) {
                LONG absent;
                RegCloseKey(key);
                s->handle = CreateFileA(s->device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                        NULL, OPEN_EXISTING, 0, NULL);
                absent = GetLastError();
                s->incomplete = s->handle == INVALID_HANDLE_VALUE &&
                    (i != 3 || (absent != ERROR_FILE_NOT_FOUND && absent != ERROR_PATH_NOT_FOUND));
            }
#endif
            if (s->handle != INVALID_HANDLE_VALUE) {
                mon_zero(bytes, 12);
                if (!DeviceIoControl(s->handle, RDCHCTL_GET_VERSION, NULL, 0, bytes, 12, &got, NULL) ||
                    !mon_status_cap(bytes, got)) {
                    source_close(i);
                    s->incomplete = 1;
                }
            }
        }
        if (s->handle != INVALID_HANDLE_VALUE) {
            mon_zero(bytes, sizeof bytes);
            if (DeviceIoControl(s->handle, RDCHCTL_STATUS, NULL, 0, bytes, sizeof bytes,
                                &got, NULL) &&
                mon_status_reply(bytes, got, rank, present, missing, pad, incomplete, kinds)) {
                /* An empty reply also completes this source's census. */
                s->incomplete = 0;
                continue;
            }
            source_close(i);
            s->incomplete = 1;
            s->tried = now;
        }
        if (s->incomplete) *incomplete = 1;
    }
}

void mon_tray_tick(void)
{
    NOTIFYICONDATAA data;
    unsigned rank = NO_DEVICE, serial_rank = NO_DEVICE, icon_id, shape;
    static unsigned installed_icon;
    static char installed_tip[TRAY_TIP_SIZE];
    struct mon_kinds kinds;
    char head[sizeof tip], line[TRAY_TIP_SIZE];
    const char *attention;
    HICON icon;
    int missing = 0, incomplete = 0, present = 0, pad = 0, another_session = 0;
    rdch_u8 row[RDCH_ST_ENTRY_SIZE];
    const char *state;

    int serial_unavailable = 0;
#if MON_9X
    int serial_present = 0;
#else
    int serial_present = balloons && mon_serial_view(row, &serial_unavailable);

    if (serial_present && !serial_unavailable &&
        (rdch_get16(row + 22) & RDCH_ST_CAP_CAPTURE_READY))
        mon_first_use();
#endif
    if (quick_thread && WaitForSingleObject(quick_thread, 0) == WAIT_OBJECT_0)
        quick_complete();
    if (!quick_thread && child.process) {
        mon_quick_child_reap(&quick, &child, 0);
        if (!child.process) quick_menu();
    }
    if (!visible) return;
    mon_zero(&kinds, sizeof kinds);
    poll_sources(&rank, &present, &missing, &pad, &incomplete, &kinds);
    if (balloons) {
        if (serial_present) {
            mon_status_row(row, &serial_rank, &present, &missing, &pad);
            mon_kinds_row(row, &kinds);
        }
        if (serial_rank < rank) rank = serial_rank;
        if (serial_unavailable == 2) another_session = 1;
        else if (serial_unavailable) incomplete = 1;
    }
    rank = mon_status_rank(rank, present, incomplete);
    state = rank == READY && pad ? "Pad active" : labels[rank];
    attention = missing ? "Needs calibration" :
        another_session ? "In use by another session" :
        incomplete && present ? "Some sources unavailable" : NULL;
    lstrcpyA(head, title);
    lstrcatA(head, "\n");
    lstrcatA(head, attention ? attention : state);
    if (!attention && rank > READY) attention = state;
    /* The kind in use is also the last used one. */
    kinds.touched = mon_in_use(&in_use, kinds.active);
    /* A serial screen held by another session is not a complete census. */
    last_kind = mon_last_used(&kept_kind, &kinds, !incomplete && !another_session);
    kinds_now = kinds;
    mon_tip(tip, tip_size(), head, &kinds);
    mon_line(line, sizeof line, attention, state, &kinds);
    shape = menu_shape();
    if (fallback && shape != menu_signature) {
        HMENU menu = CreateMenu(), old = GetMenu(fallback);
        if (menu) {
            menu_items(menu, 0);
            if (SetMenu(fallback, menu)) {
                if (old) DestroyMenu(old);
                DrawMenuBar(fallback);
                menu_signature = shape;
            } else DestroyMenu(menu);
        }
    } else menu_signature = shape;
    icon_id = mon_icon(rank, rank == TOUCHING || rank == PEN ? kinds.touched : last_kind);
    icon = LoadIconA(instance, MAKEINTRESOURCEA(icon_id));
    /* The icon can change with the last-used kind while rank and tip stay. */
    if (notify && icon && (!added || installed_icon != icon_id || lstrcmpA(installed_tip, line))) {
        icon_data(&data);
        data.uFlags = NIF_MESSAGE | NIF_TIP | NIF_ICON;
        data.uCallbackMessage = TRAY_EVENT;
        data.hIcon = icon;
        lstrcpyA(data.szTip, line);
        if (added && !notify(NIM_MODIFY, &data)) {
            notify(NIM_DELETE, &data);
            added = 0;
        }
        if (!added) added = notify(NIM_ADD, &data) != 0;
        if (added) {
            installed_icon = icon_id;
            lstrcpyA(installed_tip, line);
        }
    }
    /* A refused icon is tried again at the next tick; at logon no window
       opens in its place. */
    if (!added) {
        if (window_ok) small_window(icon);
    } else if (fallback && !quick_detail) ShowWindow(fallback, SW_HIDE);
    if (detail && !quick_detail) SetWindowTextA(detail, tip);
}

void mon_tray_show(void)
{
    show_view(1);
}

int mon_tray_argument(const char *arg)
{
    const char *p = GetCommandLineA();
    int quote = 0;
    for (; *p && (quote || (*p != ' ' && *p != '\t')); ++p)
        if (*p == '"') quote = !quote;
    while (*p == ' ' || *p == '\t') ++p;
    return lstrcmpiA(p, arg) == 0;
}

void mon_tray_start(HWND wnd, HINSTANCE inst, unsigned major, unsigned minor,
                    int explicit_show, HANDLE shutdown)
{
    WNDCLASSA cls;
    HKEY key = NULL;

    owner = wnd;
    instance = inst;
    stop = shutdown;
#if MON_9X
    {
        unsigned i;
        source_count = mon_9x_source_count(minor);
        tray_minor = minor;
        for (i = 0; i < source_count; ++i) {
            sources[i].device = mon_9x_source(i);
            sources[i].handle = INVALID_HANDLE_VALUE;
        }
    }
#endif
    modern = major >= 4 || (major == 3 && minor >= 51);
    tray_system = major >= 4;
    balloons = !MON_9X && major >= 5;
    /* The shell of Windows 2000 reports no click on a balloon. */
    balloon_clicks = !(!MON_9X && major == 5 && minor == 0);
    have_uac = !MON_9X && major >= 6;
    shell = LoadLibraryA("shell32.dll");
    if (shell) {
#if MON_9X
        typedef HRESULT (CALLBACK *version_fn)(DWORD *);
        DWORD version[5] = {sizeof version, 0, 0, 0, 0};
        version_fn get_version = (version_fn)GetProcAddress(shell, "DllGetVersion");
        balloons = get_version && SUCCEEDED(get_version(version)) && version[1] >= 5;
#endif
        notify = (notify_fn)GetProcAddress(shell, "Shell_NotifyIconA");
        execute = (execute_fn)GetProcAddress(shell, "ShellExecuteA");
    }
    restart = RegisterWindowMessageA("TaskbarCreated");
    show_message = RegisterWindowMessageA("RdcHidMonShowStatus");
    mon_zero(&cls, sizeof cls);
    cls.lpfnWndProc = fallback_proc;
    cls.hInstance = inst;
    cls.hCursor = LoadCursorA(NULL, IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    cls.lpszClassName = "RdcHidStatus";
    RegisterClassA(&cls);
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\RDC\\WinHid", 0, KEY_QUERY_VALUE,
                     &key) != ERROR_SUCCESS)
        key = NULL;
    startup_show = read_startup(key);
    if (key) RegCloseKey(key);
#if !MON_9X
    mon_start_begin(shutdown, major, minor);
#endif
    if (explicit_show) show_view(1);
    else if (startup_show) show_view(!tray_system);
}

int mon_tray_message(UINT msg, WPARAM wp, LPARAM lp)
{
    HMENU menu;
    POINT point;
    unsigned command;

    /* The hidden window can keep the keyboard focus after the menu: Alt+F4
     * there must not end the program. /EXIT and Setup send WM_CLOSE. */
    if (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_CLOSE) return 1;
    if (msg == TRAY_QUICK_DONE) {
        /* The worker posts just before it returns; the timer completes a late exit. */
        if (quick_thread && WaitForSingleObject(quick_thread, 0) == WAIT_OBJECT_0)
            quick_complete();
        return 1;
    }
    if (msg == WM_HOTKEY && wp == QUICK_KEY_ID) {
        if (mon_quick_key_match(&quick_key, (unsigned long)lp)) show_command(MENU_QUICK);
        return 1;
    }
    if (show_message && msg == show_message) {
        mon_tray_show();
        return 1;
    }
    if (restart && msg == restart) {
        added = 0;
        mon_tray_tick();
        return 1;
    }
    if (msg != TRAY_EVENT) return 0;
    if (lp == MON_NIN_CLICK) {
        open_notice_folder();
        return 1;
    }
    if (lp != WM_RBUTTONUP && lp != WM_CONTEXTMENU && lp != WM_LBUTTONUP) return 1;
    menu = CreatePopupMenu();
    if (!menu) return 1;
    menu_items(menu, 1);
    GetCursorPos(&point);
    SetForegroundWindow(owner);
    command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                             point.x, point.y, 0, owner, NULL);
    PostMessageA(owner, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (command) show_command(command);
    return 1;
}

void mon_tray_stop(void)
{
    mon_tray_key(0);
    mon_pop_close();
#if !MON_9X
    mon_start_end();
#endif
    if (quick_thread) {
        WaitForSingleObject(quick_thread, INFINITE);
        quick_complete();
    }
    mon_quick_child_reap(&quick, &child, 1);
    show_command(MENU_EXIT);
    if (fallback) DestroyWindow(fallback);
    if (shell) FreeLibrary(shell);
}
