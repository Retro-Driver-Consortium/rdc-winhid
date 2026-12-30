/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "client.h"
#include "rdchset.h"
#include "winregdword.h"
#ifndef CAL_NT31
#include "rdchmon/quickwin.h"
#define QUICK_TIMER 2
#endif
#include "calcli/calmain.h"
#include "calcli/calui_logic.h"
#include "padpage.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include "facecolor.h"
#include "showrow.h"

/* The wording follows record 0007, section 12. */
#define ID_REPORT 100
#define ID_SNAPSHOT 101
#define ID_QUICK 102
#define ID_VIEW 103
#define ID_EXIT 104
#define ID_APPLY 105
#define ID_REFRESH 106
#define ID_SAVE_LOG 107
#define ID_CALIBRATE 108
#define ID_QUICK_KEY 109
#define ID_SHOW_STATUS 110
#define ID_PAD_SETTINGS 111
#define CAL_BUTTON_WIDTH 90

static const char main_class[] = "RdcHidControl";
static const char log_class[] = "RdcHidLog";
static HANDLE calibration_child;
static int calibrating;
static HWND devices, level, note, apply, driver_pick, log_window, log_edit, refresh, save_log;
static int list_view, widest_device_row, widest_text;
static HWND quick_key_label, quick_key;
/* NULL where the system has no tray. */
static HWND show_status;
/* The control that had the focus when the window was last left. */
static HWND last_focus;
/* Record 0013, section 14.4: the type a switch asked for. */
static HWND type_note;
static unsigned select_kind;
static int select_row = -1;
/* The button and the menu item are there only where a driver of ours serves
 * a touch pad or a TrackPoint. */
static HWND pad_button;
/* /touchscreen and /pen: calibration beside the selected device. */
static HWND cal_button;
static struct padpage_setup pad_setup;
static int open_pad_page;
/* The page opens at the pointing stick's settings, once. */
static int open_stick;
/* The storage place of the device the page is to show. */
static unsigned pad_place;

static HWND control(HWND parent, const char *kind, const char *text, DWORD style,
                    int x, int y, int width, int height, unsigned id)
{
    HWND w = CreateWindowExA(0, kind, text, WS_CHILD | WS_VISIBLE | style,
                             x, y, width, height, parent, (HMENU)id, app.instance, NULL);
    if (w) SendMessageA(w, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 0);
    return w;
}

struct row {
    char text[1024];
    unsigned used, count;
};

/* The list box scrolls sideways only where a line does not fit. */
static void measure_row(const char *text)
{
    HDC dc = GetDC(devices);
    HGDIOBJ font = GetStockObject(DEFAULT_GUI_FONT), old;
    SIZE size;
    if (!dc) return;
    old = font ? SelectObject(dc, font) : NULL;
    if (GetTextExtentPointA(dc, text, lstrlenA(text), &size) && size.cx + 8 > widest_text)
        widest_text = size.cx + 8;
    if (old) SelectObject(dc, old);
    ReleaseDC(devices, dc);
}

static void size_device_column(void)
{
    RECT rect;
    int width = widest_device_row;

    if (GetClientRect(devices, &rect) && rect.right > width) width = rect.right;
    SendMessageA(devices, LVM_SETCOLUMNWIDTH, 0, width);
}

static void list_row(struct row *row)
{
    LVITEMA item;
    int width;
    if (!row->used) return;
    row->text[row->used] = 0;
    if (list_view) {
        cf_zero(&item, sizeof(item));
        item.mask = LVIF_TEXT;
        item.iItem = row->count++;
        item.pszText = row->text;
        if (SendMessageA(devices, LVM_INSERTITEMA, 0, (LPARAM)&item) >= 0) {
            /* The string width omits the report view's label margins. */
            width = (int)SendMessageA(devices, LVM_GETSTRINGWIDTHA, 0, (LPARAM)row->text) + 16;
            if (width > widest_device_row) widest_device_row = width;
        }
    } else {
        SendMessageA(devices, LB_ADDSTRING, 0, (LPARAM)row->text);
        ++row->count;
        measure_row(row->text);
    }
    row->used = 0;
}

