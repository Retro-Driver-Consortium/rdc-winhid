/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The touch pad page: plain controls in an ordinary window, for every system
 * the program runs on. */
#include "padpage.h"
#include "rdchver.h"
#include <shellapi.h>
#include "facecolor.h"

#define ID_APPLY 200
#define ID_DEFAULTS 201
#define ID_ELEVATE 202
#define ID_DEVICE 203
#define ID_FIELD 210
#define ID_UNSET 240            /* a stick slider's Reset button: + its field */

/* The common trackbar (commctrl.h), which is asked for by name: a system
 * without it has the plain scroll bar control instead. */
#define TRACKBAR_CLASS_NAME "msctls_trackbar32"
#define TRACK_GETPOS (WM_USER + 0)
#define TRACK_SETPOS (WM_USER + 5)
#define TRACK_SETRANGE (WM_USER + 6)
#define TRACK_SETPAGESIZE (WM_USER + 21)
#define TRACK_NOTICKS 0x0010

#define PAGE_WIDTH 620
/* With caption and frame below 440 pixels: a 480 line screen less a tall
 * taskbar. */
#define PAGE_HEIGHT 388
#define PAGE_TITLE "RDC WinHID Touch Pad " RDCH_PRODUCT_VERSION
#define COLUMN_TOP 62
#define ROW 23
#define STICK_X 320

HWND padpage_window;

static const char page_class[] = "RdcHidPad";
static struct padpage_setup page;
static HINSTANCE instance;
static struct padset_values loaded;
static HWND pick, control_of[PADSET_FIELDS], label_of[PADSET_FIELDS];
/* A slider's words at its ends, the value beside it and, for a stick value,
 * the button that unsets it. */
static HWND low_of[PADSET_FIELDS], high_of[PADSET_FIELDS], number_of[PADSET_FIELDS],
            unset_of[PADSET_FIELDS];
/* What a slider stands for, which may be between two of its positions, and
 * where its thumb was put. */
static DWORD slider_value[PADSET_FIELDS];
static int thumb_at[PADSET_FIELDS];
static int no_trackbar;         /* the test's: as on a system without one */
static int no_stock_font;       /* the test's: as on NT 3.x */
static HFONT page_font, own_font;
static HMODULE common;          /* comctl32.dll, loaded once and kept */
/* The widths of the slider rows' parts in the page's font: [0] the touch
 * pad's column, [1] the stick's. */
static int label_wide[2], low_wide[2], high_wide[2], number_wide[2], unset_wide;
static HWND pad_title, stick_title, effect_note, rights_note;
static HWND ok_button, apply_button, defaults_button, elevate_button;
static HWND page_focus;
static int current, defaulted, writable;

/* The controls in tab order, the touch pad's and then the TrackPoint's. A
 * label carries the Alt letter of the control that follows it. */
enum kind { CHECK, LIST, SLIDER };
static const struct {
    unsigned char field, kind;
    const char *text;
} layout[PADSET_FIELDS] = {
    { PADSET_TAP, CHECK, "Tap to &click" },
    { PADSET_TAPDRAG, CHECK, "Tap and &drag" },
    { PADSET_TWORIGHT, CHECK, "Tw&o-finger tap: right-click" },
    { PADSET_CORNERRIGHT, CHECK, "Press &bottom right corner: right-click" },
    { PADSET_DRAGLOCK, CHECK, "Drag &lock" },
    { PADSET_PINCH, CHECK, "Pinch to &zoom" },
    { PADSET_SWIPE, CHECK, "Three-finger s&wipe: back and forward" },
    { PADSET_SCROLL, LIST, "&Two-finger scrolling:" },
    { PADSET_EDGE, LIST, "Ed&ge scrolling:" },
    { PADSET_SPEED, SLIDER, "&Pointer speed:" },
    { PADSET_SCROLLSPEED, SLIDER, "Sc&roll speed:" },
    { PADSET_ACCEL, CHECK, "Pointer acceleratio&n" },
    { PADSET_MIDDLE, CHECK, "&Middle button scrolls" },
    { PADSET_SENSITIVITY, SLIDER, "S&ensitivity:" },
    { PADSET_STICKSPEED, SLIDER, "Speed (&IBM):" }
};

