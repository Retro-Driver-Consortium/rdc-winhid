/* platvxd.c - driver core platform layer for the Windows 3.1 enhanced mode VxD and the
   Windows 95/98/ME Plug and Play VxD (pnp.c) */
#include "kbdmerge.h"
#include "ps2vxd.h"
#include "vxdhost.h"
#include "hidtrace.h"
#include "vxddiag.h"
#include "platid.h"
#ifdef PKG_HID
#include "ps2aux.h"
#include "hidid.h"
/* The platform's copy of the closed answer (winhid record 0007 section 2). */
#ifdef PLAT_WINHID_POINTER_CLOSED
#if HID_POINTER_CLOSED != PLAT_WINHID_POINTER_CLOSED
#error HID_POINTER_CLOSED differs from PLAT_WINHID_POINTER_CLOSED
#endif
#endif
#include "hidi2c.h"
#include "rdchctl.h"
#include "sertouch.h"
#include "vmfix.h"
#include "hidscreen.h"
#include "screensink.h"
#include "usb.h"
#define HOST_VXD_ID HID_VXD_ID
#define HOST_VXD_NAME "RDCHID"
#define HOST_PM_MOUSE_ASYNC HID_PM_MOUSE_ASYNC
#define HOST_PM_MOUSE_PENDING HID_PM_MOUSE_PENDING
#define HOST_MOUSE_PS2_READY HID_MOUSE_PS2_READY
#define HOST_PS2_STAND_IN HID_PS2_STAND_IN
#define HOST_MOUSE_DRIVER "rdcmou.drv"
#else
#include "i2cbus.h"
#include "i2cif_private.h"
#define HOST_VXD_ID PLAT_VXD_ID
#define HOST_VXD_NAME "PLAT"
#define HOST_PM_MOUSE_ASYNC PLAT_PM_MOUSE_ASYNC
#define HOST_PM_MOUSE_PENDING PLAT_PM_MOUSE_PENDING
#define HOST_MOUSE_PS2_READY PLAT_MOUSE_PS2_READY
#define HOST_PS2_STAND_IN PLAT_PS2_STAND_IN
#define HOST_MOUSE_DRIVER "platmou.drv"
#endif
#include "hostopt.h"
#include "rdchset.h"
#include "../core/ps2/tpoint.h"
#include "ptpcfg.h"

extern TP_SETTINGS ps2tp_stick_cfg;    /* ps2tp.c */
#ifdef WIN9X
#include "pnpint.h"
#endif
#ifdef PKG_HID
#define i2c_busy 0
/* Public Windows 98 DDK VMM.H DDB layout (byte offsets). */
#define HID_DDB_NAME_OFFSET     12
#define HID_DDB_SERVICES_OFFSET 48
#define HID_DDB_COUNT_OFFSET    52
static int hid_exit_closed, hid_pointer_blocked, hid_start_refused;
static int hid_mouse_recheck;
static volatile int hid_ps2_port_owned;
static enum { HID_MOUSE_UNKNOWN, HID_MOUSE_FOREIGN, HID_MOUSE_RDC } hid_mouse_selection;
static void hid_arm_retry(void);
static void hid_queue_arrival(int retry_due);
static void hid_refresh_mouse_route(void);
static void hid_quiesce_dynamic_core(void);
void retry_keys(void);
#endif

u32 plat_mode = PM_VXD;

extern void core_resume(void);

extern void __cdecl vmm_page_free(u32 handle);
extern u32 __cdecl vmm_page_alloc(u32 npages, u32 align, u32 maxphys, u32 flags, u32 *phys, u32 *lin);
extern u32 __cdecl vmm_map_phys(u32 phys, u32 len);
extern u32 __cdecl vmm_alloc_v86_cb(void *func, u32 ref);
extern void __cdecl vmm_begin_nest(struct crs *c);
extern void __cdecl vmm_begin_nest_v86(struct crs *c);
extern void __cdecl vmm_end_nest(struct crs *c);
extern void __cdecl vmm_resume_exec(struct crs *c);
extern void __cdecl vmm_far_call(u32 seg, u32 off, struct crs *c);
extern void __cdecl vmm_exec_int(u32 n, struct crs *c);
extern void __cdecl vmm_save_client(void *buf, struct crs *c);
extern void __cdecl vmm_restore_client(void *buf, struct crs *c);
extern int __cdecl cpu_has_tsc(void);
extern u32 __cdecl cpu_rdtsc_lo(void);
extern u64 __cdecl cpu_rdtsc64(void);
extern const char * __cdecl vmm_profile_string(const char *section, const char *key, const char *def);
extern u32 __cdecl vmm_init_state(void); /* VMM 4.0+ */
#ifdef WIN9X
/* Keep Windows 95's direct call. All later VMMs go through the IF check. */
static u32 query_init_state(u32 version)
{
    return version > 0x400 ? vmm_get_system_init_state() : vmm_init_state();
}
#else
#define vmm_get_system_init_state vmm_init_state
#endif
extern u32 __cdecl vmm_get_ddb(u32 id);
extern const char * __cdecl vmm_config_dir(void);
extern const char * __cdecl vmm_exec_path(u32 *dirlen);
extern void __cdecl thk_timer(void);
extern void __cdecl thk_event(void);
extern void __cdecl thk_keyretry(void);
extern void __cdecl thk_vmevent(void);
extern void __cdecl thk_v86api(void);
extern u32 vxd_refdata;
static int profile_ok(void);
static int reg_string(const char *path, const char *name, char *out, u32 max);

static char config_dir[260], exec_dir[260];

static void cache_init_dirs(void);
#ifndef PKG_HID
static int mouse_is_winmouse(void);
#endif

#ifdef WIN9X
#ifndef PKG_HID
extern void __cdecl vxd_call_plat_arrived(u32 ddb);
#endif
extern void __cdecl thk_dispatch_poll(void);
extern void __cdecl thk_poll_appy(u32 ref);
extern void __cdecl thk_restore_appy(u32 ref);
static u32 restore_event;
static int restore_complete, restore_result;
static int ps2_resume_pending, pm_mouse_pending, pm_mouse_bios_only;
static int register_ps2(void);

void __cdecl vxd_restore_appy(u32 ref)
{
    (void)ref;
#ifdef PKG_HID
    /* Keep the V86 completion ABI without touching PLAT's adoption backups. */
    restore_result = -1;
#else
    restore_result = pnp_shutting_down() ? -1 : pnp_ps2_restore();
#endif
    restore_complete = 1;
    restore_event = 0;
}
#endif

int plat_smbus_allowed(u32 bdf, u16 port)
{
#ifdef WIN9X
    if (vmm_version() >= 0x400) return pnp_smbus_allowed(bdf, port);
#endif
    (void)bdf; (void)port;
    return 1;
}

#ifndef PKG_HID
static u32 cb_far;              /* real-mode seg:off of the control block */
#endif
static u32 sysvm, cur_high;
static u32 tsc_per_us;
static int started, poll_suspended, poll_transition;
#ifdef WIN9X
static int poll_deferred;
#endif
static int static_boot;         /* Windows 95/98/ME: loaded by SYSTEM.INI at boot */
#ifdef WIN9X
static int deferred_boot;       /* Windows 98/Me static start waits for Appy */
#endif
static int start_pnp_polling(int allow_file);
static int profile_ok(void);
static u32 dma_pool;
#ifdef PKG_HID
static u32 hid_own_opts;
static u16 hid_own_opts2;
static unsigned hid_settings_off;
#endif
static struct wincb *owned_cb;
static int core_up;             /* initialized, including while polling is suspended */
static u32 poll_timer;          /* the poll timer handle keeps the VxD loaded */
static volatile u32 ev_pending;
#define EV_POLL  1
#define EV_KEYS  2
#ifdef PKG_HID
static int serial_ready, serial_init_pending, serial_deferred, serial_shutdown_pending;
static enum {
    SERIAL_RUNNING, SERIAL_DYNAMIC_STOP, SERIAL_STOPPING, SERIAL_AT_SYSTEM_EXIT
} serial_exit;
static u32 serial_event, serial_stop_attempt;
static int serial_stop_inline;
static int serial_running, serial_reload_pending, hid_unloading;
static unsigned hid_key_running;
extern void __cdecl thk_serial_event(void);
/* The port is opened, set up and closed at application time, never while
   another open is inside VCOMM (record 0002, section 26.6). */
#define QAAFL_APPYNOW 2UL               /* SHELL.H */
extern void __cdecl thk_serial_appy(u32 ref);
extern u32 __cdecl shell_query_appy(void);
extern u32 __cdecl vmm_cur_thread(void);
extern u32 __cdecl vmm_create_semaphore(void);
extern void __cdecl vmm_destroy_semaphore(u32 semaphore);
extern void __cdecl vmm_wait_semaphore(u32 semaphore);
extern void __cdecl vmm_signal_semaphore(u32 semaphore);
extern int __cdecl vcomm_hook_open(void);
extern int __cdecl vcomm_unhook_open(void);
static u32 serial_appy, serial_appy_runs;
static int serial_appy_requesting, serial_at_appy;
static u32 open_semaphore, open_owner;
static unsigned open_inside, open_count, open_waiters;
static int open_hooked, open_retry;
static u32 hid_plat_event, hid_arrival_appy;
static int hid_arrival_pending, hid_checking, hid_arrival_during_unload;
/* The pending arrival is the dynamic load's own lookup, not a PLAT notification. */
static int hid_arrival_dynamic;
static int hid_serial_refresh, hid_serial_wait, hid_serial_arrival;
static int hid_com1_unresolved, hid_com1_seen;
static u32 hid_plat_generation;
/* The lookup budget of this PLAT notification has ended without a held
   image: only a new notification or a held image opens another one. */
static int hid_lookup_spent;
static u32 hid_lookup_spent_generation;
static u32 hid_serial_attempt;
static int hid_arrival_live(void);
void vxd_retry_poll(void);
static void hid_check_dynamic_ready(void);
static int hid_arrival_lookup_only(void);
#define KEY_RETRY_MS 50U
#define EXIT_RELEASE_RETRIES 40U
static unsigned hid_release_retries;
static int hid_key_owner, hid_key_discard;
#endif
static u32 key_timer;
#ifdef PKG_HID
#define KEY_REPLAY_ROOM 256
static u8 keyq[512];
/* A nonzero entry marks the start and length of a skippable synthetic make.
   Raw replay, breaks and the continuation bytes of every key are kept. */
static u8 keyq_make[sizeof(keyq)];
#ifdef WIN9X
static u8 keyq_raw[sizeof(keyq)];   /* a byte read from the PS/2 keyboard's port */
/* While an I2C keyboard is bound, the two keyboards share VKD's stream. */
#define KBD_SEQUENCE_MS 500U        /* an E0 or E1 sequence that never ends */
static struct kbd_merge kbdm;
static u32 kbdm_since;
static int kbd_hooked;
static u8 kbd_forcing;              /* VKD_Force_Keys is running */
/* Replayed bytes already queued when VKD began a sequence of its own are no
   part of it: how many, and where their own sequence stands. */
static u32 kbd_older;
static u8 kbd_older_prefix, kbd_older_e1;
static u8 key_rest;                 /* bytes of an I2C key VKD has not taken */
extern int __cdecl vkd_filter_hook(void);
extern int __cdecl vkd_filter_unhook(void);
#endif
#else
static u8 keyq[256];
#endif
static volatile u32 keyq_head, keyq_tail;
#ifdef PKG_HID
static u8 key_down[32];
static unsigned key_owed;
#endif
static u16 com_port;

/* mouse delivery to PLATMOU.DRV */
static u32 mcb_sel, mcb_off;    /* PM callback in the system VM */
static int mouse_registered, mouse_driven;
static volatile s32 m_dx, m_dy, m_dz, m_dw;
static volatile u32 m_buttons, m_last_buttons;
static volatile u32 m_usb_buttons, m_ps2_buttons;
#ifdef PKG_HID
/* The aux route owns PS/2 or its SMBus companion. The I2C client already
   combines its devices, including touch. PLAT needs its own button levels. */
#define HID_POINTER_SOURCES 8
struct hid_pointer_source { u32 source, buttons; };
static struct hid_pointer_source hid_pointer_sources[HID_POINTER_SOURCES];
static u32 hid_pointer_ddb, m_platform_buttons, m_serial_buttons;
/* USB touch screens of Windows 95, from RDCTOUCH.SYS (record 0040). */
static struct screensink hid_screen_sink;
static u32 m_sink_buttons;
#endif
/* button changes waiting for delivery: a click (or both clicks of a double click) between
   two deliveries is delivered press by release, nothing is merged */
#define MBQLEN 16
static volatile u8 m_bq[MBQLEN];
/* The absolute position each change happened at (x, y << 16), if one was still
   to be delivered then, and whether a later one waits behind such a change. */
static volatile u32 m_bqpos[MBQLEN];
static volatile u8 m_bqabs[MBQLEN];
/* m_bqabs of a USB touch screen's change (record 0040): it goes out at its
   position whatever else waits. */
#define MBQ_SCREEN 2
static volatile u32 m_absheld;
static volatile u32 m_bq_head, m_bq_tail, m_bq_last;
static volatile u32 m_pending;
static volatile u32 m_gpending;         /* 9x: the gated delivery event is queued */
static volatile u32 m_absx, m_absy, m_absnew;
/* Registration generation: AX=1 and AX=2 advance it, a delivery checks it. */
static u32 m_generation;
#if defined(WIN9X) && defined(PKG_HID)
/* Windows 98 and Me: one system VM event reads the no-GPIO I2C devices and
   delivers to the mouse client, outside the critical section and nested
   execution gates (record 0025). Its boost is above Critical_Section_Boost
   and below Time_Critical_Boost, which PEF_WAIT_NOT_HW_INT would never pass.
   It steps down to 1000h for the rest of a second once the event has used
   INPUT_BUDGET_MS of it, read and delivery counted together. */
#define PEF_INPUT_EVENT  0x29UL
#define INPUT_BOOST      0x200000UL
#define INPUT_BOOST_LOW  0x1000UL
#define INPUT_WINDOW_MS  1000U
#define INPUT_BUDGET_MS  200U
#define INPUT_CALLS_MAX  8U
#define PEF_MOUSE_KEYS   0x4BUL
static int input_due, client_seen;
static int m_keys_want, m_keys_pending, m_client_keys;
extern void __cdecl thk_vmgated(void);
static u32 input_window, input_charge;
extern void __cdecl thk_mousekeys(void);
int core_poll_input(void);
#endif
#define MOUSE_QUEUE_EMPTY() (m_bq_head == m_bq_tail && !m_absnew && !m_dx && !m_dy && !m_dz && !m_dw)
#ifdef PKG_HID
/* Queued input, or a live level the client has not had (queue overflow). */
#define MOUSE_WORK() (!MOUSE_QUEUE_EMPTY() || m_buttons != m_last_buttons)
#else
#define MOUSE_WORK() (!MOUSE_QUEUE_EMPTY())
#endif
static u8 saved_client[0x6C];

#define MAXIRQ 8
static struct vid vids[MAXIRQ];
static u32 irqh[MAXIRQ];
static int irqn[MAXIRQ];
static int nirq;

static u32 mouse_status(void)
{
#ifdef PKG_HID
    if (hid_ps2_port_owned) return HID_PS2_LEAVE_ALONE;
#endif
    return vxd_core_up() ? ps2_status() : 0;
}

/* Registration can start a deferred devnode. Wait for the PM call to
   succeed before reporting that the PS/2 path is driving the mouse. */
void vxd_mouse_update(void)
{
    int active = (mouse_status() & 1) && mouse_registered && mcb_sel;
    if (!active && mouse_driven) {
        mouse_driven = 0;
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: mouse released\n"));
    } else if (active && !mouse_driven) {
        mouse_driven = 1;
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: mouse driven by " HOST_VXD_NAME "\n"));
    }
}

void vxd_mouse_stop(void)
{
    ps2_stop();
    vxd_mouse_update();
}

void vxd_mouse_release(void)
{
    ps2_release();
    vxd_mouse_update();
}

void plat_screen(int on)
{
    (void)on;
}

void plat_putc(char c)
{
    if (c == '\n') plat_putc('\r');
    outb(0xE9, (u8)c);
    if (com_port) {
        int i;
        for (i = 0; i < 10000 && !(inb((u16)(com_port + 5)) & 0x20); i++) ;
        outb(com_port, (u8)c);
    }
}

static u64 tsc_base;
static u32 ms_base, tsc_per_ms;
static int have_tsc;

#ifdef PKG_HID
static u64 last_tsc_sample;
static u32 last_ms_sample;

/* Keep clock readers and rate changes in the same time domain, including
   when the TSC is reset while the VMM clock is stopped. */
static u32 read_clock(u32 new_rate)
{
    u32 f = irq_save(), now;
    u64 counter = 0;

    if (tsc_per_ms || new_rate) counter = cpu_rdtsc64();
    if (tsc_per_ms && counter < last_tsc_sample) {
        ms_base = last_ms_sample;
        tsc_base = counter;
        now = ms_base;
    } else if (tsc_per_ms) {
        now = ms_base + (u32)((counter - tsc_base) / tsc_per_ms);
    } else {
        now = vmm_system_time();
    }
    if (new_rate) {
        ms_base = now;
        tsc_base = counter;
        tsc_per_ms = new_rate;
    }
    last_ms_sample = now;
    last_tsc_sample = counter;
    irq_restore(f);
    return now;
}

/* The rate measured over 50 ms of VMM time can be far off, as VMM time can
   advance late over so short a window. Over long ones it is right, so later
   polls measure it again, until two windows in a row agree: a standby or a
   counter reset inside a window makes it differ from the next. */
#define SETTLE_MS 4000UL
static u64 settle_tsc;
static u32 settle_vmm, settle_last;  /* the rate of the window before, or 0 */
static int settle_due;

static void settle_start(void)
{
    settle_vmm = vmm_system_time();
    settle_tsc = cpu_rdtsc64();
    settle_due = 1;
}

static void settle_rate(void)
{
    u32 ms, last, f = irq_save();
    u64 counter, rate;

    if (!settle_due || (ms = vmm_system_time() - settle_vmm) < SETTLE_MS) {
        irq_restore(f);
        return;
    }
    counter = cpu_rdtsc64();
    rate = counter > settle_tsc ? (counter - settle_tsc) / ms : 0;
    if (rate > 0xFFFFFFFFUL) rate = 0;
    last = settle_last;
    if (rate && last && (u32)rate - last + last / 16 <= last / 8) {
        read_clock((u32)rate);
        settle_due = 0;
    } else {
        settle_start();
        settle_last = (u32)rate;
    }
    irq_restore(f);
}
#endif

/* TSC once calibrated: VMM system time does not advance while interrupts are disabled
   (BlockDev commands run that way) */
u32 plat_ms(void)
{
#ifdef PKG_HID
    return read_clock(0);
#else
    if (!tsc_per_ms) return vmm_system_time();
    return ms_base + (u32)((cpu_rdtsc64() - tsc_base) / tsc_per_ms);
#endif
}

#ifdef PKG_HID
/* Without a TSC a delay is made of reads of port 80h. One takes about a
   microsecond on an ISA bus and much less elsewhere, and too short a delay
   ends every wait for a PS/2 device before it answers. So the reads are
   counted against channel 0 of the interval timer, which is latched and read
   but not programmed: Windows owns it. This runs where the core or its polling
   starts, never in an interrupt. That VTD leaves no latched count unread then is
   taken for granted. */
#define PORT_BATCH      64U             /* reads of the first window */
#define PORT_BATCH_MAX  0x4000U
#define PORT_WINDOW     298U            /* a quarter of a millisecond at 1193182 Hz */
#define PORT_READS_MIN  1000U           /* a millisecond is never fewer reads */
#define PORT_READS_BLIND 4000U          /* ... and this many when the timer tells nothing */
static u32 port_reads_ms = PORT_READS_BLIND;
static int port_measured;

static u16 pit_count(void)
{
    u8 low;

    outb(0x43, 0x00);
    low = inb(0x40);
    return (u16)(low | (inb(0x40) << 8));
}

/* Timer clocks that n reads take, without the timer's own port cycles, which are
   timed right before. 1: measured, 0: a reload came between, -1: no use. */
static int port_window(unsigned n, u32 *clocks)
{
    u32 f = irq_save();
    unsigned i, status, own, took;
    u16 first, start, end;

    outb(0x43, 0xE2);                   /* latch the status of channel 0 */
    status = inb(0x40);
    /* a loaded binary count, low byte then high, in mode 2 or 3 (whose top bit
       says nothing) */
    if ((status & 0x75) != 0x34) {
        irq_restore(f);
        return -1;
    }
    first = pit_count();
    start = pit_count();
    for (i = 0; i < n; i++) inb(0x80);
    end = pit_count();
    irq_restore(f);
    /* The same count again is a whole period, or a timer that stands still. */
    if (first < start || start < end || first == end) return 0;
    own = first - start;
    took = start - end;
    took = took > own ? took - own : 0;
    *clocks = took >> ((status >> 1) & 1);      /* mode 3 counts by two */
    return 1;
}

/* The reads double until they fill the window, so interrupts wait for about twice
   the window, or for the first reads, and the timer's port cycles. The fastest of
   up to eight is used, as a stopped machine only makes reads look slow, and a
   quarter more. A later start
   can only make the delays longer. */
static void measure_port(void)
{
    u32 best = 0, rate, clocks = 0, before = 0;
    unsigned n = PORT_BATCH, tries, good = 0, reloads = 0;
    int result, full = 0;

    for (tries = 0; tries < 64 && good < 8; tries++) {
        result = port_window(n, &clocks);
        if (result < 0) return;
        if (!result) {
            if (!before && n >= 512) return;    /* it never moved */
            /* A run of nearly a whole period always meets a reload. */
            if (n < 512 && !before) n *= 2;
            else if (++reloads == 8 && !full && n > PORT_BATCH) {
                n /= 2;
                full = 1;
            }
            continue;
        }
        reloads = 0;
        /* Twice the reads and not more clocks: the timer's period ended in the
           run. The run before is long enough. */
        if (!full && before >= PORT_WINDOW / 2 && clocks < before + before / 2) {
            n /= 2;
            full = 1;
            continue;
        }
        if (clocks < PORT_WINDOW && !full && n < PORT_BATCH_MAX) {
            before = clocks;
            n *= 2;
            continue;
        }
        /* No port is that fast: the period is shorter still. This also keeps the
           product in port_delay within 32 bits. */
        if (clocks < PORT_WINDOW / 2) return;
        good++;
        rate = n * 1193UL / clocks;
        if (rate > best) best = rate;
    }
    if (!best) return;
    best += best / 4;
    if (best < PORT_READS_MIN) best = PORT_READS_MIN;
    if (!port_measured || best > port_reads_ms) port_reads_ms = best;
    port_measured = 1;
}

static void port_delay(u32 us)
{
    u32 reads;

    for (; us > 1000; us -= 1000)
        for (reads = port_reads_ms; reads; reads--) inb(0x80);
    for (reads = (us * port_reads_ms + 999) / 1000; reads; reads--) inb(0x80);
}
#endif

void plat_udelay(u32 us)
{
    if (tsc_per_us) {
        u32 t0 = cpu_rdtsc_lo(), want = us * tsc_per_us;
#ifdef PKG_HID
        u32 sample, last = t0;
        unsigned stalled = 0;

        while ((sample = cpu_rdtsc_lo()) - t0 < want) {
            if (sample != last) stalled = 0;
            else if (++stalled == 256) {
                /* KBC and SMBus timeout cleanup also run with interrupts masked. */
                while (us--) inb(0x80);
                return;
            }
            last = sample;
            cpu_pause();
        }
#else
        while (cpu_rdtsc_lo() - t0 < want) cpu_pause();
#endif
    } else {
#ifdef PKG_HID
        port_delay(us);
#else
        while (us--) inb(0x80);
#endif
    }
}

void *plat_mmio(u32 phys, u32 len)
{
    u32 lin = vmm_map_phys(phys, len);
    if (lin == 0xFFFFFFFFUL) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: cannot map %08lx\n", phys));
        return NULL;
    }
    return (void *)lin;
}

void *plat_rm(u32 segoff)
{
    return (void *)(cur_high + ((segoff >> 16) << 4) + (segoff & 0xFFFF));
}

#ifdef PKG_HID
static int hid_release_only(void)
{
    return hid_exit_closed && serial_exit == SERIAL_STOPPING;
}
#endif

#ifdef RDCH_I2C_TRACE
#define TIMER_TRACE_GAP_MS 100U
#define POLL_TRACE_SLOW_MS 50U
static u32 trace_poll_queued_ms, trace_appy_requested_ms, trace_timer_entry_ms;
static u32 trace_window_ms, trace_event_max, trace_appy_max, trace_pending_max;
static int trace_timer_seen, trace_window_started, trace_stage_seen;
static u32 trace_timer_gap_max;
static struct {
    u32 attempts, failures, pending, events, far_calls, gated_calls;
    u32 age_max, read_max, far_max, gated_far_max, entry_gap_max;
} trace_input;
static u32 trace_input_queued_ms, trace_input_entry_ms;
static u32 trace_input_age, trace_input_read_ms;
static int trace_input_entry_seen;

/* Call with interrupts disabled so a timer cannot split an update. */
static void trace_poll_window(u32 now)
{
    if (trace_window_started && now - trace_window_ms < 1000U) return;
    if (trace_stage_seen)
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                "i2c-trace poll stage %lu %lu %lu\n", now,
                trace_event_max, trace_appy_max));
    if (trace_pending_max > TIMER_TRACE_GAP_MS)
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                "i2c-trace timer queue-pending %lu %lu\n", now, trace_pending_max));
    if (trace_window_started)
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                "i2c-trace input window %lu events=%lu age=%lu read=%lu far=%lu calls=%lu pending=%lu entry-gap=%lu attempts=%lu failures=%lu\n",
                now, trace_input.events, trace_input.age_max, trace_input.read_max,
                trace_input.far_max, trace_input.far_calls, trace_input.pending,
                trace_input.entry_gap_max, trace_input.attempts, trace_input.failures));
    /* far= and calls= above count raised calls only; gated calls go here. */
    if (trace_window_started && trace_input.gated_calls)
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                "i2c-trace gated window %lu far=%lu calls=%lu\n",
                now, trace_input.gated_far_max, trace_input.gated_calls));
    if (trace_timer_seen)
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                "i2c-trace timer max-gap %lu %lu\n", now, trace_timer_gap_max));
    trace_window_ms = now;
    trace_window_started = 1;
    trace_event_max = trace_appy_max = trace_pending_max = 0;
    trace_timer_gap_max = 0;
    memset(&trace_input, 0, sizeof(trace_input));
    trace_stage_seen = 0;
}

static void trace_input_slow(u32 now, u32 age, u32 read_ms, u32 far_ms)
{
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
            "i2c-trace input slow %lu age=%lu read=%lu far=%lu\n",
            now, age, read_ms, far_ms));
}

/* The input event owns m_pending through its read and raised delivery. */
static void trace_input_entry(u32 now)
{
    u32 gap = now - trace_input_entry_ms;

    if (trace_input_entry_seen && gap > trace_input.entry_gap_max)
        trace_input.entry_gap_max = gap;
    trace_input_entry_ms = now;
    trace_input_entry_seen = 1;
    ++trace_input.events;
    trace_input_age = now - trace_input_queued_ms;
    trace_input_read_ms = 0;
    if (trace_input_age > trace_input.age_max) trace_input.age_max = trace_input_age;
    if (trace_input_age > POLL_TRACE_SLOW_MS)
        trace_input_slow(now, trace_input_age, 0, 0);
}

