/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The serial touch screen of /serial= and /noserial (record 0011 section
   7.6.9, record 0033 section 5.4). The value is SerialTouch in Setup's
   settings key, which RDCHID.VXD reads when Windows starts. Setup writes
   it only by an explicit choice, never opens or probes a port, and records
   what stood there. */
#include "s9xeng.h"

#define VALUE "SerialTouch"
#define PLAT_SECTION "PLATDRV"

/* 1 a string in out, 0 no value, -1 something Setup cannot keep, -2 the
   value could not be read. */
static int current(struct s9x_eng *e, char *out, unsigned size)
{
    unsigned long type = 0, n = size - 1;
    int rc;

    out[0] = 0;
    rc = e->sys->reg_get(e->sys->ctx, S9X_HKLM, S9X_SETTINGS_KEY, VALUE, &type,
                         (unsigned char *)out, &n);
    if (rc != S9X_OK) {
        out[0] = 0;
        if (rc == S9X_ABSENT) return 0;
        return rc == S9X_SMALL ? -1 : -2;
    }
    if (type != S9X_REG_SZ) return -1;
    if (n >= size) n = size - 1;
    out[n] = 0;
    for (n = 0; out[n]; n++)
        if (out[n] == '\r' || out[n] == '\n') return -1;
    /* The INFs seed an empty value where there is none, and the driver reads
       it as it reads no value: no port. */
    return out[0] != 0;
}

/* The record holds a value as "=text|" and no value as "-": the mark at
   the end keeps blanks the record's reader would trim. */
#define CODED (S9X_PATH + 2)

static void encode(char *out, const char *value, int there)
{
    unsigned long n;
    out[0] = there ? '=' : '-';
    out[1] = 0;
    if (!there) return;
    s9x_copy(out + 1, S9X_PATH, value);
    n = s9x_len(out);
    out[n] = '|';
    out[n + 1] = 0;
}

static int is(const char *coded, const char *value, int there)
{
    char now[CODED];
    unsigned i;
    if (!coded) return 0;
    encode(now, value, there);
    for (i = 0; now[i] && now[i] == coded[i]; i++) {}
    return !now[i] && !coded[i];
}

static int ours(struct s9x_eng *e, const char *value, int there)
{
    return is(e->rec.serial_set, value, there) || is(e->rec.serial_from, value, there);
}

static int put_value(struct s9x_eng *e, const char *coded)
{
    char v[CODED];
    unsigned long n;
    int rc;
    if (coded[0] == '=') {
        s9x_copy(v, sizeof(v), coded + 1);
        n = s9x_len(v);
        if (n && v[n - 1] == '|') v[n - 1] = 0;
        rc = s9x_reg_set_string(e->sys, S9X_SETTINGS_KEY, VALUE, v);
    } else {
        rc = e->sys->reg_delete_value(e->sys->ctx, S9X_SETTINGS_KEY, VALUE);
        if (rc == S9X_ABSENT) rc = S9X_OK;
    }
    if (rc != S9X_OK) return 0;
    /* The driver reads the port when Windows starts. */
    e->out.changed = e->out.restart = 1;
    return 1;
}

/* value NULL: no port. The record names both the old and the new value
   before the write, so that a run stopped between knows either as its own. */
static int take(struct s9x_eng *e, const char *value)
{
    char cur[S9X_PATH], was[CODED], from[CODED], to[CODED];
    int there = current(e, cur, sizeof(cur));

    if (there < 0) return 0;
    if (!value && !there && !e->rec.serial_set) return 1;
    encode(from, cur, there);
    encode(to, value ? value : "", value != 0);
    if (ours(e, cur, there) && e->rec.serial_was) s9x_copy(was, sizeof(was), e->rec.serial_was);
    else s9x_copy(was, sizeof(was), from);
    e->serial_back = 0;
    if (!s9x_set(e->sys, &e->rec.serial_was, was) || !s9x_set(e->sys, &e->rec.serial_set, to) ||
        !s9x_set(e->sys, &e->rec.serial_from, from) || !s9x_rec_ahead(e))
        return 0;
    if (!is(to, cur, there)) {
        if (!put_value(e, to)) return 0;
        s9x_log(e->sys, "SerialTouch set: ", value ? value : "(removed)", 0);
    }
    return 1;
}

