/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include "tvxdstub.h"
#include "usb.h"

#define HIDTRACE_H
#define HID_LOG(level, args) ((void)0)
#define HID_LOG_DEBUG(level, args) ((void)0)

static unsigned reads, kills, released;
static u8 status;
u8 pci_rd8(int bus, int dev, int fn, int off);
void pci_wr8(int bus, int dev, int fn, int off, u8 value);
void pci_enable(struct pcidev *p, int mem, int io, int master);

#include "smbtp.c"

static struct rdch_evidence evidence;
static int fixture, has_sensor, has_f03, f03_io;
/* F30 GPIO buttons: active-low level, extra status bits, a read that fails
   when the countdown reaches zero */
static int has_f30, gpio_fail_after;
static u8 gpio_level = 0xFF, status_extra, status_base = 2;
static int fail_sensor;
static unsigned gpio_reads;
static unsigned cursor, address_outcome, pass_outcome, pass_reason;
static u8 regs[32], fifo[32], rmi_map[8][4], identity_bytes[2];
static u32 millis;
static int fail_poll, fail_setup;
static unsigned writes, poll_failures, setups, stops, refusals, declines, reports;

/* The transport and the stick have their own fixtures (tsmbf03.c); here only
   what smbtp.c does with them. */
static unsigned f03_due, f03_runs, f03_works, f03_queued;
static int f03_mask_fails, fail_write;
static int f03_second_fails;     /* F01 refuses a write behind the set-up's own */
static int finger_up;            /* the sensor reports no finger */
static int fail_ds;              /* F01's device status is not read */
static unsigned f03_fed;         /* blocks read from the stick's port */
static unsigned f03_owes = 1;    /* 0: the set-up is over, for the pad tests */
u8 ps2tp_noscroll, ps2tp_noscroll_next, ps2tp_noask;
int ps2tp_no_scroll(int middle) { (void)middle; return ps2tp_noscroll; }
TP_SETTINGS ps2tp_stick_cfg;
int ps2tp_stick_buttons(void) { return 0; }
int ps2tp_clickpad(void) { return 1; }
void ptp_set_buttons(struct ptp *p, int s) { (void)p; (void)s; }
void SmbF03Keys(SMBF03 *S, int Keys) { (void)S; (void)Keys; }
void SmbF03Refresh(SMBF03 *S) { (void)S; }
void SmbF03Settle(SMBF03 *S) { (void)S; }
void SmbF03Reset(SMBF03 *S, SMBF03_OUT Out) { memset(S, 0, sizeof(*S)); S->Out = Out; f03_due = 0; }
void SmbF03Found(SMBF03 *S, wh_u16 Query, wh_u16 Data, wh_u32 Irq)
{
    S->Query = Query; S->Data = Data; S->Irq = Irq; f03_due = f03_owes;
}
int RmiF03Again(const RMIF03 *F) { (void)F; return 0; }
void RmiF03Unasked(RMIF03 *F) { (void)F; }
void RmiF03Hush(RMIF03 *F) { (void)F; }
void RmiF03Stalled(RMIF03 *F) { (void)F; }
void RmiF03Empty(RMIF03 *F) { (void)F; }
int RmiF03Doubt(const RMIF03 *F) { (void)F; return 0; }
int RmiF03ReplayPending(const RMIF03 *F) { (void)F; return 0; }
int SmbF03Ask(SMBF03 *S) { (void)S; return 0; }
int SmbF03Due(const SMBF03 *S) { (void)S; return f03_due; }
wh_u32 SmbF03Setup(SMBF03 *S, const RMIF03_BUS *Bus)
{
    wh_u32 bits;

    f03_due = 0; ++f03_runs;
    fail_write = f03_mask_fails;          /* the next register write: F01's mask */
    /* as the transport does: the attention on, then the status read, which
       takes what the pad's own functions had pending */
    if (Bus->Listen(Bus->Ctx, 1)) return 0;
    (void)Bus->Attend(Bus->Ctx, &bits);
    fail_write = f03_second_fails;
    return f03_works ? 0x40 : 0;    /* the page table mock gives F03 no bit */
}
static unsigned f03_read_len, f03_reset_in_feed;   /* a stick that resets in what is fed */
wh_u8 SmbF03Read(const SMBF03 *S, wh_u16 *Address) { (void)S; *Address = 0x100; return (wh_u8)f03_read_len; }
void SmbF03Feed(SMBF03 *S, const wh_u8 *Obs, wh_u32 Length)
{
    (void)S; (void)Length;
    if (!Obs) ++f03_queued;
    else ++f03_fed;
    if (f03_reset_in_feed) f03_due = 1;
}
void SmbF03Lost(SMBF03 *S) { (void)S; }
static int f03_active, status_stick_used;
int SmbF03Activity(SMBF03 *S) { (void)S; return f03_active; }
void hid_status_stick_activity(unsigned f) { if (f == HID_SMB_DIAG) ++status_stick_used; }
void SmbF03Pad(SMBF03 *S, int dx, int dy, int dz, int dw, int Buttons) { S->Out(dx, dy, dz, dw, Buttons); }

