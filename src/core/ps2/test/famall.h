/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * famall.h - one device of every PS/2 pad family, and three plain mice, for
 * the combined probe order fixtures tfamall.c (NT) and dos9x/test/tfam9x.c
 * (DOS and 9x). Most are the fampad model's engine behind famdev.c. The
 * families it does not play are its plain mouse with the identification
 * replies scripted here: ALPS v2, the newer Synaptics format, Elantech v2 to
 * v4 and a TrackPoint. Those replies follow Linux v6.12
 * drivers/input/mouse/alps.c, synaptics.c, elantech.c and trackpoint.c.
 *
 * A byte sent again after a refusal is written again, as on the wire.
 *
 * Both fixtures also print a trace of every pad with its own engine when they
 * are run as "<fixture> trace": the bytes of each direction, what the probe
 * found, and the contacts and pointer events of one gesture with a hole in
 * its stream. run-famall.py compares it with the files in famtrace/.
 */
#ifndef FAMALL_H
#define FAMALL_H

#include <stdarg.h>
#include <stdio.h>
#include "ps2priv.h"
#include "famdev.h"

#if !(PS2_FAM_ALPS_V1 && PS2_FAM_ALPS_V3_V5 && PS2_FAM_ALPS_V4 && PS2_FAM_ALPS_V6 && PS2_FAM_ALPS_V7 && \
      PS2_FAM_ALPS_V8 && PS2_FAM_SYN_OLD && PS2_FAM_ELAN_V1 && PS2_FAM_FOCALTECH && PS2_FAM_CYPRESS && \
      PS2_FAM_SENTELIC && PS2_FAM_LIFEBOOK && PS2_FAM_BYD)
#error the combined fixtures need every family
#endif

#define S_NONE      0
#define S_ALPS2     1
#define S_SYN       2
#define S_ELAN      3
#define S_STICK     4

typedef struct {
    const char *what;
    int family;                 /* of the fampad engine */
    unsigned opts;
    unsigned long fw;
    int script;                 /* S_*: replies that replace the engine's */
    const char *pnp, *product;  /* the host identity */
    int proto, ver;             /* what the probe finds, PS2PAD_NONE: a plain mouse */
    int id;                     /* a plain mouse: its id after the wheel knock */
    const char *name;           /* P->Name on NT */
    const char *model;          /* the evidence and the status name on DOS and 9x */
    int contacts;               /* in that evidence */
} ALL_CASE;

