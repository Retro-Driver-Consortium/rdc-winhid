/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The device nodes of record 0033 section 4: every HKLM\Enum instance,
   with the class key values its Driver names, and its presence from
   HKEY_DYN_DATA\Config Manager\Enum\<n>\HardWareKey. */
#include "s9xeng.h"

#define DYN_ENUM "Config Manager\\Enum"
#define BUCKETS 1024U

void s9x_idlist_free(const struct s9x_sys *sys, struct s9x_idlist *l)
{
    unsigned i;
    for (i = 0; i < l->count; i++) s9x_free(sys, l->id[i]);
    s9x_free(sys, l->id);
    l->id = 0;
    l->count = 0;
}

int s9x_idlist_add(const struct s9x_sys *sys, struct s9x_idlist *l, const char *s,
                   unsigned long n)
{
    unsigned i;
    char **v;

    for (i = 0; i < l->count; i++)
        if (s9x_len(l->id[i]) == n && s9x_ieqn(l->id[i], s, n)) return 1;
    if (l->count >= 8192U) return 0;
    if (!(l->count & 15)) {
        v = s9x_alloc(sys, (unsigned long)(l->count + 16) * sizeof(char *));
        if (!v) return 0;
        for (i = 0; i < l->count; i++) v[i] = l->id[i];
        s9x_free(sys, l->id);
        l->id = v;
    }
    l->id[l->count] = s9x_dupn(sys, s, n);
    if (!l->id[l->count]) return 0;
    l->count++;
    return 1;
}

void s9x_dev_free(const struct s9x_sys *sys, struct s9x_dev *d)
{
    s9x_free(sys, d->path);
    s9x_free(sys, d->ids);
    s9x_free(sys, d->driver);
    s9x_free(sys, d->devloader);
    s9x_free(sys, d->infpath);
    s9x_free(sys, d->infsection);
    s9x_free(sys, d->ntmpdriver);
    d->path = d->ids = d->driver = d->devloader = d->infpath = d->infsection =
        d->ntmpdriver = 0;
}

void s9x_devs_free(const struct s9x_sys *sys, struct s9x_devs *ds)
{
    unsigned i;
    for (i = 0; i < ds->count; i++) s9x_dev_free(sys, &ds->v[i]);
    s9x_free(sys, ds->v);
    ds->v = 0;
    ds->count = 0;
}

/* NULL for an absent or empty value. */
static int opt_string(const struct s9x_sys *sys, const char *key, const char *value,
                      char **out)
{
    char buf[S9X_PATH * 2];
    int rc = s9x_reg_string(sys, key, value, buf, sizeof(buf));
    *out = 0;
    if (rc == S9X_ABSENT) return S9X_OK;
    if (rc != S9X_OK) return S9X_FAIL;
    if (!*buf) return S9X_OK;
    *out = s9x_dup(sys, buf);
    return *out ? S9X_OK : S9X_FAIL;
}

/* HardWareID and CompatibleIDs are comma lists (Windows 95 DDK, the
   Enum branch); both are matched. */
static int read_ids(const struct s9x_sys *sys, const char *key, char **out)
{
    char a[1024], b[1024];
    struct s9x_buf t;
    int ra = s9x_reg_string(sys, key, "HardwareID", a, sizeof(a));
    int rb = s9x_reg_string(sys, key, "CompatibleIDs", b, sizeof(b));

    if (ra != S9X_OK) a[0] = 0;
    if (rb != S9X_OK) b[0] = 0;
    s9x_buf_init(&t, sys);
    s9x_buf_str(&t, a);
    s9x_buf_add(&t, ",", 1);
    s9x_buf_str(&t, b);
    *out = s9x_buf_take(&t);
    return *out ? S9X_OK : S9X_FAIL;
}

int s9x_dev_reread(const struct s9x_sys *sys, const char *path, struct s9x_dev *d)
{
    char key[S9X_PATH], cls[S9X_PATH];

    d->path = d->ids = d->driver = d->devloader = d->infpath = d->infsection =
        d->ntmpdriver = 0;
    if (!s9x_join(key, sizeof(key), S9X_ENUM, path)) return S9X_FAIL;
    d->path = s9x_dup(sys, path);
    if (!d->path || read_ids(sys, key, &d->ids) != S9X_OK ||
        opt_string(sys, key, "Driver", &d->driver) != S9X_OK) {
        s9x_dev_free(sys, d);
        return S9X_FAIL;
    }
    if (d->driver) {
        if (!s9x_join(cls, sizeof(cls), S9X_CLASS, d->driver) ||
            opt_string(sys, cls, "DevLoader", &d->devloader) != S9X_OK ||
            opt_string(sys, cls, "InfPath", &d->infpath) != S9X_OK ||
            opt_string(sys, cls, "InfSection", &d->infsection) != S9X_OK ||
            opt_string(sys, cls, "NTMPDriver", &d->ntmpdriver) != S9X_OK) {
            s9x_dev_free(sys, d);
            return S9X_FAIL;
        }
    }
    return S9X_OK;
}

