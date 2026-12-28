/* i2ctest.c - host harness: i2c.c (HID over I2C) with an ACPI device (descriptor register from
   _DSM, active-low GpioInt), a precision touchpad and a touch screen behind i2c_xfer. */
#include "tp.h"
#include <stdarg.h>

static char last_log[160];
static int log_calls;
#undef kprintf
static void kprintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(last_log, sizeof(last_log), format, args);
    va_end(args);
    log_calls++;
    if (verbose) fputs(last_log, stdout);
}
#include "i2c/9x/acpi_hidi2c.h"
struct i2cbus { int id; };
static struct i2cbus bus0;
static int use_gpio = 1, gpio_reads;
#define TEST_OWNER (21UL << 3)
static int acpi_count = 1, acpi_partial;
static int missing_controller_index = -1;
static const char missing_controller[] = "\\_SB.PCI0.I2C2";
static int acpi_hid_i2c(struct acpi_hidi2c *o, int max)
{
    int i, count = acpi_count < max ? acpi_count : max;
    if (!count) return 0;
    memset(o, 0, sizeof(*o));
    strcpy(o->seg, "TPD0"); strcpy(o->bus, "\\_SB.PCI0.I2C1");
    o->addr[0] = 0x15; o->addr[1] = 0x2C; o->naddr = 2;
    o->nresource = 2;
    o->resource[0].addr = o->addr[0];
    o->resource[1].addr = o->addr[1];
    strcpy(o->resource[0].path, o->bus);
    strcpy(o->resource[1].path, o->bus);
    o->descreg = 0x20;
    if (use_gpio) { strcpy(o->gctl, "\\_SB.GPI0"); o->gpin = 53; o->gflags = 0x02; }
    for (i = 1; i < count; i++) o[i] = *o;
    if (missing_controller_index >= 0 && missing_controller_index < count) {
        struct acpi_hidi2c *missing = o + missing_controller_index;
        strcpy(missing->bus, missing_controller);
        for (i = 0; i < missing->nresource; i++)
            strcpy(missing->resource[i].path, missing_controller);
    }
    return count;
}
#define I2C_USUAL_ADDRESSES { 0x15, 0x2C, 0x20, 0x10, 0x14, 0x24, 0x38, 0x4B, 0x5D }
#define I2C_XFER_BUSY (-3)
#define I2C_OWN_NONE    0x10000UL
#define I2C_OWN_UNKNOWN 0x10001UL
#define I2C_OWN_ALL     0x10002UL
/* acpi_partial: the platform's tables-not-fully-read entry (no name, incomplete) */
int acpi_hid_i2c_owner(struct acpi_hidi2c *o, int max)
{
    if (acpi_partial && max > 0) {
        memset(o, 0, sizeof(*o));
        o->incomplete = 1;
        return 1;
    }
    return acpi_hid_i2c(o, max);
}
void i2c_bus_mode(u32 owner) { (void)owner; }
static u32 resolved_owner = TEST_OWNER;
void i2c_resolve(const char *p, u32 *owner) { (void)p; *owner = resolved_owner; }
u32 i2c_bus_owner(struct i2cbus *b) { (void)b; return TEST_OWNER; }
void i2c_bus_off_one(u32 owner, int hw) { (void)owner; (void)hw; }
static int abs_n, abs_x, abs_y;
static u8 key_log[32];
static int key_n, touch_enable = -1, touch_rotate;
static void plat_mouse_abs(int x, int y, int dz, int dw, int b)
{
    abs_n++;
    abs_x = x;
    abs_y = y;
    plat_mouse(0, 0, dz, dw, b);
}

static void plat_key(const u8 *key, int n)
{
    CHECK(key_n + n <= (int)sizeof(key_log), "key log full");
    if (key_n + n > (int)sizeof(key_log)) return;
    memcpy(key_log + key_n, key, n);
    key_n += n;
}

long vxd_touch_config(const char *name, long dflt, int *found)
{
    *found = 1;
    if (!strcmp(name, "TouchEnable") && touch_enable >= 0) return touch_enable;
    if (!strcmp(name, "TouchRotation")) return touch_rotate;
    if (!strcmp(name, "TouchThreeFingerTap")) return 5;     /* Windows+D */
    CHECK(strcmp(name, "TouchFeedback") && strcmp(name, "TouchNative"),
          "read agent/native setting %s", name);
    *found = 0;
    return dflt;
}

static int acpi_open_fails;
static struct i2cbus *i2c_bus_get(const char *p)
{
    if (acpi_open_fails || !strcmp(p, missing_controller)) return NULL;
    return &bus0;
}
static int pci_open_fails;
static struct i2cbus *i2c_bus_pci(struct pcidev *p) { (void)p; return pci_open_fails ? NULL : &bus0; }
/* the platform rule (dwi2c.c i2c_pci_class): class 0C80h, or Intel 1180h with a listed id (here 31AC) */
static int i2c_pci_class(const struct pcidev *p)
{
    if (p->sub != 0x80) return 0;
    return p->cls == 0x0C || (p->cls == 0x11 && p->vendor == 0x8086 && p->device == 0x31AC);
}
static void i2c_bus_off(int hw) { (void)hw; }

#include "ptp.c"
#include "hidmouse.c"

/* ---------------------------------------------------------------- device model at 2Ch */
static u8 rd[1024]; static int rdlen;
static u8 q[64][40]; static int qlen[64], qh, qt;
static int irq, mode, reads, empty_reads, reset_pending, no_mode;
static int power_fails;
static int held_fallback, held_xfers, free_xfers;
static int busy_mode, screen, reject_mode, unnumbered, mode_attempts, drop_reset, checks, touch_first;
static int read_fails, busy_led, led_writes, led_value, idle_ff;
static u8 leds_now;
u8 plat_kbd_leds(void) { return leds_now; }
static int kbd_bound;
int plat_key_admit(const u8 *sc, int n) { plat_key(sc, n); return 1; }
void plat_kbd_bound(int delta) { kbd_bound += delta; }

