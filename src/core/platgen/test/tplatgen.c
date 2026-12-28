/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>

#include "platgen.h"
#include "winapi.h"

#define ROWS(a) (sizeof(a) / sizeof((a)[0]))
#define MARKED (PLAT_CAP_VALID | PLAT_CAP_BUS)
/* The words the DOS and 386 images with input code publish. The platform's
   PLAT_CAPS_DOS and PLAT_CAPS_386 are its client-free words. */
#define CAPS_DOS_INPUT 0x8000001FUL
#define CAPS_386_INPUT 0x80000013UL

struct word_case {
    const char *name;
    struct platgen_word word;
    enum platgen_gen expected;
};

static const struct word_case word_cases[] = {
    { "absent before unreadable", { PLATGEN_DOS, 0, 0, 0, 0, 0, 0, 0 },
      PLATGEN_ABSENT },
    { "present but unreadable", { PLATGEN_DOS, 1, 0, 1, 0x0123, MARKED, 0, 0 },
      PLATGEN_UNKNOWN },
    { "0120 before marker", { PLATGEN_VXD386, 1, 1, 0, 0x0120, MARKED, 0, 0 },
      PLATGEN_INPUT },
    { "0121 at marker", { PLATGEN_VXD386, 1, 1, 0, 0x0121, MARKED, 0, 0 },
      PLATGEN_UNKNOWN },
    { "VALID clear before DOS switch", { PLATGEN_DOS, 1, 1, 1, 0x0122,
      PLAT_CAP_BUS | PLAT_CAP_INPUT, OPT_NOKBC, 0 }, PLATGEN_INPUT },
    { "BUS clear with INPUT clear", { PLATGEN_VXD9X, 1, 1, 0, 0x0122,
      PLAT_CAP_VALID | PLAT_CAP_INTREE_I2C, 0, 0 }, PLATGEN_UNKNOWN },
    { "BUS clear with INPUT set", { PLATGEN_VXD9X, 1, 1, 0, 0x0122,
      PLAT_CAP_VALID | PLAT_CAP_INPUT, 0, 0 }, PLATGEN_INPUT },
    { "0121 with bit 4 undefined", { PLATGEN_VXD9X, 1, 1, 0, 0x0121,
      PLAT_CAPS_VXD, 0, 0 }, PLATGEN_UNKNOWN },
    { "0121 DOS with NOKBC", { PLATGEN_DOS, 1, 1, 1, 0x0121,
      CAPS_DOS_INPUT, OPT_NOKBC, 0 }, PLATGEN_INPUT },
    { "0122 DOS with unreadable NOKBC", { PLATGEN_DOS, 1, 1, 0, 0x0122,
      CAPS_DOS_INPUT, OPT_NOKBC, 0 }, PLATGEN_INPUT },
    { "0122 386 with NOKBC", { PLATGEN_VXD386, 1, 1, 1, 0x0122,
      CAPS_386_INPUT, OPT_NOKBC, 0 }, PLATGEN_INPUT },
    { "0122 9x INPUT with NOKBC", { PLATGEN_VXD9X, 1, 1, 1, 0x0122,
      MARKED | PLAT_CAP_INPUT, OPT_NOKBC, 0 }, PLATGEN_INPUT },
    { "0122 DOS with in-tree client and INPUT clear",
      { PLATGEN_DOS, 1, 1, 0, 0x0122, PLAT_CAPS_VXD, 0, 0 }, PLATGEN_INTERIM },
    { "0122 before DOS client-free floor", { PLATGEN_DOS, 1, 1, 0, 0x0122,
      MARKED | PLAT_CAP_RING | PLAT_CAP_EXT, 0, 0 }, PLATGEN_UNKNOWN }
};

