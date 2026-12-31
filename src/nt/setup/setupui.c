/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The Setups of NT 3.1 to 7 and the window (src/win32/setupwiz): its pages in
 * their order, and the engines' rows, plan and result as its data. */
#include <windows.h>
#include "setupui.h"
#include "infsetup.h"

/* The window paints from it until its next page. */
static struct wiz_devices devices;
static struct wiz_folder folder;
static struct wiz_stop stop;

static enum { AT_START, AT_DEVICES, AT_FOLDER, AT_CHECK } at;
static int window;                      /* 0 not tried, 1 there, -1 none */

static void zero(void *data, unsigned size)
{
    BYTE *b = data;
    while (size--)
        *b++ = 0;
}

static int window_there(void)
{
    if (!window) {
        window = wiz_open(SETUP_TITLE) ? 1 : -1;
        if (window > 0)
            wiz_look();
    }
    return window > 0;
}

int setup_ui_window(void)
{
    return window_there();
}

/* ---- the serial row ---- */

/* The words of "COMn [baud] [controller]". A missing controller is auto, and
 * a long choice of /serial= has "pm" for "penmount". */
static void pick_words(const char *choice, char *port, char *baud, char *controller)
{
    char *word[3];
    char text[sizeof(((struct setup_serial_pick *)0)->choice)];
    unsigned n = 0, i = 0;
    setup_ui_copy(text, choice, sizeof(text));
    while (text[i] && n < 3) {
        word[n++] = text + i;
        while (text[i] && text[i] != ' ')
            ++i;
        while (text[i] == ' ')
            text[i++] = 0;
    }
    setup_ui_copy(port, n ? word[0] : "COM1", 8);
    baud[0] = 0;
    lstrcpyA(controller, "auto");
    for (i = 1; i < n; ++i)
        if (word[i][0] >= '0' && word[i][0] <= '9')
            setup_ui_copy(baud, word[i], 10);
        else if ((word[i][0] | 32) == 'p' && (word[i][1] | 32) == 'm') {
            lstrcpyA(controller, "penmount");
            setup_ui_copy(controller + 8, word[i] + 2, 8);
        } else
            setup_ui_copy(controller, word[i], 16);
}

static void add_port(const char *name)
{
    unsigned i;
    for (i = 0; i < devices.ports; ++i)
        if (!lstrcmpiA(devices.port_name[i], name))
            return;
    if (devices.ports < WIZ_PORTS)
        setup_ui_copy(devices.port_name[devices.ports++], name, sizeof(devices.port_name[0]));
}

/* The ports Windows has now, and the chosen one also where it is away. */
static void fill_ports(const char *choice, int on)
{
    char port[8], baud[10], controller[16], name[96], value[16];
    DWORD index, type, chars, size;
    HKEY key;
    unsigned i;
    pick_words(choice, port, baud, controller);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        for (index = 0; ; ++index) {
            chars = sizeof(name);
            size = sizeof(value) - 1;
            if (RegEnumValueA(key, index, name, &chars, NULL, &type, (BYTE *)value, &size) != ERROR_SUCCESS)
                break;
            value[size] = 0;
            if (type == REG_SZ && (value[0] | 32) == 'c' && lstrlenA(value) < 8)
                add_port(value);
        }
        RegCloseKey(key);
    }
    if (on)
        add_port(port);
    for (i = 0; i < devices.ports; ++i)
        if (!lstrcmpiA(devices.port_name[i], port))
            devices.port = i;
    for (i = 0; i < wiz_controller_count(); ++i)
        if (!lstrcmpiA(wiz_controllers[i], controller))
            devices.controller = i;
    devices.port_state = (BYTE)(!devices.ports ? WQ_NONE : setup_view.serial_bad ? WQ_CLOSED : WQ_GOOD);
}

/* The engine looks at the port when the plan is made. */
static void port_chosen(struct wiz_devices *d)
{
    d->port_state = (BYTE)(d->ports ? WQ_GOOD : WQ_NONE);
}

/* The choice the row now shows, with the baud rate the old one had. */
static int read_serial(struct setup_serial_pick *pick)
{
    char port[8], baud[10], controller[16], name[48];
    if (devices.port >= devices.ports || devices.controller >= wiz_controller_count())
        return 0;
    pick_words(pick->choice, port, baud, controller);
    /* A baud rate belongs to the controller it was given with. */
    if (lstrcmpiA(controller, wiz_controllers[devices.controller]))
        baud[0] = 0;
    lstrcpyA(name, devices.port_name[devices.port]);
    if (baud[0]) {
        lstrcatA(name, " ");
        lstrcatA(name, baud);
    }
    lstrcatA(name, " ");
    lstrcatA(name, wiz_controllers[devices.controller]);
    if (lstrlenA(name) >= (int)sizeof(pick->choice))
        return 0;
    lstrcpyA(pick->choice, name);
    return 1;
}

