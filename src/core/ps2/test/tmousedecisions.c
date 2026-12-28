/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mouse.h"
#include "wh_transport.h"
#include "wh_host.h"
#include "tpoint.h"

static void check(int condition, const char *label)
{
    if (!condition) {
        fprintf(stderr, "FAIL %s\n", label);
        exit(1);
    }
}

struct exchange {
    const UCHAR *commands;
    unsigned count, sent, refuse;
    const int *replies;
    unsigned available, used;
};

static BOOLEAN send(void *ctx, UCHAR cmd)
{
    struct exchange *x = ctx;

    check(x->sent < x->count && cmd == x->commands[x->sent],
          "D-PS-42 command transcript");
    return (BOOLEAN)(++x->sent != x->refuse);
}

static int reply(void *ctx, ULONG budget)
{
    struct exchange *x = ctx;

    check(budget == 100 && x->used < x->available, "D-PS-42 ID read");
    return x->replies[x->used++];
}

#define WHEEL 0xF3, 200, 0xF3, 100, 0xF3, 80, 0xF2
#define EXPLORER 0xF3, 200, 0xF3, 200, 0xF3, 80, 0xF2

static void modes(void)
{
    static const UCHAR full[] = { WHEEL, EXPLORER };
    static const int four[] = { 3, 4 };
    static const UCHAR fallback[] = { WHEEL, 0xF3, 0xF2 };
    static const int three[] = { 3, 3 };
    static const UCHAR retry[] = { 0xF3, 0xF6, WHEEL, EXPLORER, 0xF2, 0xF6, WHEEL };
    static const int recover[] = { 3, -1, 0, 3 };
    struct exchange x = { full, sizeof(full), 0, 0, four, 2, 0 };
    PS2PAD_IO io = { &x, send, reply };
    wh_u8 id = 0;

    check(wh_ps2_mouse_mode(&io, WH_PS2_MOUSE_PROBE, &id) == WH_OK &&
          id == 4 && x.sent == sizeof(full), "D-PS-42 verified Explorer");
    x.commands = fallback;
    x.count = sizeof(fallback);
    x.sent = x.used = 0;
    x.refuse = 8;
    x.replies = three;
    check(wh_ps2_mouse_mode(&io, 4, &id) == WH_OK &&
          id == 3 && x.sent == sizeof(fallback), "D-PS-42 failed knock verifies wheel");
    x.commands = retry;
    x.count = sizeof(retry);
    x.sent = x.used = 0;
    x.refuse = 1;
    x.replies = recover;
    x.available = 4;
    check(wh_ps2_mouse_mode(&io, 4, &id) == WH_OK &&
          id == 3 && x.sent == sizeof(retry), "D-PS-42 recover after lost mode");
}

static wh_s32 parameters(void *ctx, wh_u8 *rate, wh_u8 *resolution)
{
    *rate = 80;
    *resolution = 3;
    return *(wh_s32 *)ctx;
}

static void apply(void)
{
    static const UCHAR owner[] = { 0xF3, 80, 0xE8, 3, 0xE6, 0xF4 };
    static const UCHAR defaults[] = { 0xF3, 100, 0xE8, 2, 0xE6, 0xF4 };
    struct exchange x = { owner, sizeof(owner), 0, 0, NULL, 0, 0 };
    PS2PAD_IO io = { &x, send, reply };
    PS2PAD sink;
    wh_s32 policy = WH_OK;
    unsigned i;

    check(Ps2MouseApply(&io, parameters, &policy) == WH_OK &&
          x.sent == sizeof(owner), "D-PS-43 owner parameter transcript");
    for (i = 1; i <= sizeof(owner); i++) {
        x.refuse = i;
        x.sent = 0;
        check(Ps2MouseApply(&io, parameters, &policy) == WH_NACK &&
              x.sent == i, "D-PS-43 refusal stops before next command");
    }
    x.commands = defaults;
    x.sent = x.refuse = 0;
    policy = WH_ABSENT;
    check(Ps2MouseApply(&io, parameters, &policy) == WH_OK &&
          x.sent == sizeof(defaults), "D-PS-43 absent settings use defaults");
    x.sent = 0;
    check(wh_ps2_mouse_parameters(&io, 80, 4) == WH_INVALID && x.sent == 0,
          "D-PS-43 invalid resolution");
}

static int trackpoint_reply(void *ctx, ULONG budget)
{
    struct exchange *x = ctx;

    check(budget == 50 && x->used < x->available, "D-PS-44 E1 reply budget");
    return x->replies[x->used++];
}