int s9x_dev_has_id(const struct s9x_dev *d, const char *id)
{
    const char *p = d->ids;
    unsigned long n = s9x_len(id), i;

    while (p && *p) {
        struct s9x_span s;
        for (i = 0; p[i] && p[i] != ','; i++) {}
        s = s9x_trim(p, i);
        if (s.n == n && s9x_ieqn(s.p, id, n)) return 1;
        p += i;
        if (*p == ',') p++;
    }
    /* A node with no id values still has its device id in its path. */
    {
        const char *a = d->path, *b;
        for (b = a; *b && *b != '\\'; b++) {}
        if (*b) {
            const char *c;
            for (c = b + 1; *c && *c != '\\'; c++) {}
            if ((unsigned long)(c - b - 1) == n && s9x_ieqn(b + 1, id, n)) return 1;
            if ((unsigned long)(c - a) == n && s9x_ieqn(a, id, n)) return 1;
        }
    }
    return 0;
}

int s9x_dev_matches(const struct s9x_dev *d, const struct s9x_idlist *l)
{
    unsigned i;
    for (i = 0; l && i < l->count; i++)
        if (s9x_dev_has_id(d, l->id[i])) return 1;
    return 0;
}

static int smbus_node(const struct s9x_dev *d)
{
    const char *p = d->ids;
    if (!s9x_istarts(d->path, "PCI\\")) return 0;
    while (p && *p) {
        struct s9x_span s;
        unsigned long i;
        for (i = 0; p[i] && p[i] != ','; i++) {}
        s = s9x_trim(p, i);
        if (s.n >= 11 && s9x_ieqn(s.p, "PCI\\CC_0C05", 11)) return 1;
        p += i;
        if (*p == ',') p++;
    }
    return 0;
}

static unsigned hash(const char *s)
{
    unsigned long h = 5381;
    for (; *s; s++) h = h * 33 + (unsigned char)s9x_upper(*s == '/' ? '\\' : *s);
    return (unsigned)(h % BUCKETS);
}

/* 1 the node is there now, by the list of the running system, 0 it is not,
   -1 the list cannot be read: an empty one is none, the system is in it. */
int s9x_dev_present(const struct s9x_sys *sys, const char *path)
{
    unsigned long n;
    char name[S9X_MAX_NAME], key[S9X_PATH], hw[S9X_PATH];
    for (n = 0; n < S9X_MAX_DEVS * 2UL; n++) {
        int rc = sys->reg_subkey(sys->ctx, S9X_HKDD, DYN_ENUM, n, name, sizeof(name));
        if (rc == S9X_ABSENT) return n ? 0 : -1;
        if (rc != S9X_OK || !s9x_join(key, sizeof(key), DYN_ENUM, name)) return -1;
        rc = s9x_reg_string_root(sys, S9X_HKDD, key, "HardWareKey", hw, sizeof(hw));
        if (rc == S9X_OK && s9x_ieq(hw, path)) return 1;
        if (rc != S9X_OK && rc != S9X_ABSENT) return -1;
    }
    return -1;
}

