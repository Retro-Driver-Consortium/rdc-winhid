/* SPDX-License-Identifier: GPL-2.0-or-later */

static HWND test_level_list = (HWND)1, test_apply = (HWND)2, test_driver_pick = (HWND)3;
static int test_driver_index, level_enabled, apply_enabled;
static unsigned write_opens, level_writes;
static LRESULT level_selection;
static int capture_device_rows;
static HWND test_devices = (HWND)4;
static int test_column_width, test_list_width, test_list_height, test_list_moves;
static HWND test_key_combo = (HWND)5;
static LRESULT test_combo_selection;
static HKEY test_key_registry = (HKEY)25;
static DWORD test_key_value, test_key_type;
static int test_key_exists, test_key_writes, test_key_choices;
static LRESULT test_key_initial;
static HWND test_show_box = (HWND)7;
static HWND test_focus_set;
static int test_show_exists, test_show_writes, test_show_starts;
static DWORD test_show_value;
static LRESULT test_show_check;
static char test_show_title[64], test_show_program[CF_PATH];

/* A screen of 640 by 480; the log window is put low, as by a second opening. */
static HWND const test_log_window = (HWND)0x106;
static int test_work_area;
static RECT test_log_at;

static BOOL WINAPI mock_work_area(UINT action, UINT param, PVOID value, UINT flags)
{
    (void)param; (void)flags;
    if (action != SPI_GETWORKAREA || !test_work_area) return FALSE;
    SetRect((RECT *)value, 0, 0, 640, 452);
    return TRUE;
}

static int WINAPI mock_screen_metrics(int what)
{
    return what == SM_CXSCREEN ? 640 : what == SM_CYSCREEN ? 480 : GetSystemMetrics(what);
}

static BOOL WINAPI mock_window_rect(HWND w, LPRECT rect)
{
    if (w != test_log_window) return FALSE;
    *rect = test_log_at;
    return TRUE;
}

static HWND WINAPI mock_window_control(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style,
                                       int x, int y, int width, int height, HWND parent,
                                       HMENU menu, HINSTANCE instance, LPVOID param)
{
    if (title && !strncmp(title, "RDC WinHID Driver log ", 22)) {
        SetRect(&test_log_at, 88, 132, 708, 522);
        return test_log_window;
    }
    if (!strcmp(cls, "COMBOBOX") && (UINT_PTR)menu == 109)
        return test_key_combo;
    if (!strcmp(cls, "STATIC") && title && !strcmp(title, "Quick-save key:"))
        return (HWND)6;
    if (!strcmp(cls, "BUTTON") && (UINT_PTR)menu == 110) {
        strcpy(test_show_title, title);
        return (style & (BS_AUTOCHECKBOX | WS_TABSTOP)) == (BS_AUTOCHECKBOX | WS_TABSTOP) ?
               test_show_box : NULL;
    }
    return CreateWindowExA(ex, cls, title, style, x, y, width, height,
                           parent, menu, instance, param);
}

/* The three controls of the Devices heading, by their stand-in handles. */
static RECT test_top[3];

static BOOL WINAPI mock_move_window(HWND w, int x, int y, int width, int height, BOOL repaint)
{
    (void)repaint;
    if (w == test_log_window) SetRect(&test_log_at, x, y, x + width, y + height);
    if ((UINT_PTR)w >= 0xca0 && (UINT_PTR)w <= 0xca2) {
        RECT *at = &test_top[(UINT_PTR)w - 0xca0];
        SetRect(at, x, y, x + width, y + height);
    }
    if (w == test_devices) {
        test_list_width = width;
        test_list_height = height;
        ++test_list_moves;
    }
    return TRUE;
}

static BOOL WINAPI mock_client_rect(HWND w, LPRECT rect)
{
    if (w != test_devices) return FALSE;
    rect->left = rect->top = rect->bottom = 0;
    rect->right = test_list_width;
    return TRUE;
}


/* The settings window of the calibration test, and whether it was given the
 * foreground while it was enabled. */
static HWND test_cal_window = (HWND)0x5ca1;
static BOOL test_cal_enabled;
static unsigned test_cal_fronted;

static BOOL WINAPI mock_foreground(HWND w)
{
    if (w == test_cal_window && test_cal_enabled) ++test_cal_fronted;
    return TRUE;
}

static BOOL WINAPI mock_enable(HWND w, BOOL enabled)
{
    if (w == test_cal_window) test_cal_enabled = enabled;
    if (w == test_level_list) level_enabled = enabled;
    if (w == test_apply) apply_enabled = enabled;
    return TRUE;
}

