/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "uifind.h"
#include "rdchctl.h"

#define SERVICES "System\\CurrentControlSet\\Services\\"
#define MACHINE "Software\\RDC\\WinHid"

static struct ui_model *model;
static struct ui_places *places;
static const struct ui_facts *facts;

static void zero(void *data, unsigned size)
{
    BYTE *b = data;

    while (size--) *b++ = 0;
}

/* The store of that kind and place; UI_NO_STORE when there is no room. */
static unsigned store_at(unsigned kind, unsigned place)
{
    unsigned i;
    struct ui_store *s;

    for (i = 0; i < model->stores; ++i)
        if (model->store[i].kind == kind && model->store[i].place == place) return i;
    if (model->stores == UI_STORES) return UI_NO_STORE;
    s = &model->store[model->stores];
    zero(s, sizeof(*s));
    s->kind = (BYTE)kind;
    s->place = (BYTE)place;
    s->pad = kind == US_PAD;
    s->stick = kind == US_STICK;
    ui_place_store(places, model->stores);
    return model->stores++;
}

static void machine_key(unsigned store, unsigned image)
{
    ui_place_key(places, store, facts->native64 ? UR_MACHINE64 : UR_MACHINE, image, UK_CREATE,
                 MACHINE);
}

static void key_list(unsigned store, const struct ui_keys *k, unsigned flags, const char *below)
{
    char path[UI_PATH];
    unsigned i;

    for (i = 0; i < k->count; ++i) {
        if (lstrlenA(k->path[i]) + lstrlenA(below) >= UI_PATH) {
            places->full = 1;
            continue;
        }
        lstrcpyA(path, k->path[i]);
        lstrcatA(path, below);
        ui_place_key(places, store, UR_MACHINE, UI_IMAGE_ALL,
                     flags | (k->over[i] ? UK_OVER : 0), path);
    }
}

/* A store of a pad, stick or screen with its keys. */
static unsigned place_store(unsigned kind, unsigned place)
{
    static const char *const service[] = { "rdcps2", "rdcsmb", "rdchidi" };
    unsigned before = model->stores, store = store_at(kind, place);
    int nine_x = facts->system.win9x;

    if (store == UI_NO_STORE || model->stores == before) return store;
    if (place < PADSET_USB) {
        ui_place_service(places, store, service[place], UI_IMAGE_ALL, 0);
    } else if (place == PADSET_RDCHID) {
        ui_place_key(places, store, UR_MACHINE, UI_IMAGE_ALL, UK_CREATE | UK_BINARY, MACHINE);
    } else if (place == UP_TSER) {
        ui_place_service(places, store, "rdctser", UI_IMAGE_ALL, 0);
    } else if (place == UP_SERIAL) {
        machine_key(store, UI_IMAGE_ALL);
    } else if (nine_x) {
        if (kind == US_PAD) key_list(store, &facts->pad_key, UK_BINARY, "");
        else key_list(store, &facts->touch_key, UK_BINARY | UK_CREATE, "\\Parameters");
    } else {
        /* rdc-winwdm's host keeps its drivers' settings under its service. */
        ui_place_service(places, store, facts->system.major < 5 ?
                         kind == US_PAD ? "WDMHOST\\Drivers\\RDCUTPAD" :
                                          "WDMHOST\\Drivers\\RDCTOUCH" :
                         kind == US_PAD ? "rdcutpad" : "rdctouch", UI_IMAGE_ALL, UK_BINARY);
        /* These read Parameters alone. */
        places->key[places->used - 1].flags &= ~UK_SERVICE;
    }
    /* The serial driver takes its touch settings from Parameters alone. */
    if (place == UP_TSER) places->key[places->used - 1].flags &= ~UK_SERVICE;
    return store;
}

/* ---- facts of a device in words ---- */
const char *ui_driver_file(unsigned source)
{
    static const char *const name[UF_COUNT] = {
        "RDCHID.VXD", "rdcps2.sys", "rdcsmb.sys", "rdchidi.sys", "rdctouch.sys", "rdctser.sys",
        "RDCHMON.EXE", "rdcutpad.sys", "rdcupad.sys"
    };

    return name[source];
}

const char *ui_kind_name(unsigned kind)
{
    static const char *const name[UD_KINDS + 1] = {
        "Touch pad", "Pointing stick", "Touch screen", "Pen", "Mouse", "Game pad", "Keyboard",
        "General", "A device"
    };

    return name[kind];
}