#undef CHECK
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* HID Usage Tables, Digitizers: parallel finger slots and Device Mode. */
#define FINGER_DESC \
    0x05, 0x0d, 0x09, 0x22, 0xa1, 0x02, \
    0x15, 0, 0x25, 1, 0x75, 1, 0x95, 1, 0x09, 0x42, 0x81, 2, \
    0x09, 0x47, 0x81, 2, 0x95, 6, 0x81, 3, \
    0x09, 0x51, 0x75, 8, 0x95, 1, 0x25, 15, 0x81, 2, \
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x26, 0xff, 0x7f, 0x75, 16, 0x95, 2, 0x81, 2, 0xc0

static const u8 screen_desc[] = {
    0x05, 0x0d, 0x09, 4, 0xa1, 1, 0x85, 1,
    FINGER_DESC, FINGER_DESC, FINGER_DESC,
    0x05, 0x0d, 0x09, 0x54, 0x15, 0, 0x25, 3, 0x75, 8, 0x95, 1, 0x81, 2, 0xc0
};

static const u8 screen_mode_desc[] = {
    0x05, 0x0d, 0x09, 0x0e, 0xa1, 1, 0x85, 36,
    0x09, 0x52, 0x15, 0, 0x25, 2, 0x75, 8, 0x95, 1, 0xb1, 2, 0xc0
};

static const u8 mouse_desc[] = {
    0x05, 1, 0x09, 2, 0xa1, 1, 0x85, 5, 0x09, 1, 0xa1, 0,
    0x05, 9, 0x19, 1, 0x29, 1, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 1, 0x81, 2,
    0x95, 7, 0x81, 3, 0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f,
    0x75, 8, 0x95, 2, 0x81, 6, 0xc0, 0xc0
};

static void queue(const u8 *payload, int len)
{
    q[qh][0] = (u8)(len + 2);
    q[qh][1] = 0;
    memcpy(q[qh] + 2, payload, len);
    qlen[qh] = len + 2;
    qh = (qh + 1) & 63;
    irq = 1;
}
static FILE *rep; static u32 t0;

static void feed(void)
{
    u8 h[5];
    long pos;
    u32 t;
    if (!rep || mode != 3) return;
    for (;;) {
        pos = ftell(rep);
        if (fread(h, 1, 5, rep) != 5) return;
        memcpy(&t, h, 4);
        if (now_us / 1000 < t0 + t) { fseek(rep, pos, SEEK_SET); return; }
        if (h[4] > sizeof(q[0]) - 2 || fread(q[qh] + 2, 1, h[4], rep) != h[4]) return;
        q[qh][0] = (u8)(h[4] + 2); q[qh][1] = 0; qlen[qh] = h[4] + 2;
        qh = (qh + 1) & 63;
        irq = 1;
    }
}

static int i2c_xfer(struct i2cbus *b, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    (void)b;
    now_us += 50 + 25 * (wn + rn);
    if (held_fallback) {
        if (addr == 0x15) held_xfers++;
        if (addr == 0x2C) free_xfers++;
    }
    if (addr != 0x2C) return -1;
    if (wn == 2 && rn) {
        int reg = w[0] | (w[1] << 8);
        if (reg == 0x20 || (reg == 0x01 && !acpi_count)) {      /* no ACPI hint: the first register tried */
            u16 v[15] = { 30, 0x100, 0, 0x21, 0x23, 40, 0x25, 0, 0x22, 0x24, 0x06CB, 0x1234, 1, 0, 0 };
            v[2] = (u16)rdlen;
            memcpy(r, v, rn < 30 ? rn : 30);
            return 0;
        }
        if (reg == 0x21) { memcpy(r, rd, rn); return 0; }
        return -1;
    }
    if (wn >= 4 && w[0] == 0x22) {                          /* command register */
        int op = w[3] & 15;
        if (op == 8 && power_fails) return -1;
        if (op == 3 && (w[2] >> 4) == 2) {                  /* SET_REPORT, output */
            if (busy_led) return I2C_XFER_BUSY;
            led_writes++;
            led_value = w[wn - 1];
            return 0;
        }
        if (op == 1 && !drop_reset) irq = reset_pending = 1;
        if (screen && op == 3) {
            static const u8 numbered_cmd[] = { 0x22, 0, 0x3f, 3, 36, 0x24, 0, 4, 0, 36, 2 };
            static const u8 unnumbered_cmd[] = { 0x22, 0, 0x30, 3, 0x24, 0, 3, 0, 2 };
            const u8 *expected = unnumbered ? unnumbered_cmd : numbered_cmd;
            int size = unnumbered ? sizeof(unnumbered_cmd) : sizeof(numbered_cmd);
            mode_attempts++;
            if (busy_mode) return I2C_XFER_BUSY;
            if (wn != size || memcmp(w, expected, size) || reject_mode) return -1;
            mode = 2;
            return 0;
        }
        if (op == 3 && wn >= 10 && w[2] == 0x33 && w[9] == 3) { mode = 3; t0 = now_us / 1000 + 50; rep = fopen("rep.bin", "rb"); }
        return 0;
    }
    if (!wn && rn) {                                        /* input register */
        reads++;
        if (read_fails) return -1;
        feed();
        memset(r, 0, rn);
        if (reset_pending) {
            reset_pending = 0;
        } else if (qt != qh) {
            memcpy(r, q[qt], qlen[qt] < rn ? qlen[qt] : rn);
            qt = (qt + 1) & 63;
        } else {
            empty_reads++;
            if (idle_ff) r[0] = r[1] = 0xff;
        }
        irq = qt != qh;
        return 0;
    }
    return -1;
}

