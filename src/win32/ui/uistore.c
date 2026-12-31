/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "uistore.h"

#define SERVICES "System\\CurrentControlSet\\Services\\"
#define PARAMETERS "\\Parameters"
#define OPTIONS_MAX 1024        /* RDCHID takes a text of up to 1022 characters */
#define TRIAL "SettingsTrial"
#define TRIAL_FIELDS 8

/* ---- Windows' own ---- */
static LONG real_open(void *context, unsigned root, const char *path, REGSAM access, int create,
                      HKEY *key)
{
    HKEY from = root == UR_USER ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;

    (void)context;
    if (root == UR_MACHINE64) access |= 0x0100; /* KEY_WOW64_64KEY */
    if (create)
        return RegCreateKeyExA(from, path, 0, NULL, REG_OPTION_NON_VOLATILE, access, NULL, key,
                               NULL);
    return RegOpenKeyExA(from, path, 0, access, key);
}

static void real_close(void *context, HKEY key)
{
    (void)context;
    RegCloseKey(key);
}

static LONG real_query(void *context, HKEY key, const char *name, DWORD *type, BYTE *data,
                       DWORD *size)
{
    (void)context;
    return RegQueryValueExA(key, name, NULL, type, data, size);
}

static LONG real_set(void *context, HKEY key, const char *name, DWORD type, const BYTE *data,
                     DWORD size)
{
    (void)context;
    return RegSetValueExA(key, name, 0, type, data, size);
}

static LONG real_remove(void *context, HKEY key, const char *name)
{
    (void)context;
    return RegDeleteValueA(key, name);
}

static void real_ini_read(void *context, const char *name, const char *missing, char *out,
                          unsigned size)
{
    (void)context;
    GetProfileStringA("WinWheel", name, missing, out, size);
}

static int real_ini_write(void *context, const char *name, const char *text)
{
    (void)context;
    return WriteProfileStringA("WinWheel", name, text) != 0;
}

const struct ui_registry ui_windows_registry = {
    NULL, real_open, real_close, real_query, real_set, real_remove, real_ini_read, real_ini_write
};

/* ---- the keys of a store ---- */
void ui_place_store(struct ui_places *p, unsigned store)
{
    p->first[store] = (BYTE)p->used;
    p->count[store] = 0;
}

int ui_place_has(const struct ui_places *p, unsigned store, const char *path)
{
    unsigned i;

    for (i = 0; i < p->count[store]; ++i)
        if (!lstrcmpiA(p->key[p->first[store] + i].path, path)) return 1;
    return 0;
}

int ui_place_key(struct ui_places *p, unsigned store, unsigned root, unsigned image,
                 unsigned flags, const char *path)
{
    struct ui_key *k;

    if (p->used == UI_KEYS || p->first[store] + p->count[store] != p->used ||
        lstrlenA(path) >= UI_PATH) {
        p->full = 1;
        return 0;
    }
    k = &p->key[p->used++];
    ++p->count[store];
    k->root = (BYTE)root;
    k->image = (BYTE)image;
    k->flags = (BYTE)flags;
    lstrcpyA(k->path, path);
    return 1;
}

void ui_place_service(struct ui_places *p, unsigned store, const char *service, unsigned image,
                      unsigned flags)
{
    char path[UI_PATH];

    lstrcpyA(path, SERVICES);
    lstrcatA(path, service);
    lstrcatA(path, PARAMETERS);
    ui_place_key(p, store, UR_MACHINE, image, flags | UK_SERVICE | UK_CREATE, path);
}

/* The service key above a Parameters key. */
static void above(const struct ui_key *k, char *path)
{
    lstrcpyA(path, k->path);
    path[lstrlenA(path) - (int)(sizeof(PARAMETERS) - 1)] = 0;
}

/* ---- numbers ---- */
static int number(const struct ui_registry *r, HKEY key, int binary, const char *name,
                  DWORD *value, DWORD *type)
{
    DWORD kind, got, size = sizeof(got);

    if (r->query(r->context, key, name, &kind, (BYTE *)&got, &size) != ERROR_SUCCESS ||
        size != sizeof(got) || (kind != REG_DWORD && !(binary && kind == REG_BINARY)))
        return 0;
    *value = got;
    if (type) *type = kind;
    return 1;
}

/* A value the driver does not take counts as missing, and then the service
 * key's is asked; the value itself stays as it is until it is changed. */
