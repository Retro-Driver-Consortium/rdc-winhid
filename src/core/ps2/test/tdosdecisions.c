/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Reuse the adapter and device model without changing the existing fixture. */
#define main baseline_main
#define wh_stall_us fixture_stall_us
#include "ps2test.c"
#undef wh_stall_us
#undef main

static int refuse_delay;
wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    if (host == PS2PAD_AUX_PORT && refuse_delay) return WH_NOT_READY;
    return fixture_stall_us(host, us);
}

static void decision_check(int condition, const char *label)
{
    if (!condition) {
        fprintf(stderr, "FAIL %s\n", label);
        exit(1);
    }
}

static void reprobe(void)
{
    u32 before, bad_before, after, bad_after;

    model = 1;
    decision_check(ps2tp_probe(&io_, plat_mouse), "D-PS-04 initial probe");
    pad_state.Touching = pad_state.AgmValid = 1;
    pad_state.AgmX = 123;
    pad_state.Count = 3;
    pad_state.WirePackets += 2;
    pad_state.WireErrors++;
    stick_mid = stick_moved = 1;
    stick_scroll = 5;
    before = ps2tp_stats(&bad_before);

    decision_check(ps2tp_probe(&io_, plat_mouse), "D-PS-04 second probe");
    after = ps2tp_stats(&bad_after);
    decision_check(!pad_state.Touching && !pad_state.AgmValid && !pad_state.AgmX &&
                   !pad_state.Count && !stick_mid && !stick_moved && !stick_scroll,
                   "D-PS-04 cleared protocol and stick state");
    decision_check(before == after && bad_before == bad_after, "D-PS-04 cumulative totals");
    ps2tp_off();
}

static void counts(void)
{
    static const u8 malformed[6] = {0, 0, 0, 0, 0, 0};
    static const u8 no_id[6] = {0, 1, 2, 0x11, 3, 4};
    static const u8 status[6] = {0, 0, 0, 0x10, 0, 0};

    model = 2;
    decision_check(ps2tp_probe(&io_, plat_mouse), "D-PS-05 ELAN probe");
    bytes(malformed, 6);
    decision_check(!pad_state.WirePackets && !pad_state.Packets && pad_state.WireErrors == 1,
                   "D-PS-05 malformed frame only counts as an error");
    now_us += 41000;
    bytes(no_id, 6);
    decision_check(pad_state.WirePackets == 1 && !pad_state.Packets && pad_state.WireErrors == 2,
                   "D-PS-05 framed packet with missing ID is consumed");
    bytes(status, 6);
    decision_check(pad_state.WirePackets == 2 && pad_state.Packets == 1,
                   "D-PS-05 status delivers a contact frame");
    ps2tp_byte(0);
    now_us += 41000;
    bytes(status, 6);
    decision_check(pad_state.WirePackets == 3 && pad_state.Packets == 2 && pad_state.WireErrors == 3,
                   "D-PS-05 partial packet gap counts once");
    ps2tp_off();
}

struct syn_case {
    u32 ident, model, caps, board, ext09, ext10;
    unsigned board_queries, ext10_queries;
    u32 resolution, ext0c, maximum, minimum;
    u8 reset_seen, sliced, pending, query, used, count;
    int bat, id;
    u8 reply[3];
};
static struct syn_case syn_case;

static void syn_reply(u32 value)
{
    syn_case.reply[0] = (u8)(value >> 16);
    syn_case.reply[1] = (u8)(value >> 8);
    syn_case.reply[2] = (u8)value;
    syn_case.count = 3;
}

static int custom_syn_send(u8 command)
{
    struct syn_case *s = &syn_case;

    s->used = s->count = 0;
    if (s->pending) {
        if (s->pending == 0xE8) s->query = (u8)((s->query << 2) | command);
        s->pending = 0;
        return 0;
    }
    switch (command) {
    case 0xFF: s->reset_seen++; break;
    case 0xE6: s->sliced = 1; s->query = 0; break;
    case 0xE8: case 0xF3: s->pending = command; break;
    case 0xE9:
        if (!s->sliced) syn_reply(0x004700);
        else {
            switch (s->query) {
            case 0: syn_reply(s->ident); break;
            case 1: ++s->board_queries; syn_reply(s->board); break;
            case 8: syn_reply(s->resolution); break;
            case 9: syn_reply(s->ext09); break;
            case 0x0C: syn_reply(s->ext0c); break;
            case 0x0D: syn_reply(s->maximum); break;
            case 0x0F: syn_reply(s->minimum); break;
            case 0x10: ++s->ext10_queries; syn_reply(s->ext10); break;
            case 2: syn_reply(s->caps); break;
            case 3: syn_reply(s->model); break;
            default: syn_reply(0); break;
            }
        }
        break;
    }
    return 0;
}

static int custom_syn_read(u32 ms)
{
    struct syn_case *s = &syn_case;

    if (ms == 2500) return s->bat;
    if (ms == 200) return s->id;
    return s->used < s->count ? s->reply[s->used++] : -1;
}

static void syn_defaults(void)
{
    memset(&syn_case, 0, sizeof(syn_case));
    syn_case.ident = 0x014708;
    syn_case.model = 0x000080;
    syn_case.caps = 0x800002;
    syn_case.bat = 0xAA;
}

static int custom_syn_probe(void)
{
    static const struct ps2io transport = { custom_syn_send, custom_syn_read };

    ps2tp_off();
    memset(&pad_state, 0, sizeof(pad_state));
    sink = plat_mouse;
    padbtn = stickbtn = stick_mid = 0;
    bind_io(&transport);
    return Ps2Synaptics(&pad_state, &wire, dos_pointer, &pad_state);
}

static void identity(void)
{
    syn_defaults();
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS && syn_case.reset_seen == 1 &&
                   pad_state.Caps == 0x800002, "D-PS-06 modern capability magic and reset");
    syn_defaults();
    syn_case.ident = 0x010008;
    decision_check(custom_syn_probe() == PS2PAD_NONE, "D-PS-06 revalidate sliced identity");
    syn_defaults();
    syn_case.ident = 0x044707;
    decision_check(custom_syn_probe() == PS2PAD_NONE, "D-PS-06 older capability magic");
    syn_defaults();
    syn_case.ident = 0x004703;
    syn_case.caps = 0x004702;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS && pad_state.Caps == 0,
                   "D-PS-06 old firmware with new absolute format and no extended caps");
    syn_defaults();
    syn_case.model = 0;
    decision_check(custom_syn_probe() == PS2PAD_NONE, "D-PS-06 old absolute format");
    syn_defaults();
    syn_case.bat = -1;
    decision_check(custom_syn_probe() == PS2PAD_NONE, "D-PS-06 reset BAT timeout");
    syn_defaults();
    syn_case.id = -1;
    decision_check(custom_syn_probe() == PS2PAD_NONE, "D-PS-06 reset ID timeout");
    ps2tp_off();
}

static void extra_capabilities(void)
{
    syn_defaults();
    syn_case.caps = 0x900002;
    syn_case.board = 0x020000;
    syn_case.ext09 = 0x129456;
    syn_case.ext10 = 0x010000;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS && syn_case.board_queries == 1 &&
                   syn_case.ext10_queries == 1 && pad_state.Ext10 == 0x010000,
                   "D-PS-07 board advertises Q10");
    decision_check(pad_state.ExtCap == 0x120456, "D-PS-07 trim impossible button count only");
    syn_defaults();
    syn_case.caps = 0x904702;
    syn_case.ident = 0x044707;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS && !syn_case.board_queries &&
                   !syn_case.ext10_queries, "D-PS-07 version gate");
    syn_defaults();
    syn_case.caps = 0x900002;
    syn_case.ext09 = 0x128456;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS && syn_case.board_queries == 1 &&
                   !syn_case.ext10_queries && pad_state.ExtCap == 0x128456,
                   "D-PS-07 Q10 flag and largest valid button count");
    ps2tp_off();
}

