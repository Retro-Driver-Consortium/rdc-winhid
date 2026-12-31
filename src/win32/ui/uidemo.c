/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The settings window with pretend devices (record 0049, section 9): for a look
 * at every page on any PC. It opens no driver, reads and writes no registry
 * key, and writes no file but the pictures it is asked for. Not shipped. */
#include "uiwin.h"
#include "rdchver.h"

static HINSTANCE instance;
static HWND window;
static DWORD values[UI_STORES][U_FIELDS];
static char texts[UI_TEXTS][UI_TEXT_SIZE];
static int loaded, restart_needed;
static DWORD fixed_time;        /* the pictures': one moment for all */
static const char *pc = "all";
static HANDLE list_file = INVALID_HANDLE_VALUE;

static const char *const vxd_drivers[] = { "RDCHID.VXD", NULL };
static const char *const nt_drivers[] = { "rdcps2", "rdcsmb", "rdchidi", "rdctouch", NULL };

static void zero(void *data, unsigned size)
{
    BYTE *b = data;

    while (size--) *b++ = 0;
}

static int is(const char *name)
{
    return !lstrcmpiA(pc, name);
}

static unsigned add_store(struct ui_model *m, unsigned kind, unsigned place, int serial)
{
    struct ui_store *s = &m->store[m->stores];

    zero(s, sizeof(*s));
    s->kind = (BYTE)kind;
    s->place = (BYTE)place;
    s->pad = kind == US_PAD;
    s->stick = kind == US_STICK;
    s->serial_only = (BYTE)serial;
    s->writable = !is("noright") || kind == US_USER;
    return m->stores++;
}

static struct ui_device *add(struct ui_model *m, unsigned kind, unsigned store, const char *name,
                             const char *a, const char *b, const char *c)
{
    struct ui_device *d = &m->device[m->devices++];
    struct ui_line *l;

    zero(d, sizeof(*d));
    d->kind = (BYTE)kind;
    d->store = (BYTE)store;
    d->live = kind != UD_GENERAL;
    d->id = m->devices;
    d->generation = 1;
    lstrcpyA(d->name, name);
    if (a) lstrcpyA(d->fact[0], a);
    if (b) lstrcpyA(d->fact[1], b);
    if (c) lstrcpyA(d->fact[2], c);
    if (kind == UD_GENERAL) return d;
    l = &m->line[m->lines++];
    zero(l, sizeof(*l));
    lstrcpyA(l->name, name);
    lstrcpyA(l->driver, "RDC WinHID");
    lstrcpyA(l->state, "working");
    if (a) lstrcpyA(l->detail[0], a);
    if (b) lstrcpyA(l->detail[1], b);
    if (c) lstrcpyA(l->detail[2], c);
    l->device = (BYTE)(m->devices - 1);
    return d;
}

static void windows_line(struct ui_model *m, const char *name, const char *driver,
                         const char *state)
{
    struct ui_line *l = &m->line[m->lines++];

    zero(l, sizeof(*l));
    lstrcpyA(l->name, name);
    lstrcpyA(l->driver, driver);
    lstrcpyA(l->state, state);
    l->device = UI_NO_STORE;
}

static void load(void *context, struct ui_model *m, struct ui_store *s)
{
    unsigned n = (unsigned)(s - m->store), i;

    (void)context;
    for (i = 0; i < U_FIELDS; ++i) s->loaded[i] = s->now[i] = values[n][i];
    for (i = 0; i < UI_TEXTS; ++i) {
        lstrcpyA(s->text_loaded[i], texts[i]);
        lstrcpyA(s->text_now[i], texts[i]);
    }
}

