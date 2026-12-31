/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The engine's facts, plan and result as the codes of the Setup window
   (src/win32/setupwiz/wizdata.h). Nothing here changes the system. */
#include "s9xview.h"

static void zero(void *p, unsigned long n)
{
    unsigned char *b = p;
    while (n--) *b++ = 0;
}

static int rows_of(const struct s9x_eng *e, const char *id)
{
    const struct s9x_obj *o;
    for (o = e->rec.objs; o; o = o->next)
        if (s9x_ieq(o->component, id)) return 1;
    return 0;
}

/* ---- devices ---- */

static int kind_of_role(int role)
{
    switch (role) {
    case RK_R_PS2_POINTER: return WK_PS2;
    case RK_R_SMB_PAD: return WK_SMBUS;
    case RK_R_I2C_POINTER: return WK_I2C;
    case RK_R_USB_PAD: return WK_GAMEPAD;
    case RK_R_USB_TOUCHPAD: return WK_TOUCHPAD;
    }
    return WK_SCREEN;
}

static int kind_of_group(int group)
{
    return group == S9X_UNT_APPLE ? WK_APPLE : WK_PANELS;
}

static int kind_of_comp(int comp)
{
    return comp == S9X_C_I2C ? WK_I2C : comp == S9X_C_PADS ? WK_GAMEPAD :
           comp == S9X_C_TPADS ? WK_TOUCHPAD : WK_SCREEN;
}

/* The kind of the device at this Enum path, or -1. */
static int kind_of_path(const struct s9x_eng *e, const char *path)
{
    const struct s9x_obj *o;
    unsigned i;
    int g;
    if (s9x_istarts(path, "Enum\\")) path += 5;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (!s9x_ieq(d->path, path)) continue;
        if (d->kind == RDCHUP_PS2_MOUSE) return WK_PS2;
        if (d->kind == RDCHUP_SMBUS) return WK_SMBUS;
        for (g = 0; g < S9X_UNT_COUNT; g++)
            if (s9x_dev_matches(d, &e->comp[s9x_untried_comp(g)].untried)) return kind_of_group(g);
        if (d->touchscreen) return WK_SCREEN;
        if (d->touchpad) return WK_TOUCHPAD;
        break;
    }
    for (o = e->rec.objs; o; o = o->next) {
        if (o->kind != S9X_OBJ_DEVICE || !s9x_ieq(o->path, path)) continue;
        for (i = 1; i < S9X_C_COUNT; i++)
            if (e->comp[i].id && s9x_ieq(o->component, e->comp[i].id)) return kind_of_comp((int)i);
    }
    return -1;
}

static int why_code(const struct s9x_conn *c)
{
    static const struct { const char *key; int code; } whys[] = {
        { "WHY_KIT_I2C", WR_NO_FILE }, { "WHY_KIT_FILE", WR_NO_FILE }, { "WHY_OTHER_MOUSE", WR_SYSTEM_INI },
        { "WHY_NTKERN", WR_NTKERN }
    };
    unsigned i;
    for (i = 0; c->why && i < sizeof(whys) / sizeof(whys[0]); i++)
        if (s9x_ieq(c->why, whys[i].key)) return whys[i].code;
    switch (c->waits) {
    case S9X_WAITS_WINWDM: return WR_NEEDS_BOTH;
    case S9X_WAITS_OLD: return WR_WINWDM_OLD;
    case S9X_WAITS_USB: return WR_NEEDS_USB;
    case S9X_WAITS_BUS: return WR_I2C_DRIVER;
    }
    return WR_NONE;
}

static void add_line(char *out, unsigned size, const char *text)
{
    unsigned long n = s9x_len(out);
    if (n) {
        s9x_copy(out + n, (unsigned)(size - n), ", ");
        n = s9x_len(out);
    }
    s9x_copy(out + n, (unsigned)(size - n), text);
}

/* What Setup would put there: the INF of the row and its driver. */
static void row_files(const struct s9x_eng *e, int kind, char *out, unsigned size)
{
    const char *inf = 0;
    int comp = -1;
    switch (kind) {
    case WK_PS2: inf = "RDCMOU.INF"; break;
    case WK_SMBUS: inf = "RDCSMBD.INF"; break;
    case WK_I2C: comp = S9X_C_I2C; break;
    case WK_GAMEPAD: comp = S9X_C_PADS; break;
    case WK_TOUCHPAD: case WK_APPLE: comp = S9X_C_TPADS; break;
    case WK_SCREEN: case WK_PANELS: comp = S9X_C_USB; break;
    }
    if (comp >= 0) {
        unsigned i;
        for (i = 0; i < e->comp[comp].files.count; i++) add_line(out, size, e->comp[comp].files.id[i]);
        return;
    }
    if (inf) add_line(out, size, inf);
    add_line(out, size, "RDCHID.VXD");
}

