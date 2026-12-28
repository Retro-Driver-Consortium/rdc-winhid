/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tupad.c - host test of src/core/usbpad/upad.c over the real parser and gesture engine,
 * with the descriptor of the simulated pad (padrd.h). Built by build.sh.
 */
#include <stdio.h>
#include <string.h>
#include "upad.h"
#include "rdchset.h"
#include "padrd.h"

static ULONG Now = 1000;
static ULONG CfgGestures = 1, CfgPinch;

ULONG OsTimeMs(void) { return Now; }
OS_IRQL OsLock(void) { return 0; }
void OsUnlock(OS_IRQL o) { (void)o; }
void UsbLog(ULONG l, const char *f, ...) { (void)l; (void)f; }
void UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
ULONG OsGetConfig(const char *n, ULONG d)
{
    if (strcmp(n, "TouchpadGestures") == 0) return CfgGestures;
    return d;
}
ULONG RdcGetConfig(const char *n, ULONG d)
{
    if (strcmp(n, "TouchpadPinch") == 0) return CfgPinch;
    return d;
}

static int Fails, Checks;
static void chk(int c, const char *what)
{
    Checks++;
    if (!c) {
        Fails++;
        printf("FAIL %s\n", what);
    }
}

/* what the host has read so far */
static struct {
    long x, y, wheel, pan, mice, keys, presses[5], releases[5], ctrlmakes, ctrlbreaks, badkey;
    UCHAR buttons;
} H;

static void drain(UPAD *p)
{
    UCHAR r[UPAD_REPORT_MAX];
    ULONG n;
    int i;

    while ((n = upad_take(p, r, sizeof(r))) != 0) {
        if (r[0] == UPAD_ID_MOUSE) {
            chk(n == 8, "mouse report length");
            H.mice++;
            H.x += (short)(r[2] | r[3] << 8);
            H.y += (short)(r[4] | r[5] << 8);
            H.wheel += (signed char)r[6];
            H.pan += (signed char)r[7];
            for (i = 0; i < 5; i++) {
                int was = H.buttons >> i & 1, is = r[1] >> i & 1;
                if (!was && is) H.presses[i]++;
                if (was && !is) H.releases[i]++;
            }
            H.buttons = r[1];
        } else {
            chk(r[0] == UPAD_ID_KEYBOARD && n == 9, "keyboard report form");
            H.keys++;
            if (r[1] == 1) H.ctrlmakes++;
            else if (r[1] == 0) H.ctrlbreaks++;
            else H.badkey++;
        }
    }
    chk(!upad_pending(p), "queue drained");
}

/* a frame of n contacts in pad units; 4095 units = 105 mm, 2047 = 65 mm */
static void frame(UPAD *p, int n, const int (*c)[3], int button, int count)
{
    UCHAR r[23];
    int k;

    memset(r, 0, sizeof(r));
    r[0] = 1;
    for (k = 0; k < 3 && k < n; k++) {
        UCHAR *f = r + 1 + 6 * k;
        f[0] = 3;
        f[1] = (UCHAR)c[k][0];
        f[2] = (UCHAR)c[k][1];
        f[3] = (UCHAR)(c[k][1] >> 8);
        f[4] = (UCHAR)c[k][2];
        f[5] = (UCHAR)(c[k][2] >> 8);
    }
    r[21] = (UCHAR)(count < 0 ? n : count);
    r[22] = (UCHAR)button;
    upad_input(p, r, sizeof(r));
    Now += 10;
}

/* the n contacts from id on, each reported once more with the tip off */
static void lift(UPAD *p, int id, int n)
{
    UCHAR r[23];
    int k;

    memset(r, 0, sizeof(r));
    r[0] = 1;
    for (k = 0; k < n; k++) r[2 + 6 * k] = (UCHAR)(id + k);
    r[21] = (UCHAR)n;
    upad_input(p, r, sizeof(r));
    Now += 10;
}

static void settle(UPAD *p)
{
    int i;

    for (i = 0; i < 100; i++) {
        Now += 20;
        upad_tick(p);
    }
    drain(p);
}

static UPAD P;

static void open_pad(void)
{
    chk(upad_open(&P, PadDesc, sizeof(PadDesc)) == 0, "the pad opens");
    memset(&H, 0, sizeof(H));
}

static void one_finger(UPAD *p, int id, int x0, int y0, int x1, int y1, int steps)
{
    int i, c[1][3];

    for (i = 0; i <= steps; i++) {
        c[0][0] = id;
        c[0][1] = x0 + (x1 - x0) * i / steps;
        c[0][2] = y0 + (y1 - y0) * i / steps;
        frame(p, 1, c, 0, -1);
    }
}

static void test_recognise(void)
{
    static const UCHAR mouse[] = {
        0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00,
        0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02, 0x75, 0x05, 0x95, 0x01, 0x81, 0x03,
        0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02,
        0x81, 0x06, 0xC0 };
    UCHAR cut[sizeof(PadDesc)], buf[16], id = 0;
    ULONG i, n;

    static const UCHAR keyboard[] = {
        0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00,
        0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xC0 };
    static const UCHAR down[] = { 1, 7, 0xFB }, up[] = { 0, 0, 0 };

    chk(upad_open(&P, keyboard, sizeof(keyboard)) != 0, "a device with no pointer is refused");
    chk(upad_open(&P, mouse, sizeof(mouse)) == 0 && P.Plain && P.InputLen == 3, "a mouse is served as one");
    memset(&H, 0, sizeof(H));
    chk(upad_mode_report(&P, buf, sizeof(buf)) == 0 && upad_pad_type_report(&P, &id) == 0,
        "a plain mouse is asked for no mode");
    upad_input(&P, down, sizeof(down));
    upad_tick(&P);
    drain(&P);
    chk(H.x == 7 && H.y == -5 && H.buttons == 1, "a plain mouse without report IDs moves and clicks");
    upad_release(&P);
    drain(&P);
    chk(H.buttons == 0 && !upad_busy(&P), "release lifts a plain mouse's button");
    upad_input(&P, up, sizeof(up));
    chk(!upad_pending(&P), "an unchanged report gives nothing");
    chk(upad_open(&P, PadDesc, 0) != 0, "an empty descriptor is refused");
    /* no configuration collection: the Input Mode usage turned into another one */
    memcpy(cut, PadDesc, sizeof(cut));
    for (i = 0; i + 1 < sizeof(cut); i++)
        if (cut[i] == 0x09 && cut[i + 1] == 0x52) cut[i + 1] = 0x53;
    chk(upad_open(&P, cut, sizeof(cut)) == 0 && P.Plain && !P.Gestures, "a pad with no Input Mode is a plain mouse");
    {
        static const UCHAR move[] = { 5, 1, 10, 0xF6 };
        int c[1][3] = { { 1, 800, 900 } };

        memset(&H, 0, sizeof(H));
        frame(&P, 1, c, 0, -1);
        chk(!upad_pending(&P), "its touch reports are not read");
        upad_input(&P, move, sizeof(move));
        drain(&P);
        chk(H.x == 10 && H.y == -10 && H.presses[0] == 1, "its mouse reports are");
    }

    open_pad();
    chk(P.InputLen == 23, "the longest input report of the test pad is 23 bytes");
    n = upad_mode_report(&P, buf, sizeof(buf));
    chk(n == 2 && buf[0] == 3 && buf[1] == 3, "Input Mode 3 in feature report 3");
    n = upad_pad_type_report(&P, &id);
    chk(n == 2 && id == 2, "the Pad Type feature is report 2 of one byte");
}

/* A lift report can be lost: by a slow machine, or a bad cable. A whole frame names every contact,
   so one it does not name is gone. */