static int read_key(const struct ui_registry *r, const struct ui_key *k, const char *name,
                    DWORD *value)
{
    char path[UI_PATH];
    HKEY key;
    int found = 0;

    if (r->open(r->context, k->root, k->path, KEY_QUERY_VALUE, 0, &key) == ERROR_SUCCESS) {
        found = number(r, key, k->flags & UK_BINARY, name, value, NULL);
        r->close(r->context, key);
    }
    if (found || !(k->flags & UK_SERVICE)) return found;
    above(k, path);
    if (r->open(r->context, k->root, path, KEY_QUERY_VALUE, 0, &key) == ERROR_SUCCESS) {
        found = number(r, key, k->flags & UK_BINARY, name, value, NULL);
        r->close(r->context, key);
    }
    return found;
}

/* The drivers of Windows NT that read a setting. */
static unsigned images(const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    int modern = m->system.major >= 5;

    if (m->system.win9x || (s->kind != US_MOUSE && s->kind != US_START)) return UI_IMAGE_ALL;
    switch (field) {
    case U_MSPEED: case U_MACCEL: case U_MSWAP:
        /* The filter of 2000 to 7 leaves these to Windows. */
        return modern ? UI_IMAGE_SMB | UI_IMAGE_HIDI :
               UI_IMAGE_PS2 | UI_IMAGE_SMB | UI_IMAGE_HIDI | UI_IMAGE_TSER;
    case U_MINVERT: case U_WHEELMODE:
        return UI_IMAGE_PS2 | UI_IMAGE_SMB | UI_IMAGE_HIDI | UI_IMAGE_TSER;
    case U_MRATE: case U_MRES: case U_PS2PAD: case U_BYD: return UI_IMAGE_PS2;
    case U_SMBUS: return UI_IMAGE_SMB;
    case U_BOOTWAIT: return UI_IMAGE_PS2 | UI_IMAGE_SMB | UI_IMAGE_HIDI;
    case U_CLOCK: return UI_IMAGE_PS2 | UI_IMAGE_HIDI;
    case U_REPORTWHEEL: return UI_IMAGE_SMB | UI_IMAGE_HIDI;
    case U_FASTTIMER: return UI_IMAGE_REST;
    }
    return 0;
}

/* 1 when another device of the store has another value than the one shown. */
static int others_differ(const struct ui_registry *r, const struct ui_places *p,
                         const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    unsigned store = (unsigned)(s - m->store), i, mask = images(m, s, field);
    const struct ui_key *k = &p->key[p->first[store]];
    DWORD value;

    if (!ui_defs[field].name || s->kind == US_SERIAL || s->kind == US_USER) return 0;
    for (i = 0; i < p->count[store]; ++i, ++k) {
        if (!(k->image & mask) || k->flags & UK_OVER) continue;
        if (!(i + 1 < p->count[store] && k[1].flags & UK_OVER &&
              read_key(r, k + 1, ui_defs[field].name, &value)) &&
            !read_key(r, k, ui_defs[field].name, &value))
            value = ui_standard(m, s, field);
        if (ui_takes(m, s, field, value) != s->loaded[field]) return 1;
    }
    return 0;
}

static int read_field(const struct ui_registry *r, const struct ui_places *p,
                      const struct ui_model *m, const struct ui_store *s, unsigned field,
                      DWORD *value)
{
    unsigned store = (unsigned)(s - m->store), i, mask = images(m, s, field);
    const struct ui_key *k = &p->key[p->first[store]];
    const char *name = ui_defs[field].name;

    if (!name) return 0;
    for (i = 0; i < p->count[store]; ++i, ++k) {
        if (!(k->image & mask) || k->flags & UK_OVER) continue;
        /* The first driver's is the one shown. */
        if (i + 1 < p->count[store] && k[1].flags & UK_OVER && read_key(r, k + 1, name, value))
            return 1;
        return read_key(r, k, name, value);
    }
    return 0;
}

/* ---- WIN.INI ---- */
static const char *ini_name(unsigned field)
{
    switch (field) {
    case U_WLINES: return "Lines";
    case U_WINVERT: return "Invert";
    case U_MIDDLE: return "AutoScroll";
    case U_ASSPEED: return "AutoScrollSpeed";
    case U_XBUTTONS: return "XButtons";
    }
    return NULL;
}

