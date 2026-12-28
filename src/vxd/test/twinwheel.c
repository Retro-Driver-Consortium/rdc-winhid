/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include "wheelroute.h"

#define CHECK(expr) do { if (!(expr)) { \
    printf("FAIL line %d: %s\n", __LINE__, #expr); \
    return 1; \
} } while (0)

struct mouse_event {
    unsigned short flags, x, y;
};

extern int __cdecl capture_mouse_events(unsigned status, unsigned x, unsigned y,
                                        struct mouse_event *trace);

extern unsigned __cdecl capture_pointer_level(unsigned packet);
extern unsigned __cdecl capture_delivery(int x, unsigned buttons, int wheel,
                                          int tilt, unsigned flags);
extern void __cdecl capture_setup(unsigned autoscroll);
extern unsigned __cdecl capture_drops(void);
extern unsigned __cdecl capture_reported_drops(void);
extern void __cdecl capture_set_busy(void);
extern unsigned __cdecl capture_head(void);
extern void __cdecl capture_disable(void);
extern void __cdecl capture_window(unsigned window);
extern unsigned __cdecl capture_dos_restart(unsigned active, unsigned opcode,
                                            unsigned pmode, unsigned version,
                                            unsigned vxd);

enum {
    RAISED = 0x100, GATED = 5,
    WHEEL = 0x7d3, TILT, MIDDLE, AUTOSCROLL,
    MOUSE_EVENT = 0x1000, KEY_EVENT
};

static struct {
    unsigned type, param;
} notices[4 * 70 + 10];
static unsigned notice_count, nest, nested_pending, nested_gated_pending;
static unsigned nest_at_unregister, unregister_pending;

void __cdecl capture_notice(unsigned type, unsigned param)
{
    if (notice_count < sizeof(notices) / sizeof(notices[0])) {
        notices[notice_count].type = type;
        notices[notice_count].param = param;
    }
    ++notice_count;
    if (nest && type == AUTOSCROLL) {
        nest = 0;
        nested_pending = capture_delivery(0, 0x10, 99, 0, RAISED);
        nested_gated_pending = capture_delivery(0, 0, 0, 0, GATED);
    }
}

void __cdecl capture_unregister(void)
{
    if (nest_at_unregister) {
        nest_at_unregister = 0;
        unregister_pending = capture_delivery(0, 4, 50, 0, RAISED);
    }
}

static int notice(unsigned index, unsigned type, unsigned param)
{
    return index < notice_count &&
           index < sizeof(notices) / sizeof(notices[0]) &&
           notices[index].type == type && notices[index].param == param;
}

static int chord(unsigned index, unsigned key)
{
    return notice(index, KEY_EVENT, 0x12) &&
           notice(index + 1, KEY_EVENT, key) &&
           notice(index + 2, KEY_EVENT, key | 0x8000) &&
           notice(index + 3, KEY_EVENT, 0x8012);
}

static int notification_order(void)
{
    unsigned pending;
    capture_setup(1);
    pending = capture_delivery(0, 1, -32768, 0, RAISED);
    CHECK(notice_count == 0 && pending == 2);
    CHECK(capture_delivery(1, 4 | 8, 300, -500, RAISED) == 6);
    CHECK(capture_delivery(0, 0, 0, 0, RAISED) == 7);
    CHECK(notice_count == 1 && notice(0, MOUSE_EVENT, 1));

    nest = 1;
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(!nest && nested_pending == 8 && nested_gated_pending == 8);
    CHECK(notice_count == 16);
    CHECK(notice(1, AUTOSCROLL, 0) && notice(2, WHEEL, 0x8000));
    CHECK(notice(3, MIDDLE, 1) && chord(4, 0x25));
    CHECK(notice(8, WHEEL, 300) && notice(9, TILT, 0xfe0c));
    CHECK(notice(10, MIDDLE, 0) && chord(11, 0x27) && notice(15, WHEEL, 99));

    notice_count = 0;
    capture_setup(0);
    CHECK(capture_delivery(1, 4 | 8, -5, 7, 0) == 0);
    CHECK(notice_count == 8 && notice(0, MOUSE_EVENT, 1));
    CHECK(notice(1, MIDDLE, 1) && chord(2, 0x25));
    CHECK(notice(6, WHEEL, 0xfffb) && notice(7, TILT, 7));
    puts("Win16 raised and gated notice order, nested delivery and legacy delivery PASS");
    return 0;
}

