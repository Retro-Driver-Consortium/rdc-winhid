/* smbtest.c - host harness: smbtp.c against a model of the i801 SMBus host with a Synaptics
   RMI4 pad (F01, F12 with register descriptors, F3A buttons) and an ELAN pad behind it */
#include "tp.h"
#include <stdarg.h>
#define OPT2_NOSMB 0x2000

/* ---------------------------------------------------------------- PCI and I/O model */
static u8 pcicfg[256];
static int host_fn = 4, host_probes, pci_io_enables;
static u16 granted_port = 0xEFA0;

int plat_smbus_allowed(u32 bdf, u16 port)
{
    return bdf == (u32)(0xF8 + host_fn) && port == granted_port;
}
int pci_fill(struct pcidev *p, int b, int d, int f)
{
    if (b || d != 31 || f != host_fn) return -1;
    host_probes++;
    memset(p, 0, sizeof(*p));
    p->dev = (u8)d; p->fn = (u8)f; p->vendor = 0x8086; p->cls = 0x0C; p->sub = 0x05;
    return 0;
}
u32 pci_rd32(int b, int d, int f, int o) { (void)b; (void)d; (void)f; return o == 0x20 ? 0xEFA1 : 0; }
u8 pci_rd8(int b, int d, int f, int o) { (void)b; (void)d; (void)f; return pcicfg[o]; }
void pci_wr8(int b, int d, int f, int o, u8 v) { (void)b; (void)d; (void)f; pcicfg[o] = v; }
void pci_enable(struct pcidev *p, int m, int i, int b)
{
    (void)p; (void)m; (void)b;
    pci_io_enables += i;
}

#define BASE 0xEFA0
static u8 hreg[32], blk[32];
static int blkidx, inuse, model;
static u8 slvsts, ntfadd;
static int transactions;
/* every transaction on the host: address, direction, command, length and the bytes written */
static u32 trace = 2166136261UL;
static void trace_add(u8 v) { trace = (trace ^ v) * 16777619UL; }

/* devices */
static u8 rmi_regs[65536][1];       /* default one-byte registers */
struct preg { u16 addr; u8 len; u8 v[48]; };
static struct preg pregs[16];
static int npregs;
static struct { u16 addr; u8 cnt, wr; } rmap[8];
static int mdl_buttons = 0xFF, fail_status, button_fail_after;
static u8 rmi_irq, rmi_version = 1;
static u32 version_at;                              /* when the version byte was last read */
static int data_fail = -1;                          /* a register whose write data block is refused */
static int entry_fail = -1;                         /* a register whose mapping entry is refused */
static int dir_fail;                                /* so many F3A direction reads fail */
static int version_nack;                            /* the version read is not acknowledged */
static int query_fail;                              /* reads of the button function's query that fail */
static int list_fail;                               /* reads of the F30 GPIO directions that fail */
static int map_fail;                                /* reads of the button function's list that fail */
static u8 data1[40];

static struct preg *pr(u16 a) { int i; for (i = 0; i < npregs; i++) if (pregs[i].addr == a) return &pregs[i]; return NULL; }
static void preg(u16 a, int len, const u8 *v) { pregs[npregs].addr = a; pregs[npregs].len = (u8)len; memcpy(pregs[npregs].v, v, len); npregs++; }

/* RMI block read at a: packet registers stream their bytes, then the next address */
static int rmi_rd(u16 a, u8 *out, int n)
{
    int k = 0;
    while (k < n) {
        struct preg *p = pr(a);
        int i;
        if (a == 0x0001) {                          /* F01 interrupt status: read clears */
            out[k++] = rmi_irq;
            rmi_irq = 0;
        } else if (a == 0x0060) {                   /* F12 data0 + data1 */
            u8 d[42] = { 0, 0 };
            memcpy(d + 2, data1, 40);
            for (i = 0; i < 42 && k < n; i++) out[k++] = d[i];
            a++;
            continue;
        } else if (a == 0x007A) {
            out[k++] = (u8)mdl_buttons;
        } else if (p) {
            for (i = 0; i < p->len && k < n; i++) out[k++] = p->v[i];
        } else {
            out[k++] = rmi_regs[a][0];
        }
        a++;
    }
    return n;
}

static void rmi_wr(u16 a, const u8 *v, int n)
{
    int i;
    for (i = 0; i < n; i++) rmi_regs[a + i][0] = v[i];
}

static u32 elan_seq;
static u8 elan_rep[32];
static int elan_on, elan_abs;

/* one SMBus transaction; 0 or -1 (device error) */
static int device(u8 addr, int rd, u8 cmd, int proto)
{
    transactions++;
    if (model == 1 && addr == 0x2C) {
        if (proto == 0x08 && rd && cmd == 0xFD) { version_at = now_us; hreg[5] = rmi_version; return version_nack ? -1 : 0; }
        if (proto != 0x14) return -1;
        if (!rd && cmd >= 0x80 && cmd < 0x88) {
            int i = cmd - 0x80;
            rmap[i].addr = (u16)(blk[0] | (blk[1] << 8));
            rmap[i].cnt = blk[2];
            rmap[i].wr = blk[3];
            if (!rmap[i].cnt) return -1;            /* a write entry names its length too */
            if (rmap[i].wr && rmap[i].addr == entry_fail) return -1;
            return 0;
        }
        if (cmd < 8) {
            if (rd) {
                if (rmap[cmd].wr) return -1;
                if (rmap[cmd].addr == 0x0001 && fail_status) return -1;
                if (rmap[cmd].addr == 0x0079 && dir_fail) { dir_fail--; return -1; }
                if (rmap[cmd].addr == 0x0070 && query_fail) { query_fail--; return -1; }
                if (rmap[cmd].addr == 0x0075 && list_fail) { list_fail--; return -1; }
                if (rmap[cmd].addr == 0x0071 && map_fail) { map_fail--; return -1; }
                if (rmap[cmd].addr == 0x007A && button_fail_after && !--button_fail_after) return -1;
                rmi_rd(rmap[cmd].addr, blk, rmap[cmd].cnt);
                hreg[5] = rmap[cmd].cnt;
            } else {
                if (!rmap[cmd].wr) return -1;
                if (rmap[cmd].addr == data_fail) return -1;
                rmi_wr(rmap[cmd].addr, blk, hreg[5]);
            }
            return 0;
        }
        return -1;
    }
    if (model == 2 && addr == 0x15) {
        if (proto == 0x04 && !rd && cmd == 0x20) { elan_on = 1; return 0; }
        if (proto != 0x14) return -1;
        if (!rd && cmd == 0x00) { elan_abs = blk[3]; return 0; }
        if (!rd) return -1;
        switch (cmd) {
        case 0xA7: memset(blk, 0x55, 5); hreg[5] = 5; return 0;
        case 0xA0: blk[0] = 0x7B; blk[1] = 0xB8; blk[2] = 0xD0; hreg[5] = 3; return 0;
        case 0xA4: blk[0] = 0; blk[1] = 0x44; hreg[5] = 2; return 0;
        case 0xA8: memcpy(blk, elan_rep, 32); hreg[5] = 32; return 0;
        }
        return -1;
    }
    return -1;
}