static UINT test_select_message;
static WPARAM test_select_index;
/* The rows the window puts into its Devices list. */
static char test_rows[16][32];
static unsigned test_row_count;
static unsigned test_select_state;

static LRESULT WINAPI mock_send(HWND w, UINT message, WPARAM a, LPARAM b)
{
    if (w == test_devices && (message == LB_SETCURSEL || message == LVM_SETITEMSTATE)) {
        test_select_message = message;
        test_select_index = a;
    }
    if (w == test_devices && test_row_count < 16 &&
        (message == LB_ADDSTRING || message == LVM_INSERTITEMA)) {
        /* A list view takes the row at the place it names. */
        unsigned place = message == LB_ADDSTRING ? test_row_count :
                         (unsigned)((LVITEMA *)b)->iItem;
        unsigned i;
        if (place > test_row_count)
            place = test_row_count;
        for (i = test_row_count++; i > place; --i)
            lstrcpyA(test_rows[i], test_rows[i - 1]);
        lstrcpynA(test_rows[place],
                  message == LB_ADDSTRING ? (const char *)b : ((LVITEMA *)b)->pszText, 32);
    }
    if (w == test_devices && message == LVM_SETITEMSTATE)
        test_select_state = ((LVITEMA *)b)->state & ((LVITEMA *)b)->stateMask;
    if (capture_device_rows && (message == LB_ADDSTRING || message == LVM_INSERTITEMA)) {
        const char *row = message == LB_ADDSTRING ? (const char *)b : ((LVITEMA *)b)->pszText;
        collect(NULL, row, strlen(row));
        collect(NULL, "\r\n", 2);
    }
    if (w == test_devices) {
        if (message == LVM_GETSTRINGWIDTHA) return 8 * strlen((const char *)b);
        if (message == LVM_SETCOLUMNWIDTH) test_column_width = (int)b;
    }
    if (w == test_driver_pick) {
        if (message == CB_GETCURSEL) return 0;
        if (message == CB_GETITEMDATA) return test_driver_index;
    }
    if (w == test_level_list && message == CB_SETCURSEL) level_selection = (LRESULT)a;
    if (w == test_show_box) {
        if (message == BM_SETCHECK) test_show_check = (LRESULT)a;
        if (message == BM_GETCHECK) return test_show_check;
    }
    if (w == test_key_combo) {
        if (message == CB_ADDSTRING) ++test_key_choices;
        if (message == CB_SETCURSEL) test_key_initial = a;
        if (message == CB_GETCURSEL) return test_combo_selection;
    }
    return 0;
}

static LONG WINAPI mock_write_open(HKEY parent, LPCSTR name, DWORD options,
                                  REGSAM access, PHKEY key)
{
    (void)parent;
    (void)name;
    (void)options;
    if (parent == HKEY_CURRENT_USER && !strcmp(name, "Software\\RDC\\WinHid") &&
        access == KEY_QUERY_VALUE && test_key_exists) {
        *key = test_key_registry;
        return ERROR_SUCCESS;
    }
    if (access != KEY_SET_VALUE) return ERROR_ACCESS_DENIED;
    ++write_opens;
    *key = (HKEY)CLASS_KEY;
    return ERROR_SUCCESS;
}

static LONG WINAPI mock_key_create(HKEY parent, LPCSTR name, DWORD reserved, LPSTR class_name,
                                   DWORD options, REGSAM access, LPSECURITY_ATTRIBUTES security,
                                   PHKEY key, LPDWORD disposition)
{
    (void)reserved;
    (void)class_name;
    (void)security;
    (void)disposition;
    if (parent != HKEY_CURRENT_USER || strcmp(name, "Software\\RDC\\WinHid") ||
        options != REG_OPTION_NON_VOLATILE || access != KEY_SET_VALUE)
        return ERROR_ACCESS_DENIED;
    test_key_exists = 1;
    *key = test_key_registry;
    return ERROR_SUCCESS;
}

static LONG WINAPI mock_key_query(HKEY key, LPCSTR name, LPDWORD reserved,
                                   LPDWORD type, LPBYTE data, LPDWORD size)
{
    (void)reserved;
    if (key == test_key_registry && !strcmp(name, "ShowStatus")) {
        if (!test_show_exists) return ERROR_FILE_NOT_FOUND;
        *type = REG_DWORD;
        memcpy(data, &test_show_value, sizeof(test_show_value));
        return ERROR_SUCCESS;
    }
    if (key != test_key_registry || strcmp(name, "QuickSaveKey") || *size != sizeof(DWORD))
        return ERROR_INVALID_DATA;
    *type = test_key_type;
    memcpy(data, &test_key_value, sizeof(test_key_value));
    return ERROR_SUCCESS;
}