/* The events wheel_route() makes for one notification: native deltas in
   order, or scroll steps. */
static long route_deltas[200];
static int route_steps[200];
static unsigned route_native, route_scroll;

static void capture_native(long delta)
{
    if (route_native < 200) route_deltas[route_native] = delta;
    route_native++;
}

static void capture_scroll(int step)
{
    if (route_scroll < 200) route_steps[route_scroll] = step;
    route_scroll++;
}

static void route(int notches, int native, int invert)
{
    route_native = route_scroll = 0;
    wheel_route(notches, native, invert, capture_native, capture_scroll);
}

/* Native: every event but the last is full, each delta a multiple of the
   detent, the sum is the notification. */
static int native_whole(int notches, int invert)
{
    long sum = 0;
    unsigned i;

    if (route_scroll || route_native > 200) return 0;
    for (i = 0; i < route_native; i++) {
        long d = route_deltas[i];
        if (d == 0 || d % PLAT_WHEEL_DELTA != 0) return 0;
        if (i + 1 < route_native && (d < 0 ? -d : d) != PLAT_WHEEL_MAX_NOTCHES * PLAT_WHEEL_DELTA)
            return 0;
        sum += d;
    }
    return sum == (invert ? -(long)notches : (long)notches) * PLAT_WHEEL_DELTA;
}

static int wheel_routes(void)
{
    static const int held[] = { 1, 1, 38 };     /* a 5 s hold on Windows Me */
    long sent[3];
    unsigned i;

    for (i = 0; i < 3; i++) {
        route(held[i], 1, 0);
        if (route_native != 1 || route_scroll) return 1;
        sent[i] = route_deltas[0];
    }
    if (sent[0] != 120 || sent[1] != 120 || sent[2] != 4560) return 2;
    route(0, 1, 0);
    if (route_native || route_scroll) return 3;
    route(1, 1, 1);
    if (route_native != 1 || route_deltas[0] != -120) return 4;
    route(-38, 1, 1);
    if (route_native != 1 || route_deltas[0] != 4560) return 5;
    route(273, 1, 0);
    if (route_native != 1 || route_deltas[0] != 32760) return 6;
    route(274, 1, 0);
    if (route_native != 2 || route_deltas[0] != 32760 || route_deltas[1] != 120 || !native_whole(274, 0))
        return 7;
    route(-600, 1, 0);
    if (route_native != 3 || route_deltas[0] != -32760 || route_deltas[1] != -32760 ||
        route_deltas[2] != -6480 || !native_whole(-600, 0))
        return 8;
    route(-32768, 1, 1);
    if (route_native != 121 || route_deltas[0] != 32760 || route_deltas[120] != 960 ||
        !native_whole(-32768, 1))
        return 9;
    route(32767, 1, 0);
    if (route_native != 121 || route_deltas[120] != 840 || !native_whole(32767, 0)) return 10;
    /* the other route: one scroll step per detent, in the wheel's direction */
    route(3, 0, 0);
    if (route_native || route_scroll != 3 || route_steps[0] != 1 || route_steps[2] != 1) return 11;
    route(-38, 0, 1);
    if (route_native || route_scroll != 38 || route_steps[0] != -1 || route_steps[37] != -1) return 12;
    return 0;
}