static int mark_present(const struct s9x_sys *sys, struct s9x_devs *ds)
{
    unsigned *head, *next, i;
    unsigned long n;
    char name[S9X_MAX_NAME], key[S9X_PATH], hw[S9X_PATH];
    int rc;

    head = s9x_alloc(sys, BUCKETS * sizeof(unsigned));
    next = s9x_alloc(sys, (unsigned long)(ds->count + 1) * sizeof(unsigned));
    if (!head || !next) {
        s9x_free(sys, head);
        s9x_free(sys, next);
        return S9X_FAIL;
    }
    for (i = 0; i < BUCKETS; i++) head[i] = 0xffffU;
    for (i = 0; i < ds->count; i++) {
        unsigned h = hash(ds->v[i].path);
        next[i] = head[h];
        head[h] = i;
    }
    for (n = 0; n < S9X_MAX_DEVS * 2UL; n++) {
        rc = sys->reg_subkey(sys->ctx, S9X_HKDD, DYN_ENUM, n, name, sizeof(name));
        if (rc == S9X_ABSENT) break;
        if (rc != S9X_OK || !s9x_join(key, sizeof(key), DYN_ENUM, name)) {
            rc = S9X_FAIL;
            break;
        }
        if (s9x_reg_string_root(sys, S9X_HKDD, key, "HardWareKey", hw, sizeof(hw)) != S9X_OK)
            continue;
        for (i = head[hash(hw)]; i != 0xffffU; i = next[i]) {
            if (s9x_ieq(ds->v[i].path, hw)) {
                unsigned long type, size = 4;
                unsigned char d[4];
                ds->v[i].present = 1;
                if (sys->reg_get(sys->ctx, S9X_HKDD, key, "Problem", &type, d, &size) == S9X_OK &&
                    size == 4)
                    ds->v[i].problem = (unsigned long)d[0] | ((unsigned long)d[1] << 8) |
                                       ((unsigned long)d[2] << 16) | ((unsigned long)d[3] << 24);
                break;
            }
        }
    }
    s9x_free(sys, head);
    s9x_free(sys, next);
    return n < S9X_MAX_DEVS * 2UL && rc != S9X_FAIL ? S9X_OK : S9X_FAIL;
}

static int add_dev(const struct s9x_sys *sys, struct s9x_devs *ds, unsigned *cap,
                   const char *path, const struct s9x_idlist *ps2_ids)
{
    struct s9x_dev *d;
    if (ds->count >= S9X_MAX_DEVS) return S9X_FAIL;
    if (ds->count == *cap) {
        unsigned ncap = *cap ? *cap * 2 : 64, i;
        struct s9x_dev *v = s9x_alloc(sys, (unsigned long)ncap * sizeof(*v));
        if (!v) return S9X_FAIL;
        for (i = 0; i < ds->count; i++) v[i] = ds->v[i];
        s9x_free(sys, ds->v);
        ds->v = v;
        *cap = ncap;
    }
    d = &ds->v[ds->count];
    if (s9x_dev_reread(sys, path, d) != S9X_OK) return S9X_FAIL;
    d->present = 0;
    d->problem = 0;
    d->touchpad = d->touchscreen = 0;
    if (s9x_dev_matches(d, ps2_ids)) d->kind = RDCHUP_PS2_MOUSE;
    else if (smbus_node(d)) d->kind = RDCHUP_SMBUS;
    else d->kind = RDCHUP_OTHER;
    ds->count++;
    return S9X_OK;
}

/* What a USB HID device is known by. The collections: `is` names the
   device, `beside` may stand on the same interface, as our driver serves
   them or they carry nothing for the user; any other one, a keyboard
   first, would be lost with our driver, so such a device keeps its own.
   On Windows 95 there are no collection nodes: rdc-usb-windows 0.2.2.0 and
   later writes `mark` = 1 in the device's hardware key under the same rule. */
struct hid_kind {
    const char *own_sys, *mark;
    const char *is[3], *beside[4];
};

static const struct hid_kind hid_kinds[] = {
    { S9X_TPAD_SYS, "RdcUsbHidTouchPad", { "HID_DEVICE_UP:000D_U:0005" },
      { "HID_DEVICE_UP:000D_U:000E", "HID_DEVICE_UP:0001_U:0002" } },
    { S9X_TOUCH_SYS, "RdcUsbHidTouchScreen", { "HID_DEVICE_UP:000D_U:0004", "HID_DEVICE_UP:000D_U:0002" },
      { "HID_DEVICE_UP:000D_U:000E", "HID_DEVICE_UP:0001_U:0002", "HID_DEVICE_UP:0001_U:0001" } }
};

int s9x_hid_parent(const char *hid, const char *usb)
{
    unsigned long h = s9x_len(hid), n = s9x_len(usb), i;
    if (h < n + 5 || hid[h - n - 5] != '\\') return 0;
    for (hid += h - n, i = 0; i < n; i++)
        if (s9x_upper(hid[i]) != (usb[i] == '\\' ? '&' : s9x_upper(usb[i]))) return 0;
    return 1;
}

#ifndef S9X_FAMILY_95
static int one_of(const struct s9x_dev *d, const char *const *ids, unsigned count)
{
    unsigned i;
    for (i = 0; i < count && ids[i]; i++)
        if (s9x_dev_has_id(d, ids[i])) return 1;
    return 0;
}

