/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tuapple.c - host test of the Apple family (uapple.c) over the whole path: the family table,
 * the mode requests as the driver runs them (ufam.h), packets through the decoders, the
 * contacts through upad.c and the gesture engine, and the reports the host reads. The
 * packets are built from the formats of record 0032, section 7. Built by apple.sh. The
 * driver that runs the requests is tested with its own host test.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ufam.h"
#include "rdchset.h"

static ULONG Now = 1000;
static ULONG CfgGestures = 1;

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
ULONG RdcGetConfig(const char *n, ULONG d) { (void)n; return d; }

static int Fails, Checks;
static void chk(int c, const char *what)
{
    Checks++;
    if (!c) {
        Fails++;
        printf("FAIL %s\n", what);
    }
}

/* ---- the driver's side of ufam.h ---- */

static const struct ufam *Fam;
static void *State;
static UPAD P;

#define IFACE 1             /* the bound interface */

static struct {
    struct ufam_setup s[8];
    UCHAR data[8][UFAM_DATA_MAX];
    int n;
    UCHAR feature[8];       /* what a GET returns */
    int get_fails, set_fails, set_stalls, get_short;
} Dev;

static int run(int op)
{
    struct ufam_setup s;
    UCHAR data[UFAM_DATA_MAX];
    ULONG reply_len = 0;
    int step, r, ok;

    Dev.n = 0;
    for (step = 0; step < 16; step++) {
        memset(&s, 0, sizeof(s));
        /* as the driver: one buffer, which holds the reply of the step before */
        r = Fam->ctl(State, op, step, reply_len ? data : NULL, reply_len, &s, data);
        if (r <= 0) return r;
        reply_len = 0;
        if (s.flags & UFAM_SF_OWN_IFACE) s.wIndex = IFACE;
        if (Dev.n < 8) {
            Dev.s[Dev.n] = s;
            memcpy(Dev.data[Dev.n], data, sizeof(data));
            Dev.n++;
        }
        if (s.bmRequestType & 0x80) {
            ok = !Dev.get_fails && !Dev.get_short;
            if (ok) {
                memcpy(data, Dev.feature, s.wLength);
                reply_len = s.wLength;
            }
        } else {
            ok = !Dev.set_fails && !(Dev.set_stalls && !(s.flags & UFAM_SF_STALL_OK));
        }
        if (!ok && !(s.flags & UFAM_SF_OPTIONAL)) return -1;
    }
    return -1;
}

static int Switched;        /* what the START of the last start() said */

/* match, open, and the START of a device; 0 when the driver would serve it */
static int start(USHORT pid)
{
    ULONG i;

    Fam = NULL;
    for (i = 0; UpadFamilies[i] != NULL; i++) {
        if (UpadFamilies[i]->match(0x05ac, pid, 3, 1, 2)) Fam = UpadFamilies[i];
    }
    if (Fam == NULL) return -1;
    free(State);
    State = calloc(1, Fam->state_size);
    if (Fam->open(&P, State, 0x05ac, pid) != 0) return -1;
    Switched = run(UFAM_START);
    return 0;
}

/* ---- what the host has read ---- */

static struct {
    long x, y, wheel, pan, presses[5], releases[5];
    UCHAR buttons;
} H;

static void drain(void)
{
    UCHAR r[UPAD_REPORT_MAX];
    ULONG n;
    int i;

    while ((n = upad_take(&P, r, sizeof(r))) != 0) {
        if (r[0] != UPAD_ID_MOUSE) continue;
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
    }
}

static void input(const UCHAR *rep, ULONG len)
{
    Fam->input(&P, State, rep, len);
    Now += 10;
    drain();
}

static void settle(void)
{
    int i;

    for (i = 0; i < 100; i++) {
        Now += 20;
        upad_tick(&P);
    }
    drain();
}

static void put16(UCHAR *p, int v)
{
    p[0] = (UCHAR)v;
    p[1] = (UCHAR)((unsigned)v >> 8);
}

typedef void SEND(int n, int (*f)[2], int button);

/* A bcm5974 packet of TYPE2 (wellspring3): header 30 bytes, button at 15, fingers of 28
   bytes. x, y as the device sends them (y grows away from the user). */
