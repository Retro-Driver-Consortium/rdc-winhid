/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The choice of drivers by device kind (record 0011 section 3.5, record
   0033 section 5.1): the facts and the record as the shared resolver takes
   them, what its answer means for this Setup's components, the rows as
   text, and the two settings that keep a shared driver from serving a kind
   the user left out. */
#include "s9xeng.h"
#include "apple-id.h"

#define VXD "RDCHID.VXD"
#define I2C_CONTROLLER "I2C controller found. Cannot be detected. Select it if the device is connected."
#define POINTER_KINDS (RK_BIT(RK_K_TOUCHPAD) | RK_BIT(RK_K_MOUSE))

/* ---- the record's values ---- */

static int span_eq(struct s9x_span s, const char *name)
{
    return s9x_span_is(s, name);
}

/* The next element of a comma list; 0 at the end. */
static int element(const char **p, struct s9x_span *s)
{
    const char *b = *p;
    if (!b || !*b) return 0;
    while (**p && **p != ',') (*p)++;
    *s = s9x_trim(b, (unsigned long)(*p - b));
    if (**p) (*p)++;
    return 1;
}

/* A name this Setup does not know is one of a later release: skipped. */
static unsigned kinds_parse(const char *text)
{
    unsigned kinds = 0;
    struct s9x_span s;
    int k;
    while (element(&text, &s))
        for (k = 0; k < RK_KIND_COUNT; k++)
            if (span_eq(s, rk_kind_token(k))) kinds |= RK_BIT(k);
    return kinds;
}

static void kinds_text(struct s9x_buf *b, unsigned kinds)
{
    int k;
    for (k = 0; k < RK_KIND_COUNT; k++) {
        if (!(kinds & RK_BIT(k))) continue;
        if (b->len) s9x_buf_add(b, ",", 1);
        s9x_buf_str(b, rk_kind_token(k));
    }
}

static void routes_parse(const char *text, unsigned *routes)
{
    struct s9x_span s, kind, role;
    unsigned long i;
    int k, r;
    while (element(&text, &s)) {
        for (i = 0; i < s.n && s.p[i] != ':'; i++) {}
        if (i == s.n) continue;
        kind.p = s.p;
        kind.n = i;
        role.p = s.p + i + 1;
        role.n = s.n - i - 1;
        for (k = 0; k < RK_KIND_COUNT; k++)
            for (r = 0; r < RK_ROLE_COUNT; r++)
                if (span_eq(kind, rk_kind_token(k)) && span_eq(role, rk_role_name(r)))
                    routes[r] |= RK_BIT(k);
    }
}

static void routes_text(struct s9x_buf *b, const unsigned *routes)
{
    int k, r;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        for (k = 0; k < RK_KIND_COUNT; k++) {
            if (!(routes[r] & RK_BIT(k))) continue;
            if (b->len) s9x_buf_add(b, ",", 1);
            s9x_buf_str(b, rk_kind_token(k));
            s9x_buf_add(b, ":", 1);
            s9x_buf_str(b, rk_role_name(r));
        }
}

static int take_text(struct s9x_buf *b, char **field)
{
    int ok = !b->failed && s9x_set(b->sys, field, b->data);
    s9x_buf_free(b);
    return ok;
}

/* ---- what is there now ---- */

static int comp_in(const struct s9x_eng *e, unsigned long comps, const char *name)
{
    int i = rk_component_index(e->family, name);
    return i >= 0 && (comps & (1UL << i)) != 0;
}

static int file_row(struct s9x_eng *e, const char *dir, const char *name)
{
    char path[S9X_PATH];
    return s9x_join(path, sizeof(path), dir, name) && s9x_rec_find(&e->rec, S9X_OBJ_FILE, path) != 0;
}

static int row_of(const struct s9x_eng *e, const char *component)
{
    const struct s9x_obj *o;
    for (o = e->rec.objs; o; o = o->next)
        if (s9x_ieq(o->component, component)) return 1;
    return 0;
}

static int device_row(const struct s9x_eng *e, const char *inf)
{
    const struct s9x_obj *o;
    for (o = e->rec.objs; o; o = o->next)
        if (o->kind == S9X_OBJ_DEVICE && o->inf && s9x_ieq(s9x_base(o->inf), inf)) return 1;
    return 0;
}

static int bound(const struct s9x_dev *d)
{
    return d->devloader && s9x_ieq(s9x_base(d->devloader), VXD);
}

/* The parts of the pointing component that are installed now, read from
   the live system as much as from the record: a run that stopped leaves
   them apart. */
static unsigned parts_now(struct s9x_eng *e)
{
    struct s9x_span v;
    char path[S9X_PATH], mark[8];
    unsigned parts = 0, i;

    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (bound(d) && d->kind == RDCHUP_PS2_MOUSE) parts |= S9X_P_PS2;
        if (bound(d) && d->kind == RDCHUP_SMBUS) parts |= S9X_P_SMBUS;
        /* One a stopped run was still handing back. */
        if (d->kind == RDCHUP_SMBUS && s9x_join(path, sizeof(path), S9X_ENUM, d->path) &&
            s9x_reg_string(e->sys, path, RDCHUP_HANDBACK, mark, sizeof(mark)) == S9X_OK)
            parts |= S9X_P_SMBUS;
    }
    if (file_row(e, e->env->sysdir, "RDCMOU.DRV") ||
        (s9x_ini_get(e->system_ini, "boot", "mouse.drv", &v) && span_eq(v, "rdcmou.drv")))
        parts |= S9X_P_MOUSE;
    if (file_row(e, e->env->sysdir, "RDCWHL.EXE")) parts |= S9X_P_WHEEL;
    if (file_row(e, e->env->sysdir, VXD) ||
        (s9x_reg_string(e->sys, S9X_VXD_KEY, "StaticVxD", path, sizeof(path)) == S9X_OK &&
         s9x_ieq(s9x_base(path), VXD)))
        parts |= S9X_P_VXD;
    return parts;
}

/* The Options value's token name, with any blank, comma, '/' or '-' before
   it: the offset where it starts and its length, or 0. */
static int option_at(const char *opts, const char *name, unsigned long *at, unsigned long *len)
{
    unsigned long i = 0, s, m = s9x_len(name);
    while (opts[i]) {
        s = i;
        while (opts[i] == ' ' || opts[i] == '\t' || opts[i] == ',') i++;
        if (opts[i] == '/' || opts[i] == '-') i++;
        if (s9x_ieqn(opts + i, name, m) &&
            (!opts[i + m] || opts[i + m] == ' ' || opts[i + m] == '\t' || opts[i + m] == ',')) {
            *at = s;
            *len = i + m - s;
            return 1;
        }
        while (opts[i] && opts[i] != ' ' && opts[i] != '\t' && opts[i] != ',') i++;
    }
    return 0;
}

static int notp_set(struct s9x_eng *e)
{
    char opts[S9X_PATH];
    unsigned long at, n;
    return s9x_reg_string(e->sys, S9X_SETTINGS_KEY, "Options", opts, sizeof(opts)) == S9X_OK &&
           option_at(opts, "NOTP", &at, &n);
}

/* ---- the resolver's input ---- */

static void state(struct s9x_eng *e, int role, int st, const char *why)
{
    e->kin.route[role] = (unsigned char)st;
    e->kin.why[role] = why;
}

static void detect_ps2(struct s9x_eng *e)
{
    struct rk_input *in = &e->kin;
    unsigned i, smbus = 0;

    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (!d->present) continue;
        if (d->kind == RDCHUP_SMBUS) smbus = 1;
        if (d->kind != RDCHUP_PS2_MOUSE) continue;
        if (in->detect[RK_R_PS2_POINTER] < RK_POSSIBLE) in->detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
        if (s9x_pad_node(d)) in->ident[RK_R_PS2_POINTER] = RK_BIT(RK_K_TOUCHPAD);
    }
    /* What the driver identified on the port. A plain mouse is no finding:
       a pad left as one by /NOTP answers the same way. */
    if (in->detect[RK_R_PS2_POINTER]) in->ident[RK_R_PS2_POINTER] |= e->drv_ident[RK_R_PS2_POINTER];
    if (in->ident[RK_R_PS2_POINTER]) in->detect[RK_R_PS2_POINTER] = RK_FOUND;
    /* An SMBus pad is the PS/2 port's own device; a controller alone tells
       nothing. */
    if (smbus) {
        in->detect[RK_R_SMB_PAD] = in->detect[RK_R_PS2_POINTER] ? in->detect[RK_R_PS2_POINTER] :
                                                                 (unsigned char)RK_UNDETECTABLE;
        if (e->drv_ident[RK_R_SMB_PAD]) in->detect[RK_R_SMB_PAD] = RK_FOUND;
    }
}

static void detect_i2c(struct s9x_eng *e)
{
    /* A PS/2 device in sight hides a bus that cannot be listed: a pointer
       kind named with /add: is planned on both. The window's I2C row says
       the same for every kind the bus serves. */
    unsigned asked = e->i2c_row > 0 ? POINTER_KINDS :
                     e->kin.detect[RK_R_PS2_POINTER] ? e->opt->sw.add & POINTER_KINDS : 0;
    static const unsigned could[3] = { POINTER_KINDS, RK_BIT(RK_K_KEYBOARD), RK_BIT(RK_K_TOUCH) };
    const struct s9x_comp *c = &e->comp[S9X_C_I2C];
    struct rk_input *in = &e->kin;
    unsigned i;
    int d = RK_NOT_FOUND, r;

    e->i2c_controller = 0;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *v = &e->devs.v[i];
        if (v->present && s9x_istarts(v->path, "PCI\\") && s9x_dev_matches(v, &c->models))
            e->i2c_controller = 1;
    }
    /* Ticked on the page: a controller Windows does not list may still be there. */
    if (e->i2c_controller || e->i2c_row > 0) d = RK_UNDETECTABLE;
    if (c->detected) d = RK_POSSIBLE;
    /* The row is there while Setup cannot tell what is on the bus: neither
       the devices of Windows nor the running driver name a device there. */
    e->i2c_blind = d == RK_UNDETECTABLE && !e->drv_ident[RK_R_I2C_POINTER] &&
                   !e->drv_ident[RK_R_I2C_DIGITIZER];
    for (r = RK_R_I2C_POINTER; r <= RK_R_I2C_DIGITIZER; r++) {
        in->detect[r] = (unsigned char)d;
        if (d == RK_UNDETECTABLE && r == RK_R_I2C_POINTER && asked) {
            in->detect[r] = RK_POSSIBLE;
            in->maybe[r] = asked;
        }
        /* A screen found elsewhere does not stand for one ticked in the row,
           on a bus that cannot be listed. /add:TOUCH goes by what is found,
           as before the row. */
        if (d == RK_UNDETECTABLE && r == RK_R_I2C_DIGITIZER && !e->drv_ident[r] && e->i2c_row > 0) {
            in->detect[r] = RK_POSSIBLE;
            in->maybe[r] = could[r - RK_R_I2C_POINTER];
        }
        /* What the running driver names is there, listed by Windows or not. */
        if (e->drv_ident[r]) {
            in->detect[r] = RK_FOUND;
            in->ident[r] = e->drv_ident[r];
        }
        /* Cleared: nothing is on the bus. */
        if (e->i2c_blind && e->i2c_row < 0) in->detect[r] = RK_NOT_FOUND;
        if (d != RK_POSSIBLE) continue;
        in->maybe[r] = could[r - RK_R_I2C_POINTER];
        in->ident[r] = e->drv_ident[r];
        if (in->ident[r]) in->detect[r] = RK_FOUND;
    }
}

