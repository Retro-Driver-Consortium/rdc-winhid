/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pretend.h"
#include "../../../include/rdchver.h"

static struct wiz_state state;
static struct wiz_devices devices;
static struct wiz_folder folder;
static struct wiz_plan plan;
static struct wiz_result result;
static struct wiz_stop stop;
static int pointer;

static const char plan_text[] =
    "RDC WinHID Setup " RDCH_PRODUCT_VERSION " (98-me) on Windows 4.10.2222\r\n"
    "Drivers and programs to install:\r\n"
    "  Touch pads and pointing sticks\r\n  Touch screens and pens\r\nPlan:\r\n"
    "  Install RDCHID.VXD and register it to start with Windows\r\n"
    "  Select the RDC mouse driver in SYSTEM.INI\r\n  Start the wheel helper from WIN.INI\r\n"
    "  Bind the PS/2 device with RDCMOU.INF: BIOS\\*PNP0F13\\00\r\n  Install: USB touch screens\r\n"
    "  Install the RDC WinHID settings program (C:\\RDCHID\\RDCHCF32.EXE)\r\n"
    "  Install the RDC WinHID status program (RDCHMON.EXE)\r\n"
    "  Add to the Start menu (Programs\\RDC WinHID)\r\n";

static char plan_made[1024];

static void zero(void *data, unsigned size)
{
    BYTE *b = data;

    while (size--) *b++ = 0;
}

static struct wiz_row *row(int kind, int found, int on, int locked, int reason)
{
    struct wiz_row *r = &devices.row[devices.rows++];

    r->kind = (BYTE)kind;
    r->found = (BYTE)found;
    r->on = (BYTE)on;
    r->locked = (BYTE)locked;
    r->reason = (BYTE)reason;
    return r;
}

static void ports(int port)
{
    int i;

    devices.ports = 4;
    devices.port = (unsigned)port;
    for (i = 0; i < 4; ++i) {
        lstrcpyA(devices.port_name[i], "COM1");
        devices.port_name[i][3] = (char)('1' + i);
    }
}

/* COM1 has a mouse. */
static void port_chosen(struct wiz_devices *d)
{
    d->port_state = (BYTE)(d->ports ? d->port ? WQ_GOOD : WQ_CLOSED : WQ_NONE);
}

/* The common PC: a pad, a USB touch screen and a game pad. */
static void common(int ps2, int screen, int pad, int serial)
{
    struct wiz_row *r;

    zero(&devices, sizeof(devices));
    devices.port_chosen = port_chosen;
    ports(1);
    row(WK_PS2, WF_FOUND, ps2, 0, 0);
    r = row(WK_SCREEN, WF_FOUND, screen, 0, 0);
    lstrcpyA(r->name, "USB Human Interface Device");
    lstrcpyA(r->id, "USB\\VID_0430&PID_056A");
    lstrcpyA(r->place, "USB\\VID_0430&PID_056A\\5&2B1F&0&2");
    lstrcpyA(r->driver, "Microsoft, INPUT.INF");
    lstrcpyA(r->files, "RDCTCH9X.INF, RDCTOUCH.SYS " RDCH_PRODUCT_VERSION);
    row(WK_GAMEPAD, WF_FOUND, pad, 0, 0);
    row(WK_SERIAL, WF_BLIND, serial, 0, 0);
    row(WK_I2C, WF_MISSING, 0, 0, WR_NO_I2C);
    row(WK_TOUCHPAD, WF_MISSING, 0, 0, 0);
    row(WK_APPLE, WF_MISSING, 0, 0, 0);
    row(WK_SMBUS, WF_MISSING, 0, 0, WR_SMBUS_LATER);
    row(WK_PANELS, WF_MISSING, 0, 0, 0);
}

static void begin(int was, int task)
{
    zero(&state, sizeof(state));
    state.was = (BYTE)was;
    state.task = (BYTE)task;
    state.found = 3;
    lstrcpyA(state.windows, "Windows 98 Second Edition");
    lstrcpyA(state.version, was == WW_OLDER ? "0.0.1.0" : RDCH_PRODUCT_VERSION);
    lstrcpyA(state.package, RDCH_PRODUCT_VERSION);
    lstrcpyA(state.folder, "C:\\RDCHID");
}

