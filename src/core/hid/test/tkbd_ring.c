/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "hidkeyboard.h"
#include "hidwalk.h"

typedef struct {
    const char *Next;
    unsigned Calls;
    unsigned Refuse;
    int Mismatch;
    const wh_u8 *Delivered;
} WRITER;

static unsigned rows, failures;

static void Check(int ok, const char *name)
{
    rows++;
    if (!ok) {
        failures++;
        fprintf(stderr, "row %u failed (%s)\n", rows, name);
    }
}

/* Each expected group is a length byte followed by the group bytes. */
static void Expect(WRITER *w, const char *groups, unsigned refuse)
{
    w->Next = groups;
    w->Calls = 0;
    w->Delivered = NULL;
    w->Refuse = refuse;
    w->Mismatch = 0;
}

static int Write(void *ctx, const unsigned char *bytes, unsigned count)
{
    WRITER *w = ctx;
    unsigned length = (unsigned char)*w->Next;

    if (w->Delivered && w->Calls && w->Delivered[1 + w->Calls] != 3 + w->Calls)
        w->Mismatch = 1;
    w->Calls++;
    if (!length || length != count || memcmp(w->Next + 1, bytes, count)) {
        w->Mismatch = 1;
    }
    if (length) {
        w->Next += length + 1;
    }
    return w->Calls != w->Refuse;
}

static void Done(WRITER *w, const char *name)
{
    Check(!w->Mismatch && !*w->Next && (!w->Refuse || w->Calls == w->Refuse), name);
}

static void Report(HID_KBD_RING *state, WRITER *w, const wh_u8 *boot, hid_u32 now,
                   const char *groups, unsigned refuse)
{
    Expect(w, groups, refuse);
    hidkbd_ring_report(state, NULL, boot, HID_KBD_BOOT_BYTES, now, Write, w);
    Done(w, "report groups");
}

static void Poll(HID_KBD_RING *state, WRITER *w, hid_u32 now,
                 const char *groups, unsigned refuse)
{
    Expect(w, groups, refuse);
    hidkbd_ring_tick(state, now, Write, w);
    Done(w, "tick groups");
}

static void NtEvents(HID_KBD_STATE *state, const wh_u8 *boot, const char *groups)
{
    USB_KEY_EVENT events[HID_KBD_EVENTS];
    HID_KBD_CHANGES changes;
    hid_u32 n = HidKbdDiff(state, boot, 8, events, &changes);
    unsigned char actual[HID_KBD_EVENTS * 2], expected[HID_KBD_EVENTS * 2];
    unsigned i, a = 0, e = 0;

    for (i = 0; i < n; i++) {
        wh_u16 flags = events[i].Flags;
        Check(!(flags & ~(UKEY_E0 | UKEY_E1 | UKEY_BREAK)) &&
              !((flags & UKEY_E0) && (flags & UKEY_E1)) &&
              events[i].MakeCode < 0x80, "NT event representation");
        if (flags & UKEY_E0) actual[a++] = 0xE0;
        if (flags & UKEY_E1) actual[a++] = 0xE1;
        actual[a++] = (wh_u8)(events[i].MakeCode | ((flags & UKEY_BREAK) ? 0x80 : 0));
    }
    while (*groups) {
        unsigned size = (unsigned char)*groups++;
        /* The NT host receives the PrintScreen event without fake shifts. */
        for (i = 0; i < size; i++) {
            unsigned byte = (unsigned char)groups[i];
            if (size == 4 && i + 1 < size && byte == 0xE0 &&
                ((unsigned char)groups[i + 1] == 0x2A ||
                 (unsigned char)groups[i + 1] == 0xAA)) {
                i++;
            } else {
                expected[e++] = (wh_u8)byte;
            }
        }
        groups += size;
    }
    Check(a == e && !memcmp(actual, expected, e), "NT set 1 events");
}

static const wh_u8 empty[8] = {0};
static const wh_u8 a[8] = {0, 0, 4};
static const wh_u8 shiftAB[8] = {2, 0, 4, 5};
static const wh_u8 ctrlCD[8] = {1, 0, 6, 7};

typedef struct {
    wh_u8 Boot[8];
    const char *Nt;
    const char *Ring;
} KEY_ROW;

static void Sequence(const KEY_ROW *stream, unsigned count, int ntMode, int ringMode)
{
    HID_KBD_RING ring;
    HID_KBD_STATE nt = {{0}, 0};
    WRITER w;
    unsigned i;

    hidkbd_ring_init(&ring, 200, 20);
    for (i = 0; i < count; i++) {
        if (ntMode) NtEvents(&nt, stream[i].Boot, stream[i].Nt);
        if (ringMode) Report(&ring, &w, stream[i].Boot, i, stream[i].Ring ? stream[i].Ring : stream[i].Nt, 0);
    }
}

static void NtEventFlags(HID_KBD_STATE *state, const wh_u8 *boot, const char *expected)
{
    USB_KEY_EVENT events[HID_KBD_EVENTS];
    HID_KBD_CHANGES changes;
    hid_u32 n = HidKbdDiff(state, boot, 8, events, &changes);
    hid_u32 i;
    int ok = n * 2 == strlen(expected);

    for (i = 0; ok && i < n; i++) {
        ok = events[i].MakeCode == (unsigned char)expected[i * 2] &&
             events[i].Flags == (unsigned char)expected[i * 2 + 1] - '0';
    }
    Check(ok, "NT event codes and flags");
}