/* The bus the I2C client needs: the package's own, or one the platform's
   Setup manages when it is the client-free build. */
static void i2c_state(struct s9x_eng *e)
{
    int r, st = RK_USABLE;
    const char *why = 0;
    if (e->platform_setup_record) {
        if (e->platform_setup_record < 0 || !e->platform_present || !s9x_bus_new_enough(&e->platform))
            st = RK_MISSING;
    } else if (!e->comp[S9X_C_I2C].available) {
        st = RK_ABSENT;
        why = "WHY_KIT_I2C";
    }
    for (r = RK_R_I2C_POINTER; r <= RK_R_I2C_DIGITIZER; r++) state(e, r, st, why);
}

static void usb_state(struct s9x_eng *e, int role, enum s9x_comp_id id)
{
    const struct s9x_comp *c = &e->comp[id];
    if (!c->offered) state(e, role, RK_ABSENT, "WHY_NO_PROGRAM");
    else if (!c->files_ok) state(e, role, RK_ABSENT, "WHY_KIT_FILE");
    else if (e->foreign_mouse) state(e, role, RK_REFUSED, "WHY_OTHER_MOUSE");
    else if (e->ntkern) state(e, role, RK_REFUSED, "WHY_NTKERN");
    /* A waiting route keeps its ticked kind unfinished. The touch pads' row is
       ticked for a PS/2 pad too, so there it waits only for a USB pad that is there. */
    else if (!c->available && role == RK_R_USB_TOUCHPAD && !c->detected) state(e, role, RK_ABSENT, "WHY_NO_PROGRAM");
    else if (!c->available) state(e, role, RK_MISSING, 0);
    if (c->offered && c->detected) e->kin.detect[role] = RK_FOUND;
}

/* The routes of a record without them: a test package's, or a first
   install that /verify found complete after a stop just before its end.
   Its bindings say what is in effect; the I2C client alone tells no kind
   until the driver lists its devices. */
static void routes_from_rows(struct s9x_eng *e, unsigned *routes)
{
    unsigned pads = notp_set(e) ? 0 : RK_BIT(RK_K_TOUCHPAD);
    int r;
    if (device_row(e, "RDCMOU.INF")) routes[RK_R_PS2_POINTER] = RK_BIT(RK_K_MOUSE) | pads;
    if (device_row(e, "RDCSMBD.INF")) routes[RK_R_SMB_PAD] = RK_BIT(RK_K_TOUCHPAD);
    if (row_of(e, "usb")) routes[RK_R_USB_TOUCH] = RK_BIT(RK_K_TOUCH);
    if (row_of(e, "touchpads")) routes[RK_R_USB_TOUCHPAD] = RK_BIT(RK_K_TOUCHPAD);
    if (row_of(e, "pads")) routes[RK_R_USB_PAD] = RK_BIT(RK_K_GAMEPAD);
    if (row_of(e, "app")) routes[RK_R_SETTINGS] = RK_BIT(RK_K_SETTINGS);
    if (row_of(e, "status")) routes[RK_R_STATUS] = RK_BIT(RK_K_STATUS);
    for (r = RK_R_I2C_POINTER; r <= RK_R_I2C_DIGITIZER && row_of(e, "i2c"); r++)
        routes[r] = e->drv_ident[r];
    if (file_row(e, e->env->sysdir, "RDCWHL.EXE"))
        routes[RK_R_WHEEL] = (routes[RK_R_PS2_POINTER] | routes[RK_R_SMB_PAD] | routes[RK_R_I2C_POINTER]) &
                             POINTER_KINDS;
}

static unsigned long installed_now(struct s9x_eng *e, unsigned parts)
{
    static const struct { unsigned part; const char *name; } own[] = {
        { S9X_P_VXD, "vxd" }, { S9X_P_MOUSE, "mouse-driver" }, { S9X_P_WHEEL, "rdcwhl" },
        { S9X_P_PS2, "ps2-binding" }, { S9X_P_SMBUS, "smbus-binding" }
    };
    static const char *const rows[][2] = {
        { "usb", "usb-touch" }, { "pads", "game-pads" }, { "touchpads", "usb-touchpad" }, { "app", "settings-client" },
        { "i2c", "i2c-bus" }, { "i2c", "i2c-client" },
        { "status", "rdchmon" }, { "status", "status-view" }
    };
    unsigned long comps = 0;
    unsigned i;
    int c;
    for (i = 0; i < sizeof(own) / sizeof(own[0]); i++)
        if ((parts & own[i].part) && (c = rk_component_index(e->family, own[i].name)) >= 0)
            comps |= 1UL << c;
    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
        if (row_of(e, rows[i][0]) && (c = rk_component_index(e->family, rows[i][1])) >= 0)
            comps |= 1UL << c;
    return comps;
}

/* The kinds a connection can be. */
static unsigned role_kinds(int role)
{
    unsigned kinds = 0;
    int k;
    for (k = 0; k < RK_KIND_COUNT; k++)
        if (rk_kind_roles(k) & RK_BIT(role)) kinds |= RK_BIT(k);
    return kinds;
}

/* Role bits as the record holds them. */
static unsigned role_bits(const char *p)
{
    unsigned bits = 0;
    while (p && *p >= '0' && *p <= '9') bits = bits * 10 + (unsigned)(*p++ - '0');
    return bits;
}

/* The kinds a connection that waited was asked for. A record that does not
   name them (an earlier Setup's) asked for those it still lists among the
   chosen kinds. Where it lists none, the one kind of the connection that is
   not declined is it; with more than one left nobody can tell, and nothing
   is taken as asked for. */
static unsigned wait_kinds(const struct s9x_eng *e, int role)
{
    unsigned asked[RK_ROLE_COUNT], kinds = role_kinds(role), listed;
    int r;
    if (!(role_bits(e->rec.waiting) & RK_BIT(role))) return 0;
    for (r = 0; r < RK_ROLE_COUNT; r++) asked[r] = 0;
    if (e->rec.wait_for) routes_parse(e->rec.wait_for, asked);
    if (asked[role]) return asked[role] & kinds;
    listed = kinds_parse(e->rec.kinds) & kinds;
    if (listed) return listed;
    kinds &= ~kinds_parse(e->rec.declined);
    return kinds & (kinds - 1) ? 0 : kinds;
}

static void from_record(struct s9x_eng *e)
{
    struct rk_input *in = &e->kin;
    const char *ph = e->rec.phase;
    int r;

    /* A first install that never reached its commit made no choice yet:
       this run starts as a first one and takes out what it does not keep. */
    in->record = e->rec.exists && (e->rec.kinds || !ph || !(s9x_ieq(ph, "applying") || s9x_ieq(ph, "failed") ||
                                                            s9x_ieq(ph, "removing")));
    if (!in->record) return;
    in->record_has_kinds = 1;
    if (e->rec.kinds) {
        in->rec_kinds = kinds_parse(e->rec.kinds);
        in->rec_declined = kinds_parse(e->rec.declined);
        routes_parse(e->rec.routes, in->rec_owned);
    } else {
        routes_from_rows(e, in->rec_owned);
        in->rec_kinds = rk_legacy_kinds(in->rec_owned);
    }
    for (r = 0; r < RK_ROLE_COUNT; r++) in->rec_live[r] = in->rec_owned[r];
    if (!row_of(e, "app")) in->rec_live[RK_R_SETTINGS] = 0;
    if (!row_of(e, "status")) in->rec_live[RK_R_STATUS] = 0;
    in->installed = installed_now(e, parts_now(e));
}

/* A device of the kind is there and its route misses a prerequisite. */
static int waits_found(const struct s9x_eng *e, int kind)
{
    int r;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if ((rk_kind_roles(kind) & RK_BIT(r)) && e->kin.route[r] == RK_MISSING && e->kin.detect[r] >= RK_POSSIBLE)
            return 1;
    return 0;
}

/* A serial or I2C touch screen is chosen or found, and planned. */
static int other_screen(const struct s9x_eng *e)
{
    const struct rk_input *in = &e->kin;
    unsigned touch = RK_BIT(RK_K_TOUCH);
    /* A serial screen is there when a port is set: the route alone is
       recorded for every ticked row. */
    if ((e->kinds.routes[RK_R_SERIAL_TOUCH] & touch) && s9x_serial_port((struct s9x_eng *)e)) return 1;
    if (!(e->kinds.routes[RK_R_I2C_DIGITIZER] & touch)) return 0;
    if (e->i2c_row > 0 || in->detect[RK_R_I2C_DIGITIZER] >= RK_POSSIBLE) return 1;
    /* On a bus that cannot be listed, /add: stands for the screen while no
       USB screen is there; else only the record of an install that left
       nothing undone, as after the I2C row was ticked. */
    if (in->detect[RK_R_USB_TOUCH] == RK_NOT_FOUND && (in->sw.add & touch)) return 1;
    return in->rec_owned[RK_R_I2C_DIGITIZER] && !e->rec.unresolved;
}

/* The USB part of the touch row is not counted as unfinished. The rows and
   routes stay as resolved, a USB screen installed earlier held among them. */
static void usb_waits_not(struct rk_result *a)
{
    int k;
    a->kind_pending[RK_K_TOUCH] &= ~RK_BIT(RK_R_USB_TOUCH);
    if (!a->kind_pending[RK_K_TOUCH]) a->missing &= ~RK_BIT(RK_K_TOUCH);
    a->pending = 0;
    for (k = 0; k < RK_KIND_COUNT; k++) a->pending |= a->kind_pending[k];
}

/* ---- the answer ---- */

/* A /panels or /apple switch asks for its group's connection where the group's box
   could be ticked: a device of the group is there. */
static int untried_asked(const struct s9x_eng *e, int role)
{
    int g = role == RK_R_USB_TOUCH ? S9X_UNT_PANELS :
            role == RK_R_USB_TOUCHPAD ? S9X_UNT_APPLE : -1;
    const struct s9x_comp *c;
    unsigned i;

    if (g < 0 || (g == S9X_UNT_APPLE ? e->opt->untried_apple : e->opt->untried_touch) != 1 ||
        !e->untried_offered[g])
        return 0;
    c = &e->comp[s9x_untried_comp(g)];
    for (i = 0; i < e->devs.count; i++)
        if (e->devs.v[i].present && s9x_dev_matches(&e->devs.v[i], &c->untried)) return c->offered;
    return 0;
}