/* As GetProfileInt of 16-bit Windows: digits up to the first other sign. */
static DWORD ini_number(const struct ui_registry *r, const char *name, DWORD missing)
{
    char text[16];
    const char *p = text;
    DWORD value = 0;

    r->ini_read(r->context, name, "", text, sizeof(text));
    while (*p == ' ') ++p;
    if (!*p) return missing;
    if (*p == '-') return 0;
    while (*p >= '0' && *p <= '9') {
        value = value * 10 + (DWORD)(*p++ - '0');
        if (value > 32767) return 32767;
    }
    return value;
}

static void load_ini(const struct ui_registry *r, const struct ui_model *m, struct ui_store *s)
{
    static const BYTE field[] = { U_WLINES, U_WINVERT, U_MIDDLE, U_ASSPEED, U_XBUTTONS };
    unsigned i;
    DWORD value, high;

    for (i = 0; i < sizeof(field); ++i) {
        const struct ui_def *d = &ui_defs[field[i]];

        value = ini_number(r, ini_name(field[i]), field[i] == U_XBUTTONS ? 1 : d->standard);
        /* RDCWHL.EXE takes the nearest value it has. */
        high = field[i] == U_WLINES ? 20 : field[i] == U_ASSPEED ? d->high : 1;
        if (value < d->low) value = d->low;
        if (value > high) value = high;
        /* On 95 the status program has its own number for a USB touch pad. */
        if (field[i] == U_WLINES && m->system.minor < 10) {
            DWORD other = s->loaded[U_WLINES];

            if (value == high && other > high) value = other;
            s->differs[U_WLINES] = value != other;
        }
        s->loaded[field[i]] = value;
    }
    r->ini_read(r->context, "NoAutoScroll", ui_text_default(m, UT_NOAUTO),
                s->text_loaded[UT_NOAUTO], 256);
}

/* ---- texts ---- */
static const char *const text_name[UI_TEXTS] = { "BackKeys", "ForwardKeys", "NoAutoScroll" };

/* As the status program reads it: a longer text is not taken. */
static int read_text(const struct ui_registry *r, HKEY key, const char *name, char *out,
                     DWORD room)
{
    DWORD type, size = room - 1;

    if (r->query(r->context, key, name, &type, (BYTE *)out, &size) != ERROR_SUCCESS ||
        type != REG_SZ || !size || size >= room) {
        out[0] = 0;
        return 0;
    }
    out[size] = 0;
    return 1;
}

static const struct ui_key *only_key(const struct ui_places *p, const struct ui_model *m,
                                     const struct ui_store *s)
{
    unsigned store = (unsigned)(s - m->store);

    return p->count[store] ? &p->key[p->first[store]] : NULL;
}

static void load_texts(const struct ui_registry *r, const struct ui_places *p,
                       const struct ui_model *m, struct ui_store *s)
{
    const struct ui_key *k = only_key(p, m, s);
    HKEY key = NULL;
    unsigned i;

    if (k && r->open(r->context, k->root, k->path, KEY_QUERY_VALUE, 0, &key) != ERROR_SUCCESS)
        key = NULL;
    for (i = 0; i < UI_TEXTS; ++i)
        if (!key || !read_text(r, key, text_name[i], s->text_loaded[i],
                               i == UT_NOAUTO ? UI_TEXT_SIZE : UI_KEYS_SIZE))
            lstrcpyA(s->text_loaded[i], ui_text_default(m, i));
    if (key) r->close(r->context, key);
}

/* ---- the serial screen ---- */
static const char *const controllers[] = {
    "auto", "elo", "mtouch", "penmount", "egalax", "elo6b", "elo4b", "elo3b", "penmount6000",
    "penmount3000"
};

static const char *blanks(const char *p)
{
    while (*p == ' ' || *p == '\t') ++p;
    return p;
}

static const char *digits(const char *p, DWORD most, DWORD *value)
{
    *value = 0;
    while (*p >= '0' && *p <= '9') {
        if (*value > most) return p;
        *value = *value * 10 + (DWORD)(*p++ - '0');
    }
    return p;
}