static int wheel_coalescing(void)
{
    unsigned i;
    notice_count = 0;
    capture_setup(0);
    for (i = 0; i < 200; ++i)
        CHECK(capture_delivery(0, 0, 120, 0, RAISED) == 1);
    CHECK(capture_delivery(0, 0x10, 0, 0, RAISED) == 2);
    CHECK(notice_count == 0 && capture_drops() == 0);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(notice_count == 5 && notice(0, WHEEL, 24000) && chord(1, 0x27));

    notice_count = 0;
    capture_setup(0);
    for (i = 0; i < 200; ++i)
        CHECK(capture_delivery(0, 0, 120, 5, RAISED) == 2);
    CHECK(capture_delivery(0, 0x10, 0, 0, RAISED) == 3);
    CHECK(notice_count == 0 && capture_drops() == 0);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(notice_count == 6 && notice(0, WHEEL, 24000) && notice(1, TILT, 1000));
    CHECK(chord(2, 0x27));

    notice_count = 0;
    CHECK(capture_delivery(0, 0, 120, 0, RAISED) == 1);
    CHECK(capture_delivery(0, 0, -120, 0, RAISED) == 0);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(notice_count == 0 && capture_drops() == 0);

    CHECK(capture_delivery(0, 0, 23, 4, RAISED) == 2);
    CHECK(capture_delivery(0, 0, 0, 5, RAISED) == 2);
    CHECK(capture_delivery(0, 0, 6, 7, RAISED) == 2);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(notice_count == 2 && notice(0, WHEEL, 29) && notice(1, TILT, 16));

    notice_count = 0;
    CHECK(capture_delivery(0, 0, 32766, 0, RAISED) == 1);
    CHECK(capture_delivery(0, 0, 1, 0, RAISED) == 1);
    CHECK(capture_delivery(0, 0, 1, 0, RAISED) == 2);
    CHECK(capture_delivery(0, 0, 0, -32766, RAISED) == 3);
    CHECK(capture_delivery(0, 0, 0, -1, RAISED) == 3);
    CHECK(capture_delivery(0, 0, 0, -1, RAISED) == 4);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(notice_count == 4 && notice(0, WHEEL, 32767) && notice(1, WHEEL, 1));
    CHECK(notice(2, TILT, 0x8001) && notice(3, TILT, 0xffff));

    notice_count = 0;
    CHECK(capture_delivery(0, 0, 10, 0, RAISED) == 1);
    capture_window(2);
    CHECK(capture_delivery(0, 0, 20, 0, RAISED) == 2);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(notice_count == 1 && notice(0, WHEEL, 20));
    capture_window(1);
    puts("Win16 wheel and tilt coalescing, split and window checks PASS");
    return 0;
}

static int gated_drains_first(void)
{
    notice_count = 0;
    capture_setup(0);
    CHECK(capture_delivery(0, 8, 20, 0, RAISED) == 2);
    CHECK(capture_delivery(1, 1, 0, 7, 0) == 0);
    CHECK(notice_count == 8);
    CHECK(notice(0, MOUSE_EVENT, 1) && notice(1, MOUSE_EVENT, 2));
    CHECK(chord(2, 0x25) && notice(6, WHEEL, 20) && notice(7, TILT, 7));
    puts("Win16 gated notification drains the ring after Mouse_Event PASS");
    return 0;
}

static int held_keys(unsigned presses, unsigned capacity)
{
    unsigned i, kept = presses < capacity ? presses : capacity;
    notice_count = 0;
    capture_setup(0);
    for (i = 0; i < presses; ++i) {
        unsigned pending = i < capacity ? i + 1 : capacity;
        CHECK(capture_delivery(0, i & 1 ? 0x10 : 8, 0, 0, RAISED) == pending);
        CHECK(capture_delivery(0, 0, 0, 0, RAISED) == pending);
    }
    CHECK(notice_count == 0 && capture_drops() == presses - kept);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(notice_count == 4 * kept);
    for (i = 0; i < kept; ++i)
        CHECK(chord(4 * i, i & 1 ? 0x27 : 0x25));
    return 0;
}