void s9x_solve(struct s9x_eng *e)
{
    static const struct rk_input zero = { 0 };
    static const struct { const char *name; unsigned part; } part[] = {
        { "vxd", S9X_P_VXD }, { "mouse-driver", S9X_P_MOUSE }, { "rdcwhl", S9X_P_WHEEL },
        { "ps2-binding", S9X_P_PS2 }, { "smbus-binding", S9X_P_SMBUS }
    };
    static const struct { enum s9x_comp_id id; const char *name; } row[] = {
        { S9X_C_USB, "usb-touch" }, { S9X_C_PADS, "game-pads" }, { S9X_C_I2C, "i2c-bus" },
        { S9X_C_TPADS, "usb-touchpad" }
    };
    struct rk_input *in = &e->kin;
    unsigned i;
    int vxdonly = e->opt->vxdonly == 1, port;

    *in = zero;
#ifdef S9X_FAMILY_95
    e->family = RK_F_95;
#else
    e->family = e->edition == 0 ? RK_F_98FE : e->edition == 1 ? RK_F_98SE : RK_F_ME;
#endif
    in->family = e->family;
    detect_ps2(e);
    detect_i2c(e);
    i2c_state(e);
    usb_state(e, RK_R_USB_TOUCH, S9X_C_USB);
    usb_state(e, RK_R_USB_PAD, S9X_C_PADS);
    usb_state(e, RK_R_USB_TOUCHPAD, S9X_C_TPADS);
    port = s9x_serial_port(e);
    /* A port given by /serial= or in the window is the user saying that
       the screen is there; a value found is not. */
    if (port) in->detect[RK_R_SERIAL_TOUCH] = e->serial > 0 ? RK_FOUND : RK_UNDETECTABLE;
    if (e->foreign_mouse) state(e, RK_R_SETTINGS, RK_REFUSED, "WHY_OTHER_MOUSE");
    else if (!e->app_in_kit) state(e, RK_R_SETTINGS, RK_ABSENT, "WHY_KIT_FILE");
    if (e->foreign_mouse) state(e, RK_R_STATUS, RK_REFUSED, "WHY_OTHER_MOUSE");
    else if (!e->mon_in_kit) state(e, RK_R_STATUS, RK_ABSENT, "WHY_KIT_FILE");
    from_record(e);
    if (!e->rows_read && e->rec.exists) {
        const char *p = e->rec.off;
        unsigned off = role_bits(p);
        e->rows_off = e->rows_unticked = off;
        e->rows_read = 1;
    }
    {
        /* A kind asked for with /ADD: brings its connections back, and an
           /panels or /apple switch its own. */
        unsigned add = e->opt->sw.add_all ? RK_ALL_KINDS & ~e->opt->sw.drop : e->opt->sw.add;
        unsigned off;
        int role;
        for (role = 0; role < RK_ROLE_COUNT && !e->rows_added; role++)
            if ((role_kinds(role) & add) || untried_asked(e, role)) {
                e->rows_off &= ~RK_BIT(role);
                e->rows_unticked &= ~RK_BIT(role);
            }
        /* Once: what the user unticks later in this run stays off. */
        e->rows_added = 1;
        off = e->rows_off;
        in->off_roles = off;
        in->on_roles = e->rows_on;
        for (role = 0; role < RK_ROLE_COUNT; role++)
            if (off & RK_BIT(role)) in->rec_owned[role] = in->rec_live[role] = 0;
    }
    /* A device that waited brings the kinds it was asked for back once it
       is there, in a run that shows no window too: /upgrade starts from the
       recorded kinds alone. Not for a row the user cleared, nor a kind he
       declined. */
    if (in->record && !e->uninstall && e->opt->vxdonly != 1 && e->opt->verify != 1) {
        unsigned waited = role_bits(e->rec.waiting) & ~e->rows_off & ~RK_BIT(RK_R_SERIAL_TOUCH);
        int role;
        for (role = 0; role < RK_ROLE_COUNT; role++)
            if ((waited & RK_BIT(role)) && in->detect[role] >= RK_POSSIBLE)
                in->rec_kinds |= wait_kinds(e, role) & ~in->rec_declined;
    }
    if (e->serial < 0) in->rec_owned[RK_R_SERIAL_TOUCH] = in->rec_live[RK_R_SERIAL_TOUCH] = 0;
    if (e->i2c_row < 0 && e->i2c_blind)
        for (i = RK_R_I2C_POINTER; i <= RK_R_I2C_DIGITIZER; i++) in->rec_owned[i] = in->rec_live[i] = 0;
    /* The port is a registry value the driver reads when Windows starts, so
       it may be set after the installation: without one the route is still
       there for the user to select. Not beside another product's mouse
       driver, since a serial screen needs ours. And a screen found on
       another bus that has to wait is what the row is for, not a serial one
       nobody named. */
    if (!in->rec_owned[RK_R_SERIAL_TOUCH]) {
        if (e->foreign_mouse) state(e, RK_R_SERIAL_TOUCH, RK_REFUSED, "WHY_OTHER_MOUSE");
        else if (!port && waits_found(e, RK_K_TOUCH)) state(e, RK_R_SERIAL_TOUCH, RK_NO_PORT, 0);
    }
    if (vxdonly)
        in->mask_roles = RK_BIT(RK_R_USB_TOUCH) | RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCHPAD) |
                         RK_BIT(RK_R_SETTINGS) |
                         RK_BIT(RK_R_STATUS);
    in->upgrade = e->opt->upgrade == 1;
    in->sw = e->opt->sw;
    if (e->serial > 0) in->sw.add |= RK_BIT(RK_K_TOUCH);
    /* A /panels or /apple switch asks for its kind as the group's tick does, also
       where the run starts from the recorded kinds (/upgrade). */
    /* A kind named with /DROP, or by ALL, stays dropped. */
    if (untried_asked(e, RK_R_USB_TOUCH) && !e->untried_off[S9X_UNT_PANELS] &&
        !e->opt->sw.drop_all && !(e->opt->sw.drop & RK_BIT(RK_K_TOUCH)))
        in->sw.add |= RK_BIT(RK_K_TOUCH);
    if (untried_asked(e, RK_R_USB_TOUCHPAD) && !e->untried_off[S9X_UNT_APPLE] &&
        !e->opt->sw.drop_all && !(e->opt->sw.drop & RK_BIT(RK_K_TOUCHPAD)))
        in->sw.add |= RK_BIT(RK_K_TOUCHPAD);
    in->choice_given = e->choice_given;
    in->choice = e->choice;
    if (e->i2c_row > 0 && e->i2c_blind) {
        in->sw.add |= POINTER_KINDS | RK_BIT(RK_K_TOUCH);
        in->choice |= POINTER_KINDS | RK_BIT(RK_K_TOUCH);
    }
    /* A device seen on a connection that is left out selects no kind, so
       that a run that does not ask adds nothing for it by another way (a
       serial driver for a USB screen the user left clear). The rows still
       show what is there. */
    {
        static struct rk_input seen;
        int role;
        seen = *in;
        for (role = 0; role < RK_ROLE_COUNT; role++)
            if (in->off_roles & RK_BIT(role)) seen.detect[role] = RK_NOT_FOUND;
        rk_resolve(&seen, &e->kinds);
    }
    /* The row is finished by a serial or an I2C screen that is there or was
       asked for and that this run serves: the USB part then waits for
       nothing. Without one the row is about a USB screen, and stays open
       until Windows can serve it. */
    if (in->route[RK_R_USB_TOUCH] == RK_MISSING && other_screen(e)) usb_waits_not(&e->kinds);

    /* What it means here. With another product's mouse driver, and with
       /vxdonly, only the VxD of the pointing component is installed
       (record 0011 section 6.1 steps 3 and 11). */
    e->parts = 0;
    for (i = 0; i < sizeof(part) / sizeof(part[0]); i++)
        if (comp_in(e, e->kinds.keep, part[i].name)) e->parts |= part[i].part;
    /* A USB touch screen on Me needs RDCHID.VXD's guard of VMOUSE.VXD even
       where nothing else does (record 0039). */
    if (e->family == RK_F_ME && comp_in(e, e->kinds.keep, "usb-touch")) e->parts |= S9X_P_VXD;
    if (e->foreign_mouse) e->parts &= S9X_P_VXD;
    if (vxdonly) e->parts = S9X_P_VXD;
    e->retire = 0;
    if (e->rec.exists && !vxdonly && !e->foreign_mouse) e->retire = parts_now(e) & ~e->parts;
    e->comp[S9X_C_POINTING].selected = (e->parts & S9X_P_VXD) != 0;
    for (i = 0; i < sizeof(row) / sizeof(row[0]); i++) {
        struct s9x_comp *c = &e->comp[row[i].id];
        c->install = 0;
        c->selected = 0;
        if (!c->offered) continue;
        if (vxdonly) {
            c->selected = e->rec.components && s9x_has_component(e->rec.components, c->id);
            continue;
        }
        c->selected = comp_in(e, e->kinds.keep, row[i].name);
        /* A bus the platform's Setup manages is used, not installed. */
        if (row[i].id == S9X_C_I2C && e->platform_setup_record > 0) c->selected = 0;
        c->install = c->selected && c->available && comp_in(e, e->kinds.comps, row[i].name);
    }
    e->app_keep = vxdonly || e->foreign_mouse || comp_in(e, e->kinds.keep, "settings-client");
    e->app_install = !vxdonly && comp_in(e, e->kinds.comps, "settings-client");
    e->mon_keep = vxdonly || e->foreign_mouse || comp_in(e, e->kinds.keep, "rdchmon");
    /* A touch pad needs the program too, as its policy agent, so the status
       row alone does not take it out. */
    e->mon_install = !vxdonly && e->mon_in_kit && comp_in(e, e->kinds.comps, "rdchmon");
    /* A serial screen gives no pointer before its calibration, and the
       running driver cannot be asked about it yet. */
    s9x_app_serial(e, s9x_serial_served(e));
}

/* The row of an I2C device Setup cannot look for (record 0033 section
   5.1): offered while the bus can be served and nothing on it can be
   listed, and ticked when the run would serve it. */
void s9x_i2c_row(const struct s9x_eng *e, int *on, int *offered)
{
    *offered = e->i2c_blind && e->kin.route[RK_R_I2C_POINTER] == RK_USABLE && e->opt->vxdonly != 1 &&
               !e->foreign_mouse;
    *on = (e->kinds.routes[RK_R_I2C_POINTER] | e->kinds.routes[RK_R_I2C_DIGITIZER]) != 0;
}

int s9x_i2c_none(const struct s9x_eng *e)
{
    return e->comp[S9X_C_I2C].offered && !e->i2c_controller && !e->comp[S9X_C_I2C].detected &&
           !e->drv_ident[RK_R_I2C_POINTER] && !e->drv_ident[RK_R_I2C_DIGITIZER];
}

/* ---- the Devices page's rows by connection ---- */

static const char *need_text(const struct s9x_eng *, int);

#define CONN_I2C (RK_BIT(RK_R_I2C_POINTER) | RK_BIT(RK_R_I2C_KEYBOARD) | RK_BIT(RK_R_I2C_DIGITIZER))