static u8 inb(u16 port)
{
    int r = port - BASE;
    if (r == 0) {                                   /* status: reading takes the semaphore */
        u8 v = (u8)(hreg[0] | (inuse ? 0x40 : 0));
        inuse = 1;
        return v;
    }
    if (r == 2) { blkidx = 0; return hreg[2]; }
    if (r == 7) return blk[blkidx++ & 31];
    if (r == 0x10) return slvsts;
    if (r == 0x14) return ntfadd;
    return hreg[r];
}

static void outb(u16 port, u8 v)
{
    int r = port - BASE;
    if (r == 0) {
        hreg[0] &= (u8)~(v & 0x9E);
        if (v & 0x40) inuse = 0;
        return;
    }
    if (r == 7) { blk[blkidx++ & 31] = v; return; }
    if (r == 0x10) { slvsts &= (u8)~v; return; }
    hreg[r] = v;
    if (r == 2 && (v & 0x40)) {
        int e, i;
        trace_add(hreg[4]); trace_add(hreg[3]); trace_add((u8)(v & 0x1C));
        if ((v & 0x1C) == 0x14 && !(hreg[4] & 1))
            for (i = 0; i <= hreg[5]; i++) trace_add(i ? blk[i - 1] : hreg[5]);
        e = device((u8)(hreg[4] >> 1), hreg[4] & 1, hreg[3], v & 0x1C);
        hreg[0] |= e ? 0x04 : 0x02;
    }
}

#include "../../../core/ptp.c"
static int capture_probe, probe_log_overflow;
static size_t probe_log_used;
static char probe_log[512];

static void probe_logv(int level, const char *fmt, va_list ap)
{
    int len;

    if (capture_probe && !probe_log_overflow) {
        len = vsnprintf(probe_log + probe_log_used, sizeof(probe_log) - probe_log_used, fmt, ap);
        if (len < 0 || (size_t)len >= sizeof(probe_log) - probe_log_used) probe_log_overflow = 1;
        else probe_log_used += (size_t)len;
    } else if (!capture_probe && verbose >= level) {
        vprintf(fmt, ap);
    }
}

static void debug_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    probe_logv(2, fmt, ap);
    va_end(ap);
}

static void debug2_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    probe_logv(3, fmt, ap);
    va_end(ap);
}

static void info_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    probe_logv(1, fmt, ap);
    va_end(ap);
}

#undef DBG
#define DBG debug_log
#undef DBG2
#define DBG2 debug2_log
#undef kprintf
#define kprintf info_log
/* the position the decoder hands to the gesture engine for the first contact of the last frame */
static s32 seen_x, seen_y;
static void spy_contacts(struct ptp *p, const struct ptp_contact *c, int n, int btn)
{
    if (n) { seen_x = c[0].x; seen_y = c[0].y; }
    ptp_contacts(p, c, n, btn);
}
/* the PS/2 identify's word on buttons wired to the pad */
static int stick_wired_model;
int ps2tp_stick_buttons(void) { return stick_wired_model; }
static int clickpad_model = 1;
int ps2tp_clickpad(void) { return clickpad_model; }
#define ptp_contacts spy_contacts
#include "../../../core/smbtp.c"
#undef ptp_contacts

static void run(u32 ms)
{
    u32 end = now_us + ms * 1000;
    while (now_us < end) { now_us += 1000; smbtp_poll(); ptp_tick(); }
}

/* ---------------------------------------------------------------- RMI4 pad */
/* The sensor's Y maximum; the pad counts Y upwards, the tests give screen positions (down). */
#define RMI_MAXY 2624
static int rmi_f11;                                 /* the model's sensor is F11, else F12 */

static void rmi_setup_model(void)
{
    /* page 0: F01 at E9, F12 at E3, F3A at DD, end at D7; page 1 empty */
    static const u8 pdt[3][6] = {
        { 0x30, 0x38, 0x20, 0x00, 0x01, 0x01 },     /* F01: control 20, data 00 */
        { 0x40, 0x00, 0x50, 0x60, 0x02, 0x12 },     /* F12: query 40, control 50, data 60 */
        { 0x70, 0x00, 0x78, 0x7A, 0x01, 0x3A },     /* F3A: query 70, data 7A */
    };
    int i, k;
    memset(rmi_regs, 0, sizeof(rmi_regs));
    npregs = 0;
    for (k = 0; k < 3; k++)
        for (i = 0; i < 6; i++) rmi_regs[0xE9 - 6 * k + i][0] = pdt[k][i];
    rmi_regs[0x70][0] = 3;                          /* three buttons */
    if (rmi_f11) {
        static const u8 f11[6] = { 0x40, 0x00, 0x50, 0x90, 0x02, 0x11 };    /* query 40, control 50, data 90 */
        for (i = 0; i < 6; i++) rmi_regs[0xE3 + i][0] = f11[i];
        rmi_regs[0x41][0] = 0x14;                   /* five fingers, absolute data */
        rmi_regs[0x56][0] = 0x70; rmi_regs[0x57][0] = 0x0F;                 /* 3952 x 2624 */
        rmi_regs[0x58][0] = 0x40; rmi_regs[0x59][0] = 0x0A;
        memset(rmap, 0xFF, sizeof(rmap));
        return;
    }
    rmi_regs[0x40][0] = 0x01;                       /* F12 with register descriptors */
    {
        u8 qp[2] = { 1, 0x00 }, qst[1] = { 0 };
        u8 cp[3] = { 2, 0x00, 0x01 }, cst[2] = { 10, 0x0B };       /* control 8: subpackets 0, 1, 3 */
        u8 dp[2] = { 4, 0x03 }, dst[4] = { 2, 0x01, 40, 0x1F };     /* data 0 (2), data 1 (5 fingers) */
        rmi_regs[0x41][0] = 2; preg(0x42, 2, qp); preg(0x43, 1, qst);
        rmi_regs[0x44][0] = 3; preg(0x45, 3, cp); preg(0x46, 2, cst);
        rmi_regs[0x47][0] = 2; preg(0x48, 2, dp); preg(0x49, 4, dst);
    }
    {
        u8 c8[10] = { 0x70, 0x0F, 0x40, 0x0A, 0x00, 0x40, 0x00, 0x40, 26, 17 };  /* 3952 x 2624, pitch 4 mm, 26 x 17 */
        preg(0x50, 10, c8);
    }
    memset(rmap, 0xFF, sizeof(rmap));
}

