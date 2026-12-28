/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Windows 95: the joystick settings through which programs reach the pads
   (record 0037 section 5, record 0033 section 5). RDCUPAD.VXD serves the
   joysticks whose settings name it. They belong to one joystick device:
   the one Windows has already, whose free joysticks are used, or a root
   device Setup adds, which has no game port. Windows keeps a device's
   settings under a key named after its class key's number, so all of it is
   written before the restart.

   Each thing written is a row of the record, named before it is written
   (S9X_OBJ_JOYSTICK): the root device (Root\Media\NNNN, with its class key
   in AppliedClass), the controller's description (...\OEM\RDCUPAD) and each
   joystick (...\CurrentJoystickSettings\JoystickN, with what was there in
   Original). A joystick the user set up is neither taken nor changed. */
#include "s9xeng.h"

#ifdef S9X_FAMILY_95

#define ENUM_ROOT  "Root\\Media"
#define CLASS_NAME "Media"
#define SETTINGS   "System\\CurrentControlSet\\control\\MediaResources\\joystick\\msjstick.drv<"
#define CURRENT    ">\\CurrentJoystickSettings"
#define OEM_KEY    "System\\CurrentControlSet\\control\\MediaProperties\\PrivateProperties\\Joystick\\OEM\\RDCUPAD"
#define OEM_NAME   "RDCUPAD"
#define OUR_VXD    "rdcupad.vxd"
#define OUR_ID     "*RDCUPAD"
#define OUR_DESC   "Game Pad (RDC)"
#define WIN_VXD    "vjoyd.vxd"
#define WIN_DRV    "msjstick.drv"
#define INF_FILES  "RDC.Joystick"      /* the section of RDCUPADW.INF */

/* JOYREGHWCONFIG: settings and button count, usage, calibration (92 bytes),
   type and a reserved field. */
#define CONFIG_SIZE 112
#define CONFIG_TYPE 104
#define HW_NONE     0UL            /* JOY_HW_NONE, JOY_HW_CUSTOM */
#define HW_CUSTOM   1UL

/* JOY_HWS_HASZ, HASPOV, ISGAMEPAD, HASR, HASU and HASV; the buttons. */
static const unsigned char oem_data[8] = { 0x23, 0x00, 0x88, 0x01, 32, 0, 0, 0 };

/* J_TORN: Setup's by its name, which is written first and taken back last,
   with the rest not written whole. */
enum owner { J_FREE, J_OURS, J_TORN, J_USER };

static int add(char *out, unsigned size, const char *s)
{
    unsigned long n = s9x_len(out);
    return n < size && s9x_copy(out + n, (unsigned)(size - n), s);
}

static void four(unsigned n, char *out)
{
    out[0] = (char)('0' + n / 1000 % 10);
    out[1] = (char)('0' + n / 100 % 10);
    out[2] = (char)('0' + n / 10 % 10);
    out[3] = (char)('0' + n % 10);
    out[4] = 0;
}

/* The settings key of the device whose class key is cls ("Media\0003"). */
static int settings_key(const char *cls, char *out, unsigned size)
{
    return s9x_copy(out, size, SETTINGS) && add(out, size, s9x_base(cls)) && add(out, size, CURRENT);
}

static int class_key(const char *cls, char *out, unsigned size)
{
    return s9x_join(out, size, S9X_CLASS, cls);
}

/* Value "Joystick<n><tail>". */
static void joy_value(unsigned n, const char *tail, char *out, unsigned size)
{
    char digits[5];
    four(n, digits);
    s9x_copy(out, size, "Joystick");
    add(out, size, digits + (n > 9 ? 2 : 3));
    add(out, size, tail);
}

/* 1 value there with text, 0 absent or empty, -1 something else, a value
   of another type too. */
