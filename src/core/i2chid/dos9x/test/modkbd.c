/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Host test of HID_I2C_MODULE_KBD: a keyboard taken by a DOS module only where its host
 * wants it, set up again in place when it stops answering or after a resume, and let go
 * without a word when the firmware types it after all. The bus, the device and the host
 * are askfirst.c's. Built and run by modkbd.sh.
 */
#define main askfirst_main
#include "askfirst.c"
#undef main
#undef CHECK
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

static int wanted, lights;
static u32 delay_ms = 500, rate_cps = 30;
static char typed[512];
static int longest;                     /* the longest poll, in ms */
static u32 in_polls;                    /* time spent in them, in us */
static int start_how;                   /* dev.how of the next start */
static int refuse, let_go_at, admitted; /* key groups refused; the one at which the host lets go */

int plat_kbd_wanted(void) { return wanted; }
void plat_kbd_typematic(u32 *d, u32 *r) { *d = delay_ms; *r = rate_cps; }
u8 plat_kbd_leds(void) { return (u8)lights; }
void plat_kbd_bound(int delta) { (void)delta; }
int plat_key_admit(const u8 *sc, int n)
{
    static const char hex[] = "0123456789ABCDEF";
    int at = 0;

    if (refuse) { refuse--; return 0; }
    if (++admitted == let_go_at) wanted = 0;
    while (typed[at]) at++;
    while (n-- && at < (int)sizeof(typed) - 5) {
        typed[at++] = hex[*sc >> 4];
        typed[at++] = hex[*sc++ & 15];
    }
    if (at < (int)sizeof(typed) - 1) typed[at++] = ' ';
    typed[at] = 0;
    return 1;
}

static int is(const char *s)
{
    int i;

    for (i = 0; s[i] && s[i] == typed[i]; i++) ;
    if (s[i] || typed[i]) { printf("typed \"%s\", not \"%s\"\n", typed, s); return 0; }
    typed[0] = 0;
    return 1;
}

static int tick_ms = 50;

static void pass(int ms)                /* polls every 50 ms, near the timer's 55 */
{
    for (; ms > 0; ms -= tick_ms) {
        u32 was = now_us;

        hid_i2c_discover();
        hid_i2c_poll();
        if ((int)((now_us - was) / 1000) > longest) longest = (int)((now_us - was) / 1000);
        in_polls += now_us - was;
        if (now_us - was < (u32)tick_ms * 1000) now_us = was + (u32)tick_ms * 1000;
    }
}

static int ordered(const char *s)
{
    int i;

    for (i = 0; s[i] && s[i] == dev.order[i]; i++) ;
    if (s[i] || dev.order[i]) { printf("order \"%s\", not \"%s\"\n", dev.order, s); return 0; }
    dev.order[0] = 0;
    return 1;
}

static void report(int id, int mods, int k1, int k2)
{
    u8 *r = dev.queue[dev.queued++];

    memset(r, 0, 12);
    r[0] = 9;
    r[1] = (u8)id; r[2] = (u8)mods; r[4] = (u8)k1; r[5] = (u8)k2;
}

static int takes, takes_blank, early, mute;     /* dev.reset_takes, .reset_blank and .silent of the next start */

static void start(const u8 *rd, int len)
{
    memset(&dev, 0, sizeof(dev));
    dev.rd = rd;
    dev.len = len;
    dev.how = start_how;
    dev.reset_takes = takes;
    dev.reset_blank = takes_blank;
    dev.silent = mute;
    dev.early_ms = early;
    dev.early_byte = early & 1 ? 0xFF : 0;
    next_owner += 8;
    typed[0] = 0;
    CHECK(!hid_i2c_connect(&table, 0x123));
    hid_i2c_core_start();
    client->attach(next_owner);
    pass(500);
    longest = 0;
    dev.order[0] = 0;
}

static void moved(void)                 /* the mouse's report: no ID of a keyboard's */
{
    u8 *r = dev.queue[dev.queued++];

    memset(r, 0, 12);
    r[0] = 4; r[1] = 2; r[3] = 7;
}