static void rmi_finger(int slot, int type, int x, int down)
{
    u8 *o = data1 + slot * 8;
    int y = RMI_MAXY - down;
    if (rmi_f11) {                                  /* two status bytes, then 5 bytes a finger */
        u8 bytes[5];
        int i;
        bytes[0] = (u8)(x >> 4); bytes[1] = (u8)(y >> 4);
        bytes[2] = (u8)((x & 15) | ((y & 15) << 4)); bytes[3] = bytes[4] = 40;
        rmi_regs[0x90 + slot / 4][0] &= (u8)~(3 << (2 * (slot % 4)));
        rmi_regs[0x90 + slot / 4][0] |= (u8)((type == 1) << (2 * (slot % 4)));
        for (i = 0; i < 5; i++) rmi_regs[0x92 + slot * 5 + i][0] = bytes[i];
        rmi_irq |= 0x02;
        return;
    }
    o[0] = (u8)type; o[1] = (u8)x; o[2] = (u8)(x >> 8); o[3] = (u8)y; o[4] = (u8)(y >> 8); o[5] = 50;
    rmi_irq |= 0x02;
}

static int recovery_level, recovery_edges[8], recovery_count;

static void recovery_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    plat_mouse(dx, dy, dz, dw, buttons);
    if (buttons != recovery_level) {
        if (recovery_count < (int)ARRAY_SIZE(recovery_edges))
            recovery_edges[recovery_count] = buttons;
        recovery_count++;
        recovery_level = buttons;
    }
}

static void rmi_lift(void);
#define TRAFFIC_COUNT 440
#define TRAFFIC_HASH 0xF7E33F6AUL
static void test_recovery(const char *name, int initial, int sampled,
                          int read_fails, int drag)
{
    int expected = sampled ? (initial ? initial : 1) : 0;
    int expected_edges = expected != initial;
    int setup_ok;

    memset(data1, 0, sizeof(data1));
    mdl_buttons = 0xFF;
    recovery_level = recovery_count = 0;
    CHECK(!smbtp_start(T_SYN, 0x2C, recovery_mouse), "%s: start", name);
    if (!smbtp_active()) return;
    if (initial) {
        rmi_finger(0, 1, 1000, 1000);
        rmi_finger(1, 1, 1500, drag ? 2500 : 1000);
        mdl_buttons = 0xFE;
        rmi_irq |= 8;
        run(10);
        if (drag) {
            int dx = ev_dx;
            rmi_finger(0, 1, 1300, 1000);
            run(10);
            CHECK(ev_dx > dx, "%s: drag moves with the button held", name);
        }
    }
    CHECK(recovery_count == (initial != 0) && recovery_level == initial,
          "%s: initial mapped button %d", name, recovery_level);
    recovery_count = 0;
    fail_status = 1;
    run(19 * 8);
    CHECK(errors == 19 && !recovery_count, "%s: failed polls preserve the button", name);
    mdl_buttons = sampled ? 0xFE : 0xFF;
    button_fail_after = read_fails ? 2 : 0; /* setup reads the GPIO mask first */
    run(8);
    fail_status = 0;
    setup_ok = smbtp_active() && !errors && !button_fail_after && rmi_resample == read_fails;
    CHECK(setup_ok, "%s: recovery and sample state", name);
    if (read_fails)
        CHECK(!recovery_count && recovery_level == initial, "%s: unknown sample holds the button", name);
    else
        CHECK(recovery_count == expected_edges && recovery_level == expected,
              "%s: immediate sample gave %d edges, level %d", name, recovery_count, recovery_level);
    /* The follow-up level arrives without a button interrupt. */
    rmi_irq = 0;
    run(40);
    CHECK(!rmi_resample && recovery_count == expected_edges && recovery_level == expected &&
          (!expected_edges || recovery_edges[0] == expected),
          "%s: expected %d edges ending at %d, got %d ending at %d",
          name, expected_edges, expected, recovery_count, recovery_level);
    smbtp_stop();
}

/* Write entries: the byte count, one entry per length, and a failure told by its step. */
static void test_rmi_write(void)
{
    static const u8 v[2] = { 0x11, 0x22 };
    static const char *const want[2] = {
        SMB_LOG_TAG "RMI4 write of 0020 failed at the mapping entry, host status 44\n",
        SMB_LOG_TAG "RMI4 write of 0020 failed at the data block, host status 44\n"
    };
    int a, b, i;

    model = 1;
    rmi_setup_model();
    granted_port = BASE;
    version_at = now_us;
    b = (int)now_us;
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "write: start");
    if (!smbtp_active()) return;
    CHECK(version_at - (u32)b >= 30000, "version read %u us after the start", version_at - (u32)b);
    CHECK(smbtp_reached(), "a started pad was reached");
    CHECK(!rmi_write(0x30, v, 1), "write of one byte");
    a = rmi_cmd(0x30, 1, 1);
    CHECK(!rmi_write(0x30, v, 2) && rmi_regs[0x31][0] == 0x22, "write of two bytes");
    b = rmi_cmd(0x30, 2, 1);
    CHECK(a >= 0 && b >= 0 && a != b && rmap[a].cnt == 1 && rmap[b].cnt == 2,
          "entries %d (%u) and %d (%u)", a, a < 0 ? 0 : rmap[a].cnt, b, b < 0 ? 0 : rmap[b].cnt);
    smbtp_stop();
    for (i = 0; i < 2; i++) {
        probe_log_used = probe_log_overflow = 0;
        if (i) data_fail = 0x20;
        else entry_fail = 0x20;
        capture_probe = 1;
        a = smbtp_start(T_SYN, 0x2C, plat_mouse);
        capture_probe = 0;
        data_fail = entry_fail = -1;
        probe_log[probe_log_used < sizeof(probe_log) ? probe_log_used : sizeof(probe_log) - 1] = 0;
        CHECK(a < 0 && smbtp_reached() && strstr(probe_log, want[i]), "write step %d: %s", i, probe_log);
    }
    version_nack = 1;
    CHECK(smbtp_start(T_SYN, 0x2C, plat_mouse) < 0 && !smbtp_reached(), "version not acknowledged: the pad stayed on PS/2");
    version_nack = 0;
    granted_port = 0xEF80;
    CHECK(smbtp_start(T_SYN, 0x2C, plat_mouse) < 0 && !smbtp_reached(), "no host: the pad was not reached");
    granted_port = BASE;
}