static int text_of(struct s9x_eng *e, const char *key, unsigned n, const char *tail, char *out)
{
    char name[40];
    unsigned long type, size = S9X_PATH - 1;
    int rc;
    joy_value(n, tail, name, sizeof(name));
    out[0] = 0;
    rc = e->sys->reg_get(e->sys->ctx, S9X_HKLM, key, name, &type, (unsigned char *)out, &size);
    if (rc == S9X_ABSENT) return 0;
    if (rc != S9X_OK || type != S9X_REG_SZ || size > S9X_PATH - 1) return -1;
    out[size] = 0;
    return out[0] != 0;
}

/* Whose joystick n of the settings key is. What cannot be read is the
   user's. */
static enum owner joy_owner(struct s9x_eng *e, const char *key, unsigned n)
{
    char oem[S9X_PATH], vxd[S9X_PATH], name[40];
    unsigned char config[256];
    unsigned long type, size = sizeof(config), kind = HW_NONE;
    unsigned i;
    int a = text_of(e, key, n, "OEMName", oem), b = text_of(e, key, n, "OEMCallout", vxd), rc;

    joy_value(n, "Configuration", name, sizeof(name));
    rc = e->sys->reg_get(e->sys->ctx, S9X_HKLM, key, name, &type, config, &size);
    if (rc != S9X_OK && rc != S9X_ABSENT) return J_USER;
    if (rc == S9X_OK) {
        if (type != S9X_REG_BINARY || size != CONFIG_SIZE) return J_USER;
        for (i = 0; i < 4; i++) kind |= (unsigned long)config[CONFIG_TYPE + i] << (8 * i);
    }
    if (a > 0 && s9x_ieq(oem, OEM_NAME)) {
        if (b > 0 && s9x_ieq(vxd, OUR_VXD)) return kind == HW_CUSTOM ? J_OURS : J_TORN;
        return b == 0 && (kind == HW_NONE || kind == HW_CUSTOM) ? J_TORN : J_USER;
    }
    /* The Control Panel's "None" is a configuration of type 0. */
    return a || b || kind != HW_NONE ? J_USER : J_FREE;
}

static int is_vjoyd(struct s9x_eng *e, const char *cls)
{
    char key[S9X_PATH], v[S9X_PATH];
    return cls && class_key(cls, key, sizeof(key)) &&
           s9x_reg_string(e->sys, key, "Driver", v, sizeof(v)) == S9X_OK && s9x_ieq(s9x_base(v), WIN_VXD);
}

/* Windows' own joystick driver serves it, so its settings key is known. */
static int has_msjstick(struct s9x_eng *e, const char *cls)
{
    char key[S9X_PATH];
    return class_key(cls, key, sizeof(key)) && add(key, sizeof(key), "\\Drivers\\joystick\\" WIN_DRV) &&
           s9x_key_exists(e->sys, key);
}

static int windows_files(struct s9x_eng *e)
{
    char path[S9X_PATH];
    unsigned long size;
    return s9x_join(path, sizeof(path), e->env->sysdir, WIN_VXD) &&
           e->sys->file_size(e->sys->ctx, path, &size) == S9X_OK && size &&
           s9x_join(path, sizeof(path), e->env->sysdir, WIN_DRV) &&
           e->sys->file_size(e->sys->ctx, path, &size) == S9X_OK && size;
}

/* The joystick device to use and which of its first four joysticks are
   free or Setup's already, read live. */
void s9x_joy_facts(struct s9x_eng *e)
{
    struct s9x_joy *j = &e->joy;
    const struct s9x_dev *theirs = 0, *ours = 0;
    char key[S9X_PATH];
    unsigned i;

    j->device = S9X_JOY_NONE;
    j->cls[0] = j->node[0] = 0;
    j->free = j->mine = j->torn = 0;
    j->files = windows_files(e);
    j->served = 0;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (!is_vjoyd(e, d->driver)) continue;
        if (s9x_dev_has_id(d, OUR_ID)) ours = d;
        else if (d->present && !theirs && has_msjstick(e, d->driver)) theirs = d;
    }
    if (ours) theirs = ours;
    if (!theirs) return;
    if (!s9x_copy(j->cls, sizeof(j->cls), theirs->driver) || !s9x_copy(j->node, sizeof(j->node), theirs->path) ||
        !settings_key(j->cls, key, sizeof(key))) {
        j->cls[0] = j->node[0] = 0;
        return;
    }
    j->served = has_msjstick(e, j->cls);
    j->device = ours ? S9X_JOY_OURS : S9X_JOY_THEIRS;
    for (i = 1; i <= S9X_JOYSTICKS; i++) {
        enum owner o = joy_owner(e, key, i);
        if (o == J_FREE) j->free |= 1U << i;
        if (o == J_OURS || o == J_TORN) j->mine |= 1U << i;
        if (o == J_TORN) j->torn |= 1U << i;
    }
}