/* ---- the devices ---- */

/* A hardware ID as it is commonly written: in capitals, without the
 * revision. */
static void short_id(char *to, unsigned size, const char *from)
{
    unsigned used = 0, i;

    while (*from && used + 1 < size) {
        static const char revision[] = "&REV_";

        for (i = 0; revision[i] && (from[i] & ~((from[i] >= 'a' && from[i] <= 'z') ? 32 : 0)) == revision[i]; ++i)
            ;
        if (!revision[i]) {
            for (from += i; *from && *from != '&' && *from != '\\'; ++from)
                ;
            continue;
        }
        to[used++] = *from >= 'a' && *from <= 'z' ? (char)(*from - 32) : *from;
        ++from;
    }
    to[used] = 0;
}

static int begins(const char *text, const char *with)
{
    while (*with)
        if ((*text++ | 32) != (*with++ | 32))
            return 0;
    return 1;
}

static int untried_kind(const struct setup_untried *u)
{
    return begins(u->label, "Apple") ? WK_APPLE : begins(u->label, "ELAN") ? WK_ELAN : WK_PANELS;
}

static void device_row(struct wiz_row *row, const struct setup_device_row *device, const struct setup_choice *choice)
{
    unsigned bit = setup_kind_component[device->kind];
    /* No early NT tells of an I2C device. */
    int blind = !choice->screens && device->kind == DEVICE_I2C;
    int ours = begins(device->provider, "RDC WinHID");

    row->kind = (BYTE)setup_view_kind(device->kind);
    row->keyboard = (BYTE)(!choice->screens && device->kind == DEVICE_PS2);
    row->on = (BYTE)(device->selected != 0);
    row->was = (BYTE)(choice->screens ? ours : (choice->recorded & bit) != 0);
    row->count = (WORD)(device->found ? 1 : 0);
    setup_ui_copy(row->name, device->name, sizeof(row->name));
    short_id(row->id, sizeof(row->id), device->hardware_id);
    setup_ui_copy(row->place, device->instance, sizeof(row->place));
    setup_ui_copy(row->maker, ours ? "" : device->provider, sizeof(row->maker));
    setup_ui_copy(row->driver, device->driver, sizeof(row->driver));
    setup_ui_copy(row->why, device->reason, sizeof(row->why));
    row->found = (BYTE)(blind ? WF_BLIND : device->found ? WF_FOUND : device->by_hand ? WF_BLIND : WF_MISSING);
    row->server = (BYTE)(row->was ? device->found || blind || !choice->screens ? WS_OURS : WS_OURS_AWAY :
                         !device->found ? WS_UNKNOWN :
                         !device->provider[0] && !device->driver[0] ? WS_NONE :
                         begins(device->provider, "Microsoft") || begins(device->provider, "Windows") ? WS_WINDOWS :
                         device->provider[0] ? WS_MAKER : WS_UNKNOWN);
    if (choice->screens) {
        row->locked = (BYTE)!(device->found && device->can_leave);
        if (device->windows_screen) {
            row->apart = 1;
            row->server = WS_WINDOWS;
            row->reason = WR_TICK_YOURSELF;
        } else if (row->locked && row->was)
            row->reason = WR_INSTALLED;
        else if (row->locked && device->found)
            row->reason = (BYTE)(row->server == WS_WINDOWS ? WR_WINDOWS : WR_MAKER);
        return;
    }
    /* A part already chosen can be left out whether its device is there or
     * not. */
    row->locked = (BYTE)!((choice->usable & bit) &&
                          (blind || device->found || device->by_hand || row->on));
    if (device->by_hand && !device->found)
        row->reason = WR_LOOK_HARDER;
    if (row->locked && (bit & SETUP_HOSTED_COMPONENTS) && !(choice->usable & bit))
        row->reason = (BYTE)setup_view.hosted_reason;
    else if (row->locked && device->found && device->kind == DEVICE_PS2)
        row->reason = WR_NOT_STOCK;
    else if (row->locked && device->found)
        row->reason = WR_MAKER;
}

