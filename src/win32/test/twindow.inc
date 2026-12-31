/* SPDX-License-Identifier: GPL-2.0-or-later */
/* window.c: the switches and what the settings window's buttons do. The
 * window itself is stood in for here; RDCHDEMO.EXE /test tries it. */
#include "ui/uireal.h"

static HWND const test_owner = (HWND)0x5ca1;
/* A screen of 640 by 480; the log window is put low, as by a second opening. */
static HWND const test_log_window = (HWND)0x106;
static int test_work_area, test_snapshot_present_answer, test_open_fails, test_changed;
static RECT test_log_at;
static HWND test_focus_set;
static char quick_message[CF_PATH + 100], test_program[CF_PATH], test_program_line[CF_PATH + 16];
static unsigned test_starts, test_actions_done, test_owner_off, test_closes;
static struct ui_start test_start;
static struct ui_model test_model;
static int test_same_user;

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
    (void)ex; (void)cls; (void)style; (void)x; (void)y; (void)width; (void)height; (void)parent;
    (void)menu; (void)instance; (void)param;
    if (!title || strncmp(title, "RDC WinHID Driver log ", 22)) return NULL;
    SetRect(&test_log_at, 88, 132, 708, 522);
    return test_log_window;
}

static BOOL WINAPI mock_move_window(HWND w, int x, int y, int width, int height, BOOL repaint)
{
    (void)repaint;
    if (w == test_log_window) SetRect(&test_log_at, x, y, x + width, y + height);
    return TRUE;
}

static BOOL WINAPI mock_enable(HWND w, BOOL enabled)
{
    if (w == test_owner && !enabled) ++test_owner_off;
    return TRUE;
}

static HWND WINAPI mock_set_focus(HWND w)
{
    test_focus_set = w;
    return NULL;
}

static BOOL WINAPI mock_post(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    (void)wp; (void)lp;
    if (w == test_owner && m == WM_CLOSE) ++test_closes;
    return TRUE;
}

static BOOL WINAPI mock_start_process(LPCSTR program, LPSTR command, LPSECURITY_ATTRIBUTES a,
                                      LPSECURITY_ATTRIBUTES b, BOOL inherit, DWORD flags,
                                      LPVOID environment, LPCSTR directory, LPSTARTUPINFOA start,
                                      LPPROCESS_INFORMATION process)
{
    (void)a; (void)b; (void)inherit; (void)flags; (void)environment;
    (void)directory; (void)start; (void)process;
    strcpy(test_program, program ? program : "");
    strcpy(test_program_line, command);
    ++test_starts;
    return FALSE;
}

