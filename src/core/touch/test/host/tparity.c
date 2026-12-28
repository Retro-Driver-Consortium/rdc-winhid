/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include "../../../../include/touch.h"
#include "ptp.h"
#include "usb.h"

#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))

struct point { int x, y; };
struct sample {
    unsigned n, buttons;
    struct point p[3];
};

static const struct sample move[] = {
    {1, 0, {{20000, 20000}}},
    {1, 0, {{21000, 20500}}},
    {1, 0, {{26000, 23000}}},
    {0, 0, {{0, 0}}}
};
static const struct sample tap[] = {
    {1, 0, {{20000, 20000}}},
    {0, 0, {{0, 0}}}
};
static const struct sample two_tap[] = {
    {2, 0, {{20000, 20000}, {30000, 20000}}},
    {0, 0, {{0, 0}}}
};
static const struct sample scroll[] = {
    {2, 0, {{20000, 20000}, {30000, 20000}}},
    {2, 0, {{25000, 26000}, {35000, 26000}}},
    {2, 0, {{30000, 32000}, {40000, 32000}}},
    {0, 0, {{0, 0}}}
};
static const struct sample button[] = {
    {1, 1, {{20000, 20000}}},
    {0, 1, {{0, 0}}},
    {0, 0, {{0, 0}}}
};
static const struct sample three_tap[] = {
    {3, 0, {{20000, 20000}, {30000, 20000}, {40000, 20000}}},
    {0, 0, {{0, 0}}}
};

/* The first pinch keeps its centroid fixed. The second moves it far enough
 * to scroll if the engine uses centroid travel alone.
 */
static const struct sample pinch[] = {
    {2, 0, {{20000, 20000}, {30000, 20000}}},
    {2, 0, {{14000, 20000}, {36000, 20000}}},
    {2, 0, {{12000, 20000}, {38000, 20000}}},
    {2, 0, {{12000, 20000}, {38000, 20000}}},
    {0, 0, {{0, 0}}}
};
static const struct sample pinch_travel[] = {
    {2, 0, {{20000, 20000}, {30000, 20000}}},
    {2, 0, {{14000, 26000}, {36000, 26000}}},
    {2, 0, {{12000, 32000}, {38000, 32000}}},
    {2, 0, {{12000, 32000}, {38000, 32000}}},
    {0, 0, {{0, 0}}}
};
static const struct sample edge[] = {
    {1, 0, {{63000, 18000}}},
    {1, 0, {{63000, 24000}}},
    {1, 0, {{63000, 30000}}},
    {0, 0, {{0, 0}}}
};
static const struct sample tap_drag[] = {
    {1, 0, {{20000, 20000}}},
    {0, 0, {{0, 0}}},
    {1, 0, {{20000, 20000}}},
    {1, 0, {{26000, 23000}}},
    {1, 0, {{29000, 25000}}},
    {0, 0, {{0, 0}}}
};
static const struct sample double_tap[] = {
    {1, 0, {{20000, 20000}}},
    {0, 0, {{0, 0}}},
    {1, 0, {{20200, 20100}}},
    {1, 0, {{20200, 20100}}},
    {1, 0, {{20200, 20100}}},
    {0, 0, {{0, 0}}}
};
static const struct sample corner_button[] = {
    {1, 0, {{63000, 63000}}},
    {1, 1, {{63000, 63000}}},
    {1, 0, {{63000, 63000}}},
    {0, 0, {{0, 0}}}
};

struct event {
    unsigned ms, buttons, keys, key;
    int absolute, x, y, wheel, pan;
};

struct trace {
    struct event events[32];
    unsigned count;
};

/* Callback baselines include zero-motion and repeated button callbacks. */
#define REL(ms, x, y, b, w, p) {ms, b, 0, 0, 0, x, y, w, p}
#define ABS(ms, b, w, p, mods) {ms, b, mods, 0, 1, 32768, 32768, w, p}