static void regression_syn_geometry(void)
{
    syn_defaults();
    syn_case.caps = 0xC00002;
    syn_case.ext0c = 0x002000;
    syn_case.minimum = 0x400040;
    syn_case.resolution = 0x55805E;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS && pad_state.MinX == 2048 &&
                   pad_state.MinY == 2048, "D-PS-08 version 8.1 minimum with four requests");
    decision_check(pad_state.XRes == 85 && pad_state.YRes == 94, "D-PS-08 resolution");
    syn(2500, 2048, 40, 4, 0);
    decision_check(pad->ncur == 1 && pad->cur[0].y == pad_state.MaxY,
                   "D-PS-08 delivered Y uses declared origin");
    syn_defaults();
    syn_case.caps = 0xF00002;
    syn_case.ext0c = 0x022000;
    syn_case.maximum = 0x2BCA28; /* X = 1396, Y = 1304 */
    syn_case.minimum = 0x1F440F; /* X = 1000, Y = 488 */
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS &&
                   pad_state.MinX == 1000 && pad_state.MaxX == 1396 &&
                   pad_state.MinY == 488 && pad_state.MaxY == 1304,
                   "D-PS-08 valid reported pairs below the default minima");
    syn_defaults();
    syn_case.caps = 0xF00002;
    syn_case.ext0c = 0x022000;
    syn_case.maximum = 0x010096; /* inverted X, valid Y = 4800 */
    syn_case.minimum = 0x400000; /* X = 2048, Y = 0 */
    syn_case.resolution = 0x558000;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS &&
                   pad_state.MinX == 1472 && pad_state.MaxX == 5472 &&
                   pad_state.MinY == 0 && pad_state.MaxY == 4800 &&
                   !pad_state.XRes && !pad_state.YRes, "D-PS-08 validate bounds per axis");
    ps2tp_off();
}

static void clickpads(void)
{
    syn_defaults();
    syn_case.caps = 0xC00002;
    syn_case.ext0c = 0x000100;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS && pad_state.ClickPad,
                   "D-PS-10 two-button ClickPad capability");
    syn_btn(2600, 2200, 45, 4, 1);
    decision_check(pad->curbtn == 1, "D-PS-10 physical left bit");
    syn_btn(2600, 2200, 45, 4, 2);
    decision_check(pad->curbtn == 2, "D-PS-10 physical right bit");
    syn(2600, 2200, 45, 4, 1);
    decision_check(pad->curbtn == 1, "D-PS-10 XOR press bit");
    ps2tp_off();
}

static void wired_buttons(void)
{
    u8 packet[6] = {0x90, 0x99, 0, 0xC2, 0, 1};

    syn_defaults();
    syn_case.caps = 0x900082;
    syn_case.board = 0x020000;
    syn_case.ext09 = 0x004000;
    syn_case.ext10 = 0x010000;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS, "D-PS-12 Synaptics probe");
    ev_reset();
    bytes(packet, 6);
    decision_check(ev_btn == 2 && stickbtn == 2 && !pad->curbtn,
                   "D-PS-12 raw bit two becomes stick right");
    packet[5] = 0;
    bytes(packet, 6);
    decision_check(!ev_btn && !stickbtn, "D-PS-12 wired button release");
    packet[4] = 2;
    bytes(packet, 6);
    decision_check(stick_mid, "D-PS-12 raw bit one becomes stick middle");
    packet[4] = 0;
    bytes(packet, 6);
    decision_check(!stick_mid && ev_clicks[2] == 1 && !ev_btn,
                   "D-PS-12 middle click and release");
    packet[4] = 1;
    packet[3] = 0xC0;
    bytes(packet, 6);
    decision_check(!stickbtn, "D-PS-12 ignore bits without button-valid flag");
    ps2tp_off();
}

static void sentinel(void)
{
    syn_defaults();
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS, "D-PS-13 Synaptics probe");
    syn(8176, 8176, 45, 4, 0);
    decision_check(pad->ncur == 1 && pad->cur[0].x == 6143 &&
                   pad->cur[0].y == pad_state.MinY + pad_state.MaxY - 6143,
                   "D-PS-13 both axes map saturation sentinel");
    syn(2600, 8191, 45, 4, 0);
    decision_check(pad->ncur == 1 && pad->cur[0].y == pad_state.MinY + pad_state.MaxY + 1,
                   "D-PS-13 raw values beyond sentinel wrap");
    decision_check(wh_emit_contacts(&pad_state, NULL, 1, 0) == WH_INVALID,
                   "D-PS-13 contact frame rejects missing records");
    ps2tp_off();
}

static void hysteresis(void)
{
    unsigned image;

    for (image = 0; image < 2; image++) {
        syn_defaults();
        decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS, "D-PS-14 probe");
        pad_state.Ext0C = image ? 0x000800UL : 0;
        syn(2600, 3000, 30, 4, 0);
        decision_check(pad_state.Touching && pad->ncur == 1, "D-PS-14 DOS pressure 30 starts");
        syn(2600, 3000, 31, 4, 0);
        syn(2600, 3000, 25, 4, 0);
        decision_check(pad_state.Touching && pad->ncur == 1, "D-PS-14 pressure 25 holds");
        syn(1, 3000, 50, 4, 0);
        syn(2600, 3000, 26, 4, 0);
        decision_check(!pad_state.Touching && !pad->ncur, "D-PS-14 invalid X clears state");
        syn(2600, 3000, 31, 4, 0);
        syn(2600, 3000, 24, 4, 0);
        decision_check(!pad_state.Touching && !pad->ncur, "D-PS-14 pressure 24 lifts");
    }
    ps2tp_off();
}

static void agm_state(void)
{
    static const u8 count[6] = {0x84, 4, 0, 0xC0, 0, 0x20};
    static const u8 fresh[6] = {0x84, 1, 0, 0xC0, 0, 0x10};

    syn_defaults();
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS, "D-PS-15 probe");
    pad_state.Ext0C = 0x800;
    pad_state.Agm = 1;
    {
        static const u8 second[6] = {0x84, 0, 0, 0xC0, 0, 0x10};
        bytes(second, sizeof(second));
    }
    bytes(count, sizeof(count));
    syn(2600, 3000, 45, 1, 0);
    decision_check(pad->ncur == 4 && pad->cur[1].id == 1 && pad->cur[1].x == 0 &&
                   pad->cur[3].id == 5, "D-PS-15 early zero-coordinate sample and count");
    syn(2700, 3000, 45, 1, 0);
    decision_check(pad->ncur == 4 && pad->cur[1].id == 3 && pad->cur[1].x == 2700,
                   "D-PS-15 a primary consumes its early AGM sample once");
    bytes(fresh, sizeof(fresh));
    syn(2800, 3000, 45, 1, 0);
    decision_check(pad->ncur == 4 && pad->cur[1].id == 1 && pad->cur[1].x == 2,
                   "D-PS-15 a fresh secondary is associated with the next primary");
    syn(0, 0, 0, 0, 0);
    syn(2600, 3000, 45, 1, 0);
    decision_check(pad->ncur == 3 && pad->cur[1].id == 3 && pad->cur[1].x == 2600 &&
                   pad->cur[2].id == 4, "D-PS-15 lift removes stale AGM data");
    ps2tp_off();
}

static void deferred_syn_loss(void)
{
    static const u8 secondary[] = {0x84, 1, 0, 0xC0, 0, 0x10};
    static const u8 primary[] = {0x80, 0xBA, 45, 0xC0, 0x28, 0xB8};
    unsigned i;

    syn_defaults();
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS, "D-PS-11 Synaptics probe");
    pad_state.Ext0C = 0x800;
    pad_state.Agm = 1;
    for (i = 0; i < 4; i++) ps2tp_byte(0x80);
    for (i = 4; i < sizeof(pad_state.Pkt); i++) ps2tp_byte(0);
    for (i = 0; i < PS2_DEFERRED_BYTES; i++)
        defer_pad_byte(secondary[(i + 2) % sizeof(secondary)], OsTimeMs());
    /* Finish three secondary samples at the end of the retained prefix. */
    pad_state.Count = 2;
    pad_state.Pkt[0] = secondary[0];
    pad_state.Pkt[1] = secondary[1];
    bytes(primary, sizeof(primary));
    decision_check(deferred.count == PS2_DEFERRED_BYTES, "D-PS-11 deferred queue fills");
    {
        ULONG errors = pad_state.WireErrors;

        ps2tp_tick();
        decision_check(!pad_state.AgmValid && !pad_state.AgmCount &&
                       pad_state.WireErrors == errors + 6,
                       "D-PS-11 deferred loss clears retained AGM and counts the dropped primary");
    }
    syn(2700, 3000, 45, 0, 0);
    decision_check(pad->ncur == 2 && pad->cur[1].id == 3,
                   "D-PS-11 next primary cannot use the stale AGM position");
    bytes(secondary, sizeof(secondary));
    syn(2800, 3000, 45, 0, 0);
    decision_check(pad->ncur == 2 && pad->cur[1].id == 1 && pad->cur[1].x == 2,
                   "D-PS-11 fresh two-contact coordinates still pair");
    ps2tp_off();
}

/* A secondary, then a primary the framer rejects or the wire gap expires:
   the next live primary cannot pair with the secondary from before the loss. */
