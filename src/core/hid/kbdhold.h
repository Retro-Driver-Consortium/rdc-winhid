/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef KBDHOLD_H
#define KBDHOLD_H

#define KBDHOLD_MAX_SOURCES 31
#define KBDHOLD_MAX_BREAKS 11

#define KBDHOLD_PASS 1
#define KBDHOLD_SUPPRESS 0

typedef struct {
    /* Bit 0 is physical. Bits 1 through 31 are I2C sources 0 through 30.
     * The entries follow the key order in kbdhold.tsv. */
    unsigned long holders[KBDHOLD_MAX_BREAKS];
} KBDHOLD_STATE;

typedef struct {
    unsigned char count;
    unsigned char bytes[2];
} KBDHOLD_BREAK;

/* Zero-initialize state and serialize calls sharing it. */
void kbdhold_init(KBDHOLD_STATE *state);

/* The caller supplies a parsed Set 1 transition (prefix 0 or E0).
 * Returns KBDHOLD_PASS or KBDHOLD_SUPPRESS for the scan byte. */
int kbdhold_physical(KBDHOLD_STATE *state, unsigned char prefix,
                     unsigned char scan);

/* Takes a complete ring group. Returns the number of bytes to deliver:
 * either count (all bytes, unchanged) or zero. */
unsigned kbdhold_i2c(KBDHOLD_STATE *state, unsigned source,
                     const unsigned char *bytes, unsigned count);

/* Clears this source's shared-key holds and returns the break groups to
 * queue. The caller provides KBDHOLD_MAX_BREAKS slots and must retain all
 * returned groups until queued. Other keys are outside this table. */
unsigned kbdhold_reset(KBDHOLD_STATE *state, unsigned source,
                       KBDHOLD_BREAK *groups);

#endif
