/*
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * TrackPoint on the i8042 aux port for driver tests.
 * Follows Linux v6.12 drivers/input/mouse/trackpoint.c and trackpoint.h
 * for the command set, with variant 0x07 from Linux commit ce8010f1
 * (rdc-winhid design record 0001, sections 19.2 and 19.3).
 * The E2 subcommands modelled are 81, 47 and 7F (hex). Every other
 * byte following E2 is a register read address.
 *
 * -device tpstick,id=tp[,variant=ibm][,fw=0x0e][,idfail=none]
 * qom-set /machine/peripheral/tp stick "dx,dy,buttons"
 * qom-get /machine/peripheral/tp reg-4a
 * qom-get /machine/peripheral/tp writes-4a
 * Deltas use PS/2 coordinates (positive Y up). Button bits 0, 1 and 2
 * are left, right and middle. Register write counts survive FF, E2 7F
 * and machine resets.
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
#include "system/reset.h"

#define TYPE_TPSTICK "tpstick"
OBJECT_DECLARE_SIMPLE_TYPE(TPStick, TPSTICK)

enum {
    ACK = 0xfa,
    ARG_ERROR = 0xfc,
    RESEND = 0xfe,
    BAT_OK = 0xaa,
    MOUSE_ID = 0x00,
};

enum {
    CMD,
    SET_RATE,
    SET_RESOLUTION,
    TP_PREFIX,
    TP_WRITE_ADDR,
    TP_WRITE_VALUE,
    TP_TOGGLE_ADDR,
    TP_TOGGLE_MASK,
    SET_RATE_RETRY,
    SET_RESOLUTION_RETRY,
};

enum {
    ID_OK,
    ID_REJECT,
    ID_TIMEOUT,
};

struct TPStick {
    DeviceState parent_obj;
    PS2MouseState *mouse;
    char *variant;
    char *idfail;
    uint8_t variant_id;
    uint8_t fw;
    uint8_t id_mode;

    uint8_t phase;
    uint8_t address;
    uint8_t regs[256];
    uint64_t writes[256];

    bool enabled;
    bool remote;
    bool scale21;
    bool wrap;
    uint8_t rate;
    uint8_t resolution;
    uint8_t buttons;
    int dx, dy;
    uint8_t resend_len;
    /* The fourth byte is carried for compatibility with version 3. */
    uint8_t resend_data[4];
};

static TPStick *active_stick;

static const uint8_t power_on_regs[256] = {
    [0x4a] = 0x80, [0x4d] = 0x06, [0x57] = 0x0a, [0x58] = 0xff,
    [0x59] = 0x14, [0x5a] = 0xff, [0x5c] = 0x08, [0x5d] = 0x87,
    [0x5e] = 0x26, [0x5f] = 0x05, [0x60] = 0x61,
};

static void mouse_defaults(TPStick *s)
{
    s->phase = CMD;
    s->enabled = false;
    s->remote = false;
    s->scale21 = false;
    s->wrap = false;
    s->rate = 100;
    s->resolution = 2;
    s->dx = s->dy = 0;
}

static void power_on(TPStick *s)
{
    mouse_defaults(s);
    s->resend_len = 0;
    memcpy(s->regs, power_on_regs, sizeof(s->regs));
}

static void queue_data(PS2State *ps2, uint8_t len, const uint8_t *bytes)
{
    switch (len) {
    case 1:
        ps2_queue(ps2, bytes[0]);
        break;
    case 2:
        ps2_queue_2(ps2, bytes[0], bytes[1]);
        break;
    case 3:
        ps2_queue_3(ps2, bytes[0], bytes[1], bytes[2]);
        break;
    case 4:
        ps2_queue_4(ps2, bytes[0], bytes[1], bytes[2], bytes[3]);
        break;
    default:
        g_assert_not_reached();
    }
}

static void send_data(TPStick *s, bool ack, uint8_t len, const uint8_t *data)
{
    PS2State *ps2 = PS2_DEVICE(s->mouse);
    int queued = ps2->queue.count;
    uint8_t bytes[sizeof(s->resend_data)] = { ACK };

    memcpy(bytes + ack, data, len);
    queue_data(ps2, len + ack, bytes);
    if (ps2->queue.count != queued) {
        s->resend_len = len;
        memcpy(s->resend_data, data, len);
    }
}