static void bcm2(int n, int (*f)[2], int button)
{
    UCHAR r[30 + 5 * 28];
    int k;

    memset(r, 0, sizeof(r));
    r[15] = (UCHAR)button;
    for (k = 0; k < n; k++) {
        UCHAR *t = r + 30 + 28 * k;
        put16(t, 1);
        put16(t + 2, f[k][0]);
        put16(t + 4, f[k][1]);
        put16(t + 10, 800);
        put16(t + 16, 300);
    }
    input(r, 30 + 28 * n);
}

/* A Magic Trackpad 2 report; x, y in the decoder's units, y grows towards the user */
static void mt2(int n, int (*f)[2], int button)
{
    UCHAR r[12 + 5 * 9];
    int k;

    memset(r, 0, sizeof(r));
    r[0] = 0x02;
    r[1] = (UCHAR)button;
    for (k = 0; k < n; k++) {
        UCHAR *t = r + 12 + 9 * k;
        unsigned x = (unsigned)f[k][0] & 0x1fff, y = (unsigned)-f[k][1] & 0x1fff;
        t[0] = (UCHAR)x;
        t[1] = (UCHAR)((x >> 8) | (y & 7) << 5);
        t[2] = (UCHAR)(y >> 3);
        t[3] = (UCHAR)(0x80 | (y >> 11 & 3));
        t[4] = 40;
        t[5] = 30;
        t[8] = (UCHAR)k;
    }
    input(r, 12 + 9 * n);
}

static void move(SEND *send, int fingers, int x0, int y0, int dx, int dy, int steps)
{
    int f[2][2], i, k;

    for (i = 0; i <= steps; i++) {
        for (k = 0; k < fingers; k++) {
            f[k][0] = x0 + 900 * k + dx * i / steps;
            f[k][1] = y0 + dy * i / steps;
        }
        send(fingers, f, 0);
    }
}

/* ---- tests ---- */

static void test_match(void)
{
    static const USHORT ids[] = {
        0x223, 0x224, 0x225, 0x230, 0x231, 0x232, 0x236, 0x237, 0x238, 0x23f, 0x240, 0x241,
        0x242, 0x243, 0x244, 0x245, 0x246, 0x247, 0x249, 0x24a, 0x24b, 0x24c, 0x24d, 0x24e,
        0x252, 0x253, 0x254, 0x259, 0x25a, 0x25b, 0x262, 0x263, 0x264, 0x272, 0x273, 0x274,
        0x290, 0x291, 0x292, 0x265 };
    const struct ufam *f = UpadFamilies[0];
    int i, all = 1;
    ULONG len;

    chk(f != NULL && UpadFamilies[1] == NULL, "one family");
    for (i = 0; i < (int)(sizeof(ids) / sizeof(ids[0])); i++) {
        all &= f->match(0x05ac, ids[i], 3, 1, 2) && start(ids[i]) == 0;
    }
    chk(all && i == 40, "the 40 ids are matched and start");
    chk(!f->match(0x05ac, 0x236, 3, 1, 1), "the keyboard interface is not taken");
    chk(!f->match(0x05ac, 0x236, 3, 0, 0), "a HID interface without the mouse protocol is not taken");
    chk(!f->match(0x05ac, 0x236, 0xff, 0, 2), "a vendor interface is not taken");
    chk(!f->match(0x05ad, 0x236, 3, 1, 2), "another vendor is not taken");
    chk(!f->match(0x05ac, 0x27a, 3, 1, 2), "a T2 id is not taken");
    chk(start(0x290) == 0 && Fam->read_len_of(State) == 486, "wellspring8 reads 486 bytes");
    len = f->read_len;
    chk(start(0x272) == 0 && Fam->read_len_of(State) == 526 && len >= 526,
        "wellspring9 reads 526 bytes, within the family's largest");
    chk(start(0x265) == 0 && Fam->read_len_of(State) == 296, "the Magic Trackpad 2 reads 296 bytes");
}