static void find(void *context, struct ui_model *m)
{
    int nine_x = 1, all = is("all") || is("xp") || is("98");
    unsigned pad = 0, stick, touch, mouse, i, f;
    struct ui_device *d;
    struct ui_store before[1];

    (void)context;
    (void)before;
    if (loaded) return;
    zero(m, sizeof(*m));
    m->system.win9x = 1;
    m->system.major = 4;
    m->system.minor = 10;
    if (is("xp")) {
        m->system.win9x = 0;
        m->system.major = 5;
        m->system.minor = 1;
    } else if (is("noright") || is("nt")) {
        m->system.win9x = 0;
        m->system.major = is("nt") ? 4 : 6;
        m->system.minor = is("nt") ? 0 : 1;
        m->system.pack = 6;
    } else if (is("nt31")) {
        m->system.win9x = 0;
        m->system.major = 3;
        m->system.minor = 10;
    }
    nine_x = m->system.win9x;
    m->tray = m->system.major >= 4;
    m->log_view = nine_x;
    m->log_drivers = nine_x ? vxd_drivers : nt_drivers;
    m->helper = !nine_x;
    for (i = 0; i < UI_LOGS; ++i) m->log_loaded[i] = m->log_now[i] = 1;

    if (!is("none")) {
        pad = add_store(m, US_PAD, nine_x ? PADSET_RDCHID : PADSET_I2C, 0);
        d = add(m, UD_PAD, pad, "Touch pad", nine_x ?
                "Synaptics, PS/2, clickpad (the whole pad is one button)" :
                "Precision touch pad, I2C, clickpad",
                "Size 100 x 56 mm. X 1024 to 5112, Y 1024 to 4832. Up to 5 fingers.",
                nine_x ? "Driver: RDCHID.VXD " RDCH_PRODUCT_VERSION ", working" :
                         "Driver: rdchidi.sys " RDCH_PRODUCT_VERSION ", working");
    }
    if (all || is("padstick") || is("noright") || is("nt")) {
        stick = add_store(m, US_STICK, nine_x ? PADSET_RDCHID : PADSET_PS2, 0);
        d = add(m, UD_STICK, stick, "Pointing stick", "IBM TrackPoint behind the touch pad, 3 buttons",
                nine_x ? "Driver: RDCHID.VXD " RDCH_PRODUCT_VERSION ", working" :
                         "Driver: rdcps2.sys " RDCH_PRODUCT_VERSION ", working", NULL);
        d->ibm = 1;
    }
    if (all || is("padstick") || is("noright") || is("nt31") || is("nt")) {
        touch = add_store(m, US_TOUCH, is("noright") || nine_x ? UP_USB : UP_I2C, 0);
        add(m, UD_SCREEN, touch, "Touch screen", "ELAN, USB, up to 10 fingers, 309 x 174 mm",
            "Works without calibration",
            "Driver: rdctouch.sys " RDCH_PRODUCT_VERSION ", working");
        if (all)
            add(m, UD_PEN, touch, "Pen", "Wacom pen, part of the touch screen", "Driver: rdctouch.sys "
                RDCH_PRODUCT_VERSION ", working", NULL);
    }
    if (is("serial")) {
        touch = add_store(m, US_TOUCH, UP_RDCHID, 1);
        d = add(m, UD_SCREEN, touch, "Touch screen", "Serial touch screen on COM2",
                "It moves no pointer before you calibrate it.",
                "Driver: RDCHID.VXD " RDCH_PRODUCT_VERSION ", working");
        d->serial = 1;
        d->needs_calibration = 1;
        lstrcpyA(m->line[m->lines - 1].state, "needs calibration");
    }
    if (all || is("nt31") || is("nt")) {
        mouse = add_store(m, US_MOUSE, PADSET_I2C, 0);
        add(m, UD_MOUSE, nine_x ? UI_NO_STORE : mouse, "Mouse", "PS/2 mouse with wheel, 5 buttons",
            nine_x ? "Driver: RDCHID.VXD " RDCH_PRODUCT_VERSION ", working" :
                     "Driver: rdcps2.sys " RDCH_PRODUCT_VERSION ", working", NULL);
    }
    if (all || is("nt"))
        add(m, UD_GAME, add_store(m, US_GAME, 0, 0), "Game pad", "Xbox 360 pad, wired",
            "Windows shows it as a game pad with 11 buttons.",
            "Driver: rdcupad.sys " RDCH_PRODUCT_VERSION ", working");
    if (all || is("nt31") || is("nt"))
        add(m, UD_KEYS, UI_NO_STORE, "Keyboard", "I2C keyboard", nine_x ?
            "Driver: RDCHID.VXD " RDCH_PRODUCT_VERSION ", working" :
            "Driver: rdchidi.sys " RDCH_PRODUCT_VERSION ", working", NULL);
    windows_line(m, "Standard keyboard", "Windows", "working");
    if (all) windows_line(m, "USB touch pad", "none", "not working (28)");
    add_store(m, US_USER, 0, 0);
    add_store(m, US_START, 0, 0);
    add_store(m, US_SERIAL, 0, 0);
    add(m, UD_GENERAL, UI_NO_STORE, "General", NULL, NULL, NULL);
    for (i = 0; i < m->stores; ++i) {
        for (f = 0; f < U_FIELDS; ++f)
            values[i][f] = f == PADSET_SENSITIVITY ? 128 :
                           ui_takes(m, &m->store[i], f, ui_standard(m, &m->store[i], f));
        if (is("serial") && m->store[i].kind == US_SERIAL) values[i][U_PORT] = 2;
        if (m->store[i].kind == US_USER) {
            values[i][U_QUICKKEY] = 1;
            if (nine_x) values[i][U_XBUTTONS] = 1;
        }
    }
    lstrcpyA(texts[UT_BACK], "Alt+Left");
    lstrcpyA(texts[UT_FORWARD], "Alt+Right");
    lstrcpyA(texts[UT_NOAUTO], nine_x ? ui_text_default(m, UT_NOAUTO) : "ACAD.EXE;DOOM95.EXE");
    for (i = 0; i < m->stores; ++i) {
        load(NULL, m, &m->store[i]);
        /* Two pads of a kind that are set differently. */
        if (m->store[i].kind == US_PAD) m->store[i].differs[PADSET_SPEED] = 1;
    }
    loaded = 1;
}

static unsigned fail_at;        /* the test's: this write fails */

static LONG save(void *context, struct ui_model *m, struct ui_store *s, unsigned field)
{
    unsigned n = (unsigned)(s - m->store);

    (void)context;
    if (fail_at && !--fail_at) return ERROR_WRITE_FAULT;
    if (field >= UI_FAULT_TEXT) lstrcpyA(texts[field - UI_FAULT_TEXT], s->text_now[field - UI_FAULT_TEXT]);
    else values[n][field] = s->now[field];
    if (s->kind == US_START || s->kind == US_SERIAL || field == U_GESTURES) restart_needed = 1;
    if (field < U_FIELDS)
        s->waits[field] = s->kind == US_START || s->kind == US_SERIAL || field == U_GESTURES ?
                          UW_RESTART : s->kind == US_GAME ? UW_REPLUG : UW_NOW;
    return ERROR_SUCCESS;
}

static int watched, half_seen, forget_fails, busy;      /* the test's */

static int reload(void *context, struct ui_model *m, struct ui_store *s)
{
    unsigned n = (unsigned)(s - m->store);

    (void)context;
    if (watched && s->kind == US_TOUCH && !values[n][U_ROTATION] && !values[n][U_INVERTX]) half_seen = 1;
    return !busy;
}

static int trial(void *context, struct ui_model *m, struct ui_store *s, int step)
{
    (void)context;
    (void)m;
    (void)s;
    /* The old values are put back one by one. */
    return step == UI_TRIAL_KEEP || (step == UI_TRIAL_FORGET && !forget_fails);
}

static int keys(const char *text)
{
    unsigned parts = 0, length;

    while (*text) {
        for (length = 0; *text && *text != '+'; ++text) ++length;
        if (!length) return -1;
        ++parts;
        if (*text == '+' && !*++text) return -1;
    }
    return parts > 4 ? -1 : parts != 0;
}