/* The P14s pad: an F3A with three GPIOs of which only GPIO 2, the pad's own button, exists. */
static void test_rmi_one_button(void)
{
    int i;

    model = 1;
    rmi_setup_model();
    granted_port = BASE;
    rmi_regs[0x71][0] = 0x04;
    mdl_buttons = 0xFF;
    rmi_irq = 0;
    memset(data1, 0, sizeof(data1));
    clickpad_model = 0;                 /* the identify does not say so */
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "one button: start");
    if (!smbtp_active()) return;
    CHECK(!pad->realbtn, "one button: the engine takes it for a clickpad");
    clickpad_model = 1;
    ev_reset();
    rmi_finger(0, 1, 1000, 1000); run(10);
    mdl_buttons = 0xFB; rmi_irq |= 8; run(30);
    CHECK(ev_btn == 1, "one button: the pad button is button %d", ev_btn);
    mdl_buttons = 0xFF; rmi_irq |= 8; run(10);
    for (i = 0; i < 27; i++) rmi_regs[0x90 + i][0] = 0;
    memset(data1, 0, sizeof(data1)); rmi_irq |= 2; run(100);
    CHECK(!ev_btn, "one button: released");
    smbtp_stop();
}

/* One input beside an output: one button, so a clickpad. */
static void test_rmi_one_input(void)
{
    model = 1;
    rmi_setup_model();
    granted_port = BASE;
    rmi_regs[0x71][0] = 0x05;               /* GPIOs 0 and 2 exist */
    rmi_regs[0x79][0] = 0x01;               /* GPIO 0 is an output */
    mdl_buttons = 0xFF;
    rmi_irq = 0;
    clickpad_model = 0;
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "one input: start");
    clickpad_model = 1;
    if (!smbtp_active()) return;
    CHECK(!pad->realbtn, "one input: the engine takes it for a clickpad");
    smbtp_stop();
    rmi_setup_model();
    rmi_regs[0x71][0] = 0x05;
    rmi_regs[0x79][0] = 0x01;
    clickpad_model = 0;
    dir_fail = 1;
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "one input, one failed read: start");
    clickpad_model = 1;
    if (!smbtp_active()) return;
    CHECK(!dir_fail && !pad->realbtn, "one input: a failed direction read is tried again");
    smbtp_stop();
}

/* Two fingers high on the pad and the left button: a clickpad reads the fingers and
   gives the right button, a pad with buttons of its own gives the one pressed. The
   recovery keeps what the engine was told. */
static void test_rmi_clickpad(void)
{
    int click, i;

    for (click = 0; click < 2; click++) {
        model = 1;
        clickpad_model = click;
        rmi_setup_model();
        granted_port = BASE;
        rmi_regs[0x71][0] = 0x03;               /* two GPIOs of buttons */
        mdl_buttons = 0xFF;
        rmi_irq = 0;
        memset(data1, 0, sizeof(data1));
        CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "clickpad %d: start", click);
        if (!smbtp_active()) return;
        CHECK(pad->realbtn == !click, "clickpad %d: the engine was told %d", click, pad->realbtn);
        ev_reset();
        rmi_finger(0, 1, 1000, 500); rmi_finger(1, 1, 2000, 500); run(10);
        mdl_buttons = 0xFE; rmi_irq |= 8; run(30);
        CHECK(ev_btn == (click ? 2 : 1), "clickpad %d: left pressed is button %d", click, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(10);
        mdl_buttons = 0xFD; rmi_irq |= 8; run(30);
        CHECK(ev_btn == 2, "clickpad %d: right pressed is button %d", click, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(10);
        for (i = 0; i < 27; i++) rmi_regs[0x90 + i][0] = 0;
        memset(data1, 0, sizeof(data1)); rmi_irq |= 2; run(100);
        fail_status = 1; run(250); fail_status = 0; run(50);
        CHECK(smbtp_active() && pad->realbtn == !click, "clickpad %d: kept over the recovery", click);
        smbtp_stop();
        model = 2;
        CHECK(!smbtp_start(T_ELAN, 0x15, plat_mouse) && pad->realbtn == !click,
              "clickpad %d: ELAN", click);
        smbtp_stop();
    }
    clickpad_model = 1;
}

/* A held semaphore is refused until it has stayed held for a second. */
static void test_semaphore(void)
{
    u32 t0;
    int i, taken = 0;

    model = 1;
    rmi_setup_model();
    granted_port = BASE;
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "semaphore: start");
    if (!smbtp_active()) return;
    inuse = 1;
    for (i = 0; i < 2; i++) {               /* the first look on an even and on an odd millisecond */
        int k;

        inuse = 0;
        CHECK(!host_get(), "semaphore: free");
        host_put();
        inuse = 1;
        now_us = (now_us / 2000) * 2000 + 2000 + (u32)i * 1000;
        for (k = 0; k < 100; k++) {
            u32 at = now_us;

            taken += !host_get();
            now_us = at;                    /* the clock has not moved */
        }
    }
    CHECK(!taken, "semaphore: taken from its owner %d times at once", taken);
    t0 = now_us;
    while (host_get() && now_us - t0 < 3000000) now_us += 10000;
    CHECK(now_us - t0 >= 400000 && now_us - t0 < 1500000, "semaphore: taken over after %u us", now_us - t0);
    host_put();
    /* a second between two looks alone is no takeover */
    inuse = 1;
    CHECK(host_get(), "semaphore: held again");
    now_us += 2000000;
    CHECK(host_get(), "semaphore: taken over at the second look");
    inuse = 0;
    CHECK(!host_get(), "semaphore: free again");
    host_put();
    smbtp_stop();
}