static void tap_one(UPAD *p, int id, int x, int y)
{
    int i;

    for (i = 0; i < 8; i++) one_finger(p, id, x, y, x, y, 1);
    lift(p, id, 1);
}

static void lost_lift(void)
{
    one_finger(&P, 1, 800, 900, 1970, 900, 50);     /* and its lift never arrives */
    settle(&P);
    memset(&H, 0, sizeof(H));
}

static void test_lost_lift(void)
{
    int c[2][3], five4[4][3], i;

    open_pad();
    lost_lift();
    tap_one(&P, 2, 1950, 900);
    settle(&P);
    chk(H.presses[0] == 1 && H.presses[1] == 0 && H.buttons == 0, "after a lost lift a tap is one left click");

    open_pad();
    one_finger(&P, 1, 800, 900, 1970, 900, 50);
    drain(&P);
    memset(&H, 0, sizeof(H));
    one_finger(&P, 5, 800, 900, 1970, 900, 50);     /* at once: no pause tells the two apart */
    lift(&P, 5, 1);
    drain(&P);
    chk(H.x > 100 && H.pan == 0 && H.wheel == 0, "after a lost lift one finger moves the pointer, it does not scroll");

    open_pad();
    lost_lift();
    for (i = 0; i <= 50; i++) {
        c[0][0] = 3; c[0][1] = 1500; c[0][2] = 600 + 12 * i;
        c[1][0] = 4; c[1][1] = 2300; c[1][2] = 600 + 12 * i;
        frame(&P, 2, c, 0, -1);
    }
    lift(&P, 3, 2);
    settle(&P);
    chk(H.wheel < -3 && H.presses[0] + H.presses[1] == 0, "after a lost lift two fingers scroll");

    open_pad();
    lost_lift();
    for (i = 0; i < 30; i++) {
        c[0][0] = 9; c[0][1] = 2000; c[0][2] = 900;
        frame(&P, 1, c, i >= 5 && i < 20, -1);
    }
    lift(&P, 9, 1);
    settle(&P);
    chk(H.presses[0] == 1 && H.presses[1] == 0 && H.buttons == 0, "after a lost lift the pad's button is the left button");

    /* the same id again, after a pause: a new touch, not a jump of the old one */
    open_pad();
    lost_lift();
    tap_one(&P, 1, 600, 400);
    settle(&P);
    chk(H.x == 0 && H.y == 0 && H.presses[0] == 1 && H.releases[0] == 1,
        "a contact id used again after silence is a new finger");

    /* a number repeated in one frame is not heard: the frame does what it does without the repeat */
    for (i = 0; i < 3; i++) {
        static const int first[3] = { 1670, 1970, 900 }, again[3] = { 1370, 1970, 1970 };
        int x, y, presses;

        open_pad();
        lost_lift();
        c[0][0] = 1; c[0][1] = first[i]; c[0][2] = 900;
        frame(&P, 1, c, 0, -1);
        lift(&P, 1, 1);
        settle(&P);
        x = H.x; y = H.y; presses = H.presses[0];
        open_pad();
        lost_lift();
        c[0][0] = c[1][0] = 1; c[0][1] = first[i]; c[1][1] = again[i]; c[0][2] = c[1][2] = 900;
        frame(&P, 2, c, 0, -1);
        lift(&P, 1, 1);
        settle(&P);
        chk(H.x == x && H.y == y && H.presses[0] == presses && H.presses[1] == 0, "a repeated number in a frame changes nothing");
    }

    /* a frame over two reports: all four are named, none is dropped between the two */
    open_pad();
    for (i = 0; i < 4; i++) { five4[i][0] = i; five4[i][1] = 800 + 500 * i; five4[i][2] = 900; }
    for (i = 0; i < 5; i++) {
        frame(&P, 3, (const int (*)[3])five4, 0, 4);
        frame(&P, 1, (const int (*)[3])(five4 + 3), 0, 0);
    }
    for (i = 0, c[0][0] = 7; i < 10; i++) {         /* the four lifts are lost: one finger moves */
        c[0][1] = 1000 + 60 * i; c[0][2] = 900;
        frame(&P, 1, c, 0, -1);
    }
    lift(&P, 7, 1);
    drain(&P);
    chk(H.x > 50 && H.wheel == 0, "four lost lifts are dropped by the next whole frame");

    /* the pad's button comes down with two new fingers in the frame that shows the loss */
    open_pad();
    one_finger(&P, 1, 800, 900, 1970, 900, 50);
    drain(&P);
    memset(&H, 0, sizeof(H));
    for (i = 0; i < 20; i++) {
        c[0][0] = 3; c[0][1] = 1500; c[0][2] = 900;
        c[1][0] = 4; c[1][1] = 2300; c[1][2] = 900;
        frame(&P, 2, c, 1, -1);
    }
    lift(&P, 3, 2);
    settle(&P);
    chk(H.presses[1] == 1 && H.presses[0] == 0, "two new fingers with the button click right after a lost lift");

    /* a pad that reports only changes: two fingers rest, then go on scrolling */
    open_pad();
    for (i = 0; i <= 25; i++) {
        c[0][0] = 3; c[0][1] = 1500; c[0][2] = 600 + 12 * i;
        c[1][0] = 4; c[1][1] = 2300; c[1][2] = 600 + 12 * i;
        frame(&P, 2, c, 0, -1);
    }
    drain(&P);
    Now += 1500;
    memset(&H, 0, sizeof(H));
    for (i = 26; i <= 50; i++) {
        c[0][0] = 3; c[0][1] = 1500; c[0][2] = 600 + 12 * i;
        c[1][0] = 4; c[1][1] = 2300; c[1][2] = 600 + 12 * i;
        frame(&P, 2, c, 0, -1);
    }
    drain(&P);
    chk(H.wheel < -1 && H.presses[0] + H.presses[1] == 0, "a scroll goes on after a rest without reports");
}

static void test_gestures(void)
{
    int c[2][3], i;

    open_pad();
    one_finger(&P, 1, 800, 900, 1970, 900, 50);
    lift(&P, 1, 1);
    drain(&P);
    chk(H.x > 100 && H.y == 0, "a finger moving right moves the pointer right");
    chk(H.buttons == 0 && H.presses[0] == 0, "a long motion clicks nothing");

    open_pad();
    for (i = 0; i < 8; i++) one_finger(&P, 2, 1950, 900, 1950, 900, 1);
    lift(&P, 2, 1);
    drain(&P);
    settle(&P);
    chk(H.presses[0] == 0 || H.presses[0] == 1, "one tap at most");
    chk(H.presses[0] == 1 && H.releases[0] == 1 && H.buttons == 0, "a tap is one left click");
    chk(H.x == 0 && H.y == 0, "a tap moves nothing");

    open_pad();
    for (i = 0; i <= 50; i++) {
        c[0][0] = 3; c[0][1] = 1500; c[0][2] = 600 + 12 * i;
        c[1][0] = 4; c[1][1] = 2300; c[1][2] = 600 + 12 * i;
        frame(&P, 2, c, 0, -1);
    }
    lift(&P, 3, 2);
    drain(&P);
    settle(&P);
    chk(H.wheel < -3 && H.pan == 0 && H.x == 0 && H.y == 0,
        "two fingers down scroll the page down and move nothing");
    chk(H.presses[0] + H.presses[1] == 0, "a scroll clicks nothing");

    open_pad();
    for (i = 0; i < 6; i++) {
        c[0][0] = 7; c[0][1] = 1500; c[0][2] = 900;
        c[1][0] = 8; c[1][1] = 2300; c[1][2] = 900;
        frame(&P, 2, c, 0, -1);
    }
    lift(&P, 7, 2);
    drain(&P);
    settle(&P);
    chk(H.presses[1] == 1 && H.releases[1] == 1 && H.presses[0] == 0, "a two finger tap is a right click");

    /* no Pad Type read: the pad is taken for a ClickPad, and one finger off the corner is left */
    open_pad();
    for (i = 0; i < 20; i++) {
        c[0][0] = 9; c[0][1] = 2000; c[0][2] = 1500;
        frame(&P, 1, c, i >= 5 && i < 15, -1);
    }
    lift(&P, 9, 1);
    drain(&P);
    settle(&P);
    chk(H.presses[0] == 1 && H.releases[0] == 1, "the pad's button is one left click");
}