/* What stood there before comes back; a value changed since is the user's. */
static int give_back(struct s9x_eng *e)
{
    char cur[S9X_PATH];
    int there;

    if (!e->rec.serial_set) return 1;
    there = current(e, cur, sizeof(cur));
    /* Unread, the record stays for a later run. */
    if (there == -2) return 0;
    if (there >= 0 && ours(e, cur, there) && e->rec.serial_was && !is(e->rec.serial_was, cur, there)) {
        /* The record keeps both values until the run has ended: a failed
           step after this one brings Setup's value back. */
        char from[CODED];
        encode(from, cur, there);
        if (!s9x_set(e->sys, &e->rec.serial_set, e->rec.serial_was) ||
            !s9x_set(e->sys, &e->rec.serial_from, from) || !s9x_rec_ahead(e))
            return 0;
        e->serial_back = 1;
        return put_value(e, e->rec.serial_was);
    }
    return s9x_set(e->sys, &e->rec.serial_set, 0) && s9x_set(e->sys, &e->rec.serial_was, 0) &&
           s9x_set(e->sys, &e->rec.serial_from, 0);
}

/* The value there is the one Setup set. */
int s9x_serial_done(struct s9x_eng *e)
{
    char v[S9X_PATH];
    int there = current(e, v, sizeof(v));
    return there >= 0 && is(e->rec.serial_set, v, there);
}

/* The port the run ends with is named. */
int s9x_serial_port(struct s9x_eng *e)
{
    char v[S9X_PATH];
    if (e->serial) return e->serial > 0;
    return current(e, v, sizeof(v)) > 0 && s9x_trim(v, s9x_len(v)).n != 0;
}

/* A port is set now, by whomever. */
int s9x_serial_there(struct s9x_eng *e)
{
    char v[S9X_PATH];
    return current(e, v, sizeof(v)) > 0;
}

/* The serial screen is part of what this run installs or keeps. */
int s9x_serial_served(struct s9x_eng *e)
{
    return (e->kinds.routes[RK_R_SERIAL_TOUCH] & RK_BIT(RK_K_TOUCH)) != 0 && s9x_serial_port(e);
}

int s9x_serial_pending(struct s9x_eng *e)
{
    return e->serial != 0 || e->rec.serial_set != 0;
}

/* A port Setup removed by /noserial stays removed on later runs: what stood
   there comes back with the removal, or when the driver is taken out. */
static int removed_by_choice(const struct s9x_eng *e)
{
    /* A handback records no port only where none was there before: that run,
       stopped, is finished like any other. */
    return e->rec.serial_set && e->rec.serial_set[0] == '-' && e->rec.serial_was && e->rec.serial_was[0] == '=' &&
           !e->uninstall && !(e->retire & S9X_P_VXD);
}

/* driver: RDCHID.VXD stays or is installed. add: the devices are bound.
   /noserial holds without the driver too. */
int s9x_serial_settings(struct s9x_eng *e, int driver, int add)
{
    if (e->uninstall) return give_back(e);
    if (e->serial < 0) return add ? take(e, 0) : 1;
    /* Only once the devices are bound: a driver a controller still needs
       stays, and its port with it. */
    if (!add || e->serial == 0 && removed_by_choice(e)) return 1;
    if (!driver) return e->retire_held ? 1 : give_back(e);
    if (!(e->kinds.routes[RK_R_SERIAL_TOUCH] & RK_BIT(RK_K_TOUCH))) return give_back(e);
    return e->serial > 0 ? take(e, e->serial_choice) : 1;
}

/* ---- is the port one that can be used ---- */

/* The value is the port's name, in any case. */
static int names_port(struct s9x_eng *e, const char *key, const char *value, const char *com)
{
    char v[S9X_PATH];
    return s9x_reg_string(e->sys, key, value, v, sizeof(v)) == S9X_OK && s9x_ieq(v, com);
}

/* /COM1 in a list of options reserves COM1 for the driver's log. */
static int reserves_com1(const char *p, unsigned long n)
{
    unsigned long i;
    for (i = 0; i + 5 <= n; i++)
        if (s9x_ieqn(p + i, "/COM1", 5) && (i + 5 == n || p[i + 5] == ' ' || p[i + 5] == '\t' ||
                                            p[i + 5] == '/' || p[i + 5] == 0))
            return 1;
    return 0;
}

/* The node is one of Windows' ports. */
static int is_port(struct s9x_eng *e, const struct s9x_dev *d, const char *key)
{
    char cls[32];
    return (s9x_reg_string(e->sys, key, "Class", cls, sizeof(cls)) == S9X_OK && s9x_ieq(cls, "Ports")) ||
           (d->driver && s9x_ieqn(d->driver, "Ports\\", 6));
}

/* 1 when Windows has the port, present, and nothing Setup can know of
   holds it: a mouse or a modem of Windows, or COM1 kept for a log. */
