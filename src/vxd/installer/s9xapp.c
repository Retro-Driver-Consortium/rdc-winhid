/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The application files: RDCHCF32.EXE from the kit root's tools folder
   (record 0011 section 4, release folders) with README.TXT and SETTINGS.TXT,
   which it opens, into the install directory by
   the whose-file rules (record 0019 section 4), the Control Panel applet
   RDCHID.CPL that opens it from the kit folder into the Windows SYSTEM
   folder, where another program's file of that name is left, and the Start menu items
   that open it, in the "RDC WinHID" group of the Programs folder (names
   Draft). "RDC WinHID Settings" opens the program with no switch and is
   made whenever the program is installed (record 0011 section 6 step 6,
   as record 0033 section 6.3 amends it); the other items are created
   only for a device type the facts show; items stay once made (a type the driver did not see at one start is
   not taken as gone) and only the items Setup created, as the install
   record lists them, are removed, the group folder with them when it is
   left empty.

   The facts, in the order they are read:
   - a present PS/2 pointing node whose device id or HardwareID or
     CompatibleIDs entry starts, after its enumerator and '*', with one of
     the touch pad prefixes RDCHID.VXD routes (SYN, ETD, LEN0, DLL, HPQ,
     pnpin.c input_kind): a touch pad;
   - a present node of the kit's USB touch models (95), or a device the
     record holds for the usb row: a touch screen;
   - after a restart has started the installed RDCHID.VXD, the device
     records it returns for RDCHCTL_LIST_DEVICES (record 0006 section 4,
     record 0007 section 8), served or in fallback: the touch pad protocols
     (Synaptics, ALPS, ELAN, RMI4 and ELAN over SMBus, I2C touch pad), a
     TrackPoint or a stick behind a pad, and the touch screen and pen
     protocols (I2C, USB, serial). The VxD writes no other record of the
     devices it identified: its registry values are the refusals of
     HKLM\Software\RDC\WinHid\Diagnostics and its log is a ring in memory.
   An I2C HID node (ACPI\PNP0C50) alone does not say whether it is a pad
   or a screen, and no PnP id names a TrackPoint, so those come from the
   driver's records only: /verify after the restart adds their items. */
#include "s9xeng.h"
#include "rdchdiag.h"

#define APP_NAME      "RDCHCF32.EXE"
#define APP_FOLDER    "tools"
#define APP_COMPONENT "app"
#define APP_GROUP     "RDC WinHID"
#define CPL_NAME      "RDCHID.CPL"
/* The status program (record 0033 section 6.5): the tray agent of the
   folder, started by a link in the Startup group. */
#define MON_NAME      "RDCHMON.EXE"
#define MON_COMPONENT "status"
#define MON_LINK      "RDCHMON"

static const struct {
    const char *name, *args, *why;
} items[S9X_APP_TYPES] = {
    { "RDC WinHID Settings", "", "the settings program" },
    { "Touchpad settings", "/touchpad", "a touch pad" },
    { "TrackPoint settings", "/trackpoint", "a TrackPoint" },
    { "Calibrate touch screen", "/calibrate", "a touch screen" }
};

static const char *const pad_prefixes[] = { "SYN", "ETD", "LEN0", "DLL", "HPQ", 0 };

static void found(struct s9x_eng *e, enum s9x_app_type t, const char *why)
{
    if (e->app_type[t]) return;
    e->app_type[t] = 1;
    e->app_why[t] = why;
}

/* One id ("ACPI\SYN1B1C", "*SYN0002" or a bare "SYN0002") against the pad
   prefixes; an Enum path's device part is passed the same way. */
static int pad_id(const char *p, unsigned long n)
{
    unsigned long i, k;
    for (i = 0; i < n && p[i] != '\\'; i++) {}
    if (i < n) {
        p += i + 1;
        n -= i + 1;
    }
    if (n && *p == '*') {
        p++;
        n--;
    }
    for (k = 0; pad_prefixes[k]; k++) {
        unsigned long m = s9x_len(pad_prefixes[k]);
        if (n >= m && s9x_ieqn(p, pad_prefixes[k], m)) return 1;
    }
    return 0;
}