static int served(const struct hid_kind *k, const struct s9x_dev *d)
{
    const char *p = d->ids;
    if (one_of(d, k->is, 3) || one_of(d, k->beside, 4)) return 1;
    while (p && *p) {
        while (*p == ' ' || *p == ',') p++;
        /* A page from 0100 up is a maker's, whether from FF00 or not; F1D0 is
           a security key's. */
        if (s9x_istarts(p, "HID_DEVICE_UP:") && !s9x_istarts(p, "HID_DEVICE_UP:00") &&
            !s9x_istarts(p, "HID_DEVICE_UP:F1D0"))
            return 1;
        while (*p && *p != ',') p++;
    }
    return 0;
}

/* The device shows the kind's collection and none our driver would drop. */
static int is_kind(const struct s9x_devs *ds, const struct s9x_dev *usb, const struct hid_kind *k)
{
    unsigned i;
    int found = 0;
    for (i = 0; i < ds->count; i++) {
        const struct s9x_dev *d = &ds->v[i];
        if (!d->present || !s9x_istarts(d->path, "HID\\") || !s9x_hid_parent(d->path, usb->path)) continue;
        if (!served(k, d)) return 0;
        found |= one_of(d, k->is, 3);
    }
    return found;
}

/* Windows 98 and Me name a HID collection's node after its number and keep
   the binding of that name. Our drivers show other collections than Windows'
   own does: the touch pad's a mouse first, where most pads have their touch
   pad collection, the touch screen's a mouse, a keyboard and a mouse. With
   the old binding of the name such a collection says nothing. So a name that
   was of another kind gets the binding of the device's own mouse or keyboard,
   if it has one, and its own is kept below it until the device is handed
   back. Where it has none Windows looks for a driver, and goes by the first
   id that fits: it adds the new ids of a node behind the old ones, among them
   HID_DEVICE, whose driver does nothing (read on 98 first edition). So the old
   ids go too there, and Windows writes the new ones. */
#define PART_BEFORE "RdcBefore"
#define PART_WHOLE "Whole"
#define PART_CLEARED "Cleared"   /* a mouse was taken off: not again */
#define PART_IDS "HardwareID"
static const char *const part_values[] = { "ClassGUID", "Class", "Driver", "Mfg", "DeviceDesc", "ConfigFlags" };

/* The binding of a node, as it is in the registry. */
struct part_binding {
    struct {
        int there;
        unsigned long type, size;
        unsigned char v[S9X_PATH];
    } v[sizeof(part_values) / sizeof(part_values[0])];
};

static int part_read(const struct s9x_sys *sys, const char *from, struct part_binding *b)
{
    unsigned i;
    for (i = 0; i < sizeof(part_values) / sizeof(part_values[0]); i++) {
        int rc;
        b->v[i].size = sizeof(b->v[i].v);
        rc = sys->reg_get(sys->ctx, S9X_HKLM, from, part_values[i], &b->v[i].type, b->v[i].v, &b->v[i].size);
        if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
        b->v[i].there = rc == S9X_OK;
    }
    return 1;
}

static int part_drop(const struct s9x_sys *sys, const char *key, const char *value)
{
    int rc = sys->reg_delete_value(sys->ctx, key, value);
    return rc == S9X_OK || rc == S9X_ABSENT;
}

/* None without b. */
static int part_write(const struct s9x_sys *sys, const char *to, const struct part_binding *b)
{
    unsigned i;
    for (i = 0; i < sizeof(part_values) / sizeof(part_values[0]); i++)
        if (!(b && b->v[i].there
                  ? sys->reg_set(sys->ctx, to, part_values[i], b->v[i].type, b->v[i].v, b->v[i].size) == S9X_OK
                  : part_drop(sys, to, part_values[i])))
            return 0;
    return 1;
}

/* A node's binding and ids, to and from the key below it. */
static int part_copy(const struct s9x_sys *sys, const char *to, const char *from)
{
    struct part_binding b;
    unsigned char ids[1024];
    unsigned long type, size = sizeof(ids);
    int rc = sys->reg_get(sys->ctx, S9X_HKLM, from, PART_IDS, &type, ids, &size);
    if (rc == S9X_OK) rc = sys->reg_set(sys->ctx, to, PART_IDS, type, ids, size);
    else if (rc == S9X_ABSENT && part_drop(sys, to, PART_IDS)) rc = S9X_OK;
    return rc == S9X_OK && part_read(sys, from, &b) && part_write(sys, to, &b);
}

/* 0 nothing kept, 1 the old binding is kept, 2 and the name has its new one,
   -1 it cannot be read or is not Setup's. */
