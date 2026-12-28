/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tgate9x.c - host fixture of the FocalTech gate in the 9x and Windows 3.x
 * layer (record 0027 section 3.2) and of the absolute route of the Lifebook
 * touch screen (section 7). The real ps2.c, ps2tp.c and PS/2 core run against
 * an 8042 with the scripted device of focaldev.h on its aux port.
 */
#define irq_save tp_irq_save
#define irq_restore tp_irq_restore
#include "tp.h"
#undef irq_save
#undef irq_restore
/* the interrupt flag: how long it stays off, and what runs when it is on */
static int masked;
static u32 masked_at, longest_us;
static void interrupts_on(void);
static u32 irq_save(void)
{
    u32 f = !masked;

    if (f) masked_at = now_us;
    masked = 1;
    return f;
}
static void irq_restore(u32 f)
{
    if (!f || !masked) return;
    if (now_us - masked_at > longest_us) longest_us = now_us - masked_at;
    masked = 0;
    interrupts_on();
}
#include "hidlog.h"
#include "vxddiag.h"
#include "coexist.h"
#include "vxd.h"
#include "focaldev.h"

/* ---- diagnostics ---- */
static struct rdch_evidence evidence;
static unsigned refused, published;
const struct rdch_log_head *hid_log_head(void) { return NULL; }
int rdch_log_allows(const struct rdch_log_head *h, rdch_u32 l) { (void)h; (void)l; return 0; }
void hid_log_emit(const char *line, int n) { (void)line; (void)n; }
struct rdch_evidence *hid_diag_probe(unsigned fn) { (void)fn; return &evidence; }
void hid_diag_query(unsigned f, unsigned o, unsigned a, const u8 *d, unsigned n)
{ (void)f; (void)o; (void)a; (void)d; (void)n; }
void hid_snap_ps2_passthrough(unsigned o, unsigned r, const u8 *i) { (void)o; (void)r; (void)i; }
void hid_diag_report(unsigned f, const u8 *d, unsigned n) { (void)f; (void)d; (void)n; }
int hid_diag_refuse(unsigned fn, unsigned step, unsigned reason, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f)
{
    (void)fn; (void)step; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    refused = evidence.reason = reason;
    return 0;
}
void hid_diag_aux_polling(void) { }
void hid_diag_aux_proven(void) { }
void hid_diag_aux_lost_edge(void) { }
void hid_diag_begin(unsigned fn, unsigned irq) { (void)fn; (void)irq; memset(&evidence, 0, sizeof(evidence)); refused = 0; }
void hid_diag_controller(unsigned f, unsigned r, u32 v) { (void)f; (void)r; (void)v; }
void hid_diag_publish(unsigned fn, unsigned state) { (void)fn; published = state; }
void hid_diag_stop(unsigned fn) { (void)fn; }
int hid_coexist_allowed(enum hid_function fn) { return fn != HID_SMBUS; }
int hid_ps2_refresh(void) { return 1; }
int hid_ps2_port_taken(void) { return 0; }

/* ---- the host identity ---- */
static char pnp_id[9], product[48];
#include "ps2priv.h"
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    if (port != PS2PAD_AUX_PORT || (!pnp_id[0] && !product[0])) return WH_ABSENT;
    strcpy(id->pnp[0], pnp_id);
    strcpy(id->product, product);
    return WH_OK;
}
static void ok(int c, const char *what);
#define check(c, w) ok((c), (w))
#include "vmmdev.h"
#undef check