static void trace_poll_pending(void)
{
    u32 now = plat_ms(), age = now - trace_poll_queued_ms;
    trace_poll_window(now);
    if (age > trace_pending_max) trace_pending_max = age;
}

static void trace_poll_entry(int appy)
{
    u32 f = irq_save();
    u32 now = plat_ms();
    u32 age = now - (appy ? trace_appy_requested_ms : trace_poll_queued_ms);
    u32 *maximum = appy ? &trace_appy_max : &trace_event_max;

    trace_poll_window(now);
    trace_stage_seen = 1;
    if (age > *maximum) *maximum = age;
    if (age > POLL_TRACE_SLOW_MS) {
        if (appy)
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                    "i2c-trace poll appy-entry %lu %lu\n", now, age));
        else
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                    "i2c-trace poll event-entry %lu %lu\n", now, age));
    }
    irq_restore(f);
}

#define queue_event_impl try_queue_event
#else
#define queue_event_impl queue_event
#endif

/* Called with interrupts disabled. A pending event can pick up other work. */
static int queue_event_impl(u32 work)
{
#ifdef PKG_HID
    if (hid_unloading || (hid_exit_closed && !hid_release_only())) return 0;
    if (hid_release_only()) work &= EV_KEYS;
    if (!work) return 0;
#endif
#ifdef WIN9X
    if (vmm_version() >= 0x400) {
        u32 pending = ev_pending;
        if ((work & EV_POLL) && !(pending & EV_POLL) &&
            vmm_priority_event(0x1000, vmm_sys_vm(), PEF_SYSTEM_WORK, 0, (void *)thk_dispatch_poll, 0))
            ev_pending |= EV_POLL;
        if ((work & EV_KEYS) && !(pending & EV_KEYS) && vmm_global_event((void *)thk_event, 0))
            ev_pending |= EV_KEYS;
        return (ev_pending & work) == work;
    } else
#endif
    if (!ev_pending && !vmm_global_event((void *)thk_event, 0)) return 0;
    ev_pending |= work;
    return 1;
}

#ifdef PKG_HID
/* Called with interrupts disabled. */
static void enqueue_keys(const u8 *sc, unsigned n, unsigned make)
{
    while (n--) {
#ifdef WIN9X
        keyq_raw[keyq_head] = 0;
#endif
        keyq[keyq_head] = *sc++;
        keyq_make[keyq_head] = (u8)make;
        make = 0;
        keyq_head = (keyq_head + 1) % sizeof(keyq);
    }
}

#ifdef WIN9X
/* Puts the PS/2 byte just queued ahead of the queued I2C keys, so that no key
   of another keyboard stands inside a sequence of its own. */
static void join_sequence(void)
{
    u32 i = (keyq_head + sizeof(keyq) - 1) % sizeof(keyq), at = i;

    while (at != keyq_tail && !keyq_raw[(at + sizeof(keyq) - 1) % sizeof(keyq)])
        at = (at + sizeof(keyq) - 1) % sizeof(keyq);
    if (at == keyq_tail) at = (at + key_rest) % sizeof(keyq);
    for (; i != at; i = (i + sizeof(keyq) - 1) % sizeof(keyq)) {
        u32 prev = (i + sizeof(keyq) - 1) % sizeof(keyq);
        u8 key = keyq[i], make = keyq_make[i];

        keyq[i] = keyq[prev];
        keyq_make[i] = keyq_make[prev];
        keyq_raw[i] = keyq_raw[prev];
        keyq[prev] = key;
        keyq_make[prev] = make;
        keyq_raw[prev] = 1;
    }
}
#endif

static void replay_keys(const u8 *sc, int n)
{
    u32 f = irq_save();
    u32 room = (keyq_tail + sizeof(keyq) - keyq_head - 1) % sizeof(keyq);
    if ((!hid_exit_closed || hid_release_only()) && (u32)n <= room - key_owed) {
#ifdef WIN9X
        /* These are the PS/2 keyboard's bytes, taken from its port: VKD's
           filter never sees them, so drain_merged does its part. */
        while (n-- > 0) {
            enqueue_keys(sc++, 1, 0);
            keyq_raw[(keyq_head + sizeof(keyq) - 1) % sizeof(keyq)] = 1;
            if (kbdm.keyboards) join_sequence();
        }
#else
        enqueue_keys(sc, (unsigned)n, 0);
#endif
        if (!queue_event(EV_KEYS)) retry_keys();
    }
    irq_restore(f);
}

static unsigned key_length(u8 first)
{
    /* Record 0001, D7: set 1 Pause is one E1 sequence with no separate break. */
    return first == 0xe1 ? 6 : first == 0xe0 ? 2 : 1;
}

static int key_is_break(u8 first, u8 last)
{
    return first != 0xe1 && (last & 0x80) && last != 0xff;
}

/* Called with interrupts disabled. Takes one whole key if the queue then still has
   room for replay and owed breaks. An owed break can use its reserved bytes. */
static int admit_key(const u8 *sc, unsigned n)
{
    u32 room = (keyq_tail + sizeof(keyq) - keyq_head - 1) % sizeof(keyq);
    unsigned owed = key_owed;
    u8 code = sc[n - 1], none = 0, bit = 0, *state = &none;

    /* 00 and FF are keyboard overrun indications. */
    if (n != 6 && code && code != 0xff) {
        unsigned key = (code & 0x7f) + (n == 2 ? 128 : 0);
        bit = (u8)(1U << (key & 7));
        state = &key_down[key >> 3];
        if (code & 0x80) {
            if (*state & bit) owed -= n;
        } else if (!(*state & bit)) {
            owed += n;
        }
    }
    if (n + owed + (owed < key_owed ? 0 : KEY_REPLAY_ROOM) > room) return 0;
    if (code & 0x80) *state &= (u8)~bit;
    else *state |= bit;
    key_owed = owed;
    enqueue_keys(sc, n, key_is_break(*sc, code) ? 0 : n);
    return 1;
}
#endif

#ifdef RDCH_I2C_TRACE
static int queue_event(u32 work)
{
    int pending = (ev_pending & EV_POLL) != 0;
    int queued = try_queue_event(work);

    if (work & EV_POLL) {
        if (hid_exit_closed || !(ev_pending & EV_POLL))
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                    "i2c-trace timer queue-failed %lu\n", plat_ms()));
        else if (pending)
            trace_poll_pending();
        else
            trace_poll_queued_ms = plat_ms();
    }
    return queued;
}
#endif

#ifdef PKG_HID
/* Returns whether every key was taken. */
int plat_key_admit(const u8 *sc, int n)
{
    u32 f = irq_save();
    int all = 1;

    /* Key by key: a make that finds no room must not take another key's break with it. */
    while (n > 0) {
        int len = (int)key_length(*sc);
        if (len > n) break;
        if (!hid_exit_closed ||
            ((hid_release_only() || (hid_unloading && serial_exit == SERIAL_DYNAMIC_STOP)) &&
             key_is_break(*sc, sc[len - 1])))
            all &= admit_key(sc, (unsigned)len);
        else
            all = 0;
        sc += len;
        n -= len;
    }
    if (!queue_event(EV_KEYS)) retry_keys();
    irq_restore(f);
    return all;
}
#endif

void plat_key(const u8 *sc, int n)
{
#ifdef PKG_HID
    plat_key_admit(sc, n);
#else
    u32 f = irq_save();
    /* a whole key sequence or nothing (E0 prefixes, releases) */
    if ((u32)n > (keyq_tail + sizeof(keyq) - keyq_head - 1) % sizeof(keyq)) {
        irq_restore(f);
        return;
    }
    while (n--) {
        keyq[keyq_head] = *sc++;
        keyq_head = (keyq_head + 1) % sizeof(keyq);
    }
#ifdef PKG_HID
    if (!queue_event(EV_KEYS)) retry_keys();
#else
    queue_event(EV_KEYS);
#endif
    irq_restore(f);
#endif
}

#if defined(WIN9X) && defined(PKG_HID)
/* Windows 95, 98 and Me. Windows 3.x keeps the Appy read and 09h delivery. */
static int input_event(void)
{
    return vmm_version() >= 0x400;
}
/* The delivery event this client needs is queued. */
#define MOUSE_SLOT() (input_event() && !m_client_keys ? m_gpending : m_pending)

/* The gated event for keybd_event: 4Bh, or 09h on Windows 95, where an
   event with PEF_WAIT_NOT_NESTED_EXEC never ran in the readings (the
   value its delivery used before this change). */
static u32 gated_flags(void)
{
    return vmm_version() >= 0x40A ? PEF_MOUSE_KEYS : PEF_WAIT_FOR_STI | PEF_ALWAYS_SCHED;
}

/* Interrupts are masked. */
static u32 input_boost(u32 now)
{
    if (now - input_window >= INPUT_WINDOW_MS) {
        input_window = now;
        input_charge = 0;
    }
    return input_charge < INPUT_BUDGET_MS ? INPUT_BOOST : INPUT_BOOST_LOW;
}

/* Interrupts are masked. */
static void input_charge_since(u32 entry)
{
    input_boost(entry);
    input_charge += plat_ms() - entry + 1;
}

/* Interrupts are masked. Back and forward reach USER.keybd_event through
   the mouse client from the gated event (4Bh, or 09h on Windows 95); the
   input event only records them. */
static void queue_keys_event(void)
{
    if (!m_keys_want || m_keys_pending || hid_exit_closed || !mcb_sel || !sysvm || !input_event())
        return;
    m_keys_pending = vmm_priority_event(0x1000UL, sysvm, gated_flags(), 0,
                                        (void *)thk_mousekeys, 0) != 0;
    if (!m_keys_pending) retry_keys();
}
#else
#define MOUSE_SLOT() m_pending
#endif

/* Called with interrupts disabled, including when the poll timer retries. */
static void queue_mouse_event(void)
{
    u32 flags = PEF_WAIT_FOR_STI | PEF_ALWAYS_SCHED;

#ifdef PKG_HID
    if (hid_exit_closed && !hid_release_only()) return;
#endif
#if defined(WIN9X) && defined(PKG_HID)
    if (input_event()) {
        int work = mcb_sel && MOUSE_WORK();
        if (!sysvm) return;
        /* The read and a key-protocol client's delivery use the input
           event. A mouse driver without the key protocol sends its
           notifications inline, so its delivery waits for the gated
           event (4Bh, or 09h on Windows 95). The reads still run at 29h. */
        if (!m_pending && (input_due || (work && m_client_keys)))
#ifdef RDCH_I2C_TRACE
        {
            trace_input_queued_ms = plat_ms();
            ++trace_input.attempts;
#endif
            m_pending = vmm_priority_event(input_boost(plat_ms()), sysvm, PEF_INPUT_EVENT,
                                           0, (void *)thk_vmevent, 0) != 0;
#ifdef RDCH_I2C_TRACE
            if (!m_pending) ++trace_input.failures;
        }
#endif
        if (!m_gpending && work && !m_client_keys)
            m_gpending = vmm_priority_event(0x1000UL, sysvm, gated_flags(),
                                            0, (void *)thk_vmgated, 0) != 0;
        return;
    }
#endif
    if (!mcb_sel || !sysvm || m_pending) return;
    if (MOUSE_QUEUE_EMPTY()) return;
    /* Only Windows 3.x and a build without the I2C input reach this on
       VMM 0400h and earlier, and they use 09h. In the Windows 95 readings,
       the event with PEF_WAIT_NOT_NESTED_EXEC never ran in this rig; the
       cause is unknown. Versions 040Ah and later (Windows 98 and Me) use 4Bh. */
    if (vmm_version() >= 0x40A)
        flags |= PEF_WAIT_NOT_CRIT | PEF_WAIT_NOT_NESTED_EXEC;
    m_pending = vmm_priority_event(0x00001000UL, sysvm, flags,
                                   0, (void *)thk_vmevent, 0) != 0;
}

/* Under the interrupt lock. */
static int screen_change_waits(void)
{
    u32 i;

    for (i = m_bq_tail; i != m_bq_head; i = (i + 1) % MBQLEN)
        if (m_bqabs[i] == MBQ_SCREEN) return 1;
    return 0;
}

/* Motion of all mice is added up. Each source keeps its own button levels
   so its reports cannot release a button another source still holds.
   Buttons: bit 0 left, 1 right, 2 middle, 3 back (4th), 4 forward (5th). */
static void mouse_event(int dx, int dy, int dz, int dw)
{
    u32 nb = m_usb_buttons | m_ps2_buttons;
#ifdef PKG_HID
    nb |= m_platform_buttons | m_serial_buttons | m_sink_buttons;
#endif
    m_dx += dx; m_dy += dy; m_dz += dz; m_dw += dw;
    /* the callback takes the wheels as 16-bit words: held there, not wrapped, however
       long the callback is kept waiting and whatever the scroll speed */
    if (m_dz > 32767) m_dz = 32767;
    else if (m_dz < -32767) m_dz = -32767;
    if (m_dw > 32767) m_dw = 32767;
    else if (m_dw < -32767) m_dw = -32767;
    if (nb != m_bq_last) {
        u32 nh = (m_bq_head + 1) % MBQLEN;
#ifdef PKG_HID
        /* When full, the consumer catches up to m_buttons after the
           queued edges. Overwriting the last edge can erase a click. */
        if (nh != m_bq_tail) {
            m_bq[m_bq_head] = (u8)nb;
            m_bqpos[m_bq_head] = (m_absx & 0xFFFF) | (m_absy << 16);
            m_bqabs[m_bq_head] = (u8)m_absnew;
            m_bq_head = nh;
            m_bq_last = nb;
        }
#else
        if (nh == m_bq_tail) m_bq_head = (m_bq_head + MBQLEN - 1) % MBQLEN, nh = (m_bq_head + 1) % MBQLEN;
        m_bq[m_bq_head] = (u8)nb;
        m_bqpos[m_bq_head] = (m_absx & 0xFFFF) | (m_absy << 16);
        m_bqabs[m_bq_head] = (u8)m_absnew;
        m_bq_head = nh;
        m_bq_last = nb;
#endif
    }
    m_buttons = nb;
    queue_mouse_event();
#ifdef PKG_HID
    if (!m_pending || (hid_pointer_ddb && !poll_timer && !key_timer)) retry_keys();
#endif
}

#ifdef PKG_HID
void vxd_release_aux_buttons(void)
{
    u32 f = irq_save();
    if (m_ps2_buttons) {
        m_ps2_buttons = 0;
        mouse_event(0, 0, 0, 0);
    }
    irq_restore(f);
}

/* These paths run under the interrupt lock, like mouse_event. */
static void hid_drop_i2c_buttons(void)
{
    if (!m_usb_buttons) return;
    m_usb_buttons = 0;
    mouse_event(0, 0, 0, 0);
}

static int hid_i2c_delivery_blocked(void)
{
    if (!hid_exit_closed && !hid_pointer_blocked) return 0;
    hid_drop_i2c_buttons();
    return 1;
}

static void hid_drop_serial_buttons(void)
{
    if (!m_serial_buttons) return;
    m_serial_buttons = 0;
    mouse_event(0, 0, 0, 0);
}

void plat_serial_mouse_release(void)
{
    u32 f = irq_save();
    hid_drop_serial_buttons();
    irq_restore(f);
}

void plat_serial_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    u32 f = irq_save();
    if (hid_exit_closed || hid_pointer_blocked) {
        hid_drop_serial_buttons();
    } else {
        m_absx = (u32)x;
        m_absy = (u32)y;
        m_absnew = 1;
        m_serial_buttons = (u32)buttons & 0x1F;
        mouse_event(0, 0, dz, dw);
    }
    irq_restore(f);
}

static void hid_drop_platform_buttons(void)
{
    if (!hid_pointer_ddb) return;
    hid_pointer_ddb = m_platform_buttons = 0;
    memset(hid_pointer_sources, 0, sizeof(hid_pointer_sources));
    mouse_event(0, 0, 0, 0);
}

static void hid_drop_sink_buttons(void)
{
    int i;

    for (i = 0; i < SCREENSINK_SOURCES; i++) hid_screen_sink.buttons[i] = 0;
    if (!m_sink_buttons) return;
    m_sink_buttons = 0;
    mouse_event(0, 0, 0, 0);
}

static void hid_watch_platform_buttons(void)
{
    if (hid_pointer_ddb &&
        (pnp_shutting_down() || vmm_get_ddb(PLAT_VXD_ID) != hid_pointer_ddb))
        hid_drop_platform_buttons();
}
#endif

void plat_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    u32 f = irq_save();
#ifdef PKG_HID
    if (hid_i2c_delivery_blocked()) {
        irq_restore(f);
        return;
    }
#endif
    mouse_speed(&dx, &dy);
    m_usb_buttons = (u32)buttons & 0x1F;
    mouse_event(dx, dy, dz, dw);
    irq_restore(f);
}

void plat_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    u32 f = irq_save();
#ifdef PKG_HID
    if (hid_i2c_delivery_blocked()) {
        irq_restore(f);
        return;
    }
#endif
    m_absx = (u32)x;
    m_absy = (u32)y;
    m_absnew = 1;
    m_usb_buttons = (u32)buttons & 0x1F;
    mouse_event(0, 0, dz, dw);
    irq_restore(f);
}

/* PS/2 mouse packet (ps2.c, hardware interrupt time) */
void vxd_ps2_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    u32 f = irq_save();
#ifdef PKG_HID
    if (hid_exit_closed) {
        irq_restore(f);
        return;
    }
#endif
    mouse_speed(&dx, &dy);
    m_ps2_buttons = (u32)buttons & 0x1F;
    mouse_event(dx, dy, dz, dw);
    irq_restore(f);
}

/* plat_mouse_abs for the PS/2 route, with that route's own button levels */
void vxd_ps2_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    u32 f = irq_save();
#ifdef PKG_HID
    if (hid_exit_closed) {
        irq_restore(f);
        return;
    }
#endif
    m_absx = (u32)x;
    m_absy = (u32)y;
    m_absnew = 1;
    m_ps2_buttons = (u32)buttons & 0x1F;
    mouse_event(0, 0, dz, dw);
    irq_restore(f);
}

extern void (*kbc_kbd_sink)(const u8 *b, int n);
static void vxd_kbd_sink(const u8 *b, int n);

void vxd_input_init(void)
{
    if (!sysvm) sysvm = vmm_sys_vm();
#if defined(WIN9X) && defined(PKG_HID)
    hid_i2c_set_event_input(input_event());
#endif
    kbc_kbd_sink = vxd_kbd_sink;
}

/* keyboard bytes read while the 8042 served the mouse: to VKD like the keys of the PS/2
   keyboard (the acknowledges of a keyboard command are no keys) */
static void vxd_kbd_sink(const u8 *b, int n)
{
    u8 k[32];
    int i, m = 0;
    for (i = 0; i < n && m < (int)sizeof(k); i++)
        if (b[i] != 0xFA && b[i] != 0xFE) k[m++] = b[i];
#ifdef PKG_HID
    if (m) replay_keys(k, m);
#else
    if (m) plat_key(k, m);
#endif
}

int plat_irq_attach(int irq)
{
    int i;
    for (i = 0; i < nirq; i++) if (irqn[i] == irq) return 0;
    if (nirq >= MAXIRQ || irq <= 0 || irq > 15) return -1;
    vids[nirq].irq = (u16)irq;
    vids[nirq].options = 2;            /* VPICD_Opt_Can_Share */
    vids[nirq].hw_int = (u32)thk_hwint;
    vids[nirq].iret_timeout = 500;
    irqh[nirq] = vpicd_virtualize(&vids[nirq]);
    if (!irqh[nirq]) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: IRQ %d cannot be virtualized, polling only\n", irq));
        return -1;
    }
    irqn[nirq] = irq;
    vpicd_unmask(irqh[nirq]);
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: IRQ %d attached\n", irq));
    nirq++;
    return 0;
}

void plat_irq_detach(int irq)
{
    int i;
    for (i = 0; i < nirq; i++)
        if (irqn[i] == irq && irqh[i]) vpicd_mask(irqh[i]);
}

static int recover_poll_timer(int can_suspend);
#ifdef RDCH_I2C_TRACE
static int trace_poll_recovery(int can_suspend, const char *reason);
#define RECOVER_POLL(can_suspend, reason) trace_poll_recovery(can_suspend, reason)
#else
#define RECOVER_POLL(can_suspend, reason) recover_poll_timer(can_suspend)
#endif

void plat_kick(void)
{
    u32 f = irq_save();
#ifdef WIN9X
    if (!queue_event(EV_POLL)) RECOVER_POLL(0, "kick");
#else
    queue_event(EV_POLL);
#endif
#ifdef PKG_HID
    if (keyq_head != keyq_tail && !queue_event(EV_KEYS)) retry_keys();
#else
    if (keyq_head != keyq_tail) queue_event(EV_KEYS);
#endif
    irq_restore(f);
}

/* ---- callbacks from vxdent.asm ---- */
u32 __cdecl vxd_hwint(u32 h)
{
    int i, r = 0;
    if (ps2_is_irq(h)) return ps2_hwint(h);
    for (i = 0; i < nirq; i++) {
        if (irqh[i] == h) {
            r = core_irq(irqn[i]);
            break;
        }
    }
    if (!r) return 1;           /* not ours: pass to the next sharer */
    vpicd_phys_eoi(h);
    if (r != 2) plat_kick();    /* 2: served, no poll wanted */
    return 0;
}

/* VKD hands forced keys to the keyboard focus VM: not before every VxD has initialized
   (static load of Windows 95/98/ME) and not while that VM is being created or cannot run
   (Windows would end a starting MS-DOS box as "must run in MS-DOS mode"); until then they
   wait in the queue and the timer's poll events bring them later */
#define VMSTAT_CREATING         0x0004
#define VMSTAT_NOT_EXECUTEABLE  0x0010
static int keys_ready(void)
{
    u32 vm;
#ifdef WIN9X
    u32 version = vmm_version();
    if (version >= 0x400) {
        u32 state = query_init_state(version);
        if (state == SYSSTATE_IF_CLEAR || state < 0x20000000UL) return 0;
    }
#else
    if (vmm_version() >= 0x400 && vmm_get_system_init_state() < 0x20000000UL) return 0;
#endif
    vm = vkd_kbd_owner();
    return !vm || !(*(volatile u32 *)vm & (VMSTAT_CREATING | VMSTAT_NOT_EXECUTEABLE));
}

static void arm_poll_timer(void);

#if defined(WIN9X) && defined(PKG_HID)
/* The lock lights an I2C keyboard shows: the lock state of the keyboard focus
   VM (its BIOS data area, 40:17) as HID LED bits (Num, Caps, Scroll). The PS/2
   keyboard's lights stay VKD's. From USBWIN 1.3's plat_kbd_leds. */
u8 plat_kbd_leds(void)
{
    static u8 last;
    u32 vm, state;
    u8 f;

    if (vmm_version() >= 0x400) {
        /* FFFFFFFEh and above is no init state: the query cannot answer now. */
        state = query_init_state(vmm_version());
        if (state < 0x20000000UL || state >= 0xFFFFFFFEUL) return last;
    }
    /* A VM still being created or going away has no BIOS data area to read. */
    vm = vkd_kbd_owner();
    if (!vm || (*(volatile u32 *)vm & (VMSTAT_CREATING | VMSTAT_NOT_EXECUTEABLE)))
        vm = sysvm;
    if (!vm || (*(volatile u32 *)vm & (VMSTAT_CREATING | VMSTAT_NOT_EXECUTEABLE))) return last;
    f = *(volatile u8 *)(*(u32 *)(vm + 4) + 0x417);
    last = (u8)(((f >> 5) & 1) | (((f >> 6) & 1) << 1) | (((f >> 4) & 1) << 2));
    return last;
}
#endif

#ifdef PKG_HID
static u32 drain_keys(void);
static void hid_drain_exit_keys(void);

/* Called with interrupts disabled. */
static int hid_queue_serial(void)
{
    if (hid_unloading) return 0;
    if (!serial_event)
        serial_event = vmm_priority_event(0x1000, vmm_sys_vm(), PEF_SYSTEM_WORK,
                                          0, (void *)thk_serial_event, 0);
    return serial_event != 0;
}

static int hid_serial_retry_due(void)
{
    return serial_ready && !serial_event && (serial_reload_pending || sertouch_release_pending());
}

/* The poll tick and key timer share the retry interval. */
static int hid_retry_elapsed(u32 attempt)
{
    return plat_ms() - attempt >= KEY_RETRY_MS;
}
static void hid_retry_serial_stop(void)
{
    if (!serial_stop_inline && !serial_event && hid_retry_elapsed(serial_stop_attempt))
        hid_queue_serial();
}

static int hid_release_input_pending(void)
{
    return hid_release_retries && (keyq_tail != keyq_head ||
                                   (mcb_sel && sysvm && !MOUSE_QUEUE_EMPTY()));
}

/* The poll timeout can take over if VMM refuses the key timeout. */
static int hid_release_work_pending(void)
{
    return serial_shutdown_pending || hid_release_input_pending();
}

static void hid_retry_release_work(void)
{
    if (!hid_release_input_pending()) return;
    --hid_release_retries;
    if (keyq_tail != keyq_head) queue_event(EV_KEYS);
    queue_mouse_event();
}

/* A dynamic unload that was refused still owes the stop. */
static int hid_stop_owed(void)
{
    return serial_shutdown_pending &&
           (serial_exit == SERIAL_STOPPING || (serial_exit == SERIAL_DYNAMIC_STOP && !hid_unloading));
}

static void hid_shutdown_serial(int drain, int at_appy)
{
    u32 f;

    if (core_pointer_enter()) {
        int stop, stopped;
        f = irq_save();
        stop = hid_stop_owed();
        if (stop) sertouch_sample_work();
        irq_restore(f);
        serial_at_appy = at_appy;
        stopped = stop && sertouch_stop();
        f = irq_save();
        serial_at_appy = 0;
        if (stopped) serial_shutdown_pending = 0;
        core_pointer_leave();
        irq_restore(f);
    }

    /* The engine can queue a modifier break even when VCOMM cannot close. */
    if (drain && (!hid_release_only() || hid_release_retries)) hid_drain_exit_keys();
}
#endif

/* Keep queued input until VMM can deliver it, even without a core poll. */
#ifdef PKG_HID
void retry_keys(void)
{
    u32 f = irq_save();
    int stop_due = serial_exit == SERIAL_STOPPING && serial_shutdown_pending &&
                   !serial_stop_inline && !serial_event;

    if (!hid_unloading && !key_timer) {
        int delivery_due = (keyq_tail != keyq_head && !(ev_pending & EV_KEYS)) ||
#ifdef WIN9X
                           (m_keys_want && !m_keys_pending) ||
#endif
                           (mcb_sel && sysvm && !MOUSE_SLOT() && MOUSE_WORK());
        int input_due = hid_release_only() ? hid_release_retries && delivery_due :
            !hid_exit_closed && (!poll_timer || serial_exit == SERIAL_STOPPING) &&
            (hid_pointer_ddb || delivery_due);
        int poll_due = !hid_exit_closed && poll_deferred &&
                       vmm_version() >= 0x400 && hid_arrival_live();
        if (stop_due || input_due || poll_due || (!hid_exit_closed && hid_serial_retry_due()))
            key_timer = vmm_set_timeout(KEY_RETRY_MS, (void *)thk_keyretry, 0);
    }
    irq_restore(f);
}
#else
static void retry_keys(void)
{
    u32 f = irq_save();
    if (keyq_tail != keyq_head && !poll_timer && !key_timer && !ev_pending)
        key_timer = vmm_set_timeout(50, (void *)thk_keyretry, 0);
    irq_restore(f);
}
#endif