static const struct event move_tw[] = {
    REL(20, 24, 12, 0, 0, 0),
    REL(30, 122, 61, 0, 0, 0)
};
static const struct event move_nt[] = {
    REL(30, 268, 134, 0, 0, 0)
};
static const struct event move_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 12, 3, 0, 0, 0),
    REL(30, 61, 18, 0, 0, 0),
    REL(40, 0, 0, 0, 0, 0)
};
static const struct event tap_tw[] = {
    ABS(20, 1, 0, 0, 0),
    ABS(50, 0, 0, 0, 0)
};
static const struct event tap_nt[] = {
    REL(20, 0, 0, 1, 0, 0),
    REL(20, 0, 0, 1, 0, 0),
    REL(270, 0, 0, 0, 0, 0)
};
static const struct event tap_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 0, 1, 0, 0),
    REL(320, 0, 0, 0, 0, 0)
};
static const struct event two_tap_tw[] = {
    ABS(20, 2, 0, 0, 0),
    ABS(50, 0, 0, 0, 0)
};
static const struct event two_tap_nt[] = {
    REL(20, 0, 0, 2, 0, 0),
    REL(20, 0, 0, 2, 0, 0),
    REL(60, 0, 0, 0, 0, 0)
};
static const struct event two_tap_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 0, 2, 0, 0),
    REL(70, 0, 0, 0, 0, 0)
};
static const struct event scroll_tw[] = {
    ABS(20, 0, 2, -1, 0),
    ABS(30, 0, 2, -2, 0)
};
static const struct event scroll_nt[] = {
    REL(20, 0, 0, 0, -2, 1),
    REL(30, 0, 0, 0, -2, 2)
};
static const struct event scroll_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 0, 0, -2, 3),
    REL(30, 0, 0, 0, -2, 3),
    REL(40, 0, 0, 0, 0, 0)
};
static const struct event button_tw[] = {
    ABS(10, 1, 0, 0, 0),
    ABS(50, 0, 0, 0, 0)
};
static const struct event button_nt[] = {
    REL(10, 0, 0, 1, 0, 0),
    REL(30, 0, 0, 0, 0, 0)
};
static const struct event button_dos[] = {
    REL(10, 0, 0, 1, 0, 0),
    REL(20, 0, 0, 1, 0, 0),
    REL(30, 0, 0, 0, 0, 0)
};
static const struct event three_tap_nt[] = {
    REL(20, 0, 0, 4, 0, 0),
    REL(20, 0, 0, 4, 0, 0),
    REL(60, 0, 0, 0, 0, 0)
};
static const struct event three_tap_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 0, 4, 0, 0),
    REL(70, 0, 0, 0, 0, 0)
};
static const struct event pinch_tw[] = {
    ABS(20, 0, 0, 0, TW_KEY_CTRL),
    ABS(170, 0, 6, 0, TW_KEY_CTRL),
    ABS(350, 0, 0, 0, 0)
};
static const struct event pinch_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(350, 0, 0, 0, 0, 0)
};
static const struct event vertical_scroll_nt[] = {
    REL(20, 0, 0, 0, -2, 0),
    REL(30, 0, 0, 0, -2, 0)
};
static const struct event pinch_travel_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 0, 0, -2, 0),
    REL(30, 0, 0, 0, -2, 0),
    REL(350, 0, 0, 0, 0, 0)
};
static const struct event edge_tw[] = {
    REL(20, 0, 146, 0, 0, 0),
    REL(30, 0, 146, 0, 0, 0)
};
static const struct event edge_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 43, 0, 0, 0),
    REL(30, 0, 44, 0, 0, 0),
    REL(40, 0, 0, 0, 0, 0)
};
static const struct event tap_drag_tw[] = {
    ABS(20, 1, 0, 0, 0),
    REL(40, 146, 73, 1, 0, 0),
    ABS(50, 0, 0, 0, 0),
    REL(50, 73, 49, 0, 0, 0)
};
static const struct event tap_drag_nt[] = {
    REL(20, 0, 0, 1, 0, 0),
    REL(20, 0, 0, 1, 0, 0),
    REL(40, 322, 161, 1, 0, 0),
    REL(50, 161, 107, 1, 0, 0),
    REL(60, 0, 0, 0, 0, 0)
};
static const struct event tap_drag_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 0, 1, 0, 0),
    REL(30, 0, 0, 1, 0, 0),
    REL(40, 73, 21, 1, 0, 0),
    REL(50, 36, 15, 1, 0, 0),
    REL(60, 0, 0, 0, 0, 0)
};
static const struct event double_tap_tw[] = {
    ABS(20, 1, 0, 0, 0),
    ABS(50, 0, 0, 0, 0),
    ABS(60, 1, 0, 0, 0),
    ABS(90, 0, 0, 0, 0)
};
static const struct event double_tap_nt[] = {
    REL(20, 0, 0, 1, 0, 0),
    REL(20, 0, 0, 1, 0, 0),
    REL(60, 0, 0, 0, 0, 0),
    REL(60, 0, 0, 1, 0, 0),
    REL(100, 0, 0, 0, 0, 0)
};
static const struct event double_tap_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 0, 1, 0, 0),
    REL(30, 0, 0, 1, 0, 0),
    REL(60, 0, 0, 0, 0, 0),
    REL(60, 0, 0, 1, 0, 0),
    REL(110, 0, 0, 0, 0, 0)
};
static const struct event corner_button_tw[] = {
    ABS(20, 1, 0, 0, 0),
    ABS(30, 0, 0, 0, 0)
};
static const struct event corner_button_nt[] = {
    REL(20, 0, 0, 2, 0, 0),
    REL(30, 0, 0, 0, 0, 0)
};
static const struct event corner_button_dos[] = {
    REL(10, 0, 0, 0, 0, 0),
    REL(20, 0, 0, 2, 0, 0),
    REL(30, 0, 0, 0, 0, 0),
    REL(40, 0, 0, 0, 0, 0)
};
static const struct event rotate_tw[] = {
    REL(20, -12, 24, 0, 0, 0),
    REL(30, -61, 122, 0, 0, 0)
};
static const struct event swap_tw[] = {
    REL(20, 12, 24, 0, 0, 0),
    REL(30, 61, 122, 0, 0, 0)
};
static const struct event invert_x_tw[] = {
    REL(20, -24, 12, 0, 0, 0),
    REL(30, -122, 61, 0, 0, 0)
};
static const struct event invert_y_tw[] = {
    REL(20, 24, -12, 0, 0, 0),
    REL(30, 122, -61, 0, 0, 0)
};