static FARPROC WINAPI mock_window_proc_address(HMODULE module, LPCSTR name)
{
    (void)module;
    (void)name;
    return NULL;
}

static LONG WINAPI mock_set_value(HKEY key, LPCSTR name, DWORD reserved,
                                 DWORD type, const BYTE *data, DWORD size)
{
    (void)key;
    (void)reserved;
    if (key == test_key_registry && !strcmp(name, "QuickSaveKey") &&
        type == REG_DWORD && size == sizeof(DWORD)) {
        memcpy(&test_key_value, data, sizeof(test_key_value));
        test_key_type = type;
        ++test_key_writes;
        return ERROR_SUCCESS;
    }
    if (key == test_key_registry && !strcmp(name, "ShowStatus") &&
        type == REG_DWORD && size == sizeof(DWORD)) {
        memcpy(&test_show_value, data, sizeof(test_show_value));
        test_show_exists = 1;
        ++test_show_writes;
        return ERROR_SUCCESS;
    }
    if (strcmp(name, "DebugLevel") || type != REG_DWORD || size != sizeof(DWORD))
        return ERROR_INVALID_DATA;
    ++level_writes;
    return ERROR_SUCCESS;
}

static char quick_message[CF_PATH + 100];

static HWND WINAPI mock_set_focus(HWND w)
{
    test_focus_set = w;
    return NULL;
}

static BOOL WINAPI mock_start_process(LPCSTR program, LPSTR command, LPSECURITY_ATTRIBUTES a,
                                      LPSECURITY_ATTRIBUTES b, BOOL inherit, DWORD flags,
                                      LPVOID environment, LPCSTR directory, LPSTARTUPINFOA start,
                                      LPPROCESS_INFORMATION process)
{
    (void)command; (void)a; (void)b; (void)inherit; (void)flags; (void)environment;
    (void)directory; (void)start; (void)process;
    strcpy(test_show_program, program);
    ++test_show_starts;
    return FALSE;
}

static int WINAPI quick_message_box(HWND owner, LPCSTR text, LPCSTR title, UINT style)
{
    (void)owner;
    (void)title;
    (void)style;
    strcpy(quick_message, text);
    return IDOK;
}

#ifndef RDCH_WINDOW_EARLY
static BOOL WINAPI mock_save_log_dialog(LPOPENFILENAMEA ofn)
{
    strcpy(ofn->lpstrFile, "A:\\RDC\\log.txt");
    return TRUE;
}

#define GetSaveFileNameA mock_save_log_dialog
#endif
static int test_snapshot_present_answer;
static UINT test_snapshot_menu_state;
static unsigned test_snapshot_menu_calls;
static UINT test_log_menu_state;
static unsigned test_log_menu_calls;

static int mock_snapshot_present(void) { return test_snapshot_present_answer; }

static BOOL WINAPI mock_enable_menu(HMENU menu, UINT item, UINT flags)
{
    (void)menu;
    if (item == 101) {
        test_snapshot_menu_state = flags;
        ++test_snapshot_menu_calls;
    }
    if (item == 103) {
        test_log_menu_state = flags;
        ++test_log_menu_calls;
    }
    return TRUE;
}

#define cf_snapshot_present mock_snapshot_present
#define SystemParametersInfoA mock_work_area
#define GetSystemMetrics mock_screen_metrics
#define GetWindowRect mock_window_rect
#define EnableMenuItem mock_enable_menu
#define CreateWindowExA mock_window_control
#define MessageBoxA quick_message_box
#define EnableWindow mock_enable
#define SendMessageA mock_send
#define MoveWindow mock_move_window
#define GetClientRect mock_client_rect
#define RegOpenKeyExA mock_write_open
#define RegCreateKeyExA mock_key_create
#define RegQueryValueExA mock_key_query
#define GetProcAddress mock_window_proc_address
#define RegSetValueExA mock_set_value
#define RegCloseKey mock_close
#define CreateProcessA mock_start_process
#define SetFocus mock_set_focus
#define SetForegroundWindow mock_foreground
#ifdef RDCH_WINDOW_EARLY
#define CAL_NT31
#endif
#ifndef RDCH_WINDOW_EARLY
static unsigned quick_destroyed;