void __cdecl vxd_keyretry(void)
{
    u32 f = irq_save();
    key_timer = 0;
#ifdef PKG_HID
    ++hid_key_running;
    if (serial_exit == SERIAL_STOPPING && serial_shutdown_pending)
        hid_retry_serial_stop();
    else if (hid_serial_retry_due())
        hid_queue_serial();
    if (hid_exit_closed) {
        if (hid_release_only()) hid_retry_release_work();
        --hid_key_running;
        irq_restore(f);
        retry_keys();
        return;
    }
    hid_queue_arrival(0);
    hid_arm_retry();
#endif
    if (keyq_tail != keyq_head) queue_event(EV_KEYS);
#ifdef PKG_HID
    hid_watch_platform_buttons();
#ifdef WIN9X
    queue_keys_event();
#endif
    queue_mouse_event();
#endif
    irq_restore(f);
#ifdef PKG_HID
    if (vmm_version() >= 0x400) vxd_retry_poll();
#endif
    retry_keys();
#ifdef PKG_HID
    f = irq_save();
    --hid_key_running;
    irq_restore(f);
#endif
}

/* Polling has been marked inactive and the transition is reserved. */
static void suspend_polling(void)
{
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: poll timer unavailable, suspending hardware\n"));
#ifdef WIN9X
    poll_deferred = 0;
    pnp_park_owners(1);
#endif
    vxd_mouse_release();
    core_suspend();
#ifdef PKG_HID
    if (sertouch_release_pending()) {
        if (core_pointer_enter()) {
            sertouch_release();
            core_pointer_leave();
        } else {
            vxd_queue_serial();
        }
    }
#endif
#ifdef WIN9X
    pnp_poll_suspended();
#endif
    poll_transition = 0;
    retry_keys();
}

#ifdef PKG_HID
/* Publish suspension and retire in-flight serial work together. */
static void mark_poll_suspended(void)
{
    started = 0;
    poll_suspended = 1;
    if (serial_ready) sertouch_owe_release();
}
#endif

/* Retry a lost timer and reserve suspension if it still cannot be armed.
   Called with interrupts disabled. */
static int recover_poll_timer(int can_suspend)
{
#ifdef PKG_HID
    if (hid_exit_closed) return 0;
#endif
    if (!started || poll_timer || poll_transition) return 0;
    arm_poll_timer();
    if (poll_timer) {
#ifdef WIN9X
        poll_deferred = 0;
#endif
        return 0;
    }
#ifdef WIN9X
    if (!can_suspend || i2c_busy || vmm_cur_vm() != vmm_sys_vm()) {
        poll_deferred = 1;
#ifdef PKG_HID
        retry_keys();
#endif
        return 0;
    }
#else
    (void)can_suspend;
    if (i2c_busy) return 0;
#endif
#ifdef PKG_HID
    mark_poll_suspended();
    poll_transition = 1;
#else
    started = 0;
    poll_suspended = poll_transition = 1;
#endif
    return 1;
}

#ifdef RDCH_I2C_TRACE
static int trace_poll_recovery(int can_suspend, const char *reason)
{
    const char *outcome = NULL;
    u32 now = plat_ms();
    int suspend;

    if (hid_exit_closed) outcome = "closed";
    else if (!started) outcome = "stopped";
    else if (poll_timer) outcome = "armed";
    else if (poll_transition) outcome = "transition";
    suspend = recover_poll_timer(can_suspend);
    if (!outcome)
        outcome = poll_timer ? "rearmed" : suspend ? "suspend" : "deferred";
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
            "i2c-trace timer recover %lu %s %s\n", now, reason, outcome));
    return suspend;
}
#endif

#ifndef WIN9X
static void recover_after_poll(void)
{
    u32 f = irq_save();
    int suspend = RECOVER_POLL(1, "after-poll");
    irq_restore(f);
    if (suspend) suspend_polling();
}
#endif

#ifdef WIN9X
void vxd_retry_poll(void)
{
    u32 f = irq_save();
    if (poll_deferred && !i2c_busy &&
#ifdef PKG_HID
        !hid_exit_closed && !hid_unloading && !pnp_shutting_down()
#else
        !pnp_shutting_down()
#endif
        ) {
        if (!started || queue_event(EV_POLL)) poll_deferred = 0;
        else RECOVER_POLL(0, "retry-poll");
    }
    irq_restore(f);
}

static void run_poll(int configmg)
{
    u32 f = irq_save();
    int suspend;
#ifdef PKG_HID
    if (hid_exit_closed) {
        irq_restore(f);
        return;
    }
#endif
    if (!started) {
        irq_restore(f);
        return;
    }
    if (configmg && i2c_busy) {
        poll_deferred = !poll_timer;
#ifdef PKG_HID
        if (poll_deferred) retry_keys();
#endif
        irq_restore(f);
        return;
    }
    suspend = RECOVER_POLL(1, "run-poll");
    irq_restore(f);
    if (suspend) {
#ifdef PKG_HID
        if (configmg && ps2_held()) hid_coexist_refresh();
#endif
        if (configmg) pnp_validate_owners(1);
        suspend_polling();
    }
    if (!started) return;
#ifdef PKG_HID
    if (configmg && serial_init_pending) hid_check_dynamic_ready();
#endif
    if (configmg) {
        if (ps2_resume_pending) {
            ps2_resume_pending = 0;
            if (mcb_sel) register_ps2();
        }
    }
    if (!configmg || pnp_validate_owners(0)) {
        if (configmg) pnp_smbus_mouse();
        core_poll();
    }
    if (configmg) pnp_input_tick(mcb_sel != 0);
#ifdef PKG_HID
    if (!hid_checking) hid_quiesce_dynamic_core();
#endif
}

#ifdef PKG_HID
/* An Appy event runs in MSGSRV32, which has to be woken for it. In readings on
   Windows Me a restart did not come when each timer tick asked for one: at the
   end of a session MSGSRV32 slept on with our event first in the queue, and
   Windows' own steps waited behind it (record 0025, 3.1.1). So the poll goes to
   Appy time when something there is due, and else once in APPY_IDLE_MS to look
   after the devnodes. That look also waits while programs end, as they do in
   every shutdown, but never longer than PROGRAMS_LIMIT_MS. After
   Kernel32_Shutdown no poll goes there. */
#define APPY_IDLE_MS       1000U
#define PROGRAMS_END_MS    3000U
#define PROGRAMS_LIMIT_MS 30000U
static u32 appy_done_ms, programs_since_ms, programs_last_ms;
static int programs_end;
static int kernel_gone;     /* from Kernel32_Shutdown to Kernel32_Initialized */
static int poll_asked;      /* a program asked for a poll: it is not held */

/* Interrupts are masked for these five. */
static void program_ends(u32 now)
{
    if (!programs_end) programs_since_ms = now;
    programs_end = 1;
    programs_last_ms = now;
}

static int programs_ending(u32 now)
{
    if (programs_end && now - programs_last_ms >= PROGRAMS_END_MS) programs_end = 0;
    /* Past the limit the hold stays off until a look has been made, however
       many programs end meanwhile. */
    return programs_end && now - programs_since_ms < PROGRAMS_LIMIT_MS;
}

static int appy_work_due(u32 now)
{
    return !input_event() || ps2_resume_pending || serial_init_pending || poll_deferred || poll_asked ||
           hid_i2c_appy_wanted() || smbtp_appy_wanted() || sertouch_tick_wanted(now) ||
           pnp_poll_due(now);
}

/* Asked again when the reserved event runs: programs can start to end between. */
static int appy_poll_held(u32 now)
{
    if (kernel_gone || pnp_shutting_down()) return 1;
    /* An SMBus pad is read by port from the input event: who owns the
       controller is looked at once a second also then. */
    return programs_ending(now) && !appy_work_due(now) && !smbtp_active();
}

static int appy_poll_due(u32 now)
{
    return (now - appy_done_ms >= APPY_IDLE_MS || appy_work_due(now)) && !appy_poll_held(now);
}
#endif

void __cdecl vxd_poll_appy(u32 ref)
{
    u32 f;
    (void)ref;
#ifdef RDCH_I2C_TRACE
    trace_poll_entry(1);
#endif
#ifdef PKG_HID
    /* A request SHELL still held at Kernel32_Shutdown does nothing. */
    if (!kernel_gone && !pnp_shutting_down()) {
        hid_i2c_reap_deferred();
        run_poll(1);
    }
#else
    if (!pnp_shutting_down()) run_poll(1);
#endif
    f = irq_save();
    ev_pending &= ~EV_POLL;
#ifdef PKG_HID
    appy_done_ms = plat_ms();
    if (programs_end && appy_done_ms - programs_since_ms >= PROGRAMS_LIMIT_MS) programs_end = 0;
    poll_asked = 0;
#endif
    /* A timeout during the Appy poll may have failed to rearm the timer. */
    if (!pnp_shutting_down()) RECOVER_POLL(0, "appy-complete");
    irq_restore(f);
    vxd_retry_poll();
}

/* VMM.H identifies Appy time as CONFIGMG_QUICK on 98/ME. SHELL.H
   describes CAAFL_RING0 as dispatch without GUI services. */
void __cdecl vxd_dispatch_poll(void)
{
#ifdef RDCH_I2C_TRACE
    trace_poll_entry(0);
#endif
#ifdef PKG_HID
    {
        u32 f = irq_save();
        if (hid_exit_closed || appy_poll_held(plat_ms())) {
            ev_pending &= ~EV_POLL;
            /* The timer that asks again may be the one that was lost. */
            if (!pnp_shutting_down()) RECOVER_POLL(0, "appy-held");
            /* With no timer of either kind nothing would ask again: this
               request goes on, except after the shutdown began. */
            if (hid_exit_closed || kernel_gone || pnp_shutting_down() || poll_timer || key_timer) {
                irq_restore(f);
                return;
            }
            ev_pending |= EV_POLL;
        }
        irq_restore(f);
    }
#endif
#ifdef RDCH_I2C_TRACE
    trace_appy_requested_ms = plat_ms();
#endif
    if (!shell_appy_event(thk_poll_appy, 0)) {
        u32 f = irq_save();
        ev_pending &= ~EV_POLL;
        RECOVER_POLL(0, "appy-queue-failed");
        irq_restore(f);
    }
}
#endif

#ifdef PKG_HID
#define KEY_BATCH 64U

/* Called with interrupts disabled. The owner can still be inside VKD. */
static void discard_keys(void)
{
    if (hid_key_owner) hid_key_discard = 1;
    else keyq_tail = keyq_head;
#ifdef WIN9X
    memset(kbdm.i2c, 0, sizeof(kbdm.i2c));
    kbdm.prefix = kbdm.e1_left = 0;
    kbd_older = 0;
    key_rest = 0;
#endif
    memset(key_down, 0, sizeof(key_down));
    key_owed = 0;
}

#ifdef WIN9X
/* Every byte the PS/2 keyboard sends, before VKD queues it: KBM_PASS, KBM_DROP
   or the byte to queue instead. */
int __cdecl vxd_kbd_filter(u32 code)
{
    u32 f = irq_save();
    int r, open;
    u32 i;
    if (kbd_forcing) {          /* our own keys, not the PS/2 keyboard's */
        irq_restore(f);
        return KBM_PASS;
    }
    open = kbm_blocked(&kbdm);
    r = kbm_ps2(&kbdm, (u8)code);
    if (kbm_blocked(&kbdm)) {
        kbdm_since = plat_ms();
        if (!open) {
            kbd_older = 0;
            kbd_older_prefix = kbd_older_e1 = 0;
            for (i = keyq_tail; i != keyq_head && keyq_raw[i]; i = (i + 1) % sizeof(keyq))
                kbd_older++;
        }
    } else if (keyq_tail != keyq_head && !queue_event(EV_KEYS))
        retry_keys();
    irq_restore(f);
    return r;
}

/* The I2C client binds (1) or drops (-1) a keyboard. Without one VKD is not
   hooked and nothing differs. The hook then stays until the driver leaves: the
   releases of a dropped keyboard are still on their way to VKD. */
void plat_kbd_bound(int delta)
{
    u32 f;

    if (delta <= 0 || kbd_hooked) return;
    f = irq_save();
    memset(&kbdm, 0, sizeof(kbdm));
    kbdm.keyboards = 1;
    irq_restore(f);
    kbd_hooked = vkd_filter_hook();
    /* Unhooked, the PS/2 keyboard's releases are not seen: merge nothing. */
    if (!kbd_hooked) kbdm.keyboards = 0;
}

/* Returns 0 when VKD still calls the filter: the driver must then stay. */
static int kbd_release_hook(void)
{
    if (kbd_hooked && !vkd_filter_unhook()) return 0;
    kbd_hooked = 0;
    return 1;
}

/* With an I2C keyboard: one key at a time, with interrupts disabled from the
   choice to VKD, so no PS/2 byte arrives between them. Whether a release is
   sent is decided here, in the order VKD receives the keys. The caller owns
   the queue. */
static u32 drain_merged(int *waits)
{
    u8 buf[6];
    u32 sent = 0, turns = KEY_BATCH;

    while (turns--) {
        u32 f = irq_save(), tail = keyq_tail, n, i, left;
        struct kbd_merge before;
        int raw;

        if (hid_key_discard || tail == keyq_head || vxd_serial_system_exit()) {
            irq_restore(f);
            break;
        }
        raw = keyq_raw[tail];
        if (hid_release_only() && !key_rest && keyq_make[tail]) {
            n = keyq_make[tail];
            keyq_tail = (tail + n) % sizeof(keyq);
            sent += n;
            irq_restore(f);
            continue;
        }
        /* Nothing goes between the bytes of a PS/2 sequence that is open. Its
           own next byte can arrive by the replay. */
        if (!key_rest && !raw && kbm_blocked(&kbdm)) {
            if (plat_ms() - kbdm_since >= KBD_SEQUENCE_MS) {
                kbdm.prefix = kbdm.e1_left = 0;
            } else {
                *waits = 1;
                irq_restore(f);
                break;
            }
        }
        n = raw ? 1 : key_rest ? key_rest : key_length(keyq[tail]);
        for (i = 0; i < n; i++) buf[i] = keyq[(tail + i) % sizeof(keyq)];
        /* Who holds a key is decided in the order VKD gets the bytes: a release
           of a key the other keyboard still holds is not sent. */
        before = kbdm;
        i = 1;
        if (raw) {
            u8 prefix = kbdm.prefix, e1 = kbdm.e1_left;
            int r;
            if (kbd_older) {
                kbdm.prefix = kbd_older_prefix;
                kbdm.e1_left = kbd_older_e1;
            }
            r = kbm_ps2(&kbdm, buf[0]);
            if (kbd_older) {
                kbd_older_prefix = kbdm.prefix;
                kbd_older_e1 = kbdm.e1_left;
                kbdm.prefix = prefix;
                kbdm.e1_left = e1;
            }
            if (r == KBM_DROP) i = 0;
            else if (r != KBM_PASS) buf[0] = (u8)r;
        } else if (!key_rest) {
            i = kbm_i2c(&kbdm, buf, n);
        }
        if (!i) {
            if (raw && kbd_older) kbd_older--;
            keyq_tail = (tail + n) % sizeof(keyq);
            sent += n;
            irq_restore(f);
            continue;
        }
        kbd_forcing = 1;
        left = vkd_force_keys(buf, n);
        kbd_forcing = 0;
        /* What VKD did not take has not happened. */
        if (left == n && !key_rest) {
            kbdm = before;
        } else if (raw) {
            if (kbd_older) kbd_older--;
            if (kbm_blocked(&kbdm)) kbdm_since = plat_ms();
        }
        if (!hid_key_discard) {
            keyq_tail = (tail + n - left) % sizeof(keyq);
            sent += n - left;
            /* A key VKD took nothing of is chosen again. */
            if (!raw) key_rest = key_rest || left < n ? (u8)left : 0;
        }
        irq_restore(f);
        if (left) break;
    }
    return sent;
}
#endif

static u32 drain_keys(void)
{
    u8 buf[KEY_BATCH];
    u32 f = irq_save(), tail, head, n = 0, accepted = 0, sent = 0;
    int release, waits = 0;

    if (hid_key_owner || keyq_tail == keyq_head || vxd_serial_system_exit()) {
        irq_restore(f);
        return 0;
    }
    /* Neither the event nor shutdown can advance the tail during VKD. */
    hid_key_owner = 1;
    irq_restore(f);
    if (!keys_ready()) goto done;
#ifdef WIN9X
    if (kbdm.keyboards) {
        sent = drain_merged(&waits);
        goto done;
    }
#endif

    f = irq_save();
    if (hid_key_discard) {
        irq_restore(f);
        goto done;
    }
    head = keyq_head;
    tail = keyq_tail;
    release = hid_release_only();
    while (tail != head && n < sizeof(buf)) {
        unsigned skip = release ? keyq_make[tail] : 0;

        if (skip) {
            if (n) break;
            /* Only a make whose first byte is still queued can be skipped. */
            tail = (tail + skip) % sizeof(keyq);
            keyq_tail = tail;
            sent += skip;
        } else {
            buf[n++] = keyq[tail];
            tail = (tail + 1) % sizeof(keyq);
        }
    }
    irq_restore(f);
    if (n && !vxd_serial_system_exit() && !hid_key_discard && (!hid_release_only() || release))
        accepted = n - vkd_force_keys(buf, n);
done:
    f = irq_save();
    if (!hid_key_discard) {
        sent += accepted;
        keyq_tail = (keyq_tail + accepted) % sizeof(keyq);
    }
    hid_key_owner = 0;
    if (hid_key_discard) {
        hid_key_discard = 0;
        discard_keys();
    }
    irq_restore(f);
    if (waits) retry_keys();
    return sent;
}

static void finish_input_exit(void)
{
    u32 f;

    /* A touch host can release a held key while its I2C client stops. */
    hid_drain_exit_keys();

    f = irq_save();
    discard_keys();
    m_dx = m_dy = m_dz = m_dw = 0;
    m_absnew = 0;
    m_bq_tail = m_bq_head;
    irq_restore(f);
}

static void hid_drain_exit_keys(void)
{
    u32 remaining = sizeof(keyq);

    while (!vxd_serial_system_exit()) {
        u32 sent = drain_keys();
        if (!sent || sent >= remaining) break;
        remaining -= sent;
    }
}

int vxd_hid_unloading(void)
{
    return hid_unloading;
}

int vxd_serial_ready(void)
{
    return serial_ready;
}

int vxd_serial_route_blocked(void)
{
    return !mcb_sel && hid_mouse_selection == HID_MOUSE_FOREIGN;
}

int vxd_serial_system_exit(void)
{
    return serial_exit == SERIAL_AT_SYSTEM_EXIT;
}

/* Called with interrupts disabled. A running check may have consumed its latch.
   The dynamic load's own PLAT lookup, and the callback queued for it, are no
   notification for serial touch. */
int vxd_serial_check_pending(void)
{
    return hid_com1_unresolved || (hid_arrival_pending && !hid_arrival_dynamic) || hid_checking ||
           hid_serial_refresh || ((hid_plat_event || hid_arrival_appy) && !hid_arrival_lookup_only());
}

/* The caller owns the pointer lock. An arrival after admission gets its own
   check. The running check consumed the arrival before reading the options. */
int vxd_serial_open_allowed(int from_check, u32 number)
{
    u32 f = irq_save();
    int admitted = serial_ready && serial_exit == SERIAL_RUNNING;
    int route_blocked = vxd_serial_route_blocked();
    int allowed = admitted && !route_blocked && !(number == 1 && hid_com1_unresolved) &&
                  !(hid_arrival_pending && !hid_arrival_dynamic) &&
                  !(from_check ? hid_mouse_recheck :
                    hid_checking || hid_serial_refresh ||
                    ((hid_plat_event || hid_arrival_appy) && !hid_arrival_lookup_only()));

    if (admitted && !allowed && !from_check && !route_blocked) hid_serial_refresh = 1;
    irq_restore(f);
    return allowed;
}

void vxd_queue_serial(void)
{
    u32 f = irq_save();
    if (serial_ready) serial_deferred = !hid_queue_serial();
    irq_restore(f);
}

int vxd_request_serial_reload(void)
{
    u32 f = irq_save();
    int queued = serial_ready && hid_queue_serial();
    if (queued) serial_reload_pending = 1;
    irq_restore(f);
    return queued;
}

#ifdef WIN9X
/* Record 0039: VMOUSE.VXD must not cancel an event that is no longer its own. */
static void vmouse_cancel_guard(void)
{
    int state = vmfix_install();

    (void)state;
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: VMOUSE cancel guard state %d\n", state));
}
#endif

/* Count every open of a port. An open already in progress would be missed, so
   the hook is set only while Windows starts, before any program runs. */
static void hook_port_open(void)
{
    u32 f;

    if (open_hooked) return;
    if (!open_semaphore) open_semaphore = vmm_create_semaphore();
    if (!open_semaphore) return;
    f = irq_save();
    open_hooked = vcomm_hook_open();
    irq_restore(f);
}

static int unhook_port_open(void)
{
    u32 f = irq_save();
    int unhooked = !open_hooked || (!open_inside && vcomm_unhook_open());

    if (unhooked) open_hooked = open_retry = 0;
    irq_restore(f);
    if (unhooked && open_semaphore) {
        vmm_destroy_semaphore(open_semaphore);
        open_semaphore = 0;
    }
    return unhooked;
}

/* Both run in the thread of the program that opens a port. */
void __cdecl vxd_open_enter(void)
{
    u32 thread = vmm_cur_thread(), f = irq_save();

    ++open_inside;
    while (open_owner && open_owner != thread) {
        ++open_waiters;
        irq_restore(f);
        vmm_wait_semaphore(open_semaphore);
        f = irq_save();
    }
    if (!open_owner) ++open_count;
    irq_restore(f);
}

void __cdecl vxd_open_leave(void)
{
    u32 f = irq_save();

    /* An owner starts only with no other open inside, so the count is its own. */
    if (!open_owner && !--open_count && open_retry) {
        open_retry = 0;
        if (serial_ready) serial_deferred = !hid_queue_serial();
    }
    --open_inside;
    irq_restore(f);
}

int vxd_serial_open_begin(void)
{
    u32 thread = vmm_cur_thread(), f;
    int begun = 0;

    if (!open_hooked) return -1;
    f = irq_save();
    if (open_count) open_retry = 1;
    else {
        open_owner = thread;
        begun = 1;
    }
    irq_restore(f);
    return begun;
}

void vxd_serial_open_end(void)
{
    u32 f = irq_save();
    unsigned waiters = open_waiters;

    open_owner = open_waiters = 0;
    irq_restore(f);
    while (waiters--) vmm_signal_semaphore(open_semaphore);
}

int vxd_serial_port_wait(void)
{
    return serial_appy || serial_appy_requesting || open_retry;
}

int vxd_serial_port_time(int closing)
{
    u32 available, h, f, runs;

    if (serial_at_appy) return 1;
    available = shell_query_appy();
    if ((available & QAAFL_APPYNOW) || (closing && !available)) return 1;
    f = irq_save();
    if (serial_appy || serial_appy_requesting || vxd_serial_system_exit()) {
        irq_restore(f);
        return 0;
    }
    serial_appy_requesting = 1;
    runs = serial_appy_runs;
    irq_restore(f);
    h = shell_appy_event(thk_serial_appy, 0);
    f = irq_save();
    serial_appy_requesting = 0;
    if (runs == serial_appy_runs) {
        if (h && vxd_serial_system_exit()) shell_cancel_appy_event(h);
        else serial_appy = h;
    }
    irq_restore(f);
    return 0;
}

static void run_serial_work(int at_appy)
{
    u32 f = irq_save();
    int stop = hid_stop_owed() && (at_appy || serial_exit == SERIAL_STOPPING);

    if (serial_stop_inline || (!stop && !serial_ready)) {
        irq_restore(f);
        return;
    }
    ++serial_running;
    if (stop) serial_stop_attempt = plat_ms();
    /* An already armed timer must not shorten the next stop attempt's wait. */
    if ((stop || sertouch_release_pending()) && key_timer) {
        vmm_cancel_timeout(key_timer);
        key_timer = 0;
    }
    irq_restore(f);
    if (!stop && vmm_version() >= 0x400) vxd_retry_poll();
    if (stop) {
        hid_shutdown_serial(serial_exit == SERIAL_STOPPING, at_appy);
    } else if (core_pointer_enter()) {
        int admitted, reload;
        f = irq_save();
        serial_at_appy = at_appy;
        admitted = serial_ready && serial_exit == SERIAL_RUNNING;
        reload = serial_reload_pending;
        serial_reload_pending = serial_deferred = 0;
        if (admitted) sertouch_sample_work();
        irq_restore(f);
        if (admitted) {
            sertouch_release();
            if (reload && !sertouch_reload()) {
                /* A suspension came first. The accepted request is still owed. */
                f = irq_save();
                if (serial_ready) serial_reload_pending = 1;
                irq_restore(f);
            }
            sertouch_event();
        }
        serial_at_appy = 0;
        core_pointer_leave();
    } else {
        f = irq_save();
        if (serial_ready) serial_deferred = 1;
        irq_restore(f);
    }
    retry_keys();
    f = irq_save();
    --serial_running;
    irq_restore(f);
}

void __cdecl vxd_serial_event(void)
{
    serial_event = 0;
    run_serial_work(0);
}

void __cdecl vxd_serial_appy(u32 ref)
{
    (void)ref;
    serial_appy = 0;
    ++serial_appy_runs;
    run_serial_work(1);
}
#endif

void __cdecl vxd_event(u32 vm, struct crs *c)
{
    u32 f = irq_save();
    int poll = ev_pending & EV_POLL;
    (void)vm; (void)c;
#ifdef PKG_HID
    if (hid_exit_closed && !hid_release_only()) {
        ev_pending &= ~EV_KEYS;
        irq_restore(f);
        return;
    }
#endif
#ifdef WIN9X
#ifdef PKG_HID
    ++hid_key_running;
#endif
    if (vmm_version() >= 0x400) {
        ev_pending &= ~EV_KEYS;
        poll = 0;
    } else
#endif
    ev_pending = 0;
    irq_restore(f);
    if (poll) {
#ifdef WIN9X
        run_poll(0);
#else
        f = irq_save();
        poll = RECOVER_POLL(1, "global-event");
        irq_restore(f);
        if (poll) suspend_polling();
        if (started) {
            core_poll();
            recover_after_poll();
        }
#endif
    }
#ifdef PKG_HID
    drain_keys();
#else
    if (keyq_tail != keyq_head && keys_ready()) {
        u8 buf[64];
        u32 n = 0, left, tail = keyq_tail;
        /* Keep the bytes reserved until VKD accepts them. */
        while (tail != keyq_head && n < sizeof(buf)) {
            buf[n++] = keyq[tail];
            tail = (tail + 1) % sizeof(keyq);
        }
        left = n ? vkd_force_keys(buf, n) : 0;
        f = irq_save();
        keyq_tail = (keyq_tail + n - left) % sizeof(keyq);
        irq_restore(f);
    }
#endif
    retry_keys();
#if defined(WIN9X) && defined(PKG_HID)
    f = irq_save();
    --hid_key_running;
    irq_restore(f);
#endif
}

static u32 timer_ms = 16;

static void cancel_poll_timer(void)
{
    u32 f = irq_save();
    if (poll_timer) vmm_cancel_timeout(poll_timer);
    poll_timer = 0;
#ifdef PKG_HID
    hid_queue_arrival(0);
    hid_arm_retry();
#endif
    irq_restore(f);
}