struct expected_trace {
    const struct event *events;
    unsigned count;
};

#define EVENTS(a) {a, ARRAY_COUNT(a)}
#define NO_EVENTS {NULL, 0}

static const struct fixture {
    const char *name;
    const struct sample *samples;
    unsigned count, nt_flags, low_confidence, hold_frames;
    const char *setting;
    long value;
    struct expected_trace expected[3];
} fixtures[] = {
    {"one-finger move", move, ARRAY_COUNT(move), 0, 0, 0, NULL, 0,
        {EVENTS(move_tw), EVENTS(move_nt), EVENTS(move_dos)}},
    {"tap", tap, ARRAY_COUNT(tap), 0, 0, 0, NULL, 0,
        {EVENTS(tap_tw), EVENTS(tap_nt), EVENTS(tap_dos)}},
    {"two-finger tap", two_tap, ARRAY_COUNT(two_tap), 0, 0, 0, NULL, 0,
        {EVENTS(two_tap_tw), EVENTS(two_tap_nt), EVENTS(two_tap_dos)}},
    {"two-finger scroll", scroll, ARRAY_COUNT(scroll), 0, 0, 0, NULL, 0,
        {EVENTS(scroll_tw), EVENTS(scroll_nt), EVENTS(scroll_dos)}},
    {"button press on touchdown", button, ARRAY_COUNT(button), 0, 0, 0, NULL, 0,
        {EVENTS(button_tw), EVENTS(button_nt), EVENTS(button_dos)}},
    {"three-contact tap", three_tap, ARRAY_COUNT(three_tap), 0, 0, 0, NULL, 0,
        {EVENTS(two_tap_tw), EVENTS(three_tap_nt), EVENTS(three_tap_dos)}},
    {"pinch", pinch, ARRAY_COUNT(pinch), 0, 0, 30, NULL, 0,
        {EVENTS(pinch_tw), NO_EVENTS, EVENTS(pinch_dos)}},
    {"scroll gating during pinch", pinch_travel, ARRAY_COUNT(pinch_travel), 0, 0, 30, NULL, 0,
        {EVENTS(pinch_tw), EVENTS(vertical_scroll_nt), EVENTS(pinch_travel_dos)}},
    {"right-edge scroll", edge, ARRAY_COUNT(edge), PTP_PAD_ONEFINGER, 0, 0, NULL, 0,
        {EVENTS(edge_tw), EVENTS(vertical_scroll_nt), EVENTS(edge_dos)}},
    {"tap and drag", tap_drag, ARRAY_COUNT(tap_drag), 0, 0, 0, NULL, 0,
        {EVENTS(tap_drag_tw), EVENTS(tap_drag_nt), EVENTS(tap_drag_dos)}},
    {"double tap", double_tap, ARRAY_COUNT(double_tap), 0, 0, 0, NULL, 0,
        {EVENTS(double_tap_tw), EVENTS(double_tap_nt), EVENTS(double_tap_dos)}},
    {"ClickPad bottom-right press", corner_button, ARRAY_COUNT(corner_button), 0, 0, 0, NULL, 0,
        {EVENTS(corner_button_tw), EVENTS(corner_button_nt), EVENTS(corner_button_dos)}},
    {"low-confidence palm", tap, ARRAY_COUNT(tap), 0, 1, 0, NULL, 0,
        {EVENTS(tap_tw), NO_EVENTS, NO_EVENTS}},
    {"rotate 90 degrees", move, ARRAY_COUNT(move), 0, 0, 0, "Rotation", 90,
        {EVENTS(rotate_tw), EVENTS(move_nt), EVENTS(move_dos)}},
    {"swap axes", move, ARRAY_COUNT(move), 0, 0, 0, "SwapXY", 1,
        {EVENTS(swap_tw), EVENTS(move_nt), EVENTS(move_dos)}},
    {"invert X", move, ARRAY_COUNT(move), 0, 0, 0, "InvertX", 1,
        {EVENTS(invert_x_tw), EVENTS(move_nt), EVENTS(move_dos)}},
    {"invert Y", move, ARRAY_COUNT(move), 0, 0, 0, "InvertY", 1,
        {EVENTS(invert_y_tw), EVENTS(move_nt), EVENTS(move_dos)}},
};

