/* corent.c - core entry points shared by the DOS and VxD platforms */
#include "core.h"
#include "hidtrace.h"
#include "usb.h"
#ifdef PKG_HID
#include "hidi2c.h"
#include "hidlog.h"
#ifdef WIN9X
#include "sertouch.h"
#endif
#else
#include "i2cbus.h"
#include "i2cif_private.h"
#endif
#ifdef PLAT_DOS_CORE
#include "evring.h"
#include "../dosaux.h"
#include "modload.h"
#endif

#ifdef PKG_HID
#define CORENAME "RDCHID"
#else
#define CORENAME "PLAT"
#endif

struct wincb *cb;
u32 core_flags;
#ifndef PKG_HID
static int pnp_mode, firmware_i2c_retry, legacy_i2c_retry;
#endif
static volatile int pointer_poll_busy;
#ifndef PKG_HID
static u32 firmware_i2c_attempt;
static struct pcidev pcis[256];
static int npci;
#endif
static u32 start_ms;

#ifndef PKG_HID
static void start_legacy_i2c(void)
{
    legacy_i2c_retry = i2c_start_owner(pcis, npci, I2C_OWN_ALL) < 0;
}

static void start_firmware_i2c(void)
{
    firmware_i2c_retry = i2c_start_owner(pcis, 0, I2C_OWN_NONE) < 0;
    firmware_i2c_attempt = plat_ms();
}

#endif

int core_init(struct core_params *p)
{
    cb = (struct wincb *)p->cb_lin;
#ifdef PLAT_DOS_CORE
    if (cb->version >= WIN_RING_MIN_VERSION && cb->size >= 20 &&
        (cb->caps & (PLAT_CAP_VALID | PLAT_CAP_RING)) == (PLAT_CAP_VALID | PLAT_CAP_RING))
        ring_init((volatile struct win_event_ring *)p->reserved[0], WIN_RING_COUNT);
#endif
    pool_init(p->pool_lin, p->pool_phys, p->pool_size);
#ifndef PKG_HID
    log_init();
    dbg_level = (cb->opts & OPT_DEBUG) ? 2 : 1;
#endif
    start_ms = plat_ms();
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER CORENAME " %s mode, pool %luK at %08lx\n", plat_mode == PM_VXD ? "VxD" : "DOS",
            p->pool_size >> 10, p->pool_phys));
#ifdef PKG_HID
    core_flags |= CF_PNP;
    hid_i2c_core_start();
#else
    /* DOS start, before Windows and its drivers see the machine: the PCI resources of the
       devices this driver drives that the firmware put above 4G are moved below 4G (the first
       driver loaded does it; /ALL4G: of every device) */
    if (plat_mode == PM_DOS && !(cb->opts2 & OPT2_NORELOC)) pci_relocate_all((cb->opts2 & OPT2_ALL4G) != 0);
    npci = pci_scan(pcis, ARRAY_SIZE(pcis));
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pci: %d functions\n", npci));
    pnp_mode = (p->flags & CPF_PNP) != 0;
    if (pnp_mode) {
        /* Windows 95/98/ME: PCI controllers come from the Configuration Manager. */
        core_flags |= CF_I2C | CF_PNP;
        start_firmware_i2c();
    } else {
        core_flags |= CF_I2C;
        start_legacy_i2c();
    }
#endif
    core_flags |= CF_STARTED;
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER CORENAME " ready\n"));
    return 0;
}

#ifndef PKG_HID
/* ---- Plug and Play (Windows 95/98/ME): the Configuration Manager hands the PCI functions
   over one by one ---- */
int core_pnp_start(struct pcidev *d)
{
    if (!pnp_mode) return -2;
    if (d->vendor == 0x8086 && i2c_pci_class(d)) {
        int n = i2c_start_owner(d, 1, PCI_BDF(d));
        if (n < 0) return -1;
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: %02x:%02x.%u attached %d I2C device(s)\n", d->bus, d->dev, d->fn, n));
        return n != 0;
    }
    if (d->vendor == 0x8086 && d->cls == 0x0C && d->sub == 5)
        return 0;                      /* PS/2 discovers the pad using the VxD's I/O grant */
    return 0;
}