int s9x_pad_node(const struct s9x_dev *d)
{
    const char *p = d->ids, *c;
    unsigned long i;

    /* The device part of the Enum path: "ACPI\SYN1B1C\..." */
    for (c = d->path; *c && *c != '\\'; c++) {}
    if (*c) {
        const char *b = c + 1;
        for (c = b; *c && *c != '\\'; c++) {}
        if (pad_id(b, (unsigned long)(c - b))) return 1;
    }
    while (p && *p) {
        struct s9x_span s;
        for (i = 0; p[i] && p[i] != ','; i++) {}
        s = s9x_trim(p, i);
        if (s.n && pad_id(s.p, s.n)) return 1;
        p += i;
        if (*p == ',') p++;
    }
    return 0;
}

static int enumerator_is(const char *path, const char *name)
{
    unsigned long n = s9x_len(name);
    return s9x_ieqn(path, name, n) && path[n] == '\\';
}

static int dev_present(struct s9x_eng *e, const char *path)
{
    unsigned i;
    for (i = 0; i < e->devs.count; i++)
        if (e->devs.v[i].present && s9x_ieq(e->devs.v[i].path, path)) return 1;
    return 0;
}

static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) |
           ((unsigned long)p[3] << 24);
}

/* Opening RDCHID.VXD by name loads it when it is not running; before a
   restart the installed one is not, so only /verify (run at the restart)
   and a run over an install already verified, or one whose restart has
   come, ask the driver. */
static int driver_running(struct s9x_eng *e)
{
    if (!e->sys->driver_devices) return 0;
    if (e->opt->verify == 1) return 1;
    return e->rec.exists && e->rec.phase && (s9x_ieq(e->rec.phase, "done") || !e->earlier);
}