static int gpio_get(const char *c, u16 pin)
{
    (void)c; (void)pin;
    gpio_reads++;
    feed();
    return irq ? 0 : 1;                                     /* active low */
}

static int gpio_set(const char *c, u16 pin, int v) { (void)c; (void)pin; (void)v; return 0; }

/* The shared stub has no targets, so substitute one for the fallback fixture. */
#define i2cif_address_held i2cif_stub_address_held
#include "i2cif_stub.h"
#undef i2cif_address_held

int i2cif_address_held(u32 owner, u32 key, u8 address)
{
    return held_fallback && owner == TEST_OWNER && key == TEST_OWNER && address == 0x15;
}
#ifndef I2C_TEST_SOURCE
#define I2C_TEST_SOURCE "i2c.c"
#endif
#include I2C_TEST_SOURCE

static void run(u32 ms)
{
    u32 end = now_us + ms * 1000;
    while (now_us < end) { now_us += 1000; i2c_poll(); }
}

static int start_screen(int want_unnumbered)
{
    static struct pcidev pci;
    int i = 0, n;
    u8 desc[sizeof(screen_desc) + sizeof(screen_mode_desc)];
    pci.dev = 21;
    screen = 1;
    unnumbered = want_unnumbered;
    rdlen = 0;
    if (!unnumbered && !touch_first) {
        memcpy(rd, mouse_desc, sizeof(mouse_desc));
        rdlen = sizeof(mouse_desc);
    }
    memcpy(desc, screen_desc, sizeof(screen_desc));
    n = sizeof(screen_desc);
    if (!no_mode) {
        memcpy(desc + n, screen_mode_desc, sizeof(screen_mode_desc));
        n += sizeof(screen_mode_desc);
    }
    while (i < n) {
        int len = desc[i] & 3;
        if (len == 3) len = 4;
        len++;
        if (!unnumbered || desc[i] != 0x85) {
            memcpy(rd + rdlen, desc + i, len);
            rdlen += len;
        }
        i += len;
    }
    if (!unnumbered && touch_first == 1) {
        memcpy(rd + rdlen, mouse_desc, sizeof(mouse_desc));
        rdlen += sizeof(mouse_desc);
    }
    mode = mode_attempts = abs_n = key_n = 0;
    ev_reset();
    return i2c_start_owner(&pci, 1, TEST_OWNER);
}

static void contacts(int n, int x, int y, int spacing)
{
    u8 report[20] = { 1 };
    int i;
    report[19] = (u8)n;
    for (i = 0; i < n; i++, x += spacing) {
        u8 *p = report + 1 + 6 * i;
        p[0] = 3;
        p[1] = (u8)i;
        p[2] = (u8)x;
        p[3] = (u8)(x >> 8);
        p[4] = (u8)y;
        p[5] = (u8)(y >> 8);
    }
    queue(report + unnumbered, sizeof(report) - unnumbered);
    i2c_poll();
}

static void tap(void)
{
    contacts(1, 12000, 23000, 0);
    run(60);
    contacts(0, 0, 0, 0);
}

/* A keyboard with a report ID, six array keys and an LED output report. */
static const u8 kbd_desc[] = {
    0x05, 0x01, 0x09, 0x06, 0xa1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xe0, 0x29, 0xe7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x03,
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x91, 0x03,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x26, 0xff, 0x00, 0x05, 0x07, 0x19, 0x00, 0x2a, 0xff, 0x00,
    0x81, 0x00, 0xc0
};

static int start_keyboard(void)
{
    static struct pcidev pci;
    pci.dev = 21;
    screen = 0;
    memcpy(rd, kbd_desc, sizeof(kbd_desc));
    rdlen = sizeof(kbd_desc);
    key_n = led_writes = 0;
    led_value = -1;
    leds_now = 0;
    qh = qt = irq = 0;
    return i2c_start_owner(&pci, 1, TEST_OWNER);
}

static void keys(u8 mods, u8 first, u8 second)
{
    u8 report[9] = { 1 };
    report[1] = mods;
    report[3] = first;
    report[4] = second;
    queue(report, sizeof(report));
    i2c_poll();
}

static int sent(const char *bytes, int n)
{
    int same = key_n == n && !memcmp(key_log, bytes, n);
    key_n = 0;
    return same;
}

#define SENT(s) sent(s, (int)sizeof(s) - 1)

/* A poll that comes late: the tick follows the waiting reports, so a release
   that waits sends no repeat, and a key still held repeats once, not once for
   every period that passed. */
