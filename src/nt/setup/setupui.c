/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "setupui.h"
#include "setupcore.h"
#include "infsetup.h"
#include "../../win32/setupwiz/setupwiz.h"

#define SETUP_TEXT 32768

struct dialog {
    char *text;
    int question;
    struct setup_choice *choice;
};

/* NT 3.1 has no lstrcpynA. */
void setup_ui_copy(char *to, const char *from, unsigned size)
{
    unsigned i;
    for (i = 0; i + 1 < size && from[i]; ++i)
        to[i] = from[i];
    to[i] = 0;
}

/* The controllers /serial= takes, in its order. */
static const char *const controllers[] = {
    "auto", "elo", "mtouch", "penmount", "egalax", "elo6b", "elo4b", "elo3b", "penmount6000",
    "penmount3000"
};
#define CONTROLLERS (sizeof(controllers) / sizeof(controllers[0]))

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

static void fill_lists(HWND dialog, const char *choice)
{
    char port[8], baud[10], controller[16], name[8];
    unsigned i, at = 0;
    pick_words(choice, port, baud, controller);
    for (i = 0; i < 4; ++i) {
        lstrcpyA(name, "COM1");
        name[3] = (char)('1' + i);
        SendDlgItemMessageA(dialog, IDC_SETUP_PORT, CB_ADDSTRING, 0, (LPARAM)name);
        if (!lstrcmpiA(name, port))
            at = i + 1;
    }
    /* A port given on the command line stays in the list. */
    if (!at) {
        SendDlgItemMessageA(dialog, IDC_SETUP_PORT, CB_ADDSTRING, 0, (LPARAM)port);
        at = 5;
    }
    SendDlgItemMessageA(dialog, IDC_SETUP_PORT, CB_SETCURSEL, at - 1, 0);
    for (i = 0; i < CONTROLLERS; ++i)
        SendDlgItemMessageA(dialog, IDC_SETUP_CONTROLLER, CB_ADDSTRING, 0,
                            (LPARAM)(i ? controllers[i] : "Automatic"));
    for (i = 0; i < CONTROLLERS && lstrcmpiA(controllers[i], controller); ++i)
        ;
    SendDlgItemMessageA(dialog, IDC_SETUP_CONTROLLER, CB_SETCURSEL, i < CONTROLLERS ? i : 0, 0);
}

/* The choice the lists now show, with the baud rate the old one had. 0 when
 * a list could not be read. */
static int read_lists(HWND dialog, struct setup_serial_pick *pick)
{
    char port[8], baud[10], controller[16], name[32];
    LRESULT p, c;
    p = SendDlgItemMessageA(dialog, IDC_SETUP_PORT, CB_GETCURSEL, 0, 0);
    c = SendDlgItemMessageA(dialog, IDC_SETUP_CONTROLLER, CB_GETCURSEL, 0, 0);
    if (p < 0 || c < 0 || c >= (LRESULT)CONTROLLERS)
        return 0;
    pick_words(pick->choice, port, baud, controller);
    /* A baud rate belongs to the controller it was given with. */
    if (lstrcmpiA(controller, controllers[c]))
        baud[0] = 0;
    if (SendDlgItemMessageA(dialog, IDC_SETUP_PORT, CB_GETLBTEXTLEN, p, 0) >= (LRESULT)sizeof(port) ||
        SendDlgItemMessageA(dialog, IDC_SETUP_PORT, CB_GETLBTEXT, p, (LPARAM)name) == CB_ERR)
        return 0;
    lstrcpyA(port, name);
    lstrcpyA(name, port);
    if (baud[0]) {
        lstrcatA(name, " ");
        lstrcatA(name, baud);
    }
    lstrcatA(name, " ");
    lstrcatA(name, controllers[c]);
    if (lstrlenA(name) >= (int)sizeof(pick->choice))
        return 0;
    lstrcpyA(pick->choice, name);
    return 1;
}

/* The component of each kind of row, on Windows NT 3.1 to 4.0. */
static const unsigned kind_component[DEVICE_KINDS] = {
    CMP_PS2, CMP_SMB, CMP_HIDI, CMP_PAD, CMP_TOUCHPAD, CMP_HOSTED
};

/* The ticks the page opened with. */
static unsigned char planned[SETUP_DEVICE_ROWS], planned_untried[SETUP_UNTRIED_ROWS];

static void hide(HWND dialog, int control)
{
    ShowWindow(GetDlgItem(dialog, control), SW_HIDE);
}