static void FrozenSequence(int ntMode, int ringMode)
{
    static const struct {
        wh_u8 Boot[8];
        const char *Groups;
        const char *Nt;
    } stream[] = {
        {{0, 0, 0x46}, "\4\xE0\x2A\xE0\x37", "\x37" "2"},
        {{0}, "\4\xE0\xB7\xE0\xAA", "\x37" "3"},
        {{2, 0, 0x46}, "\1\x2A\2\xE0\x37", "\x2A" "0\x37" "2"},
        {{0}, "\2\xE0\xB7\1\xAA", "\x2A" "1\x37" "3"},
        {{0x10, 0, 0x46}, "\2\xE0\x1D\2\xE0\x37", "\x1D" "2\x37" "2"},
        {{0x10}, "\2\xE0\xB7", "\x37" "3"},
        {{0x40, 0, 0x46}, "\2\xE0\x9D\2\xE0\x38\1\x54", "\x1D" "3\x38" "2\x54" "0"},
        {{0}, "\1\xD4\2\xE0\xB8", "\x38" "3\x37" "3"},
        {{0, 0, 0x48}, "\6\xE1\x1D\x45\xE1\x9D\xC5",
                         "\x1D" "4\x45" "0\x1D" "5\x45" "1"},
        {{0}, "", ""},
        {{1, 0, 0x48}, "\1\x1D\4\xE0\x46\xE0\xC6", "\x1D" "0\x46" "2\x46" "3"},
        {{0, 0, 0x65, 0x66, 0x85}, "\1\x9D\2\xE0\x5D\2\xE0\x5E\1\x7E",
                                    "\x1D" "1\x5D" "2\x5E" "2\x7E" "0"},
        {{0}, "\2\xE0\xDD\2\xE0\xDE\1\xFE", "\x5D" "3\x5E" "3\x7E" "1"},
        {{2, 0, 4, 5}, "\1\x2A\1\x1E\1\x30", "\x2A" "0\x1E" "0\x30" "0"},
        {{0, 0, 1, 1, 1, 1, 1, 1}, "\1\xAA", "\x2A" "1"},
        {{1, 0, 6, 7}, "\1\x9E\1\xB0\1\x1D\1\x2E\1\x20",
                         "\x1D" "0\x1E" "1\x30" "1\x2E" "0\x20" "0"},
        {{0}, "\1\xAE\1\xA0\1\x9D", "\x1D" "1\x2E" "1\x20" "1"}
    };
    HID_KBD_RING ring;
    HID_KBD_STATE nt = {{0}, 0};
    WRITER w;
    unsigned i;

    hidkbd_ring_init(&ring, 200, 20);
    for (i = 0; i < sizeof(stream) / sizeof(stream[0]); i++) {
        if (ringMode) Report(&ring, &w, stream[i].Boot, i, stream[i].Groups, 0);
        if (ntMode) NtEventFlags(&nt, stream[i].Boot, stream[i].Nt);
    }
}

static void Sequences(int ntMode, int ringMode)
{
    static const KEY_ROW basic[] = {
        {{0, 0, 0x46}, "\4\xE0\x2A\xE0\x37", NULL},
        {{0}, "\4\xE0\xB7\xE0\xAA", NULL},
        {{0x40, 0, 0x46}, "\2\xE0\x38\1\x54", NULL},
        {{0}, "\2\xE0\xB8\4\xE0\xB7\xE0\xAA", "\1\xD4\2\xE0\xB8"},
        {{0x10, 0, 0x48}, "\2\xE0\x1D\4\xE0\x46\xE0\xC6", NULL},
        {{0}, "\2\xE0\x9D", NULL},
        {{0, 0, 0x65, 0x66, 0x85}, "\2\xE0\x5D\2\xE0\x5E\1\x7E", NULL},
        {{0}, "\2\xE0\xDD\2\xE0\xDE\1\xFE", NULL},
        {{2, 0, 4, 5}, "\1\x2A\1\x1E\1\x30", NULL},
        {{0, 0, 0, 1}, "\1\xAA", NULL},
        {{1, 0, 6, 7}, "\1\x1D\1\x9E\1\xB0\1\x2E\1\x20", "\1\x9E\1\xB0\1\x1D\1\x2E\1\x20"},
        {{0}, "\1\x9D\1\xAE\1\xA0", "\1\xAE\1\xA0\1\x9D"}
    };
    static const struct {
        wh_u8 Mod;
        const char *Make;
        const char *Break;
        const char *PrintMake;
        const char *PrintBreak;
        const char *Pause;
    } mods[] = {
        {0x01, "\1\x1D", "\1\x9D", "\2\xE0\x37", "\2\xE0\xB7", "\4\xE0\x46\xE0\xC6"},
        {0x02, "\1\x2A", "\1\xAA", "\2\xE0\x37", "\2\xE0\xB7", "\6\xE1\x1D\x45\xE1\x9D\xC5"},
        {0x04, "\1\x38", "\1\xB8", "\1\x54", "\1\xD4", "\6\xE1\x1D\x45\xE1\x9D\xC5"},
        {0x10, "\2\xE0\x1D", "\2\xE0\x9D", "\2\xE0\x37", "\2\xE0\xB7", "\4\xE0\x46\xE0\xC6"},
        {0x20, "\1\x36", "\1\xB6", "\2\xE0\x37", "\2\xE0\xB7", "\6\xE1\x1D\x45\xE1\x9D\xC5"},
        {0x40, "\2\xE0\x38", "\2\xE0\xB8", "\1\x54", "\1\xD4", "\6\xE1\x1D\x45\xE1\x9D\xC5"}
    };
    static const KEY_ROW full[] = {
        {{0, 0, 4, 5, 6, 7, 8, 9}, "\1\x1E\1\x30\1\x2E\1\x20\1\x12\1\x21", NULL},
        {{0xFF, 0, 10, 11, 12, 13, 14, 15},
         "\1\x1D\1\x2A\1\x38\2\xE0\x5B\2\xE0\x1D\1\x36\2\xE0\x38\2\xE0\x5C"
         "\1\x9E\1\xB0\1\xAE\1\xA0\1\x92\1\xA1\1\x22\1\x23\1\x17\1\x24\1\x25\1\x26",
         "\1\x9E\1\xB0\1\xAE\1\xA0\1\x92\1\xA1"
         "\1\x1D\1\x2A\1\x38\2\xE0\x5B\2\xE0\x1D\1\x36\2\xE0\x38\2\xE0\x5C"
         "\1\x22\1\x23\1\x17\1\x24\1\x25\1\x26"}
    };
    unsigned i;

    FrozenSequence(ntMode, ringMode);
    Sequence(basic, sizeof(basic) / sizeof(basic[0]), ntMode, ringMode);
    Sequence(full, sizeof(full) / sizeof(full[0]), ntMode, ringMode);
    for (i = 0; i < sizeof(mods) / sizeof(mods[0]); i++) {
        KEY_ROW rowsForMod[] = {
            {{0, 0, 0x46}, "\4\xE0\x2A\xE0\x37", NULL},
            {{0, 0, 0x46}, "", NULL},
            {{0, 0, 0x46}, "", NULL},
            {{0}, "", NULL},
            {{0}, "", NULL},
            {{0, 0, 0x46}, "", NULL},
            {{0, 0, 0x46}, "", NULL},
            {{0}, "\4\xE0\xB7\xE0\xAA", NULL},
            {{0, 0, 0x48}, "\6\xE1\x1D\x45\xE1\x9D\xC5", NULL},
            {{0, 0, 0x48}, "", NULL},
            {{0}, "", NULL},
            {{0}, "", NULL},
            {{0, 0, 0x48}, "", NULL},
            {{0, 0, 0x48}, "", NULL},
            {{0}, "", NULL}
        };
        wh_u8 mod = mods[i].Mod;

        rowsForMod[2].Boot[0] = mod;
        rowsForMod[2].Nt = mods[i].Make;
        rowsForMod[3].Boot[0] = mod;
        rowsForMod[3].Nt = mods[i].PrintBreak;
        rowsForMod[3].Ring = "\4\xE0\xB7\xE0\xAA";
        rowsForMod[4].Boot[0] = mod;
        rowsForMod[5].Boot[0] = mod;
        rowsForMod[5].Nt = mods[i].PrintMake;
        rowsForMod[6].Nt = mods[i].Break;
        rowsForMod[7].Ring = mods[i].PrintBreak;
        rowsForMod[9].Boot[0] = mod;
        rowsForMod[9].Nt = mods[i].Make;
        rowsForMod[10].Boot[0] = mod;
        rowsForMod[11].Boot[0] = mod;
        rowsForMod[12].Boot[0] = mod;
        rowsForMod[12].Nt = mods[i].Pause;
        rowsForMod[13].Nt = mods[i].Break;
        Sequence(rowsForMod, sizeof(rowsForMod) / sizeof(rowsForMod[0]), ntMode, ringMode);
    }
}