static BOOL WINAPI mock_quick_destroy(HWND w)
{
    (void)w;
    ++quick_destroyed;
    return TRUE;
}
#define DestroyWindow mock_quick_destroy
#endif
/* The type switch tests give the window a Devices list of their own. */
static int test_view_given;
static int mock_view_devices(struct cf_output *o)
{
    static const char list[] = "Mouse\r\n a\r\nPoint\r\n b\r\nPad one\r\n c\r\nPad two\r\n d\r\n";
    int i;

    if (!test_view_given)
        return cf_view_devices(o);
    for (i = 0; i <= RDCH_ST_KIND_LAST; ++i)
        cf_devices_row[i] = -1;
    cf_devices_row[RDCH_ST_KIND_STICK] = 2;
    cf_devices_row[RDCH_ST_KIND_PAD] = 4;
    cf_text(o, list);
    return 1;
}
#define cf_view_devices mock_view_devices
/* The command tests see which page a switch opens, not a real window. */
#define cf_window_select real_cf_window_select
#ifdef RDCH_WINDOW_CLOSE_MUTANT
#include "window-close-mutant.c"
#elif defined(RDCH_WINDOW_PERTYPE_MUTANT)
#include "window-pertype-mutant.c"
#else
#include "../window.c"
#endif
#undef DestroyWindow
#undef cf_window_select
#undef cf_view_devices
static unsigned test_window_kind, test_window_opened;

int cf_window_select(unsigned kind)
{
    test_window_kind = kind;
    ++test_window_opened;
    return CF_DONE;
}

#ifndef RDCH_WINDOW_EARLY
static void test_quick_close(void)
{
    window_child.stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    window_worker = CreateEventA(NULL, TRUE, FALSE, NULL);
    check(window_child.stop && window_worker, "quick-close fixture creates events");
    if (!window_child.stop || !window_worker) return;
    main_proc(NULL, WM_CLOSE, 0, 0);
    check(WaitForSingleObject(window_child.stop, 0) == WAIT_OBJECT_0,
          "quick close signals cancellation");
    main_proc(NULL, WM_TIMER, QUICK_TIMER, 0);
    check(quick_destroyed == 0 && window_worker, "quick close waits for worker");
    SetEvent(window_worker);
    main_proc(NULL, WM_TIMER, QUICK_TIMER, 0);
    check(quick_destroyed == 1 && !window_worker && !window_child.stop,
          "quick close destroys window after worker and releases handles");
    window_closing = 0;
}
#endif
#ifdef RDCH_WINDOW_EARLY
#undef CAL_NT31
#endif
#undef SetForegroundWindow
#undef SetFocus
#undef CreateProcessA
#undef RegCloseKey
#undef RegSetValueExA
#undef GetProcAddress
#undef RegQueryValueExA
#undef RegCreateKeyExA
#undef RegOpenKeyExA
#undef GetClientRect
#undef MoveWindow
#undef SendMessageA
#undef EnableWindow
#undef MessageBoxA
#undef GetSaveFileNameA
#undef CreateWindowExA
#undef EnableMenuItem
#undef cf_snapshot_present
#undef SystemParametersInfoA
#undef GetSystemMetrics
#undef GetWindowRect

int cf_set_level(DWORD current) { (void)current; return 0; }
int cf_docs(char *path)
{
    ++quick_docs_calls;
    if (!quick_docs_available) return 0;
    strcpy(path, "A:\\Docs");
    return 1;
}
int cf_one_output(const char *path, int (*writer)(struct cf_output *))
{
    if (!strcmp(path, "A:\\RDC\\log.txt")) return writer(&out) ? CF_DONE : CF_INCOMPLETE;
    return CF_REFUSED;
}

/* Calibrate, left in each of the ways a run ends, and Calibrate again: the
 * run starts each time and the settings window has the keyboard after it.
 * Escape, a declined question and a screen taken out all come back from
 * cal_command_line. */