/* The model's button function: F3A with the GPIOs that exist, or F30 with 'count' GPIOs of
   which 'mask' are buttons; 'dir' names the outputs. */
static void button_model(int f30, int count, u8 mask, u8 dir)
{
    static const u8 e[6] = { 0x70, 0x00, 0x74, 0x7A, 0x01, 0x30 };
    int i;
    model = 1;
    rmi_setup_model();
    granted_port = BASE;
    if (f30) {
        for (i = 0; i < 6; i++) rmi_regs[0xDD + i][0] = e[i];
        rmi_regs[0x70][0] = 0x08; rmi_regs[0x71][0] = (u8)count;
        rmi_regs[0x75][0] = dir;
        rmi_regs[0x76][0] = mask;
    } else {
        rmi_regs[0x71][0] = mask;
        rmi_regs[0x79][0] = dir;
    }
}

/* The one button of a clickpad at GPIO 3 is found in the function's list: reads of it that
   fail, at a start or over a set-up, cost neither the click nor one that is held. */
static void test_rmi_click_list(void)
{
    int k;

    for (k = 0; k < 6; k++) {
        int start = k < 2, held = k == 3 || k == 5;

        button_model(1, 6, 0x08, 0);
        mdl_buttons = 0xFF;
        rmi_irq = 0;
        ev_reset();
        list_fail = start ? 3 + 3 * k : 0;              /* 3: every try of the set-up */
        CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "click list %d: start", k);
        run(100);
        if (!start) {
            if (held) { mdl_buttons = 0xF7; rmi_irq |= 8; run(30); CHECK(ev_btn == 1, "click list %d: held", k); }
            list_fail = k < 4 ? 3 : 100000;             /* the set-up's reads, or every one from now on */
            fail_status = 1; run(250); fail_status = 0; run(50);
            CHECK(smbtp_active() && list_fail != 3, "click list %d: set up again", k);
            if (held) CHECK(ev_btn == 1, "click list %d: still held, button %d", k, ev_btn);
        }
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        CHECK(!ev_btn, "click list %d: up, button %d", k, ev_btn);
        mdl_buttons = 0xF7; rmi_irq |= 8; run(30);
        CHECK(ev_btn == 1, "click list %d: down, button %d", k, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        CHECK(!ev_btn, "click list %d: up again, button %d", k, ev_btn);
        list_fail = 0;
        smbtp_stop();
    }
    /* the list unread since the start, and then a set-up whose query of the function fails */
    button_model(1, 6, 0x08, 0);
    mdl_buttons = 0xFF;
    rmi_irq = 0;
    ev_reset();
    list_fail = 100000;
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "click list and query: start");
    query_fail = 3;
    fail_status = 1; run(250); fail_status = 0; list_fail = 0; run(100);
    CHECK(smbtp_active() && !query_fail, "click list and query: set up again");
    mdl_buttons = 0xF7; rmi_irq |= 8; run(30);
    CHECK(ev_btn == 1, "click list and query: down, button %d", ev_btn);
    mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
    CHECK(!ev_btn, "click list and query: up, button %d", ev_btn);
    query_fail = 0;
    smbtp_stop();
    /* a function without an interrupt: its press is seen beside a lost status read, and its
       release by itself */
    button_model(1, 3, 0x01, 0);
    rmi_regs[0xDD + 4][0] = 0;
    mdl_buttons = 0xFF;
    rmi_irq = 0;
    ev_reset();
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "no interrupt: start");
    run(100);
    mdl_buttons = 0xFE;
    fail_status = 1; run(10); fail_status = 0; run(50);
    CHECK(ev_btn == 1, "no interrupt: down, button %d", ev_btn);
    mdl_buttons = 0xFF; run(50);
    CHECK(!ev_btn, "no interrupt: up, button %d", ev_btn);
    smbtp_stop();
}

/* A healthy pad's traffic, transaction for transaction: the P14s pad (one F3A button, GPIO 2),
   one with three F3A buttons and one with three F30 buttons, started, touched, pressed and left
   alone. The numbers are those of the driver of release 0.0.1.0. */
static void test_rmi_traffic(void)
{
    int k, i;

    trace = 2166136261UL;
    transactions = 0;
    for (k = 0; k < 3; k++) {
        button_model(k == 2, 3, k ? 0x07 : 0x04, 0);
        mdl_buttons = 0xFF;
        rmi_irq = 0;
        memset(data1, 0, sizeof(data1));
        now_us = (u32)(k + 1) * 100000000UL;
        CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "traffic: start");
        if (!smbtp_active()) return;
        for (i = 0; i < 20; i++) { rmi_finger(0, 1, 1000 + i * 20, 1000); run(10); }
        mdl_buttons = 0xFB; rmi_irq |= 8; run(30);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        rmi_irq |= 1; run(30);                      /* the device status, nothing in it */
        rmi_lift();
        smbtp_stop();
    }
    printf("traffic: %d transactions, %08lx\n", transactions, (unsigned long)trace);
    CHECK(transactions == TRAFFIC_COUNT && trace == TRAFFIC_HASH, "traffic: a healthy pad is driven as before");
}

/* A button held down while the pad is set up does nothing until it is let go, and works as the
   same button from then on. A pin that stays low is no button. No pad is asked anything more. */