/* Five fingers on a pad whose report holds three: a frame of two reports, the second with a
   contact count of 0. */
static void five(UPAD *p, int dy, int tip)
{
    int c[5][3], k, part;

    for (k = 0; k < 5; k++) {
        c[k][0] = k + 1;
        c[k][1] = 900 + 400 * k;
        c[k][2] = 700 + dy;
    }
    for (part = 0; part < 2; part++) {
        UCHAR r[23];

        memset(r, 0, sizeof(r));
        r[0] = 1;
        for (k = 0; k < (part ? 2 : 3); k++) {
            const int *f = c[3 * part + k];

            r[1 + 6 * k] = (UCHAR)(tip ? 3 : 1);
            r[2 + 6 * k] = (UCHAR)f[0];
            r[3 + 6 * k] = (UCHAR)f[1];
            r[4 + 6 * k] = (UCHAR)(f[1] >> 8);
            r[5 + 6 * k] = (UCHAR)f[2];
            r[6 + 6 * k] = (UCHAR)(f[2] >> 8);
        }
        r[21] = (UCHAR)(part ? 0 : 5);
        upad_input(p, r, sizeof(r));
    }
    Now += 10;
}

static void test_many_contacts(void)
{
    int i, k, down = 0;

    open_pad();
    for (i = 0; i <= 20; i++) five(&P, 15 * i, 1);
    for (k = 0; k < PTP_MAX_CONTACTS; k++) down += P.Ptp.C[k].Down != 0;
    chk(down == 5, "the contacts of both reports are down");
    five(&P, 300, 0);
    for (down = k = 0; k < PTP_MAX_CONTACTS; k++) down += P.Ptp.C[k].Down != 0;
    chk(down == 0, "the contacts of both reports are up again");
    settle(&P);
    chk(H.x == 0 && H.y == 0, "five fingers do not move the pointer");
    memset(&H, 0, sizeof(H));
    one_finger(&P, 1, 800, 900, 1970, 900, 20);
    drain(&P);
    chk(H.x > 0, "one finger moves it afterwards");
}

static void test_mouse_mode(void)
{
    static const UCHAR move[] = { 5, 1, 10, 0xF6 }, up[] = { 5, 0, 0, 0 };
    static const UCHAR other[] = { 9, 1, 10, 10 };

    open_pad();
    upad_input(&P, move, sizeof(move));
    upad_input(&P, up, sizeof(up));
    drain(&P);
    chk(H.x == 10 && H.y == -10 && H.presses[0] == 1 && H.releases[0] == 1,
        "a pad still in mouse mode moves the pointer and clicks");
    memset(&H, 0, sizeof(H));
    upad_input(&P, other, sizeof(other));
    upad_input(&P, move, 0);
    chk(!upad_pending(&P), "an unknown report and an empty transfer give nothing");

    CfgGestures = 0;
    open_pad();
    {
        UCHAR b[8];
        chk(upad_mode_report(&P, b, sizeof(b)) == 2 && b[0] == 3 && b[1] == 0,
            "TouchpadGestures 0 asks for mouse mode");
    }
    one_finger(&P, 1, 800, 900, 1970, 900, 20);
    chk(!upad_pending(&P), "with gestures off contacts are not read");
    CfgGestures = 1;
}

static void test_release_order(void)
{
    static const UCHAR down[] = { 5, 1, 0, 0 }, move[] = { 5, 1, 5, 0 };
    UCHAR r[UPAD_REPORT_MAX];
    int i, c[1][3];

    open_pad();
    upad_input(&P, down, sizeof(down));
    chk(upad_take(&P, r, sizeof(r)) == 8 && r[1] == 1, "the button reaches the host");
    for (i = 0; i < 5; i++) upad_input(&P, move, sizeof(move));
    upad_release(&P);
    chk(upad_take(&P, r, sizeof(r)) == 8 && r[1] == 0 && !upad_pending(&P),
        "the release is the next report, ahead of unread motion");

    open_pad();
    upad_input(&P, down, sizeof(down));
    drain(&P);
    c[0][0] = 1; c[0][1] = 800; c[0][2] = 900;
    frame(&P, 1, c, 0, -1);
    drain(&P);
    chk(H.buttons == 0, "a touch report ends a mouse-mode button");
}

static void test_queue_and_release(void)
{
    UCHAR move[] = { 5, 0, 100, 0 };
    int i, c[1][3];

    open_pad();
    for (i = 0; i < 400; i++) upad_input(&P, move, sizeof(move));
    chk(P.Count == 1, "unread motion with the same buttons is one event");
    drain(&P);
    chk(H.x == 40000 && H.mice == 2, "motion past a report's range comes in the next report");

    open_pad();
    for (i = 0; i < 101; i++) {
        move[1] = (UCHAR)((i & 1) == 0);
        upad_input(&P, move, sizeof(move));
    }
    chk(P.Count == UPAD_QUEUE && P.Lost == 101 - UPAD_QUEUE, "a full queue drops the oldest");
    drain(&P);
    chk(H.buttons == 1, "the newest button state survives a full queue");
    upad_release(&P);
    drain(&P);
    chk(H.buttons == 0, "release lifts a button a mouse report held");

    open_pad();
    for (i = 0; i < 10; i++) {
        c[0][0] = 9; c[0][1] = 2000; c[0][2] = 1500;
        frame(&P, 1, c, 1, -1);
    }
    drain(&P);
    chk(H.buttons == 1, "the pad's button is held");
    upad_release(&P);
    drain(&P);
    chk(H.buttons == 0, "release lifts a button the engine held");
    chk(!upad_busy(&P), "nothing is pending after release");
    one_finger(&P, 1, 800, 900, 1970, 900, 20);
    drain(&P);
    chk(H.x > 0, "the pad works after release");
}

static void test_pinch(void)
{
    int i, c[2][3];

    CfgPinch = 1;
    open_pad();
    for (i = 0; i <= 40; i++) {
        c[0][0] = 1; c[0][1] = 1800 - 20 * i; c[0][2] = 900;
        c[1][0] = 2; c[1][1] = 2200 + 20 * i; c[1][2] = 900;
        frame(&P, 2, c, 0, -1);
    }
    lift(&P, 1, 2);
    drain(&P);
    settle(&P);
    chk(H.ctrlmakes >= 1 && H.ctrlmakes == H.ctrlbreaks && H.badkey == 0, "pinch holds Ctrl and lets it go");
    chk(H.wheel > 0, "fingers apart zoom in with the wheel");

    open_pad();
    for (i = 0; i <= 40; i++) {
        c[0][0] = 1; c[0][1] = 1800 - 20 * i; c[0][2] = 900;
        c[1][0] = 2; c[1][1] = 2200 + 20 * i; c[1][2] = 900;
        frame(&P, 2, c, 0, -1);
    }
    upad_release(&P);
    drain(&P);
    chk(H.ctrlmakes == H.ctrlbreaks && !upad_busy(&P), "release lets Ctrl go");
    CfgPinch = 0;
}

