/*
 * alpspad_core.h - PS/2 ALPS v2 device model shared by QEMU and the host test.
 * Reports, model data and packet fields from Linux drivers/input/mouse/alps.c
 * (GPL-2.0): alps_model_data, alps_hw_init_v1_v2, alps_process_packet_v1_v2
 * and alps_handle_interleaved_ps2. The model implements those wire rules.
 * Licensed under the GNU GPL version 2.
 */
#ifndef ALPSPAD_CORE_H
#define ALPSPAD_CORE_H

#include <string.h>

#define CORE_PASS         0x01
#define CORE_DUALPOINT    0x02
#define CORE_FW_BK_1      0x04
#define CORE_FW_BK_2      0x08
#define CORE_WHEEL        0x10
#define CORE_FOUR_BUTTONS 0x20
#define CORE_INTERLEAVED  0x40

typedef struct {
    unsigned long e7;
    unsigned char version, byte0, mask0, flags;
} AlpsModel;

static const AlpsModel core_models[] = {
    { 0x6303C8, 2, 0xF8, 0xF8, CORE_PASS | CORE_DUALPOINT }, /* Latitude D800 */
    { 0x20020E, 2, 0xF8, 0xF8, CORE_PASS | CORE_DUALPOINT },
    { 0x22020A, 2, 0xF8, 0xF8, CORE_PASS | CORE_DUALPOINT },
    { 0x220214, 2, 0xFF, 0xFF, CORE_PASS | CORE_DUALPOINT }, /* Latitude D600 */
    { 0x320214, 2, 0xF8, 0xF8, CORE_PASS | CORE_DUALPOINT },
    { 0x33020A, 1, 0x88, 0xF8, 0 },                        /* relative only */
    { 0x520114, 2, 0xFF, 0xFF, CORE_PASS | CORE_DUALPOINT | CORE_INTERLEAVED },
    { 0x53020A, 2, 0xF8, 0xF8, 0 },
    { 0x530214, 2, 0xF8, 0xF8, 0 },
    { 0x6003C8, 2, 0xF8, 0xF8, 0 },
    { 0x620214, 2, 0xCF, 0xCF, CORE_PASS | CORE_DUALPOINT | CORE_INTERLEAVED },
    { 0x63020A, 2, 0xF8, 0xF8, 0 },
    { 0x630214, 2, 0xF8, 0xF8, 0 },
    { 0x630228, 2, 0xF8, 0xF8, CORE_FW_BK_2 },
    { 0x63023C, 2, 0x8F, 0x8F, CORE_WHEEL },
    { 0x630250, 2, 0xEF, 0xEF, CORE_FW_BK_1 },
    { 0x630264, 2, 0xF8, 0xF8, 0 },
    { 0x73000A, 2, 0xF8, 0xF8, CORE_DUALPOINT },
    { 0x730014, 6, 0xFF, 0xFF, CORE_DUALPOINT },           /* relative only */
    { 0x73020A, 2, 0xF8, 0xF8, 0 },
    { 0x730214, 2, 0xF8, 0xF8, CORE_FW_BK_2 },
    { 0x730250, 2, 0xCF, 0xCF, CORE_FOUR_BUTTONS },
    { 0,        0, 0,    0,    0 }                         /* ordinary PS/2 mouse */
};

typedef struct {
    const AlpsModel *model;
    int pass_bytes;
    unsigned char fifo[64];
    unsigned int head, count;
    int absolute, enabled, remote, glidepad, tapping;
    int arg, tap_arg, last, repeat, info, scale, resolution, rate;
    int x, y, z, buttons, wheel, dirty;
    int prev_x, prev_y, sent_buttons;
    int down_x, down_y, touch_frames, gesture, tap_possible;
} AlpsCore;

static const AlpsModel *core_model(unsigned long e7)
{
    unsigned int i;

    for (i = 0; i < sizeof(core_models) / sizeof(core_models[0]); i++) {
        if (core_models[i].e7 == e7) return &core_models[i];
    }
    return NULL;
}