int main(void)
{
    static u8 padkeys[sizeof(rd_pad) + sizeof(rd_keys)];
    static u8 both[sizeof(rd_keys) + sizeof(rd_mouse)];
    static u8 garbled[24];
    int resets, reads, i, n, tries;

    /* typing */
    wanted = 1;
    start(rd_keys, sizeof(rd_keys));
    CHECK(dev.resets == 1 && dev.power);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(100); CHECK(is("1E 9E "));
    report(1, 2, 0x4F, 0); report(1, 0, 0, 0); pass(100); CHECK(is("2A E04D E0CD AA "));
    report(1, 0, 0x48, 0); report(1, 0, 0, 0); pass(100); CHECK(is("E11D45E19DC5 "));
    lights = 2; pass(100); CHECK(dev.lights == 2);

    /* the repeat follows the host */
    delay_ms = 250; rate_cps = 10; pass(50);
    report(1, 0, 0x05, 0); pass(600);
    for (i = 0; typed[i]; i++) ;
    CHECK(i / 3 >= 4 && i / 3 <= 6);
    report(1, 0, 0, 0); pass(100);
    typed[0] = 0; delay_ms = 2000; pass(50);

    /* a release the host has no room for is offered again */
    report(1, 0, 0x04, 0); pass(100); CHECK(is("1E "));
    refuse = 3; report(1, 0, 0, 0); pass(300); CHECK(is("9E ") && !refuse);

    /* reads that fail now and then: the key stays down */
    report(1, 2, 0, 0); pass(100); CHECK(is("2A "));
    resets = dev.resets; dev.flaky = 1; pass(3000); dev.flaky = 0;
    CHECK(is("") && dev.resets == resets);
    report(1, 0, 0, 0); pass(100); CHECK(is("AA "));

    /* silent with a key down: let go, and back within a second of its answering */
    report(1, 1, 0x06, 0); pass(100); CHECK(is("1D 2E "));
    dev.silent = 1; pass(500); CHECK(is("AE 9D "));
    resets = dev.resets;
    pass(3000); CHECK(dev.resets == resets && is(""));
    dev.silent = 0; dev.lights = 0; dev.power = 0;
    dev.order[0] = 0;
    pass(1100); CHECK(dev.resets == resets + 1 && dev.power && dev.lights == 2 && ordered("WRL"));
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(100); CHECK(is("1E 9E "));
    CHECK(longest < 60);                /* no poll waits for the reset */

    /* after a resume: a device that lost its state and says "no report" */
    report(1, 0, 0x04, 0); pass(100); CHECK(is("1E "));
    dev.power = 0; resets = dev.resets;
    hid_i2c_again(); pass(100);
    CHECK(is("9E ") && dev.resets == resets + 1 && dev.power);
    pass(2500); CHECK(dev.resets == resets + 1);

    /* a report does not end it while the device refuses the commands: once a second */
    dev.no_commands = 1; hid_i2c_again(); pass(100);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(2900);
    CHECK(is("1E 9E ") && dev.no_commands == 4);
    dev.no_commands = 0; dev.power = 0; dev.lights = 0; dev.order[0] = 0; pass(1100);
    CHECK(dev.power && dev.lights == 2 && ordered("WRL"));
    /* a device that does not tell the end of its RESET: no second one, and it types on */
    dev.reset_mute = 1; hid_i2c_again(); pass(6000);
    CHECK(ordered("WRL"));
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(100); CHECK(is("1E 9E "));
    /* Shift from before that RESET: up when its time is over */
    hid_i2c_again(); report(1, 2, 0, 0); pass(400); CHECK(is("2A "));
    pass(1500); CHECK(is("AA "));
    /* nor does a letter repeat while its end is waited for */
    delay_ms = 250; pass(50); hid_i2c_again(); pass(50);
    report(1, 0, 0x04, 0); pass(700); CHECK(is("1E "));
    report(1, 0, 0, 0); pass(1000); CHECK(is("9E "));
    delay_ms = 2000;
    dev.reset_mute = 0;
    /* a release refused while the device does not take the commands: offered again */
    report(1, 2, 0, 0); pass(100); CHECK(is("2A "));
    delay_ms = 250; pass(50);
    refuse = 2; dev.no_commands = 1; hid_i2c_again(); pass(500); CHECK(is("AA ") && !refuse);
    /* a key held then does not repeat */
    report(1, 0, 0x04, 0); pass(900); report(1, 0, 0, 0); pass(100); CHECK(is("1E 9E "));
    delay_ms = 2000;
    dev.no_commands = 0; pass(2500);
    /* two failed reads, a resume, one more: no second RESET */
    resets = dev.resets;
    dev.silent = 1; pass(100); dev.silent = 0; hid_i2c_again();
    for (i = 0; i < 20 && (dev.resets == resets || dev.reset_waits); i++) pass(50);
    CHECK(dev.resets == resets + 1 && i < 20);
    dev.silent = 1; pass(50); dev.silent = 0; pass(2000);
    CHECK(dev.resets == resets + 1);
    CHECK(longest < 20);                /* a transfer is 0.3 ms: nothing waits */

    /* the firmware types it after all: let go, and not a word more, also after a stop */
    report(1, 0, 0x04, 0); pass(100); CHECK(is("1E "));
    wanted = 0; pass(100); CHECK(is("9E "));
    reads = dev.input_reads; resets = dev.resets;
    pass(3000);
    CHECK(!dev.sleeps && dev.input_reads == reads && dev.resets == resets && dev.power);
    hid_i2c_stop();
    CHECK(!dev.sleeps);
    reads = dev.desc_reads;
    CHECK(!hid_i2c_connect(&table, 0x123)); hid_i2c_core_start(); client->attach(next_owner); pass(1000);
    CHECK(dev.desc_reads == reads && dev.resets == resets);
    hid_i2c_stop();

    /* the host lets go at a key: the reports behind it are the firmware's */
    wanted = 1;
    start(rd_keys, sizeof(rd_keys));
    let_go_at = admitted + 1;
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); report(1, 0, 0x05, 0); pass(200);
    CHECK(is("1E 9E ") && dev.queued == 2);
    let_go_at = 0;
    hid_i2c_stop();

    /* an interrupt line: at rest it is read once a second, with a key down four times */
    wanted = 1; line_there = 1;
    start(rd_keys, sizeof(rd_keys));
    pass(1000);
    reads = dev.input_reads; pass(3000); CHECK(dev.input_reads - reads <= 4);
    report(1, 2, 0, 0); pass(100); CHECK(is("2A "));
    reads = dev.input_reads; pass(3000); CHECK(dev.input_reads - reads >= 11);
    /* a release the line does not tell of: at the fourth tick of DOS's timer */
    tick_ms = 55;
    line_rests = 1; dev.last_read = dev.input_reads;
    for (i = 0; i < 9 && dev.input_reads == dev.last_read; i++) pass(tick_ms);      /* just read */
    dev.last_read = dev.input_reads;
    for (i = 0; i < 9 && dev.input_reads == dev.last_read; i++) pass(tick_ms);
    CHECK(i == 4);
    line_rests = 0; tick_ms = 50;
    dev.silent = 1; pass(1000); CHECK(is("AA "));
    dev.silent = 0;
    hid_i2c_stop();
    line_there = 0;
    delay_ms = 2000;

    /* a keyboard that never tells the end of a RESET is taken all the same */
    mute_start = 1;
    start(rd_keys, sizeof(rd_keys)); pass(2000);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E ") && dev.resets == 1 && !dev.sleeps);
    hid_i2c_stop();
    /* the same where its descriptor cannot be read before the RESET */
    start_how = NO_REPORT_DESC;
    start(rd_keys, sizeof(rd_keys)); pass(2000);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E ") && dev.resets == 1 && !dev.sleeps);
    hid_i2c_stop();
    /* a pad that does not tell it is refused as before, without a mode written, also one
       that was a keyboard too before its RESET; with the switch it is tried on, with no SLEEP */
    start_how = ANSWERS;
    start(rd_pad, sizeof(rd_pad)); pass(2000);
    CHECK(dev.resets >= 1 && !dev.other_writes);
    resets = dev.resets; pass(20000);
    CHECK(dev.resets - resets >= 2 && dev.resets - resets <= 11 && !dev.other_writes && !dev.sleeps && longest < 20);
    mute_start = 0; pass(9000); CHECK(dev.other_writes >= 1);
    resets = dev.resets; pass(3000); CHECK(dev.resets == resets);       /* taken in the end */
    hid_i2c_stop();
    mute_start = 1;
    memcpy(padkeys, rd_pad, sizeof(rd_pad));
    memcpy(padkeys + sizeof(rd_pad), rd_keys, sizeof(rd_keys));
    rd_after = rd_pad;
    rd_after_len = sizeof(rd_pad);
    start_how = CHANGES;
    start(padkeys, sizeof(padkeys)); pass(2000);
    CHECK(!dev.other_writes && !dev.sleeps);
    hid_i2c_stop();
    start_how = ANSWERS;
    mute_start = 0;

    /* a pad: its modes are written again after a resume, and refused they are asked once a
       second, with no further RESET */
    start(rd_pad, sizeof(rd_pad));
    CHECK(dev.other_writes >= 1);
    hid_i2c_again(); pass(300);
    CHECK(ordered("WRM"));
    dev.no_modes = 1; resets = dev.resets; hid_i2c_again(); pass(3000);
    CHECK(dev.resets == resets + 1 && ordered("WRMMM"));
    dev.no_modes = 0; dev.order[0] = 0; pass(1100);
    CHECK(dev.resets == resets + 1 && ordered("M"));
    dev.order[0] = 0; pass(3000); CHECK(ordered("M"));      /* once more after its time */
    pass(9000); CHECK(ordered(""));
    hid_i2c_stop();
    CHECK(dev.sleeps == 1);
    wanted = 0;

    /* any step of the set-up fails or gives a blank answer for some time: no SLEEP, no poll
       that waits, about one try a second, and then it types */
    for (i = F_HID_DESC; i <= F_SECOND; i++)
        for (n = 0; n < 3; n++) {
            if (n && i != F_HID_DESC && i != F_ASKED && i != F_SECOND) continue;
            fault.step = i; fault.blank = n; fault.count = 1 << 30;
            wanted = 1;
            start(rd_keys, sizeof(rd_keys)); pass(30000);
            CHECK(!dev.sleeps && longest < 30 && is(""));
            tries = (1 << 30) - fault.count;
            pass(10000);
            tries = (1 << 30) - fault.count - tries;
            /* the report descriptor is asked for six times in a try; after a first RESET each
               reading of it counts as F_SECOND */
            if (i != F_ASKED && !(tries >= 4 && tries <= (i == F_END ? 210 : i == F_SECOND ? 60 : 11))) printf("step %d %d: %d tries\n", i, n, tries), failed = 1;
            fault.count = 0; pass(3000);
            report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200);
            if (!is("1E 9E ")) printf("step %d, blank %d\n", i, n);
            CHECK(!dev.sleeps && dev.power && longest < 30);
            resets = dev.resets; pass(3000); CHECK(dev.resets == resets);
            hid_i2c_stop();
            CHECK(!blocks);
        }
    /* the same with one glitch: a second, no more */
    for (i = F_HID_DESC; i <= F_SECOND; i++) {
        fault.step = i; fault.blank = 0; fault.count = i == F_ASKED ? 3 : 1;
        start(rd_keys, sizeof(rd_keys)); pass(2000);
        report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E "));
        hid_i2c_stop();
    }
    fault.count = 0;
    /* one that could not be asked, in a stop between two tries: tried on after it */
    start_how = NO_REPORT_DESC;
    fault.step = F_RESET; fault.count = 1 << 30;
    start(rd_keys, sizeof(rd_keys)); pass(3000);
    hid_i2c_stop(); CHECK(!blocks);
    fault.count = 0;
    CHECK(!hid_i2c_connect(&table, 0x123)); hid_i2c_core_start(); client->attach(next_owner); pass(3000);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E ") && !dev.sleeps);
    hid_i2c_stop();
    /* its descriptor garbled for some time */
    start_how = CHANGES;
    rd_after = garbled; rd_after_len = sizeof(garbled);
    for (i = 0; i < (int)sizeof(garbled); i++) garbled[i] = (u8)(0xC1 + 7 * i);
    start(rd_keys, sizeof(rd_keys));
    rd_after = rd_keys; rd_after_len = sizeof(rd_keys); pass(3000);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E ") && !dev.sleeps);
    hid_i2c_stop();
    start_how = ANSWERS;
    /* the same wrong bytes for a long time: still tried, and a resume brings it back at once */
    for (n = 0; n < 2; n++) {
        start_how = CHANGES;
        rd_after = garbled; rd_after_len = sizeof(garbled);
        fault.step = F_ASKED; fault.blank = 0; fault.count = 3;     /* RESET, then the bytes */
        start(rd_keys, sizeof(rd_keys)); pass(60000);
        reads = dev.report_reads; pass(16000);
        CHECK(dev.report_reads - reads >= 1 && dev.report_reads - reads <= 6 && !dev.sleeps && is(""));
        rd_after = rd_keys; rd_after_len = sizeof(rd_keys);
        if (n) hid_i2c_again();
        pass(n ? 500 : 9000);
        report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E ") && !dev.sleeps);
        hid_i2c_stop();
        CHECK(!blocks);
    }
    start_how = ANSWERS;
    /* one glitch and one allocation refused, any of them; the same where it has no path */
    for (probed = 0; probed < 2; probed++)
        for (i = F_HID_DESC; i <= F_SECOND; i++)
            for (n = 0; n < 24; n++) {
                fault.step = i; fault.blank = 0; fault.count = i == F_ASKED ? 3 : 1;
                fail_alloc = n;
                start(rd_keys, sizeof(rd_keys)); pass(8000);
                fail_alloc = 0;
                report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200);
                if (!is("1E 9E ") || dev.sleeps) printf("path %d, step %d, allocation %d\n", !probed, i, n), failed = 1;
                hid_i2c_stop();
                CHECK(!blocks);
            }
    probed = 0;
    fault.count = 0;
    /* a RESET that takes its time, with and without a line, told by no answer or by blank ones,
       at the start or after a while: one is enough; the same after a resume */
    for (n = 0; n < 7; n++) for (i = 0; i < 64; i++) {
        static const int earlies[7] = { 0, 2, 3, 70, 71, 130, 180 };      /* odd: FFh, "nothing here" */
        const u8 *rd = i & 32 ? rd_pad : rd_keys;

        if (i & 8 && !(i & 16)) continue;       /* without a path there is no line */
        line_there = !(i & 1); takes = i & 2 ? i & 16 ? 4500 : 1500 : n ? 400 : 100; early = earlies[n]; takes_blank = i & 4; probed = i & 8;
        if (probed) line_there = 0;
        mute = i & 16;
        start(rd, i & 32 ? sizeof(rd_pad) : sizeof(rd_keys)); pass(3000);
        dev.silent = 0; pass(12000);
        /* a pad whose RESET's end was not seen at the first set-up gets a second one */
        if (dev.resets != 1 && !(rd == rd_pad && dev.resets == 2)) printf("early %d, RESET %d: %d\n", early, i, dev.resets), failed = 1;
        CHECK(!mute || !line_there || takes > 100 || !dev.early);      /* the line is waited for */
        for (tries = 0; dev.order[tries] && dev.order[tries] != (rd == rd_pad ? 'M' : 'L'); tries++) ;
        CHECK(!(i & 16) || dev.order[tries]);           /* the modes or lights have reached it */
        dev.lights = 0; resets = dev.resets; reads = dev.early;
        hid_i2c_again(); pass(50); CHECK(dev.early == reads);   /* not in the poll that sent it */
        pass(300); CHECK(!line_there || takes > 1000 || dev.early == reads);   /* nor before the line;
                                   one that told nothing at the first set-up is not used */
        dev.order[0] = 0; pass(11650);
        for (tries = 0; dev.order[tries] && dev.order[tries] != 'M'; tries++) ;
        CHECK(rd != rd_pad || dev.order[tries]);        /* a pad's modes have reached it */
        if (dev.resets != resets + 1) printf("early %d, resume %d: %d\n", early, i, dev.resets - resets), failed = 1;
        if (rd == rd_keys) { report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(1100); if (!is("1E 9E ")) printf("early %d, RESET %d: types not\n", early, i), failed = 1; }
        CHECK(!dev.sleeps && dev.lights == (rd == rd_keys ? lights : 0));
        hid_i2c_stop();
        CHECK(dev.sleeps == 1 && !blocks);
    }
    takes = takes_blank = early = mute = line_there = probed = 0;
    /* a minute later one failed read costs no more than the next poll */
    start(rd_keys, sizeof(rd_keys)); hid_i2c_again(); pass(60000);
    fault.step = F_END; fault.blank = 0; fault.count = 1; pass(50);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(100); CHECK(!fault.count && is("1E 9E "));
    hid_i2c_stop();
    /* a line that tells nothing after a RESET: read after half a second */
    line_there = 1;
    start(rd_keys, sizeof(rd_keys)); pass(5000); dev.reset_takes = 5000; hid_i2c_again();
    pass(450); CHECK(!dev.early); pass(150); CHECK(dev.early);
    hid_i2c_stop();
    line_there = 0;
    /* without the switch a pad is read in the poll that sent the RESET, as ever */
    wanted = 0;
    start(rd_pad, sizeof(rd_pad)); dev.reset_takes = 400; hid_i2c_again();
    pass(50); CHECK(dev.early == 1); pass(200); CHECK(dev.early == 5);
    pass(1000); dev.order[0] = 0; pass(9000); CHECK(ordered(""));
    hid_i2c_stop();
    wanted = 1;
    takes = takes_blank = early = mute = line_there = probed = 0;
    /* a pad without a path that does not tell its RESET's end: no poll waits for it again */
    probed = 1; mute_start = 1;
    start(rd_pad, sizeof(rd_pad)); pass(3000);
    longest = 0; pass(20000); CHECK(longest < 30 && !dev.sleeps);
    hid_i2c_stop();
    mute_start = 0;
    /* its descriptor's register not known and the bus hangs: one time-out in a poll */
    mute = 1; slow = 20;
    start(rd_keys, sizeof(rd_keys)); pass(3000);
    longest = 0; in_polls = 0; pass(20000); CHECK(longest < 30 && in_polls < 1000000);
    slow = 0; dev.silent = 0; pass(5000);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E "));
    hid_i2c_stop();
    mute = 0; probed = 0;
    /* transfers that end by a time-out: two in a poll at most, and little of the time */
    slow = 20;
    for (i = F_HID_DESC; i <= F_SECOND; i++) {
        fault.step = i; fault.count = 1 << 30;
        start(rd_keys, sizeof(rd_keys)); pass(3000);
        longest = 0; in_polls = 0; pass(20000);
        /* F_END: it takes each command and no read, so each RESET's end is asked for five times */
        if (longest > 45 || in_polls > (i == F_END ? 3500000 : 2000000)) printf("step %d: %d ms, %u us\n", i, longest, (unsigned)in_polls), failed = 1;
        fault.count = 0; pass(3000);
        report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E ") && !dev.sleeps);
        hid_i2c_stop();
    }
    /* made again, its RESET taken and no read: its end asked for five times a second */
    fault.step = F_RESET; fault.count = 1;
    start(rd_keys, sizeof(rd_keys));
    fault.step = F_END; fault.count = 1 << 30; in_polls = 0;
    for (i = 0; i < 40 && !dev.resets; i++) pass(50);
    pass(900);
    n = (int)(in_polls / 1000);
    if (i == 40 || n > 200) printf("the RESET's end: %d ms\n", n), failed = 1;
    fault.count = 0;
    hid_i2c_stop();
    start(rd_keys, sizeof(rd_keys));
    report(1, 2, 0, 0); pass(100); CHECK(is("2A "));
    dev.silent = 1; pass(1000); CHECK(is("AA "));
    longest = 0; in_polls = 0; pass(20000);
    if (longest > 45 || in_polls > 2000000) printf("hangs: %d ms, %u us\n", longest, (unsigned)in_polls), failed = 1;
    dev.silent = 0; pass(1200);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E "));
    hid_i2c_stop();
    slow = 0;
    /* its controller does not open for a while */
    no_bus = 20;
    start(rd_keys, sizeof(rd_keys)); CHECK(!dev.desc_reads); pass(25000);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(200); CHECK(is("1E 9E ") && !no_bus);
    hid_i2c_stop();
    /* let go in that time: the firmware's, without a word more, also after a stop */
    fault.step = F_RESET; fault.count = 1 << 30;
    start(rd_keys, sizeof(rd_keys)); pass(3000);
    wanted = 0; pass(100); dev.order[0] = 0; reads = dev.desc_reads + dev.report_reads + dev.input_reads;
    pass(5000);
    CHECK(ordered("") && dev.desc_reads + dev.report_reads + dev.input_reads == reads);
    hid_i2c_stop();
    fault.count = 0;
    CHECK(!hid_i2c_connect(&table, 0x123)); hid_i2c_core_start(); client->attach(next_owner); pass(3000);
    CHECK(dev.desc_reads + dev.report_reads + dev.input_reads == reads && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!blocks);
    /* a pad that refuses its modes: asked once a second, one RESET */
    wanted = 1;
    fault.step = F_MODE; fault.blank = 0; fault.count = 1 << 30;
    start(rd_pad, sizeof(rd_pad)); pass(5000);
    CHECK(dev.resets == 1 && !dev.sleeps);
    fault.count = 0; pass(2000); CHECK(dev.other_writes >= 1 && dev.resets == 1);
    hid_i2c_stop();
    wanted = 0;
    /* without the switch each of these is final, as before */
    fault.step = F_POWER; fault.count = 1;
    start(rd_mouse, sizeof(rd_mouse)); pass(10000);
    CHECK(!dev.resets && !dev.input_reads);
    hid_i2c_stop();
    fault.count = 0;

    /* not wanted */
    start(rd_keys, sizeof(rd_keys));
    pass(1000);
    CHECK(!dev.resets && !dev.wakes && !dev.input_reads && !dev.other_writes);
    hid_i2c_stop();
    CHECK(!dev.sleeps);

    /* a block of numbers alone: no keyboard to be typed by mistake, and not ours either */
    start(rd_numbers, sizeof(rd_numbers));
    CHECK(!dev.resets && !dev.wakes && !dev.input_reads);
    hid_i2c_stop();
    CHECK(!dev.sleeps);

    /* a pointer that can send letters too: left without the switch, both with it, and with
       the switch gone the whole device */
    memcpy(both, rd_mouse, sizeof(rd_mouse));
    memcpy(both + sizeof(rd_mouse), rd_keys, sizeof(rd_keys));
    start(both, sizeof(both));
    CHECK(!dev.resets && !dev.wakes && !dev.input_reads);
    hid_i2c_stop();
    wanted = 1;
    start(both, sizeof(both));
    CHECK(dev.resets == 1 && dev.power);
    report(1, 0, 0x04, 0); report(1, 0, 0, 0); pass(100); CHECK(is("1E 9E "));
    moves = 0; moved(); pass(200); CHECK(moves);
    wanted = 0; pass(100); reads = dev.input_reads; pass(1000);
    CHECK(dev.input_reads == reads && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!dev.sleeps);

    /* taken and stopped as a pad is */
    wanted = 1;
    start(rd_keys, sizeof(rd_keys));
    report(1, 0, 0x04, 0); pass(100); CHECK(is("1E "));
    hid_i2c_stop();
    CHECK(is("9E ") && dev.sleeps == 1);

    puts(failed ? "modkbd: FAILED" : "modkbd: passed");
    return failed;
}