#ifdef PKG_HID
/* The PS/2 module can finish VTD cleanup from a callback already queued.
   Its build routes new aux work through these admission checks. */
u32 __cdecl hid_aux_set_timeout(u32 ms, void *fn, u32 ref)
{
    if (hid_exit_closed || hid_unloading) return 0;
    return vmm_set_timeout(ms, fn, ref);
}

u32 __cdecl hid_aux_priority_event(u32 boost, u32 vm, u32 flags, u32 ref,
                                  void *fn, u32 timeout)
{
    if (hid_exit_closed || hid_unloading) return 0;
    return vmm_priority_event(boost, vm, flags, ref, fn, timeout);
}
#endif

static void arm_poll_timer(void)
{
#ifdef PKG_HID
    if (hid_exit_closed || hid_unloading) return;
#endif
    poll_timer = vmm_set_timeout(timer_ms, (void *)thk_timer, 0);
#ifdef RDCH_I2C_TRACE
    if (!poll_timer)
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                "i2c-trace timer arm-zero %lu\n", plat_ms()));
#endif
}

/* The timeout only arms timers and queues events on Windows 9x. */
void __cdecl vxd_timer(u32 vm, struct crs *c)
{
    u32 f = irq_save();
    int suspend = 0;
    (void)vm; (void)c;
#ifdef RDCH_I2C_TRACE
    {
        u32 now = plat_ms(), gap = now - trace_timer_entry_ms;
        trace_poll_window(now);
        if (trace_timer_seen && gap > trace_timer_gap_max) trace_timer_gap_max = gap;
        if (trace_timer_seen && gap > TIMER_TRACE_GAP_MS)
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                    "i2c-trace timer entry-gap %lu %lu\n", now, gap));
        trace_timer_entry_ms = now;
        trace_timer_seen = 1;
    }
#endif
    poll_timer = 0;    /* the timeout has fired */
#ifdef PKG_HID
    if (hid_exit_closed) {
        if (hid_release_only()) {
            if (!key_timer) {
                if (serial_shutdown_pending) hid_retry_serial_stop();
                hid_retry_release_work();
            }
            if (hid_release_work_pending())
                poll_timer = vmm_set_timeout(KEY_RETRY_MS, (void *)thk_timer, 0);
            if (!poll_timer) retry_keys();
        }
        irq_restore(f);
        return;
    }
    hid_watch_platform_buttons();
#endif
    if (!started && !poll_transition) {
        irq_restore(f);
        return;
    }
    arm_poll_timer();
#ifdef PKG_HID
    settle_rate();
    if (serial_ready && (serial_deferred || (started && core_up && sertouch_due(plat_ms()))))
        serial_deferred = !hid_queue_serial();
    if (serial_exit == SERIAL_STOPPING && serial_shutdown_pending) {
        if (!key_timer) hid_retry_serial_stop();
        retry_keys();
    }
#endif
    if (started) {
#ifdef WIN9X
        /* Keep the live poll reservation while recovering its timer. */
        if (ev_pending & EV_POLL) {
#ifdef RDCH_I2C_TRACE
            trace_poll_pending();
#endif
            if (!poll_timer) RECOVER_POLL(0, "timer-pending");
        } else
#ifdef PKG_HID
        if (!appy_poll_due(plat_ms())) {
            /* A lost timer is noted here, as no poll may follow that would
               find it. */
            if (!poll_timer) RECOVER_POLL(0, "timer-paced");
            /* With no timer of either kind nothing asks again: this tick
               reserves its event, due or not. */
            if (!poll_timer && !key_timer && !queue_event(EV_POLL))
                suspend = RECOVER_POLL(vmm_version() < 0x400, "timer-queue-failed");
        } else if (!queue_event(EV_POLL))
            suspend = RECOVER_POLL(vmm_version() < 0x400, "timer-queue-failed");
        else if (!poll_timer)
            RECOVER_POLL(0, "timer-lost");
#else
        if (!queue_event(EV_POLL))
            suspend = RECOVER_POLL(vmm_version() < 0x400, "timer-queue-failed");
#endif
#else
        if (!queue_event(EV_POLL))
            suspend = RECOVER_POLL(vmm_version() < 0x400, "timer-queue-failed");
#endif
    }
    if (keyq_head != keyq_tail) queue_event(EV_KEYS);
#if defined(WIN9X) && defined(PKG_HID)
    /* An I2C device the event may read, an SMBus pad, or a PS/2 pad whose
       tap timers the event runs. */
    if (input_event() && started && (hid_i2c_event_wanted() || smbtp_active() || mouse_driven))
        input_due = 1;
    queue_keys_event();
#ifdef RDCH_I2C_TRACE
    if (!hid_exit_closed && sysvm && input_event() && m_pending) ++trace_input.pending;
#endif
#endif
    queue_mouse_event();
#ifdef PKG_HID
    hid_arm_retry();
    hid_queue_arrival(0);
    hid_diag_tick();
#endif
    irq_restore(f);
    if (suspend) suspend_polling();
}

/* Deliver accumulated pointer input in the system VM. Windows 3.x uses
   09h. On 95, 98 and Me, the event is raised for a key-protocol client
   and gated for an older mouse driver. */
static void deliver_batch(struct crs *c, u32 raised, int gated, u32 entry)
{
    s32 dx, dy, dz, dw;
    u32 b, f, abs, sel, off, generation, last, edge_abs, edge_pos = 0, held;
    u8 saved[sizeof(saved_client)];
    volatile u32 *pend = gated ? &m_gpending : &m_pending;
#if defined(WIN9X) && defined(PKG_HID)
    u32 keys;
    unsigned calls = 0;
#else
    (void)entry;
#endif
    for (;;) {
        f = irq_save();
#ifdef PKG_HID
        if (hid_exit_closed && !hid_release_only()) {
            *pend = 0;
            irq_restore(f);
            return;
        }
#endif
#if defined(WIN9X) && defined(PKG_HID)
        /* Bound one raised dispatch; the rest goes to a new event, charged
           first so its boost follows the budget. A client registered
           meanwhile gets the event its protocol allows. */
        if (raised && (calls >= INPUT_CALLS_MAX || !m_client_keys) && mcb_sel && MOUSE_WORK()) {
            input_charge_since(entry);
            *pend = 0;
            queue_mouse_event();
            irq_restore(f);
            /* A refused continuation is retried by the timer. */
            retry_keys();           /* admits by the slot this client needs */
            return;
        }
        /* A gated event queued for a legacy client can run after a client
           with the key protocol registered: that client is called only
           from the input event. */
        if (gated && m_client_keys) {
            *pend = 0;
            queue_mouse_event();
            irq_restore(f);
            retry_keys();
            return;
        }
#endif
        dx = m_dx; dy = m_dy; dz = m_dz; dw = m_dw;
        /* the next button change in order, with the motion so far */
        edge_abs = 0;
        if (m_bq_tail != m_bq_head) {
            b = m_bq[m_bq_tail];
            edge_abs = m_bqabs[m_bq_tail];
            edge_pos = m_bqpos[m_bq_tail];
            m_bq_tail = (m_bq_tail + 1) % MBQLEN;
        } else {
#ifdef PKG_HID
            b = m_bq_last = m_buttons;
#else
            b = m_last_buttons;
#endif
        }
        m_dx = m_dy = m_dz = m_dw = 0;
        abs = m_absnew;
        m_absnew = 0;
        held = m_absheld;
        m_absheld = 0;
        /* A button change goes out where it happened, so that a drag's press
           lands where the finger went down; a position that has moved on since
           follows. With motion or a wheel waiting, the batch stays one. */
        if (edge_abs != MBQ_SCREEN && abs && screen_change_waits()) {
            /* The waiting position is the screen change's. */
            abs = 0;
            m_absnew = 1;
            m_absheld = held;
        }
        if (edge_abs == MBQ_SCREEN) {
            /* What waits follows the change. */
            m_dx = dx; m_dy = dy; m_dz = dz; m_dw = dw;
            dx = dy = dz = dw = 0;
        }
        if (edge_abs && !dx && !dy && !dz && !dw) {
            abs = 1;
            dx = (s32)(edge_pos & 0xFFFF);
            dy = (s32)(edge_pos >> 16);
            m_absnew = (u32)dx != (m_absx & 0xFFFF) || (u32)dy != (m_absy & 0xFFFF);
            m_absheld = m_absnew;
        } else if (abs) {
            if (held) {
                /* Motion that came while the position waited follows it. */
                m_dx = dx;
                m_dy = dy;
            }
            dx = (s32)m_absx;           /* tablet: normalized position, DI = 1 */
            dy = (s32)m_absy;
            /* The latest position goes out: no queued change may take the
               pointer back. */
            for (held = 0; held < MBQLEN; ++held)
                if (m_bqabs[held] != MBQ_SCREEN) m_bqabs[held] = 0;
        }
#ifdef PKG_HID
        /* Nothing was put back: what the screens gave is on its way. */
        if (!m_dx && !m_dy && !m_dz && !m_dw) screensink_delivered(&hid_screen_sink);
#endif
        sel = mcb_sel;
#ifdef PKG_HID
        /* While the serial module stops at exit, only releases reach the
           client: no motion, and no button the client does not hold. */
        if (hid_release_only()) {
            dx = dy = dz = dw = abs = 0;
            b &= m_last_buttons;
            if (m_bq_tail == m_bq_head) b &= m_buttons;
        }
#endif
        if ((!abs && !dx && !dy && !dz && !dw && b == m_last_buttons) || !sel) {
#ifdef PKG_HID
            /* A release-only pass skips a batch with no release and goes on
               to the next queued button change. */
            if (sel && hid_release_only() && !MOUSE_QUEUE_EMPTY()) {
                irq_restore(f);
                continue;
            }
#endif
#if defined(WIN9X) && defined(PKG_HID)
            if (raised) input_charge_since(entry);
#endif
            *pend = 0;
            irq_restore(f);
            break;
        }
        off = mcb_off;
        generation = m_generation;
        last = m_last_buttons;
        irq_restore(f);
        if (!abs) {
            if (dx > 32767) dx = 32767;
            if (dx < -32767) dx = -32767;
            if (dy > 32767) dy = 32767;
            if (dy < -32767) dy = -32767;
        }
        vmm_save_client(saved, c);
        vmm_begin_nest(c);
        /* AX=1 and AX=2 come from system VM code, which has not run since
           the snapshot, and exit can start while the nest begins; check
           again at the call. */
        f = irq_save();
        if (generation != m_generation) sel = 0;
#ifdef PKG_HID
        if (hid_exit_closed && !hid_release_only()) sel = 0;
        if (hid_release_only()) {
            dx = dy = dz = dw = abs = 0;
            b &= last;
            if (m_bq_tail == m_bq_head) b &= m_buttons;
            if (b == last) sel = 0;     /* no release in this batch */
        }
#endif
        c->eax = (u16)dx;
        c->ebx = (u16)dy;
        c->ecx = (u16)b | (last << 8);
        c->edx = (u16)dz;
        c->esi = (u16)dw;
        c->edi = abs | raised;
        /* Simulate_Far_Call only stages the transfer: exit cannot start
           between the last check and the staged batch. Resume_Exec runs
           the client. A client registered during the call sets its own
           baseline over this one. */
        if (sel) {
            vmm_far_call(sel, off, c);
            m_last_buttons = b;
        }
        irq_restore(f);
        if (sel) {
#ifdef RDCH_I2C_TRACE
            u32 far_start = plat_ms(), now, far_ms;
#endif
            vmm_resume_exec(c);
#ifdef RDCH_I2C_TRACE
            /* The client runs inside Resume_Exec: far= is the mouse
               driver's call, USER's Mouse_Event included. */
            now = plat_ms();
            far_ms = now - far_start;
            f = irq_save();
            if (raised) {
                ++trace_input.far_calls;
                if (far_ms > trace_input.far_max) trace_input.far_max = far_ms;
            } else {
                ++trace_input.gated_calls;
                if (far_ms > trace_input.gated_far_max) trace_input.gated_far_max = far_ms;
            }
            irq_restore(f);
            if (far_ms > POLL_TRACE_SLOW_MS) {
                if (raised)
                    trace_input_slow(now, trace_input_age, trace_input_read_ms, far_ms);
                else
                    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                            "i2c-trace gated slow %lu far=%lu\n", now, far_ms));
            }
#endif
        }
#if defined(WIN9X) && defined(PKG_HID)
        /* AH: back and forward keys the client holds for the gated call,
           from a client that said at AX=1 that it answers. */
        keys = sel && raised && m_client_keys ? (c->eax >> 8) & 0xFF : 0;
        ++calls;
#endif
        vmm_end_nest(c);
        vmm_restore_client(saved, c);
#if defined(WIN9X) && defined(PKG_HID)
        f = irq_save();
        /* Keys answer only the client that was called. */
        if (sel && keys && generation == m_generation) {
            m_keys_want = 1;
            queue_keys_event();
        }
        irq_restore(f);
#endif
    }
}

void __cdecl vxd_vmevent(u32 vm, struct crs *c)
{
#if defined(WIN9X) && defined(PKG_HID)
    u32 f, entry = plat_ms();
    int due;
#endif
    (void)vm;
#if defined(WIN9X) && defined(PKG_HID)
    if (input_event()) {
        f = irq_save();
#ifdef RDCH_I2C_TRACE
        trace_input_entry(entry);
#endif
        due = input_due && !hid_exit_closed && started && !poll_suspended;
        input_due = 0;
        irq_restore(f);
        /* All reads come before the first call into the system VM. */
#ifdef RDCH_I2C_TRACE
        if (due) {
            u32 read_start = plat_ms(), now;
            core_poll_input();
            now = plat_ms();
            trace_input_read_ms = now - read_start;
            f = irq_save();
            if (trace_input_read_ms > trace_input.read_max)
                trace_input.read_max = trace_input_read_ms;
            irq_restore(f);
            if (trace_input_read_ms > POLL_TRACE_SLOW_MS)
                trace_input_slow(now, trace_input_age, trace_input_read_ms, 0);
        }
#else
        if (due) core_poll_input();
#endif
        f = irq_save();
        if (mcb_sel && !m_client_keys) {
            /* keybd_event inline: delivery waits for the gated event. */
            input_charge_since(entry);
            m_pending = 0;
            queue_mouse_event();
            irq_restore(f);
            retry_keys();
            return;
        }
        irq_restore(f);
        deliver_batch(c, HID_MOUSE_RAISED, 0, entry);
        return;
    }
    deliver_batch(c, 0, 0, 0);
#else
    deliver_batch(c, 0, 0, 0);
#endif
}

#if defined(WIN9X) && defined(PKG_HID)
void __cdecl vxd_vmgated(u32 vm, struct crs *c)
{
    (void)vm;
    deliver_batch(c, 0, 1, 0);
}
#endif

#if defined(WIN9X) && defined(PKG_HID)
/* The gated keys event (4Bh, or 09h on Windows 95): the mouse client
   sends the back and forward keys it holds. */
void __cdecl vxd_mousekeys(u32 vm, struct crs *c)
{
    u32 f = irq_save(), sel, off, generation;
    u8 saved[sizeof(saved_client)];
    (void)vm;
    /* The demand may have been cleared by AX=1 or AX=2 since it was queued.
       The reservation stays until the call returns, so no second keys
       call nests into this one. */
    sel = hid_exit_closed || !m_keys_want || !m_client_keys ? 0 : mcb_sel;
    m_keys_want = 0;
    off = mcb_off;
    generation = m_generation;
    if (!sel) {
        m_keys_pending = 0;
        irq_restore(f);
        return;
    }
    irq_restore(f);
    vmm_save_client(saved, c);
    vmm_begin_nest(c);
    c->edi = HID_MOUSE_KEYS;
    f = irq_save();
    if (generation != m_generation || hid_exit_closed || !m_client_keys) sel = 0;
    /* Staged before exit can start; Resume_Exec runs the client. */
    if (sel) vmm_far_call(sel, off, c);
    irq_restore(f);
    if (sel) vmm_resume_exec(c);
    vmm_end_nest(c);
    vmm_restore_client(saved, c);
    f = irq_save();
    m_keys_pending = 0;
    queue_keys_event();             /* keys added during the call */
    irq_restore(f);
}
#endif

#ifndef PKG_HID
const struct i2c_bus_if * __cdecl vxd_get_bus_interface(void);
#endif

#ifdef PKG_HID
static void hid_api_version(struct crs *c)
{
    c->eax = HID_VERSION;
    c->ecx = hid_version_caps(&c->edx, 0);
    c->eflags &= ~1UL;
}

static int hid_api_control(u32 vm, struct crs *c, int v86)
{
    u32 fn = c->eax & 0xffff;

    /* 35h to 37h are the serial touch module's 810h to 812h (record 0002, 26.1). */
    if ((fn >= RDCHAPI_GET_DIAGNOSTICS && fn <= RDCHAPI_GET_SNAPSHOT) ||
        (fn >= RDCHAPI_TOUCH_35 && fn <= RDCHAPI_TOUCH_37))
        hid_diag_api(vm, c, v86);
    else
        return 0;
    return 1;
}
#endif

/* V86 API: called by PLATDRV.SYS. AX = 0 DOS request (ES:BX), 1 API request (ES:BX), 2 poll,
   3 and 4 queue or consume the uninstaller's PS/2 restore. While pending,
   3 returns zero and 4 returns FFFEh. Function 3 keeps the legacy FFFFh
   failure code. Function 4 uses FFFDh for failure and FFFCh for stand-ins.
   Function 20h returns the ring-0 bus table and RDCP signature to the system VM. */
void __cdecl vxd_v86api(u32 vm, struct crs *c)
{
    u32 fn = c->eax & 0xFFFF;
    u32 ptr = ((u32)c->es << 16) | (c->ebx & 0xFFFF);
#ifdef PKG_HID
    if (!fn) {
        hid_api_version(c);
        return;
    }
    if (hid_api_control(vm, c, 1)) return;
#else
    if (fn == PLAT_API_GET_BUS_TABLE) {
        /* The ring-0 table and its locking assume the system VM. */
        c->edx = 0;
        if (vm && vm == sysvm) {
            c->edx = (u32)vxd_get_bus_interface();
            c->ecx = PLAT_QUERY_SIG;
        }
        c->eax = c->edx ? 0 : 0xFFFF;
        return;
    }
#endif
#ifdef WIN9X
    if (fn == 3 || fn == 4) {
        u32 failure = fn == 3 ? 0xFFFF : 0xFFFD;
        if (vmm_version() < 0x400) {
            c->eax = failure;
            return;
        }
        if (pnp_shutting_down()) {
            c->eax = failure;
            return;
        }
#ifdef PKG_HID
        if (hid_exit_closed || hid_unloading) {
            c->eax = failure;
            return;
        }
#endif
        if (!restore_event && !restore_complete)
            restore_event = shell_appy_event(thk_restore_appy, 0);
        if (restore_complete) {
            if (restore_result < 0) c->eax = failure;
            else if (fn == 4 && restore_result >= PS2_RESTORE_STAND_IN) c->eax = HOST_PS2_STAND_IN;
            else c->eax = (u32)restore_result & 0xFFFF;
            if (fn == 4) restore_complete = 0;
        } else {
            c->eax = !restore_event ? failure : fn == 4 ? 0xFFFE : 0;
        }
        return;
    }
#endif
    if (!started) {
        c->eax = 0xFFFF;
        return;
    }
    cur_high = *(u32 *)(vm + 4);
    vmm_begin_crit();
    switch (fn) {
    case 1:
    {
        struct winapireq *r = plat_rm(ptr);
        r->status = (u16)core_api(r);
        c->eax = r->status;
        break;
    }
    case 2:
        c->eax = 0;
#ifdef WIN9X
        if (vmm_version() >= 0x400) {
            u32 f = irq_save();
            if (!queue_event(EV_POLL)) c->eax = 0xFFFF;
#ifdef PKG_HID
            else poll_asked = 1;
#endif
            irq_restore(f);
        } else
#endif
        core_poll();
        break;
    default:
        c->eax = 0xFFFF;
    }
    vmm_end_crit();
#ifdef WIN9X
    vxd_retry_poll();
#else
    if (fn == 2) recover_after_poll();
#endif
}

/* The PM callback proves which mouse driver is running. A managed mouse uses
   its devnode IRQ, including when registration retries a deferred start. */
static int register_ps2(void)
{
#ifdef WIN9X
    if (vmm_version() >= 0x400) {
        int managed;
#ifdef PKG_HID
        if (!hid_coexist_refresh()) return -1;
        /* The callback also receives pointer reports from outside PS/2. */
        if (hid_ps2_port_owned) return 0;
#endif
        if (pm_mouse_bios_only) return 0;
#ifdef PKG_HID
        if (!hid_ps2_claim_allowed()) return -1;
#endif
        managed = pnp_ps2_register();
        if (managed <= 0) return managed;
    }
#endif
    if (vxd_core_up() && !ps2_status()) {
        if (ps2_start(12)) vxd_mouse_release();
        else vxd_mouse_update();
    }
    return 0;
}

#ifdef WIN9X
/* Complete PLATMOU's PS/2 request in the system VM. A failed core
   attempt gives PLATMOU a zero status so it enables BIOS reporting. */
void vxd_pm_start_complete(int core_started)
{
    struct crs *c;
    u32 status, f, sel, off, generation;
    u8 saved[sizeof(saved_client)];
    f = irq_save();
    if (!pm_mouse_pending) {
        irq_restore(f);
        return;
    }
    pm_mouse_pending = 0;
    generation = m_generation;
    irq_restore(f);
    if (!mcb_sel || pnp_shutting_down()) return;
    if (core_started && vxd_core_up()) register_ps2();
    if (!mcb_sel || pnp_shutting_down()) return;
    status = core_started ? mouse_status() : 0;
#ifdef PKG_HID
    /* A failed core start does not grant access to an occupied port. */
    if (hid_ps2_port_owned) status = HID_PS2_LEAVE_ALONE;
#endif
    f = irq_save();
    sel = generation == m_generation ? mcb_sel : 0;
    off = mcb_off;
    irq_restore(f);
    /* The client that asked has gone or been replaced. */
    if (!sel) return;
    c = (struct crs *)*(u32 *)(vmm_sys_vm() + 8);
    vmm_save_client(saved, c);
    vmm_begin_nest(c);
    c->edi = HOST_MOUSE_PS2_READY;
    c->ebx = status;
    f = irq_save();
    if (generation != m_generation || pnp_shutting_down()
#ifdef PKG_HID
        || hid_exit_closed
#endif
        )
        sel = 0;
    /* An older mouse client may enable BIOS reporting on any undriven reply. */
    else if (!(status & 1)) pm_mouse_bios_only = 1;
    /* Staged before exit can start; Resume_Exec runs the client. */
    if (sel) vmm_far_call(sel, off, c);
    irq_restore(f);
    if (sel) vmm_resume_exec(c);
    vmm_end_nest(c);
    vmm_restore_client(saved, c);
}
#endif

/* PM API: AX=0 returns version in EAX, core state in EBX, and capabilities in ECX.
   AX=1 register CX:DX mouse callback (PLATMOU.DRV),
   AX=2 unregister, AX=3 API request at CX:DX (real-mode address),
   AX=4 PS/2 mouse state -> BX (bit 0: driven by the VxD, bit 1 wheel,
   bit 2 buttons 4 and 5). RDCHID also returns status in BX for AX=1 and
   sets HID_PS2_LEAVE_ALONE when another driver owns the port.
   AX=1 returns FFFFh if requested hardware recovery
   fails. BX=PLAT_PM_MOUSE_ASYNC on entry opts into a PENDING result and a
   callback with DI=PLAT_MOUSE_PS2_READY after the deferred attempt. The
   callback stays registered for input when the core is available. The
   matching PLATMOU is required for the quiet wait: older PLATMOU builds
   can program the BIOS mouse path immediately after synchronous registration. */
void __cdecl vxd_pmapi(u32 vm, struct crs *c)
{
#ifdef PKG_HID
    if (hid_api_control(vm, c, 0)) return;
#endif
    switch (c->eax & 0xFFFF) {
    case 0:
#ifdef PKG_HID
        hid_api_version(c);
        c->ebx = vxd_core_up();
#else
        c->eax = WIN_VERSION;
        c->ebx = vxd_core_up();
        c->ecx = WINHID_MOVE_CAPS;
#endif
        break;
    case 1: {
        int failed = 0;
#ifdef PKG_HID
        int was_foreign = vxd_serial_route_blocked();
#endif
#ifdef WIN9X
        u32 f;
        int pending = 0;
        if (vxd_deferred_boot() && pnp_shutting_down()) {
            c->eax = 0xFFFF;
            break;
        }
        if (pm_mouse_pending || pm_mouse_bios_only) pnp_cancel_core_start(NULL);
        pm_mouse_pending = pm_mouse_bios_only = 0;
        f = irq_save();
#else
        u32 f = irq_save();
#endif
        mouse_registered = 0;
        ++m_generation;
#if defined(WIN9X) && defined(PKG_HID)
        client_seen = 1;
        /* The client queues back and forward for the gated call. */
        m_client_keys = (c->edi & 0xFFFF) == HID_PM_MOUSE_KEYS;
        m_keys_want = 0;
#endif
        mcb_sel = c->ecx & 0xFFFF;
        mcb_off = c->edx & 0xFFFF;
        m_dx = m_dy = m_dz = m_dw = 0;
        m_absnew = 0;
        m_bq_tail = m_bq_head;
        m_bq_last = m_last_buttons = m_buttons;
        irq_restore(f);
        vxd_input_init();
        if (mcb_sel) {
#ifdef WIN9X
            if (vxd_static_start_pending()) {
                int r = vxd_core_start_pnp();
                failed = r != PNP_START_RETRY || !pnp_queue_core_start(NULL);
                pending = !failed && (c->ebx & 0xFFFF) == HOST_PM_MOUSE_ASYNC;
                pm_mouse_pending = pending;
                pm_mouse_bios_only = !pending;
#ifdef PKG_HID
                if (!pending) hid_coexist_refresh();
#endif
                goto registered;
            }
#endif
            if (poll_suspended || (static_boot && !vxd_core_up()))
                failed = start_pnp_polling(1) != 0;
            if (!failed && vxd_core_up() && ps2_status()) {
#ifdef PKG_HID
                if (!hid_coexist_refresh() || !hid_ps2_claim_allowed())
                    failed = !hid_ps2_port_owned;
                else
#endif
                {
                    ps2_reclaim();
                    failed = !ps2_status();
#ifdef WIN9X
                    if (failed) pnp_ps2_suspended();
#endif
                }
            } else if (!failed) {
#ifdef WIN9X
                ps2_resume_pending = 0;
#endif
                failed = register_ps2() != 0 || !vxd_core_up();
            }
        }
#ifdef WIN9X
        if (!failed && mcb_sel && vxd_core_up() && !pnp_shutting_down()) pnp_ps2_regfile();
registered:
#endif
#ifdef PKG_HID
        if (was_foreign && mcb_sel) hid_refresh_mouse_route();
        if (hid_ps2_port_owned && mcb_sel && !pnp_shutting_down()) failed = 0;
        c->ebx = (c->ebx & 0xFFFF0000UL) | mouse_status();
#endif
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: mouse client %04lx:%04lx\n", mcb_sel, mcb_off));
        c->eax = failed ? 0xFFFF : 0;
#ifdef WIN9X
        if (pending) c->eax = HOST_PM_MOUSE_PENDING;
#endif
        mouse_registered = !failed && mcb_sel;
        vxd_mouse_update();
        break;
    }
    case 2: {
#ifdef PKG_HID
        int had_client = mcb_sel != 0;
#endif
        u32 f = irq_save();
#if defined(WIN9X) && defined(PKG_HID)
        u32 drops = m_client_keys && (c->edi & 0xFFFF) == HID_PM_MOUSE_KEYS ? c->ecx : 0;
#endif
        ++m_generation;
        mcb_sel = 0;
#if defined(WIN9X) && defined(PKG_HID)
        m_keys_want = m_client_keys = 0;
#endif
        irq_restore(f);
#if defined(WIN9X) && defined(PKG_HID)
        if (drops)
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: mouse notifications dropped %lu\n", drops));
#endif
        mouse_registered = 0;
#ifdef WIN9X
        if (pm_mouse_pending || pm_mouse_bios_only) pnp_cancel_core_start(NULL);
        pm_mouse_pending = pm_mouse_bios_only = ps2_resume_pending = 0;
#endif
        vxd_mouse_update();
#ifdef PKG_HID
        if (had_client && vxd_serial_route_blocked()) hid_refresh_mouse_route();
#endif
        c->eax = 0;
        break;
    }
    case 4:
        c->ebx = (c->ebx & 0xFFFF0000UL) | mouse_status();
        c->eax = 0;
        break;
    case 3:
    {
        /* API request of a protected-mode client: CX:DX = real-mode address of the winapireq
           in the system VM's conventional memory */
        struct winapireq *r;
        if (!started) {
            c->eax = 0xFFFF;
            break;
        }
        cur_high = *(u32 *)(vm + 4);
        r = plat_rm(((c->ecx & 0xFFFF) << 16) | (c->edx & 0xFFFF));
        vmm_begin_crit();
        r->status = (u16)core_api(r);
        vmm_end_crit();
        c->eax = r->status;
        break;
    }
    default:
        c->eax = 0xFFFF;
    }
}