static int none_free(const struct s9x_joy *j)
{
    return j->device != S9X_JOY_NONE && !(j->free | j->mine);
}

void s9x_joy_describe(struct s9x_eng *e, struct s9x_buf *b)
{
    const struct s9x_joy *j = &e->joy;
    if (!j->files)
        s9x_buf_line(b, e->opt->yes == 1 ? "  " S9X_TEXT_JOY_FILES
                                         : "  Install Windows' own joystick driver; Windows may ask for its CD");
    if (none_free(j)) s9x_buf_line(b, "  " S9X_TEXT_JOY_FULL);
    else if (j->device == S9X_JOY_NONE) s9x_buf_line(b, "  Add a joystick device for the game pads");
    else if (j->device == S9X_JOY_THEIRS && !j->mine)
        s9x_buf_line(b, "  Use the free joysticks of the joystick device for the game pads");
}

/* The parts of the facts a plan rests on (s9x_fingerprint). */
void s9x_joy_print(const struct s9x_eng *e, struct s9x_buf *b)
{
    const struct s9x_joy *j = &e->joy;
    s9x_buf_dec(b, (unsigned long)j->device);
    s9x_buf_str(b, j->node);
    s9x_buf_str(b, j->cls);
    s9x_buf_hex(b, j->free, 4);
    s9x_buf_hex(b, j->mine, 4);
    s9x_buf_hex(b, j->torn, 4);
    s9x_buf_dec(b, (unsigned long)j->files);
}

/* ---- rows ---- */

static struct s9x_obj *row(struct s9x_eng *e, const char *path)
{
    struct s9x_obj *o = s9x_rec_find(&e->rec, S9X_OBJ_JOYSTICK, path);
    if (!o) {
        o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_JOYSTICK, path);
        if (!o || !s9x_set(e->sys, &o->component, "pads")) return 0;
        o->original_absent = 1;
    }
    o->run = 1;
    o->gone = 0;
    return o;
}

static int is_node(const struct s9x_obj *o)
{
    return s9x_istarts(o->path, ENUM_ROOT "\\");
}

/* The row of a joystick: its settings key and number, or 0. */
static unsigned joy_row(const struct s9x_obj *o, char *key, unsigned size)
{
    unsigned long n = s9x_len(o->path);
    if (is_node(o) || n < 11 || o->path[n - 10] != '\\' || !s9x_ieqn(o->path + n - 9, "Joystick", 8) ||
        n - 10 >= size)
        return 0;
    s9x_mcopy(key, o->path, n - 10);
    key[n - 10] = 0;
    return o->path[n - 1] >= '1' && o->path[n - 1] <= '9' ? (unsigned)(o->path[n - 1] - '0') : 0;
}

static int joy_path(const char *key, unsigned n, char *out, unsigned size)
{
    char name[40];
    joy_value(n, "", name, sizeof(name));
    return s9x_join(out, size, key, name);
}

/* What a free joystick has: for the name and the callout '-' absent or 'e'
   an empty text, then the configuration in hexadecimal or '-'. */