const char *ui_driver_service(unsigned source)
{
    static const char *const name[UF_COUNT] = {
        "", "rdcps2", "rdcsmb", "rdchidi", "rdctouch", "rdctser", "", "rdcutpad", "rdcupad"
    };

    return name[source];
}

static int protocol_fits(rdch_u32 protocol, unsigned source, unsigned kind, rdch_u32 id)
{
    int ps2 = protocol >= 1 && protocol <= 7;

    switch (kind) {
    case UD_PAD:
        if (source == UF_VXD && id == UF_VXD_PS2) return protocol >= 4 && protocol <= 6;
        if (source == UF_VXD && id == UF_VXD_SMBUS) return protocol == 8 || protocol == 9;
        return (protocol >= 4 && protocol <= 6) || (protocol >= 8 && protocol <= 10);
    case UD_STICK: return protocol == 7 || (ps2 && protocol >= 4) || protocol == 8 || protocol == 9;
    case UD_SCREEN:
        if (source == UF_VXD) return protocol == (rdch_u32)(id == UF_VXD_SERIAL ? 16 : 13);
        return protocol == 13 || protocol == 15 || protocol == 16;
    case UD_PEN: return protocol == 14 || protocol == 13 || protocol == 15;
    case UD_MOUSE: return (ps2 && protocol <= 3) || protocol == 11;
    case UD_KEYS: return protocol == 12;
    }
    return 0;
}

static const char *route(rdch_u32 protocol)
{
    return protocol >= 1 && protocol <= 7 ? "PS/2" : protocol == 8 || protocol == 9 ? "SMBus" :
           protocol >= 10 && protocol <= 14 ? "I2C" : protocol == 15 ? "USB" :
           protocol == 16 ? "serial port" : NULL;
}

static void add_text(char *out, const char *text)
{
    if (lstrlenA(out) + lstrlenA(text) < UI_FACT) lstrcatA(out, text);
}

static void describe(struct ui_device *d, const struct ui_source *src, unsigned source)
{
    const struct ui_item_seen *item = NULL;
    char text[UI_FACT];
    unsigned i, n = 0;
    /* A stick behind a pad has the pad's row, whose area is not the stick's. */
    int area = d->kind == UD_PAD || d->kind == UD_SCREEN || d->kind == UD_PEN;

    for (i = 0; i < src->items && !item; ++i)
        if (protocol_fits(src->item[i].protocol, source, d->kind, d->id)) item = &src->item[i];
    if (item) {
        if (item->model[0]) add_text(d->fact[n], item->model);
        if (route(item->protocol)) {
            if (d->fact[n][0]) add_text(d->fact[n], ", ");
            add_text(d->fact[n], route(item->protocol));
        }
        ++n;
        if (area && item->width != RDCH_UNKNOWN && item->height != RDCH_UNKNOWN && item->width &&
            item->height && item->width < 100000 && item->height < 100000) {
            wsprintfA(text, "Size %lu x %lu mm. ", (item->width + 5) / 10, (item->height + 5) / 10);
            add_text(d->fact[n], text);
        }
        if (area && item->x_max != RDCH_UNKNOWN && item->y_max != RDCH_UNKNOWN && item->x_max &&
            item->y_max && item->x_min != RDCH_UNKNOWN && item->y_min != RDCH_UNKNOWN) {
            wsprintfA(text, "X %ld to %ld, Y %ld to %ld. ", (long)item->x_min, (long)item->x_max,
                      (long)item->y_min, (long)item->y_max);
            add_text(d->fact[n], text);
        }
        if (item->contacts && item->contacts != RDCH_UNKNOWN && item->contacts < 100 &&
            (d->kind == UD_PAD || d->kind == UD_SCREEN)) {
            wsprintfA(text, item->contacts == 1 ? "One finger." : "Up to %lu fingers.",
                      item->contacts);
            add_text(d->fact[n], text);
        }
        if (d->fact[n][0]) ++n;
    }
    if (d->needs_calibration && n < 2) {
        lstrcpyA(d->fact[n++], "It moves no pointer before you calibrate it.");
    }
    wsprintfA(d->fact[n], "Driver: %s", ui_driver_file(source));
    if (src->release[0]) {
        add_text(d->fact[n], " ");
        add_text(d->fact[n], src->release);
    }
}