/* Two rows of one kind are told apart by a number. */
static void number_twins(void)
{
    unsigned i, j;
    for (i = 0; i < devices.rows; ++i) {
        unsigned before = 0, all = 0;
        for (j = 0; j < devices.rows; ++j)
            if (devices.row[j].kind == devices.row[i].kind && devices.row[j].found == WF_FOUND) {
                ++all;
                before += j < i;
            }
        if (all > 1 && devices.row[i].found == WF_FOUND)
            devices.row[i].twin = (BYTE)(before + 1);
    }
}

static void fill_devices(const struct setup_choice *choice)
{
    unsigned i;
    int n, on = (choice->selected & CMP_SERIAL) != 0;
    zero(&devices, sizeof(devices));
    devices.port_chosen = port_chosen;
    for (i = 0; choice->devices && i < choice->devices->count && devices.rows < WIZ_ROWS - 1; ++i) {
        struct setup_device_row *device = &choice->devices->row[i];
        /* On NT 3.1 to 4.0 a part stays chosen whether its device is there or
         * not: an unticked row would be a removal. */
        if (!choice->screens)
            device->selected = (choice->selected & setup_kind_component[device->kind]) != 0;
        device_row(&devices.row[devices.rows++], device, choice);
    }
    for (n = 0; n < choice->untried_count && devices.rows < WIZ_ROWS - 1; ++n) {
        const struct setup_untried *u = &choice->untried[n];
        struct wiz_row *row = &devices.row[devices.rows++];
        row->kind = (BYTE)untried_kind(u);
        row->found = (BYTE)(u->found > 0 ? WF_FOUND : u->found ? WF_BLIND : WF_MISSING);
        row->on = (BYTE)(u->on != 0);
        row->locked = (BYTE)!u->usable;
        row->was = (BYTE)(u->on && !u->usable);
        row->server = (BYTE)(row->was ? WS_OURS : WS_UNKNOWN);
        row->reason = (BYTE)(row->was ? WR_INSTALLED : row->kind == WK_ELAN && u->found > 0 && !u->usable ? WR_I2C_FIRST :
                             row->kind == WK_ELAN && u->usable ? WR_ELAN_RESTART : WR_NONE);
    }
    /* Installed, not plugged in: nothing to choose. */
    for (i = 0; i < setup_view.away_count && devices.rows < WIZ_ROWS - 1; ++i) {
        struct wiz_row *row = &devices.row[devices.rows++];
        row->kind = setup_view.away[i].kind;
        row->on = row->locked = row->was = 1;
        row->server = WS_OURS_AWAY;
        row->reason = WR_AWAY;
        setup_ui_copy(row->name, setup_view.away[i].name, sizeof(row->name));
    }
    number_twins();
    if (choice->serial) {
        struct wiz_row *row = &devices.row[devices.rows++];
        row->kind = WK_SERIAL;
        row->found = WF_BLIND;
        row->on = (BYTE)on;
        row->locked = (BYTE)!(choice->usable & CMP_SERIAL);
        row->was = (BYTE)((choice->recorded & CMP_SERIAL) != 0);
        fill_ports(choice->serial->choice, on);
    }
}

/* Writes what the page now says into the choice, with the parts that differ
 * from the planned one in clicked. */
static int devices_changed(struct setup_choice *choice)
{
    unsigned selected = choice->selected, changed, i, n = 0;
    int rows = 0;

    for (i = 0; choice->devices && i < choice->devices->count && n < WIZ_ROWS - 1; ++i, ++n) {
        struct setup_device_row *device = &choice->devices->row[i];
        unsigned bit = setup_kind_component[device->kind];
        int on = devices.row[n].on != 0;

        if (devices.row[n].locked || (device->selected != 0) == on)
            continue;
        rows = 1;
        device->selected = on;
        if (!choice->screens)
            selected = on ? selected | bit : selected & ~bit;
    }
    for (i = 0; (int)i < choice->untried_count && n < WIZ_ROWS - 1; ++i, ++n)
        if (choice->untried[i].usable && (choice->untried[i].on != 0) != (devices.row[n].on != 0)) {
            choice->untried[i].on = devices.row[n].on != 0;
            rows = 1;
        }
    n = devices.rows - 1;               /* the serial row is the last */
    if (choice->serial && (choice->usable & CMP_SERIAL)) {
        if (devices.row[n].on)
            selected |= CMP_SERIAL;
        else
            selected &= ~CMP_SERIAL;
    }
    changed = selected ^ choice->selected;
    if (choice->serial && (selected & CMP_SERIAL)) {
        struct setup_serial_pick pick = *choice->serial;
        if (read_serial(&pick) && lstrcmpiA(pick.choice, choice->serial->choice)) {
            /* A list that only writes the same choice out is no change. */
            char port[2][8], baud[2][10], controller[2][16];
            pick_words(pick.choice, port[0], baud[0], controller[0]);
            pick_words(choice->serial->choice, port[1], baud[1], controller[1]);
            if (lstrcmpiA(port[0], port[1]) || lstrcmpiA(controller[0], controller[1])) {
                *choice->serial = pick;
                changed |= CMP_SERIAL;
            }
        }
    }
    if (!changed && !rows)
        return 0;
    choice->selected = selected;
    choice->clicked = changed;
    return 1;
}