static void test_calibrate_again(void)
{
    /* cancelled, cancelled, done, failed, done: CAL_CANCEL, CAL_DONE and
     * CAL_FAIL of calflow.h */
    static const int result[] = { 2, 2, 0, 3, 0 };
    unsigned i;
    int ok = 1;

    test_cal_starts = 0;
    for (i = 0; i < sizeof(result) / sizeof(result[0]); ++i) {
        test_cal_result = result[i];
        test_cal_fronted = 0;
        main_proc(test_cal_window, WM_COMMAND, ID_CALIBRATE, 0);
        if (test_cal_starts != i + 1 || !test_cal_enabled || test_cal_fronted != 1) ok = 0;
    }
    test_cal_result = -1;
    check(ok, "Calibrate runs again and leaves the settings window in front");
    /* A run in an elevated copy ends when that copy does. */
    test_cal_fronted = 0;
    settings_enable(test_cal_window, 0);
    calibration_child = CreateEventA(NULL, TRUE, TRUE, NULL);
    finish_calibration(test_cal_window);
    check(!calibration_child && test_cal_enabled && test_cal_fronted == 1,
          "the settings window is in front after an elevated calibration");
}

static void test_quicksave(void)
{
    int ok;

    test_quicksave_results();
    test_quicksave_cuts();
    prepare_quicksave();
    quick_message[0] = 0;
    main_proc(NULL, WM_COMMAND, ID_QUICK, 0);
    ok = !strcmp(quick_message, "The files could not be saved.");
    check(ok, "Quick save window shows the approved total-failure message");
    if (ok) puts("PASS Quick save window shows the approved total-failure message");
}

/* Record 0013, section 4: the status icon's tick box. */
static void test_show_status(void)
{
    DWORD major = app.os.dwMajorVersion;
    char program[CF_PATH];

    lstrcpyA(program, app.program);
    lstrcpyA(app.program, "A:\\RDC");
    app.os.dwMajorVersion = 3;
    show_status_control(NULL);
    check(!show_status, "Settings has no status icon box without a tray");
    app.os.dwMajorVersion = 4;
    test_key_exists = 1;
    test_show_exists = 0;
    test_show_check = 9;
    show_status_control(NULL);
    check(show_status == test_show_box && test_show_check == BST_CHECKED &&
          !strcmp(test_show_title, "&Show the status icon when Windows starts"),
          "Settings ticks the status icon box for an absent value");
    test_show_exists = 1;
    test_show_value = 0;
    show_status_control(NULL);
    check(test_show_check == BST_UNCHECKED, "Settings reads a stored 0 as unticked");

    devices = test_devices;
    test_focus_set = NULL;
    main_proc(NULL, WM_SETFOCUS, 0, 0);
    check(test_focus_set == test_devices, "Settings passes the focus on to a control");

    test_show_value = 1;
    main_proc(NULL, WM_ACTIVATE, WA_CLICKACTIVE, 0);
    check(test_show_check == BST_CHECKED, "Activating Settings reads the status icon choice again");

    test_show_writes = test_show_starts = 0;
    test_show_check = BST_CHECKED;
    main_proc(NULL, WM_COMMAND, MAKEWPARAM(ID_SHOW_STATUS, BN_CLICKED), (LPARAM)show_status);
    check(test_show_writes == 1 && test_show_value == 1 && test_show_starts == 1 &&
          !strcmp(test_show_program, "A:\\RDC\\RDCHMON.EXE"),
          "Ticking the box stores 1 and starts the status program");
    test_show_check = BST_UNCHECKED;
    main_proc(NULL, WM_COMMAND, MAKEWPARAM(ID_SHOW_STATUS, BN_CLICKED), (LPARAM)show_status);
    check(test_show_writes == 2 && !test_show_value && test_show_starts == 1,
          "Unticking the box stores 0 and starts nothing");

    test_key_type = REG_DWORD;
    test_combo_selection = 1;
    quick_key = test_key_combo;
    main_proc(NULL, WM_COMMAND, MAKEWPARAM(ID_QUICK_KEY, CBN_SELCHANGE), (LPARAM)quick_key);
    test_combo_selection = 0;
    main_proc(NULL, WM_COMMAND, MAKEWPARAM(ID_QUICK_KEY, CBN_SELCHANGE), (LPARAM)quick_key);
    check(test_show_starts == 2, "A quick-save key starts the status program and Off does not");
    quick_key = NULL;
    show_status = NULL;
    app.os.dwMajorVersion = major;
    lstrcpyA(app.program, program);
}