static void send_byte(TPStick *s, uint8_t byte)
{
    send_data(s, false, 1, &byte);
}

static void reset_reply(TPStick *s)
{
    const uint8_t data[] = { BAT_OK, MOUSE_ID };

    send_data(s, true, sizeof(data), data);
}

static uint8_t packet_buttons(TPStick *s)
{
    return (s->regs[0x23] & 0x01) ? s->buttons & ~0x04 : s->buttons;
}

static int scale_2_to_1(int delta)
{
    static const int small[] = {0, 1, 1, 3, 6, 9};
    unsigned magnitude = abs(delta);
    int scaled = magnitude < ARRAY_SIZE(small) ?
                 small[magnitude] : 2 * magnitude;

    return delta < 0 ? -scaled : scaled;
}

static void packet(TPStick *s, bool polled)
{
    int dx = s->dx, dy = s->dy;
    uint8_t first = packet_buttons(s);

    if (s->scale21 && !polled && s->id_mode != ID_OK) {
        dx = scale_2_to_1(dx);
        dy = scale_2_to_1(dy);
    }
    /* The internal stick's source tag clears the normal PS/2 sync bit. */
    if (!(s->regs[0x20] & 0x80)) {
        first |= 0x08;
    }
    first |= (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0);
    first |= (dx < -256 || dx > 255 ? 0x40 : 0);
    first |= (dy < -256 || dy > 255 ? 0x80 : 0);
    dx = CLAMP(dx, -256, 255);
    dy = CLAMP(dy, -256, 255);

    const uint8_t data[] = { first, dx & 0xff, dy & 0xff };

    send_data(s, polled, sizeof(data), data);
    s->dx = s->dy = 0;
}

static bool valid_rate(uint8_t rate)
{
    return rate == 10 || rate == 20 || rate == 40 || rate == 60 ||
           rate == 80 || rate == 100 || rate == 200;
}

static void command_arg(TPStick *s, uint8_t byte)
{
    uint8_t phase = s->phase;

    s->phase = CMD;
    switch (phase) {
    case SET_RATE:
    case SET_RATE_RETRY:
        if (!valid_rate(byte)) {
            if (phase == SET_RATE) {
                s->phase = SET_RATE_RETRY;
                send_byte(s, RESEND);
            } else {
                send_byte(s, ARG_ERROR);
            }
            return;
        }
        /* Both IntelliMouse sample-rate knocks leave the device ID at zero. */
        s->rate = byte;
        break;
    case SET_RESOLUTION:
    case SET_RESOLUTION_RETRY:
        if (byte > 3) {
            if (phase == SET_RESOLUTION) {
                s->phase = SET_RESOLUTION_RETRY;
                send_byte(s, RESEND);
            } else {
                send_byte(s, ARG_ERROR);
            }
            return;
        }
        s->resolution = byte;
        break;
    case TP_PREFIX:
        switch (byte) {
        case 0x81:
            s->phase = TP_WRITE_ADDR;
            break;
        case 0x47:
            s->phase = TP_TOGGLE_ADDR;
            break;
        case 0x7f:
            power_on(s);
            reset_reply(s);
            return;
        default:
            send_data(s, true, 1, &s->regs[byte]);
            return;
        }
        break;
    case TP_WRITE_ADDR:
        s->address = byte;
        s->phase = TP_WRITE_VALUE;
        break;
    case TP_TOGGLE_ADDR:
        if (byte < 0x20 || byte > 0x2e) {
            s->phase = TP_TOGGLE_ADDR;
            send_byte(s, RESEND);
            return;
        }
        s->address = byte;
        s->phase = TP_TOGGLE_MASK;
        break;
    case TP_WRITE_VALUE:
        s->regs[s->address] = byte;
        s->writes[s->address]++;
        break;
    case TP_TOGGLE_MASK:
        s->regs[s->address] ^= byte;
        s->writes[s->address]++;
        break;
    case CMD:
        g_assert_not_reached();
    }
    send_byte(s, ACK);
}