static const ALL_CASE All[] = {
    { "ALPS v1", FAM_ALPS_V1, 0, 0, S_NONE, "", "", PS2PAD_ALPS, 1, 0, "ALPS v1", "ALPS v1", 1 },
    { "ALPS v2", FAM_PLAIN, 0, 0, S_ALPS2, "", "", PS2PAD_ALPS, 2, 0, "ALPS v2", "ALPS v2", 1 },
    { "ALPS v3", FAM_ALPS_V3, 0, 0, S_NONE, "", "", PS2PAD_ALPS, 3, 0, "ALPS v3 (Pinnacle)", "ALPS v3 (Pinnacle)", 2 },
    { "ALPS v3 Rushmore", FAM_ALPS_V3R, 0, 0, S_NONE, "", "", PS2PAD_ALPS, 0x31, 0, "ALPS v3 (Rushmore)",
      "ALPS v3 (Rushmore)", 2 },
    { "ALPS v4", FAM_ALPS_V4, 0, 0, S_NONE, "", "", PS2PAD_ALPS, 4, 0, "ALPS v4", "ALPS v4", 2 },
    { "ALPS v5", FAM_ALPS_V5, 0, 0, S_NONE, "", "", PS2PAD_ALPS, 5, 0, "ALPS v5 (Dolphin)", "ALPS v5 (Dolphin)", 2 },
    { "ALPS v6", FAM_ALPS_V6, 0, 0, S_NONE, "", "", PS2PAD_ALPS, 6, 0, "ALPS v6", "ALPS v6", 1 },
    { "ALPS v7", FAM_ALPS_V7, 0, 0, S_NONE, "", "", PS2PAD_ALPS, 7, 0, "ALPS v7", "ALPS v7", 4 },
    { "ALPS v8 SS4", FAM_ALPS_V8, 0, 0, S_NONE, "", "", PS2PAD_ALPS, 8, 0, "ALPS v8 (SS4)", "ALPS v8 (SS4)", 4 },
    { "ALPS v8 SS5", FAM_ALPS_V8, FAM_OPT_SS5, 0, S_NONE, "", "", PS2PAD_ALPS, 8, 0, "ALPS v8 (SS5)", "ALPS v8 (SS5)", 4 },
    { "older Synaptics", FAM_SYN_OLD, 0, 0, S_NONE, "", "", PS2PAD_SYNAPTICS, PS2_SYN_OLDABS, 0, "Synaptics TouchPad",
      "Synaptics 3.2", 1 },
    { "Synaptics", FAM_PLAIN, 0, 0, S_SYN, "", "", PS2PAD_SYNAPTICS, 0, 0, "Synaptics TouchPad", "Synaptics 7.8", 1 },
    { "Elantech v1", FAM_ELAN_V1, 0, 0, S_NONE, "", "", PS2PAD_ELANTECH, 1, 0, "Elantech v1", "ELAN v1 (firmware 020000)", 3 },
    { "Elantech v2", FAM_PLAIN, 0, 0x020800, S_ELAN, "", "", PS2PAD_ELANTECH, 2, 0, "Elantech v2",
      "ELAN v2 (firmware 020800)", 4 },
    { "Elantech v3", FAM_PLAIN, 0, 0x150500, S_ELAN, "", "", PS2PAD_ELANTECH, 3, 0, "Elantech v3",
      "ELAN v3 (firmware 150500)", 3 },
    { "Elantech v4", FAM_PLAIN, 0, 0x460F01, S_ELAN, "", "", PS2PAD_ELANTECH, 4, 0, "Elantech v4",
      "ELAN v4 (firmware 460f01)", 5 },
    { "FocalTech", FAM_FOCALTECH, 0, 0, S_NONE, "FLT0101", "", PS2PAD_FOCALTECH, 0, 0, "FocalTech", "FocalTech", 5 },
    { "Lifebook", FAM_LIFEBOOK, 0, 0, S_NONE, "", "LifeBook B142", PS2PAD_LIFEBOOK, 3, 0, "Lifebook touch screen",
      "Lifebook touch screen", 1 },
    { "Cypress", FAM_CYPRESS, 0, 0, S_NONE, "", "", PS2PAD_CYPRESS, 0, 0, "Cypress", "Cypress", 5 },
    { "Sentelic", FAM_SENTELIC, 0, 0, S_NONE, "", "", PS2PAD_SENTELIC, 0, 0, "Sentelic", "Sentelic", 2 },
    { "older Sentelic", FAM_SENTELIC, 0, 0xD2, S_NONE, "", "", PS2PAD_SENTELIC, 0, 0, "Sentelic", "Sentelic", 0 },
    { "unselected BYD", FAM_BYD, 0, 0, S_NONE, "", "", PS2PAD_NONE, 0, 3, "", "", 0 },
    { "plain mouse", FAM_PLAIN, FAM_OPT_NO_IMPS, 0, S_NONE, "", "", PS2PAD_NONE, 0, 0, "", "", 0 },
    { "IntelliMouse", FAM_PLAIN, 0, 0, S_NONE, "", "", PS2PAD_NONE, 0, 3, "", "", 0 },
    { "TrackPoint", FAM_PLAIN, FAM_OPT_NO_IMPS, 0, S_STICK, "", "", PS2PAD_NONE, 0, 0, "", "", 0 }
};
#define ALL_CASES ((int)(sizeof(All) / sizeof(All[0])))

/* ---- the trace ---- */
static int Trace;                       /* 1: print, 0: the checks */
static int TraceAt;                     /* bytes on the present line */

static void trace_line(const char *f, ...)
{
    va_list a;

    if (!Trace) return;
    if (TraceAt) putchar('\n');
    TraceAt = 0;
    va_start(a, f);
    vprintf(f, a);
    va_end(a);
    putchar('\n');
}

/* >xx from the host, <xx from the device */
static void trace_byte(int dir, int b)
{
    if (!Trace) return;
    printf("%s%c%02X", TraceAt ? " " : "", dir, b);
    if (++TraceAt == 20) {
        putchar('\n');
        TraceAt = 0;
    }
}

/* ---- the device ---- */
static const ALL_CASE *This;
static FAMDEV Dev;
static UCHAR Sent[8192];
static unsigned NSent;
static int Escape, EscapeArg;           /* an Elantech F8 command: 1 awaits its byte */
static unsigned RefuseAt;               /* this write (from 1) is refused with FE */
static int RefuseForever;               /* and every one after it */

