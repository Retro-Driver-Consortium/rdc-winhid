/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the settings window (record 0049) does outside its pages: files, the
 * log, calibration, the start with administrator rights, and the switches. */
#include "ui/uireal.h"
#include "client.h"
#ifndef CAL_NT31
#include "rdchmon/quickwin.h"
#endif
#include "calcli/calmain.h"
#include "calcli/calui_logic.h"
#include "rdchmon/monlogic.h"
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include "facecolor.h"
#include "touchsound.h"

#define ID_REFRESH 106
#define ID_SAVE_LOG 107
#define ANY_PLACE 9             /* /padsettings: no pad or stick in particular */

static const char log_class[] = "RdcHidLog";
static HWND log_window, log_edit, refresh, save_log;

static HWND control(HWND parent, const char *kind, const char *text, DWORD style,
                    int x, int y, int width, int height, unsigned id)
{
    HWND w = CreateWindowExA(0, kind, text, WS_CHILD | WS_VISIBLE | style,
                             x, y, width, height, parent, (HMENU)id, app.instance, NULL);
    if (w) SendMessageA(w, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 0);
    return w;
}

static const char *type_note_text(unsigned kind)
{
    return kind == RDCH_ST_KIND_PAD ? "No touch pad found." :
           kind == RDCH_ST_KIND_STICK ? "No TrackPoint found." :
           kind == RDCH_ST_KIND_SCREEN ? "No touch screen found." : "No pen found.";
}

static int file_dialog(HWND parent, char *path, const char *offered)
{
    OPENFILENAMEA dialog;
    cf_zero(&dialog, sizeof(dialog));
    lstrcpynA(path, offered, CF_PATH);
    /* Win95 and NT 3.51 accept the original OPENFILENAME size. */
    dialog.lStructSize = offsetof(OPENFILENAMEA, lpTemplateName) + sizeof(LPCSTR);
    dialog.hwndOwner = parent;
    dialog.lpstrFilter = "Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = CF_PATH;
    dialog.lpstrDefExt = "txt";
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
#ifdef CAL_NT31
    {
        typedef BOOL (WINAPI *save_dialog_fn)(LPOPENFILENAMEA);
        HMODULE common = LoadLibraryA("COMDLG32.DLL");
        save_dialog_fn save_dialog;
        int ok;
        if (!common) return 0;
        save_dialog = (save_dialog_fn)GetProcAddress(common, "GetSaveFileNameA");
        ok = save_dialog && save_dialog(&dialog);
        FreeLibrary(common);
        return ok;
    }
#else
    return GetSaveFileNameA(&dialog) != 0;
#endif
}

typedef LPITEMIDLIST (WINAPI *browse_fn)(LPBROWSEINFOA);
typedef BOOL (WINAPI *id_path_fn)(LPCITEMIDLIST, LPSTR);
typedef HRESULT (WINAPI *allocator_fn)(LPMALLOC *);

static int folder_dialog(HWND parent, char *folder)
{
    HMODULE shell = LoadLibraryA("SHELL32.DLL");
    browse_fn browse;
    id_path_fn get_path;
    allocator_fn get_allocator;
    IMalloc *allocator;
    LPITEMIDLIST id;
    BROWSEINFOA dialog;
    char display[CF_PATH];
    int ok = 0;
    if (!shell) return 0;
    browse = (browse_fn)GetProcAddress(shell, "SHBrowseForFolderA");
    get_path = (id_path_fn)GetProcAddress(shell, "SHGetPathFromIDListA");
    get_allocator = (allocator_fn)GetProcAddress(shell, "SHGetMalloc");
    if (browse && get_path && get_allocator && get_allocator(&allocator) == S_OK) {
        cf_zero(&dialog, sizeof(dialog));
        dialog.hwndOwner = parent;
        dialog.pszDisplayName = display;
        dialog.lpszTitle = "Choose a folder for the snapshot.";
        dialog.ulFlags = BIF_RETURNONLYFSDIRS;
        id = browse(&dialog);
        if (id) {
            ok = get_path(id, folder) != 0;
            allocator->lpVtbl->Free(allocator, id);
        }
        allocator->lpVtbl->Release(allocator);
    } else {
        /* The original NT 3.51 shell has no folder browser. */
        if (file_dialog(parent, folder, "RDCHSET.TXT")) {
            cf_parent(folder);
            ok = folder[0] != 0;
        }
    }
    FreeLibrary(shell);
    return ok;
}