static int part_kept(const struct s9x_sys *sys, const char *before)
{
    unsigned char v[4];
    unsigned long type, size = sizeof(v);
    int rc = sys->reg_get(sys->ctx, S9X_HKLM, before, PART_WHOLE, &type, v, &size);
    if (rc != S9X_OK) return rc == S9X_ABSENT ? 0 : -1;
    if (type != S9X_REG_BINARY || size != sizeof(v) || !v[0] || v[0] > 2 || v[1] || v[2] || v[3]) return -1;
    return v[0];
}

/* What the numbers of our drivers' collections are. */
#define PART_MOUSE "HID_DEVICE_SYSTEM_MOUSE"
#define PART_KEYS  "HID_DEVICE_SYSTEM_KEYBOARD"
/* RDCTOUCH.SYS on Me shows its relative collection with no usage, so that no
   mouse driver takes it (docs/issues/0014): Setup must not give it one. */
#define PART_NONE  "HID_DEVICE_UP:0001_U:0000"
static const struct {
    const char *own_sys, *is[4];
} own_parts[] = {
    { S9X_TPAD_SYS, { PART_MOUSE } },
    { S9X_TOUCH_SYS, { PART_MOUSE, PART_KEYS, PART_MOUSE } }
};

/* The class of a collection's driver is the one its kind needs. */
static int part_fits(const struct s9x_dev *part, const char *is)
{
    return part->driver && s9x_istarts(part->driver, s9x_ieq(is, PART_KEYS) ? "Keyboard\\" : "Mouse\\");
}

static int part_change(struct s9x_eng *e, const struct s9x_dev *part, const char *is, const struct part_binding *like,
                       int keep)
{
    static const unsigned char one[4] = { 1, 0, 0, 0 }, two[4] = { 2, 0, 0, 0 };
    const struct s9x_sys *sys = e->sys;
    char key[S9X_PATH], before[S9X_PATH];
    int kept;
    if (!s9x_join(key, sizeof(key), S9X_ENUM, part->path) || !s9x_join(before, sizeof(before), key, PART_BEFORE))
        return 0;
    /* What cannot be read is neither written over nor deleted. */
    if ((kept = part_kept(sys, before)) < 0) return 0;
    if (!is) {
        int rc;
        if (kept && (!s9x_undo_tree(e, key) || (!keep && !part_copy(sys, key, before)))) return 0;
        /* One that a stop left without its mark holds nothing of use. */
        rc = sys->reg_delete_tree(sys->ctx, before);
        return rc == S9X_OK || rc == S9X_ABSENT;
    }
    /* The number shows it by now: a driver of the kind it had before is still
       wrong (a Have Disk install, whose restart comes first). */
    if (s9x_dev_has_id(part, is) && (part_fits(part, is) || (!part->driver && kept != 1))) return 1;
    /* A run before the restart wrote it, and the ids are still the old ones. */
    if (kept == 2 && (!part->driver || part_fits(part, is))) return 1;
    e->out.restart = 1;
    if (!s9x_undo_tree(e, key)) return 0;
    if (!kept &&
        (sys->reg_create_key(sys->ctx, before) != S9X_OK || !part_copy(sys, before, key) ||
         sys->reg_set(sys->ctx, before, PART_WHOLE, S9X_REG_BINARY, one, sizeof(one)) != S9X_OK))
        return 0;
    return part_write(sys, key, like) && (like || part_drop(sys, key, PART_IDS)) &&
           sys->reg_set(sys->ctx, before, PART_WHOLE, S9X_REG_BINARY, two, sizeof(two)) == S9X_OK;
}

/* A name an earlier install left a mouse, though its new ids say it is none:
   binding and ids go, what was there first stays kept, and Windows finds a
   driver by the ids it writes then. */
static int part_clear(struct s9x_eng *e, const struct s9x_dev *part)
{
    static const unsigned char one[4] = { 1, 0, 0, 0 }, two[4] = { 2, 0, 0, 0 };
    const struct s9x_sys *sys = e->sys;
    char key[S9X_PATH], before[S9X_PATH];
    int kept;
    if (!s9x_join(key, sizeof(key), S9X_ENUM, part->path) || !s9x_join(before, sizeof(before), key, PART_BEFORE) ||
        (kept = part_kept(sys, before)) < 0)
        return 0;
    e->out.restart = 1;
    if (!s9x_undo_tree(e, key)) return 0;
    if (!kept &&
        (sys->reg_create_key(sys->ctx, before) != S9X_OK || !part_copy(sys, before, key) ||
         sys->reg_set(sys->ctx, before, PART_WHOLE, S9X_REG_BINARY, one, sizeof(one)) != S9X_OK))
        return 0;
    return part_write(sys, key, 0) && part_drop(sys, key, PART_IDS) &&
           sys->reg_set(sys->ctx, before, PART_WHOLE, S9X_REG_BINARY, two, sizeof(two)) == S9X_OK &&
           sys->reg_set(sys->ctx, before, PART_CLEARED, S9X_REG_BINARY, one, sizeof(one)) == S9X_OK;
}