int core_pnp_stop(u32 bdf, int hw)
{
    return !pnp_mode || i2c_stop_owner(bdf, hw);
}

void core_pnp_suspend(u32 bdf)
{
    if (pnp_mode) i2c_suspend_owner(bdf);
}

#endif
#if defined(PKG_HID) && defined(WIN9X)
int core_pointer_enter(void)
{
    u32 f = irq_save();
    int acquired = !pointer_poll_busy;
    if (acquired) pointer_poll_busy = 1;
    irq_restore(f);
    return acquired;
}

void core_pointer_leave(void)
{
    u32 f;
    int released = 0;

    /* Pair the last owed-release check with clearing the lock. Resetting
       the touch host only queues output and can run with interrupts enabled. */
    for (;;) {
        f = irq_save();
        if (!sertouch_release_pending()) break;
        irq_restore(f);
        sertouch_release();
        released = 1;
    }
    pointer_poll_busy = 0;
    irq_restore(f);
    if (released) retry_keys();
}
#endif

#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
/* The input event's read and pointer ticks: I2C, SMBus, the PS/2 touch pad
   and precision touch pad tap timers. It shares the pointer lock with
   core_poll, through the same enter and leave, so a serial touch release
   owed while the event held the lock is still paid when it lets go: an
   event nested over the Appy poll skips this tick. The serial touch tick
   stays on the Appy poll, where its VCOMM work runs. */
int core_poll_input(void)
{
    if (!(core_flags & CF_STARTED)) return 0;
    if (!core_pointer_enter()) return 0;
    hid_i2c_poll_event();
#ifndef NO_SMBUS
    smbtp_poll_event();
#endif
    ps2tp_tick();
    ptp_tick();
    core_pointer_leave();
    return 1;
}
#endif

void core_poll(void)
{
#if !defined(PKG_HID) || !defined(WIN9X)
    u32 f;
#endif
#ifdef PKG_HID
    int poll_pointer;
#else
    int poll_i2c, poll_pointer;
#endif
    if (!(core_flags & CF_STARTED)) return;
#ifdef PLAT_DOS_CORE
    ring_tick();
#endif
#if defined(PKG_HID) && defined(WIN9X)
    poll_pointer = core_pointer_enter();
    if (poll_pointer) hid_i2c_poll();
#else
    f = irq_save();
    poll_pointer = !pointer_poll_busy;
    if (poll_pointer) pointer_poll_busy = 1;
#ifdef PKG_HID
    irq_restore(f);
    if (poll_pointer) hid_i2c_poll();
#else
    poll_i2c = !i2c_busy;
    if (poll_i2c) i2c_busy = 1;
    irq_restore(f);
    if (poll_i2c && (core_flags & CF_I2C)) {
        i2cif_pump();
        if (pnp_mode && firmware_i2c_retry && plat_ms() - firmware_i2c_attempt >= 500)
            start_firmware_i2c();
        if (!pnp_mode && legacy_i2c_retry) start_legacy_i2c();
        i2c_poll();
    }
    /* Serialize SMBus polling independently of I2C starts and stops. */
#endif
#endif
#ifndef NO_SMBUS
    if (poll_pointer) smbtp_poll();
#endif
    if (poll_pointer) ps2tp_tick();
#ifdef PKG_HID
    if (poll_pointer) {
        ptp_tick();
#ifdef WIN9X
        sertouch_tick();
        core_pointer_leave();
#else
        pointer_poll_busy = 0;
#endif
    }
#else
    if (poll_pointer && poll_i2c) ptp_tick();
    if (poll_pointer) pointer_poll_busy = 0;
    if (poll_i2c) {
        if (core_flags & CF_I2C) i2cif_pump();
        i2c_busy = 0;
    }
#endif
#ifdef PLAT_DOS_CORE
    mod_poll();
    if (plat_mode == PM_DOS) plat_aux_poll();
#endif
}