static HWND make(HWND parent, const char *kind, const char *text, DWORD style,
                 int x, int y, int width, int height, unsigned id)
{
    HWND w = CreateWindowExA(0, kind, text, WS_CHILD | WS_VISIBLE | style,
                             x, y, width, height, parent, (HMENU)id, instance, NULL);
    if (w) SendMessageA(w, WM_SETFONT, (WPARAM)page_font, 0);
    return w;
}

/* The stored value of each line of the two lists. RDCHID has no "On" for
 * edge scrolling. */
static unsigned choices(unsigned field, DWORD *values, const char **names)
{
    static const char *const scroll[] = { "Off", "Natural", "Traditional" };
    static const char *const edge[] = { "Off", "On", "Automatic" };
    unsigned i, count = 0;

    for (i = 0; i < 3; ++i) {
        if (field == PADSET_EDGE && i == 1 && page.device[current].place == PADSET_RDCHID)
            continue;
        values[count] = i;
        names[count++] = field == PADSET_SCROLL ? scroll[i] : edge[i];
    }
    return count;
}

/* Not every Windows has its scroll bar control say that it takes the arrow
 * keys, and without that the window's message loop moves the focus with them. */
static WNDPROC bar_proc;

static LRESULT CALLBACK bar_keys(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    LRESULT answer = CallWindowProcA(bar_proc, w, m, wp, lp);

    return m == WM_GETDLGCODE ? answer | DLGC_WANTARROWS : answer;
}

/* NT 3.5's trackbar paints a white ground, whatever its parent answers. */
static int trackbar_usable(DWORD version)
{
    return (version & 0x80000000UL) || LOBYTE(LOWORD(version)) != 3 ||
           HIBYTE(LOWORD(version)) >= 51;
}

/* A slider: the common trackbar where the system has it (InitCommonControls
 * registers it), else a scroll bar, which the arrow, page, Home and End keys
 * move too. */
static HWND make_slider(HWND parent, unsigned field)
{
    typedef void (WINAPI *init_fn)(void);
    init_fn init;
    HWND w = NULL;
    int steps = padmodel_steps(field);

    int usable = !no_trackbar && trackbar_usable(GetVersion());

    if (!common && usable) common = LoadLibraryA("comctl32.dll");
    init = common && usable ? (init_fn)GetProcAddress(common, "InitCommonControls") : NULL;
    if (init) {
        init();
        w = make(parent, TRACKBAR_CLASS_NAME, "", WS_TABSTOP | TRACK_NOTICKS,
                 0, COLUMN_TOP, 90, 22, ID_FIELD + field);
    }
    if (w) {
        SendMessageA(w, TRACK_SETRANGE, FALSE, MAKELPARAM(0, steps));
        SendMessageA(w, TRACK_SETPAGESIZE, 0, steps / 12);
    } else {
        w = make(parent, "SCROLLBAR", "", WS_TABSTOP | SBS_HORZ, 0, COLUMN_TOP, 90, 18,
                 ID_FIELD + field);
        if (w) {
            /* One class, one procedure for all: a failure must not take it from the others. */
            WNDPROC own = (WNDPROC)SetWindowLongA(w, GWL_WNDPROC, (LONG)bar_keys);

            if (own) bar_proc = own;
        }
        SetScrollRange(w, SB_CTL, 0, steps, FALSE);
    }
    return w;
}

static int is_trackbar(HWND w)
{
    char name[32];

    return GetClassNameA(w, name, sizeof(name)) && !lstrcmpiA(name, TRACKBAR_CLASS_NAME);
}

static void show_number(unsigned field)
{
    DWORD value = slider_value[field];
    char text[16];

    if (value == PADSET_UNSET) lstrcpyA(text, "Default");
    else wsprintfA(text, (PADSET_BIT(field) & PADSET_PAD_FIELDS) ? "%lu%%" : "%lu", value);
    SetWindowTextA(number_of[field], text);
}

static void set_slider(unsigned field, DWORD value)
{
    struct padset_values power_on;
    int position;

    /* A stick value that is not set stands where the stick starts. */
    padset_defaults(&power_on);
    position = padmodel_position(field, value == PADSET_UNSET ? power_on.value[field] : value);
    slider_value[field] = value;
    thumb_at[field] = position;
    if (is_trackbar(control_of[field]))
        SendMessageA(control_of[field], TRACK_SETPOS, TRUE, position);
    else
        SetScrollPos(control_of[field], SB_CTL, position, TRUE);
    show_number(field);
}

