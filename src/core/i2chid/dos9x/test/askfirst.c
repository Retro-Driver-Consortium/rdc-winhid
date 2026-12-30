/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Host test of HID_I2C_ASK_FIRST: which transfers a device sees before it is known to be a
 * pad or a pointer. Firmware may be typing a keyboard here, so what is not taken gets two
 * register reads and nothing else. i2c.c is built as the DOS module's client, against a bus
 * table and one modelled device. Built by askfirst.sh.
 */
#include "usb.h"
#include "hidi2c.h"
#include "rdchi2c.h"
#include "touchhost.h"
#include "vxddiag.h"

/* core.h declares the string functions its own way, so no header of the C library is included */
int printf(const char *, ...);
int puts(const char *);
void *malloc(__SIZE_TYPE__);
void free(void *);
void *memmove(void *, const void *, __SIZE_TYPE__);

enum { REG_DESC = 0x20, REG_REPORT = 0x100, REG_CMD = 0x400, REG_DATA = 0x500 };
enum { ANSWERS, NO_REPORT_DESC, ZERO_REPORT_DESC, BUSY_ONCE, REFUSED_TWICE,
       BUSY_ALWAYS, STOPPED, STOPPED_UNKNOWN, BUSY_RESET, PAD_REFUSES, BUSY_WAKE, BUSY_STOP, CHANGES, BLANK_ONCE };

/* a boot-like keyboard with a report ID and lights */
static const u8 rd_keys[] = {
    0x05,0x01, 0x09,0x06, 0xA1,0x01, 0x85,0x01, 0x05,0x07, 0x19,0xE0, 0x29,0xE7, 0x15,0x00, 0x25,0x01,
    0x75,0x01, 0x95,0x08, 0x81,0x02, 0x95,0x01, 0x75,0x08, 0x81,0x01, 0x95,0x06, 0x75,0x08, 0x15,0x00,
    0x26,0xFF,0x00, 0x05,0x07, 0x19,0x00, 0x2A,0xFF,0x00, 0x81,0x00, 0x05,0x08, 0x19,0x01, 0x29,0x03,
    0x25,0x01, 0x75,0x01, 0x95,0x03, 0x91,0x02, 0x75,0x05, 0x95,0x01, 0x91,0x01, 0xC0 };
static const u8 rd_mouse[] = {
    0x05,0x01, 0x09,0x02, 0xA1,0x01, 0x85,0x02, 0x09,0x01, 0xA1,0x00, 0x05,0x09, 0x19,0x01, 0x29,0x03,
    0x15,0x00, 0x25,0x01, 0x95,0x03, 0x75,0x01, 0x81,0x02, 0x95,0x01, 0x75,0x05, 0x81,0x01, 0x05,0x01,
    0x09,0x30, 0x09,0x31, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x02, 0x81,0x06, 0xC0, 0xC0 };

/* key collections beside a pointer: what of them can send letters */
#define KEYS(...) 0x05,0x01, 0x09,0x06, 0xA1,0x01, 0x85,0x07, 0x05,0x07, 0x15,0x00, __VA_ARGS__, 0xC0
static const u8 rd_letters[] = { KEYS(0x19,0x00, 0x29,0x65, 0x25,0x65, 0x75,0x08, 0x95,0x06, 0x81,0x00) };
static const u8 rd_letter_bits[] = { KEYS(0x19,0x04, 0x29,0x2B, 0x25,0x01, 0x75,0x01, 0x95,0x28, 0x81,0x02) };
static const u8 rd_one_letter[] = { KEYS(0x09,0x28, 0x09,0x1D, 0x25,0x01, 0x75,0x01, 0x95,0x02, 0x81,0x02, 0x75,0x06, 0x95,0x01, 0x81,0x03) };
static const u8 rd_numbers[] = { KEYS(0x19,0x53, 0x29,0x63, 0x25,0x10, 0x75,0x08, 0x95,0x03, 0x81,0x00) };
static const u8 rd_f_row[] = { KEYS(0x19,0x3A, 0x29,0x45, 0x25,0x01, 0x75,0x01, 0x95,0x0C, 0x81,0x02, 0x95,0x04, 0x81,0x03) };
static const u8 rd_media[] = { 0x05,0x0C, 0x09,0x01, 0xA1,0x01, 0x85,0x07, 0x15,0x00, 0x26,0x3C,0x02, 0x19,0x00,
    0x2A,0x3C,0x02, 0x75,0x10, 0x95,0x01, 0x81,0x00, 0xC0 };