/* one: path is the file that was written, not a folder of them. */
static void show_result(HWND w, int result, const char *path, int one)
{
    char text[CF_PATH + 100];
    if (result == CF_DONE || result == CF_INCOMPLETE) {
        wsprintfA(text, one ? "Saved to %s." : "The files are saved in %s.", path);
        if (result == CF_INCOMPLETE) lstrcatA(text, "\r\nSome parts could not be saved.");
    } else {
        lstrcpyA(text, result == CF_REFUSED ? "There is nothing to take a snapshot of." :
                                           "The files could not be saved.");
    }
    MessageBoxA(w, text, CF_TITLE, MB_OK | (result ? MB_ICONEXCLAMATION : MB_ICONINFORMATION));
}

struct log_text {
    unsigned used;
    char text[CF_LOG_MAX * 2 + 1024];
};

static int log_append(void *ctx, const void *p, unsigned n)
{
    struct log_text *log = ctx;
    if (n >= sizeof(log->text) - log->used) return 0;
    CopyMemory(log->text + log->used, p, n);
    log->used += n;
    log->text[log->used] = 0;
    return 1;
}

static void refresh_log(void)
{
    struct log_text *log = GlobalAlloc(GPTR, sizeof(*log));
    struct cf_output out;
    if (!log) {
        SetWindowTextA(log_edit, "The log could not be read.");
        return;
    }
    out.write = log_append;
    out.context = log;
    out.failed = 0;
    cf_view_log(&out);
    SetWindowTextA(log_edit, out.failed ? "The log could not be read." : log->text);
    GlobalFree(log);
}