static void Refusals(void)
{
    static const char change[] = "\1\x9E\1\xB0\1\xAA\1\x1D\1\x2E\1\x20";
    static const char reset[] = "\1\x9E\1\xB0\1\xAA";
    static const char *const stale[] = {
        "\1\x9E\1\xB0\1\xAA", "\1\xB0\1\xAA",
        "\1\xAA", "", "\1\x9D", "\1\xAE\1\x9D"
    };
    const char *groups;
    char prefix[sizeof(change)];
    HID_KBD_RING ring;
    WRITER w;
    unsigned i, replace;

    for (replace = 0; replace < 2; replace++) {
        for (i = 1; i <= 6; i++) {
            hidkbd_ring_init(&ring, 200, 20);
            Report(&ring, &w, shiftAB, 0, "\1\x2A\1\x1E\1\x30", 0);
            memcpy(prefix, change, 2 * i);
            prefix[2 * i] = 0;
            Report(&ring, &w, ctrlCD, 1, prefix, i);
            Check(ring.Dirty, "report refused");
            if (replace) {
                Report(&ring, &w, empty, 2, stale[i - 1], 0);
            } else {
                Expect(&w, change + 2 * (i - 1), 0);
                hidkbd_ring_retry(&ring, Write, &w);
                Done(&w, "retry exact suffix");
            }
            Check(!ring.Dirty, "reconciled");
            Report(&ring, &w, empty, 3, replace ? "" : "\1\xAE\1\xA0\1\x9D", 0);
        }
    }
    for (i = 1; i <= 3; i++) {
        hidkbd_ring_init(&ring, 200, 20);
        Report(&ring, &w, shiftAB, 0, "\1\x2A\1\x1E\1\x30", 0);
        memcpy(prefix, reset, 2 * i);
        prefix[2 * i] = 0;
        Expect(&w, prefix, i);
        hidkbd_ring_reset(&ring, Write, &w);
        Done(&w, "reset refusal");
        Check(ring.Dirty, "reset dirty");
        groups = reset + 2 * (i - 1);
        Poll(&ring, &w, 1000, groups, 0);
        Check(!ring.Dirty, "reset reconciled");
        Poll(&ring, &w, 2000, "", 0);
    }
}

