/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "kbdmerge.h"

static unsigned char *slot(unsigned char *set, unsigned key, unsigned char *bit)
{
    *bit = (unsigned char)(1U << (key & 7));
    return &set[key >> 3];
}

int kbm_ps2(struct kbd_merge *m, unsigned char code)
{
    unsigned char *mine, *other, bit;
    unsigned e0, key;

    /* 00 and FF are overrun indications: whatever was open is lost. */
    if (code == 0 || code == 0xff) {
        m->prefix = m->e1_left = 0;
        return KBM_PASS;
    }
    if (m->e1_left) {
        --m->e1_left;
        return KBM_PASS;
    }
    if (code == 0xe1) {
        m->prefix = 0;
        m->e1_left = 2;
        return KBM_PASS;
    }
    if (code == 0xe0) {
        m->prefix = 1;
        return KBM_PASS;
    }
    e0 = m->prefix;
    m->prefix = 0;
    /* The fake shifts around the grey keys are no key. */
    if (e0 && ((code & 0x7f) == 0x2a || (code & 0x7f) == 0x36)) return KBM_PASS;
    key = (code & 0x7fU) + (e0 ? 128U : 0U);
    mine = slot(m->ps2, key, &bit);
    other = slot(m->i2c, key, &bit);
    if (!(code & 0x80)) {
        *mine |= bit;
        return KBM_PASS;
    }
    *mine &= (unsigned char)~bit;
    if (!m->keyboards || !(*other & bit)) return KBM_PASS;
    return e0 ? 0xaa : KBM_DROP;
}

int kbm_i2c(struct kbd_merge *m, const unsigned char *sc, unsigned n)
{
    unsigned char *mine, *other, bit, code;
    unsigned key;

    if (n != 1 && !(n == 2 && sc[0] == 0xe0)) return 1;
    code = sc[n - 1];
    key = (code & 0x7fU) + (n == 2 ? 128U : 0U);
    mine = slot(m->i2c, key, &bit);
    other = slot(m->ps2, key, &bit);
    if (!(code & 0x80)) {
        *mine |= bit;
        return 1;
    }
    *mine &= (unsigned char)~bit;
    return !(*other & bit);
}

int kbm_blocked(const struct kbd_merge *m)
{
    return m->keyboards && (m->prefix || m->e1_left);
}
