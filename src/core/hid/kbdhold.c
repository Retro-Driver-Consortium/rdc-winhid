/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "kbdhold.h"
#include "kbdhold_table.h"

#if KBDHOLD_KEY_COUNT != KBDHOLD_MAX_BREAKS
#error Shared key count does not match reset capacity
#endif

/* Relative holder bits in record 0017 section 3.4's table. */
#define PHYSICAL 1
#define OTHER_I2C 2
#define SOURCE 4

void kbdhold_init(KBDHOLD_STATE *state)
{
    unsigned key;

    for (key = 0; key < KBDHOLD_KEY_COUNT; ++key)
        state->holders[key] = 0;
}

static unsigned find_key(unsigned char prefix, unsigned char scan)
{
    unsigned key;

    for (key = 0; key < KBDHOLD_KEY_COUNT; ++key) {
        if (kbdhold_table[key][0] == prefix &&
            kbdhold_table[key][1] == (scan & 0x7f))
            break;
    }
    return key;
}

static int apply(KBDHOLD_STATE *state, unsigned key, unsigned long source_bit,
                 unsigned event)
{
    unsigned long holders = state->holders[key];
    unsigned relative = (unsigned)(holders & PHYSICAL);
    unsigned rule;
    unsigned event_holder = PHYSICAL;

    if (holders & ~(source_bit | PHYSICAL))
        relative |= OTHER_I2C;
    if (source_bit != PHYSICAL) {
        event_holder = SOURCE;
        if (holders & source_bit)
            relative |= SOURCE;
    }
    /* Reset rows exist only for keys held by the resetting source. */
    if (event == KBDHOLD_I2C_RESET)
        relative &= ~SOURCE;
    rule = kbdhold_table[key][event + relative];
    if (rule & event_holder)
        holders |= source_bit;
    else
        holders &= ~source_bit;
    state->holders[key] = holders;
    return (rule & KBDHOLD_SUPPRESS_BIT) ? KBDHOLD_SUPPRESS : KBDHOLD_PASS;
}

int kbdhold_physical(KBDHOLD_STATE *state, unsigned char prefix,
                     unsigned char scan)
{
    unsigned key = find_key(prefix, scan);
    unsigned event = (scan & 0x80) ? KBDHOLD_PHYSICAL_BREAK : KBDHOLD_PHYSICAL_MAKE;

    if (key == KBDHOLD_KEY_COUNT)
        return KBDHOLD_PASS;
    return apply(state, key, PHYSICAL, event);
}

unsigned kbdhold_i2c(KBDHOLD_STATE *state, unsigned source,
                     const unsigned char *bytes, unsigned count)
{
    unsigned key;
    unsigned char scan;

    if (source >= KBDHOLD_MAX_SOURCES)
        return count;
    if (count != 1 && (count != 2 || bytes[0] != 0xe0))
        return count;
    scan = bytes[count - 1];
    key = find_key(count == 2 ? bytes[0] : 0, scan);
    if (key == KBDHOLD_KEY_COUNT)
        return count;
    return apply(state, key, 2UL << source,
                 (scan & 0x80) ? KBDHOLD_I2C_BREAK : KBDHOLD_I2C_MAKE) ? count : 0;
}

unsigned kbdhold_reset(KBDHOLD_STATE *state, unsigned source,
                       KBDHOLD_BREAK *groups)
{
    unsigned key;
    unsigned count = 0;
    unsigned long source_bit;
    unsigned char prefix;
    unsigned char scan;

    if (source >= KBDHOLD_MAX_SOURCES)
        return 0;
    source_bit = 2UL << source;
    for (key = 0; key < KBDHOLD_KEY_COUNT; ++key) {
        if (!(state->holders[key] & source_bit) ||
            !apply(state, key, source_bit, KBDHOLD_I2C_RESET))
            continue;
        prefix = kbdhold_table[key][0];
        scan = (unsigned char)(kbdhold_table[key][1] | 0x80);
        groups[count].count = prefix ? 2 : 1;
        groups[count].bytes[0] = prefix ? prefix : scan;
        groups[count].bytes[1] = prefix ? scan : 0;
        ++count;
    }
    return count;
}