static void row_device(struct s9x_eng *e, struct wiz_row *row, int device, int ours)
{
    const struct s9x_dev *d;
    char key[S9X_PATH], id[120];
    if (device < 0 || (unsigned)device >= e->devs.count) return;
    d = &e->devs.v[device];
    s9x_copy(row->driver, sizeof(row->driver), s9x_device_facts(e, d, row->name, id));
    s9x_copy(row->id, sizeof(row->id), id);
    s9x_copy(row->place, sizeof(row->place), d->path);
    if (ours) {
        row->server = WS_OURS;
        return;
    }
    if (!d->driver || !d->driver[0]) {
        row->server = WS_NONE;
        return;
    }
    row->server = WS_UNKNOWN;
    if (!s9x_join(key, sizeof(key), S9X_CLASS, d->driver) ||
        s9x_reg_string(e->sys, key, "ProviderName", row->maker, sizeof(row->maker)) != S9X_OK) {
        row->maker[0] = 0;
        return;
    }
    row->server = (unsigned char)(s9x_istarts(row->maker, "Microsoft") ? WS_WINDOWS : WS_MAKER);
}

static struct wiz_row *add_row(struct wiz_devices *d, int kind)
{
    struct wiz_row *row;
    if (d->rows == WIZ_ROWS) return 0;
    row = &d->row[d->rows++];
    row->kind = (unsigned char)kind;
    return row;
}

static void set_row(struct s9x_eng *e, struct wiz_row *row, const struct s9x_conn *c)
{
    row->on = (unsigned char)(c->on != 0);
    row->locked = (unsigned char)!c->usable;
    row->was = (unsigned char)c->installed;
    row->found = (unsigned char)(c->found > 0 ? WF_FOUND : c->found < 0 ? WF_BLIND : WF_MISSING);
    row->count = (WORD)c->devices;
    row->reason = (unsigned char)why_code(c);
    row_device(e, row, c->device, c->installed);
    if (c->installed && c->device < 0) {
        row->server = WS_OURS;
        /* A USB device that is not plugged in keeps its driver. */
        if (!c->found && (row->kind == WK_GAMEPAD || row->kind == WK_TOUCHPAD || row->kind == WK_SCREEN)) {
            row->server = WS_OURS_AWAY;
            if (!row->reason) row->reason = WR_AWAY;
        }
    }
    if (row->kind == WK_I2C && !c->found && !c->blind && !e->comp[S9X_C_I2C].detected && !e->foreign_mouse)
        row->reason = WR_NO_I2C;
    if (row->reason) return;
    if (row->kind == WK_SMBUS && c->found < 0) row->reason = WR_SMBUS_LATER;
    else if (row->kind == WK_GAMEPAD && !c->found && c->usable) row->reason = WR_LOOK_HARDER;
}

static void ticks(struct s9x_eng *e, struct wiz_devices *d)
{
    static struct s9x_conn c;
    struct s9x_untried u;
    unsigned n;
    int conns = s9x_conn_count(e), on, usable;
    char port[8], controller[16];
    for (n = 0; n < d->rows; n++) {
        struct wiz_row *row = &d->row[n];
        if ((int)n < conns) {
            s9x_conn_row(e, (int)n, &c);
            row->on = (unsigned char)(c.on != 0);
            row->locked = (unsigned char)!c.usable;
        } else if ((int)n < conns + s9x_untried_count(e)) {
            s9x_untried_row(e, (int)n - conns, &u);
            row->on = (unsigned char)(u.on != 0);
            row->locked = (unsigned char)!u.usable;
        } else {
            s9x_serial_row(e, &on, &usable, port, controller);
            row->on = (unsigned char)(on != 0);
            row->locked = (unsigned char)!usable;
        }
    }
}

static void port_state(struct s9x_eng *e, struct wiz_devices *d)
{
    d->port_state = WQ_GOOD;
    if (!d->ports) d->port_state = WQ_NONE;
    else if (d->port < d->ports && !s9x_serial_port_ok(e, d->port_name[d->port])) d->port_state = WQ_CLOSED;
}

