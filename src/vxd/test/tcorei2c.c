/* Test the actual core's startup, PCI handover, polling and resume. */
#include <stdio.h>
#include "core.h"
static u32 mock_irq_save(void) { return 0; }
static void mock_irq_restore(u32 f) { (void)f; }
#define irq_save mock_irq_save
#define irq_restore mock_irq_restore
#define PLAT_DOS_CORE
#include "corent.c"

static struct wincb control;
static int owner_calls, legacy_calls, legacy_count, stopped;
static int child_count, owner_count, shutdowns;
static int guard_poll, guarded_poll, guarded_smb, guarded_tick, unguarded_poll;
static int independent_smb, nest_smb, ps2_ticks;
static u32 last_owner, last_bar, last_stop, now;
static int software_stops;
static int aux_polls, aux_pending;
volatile int i2c_busy;
u32 plat_mode = PM_VXD;
u32 dbg_level;
int i2c_pci_class(const struct pcidev *p)
{
    /* the rule of dwi2c.c: class 0C80h, or Intel 1180h with a listed id (here 31AC) */
    if (p->sub != 0x80) return 0;
    return p->cls == 0x0C || (p->cls == 0x11 && p->vendor == 0x8086 && p->device == 0x31AC);
}
void i2c_start(struct pcidev *p, int n) { (void)p; legacy_calls++; legacy_count = n; }
int i2c_suspend_owner(u32 owner) { return i2c_stop_owner(owner, 0); }
int i2c_start_owner(struct pcidev *p, int n, u32 owner)
{
    if (owner == I2C_OWN_ALL) {
        i2c_start(p, n);
        return 0;
    }
    owner_calls++;
    last_owner = owner;
    owner_count = n;
    last_bar = n ? p->bar[0] : 0;
    return child_count;
}
int i2c_stop_owner(u32 owner, int hw)
{
    if (hw) stopped++;
    else software_stops++;
    last_stop = owner;
    return 1;
}
void i2c_poll(void)
{
    if (!guard_poll) return;
    if (!i2c_busy) {
        unguarded_poll++;
        return;
    }
    guarded_poll++;
    core_poll();              /* a poll arriving inside the report read must skip it */
}
void i2c_shutdown(void) { shutdowns++; }
void i2c_suspend(void) { shutdowns++; }
void i2cif_pump(void) {}
void mod_poll(void) {}
void mod_shutdown(void) {}
void mod_resume(void) {}
void smbtp_poll(void)
{
    if (!guard_poll) return;
    if (i2c_busy && !nest_smb) guarded_smb++;
    else {
        independent_smb++;
        if (nest_smb == 1) {
            nest_smb = 2;
            core_poll();
        }
    }
}
void ps2tp_tick(void) { ps2_ticks++; }
void ptp_tick(void)
{
    if (!guard_poll) return;
    if (i2c_busy) guarded_tick++;
    else unguarded_poll++;
}
int pci_fill(struct pcidev *out, int bus, int dev, int fn)
{
    memset(out, 0, sizeof(*out));
    out->bus = (u8)bus;
    out->dev = (u8)dev;
    out->fn = (u8)fn;
    out->vendor = 0x8086;
    out->cls = 0x0C;
    out->sub = 0x80;
    out->bar[0] = 0xF0310000;
    return 0;
}
int pci_scan(struct pcidev *out, int max)
{
    (void)max;
    pci_fill(out, 0, 0x15, 0);
    out->bar[0] = 0xF0010000;
    return 1;
}
void pci_relocate_all(int all) { (void)all; }
int plat_aux_irq(void)
{
    int served = aux_pending;
    aux_pending = 0;
    return served;
}
void plat_aux_poll(void) { aux_polls++; }
void *plat_rm(u32 p) { return (void *)p; }
u32 plat_ms(void) { return now; }
void pool_init(u32 l, u32 p, u32 n) { (void)l; (void)p; (void)n; }
u32 pool_free_bytes(void) { return 0; }
void log_init(void) {}
void log_copy(char *p, u32 n, u32 *out) { (void)p; (void)n; *out = 0; }
void kprintf(const char *fmt, ...) { (void)fmt; }
void strlcpy(char *dst, const char *src, u32 n)
{
    while (n > 1 && *src) { *dst++ = *src++; n--; }
    if (n) *dst = 0;
}

static int fails, checks;
static void check(int ok, const char *text)
{
    checks++;
    if (!ok) { fails++; printf("FAIL: %s\n", text); }
}

static void test_dos_ring(struct core_params *p)
{
    static struct win_event_ring header;
    static const struct {
        u16 version, size;
        u32 caps;
        const char *message;
    } rejected[] = {
        {0x0120, 20, 0x8000000FUL, "old control block version skips ring init"},
        {WIN_VERSION, 19, PLAT_CAPS_DOS, "short control block skips ring init"},
        {WIN_VERSION, 20, PLAT_CAP_RING, "invalid capability marker skips ring init"},
        {WIN_VERSION, 20, PLAT_CAP_VALID, "missing ring capability skips ring init"}
    };
    struct wininfo info;
    struct winapireq req;
    unsigned int i;

    plat_mode = PM_DOS;
    p->flags = 0;
    p->reserved[0] = (u32)&header;
    for (i = 0; i < ARRAY_SIZE(rejected); ++i) {
        control.version = rejected[i].version;
        control.size = rejected[i].size;
        control.caps = rejected[i].caps;
        core_init(p);
        check(header.signature == 0, rejected[i].message);
    }

    control.version = 0x0121;
    control.size = 20;
    control.caps = 0x8000000FUL;
    core_init(p);
    memset(&req, 0, sizeof(req));
    req.fn = WINF_INFO;
    req.buf = (u32)&info;
    req.buflen = sizeof(info);
    check(core_api(&req) == WINE_OK && info.version == 0x0121,
          "DOS move-check WINF_INFO returns 0121h");
    check(header.signature == WIN_RING_SIGNATURE && header.count == WIN_RING_COUNT,
          "valid ring capability initializes the resident header");
    core_shutdown(0);
    core_resume();
    check(header.generation == 1 && header.flags == WIN_RING_RESET,
          "core resume requests a ring reset and advances the generation");
}