static struct wiz_item *item(struct wiz_item *list, unsigned *count, int what, int thing, int kind,
                             const char *text)
{
    struct wiz_item *i = &list[(*count)++];

    i->what = (BYTE)what;
    i->thing = (BYTE)thing;
    i->kind = (BYTE)kind;
    lstrcpyA(i->text, text);
    return i;
}

#define S(what, kind, text) item(state.item, &state.items, what, WH_DEVICE, kind, text)
#define P(what, thing, kind, text) item(plan.item, &plan.items, what, thing, kind, text)
#define R(what, thing, kind, text) item(result.item, &result.items, what, thing, kind, text)

static void make_plan(int task, DWORD notes)
{
    zero(&plan, sizeof(plan));
    plan.task = (BYTE)task;
    plan.can_back = 1;
    plan.notes = notes;
    plan.details = plan_text;
    lstrcpyA(plan.from, "0.0.1.0");
    lstrcpyA(plan.to, RDCH_PRODUCT_VERSION);
}

/* The lines of a plan that has no text of its own. */
static void tell_plan(void)
{
    static const char *const verb[] = { "Install", "Install again", "Remove", "Leave as it is", "Leave out" };
    const struct wiz_item *i;
    unsigned n;

    if (plan.nothing) {
        plan.details = NULL;
        return;
    }
    plan.details = plan_made;
    lstrcpyA(plan_made, "RDC WinHID Setup " RDCH_PRODUCT_VERSION " (98-me) on Windows 4.10.2222\r\nPlan:\r\n");
    for (n = 0; n < plan.items && lstrlenA(plan_made) < 700; ++n) {
        i = &plan.item[n];
        lstrcatA(plan_made, "  ");
        lstrcatA(plan_made, verb[i->what]);
        lstrcatA(plan_made, ": ");
        lstrcatA(plan_made, i->thing == WH_DEVICE ? wz_device_name(i->kind) : i->thing == WH_FOLDER ? "the folder " :
                 i->thing == WH_HOST ? "the driver host" : i->thing == WH_JOYSTICK ? "the joystick driver" :
                 "the RDC WinHID programs");
        if (i->text[0]) {
            if (i->thing == WH_DEVICE) lstrcatA(plan_made, ", ");
            lstrcatA(plan_made, i->text);
        }
        lstrcatA(plan_made, "\r\n");
    }
}

static void programs(int what)
{
    P(what, WH_PROGRAMS, 0, "");
    P(what, WH_FOLDER, 0, "C:\\RDCHID");
}

static void make_result(int task, int outcome, int restart)
{
    zero(&result, sizeof(result));
    result.task = (BYTE)task;
    result.outcome = (BYTE)outcome;
    result.restart = (BYTE)restart;
    result.code = 2;
    result.reason = 11;
    lstrcpyA(result.log, "C:\\RDCHINST.LOG");
    lstrcpyA(result.folder, "C:\\RDCHID\\PKG");
}

static void make_stop(int code)
{
    zero(&stop, sizeof(stop));
    stop.code = (BYTE)code;
    stop.log = code == WX_PACKAGE || code == WX_ORIGINAL;
    stop.restart = code == WX_RESTART || code == WX_STATUS_RUNS;
    stop.again = code == WX_IN_USE || code == WX_OTHER || code == WX_OTHER_SETUP || code == WX_CHANGING;
    lstrcpyA(stop.log_path, "C:\\RDCHINST.LOG");
    if (code == WX_WRONG_FOLDER) {
        lstrcpyA(stop.a, "Windows 95");
        lstrcpyA(stop.b, "Windows 98");
    }
    if (code == WX_NEWER) {
        lstrcpyA(stop.a, "0.1.2.0");
        lstrcpyA(stop.b, RDCH_PRODUCT_VERSION);
    }
    if (code == WX_ORIGINAL) lstrcpyA(stop.a, "Touch pad or mouse, PS/2");
    if (code == WX_FOLDER_GONE || code == WX_FOLDER_MOVE || code == WX_FOLDER) lstrcpyA(stop.a, "D:\\Tools\\WinHID");
    if (code == WX_FOLDER) stop.folder = WD_HELD;
    if (code == WX_OPTIONS) stop.text = "SETUP.EXE does not take /yes. To install or remove without questions, run RDCHCMD.EXE.";
}