/* a number block, then sixteen reports before the letters: more than the walker keeps */
#define ONE(id) 0x85,id, 0x09,0x53, 0x81,0x02
static const u8 rd_many[] = { KEYS(0x19,0x53, 0x29,0x63, 0x25,0x10, 0x75,0x08, 0x95,0x03, 0x81,0x00),
    0x05,0x07, 0x09,0x53, 0xA1,0x01, 0x15,0x00, 0x25,0x01, 0x75,0x08, 0x95,0x01,
    ONE(16), ONE(17), ONE(18), ONE(19), ONE(20), ONE(21), ONE(22), ONE(23), ONE(24), ONE(25), ONE(26), ONE(27),
    ONE(28), ONE(29), ONE(30), ONE(31), 0xC0,
    0x05,0x01, 0x09,0x06, 0xA1,0x01, 0x85,0x21, 0x05,0x07, 0x19,0x00, 0x29,0x65, 0x25,0x65, 0x95,0x06, 0x81,0x00, 0xC0 };
/* a list of 33 usages, the last a letter: the walker keeps 32 */
#define LED4 0x0B,0x01,0x00,0x08,0x00, 0x0B,0x02,0x00,0x08,0x00, 0x0B,0x03,0x00,0x08,0x00, 0x0B,0x04,0x00,0x08,0x00
static const u8 rd_long_list[] = { KEYS(LED4, LED4, LED4, LED4, LED4, LED4, LED4, LED4, 0x0B,0x04,0x00,0x07,0x00,
    0x25,0x01, 0x75,0x01, 0x95,0x21, 0x81,0x02, 0x95,0x07, 0x81,0x03) };
static const u8 rd_broken[] = { 0x05,0x01, 0x09,0x06, 0xA1,0x01, 0x85,0x07, 0x26,0xFF };       /* cut short */

/* a precision touch pad of one finger, with its Input Mode feature */
static const u8 rd_pad[] = {
    0x05,0x0D, 0x09,0x05, 0xA1,0x01, 0x85,0x03, 0x09,0x22, 0xA1,0x02, 0x09,0x47, 0x09,0x42, 0x15,0x00,
    0x25,0x01, 0x75,0x01, 0x95,0x02, 0x81,0x02, 0x95,0x06, 0x81,0x03, 0x09,0x51, 0x25,0x0F, 0x75,0x08,
    0x95,0x01, 0x81,0x02, 0x05,0x01, 0x26,0xFF,0x0F, 0x35,0x00, 0x46,0xE8,0x03, 0x55,0x0E, 0x65,0x11,
    0x75,0x10, 0x09,0x30, 0x81,0x02, 0x09,0x31, 0x81,0x02, 0xC0, 0x05,0x0D, 0x09,0x54, 0x25,0x05,
    0x75,0x08, 0x95,0x01, 0x81,0x02, 0xC0,
    0x05,0x0D, 0x09,0x0E, 0xA1,0x01, 0x85,0x05, 0x09,0x22, 0xA1,0x02, 0x09,0x52, 0x15,0x00, 0x25,0x0A,
    0x75,0x08, 0x95,0x01, 0xB1,0x02, 0xC0, 0xC0 };

static struct {
    const u8 *rd;
    int len, how, power, resets, sleeps, wakes, input_reads, other_writes, desc_reads, report_reads;
    int reset_waits, busy_wakes;
    int busy_reset, busy_end;   /* RESET commands, and reads for its end, that meet a busy bus */
    int busy_after;             /* report descriptor reads after the RESET that meet a busy bus */
    int last_read;              /* modkbd.c's */
    int silent;                 /* no answer to anything (modkbd.c) */
    int reset_takes, reset_blank;       /* ms a RESET takes; blank answers in it, not none (modkbd.c) */
    int early_ms, early_byte;   /* reads are still answered so long after the command, with this */
    u32 reset_at;
    int early;                  /* reads in that time */
    int flaky;                  /* every second input read fails (modkbd.c) */
    int no_commands, no_modes;  /* power and RESET, or feature writes, refused (modkbd.c) */
    int reset_mute;             /* a RESET's end is not told (modkbd.c) */
    char order[64];             /* W wake, S sleep, R reset, M mode, L lights */
    u8 queue[16][12];           /* reports waiting, length first (modkbd.c) */
    int queued;
    u8 lights;
} dev;
static u32 now_us;
static const u8 *rd_after;               /* CHANGES: the report descriptor after the RESET */
static int rd_after_len, stop_after;
static int mute_start;                  /* dev.reset_mute from the first RESET on (modkbd.c) */
/* A fault in one step of the set-up (modkbd.c): how many transfers of it fail, or give a
   blank answer. */
