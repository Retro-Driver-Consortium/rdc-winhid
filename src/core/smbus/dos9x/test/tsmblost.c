/* SPDX-License-Identifier: GPL-2.0-only */
/* The SMBus pad and stick of RDCHID.VXD over a model that loses transfers (rmimodel.h).
 * No argument: every single fault. "show": name so many outcomes of each kind. "show limit":
 * every pair of faults in the first "limit" transfers. Six numbers: one run (scenario,
 * phase, transfer, kind, transfer, kind). */
#include <stdio.h>
#include <stdlib.h>
#include "tvxdstub.h"
#include "usb.h"
#define HIDTRACE_H
#define HID_LOG(level, args) ((void)0)
#define HID_LOG_DEBUG(level, args) ((void)0)
u8 pci_rd8(int bus, int dev, int fn, int off);
void pci_wr8(int bus, int dev, int fn, int off, u8 value);
void pci_enable(struct pcidev *p, int mem, int io, int master);
#include "smbtp.c"
#include "smbf03.c"
#include "rmimodel.h"

static u8 hreg[32], blk[32];
static int cursor;
static struct rdch_evidence evidence;
u8 ps2tp_noscroll, ps2tp_noscroll_next, ps2tp_noask;
int ps2tp_no_scroll(int middle) { (void)middle; return ps2tp_noscroll; }
TP_SETTINGS ps2tp_stick_cfg;
int ps2tp_stick_buttons(void) { return 0; }
int ps2tp_clickpad(void) { return 1; }
u32 irq_save(void) { return 0; }
void irq_restore(u32 f) { (void)f; }
u32 plat_ms(void) { NowUs += 1; return NOW_MS; }
void plat_udelay(u32 us) { NowUs += us; }
void mdelay(u32 ms) { NowUs += ms * 1000ul; }
void strlcpy(char *d, const char *s, u32 n) { if (!n) return; while (--n && *s) *d++ = *s++; *d = 0; }

static int taken;                       /* the driver has the host */
u8 inb(u16 port)
{
    unsigned r = port - 0x1000;
    NowUs += 1;
    if (r == HSTSTS) {                                  /* reading it takes a free host */
        int busy = ModelBusy(!taken);
        if (!busy) taken = 1;
        return (u8)(hreg[0] | (busy ? ST_INUSE : 0));
    }
    if (r == HSTSTS + 1) { NowUs += 200; return 0; }    /* the wait's own look */
    if (r == HSTCNT) cursor = 0;
    if (r == BLKDAT) return blk[cursor++ & 31];
    return hreg[r & 31];
}
void outb(u16 port, u8 v)
{
    unsigned r = port - 0x1000;
    if (r == HSTSTS && (v & ST_INUSE)) taken = 0;
    NowUs += 1;
    if (r == HSTSTS) { hreg[0] &= (u8)~v; return; }
    if (r == BLKDAT) { blk[cursor++ & 31] = v; return; }
    hreg[r & 31] = v;
    if (r == HSTCNT && (v & CNT_START)) {
        int proto = v & 0x1C, rd = hreg[HSTADD] & 1, n = hreg[HSTDAT0], e;
        if (proto == CNT_BDATA) { mu8 b = 0; e = ModelTransfer(MT_VERSION, hreg[HSTCMD], &b, &n); hreg[HSTDAT0] = b; }
        else { e = ModelTransfer(rd ? MT_READ : MT_WRITE, hreg[HSTCMD], blk, &n); if (rd) hreg[HSTDAT0] = (u8)n; }
        hreg[0] = e ? ST_DEVERR : ST_INTR;
    }
}
int plat_smbus_allowed(u32 bdf, u16 port) { (void)bdf; (void)port; return 1; }
int pci_fill(struct pcidev *p, int b, int d, int f)
{
    if (b || d != 31 || f != 3) return -1;
    memset(p, 0, sizeof(*p));
    p->dev = d; p->fn = f; p->vendor = 0x8086; p->cls = 0x0c; p->sub = 5;
    return 0;
}
u32 pci_rd32(int b, int d, int f, int o) { (void)b; (void)d; (void)f; return o == 0x20 ? 0x1001 : 1; }
u8 pci_rd8(int b, int d, int f, int o) { return (u8)pci_rd32(b, d, f, o); }
void pci_wr8(int b, int d, int f, int o, u8 v) { (void)b; (void)d; (void)f; (void)o; (void)v; }
void pci_enable(struct pcidev *p, int m, int i, int b) { (void)p; (void)m; (void)i; (void)b; }