static void RepeatAndSources(void)
{
    static const wh_u8 print[8] = {0, 0, 0x46};
    static const wh_u8 altPrint[8] = {4, 0, 0x46};
    static const wh_u8 pause[8] = {0, 0, 0x48};
    static const wh_u8 busy[8] = {0, 0, 4, 5};
    HID_KBD_RING ring, other;
    WRITER w;

    hidkbd_ring_init(&ring, 200, 20);
    hidkbd_ring_init(&other, 200, 20);
    Report(&ring, &w, print, 1000, "\4\xE0\x2A\xE0\x37", 0);
    Poll(&ring, &w, 1199, "", 0);
    Poll(&ring, &w, 1200, "\4\xE0\x2A\xE0\x37", 0);
    Poll(&ring, &w, 1249, "", 0);
    Poll(&ring, &w, 1250, "\4\xE0\x2A\xE0\x37", 1);
    Check(ring.Dirty && !other.Dirty, "repeat refusal is source-local");
    Report(&other, &w, pause, 1250, "\6\xE1\x1D\x45\xE1\x9D\xC5", 1);
    Poll(&other, &w, 1500, "\6\xE1\x1D\x45\xE1\x9D\xC5", 0);
    Poll(&other, &w, 2000, "", 0);
    Poll(&ring, &w, 1300, "", 0);
    Poll(&ring, &w, 1301, "\4\xE0\x2A\xE0\x37", 0);
    Report(&ring, &w, empty, 1310, "\4\xE0\xB7\xE0\xAA", 1);
    Poll(&ring, &w, 2000, "\4\xE0\xB7\xE0\xAA", 1);
    Poll(&ring, &w, 2001, "\4\xE0\xB7\xE0\xAA", 0);
    Poll(&ring, &w, 3000, "", 0);

    Report(&ring, &w, altPrint, 3100, "\1\x38\1\x54", 2);
    Report(&ring, &w, print, 3110, "\1\xB8\4\xE0\x2A\xE0\x37", 0);
    Report(&ring, &w, altPrint, 3120, "\1\x38", 0);
    Poll(&ring, &w, 3310, "\4\xE0\x2A\xE0\x37", 0);
    Report(&ring, &w, empty, 3320, "\4\xE0\xB7\xE0\xAA\1\xB8", 0);

    Report(&ring, &w, altPrint, 3330, "\1\x38\1\x54", 0);
    Report(&ring, &w, print, 3340, "\1\xB8", 0);
    Poll(&ring, &w, 3530, "\1\x54", 0);
    Report(&ring, &w, empty, 3540, "\1\xD4", 0);

    Report(&ring, &w, a, 4000, "\1\x1E", 0);
    Report(&ring, &w, busy, 4100, "\1\x30", 1);
    Poll(&ring, &w, 5000, "\1\x30", 1);
    Expect(&w, "\1\x30", 0);
    hidkbd_ring_retry(&ring, Write, &w);
    Done(&w, "untimed retry");
    Poll(&ring, &w, 6000, "", 0);
    Poll(&ring, &w, 6199, "", 0);
    Poll(&ring, &w, 6200, "\1\x30", 0);

    hidkbd_ring_init(&ring, 200, 20);
    Report(&ring, &w, a, (hid_u32)0xFFFFFF80UL, "\1\x1E", 0);
    Poll(&ring, &w, 71, "", 0);
    Poll(&ring, &w, 72, "\1\x1E", 0);
}

static int LedWrite(void *Ctx, wh_u8 Mask)
{
    int *result = Ctx;

    Check(Mask == 3 || Mask == 4 || Mask == 5, "LED mask delivered to transport");
    return *result;
}

static void RepeatAndLedPolicy(void)
{
    HID_TYPEMATIC timer = HID_TYPEMATIC_DEFAULT;
    HID_TYPEMATIC otherTimer = HID_TYPEMATIC_DEFAULT;
    HID_KBD_REPEAT first = {0}, second = {0};
    HID_KBD_LEDS leds = HID_KBD_LED_INITIAL;
    USB_KEY_EVENT event;
    int result = -1;
    unsigned i;

    HidKbdTypematic(&timer, 99, 51);
    Check(timer.Delay == 500 && timer.Rate == 30, "invalid values preserve defaults");
    HidKbdTypematic(&timer, 100, 50);
    HidKbdTypematic(&timer, 2001, 1);
    Check(timer.Delay == 100 && timer.Rate == 50, "invalid values preserve minimum delay and maximum rate");
    HidKbdTypematic(&otherTimer, 2000, 2);
    Check(otherTimer.Delay == 2000 && otherTimer.Rate == 2, "maximum delay and minimum rate accepted");
    HidKbdTypematic(&timer, 2000, 51);
    Check(timer.Delay == 2000 && timer.Rate == 50, "delay is validated independently of rate");
    HidKbdTypematic(&timer, 100, 50);
    HidKbdRepeatStart(&timer, &first, 4, 0x1E, 0);
    HidKbdRepeatStart(&otherTimer, &second, 5, 0x30, 0);
    Check(timer.Owner == &first && otherTimer.Owner == &second, "independent repeat owners");
    Check(!HidKbdRepeat(&timer, 99, &event) && HidKbdRepeat(&timer, 100, &event) &&
          event.MakeCode == 0x1E && first.Next == 120, "first source repeats at 50 cps");
    Check(!HidKbdRepeat(&otherTimer, 1999, &event) && HidKbdRepeat(&otherTimer, 2000, &event) &&
          event.MakeCode == 0x30 && second.Next == 2500, "second source repeats at 2 cps");
    HidKbdRepeatRelease(&timer, &first, 4);
    Check(!timer.Owner && !HidKbdRepeat(&timer, 120, &event) &&
          otherTimer.Owner == &second, "release clears only its owner");
    HidKbdRepeatStop(&otherTimer, &second);
    HidKbdRepeatStart(&timer, &second, 5, 0x30, 3000);
    Check(timer.Owner == &second && HidKbdRepeat(&timer, 3100, &event) &&
          event.MakeCode == 0x30, "new make hands off repeat after a release");
    timer.Rate = 0;
    Check(HidKbdRepeat(&timer, 3120, &event) && second.Next == 3153, "zero rate uses the 33 ms fallback");

    Check(HidKbdLedService(&leds, 3, LedWrite, &result) && leds.Sent == 0xFF &&
          leds.Wanted == 3 && leds.Attempts == 1 && leds.Status == -1,
          "failed LED write remains pending and reports the failure");
    result = 0;
    Check(!HidKbdLedService(&leds, 3, LedWrite, &result) && leds.Sent == 3 &&
          leds.Attempts == 2 && leds.Status == 0, "LED retry records successful completion");
    Check(!HidKbdLedService(&leds, 3, LedWrite, &result) && leds.Attempts == 2,
          "completed LEDs do not retry");
    result = -2;
    for (i = 1; i <= 3; i++) {
        Check(HidKbdLedService(&leds, 4, LedWrite, &result) == (i < 3) &&
              leds.Attempts == i, "one LED attempt per service within the limit");
    }
    result = 0;
    Check(!HidKbdLedService(&leds, 4, LedWrite, &result) && leds.Attempts == 3 &&
          leds.Sent == 3 && leds.Wanted == 4 && leds.Status == -2,
          "exhausted LED write stays pending with the refusal visible");
    Check(!HidKbdLedService(&leds, 5, LedWrite, &result) && leds.Sent == 5 &&
          leds.Attempts == 1 && leds.Status == 0, "a new mask rearms exhausted LED service");
}