static int save_original(struct s9x_eng *e, struct s9x_obj *o, const char *key, unsigned n)
{
    static const char *const text[2] = { "OEMName", "OEMCallout" };
    struct s9x_buf b;
    unsigned char config[CONFIG_SIZE];
    char name[40], v[S9X_PATH];
    unsigned long type, size = sizeof(config), i;
    int rc, ok = 1;

    s9x_buf_init(&b, e->sys);
    for (i = 0; i < 2; i++) {
        joy_value(n, text[i], name, sizeof(name));
        rc = s9x_reg_string(e->sys, key, name, v, sizeof(v));
        if (rc != S9X_OK && rc != S9X_ABSENT) ok = 0;
        s9x_buf_str(&b, rc == S9X_OK ? "e" : "-");
    }
    joy_value(n, "Configuration", name, sizeof(name));
    rc = e->sys->reg_get(e->sys->ctx, S9X_HKLM, key, name, &type, config, &size);
    if (rc == S9X_ABSENT) s9x_buf_str(&b, "-");
    else if (rc != S9X_OK || type != S9X_REG_BINARY) ok = 0;
    else for (i = 0; i < size; i++) s9x_buf_hex(&b, config[i], 2);
    if (ok) {
        o->original_absent = !b.failed && s9x_ieq(b.data, "---");
        ok = !b.failed && s9x_set(e->sys, &o->original, o->original_absent ? 0 : b.data);
    }
    s9x_buf_free(&b);
    return ok;
}