static int action(void *context, HWND w, unsigned what, const struct ui_device *d, unsigned page)
{
    static const char *const does[] = {
        "asks for a file name and saves the report.", "asks for a folder and saves a snapshot.",
        "saves a report and a snapshot in a new folder and offers to open it.",
        "opens the window with the driver's log.", "starts the calibration on the whole screen.",
        "removes the calibration of this screen.",
        "starts this window again with administrator rights.", "opens the read me file.",
        "opens SETTINGS.TXT.", NULL
    };
    char text[200];

    (void)context;
    (void)d;
    (void)page;
    if (what == UA_PLAY) {
        MessageBeep(MB_OK);
        return 0;
    }
    lstrcpyA(text, "This is the demo with pretend devices. The real program ");
    lstrcatA(text, does[what]);
    MessageBoxA(w, text, "RDC WinHID Settings demo", MB_OK | MB_ICONINFORMATION);
    return 0;
}

/* ---- pretend input ---- */
/* sin of 0 to 63 sixty-fourths of a turn, times 100 */
static int wave(DWORD step)
{
    static const signed char quarter[17] = { 0, 10, 20, 29, 38, 47, 56, 63, 71, 77, 83, 88, 92, 96,
                                             98, 100, 100 };
    unsigned at = (unsigned)(step % 64);

    return at < 16 ? quarter[at] : at < 32 ? quarter[32 - at] : at < 48 ? -quarter[at - 32] :
           -quarter[64 - at];
}

static struct rdch_live_contact *contact(struct rdch_live_row *r, int x, int y, unsigned force)
{
    struct rdch_live_contact *c = &r->c[r->contacts++];

    c->x = r->x_min + (r->x_max - r->x_min) * x / 1000;
    c->y = r->y_min + (r->y_max - r->y_min) * y / 1000;
    c->screen_x = (rdch_u16)((DWORD)x * 65535 / 1000);
    c->screen_y = (rdch_u16)((DWORD)y * 65535 / 1000);
    c->pressure = (rdch_u16)force;
    c->width = c->height = 9;
    c->id = r->contacts;
    c->flags = RDCH_LV_C_TOUCH;
    return c;
}

static void pretend(const struct ui_device *d, struct rdch_live_row *r, DWORD t)
{
    static const BYTE kind[] = { RDCH_LV_KIND_PAD, RDCH_LV_KIND_STICK, RDCH_LV_KIND_SCREEN,
                                 RDCH_LV_KIND_PEN, RDCH_LV_KIND_MOUSE, RDCH_LV_KIND_GAMEPAD,
                                 RDCH_LV_KIND_KEYBOARD };
    DWORD turn = t / 6000 % 10, in = t % 6000, step = t / 60;
    int x = 500 + wave(step) * 3, y = 450 + wave(step + 16) * 3;

    rdch_live_row(r, d->id, d->generation, kind[d->kind], 1);
    r->events = 1 + t / 20;
    r->age_ms = 10;
    r->flags |= RDCH_LV_S_DATA;
    switch (d->kind) {
    case UD_PAD:
        r->flags |= RDCH_LV_S_RANGE | RDCH_LV_S_CONTACTS | RDCH_LV_S_PRESSURE | RDCH_LV_S_CLICKPAD |
                    RDCH_LV_S_HW_BUTTONS;
        r->x_min = 1024; r->x_max = 5112; r->y_min = 1024; r->y_max = 4832;
        r->max_contacts = 5;
        r->pressure_max = 255;
        r->touches = turn * 3 + (in > 3000) + (in > 5400);
        r->sum_x = (rdch_i32)(turn * 3000 + (in < 3000 ? in : 3000));
        r->wheel = -(rdch_i32)(turn * 12 + (in > 3000 && in < 5200 ? (in - 3000) / 180 : in >= 5200 ? 12 : 0));
        r->presses[0] = (rdch_u16)(turn + (in > 5500));
        if (in < 3000) contact(r, x, y, 48);
        else if (in < 5200) {
            contact(r, 360, 200 + (int)(in - 3000) / 5, 48);
            contact(r, 580, 160 + (int)(in - 3000) / 5, 44);
        } else if (in > 5400 && in < 5500) {
            contact(r, 500, 450, 60);
        }
        r->sent_buttons = in > 5500 && in < 5700;
        r->fingers = r->contacts;
        break;
    case UD_SCREEN:
        r->flags |= RDCH_LV_S_RANGE | RDCH_LV_S_CONTACTS | RDCH_LV_S_SIZE | RDCH_LV_S_SCREEN_POS;
        r->x_max = r->y_max = 4095;
        r->max_contacts = d->serial ? 1 : 10;
        r->touches = turn * 2 + (in > 3000);
        r->gesture = in < 3000 ? 6 : 8;
        r->gesture_seq = (rdch_u16)(turn * 2 + (in > 3000));
        contact(r, in > 3000 && !d->serial ? 500 - (int)(in - 3000) / 15 : x, in > 3000 ? 600 : y, 0);
        if (in > 3000 && !d->serial) contact(r, 500 + (int)(in - 3000) / 15, 400, 0);
        r->sent_buttons = in < 3000;
        r->presses[0] = (rdch_u16)(turn + 1);
        r->fingers = r->contacts;
        break;
    case UD_PEN:
        r->flags |= RDCH_LV_S_RANGE | RDCH_LV_S_CONTACTS | RDCH_LV_S_PRESSURE | RDCH_LV_S_SCREEN_POS |
                    RDCH_LV_S_HW_BUTTONS;
        r->x_max = r->y_max = 4095;
        r->pressure_max = 2047;
        r->touches = turn + 1;
        contact(r, 150 + (int)(in / 9), 550 + wave(step) * 2, 700 + (unsigned)wave(step) * 5);
        if (in > 5000) r->c[0].flags = 0;
        else {
            r->sent_buttons = 1;
            r->presses[0] = (rdch_u16)(turn + 1);
        }
        if (in > 5500) r->hw_buttons = RDCH_LV_PEN_BARREL;
        break;
    case UD_STICK:
        r->flags |= RDCH_LV_S_HW_BUTTONS | RDCH_LV_S_IBM_STICK;
        r->dx = in < 4500 ? wave(step) * 28 / 100 : 0;
        r->dy = in < 4500 ? wave(step + 16) * 20 / 100 : 0;
        r->sum_x = (rdch_i32)step;
        r->hw_buttons = in > 3000 && in < 4500 ? 4 : 0;
        r->wheel = -(rdch_i32)(turn * 5 + (in > 3000 ? in < 4500 ? (in - 3000) / 300 : 5 : 0));
        break;
    case UD_MOUSE:
        r->flags |= RDCH_LV_S_HW_BUTTONS;
        r->dx = in < 4000 ? wave(step) * 9 / 100 : 0;
        r->dy = in < 4000 ? wave(step + 16) * 6 / 100 : 0;
        r->sum_x = (rdch_i32)step;
        r->wheel = -(rdch_i32)(turn * 3 + (in > 4000 ? (in - 4000) / 700 : 0));
        r->hw_buttons = in > 1000 && in < 1600 ? 1 : in > 2200 && in < 2600 ? 2 : 0;
        r->presses[0] = (rdch_u16)(turn + (in > 1000));
        r->presses[1] = (rdch_u16)(turn + (in > 2200));
        break;
    case UD_GAME:
        r->flags |= RDCH_LV_S_HW_BUTTONS;
        r->axis_mask = 0x37;
        r->axes[0] = (rdch_u16)(32768 + wave(step) * 300);
        r->axes[1] = (rdch_u16)(32768 + wave(step + 16) * 300);
        r->axes[2] = (rdch_u16)(32768 + wave(step / 2) * 320);
        r->axes[4] = (rdch_u16)(32768 + wave(step / 2 + 8) * 200);
        r->axes[5] = 32768;
        r->hw_buttons = 1UL << (in / 550);
        r->pov = in < 4000 ? (rdch_u16)(in / 1000 * 9000) : RDCH_LV_POV_CENTRED;
        break;
    case UD_KEYS:
        r->events = 1 + t / 700;
        break;
    }
}