static int has_files(const char *path)
{
    char all[WIZ_LONG + 8];
    WIN32_FIND_DATAA found;
    HANDLE search;
    int any = 0;

    DWORD what = GetFileAttributesA(path);

    if (what == 0xffffffffUL) return 0;
    if (!(what & FILE_ATTRIBUTE_DIRECTORY)) return 1;
    wsprintfA(all, "%s\\*.*", path);
    search = FindFirstFileA(all, &found);
    if (search == INVALID_HANDLE_VALUE) return 0;
    do any |= lstrcmpA(found.cFileName, ".") && lstrcmpA(found.cFileName, "..");
    while (FindNextFileA(search, &found));
    FindClose(search);
    return any;
}

static int judge(struct wiz_folder *f, const char *path)
{
    int i, n = lstrlenA(path);

    if (!lstrcmpiA(path, f->suggested)) return WD_GOOD;
    if (n < 4 || path[1] != ':' || path[2] != '\\') return WD_NAME;
    if (n > 80) return WD_LONG;
    for (i = 3; i < n; ++i)
        if (path[i] == ' ' && wz_early_nt()) return WD_BLANK;
    if ((path[0] | 32) != 'c') return WD_SHARED;
    if ((path[3] | 32) == 'w') return WD_WINDOWS;
    return has_files(path) ? WD_HELD : WD_GOOD;
}

static void make_folder(const char *path)
{
    zero(&folder, sizeof(folder));
    lstrcpyA(folder.path, path);
    lstrcpyA(folder.suggested, "C:\\RDCHID");
    folder.judge = judge;
}

enum {
    N_START, N_BUSY, N_NEWER, N_DEVICES, N_TICKED, N_MISSING, N_BLIND, N_SERIAL, N_PORT, N_KEPT, N_NONE,
    N_DETAILS, N_FOLDER, N_BROWSE, N_WRONG, N_OTHERS, N_CHECK, N_CD, N_WINWDM, N_TEST, N_MAKER, N_SPARE,
    N_BOTH, N_ALL, N_CHANGED, N_PLAN, N_WORK, N_ASKS, N_TAKING, N_CALIBRATE, N_DONE, N_PLAIN, N_PART, N_HAND, N_STILL,
    N_REFUSED, N_UNDONE, N_UNDOING, N_CANCEL, N_AGAIN, N_OLDER, N_UPDATE, N_CHOOSE2, N_FIXED, N_CHECK2,
    N_NOTHING, N_REPAIR, N_BACK, N_CUT, N_CUT_REMOVE, N_CUT_UNDO, N_REMOVE, N_REMOVE_SPARE, N_REMOVING, N_REMOVED,
    N_REMOVE_PART, N_PROGRAMS, N_STOP, N_STOPS = N_STOP + WX_TEXT, N_POINTER = N_STOPS, N_COUNT = N_POINTER + 4
};

static const char *const names[] = {
    "01", "02", "03", "04", "05", "06", "07", "08", "09", "10", "11", "12", "13", "14", "15", "16", "17",
    "18", "18b", "19", "20", "21", "21b", "21c", "22", "22b", "23", "24", "24b", "25", "26", "27", "28", "28b", "28c",
    "28d", "29", "30", "31", "32", "33", "33b", "34", "34b", "35", "36", "37", "38", "39", "39b", "39c",
    "40", "40b", "41", "42", "42b", "43",
    "44", "45", "45b", "46", "47", "48", "48b", "48c", "48d", "49", "49b", "50", "50b", "50c", "50d", "47b",
    "50e", "50f", "50g", "50h", "50i", "49c", "49d", "49e",
    "51", "51b", "52", "52b"
};

unsigned pretend_count(void)
{
    return N_COUNT;
}

const char *pretend_name(unsigned n)
{
    return n < sizeof(names) / sizeof(names[0]) ? names[n] : "";
}