static void test_keyboard_stall(void)
{
    int i, n;

    keys(0, 0x04, 0);
    CHECK(SENT("\x1e"), "stall: a make");
    now_us += 600000;
    keys(0, 0, 0);
    CHECK(SENT("\x9e"), "a release that waited through a stall: no repeat");

    keys(0, 0x04, 0);
    key_n = 0;
    now_us += 5000000;
    run(1);
    CHECK(SENT("\x1e"), "a held key after a stall: one repeat");
    run(20);
    CHECK(!key_n, "and no burst after it");
    run(1000);
    CHECK(key_n >= 25 && key_n <= 32, "then the set rate (%d)", key_n);
    keys(0, 0, 0);
    key_n = 0;

    keys(0, 0x04, 0);
    key_n = 0;
    run(480);
    CHECK(!key_n, "held: nothing before 500 ms");
    run(60);
    CHECK(key_n == 1 || key_n == 2, "held: repeats at 500 ms (%d)", key_n);
    keys(0, 0, 0);
    key_n = 0;

    /* More reports wait than one pass reads: no tick while the line says so. */
    keys(0, 0x04, 0);
    key_n = 0;
    now_us += 600000;
    for (i = 0; i < 5; i++) {
        u8 report[9] = { 1 };
        report[1] = i < 4 ? (u8)(1 << i) : 0;
        report[3] = i < 4 ? 0x04 : 0;
        queue(report, sizeof(report));
    }
    run(100);
    for (i = n = 0; i < key_n; i++) n += key_log[i] == 0x1e;
    CHECK(!n && key_n, "five reports after a stall: no repeat of the released key (%d)", n);
    key_n = 0;
}

/* Without an interrupt line only an empty read shows that nothing waits. */
static void test_keyboard_polled(void)
{
    int i, n;

    CHECK(start_keyboard() == 1, "start a polled keyboard");
    devs[0].gctl[0] = 0;                   /* no usable interrupt line */
    run(50);
    keys(0, 0x04, 0);
    run(20);                                /* the next poll that is due */
    CHECK(SENT("\x1e"), "polled: a make");
    now_us += 600000;
    for (i = 0; i < 9; i++) {
        u8 report[9] = { 1 };
        report[1] = i < 8 ? (u8)(1 << i) : 0;
        report[3] = i < 8 ? 0x04 : 0;
        queue(report, sizeof(report));
    }
    run(200);
    for (i = n = 0; i < key_n; i++) n += key_log[i] == 0x1e;
    CHECK(!n && key_n, "polled: nine reports after a stall: no repeat of the released key (%d)", n);
    key_n = 0;

    /* A report that cannot be used is not the "no report" answer. */
    keys(0, 0x04, 0);
    run(20);
    key_n = 0;
    now_us += 600000;
    {
        u8 report[9] = { 1 };
        queue(report, 0);
        queue(report, sizeof(report));
    }
    run(200);
    for (i = n = 0; i < key_n; i++) n += key_log[i] == 0x1e;
    CHECK(!n && key_n, "polled: an unusable report before the release: no repeat (%d)", n);
    key_n = 0;
    keys(0, 0x05, 0);
    key_n = 0;
    run(1000);
    CHECK(key_n >= 10, "polled: a held key repeats over empty reads (%d)", key_n);
    /* Other reports from the same device wait ahead of a release: no repeat
       until an empty one. */
    keys(0, 0, 0);
    keys(0, 0x06, 0);
    run(20);
    key_n = 0;
    for (i = 0; i < 80; i++) {
        u8 other[3] = { 9 };
        for (n = 0; n < 4; n++) queue(other, sizeof(other));     /* one pass reads four */
        now_us += 10000;
        i2c_poll();
    }
    CHECK(!key_n, "polled: no repeat while reports stream (%d)", key_n);
    run(700);
    CHECK(key_n >= 5, "polled: the held key repeats once they stop (%d)", key_n);
    keys(0, 0, 0);

    keys(0, 0, 0);
    i2c_stop_owner(TEST_OWNER, 0);
    key_n = 0;
}

static void test_keyboard(void)
{
    int i;

    CHECK(start_keyboard() == 1, "start a keyboard");
    CHECK(devs[0].kbd && !devs[0].mouse && !devs[0].ptp && !devs[0].touch, "keyboard only");
    run(50);
    CHECK(led_writes == 1 && led_value == 0 && !key_n, "the lights are set once at the start");
    keys(0x02, 0, 0);
    CHECK(SENT("\x2a"), "Shift make");
    keys(0x02, 0x04, 0);
    CHECK(SENT("\x1e"), "a make");
    run(450);
    CHECK(!key_n, "no repeat before the delay");
    run(120);
    CHECK(key_n >= 2 && key_log[0] == 0x1e && key_log[key_n - 1] == 0x1e, "the held key repeats");
    keys(0, 0, 0);
    CHECK(key_n >= 2 && key_log[key_n - 2] == 0x9e && key_log[key_n - 1] == 0xaa, "breaks");
    key_n = 0;
    run(700);
    CHECK(!key_n, "nothing repeats after the release");
    /* Polled devices answer FFFFh when they have nothing: the key stays held. */
    idle_ff = 1;
    keys(0, 0x08, 0);
    key_n = 0;
    for (i = 0; i < 40; i++) {
        irq = 1;
        run(20);
    }
    CHECK(key_n >= 3 && key_log[0] == 0x12 && key_log[key_n - 1] == 0x12,
          "a held key repeats over idle FFFFh reads (%d)", key_n);
    keys(0, 0, 0);
    CHECK(key_n && key_log[key_n - 1] == 0x92, "and is released by its report");
    key_n = 0;
    idle_ff = irq = 0;
    keys(0x01, 0x52, 0);                    /* Ctrl and Up: E0 keys keep their prefix */
    CHECK(SENT("\x1d\xe0\x48"), "E0 make");
    keys(0x05, 0x4c, 0);                    /* Ctrl, Alt and Delete */
    CHECK(SENT("\xe0\xc8\x38\xe0\x53"), "Ctrl+Alt+Del");
    keys(0, 0, 0);
    CHECK(SENT("\xe0\xd3\x9d\xb8"), "released");
    test_keyboard_stall();

    leds_now = 2;
    busy_led = 1;
    run(100);
    CHECK(led_writes == 1, "a busy bus takes no write");
    busy_led = 0;
    run(100);
    CHECK(led_writes == 2 && led_value == 2, "Caps Lock light");
    run(200);
    CHECK(led_writes == 2, "an unchanged light is not written again");

    keys(0x02, 0x04, 0);
    key_n = 0;
    CHECK(!start_reset(&devs[0]), "RESET");
    run(50);
    CHECK(SENT("\x9e\xaa"), "a finished RESET releases the held keys");

    keys(0, 0x05, 0);
    key_n = 0;
    read_fails = 1;
    irq = 1;
    for (i = 0; i < 4; i++) run(20);
    CHECK(SENT("\xb0"), "a keyboard that stops answering releases");
    run(700);
    CHECK(!key_n, "and does not repeat");
    read_fails = irq = 0;

    keys(0, 0x06, 0);
    key_n = 0;
    i2c_stop_owner(TEST_OWNER, 0);
    CHECK(!ndev && SENT("\xae"), "removal releases the held keys");

    CHECK(start_keyboard() == 1, "start again");
    keys(0x40, 0x07, 0);
    key_n = 0;
    i2c_suspend_owner(TEST_OWNER);
    CHECK(SENT("\xa0\xe0\xb8"), "suspend releases the held keys");
    key_n = 0;
    run(700);
    CHECK(!key_n, "and nothing repeats afterwards");
    i2c_stop_owner(TEST_OWNER, 0);
    key_n = 0;
    CHECK(start_keyboard() == 1, "start after the suspend");
    CHECK(kbd_bound == 1, "one keyboard bound");
    run(700);
    CHECK(!key_n, "no key is held after the resume");
    i2c_stop_owner(TEST_OWNER, 0);
    CHECK(!kbd_bound, "no keyboard counted after removal");
    test_keyboard_polled();
}