/* A host that zooms by itself is sent the steps and no Ctrl key. */
static LONG Zoomed;
static int ZoomHost;         /* so many steps are taken, then none */

static UPAD P;

static UCHAR ZoomHook(void *Context, SHORT Detents)
{
    if (Context != &P) return 0;
    if (ZoomHost <= 0) return 0;
    ZoomHost--;
    Zoomed += Detents;
    return 1;
}

static void test_zoom_host(void)
{
    int i, k, c[2][3];

    CfgPinch = 1;
    for (k = 0; k < 3; k++) {
        ZoomHost = k == 0 ? 0 : k == 1 ? 1000 : 1;
        Zoomed = 0;
        open_pad();
        P.Zoom = ZoomHook;
        P.ZoomContext = &P;
        for (i = 0; i <= 40; i++) {
            c[0][0] = 1; c[0][1] = 1800 - 20 * i; c[0][2] = 900;
            c[1][0] = 2; c[1][1] = 2200 + 20 * i; c[1][2] = 900;
            frame(&P, 2, c, 0, -1);
        }
        lift(&P, 1, 2);
        settle(&P);
        if (k == 2) chk(Zoomed > 0 && H.ctrlmakes == 1 && H.wheel > 0, "a host that goes away in a pinch leaves the rest to Ctrl and the wheel");
        else if (k) chk(Zoomed > 0 && H.keys == 0 && H.wheel == 0, "a host that zooms gets the steps alone");
        else chk(Zoomed == 0 && H.ctrlmakes >= 1 && H.wheel > 0, "one that does not gets Ctrl and the wheel");
        chk(H.ctrlmakes == H.ctrlbreaks, "and no Ctrl is left down");
    }
    CfgPinch = 0;
}

static void test_other_input(void)
{
    static UCHAR d[sizeof(PadDesc) + 32];
    static const struct { UCHAR page, usage, flags, want; const char *what; UCHAR items; } t[] = {
        { 0x01, 0x06, 0x02, UPAD_OTHER_KEYBOARD, "a keyboard is told", 0x08 },
        { 0x01, 0x07, 0x02, UPAD_OTHER_KEYBOARD, "a keypad is a keyboard", 0x08 },
        { 0x0C, 0x01, 0x02, UPAD_OTHER_INPUT, "consumer keys are other input", 0x0C },
        { 0x0D, 0x04, 0x02, UPAD_OTHER_INPUT, "a touch screen is other input", 0x0D },
        { 0x01, 0x06, 0x03, 0, "a collection of padding is none", 0x07 },
        { 0x01, 0x01, 0x02, UPAD_OTHER_INPUT, "a pointer that is no mouse is other input", 0x09 },
        { 0x01, 0x02, 0x02, 0, "a second mouse is none", 0x09 },
        { 0x01, 0x02, 0x02, UPAD_OTHER_KEYBOARD, "keys in a mouse's collection are a keyboard", 0x07 },
        { 0x0D, 0x05, 0x02, UPAD_OTHER_KEYBOARD, "and in a touch pad's", 0x07 }
    };
    static const UCHAR vendor[] = { 0x06, 0x00, 0xFF, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x55, 0x75, 0x08,
                                    0x95, 0x01, 0x09, 0x01, 0x81, 0x02, 0xC0 };
    unsigned i;

    chk(upad_other_input(PadDesc, sizeof(PadDesc)) == 0, "a pad with its mouse has no other input");
    memcpy(d, PadDesc, sizeof(PadDesc));
    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        UCHAR add[] = { 0x05, 0, 0x09, 0, 0xA1, 0x01, 0x85, 0x55, 0x05, 0x07, 0x09, 0x04, 0x15, 0,
                        0x25, 1, 0x75, 0x08, 0x95, 0x01, 0x81, 0, 0xC0 };
        add[1] = t[i].page;
        add[3] = t[i].usage;
        add[9] = t[i].items;
        add[21] = t[i].flags;
        memcpy(d + sizeof(PadDesc), add, sizeof(add));
        chk(upad_other_input(d, sizeof(PadDesc) + sizeof(add)) == t[i].want, t[i].what);
    }
    memcpy(d + sizeof(PadDesc), vendor, sizeof(vendor));
    chk(upad_other_input(d, sizeof(PadDesc) + sizeof(vendor)) == 0, "vendor-defined input is none");
    d[sizeof(PadDesc) + 1] = 0xFF;
    d[sizeof(PadDesc) + 2] = 0x01;
    chk(upad_other_input(d, sizeof(PadDesc) + sizeof(vendor)) == 0, "nor is a maker's page below FF00");
    d[sizeof(PadDesc) + 1] = 0xD0;
    d[sizeof(PadDesc) + 2] = 0xF1;
    chk(upad_other_input(d, sizeof(PadDesc) + sizeof(vendor)) == UPAD_OTHER_INPUT, "a security key is other input");
}

static void test_descriptor(void)
{
    UCHAR d[256];
    HID_MOUSE_LAYOUT m;
    HID_KBD_LAYOUT k;
    ULONG n;

    open_pad();
    n = upad_report_descriptor(&P, d, sizeof(d));
    chk(n != 0 && HidParseMouse(d, n, &m) == USB_OK && m.Kind == HID_PTR_MOUSE && m.ReportId == UPAD_ID_MOUSE &&
        m.ReportBits == 56 && m.X.Relative && m.X.Size == 16 && m.Wheel.Valid && m.Pan.Valid &&
        m.Buttons.Count == 5, "the presented mouse is what upad_take sends");
    chk(HidParseKeyboard(d, n, &k) != USB_OK, "no keyboard without pinch");
    chk(upad_report_descriptor(&P, d, n - 1) == 0, "a short descriptor buffer is refused");
    CfgPinch = 1;
    open_pad();
    n = upad_report_descriptor(&P, d, sizeof(d));
    chk(HidParseKeyboard(d, n, &k) == USB_OK && k.ReportId == UPAD_ID_KEYBOARD && k.ReportBits == 64,
        "the presented keyboard is what upad_take sends");
    CfgPinch = 0;
}

/* The Pad Type is read again while a button is down. */
static void test_type_again(void)
{
    static const int one[1][3] = { { 1, 2000, 1000 } };
    UCHAR reply[2];

    open_pad();
    chk(upad_pad_type_report(&P, &reply[0]) == 2, "a pad type");
    reply[1] = 0;
    upad_pad_type(&P, reply, 2);
    frame(&P, 1, one, 1, -1);
    drain(&P);
    chk(H.buttons == 1, "the pad's button is down");
    upad_pad_type(&P, reply, 2);
    drain(&P);
    chk(H.buttons == 1, "the same type changes nothing");
    frame(&P, 1, one, 0, -1);
    drain(&P);
    chk(H.buttons == 0, "and its release comes");
    frame(&P, 1, one, 1, -1);
    reply[1] = 0x11;        /* the type is in one half of the byte */
    upad_pad_type(&P, reply, 2);
    drain(&P);
    chk(H.presses[0] == 2 && H.buttons == 0, "another type lets go of it");
}