static void RetryBoundaries(void)
{
    static const wh_u8 two[8] = {0, 0, 4, 5};
    static const wh_u8 three[8] = {0, 0, 4, 5, 6};
    static const wh_u8 six[8] = {0, 0, 4, 5, 6, 7, 8, 9};
    HID_KBD_RING ring;
    WRITER w;

    hidkbd_ring_init(&ring, 200, 20);
    Report(&ring, &w, a, 0, "\1\x1E", 0);
    Report(&ring, &w, three, 10, "\1\x30\1\x2E", 2);
    Report(&ring, &w, two, 20, "", 0);
    Poll(&ring, &w, 219, "", 0);
    Poll(&ring, &w, 220, "\1\x30", 0);
    Report(&ring, &w, empty, 230, "\1\x9E\1\xB0", 0);

    Report(&ring, &w, six, 240, "\1\x1E", 1);
    Expect(&w, "\1\x1E\1\x30\1\x2E\1\x20\1\x12\1\x21", 0);
    w.Delivered = ring.Delivered;
    hidkbd_ring_retry(&ring, Write, &w);
    Done(&w, "six makes occupy the six delivery slots");
    Report(&ring, &w, empty, 250, "\1\x9E\1\xB0\1\xAE\1\xA0\1\x92\1\xA1", 0);

    hidkbd_ring_init(&ring, 99, 51);
    Report(&ring, &w, a, 100, "\1\x1E", 0);
    Poll(&ring, &w, 599, "", 0);
    Poll(&ring, &w, 600, "\1\x1E", 0);
    Poll(&ring, &w, 632, "", 0);
    Poll(&ring, &w, 633, "\1\x1E", 0);
}

static void ConvertedReport(void)
{
    static const wh_u8 desc[] = {
        0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x07,
        0x05, 0x07, 0x19, 0x00, 0x29, 0x73, 0x15, 0x00,
        0x25, 0x73, 0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0xC0
    };
    static const wh_u8 first[] = {7, 4, 5, 6, 7, 8, 9};
    static const wh_u8 longReport[] = {7, 4, 0, 0, 0, 0, 0, 5};
    static const wh_u8 next[] = {7, 7, 7, 10, 5, 11, 8};
    static const wh_u8 rollover[] = {7, 0, 0, 0, 1, 0, 0};
    HID_KBD_LAYOUT layout;
    HID_KBD_RING ring, saved;
    HID_KBD_STATE keys = {{0}, 0};
    unsigned len;
    HID_KBD_CHANGES changes;
    USB_KEY_EVENT events[HID_KBD_EVENTS];
    wh_u8 boot[8];
    WRITER w;
    wh_u8 wrong[] = {8, 0, 0, 0, 0, 0, 0};

    if (HidParseKeyboard(desc, sizeof(desc), &layout) != HID_PARSE_OK) {
        Check(0, "report layout");
        return;
    }
    hidkbd_ring_init(&ring, 200, 20);
    Expect(&w, "\1\x1E\1\x30\1\x2E\1\x20\1\x12\1\x21", 0);
    Check(hidkbd_ring_report(&ring, &layout, first, sizeof(first), 0, Write, &w),
          "first report accepted");
    Done(&w, "first report groups");
    memcpy(&saved, &ring, sizeof(ring));
    Expect(&w, "", 0);
    Check(!hidkbd_ring_report(&ring, &layout, next, 0, 1, Write, &w),
          "empty raw report refused");
    Check(!hidkbd_ring_report(&ring, &layout, wrong, 1, 1, Write, &w),
          "wrong raw report ID refused");
    Check(!hidkbd_ring_report(&ring, NULL, empty, 2, 1, Write, &w),
          "boot report below minimum refused");
    Check(!w.Calls && !memcmp(&saved, &ring, sizeof(ring)), "refusals preserve ring state");
    Check(HidKbdToBoot(&layout, rollover, sizeof(rollover), boot), "rollover conversion");
    Report(&ring, &w, boot, 1, "", 0);
    Check(HidKbdToBoot(&layout, next, sizeof(next), boot), "next conversion");
    Report(&ring, &w, boot, 2, "\1\x9E\1\xAE\1\xA1\1\x22\1\x23", 5);
    Poll(&ring, &w, 3, "\1\x23", 0);
    Report(&ring, &w, empty, 4, "\1\xA0\1\xA2\1\xB0\1\xA3\1\x92", 0);
    Expect(&w, "\1\x1E", 0);
    Check(hidkbd_ring_report(&ring, &layout, first, 2, 5, Write, &w) &&
          ring.ShortReports == 1, "short raw report is padded and counted");
    Done(&w, "short raw report makes A");
    Expect(&w, "\1\x9E", 0);
    Check(hidkbd_ring_report(&ring, &layout, first, 1, 6, Write, &w) &&
          ring.ShortReports == 2, "ID-only report is padded and counted");
    Done(&w, "ID-only report releases A");
    Expect(&w, "\1\x1E", 0);
    Check(hidkbd_ring_report(&ring, &layout, longReport, sizeof(longReport), 7, Write, &w) &&
          ring.ShortReports == 2, "long raw report is accepted without counting it as short");
    Done(&w, "long raw report makes only A");
    Report(&ring, &w, empty, 8, "\1\x9E", 0);
    for (len = 3; len < 8; len++) {
        Expect(&w, "\1\x1E", 0);
        Check(hidkbd_ring_report(&ring, NULL, a, len, 7, Write, &w) &&
              ring.ShortReports == len, "short boot report accepted and counted");
        Done(&w, "short boot report makes A");
        Report(&ring, &w, empty, 8, "\1\x9E", 0);
        memcpy(keys.Prev, a, sizeof(a));
        Check(HidKbdDiff(&keys, empty, len, events, &changes) == 1 &&
              changes.Normal && changes.NReleased == 1 &&
              keys.ShortReports == len - 2 && !memcmp(keys.Prev, empty, sizeof(empty)),
              "short boot frame is padded and counted by diff");
    }

}