static int me_screen(const struct s9x_eng *e, const char *own_sys)
{
    return e->edition == 2 && own_sys && s9x_ieq(own_sys, S9X_TOUCH_SYS);
}

/* Only a mark that is surely not there lets a mouse be taken off. */
static int part_cleared(const struct s9x_sys *sys, const struct s9x_dev *part)
{
    char key[S9X_PATH], before[S9X_PATH];
    unsigned char v[4];
    unsigned long type, size = sizeof(v);
    if (!s9x_join(key, sizeof(key), S9X_ENUM, part->path) || !s9x_join(before, sizeof(before), key, PART_BEFORE))
        return 1;
    return sys->reg_get(sys->ctx, S9X_HKLM, before, PART_CLEARED, &type, v, &size) != S9X_ABSENT;
}

/* An installation over an earlier one: Me keeps the ids and the mouse binding
   the node had, so both go once and Windows installs what the driver shows now
   (a mouse again where the device moves relatively). */
int s9x_hid_unmouse(struct s9x_eng *e, const char *usb, const char *own_sys)
{
    unsigned i;
    if (!me_screen(e, own_sys)) return 1;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (s9x_istarts(d->path, "HID\\") && s9x_hid_parent(d->path, usb) && s9x_istarts(s9x_base(d->path), "0002") &&
            s9x_dev_has_id(d, PART_MOUSE) && part_fits(d, PART_MOUSE) && !part_cleared(e->sys, d) && !part_clear(e, d))
            return 0;
    }
    return 1;
}

/* For own_sys; NULL puts the device's own bindings back, S9X_PARTS_KEEP
   leaves them as they are now, for a device that another driver has since.
   0 when a write failed; the caller's undo puts the keys back. */
int s9x_hid_parts(struct s9x_eng *e, const char *usb, const char *own_sys)
{
    char number[5] = "0000";
    int keep = own_sys && s9x_ieq(own_sys, S9X_PARTS_KEEP);
    /* The device's own mouse and keyboard, read before any name changes. */
    static const char *const kinds[2] = { PART_MOUSE, PART_KEYS };
    struct part_binding own[2];
    int has[2] = { 0, 0 }, used = 0;
    unsigned i, k, n;
    if (keep) own_sys = 0;
    /* The later driver has the names that are there; one that is not gets back
       what it had. An unplugged device shows none, and all stay. */
    for (i = 0; keep && i < e->devs.count; i++)
        if (e->devs.v[i].present && s9x_istarts(e->devs.v[i].path, "HID\\") && s9x_hid_parent(e->devs.v[i].path, usb))
            used = 1;
    for (k = 0; own_sys && k < sizeof(own_parts) / sizeof(own_parts[0]) && !s9x_ieq(own_parts[k].own_sys, own_sys); k++) {}
    if (own_sys && k == sizeof(own_parts) / sizeof(own_parts[0])) return 1;
    for (i = 0; own_sys && i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        char key[S9X_PATH];
        if (!s9x_istarts(d->path, "HID\\") || !s9x_hid_parent(d->path, usb)) continue;
        for (n = 0; n < 2; n++) {
            if (has[n] || !d->present || !part_fits(d, kinds[n]) || !s9x_dev_has_id(d, kinds[n])) continue;
            if (!s9x_join(key, sizeof(key), S9X_ENUM, d->path) || !part_read(e->sys, key, &own[n])) return 0;
            has[n] = 1;
        }
    }
    for (n = 0; n < sizeof(own_parts[0].is) / sizeof(own_parts[0].is[0]); n++) {
        const char *is = own_sys ? own_parts[k].is[n] : 0;
        unsigned at = is && s9x_ieq(is, PART_KEYS);
        if (own_sys && !is) break;
        number[3] = (char)('0' + n);
        /* Me names a lone collection without its number (&COL01), so two
           names can have the same place, and at the restart it may take
           either. */
        for (i = 0; i < e->devs.count; i++) {
            struct s9x_dev *d = &e->devs.v[i];
            if (!s9x_istarts(d->path, "HID\\") || !s9x_hid_parent(d->path, usb) ||
                !s9x_istarts(s9x_base(d->path), number))
                continue;
            /* On Me the touch screen's third collection with no usage gets no
               mouse, and loses one. A lost one comes with the next start. */
            if (is && n == 2 && me_screen(e, own_sys) && s9x_dev_has_id(d, PART_NONE)) {
                if (part_fits(d, PART_MOUSE) && !part_clear(e, d)) return 0;
                continue;
            }
            /* Me keeps a node's first ids, so a mouse binding written for the
               touch screen's third collection would stay whatever the driver
               shows there: it gets none, and Windows finds one. */
            if (!part_change(e, d, is, has[at] && !(is && n == 2 && me_screen(e, own_sys)) ? &own[at] : 0,
                             keep && (d->present || !used)))
                return 0;
            if (!own_sys) {
                /* An install that follows in this run sees what was put back. */
                struct s9x_dev live;
                char *was = d->driver, *ids = d->ids;
                if (s9x_dev_reread(e->sys, d->path, &live) != S9X_OK) return 0;
                d->driver = live.driver;
                live.driver = was;
                d->ids = live.ids;
                live.ids = ids;
                s9x_dev_free(e->sys, &live);
            }
        }
    }
    return 1;
}
#else
int s9x_hid_unmouse(struct s9x_eng *e, const char *usb, const char *own_sys)
{
    (void)e;
    (void)usb;
    (void)own_sys;
    return 1;
}