enum { F_NONE, F_HID_DESC, F_ASKED, F_POWER, F_RESET, F_END, F_SECOND, F_MODE };
static struct { int step, count, blank; } fault;
static int slow;                        /* ms a transfer without an answer takes (modkbd.c) */
static int probed;                      /* the device is found without a path (modkbd.c) */
static int no_bus;                      /* open_bus fails this many times (modkbd.c) */
static int blocks;                      /* allocations that live */
static int line_rests;                  /* it tells of nothing (modkbd.c) */
static int line_there;                  /* an interrupt line, active high (modkbd.c) */
static const struct i2c_client *client;
static int failed;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", name, __LINE__, #c); failed = 1; } } while (0)

u32 plat_ms(void) { now_us += 20; return now_us / 1000; }
void plat_udelay(u32 us) { now_us += us; }
u32 irq_save(void) { return 0; }
void irq_restore(u32 f) { (void)f; }
void mdelay(u32 ms)
{
    now_us += ms * 1000;
    if (ms == 1 && (dev.how == STOPPED || dev.how == STOPPED_UNKNOWN) && dev.wakes && !dev.resets)
        hid_i2c_stop();                 /* the bus goes away right after SET_POWER */
}
static const char *bus_path = "\\_SB.I2C0";
static int fail_alloc;                  /* counts down to the allocation that fails */
void *kmalloc(u32 n)
{
    if (fail_alloc && !--fail_alloc) return NULL;
    blocks++;
    return malloc(n);
}
void kfree(void *p) { if (p) blocks--; free(p); }
void strlcpy(char *dst, const char *src, u32 size)
{
    if (!size) return;
    while (--size && *src) *dst++ = *src++;
    *dst = 0;
}

static int addref(u32 owner, const struct i2c_client *c) { (void)owner; (void)c; return 0; }
static void release(u32 owner, const struct i2c_client *c) { (void)owner; (void)c; }
static void inventory(struct i2c_inventory_entry *e, int max, u32 owner, int *total, int *complete)
{
    *total = *complete = 1;
    if (max < 1 || !e) return;
    memset(e, 0, sizeof(*e));
    strlcpy(e->device.seg, "KBD0", 5);
    strlcpy(e->device.bus, bus_path, 32);
    e->device.addr[0] = 0x2C;
    e->device.naddr = 1;
    e->device.descreg = REG_DESC;
    e->device.nresource = 1;
    if (probed) {
        e->device.bus[0] = e->device.resource[0].path[0] = 0;
        e->device.descreg = 0xFFFF;
    } else if (line_there) {
        strlcpy(e->device.gctl, "\\_SB.GPI0", 10);
        e->device.gpin = 5;
    }
    e->device.resource[0].addr = 0x2C;
    if (!probed) strlcpy(e->device.resource[0].path, bus_path, 32);
    e->owner = owner;
    e->probed = probed;
}
static i2c_handle open_bus(const char *path, u32 bdf) { (void)path; (void)bdf; return no_bus && no_bus-- ? 0 : 1; }

static void order(char what)
{
    int i;

    for (i = 0; dev.order[i]; i++) ;
    if (i >= (int)sizeof(dev.order) - 1) return;
    dev.order[i] = what;
    dev.order[i + 1] = 0;
}