static int WINAPI quick_message_box(HWND owner, LPCSTR text, LPCSTR title, UINT style)
{
    (void)owner; (void)title; (void)style;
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

/* No dialog of Windows on the screen of the PC that runs this. */
static FARPROC WINAPI mock_window_proc_address(HMODULE module, LPCSTR name)
{
    (void)module;
    (void)name;
    return NULL;
}

static int mock_snapshot_present(void) { return test_snapshot_present_answer; }

/* What the window's own files answer. */
HWND ui_dialog;
HWND ui_open(const struct ui_start *start)
{
    test_start = *start;
    return test_open_fails ? NULL : test_owner;
}
int ui_run(void) { return CF_DONE; }
void ui_action_done(void) { ++test_actions_done; }
struct ui_model *ui_window_model(void) { return &test_model; }
int ui_changed(const struct ui_model *m) { (void)m; return test_changed; }
unsigned ui_page_kind(unsigned page) { return page < P_STICK_LIVE ? UD_PAD : UD_STICK; }
unsigned ui_real_recall(unsigned kind) { (void)kind; return P_NONE; }
void ui_real_keep(unsigned kind, unsigned page) { (void)kind; (void)page; }
void ui_real_about(struct ui_start *start) { (void)start; }
static int test_recovered;
int ui_real_recovered(void) { return test_recovered; }
const struct ui_env *ui_real_env(int user)
{
    test_same_user = user;
    return NULL;
}

#define cf_snapshot_present mock_snapshot_present
#define SystemParametersInfoA mock_work_area
#define GetSystemMetrics mock_screen_metrics
#define GetWindowRect mock_window_rect
#define CreateWindowExA mock_window_control
#define MessageBoxA quick_message_box
#define EnableWindow mock_enable
#define MoveWindow mock_move_window
#define CreateProcessA mock_start_process
#define PostMessageA mock_post
#define GetProcAddress mock_window_proc_address
#define SetFocus mock_set_focus
#ifdef RDCH_WINDOW_EARLY
#define CAL_NT31
#endif
/* The command tests see which page a switch opens, not a real window. */
#define cf_window_select real_cf_window_select
#ifdef RDCH_WINDOW_CLOSE_MUTANT
#include "window-close-mutant.c"
#else
#include "../window.c"
#endif
#undef cf_window_select
#ifdef RDCH_WINDOW_EARLY
#undef CAL_NT31
#endif
#undef SetFocus
#undef PostMessageA
#undef GetProcAddress
#undef CreateProcessA
#undef MoveWindow
#undef EnableWindow
#undef MessageBoxA
#undef GetSaveFileNameA
#undef CreateWindowExA
#undef GetWindowRect
#undef GetSystemMetrics
#undef SystemParametersInfoA
#undef cf_snapshot_present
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
    HANDLE stop = CreateEventA(NULL, TRUE, FALSE, NULL), seen = NULL;

    window_child.stop = stop;
    window_worker = CreateEventA(NULL, TRUE, TRUE, NULL);       /* it has just ended */
    DuplicateHandle(GetCurrentProcess(), stop, GetCurrentProcess(), &seen, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    check(stop && window_worker && seen, "quick-close fixture creates events");
    if (!stop || !window_worker || !seen) return;
    quick_end();
    check(WaitForSingleObject(seen, 0) == WAIT_OBJECT_0, "quick close signals cancellation");
    check(!window_worker && !window_child.stop, "quick close releases its handles");
    CloseHandle(seen);
}
#endif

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

static int press_button(unsigned action)
{
    static struct ui_device device;

    device.store = UI_NO_STORE;
    return cf_ui_action(NULL, test_owner, action, &device, P_DEVICES);
}

/* Calibrate, left in each of the ways a run ends, and Calibrate again: the
 * run starts each time and the settings window is told that it ended. */
static void test_calibrate_again(void)
{
    /* cancelled, cancelled, done, failed, done: CAL_CANCEL, CAL_DONE and
     * CAL_FAIL of calflow.h */
    static const int result[] = { 2, 2, 0, 3, 0 };
    unsigned i;
    int ok = 1;

    test_cal_starts = test_owner_off = test_actions_done = 0;
    for (i = 0; i < sizeof(result) / sizeof(result[0]); ++i) {
        test_cal_result = result[i];
        if (press_button(UA_CALIBRATE) || test_cal_starts != i + 1 || test_owner_off != i + 1 ||
            test_actions_done != i + 1) ok = 0;
    }
    test_cal_result = -1;
    check(ok, "Calibrate runs again and gives the settings window back");
    check(!strcmp(calibration_line, "/CALIBRATE") && !press_button(UA_UNCALIBRATE) &&
          !strcmp(calibration_line, "/RESET"), "the two calibration buttons differ");
    /* A run in an elevated copy ends when that copy does. */
    test_actions_done = 0;
    calibration_child = CreateEventA(NULL, TRUE, FALSE, NULL);
    calibration_tick(NULL, WM_TIMER, 0, 0);
    ok = calibration_child && !test_actions_done;
    SetEvent(calibration_child);
    calibration_tick(NULL, WM_TIMER, 0, 0);
    check(ok && !calibration_child && test_actions_done == 1,
          "the settings window waits for an elevated calibration");
}

static void test_quicksave(void)
{
    int vxd = app.vxd, ok;

    test_quicksave_results();
    test_quicksave_cuts();
    prepare_quicksave();
    quick_message[0] = 0;
    app.vxd = 0;
    press_button(UA_QUICK);
    app.vxd = vxd;
    ok = !strcmp(quick_message, "The files could not be saved.");
    check(ok, "Quick save window shows the approved total-failure message");
    if (ok) puts("PASS Quick save window shows the approved total-failure message");
    test_snapshot_present_answer = 0;
    press_button(UA_SNAPSHOT);
    check(!strcmp(quick_message, "There is nothing to take a snapshot of."),
          "Save snapshot without a device says so");
}

static void test_programs(void)
{
    char program[CF_PATH];

    lstrcpyA(program, app.program);
    lstrcpyA(app.program, "A:\\RDC");
    test_starts = 0;
    cf_start_status_program();
    check(test_starts == 1 && !strcmp(test_program, "A:\\RDC\\RDCHMON.EXE"),
          "the status program beside this one is started");
    quick_message[0] = 0;
    press_button(UA_README);
    check(!strcmp(quick_message, "README.TXT could not be opened.") && test_starts == 1,
          "a read me that is not there is told");
    lstrcpyA(app.program, program);
}

static void test_put_back(void)
{
    cf_window_page("");
    test_recovered = 0;
    check(test_start.found && !test_start.found(), "no direction was put back: nothing is said");
    test_recovered = 1;
    check(test_start.found() && strstr(test_start.found(), "is back"), "a direction put back is told");
    test_recovered = -1;
    check(test_start.found() && strstr(test_start.found(), "could not be put back"), "and one that could not be");
    test_recovered = 0;
}

static int page_case(const char *text, unsigned kind, unsigned page, unsigned place, int same)
{
    memset(&test_start, 0xee, sizeof(test_start));
    test_same_user = 9;
    return cf_window_page(text) == CF_DONE && test_start.kind == kind && test_start.page == page &&
           test_start.place == place && test_start.action == UA_NONE && test_same_user == same;
}

static void test_type_switches(void)
{
    char mine[40], other[40];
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
    ok = real_cf_window_select(RDCH_ST_KIND_PAD) == CF_DONE && test_start.kind == UD_PAD &&
         test_start.page == P_PAD_TAP && !strcmp(test_start.missing, "No touch pad found.") &&
         real_cf_window_select(RDCH_ST_KIND_STICK) == CF_DONE && test_start.kind == UD_STICK &&
         test_start.page == P_STICK_MAIN && !strcmp(test_start.missing, "No TrackPoint found.") &&
         real_cf_window_select(RDCH_ST_KIND_SCREEN) == CF_DONE && test_start.kind == UD_SCREEN &&
         test_start.page == P_SCREEN_CALIBRATE && !strcmp(test_start.missing, "No touch screen found.") &&
         real_cf_window_select(RDCH_ST_KIND_PEN) == CF_DONE && test_start.kind == UD_PEN &&
         test_start.page == P_PEN_LIVE && !strcmp(test_start.missing, "No pen found.");
    check(ok, "each type switch opens its device's page, or says that there is none");
    check(cf_window(UA_NONE) == CF_DONE && test_start.kind == UD_KINDS && test_start.action == UA_NONE &&
          !test_start.missing && cf_window(UA_REPORT) == CF_DONE && test_start.action == UA_REPORT,
          "the plain window, and the one that begins with a report");
    test_open_fails = 1;
    check(cf_window(UA_NONE) == CF_FAILED, "a window that does not open is a failure");
    test_open_fails = 0;

    check(page_case("4", UD_PAD, P_NONE, 4, 1) && page_case("1.1", UD_PAD, 1, 1, 1),
          "/padsettings opens the pad of that place, as 0.1.0.0 wrote it");
    wsprintfA(mine, "9.%u.%lu", P_STICK_MAIN, user_mark());
    wsprintfA(other, "9.%u.%lu", P_STICK_MAIN, user_mark() ^ 1);
    check(page_case(mine, UD_STICK, P_STICK_MAIN, 0xff, 1) &&
          page_case(other, UD_STICK, P_STICK_MAIN, 0xff, 0),
          "an elevated window knows whether another user asked for it");
    check(page_case("", UD_KINDS, P_NONE, 0xff, 1) && page_case("7", UD_KINDS, P_NONE, 0xff, 1) &&
          page_case("1.99", UD_KINDS, P_NONE, 0xff, 1) && page_case("1.2x", UD_KINDS, P_NONE, 0xff, 1) &&
          page_case("99999999999", UD_KINDS, P_NONE, 0xff, 1),
          "/padsettings with anything else opens the plain window");
    check(cf_ui_keys("Alt+Left") == 1 && cf_ui_keys("  ") == 0 && cf_ui_keys("Ctrl+") == -1 &&
          cf_ui_keys("Left+Right") == -1, "keys as the status program takes them");
}

static void test_log_in_work_area(void)
{
    static const LONG bottoms[2] = {452, 480};
    unsigned i;

    for (i = 0; i < 2; ++i) {
        test_work_area = !i;
        log_window = NULL;
        press_button(UA_VIEWLOG);
        check(log_window == test_log_window && ui_dialog == test_log_window && test_log_at.left >= 0 &&
              test_log_at.top >= 0 && test_log_at.right <= 640 && test_log_at.bottom <= bottoms[i],
              i ? "View log lies on the screen where there is no work area" :
                  "View log lies wholly in the work area");
    }
    log_proc(test_log_window, WM_DESTROY, 0, 0);
    check(!log_window && !ui_dialog, "a closed log window gets no more keys");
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