static void agm_resync(void)
{
    static const u8 secondary[] = {0x84, 1, 0, 0xC0, 0, 0x10};
    static const u8 rejected[] = {0x80, 0xBA, 45, 0x00};
    static const u8 partial[] = {0x80, 0xBA, 45};
    unsigned k;

    for (k = 0; k < 2; k++) {
        ULONG errors;

        syn_defaults();
        decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS, "D-PS-15 probe");
        pad_state.Ext0C = 0x800;
        pad_state.Agm = 1;
        bytes(secondary, sizeof(secondary));
        decision_check(pad_state.AgmValid, "D-PS-15 secondary sample pending");
        errors = pad_state.WireErrors;
        if (k) {
            bytes(partial, sizeof(partial));
            now_us += 41000;
        } else {
            bytes(rejected, sizeof(rejected));
        }
        syn(2700, 3000, 45, 0, 0);
        decision_check(pad_state.WireErrors > errors && pad->ncur == 2 && pad->cur[1].id == 3,
                       k ? "D-PS-15 an expired primary drops the pending AGM sample" :
                           "D-PS-15 a rejected primary drops the pending AGM sample");
        bytes(secondary, sizeof(secondary));
        syn(2800, 3000, 45, 0, 0);
        decision_check(pad->ncur == 2 && pad->cur[1].id == 1 && pad->cur[1].x == 2,
                       "D-PS-15 a fresh secondary pairs after resynchronization");
    }
    ps2tp_off();
}

static void parity_syn_edge_policy(void)
{
#ifdef PKG_HID
    int before = fails;

    test_syn_edge_tap();
    test_syn_edge_drag();
    decision_check(fails == before, "D-PS-16 adapter edge tap and drag policy");
#endif
}

static void syn_suffix(void)
{
    static const u8 wire_bytes[] = {0x80, 0x00, 0x00, 0x98, 0x99, 45, 0xC8, 0x20, 0x30};

    syn_defaults();
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS, "D-PS-17 probe");
    bytes(wire_bytes, sizeof(wire_bytes));
    decision_check(pad_state.WirePackets == 1 && pad->ncur == 1 && pad->cur[0].x == 2336,
                   "D-PS-17 recover bit-3 variant at byte four");
    ps2tp_off();
}

struct elan_probe {
    u32 fw, caps, samples, geometry, resolution;
    unsigned writes, samples_queries, reads, stale_reads, drain_calls;
    unsigned partial_query, defaults, late_reads, late_tail, resets, enables, early_reset;
    unsigned late_once, nack_reads, partial_reply, partial_at, drain_available;
    u32 late_delay;
    u32 late_at;
    u8 arguments[8], argc, pending, sliced, count, used, reply[3];
    /* A partial optional query whose last two bytes arrive tail_delay us
       after the first. */
    u32 tail_delay, tail_at;
    u8 tail[2], tail_left, tail_reads;
};
static struct elan_probe elan_probe;

static int elan_probe_send(u8 command)
{
    struct elan_probe *s = &elan_probe;
    u32 reply = 0;

    if (s->pending) {
        if (s->argc < sizeof(s->arguments)) s->arguments[s->argc++] = command;
        s->pending = 0;
        return 0;
    }
    switch (command) {
    case 0xF6: s->defaults++; return 0;
    case 0xFF:
        s->resets++;
        if (s->late_tail) s->early_reset++;
        s->reply[0] = 0xAA;
        s->reply[1] = 0;
        s->used = 0;
        s->count = 2;
        return 0;
    case 0xF4: s->enables++; return 0;
    case 0xE8: case 0xF8: s->pending = command; return 0;
    case 0xE6:
        if (s->argc >= 3) ++s->writes;
        s->argc = 0;
        return 0;
    case 0xE9:
        s->used = s->count = 0;
        if (!s->argc) reply = 0x3C03C8;
        else if (s->argc >= 2 && s->argc != 4) {
            ++s->reads;
            if (s->nack_reads || (s->partial_at && s->reads < s->partial_at)) {
                s->argc = 0;
                return -1;
            }
            if ((s->late_once && s->reads == 1) || s->partial_at == s->reads) {
                s->argc = 0;
                s->late_at = now_us + (s->partial_at ? s->late_delay : 10000);
                if (s->partial_reply) {
                    s->reply[0] = 0x54;
                    s->count = 1;
                }
                return 0;
            }
        } else {
            u8 q = s->arguments[0];

            if (s->argc == 4)
                q = (u8)((q << 6) | (s->arguments[1] << 4) | (s->arguments[2] << 2) | s->arguments[3]);
            switch (q) {
            case 0: reply = s->geometry; break;
            case 1: reply = s->fw; break;
            case 2: reply = s->caps; break;
            case 3: ++s->samples_queries; reply = s->samples; break;
            case 4: reply = s->resolution; break;
            }
            if (s->partial_query && q == s->partial_query) {
                s->argc = 0;
                s->reply[0] = 0x42;
                s->count = 1;
                if (s->tail_delay) {
                    s->reply[0] = (u8)(reply >> 16);
                    s->tail[0] = (u8)(reply >> 8);
                    s->tail[1] = (u8)reply;
                    s->tail_left = 2;
                    s->tail_at = now_us + s->tail_delay;
                }
                return 0;
            }
        }
        s->argc = 0;
        if (reply == 0xFFFFFFFFUL) return -1;
        {
            s->reply[0] = (u8)(reply >> 16);
            s->reply[1] = (u8)(reply >> 8);
            s->reply[2] = (u8)reply;
            s->count = 3;
        }
        break;
    }
    return 0;
}

static int elan_probe_read(u32 ms)
{
    struct elan_probe *s = &elan_probe;
    if (ms == 1 && s->tail_left) {
        if (now_us < s->tail_at) return -1;
        ++s->tail_reads;
        return s->tail[2 - s->tail_left--];
    }
    if (ms == 1) {
        ++s->drain_calls;
        if (!s->late_at || now_us < s->late_at) return -1;
        ++s->stale_reads;
        if (s->stale_reads == (s->partial_at ? s->drain_available : 3)) s->late_at = 0;
        return 0x54;
    }
    if (s->used < s->count) return s->reply[s->used++];
    if (s->late_tail && ms == 50 && ++s->late_reads > 1) {
        s->late_tail--;
        return 0x54;
    }
    return -1;
}

static int custom_elan_probe(u32 fw, u32 samples)
{
    static const struct ps2io transport = { elan_probe_send, elan_probe_read };

    ps2tp_off();
    memset(&pad_state, 0, sizeof(pad_state));
    sink = plat_mouse;
    padbtn = stickbtn = stick_mid = 0;
    bind_io(&transport);
    elan_probe.fw = fw;
    elan_probe.samples = samples;
    return Ps2Elantech(&pad_state, &wire, dos_pointer, &pad_state);
}

static void elan_defaults(void)
{
    memset(&elan_probe, 0, sizeof(elan_probe));
    elan_probe.caps = 0x001020;
    elan_probe.geometry = 0x308050;
}

static void elan_write_guard(void)
{
    static const struct ps2io transport = { custom_syn_send, custom_syn_read };

    memset(&pad_state, 0, sizeof(pad_state));
    bind_io(&transport);
    pad_state.Ver = 1;
    decision_check(!Ps2ElanWrite(&pad_state, &wire, 0x07, 1), "D-PS-18 unsupported version refuses register write");
    pad_state.Ver = 5;
    decision_check(!Ps2ElanWrite(&pad_state, &wire, 0x07, 1), "D-PS-18 unknown version refuses register write");
    pad_state.Ver = 4;
    decision_check(Ps2ElanWrite(&pad_state, &wire, 0x07, 1), "D-PS-18 v4 allows register write");
}

static void elan_samples(void)
{
    elan_defaults();
    decision_check(custom_elan_probe(0x050000, 0x007400) == PS2PAD_NONE &&
                   !elan_probe.writes, "D-PS-19 broken v3 stays relative");
    elan_defaults();
    decision_check(custom_elan_probe(0x050000, 0xFFFFFFFFUL) == PS2PAD_NONE,
                   "D-PS-19 v3 requires exclusion evidence");
    elan_defaults();
    decision_check(custom_elan_probe(0x070000, 0x002A00) == PS2PAD_ELANTECH &&
                   pad_state.ESamples[1] == 0x2A, "D-PS-19 v4 signature evidence");
    elan_defaults();
    decision_check(custom_elan_probe(0x070000, 0xFFFFFFFFUL) == PS2PAD_ELANTECH &&
                   !pad_state.ESamples[1], "D-PS-19 v4 samples optional");
    elan_defaults();
    decision_check(custom_elan_probe(0x020800, 0xFFFFFFFFUL) == PS2PAD_ELANTECH &&
                   !elan_probe.samples_queries, "D-PS-19 v2 fixed geometry needs no samples");
    ps2tp_off();
}