static int xfer(i2c_handle bus, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    static const u8 hid[30] = { 30,0, 0,1, 0,0, REG_REPORT & 255,REG_REPORT >> 8, 0,2, 11,0, 0,3, 4,0,
        REG_CMD & 255,REG_CMD >> 8, REG_DATA & 255,REG_DATA >> 8, 0x34,0x12, 0x78,0x56, 1,0, 0,0,0,0 };
    unsigned reg = wn >= 2 ? w[0] | (unsigned)w[1] << 8 : 0;

    (void)bus;
    now_us += 300;
    if (addr != 0x2C || dev.silent) { now_us += (u32)slow * 1000; return -1; }
    /* a RESET under way; its descriptors are still told while it has not begun */
    if (dev.resets && now_us - dev.reset_at < (u32)dev.reset_takes * 1000 &&
        !(wn == 2 && rn && now_us - dev.reset_at < (u32)dev.early_ms * 1000)) {
        if (!wn) {
            dev.early++;
            if (now_us - dev.reset_at < (u32)dev.early_ms * 1000) { memset(r, dev.early_byte, (u32)rn); return 0; }
        }
        if (!rn && now_us - dev.reset_at < (u32)dev.early_ms * 1000) return 0;        /* taken, and lost */
        if (!dev.reset_blank || !rn) return -1;
        memset(r, 0, (u32)rn);
        return 0;
    }
    if (fault.count) {
        int step = !wn ? F_END : reg == REG_DESC ? F_HID_DESC : reg == REG_REPORT ? dev.resets ? F_SECOND : F_ASKED :
                   reg != REG_CMD ? F_NONE : wn == 4 && w[3] == 8 ? F_POWER : wn == 4 && w[3] == 1 ? F_RESET : F_MODE;

        if (step == fault.step) {
            fault.count--;
            if (!fault.blank || !rn) { now_us += (u32)slow * 1000; return -1; }
            memset(r, fault.blank == 2 ? 0xFF : 0, (u32)rn);
            return 0;
        }
    }
    if (!wn) {
        if (dev.resets && dev.busy_end) { dev.busy_end--; return I2C_XFER_BUSY; }
        dev.input_reads++;
        if (dev.flaky && dev.flaky++ & 1) return -1;
        memset(r, dev.reset_waits ? 0 : 0xFF, (u32)rn);
        if (!dev.reset_waits && dev.queued) {
            r[0] = (u8)(dev.queue[0][0] + 2);
            r[1] = 0;
            memcpy(r + 2, dev.queue[0] + 1, dev.queue[0][0]);
            memmove(dev.queue[0], dev.queue[1], sizeof(dev.queue) - sizeof(dev.queue[0]));
            dev.queued--;
        }
        dev.reset_waits = 0;
        return 0;
    }
    if (wn == 2 && rn && reg == REG_DESC) {
        dev.desc_reads++;
        memset(r, 0, (u32)rn);
        memcpy(r, hid, rn < 30 ? (u32)rn : 30U);
        r[4] = (u8)dev.len;
        r[5] = (u8)(dev.len >> 8);
        return 0;
    }
    if (wn == 2 && rn && reg == REG_REPORT) {
        dev.report_reads++;
        if ((dev.how == NO_REPORT_DESC || dev.how == STOPPED_UNKNOWN || dev.how == BUSY_RESET ||
             dev.how == PAD_REFUSES || dev.how == BUSY_WAKE || dev.how == BUSY_STOP) && !dev.resets) return -1;
        if (dev.how == BUSY_ALWAYS) return I2C_XFER_BUSY;
        if (dev.resets && dev.busy_after) { dev.busy_after--; return I2C_XFER_BUSY; }
        if (dev.how == REFUSED_TWICE && dev.report_reads <= 2) return -1;
        if (dev.how == BLANK_ONCE && dev.report_reads == 1) { memset(r, 0, (u32)rn); return 0; }
        if (dev.how == BUSY_ONCE) { dev.how = ANSWERS; return I2C_XFER_BUSY; }
        memset(r, 0, (u32)rn);
        if (dev.how == CHANGES && dev.resets) {
            memcpy(r, rd_after, (u32)(rn < rd_after_len ? rn : rd_after_len));
            if (stop_after) hid_i2c_stop();     /* the bus goes away inside this read */
            return 0;
        }
        if (dev.how != ZERO_REPORT_DESC || dev.resets)
            memcpy(r, dev.rd, (u32)(rn < dev.len ? rn : dev.len));
        return 0;
    }
    if (wn == 4 && reg == REG_CMD && dev.no_commands) { dev.no_commands++; return -1; }
    if (wn == 4 && reg == REG_CMD && w[3] == 8) {
        if (dev.how == BUSY_WAKE && !dev.busy_wakes++) return I2C_XFER_BUSY;
        if (dev.how == BUSY_STOP && !dev.busy_wakes++) {
            hid_i2c_stop();             /* the bus goes away while it is busy */
            return I2C_XFER_BUSY;
        }
        if (w[2]) dev.sleeps++; else dev.wakes++;
        order(w[2] ? 'S' : 'W');
        dev.power = !w[2];
        return 0;
    }
    if (wn == 4 && reg == REG_CMD && w[3] == 1) {
        if (dev.how == BUSY_RESET || dev.busy_reset && dev.busy_reset--) return I2C_XFER_BUSY;
        dev.resets++;
        dev.reset_at = now_us;
        order('R');
        dev.reset_waits = !dev.reset_mute && !mute_start;
        return 0;
    }
    if (reg == 0x300 && wn == 6) dev.lights = w[5];     /* the output register */
    dev.other_writes++;
    order(reg == 0x300 ? 'L' : 'M');
    if (reg != 0x300 && dev.no_modes) return -1;
    if (dev.how == PAD_REFUSES) return -1;      /* its first feature write fails */
    return 0;
}
static int gpio_get(const char *path, u16 pin) { (void)path; (void)pin; if (dev.resets && now_us - dev.reset_at < (u32)dev.reset_takes * 1000) return line_there ? 0 : -1; return line_there ? !line_rests && (dev.queued || dev.reset_waits) : -1; }
static int register_client(const struct i2c_client *c) { client = c; return 0; }