int s9x_serial_port_ok(struct s9x_eng *e, const char *choice)
{
    char com[16], key[S9X_PATH], cls[32], opts[S9X_PATH];
    const struct s9x_dev *port = 0;
    struct s9x_span v;
    unsigned i, n;

    for (n = 0; n + 1 < sizeof(com) && choice[n] && choice[n] != ' '; n++) com[n] = choice[n];
    com[n] = 0;
    if (choice[n] && choice[n] != ' ') return 0;
    if (s9x_ieq(com, "COM1")) {
        if (s9x_reg_string(e->sys, S9X_SETTINGS_KEY, "Options", opts, sizeof(opts)) == S9X_OK &&
            reserves_com1(opts, s9x_len(opts)))
            return 0;
        if (e->system_ini && s9x_ini_get(e->system_ini, PLAT_SECTION, "Options", &v) &&
            reserves_com1(v.p, v.n))
            return 0;
    }
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        int named, attached = 0, ports;

        if (!d->present || !s9x_join(key, sizeof(key), S9X_ENUM, d->path)) continue;
        named = names_port(e, key, "PortName", com);
        ports = is_port(e, d, key);
        if (s9x_reg_string(e->sys, key, "Class", cls, sizeof(cls)) != S9X_OK) cls[0] = 0;
        if (d->driver && s9x_join(key, sizeof(key), S9X_CLASS, d->driver)) {
            named = named || names_port(e, key, "PortName", com);
            if (!ports) attached = names_port(e, key, "AttachedTo", com);
        }
        if (ports && named) port = d;
        else if (attached || (named && (s9x_ieq(cls, "Mouse") || s9x_ieq(cls, "Modem")))) return 0;
    }
    if (!port) return 0;
    /* A device Windows enumerated on the port itself. */
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (d->present && s9x_istarts(d->path, "SERENUM\\") && d->driver &&
            (s9x_istarts(d->driver, "Mouse\\") || s9x_istarts(d->driver, "Modem\\")) &&
            s9x_hid_parent(d->path, port->path))
            return 0;
    }
    return 1;
}

/* Why the serial box is greyed, where the page says it, or 0. */
const char *s9x_serial_why(const struct s9x_eng *e)
{
    return e->foreign_mouse ? "SYSTEM.INI names another mouse driver." : 0;
}

/* Why the serial choice cannot be applied, or 0. */
const char *s9x_serial_refusal(struct s9x_eng *e)
{
    if (e->serial <= 0) return 0;
    if (s9x_serial_why(e)) return s9x_serial_why(e);
    if (!(e->kinds.ticked & RK_BIT(RK_K_TOUCH))) return 0;
    return s9x_serial_port_ok(e, e->serial_choice) ? 0 : "No touch screen can be used on this serial port.";
}

/* ---- the plan ---- */

/* The same questions as s9x_serial_settings asks. */
void s9x_serial_describe(struct s9x_eng *e, struct s9x_buf *b)
{
    char v[S9X_PATH];
    int there = current(e, v, sizeof(v)), served;
    unsigned long n;

    /* A reduced run touches no setting but a port /noserial removes. */
    if (!e->uninstall && e->serial >= 0 && e->opt->vxdonly == 1) return;
    served = !e->uninstall && (e->parts & S9X_P_VXD) &&
             (e->kinds.routes[RK_R_SERIAL_TOUCH] & RK_BIT(RK_K_TOUCH));
    if (!e->uninstall && e->serial > 0 && served) {
        s9x_buf_str(b, "  Serial touch screen: ");
        s9x_buf_line(b, e->serial_choice);
    } else if (!e->uninstall && e->serial < 0) {
        if (there > 0) {
            e->takes_back = 1;
            s9x_buf_line(b, "  Remove the serial touch screen port");
        }
    } else if (!served && !removed_by_choice(e) && e->rec.serial_set && e->rec.serial_was && there >= 0 && ours(e, v, there) &&
               !is(e->rec.serial_was, v, there)) {
        /* What stood there before Setup comes back. */
        e->takes_back = 1;
        if (e->rec.serial_was[0] != '=') {
            s9x_buf_line(b, "  Remove the serial touch screen port");
            return;
        }
        n = s9x_len(e->rec.serial_was);
        s9x_buf_str(b, "  Serial touch screen: ");
        s9x_buf_add(b, e->rec.serial_was + 1, n > 2 ? n - 2 : 0);
        s9x_buf_add(b, "\r\n", 2);
    }
}

