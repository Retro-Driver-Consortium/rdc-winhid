/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A sound for each touch of a touch screen or pen (record 0049, section 10). */
#ifndef RDCH_MONSOUND_H
#define RDCH_MONSOUND_H
#include <windows.h>
#include "rdchlive.h"

/* The counts of each screen and pen at the last look. */
#define MON_SOUND_ROWS 16
struct mon_sound_row {
    unsigned source;
    rdch_u32 id, generation, kind, period, touches, lifts;
    int seen;
};
struct mon_sound_track {
    struct mon_sound_row row[MON_SOUND_ROWS];
    unsigned count;
};
/* One Live answer of a source: bit 0 a screen or pen was touched since the
 * last look, bit 1 it was let go. The first look at a device tells nothing. */
unsigned mon_sound_look(struct mon_sound_track *, unsigned source, const rdch_u8 *bytes, DWORD size);

/* 1 while a sound is wanted: a reason to stay in memory. */
int mon_sound_wanted(HKEY);
void mon_sound_start(HANDLE stop, int nine_x, int hosted_95);
void mon_sound_setting(HKEY);
void mon_sound_end(void);
#endif