static unsigned refused_step, refused_reason;
static struct ptp_contact contact;
static int contact_count, contact_buttons;

/* The input event and the Appy poll coming in the middle of a start. */
static int nest_poll;
static unsigned nested, nested_io;
static void poll_within(void)
{
    unsigned before = writes + reads;
    nest_poll = 0;
    millis += 10;
    smbtp_poll_event();
    millis += 10;
    smbtp_poll();
    ++nested;
    if (writes + reads != before) ++nested_io;
}

static void transfer(void)
{
    unsigned cmd, index;
    u16 reg;
    if (nest_poll) poll_within();
    cmd = regs[HSTCMD];
    index = cmd & 7;
    reg = rmi_map[index][0] | ((u16)rmi_map[index][1] << 8);
    regs[HSTSTS] = ST_INTR;
    if (fail_write && cmd < 0x80 && !(regs[HSTADD] & 1)) {
        fail_write = 0;
        regs[HSTSTS] = ST_DEVERR;
        return;
    }
    if (cmd == 0xfd) {
        ++setups;
        if (fail_setup) regs[HSTSTS] = ST_DEVERR;
        regs[HSTDAT0] = 2;
    } else if (cmd >= 0x80) {
        memcpy(rmi_map[index], fifo, 4);
    } else if (regs[HSTADD] & 1) {
        regs[HSTDAT0] = rmi_map[index][2];
        memset(fifo, 0, sizeof(fifo));
        switch (reg) {
        case 0xe9:
            fifo[2] = 0x20; fifo[3] = 0x30; fifo[4] = 1; fifo[5] = 1;
            break;
        case 0xe3:
            if (has_f03) { fifo[0] = 0x40; fifo[3] = 0x50; fifo[5] = 3; }
            break;
        case 0xdd:
            if (has_sensor) {
                fifo[0] = 0x60; fifo[2] = 0x70; fifo[3] = 0x80; fifo[4] = 1; fifo[5] = 0x11;
            }
            break;
        case 0x30: /* F01 device status */
            if (fail_ds) regs[HSTSTS] = ST_DEVERR;
            break;
        case 0x31: /* F01 interrupt status */
            if (fail_poll) {
                ++poll_failures;
                regs[HSTSTS] = ST_DEVERR;
            } else {
                fifo[0] = (u8)(status_base | status_extra);
                status_extra = 0;
            }
            break;
        case 0xd7: /* F30 after the sensor: one interrupt, bit 2 */
            if (has_f30) { fifo[0] = 0x90; fifo[3] = 0xa0; fifo[4] = 1; fifo[5] = 0x30; }
            break;
        case 0x90:
            fifo[1] = 3;            /* three GPIOs */
            break;
        case 0xa0:
            ++gpio_reads;
            if (gpio_fail_after && !--gpio_fail_after) regs[HSTSTS] = ST_DEVERR;
            else fifo[0] = gpio_level;
            break;
        case 0x40:
        case 0x52:
            ++f03_io;
            break;
        case 0x60:
            fifo[1] = 0x10;
            break;
        case 0x76:
            fifo[1] = fifo[3] = 1;
            break;
        case 0x80: /* F11 absolute report: one finger at (123, 69) */
            if (fail_sensor) {
                --fail_sensor;
                regs[HSTSTS] = ST_DEVERR;
                break;
            }
            if (!finger_up) { fifo[0] = 1; fifo[1] = 7; fifo[2] = 4; fifo[3] = 0x5b; }
            break;
        }
    } else if (reg == 0x50) {
        ++f03_io;
    }
}