static void test_screen(void)
{
    static const u8 mouse[] = { 5, 1, 7, 9 };
    static const u8 combo[] = { 0xe0, 0x5b, 0x20, 0xa0, 0xe0, 0xdb };
    int previous_reads, wired;

    CHECK(start_screen(0) == 1, "start multitouch device");
    CHECK(mode_attempts == 1 && mode == 2, "numbered Device Mode SET_REPORT");
    CHECK(devs[0].touch && !devs[0].ptp, "touch host owns the screen");
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(!ev_n && mode_attempts == 2 && devs[0].touch,
          "a mouse collection report in touch mode is dropped and the mode sent again once");
    tap();
    CHECK(ev_btn == 1 && ev_clicks[0] == 1 && abs_n == ev_n && abs_n == 2 &&
          abs_x == 24000 && abs_y == 46000, "tap down at absolute coordinates");
    previous_reads = reads;
    run(80);
    CHECK(abs_n == 3 && !ev_btn && reads == previous_reads, "tick releases tap with IRQ idle");

    contacts(2, 12000, 17000, 2000);
    contacts(2, 14600, 18300, 2000);
    contacts(0, 0, 0, 0);
    CHECK(ev_dz == 1 && ev_dw == -2, "vertical wheel and horizontal pan detents");

    contacts(3, 12000, 17000, 2000);
    contacts(0, 0, 0, 0);
    run(200);
    CHECK(key_n == (int)sizeof(combo) && !memcmp(key_log, combo, sizeof(combo)),
          "VKD set-1 make/break sequence with E0");

    tap();
    CHECK(ev_btn == 1, "button held before removal");
    i2c_stop_owner(TEST_OWNER, 0);
    CHECK(!ndev && !ev_btn && abs_n == ev_n && !button_slots[0], "removal releases absolute buttons");

    /* A busy bus on the mode resend: the mouse report is dropped and the next one tries again. */
    CHECK(start_screen(0) == 1 && mode_attempts == 1, "start for the busy resend case");
    busy_mode = 1;
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(!ev_n && mode_attempts == 2 && devs[0].touch && !devs[0].touch_mode_resent,
          "busy resend keeps the touch host and does not count as sent");
    busy_mode = 0;
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(!ev_n && mode_attempts == 3 && devs[0].touch && devs[0].touch_mode_resent && mode == 2,
          "the next mouse report sends the mode again");
    i2c_stop_owner(TEST_OWNER, 0);

    CHECK(start_screen(0) == 1 && mode_attempts == 1, "start again for the mode loss case");
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(!ev_n && mode_attempts == 2 && devs[0].touch, "first mouse report: mode sent again");
    queue(mouse, sizeof(mouse));
    i2c_poll();
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(devs[0].touch && !ev_n && mode_attempts == 2, "mouse reports within the grace period are dropped");
    run(250);
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(!devs[0].touch && ev_n == 1 && mode_attempts == 2,
          "mouse reports after the grace period: touch dropped, the mouse path delivers it");
    i2c_stop_owner(TEST_OWNER, 0);

    /* a Touch Screen collection ahead of the Mouse: its contact reports are not mode loss */
    touch_first = 1;
    CHECK(start_screen(0) == 1 && mode_attempts == 1 && devs[0].touch, "start with the touch collection first");
    contacts(1, 12000, 23000, 0);
    contacts(0, 0, 0, 0);
    CHECK(devs[0].touch && mode_attempts == 1, "contact reports keep flowing, no mode write");
    ev_reset();
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(!ev_n && mode_attempts == 2 && devs[0].touch,
          "touch screen first, mouse second: a mouse report is mode loss (%d %d %d)", ev_n, mode_attempts, devs[0].touch);
    run(250);
    abs_n = 0;
    ev_reset();
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(!devs[0].touch && ev_n == 1, "touch screen first: mouse report delivered after the grace period");
    CHECK(ev_dx == 7 && ev_dy == 9 && ev_btn == 1 && !abs_n, "fallback uses the mouse collection fields");
    i2c_stop_owner(TEST_OWNER, 0);
    touch_first = 2;                            /* numbered touch-only descriptor */
    CHECK(start_screen(0) == 1 && mode_attempts == 1 && devs[0].touch, "start a numbered touch-only device");
    contacts(1, 12000, 23000, 0);
    contacts(0, 0, 0, 0);
    CHECK(devs[0].touch && mode_attempts == 1, "numbered touch-only: contact reports are not mode loss");
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(devs[0].touch && mode_attempts == 1, "touch-only: a report with the mouse id is not mode loss");
    i2c_stop_owner(TEST_OWNER, 0);
    touch_first = 0;

    touch_rotate = 90;
    CHECK(start_screen(1) == 1 && mode == 2, "unnumbered Device Mode SET_REPORT");
    tap();
    CHECK(ev_btn == 1 && abs_x == 65535 - 46000 && abs_y == 24000, "registry rotation applied");
    i2c_shutdown();
    CHECK(!ndev && !ev_btn, "shutdown releases buttons");
    touch_rotate = 0;

    touch_first = 1;
    reject_mode = 1;
    CHECK(start_screen(0) == 1 && mode_attempts == 1 && !mode, "mode switch failure");
    CHECK(!devs[0].touch && devs[0].mouse, "failed mode switch falls back to mouse");
    queue(mouse, sizeof(mouse));
    i2c_poll();
    CHECK(ev_dx == 7 && ev_dy == 9 && ev_btn == 1 && !abs_n, "fallback delivers mouse report");
    i2c_shutdown();
    reject_mode = 0;

    /* A busy bus took no part of the mode write: no fallback, the owner start is retried. */
    touch_first = 1;
    busy_mode = 1;
    CHECK(start_screen(0) < 0 && !ndev && mode_attempts == 1 && !mode, "busy mode write: the start is retried");
    busy_mode = 0;
    i2c_shutdown();
    CHECK(start_screen(0) == 1 && devs[0].touch && mode == 2, "retried start switches the mode");
    busy_mode = 1;
    mode = 0;
    CHECK(!start_reset(&devs[0]), "host issues RESET before a busy mode write");
    devs[0].last = plat_ms() - 1000;
    i2c_poll();
    CHECK(devs[0].touch && devs[0].touch_mode_due && !mode, "busy mode write after RESET keeps the host");
    busy_mode = 0;
    devs[0].last = plat_ms() - 1000;
    i2c_poll();
    CHECK(devs[0].touch && !devs[0].touch_mode_due && mode == 2, "the pending mode write is sent when the bus is free");
    i2c_shutdown();
    touch_first = 0;

    for (wired = 0; wired <= 1; wired++) {
        use_gpio = wired;
        CHECK(start_screen(0) == 1 && mode == 2 && !devs[0].reset_pending &&
              !!devs[0].gctl[0] == wired,
              "start consumes the host reset on either transport path");
        /* Polling needs a separate pass for each queued frame. */
        contacts(1, 12000, 23000, 0);
        run(60);
        contacts(0, 0, 0, 0);
        if (!wired) run(9);
        CHECK(ev_btn == 1, "tap holds the button before the empty read");
        previous_reads = empty_reads;
        devs[0].last = plat_ms() - (wired ? 1000 : 8);
        i2c_poll();
        CHECK(empty_reads == previous_reads + 1 && ev_btn == 1 && mode_attempts == 1,
              "zero length leaves the held tap and mode alone");
        if (wired) {
            irq = 1;
            i2c_poll();
            CHECK(empty_reads == previous_reads + 2 && ev_btn == 1 && mode_attempts == 1,
                  "asserted line with zero length leaves the held tap and mode alone");
        }

        CHECK(!start_reset(&devs[0]), "host issues RESET");
        mode = 0;
        if (!wired) devs[0].last = plat_ms() - 8;
        i2c_poll();
        CHECK(!ev_btn && devs[0].touch && mode_attempts == 2 && mode == 2 && !devs[0].reset_pending,
              "reset releases buttons and restores Device Mode once");

        drop_reset = 1;
        CHECK(!start_reset(&devs[0]), "host issues RESET with missing completion");
        drop_reset = 0;
        mdelay(1001);
        if (wired) irq = 1;
        i2c_poll();
        CHECK(devs[0].touch && mode_attempts == 2 && !devs[0].reset_pending,
              "zero length after timeout leaves the host and mode alone");

        reject_mode = 1;
        mode = 0;
        CHECK(!start_reset(&devs[0]), "host issues RESET before mode failure");
        if (!wired) devs[0].last = plat_ms() - 8;
        i2c_poll();
        CHECK(!ev_btn && !devs[0].touch && mode_attempts == 3 && !mode,
              "failed renegotiation drops the host");
        queue(mouse, sizeof(mouse));
        if (!wired) devs[0].last = plat_ms() - 8;
        i2c_poll();
        CHECK(ev_dx == 7 && ev_dy == 9 && ev_btn == 1, "reset fallback delivers a mouse report");
        i2c_stop_owner(TEST_OWNER, 0);
        previous_reads = reads;
        irq = 1;
        i2c_poll();
        CHECK(!ndev && reads == previous_reads && mode_attempts == 3,
              "poll after removal leaves input and mode alone");
        irq = reject_mode = 0;
        i2c_shutdown();
    }
    use_gpio = 1;
    touch_first = 0;

    no_mode = 1;
    CHECK(start_screen(1) == 1 && devs[0].touch && !mode_attempts,
          "touch-only device needs no Device Mode write");
    tap();
    CHECK(ev_btn == 1, "touch-only device produces a tap");
    i2c_shutdown();
    for (touch_first = 0; touch_first <= 1; touch_first++) {
        CHECK(start_screen(0) == 1 && devs[0].mouse && !devs[0].touch && !mode_attempts,
              "mode-less mixed device uses the legacy pointer");
        queue(mouse, sizeof(mouse));
        i2c_poll();
        CHECK(ev_n == 1 && ev_dx == 7 && ev_dy == 9 && !abs_n && ev_btn == 1,
              "mode-less screen also delivers its relative mouse report");
        contacts(1, 12000, 23000, 0);
        CHECK(abs_n == 1 && abs_x == 24000 && abs_y == 46000 && ev_btn == 1,
              "mouse report preserves later absolute touch delivery");
        contacts(0, 0, 0, 0);
        queue(mouse, sizeof(mouse));
        i2c_poll();
        CHECK(ev_dx == 14 && ev_dy == 18 && abs_n == 2 && !mode_attempts,
              "relative reports still arrive after touch reports");
        i2c_shutdown();
    }
    touch_first = 0;
    no_mode = 0;

    touch_enable = 0;
    CHECK(start_screen(0) == 1 && !mode_attempts, "disabled touch skips mode switch");
    CHECK(!devs[0].touch && devs[0].mouse, "disabled touch uses mouse");
    i2c_shutdown();
}