static void elan_reply_ownership(void)
{
    static const struct ps2io transport = { elan_probe_send, elan_probe_read };
    unsigned query;

    for (query = 3; query <= 4; query++) {
        elan_defaults();
        elan_probe.partial_query = query;
        decision_check(custom_elan_probe(0x060000, 0) == PS2PAD_NONE &&
                       pad_state.Probe.reply_missing == 2 && !elan_probe.writes &&
                       !elan_probe.argc && !elan_probe.pending,
                       query == 3 ? "D-PS-19 ELAN short optional reply prevents further setup" :
                                    "D-PS-22 ELAN short optional reply prevents further setup");
        relative_ready = 0;
        elan_probe.late_tail = 2;
        decision_check(ps2tp_restore(&transport) && !elan_probe.late_tail &&
                       elan_probe.late_reads == 3 && elan_probe.resets == 1 &&
                       !elan_probe.early_reset && !elan_probe.enables &&
                       !pad_state.Probe.reply_missing,
                       "D-PS-23 ELAN late status tail settles before reset");
        decision_check(elan_probe_send(0xF4) == 0 && elan_probe.enables == 1,
                       "ELAN relative enable follows settled recovery");
    }
    for (query = 3; query <= 4; query++) {
        static const u8 head[6] = {0, 1, 45, 0x31, 1, 50};
        const char *label = query == 3 ?
            "D-PS-19 ELAN late optional tail completes before the next command" :
            "D-PS-22 ELAN late optional tail completes before the next command";

        elan_defaults();
        elan_probe.partial_query = query;
        elan_probe.tail_delay = 8000;
        elan_probe.samples = 0x002A00;
        elan_probe.resolution = 0x004202;
        decision_check(custom_elan_probe(0x060000, 0x002A00) == PS2PAD_ELANTECH &&
                       elan_probe.tail_reads == 2 && !elan_probe.tail_left &&
                       !pad_state.Probe.reply_missing && !pad_state.Probe.route_uncertain &&
                       pad_state.Probe.status != WH_PENDING && elan_probe.writes == 1 &&
                       pad_state.ESamples[1] == 0x2A && pad_state.XRes == 31 &&
                       pad_state.YRes == 32 && pad_state.CompanionAddress == 0x15, label);
        decision_check(ps2tp_enable() && elan_probe.enables == 1,
                       "ELAN native enable follows a completed optional reply");
        bytes(head, sizeof(head));
        decision_check(pad->ncur == 1 && pad_state.WirePackets == 1,
                       "ELAN native motion follows a completed optional reply");
        elan_defaults();
        elan_probe.partial_query = query;
        elan_probe.tail_delay = 30000;
        decision_check(custom_elan_probe(0x060000, 0) == PS2PAD_NONE &&
                       elan_probe.tail_left == 2 && pad_state.Probe.reply_missing == 2 &&
                       pad_state.Probe.route_uncertain && !elan_probe.writes &&
                       !elan_probe.argc && !elan_probe.pending,
                       query == 3 ? "D-PS-19 ELAN unresolved optional tail keeps its debt" :
                                    "D-PS-22 ELAN unresolved optional tail keeps its debt");
    }
    elan_defaults();
    elan_probe.partial_query = 1;
    bind_io(&transport);
    decision_check(Ps2PadDetect(&pad_state, &wire, dos_pointer, &pad_state) == PS2PAD_NONE &&
                   elan_probe.defaults == 1 && pad_state.Probe.family == PS2PAD_ELANTECH &&
                   pad_state.Probe.status == WH_PENDING && pad_state.Probe.reply_missing == 2,
                   "D-PS-03 interrupted ELAN confirmation prevents an ALPS trial");
    ps2tp_off();
}

static void elan_caps(void)
{
    static const u8 stick[6] = {0x30, 0, 0, 6, 0xFF, 0xFF};
    static const u8 bad_stick[6] = {0x30, 1, 0, 6, 0xFF, 0xFF};
    unsigned crc;

    elan_defaults();
    elan_probe.caps |= 0x800000;
    decision_check(custom_elan_probe(0x021800, 0) == PS2PAD_ELANTECH &&
                   !pad_state.ClickPad && !pad_state.Stick, "D-PS-20 v2 flag false positives");
    for (crc = 0; crc <= 1; ++crc) {
        u32 fw = 0x051000 | (crc ? 0x4000 : 0);

        elan_defaults();
        decision_check(custom_elan_probe(fw, 0) == PS2PAD_ELANTECH &&
                       pad_state.ClickPad && !pad_state.Stick && pad_state.Crc == crc,
                       "D-PS-20 v3 clickpad without stick");
        ev_reset();
        bytes(stick, sizeof(stick));
        decision_check(!ev_n && !pad_state.WirePackets, "D-PS-20 stick subtype requires capability");
        elan_defaults();
        elan_probe.caps |= 0x800000;
        decision_check(custom_elan_probe(fw, 0) == PS2PAD_ELANTECH && pad_state.Stick,
                       "D-PS-20 v3 advertised stick");
        ev_reset();
        bytes(bad_stick, sizeof(bad_stick));
        decision_check(!pad_state.Count, "D-PS-20 consume framed invalid stick payload");
        decision_check(!ev_n, "D-PS-20 reject invalid stick signature");
        bytes(stick, sizeof(stick));
        decision_check(ev_n && ev_dx == -1, "D-PS-20 deliver valid v3 stick");
    }
    ps2tp_off();
}

static void elan_bounds(void)
{
    elan_defaults();
    elan_probe.geometry = 0;
    decision_check(custom_elan_probe(0x060000, 0) == PS2PAD_NONE &&
                   !elan_probe.writes, "D-PS-21 invalid bounds precede mode writes");
    elan_defaults();
    elan_probe.caps = 0x00FFFF;
    elan_probe.geometry = 0x001000;
    decision_check(custom_elan_probe(0x140100, 0x00FFFF) == PS2PAD_ELANTECH &&
                   pad_state.MaxX == 32257L && pad_state.MaxY == 32257L &&
                   elan_probe.writes == 3, "D-PS-21 widened v2 product and mode writes");
    ps2tp_off();
}

static void companion_metadata(void)
{
    u8 address, route = 0;

    elan_defaults();
    elan_probe.resolution = 0x004202;
    decision_check(custom_elan_probe(0x060000, 0) == PS2PAD_ELANTECH &&
                   pad_state.XRes == 31 && pad_state.YRes == 32 &&
                   ps2tp_kind(&address) == PS2PAD_ELANTECH && address == 0x15,
                   "D-PS-22 v4 resolution and companion route");
    elan_defaults();
    elan_probe.resolution = 0xFFFFFFFFUL;
    decision_check(custom_elan_probe(0x0F2001, 0) == PS2PAD_ELANTECH &&
                   pad_state.XRes == 31 && pad_state.YRes == 31 &&
                   pad_state.CompanionAddress == 0x15, "D-PS-22 firmware companion fallback");
    syn_defaults();
    syn_case.caps = 0xC00002;
    syn_case.ext0c = 0x4000;
    decision_check(custom_syn_probe() == PS2PAD_SYNAPTICS &&
                   ps2tp_kind(&address) == PS2PAD_SYNAPTICS && address == 0x2C &&
                   Ps2PadChooseCompanion(&pad_state, 0, &route) == WH_DENIED && !route,
                   "D-PS-22 Synaptics evidence and port policy");
    ps2tp_off();
}

static void elan_readiness(void)
{
    u32 start;

    elan_defaults();
    elan_probe.late_once = 1;
    start = now_us;
    decision_check(custom_elan_probe(0x020800, 0) == PS2PAD_ELANTECH &&
                   now_us - start == 10000 && elan_probe.reads == 2 && elan_probe.stale_reads == 3,
                   "D-PS-23 wait then drain only the late status reply");
    elan_defaults();
    elan_probe.nack_reads = 1;
    start = now_us;
    decision_check(custom_elan_probe(0x020800, 0) == PS2PAD_ELANTECH &&
                   now_us - start == 50000 && elan_probe.reads == 6 && !elan_probe.drain_calls,
                   "D-PS-23 bound retries and avoid draining NACKed queries");
    elan_defaults();
    elan_probe.late_once = elan_probe.partial_reply = 1;
    refuse_delay = 1;
    start = now_us;
    decision_check(custom_elan_probe(0x020800, 0) == PS2PAD_NONE &&
                   pad_state.Probe.status == WH_PENDING && pad_state.Probe.route_uncertain &&
                   pad_state.Probe.reply_missing == 2 &&
                   now_us == start && elan_probe.used == 1 && !elan_probe.drain_calls,
                   "D-PS-23 delay refusal quarantines an acknowledged partial reply");
    refuse_delay = 0;
    elan_defaults();
    elan_probe.partial_at = elan_probe.partial_reply = 1;
    elan_probe.late_delay = 12000;
    decision_check(custom_elan_probe(0x020800, 0) == PS2PAD_NONE &&
                   pad_state.Probe.status == WH_PENDING && pad_state.Probe.route_uncertain &&
                   pad_state.Probe.reply_missing == 2 && elan_probe.reads == 1 &&
                   elan_probe.drain_calls == 1 && !elan_probe.stale_reads,
                   "D-PS-23 delayed reply debt stops the next attempt");
    elan_defaults();
    elan_probe.partial_at = 6;
    elan_probe.partial_reply = elan_probe.drain_available = 1;
    decision_check(custom_elan_probe(0x020800, 0) == PS2PAD_NONE &&
                   pad_state.Probe.status == WH_PENDING && pad_state.Probe.route_uncertain &&
                   pad_state.Probe.reply_missing == 1 && elan_probe.reads == 6 &&
                   elan_probe.drain_calls == 2 && elan_probe.stale_reads == 1,
                   "D-PS-23 sixth partial reply retains the debt left after draining");
    ps2tp_off();
}