static const struct conn {
    const char *label;
    unsigned roles;
    int role;           /* the role whose finding the row shows */
} conns[] = {
    { "PS/2 touch pad or mouse", RK_BIT(RK_R_PS2_POINTER), RK_R_PS2_POINTER },
    { "SMBus touch pad", RK_BIT(RK_R_SMB_PAD), RK_R_SMB_PAD },
    { "&I2C touch pad, mouse or touch screen", CONN_I2C, RK_R_I2C_POINTER },
    { "USB game pad", RK_BIT(RK_R_USB_PAD), RK_R_USB_PAD },
    { "USB touch pad", RK_BIT(RK_R_USB_TOUCHPAD), RK_R_USB_TOUCHPAD },
    { "USB touch screen", RK_BIT(RK_R_USB_TOUCH), RK_R_USB_TOUCH }
};
#define CONNS (sizeof(conns) / sizeof(conns[0]))

/* The family's rows: a connection it has no driver for has none. */
static const struct conn *conn_at(const struct s9x_eng *e, int index)
{
    unsigned i;
    for (i = 0; i < CONNS; i++) {
        if (rk_role_absent(e->family, conns[i].role)) continue;
        if (!index--) return &conns[i];
    }
    return 0;
}

int s9x_conn_count(const struct s9x_eng *e)
{
    int n = 0;
    while (conn_at(e, n)) n++;
    return n;
}

static void append_line(char *out, unsigned size, const char *text)
{
    unsigned long n = s9x_len(out);
    if (!text[0]) return;
    if (n) {
        s9x_copy(out + n, (unsigned)(size - n), "\r\n");
        n = s9x_len(out);
    }
    s9x_copy(out + n, (unsigned)(size - n), text);
}

static void short_id(char *id)
{
    char *to = id;
    const char *from = id;

    while (*from) {
        if (s9x_ieqn(from, "&REV_", 5)) {
            for (from += 5; *from && *from != '&' && *from != '\\'; from++)
                ;
            continue;
        }
        *to++ = *from >= 'a' && *from <= 'z' ? (char)(*from - 32) : *from;
        from++;
    }
    *to = 0;
}

/* The name Windows gave the device, its first hardware ID and, returned, the
   INF or loader of its present driver. */
const char *s9x_device_facts(const struct s9x_eng *e, const struct s9x_dev *d, char name[80], char id[120])
{
    char key[S9X_PATH];
    const char *driver;
    unsigned n;

    name[0] = 0;
    if (!s9x_join(key, sizeof(key), S9X_ENUM, d->path) ||
        s9x_reg_string(e->sys, key, "DeviceDesc", name, 80) != S9X_OK)
        name[0] = 0;
    /* The first of the comma list; a device with none is named by its path. */
    s9x_copy(id, 120, d->ids && d->ids[0] ? d->ids : d->path);
    for (n = 0; id[n] && !(d->ids && d->ids[0] && id[n] == ','); n++)
        ;
    id[n] = 0;
    short_id(id);
    driver = d->infpath && d->infpath[0] ? d->infpath : d->devloader;
    driver = driver ? s9x_base(driver) : 0;
    /* Windows 98 records its copy of an INF with a maker's long name in the
       short form (RETROD~1.INF): one that is Setup's binding has our name. */
    for (n = 0; driver && driver[n] && driver[n] != '~'; n++)
        ;
    if (driver && driver[n]) {
        const struct s9x_obj *o;
        for (o = e->rec.objs; o; o = o->next)
            if (o->kind == S9X_OBJ_DEVICE && o->inf && s9x_ieq(o->path, d->path) &&
                s9x_from_our_inf((struct s9x_eng *)e, o, d) > 0)
                driver = s9x_base(o->inf);
    }
    return driver ? driver : "";
}

static void add_device(const struct s9x_eng *e, const struct s9x_dev *d, char *out, unsigned size)
{
    char name[80], id[120], line[200];
    const char *driver = s9x_device_facts(e, d, name, id);

    append_line(out, size, name);
    s9x_copy(line, sizeof(line), id);
    if (driver[0]) {
        s9x_copy(line + s9x_len(line), (unsigned)(sizeof(line) - s9x_len(line)), "  -  ");
        s9x_copy(line + s9x_len(line), (unsigned)(sizeof(line) - s9x_len(line)), driver);
    }
    append_line(out, size, line);
}

unsigned s9x_parts_now(struct s9x_eng *e)
{
    return parts_now(e);
}

/* The name the Devices page gives a connection. */
const char *s9x_conn_label(int role)
{
    unsigned i;
    for (i = 0; i < CONNS; i++)
        if (conns[i].role == role) return conns[i].label;
    return "";
}

static int of_role(const struct s9x_eng *e, int role, const struct s9x_dev *d)
{
    if (!d->present) return 0;
    if (role == RK_R_PS2_POINTER) return d->kind == RDCHUP_PS2_MOUSE;
    /* offered by the untried Apple row alone, whatever it shows */
    if (rdc_apple_id(d->path)) return 0;
    if (role == RK_R_USB_TOUCH) return d->touchscreen;
    if (role == RK_R_USB_TOUCHPAD) return d->touchpad;
    if (role == RK_R_USB_PAD)
        return e->comp[S9X_C_PADS].offered && s9x_comp_serves(&e->comp[S9X_C_PADS], d);
    return 0;
}

static const char *why_text(const char *key);
static unsigned roles_installed(struct s9x_eng *e);

/* The product a row waits for; S9X_WAITS_*. */
static int waits_for(const struct s9x_eng *e, int role)
{
    if (e->kin.route[role] != RK_MISSING) return 0;
    if (role == RK_R_USB_PAD || role == RK_R_USB_TOUCHPAD || role == RK_R_USB_TOUCH) {
        if (role == RK_R_USB_TOUCH ? e->wdmkit_ok : e->wdmkit_pads) return S9X_WAITS_USB;
        return e->wdmkit_found ? S9X_WAITS_OLD : S9X_WAITS_WINWDM;
    }
    return S9X_WAITS_BUS;
}

/* A USB row of the family that rdc-winwdm or rdc-usb-windows is missing for. */
static int usb_waits(const struct s9x_eng *e)
{
    return e->kin.route[RK_R_USB_PAD] == RK_MISSING || e->kin.route[RK_R_USB_TOUCHPAD] == RK_MISSING ||
           e->kin.route[RK_R_USB_TOUCH] == RK_MISSING;
}

void s9x_conn_row(const struct s9x_eng *e, int index, struct s9x_conn *row)
{
    const struct conn *c = conn_at(e, index);
    unsigned i, bit;
    int r, any = 0, devices = 0, state, detect;

    row->label = "";
    row->found = row->usable = row->on = 0;
    row->detail[0] = 0;
    row->role = row->device = -1;
    row->blind = row->devices = row->installed = row->waits = 0;
    row->why = 0;
    if (!c) return;
    row->label = c->label;
    row->role = c->role;
    row->installed = (roles_installed((struct s9x_eng *)e) & c->roles) != 0;
    row->waits = waits_for(e, c->role);
    row->why = e->kin.why[c->role];
    state = RK_ABSENT;
    detect = RK_NOT_FOUND;
    for (r = 0, bit = 1; r < RK_ROLE_COUNT; r++, bit <<= 1) {
        if (!(c->roles & bit)) continue;
        if (!(e->rows_off & bit) && (e->kinds.routes[r] || (e->kinds.pending & bit))) any = 1;
        if (e->kin.route[r] == RK_USABLE) state = RK_USABLE;
        else if (e->kin.route[r] == RK_MISSING && state != RK_USABLE) state = RK_MISSING;
        if (e->kin.detect[r] > detect) detect = e->kin.detect[r];
    }
    for (i = 0; i < e->devs.count; i++)
        if (of_role(e, c->role, &e->devs.v[i])) {
            add_device(e, &e->devs.v[i], row->detail, sizeof(row->detail));
            if (!devices++) row->device = (int)i;
        }
    /* A row is ticked while any connection of it is planned. */
    row->on = any;
    row->usable = state == RK_USABLE;
    if (c->roles == CONN_I2C) {
        int blind = e->i2c_blind && state == RK_USABLE && e->opt->vxdonly != 1 && !e->foreign_mouse;
        int found = e->drv_ident[RK_R_I2C_POINTER] || e->drv_ident[RK_R_I2C_DIGITIZER] ||
                    e->comp[S9X_C_I2C].detected;
        /* A controller the firmware alone describes is found by PLAT.VXD and
           by nothing here: the row can be ticked without one in Windows'
           list. */
        if (!found && !blind && s9x_i2c_none(e) && state == RK_USABLE && e->opt->vxdonly != 1 &&
            !e->foreign_mouse)
            blind = 1;
        row->blind = blind;
        /* Beside another mouse driver nobody looked for a bus it could not list. */
        row->found = found ? 1 : blind || e->foreign_mouse ? -1 : 0;
        row->usable = blind || (found && state == RK_USABLE);
        if (blind) {
            row->on = e->i2c_row >= 0 &&
                      (e->kinds.routes[RK_R_I2C_POINTER] | e->kinds.routes[RK_R_I2C_DIGITIZER]) != 0;
            append_line(row->detail, sizeof(row->detail),
                        "Setup cannot detect these on this Windows. Select this if the computer has one.");
        }
    } else if (c->role == RK_R_SMB_PAD) {
        /* Only the running PS/2 driver can ask the pad. */
        row->found = e->kin.detect[c->role] == RK_FOUND ? 1 :
                     e->kin.detect[c->role] == RK_NOT_FOUND ? 0 : -1;
    } else
        row->found = devices || detect >= RK_POSSIBLE;
    row->devices = devices;
    if (!row->found && !row->on && !(c->role == RK_R_USB_PAD && e->pads_by_hand)) row->usable = 0;
    if (c->role == RK_R_USB_TOUCH && usb_waits(e)) {
#ifdef S9X_FAMILY_95
        append_line(row->detail, sizeof(row->detail),
                    e->wdmkit_found && !e->wdmkit_pads ? S9X_TEXT_WDMKIT_OLD :
                    "USB devices need rdc-winwdm and rdc-usb-windows.");
#else
        append_line(row->detail, sizeof(row->detail), need_text(e, RK_K_TOUCH));
#endif
    }
    /* A row another mouse driver greys says so; a USB row only for a device
       that was seen. */
    if (e->foreign_mouse && !row->usable &&
        (c->roles == CONN_I2C ||
         (row->found > 0 && e->kin.why[c->role] && s9x_ieq(e->kin.why[c->role], "WHY_OTHER_MOUSE"))))
        append_line(row->detail, sizeof(row->detail), why_text("WHY_OTHER_MOUSE"));
}

void s9x_conn_mode(struct s9x_eng *e)
{
    e->rows_page = 1;
}

/* Each group goes with a connection and a kind of the page: a tick takes both. */
static const struct {
    int role, kind;
    const char *label, *description;
} untried_groups[S9X_UNT_COUNT] = {
    { RK_R_USB_TOUCH, RK_K_TOUCH, "USB touch panels and Wacom tablets",
      "Drivers for some older USB touch panels and Wacom pen tablets." },
    { RK_R_USB_TOUCHPAD, RK_K_TOUCHPAD, "Apple USB trackpads",
      "A driver for Apple USB trackpads." }
};

static int group_shown(const struct s9x_eng *e, int g)
{
    return e->untried_offered[g] && e->comp[s9x_untried_comp(g)].offered;
}