/* Windows 95: a button change comes a gap after the one before. */
static void test_gap(void)
{
    static const UCHAR down[] = { 5, 1, 0, 0 }, up[] = { 5, 0, 0, 0 }, move[] = { 5, 0, 9, 0 };
    static const int two[2][3] = { { 1, 2000, 1000 }, { 2, 2600, 1000 } };
    ULONG last = 0, first = 0, end = 0, i, k, n;
    UCHAR r[UPAD_REPORT_MAX], held = 0;
    long x = 0, changes = 0;

    CfgPinch = 0;
    for (k = 0; k < 3; k++) {
        open_pad();
        P.Gap = 1;
        held = 0;
        x = changes = 0;
        last = Now - 1000;
        /* a tap, a double tap, a two-finger tap: read as fast as the pad gives it */
        for (i = 0; i <= (k == 1); i++) {
            if (k == 2) {
                frame(&P, 2, two, 0, -1);
                frame(&P, 2, two, 0, -1);
                lift(&P, 1, 2);
            } else {
                one_finger(&P, 1, 2000, 1000, 2000, 1000, 2);
                lift(&P, 1, 1);
            }
        }
        for (i = 0; i < 100; i++) {
            while ((n = upad_take(&P, r, sizeof(r))) != 0) {
                x += (short)(r[2] | r[3] << 8);
                if (r[1] != held) {
                    chk(Now - last >= UPAD_GAP_MS, "a gap between two button changes");
                    chk((held & r[1]) == 0, "one change at a time");
                    last = Now;
                    held = r[1];
                    changes++;
                    first = 0;
                } else if ((r[2] | r[3]) && !first) {
                    first = Now;
                    chk(!held && Now - last >= UPAD_GAP_MS, "the step comes a gap after the release");
                } else if (r[2] | r[3]) {
                    end = Now;
                    chk(Now - first >= UPAD_GAP_MS, "and back a gap later");
                }
            }
            chk(!P.Count || !upad_pending(&P), "what stays is waiting for its gap");
            chk(!upad_owed(&P) || upad_busy(&P), "and the tick goes on until it is out");
            Now += 20;
            upad_tick(&P);
        }
        chk(changes == (k == 1 ? 4 : 2) && !held, "every press and every release comes");
        chk(x == 0 && end > first && first > last, "one step and back, and the pointer is where it was");
        chk(!upad_busy(&P) && !upad_pending(&P) && !upad_owed(&P), "then it is quiet");
    }
    /* motion of its own after the release makes the step needless */
    open_pad();
    P.Gap = 1;
    one_finger(&P, 1, 2000, 1000, 2000, 1000, 2);
    lift(&P, 1, 1);
    for (i = 0; i < 40 && P.Nudge != 2; i++) {
        Now += 20;
        upad_tick(&P);
        while (upad_take(&P, r, sizeof(r))) {}
    }
    Now += UPAD_GAP_MS;
    chk(P.Nudge == 2, "a release was read");
    upad_input(&P, move, sizeof(move));
    while (upad_take(&P, r, sizeof(r))) {}
    chk(P.Nudge == 0, "the finger's motion told the state");
    /* a stop between press and release: the release says how long it waits */
    open_pad();
    P.Gap = 1;
    upad_input(&P, down, sizeof(down));
    chk(upad_take(&P, r, sizeof(r)) && r[1] == 1, "a press");
    upad_release(&P);
    chk(!upad_pending(&P) && upad_owed(&P) && upad_busy(&P), "the release waits its gap");
    Now += UPAD_GAP_MS;
    chk(upad_take(&P, r, sizeof(r)) && r[1] == 0, "and is there after it");
    /* a press after the step takes the step back with it */
    Now += UPAD_GAP_MS;
    upad_tick(&P);
    chk(upad_take(&P, r, sizeof(r)) && r[2] == 1 && r[1] == 0 && P.Nudge == 1, "a step");
    Now += UPAD_GAP_MS;
    upad_input(&P, down, sizeof(down));
    chk(upad_take(&P, r, sizeof(r)) && r[1] == 1 && r[2] == 0xFF && r[3] == 0xFF && !P.Nudge, "and back with the press");
    upad_input(&P, up, sizeof(up));
    Now += UPAD_GAP_MS;
    upad_take(&P, r, sizeof(r));
    Now += UPAD_GAP_MS;
    upad_tick(&P);
    upad_take(&P, r, sizeof(r));
    Now += UPAD_GAP_MS;
    upad_input(&P, down, sizeof(down));
    P.Queue[P.Head].Dx = -70000;
    chk(P.Nudge == 1 && upad_take(&P, r, sizeof(r)) && (r[2] | r[3] << 8) == 0x8001, "and never beyond the range");
    while (upad_take(&P, r, sizeof(r))) {}
    /* nobody reads: no tick for what is due */
    upad_input(&P, up, sizeof(up));
    chk(upad_busy(&P), "a tick for the gap");
    Now += UPAD_GAP_MS;
    chk(!upad_busy(&P) && upad_owed(&P) && upad_pending(&P), "and none for a reader that is not there");
    /* elsewhere nothing waits, also not right after the clock began */
    open_pad();
    Now = 10;
    upad_input(&P, down, sizeof(down));
    upad_input(&P, up, sizeof(up));
    chk(upad_take(&P, r, sizeof(r)) && upad_take(&P, r, sizeof(r)) && r[1] == 0 && !upad_busy(&P), "no gap elsewhere");
}

/* ---- the pad's own clock (Scan Time) ---- */

/* PadDesc with the bytes of its Scan Time items changed: the exponent, the unit and the largest value */
static void open_clock(int usage, int exponent, int unit, unsigned max)
{
    UCHAR d[sizeof(PadDesc)];
    ULONG i, found = 0;

    memcpy(d, PadDesc, sizeof(d));
    for (i = 0; i + 23 < sizeof(d); i++) {
        if (d[i] != 0x55 || d[i + 1] != 0x0C || d[i + 2] != 0x66) continue;
        d[i + 1] = (UCHAR)exponent;
        d[i + 3] = (UCHAR)unit;
        d[i + 4] = (UCHAR)(unit >> 8);
        chk(d[i + 10] == 0x27 && d[i + 21] == 0x09 && d[i + 22] == 0x56, "the clock's items are where they were");
        d[i + 11] = (UCHAR)max;
        d[i + 12] = (UCHAR)(max >> 8);
        d[i + 22] = (UCHAR)usage;
        found++;
        break;
    }
    chk(found == 1, "the test descriptor has one clock");
    chk(upad_open(&P, d, sizeof(d)) == 0 && P.Gestures, "the pad with this clock opens");
    memset(&H, 0, sizeof(H));
}

/* A resting touch of n fingers: k frames with these stamps, the last one with the fingers off; ms by the system's
   clock from the first to the last. What it clicked: 1 left, 2 right, 0 nothing. */
static int touch(int n, const unsigned *stamp, int k, ULONG ms)
{
    ULONG start = Now += 1000;
    int i, f, result;

    memset(&H, 0, sizeof(H));
    for (i = 0; i < k; i++) {
        UCHAR r[23];

        memset(r, 0, sizeof(r));
        r[0] = 1;
        for (f = 0; f < n; f++) {
            int x = 1500 + 800 * f;

            r[1 + 6 * f] = (UCHAR)(i < k - 1 ? 3 : 1);
            r[2 + 6 * f] = (UCHAR)(f + 1);
            r[3 + 6 * f] = (UCHAR)x;
            r[4 + 6 * f] = (UCHAR)(x >> 8);
            r[5 + 6 * f] = (UCHAR)900;
            r[6 + 6 * f] = (UCHAR)(900 >> 8);
        }
        r[19] = (UCHAR)stamp[i];
        r[20] = (UCHAR)(stamp[i] >> 8);
        r[21] = (UCHAR)n;
        Now = start + ms * i / (k - 1);
        upad_input(&P, r, sizeof(r));
    }
    drain(&P);
    settle(&P);
    result = H.presses[0] == 1 && !H.presses[1] ? 1 : H.presses[1] == 1 && !H.presses[0] ? 2 :
             H.presses[0] + H.presses[1] ? -1 : 0;
    chk(H.buttons == 0, "no button stays down after a touch");
    return result;
}