static struct ui_device *add(unsigned kind, unsigned store, const char *name)
{
    static struct ui_device lost;
    struct ui_device *d;

    /* General always finds its place. */
    if (model->devices + (kind != UD_GENERAL) >= UI_DEVICES) d = &lost;
    else d = &model->device[model->devices++];
    zero(d, sizeof(*d));
    d->kind = (BYTE)kind;
    d->store = (BYTE)store;
    d->source = 0xff;
    lstrcpyA(d->name, name);
    return d;
}

static const struct ui_brief *live_of(const struct ui_source *src, rdch_u32 id, unsigned kind)
{
    unsigned i;

    for (i = 0; i < src->lives; ++i)
        if (src->live[i].id == id && src->live[i].kind == kind) return &src->live[i];
    return NULL;
}

static void from_row(unsigned kind, unsigned source, unsigned store, const char *name,
                     const struct rdch_st_row *row)
{
    const struct ui_source *src = &facts->source[source];
    struct ui_device *d = add(kind, store, name);
    const struct ui_brief *live = live_of(src, row->id, row->kind);

    d->source = (BYTE)source;
    d->live = (src->caps & RDCHCAP_LIVE) != 0;
    d->id = row->id;
    d->generation = row->generation;
    d->calibrated = row->cal_valid != 0;
    d->needs_calibration = row->fit_required && !row->cal_valid;
    /* Without the Live call it is not known: the settings are offered. */
    d->ibm = kind == UD_STICK && (!live || live->flags & RDCH_LV_S_IBM_STICK);
    describe(d, src, source);
}

static void from_live(unsigned kind, unsigned source, unsigned store, const char *name,
                      const struct ui_brief *live)
{
    struct ui_device *d = add(kind, store, name);

    d->source = (BYTE)source;
    d->live = 1;
    d->id = live->id;
    d->generation = live->generation;
    describe(d, &facts->source[source], source);
}

/* A row that only says a device was refused is not one a driver serves. */
static int served(const struct rdch_st_row *r)
{
    return !(r->reason & RDCH_ST_R_BINDING_REFUSED);
}

static unsigned pad_place(unsigned source)
{
    return source == UF_VXD ? PADSET_RDCHID : source == UF_PS2 ? PADSET_PS2 :
           source == UF_SMB ? PADSET_SMBUS : PADSET_I2C;
}

static unsigned touch_place(unsigned source)
{
    return source == UF_VXD ? UP_RDCHID : source == UF_I2C ? UP_I2C : source == UF_TOUCH ? UP_USB :
           source == UF_TSER ? UP_TSER : UP_SERIAL;
}

static void pads_and_sticks(unsigned status_kind)
{
    /* An SMBus pad comes before the PS/2 port it was taken from. */
    static const BYTE order[] = { UF_VXD, UF_SMB, UF_PS2, UF_I2C };
    unsigned i, k, store;
    int pad = status_kind == RDCH_ST_KIND_PAD;

    for (i = 0; i < sizeof(order); ++i) {
        const struct ui_source *src = &facts->source[order[i]];

        for (k = 0; k < src->rows; ++k) {
            if (src->row[k].kind != status_kind || !served(&src->row[k])) continue;
            /* The I2C driver has no settings for a stick. */
            store = !pad && order[i] == UF_I2C ? UI_NO_STORE :
                    place_store(pad ? US_PAD : US_STICK, pad_place(order[i]));
            from_row(pad ? UD_PAD : UD_STICK, order[i], store, pad ? "Touch pad" : "Pointing stick",
                     &src->row[k]);
        }
    }
}

static void usb_pads(void)
{
    const struct ui_source *src = &facts->source[UF_USBPAD];
    unsigned store, i, n = 0;

    if (!facts->usb_pad) return;
    store = place_store(US_PAD, PADSET_USB);
    for (i = 0; i < src->lives; ++i)
        if (src->live[i].kind == RDCH_LV_KIND_PAD) {
            from_live(UD_PAD, UF_USBPAD, store, "USB touch pad", &src->live[i]);
            ++n;
        }
    if (!n) {
        struct ui_device *d = add(UD_PAD, store, "USB touch pad");

        d->source = UF_USBPAD;
        describe(d, src, UF_USBPAD);
    }
}