static int append_rows(void *ctx, const void *data, unsigned n)
{
    struct row *row = ctx;
    const char *s = data;
    unsigned i;
    for (i = 0; i < n; ++i) {
        if (s[i] == '\n') list_row(row);
        else if (s[i] != '\r' && row->used + 1 < sizeof(row->text))
            row->text[row->used++] = s[i];
    }
    return 1;
}

static const char *type_note_text(unsigned kind, int incomplete)
{
    if (incomplete) return "Some sources unavailable";
    return kind == RDCH_ST_KIND_PAD ? "No touch pad found." :
           kind == RDCH_ST_KIND_STICK ? "No TrackPoint found." :
           kind == RDCH_ST_KIND_SCREEN ? "No touch screen found." : "No pen found.";
}

/* /touchpad or /trackpoint with no settings page to open: the tray offers the
 * type by the drivers' status, which this program's own look can differ from,
 * and the main window alone would not say why it is there. NULL for the other
 * types, which have no page. */
static const char *no_page_text(unsigned kind, int listed, int incomplete)
{
    if (kind != RDCH_ST_KIND_PAD && kind != RDCH_ST_KIND_STICK) return NULL;
    if (!listed) return type_note_text(kind, incomplete);
    return kind == RDCH_ST_KIND_PAD ? "There are no settings to change for this touch pad." :
                                      "There are no settings to change for this TrackPoint.";
}

static void select_type(void)
{
    if (!select_kind) return;
    if (select_row >= 0) {
        show_row(devices, list_view, select_row);
    } else if (type_note) {
        SetWindowTextA(type_note, type_note_text(select_kind, cf_devices_incomplete));
    }
    /* One selection per window: the Devices page is read once. */
    select_kind = 0;
}