static void calibrate_tsc(void)
{
    u32 t0, t1, c0, c1;
#ifdef PKG_HID
    u32 last_ms, last_tsc, rate;
    const u32 stall_cycles = 0x20000000UL;

    if (!have_tsc) {
        measure_port();
        return;
    }
    settle_due = 0;                         /* the windows of the old calibration */
    settle_last = 0;
    /* Check for reset before the measurement lets the counter advance. */
    if (tsc_per_ms) plat_ms();
    t0 = vmm_system_time();
    last_tsc = cpu_rdtsc_lo();
    while ((t1 = vmm_system_time()) == t0)
        if (cpu_rdtsc_lo() - last_tsc >= stall_cycles) goto stalled;

    c0 = last_tsc = cpu_rdtsc_lo();
    last_ms = t1;
    while ((t0 = vmm_system_time()) - t1 < 50) {
        c1 = cpu_rdtsc_lo();
        if (t0 != last_ms) {
            last_ms = t0;
            last_tsc = c1;
        } else if (c1 - last_tsc >= stall_cycles) {
            goto stalled;
        }
    }
#else
    t0 = vmm_system_time();
    while ((t1 = vmm_system_time()) == t0) ;
    if (!have_tsc) return;
    c0 = cpu_rdtsc_lo();
    while (vmm_system_time() - t1 < 50) ;
#endif
    c1 = cpu_rdtsc_lo();
    tsc_per_us = (c1 - c0) / 50000UL;
    if (!tsc_per_us) tsc_per_us = 1;
#ifdef PKG_HID
    rate = (c1 - c0) / 50UL;
    read_clock(rate ? rate : 1);
    settle_start();
    return;
stalled:
    /* An uncalibrated millisecond clock uses VMM time. Short hardware delays
       still need a TSC rate even when the VMM clock is stopped. */
    if (!tsc_per_us) tsc_per_us = 4000;
    /* A rate kept from before is still measured over long windows. */
    if (tsc_per_ms) settle_start();
#else
    ms_base = vmm_system_time();
    tsc_base = cpu_rdtsc64();
    tsc_per_ms = (c1 - c0) / 50UL;
    if (!tsc_per_ms) tsc_per_ms = 1;
#endif
}

#ifdef PKG_HID
static u32 find_plat_dos_cb(struct crs *c)
#else
static int find_cb(struct crs *c)
#endif
{
    u32 sv[0x6C / 4];
    int id;
#ifdef PKG_HID
    u32 cb_far = 0;
    if (!c || vmm_cur_vm() != vmm_sys_vm()) return 0;
#else
    if (vxd_refdata) {
        cb_far = vxd_refdata;
        return 0;
    }
    if (!c || vmm_cur_vm() != vmm_sys_vm()) return -1;
#endif
    /* loaded from SYSTEM.INI: ask PLATDRV.SYS through INT 2Fh. Its multiplex id is not fixed,
       so every id from C0h to FFh is tried for the answer AL FFh, BX 'PL', CX 'AT' */
    vmm_save_client(sv, c);
    vmm_begin_nest_v86(c);
    for (id = PLAT_MX_FIRST; id <= PLAT_MX_LAST && !cb_far; id++) {
        c->eax = (u32)((id << 8) | 0x00);
        c->ebx = 0;
        c->ecx = 0;
        vmm_exec_int(0x2F, c);
        if ((c->eax & 0xFF) == 0xFF && (c->ebx & 0xFFFF) == PLAT_MX_BX &&
            (c->ecx & 0xFFFF) == PLAT_MX_CX)
            cb_far = ((u32)c->es << 16) | (c->edi & 0xFFFF);
    }
    vmm_end_nest(c);
    vmm_restore_client(sv, c);
#ifdef PKG_HID
    return cb_far;
#else
    return cb_far ? 0 : -1;
#endif
}

static int name_is(const char *b, const char *name)
{
    while (*name) {
        if ((*b | 0x20) != *name) return 0;
        b++;
        name++;
    }
    return !*b;
}

/* Compare the file name part of mouse.drv case-insensitively. */
static int mouse_name_is(const char *m, const char *name)
{
    const char *b = m;
    while (*m) {
        if (*m == '\\' || *m == '/') b = m + 1;
        m++;
    }
    return name_is(b, name);
}

#ifndef PKG_HID
/* record 0001, section 6: one driver owns the 8042 aux port, the mouse driver slot and each
   PCI function. WINUSB 1.4 carries the same modules, so when its DOS driver, its VxD or its
   mouse driver is already there the host does not start its pointer, I2C or SMBus parts and
   logs why. */
/* Cleared with the rest of the BSS on initial static or dynamic load.
   Refresh when executing in the system VM; use the last result elsewhere. */
static int winsys_checked, winsys;
static int winmouse_checked, winmouse_present;

static int coexist_check(struct crs *c, int allow_file)
{
    int winusb = 0, winmouse;
    /* WINUSB.SYS (the DOS driver): INT 2Fh D4h install check, answer AL FFh, BX 3357h */
    if (c && vmm_cur_vm() == vmm_sys_vm()) {
        u32 sv[0x6C / 4];
        vmm_save_client(sv, c);
        vmm_begin_nest_v86(c);
        c->eax = (WINUSB_MPLEX << 8) | 0x00;
        c->ebx = 0;
        c->ecx = 0;
        vmm_exec_int(0x2F, c);
        winsys = (c->eax & 0xFF) == 0xFF && (c->ebx & 0xFFFF) == WINUSB_MX_BX;
        vmm_end_nest(c);
        vmm_restore_client(sv, c);
        winsys_checked = 1;
    }
    if (vmm_version() >= 0x400) {
        winusb = vmm_get_ddb(WINUSB_VXD_ID) != 0;
    } else if (c && vmm_cur_vm() == vmm_sys_vm()) {
        /* Windows 3.x has no Get_DDB: INT 2Fh 1684h with the device id answers ES:DI */
        u32 sv[0x6C / 4];
        vmm_save_client(sv, c);
        vmm_begin_nest_v86(c);
        c->eax = 0x1684;
        c->ebx = WINUSB_VXD_ID;
        vmm_exec_int(0x2F, c);
        if (c->es || (c->edi & 0xFFFF)) winusb = 1;
        vmm_end_nest(c);
        vmm_restore_client(sv, c);
    }
#ifdef WIN9X
    /* SYSTEM.INI on disk can already contain the next boot's mouse driver. */
    if (!(static_boot && deferred_boot && winmouse_checked))
#endif
    if (profile_ok() || allow_file) {
        winmouse = mouse_is_winmouse();
        winmouse_present = winmouse;
        winmouse_checked = winmouse >= 0;
    }
    winmouse = winmouse_checked ? winmouse_present : -1;
    if (winmouse >= 0 && (winsys || winusb || winmouse == 1)) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: %s is present, pointer, I2C and SMBus stay off\n",
                winmouse == 1 ? "WINMOUSE.DRV as mouse.drv" :
                winsys ? "WINUSB.SYS" : "WINUSB.386/WINUSB.VXD"));
        cb->opts |= OPT_NOI2C;
        cb->opts2 |= OPT2_NOPS2 | OPT2_NOTP | OPT2_NOSMB;
    } else if (!winsys_checked || winmouse < 0) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: coexistence check incomplete, deferring hardware start\n"));
        return -1;
    }
    return 0;
}

/* the same section 6 check as core_start, for the PS/2 devnode that starts without
   going through core_start */
int vxd_coexist_check(void)
{
    u32 vm = vmm_sys_vm();
    return coexist_check((struct crs *)*(u32 *)(vm + 8), 0);
}
#endif

#ifdef WIN9X
/* initialized data (a zero would land in the BSS, which the loader does not clear) */
#define DYN_NEW  0x4E455731UL
#define DYN_INIT 0x494E4931UL
static u32 dyn_state = DYN_NEW;
#endif

/* Starts the core. Without a DOS driver the control block lives in the VxD and the options
   come from SYSTEM.INI [PLATDRV] Options=; with one, the control block is PLATDRV.SYS's.
   SYSTEM.INI is readable (VMM profile services) only while Windows initializes the
   VxDs: always for the static VxDs of 3.x, for a Plug and Play driver of 95/98/ME only when
   Configuration Manager loads it at the start (VMM_GetSystemInitState before
   SYSSTATE_VXDINITCOMPLETED). Later the services are gone and calling them stops Windows. */
static int profile_ok(void)
{
#ifdef WIN9X
    u32 version = vmm_version();
    /* Windows 98/Me static boot cached its profile before deferring the core. */
    if (static_boot && deferred_boot) return 0;
    /* A dynamic 98/Me restart with IF clear skips the init-state call
       and profile services. Use the cached selection or SYSTEM.INI when
       readable, and defer if the coexistence check still needs data. */
    return version < 0x400 || query_init_state(version) < 0x30000000UL;
#else
    return vmm_version() < 0x400 || vmm_get_system_init_state() < 0x30000000UL;
#endif
}

/* These services are discarded after VxD initialization. Keep only the directory bytes. */
#ifdef WIN9X
static void read_init_dirs(void)
#else
static void cache_init_dirs(void)
#endif
{
    const char *dir;
    u32 len = 0;

#ifndef WIN9X
    if (!profile_ok()) return;
#endif
    if (!config_dir[0]) {
        dir = vmm_config_dir();
        if (dir && strlen(dir) < sizeof(config_dir)) strlcpy(config_dir, dir, sizeof(config_dir));
    }
    if (!exec_dir[0]) {
        dir = vmm_exec_path(&len);
        if (dir && len && len < sizeof(exec_dir)) {
            memcpy(exec_dir, dir, len);
            exec_dir[len] = 0;
        }
    }
}

#ifdef WIN9X
static void cache_init_dirs(void)
{
    if (profile_ok()) read_init_dirs();
}
#endif

static int system_root(char *path, u32 max)
{
    u32 len;
    if (max < 2) return 0;
    if (reg_string("Software\\Microsoft\\Windows\\CurrentVersion", "SystemRoot", path, max))
        return 0;
    len = strlen(path);
    if (path[len - 1] == '\\') return 1;
    if (len + 1 >= max) return 0;
    strlcat(path, "\\", max);
    return 1;
}

#if defined(WIN9X) && (!defined(PKG_HID) || defined(TEST_VXD_ENTRY))
/* The uninstaller imports PLATPS.REG from the Windows SYSTEM directory. */
int vxd_ps2_reg_path(char *path, u32 max)
{
    const char *file = "PLATPS.REG";
    cache_init_dirs();
    if (exec_dir[0]) {
        u32 len = (u32)strlen(exec_dir);
        int separator = exec_dir[len - 1] != '\\';
        if (len + separator + strlen(file) >= max) return 0;
        strlcpy(path, exec_dir, max);
        if (separator) strlcat(path, "\\", max);
    } else {
        if (!system_root(path, max)) return 0;
        file = "SYSTEM\\PLATPS.REG";
    }
    if (strlen(path) + strlen(file) >= max) return 0;
    strlcat(path, file, max);
    return 1;
}
#endif

static void ini_trim_end(char *start, char *end)
{
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
    *end = 0;
}

/* Parse one complete line. The first matching assignment supplies the answer. */
#ifdef PKG_HID
static const char *ini_profile_value(char *line, int *boot, const char *section, const char *key)
#else
static const char *ini_mouse_value(char *line, int *boot)
#endif
{
    char *s;
    while (*line == ' ' || *line == '\t') line++;
    if (*line == '[') {
        s = line + 1;
        while (*s && *s != ']') s++;
        if (*s == ']') {
            ini_trim_end(line + 1, s);
#ifdef PKG_HID
            *boot = name_is(line + 1, section);
#else
            *boot = name_is(line + 1, "boot");
#endif
        }
    } else if (*boot) {
        s = line;
        while (*s && *s != '=') s++;
        if (*s == '=') {
            ini_trim_end(line, s);
            s++;
            while (*s == ' ' || *s == '\t') s++;
            ini_trim_end(s, s + strlen(s));
#ifdef PKG_HID
            if (name_is(line, key)) {
                char *end = s + strlen(s);
                /* Match the profile service and the installer on quoted values. */
                if (end - s >= 2 && (*s == '"' || *s == '\'') && end[-1] == *s) {
                    s++;
                    while (*s == ' ' || *s == '\t') s++;
                    ini_trim_end(s, end - 1);
                }
                return s;
            }
#else
            if (name_is(line, "mouse.drv")) return s;
#endif
        }
    }
    return NULL;
}