static const struct word_case shipped_words[] = {
    { "DOS 1F", { PLATGEN_DOS, 1, 1, 1, 0x0122, CAPS_DOS_INPUT, 0, 0 },
      PLATGEN_INPUT },
    { "DOS 1F with NOKBC", { PLATGEN_DOS, 1, 1, 1, 0x0122,
      CAPS_DOS_INPUT, OPT_NOKBC, 0 }, PLATGEN_INTERIM },
    { "DOS 3F", { PLATGEN_DOS, 1, 1, 1, 0x0122,
      CAPS_DOS_INPUT | PLAT_CAP_I2C_SUFFIX, 0, 0 }, PLATGEN_INPUT },
    { "DOS 3F with NOKBC", { PLATGEN_DOS, 1, 1, 1, 0x0122,
      CAPS_DOS_INPUT | PLAT_CAP_I2C_SUFFIX, OPT_NOKBC, 0 }, PLATGEN_INTERIM },
    { "PLAT.386 13", { PLATGEN_VXD386, 1, 1, 0, 0x0122, CAPS_386_INPUT, 0, 0 },
      PLATGEN_INPUT },
    { "PLAT.VXD 12", { PLATGEN_VXD9X, 1, 1, 0, 0x0122, PLAT_CAPS_VXD, 0, 0 },
      PLATGEN_INTERIM },
    { "PLAT.VXD 32", { PLATGEN_VXD9X, 1, 1, 0, 0x0122,
      PLAT_CAPS_VXD | PLAT_CAP_I2C_SUFFIX, 0, 0 }, PLATGEN_INTERIM },
    { "PLAT.386 02", { PLATGEN_VXD386, 1, 1, 0, 0x0122, MARKED, 0, 0 },
      PLATGEN_CLIENT_FREE },
    { "PLAT.386 22", { PLATGEN_VXD386, 1, 1, 0, 0x0122,
      MARKED | PLAT_CAP_I2C_SUFFIX, 0, 0 }, PLATGEN_CLIENT_FREE },
    { "PLAT.VXD 02", { PLATGEN_VXD9X, 1, 1, 0, 0x0122, MARKED, 0, 0 },
      PLATGEN_CLIENT_FREE },
    { "PLAT.VXD 22", { PLATGEN_VXD9X, 1, 1, 0, 0x0122,
      MARKED | PLAT_CAP_I2C_SUFFIX, 0, 0 }, PLATGEN_CLIENT_FREE },
    { "DOS 0E at 0123", { PLATGEN_DOS, 1, 1, 0, 0x0123,
      MARKED | PLAT_CAP_RING | PLAT_CAP_EXT, 0, 0 }, PLATGEN_CLIENT_FREE },
    { "DOS 2E at 0123", { PLATGEN_DOS, 1, 1, 0, 0x0123,
      MARKED | PLAT_CAP_RING | PLAT_CAP_EXT | PLAT_CAP_I2C_SUFFIX, 0, 0 },
      PLATGEN_CLIENT_FREE }
};

static const struct {
    const char *name;
    unsigned char ps2, smb, hidi;
    unsigned char has_input;
} nt_inputs[] = {
    { "no input images", 0, 0, 0, 0 },
    { "platps2", 1, 0, 0, 1 },
    { "platsmb", 0, 1, 0, 1 },
    { "plathidi", 0, 0, 1, 1 },
    { "platps2+platsmb", 1, 1, 0, 1 },
    { "platps2+plathidi", 1, 0, 1, 1 },
    { "platsmb+plathidi", 0, 1, 1, 1 },
    { "platps2+platsmb+plathidi", 1, 1, 1, 1 }
};

static const struct {
    const char *name;
    unsigned char platnt, plati2c, unreadable;
    enum platgen_gen expected[2];
} nt_contexts[] = {
    { "no platnt or plati2c", 0, 0, 0, { PLATGEN_ABSENT, PLATGEN_INPUT } },
    { "plati2c", 0, 1, 0, { PLATGEN_CLIENT_FREE, PLATGEN_INPUT } },
    { "platnt", 1, 0, 0, { PLATGEN_DEVELOPMENT, PLATGEN_DEVELOPMENT } },
    { "platnt+plati2c", 1, 1, 0, { PLATGEN_DEVELOPMENT, PLATGEN_DEVELOPMENT } },
    { "unreadable", 0, 0, 1, { PLATGEN_UNKNOWN, PLATGEN_UNKNOWN } },
    { "unreadable+plati2c", 0, 1, 1, { PLATGEN_UNKNOWN, PLATGEN_UNKNOWN } },
    { "unreadable+platnt", 1, 0, 1, { PLATGEN_UNKNOWN, PLATGEN_UNKNOWN } },
    { "unreadable+platnt+plati2c", 1, 1, 1, { PLATGEN_UNKNOWN, PLATGEN_UNKNOWN } }
};