static const struct i2c_bus_if table = {
    sizeof(table), I2C_IF_VERSION, addref, release, inventory, open_bus, xfer, gpio_get, NULL, register_client, NULL
};

/* the module's side */
static int moves;
void plat_mouse(int x, int y, int dz, int dw, int b) { moves += x; (void)y; (void)dz; (void)dw; (void)b; }
void plat_mouse_abs(int x, int y, int dz, int dw, int b) { (void)x; (void)y; (void)dz; (void)dw; (void)b; }
void plat_key(const u8 *sc, int n) { (void)sc; (void)n; }
void rdch_mod_mouse_abs(unsigned s, int x, int y, int dz, int dw, int b)
{ (void)s; plat_mouse_abs(x, y, dz, dw, b); }
void rdch_mod_device_snapshot(unsigned i, const u8 *h, u32 s, u32 t) { (void)i; (void)h; (void)s; (void)t; }
#include "askfirst-stubs.inc"

int fork(void);
int wait(int *);
void exit(int);
int fflush(void *);

/* The driver remembers devices until the PC starts again: a new start for each group. */
#define ALONE(what) do { int status = 1; fflush(0); if (!fork()) { failed = 0; what; exit(failed); } \
                         wait(&status); if (status) failed = 1; } while (0)

/* what a scan of one device sees at most when nothing of it is taken */
static void untouched(const char *name)
{
    CHECK(!dev.resets && !dev.wakes && !dev.sleeps && !dev.input_reads && !dev.other_writes);
}

static u32 next_owner = 0xA0;
static int busy_next;                   /* dev.busy_after of the next scan */

static void scan(const char *name, const u8 *rd, int len, int how)
{
    int i;

    memset(&dev, 0, sizeof(dev));
    dev.rd = rd;
    dev.len = len;
    dev.how = how;
    dev.busy_after = dev.busy_reset = dev.busy_end = busy_next;
    next_owner += 8;                    /* what was left alone stays so for the same controller */
    CHECK(!hid_i2c_connect(&table, 0x123));
    hid_i2c_core_start();
    client->attach(next_owner);
    for (i = 0; i < 100; i++) {
        mdelay(100);
        hid_i2c_discover();
        hid_i2c_poll();
    }
}

static void beside(const char *name, const u8 *a, int an, const u8 *b, int bn, int taken,
                   int unread)
{
    static u8 both[512];

    memcpy(both, a, (u32)an);
    memcpy(both + an, b, (u32)bn);
    scan(name, both, an + bn, ANSWERS);
    if (taken) CHECK(dev.wakes == 1 && dev.resets == 1 && dev.input_reads > 10 && !dev.sleeps);
    else untouched(name);
    hid_i2c_stop();
    CHECK(dev.sleeps == taken);
    if (!unread) return;
    /* the same where it can be read only after its power is set: one try, and left */
    scan(name, both, an + bn, NO_REPORT_DESC);
    CHECK(dev.wakes == 1 && dev.resets == 1 && dev.input_reads <= 2 && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!dev.sleeps);
}

static void short_of_memory(int i)
{
    const char *name = "keyboard, no memory";

    fail_alloc = i;
    scan(name, rd_keys, sizeof(rd_keys), ANSWERS);
    fail_alloc = 0;
    untouched(name);
    hid_i2c_stop();
    untouched(name);
}