/* Let the original unbounded loops escape, after enough reads to detect
   that they relied on the clock. The model does not advance during delays. */
u32 plat_ms(void) { return fixture ? millis : reads > 200000 ? 100 : 0; }
u32 irq_save(void) { return 0; }
void irq_restore(u32 f) { (void)f; }
void plat_udelay(u32 us) { (void)us; }
void strlcpy(char *dest, const char *src, u32 n)
{
    if (!n) return;
    while (--n && *src) *dest++ = *src++;
    *dest = 0;
}
u8 inb(u16 port)
{
    unsigned reg = port - smb;
    ++reads;
    if (!fixture) return status;
    if (reg == HSTCNT) cursor = 0;
    return reg == BLKDAT ? fifo[cursor++] : regs[reg];
}
void outb(u16 port, u8 value)
{
    unsigned reg = port - smb;
    ++writes;
    if (!fixture) {
        if (reg == HSTCNT && value == 2) ++kills;
    } else if (reg == HSTSTS) {
        regs[reg] = 0;
    } else if (reg == BLKDAT) {
        fifo[cursor++] = value;
    } else {
        regs[reg] = value;
        if (reg == HSTCNT && (value & CNT_START)) transfer();
    }
}
int plat_smbus_allowed(u32 bdf, u16 port) { return fixture && bdf == 0xfb && port == 0x1000; }
int pci_fill(struct pcidev *p, int b, int d, int f)
{
    if (!fixture || b || d != 31 || f != 3) return -1;
    memset(p, 0, sizeof(*p));
    p->dev = d; p->fn = f; p->vendor = 0x8086; p->cls = 0x0c; p->sub = 5;
    return 0;
}
u32 pci_rd32(int b, int d, int f, int o)
{
    return fixture && !b && d == 31 && f == 3 ? (o == 0x20 ? 0x1001 : 1) : 0;
}
u8 pci_rd8(int b, int d, int f, int o) { return (u8)pci_rd32(b, d, f, o); }
void pci_wr8(int b, int d, int f, int o, u8 v) { (void)pci_rd32(b, d, f, o); (void)v; }
void pci_enable(struct pcidev *p, int m, int i, int b) { (void)p; (void)m; (void)i; (void)b; }
void ptp_free(struct ptp *p) { (void)p; }
void vxd_release_aux_buttons(void) { if (!smbtp_active()) released++; }
struct ptp *ptp_new_abs(s32 x1, s32 x2, s32 y1, s32 y2, u32 x, u32 y,
                        void (*out)(int, int, int, int, int))
{
    (void)x1; (void)x2; (void)y1; (void)y2; (void)x; (void)y; (void)out;
    return fixture ? (struct ptp *)&evidence : NULL;
}
void ptp_contacts(struct ptp *p, const struct ptp_contact *c, int n, int b)
{
    (void)p;
    ++reports;
    contact_count = n;
    contact_buttons = b;
    if (n == 1) contact = c[0];
}
static unsigned resets;
void ptp_reset_touch(struct ptp *p) { (void)p; ++resets; }
struct rdch_evidence *hid_diag_probe(unsigned f) { (void)f; return &evidence; }
void hid_diag_begin(unsigned f, unsigned i) { (void)f; (void)i; }
void mdelay(u32 ms) { (void)ms; }
void hid_snap_smb_inventory(unsigned kind, u32 bdf, u32 pci, unsigned address,
                            unsigned outcome, unsigned reason, const u8 *identity)
{
    (void)bdf; (void)pci; (void)address;
    if (kind == RDCH_SN_INV_SMB_ADDRESS) address_outcome = outcome;
    if (kind == RDCH_SN_INV_PASSTHROUGH) {
        pass_outcome = outcome;
        pass_reason = reason;
        if (identity) memcpy(identity_bytes, identity, 2);
    }
}
void hid_status_pad_start(unsigned f) { (void)f; }
void hid_status_pad_stop(unsigned f) { (void)f; }
static unsigned status_sticks, status_lost;
void hid_status_stick_lost(unsigned f) { if (f == HID_SMB_DIAG) ++status_lost; }
void hid_status_stick_found(unsigned f) { if (f == HID_SMB_DIAG) ++status_sticks; }
static int status_touching;
void hid_status_pad_activity(unsigned f, int touching) { if (f == HID_SMB_DIAG) status_touching = touching; }
void hid_diag_stop(unsigned f) { if (f == HID_SMB_DIAG) ++stops; }
void hid_diag_publish(unsigned f, unsigned s)
{
    if (f == HID_SMB_DIAG && s == RDCH_STATE_DECLINED) ++declines;
}
void hid_diag_controller(unsigned f, unsigned r, u32 v) { (void)f; (void)r; (void)v; }
void hid_diag_query(unsigned f, unsigned op, unsigned addr, const u8 *data, unsigned len)
{
    (void)f; (void)op; (void)addr; (void)data; (void)len;
}
void hid_diag_report(unsigned f, const u8 *data, unsigned len) { (void)f; (void)data; (void)len; }
int hid_diag_refuse(unsigned f, unsigned step, unsigned reason, u32 st, u32 detail,
                    u32 detail2, u32 flags, u32 waited, u32 limit)
{
    if (f == HID_SMB_DIAG) {
        ++refusals;
        refused_step = step;
        refused_reason = reason;
    }
    (void)st; (void)detail;
    (void)detail2; (void)flags; (void)waited; (void)limit;
    return 0;
}