extern unsigned int parity_now;
static struct trace dos_trace;

static void append(struct trace *trace, unsigned buttons, int absolute,
                   int x, int y, int wheel, int pan, unsigned keys, unsigned key)
{
    struct event *e;

    if (trace->count == ARRAY_COUNT(trace->events)) {
        fputs("pad parity: too many events\n", stderr);
        exit(1);
    }
    e = &trace->events[trace->count++];
    e->ms = parity_now;
    e->buttons = buttons;
    e->absolute = absolute;
    e->x = x;
    e->y = y;
    e->wheel = wheel;
    e->pan = pan;
    e->keys = keys;
    e->key = key;
}

static void touch_out(void *ctx, const TOUCH_OUTPUT *out)
{
    int absolute = (out->flags & TW_OUT_ABS) != 0;

    append(ctx, out->buttons, absolute, absolute ? (int)out->x : out->dx,
           absolute ? (int)out->y : out->dy, out->wheel, out->hwheel,
           out->keys, out->key);
}

static void nt_out(void *ctx, UCHAR b, LONG dx, LONG dy, SHORT wheel, SHORT pan)
{
    append(ctx, b, 0, dx, dy, wheel, pan, 0, 0);
}

static void dos_out(int dx, int dy, int wheel, int pan, int b)
{
    append(&dos_trace, b, 0, dx, dy, wheel, pan, 0, 0);
}

static void feed(const struct sample *s, unsigned low_confidence,
                 TOUCH_STATE *touch, PTP_STATE *nt, struct ptp *dos)
{
    TOUCH_FRAME frame = {0};
    PTP_TOUCH nt_contacts[3];
    struct ptp_contact dos_contacts[3];
    unsigned i;

    frame.app = TW_APP_TOUCHPAD;
    frame.n = (tw_u8)s->n;
    frame.buttons = (tw_u8)s->buttons;
    for (i = 0; i < s->n; i++) {
        frame.c[i].id = (tw_u16)(i + 1);
        frame.c[i].flags = TW_CF_TIP | TW_CF_RANGE;
        if (low_confidence)
            frame.c[i].flags |= TW_CF_NOCONF;
        frame.c[i].x = (tw_u16)s->p[i].x;
        frame.c[i].y = (tw_u16)s->p[i].y;
        nt_contacts[i].Id = i + 1;
        nt_contacts[i].X = s->p[i].x;
        nt_contacts[i].Y = s->p[i].y;
        dos_contacts[i].id = (u8)(i + 1);
        dos_contacts[i].x = s->p[i].x;
        dos_contacts[i].y = s->p[i].y;
    }
    TouchFrame(touch, &frame, parity_now);
    /* Neither PTP contact interface can represent low confidence. */
    if (!low_confidence) {
        PtpFrame(nt, nt_contacts, s->n, frame.buttons);
        ptp_contacts(dos, dos_contacts, s->n, frame.buttons);
    }
}

