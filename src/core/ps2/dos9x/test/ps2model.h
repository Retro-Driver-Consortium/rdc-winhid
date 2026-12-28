/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Auxiliary device model shared by the protocol and DOS handoff fixtures. */
static int model;                   /* 1 Synaptics, 2 ELAN, 3 HP Mini, 4 ALPS, 5 NAV50, 6 single-finger */
static u8 alps_e7[3], alps_e6[3], alps_commands[128];
static int alps_ncmd, alps_nak, alps_drained, alps_f5s;
static int alps_run, alps_rep, alps_guest, alps_selected, alps_guest_queries;
static int drain_mode, draining, drains;
static u32 drain_start, drain_time[2];
static u8 outq[8];
static int on, op;
static int argfor;                  /* the command whose argument comes next */
static int e8n, e6n, f8;
static u8 e8v, f8q;
static int mode, agm, streaming, n_cmds;
static int unsupported_syn, competing_elan, quiet_refused, defaults_refused;
static int reset_refused, reset_attempts;
static int syn_major, syn_extended;
static int guest_enable_refused, guest_enables;
static int guest_model, guest_queries, guest_nread;
static u8 guest_bytes[23];
static u8 regs[256];

static void put(u8 b) { outq[on++] = b; }

static void info(void)
{
    u8 q = e8v;
    if (model == 4 && e8n == 1 && q == 0 && alps_run == 3) {
        const u8 *r = alps_rep == 0xE6 ? alps_e6 : alps_e7;
        if (alps_rep == 0xEC) { put(0x88); put(0x07); put(0x90); }
        else { put(r[0]); put(r[1]); put(r[2]); }
    } else if (model >= 5 && e8n == 4) {
        switch (q) {
        case 0x00: put(0x02); put(0x47); put(0x17); break;
        case 0x02: put(0xD0); put(0x47); put(0x31); break;
        case 0x03: put(0x01); put(0xC0); put(0xB1); break;
        case 0x08: put(85); put(0x80); put(94); break;
        case 0x09: put(0xA4); put(0); put(0); break;
        case 0x0C: put(model == 5 ? 0x0A : 0x02); put(0); put(0); break;
        case 0x0D: put(175); put(0x5E); put(144); break;      /* 5612 x 4618 */
        default: put(0); put(0); put(0);
        }
    } else if (model == 3 && e8n == 4) {
        switch (q) {
        case 0x00: put(0x04); put(0x47); put(0x17); break;     /* identify: 7.4, model 1 */
        case 0x02: put(0xD0); put(0x47); put(0x33); break;     /* caps: extended, 5 requests, multifinger, palm */
        case 0x03: put(0x01); put(0xC0); put(0xB1); break;     /* model: new absolute format */
        case 0x08: put(85); put(0x80); put(64); break;
        case 0x09: put(0xE4); put(0x00); put(0x00); break;
        case 0x0C: put(0x02); put(0x00); put(0x00); break;     /* max dimensions only: no clickpad, no AGM */
        case 0x0D: put(171); put(0x00); put(139); break;       /* 5472 x 4448 */
        default: put(0); put(0); put(0);
        }
    } else if (unsupported_syn && model == 1 && e6n >= 3) {
        competing_elan++;
        put(0x3C); put(0x03); put(0xC8);
    } else if (model == 1 && e8n == 4) {
        switch (q) {
        case 0x00: put(0x01); put(0x47); put((u8)(0x10 | (syn_major ? syn_major : 8))); break;     /* identify: major 8 */
        case 0x02: put(syn_major && !syn_extended ? 0 : 0xD0); put(0x47); put(0x83); break;     /* caps: extended, 5 requests, pass-through, multifinger, palm */
        case 0x03: put(0x01); put(0x6B); put(unsupported_syn ? 0 : 0x80); break;     /* model: new absolute format */
        case 0x08: put(85); put(0x80); put(94); break;         /* resolution */
        case 0x0C: put(0x1A); put(0x40); put(0x00); break;     /* clickpad, AGM, max dimensions, InterTouch */
        case 0x0D: put(175); put(0x00); put(143); break;       /* 5600 x 4576 */
        default: put(0); put(0); put(0);
        }
    } else if (model == 2 && f8) {
        switch (f8q) {
        case 0x00: put(0x7B); put(0xB8); put(0xD0); break;     /* 3000 x 2000 */
        case 0x02: put(0x00); put(15); put(10); break;
        case 0x04: put(0x00); put(0x44); put(0x00); break;
        case 0x03: put(0x00); put(0x00); put(0x00); break;
        default: put(0); put(0); put(0);
        }
    } else if (model == 2 && e8n == 4 && e8v == 0x01) {
        put(0x46); put(0x1F); put(0x01);                        /* firmware: IC 6 -> v4, clickpad */
    } else if (model == 2 && e6n >= 3) {
        put(0x3C); put(0x03); put(0xC8);
    } else {
        put(0x00); put(0x02); put(0x64);
    }
    e8n = 0; e8v = 0; e6n = 0; f8 = 0; alps_run = 0;
}

