/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>

#include "coexist.h"
#include "platgen.h"

#define ROWS(a) (sizeof(a) / sizeof((a)[0]))

static void read_word(const struct platgen_word *w, struct hid_coexist_facts *f)
{
    memset(f, 0, sizeof(*f));
    f->plat_present = w->present;
    f->plat_valid = w->readable;
    f->version = w->version;
    f->caps = w->caps;
    f->opts = w->opts;
    f->opts2 = (unsigned)w->opts2;
}

/* Present 9x words, in enum platgen_reason order. */
static const int reason_holds[][2] = {
    { PLATGEN_I2C_HOLD_NONE, PLATGEN_I2C_HOLD_NONE },     /* NONE */
    { -1, -1 },                                         /* ABSENT */
    { PLATGEN_I2C_HOLD_OLD, PLATGEN_I2C_HOLD_NO_BUS },    /* UNREADABLE */
    { PLATGEN_I2C_HOLD_OLD, PLATGEN_I2C_HOLD_OLD },       /* BELOW_MARKER */
    { PLATGEN_I2C_HOLD_OLD, PLATGEN_I2C_HOLD_NO_BUS },    /* VALID_CLEAR */
    { PLATGEN_I2C_HOLD_INPUT, PLATGEN_I2C_HOLD_INPUT },   /* INPUT_SET */
    { PLATGEN_I2C_HOLD_OLD, PLATGEN_I2C_HOLD_OLD },       /* BIT4_UNDEFINED */
    { PLATGEN_I2C_HOLD_NO_BUS, PLATGEN_I2C_HOLD_NO_BUS }, /* BUS_CLEAR */
    { PLATGEN_I2C_HOLD_CLIENT, PLATGEN_I2C_HOLD_CLIENT }, /* INTREE_CLIENT */
    { -1, -1 },                                         /* DOS_BEFORE_CLIENT_FREE */
    { PLATGEN_I2C_HOLD_INPUT, PLATGEN_I2C_HOLD_INPUT }    /* OPTS_UNREADABLE */
};
static const struct {
    const char *name;
    struct platgen_word word;
    enum platgen_reason reason;
    enum platgen_i2c_hold hold;
} reasons[] = {
    { "absent old", { PLATGEN_VXD9X, 0, 0, 0, 0, 0, 0, 0 },
      PLATGEN_REASON_ABSENT, PLATGEN_I2C_HOLD_OLD },
    { "no bus: unreadable", { PLATGEN_VXD9X, 1, 0, 0, 0x0122, 0x80000002UL, 0, 0 },
      PLATGEN_REASON_UNREADABLE, PLATGEN_I2C_HOLD_NO_BUS },
    { "old: below marker", { PLATGEN_VXD9X, 1, 1, 1, 0x0120, 0x80000002UL, 0, 0 },
      PLATGEN_REASON_BELOW_MARKER, PLATGEN_I2C_HOLD_OLD },
    { "valid clear", { PLATGEN_VXD9X, 1, 1, 1, 0x0122, 0x00000002UL, 0, 0 },
      PLATGEN_REASON_VALID_CLEAR, PLATGEN_I2C_HOLD_NO_BUS },
    { "input: present", { PLATGEN_VXD9X, 1, 1, 1, 0x0122, 0x80000003UL, 0, 0 },
      PLATGEN_REASON_INPUT_SET, PLATGEN_I2C_HOLD_INPUT },
    { "bit 4 undefined", { PLATGEN_VXD9X, 1, 1, 1, 0x0121, 0x80000012UL, 0, 0 },
      PLATGEN_REASON_BIT4_UNDEFINED, PLATGEN_I2C_HOLD_OLD },
    { "bus clear", { PLATGEN_VXD9X, 1, 1, 1, 0x0122, 0x80000010UL, 0, 0 },
      PLATGEN_REASON_BUS_CLEAR, PLATGEN_I2C_HOLD_NO_BUS },
    { "client: in-tree", { PLATGEN_VXD9X, 1, 1, 1, 0x0122, 0x80000012UL, 0, 0 },
      PLATGEN_REASON_INTREE_CLIENT, PLATGEN_I2C_HOLD_CLIENT },
    { "DOS before client-free", { PLATGEN_DOS, 1, 1, 1, 0x0122, 0x80000002UL, 0, 0 },
      PLATGEN_REASON_DOS_BEFORE_CLIENT_FREE, PLATGEN_I2C_HOLD_NO_BUS },
    { "bus clear: 9x input set", { PLATGEN_VXD9X, 1, 1, 1, 0x0122, 0x80000001UL, 0, 0 },
      PLATGEN_REASON_BUS_CLEAR, PLATGEN_I2C_HOLD_NO_BUS },
    { "input: DOS before bit 4", { PLATGEN_DOS, 1, 1, 0, 0x0121, 0x80000003UL, OPT_NOKBC, 0 },
      PLATGEN_REASON_INPUT_SET, PLATGEN_I2C_HOLD_INPUT },
    { "DOS options unreadable", { PLATGEN_DOS, 1, 1, 0, 0x0122, 0x80000003UL, OPT_NOKBC, 0 },
      PLATGEN_REASON_OPTS_UNREADABLE, PLATGEN_I2C_HOLD_INPUT },
    { "none: client-free", { PLATGEN_VXD9X, 1, 1, 0, 0x0122, 0x80000002UL, 0, 0 },
      PLATGEN_REASON_NONE, PLATGEN_I2C_HOLD_NONE },
    { "old: unreadable below the floor", { PLATGEN_VXD9X, 1, 0, 0, 0x0121, 0, 0, 0 },
      PLATGEN_REASON_UNREADABLE, PLATGEN_I2C_HOLD_OLD },
    { "no bus: absent and unreadable", { PLATGEN_VXD9X, 0, 0, 0, 0x0122, 0x80000012UL, 0, 0 },
      PLATGEN_REASON_ABSENT, PLATGEN_I2C_HOLD_NO_BUS },
    { "client: absent with in-tree bit", { PLATGEN_VXD9X, 0, 1, 1, 0x0122, 0x80000013UL, 0, 0 },
      PLATGEN_REASON_ABSENT, PLATGEN_I2C_HOLD_CLIENT },
    { "none: absent with input bit", { PLATGEN_VXD9X, 0, 1, 1, 0x0122, 0x80000003UL, 0, 0 },
      PLATGEN_REASON_ABSENT, PLATGEN_I2C_HOLD_NONE },
    { "input: 9x options unreadable", { PLATGEN_VXD9X, 1, 1, 0, 0x0122, 0x80000003UL, 0, 0 },
      PLATGEN_REASON_OPTS_UNREADABLE, PLATGEN_I2C_HOLD_INPUT }
};