static int is_serial(unsigned source, const struct rdch_st_row *r)
{
    return source == UF_TSER || source == UF_SERIAL || (source == UF_VXD && r->id == UF_VXD_SERIAL);
}

static void screens(unsigned status_kind)
{
    static const BYTE order[] = { UF_VXD, UF_I2C, UF_TOUCH, UF_TSER, UF_SERIAL };
    unsigned i, k, store;
    int screen = status_kind == RDCH_ST_KIND_SCREEN, serial;

    for (i = 0; i < sizeof(order); ++i) {
        const struct ui_source *src = &facts->source[order[i]];

        for (k = 0; k < src->rows; ++k) {
            const struct rdch_st_row *r = &src->row[k];

            if (r->kind != status_kind || !served(r)) continue;
            serial = is_serial(order[i], r);
            store = place_store(US_TOUCH, touch_place(order[i]));
            from_row(screen ? UD_SCREEN : UD_PEN, order[i], store,
                     !screen ? "Pen" : serial ? "Serial touch screen" : "Touch screen", r);
            model->device[model->devices - 1].serial = (BYTE)serial;
            if (store == UI_NO_STORE) continue;
            if (r->cal_valid) model->store[store].calibrated = 1;
        }
    }
}

/* A store that only serial screens use has no settings for two fingers. */
static void serial_only(void)
{
    unsigned i, k, serial, other;

    for (i = 0; i < model->stores; ++i) {
        if (model->store[i].kind != US_TOUCH) continue;
        for (k = serial = other = 0; k < model->devices; ++k)
            if (model->device[k].store == i) {
                if (model->device[k].serial) ++serial;
                else ++other;
            }
        model->store[i].serial_only = serial && !other;
    }
}

static unsigned mouse_store(void)
{
    static const struct {
        const char *service;
        BYTE image;
    } driver[] = {
        { "rdcps2", UI_IMAGE_PS2 }, { "rdcsmb", UI_IMAGE_SMB }, { "rdchidi", UI_IMAGE_HIDI },
        { "rdctser", UI_IMAGE_TSER }
    };
    unsigned store, i, others = facts->images & ~UI_IMAGE_PS2;

    if (facts->system.win9x || !facts->images) return UI_NO_STORE;
    store = store_at(US_MOUSE, facts->system.major >= 5 && !others ? PADSET_PS2 : PADSET_I2C);
    if (store == UI_NO_STORE) return store;
    for (i = 0; i < sizeof(driver) / sizeof(driver[0]); ++i)
        if (facts->images & driver[i].image)
            ui_place_service(places, store, driver[i].service, driver[i].image, 0);
    return store;
}

static void mice(void)
{
    static const BYTE order[] = { UF_VXD, UF_PS2, UF_SMB, UF_I2C };
    unsigned i, k, store = UI_NO_STORE, n = 0;
    int live = 0;
    struct ui_device *d;

    for (i = 0; i < sizeof(order); ++i) {
        const struct ui_source *src = &facts->source[order[i]];

        for (k = 0; k < src->lives; ++k) {
            if (src->live[k].kind != RDCH_LV_KIND_MOUSE) continue;
            if (!n++) store = mouse_store();
            from_live(UD_MOUSE, order[i], store, "Mouse", &src->live[k]);
        }
    }
    if (n) return;
    for (i = 0; i < sizeof(order); ++i)
        if (facts->source[order[i]].caps & RDCHCAP_LIVE) live = 1;
    if (!live && facts->images) {
        /* Drivers without the Live call name no mouse: its settings are
         * offered, as they were before. */
        add(UD_MOUSE, mouse_store(), "Mouse");
        return;
    }
    if (model->foreign || !(facts->helper || facts->wheel)) return;
    /* The wheel, the middle and the side buttons are the status program's or
     * RDCWHL.EXE's, whose mouse it may be. */
    d = add(UD_MOUSE, UI_NO_STORE, "Mouse");
    d->helper_only = 1;
}

#define GENERAL_STORES 3
static DWORD sum(const char *text)
{
    DWORD n = 0;

    while (*text) n = n * 31 + (BYTE)(*text++ | 32);
    return n;
}