static void test_switch(void)
{
    static const UCHAR cfg[8] = { 0x08, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77 };

    memset(&Dev, 0, sizeof(Dev));
    memcpy(Dev.feature, cfg, 8);
    CfgGestures = 1;
    chk(start(0x236) == 0 && Dev.n == 2 && Dev.s[0].bmRequestType == 0xA1 && Dev.s[0].bRequest == 1 &&
        Dev.s[0].wValue == 0x300 && Dev.s[0].wIndex == 0 && Dev.s[0].wLength == 8 &&
        Dev.s[1].bmRequestType == 0x21 && Dev.s[1].bRequest == 9 && Dev.s[1].wIndex == 0 &&
        Dev.data[1][0] == 0x01 && !memcmp(Dev.data[1] + 1, cfg + 1, 7),
        "wellspring3 start reads the mode and writes it on");
    Dev.feature[0] = 1;
    chk(run(UFAM_STOP) == 0 && Dev.n == 2 && Dev.data[1][0] == 0x08 &&
        !memcmp(Dev.data[1] + 1, cfg + 1, 7), "wellspring3 stop writes it off");
    chk(run(UFAM_START) == 0 && Dev.n == 2 && Dev.data[1][0] == 0x01, "a second start switches again");
    chk(start(0x272) == 0 && Dev.n == 2 && Dev.s[0].wValue == 0x302 && Dev.s[0].wIndex == 2 &&
        Dev.s[1].wIndex == 2 && Dev.s[1].wLength == 2, "wellspring9 switches on interface 2");
    chk(start(0x290) == 0 && Dev.n == 0 && run(UFAM_STOP) == 0 && Dev.n == 0,
        "wellspring8 needs no request");
    Dev.get_fails = 1;
    chk(start(0x236) == 0 && Switched == -1 && Dev.n == 1, "a failed mode read is told and writes nothing");
    Dev.get_fails = 0;
    Dev.get_short = 1;
    chk(start(0x236) == 0 && Switched == -1 && Dev.n == 1, "a short mode read is told and writes nothing");
    Dev.get_short = 0;
    Dev.set_fails = 1;
    chk(start(0x236) == 0 && Switched == -1 && Dev.n == 2, "a failed mode write is told");
    Dev.set_fails = 0;

    chk(start(0x236) == 0, "starts");
    Dev.get_fails = 1;
    chk(run(UFAM_STOP) == 0 && Dev.n == 2 && Dev.data[1][0] == 0x08 &&
        !memcmp(Dev.data[1] + 1, cfg + 1, 7), "a stop whose read fails writes off from the start's read");
    Dev.get_fails = 0;
    Dev.set_fails = 1;
    chk(run(UFAM_STOP) == -1, "a stop whose write fails is reported");
    Dev.set_fails = 0;
    Dev.get_fails = 1;
    chk(start(0x236) == 0 && run(UFAM_STOP) == -1, "a stop with nothing ever read is reported");
    Dev.get_fails = 0;

    chk(start(0x265) == 0 && Dev.n == 1 && Dev.s[0].bmRequestType == 0x21 && Dev.s[0].bRequest == 9 &&
        Dev.s[0].wValue == 0x302 && Dev.s[0].wIndex == IFACE && Dev.s[0].wLength == 2 &&
        Dev.data[0][0] == 2 && Dev.data[0][1] == 1, "the Magic Trackpad 2 switch goes to its interface");
    chk((Dev.s[0].flags & UFAM_SF_STALL_OK) != 0, "a stall of that switch is accepted");
    Dev.set_stalls = 1;
    chk(start(0x265) == 0 && Switched == 0, "a stalled Magic Trackpad 2 switch counts as done");
    Dev.set_fails = 1;
    Dev.set_stalls = 0;
    chk(start(0x265) == 0 && Switched == -1, "a failed Magic Trackpad 2 switch is told");
    Dev.set_fails = 0;
    Dev.set_stalls = 1;
    Dev.set_stalls = 0;
    chk(run(UFAM_STOP) == 0 && Dev.n == 0, "nothing is sent to it at stop");

    CfgGestures = 0;
    Dev.feature[0] = 1;
    chk(start(0x236) == 0 && Dev.n == 2 && Dev.data[1][0] == 0x08,
        "gestures off switches a bcm5974 pad back to mouse mode");
    chk(start(0x265) == 0 && Dev.n == 0, "gestures off leaves the Magic Trackpad 2 alone");
    CfgGestures = 1;
}