static void elan_debounce(void)
{
    static const u8 debounce[6] = {0x84, 0xFF, 0xFF, 0x02, 0xFF, 0xFF};
    static const u8 four[6] = {0xC4, 1, 45, 0x82, 1, 50};

    elan_defaults();
    decision_check(custom_elan_probe(0x020800, 0) == PS2PAD_ELANTECH, "D-PS-24 probe");
    bytes(debounce, sizeof(debounce));
    decision_check(pad_state.WirePackets == 1 && !pad_state.Packets && !pad->ncur,
                   "D-PS-24 count debounce only on the wire");
    bytes(four, sizeof(four));
    decision_check(pad->ncur == 4 && pad_state.Packets == 1, "D-PS-24 compressed fourth finger");
    ps2tp_off();
}

static void elan_head_tail(void)
{
    static const u8 head[6] = {0x84, 1, 45, 2, 1, 50};
    static const u8 tail[6] = {0x8C, 2, 50, 0x0C, 1, 55};
    static const u8 single[6] = {0x44, 2, 50, 2, 1, 55};

    elan_defaults();
    decision_check(custom_elan_probe(0x050000, 0) == PS2PAD_ELANTECH, "D-PS-25 probe");
    bytes(tail, sizeof(tail));
    decision_check(!pad_state.Packets, "D-PS-25 ignore orphan tail");
    bytes(head, sizeof(head));
    bytes(tail, sizeof(tail));
    bytes(tail, sizeof(tail));
    decision_check(pad_state.Packets == 1 && pad->ncur == 2, "D-PS-25 consume head exactly once");
    bytes(head, sizeof(head));
    now_us += 41000;
    bytes(tail, sizeof(tail));
    decision_check(pad_state.Packets == 1, "D-PS-25 gap invalidates pending head");
    bytes(head, sizeof(head));
    bytes(single, sizeof(single));
    bytes(tail, sizeof(tail));
    decision_check(pad_state.Packets == 2 && pad->ncur == 1, "D-PS-25 incompatible frame invalidates pending head");
    ps2tp_off();
}

static void regression_elan_five_slots(void)
{
    u8 head[6] = {0, 1, 45, 0x11, 1, 50};
    static const u8 status[6] = {0, 0x1F, 0, 0x10, 0, 0};
    static const u8 lift[6] = {0, 0x1D, 0, 0x10, 0, 0};
    static const u8 motion[6] = {0x30, 1, 1, 0x52, 2, 2};
    static const u8 secondary[6] = {0xF0, 1, 1, 0x72, 0x7F, 0x80};
    static const u8 reverse[6] = {0x10, 1, 1, 0x72, 0x80, 0x7F};
    static const u8 zero[6] = {0xA0, 0, 0, 0x12, 0, 0};
    int i;

    elan_defaults();
    elan_probe.geometry = 0x3C8050;
    decision_check(custom_elan_probe(0x060000, 0) == PS2PAD_ELANTECH, "D-PS-26 probe");
    bytes(status, sizeof(status));
    bytes(motion, sizeof(motion));
    decision_check(!pad->ncur && !pad_state.MtX[0] && !pad_state.MtX[1],
                   "D-PS-26 motion cannot create coordinates");
    for (i = 1; i <= 5; i++) {
        head[3] = (u8)(0x11 | (i << 5));
        bytes(head, sizeof(head));
    }
    decision_check(pad->ncur == 5 && pad->cur[4].id == 4, "D-PS-26 all five slots reach engine");
    bytes(lift, sizeof(lift));
    bytes(motion, sizeof(motion));
    decision_check(pad->ncur == 4 && pad_state.MtX[0] == 306 && pad_state.MtX[1] == 301,
                   "D-PS-26 only known active slots move");
    bytes(secondary, sizeof(secondary));
    decision_check(pad_state.MtX[2] == 936 && pad_state.MtY[2] == pad_state.MaxY,
                   "D-PS-26 secondary moves with an invalid primary ID");
    for (i = 0; i < 32; i++) bytes(secondary, sizeof(secondary));
    decision_check(pad_state.MtX[2] == pad_state.MaxX && pad_state.MtY[2] == pad_state.MaxY,
                   "D-PS-26 weighted motion saturates at upper bounds");
    for (i = 0; i < 32; i++) bytes(reverse, sizeof(reverse));
    decision_check(pad_state.MtX[2] == 0 && pad_state.MtY[2] == 0,
                   "D-PS-26 weighted motion saturates at lower bounds");
    head[1] = head[2] = head[4] = head[5] = 0xFF;
    bytes(head, sizeof(head));
    decision_check(pad_state.MtX[4] == pad_state.MaxX && !pad_state.MtY[4],
                   "D-PS-26 HEAD coordinates use the advertised range");
    bytes(zero, sizeof(zero));
    decision_check(pad_state.MtX[4] == pad_state.MaxX && !pad_state.MtY[4],
                   "D-PS-26 zero motion leaves saturated HEAD coordinates in place");
    ps2tp_off();
}

/* Both encoded IDs zero: framed and consumed, but no contact frame and
   so no button change in either direction. */
static void elan_motion_without_id(void)
{
    static const u8 press[6] = {0x01, 0, 0, 0x10, 0, 0};
    static const u8 release[6] = {0x00, 0, 0, 0x10, 0, 0};
    static const u8 pressed_motion[6] = {0x01, 0, 0, 0x12, 0, 0};
    static const u8 released_motion[6] = {0x00, 0, 0, 0x12, 0, 0};
    ULONG wire, frames;

    elan_defaults();
    decision_check(custom_elan_probe(0x060000, 0) == PS2PAD_ELANTECH, "D-PS-26 probe");
    bytes(release, sizeof(release));
    wire = pad_state.WirePackets;
    frames = pad_state.Packets;
    bytes(pressed_motion, sizeof(pressed_motion));
    decision_check(pad->curbtn == 0 && pad_state.Packets == frames &&
                   pad_state.WirePackets == wire + 1,
                   "D-PS-26 motion without a usable ID cannot press a button");
    bytes(press, sizeof(press));
    decision_check(pad->curbtn == 1, "D-PS-26 status press");
    wire = pad_state.WirePackets;
    frames = pad_state.Packets;
    bytes(released_motion, sizeof(released_motion));
    decision_check(pad->curbtn == 1 && pad_state.Packets == frames &&
                   pad_state.WirePackets == wire + 1,
                   "D-PS-26 motion without a usable ID cannot release a button");
    ps2tp_off();
}

static void elan_suffix(void)
{
    static const u8 stream[] = {0x08, 0, 0, 0, 0x10, 0, 0};
    static const u8 no_id[] = {0, 1, 2, 0x11, 3, 4};

    model = 2;
    decision_check(ps2tp_probe(&io_, plat_mouse), "D-PS-27 ELAN probe");
    bytes(stream, 6);
    decision_check(pad_state.Count == 5 && pad_state.WireErrors == 1 &&
                   pad_state.Resyncs == 1 && !pad_state.WirePackets,
                   "D-PS-27 retain suffix and count rejected header");
    bytes(stream + 6, 1);
    decision_check(!pad_state.Count && pad_state.WirePackets == 1 && pad_state.Packets == 1,
                   "D-PS-27 recover valid frame after inserted byte");
    bytes(no_id, sizeof(no_id));
    decision_check(!pad_state.Count && pad_state.WirePackets == 2 && pad_state.Packets == 1 &&
                   pad_state.WireErrors == 1, "D-PS-27 consume framed payload with invalid ID");
    ps2tp_off();
}