/* The next present port Windows has, from *at on. */
int s9x_serial_port_at(struct s9x_eng *e, unsigned *at, char name[8])
{
    char key[S9X_PATH], v[S9X_PATH];
    while (*at < e->devs.count) {
        const struct s9x_dev *d = &e->devs.v[(*at)++];
        if (!d->present || !s9x_join(key, sizeof(key), S9X_ENUM, d->path) || !is_port(e, d, key)) continue;
        /* The name is in the node's key or in its class key. */
        if (s9x_reg_string(e->sys, key, "PortName", v, sizeof(v)) != S9X_OK &&
            (!d->driver || !s9x_join(key, sizeof(key), S9X_CLASS, d->driver) ||
             s9x_reg_string(e->sys, key, "PortName", v, sizeof(v)) != S9X_OK))
            continue;
        if (s9x_ieqn(v, "COM", 3) && s9x_len(v) < 8) {
            s9x_copy(name, 8, v);
            return 1;
        }
    }
    return 0;
}

/* ---- the row of the window ---- */

static void word(const char **p, char *out, unsigned size)
{
    unsigned n = 0;
    while (**p == ' ' || **p == '\t') (*p)++;
    while (**p && **p != ' ' && **p != '\t') {
        if (n + 1 < size) out[n++] = **p;
        (*p)++;
    }
    out[n] = 0;
}

/* Port, baud and controller of the choice, else of the value there is. */
static void words(struct s9x_eng *e, char *port, char *baud, char *controller)
{
    char v[S9X_PATH], w[16];
    const char *p = v;
    unsigned i;

    if (e->serial_choice[0]) s9x_copy(v, sizeof(v), e->serial_choice);
    else if (current(e, v, sizeof(v)) <= 0) v[0] = 0;
    word(&p, port, 8);
    if (!port[0]) s9x_copy(port, 8, "COM1");
    baud[0] = 0;
    s9x_copy(controller, 16, "auto");
    for (i = 0; i < 2; i++) {
        word(&p, w, sizeof(w));
        if (w[0] >= '0' && w[0] <= '9') s9x_copy(baud, 10, w);
        else if (w[0]) s9x_copy(controller, 16, w);
    }
}

void s9x_serial_row(struct s9x_eng *e, int *on, int *usable, char *port, char *controller)
{
    char baud[10];
    words(e, port, baud, controller);
    *usable = !e->foreign_mouse && e->opt->vxdonly != 1 && !(e->kinds.greyed & RK_BIT(RK_K_TOUCH));
    *on = e->serial > 0 ? (e->kinds.ticked & RK_BIT(RK_K_TOUCH)) != 0 : s9x_serial_served(e);
}

/* The check box or a list was changed. A baud rate belongs to the
   controller it came with. */
void s9x_serial_choose(struct s9x_eng *e, int on, const char *port, const char *controller)
{
    char was_port[8], baud[10], was[16], text[64], made[sizeof(e->serial_choice)];
    const char *part[3];
    unsigned i, k, n = 0;

    words(e, was_port, baud, was);
    if (!s9x_ieq(was, controller)) baud[0] = 0;
    part[0] = port;
    part[1] = baud;
    part[2] = controller;
    for (i = 0; i < 3; i++) {
        if (!part[i][0]) continue;
        if (n && n + 1 < sizeof(text)) text[n++] = ',';
        for (k = 0; part[i][k] && n + 1 < sizeof(text); k++) text[n++] = part[i][k];
    }
    text[n] = 0;
    /* A port the box is cleared over need not be one that can be set. */
    if (s9x_serial_text(text, made, sizeof(made))) s9x_copy(e->serial_choice, sizeof(e->serial_choice), made);
    else if (on) return;
    if (on) {
        e->serial = 1;
        e->rows_off &= ~RK_BIT(RK_R_SERIAL_TOUCH);    /* the page started it clear */
        if (!(e->kinds.requested & RK_BIT(RK_K_TOUCH))) {
            e->choice = e->kinds.requested | RK_BIT(RK_K_TOUCH);
            e->choice_given = e->serial_ticked = 1;
        }
    } else {
        e->serial = -1;
        if (e->serial_ticked) {
            /* An untried screen still ticked needs the kind; it goes with that row. */
            if (e->comp[s9x_untried_comp(S9X_UNT_PANELS)].take_untried)
                e->untried_added[S9X_UNT_PANELS] = 1;
            else if (!e->screen_ticked) {
                e->choice = e->kinds.requested & ~RK_BIT(RK_K_TOUCH);
                e->choice_given = 1;
            }
            e->serial_ticked = 0;
        }
    }
    s9x_solve(e);
}