/* ---- the folder ---- */

static int judge(struct wiz_folder *f, const char *path)
{
#ifdef SETUP_PROVIDER_ENTRY
    (void)f;
    (void)path;
    return WD_UNREAD;
#else
    /* The first codes are the same in both (record 0050). */
    enum setup_folder_code code = real_folder_take(f->context, path, f->risk);
    return code <= FOLDER_SHARED ? (int)code : WD_UNREAD;
#endif
}

static void fill_folder(void)
{
    struct real_system *r = setup_view.system;
    zero(&folder, sizeof(folder));
#ifndef SETUP_PROVIDER_ENTRY
    folder.context = r;
    folder.judge = judge;
    setup_ui_copy(folder.path, r->install_dir, sizeof(folder.path));
    real_folder_default(r, folder.suggested);
#else
    (void)r;
    (void)judge;
#endif
}

/* ---- the pages ---- */

static enum setup_display check(int back)
{
    int answer;
    setup_view.plan.task = (BYTE)setup_view.task;
    setup_view.plan.can_back = (BYTE)back;
    answer = wiz_check(&setup_view.plan);
    /* "Nothing to change" was read and closed. */
    if (setup_view.plan.nothing && answer != WA_BACK && answer != WA_ERROR)
        setup_view.told = 1;
    return answer == WA_NEXT ? DISPLAY_OK : answer == WA_BACK && back ? DISPLAY_BACK :
           answer == WA_ERROR ? DISPLAY_ERROR : DISPLAY_CANCEL;
}

static int with_devices(void)
{
    return setup_view.task == WT_INSTALL || setup_view.task == WT_CHANGE;
}

static enum setup_display pages(struct setup_choice *choice)
{
    int answer;
    enum setup_display shown;
    if (at == AT_START && !setup_view.start)
        at = AT_DEVICES;
    if (setup_view.serial_bad && at == AT_CHECK && with_devices())
        at = AT_DEVICES;
    for (;;) switch (at) {
    case AT_START:
        answer = wiz_start(&setup_view.state);
        if (answer != WA_NEXT)
            return answer == WA_ERROR ? DISPLAY_ERROR : DISPLAY_CANCEL;
        setup_view.task = setup_view.state.task;
        if (setup_view.task != WT_INSTALL && setup_view.task != WT_CHANGE) {
            at = AT_CHECK;
            return DISPLAY_TASK;
        }
        at = AT_DEVICES;
        break;
    case AT_DEVICES:
        fill_devices(choice);
        answer = wiz_choose(&devices);
        if (answer == WA_BACK && setup_view.start) {
            at = AT_START;
            break;
        }
        if (answer != WA_NEXT && answer != WA_LOOK)
            return answer == WA_ERROR ? DISPLAY_ERROR : DISPLAY_CANCEL;
        choice->clicked = 0;
        shown = devices_changed(choice) ? DISPLAY_CHANGED : DISPLAY_OK;
        if (answer == WA_LOOK) {
            wiz_look();
            return DISPLAY_CHANGED;
        }
        at = setup_view.first && setup_view.system ? AT_FOLDER : AT_CHECK;
        if (shown == DISPLAY_CHANGED)
            return shown;
        break;
    case AT_FOLDER:
        fill_folder();
        answer = wiz_folder(&folder);
        if (answer == WA_BACK) {
            at = AT_DEVICES;
            break;
        }
        if (answer != WA_NEXT)
            return answer == WA_ERROR ? DISPLAY_ERROR : DISPLAY_CANCEL;
        at = AT_CHECK;
        choice->clicked = 0;
        return DISPLAY_CHANGED;         /* the plan names it */
    case AT_CHECK:
        shown = check(setup_view.start || with_devices());
        if (shown != DISPLAY_BACK)
            return shown;
        if (!choice->screens && !with_devices()) {
            /* The plan of the other task goes with its page. */
            at = AT_START;
            return shown;
        }
        at = !with_devices() ? AT_START : setup_view.first && setup_view.system ? AT_FOLDER : AT_DEVICES;
        break;
    }
}