static void KeyboardBinding(void)
{
    static const wh_u8 bitmap[] = {
        0x05, 1, 0x09, 6, 0xA1, 1, 0x85, 7,
        0x75, 8, 0x95, 1, 0x81, 1,       /* first byte is padding */
        0x05, 7, 0x09, 4, 0x75, 1, 0x81, 2, 0xC0
    };
    static const wh_u8 split[] = {
        0x05, 1, 0x09, 6, 0xA1, 1, 0x85, 7,
        0x05, 7, 0x09, 0xE0, 0x75, 1, 0x95, 1, 0x81, 2,
        0x85, 8, 0x19, 0, 0x29, 0x73, 0x75, 8, 0x81, 0, 0xC0
    };
    static const wh_u8 bitmapReport[] = {7, 0, 1};
    static const wh_u8 arrayReport[] = {4, 5};
    HID_KBD_RESULT splitResult;
    hid_u32 shortReports = 0;
    wh_u8 boot[8];
    HID_KBD_LAYOUT layout;
    HID_KBD_RING ring;
    WRITER w;

    Check(HidParseKeyboard(bitmap, sizeof(bitmap), &layout) == HID_PARSE_OK &&
          layout.ReportId == 7 && layout.Bmp && !layout.ModOff[0],
          "bitmap-only input binds its report ID");
    hidkbd_ring_init(&ring, 200, 20);
    Expect(&w, "\1\x1E", 0);
    Check(hidkbd_ring_report(&ring, &layout, bitmapReport, sizeof(bitmapReport), 0, Write, &w),
          "complete bitmap report is accepted");
    Done(&w, "complete bitmap report makes A");
    Expect(&w, "\1\x9E", 0);
    Check(hidkbd_ring_report(&ring, &layout, bitmapReport, sizeof(bitmapReport) - 1, 1, Write, &w) &&
          ring.ShortReports == 1, "short bitmap report is counted");
    Done(&w, "set bit past Len is ignored and A releases");

    memset(&layout, 0, sizeof(layout));
    layout.Found = 1;
    layout.ReportBits = 16;
    layout.Arr = 1;
    layout.ArrSize = 16;
    layout.ArrCount = 1;
    Check(HidKbdToBootCounted(&layout, arrayReport, 1, boot, &shortReports) &&
          boot[2] == 4 && boot[3] == 0 && shortReports == 1,
          "partial array entry ignores the sentinel and counts the short report");

    Check(HidParseKeyboardLayout(split, sizeof(split), &splitResult) == HID_KBD_NO_KEYS &&
          splitResult.Layout.ReportId == 7 && splitResult.Layout.ModOff[0] &&
          !splitResult.Layout.Arr && splitResult.RoleCount == 1 &&
          splitResult.Roles[0].ReportId == 7 && splitResult.Roles[0].Flags == HID_KBD_ROLE_KEYS,
          "modifier ID binds first and the other ID cannot supply the key array");
}