/* ---- the engine: the first contact moves the pointer ---- */
struct ptp { int used, down; s32 x, y; void (*out)(void *, int, int, int, int, int, int); void *ctx; };
static struct ptp engine;
struct ptp *ptp_new_abs(s32 a, s32 b, s32 c, s32 d, u32 e, u32 f, void (*out)(int, int, int, int, int))
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)out; memset(&engine, 0, sizeof(engine)); engine.used = 1; return &engine; }
void ptp_free(struct ptp *p) { p->used = 0; }
void ptp_set_sink(struct ptp *p, void (*out)(void *, int, int, int, int, int, int), void *ctx) { p->out = out; p->ctx = ctx; }
void ptp_set_buttons(struct ptp *p, int s) { (void)p; (void)s; }
void ptp_contacts(struct ptp *p, const struct ptp_contact *c, int n, int buttons)
{
    p->out(p->ctx, 0, n && p->down ? c->x - p->x : 0, n && p->down ? c->y - p->y : 0, 0, 0, buttons);
    p->down = n != 0;
    if (n) { p->x = c->x; p->y = c->y; }
}
void ptp_relative(struct ptp *p, int b, int x, int y, int z) { (void)p; (void)b; (void)x; (void)y; (void)z; }
int ptp_physical_buttons(struct ptp *p) { (void)p; return 0; }
void ptp_cancel_tap(struct ptp *p) { (void)p; }
struct ptp_cfg ptp_cfg;
int ptp_pending(const struct ptp *p) { (void)p; return 0; }

/* ---- the 8042 ---- */
static FOCALDEV dev;
static int open_routes;
static void (*kbc_stray)(u8);
static void (*kbc_kbd_sink)(const u8 *, int);
static u32 bat_ms, bat_left;            /* a self test takes this long */
static unsigned aux_tries, gone_at = ~0U;       /* the device is pulled out behind this many bytes */
static int aux_cmd(u8 c)
{
    int tries, n, r = -1;

    for (tries = 0; tries < 2; tries++) {
        if (dev.writes >= gone_at) {
            aux_tries++;
            return -1;
        }
        fd_write(&dev, c);
        if (c == 0xFF) bat_left = bat_ms;
        for (n = 0; n < 16; n++) {
            r = fd_get(&dev);
            if (r < 0 || r == 0xFA || r == 0xFE || r == 0xFC) break;
            if (kbc_stray) kbc_stray((u8)r);
        }
        if (r != 0xFE) break;
    }
    return r == 0xFA ? 0 : -1;
}
static int kbc_read(int aux, u32 ms)
{
    int b;
    (void)aux;
    if (bat_left && dev.head - dev.tail == 2) { /* the acknowledgement is out, AA 00 are due */
        if (ms < bat_left) {
            bat_left -= ms;
            now_us += ms * 1000;
            return -1;
        }
        now_us += bat_left * 1000;
        bat_left = 0;
    }
    b = fd_get(&dev);
    if (b < 0) now_us += ms * 1000;
    return b;
}
static int io_read_aux(u32 ms) { return kbc_read(1, ms); }
static const struct ps2io kbc_io = { aux_cmd, io_read_aux };
static int kbc_begin(u8 *ccb) { *ccb = 0x32; open_routes++; return 0; }
int kbc_end_checked(u8 ccb, int aux) { (void)ccb; (void)aux; open_routes--; return 0; }
void kbc_restore_ccb(u8 ccb) { (void)ccb; open_routes--; }
int kbc_command_active(void) { return 0; }
int kbc_retry_rollback(void) { return 0; }
int kbc_aux_sample(u8 *status, u8 *byte)
{
    int b = fd_get(&dev);
    if (b < 0) return 0;
    *status = 0x21;
    *byte = (u8)b;
    return 1;
}
wh_s32 wh_ps2_read_aux(wh_u32 port, wh_u8 *byte)
{
    int b = fd_get(&dev);
    (void)port;
    if (b < 0) return WH_IDLE;
    *byte = (wh_u8)b;
    return WH_OK;
}
static u8 inb(u16 port) { return port == 0x64 && dev.tail != dev.head ? 0x21 : 0; }

#include "../ps2tp.c"
#define pkt relative_packet
#include "../ps2.c"
#undef pkt