static void device_state(unsigned n, struct pretend *p)
{
    struct wiz_row *r;
    int i;

    p->mode = WZ_CHOOSE;
    p->data = &devices;
    p->line = 1;
    common(n == N_TICKED || n == N_DETAILS || n == N_CANCEL, n == N_TICKED || n == N_DETAILS || n == N_CANCEL,
           n == N_TICKED || n == N_DETAILS || n == N_CANCEL || n == N_MISSING, n == N_SERIAL || n == N_PORT);
    switch (n) {
    case N_TICKED: p->line = 3; break;
    case N_MISSING: p->line = 7; p->open = 1; break;
    case N_SERIAL: p->line = 5; break;
    case N_PORT:
        p->line = 5;
        devices.port = 0;
        devices.port_state = WQ_CLOSED;
        break;
    case N_DETAILS: p->line = 2; p->box = PB_DETAILS; break;
    case N_CANCEL: p->box = PB_CANCEL; break;
    case N_BLIND:
        devices.rows = 0;
        zero(devices.row, sizeof(devices.row));
        row(WK_PS2, WF_FOUND, 1, 0, 0);
        row(WK_I2C, WF_BLIND, 1, 0, 0);
        row(WK_GAMEPAD, WF_BLIND, 0, 0, WR_LOOK_HARDER);
        row(WK_SERIAL, WF_BLIND, 0, 0, 0);
        row(WK_SMBUS, WF_MISSING, 0, 0, WR_SMBUS_LATER);
        row(WK_TOUCHPAD, WF_MISSING, 0, 0, WR_NEEDS_BOTH);
        row(WK_SCREEN, WF_MISSING, 0, 0, WR_NEEDS_BOTH);
        p->line = 3;
        break;
    case N_KEPT:
        devices.rows = 0;
        zero(devices.row, sizeof(devices.row));
        r = row(WK_SCREEN, WF_FOUND, 0, 0, WR_TICK_YOURSELF);
        r->server = WS_WINDOWS;
        r->apart = 1;
        row(WK_PS2, WF_FOUND, 0, 1, WR_MAKER)->server = WS_MAKER;
        row(WK_TOUCHPAD, WF_FOUND, 0, 1, WR_NEEDS_BOTH);
        row(WK_GAMEPAD, WF_FOUND, 0, 1, WR_WINDOWS)->server = WS_WINDOWS;
        row(WK_I2C, WF_FOUND, 0, 1, WR_SYSTEM_INI);
        row(WK_APPLE, WF_MISSING, 0, 0, 0);
        break;
    case N_NONE:
        for (i = 0; i < 3; ++i) devices.row[i].found = WF_MISSING;
        p->line = 0;
        break;
    case N_CHOOSE2:
        devices.rows = 0;
        zero(devices.row, sizeof(devices.row));
        row(WK_PS2, WF_FOUND, 1, 0, 0)->was = 1;
        row(WK_GAMEPAD, WF_FOUND, 1, 0, 0);
        row(WK_TOUCHPAD, WF_FOUND, 0, 0, 0);
        row(WK_SERIAL, WF_BLIND, 0, 0, 0)->was = 1;
        row(WK_APPLE, WF_MISSING, 0, 0, 0);
        p->line = 2;
        break;
    case N_FIXED:
        devices.rows = 0;
        zero(devices.row, sizeof(devices.row));
        row(WK_PS2, WF_FOUND, 1, 1, WR_INSTALLED)->was = 1;
        r = row(WK_SCREEN, WF_FOUND, 1, 1, WR_INSTALLED);
        r->was = 1;
        r->twin = 1;
        r = row(WK_SCREEN, WF_FOUND, 0, 0, WR_TICK_YOURSELF);
        r->twin = 2;
        r->apart = 1;
        r->server = WS_WINDOWS;
        r = row(WK_TOUCHPAD, WF_MISSING, 1, 1, WR_AWAY);
        r->was = 1;
        r->server = WS_OURS_AWAY;
        row(WK_GAMEPAD, WF_FOUND, 0, 0, 0);
        row(WK_PANELS, WF_FOUND, 0, 0, 0);
        row(WK_SERIAL, WF_BLIND, 0, 0, 0);
        p->line = 3;
        p->view.only_add = 1;
        break;
    }
    p->view.shut[2] = (BYTE)!p->open;
    p->view.list_line = (unsigned)p->line;
    for (i = 0; i < (int)devices.rows; ++i) p->view.again |= devices.row[i].was;
}