static void driver_facts(struct s9x_eng *e)
{
    /* The route and kind of each protocol that tells one (rk_input ident). */
    static const struct { unsigned long proto; int role, kind; } ident[] = {
        { RDCH_PROTOCOL_SYNAPTICS, RK_R_PS2_POINTER, RK_K_TOUCHPAD },
        { RDCH_PROTOCOL_ALPS, RK_R_PS2_POINTER, RK_K_TOUCHPAD },
        { RDCH_PROTOCOL_ELAN, RK_R_PS2_POINTER, RK_K_TOUCHPAD },
        { RDCH_PROTOCOL_TRACKPOINT, RK_R_PS2_POINTER, RK_K_TOUCHPAD },
        { RDCH_PROTOCOL_RMI4_SMBUS, RK_R_SMB_PAD, RK_K_TOUCHPAD },
        { RDCH_PROTOCOL_ELAN_SMBUS, RK_R_SMB_PAD, RK_K_TOUCHPAD },
        { RDCH_PROTOCOL_I2C_TOUCHPAD, RK_R_I2C_POINTER, RK_K_TOUCHPAD },
        { RDCH_PROTOCOL_I2C_MOUSE, RK_R_I2C_POINTER, RK_K_MOUSE },
        { RDCH_PROTOCOL_I2C_KEYBOARD, RK_R_I2C_KEYBOARD, RK_K_KEYBOARD },
        { RDCH_PROTOCOL_I2C_TOUCHSCREEN, RK_R_I2C_DIGITIZER, RK_K_TOUCH },
        { RDCH_PROTOCOL_I2C_PEN, RK_R_I2C_DIGITIZER, RK_K_TOUCH }
    };
    unsigned long cap = (unsigned long)RDCH_EV_MAX * RDCH_EV_SIZE, len = 0, off;
    unsigned char *buf;
    unsigned i;

    for (i = 0; i < RK_ROLE_COUNT; i++) e->drv_ident[i] = 0;
    e->drv_pointer = 0;
    if (!driver_running(e)) return;
    buf = s9x_alloc(e->sys, cap);
    if (!buf) return;
    if (e->sys->driver_devices(e->sys->ctx, buf, cap, &len) == S9X_OK && len <= cap) {
        for (off = 0; off + RDCH_EV_SIZE <= len; off += RDCH_EV_SIZE) {
            const unsigned char *r = buf + off;
            unsigned long state = le32(r + RDCH_EV_STATE), proto = le32(r + RDCH_EV_PROTOCOL);
            if (le32(r + RDCH_EV_BYTES) != RDCH_EV_SIZE ||
                le32(r + RDCH_EV_VERSION) != RDCH_DIAG_VERSION ||
                (state != RDCH_STATE_SERVED && state != RDCH_STATE_FALLBACK))
                continue;
            if (proto != RDCH_PROTOCOL_I2C_KEYBOARD) e->drv_pointer = 1;
            for (i = 0; i < sizeof(ident) / sizeof(ident[0]); i++)
                if (ident[i].proto == proto) e->drv_ident[ident[i].role] |= RK_BIT(ident[i].kind);
            switch (proto) {
            case RDCH_PROTOCOL_SYNAPTICS:
            case RDCH_PROTOCOL_ALPS:
            case RDCH_PROTOCOL_ELAN:
            case RDCH_PROTOCOL_RMI4_SMBUS:
            case RDCH_PROTOCOL_ELAN_SMBUS:
            case RDCH_PROTOCOL_I2C_TOUCHPAD:
                found(e, S9X_APP_TOUCHPAD, "the driver identified a touch pad");
                break;
            case RDCH_PROTOCOL_TRACKPOINT:
                found(e, S9X_APP_TRACKPOINT, "the driver identified a TrackPoint");
                break;
            case RDCH_PROTOCOL_I2C_TOUCHSCREEN:
            case RDCH_PROTOCOL_I2C_PEN:
            case RDCH_PROTOCOL_USB_TOUCH:
                found(e, S9X_APP_TOUCH, "the driver identified a touch screen");
                break;
            case RDCH_PROTOCOL_SERIAL_TOUCH:
                /* With /noserial the port is served only until the restart. */
                if (e->serial >= 0)
                    found(e, S9X_APP_TOUCH, "the driver identified a touch screen");
                break;
            default:
                break;
            }
            if (le32(r + RDCH_EV_CAPS) & RDCH_CAP_STICK_PASSTHROUGH)
                found(e, S9X_APP_TRACKPOINT, "the driver identified a stick behind the pad");
        }
    }
    s9x_free(e->sys, buf);
}

/* After s9x_app_facts at the check of the first start: the PS/2 device that
   Setup gave to RDCHID.VXD is not among the devices it serves, and nothing
   shows another pointer that works. RDCHID.VXD lists no device it could not
   identify, and gives no list when it does not run. */
int s9x_no_pointer(struct s9x_eng *e)
{
    const struct s9x_obj *o;
    unsigned i;
    int ours = 0;

    if (e->drv_pointer) return 0;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (!d->present) continue;
        if (d->devloader && s9x_ieq(s9x_base(d->devloader), "RDCHID.VXD")) {
            if (d->kind != RDCHUP_PS2_MOUSE) continue;
            for (o = e->rec.objs; o; o = o->next)
                if (o->kind == S9X_OBJ_DEVICE && s9x_ieq(o->path, d->path)) ours = 1;
        } else if (d->driver && s9x_ieqn(d->driver, "Mouse\\", 6) && !d->problem) {
            return 0;           /* a USB or serial mouse of Windows */
        }
    }
    return ours;
}

static int app_source(struct s9x_eng *e, char *out, unsigned size)
{
    char dir[S9X_PATH];
    return s9x_join(dir, sizeof(dir), e->env->kitroot, APP_FOLDER) &&
           s9x_join(out, size, dir, APP_NAME);
}

void s9x_app_serial(struct s9x_eng *e, int on)
{
    e->serial_app = on;
}

/* A type the facts show. A screen only while this run keeps it: a serial one
   this choice sets up, a USB one whose part stays, or one the driver reports
   unless the choice or a switch clears touch screens. The check of the first start makes no
   choice: there the record and the driver say what was installed. */