static DWORD live(void *context, const struct ui_device *d, BYTE *out, DWORD size)
{
    static struct rdch_live_row row;
    static struct rdch_live_arm arm;
    DWORD now = fixed_time ? fixed_time : GetTickCount();

    (void)context;
    arm.on = 1;
    arm.period = 1;
    pretend(d, &row, now % 3600000UL);
    return rdch_live_answer(&row, 1, &arm, now, out, size);
}

static const struct ui_env demo = { NULL, find, load, save, reload, trial, live, action, keys };

/* ---- looks of other systems ---- */
static DWORD color_98(int which)
{
    switch (which) {
    case COLOR_BTNFACE: return RGB(192, 192, 192);
    case COLOR_BTNSHADOW: case COLOR_GRAYTEXT: return RGB(128, 128, 128);
    case COLOR_BTNHIGHLIGHT: case COLOR_WINDOW: case COLOR_HIGHLIGHTTEXT: return RGB(255, 255, 255);
    case COLOR_HIGHLIGHT: return RGB(0, 0, 128);
    }
    return 0;
}

static DWORD color_xp(int which)
{
    switch (which) {
    case COLOR_BTNFACE: return RGB(236, 233, 216);
    case COLOR_BTNSHADOW: case COLOR_GRAYTEXT: return RGB(172, 168, 153);
    case COLOR_HIGHLIGHT: return RGB(49, 106, 197);
    }
    return color_98(which);
}

/* ---- pictures ---- */
static void put_line(const char *text)
{
    DWORD wrote;

    if (list_file != INVALID_HANDLE_VALUE) WriteFile(list_file, text, lstrlenA(text), &wrote, NULL);
}

static void seen(void *context, const char *text, int x, int y, int w, int h, int room)
{
    char line[600];

    wsprintfA(line, "%s\t%d\t%d\t%d\t%d\t%d\t", (const char *)context, x, y, w, h, room);
    put_line(line);
    put_line(text);
    put_line("\r\n");
}

static int colors_16;

/* A bitmap of a VGA's sixteen colours: GDI maps all it draws to them. */
static HBITMAP bitmap_16(HDC dc, int width, int height)
{
    static const BYTE vga[16][4] = {
        { 0, 0, 0 }, { 0, 0, 128 }, { 0, 128, 0 }, { 0, 128, 128 }, { 128, 0, 0 }, { 128, 0, 128 },
        { 128, 128, 0 }, { 192, 192, 192 }, { 128, 128, 128 }, { 0, 0, 255 }, { 0, 255, 0 },
        { 0, 255, 255 }, { 255, 0, 0 }, { 255, 0, 255 }, { 255, 255, 0 }, { 255, 255, 255 }
    };
    struct {
        BITMAPINFOHEADER h;
        BYTE color[16][4];
    } info;
    typedef HBITMAP (WINAPI *section_fn)(HDC, const BITMAPINFO *, UINT, void **, HANDLE, DWORD);
    /* NT 3.1 has none. */
    section_fn section = (section_fn)GetProcAddress(GetModuleHandleA("GDI32.DLL"), "CreateDIBSection");
    void *bits;

    if (!section) return NULL;
    zero(&info, sizeof(info));
    info.h.biSize = sizeof(info.h);
    info.h.biWidth = width;
    info.h.biHeight = height;
    info.h.biPlanes = 1;
    info.h.biBitCount = 4;
    CopyMemory(info.color, vga, sizeof(vga));
    return section(dc, (BITMAPINFO *)&info, DIB_RGB_COLORS, &bits, NULL, 0);
}

