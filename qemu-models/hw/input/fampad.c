/*
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * fampad: a PS/2 touch pad of a chosen family and generation on the i8042
 * aux port for driver tests (rdc-winhid design record 0027, section 3.7).
 * The device side of the wire is fampad_core.c, shared with the host
 * fixtures; its identification replies, mode commands and packets follow
 * Linux v6.12 drivers/input/mouse (the files and their notices are listed
 * in fampad_core.h).
 *
 * -device fampad,id=tp,family=<name>[,ss5=on][,buttonpad=on][,dualpoint=on]
 *        [,imps=off][,lifebook6=on][,fw=N][,fail=N][,failsilent=on][,trace=on]
 *   family: alps-v1, alps-v3 (Pinnacle), alps-v3r (Rushmore), alps-v4,
 *           alps-v5 (Dolphin), alps-v6, alps-v7, alps-v8 (SS4; ss5=on for
 *           SS5), syn-old, elan-v1, focaltech, cypress, sentelic, lifebook,
 *           byd, plain.
 *   fw:     0 keeps the family default; the Synaptics identity, the
 *           Elantech firmware version, the third Cypress ID byte or the
 *           Sentelic version register.
 *   fail:   0 (off).  From 1: the set-up fails at that host byte after the
 *           identification.  The pad refuses it and everything after it (FE;
 *           failsilent=on: no answer) until a reset, which works and leaves
 *           a plain mouse.  Where the count starts for each family is in
 *           fampad_core.h (fam_fail); fail=1 to 9 fails FocalTech's switch
 *           to the native mode.  Not for lifebook and plain.
 *
 * Until its own mode command arrives the pad is a plain IntelliMouse and
 * answers the other families' probes as such a mouse does.  FocalTech and
 * Lifebook pads are found by the host from ACPI or SMBIOS identities, which
 * this device does not provide: set them with the machine's options.
 *
 * qom-set /machine/peripheral/tp touch "<x> <y> <z> <fingers> <buttons> [<x2> <y2> ...]"
 *   x, y in per mille of the pad (y downwards), z the pressure 0 to 255
 *   (0: 60), fingers 0 to 5, buttons bit 0 left, 1 right, 2 middle; further
 *   pairs place the second and later contacts.  "" or fingers 0 lifts.  In
 *   native mode the pad repeats its report at the sample rate while touched
 *   (Synaptics: 40 or 80 packets a second); in relative mode the finger's
 *   motion goes out as plain packets.
 * qom-set ... move "<dx> <dy> <buttons>"    plain motion (PS/2 counts, y up);
 *                                         the Lifebook's touch pad in
 *                                         absolute mode
 * qom-set ... stick "<dx> <dy> <buttons>"   DualPoint stick (dualpoint=on)
 * qom-set ... gesture <code>                a BYD gesture packet
 * qom-get ... native, mode, commands, resets, modesets, packets, failures
 *   (the counters survive a machine reset)
 * qom-set ... reg-addr <a>, then qom-get ... reg: a pad register (ALPS
 *   16-bit address, v6 monitor registers at 8000h + address; Elantech;
 *   Sentelic), -1 if none.
 *
 * Bytes go to the controller's queue as soon as it has room (a realtime
 * timer refills it, so a paused machine answers its monitor's port reads
 * too).  State is not migrated: the device blocks migration and snapshots.
 *
 * This work is licensed under the terms of the GNU GPL, version 2.
 */

#include "qemu/osdep.h"
#include "hw/core/qdev-properties.h"
#include "hw/input/i8042.h"
#include "migration/vmstate.h"
#include "qapi/error.h"
#include "qapi/visitor.h"
#include "qemu/cutils.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "system/reset.h"
#include "fampad_core.h"

#define TYPE_FAMPAD "fampad"
OBJECT_DECLARE_SIMPLE_TYPE(FamPad, FAMPAD)

/* the PS/2 queue of hw/input/ps2.c */
#define FAMPAD_QUEUE 16

struct FamPad {
    DeviceState parent_obj;
    char *family_name;
    bool ss5, buttonpad, dualpoint, imps, lifebook6, failsilent, trace;
    uint32_t fw, fail;
    uint32_t reg_addr;

    int family;
    unsigned opts;
    PS2MouseState *mouse;
    QEMUTimer *byte_timer, *report_timer;
    FamDev dev;
};

static FamPad *active_pad;

static int64_t now_ms(void)
{
    return qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL);
}