static int shown(const struct s9x_eng *e, unsigned t)
{
    if (t != S9X_APP_TOUCH) return e->app_type[t];
    if (e->serial_app) return 1;
    if (e->opt->verify == 1) return e->app_type[t] || e->touch_row;
    if (e->comp[S9X_C_USB].selected && (e->touch_node || e->touch_row)) return 1;
    return e->app_type[t] && !(e->kinds.cleared & RK_BIT(RK_K_TOUCH));
}

void s9x_app_facts(struct s9x_eng *e)
{
    const struct s9x_comp *usb = &e->comp[S9X_C_USB];
    const struct s9x_obj *o;
    char src[S9X_PATH];
    unsigned i;

    for (i = 0; i < S9X_APP_TYPES; i++) {
        e->app_type[i] = 0;
        e->app_why[i] = 0;
    }
    e->serial_app = 0;
    e->touch_node = e->touch_row = e->touch_owned = 0;
    e->app_in_kit = 0;
    e->cpl_in_kit = 0;
    e->mon_in_kit = 0;
    /* The check of the first start: no choice is made again there. */
    if (e->opt->verify == 1 && s9x_serial_recorded(e) && s9x_serial_port(e)) s9x_app_serial(e, 1);
    /* s9x_app_links makes it only when the program is in place. */
    found(e, S9X_APP_SETTINGS, "the settings program installed");
    if (!e->uninstall && e->opt->verify != 1) {
        const struct s9x_kitfile *k = s9x_kit_find(&e->kit, APP_FOLDER, APP_NAME);
        e->app_in_kit = k && app_source(e, src, sizeof(src)) && s9x_file_matches(e, src, k->hex);
        if (k && !e->app_in_kit) s9x_log(e->sys, "Not installed (missing or damaged in the package): ",
                                         APP_NAME, 0);
        k = s9x_kit_find(&e->kit, S9X_FOLDER, CPL_NAME);
        e->cpl_in_kit = k && s9x_join(src, sizeof(src), e->env->kitdir, CPL_NAME) &&
                        s9x_file_matches(e, src, k->hex);
        if (k && !e->cpl_in_kit) s9x_log(e->sys, "Not installed (missing or damaged in the package): ",
                                         CPL_NAME, 0);
        k = s9x_kit_find(&e->kit, S9X_FOLDER, MON_NAME);
        e->mon_in_kit = k && s9x_join(src, sizeof(src), e->env->kitdir, MON_NAME) &&
                        s9x_file_matches(e, src, k->hex);
        if (k && !e->mon_in_kit) s9x_log(e->sys, "Not installed (missing or damaged in the package): ",
                                         MON_NAME, 0);
    }
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (!d->present) continue;
        if ((d->kind == RDCHUP_PS2_MOUSE || enumerator_is(d->path, "ACPI") ||
             enumerator_is(d->path, "BIOS")) && s9x_pad_node(d))
            found(e, S9X_APP_TOUCHPAD, "a touch pad's PnP id");
        if (usb->offered && s9x_comp_serves(usb, d)) {
            e->touch_node = 1;
            e->app_why[S9X_APP_TOUCH] = "a USB touch screen";
        }
    }
    for (o = e->rec.objs; o; o = o->next) {
        if (o->kind != S9X_OBJ_DEVICE || !s9x_ieq(o->component, "usb")) continue;
        e->touch_owned = 1;
        if (dev_present(e, o->path)) {
            e->touch_row = 1;
            if (!e->app_why[S9X_APP_TOUCH])
                e->app_why[S9X_APP_TOUCH] = "a USB touch screen Setup installed";
        }
    }
    driver_facts(e);
}

void s9x_app_describe(struct s9x_eng *e, struct s9x_buf *b)
{
    unsigned i;
    if (!e->app_install) return;
    s9x_buf_line(b, "  Install the RDC WinHID settings program (" APP_NAME ")");
    for (i = 0; i < S9X_APP_TYPES; i++) {
        if (!shown(e, i)) continue;
        s9x_buf_str(b, "  Add to the Start menu (" APP_GROUP "): ");
        s9x_buf_line(b, items[i].name);
    }
}