/* WM_HSCROLL: a trackbar has moved its thumb, a scroll bar asks for it. */
static void scrolled(HWND w, WPARAM wp)
{
    unsigned field;
    int position, steps;

    for (field = 0; field < PADSET_FIELDS && control_of[field] != w; ++field) {}
    if (!w || field == PADSET_FIELDS || !number_of[field]) return;
    steps = padmodel_steps(field);
    if (is_trackbar(w))
        position = (int)SendMessageA(w, TRACK_GETPOS, 0, 0);
    else {
        position = GetScrollPos(w, SB_CTL);
        switch (LOWORD(wp)) {
        case SB_LINELEFT: --position; break;
        case SB_LINERIGHT: ++position; break;
        case SB_PAGELEFT: position -= steps / 12; break;
        case SB_PAGERIGHT: position += steps / 12; break;
        case SB_LEFT: position = 0; break;
        case SB_RIGHT: position = steps; break;
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK: position = (short)HIWORD(wp); break;
        default: return;
        }
        if (position < 0) position = 0;
        if (position > steps) position = steps;
        SetScrollPos(w, SB_CTL, position, TRUE);
    }
    /* A thumb that has not moved leaves the value as it was. */
    if (position == thumb_at[field]) return;
    thumb_at[field] = position;
    slider_value[field] = padmodel_at(field, position);
    show_number(field);
}

static int text_width(HDC dc, const char *text)
{
    SIZE size;
    const char *at;
    char plain[64];
    int n = 0;

    for (at = text; *at && n + 1 < (int)sizeof(plain); ++at)
        if (*at != '&') plain[n++] = *at;
    return GetTextExtentPointA(dc, plain, n, &size) ? size.cx : 8 * n;
}

static int wider(int a, int b)
{
    return a > b ? a : b;
}

/* The page's font: the system's GUI font; NT 3.x has none, and its system font
 * is too wide for the page. Then the slider rows are measured in it. */
static void choose_font(HWND w)
{
    unsigned i;
    int column;
    HDC dc;
    HGDIOBJ old;

    page_font = no_stock_font ? NULL : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    own_font = NULL;
    if (!page_font) {
        own_font = CreateFontA(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                               VARIABLE_PITCH | FF_SWISS, "MS Sans Serif");
        page_font = own_font;
    }
    dc = GetDC(w);
    old = page_font ? SelectObject(dc, page_font) : NULL;
    label_wide[0] = label_wide[1] = 0;
    for (i = 0; i < PADSET_FIELDS; ++i) {
        if (layout[i].kind != SLIDER) continue;
        column = (PADSET_BIT(layout[i].field) & PADSET_STICK_FIELDS) != 0;
        label_wide[column] = wider(label_wide[column], text_width(dc, layout[i].text) + 3);
    }
    low_wide[0] = text_width(dc, "Slow") + 2;
    high_wide[0] = text_width(dc, "Fast") + 2;
    number_wide[0] = text_width(dc, "1000%") + 2;
    low_wide[1] = text_width(dc, "Low") + 2;
    high_wide[1] = text_width(dc, "High") + 2;
    number_wide[1] = wider(text_width(dc, "Default"), text_width(dc, "255")) + 2;
    unset_wide = text_width(dc, "Reset") + 12;
    if (old) SelectObject(dc, old);
    ReleaseDC(w, dc);
}

