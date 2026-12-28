/*
 * alpspad.c - opt-in ALPS v2 DualPoint model for QEMU's i8042 aux port.
 * Wire protocol from Linux drivers/input/mouse/alps.c (GPL-2.0), see
 * alpspad_core.h. Add the aux write hook as described in README.TXT.
 * Licensed under the GNU GPL version 2.
 */
#include "qemu/osdep.h"
#include "hw/core/qdev-properties.h"
#include "hw/input/ps2.h"
#include "qemu/cutils.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "qapi/visitor.h"
#include "qom/object.h"
#include "alpspad_core.h"

#define TYPE_ALPSPAD "alpspad"
OBJECT_DECLARE_SIMPLE_TYPE(AlpsPad, ALPSPAD)

#define SAMPLE_MS 25

struct AlpsPad {
    DeviceState parent_obj;
    char *model;
    bool trace, pass_bytes;
    PS2MouseState *mouse;
    QEMUTimer *byte_timer, *sample_timer;
    int64_t next_byte;
    AlpsCore core;
    int x, y;
};

static AlpsPad *the_pad;
static int (*prev_hook)(PS2MouseState *s, int val);

static int64_t now_ms(void)
{
    return qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL);
}

static void trace_byte(AlpsPad *s, const char *direction, int byte)
{
    if (s->trace) {
        fprintf(stderr, "alpspad: %" PRId64 " ms: %s %02x\n",
                now_ms(), direction, byte);
    }
}

static void schedule_bytes(AlpsPad *s)
{
    if (s->core.count && !timer_pending(s->byte_timer)) {
        timer_mod(s->byte_timer, MAX(now_ms(), s->next_byte));
    }
}

static void byte_tick(void *opaque)
{
    AlpsPad *s = opaque;
    PS2State *ps2 = PS2_DEVICE(s->mouse);
    int64_t now = now_ms();
    int byte;

    if (s->core.count && ps2->queue.count == 0 && now >= s->next_byte) {
        byte = core_read(&s->core);
        trace_byte(s, "out", byte);
        ps2_queue(ps2, byte);
        s->next_byte = now + 1;
    }
    if (s->core.count) {
        timer_mod(s->byte_timer, now + 1);
    }
}

static void sample_tick(void *opaque)
{
    AlpsPad *s = opaque;

    if (PS2_DEVICE(s->mouse)->queue.count == 0) {
        core_sample(&s->core);
        schedule_bytes(s);
    }
    timer_mod(s->sample_timer, now_ms() + SAMPLE_MS);
}

static int write_hook(PS2MouseState *mouse, int val)
{
    AlpsPad *s = the_pad;

    if (!s || s->mouse != mouse) {
        return prev_hook ? prev_hook(mouse, val) : 0;
    }
    trace_byte(s, s->core.arg ? "arg" : "cmd", val);
    core_write(&s->core, (uint8_t)val);
    schedule_bytes(s);
    timer_mod(s->sample_timer, now_ms() + SAMPLE_MS);
    return 1;
}

static bool pair(const char *value, int *x, int *y)
{
    const char *end;

    return qemu_strtoi(value, &end, 10, x) == 0 && *end == ':' &&
           qemu_strtoi(end + 1, NULL, 10, y) == 0;
}

static void set_touch(Object *obj, const char *value, Error **errp)
{
    AlpsPad *s = ALPSPAD(obj);
    g_auto(GStrv) fields = g_strsplit_set(value, " \t", -1);
    char **field;
    int x = s->x, y = s->y, z = 60, buttons = 0, wheel = 0;
    int dx = 0, dy = 0;
    bool touch = false, stick = false;

    if (!s->mouse) {
        error_setg(errp, "alpspad: set touch after the device is realized");
        return;
    }
    for (field = fields; *field; field++) {
        const char *p = *field;

        if (!*p) continue;
        if (g_str_has_prefix(p, "b=") &&
            qemu_strtoi(p + 2, NULL, 10, &buttons) == 0 &&
            buttons >= 0 && buttons <= 127) {
            continue;
        }
        if (g_str_has_prefix(p, "z=") &&
            qemu_strtoi(p + 2, NULL, 10, &z) == 0 && z >= 0 && z <= 127) {
            continue;
        }
        if (g_str_has_prefix(p, "wheel=") &&
            qemu_strtoi(p + 6, NULL, 10, &wheel) == 0 && wheel >= -7 && wheel <= 8) {
            continue;
        }
        if (!touch && !stick) {
            if (g_str_has_prefix(p, "stick=") && pair(p + 6, &dx, &dy)) {
                stick = true;
                continue;
            }
            if (pair(p, &x, &y) && x >= 0 && x <= 1000 && y >= 0 && y <= 1000) {
                touch = true;
                continue;
            }
        }
        error_setg(errp, "alpspad: invalid touch field '%s'", p);
        return;
    }
    if (stick) {
        if (!core_stick(&s->core, dx, dy, buttons)) {
            error_setg(errp, "alpspad: stick unavailable in current state");
            return;
        }
        schedule_bytes(s);
        return;
    }
    s->x = x;
    s->y = y;
    core_touch(&s->core, x * 1023 / 1000, y * 767 / 1000, touch ? z : 0, buttons, wheel);
}