static void test_owner_refusal(void)
{
    struct pcidev pci = { 0 };
    const char *uncertain =
        "i2c: 00:15.0: ACPI device TPD0 on \\_SB.PCI0.I2C1 has no certain owner, not started\n";
    const char *missing = "i2c: 00:15.0: PCI function not found\n";
    const char *full = "i2c: 00:15.0: ACPI device list is full, not started\n";
    const char *setup = "i2c: 00:15.0: HID device setup failed\n";
    const char *partial = "i2c: 00:15.0: ACPI tables not fully read, not started\n";
    int saved_rdlen = rdlen, before_logs;
    u32 before = now_us;
    pci.dev = 21;
    resolved_owner = I2C_OWN_UNKNOWN;
    log_calls = 0;
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1, "uncertain owner was started");
    CHECK(log_calls == 1 && !strcmp(last_log, uncertain), "uncertain owner log: %s", last_log);
    CHECK(now_us == before, "uncertain owner attempted a device probe");

    pci.fn = 1;
    pci_open_fails = 1;
    CHECK(i2c_start_owner(&pci, 1, PCI_BDF(&pci)) == -1, "unopened controller was started");
    CHECK(log_calls == 2 && !strcmp(last_log, "i2c: 00:15.1: controller does not open\n"),
          "controller open log: %s", last_log);
    CHECK(i2c_start_owner(&pci, 1, PCI_BDF(&pci)) == -1, "unopened controller retry was started");
    CHECK(log_calls == 2, "unopened controller retry was logged again");

    pci.fn = 0;
    pci_open_fails = 0;
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1, "uncertain owner retry was started");
    CHECK(log_calls == 2 && now_us == before, "uncertain owner retry logged or probed");

    CHECK(i2c_start_owner(NULL, 0, TEST_OWNER) == -1, "missing PCI function was started");
    CHECK(log_calls == 3 && !strcmp(last_log, missing), "missing PCI function log: %s", last_log);
    CHECK(i2c_start_owner(NULL, 0, TEST_OWNER) == -1 && log_calls == 3, "missing PCI retry was logged");

    i2c_shutdown();
    acpi_count = MAXACPI;
    resolved_owner = TEST_OWNER + 1;
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1, "full ACPI inventory allowed probing");
    CHECK(log_calls == 4 && !strcmp(last_log, full), "full ACPI inventory log: %s", last_log);
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1 && log_calls == 4 && now_us == before,
          "full ACPI inventory retry logged or probed");

    i2c_shutdown();
    acpi_count = 1;
    resolved_owner = TEST_OWNER;
    power_fails = 1;
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1, "failed HID setup started");
    CHECK(log_calls == 6 && !strcmp(last_log, setup), "HID setup log: %s", last_log);
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1 && log_calls == 7,
          "HID setup retry logged more than the descriptor");
    power_fails = 0;

    rdlen = 0;                         /* A successful controller start can find no HID device. */
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == 0, "resolved owner did not start");
    i2c_stop_owner(TEST_OWNER, 0);
    before_logs = log_calls;
    resolved_owner = I2C_OWN_UNKNOWN;
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1, "uncertain owner was restarted");
    CHECK(log_calls == before_logs + 1 && !strcmp(last_log, uncertain),
          "uncertain owner refusal after a successful start: %s", last_log);
    CHECK(i2c_start_owner(NULL, 0, TEST_OWNER) == -1, "missing PCI function was restarted");
    CHECK(log_calls == before_logs + 2 && !strcmp(last_log, missing),
          "missing PCI function refusal after a successful start: %s", last_log);

    pci.fn = 1;
    pci_open_fails = 1;
    CHECK(i2c_start_owner(&pci, 1, PCI_BDF(&pci)) == -1 && log_calls == before_logs + 2,
          "successful start cleared another owner's suppression");
    pci_open_fails = 0;

    /* The tables-not-fully-read entry has no name: its own reason, once. */
    i2c_shutdown();
    pci.fn = 0;
    acpi_partial = 1;
    resolved_owner = I2C_OWN_UNKNOWN;
    before_logs = log_calls;
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1, "partly read tables allowed a start");
    CHECK(log_calls == before_logs + 1 && !strcmp(last_log, partial), "partly read tables log: %s", last_log);
    CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == -1 && log_calls == before_logs + 1,
          "partly read tables retry was logged again");
    acpi_partial = 0;
    resolved_owner = TEST_OWNER;
    rdlen = saved_rdlen;
    i2c_shutdown();
}