static void test_quick_key(void)
{
    test_key_exists = 1;
    test_key_type = REG_DWORD;
    test_key_value = 2;
    quick_key_controls(NULL);
    check(quick_key == test_key_combo && quick_key_label == (HWND)6 &&
          test_key_choices == 5 && test_key_initial == 2,
          "Settings creates the base Win32 quick-save combo with the stored selection");
    check(read_quick_key() == 2, "Quick-save key reads the stored selection");
    test_key_value = 5;
    check(read_quick_key() == 0, "Out-of-range quick-save key reads as Off");
    test_key_value = 1;
    test_key_type = REG_SZ;
    check(read_quick_key() == 0, "Non-DWORD quick-save key reads as Off");
    test_key_exists = 0;
    check(read_quick_key() == 0, "Missing quick-save key reads as Off");

    test_key_writes = 0;
    test_combo_selection = 4;
    main_proc(NULL, WM_COMMAND, MAKEWPARAM(ID_QUICK_KEY, CBN_SELCHANGE), (LPARAM)quick_key);
    check(test_key_writes == 1 && test_key_type == REG_DWORD && read_quick_key() == 4,
          "Quick-save combo selection writes the per-user DWORD");
    test_combo_selection = CB_ERR;
    main_proc(NULL, WM_COMMAND, MAKEWPARAM(ID_QUICK_KEY, CBN_SELCHANGE), (LPARAM)quick_key);
    check(test_key_writes == 1, "Quick-save combo ignores an invalid selection");
    quick_key = NULL;
    test_show_status();
}

/* Record 0013, section 14.4. */
static int select_case(int view, unsigned kind, int line, UINT message, int index)
{
    devices = test_devices;
    list_view = view;
    select_kind = kind;
    test_select_message = 0;
    test_select_index = 99;
    /* As populate_devices takes it from the list. */
    select_row = line;
    select_type();
    list_view = 0;
    devices = NULL;
    return test_select_message == message && (int)test_select_index == index && !select_kind;
}

/* The same from the reading of the list on: the line selected is in the list
 * and is the one with this text. */
static int populate_case(int view, unsigned kind, UINT message, int index, const char *text)
{
    int ok;

    devices = test_devices;
    list_view = view;
    test_row_count = 0;
    test_select_state = 0;
    select_kind = kind;
    test_select_message = 0;
    test_select_index = 99;
    test_view_given = 1;
    populate_devices();
    test_view_given = 0;
    select_type();
    ok = test_select_message == message && (int)test_select_index == index && !select_kind &&
         (!text || (index < (int)test_row_count && strstr(test_rows[index], text))) &&
         (message != LVM_SETITEMSTATE || (test_select_state & LVIS_SELECTED));
    list_view = 0;
    devices = NULL;
    return ok;
}

static void test_type_switches(void)
{
    int ok;

    ok = cf_type_switch("/touchpad") == RDCH_ST_KIND_PAD &&
         cf_type_switch("/TOUCHPAD") == RDCH_ST_KIND_PAD &&
         cf_type_switch("/TrackPoint") == RDCH_ST_KIND_STICK &&
         cf_type_switch("/trackpoint") == RDCH_ST_KIND_STICK &&
         cf_type_switch("/TouchScreen") == RDCH_ST_KIND_SCREEN &&
         cf_type_switch("/pen") == RDCH_ST_KIND_PEN &&
         !cf_type_switch("/touch") && !cf_type_switch("/trackpoints") &&
         !cf_type_switch("touchpad") && !cf_type_switch("/calibrate");
    check(ok, "type switches match their fixed names in any case");
    check(select_case(0, RDCH_ST_KIND_PAD, 4, LB_SETCURSEL, 4),
          "/touchpad selects the first touch pad entry in the list box");
    check(select_case(1, RDCH_ST_KIND_PAD, 4, LVM_SETITEMSTATE, 4),
          "/touchpad selects the first touch pad entry in the list view");
    check(select_case(0, RDCH_ST_KIND_STICK, -1, 0, 99), "a missing type selects nothing");
    check(populate_case(0, RDCH_ST_KIND_PAD, LB_SETCURSEL, 4, "Pad one") &&
          populate_case(0, RDCH_ST_KIND_STICK, LB_SETCURSEL, 2, "Point") &&
          populate_case(0, RDCH_ST_KIND_PEN, 0, 99, NULL) &&
          populate_case(1, RDCH_ST_KIND_PAD, LVM_SETITEMSTATE, 4, "Pad one") &&
          populate_case(1, RDCH_ST_KIND_STICK, LVM_SETITEMSTATE, 2, "Point"),
          "a type's switch selects its own line of the list the window reads");
    check(!strcmp(type_note_text(RDCH_ST_KIND_PAD, 0), "No touch pad found.") &&
          !strcmp(type_note_text(RDCH_ST_KIND_STICK, 0), "No TrackPoint found.") &&
          !strcmp(type_note_text(RDCH_ST_KIND_PAD, 1), "Some sources unavailable"),
          "a missing type notes an incomplete census apart from an absent device");
    check(!strcmp(type_note_text(RDCH_ST_KIND_SCREEN, 0), "No touch screen found.") &&
          !strcmp(type_note_text(RDCH_ST_KIND_PEN, 0), "No pen found."),
          "a missing screen or pen is named");
    check(!strcmp(no_page_text(RDCH_ST_KIND_PAD, 1, 0),
                  "There are no settings to change for this touch pad.") &&
          !strcmp(no_page_text(RDCH_ST_KIND_STICK, 1, 0),
                  "There are no settings to change for this TrackPoint.") &&
          !strcmp(no_page_text(RDCH_ST_KIND_PAD, 0, 0), "No touch pad found.") &&
          !strcmp(no_page_text(RDCH_ST_KIND_PAD, 0, 1), "Some sources unavailable") &&
          !no_page_text(RDCH_ST_KIND_SCREEN, 0, 0) && !no_page_text(0, 0, 0),
          "a pad or stick switch with no settings page says why");
    check(select_case(0, 0, -1, 0, 99), "the plain Settings window selects nothing");
}