static void command(TPStick *s, uint8_t byte)
{
    PS2State *ps2 = PS2_DEVICE(s->mouse);
    PS2Queue *queue = &ps2->queue;

    if (s->phase != CMD) {
        command_arg(s, byte);
        return;
    }
    if (s->wrap && byte != 0xec && byte != 0xff) {
        send_byte(s, byte);
        return;
    }

    switch (byte) {
    case 0xe1:
        switch (s->id_mode) {
        case ID_OK: {
            const uint8_t data[] = { s->variant_id, s->fw };

            send_data(s, true, sizeof(data), data);
            break;
        }
        case ID_REJECT:
            send_byte(s, RESEND);
            break;
        case ID_TIMEOUT:
            break;
        }
        return;
    case 0xe2:
        if (s->id_mode != ID_OK) {
            send_byte(s, RESEND);
            return;
        }
        s->phase = TP_PREFIX;
        send_byte(s, ACK);
        return;
    case 0xe6:
        s->scale21 = false;
        break;
    case 0xe7:
        s->scale21 = true;
        break;
    case 0xe8:
        s->phase = SET_RESOLUTION;
        break;
    case 0xe9: {
        /* Status orders the button bits as left, middle, right (MSB first). */
        uint8_t buttons = packet_buttons(s);
        const uint8_t data[] = {
            (s->remote ? 0x40 : 0) | (s->enabled ? 0x20 : 0) |
            (s->scale21 ? 0x10 : 0) | ((buttons & 1) << 2) |
            ((buttons & 6) >> 1),
            s->resolution, s->rate,
        };

        s->dx = s->dy = 0;
        send_data(s, true, sizeof(data), data);
        return;
    }
    case 0xea:
        s->remote = false;
        break;
    case 0xeb:
        packet(s, true);
        return;
    case 0xec:
        s->wrap = false;
        break;
    case 0xee:
        s->wrap = true;
        break;
    case 0xf0:
        s->remote = true;
        break;
    case 0xf2: {
        const uint8_t id = MOUSE_ID;

        s->dx = s->dy = 0;
        send_data(s, true, 1, &id);
        return;
    }
    case 0xf3:
        s->phase = SET_RATE;
        break;
    case 0xf4:
        s->enabled = true;
        break;
    case 0xf5:
        s->enabled = false;
        break;
    case 0xf6:
        mouse_defaults(s);
        break;
    case 0xfe:
        if (s->resend_len) {
            queue_data(ps2, s->resend_len, s->resend_data);
        } else {
            send_byte(s, RESEND);
        }
        return;
    case 0xff:
        mouse_defaults(s);
        /* Discard pending aux output before queuing BAT, as in ps2.c. */
        queue->rptr = 0;
        queue->wptr = 0;
        queue->cwptr = -1;
        queue->count = 0;
        reset_reply(s);
        return;
    default:
        send_byte(s, RESEND);
        return;
    }
    s->dx = s->dy = 0;
    send_byte(s, ACK);
}

static int write_hook(PS2MouseState *mouse, int value)
{
    TPStick *s = active_stick;

    if (mouse != s->mouse) {
        return 0;
    }
    command(s, value);
    return 1;
}

static void set_stick(Object *obj, const char *value, Error **errp)
{
    TPStick *s = TPSTICK(obj);
    const char *p;
    int dx, dy, buttons;

    if (qemu_strtoi(value, &p, 10, &dx) || *p != ',' ||
        qemu_strtoi(p + 1, &p, 10, &dy) || *p != ',' ||
        qemu_strtoi(p + 1, NULL, 10, &buttons) ||
        dx < -256 || dx > 255 || dy < -256 || dy > 255 ||
        buttons < 0 || buttons > 7) {
        error_setg(errp, "expected dx,dy,buttons (-256..255,-256..255,0..7)");
        return;
    }
    if (!s->mouse) {
        error_setg(errp, "tpstick: no aux port attached");
        return;
    }

    s->buttons = buttons;
    if (s->remote) {
        /* Keep one polled sample, retaining enough range to flag overflow. */
        s->dx = CLAMP(s->dx + dx, -257, 256);
        s->dy = CLAMP(s->dy + dy, -257, 256);
    } else if (s->enabled && !s->wrap && s->phase == CMD) {
        s->dx = dx;
        s->dy = dy;
        packet(s, false);
    }
}