static LRESULT CALLBACK log_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    int width, height;
    HWND font_ref;
    char path[CF_PATH];
    LRESULT answer;
    if (face_color(m, wp, lp, &answer)) return answer;
    switch (m) {
    case WM_CREATE:
        log_edit = control(w, "EDIT", "", WS_BORDER | WS_VSCROLL | WS_HSCROLL |
                           ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL,
                           8, 8, 500, 220, 0);
        font_ref = log_edit;
        SendMessageA(font_ref, WM_SETFONT, (WPARAM)GetStockObject(ANSI_FIXED_FONT), 0);
        SendMessageA(log_edit, EM_SETLIMITTEXT, sizeof(((struct log_text *)0)->text), 0);
        refresh = control(w, "BUTTON", "Refresh", WS_TABSTOP, 8, 235, 85, 24, ID_REFRESH);
        save_log = control(w, "BUTTON", "Save...", WS_TABSTOP, 101, 235, 85, 24, ID_SAVE_LOG);
        refresh_log();
        return 0;
    case WM_SIZE:
        width = LOWORD(lp);
        height = HIWORD(lp);
        if (width >= 200 && height >= 55) {
            MoveWindow(log_edit, 8, 8, width - 16, height - 48, TRUE);
            MoveWindow(refresh, 8, height - 32, 85, 24, TRUE);
            MoveWindow(save_log, 101, height - 32, 85, 24, TRUE);
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) DestroyWindow(w);
        if (LOWORD(wp) == ID_REFRESH) refresh_log();
        if (LOWORD(wp) == ID_SAVE_LOG && file_dialog(w, path, "RDCHID-LOG.TXT"))
            show_result(w, cf_one_output(path, cf_read_log), path, 1);
        return 0;
    case WM_DESTROY:
        log_window = ui_dialog = NULL;
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

/* The status program beside this one. It may have ended because nothing was
 * left for it to do; a second start of a running one ends at once. */
void cf_start_status_program(void)
{
    char path[CF_PATH], command[CF_PATH + 2];
    STARTUPINFOA start;
    PROCESS_INFORMATION process;

    lstrcpynA(path, app.program, sizeof path);
    if (!cf_join(path, path, "RDCHMON.EXE")) return;
    wsprintfA(command, "\"%s\"", path);
    cf_zero(&start, sizeof start);
    start.cb = sizeof start;
    if (CreateProcessA(path, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

/* A window stays inside the work area, at 640 by 480 with the taskbar on
 * any side. NT 3.1 has no work area to ask for: the screen is it. Windows
 * places a window opened again further down than the one before. */
static void fit_window(HWND w)
{
    RECT area, at;
    int width, height, x, y;

    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &area, 0)) {
        area.left = area.top = 0;
        area.right = GetSystemMetrics(SM_CXSCREEN);
        area.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    if (!GetWindowRect(w, &at)) return;
    width = at.right - at.left;
    height = at.bottom - at.top;
    if (width > area.right - area.left) width = area.right - area.left;
    if (height > area.bottom - area.top) height = area.bottom - area.top;
    x = at.left + width > area.right ? area.right - width : at.left;
    y = at.top + height > area.bottom ? area.bottom - height : at.top;
    if (x < area.left) x = area.left;
    if (y < area.top) y = area.top;
    if (x != at.left || y != at.top || width != at.right - at.left || height != at.bottom - at.top)
        MoveWindow(w, x, y, width, height, TRUE);
}

/* ---- a quick save beside the window ---- */
#ifndef CAL_NT31
static struct mon_quick window_quick;
static struct quick_child window_child;
static HANDLE window_worker;
static HWND quick_owner;

static DWORD WINAPI window_quick_worker(void *ctx)
{
    (void)ctx;
    mon_quick_child_run(&window_quick, &window_child);
    return 0;
}

static void CALLBACK quick_tick(HWND w, UINT m, UINT id, DWORD now)
{
    int result;

    (void)w;
    (void)m;
    (void)now;
    if (window_worker) {
        if (WaitForSingleObject(window_worker, 0) != WAIT_OBJECT_0) return;
        CloseHandle(window_worker);
        window_worker = NULL;
        CloseHandle(window_child.stop);
        window_child.stop = NULL;
        result = window_quick.result == QUICK_SAVED ? CF_DONE :
                 window_quick.result == QUICK_INCOMPLETE ? CF_INCOMPLETE : CF_FAILED;
        mon_quick_child_reap(&window_quick, &window_child, 0);
        if (!window_child.process) KillTimer(NULL, id);
        show_result(quick_owner, result, window_quick.path, 0);
        return;
    }
    mon_quick_child_reap(&window_quick, &window_child, 0);
    if (!window_child.process) KillTimer(NULL, id);
}

static void quick_start(HWND w)
{
    DWORD id, size;
    UINT timer = 0;

    if (!mon_quick_begin(&window_quick)) {
        MessageBoxA(w, "A quick save is running.", CF_TITLE, MB_OK | MB_ICONINFORMATION);
        return;
    }
    quick_owner = w;
    size = GetModuleFileNameA(NULL, window_child.path, sizeof window_child.path);
    if (size && size < sizeof window_child.path &&
        (timer = SetTimer(NULL, 0, 100, (TIMERPROC)quick_tick)) != 0) {
        window_child.stop = CreateEventA(NULL, TRUE, FALSE, NULL);
        if (window_child.stop) {
            window_worker = CreateThread(NULL, 0, window_quick_worker, NULL, 0, &id);
            if (!window_worker) {
                CloseHandle(window_child.stop);
                window_child.stop = NULL;
            }
        }
        if (window_worker) return;
        KillTimer(NULL, timer);
    }
    mon_quick_finish(&window_quick, 0);
    show_result(w, CF_FAILED, window_quick.path, 0);
}

/* The window has gone: a save that still runs is ended. */
static void quick_end(void)
{
    if (window_worker) {
        SetEvent(window_child.stop);
        WaitForSingleObject(window_worker, 15000);
        CloseHandle(window_worker);
        CloseHandle(window_child.stop);
        window_worker = window_child.stop = NULL;
    }
    mon_quick_child_reap(&window_quick, &window_child, 1);
}
#endif

/* ---- calibration ---- */
static HANDLE calibration_child;
static const char *calibration_line;

static void settings_enable(void *ctx, int enabled)
{
    /* The full-screen window went while this one was disabled, so Windows had
     * no window of ours to give the keyboard back to: ui_action_done brings
     * it to the front. */
    if (enabled) ui_action_done();
    else EnableWindow((HWND)ctx, FALSE);
}

static int start_calibration(void *ctx)
{
    int result;

    (void)ctx;
    result = cal_command_line(calibration_line, &calibration_child);
    return calibration_child ? CAL_MODAL_PENDING : result;
}

static void CALLBACK calibration_tick(HWND w, UINT m, UINT id, DWORD now)
{
    (void)w;
    (void)m;
    (void)now;
    if (WaitForSingleObject(calibration_child, 0) == WAIT_TIMEOUT) return;
    KillTimer(NULL, id);
    CloseHandle(calibration_child);
    calibration_child = NULL;
    ui_action_done();
}

/* 1: another process does it, and the window waits. */
static int calibrate(HWND w, const char *line)
{
    calibration_line = line;
    if (cal_run_modal(w, settings_enable, start_calibration) != CAL_MODAL_PENDING) return 0;
    if (SetTimer(NULL, 0, 200, (TIMERPROC)calibration_tick)) return 1;
    WaitForSingleObject(calibration_child, INFINITE);
    CloseHandle(calibration_child);
    calibration_child = NULL;
    ui_action_done();
    return 0;
}

/* ---- the rest ---- */
typedef BOOL (WINAPI *execute_fn)(SHELLEXECUTEINFOA *);

/* Tells one user from another without the name. */
static DWORD user_mark(void)
{
    DWORD mark = 5381;
    const char *p;

    for (p = app.domain; *p; ++p) mark = mark * 33 ^ (BYTE)*p;
    for (p = app.user; *p; ++p) mark = mark * 33 ^ (BYTE)*p;
    return mark;
}

/* This program again with a full token; Windows asks the person first. */
static int elevate(HWND w, const struct ui_device *d, unsigned page)
{
    char path[MAX_PATH], where[48];
    HMODULE shell = LoadLibraryA("SHELL32.DLL");
    execute_fn execute = shell ? (execute_fn)GetProcAddress(shell, "ShellExecuteExA") : NULL;
    SHELLEXECUTEINFOA launch;
    DWORD length = GetModuleFileNameA(NULL, path, sizeof(path));
    unsigned place = ANY_PLACE;
    int started = 0;

    if (d->store != UI_NO_STORE && ui_window_model()->store[d->store].place < PADSET_PLACES)
        place = ui_window_model()->store[d->store].place;
    cf_zero(&launch, sizeof(launch));
    if (execute && length && length < sizeof(path)) {
        launch.cbSize = sizeof(launch);
        launch.hwnd = w;
        launch.lpVerb = "runas";
        launch.lpFile = path;
        wsprintfA(where, "/padsettings %u.%u.%lu", place, page, user_mark());
        launch.lpParameters = where;
        launch.nShow = SW_SHOWNORMAL;
        started = execute(&launch) != 0;
    }
    if (shell) FreeLibrary(shell);
    return started;
}

static void open_text(HWND w, const char *name)
{
    char path[CF_PATH], command[CF_PATH + 32];
    STARTUPINFOA start;
    PROCESS_INFORMATION process;

    if (cf_join(path, app.program, name) && GetFileAttributesA(path) != 0xffffffffUL) {
        /* The name alone, from its folder: an old Notepad takes quotes for a
         * part of the name, a new one ends a name at a space. */
        wsprintfA(command, "NOTEPAD.EXE %s", name);
        cf_zero(&start, sizeof(start));
        start.cb = sizeof(start);
        if (CreateProcessA(NULL, command, NULL, NULL, FALSE, 0, NULL, app.program, &start, &process)) {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return;
        }
    }
    wsprintfA(command, "%s could not be opened.", name);
    MessageBoxA(w, command, CF_TITLE, MB_OK | MB_ICONEXCLAMATION);
}

static void view_log(HWND w)
{
    WNDCLASSA cls;

    if (log_window) {
        SetForegroundWindow(log_window);
        return;
    }
    cf_zero(&cls, sizeof(cls));
    cls.hInstance = app.instance;
    cls.hCursor = LoadCursorA(NULL, IDC_ARROW);
    cls.hIcon = LoadIconA(app.instance, MAKEINTRESOURCEA(1));
    cls.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    cls.lpszClassName = log_class;
    cls.lpfnWndProc = log_proc;
    RegisterClassA(&cls);       /* fails when it is there already */
    log_window = CreateWindowExA(0, log_class, "RDC WinHID Driver log " RDCH_PRODUCT_VERSION,
                                 WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                                 620, 390, w, NULL, app.instance, NULL);
    if (!log_window) return;
    ui_dialog = log_window;
    fit_window(log_window);
    SetFocus(refresh);
}

static void play(void)
{
    const struct ui_model *m = ui_window_model();
    unsigned i;

    for (i = 0; i < m->stores; ++i)
        if (m->store[i].kind == US_USER)
            touch_sound(m->store[i].now[U_SOUNDKIND], m->store[i].now[U_SOUNDPITCH],
                        m->store[i].now[U_SOUNDLENGTH], app.vxd);
}

int cf_ui_action(void *context, HWND w, unsigned action, const struct ui_device *d, unsigned page)
{
    char path[CF_PATH], why[120];
    int result;

    (void)context;
    switch (action) {
    case UA_REPORT:
        if (file_dialog(w, path, "rdchcf32-report.txt"))
            show_result(w, cf_save_report(path, "Save Report", CREATE_ALWAYS), path, 1);
        break;
    case UA_SNAPSHOT:
        if (!cf_snapshot_present()) {
            show_result(w, CF_REFUSED, NULL, 0);
            break;
        }
        if (folder_dialog(w, path)) {
            result = cf_snapshots(path, why, sizeof(why));
            if (why[0]) MessageBoxA(w, why, CF_TITLE, MB_OK | MB_ICONINFORMATION);
            if (result != CF_REFUSED || !why[0]) show_result(w, result, path, 0);
        }
        break;
    case UA_QUICK:
#ifndef CAL_NT31
        if (app.vxd) {
            quick_start(w);
            break;
        }
#endif
        result = cf_quicksave(path);
        show_result(w, result, path, 0);
        break;
    case UA_VIEWLOG:
        view_log(w);
        break;
    case UA_CALIBRATE:
        return calibrate(w, "/CALIBRATE");
    case UA_UNCALIBRATE:
        return calibrate(w, "/RESET");
    case UA_ELEVATE:
        /* Edits of the user's own settings would be lost with the window. */
        if (elevate(w, d, page) && !ui_changed(ui_window_model())) PostMessageA(w, WM_CLOSE, 0, 0);
        break;
    case UA_README:
        open_text(w, "README.TXT");
        break;
    case UA_SETTINGSLIST:
        open_text(w, "SETTINGS.TXT");
        break;
    case UA_PLAY:
        play();
        break;
    }
    return 0;
}

int cf_ui_keys(const char *text)
{
    KEYS keys;

    while (*text == ' ') ++text;
    if (!*text) return 0;
    ParseKeys(text, &keys);
    return keys.Vk ? 1 : -1;
}

/* ---- the switches ---- */
/* A question about a direction that nobody answered. */
static const char *put_back(void)
{
    int recovered = ui_real_recovered();

    return recovered > 0 ? "The old direction of the touch screen is back, because nobody said that the new one was right." :
           recovered < 0 ? "The old direction of the touch screen could not be put back." : NULL;
}

static int run(struct ui_start *start)
{
    int result;

    start->instance = app.instance;
    start->title = CF_TITLE;
    start->recall = ui_real_recall;
    start->keep = ui_real_keep;
    start->found = put_back;
    ui_real_about(start);
    if (!ui_open(start)) return CF_FAILED;
    result = ui_run();
#ifndef CAL_NT31
    quick_end();
#endif
    return result;
}

static void any_page(struct ui_start *start)
{
    cf_zero(start, sizeof(*start));
    start->env = ui_real_env(1);
    start->kind = UD_KINDS;
    start->page = P_NONE;
    start->place = 0xff;
    start->action = UA_NONE;
}

int cf_window(unsigned action)
{
    struct ui_start start;

    any_page(&start);
    start.action = action;
    if (action == UA_REPORT) {
        start.kind = UD_GENERAL;
        start.page = P_LOG;
    }
    return run(&start);
}

int cf_window_select(unsigned kind)
{
    static const BYTE page[RDCH_ST_KIND_LAST + 1] = {
        P_NONE, P_PAD_TAP, P_SCREEN_CALIBRATE, P_PEN_LIVE, P_NONE, P_STICK_MAIN
    };
    static const BYTE device[RDCH_ST_KIND_LAST + 1] = {
        UD_KINDS, UD_PAD, UD_SCREEN, UD_PEN, UD_KINDS, UD_STICK
    };
    struct ui_start start;

    any_page(&start);
    start.kind = device[kind];
    start.page = page[kind];
    start.missing = type_note_text(kind);
    return run(&start);
}

static const char *digits(const char *p, DWORD *value)
{
    unsigned n;

    *value = 0;
    for (n = 0; *p >= '0' && *p <= '9' && n < 10; ++n) *value = *value * 10 + (DWORD)(*p++ - '0');
    return n ? p : NULL;
}

int cf_window_page(const char *text)
{
    struct ui_start start;
    DWORD place, page = P_NONE, user = user_mark();
    const char *p = digits(text, &place);

    if (p && *p == '.') p = digits(p + 1, &page);
    if (p && *p == '.') p = digits(p + 1, &user);
    any_page(&start);
    start.env = ui_real_env(user == user_mark());
    /* What this program did not write opens as without a switch. */
    if (!p || *p || (place >= PADSET_PLACES && place != ANY_PLACE)) return run(&start);
    if (page < P_COUNT) {
        start.kind = ui_page_kind((unsigned)page);
        start.page = (unsigned)page;
    } else if (page == P_NONE) {
        start.kind = UD_PAD;
    } else {
        return run(&start);
    }
    if (place < PADSET_PLACES) start.place = (unsigned)place;
    return run(&start);
}