/* Use the profile services while they last, then read SYSTEM.INI directly. */
#ifdef PKG_HID
static int system_ini_read(const char *name, char *options, u32 max)
#else
static int mouse_driver_is(const char *name)
#endif
{
    static char line[4096];
    static int read_logged;
    struct ifs_r0_regs regs;
    char path[sizeof(config_dir) + sizeof("SYSTEM.INI")], chunk[512];
    const char *value = NULL;
    u32 read_err, close_err, h = 0, size, n, i, pos = 0, used = 0;
    int boot = 0, answer = -1, eof = 0, space = 0, overflow = 0;

#ifdef PKG_HID
    /* The platform options are independent of our deferred static start. */
    if (vxd_serial_system_exit()) return -1;
    if (options && query_init_state(vmm_version()) < 0x30000000UL) {
        if (vxd_serial_system_exit()) return -1;
        value = vmm_profile_string("PLATDRV", "Options", "");
        if (vxd_serial_system_exit()) return -1;
        if (strlen(value) >= max) return -1;
        strlcpy(options, value, max);
        return 1;
    }
    if (!options && profile_ok()) {
#else
    if (profile_ok()) {
#endif
        cache_init_dirs();
#ifdef PKG_HID
        if (vxd_serial_system_exit()) return -1;
        value = vmm_profile_string("boot", "mouse.drv", "");
        if (vxd_serial_system_exit()) return -1;
        return *value ? mouse_name_is(value, name) : -1;
#else
        return mouse_name_is(vmm_profile_string("boot", "mouse.drv", ""), name);
#endif
    }
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    /* Open read-only and shared. The cached directory can come from WINDIR. */
    read_err = 1;
    if (config_dir[0]) {
        strlcpy(path, config_dir, sizeof(path));
        strlcat(path, "SYSTEM.INI", sizeof(path));
        h = ifs_r0io(0xD500, 0x0140, 0, 0x01, path, NULL, &read_err, NULL);
    }
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    if (read_err) {
        if (!system_root(path, sizeof(path) - sizeof("SYSTEM.INI"))) return -1;
#ifdef PKG_HID
        if (vxd_serial_system_exit()) return -1;
#endif
        strlcat(path, "SYSTEM.INI", sizeof(path));
        h = ifs_r0io(0xD500, 0x0140, 0, 0x01, path, NULL, &read_err, NULL);
    }
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    if (read_err) return -1;
    /* Win98 SE can report the requested count when a read starts at EOF. */
    size = ifs_r0io(0xD800, h, 0, 0, NULL, NULL, &read_err, NULL);
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    while (!read_err && !eof) {
        if (pos < size) {
            u32 want = MIN(sizeof(chunk), size - pos);
            n = ifs_r0io(0xD600, h, want, pos, chunk, NULL, &read_err, &regs);
#ifdef PKG_HID
            if (vxd_serial_system_exit()) return -1;
            if (!options && !read_logged) {
#else
            if (!read_logged) {
#endif
                read_logged = 1;
                HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: SYSTEM.INI D600 cf=%lu eax=%lx ecx=%lx\n", read_err, regs.eax, regs.ecx));
            }
            if (read_err || !n || n > want) goto close;
            pos += n;
        } else {
            eof = 1;
            chunk[0] = '\n';      /* finish a final line without a newline */
            n = 1;
        }
        for (i = 0; i < n; i++) {
            char ch = chunk[i];
            if (ch == '\r' || ch == '\n') {
                line[used] = 0;
#ifdef PKG_HID
                value = ini_profile_value(line, &boot, options ? "platdrv" : "boot",
                                          options ? "options" : "mouse.drv");
#else
                value = ini_mouse_value(line, &boot);
#endif
                if (value) {
                    /* A truncated assignment still takes precedence. */
#ifdef PKG_HID
                    if (!overflow && options && strlen(value) < max) {
                        strlcpy(options, value, max);
                        answer = 1;
                    } else if (!overflow && !options && *value) answer = mouse_name_is(value, name);
#else
                    if (!overflow) answer = mouse_name_is(value, name);
#endif
                    goto close;
                }
                used = space = overflow = 0;
            } else if (ch == ' ' || ch == '\t') {
                /* Trim outer whitespace and keep one space between tokens. */
                space = used != 0;
            } else if (used + space + 1 < sizeof(line)) {
                if (space) line[used++] = ' ';
                line[used++] = ch;
                space = 0;
            } else {
                overflow = 1;
            }
        }
    }
#ifdef PKG_HID
    if (!read_err && options) answer = 0;
#else
    if (!read_err) answer = 0;
#endif
close:
    ifs_r0io(0xD700, h, 0, 0, NULL, NULL, &close_err, NULL);
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    return value || !close_err ? answer : -1;
}

#ifdef PKG_HID
static int mouse_driver_is(const char *name)
{
    return system_ini_read(name, NULL, 0);
}
#else
static int mouse_is_winmouse(void)
{
    return mouse_driver_is("winmouse.drv");
}
#endif

#ifdef WIN9X
int vxd_platmou_selected(void)
{
    return mouse_driver_is(HOST_MOUSE_DRIVER);
}

int vxd_platmou_running(void)
{
    if (pm_mouse_bios_only) return 0;
    if (mcb_sel) return 1;
    /* After init, SYSTEM.INI may describe the next boot (for example after
       Device Manager installs PLATMOU.DRV). Wait for the live registration. */
    return profile_ok() ? vxd_platmou_selected() : -1;
}
#endif

/* PLAT reads boot options. RDCHID uses its own devnode options. */
#ifndef PKG_HID
static int ini_read;            /* SYSTEM.INI options read (static load at the start) */
#ifdef WIN9X
static char boot_options[1024];     /* setupini.h VMAX, including the terminator */
static int boot_options_pending;
#endif
#endif
static int standalone;          /* no DOS driver: the control block lives in the VxD */

int vxd_standalone_cb(const char *o)
{
    if (!cb) {
        cb = vmm_heap_alloc(WIN_DOSOFF + sizeof(struct windos));
        if (!cb) return -1;
        owned_cb = cb;
        standalone = 1;
        memset(cb, 0, WIN_DOSOFF + sizeof(struct windos));
        cb->magic = WIN_MAGIC;
        cb->version = WIN_VERSION;
#ifndef PKG_HID
        cb->caps = WINHID_MOVE_CAPS;
#endif
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: marker version %04x caps %08lx\n", WIN_VERSION, cb->caps));
        cb->size = sizeof(struct wincb);
#ifdef PKG_HID
        cb->opts = hid_own_opts;
        cb->opts2 = hid_own_opts2;
#endif
    }
#ifndef PKG_HID
#ifdef WIN9X
    if (boot_options_pending) {
        boot_options_pending = 0;
        ini_read = 1;
        if (boot_options[0]) hostopt_parse(boot_options);
        if (!o) o = "";
    }
#endif
    if (!o && ini_read) return 0;
    if (!o && !profile_ok()) {
        /* loaded after the start of Windows (new hardware, driver update): SYSTEM.INI is
           read at the next start */
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: loaded after the start of Windows, SYSTEM.INI options not read\n"));
        o = "";
    }
    if (!o) {
        o = vmm_profile_string("PLATDRV", "Options", "");
        ini_read = 1;
    }
    if (o && *o) hostopt_parse(o);
#else
    (void)o;
#endif
    if (cb->opts & OPT_COM1) com_port = 0x3F8;
    return 0;
}

/* ---- Windows 95/98/ME registry (VMM): the driver installed for a PCI function ---- */
extern u32 __cdecl vmm_reg_open(u32 key, const char *sub, u32 *out);
extern u32 __cdecl vmm_reg_close(u32 key);
extern u32 __cdecl vmm_reg_enum(u32 key, u32 i, char *name, u32 len);
extern u32 __cdecl vmm_reg_query(u32 key, const char *name, u32 *rsv, u32 *type, void *data, u32 *len);
#define HKLM 0x80000002UL
#define WINHID_REG_BINARY 3
#define WINHID_REG_DWORD 4
/* neither ERROR_FILE_NOT_FOUND nor ERROR_MORE_DATA, a longer value */
#define HID_REG_FAILED(error) ((error) && (error) != 2 && (error) != 234)

#ifdef PKG_HID
static u8 hid_reg_broken;           /* a value could not be read; a Reload clears and checks it */

/* A settings value: REG_DWORD or four bytes of REG_BINARY within min..max.
   Anything else is as if it were not there. */
#if defined(WIN9X) && defined(HID_LIVE)
static int hid_given_read(const char *name, u32 *value, int *found);
#endif

static int hid_reg_value(u32 key, const char *name, u32 min, u32 max, u32 *out)
{
    u32 type, value, length = sizeof(value), error;
#if defined(WIN9X) && defined(HID_LIVE)
    int found;

    if (hid_given_read(name, &value, &found)) {
        if (!found || value < min || value > max) return 0;
        *out = value;
        return 1;
    }
#endif

    error = vmm_reg_query(key, name, NULL, &type, &value, &length);
    if (HID_REG_FAILED(error)) hid_reg_broken = 1;
    if (error ||
        (type != WINHID_REG_DWORD && type != WINHID_REG_BINARY) || length != sizeof(value) ||
        value < min || value > max) return 0;
    *out = value;
    return 1;
}

/* The built-in touch pad's and stick's settings (src/include/rdchset.h). */
static void hid_read_pad_settings(u32 key, struct ptp_cfg *cfg)
{
    static const struct ptp_cfg defaults = PTP_CFG_DEFAULTS;
    u32 v;

    if (hid_reg_value(key, RDC_SET_TouchpadTap, RDC_SET_TouchpadTap_MIN, RDC_SET_TouchpadTap_MAX, &v))
        cfg->tap = (u8)v;
    else cfg->tap = defaults.tap;
    if (hid_reg_value(key, RDC_SET_TouchpadTapDrag, RDC_SET_TouchpadTapDrag_MIN, RDC_SET_TouchpadTapDrag_MAX, &v))
        cfg->tapdrag = (u8)v;
    else cfg->tapdrag = defaults.tapdrag;
    if (hid_reg_value(key, RDC_SET_TouchpadSwipe, RDC_SET_TouchpadSwipe_MIN, RDC_SET_TouchpadSwipe_MAX, &v))
        cfg->swipe = (u8)v;
    else cfg->swipe = defaults.swipe;
    if (hid_reg_value(key, RDC_SET_TouchpadTwoFingerRight, RDC_SET_TouchpadTwoFingerRight_MIN,
                      RDC_SET_TouchpadTwoFingerRight_MAX, &v))
        cfg->two_right = (u8)v;
    else cfg->two_right = defaults.two_right;
    if (hid_reg_value(key, RDC_SET_TouchpadCornerRight, RDC_SET_TouchpadCornerRight_MIN,
                      RDC_SET_TouchpadCornerRight_MAX, &v))
        cfg->corner_right = (u8)v;
    else cfg->corner_right = defaults.corner_right;
    if (hid_reg_value(key, RDC_SET_TouchpadScroll, RDC_SET_TouchpadScroll_MIN, RDC_SET_TouchpadScroll_MAX, &v))
        cfg->scroll = (u8)v;
    else cfg->scroll = defaults.scroll;
    /* 1, edge scrolling on every pad, is not there on 95 to Me */
    cfg->edge = hid_reg_value(key, RDC_SET_TouchpadEdgeScroll, 0, 0, &v) ? 0 : defaults.edge;
    if (hid_reg_value(key, RDC_SET_TouchpadTapTime, RDC_SET_TouchpadTapTime_MIN, RDC_SET_TouchpadTapTime_MAX, &v))
        cfg->tap_ms = cfg->drag_ms = (u16)v;
    else {
        cfg->tap_ms = defaults.tap_ms;
        cfg->drag_ms = defaults.drag_ms;
    }
    if (hid_reg_value(key, RDC_SET_TouchpadSpeed, RDC_SET_TouchpadSpeed_MIN, RDC_SET_TouchpadSpeed_MAX, &v))
        cfg->speed = (u16)v;
    else cfg->speed = defaults.speed;
    if (hid_reg_value(key, RDC_SET_TouchpadScrollSpeed, RDC_SET_TouchpadScrollSpeed_MIN,
                      RDC_SET_TouchpadScrollSpeed_MAX, &v))
        cfg->scroll_speed = (u16)v;
    else cfg->scroll_speed = defaults.scroll_speed;
    cfg->draglock = (u8)(hid_reg_value(key, RDC_SET_TouchpadDragLock, RDC_SET_TouchpadDragLock_MIN,
                                       RDC_SET_TouchpadDragLock_MAX, &v) ? v : RDC_SET_TouchpadDragLock_DEFAULT);
    cfg->pinch = (u8)(hid_reg_value(key, RDC_SET_TouchpadPinch, RDC_SET_TouchpadPinch_MIN,
                                    RDC_SET_TouchpadPinch_MAX, &v) ? v : RDC_SET_TouchpadPinch_DEFAULT);
    cfg->accel = (u8)(hid_reg_value(key, RDC_SET_TouchpadAccel, RDC_SET_TouchpadAccel_MIN,
                                    RDC_SET_TouchpadAccel_MAX, &v) ? v : RDC_SET_TouchpadAccel_DEFAULT);
}

#ifdef WIN9X
/* The left Ctrl key of a pinch, by the way the keys of an I2C keyboard take. */
static int hid_pinch_key(int what)
{
    static const u8 make = 0x1D, up = 0x9D;

    if (what == PTP_CTRL_WAITS) return keyq_tail != keyq_head;
    return plat_key_admit(what == PTP_CTRL_DOWN ? &make : &up, 1);
}
#endif

/* The built-in stick's, read when the driver starts. */
static void hid_read_stick_settings(u32 key)
{
    u32 v;

    /* /NOSTICKSCROLL in Options turns it off too */
    if (hid_reg_value(key, RDC_SET_StickMiddleScroll, 0, 0, &v)) ps2tp_noscroll = 1;
    if (hid_reg_value(key, RDC_SET_StickResetCheck, 0, 0, &v)) ps2tp_noask = 1;
    if (hid_reg_value(key, RDC_SET_StickSensitivity, RDC_SET_StickSensitivity_MIN, RDC_SET_StickSensitivity_MAX, &v))
        TpSetting(&ps2tp_stick_cfg, TP_SET_SENSITIVITY, v, 0);
    if (hid_reg_value(key, RDC_SET_StickSpeed, RDC_SET_StickSpeed_MIN, RDC_SET_StickSpeed_MAX, &v))
        TpSetting(&ps2tp_stick_cfg, TP_SET_SPEED, v, 0);
}

#if defined(WIN9X) && defined(HID_LIVE)
/* The caller holds the pointer lock, as the event that serves the screen does. 0: no serial
   screen is served, -1: its settings could not be read, -2: a suspension came first. */
static int hid_serial_reload(void)
{
    u32 f = irq_save();
    int result, ready = serial_ready && serial_exit == SERIAL_RUNNING, asleep = poll_suspended != 0;

    if (ready && !asleep) sertouch_sample_work();
    irq_restore(f);
    if (!ready) return 0;
    if (asleep) return -2;
    result = sertouch_reload();
    return result ? result : -2;
}

#include "vxdreload.inc"
#endif

static u32 hid_read_own_options(void)
{
    char options[1024] = {0};
    u32 key, type, length = sizeof(options) - 1;
    u32 level, poll, level_read = RDCH_LEVEL_NORMAL;

    hid_own_opts = hid_own_opts2 = 0;
    ps2tp_noscroll = ps2tp_noask = 0;
    ps2tp_stick_cfg.Present = 0;
    ps2_set_poll(0);
    ptp_cfg.accel = RDC_SET_TouchpadAccel_DEFAULT;
#ifdef WIN9X
    ptp_ctrl = hid_pinch_key;
#endif
    if (!vmm_reg_open(HKLM, "Software\\RDC\\WinHid", &key)) {
        if (!vmm_reg_query(key, "Options", NULL, &type, options, &length) &&
            type == REG_SZ && length < sizeof(options)) {
            hostopt_parse_words(options, &hid_own_opts, &hid_own_opts2);
            ps2tp_noscroll = (u8)hostopt_has(options, "NOSTICKSCROLL");
        }
        length = sizeof(level);
        if (!vmm_reg_query(key, "DebugLevel", NULL, &type, &level, &length) &&
            (type == WINHID_REG_DWORD || type == WINHID_REG_BINARY) && length == sizeof(level))
            level_read = level;
        length = sizeof(poll);
        if (!vmm_reg_query(key, "Ps2Poll", NULL, &type, &poll, &length) &&
            (type == WINHID_REG_DWORD || type == WINHID_REG_BINARY) && length == sizeof(poll))
            ps2_set_poll(poll == 1);
        hid_read_pad_settings(key, &ptp_cfg);
        hid_read_stick_settings(key);
#if defined(WIN9X) && defined(HID_LIVE)
        hid_sets_start(key, options);
#endif
        vmm_reg_close(key);
    }
#ifdef RDCH_I2C_TRACE_DIAG
    /* The rig's trace image logs at the diagnostic level with the debug
       copy, whatever the registry holds. The host suite builds without it. */
    level_read = RDCH_LEVEL_DIAG;
    hid_own_opts |= OPT_DEBUG;
#endif
    hid_settings_off = 0;
    if (hid_own_opts2 & OPT2_NOPS2) hid_settings_off |= 1U << HID_PS2;
    if (hid_own_opts2 & OPT2_NOSMB) hid_settings_off |= 1U << HID_SMBUS;
    if (hid_own_opts2 & OPT2_NOTP) hid_settings_off |= 1U << HID_TOUCHPAD;
    if (hid_own_opts & OPT_NOI2C) hid_settings_off |= 1U << HID_I2C;
    if (owned_cb) {
        owned_cb->opts = hid_own_opts;
        owned_cb->opts2 = hid_own_opts2;
    }
    com_port = (hid_own_opts & OPT_COM1) ? 0x3F8 : 0;
    return level_read;
}
#endif

#ifdef WIN9X

#ifdef PKG_HID
long vxd_touch_config_key(u32 key, const char *name, long dflt, int *found)
{
    u32 type, value, len = sizeof(value);
#ifdef HID_LIVE
    if (hid_given_read(name, &value, found)) return *found ? (long)value : dflt;
#endif
    *found = key && !vmm_reg_query(key, name, NULL, &type, &value, &len) &&
             (type == WINHID_REG_DWORD || type == WINHID_REG_BINARY) && len == sizeof(value);
    return *found ? (long)value : dflt;
}
#endif

long vxd_touch_config(const char *name, long dflt, int *found)
{
#ifdef PKG_HID
    u32 key;
    long value;
#else
    u32 key, type, value, len = sizeof(value);
#endif
    *found = 0;
#if defined(PKG_HID) && defined(HID_LIVE)
    if (hid_given_read(name, &key, found)) return *found ? (long)key : dflt;
#endif
    if (vmm_reg_open(HKLM, "Software\\RDC\\WinHid", &key)) return dflt;
#ifdef PKG_HID
    value = vxd_touch_config_key(key, name, dflt, found);
#else
    if (!vmm_reg_query(key, name, NULL, &type, &value, &len) &&
        (type == WINHID_REG_DWORD || type == WINHID_REG_BINARY) && len == sizeof(value))
        *found = 1;
#endif
    vmm_reg_close(key);
#ifdef PKG_HID
    return value;
#else
    return *found ? (long)value : dflt;
#endif
}
#endif

#ifdef PKG_HID
/* Windows 98 DDK VMMREG.H and the _RegOpenKey and _RegQueryValueEx topics. */
#define REG_ERROR_FILE_NOT_FOUND 2U
#define REG_ERROR_MORE_DATA 234U

int vxd_serial_setting(char *out, u32 size, u32 *opened)
{
    u32 key, type, len = size - 1;
    u32 error = vmm_reg_open(HKLM, "Software\\RDC\\WinHid", &key);

    *opened = 0;
    if (vxd_serial_system_exit()) return -1;
    if (error) return error == REG_ERROR_FILE_NOT_FOUND ? 0 : -1;
    memset(out, 0, size);
    error = vmm_reg_query(key, "SerialTouch", NULL, &type, out, &len);
    if (vxd_serial_system_exit()) return -1;
    if (error && error != REG_ERROR_FILE_NOT_FOUND && error != REG_ERROR_MORE_DATA) {
        vmm_reg_close(key);
        return -1;
    }
    *opened = key;
    if (error || type != REG_SZ || len >= size) return 0;
    out[len] = 0;
    return out[0] != 0;
}
#endif

static int reg_string(const char *path, const char *name, char *out, u32 max)
{
    u32 k, len = max - 1;
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    if (vmm_reg_open(HKLM, path, &k)) return -1;
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    memset(out, 0, max);
    if (vmm_reg_query(k, name, NULL, NULL, out, &len)) out[0] = 0;
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    vmm_reg_close(k);
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    return out[0] ? 0 : -1;
}

/* 1 when the PCI function's devnode has this VxD as its device loader, or when that cannot
   be told (no registry yet, no devnode yet: Windows installs the driver later) */
int plat_pnp_ours(u32 bdf)
{
    static char path[160], name[96], drv[64], loader[32];
    u32 k, i;
    u16 ven = (u16)pci_rd32((int)(bdf >> 8), (int)((bdf >> 3) & 0x1F), (int)(bdf & 7), 0),
        dev = (u16)(pci_rd32((int)(bdf >> 8), (int)((bdf >> 3) & 0x1F), (int)(bdf & 7), 0) >> 16);
    char pre[24], inst[32];
    int found = 0;
    if (vmm_version() < 0x400) return 1;
    ksnprintf(pre, sizeof(pre), "VEN_%04X&DEV_%04X", ven, dev);
    ksnprintf(inst, sizeof(inst), "BUS_%02lX&DEV_%02lX&FUNC_%02lX", bdf >> 8, (bdf >> 3) & 0x1F, bdf & 7);
    if (vmm_reg_open(HKLM, "Enum\\PCI", &k)) return 1;
    for (i = 0; i < 256 && !found; i++) {
        memset(name, 0, sizeof(name));
        if (vmm_reg_enum(k, i, name, sizeof(name) - 1)) break;
        if (strncmp(name, pre, 17)) continue;
        ksnprintf(path, sizeof(path), "Enum\\PCI\\%s\\%s", name, inst);
        if (reg_string(path, "Driver", drv, sizeof(drv)) == 0) found = 1;
    }
    vmm_reg_close(k);
    if (!found) return 1;
    ksnprintf(path, sizeof(path), "System\\CurrentControlSet\\Services\\Class\\%s", drv);
    if (reg_string(path, "DevLoader", loader, sizeof(loader))) return 1;
    for (i = 0; loader[i]; i++)
        if (loader[i] >= 'a' && loader[i] <= 'z') loader[i] = (char)(loader[i] - 32);
    return !strncmp(loader, "PLAT.VXD", 9);
}

static int standalone_cb(void)
{
    return vxd_standalone_cb(NULL);
}

#ifdef PKG_HID
static int hid_refresh_coexistence(int mouse_recheck, int i2c_only);
#endif

static void core_start(u32 vm, struct crs *c, int pnp, int allow_file)
{
    struct core_params p;
    u32 phys = 0, lin = 0, h, pages;
    sysvm = vm;
    cur_high = *(u32 *)(vm + 4);
#ifdef PKG_HID
    (void)c;
    (void)allow_file;
    if (!cb && standalone_cb()) return;
#else
    if (pnp) {
        /* Windows 95/98/ME Plug and Play: our own control block, options from the registry */
#ifdef WIN9X
        if ((!cb || boot_options_pending) && standalone_cb()) return;
#else
        if (!cb && standalone_cb()) return;
#endif
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: Plug and Play start (options %08lx/%04x)\n", cb->opts, cb->opts2));
    } else if (find_cb(c)) {
        /* no PLATDRV.SYS loaded (Windows ME has no CONFIG.SYS): run on our own */
        if (standalone_cb()) return;
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: no DOS driver, standalone start (SYSTEM.INI options %08lx/%04x)\n", cb->opts, cb->opts2));
    } else {
        cb = (struct wincb *)(cur_high + ((cb_far >> 16) << 4) + (cb_far & 0xFFFF));
    }
    if (cb->magic != WIN_MAGIC) return;
    if (cb->opts & OPT_COM1) com_port = 0x3F8;
    if (coexist_check(c, allow_file)) return;
#endif
    have_tsc = cpu_has_tsc();
    if (have_tsc && cb->tsc_khz) {
#ifdef PKG_HID
        tsc_per_us = cb->tsc_khz / 1000;
        if (!tsc_per_us) tsc_per_us = 1;
        read_clock(cb->tsc_khz);
#else
        tsc_per_ms = cb->tsc_khz;
        tsc_per_us = tsc_per_ms / 1000;
        if (!tsc_per_us) tsc_per_us = 1;
        ms_base = vmm_system_time();
        tsc_base = cpu_rdtsc64();
#endif
    } else {
        calibrate_tsc();
    }
    /* 2 MB physically contiguous, fixed, below 4 GB, 64K aligned */
    for (pages = 512; pages >= 128; pages /= 2) {
        /* PageUseAlign | PageContig | PageFixed */
        lin = 0;
        h = vmm_page_alloc(pages, 0x0F, 0xFFFFF, 0x02 | 0x04 | 0x08, &phys, &lin);
        if (h && lin) {
            dma_pool = h;
            break;
        }
        if (h) vmm_page_free(h);
    }
    if (pages < 128) {
#ifdef PKG_HID
        struct rdch_refusal record = {0};
        record.id.pci_loc = record.id.bus_addr = record.irq_line = record.acpi_sta = RDCH_UNKNOWN;
        record.step = RDCH_STEP_SYSTEM;
        record.reason = RDCH_REASON_NO_MEMORY;
        strlcpy(record.text, "no memory", sizeof(record.text));
        record.id.function = RDCH_FN_PS2;
        hid_diag_record(&record);
        record.id.function = RDCH_FN_SMBUS;
        hid_diag_record(&record);
#endif
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: cannot allocate DMA pool\n"));
        return;
    }
    memset(&p, 0, sizeof(p));
    p.pool_lin = lin;
    p.pool_phys = phys;
    p.pool_size = pages * 4096UL;
    p.cb_lin = (u32)cb;
    p.mode = PM_VXD;
    if (pnp) p.flags = CPF_PNP;
    core_init(&p);
    core_up = 1;
#ifdef PKG_HID
    hid_refresh_coexistence(0, 1);
#endif
}

int vxd_core_up(void)
{
    return core_up && started && poll_timer;
}

/* Reserve the transition across initialization or shutdown without holding
   the VMM critical section across hardware or Configuration Manager calls. */
static int start_polling(u32 vm, struct crs *c, int pnp, int allow_file)
{
    u32 f = irq_save();
#ifdef PKG_HID
    if (hid_exit_closed) {
        irq_restore(f);
        return -1;
    }
#endif
    if (poll_transition) {
        irq_restore(f);
        return -1;
    }
    poll_transition = 1;
    if (!poll_timer) arm_poll_timer();
    if (!poll_timer) {
        poll_transition = 0;
#ifdef PKG_HID
        cancel_poll_timer();
#endif
        irq_restore(f);
        return -1;
    }
    irq_restore(f);
#ifdef PKG_HID
    hid_start_refused = 0;
    /* APM suspend can reset the TSC while the core is still allocated. */
    if (core_up) calibrate_tsc();
    else core_start(vm, c, pnp, allow_file);
#else
    if (!core_up) core_start(vm, c, pnp, allow_file);
#endif
    if (!core_up) {
        cancel_poll_timer();
        poll_transition = 0;
        return -1;
    }
#ifndef PKG_HID
    if (!tsc_per_us || !cb->tsc_khz) calibrate_tsc();
#endif
    if (poll_suspended) {
        core_resume();
#ifdef WIN9X
        ps2_resume_pending = mcb_sel != 0;
#endif
    }

    /* A timeout can run during initialization. Publish the active state
       only once the timer has been checked with interrupts disabled. */
    f = irq_save();
#ifdef PKG_HID
    if (hid_exit_closed) {
        poll_transition = 0;
        irq_restore(f);
        return -1;
    }
#endif
    if (!poll_timer) arm_poll_timer();
    if (!poll_timer) {
#ifdef PKG_HID
        mark_poll_suspended();
#else
        started = 0;
        poll_suspended = 1;
#endif
        irq_restore(f);
        suspend_polling();
        return -1;
    }
#ifdef PKG_HID
    sertouch_resume_options_wait();
    if (poll_suspended) vxd_queue_serial();
#endif
    poll_suspended = 0;
#ifdef WIN9X
    poll_deferred = 0;
#endif
    started = 1;
    poll_transition = 0;
#ifdef PKG_HID
    hid_queue_arrival(0);
    hid_arm_retry();
#endif
    irq_restore(f);
    return 0;
}

static int start_pnp_polling(int allow_file)
{
    u32 vm = vmm_sys_vm();
#ifdef WIN9X
    if (vxd_deferred_boot() && pnp_shutting_down()) return -1;
#endif
    return start_polling(vm, (struct crs *)*(u32 *)(vm + 8), 1, allow_file);
}

#ifdef WIN9X
int vxd_deferred_boot(void)
{
    return static_boot && deferred_boot;
}

int vxd_static_start_pending(void)
{
    return vxd_deferred_boot() && !vxd_core_up();
}

#define BOOT_WAIT_TRIES 120
/* Called only by the Appy batch after its one-second wakeup. */
int vxd_pnp_start_gate(int *tries)
{
    static int state_logged;
    u32 state;
    if (!vxd_static_start_pending()) return 0;
    state = vmm_get_system_init_state();
    if (state != SYSSTATE_IF_CLEAR) {
        if (state >= SYSSTATE_KERNEL32TERMINATED) return -1;
        if (!state_logged) {
            state_logged = 1;
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: first Appy init state %08lx\n", state));
        }
        if (state >= SYSSTATE_KERNEL32INITED) return 0;
    }
    if (*tries < BOOT_WAIT_TRIES) {
        if (++*tries < BOOT_WAIT_TRIES) return 1;
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: state %lx after %d tries, starting\n", state, *tries));
    }
    return 0;
}
#endif

int vxd_core_start_pnp(void)
{
#ifdef WIN9X
    if (vxd_deferred_boot() && pnp_shutting_down()) return -1;
    if (vxd_static_start_pending()) return PNP_START_RETRY;
#endif
    if (vxd_core_up()) return 0;
    return start_pnp_polling(0);
}

int vxd_core_start_pnp_appy(void)
{
    int resuming = poll_suspended;
#ifdef WIN9X
    if (vxd_deferred_boot() && pnp_shutting_down()) return -1;
    resuming |= ps2_resume_pending;
#endif
    if (vxd_core_up()) return 0;
    if (start_pnp_polling(1)) return -1;
#ifdef WIN9X
    ps2_resume_pending = 0;
    if (resuming && mcb_sel && !pm_mouse_pending) register_ps2();
#else
    (void)resuming;
#endif
    return 0;
}

static int device_init(u32 vm, struct crs *c)
{
    int resuming = poll_suspended;
    if (vxd_core_up()) return 0;
#ifdef WIN9X
    if (start_polling(vm, c, vmm_version() >= 0x400, 0)) return 1;
#else
    if (start_polling(vm, c, 0, 0)) return 1;
#endif
    if (resuming && mcb_sel && vmm_version() < 0x400) register_ps2();
    if (!standalone && !cb->vxd_entry) {
        cb->vxd_entry = vmm_alloc_v86_cb((void *)thk_v86api, 0);
        if (cb->vxd_entry) cb->flags |= CBF_VXD;
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: V86 entry %08lx\n", cb->vxd_entry));
    }
    return 0;
}

extern char bss_begin[], bss_end[];
extern u32 WINCORE_DDB[];
#pragma aux WINCORE_DDB "*"

/* a self-chosen, unregistered device id (inc/platid.h): another VxD could have taken it.
   The DDK documents that a VxD whose device id is already there refuses to load; Get_DDB
   says whether that is so (Windows 3.x has no Get_DDB). */
static int duplicate_id(void)
{
    u32 ddb;
    if (vmm_version() < 0x400) return 0;
    ddb = vmm_get_ddb(HOST_VXD_ID);
    if (ddb && ddb != (u32)WINCORE_DDB) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: device id %04x is taken by %08lx, not loaded\n", HOST_VXD_ID, ddb));
        return 1;
    }
    return 0;
}

/* Nonzero initializer keeps this guard outside the BSS. */
static int bss_pending = 1;

#ifdef PKG_HID
extern void __cdecl hid_get_plat_version(u32 entry, u32 *version, u32 *caps);
extern const struct i2c_bus_if * __cdecl hid_get_plat_bus(u32 entry);
extern void __cdecl thk_hid_arrival(void);
extern void __cdecl thk_hid_arrival_appy(u32 ref);
extern void __cdecl thk_hid_retry(void);
extern int hid_i2c_hold_bus(const struct i2c_bus_if *bus, u32 version, int *replace);
extern int hid_i2c_teardown_busy(void);
static u32 hid_retry_timer;
static int hid_cm_plat_ps2, hid_cm_foreign_ps2, hid_cm_plat_smbus;
static int hid_cm_ps2_read, hid_cm_ps2_known;
/* One window covers both event allocation and DDB publication. */
#define HID_RETRY_MS 50
#define HID_ARRIVAL_LOOKUPS 40
static int hid_arrival_wait, hid_arrival_rounds, hid_retry_queued;
/* A synchronous refresh can consume a PLAT notification before startup dispatches. */
static int hid_dynamic_start, hid_dynamic_core;
static u32 hid_dos_cb;
/* PLAT can defer registration while it finishes dispatching bus work.
   Registration completion or client teardown ends this wait. */
static int hid_i2c_retry_pending, hid_i2c_closing;
static int hid_dos_checked;
static int hid_foreign_mouse_logged;

static void hid_read_mouse_selection(void)
{
    int selected = mouse_driver_is("rdcmou.drv");

    if (selected >= 0)
        hid_mouse_selection = selected ? HID_MOUSE_RDC : HID_MOUSE_FOREIGN;
}
static volatile unsigned hid_refused;
static struct hid_refusal hid_last_refusal[HID_FUNCTIONS];
static void hid_init_log(void)
{
    hid_i2c_closing = hid_dynamic_core = hid_start_refused = 0;
    dbg_level = 0;
    hid_log_init(hid_read_own_options());
    hid_log_set_serial((hid_own_opts & OPT_DEBUG) != 0);
    hid_diag_init(hid_own_opts2);
    hid_snapshot_options(hid_own_opts);
    sertouch_init();
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: RDCHID %d.%d, log level %d\n",
            HID_VERSION >> 8, HID_VERSION & 0xff, (int)hid_log_head()->level));
}

static void hid_read_ddb(struct hid_ddb *out, u32 address)
{
    const u8 *ddb = (const u8 *)address;
    if (!ddb) return;
    out->name = (const char *)(ddb + HID_DDB_NAME_OFFSET);
    out->service_count = *(const u32 *)(ddb + HID_DDB_COUNT_OFFSET);
    out->services = *(const rdch_u32 *const *)(ddb + HID_DDB_SERVICES_OFFSET);
}

static int hid_read_plat_options(struct hid_coexist_facts *facts, int serial_configured,
                                 int serial_check, u32 *platform_opts)
{
    u32 vm = vmm_sys_vm();
    struct crs *client = (struct crs *)*(u32 *)(vm + 8);
    static char options[1024];
    u16 opts2 = 0;
    int read, have_dos = 0, dos_known = 1, registry_known;
    u32 ini_opts = 0;

    if (client && vm == vmm_cur_vm()) {
        hid_dos_cb = find_plat_dos_cb(client);
        hid_dos_checked = 1;
    }
    if (hid_dos_cb) {
        u32 offset = ((hid_dos_cb >> 16) << 4) + (hid_dos_cb & 0xffff);
        if (offset <= 0x100000UL - sizeof(struct wincb)) {
            const struct wincb *plat_cb = (const struct wincb *)(*(u32 *)(vm + 4) + offset);
            if (plat_cb->magic == WIN_MAGIC && plat_cb->size >= sizeof(*plat_cb)) {
                *platform_opts = facts->opts = plat_cb->opts;
                facts->opts2 = plat_cb->opts2;
                have_dos = 1;
            }
        }
        dos_known = have_dos;
        if (!serial_configured || (have_dos && !serial_check)) return have_dos;
    } else if (!hid_dos_checked && !serial_configured) {
        return 0;
    }

    if (vxd_serial_system_exit()) return 0;
    read = system_ini_read(NULL, options, sizeof(options));
    if (vxd_serial_system_exit()) return 0;
    if (read == 1) {
        hostopt_parse_words(options, &ini_opts, &opts2);
        /* Keep the devnode decision for an unusable DOS block. */
        if (!hid_dos_cb) {
            facts->opts = ini_opts;
            facts->opts2 = opts2;
            *platform_opts = ini_opts;
        }
    }
    if (!serial_check) return read >= 0;
    registry_known = pnp_plat_debug_options(ini_opts, platform_opts);
    return read >= 0 && dos_known && registry_known;
}

static void hid_record_coexist_refusal(enum hid_function function,
                                     const struct hid_refusal *refusal,
                                     const struct hid_coexist_facts *facts)
{
    static const unsigned functions[HID_FUNCTIONS] = {
        RDCH_FN_PS2, RDCH_FN_SMBUS, RDCH_FN_TOUCHPAD, RDCH_FN_I2CHID
    };
    struct rdch_refusal record;
    struct hid_refusal *last = &hid_last_refusal[function];
    enum hid_i2c_hold previous_hold = last->hold;

    if (!refusal->reason && function != HID_I2C) hid_diag_setting_enabled(functions[function]);
    if (refusal->reason == last->reason && refusal->detail == last->detail &&
        refusal->detail2 == last->detail2 && refusal->line == last->line &&
        refusal->hold == last->hold) return;
    *last = *refusal;
    if (!refusal->reason) return;

    memset(&record, 0, sizeof(record));
    record.id.function = functions[function];
    record.id.pci_loc = record.id.bus_addr = RDCH_UNKNOWN;
    record.irq_line = record.acpi_sta = RDCH_UNKNOWN;
    if (function == HID_I2C) record.hid_ids = record.hid_version = RDCH_UNKNOWN;
    record.step = refusal->reason >= RDCH_REASON_PLATFORM_ABSENT ?
                  RDCH_STEP_PLATFORM : RDCH_STEP_COEXISTENCE;
    record.reason = refusal->reason;
    if (refusal->reason == RDCH_REASON_NO_RESOURCES) record.step = RDCH_STEP_SYSTEM;
    if (refusal->reason == RDCH_REASON_SETTING) {
        record.step = RDCH_STEP_SETTING;
        record.values[0].code = refusal->detail;
        record.values[0].value = refusal->detail2;
        record.value_count = 1;
        strlcpy(record.text, HID_SETTING_TEXT, sizeof(record.text));
    }
    record.detail = refusal->detail;
    record.detail2 = refusal->detail2;
    if (!facts->plat_present && refusal->reason == RDCH_REASON_PLATFORM_ABSENT)
        record.flags = RDCH_RF_F_PLATFORM_ABSENT;
    if (facts->plat_valid) {
        record.values[record.value_count].code = RDCH_VALUE_PLATFORM_VERSION;
        record.values[record.value_count++].value = facts->version;
        if (hid_plat_caps_valid(facts)) {
            record.values[record.value_count].code = RDCH_VALUE_PLATFORM_CAPS;
            record.values[record.value_count++].value = facts->caps;
        }
    }
    if (refusal->reason == RDCH_REASON_PLATFORM_TOO_OLD) {
        record.values[record.value_count].code = RDCH_VALUE_I2C_IF_VERSION;
        record.values[record.value_count++].value = refusal->detail;
    }
    if (refusal->reason == RDCH_REASON_OTHER_DRIVER)
        strlcpy(record.text, "served by another driver", sizeof(record.text));
    else if (refusal->reason == RDCH_REASON_PLATFORM_INPUT_ACTIVE) {
        const char *text = "the platform's input driver is active";

        switch (refusal->hold) {
        case HID_I2C_HOLD_NO_BUS:
            text = "the platform does not offer its I2C interface";
            break;
        case HID_I2C_HOLD_OLD:
            text = "the platform is too old to say if it runs its own I2C client";
            break;
        case HID_I2C_HOLD_CLIENT:
            text = "the platform still runs its own I2C client";
            break;
        default:
            break;
        }
        strlcpy(record.text, text, sizeof(record.text));
    } else if (refusal->reason == RDCH_REASON_PLATFORM_ABSENT)
        strlcpy(record.text, "the platform's I2C driver is not running", sizeof(record.text));
    else if (refusal->reason == RDCH_REASON_PLATFORM_TOO_OLD)
        strlcpy(record.text, "the platform's I2C interface cannot be read", sizeof(record.text));
    if (!hid_diag_record(&record) &&
        (refusal->hold == HID_I2C_HOLD_NONE || refusal->hold == previous_hold)) return;
    if (refusal->reason == RDCH_REASON_PLATFORM_TOO_OLD)
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER refusal->line, refusal->detail, refusal->detail2));
    else if (refusal->line && (!facts->foreign_mouse || refusal->reason == RDCH_REASON_SETTING))
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "%s", refusal->line));
}