static int test_reasons(void)
{
    struct hid_coexist_facts f;
    unsigned i;

    for (i = 0; i < ROWS(reasons); ++i) {
        enum platgen_reason reason = platgen_reason_word(&reasons[i].word);
        enum platgen_i2c_hold hold = platgen_i2c_hold(&reasons[i].word);
        if (reasons[i].word.family == PLATGEN_VXD9X) {
            read_word(&reasons[i].word, &f);
            if ((int)hold != (int)hid_plat_i2c_hold(&f)) {
                printf("FAIL %s: hold %d differs from 9x coexist\n", reasons[i].name, hold);
                return 0;
            }
        }
        if (reason != reasons[i].reason || hold != reasons[i].hold) {
            printf("FAIL %s: reason %d expected %d, hold %d expected %d\n",
                   reasons[i].name, reason, reasons[i].reason, hold, reasons[i].hold);
            return 0;
        }
    }
    printf("PASS %u reason rows\n", (unsigned)ROWS(reasons));
    return 1;
}

int main(void)
{
    static const unsigned versions[] = { 0x0120, 0x0121, 0x0122, 0x0123 };
    static const unsigned long bits[] = { 1, 2, 4, 0x10, 0x20, 0x80000000UL };
    static const unsigned o2bits[] = { OPT2_NOPS2, OPT2_NOTP, OPT2_NOSMB };
    static const enum platgen_fn fn[] = {
        PLATGEN_FN_PS2, PLATGEN_FN_SMBUS, PLATGEN_FN_TOUCHPAD, PLATGEN_FN_I2C
    };
    struct platgen_word w = { PLATGEN_VXD9X, 1, 1, 1, 0, 0, 0, 0 };
    struct hid_coexist_facts f;
    enum platgen_gen g;
    unsigned v, c, k, o, i, rows = 0, diffs[4] = { 0, 0, 0, 0 };
    unsigned hold_diffs = 0, reason_diffs = 0;
    unsigned family, flags, serves_rows[3] = { 0, 0, 0 };
    unsigned serves_diffs[3] = { 0, 0, 0 };
    enum hid_i2c_hold hold;
    int expected[4], reasons_ok;

    for (v = 0; v < ROWS(versions); ++v)
    for (c = 0; c < (1U << ROWS(bits)); ++c)
    for (k = 0; k < 2; ++k)
    for (o = 0; o < (1U << ROWS(o2bits)); ++o) {
        enum platgen_reason reason;
        enum platgen_i2c_hold gate;

        w.version = (unsigned short)versions[v];
        w.caps = 0;
        w.opts = k ? OPT_NOKBC : 0;
        w.opts2 = 0;
        for (i = 0; i < ROWS(bits); ++i)
            if (c & (1U << i))
                w.caps |= bits[i];
        for (i = 0; i < ROWS(o2bits); ++i)
            if (o & (1U << i))
                w.opts2 |= o2bits[i];
        read_word(&w, &f);
        expected[0] = hid_plat_drives_ps2(&f);
        expected[1] = hid_plat_carries_input(&f) && !(f.opts2 & OPT2_NOSMB);
        expected[2] = hid_plat_carries_input(&f) && !(f.opts2 & OPT2_NOTP);
        hold = hid_plat_i2c_hold(&f);
        gate = platgen_i2c_hold(&w);
        reason = platgen_reason_word(&w);
        if ((unsigned)reason >= ROWS(reason_holds) ||
            (int)gate != reason_holds[reason][w.version >= PLATFLOOR_BIT4])
            ++reason_diffs;
        if ((int)gate != (int)hold)
            ++hold_diffs;
        expected[3] = hold != HID_I2C_HOLD_NONE;
        g = platgen_classify_word(&w);
        for (i = 0; i < ROWS(fn); ++i)
            if (platgen_serves(g, fn[i], &w) != expected[i])
                ++diffs[i];
        ++rows;
        for (family = PLATGEN_DOS; family <= PLATGEN_VXD9X; ++family) {
            struct platgen_word word = w;

            word.family = (unsigned char)family;
            /* 9x equivalence covers the present, fully read differential rows. */
            for (flags = family == PLATGEN_VXD9X ? 7 : 0; flags < 8; ++flags) {
                word.present = (flags & 1) != 0;
                word.readable = (flags & 2) != 0;
                word.opts_readable = (flags & 4) != 0;
                g = platgen_classify_word(&word);
                if ((platgen_i2c_hold(&word) == PLATGEN_I2C_HOLD_NONE) !=
                    !platgen_serves(g, PLATGEN_FN_I2C, &word))
                    ++serves_diffs[family];
                ++serves_rows[family];
            }
        }
    }
    reasons_ok = test_reasons();
    printf("9x rows %u: PS2 diffs %u, SMBus %u, touch pad %u, I2C %u, I2C hold %u\n",
           rows, diffs[0], diffs[1], diffs[2], diffs[3], hold_diffs);
    printf("9x reason-to-hold diffs %u\n", reason_diffs);
    printf("I2C hold vs serves: DOS %u/%u, 386 %u/%u, 9x %u/%u differences\n",
           serves_diffs[0], serves_rows[0], serves_diffs[1], serves_rows[1],
           serves_diffs[2], serves_rows[2]);
    return diffs[0] || diffs[1] || diffs[2] || diffs[3] || hold_diffs ||
           reason_diffs || serves_diffs[0] || serves_diffs[1] || serves_diffs[2] ||
           !reasons_ok;
}