static void trackpoint(void)
{
    static const UCHAR e1[] = { 0xE1 };
    static const int jyt[] = { TP_VARIANT_JYT_NDT, 0x34 };
    struct exchange x = { e1, sizeof(e1), 0, 0, jyt, 2, 0 };
    PS2PAD_IO io = { &x, send, trackpoint_reply };
    TP_INFO info;

    check(TpDetectRoute(TP_DIRECT, &io, NULL, 4, &info) == 0 &&
          x.sent == 0, "D-PS-44 skip E1 in Explorer mode");
    check(TpDetectRoute(TP_DIRECT, NULL, NULL, 0, &info) == 0 &&
          x.sent == 0, "D-PS-44 require a grant");
    check(TpDetectRoute(TP_DIRECT, &io, NULL, 0, &info) == TP_VARIANT_JYT_NDT &&
          info.Firmware == 0x34 && x.sent == 1, "D-PS-44 direct JYT identity");
    x.sent = x.used = 0;
    check(TpDetectRoute(TP_SYNAPTICS_PASS, NULL, &io, 0, &info) == TP_VARIANT_JYT_NDT &&
          x.sent == 1, "D-PS-44 granted guest identity");
}

static void framing(void)
{
    WH_PS2_MOUSE_RX rx = { 0, 0, { 0, 0, 0, 0 }, 0, 0 };

    check(wh_ps2_mouse_frame(&rx, 301, 0, 0xAA) == WH_IDLE &&
          wh_ps2_mouse_frame(&rx, 302, 0, 0) == WH_IDLE &&
          wh_ps2_mouse_frame(&rx, 303, 0, 1) == WH_OK,
          "D-PS-45 legal AA 00 packet survives idle");
    check(wh_ps2_mouse_frame(&rx, 304, 0, 0xAA) == WH_IDLE &&
          wh_ps2_mouse_frame(&rx, 305, 0, 0) == WH_IDLE &&
          wh_ps2_mouse_tick(&rx, 346) == WH_IDLE && rx.errors == 1,
          "D-PS-45 short quiet is not BAT");
    check(wh_ps2_mouse_frame(&rx, 607, 4, 0xAA) == WH_IDLE &&
          wh_ps2_mouse_frame(&rx, 608, 4, 0) == WH_IDLE &&
          wh_ps2_mouse_tick(&rx, 648) == WH_IDLE &&
          wh_ps2_mouse_tick(&rx, 649) == WH_NOT_READY,
          "D-PS-45 isolated BAT and ID after quiet");
    check(wh_ps2_mouse_frame(&rx, 650, 0, 1) == WH_INVALID &&
          wh_ps2_mouse_frame(&rx, 651, 0, 8) == WH_IDLE &&
          wh_ps2_reset_notice(&rx, 652, 0) == WH_OK && rx.count == 0,
          "D-PS-45 host reset clears a partial packet");
    wh_ps2_reset_notice(&rx, (wh_u32)-20, 0);
    wh_ps2_mouse_frame(&rx, (wh_u32)-10, 0, 8);
    check(wh_ps2_mouse_frame(&rx, 31, 0, 1) == WH_INVALID,
          "D-PS-45 partial gap across clock wrap");
}

static void packets(void)
{
    UCHAR pkt[4] = { 0x59, 120, 2, 0x3F };
    WH_PS2_RELATIVE ev;

    Ps2MouseDecode(4, pkt, 0, &ev);
    check(ev.x == 0 && ev.y == -2 && ev.buttons == 0x19 && ev.wheel == 1 &&
          ev.pan == 0, "D-PS-46 overflow preserves other axis and buttons");
    pkt[0] = 0xAA;
    pkt[3] = 0x41;
    Ps2MouseDecode(4, pkt, ev.buttons, &ev);
    check(ev.x == 120 && ev.y == 0 && ev.buttons == 0x1A && ev.pan == -1 &&
          ev.wheel == 0, "D-PS-46 pan retains buttons 4 and 5");
    pkt[3] = 0xBF;
    Ps2MouseDecode(4, pkt, ev.buttons, &ev);
    check(ev.buttons == 0x1A && ev.wheel == 1 && ev.pan == 0,
          "D-PS-46 vertical extension retains buttons");
    pkt[3] = 0x80;
    Ps2MouseDecode(3, pkt, ev.buttons, &ev);
    check(ev.buttons == 2 && ev.wheel == 128, "D-PS-46 full signed wheel");
}