int ui_serial_read(const char *text, DWORD *port, DWORD *controller, DWORD *baud)
{
    char word[16];
    unsigned i, n;

    *port = *controller = *baud = 0;
    text = blanks(text);
    for (n = 0; n < 3; ++n) {
        if ((text[n] | 0x20) != "com"[n]) return 0;
    }
    text = digits(text + 3, 256, port);
    if (!*port || *port > 256 || (*text && *text != ' ' && *text != '\t')) goto bad;
    text = blanks(text);
    if (*text >= '0' && *text <= '9') {
        text = digits(text, 115200, baud);
        if (!*baud || *baud > 115200 || (*text && *text != ' ' && *text != '\t')) goto bad;
        text = blanks(text);
    }
    if (!*text) return 1;
    for (n = 0; text[n] && text[n] != ' ' && text[n] != '\t'; ++n) {
        if (n == sizeof(word) - 1) goto bad;
        word[n] = text[n];
    }
    word[n] = 0;
    if (*blanks(text + n)) goto bad;
    for (i = 0; i < sizeof(controllers) / sizeof(controllers[0]); ++i)
        if (!lstrcmpiA(word, controllers[i])) {
            *controller = i;
            return 1;
        }
bad:
    *port = *controller = *baud = 0;
    return 0;
}

void ui_serial_write(char *out, DWORD port, DWORD controller, DWORD baud)
{
    if (!port) {
        lstrcpyA(out, "off");
        return;
    }
    if (baud) wsprintfA(out, "COM%lu %lu %s", port, baud, controllers[controller]);
    else wsprintfA(out, "COM%lu %s", port, controllers[controller]);
}

static void load_serial(const struct ui_registry *r, const struct ui_places *p,
                        const struct ui_model *m, struct ui_store *s)
{
    const struct ui_key *k = only_key(p, m, s);
    char text[64];
    HKEY key;

    text[0] = 0;
    if (k && r->open(r->context, k->root, k->path, KEY_QUERY_VALUE, 0, &key) == ERROR_SUCCESS) {
        read_text(r, key, "SerialTouch", text, sizeof(text));
        r->close(r->context, key);
    }
    ui_serial_read(text, &s->loaded[U_PORT], &s->loaded[U_CONTROLLER], &s->loaded[U_BAUD]);
}

/* ---- loading ---- */
/* The Options text of RDCHID: 1 read, 0 there is none, -1 not one it takes. */
static int options(const struct ui_registry *r, HKEY key, char *text)
{
    DWORD type, size = OPTIONS_MAX - 1;
    LONG rc = r->query(r->context, key, "Options", &type, (BYTE *)text, &size);

    text[rc == ERROR_SUCCESS && size < OPTIONS_MAX ? size : 0] = 0;
    if (rc == ERROR_FILE_NOT_FOUND) return 0;
    return rc != ERROR_SUCCESS || type != REG_SZ ? -1 : 1;
}

static void load_options(const struct ui_registry *r, const struct ui_places *p,
                         const struct ui_model *m, struct ui_store *s)
{
    const struct ui_key *k = only_key(p, m, s);
    char text[OPTIONS_MAX];
    HKEY key;

    if (!k || r->open(r->context, k->root, k->path, KEY_QUERY_VALUE, 0, &key) != ERROR_SUCCESS)
        return;
    if (options(r, key, text) == 1 && padmodel_drop_no_scroll(text)) s->loaded[PADSET_MIDDLE] = 0;
    r->close(r->context, key);
}

void ui_store_load(const struct ui_registry *r, const struct ui_places *p, struct ui_model *m,
                   struct ui_store *s)
{
    unsigned i;
    DWORD value, logs = s->loaded[U_LOGDRIVER], level = s->loaded[U_LOGLEVEL];

    for (i = 0; i < U_FIELDS; ++i) {
        s->loaded[i] = ui_standard(m, s, i);
        if (ui_shown(m, s, i) && read_field(r, p, m, s, i, &value))
            s->loaded[i] = ui_takes(m, s, i, value);
        s->differs[i] = s->force[i] = 0;
        if (ui_shown(m, s, i)) s->differs[i] = (BYTE)others_differ(r, p, m, s, i);
    }
    s->loaded[U_LOGDRIVER] = logs;
    s->loaded[U_LOGLEVEL] = level;
    if (s->kind == US_SERIAL) load_serial(r, p, m, s);
    if (s->kind == US_STICK && s->place == PADSET_RDCHID) load_options(r, p, m, s);
    if (s->kind == US_USER) {
        load_texts(r, p, m, s);
        if (m->system.win9x) load_ini(r, m, s);
    }
    for (i = 0; i < U_FIELDS; ++i) s->now[i] = s->loaded[i];
    for (i = 0; i < UI_TEXTS; ++i) lstrcpyA(s->text_now[i], s->text_loaded[i]);
}