static const struct {
    const char *name;
    unsigned long opts, opts2;
    int input[4];
} switches[] = {
    { "none", 0, 0, { 1, 1, 1, 1 } },
    { "NOPS2", 0, OPT2_NOPS2, { 1, 1, 1, 1 } },
    { "NOTP", 0, OPT2_NOTP, { 1, 1, 1, 1 } },
    { "NOSMB", 0, OPT2_NOSMB, { 1, 0, 1, 1 } },
    { "NOPS2+NOTP", 0, OPT2_NOPS2 | OPT2_NOTP, { 1, 1, 1, 1 } },
    { "NOPS2+NOSMB", 0, OPT2_NOPS2 | OPT2_NOSMB, { 1, 0, 1, 1 } },
    { "NOTP+NOSMB", 0, OPT2_NOTP | OPT2_NOSMB, { 1, 0, 1, 1 } },
    { "NOPS2+NOTP+NOSMB", 0, OPT2_NOPS2 | OPT2_NOTP | OPT2_NOSMB, { 1, 0, 1, 1 } },
    { "NOKBC", OPT_NOKBC, 0, { 1, 1, 1, 1 } },
    { "NOKBC+NOPS2", OPT_NOKBC, OPT2_NOPS2, { 1, 1, 1, 1 } },
    { "NOKBC+NOTP", OPT_NOKBC, OPT2_NOTP, { 1, 1, 1, 1 } },
    { "NOKBC+NOSMB", OPT_NOKBC, OPT2_NOSMB, { 1, 0, 1, 1 } },
    { "NOKBC+NOPS2+NOTP", OPT_NOKBC, OPT2_NOPS2 | OPT2_NOTP, { 0, 1, 1, 0 } },
    { "NOKBC+NOPS2+NOSMB", OPT_NOKBC, OPT2_NOPS2 | OPT2_NOSMB, { 1, 0, 1, 1 } },
    { "NOKBC+NOTP+NOSMB", OPT_NOKBC, OPT2_NOTP | OPT2_NOSMB, { 1, 0, 1, 1 } },
    { "all", OPT_NOKBC, OPT2_NOPS2 | OPT2_NOTP | OPT2_NOSMB, { 0, 0, 1, 0 } }
};

static const struct {
    const char *name;
    enum platgen_gen gen;
    int expected[4];
} generations[] = {
    { "ABSENT", PLATGEN_ABSENT, { 0, 0, 0, 0 } },
    { "INPUT", PLATGEN_INPUT, { 1, 1, 1, 1 } },
    { "INTERIM", PLATGEN_INTERIM, { 0, 0, 1, 0 } },
    { "CLIENT_FREE", PLATGEN_CLIENT_FREE, { 0, 0, 0, 0 } },
    { "DEVELOPMENT", PLATGEN_DEVELOPMENT, { 1, 1, 1, 1 } },
    { "UNKNOWN", PLATGEN_UNKNOWN, { 1, 1, 1, 1 } }
};

static const struct {
    const char *name;
    enum platgen_fn fn;
} functions[] = {
    { "PS2", PLATGEN_FN_PS2 }, { "SMBus", PLATGEN_FN_SMBUS },
    { "I2C", PLATGEN_FN_I2C }, { "touch pad", PLATGEN_FN_TOUCHPAD }
};