/* delivery runs on the realtime clock so a paused machine drains too */
static int64_t now_rt_ms(void)
{
    return qemu_clock_get_ms(QEMU_CLOCK_REALTIME);
}

/* move the pad's output into the controller's queue while it has room */
static void pump(FamPad *s)
{
    PS2State *ps2 = PS2_DEVICE(s->mouse);

    while (fam_pending(&s->dev) && ps2->queue.count < FAMPAD_QUEUE) {
        int b = fam_read(&s->dev);

        if (s->trace) {
            fprintf(stderr, "fampad: %" PRId64 " ms: out %02x\n", now_ms(), b);
        }
        ps2_queue(ps2, b);
    }
    if (fam_pending(&s->dev) && !timer_pending(s->byte_timer)) {
        timer_mod(s->byte_timer, now_rt_ms() + 1);
    }
}

static void byte_tick(void *opaque)
{
    pump(opaque);
}

static void arm_report(FamPad *s)
{
    if (s->dev.fingers && fam_native(&s->dev) && fam_streaming(&s->dev)) {
        timer_mod(s->report_timer, now_ms() + fam_period_ms(&s->dev));
    } else {
        timer_del(s->report_timer);
    }
}

static void report_tick(void *opaque)
{
    FamPad *s = opaque;

    fam_report(&s->dev);
    pump(s);
    arm_report(s);
}

static int write_hook(PS2MouseState *mouse, int value)
{
    FamPad *s = active_pad;

    if (!s || mouse != s->mouse) {
        return 0;
    }
    if (s->trace) {
        fprintf(stderr, "fampad: %" PRId64 " ms: in %02x\n", now_ms(), value);
    }
    if (value == 0xff && !s->dev.pending) {
        PS2Queue *queue = &PS2_DEVICE(s->mouse)->queue;

        /* Discard pending aux output before queuing BAT, as in ps2.c. */
        queue->rptr = 0;
        queue->wptr = 0;
        queue->cwptr = -1;
        queue->count = 0;
    }
    fam_write(&s->dev, value);
    pump(s);
    arm_report(s);
    return 1;
}

static bool parse_ints(const char *value, int *v, int max, int *count)
{
    const char *p = value;
    int n = 0;

    while (*p) {
        if (*p == ' ') {
            p++;
            continue;
        }
        if (n == max || qemu_strtoi(p, &p, 10, &v[n])) {
            return false;
        }
        n++;
    }
    *count = n;
    return true;
}

static void set_touch(Object *obj, const char *value, Error **errp)
{
    FamPad *s = FAMPAD(obj);
    int v[5 + 2 * (FAM_FINGERS - 1)], xy[2 * FAM_FINGERS], n, i, pairs;

    if (!parse_ints(value, v, ARRAY_SIZE(v), &n) || (n && n < 5) || (n > 5 && !(n & 1)) ||
        (n && (v[0] < 0 || v[0] > 1000 || v[1] < 0 || v[1] > 1000 || v[2] < 0 ||
               v[2] > 255 || v[3] < 0 || v[3] > FAM_FINGERS || v[4] < 0 || v[4] > 7))) {
        error_setg(errp, "fampad: expected \"x y z fingers buttons [x2 y2 ...]\" "
                   "(0..1000, 0..1000, 0..255, 0..%d, 0..7)", FAM_FINGERS);
        return;
    }
    if (!s->mouse) {
        error_setg(errp, "fampad: no aux port attached");
        return;
    }
    if (!n) {
        fam_touch(&s->dev, 0, NULL, 0, 0, 0);
    } else {
        xy[0] = v[0];
        xy[1] = v[1];
        pairs = 1;
        for (i = 5; i + 1 < n; i += 2) {
            if (v[i] < 0 || v[i] > 1000 || v[i + 1] < 0 || v[i + 1] > 1000) {
                error_setg(errp, "fampad: contact positions are 0..1000");
                return;
            }
            xy[2 * pairs] = v[i];
            xy[2 * pairs + 1] = v[i + 1];
            pairs++;
        }
        fam_touch(&s->dev, v[3], xy, pairs, v[2], v[4]);
    }
    fam_report(&s->dev);
    pump(s);
    arm_report(s);
}