int core_irq(int irq)
{
#ifdef PLAT_DOS_CORE
    /* DOS: IRQ 12 of the PS/2 touchpad (2: served, no poll needed) */
    return irq == 12 && plat_mode == PM_DOS && plat_aux_irq() ? 2 : 0;
#else
    (void)irq;
    return 0;
#endif
}

/* hand hardware over to another owner (DOS core -> VxD, VxD -> DOS core) */
void core_shutdown(int how)
{
    (void)how;
    if (!(core_flags & CF_STARTED)) return;
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER CORENAME " shutdown\n"));
#ifndef PKG_HID
    firmware_i2c_retry = legacy_i2c_retry = 0;
#endif
#ifdef PLAT_DOS_CORE
    mod_shutdown();
#endif
#ifdef PKG_HID
    hid_i2c_stop();
#else
    if (core_flags & CF_I2C) i2c_shutdown();
#endif
}

void core_suspend(void)
{
    if (!(core_flags & CF_STARTED)) return;
    /* DOS suspend must not log the outcome of a keyboard-sensitive handoff. */
#ifndef PLAT_DOS_CORE
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER CORENAME " shutdown\n"));
#endif
#ifndef PKG_HID
    firmware_i2c_retry = legacy_i2c_retry = 0;
#endif
#ifdef PLAT_DOS_CORE
    mod_shutdown();
#endif
#ifdef PKG_HID
    hid_i2c_core_suspend();
#else
    if (core_flags & CF_I2C) i2c_suspend();
#endif
}

/* Resume the devices owned by this core. PnP PCI controllers restart by devnode. */
void core_resume(void)
{
    /* The DOS loader resumes only after a successful handoff. */
#ifndef PLAT_DOS_CORE
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER CORENAME " resume\n"));
#endif
#ifdef PLAT_DOS_CORE
    ring_resume();
#endif
#ifdef PKG_HID
    hid_i2c_core_start();
#else
    i2cif_pump();
    if (core_flags & CF_I2C) {
        if (pnp_mode) start_firmware_i2c();
        else start_legacy_i2c();
    }
#endif
#ifdef PLAT_DOS_CORE
    mod_resume();
#endif
}

int core_api(struct winapireq *r)
{
    u8 *buf = r->buf ? plat_rm(r->buf) : NULL;
    r->retlen = 0;
    switch (r->fn) {
    case WINF_INFO:
    {
        struct wininfo *in = (struct wininfo *)buf;
        if (r->buflen < sizeof(*in)) return WINE_SMALL;
        memset(in, 0, sizeof(*in));
#ifdef PLAT_DOS_CORE
        in->version = WINHID_MOVE_DOS_VERSION;
#else
        in->version = WIN_VERSION;
#endif
        in->mode = (u16)plat_mode;
        in->flags = core_flags;
        in->poolfree = pool_free_bytes();
        in->uptime_ms = plat_ms() - start_ms;
#ifdef PKG_HID
        strlcpy(in->build, "RDCHID 1.0", sizeof(in->build));
#else
        strlcpy(in->build, "PLATDRV 1.0", sizeof(in->build));
#endif
        r->retlen = sizeof(*in);
        return WINE_OK;
    }
    /* These application API numbers remain reserved for the former disk calls. */
    case WINF_DISKS:
        return WINE_OK;
    case WINF_UNITS:
        return buf ? WINE_OK : WINE_SMALL;
    case WINF_RAWREAD:
    case WINF_RAWIO:
        return WINE_NODEV;
    case WINF_LOG:
        if (!buf) return WINE_SMALL;
#ifdef PKG_HID
        hid_log_copy((char *)buf, r->buflen, &r->retlen);
#else
        log_copy((char *)buf, r->buflen, &r->retlen);
#endif
        return WINE_OK;
    case WINF_FLUSH:
        return WINE_OK;
    }
    return WINE_BADFN;
}