static int test_f03_setup(unsigned works)
{
    unsigned before_reports, before_writes, runs;
    unsigned queued = f03_queued, sticks, lost;
    int held, ran, ok;

    sticks = status_sticks;
    lost = status_lost;
    has_sensor = has_f03 = 1;
    f03_works = works;
    pass_outcome = pass_reason = 0;
    if (smbtp_start(T_SYN, 0x2c, NULL)) return 0;
    if (status_lost == lost) return 0;      /* a start or a recovery closes the stick: not listed */
    runs = f03_runs;
    before_reports = reports;
    before_writes = writes;
    held = !pass_outcome && smbtp_appy_wanted();
    smbtp_poll_event();                     /* the pad waits for application time */
    held = held && f03_runs == runs && reports == before_reports && writes == before_writes;
    smbtp_poll();
    ran = f03_runs == runs + 1 && !smbtp_appy_wanted() &&
          pass_outcome == (works ? RDCH_SN_INV_TAKEN : RDCH_SN_INV_NOT_TAKEN) &&
          pass_reason == (works ? 0 : RDCH_REASON_SMBUS_F03_NOT_OPEN) &&
          f03_queued == queued + works;
    pass_outcome = 0;
    f03_due = 1;                            /* a stick that reset itself */
    smbtp_poll();
    ran = ran && f03_runs == runs + 2 && !pass_outcome;     /* one row for a start */
    /* the stick is reported to the status answer while it streams, and only then */
    ran = ran && (works ? status_sticks > sticks : status_sticks == sticks);
    lost = status_lost;
    f03_works = 0;                          /* it resets again and the set-up fails */
    f03_due = 1;
    smbtp_poll();
    ran = ran && status_lost == lost + 1;
    f03_works = works;
    if (works) {
        /* a reset among what the set-up drains: not listed until the next set-up */
        sticks = status_sticks;
        lost = status_lost;
        f03_reset_in_feed = 1;
        f03_due = 1;
        smbtp_poll();
        ran = ran && status_sticks == sticks && status_lost > lost;
        f03_reset_in_feed = 0;
        smbtp_poll();
        ran = ran && status_sticks == sticks + 1;
        /* a reset seen while the pad is served takes the row away at once */
        lost = status_lost;
        f03.Irq = 0x40;
        f03_read_len = 1;
        f03_reset_in_feed = 1;
        status_extra = 0x40;                /* the stick's interrupt */
        millis += 10;
        smbtp_poll_event();
        ran = ran && status_lost > lost;
        f03_read_len = f03_reset_in_feed = 0;
        smbtp_poll();
    }
    {
        /* the stick in use reaches its own row of Status, and only then */
        unsigned used = status_stick_used;

        millis += 10;
        smbtp_poll();
        ran = ran && status_stick_used == used;
        f03_active = 1;
        millis += 10;
        smbtp_poll();
        ran = ran && status_stick_used == used + 1;
        f03_active = 0;
    }
    ok = held && ran;
    smbtp_stop();
    printf("%s: SMBus F03 set-up at Appy time (%s): pad passed by %d, run and recorded %d\n",
           ok ? "PASS" : "FAIL", works ? "stick" : "no stick", held, ran);
    return ok;
}