/* The heading of the window that opens at a screen or pen, with and without
 * the touch pad button: at a 640 pixel screen and at the narrowest width that
 * is laid out, in the list view and the list box alike. */
static void test_calibrate_place(void)
{
    static const int widths[] = { 624, 420 };
    unsigned i, pad, view;
    int ok = 1;

    cf_devices_capture = (1U << RDCH_ST_KIND_SCREEN) | (1U << RDCH_ST_KIND_PEN);
    check(calibrate_beside(RDCH_ST_KIND_SCREEN, 1) && calibrate_beside(RDCH_ST_KIND_PEN, 0) &&
          !calibrate_beside(RDCH_ST_KIND_SCREEN, -1) && !calibrate_beside(RDCH_ST_KIND_PAD, 1) &&
          !calibrate_beside(0, 1), "Calibrate is beside a selected screen or pen only");
    cf_devices_capture = 1U << RDCH_ST_KIND_SCREEN;
    check(calibrate_beside(RDCH_ST_KIND_SCREEN, 1) && !calibrate_beside(RDCH_ST_KIND_PEN, 0),
          "a pen without capture has no Calibrate though a screen has it");
    cf_devices_capture = 0;
    devices = test_devices;
    type_note = (HWND)0xca0;
    cal_button = (HWND)0xca2;
    for (i = 0; i < 2; ++i)
        for (pad = 0; pad < 2; ++pad)
            for (view = 0; view < 2; ++view) {
                pad_button = pad ? (HWND)0xca1 : NULL;
                list_view = view;
                memset(test_top, 0, sizeof test_top);
                main_proc(NULL, WM_SIZE, 0, MAKELPARAM(widths[i], 400));
                /* "Devices" ends at 108; the list starts at 28. */
                ok = ok && test_top[0].left == 110 && test_top[0].right > test_top[0].left &&
                     test_top[0].right <= test_top[2].left && test_top[2].left >= 110 &&
                     test_top[2].right <= (pad ? test_top[1].left : widths[i]) &&
                     test_top[2].bottom <= 28;
            }
    check(ok, "Calibrate fits the heading beside the note and the touch pad button");
    list_view = 0;
    devices = type_note = pad_button = cal_button = NULL;
}

static void test_device_column_width(void)
{
    static const char rows[] =
        "Device status and DevLoader for a long inventory row with a hardware description "
        "and its driver and status\r\n"
        "Short row\r\n";
    struct row row = { 0 };
    RECT rect;
    int wide, narrow, grown, minimum = 8 * (strchr(rows, '\r') - rows);

    devices = test_devices;
    list_view = 1;
    append_rows(&row, rows, sizeof(rows) - 1);
    main_proc(NULL, WM_SIZE, 0, MAKELPARAM(670, 430));
    wide = test_column_width;
    test_list_moves = 0;
    main_proc(NULL, WM_SIZE, 0, MAKELPARAM(440, 120));
    main_proc(NULL, WM_SIZE, 0, MAKELPARAM(440, 149));
    check(test_list_moves == 2 && test_list_height == 18 && test_list_width == 424,
          "short Settings windows clamp and lay out controls");
    main_proc(NULL, WM_SIZE, 0, MAKELPARAM(450, 430));
    narrow = test_column_width;
    main_proc(NULL, WM_SIZE, 0, MAKELPARAM(1400, 430));
    grown = test_column_width;
    mock_client_rect(test_devices, &rect);
    check(wide >= minimum && narrow == wide && grown >= rect.right,
          "Devices column fits its longest row through window resizing");
    if (wide >= minimum && narrow == wide && grown >= rect.right)
        puts("PASS Devices column fits its longest row through window resizing");
    list_view = 0;
    devices = NULL;
}