static int group_path(struct s9x_eng *e, char *out, unsigned size)
{
    char programs[S9X_PATH];
    if (!e->sys->programs_dir ||
        e->sys->programs_dir(e->sys->ctx, programs, sizeof(programs)) != S9X_OK)
        return 0;
    return s9x_join(out, size, programs, APP_GROUP);
}

static int link_path(const char *group, const char *name, char *out, unsigned size)
{
    unsigned long n;
    if (!s9x_join(out, size, group, name)) return 0;
    n = s9x_len(out);
    if (n + 5 > size) return 0;
    s9x_mcopy(out + n, ".LNK", 5);
    return 1;
}

static void parent_of(const char *path, char *out, unsigned size)
{
    const char *b = s9x_base(path);
    unsigned long n = (unsigned long)(b - path);
    if (n && path[n - 1] == '\\') n--;
    if (n >= size) n = 0;
    s9x_mcopy(out, path, n);
    out[n] = 0;
}

int s9x_app_item(const char *path)
{
    char group[S9X_PATH], link[S9X_PATH];
    unsigned i;

    parent_of(path, group, sizeof(group));
    if (!s9x_ieq(s9x_base(group), APP_GROUP)) return 0;
    for (i = 0; i < S9X_APP_TYPES; i++)
        if (link_path(group, items[i].name, link, sizeof(link)) && s9x_ieq(link, path)) return 1;
    return 0;
}

/* What a link is known by. Windows writes one anew when it starts a program whose size or
   date is not the link's any more, as after an update: the program's three times and its
   size in the header ([MS-SHLLINK]) may be others then. They alone are left out, so any
   change of what the link starts, or how, is somebody else's. */
static int link_hash(const struct s9x_sys *sys, const char *link, char *hex)
{
    static const char head[20] = { 0x4C, 0, 0, 0, 1, 0x14, 2, 0, 0, 0, 0, 0, (char)0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
    unsigned long n, k;
    char *p;
    int rc = s9x_read(sys, link, &p, &n);

    if (rc != S9X_OK) return rc;
    if (n >= 0x4C && s9x_meq(p, head, sizeof(head)))
        for (k = 0x1C; k < 0x38; k++) p[k] = 0;
    s9x_hash_mem(p, n, hex);
    s9x_free(sys, p);
    return S9X_OK;
}

/* One link of the component, with its row. 1 it was made, 0 there was
   nothing to make or it could not be, -1 the run cannot go on. */
static int make_link(struct s9x_eng *e, const char *component, const char *folder, const char *link,
                     const char *target, const char *args, const char *name, const char *failed)
{
    char hex[65];
    unsigned long sz;
    struct s9x_obj *o;
    int fresh;

    /* Made once: an item the user deleted since is not put back; one a
       stopped run was making (no hash yet) or taking out is. */
    o = s9x_rec_find(&e->rec, S9X_OBJ_LINK, link);
    /* An empty one was deleted, and is back after a power cut. */
    if (e->sys->file_size(e->sys->ctx, link, &sz) != S9X_OK) sz = 0;
    if (o && o->sha && !(o->gone && !sz)) return 0;
    if (!o && sz) {
        s9x_name(e, "Kept (not Setup's): ", link);
        return 0;
    }
    /* A link that cannot be made leaves the drivers in place: it is named
       and the run reports work still to do. */
    fresh = !o;
    if (!o && !(o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_LINK, link))) return -1;
    /* The record names it before it is made (record 0033 6.2). */
    if (!s9x_set(e->sys, &o->sha, 0) || !s9x_set(e->sys, &o->component, component) || !s9x_rec_ahead(e))
        return -1;
    o->gone = 0;
    if (e->sys->make_dir(e->sys->ctx, folder) != S9X_OK || !s9x_undo_file(e, link) ||
        e->sys->shortcut_create(e->sys->ctx, link, target, args, e->instdir, name) != S9X_OK ||
        link_hash(e->sys, link, hex) != S9X_OK) {
        s9x_name(e, failed, link);
        e->out.deferred_work = 1;
        if (fresh) s9x_rec_drop(e->sys, &e->rec, o);
        return 0;
    }
    if (!s9x_set(e->sys, &o->sha, hex)) return -1;
    o->run = 1;
    e->out.changed = 1;
    return 1;
}