/* The group of the page's untried row, or -1. */
static int group_of(const struct s9x_eng *e, int index)
{
    int g;
    for (g = 0; g < S9X_UNT_COUNT; g++)
        if (group_shown(e, g) && !index--) return g;
    return -1;
}

int s9x_untried_count(const struct s9x_eng *e)
{
    int g, n = 0;
    for (g = 0; g < S9X_UNT_COUNT; g++) n += group_shown(e, g);
    return n;
}

static void group_row(const struct s9x_eng *e, int g, struct s9x_untried *row)
{
    const struct s9x_comp *c = &e->comp[s9x_untried_comp(g)];
    unsigned i;
    int recorded = s9x_untried_recorded(e, g);

    row->label = untried_groups[g].label;
    row->description = untried_groups[g].description;
    row->found = 0;
    row->group = g;
    row->installed = recorded;
    row->device = -1;
    for (i = 0; i < e->devs.count; i++)
        if (e->devs.v[i].present && s9x_dev_matches(&e->devs.v[i], &c->untried)) {
            row->found = 1;
            if (row->device < 0) row->device = (int)i;
        }
    /* One that is installed goes with the removal of the whole. */
    row->usable = row->found && !recorded;
    /* A recorded one goes with its ordinary row when that is cleared. */
    /* A recorded one goes with its ordinary row when that is cleared. */
    row->on = c->take_untried && !(recorded && (e->rows_off & RK_BIT(untried_groups[g].role)));
}

void s9x_untried_row(const struct s9x_eng *e, int index, struct s9x_untried *row)
{
    int g = group_of(e, index);
    if (g >= 0) group_row(e, g, row);
}

/* Ticking it asks for the group's kind too; clearing it takes that back
   when the kind was not asked for before. */
static void group_choose(struct s9x_eng *e, int g, int on)
{
    struct s9x_untried row;
    int role = untried_groups[g].role, kind = untried_groups[g].kind;

    if (!group_shown(e, g)) return;
    group_row(e, g, &row);
    if (!row.usable || row.on == (on != 0)) return;
    e->untried[g] = on != 0;
    e->untried_off[g] = !on;
    /* A tick takes the connection back where the user had left it out. */
    if (on) {
        e->rows_off &= ~RK_BIT(role);
        e->rows_unticked &= ~RK_BIT(role);
    }
    s9x_untried_apply(e);
    s9x_app_facts(e);                   /* a screen is found for the calibration item too */
    if (on && !(e->kinds.requested & RK_BIT(kind))) {
        e->choice = e->kinds.requested | RK_BIT(kind);
        e->choice_given = e->untried_added[g] = 1;
    } else if (!on && e->untried_added[g]) {
        /* A serial screen ticked since needs the touch screen kind too; it
           goes with that box. */
        if (kind == RK_K_TOUCH && e->serial > 0)
            e->serial_ticked = 1;
        else if (kind != RK_K_TOUCH || !e->screen_ticked) {
            e->choice = e->kinds.requested & ~RK_BIT(kind);
            e->choice_given = 1;
        }
        e->untried_added[g] = 0;
    }
    s9x_solve(e);
}

void s9x_untried_choose(struct s9x_eng *e, int index, int on)
{
    int g = group_of(e, index);
    if (g >= 0) group_choose(e, g, on);
}

/* The connections something is installed on: bound now, or with rows in the
   record, whether or not the record's choice names them (a run that stopped,
   or one the check at the next start completed). */
static unsigned roles_installed(struct s9x_eng *e)
{
    unsigned parts = parts_now(e), roles = 0;
    if (parts & S9X_P_PS2) roles |= RK_BIT(RK_R_PS2_POINTER);
    if (parts & S9X_P_SMBUS) roles |= RK_BIT(RK_R_SMB_PAD);
    if (row_of(e, "usb")) roles |= RK_BIT(RK_R_USB_TOUCH);
    if (row_of(e, "pads")) roles |= RK_BIT(RK_R_USB_PAD);
    if (row_of(e, "touchpads")) roles |= RK_BIT(RK_R_USB_TOUCHPAD);
    if (row_of(e, "i2c")) roles |= CONN_I2C;
    return roles;
}

/* A row starts ticked only if it is installed, if the user asked for it
   before and it still waits and its device is found, or if a switch of this
   run asks for it: the user ticks the rest. */
void s9x_conn_start(struct s9x_eng *e)
{
    const struct conn *c;
    unsigned owned = 0, off = 0, installed, served = RK_PROGRAM_KINDS, added = 0;
    unsigned asked, untried = 0, again = 0, waited = role_bits(e->rec.waiting), routes[RK_ROLE_COUNT];
    int i, r, switched;     /* waited: for the serial box below */

    asked = e->opt->sw.add_all ? RK_ALL_KINDS & ~e->opt->sw.drop : e->opt->sw.add;
    for (i = 0; i < S9X_UNT_COUNT; i++)
        if ((i == S9X_UNT_APPLE ? e->opt->untried_apple : e->opt->untried_touch) == 1)
            untried |= RK_BIT(untried_groups[i].role);
    switched = e->opt->sw.seen_add || e->opt->sw.seen_drop || e->opt->serial == 1 || untried;

    for (r = 0; r < RK_ROLE_COUNT; r++)
        if (e->kin.rec_owned[r]) owned |= RK_BIT(r);
    installed = roles_installed(e);
    /* One the user cleared stays clear while its device is still bound: the
       run that was to give it back stopped or failed, so the record's routes
       still name it. One left out and bound since is installed. A row goes as
       a whole: the I2C bus counts for three connections, and the routes can
       name one of them. */
    for (r = 0; r < RK_ROLE_COUNT; r++) routes[r] = 0;
    if (e->rec.routes) routes_parse(e->rec.routes, routes);
    for (i = 0; (c = conn_at(e, i)) != 0; i++)
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if (routes[r] && (c->roles & RK_BIT(r))) installed &= ~(e->rows_unticked & c->roles);
    owned |= installed;
    /* A recorded kind stays ticked where a connection of it is recorded or
       installed: one that only waits is not installed. What is installed on
       a connection the record names no kind of adds that connection's kinds;
       where it names one, the others stay as they were left. */
    for (r = 0; r < RK_ROLE_COUNT; r++) {
        if (owned & RK_BIT(r)) served |= role_kinds(r);
        if ((installed & RK_BIT(r)) && !(role_kinds(r) & e->kin.rec_kinds)) added |= role_kinds(r);
    }
    /* A connection that waited starts ticked where its device is found, so
       that the request is not lost, unless the user left it out or declined
       its kinds; it brings no driver until it is usable. */
    e->kinds_masked = e->kinds.ticked;
    for (i = 0; (c = conn_at(e, i)) != 0; i++) {
        unsigned kinds = 0, waits = 0;     /* waits: of the routes that waited */
        int found = 0;
        if (c->roles & owned) continue;
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            if (!(c->roles & RK_BIT(r))) continue;
            kinds |= role_kinds(r);
            if (e->kin.detect[r] >= RK_POSSIBLE) {
                found = 1;
                waits |= wait_kinds(e, r);
            }
        }
        if (!(c->roles & e->rows_unticked) && (waits & ~e->kin.rec_declined)) {
            served |= waits & e->kin.rec_kinds;     /* the facts put them there */
            again |= waits & ~e->kin.rec_declined;
        }
        else if (!(c->roles & untried) && !(found && (kinds & asked)))
            off |= c->roles;
    }
    /* The serial box likewise: installed, waiting, or asked for by /serial=. */
    if (!(owned & RK_BIT(RK_R_SERIAL_TOUCH)) && !(waited & RK_BIT(RK_R_SERIAL_TOUCH)) && e->opt->serial != 1)
        off |= RK_BIT(RK_R_SERIAL_TOUCH);
    e->rows_off = (e->rows_off | off) & ~installed;
    e->rows_read = 1;
    /* A switch names the choice itself. Else, on a first install the
       programs go with whatever is ticked. */
    if (!switched) {
        /* With no record of a choice yet, a first install that stopped, the
           ticks it recorded are all there is. */
        e->choice = (e->kin.record ? e->kin.rec_kinds & served : RK_PROGRAM_KINDS | (again & ~e->kinds.greyed)) |
                    (added & ~e->kinds.greyed);
        e->choice_given = 1;
    }
    s9x_solve(e);
}

/* The page was accepted. A row with a box that was left clear is the user's
   choice: a later run that does not ask leaves it out too. */
void s9x_conn_accept(struct s9x_eng *e)
{
    static struct s9x_conn row;
    const struct conn *c;
    unsigned owned = 0, waited = role_bits(e->rec.waiting);
    int i, r;

    if (!e->rows_page) return;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if (e->kin.rec_owned[r]) owned |= RK_BIT(r);
    for (i = 0; (c = conn_at(e, i)) != 0; i++) {
        int found = 0;
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if ((c->roles & RK_BIT(r)) && e->kin.detect[r] >= RK_POSSIBLE) found = 1;
        s9x_conn_row(e, i, &row);
        if (row.on) e->rows_unticked &= ~c->roles;
        /* A row that waited and shows no device starts clear, which is not
           the user's doing: the I2C row can still be clicked then. A click,
           and an installed row the user cleared, are recorded by the
           toggle. The game pad row with no pad seen asked nothing of the
           user either: a pad found on a later run is still taken. */
        else if (row.usable && !(c->roles & owned) && (found || !(c->roles & waited))
                 && !(c->role == RK_R_USB_PAD && e->pads_by_hand))
            e->rows_unticked |= c->roles;
    }
}

/* The plan of the page: the ticked rows by their names, then the programs. */
static void describe_conns(const struct s9x_eng *e, struct s9x_buf *b)
{
    static struct s9x_conn row;
    int i, k;

    for (i = 0; i < s9x_conn_count(e); i++) {
        const struct conn *c = conn_at(e, i);
        const char *label;
        int r, planned = 0;
        s9x_conn_row(e, i, &row);
        if (!row.on) continue;
        label = row.label[0] == '&' ? row.label + 1 : row.label;
        s9x_buf_str(b, "  ");
        s9x_buf_line(b, label);
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if ((c->roles & RK_BIT(r)) && e->kinds.routes[r]) planned = 1;
        for (k = 0; !planned && k < RK_KIND_COUNT; k++)
            if (e->kinds.kind_pending[k] & c->roles) {
                s9x_buf_str(b, "    ");
                s9x_buf_line(b, need_text(e, k));
                break;
            }
    }
    for (i = 0; i < s9x_untried_count(e); i++) {
        struct s9x_untried untried;
        s9x_untried_row(e, i, &untried);
        if (!untried.on) continue;
        s9x_buf_str(b, "  ");
        s9x_buf_line(b, untried.label);
    }
    if (e->kinds.routes[RK_R_SERIAL_TOUCH] && e->serial > 0) {
        s9x_buf_line(b, "  Driver for serial touch screens");
        s9x_buf_str(b, "    ");
        s9x_buf_line(b, e->serial_choice);
    }
    if (e->kinds.ticked & RK_BIT(RK_K_SETTINGS)) s9x_buf_line(b, "  Settings and calibration program");
    if (e->kinds.ticked & RK_BIT(RK_K_STATUS)) s9x_buf_line(b, "  Status program (tray icon)");
}