/* The stick streams and F01 does not take its interrupt: the stick is off and
   nothing it sent with its ACK goes out. */
static int test_f03_mask_fails(void)
{
    unsigned queued = f03_queued;
    int ok;

    has_sensor = has_f03 = f03_works = f03_mask_fails = 1;
    pass_outcome = pass_reason = 0;
    ok = !smbtp_start(T_SYN, 0x2c, NULL);
    smbtp_poll();
    ok = ok && !fail_write && f03_queued == queued &&
         pass_outcome == RDCH_SN_INV_NOT_TAKEN;
    f03_mask_fails = 0;
    smbtp_stop();
    printf("%s: SMBus F03 interrupt not enabled: nothing goes out\n", ok ? "PASS" : "FAIL");
    return ok;
}

/* A finger lands as the F03 set-up starts, and its status read takes the
   sensor's interrupt: the next poll reads the data anyway. */
static int test_f03_resync(void)
{
    u8 base = status_base;
    unsigned before;
    int ok;

    has_sensor = has_f03 = f03_works = 1;
    f03_owes = 1;
    finger_up = 1;
    if (smbtp_start(T_SYN, 0x2c, NULL)) return 0;
    millis += 10;
    smbtp_poll();                           /* the set-up, at application time */
    millis += 10;
    smbtp_poll();
    ok = contact_count == 0;
    finger_up = 0;
    status_base = 0;                        /* no edge tells of it again */
    f03_due = 1;
    before = reports;
    millis += 10;
    smbtp_poll();                           /* the set-up again */
    millis += 10;
    smbtp_poll();
    ok = ok && reports > before && contact_count == 1;
    status_base = base;
    smbtp_stop();
    printf("%s: SMBus F03 set-up: the data its status read took is read again\n", ok ? "PASS" : "FAIL");
    return ok;
}

/* The transport put the stick's interrupt on before it streamed: no second
   write whose fault would cost the stick. */
static int test_f03_one_enable(void)
{
    unsigned queued = f03_queued;
    int ok;

    has_sensor = has_f03 = f03_works = f03_second_fails = 1;
    pass_outcome = pass_reason = 0;
    ok = !smbtp_start(T_SYN, 0x2c, NULL);
    smbtp_poll();
    ok = ok && f03_queued == queued + 1 && pass_outcome == RDCH_SN_INV_TAKEN;
    /* a stick that reset itself: the set-up again finds its interrupt on */
    f03_second_fails = 0;
    f03_due = 1;
    millis += 10;
    smbtp_poll();
    f03_mask_fails = 1;
    f03_due = 1;
    queued = f03_queued;
    millis += 10;
    smbtp_poll();
    ok = ok && f03_queued == queued + 1;
    f03_mask_fails = 0;
    fail_write = 0;
    smbtp_stop();
    printf("%s: SMBus F03 stick streaming: its interrupt is written once\n", ok ? "PASS" : "FAIL");
    return ok;
}