static void test_legacy_pci_fallback(void)
{
    struct pcidev pci;
    int missing;

    memset(&pci, 0, sizeof(pci));
    pci.dev = 21;
    pci.vendor = 0x8086;
    pci.cls = 0x0C;
    pci.sub = 0x80;

    acpi_open_fails = 1;
    i2c_start(&pci, 1);
    CHECK(astarted[0] == 2 && npci_tried == 1,
          "missing ACPI controller leaves legacy PCI fallback available");
    i2c_shutdown();

    acpi_open_fails = 0;
    i2c_start(&pci, 1);
    CHECK(astarted[0] == 1 && !npci_tried,
          "opened ACPI controller suppresses legacy PCI fallback");
    i2c_start(&pci, 1);
    CHECK(!npci_tried, "previously opened ACPI controller still suppresses fallback");
    i2c_shutdown();

    acpi_count = 2;
    for (missing = 0; missing < acpi_count; missing++) {
        const char *order = missing ? "open first" : "missing first";
        missing_controller_index = missing;
        i2c_start(&pci, 1);
        CHECK(astarted[missing] == 2 && astarted[1 - missing] == 1,
              "both legacy controllers were tried (%s)", order);
        CHECK(!npci_tried, "one open legacy controller suppresses PCI fallback (%s)", order);
        i2c_shutdown();
    }
    acpi_count = 1;
    missing_controller_index = -1;
    if (rep) fclose(rep);
    rep = NULL;
    qh = qt = 0;
}