/* ---- writing ---- */
void ui_store_access(const struct ui_registry *r, const struct ui_places *p, struct ui_model *m,
                     struct ui_store *s)
{
    unsigned store = (unsigned)(s - m->store), i;
    const struct ui_key *k = &p->key[p->first[store]];
    char path[UI_PATH];
    HKEY key;
    LONG rc;

    s->writable = p->count[store] != 0;
    for (i = 0; i < p->count[store]; ++i, ++k) {
        rc = r->open(r->context, k->root, k->path, KEY_QUERY_VALUE | KEY_SET_VALUE, 0, &key);
        if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) {
            if (k->flags & UK_OVER) continue;
            if (k->root == UR_USER || !(k->flags & UK_CREATE)) {
                if (k->root != UR_USER) s->writable = 0;
                continue;
            }
            /* A missing key can be made only with the right to do so above it. */
            if (k->flags & UK_SERVICE) above(k, path);
            else lstrcpyA(path, "Software");
            rc = r->open(r->context, k->root, path, KEY_CREATE_SUB_KEY, 0, &key);
        }
        if (rc != ERROR_SUCCESS) s->writable = 0;
        else r->close(r->context, key);
    }
}

static LONG remove_value(const struct ui_registry *r, HKEY key, const char *name)
{
    LONG rc = r->remove(r->context, key, name);

    return rc == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : rc;
}

/* A value keeps the type it had. */
static LONG write_number(const struct ui_registry *r, HKEY key, int binary, const char *name,
                         DWORD value)
{
    DWORD old, type = REG_DWORD;

    number(r, key, binary, name, &old, &type);
    return r->set(r->context, key, name, type, (const BYTE *)&value, sizeof(value));
}

static LONG write_text(const struct ui_registry *r, HKEY key, const char *name, const char *text)
{
    return r->set(r->context, key, name, REG_SZ, (const BYTE *)text, (DWORD)lstrlenA(text) + 1);
}

/* Middle scrolling comes back only when the switch against it goes too. */
static LONG scroll_again(const struct ui_registry *r, HKEY key)
{
    char text[OPTIONS_MAX];

    if (options(r, key, text) != 1 || !padmodel_drop_no_scroll(text)) return ERROR_SUCCESS;
    return write_text(r, key, "Options", text);
}

static LONG save_key(const struct ui_registry *r, const struct ui_key *k,
                     const struct ui_store *s, unsigned field)
{
    const char *name = field < U_FIELDS ? ui_defs[field].name : text_name[field - UI_FAULT_TEXT];
    DWORD value = field < U_FIELDS ? s->now[field] : 0, old;
    char text[64];
    HKEY key;
    LONG rc;

    rc = r->open(r->context, k->root, k->path, KEY_QUERY_VALUE | KEY_SET_VALUE,
                 (k->flags & UK_CREATE) != 0, &key);
    if (rc != ERROR_SUCCESS)
        return k->flags & UK_OVER && (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) ?
               ERROR_SUCCESS : rc;
    if (field >= UI_FAULT_TEXT) {
        rc = write_text(r, key, name, s->text_now[field - UI_FAULT_TEXT]);
    } else if (s->kind == US_SERIAL) {
        ui_serial_write(text, s->now[U_PORT], s->now[U_CONTROLLER], s->now[U_BAUD]);
        rc = write_text(r, key, name, text);
    } else if (k->flags & UK_OVER && !number(r, key, k->flags & UK_BINARY, name, &old, NULL)) {
        rc = ERROR_SUCCESS;     /* it takes no part in this setting */
    } else if (value == UI_UNSET && !(k->flags & UK_SERVICE)) {
        rc = remove_value(r, key, name);
    } else {
        /* A stick value taken out again is written as not set for a driver
         * that would look one key above, as Setup does. */
        rc = ERROR_SUCCESS;
        if (field == PADSET_MIDDLE && value && s->place == PADSET_RDCHID) rc = scroll_again(r, key);
        if (rc == ERROR_SUCCESS) rc = write_number(r, key, k->flags & UK_BINARY, name, value);
    }
    r->close(r->context, key);
    return rc;
}