/* One of Setup's links, gone unless somebody changed it. 0: the run cannot
   go on. */
static int remove_link(struct s9x_eng *e, struct s9x_obj *o)
{
    char live[65];
    unsigned long sz;
    int rc = link_hash(e->sys, o->path, live);

    /* No hash: a stop while Setup made it, where nothing was. An empty
       one was deleted, and is back after a power cut. */
    if (rc == S9X_OK && (!o->sha || s9x_ieq(live, o->sha) ||
                         (e->sys->file_size(e->sys->ctx, o->path, &sz) == S9X_OK && !sz))) {
        /* Said before it goes, so that a rerun that wants it again does
           not take it for one the user deleted. */
        if (!e->uninstall) o->gone = 2;
        if (!s9x_rec_ahead(e)) return 0;
        if (!s9x_undo_file(e, o->path) || !s9x_delete_or_defer(e, o->path)) return 0;
        e->out.changed = 1;
    } else if (rc == S9X_OK) {
        s9x_name(e, "Kept (changed since Setup created it): ", o->path);
    } else if (rc != S9X_ABSENT) {
        return 0;
    }
    s9x_file_done(e, o);
    return 1;
}

/* The calibration item goes with the last screen Setup keeps. A screen that
   is only unplugged keeps its part, and so its item. */
static int touch_link_retire(struct s9x_eng *e)
{
    char group[S9X_PATH], link[S9X_PATH];
    struct s9x_obj *o, *next;

    if (e->uninstall || e->opt->verify == 1 || e->opt->vxdonly == 1 || shown(e, S9X_APP_TOUCH) ||
        (e->comp[S9X_C_USB].selected && (e->touch_node || e->touch_owned)) || s9x_serial_served(e) ||
        (e->kinds.routes[RK_R_I2C_DIGITIZER] & RK_BIT(RK_K_TOUCH)))
        return 1;
    /* Every one the record names: it may be in another profile than this. */
    for (o = e->rec.objs; o; o = next) {
        next = o->next;
        if (o->kind != S9X_OBJ_LINK || !s9x_ieq(o->component, APP_COMPONENT)) continue;
        parent_of(o->path, group, sizeof(group));
        if (link_path(group, items[S9X_APP_TOUCH].name, link, sizeof(link)) && s9x_ieq(link, o->path) &&
            !remove_link(e, o))
            return 0;
    }
    return 1;
}

int s9x_app_links(struct s9x_eng *e)
{
    char app[S9X_PATH], group[S9X_PATH], link[S9X_PATH];
    unsigned long sz;
    unsigned i;
    int any = 0;

    if (!e->sys->shortcut_create || !s9x_join(app, sizeof(app), e->instdir, APP_NAME)) return 1;
    /* The program is there, or waits for its rename at the restart. */
    if (e->sys->file_size(e->sys->ctx, app, &sz) != S9X_OK &&
        !s9x_rec_find(&e->rec, S9X_OBJ_FILE, app))
        return 1;
    if (!touch_link_retire(e)) return 0;
    for (i = 0; i < S9X_APP_TYPES; i++)
        if (shown(e, i)) any = 1;
    if (!any) return 1;
    if (!group_path(e, group, sizeof(group))) {
        s9x_name(e, "Start menu items not added (no Programs folder): ", APP_GROUP);
        e->out.deferred_work = 1;
        return 1;
    }
    s9x_copy(e->app_group, sizeof(e->app_group), group);
    for (i = 0; i < S9X_APP_TYPES; i++) {
        int made;
        if (!shown(e, i)) continue;
        if (!link_path(group, items[i].name, link, sizeof(link))) return 0;
        made = make_link(e, APP_COMPONENT, group, link, app, items[i].args, items[i].name,
                         "Start menu item not added: ");
        if (made < 0) return 0;
        if (!made) continue;
        s9x_log(e->sys, "Start menu item for ", items[i].why, "");
        s9x_log(e->sys, "  from ", e->app_why[i] ? e->app_why[i] : "a serial touch screen set up", "");
        s9x_log(e->sys, "  at ", link, "");
    }
    return 1;
}