static int box(const char *text, UINT kind)
{
    return MessageBoxA(NULL, text, SETUP_TITLE, kind | MB_SETFOREGROUND);
}

enum setup_display setup_ui(char *text, int question, struct setup_choice *choice)
{
    enum setup_display shown;
    if (!window_there()) {
        int answer = box(text, question ? MB_YESNO | MB_ICONQUESTION : MB_OK | MB_ICONINFORMATION);
        return !answer ? DISPLAY_ERROR : answer == IDNO ? DISPLAY_CANCEL : DISPLAY_OK;
    }
    if (setup_view.afresh) {
        setup_view.afresh = 0;
        at = AT_START;
    }
    if (choice) {
        setup_view.plan.details = text;
        return pages(choice);
    }
    setup_view.plan.details = text;
    if (!question) {
        zero(&stop, sizeof(stop));
        stop.code = WX_TEXT;
        stop.text = text;
        return wiz_stop(&stop) == WA_ERROR ? DISPLAY_ERROR : DISPLAY_OK;
    }
    if (at == AT_START && setup_view.start) {
        /* A recorded change: it has no page of devices. */
        int answer = wiz_start(&setup_view.state);
        if (answer != WA_NEXT)
            return answer == WA_ERROR ? DISPLAY_ERROR : DISPLAY_CANCEL;
        setup_view.task = setup_view.state.task;
        at = AT_CHECK;
        return DISPLAY_TASK;
    }
    shown = check(setup_view.start);
    if (shown == DISPLAY_BACK)
        at = AT_START;
    return shown;
}

void setup_ui_work(unsigned steps)
{
    if (window > 0)
        wiz_work(setup_view.task, steps);
}

void setup_ui_step(int step, int kind)
{
    if (window > 0)
        wiz_step(step, kind, 0);
}

void setup_ui_asks(int on)
{
    if (window > 0)
        wiz_windows_asks(on);
}

/* ---- the end ---- */

static int stop_code(enum setup_reason reason)
{
    if (setup_view.stop)
        return setup_view.stop - 1;
    switch (reason) {
    case REASON_FAMILY: return WX_WINDOWS;
    case REASON_ACCESS: return WX_RIGHTS;
    case REASON_SOURCE: return WX_PACKAGE;
    case REASON_CONCURRENT: return WX_OTHER_SETUP;
    case REASON_RECORD: return WX_UNREADABLE;
    case REASON_PENDING: case REASON_LOADED: return WX_RESTART;
    case REASON_OLD_PLATFORM_INPUT: return WX_OLD_INPUT;
    case REASON_PLATFORM_PORT: case REASON_PLATFORM_BUS: case REASON_CLASS: return WX_OTHER_DRIVER;
    case REASON_STALE: return WX_CHANGING;
    case REASON_REQUEST: return WX_OPTIONS;
    default: return WX_TEXT;
    }
}

static int stopped(char *text, enum setup_reason reason, const char *log)
{
    int answer;
    zero(&stop, sizeof(stop));
    stop.code = (BYTE)stop_code(reason);
    stop.text = text;
    stop.restart = (BYTE)(stop.code == WX_RESTART);
    stop.again = (BYTE)(setup_view.can_retry && (stop.code == WX_OTHER_SETUP || stop.code == WX_CHANGING ||
                                                 stop.code == WX_IN_USE));
    stop.changed = (BYTE)!setup_view.nothing_changed;
    stop.log = (BYTE)(log && log[0]);
    if (stop.log)
        setup_ui_copy(stop.log_path, log, sizeof(stop.log_path));
    if (setup_view.folder_code) {
        stop.code = (BYTE)(setup_view.folder_code == FOLDER_MOVE ? WX_FOLDER_MOVE :
                           setup_view.folder_code == FOLDER_GONE ? WX_FOLDER_GONE : WX_FOLDER);
        stop.folder = (BYTE)(setup_view.folder_code <= FOLDER_SHARED ? setup_view.folder_code : WD_GOOD);
        setup_ui_copy(stop.a, setup_view.state.folder, sizeof(stop.a));
    }
    if (stop.code == WX_NEWER) {
        setup_ui_copy(stop.a, setup_view.state.version, sizeof(stop.a));
        setup_ui_copy(stop.b, RDCH_PRODUCT_VERSION, sizeof(stop.b));
    }
    answer = wiz_stop(&stop);
    return answer == WA_ERROR ? -1 : answer == WA_RESTART ? 1 : answer == WA_RETRY ? 2 : 0;
}