static void make_controls(HWND w)
{
    unsigned i, field;

    make(w, "STATIC", "&Settings for:", 0, 12, 12, 110, 20, 0);
    pick = make(w, "COMBOBOX", "", WS_TABSTOP | CBS_DROPDOWNLIST, 130, 8, 320, 150, ID_DEVICE);
    pad_title = make(w, "STATIC", "Touch pad", 0, 12, 40, 290, 18, 0);
    stick_title = make(w, "STATIC", "Pointing stick", 0, STICK_X, 40, 290, 18, 0);
    for (i = 0; i < PADSET_FIELDS; ++i) {
        field = layout[i].field;
        label_of[field] = NULL;
        low_of[field] = high_of[field] = number_of[field] = unset_of[field] = NULL;
        if (layout[i].kind == CHECK) {
            control_of[field] = make(w, "BUTTON", layout[i].text, WS_TABSTOP | BS_AUTOCHECKBOX,
                                     12, COLUMN_TOP, 290, 20, ID_FIELD + field);
            continue;
        }
        label_of[field] = make(w, "STATIC", layout[i].text, 0, 12, COLUMN_TOP, 180, 18, 0);
        if (layout[i].kind == LIST) {
            control_of[field] = make(w, "COMBOBOX", "", WS_TABSTOP | CBS_DROPDOWNLIST,
                                     196, COLUMN_TOP, 106, 100, ID_FIELD + field);
        } else {
            int stick = (PADSET_BIT(field) & PADSET_STICK_FIELDS) != 0;

            control_of[field] = make_slider(w, field);
            if (stick)
                unset_of[field] = make(w, "BUTTON", "Reset", WS_TABSTOP, 0, COLUMN_TOP, 52, 22,
                                       ID_UNSET + field);
            low_of[field] = make(w, "STATIC", stick ? "Low" : "Slow", 0, 0, COLUMN_TOP, 24, 18, 0);
            high_of[field] = make(w, "STATIC", stick ? "High" : "Fast", 0, 0, COLUMN_TOP, 24, 18,
                                  0);
            number_of[field] = make(w, "STATIC", "", 0, 0, COLUMN_TOP, 38, 18, 0);
        }
    }
    effect_note = make(w, "STATIC", "", 0, 12, 294, 598, 32, 0);
    rights_note = make(w, "STATIC", "", 0, 12, 330, 598, 18, 0);
    defaults_button = make(w, "BUTTON", "Restore de&faults", WS_TABSTOP, 12, 354, 130, 26,
                           ID_DEFAULTS);
    elevate_button = make(w, "BUTTON", "C&hange as administrator...", WS_TABSTOP, 150, 354,
                          190, 26, ID_ELEVATE);
    ok_button = make(w, "BUTTON", "OK", WS_TABSTOP | BS_DEFPUSHBUTTON, 348, 354, 82, 26, IDOK);
    make(w, "BUTTON", "Cancel", WS_TABSTOP, 438, 354, 82, 26, IDCANCEL);
    apply_button = make(w, "BUTTON", "&Apply", WS_TABSTOP, 528, 354, 82, 26, ID_APPLY);
}

static void show(HWND w, int shown)
{
    if (w) ShowWindow(w, shown ? SW_SHOWNA : SW_HIDE);
}

/* The short check boxes, two of which share a line of the touch pad's column. */
#define SHORT_FIELDS \
    (PADSET_BIT(PADSET_TAP) | PADSET_BIT(PADSET_TAPDRAG) | PADSET_BIT(PADSET_DRAGLOCK) | \
     PADSET_BIT(PADSET_PINCH))
#define HALF_WIDTH 145

/* A field's control and its label, on their line of a column. */
static void place_field(unsigned i, int x, int y)
{
    unsigned field = layout[i].field;

    if (layout[i].kind == CHECK) {
        MoveWindow(control_of[field], x, y,
                   (PADSET_BIT(field) & SHORT_FIELDS) ? HALF_WIDTH : 290, 20, TRUE);
        return;
    }
    if (layout[i].kind == LIST) {
        MoveWindow(label_of[field], x, y + 3, 182, 18, TRUE);
        MoveWindow(control_of[field], x + 184, y, 106, 100, TRUE);
    } else {
        /* the words and numbers as wide as they are, the slider the rest; the
         * stick's column also holds the Reset button */
        int column = (PADSET_BIT(field) & PADSET_STICK_FIELDS) != 0;
        int end = column ? PAGE_WIDTH - 2 : STICK_X - 4;
        int number = end - number_wide[column] - (column ? unset_wide + 2 : 0);
        int high = number - high_wide[column] - 2;
        int low = x + label_wide[column];
        int slider = low + low_wide[column] + 1;

        MoveWindow(label_of[field], x, y + 3, label_wide[column], 18, TRUE);
        MoveWindow(low_of[field], low, y + 3, low_wide[column], 18, TRUE);
        MoveWindow(control_of[field], slider, y, high - slider - 1, 20, TRUE);
        MoveWindow(high_of[field], high, y + 3, high_wide[column], 18, TRUE);
        MoveWindow(number_of[field], number, y + 3, number_wide[column], 18, TRUE);
        if (column) MoveWindow(unset_of[field], end - unset_wide, y, unset_wide, 22, TRUE);
    }
}