/* The applet in the Windows SYSTEM folder. A file there that Setup did
   not place is never replaced, and so never removed. */
static int cpl_install(struct s9x_eng *e)
{
    char src[S9X_PATH], dst[S9X_PATH];
    int rc;

    if (!s9x_join(src, sizeof(src), e->env->kitdir, CPL_NAME) ||
        !s9x_join(dst, sizeof(dst), e->env->sysdir, CPL_NAME))
        return 0;
    rc = s9x_place_file(e, APP_COMPONENT, src, dst, S9X_FOREIGN_KEEP);
    if (rc == S9X_PLACE_FAILED) {
        s9x_name(e, "Could not place: ", dst);
        return 0;
    }
    /* A newer version is kept before the engine asks whose it is. */
    if (rc == S9X_KEPT_FOREIGN || rc == S9X_KEPT_NEWER) {
        const struct s9x_obj *o = s9x_rec_find(&e->rec, S9X_OBJ_FILE, dst);
        if (!o) s9x_name(e, "Kept (not Setup's): ", dst);
        else if (!s9x_file_matches(e, dst, o->sha)) s9x_name(e, "Kept (changed since Setup placed it): ", dst);
        else s9x_log(e->sys, "Kept (newer): ", dst, 0);
    }
    return 1;
}

/* The two texts the settings program opens, from the root of the package. One
   that the package lacks leaves the program in place. */
static int texts_install(struct s9x_eng *e)
{
    static const struct { const char *from, *to; } texts[] = {
        { "readme.txt", "README.TXT" }, { "SETTINGS.TXT", "SETTINGS.TXT" }
    };
    char src[S9X_PATH], dst[S9X_PATH], brief[S9X_PATH];
    const char *hex;
    unsigned i, k;
    int rc;

    for (i = 0; i < sizeof(texts) / sizeof(texts[0]); i++) {
        hex = 0;
        for (k = 0; k < e->kit.count; k++)
            if (s9x_ieq(e->kit.v[k].rel, texts[i].from)) hex = e->kit.v[k].hex;
        if (!s9x_join(src, sizeof(src), e->env->kitroot, texts[i].from) ||
            !s9x_join(dst, sizeof(dst), e->instdir, texts[i].to))
            return 0;
        /* A package unpacked into the folder, by whichever of its names: its
           own texts stay its own. */
        rc = e->sys->short_path ? e->sys->short_path(e->sys->ctx, src, brief, sizeof(brief)) : S9X_ABSENT;
        if (s9x_ieq(rc == S9X_OK ? brief : src, dst)) continue;
        if (!hex || !s9x_file_matches(e, src, hex)) {
            s9x_log(e->sys, "Not installed (missing or damaged in the package): ", texts[i].from, 0);
            continue;
        }
        rc = s9x_place_file(e, APP_COMPONENT, src, dst, S9X_FOREIGN_REPLACE);
        if (rc == S9X_PLACE_FAILED) {
            s9x_name(e, "Could not place: ", dst);
            return 0;
        }
        if (rc == S9X_KEPT_FOREIGN) s9x_name(e, "Kept (changed since Setup placed it): ", dst);
    }
    return 1;
}