int hid_coexist_allowed(enum hid_function function)
{
    return !(function == HID_PS2 && hid_ps2_port_owned) &&
           !((hid_refused | hid_settings_off) & (1U << function));
}

u32 __cdecl hid_version_caps(u32 *driver, int dioc)
{
    u32 caps = RDCHCAP_VALID | RDCHCAP_POINTER_DELIVER | RDCHCAP_GET_LOG |
               RDCHCAP_GET_DIAGNOSTICS | RDCHCAP_LIST_DEVICES | RDCHCAP_GET_SNAPSHOT |
               RDCHCAP_SNAPSHOT_DETAIL |
               RDCHCAP_SET_LEVEL;

    if (hid_coexist_allowed(HID_PS2)) caps |= RDCHCAP_PS2;
    if (hid_coexist_allowed(HID_SMBUS)) caps |= RDCHCAP_SMBUS;
    if (hid_coexist_allowed(HID_I2C)) caps |= RDCHCAP_I2C_HID;
    if (serial_ready && core_up && started && sertouch_serving())
        caps |= RDCHCAP_SERIAL_TOUCH | RDCHCAP_TOUCH_FUNCTIONS;
    /* DIOC Status describes the census even when it is empty. */
    if (dioc && !bss_pending && hid_status_available())
        caps |= RDCHCAP_STATUS
#ifdef HID_LIVE
                | RDCHCAP_LIVE | RDCHCAP_RELOAD
#endif
#ifdef WIN9X
                | RDCHCAP_CALIB | RDCHCAP_STREAM_CHECK
#endif
                ;
    *driver = RDCH_DRV_VXD;
    return caps;
}

static int hid_work_closed(void)
{
    return bss_pending || hid_i2c_closing || hid_exit_closed || pnp_shutting_down();
}

static int hid_arrival_live(void)
{
    return serial_exit != SERIAL_STOPPING && !vxd_serial_system_exit() && !pnp_shutting_down();
}

static int hid_serial_check_owed(void)
{
    return hid_arrival_live() && serial_ready && !poll_suspended &&
           (hid_serial_refresh || sertouch_options_due());
}

static int hid_serial_check_due(void)
{
    return hid_serial_check_owed() && (!hid_serial_wait || hid_retry_elapsed(hid_serial_attempt));
}

static int hid_arrival_work_pending(void)
{
    return hid_arrival_pending || hid_dynamic_start;
}

/* Called with interrupts disabled: the only queued work is the dynamic
   load's startup lookup, which no PLAT notification raised. */
static int hid_arrival_lookup_only(void)
{
    return hid_arrival_work_pending() && (!hid_arrival_pending || hid_arrival_dynamic) &&
           !hid_mouse_recheck && !hid_i2c_retry_pending;
}

/* A new notification can preempt the delay. Give VMM time to free an
   event or publish PLAT before the next timed attempt. */
static void hid_queue_arrival(int retry_due)
{
    if (hid_unloading || hid_plat_event || hid_arrival_appy || hid_checking || hid_work_closed()) return;
    if (hid_mouse_recheck ||
        (hid_arrival_work_pending() ? !hid_arrival_wait || retry_due || !hid_retry_timer :
        hid_i2c_retry_pending ? retry_due && !hid_retry_timer :
        started && hid_i2c_discovery_due()) ||
        (!hid_arrival_work_pending() && hid_serial_check_due())) {
        hid_plat_event = vmm_priority_event(0x1000, vmm_sys_vm(), PEF_SYSTEM_WORK,
                                          0, (void *)thk_hid_arrival, 0);
        if (hid_plat_event) {
            hid_retry_queued = retry_due;
        } else {
            if (hid_arrival_work_pending()) hid_arrival_wait = 1;
            if (!retry_due) hid_arm_retry();
        }
    }
}

static void hid_arm_retry(void)
{
    if ((hid_arrival_work_pending() || hid_i2c_retry_pending || hid_mouse_recheck || hid_serial_check_owed()) &&
        !hid_unloading && !hid_retry_timer &&
        !hid_plat_event && !hid_arrival_appy && !hid_work_closed())
        hid_retry_timer = vmm_set_timeout(HID_RETRY_MS, (void *)thk_hid_retry, 0);
}

static void hid_cancel_retry(void)
{
    if (hid_retry_timer) vmm_cancel_timeout(hid_retry_timer);
    hid_retry_timer = 0;
    hid_retry_queued = 0;
}

static void hid_cancel_arrival(void)
{
    hid_cancel_retry();
    if (hid_plat_event) vmm_cancel_priority_event(hid_plat_event, vmm_sys_vm());
    if (hid_arrival_appy) shell_cancel_appy_event(hid_arrival_appy);
    hid_plat_event = hid_arrival_appy = 0;
    hid_arrival_pending = hid_arrival_wait = hid_arrival_rounds = hid_i2c_retry_pending = 0;
    hid_mouse_recheck = hid_dynamic_start = hid_arrival_dynamic = 0;
    hid_serial_refresh = hid_serial_wait = hid_serial_arrival = 0;
    hid_com1_unresolved = hid_com1_seen = hid_lookup_spent = 0;
}

/* No check can run in the last round if VMM refuses the callback. A refused
   final dispatch can also leave a live COM1 port without a check. */
static void hid_expire_arrival(void)
{
    if (hid_dynamic_start && !vxd_core_up() && !pnp_has_start_owner()) {
        struct hid_coexist_facts facts = {0};
        struct hid_refusal refusal = {0};

        refusal.reason = RDCH_REASON_NO_RESOURCES;
        hid_start_refused = 1;
        hid_refused |= 1U << HID_I2C;
        hid_snap_pairing_result(refusal.reason);
        hid_record_coexist_refusal(HID_I2C, &refusal, &facts);
    }
    hid_arrival_pending = hid_arrival_wait = hid_dynamic_start = hid_arrival_dynamic = 0;
    hid_lookup_spent = 1;
    hid_lookup_spent_generation = hid_plat_generation;
    if (hid_com1_unresolved && sertouch_com1()) {
        hid_serial_refresh = hid_serial_arrival = 1;
        hid_serial_wait = 0;
    }
}

/* Called with interrupts disabled. A running core needs no startup, and its
   poll would requeue the lookup without the bound. */
static void hid_finish_arrival_rounds(void)
{
    if (hid_arrival_rounds < HID_ARRIVAL_LOOKUPS) return;
    hid_expire_arrival();
}

/* Called with interrupts disabled, after attempting to leave a wakeup. */
static int hid_expire_unowned_arrival(void)
{
    if (!hid_arrival_work_pending() || hid_plat_event || hid_arrival_appy ||
        hid_retry_timer || hid_checking || hid_work_closed()) return 0;

    /* A ready core's poll timer can requeue the deferred check until the
       last round has been refused. */
    if (vxd_core_up()) {
        hid_finish_arrival_rounds();
        /* The COM1 handoff needs its own wakeup. */
        if (!hid_arrival_work_pending()) hid_arm_retry();
        return 0;
    }

    hid_expire_arrival();
    hid_arm_retry();
    return 1;
}

void __cdecl hid_retry_timeout(void)
{
    int expired;
    u32 f = irq_save();
    hid_retry_timer = 0;
    if (hid_arrival_work_pending()) ++hid_arrival_rounds;
    hid_queue_arrival(1);
    /* The last round can still run a lookup if VMM granted the event. */
    if (!hid_arrival_work_pending() || hid_arrival_rounds < HID_ARRIVAL_LOOKUPS)
        hid_arm_retry();
    expired = hid_expire_unowned_arrival();
    irq_restore(f);
    if (expired) hid_quiesce_dynamic_core();
}

static struct hid_refusal hid_validate_bus(const struct i2c_bus_if *bus)
{
    unsigned size = bus ? (unsigned)bus->size : 0;
    unsigned version = size >= 2 * sizeof(u32) ? (unsigned)bus->version : 0;
    struct hid_refusal r = hid_coexist_bus_header(version, size,
                                                 I2C_IF_VERSION, sizeof(*bus));
    if (!r.reason && (!bus->addref || !bus->release || !bus->inventory ||
        !bus->open_bus || !bus->xfer || !bus->gpio_get || !bus->gpio_set ||
        !bus->register_client || !bus->unregister_client))
        r = hid_coexist_bus_header(version, 0, I2C_IF_VERSION, sizeof(*bus));
    return r;
}

/* Take just the facts we need from the DDB while its services are callable.
   The bus interface can survive the lookup only after addref succeeds. */
static int hid_probe_plat(u32 ddb, struct hid_coexist_facts *facts,
                          struct hid_refusal *bus_refusal, int arrived, int *replace)
{
    struct hid_ddb plat = {0};
    const struct i2c_bus_if *bus;

    facts->plat_present = ddb != 0;
    hid_read_ddb(&plat, ddb);
    facts->plat_named = plat.name && !memcmp(plat.name, "PLAT    ", 8);
    facts->plat_valid = hid_is_plat(&plat);
    if (!facts->plat_valid) {
        hid_snap_pairing(0, 0, 0, RDCH_REASON_PLATFORM_ABSENT);
        return 0;
    }
    hid_get_plat_version(plat.services[PLAT_GET_VERSION], &facts->version, &facts->caps);
    hid_snap_pairing_facts(facts->version, facts->caps);
    if (!bus_refusal || hid_start_refused || (facts->settings_off & (1U << HID_I2C)) ||
        hid_plat_i2c_hold(facts) != HID_I2C_HOLD_NONE ||
        (!arrived && (hid_i2c_connected() || hid_i2c_retry_pending))) return 0;

    bus = hid_get_plat_bus(plat.services[PLAT_GET_BUS_INTERFACE]);
    *bus_refusal = hid_validate_bus(bus);
    hid_snap_pairing(facts->version, facts->caps, bus && bus->size >= 2 * sizeof(u32) ? bus->version : 0, bus_refusal->reason);
    /* A refresh can report the pairing facts before startup has a core
       to use the client. Leave the image reference for the ready check. */
    if (bus_refusal->reason || (hid_dynamic_start && !vxd_core_up())) return 0;
    return hid_i2c_hold_bus(bus, facts->version, replace) ? -1 : 1;
}

static void hid_check_coexistence(int i2c_only, int serial_check, int options_only)
{
    struct hid_coexist_facts facts;
    struct hid_refusal refusals[HID_FUNCTIONS], bus_refusal = {0};
    int arrived, dynamic_arrival, serial_arrival, held = 0, replace = 0;
    int serial_was_ready, serial_configured, wait_for_plat = 0;
    int pointer_locked = 0, serial_busy = 0, options_known = 1, plat_checked = 0;
    unsigned i, first, refused = 0;
    u32 ddb, f, serial_generation, plat_generation, platform_opts = 0;

    memset(&facts, 0, sizeof(facts));
    f = irq_save();
    arrived = !i2c_only && hid_arrival_pending;
    dynamic_arrival = arrived && hid_arrival_dynamic;
    if (arrived) {
        hid_arrival_pending = hid_arrival_wait = hid_arrival_dynamic = 0;
        /* The last round's check ends the budget unless it holds an image. */
        if (hid_arrival_rounds >= HID_ARRIVAL_LOOKUPS) {
            hid_lookup_spent = 1;
            hid_lookup_spent_generation = hid_plat_generation;
        }
        options_only = 0;
    }
    serial_was_ready = serial_ready;
    serial_configured = serial_was_ready && sertouch_configured();
    serial_generation = sertouch_settings_generation();
    plat_generation = hid_plat_generation;
    /* Serial touch waits only for a notified PLAT, as before the dynamic lookup. */
    serial_arrival = (arrived && !dynamic_arrival) || hid_serial_arrival;
    if (serial_check) {
        hid_serial_refresh = hid_serial_wait = hid_serial_arrival = 0;
    } else if (serial_configured && hid_arrival_live()) {
        hid_serial_refresh = 1;
        /* The pageable serial check still owes the new-arrival decision. */
        hid_serial_arrival = serial_arrival;
    }
    if (options_only) {
        pointer_locked = core_pointer_enter();
        serial_busy = !pointer_locked || poll_suspended;
        if (!serial_busy) sertouch_sample_work();
        irq_restore(f);
        if (serial_busy || sertouch_expire_options_wait()) goto finish_serial;
        f = irq_save();
    }
    if (vxd_serial_system_exit()) {
        irq_restore(f);
        goto finish_serial;
    }
    ddb = vmm_get_ddb(WINUSB_VXD_ID);
    if (ddb) facts.legacy = hid_legacy_driver_matches((const char *)(ddb + HID_DDB_NAME_OFFSET));
    irq_restore(f);

    if (!options_only && !facts.legacy && !mcb_sel && hid_mouse_selection == HID_MOUSE_UNKNOWN && !i2c_only &&
        vmm_cur_vm() == vmm_sys_vm() &&
        query_init_state(vmm_version()) != SYSSTATE_IF_CLEAR)
        hid_read_mouse_selection();
    facts.foreign_mouse = !facts.legacy && vxd_serial_route_blocked();
    facts.settings_off = hid_settings_off;
    if (vxd_serial_system_exit()) goto finish_serial;
    if (!facts.legacy &&
        ((!facts.foreign_mouse && (!i2c_only || !(hid_settings_off & (1U << HID_I2C)))) ||
         (serial_check && serial_configured))) {
        u32 plat_address = 0;

        f = irq_save();
        if (!hid_work_closed()) {
            plat_address = vmm_get_ddb(PLAT_VXD_ID);
            plat_checked = 1;
            held = hid_probe_plat(plat_address, &facts,
                                  options_only || facts.foreign_mouse ? NULL : &bus_refusal,
                                  arrived, &replace);
            if (held > 0) hid_lookup_spent = 0;
            if (!hid_arrival_pending && (held < 0 || (arrived && !facts.plat_present)) &&
                (arrived || !hid_lookup_spent || hid_lookup_spent_generation != hid_plat_generation)) {
                if (!arrived) hid_arrival_rounds = 0;
                if (hid_arrival_rounds < HID_ARRIVAL_LOOKUPS) {
                    hid_arrival_pending = hid_arrival_wait = 1;
                    hid_arrival_dynamic = dynamic_arrival;
                }
            }
            wait_for_plat = hid_arrival_pending && !hid_arrival_dynamic && !facts.plat_present;
            if (facts.plat_valid && plat_generation == hid_plat_generation) hid_com1_seen = 1;
        }
        irq_restore(f);
        if (vxd_serial_system_exit()) goto finish_serial;
        if (arrived && facts.plat_valid)
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: PLAT arrived, DDB %08lx\n", plat_address));
        options_known = !facts.plat_named;
        if ((!options_only && !facts.foreign_mouse && !i2c_only && hid_plat_carries_input(&facts)) ||
            (serial_check && serial_configured && facts.plat_named)) {
            int check_options = serial_check && serial_configured && facts.plat_named;
            int known = hid_read_plat_options(&facts, check_options, check_options, &platform_opts);
            if (vxd_serial_system_exit()) goto finish_serial;
            if (facts.plat_named) options_known = known;
        }
        /* Device_Init can discover the bus before Configuration Manager
           is ready to walk the pointer devnodes. */
        if (!i2c_only && !options_only && !facts.foreign_mouse) {
            int plat, foreign, smbus;
            plat = pnp_ps2_plat_loader();
            if (vxd_serial_system_exit()) goto finish_serial;
            foreign = plat > 0 ? 0 : pnp_ps2_foreign_loader();
            if (vxd_serial_system_exit()) goto finish_serial;
            smbus = pnp_smbus_plat_loader();
            if (vxd_serial_system_exit()) goto finish_serial;

            /* One confirmed loader is enough to block the port. Freeing it
               requires a complete walk and readable loader values. */
            hid_cm_ps2_read = plat > 0 || foreign > 0 || (plat == 0 && foreign == 0);
            if (hid_cm_ps2_read) {
                hid_cm_ps2_known = 1;
                hid_cm_plat_ps2 = plat > 0;
                hid_cm_foreign_ps2 = foreign > 0;
            }
            if (smbus >= 0) hid_cm_plat_smbus = smbus;
            facts.plat_ps2_loader = hid_cm_plat_ps2;
            facts.foreign_ps2_loader = hid_cm_foreign_ps2;
            facts.plat_smbus_loader = hid_cm_plat_smbus;
        }
    }

    if (serial_check && serial_was_ready && wait_for_plat && !facts.foreign_mouse &&
        !sertouch_com1()) {
        /* A notification can precede publication. Keep COM1's decision pending. */
        serial_busy = serial_configured;
    } else if (serial_check && serial_was_ready && hid_arrival_live()) {
        int admitted, sample = !pointer_locked;

        f = irq_save();
        if (sample) pointer_locked = core_pointer_enter();
        serial_busy = !pointer_locked || poll_suspended || hid_mouse_recheck ||
                      serial_generation != sertouch_settings_generation();
        admitted = !serial_busy && serial_ready && serial_exit == SERIAL_RUNNING;
        if (hid_com1_unresolved && admitted && plat_generation == hid_plat_generation) {
            if ((facts.plat_valid && serial_configured && options_known) ||
                (plat_checked && !facts.plat_present && !wait_for_plat && hid_com1_seen)) {
                hid_com1_unresolved = 0;
            }
        }
        if (hid_com1_unresolved && sertouch_com1()) options_known = 0;
        if (admitted && sample) sertouch_sample_work();
        irq_restore(f);
        if (admitted)
            serial_busy = !sertouch_open(hid_own_opts, platform_opts, facts.legacy || facts.foreign_mouse,
                                         options_known, serial_arrival);
    }

finish_serial:
    if (pointer_locked) core_pointer_leave();
    f = irq_save();
    if (serial_busy && serial_ready && hid_arrival_live()) {
        hid_serial_wait = 1;
        hid_serial_attempt = plat_ms() - (poll_suspended ? KEY_RETRY_MS : 0);
        hid_serial_refresh = 1;
        hid_serial_arrival = serial_arrival;
    }
    irq_restore(f);
    if (options_only) return;
    if (vxd_serial_system_exit()) goto finish_i2c;

    hid_coexist_decide(&facts, refusals);
    f = irq_save();
    hid_pointer_blocked = facts.legacy || facts.foreign_mouse;
    /* Settings can mask a refusal reason without making the port free.
       An incomplete CM refresh cannot turn an owned port into a free one. */
    if (hid_pointer_blocked || (!i2c_only && (facts.plat_ps2_loader ||
        facts.foreign_ps2_loader || hid_plat_drives_ps2(&facts)))) {
        hid_ps2_port_owned = 1;
    } else if (!i2c_only && hid_cm_ps2_read) {
        hid_ps2_port_owned = 0;
    } else if (!i2c_only && hid_ps2_port_owned && !refusals[HID_PS2].reason) {
        const struct hid_refusal *last = &hid_last_refusal[HID_PS2];
        if (last->reason == RDCH_REASON_OTHER_DRIVER || last->reason == RDCH_REASON_PLATFORM_INPUT_ACTIVE)
            refusals[HID_PS2] = *last;
    }
    if (hid_pointer_blocked) {
        hid_drop_i2c_buttons();
        hid_drop_serial_buttons();
        hid_drop_platform_buttons();
        hid_drop_sink_buttons();
    } else hid_watch_platform_buttons();
    irq_restore(f);
    if (bus_refusal.reason) refusals[HID_I2C] = bus_refusal;
    if (hid_start_refused) {
        memset(&refusals[HID_I2C], 0, sizeof(refusals[HID_I2C]));
        refusals[HID_I2C].reason = RDCH_REASON_NO_RESOURCES;
    }
    hid_snap_pairing_result(refusals[HID_I2C].reason);
    /* A known foreign mouse selection needs no devnode information. */
    first = i2c_only && !facts.foreign_mouse ? HID_I2C : HID_PS2;
    if (first == HID_I2C) refused = hid_refused & ~(1U << HID_I2C);
    for (i = first; i < HID_FUNCTIONS; i++)
        if (refusals[i].reason) refused |= 1U << i;
    hid_refused = refused;
    /* Only release hardware we already own. A refused first start must
       never issue an 8042 command. */
    if (ps2_held() && (hid_ps2_port_owned || (!i2c_only &&
        (!hid_coexist_allowed(HID_PS2) ||
         (!hid_coexist_allowed(HID_TOUCHPAD) && (ps2_status() & 8)) ||
         (!hid_coexist_allowed(HID_SMBUS) && smbtp_active()))))) {
        vxd_mouse_release();
        pnp_ps2_suspended();
    }

    if (facts.foreign_mouse && !hid_foreign_mouse_logged) {
        hid_foreign_mouse_logged = 1;
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "%s", HID_FOREIGN_MOUSE_LINE));
    }
    for (i = first; i < HID_FUNCTIONS; i++)
        hid_record_coexist_refusal((enum hid_function)i, &refusals[i], &facts);

finish_i2c:
    if (!hid_coexist_allowed(HID_I2C) || replace || hid_work_closed() || vxd_serial_system_exit()) {
        f = irq_save();
        hid_i2c_retry_pending = 0;
        irq_restore(f);
        hid_i2c_stop();
    } else if (held > 0) {
        int result = hid_i2c_retry();
        f = irq_save();
        hid_cancel_retry();
        hid_i2c_retry_pending = result == I2C_IF_NOT_READY && !hid_work_closed();
        irq_restore(f);
    }
}

/* Keep the guard across the follow-up so an unregister cannot be lost
   between publishing the previous mouse decision and doing the next check. */
static void hid_finish_check(int i2c_only)
{
    for (;;) {
        u32 f;

        if (!i2c_only) hid_quiesce_dynamic_core();
        f = irq_save();
        if (!hid_mouse_recheck || hid_work_closed()) {
            int expired;

            hid_checking = 0;
            if ((hid_arrival_work_pending() && !hid_arrival_wait) ||
                (!hid_arrival_work_pending() && hid_serial_check_due())) hid_queue_arrival(0);
            if (hid_arrival_work_pending() || hid_i2c_retry_pending || hid_serial_check_owed())
                hid_arm_retry();
            else hid_cancel_retry();
            expired = hid_expire_unowned_arrival();
            irq_restore(f);
            if (expired) hid_quiesce_dynamic_core();
            return;
        }
        hid_mouse_recheck = 0;
        irq_restore(f);
        hid_check_coexistence(0, 0, 0);
        i2c_only = 0;
    }
}

static int hid_refresh_coexistence(int mouse_recheck, int i2c_only)
{
    u32 f = irq_save();

    if (hid_work_closed() || hid_unloading) {
        irq_restore(f);
        return 0;
    }
    if (hid_checking) {
        if (mouse_recheck) hid_mouse_recheck = 1;
        irq_restore(f);
        return 0;
    }
    hid_checking = 1;
    if (!i2c_only) hid_mouse_recheck = 0;
    irq_restore(f);

    hid_check_coexistence(i2c_only, 0, 0);
    hid_finish_check(i2c_only);
    return !vxd_serial_system_exit();
}

int hid_coexist_refresh(void)
{
    return hid_refresh_coexistence(0, 0);
}

int hid_ps2_port_taken(void)
{
    return hid_ps2_port_owned;
}

int hid_ps2_claim_allowed(void)
{
    return hid_cm_ps2_known && hid_coexist_allowed(HID_PS2);
}

int hid_ps2_refresh(void)
{
    /* A recovery reset needs a live check even when a previous start was allowed. */
    return hid_coexist_refresh() && hid_cm_ps2_read && hid_coexist_allowed(HID_PS2);
}

static void hid_refresh_mouse_route(void)
{
    u32 f = irq_save();
    int release = 0;

    hid_serial_wait = 0;
    if (serial_ready && vxd_serial_route_blocked()) {
        /* Retire the contact even if a new client registers before the port check. */
        sertouch_owe_release();
        release = sertouch_release_pending() && core_pointer_enter();
    }
    irq_restore(f);
    if (release) core_pointer_leave();
    hid_refresh_coexistence(1, 0);
}

/* Called with interrupts disabled. Serial touch reads, ticks and waits for
   Init_Complete through the core poll. Its settings are read at load: a
   reload needs a serving port. */
static int hid_serial_wants_core(void)
{
    return serial_exit == SERIAL_RUNNING && (serial_ready || serial_init_pending) &&
           (sertouch_configured() || sertouch_port_held());
}

/* Keep the allocated core so a later consumer can resume it. */
static void hid_quiesce_dynamic_core(void)
{
    u32 f = irq_save();
    if (!hid_dynamic_core || !started || poll_transition || hid_work_closed() ||
        hid_serial_wants_core() ||
        pnp_has_start_owner() || mcb_sel || ps2_held() || ps2_status() || smbtp_active() ||
        hid_arrival_work_pending() || hid_mouse_recheck || hid_i2c_retry_pending ||
        hid_i2c_connected() || hid_i2c_teardown_busy()) {
        irq_restore(f);
        return;
    }
    started = 0;
    poll_suspended = poll_transition = 1;
    poll_deferred = 0;
    cancel_poll_timer();
    irq_restore(f);
    core_suspend();
    poll_transition = 0;
}

static void hid_try_dynamic_start(void)
{
    int result;

    if (vxd_core_up()) {
        hid_dynamic_start = 0;
        return;
    }
    if (pnp_has_start_owner()) {
        /* An accepted batch can still fail. Give it time to complete. */
        hid_arrival_wait = 1;
        return;
    }
    result = vmm_version() <= 0x400 ? vxd_core_start_pnp() : vxd_core_start_pnp_appy();
    if (result) {
        hid_start_refused = hid_arrival_wait = 1;
    } else {
        hid_dynamic_core = 1;
        hid_dynamic_start = 0;
    }
}

void __cdecl hid_arrival_at_appy(u32 ref)
{
    u32 f = irq_save();
    int retry = hid_i2c_retry_pending && hid_retry_queued;
    int arrival = hid_arrival_work_pending();
    int serial = !arrival && hid_serial_check_due();
    int options_only = serial && !hid_serial_refresh;

    (void)ref;
    hid_arrival_appy = 0;
    hid_retry_queued = 0;
    if (hid_checking || hid_unloading || hid_work_closed()) {
        irq_restore(f);
        return;
    }
    if (!arrival && !retry && !serial && !hid_mouse_recheck &&
        (!started || hid_i2c_retry_pending || !hid_i2c_discovery_due())) {
        hid_arm_retry();
        irq_restore(f);
        return;
    }
    hid_checking = 1;
    irq_restore(f);
    if (arrival) {
        if (hid_dynamic_start) hid_try_dynamic_start();
        hid_check_coexistence(0, 1, 0);
        f = irq_save();
        if (hid_dynamic_start) {
            if (hid_arrival_rounds >= HID_ARRIVAL_LOOKUPS) hid_expire_arrival();
            else hid_arrival_wait = 1;
        }
        irq_restore(f);
    } else if (retry) {
        int result = hid_i2c_retry();
        f = irq_save();
        hid_i2c_retry_pending = result == I2C_IF_NOT_READY && !hid_work_closed();
        irq_restore(f);
        if (result != I2C_IF_NOT_READY && !hid_i2c_connected() && !hid_work_closed())
            hid_check_coexistence(0, 0, 0);
    } else if (serial) {
        hid_check_coexistence(0, 1, options_only);
    } else if (started && !hid_i2c_retry_pending) {
        hid_i2c_discover();
    }
    hid_finish_check(0);
}