static int nibble(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int set_or_delete(struct s9x_eng *e, const char *key, const char *name, int there, unsigned long type,
                         const unsigned char *data, unsigned long size)
{
    int rc = there ? e->sys->reg_set(e->sys->ctx, key, name, type, data, size)
                   : e->sys->reg_delete_value(e->sys->ctx, key, name);
    return rc == S9X_OK || (!there && rc == S9X_ABSENT);
}

static int give_back(struct s9x_eng *e, const struct s9x_obj *o, const char *key, unsigned n)
{
    const char *was = o->original ? o->original : "---";
    unsigned char config[CONFIG_SIZE];
    char name[40];
    unsigned long len = s9x_len(was), i;

    if (len != 3 && len != 2 + 2 * CONFIG_SIZE) return 0;
    for (i = 0; len > 3 && i < CONFIG_SIZE; i++) {
        int hi = nibble(was[2 + 2 * i]), lo = nibble(was[3 + 2 * i]);
        if (hi < 0 || lo < 0) return 0;
        config[i] = (unsigned char)(hi * 16 + lo);
    }
    /* The name last: it says whose the joystick is, for a run after a stop. */
    joy_value(n, "Configuration", name, sizeof(name));
    if (!set_or_delete(e, key, name, len > 3, S9X_REG_BINARY, config, CONFIG_SIZE)) return 0;
    joy_value(n, "OEMCallout", name, sizeof(name));
    if (!set_or_delete(e, key, name, was[1] == 'e', S9X_REG_SZ, (const unsigned char *)"", 1)) return 0;
    joy_value(n, "OEMName", name, sizeof(name));
    return set_or_delete(e, key, name, was[0] == 'e', S9X_REG_SZ, (const unsigned char *)"", 1);
}

/* ---- install ---- */

/* A number whose class key, device and settings are all free. */
static int free_number(struct s9x_eng *e, char *num)
{
    unsigned n;
    char cls[24], key[S9X_PATH];
    int in_use;

    for (n = 0; n < 10000; n++) {
        four(n, num);
        s9x_copy(cls, sizeof(cls), CLASS_NAME "\\");
        add(cls, sizeof(cls), num);
        if (!class_key(cls, key, sizeof(key))) return 0;
        if (s9x_key_exists(e->sys, key)) continue;
        if (s9x_class_in_use(e->sys, cls, 0, &in_use) != S9X_OK) return 0;
        if (in_use) continue;
        if (!s9x_join(key, sizeof(key), S9X_ENUM "\\" ENUM_ROOT, num)) return 0;
        if (s9x_key_exists(e->sys, key)) continue;
        if (!s9x_copy(key, sizeof(key), SETTINGS) || !add(key, sizeof(key), num) || !add(key, sizeof(key), ">"))
            return 0;
        if (!s9x_key_exists(e->sys, key)) return 1;
    }
    return 0;
}

static int put_strings(struct s9x_eng *e, const char *key, const char *const (*v)[2])
{
    for (; (*v)[0]; v++)
        if (s9x_reg_set_string(e->sys, key, (*v)[0], (*v)[1]) != S9X_OK) return 0;
    return 1;
}

/* Rows of a device that is not whole: an earlier run stopped while it wrote
   it, or the user removed it. What is left of it goes, and joysticks of a
   device no longer used are given back. */
static int remove_device(struct s9x_eng *e, const struct s9x_obj *o);
static int remove_joystick(struct s9x_eng *e, const struct s9x_obj *o);

static int drop_stale(struct s9x_eng *e)
{
    struct s9x_obj *o, *next;
    char key[S9X_PATH], base[S9X_PATH];
    for (o = e->rec.objs; o; o = next) {
        next = o->next;
        if (o->kind != S9X_OBJ_JOYSTICK) continue;
        if (is_node(o)) {
            if (e->joy.device == S9X_JOY_OURS && s9x_ieq(o->path, e->joy.node)) continue;
            if (!remove_device(e, o)) return 0;
            s9x_rec_drop(e->sys, &e->rec, o);
        } else if (joy_row(o, key, sizeof(key))) {
            if (e->joy.cls[0] && settings_key(e->joy.cls, base, sizeof(base)) && s9x_ieq(key, base)) continue;
            if (!remove_joystick(e, o)) return 0;
            s9x_rec_drop(e->sys, &e->rec, o);
        }
    }
    return 1;
}

static int add_device(struct s9x_eng *e)
{
    static const unsigned char zero[4] = { 0, 0, 0, 0 };
    static const char *const node_v[][2] = { { "Class", "MEDIA" }, { "HardwareID", OUR_ID }, { "DeviceDesc", OUR_DESC },
        { "Mfg", "Retro Driver Consortium" }, { 0, 0 } };
    static const char *const class_v[][2] = { { "DriverDesc", OUR_DESC }, { "DevLoader", "mmdevldr.vxd" },
        { "Driver", WIN_VXD }, { 0, 0 } };
    static const char *const sub_v[][2] = { { "SubClasses", "joystick" }, { 0, 0 } };
    static const char *const drv_v[][2] = { { "Description", OUR_DESC }, { "Driver", WIN_DRV }, { 0, 0 } };
    struct s9x_joy *j = &e->joy;
    struct s9x_obj *o;
    char num[5], node[S9X_PATH], cls[S9X_PATH], sub[S9X_PATH];

    if (!free_number(e, num) || !s9x_join(j->node, sizeof(j->node), ENUM_ROOT, num) ||
        !s9x_join(j->cls, sizeof(j->cls), CLASS_NAME, num) || !s9x_join(node, sizeof(node), S9X_ENUM, j->node) ||
        !class_key(j->cls, cls, sizeof(cls)) || !(o = row(e, j->node)) ||
        !s9x_set(e->sys, &o->applied_class, j->cls) || !s9x_rec_ahead(e) || !s9x_undo_tree(e, node) ||
        !s9x_undo_tree(e, cls))
        return 0;
    /* The class key first: a device without one is asked about at a start. */
    if (!put_strings(e, cls, class_v) || !s9x_copy(sub, sizeof(sub), cls) || !add(sub, sizeof(sub), "\\Drivers") ||
        !put_strings(e, sub, sub_v) || !add(sub, sizeof(sub), "\\joystick\\" WIN_DRV) || !put_strings(e, sub, drv_v) ||
        !put_strings(e, node, node_v) ||
        e->sys->reg_set(e->sys->ctx, node, "ConfigFlags", S9X_REG_BINARY, zero, sizeof(zero)) != S9X_OK ||
        s9x_reg_set_string(e->sys, node, "Driver", j->cls) != S9X_OK)
        return 0;
    j->device = S9X_JOY_OURS;
    j->free = ((1U << S9X_JOYSTICKS) - 1) << 1;
    e->out.changed = e->out.restart = 1;
    return 1;
}

static int describe_controller(struct s9x_eng *e)
{
    static const char *const v[][2] = { { "OEMName", OUR_DESC }, { "OEMCallout", OUR_VXD }, { 0, 0 } };
    return row(e, OEM_KEY) && s9x_rec_ahead(e) && s9x_undo_tree(e, OEM_KEY) && put_strings(e, OEM_KEY, v) &&
           e->sys->reg_set(e->sys->ctx, OEM_KEY, "OEMData", S9X_REG_BINARY, oem_data, sizeof(oem_data)) == S9X_OK;
}

/* A joystick that is Setup's already keeps its settings, the user's
   calibration among them. */
static int take_joysticks(struct s9x_eng *e)
{
    struct s9x_joy *j = &e->joy;
    unsigned char config[CONFIG_SIZE];
    char key[S9X_PATH], path[S9X_PATH], name[40];
    unsigned n, i;

    if (!settings_key(j->cls, key, sizeof(key))) return 0;
    for (n = 1; n <= S9X_JOYSTICKS; n++) {
        struct s9x_obj *o;
        if (!joy_path(key, n, path, sizeof(path))) return 0;
        if (!((j->free | j->mine) & (1U << n))) {
            /* The user's own by now. */
            if ((o = s9x_rec_find(&e->rec, S9X_OBJ_JOYSTICK, path)) != 0) s9x_rec_drop(e->sys, &e->rec, o);
            continue;
        }
        if (!(o = row(e, path))) return 0;
        if ((j->free & (1U << n)) && !save_original(e, o, key, n)) return 0;
    }
    if (!s9x_rec_ahead(e)) return 0;
    if (!(j->free | j->torn)) return 1;
    for (i = 0; i < CONFIG_SIZE; i++) config[i] = 0;
    s9x_mcopy(config, oem_data, sizeof(oem_data));
    config[8] = 6;                      /* JOY_US_PRESENT, JOY_US_ISOEM */
    config[CONFIG_TYPE] = HW_CUSTOM;
    if (!s9x_undo_tree(e, key)) return 0;
    for (n = 1; n <= S9X_JOYSTICKS; n++) {
        if (!((j->free | j->torn) & (1U << n))) continue;
        joy_value(n, "OEMName", name, sizeof(name));
        if (s9x_reg_set_string(e->sys, key, name, OEM_NAME) != S9X_OK) return 0;
        joy_value(n, "OEMCallout", name, sizeof(name));
        if (s9x_reg_set_string(e->sys, key, name, OUR_VXD) != S9X_OK) return 0;
        joy_value(n, "Configuration", name, sizeof(name));
        if (e->sys->reg_set(e->sys->ctx, key, name, S9X_REG_BINARY, config, sizeof(config)) != S9X_OK) return 0;
        e->out.changed = e->out.restart = 1;
    }
    return 1;
}

static int unfinished(struct s9x_eng *e, const char *text)
{
    s9x_buf_line(&e->named, text);
    e->out.pending = e->unresolved = 1;
    return 1;
}

/* Windows copies its own joystick driver, from where it was installed or
   from its CD, which it may ask for: never in a run nobody watches. */
static int copy_windows_files(struct s9x_eng *e, const char *inf)
{
    struct s9x_jobres r;
    if (e->opt->yes == 1 || !e->helper_ok) return 1;
    s9x_helper_job(e, "section", 0, inf, INF_FILES, 0, &r);
    return !e->helper_pending;
}

/* 1 done or named as unfinished, 0 failed. */
int s9x_joy_install(struct s9x_eng *e, const char *inf)
{
    s9x_joy_facts(e);
    if (!drop_stale(e)) return 0;
    if (!e->joy.files) {
        if (!copy_windows_files(e, inf)) return 0;
        if (!windows_files(e)) return unfinished(e, S9X_TEXT_JOY_FILES);
    }
    if (none_free(&e->joy)) return unfinished(e, S9X_TEXT_JOY_FULL);
    if (e->joy.device == S9X_JOY_NONE && !add_device(e)) return 0;
    if (e->joy.device == S9X_JOY_OURS) {
        /* Also one whose record is gone. */
        struct s9x_obj *o = row(e, e->joy.node);
        if (!o || !s9x_set(e->sys, &o->applied_class, e->joy.cls)) return 0;
    }
    return describe_controller(e) && take_joysticks(e);
}

/* ---- removal ---- */

/* A joystick the user set up on Setup's own device. */
static int user_joystick(struct s9x_eng *e, const char *key)
{
    unsigned n;
    for (n = 1; n <= 16; n++)           /* as many as WinMM knows */
        if (joy_owner(e, key, n) == J_USER) return 1;
    return 0;
}

static int drop_tree(struct s9x_eng *e, const char *key)
{
    int rc;
    if (!s9x_key_exists(e->sys, key)) return 1;
    if (!s9x_undo_tree(e, key)) return 0;
    rc = e->sys->reg_delete_tree(e->sys->ctx, key);
    return rc == S9X_OK || rc == S9X_ABSENT;
}

static int remove_joystick(struct s9x_eng *e, const struct s9x_obj *o)
{
    char key[S9X_PATH];
    unsigned n = joy_row(o, key, sizeof(key));
    if (!n || joy_owner(e, key, n) == J_USER) {
        s9x_log(e->sys, "Kept (changed since Setup set it): ", o->path, 0);
        return 1;
    }
    /* Free: the user cleared it, or a removal stopped at its last value. */
    if (joy_owner(e, key, n) == J_FREE) return 1;
    return s9x_undo_tree(e, key) && give_back(e, o, key, n);
}

static int remove_controller(struct s9x_eng *e)
{
    char v[S9X_PATH];
    if (s9x_reg_string(e->sys, OEM_KEY, "OEMCallout", v, sizeof(v)) == S9X_OK && !s9x_ieq(v, OUR_VXD)) return 1;
    return drop_tree(e, OEM_KEY);
}

/* The class key of a device Setup adds: by its description, the first
   value written there, or still without any. */
static int our_class(struct s9x_eng *e, const char *cls)
{
    char v[S9X_PATH], name[S9X_MAX_NAME];
    unsigned long type, size = 0;
    if (s9x_reg_string(e->sys, cls, "DriverDesc", v, sizeof(v)) == S9X_OK)
        return s9x_ieq(v, OUR_DESC) &&
               (s9x_reg_string(e->sys, cls, "Driver", v, sizeof(v)) != S9X_OK || s9x_ieq(s9x_base(v), WIN_VXD));
    return s9x_key_exists(e->sys, cls) &&
           e->sys->reg_subkey(e->sys->ctx, S9X_HKLM, cls, 0, name, sizeof(name)) == S9X_ABSENT &&
           e->sys->reg_value_at(e->sys->ctx, S9X_HKLM, cls, 0, name, sizeof(name), &type, (unsigned char *)v, &size) ==
               S9X_ABSENT;
}

static int remove_device(struct s9x_eng *e, const struct s9x_obj *o)
{
    char node[S9X_PATH], cls[S9X_PATH], key[S9X_PATH], v[S9X_PATH];
    int in_use, there;

    if (!o->applied_class || !s9x_join(node, sizeof(node), S9X_ENUM, o->path) ||
        !class_key(o->applied_class, cls, sizeof(cls)) || !settings_key(o->applied_class, key, sizeof(key)))
        return 0;
    there = s9x_key_exists(e->sys, node);
    if (there && ((s9x_reg_string(e->sys, node, "HardwareID", v, sizeof(v)) == S9X_OK && !s9x_ieq(v, OUR_ID)) ||
                  (s9x_reg_string(e->sys, node, "Driver", v, sizeof(v)) == S9X_OK && !s9x_ieq(v, o->applied_class)))) {
        s9x_name(e, "Kept (binding changed since Setup installed it): ", o->path);
        return 1;
    }
    if (s9x_class_in_use(e->sys, o->applied_class, o->path, &in_use) != S9X_OK) return 0;
    if (!in_use && user_joystick(e, key)) {
        s9x_name(e, "Kept (a joystick you set up uses it): ", OUR_DESC);
        return 1;
    }
    if (there && !drop_tree(e, node)) return 0;
    /* The number may be another device's by now. */
    if (!in_use && our_class(e, cls)) {
        key[s9x_len(key) - s9x_len(CURRENT) + 1] = 0;
        if (!drop_tree(e, key) || !drop_tree(e, cls)) return 0;
    }
    return 1;
}

/* 1 done, 0 failed. The joysticks, the controller, then the device. */
int s9x_joy_remove(struct s9x_eng *e, const char *component)
{
    struct s9x_obj *o, *next;
    char key[S9X_PATH];
    int pass, ok = 1, any = 0;

    for (pass = 0; ok && pass < 3; pass++) {
        for (o = e->rec.objs; ok && o; o = o->next) {
            int what;
            if (o->kind != S9X_OBJ_JOYSTICK || !s9x_ieq(o->component, component)) continue;
            what = is_node(o) ? 2 : joy_row(o, key, sizeof(key)) ? 0 : s9x_ieq(o->path, OEM_KEY) ? 1 : -1;
            if (what != pass) continue;
            any = 1;
            ok = pass == 0 ? remove_joystick(e, o) : pass == 1 ? remove_controller(e) : remove_device(e, o);
            if (!ok) s9x_name(e, "Could not remove: ", o->path);
        }
    }
    if (!ok) return 0;
    for (o = e->rec.objs; o; o = next) {
        next = o->next;
        if (o->kind == S9X_OBJ_JOYSTICK && s9x_ieq(o->component, component)) s9x_file_done(e, o);
    }
    if (any) e->out.changed = e->out.restart = 1;
    return 1;
}

/* At /verify after a run that stopped: the pads' files without a joystick
   row of the device used now are of one that stopped before it came to the
   joysticks. */
int s9x_joy_begun(struct s9x_eng *e)
{
    const struct s9x_obj *o;
    char key[S9X_PATH], now[S9X_PATH];
    int pads = 0;
    if (!e->stopped) return 1;
    s9x_joy_facts(e);
    if (!e->joy.cls[0] || !settings_key(e->joy.cls, now, sizeof(now))) now[0] = 0;
    for (o = e->rec.objs; o; o = o->next) {
        if (o->gone || !s9x_ieq(o->component, "pads")) continue;
        if (o->kind == S9X_OBJ_JOYSTICK && joy_row(o, key, sizeof(key)) && s9x_ieq(key, now)) return 1;
        pads = 1;
    }
    if (!pads) return 1;
    s9x_name(e, "Not finished; run Setup again: ", "USB game pads");
    return 0;
}

/* A row at the check after the install and at /verify. A joystick the user
   has set up otherwise since is no fault; one a stopped run did not write
   whole is. */
int s9x_joy_check(struct s9x_eng *e, const struct s9x_obj *o)
{
    char node[S9X_PATH], v[S9X_PATH];
    unsigned n;
    if (o->gone) return 1;
    if ((n = joy_row(o, node, sizeof(node))) != 0) {
        enum owner is = joy_owner(e, node, n);
        if (is == J_TORN || (is == J_FREE && e->stopped)) {
            s9x_name(e, "Not finished; run Setup again: ", o->path);
            return 0;
        }
        return 1;
    }
    if (is_node(o)) {
        if (!s9x_join(node, sizeof(node), S9X_ENUM, o->path) ||
            s9x_reg_string(e->sys, node, "Driver", v, sizeof(v)) != S9X_OK || !o->applied_class ||
            !s9x_ieq(v, o->applied_class) || !is_vjoyd(e, v)) {
            s9x_name(e, "The joystick device for the game pads is missing: ", o->path);
            return 0;
        }
    } else if (s9x_ieq(o->path, OEM_KEY)) {
        if (!windows_files(e)) {
            s9x_buf_line(&e->named, S9X_TEXT_JOY_FILES);
            return 0;
        }
        if (s9x_reg_string(e->sys, OEM_KEY, "OEMCallout", v, sizeof(v)) != S9X_OK) {
            s9x_name(e, "Not finished; run Setup again: ", o->path);
            return 0;
        }
    }
    return 1;
}

#endif