static void test_level_controls(void)
{
    int ok = 1;

    app.vxd = 0;
    mock_nt_levels = 1;
    nt_test_level = 2;
    level = test_level_list;
    apply = test_apply;
    driver_pick = test_driver_pick;
    write_opens = level_writes = 0;
    for (test_driver_index = 0; test_driver_index < 3; ++test_driver_index) {
        level_enabled = apply_enabled = 1;
        level_selection = 2;
        update_level();
        if (level_enabled || apply_enabled || level_selection != CB_ERR ||
            apply_level(2)) ok = 0;
    }
    ok = ok && !write_opens && !level_writes;
    check(ok, "NT legacy level controls are disabled and reject writes");
    if (ok) puts("PASS NT legacy level controls are disabled and reject writes");

    level_enabled = apply_enabled = 0;
    update_level();
    ok = level_enabled && apply_enabled && level_selection == 2 &&
         apply_level(2) && write_opens == 1 && level_writes == 1;
    check(ok, "NT winhid level controls allow an approved level write");
    if (ok) puts("PASS NT winhid level controls allow an approved level write");
    mock_nt_levels = 0;
}

/* Save Snapshot is grey while there is no device to save, and comes back. */
static void test_snapshot_menu(void)
{
    int vxd = app.vxd;

    test_snapshot_menu_calls = 0;
    test_snapshot_present_answer = 0;
    main_proc(NULL, WM_INITMENUPOPUP, 0, 0);
    check(test_snapshot_menu_calls == 1 && (test_snapshot_menu_state & MF_GRAYED),
          "Save Snapshot is grey with nothing to save");
    test_snapshot_present_answer = 1;
    main_proc(NULL, WM_INITMENUPOPUP, 0, 0);
    check(test_snapshot_menu_calls == 2 && !(test_snapshot_menu_state & MF_GRAYED),
          "Save Snapshot is enabled with a device to save");
    main_proc(NULL, WM_INITMENUPOPUP, 0, MAKELPARAM(0, TRUE));
    check(test_snapshot_menu_calls == 2, "the system menu looks for no device");
    app.vxd = 0;
    test_log_menu_calls = 0;
    main_proc(NULL, WM_INITMENUPOPUP, 0, 0);
    check(test_log_menu_calls == 1 && (test_log_menu_state & MF_GRAYED),
          "View log is grey where no driver's log can be read");
    app.vxd = 1;
    main_proc(NULL, WM_INITMENUPOPUP, 0, 0);
    check(test_log_menu_calls == 2 && !(test_log_menu_state & MF_GRAYED),
          "View log is enabled on Windows 95, 98 and Me");
    app.vxd = vxd;
}

static void test_log_in_work_area(void)
{
    static const LONG bottoms[2] = {452, 480};
    unsigned i;
    for (i = 0; i < 2; ++i) {
        test_work_area = !i;
        log_window = NULL;
        main_proc(NULL, WM_COMMAND, ID_VIEW, 0);
        check(log_window == test_log_window && test_log_at.left >= 0 && test_log_at.top >= 0 &&
              test_log_at.right <= 640 && test_log_at.bottom <= bottoms[i],
              i ? "View log lies on the screen where there is no work area" :
                  "View log lies wholly in the work area");
    }
    log_window = NULL;
}

static void test_log_save(void)
{
    test_log_reads = 0;
    reset();
    quick_message[0] = 0;
    log_proc(NULL, WM_COMMAND, ID_SAVE_LOG, 0);
#ifdef RDCH_WINDOW_EARLY
    check(test_log_reads == 0, "early log viewer has no file save command");
#else
    check(test_log_reads == 1 && !strstr(output, test_packet),
          "log viewer Save withholds packets from a pre-existing level 2 session");
    check(!strncmp(quick_message, "Saved to A:\\RDC\\log.txt.", 25),
          "a save of one file names it as the file");
#endif
}