static void test_gestures(SEND *send, USHORT pid, int sign, int x0, int y0, const char *name)
{
    int f[1][2];
    char what[96];

    memset(&Dev, 0, sizeof(Dev));
    chk(start(pid) == 0, "starts");
    memset(&H, 0, sizeof(H));
    move(send, 1, x0, y0, 1500, 0, 20);
    send(0, NULL, 0);
    settle();
    sprintf(what, "%s: a finger moving right moves the pointer right only", name);
    chk(H.x > 0 && labs(H.y) <= H.x / 10 && H.presses[0] == 0, what);

    memset(&H, 0, sizeof(H));
    move(send, 1, x0, y0, 0, sign * 1500, 20);
    send(0, NULL, 0);
    settle();
    sprintf(what, "%s: a finger moving towards the user moves the pointer down", name);
    chk(H.y > 0, what);

    memset(&H, 0, sizeof(H));
    move(send, 2, x0, y0, 0, sign * 1800, 25);
    send(0, NULL, 0);
    settle();
    sprintf(what, "%s: two fingers scroll", name);
    chk(H.wheel != 0 && H.x == 0 && H.y == 0, what);

    memset(&H, 0, sizeof(H));
    f[0][0] = x0;
    f[0][1] = y0;
    send(1, f, 0);
    send(1, f, 1);
    send(1, f, 1);
    send(1, f, 0);
    send(0, NULL, 0);
    settle();
    sprintf(what, "%s: the button presses and releases once", name);
    chk(H.presses[0] == 1 && H.releases[0] == 1 && H.buttons == 0, what);

    memset(&H, 0, sizeof(H));
    send(1, f, 1);
    upad_release(&P);
    drain();
    sprintf(what, "%s: release lets the held button go", name);
    chk(H.releases[0] == 1 && H.buttons == 0, what);
}

/* a pad that stayed in mouse mode still moves the pointer */
static void test_mouse_mode(void)
{
    static const UCHAR boot[3] = { 0x01, 5, 0xfb };
    static const UCHAR boot0[3] = { 0x00, 0, 0 };
    static const UCHAR with_id[4] = { 0x02, 0x02, 7, 3 };
    static const UCHAR response[2] = { 1, 5 };
    static const UCHAR right4[4] = { 0x02, 0x00, 0x05, 0x00 };
    static const UCHAR with_id5[5] = { 0x02, 0x01, 1, 1, 0 };

    chk(start(0x236) == 0, "starts");
    memset(&H, 0, sizeof(H));
    input(response, 2);
    chk(H.x == 0 && H.presses[0] == 0, "the 2-byte control response is ignored");
    input(boot, 3);
    chk(H.x == 5 && H.y == -5 && H.buttons == 1, "a boot mouse report moves and presses");
    input(boot0, 3);
    chk(H.buttons == 0 && H.releases[0] == 1, "and releases");
    memset(&H, 0, sizeof(H));
    input(right4, 4);
    chk(H.buttons == 2 && H.x == 0 && H.y == 5, "a four-byte boot report with the right button");
    input(boot0, 3);
    memset(&H, 0, sizeof(H));
    input(with_id5, 5);
    chk(H.buttons == 1 && H.x == 1 && H.y == 1, "a five-byte bcm5974 report with its ID");
    chk(start(0x265) == 0, "starts");
    memset(&H, 0, sizeof(H));
    input(with_id, 4);
    chk(H.x == 7 && H.y == 3 && H.buttons == 2, "a Magic Trackpad 2 mouse report with its ID");
}

/* with gestures off a pad that sends contacts all the same still has a pointer */
static void test_gestures_off(void)
{
    CfgGestures = 0;
    chk(start(0x265) == 0, "starts");
    memset(&H, 0, sizeof(H));
    move(mt2, 1, -1000, 0, 1500, 0, 20);
    mt2(0, NULL, 0);
    settle();
    chk(H.x > 0, "contacts move the pointer with gestures off");
    CfgGestures = 1;
}