static void set_field(unsigned i, DWORD value)
{
    unsigned field = layout[i].field, n, count;
    DWORD values[3];
    const char *names[3];

    if (layout[i].kind == CHECK)
        SendMessageA(control_of[field], BM_SETCHECK, value != 0, 0);
    else if (layout[i].kind == LIST) {
        count = choices(field, values, names);
        for (n = 0; n < count && values[n] != value; ++n) {}
        SendMessageA(control_of[field], CB_SETCURSEL, n < count ? n : count - 1, 0);
    } else
        set_slider(field, value);
}

/* What the control holds; the loaded value where the person left it as it
 * was. */
static DWORD get_field(unsigned i)
{
    unsigned field = layout[i].field, count;
    DWORD values[3], number, value = loaded.value[field];
    const char *names[3];
    LRESULT line;

    if (layout[i].kind == CHECK) {
        number = SendMessageA(control_of[field], BM_GETCHECK, 0, 0) == BST_CHECKED;
        /* A stored value above 1 also shows as ticked. */
        if (number != (DWORD)(loaded.value[field] != 0)) value = number;
    } else if (layout[i].kind == LIST) {
        count = choices(field, values, names);
        line = SendMessageA(control_of[field], CB_GETCURSEL, 0, 0);
        if (line >= 0 && (unsigned)line < count) value = values[line];
    } else
        value = slider_value[field];
    return value;
}

static int changed(void)
{
    unsigned i, mask = padset_fields(&page.device[current], &page.system);

    /* Restore defaults also resets values the page does not show. */
    if (defaulted) return 1;
    for (i = 0; i < PADSET_FIELDS; ++i)
        if ((mask & PADSET_BIT(layout[i].field)) &&
            get_field(i) != loaded.value[layout[i].field])
            return 1;
    return 0;
}

static void load_page(void)
{
    const struct padset_device *device = &page.device[current];
    unsigned i, n, field, count, mask = padset_fields(device, &page.system);
    int stick = (mask & PADSET_STICK_FIELDS) != 0, pad = (mask & PADSET_PAD_FIELDS) != 0;
    int there, denied, pad_y = COLUMN_TOP, stick_y = COLUMN_TOP;
    int half = 0;                   /* a short box has the left of the line */
    DWORD values[3];
    const char *names[3];

    padset_load(page.registry, device, &page.system, &loaded);
    defaulted = 0;
    denied = padset_access(page.registry, device, &page.system) == ERROR_ACCESS_DENIED;
    writable = !denied;
    show(pad_title, pad);
    show(stick_title, stick);
    for (i = 0; i < PADSET_FIELDS; ++i) {
        field = layout[i].field;
        there = (mask & PADSET_BIT(field)) != 0;
        /* A pinch this system cannot do stays, greyed. What RDCHID does not
         * read is not shown at all. */
        if (field == PADSET_PINCH && pad && device->place != PADSET_RDCHID) there = 1;
        if (there) {
            if (PADSET_BIT(field) & SHORT_FIELDS) {
                if (half) {
                    place_field(i, 12 + HALF_WIDTH, pad_y);
                    pad_y += ROW;
                } else {
                    place_field(i, 12, pad_y);
                }
                half = !half;
            } else if (PADSET_BIT(field) & PADSET_PAD_FIELDS) {
                if (half) pad_y += ROW;
                half = 0;
                place_field(i, 12, pad_y);
                pad_y += ROW;
            } else {
                place_field(i, STICK_X, stick_y);
                stick_y += ROW;
            }
        }
        show(control_of[field], there);
        show(label_of[field], there);
        show(low_of[field], there);
        show(high_of[field], there);
        show(number_of[field], there);
        show(unset_of[field], there);
        if (layout[i].kind == LIST) {
            SendMessageA(control_of[field], CB_RESETCONTENT, 0, 0);
            count = choices(field, values, names);
            for (n = 0; n < count; ++n)
                SendMessageA(control_of[field], CB_ADDSTRING, 0, (LPARAM)names[n]);
        }
        set_field(i, loaded.value[field]);
        EnableWindow(control_of[field], writable && (mask & PADSET_BIT(field)));
        if (layout[i].kind == SLIDER) {
            int on = writable && (mask & PADSET_BIT(field));

            EnableWindow(label_of[field], on);
            EnableWindow(low_of[field], on);
            EnableWindow(high_of[field], on);
            EnableWindow(number_of[field], on);
            if (unset_of[field]) EnableWindow(unset_of[field], on);
            InvalidateRect(control_of[field], NULL, TRUE);
        }
    }
    SetWindowTextA(effect_note, device->place == PADSET_USB ?
        "All USB touch pads use these settings. Changes take effect after you plug the pad in "
        "again or restart Windows." :
        device->place == PADSET_RDCHID && pad ?
        "Edge scrolling works only on some PS/2 touch pads. Changes take effect after you "
        "restart Windows." :
        "Changes take effect after you restart Windows.");
    SetWindowTextA(rights_note, denied ?
                   "Changing these settings needs administrator rights." : "");
    show(elevate_button, denied && !page.system.win9x && page.system.major >= 6);
    EnableWindow(apply_button, writable);
    EnableWindow(defaults_button, writable);
}