static void LayoutBounds(void)
{
    static const wh_u8 desc[] = {
        0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x08,
        0x06, 0x00, 0xFF, 0x09, 0x01, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
        0x85, 0x05,
        0x05, 0x07, 0x19, 0x00, 0x29, 0x73, 0x75, 0x08,
        0x95, 17, 0x81, 0x00,
        0x85, 0x09, 0x05, 0x08, 0x19, 0x01, 0x29, 0x03,
        0x75, 0x01, 0x95, 0x03, 0x91, 0x02, 0x95, 9, 0x91, 0x01,
        0x85, 0x0A, 0x95, 2, 0x91, 0x01, 0x09, 1, 0x95, 1, 0x91, 2, 0xC0,
        0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x06,
        0x75, 0x08, 0x95, 1, 0x81, 0x00, 0xC0,
        0x05, 0x01, 0x09, 0x80, 0xA1, 0x01, 0x85, 0x07,
        0x81, 0x00, 0xC0,
        0x09, 0x06, 0xA1, 0x01, 0x85, 0x05,
        0x05, 0x07, 0x09, 0xE0, 0x75, 0x01, 0x95, 1, 0x81, 0x02, 0xC0
    };
    static const wh_u8 overflow[] = {
        0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07,
        0x75, 0x08, 0x95, 1, 0x81, 0, 0x75, 0x01,
        0x96, 0xFF, 0xFF, 0x81, 1, 0xC0
    };
    HID_KBD_RESULT result;
    static const wh_u8 nested[] = {
        0x05, 1, 0x09, 6, 0xA1, 1,
        0xA1, 0, 0xA1, 0, 0xA1, 0, 0xA1, 0, 0xA1, 0, 0xA1, 0, 0xA1, 0,
        0x05, 7, 0x75, 8, 0x95, 1, 0x81, 0,
        0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0
    };
    static const wh_u8 invalidTail[] = {
        0x05, 1, 0x09, 6, 0xA1, 1, 0x05, 7,
        0x75, 8, 0x95, 1, 0x81, 0, 0xC0,
        0x95, 0, 0x81, 1               /* zero count after usable keyboard input */
    };
    HID_KBD_LAYOUT *layout = &result.Layout;
    HP_ITEM item = {0};
    wh_u8 malformed[sizeof(invalidTail) + 4];
    wh_u8 input[19] = {5}, out[8];
    wh_u8 roles[11] = {0};
    unsigned i;

    Check(HidParseKeyboardLayout(desc, sizeof(desc), &result) == HID_PARSE_OK, "composite layout");
    for (i = 0; i < result.RoleCount && i < HID_WALK_REPORTS; i++) {
        if (result.Roles[i].ReportId < sizeof(roles)) {
            roles[result.Roles[i].ReportId] = result.Roles[i].Flags;
        }
    }
    Check(result.RoleCount == 4 && roles[5] == HID_KBD_ROLE_KEYS &&
          roles[6] == HID_KBD_ROLE_CONSUMER && roles[7] == HID_KBD_ROLE_SYSTEM &&
          roles[9] == HID_KBD_ROLE_LEDS, "report roles by ID");
    Check(layout->ReportId == 5 && layout->ArrCount == 16 && layout->ReportBits == 137 && !layout->ModOff[0],
          "array cap, full shared-ID length, first application");
    input[16] = 4;
    input[17] = 5;
    input[18] = 1;
    Check(HidKbdToBoot(layout, input, sizeof(input), out) && out[0] == 0 &&
          out[2] == 4 && out[3] == 0, "only the first sixteen array entries are read");
    Check(HidKbdToBoot(layout, input, sizeof(input) - 1, out) && out[2] == 4,
          "missing shared-ID tail is padded");
    memset(out, 0xCC, sizeof(out));
    Check(layout->LedBits == 12 && !HidKbdLedReport(layout, 7, out, 2) && out[0] == 0xCC,
          "undersized LED buffer unchanged");
    Check(HidKbdLedReport(layout, 7, out, 3) == 3 &&
          out[0] == 9 && out[1] == 7 && out[2] == 0, "complete LED report with padding");

    Check(HidParseKeyboardLayout(overflow, sizeof(overflow), &result) == HID_PARSE_BOUNDS &&
          !layout->Found && !layout->ReportBits && !result.RoleCount, "cumulative offset overflow");
    Check(HidParseKeyboardLayout(overflow, sizeof(overflow) - 4, &result) == HID_PARSE_TRUNCATED,
          "truncated descriptor item");
    Check(HidParseKeyboardLayout(nested, sizeof(nested), &result) == HID_PARSE_OK &&
          layout->ReportBits == 8, "eighth collection keeps usable keys");
    Check(HidParseKeyboardLayout(invalidTail, sizeof(invalidTail), &result) == HID_PARSE_OK &&
          layout->ReportBits == 8, "zero count keeps earlier usable keys");
    memcpy(malformed, invalidTail, sizeof(invalidTail));
    Check(HidParseKeyboardLayout(malformed, 14, &result) == HID_PARSE_INVALID &&
          !layout->Found, "unclosed keyboard collection");
    malformed[15] = 0xA4;
    Check(HidParseKeyboardLayout(malformed, 16, &result) == HID_PARSE_INVALID &&
          !layout->Found, "unclosed Push");
    malformed[15] = 0xFE;
    Check(HidParseKeyboardLayout(malformed, 17, &result) == HID_PARSE_TRUNCATED &&
          !layout->Found, "truncated long item header");
    malformed[16] = 2;
    malformed[17] = 0;
    malformed[18] = 0;
    Check(HidParseKeyboardLayout(malformed, 19, &result) == HID_PARSE_TRUNCATED &&
          !layout->Found, "truncated long item payload");
    malformed[15] = 0x85;
    malformed[16] = 0;
    Check(HidParseKeyboardLayout(malformed, 17, &result) == HID_PARSE_INVALID &&
          !layout->Found, "explicit ID zero");
    malformed[15] = 0x86;
    malformed[17] = 1;
    Check(HidParseKeyboardLayout(malformed, 18, &result) == HID_PARSE_INVALID &&
          !layout->Found, "explicit ID 256");
    malformed[15] = 0xB4;
    Check(HidParseKeyboardLayout(malformed, 16, &result) == HID_PARSE_INVALID &&
          !layout->Found && !result.RoleCount, "unmatched Pop leaves keyboard unowned");
    malformed[15] = 0xC0;
    Check(HidParseKeyboardLayout(malformed, 16, &result) == HID_PARSE_INVALID &&
          !layout->Found && !result.RoleCount, "unmatched End Collection leaves keyboard unowned");
    item.HasRange = 1;
    item.UMin = 0xFFFFFFFEUL;
    item.UMax = 0xFFFFFFFFUL;
    Check(UsageAt(&item, 0) == item.UMin && UsageAt(&item, 2) == item.UMax,
          "usage range clamps on wrap");
}

