/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfall9x.c - host fixture of the 9x layer's way back to PS/2 after a failed
 * switch to SMBus. The real ps2.c and ps2tp.c run against the Synaptics pad
 * of ps2model.h; the SMBus side is a stub that fails. A pad it reached answers
 * nothing on PS/2 until a reset.
 */
#include "tp.h"
#include "hidlog.h"
#include "vxddiag.h"
#include "coexist.h"
#include "vxd.h"
#include "ps2model.h"

/* 1: the switch to SMBus took the pad off PS/2; only a reset brings it back */
static int off_ps2, smb_reaches, smb_fails = 1, smb_starts;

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
int hid_coexist_allowed(enum hid_function fn) { (void)fn; return 1; }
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
static int open_routes;
static void (*kbc_stray)(u8);
static void (*kbc_kbd_sink)(const u8 *, int);
static int aux_cmd(u8 c)
{
    if (off_ps2) {
        if (c != 0xFF) {
            on = op = 0;
            return -1;
        }
        off_ps2 = 0;
    }
    return io_cmd(c);
}
static int kbc_read(int aux, u32 ms)
{
    int b = off_ps2 ? -1 : io_read(ms);
    (void)aux;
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
int kbc_aux_sample(u8 *status, u8 *byte) { (void)status; (void)byte; return 0; }
wh_s32 wh_ps2_read_aux(wh_u32 port, wh_u8 *byte) { (void)port; (void)byte; return WH_IDLE; }
static u8 inb(u16 port) { (void)port; return 0; }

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
static int smbtp_start(int k, u8 a, void (*o)(int, int, int, int, int))
{
    (void)k; (void)a; (void)o;
    smb_starts++;
    if (smb_reaches) off_ps2 = 1;
    return smb_fails ? -1 : 0;
}
static int smbtp_active(void) { return 0; }
static int smbtp_reached(void) { return smb_reaches; }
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

static void plug(int reaches, int refuses_reset)
{
    if (ps2_on) ps2_release();
    ps2tp_new_device();
    model = 1;
    guest_model = 1;
    off_ps2 = on = op = argfor = e8n = e6n = mode = agm = streaming = 0;
    guest_queries = guest_enables = guest_nread = reset_attempts = 0;
    reset_refused = refuses_reset;
    smb_reaches = reaches;
    smb_starts = open_routes = 0;
    now_us += 5000000;
}

int main(void)
{
    u8 address;
    int resets;

    plug(0, 0);
    ok(!ps2_start(12) && ps2_id == 5 && streaming && mode && smb_starts == 1,
       "not reached: the pad is enabled as it was set up");
    ok(ps2tp_clickpad(), "the model pad says it is a clickpad");
    resets = reset_attempts;

    plug(1, 0);
    ok(!ps2_start(12) && smb_starts == 1, "reached: the switch to SMBus was tried once");
    ok(ps2_id == 5 && !off_ps2 && streaming && mode && ps2tp_kind(&address) == 1 && address == 0x2C && !open_routes,
       "reached: the pad is set up again and enabled on PS/2");
    ok(reset_attempts > resets, "reached: a reset that a pad not reached does not get");
    ps2_recover_smbus(0, 1);
    ok(ps2_on && ps2_id == 5 && smb_starts == 1, "reached: a poll with the grant does not switch again");
    ok(guest_queries && guest_enables == 1, "reached: the TrackPoint behind the pad is enabled");

    plug(1, 1);
    ok(ps2_start(12) && !ps2_on && reset_attempts >= 1 && !open_routes,
       "reached, reset refused: the start ends and the port is closed");

    printf("smbus fallback: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