static int same_event(const struct event *a, const struct event *b)
{
    return a->ms == b->ms && a->buttons == b->buttons && a->absolute == b->absolute &&
           a->x == b->x && a->y == b->y && a->wheel == b->wheel && a->pan == b->pan &&
           a->keys == b->keys && a->key == b->key;
}

struct totals {
    int dx, dy, wheel, pan;
    unsigned pressed, released, buttons, keys;
};

static struct totals sum(const struct event *events, unsigned count)
{
    struct totals t = {0};
    unsigned i;

    for (i = 0; i < count; i++) {
        const struct event *e = &events[i];

        if (!e->absolute) {
            t.dx += e->x;
            t.dy += e->y;
        }
        t.wheel += e->wheel;
        t.pan += e->pan;
        t.pressed |= e->buttons;
        if (t.buttons && !e->buttons)
            t.released = e->ms;
        t.buttons = e->buttons;
        t.keys = e->keys;
    }
    return t;
}

static int check_trace(const char *name, const struct trace *actual,
                       const struct expected_trace *expected)
{
    struct totals a = sum(actual->events, actual->count);
    struct totals e = sum(expected->events, expected->count);
    unsigned i;
    int failed = 0;

    if (actual->count != expected->count) {
        printf("  FAIL %s: expected %u callbacks, got %u\n",
               name, expected->count, actual->count);
        failed = 1;
    }
    for (i = 0; i < actual->count && i < expected->count; i++) {
        if (!same_event(&actual->events[i], &expected->events[i])) {
            printf("  FAIL %s: callback %u differs from expected event at %ums\n",
                   name, i + 1, expected->events[i].ms);
            failed = 1;
        }
    }
    if (a.buttons || a.keys || a.dx != e.dx || a.dy != e.dy ||
        a.wheel != e.wheel || a.pan != e.pan || a.pressed != e.pressed ||
        a.released != e.released) {
        printf("  FAIL %s: expected totals dx %d dy %d wheel %d pan %d buttons %u release %ums and no held buttons or modifiers\n",
               name, e.dx, e.dy, e.wheel, e.pan, e.pressed, e.released);
        failed = 1;
    }
    return failed;
}

static void print_trace(const char *name, const struct trace *trace)
{
    unsigned i;

    printf("  %s:", name);
    for (i = 0; i < trace->count; i++) {
        const struct event *e = &trace->events[i];

        printf(" %ums %s(%d,%d) b%u w%d p%d", e->ms,
               e->absolute ? "abs" : "rel", e->x, e->y, e->buttons, e->wheel, e->pan);
        if (e->keys || e->key)
            printf(" modifiers%u key%u", e->keys, e->key);
    }
    putchar('\n');
}

static void tick(TOUCH_STATE *touch, PTP_STATE *nt)
{
    parity_now += 10;
    TouchTick(touch, parity_now);
    PtpTick(nt, NULL);
    ptp_tick();
}

static int run(const struct fixture *f)
{
    TOUCH_STATE touch;
    struct tw_config config;
    PTP_STATE nt;
    struct ptp *dos;
    struct trace tw_trace, nt_trace;
    unsigned i, j;
    int failed;

    tw_trace.count = nt_trace.count = dos_trace.count = 0;
    tw_config_default(&config);
    if (f->setting && !tw_config_set(&config, f->setting, f->value)) {
        fprintf(stderr, "pad parity: invalid setting %s\n", f->setting);
        exit(1);
    }
    TouchInit(&touch, &config, touch_out, NULL, &tw_trace);
    PtpInitPad(&nt, 0, 65535, 0, 65535, PTP_PAD_CLICKPAD | f->nt_flags, nt_out, &nt_trace);
    dos = ptp_new_abs(0, 65535, 0, 65535, 100000, 60000, dos_out);
    if (!dos) {
        fputs("pad parity: cannot initialize DOS and 9x PTP\n", stderr);
        exit(1);
    }
    parity_now = 0;
    for (i = 0; i < f->count; i++) {
        if (i == f->count - 1) {
            /* Hold the pinch through Ctrl settle and past the tap deadline. */
            for (j = 0; j < f->hold_frames; j++)
                tick(&touch, &nt);
        }
        parity_now += 10;
        feed(&f->samples[i], f->low_confidence, &touch, &nt, dos);
    }
    for (i = 0; i < 40; i++)
        tick(&touch, &nt);
    ptp_free(dos);

    puts(f->name);
    print_trace("TOUCHWIN", &tw_trace);
    print_trace("NT PTP", &nt_trace);
    print_trace("DOS and 9x PTP", &dos_trace);
    failed = check_trace("TOUCHWIN", &tw_trace, &f->expected[0]);
    failed |= check_trace("NT PTP", &nt_trace, &f->expected[1]);
    failed |= check_trace("DOS and 9x PTP", &dos_trace, &f->expected[2]);
    return failed;
}