/* the same with k stamps, step counts apart */
static int even(int n, unsigned first, unsigned step, unsigned last, int k, ULONG ms)
{
    unsigned s[64];
    int i;

    for (i = 0; i < k; i++) {
        s[i] = first;
        first = first + step > last ? first + step - last - 1 : first + step;
    }
    return touch(n, s, k, ms);
}

#define SHORT_MS 60         /* a tap, and a touch that is none, by the system's clock */
#define LONG_MS 900

/* whether touches go by the system's clock whatever the stamps say */
static int by_system(void)
{
    return even(1, 1000, 400, 0xFFFF, 10, SHORT_MS) == 1 && even(1, 1000, 100, 0xFFFF, 10, LONG_MS) == 0;
}

/* Five fingers down and up in frames of two reports; the stamp is right in the first report only. */
static int five_touch(unsigned step, ULONG ms, int torn)
{
    ULONG start = Now += 1000;
    unsigned stamp = 5000;
    int i, k, part;

    memset(&H, 0, sizeof(H));
    for (i = 0; i < 10; i++, stamp += step) {
        for (part = 0; part < 2; part++) {
            UCHAR r[23];

            memset(r, 0, sizeof(r));
            r[0] = 1;
            for (k = 0; k < (part ? 2 : 3); k++) {
                int x = 900 + 400 * (3 * part + k);

                r[1 + 6 * k] = (UCHAR)(i < 9 ? 3 : 1);
                r[2 + 6 * k] = (UCHAR)(3 * part + k + 1);
                r[3 + 6 * k] = (UCHAR)x;
                r[4 + 6 * k] = (UCHAR)(x >> 8);
                r[5 + 6 * k] = (UCHAR)900;
                r[6 + 6 * k] = (UCHAR)(900 >> 8);
            }
            if (!part) {
                r[19] = (UCHAR)stamp;
                r[20] = (UCHAR)(stamp >> 8);
            }
            r[21] = (UCHAR)(part ? 0 : 5);
            Now = start + ms * i / 9;
            if (torn && i == 5 && !part) {
                /* the first report of a frame whose second one never comes: its stamp is none (1) or right (2) */
                if (torn == 1) r[19] = r[20] = 0xFF;
                upad_input(&P, r, sizeof(r));
                r[19] = (UCHAR)stamp;
                r[20] = (UCHAR)(stamp >> 8);
            }
            upad_input(&P, r, sizeof(r));
        }
    }
    drain(&P);
    settle(&P);
    return H.presses[2] == 1 && H.releases[2] == 1;
}

/* A tap whose lift comes late, then a finger that was off the pad for gap counts and moves: the buttons while it moves.
   between: frames without a finger in the gap. */
static int tap_then_move(unsigned gap, ULONG arrives, int between)
{
    static const unsigned tap[] = { 1000, 1200, 1600 };
    static const ULONG at[] = { 0, 20, 400 };
    ULONG start = Now += 1000;
    UCHAR r[23];
    int i, x, held;

    memset(&H, 0, sizeof(H));
    for (i = 0; i < 3 + between + 6; i++) {
        unsigned stamp = i < 3 ? tap[i] : i < 3 + between ? 1600 + gap * (i - 2) / (between + 1) :
                         1600 + gap + 100 * (i - 3 - between);

        memset(r, 0, sizeof(r));
        r[0] = 1;
        if (i < 2 || i >= 3 + between) {
            x = 1500 + (i > 3 + between ? 150 * (i - 3 - between) : 0);
            r[1] = 3; r[2] = 1;
            r[3] = (UCHAR)x; r[4] = (UCHAR)(x >> 8);
            r[5] = (UCHAR)900; r[6] = (UCHAR)(900 >> 8);
            r[21] = 1;
        }
        r[19] = (UCHAR)stamp;
        r[20] = (UCHAR)(stamp >> 8);
        Now = i < 3 ? start + at[i] : start + 400 + arrives + 2 * (i - 3);
        upad_input(&P, r, sizeof(r));
    }
    drain(&P);
    held = H.buttons;
    memset(r, 0, sizeof(r));
    r[0] = 1;
    Now += 10;
    upad_input(&P, r, sizeof(r));
    settle(&P);
    chk(H.buttons == 0 && H.presses[0] == 1 && H.releases[0] == 1 && H.x > 0, "one click or drag, and the pointer moved");
    return held;
}

/* A lost lift on a pad that stamps its frames: the tap after it is timed from its own start. A pad's clock may go
   on in step with its reports (an emulated one) or count the pause, which then wraps to any step. */
static void test_lost_lift_clock(void)
{
    static const unsigned gaps[] = { 100, 3000, 20000, 40000 };
    unsigned stamp, tap[8];
    int g, i, c[1][3];

    for (g = 0; g < 4; g++) {
        open_clock(0x56, 0x0C, 0x1001, 0xFFFF);
        for (i = 0, stamp = 1000; i <= 50; i++, stamp += 100) {
            UCHAR r[23];

            memset(r, 0, sizeof(r));
            r[0] = 1;
            r[1] = 3; r[2] = 5;
            c[0][1] = 1500; c[0][2] = 600 + 12 * i;
            r[3] = (UCHAR)c[0][1]; r[4] = (UCHAR)(c[0][1] >> 8);
            r[5] = (UCHAR)c[0][2]; r[6] = (UCHAR)(c[0][2] >> 8);
            r[19] = (UCHAR)stamp; r[20] = (UCHAR)(stamp >> 8);
            r[21] = 1;
            upad_input(&P, r, sizeof(r));
            Now += 10;
        }
        settle(&P);
        for (i = 0; i < 8; i++) tap[i] = (stamp + gaps[g] - 100 + 100 * i) & 0xFFFF;
        chk(touch(1, tap, 8, SHORT_MS) == 1, "the first tap after a lost lift clicks on a pad with a clock");
    }
}

/* one report with one contact and its stamp */
static void stamped(int id, int tip, int x, unsigned stamp)
{
    UCHAR r[23];

    memset(r, 0, sizeof(r));
    r[0] = 1;
    r[1] = (UCHAR)(tip ? 3 : 1); r[2] = (UCHAR)id;
    r[3] = (UCHAR)x; r[4] = (UCHAR)(x >> 8);
    r[5] = (UCHAR)900; r[6] = (UCHAR)(900 >> 8);
    r[19] = (UCHAR)stamp; r[20] = (UCHAR)(stamp >> 8);
    r[21] = 1;
    upad_input(&P, r, sizeof(r));
}

/* taps of 8 reports, 80 ms apart, on a pad with a clock */
static void stamped_taps(int n, unsigned stamp)
{
    int t, i;

    memset(&H, 0, sizeof(H));
    for (t = 0; t < n; t++, stamp += 800) {
        for (i = 0; i < 8; i++, stamp += 100, Now += 10) stamped(1 + t, i < 7, 1500, stamp);
        for (i = 0; i < 8; i++) { Now += 10; upad_tick(&P); }
    }
    settle(&P);
}