static bool parse_motion(const char *value, int *v, Error **errp)
{
    int n;

    if (!parse_ints(value, v, 3, &n) || n != 3 || v[0] < -255 || v[0] > 255 ||
        v[1] < -255 || v[1] > 255 || v[2] < 0 || v[2] > 7) {
        error_setg(errp, "fampad: expected \"dx dy buttons\" (-255..255, -255..255, 0..7)");
        return false;
    }
    return true;
}

static void set_move(Object *obj, const char *value, Error **errp)
{
    FamPad *s = FAMPAD(obj);
    int v[3];

    if (parse_motion(value, v, errp) && s->mouse) {
        fam_move(&s->dev, v[0], v[1], v[2]);
        pump(s);
    }
}

static void set_stick(Object *obj, const char *value, Error **errp)
{
    FamPad *s = FAMPAD(obj);
    int v[3];

    if (parse_motion(value, v, errp) && s->mouse) {
        fam_stick(&s->dev, v[0], v[1], v[2]);
        pump(s);
    }
}

static void set_gesture(Object *obj, Visitor *v, const char *name,
                        void *opaque, Error **errp)
{
    FamPad *s = FAMPAD(obj);
    uint8_t code;

    if (visit_type_uint8(v, name, &code, errp) && s->mouse) {
        fam_gesture(&s->dev, code);
        pump(s);
    }
}

static void get_counter(Object *obj, Visitor *v, const char *name,
                        void *opaque, Error **errp)
{
    FamPad *s = FAMPAD(obj);
    const char *which = opaque;
    uint64_t value;

    if (!strcmp(which, "commands")) {
        value = s->dev.commands;
    } else if (!strcmp(which, "resets")) {
        value = s->dev.resets;
    } else if (!strcmp(which, "modesets")) {
        value = s->dev.modesets;
    } else if (!strcmp(which, "failures")) {
        value = s->dev.failures;
    } else {
        value = s->dev.packets;
    }
    visit_type_uint64(v, name, &value, errp);
}

static bool get_native(Object *obj, Error **errp)
{
    return fam_native(&FAMPAD(obj)->dev) != 0;
}

static void get_mode(Object *obj, Visitor *v, const char *name,
                     void *opaque, Error **errp)
{
    uint8_t mode = FAMPAD(obj)->dev.mode;

    visit_type_uint8(v, name, &mode, errp);
}

static void get_reg(Object *obj, Visitor *v, const char *name,
                    void *opaque, Error **errp)
{
    FamPad *s = FAMPAD(obj);
    int32_t value = fam_reg(&s->dev, s->reg_addr);

    visit_type_int32(v, name, &value, errp);
}

static void get_reg_addr(Object *obj, Visitor *v, const char *name,
                         void *opaque, Error **errp)
{
    visit_type_uint32(v, name, &FAMPAD(obj)->reg_addr, errp);
}

static void set_reg_addr(Object *obj, Visitor *v, const char *name,
                         void *opaque, Error **errp)
{
    uint32_t value;

    if (visit_type_uint32(v, name, &value, errp)) {
        if (value > 0xffff) {
            error_setg(errp, "fampad: register addresses are 0..0xffff");
            return;
        }
        FAMPAD(obj)->reg_addr = value;
    }
}

static void fampad_init(Object *obj)
{
    static const char *const counters[] = {
        "commands", "resets", "modesets", "packets", "failures",
    };
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(counters); i++) {
        object_property_add(obj, counters[i], "uint64", get_counter, NULL,
                            NULL, (void *)counters[i]);
    }
    object_property_add_bool(obj, "native", get_native, NULL);
    object_property_add(obj, "mode", "uint8", get_mode, NULL, NULL, NULL);
    object_property_add(obj, "reg", "int32", get_reg, NULL, NULL, NULL);
    object_property_add(obj, "reg-addr", "uint32", get_reg_addr, set_reg_addr, NULL, NULL);
    object_property_add_str(obj, "touch", NULL, set_touch);
    object_property_add_str(obj, "move", NULL, set_move);
    object_property_add_str(obj, "stick", NULL, set_stick);
    object_property_add(obj, "gesture", "uint8", NULL, set_gesture, NULL, NULL);
}