static int hid_dynamic_ready(u32 state)
{
    u32 f;
    if (vmm_version() < 0x400) return 0;
    /* 95 and 98 DDK VMM.INC: SYSSTATE_VXDINITCOMPLETED. */
    if (state < 0x40000000UL || state >= SYSSTATE_KERNEL32TERMINATED) return 0;
    f = irq_save();
    if (serial_exit != SERIAL_RUNNING || serial_ready) {
        irq_restore(f);
        return 0;
    }
    serial_init_pending = 0;
    serial_ready = 1;
    if (hid_checking) hid_serial_refresh = 1;
    hid_diag_set_ready();
    irq_restore(f);
    return 1;
}

static void hid_check_dynamic_ready(void)
{
    if (hid_dynamic_ready(query_init_state(vmm_version()))) hid_coexist_refresh();
}

void __cdecl hid_dispatch_arrival(void)
{
    int expired = 0;
    u32 h, f = irq_save();

    hid_plat_event = 0;
    if (hid_arrival_appy || hid_checking || hid_unloading || hid_work_closed()) {
        irq_restore(f);
        return;
    }
    if (vmm_version() <= 0x400) {
        irq_restore(f);
        hid_arrival_at_appy(0);
        return;
    }

    /* The system VM event alone does not admit CONFIGMG calls on 98/Me. */
    hid_checking = 1;
    irq_restore(f);
    h = shell_appy_event(thk_hid_arrival_appy, 0);
    f = irq_save();
    hid_checking = 0;
    if (hid_work_closed()) {
        if (h) shell_cancel_appy_event(h);
    } else {
        hid_arrival_appy = h;
        if (!h) {
            hid_retry_queued = 0;
            if (!hid_arrival_work_pending() || hid_arrival_rounds < HID_ARRIVAL_LOOKUPS)
                hid_arm_retry();
            expired = hid_expire_unowned_arrival();
        }
    }
    irq_restore(f);
    if (expired) hid_quiesce_dynamic_core();
}

void __cdecl hid_plat_arrived(u32 ddb)
{
    struct hid_ddb plat = {0};
    u32 f = irq_save();

    if (!hid_work_closed() && hid_arrival_live()) {
        hid_read_ddb(&plat, ddb);
        if (hid_is_plat(&plat)) {
            /* A new load can reuse the old DDB address. */
            hid_drop_platform_buttons();
            if (!vxd_core_up() && !pnp_has_start_owner() &&
                ((hid_dynamic_core && poll_suspended) || hid_start_refused)) {
                hid_dynamic_start = 1;
                hid_start_refused = 0;
            }
            hid_arrival_pending = 1;
            hid_arrival_dynamic = 0;
            hid_com1_unresolved = 1;
            hid_com1_seen = 0;
            ++hid_plat_generation;
            if (hid_unloading) hid_arrival_during_unload = 1;
            hid_arrival_wait = hid_arrival_rounds = hid_serial_wait = 0;
            hid_queue_arrival(0);
        }
    }
    irq_restore(f);
}

/* Platform record 0006, section 7. */
struct hid_pointer_report {
    u32 size, source, absolute;
    s32 x, y, dz, dw;
    u32 buttons;
};

/* Store only held buttons. When full, refuse a new press without evicting
   a held source, so its release can always be accepted. Motion from a
   source with no buttons needs no slot. Called with interrupts disabled. */
static int hid_update_platform_buttons(u32 source, u32 buttons)
{
    struct hid_pointer_source *slot = NULL, *free_slot = NULL;
    u32 combined = 0;
    unsigned i;

    for (i = 0; i < HID_POINTER_SOURCES; i++) {
        struct hid_pointer_source *p = &hid_pointer_sources[i];
        if (!p->buttons) free_slot = p;
        else if (p->source == source) slot = p;
        else combined |= p->buttons;
    }
    if (!slot && buttons) {
        if (!free_slot) return 0;
        slot = free_slot;
        slot->source = source;
    }
    if (slot) slot->buttons = buttons;
    m_platform_buttons = combined | buttons;
    return 1;
}

/* Returns 1 when queued, 0 when refused, and 2 when RDCHID is closing or
   not yet initialised: it then holds no buttons of any platform source. */
int __cdecl hid_pointer_deliver(const struct hid_pointer_report *report)
{
    u32 ddb, f;
    int dx, dy, closed;

    if (!report) return 0;
    f = irq_save();
    /* Closing comes first: the closed answer does not depend on the report. */
    closed = hid_work_closed();
    if (closed || hid_pointer_blocked) {
        if (!bss_pending) hid_drop_platform_buttons();
        irq_restore(f);
        return closed ? 2 : 0;
    }
    if (report->size < sizeof(*report)) {
        irq_restore(f);
        return 0;
    }
    ddb = vmm_get_ddb(PLAT_VXD_ID);
    if (ddb != hid_pointer_ddb) hid_drop_platform_buttons();
    if (!ddb || !hid_update_platform_buttons(report->source, report->buttons & 0x1F)) {
        irq_restore(f);
        return 0;
    }
    hid_pointer_ddb = m_platform_buttons ? ddb : 0;
    dx = report->x;
    dy = report->y;
    if (report->absolute) {
        m_absx = (u32)dx;
        m_absy = (u32)dy;
        m_absnew = 1;
        dx = dy = 0;
    } else mouse_speed(&dx, &dy);
    mouse_event(dx, dy, report->dz, report->dw);
    irq_restore(f);
    return 1;
}

/* HID_Screen_Touch (record 0040). Callable at interrupt time: nothing here
   calls VMM but what mouse_event does. A button change is taken only when it
   can be queued at its own position; the caller keeps it and asks again. It
   waits for motion and a wheel of its own source that are not delivered yet,
   so a screen's reports stay in order, and never for another mouse alone,
   which would hold a touch or a lift back for as long as it moves. With no
   mouse client registered nothing drains the queue, so nothing is kept back
   then. */
u32 __cdecl hid_screen_touch(struct hid_screen_call *c)
{
    u32 f, buttons, all, head, full, result = HID_SCREEN_OK;
    int i, dx, dy;

    if (!c || c->size < sizeof(*c) || c->version != HID_SCREEN_ABI) return HID_SCREEN_REFUSED;
    /* An open comes from a device start, which may read files: the screen's
       HID pointer goes only where SYSTEM.INI is read to name our mouse
       driver or its client has registered. */
    if (c->op == HID_SCREEN_OPEN && !bss_pending && !mcb_sel && hid_mouse_selection == HID_MOUSE_UNKNOWN &&
        vmm_cur_vm() == vmm_sys_vm() && query_init_state(vmm_version()) != SYSSTATE_IF_CLEAR)
        hid_read_mouse_selection();
    f = irq_save();
    if (bss_pending) {
        irq_restore(f);
        return HID_SCREEN_CLOSED;
    }
    if (c->op == HID_SCREEN_CLOSE || c->op == HID_SCREEN_RELEASE) {
        i = screensink_find(&hid_screen_sink, c->source);
        if (i >= 0) {
            if (c->op == HID_SCREEN_CLOSE) screensink_close(&hid_screen_sink, i);
            else hid_screen_sink.buttons[i] = 0;
            all = screensink_with(&hid_screen_sink, -1, 0);
            if (all != m_sink_buttons) {
                m_sink_buttons = all;
                mouse_event(0, 0, 0, 0);
            }
        }
    } else if (hid_work_closed() || hid_pointer_blocked || vxd_serial_route_blocked()) {
        hid_drop_sink_buttons();
        result = hid_work_closed() ? HID_SCREEN_CLOSED : HID_SCREEN_REFUSED;
    } else if (c->op == HID_SCREEN_OPEN) {
        if (!mcb_sel && hid_mouse_selection != HID_MOUSE_RDC) {
            irq_restore(f);
            return HID_SCREEN_REFUSED;
        }
        c->source = screensink_open(&hid_screen_sink);
        if (!c->source) result = HID_SCREEN_REFUSED;
    } else if (c->op != HID_SCREEN_REPORT || (i = screensink_find(&hid_screen_sink, c->source)) < 0) {
        result = HID_SCREEN_REFUSED;
    } else {
        buttons = c->buttons & 0x1F;
        all = screensink_with(&hid_screen_sink, i, buttons);
        head = m_bq_head;
        full = (m_bq_head + 1) % MBQLEN == m_bq_tail;
        if (all != m_sink_buttons && mcb_sel &&
            (full || (hid_screen_sink.owes[i] && (m_dx || m_dy || m_dz || m_dw)))) {
            result = HID_SCREEN_BUSY;
        } else {
            if (c->dz || c->dw || (!c->absolute && (c->x || c->y))) hid_screen_sink.owes[i] = 1;
            hid_screen_sink.buttons[i] = buttons;
            m_sink_buttons = all;
            dx = c->x;
            dy = c->y;
            if (c->absolute) {
                m_absx = (u32)dx;
                m_absy = (u32)dy;
                m_absnew = 1;
                dx = dy = 0;
            } else mouse_speed(&dx, &dy);
            mouse_event(dx, dy, c->dz, c->dw);
            /* Motion of another mouse before delivery must not move a
               screen's button change from where it was made. */
            if (c->absolute && m_bq_head != head) m_bqabs[head] = MBQ_SCREEN;
        }
    }
    irq_restore(f);
    return result;
}

#else
const struct i2c_bus_if * __cdecl vxd_get_bus_interface(void)
{
    const struct i2c_bus_if *bus;
    if (bss_pending) return NULL;
    bus = i2cif_get();
    if (!bus || bus->size < sizeof(*bus) || bus->version != I2C_IF_VERSION) return NULL;
    return bus;
}
#endif

#ifdef PKG_HID
/* Called with interrupts disabled. Poll and diagnostics keep their pending
   markers until their callbacks finish. */
static int hid_exit_busy(void)
{
    return serial_exit == SERIAL_AT_SYSTEM_EXIT ||
           static_boot || mcb_sel || client_seen || m_keys_pending || m_gpending ||
           restore_event || poll_transition || poll_timer ||
           ps2_held() || (key_timer && keyq_tail != keyq_head) || hid_key_running ||
           ev_pending || m_pending || pnp_batch_vm_pending() || hid_diag_pending() ||
           hid_i2c_teardown_busy() || ((hid_plat_event || hid_arrival_appy) && hid_arrival_work_pending()) ||
           (hid_dynamic_start && hid_retry_timer) ||
           hid_checking || serial_event || serial_running || serial_appy_requesting || hid_key_owner ||
           (hid_serial_refresh && (hid_plat_event || hid_arrival_appy || hid_retry_timer)) ||
           (serial_exit == SERIAL_STOPPING && serial_shutdown_pending) ||
           sertouch_unload_blocked() || screensink_busy(&hid_screen_sink);
}
#endif

u32 __cdecl vxd_control(u32 msg, u32 vm, u32 edx, u32 esi, u32 *out_esi)
{
#ifdef PKG_HID
    int can_release = 1;

    /* A thread ends. What a lost wakeup left pending is tried below, as for
       any other message. */
    if (msg == TERMINATE_THREAD) {
        u32 f = irq_save();
        if (!bss_pending) program_ends(plat_ms());
        irq_restore(f);
    }
    /* A pending check can lose its wakeup before reaching the retry tick. */
    if (!bss_pending && msg && (msg != 0x1B || dyn_state == DYN_INIT) &&
        !(msg == 0x04 && vm == vmm_sys_vm()) && msg != 0x05 && msg != 0x06 &&
        (msg < 0x24 || msg > 0x26) && msg != 0x32) {
        u32 f = irq_save();
        if (!hid_retry_timer && (hid_dynamic_start || (msg != 0x1C && hid_arrival_pending)))
            hid_queue_arrival(0);
        irq_restore(f);
    }
    if (msg == W32_DEVICEIOCONTROL) return hid_device_io((const void *)esi);
    if (!bss_pending && (msg == 0x31 || msg == 0x32)) kernel_gone = msg == 0x32;
    /* Windows 95 and 98 DDK VMM.INC: Sys_VM_Terminate and Kernel32_Shutdown. */
    if (((msg == 0x04 && vm == vmm_sys_vm()) || msg == 0x32) && !bss_pending && vmm_version() >= 0x400) {
        u32 f = irq_save();
        int first = serial_exit == SERIAL_RUNNING || serial_exit == SERIAL_DYNAMIC_STOP;
        if (msg == 0x04 && !hid_exit_closed) {
            hid_exit_closed = 1;
            hid_release_retries = EXIT_RELEASE_RETRIES;
        }
        if (first) {
            serial_exit = SERIAL_STOPPING;
            sertouch_invalidate_work();
            serial_stop_attempt = plat_ms();
            serial_shutdown_pending = serial_stop_inline = 1;
            serial_ready = serial_init_pending = serial_deferred = serial_reload_pending = 0;
        }
        irq_restore(f);
        if (first) {
            hid_shutdown_serial(msg != 0x04, 0);
            f = irq_save();
            serial_stop_inline = 0;
            if (serial_shutdown_pending) hid_queue_serial();
            irq_restore(f);
            if (msg != 0x04) retry_keys();
        }
    }
    if (msg == 0x05 || msg == 0x06) {
        u32 f = irq_save();
        serial_exit = SERIAL_AT_SYSTEM_EXIT;
        sertouch_invalidate_work();
        serial_ready = serial_init_pending = serial_deferred = serial_reload_pending = serial_shutdown_pending = 0;
        if (!bss_pending && serial_event) vmm_cancel_priority_event(serial_event, vmm_sys_vm());
        if (!bss_pending && serial_appy) shell_cancel_appy_event(serial_appy);
        serial_event = serial_appy = 0;
        hid_i2c_closing = 1;
        irq_restore(f);
    }
    if (!bss_pending && ((msg == 0x04 && vm == vmm_sys_vm()) ||
                        msg == 0x05 || msg == 0x06)) {
        u32 f;

        f = irq_save();
        hid_exit_closed = 1;
        hid_diag_close_admission();
        hid_drop_i2c_buttons();
        hid_drop_serial_buttons();
        hid_drop_platform_buttons();
        hid_drop_sink_buttons();
        vxd_release_aux_buttons();
        if (msg != 0x04 || !hid_release_only()) cancel_poll_timer();
        if (key_timer) vmm_cancel_timeout(key_timer);
        key_timer = 0;
        hid_cancel_arrival();
        if (msg != 0x04) {
            hid_release_retries = 0;
            ev_pending &= ~EV_KEYS;
            m_pending = 0;
            discard_keys();
            m_bq_tail = m_bq_head;
            m_dx = m_dy = m_dz = m_dw = m_absnew = 0;
        }
        can_release = (f & 0x200) != 0;
        irq_restore(f);
        /* A critical-only exit can arrive with IF clear. The retained holds
           stay behind closed admission for the rest of system termination. */
        if (can_release) hid_diag_shutdown();
        else hid_diag_quiesce();
        if (msg == 0x04 && hid_release_only()) {
            hid_drain_exit_keys();
            f = irq_save();
            if (!hid_release_work_pending()) cancel_poll_timer();
            irq_restore(f);
            retry_keys();
        }
        pnp_close_start_admission();
        ps2_aux_disarm();
    }
    if (msg == 0x05 || msg == 0x06) {
        u32 f;
        f = irq_save();
        hid_i2c_closing = 1;
        if (!bss_pending) hid_cancel_arrival();
        irq_restore(f);
        if (!bss_pending && can_release) hid_i2c_stop();
    }
#elif !defined(WIN9X)
    (void)esi;
#endif
    (void)out_esi;
    /* VM_Not_Executeable supplies the reason in EDX. */
    if (msg >= 0x07 && msg <= 0x0C && !bss_pending && cb &&
#ifndef PKG_HID
        (cb->opts & OPT_DEBUG) &&
#endif
        vm != sysvm)
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: VM %08lx %s %08lx\n", vm, msg == 0x07 ? "create" : msg == 0x08 ? "critical init" :
                msg == 0x09 ? "init" : msg == 0x0A ? "terminate" : msg == 0x0B ? "not executeable" : "destroy", edx));
#ifdef WIN9X
    if (!bss_pending
#ifdef PKG_HID
        && !hid_exit_closed && !hid_unloading
#endif
        ) {
        if (vxd_deferred_boot()) {
            /* PNP_New_DevNode retries in its PnP handler. */
            if (
#ifndef PKG_HID
                (msg >= 0x04 && msg <= 0x06) ||
#endif
                (msg >= 0x24 && msg <= 0x26) || msg == 0x32)
                pnp_close_start_admission(); /* Kernel32_Shutdown */
            else if (msg != 0x00 && msg != 0x1B && msg != 0x22
#ifdef PKG_HID
                     && (msg < 0x04 || msg > 0x06)
#endif
                     ) {
                /* Kernel32_Initialized restarts the failure window, so a window
                   that ran out before it is restarted, not completed: accepted
                   starts can wait up to another 120 s. */
                if (msg == 0x31) pnp_new_lifecycle_state();
                pnp_retry_cold_batch();
            }
        } else if (msg >= 0x07 && msg <= 0x0C) pnp_retry_cold_batch();

        /* A deferred poll without a timer needs a lifecycle wakeup.
           VMM.H Power_Event (1Ah) supplies PWR_SUSPENDRESUME (2)
           or PWR_CRITICALRESUME (3) in ESI. */
        if ((msg >= 0x07 && msg <= 0x0C) || msg == 0x31 ||
            (msg == 0x1A && (esi == 2 || esi == 3))) vxd_retry_poll();
    }
#endif
    switch (msg) {
    case 0x00:                  /* Sys_Critical_Init */
        memset(bss_begin, 0, (u32)(bss_end - bss_begin));
        vxd_refdata = edx;
        if (duplicate_id()) return 1;
        sysvm = vmm_sys_vm();
        bss_pending = 0;
        return 0;
    case 0x01:                  /* Device_Init */
#ifdef PKG_HID
        hid_init_log();
        /* The boot profile services are discarded before deferred startup. */
        if (!static_boot && !vxd_refdata && profile_ok())
            hid_read_mouse_selection();
        hid_refresh_coexistence(0, 1);
#endif
#ifdef WIN9X
    {
        u32 version = vmm_version();
        if (version >= 0x400 && !vxd_refdata) {
            /* Loaded by SYSTEM.INI before the I/O Supervisor. */
            if (version == 0x400) cache_init_dirs();
            dyn_state = DYN_INIT;
            if (!static_boot && version > 0x400) {
                deferred_boot = 1;
                /* These boot profile services are discarded before Appy. */
                read_init_dirs();
#ifndef PKG_HID
                strlcpy(boot_options, vmm_profile_string("PLATDRV", "Options", ""), sizeof(boot_options));
                boot_options_pending = 1;
                standalone_cb();    /* keep the cache for Appy if allocation fails */
                winmouse_present = mouse_name_is(vmm_profile_string("boot", "mouse.drv", ""), "winmouse.drv");
                winmouse_checked = winmouse_present >= 0;
#endif
            }
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: loaded at the start of Windows, VMM %lx\n", version));
            if (!static_boot) {
                static_boot = 1;
                pnp_init();
                if (deferred_boot) pnp_queue_boot_start();
            }
            if (!deferred_boot) vxd_core_start_pnp();
            return 0;
        }
    }
#endif
        cache_init_dirs();
        return device_init(vm, (struct crs *)*(u32 *)(vm + 8));
#ifdef PKG_HID
    case 0x02:                  /* Init_Complete */
        serial_init_pending = 0;
        serial_ready = serial_exit == SERIAL_RUNNING && vmm_version() >= 0x400;
        hid_diag_set_ready();
        if (serial_ready && sertouch_configured()) hook_port_open();
        hid_coexist_refresh();
#ifdef WIN9X
        vmouse_cancel_guard();
#endif
        return 0;
#endif
    case 0x05:                  /* System_Exit */
        vxd_mouse_stop();
#ifdef WIN9X
        if (static_boot) return 0;
#endif
        /* fall through */
    case 0x06: {                /* Sys_Critical_Exit */
        u32 f;
#ifndef PKG_HID
        i2cif_notify_shutdown();
#endif
#ifdef WIN9X
        pnp_exit();
#endif
        cancel_poll_timer();
        if (core_up) {
            started = 0;
            core_up = 0;
#ifdef PKG_HID
            if (can_release && !poll_suspended) core_shutdown(0);
#else
            if (!poll_suspended) core_shutdown(0);
#endif
            poll_suspended = 0;
            cb->vxd_entry = 0;
            cb->flags &= ~CBF_VXD;
            cb->flags |= CBF_REINIT;
        }
#ifndef PKG_HID
        i2cif_force_exit();
#endif
        vxd_mouse_release();
        f = irq_save();
        if (key_timer) vmm_cancel_timeout(key_timer);
        key_timer = 0;
#ifdef PKG_HID
        discard_keys();
#else
        keyq_tail = keyq_head;
#endif
        irq_restore(f);
        return 0;
    }
    case 0x1B:                  /* Sys_Dynamic_Device_Init: loaded by the Configuration Manager */
#ifdef WIN9X
        if (dyn_state == DYN_INIT) {
            /* loaded again for another devnode: everything stays as it is */
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: dynamic init again\n"));
            return 0;
        }
        memset(bss_begin, 0, (u32)(bss_end - bss_begin));
        cache_init_dirs();
#ifndef PKG_HID
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: dynamic load, VMM %lx\n", vmm_version()));
#endif
        if (duplicate_id()) return 1;
        dyn_state = DYN_INIT;
#ifdef PKG_HID
        hid_init_log();
        {
            u32 state = query_init_state(vmm_version());
            serial_init_pending = vmm_version() >= 0x400;
            /* Loaded after Kernel32_Shutdown: that message does not come. */
            kernel_gone = state != SYSSTATE_IF_CLEAR && state >= SYSSTATE_KERNEL32TERMINATED;
            if (!hid_dynamic_ready(state)) hid_diag_dynamic_ready(state);
        }
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: dynamic load, VMM %lx\n", vmm_version()));
#endif
        pnp_init();
        sysvm = vmm_sys_vm();
        bss_pending = 0;
#ifdef PKG_HID
        {
            u32 f = irq_save();
            hid_dynamic_start = hid_arrival_pending = hid_arrival_dynamic = 1;
            hid_arrival_wait = hid_arrival_rounds = 0;
            hid_queue_arrival(0);
            if (!hid_plat_event && !hid_retry_timer) {
                hid_cancel_arrival();
                hid_exit_closed = bss_pending = 1;
                dyn_state = DYN_NEW;
                irq_restore(f);
                hid_diag_shutdown();
                pnp_exit();
                return 1;
            }
            irq_restore(f);
            /* The load can no longer fail, so the hook cannot outlive the image. */
            if (vmm_version() >= 0x400 && query_init_state(vmm_version()) < SYSSTATE_KERNEL32INITED &&
                sertouch_configured()) hook_port_open();
#ifdef WIN9X
            vmouse_cancel_guard();
#endif
        }
#else
        i2cif_image_ready();
        if (vmm_version() >= 0x400)
            vxd_call_plat_arrived(vmm_get_ddb(PLAT_WINHID_VXD_ID));
#endif
#endif
        return 0;
    case 0x1C:                  /* Sys_Dynamic_Device_Exit */
#ifdef WIN9X
#ifdef PKG_HID
    {
        u32 f;
        int busy;
        f = irq_save();
        busy = hid_unloading || hid_exit_busy();
        irq_restore(f);
        if (busy || !core_pointer_enter()) {
            f = irq_save();
            if (hid_arrival_work_pending() || hid_serial_refresh) {
                hid_queue_arrival(0);
                hid_arm_retry();
                retry_keys();
            }
            irq_restore(f);
            return 1;
        }
        f = irq_save();
        if (hid_unloading || hid_exit_busy()) {
            irq_restore(f);
            core_pointer_leave();
            return 1;
        }
        ps2_aux_disarm();
        if (ps2_aux_pending()) {
            irq_restore(f);
            core_pointer_leave();
            return 1;
        }
        sertouch_invalidate_work();
        /* A queued request may never run. The stop makes its own if it needs one. */
        if (serial_appy) shell_cancel_appy_event(serial_appy);
        serial_appy = 0;
        /* Reserve unload before VCOMM can call back with interrupts enabled. */
        hid_arrival_during_unload = 0;
        serial_shutdown_pending = hid_unloading = 1;
        if (serial_exit == SERIAL_RUNNING) serial_exit = SERIAL_DYNAMIC_STOP;
        serial_ready = serial_init_pending = serial_deferred = serial_reload_pending = 0;
        sertouch_sample_work();
        irq_restore(f);
        busy = !sertouch_stop();
        f = irq_save();
        if (!busy) serial_shutdown_pending = 0;
        irq_restore(f);
        core_pointer_leave();

        f = irq_save();
        /* An arrival latched during close still needs a fresh check. */
        busy = busy || hid_exit_busy() || hid_arrival_during_unload || keyq_head != keyq_tail ||
               !unhook_port_open();
#ifdef WIN9X
        /* A filter VKD still calls must not outlive the image. */
        busy = busy || !kbd_release_hook();
        /* Last: a refused unload keeps the guard. */
        busy = busy || !vmfix_remove();
        if (busy && kbdm.keyboards && !kbd_hooked) {
            kbd_hooked = vkd_filter_hook();
            if (!kbd_hooked) kbdm.keyboards = 0;
        }
#endif
        if (busy) {
            hid_unloading = 0;
            hid_queue_arrival(0);
            hid_arm_retry();
            hid_diag_retry();
            if (keyq_head != keyq_tail) queue_event(EV_KEYS);
            irq_restore(f);
            retry_keys();
            return 1;
        }
        hid_exit_closed = 1;
        hid_diag_close_admission();
        /* With no mouse client or key work, the timeout can only
           be watching PLAT buttons or finishing an earlier retry. */
        if (key_timer) vmm_cancel_timeout(key_timer);
        key_timer = 0;
        hid_drop_i2c_buttons();
        hid_drop_serial_buttons();
        hid_drop_platform_buttons();
        hid_drop_sink_buttons();
        hid_i2c_closing = 1;
        hid_cancel_arrival();
        irq_restore(f);
        hid_diag_shutdown();
        hid_i2c_stop();
        finish_input_exit();
    }
#else
        /* Recheck I2C with admission closed before any teardown. A transfer
           can enter without holding an image reference. */
        if (static_boot || mcb_sel || restore_event || poll_transition || poll_timer || ps2_held() ||
            key_timer || ev_pending || m_pending || pnp_batch_vm_pending() ||
            i2cif_image_busy() || !i2cif_reserve_exit()) return 1;
        i2cif_notify_shutdown();
#endif
        pnp_exit();
        if (core_up) {
            started = 0;
            core_up = 0;
            if (!poll_suspended) core_shutdown(0);
            poll_suspended = 0;
        }
#ifndef PKG_HID
        i2cif_force_exit();
#endif
        if (dma_pool) vmm_page_free(dma_pool);
        dma_pool = 0;
        if (owned_cb) {
            if (cb == owned_cb) cb = NULL;
            vmm_heap_free(owned_cb);
            owned_cb = NULL;
            standalone = 0;
        }
        dyn_state = DYN_NEW;
#endif
        return 0;
    case 0x22:                  /* PNP_New_DevNode: EBX = devnode, EDX = load type */
#ifdef WIN9X
#ifdef PKG_HID
        if (hid_exit_closed || hid_unloading) return CR_FAILURE;
#endif
        return pnp_new_devnode(vm, edx);
#else
        return 0;
#endif
    }
    return 0;
}