/* The W0 PS/2 gates, with the DOS ring reader enabled. */
static const struct {
    const char *name;
    struct platgen_word word;
    enum platgen_gen gen;
    int ps2;
} w0_cases[] = {
    { "DOS 0121 INPUT", { PLATGEN_DOS, 1, 1, 1, 0x0121, CAPS_DOS_INPUT, 0, 0 },
      PLATGEN_INPUT, 1 },
    { "DOS 0121 NOKBC", { PLATGEN_DOS, 1, 1, 1, 0x0121, CAPS_DOS_INPUT, OPT_NOKBC, 0 },
      PLATGEN_INPUT, 1 },
    { "DOS 0121 all switches", { PLATGEN_DOS, 1, 1, 1, 0x0121, CAPS_DOS_INPUT,
      OPT_NOKBC, OPT2_NOPS2 | OPT2_NOTP | OPT2_NOSMB }, PLATGEN_INPUT, 1 },
    { "DOS unmarked NOKBC", { PLATGEN_DOS, 1, 1, 1, 0x0120, 0x0FUL,
      OPT_NOKBC, OPT2_NOPS2 | OPT2_NOTP }, PLATGEN_INPUT, 1 },
    { "DOS VALID clear", { PLATGEN_DOS, 1, 1, 1, 0x0122, 0x1FUL,
      OPT_NOKBC, OPT2_NOPS2 | OPT2_NOTP }, PLATGEN_INPUT, 1 },
    { "DOS short control block", { PLATGEN_DOS, 1, 0, 0, 0x0122, MARKED, 0, 0 },
      PLATGEN_UNKNOWN, 1 },
    { "DOS 0122 1F", { PLATGEN_DOS, 1, 1, 1, 0x0122, CAPS_DOS_INPUT, 0, 0 },
      PLATGEN_INPUT, 1 },
    { "DOS 0122 1F NOKBC", { PLATGEN_DOS, 1, 1, 1, 0x0122, CAPS_DOS_INPUT, OPT_NOKBC, 0 },
      PLATGEN_INTERIM, 0 },
    { "DOS 0122 01 NOKBC", { PLATGEN_DOS, 1, 1, 1, 0x0122, 0x80000001UL, OPT_NOKBC, 0 },
      PLATGEN_INTERIM, 0 },
    { "DOS 0122 INPUT clear plus undefined bit",
      { PLATGEN_DOS, 1, 1, 0, 0x0122, MARKED | 0x100UL, 0, 0 }, PLATGEN_UNKNOWN, 0 },
    { "DOS 0123 0E", { PLATGEN_DOS, 1, 1, 0, 0x0123, 0x8000000EUL, 0, 0 },
      PLATGEN_CLIENT_FREE, 0 },
    { "DOS 0123 2E", { PLATGEN_DOS, 1, 1, 0, 0x0123, 0x8000002EUL, 0, 0 },
      PLATGEN_CLIENT_FREE, 0 },
    { "386 0122 13", { PLATGEN_VXD386, 1, 1, 0, 0x0122, CAPS_386_INPUT, 0, 0 },
      PLATGEN_INPUT, 1 },
    { "386 0122 02", { PLATGEN_VXD386, 1, 1, 0, 0x0122, MARKED, 0, 0 },
      PLATGEN_CLIENT_FREE, 0 },
    { "386 0122 22", { PLATGEN_VXD386, 1, 1, 0, 0x0122, 0x80000022UL, 0, 0 },
      PLATGEN_CLIENT_FREE, 0 },
    { "386 undefined bit with INPUT and BUS clear",
      { PLATGEN_VXD386, 1, 1, 0, 0x0122, PLAT_CAP_VALID | 0x100UL, 0, 0 }, PLATGEN_UNKNOWN, 0 },
    { "386 absent", { PLATGEN_VXD386, 0, 0, 0, 0, 0, 0, 0 }, PLATGEN_ABSENT, 0 },
    { "386 absent probe or bad signature",
      { PLATGEN_VXD386, 1, 0, 0, 0x0122, MARKED, 0, 0 }, PLATGEN_UNKNOWN, 1 },
    { "386 0121", { PLATGEN_VXD386, 1, 1, 0, 0x0121, MARKED, 0, 0 },
      PLATGEN_UNKNOWN, 1 },
    { "386 0121 uses INPUT switches", { PLATGEN_VXD386, 1, 1, 1, 0x0121,
      MARKED, OPT_NOKBC, OPT2_NOPS2 | OPT2_NOTP | OPT2_NOSMB }, PLATGEN_UNKNOWN, 0 },
    { "386 below marker", { PLATGEN_VXD386, 1, 1, 0, 0x0120, MARKED, 0, 0 },
      PLATGEN_INPUT, 1 },
    { "386 VALID clear", { PLATGEN_VXD386, 1, 1, 0, 0x0122, PLAT_CAP_BUS, 0, 0 },
      PLATGEN_INPUT, 1 }
};

static const struct {
    const char *name;
    struct platgen_nt nt;
    unsigned served; /* Bits in the order of enum platgen_fn. */
} nt_serves[] = {
    { "platnt", { 1, 0, 0, 0, 0, 0 }, 15 },
    { "platps2", { 0, 1, 0, 0, 0, 0 }, 9 },
    { "platsmb", { 0, 0, 1, 0, 0, 0 }, 2 },
    { "plathidi", { 0, 0, 0, 1, 0, 0 }, 4 },
    { "plati2c", { 0, 0, 0, 0, 1, 0 }, 0 },
    { "PS2 unreadable", { 0, 0, 0, 0, 0, 1U << PLATGEN_FN_PS2 }, 1 },
    { "SMBus unreadable", { 0, 0, 0, 0, 0, 1U << PLATGEN_FN_SMBUS }, 2 },
    { "I2C unreadable", { 0, 0, 0, 0, 0, 1U << PLATGEN_FN_I2C }, 4 },
    { "touch pad unreadable", { 0, 0, 0, 0, 0, 1U << PLATGEN_FN_TOUCHPAD }, 8 },
    { "platnt and I2C unreadable", { 1, 0, 0, 0, 0, 1U << PLATGEN_FN_I2C }, 15 },
    { "platps2 and I2C unreadable", { 0, 1, 0, 0, 0, 1U << PLATGEN_FN_I2C }, 13 }
};

