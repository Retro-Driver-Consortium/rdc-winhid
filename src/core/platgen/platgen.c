/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "platgen.h"
#include "winapi.h"

static enum platgen_reason bus_reason(const struct platgen_word *w)
{
    if (w->version < PLATFLOOR_BIT4)
        return PLATGEN_REASON_BIT4_UNDEFINED;
    if (!(w->caps & PLAT_CAP_BUS))
        return PLATGEN_REASON_BUS_CLEAR;
    if (w->caps & PLAT_CAP_INTREE_I2C)
        return PLATGEN_REASON_INTREE_CLIENT;
    return PLATGEN_REASON_NONE;
}

enum platgen_gen platgen_classify_word(const struct platgen_word *w)
{
    enum platgen_reason bus;

    if (!w->present)
        return PLATGEN_ABSENT;
    if (!w->readable)
        return PLATGEN_UNKNOWN;
    if (w->version < PLATFLOOR_MARKER || !(w->caps & PLAT_CAP_VALID))
        return PLATGEN_INPUT;

    if (w->caps & PLAT_CAP_INPUT) {
        /* Step A DOS uses the ring for its I2C pointer under /NOKBC. */
        if (w->family == PLATGEN_DOS && w->version >= PLATFLOOR_BIT4 &&
            w->opts_readable && (w->opts & OPT_NOKBC))
            return PLATGEN_INTERIM;
        return PLATGEN_INPUT;
    }

    bus = bus_reason(w);
    if (bus == PLATGEN_REASON_INTREE_CLIENT)
        return PLATGEN_INTERIM;
    if (bus != PLATGEN_REASON_NONE)
        return PLATGEN_UNKNOWN;

    /* Earlier DOS pairs cannot attest that the in-tree client is gone. */
    if (w->family == PLATGEN_DOS && w->version < PLATFLOOR_DOS_CLIENT_FREE)
        return PLATGEN_UNKNOWN;
    return PLATGEN_CLIENT_FREE;
}

enum platgen_reason platgen_reason_word(const struct platgen_word *w)
{
    enum platgen_reason bus;

    if (!w->present)
        return PLATGEN_REASON_ABSENT;
    if (!w->readable)
        return PLATGEN_REASON_UNREADABLE;
    if (w->version < PLATFLOOR_MARKER)
        return PLATGEN_REASON_BELOW_MARKER;
    if (!(w->caps & PLAT_CAP_VALID))
        return PLATGEN_REASON_VALID_CLEAR;

    bus = bus_reason(w);
    /* The shipped 9x I2C gate checks the interface before input ownership. */
    if (w->family == PLATGEN_VXD9X && bus != PLATGEN_REASON_NONE)
        return bus;

    if (w->caps & PLAT_CAP_INPUT) {
        if (!w->opts_readable &&
            (w->family != PLATGEN_DOS || w->version >= PLATFLOOR_BIT4))
            return PLATGEN_REASON_OPTS_UNREADABLE;
        return PLATGEN_REASON_INPUT_SET;
    }

    if (bus != PLATGEN_REASON_NONE)
        return bus;
    if (w->family == PLATGEN_DOS && w->version < PLATFLOOR_DOS_CLIENT_FREE)
        return PLATGEN_REASON_DOS_BEFORE_CLIENT_FREE;
    return PLATGEN_REASON_NONE;
}

enum platgen_gen platgen_classify_nt(const struct platgen_nt *n)
{
    if (n->unreadable_mask)
        return PLATGEN_UNKNOWN;
    if (n->platnt)
        return PLATGEN_DEVELOPMENT;
    if (n->platps2 || n->platsmb || n->plathidi)
        return PLATGEN_INPUT;
    if (n->plati2c)
        return PLATGEN_CLIENT_FREE;
    return PLATGEN_ABSENT;
}

enum platgen_i2c_hold platgen_i2c_hold(const struct platgen_word *w)
{
    enum platgen_reason bus;