/* The device status fails while the pad's data is owed: the stick's block,
   whose attention is used up, is read all the same. */
static int test_f03_status_late(void)
{
    unsigned fed, buttons, before;
    int ok;

    has_sensor = has_f03 = has_f30 = 1;
    f03_owes = 0;
    ok = !smbtp_start(T_SYN, 0x2c, NULL);
    f03.Irq = 0x40;
    f03_read_len = 1;
    status_extra = 0x40;
    sensor_resync = 1;
    fail_ds = 1;
    fed = f03_fed;
    buttons = gpio_reads;
    before = reports;
    gpio_level = 0xFB;                      /* the pad is pressed */
    rmi_resample = 1;                       /* as the set-up's status read leaves it */
    millis += 10;
    smbtp_poll();
    ok = ok && f03_fed == fed + 1 && gpio_reads == buttons + 1;
    /* the press is reported, and the status is still to be read */
    ok = ok && reports == before + 1 && contact_buttons && sensor_resync;
    gpio_level = 0xFF;
    fail_ds = has_f30 = 0;
    f03_read_len = 0;
    smbtp_stop();
    printf("%s: SMBus F03 block read behind a failed device status\n", ok ? "PASS" : "FAIL");
    return ok;
}

static int test_event_poll(void)
{
    unsigned initial_reports = reports;
    int ok;

    if (smbtp_start(T_SYN, 0x2c, NULL)) {
        puts("FAIL: SMBus event contact fixture could not start the pad");
        return 0;
    }
    millis += 10;
    smbtp_poll();
    /* the sensor is 256 high and counts Y upwards: raw 69 is 187 from the top */
    ok = reports == initial_reports + 1 && contact_count == 1 &&
         contact.id == 0 && contact.x == 123 && contact.y == 187 && !contact_buttons;

    millis += 10;
    smbtp_poll_event();
    ok = ok && reports == initial_reports + 2 && contact_count == 1 &&
         contact.id == 0 && contact.x == 123 && contact.y == 187 && !contact_buttons;
    smbtp_stop();
    return ok;
}

/* No poll touches the bus while the pad is being set up; polls work after. */
static int test_poll_in_setup(void)
{
    unsigned initial_reports = reports;
    int ok;

    nested = nested_io = 0;
    nest_poll = 1;
    ok = !smbtp_start(T_SYN, 0x2c, NULL);
    ok = ok && nested == 1 && !nested_io && reports == initial_reports;
    millis += 10;
    smbtp_poll_event();
    ok = ok && reports == initial_reports + 1;
    smbtp_stop();
    printf("%s: SMBus polls leave a pad that is being set up alone\n", ok ? "PASS" : "FAIL");
    return ok;
}

/* A button held through a pad reset, whose first level read after the
   recovery fails, stays held until a valid read reports a change. */