/* ---- the VMM ---- */
void __cdecl thk_int15(void) { }
static void thk_hwint(void) { }
u32 __cdecl vmm_hook_v86_int(u32 n, void *f) { (void)n; (void)f; return 0; }
u32 __cdecl vmm_unhook_v86_int(u32 n, void *f) { (void)n; (void)f; return 0; }
static void vxd_input_init(void) { }
static u32 vpicd_virtualize(struct vid *v) { (void)v; return 1; }
static void vpicd_unmask(u32 h) { (void)h; }
static void vpicd_phys_eoi(u32 h) { (void)h; }
static void vpicd_force_default(u32 h) { (void)h; }
static u32 vmm_version(void) { return 0x400; }
static int smb_starts;
static int smbtp_start(int k, u8 a, void (*o)(int, int, int, int, int)) { (void)k; (void)a; (void)o; smb_starts++; return -1; }
static int smbtp_active(void) { return 0; }
static int smbtp_reached(void) { return 0; }
static void smbtp_stop(void) { }
void __cdecl thk_ps2_aux_timer(void) { }
void __cdecl thk_ps2_aux_event(void) { }
u32 __cdecl vtd_minimum(void) { return 1; }
int __cdecl vtd_begin_period(u32 ms) { (void)ms; return 1; }
void __cdecl vtd_end_period(u32 ms) { (void)ms; }
u32 __cdecl vtd_current_period(void) { return 1; }
static u32 vmm_set_timeout(u32 ms, void *f, u32 r) { (void)ms; (void)f; (void)r; return 1; }
static void vmm_cancel_timeout(u32 h) { (void)h; }
static u32 vmm_sys_vm(void) { return 1; }
static u32 vmm_priority_event(u32 p, u32 v, u32 f, u32 t, void *c, u32 r)
{ (void)p; (void)v; (void)f; (void)t; (void)c; (void)r; return 1; }

/* ---- the pointer ---- */
static int sum_x, sum_y, rel_n, abs_n, abs_x, abs_y, held;
static void vxd_ps2_mouse(int dx, int dy, int dz, int dw, int b)
{ (void)dz; (void)dw; sum_x += dx; sum_y += dy; rel_n++; held = b; }
void vxd_ps2_mouse_abs(int x, int y, int dz, int dw, int b)
{ (void)dz; (void)dw; abs_x = x; abs_y = y; abs_n++; held = b; }
static void vxd_mouse_release(void) { held = 0; }
void vxd_release_aux_buttons(void) { held = 0; }

static void ok(int c, const char *what)
{
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}
static void device(int family, const char *pnp, const char *system)
{
    if (ps2_on) ps2_release();
    ps2tp_new_device();
    fd_init(&dev, family);
    strcpy(pnp_id, pnp);
    strcpy(product, system);
    sum_x = sum_y = rel_n = abs_n = held = 0;
    open_routes = smb_starts = 0;
    now_us += 5000000;
}
/* An IRQ 12 that was latched before the set-up comes in its first window. */
static int latched, chained, open_transaction;
static void interrupts_on(void)
{
    unsigned waiting = dev.head - dev.tail;

    if (!latched || !open_transaction || !open_routes) return;
    latched = 0;
    if (ps2_hwint(ps2_irqh)) chained++;
    if (dev.head - dev.tail != waiting) chained++;
}
static void irq(void) { int n; for (n = 0; n < 200 && dev.tail != dev.head; n++) ps2_hwint(ps2_irqh); }
static void wire_bytes(const unsigned char *p, int n) { int i; for (i = 0; i < n; i++) fd_put(&dev, p[i]); }

#if PS2_FAM_FOCALTECH
static void healthy(void)
{
    unsigned char p[6];
    unsigned from;

    device(FD_FOCAL, "FLT0101", "");
    ok(!ps2_start(12) && ps2_id == 5 && !dev.bad && dev.enabled && !open_routes, "native: the family's set-up alone");
    ok(!strcmp(evidence.model, "FocalTech") && evidence.protocol == RDCH_PROTOCOL_PS2 && !refused &&
       published == RDCH_STATE_SERVED && !strcmp(ps2tp_name(), "FocalTech"), "native: the evidence names the pad");
    foc_touch(p, 1, 0);
    wire_bytes(p, 6);
    foc_abs(p, 1, 900, 900, 1, 1);
    wire_bytes(p, 6);
    foc_rel(p, 1, 30, 20, 0, 0, 0, 1);
    wire_bytes(p, 6);
    irq();
    ok(sum_x == 30 && sum_y == -20 && held == 1, "native: a finger moves the pointer");
    ps2_poll_enabled = 1;
    from = dev.nsent;
    ok(aux_program_poll_rate() == 0 && dev.nsent == from && dev.enabled, "native: polling asks for no other rate");
    ps2_poll_enabled = 0;
    from = dev.nsent;
    ps2_stop();
    ok(!ps2_on && fd_sent(&dev, from) == 0xFF && dev.nsent == from + 1, "native: the stop is a reset alone");
    ok(!ps2_start(12) && ps2_id == 5 && !dev.bad && !smb_starts, "native: a restart takes the same path");
}