static void alps_v2_setup(void)
{
    decision_check(alps_device(0x63, 0x03, 0xC8, -1, 5, 0, 10),
                   "D-PS-30 pass-through v2 probe");
    decision_check(alps_ncmd == ALPS_INIT_START + sizeof(alps_init_pass) &&
                   !memcmp(alps_commands + ALPS_INIT_START, alps_init_pass,
                           sizeof(alps_init_pass)) &&
                   alps_drained == 6 && !streaming &&
                   pad_state.MaxX == 1023 && pad_state.MaxY == 767,
                   "D-PS-30 shared v2 setup and drain");
    ev_reset();
    alps_frame(0xF8, 896, 500, 50, 0, 0);
    alps_frame(0xF8, 850, 468, 50, 0, 0);
    decision_check(ev_dz == 1 && !ev_dx && !ev_dy && !pad->ncur,
                   "D-PS-30 adapter edge latch hides the contact");
    ps2tp_off();
}

static void parity_alps_v2_delivery(void)
{
    decision_check(alps_device(0x63, 0x02, 0x28, -1, 5, 0, 10), "D-PS-34 BK2 probe");
    ev_reset();
    alps_frame(0xF8, 391, 563, 31, 0, 4);
    decision_check(pad->ncur == 1 && pad->cur[0].x == 391 && pad->cur[0].y == 563 &&
                   ev_btn == 8 && !(pad->curbtn & 4), "D-PS-34 down coordinates and back");
    alps_frame(0xF8, 391, 563, 25, 4, 4);
    decision_check(pad->ncur == 1 && ev_btn == 4 && pad->curbtn == 4,
                   "D-PS-34 hold at 25 and replace navigation with middle");
    alps_frame(0xF8, 391, 563, 24, 0, 0);
    decision_check(!pad->ncur && !ev_btn, "D-PS-34 lift and button release");
    ps2tp_off();
}

static void alps_sign_zero(void)
{
    static const u8 signed_min[] = {0x38, 0, 0};
    static const u8 small_negative[] = {0x38, 0xFE, 0xFF};

    decision_check(alps_device(0x73, 0x02, 0x0A, -1, 5, 0, 10), "D-PS-35 plain v2 probe");
    ev_reset();
    bytes(signed_min, sizeof(signed_min));
    decision_check(ev_dx == -256 && ev_dy == 256, "D-PS-35 unflagged model preserves signed minimum");

    pad_state.AFlags |= WH_PROFILE_D_PS_35_SIGN_ZERO;
    ev_reset();
    bytes(signed_min, sizeof(signed_min));
    decision_check(!ev_dx && !ev_dy, "D-PS-35 opted-in synthetic model zeros only a zero low byte");
    bytes(small_negative, sizeof(small_negative));
    decision_check(ev_dx == -2 && ev_dy == 1, "D-PS-35 opted-in model preserves other negatives");
    ps2tp_off();
}

#if PS2_FAM_ALPS_V3_V5 || PS2_FAM_ALPS_V7
static void later_pad(u8 ver, u8 byte0, u8 mask0, LONG xmax, LONG ymax)
{
    ps2tp_off();
    memset(&pad_state, 0, sizeof(pad_state));
    sink = plat_mouse;
    padbtn = stickbtn = stick_mid = 0;
    pad_state.Proto = PS2PAD_ALPS;
    pad_state.Ver = ver;
    pad_state.Byte0 = byte0; pad_state.Mask0 = mask0;
    pad_state.MaxX = xmax; pad_state.MaxY = ymax;
    pad_state.SecondTouch = 0xFF;
    Ps2PadStart(&pad_state, PTP_PAD_SEMIMT, dos_pointer, &pad_state);
}

#endif

#if PS2_FAM_ALPS_V3_V5
static void alps_profile_pair(void)
{
    static const u8 head[] = {0x9F, 0x12, 0x16, 0, 0x63, 60};
    static const u8 map[] = {0xEF, 0x08, 0x11, 0, 0, 1};
    static const u8 outside[] = {0x9F, 0x7F, 0x7F, 0, 0x33, 60};
    static const u8 dolphin[] = {0xC8, 0x12, 0x16, 0, 0x43, 60};

    later_pad(3, 0x8F, 0x8F, 1400, 1000);
    pad_state.XBits = 15; pad_state.YBits = 11;
    bytes(head, sizeof(head));
    decision_check(pad_state.MultiPacket && !pad_state.Packets, "D-PS-38 wait for bitmap");
    now_us += 41000;
    bytes(map, sizeof(map));
    decision_check(!pad_state.MultiPacket && !pad_state.Packets, "D-PS-38 gap invalidates profile head");
    bytes(head, sizeof(head));
    bytes(map, sizeof(map));
    bytes(map, sizeof(map));
    decision_check(!pad_state.MultiPacket && pad_state.Packets == 1 && pad->ncur == 2 &&
                   pad->cur[0].x == 297 && pad->cur[0].y == 355,
                   "D-PS-38 DOS/9x consumes the profile once");
    bytes(outside, sizeof(outside));
    decision_check(pad_state.Packets == 1, "D-PS-38 reject out-of-range position");

    later_pad(5, 0xC8, 0xD8, 896, 640);
    pad_state.XBits = 15; pad_state.YBits = 11;
    bytes(dolphin, sizeof(dolphin));
    decision_check(pad_state.Packets == 1 && pad->ncur == 1 &&
                   pad->cur[0].x == 402 && pad->cur[0].y == 534,
                   "D-PS-38 DOS/9x Dolphin position");
    ps2tp_off();
}
#endif

#if PS2_FAM_ALPS_V7
static void alps_v7_packets(void)
{
    static const u8 one[] = {0x4D, 0x65, 0x6E, 0xFD, 0xFF, 0xBF};
    static const u8 many[] = {0x4D, 0x65, 0x6E, 0xFD, 0xBF, 0xBF};
    static const u8 discontinuity[] = {0x58, 1, 0x40, 0x48, 0, 0};
    static const u8 idle[] = {0x48, 0, 0x40, 0x48, 0, 0};
    static const u8 stick[] = {0x48, 1, 0xFF, 0x6A, 0x0E, 0x10};

    later_pad(7, 0x48, 0x48, 0xFFF, 0x7FF);
    bytes(one, sizeof(one));
    decision_check(pad_state.Packets == 1 && pad->ncur == 1 &&
                   pad->cur[0].x == 1501 && pad->cur[0].y == 1234,
                   "D-PS-39 ignore absent second coordinate sentinel");
    bytes(discontinuity, sizeof(discontinuity));
    decision_check(pad_state.Packets == 1 && pad->ncur == 1, "D-PS-39 ignore discontinuity");
    bytes(many, sizeof(many));
    decision_check(pad_state.Packets == 2 && pad->ncur == 4, "D-PS-39 cap counted contacts at four");
    bytes(idle, sizeof(idle));
    decision_check(!pad->ncur, "D-PS-39 idle releases contacts");
    later_pad(7, 0x48, 0x48, 0xFFF, 0x7FF);
    pad_state.Stick = 1;
    ev_reset();
    bytes(stick, sizeof(stick));
    decision_check(ev_dx == -65 && ev_dy == -74 && ev_btn == 1, "D-PS-39 signed stick packet");
    ps2tp_off();
}
#endif

static void parity_stick_middle_policy(void)
{
    decision_check(alps_device(0x63, 0x03, 0xC8, -1, 5, 0, 10), "D-PS-40 DualPoint probe");
    ev_reset();
    alps_frame(0xF8, 1, 0, 127, 0, 4);
    alps_frame(0xF8, 0, 0, 0, 0, 0);
    decision_check(!ev_clicks[2] && !ev_dz && !ev_dx && !ev_dy,
                   "D-PS-40 DOS horizontal motion cancels the middle click");
    alps_frame(0xF8, 0, 8, 127, 0, 4);
    alps_frame(0xF8, 0, 0, 0, 0, 0);
    decision_check(ev_dz == 1 && !ev_clicks[2], "D-PS-40 DOS eight-count detent");
    alps_frame(0xF8, 0, 0, 127, 0, 4);
    alps_frame(0xF8, 0, 0, 0, 0, 0);
    decision_check(ev_clicks[2] == 1 && !ev_btn, "D-PS-40 DOS stationary press clicks");
    ps2tp_off();
}

struct bound_events {
    unsigned calls;
    UCHAR buttons;
};

static void bound_output(void *ctx, UCHAR buttons, LONG dx, LONG dy, SHORT wheel, SHORT pan)
{
    struct bound_events *events = ctx;

    (void)dx; (void)dy; (void)wheel; (void)pan;
    events->calls++;
    events->buttons = buttons;
}

