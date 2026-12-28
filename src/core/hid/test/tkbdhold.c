/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "../kbdhold.h"
#include "../kbdhold_table.h"

#define PEERS (4UL | (2UL << (KBDHOLD_MAX_SOURCES - 1)))

static unsigned long mask(unsigned relative)
{
    return (relative & 1) | ((relative & 2) ? PEERS : 0) |
           ((relative & 4) ? 2UL : 0);
}

static int row(KBDHOLD_STATE *state, unsigned key, char *line)
{
    unsigned before, after, first, second, count, expected, delivered, holder, result;
    int make, reset;
    unsigned char group[2];
    char name[16], scan[8], event[16], action[24];
    KBDHOLD_BREAK breaks[KBDHOLD_MAX_BREAKS];

    if (sscanf(line, "%15[^\t]\t%7[^\t]\t%u\t%15s\t%23s\t%u",
               name, scan, &before, event, action, &after) != 6)
        return 0;
    count = (unsigned)sscanf(scan, "%x %x", &first, &second);
    if (count != 1 && count != 2)
        return 0;
    group[0] = (unsigned char)first;
    if (count == 2)
        group[1] = (unsigned char)second;
    /* Section 3.4: makes pass and set their bit. Releases clear their
       bit and pass only when no other holder remains. */
    holder = strncmp(event, "PHYSICAL_", 9) == 0 ? 1 : 4;
    make = strcmp(event, "PHYSICAL_MAKE") == 0 || strcmp(event, "I2C_MAKE") == 0;
    reset = strcmp(event, "I2C_RESET") == 0;
    result = make ? before | holder : before & ~holder;
    expected = make || result == 0 ? count : 0;
    if (after != result ||
        strcmp(action, expected ? "PASS" : "SUPPRESS_CLEAR_HOLDER") != 0)
        return 0;
    kbdhold_init(state);
    state->holders[key] = mask(before);
    if (!make)
        group[count - 1] |= 0x80;
    if (reset) {
        delivered = kbdhold_reset(state, 0, breaks);
        if (delivered != (expected != 0))
            return 0;
        if (delivered && (breaks[0].count != count ||
                          memcmp(breaks[0].bytes, group, count) != 0))
            return 0;
    } else if (holder == 1) {
        delivered = kbdhold_physical(state, count == 2 ? group[0] : 0,
                                     group[count - 1]) ? count : 0;
        if (delivered != expected)
            return 0;
    } else if (kbdhold_i2c(state, 0, group, count) != expected) {
        return 0;
    }
    return state->holders[key] == mask(result);
}

static unsigned rule_rows(FILE *input, unsigned *failures)
{
    static const char *const keys[] = {
        "LCtrl", "LShift", "LAlt", "LWin", "RCtrl", "RShift",
        "RAlt", "RWin", "Caps", "Num", "Scroll"
    };
    KBDHOLD_STATE state;
    char line[128], name[16];
    unsigned rows = 0;
    unsigned key;

    while (fgets(line, sizeof(line), input)) {
        if (line[0] == '#' || strncmp(line, "key\t", 4) == 0)
            continue;
        ++rows;
        if (sscanf(line, "%15[^\t]", name) != 1)
            name[0] = '\0';
        for (key = 0; key < sizeof(keys) / sizeof(keys[0]); ++key) {
            if (strcmp(name, keys[key]) == 0)
                break;
        }
        if (key == sizeof(keys) / sizeof(keys[0]) || !row(&state, key, line)) {
            fprintf(stderr, "TSV row %u failed: %s", rows, line);
            ++*failures;
        }
    }
    if (ferror(input) || rows != 308)
        ++*failures;
    return rows;
}

#define CHECK(test) do { \
    ++checks; \
    if (!(test)) { \
        fprintf(stderr, "Sequence failed at line %d: %s\n", __LINE__, #test); \
        ++*failures; \
    } \
} while (0)