/* A row's tick: its connections come or go, and the engine's kinds follow. */
void s9x_conn_toggle(struct s9x_eng *e, int index, int on)
{
    const struct conn *c = conn_at(e, index);
    unsigned kinds = 0;
    int r, i, any;

    if (!c) return;
    /* A group of untried devices goes with its connection. */
    for (i = 0; !on && i < S9X_UNT_COUNT; i++)
        if (c->role == untried_groups[i].role) group_choose(e, i, 0);
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if (c->roles & RK_BIT(r)) kinds |= role_kinds(r);
    /* The other rows stay as the page shows them, so that the plan is what
       is ticked and nothing the engine would pick in another's place. */
    for (i = 0; i < s9x_conn_count(e); i++) {
        static struct s9x_conn now;
        const struct conn *o = conn_at(e, i);
        s9x_conn_row(e, i, &now);
        if (now.on) e->rows_on |= o->roles;
        else e->rows_off |= o->roles;
    }
    /* A screen the user ticks keeps its kind when the serial box or the
       untried row is cleared. */
    if (c->roles & RK_BIT(RK_R_USB_TOUCH)) e->screen_ticked = on;
    if (on) {
        e->rows_off &= ~c->roles;
        e->rows_unticked &= ~c->roles;
        e->rows_on |= c->roles;
    } else {
        e->rows_off |= c->roles;
        e->rows_unticked |= c->roles;
        e->rows_on &= ~c->roles;
    }
    e->rows_read = 1;
    if (c->roles == CONN_I2C && (e->i2c_blind || s9x_i2c_none(e) || e->i2c_row)) e->i2c_row = on ? 1 : -1;
    e->choice = e->kinds.requested;
    if (on) e->choice |= (kinds | RK_PROGRAM_KINDS) & ~e->kinds.greyed;
    /* With the last touch row cleared the kind goes too, or the serial port
       would be taken for the screen the user cleared. The serial box, and a
       serial screen that is installed, keep it. */
    else if ((kinds & RK_BIT(RK_K_TOUCH)) && e->serial <= 0 && !e->kin.rec_owned[RK_R_SERIAL_TOUCH] &&
             !(rk_kind_roles(RK_K_TOUCH) & ~RK_BIT(RK_R_SERIAL_TOUCH) & e->rows_on & ~e->rows_off))
        e->choice &= ~RK_BIT(RK_K_TOUCH);
    e->choice_given = 1;
    s9x_solve(e);
    /* No connection left at all: nothing is chosen, so that an installed
       RDC WinHID is removed as a whole. */
    {
        /* The serial screen as its own row shows it, chosen now or before. */
        char port[8], controller[16];
        int usable;
        s9x_serial_row(e, &any, &usable, port, controller);
    }
    for (i = 0; i < s9x_untried_count(e) && !any; i++) {
        struct s9x_untried untried;
        s9x_untried_row(e, i, &untried);
        any = untried.on;
    }
    for (i = 0; i < s9x_conn_count(e) && !any; i++) {
        const struct conn *o = conn_at(e, i);
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if ((o->roles & RK_BIT(r)) && !(e->rows_off & RK_BIT(r)) &&
                (e->kinds.routes[r] || (e->kinds.pending & RK_BIT(r))))
                any = 1;
    }
    if (!any) {
        e->choice = 0;
        s9x_solve(e);
    }
}

void s9x_i2c_choose(struct s9x_eng *e, int on)
{
    e->i2c_row = on ? 1 : -1;
    s9x_solve(e);
}

/* 1 when nothing installed but the PS/2 pointer itself uses Setup's mouse
   driver: a touch screen, a bus or a USB device would lose its pointer's way
   with it. */
int s9x_ps2_alone(struct s9x_eng *e)
{
    unsigned routes[RK_ROLE_COUNT];
    int r;
    for (r = 0; r < RK_ROLE_COUNT; r++) routes[r] = 0;
    if (e->rec.routes) routes_parse(e->rec.routes, routes);
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if (routes[r] && r != RK_R_PS2_POINTER && r != RK_R_WHEEL && r != RK_R_SETTINGS && r != RK_R_STATUS)
            return 0;
    return 1;
}

/* The rows the user cleared, for the record. While the install runs, keep
   leaves those cleared before in it too: the earlier kinds and routes are
   still the record's, and a stop must not free a row for them. */
static int record_off(struct s9x_eng *e, int keep)
{
    struct s9x_buf o;
    s9x_buf_init(&o, e->sys);
    s9x_buf_dec(&o, (unsigned long)(e->rows_unticked | (keep ? role_bits(e->rec.off) : 0)));
    return take_text(&o, &e->rec.off);
}

/* The kinds the user declined, for the record. The page starting clear
   declines no kind: what the user left clear is recorded by connection, and
   another connection of the kind is still added by a later run that does not
   ask. */
static unsigned declined_now(const struct s9x_eng *e)
{
    return e->kinds.rec_declined & ~(e->rows_page ? e->kinds_masked & ~e->kin.rec_declined : 0);
}

/* The choice as it goes into the record before anything of the run is placed,
   so that a stop loses none of it. It only ever narrows what the last
   finished run chose, but for the rows ticked on the page, which wait:
   - the rows cleared now are left out, beside those cleared before;
   - a row ticked on the page, with its device there and nothing installed on
     it yet, is recorded as waiting with the kinds asked of it, and one that
     waited keeps its kinds by name, as they may be among those left out;
   - where the choice was made on the page, no kind stays that it leaves out.
     A run whose switches name the choice keeps the one before it until its
     end, so that a stop leaves that one. */
int s9x_record_ahead(struct s9x_eng *e)
{
    struct s9x_buf k, d, f, w;
    unsigned wanted[RK_ROLE_COUNT], old, kept = 0, ticked = 0, freed = 0, waits;
    int r, kind, ok;

    for (r = 0; r < RK_ROLE_COUNT; r++) {
        wanted[r] = wait_kinds(e, r);
        if (!e->rows_page || e->opt->vxdonly == 1 || (e->rows_off & RK_BIT(r))) continue;
        for (kind = 0, kept = 0; kind < RK_KIND_COUNT; kind++)
            if ((e->kinds.kind_roles[kind] | e->kinds.kind_pending[kind]) & RK_BIT(r)) kept |= RK_BIT(kind);
        if (!kept) continue;
        freed |= RK_BIT(r);         /* ticked on the page, installed or not */
        /* One that is installed waits too where a stopped run left its kind
           out of the record. */
        if (r == RK_R_SERIAL_TOUCH || e->kin.detect[r] < RK_POSSIBLE ||
            (e->kin.rec_owned[r] && !(kept & ~kinds_parse(e->rec.kinds))))
            continue;
        wanted[r] = kept;
        ticked |= RK_BIT(r);
    }
    waits = (role_bits(e->rec.waiting) & ~e->rows_unticked) | ticked;

    s9x_buf_init(&w, e->sys);
    s9x_buf_init(&f, e->sys);
    s9x_buf_dec(&w, waits);
    routes_text(&f, wanted);
    ok = take_text(&w, &e->rec.waiting);
    ok = take_text(&f, &e->rec.wait_for) && ok;
    ok = record_off(e, 1) && ok;
    /* A tick takes its row back from those cleared before. */
    if (role_bits(e->rec.off) & freed) {
        struct s9x_buf o;
        s9x_buf_init(&o, e->sys);
        s9x_buf_dec(&o, (unsigned long)(role_bits(e->rec.off) & ~freed));
        ok = take_text(&o, &e->rec.off) && ok;
    }
    if (!e->rows_page) return ok;
    s9x_buf_init(&d, e->sys);
    kinds_text(&d, declined_now(e));
    ok = take_text(&d, &e->rec.declined) && ok;
    if (!e->rec.kinds) return ok;
    old = kinds_parse(e->rec.kinds);
    kept = old & e->kinds.rec_kinds;
    if (!kept) kept = e->kinds.rec_kinds;
    if (kept == old) return ok;
    s9x_buf_init(&k, e->sys);
    kinds_text(&k, kept);
    return take_text(&k, &e->rec.kinds) && ok;
}

/* Kinds, Declined and Routes for the record, at the end of the install
   (record 0011 section 3.5.9). A VxD-only run bound nothing: it keeps the
   routes there are. */
int s9x_record_choice(struct s9x_eng *e)
{
    struct s9x_buf k, d, t, f;
    unsigned routes[RK_ROLE_COUNT], wanted[RK_ROLE_COUNT];
    unsigned declined;
    int r, ok;

    for (r = 0; r < RK_ROLE_COUNT; r++) {
        routes[r] = e->kinds.routes[r];
        if (e->opt->vxdonly == 1 ||
            (e->foreign_mouse && (r == RK_R_PS2_POINTER || r == RK_R_SMB_PAD || r == RK_R_I2C_POINTER ||
                                  r == RK_R_I2C_DIGITIZER || r == RK_R_SERIAL_TOUCH || r == RK_R_WHEEL)))
            routes[r] = e->kin.rec_owned[r];
    }
    /* A controller that could not be given back yet is still served. */
    if (e->retire_held) routes[RK_R_SMB_PAD] |= e->kin.rec_owned[RK_R_SMB_PAD];
    s9x_buf_init(&k, e->sys);
    s9x_buf_init(&d, e->sys);
    s9x_buf_init(&t, e->sys);
    kinds_text(&k, e->kinds.rec_kinds);
    declined = declined_now(e);
    kinds_text(&d, declined);
    routes_text(&t, routes);
    ok = record_off(e, 0);
    {
        struct s9x_buf o;
        unsigned long waits = 0;
        s9x_buf_init(&o, e->sys);
        /* Only what was asked for with its device there: the resolver
           also names a connection of a kind that shows none. */
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            int kind;
            wanted[r] = 0;
            if (!(e->kinds.pending & RK_BIT(r)) ||
                !(r == RK_R_SERIAL_TOUCH ? e->serial > 0 : e->kin.detect[r] >= RK_POSSIBLE))
                continue;
            waits |= RK_BIT(r);
            for (kind = 0; kind < RK_KIND_COUNT; kind++)
                if (e->kinds.kind_pending[kind] & RK_BIT(r)) wanted[r] |= RK_BIT(kind);
        }
        /* A device that waited and is away now, or whose route this VxD-only
           run does not look at or this package has no whole files for, keeps
           its mark, unless the user cleared it or declined its kinds. One that
           is installed does too, until its kinds are recorded. */
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if (r != RK_R_SERIAL_TOUCH &&
                (e->kin.detect[r] < RK_POSSIBLE || e->opt->vxdonly == 1 || e->kin.route[r] == RK_ABSENT) &&
                (!e->kin.rec_owned[r] || (wait_kinds(e, r) & ~declined & ~e->kinds.rec_kinds)) &&
                !(e->rows_unticked & RK_BIT(r)) && (wait_kinds(e, r) & ~declined)) {
                waits |= RK_BIT(r);
                wanted[r] = wait_kinds(e, r) & ~declined;
            }
        s9x_buf_dec(&o, waits);
        s9x_buf_init(&f, e->sys);
        routes_text(&f, wanted);
        ok = take_text(&o, &e->rec.waiting) && ok;
        ok = take_text(&f, &e->rec.wait_for) && ok;
    }
    ok = take_text(&k, &e->rec.kinds) && ok;
    ok = take_text(&d, &e->rec.declined) && ok;
    return take_text(&t, &e->rec.routes) && ok;
}