void s9x_view_port(struct s9x_eng *e, const struct wiz_devices *d)
{
    unsigned serial = (unsigned)(s9x_conn_count(e) + s9x_untried_count(e));
    if (serial < d->rows && d->port < d->ports && d->controller < wiz_controller_count())
        s9x_serial_choose(e, d->row[serial].on, d->port_name[d->port], wiz_controllers[d->controller]);
}

static void ticked(struct wiz_devices *d, unsigned changed)
{
    struct s9x_eng *e = d->context;
    int conns = s9x_conn_count(e), on;
    if (changed >= d->rows) return;
    on = d->row[changed].on;
    if ((int)changed < conns) s9x_conn_toggle(e, (int)changed, on);
    else if ((int)changed < conns + s9x_untried_count(e)) s9x_untried_choose(e, (int)changed - conns, on);
    else s9x_view_port(e, d);
    ticks(e, d);
}

static void port_chosen(struct wiz_devices *d)
{
    struct s9x_eng *e = d->context;
    s9x_view_port(e, d);
    port_state(e, d);
    ticks(e, d);
}

void s9x_view_devices(struct s9x_eng *e, struct wiz_devices *d)
{
    static struct s9x_conn c;
    struct s9x_untried u;
    struct wiz_row *row;
    char port[8], controller[16];
    unsigned at = 0, i;
    int n, on, usable;

    zero(d, sizeof(*d));
    d->context = e;
    d->ticked = ticked;
    d->port_chosen = port_chosen;
    for (n = 0; n < s9x_conn_count(e); n++) {
        s9x_conn_row(e, n, &c);
        row = add_row(d, kind_of_role(c.role));
        if (!row) return;
        set_row(e, row, &c);
        row_files(e, row->kind, row->files, sizeof(row->files));
        if (c.waits == S9X_WAITS_WINWDM && e->family != RK_F_95) row->reason = WR_NEEDS_WINWDM;
    }
    for (n = 0; n < s9x_untried_count(e); n++) {
        s9x_untried_row(e, n, &u);
        row = add_row(d, kind_of_group(u.group));
        if (!row) return;
        row->on = (unsigned char)(u.on != 0);
        row->locked = (unsigned char)!u.usable;
        row->was = (unsigned char)u.installed;
        row->found = (unsigned char)(u.found ? WF_FOUND : WF_MISSING);
        row->reason = (unsigned char)(u.installed ? WR_INSTALLED : WR_NONE);
        row_device(e, row, u.device, u.installed);
        row_files(e, row->kind, row->files, sizeof(row->files));
    }
    row = add_row(d, WK_SERIAL);
    if (!row) return;
    s9x_serial_row(e, &on, &usable, port, controller);
    row->found = WF_BLIND;
    row->on = (unsigned char)(on != 0);
    row->locked = (unsigned char)!usable;
    row->was = (unsigned char)(on && e->rec.exists && !e->serial);
    if (e->foreign_mouse) row->reason = WR_SYSTEM_INI;
    row_files(e, WK_SERIAL, row->files, sizeof(row->files));
    while (d->ports < WIZ_PORTS && s9x_serial_port_at(e, &at, d->port_name[d->ports])) {
        if (s9x_ieq(d->port_name[d->ports], port)) d->port = d->ports;
        d->ports++;
    }
    /* The port in use stays in the list when Windows does not name it now. */
    for (i = 0; i < d->ports && !s9x_ieq(d->port_name[i], port); i++)
        ;
    if (on && i == d->ports && d->ports < WIZ_PORTS) {
        s9x_copy(d->port_name[d->ports], sizeof(d->port_name[0]), port);
        d->port = d->ports++;
    }
    for (i = 0; i < wiz_controller_count(); i++)
        if (s9x_ieq(wiz_controllers[i], controller)) d->controller = i;
    port_state(e, d);
}

/* ---- items ---- */

static struct wiz_item *item(struct wiz_item *v, unsigned *n, unsigned char *omitted, int what, int thing, int kind)
{
    struct wiz_item *i;
    if (*n == WIZ_ITEMS) {
        if (omitted) *omitted = 1;
        return 0;
    }
    i = &v[(*n)++];
    i->what = (unsigned char)what;
    i->thing = (unsigned char)thing;
    i->kind = (unsigned char)kind;
    return i;
}

/* ---- the first page ---- */

static unsigned long part(const char **p)
{
    unsigned long v = 0;
    while (**p >= '0' && **p <= '9') v = v * 10 + (unsigned long)(*(*p)++ - '0');
    if (**p == '.') ++*p;
    return v;
}

