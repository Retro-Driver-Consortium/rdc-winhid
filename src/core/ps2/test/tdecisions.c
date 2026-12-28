/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ps2priv.h"

static void check(int condition, const char *label)
{
    if (!condition) {
        fprintf(stderr, "FAIL %s\n", label);
        exit(1);
    }
}

#ifndef PS2_DOS9X
void UsbMemSet(void *d, int value, ULONG n) { memset(d, value, n); }
static void pointer(void *ctx, UCHAR b, LONG x, LONG y, SHORT w, SHORT p)
{
    int *calls = ctx;
    check(b == 1 && x == 2 && y == -3 && w == 4 && p == -5, "D-PS-01 pointer fields");
    ++*calls;
}

/* An embedded test engine makes its binding visible without an OS allocator. */
void PtpInitPad(PTP_STATE *state, LONG minx, LONG maxx, LONG miny, LONG maxy,
                ULONG flags, PTP_OUT out, void *ctx)
{
    (void)minx; (void)maxx; (void)miny; (void)maxy; (void)flags;
    check(state == &((PS2PAD *)ctx)->Ptp && out != NULL, "D-PS-01 embedded engine");
}

void PtpPadResolution(PTP_STATE *state, LONG xres, LONG yres)
{
    (void)state; (void)xres; (void)yres;
}

static void bindings(void)
{
    PS2PAD first, second, unbound;
    int one = 0, two = 0;

    UsbMemSet(&first, 0, sizeof(first));
    UsbMemSet(&second, 0, sizeof(second));
    UsbMemSet(&unbound, 0, sizeof(unbound));
    first.Proto = second.Proto = unbound.Proto = PS2PAD_SYNAPTICS;
    Ps2PadStart(&first, 0, pointer, &one);
    Ps2PadStart(&second, 0, pointer, &two);
    Ps2PadStart(&unbound, 0, NULL, NULL);
    check(unbound.Proto == PS2PAD_NONE, "D-PS-01 require a sink");
    check(wh_emit_pointer(&unbound, 0, 0, 0, 0, 0) == WH_NO_TARGET,
          "D-PS-01 unbound pointer route");
    first.PadButtons = 1;
    second.PadButtons = 1;
    Ps2Emit(&first, 2, -3, 4, -5);
    check(one == 1 && two == 0, "D-PS-01 first instance route");
    Ps2Emit(&second, 2, -3, 4, -5);
    check(one == 1 && two == 1, "D-PS-01 second instance route");
}
#endif

struct reply {
    int ack;
    unsigned count, sent, available;
};

static BOOLEAN send_reply(void *ctx, UCHAR byte)
{
    struct reply *r = ctx;

    check(byte == 0xE9, "D-PS-02 query command");
    r->sent++;
    return (BOOLEAN)r->ack;
}

static int read_reply(void *ctx, ULONG budget)
{
    struct reply *r = ctx;

    check(budget == 50, "D-PS-02 50 ms per reply byte");
    return r->count < r->available ? (int)++r->count : -1;
}

static void query_budget(void)
{
    struct reply r = { TRUE, 0, 0, 4 };
    PS2PAD_IO io = { &r, send_reply, read_reply };
    UCHAR output[4], missing;

    check(Ps2CommandReply(&io, 0xE9, output, 4, NULL) && r.sent == 1 && r.count == 4 &&
          output[0] == 1 && output[3] == 4, "D-PS-02 arbitrary reply length");
    r.count = 0;
    r.available = 1;
    output[1] = 0xFF;
    check(!Ps2CommandReply(&io, 0xE9, output, 4, &missing) && missing == 3 &&
          r.count == 1 && output[1] == 0xFF,
          "D-PS-02 partial timeout");
    r.ack = FALSE;
    r.count = 0;
    check(!Ps2CommandReply(&io, 0xE9, output, 4, &missing) && !missing &&
          r.count == 0, "D-PS-02 refusal skips read and leaves no debt");
}

struct reset_fixture {
    int bytes[3];
    unsigned next, count;
    BOOLEAN ack;
};

static BOOLEAN reset_send(void *ctx, UCHAR byte)
{
    check(byte == 0xFF, "D-PS-41 reset command");
    return ((struct reset_fixture *)ctx)->ack;
}

static int reset_read(void *ctx, ULONG budget)
{
    struct reset_fixture *r = ctx;

    check(budget == (r->next == 0 ? 2500UL : 200UL), "D-PS-41 reply budget");
    return r->next == r->count ? -1 : r->bytes[r->next++];
}

static void reset_outcomes(void)
{
    struct reset_fixture r = { { 0xFC, 0xAA, 0 }, 0, 3, TRUE };
    PS2PAD_IO io = { &r, reset_send, reset_read };
    WH_PS2_RESET result;

    check(wh_ps2_reset(&io, &result) == WH_INVALID &&
          result.ack == WH_OK && result.bat == WH_INVALID &&
          result.id == WH_NOT_READY && r.next == 3,
          "D-PS-41 bad BAT quarantines late BAT/ID");
    r.bytes[0] = 0xAA;
    r.bytes[1] = 0;
    r.next = 0;
    check(wh_ps2_reset(&io, &result) == WH_OK &&
          result.bat == WH_OK && result.id == WH_OK && r.next == 2,
          "D-PS-41 complete reset");
    r.next = 0;
    r.count = 1;
    check(wh_ps2_reset(&io, &result) == WH_TIMEOUT &&
          result.bat == WH_OK && result.id == WH_TIMEOUT,
          "D-PS-41 missing ID");
    r.next = 0;
    r.ack = FALSE;
    check(wh_ps2_reset(&io, &result) == WH_NACK &&
          result.bat == WH_NOT_READY && r.next == 0,
          "D-PS-41 refusal does not start BAT wait");
}

static wh_s32 diagnostic(void *host, wh_u16 event, wh_s32 status, wh_u32 count)
{
    unsigned *calls = host;

    ++*calls;
    if (event == WH_PS2_DIAG_PROBE) {
        check(status == WH_UNSUPPORTED && count == 0, "D-PS-57 typed refusal");
    } else {
        check(event == WH_PS2_DIAG_WIRE_ERRORS && status == WH_OK && count == 7,
              "D-PS-57 independent wire error metadata");
    }
    return WH_FULL;
}

static void metadata(void)
{
    PS2PAD pad;
    unsigned calls = 0;

    memset(&pad, 0, sizeof(pad));
    pad.Pkt[0] = 0xAA;
    pad.Probe.status = WH_UNSUPPORTED;
    pad.Probe.identity = 0x123456UL;
    pad.WirePackets = 11;
    pad.WireErrors = 7;
    check(wh_diag(&pad, WH_PS2_DIAG_PROBE, diagnostic, &calls) == WH_FULL &&
          wh_diag(&pad, WH_PS2_DIAG_WIRE_ERRORS, diagnostic, &calls) == WH_FULL &&
          wh_diag(&pad, 255, diagnostic, &calls) == WH_INVALID &&
          calls == 2, "D-PS-57 no diagnostic event for unknown types");
}

int main(void)
{
#ifndef PS2_DOS9X
    bindings();
#endif
    query_budget();
    reset_outcomes();
    metadata();
    puts("PS/2 decision fixtures passed");
    return 0;
}