static void dev_init(const ALL_CASE *c)
{
    This = c;
    famdev_init(&Dev, c->family, c->opts, c->script ? 0 : c->fw);
    NSent = RefuseAt = 0;
    RefuseForever = Escape = 0;
    EscapeArg = -1;
}

static void dev_answer(int n, int a, int b, int c)
{
    Dev.dev.out[0] = 0xFA;
    Dev.dev.out[1] = (unsigned char)a;
    Dev.dev.out[2] = (unsigned char)b;
    Dev.dev.out[3] = (unsigned char)c;
    Dev.dev.head = 0;
    Dev.dev.count = (unsigned)n + 1;
}

static int dev_was(unsigned back, int b)
{
    return NSent > back && Sent[NSent - 1 - back] == b;
}

/* the query sliced into the last four Set Resolution arguments, or -1 */
static int dev_sliced(void)
{
    if (!dev_was(2, 0xE8) || !dev_was(4, 0xE8) || !dev_was(6, 0xE8) || !dev_was(8, 0xE8)) return -1;
    return (Sent[NSent - 8] << 6) | (Sent[NSent - 6] << 4) | (Sent[NSent - 4] << 2) | Sent[NSent - 2];
}

static void dev_status(void)
{
    int q = dev_sliced(), three = NSent > 3 && Sent[NSent - 2] == Sent[NSent - 3] && Sent[NSent - 2] == Sent[NSent - 4];
    int r = NSent > 1 ? Sent[NSent - 2] : 0;

    switch (This->script) {
    case S_ALPS2:                       /* Latitude D800 */
        if (three && r == 0xE6) dev_answer(3, 0x00, 0x00, 0x64);
        if (three && r == 0xE7) dev_answer(3, 0x63, 0x03, 0xC8);
        if (three && r == 0xEC) dev_answer(3, 0x10, 0x00, 0x64);
        break;
    case S_SYN:                         /* 7.8, the newer format */
        switch (q) {
        case 0x00: dev_answer(3, 0x08, 0x47, 0x17); break;
        case 0x01: dev_answer(3, 0x3B, 0x47, 0x00); break;
        case 0x02: dev_answer(3, 0x80, 0x47, 0x11); break;
        case 0x03: dev_answer(3, 0x01, 0x88, 0xB1); break;
        case 0x08: dev_answer(3, 0x55, 0x80, 0x40); break;
        case 0x10: dev_answer(3, 0x00, 0x00, 0x00); break;
        }
        break;
    case S_ELAN:
        if (three && r == 0xE6) {
            dev_answer(3, 0x3C, 0x03, 0xC8);
            break;
        }
        if (EscapeArg >= 0) q = EscapeArg;      /* v3 and v4 ask behind F8 */
        EscapeArg = -1;
        switch (q) {
        case 0x00: dev_answer(3, 0x7B, 0xB8, 0xD0); break;
        case 0x01: dev_answer(3, (int)(This->fw >> 16), (int)(This->fw >> 8) & 0xFF, (int)This->fw & 0xFF); break;
        case 0x02: dev_answer(3, 0x00, 0x10, 0x0A); break;
        case 0x03: case 0x04: case 0x10: dev_answer(3, 0x00, 0x00, 0x00); break;
        }
        break;
    }
}

static void dev_write(int b)
{
    b &= 0xFF;
    trace_byte('>', b);
    if (NSent < sizeof(Sent)) Sent[NSent++] = (UCHAR)b;
    if (NSent == RefuseAt || (RefuseForever && NSent > RefuseAt)) {
        dev_answer(0, 0, 0, 0);
        Dev.dev.out[0] = 0xFE;
        return;
    }
    if (This->script == S_ELAN && This->fw && !Dev.dev.pending) {
        if (Escape) {
            Escape = 0;
            EscapeArg = b;
            dev_answer(0, 0, 0, 0);
            return;
        }
        if (b == 0xF8) {
            Escape = 1;
            dev_answer(0, 0, 0, 0);
            return;
        }
        if (b != 0xE9) EscapeArg = -1;
    }
    if (This->script == S_STICK && b == 0xE1 && !Dev.dev.pending) {
        dev_answer(2, 0x01, 0x0E, 0);
        return;
    }
    famdev_write(&Dev, b);
    if (b == 0xE9 && This->script) dev_status();
}

static int dev_read(void)
{
    int b = famdev_byte(&Dev);

    if (b >= 0) trace_byte('<', b);
    return b;
}