static int test_held_button_recovery(void)
{
    int i, pressed, release, lost, held, retried;
    unsigned before;

    has_f30 = 1;
    gpio_level = 0xFF;
    if (smbtp_start(T_SYN, 0x2c, NULL)) {
        puts("FAIL: SMBus held button fixture could not start the pad");
        has_f30 = 0;
        return 0;
    }
    gpio_level = 0xFE;              /* left pressed */
    status_extra = 4;
    millis += 10;
    smbtp_poll();
    pressed = contact_buttons == 1;
    /* The release interrupt comes, its level read fails; the next poll has
       no interrupt bits at all. */
    gpio_level = 0xFF;
    status_extra = 4;
    gpio_fail_after = 1;
    millis += 10;
    smbtp_poll_event();
    release = contact_buttons == 1;
    status_base = 0;
    millis += 10;
    smbtp_poll_event();
    release = release && !contact_buttons;
    status_base = 2;
    gpio_level = 0xFE;
    status_extra = 4;
    millis += 10;
    smbtp_poll();
    pressed = pressed && contact_buttons == 1;
    /* A reset with the button held: 20 failures, then the recovery, whose
       level read fails. */
    fail_poll = 1;
    for (i = 0; i < 20; ++i) {
        millis += 10;
        smbtp_poll_event();
    }
    fail_poll = 0;
    gpio_fail_after = 2;            /* setup's mask read answers, the next fails */
    before = resets;
    millis += 10;
    smbtp_poll();
    /* The unknown sample retains the last level. */
    lost = smbtp_active() && !gpio_fail_after && resets == before + 1 && contact_buttons == 1;
    /* A change comes with no interrupt bits and a failed sensor read.
       The next poll publishes the release. */
    gpio_level = 0xFF;
    status_base = 0;
    fail_sensor = 1;
    millis += 10;
    smbtp_poll_event();
    retried = !fail_sensor && contact_buttons == 1;
    millis += 10;
    smbtp_poll_event();
    held = !contact_buttons;
    /* A missed read of an unchanged level: the zero-IRQ poll that reads it
       again publishes nothing and ends the retry; the next skips GPIO. */
    status_extra = 4;
    gpio_fail_after = 1;
    millis += 10;
    smbtp_poll_event();
    status_base = 0;
    {
        unsigned r0 = gpio_reads, c0 = reports;
        millis += 10;
        smbtp_poll_event();
        retried = retried && gpio_reads == r0 + 1 && reports == c0;
        millis += 10;
        smbtp_poll_event();
        retried = retried && gpio_reads == r0 + 1 && reports == c0;
    }
    status_base = 2;
    smbtp_stop();
    has_f30 = 0;
    printf("%s: SMBus button level after failed reads: pressed %d release %d recovered %d retried %d held %d\n",
           pressed && release && lost && retried && held ? "PASS" : "FAIL",
           pressed, release, lost, retried, held);
    return pressed && release && lost && retried && held;
}

static int test_event_recovery(int setup_fails)
{
    unsigned initial_setups, initial_stops, initial_refusals, initial_declines, initial_resets;
    unsigned initial_released, initial_reports, before_reads, before_writes, i;
    int idle, deferred, quiet, recovered, once;

    if (smbtp_start(T_SYN, 0x2c, NULL)) {
        puts("FAIL: SMBus event recovery fixture could not start the pad");
        return 0;
    }
    initial_setups = setups;
    initial_stops = stops;
    initial_refusals = refusals;
    initial_declines = declines;
    initial_released = released;
    initial_reports = reports;
    initial_resets = resets;
    poll_failures = 0;
    /* A contact was down when the pad stopped answering. */
    status_touching = 1;
    fail_poll = 1;
    fail_setup = setup_fails;
    idle = !smbtp_appy_wanted();
    for (i = 0; i < 20; ++i) {
        millis += 10;
        smbtp_poll_event();
    }
    deferred = poll_failures == 20 && smbtp_active() && setups == initial_setups &&
               stops == initial_stops && released == initial_released &&
               refusals == initial_refusals && declines == initial_declines &&
               reports == initial_reports && idle && smbtp_appy_wanted();
    before_reads = reads;
    before_writes = writes;
    for (i = 0; i < 3; ++i) {
        millis += 10;
        smbtp_poll_event();
    }
    quiet = reads == before_reads && writes == before_writes;

    /* The bus can answer setup again, or also reject the version probe. */
    fail_poll = 0;
    smbtp_poll();
    /* A successful recovery resets the engine; no button is held. */
    recovered = setups == initial_setups + 1 && reports == initial_reports + !setup_fails &&
                resets == initial_resets + !setup_fails &&
                stops == initial_stops + setup_fails &&
                released == initial_released + setup_fails &&
                refusals == initial_refusals + setup_fails &&
                declines == initial_declines + setup_fails &&
                smbtp_active() == !setup_fails && !smbtp_appy_wanted() &&
                (setup_fails || !status_touching) &&
                (!setup_fails || (refused_step == RDCH_STEP_HANDOFF &&
                                  refused_reason == RDCH_REASON_SMBUS_NO_ANSWER));
    before_reads = reads;
    before_writes = writes;
    millis += 10;
    smbtp_poll_event();
    millis += 10;
    smbtp_poll();
    once = setups == initial_setups + 1 && stops == initial_stops + setup_fails &&
           released == initial_released + setup_fails &&
           refusals == initial_refusals + setup_fails && declines == initial_declines + setup_fails &&
           (setup_fails ? reads == before_reads && writes == before_writes :
                          reports == initial_reports + 3);

    fail_setup = 0;
    smbtp_stop();
    printf("%s: SMBus event defers recovery (%s setup): threshold %d quiet %d Appy %d once %d\n",
           deferred && quiet && recovered && once ? "PASS" : "FAIL",
           setup_fails ? "failed" : "successful", deferred, quiet, recovered, once);
    return deferred && quiet && recovered && once;
}