static void picture(const char *folder, const char *name)
{
    char path[MAX_PATH];
    struct ui_paint p;
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = colors_16 ? bitmap_16(screen, ui_px(UI_WIDTH), ui_px(UI_HEIGHT)) : NULL;
    HGDIOBJ old;
    BITMAPINFOHEADER h;
    BITMAPFILEHEADER f;
    BYTE *bits;
    HANDLE file;
    HWND main = window, child;
    DWORD size, wrote;
    RECT r, c;
    POINT at;

    if (!bitmap) bitmap = CreateCompatibleBitmap(screen, ui_px(UI_WIDTH), ui_px(UI_HEIGHT));
    old = SelectObject(dc, bitmap);
    zero(&p, sizeof(p));
    p.dc = dc;
    p.dpi = ui_dpi;
    ui_fonts(screen, ui_dpi, &p.font, &p.bold);
    p.seen = seen;
    p.context = (void *)name;
    ui_paint_all(&p);
    for (child = GetWindow(main, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        GetWindowRect(child, &r);
        at.x = r.left;
        at.y = r.top;
        ScreenToClient(main, &at);
        GetClientRect(child, &c);
        SetViewportOrgEx(dc, at.x, at.y, NULL);
        GetClassNameA(child, path, sizeof(path));
        if (!lstrcmpiA(path, "EDIT")) {
            /* A hidden edit field does not draw itself. */
            HGDIOBJ font = SelectObject(dc, p.font);

            GetWindowTextA(child, path, sizeof(path));
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, 0);
            TextOutA(dc, 1, 0, path, lstrlenA(path));
            SelectObject(dc, font);
        } else {
            SendMessageA(child, WM_PRINT, (WPARAM)dc, 4 | 2 | 8);
            SetViewportOrgEx(dc, 0, 0, NULL);
            /* The bar of a hidden list is not drawn either. */
            ui_scrollbar(&p, ui_unpx(at.x + c.right), ui_unpx(at.y), ui_unpx(at.y + c.bottom), 0,
                         c.bottom / (int)SendMessageA(child, LB_GETITEMHEIGHT, 0, 0), 60);
        }
        SetViewportOrgEx(dc, 0, 0, NULL);
    }
    SelectObject(dc, old);
    zero(&h, sizeof(h));
    h.biSize = sizeof(h);
    h.biWidth = ui_px(UI_WIDTH);
    h.biHeight = ui_px(UI_HEIGHT);
    h.biPlanes = 1;
    h.biBitCount = 24;
    size = (DWORD)((h.biWidth * 3 + 3) / 4 * 4) * (DWORD)h.biHeight;
    bits = GlobalAlloc(GPTR, size);
    GetDIBits(dc, bitmap, 0, (UINT)h.biHeight, bits, (BITMAPINFO *)&h, DIB_RGB_COLORS);
    zero(&f, sizeof(f));
    f.bfType = 0x4d42;
    f.bfOffBits = sizeof(f) + sizeof(h);
    f.bfSize = f.bfOffBits + size;
    wsprintfA(path, "%s\\%s.bmp", folder, name);
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        WriteFile(file, &f, sizeof(f), &wrote, NULL);
        WriteFile(file, &h, sizeof(h), &wrote, NULL);
        WriteFile(file, bits, size, &wrote, NULL);
        CloseHandle(file);
    }
    GlobalFree(bits);
    DeleteObject(p.font);
    DeleteObject(p.bold);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
}

static void pictures(const char *folder)
{
    static struct ui_live_track track;
    static BYTE bytes[RDCH_LV_MAX_BLOCK];
    struct ui_model *m = ui_window_model();
    BYTE topic[P_COUNT];
    char path[MAX_PATH], name[80];
    unsigned d, i, n, k;
    DWORD got;

    wsprintfA(path, "%s\\%s.txt", folder, pc);
    list_file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    for (d = 0; d < m->devices; ++d) {
        n = ui_topics(m, d, topic);
        for (i = 0; i < n; ++i) {
            ui_show_page(d, topic[i]);
            ui_live_start(&track, &m->device[d], 0);
            for (k = 0; k < 40 && m->device[d].live; ++k) {
                fixed_time = 12000000UL + (m->device[d].kind == UD_PAD ? 3400 : 1100) + k * 40;
                got = live(NULL, &m->device[d], bytes, sizeof(bytes));
                ui_live_answer(&track, &m->device[d], bytes, got, k * 40);
            }
            ui_show_live(&track.shown);
            wsprintfA(name, "%s-%02u", pc, (unsigned)topic[i]);
            picture(folder, name);
        }
    }
    if (list_file != INVALID_HANDLE_VALUE) CloseHandle(list_file);
}

/* ---- the test: every control of every page by keyboard ---- */
static unsigned checks, faults;
static int in_front;
static char said[300];

static void note(const char *text)
{
    unsigned n;

    /* NT 3.1 has no lstrcpynA. */
    for (n = 0; text[n] && n + 1 < sizeof(said); ++n) said[n] = text[n];
    said[n] = 0;
}

static void check(int good, const char *what, unsigned page, unsigned id)
{
    char line[200];

    ++checks;
    if (good) return;
    ++faults;
    wsprintfA(line, "FAULT %s: page %u, control %x\r\n", what, page, id);
    put_line(line);
}

static DWORD test_clock;

static DWORD test_now(void)
{
    return test_clock;
}

static void key(HWND w, WPARAM k)
{
    SendMessageA(w, WM_KEYDOWN, k, 0);
}

static int can_stop(const struct ui_item *i, const struct ui_store *s)
{
    if (!UI_CONTROL(i->kind) || (i->flags & UI_F_OFF)) return 0;
    return i->kind != UI_RADIO || !s || s->now[i->id] == i->value;
}