static void fampad_realize(DeviceState *dev, Error **errp)
{
    FamPad *s = FAMPAD(dev);
    Object *i8042;
    int i;

    s->family = fam_family(s->family_name);
    if (s->family < 0) {
        g_autoptr(GString) names = g_string_new(NULL);

        for (i = 0; i < FAM_COUNT; i++) {
            g_string_append_printf(names, "%s%s", i ? ", " : "", fam_family_name(i));
        }
        error_setg(errp, "fampad: family must be one of %s", names->str);
        return;
    }
    if (ps2_mouse_write_hook) {
        error_setg(errp, "fampad: the PS/2 aux port already has a model");
        return;
    }
    i8042 = object_resolve_path_type("", TYPE_I8042, NULL);
    if (!i8042) {
        error_setg(errp, "fampad: no unique i8042 aux port to replace");
        return;
    }
    s->opts = (s->ss5 ? FAM_OPT_SS5 : 0) | (s->buttonpad ? FAM_OPT_BUTTONPAD : 0) |
              (s->dualpoint ? FAM_OPT_DUALPOINT : 0) | (s->imps ? 0 : FAM_OPT_NO_IMPS) |
              (s->lifebook6 ? FAM_OPT_LIFEBOOK6 : 0);
    fam_init(&s->dev, s->family, s->opts, s->fw);
    if (s->fail && !fam_fail(&s->dev, s->fail, s->failsilent)) {
        error_setg(errp, "fampad: family %s has no set-up that fail= can stop", s->family_name);
        return;
    }
    s->mouse = &I8042(i8042)->kbd.ps2mouse;
    s->byte_timer = timer_new_ms(QEMU_CLOCK_REALTIME, byte_tick, s);
    s->report_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, report_tick, s);
    active_pad = s;
    ps2_mouse_write_hook = write_hook;

    /* This bus-less device is outside the machine reset tree. */
    qemu_register_resettable(OBJECT(dev));
}

static void fampad_unrealize(DeviceState *dev)
{
    FamPad *s = FAMPAD(dev);

    qemu_unregister_resettable(OBJECT(dev));
    ps2_mouse_write_hook = NULL;
    active_pad = NULL;
    s->mouse = NULL;
    timer_free(s->byte_timer);
    timer_free(s->report_timer);
}

static void fampad_reset(DeviceState *dev)
{
    FamPad *s = FAMPAD(dev);

    if (s->family >= 0 && s->byte_timer) {
        unsigned long commands = s->dev.commands, resets = s->dev.resets;
        unsigned long modesets = s->dev.modesets, packets = s->dev.packets;
        unsigned long failures = s->dev.failures;

        timer_del(s->byte_timer);
        timer_del(s->report_timer);
        fam_init(&s->dev, s->family, s->opts, s->fw);
        fam_fail(&s->dev, s->fail, s->failsilent);
        /* the counters survive a machine reset, as tpstick's do */
        s->dev.commands = commands;
        s->dev.resets = resets;
        s->dev.modesets = modesets;
        s->dev.packets = packets;
        s->dev.failures = failures;
    }
}

static const VMStateDescription vmstate_fampad = {
    .name = "fampad",
    .unmigratable = 1,
};

static const Property fampad_props[] = {
    DEFINE_PROP_STRING("family", FamPad, family_name),
    DEFINE_PROP_BOOL("ss5", FamPad, ss5, false),
    DEFINE_PROP_BOOL("buttonpad", FamPad, buttonpad, false),
    DEFINE_PROP_BOOL("dualpoint", FamPad, dualpoint, false),
    DEFINE_PROP_BOOL("imps", FamPad, imps, true),
    DEFINE_PROP_BOOL("lifebook6", FamPad, lifebook6, false),
    DEFINE_PROP_BOOL("trace", FamPad, trace, false),
    DEFINE_PROP_UINT32("fw", FamPad, fw, 0),
    DEFINE_PROP_UINT32("fail", FamPad, fail, 0),
    DEFINE_PROP_BOOL("failsilent", FamPad, failsilent, false),
};

static void fampad_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = fampad_realize;
    dc->unrealize = fampad_unrealize;
    device_class_set_legacy_reset(dc, fampad_reset);
    dc->desc = "PS/2 touch pad of a chosen family on the i8042 aux port";
    dc->hotpluggable = false;
    dc->vmsd = &vmstate_fampad;
    device_class_set_props(dc, fampad_props);
    set_bit(DEVICE_CATEGORY_INPUT, dc->categories);
}

static const TypeInfo fampad_info = {
    .name = TYPE_FAMPAD,
    .parent = TYPE_DEVICE,
    .instance_size = sizeof(FamPad),
    .instance_init = fampad_init,
    .class_init = fampad_class_init,
};

static void fampad_register_types(void)
{
    type_register_static(&fampad_info);
}

type_init(fampad_register_types)