static void serial_lists_enable(HWND dialog)
{
    int on = IsDlgButtonChecked(dialog, IDC_SETUP_SERIAL) != 0;
    EnableWindow(GetDlgItem(dialog, IDC_SETUP_PORT), on);
    EnableWindow(GetDlgItem(dialog, IDC_SETUP_CONTROLLER), on);
}

/* The serial row, from the choice that was planned. */
static void devices_init(HWND dialog, void *context)
{
    struct setup_choice *choice = ((struct dialog *)context)->choice;

    {
        unsigned i;
        for (i = 0; choice->devices && i < choice->devices->count; ++i) {
            struct setup_device_row *row = &choice->devices->row[i];
            /* On NT 3.1 to 4.0 a part stays chosen whether its device is
             * there or not: an unticked row would be a removal. */
            if (!choice->screens)
                row->selected = (choice->selected & kind_component[row->kind]) != 0;
            planned[i] = row->selected != 0;
        }
        for (i = 0; (int)i < choice->untried_count; ++i)
            planned_untried[i] = choice->untried[i].on != 0;
    }
    if (!choice->serial) {
        hide(dialog, IDC_SETUP_SERIAL);
        hide(dialog, IDC_SETUP_PORT_LABEL);
        hide(dialog, IDC_SETUP_PORT);
        hide(dialog, IDC_SETUP_CONTROLLER_LABEL);
        hide(dialog, IDC_SETUP_CONTROLLER);
        return;
    }
    CheckDlgButton(dialog, IDC_SETUP_SERIAL, (choice->selected & CMP_SERIAL) != 0);
    EnableWindow(GetDlgItem(dialog, IDC_SETUP_SERIAL), (choice->usable & CMP_SERIAL) != 0);
    SendDlgItemMessageA(dialog, IDC_SETUP_PORT, CB_RESETCONTENT, 0, 0);
    SendDlgItemMessageA(dialog, IDC_SETUP_CONTROLLER, CB_RESETCONTENT, 0, 0);
    fill_lists(dialog, choice->serial->choice);
    serial_lists_enable(dialog);
}

static void devices_command(HWND dialog, int control, int code, void *context)
{
    (void)context;
    if (control == IDC_SETUP_SERIAL && code == BN_CLICKED)
        serial_lists_enable(dialog);
}

/* As much of the text as still fits. */
static void add(char *to, unsigned size, const char *from)
{
    unsigned used = (unsigned)lstrlenA(to);
    setup_ui_copy(to + used, from, size - used);
}

static void add_line(char *to, unsigned size, const char *from)
{
    if (!from[0])
        return;
    if (to[0])
        add(to, size, "\r\n");
    add(to, size, from);
}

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

/* The kind a row is headed with; Windows' own name goes below it. */
static const char *const kind_heading[DEVICE_KINDS] = {
    "PS/2 touch pad or mouse", "SMBus touch pad", "I2C touch pad, touch screen or keyboard", "USB game pad",
    "USB touch pad", "USB touch screen"
};

/* The hardware ID and the present driver. */
static void present_driver(const struct setup_device_row *device, char *to, unsigned size)
{
    short_id(to, size, device->hardware_id);
    if (!device->provider[0] && !device->driver[0])
        return;
    if (to[0])
        add(to, size, "  -  ");
    add(to, size, device->provider);
    if (device->provider[0] && device->driver[0])
        add(to, size, ", ");
    add(to, size, device->driver);
}

/* A device's own name: "&" is a letter in it, not a shortcut. */
static void device_name(char *to, unsigned size, const char *from)
{
    unsigned used = 0;

    while (*from && used + 2 < size) {
        if (*from == '&')
            to[used++] = '&';
        to[used++] = *from++;
    }
    to[used] = 0;
}

/* The rows of untried devices, after those there are. */
static unsigned untried_rows(const struct setup_choice *choice, struct setupwiz_row *rows,
                             unsigned n, unsigned most)
{
    int i;

    for (i = 0; n < most && i < choice->untried_count; ++i, ++n) {
        const struct setup_untried *u = &choice->untried[i];
        struct setupwiz_row *row = &rows[n];

        device_name(row->name, sizeof(row->name), u->label);
        setup_ui_copy(row->state, u->found > 0 ? "Found" : u->found ? "" : "Not found", sizeof(row->state));
        setup_ui_copy(row->detail, u->description, sizeof(row->detail));
        row->on = u->on != 0;
        row->enabled = u->usable;
    }
    return n;
}

/* Another row reads the same as this one: two devices of one model. Windows
 * 2000 to 7 alone tells the instance, which is what differs. */