static void start_state(unsigned n, struct pretend *p)
{
    p->mode = WZ_START;
    p->data = &state;
    begin(n == N_START || n == N_NEWER ? WW_NOTHING : n == N_OLDER ? WW_OLDER : n == N_CUT ? WW_CUT_INSTALL :
          n == N_CUT_REMOVE ? WW_CUT_REMOVE : n == N_CUT_UNDO ? WW_CUT_UNDO : WW_SAME,
          n == N_START || n == N_NEWER ? WT_INSTALL : n == N_OLDER ? WT_UPDATE : n == N_CUT ? WT_FINISH :
          n == N_CUT_REMOVE ? WT_REMOVE : n == N_CUT_UNDO ? WT_UNDO : WT_CHANGE);
    if (n == N_NEWER) {
        state.newer_windows = 1;
        lstrcpyA(state.windows, "Windows 10.0, build 19045");
    }
    S(0, WK_PS2, "");
    S(0, WK_SERIAL, "COM2");
    S(1, WK_GAMEPAD, "");
    S(2, WK_PS2, "");
    S(2, WK_SCREEN, "");
}

static void plan_state(unsigned n, struct pretend *p)
{
    p->mode = WZ_CHECK;
    p->data = &plan;
    p->view.from_start = 1;
    switch (n) {
    case N_CD:
        make_plan(WT_INSTALL, WN_CD | WN_RESTART);
        P(WP_INSTALL, WH_DEVICE, WK_GAMEPAD, "");
        P(WP_INSTALL, WH_JOYSTICK, 0, "");
        programs(WP_INSTALL);
        break;
    case N_WINWDM:
        make_plan(WT_INSTALL, WN_RESTART | WN_LATER_PAD | WN_HOST_SET);
        P(WP_INSTALL, WH_DEVICE, WK_TOUCHPAD, "");
        P(WP_INSTALL, WH_HOST, 0, "");
        programs(WP_INSTALL);
        break;
    case N_SPARE:
        make_plan(WT_INSTALL, WN_ASK_SPARE | WN_RESTART);
        P(WP_INSTALL, WH_DEVICE, WK_I2C, "");
        programs(WP_INSTALL);
        break;
    case N_CHECK2:
        make_plan(WT_CHANGE, WN_RESTART);
        P(WP_INSTALL, WH_DEVICE, WK_GAMEPAD, "");
        P(WP_REMOVE, WH_DEVICE, WK_SERIAL, "COM2");
        P(WP_STAYS, WH_DEVICE, WK_PS2, "");
        programs(WP_STAYS);
        break;
    case N_NOTHING:
        make_plan(WT_CHANGE, 0);
        plan.nothing = 1;
        plan.details = NULL;
        break;
    case N_UPDATE:
    case N_REPAIR:
        make_plan(n == N_UPDATE ? WT_UPDATE : WT_REPAIR, WN_RESTART | WN_SILENT);
        P(WP_AGAIN, WH_DEVICE, WK_PS2, "");
        P(WP_AGAIN, WH_DEVICE, WK_SERIAL, "COM2");
        programs(WP_AGAIN);
        break;
    case N_BACK:
        make_plan(WT_GIVE_BACK, 0);
        plan.can_back = 0;
        P(WP_REMOVE, WH_DEVICE, WK_SCREEN, "Microsoft");
        break;
    case N_REMOVE:
    case N_REMOVE_SPARE:
    case N_PROGRAMS:
        make_plan(WT_REMOVE, WN_RESTART | (n == N_REMOVE_SPARE ? WN_ASK_SPARE | WN_HOST_BACK : WN_SILENT));
        plan.can_back = n != N_PROGRAMS;
        p->view.from_start = n != N_PROGRAMS;
        if (n == N_REMOVE_SPARE) P(WP_REMOVE, WH_DEVICE, WK_I2C, "");
        P(WP_REMOVE, WH_DEVICE, WK_PS2, "");
        P(WP_REMOVE, WH_DEVICE, WK_SERIAL, "COM2");
        programs(WP_REMOVE);
        break;
    default:
        make_plan(WT_INSTALL, n == N_TEST ? WN_ASKS | WN_TEST_MODE | WN_RESTART | WN_SILENT :
                  n == N_MAKER ? WN_ASK_MAKER | WN_RESTART : n == N_BOTH ? WN_ASK_MAKER | WN_ASK_SPARE | WN_RESTART :
                  n == N_ALL ? WN_ASK_MAKER | WN_ASK_SPARE | WN_CD | WN_ASKS | WN_TEST_MODE | WN_SHARED | WN_RESTART | WN_LATER_PAD :
                  WN_RESTART | WN_SILENT | WN_LATER_SCREEN);
        lstrcpyA(plan.maker, "Synaptics");
        P(WP_INSTALL, WH_DEVICE, WK_PS2, "");
        P(WP_INSTALL, WH_DEVICE, WK_SCREEN, "");
        if (n == N_CHECK || n == N_CHANGED) P(WP_INSTALL, WH_DEVICE, WK_SERIAL, "COM2");
        programs(WP_INSTALL);
        if (n == N_CHANGED) p->box = PB_CHANGED;
        if (n == N_PLAN) p->box = PB_PLAN;
        break;
    }
    if (n != N_PLAN) tell_plan();
}