int main(void)
{
    struct core_params p;
    struct pcidev d;
    memset(&p, 0, sizeof(p));
    p.cb_lin = (u32)&control;
    p.flags = CPF_PNP;
    core_init(&p);
    check(owner_calls == 1 && last_owner == I2C_OWN_NONE && !owner_count && !legacy_calls,
          "PnP init starts only firmware-managed controllers");
    child_count = 2;
    pci_fill(&d, 0, 0x15, 0);
    check(core_pnp_start(&d) == 1 && owner_calls == 2 && last_owner == 0xA8 &&
          last_bar == 0xF0310000 && owner_count == 1, "uses supplied BAR, returns attached");
    d.fn = 1;
    child_count = 0;
    check(core_pnp_start(&d) == 0 && last_owner == 0xA9 && owner_calls == 3,
          "valid controller without a HID child returns zero");
    child_count = -1;
    check(core_pnp_start(&d) == -1 && owner_calls == 4,
          "module start failure is retryable");
    pci_fill(&d, 0, 31, 4);
    d.sub = 5;
    check(core_pnp_start(&d) == 0 && owner_calls == 4,
          "validated i801 handover leaves pad discovery to PS/2 and skips LPSS probing");
    pci_fill(&d, 0, 0x15, 2);
    d.cls = 0x11; d.device = 0x31AC; child_count = 1;
    check(core_pnp_start(&d) == 1 && owner_calls == 5, "Gemini Lake 31AC of class 1180h is an I2C controller");
    d.device = 0x9D31;
    check(core_pnp_start(&d) == 0 && owner_calls == 5, "a thermal function of class 1180h (9D31) is not touched");
    d.device = 0x31BC;
    check(core_pnp_start(&d) == 0 && owner_calls == 5, "31BC of class 1180h is not touched");
    child_count = -1;
    core_pnp_stop(0xB0, 1);
    check(stopped == 1 && last_stop == 0xB0, "per-function stop does not depend on the PCI inventory");
    core_pnp_stop(0xA9, 0);
    check(stopped == 1 && software_stops == 1 && last_stop == 0xA9,
          "revoked handover retires the I2C owner without I2C hardware access");
    core_shutdown(0);
    core_resume();
    check(shutdowns == 1 && owner_calls == 6 && last_owner == I2C_OWN_NONE &&
          !owner_count && !legacy_calls, "PnP resume starts only I2C_OWN_NONE");

    guard_poll = 1;
    ps2_ticks = 0;
    now = 499;
    core_poll();
    check(guarded_poll == 1 && guarded_smb == 1 && guarded_tick == 1 && !unguarded_poll && !i2c_busy,
          "normal poll holds the guard through I2C, SMBus and gestures and skips all three in a nested poll");
    check(ps2_ticks == 1, "core poll ticks PS/2 once despite a nested poll");
    check(owner_calls == 6, "firmware-managed setup waits for the retry interval");
    now++;
    child_count = 1;
    core_poll();
    check(owner_calls == 7 && last_owner == I2C_OWN_NONE, "poll retries only the firmware-managed setup");
    now += 500;
    core_poll();
    check(owner_calls == 7, "successful setup clears the retry");

    check(guarded_poll == 3 && guarded_smb == 3 && guarded_tick == 3 && !unguarded_poll && !i2c_busy,
          "firmware retry also retains the outer poll guard");
    i2c_busy = 1;
    nest_smb = 1;
    core_poll();
    check(independent_smb == 1 && nest_smb == 2 && guarded_tick == 3 &&
          guarded_poll == 3 && !unguarded_poll && i2c_busy,
          "SMBus polls while I2C is busy and a nested SMBus poll is suppressed");
    check(ps2_ticks == 4, "core still ticks PS/2 while I2C is busy");
    nest_smb = i2c_busy = guard_poll = 0;
    aux_pending = 1;
    check(!aux_polls && core_irq(12) == 0 && aux_pending,
          "VxD mode does not call the DOS aux hooks");
    plat_mode = PM_DOS;
    p.flags = 0;
    core_init(&p);
    core_poll();
    check(aux_polls == 1, "DOS poll calls the aux host");
    check(core_irq(11) == 0 && aux_pending, "DOS leaves other IRQs to their owners");
    check(core_irq(12) == 2 && !aux_pending, "DOS routes IRQ 12 to the aux host");
    check(core_irq(12) == 0, "an unclaimed aux IRQ falls through");

    core_pnp_stop(0, 1);
    check(stopped == 1, "PnP stop leaves the DOS I2C inventory alone");
    core_shutdown(0);
    core_resume();
    check(legacy_calls == 2 && legacy_count == 1 && shutdowns == 2 &&
          owner_calls == 7, "DOS init and resume keep the legacy entry and boot inventory");
    plat_mode = PM_VXD;
    p.flags = CPF_PNP;
    child_count = 0;
    core_init(&p);
    d.vendor = 0x1022;
    check(core_pnp_start(&d) == 0 && owner_calls == 8,
          "a non-Intel PCI function does not open an LPSS controller");
    now += 1000;
    core_poll();
    check(owner_calls == 8, "no firmware HID children means no retry");
    test_dos_ring(&p);
    printf("tcorei2c: %d/%d checks passed\n", checks - fails, checks);
    return fails != 0;
}