static void test_taps_with_clock(void)
{
    unsigned stamp;
    int i, lost;

    for (lost = 0; lost < 2; lost++) {
        open_clock(0x56, 0x0C, 0x1001, 0xFFFF);
        stamp = 1000;
        if (lost) {
            for (i = 0; i <= 50; i++, stamp += 100, Now += 10) stamped(5, 1, 1500 + 10 * i, stamp);
            settle(&P);
            Now += 1000;
        }
        stamped_taps(1, stamp);
        chk(H.presses[0] == 1 && H.releases[0] == 1 && !H.presses[1],
            "a tap on a pad with a clock counts once, also right after a lost lift");
        stamped_taps(2, stamp + 20000);
        chk(H.presses[0] == 2 && H.releases[0] == 2 && !H.presses[1], "two quick taps on a pad with a clock count two");
        open_clock(0x56, 0x0C, 0x1001, 0xFFFF);
        stamp = 1000;
        if (lost) {
            for (i = 0; i <= 50; i++, stamp += 100, Now += 10) stamped(5, 1, 1500 + 10 * i, stamp);
            settle(&P);
            Now += 1000;
        }
        stamped_taps(2, stamp);
        chk(H.presses[0] == 2 && H.releases[0] == 2 && !H.presses[1],
            "two quick taps count two when they come first, also right after a lost lift");
    }

    /* a finger held 350 ms after a lost lift, its reports read in one burst: the pad's clock says it is no tap */
    open_clock(0x56, 0x0C, 0x1001, 0xFFFF);
    for (i = 0, stamp = 1000; i <= 50; i++, stamp += 100, Now += 10) stamped(5, 1, 1500 + 10 * i, stamp);
    settle(&P);
    Now += 1000;
    memset(&H, 0, sizeof(H));
    for (i = 0; i <= 35; i++, stamp += 100, Now += 1) stamped(1, i < 35, 1500, stamp);
    settle(&P);
    chk(H.presses[0] + H.presses[1] == 0, "a long hold after a lost lift is no tap by the pad's clock");
}

/* A lost lift in a locked drag, the finger held for as long as the tap time: the old touch is timed with the frame
   that shows the loss, so it is no tap and the lock stays. */
static void test_lost_lift_drag_lock(void)
{
    unsigned stamp = 1000;
    int i;

    open_clock(0x56, 0x0C, 0x1001, 0xFFFF);
    P.Ptp.DragLock = 1;
    chk(P.Ptp.TapMs == 250, "the times of this test are for a tap time of 250 ms");
    for (i = 0; i < 8; i++, stamp += 100, Now += 10) stamped(1, i < 7, 1500, stamp);
    for (i = 0; i <= 20; i++, stamp += 100, Now += 10) stamped(2, i < 20, 1500 + 30 * i, stamp);
    for (i = 0; i <= 25; i++, stamp += 100, Now += 10) stamped(3, 1, 1800, stamp);
    stamp += 100;
    Now += 10;                                      /* the lift that is lost */
    for (i = 0; i < 10; i++, stamp += 100, Now += 10) stamped(4, 1, 1800 + 30 * i, stamp);
    drain(&P);
    chk(H.presses[0] == 1 && H.releases[0] == 0 && H.buttons == 1, "a lost lift keeps a locked drag");
    stamped(4, 0, 2070, stamp);
    settle(&P);
    chk(H.presses[0] == 1 && H.releases[0] == 1 && H.buttons == 0, "and the drag ends after it");
}