static const char *const readability[] = { "unreadable", "readable" };

static const struct platgen_floor floors[] = {
    { PLATGEN_C_RDCHDRV, PLATGEN_L_W0, 2, 8 },
    { PLATGEN_C_RDCHDRV, PLATGEN_L_STEPB, 4, 6 },
    { PLATGEN_C_RDCHID386, PLATGEN_L_STEPB, 3, 7 }
};

static const struct {
    const char *name;
    unsigned count;
    unsigned char component, level;
    unsigned long ms, ls;
    int expected;
} floor_cases[] = {
    { "ms below despite ls above", ROWS(floors), PLATGEN_C_RDCHID386,
      PLATGEN_L_STEPB, 2, 8, 0 },
    { "ms above despite ls below", ROWS(floors), PLATGEN_C_RDCHID386,
      PLATGEN_L_STEPB, 4, 6, 1 },
    { "equal ms and below ls", ROWS(floors), PLATGEN_C_RDCHID386,
      PLATGEN_L_STEPB, 3, 6, 0 },
    { "equal ms and equal ls", ROWS(floors), PLATGEN_C_RDCHID386,
      PLATGEN_L_STEPB, 3, 7, 1 },
    { "equal ms and above ls", ROWS(floors), PLATGEN_C_RDCHID386,
      PLATGEN_L_STEPB, 3, 8, 1 },
    { "W0 floor", ROWS(floors), PLATGEN_C_RDCHDRV, PLATGEN_L_W0, 2, 8, 1 },
    { "Step B floor above W0", ROWS(floors), PLATGEN_C_RDCHDRV,
      PLATGEN_L_STEPB, 2, 8, 0 },
    { "missing component", ROWS(floors), PLATGEN_C_RDCHIDVXD,
      PLATGEN_L_STEPB, 5, 8, 0 },
    { "missing level", ROWS(floors), PLATGEN_C_RDCHID386, PLATGEN_L_W0, 5, 8, 0 },
    { "entry beyond count", ROWS(floors) - 1, PLATGEN_C_RDCHID386,
      PLATGEN_L_STEPB, 5, 8, 0 },
    { "empty table", 0, PLATGEN_C_RDCHDRV, PLATGEN_L_W0, 5, 8, 0 }
};

static int check(const char *group, const char *name, int actual, int expected)
{
    if (actual == expected)
        return 1;
    printf("FAIL %s / %s (expected %d, got %d)\n", group, name, expected, actual);
    return 0;
}

static unsigned test_words(void)
{
    unsigned i, j;
    struct platgen_word w;
    char name[100];

    for (i = 0; i < ROWS(word_cases); ++i)
        if (!check("word", word_cases[i].name,
                   platgen_classify_word(&word_cases[i].word), word_cases[i].expected))
            return 0;

    for (i = 0; i < ROWS(shipped_words); ++i)
        for (j = 0; j <= 25; ++j) {
            w = shipped_words[i].word;
            if (j)
                w.caps |= 1UL << (j + 5);
            sprintf(name, "%s / undefined bit variant %u", shipped_words[i].name, j);
            if (!check("word", name, platgen_classify_word(&w), shipped_words[i].expected))
                return 0;
        }
    return ROWS(word_cases) + ROWS(shipped_words) * 26;
}

static unsigned test_nt(void)
{
    unsigned i, j;
    struct platgen_nt n;
    char name[100];

    for (i = 0; i < ROWS(nt_contexts); ++i) {
        n.platnt = nt_contexts[i].platnt;
        n.plati2c = nt_contexts[i].plati2c;
        n.unreadable_mask = nt_contexts[i].unreadable;
        for (j = 0; j < ROWS(nt_inputs); ++j) {
            n.platps2 = nt_inputs[j].ps2;
            n.platsmb = nt_inputs[j].smb;
            n.plathidi = nt_inputs[j].hidi;
            sprintf(name, "%s / %s", nt_contexts[i].name, nt_inputs[j].name);
            if (!check("NT", name, platgen_classify_nt(&n),
                       nt_contexts[i].expected[nt_inputs[j].has_input]))
                return 0;
        }
    }
    return ROWS(nt_contexts) * ROWS(nt_inputs);
}