static void dos_engine_delivery(void)
{
    static const UCHAR left[] = {0x01, 1, 50, 0x31, 1, 50};
    static const UCHAR right[] = {0x02, 2, 50, 0x31, 2, 50};
    PS2PAD a, b;
    struct bound_events first = {0, 0}, second = {0, 0};
    unsigned i;

    memset(&a, 0, sizeof(a));
    a.Proto = PS2PAD_ELANTECH;
    a.Ver = 4; a.MaxX = 3100; a.MaxY = 1920; a.XRes = 62; a.YRes = 48;
    b = a;
    Ps2PadStart(&a, 0, bound_output, &first);
    Ps2PadStart(&b, 0, bound_output, &second);
    for (i = 0; i < sizeof(left); i++) {
        Ps2PadByte(&a, left[i]);
        Ps2PadByte(&b, right[i]);
    }
    decision_check(first.calls == 1 && first.buttons == 1 &&
                   second.calls == 1 && second.buttons == 2,
                   "D-PS-01 interleaved DOS engines deliver to their own sinks");
    decision_check(a.Packets == 1 && b.Packets == 1 && a.MtX[0] == 306 && b.MtX[0] == 562,
                   "D-PS-01 interleaved DOS protocol state belongs to each pad");
    decision_check(a.DosEngine->xum == 50000 && a.DosEngine->yum == 40000 &&
                   b.DosEngine != a.DosEngine, "D-PS-22 DOS engine receives physical geometry");
    decision_check(a.DosEngine->ncur == 1 && a.DosEngine->cur[0].x == 306 &&
                   b.DosEngine->ncur == 1 && b.DosEngine->cur[0].x == 562,
                   "D-PS-22 DOS engine delivers each contact in its own geometry");
    Ps2DosReleaseEngine(&a);
    Ps2DosReleaseEngine(&b);
}

static void reprobe_bound_engine(void)
{
    static const UCHAR left[] = {0x01, 1, 50, 0x31, 1, 50};
    static const UCHAR right[] = {0x02, 2, 50, 0x31, 2, 50};
    static const struct ps2io transport = { elan_probe_send, elan_probe_read };
    PS2PAD a = {0}, b = {0};
    struct bound_events first = {0, 0}, second = {0, 0};
    unsigned i, j;

    bind_io(&transport);
    elan_defaults();
    elan_probe.fw = 0x060000;
    decision_check(Ps2PadDetect(&b, &wire, bound_output, &second) == PS2PAD_ELANTECH,
                   "D-PS-01 bind a second DOS pad");
    for (i = 0; i < 8; ++i) {
        elan_defaults();
        elan_probe.fw = 0x060000;
        decision_check(Ps2PadDetect(&a, &wire, bound_output, &first) == PS2PAD_ELANTECH &&
                       a.DosEngine && a.DosEngine != b.DosEngine,
                       "D-PS-01 repeated DOS probe reuses its engine slot");
        for (j = 0; j < sizeof(left); ++j) Ps2PadByte(&a, left[j]);
        elan_defaults();
        elan_probe.fw = 0x060000;
        elan_probe.geometry = 0;
        decision_check(Ps2PadDetect(&a, &wire, bound_output, &first) == PS2PAD_NONE &&
                       !a.DosEngine, "D-PS-01 failed reprobe releases its previous engine");
    }
    for (j = 0; j < sizeof(right); ++j) Ps2PadByte(&b, right[j]);
    decision_check(first.calls == 8 && first.buttons == 1 && second.calls == 1 &&
                   second.buttons == 2, "D-PS-01 reprobe keeps both sinks and the other slot independent");
    Ps2DosReleaseEngine(&a);
    Ps2DosReleaseEngine(&b);
}

static void delayed_alps_service(void)
{
    static const UCHAR held[] = {0xCF, 0, 0, 0x0F, 0, 0};
    static const UCHAR next[] = {0xDF, 1, 0, 0x09, 0, 60};

    decision_check(alps_test_probe(0x62, 0x02, 0x14, 1, "interleaved"),
                   "D-PS-37 delayed service probe");
    bytes(held, sizeof(held));
    now_us += 21000;
    bytes(next, sizeof(next));
    decision_check(!pad_state.Packets, "D-PS-37 IRQ receive does not flush expired ALPS packets");
    ps2tp_tick();
    decision_check(pad_state.Packets == 2 && pad->ncur == 1 && ev_btn == 1,
                   "D-PS-37 delayed service delivers expired candidate before new bytes");
    ps2tp_off();
}

/* Model ALPS command mode separately from the legacy fixture's v2
 * stream. An F6 inside command mode spells register nibble 1.
 */
static struct {
    u32 signature, command_report;
    u8 recent[5], reply[3], guest;
    unsigned used, count, resets, lost_exits, flags;
    unsigned address, address_digits, value_digits;
    int command_mode, arg, lose_exit, lose_ec_reply;
    int has_stick;
} alps_wire;

static void alps_wire_reply(u32 reply)
{
    alps_wire.reply[0] = (u8)(reply >> 16);
    alps_wire.reply[1] = (u8)(reply >> 8);
    alps_wire.reply[2] = (u8)reply;
    alps_wire.count = 3;
}

static void alps_wire_nibble(int nibble)
{
    if (alps_wire.address_digits < 4) {
        alps_wire.address = (alps_wire.address << 4) | nibble;
        ++alps_wire.address_digits;
    } else if (alps_wire.address == 0xC2C8 && ++alps_wire.value_digits == 2) {
        alps_wire.guest = (u8)(nibble & 1);
    }
}

static int alps_wire_send(u8 command)
{
    static const u8 rates[] = {10, 20, 40, 60, 80, 100, 200};
    unsigned i;
    int arg = alps_wire.arg;

    alps_wire.used = alps_wire.count = 0;
    alps_wire.arg = 0;
    memmove(alps_wire.recent + 1, alps_wire.recent, sizeof(alps_wire.recent) - 1);
    alps_wire.recent[0] = command;
    if (command == 0xFF && !arg) {
        ++alps_wire.resets;
        alps_wire.command_mode = alps_wire.guest = 0;
        alps_wire_reply(0xAA0000);
        alps_wire.count = 2;
        return 0;
    }
    if (arg) {
        if (alps_wire.command_mode && alps_wire.address_digits <= 4) {
            if (arg == 0xE8) alps_wire_nibble(11 + command);
            else for (i = 0; i < sizeof(rates); ++i)
                if (rates[i] == command) alps_wire_nibble(3 + i);
        }
        return 0;
    }
    if (command == 0xE8 || command == 0xF3) {
        alps_wire.arg = command;
        return 0;
    }
    if (command == 0xEA && ((alps_wire.lose_exit & 3) == 1 ||
        ((alps_wire.lose_exit & 3) == 2 && (alps_wire.guest || alps_wire.lost_exits)))) {
        ++alps_wire.lost_exits;
        if (alps_wire.lose_exit & 4) alps_wire.command_mode = 0;
        return -1;
    }
    if (!alps_wire.command_mode && command == 0xEC &&
        alps_wire.recent[1] == 0xEC && alps_wire.recent[2] == 0xEC) {
        alps_wire.command_mode = 1;
        alps_wire.address_digits = 5;
        return 0;
    }
    if (alps_wire.command_mode) {
        switch (command) {
        case 0xEA:
            alps_wire.command_mode = 0;
            return 0;
        case 0xEC:
            alps_wire.address_digits = alps_wire.value_digits = alps_wire.address = 0;
            return 0;
        case 0xE9:
            if (alps_wire.recent[1] == 0xEC && alps_wire.recent[2] == 0xEC &&
                alps_wire.recent[3] == 0xEC) {
                if (!alps_wire.lose_ec_reply) alps_wire_reply(alps_wire.command_report);
            } else if (alps_wire.signature == 0x730350 &&
                       alps_wire.recent[1] == 10 && alps_wire.recent[2] == 0xF3 &&
                       alps_wire.recent[3] == 10 && alps_wire.recent[4] == 0xF3) {
                alps_wire.flags |= 2;
                alps_wire_reply(0x000024);
            } else if (alps_wire.address_digits == 4) {
                unsigned address = alps_wire.address;
                if (address == 0x0144 || address == 0xC2D9) alps_wire.flags |= 1;
                alps_wire_reply(((u32)address << 8) |
                    (address == 0xC2C8 && alps_wire.has_stick ? 0x80 | alps_wire.guest : 0));
            }
            return 0;
        case 0xF0: alps_wire_nibble(0); break;
        case 0xF6: alps_wire_nibble(1); break;
        case 0xE7: alps_wire_nibble(2); break;
        case 0xF2: alps_wire_nibble(10); alps_wire.count = 1; alps_wire.reply[0] = 0; break;
        case 0xE6: alps_wire_nibble(15); break;
        }
        return 0;
    }
    if (command == 0xE9) {
        int repeated = alps_wire.recent[1] == alps_wire.recent[2] &&
                       alps_wire.recent[2] == alps_wire.recent[3];
        alps_wire_reply(repeated && alps_wire.recent[1] == 0xE7 ? alps_wire.signature : 10);
    }
    return 0;
}