/* A device reset during a short still touch: the DOS and 9x engine forgets
   the touch without a tap. */
static int reset_no_tap(void)
{
    struct ptp *dos = ptp_new_abs(0, 65535, 0, 65535, 100000, 60000, dos_out);
    struct ptp_contact c[1], none[1];
    unsigned i, pressed = 0;

    if (!dos) return 1;
    dos_trace.count = 0;
    parity_now = 1000;
    c[0].id = 1;
    c[0].x = 30000;
    c[0].y = 30000;
    ptp_contacts(dos, c, 1, 0);
    parity_now += 10;
    ptp_reset(dos);
    for (i = 0; i < 40; i++) {
        parity_now += 10;
        ptp_tick();
    }
    for (i = 0; i < dos_trace.count; i++)
        if (dos_trace.events[i].buttons) pressed = 1;
    /* a new touch after the reset starts no tap-and-drag */
    ptp_contacts(dos, c, 1, 0);
    parity_now += 10;
    ptp_contacts(dos, c, 1, 0);
    for (i = 0; i < dos_trace.count; i++)
        if (dos_trace.events[i].buttons) pressed = 1;
    ptp_contacts(dos, none, 0, 0);
    for (i = 0; i < 40; i++) {
        parity_now += 10;
        ptp_tick();
    }
    ptp_free(dos);
    printf("%s: pad reset forgets a still touch without a tap\n", pressed ? "FAIL" : "PASS");
    return pressed != 0;
}

/* A tap-and-drag can share its left button with a physical press. Recovery
   must clear the synthetic drag without interrupting the physical hold. */
static int reset_held_drag(void)
{
    struct ptp *dos = ptp_new_abs(0, 65535, 0, 65535, 100000, 60000, dos_out);
    struct ptp_contact c = {1, 30000, 30000};
    unsigned i, level = 1, edges = 0;
    int failed;

    if (!dos) return 1;
    dos_trace.count = 0;
    parity_now = 1000;
    ptp_contacts(dos, &c, 1, 0);
    parity_now += 10;
    ptp_contacts(dos, NULL, 0, 0);
    parity_now += 10;
    ptp_contacts(dos, &c, 1, 1);
    c.x += 4000;
    ptp_contacts(dos, &c, 1, 1);
    failed = !dos_trace.count || dos_trace.events[dos_trace.count - 1].buttons != 1 ||
             !dos_trace.events[dos_trace.count - 1].x;
    dos_trace.count = 0;
    ptp_reset_touch(dos);
    ptp_contacts(dos, NULL, 0, 1);
    for (i = 0; i < dos_trace.count; i++)
        failed |= dos_trace.events[i].buttons != 1;

    ptp_contacts(dos, NULL, 0, 0);
    parity_now += 400;
    ptp_tick();
    for (i = 0; i < dos_trace.count; i++) {
        if (dos_trace.events[i].buttons != level) {
            level = dos_trace.events[i].buttons;
            edges++;
        }
    }
    failed |= edges != 1 || level != 0;
    ptp_free(dos);
    printf("%s: pad recovery clears tap-and-drag through a physical hold and release\n",
           failed ? "FAIL" : "PASS");
    return failed;
}

int main(void)
{
    unsigned i;
    int failed = 0;

    for (i = 0; i < ARRAY_COUNT(fixtures); i++)
        failed += run(&fixtures[i]);
    failed += reset_no_tap();
    failed += reset_held_drag();
    printf("pad parity: %u fixtures compared across 3 engines, %d failed\n", i, failed);
    return failed != 0;
}