static void test_held_fallback(void)
{
    struct pcidev pci;
    int owner_mode_test;

    memset(&pci, 0, sizeof(pci));
    pci.dev = 21;
    pci.vendor = 0x8086;
    pci.cls = 0x0C;
    pci.sub = 0x80;
    acpi_count = 0;
    held_fallback = 1;
    for (owner_mode_test = 0; owner_mode_test <= 1; owner_mode_test++) {
        const char *path = owner_mode_test ? "owner" : "legacy";
        held_xfers = free_xfers = 0;
        if (owner_mode_test)
            CHECK(i2c_start_owner(&pci, 1, TEST_OWNER) == 1, "owner fallback did not start the free device");
        else
            i2c_start(&pci, 1);
        CHECK(!held_xfers, "%s fallback transferred at held address 0x15", path);
        CHECK(free_xfers && ndev == 1 && devs[0].addr == 0x2C,
              "%s fallback did not probe and attach at free address 0x2C", path);
        i2c_shutdown();
        if (rep) fclose(rep);
        rep = NULL;
    }
    held_fallback = 0;
    acpi_count = 1;
}

int main(int argc, char **argv)
{
    FILE *f = fopen("rd.bin", "rb");
    if (argc > 1) verbose = atoi(argv[1]);
    if (!f) {
        fprintf(stderr, "Missing rd.bin fixture\n");
        return 2;
    }
    rdlen = (int)fread(rd, 1, sizeof rd, f);
    fclose(f);
    test_owner_refusal();
    i2c_start(NULL, 0);
    CHECK(ndev == 1 && devs[0].ptp && devs[0].descreg == 0x20, "devices %d", ndev);
    CHECK(devs[0].gctl[0], "interrupt line not used");
    CHECK(mode == 3, "touchpad mode %d", mode);
    ev_reset();
    run(6000);
    printf("i2c: pointer %d %d wheel %d, left %d right %d, %d input reads (%d empty), %d line reads\n", ev_dx, ev_dy,
           ev_dz, ev_clicks[0], ev_clicks[1], reads, empty_reads, gpio_reads);
    CHECK(ev_dx > 100 && ev_dz < -3 && ev_clicks[0] >= 1, "gestures");
    CHECK(empty_reads < 20, "input register read while the line was idle: %d", empty_reads);
    i2c_shutdown();
    if (rep) fclose(rep);
    rep = NULL;
    qh = qt = 0;
    test_legacy_pci_fallback();
    test_held_fallback();
    /* no ACPI description: the LPSS function is found by PCI class, 0C80h (Bay Trail) and 1180h (Gemini Lake) */
    {
        static const struct { u8 cls, sub; u16 dev; int want; } cases[] = {
            {0x0C, 0x80, 0x0F41, 1}, {0x11, 0x80, 0x31AC, 1}, {0x11, 0x80, 0x9D31, 0}, {0x11, 0x80, 0x31BC, 0},
            {0x11, 0x00, 0x31AC, 0}, {0x0C, 0x05, 0x31AC, 0} };
        struct pcidev lp;
        int c;
        acpi_count = 0;
        for (c = 0; c < (int)(sizeof(cases) / sizeof(cases[0])); c++) {
            memset(&lp, 0, sizeof(lp));
            lp.dev = 21; lp.vendor = 0x8086; lp.device = cases[c].dev; lp.cls = cases[c].cls; lp.sub = cases[c].sub;
            qh = qt = 0;
            screen = 0;
            i2c_start(&lp, 1);
            CHECK(ndev == cases[c].want, "legacy probe class %02X%02X id %04X: %d device(s), expected %d",
                  lp.cls, lp.sub, lp.device, ndev, cases[c].want);
            i2c_shutdown();
        }
        acpi_count = 1;
    }
    test_screen();
    test_keyboard();
    printf("i2c: %s (%d passed, %d failed)\n", fails ? "FAILED" : "ok", checks - fails, fails);
    return fails != 0;
}