static void edges(void)
{
    static u8 pattern[sizeof(rd_keys) + 4], padded[sizeof(rd_pad)];
    const char *name;
    int i;

    name = "keyboard, always busy";
    scan(name, rd_keys, sizeof(rd_keys), BUSY_ALWAYS);
    untouched(name);
    hid_i2c_stop();
    untouched(name);

    name = "keyboard, stopped";
    scan(name, rd_keys, sizeof(rd_keys), STOPPED_UNKNOWN);
    CHECK(dev.wakes == 1 && !dev.resets && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!dev.sleeps);

    name = "mouse, stopped";            /* ours: put to sleep on the way out, as before */
    scan(name, rd_mouse, sizeof(rd_mouse), STOPPED);
    CHECK(dev.wakes == 1 && !dev.resets && dev.sleeps == 1);
    hid_i2c_stop();


    /* the pad's four bytes inside another item: no pad */
    name = "keyboard, pad's bytes";
    memcpy(pattern, rd_keys, sizeof(rd_keys) - 1);
    memcpy(pattern + sizeof(rd_keys) - 1, "\x27\x05\x0D\x09\x05", 5);
    pattern[sizeof(rd_keys) + 3] = 0x05;
    scan(name, pattern, sizeof(pattern), ANSWERS);
    untouched(name);
    hid_i2c_stop();

    name = "keyboard, reset busy";      /* not known, and its RESET meets a busy bus */
    scan(name, rd_keys, sizeof(rd_keys), BUSY_RESET);
    CHECK(dev.wakes == 1 && !dev.resets && !dev.input_reads && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!dev.sleeps);

    name = "mouse, wake busy";          /* nothing reached it: the one try is still to come */
    scan(name, rd_mouse, sizeof(rd_mouse), BUSY_WAKE);
    CHECK(dev.busy_wakes == 2 && dev.wakes == 1 && dev.resets == 1 && dev.input_reads > 10);
    hid_i2c_stop();

    name = "mouse, stopped while busy"; /* the same, and the stop comes over the busy bus */
    scan(name, rd_mouse, sizeof(rd_mouse), BUSY_STOP);
    CHECK(dev.busy_wakes == 1 && !dev.wakes);
    hid_i2c_stop();
    next_owner -= 8;
    scan(name, rd_mouse, sizeof(rd_mouse), NO_REPORT_DESC);
    CHECK(dev.wakes == 1 && dev.resets == 1 && dev.input_reads > 10);
    hid_i2c_stop();

    name = "mouse, busy after its one try";
    busy_next = 5;
    scan(name, rd_mouse, sizeof(rd_mouse), NO_REPORT_DESC);
    busy_next = 0;
    CHECK(dev.wakes == 1 && dev.resets == 1 && dev.input_reads > 10);
    hid_i2c_stop();

    name = "number block, not known";   /* nothing for this driver: one try too, and no SLEEP */
    scan(name, rd_numbers, sizeof(rd_numbers), NO_REPORT_DESC);
    CHECK(dev.wakes == 1 && dev.resets == 1 && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!dev.sleeps);
    next_owner -= 8;
    scan(name, rd_numbers, sizeof(rd_numbers), NO_REPORT_DESC);
    untouched(name);
    hid_i2c_stop();

    name = "mouse, then a keyboard";    /* it tells something else after its RESET */
    rd_after = rd_keys;
    rd_after_len = sizeof(rd_keys);
    scan(name, rd_mouse, sizeof(rd_mouse), CHANGES);
    CHECK(dev.wakes == 1 && dev.resets == 1 && dev.input_reads <= 2 && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!dev.sleeps);

    name = "mouse, then a keyboard, stopped";   /* and a stop comes over that second read */
    stop_after = 1;
    scan(name, rd_mouse, sizeof(rd_mouse), CHANGES);
    stop_after = 0;
    CHECK(dev.wakes == 1 && dev.resets == 1 && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!dev.sleeps);

    name = "mouse, then a keyboard, bus busy";  /* that second read waits, and no SLEEP comes */
    busy_next = 5;
    scan(name, rd_mouse, sizeof(rd_mouse), CHANGES);
    busy_next = 0;
    CHECK(dev.wakes == 1 && dev.resets == 1 && !dev.sleeps);
    hid_i2c_stop();
    CHECK(!dev.sleeps);

    name = "mouse, then a pad";
    rd_after = rd_pad;
    rd_after_len = sizeof(rd_pad);
    memset(padded, 0, sizeof(padded));  /* the length the device names is the same */
    memcpy(padded, rd_mouse, sizeof(rd_mouse));
    scan(name, padded, sizeof(padded), CHANGES);
    CHECK(dev.resets == 1 && dev.other_writes >= 1 && dev.input_reads > 10);
    hid_i2c_stop();
    CHECK(dev.sleeps == 1);

    name = "pad";
    scan(name, rd_pad, sizeof(rd_pad), ANSWERS);
    CHECK(dev.wakes == 1 && dev.resets == 1 && dev.other_writes >= 1 && dev.input_reads > 10 && !dev.sleeps);
    hid_i2c_stop();
    CHECK(dev.sleeps == 1);

    name = "pad, not known, refuses";   /* found to be a pad, then a write fails: ours, asleep */
    scan(name, rd_pad, sizeof(rd_pad), PAD_REFUSES);
    CHECK(dev.wakes >= 1 && dev.sleeps == dev.wakes);
    hid_i2c_stop();

    name = "mouse, not known, no memory";       /* one allocation that fails delays it, no more */
    for (i = 1; i < 12; i++) {
        fail_alloc = i;
        scan(name, rd_mouse, sizeof(rd_mouse), NO_REPORT_DESC);
        CHECK(dev.wakes <= 2 && dev.resets == dev.wakes);
        CHECK(dev.input_reads > 10);
        fail_alloc = 0;
        hid_i2c_stop();
    }

    /* the same address on another path of the same controller is another device */
    name = "keyboard, another path";
    scan(name, rd_keys, sizeof(rd_keys), NO_REPORT_DESC);
    hid_i2c_stop();
    next_owner -= 8;
    bus_path = "\\_SB.I2C1";
    scan(name, rd_mouse, sizeof(rd_mouse), ANSWERS);
    CHECK(dev.resets == 1 && dev.input_reads > 10);
    hid_i2c_stop();
    bus_path = "\\_SB.I2C0";

}