static void test_rmi_held_at_start(void)
{
    static const struct { int f30, count; u8 mask, dir, level, button; const char *name; } at[] = {
        { 0, 3, 0x04, 0, 0xFB, 1, "the one button of the P14s pad" },
        { 0, 3, 0x07, 0, 0xFE, 1, "the left of three" },
        { 0, 3, 0x07, 0, 0xFD, 2, "the right of three" },
        { 1, 3, 0x07, 0, 0xFE, 1, "F30, the left of three" },
        { 1, 3, 0x04, 0, 0xFB, 1, "F30, the one button of a clickpad at GPIO 2" },
        { 1, 6, 0x08, 0, 0xF7, 1, "F30, the one button of a clickpad at GPIO 3" },
    };
    int i, idle, held;

    for (i = 0; i < (int)ARRAY_SIZE(at); i++) {
        button_model(at[i].f30, at[i].count, at[i].mask, at[i].dir);
        mdl_buttons = 0xFF;
        rmi_irq = 0;
        memset(data1, 0, sizeof(data1));
        idle = transactions;
        CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "held at start: start");
        if (!smbtp_active()) return;
        run(30);
        idle = transactions - idle;
        /* the same switch, not held at the start */
        ev_reset();
        mdl_buttons = at[i].level; rmi_irq |= 8; run(30);
        CHECK(ev_btn == at[i].button, "held at start, %s: not held, button %d", at[i].name, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        smbtp_stop();

        button_model(at[i].f30, at[i].count, at[i].mask, at[i].dir);
        mdl_buttons = at[i].level;
        rmi_irq = 0;
        ev_reset();
        held = transactions;
        CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "held at start: start held");
        if (!smbtp_active()) return;
        run(30);
        held = transactions - held;
        CHECK(held == idle, "held at start, %s: %d transactions, %d when not held", at[i].name, held, idle);
        rmi_irq |= 8; run(30);
        CHECK(!ev_btn, "held at start, %s: still held, button %d", at[i].name, ev_btn);
        /* over a recovery too */
        fail_status = 1; run(250); fail_status = 0; run(50);
        CHECK(smbtp_active() && !ev_btn, "held at start, %s: held over a recovery, button %d", at[i].name, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        CHECK(!ev_btn, "held at start, %s: released, button %d", at[i].name, ev_btn);
        mdl_buttons = at[i].level; rmi_irq |= 8; run(30);
        CHECK(ev_btn == at[i].button, "held at start, %s: pressed again, button %d", at[i].name, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        CHECK(!ev_btn, "held at start, %s: and released, button %d", at[i].name, ev_btn);
        smbtp_stop();
    }
    /* a pad that is no clickpad keeps its buttons apart */
    clickpad_model = 0;
    button_model(1, 3, 0x07, 0);
    mdl_buttons = 0xFF;
    rmi_irq = 0;
    ev_reset();
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "F30 buttons of their own: start");
    if (smbtp_active()) {
        mdl_buttons = 0xFD; rmi_irq |= 8; run(30);
        CHECK(ev_btn == 2, "F30 buttons of their own: the right one, %d", ev_btn);
        mdl_buttons = 0xFB; rmi_irq |= 8; run(30);
        CHECK(ev_btn == 4, "F30 buttons of their own: the middle one, %d", ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        smbtp_stop();
    }
    clickpad_model = 1;
    /* a pin that stays low beside a button that is used never becomes one */
    button_model(0, 3, 0x07, 0);
    mdl_buttons = 0xFE;
    rmi_irq = 0;
    ev_reset();
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "a pin that stays low: start");
    if (!smbtp_active()) return;
    mdl_buttons = 0xFC; rmi_irq |= 8; run(30);
    CHECK(ev_btn == 2, "a pin that stays low: the other button, %d", ev_btn);
    mdl_buttons = 0xFE; rmi_irq |= 8; run(30);
    CHECK(!ev_btn, "a pin that stays low: button %d", ev_btn);
    smbtp_stop();
}

static void test_rmi(void)
{
    int i;
    model = 1;
    rmi_setup_model();
    granted_port = 0xEF80;
    CHECK(smbtp_start(1, 0x2C, plat_mouse) < 0 && !pci_io_enables &&
          !pcicfg[0x40] && !transactions && !smbtp_active(),
          "unallocated BAR must leave PCI I/O, host enable and port traffic untouched");
    granted_port = BASE;
    {
        static const char expected[] =
            SMB_LOG_TAG "SMBus host 00:1f.4 at efa0\n"
            SMB_LOG_TAG "an unknown RMI SMBus version\n"
            SMB_LOG_TAG "Synaptics pad at 2c does not answer on SMBus, stays on PS/2\n";

        rmi_version = 0xD3;
        capture_probe = 1;
        i = smbtp_start(1, 0x2C, plat_mouse);
        capture_probe = 0;
        rmi_version = 1;
        CHECK(i < 0 && !smbtp_active() && !probe_log_overflow &&
              probe_log_used == sizeof(expected) - 1 && !memcmp(probe_log, expected, sizeof(expected) - 1),
              "RMI probe: the complete log omits the unknown version byte");
    }
    CHECK(smbtp_start(1, 0x2C, plat_mouse) == 0 && pci_io_enables == 2 && (pcicfg[0x40] & 1),
          "owned RMI4 host enables PCI I/O and starts the pad");
    CHECK(rmax_x == 3952 && rmax_y == 2624 && nfingers == 5 && is_f12, "F12 %d x %d, %d fingers", (int)rmax_x,
          (int)rmax_y, nfingers);
    CHECK(rum_x == 104000 && rum_y == 68000, "sensor %u x %u um", rum_x, rum_y);
    {
        /* data 1 cut behind its size, with a map that does not end, too small, for two fingers */
        static const struct { u8 n, d[4]; int fingers; } cut[] = {
            { 3, { 2, 0x01, 40, 0 }, 0 }, { 4, { 2, 0x01, 40, 0x9F }, 0 }, { 4, { 2, 0x01, 7, 0x1F }, 0 },
            { 3, { 2, 0x01, 0, 0 }, 0 }, { 4, { 2, 0x01, 16, 0x1F }, 2 }, { 4, { 2, 0x01, 40, 0x1F }, 5 } };
        int n = npregs, k;

        for (k = 0; k < (int)ARRAY_SIZE(cut); k++) {
            struct preg *p = pr(0x49);

            rmi_regs[0x47][0] = 2;
            pr(0x48)->v[0] = cut[k].n;
            memcpy(p->v, cut[k].d, 4);
            p->len = cut[k].n;
            i = f12_setup(0x40, 0x50, 0x60);
            CHECK(npregs == n && (cut[k].fingers ? !i && nfingers == cut[k].fingers : i < 0),
                  "F12 descriptor %d: %d, %d fingers", k, i, nfingers);
        }
    }
    CHECK(f01_irq == 1 && sensor_irq == 6 && button_irq == 8, "irq bits %x %x %x", f01_irq, sensor_irq, button_irq);
    CHECK((rmi_regs[0x20][0] & 0x80) && rmi_regs[0x21][0] == 0x0F, "F01 control %02x %02x", rmi_regs[0x20][0],
          rmi_regs[0x21][0]);
    ev_reset();
    for (i = 0; i < 30; i++) { rmi_finger(0, 1, 1000 + i * 20, 1000); run(10); }
    memset(data1, 0, sizeof(data1)); rmi_irq |= 2; run(100);
    printf("rmi: move right dx %d dy %d, %d transactions\n", ev_dx, ev_dy, transactions);
    CHECK(ev_dx > 30 && !ev_dy && !ev_clicks[0], "RMI move");
    ev_reset();
    for (i = 0; i < 40; i++) { rmi_finger(0, 1, 1000, 1000 + i * 20); rmi_finger(1, 1, 1500, 1000 + i * 20); run(10); }
    memset(data1, 0, sizeof(data1)); rmi_irq |= 2; run(100);
    printf("rmi: two-finger scroll down wheel %d\n", ev_dz);
    CHECK(ev_dz < -3 && !ev_dx && !ev_dy, "RMI scroll");
    ev_reset();
    rmi_finger(0, 1, 1000, 1000); run(10);
    mdl_buttons = 0xFE; rmi_irq |= 8; run(30);
    CHECK(ev_btn == 1, "RMI button %d", ev_btn);
    mdl_buttons = 0xFF; rmi_irq |= 8; run(10);
    memset(data1, 0, sizeof(data1)); rmi_irq |= 2; run(100);
    CHECK(ev_clicks[0] == 1 && !ev_btn, "RMI button up");
    /* palm (type 3) is no finger */
    ev_reset();
    for (i = 0; i < 10; i++) { rmi_finger(0, 3, 1000 + i * 30, 1000); run(10); }
    CHECK(!ev_dx, "RMI palm moved the pointer");
    memset(data1, 0, sizeof(data1)); rmi_irq |= 2; run(50);
    smbtp_stop();
    test_recovery("held clickpad", 2, 1, 0, 0);
    test_recovery("held drag", 1, 1, 0, 1);
    test_recovery("released at recovery", 2, 0, 0, 0);
    test_recovery("held through failed sample", 2, 1, 1, 0);
    test_recovery("released during failed sample", 1, 0, 1, 1);
    test_recovery("pressed during recovery", 0, 1, 0, 0);
}