static void test_page(HWND w, struct ui_model *m, unsigned page)
{
    const struct ui_page *p = ui_window_page();
    struct ui_store *s = ui_page_store(ui_window_view());
    unsigned i, k, id, stops = 0, steps = 0, seen_id[UI_ITEMS];
    int c, letters[256];
    DWORD value, before;
    const char *t;

    for (i = 0; i < 256; ++i) letters[i] = 0;
    check(!p->full, "page too full", page, 0);
    for (i = 0; i < p->items; ++i) {
        if (can_stop(&p->item[i], s)) seen_id[stops++] = p->item[i].id;
        if (p->item[i].kind == UI_SLIDER) continue;
        for (t = p->item[i].text; t && *t; ++t)
            if (*t == '&' && t[1]) {
                c = t[1] | 32;
                check(!letters[c], "Alt letter twice", page, (unsigned)c);
                letters[c] = 1;
                break;
            }
    }
    /* Tab comes to each stop in its order and back to the list. */
    check(ui_window_focus(&value) == ID_TREE, "starts in the list", page, 0);
    for (i = 0; i < stops; ++i) {
        key(w, VK_TAB);
        check(ui_window_focus(&value) == seen_id[i], "Tab order", page, seen_id[i]);
        check(ui_window_in_view(), "scrolled into view", page, seen_id[i]);
    }
    key(w, VK_TAB);
    check(ui_window_focus(&value) == ID_TREE, "Tab goes round", page, 0);
    for (; steps < stops; ++steps) {
        key(w, VK_TAB);
        id = ui_window_focus(&value);
        if (!s || id >= U_FIELDS || !s->writable) continue;
        before = s->now[id];
        for (k = 0; k < p->items && !(UI_CONTROL(p->item[k].kind) && p->item[k].id == id); ++k) {}
        switch (p->item[k].kind) {
        case UI_TICK:
            key(w, VK_SPACE);
            check(s->now[id] != before, "Space ticks", page, id);
            key(w, VK_SPACE);
            check(s->now[id] == before || before == UI_UNSET, "Space takes it back", page, id);
            break;
        case UI_SLIDER:
            key(w, VK_RIGHT);
            check(s->now[id] > before || before == UI_UNSET, "Right moves", page, id);
            key(w, VK_HOME);
            check(ui_position(id, m, s->now[id]) == 0, "Home", page, id);
            key(w, VK_END);
            check(ui_position(id, m, s->now[id]) == ui_steps(id, m), "End", page, id);
            break;
        case UI_COMBO:
            key(w, VK_DOWN);
            key(w, VK_UP);
            key(w, VK_F4);
            key(w, VK_HOME);
            key(w, VK_DOWN);
            key(w, VK_RETURN);
            check(s->now[id] != UI_UNSET, "drop-down", page, id);
            break;
        case UI_RADIO:
            key(w, VK_DOWN);
            key(w, VK_UP);
            check(s->now[id] == before || ui_window_focus(&value) == id, "choice", page, id);
            break;
        }
        s->now[id] = before;
        ui_show_page(ui_window_view()->device, page);
        for (k = 0; k <= steps; ++k) key(w, VK_TAB);
    }
    check(!ui_changed(m), "nothing left over", page, 0);
}

static void test_names(void)
{
    char list[80];

    lstrcpyA(list, "A.EXE;  B.EXE ;C");
    ui_name_cut(list, 1);
    check(!lstrcmpA(list, "A.EXE;  C"), "a name taken out leaves the others as they are", P_MOUSE_MIDDLE, 1);
    ui_name_cut(list, 1);
    check(!lstrcmpA(list, "A.EXE"), "the last name takes its separator along", P_MOUSE_MIDDLE, 2);
    ui_name_cut(list, 1);
    check(!lstrcmpA(list, "A.EXE"), "no such name", P_MOUSE_MIDDLE, 3);
    ui_name_cut(list, 0);
    check(!list[0], "the only name", P_MOUSE_MIDDLE, 4);
    lstrcpyA(list, " ;B");
    ui_name_cut(list + 2, 0);
    check(!lstrcmpA(list, " ;"), "nothing before the list is touched", P_MOUSE_MIDDLE, 5);
}