/* ---- the settings of a kind left out (record 0011 section 3.5.4) ---- */

static int excluded(const struct s9x_eng *e, const char *setting)
{
    const struct rk_excl *x;
    unsigned i;
    for (i = 0; (x = rk_excl_row(e->family, i)) != 0; i++)
        if (x->setting && s9x_ieq(x->setting, setting) && (e->kinds.excl & (1UL << i))) return 1;
    return 0;
}

static int put_options(struct s9x_eng *e, const char *text)
{
    return s9x_reg_set_string(e->sys, S9X_SETTINGS_KEY, "Options", text) == S9X_OK;
}

/* Setup adds the token only where it is not set, and takes out only the
   one it added. The record says so before it is written. */
static int notp(struct s9x_eng *e, int want)
{
    char v[S9X_PATH], t[S9X_PATH];
    unsigned long at = 0, n = 0, len;
    int rc = s9x_reg_string(e->sys, S9X_SETTINGS_KEY, "Options", v, sizeof(v)), set;

    if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    if (rc != S9X_OK) v[0] = 0;
    len = s9x_len(v);
    set = option_at(v, "NOTP", &at, &n);
    if (want && !set) {
        if (len + 7 > sizeof(v)) return 0;
        if (!s9x_set(e->sys, &e->rec.notp, "1") || !s9x_rec_ahead(e)) return 0;
        s9x_mcopy(v + len, len ? " /NOTP" : "/NOTP", len ? 7 : 6);
        e->out.changed = 1;
        return put_options(e, v);
    }
    if (!want && e->rec.notp) {
        if (set) {
            s9x_mcopy(t, v, at);
            s9x_copy(t + at, (unsigned)(sizeof(t) - at), v + at + n);
            if (!put_options(e, at ? t : s9x_trim(t, s9x_len(t)).p)) return 0;
            e->out.changed = 1;
        }
        return s9x_set(e->sys, &e->rec.notp, 0);
    }
    return 1;
}

int s9x_serial_recorded(const struct s9x_eng *e)
{
    unsigned routes[RK_ROLE_COUNT];
    int r;
    if (!e->rec.routes) return 0;
    for (r = 0; r < RK_ROLE_COUNT; r++) routes[r] = 0;
    routes_parse(e->rec.routes, routes);
    return (routes[RK_R_SERIAL_TOUCH] & RK_BIT(RK_K_TOUCH)) != 0;
}

static int touch_enable(struct s9x_eng *e, int want)
{
    static const unsigned char off[4] = { 0, 0, 0, 0 };
    unsigned char v[4];
    unsigned long type = S9X_REG_BINARY, size = sizeof(v), old = 0;
    unsigned i;
    int rc = e->sys->reg_get(e->sys->ctx, S9X_HKLM, S9X_SETTINGS_KEY, "TouchEnable", &type, v, &size), there;

    if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    there = rc == S9X_OK && size == sizeof(v) && (type == S9X_REG_BINARY || type == S9X_REG_DWORD);
    if (rc == S9X_OK && !there) return 1; /* no value the driver reads */
    for (i = 0; there && i < 4; i++) old |= (unsigned long)v[i] << (8 * i);
    if (want && !(there && !old)) {
        if (!e->rec.touch_was) {
            struct s9x_buf b;
            s9x_buf_init(&b, e->sys);
            if (there) s9x_buf_dec(&b, old);
            else s9x_buf_str(&b, "absent");
            if (!take_text(&b, &e->rec.touch_was)) return 0;
        }
        if (!s9x_rec_ahead(e)) return 0;
        e->out.changed = 1;
        return e->sys->reg_set(e->sys->ctx, S9X_SETTINGS_KEY, "TouchEnable", there ? type : S9X_REG_BINARY,
                               off, sizeof(off)) == S9X_OK;
    }
    if (!want && e->rec.touch_was) {
        if (there && !old) { /* a value set since is the user's */
            if (s9x_ieq(e->rec.touch_was, "absent")) {
                rc = e->sys->reg_delete_value(e->sys->ctx, S9X_SETTINGS_KEY, "TouchEnable");
            } else {
                const char *p;
                for (old = 0, p = e->rec.touch_was; *p >= '0' && *p <= '9'; p++)
                    old = old * 10 + (unsigned long)(*p - '0');
                for (i = 0; i < 4; i++) v[i] = (unsigned char)(old >> (8 * i));
                rc = e->sys->reg_set(e->sys->ctx, S9X_SETTINGS_KEY, "TouchEnable", type, v, sizeof(v));
            }
            if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
            e->out.changed = 1;
        }
        return s9x_set(e->sys, &e->rec.touch_was, 0);
    }
    return 1;
}

/* driver: RDCHID.VXD, which reads both settings, stays or is installed;
   without it the exclusions go with it. add: write the ones wanted as
   well; without it only those not wanted any more are put back. */
int s9x_exclusions(struct s9x_eng *e, int driver, int add)
{
    int no_pad = driver && excluded(e, "Options:/NOTP");
    int no_touch = driver && excluded(e, "WinHid:TouchEnable=0");
    /* Touch stays on while the I2C bus of this run is not served yet: a
       serial screen may be the only pointer. A later run turns it off. */
    int touch_later = no_touch && (!add || e->bus_waits);
    if (!no_pad && !no_touch && !e->rec.notp && !e->rec.touch_was && !s9x_serial_pending(e)) return 1;
    return s9x_undo_tree(e, S9X_SETTINGS_KEY) && ((no_pad && !add) || notp(e, no_pad)) &&
           (touch_later || touch_enable(e, no_touch)) && s9x_serial_settings(e, driver, add);
}

/* ---- the rows as text (names Draft) ---- */

const char *s9x_kind_label(int kind)
{
    static const char *const labels[RK_KIND_COUNT] = {
        "Touch pads and pointing sticks", "Mice", "Keyboards", "Touch screens and pens", "Game pads",
        "Settings and calibration program", "Status program (tray icon)"
    };
    return labels[kind];
}

static const char *why_text(const char *key)
{
    static const char *const texts[][2] = {
        { "WHY_KIT_I2C", "This kit does not include the I2C files." },
        { "WHY_KIT_FILE", "A package file is missing or damaged." },
        { "WHY_OTHER_MOUSE", "SYSTEM.INI names another mouse driver." },
        { "WHY_NTKERN", "The Windows 95 USB supplement (NTKERN.VXD) is installed." },
        { "WHY_KBD_I2C", "I2C keyboards work only on Windows NT, 2000 and later." },
        { "WHY_NO_PROGRAM", "Not available on this system." },
        { "LOCK_CALIBRATE", "Needed to calibrate touch screens" },
        { "LOCK_USB_9X", "Needed for USB devices" }
    };
    unsigned i;
    for (i = 0; key && i < sizeof(texts) / sizeof(texts[0]); i++)
        if (s9x_ieq(texts[i][0], key)) return texts[i][1];
    return "Not available on this computer.";
}

/* The prerequisite a waiting route of the kind misses. */
static const char *need_text(const struct s9x_eng *e, int kind)
{
    int r;
    for (r = 0; r < RK_ROLE_COUNT; r++) {
        if (!(rk_kind_roles(kind) & RK_BIT(r)) || e->kin.route[r] != RK_MISSING) continue;
        if (r == RK_R_USB_PAD)
            return e->wdmkit_pads ? "Needs rdc-usb-windows for USB game pads"
                                  : e->wdmkit_found ? S9X_TEXT_WDMKIT_OLD : "Needs rdc-winwdm for USB game pads";
        if (r == RK_R_USB_TOUCHPAD)
            return e->wdmkit_pads ? "Needs rdc-usb-windows for USB touch pads"
                                  : e->wdmkit_found ? S9X_TEXT_WDMKIT_OLD : "Needs rdc-winwdm for USB devices";
        if (r == RK_R_USB_TOUCH && e->wdmkit_ok)
            return "Needs rdc-usb-windows for USB touch screens";
        return r == RK_R_USB_TOUCH ? (e->wdmkit_found ? S9X_TEXT_WDMKIT_OLD : "Needs rdc-winwdm for USB devices")
                                   : "Needs the I2C bus driver, which this computer cannot use yet";
    }
    return "Needs the settings and calibration program, which this computer cannot use yet";
}

/* The strongest finding of the kind, as the row names it. */
static const char *found_text(const struct s9x_eng *e, int kind)
{
    static const struct { int kind, role, state; const char *text; } t[] = {
        { RK_K_TOUCHPAD, RK_R_PS2_POINTER, RK_FOUND, "Found: PS/2 touch pad" },
        { RK_K_TOUCHPAD, RK_R_SMB_PAD, RK_FOUND, "Found: PS/2 touch pad" },
        { RK_K_TOUCHPAD, RK_R_I2C_POINTER, RK_FOUND, "Found: I2C touch pad" },
        { RK_K_TOUCHPAD, RK_R_USB_TOUCHPAD, RK_FOUND, "Found: USB touch pad" },
        { RK_K_MOUSE, RK_R_I2C_POINTER, RK_FOUND, "Found: I2C mouse" },
        { RK_K_KEYBOARD, RK_R_I2C_KEYBOARD, RK_FOUND, "Found: I2C keyboard" },
        { RK_K_TOUCH, RK_R_USB_TOUCH, RK_FOUND, "Found: USB touch screen" },
        { RK_K_TOUCH, RK_R_I2C_DIGITIZER, RK_FOUND, "Found: I2C touch screen or pen" },
        { RK_K_GAMEPAD, RK_R_USB_PAD, RK_FOUND, "Found: USB game pad" },
        { RK_K_TOUCH, RK_R_SERIAL_TOUCH, RK_FOUND, "Serial touch screen" },
        { RK_K_TOUCHPAD, RK_R_PS2_POINTER, RK_POSSIBLE,
          "Possibly present: PS/2 pointing device (touch pad or mouse)" },
        { RK_K_MOUSE, RK_R_PS2_POINTER, RK_POSSIBLE,
          "Possibly present: PS/2 pointing device (touch pad or mouse)" }
    };
    unsigned i;
    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        unsigned named = e->kin.ident[t[i].role];
        if (t[i].kind != kind || e->kin.detect[t[i].role] < t[i].state) continue;
        if (named && !(named & RK_BIT(kind))) continue;
        return t[i].text;
    }
    /* Only named with /add:, no device seen. */
    if (!e->comp[S9X_C_I2C].detected) return I2C_CONTROLLER;
    return "Possibly present: I2C input device (type known after installation)";
}

char s9x_row_mark(const struct s9x_eng *e, int kind)
{
    unsigned bit = RK_BIT(kind);
    return e->kinds.greyed & bit ? '-' : e->kinds.locked & bit ? '*' : e->kinds.ticked & bit ? 'x' : ' ';
}