static void observe(void *ctx, UCHAR buttons, LONG x, LONG y,
                    SHORT wheel, SHORT pan)
{
    check(x == 17 && y == -301 && wheel == -128 && pan == 31 &&
          buttons == 0x19, "D-PS-47 complete relative pointer record");
    ++*(int *)ctx;
}

static void delivery(void)
{
    PS2PAD sink;
    int calls = 0;

    memset(&sink, 0, sizeof(sink));
    check(wh_emit_pointer(&sink, 17, -301, -128, 31, 0x19) == WH_NO_TARGET && calls == 0,
          "D-PS-47 unbound sink");
    sink.Out = observe;
    sink.OutCtx = &calls;
    check(wh_emit_pointer(&sink, 17, -301, -128, 31, 0x19) == WH_OK && calls == 1,
          "D-PS-47 one event delivered");
}

struct relative_events {
    int calls;
    LONG x, y;
    SHORT wheel, pan;
    UCHAR buttons;
};

static void mouse_out(void *ctx, UCHAR buttons, LONG x, LONG y, SHORT wheel, SHORT pan)
{
    struct relative_events *r = ctx;

    r->calls++;
    r->buttons = buttons;
    r->x = x;
    r->y = y;
    r->wheel = wheel;
    r->pan = pan;
}

static void whole_mouse(void)
{
    static const UCHAR program[] = { WHEEL, EXPLORER, 0xF3, 80, 0xE8, 3, 0xE6, 0xF4 };
    static const UCHAR refuse_restore[] = { WHEEL, EXPLORER, 0xF2 };
    static const int four[] = { 3, 4 }, three[] = { 3, 3, 3 };
    static const UCHAR stream[] = { 9, 1, 2, 0x3F, 8, 0, 0, 0x41, 8, 0, 0, 0x81 };
    struct exchange x = { program, sizeof(program), 0, 0, four, 2, 0 };
    PS2PAD_IO io = { &x, send, reply };
    PS2_MOUSE mouse = { { 0, 0, { 0, 0, 0, 0 }, 0, 0 }, 0, 0 };
    struct relative_events r = { 0, 0, 0, 0, 0, 0 };
    PS2PAD sink;
    wh_s32 policy = WH_OK;
    unsigned i;

    memset(&sink, 0, sizeof(sink));
    sink.Out = mouse_out;
    sink.OutCtx = &r;
    check(Ps2MouseSetup(&io, WH_PS2_MOUSE_PROBE, parameters, &policy, &mouse.id) == WH_OK &&
          mouse.id == 4 && x.sent == sizeof(program), "D-PS-43 setup and reporting");
    for (i = 0; i < 4; i++) Ps2MouseFeed(&mouse, i, stream[i], &sink);
    check(r.calls == 1 && r.x == 1 && r.y == -2 && r.wheel == 1 &&
          r.buttons == 0x19, "D-PS-46 Explorer wheels and buttons");
    for (; i < 8; i++) Ps2MouseFeed(&mouse, i, stream[i], &sink);
    check(r.calls == 2 && r.pan == -1 && r.buttons == 0x18,
          "D-PS-47 native relative frame delivers pan and held extra buttons");
    for (; i < sizeof(stream); i++) Ps2MouseFeed(&mouse, i, stream[i], &sink);
    check(r.calls == 3 && r.wheel == -1 && r.buttons == 0x18,
          "D-PS-46 vertical extension preserves held extra buttons");
    Ps2MouseFeed(&mouse, 400, 0xAA, &sink);
    Ps2MouseFeed(&mouse, 401, 0, &sink);
    check(wh_ps2_mouse_tick(&mouse.rx, 442) == WH_NOT_READY && r.calls == 3,
          "D-PS-45 reset is not motion");
    wh_ps2_reset_notice(&mouse.rx, 443, 0);
    for (i = 0; i < 4; i++) Ps2MouseFeed(&mouse, 444 + i, stream[i], &sink);
    check(r.calls == 4 && r.x == 1 && r.y == -2, "D-PS-45 synchronizes after reset");
    x.commands = refuse_restore;
    x.count = sizeof(refuse_restore);
    x.replies = three;
    x.available = 3;
    x.sent = x.used = 0;
    check(Ps2MouseSetup(&io, 4, parameters, &policy, &mouse.id) == WH_UNSUPPORTED &&
          mouse.id == 4 && x.sent == sizeof(refuse_restore),
          "D-PS-42 failed restore does not enable a differently framed stream");
}

int main(void)
{
    modes();
    apply();
    trackpoint();
    framing();
    packets();
    delivery();
    whole_mouse();
    puts("PS/2 relative decision fixtures passed");
    return 0;
}