static int queue_lifecycle(void)
{
    CHECK(held_keys(20, 64) == 0);
    CHECK(held_keys(69, 64) == 0);
    notice_count = 0;
    CHECK(capture_delivery(0, 8, 3, 0, RAISED) == 2);
    CHECK(capture_pointer_level(0x300) == 0);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0 && notice_count == 0);
    CHECK(capture_drops() == 7);
    capture_dos_restart(0, 0xcf, 1, 4, 1);
    CHECK(capture_reported_drops() == 7);
    CHECK(capture_delivery(0, 0, 3, 0, RAISED) == 1);
    capture_setup(0);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0 && notice_count == 0);
    CHECK(capture_drops() == 0);
    capture_dos_restart(0, 0xcf, 1, 4, 1);
    CHECK(capture_reported_drops() == 0);

    /* Entries still queued at Disable go into the AX=2 count. One a raised
       call queues during AX=2 is counted before Disable sends the release
       of the held middle button, so that send drains nothing. */
    capture_setup(0);
    CHECK(capture_delivery(0, 4, 3, 0, RAISED) == 2);
    nest_at_unregister = 1;
    capture_dos_restart(0, 0xcf, 1, 4, 1);
    CHECK(capture_reported_drops() == 2 && capture_drops() == 3);
    CHECK(!nest_at_unregister && unregister_pending == 1);
    CHECK(notice_count == 1 && notice(0, MIDDLE, 0));

    /* A repeated Disable counts what was queued while disabled. */
    notice_count = 0;
    CHECK(capture_delivery(0, 0, 7, 0, RAISED) == 1);
    capture_disable();
    CHECK(capture_drops() == 4);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0 && notice_count == 0);

    /* A drain reservation left set does not survive Enable. */
    capture_setup(0);
    capture_set_busy();
    CHECK(capture_delivery(0, 0, 20, 0, RAISED) == 1);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 1 && notice_count == 0);
    capture_setup(0);
    CHECK(capture_delivery(0, 0, 20, 0, RAISED) == 1);
    CHECK(capture_delivery(0, 0, 0, 0, GATED) == 0);
    CHECK(notice_count == 1 && notice(0, WHEEL, 20));
    /* The gated send moved the ring head; Enable puts it back to 0. */
    CHECK(capture_head() == 1);
    capture_setup(0);
    CHECK(capture_head() == 0);
    puts("Win16 held keys, overflow and queued entries reported at Disable, repeated Disable, Enable queue, head and reservation reset PASS");
    return 0;
}

static unsigned dos_mouse_calls(unsigned probes, unsigned enables, unsigned resets)
{
    return probes | (enables << 8) | (resets << 16);
}