/* -1, 0 or 1 as version a is older than b, the same or newer. */
static int version_order(const char *a, const char *b)
{
    int i;
    for (i = 0; i < 4; i++) {
        unsigned long x = part(&a), y = part(&b);
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

void s9x_view_start(struct s9x_eng *e, struct wiz_state *s)
{
    static struct s9x_conn c;
    struct s9x_untried u;
    char port[8], controller[16];
    int n, on, usable, order = 0, cut = 0;
    struct wiz_item *i;

    zero(s, sizeof(*s));
    s9x_copy(s->package, sizeof(s->package), RDCH_PRODUCT_VERSION);
    s9x_copy(s->folder, sizeof(s->folder), e->folder);
    if (e->rec.exists) {
        const char *phase = e->rec.phase ? e->rec.phase : "";
        s9x_copy(s->version, sizeof(s->version), e->rec.version ? e->rec.version : "");
        if (s->version[0]) order = version_order(s->version, RDCH_PRODUCT_VERSION);
        /* A failed run that was undone whole has its record of before. */
        cut = s9x_ieq(phase, "removing") ? WW_CUT_REMOVE :
              s9x_ieq(phase, "applying") || s9x_ieq(phase, "failed") ? WW_CUT_INSTALL : 0;
        s->was = (unsigned char)(cut ? cut : order < 0 ? WW_OLDER : WW_SAME);
    }
    /* The record does not say what an update that was cut had begun from. */
    s->no_undo = (unsigned char)(cut != WW_CUT_INSTALL || !e->rec.first);
    for (n = 0; n < s9x_conn_count(e); n++) {
        s9x_conn_row(e, n, &c);
        if (c.found > 0 && c.usable) s->found++;
        if (c.installed)
            item(s->item, &s->items, 0, cut ? 2 : 0, WH_DEVICE, kind_of_role(c.role));
        else if (c.found > 0 && c.usable && e->rec.exists && !cut)
            item(s->item, &s->items, 0, 1, WH_DEVICE, kind_of_role(c.role));
    }
    for (n = 0; n < s9x_untried_count(e); n++) {
        s9x_untried_row(e, n, &u);
        if (u.found && u.usable) s->found++;
        if (u.installed) item(s->item, &s->items, 0, cut ? 2 : 0, WH_DEVICE, kind_of_group(u.group));
    }
    if (e->rec.exists && s9x_serial_served(e)) {
        s9x_serial_row(e, &on, &usable, port, controller);
        i = item(s->item, &s->items, 0, cut ? 2 : 0, WH_DEVICE, WK_SERIAL);
        if (i) s9x_copy(i->text, sizeof(i->text), port);
    }
    s->task = (unsigned char)(e->uninstall ? WT_REMOVE : !e->rec.exists ? WT_INSTALL :
                              cut == WW_CUT_REMOVE ? WT_REMOVE : cut ? WT_FINISH :
                              s->was == WW_OLDER ? WT_UPDATE : WT_CHANGE);
}

/* ---- the folder ---- */

static int judge(struct wiz_folder *f, const char *path)
{
    /* The first codes are the same in both (record 0050). */
    enum setup_folder_code code = s9x_folder_choose(f->context, path);
    return code <= FOLDER_SHARED ? (int)code : code == FOLDER_MOVE ? WD_HELD : WD_UNREAD;
}

void s9x_view_folder(struct s9x_eng *e, struct wiz_folder *f)
{
    int fixed;
    zero(f, sizeof(*f));
    f->context = e;
    f->judge = judge;
    s9x_copy(f->path, sizeof(f->path), s9x_folder_shown(e, &fixed));
    s9x_folder_default(e, f->suggested, sizeof(f->suggested));
}

/* ---- the plan ---- */

static int plan_item(struct wiz_plan *p, int what, int thing, int kind)
{
    return item(p->item, &p->items, &p->omitted, what, thing, kind) != 0;
}

static void removal_items(struct s9x_eng *e, struct wiz_plan *p)
{
    unsigned i;
    struct s9x_untried u;
    int n;
    if (e->plan->ps2_count) plan_item(p, WP_REMOVE, WH_DEVICE, WK_PS2);
    if (e->plan->smbus_count) plan_item(p, WP_REMOVE, WH_DEVICE, WK_SMBUS);
    for (i = 1; i < S9X_C_COUNT; i++) {
        if (i == S9X_C_I2C && e->platform_setup_record) continue;
        if (e->comp[i].name && rows_of(e, e->comp[i].id)) plan_item(p, WP_REMOVE, WH_DEVICE, kind_of_comp((int)i));
    }
    for (n = 0; n < s9x_untried_count(e); n++) {
        s9x_untried_row(e, n, &u);
        if (u.installed) plan_item(p, WP_REMOVE, WH_DEVICE, kind_of_group(u.group));
    }
    if (s9x_serial_served(e)) plan_item(p, WP_REMOVE, WH_DEVICE, WK_SERIAL);
    if (rows_of(e, "app") || rows_of(e, "status")) plan_item(p, WP_REMOVE, WH_PROGRAMS, 0);
}

static void install_items(struct s9x_eng *e, struct wiz_plan *p)
{
    unsigned i;
    int g, again = p->task == WT_UPDATE || p->task == WT_REPAIR || p->task == WT_FINISH;
    char port[8], controller[16];
    int on, usable;

    /* The planner counts only what has to be bound; what is bound stays. */
    if (e->opt->vxdonly != 1) {
        unsigned bound = s9x_parts_now(e) & ~e->retire;
        if (bound & S9X_P_PS2) plan_item(p, again ? WP_AGAIN : WP_STAYS, WH_DEVICE, WK_PS2);
        else if (e->plan->ps2_count && !(e->retire & S9X_P_PS2)) plan_item(p, WP_INSTALL, WH_DEVICE, WK_PS2);
        if (bound & S9X_P_SMBUS) plan_item(p, again ? WP_AGAIN : WP_STAYS, WH_DEVICE, WK_SMBUS);
        else if (e->plan->smbus_target_count && !(e->retire & S9X_P_SMBUS)) plan_item(p, WP_INSTALL, WH_DEVICE, WK_SMBUS);
    }
    if (e->retire & S9X_P_PS2) plan_item(p, WP_REMOVE, WH_DEVICE, WK_PS2);
    if (e->retire & S9X_P_SMBUS) plan_item(p, WP_REMOVE, WH_DEVICE, WK_SMBUS);
    for (i = 1; i < S9X_C_COUNT; i++) {
        const struct s9x_comp *c = &e->comp[i];
        int recorded = c->id && rows_of(e, c->id), what;
        if (!c->offered) continue;
        if (!c->selected) {
            if (recorded && e->opt->vxdonly != 1) plan_item(p, WP_REMOVE, WH_DEVICE, kind_of_comp((int)i));
            continue;
        }
        what = recorded ? c->install && again ? WP_AGAIN : WP_STAYS : WP_INSTALL;
        /* Only its untried group was asked for. */
        g = i == S9X_C_USB ? S9X_UNT_PANELS : i == S9X_C_TPADS ? S9X_UNT_APPLE : -1;
        if (g >= 0 && c->take_untried) plan_item(p, what, WH_DEVICE, kind_of_group(g));
        if (g < 0 || !c->take_untried || c->detected) plan_item(p, what, WH_DEVICE, kind_of_comp((int)i));
        if (what == WP_INSTALL) {
            if (i == S9X_C_TPADS) p->notes |= WN_LATER_PAD;
            if (i == S9X_C_USB) p->notes |= WN_LATER_SCREEN;
#ifdef S9X_FAMILY_95
            if (i == S9X_C_PADS && !e->joy.files) {
                plan_item(p, WP_INSTALL, WH_JOYSTICK, 0);
                p->notes |= WN_CD;
            }
#endif
        }
    }
    s9x_serial_row(e, &on, &usable, port, controller);
    if (on && e->serial >= 0) {
        if (plan_item(p, e->serial > 0 ? WP_INSTALL : again ? WP_AGAIN : WP_STAYS, WH_DEVICE, WK_SERIAL))
            s9x_copy(p->item[p->items - 1].text, sizeof(p->item[0].text), port);
    } else if (e->serial < 0 && s9x_serial_there(e)) plan_item(p, WP_REMOVE, WH_DEVICE, WK_SERIAL);
    if (e->app_install || e->mon_install || rows_of(e, "app") || rows_of(e, "status"))
        plan_item(p, rows_of(e, "app") || rows_of(e, "status") ? again ? WP_AGAIN : WP_STAYS : WP_INSTALL, WH_PROGRAMS, 0);
}

void s9x_view_plan(struct s9x_eng *e, struct wiz_plan *p)
{
    unsigned i, input = 0;
    int task = p->task, purge = p->purge;

    zero(p, sizeof(*p));
    p->task = (unsigned char)task;
    p->purge = (unsigned char)purge;
    p->details = e->plan_text.data;
    s9x_copy(p->from, sizeof(p->from), e->rec.version ? e->rec.version : "");
    s9x_copy(p->to, sizeof(p->to), RDCH_PRODUCT_VERSION);
    s9x_copy(p->folder, sizeof(p->folder), e->folder);
    if (e->plan) {
        if (e->uninstall) removal_items(e, p);
        else install_items(e, p);
    }
    if (plan_item(p, e->uninstall ? WP_REMOVE : e->rec.exists ? WP_STAYS : WP_INSTALL, WH_FOLDER, 0))
        s9x_copy(p->item[p->items - 1].text, sizeof(p->item[0].text), e->folder);
    /* A device that comes or goes does so when Windows starts; the same
       files once more can be in place already. */
    p->notes |= WN_RESTART_MAYBE;
    for (i = 0; i < p->items; i++)
        if (p->item[i].thing == WH_DEVICE && (p->item[i].what == WP_INSTALL || p->item[i].what == WP_REMOVE))
            p->notes = (p->notes & ~WN_RESTART_MAYBE) | WN_RESTART;
    for (i = 0; i < p->items; i++)
        if (p->item[i].thing == WH_DEVICE && p->item[i].what != WP_STAYS &&
            (p->item[i].kind == WK_PS2 || p->item[i].kind == WK_SMBUS || p->item[i].kind == WK_I2C)) input = 1;
    if (input) p->notes |= WN_SILENT;
    if (e->foreign_mouse && !e->uninstall) p->notes |= WN_MOUSE_LEFT;
    if (e->lost_count || e->lost.len) p->notes |= WN_LOST;
}

unsigned s9x_view_steps(const struct s9x_eng *e)
{
    unsigned steps = 1U << WZ_LOOK | 1U << WZ_DISK;
    if (e->uninstall) return steps | 1U << WZ_BACK | 1U << WZ_FILES;
    return steps | 1U << WZ_KEEP | 1U << WZ_COPY | 1U << WZ_DRIVERS | 1U << WZ_PROGRAMS;
}

/* ---- the result ---- */

/* The report's lines by how they begin; the longer of two alike comes first. */
static const struct {
    const char *begins;
    unsigned char is, cause;
} lines[] = {
    { "Kept (not Setup's)", WI_LEFT, WC_FILE_KEPT },
    { "Kept (a joystick you set up uses it)", WI_LEFT, WC_IN_USE },
    { "Kept (staged copy changed", WI_LEFT, WC_CHANGED },
    { "Kept (", WI_LEFT, WC_CHANGED },
    { "Left (", WI_LEFT, WC_CHANGED },
    { "Left alone (another driver serves it)", WI_LEFT, WC_IN_USE },
    { "Left as it is", WI_LEFT, WC_CHANGED },
    { "Left to the platform's Setup", WI_LEFT, WC_IN_USE },
    { "Class key now in use by another device", WI_LEFT, WC_IN_USE },
    { "Still used by a device", WI_LEFT, WC_IN_USE },
    { "Not handed back yet", WI_LEFT, WC_INF },
    { "Could not hand back", WI_LEFT, WC_FAILED },
    { "Its original driver is no longer installed", WI_LEFT, WC_NOT_FOUND },
    { "Could not restore", WI_LEFT, WC_FAILED },
    { "Not put back as it was", WI_LEFT, WC_FAILED },
    { "Not undone", WI_LEFT, WC_FAILED },
    { "Could not remove", WI_LEFT, WC_FAILED },
    { "The original of a file that could not be put back stays in", WI_LEFT, WC_FILE_KEPT },
    { "No copy could be made, so it stays", WI_LEFT, WC_DISK },
    { "Not finished by a stopped Setup, or changed since", WI_LEFT, WC_CHANGED },
    { "A copy of it is kept as", WI_KEPT, WC_NONE },
    { "Copies Setup made of files it did not know stay in", WI_KEPT, WC_NONE },
    { "Still to be replaced at the next start", WI_WAITS, WC_NONE },
    { "No I2C controller is bound to the bus driver yet", WI_WAITS, WC_NONE },
    { "Setup found no I2C controller that it supports", WI_NOT, WC_NO_I2C },
    { "The installed I2C bus driver is not Setup's and too old", WI_NOT, WC_FILE_KEPT },
    { "Start menu items not added", WI_NOT, WC_NOT_FOUND },
    { "Start menu item not added", WI_NOT, WC_COPY },
    { "Not started with Windows (no Startup folder)", WI_NOT, WC_NOT_FOUND },
    { "Could not place", WI_NOT, WC_COPY },
    { "Could not copy into the install directory", WI_NOT, WC_COPY },
    { "Copy failed its hash check", WI_NOT, WC_COPY },
    { "Does not match the package", WI_NOT, WC_COPY },
    { "Could not write", WI_NOT, WC_DISK },
    { "Could not read", WI_NOT, WC_DISK },
    { "Changed since it was read", WI_NOT, WC_CHANGED },
    { "Changed while Setup ran", WI_NOT, WC_CHANGED },
    { "Could not tell what the device installer wrote", WI_NOT, WC_FAILED },
    { "Device install failed", WI_NOT, WC_FAILED },
    { "Not bound as the INF writes it", WI_NOT, WC_NOT_TAKEN },
    { "Static install failed", WI_NOT, WC_FAILED },
    { "Static registration missing", WI_NOT, WC_FAILED },
    { "Not installed now", WI_NOT, WC_FAILED },
    { "Step failed", WI_NOT, WC_FAILED },
    { "Not finished; run Setup again", WI_NOT, WC_FAILED },
    { "The joystick device for the game pads is missing", WI_NOT, WC_NOT_FOUND },
    { "The driver did not start", WI_NOT, WC_NOT_STARTED }
};

int s9x_view_line(const char *what, unsigned char *is, unsigned char *cause)
{
    unsigned i;
    for (i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
        if (s9x_istarts(what, lines[i].begins)) {
            *is = lines[i].is;
            *cause = lines[i].cause;
            return 1;
        }
    *is = WI_LEFT;
    *cause = WC_FAILED;
    return 0;
}

void s9x_view_note(struct s9x_eng *e, const char *what, const char *path)
{
    struct s9x_said *s;
    /* The step's name is for the log; the lines before it say what failed. */
    if (s9x_istarts(what, "Step failed")) return;
    if (e->said_count == S9X_SAID) {
        e->said_more = 1;
        return;
    }
    s = &e->said[e->said_count++];
    s9x_view_line(what, &s->what, &s->cause);
    s9x_copy(s->path, sizeof(s->path), path ? path : "");
}

/* A failure of this kind is among the lines. */
static int kind_failed(const struct wiz_result *r, int kind)
{
    unsigned i;
    for (i = 0; i < r->items; i++)
        if (r->item[i].thing == WH_DEVICE && r->item[i].kind == kind &&
            (r->item[i].what == WI_NOT || r->item[i].what == WI_LEFT)) return 1;
    return 0;
}

void s9x_view_result(struct s9x_eng *e, int code, const struct wiz_plan *plan, struct wiz_result *r)
{
    unsigned i;
    struct wiz_item *n;

    zero(r, sizeof(*r));
    r->task = plan->task;
    r->code = (unsigned char)code;
    /* Not while Windows is still at a device. */
    r->restart = (unsigned char)(e->asks != 0 && e->take_out != 1 && (code == 3 || !e->helper_pending));
    r->outcome = (unsigned char)(e->helper_pending ? WO_STILL_BUSY :
                 code == 0 || code == 3 ? WO_DONE :
                 e->manual.len ? WO_BY_HAND :
                 code == 4 ? WO_PART :
                 e->undo_stuck || e->out.restart ? WO_UNDOING : WO_UNDONE);
    /* The restart undoes only what waits in WININIT.INI. */
    if (r->outcome == WO_UNDOING && !e->out.restart) r->outcome = WO_FAILED;
    r->nothing_changed = (unsigned char)(!e->changes && !e->out.changed && (code == 1 || code == 2));
    s9x_copy(r->folder, sizeof(r->folder), e->folder);
    r->omitted = (unsigned char)(e->said_more != 0);
    for (i = 0; i < e->said_count; i++) {
        const struct s9x_said *s = &e->said[i];
        int kind = s->cause == WC_NO_I2C ? WK_I2C : kind_of_path(e, s->path);
        if (kind >= 0 && kind_failed(r, kind)) continue;
        n = item(r->item, &r->items, &r->omitted, s->what, kind >= 0 ? WH_DEVICE : WH_FILE, kind >= 0 ? kind : 0);
        if (!n) break;
        n->cause = s->cause;
        s9x_copy(n->text, sizeof(n->text), s->path);
    }
    if (code == 2) {
        r->advice = (unsigned char)(e->take_out == 1 ? WV_TAKE_OUT : e->out.restart ? WV_RESTART_RERUN : WV_RERUN);
        r->more = e->manual.len ? e->manual.data : 0;
        return;
    }
    for (i = 0; i < plan->items; i++) {
        const struct wiz_item *p = &plan->item[i];
        int what = p->what == WP_INSTALL || p->what == WP_AGAIN ? WI_DONE :
                   p->what == WP_REMOVE ? p->thing == WH_DEVICE ? WI_GIVEN_BACK : WI_REMOVED : -1;
        if (what < 0 || (p->thing == WH_DEVICE && kind_failed(r, p->kind))) continue;
        n = item(r->item, &r->items, &r->omitted, what, p->thing, p->kind);
        if (!n) break;
        s9x_copy(n->text, sizeof(n->text), p->text);
    }
    r->more = e->manual.len ? e->manual.data : 0;
    r->advice = (unsigned char)(e->helper_pending ? WV_WAIT : e->take_out == 1 ? WV_TAKE_OUT :
                                e->take_out ? WV_RESTART_RERUN :
                                e->manual.len ? WV_BY_HAND :
                                code == 4 ? e->uninstall ? WV_REMOVE_AGAIN : WV_RESTART_RERUN : WV_NONE);
    r->can_open = (unsigned char)(!e->uninstall && !r->restart && (e->app_install || rows_of(e, "app")));
}

/* ---- Setup goes no further ---- */

void s9x_view_stop(struct s9x_eng *e, const char *text, struct wiz_stop *s)
{
    static const struct {
        const char *begins;
        int code, again;
    } stops[] = {
        { "This Setup is for Windows", WX_WRONG_FOLDER, 0 },
        { "Setup could not read this system's settings", WX_UNREADABLE, 1 },
        { "No RDC WinHID installation was found", WX_NOT_INSTALLED, 0 },
        { "These switches cannot be used together", WX_OPTIONS, 0 },
        { "The package is incomplete or damaged", WX_PACKAGE, 0 },
        { "This copy of Setup only removes", WX_TEXT, 0 },
        { "Another RDC WinHID Setup is running", WX_OTHER_SETUP, 1 },
        { "An earlier RDC WinHID Setup may still be installing", WX_RESTART, 0 },
        { S9X_TEXT_QUEUED, WX_RESTART, 0 },
        { "The system changed; review the plan again", WX_CHANGING, 1 },
        { "A saved original is missing", WX_ORIGINAL, 0 },
        { "RDC WinHID in this folder is newer", WX_NEWER, 0 }
    };
    unsigned i;
    enum setup_folder_code code;

    zero(s, sizeof(*s));
    s->code = WX_TEXT;
    s->text = text;
    s->changed = (unsigned char)(e->changes != 0);
    for (i = 0; i < sizeof(stops) / sizeof(stops[0]); i++)
        if (s9x_istarts(text, stops[i].begins)) {
            s->code = (unsigned char)stops[i].code;
            /* The engine reads a changing system again by itself; the others
               can pass while the page is open. */
            s->again = (unsigned char)stops[i].again;
            break;
        }
    s->restart = (unsigned char)(s->code == WX_RESTART);
    for (code = FOLDER_HELD; code < FOLDER_CODES; code++) {
        if (!s9x_istarts(text, setup_folder_sentence(code))) continue;
        s->code = (unsigned char)(code == FOLDER_MOVE ? WX_FOLDER_MOVE :
                                  code == FOLDER_GONE || code == FOLDER_RENAMED ? WX_FOLDER_GONE : WX_FOLDER);
        s->folder = (unsigned char)(code <= FOLDER_SHARED ? (int)code : WD_GOOD);
        s9x_copy(s->a, sizeof(s->a), s->code == WX_FOLDER && e->opt->folder[0] ? e->opt->folder : e->folder);
    }
    if (s->code == WX_PACKAGE && e->kit_failure) s9x_copy(s->a, sizeof(s->a), e->kit_failure);
    if (s->code == WX_NEWER) {
        s9x_copy(s->a, sizeof(s->a), e->rec.version ? e->rec.version : "");
        s9x_copy(s->b, sizeof(s->b), RDCH_PRODUCT_VERSION);
    }
    if (s->code == WX_WRONG_FOLDER) {
        s9x_copy(s->a, sizeof(s->a), s9x_ieq(S9X_FOLDER, "95") ? "Windows 95" : "Windows 98 and Me");
        s9x_copy(s->b, sizeof(s->b), "Windows ");
        s9x_copy(s->b + 8, sizeof(s->b) - 8, e->env->version_number);
    }
}