/* the pad resets itself in the native mode */
static void native_reset(void)
{
    unsigned char p[6];
    unsigned from;

    device(FD_FOCAL, "FLT0101", "");
    ps2_start(12);
    foc_abs(p, 1, 900, 900, 1, 1);
    p[4] = 0xAA;
    p[5] = 0;
    now_us += 100000;
    wire_bytes(p, 6);
    irq();
    from = dev.nsent;
    now_us += 1000000;
    ps2_recover_smbus(0, 0);
    ok(held == 1 && ps2_id == 5 && dev.nsent == from, "native reset: AA 00 at the end of a packet is none");
    fd_self_reset(&dev);
    irq();
    now_us += 200000;
    ps2_recover_smbus(0, 0);
    ok(dev.nsent == from, "native reset: silence behind the reply is waited for");
    now_us += 200000;
    ps2_recover_smbus(0, 0);
    ok(ps2_on && ps2_id == 5 && dev.native && dev.enabled && !dev.bad && !held && !open_routes && dev.nsent > from,
       "native reset: the family's set-up runs again");
    from = dev.nsent;
    now_us += 1000000;
    ps2_recover_smbus(0, 0);
    ok(dev.nsent == from, "native reset: once");
}

static void failed_setup(void)
{
    unsigned at, served = 1, bare = 1, clean = 1, moves = 1, named = 1;

    for (at = 1; at < 23; at++) {
        device(FD_FOCAL, "FLT0102", "");
        dev.fail_at = (int)at;
        dev.fail_how = at & 1 ? FD_FAIL_REFUSE : FD_FAIL_SILENT;
        if (at == 22) {
            dev.fail_at = -1;
            dev.size_x = 0;
        }
        if (ps2_start(12) || ps2_id != 0 || ps2tp_gate() != PS2_GATE_OWNED_BARE || open_routes) served = 0;
        if (fd_sent(&dev, dev.nsent - 2) != 0xFF || fd_sent(&dev, dev.nsent - 1) != 0xF4 || !dev.enabled || dev.native) bare = 0;
        if (dev.bad) clean = 0;
        if (at < 21 && (refused != RDCH_REASON_PS2_PROTOCOL || published != RDCH_STATE_FALLBACK ||
                        strcmp(evidence.model, "FocalTech"))) named = 0;
        fd_motion(&dev, 6, 2, 1);
        fd_motion(&dev, 1, 1, 1);
        irq();
        if (sum_x != 7 || sum_y != -3 || held != 1) moves = 0;
    }
    ok(served, "failure: an idle device is recovered at every byte and kept bare");
    ok(bare, "failure: the recovery is a reset and an enable");
    ok(clean, "failure: no forbidden command from the start to the recovery");
    ok(moves, "failure: the plain three-byte path serves it");
    ok(named, "failure: the evidence names the pad and the refused protocol");
}