static int dev_cmd(u8 c)
{
    n_cmds++;
    draining = 0;
    guest_nread = 0;
    on = op = 0;
    if ((c == 0xF5 && quiet_refused) || (c == 0xF6 && defaults_refused)) return -1;
    if (c == 0xFF) {
        reset_attempts++;
        if (reset_refused) return -1;
    }
    if (model == 4) {
        if (alps_ncmd < (int)sizeof(alps_commands)) alps_commands[alps_ncmd] = c;
        if (alps_ncmd++ == alps_nak) return -1;
        if (c == 0xE6 || c == 0xE7 || c == 0xEC) {
            alps_run = alps_rep == c ? alps_run + 1 : 1;
            alps_rep = c;
        } else if (c != 0xE9 && c != 0xF5) {
            alps_run = 0;
        }
        if (c != 0xF5) alps_f5s = 0;
    }
    if (c == 0xFF) {
        mode = agm = streaming = argfor = e8n = e6n = 0;
        put(0xFA); put(0xAA); put(0x00);
        return 0;
    }
    if (argfor) {
        int a = argfor;
        argfor = 0;
        if (a == 0xE8) { e8v = (u8)((e8v << 2) | (c & 3)); e8n++; }
        if (a == 0xF3) {
            if (model == 1 && guest_model && !(guest_model == 5 && guest_queries) &&
                c == 0x28 && e8n == 4 && e8v == 0xE1) {
                static const u8 replies[18] = {
                    0x84, 0xFA, 0, 0xC4, 0, 0,
                    0x84, 0x03, 0, 0xC4, 0, 0,
                    0x84, 0x42, 0, 0xC4, 0, 0
                };
                static const u8 suffix[] = {0x27, 0x30, 0xC0, 0x10, 0x21};
                unsigned i, first = sizeof(guest_bytes) - sizeof(replies);

                guest_queries++;
                for (i = 0; i < sizeof(replies); i++) guest_bytes[first + i] = replies[i];
                if (guest_model == 2) guest_bytes[first + 1] = 0xFC;
                if (guest_model >= 4) guest_bytes[first + 7] = 0x01;    /* IBM; 5: this once */
                guest_nread = (int)sizeof(replies);
                if (guest_model == 3) {
                    for (i = 0; i < sizeof(suffix); i++) guest_bytes[i] = suffix[i];
                    guest_nread += sizeof(suffix);
                }
            }
            if (model == 1 && c == 0x28 && e8n == 4 && e8v == 0xF4) {
                guest_enables++;
                if (guest_enable_refused == 1) return -1;
#if !defined(PS2_TRACE_H) || defined(PS2_CONTROLLER_DECISIONS)
                if (guest_enable_refused != 3) {
                    static const u8 reply[] = {0x84, 0xFA, 0, 0xC4, 0, 0};
                    unsigned i;

                    for (i = 0; i < sizeof(reply); i++)
                        guest_bytes[sizeof(guest_bytes) - sizeof(reply) + i] = reply[i];
                    if (guest_enable_refused == 2)
                        guest_bytes[sizeof(guest_bytes) - sizeof(reply) + 1] = 0xFC;
                    guest_nread = sizeof(reply);
                }
#endif
            }
            if ((model == 1 || model == 3 || model >= 5) && c == 0x14 && e8n == 4) mode = e8v;
            if ((model == 1 || model == 5) && c == 0xC8 && e8n == 4 && e8v == 3) agm = 1;
            e8n = 0; e8v = 0;
        }
        if (a == 0xF8) { f8q = c; f8 = 1; regs[0] = c; }
        put(0xFA);
        return 0;
    }
    switch (c) {
    case 0xE1:
        if (model == 4 && alps_guest && alps_selected) {
            alps_guest_queries++;
            put(0xFA); put(alps_guest == 2 ? 0xff : alps_guest == 3 ? 0x01 : 0x03); put(0x42);
            return 0;
        }
        break;
    case 0xE8: case 0xF3: case 0xF8: argfor = c; break;
    case 0xE6: if (model != 4) { if (!f8) { e6n++; e8n = 0; e8v = 0; } else f8 = 0; } break;
    case 0xE9: put(0xFA); info(); return 0;
    case 0xF4: streaming = 1; break;
    case 0xF5:
        streaming = 0;
        if (model == 4 && alps_guest && alps_run == 3)
            alps_selected = alps_rep == 0xE7;
        if (model == 4 && ++alps_f5s == 1 && alps_run == 3 && (alps_rep == 0xE6 || alps_rep == 0xE7)) {
            alps_run = 0;
            draining = 1;
            drains++;
            drain_start = now_us;
            put(0xFA);
            if (drain_mode != 1) {
                put(0x08); put(1);
                if (!drain_mode) put(2);
            }
            return 0;
        }
        break;
    case 0xF6: mode = 0; agm = 0; e6n = e8n = 0; streaming = 0; break;
    }
    put(0xFA);
    return 0;
}

static int io_cmd(u8 c)
{
    dev_cmd(c);
    if (op < on && outq[op] == 0xFA) { op++; return 0; }
    return -1;
}

static int io_read(u32 ms)
{
    if (draining) {
        if (op == on) now_us += ms * 1000;
        else {
            now_us += 30000;
            alps_drained++;
        }
        drain_time[drains - 1] = (now_us - drain_start) / 1000;
    } else {
        now_us += 200;
    }
    if (op < on) return outq[op++];
    if (guest_nread) return guest_bytes[sizeof(guest_bytes) - guest_nread--];
    return -1;
}