/* with the report descriptor read, its mouse report alone is one */
static void test_descriptor(void)
{
    /* a mouse of eight bytes behind report ID 2: buttons, X, Y, five bytes of nothing */
    static const UCHAR desc[] = {
        0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
        0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02,
        0x75, 0x05, 0x95, 0x01, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81,
        0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0x75, 0x08, 0x95, 0x04, 0x81, 0x01,
        0xC0, 0xC0 };
    static const UCHAR cut[4] = { 0x02, 0x01, 0x05, 0x00 };
    static const UCHAR whole[8] = { 0x02, 0x01, 0x05, 0x02 };
    static const UCHAR up[8] = { 0x02 };
    static const UCHAR other[8] = { 0x01, 0x01, 0x05, 0x05 };
    int f[1][2] = { { -1000, 0 } };

    chk(start(0x265) == 0, "starts");
    upad_family_mouse(&P, desc, sizeof(desc));
    chk(P.MouseLen == 8, "the descriptor names an eight-byte mouse report");
    memset(&H, 0, sizeof(H));
    input(cut, 4);
    input(other, 8);
    chk(H.x == 0 && H.buttons == 0, "another length or ID is no mouse report");
    input(whole, 8);
    chk(H.x == 5 && H.y == 2 && H.buttons == 1, "the mouse report moves and presses");
    mt2(1, f, 0);
    chk(H.buttons == 0, "contacts let a button of the mouse mode go");
    input(whole, 8);
    input(up, 8);
    chk(H.buttons == 0, "and the mouse report releases by itself");
    /* a descriptor that was read and names no mouse: nothing is guessed */
    chk(start(0x236) == 0, "starts");
    upad_family_mouse(&P, desc, 2);
    memset(&H, 0, sizeof(H));
    input(cut, 3);
    input(whole, 8);
    chk(P.MouseLen == UPAD_NO_MOUSE && H.x == 0 && H.buttons == 0, "without a mouse in it no report is one");
}

/* short reads that are no mouse report move nothing */
static void test_short(void)
{
    static const UCHAR cut_double[5] = { 0xf7, 0x20, 0x02, 0x01, 0x05 };
    UCHAR r[8];
    ULONG n;

    chk(start(0x265) == 0, "starts");
    memset(&H, 0, sizeof(H));
    input(cut_double, 5);
    {
        static const UCHAR cut_touch[3] = { 0x02, 0x00, 0x00 };
        static const UCHAR boot[3] = { 0x01, 0x05, 0x05 };
        input(cut_touch, 3);
        input(boot, 3);
    }
    memset(r, 0x7f, sizeof(r));
    for (n = 0; n <= 8; n++) input(r, n);
    r[0] = 1;
    for (n = 5; n <= 8; n++) input(r, n);
    chk(H.x == 0 && H.y == 0 && H.buttons == 0, "a cut-off report is not read as a mouse report");
    chk(start(0x236) == 0, "starts");
    memset(&H, 0, sizeof(H));
    memset(r, 0x7f, sizeof(r));
    for (n = 0; n <= 8; n++) input(r, n);
    r[0] = 0xf7;
    input(r, 3);
    r[0] = 1;
    for (n = 5; n <= 8; n++) input(r, n);
    chk(H.x == 0 && H.y == 0 && H.buttons == 0, "a button byte past the third button is no mouse report");
}

static void test_bad(void)
{
    UCHAR junk[600];
    ULONG n;

    memset(junk, 0xff, sizeof(junk));
    chk(start(0x236) == 0, "starts");
    memset(&H, 0, sizeof(H));
    for (n = 9; n <= sizeof(junk); n++) input(junk, n);
    memset(junk, 0, sizeof(junk));
    for (n = 9; n <= sizeof(junk); n++) input(junk, n);
    chk(start(0x265) == 0, "starts");
    for (n = 9; n <= sizeof(junk); n++) input(junk, n);
    junk[0] = 0xf7;
    for (n = 0; n <= 255; n++) {
        junk[1] = (UCHAR)n;
        input(junk, 40);
    }
    upad_release(&P);
    drain();
    chk(H.buttons == 0, "malformed reads leave no button down");
}

int main(void)
{
    test_match();
    test_switch();
    test_gestures(bcm2, 0x236, -1, -1000, 3000, "wellspring3");
    test_gestures(mt2, 0x265, 1, -1000, 0, "Magic Trackpad 2");
    test_mouse_mode();
    test_gestures_off();
    test_short();
    test_descriptor();
    test_bad();
    free(State);
    printf("%s %d checks, %d failed\n", Fails ? "FAIL" : "PASS", Checks, Fails);
    return Fails ? 1 : 0;
}