LONG ui_store_save(const struct ui_registry *r, const struct ui_places *p, struct ui_model *m,
                   struct ui_store *s, unsigned field)
{
    unsigned store = (unsigned)(s - m->store), i, mask = 0, wrote = 0;
    const struct ui_key *k = &p->key[p->first[store]];
    const char *ini = NULL;
    char text[16];
    LONG rc;

    if (field < U_FIELDS) {
        if (!ui_defs[field].name) return ERROR_INVALID_PARAMETER;
        mask = images(m, s, field);
        if (s->kind == US_USER && m->system.win9x) ini = ini_name(field);
    } else {
        mask = UI_IMAGE_ALL;
        if (field == UI_FAULT_TEXT + UT_NOAUTO && m->system.win9x)
            return r->ini_write(r->context, "NoAutoScroll", s->text_now[UT_NOAUTO]) ?
                   ERROR_SUCCESS : ERROR_WRITE_FAULT;
    }
    if (ini) {
        DWORD value = s->now[field];

        if (field == U_WLINES && value > 20) value = 20;
        wsprintfA(text, "%lu", value);
        if (!r->ini_write(r->context, ini, text)) return ERROR_WRITE_FAULT;
        /* The status program of Windows 95 scrolls for a USB touch pad. */
        if (field != U_WLINES || m->system.minor >= 10) return ERROR_SUCCESS;
    }
    for (i = 0; i < p->count[store]; ++i, ++k) {
        if (!(k->image & mask)) continue;
        rc = save_key(r, k, s, field);
        if (rc != ERROR_SUCCESS) return rc;
        ++wrote;
    }
    return wrote ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

/* ---- the direction on trial ---- */
static const BYTE trial_field[TRIAL_FIELDS] = {
    U_ROTATION, U_INVERTX, U_INVERTY, U_SWAPXY, U_XMIN, U_XMAX, U_YMIN, U_YMAX
};
struct trial {
    DWORD version;
    struct { DWORD type, value; } old[TRIAL_FIELDS];    /* type REG_NONE: there was none */
    struct { DWORD set, value; } now[TRIAL_FIELDS];     /* what is about to be written; set 0: not this one */
};

int ui_store_trial(const struct ui_registry *r, const struct ui_places *p, struct ui_model *m,
                   struct ui_store *s, int keep)
{
    unsigned store = (unsigned)(s - m->store), i, f;
    const struct ui_key *k = &p->key[p->first[store]];
    struct trial t;
    DWORD type, size = 0;
    HKEY key;
    LONG rc;
    int good = 1;