static void CompositeBounds(void)
{
    static const wh_u8 keyboard[] = {
        0x05, 1, 0x09, 6, 0xA1, 1, 0x85, 1,
        0x05, 7, 0x19, 0xE0, 0x29, 0xE7, 0x75, 1, 0x95, 8, 0x81, 2,
        0x19, 0, 0x29, 0x73, 0x75, 8, 0x95, 6, 0x81, 0, 0xC0
    };
    static const wh_u8 consumer[] = {0x05, 0x0C, 0x09, 1, 0xA1, 1, 0x85, 2};
    static const wh_u8 vendor[] = {0x06, 0, 0xFF, 0x09, 1, 0xA1, 1};
    static const wh_u8 mixed[] = {
        0x75, 8, 0x95, 1, 0x81, 1,      /* unnumbered input */
        0x05, 1, 0x09, 6, 0xA1, 1, 0x85, 1,
        0x05, 7, 0x19, 0x73, 0x29, 0,  /* reversed usage range */
        0x81, 0, 0xC0, 0xFE, 0, 0       /* complete long item at the end */
    };
    static const wh_u8 outputTooLong[] = {
        0x05, 1, 0x09, 6, 0xA1, 1, 0x85, 1,
        0x05, 7, 0x75, 8, 0x95, 1, 0x81, 0,
        0x85, 2, 0x05, 8, 0x09, 1, 0x75, 1, 0x91, 2,
        0x96, 0xFF, 0xFF, 0x91, 1, 0xC0
    };
    static const wh_u8 wide[] = {
        0x85, 2, 0x77, 0, 0, 1, 0, 0x95, 1, 0x81, 1, 0xC0
    };
    static const wh_u8 emptyItems[] = {
        0x85, 2, 0x75, 8, 0x95, 0, 0x81, 2,
        0x75, 0, 0x95, 1, 0x81, 2, 0xC0
    };
    wh_u8 both[160];
    HID_KBD_LAYOUT kbd;
    unsigned i, pos, end;

    Check(HidParseKeyboard(mixed, sizeof(mixed), &kbd) == HID_PARSE_OK &&
          kbd.ReportId == 1 && kbd.ReportBits == 8,
          "unnumbered input and reversed usage range preserve keys");
    Check(HidParseKeyboard(outputTooLong, sizeof(outputTooLong), &kbd) == HID_PARSE_BOUNDS &&
          !kbd.Found, "selected LED report exceeds the bit limit");
    Check(HidParseKeyboard(outputTooLong, sizeof(outputTooLong) - 1, &kbd) == HID_PARSE_INVALID,
          "unclosed collection precedes report length validation");

    memcpy(both, keyboard, sizeof(keyboard));
    pos = sizeof(keyboard);
    memcpy(both + pos, consumer, sizeof(consumer));
    pos += sizeof(consumer);
    for (i = 1; i <= 40; i++) {
        both[pos++] = 0x09;
        both[pos++] = (wh_u8)i;
    }
    both[pos++] = 0x75;
    both[pos++] = 1;
    both[pos++] = 0x95;
    both[pos++] = 40;
    both[pos++] = 0x81;
    both[pos++] = 2;
    both[pos++] = 0xC0;
    Check(HidParseKeyboard(both, pos, &kbd) == HID_PARSE_OK &&
          kbd.ReportId == 1 && kbd.ReportBits == 56, "40 consumer usages preserve keys");

    pos = sizeof(keyboard);
    memcpy(both + pos, vendor, sizeof(vendor));
    pos += sizeof(vendor);
    memcpy(both + pos, emptyItems, sizeof(emptyItems));
    Check(HidParseKeyboard(both, pos + sizeof(emptyItems), &kbd) == HID_PARSE_OK &&
          kbd.ReportId == 1 && kbd.ReportBits == 56, "empty vendor inputs preserve keys");
    memcpy(both + pos, wide, sizeof(wide));
    Check(HidParseKeyboard(both, pos + sizeof(wide), &kbd) == HID_PARSE_OK &&
          kbd.ReportId == 1 && kbd.ReportBits == 56, "wide unrelated input preserves keys");

    both[pos++] = 0x75;
    both[pos++] = 8;
    both[pos++] = 0x95;
    both[pos++] = 1;
    for (i = 2; i <= 18; i++) {
        both[pos++] = 0x85;
        both[pos++] = (wh_u8)i;
        both[pos++] = 0xB1;
        both[pos++] = 2;
    }
    both[pos++] = 0xC0;
    Check(HidParseKeyboard(both, pos, &kbd) == HID_PARSE_OK &&
          kbd.ReportId == 1 && kbd.ReportBits == 56, "17 more feature IDs preserve indexed keys");
    end = pos - sizeof(keyboard);
    memmove(both, both + sizeof(keyboard), end);
    memcpy(both + end, keyboard, sizeof(keyboard));
    Check(HidParseKeyboard(both, pos, &kbd) == HID_PARSE_BOUNDS && !kbd.Found,
          "keys ID first used after all slots are occupied");

    pos = sizeof(keyboard);
    memcpy(both, keyboard, pos);
    memcpy(both + pos, vendor, sizeof(vendor));
    pos += sizeof(vendor);
    for (i = 1; i < 8; i++) {
        both[pos++] = 0xA1;
        both[pos++] = 0;
    }
    for (i = 0; i < 8; i++) both[pos++] = 0xC0;
    Check(HidParseKeyboard(both, pos, &kbd) == HID_PARSE_OK &&
          kbd.ReportId == 1 && kbd.ReportBits == 56, "deep vendor collection preserves keys");
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        Sequences(1, 1);
        Refusals();
        RepeatAndSources();
        RepeatAndLedPolicy();
        RetryBoundaries();
        ConvertedReport();
        KeyboardBinding();
        LayoutBounds();
        CompositeBounds();
    } else if (argc == 2 && !strcmp(argv[1], "nt")) {
        Sequences(1, 0);
    } else if (argc == 2 && !strcmp(argv[1], "ring")) {
        Sequences(0, 1);
    } else {
        return 2;
    }
    printf("%u rows, %u failures\n", rows, failures);
    return failures != 0;
}