static void (*eng_out)(int, int, int, int, int);
static int eng_btn;
struct ptp *ptp_new_abs(s32 a, s32 b, s32 c, s32 d, u32 x, u32 y, void (*out)(int, int, int, int, int))
{ (void)a; (void)b; (void)c; (void)d; (void)x; (void)y; eng_out = out; eng_btn = 0; return (struct ptp *)&evidence; }
void ptp_free(struct ptp *p) { (void)p; }
void ptp_set_buttons(struct ptp *p, int s) { (void)p; (void)s; }
void ptp_contacts(struct ptp *p, const struct ptp_contact *c, int n, int b)
{ (void)p; (void)c; Seen.contacts = n; if (b != eng_btn) { eng_btn = b; eng_out(0, 0, 0, 0, b); } }
void ptp_reset_touch(struct ptp *p) { (void)p; Seen.contacts = 0; }
static void mouse(int dx, int dy, int dz, int dw, int b)
{ (void)dz; (void)dw; Seen.x += dx; Seen.y += dy; Seen.buttons = b; Seen.n++; }
void vxd_release_aux_buttons(void) { Seen.buttons = Seen.contacts = 0; }
struct rdch_evidence *hid_diag_probe(unsigned f) { (void)f; return &evidence; }
void hid_diag_begin(unsigned f, unsigned i) { (void)f; (void)i; }
void hid_snap_smb_inventory(unsigned k, u32 a, u32 b, unsigned c, unsigned d, unsigned e, const u8 *f)
{ (void)k; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void hid_status_pad_start(unsigned f) { (void)f; }
void hid_status_pad_stop(unsigned f) { (void)f; }
void hid_status_stick_lost(unsigned f) { (void)f; }
void hid_status_stick_found(unsigned f) { (void)f; }
void hid_status_stick_activity(unsigned f) { (void)f; }
void hid_status_pad_activity(unsigned f, int t) { (void)f; (void)t; }
void hid_diag_stop(unsigned f) { (void)f; }
void hid_diag_publish(unsigned f, unsigned s) { (void)f; (void)s; }
void hid_diag_controller(unsigned f, unsigned r, u32 v) { (void)f; (void)r; (void)v; }
void hid_diag_query(unsigned f, unsigned o, unsigned a, const u8 *d, unsigned l) { (void)f; (void)o; (void)a; (void)d; (void)l; }
void hid_diag_report(unsigned f, const u8 *d, unsigned l) { (void)f; (void)d; (void)l; }
int hid_diag_refuse(unsigned f, unsigned s, unsigned r, u32 st, u32 d, u32 e, u32 g, u32 w, u32 l)
{ (void)f; (void)s; (void)r; (void)st; (void)d; (void)e; (void)g; (void)w; (void)l; return 0; }
int ksnprintf(char *b, u32 n, const char *f, ...) { (void)f; if (n) *b = 0; return 0; }

static int Active(void) { return smbtp_active(); }
static int Silenced(void) { return F03Quiet; }
static int Start(void) { memset(hreg, 0, sizeof(hreg)); F03Quiet = 0; memset(&rmi_fail, 0, sizeof(rmi_fail)); ps2tp_noask = (u8)AskOff; return smbtp_start(T_SYN, 0x2C, mouse); }
static void Stop(void) { smbtp_stop(); errors = 0; }
/* the input event each 10 ms, the Appy poll when it is wanted and now and then */
static void Poll(unsigned ms)
{
    unsigned long end = NOW_MS + ms;
    unsigned k = 0;
    while ((long)(NOW_MS - end) < 0) {
        NowUs += ms > 2000 && (long)(end - NOW_MS) < (long)ms - 2000 ? 100000 : 10000;
        smbtp_poll_event();
        if (smbtp_appy_wanted() || !(++k % 8)) smbtp_poll();
    }
}
int main(int argc, char **argv)
{
    int bad;
    if (argc > 6) {
        Show = 1;
        bad = Run(atoi(argv[1]), atoi(argv[2]), atol(argv[3]), atoi(argv[4]), atol(argv[5]), atoi(argv[6]));
        printf("bad %x window %lu e9 %u sent %u state %u resets %u\n", bad, Window, M.e9, M.sent, f03.Port.State, M.resets);
        return bad != 0;
    }
    if (argc > 1) Show = atoi(argv[1]);
    bad = Sweep(argc > 2, argc > 2 ? atol(argv[2]) : 100000);
    if (argc < 3 && (Questions() || Beside())) bad = 1;
    if (argc < 3 && Sweep(1, 10)) bad = 1;      /* and the pairs of a short window */
    printf("RESULT tsmblost %s\n", bad ? "FAIL" : "PASS");
    return bad;
}