static void rmi_lift(void)
{
    int i;
    memset(data1, 0, sizeof(data1));
    for (i = 0; i < 27; i++) rmi_regs[0x90 + i][0] = 0;
    rmi_irq |= 2;
    run(100);
}

/* Which way the pointer and the wheel go, for both sensor functions: a finger moved down
   the pad moves the pointer down, two fingers moved down scroll down, a finger in the
   bottom sixth beside another is the clickpad's thumb and no second finger, and a Y
   above the sensor's own maximum stays at the edge. */
static void test_rmi_direction(int f11)
{
    const char *name = f11 ? "F11" : "F12";
    int i;

    model = 1;
    rmi_f11 = f11;
    memset(data1, 0, sizeof(data1));
    mdl_buttons = 0xFF;                             /* nothing reads pressed at the start */
    rmi_irq = 0;
    rmi_setup_model();
    granted_port = BASE;
    CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "%s: start", name);
    CHECK(is_f12 == !f11 && rmax_x == 3952 && rmax_y == RMI_MAXY, "%s: %d x %d", name, (int)rmax_x, (int)rmax_y);
    if (!smbtp_active()) return;
    ev_reset();
    for (i = 0; i < 30; i++) { rmi_finger(0, 1, 1000, 500 + i * 20); run(10); }
    rmi_lift();
    CHECK(ev_dy > 30 && !ev_dx, "%s: finger down the pad gave dx %d dy %d", name, ev_dx, ev_dy);
    ev_reset();
    for (i = 0; i < 30; i++) { rmi_finger(0, 1, 1000, 1500 - i * 20); run(10); }
    rmi_lift();
    CHECK(ev_dy < -30 && !ev_dx, "%s: finger up the pad gave dx %d dy %d", name, ev_dx, ev_dy);
    ev_reset();
    for (i = 0; i < 40; i++) { rmi_finger(0, 1, 1000, 1000 + i * 20); rmi_finger(1, 1, 1500, 1000 + i * 20); run(10); }
    rmi_lift();
    CHECK(ev_dz < -3 && !ev_dx && !ev_dy, "%s: two fingers down the pad gave wheel %d", name, ev_dz);
    /* one finger at the left, the thumb on the button area: the pad button stays the left one */
    ev_reset();
    rmi_finger(0, 1, 1000, 500); rmi_finger(1, 1, 1500, RMI_MAXY - 100); run(10);
    mdl_buttons = 0xFE; rmi_irq |= 8; run(30);
    CHECK(ev_btn == 1, "%s: thumb at the bottom edge, button %d", name, ev_btn);
    mdl_buttons = 0xFF; rmi_irq |= 8; run(10);
    rmi_lift();
    /* an X above the sensor's own maximum stays at the edge */
    seen_x = -1;
    rmi_finger(0, 1, 4090, 1000); run(10);
    CHECK(seen_x == 3952, "%s: X above the maximum delivered as %d", name, (int)seen_x);
    rmi_lift();
    /* the delivered Y at the pad's bottom (raw 0), its top (raw maximum) and above the
       maximum (screen positions: the maximum, 0 and -1) */
    {
        static const struct { int down, want; } at[] = { { RMI_MAXY, RMI_MAXY }, { 0, 0 }, { -1, 0 }, { -100, 0 } };
        for (i = 0; i < (int)ARRAY_SIZE(at); i++) {
            seen_y = -12345;
            rmi_finger(0, 1, 1000, at[i].down); run(10);
            CHECK(seen_y == at[i].want, "%s: raw Y %d delivered %d", name, RMI_MAXY - at[i].down, (int)seen_y);
            rmi_lift();
        }
    }
    smbtp_stop();
    rmi_f11 = 0;
}

/* Trackpoint buttons on GPIOs 3 to 5, F30 or F3A: read only where the PS/2 identify
   names them and the function lists them as input buttons; GPIOs 0 to 2 as without. */