static int apply(HWND w)
{
    struct padset_values values = loaded;
    unsigned i, mask = padset_fields(&page.device[current], &page.system);

    if (!writable) return 1;
    for (i = 0; i < PADSET_FIELDS; ++i) {
        if (!(mask & PADSET_BIT(layout[i].field))) continue;
        values.value[layout[i].field] = get_field(i);
    }
    if (padset_save(page.registry, &page.device[current], &page.system, &loaded, &values,
                    defaulted) != ERROR_SUCCESS) {
        MessageBoxA(w, "The settings could not be saved.", PAGE_TITLE,
                    MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    load_page();
    return 1;
}

static void restore_defaults(void)
{
    struct padset_values values;
    unsigned i, mask = padset_fields(&page.device[current], &page.system);

    padset_defaults(&values);
    for (i = 0; i < PADSET_FIELDS; ++i)
        if (mask & PADSET_BIT(layout[i].field)) set_field(i, values.value[layout[i].field]);
    defaulted = 1;
}

typedef BOOL (WINAPI *execute_fn)(SHELLEXECUTEINFOA *);

/* This program again with a full token; Windows asks the person first. */
static int elevate(HWND w)
{
    char path[MAX_PATH], where[16];
    HMODULE shell = LoadLibraryA("SHELL32.DLL");
    execute_fn execute = shell ? (execute_fn)GetProcAddress(shell, "ShellExecuteExA") : NULL;
    SHELLEXECUTEINFOA launch;
    DWORD length = GetModuleFileNameA(NULL, path, sizeof(path));
    char *p = (char *)&launch;
    unsigned n;
    int started = 0;

    for (n = 0; n < sizeof(launch); ++n) p[n] = 0;
    if (execute && length && length < sizeof(path)) {
        launch.cbSize = sizeof(launch);
        launch.hwnd = w;
        launch.lpVerb = "runas";
        launch.lpFile = path;
        /* The device shown, by its place, one digit. */
        lstrcpyA(where, "/padsettings 0");
        where[13] = (char)('0' + page.device[current].place);
        launch.lpParameters = where;
        launch.nShow = SW_SHOWNORMAL;
        started = execute(&launch) != 0;
    }
    if (shell) FreeLibrary(shell);
    return started;
}

static void choose(HWND w)
{
    int next = (int)SendMessageA(pick, CB_GETCURSEL, 0, 0);

    if (next < 0 || next == current) return;
    if (writable && changed() &&
        MessageBoxA(w, "Apply the changes?", PAGE_TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES &&
        !apply(w)) {
        SendMessageA(pick, CB_SETCURSEL, current, 0);
        return;
    }
    current = next;
    load_page();
}

static void fill_devices(void)
{
    static const char *const bus[PADSET_PLACES] = { "PS/2", "SMBus", "I2C", "USB", "" };
    char text[80];
    unsigned i;
    const struct padset_device *device;

    for (i = 0; i < page.count; ++i) {
        device = &page.device[i];
        lstrcpyA(text, device->pad && device->stick ? "Touch pad and pointing stick" :
                       device->stick ? "Pointing stick" : "Touch pad");
        if (bus[device->place][0]) {
            lstrcatA(text, " (");
            lstrcatA(text, bus[device->place]);
            lstrcatA(text, ")");
        }
        SendMessageA(pick, CB_ADDSTRING, 0, (LPARAM)text);
    }
    SendMessageA(pick, CB_SETCURSEL, current, 0);
}

static int close_list(void)
{
    HWND focus = GetFocus();

    if (!focus || !SendMessageA(focus, CB_GETDROPPEDSTATE, 0, 0)) return 0;
    SendMessageA(focus, CB_SHOWDROPDOWN, FALSE, 0);
    return 1;
}

static LRESULT CALLBACK page_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    HWND focus;
    LRESULT answer;

    /* A trackbar paints its ground in the colour a label gets. */
    if (m == WM_CTLCOLORSTATIC && is_trackbar((HWND)lp)) lp = (LPARAM)stick_title;
    if (face_color(m, wp, lp, &answer)) return answer;
    switch (m) {
    case WM_CREATE:
        current = page.first < page.count ? (int)page.first : 0;
        choose_font(w);
        make_controls(w);
        fill_devices();
        load_page();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) {
            focus = GetFocus();
            if (focus && IsChild(w, focus)) page_focus = focus;
            return 0;
        }
        break;
    case WM_SETFOCUS:
        SetFocus(page_focus ? page_focus : pick);
        return 0;
    case WM_HSCROLL:
        scrolled((HWND)lp, wp);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) >= ID_UNSET && LOWORD(wp) < ID_UNSET + PADSET_FIELDS) {
            if (writable && HIWORD(wp) == BN_CLICKED)
                set_slider(LOWORD(wp) - ID_UNSET, PADSET_UNSET);
            return 0;
        }
        /* Esc and Enter belong to an open list first. NT 3.51 sends them here
         * as Cancel and OK with the list still open. */
        if ((LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) && close_list()) return 0;
        switch (LOWORD(wp)) {
        case ID_DEVICE:
            if (HIWORD(wp) == CBN_SELCHANGE) choose(w);
            return 0;
        case IDOK:
            if (apply(w)) DestroyWindow(w);
            return 0;
        case ID_APPLY:
            apply(w);
            return 0;
        case IDCANCEL:
            DestroyWindow(w);
            return 0;
        case ID_DEFAULTS:
            if (writable) restore_defaults();
            return 0;
        case ID_ELEVATE:
            if (elevate(w)) DestroyWindow(w);
            return 0;
        }
        break;
    case WM_DESTROY:
        if (own_font) DeleteObject(own_font);
        own_font = NULL;
        padpage_window = NULL;
        page_focus = NULL;
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

HWND padpage_open(HINSTANCE module, HWND owner, const struct padpage_setup *setup)
{
    WNDCLASSA cls;
    RECT size, area;
    char *p = (char *)&cls;
    unsigned n;
    int width, height, x, y;

    if (padpage_window) {
        SetForegroundWindow(padpage_window);
        return padpage_window;
    }
    if (!setup->count) return NULL;
    page = *setup;
    instance = module;
    for (n = 0; n < sizeof(cls); ++n) p[n] = 0;
    cls.hInstance = module;
    cls.hCursor = LoadCursorA(NULL, IDC_ARROW);
    cls.hIcon = LoadIconA(module, MAKEINTRESOURCEA(1));
    if (!cls.hIcon)
        cls.hIcon = LoadIconA(NULL, IDI_APPLICATION);
    cls.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    cls.lpszClassName = page_class;
    cls.lpfnWndProc = page_proc;
    /* This fails while the class of an earlier opening is still there, and
     * Windows 95 and 98 need not say why: CreateWindowExA tells whether the
     * class is there. */
    RegisterClassA(&cls);
    size.left = size.top = 0;
    size.right = PAGE_WIDTH;
    size.bottom = PAGE_HEIGHT;
    AdjustWindowRect(&size, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE);
    width = size.right - size.left;
    height = size.bottom - size.top;
    /* In the middle of the work area; NT 3.1 has none to ask for: the screen
     * is it. */
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &area, 0)) {
        area.left = area.top = 0;
        area.right = GetSystemMetrics(SM_CXSCREEN);
        area.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    x = area.left + (area.right - area.left - width) / 2;
    y = area.top + (area.bottom - area.top - height) / 2;
    if (x < area.left) x = area.left;
    if (y < area.top) y = area.top;
    padpage_window = CreateWindowExA(0, page_class, PAGE_TITLE,
                                     WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                                     x, y, width, height, owner, NULL, module, NULL);
    if (padpage_window) {
        ShowWindow(padpage_window, SW_SHOWNORMAL);
        SetFocus(pick);
        for (n = 0; setup->stick && n < PADSET_FIELDS; ++n)
            if ((PADSET_BIT(layout[n].field) & PADSET_STICK_FIELDS &
                 padset_fields(&page.device[current], &page.system)) &&
                IsWindowEnabled(control_of[layout[n].field])) {
                SetFocus(control_of[layout[n].field]);
                break;
            }
    }
    return padpage_window;
}