static int has_twin(const struct setup_devices *devices, unsigned n)
{
    const struct setup_device_row *row = &devices->row[n];
    char shown[SETUP_DEVICE_ID], other[SETUP_DEVICE_ID];
    unsigned i;
    if (!row->found || !row->instance[0])
        return 0;
    /* As the page writes the IDs: without the revision. */
    short_id(shown, sizeof(shown), row->hardware_id);
    for (i = 0; i < devices->count; ++i)
        if (i != n && devices->row[i].found && devices->row[i].kind == row->kind &&
            !lstrcmpA(devices->row[i].name, row->name)) {
            short_id(other, sizeof(other), devices->row[i].hardware_id);
            if (!lstrcmpA(other, shown))
                return 1;
        }
    return 0;
}

static unsigned devices_rows(void *context, struct setupwiz_row *rows, unsigned most)
{
    const struct setup_choice *choice = ((const struct dialog *)context)->choice;
    unsigned n;

    if (!choice->devices)
        return 0;
    for (n = 0; n < most && n < choice->devices->count; ++n) {
        const struct setup_device_row *device = &choice->devices->row[n];
        struct setupwiz_row *row = &rows[n];
        unsigned bit = kind_component[device->kind];
        /* No early NT tells of an I2C device. */
        int blind = !choice->screens && device->kind == DEVICE_I2C;

        row->state[0] = 0;
        if (lstrcmpA(kind_heading[device->kind], device->name)) {
            static char ids[SETUP_DEVICE_ID + 2 * SETUP_DEVICE_TEXT + 8];

            device_name(row->name, sizeof(row->name), kind_heading[device->kind]);
            setup_ui_copy(row->detail, device->name, sizeof(row->detail));
            present_driver(device, ids, sizeof(ids));
            add_line(row->detail, sizeof(row->detail), ids);
        } else {
            device_name(row->name, sizeof(row->name), device->name);
            present_driver(device, row->detail, sizeof(row->detail));
        }
        if (has_twin(choice->devices, n))
            add_line(row->detail, sizeof(row->detail), device->instance);
        add_line(row->detail, sizeof(row->detail), device->reason);
        row->on = device->selected != 0;
        if (choice->screens) {
            setup_ui_copy(row->state, device->found ? "Found" : "Not found", sizeof(row->state));
            row->enabled = device->found && device->can_leave;
            if (device->windows_screen)
                add_line(row->detail, sizeof(row->detail),
                         "Windows itself serves these. Select this to use the RDC driver instead.");
            continue;
        }
        if (!blind && device->found)
            setup_ui_copy(row->state, "Found", sizeof(row->state));
        else if (!blind && (bit & (choice->absent | CMP_SMB)))
            setup_ui_copy(row->state, "Not found", sizeof(row->state));
        /* A part already chosen can be left out whether its device is there
         * or not. */
        row->enabled = (choice->usable & bit) &&
                       (blind || device->found || device->by_hand || row->on);
        if (blind)
            add_line(row->detail, sizeof(row->detail),
                     "Setup cannot detect these on this Windows. Select this if the computer has one.");
        else if (device->kind == DEVICE_USB_SCREEN)
            add_line(row->detail, sizeof(row->detail),
                     "USB devices need rdc-winwdm and rdc-usb-windows.");
    }
    return untried_rows(choice, rows, n, most);
}

static void devices_toggle(void *context, unsigned row, int on)
{
    struct setup_devices *devices = ((const struct dialog *)context)->choice->devices;

    if (!devices)
        return;
    if (row >= devices->count) {
        const struct setup_choice *choice = ((const struct dialog *)context)->choice;
        row -= devices->count;
        if ((int)row < choice->untried_count && choice->untried[row].usable)
            choice->untried[row].on = on;
        return;
    }
    devices->row[row].selected = on;
}

/* Writes what the page now says into the choice, with the parts that differ
 * from the planned one in clicked. */