static void get_reg(Object *obj, Visitor *v, const char *name,
                    void *opaque, Error **errp)
{
    TPStick *s = TPSTICK(obj);
    uint8_t value = s->regs[GPOINTER_TO_UINT(opaque)];

    visit_type_uint8(v, name, &value, errp);
}

static void get_writes(Object *obj, Visitor *v, const char *name,
                       void *opaque, Error **errp)
{
    TPStick *s = TPSTICK(obj);
    uint64_t value = s->writes[GPOINTER_TO_UINT(opaque)];

    visit_type_uint64(v, name, &value, errp);
}

static void tpstick_init(Object *obj)
{
    for (unsigned i = 0; i < 256; i++) {
        g_autofree char *reg = g_strdup_printf("reg-%02x", i);
        g_autofree char *writes = g_strdup_printf("writes-%02x", i);

        object_property_add(obj, reg, "uint8", get_reg, NULL,
                            NULL, GUINT_TO_POINTER(i));
        object_property_add(obj, writes, "uint64", get_writes, NULL,
                            NULL, GUINT_TO_POINTER(i));
    }
    object_property_add_str(obj, "stick", NULL, set_stick);
}

static void tpstick_realize(DeviceState *dev, Error **errp)
{
    static const char *const variants[] = {
        "ibm", "alps", "elan", "nxp", "jyt-syn", "syn", "jyt-ndt",
    };
    static const char *const modes[] = {"none", "reject", "timeout"};
    TPStick *s = TPSTICK(dev);
    const char *variant = s->variant ? s->variant : "ibm";
    const char *idfail = s->idfail ? s->idfail : "none";
    unsigned i;
    Object *i8042;

    if (ps2_mouse_write_hook) {
        error_setg(errp, "tpstick: the PS/2 aux port already has a model");
        return;
    }
    i8042 = object_resolve_path_type("", TYPE_I8042, NULL);
    if (!i8042) {
        error_setg(errp, "tpstick: no unique i8042 aux port to replace");
        return;
    }
    for (i = 0; i < ARRAY_SIZE(variants); i++) {
        if (strcmp(variant, variants[i]) == 0) {
            break;
        }
    }
    if (i == ARRAY_SIZE(variants)) {
        error_setg(errp, "tpstick: unknown variant '%s'", variant);
        return;
    }
    s->variant_id = i + 1;

    for (i = 0; i < ARRAY_SIZE(modes); i++) {
        if (strcmp(idfail, modes[i]) == 0) {
            break;
        }
    }
    if (i == ARRAY_SIZE(modes)) {
        error_setg(errp, "tpstick: unknown idfail mode '%s'", idfail);
        return;
    }
    s->id_mode = i;
    s->mouse = &I8042(i8042)->kbd.ps2mouse;
    power_on(s);
    active_stick = s;
    ps2_mouse_write_hook = write_hook;

    /* This bus-less device is outside the machine reset tree. */
    qemu_register_resettable(OBJECT(dev));
}

static void tpstick_unrealize(DeviceState *dev)
{
    qemu_unregister_resettable(OBJECT(dev));
    ps2_mouse_write_hook = NULL;
    active_stick = NULL;
    TPSTICK(dev)->mouse = NULL;
}

static void tpstick_reset(DeviceState *dev)
{
    TPStick *s = TPSTICK(dev);

    power_on(s);
    s->buttons = 0;
}