static void result_state(unsigned n, struct pretend *p)
{
    p->mode = WZ_FINISH;
    p->data = &result;
    p->view.from_start = 1;
    switch (n) {
    case N_PLAIN:
        make_result(WT_INSTALL, WO_DONE, 0);
        R(WI_DONE, WH_DEVICE, WK_GAMEPAD, "");
        break;
    case N_PART:
        make_result(WT_INSTALL, WO_PART, 1);
        R(WI_DONE, WH_DEVICE, WK_PS2, "");
        R(WI_NOT, WH_DEVICE, WK_SCREEN, "")->cause = WC_NOT_FOUND;
        result.advice = WV_PLUG_RERUN;
        break;
    case N_HAND:
        make_result(WT_INSTALL, WO_BY_HAND, 1);
        R(WI_DONE, WH_DEVICE, WK_SCREEN, "");
        R(WI_NOT, WH_DEVICE, WK_SMBUS, "")->cause = WC_NOT_TAKEN;
        result.advice = WV_BY_HAND;
        result.restart_later = 1;
        break;
    case N_STILL:
        make_result(WT_INSTALL, WO_STILL_BUSY, 1);
        R(WI_NOT, WH_DEVICE, WK_SCREEN, "")->cause = WC_TIME;
        result.advice = WV_WAIT;
        result.restart_later = 1;
        break;
    case N_REFUSED:
        make_result(WT_INSTALL, WO_REFUSED, 1);
        R(WI_NOT, WH_DEVICE, WK_SCREEN, "")->cause = WC_NOT_ALLOWED;
        R(WI_DONE, WH_DEVICE, WK_PS2, "");
        R(WI_LEFT, WH_DEVICE, WK_SCREEN, "");
        result.advice = WV_ALLOW;
        break;
    case N_UNDONE:
        make_result(WT_INSTALL, WO_UNDONE, 0);
        R(WI_NOT, WH_DEVICE, WK_SCREEN, "")->cause = WC_ACCESS;
        result.advice = WV_LOG;
        break;
    case N_UNDOING:
        make_result(WT_INSTALL, WO_UNDOING, 1);
        R(WI_NOT, WH_DEVICE, WK_PS2, "")->cause = WC_FAILED;
        result.advice = WV_RESTART_RERUN;
        break;
    case N_REMOVED:
        make_result(WT_REMOVE, WO_DONE, 1);
        R(WI_GIVEN_BACK, WH_DEVICE, WK_PS2, "Windows");
        R(WI_REMOVED, WH_DEVICE, WK_SERIAL, "COM2");
        R(WI_REMOVED, WH_PROGRAMS, 0, "");
        R(WI_KEPT, WH_SETTINGS, 0, "");
        return;
    case N_REMOVE_PART:
        make_result(WT_REMOVE, WO_PART, 1);
        R(WI_REMOVED, WH_DEVICE, WK_SERIAL, "COM2");
        R(WI_NOT, WH_DEVICE, WK_SMBUS, "")->cause = WC_IN_USE;
        result.advice = WV_REMOVE_AGAIN;
        return;
    default:
        make_result(WT_INSTALL, WO_DONE, 1);
        R(WI_DONE, WH_DEVICE, WK_PS2, "");
        R(WI_DONE, WH_DEVICE, WK_SCREEN, "");
        break;
    }
    if (result.outcome != WO_DONE) return;
    R(WI_DONE, WH_PROGRAMS, 0, "");
    R(WI_DONE, WH_FOLDER, 0, "C:\\RDCHID");
    result.can_open = 1;
    result.open = !result.restart;
}