static int failed_kind(const struct wiz_result *r, unsigned known, const struct wiz_item *of)
{
    unsigned i;
    for (i = 0; i < known; ++i)
        if (r->item[i].thing == of->thing && r->item[i].kind == of->kind)
            return 1;
    return 0;
}

int setup_ui_finish(char *text, enum setup_exit code, enum setup_reason reason, int restart, const char *log)
{
    struct wiz_result *r = &setup_view.result;
    unsigned i, known = r->items;
    int answer, ended = code == EXIT_DONE || code == EXIT_RESTART || setup_view.undone == 1;

    if (setup_view.told)
        return 0;
    if (!window_there()) {
        if (!box(text, MB_OK | MB_ICONINFORMATION))
            return -1;
        return restart && box("Restart Windows now?", MB_YESNO | MB_ICONQUESTION) == IDYES;
    }
    if (code == EXIT_REFUSED || code == EXIT_OWNER) {
        /* The user closed the window and knows. */
        if (reason == REASON_CANCELLED && !setup_view.refused)
            return 0;
        if (!setup_view.refused)
            return stopped(text, reason, log);
    }
    r->task = (BYTE)setup_view.task;
    r->code = (BYTE)code;
    r->reason = (BYTE)reason;
    r->restart = (BYTE)(restart != 0);
    /* An undo that was asked for did change something: it took it back. */
    r->nothing_changed = (BYTE)(!ended && setup_view.nothing_changed && !setup_view.undone);
    r->outcome = (BYTE)(setup_view.refused ? WO_REFUSED : ended ? setup_view.rerun ? WO_PART : WO_DONE :
                        code == EXIT_PENDING ? WO_PART :
                        setup_view.nothing_changed ? WO_UNDONE : reason == REASON_RECOVERY ? WO_UNDOING : WO_FAILED);
    r->advice = (BYTE)(setup_view.refused ? WV_ALLOW : ended ? setup_view.rerun ? WV_RESTART_RERUN : WV_NONE :
                       setup_view.task == WT_REMOVE ? WV_REMOVE_AGAIN : restart ? WV_RESTART_RERUN : WV_RERUN);
    r->test_mode = (BYTE)(ended && (setup_view.plan.notes & WN_TEST_MODE) != 0);
    r->no_log = (BYTE)!(log && log[0]);
    if (!r->no_log)
        setup_ui_copy(r->log, log, sizeof(r->log));
    if (setup_view.system)
        setup_ui_copy(r->folder, setup_view.system->install_dir, sizeof(r->folder));
    if (ended || code == EXIT_PENDING)
        for (i = 0; i < setup_view.plan.items; ++i) {
            const struct wiz_item *p = &setup_view.plan.item[i];
            struct wiz_item *n;
            int what = p->what == WP_INSTALL || p->what == WP_AGAIN ? WI_DONE :
                       p->what == WP_REMOVE ? p->thing == WH_DEVICE ? WI_GIVEN_BACK : WI_REMOVED : -1;
            if (what < 0 || failed_kind(r, known, p))
                continue;
            n = setup_view_item(r->item, &r->items, &r->omitted, what, p->thing, p->kind);
            if (!n)
                break;
            n->twin = p->twin;
            setup_ui_copy(n->text, p->text, sizeof(n->text));
        }
    r->more = ended ? NULL : text;
    answer = wiz_finish(r);
    return answer == WA_ERROR ? -1 : answer == WA_RESTART && restart ? 1 : 0;
}

void setup_ui_close(void)
{
    if (window > 0)
        wiz_close();
    window = 0;
    at = AT_START;
}

void setup_ui_calibration_result(const char *message)
{
    MessageBoxA(window > 0 ? wiz_window() : NULL, message, SETUP_TITLE, MB_OK | MB_SETFOREGROUND);
}

/* 1 now, 0 later, -1 on a failure. */
int setup_ui_calibration(void)
{
    int answer;
    if (!window_there())
        return 0;
    answer = wiz_calibrate();
    return answer == WA_NEXT ? 1 : answer == WA_ERROR ? -1 : 0;
}