int main(void)
{
    struct mouse_event trace[2];
    unsigned pmode, vxd;

    /* five long sideways swipes at scroll speed 1000, merged into one notification of
       1700 detents, at Lines=20: 34000 lines do not fit the helper's 16-bit count */
    CHECK(wheel_lines(1700, 20) == 32767);
    CHECK(wheel_lines(-1700, 20) == -32767);
    CHECK(wheel_lines(32767, 20) == 32767 && wheel_lines(-32767, 20) == -32767);
    CHECK(wheel_lines(1638, 20) == 32760 && wheel_lines(-3, 3) == -9 && wheel_lines(0, 20) == 0);

    CHECK(!wheel_native_version(0xC3B60004UL));  /* Windows 95 */
    CHECK(wheel_native_version(0xC0000A04UL));   /* Windows 98 */
    CHECK(wheel_native_version(0xC0005A04UL));   /* Windows Me */
    CHECK(!wheel_native_version(0x00000A04UL));  /* NT family */
    CHECK(!wheel_native_version(0));
    CHECK(!wheel_native_process_version(0));
    CHECK(!wheel_native_process_version(0x0003000AUL));
    CHECK(wheel_native_process_version(0x00040000UL));
    CHECK(wheel_native_process_version(0x0004000AUL));
    CHECK(wheel_native_process_version(0x00050000UL));
    CHECK(wheel_routes() == 0);

    CHECK(capture_mouse_events(0x8003, 0x9000, 0xf123, trace) == 2);
    CHECK(trace[0].flags == 0x8001 && trace[0].x == 0x9000 && trace[0].y == 0xf123);
    CHECK(trace[1].flags == 2 && trace[1].x == 0 && trace[1].y == 0);
    CHECK(capture_mouse_events(0x0045, 0xfff9, 12, trace) == 2);
    CHECK(trace[0].flags == 1 && trace[0].x == 0xfff9 && trace[0].y == 12);
    CHECK(trace[1].flags == 0x44 && trace[1].x == 0 && trace[1].y == 0);
    CHECK(capture_mouse_events(0x8001, 0, 0, trace) == 1);
    CHECK(trace[0].flags == 0x8001 && trace[0].x == 0 && trace[0].y == 0);
    CHECK(capture_mouse_events(1, 7, 12, trace) == 1);
    CHECK(trace[0].flags == 1 && trace[0].x == 7 && trace[0].y == 12);
    CHECK(capture_mouse_events(0x20, 0, 0, trace) == 1);
    CHECK(trace[0].flags == 0x20 && trace[0].x == 0 && trace[0].y == 0);
    CHECK(notification_order() == 0);
    CHECK(wheel_coalescing() == 0);
    CHECK(gated_drains_first() == 0);
    CHECK(queue_lifecycle() == 0);
    CHECK(capture_pointer_level(0x101) == 1);
    CHECK(capture_pointer_level(0x200) == 1);
    CHECK(capture_pointer_level(0x202) == 3);
    CHECK(capture_pointer_level(0x100) == 2);
    CHECK(capture_pointer_level(0x101) == 3);
    CHECK(capture_pointer_level(0x300) == 0);
    CHECK(capture_pointer_level(0x202) == 2);
    CHECK(capture_pointer_level(0x100) == 2);
    CHECK(capture_pointer_level(0x101) == 3);
    CHECK(capture_pointer_level(0x200) == 1);
    CHECK(capture_pointer_level(0x300) == 0);
    CHECK(capture_pointer_level(0x202) == 2);
    CHECK(capture_pointer_level(0x101) == 3);
    CHECK(capture_pointer_level(0x300) == 0);
    CHECK(capture_pointer_level(0x100) == 0);
    CHECK(capture_pointer_level(0x200) == 0);
    puts("Win16 wheel route and mouse event order PASS");
    for (pmode = 0; pmode <= 1; ++pmode) {
        for (vxd = 0; vxd <= 1; ++vxd) {
            CHECK(capture_dos_restart(1, 0x90, pmode, 6, vxd) == dos_mouse_calls(1, 1, 0));
            CHECK(capture_dos_restart(1, 0x90, pmode, 8, vxd) == dos_mouse_calls(1, 1, 0));
            CHECK(capture_dos_restart(1, 0x90, pmode, 5, vxd) == dos_mouse_calls(1, 0, 1));
            CHECK(capture_dos_restart(1, 0x90, pmode, 0, vxd) == dos_mouse_calls(1, 0, 1));
            CHECK(capture_dos_restart(1, 0x90, pmode, 0xfd, vxd) == dos_mouse_calls(1, 0, 1));
            CHECK(capture_dos_restart(1, 0x90, pmode, 0xfe, vxd) == dos_mouse_calls(1, 0, 1));
            CHECK(capture_dos_restart(1, 0, pmode, 6, vxd) == 0);
            CHECK(capture_dos_restart(1, 0xcf, pmode, 6, vxd) == 0);
            CHECK(capture_dos_restart(0, 0x90, pmode, 6, vxd) == 0);
        }
        puts(pmode ? "Win16 DOS mouse restart via DPMI PASS" :
                     "Win16 DOS mouse restart via direct INT 33h PASS");
    }
    CHECK(capture_dos_restart(1, 0x90, 1, 0xff, 1) == dos_mouse_calls(1, 0, 1));
    return 0;
}