static int core_clamp(int value, int low, int high)
{
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static void core_put(AlpsCore *c, int byte)
{
    c->fifo[(c->head + c->count) % sizeof(c->fifo)] = (unsigned char)byte;
    c->count++;
}

static int core_read(AlpsCore *c)
{
    int byte;

    if (!c->count) return -1;
    byte = c->fifo[c->head];
    c->head = (c->head + 1) % sizeof(c->fifo);
    c->count--;
    return byte;
}

static void core_defaults(AlpsCore *c)
{
    c->absolute = c->enabled = c->remote = c->glidepad = 0;
    c->tapping = 1;
    c->arg = c->tap_arg = c->last = c->repeat = c->info = c->scale = 0;
    c->resolution = 2;
    c->rate = 100;
    c->prev_x = c->x;
    c->prev_y = c->y;
    c->sent_buttons = 0;
    c->tap_possible = c->gesture = c->wheel = 0;
    c->dirty = 1;
}

static void core_init(AlpsCore *c, const AlpsModel *model, int pass_bytes)
{
    memset(c, 0, sizeof(*c));
    c->model = model;
    c->pass_bytes = pass_bytes;
    core_defaults(c);
}

static void core_relative(AlpsCore *c, int dx, int dy, int buttons)
{
    /* Input y grows down the pad. A PS/2 count grows up. */
    dy = -dy;
    core_put(c, 8 | (buttons & 7) | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0));
    core_put(c, dx);
    core_put(c, dy);
}

static void core_absolute(AlpsCore *c, int x, int y, int z, int buttons,
                          int gesture, int wheel, int embedded, int dx, int dy)
{
    int head = c->model->byte0;
    int xhi = ((x >> 4) & 0x78) | gesture;
    int yhi = ((y >> 3) & 0x70) | 8 | (buttons & 7);
    int flags = c->model->flags;

    if (z && (z != 127 || !(flags & CORE_DUALPOINT))) xhi |= 2;
    if (flags & CORE_FW_BK_1) {
        if (buttons & 8) head |= 0x10;
        if (buttons & 16) xhi |= 4;
    }
    if (flags & CORE_FW_BK_2) {
        if (buttons & (4 | 8)) yhi |= 4;
        if (buttons & (4 | 16)) xhi |= 4;
    }
    if (flags & CORE_WHEEL) {
        wheel = core_clamp(wheel, -7, 8);
        if (wheel > 0) {
            xhi |= 4;
            wheel -= 8;
        }
        head |= -wheel << 4;
    }
    /* Directional keys 1/2/3/4 use b=8/16/32/64 on four-button models.
       Key 3 shares the middle bit; the driver ignores the extra directions. */
    if (flags & CORE_FOUR_BUTTONS) {
        if (buttons & 8) xhi |= 4;
        if (buttons & 16) head |= 0x10;
        if (buttons & 32) yhi |= 4;
        if (buttons & 64) head |= 0x20;
    }
    core_put(c, head);
    core_put(c, x & 0x7F);
    core_put(c, xhi);
    if (embedded) {
        /* Low nibble F marks embedded motion. Its button bits carry no state. */
        core_relative(c, dx, dy, 7);
    }
    core_put(c, yhi);
    core_put(c, y & 0x7F);
    core_put(c, z);
}

static void core_touch(AlpsCore *c, int x, int y, int z, int buttons, int wheel)
{
    int mx, my;

    x = core_clamp(x, 0, 1023);
    y = core_clamp(y, 0, 767);
    z = core_clamp(z, 0, (c->model->flags & CORE_DUALPOINT) ? 126 : 127);
    if (z && !c->z) {
        c->prev_x = c->down_x = x;
        c->prev_y = c->down_y = y;
        c->touch_frames = 0;
        c->tap_possible = 1;
    }
    if (z) {
        mx = x - c->down_x;
        my = y - c->down_y;
        if (mx < -20 || mx > 20 || my < -20 || my > 20 || buttons) c->tap_possible = 0;
    } else if (c->z) {
        c->gesture = c->tapping && c->tap_possible && c->touch_frames < 7 && !buttons;
    }
    c->x = x;
    c->y = y;
    c->z = z;
    c->buttons = buttons;
    c->wheel = wheel;
    c->dirty = 1;
}

static void core_packet(AlpsCore *c, int poll)
{
    int dx, dy;

    if (c->absolute) {
        if (!poll && !c->z && !c->dirty) return;
        core_absolute(c, c->x, c->y, c->z, c->buttons, c->gesture, c->wheel, 0, 0, 0);
        c->sent_buttons = c->buttons & 7;
        c->dirty = c->gesture;  /* follow a hardware gesture with a clean release */
        c->gesture = c->wheel = 0;
        if (c->z && c->touch_frames < 7) c->touch_frames++;
    } else {
        dx = c->z ? core_clamp(c->x - c->prev_x, -255, 255) : 0;
        dy = c->z ? core_clamp(c->y - c->prev_y, -255, 255) : 0;
        if (poll || dx || dy || (c->buttons & 7) != c->sent_buttons) {
            core_relative(c, dx, dy, c->buttons);
            c->prev_x += dx;
            c->prev_y += dy;
            c->sent_buttons = c->buttons & 7;
        }
    }
}