/* a self test that never comes, in the set-up, the recovery and the stop */
static void waits(void)
{
    device(FD_FOCAL, "FLT0101", "");
    dev.fail_at = 1;                            /* the reset of the family's set-up */
    dev.fail_how = FD_FAIL_TAIL;
    longest_us = 0;
    latched = open_transaction = 1;
    chained = 0;
    ok(!ps2_start(12) && !ps2_id && dev.enabled && !dev.bad, "waits: a missing self test ends in the bare mouse");
    ok(longest_us < 100000, "waits: no self test is waited for with the interrupts off");
    ok(!latched && !chained, "waits: an old interrupt leaves the replies alone");
    open_transaction = 0;
    dev.fail_at = (int)dev.writes;
    longest_us = 0;
    ps2_stop();
    ok(!ps2_on && longest_us < 100000, "waits: nor at the stop");
    ps2_release();
    /* a pad with a slow self test resets itself: the stop of the recovery waits as long
       as the set-up */
    device(FD_FOCAL, "FLT0101", "");
    ps2_start(12);
    fd_self_reset(&dev);
    irq();
    now_us += 500000;
    bat_ms = 1200;
    longest_us = 0;
    ps2_recover_smbus(0, 0);
    ok(ps2_on && ps2_id == 5 && !ps2_quiesced && dev.native && dev.enabled && longest_us < 100000,
       "waits: a slow self test passes the stop of the recovery");
    ps2_release();
    bat_ms = 0;
}

static void recovery(void)
{
    static const struct { int skip, how; const char *what; } steps[] = {
        { 1, FD_FAIL_REFUSE, "give up: a refused reset" },
        { 1, FD_FAIL_BAT, "give up: a failed self test" },
        { 1, FD_FAIL_ID, "give up: a wrong id" },
        { 2, FD_FAIL_SILENT, "give up: an unanswered enable" }
    };
    unsigned i, from;

    for (i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        device(FD_FOCAL, "FLT0103", "");
        dev.size_y = 0;
        ps2_start(12);
        now_us += 1000000;
        from = dev.nsent;
        /* the stop resets it once, then the bare set-up fails */
        dev.fail_at = (int)dev.writes + steps[i].skip;
        dev.fail_how = steps[i].how;
        fd_self_reset(&dev);
        irq();
        now_us += 50000;
        ps2_recover_smbus(0, 0);
        ok(!ps2_on && dev.nsent == from + (unsigned)steps[i].skip + 1 && !dev.bad && !open_routes &&
           refused == RDCH_REASON_PS2_NO_DEVICE, steps[i].what);
        now_us += 3000000;
        from = dev.nsent;
        ps2_recover_smbus(0, 0);
        ok(ps2_on && !ps2_id && fd_only_bare(&dev, from) && dev.enabled, "give up: the next attempt is bare as well");
    }
    device(FD_FOCAL, "FLT0103", "");
    cb->opts2 = OPT2_NOTP;
    ps2_start(12);
    cb->opts2 = 0;
    ok(ps2_on && !ps2_id && fd_only_bare(&dev, 0), "gate: without native pads reset and enable alone");
    ps2_poll_enabled = 1;
    from = dev.nsent;
    ok(aux_program_poll_rate() == 0 && dev.nsent == from, "bare: polling asks for no other rate");
    ps2_poll_enabled = 0;
}
#else
static void bare_gate(void)
{
    device(FD_FOCAL, "FLT0101", "");
    ok(!ps2_start(12) && !ps2_id && ps2tp_gate() == PS2_GATE_BARE && dev.nsent == 2 && fd_only_bare(&dev, 0),
       "bare: reset and enable are the whole set-up");
    fd_motion(&dev, 5, 0, 0);
    irq();
    ok(sum_x == 5, "bare: served as a plain mouse");
}
#endif

#if PS2_FAM_LIFEBOOK
/* A pad that takes its native set-up and refuses the enable behind it. */
static void refused_enable(void)
{
    static const int how[] = { FD_FAIL_REFUSE, FD_FAIL_SILENT };
    unsigned i, enable, served = 1;

    device(FD_LIFEBOOK, "PNP0F13", "LifeBook B142");
    ps2_start(12);
    enable = dev.writes - 1;
    ok(ps2_id == 5 && fd_sent(&dev, enable) == 0xF4, "enable: the last byte of the set-up");
    for (i = 0; i < 2; i++) {
        device(FD_LIFEBOOK, "PNP0F13", "LifeBook B142");
        dev.fail_at = (int)enable;
        dev.fail_how = how[i];
        if (ps2_start(12) || ps2_id != 4 || open_routes || dev.native || !dev.enabled ||
            fd_sent(&dev, enable + 1) != 0xFF || published != RDCH_STATE_FALLBACK) served = 0;
        fd_motion(&dev, 5, 0, 0);
        irq();
        if (sum_x != 5) served = 0;
    }
    ok(served, "enable: a pad that refuses it is reset and served as a plain mouse");
    device(FD_LIFEBOOK, "PNP0F13", "LifeBook B142");
    gone_at = enable;
    aux_tries = 0;
    ok(ps2_start(12) && !ps2_on && !open_routes && published == RDCH_STATE_DECLINED && aux_tries == 2,
       "enable: a device that is gone stays given up");
    gone_at = ~0U;
    ps2_release();
}
#endif