int s9x_hid_parts(struct s9x_eng *e, const char *usb, const char *own_sys)
{
    (void)e;
    (void)usb;
    (void)own_sys;
    return 1;               /* no node for a collection there */
}

/* rdc-usb-windows 0.2.2.0 and later mark a device that reports as a touch
   pad or a touch screen and no keyboard, in its hardware key. */
static int is_marked(const struct s9x_sys *sys, const char *path, const char *mark)
{
    static const char *const below[] = { "", "Device Parameters" };
    char key[S9X_PATH];
    unsigned i;
    for (i = 0; i < sizeof(below) / sizeof(below[0]); i++) {
        unsigned long type, size = 4;
        unsigned char v[4];
        if (!s9x_join(key, sizeof(key), S9X_ENUM, path) ||
            (below[i][0] && !s9x_join(key, sizeof(key), key, below[i])))
            return 0;
        if (sys->reg_get(sys->ctx, S9X_HKLM, key, mark, &type, v, &size) == S9X_OK &&
            (type == S9X_REG_DWORD || type == S9X_REG_BINARY) && size == 4 && v[0] == 1 && !v[1] && !v[2] && !v[3])
            return 1;
    }
    return 0;
}
#endif

/* Touch pads and touch screens are known by what they report. One that runs
   our driver shows a mouse instead. */
static void mark_kinds(const struct s9x_sys *sys, struct s9x_devs *ds)
{
    unsigned i, k;
    (void)sys;
    for (i = 0; i < ds->count; i++) {
        struct s9x_dev *d = &ds->v[i];
        if (!s9x_istarts(d->path, "USB\\")) continue;
        for (k = 0; k < sizeof(hid_kinds) / sizeof(hid_kinds[0]); k++) {
            int is = d->ntmpdriver && s9x_ieq(s9x_base(d->ntmpdriver), hid_kinds[k].own_sys);
            if (!is && d->present)
#ifdef S9X_FAMILY_95
                is = is_marked(sys, d->path, hid_kinds[k].mark);
#else
                is = is_kind(ds, d, &hid_kinds[k]);
#endif
            if (is) *(k ? &d->touchscreen : &d->touchpad) = 1;
        }
    }
}

/* Enum\<enumerator>\<device>\<instance>, the three levels of the
   Windows 95 Enum branch. */
int s9x_devs_read(const struct s9x_sys *sys, const struct s9x_idlist *ps2_ids,
                  struct s9x_devs *ds)
{
    char a[S9X_MAX_NAME], b[S9X_MAX_NAME], c[S9X_MAX_NAME];
    char ka[S9X_PATH], kb[S9X_PATH], path[S9X_PATH];
    unsigned long i, j, k;
    unsigned cap = 0;
    int rc;