static void letters(void)
{
    /* a pointer or a pad with keys beside it: letters decide */
    ALONE(beside("pointer and letters", rd_mouse, sizeof(rd_mouse), rd_letters, sizeof(rd_letters), 0, 1));
    ALONE(beside("pointer and letter bits", rd_mouse, sizeof(rd_mouse), rd_letter_bits, sizeof(rd_letter_bits), 0, 0));
    ALONE(beside("pointer and one letter", rd_mouse, sizeof(rd_mouse), rd_one_letter, sizeof(rd_one_letter), 0, 0));
    ALONE(beside("pad and letters", rd_pad, sizeof(rd_pad), rd_letters, sizeof(rd_letters), 0, 1));
    ALONE(beside("pointer, cut short", rd_mouse, sizeof(rd_mouse), rd_broken, sizeof(rd_broken), 0, 0));
    ALONE(beside("pointer, many reports", rd_mouse, sizeof(rd_mouse), rd_many, sizeof(rd_many), 0, 0));
    ALONE(beside("pointer, long list", rd_mouse, sizeof(rd_mouse), rd_long_list, sizeof(rd_long_list), 0, 0));
    ALONE(beside("pointer and numbers", rd_mouse, sizeof(rd_mouse), rd_numbers, sizeof(rd_numbers), 1, 0));
    ALONE(beside("pad and numbers", rd_pad, sizeof(rd_pad), rd_numbers, sizeof(rd_numbers), 1, 0));
    ALONE(beside("pointer and F keys", rd_mouse, sizeof(rd_mouse), rd_f_row, sizeof(rd_f_row), 1, 0));
    ALONE(beside("pointer and media keys", rd_mouse, sizeof(rd_mouse), rd_media, sizeof(rd_media), 1, 0));

}

