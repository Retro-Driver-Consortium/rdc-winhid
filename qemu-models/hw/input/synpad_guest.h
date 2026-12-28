/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * A TrackPoint behind synpad's pass-through port. The commands, register
 * addresses and variant codes follow Linux v6.12
 * drivers/input/mouse/trackpoint.c and trackpoint.h, and the packet wrapping
 * follows synaptics.c.
 *
 * -device synpad,id=tp,guest=ibm    (alps elan nxp jyt-syn syn jyt-ndt)
 * qom-set /machine/peripheral/tp stick "dx,dy,buttons"    (dy positive: up;
 *     buttons bit 0 left, 1 right, 2 middle)
 * qom-get /machine/peripheral/tp stick-log    the register writes and toggles
 *     the guest made, "reg=value" and "reg^mask", oldest first
 *
 * Without guest= the pad has no pass-through port and behaves as before.
 */
#ifndef HW_INPUT_SYNPAD_GUEST_H
#define HW_INPUT_SYNPAD_GUEST_H

typedef struct SynGuest {
    uint8_t variant;            /* 0: none */
    bool enabled;
    uint8_t regs[256];
    uint8_t cmd[3];             /* the bytes of an E2 command so far */
    int ncmd;                   /* 0: not inside E2 */
    bool arg;                   /* F3 or E8 waiting for its argument */
    GString *log;
} SynGuest;

static const char *const syn_guest_variants[] = {
    "ibm", "alps", "elan", "nxp", "jyt-syn", "syn", "jyt-ndt",
};

static void syn_guest_defaults(SynGuest *g)
{
    static const uint8_t at[] = { 0x4a, 0x4d, 0x60, 0x57, 0x58, 0x59, 0x5c, 0x5a, 0x5e, 0x5d, 0x5f };
    static const uint8_t is[] = { 0x80, 0x06, 0x61, 0x0a, 0xff, 0x14, 0x08, 0xff, 0x26, 0x87, 0x05 };
    unsigned i;

    memset(g->regs, 0, sizeof(g->regs));
    for (i = 0; i < sizeof(at); i++) {
        g->regs[at[i]] = is[i];
    }
    g->regs[0x4b] = 0x33;       /* button information: three buttons */
    g->enabled = false;
    g->ncmd = 0;
    g->arg = false;
}

/* One byte from the host; reply holds up to three bytes, returns how many. */
static int syn_guest_byte(SynGuest *g, uint8_t b, uint8_t *reply)
{
    reply[0] = 0xfa;
    if (g->ncmd) {
        g->cmd[g->ncmd - 1] = b;
        if (g->ncmd == 1 && b != 0x81 && b != 0x47 && b != 0x7f) {
            g->ncmd = 0;                            /* read a register */
            reply[1] = g->regs[b];
            return 2;
        }
        if (g->ncmd == 1 && b == 0x7f) {
            g->ncmd = 0;
            syn_guest_defaults(g);
            reply[1] = 0x3b;
            return 2;
        }
        if (g->ncmd == 3) {
            if (g->cmd[0] == 0x81) {
                g->regs[g->cmd[1]] = g->cmd[2];
                g_string_append_printf(g->log, "%02x=%02x ", g->cmd[1], g->cmd[2]);
            } else {
                g->regs[g->cmd[1]] ^= g->cmd[2];
                g_string_append_printf(g->log, "%02x^%02x ", g->cmd[1], g->cmd[2]);
            }
            g->ncmd = 0;
            return 1;
        }
        g->ncmd++;
        return 1;
    }
    if (g->arg) {
        g->arg = false;
        return 1;
    }
    switch (b) {
    case 0xe1:
        reply[1] = g->variant;
        reply[2] = 0x0e;
        return 3;
    case 0xe2:
        g->ncmd = 1;
        return 1;
    case 0xf4:
        g->enabled = true;
        return 1;
    case 0xf5: case 0xf6:
        g->enabled = false;
        return 1;
    case 0xf3: case 0xe8:
        g->arg = true;
        return 1;
    case 0xf2:
        reply[1] = 0x00;
        return 2;
    case 0xff:
        syn_guest_defaults(g);
        reply[1] = 0xaa;
        reply[2] = 0x00;
        return 3;
    case 0xe6: case 0xe7: case 0xea:
        return 1;
    default:
        reply[0] = 0xfe;
        return 1;
    }
}

#endif