static int devices_changed(HWND dialog, void *context)
{
    struct setup_choice *choice = ((struct dialog *)context)->choice;
    struct setup_serial_pick pick;
    unsigned selected = choice->selected, changed, i;
    int rows = 0;

    for (i = 0; choice->devices && i < choice->devices->count; ++i) {
        const struct setup_device_row *device = &choice->devices->row[i];
        unsigned bit = kind_component[device->kind];

        if ((device->selected != 0) == planned[i])
            continue;
        rows = 1;
        if (!choice->screens)
            selected = device->selected ? selected | bit : selected & ~bit;
    }
    if (choice->serial && (choice->usable & CMP_SERIAL)) {
        if (IsDlgButtonChecked(dialog, IDC_SETUP_SERIAL))
            selected |= CMP_SERIAL;
        else
            selected &= ~CMP_SERIAL;
    }
    changed = selected ^ choice->selected;
    if (choice->serial && (selected & CMP_SERIAL)) {
        pick = *choice->serial;
        if (read_lists(dialog, &pick) && lstrcmpiA(pick.choice, choice->serial->choice)) {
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
    for (i = 0; (int)i < choice->untried_count; ++i)
        rows |= (choice->untried[i].on != 0) != planned_untried[i];
    if (!changed && !rows)
        return 0;
    choice->selected = selected;
    choice->clicked = changed;
    return 1;
}

int setup_ui_asks;

enum setup_display setup_ui(char *text, int question, struct setup_choice *choice)
{
    static char summary[SETUP_TEXT];
    static struct dialog view;
    struct setupwiz_devices devices;
    struct setupwiz_request request;

    view.text = text;
    view.question = question;
    view.choice = choice;
    if (!wiz_summary_text(text, summary, sizeof(summary)))
        return DISPLAY_ERROR;
    devices.context = &view;
    devices.init = devices_init;
    devices.command = devices_command;
    devices.rows = devices_rows;
    devices.toggle = devices_toggle;
    devices.changed = devices_changed;
    devices.serial_box = IDC_SETUP_SERIAL;
    request.kind = choice ? SETUPWIZ_CHOOSE : question ? SETUPWIZ_ASK : SETUPWIZ_NOTE;
    request.title = SETUP_TITLE;
    request.text = summary;
    if (!setup_ui_asks) {
        request.install = question && wiz_install_question(summary);
    } else {
        request.install = question && setup_ui_asks == SETUP_ASKS_INSTALL;
        /* The button asks it then, not the text. */
        if (request.install)
            (void)wiz_install_question(summary);
    }
    request.question = question;
    request.can_back = 0;
    /* A question other than the installation's own (a removal, another
     * product's driver) keeps Cancel as its default. */
    request.default_cancel = 1;
    request.restart = 0;
    request.devices = choice ? &devices : NULL;
    switch (setupwiz_show(&request)) {
    case SETUPWIZ_OK:
        return DISPLAY_OK;
    case SETUPWIZ_CANCEL:
        /* Leaving the Devices page is leaving Setup, question or not. */
        return question || choice ? DISPLAY_CANCEL : DISPLAY_OK;
    case SETUPWIZ_CHANGE:
        return DISPLAY_CHANGED;
    }
    return DISPLAY_ERROR;
}

int setup_ui_finish(char *text, int restart)
{
    static char summary[SETUP_TEXT];
    struct setupwiz_request request;

    if (!wiz_summary_text(text, summary, sizeof(summary)))
        return -1;
    request.kind = SETUPWIZ_FINISH;
    request.title = SETUP_TITLE;
    request.text = summary;
    request.install = 0;
    request.question = 0;
    request.can_back = 0;
    request.default_cancel = 0;
    request.restart = restart;
    request.devices = NULL;
    switch (setupwiz_show(&request)) {
    case SETUPWIZ_RESTART:
        return 1;
    case SETUPWIZ_OK:
    case SETUPWIZ_CANCEL:
        return 0;
    }
    return -1;
}

void setup_ui_close(void)
{
    setupwiz_close();
}

void setup_ui_calibration_result(const char *message)
{
    MessageBoxA(setupwiz_window(), message, SETUP_TITLE, MB_OK | MB_SETFOREGROUND);
}

/* DLGPROC returns a pointer-sized value on 64-bit Windows only. */
#ifdef _WIN64
typedef INT_PTR dialog_result;
#else
typedef BOOL dialog_result;
#endif

static dialog_result CALLBACK calibration_offer(HWND dialog, UINT msg, WPARAM w, LPARAM l)
{
    (void)l;
    if (msg == WM_INITDIALOG) {
        setupwiz_icon(dialog);
        SetWindowTextA(dialog, SETUP_TITLE);
        return TRUE;
    }
    if (msg == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDC_SETUP_LATER)) {
        EndDialog(dialog, LOWORD(w) == IDOK ? 1 : 0);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(w) == IDCANCEL)) {
        EndDialog(dialog, -1);
        return TRUE;
    }
    return FALSE;
}

int setup_ui_calibration(void)
{
    return (int)DialogBoxParamA(GetModuleHandleA(NULL), MAKEINTRESOURCEA(IDD_SETUP_CALIBRATION),
                           setupwiz_window(), calibration_offer, 0);
}