static int alps_wire_read(u32 timeout)
{
    (void)timeout;
    return alps_wire.used < alps_wire.count ? alps_wire.reply[alps_wire.used++] : -1;
}

static int alps_wire_probe(u32 signature, u32 ec, int lose_exit, int lose_ec_reply, int has_stick)
{
    static const struct ps2io transport = {alps_wire_send, alps_wire_read};

    memset(&alps_wire, 0, sizeof(alps_wire));
    alps_wire.signature = signature;
    alps_wire.command_report = ec;
    alps_wire.lose_exit = lose_exit;
    alps_wire.lose_ec_reply = lose_ec_reply;
    alps_wire.has_stick = has_stick;
    return ps2tp_probe(&transport, plat_mouse);
}

static void parity_alps_wire_admission(void)
{
    int found;

    found = alps_wire_probe(0x73030A, 0x880790, 0, 0, 0);
#if PS2_FAM_ALPS_V3_V5
    decision_check(found && pad_state.Ver == 3 && alps_wire.flags == 1 && !alps_wire.command_mode,
                   "D-PS-38 DOS wire admits Pinnacle with v3/v5 enabled");
#else
    decision_check(!found && pad_state.Probe.version == 3 && !alps_wire.flags &&
                   pad_state.Probe.status == WH_UNSUPPORTED && !alps_wire.command_mode,
                   "D-PS-38 DOS wire refuses Pinnacle with v3/v5 disabled");
#endif

    found = alps_wire_probe(0x730350, 0x730100, 0, 0, 0);
#if PS2_FAM_ALPS_V3_V5
    decision_check(found && pad_state.Ver == 5 && alps_wire.flags == 2 && !alps_wire.command_mode,
                   "D-PS-38 DOS wire admits Dolphin with v3/v5 enabled");
#else
    decision_check(!found && pad_state.Probe.version == 5 && !alps_wire.flags &&
                   pad_state.Probe.status == WH_UNSUPPORTED && !alps_wire.command_mode,
                   "D-PS-38 DOS wire refuses Dolphin with v3/v5 disabled");
#endif

    found = alps_wire_probe(0x73030A, 0x88B900, 0, 0, 0);
#if PS2_FAM_ALPS_V7
    decision_check(found && pad_state.Ver == 7 && alps_wire.flags == 1 && !alps_wire.command_mode,
                   "D-PS-39 DOS wire admits v7 with family enabled");
#else
    decision_check(!found && pad_state.Probe.version == 7 && !alps_wire.flags &&
                   pad_state.Probe.status == WH_UNSUPPORTED && !alps_wire.command_mode,
                   "D-PS-39 DOS wire refuses v7 with family disabled");
#endif
    ps2tp_off();
}

#if PS2_FAM_ALPS_V3_V5
static void parity_alps_exclusions(void)
{
    static const u32 signatures[] = {0x33020A, 0x730014};
    static const char *labels[] = {
        "D-PS-28 DOS v1 exclusion overrides a valid Pinnacle command report",
        "D-PS-28 DOS v6 exclusion overrides a valid Pinnacle command report"
    };
    unsigned i;

    for (i = 0; i < sizeof(signatures) / sizeof(signatures[0]); ++i) {
        decision_check(!alps_wire_probe(signatures[i], 0x880790, 0, 0, 0), labels[i]);
        decision_check(pad_state.Probe.family == PS2PAD_ALPS &&
                       pad_state.Probe.identity == signatures[i] &&
                       pad_state.Probe.version == (i == 0 ? 1 : 6) &&
                       pad_state.Probe.status == WH_UNSUPPORTED && !alps_wire.flags &&
                       !alps_wire.command_mode,
                       "D-PS-56 DOS retains typed ALPS identity on refusal");
    }
}
#endif

static void inconclusive_alps(void)
{
    decision_check(!alps_wire_probe(0x123456, 0, 0, 0, 0) &&
                   pad_state.Probe.status == WH_ABSENT && !pad_state.Probe.family &&
                   !alps_wire.command_mode,
                   "D-PS-56 complete unclassified ALPS knock is inconclusive");
    ps2tp_off();
}

static void regression_alps_lost_exit(void)
{
    int exit_applied;

    /* The same missing ACK can mean the pad never executed EA or that
     * it changed mode and the reply was lost. Later exits also lose ACKs.
     */
    for (exit_applied = 0; exit_applied <= 4; exit_applied += 4) {
        decision_check(!alps_wire_probe(0x73020A, 0x880790, 1 | exit_applied, 0, 0) &&
                       alps_wire.lost_exits >= 2 && alps_wire.resets == 1 &&
                       !alps_wire.command_mode && !alps_wire.guest &&
                       pad_state.Probe.family == PS2PAD_ALPS &&
                       pad_state.Probe.identity == 0x73020A &&
                       pad_state.Probe.status == WH_IO && !pad_state.Probe.route_uncertain,
                       "D-PS-31 DOS persistent EC/EA failure recovers hardware through reset");
#if PS2_FAM_ALPS_V3_V5
        decision_check(!alps_wire_probe(0x73030A, 0x880890, 2 | exit_applied, 0, 1) &&
                       alps_wire.lost_exits >= 2 && alps_wire.resets == 2 &&
                       !alps_wire.command_mode && !alps_wire.guest &&
                       pad_state.Probe.family == PS2PAD_ALPS &&
                       pad_state.Probe.identity == 0x73030A &&
                       pad_state.Probe.status == WH_IO && !pad_state.Probe.route_uncertain,
                       "D-PS-32 DOS persistent v3 guest exit failure resets the route");
#endif
    }
    ps2tp_off();
}

#ifdef PKG_HID
static void syn_guest_capture(void)
{
    static const u8 ack[] = {0x84, 0xFA, 1, 0xC4, 2, 3};
    static const u8 reply[] = {0x84, 0xAA, 4, 0xC4, 5, 6};
    static const u8 flags[] = {0x84, 0x01, 7, 0xC4, 8, 9};
    static const u8 motion[] = {0x84, 0x08, 10, 0xC4, 4, 5};
    static const u8 pad_packet[] = {0x80, 0x33, 40, 0xC0, 0x20, 0x30};

    model = 1;
    decision_check(ps2tp_probe(&io_, plat_mouse) && pad_state.Stick, "D-PS-57 guest-capable Synaptics");
    report_count = 0;
    ev_reset();
    bytes(ack, sizeof(ack));
    bytes(reply, sizeof(reply));
    bytes(flags, sizeof(flags));
    decision_check(!report_count && !ev_n, "D-PS-57 exclude wrapped replies and malformed guest flags");
    bytes(motion, sizeof(motion));
    decision_check(report_count == 1 && !memcmp(report_bytes, motion, sizeof(motion)) &&
                   ev_dx == 4 && ev_dy == -5, "D-PS-57 capture and deliver validated guest motion");
    bytes(pad_packet, sizeof(pad_packet));
    decision_check(report_count == 2 && !memcmp(report_bytes, pad_packet, sizeof(pad_packet)),
                   "D-PS-57 retain native pad capture");
    ps2tp_off();
}
#endif

int main(void)
{
    dos_engine_delivery();
    parity_alps_wire_admission();
#if PS2_FAM_ALPS_V3_V5
    parity_alps_exclusions();
#endif
    regression_alps_lost_exit();
    delayed_alps_service();
    elan_suffix();
    reprobe();
    counts();
    identity();
    extra_capabilities();
    regression_syn_geometry();
    clickpads();
    wired_buttons();
    sentinel();
    hysteresis();
    agm_state();
    deferred_syn_loss();
    agm_resync();
    inconclusive_alps();
    parity_syn_edge_policy();
    syn_suffix();
#ifdef PKG_HID
    syn_guest_capture();
#endif
    elan_write_guard();
    elan_samples();
    elan_reply_ownership();
    elan_caps();
    elan_bounds();
    reprobe_bound_engine();
    companion_metadata();
    elan_readiness();
    elan_debounce();
    elan_head_tail();
    regression_elan_five_slots();
    elan_motion_without_id();
    parity_alps_v2_delivery();
    parity_stick_middle_policy();
    alps_v2_setup();
    alps_sign_zero();
#if PS2_FAM_ALPS_V3_V5
    alps_profile_pair();
#endif
#if PS2_FAM_ALPS_V7
    alps_v7_packets();
#endif
    puts("DOS/9x decision fixtures passed");
    return 0;
}