static void core_sample(AlpsCore *c)
{
    if (c->enabled && !c->remote && !c->count) core_packet(c, 0);
}

/* One stick event. Embedded motion keeps the previously reported buttons.
   A button transition or motion without a finger uses a complete PS/2 frame. */
static int core_stick(AlpsCore *c, int dx, int dy, int buttons)
{
    if (!c->enabled || c->remote || c->glidepad) return 0;
    if (c->absolute && !(c->model->flags & CORE_DUALPOINT)) return 0;
    if (c->count + 9 > sizeof(c->fifo)) return 0;
    buttons &= 7;
    if (!c->absolute || (c->model->flags & CORE_INTERLEAVED)) {
        dx = core_clamp(dx, -255, 255);
        dy = core_clamp(dy, -255, 255);
        if (c->absolute && c->z && buttons == c->sent_buttons) {
            core_absolute(c, c->x, c->y, c->z, c->buttons, 0, 0, 1, dx, dy);
        } else {
            core_relative(c, dx, dy, buttons);
        }
    } else {
        dx = core_clamp(dx, -384, 383);
        dy = core_clamp(dy, -255, 256);
        core_absolute(c, dx < 0 ? dx + 768 : dx, dy > 0 ? 512 - dy : -dy,
                      127, buttons, 0, 0, 0, 0, 0);
    }
    c->sent_buttons = buttons;
    /* Subsequent pad frames carry the same left, right and middle state. */
    c->buttons = (c->buttons & ~7) | buttons;
    return 1;
}

static void core_status(AlpsCore *c, int last, int repeat)
{
    unsigned long report;

    if (c->model->version && repeat == 3 && last == 0xE7) {
        report = c->model->e7;
    } else if (c->model->version && repeat == 3 && last == 0xEC) {
        report = 0x880790;               /* placeholder EC report, E7 selects the model */
    } else if (c->model->version && repeat == 3 && last == 0xE6) {
        report = 0x00000A;
    } else {
        report = ((unsigned long)((c->remote ? 0x40 : 0) |
                                  (c->enabled ? 0x20 : 0) |
                                  (c->scale ? 0x10 : 0)) << 16) |
                 ((unsigned long)c->resolution << 8) | c->rate;
    }
    core_put(c, (int)(report >> 16));
    core_put(c, (int)(report >> 8));
    core_put(c, (int)report);
}

static void core_write(AlpsCore *c, int byte)
{
    int last = c->last, repeat = c->repeat;
    int v2_pad = c->model->version == 2 && (!(c->model->flags & CORE_PASS) || c->glidepad);

    /* Host commands interrupt any packet waiting to go out. */
    c->head = c->count = 0;
    core_put(c, 0xFA);
    if (c->arg) {
        if (c->arg == 0xE8) c->resolution = byte & 3;
        if (c->arg == 0xF3) c->rate = byte;
        if (c->tap_arg) {
            if (c->arg == 0xE8 && byte == 0) c->tapping = 0;
            if (c->arg == 0xF3 && byte == 10) c->tapping = 1;
            c->gesture = 0;
        }
        c->arg = c->tap_arg = 0;
        return;
    }

    c->last = byte;
    c->repeat = last == byte ? (repeat < 5 ? repeat + 1 : repeat) : 1;
    if (byte != 0xF5 && byte != 0xE8 && byte != 0xF3) c->info = 0;
    switch (byte) {
    case 0xE6: c->scale = 0; break;
    case 0xE7: c->scale = 1; break;
    case 0xE8: case 0xF3:
        c->arg = byte;
        c->tap_arg = v2_pad && c->info && last == 0xF5 && repeat == 2;
        c->info = c->last = c->repeat = 0;
        break;
    case 0xE9:
        core_status(c, last, repeat);
        c->info = 1;
        break;
    case 0xEA: c->remote = 0; break;
    case 0xEB: core_packet(c, 1); break;
    case 0xF0: c->remote = 1; break;
    case 0xF2: core_put(c, 0); break;
    case 0xF4:
        if (v2_pad && last == 0xF5 && repeat == 4) c->absolute = 1;
        c->enabled = c->dirty = 1;
        break;
    case 0xF5:
        c->enabled = 0;
        if (c->model->version == 2 && (c->model->flags & CORE_PASS) &&
            repeat == 3 && (last == 0xE7 || last == 0xE6)) {
            c->glidepad = last == 0xE7;
            if (c->pass_bytes) core_relative(c, 0, 0, 0);
        }
        break;
    case 0xF6: core_defaults(c); break;
    case 0xFF:
        core_defaults(c);
        core_put(c, 0xAA);
        core_put(c, 0);
        break;
    }
}

#endif