static unsigned test_serves(void)
{
    unsigned i, j, k, r;
    int expected;
    struct platgen_word w = { PLATGEN_VXD386, 1, 1, 0, 0x0122, CAPS_386_INPUT, 0, 0 };
    char name[100];

    for (i = 0; i < ROWS(generations); ++i)
        for (j = 0; j < ROWS(functions); ++j) {
            sprintf(name, "%s / %s / NULL", generations[i].name, functions[j].name);
            if (!check("serves", name,
                       platgen_serves(generations[i].gen, functions[j].fn, NULL),
                       generations[i].expected[j]))
                return 0;
            for (r = 0; r < ROWS(readability); ++r) {
                w.opts_readable = (unsigned char)r;
                for (k = 0; k < ROWS(switches); ++k) {
                    w.opts = switches[k].opts;
                    w.opts2 = switches[k].opts2;
                    expected = generations[i].expected[j];
                    if (w.opts_readable && generations[i].gen == PLATGEN_INPUT)
                        expected = switches[k].input[j];
                    sprintf(name, "%s / %s / %s / %s", generations[i].name,
                            functions[j].name, readability[r], switches[k].name);
                    if (!check("serves", name,
                               platgen_serves(generations[i].gen, functions[j].fn, &w),
                               expected))
                        return 0;
                }
            }
        }
    return ROWS(generations) * ROWS(functions) * (1 + ROWS(readability) * ROWS(switches));
}

static unsigned test_w0(void)
{
    unsigned i;

    for (i = 0; i < ROWS(w0_cases); ++i) {
        const struct platgen_word *w = &w0_cases[i].word;
        enum platgen_gen g = platgen_classify_word(w);

        if (!check("W0 generation", w0_cases[i].name, g, w0_cases[i].gen) ||
            !check("W0 PS2", w0_cases[i].name,
                   platgen_serves(g, PLATGEN_FN_PS2, w), w0_cases[i].ps2))
            return 0;
        if (g == PLATGEN_UNKNOWN || (w->family == PLATGEN_DOS && g == PLATGEN_INPUT)) {
            if (!check("W0 touch pad", w0_cases[i].name,
                       platgen_serves(g, PLATGEN_FN_TOUCHPAD, w), w0_cases[i].ps2) ||
                !check("W0 SMBus", w0_cases[i].name,
                       platgen_serves(g, PLATGEN_FN_SMBUS, w), w0_cases[i].ps2) ||
                !check("W0 I2C", w0_cases[i].name,
                       platgen_serves(g, PLATGEN_FN_I2C, w), 1))
                return 0;
        }
    }
    return ROWS(w0_cases);
}

static unsigned test_nt_serves(void)
{
    unsigned i, j;

    for (i = 0; i < ROWS(nt_serves); ++i) {
        const struct platgen_nt *n = &nt_serves[i].nt;

        if (n->unreadable_mask &&
            !check("NT unreadable generation", nt_serves[i].name,
                   platgen_classify_nt(n), PLATGEN_UNKNOWN))
            return 0;
        for (j = 0; j < ROWS(functions); ++j) {
            enum platgen_fn f = functions[j].fn;
            if (!check(functions[j].name, nt_serves[i].name, platgen_serves_nt(n, f),
                       (nt_serves[i].served & (1U << f)) != 0))
                return 0;
        }
    }
    return ROWS(nt_serves);
}

static unsigned test_floors(void)
{
    unsigned i;
    int actual;

    for (i = 0; i < ROWS(floor_cases); ++i) {
        actual = platgen_at_level(floors, floor_cases[i].count,
                                  floor_cases[i].component, floor_cases[i].level,
                                  floor_cases[i].ms, floor_cases[i].ls);
        if (!check("floor", floor_cases[i].name, actual, floor_cases[i].expected))
            return 0;
    }
    return ROWS(floor_cases);
}

int main(void)
{
    unsigned words, nt, serves, floor, w0, nt_functions;

    w0 = test_w0();
    if (!w0)
        return 1;
    nt_functions = test_nt_serves();
    if (!nt_functions)
        return 1;

    words = test_words();
    if (!words)
        return 1;
    nt = test_nt();
    if (!nt)
        return 1;
    serves = test_serves();
    if (!serves)
        return 1;
    floor = test_floors();
    if (!floor)
        return 1;

    printf("PASS %u rows (%u word, %u NT, %u serves, %u floor, %u W0, %u NT ownership)\n",
           words + nt + serves + floor + w0 + nt_functions,
           words, nt, serves, floor, w0, nt_functions);
    return 0;
}