int main(void)
{
    int get, run, retired, event, recovered, refused, held, setup;
    smb = 0x1000;
    status = ST_BUSY;
    get = host_get() == -1 && reads <= 200000;
    printf("%s: SMBus host_get gives up with a frozen clock\n", get ? "PASS" : "FAIL");
    reads = 0;
    status = 0;
    run = host_run(CNT_BYTE) == -1 && reads <= 200000 && kills == 1;
    printf("%s: SMBus host_run kills a stalled transaction with a frozen clock\n", run ? "PASS" : "FAIL");
    smb_bdf = 0xFB;
    kind = T_ELAN;
    pad = (struct ptp *)&evidence;
    smbtp_retire_owner(smb_bdf);
    retired = !smbtp_active() && released == 1;
    printf("%s: SMBus owner retirement releases buttons after the route is quiet\n",
           retired ? "PASS" : "FAIL");
    fixture = has_sensor = has_f03 = 1;
    if (smbtp_start(T_SYN, 0x2c, NULL) || f03_io ||
        address_outcome != RDCH_SN_INV_RMI4 || pass_outcome || !smbtp_appy_wanted()) {
        puts("FAIL: SMBus start leaves F03 to application time");
        retired = 0;
    }
    {
        has_sensor = pass_outcome = f03_io = 0;
        if (!smbtp_start(T_SYN, 0x2c, NULL) || f03_io ||
            pass_outcome != RDCH_SN_INV_NOT_TAKEN ||
            pass_reason != RDCH_REASON_SMBUS_F03_NOT_OPEN ||
            identity_bytes[0] || identity_bytes[1]) {
            puts("FAIL: F03 has its own outcome and reason when the sensor is unavailable");
            retired = 0;
        }
    }
    has_f03 = pass_outcome = f03_io = 0;
    if (!smbtp_start(T_SYN, 0x2c, NULL) || f03_io || pass_outcome) {
        puts("FAIL: absent F03 does not produce a row");
        retired = 0;
    }
    retired = test_f03_setup(1) && retired;
    retired = test_f03_setup(0) && retired;
    retired = test_f03_mask_fails() && retired;
    retired = test_f03_one_enable() && retired;
    retired = test_f03_resync() && retired;
    retired = test_f03_status_late() && retired;
    has_sensor = has_f03 = 1;
    f03_owes = 0;
    event = test_event_poll();
    printf("%s: SMBus event and Appy deliver the same contact\n", event ? "PASS" : "FAIL");
    recovered = test_event_recovery(0);
    refused = test_event_recovery(1);
    held = test_held_button_recovery();
    setup = test_poll_in_setup();
    return !(get && run && retired && event && recovered && refused && held && setup);
}