static void test_rmi_keys(int f30)
{
    const char *name = f30 ? "F30" : "F3A";
    int pass, i;

    for (pass = 0; pass < 4; pass++) {
        /* 0: a pad with the three buttons; 1: the identify names none; 2: a pad without
           them (GPIOs 0 to 2); 3: GPIO 4 is an output */
        int count = pass == 2 ? 3 : 6, dir = pass == 3 ? 0x10 : 0;
        model = 1;
        rmi_setup_model();
        if (f30) {
            static const u8 e[6] = { 0x70, 0x00, 0x74, 0x7A, 0x01, 0x30 };
            for (i = 0; i < 6; i++) rmi_regs[0xDD + i][0] = e[i];
            rmi_regs[0x70][0] = 0x08; rmi_regs[0x71][0] = (u8)count;
            rmi_regs[0x75][0] = (u8)dir;                    /* control 2: direction */
            rmi_regs[0x76][0] = 0x3F;                       /* control 3: buttons */
        } else {
            rmi_regs[0x70][0] = (u8)count;
            rmi_regs[0x71][0] = 0x3F;                       /* they exist */
            rmi_regs[0x79][0] = (u8)dir;
        }
        memset(data1, 0, sizeof(data1));
        mdl_buttons = 0xFF;
        rmi_irq = 0;
        stick_wired_model = pass != 1;
        granted_port = BASE;
        CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "%s pass %d: start", name, pass);
        if (!smbtp_active()) continue;
        ev_reset();
        for (i = 0; i < 3; i++) {
            int want = (pass == 0 || (pass == 3 && i != 1)) ? 1 << (pass == 3 && i == 2 ? 1 : i) : 0;
            mdl_buttons = 0xFF & ~(8 << i); rmi_irq |= 8; run(30);
            CHECK(ev_btn == want, "%s pass %d: GPIO %d down gave buttons %d", name, pass, 3 + i, ev_btn);
            mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
            CHECK(!ev_btn, "%s pass %d: GPIO %d up left buttons %d", name, pass, 3 + i, ev_btn);
        }
        mdl_buttons = 0xFE; rmi_irq |= 8; run(30);
        CHECK(ev_btn == 1, "%s pass %d: the pad's own button gave %d", name, pass, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        rmi_lift();
        smbtp_stop();
        if (pass) continue;
        /* a wired button already down at the start, with no interrupt for it */
        mdl_buttons = 0xFF & ~8;
        ev_reset();
        rmi_irq = 0;
        CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "%s: restart", name);
        run(30);
        CHECK(ev_btn == 1, "%s: a button held at the start gave %d", name, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        CHECK(!ev_btn, "%s: and its release %d", name, ev_btn);
        smbtp_stop();
        if (f30) continue;
        /* the query and the list could not be read at the start: both are read again */
        query_fail = 2;
        map_fail = 2;
        ev_reset();
        CHECK(!smbtp_start(T_SYN, 0x2C, plat_mouse), "%s: restart with a failing list", name);
        run(40);
        mdl_buttons = 0xFF & ~8; rmi_irq |= 8; run(30);
        CHECK(!query_fail && !map_fail && ev_btn == 1, "%s: after failed reads of the list, buttons %d", name, ev_btn);
        mdl_buttons = 0xFF; rmi_irq |= 8; run(30);
        CHECK(!ev_btn, "%s: released, buttons %d", name, ev_btn);
        smbtp_stop();
    }
    stick_wired_model = 0;
}

/* ---------------------------------------------------------------- ELAN pad */
static void elan_report(int n, int x, int ydown, int x2, int btn)
{
    memset(elan_rep, 0, sizeof(elan_rep));
    elan_rep[0] = 0x5D;
    elan_rep[1] = (u8)btn;
    if (n >= 1) {
        int y = 2000 - ydown;
        elan_rep[1] |= 0x08;
        elan_rep[2] = (u8)(((x >> 8) << 4) | (y >> 8)); elan_rep[3] = (u8)x; elan_rep[4] = (u8)y;
    }
    if (n >= 2) {
        int y = 2000 - ydown;
        elan_rep[1] |= 0x10;
        elan_rep[7] = (u8)(((x2 >> 8) << 4) | (y >> 8)); elan_rep[8] = (u8)x2; elan_rep[9] = (u8)y;
    }
    slvsts |= 1;
    ntfadd = 0x15 << 1;
}

static void test_elan(void)
{
    int i;
    model = 2;
    CHECK(smbtp_start(2, 0x15, plat_mouse) == 0, "ELAN pad not started");
    CHECK(elan_on && elan_abs == 1 && emax_x == 3000 && emax_y == 2000, "ELAN setup %d %d %d %d", elan_on, elan_abs,
          (int)emax_x, (int)emax_y);
    ev_reset();
    for (i = 0; i < 30; i++) { elan_report(1, 1000 + i * 15, 1000, 0, 0); run(10); }
    elan_report(0, 0, 0, 0, 0); run(150);
    printf("elan smbus: move right dx %d, host notify %s\n", ev_dx, nfy_seen ? "seen" : "not seen");
    CHECK(ev_dx > 30 && !ev_dy && nfy_seen, "ELAN SMBus move");
    ev_reset();
    for (i = 0; i < 40; i++) { elan_report(2, 1000, 800 + i * 15, 1300, 0); run(10); }
    elan_report(0, 0, 0, 0, 0); run(150);
    CHECK(ev_dz < -3 && !ev_dx, "ELAN SMBus scroll %d", ev_dz);
    {
        int before = transactions, probes = host_probes;
        u32 owner = smb_bdf;
        smbtp_retire_owner(owner ^ 1);
        CHECK(smbtp_active(), "retiring a different SMBus owner stopped this pad");
        smbtp_retire_owner(owner);
        smbtp_retire_owner(owner);
        run(10);
        CHECK(!smbtp_active() && !smb && !smb_bdf && transactions == before,
              "retiring the active SMBus owner twice must clear it without I/O");
        host_fn = 3;
        CHECK(smbtp_start(2, 0x15, plat_mouse) == 0 &&
              host_probes == probes + 1 && smb_bdf != owner, "restart probes the newly reported host");
        before = transactions;
        smbtp_stop();
        run(10);
        CHECK(!smbtp_active() && !smb && !smb_bdf && transactions == before,
              "an ordinary stop releases the cached owner and prevents further I/O");
    }
}

int main(int argc, char **argv)
{
    if (argc > 1) verbose = atoi(argv[1]);
    test_rmi();
    test_rmi_write();
    test_rmi_one_button();
    test_rmi_one_input();
    test_rmi_clickpad();
    test_semaphore();
    test_rmi_direction(0);
    test_rmi_direction(1);
    test_rmi_keys(0);
    test_rmi_keys(1);
    test_rmi_held_at_start();
    test_rmi_traffic();
    test_rmi_click_list();
    test_elan();
    printf("smbus: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