/* The settings of the pad whose keys begin at game_key's key'th: each has its own. */
static unsigned game_store(unsigned key)
{
    const struct ui_keys *k = &facts->game_key;
    unsigned store, i;

    /* General's own come later and are always there. */
    if (model->stores + GENERAL_STORES >= UI_STORES || model->devices + 1 >= UI_DEVICES) return UI_NO_STORE;
    store = store_at(US_GAME, key);
    if (store == UI_NO_STORE || places->count[store]) return store;
    model->store[store].device = sum(k->path[key]);
    for (i = key; i < k->count && (i == key || k->over[i]); ++i)
        ui_place_key(places, store, UR_MACHINE, UI_IMAGE_ALL,
                     UK_BINARY | (k->over[i] ? UK_OVER : 0), k->path[i]);
    return store;
}

static void game_pads(void)
{
    const struct ui_source *src = &facts->source[UF_GAMEPAD];
    const struct ui_keys *k = &facts->game_key;
    int own = facts->system.win9x || facts->system.major >= 5;
    unsigned store = UI_NO_STORE, i, key, seen;
    struct ui_device *d;

    if (!facts->game_pad) return;
    if (!own) {
        store = store_at(US_GAME, 0);
        if (store != UI_NO_STORE) {
            ui_place_service(places, store, "WDMHOST\\Drivers\\RDCUPAD", UI_IMAGE_ALL, UK_BINARY);
            places->key[places->used - 1].flags &= ~UK_SERVICE;
        }
    }
    for (i = seen = 0; i < src->lives; ++i)
        if (src->live[i].kind == RDCH_LV_KIND_GAMEPAD) {
            from_live(UD_GAME, UF_GAMEPAD,
                      !own ? store : src->live[i].pad ? game_store(src->live[i].pad - 1U) : UI_NO_STORE,
                      "Game pad", &src->live[i]);
            ++seen;
        }
    /* Those that are here and that no joystick was found for. */
    for (key = 0; own && key + 1 < k->count; ++key) {
        if (k->over[key] || !k->over[key + 1]) continue;
        for (i = 0; i < src->lives && src->live[i].pad != key + 1; ++i) {}
        if (i < src->lives) continue;
        d = add(UD_GAME, game_store(key), "Game pad");
        d->source = UF_GAMEPAD;
        describe(d, src, UF_GAMEPAD);
        ++seen;
    }
    if (seen) return;
    d = add(UD_GAME, store, "Game pad");
    d->source = UF_GAMEPAD;
    describe(d, src, UF_GAMEPAD);
}

static void keyboards(void)
{
    static const BYTE order[] = { UF_VXD, UF_PS2, UF_I2C };
    unsigned i, k;

    for (i = 0; i < sizeof(order); ++i) {
        const struct ui_source *src = &facts->source[order[i]];

        for (k = 0; k < src->lives; ++k)
            if (src->live[k].kind == RDCH_LV_KIND_KEYBOARD)
                from_live(UD_KEYS, order[i], UI_NO_STORE, "Keyboard", &src->live[k]);
    }
}

static void general(void)
{
    static const struct {
        const char *service;
        BYTE image;
    } driver[] = {
        { "rdcps2", UI_IMAGE_PS2 }, { "rdcsmb", UI_IMAGE_SMB }, { "rdchidi", UI_IMAGE_HIDI },
        { "rdctser", UI_IMAGE_TSER }
    };
    unsigned store, i;
    int nine_x = facts->system.win9x;

    store = store_at(US_USER, 0);
    if (store != UI_NO_STORE)
        ui_place_key(places, store, UR_USER, UI_IMAGE_ALL, UK_CREATE, MACHINE);
    if (nine_x ? facts->source[UF_VXD].there : facts->images != 0 || facts->helper) {
        store = store_at(US_START, 0);
        if (store != UI_NO_STORE) {
            if (nine_x) ui_place_key(places, store, UR_MACHINE, UI_IMAGE_ALL, UK_CREATE | UK_BINARY,
                                     MACHINE);
            else {
                for (i = 0; i < sizeof(driver) / sizeof(driver[0]); ++i)
                    if (facts->images & driver[i].image)
                        ui_place_service(places, store, driver[i].service, driver[i].image, 0);
                machine_key(store, UI_IMAGE_REST);
            }
        }
    }
    /* Where the text of the serial port is, if anything reads one. */
    if (nine_x ? facts->source[UF_VXD].there : facts->system.major >= 5 ? facts->helper :
        (facts->images & UI_IMAGE_TSER) != 0) {
        store = store_at(US_SERIAL, 0);
        if (store == UI_NO_STORE) return;
        if (nine_x) ui_place_key(places, store, UR_MACHINE, UI_IMAGE_ALL, UK_CREATE, MACHINE);
        else if (facts->system.major >= 5)
            ui_place_key(places, store, facts->native64 ? UR_MACHINE64 : UR_MACHINE, UI_IMAGE_ALL,
                         UK_CREATE, MACHINE "\\Serial\\Parameters");
        else {
            ui_place_service(places, store, "rdctser", UI_IMAGE_ALL, 0);
            places->key[places->used - 1].flags &= ~UK_SERVICE;
        }
    }
}