/* What the touch row says when a serial screen is all it can be for now:
   no other screen is there and no port is set. 0 when that is not so. */
static const char *serial_text(const struct s9x_eng *e)
{
    const struct rk_input *in = &e->kin;
    int r;
    if (in->route[RK_R_SERIAL_TOUCH] != RK_USABLE || in->route[RK_R_SETTINGS] != RK_USABLE) return 0;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if ((rk_kind_roles(RK_K_TOUCH) & RK_BIT(r)) && (in->detect[r] != RK_NOT_FOUND || in->rec_owned[r])) return 0;
    return "Not found";
}

/* Windows 95: the pads' files are there, but nothing shows the pads to
   programs yet: Windows' joystick driver, its registration for the device or the joysticks
   are missing. */
static int no_joystick(const struct s9x_eng *e)
{
#ifdef S9X_FAMILY_95
    return !e->joy.files || !e->joy.served || !(e->joy.mine & ~e->joy.torn);
#else
    (void)e;
    return 0;
#endif
}

void s9x_row_state(const struct s9x_eng *e, int kind, char *out, unsigned size)
{
    const struct rk_result *a = &e->kinds;
    unsigned bit = RK_BIT(kind), installed = 0;
    unsigned long n;
    const char *s, *serial = kind == RK_K_TOUCH ? serial_text(e) : 0;
    int r, st = a->state[kind];

    for (r = 0; r < RK_ROLE_COUNT; r++) installed |= e->kin.rec_owned[r];
    if (a->greyed & bit) {
        s9x_copy(out, size, "Not available: ");
        n = s9x_len(out);
        s9x_copy(out + n, (unsigned)(size - n), why_text(a->why[kind]));
        return;
    }
    if (a->locked & bit) s = why_text(a->why[kind]);
    else if (serial) s = serial;
    else if (a->kind_pending[kind] || st == RK_ST_MISSING || waits_found(e, kind)) s = need_text(e, kind);
    else if (kind == RK_K_TOUCHPAD && excluded(e, "Options:/NOTP")) s = "The touch pad works as a plain mouse.";
    else if (a->coupled & bit)
        s = kind == RK_K_TOUCHPAD ? "Still served by the I2C driver while another I2C device is selected." :
            kind == RK_K_KEYBOARD ? "The I2C keyboard is still served while another I2C device is selected." :
                                    "Still served while another device on the same driver is selected.";
    else if (a->idle & bit) s = "Nothing to install now";
    else if (a->ticked & installed & bit)
        s = kind == RK_K_GAMEPAD && no_joystick(e) ? "Not installed now" : "Installed";
    else if (RK_PROGRAM_KINDS & bit) s = "";
    else if (e->kin.record && (a->new_found & ~a->ticked & bit)) s = "Found, not installed";
    else if (st == RK_ST_FOUND || st == RK_ST_POSSIBLE) s = found_text(e, kind);
    else if (st == RK_ST_UNDETECTABLE && e->i2c_controller && kind != RK_K_GAMEPAD)
        s = I2C_CONTROLLER;
    else if (st == RK_ST_UNDETECTABLE) s = "Cannot be detected. Select it if the device is connected.";
    else if (kind == RK_K_TOUCH && e->kin.detect[RK_R_USB_TOUCH] && e->kin.route[RK_R_USB_TOUCH] == RK_REFUSED)
        s = why_text(e->kin.why[RK_R_USB_TOUCH]); /* the screen is there, but only a serial one can be served */
    else s = "Not found";
    s9x_copy(out, size, s);
}

void s9x_describe_rows(const struct s9x_eng *e, struct s9x_buf *b)
{
    char mark[8], text[S9X_ROW_STATE];
    int k;
    s9x_copy(mark, sizeof(mark), "  [ ] ");
    if (e->rows_page) describe_conns(e, b);
    for (k = 0; k < (e->rows_page ? 0 : RK_KIND_COUNT); k++) {
        mark[3] = s9x_row_mark(e, k);
        s9x_buf_str(b, mark);
        s9x_buf_str(b, s9x_kind_label(k));
        s9x_row_state(e, k, text, sizeof(text));
        if (text[0]) s9x_buf_str(b, " - ");
        s9x_buf_line(b, text);
    }
    for (k = 0; k < RK_KIND_COUNT; k++)
        if (e->kinds.skipped & RK_BIT(k)) {
            s9x_buf_str(b, "  ");
            s9x_buf_str(b, rk_kind_token(k));
            s9x_buf_line(b, " is not available on this system and was skipped.");
        }
}

/* The request as the user changed it, never the ticks a lock added. */
int s9x_row_toggle(struct s9x_eng *e, int kind)
{
    int g;

    if (kind < 0 || kind >= RK_KIND_COUNT || ((e->kinds.greyed | e->kinds.locked) & RK_BIT(kind))) return 0;
    e->choice = e->kinds.requested ^ RK_BIT(kind);
    e->choice_given = 1;
    for (g = 0; g < S9X_UNT_COUNT; g++)
        if (kind == untried_groups[g].kind) e->untried_added[g] = 0;    /* the user has said */
    s9x_solve(e);
    return 1;
}

/* ---- the log ---- */

static void log_device(const struct s9x_eng *e, const struct s9x_dev *d)
{
    char line[400], num[12];
    const char *ids = d->ids && d->ids[0] ? d->ids : d->path;
    const char *driver = d->infpath && d->infpath[0] ? d->infpath : d->devloader;
    unsigned long v = d->problem;
    unsigned n = 0, k = sizeof(num) - 1;

    while (ids[n] && !(ids != d->path && ids[n] == ',') && n + 1 < sizeof(line)) {
        line[n] = ids[n];
        n++;
    }
    line[n] = 0;
    num[k] = 0;
    do {
        num[--k] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    s9x_copy(line + n, (unsigned)(sizeof(line) - n), "; driver ");
    n = (unsigned)s9x_len(line);
    s9x_copy(line + n, (unsigned)(sizeof(line) - n), driver && driver[0] ? s9x_base(driver) : "none");
    n = (unsigned)s9x_len(line);
    s9x_copy(line + n, (unsigned)(sizeof(line) - n), "; problem ");
    n = (unsigned)s9x_len(line);
    s9x_copy(line + n, (unsigned)(sizeof(line) - n), num + k);
    s9x_logf(e->sys, "Found:   device ", line, 0);
}

void s9x_log_found(const struct s9x_eng *e)
{
    static struct s9x_conn row;
    static struct s9x_untried untried;
    const struct conn *c;
    unsigned j;
    int i, devices;

    for (i = 0; (c = conn_at(e, i)) != 0; i++) {
        const char *label = c->label[0] == '&' ? c->label + 1 : c->label;
        s9x_conn_row(e, i, &row);
        s9x_logf(e->sys, "Found: ", label,
                 row.found > 0 ? (row.usable ? ": found, offered" : ": found, not offered") :
                 row.found < 0 ? (row.usable ? ": Setup cannot tell, offered" : ": Setup cannot tell, not offered") :
                 row.usable ? ": not found, offered" : ": not found, not offered");
        devices = 0;
        for (j = 0; j < e->devs.count; j++)
            if (of_role(e, c->role, &e->devs.v[j])) {
                log_device(e, &e->devs.v[j]);
                devices++;
            }
        /* The row's own words say why, where no device line does. */
        if (!devices || !row.usable) s9x_log_lines(e->sys, "Found:   ", row.detail);
    }
    for (i = 0; i < s9x_untried_count(e); i++) {
        s9x_untried_row(e, i, &untried);
        s9x_logf(e->sys, "Found: ", untried.label,
                 untried.found > 0 ? (untried.usable ? ": found, offered" : ": found, not offered") :
                                     ": not found, not offered");
    }
}

/* /yes with an /add: for which nothing is installed, as no such device is
   here: the run goes on without it and says so. */
void s9x_asked_missing(struct s9x_eng *e)
{
    static const char left[] = "Not found, so not installed: ";
    char text[sizeof(left) + 32];
    int k, r;
    for (k = 0; k < RK_KIND_COUNT; k++) {
        if (e->opt->sw.add_all || !(e->opt->sw.add & RK_BIT(k)) || !rk_kind_roles(k)) continue;
        /* A part is planned for it: an I2C bus that cannot be listed, or a USB
           screen that is plugged in later. */
        if (e->kinds.kind_roles[k]) continue;
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if ((rk_kind_roles(k) & RK_BIT(r)) && (e->kin.detect[r] >= RK_POSSIBLE || e->kin.rec_owned[r])) break;
        if (r < RK_ROLE_COUNT || (k == RK_K_TOUCH && e->opt->serial == 1)) continue;
        s9x_copy(text, sizeof(text), left);
        s9x_copy(text + sizeof(left) - 1, sizeof(text) - sizeof(left) + 1, rk_kind_token(k));
        s9x_name(e, text, 0);
    }
}

void s9x_log_chosen(const struct s9x_eng *e, const char *by)
{
    static struct s9x_conn row;
    static struct s9x_untried untried;
    const struct conn *c;
    int i, r, any = 0;

    for (i = 0; (c = conn_at(e, i)) != 0; i++) {
        int owned = 0;
        s9x_conn_row(e, i, &row);
        if (!row.on) continue;
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if ((c->roles & RK_BIT(r)) && e->kin.rec_owned[r]) owned = 1;
        s9x_logf(e->sys, "Chosen: ", c->label[0] == '&' ? c->label + 1 : c->label,
                 owned ? " (installed)" : by);
        any = 1;
    }
    for (i = 0; i < s9x_untried_count(e); i++) {
        s9x_untried_row(e, i, &untried);
        if (!untried.on) continue;
        s9x_logf(e->sys, "Chosen: ", untried.label, by);
        any = 1;
    }
    if (e->serial > 0 && (e->kinds.ticked & RK_BIT(RK_K_TOUCH))) {
        s9x_logf(e->sys, "Chosen: serial touch screen ", e->serial_choice, by);
        any = 1;
    }
    if (!any) s9x_logf(e->sys, "Chosen: no device row", 0, 0);
}

/* Why the choice cannot be applied, or 0. All rows off over an install is
   its removal, which the plan asks about. */
const char *s9x_choice_refusal(struct s9x_eng *e)
{
    const struct rk_result *a = &e->kinds;
    int k;
    const char *serial = s9x_serial_refusal(e);
    if (serial) return serial;
    if (a->status == RK_LOCKED_DROP) {
        for (k = 0; k < RK_KIND_COUNT; k++)
            if ((a->locked & e->opt->sw.drop & RK_BIT(k)) != 0) break;
        if (k < RK_KIND_COUNT && a->why[k] && s9x_ieq(a->why[k], "LOCK_USB_9X"))
            return "Settings and calibration program: needed for USB devices. It cannot be left out.";
        return "Settings and calibration program: needed to calibrate touch screens. It cannot be left out.";
    }
    if (a->status == RK_NOTHING) return "Select at least one item to install.";
    if (a->status == RK_OK && !a->keep) return "The selected items have nothing to install on this computer.";
    return 0;
}