static void others(void)
{
    unsigned char p[3];

    device(FD_MOUSE, "PNP0F13", "");
    ok(!ps2_start(12) && ps2_id == 4 && dev.bad, "open: another mouse is set up as before");
    ps2_release();
    strcpy(pnp_id, "FLT0101");
    ok(ps2tp_gate() == PS2_GATE_OPEN, "gate: the answer stays with the device");
    ps2tp_new_device();
    ok(ps2tp_gate() == (PS2_FAM_FOCALTECH ? PS2_GATE_FOCALTECH : PS2_GATE_BARE), "gate: another device is asked about again");
#if PS2_FAM_LIFEBOOK
    refused_enable();
    device(FD_LIFEBOOK, "PNP0F13", "LifeBook B142");
    ok(!ps2_start(12) && ps2_id == 5 && dev.native && !strcmp(evidence.model, "Lifebook touch screen"),
       "touch screen: identified");
    life3(p, 512, 256, 1, 0);
    wire_bytes(p, 3);
    irq();
    ok(abs_n == 1 && !rel_n && abs_x == 32767 && abs_y == 49151 && held == 1, "touch screen: an absolute event with the press");
    p[0] = 0x08; p[1] = 3; p[2] = 0;
    wire_bytes(p, 3);
    irq();
    ok(rel_n == 1 && sum_x == 3 && held == 1, "touch screen: the pad's motion stays relative");
    life3(p, 0, 0, 0, 0);
    wire_bytes(p, 3);
    irq();
    ok(abs_n == 2 && abs_x == 32767 && !held, "touch screen: the lift");
    now_us += 100000;
    ps2tp_tick();
    ps2_release();
    ps2tp_set_abs(NULL);
    ok(ps2tp_prepare(&kbc_io) && !ps2tp_probe(&kbc_io, vxd_ps2_mouse), "touch screen: not served without an absolute route");
#else
    (void)p;
#endif
}

#if PS2_FAM_VMMOUSE
/* Record 0027 section 7: the queue read behind a packet, and the backdoor
   given back with the port. */
static void vmware(void)
{
    static const unsigned char p[3] = { 0x08, 0x01, 0x00 };

    Hypervisor = "VMwareVMware";
    memset(&Bd, 0, sizeof(Bd));
    Bd.present = 1;
    Bd.version = 0x3442554AUL;
    device(FD_MOUSE, "PNP0F13", "");
    ok(!ps2_start(12) && ps2_id == 5 && Bd.absolute && ps2tp_is_mouse() && !strcmp(ps2tp_name(), "VMware mouse"),
       "vmware: the VxD switches the absolute pointer on");
    record(0x20, 0x8000, 0x4000, 0);
    wire_bytes(p, 3);
    irq();
    ok(abs_n == 1 && abs_x == 0x8000 && abs_y == 0x4000 && held == 1, "vmware: a queued record is delivered");
    ps2_stop();
    ok(!Bd.enabled && Bd.disables == 1, "vmware: the stop switches it off");
    Hypervisor = NULL;
}
#endif

int main(void)
{
    u32 (*unused)(u32, struct crs *) = vxd_int15;
    (void)unused; (void)kbc_kbd_sink; (void)plat_mouse; (void)ev_reset; (void)mdelay; (void)kmalloc;
#if PS2_FAM_FOCALTECH
    healthy();
    native_reset();
    failed_setup();
    waits();
    recovery();
#else
    bare_gate();
#endif
    others();
#if PS2_FAM_VMMOUSE
    vmware();
#endif
    printf("%d failure(s)\n", fails);
    return fails != 0;
}