    if (w->family != PLATGEN_VXD9X) {
        switch (platgen_classify_word(w)) {
        case PLATGEN_ABSENT:
        case PLATGEN_CLIENT_FREE:
            return PLATGEN_I2C_HOLD_NONE;
        case PLATGEN_INPUT:
            return PLATGEN_I2C_HOLD_INPUT;
        case PLATGEN_INTERIM:
            return PLATGEN_I2C_HOLD_CLIENT;
        default:
            return PLATGEN_I2C_HOLD_NO_BUS;
        }
    }

    bus = bus_reason(w);

    if (bus == PLATGEN_REASON_BIT4_UNDEFINED)
        return PLATGEN_I2C_HOLD_OLD;
    if (!w->readable || !(w->caps & PLAT_CAP_VALID) ||
        bus == PLATGEN_REASON_BUS_CLEAR)
        return PLATGEN_I2C_HOLD_NO_BUS;
    if (bus == PLATGEN_REASON_INTREE_CLIENT)
        return PLATGEN_I2C_HOLD_CLIENT;
    if (w->present && (w->caps & PLAT_CAP_INPUT))
        return PLATGEN_I2C_HOLD_INPUT;
    return PLATGEN_I2C_HOLD_NONE;
}

static int input_serves(enum platgen_fn f, const struct platgen_word *w)
{
    unsigned long ps2_off = OPT2_NOPS2 | OPT2_NOTP;

    if (!w || w->family == PLATGEN_DOS || !w->opts_readable)
        return 1;
    if (f == PLATGEN_FN_SMBUS)
        return !(w->opts2 & OPT2_NOSMB);
    if (w->family == PLATGEN_VXD9X) {
        if (f == PLATGEN_FN_TOUCHPAD)
            return !(w->opts2 & OPT2_NOTP);
        ps2_off = OPT2_NOPS2;
    }
    if (f == PLATGEN_FN_PS2 || f == PLATGEN_FN_TOUCHPAD)
        return !(w->opts & OPT_NOKBC) || (w->opts2 & ps2_off) != ps2_off;
    return 1;
}

int platgen_serves(enum platgen_gen g, enum platgen_fn f,
                   const struct platgen_word *w)
{
    unsigned floor;

    switch (g) {
    case PLATGEN_ABSENT:
    case PLATGEN_CLIENT_FREE:
        return 0;
    case PLATGEN_INTERIM:
        return f == PLATGEN_FN_I2C;
    case PLATGEN_INPUT:
        return input_serves(f, w);
    case PLATGEN_UNKNOWN:
        if (f == PLATGEN_FN_I2C || !w || !w->present || !w->readable ||
            !(w->caps & PLAT_CAP_VALID) || (w->caps & PLAT_CAP_INPUT))
            return 1;
        floor = w->family == PLATGEN_VXD9X ? PLATFLOOR_MARKER : PLATFLOOR_BIT4;
        if (w->version >= floor)
            return 0;
        return input_serves(f, w);
    default:
        return 1;
    }
}

int platgen_serves_nt(const struct platgen_nt *n, enum platgen_fn f)
{
    if (n->platnt || (n->unreadable_mask & (1U << f)))
        return 1;
    switch (f) {
    case PLATGEN_FN_PS2:
    case PLATGEN_FN_TOUCHPAD:
        return n->platps2 != 0;
    case PLATGEN_FN_SMBUS:
        return n->platsmb != 0;
    case PLATGEN_FN_I2C:
        return n->plathidi != 0;
    default:
        return 1;
    }
}

int platgen_at_level(const struct platgen_floor *table, unsigned count,
                     unsigned char component, unsigned char level,
                     unsigned long ms, unsigned long ls)
{
    unsigned i;

    for (i = 0; i < count; ++i)
        if (table[i].component == component && table[i].level == level)
            return ms > table[i].version_ms ||
                   (ms == table[i].version_ms && ls >= table[i].version_ls);
    return 0;
}