    if (s->kind != US_TOUCH) return 0;
    for (i = 0; i < p->count[store] && (good || !keep); ++i, ++k) {
        rc = r->open(r->context, k->root, k->path, KEY_QUERY_VALUE | KEY_SET_VALUE,
                     keep && k->flags & UK_CREATE, &key);
        if (rc != ERROR_SUCCESS) {
            good = !keep && rc == ERROR_FILE_NOT_FOUND ? good : 0;
            continue;
        }
        /* One that is there has the direction that was last kept. */
        if (keep && r->query(r->context, key, TRIAL, &type, NULL, &size) != ERROR_FILE_NOT_FOUND) {
            rc = ERROR_ALREADY_EXISTS;
        } else if (keep) {
            t.version = 1;
            for (f = 0; f < TRIAL_FIELDS; ++f) {
                t.old[f].type = REG_NONE;
                t.old[f].value = 0;
                size = 0;
                rc = r->query(r->context, key, ui_defs[trial_field[f]].name, &type, NULL, &size);
                if (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA && rc != ERROR_FILE_NOT_FOUND) break;
                number(r, key, 1, ui_defs[trial_field[f]].name, &t.old[f].value, &t.old[f].type);
                t.now[f].set = ui_edited(s, trial_field[f]);
                t.now[f].value = s->now[trial_field[f]];
            }
            /* One that cannot be read now could not be put back either. */
            if (f == TRIAL_FIELDS) rc = r->set(r->context, key, TRIAL, REG_BINARY, (const BYTE *)&t, sizeof(t));
        } else {
            rc = remove_value(r, key, TRIAL);
        }
        if (rc != ERROR_SUCCESS) good = 0;
        r->close(r->context, key);
    }
    return good;
}

/* 1: the key has the whole old direction or the whole new one. */
static int whole(const struct ui_registry *r, HKEY key, const struct trial *t)
{
    unsigned f;
    int have, old = 1, now = 1, same;
    DWORD value;

    for (f = 0; f < TRIAL_FIELDS; ++f) {
        have = number(r, key, 1, ui_defs[trial_field[f]].name, &value, NULL);
        same = t->old[f].type == REG_NONE ? !have : have && value == t->old[f].value;
        if (!same) old = 0;
        if (t->now[f].set ? !have || value != t->now[f].value : !same) now = 0;
    }
    return old || now;
}

static int recover_key(const struct ui_registry *r, const struct ui_key *k)
{
    struct trial t;
    DWORD type, size = sizeof(t), old;
    unsigned f;
    HKEY key;
    LONG rc;
    int result = 1;

    if (r->open(r->context, k->root, k->path, KEY_QUERY_VALUE, 0, &key) != ERROR_SUCCESS)
        return 0;
    rc = r->query(r->context, key, TRIAL, &type, (BYTE *)&t, &size);
    if (rc == ERROR_SUCCESS && type == REG_BINARY && size == sizeof(t) && t.version == 1)
        result = whole(r, key, &t) ? -1 : -2;
    r->close(r->context, key);
    if (rc == ERROR_FILE_NOT_FOUND) return 0;
    /* It cannot be read just now: it stays. */
    if (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA) return -2;
    if (r->open(r->context, k->root, k->path, KEY_QUERY_VALUE | KEY_SET_VALUE, 0, &key) !=
        ERROR_SUCCESS)
        return result < 0 ? result : -1;
    if (rc != ERROR_SUCCESS || type != REG_BINARY || size != sizeof(t) || t.version != 1) {
        /* Not one this program wrote: nothing to go by. */
        remove_value(r, key, TRIAL);
        r->close(r->context, key);
        return 0;
    }
    for (f = 0; f < TRIAL_FIELDS; ++f) {
        const char *name = ui_defs[trial_field[f]].name;

        if (t.old[f].type == REG_NONE) {
            rc = number(r, key, 1, name, &old, NULL) ? remove_value(r, key, name) : ERROR_SUCCESS;
        } else {
            rc = r->set(r->context, key, name, t.old[f].type == REG_BINARY ? REG_BINARY : REG_DWORD,
                        (const BYTE *)&t.old[f].value, sizeof(DWORD));
        }
        if (rc != ERROR_SUCCESS) break;
    }
    if (f == TRIAL_FIELDS) rc = remove_value(r, key, TRIAL);
    result = rc == ERROR_SUCCESS ? 1 : whole(r, key, &t) ? -1 : -2;
    r->close(r->context, key);
    return result;
}

int ui_store_noted(const struct ui_registry *r, const struct ui_places *p, struct ui_model *m,
                   struct ui_store *s)
{
    unsigned store = (unsigned)(s - m->store), i;
    const struct ui_key *k = &p->key[p->first[store]];
    struct trial t;
    DWORD type, size;
    HKEY key;
    LONG rc;
    int state = 0;

    if (s->kind != US_TOUCH) return 0;
    for (i = 0; i < p->count[store]; ++i, ++k) {
        rc = r->open(r->context, k->root, k->path, KEY_QUERY_VALUE, 0, &key);
        if (rc != ERROR_SUCCESS) {
            /* What cannot be read may be one. */
            if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) state = 2;
            continue;
        }
        size = sizeof(t);
        rc = r->query(r->context, key, TRIAL, &type, (BYTE *)&t, &size);
        if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND && rc != ERROR_MORE_DATA) state = 2;
        if (rc == ERROR_SUCCESS && type == REG_BINARY && size == sizeof(t) && t.version == 1) {
            if (!whole(r, key, &t)) state = 2;
            else if (!state) state = 1;
        }
        r->close(r->context, key);
    }
    return state;
}

int ui_store_recover(const struct ui_registry *r, const struct ui_places *p, struct ui_model *m,
                     struct ui_store *s)
{
    unsigned store = (unsigned)(s - m->store), i;
    const struct ui_key *k = &p->key[p->first[store]];
    int result = 0, one;

    if (s->kind != US_TOUCH) return 0;
    for (i = 0; i < p->count[store]; ++i, ++k) {
        one = recover_key(r, k);
        if (one < 0 ? one < result || result > 0 : !result) result = one;
    }
    return result;
}
