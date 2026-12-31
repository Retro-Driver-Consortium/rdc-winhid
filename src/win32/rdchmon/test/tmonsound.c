/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What of the Live answers makes a sound (record 0049, section 10). */
#include "../monsound.c"
#include <stdio.h>

static int failures, checks;

void mon_zero(void *p, unsigned n) { while (n--) ((char *)p)[n] = 0; }
unsigned mon_serial_live(rdch_u8 *out, unsigned size) { (void)out; (void)size; return 0; }
HANDLE mon_gate_open(const char *name, DWORD *error) { (void)name; (void)error; return INVALID_HANDLE_VALUE; }
void mon_gate_close(HANDLE h) { (void)h; }

static void check(int ok, const char *what)
{
    ++checks;
    if (ok) return;
    ++failures;
    printf("FAIL: %s\n", what);
}

static struct mon_sound_track track;
static struct rdch_live_arm arm = { 1, 0, 1, 1 };
static struct rdch_live_row rows[3];

static void row(unsigned n, rdch_u32 id, rdch_u16 kind_of, rdch_u32 generation, rdch_u32 touches,
                rdch_u32 lifts)
{
    rdch_live_row(&rows[n], id, generation, kind_of, 1);
    rows[n].touches = touches;
    rows[n].lifts = lifts;
}

static unsigned look_at(unsigned source_index, unsigned count)
{
    static rdch_u8 bytes[RDCH_LV_MAX_BLOCK];
    rdch_u32 size = rdch_live_answer(rows, count, &arm, 0, bytes, sizeof(bytes));

    return mon_sound_look(&track, source_index, bytes, size);
}

int main(void)
{
    static rdch_u8 withheld[RDCH_LV_HEADER_SIZE];

    row(0, 3, RDCH_LV_KIND_SCREEN, 1, 5, 5);
    check(look_at(0, 1) == 0, "the first look tells nothing");
    check(look_at(0, 1) == 0, "nor does a finger that rests");
    row(0, 3, RDCH_LV_KIND_SCREEN, 1, 6, 5);
    check(look_at(0, 1) == 1, "a touch");
    row(0, 3, RDCH_LV_KIND_SCREEN, 1, 6, 6);
    check(look_at(0, 1) == 2, "a lift");
    row(0, 3, RDCH_LV_KIND_SCREEN, 1, 9, 9);
    check(look_at(0, 1) == 3, "both between two looks");
    row(0, 3, RDCH_LV_KIND_SCREEN, 1, 0xffffffffUL, 9);
    look_at(0, 1);
    row(0, 3, RDCH_LV_KIND_SCREEN, 1, 0, 9);
    check(look_at(0, 1) == 1, "over the end of the counter");
    arm.period = 2;
    row(0, 3, RDCH_LV_KIND_SCREEN, 1, 40, 9);
    check(look_at(0, 1) == 0, "a new period starts anew");
    row(0, 3, RDCH_LV_KIND_SCREEN, 2, 41, 9);
    check(look_at(0, 1) == 0, "so does a device plugged in again");
    row(0, 1, RDCH_LV_KIND_PAD, 1, 1, 0);
    row(1, 3, RDCH_LV_KIND_PEN, 2, 7, 7);
    look_at(0, 2);
    row(0, 1, RDCH_LV_KIND_PAD, 1, 2, 0);
    check(look_at(0, 2) == 0, "a touch pad makes no sound");
    row(1, 3, RDCH_LV_KIND_PEN, 2, 8, 7);
    check(look_at(0, 2) == 1, "a pen does");
    row(0, 3, RDCH_LV_KIND_PEN, 2, 50, 7);
    check(look_at(1, 1) == 0, "the same id of another driver is another device");
    look_at(0, 0);
    row(0, 3, RDCH_LV_KIND_PEN, 2, 9, 7);
    check(look_at(0, 1) == 0, "one that was away is new");
    rows[0].flags |= RDCH_LV_S_BUSY;
    rows[0].touches = rows[0].lifts = 0;
    check(look_at(0, 1) == 0, "nor does a calibration");
    row(0, 3, RDCH_LV_KIND_PEN, 2, 9, 7);
    check(look_at(0, 1) == 0, "nor its end");
    rdch_live_withheld(withheld, sizeof(withheld));
    check(mon_sound_look(&track, 0, withheld, sizeof(withheld)) == 0 &&
          mon_sound_look(&track, 0, withheld, 5) == 0, "no answer, no sound");
    printf("Sound of touches: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