/* the first place of these bytes in what was sent, from a start; -1: none */
static int dev_sent(const UCHAR *b, unsigned n, int from)
{
    unsigned i;

    if (from < 0) return -1;
    for (i = (unsigned)from; i + n <= NSent; i++) if (!memcmp(Sent + i, b, n)) return (int)i;
    return -1;
}

/* the first commands of each probe; the ALPS knock is told from Elantech's by
   the resolution before it */
/* One gesture: a finger moves and presses, a second one joins, the stream
   loses bytes, both go on, one lifts, the other lifts. Step N of it, from 0; 0
   when it is over, 2 where the bytes are lost. */
static int trace_step(unsigned n)
{
    switch (n) {
    case 0: famdev_touch(&Dev, 1, 300, 300, 60, 0); return 1;
    case 1: famdev_touch(&Dev, 1, 320, 310, 60, 0); return 1;
    case 2: famdev_touch(&Dev, 1, 340, 320, 60, 1); return 1;
    case 3: case 4: case 5: case 6: famdev_touch2(&Dev, 340, 320, 700, 650 + (int)n * 10, 60, 1); return 1;
    case 7: famdev_touch2(&Dev, 340, 330, 700, 720, 60, 1); return 2;
    case 8: case 9: case 10: case 11: famdev_touch2(&Dev, 350, 330, 700, 650 + (int)n * 10, 60, 0); return 1;
    case 12: case 13: case 14: famdev_touch(&Dev, 1, 300 + (int)n * 10, 330, 60, 0); return 1;
    case 15: famdev_touch(&Dev, 0, 0, 0, 0, 0); return 1;
    case 16: return 1;                  /* BYD lifts by time alone */
    }
    return 0;
}

#ifdef PS2_DOS9X
static const UCHAR KSyn[] = { 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9 };
static const UCHAR KCyp[] = { 0xF6, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9 };
static const UCHAR KElan[] = { 0xF6, 0xE6, 0xE6, 0xE6, 0xE9 };
static const UCHAR KAlps[] = { 0xF6, 0xE8, 0, 0xE6, 0xE6, 0xE6, 0xE9 };
#else
static const UCHAR KSyn[] = { 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9 };
static const UCHAR KCyp[] = { 0xE9, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9 };
static const UCHAR KElan[] = { 0xF6, 0xF5, 0xE6, 0xE6, 0xE6, 0xE9 };
static const UCHAR KAlps[] = { 0xF6, 0xE8, 0, 0xE6, 0xE6, 0xE6, 0xE9 };
#endif
static const UCHAR KFsp[] = { 0xF6, 0xF3, 0x66, 0x88 };

/* Record 0027 section 3.2, steps 3 to 7: where each probe starts, -1 where it
   never ran. */
typedef struct { int syn, cypress, alps, elan, sentelic; } ALL_STEPS;
static void dev_steps(ALL_STEPS *s)
{
    s->syn = dev_sent(KSyn, sizeof(KSyn), 0);
    /* the same command as Synaptics', after it */
    s->cypress = s->syn < 0 ? -1 : dev_sent(KCyp, sizeof(KCyp), s->syn + (int)sizeof(KSyn) - 1);
    s->alps = dev_sent(KAlps, sizeof(KAlps), 0);
    s->elan = dev_sent(KElan, sizeof(KElan), 0);
    s->sentelic = dev_sent(KFsp, sizeof(KFsp), 0);
}

/* Every probe up to the one that knows the device ran, in the order of the
   record, and none after it. */
static int dev_order(const ALL_CASE *c)
{
    ALL_STEPS s;
    int at[5], own[5], i, last;

    dev_steps(&s);
    at[0] = s.syn; own[0] = PS2PAD_SYNAPTICS;
    at[1] = s.cypress; own[1] = PS2PAD_CYPRESS;
#ifdef PS2_DOS9X
    at[2] = s.elan; own[2] = PS2PAD_ELANTECH;
    at[3] = s.alps; own[3] = PS2PAD_ALPS;
#else
    at[2] = s.alps; own[2] = PS2PAD_ALPS;
    at[3] = s.elan; own[3] = PS2PAD_ELANTECH;
#endif
    at[4] = s.sentelic; own[4] = PS2PAD_SENTELIC;
    if (c->pnp[0] || c->product[0]) last = -1;  /* known by the host identity alone */
    else for (last = 0; last < 4 && own[last] != c->proto; last++) {}
    for (i = 0; i < 5; i++) {
        if (i > last ? at[i] >= 0 : at[i] < 0 || (i && at[i] < at[i - 1])) return 0;
    }
    return 1;
}

#endif