static void remembered(void)
{
    const char *name;
    int i, fired;

    /* out of memory at any place: whole or not at all, and never powered for nothing */
    name = "pad, no memory";
    fired = 0;
    for (i = 1; i < 12; i++) {
        fail_alloc = i;
        scan(name, rd_pad, sizeof(rd_pad), ANSWERS);
        if (!fail_alloc) fired++;
        CHECK(dev.wakes == dev.resets);
        CHECK(!dev.sleeps && dev.wakes == 1 && dev.input_reads > 10);
        fail_alloc = 0;
        hid_i2c_stop();
    }

    CHECK(fired == 3);                  /* that many are made, and each has failed once */

    /* known as a keyboard once, and not to be read after a stop: still left */
    name = "keyboard, then not known";
    scan(name, rd_keys, sizeof(rd_keys), ANSWERS);
    untouched(name);
    hid_i2c_stop();
    next_owner -= 8;
    scan(name, rd_keys, sizeof(rd_keys), NO_REPORT_DESC);
    untouched(name);
    hid_i2c_stop();

    /* asked once and nothing for this driver: no try after a stop, when it does not answer */
    name = "number block, then not known";
    scan(name, rd_numbers, sizeof(rd_numbers), ANSWERS);
    untouched(name);
    hid_i2c_stop();
    next_owner -= 8;
    scan(name, rd_numbers, sizeof(rd_numbers), NO_REPORT_DESC);
    untouched(name);
    hid_i2c_stop();

    /* more devices than are remembered: a pad that sleeps still gets its try */
    name = "pad, many left before it";
    for (i = 0; i < 20; i++) {
        scan(name, rd_keys, sizeof(rd_keys), ANSWERS);
        hid_i2c_stop();
    }
    scan(name, rd_pad, sizeof(rd_pad), NO_REPORT_DESC);
    CHECK(dev.wakes == 1 && dev.resets == 1 && dev.input_reads > 10);
    hid_i2c_stop();

    /* one try for the unknown, also after the client's next start */
    name = "keyboard, not known twice";
    scan(name, rd_keys, sizeof(rd_keys), NO_REPORT_DESC);
    CHECK(dev.wakes == 1 && dev.resets == 1 && !dev.sleeps);
    hid_i2c_stop();
    next_owner -= 8;
    scan(name, rd_keys, sizeof(rd_keys), NO_REPORT_DESC);
    untouched(name);
    CHECK(!dev.desc_reads && !dev.report_reads);
    hid_i2c_stop();
}

static void run(const char *name, const u8 *rd, int len, int how, int taken)
{
    scan(name, rd, len, how);
    CHECK(dev.desc_reads >= 1 && dev.report_reads >= 1);
    if (taken) {
        CHECK(dev.resets == 1 && dev.power && dev.input_reads > 10);
    } else if (how == ANSWERS || how == BUSY_ONCE || how == REFUSED_TWICE || how == BLANK_ONCE) {
        CHECK(!dev.resets && !dev.wakes && !dev.input_reads && !dev.other_writes);
        CHECK(dev.desc_reads + dev.report_reads <= (how == ANSWERS ? 2 : 4));
    } else {
        CHECK(dev.resets == 1 && dev.power && dev.input_reads <= 2);
    }
    CHECK(!dev.sleeps);
    hid_i2c_stop();
    CHECK(dev.sleeps == (taken ? 1 : 0));       /* what was taken is put to sleep, nothing else */
    printf("%-22s wake %d reset %d sleep %d input %d descriptors %d+%d\n", name, dev.wakes, dev.resets,
           dev.sleeps, dev.input_reads, dev.desc_reads, dev.report_reads);
}

int main(void)
{
    int i;

    ALONE(run("keyboard", rd_keys, sizeof(rd_keys), ANSWERS, 0));
    ALONE(run("keyboard, bus busy", rd_keys, sizeof(rd_keys), BUSY_ONCE, 0));
    ALONE(run("keyboard, two refusals", rd_keys, sizeof(rd_keys), REFUSED_TWICE, 0));
    ALONE(run("keyboard, blank once", rd_keys, sizeof(rd_keys), BLANK_ONCE, 0));
    ALONE(run("keyboard, not known", rd_keys, sizeof(rd_keys), NO_REPORT_DESC, 0));
    ALONE(run("mouse", rd_mouse, sizeof(rd_mouse), ANSWERS, 1));
    ALONE(run("mouse, bus busy", rd_mouse, sizeof(rd_mouse), BUSY_ONCE, 1));
    ALONE(run("mouse, not known", rd_mouse, sizeof(rd_mouse), NO_REPORT_DESC, 1));
    ALONE(run("mouse, empty at first", rd_mouse, sizeof(rd_mouse), ZERO_REPORT_DESC, 1));
    for (i = 1; i < 12; i++) ALONE(short_of_memory(i));
    ALONE(edges());
    ALONE(letters());
    ALONE(remembered());
    puts(failed ? "askfirst: FAILED" : "askfirst: passed");
    return failed;
}