static int tpstick_post_load(void *opaque, int version_id)
{
    TPStick *s = opaque;

    if (version_id == 1) {
        s->resend_len = 0;
    }
    if (!valid_rate(s->rate)) {
        if (version_id >= 4) {
            return -EINVAL;
        }
        /* Versions 2 and 3 could resave arbitrary rates from version 1. */
        s->rate = 100;
    }
    if (s->phase > SET_RESOLUTION_RETRY ||
        (version_id < 4 && s->phase == SET_RESOLUTION_RETRY) ||
        (version_id == 1 && s->phase == SET_RATE_RETRY) ||
        s->resolution > 3 || s->buttons > 7 ||
        s->resend_len > (version_id == 3 ? 4 : 3) ||
        (s->id_mode != ID_OK &&
         s->phase >= TP_PREFIX && s->phase <= TP_TOGGLE_MASK) ||
        (s->wrap && s->phase != CMD) ||
        (s->phase == TP_TOGGLE_MASK &&
         (s->address < 0x20 || s->address > 0x2e)) ||
        s->dx < -257 || s->dx > 256 || s->dy < -257 || s->dy > 256) {
        return -EINVAL;
    }
    /*
     * Version 3 cached the ACK with each data reply. The only stream
     * packet that starts with FA has two negative overflows (FA 00 00).
     */
    if (version_id == 3 && s->resend_len > 1 && s->resend_data[0] == ACK &&
        (s->resend_len != 3 || s->resend_data[1] || s->resend_data[2])) {
        s->resend_len--;
        memmove(s->resend_data, s->resend_data + 1, s->resend_len);
    }
    return s->resend_len > 3 ? -EINVAL : 0;
}

static const VMStateDescription vmstate_tpstick = {
    .name = "tpstick",
    .version_id = 4,
    .minimum_version_id = 1,
    .post_load = tpstick_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8_EQUAL(variant_id, TPStick),
        VMSTATE_UINT8_EQUAL(fw, TPStick),
        VMSTATE_UINT8_EQUAL(id_mode, TPStick),
        VMSTATE_UINT8_ARRAY(regs, TPStick, 256),
        VMSTATE_UINT64_ARRAY(writes, TPStick, 256),
        VMSTATE_UINT8(phase, TPStick),
        VMSTATE_UINT8(address, TPStick),
        VMSTATE_BOOL(enabled, TPStick),
        VMSTATE_BOOL(remote, TPStick),
        VMSTATE_BOOL(scale21, TPStick),
        VMSTATE_BOOL(wrap, TPStick),
        VMSTATE_UINT8(rate, TPStick),
        VMSTATE_UINT8(resolution, TPStick),
        VMSTATE_UINT8(buttons, TPStick),
        VMSTATE_INT32(dx, TPStick),
        VMSTATE_INT32(dy, TPStick),
        VMSTATE_UINT8_V(resend_len, TPStick, 2),
        /* Only version 3 used the fourth byte for replay. */
        VMSTATE_SUB_ARRAY(resend_data, TPStick, 0, 3, 2, vmstate_info_uint8,
                          uint8_t),
        VMSTATE_UINT8_V(resend_data[3], TPStick, 3),
        VMSTATE_END_OF_LIST()
    },
};

static const Property tpstick_props[] = {
    DEFINE_PROP_STRING("variant", TPStick, variant),
    DEFINE_PROP_UINT8("fw", TPStick, fw, 0x0e),
    DEFINE_PROP_STRING("idfail", TPStick, idfail),
};

static void tpstick_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = tpstick_realize;
    dc->unrealize = tpstick_unrealize;
    device_class_set_legacy_reset(dc, tpstick_reset);
    dc->desc = "PS/2 TrackPoint on the i8042 aux port";
    dc->hotpluggable = false;
    dc->vmsd = &vmstate_tpstick;
    device_class_set_props(dc, tpstick_props);
    set_bit(DEVICE_CATEGORY_INPUT, dc->categories);
}

static const TypeInfo tpstick_info = {
    .name = TYPE_TPSTICK,
    .parent = TYPE_DEVICE,
    .instance_size = sizeof(TPStick),
    .instance_init = tpstick_init,
    .class_init = tpstick_class_init,
};

static void tpstick_register_types(void)
{
    type_register_static(&tpstick_info);
}

type_init(tpstick_register_types)