/* Two of a kind get a number each. */
static void number_names(void)
{
    unsigned i, k, same, at;
    char first[UI_DEVICES][UI_NAME];

    for (i = 0; i < model->devices; ++i) lstrcpyA(first[i], model->device[i].name);
    for (i = 0; i < model->devices; ++i) {
        for (k = same = at = 0; k < model->devices; ++k)
            if (!lstrcmpA(first[k], first[i])) {
                ++same;
                if (k <= i) at = same;
            }
        if (same > 1) wsprintfA(model->device[i].name, "%s %u", first[i], at);
    }
}

void ui_arrange(struct ui_model *m, struct ui_places *p, const struct ui_facts *f)
{
    model = m;
    places = p;
    facts = f;
    zero(m, sizeof(*m));
    zero(p, sizeof(*p));
    m->system = f->system;
    m->helper = f->helper;
    m->log_view = f->system.win9x;
    m->tray = f->system.major >= 4;
    m->foreign = f->foreign;
    pads_and_sticks(RDCH_ST_KIND_PAD);
    usb_pads();
    pads_and_sticks(RDCH_ST_KIND_STICK);
    screens(RDCH_ST_KIND_SCREEN);
    screens(RDCH_ST_KIND_PEN);
    serial_only();
    mice();
    game_pads();
    keyboards();
    general();
    add(UD_GENERAL, UI_NO_STORE, "General");
    number_names();
}

/* Each driver has its level; the store shows that of the one chosen. */
static void carry_logs(struct ui_model *m, struct ui_store *s, const struct ui_model *before,
                       const struct ui_store *b)
{
    unsigned i, k, chosen = 0;
    DWORD was;

    for (i = 0; m->log_drivers && m->log_drivers[i] && i < UI_LOGS; ++i)
        for (k = 0; before->log_drivers && k < UI_LOGS && before->log_name[k]; ++k) {
            if (lstrcmpA(m->log_drivers[i], before->log_name[k])) continue;
            was = k == b->now[U_LOGDRIVER] ? b->now[U_LOGLEVEL] : before->log_now[k];
            if (was != before->log_loaded[k]) m->log_now[i] = was;
            if (k == b->now[U_LOGDRIVER]) chosen = i;
        }
    s->now[U_LOGDRIVER] = s->loaded[U_LOGDRIVER] = chosen;
    s->loaded[U_LOGLEVEL] = m->log_loaded[chosen];
    s->now[U_LOGLEVEL] = m->log_now[chosen];
}

void ui_carry_over(struct ui_model *m, const struct ui_model *before)
{
    unsigned i, k, f;

    for (i = 0; i < m->stores; ++i) {
        struct ui_store *s = &m->store[i];
        const struct ui_store *b = before->store;

        for (k = 0; k < before->stores && !ui_same_store(b, s); ++k) ++b;
        if (k == before->stores) continue;
        for (f = 0; f < U_FIELDS; ++f) {
            if (b->now[f] != b->loaded[f]) s->now[f] = b->now[f];
            if (b->force[f] && s->differs[f]) s->force[f] = 1;
            s->waits[f] = b->waits[f];
        }
        for (f = 0; f < UI_TEXTS; ++f)
            if (lstrcmpA(b->text_now[f], b->text_loaded[f])) lstrcpyA(s->text_now[f], b->text_now[f]);
        s->ask |= b->ask;
        s->goes_back |= b->goes_back;
        if (s->kind == US_USER) carry_logs(m, s, before, b);
    }
}