void pretend_make(unsigned n, struct pretend *p)
{
    zero(p, sizeof(*p));
    if (n >= N_POINTER) {
        pointer = (int)(n - N_POINTER);
        p->mode = WZ_POINTER;
        p->data = &pointer;
        return;
    }
    if (n >= N_STOP) {
        make_stop((int)(n - N_STOP));
        p->mode = WZ_STOP;
        p->data = &stop;
        return;
    }
    switch (n) {
    case N_START: case N_NEWER: case N_AGAIN: case N_OLDER: case N_CUT: case N_CUT_REMOVE: case N_CUT_UNDO:
        start_state(n, p);
        return;
    case N_BUSY:
        p->mode = WZ_SEARCH;
        p->asks = 1;
        break;
    case N_FOLDER: case N_BROWSE: case N_WRONG: case N_OTHERS:
        p->mode = WZ_FOLDER;
        p->data = &folder;
        make_folder(n == N_WRONG ? "D:\\Work" : n == N_FOLDER ? "C:\\RDCHID" : "D:\\Tools\\WinHID");
        p->view.folder_code = n == N_WRONG ? WD_HELD : n == N_OTHERS ? WD_SHARED : WD_GOOD;
        if (n == N_BROWSE) p->box = PB_BROWSE;
        break;
    case N_WORK: case N_ASKS: case N_TAKING: case N_REMOVING:
        p->mode = WZ_WORK_PAGE;
        p->view.from_start = 1;
        p->work.task = (BYTE)(n == N_REMOVING ? WT_REMOVE : WT_INSTALL);
        p->work.steps = n == N_REMOVING ? 1U << WZ_LOOK | 1U << WZ_BACK | 1U << WZ_FILES | 1U << WZ_DISK :
                        1U << WZ_LOOK | 1U << WZ_KEEP | 1U << WZ_COPY | 1U << WZ_DRIVERS | 1U << WZ_PROGRAMS | 1U << WZ_DISK;
        p->work.now = n == N_REMOVING ? WZ_BACK : n == N_TAKING ? WZ_UNDO : WZ_DRIVERS;
        p->work.failed = WZ_COPY;
        p->work.kind = n == N_TAKING ? -1 : n == N_REMOVING ? WK_PS2 : n == N_ASKS ? WK_GAMEPAD : WK_SCREEN;
        p->asks = n == N_ASKS;
        break;
    case N_CALIBRATE: p->mode = WZ_CALIBRATE; break;
    case N_CHECK: case N_CD: case N_WINWDM: case N_TEST: case N_MAKER: case N_SPARE: case N_BOTH: case N_ALL:
    case N_CHANGED: case N_PLAN: case N_UPDATE: case N_CHECK2: case N_NOTHING: case N_REPAIR: case N_BACK:
    case N_REMOVE: case N_REMOVE_SPARE: case N_PROGRAMS:
        plan_state(n, p);
        break;
    case N_DONE: case N_PLAIN: case N_PART: case N_HAND: case N_STILL: case N_REFUSED: case N_UNDONE:
    case N_UNDOING: case N_REMOVED: case N_REMOVE_PART:
        result_state(n, p);
        p->view.later = result.restart_later;
        break;
    default:
        device_state(n, p);
        break;
    }
    p->view.asks = (BYTE)p->asks;
    p->view.at = 45;
}