static void test_clock(void)
{
    static const unsigned back[] = { 20000, 20200, 20100, 20300, 20500 };
    static const unsigned stands[] = { 100, 600, 600, 600, 600, 600 };
    static const unsigned same[] = { 700, 700 };
    static const unsigned late[] = { 100, 500, 900 };
    static const unsigned toolong[] = { 1000, 2500, 4000, 3900, 4000 };
    static const unsigned crawl[] = { 100, 101 };
    static const unsigned beyond[] = { 100, 65500, 1100, 1200 };
    static const unsigned near[] = { 64800, 65100, 200, 300 };
    static const unsigned begins[] = { 65500, 100, 200, 300 };
    int k, torn;

    open_clock(0x56, 0x0C, 0x1001, 0xFFFF);
    chk(P.Ptp.TapMs > SHORT_MS && P.Ptp.TapMs > 120 && P.Ptp.TapMs < 400, "the times of this test fit the tap time");
    /* 100 us: ten frames of 10 ms are 90 ms */
    chk(even(1, 1000, 100, 0xFFFF, 10, LONG_MS) == 1, "a tap whose reports come late is a tap");
    chk(even(2, 1000, 100, 0xFFFF, 10, LONG_MS) == 2, "so is one with two fingers");
    chk(even(1, 1000, 500, 0xFFFF, 10, SHORT_MS) == 0, "a long touch whose reports come in a bunch is none");
    chk(even(1, 1000, 100, 0xFFFF, 10, SHORT_MS) == 1 && even(1, 1000, 1000, 0xFFFF, 10, LONG_MS) == 0,
        "where both clocks agree nothing changes");
    /* the stamps begin again at 0 within the touch */
    chk(even(1, 65100, 100, 0xFFFF, 10, LONG_MS) == 1, "a tap over the clock's end");
    chk(even(1, 65100, 500, 0xFFFF, 10, SHORT_MS) == 0, "a long touch over the clock's end");
    /* each touch is timed for itself */
    for (k = 0; k < 4; k++)
        chk(even(1, 1000 + 5000 * k, 130, 0xFFFF, 10, LONG_MS) == 1, "one tap after another");

    /* tap and drag: how long the finger was off the pad goes by the same clock */
    chk(tap_then_move(1000, 10, 0) == 1 && tap_then_move(1000, 10, 2) == 1, "a finger soon after a late tap drags");
    chk(tap_then_move(3500, 10, 0) == 0 && tap_then_move(3500, 10, 2) == 0, "one that comes later moves the pointer");
    chk(tap_then_move(1000, 300, 0) == 0, "and so does one whose own reports are late");
    /* a right click is no drag: the next finger does not cut it short */
    {
        static const unsigned stamp[] = { 1000, 1200, 1600, 5100 };
        UCHAR r[23], q[UPAD_REPORT_MAX];
        ULONG start = Now += 1000;

        for (k = 0; k < 4; k++) {
            memset(r, 0, sizeof(r));
            r[0] = 1;
            if (k != 2) {
                r[1] = 3; r[2] = 1; r[3] = 0xDC; r[4] = 0x05; r[5] = 0x84; r[6] = 0x03;
                if (k < 2) { r[7] = 3; r[8] = 2; r[9] = 0xFC; r[10] = 0x08; r[11] = 0x84; r[12] = 0x03; }
                r[21] = (UCHAR)(k < 2 ? 2 : 1);
            }
            r[19] = (UCHAR)stamp[k];
            r[20] = (UCHAR)(stamp[k] >> 8);
            Now = start + (k < 2 ? 20 * k : 398 + 2 * (k - 2));
            upad_input(&P, r, sizeof(r));
        }
        q[1] = 0;
        while (upad_take(&P, q, sizeof(q))) ;
        chk(q[1] == 2, "a right click keeps its length under the next finger");
        memset(r, 0, sizeof(r));
        r[0] = 1;
        Now += 50;
        upad_input(&P, r, sizeof(r));
        settle(&P);
    }

    chk(five_touch(100, LONG_MS, 0) && !five_touch(500, SHORT_MS, 0), "a frame of two reports has the first one's stamp");

    /* stamps that cannot be right: the system's clock */
    chk(touch(1, back, 5, SHORT_MS) == 1 && touch(1, back, 5, LONG_MS) == 0, "stamps that go back");
    chk(even(1, 1000, 100, 0xFFFF, 10, LONG_MS) == 1, "and the next touch has the pad's clock again");
    chk(touch(1, stands, 6, LONG_MS) == 0 && touch(1, stands, 6, SHORT_MS) == 1, "stamps that stand");
    chk(touch(1, same, 2, LONG_MS) == 0 && touch(1, same, 2, SHORT_MS) == 1, "one stamp for a whole touch");
    chk(touch(1, late, 3, 3000) == 0, "a touch that is long beyond doubt");
    chk(touch(1, toolong, 5, SHORT_MS) == 0, "a touch that was too long once is no tap when its clock is given up");
    chk(touch(1, crawl, 2, LONG_MS) == 0 && touch(1, crawl, 2, SHORT_MS) == 1, "two frames with hardly a step");
    chk(even(1, 1000, 10, 0xFFFF, 40, LONG_MS) == 0, "a pad that counts slower than it says");

    /* other units: 100 us and no unit are used, nothing else */
    open_clock(0x56, 0, 0, 0xFFFF);
    chk(even(1, 1000, 100, 0xFFFF, 10, LONG_MS) == 1 && even(1, 1000, 500, 0xFFFF, 10, SHORT_MS) == 0,
        "no unit is 100 us");
    open_clock(0x56, 0x0D, 0x1001, 0xFFFF);
    chk(by_system(), "milliseconds are not used");
    open_clock(0x56, 0x0C, 0x0011, 0xFFFF);
    chk(by_system(), "a unit that is no time is not used");
    open_clock(0x56, 0x0C, 0x1001, 999);
    chk(even(1, 0, 450, 999, 10, SHORT_MS) == 1, "a clock that begins again too soon is not used");
    open_clock(0x57, 0x0C, 0x1001, 0xFFFF);
    chk(by_system(), "a pad without a clock");
    /* a second Scan Time, or one named by a range of usages: not known to be the one with this unit */
    {
        UCHAR d[sizeof(PadDesc) + 2];
        ULONG i;

        memcpy(d, PadDesc, sizeof(PadDesc));
        for (i = 0; i + 1 < sizeof(PadDesc) && !(d[i] == 0x09 && d[i + 1] == 0x55); i++) ;
        d[i + 1] = 0x56;
        chk(upad_open(&P, d, sizeof(PadDesc)) == 0 && P.Gestures, "a pad with a second clock opens");
        chk(by_system(), "and neither clock is used");
        for (i = 0; i + 1 < sizeof(PadDesc) && !(PadDesc[i] == 0x09 && PadDesc[i + 1] == 0x56); i++) ;
        memcpy(d, PadDesc, i);
        d[i] = 0x19; d[i + 1] = 0x56; d[i + 2] = 0x29; d[i + 3] = 0x56;
        memcpy(d + i + 4, PadDesc + i + 2, sizeof(PadDesc) - i - 2);
        chk(upad_open(&P, d, sizeof(d)) == 0 && P.Gestures, "a pad whose clock is a range of usages opens");
        chk(by_system(), "and that clock is not used");
        memcpy(d, PadDesc, i);
        d[i] = 0x09; d[i + 1] = 0x56; d[i + 2] = 0x09; d[i + 3] = 0x56;
        memcpy(d + i + 4, PadDesc + i + 2, sizeof(PadDesc) - i - 2);
        chk(upad_open(&P, d, sizeof(d)) == 0 && P.Gestures && by_system(), "a clock named twice in one item is not used");
    }

    /* a stamp above the clock's largest value is none */
    open_clock(0x56, 0x0C, 0x1001, 65000);
    chk(touch(1, beyond, 4, LONG_MS) == 0 && touch(1, beyond, 4, SHORT_MS) == 1,
        "a touch with one is timed by the system");
    chk(touch(1, near, 4, LONG_MS) == 0 && touch(1, near, 4, SHORT_MS) == 1, "also when it is near the others");
    chk(touch(1, begins, 4, LONG_MS) == 0 && touch(1, begins, 4, SHORT_MS) == 1,
        "so is a touch that begins with one");
    {
        UCHAR r[23];

        /* the same with no finger down before it: the touch after it is not concerned */
        memset(r, 0, sizeof(r));
        r[0] = 1;
        r[19] = r[20] = 0xFF;
        r[21] = 5;
        Now += 1000;
        upad_input(&P, r, sizeof(r));
        chk(even(1, 1000, 100, 65000, 10, LONG_MS) == 1, "a torn frame before a touch does not spoil its tap");
        /* with a finger that stays from it, whatever its stamp: no tap by the pad's clock comes of it */
        for (torn = 0; torn < 2; torn++) {
            r[1] = 3; r[2] = 2;
            r[3] = 0xD0; r[4] = 0x07; r[5] = 0x84; r[6] = 0x03;
            r[19] = (UCHAR)(torn ? 900 & 0xFF : 0xFF);
            r[20] = (UCHAR)(torn ? 900 >> 8 : 0xFF);
            r[21] = 5;
            memset(&H, 0, sizeof(H));
            Now += 1000;
            upad_input(&P, r, sizeof(r));
            for (k = 0; k < 11; k++) {
                r[2] = 1;
                r[3] = 0xDC; r[4] = 0x05;
                r[19] = (UCHAR)(1000 + 100 * k);
                r[20] = (UCHAR)((1000 + 100 * k) >> 8);
                r[21] = (UCHAR)(k < 10);
                Now += 90;
                upad_input(&P, r, sizeof(r));
            }
            drain(&P);
            settle(&P);
            chk(H.presses[0] + H.presses[1] == 0, "a finger left by a torn frame makes no tap by the pad's clock");
        }
    }
    chk(five_touch(100, LONG_MS, 0) && !five_touch(100, LONG_MS, 1) && five_touch(100, SHORT_MS, 1) &&
        !five_touch(100, LONG_MS, 2) && five_touch(100, SHORT_MS, 2), "a touch with a torn frame is timed by the system");
    chk(even(1, 64900, 100, 65000, 10, LONG_MS) == 1, "the clock's end below the field's");
    /* a tap that ends with a bad stamp, by the system's clock in time, and a finger 30 ms after it: a drag */
    {
        static const unsigned stamp[] = { 10000, 10200, 65535, 10700, 10800, 10900 };
        static const ULONG at[] = { 0, 20, 40, 70, 80, 90 };
        ULONG start = Now += 1000;
        UCHAR r[23];

        memset(&H, 0, sizeof(H));
        for (k = 0; k < 7; k++) {
            int x = 1500 + (k > 3 ? 200 * (k - 3) : 0);

            memset(r, 0, sizeof(r));
            r[0] = 1;
            if (k != 2 && k != 6) {
                r[1] = 3; r[2] = 1; r[3] = (UCHAR)x; r[4] = (UCHAR)(x >> 8); r[5] = 0x84; r[6] = 0x03;
                r[21] = 1;
            }
            r[19] = (UCHAR)stamp[k < 6 ? k : 5];
            r[20] = (UCHAR)(stamp[k < 6 ? k : 5] >> 8);
            Now = start + (k < 6 ? at[k] : 100);
            if (k == 6) {
                drain(&P);
                chk(H.buttons == 1 && H.x > 0 && H.presses[0] == 1, "a drag after a tap with a bad stamp at its end");
            }
            upad_input(&P, r, sizeof(r));
        }
        settle(&P);
        chk(H.buttons == 0, "and it ends");
    }
}

int main(void)
{
    test_recognise();
    test_gestures();
    test_many_contacts();
    test_mouse_mode();
    test_release_order();
    test_queue_and_release();
    test_pinch();
    test_descriptor();
    test_zoom_host();
    test_other_input();
    test_type_again();
    test_gap();
    test_clock();
    test_lost_lift();
    test_lost_lift_clock();
    test_taps_with_clock();
    test_lost_lift_drag_lock();
    printf("tupad: %d checks, %d failed\n", Checks, Fails);
    return Fails != 0;
}