    ds->v = 0;
    ds->count = 0;
    for (i = 0;; i++) {
        rc = sys->reg_subkey(sys->ctx, S9X_HKLM, S9X_ENUM, i, a, sizeof(a));
        if (rc == S9X_ABSENT) break;
        if (rc != S9X_OK || !s9x_join(ka, sizeof(ka), S9X_ENUM, a)) goto fail;
        for (j = 0;; j++) {
            rc = sys->reg_subkey(sys->ctx, S9X_HKLM, ka, j, b, sizeof(b));
            if (rc == S9X_ABSENT) break;
            if (rc != S9X_OK || !s9x_join(kb, sizeof(kb), ka, b)) goto fail;
            for (k = 0;; k++) {
                rc = sys->reg_subkey(sys->ctx, S9X_HKLM, kb, k, c, sizeof(c));
                if (rc == S9X_ABSENT) break;
                if (rc != S9X_OK || !s9x_join(path, sizeof(path), a, b) ||
                    !s9x_join(path, sizeof(path), path, c) ||
                    add_dev(sys, ds, &cap, path, ps2_ids) != S9X_OK)
                    goto fail;
            }
        }
    }
    if (mark_present(sys, ds) != S9X_OK) goto fail;
    mark_kinds(sys, ds);
    return S9X_OK;
fail:
    s9x_devs_free(sys, ds);
    return S9X_FAIL;
}
/* The Enum walk of s9x_devs_read reading only Driver, so a sharing check
   sees the registry as it is now and not the planning snapshot. */
int s9x_class_in_use(const struct s9x_sys *sys, const char *cls, const char *except, int *in_use)
{
    char a[S9X_MAX_NAME], b[S9X_MAX_NAME], c[S9X_MAX_NAME];
    char ka[S9X_PATH], kb[S9X_PATH], kc[S9X_PATH], drv[S9X_PATH];
    unsigned long i, j, k;
    int rc;

    *in_use = 0;
    for (i = 0;; i++) {
        rc = sys->reg_subkey(sys->ctx, S9X_HKLM, S9X_ENUM, i, a, sizeof(a));
        if (rc == S9X_ABSENT) break;
        if (rc != S9X_OK || !s9x_join(ka, sizeof(ka), S9X_ENUM, a)) return S9X_FAIL;
        for (j = 0;; j++) {
            rc = sys->reg_subkey(sys->ctx, S9X_HKLM, ka, j, b, sizeof(b));
            if (rc == S9X_ABSENT) break;
            if (rc != S9X_OK || !s9x_join(kb, sizeof(kb), ka, b)) return S9X_FAIL;
            for (k = 0;; k++) {
                rc = sys->reg_subkey(sys->ctx, S9X_HKLM, kb, k, c, sizeof(c));
                if (rc == S9X_ABSENT) break;
                if (rc != S9X_OK || !s9x_join(kc, sizeof(kc), kb, c)) return S9X_FAIL;
                /* except is an Enum path without the Enum\ prefix. */
                if (except && s9x_ieq(kc + sizeof(S9X_ENUM), except)) continue;
                rc = s9x_reg_string(sys, kc, "Driver", drv, sizeof(drv));
                if (rc == S9X_ABSENT) continue;
                if (rc != S9X_OK) return S9X_FAIL;
                if (s9x_ieq(drv, cls)) {
                    *in_use = 1;
                    return S9X_OK;
                }
            }
        }
    }
    return S9X_OK;
}

/* The generic HID binding Windows makes (INPUT.INF and HIDDEV.INF with
   HIDUSB.SYS, or on Windows 95 the RDCUHDU.SYS of rdc-usb-windows) is the
   usual prior binding of a USB HID function and stays eligible; any other
   loader is another vendor's driver, which record 0011 sections 8 and 10
   leave in place without a separate takeover consent this Setup does not
   ask for. */
enum s9x_owner s9x_usb_owner(const struct s9x_dev *d, const char *own_sys)
{
    const char *inf = d->infpath ? s9x_base(d->infpath) : 0;
    const char *mp = d->ntmpdriver ? s9x_base(d->ntmpdriver) : 0;
    if (!d->driver || (!d->devloader && !d->ntmpdriver)) return S9X_OWNER_NONE;
    if (mp && own_sys && s9x_ieq(mp, own_sys)) return S9X_OWNER_OURS;
    if ((inf && (s9x_ieq(inf, "INPUT.INF") || s9x_ieq(inf, "HIDDEV.INF"))) ||
        (mp && (s9x_ieq(mp, "HIDUSB.SYS") || s9x_ieq(mp, "RDCUHDU.SYS"))))
        return S9X_OWNER_GENERIC;
    return S9X_OWNER_OTHER;
}