int s9x_app_install(struct s9x_eng *e)
{
    char src[S9X_PATH], dst[S9X_PATH];
    int rc;

    if (e->app_install) {
        if (!app_source(e, src, sizeof(src)) || !s9x_join(dst, sizeof(dst), e->instdir, APP_NAME))
            return 0;
        rc = s9x_place_file(e, APP_COMPONENT, src, dst, S9X_FOREIGN_REPLACE);
        if (rc == S9X_PLACE_FAILED) {
            s9x_name(e, "Could not place: ", dst);
            return 0;
        }
        if (rc == S9X_KEPT_FOREIGN) s9x_name(e, "Kept (changed since Setup placed it): ", dst);
        if (rc == S9X_KEPT_NEWER) s9x_log(e->sys, "Kept (newer): ", dst, 0);
        if (!texts_install(e)) return 0;
        if (e->cpl_in_kit && !cpl_install(e)) return 0;
    }
    return s9x_app_links(e);
}

int s9x_mon_install(struct s9x_eng *e)
{
    char src[S9X_PATH], app[S9X_PATH], startup[S9X_PATH], link[S9X_PATH];
    int rc;

    if (!s9x_join(app, sizeof(app), e->instdir, MON_NAME)) return 0;
    if (e->mon_install) {
        if (!s9x_join(src, sizeof(src), e->env->kitdir, MON_NAME)) return 0;
        /* A running one holds its file: the new one then waits for the
           restart, as any file in use. */
        rc = s9x_place_file(e, MON_COMPONENT, src, app, S9X_FOREIGN_REPLACE);
        if (rc == S9X_PLACE_FAILED) {
            s9x_name(e, "Could not place: ", app);
            return 0;
        }
        if (rc == S9X_KEPT_FOREIGN) s9x_name(e, "Kept (changed since Setup placed it): ", app);
        if (rc == S9X_KEPT_NEWER) s9x_log(e->sys, "Kept (newer): ", app, 0);
    }
    /* Only a program Setup placed gets the item. */
    if (!e->sys->shortcut_create || !s9x_rec_find(&e->rec, S9X_OBJ_FILE, app)) return 1;
    if (!e->sys->startup_dir || e->sys->startup_dir(e->sys->ctx, startup, sizeof(startup)) != S9X_OK) {
        s9x_name(e, "Not started with Windows (no Startup folder): ", app);
        e->out.deferred_work = 1;
        return 1;
    }
    if (!link_path(startup, MON_LINK, link, sizeof(link))) return 0;
    rc = make_link(e, MON_COMPONENT, startup, link, app, "", MON_LINK, "Startup item not added: ");
    if (rc > 0) s9x_log(e->sys, "Startup item: ", link, 0);
    return rc >= 0;
}

int s9x_app_remove(struct s9x_eng *e, const char *component)
{
    struct s9x_obj *o, *next;

    for (o = e->rec.objs; o; o = next) {
        next = o->next;
        if (o->kind != S9X_OBJ_LINK || !s9x_ieq(o->component, component)) continue;
        /* The group folder is Setup's to remove; the Startup folder is not. */
        if (s9x_ieq(component, APP_COMPONENT)) parent_of(o->path, e->app_group, sizeof(e->app_group));
        if (!remove_link(e, o)) return 0;
    }
    for (o = e->rec.objs; o; o = next) {
        next = o->next;
        if (o->kind != S9X_OBJ_FILE || !s9x_ieq(o->component, component)) continue;
        /* A running status program keeps its icon and holds its file. */
        if (s9x_ieq(component, MON_COMPONENT) && e->sys->stop_status && e->sys->stop_status(e->sys->ctx))
            s9x_logf(e->sys, "Program: stop ", MON_NAME, 0);
        /* A changed program stays and is named; one still Setup's that
           could not be handled keeps its row and fails the step. */
        if (s9x_remove_owned_file(e, o) == S9X_REM_FAILED) return 0;
        s9x_file_done(e, o);
    }
    return 1;
}

/* Last, once nothing of the run is undone: the group folder goes when
   Setup's items were its only content (remove_dir keeps a folder that
   still holds anything). */
void s9x_app_folders(struct s9x_eng *e)
{
    if (!e->app_group[0]) return;
    if (s9x_ieq(s9x_base(e->app_group), APP_GROUP))
        e->sys->remove_dir(e->sys->ctx, e->app_group);
    e->app_group[0] = 0;
}