static char *get_touch(Object *obj, Error **errp)
{
    AlpsPad *s = ALPSPAD(obj);

    if (s->core.z) {
        return g_strdup_printf("%d:%d z=%d b=%d", s->x, s->y, s->core.z, s->core.buttons);
    }
    return g_strdup_printf("b=%d", s->core.buttons);
}

static void get_mode(Object *obj, Visitor *v, const char *name, void *opaque, Error **errp)
{
    AlpsPad *s = ALPSPAD(obj);
    uint32_t mode = s->core.absolute;

    visit_type_uint32(v, name, &mode, errp);
}

static const AlpsModel *parse_model(const char *value)
{
    unsigned long e7 = 0;
    int i, digit;

    if (!value) return &core_models[0];
    if (!strcmp(value, "ps2")) return core_model(0);
    if (strlen(value) != 8 || value[2] != ':' || value[5] != ':') return NULL;
    for (i = 0; i < 8; i++) {
        if (i == 2 || i == 5) continue;
        digit = g_ascii_xdigit_value(value[i]);
        if (digit < 0) return NULL;
        e7 = (e7 << 4) | digit;
    }
    return e7 ? core_model(e7) : NULL;
}

static void alpspad_realize(DeviceState *dev, Error **errp)
{
    AlpsPad *s = ALPSPAD(dev);
    const AlpsModel *model = parse_model(s->model);
    bool ambiguous = false;
    Object *mouse = object_resolve_path_type("", TYPE_PS2_MOUSE_DEVICE, &ambiguous);

    if (!model) {
        error_setg(errp, "alpspad: unknown model '%s'", s->model);
        return;
    }
    if (!mouse) {
        error_setg(errp, "alpspad: no unique PS/2 mouse (i8042)");
        return;
    }
    if (the_pad) {
        error_setg(errp, "alpspad: only one device can use the aux port");
        return;
    }
    s->mouse = PS2_MOUSE_DEVICE(mouse);
    core_init(&s->core, model, s->pass_bytes);
    s->byte_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, byte_tick, s);
    s->sample_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, sample_tick, s);
    the_pad = s;
    prev_hook = ps2_mouse_write_hook;
    ps2_mouse_write_hook = write_hook;
    timer_mod(s->sample_timer, now_ms() + SAMPLE_MS);
}

static void alpspad_unrealize(DeviceState *dev)
{
    AlpsPad *s = ALPSPAD(dev);

    ps2_mouse_write_hook = prev_hook;
    the_pad = NULL;
    timer_free(s->sample_timer);
    timer_free(s->byte_timer);
    s->mouse = NULL;
}

static void alpspad_init(Object *obj)
{
    object_property_add_str(obj, "touch", get_touch, set_touch);
    object_property_add(obj, "mode", "uint32", get_mode, NULL, NULL, NULL);
}

static const Property alpspad_props[] = {
    DEFINE_PROP_STRING("model", AlpsPad, model),
    DEFINE_PROP_BOOL("trace", AlpsPad, trace, false),
    DEFINE_PROP_BOOL("pass-bytes", AlpsPad, pass_bytes, true),
};

static void alpspad_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = alpspad_realize;
    dc->unrealize = alpspad_unrealize;
    dc->desc = "ALPS v2 PS/2 DualPoint touch pad on the i8042 aux port";
    dc->user_creatable = true;
    device_class_set_props(dc, alpspad_props);
    set_bit(DEVICE_CATEGORY_INPUT, dc->categories);
}

static const TypeInfo alpspad_info = {
    .name          = TYPE_ALPSPAD,
    .parent        = TYPE_DEVICE,
    .instance_size = sizeof(AlpsPad),
    .instance_init = alpspad_init,
    .class_init    = alpspad_class_init,
};

static void alpspad_register_types(void)
{
    type_register_static(&alpspad_info);
}

type_init(alpspad_register_types)