/* ---- the way through ---- */
static void work(int task, const BYTE *step, unsigned steps)
{
    unsigned i, k, all = 0;

    for (i = 0; i < steps; ++i) all |= 1U << step[i];
    wiz_work(task, all);
    for (i = 0; i < steps; ++i) {
        if (step[i] == WZ_DRIVERS || step[i] == WZ_BACK) {
            for (k = 0; k < devices.rows; ++k)
                if (task == WT_REMOVE || task == WT_REPAIR ? devices.row[k].was : devices.row[k].on) {
                    wiz_step(step[i], devices.row[k].kind, devices.row[k].twin);
                    if (devices.row[k].kind == WK_GAMEPAD) wiz_windows_asks(1);
                    Sleep(1500);
                    wiz_windows_asks(0);
                }
        } else {
            wiz_step(step[i], -1, 0);
            Sleep(900);
        }
    }
}

static void plan_now(int task)
{
    unsigned i;
    int others = task == WT_REMOVE ? WP_REMOVE : task == WT_CHANGE ? WP_STAYS : task == WT_REPAIR ? WP_AGAIN : WP_INSTALL;

    make_plan(task, WN_RESTART | WN_SILENT);
    for (i = 0; i < devices.rows; ++i) {
        const struct wiz_row *r = &devices.row[i];
        const char *port = r->kind == WK_SERIAL ? devices.port_name[devices.port] : "";

        if (task == WT_REMOVE || task == WT_REPAIR ? r->was : r->on || r->was)
            P(task == WT_REPAIR ? WP_AGAIN : task == WT_REMOVE || !r->on ? WP_REMOVE : r->was ? WP_STAYS : WP_INSTALL, WH_DEVICE, r->kind, port)->twin = r->twin;
    }
    plan.nothing = task == WT_CHANGE;
    for (i = 0; i < plan.items; ++i) plan.nothing = plan.nothing && plan.item[i].what == WP_STAYS;
    P(others, WH_PROGRAMS, 0, "");
    P(others, WH_FOLDER, 0, folder.path);
    tell_plan();
}

static void result_now(int task)
{
    unsigned i;

    make_result(task, WO_DONE, 1);
    for (i = 0; i < plan.items; ++i)
        if (plan.item[i].what != WP_STAYS)
            R(plan.item[i].what == WP_REMOVE ? WI_REMOVED : WI_DONE, plan.item[i].thing, plan.item[i].kind,
              plan.item[i].text)->twin = plan.item[i].twin;
    result.can_open = task != WT_REMOVE;
}

void pretend_run(const char *kind)
{
    static const BYTE install[] = { WZ_LOOK, WZ_KEEP, WZ_COPY, WZ_DRIVERS, WZ_PROGRAMS, WZ_DISK };
    static const BYTE remove[] = { WZ_LOOK, WZ_BACK, WZ_FILES, WZ_DISK };
    int again = kind[0] == 'a', at, said, task;
    struct pretend unused;

    wiz_look();
    Sleep(1200);
    zero(&unused, sizeof(unused));
    if (again) {
        start_state(N_AGAIN, &unused);
        device_state(N_CHOOSE2, &unused);
        devices.row[1].on = 0;
        devices.row[3].on = 1;
        ports(1);
        devices.port_chosen = port_chosen;
    } else {
        start_state(N_START, &unused);
        device_state(N_DEVICES, &unused);
    }
    make_folder("C:\\RDCHID");
    for (at = 0; ; ) {
        task = state.task;
        switch (at) {
        case 0: said = wiz_start(&state); break;
        case 1: said = task == WT_REMOVE || task == WT_REPAIR ? WA_NEXT : wiz_choose(&devices); break;
        case 2: said = again ? WA_NEXT : wiz_folder(&folder); break;
        default: plan_now(task); said = wiz_check(&plan); break;
        }
        if (said == WA_CANCEL || said == WA_ERROR) return;
        if (said == WA_LOOK) {
            wiz_look();
            Sleep(900);
        } else if (said == WA_BACK) {
            --at;
            if (at == 2 && again) --at;
            if (at == 1 && (task == WT_REMOVE || task == WT_REPAIR)) --at;
        } else if (at++ == 3)
            break;
    }
    work(task, task == WT_REMOVE ? remove : install, task == WT_REMOVE ? sizeof(remove) : sizeof(install));
    result_now(task);
    wiz_finish(&result);
}