static void test_more(HWND w, struct ui_model *m)
{
    BYTE topic[P_COUNT];
    unsigned d, i, n;
    DWORD value;
    HWND child;
    char name[16];
    RECT r;

    test_names();
    for (d = 0; d < m->devices; ++d) {
        n = ui_topics(m, d, topic);
        for (i = 0; i < n; ++i) {
            ui_show_page(d, topic[i]);
            /* A letter in the list of pages starts nothing anew. */
            ui_window_view()->tried = 1;
            key(w, 'Q');
            check(ui_window_view()->tried == 1, "a letter opens no page", topic[i], 0);
            ui_window_view()->tried = 0;
            for (child = GetWindow(w, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                GetClassNameA(child, name, sizeof(name));
                if (lstrcmpiA(name, "LISTBOX")) continue;
                GetClientRect(child, &r);
                check(r.bottom % (int)SendMessageA(child, LB_GETITEMHEIGHT, 0, 0) == 0,
                      "the list to scroll has whole lines", topic[i], 0);
            }
            if (topic[i] != P_START || !ui_store_of(m, US_START)->writable) continue;
            SendMessageA(w, WM_SYSCHAR, 'd', 0);
            check(ui_window_focus(&value) == ID_OK, "Enter saves after Page defaults", P_START, ID_OK);
        }
    }
}

static void test(HWND w, const char *file)
{
    struct ui_model *m = ui_window_model();
    struct ui_store *s;
    BYTE topic[P_COUNT];
    unsigned d, i, n;
    DWORD before;
    char line[100];

    list_file = CreateFileA(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ui_say = note;
    ui_clock = test_now;
    for (d = 0; d < m->devices; ++d) {
        n = ui_topics(m, d, topic);
        for (i = 0; i < n; ++i) {
            ui_show_page(d, topic[i]);
            test_page(w, m, topic[i]);
        }
        if (m->device[d].kind != UD_SCREEN || !m->store[m->device[d].store].writable) continue;
        /* The direction question: put back, kept, and time over. */
        s = &m->store[m->device[d].store];
        ui_show_page(d, P_SCREEN_DIRECTION);
        s->now[U_ROTATION] = 90;
        key(w, 0);
        ui_show_page(d, P_SCREEN_DIRECTION);
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        check(ui_ask_window() != NULL, "the question comes", P_SCREEN_DIRECTION, 0);
        check(values[m->device[d].store][U_ROTATION] == 90, "tried", P_SCREEN_DIRECTION, 0);
        key(ui_ask_window(), VK_ESCAPE);
        said[0] = 0;
        check(!ui_ask_window() && values[m->device[d].store][U_ROTATION] == 0 &&
              s->now[U_ROTATION] == 0, "Esc puts it back", P_SCREEN_DIRECTION, 0);
        s->now[U_ROTATION] = 180;
        ui_show_page(d, P_SCREEN_DIRECTION);
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        forget_fails = 1;
        SendMessageA(ui_ask_window(), WM_SYSCHAR, 'k', 0);
        forget_fails = 0;
        check(said[0] != 0, "an old direction that stays noted is told", P_SCREEN_DIRECTION, 0);
        check(!ui_ask_window() && values[m->device[d].store][U_ROTATION] == 180, "kept",
              P_SCREEN_DIRECTION, 0);
        s->now[U_ROTATION] = 270;
        ui_show_page(d, P_SCREEN_DIRECTION);
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        test_clock += 14999;
        SendMessageA(ui_ask_window(), WM_TIMER, 2, 0);
        check(ui_ask_window() != NULL, "14 seconds", P_SCREEN_DIRECTION, 0);
        test_clock += 1;
        SendMessageA(ui_ask_window(), WM_TIMER, 2, 0);
        check(!ui_ask_window() && values[m->device[d].store][U_ROTATION] == 180, "time over",
              P_SCREEN_DIRECTION, 0);
        /* The second write of a turn fails: none of it stays. */
        s->now[U_ROTATION] = 0;
        s->now[U_INVERTX] = 1;
        ui_show_page(d, P_SCREEN_DIRECTION);
        fail_at = 2;
        watched = 1;
        for (n = 0; n < m->stores && (m->store[n].kind == US_TOUCH || m->store[n].kind == US_USER); ++n) {}
        if (n < m->stores) m->store[n].ask = 1;
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        check(n == m->stores || !m->store[n].ask, "what waited for the other devices is told after it",
              P_SCREEN_DIRECTION, 0);
        check(!half_seen, "half a turn never reaches the driver", P_SCREEN_DIRECTION, 0);
        watched = 0;
        check(!ui_ask_window() && values[m->device[d].store][U_ROTATION] == 180 &&
              !values[m->device[d].store][U_INVERTX] && !ui_changed(m), "half a turn goes back",
              P_SCREEN_DIRECTION, 0);
        /* A calibration has the screen when the old one is to come back. */
        s->now[U_ROTATION] = 0;
        ui_show_page(d, P_SCREEN_DIRECTION);
        key(w, VK_RETURN);
        busy = 1;
        said[0] = 0;
        if (ui_ask_window()) key(ui_ask_window(), VK_ESCAPE);
        check(said[0] && s->ask && s->now[U_ROTATION] == 180 && IsWindow(w), "a busy screen is told and OK does not close",
              P_SCREEN_DIRECTION, 0);
        said[0] = 0;
        key(w, VK_RETURN);
        check(said[0] && s->ask && IsWindow(w), "nor does a second OK", P_SCREEN_DIRECTION, 0);
        busy = 0;
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        check(!s->ask, "and asked again by Apply", P_SCREEN_DIRECTION, 0);
        /* The shown screen has it already, another one has not. */
        s->differs[U_ROTATION] = s->force[U_ROTATION] = 1;
        ui_show_page(d, P_SCREEN_DIRECTION);
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        check(ui_ask_window() != NULL, "another screen's turn is asked about too", P_SCREEN_DIRECTION, 0);
        if (ui_ask_window()) key(ui_ask_window(), VK_ESCAPE);
        s->differs[U_ROTATION] = 0;
        check(!ui_changed(m), "and goes back", P_SCREEN_DIRECTION, 0);
        /* A slider held while the focus goes elsewhere. */
        ui_show_page(d, P_SCREEN_TAP);
        SendMessageA(w, WM_LBUTTONDOWN, 0, MAKELONG(ui_px(200), ui_px(80)));
        before = s->now[U_HOLDTIME];
        key(w, VK_TAB);
        SendMessageA(w, WM_MOUSEMOVE, 0, MAKELONG(ui_px(300), ui_px(80)));
        check(s->now[U_HOLDTIME] > before, "the held slider moves", P_SCREEN_TAP, U_HOLDTIME);
        SendMessageA(w, WM_LBUTTONUP, 0, 0);
        before = s->now[U_HOLDTIME];
        SendMessageA(w, WM_MOUSEMOVE, 0, MAKELONG(ui_px(200), ui_px(80)));
        check(s->now[U_HOLDTIME] == before, "let go", P_SCREEN_TAP, U_HOLDTIME);
        /* Off by a time of 0, and on again. */
        s->now[U_HOLD] = 1;
        s->now[U_HOLDTIME] = 0;
        check(!ui_ticked(s, U_HOLD), "time 0 is off", P_SCREEN_TAP, U_HOLD);
        ui_tick_set(m, s, U_HOLD, 1);
        check(ui_ticked(s, U_HOLD) && s->now[U_HOLDTIME] == 900, "on again", P_SCREEN_TAP, U_HOLD);
        /* Edits of two pages are applied together. */
        s->now[U_HOLD] = 0;
        s->now[U_XMAX] = 60000;
        s->now[U_XMIN] = 60000;
        ui_show_page(d, P_SCREEN_TAP);
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        check(values[m->device[d].store][U_HOLD] == 1, "a fault stops all", P_SCREEN_FINE, U_XMAX);
        check(ui_window_view()->page == P_SCREEN_FINE, "goes to the fault", P_SCREEN_FINE, U_XMAX);
        s->now[U_XMAX] = 65535;
        s->now[U_XMIN] = 0;
        before = s->now[U_HOLDTIME];
        s->now[U_HOLDTIME] = 0x7FFFFFFFUL;
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        check(values[m->device[d].store][U_HOLD] == 1, "a number out of its range stops all too", P_SCREEN_TAP, U_HOLDTIME);
        s->now[U_HOLDTIME] = before;
        ui_show_page(d, P_SCREEN_FINE);
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        check(values[m->device[d].store][U_HOLD] == 0 && !ui_changed(m), "all pages applied",
              P_SCREEN_FINE, U_HOLD);
    }
    test_more(w, m);
    s = ui_store_of(m, US_USER);
    if (m->log_drivers[1]) {
        s->now[U_LOGLEVEL] = 2;
        ui_log_choose(m, s, 1);
        check(s->now[U_LOGLEVEL] == 1 && ui_changed(m), "the other driver's level", P_LOG, U_LOGLEVEL);
        s->now[U_LOGLEVEL] = 0;
        ui_show_page(m->devices - 1, P_LOG);
        SendMessageA(w, WM_SYSCHAR, 'a', 0);
        check(m->log_loaded[0] == 2 && m->log_loaded[1] == 0 && !ui_changed(m), "both levels saved",
              P_LOG, U_LOGLEVEL);
    }
    wsprintfA(line, in_front ? "%s in front: %u checks, %u faults\r\n" : "%s: %u checks, %u faults\r\n", pc, checks, faults);
    put_line(line);
    if (list_file != INVALID_HANDLE_VALUE) CloseHandle(list_file);
}

static const char *const file_list[][3] = {
    { "RDCHID.VXD", RDCH_PRODUCT_VERSION, "Touch pad, stick, mouse, I2C, serial" },
    { "PLAT.VXD", "0.2.1.0", "I2C controller" }, { "RDCMOU.DRV", RDCH_PRODUCT_VERSION, "Mouse driver" },
    { "rdctouch.sys", RDCH_PRODUCT_VERSION, "USB touch screen, pen" },
    { "rdcutpad.sys", RDCH_PRODUCT_VERSION, "USB touch pad" },
    { "rdcupad.sys", RDCH_PRODUCT_VERSION, "Game pad" },
    { "RDCHMON.EXE", RDCH_PRODUCT_VERSION, "Status icon" },
    { "RDCHCF32.EXE", RDCH_PRODUCT_VERSION, "This window" }
};

/* NAME of a switch /NAME=VALUE. */
static int option(const char *line, const char *name, char *value, unsigned size)
{
    const char *begin = line;
    unsigned n;
    int quoted;

    for (; *line; ++line) {
        for (n = 0; name[n] && (line[n] | 32) == name[n]; ++n) {}
        if (name[n]) continue;
        quoted = line > begin && line[-1] == '"';
        line += n;
        /* A path with a space stands in quotes, with its switch or by itself. */
        for (n = 0; *line && (quoted || *line != ' ') && n + 1 < size; ++line)
            if (*line == '"') quoted = !quoted;
            else value[n++] = *line;
        value[n] = 0;
        return 1;
    }
    return 0;
}

static int whole(const char *text)
{
    int n = 0;

    while (*text >= '0' && *text <= '9') n = n * 10 + *text++ - '0';
    return n;
}

int WINAPI WinMain(HINSTANCE module, HINSTANCE before, LPSTR line, int show)
{
    static char chosen[16], folder[MAX_PATH], look[16], test_file[MAX_PATH], number[16];
    unsigned n;
    struct ui_start start;

    (void)before;
    (void)show;
    instance = module;
    if (option(line, "/pc=", chosen, sizeof(chosen))) pc = chosen;
    option(line, "/look=", look, sizeof(look));
    if (!lstrcmpiA(look, "98")) {
        ui_colors = color_98;
        ui_face_name = "MS Sans Serif";
    } else if (!lstrcmpiA(look, "xp")) {
        ui_colors = color_xp;
    }
    if (option(line, "/dpi=", number, sizeof(number))) ui_other_dpi = whole(number);
    if (option(line, "/work=", number, sizeof(number))) {
        /* WIDTHxHEIGHT */
        ui_other_area.right = whole(number);
        for (n = 0; number[n] && number[n] != 'x'; ++n) {}
        if (number[n]) ui_other_area.bottom = whole(number + n + 1);
    }
    colors_16 = option(line, "/colors=", number, sizeof(number)) && whole(number) == 16;
    zero(&start, sizeof(start));
    start.instance = module;
    start.env = &demo;
    start.title = "RDC WinHID Settings " RDCH_PRODUCT_VERSION;
    start.kind = UD_KINDS;
    start.page = P_NONE;
    start.place = 0xff;
    start.action = UA_NONE;
    start.version = "RDC WinHID " RDCH_PRODUCT_VERSION;
    start.windows = "Windows:  Windows 98 Second Edition 4.10.2222 A";
    start.folder = "Installed in:  C:\\RDCHID";
    start.files = sizeof(file_list) / sizeof(file_list[0]);
    start.file = file_list;
    start.hidden = option(line, "/test=", test_file, sizeof(test_file)) ||
                   option(line, "/pictures=", folder, sizeof(folder));
    window = ui_open(&start);
    if (!window) return 1;
    if (test_file[0]) {
        /* As a person has it: shown, in front and with the keyboard. The test
         * programs are on a desktop that nobody sees (guard.c). */
        if (option(line, "/front=", number, sizeof(number))) {
            ShowWindow(window, SW_SHOW);
            SetForegroundWindow(window);
            SetFocus(window);
            in_front = GetActiveWindow() == window && GetFocus() == window;
        }
        test(window, test_file);
        return faults != 0;
    }
    if (start.hidden) {
        if (lstrlenA(folder) > MAX_PATH - 80) return 1;
        pictures(folder);
        return 0;
    }
    return ui_run();
}