static unsigned sequences(unsigned *failures)
{
    KBDHOLD_STATE state;
    KBDHOLD_BREAK breaks[KBDHOLD_MAX_BREAKS];
    unsigned char shift = 0x2a, unshift = 0xaa, caps = 0x3a, uncaps = 0xba;
    unsigned char rctrl[] = {0xe0, 0x1d};
    unsigned char print_break[] = {0xe0, 0xb7, 0xe0, 0xaa};
    unsigned char pause[] = {0xe1, 0x1d, 0x45, 0xe1, 0x9d, 0xc5};
    unsigned char non_e0[] = {0, 0xaa};
    unsigned checks = 0;

    kbdhold_init(&state);
    CHECK(kbdhold_physical(&state, 0, shift) == KBDHOLD_PASS);
    CHECK(kbdhold_i2c(&state, 0, &shift, 1) == 1);
    CHECK(kbdhold_i2c(&state, 0, &unshift, 1) == 0);
    CHECK(kbdhold_physical(&state, 0, unshift) == KBDHOLD_PASS);

    CHECK(kbdhold_i2c(&state, 0, &shift, 1) == 1);
    CHECK(kbdhold_physical(&state, 0, shift) == KBDHOLD_PASS);
    CHECK(kbdhold_physical(&state, 0, unshift) == KBDHOLD_SUPPRESS);
    CHECK(kbdhold_i2c(&state, 0, &unshift, 1) == 1);

    CHECK(kbdhold_i2c(&state, 0, &shift, 1) == 1);
    CHECK(kbdhold_i2c(&state, 1, &shift, 1) == 1);
    CHECK(kbdhold_i2c(&state, 0, &unshift, 1) == 0);
    CHECK(kbdhold_i2c(&state, 1, &unshift, 1) == 1);

    CHECK(kbdhold_physical(&state, 0, caps) == KBDHOLD_PASS);
    CHECK(kbdhold_i2c(&state, 0, &caps, 1) == 1);
    CHECK(kbdhold_i2c(&state, 0, &caps, 1) == 1);
    CHECK(kbdhold_physical(&state, 0, uncaps) == KBDHOLD_SUPPRESS);
    CHECK(kbdhold_i2c(&state, 0, &uncaps, 1) == 1);

    CHECK(kbdhold_physical(&state, 0, shift) == KBDHOLD_PASS);
    CHECK(kbdhold_i2c(&state, 0, &shift, 1) == 1);
    CHECK(kbdhold_reset(&state, 0, breaks) == 0);
    CHECK(kbdhold_physical(&state, 0, unshift) == KBDHOLD_PASS);

    CHECK(kbdhold_i2c(&state, 0, &shift, 1) == 1);
    CHECK(kbdhold_i2c(&state, 0, rctrl, 2) == 2);
    CHECK(kbdhold_i2c(&state, 1, &caps, 1) == 1);
    CHECK(kbdhold_i2c(&state, 0, print_break, sizeof(print_break)) == sizeof(print_break));
    CHECK(kbdhold_i2c(&state, 0, pause, sizeof(pause)) == sizeof(pause));
    CHECK(kbdhold_reset(&state, 0, breaks) == 2);
    CHECK(breaks[0].count == 1 && breaks[0].bytes[0] == unshift);
    CHECK(breaks[1].count == 2 && breaks[1].bytes[0] == 0xe0 &&
          breaks[1].bytes[1] == 0x9d);
    CHECK(kbdhold_reset(&state, 0, breaks) == 0);
    CHECK(kbdhold_reset(&state, 1, breaks) == 1);
    CHECK(breaks[0].count == 1 && breaks[0].bytes[0] == uncaps);
    CHECK(kbdhold_i2c(&state, 30, &shift, 1) == 1);
    CHECK(kbdhold_i2c(&state, 31, &shift, 1) == 1);
    CHECK(kbdhold_reset(&state, 30, breaks) == 1);
    CHECK(breaks[0].count == 1 && breaks[0].bytes[0] == unshift);
    CHECK(kbdhold_i2c(&state, 30, &shift, 1) == 1);
    CHECK(kbdhold_i2c(&state, 30, non_e0, 2) == 2);
    CHECK(kbdhold_reset(&state, 30, breaks) == 1);
#if ULONG_MAX > 0xffffffffUL
    /* An invalid holder is representable on wider hosts. */
    state.holders[1] = 2UL << 31;
    CHECK(kbdhold_reset(&state, 31, breaks) == 0);
    CHECK(state.holders[1] == 2UL << 31);
#endif
    return checks;
}

int main(int argc, char **argv)
{
    FILE *input, *dump;
    unsigned failures = 0;
    unsigned rows, checks;

    if (argc != 3) {
        fprintf(stderr, "Usage: tkbdhold kbdhold.tsv c-table.bin\n");
        return 1;
    }
    input = fopen(argv[1], "r");
    if (!input) {
        perror(argv[1]);
        return 1;
    }
    rows = rule_rows(input, &failures);
    fclose(input);
    checks = sequences(&failures);
    dump = fopen(argv[2], "wb");
    if (!dump) {
        perror(argv[2]);
        return 1;
    }
    if (fwrite(kbdhold_table, 1, sizeof(kbdhold_table), dump) != sizeof(kbdhold_table))
        ++failures;
    if (fclose(dump) != 0)
        ++failures;
    printf("%u TSV rows, %u sequence checks, %u failures\n", rows, checks, failures);
    return failures != 0;
}