static void populate_devices(void)
{
    struct row row;
    struct cf_output out;
    widest_device_row = widest_text = 0;
    cf_zero(&row, sizeof(row));
    out.write = append_rows;
    out.context = &row;
    out.failed = 0;
    cf_view_devices(&out);
    list_row(&row);
    select_row = select_kind ? cf_devices_row[select_kind] : -1;
    if (list_view) size_device_column();
    else SendMessageA(devices, LB_SETHORIZONTALEXTENT, widest_text, 0);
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
        if (LOWORD(wp) == ID_REFRESH) refresh_log();
        if (LOWORD(wp) == ID_SAVE_LOG && file_dialog(w, path, "RDCHID-LOG.TXT"))
            show_result(w, cf_one_output(path, cf_read_log), path, 1);
        return 0;
    case WM_DESTROY:
        log_window = NULL;
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

static const char *selected_service(void)
{
    LRESULT row = SendMessageA(driver_pick, CB_GETCURSEL, 0, 0);
    LRESULT index;
    if (row == CB_ERR) return NULL;
    index = SendMessageA(driver_pick, CB_GETITEMDATA, row, 0);
    if (index == CB_ERR) return NULL;
    return cf_services[index];
}

static void update_level(void)
{
    DWORD current = 0;
    int found, enabled;
    const char *service;
    HKEY key;
    if (app.vxd) {
        found = cf_level(&current);
        enabled = (app.caps & RDCHCAP_SET_LEVEL) != 0;
    } else {
        found = 0;
        service = selected_service();
        enabled = service != NULL && !cf_legacy_log_scale(service);
        if (enabled && cf_service_key(service, "Parameters", &key) == ERROR_SUCCESS) {
            found = cf_dword(key, "DebugLevel", &current) == ERROR_SUCCESS;
            RegCloseKey(key);
        }
    }
    EnableWindow(level, app.vxd || enabled);
    EnableWindow(apply, enabled);
    SendMessageA(level, CB_SETCURSEL, found && current <= RDCH_LEVEL_MAX ? current : -1, 0);
}

static int apply_level(DWORD current)
{
    const char *service;
    HKEY key;
    char path[CF_PATH];
    LONG result;
    if (current > RDCH_LEVEL_MAX) return 0;
    if (app.vxd) return cf_set_level(current);
    service = selected_service();
    if (!service || cf_legacy_log_scale(service) || !cf_join(path, CF_SERVICES, service) ||
        !cf_join(path, path, "Parameters")) return 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    result = RegSetValueExA(key, "DebugLevel", 0, REG_DWORD, (const BYTE *)&current, sizeof(current));
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

typedef BOOL (WINAPI *notify_setting_fn)(HWND, UINT, WPARAM, LPARAM);

static DWORD read_quick_key(void)
{
    DWORD value = RDC_SET_QuickSaveKey_DEFAULT;
    HKEY key;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, CF_MACHINE_KEY, 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        value = ReadDword(key, RDC_SET_QuickSaveKey, RDC_SET_QuickSaveKey_DEFAULT);
        RegCloseKey(key);
    }
    return value <= RDC_SET_QuickSaveKey_MAX ? value : RDC_SET_QuickSaveKey_DEFAULT;
}

static int write_user_dword(const char *name, DWORD value)
{
    HKEY key;
    LONG result;
    notify_setting_fn notify;

    if (RegCreateKeyExA(HKEY_CURRENT_USER, CF_MACHINE_KEY, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return 0;
    result = RegSetValueExA(key, name, 0, REG_DWORD,
                           (const BYTE *)&value, sizeof(value));
    RegCloseKey(key);
    if (result != ERROR_SUCCESS) return 0;

    notify = (notify_setting_fn)GetProcAddress(GetModuleHandleA("USER32.DLL"),
                                               "SendNotifyMessageA");
    if (notify) notify(HWND_BROADCAST, WM_SETTINGCHANGE, 0, 0);
    return 1;
}

/* The status program beside this one. It may have ended because nothing was
 * left for it to do; a second start of a running one ends at once. */
static void start_status_program(void)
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

static int write_quick_key(DWORD value)
{
    if (value > RDC_SET_QuickSaveKey_MAX || !write_user_dword(RDC_SET_QuickSaveKey, value))
        return 0;
    if (value) start_status_program();
    return 1;
}

static DWORD read_show_status(void)
{
    DWORD value = RDC_SET_ShowStatus_DEFAULT;
    HKEY key;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, CF_MACHINE_KEY, 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        value = ReadDword(key, RDC_SET_ShowStatus, RDC_SET_ShowStatus_DEFAULT);
        RegCloseKey(key);
    }
    return value <= RDC_SET_ShowStatus_MAX ? value : RDC_SET_ShowStatus_DEFAULT;
}

static void change_show_status(void)
{
    DWORD value = SendMessageA(show_status, BM_GETCHECK, 0, 0) == BST_CHECKED;

    if (!write_user_dword(RDC_SET_ShowStatus, value))
        SendMessageA(show_status, BM_SETCHECK, read_show_status(), 0);
    else if (value) start_status_program();
}

/* Record 0013, section 4: only where there is a tray to show an icon in. */
static void show_status_control(HWND w)
{
    show_status = NULL;
    if (app.os.dwMajorVersion < 4) return;
    show_status = control(w, "BUTTON", "&Show the status icon when Windows starts",
                          WS_TABSTOP | BS_AUTOCHECKBOX, 8, 326, 600, 20, ID_SHOW_STATUS);
    SendMessageA(show_status, BM_SETCHECK, read_show_status(), 0);
}

static void quick_key_controls(HWND w)
{
    static const char *const choices[] = {
        "Off", "Ctrl+Alt+F12", "Ctrl+Shift+F12", "Ctrl+Alt+F10", "Ctrl+Alt+F9"
    };
    unsigned i;

    quick_key_label = control(w, "STATIC", "Quick-save key:", 0, 8, 298, 112, 20, 0);
    quick_key = control(w, "COMBOBOX", "", WS_TABSTOP | CBS_DROPDOWNLIST,
                        130, 296, 145, 130, ID_QUICK_KEY);
    for (i = 0; i < sizeof(choices) / sizeof(choices[0]); ++i)
        SendMessageA(quick_key, CB_ADDSTRING, 0, (LPARAM)choices[i]);
    SendMessageA(quick_key, CB_SETCURSEL, read_quick_key(), 0);
}

static int calibrate_beside(unsigned kind, int row)
{
    return row >= 0 && (cf_devices_capture & (1U << kind)) &&
           (kind == RDCH_ST_KIND_SCREEN || kind == RDCH_ST_KIND_PEN);
}

static void main_controls(HWND w)
{
    LVCOLUMNA col;
    HKEY key;
    unsigned i;
    LRESULT added;
    control(w, "STATIC", "Devices", 0, 8, 8, 100, 20, 0);
    type_note = control(w, "STATIC", "", 0, 110, 8, 498, 20, 0);
    if (list_view) {
        devices = control(w, WC_LISTVIEWA, "", WS_BORDER | LVS_REPORT | LVS_NOCOLUMNHEADER |
                          LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP,
                          8, 28, 600, 260, 0);
        if (devices) {
            cf_zero(&col, sizeof(col));
            col.mask = LVCF_WIDTH;
            col.cx = 600;
            SendMessageA(devices, LVM_INSERTCOLUMNA, 0, (LPARAM)&col);
        } else list_view = 0;
    }
    if (!list_view) {
        devices = control(w, "LISTBOX", "", WS_BORDER | WS_VSCROLL | WS_HSCROLL |
                          LBS_NOINTEGRALHEIGHT | WS_TABSTOP, 8, 28, 600, 260, 0);
    }
    pad_button = NULL;
    if (pad_setup.count)
        pad_button = control(w, "BUTTON", "&Touch pad settings...", WS_TABSTOP,
                             448, 3, 160, 23, ID_PAD_SETTINGS);
    if (!app.vxd) {
        driver_pick = control(w, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL |
                              WS_TABSTOP, 8, 298, 115, 150, ID_APPLY + 10);
        for (i = 0; cf_services[i]; ++i) {
            if (cf_service_key(cf_services[i], "Parameters", &key) != ERROR_SUCCESS) continue;
            RegCloseKey(key);
            added = SendMessageA(driver_pick, CB_ADDSTRING, 0, (LPARAM)cf_services[i]);
            if (added >= 0) SendMessageA(driver_pick, CB_SETITEMDATA, added, i);
        }
        SendMessageA(driver_pick, CB_SETCURSEL, 0, 0);
    }
    level = control(w, "COMBOBOX", "", WS_TABSTOP | CBS_DROPDOWNLIST, 130, 298, 145, 130, 0);
    SendMessageA(level, CB_ADDSTRING, 0, (LPARAM)"0 - Off");
    SendMessageA(level, CB_ADDSTRING, 0, (LPARAM)"1 - Normal");
    SendMessageA(level, CB_ADDSTRING, 0, (LPARAM)"2 - Diagnostic");
    apply = control(w, "BUTTON", "Set log level", WS_TABSTOP, 285, 297, 115, 24, ID_APPLY);
    note = control(w, "STATIC", "Level 2 fills the log quickly; use it only to report a problem.",
                   0, 8, 330, 600, 20, 0);
    quick_key_controls(w);
    show_status_control(w);
    populate_devices();
    /* Offered as the File menu entry is, and only with a row selected. */
    cal_button = NULL;
    if (calibrate_beside(select_kind, select_row))
        cal_button = control(w, "BUTTON", "&Calibrate", WS_TABSTOP,
                             pad_button ? 352 : 518, 3, CAL_BUTTON_WIDTH, 23, ID_CALIBRATE);
    update_level();
}

static void settings_enable(void *ctx, int enabled)
{
    if (!enabled) calibrating = 1;
    EnableWindow((HWND)ctx, enabled ? TRUE : FALSE);
    if (enabled) {
        calibrating = 0;
        /* The full-screen window went while this one was disabled, so
         * Windows had no window of ours to give the keyboard back to. */
        SetForegroundWindow((HWND)ctx);
    }
}

static int start_calibration(void *ctx)
{
    int result;

    (void)ctx;
    result = cal_command_line("/CALIBRATE", &calibration_child);
    return calibration_child ? CAL_MODAL_PENDING : result;
}

static void finish_calibration(HWND w)
{
    CloseHandle(calibration_child);
    calibration_child = NULL;
    settings_enable(w, 1);
}

#ifndef CAL_NT31
static struct mon_quick window_quick;
static struct quick_child window_child;
static HANDLE window_worker;
static int window_closing;

static DWORD WINAPI window_quick_worker(void *ctx)
{
    (void)ctx;
    mon_quick_child_run(&window_quick, &window_child);
    return 0;
}

static void window_quick_tick(HWND w)
{
    if (window_worker) {
        int result;
        if (WaitForSingleObject(window_worker, 0) != WAIT_OBJECT_0) return;
        CloseHandle(window_worker);
        window_worker = NULL;
        CloseHandle(window_child.stop);
        window_child.stop = NULL;
        if (window_closing) {
            DestroyWindow(w);
            return;
        }
        result = window_quick.result == QUICK_SAVED ? CF_DONE :
                 window_quick.result == QUICK_INCOMPLETE ? CF_INCOMPLETE : CF_FAILED;
        mon_quick_child_reap(&window_quick, &window_child, 0);
        show_result(w, result, window_quick.path, 0);
    } else mon_quick_child_reap(&window_quick, &window_child, 0);
    if (!window_child.process) KillTimer(w, QUICK_TIMER);
}

static void window_quick_start(HWND w)
{
    DWORD id, size;

    if (!mon_quick_begin(&window_quick)) {
        MessageBoxA(w, "A quick save is running.", CF_TITLE, MB_OK | MB_ICONINFORMATION);
        return;
    }
    size = GetModuleFileNameA(NULL, window_child.path, sizeof window_child.path);
    if (size && size < sizeof window_child.path && SetTimer(w, QUICK_TIMER, 100, NULL)) {
        window_child.stop = CreateEventA(NULL, TRUE, FALSE, NULL);
        if (window_child.stop) {
            window_worker = CreateThread(NULL, 0, window_quick_worker, NULL, 0, &id);
            if (!window_worker) {
                CloseHandle(window_child.stop);
                window_child.stop = NULL;
            }
        }
        if (window_worker) return;
        KillTimer(w, QUICK_TIMER);
    }
    mon_quick_finish(&window_quick, 0);
    show_result(w, CF_FAILED, window_quick.path, 0);
}
#endif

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

/* Tab and the Alt letters act only while a control has the focus. */
static void keep_focus(HWND w)
{
    HWND focus = GetFocus();

    if (focus && IsChild(w, focus)) last_focus = focus;
}

static void give_focus(void)
{
    if (last_focus) SetFocus(last_focus);
    /* A control disabled since then takes no focus. */
    if (!last_focus || GetFocus() != last_focus) SetFocus(devices);
}

#ifndef CAL_NT31
/* With a theme, XP and Server 2003 leave the row between the menu bar and the
 * client area unpainted in a window of a program stamped for Windows 3.10, so
 * whatever was on the screen there stays. */
static void paint_menu_row(HWND w)
{
    typedef BOOL (WINAPI *themed_fn)(void);
    HMODULE theme;
    themed_fn themed;
    RECT window, row;
    POINT client = {0, 0};
    HDC dc;
    int on;

    if (app.os.dwMajorVersion != 5 || !app.os.dwMinorVersion || IsIconic(w)) return;
    theme = LoadLibraryA("UXTHEME.DLL");
    if (!theme) return;
    themed = (themed_fn)GetProcAddress(theme, "IsThemeActive");
    on = themed && themed();
    FreeLibrary(theme);
    if (!on || !GetWindowRect(w, &window) || !GetClientRect(w, &row) ||
        !ClientToScreen(w, &client)) return;
    row.left = client.x - window.left;
    row.right += row.left;
    row.bottom = client.y - window.top;
    row.top = row.bottom - 1;
    dc = GetWindowDC(w);
    if (!dc) return;
    FillRect(dc, &row, (HBRUSH)(COLOR_BTNFACE + 1));
    ReleaseDC(w, dc);
}
#endif

static LRESULT CALLBACK main_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    int width, height, result, level_y, extra;
    char path[CF_PATH], why[120];
    LRESULT answer;
    if (face_color(m, wp, lp, &answer)) return answer;
    switch (m) {
    case WM_CREATE:
        main_controls(w);
        return 0;
#ifndef CAL_NT31
    case WM_NCPAINT:
    case WM_NCACTIVATE:
        answer = DefWindowProcA(w, m, wp, lp);
        /* -1 with WM_NCACTIVATE: the frame is not to be painted. */
        if (m != WM_NCACTIVATE || lp != -1) paint_menu_row(w);
        return answer;
#endif
    case WM_SIZE:
        width = LOWORD(lp);
        height = HIWORD(lp);
        if (width >= 420 && height >= 120) {
            extra = show_status ? 26 : 0;
            if (height < 150 + extra) height = 150 + extra;
            level_y = height - 96 - extra;
            MoveWindow(quick_key_label, 8, height - 64 - extra, 112, 20, TRUE);
            MoveWindow(quick_key, 130, height - 66 - extra, 145, 130, TRUE);
            if (show_status) MoveWindow(show_status, 8, height - 63, width - 16, 20, TRUE);
            MoveWindow(devices, 8, 28, width - 16, level_y - 36, TRUE);
            extra = 0;
            if (pad_button) {
                MoveWindow(pad_button, width - 168, 3, 160, 23, TRUE);
                extra = 168;
            }
            if (cal_button) {
                MoveWindow(cal_button, width - extra - CAL_BUTTON_WIDTH - 8, 3,
                           CAL_BUTTON_WIDTH, 23, TRUE);
                extra += CAL_BUTTON_WIDTH + 8;
            }
            if (extra) MoveWindow(type_note, 110, 8, width - extra - 118, 18, TRUE);
            if (list_view) size_device_column();
            if (driver_pick) MoveWindow(driver_pick, 8, level_y, 115, 150, TRUE);
            MoveWindow(level, driver_pick ? 130 : 8, level_y, 145, 130, TRUE);
            MoveWindow(apply, driver_pick ? 285 : 162, level_y - 1, 115, 24, TRUE);
            MoveWindow(note, 8, height - 35, width - 16, 30, TRUE);
        }
        return 0;
#ifndef CAL_NT31
    case WM_TIMER:
        if (wp == QUICK_TIMER) {
            window_quick_tick(w);
            return 0;
        }
        break;
#endif
    case WM_INITMENUPOPUP:
        /* Looked at each time: a device may come or go. Not for the system
         * menu. */
        if (!HIWORD(lp)) {
            EnableMenuItem((HMENU)wp, ID_SNAPSHOT, MF_BYCOMMAND |
                           (cf_snapshot_present() ? MF_ENABLED : MF_GRAYED));
            /* Only the VxD of 95, 98 and Me keeps a log that can be read. */
            EnableMenuItem((HMENU)wp, ID_VIEW, MF_BYCOMMAND |
                           (app.vxd ? MF_ENABLED : MF_GRAYED));
        }
        break;
    case WM_SETFOCUS:
        give_focus();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) keep_focus(w);
        /* The icon's menu may have changed the choice meanwhile. */
        if (show_status && LOWORD(wp) != WA_INACTIVE)
            SendMessageA(show_status, BM_SETCHECK, read_show_status(), 0);
        break;
    case WM_CLOSE:
        if (calibrating) return 0;
#ifndef CAL_NT31
        if (window_worker) {
            window_closing = 1;
            SetEvent(window_child.stop);
            return 0;
        }
#endif
        break;
    case WM_COMMAND:
#ifndef CAL_NT31
        if (window_closing) return 0;
#endif
        /* A command already queued before EnableWindow can still arrive. */
        if (calibrating) return 0;
        switch (LOWORD(wp)) {
        case ID_CALIBRATE:
            cal_run_modal(w, settings_enable, start_calibration);
            return 0;
        case ID_PAD_SETTINGS:
            /* A pad may have been plugged in or taken out since. */
            if (!padpage_window) {
                padpage_find(&pad_setup);
                for (pad_setup.first = pad_setup.count; pad_setup.first; --pad_setup.first)
                    if (pad_setup.device[pad_setup.first - 1].place == pad_place) break;
                if (pad_setup.first) --pad_setup.first;
                if (open_stick) {
                    /* /trackpoint: by what this look found. Without the
                       stick, the main window stays as it is. */
                    open_stick = 0;
                    if (padpage_stick(&pad_setup) < 0) return 0;
                    pad_setup.first = (unsigned)padpage_stick(&pad_setup);
                    pad_setup.stick = 1;
                }
            }
            padpage_open(app.instance, w, &pad_setup);
            return 0;
        case ID_REPORT:
            if (file_dialog(w, path, "rdchcf32-report.txt"))
                show_result(w, cf_save_report(path, "Save Report", CREATE_ALWAYS), path, 1);
            return 0;
        case ID_SNAPSHOT:
            if (folder_dialog(w, path)) {
                result = cf_snapshots(path, why, sizeof(why));
                if (why[0]) MessageBoxA(w, why, CF_TITLE, MB_OK | MB_ICONINFORMATION);
                if (result != CF_REFUSED || !why[0]) show_result(w, result, path, 0);
            }
            return 0;
        case ID_QUICK:
#ifndef CAL_NT31
            if (app.vxd) {
                window_quick_start(w);
                return 0;
            }
#endif
            result = cf_quicksave(path);
            show_result(w, result, path, 0);
            return 0;
        case ID_VIEW:
            if (!log_window) {
                log_window = CreateWindowExA(0, log_class,
                                             "RDC WinHID Driver log " RDCH_PRODUCT_VERSION,
                                             WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                             CW_USEDEFAULT, CW_USEDEFAULT, 620, 390,
                                             w, NULL, app.instance, NULL);
                if (log_window) fit_window(log_window);
            } else SetForegroundWindow(log_window);
            return 0;
        case ID_APPLY:
            if (!apply_level((DWORD)SendMessageA(level, CB_GETCURSEL, 0, 0)))
                MessageBoxA(w, "The log level could not be set.", CF_TITLE, MB_OK | MB_ICONEXCLAMATION);
            else if (!app.vxd)
                MessageBoxA(w, "The log level takes effect the next time the driver starts.",
                            CF_TITLE, MB_OK | MB_ICONINFORMATION);
            update_level();
            return 0;
        case ID_QUICK_KEY:
            if (HIWORD(wp) == CBN_SELCHANGE &&
                !write_quick_key((DWORD)SendMessageA(quick_key, CB_GETCURSEL, 0, 0)))
                SendMessageA(quick_key, CB_SETCURSEL, read_quick_key(), 0);
            return 0;
        case ID_SHOW_STATUS:
            if (HIWORD(wp) == BN_CLICKED && show_status) change_show_status();
            return 0;
        case ID_APPLY + 10:
            if (HIWORD(wp) == CBN_SELCHANGE) update_level();
            return 0;
        case ID_EXIT:
            SendMessageA(w, WM_CLOSE, 0, 0);
            return 0;
        }
        break;
    case WM_DESTROY:
#ifndef CAL_NT31
        window_closing = 0;
        mon_quick_child_reap(&window_quick, &window_child, 1);
#endif
        PostQuitMessage(CF_DONE);
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

typedef void (WINAPI *common_controls_fn)(void);

int cf_window_select(unsigned kind)
{
    select_kind = kind;
    return cf_window(0);
}

int cf_window_pad(unsigned place)
{
    open_pad_page = 1;
    pad_place = place;
    return cf_window(0);
}

int cf_window(int diagnostics)
{
    WNDCLASSA cls;
    ACCEL key;
    MSG msg;
    HACCEL accel = NULL;
    HWND w = NULL;
    HMENU bar, file;
    HMODULE common = LoadLibraryA("COMCTL32.DLL");
    common_controls_fn init = common ?
        (common_controls_fn)GetProcAddress(common, "InitCommonControls") : NULL;
    int result = CF_FAILED, received;
    DWORD wait;
    unsigned asked;
    const char *answer;
    if (init) {
        init();
        list_view = 1;
    }
    cf_zero(&cls, sizeof(cls));
    cls.hInstance = app.instance;
    cls.hCursor = LoadCursorA(NULL, IDC_ARROW);
    cls.hIcon = LoadIconA(app.instance, MAKEINTRESOURCEA(1));
    if (!cls.hIcon)
        cls.hIcon = LoadIconA(NULL, IDI_APPLICATION);
    cls.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    cls.lpszClassName = log_class;
    cls.lpfnWndProc = log_proc;
    if (!RegisterClassA(&cls)) goto done;
    cls.lpszClassName = main_class;
    cls.lpfnWndProc = main_proc;
    if (!RegisterClassA(&cls)) goto done;
    bar = CreateMenu();
    file = CreatePopupMenu();
    if (!bar || !file || !AppendMenuA(bar, MF_POPUP, (UINT_PTR)file, "&File")) {
        if (file) DestroyMenu(file);
        if (bar) DestroyMenu(bar);
        goto done;
    }
    AppendMenuA(file, MF_STRING, ID_REPORT, "Save Report...\tCtrl+S");
    AppendMenuA(file, MF_STRING, ID_SNAPSHOT, "Save Snapshot...");
    AppendMenuA(file, MF_STRING, ID_QUICK, "Quick save (report + snapshot)");
    AppendMenuA(file, MF_STRING, ID_VIEW, "View log...");
    padpage_find(&pad_setup);
    /* /touchpad goes to the page itself where one of our drivers serves a
       pad; otherwise it selects the Devices row as before. */
    if (select_kind == RDCH_ST_KIND_PAD && padpage_touchpad(&pad_setup) >= 0) {
        pad_place = pad_setup.device[padpage_touchpad(&pad_setup)].place;
        open_pad_page = 1;
    }
    /* /trackpoint likewise, at the pointing stick's settings. */
    if (select_kind == RDCH_ST_KIND_STICK && padpage_stick(&pad_setup) >= 0) {
        pad_place = pad_setup.device[padpage_stick(&pad_setup)].place;
        open_pad_page = 1;
        open_stick = 1;
    }
    if (pad_setup.count)
        AppendMenuA(file, MF_STRING, ID_PAD_SETTINGS, "Touch pad settings...");
    if (cal_has_offer()) AppendMenuA(file, MF_STRING, ID_CALIBRATE, "Calibrate");
    AppendMenuA(file, MF_SEPARATOR, 0, NULL);
    AppendMenuA(file, MF_STRING, ID_EXIT, "Exit");
    w = CreateWindowExA(0, main_class, CF_TITLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                        CW_USEDEFAULT, CW_USEDEFAULT, 640, 430, NULL, bar, app.instance, NULL);
    if (!w) {
        DestroyMenu(bar);
        goto done;
    }
    fit_window(w);
    asked = select_kind;
    select_type();
    answer = open_pad_page ? NULL :
             no_page_text(asked, select_row >= 0, cf_devices_incomplete);
    if (answer) MessageBoxA(w, answer, CF_TITLE, MB_OK | MB_ICONINFORMATION);
    if (diagnostics) PostMessageA(w, WM_COMMAND, ID_REPORT, 0);
    if (open_pad_page) PostMessageA(w, WM_COMMAND, ID_PAD_SETTINGS, 0);
    open_pad_page = 0;
    key.fVirt = FVIRTKEY | FCONTROL;
    key.key = 'S';
    key.cmd = ID_REPORT;
    accel = CreateAcceleratorTableA(&key, 1);
    for (;;) {
        if (calibration_child) {
            if (!PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
                wait = MsgWaitForMultipleObjects(1, &calibration_child, FALSE, INFINITE, QS_ALLINPUT);
                if (wait != WAIT_OBJECT_0 + 1) finish_calibration(w);
                continue;
            }
            received = msg.message != WM_QUIT;
        } else {
            received = GetMessageA(&msg, NULL, 0, 0);
        }
        if (received <= 0) break;
        if (accel && (msg.hwnd == w || IsChild(w, msg.hwnd)) &&
            TranslateAcceleratorA(w, accel, &msg)) continue;
        if ((msg.hwnd == w || IsChild(w, msg.hwnd)) && IsDialogMessageA(w, &msg)) continue;
        if (log_window && (msg.hwnd == log_window || IsChild(log_window, msg.hwnd)) &&
            IsDialogMessageA(log_window, &msg)) continue;
        if (padpage_window && (msg.hwnd == padpage_window || IsChild(padpage_window, msg.hwnd)) &&
            IsDialogMessageA(padpage_window, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    if (!received) result = (int)msg.wParam;
done:
    if (calibration_child) finish_calibration(w);
    if (accel) DestroyAcceleratorTable(accel);
    if (common) FreeLibrary(common);
    return result;
}
