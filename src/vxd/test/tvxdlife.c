/* Host tests for the VxD lifecycle in record 0001, sections 5 and 6.
   Compile the driver sources against mocked VMM, VPICD, Configuration Manager and
   file services. Check startup, rollback, coexistence, PS/2 ownership, the poll
   timer, unload guards and mouse queue order. */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#ifdef PKG_HID
#include <setjmp.h>
#endif
int strcmp(const char *a, const char *b);
#ifdef RDCH_I2C_TRACE
char *strstr(const char *text, const char *needle);
#endif
int memcmp(const void *a, const void *b, size_t n);
#include "tvxdstub.h"
#include "usb.h"
#include "ps2vxd.h"
#include "pnpint.h"
#include "i2cbus.h"
#include "i2cif_private.h"
#include "platid.h"
#ifdef PKG_HID
#include "vxddiag.h"
#endif

int plat_smbus_allowed(u32 bdf, u16 port);

/* DDB fields shared by the public 3.1 and 98 DDK layouts, in dwords. */
enum { DDB_NAME = 3, DDB_CONTROL = 6, DDB_V86_API = 7, DDB_PM_API = 8, DDB_SERVICES = 12, DDB_SERVICE_COUNT = 13 };
extern u32 WINCORE_DDB[];
#pragma aux WINCORE_DDB "*"
static u32 mock_winhid_ddb[DDB_SERVICE_COUNT + 1];
static int mock_winhid, n_winhid_lookups, n_plat_arrivals;
static u32 mock_plat_ddb;       /* zero until the VMM links PLAT, or a duplicate DDB */
#ifdef PKG_HID
#include "hidi2c.h"
static void __cdecl mock_winhid_arrival(void) {}
static u32 hid_test_plat[DDB_SERVICE_COUNT + 1];
static u32 hid_test_winusb[DDB_SERVICE_COUNT + 1];
static u32 hid_test_table[2];
static const struct i2c_bus_if *hid_test_bus;
static unsigned hid_test_bus_calls;

static const struct i2c_bus_if * __cdecl hid_test_bus_service(void)
{
    hid_test_bus_calls++;
    return hid_test_bus;
}
static u32 hid_test_version = 0x121, hid_test_caps = 0x80000003UL;
static unsigned hid_test_calls;
static void (*hid_test_during_serial_setting)(void);
static void (*hid_test_during_touch_setting)(void);
static void (*hid_test_during_ini_read)(void);
static unsigned mock_reg_calls, mock_file_calls;
static unsigned mock_tree_calls, exit_loader_at, loader_queries, loader_exit_reg, loader_exit_tree;
static void (*hid_test_during_version)(void);
static void (*hid_test_restore)(void), (*hid_test_owner_status)(void);
static void (*hid_test_during_init_state)(void);
extern void __cdecl hid_test_get_version(void);
void __cdecl hid_test_version_values(u32 *version, u32 *caps)
{
    hid_test_calls++;
    *version = hid_test_version;
    *caps = hid_test_caps;
    if (hid_test_during_version) hid_test_during_version();
}
extern void __cdecl thk_hid_arrival(void);
extern void __cdecl thk_hid_arrival_appy(u32 ref);
static void (__cdecl *mock_arrival_appy)(u32);
extern void __cdecl thk_hid_diag(void);
extern void __cdecl thk_hid_diag_appy(u32 ref);
extern void __cdecl thk_hid_diag_retry(void);
extern void __cdecl thk_hid_retry(void);
static unsigned diag_events, diag_writes, diag_flushes, diag_bad_context, level_writes;
static int diag_in_event, diag_fail_flush_once;
static unsigned diag_appy_requests, diag_appy_cancels, log_printf_calls;
static int diag_appy_fail;
static void (__cdecl *mock_diag_appy)(u32);
static void (*diag_during_flush)(void);
static char mock_winlib_ring[16384];
static u32 mock_winlib_pos;
static void (__cdecl *mock_retry_timer)(void), (__cdecl *mock_diag_retry)(void);
static int mock_retry_timeout_fail;
static u32 diag_pm_base;
static u8 diag_saved[8][320];
static unsigned diag_saved_mask;

static u32 hid_arrival_priority;
static int fail_arrival_once;
static int hid_test_dos_present;
static unsigned hid_test_plat_lookups;
static struct wincb hid_test_dos_cb;
static const char *hid_test_own_options, *hid_test_serial_setting, *hid_test_serial_node_id;
static u32 hid_test_level, hid_test_level_type;
static u32 hid_test_level_size = sizeof(u32);
extern u32 dbg_level;
#else
extern void __cdecl mock_winhid_arrival(void);
#endif

/* corent.c is included below under test-specific names. */
struct wincb *cb;
extern void __cdecl thk_timer(void);
extern void __cdecl thk_keyretry(void);
extern void __cdecl thk_vmevent(void);
extern void __cdecl thk_mousekeys(void);
extern void __cdecl thk_vmgated(void);

/* ---- a fake system VM: offset +4 is the high linear base, +8 the client registers ---- */
struct fakevm { u32 pad; u32 high; u32 client; };
static struct fakevm fakevm;
static struct crs fakecrs;
#define VMH ((u32)&fakevm)

/* ---- scripted service state ---- */
static int verbose;
static u32 mock_systime, mock_rdtsc;
static u32 mock_systime_step = 100;
#ifdef PKG_HID
static unsigned clock_calls, clock_limit, clock_freeze_at;
static u32 mock_tsc_step = 1000;
static unsigned mock_stalled_tsc_reads;
static int clock_tracks_time;
#endif
static int mock_tsc = 1, mock_context, n_bad_context;
static u32 poll_priority, batch_priority, mouse_priority, mock_next_priority;
static void (__cdecl *poll_appy)(u32), (__cdecl *batch_appy)(u32), (__cdecl *ps2_appy)(u32);
extern void __cdecl thk_dispatch_poll(void);
extern void __cdecl thk_dispatch_batch(void);
extern void __cdecl thk_poll_appy(u32);
extern void __cdecl thk_batch_appy(u32);
extern void __cdecl thk_ps2_appy(u32);
extern void __cdecl thk_restore_appy(u32);
static void (__cdecl *restore_appy)(u32);
static void (__cdecl *fail_appy)(u32);
static int n_poll_appy, n_poll_twice;
enum { APPY_POLL = 1, APPY_BATCH, APPY_PS2, APPY_RESTORE };

/* Raw CONFIGMG.H values from the Win95 and Win98/ME DDKs. */
#define DDK_CONFIG_START        1
#define DDK_CONFIG_STOP         2
#define DDK_CONFIG_TEST         3
#define DDK_CONFIG_REMOVE       4
#define DDK_CONFIG_PREREMOVE    0x0C
#define DDK_CONFIG_PREREMOVE2   0x0E
#define DDK_TEST_CAN_STOP       0
#define DDK_DN_STARTED          8
#define DDK_CR_SUCCESS          0
#define DDK_CR_INVALID_DEVNODE  5
#define DDK_CR_NO_SUCH_DEVNODE  0x0D
#define DDK_CONFIG_APM          8
#define DDK_CM_SETUP_PROP_CHANGE 3
#define DDK_CM_REGISTRY_HARDWARE 0
#define DDK_CM_REGISTRY_SOFTWARE 1
#define DDK_CR_BUFFER_SMALL    0x1A
#define DDK_CR_NO_SUCH_VALUE    0x25
#define DDK_CR_WRONG_TYPE       0x26
#define DDK95_TEST_SUSPEND      1
#define DDK95_SUSPEND_OK        5
#define DDK95_RESUME_STANDBY    6
#define DDK95_RESUME_SUSPEND    7
#define DDK95_RESUME_CRITICAL   8
#define DDK95_APM_UI            0x80000000UL
/* CONFIG_APM_FLAGS_MASK and D-state subfunctions are shared by 98 and ME. */
#define DDK98_QUERY_D3          2
#define DDK98_SET_D1            7
#define DDK98_SET_D2            8
#define DDK98_RESUME_D0         0x0A
#define DDK98_SUSPEND_LOCKED    0x20000000UL
#define DDK98_ARM_WAKEUP        0x10000000UL
#define DDK98_APM_CRITICAL      0x08000000UL

static u32 mock_version = 0x400;
static u32 mock_init_state, mock_last_timeout_ms;
static int n_init_state_calls, mock_irq_mask;
static int n_wait_limit_logs, wait_limit_tries;
static u32 wait_limit_state;
static int mock_other_vm, mock_v86_nest, n_dos_probes;
static u32 mock_event_vm, mock_mouse_event_flags, mock_mouse_event_boost, mock_keys_events;
static int mock_winsys;          /* WINUSB.SYS answers the D4h install check */
static int mock_winusb;          /* WINUSB.386 / WINUSB.VXD is loaded */
static const char *mock_mouse_selection, *mock_boot_options;
static int mock_winmouse;        /* mouse.drv is winmouse.drv */
static int mock_virtualize_ok = 1, mock_reject_irq;
static int mock_hook_ok = 1;
static int mock_unhook_ok = 1;
static int mock_heap_fail, n_heap_free, n_page_free;
static int crit_depth, n_hw_under_crit;
static int mock_page_fail;
static int mock_timeout_fail, mock_poll_fail, mock_priority_fail, n_v86_alloc, n_timeout_cancel;
/* These handles stand in for the four independent VMM timers. */
static u32 mock_next_timeout = 0x100;
static int mock_key_timeout_fail;
static u32 mock_poll_timeout, mock_key_timeout;
#ifdef WIN9X
extern void __cdecl thk_pnpbatch(void);
static u32 mock_batch_timeout, mock_prior_batch_timeout;
#endif
#ifdef PKG_HID
extern void __cdecl thk_ps2_aux_event(void);
extern void __cdecl thk_ps2_aux_timer(void);
static u32 mock_aux_timer;
static u32 mock_aux_event;
static int mock_aux_status, mock_aux_data, mock_aux_reads, mock_aux_burst;
static int mock_aux_ccb = -1, mock_aux_ccb_reads, mock_aux_unlocked;
static int mock_aux_ccb_delay, mock_aux_ccb_pending;
static int mock_aux_key = -1, mock_aux_locked_reads;
static unsigned mock_vtd_minimum, mock_vtd_bad_context;
static unsigned mock_aux_rate_40;
static int mock_vtd_begin, mock_vtd_end, mock_vtd_fail;
static u32 mock_poll_setting, mock_poll_type = 4, mock_poll_size = sizeof(u32);
#endif
static int mock_kbc_begin = -1, mock_kbc_ambiguous;
static int mock_global_fail, mock_global_queued;
static int n_pci_started, n_core_init, n_kbc_begin, kbc_core_initialized, kbc_clock_calibrated;
static int n_force_default, n_global_event, n_priority_event, n_set_timeout;
static u8 delivered[32];
static int n_delivered;
#ifdef PKG_HID
static struct {
    u16 dx, dy, dz, dw, buttons;
    u32 absolute;
} mouse_calls[sizeof(delivered)];
static int terminate_in_mouse_dispatch;
#ifdef PKG_HID
static int ps2_motion_in_mouse_dispatch;
#endif
#endif
static int n_ps2_ready, mock_bios_reporting, mock_ps2_ready_context;
static int n_mouse_reset;
static int mock_resets_at_ps2_ready;
static const char *mock_system_root;
static const char *mock_exec_dir;
static int n_late_icode, n_file_write;
static char mock_open_path[280];
static char mock_config_dir[64];  /* vmm_config_dir's answer, ends with a backslash */
static char mock_sysini[8192];   /* SYSTEM.INI content for the late-load coexistence check */
static int n_sysini, n_sysini_outside_reads;
static u32 mock_read_fail_at = (u32)-1, mock_sysini_zero_at = (u32)-1;
static unsigned mock_file_opens;
static int mock_open_fail, mock_close_fail, n_file_reads, mock_overread_count;
static int mock_ps2_overread_count, mock_ps2_short_read;
static u32 mock_ps2_read_chunk;
static const char *mock_bad_open_path;
static int mock_short_write, mock_write_fail, mock_reenter_open, mock_restore_during_export;
void pnp_ps2_regfile(void);
u32 __cdecl vxd_control(u32 msg, u32 vm, u32 edx, u32 esi, u32 *out_esi);
u32 __cdecl vxd_cmconfig(u32 func, u32 sub, u32 dn, u32 ref, u32 flags);

/* ---- VMM services ---- */
u32 __cdecl vmm_sys_vm(void) { return VMH; }
u32 __cdecl vmm_cur_vm(void) { return mock_other_vm ? VMH + 0x1000 : VMH; }
u32 __cdecl vmm_system_time(void)
{
#ifdef PKG_HID
    ++clock_calls;
    /* Bound the old implementation when the test freezes the clock. */
    if (clock_limit && clock_calls > clock_limit) mock_systime += 100;
    if (!clock_freeze_at || clock_calls < clock_freeze_at)
#endif
        mock_systime += mock_systime_step;
    return mock_systime;
}
u32 __cdecl vmm_version(void) { return mock_version; }
u32 __cdecl vmm_set_timeout(u32 ms, void *func, u32 ref)
{
    u32 handle;
    (void)ref;
    n_set_timeout++;
    mock_last_timeout_ms = ms;
    if (mock_timeout_fail || (mock_poll_fail && func == (void *)thk_timer) ||
        (mock_key_timeout_fail && func == (void *)thk_keyretry)) return 0;
    handle = ++mock_next_timeout;
    if (func == (void *)thk_keyretry) return mock_key_timeout = handle;
#ifdef PKG_HID
    if (func == (void *)thk_hid_diag_retry) {
        mock_diag_retry = thk_hid_diag_retry;
        return 0xAF;
    }
    if (func == (void *)thk_hid_retry) {
        if (mock_retry_timeout_fail) return 0;
        mock_retry_timer = (void (__cdecl *)(void))func;
        return 0xAD;
    }
    if (func == (void *)thk_ps2_aux_timer) mock_aux_timer = handle;
    else
#endif
#ifdef WIN9X
    if (func == (void *)thk_pnpbatch) {
        /* PnP allocates the replacement before cancelling the old timer. */
        mock_prior_batch_timeout = mock_batch_timeout;
        mock_batch_timeout = handle;
    } else
#endif
    if (func == (void *)thk_timer) mock_poll_timeout = handle;
    else abort();
    return handle;
}
void __cdecl vmm_cancel_timeout(u32 h)
{
    if (!h) return;
    if (h == mock_poll_timeout) mock_poll_timeout = 0;
    else if (h == mock_key_timeout) mock_key_timeout = 0;
#ifdef WIN9X
    else if (h == mock_batch_timeout) {
        mock_batch_timeout = mock_prior_batch_timeout;
        mock_prior_batch_timeout = 0;
    } else if (h == mock_prior_batch_timeout) mock_prior_batch_timeout = 0;
#endif
#ifdef PKG_HID
    else if (h == 0xAD) mock_retry_timer = NULL;
    else if (h == 0xAF) mock_diag_retry = NULL;
    else if (h == mock_aux_timer) mock_aux_timer = 0;
#endif
    else {
        n_bad_context++;
        return;
    }
    n_timeout_cancel++;
}
u32 __cdecl vmm_global_event(void *func, u32 ref)
{
    (void)func; (void)ref;
    n_global_event++;
    if (mock_global_fail) return 0;
    mock_global_queued = 1;
    return 1;
}
void __cdecl vmm_begin_crit(void) { crit_depth++; }
void __cdecl vmm_end_crit(void) { crit_depth--; }
#ifdef PKG_HID
static void (*mock_during_heap_alloc)(void);
#endif
static u32 snapshot_fail_alloc_size;
static void (*snapshot_at_free)(void *);
void * __cdecl vmm_heap_alloc(u32 size)
{
#ifdef PKG_HID
    if (mock_during_heap_alloc) mock_during_heap_alloc();
#endif
    return mock_heap_fail || size == snapshot_fail_alloc_size ? NULL : calloc(1, size);
}
static int snapshot_watch_free, snapshot_locked_free;
void __cdecl vmm_heap_free(void *p)
{
    if (snapshot_watch_free && mock_irq_mask) ++snapshot_locked_free;
    if (snapshot_at_free) snapshot_at_free(p);
    n_heap_free++;
    free(p);
}
u32 __cdecl vmm_init_state(void)
{
    if (mock_context == 1 || mock_context == 2 || crit_depth) n_bad_context++;
    n_init_state_calls++;
#ifdef PKG_HID
    if (hid_test_during_init_state) {
        void (*action)(void) = hid_test_during_init_state;
        hid_test_during_init_state = NULL;
        action();
    }
#endif
    return mock_init_state;
}
#ifdef WIN9X
u32 __cdecl vmm_get_system_init_state(void)
{
    return mock_irq_mask ? SYSSTATE_IF_CLEAR : vmm_init_state();
}
#endif
u32 __cdecl vmm_get_ddb(u32 id)
{
    if (id == PLAT_WINHID_VXD_ID) {
        n_winhid_lookups++;
        return mock_winhid ? (u32)mock_winhid_ddb : 0;
    }
    if (id == PLAT_VXD_ID) {
#ifdef PKG_HID
        hid_test_plat_lookups++;
#endif
        return mock_plat_ddb;
    }
#ifdef PKG_HID
    return (id == WINUSB_VXD_ID && mock_winusb) ? (u32)hid_test_winusb : 0;
#else
    return (id == WINUSB_VXD_ID && mock_winusb) ? 1 : 0;
#endif
}
const char * __cdecl vmm_profile_string(const char *section, const char *key, const char *def)
{
    if (mock_boot_options && !strcmp(section, "PLATDRV") && !strcmp(key, "Options"))
        return mock_boot_options;
    if (!strncmp(key, "mouse.drv", sizeof("mouse.drv"))) {
        if (mock_mouse_selection) return mock_mouse_selection;
        if (mock_winmouse) return "winmouse.drv";
    }
    return def;
}
u32 __cdecl vmm_page_alloc(u32 npages, u32 align, u32 maxphys, u32 flags, u32 *phys, u32 *lin)
{
    (void)npages; (void)align; (void)maxphys; (void)flags;
    if (mock_page_fail) return 0;       /* the DMA pool cannot be allocated */
    *phys = 0x1000; *lin = 0x80000000UL;
    return 1;
}
void __cdecl vmm_page_free(u32 h) { if (h == 1) n_page_free++; }
u32 __cdecl vmm_map_phys(u32 phys, u32 len) { (void)phys; (void)len; return 0x90000000UL; }
u32 __cdecl vmm_alloc_v86_cb(void *func, u32 ref) { (void)func; (void)ref; n_v86_alloc++; return 0x4321; }
#ifdef PKG_HID
extern void __cdecl thk_serial_event(void);
static unsigned mock_serial_priority;
static int mock_serial_cancelled;
static int mock_serial_event_fail, mock_arrival_fail;
static unsigned mock_serial_event_calls;
struct mock_priority {
    u32 handle, flags;
};
static struct mock_priority mock_serial_events[32], mock_diag_events[32];
static struct mock_priority mock_arrival_event[32];
static unsigned mock_arrival_count;

static u32 register_priority(struct mock_priority *events, unsigned *count, u32 flags)
{
    struct mock_priority *event;
    if (*count == 32) abort();
    event = &events[(*count)++];
    event->flags = flags;
    return event->handle = ++mock_next_priority;
}

static int retire_priority(struct mock_priority *events, unsigned *count, u32 handle)
{
    unsigned i;
    for (i = 0; i < *count; ++i) {
        if (events[i].handle == handle) {
            --*count;
            for (; i < *count; ++i) events[i] = events[i + 1];
            return 1;
        }
    }
    return 0;
}
#endif
u32 __cdecl vmm_priority_event(u32 boost, u32 vm, u32 flags, u32 ref, void *func, u32 timeout)
{
    (void)boost; (void)ref; (void)timeout;
    if (func == (void *)thk_dispatch_poll || func == (void *)thk_dispatch_batch) {
        u32 *pending = func == (void *)thk_dispatch_poll ? &poll_priority : &batch_priority;
        if (vm != VMH || flags != 0x6B) n_bad_context++;
        n_priority_event++;
        if (mock_priority_fail) return 0;
        if (*pending) n_bad_context++;
        return *pending = ++mock_next_priority;
    }
#ifdef PKG_HID
    if (func == (void *)thk_ps2_aux_event && !mock_priority_fail) {
        if (mock_aux_event) n_bad_context++;
        return mock_aux_event = ++mock_next_priority;
    }
    if (func == (void *)thk_hid_diag && !mock_priority_fail) {
        if (vm != VMH || flags != PEF_SYSTEM_WORK) n_bad_context++;
        return register_priority(mock_diag_events, &diag_events, flags);
    }
    if (func == (void *)thk_serial_event) {
        if (vm != VMH || flags != PEF_SYSTEM_WORK) n_bad_context++;
        ++mock_serial_event_calls;
        if (mock_priority_fail || mock_serial_event_fail) return 0;
        return register_priority(mock_serial_events, &mock_serial_priority, flags);
    }
    if (func == (void *)thk_hid_arrival) {
        if (vm != VMH || flags != PEF_SYSTEM_WORK) n_bad_context++;
        if (fail_arrival_once) {
            fail_arrival_once = 0;
            return 0;
        }
        n_priority_event++;
        if (mock_priority_fail || mock_arrival_fail) return 0;
        if (hid_arrival_priority) {
            n_bad_context++;
            return hid_arrival_priority;
        }
        return hid_arrival_priority = register_priority(mock_arrival_event, &mock_arrival_count, flags);
    }
#endif
    if (func == (void *)thk_vmevent
#if defined(PKG_HID) && defined(WIN9X)
        || func == (void *)thk_vmgated
#endif
        ) {
        mock_mouse_event_flags = flags;
        mock_mouse_event_boost = boost;
    }
#if defined(PKG_HID) && defined(WIN9X)
    if (func == (void *)thk_mousekeys) {
        if (vm != VMH || flags != (mock_version >= 0x40A ? 0x4BUL : 0x09UL)) n_bad_context++;
        ++mock_keys_events;
        mock_event_vm = vm;
        return mock_priority_fail ? 0 : ++mock_next_priority;
    }
#endif
    mock_event_vm = vm;
    n_priority_event++;
    if (mock_priority_fail) return 0;
    if (func == (void *)thk_vmevent) return mouse_priority = ++mock_next_priority;
#if defined(PKG_HID) && defined(WIN9X)
    if (func == (void *)thk_vmgated) return ++mock_next_priority;
#endif
    abort();
    return 0;
}
#ifdef WIN9X
#ifdef PKG_HID
/* Application time, other threads and the hook on _VCOMM_OpenComm. */
extern void __cdecl thk_serial_appy(u32 ref);
extern void __cdecl vxd_open_enter(void);
extern void __cdecl vxd_open_leave(void);
static u32 mock_appy_state = 3, mock_thread = 1;
static void (__cdecl *mock_serial_appy)(u32);
static unsigned mock_serial_appy_calls, mock_open_signals, mock_open_waits, mock_open_tokens;
static int mock_serial_appy_fail, mock_semaphore_fail, mock_open_hook_fail, mock_open_unhook_fail;
static int mock_open_hooked, mock_semaphores, mock_open_stuck;
/* The other thread's turn while a thread waits. */
static void (*during_open_wait)(void);
/* The assembled hook entry and VMM's variable for the next handler. */
extern u32 __cdecl open_hook(char *name, u32 vm);
extern u32 (__cdecl *open_hook_next)(char *name, u32 vm);
static u32 __cdecl vcomm_open_body(char *name, u32 vm);
u32 __cdecl shell_query_appy(void) { return mock_appy_state; }
u32 __cdecl vmm_cur_thread(void) { return mock_thread; }
u32 __cdecl vmm_create_semaphore(void)
{
    if (mock_semaphore_fail) return 0;
    ++mock_semaphores;
    return 0x5E;
}
void __cdecl vmm_destroy_semaphore(u32 semaphore) { if (semaphore != 0x5E) abort(); --mock_semaphores; }
void __cdecl vmm_signal_semaphore(u32 semaphore) { if (semaphore != 0x5E) abort(); ++mock_open_signals; ++mock_open_tokens; }
void __cdecl vmm_wait_semaphore(u32 semaphore)
{
    if (semaphore != 0x5E) abort();
    ++mock_open_waits;
    if (during_open_wait) during_open_wait();
    if (mock_open_tokens) --mock_open_tokens;
    else mock_open_stuck = 1;
}
/* VMM's part of HOOK_PROC: it finds the next handler's variable through the
 * jmp short and jmp [variable] in front of the entry, and needs it to unhook. */
static int open_hook_header(void)
{
    static const u8 jumps[4] = {0xEB, 0x06, 0xFF, 0x25};
    const u8 *header = (const u8 *)open_hook - 8;
    return !memcmp(header, jumps, 4) && *(const u32 *)(header + 4) == (u32)&open_hook_next;
}
int __cdecl vcomm_hook_open(void)
{
    if (mock_open_hook_fail) return 0;
    if (mock_open_hooked) abort();
    open_hook_next = vcomm_open_body;
    return mock_open_hooked = 1;
}
/* VKD_Filter_Keyboard_Input: whether RDCHID hooks it. */
static int mock_filter_hooked;
int __cdecl vkd_filter_hook(void) { mock_filter_hooked = 1; return 1; }
static int mock_unhook_fails;
int __cdecl vkd_filter_unhook(void)
{
    if (mock_unhook_fails) return 0;
    mock_filter_hooked = 0;
    return 1;
}

int __cdecl vcomm_unhook_open(void)
{
    if (mock_open_unhook_fail || !open_hook_header()) return 0;
    mock_open_hooked = 0;
    return 1;
}
#endif
/* Record 0039: vmfix.c has its own cases; here, when it is asked. */
static int mock_guard_installs, mock_guard_removes, mock_guard_held;
int vmfix_install(void) { mock_guard_installs++; return 1; }
int vmfix_remove(void)
{
    if (mock_guard_held) return 0;
    mock_guard_removes++;
    return 1;
}
u32 __cdecl shell_appy_event(void (__cdecl *func)(u32), u32 ref)
{
    (void)ref;
    if (mock_context == 1 || crit_depth || mock_other_vm) n_bad_context++;
    if (func == fail_appy) return 0;
    if (func == thk_poll_appy) {
        if (poll_appy) n_poll_twice++;
        poll_appy = func;
        n_poll_appy++;
        return APPY_POLL;
    }
    if (func == thk_batch_appy) { batch_appy = func; return APPY_BATCH; }
    if (func == thk_ps2_appy) { ps2_appy = func; return APPY_PS2; }
    if (func == thk_restore_appy) { restore_appy = func; return APPY_RESTORE; }
#ifdef PKG_HID
    if (func == thk_serial_appy) {
        ++mock_serial_appy_calls;
        if (mock_serial_appy_fail) return 0;
        if (mock_serial_appy) ++n_bad_context;
        mock_serial_appy = func;
        return 0xAD;
    }
    if (func == thk_hid_arrival_appy) {
        mock_arrival_appy = func;
        return 0xAF;
    }
    if (func == thk_hid_diag_appy) {
        ++diag_appy_requests;
        if (diag_appy_fail) return 0;
        if (mock_diag_appy) ++diag_bad_context;
        mock_diag_appy = func;
        return 0xAE;
    }
#endif
    n_bad_context++;
    return 0;
}
#endif

void __cdecl shell_cancel_appy_event(u32 h)
{
#ifdef PKG_HID
    if (h == 0xAD) {
        mock_serial_appy = NULL;
        return;
    }
    if (h == 0xAF) {
        mock_arrival_appy = NULL;
        return;
    }
    if (h == 0xAE) {
        ++diag_appy_cancels;
        mock_diag_appy = NULL;
        return;
    }
#endif
    if (h == APPY_BATCH) batch_appy = NULL;
    else if (h == APPY_PS2) ps2_appy = NULL;
    else n_bad_context++;
}

void __cdecl vmm_cancel_priority_event(u32 h, u32 vm)
{
    if (!h) return;
    if (vm != (h == mouse_priority ? mock_event_vm : VMH)) n_bad_context++;
#ifdef PKG_HID
    if (retire_priority(mock_diag_events, &diag_events, h)) return;
    if (retire_priority(mock_serial_events, &mock_serial_priority, h)) {
        ++mock_serial_cancelled;
        return;
    }
    if (retire_priority(mock_arrival_event, &mock_arrival_count, h)) {
        hid_arrival_priority = 0;
        return;
    }
    if (h == mock_aux_event) { mock_aux_event = 0; return; }
#endif
    if (h == batch_priority) batch_priority = 0;
    else if (h == poll_priority) poll_priority = 0;
    else if (h == mouse_priority) mouse_priority = 0;
    else n_bad_context++;
}
void __cdecl vmm_begin_nest(struct crs *c)
{
    (void)c;
#ifdef PKG_HID
    if (ps2_motion_in_mouse_dispatch) {
        ps2_motion_in_mouse_dispatch = 0;
        vxd_ps2_mouse(7, 0, 0, 0, 0);
    }
    if (terminate_in_mouse_dispatch) {
        terminate_in_mouse_dispatch = 0;
        vxd_control(0x04, VMH, 0, 0, 0);
    }
#endif
}
void __cdecl vmm_begin_nest_v86(struct crs *c) { (void)c; mock_v86_nest = 1; }
void __cdecl vmm_end_nest(struct crs *c) { (void)c; mock_v86_nest = 0; }
static unsigned mock_ps2_ready_status;

#if defined(PKG_HID) && defined(WIN9X)
static u32 far_call_di[16], far_call_cx[16];
static int n_far_calls;
static void (*during_far_call)(void);
#endif
/* Simulate_Far_Call stages the transfer; the client runs at Resume_Exec. */
void __cdecl vmm_resume_exec(struct crs *c)
{
    (void)c;
#if defined(PKG_HID) && defined(WIN9X)
    if (during_far_call) during_far_call();
#endif
}
/* Exit must not start between the last check and the staged call. */
static unsigned n_far_unmasked;
void __cdecl vmm_far_call(u32 seg, u32 off, struct crs *c)
{
    (void)seg; (void)off;
    if (!mock_irq_mask) ++n_far_unmasked;
    /* Model PLATMOU's deferred path selection at the PM callback boundary. */
    if (c->edi == PLAT_MOUSE_PS2_READY) {
        n_ps2_ready++;
        mock_ps2_ready_status = (unsigned)c->ebx;
        mock_ps2_ready_context = mock_context;
        mock_resets_at_ps2_ready = n_mouse_reset;
        mock_bios_reporting = !(c->ebx & 1);
        return;
    }
#ifdef PKG_HID
    if (n_delivered < (int)sizeof(delivered)) {
        mouse_calls[n_delivered].dx = (u16)c->eax;
        mouse_calls[n_delivered].dy = (u16)c->ebx;
        mouse_calls[n_delivered].dz = (u16)c->edx;
        mouse_calls[n_delivered].dw = (u16)c->esi;
        mouse_calls[n_delivered].buttons = (u16)c->ecx;
        mouse_calls[n_delivered].absolute = c->edi;
    }
#endif
    /* the mouse callback: ECX low byte is the buttons of this delivery */
#if defined(PKG_HID) && defined(WIN9X)
    if (n_far_calls < 16) {
        far_call_di[n_far_calls] = c->edi;
        far_call_cx[n_far_calls++] = c->ecx & 0xFFFF;
    }
    if (c->edi == 5) return;           /* HID_MOUSE_KEYS; hidid.h comes in with platvxd.c */
    /* RDCMOU answers a raised call with the keys it holds for 4Bh in AH. */
    if ((c->edi & 0x100) && (c->ecx & ~(c->ecx >> 8) & 0x18)) c->eax = (c->eax & 0xFF) | 0x100;
#endif
    if (n_delivered < (int)sizeof(delivered)) delivered[n_delivered++] = (u8)(c->ecx & 0xFFFF);
}
void __cdecl vmm_exec_int(u32 n, struct crs *c)
{
    (void)n;
#ifdef PKG_HID
    if (hid_test_dos_present && mock_v86_nest && c->eax == (PLAT_MX_FIRST << 8)) {
        c->eax = 0xff;
        c->ebx = PLAT_MX_BX;
        c->ecx = PLAT_MX_CX;
        c->es = 0x200;
        c->edi = 0;
        return;
    }
#endif
    if (c->eax == (u32)(WINUSB_MPLEX << 8)) n_dos_probes++;
    if (mock_winsys && !mock_other_vm && mock_v86_nest && c == &fakecrs &&
        c->eax == (u32)(WINUSB_MPLEX << 8)) {
        c->eax = 0xFF;
        c->ebx = WINUSB_MX_BX;
    } else {
        c->eax = 0;
        c->ebx = 0;
    }
}
void __cdecl vmm_save_client(void *buf, struct crs *c) { (void)buf; (void)c; }
void __cdecl vmm_restore_client(void *buf, struct crs *c) { (void)buf; (void)c; }
u32 __cdecl vmm_hook_v86_int(u32 n, void *f) { (void)n; (void)f; return mock_hook_ok ? 0 : 1; }
u32 __cdecl vmm_unhook_v86_int(u32 n, void *f) { (void)n; (void)f; return mock_unhook_ok ? 0 : 1; }
static u32 mock_touch_type, mock_touch_len, mock_touch_closes;
static u32 mock_touch_value = 900;
#ifdef PKG_HID
/* Windows 98 DDK VMMREG.H. */
#define TEST_REG_MISSING 2
#define TEST_REG_MORE_DATA 234
#define TEST_REG_IO_FAILED 1016
static u32 mock_touch_open_result, mock_serial_query_result, mock_serial_type = REG_SZ;
static u32 mock_touch_query_result;
#endif
static void (*mock_touch_open_hook)(void);

u32 __cdecl vmm_reg_open(u32 key, const char *sub, u32 *out)
{
#ifdef PKG_HID
    ++mock_reg_calls;
#endif
    if (key != 0x80000002UL) return 1;
#ifdef PKG_HID
    if (!strcmp(sub, "Software\\RDC\\WinHid\\Diagnostics") && diag_saved_mask) {
        *out = 4;
        return 0;
    }
#endif
    if (!strcmp(sub, "Software\\RDC\\WinHid")) {
        if (mock_touch_open_hook) {
            void (*hook)(void) = mock_touch_open_hook;
            mock_touch_open_hook = NULL;
            hook();
        }
#ifdef PKG_HID
        if (mock_touch_open_result) return mock_touch_open_result;
#endif
        *out = 3;
        return 0;
    }
    if (strcmp(sub, "Software\\Microsoft\\Windows\\CurrentVersion") &&
        strncmp(sub, "System\\CurrentControlSet\\Services\\Class\\Mouse\\", sizeof("System\\CurrentControlSet\\Services\\Class\\Mouse\\") - 1) &&
        strncmp(sub, "Enum\\", 5)) return 1;
    if (!strcmp(sub, "System\\CurrentControlSet\\Services\\Class\\Mouse\\0001") ||
        !strcmp(sub, "Enum\\ACPI\\PNP0F13")) {
        *out = 2;
        return 0;
    }
    *out = 1;
    return 0;
}
u32 __cdecl vmm_reg_close(u32 key)
{
#ifdef PKG_HID
    ++mock_reg_calls;
#endif
    if (key == 3) mock_touch_closes++;
    return 0;
}
u32 __cdecl vmm_reg_enum(u32 key, u32 i, char *name, u32 len) { (void)key; (void)i; (void)name; (void)len; return 1; }
struct test_pad_value {
    const char *name;
    u32 type, size, value;
};
static const struct test_pad_value *test_pad_values;    /* ends with a null name */

u32 __cdecl vmm_reg_query(u32 key, const char *name, u32 *rsv, u32 *type, void *data, u32 *len)
{
    (void)rsv;
#ifdef PKG_HID
    ++mock_reg_calls;
    if (key == 4 && !strncmp(name, "Refusal", 7) && name[7] >= '0' && name[7] <= '7' &&
        (diag_saved_mask & (1U << (name[7] - '0'))) && *len >= sizeof(diag_saved[0])) {
        *type = 3;
        *len = sizeof(diag_saved[0]);
        memcpy(data, diag_saved[name[7] - '0'], *len);
        return 0;
    }
#endif
    if (key == 3) {
#ifdef PKG_HID
        if (!strcmp(name, "DebugLevel") && hid_test_level_type && *len >= sizeof(u32)) {
            memcpy(data, &hid_test_level, hid_test_level_size);
            *len = hid_test_level_size;
            *type = hid_test_level_type;
            return 0;
        }
        if (!strcmp(name, "Ps2Poll") && *len >= mock_poll_size) {
            memcpy(data, &mock_poll_setting, mock_poll_size);
            *len = mock_poll_size;
            *type = mock_poll_type;
            return 0;
        }
        if (!strcmp(name, "SerialTouch")) {
            if (mock_serial_query_result) return mock_serial_query_result;
            if (!hid_test_serial_setting) return TEST_REG_MISSING;
            if (strlen(hid_test_serial_setting) >= *len) return TEST_REG_MORE_DATA;
            if (hid_test_during_serial_setting) hid_test_during_serial_setting();
            strcpy(data, hid_test_serial_setting);
            *len = strlen(data) + 1;
            *type = mock_serial_type;
            return 0;
        }
        if (!strncmp(name, "Touch", 5) && hid_test_during_touch_setting) {
            void (*hook)(void) = hid_test_during_touch_setting;
            hid_test_during_touch_setting = NULL;
            hook();
        }
        if (!strcmp(name, "TouchHoldTime") && mock_touch_query_result) return mock_touch_query_result;
        {
            const struct test_pad_value *v;

            for (v = test_pad_values; v && v->name; v++) {
                if (strcmp(name, v->name) || *len < v->size) continue;
                memcpy(data, &v->value, v->size);
                *len = v->size;
                *type = v->type;
                return 0;
            }
        }
        if (!strcmp(name, "Options")) {
            if (!hid_test_own_options || strlen(hid_test_own_options) >= *len) return 1;
            strcpy(data, hid_test_own_options);
            *len = strlen(hid_test_own_options) + 1;
            *type = REG_SZ;
            return 0;
        }
#endif
        if (strcmp(name, "TouchHoldTime") || *len < mock_touch_len) return 1;
        memcpy(data, &mock_touch_value, mock_touch_len);
        *type = mock_touch_type;
        *len = mock_touch_len;
        return 0;
    }
    if (strncmp(name, "SystemRoot", sizeof("SystemRoot")) || !mock_system_root || strlen(mock_system_root) >= *len) return 1;
    strcpy(data, mock_system_root);
    *len = strlen(data) + 1;
    return 0;
}

#ifdef PKG_HID
u32 __cdecl vmm_reg_create(u32 key, const char *sub, u32 *out)
{
    if (key != 0x80000002UL) return 1;
    if (!strcmp(sub, "Software\\RDC\\WinHid\\Diagnostics")) {
        *out = 4;
        if (diag_in_event != 2 || mock_context || mock_irq_mask) diag_bad_context++;
        return 0;
    }
    return vmm_reg_open(key, sub, out);
}

u32 __cdecl vmm_reg_set(u32 key, const char *name, u32 reserved,
                         u32 type, const void *data, u32 size)
{
    (void)reserved;
    if (key == 4) {
        if (diag_in_event != 2 || mock_context || mock_irq_mask) diag_bad_context++;
        ++diag_writes;
        if (!strncmp(name, "Refusal", 7) && name[7] >= '0' && name[7] <= '7' &&
            type == 3 && size == sizeof(diag_saved[0])) {
            unsigned slot = name[7] - '0';
            memcpy(diag_saved[slot], data, size);
            diag_saved_mask |= 1U << slot;
            return 0;
        }
        return strcmp(name, "Overwritten") || type != 4 || size != sizeof(u32);
    }
    if (key == 3 && !strcmp(name, "DebugLevel") && type == 4 && size == sizeof(u32)) {
        hid_test_level = *(const u32 *)data;
        hid_test_level_type = 4;
        ++level_writes;
        return 0;
    }
    return 1;
}

u32 __cdecl vmm_reg_flush(u32 key)
{
    if (key != 4 || diag_in_event != 2 || mock_context || mock_irq_mask) ++diag_bad_context;
    ++diag_flushes;
    if (diag_during_flush) diag_during_flush();
    if (diag_fail_flush_once) {
        diag_fail_flush_once = 0;
        return 1;
    }
    return 0;
}

u32 __cdecl hid_map_pm(u32 vm, struct crs *client, u32 size)
{
    if (vm != VMH || client->ds != 0x1237 || client->edx || !size) return 0xffffffffUL;
    return diag_pm_base;
}

void log_copy(char *dst, u32 max, u32 *outlen)
{
    u32 i, n = MIN(mock_winlib_pos, sizeof(mock_winlib_ring));
    u32 start;

    n = MIN(n, max);
    start = mock_winlib_pos - n;
    for (i = 0; i < n; ++i)
        dst[i] = mock_winlib_ring[(start + i) % sizeof(mock_winlib_ring)];
    *outlen = n;
}

void log_init(void) { mock_winlib_pos = 0; }
#endif

/* ---- VPICD / VKD ---- */
u32 __cdecl vpicd_virtualize(struct vid *v)
{
    return mock_virtualize_ok && v->irq != mock_reject_irq ? 0x1234 : 0;
}
void __cdecl vpicd_force_default(u32 h) { (void)h; n_force_default++; }
void __cdecl vpicd_phys_eoi(u32 h) { (void)h; }
void __cdecl vpicd_unmask(u32 h) { (void)h; }
void __cdecl vpicd_mask(u32 h) { (void)h; }
static u32 mock_key_limit, n_keys;
#ifdef PKG_HID
static void (*mock_key_delivery)(u8);
static u8 *mock_key_stream;
static unsigned mock_key_stream_size;
#endif
static u8 mock_last_key;

u32 __cdecl vkd_force_keys(u8 *buf, u32 n)
{
    u32 accepted = MIN(n, mock_key_limit);
    n_keys += accepted;
    if (accepted) mock_last_key = buf[accepted - 1];
#ifdef PKG_HID
    if (mock_key_stream && mock_key_stream_size + accepted <= 16) {
        memcpy(mock_key_stream + mock_key_stream_size, buf, accepted);
        mock_key_stream_size += accepted;
    }
    if (accepted && mock_key_delivery) mock_key_delivery(mock_last_key);
#endif
    return n - accepted;
}
u32 __cdecl vkd_kbd_owner(void) { return 0; }
#ifndef PKG_HID
/* The platform build's VxD has no lock lights for i2c.c's keyboards, and
   no key path of its own for them. */
unsigned char plat_kbd_leds(void) { return 0; }
int plat_key_admit(const u8 *sc, int n) { (void)sc; (void)n; return 1; }
void plat_kbd_bound(int delta) { (void)delta; }
#endif

/* ---- Configuration Manager ---- */
static int n_pnp_init, mock_init_reenter, n_cm_setup, mock_cm_setup_fail, mock_cm_started;
static int mock_irq = 12, mock_irqattr, mock_log_conf_fail;
static u32 mock_had_options_status;
u32 __cdecl cm_get_version(void)
{
    n_pnp_init++;
    if (mock_init_reenter) {
        mock_init_reenter = 0;
        vxd_control(0x01, VMH, 0, 0, 0);
    }
    return 0x400;
}
static char mock_mouse_loader[32], mock_second_loader[32];
#ifdef PKG_HID
static int mock_loader_read_fail;
#endif
static int mock_no_mouse_node, mock_no_root, mock_second_mouse, mock_backup_fail, n_private_problem;
static u32 last_problem_dn;
#include "ps2reg.h"
static char mock_options[128], mock_old_options[128], mock_regfile[PS2_REG_MAX];
static char mock_regtemp[PS2_REG_MAX], mock_regprevious[PS2_REG_MAX], mock_regpre[PS2_REG_MAX];
static u32 mock_regpre_bytes;
static const char *mock_mouse_driver_key;
static struct {
    char kind[16], written[2], missing[PS2_VALUE_COUNT + 2], old[4][128], current[3][128];
} mock_mou_backup[2];
static const char *const mock_mouse_names[] = { "DevLoader", "DriverDesc", "InfPath", "InfSection" };
static int n_pre_attributes, n_bad_ps2_file_regs;
static u32 mock_com_info_error;
static char mock_extra[PS2_VALUE_COUNT][128], mock_extra_old[PS2_VALUE_COUNT][128];
static const char *mock_delete_fail;
static int mock_deleted_options;
static int mock_promote_fail, mock_rollback_fail, mock_temp_readonly, mock_rename_no_file;
static int mock_restore_fail, mock_second_restore_fail, mock_old_options_saved;
static u32 mock_gone_mouse, mock_empty_id, mock_driver_missing, mock_driver_error;
static int mock_gone_mouse_after;
static char mock_had_options[2], mock_adopt_pending[2];
static int mock_adopt_pending_present;
static char mock_desc[128], mock_old_desc[128];
static int mock_old_desc_saved, mock_driver_read_fail;
static const char *mock_options_read_fail;
static const char *mock_adopt_fail_value;
static u32 mock_drop_problem_node, mock_gone_pci, mock_pci_window[4], mock_pci_bar[4];
static unsigned mock_pci_device;
static int n_cm_status, n_cm_alloc;
static int mock_smb_live, polled_stale_smb;
static int mock_pci_refresh_fail;
static u32 mock_config_during_status, mock_gone_pci_status = DDK_CR_INVALID_DEVNODE;
#ifdef PKG_HID
static unsigned mock_coexist_cm_walks, mock_kbc_port_access, mock_ps2_aux_commands;
#endif
static u32 mock_smb_bdf = 0xFC;
static u16 mock_smb_alloc, mock_smb_length, mock_smb_bar;
static int mock_smb_enforce, mock_smb_reject;
static const char *mock_new_id, *mock_cm_pci_id;

u32 __cdecl cm_locate_devnode(u32 *pdn, const char *id, u32 flags)
{
    (void)flags;
#ifdef PKG_HID
    ++mock_coexist_cm_walks;
    ++mock_tree_calls;
#endif
#ifdef PKG_HID
    if (id || mock_no_root) return CR_FAILURE;
#else
    if (id || mock_no_root || !mock_mouse_loader[0]) return CR_FAILURE;
#endif
    *pdn = 1;
    return CR_SUCCESS;
}
u32 __cdecl cm_get_parent(u32 *pdn, u32 dn, u32 flags) { (void)pdn; (void)dn; (void)flags; return CR_FAILURE; }
u32 __cdecl cm_get_child(u32 *pdn, u32 dn, u32 flags)
{
    (void)flags;
#ifdef PKG_HID
    ++mock_tree_calls;
#endif
    if (dn == 1 && mock_cm_pci_id) {
        *pdn = 3;
        return CR_SUCCESS;
    }
    if (dn != 1 || !mock_second_mouse) return DDK_CR_NO_SUCH_DEVNODE;
    *pdn = 2;
    return CR_SUCCESS;
}
u32 __cdecl cm_get_sibling(u32 *pdn, u32 dn, u32 flags)
{
    (void)pdn; (void)dn; (void)flags;
#ifdef PKG_HID
    ++mock_tree_calls;
#endif
    return DDK_CR_NO_SUCH_DEVNODE;
}
u32 __cdecl cm_get_device_id(u32 dn, char *buf, u32 len, u32 flags)
{
    (void)flags;
#ifdef PKG_HID
    ++mock_tree_calls;
#endif
    if (mock_new_id) {
        strlcpy(buf, mock_new_id, len);
        return CR_SUCCESS;
    }
    if (dn == 3 && mock_cm_pci_id) {
        strlcpy(buf, mock_cm_pci_id, len);
        return CR_SUCCESS;
    }
#ifdef PKG_HID
    if (dn == 1 && hid_test_serial_node_id) {
        strlcpy(buf, hid_test_serial_node_id, len);
        return CR_SUCCESS;
    }
#endif
    if (dn == 99) return DDK_CR_INVALID_DEVNODE;
    if (dn == mock_gone_mouse && !mock_gone_mouse_after) return DDK_CR_NO_SUCH_DEVNODE;
    if (dn == mock_gone_mouse) mock_gone_mouse_after--;
    if (dn == mock_empty_id) {
        if (len) buf[0] = 0;
        return DDK_CR_SUCCESS;
    }
    if (dn != 1 && dn != 2) return DDK_CR_INVALID_DEVNODE;
    if (mock_no_mouse_node) {
        strlcpy(buf, "HTREE\\ROOT\\0", len);
        return CR_SUCCESS;
    }
    if (dn == 2) {
        strlcpy(buf, "ACPI\\PNP0F0B", len);
        return CR_SUCCESS;
    }
    strlcpy(buf, "ACPI\\PNP0F03", len);
    return CR_SUCCESS;
}
u32 __cdecl cm_create_devnode(u32 *pdn, const char *id, u32 parent, u32 flags) { (void)pdn; (void)id; (void)parent; (void)flags; return CR_FAILURE; }
u32 __cdecl cm_remove_subtree(u32 dn, u32 flags) { (void)dn; (void)flags; return CR_SUCCESS; }
u32 __cdecl cm_register_device_driver(u32 dn, void *handler, u32 ref, u32 flags) { (void)dn; (void)handler; (void)ref; (void)flags; return CR_SUCCESS; }
void __cdecl mmdevldr_register(u32 dn, void *handler, u32 ref) { (void)dn; (void)handler; (void)ref; }
u32 __cdecl cm_register_enumerator(u32 dn, void *handler, u32 flags) { (void)dn; (void)handler; (void)flags; return CR_SUCCESS; }
u32 __cdecl cm_call_at_appy_time(void *handler, u32 ref, u32 flags) { (void)handler; (void)ref; (void)flags; return CR_SUCCESS; }
#ifdef WIN9X
u32 __cdecl cm_get_devnode_status(u32 *status, u32 *problem, u32 dn, u32 flags)
{
    (void)flags;
    if (mock_context == 1 || mock_context == 2 || crit_depth) n_bad_context++;
    n_cm_status++;
#ifdef PKG_HID
    if (hid_test_owner_status) hid_test_owner_status();
#endif
    *problem = 0;
    *status = DDK_DN_STARTED;
    if (dn == mock_config_during_status) {
        mock_config_during_status = 0;
        vxd_cmconfig(DDK_CONFIG_TEST, DDK_TEST_CAN_STOP, dn, 0, 0);
    }
    return dn == mock_gone_pci ? mock_gone_pci_status : DDK_CR_SUCCESS;
}
u32 __cdecl cm_get_alloc_log_conf(struct cmconfig *c, u32 dn, u32 flags)
{
    struct pnode *p = pnp_node_by_dn(dn);
    (void)flags;
    if (mock_context == 1 || mock_context == 2 || crit_depth) n_bad_context++;
    n_cm_alloc++;
    if (mock_log_conf_fail) return CR_FAILURE;
    if (mock_smb_enforce && p && p->kind == PK_PCI && p->bdf == mock_smb_bdf) {
        c->nio = mock_smb_length != 0;
        c->iobase[0] = mock_smb_alloc;
        c->iolen[0] = mock_smb_length;
        return DDK_CR_SUCCESS;
    }
    if (p && p->kind == PK_PCI && p->bdf >= 0xA8 && p->bdf <= 0xAB) {
        u32 window = mock_pci_window[p->bdf - 0xA8];
        if (window) {
            c->nmem = 1;
            c->membase[0] = window;
            c->memlen[0] = 0x1000;
            return CR_SUCCESS;
        }
    }
    c->nirq = mock_irq != 0;
    c->irq[0] = mock_irq;
    c->irqattr[0] = mock_irqattr;
    return CR_SUCCESS;
}
u32 __cdecl cm_setup_devnode(u32 dn, u32 flags)
{
    n_cm_setup++;
    if (crit_depth) n_hw_under_crit++;
    if (mock_cm_setup_fail || flags != DDK_CM_SETUP_PROP_CHANGE) return CR_FAILURE;
    mock_cm_started = vxd_cmconfig(DDK_CONFIG_START, 0, dn, 0, 0) == CR_SUCCESS;
    return mock_cm_started ? CR_SUCCESS : CR_FAILURE;
}
#endif
u32 __cdecl cm_read_registry_value(u32 dn, const char *subkey, const char *name, u32 type, void *buf, u32 *len, u32 flags)
{
    (void)subkey; (void)type;
#ifdef PKG_HID
    ++mock_reg_calls;
    if (exit_loader_at && !strcmp(name, "DevLoader") && ++loader_queries == exit_loader_at) {
        vxd_control(0x05, VMH, 0, 0, 0);
        loader_exit_reg = mock_reg_calls;
        loader_exit_tree = mock_tree_calls;
    }
#endif
    if (dn == 1) {
        unsigned i;
        for (i = PS2_MOUSE_DRIVER; i < PS2_VALUE_COUNT; i++) {
            if (flags == DDK_CM_REGISTRY_SOFTWARE && !strncmp(name, "PlatOld", 7) &&
                !strcmp(name + 7, ps2_value_names[i])) {
                if (!mock_extra_old[i][0]) return DDK_CR_NO_SUCH_VALUE;
                strlcpy(buf, mock_extra_old[i], *len);
                *len = strlen(buf) + 1;
                return CR_SUCCESS;
            }
            if (flags == (ps2_enum_value(i) ? DDK_CM_REGISTRY_HARDWARE : DDK_CM_REGISTRY_SOFTWARE) &&
                !strcmp(name, ps2_value_names[i])) {
                if (i == PS2_COM_INFO && mock_com_info_error) return mock_com_info_error;
                if (!mock_extra[i][0]) return DDK_CR_NO_SUCH_VALUE;
                strlcpy(buf, mock_extra[i], *len);
                *len = strlen(buf) + 1;
                return CR_SUCCESS;
            }
        }
    }
    if ((dn == 1 || dn == 2) && flags == DDK_CM_REGISTRY_SOFTWARE) {
        const char *saved = NULL;
        unsigned i, k = dn - 1;
        if (!strcmp(name, "PlatBackup")) saved = mock_mou_backup[k].kind;
        if (!strcmp(name, "PlatBackupWritten")) saved = mock_mou_backup[k].written;
        if (!strcmp(name, "PlatOldMissing")) saved = mock_mou_backup[k].missing;
        for (i = 0; i < 4; i++) {
            if (!strncmp(name, "PlatOld", 7) && !strcmp(name + 7, mock_mouse_names[i]))
                saved = mock_mou_backup[k].old[i];
            if (i && !strcmp(name, mock_mouse_names[i])) saved = mock_mou_backup[k].current[i - 1];
        }
        if (saved && *saved) {
            strlcpy(buf, saved, *len);
            *len = strlen(buf) + 1;
            return CR_SUCCESS;
        }
    }
#ifdef PKG_HID
    if (dn == 1 && mock_loader_read_fail && flags == DDK_CM_REGISTRY_SOFTWARE &&
        !strcmp(name, "DevLoader")) return CR_FAILURE;
#endif
    if (dn == 3 && mock_cm_pci_id && flags == DDK_CM_REGISTRY_SOFTWARE && !strcmp(name, "DevLoader")) {
        strlcpy(buf, "pLat.VxD", *len);
        *len = strlen(buf) + 1;
        return CR_SUCCESS;
    }
    if (dn == 2 && mock_second_mouse && flags == DDK_CM_REGISTRY_SOFTWARE && !strcmp(name, "DevLoader")) {
        strlcpy(buf, mock_second_loader[0] ? mock_second_loader : "PLAT.VXD", *len);
        *len = strlen(buf) + 1;
        return CR_SUCCESS;
    }
    if (dn == 1 && mock_mouse_loader[0] && flags == DDK_CM_REGISTRY_SOFTWARE &&
        !strncmp(name, "DevLoader", sizeof("DevLoader"))) {
        strlcpy(buf, mock_mouse_loader, *len);
        *len = strlen(buf) + 1;
        return CR_SUCCESS;
    }
    if (dn == 1 && flags == DDK_CM_REGISTRY_SOFTWARE) {
        const char *value = NULL;
        if (mock_options_read_fail && !strcmp(name, mock_options_read_fail)) return CR_FAILURE;
        if (!strcmp(name, "Options") && mock_options[0]) value = mock_options;
        if (!strcmp(name, "PlatOldOptions") && mock_old_options_saved) value = mock_old_options;
        if (!strcmp(name, "PlatHadOptions")) {
            if (mock_had_options_status) return mock_had_options_status;
            if (mock_had_options[0]) value = mock_had_options;
        }
        if (!strcmp(name, "PlatAdoptPending") && mock_adopt_pending_present) value = mock_adopt_pending;
        if (!strcmp(name, "PlatOldDeviceDesc") && mock_old_desc_saved) value = mock_old_desc;
        if (value) {
            strlcpy(buf, value, *len);
            *len = strlen(buf) + 1;
            return CR_SUCCESS;
        }
    }
    if (dn == 1 && flags == DDK_CM_REGISTRY_HARDWARE && !strcmp(name, "DeviceDesc")) {
        strlcpy(buf, mock_desc, *len);
        *len = strlen(buf) + 1;
        return CR_SUCCESS;
    }
    if ((dn == 1 || dn == 2) && flags == DDK_CM_REGISTRY_HARDWARE && !strcmp(name, "Driver")) {
        if (dn == mock_driver_read_fail) return CR_FAILURE;
        if (dn == mock_driver_missing) return mock_driver_error;
        strlcpy(buf, dn == 1 && mock_mouse_driver_key ? mock_mouse_driver_key :
                     dn == 1 ? "Mouse\\0000" : "Mouse\\0001", *len);
        return CR_SUCCESS;
    }
    return DDK_CR_NO_SUCH_VALUE;
}
u32 __cdecl cm_write_registry_value(u32 dn, const char *subkey, const char *name, u32 type, const void *buf, u32 len, u32 flags)
{
    (void)subkey; (void)type; (void)len;
    if (mock_adopt_fail_value && !strcmp(name, mock_adopt_fail_value)) return CR_FAILURE;
    if (dn == 1) {
        unsigned i;
        for (i = PS2_MOUSE_DRIVER; i < PS2_VALUE_COUNT; i++) {
            if (flags == DDK_CM_REGISTRY_SOFTWARE && !strncmp(name, "PlatOld", 7) &&
                !strcmp(name + 7, ps2_value_names[i])) {
                strlcpy(mock_extra_old[i], buf, sizeof(mock_extra_old[i]));
                return CR_SUCCESS;
            }
            if (flags == (ps2_enum_value(i) ? DDK_CM_REGISTRY_HARDWARE : DDK_CM_REGISTRY_SOFTWARE) &&
                !strcmp(name, ps2_value_names[i])) {
                strlcpy(mock_extra[i], buf, sizeof(mock_extra[i]));
                return CR_SUCCESS;
            }
        }
    }
    if ((dn == 1 || dn == 2) && flags == DDK_CM_REGISTRY_SOFTWARE) {
        unsigned i, k = dn - 1;
        if (!strcmp(name, "PlatBackup")) strlcpy(mock_mou_backup[k].kind, buf, sizeof(mock_mou_backup[k].kind));
        if (!strcmp(name, "PlatBackupWritten")) strcpy(mock_mou_backup[k].written, buf);
        if (!strcmp(name, "PlatOldMissing")) strcpy(mock_mou_backup[k].missing, buf);
        for (i = 0; i < 4; i++) {
            if (!strncmp(name, "PlatOld", 7) && !strcmp(name + 7, mock_mouse_names[i]))
                strlcpy(mock_mou_backup[k].old[i], buf, sizeof(mock_mou_backup[k].old[i]));
            if (i && !strcmp(name, mock_mouse_names[i]))
                strlcpy(mock_mou_backup[k].current[i - 1], buf, sizeof(mock_mou_backup[k].current[i - 1]));
        }
    }
    if (dn == 2 && mock_second_mouse && flags == DDK_CM_REGISTRY_SOFTWARE && !strcmp(name, "DevLoader")) {
        if (mock_second_restore_fail) return CR_FAILURE;
        strlcpy(mock_second_loader, buf, sizeof(mock_second_loader));
    }
    if (dn == 1 && flags == DDK_CM_REGISTRY_HARDWARE && !strcmp(name, "DeviceDesc"))
        strlcpy(mock_desc, buf, sizeof(mock_desc));
    if (dn == 1 && mock_mouse_loader[0] && flags == DDK_CM_REGISTRY_SOFTWARE &&
        !strncmp(name, "DevLoader", sizeof("DevLoader")))
        strlcpy(mock_mouse_loader, buf, sizeof(mock_mouse_loader));
    if (dn == 1 && flags == DDK_CM_REGISTRY_SOFTWARE) {
        if (!strcmp(name, "PlatOldOptions")) {
            if (mock_backup_fail) return CR_FAILURE;
            strlcpy(mock_old_options, buf, sizeof(mock_old_options));
            mock_old_options_saved = 1;
        }
        if (!strcmp(name, "PlatHadOptions")) strlcpy(mock_had_options, buf, sizeof(mock_had_options));
        if (!strcmp(name, "PlatAdoptPending")) {
            strlcpy(mock_adopt_pending, buf, sizeof(mock_adopt_pending));
            mock_adopt_pending_present = 1;
        }
        if (!strcmp(name, "PlatOldDeviceDesc")) {
            strlcpy(mock_old_desc, buf, sizeof(mock_old_desc));
            mock_old_desc_saved = 1;
        }
        if (!strcmp(name, "Options")) {
            if (mock_restore_fail) return CR_FAILURE;
            strlcpy(mock_options, buf, sizeof(mock_options));
        }
    }
    return CR_SUCCESS;
}
u32 __cdecl cm_set_private_problem(u32 dn, u32 ref, u32 flags)
{
    (void)ref; (void)flags;
    if (crit_depth) n_hw_under_crit++;
    last_problem_dn = dn;
    n_private_problem++;
#ifdef WIN9X
    if (mock_drop_problem_node) {
        u32 removed = mock_drop_problem_node;
        mock_drop_problem_node = 0;
        vxd_cmconfig(DDK_CONFIG_REMOVE, 0, removed, 0, 0);
    }
#endif
    return CR_SUCCESS;
}

u32 __cdecl vmm_reg_delete_value(u32 key, const char *name)
{
    unsigned i, k = key - 1;
    if (mock_delete_fail && !strcmp(name, mock_delete_fail)) return 5;
    if (!strcmp(name, "PlatBackup")) mock_mou_backup[k].kind[0] = 0;
    if (!strcmp(name, "PlatBackupWritten")) mock_mou_backup[k].written[0] = 0;
    if (!strcmp(name, "PlatOldMissing")) mock_mou_backup[k].missing[0] = 0;
    for (i = 0; i < 4; i++)
        if (!strncmp(name, "PlatOld", 7) && !strcmp(name + 7, mock_mouse_names[i]))
            mock_mou_backup[k].old[i][0] = 0;
    if (k == 0) {
        if (!strcmp(name, "Options")) {
            mock_options[0] = 0;
            mock_deleted_options++;
        }
        if (!strcmp(name, "PlatHadOptions")) mock_had_options[0] = 0;
        if (!strcmp(name, "PlatAdoptPending")) {
            mock_adopt_pending[0] = 0;
            mock_adopt_pending_present = 0;
        }
        if (!strcmp(name, "PlatOldOptions")) mock_old_options_saved = 0;
        if (!strcmp(name, "PlatOldDeviceDesc")) mock_old_desc_saved = 0;
        for (i = PS2_MOUSE_DRIVER; i < PS2_VALUE_COUNT; i++) {
            if (!strcmp(name, ps2_value_names[i])) mock_extra[i][0] = 0;
            if (!strncmp(name, "PlatOld", 7) && !strcmp(name + 7, ps2_value_names[i]))
                mock_extra_old[i][0] = 0;
        }
    }
    return 0;
}

/* ---- nested execution helpers and IFS manager ---- */
const char * __cdecl vmm_exec_path(u32 *dirlen)
{
    *dirlen = 0;
    if (mock_init_state >= 0x30000000UL) {
        n_late_icode++;
        return NULL;
    }
    if (mock_exec_dir) *dirlen = strlen(mock_exec_dir);
    return mock_exec_dir;
}
const char * __cdecl vmm_config_dir(void)
{
    if (mock_init_state >= 0x30000000UL) {
        n_late_icode++;
        return NULL;
    }
    return mock_config_dir;
}
static char *mock_reg_path(const char *path)
{
    const char *ext = path + strlen(path) - 3;
    if (!strcmp(ext, "TMP")) return mock_regtemp;
    if (!strcmp(ext, "BAK")) return mock_regprevious;
    if (!strcmp(ext, "REG")) return mock_regfile;
    if (!strcmp(ext, "PRE")) return mock_regpre;
    return NULL;
}
static u32 mock_reg_size(const char *file)
{
    return file == mock_regpre && mock_regpre_bytes ? mock_regpre_bytes : (u32)strlen(file);
}

/* The test runs the production thunk. Model the service's register outputs here. */
struct mock_ifs_regs { u32 eax, ecx, carry; };
void __cdecl mock_ifs_r0io(u32 rbx, u32 rdx, const void *rsi, const void *rdi,
                          struct mock_ifs_regs *regs)
{
    u32 func = regs->eax, rcx = regs->ecx;
    u32 *err = &regs->carry;
#ifdef PKG_HID
    ++mock_file_calls;
#endif
    regs->ecx = 0;
    if (mock_context == 1 || mock_context == 2 || mock_context == 4 || crit_depth)
        n_bad_context++;
    *err = 0;
    if (func == 0xD500) {
        ++mock_file_opens;
        strlcpy(mock_open_path, rsi, sizeof(mock_open_path));
        if (mock_reg_path(rsi) == mock_regtemp && (rbx != 0x22 || rcx || rdx != 0x12 || rdi))
            n_bad_ps2_file_regs++;
#ifdef WIN9X
        if (mock_reenter_open && rdx == 0x12) {
            mock_reenter_open = 0;
            pnp_ps2_regfile();
            mock_restore_during_export = pnp_ps2_restore();
        }
#endif
        *err = mock_open_fail || (mock_bad_open_path && !strcmp(mock_open_path, mock_bad_open_path));
        if (rdx == 0x12 && mock_temp_readonly) *err = 1;
        if (!*err && rdx == 0x12) {
            char *file = mock_reg_path(rsi);
            if (file) file[0] = 0;
        }
        regs->eax = *err ? 5 : 0x0F00;
        regs->ecx = rdx == 0x12 ? 2 : 1;
        return;
    }
    if (func == 0xD700) {
        if (rbx != 0x0F00 || rcx || rdx || rsi || rdi) n_bad_ps2_file_regs++;
        *err = mock_close_fail;
    }
    if (func == 0xD601 || func == 0xD603) {
        char *file = mock_reg_path(mock_open_path);
        u32 len = mock_short_write ? rcx - 1 : rcx;
        n_file_write++;
        if (rbx != 0x0F00 || !rcx || rdx || !rsi || rdi) n_bad_ps2_file_regs++;
        if (file) {
            memcpy(file, rsi, MIN(len, sizeof(mock_regtemp) - 1));
            file[MIN(len, sizeof(mock_regtemp) - 1)] = 0;
        }
        *err = mock_write_fail;
        regs->eax = *err ? 5 : func;
        regs->ecx = len;
        return;
    }
    if (func == 0x4300 || func == 0x4301 || func == 0x4100 || func == 0x5600) {
        char *source = mock_reg_path(rsi);
        if (func == 0x4300 && source == mock_regpre) n_pre_attributes++;
        if (!source || !source[0]) {
            *err = 1;
            regs->eax = 2;                  /* file not found */
            return;
        }
        if (func == 0x4301 && source == mock_regtemp && !rcx) mock_temp_readonly = 0;
        if (func == 0x4100) {
            if (source == mock_regtemp && mock_temp_readonly) {
                *err = 1;
                regs->eax = 5;
                return;
            }
            source[0] = 0;
        }
        if (func == 0x5600) {
            char *dest = rdx ? mock_reg_path((const char *)rdx) : NULL;
            if (rbx || rcx || !rdx || rdi) n_bad_ps2_file_regs++;
            if (!dest || dest[0] || (mock_promote_fail && source == mock_regtemp) ||
                (mock_rollback_fail && source == mock_regprevious)) {
                *err = 1;
                regs->eax = 5;              /* access denied */
                return;
            }
            if (!(mock_rename_no_file && source == mock_regtemp)) {
                strcpy(dest, source);
                source[0] = 0;
            }
        }
        regs->eax = 0;
        return;
    }
    if (func == DDK_R0_GETFILESIZE) {
        const char *file = mock_reg_path(mock_open_path);
        const char *name = "SYSTEM.INI";
        size_t len = strlen(mock_open_path), name_len = strlen(name);
        if (rbx != 0x0F00 || rcx || rdx || rsi || rdi) n_bad_ps2_file_regs++;
        if (file) regs->eax = mock_reg_size(file);
        else if (len > name_len && mock_open_path[len - name_len - 1] == '\\' &&
                 !strcmp(mock_open_path + len - name_len, name))
            regs->eax = (u32)n_sysini;
        else {
            *err = 1;
            regs->eax = 6;   /* invalid handle */
        }
        return;
    }
    if (func == DDK_R0_READFILE || func == 0xD602) {
        const char *file = mock_reg_path(mock_open_path);
        regs->eax = func;
        if (file) {
            u32 len = mock_reg_size(file);
            if (mock_ps2_short_read && rdx) {
                regs->ecx = 0;
            } else if (rdx < len) {
                u32 count = MIN(rcx, len - rdx);
                if (mock_ps2_read_chunk) count = MIN(count, mock_ps2_read_chunk);
                memcpy((void *)rsi, file + rdx, count);
                regs->ecx = count;
            } else {
                /* Win98 SE can leave ECX at the requested count at EOF. */
                regs->ecx = rcx;
            }
            if ((mock_ps2_overread_count == 1 && !rdx) ||
                (mock_ps2_overread_count == 2 && rdx)) {
                regs->ecx = rdx ? (u32)-1 : rcx + 1;
                mock_ps2_overread_count = 0;
            }
        } else {                            /* read mock_sysini */
            u32 len = (u32)n_sysini;
            n_file_reads++;
#ifdef PKG_HID
            if (hid_test_during_ini_read) {
                void (*hook)(void) = hid_test_during_ini_read;
                hid_test_during_ini_read = NULL;
                hook();
            }
#endif
            if (rdx >= len || rcx > len - rdx) n_sysini_outside_reads++;
            if (rdx >= mock_read_fail_at) {
                *err = 1;
                regs->eax = 5;
            } else if (rdx >= mock_sysini_zero_at) {
                regs->ecx = 0;
            } else if (rdx < len) {
                regs->ecx = MIN(rcx, len - rdx);
                memcpy((void *)rsi, mock_sysini + rdx, regs->ecx);
                if (!rdx && mock_overread_count) regs->ecx++;
            } else {
                /* At EOF the service can leave ECX unchanged and copy nothing. */
                regs->ecx = rcx;
            }
        }
        return;
    }
    regs->eax = *err ? 5 : 0;                /* close */
}

/* ---- CPU / port I/O helpers (core.h's #pragma aux bodies, replaced for the host) ---- */
int __cdecl cpu_has_tsc(void) { return mock_tsc; }
u32 __cdecl cpu_rdtsc_lo(void)
{
#ifdef PKG_HID
    if (clock_tracks_time) return mock_systime * 2000UL;
    if (!mock_tsc_step && ++mock_stalled_tsc_reads > 2048) return ++mock_rdtsc;
    mock_rdtsc += mock_tsc_step;
#else
    mock_rdtsc += 1000;
#endif
    return mock_rdtsc;
}
u64 __cdecl cpu_rdtsc64(void) { mock_rdtsc += 1000; return mock_rdtsc; }
#ifdef PKG_HID
static void (*diag_after_unlock)(void);
static int mock_log_uart, mock_log_uart_writes, mock_log_uart_mask;
static int serial_irq_on_restore;
static void serial_test_irq(void);
static const u8 *diag_caller;
static unsigned diag_caller_size, diag_locked_writes;
/* The caller's output as it stood when the lock was taken. */
static u8 diag_caller_shadow[RDCH_HEAD_SIZE + 16384 + RDCH_LG_SIZE + 1];

static void check_diag_caller(void)
{
    unsigned i;
    for (i = 0; i < diag_caller_size; i++) {
        if (diag_caller[i] != diag_caller_shadow[i]) {
            ++diag_locked_writes;
            return;
        }
    }
}
#endif

u32 irq_save(void)
{
    unsigned depth = mock_irq_mask;
#ifdef PKG_HID
    if (!mock_irq_mask && diag_caller)
        memcpy(diag_caller_shadow, diag_caller, diag_caller_size);
#endif
    ++mock_irq_mask;
    return depth ? depth : 0x200;
}
void irq_restore(u32 f)
{
#ifdef PKG_HID
    /* The lock must not have written the caller's output. */
    if (mock_irq_mask && diag_caller) check_diag_caller();
#endif
    mock_irq_mask = (int)(f & ~0x200UL);
#ifdef PKG_HID
    if (!mock_irq_mask && diag_after_unlock) diag_after_unlock();
    if (!mock_irq_mask && hid_test_restore) hid_test_restore();
    if (!mock_irq_mask && serial_irq_on_restore == 2) {
        serial_irq_on_restore = 0;
        serial_test_irq();
    }
#endif
}
void cpu_pause(void) { }
static int kbc_partial, kbc_failure, kbc_buffered, kbc_enabled, kbc_request;
static int kbc_ccb_ready, kbc_ccb, kbc_ccb_writes;
static u32 kbc_busy_reads;
#ifdef PKG_HID
static int kbc_late_key, kbc_second_key, kbc_second_pending, kbc_reply_wait;
static int kbc_confirmation_key, kbc_confirmation_delay, kbc_confirmation_pending;
static int kbc_interleave_aux;
static unsigned mock_serial_bytes, mock_serial_masked, mock_serial_polls;
static int mock_serial_watch;
static char mock_serial_output[2048];

/* Channel 0 of the interval timer, driven by the time each port cycle takes. */
static u32 mock_port_ns, mock_pit_ns, mock_time_ns, mock_pit_period, mock_port80_reads;
static u32 mock_port_stall_at, mock_port_stall_ns, mock_pit_first, mock_pit_longest;
static u16 mock_pit_latch;
static int mock_pit_odd, mock_pit_mode, mock_pit_status, mock_pit_high, mock_pit_unlocked, mock_pit_writes;

static void mock_port_cycle(u16 port)
{
    if (!mock_port_ns) return;
    if (port == 0x80 && ++mock_port80_reads == mock_port_stall_at) mock_time_ns += mock_port_stall_ns;
    mock_time_ns += port == 0x40 || port == 0x43 ? mock_pit_ns : mock_port_ns;
    if (port == 0x40 && !mock_irq_mask) ++mock_pit_unlocked;
    /* interrupts are off from the status latch to the last timer read */
    if (port == 0x40 && mock_time_ns - mock_pit_first > mock_pit_longest)
        mock_pit_longest = mock_time_ns - mock_pit_first;
}

static void mock_pit_command(u8 v)
{
    u32 clocks = (u32)((double)mock_time_ns * 1.193182 / 1000.0);

    if (v == 0xE2) {
        mock_pit_status = 1;
        mock_pit_first = mock_time_ns;
    }
    else if (v == 0) {
        if (mock_pit_mode == 3) clocks *= 2;
        mock_pit_latch = mock_pit_mode ? (u16)(mock_pit_period - clocks % mock_pit_period) : (u16)0x1234;
        mock_pit_high = 0;
    } else ++mock_pit_writes;
}

static u8 mock_pit_read(void)
{
    if (mock_pit_status) {
        mock_pit_status = 0;
        return (u8)((0x30 | (mock_pit_mode << 1)) ^ mock_pit_odd);
    }
    mock_pit_high = !mock_pit_high;
    return (u8)(mock_pit_high ? mock_pit_latch : mock_pit_latch >> 8);
}
#endif

u8 inb(u16 port)
{
#ifdef PKG_HID
    mock_port_cycle(port);
    if (mock_port_ns && port == 0x40) return mock_pit_read();
    if (port == 0x60 || port == 0x64) ++mock_kbc_port_access;
    if (mock_serial_watch && port == 0x3FD) {
        ++mock_serial_polls;
        if (mock_irq_mask) ++mock_serial_masked;
        return 0x20;
    }
    if (port == 0x64 && !mock_aux_status && mock_aux_ccb_pending) {
        if (mock_aux_ccb_delay) {
            --mock_aux_ccb_delay;
        } else {
            mock_aux_ccb_pending = 0;
            mock_aux_status = 1;
            mock_aux_data = mock_aux_ccb;
        }
    }
    if (mock_aux_status && port == 0x64) return (u8)mock_aux_status;
    if (mock_aux_status && port == 0x60) {
        if (!mock_irq_mask && mock_context == 1) ++mock_aux_unlocked;
        if (mock_irq_mask && (mock_aux_status & 0x20)) ++mock_aux_locked_reads;
        if (mock_aux_burst) --mock_aux_burst;
        else mock_aux_status = 0;
        mock_aux_reads++;
        return (u8)mock_aux_data;
    }
#endif
    if (!kbc_partial) return 0;
    if (port == 0x60) {
        if (kbc_buffered) {
            u8 byte = (u8)kbc_buffered;
            kbc_buffered = 0;
            return byte;
        }
#ifdef PKG_HID
        if (kbc_second_pending) {
            kbc_second_pending = 0;
            return (u8)kbc_second_key;
        }
        if (kbc_confirmation_pending && !kbc_ccb_ready) {
            kbc_confirmation_pending = 0;
            return (u8)kbc_confirmation_key;
        }
#endif
        kbc_ccb_ready = 0;
        /* Leave IBF busy through the closing sample after the 60 quiet polls. */
        if (kbc_failure == 2 && kbc_request == 2) kbc_busy_reads = 50061;
        return (u8)kbc_ccb;
    }
    if (port == 0x64) {
        if (kbc_buffered) return 1;
#ifdef PKG_HID
        if (kbc_second_pending) return 1;
        if (kbc_ccb_ready && kbc_reply_wait) {
            --kbc_reply_wait;
            return 0;
        }
        if (!kbc_ccb_ready && kbc_confirmation_pending) {
            if (!kbc_confirmation_delay) return 1;
            --kbc_confirmation_delay;
            return 0;
        }
#endif
        if (kbc_ccb_ready) return 1;
        if (kbc_busy_reads) {
            kbc_busy_reads--;
            return 2;
        }
    }
    return 0;
}
u16 inw(u16 port) { (void)port; return 0; }
u32 inl(u16 port) { (void)port; return 0; }
void outb(u16 port, u8 v)
{
#ifdef PKG_HID
    mock_port_cycle(port);
    if (mock_port_ns && port == 0x43) mock_pit_command(v);
    if (mock_port_ns && port == 0x40) ++mock_pit_writes;
    if (port == 0x60 || port == 0x64) ++mock_kbc_port_access;
    if (mock_log_uart && port == 0x3F8) {
        ++mock_log_uart_writes;
        mock_log_uart_mask = mock_irq_mask;
    }
    if (mock_serial_watch && port == 0x3F8) {
        if (mock_serial_bytes < sizeof(mock_serial_output))
            mock_serial_output[mock_serial_bytes] = (char)v;
        ++mock_serial_bytes;
        if (mock_irq_mask) ++mock_serial_masked;
    }
    if (port == 0x64 && !kbc_partial && mock_aux_ccb >= 0) {
        if (v == 0x20 && !mock_aux_status) {
            mock_aux_ccb_pending = 1;
            ++mock_aux_ccb_reads;
            if (mock_aux_key >= 0) {
                mock_aux_status = 1;
                mock_aux_data = mock_aux_key;
            }
        }
    }
#endif
    if (!kbc_partial) return;
    if (port == 0x60) {
        kbc_ccb = v;
        kbc_ccb_writes++;
        if (kbc_failure >= 4 && kbc_failure <= 5 && kbc_ccb_writes == 1)
            kbc_busy_reads = kbc_failure == 4 ? 50001 : 100002;
        return;
    }
    if (port != 0x64) return;
    if (v == 0xAD) {
        kbc_enabled = 0;
        kbc_buffered = 0x9E;
        /* The flush reads status twice before the command wait begins. */
        kbc_busy_reads = kbc_failure == 0 ? 50002 : 0;
    }
    if (v == 0x20) {
        kbc_request++;
#ifdef PKG_HID
        if (kbc_request == 1) {
            kbc_buffered = kbc_late_key;
            kbc_second_pending = kbc_second_key != 0;
        } else if (kbc_request == 2) {
            kbc_confirmation_pending = kbc_confirmation_key != 0;
            if (kbc_interleave_aux) {
                mock_aux_status = 0x21;
                mock_aux_data = 0xA5;
            }
        }
#endif
        kbc_ccb_ready = kbc_failure >= 2;
    }
    if (v == 0x60 && kbc_failure == 3) {
        kbc_failure = 6;    /* only the first command-byte data write times out */
        kbc_busy_reads = 50001;
    }
    if (v == 0xAE) kbc_enabled = 1;
}
void outw(u16 port, u16 v) { (void)port; (void)v; }
void outl(u16 port, u32 v) { (void)port; (void)v; }

/* ---- library ---- */
void mouse_speed(int *dx, int *dy) { (void)dx; (void)dy; }
static int n_mouse_driven_log, n_mouse_released_log;
static int n_ps2_open_logs, n_ps2_path_logs, n_ps2_cannot_write_logs;
static u32 ps2_logged_failure_total;
static int n_ps2_publish_fail_logs, n_ps2_write_register_logs;
static const char *const ps2_pre_log_formats[] = {
    "pnp: PLATPS %s attr got=%lx err=%lx\n",
    "pnp: PLATPS %s keys n=%d id=%s driver=%s\n",
    "pnp: PLATPS %s open err=%lx\n",
    "pnp: PLATPS %s size=%lu read n=%lu err=%lx close=%lx\n",
    "pnp: PLATPS %s parse exact=%d null=%d\n",
    "pnp: PLATPS %s return=%d stand_in=%d plat_loader=%d\n"
};
static unsigned n_ps2_pre_logs[ARRAY_SIZE(ps2_pre_log_formats)], n_ps2_read_return_logs;
void kprintf(const char *fmt, ...)
{
    va_list ap;
    unsigned i;
#ifdef PKG_HID
    char line[200];
    const char *byte;

    if (mock_irq_mask || !strcmp(fmt, "%s")) ++log_printf_calls;
    va_start(ap, fmt);
    vsprintf(line, fmt, ap);
    va_end(ap);
    for (byte = line; *byte; ++byte) {
        mock_winlib_ring[mock_winlib_pos++ % sizeof(mock_winlib_ring)] = *byte;
        if (dbg_level && mock_serial_watch) plat_putc(*byte);
    }
#endif
    if (!strcmp(fmt, "vxd: mouse driven by PLAT\n")) n_mouse_driven_log++;
    if (!strcmp(fmt, "vxd: mouse released\n")) n_mouse_released_log++;
    va_start(ap, fmt);
    if (!strcmp(fmt, "vxd: state %lx after %d tries, starting\n")) {
        n_wait_limit_logs++;
        wait_limit_state = va_arg(ap, u32);
        wait_limit_tries = va_arg(ap, int);
    }
    if (!strcmp(fmt, "pnp: PLATPS %s err=%lx res=%lx\n")) {
        const char *step = va_arg(ap, const char *);
        if (!strcmp(step, "open temp")) n_ps2_open_logs++;
        if (!strcmp(step, "publish check failed")) {
            u32 err = va_arg(ap, u32);
            u32 result = va_arg(ap, u32);
            if (err == 1 && result == 2) n_ps2_publish_fail_logs++;
        }
    }
    if (!strcmp(fmt, "pnp: PLATPS %04lX cf=%lu eax=%lx ecx=%lx\n")) {
        u32 func = va_arg(ap, u32);
        u32 carry = va_arg(ap, u32);
        u32 eax = va_arg(ap, u32);
        u32 ecx = va_arg(ap, u32);
        if (func == 0xD601 && !carry && eax == 0xD601 && ecx && ecx < PS2_REG_MAX)
            n_ps2_write_register_logs++;
    }
    if (!strcmp(fmt, "pnp: PLATPS %s=%s\n")) n_ps2_path_logs++;
    if (!strcmp(fmt, "pnp: cannot write %s\n")) n_ps2_cannot_write_logs++;
    if (!strcmp(fmt, "pnp: PLATPS.REG write failed %lu times\n"))
        ps2_logged_failure_total = va_arg(ap, u32);
    if (!strcmp(fmt, "pnp: PLATPS %s read off=%lu want=%lu got=%lu err=%lx\n") &&
        !strcmp(va_arg(ap, const char *), "PRE"))
        n_ps2_read_return_logs++;
    for (i = 0; i < ARRAY_SIZE(ps2_pre_log_formats); i++) {
        if (strcmp(fmt, ps2_pre_log_formats[i])) continue;
        if (!strcmp(va_arg(ap, const char *), "PRE")) n_ps2_pre_logs[i]++;
        break;
    }
    va_end(ap);
    if (!verbose) return;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}
int ksnprintf(char *buf, u32 n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(buf, (size_t)n, fmt, ap);
    va_end(ap);
    return r;
}
void strlcpy(char *d, const char *s, u32 n)
{
    if (n) { while (--n && *s) *d++ = *s++; *d = 0; }
}
void strlcat(char *d, const char *s, u32 n)
{
    while (*d && n) { d++; n--; }
    while (--n && *s) *d++ = *s++;
    *d = 0;
}

/* The existing VxD tests script core results. The I2C interface cases
   switch to the real core, with the same mock VMM and CONFIGMG. */
static int real_i2c;
static int real_core_init(struct core_params *p);
static int real_core_pnp_start(struct pcidev *d);
static int real_core_pnp_stop(u32 bdf, int hw);
static void real_core_pnp_suspend(u32 bdf);
static void real_core_poll(void);
static void real_core_shutdown(int how);
static void real_core_suspend(void);
static void real_core_resume(void);

#ifdef PKG_HID
static int mock_hid_core_start;
#endif

int core_init(struct core_params *p)
{
    if (real_i2c) return real_core_init(p);
#ifdef PKG_HID
    if (mock_hid_core_start) hid_i2c_core_start();
#endif
    n_core_init++;
    return 0;
}
static int mock_pci_reject, mock_i2c;
static u32 mock_start_cm_func, mock_start_cm_dn;
static int mock_start_cm_restart;
static int pci_result[4], pci_starts[4], pci_hw_stops[4], pci_sw_stops[4], pci_live[4];
int i2c_pci_class(const struct pcidev *p)
{
    /* the rule of dwi2c.c: class 0C80h, or Intel 1180h with a listed id (here 31AC) */
    if (p->sub != 0x80) return 0;
    return p->cls == 0x0C || (p->cls == 0x11 && p->vendor == 0x8086 && p->device == 0x31AC);
}
int core_pnp_start(struct pcidev *d)
{
    int i = (int)PCI_BDF(d) - 0xA8;
    if (real_i2c) return real_core_pnp_start(d);
    if (mock_pci_reject) return -2;
    if (mock_i2c && i >= 0 && i < 4) {
        pci_starts[i]++;
#ifdef WIN9X
        if (mock_start_cm_func) {
            u32 func = mock_start_cm_func;
            mock_start_cm_func = 0;
            vxd_cmconfig(func, 0, mock_start_cm_dn, 0, 0);
            if (mock_start_cm_restart)
                vxd_cmconfig(DDK_CONFIG_START, 0, mock_start_cm_dn, 0, 0);
        }
#endif
        if (pci_result[i] < 0) return -1;
        pci_live[i] = 1;
        return pci_result[i];
    }
    n_pci_started++;
    return 0;
}
static int mock_stop_owner(u32 bdf, int hw)
{
    int i = (int)bdf - 0xA8;
    if (!mock_i2c || i < 0 || i >= 4) return 1;
    if (hw) pci_hw_stops[i]++;
    else pci_sw_stops[i]++;
    pci_live[i] = 0;
    return 1;
}
int core_pnp_stop(u32 bdf, int hw)
{
    return real_i2c ? real_core_pnp_stop(bdf, hw) : mock_stop_owner(bdf, hw);
}
void core_pnp_suspend(u32 bdf)
{
    if (real_i2c) real_core_pnp_suspend(bdf);
    else mock_stop_owner(bdf, 0);
}
static int n_core_poll, n_core_shutdown, n_core_resume;
static void (*during_core_poll)(void);
#ifdef PKG_HID
static int mock_serial_poll_tick;
void sertouch_tick(void);
#endif
static int expect_pci_retired, polled_stale_pci;
void core_poll(void)
{
    if (real_i2c) {
        real_core_poll();
        return;
    }
    if (expect_pci_retired && pci_live[0]) polled_stale_pci++;
    if (mock_smb_live && mock_gone_pci) polled_stale_smb++;
    n_core_poll++;
#ifdef PKG_HID
    if (mock_serial_poll_tick) sertouch_tick();
#endif
    if (during_core_poll) during_core_poll();
}
#if defined(PKG_HID) && defined(WIN9X)
static int n_core_poll_input, use_production_input_poll;
static void (*during_core_poll_input)(void);
int input_poll_dispatch(void);
int core_poll_input(void)
{
    if (use_production_input_poll) return input_poll_dispatch();
    n_core_poll_input++;
    if (during_core_poll_input) during_core_poll_input();
    return 1;
}
#endif
int core_irq(int irq) { (void)irq; return 0; }
int core_api(struct winapireq *r) { (void)r; return 0; }
void core_shutdown(int how)
{
    int i;
    (void)how;
    if (real_i2c) {
        real_core_shutdown(how);
        return;
    }
    if (crit_depth) n_hw_under_crit++;
    n_core_shutdown++;
    if (mock_i2c)
        for (i = 0; i < 4; i++)
            if (pci_live[i]) mock_stop_owner(0xA8 + i, 1);
}
void core_suspend(void)
{
    if (real_i2c) real_core_suspend();
    else {
#ifdef PKG_HID
        if (mock_hid_core_start) hid_i2c_core_suspend();
#endif
        core_shutdown(0);
    }
}
#if defined(PKG_HID) && defined(WIN9X)
static int mock_smb_recover;
int smbtp_appy_wanted(void) { return mock_smb_recover; }
#endif
static int mock_lose_timer_on_resume;
void __cdecl vxd_timer(u32 vm, struct crs *c);
void core_resume(void)
{
    if (crit_depth) n_hw_under_crit++;
    if (real_i2c) {
        real_core_resume();
        return;
    }
    n_core_resume++;
#ifdef PKG_HID
    if (mock_hid_core_start) hid_i2c_core_start();
#endif
    if (mock_lose_timer_on_resume) {
        mock_timeout_fail = 1;
        vxd_timer(VMH, &fakecrs);
    }
}

/* ---- PCI / options ---- */
int pci_fill(struct pcidev *d, int bus, int dev, int fn)
{
    if (mock_pci_refresh_fail) return -1;
    memset(d, 0, sizeof(*d));
    d->bus = (u8)bus;
    d->dev = (u8)dev;
    d->fn = (u8)fn;
    d->vendor = 0x8086;
    d->device = mock_pci_device ? mock_pci_device : 0x1234;
    if (mock_smb_enforce && PCI_BDF(d) == mock_smb_bdf) {
        d->cls = 0x0C;
        d->sub = 5;
    }
    if (mock_i2c && !bus && dev == 0x15 && fn < 4) {
        d->cls = 0x0C;
        d->sub = 0x80;
        d->bar[0] = mock_pci_bar[fn];
    }
    return 0;
}

static void (*snapshot_at_pci_read)(void);

u32 pci_rd32(int bus, int dev, int fn, int off)
{
    if (!off && snapshot_at_pci_read) snapshot_at_pci_read();
    if (mock_smb_enforce && !bus && dev == 31 && fn == 4 && off == 0x20)
        return (u32)mock_smb_bar | 1;
    return 0;
}
#define hostopt_parse parse_real_options
#include "hostopt.c"
#undef hostopt_parse
static char mock_parsed_options[1024];

void hostopt_parse(const char *s)
{
    strlcpy(mock_parsed_options, s, sizeof(mock_parsed_options));
    parse_real_options(s);
}

/* ---- 8042 / touchpad module services (ps2.c uses these) ---- */
static int mock_aux_cmd(u8 c) { (void)c; return 0; }
static int mock_kbc_read(u32 ms) { (void)ms; return -1; }
const struct ps2io kbc_io = { mock_aux_cmd, mock_kbc_read };
#define kbc_io real_kbc_io
#define kbc_begin real_kbc_begin
#define kbc_end real_kbc_end
int real_kbc_read(int aux, u32 ms);
#define kbc_read real_kbc_read
#define aux_cmd real_aux_cmd
#include "../../core/ps2/dos9x/kbc.c"
#undef aux_cmd
#undef kbc_read
#undef kbc_end
#undef kbc_begin
#undef kbc_io
int kbc_begin(u8 *ccb)
{
    u32 systime = mock_systime;
    (void)ccb;
    if (crit_depth) n_hw_under_crit++;
    *ccb = 0x32;
    n_kbc_begin++;
    kbc_core_initialized = n_core_init != 0;
    plat_ms();
    kbc_clock_calibrated = systime == mock_systime;
    if (mock_kbc_ambiguous) {
        mock_kbc_ambiguous--;
        return KBC_CCB_AMBIGUOUS;
    }
    return kbc_partial ? real_kbc_begin(ccb) : mock_kbc_begin;
}
void kbc_end(u8 ccb, int aux_int) { (void)ccb; (void)aux_int; }
#ifdef PKG_HID
static int mock_pad_protocol_fallback;
#endif
static int mock_reset_tail;

int kbc_read(int aux, u32 ms)
{
    if (aux && mock_reset_tail) {
        if (ms == 1000) return 0xAA;
        if (ms == 30) {
            mock_reset_tail = 0;
            return 0;
        }
    }
#ifdef PKG_HID
    if (mock_pad_protocol_fallback && aux) return ms == 1000 ? 0xAA : 0;
#endif
    if (aux && ms == 100) return 0;
    return -1;
}
static int mock_smb_pad, mock_f4_fail, mock_ccb_enable_fail, n_smb_stop, n_pad_off;
int aux_cmd(u8 c)
{
#ifdef PKG_HID
    ++mock_ps2_aux_commands;
    if (c == 40) ++mock_aux_rate_40;
#endif
    mock_reset_tail = c == 0xFF;
    if (mock_reset_tail) n_mouse_reset++;
    if (c == 0xF4 && mock_ccb_enable_fail) kbc_busy_reads = 50001;
    return c == 0xF4 && mock_f4_fail ? -1 : 0;
}
u8 ps2tp_noscroll, ps2tp_noask;
int ps2tp_no_scroll(int middle) { (void)middle; return ps2tp_noscroll; }
#include "../../core/ps2/tpoint.h"
TP_SETTINGS ps2tp_stick_cfg;          /* ps2tp.c */
int ps2tp_enable(void) { return !aux_cmd(0xF4); }
static int mock_stick_found;
int ps2tp_stick_found(void) { return mock_stick_found; }

/* The FocalTech gate has its own fixture; here the devices are open. */
static int n_new_device;
unsigned char ps2tp_gate(void) { return 1; }
int ps2tp_gate_open(void) { return 1; }
void ps2tp_new_device(void) { n_new_device++; }
int ps2tp_bare(const struct ps2io *io) { (void)io; return -1; }
void ps2tp_set_abs(void (*out)(int x, int y, int dz, int dw, int buttons)) { (void)out; }
int ps2tp_prepare(const struct ps2io *io)
{
    (void)io;
    return (!aux_cmd(0xF5) || !aux_cmd(0xF5)) && !aux_cmd(0xF6);
}

int ps2tp_restore(const struct ps2io *io)
{
    (void)io;
    return !aux_cmd(0xFF);
}

int ps2tp_probe(const struct ps2io *io, void (*out)(int dx, int dy, int dz, int dw, int buttons))
{
    (void)io; (void)out;
#ifdef PKG_HID
    if (mock_pad_protocol_fallback)
        hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_PROTOCOL, RDCH_REASON_PS2_PROTOCOL,
                        0, RDCH_PROTOCOL_SYNAPTICS, 0, RDCH_RF_F_FALLBACK, 0, 0);
    if (mock_smb_pad) hid_diag_probe(HID_PS2_DIAG)->protocol = RDCH_PROTOCOL_SYNAPTICS;
#endif
    return mock_smb_pad;
}
int ps2tp_kind(u8 *smbaddr) { *smbaddr = mock_smb_pad ? 0x2C : 0; return mock_smb_pad; }
static int mock_pad_off_masked;
void ps2tp_off(void)
{
    n_pad_off++;
    mock_pad_off_masked = mock_irq_mask;
}
#ifdef PKG_HID
int ps2tp_poll_rate(void) { return 0; }
u32 __cdecl vtd_minimum(void) { return mock_vtd_minimum; }
int __cdecl vtd_begin_period(u32 ms)
{
    if (mock_irq_mask) ++mock_vtd_bad_context;
    if (ms == 1) ++mock_vtd_begin;
    return !mock_vtd_fail;
}
void __cdecl vtd_end_period(u32 ms)
{
    if (mock_irq_mask) ++mock_vtd_bad_context;
    if (ms == 1) ++mock_vtd_end;
}
u32 __cdecl vtd_current_period(void) { return 55; }
#endif
const char *ps2tp_name(void) { return "none"; }
void ps2tp_byte(u8 b) { (void)b; }
int smbtp_start(int kind, u8 addr, void (*out)(int dx, int dy, int dz, int dw, int buttons))
{
    (void)kind; (void)addr; (void)out;
    if (mock_ccb_enable_fail) kbc_busy_reads = 50001;
    mock_smb_live = mock_smb_pad && !mock_smb_reject &&
                    (!mock_smb_enforce || plat_smbus_allowed(mock_smb_bdf, mock_smb_bar));
    return mock_smb_live ? 0 : -1;
}
void smbtp_stop(void) { n_smb_stop++; mock_smb_live = 0; }
int smbtp_active(void) { return mock_smb_live; }
int smbtp_reached(void) { return 0; }
void smbtp_retire_owner(u32 bdf)
{
    if (bdf == mock_smb_bdf) mock_smb_live = 0;
}

/* ---- the callback thunks of vxdent.asm ---- */
void __cdecl thk_timer(void) { }
void __cdecl thk_event(void) { }
void __cdecl thk_keyretry(void) { }
void __cdecl thk_vmevent(void) { }
#if defined(PKG_HID) && defined(WIN9X)
void __cdecl thk_mousekeys(void) { }
void __cdecl thk_vmgated(void) { }
#endif
void __cdecl thk_v86api(void) { }
void __cdecl thk_int15(void) { }
void __cdecl thk_pnpbatch(void) { }
void __cdecl thk_dispatch_poll(void) { }
void __cdecl thk_dispatch_batch(void) { }
void __cdecl thk_hwint(void) { }
void __cdecl thk_cmconfig(void) { }
void __cdecl thk_cmenum(void) { }
void __cdecl thk_appy(void) { }

/* ---- the drivers under test ---- */
static void (*after_image_check)(void), (*after_exit_reservation)(void);

static int checked_image_busy(void)
{
    int busy = i2cif_image_busy();
    if (!busy && after_image_check) {
        void (*hook)(void) = after_image_check;
        after_image_check = NULL;
        hook();
    }
    return busy;
}

static int reserved_image_exit(void)
{
    int reserved = i2cif_reserve_exit();
    if (reserved && after_exit_reservation) {
        void (*hook)(void) = after_exit_reservation;
        after_exit_reservation = NULL;
        hook();
    }
    return reserved;
}

#define i2cif_image_busy checked_image_busy
#define i2cif_reserve_exit reserved_image_exit
#ifdef PKG_HID
void log_init(void);
#include "../../core/diag/rdchdiag.c"
#include "../../core/diag/hidlog.c"
#include "hidlog.c"
static void (*snapshot_at_copy)(void);

static rdch_u32 snapshot_fixture_write(rdch_u8 *dst, rdch_u32 size,
    const struct rdch_snapshot *snapshot, const struct rdch_snapshot_block *blocks,
    unsigned count)
{
    if (snapshot_at_copy) snapshot_at_copy();
    return rdch_snapshot_write(dst, size, snapshot, blocks, count);
}

static void *snapshot_caller;
static void (*snapshot_at_caller)(void);

static void *snapshot_fixture_memcpy(void *dst, const void *src, size_t size)
{
    if (dst == snapshot_caller && snapshot_at_caller) snapshot_at_caller();
    return memcpy(dst, src, size);
}

#define memcpy snapshot_fixture_memcpy
#define rdch_snapshot_write snapshot_fixture_write
#include "sertouch.h"
static unsigned serial_opens, serial_events, serial_controls, serial_stops;
static int serial_test_due, serial_test_serving;
static u32 serial_code, serial_own_opts, serial_platform_opts;
static int serial_enter = 1, serial_legacy, serial_ctrl_held, serial_stop_blocked;
static int serial_real_stop, serial_real_io;
static int real_sertouch_serving(void);
static void real_sertouch_init(void);
static int real_sertouch_configured(void);
static int real_sertouch_open(u32 own, u32 platform, int legacy, int options_known, int new_arrival);
static void real_sertouch_event(void);
static unsigned serial_lock_attempts;
static int real_sertouch_stop(void);
static void real_sertouch_owe_release(void);
static int real_sertouch_release_pending(void);
static void real_sertouch_release(void);
static int real_sertouch_options_due(void);
static int real_sertouch_expire_options_wait(void);
static int hid_core_pointer_enter(void);
static void hid_core_pointer_leave(void);
int core_pointer_enter(void)
{
    int acquired;
    if (serial_irq_on_restore == 1) {
        serial_irq_on_restore = 0;
        serial_test_irq();
    }
    ++serial_lock_attempts;
    acquired = serial_enter && hid_core_pointer_enter();
    if (serial_irq_on_restore == 3) serial_irq_on_restore = 2;
    return acquired;
}
int real_sertouch_due(u32 now);
int sertouch_due(u32 now) { return serial_real_io ? real_sertouch_due(now) : serial_test_due; }
void sertouch_owe_release(void) { if (serial_real_io) real_sertouch_owe_release(); }
int sertouch_release_pending(void) { return serial_real_io && real_sertouch_release_pending(); }
void sertouch_release(void) { if (serial_real_io) real_sertouch_release(); }
int sertouch_options_due(void) { return serial_real_io && real_sertouch_options_due(); }
int sertouch_expire_options_wait(void) { return serial_real_io && real_sertouch_expire_options_wait(); }
int sertouch_serving(void) { return serial_real_io ? real_sertouch_serving() : serial_test_serving; }
void core_pointer_leave(void) { hid_core_pointer_leave(); }
void sertouch_init(void) { if (serial_real_io) real_sertouch_init(); }
static int real_sertouch_port_held(void);
int sertouch_port_held(void) { return serial_real_io && real_sertouch_port_held(); }
static int serial_test_configured;
int sertouch_configured(void) { return serial_real_io ? real_sertouch_configured() : serial_test_configured; }
int sertouch_open(u32 own, u32 platform, int legacy, int options_known, int new_arrival)
{
    ++serial_opens;
    serial_own_opts = own;
    serial_platform_opts = platform;
    serial_legacy = legacy;
    return !serial_real_io || real_sertouch_open(own, platform, legacy, options_known, new_arrival);
}
int sertouch_stop(void)
{
    ++serial_stops;
    if (serial_real_stop) return real_sertouch_stop();
    if (serial_stop_blocked) return 0;
    if (serial_ctrl_held) {
        const u8 release = 0x9d;
        serial_ctrl_held = 0;
        /* Model TouchHostReset's Ctrl break at the real keyboard queue. */
        plat_key(&release, 1);
    }
    return 1;
}
static void (*during_serial_event)(void);
void sertouch_event(void)
{
    ++serial_events;
    if (during_serial_event) during_serial_event();
    if (serial_real_io) real_sertouch_event();
}
int real_sertouch_reload(void);
int sertouch_reload(void) { return !serial_real_io || real_sertouch_reload(); }
u32 real_sertouch_control(u32 code, const void *in, u32 in_size,
                         void *out, u32 out_size, u32 *written, int defer_reload);
u32 sertouch_control(u32 code, const void *in, u32 in_size,
                    void *out, u32 out_size, u32 *written, int defer_reload)
{
    if (serial_real_io) return real_sertouch_control(code, in, in_size, out, out_size, written, defer_reload);
    ++serial_controls;
    serial_code = code;
    *written = SER_HEADER_SIZE;
    return 0;
}
#include "vxddiag.c"
#ifdef WIN9X
/* These fixtures are about delivery and lifetime, not calibration: the
 * serial screen counts as fitted (the fit gate is in tvxdcal.c). */
#define vxdcal_delivers vxdcal_fit_gate
#include "vxdcal.c"
#undef vxdcal_delivers
int vxdcal_delivers(unsigned index);
int vxdcal_delivers(unsigned index) { (void)index; return 1; }
#endif
#undef rdch_snapshot_write
#undef memcpy
#include "coexist.c"
static void *vxd_fixture_memset(void *dst, int byte, size_t size);
#define memset vxd_fixture_memset
#endif
#include <platvxd.c>
#include <screensink.c>
#if defined(PKG_HID) && defined(WIN9X)
/* One scheduler turn: the input event when it is queued (or nothing is),
   else the gated event. Each turn runs one of them. */
static void test_vmevent(u32 vm, struct crs *c)
{
    if (m_gpending && !m_pending) vxd_vmgated(vm, c);
    else vxd_vmevent(vm, c);
}
#define vxd_vmevent test_vmevent
#define MOUSE_PENDING (m_pending || m_gpending)
#else
#define MOUSE_PENDING m_pending
#endif
#ifdef PKG_HID
#undef memset
static void *vxd_fixture_memset(void *dst, int byte, size_t size)
{
    /* The assembled host fixture has an empty BSS range. */
    if (dst == bss_begin) {
        hid_exit_closed = hid_unloading = hid_i2c_closing = 0;
        serial_exit = SERIAL_RUNNING;
        serial_ready = serial_init_pending = 0;
    }
    return memset(dst, byte, size);
}
#endif
#undef i2cif_reserve_exit
#undef i2cif_image_busy
#ifdef WIN9X
#include "pnp.c"
#include "pnpin.c"
#endif
#ifdef PKG_HID
#undef i2c_busy
#define vmm_set_timeout hid_aux_set_timeout
#define vmm_priority_event hid_aux_priority_event

static int aux_release_mask, aux_release_begins;
static void observed_release_aux_buttons(void)
{
    if (m_ps2_buttons) {
        aux_release_mask = mock_irq_mask;
        aux_release_begins = n_kbc_begin;
    }
    vxd_release_aux_buttons();
}
#define vxd_release_aux_buttons observed_release_aux_buttons
#endif
#define PS2_DOS9X
#define PS2_DOS9X_VXD
#include "../../core/ps2/mouse.c"
#include "../../core/ps2/tpoint.c"
#include "../../core/ps2/dos9x/ps2.c"
/* the stubbed pad is never gated, so the native reset watch is not reached */
void Ps2ResetWatch(PS2_RESET_WATCH *w, UCHAR b, ULONG now) { (void)w; (void)b; (void)now; }
BOOLEAN Ps2ResetSeen(PS2_RESET_WATCH *w, ULONG now) { (void)w; (void)now; return 0; }
#ifdef PKG_HID
#undef vxd_release_aux_buttons
#undef vmm_priority_event
#undef vmm_set_timeout
#endif

#ifdef PKG_HID
void __cdecl thk_ps2_aux_timer(void) { ps2_aux_timeout(); }
void __cdecl thk_ps2_aux_event(void) { ps2_aux_event(); }
#endif

#ifdef WIN9X
#ifdef PKG_HID
void __cdecl thk_hid_arrival(void) { hid_dispatch_arrival(); }
void __cdecl thk_hid_arrival_appy(u32 ref) { hid_arrival_at_appy(ref); }
void __cdecl thk_hid_retry(void) { hid_retry_timeout(); }
void __cdecl thk_hid_diag_retry(void) { hid_diag_retry_timeout(); }
void __cdecl thk_hid_diag_appy(u32 ref) { hid_diag_appy_write(ref); }
void __cdecl thk_serial_event(void) { vxd_serial_event(); }
void __cdecl thk_serial_appy(u32 ref) { vxd_serial_appy(ref); }
void __cdecl thk_hid_diag(void)
{
    if (!diag_events) return;
    retire_priority(mock_diag_events, &diag_events, mock_diag_events[0].handle);
    diag_in_event = 1;
    hid_flush_diagnostics();
    diag_in_event = 0;
}
#endif
void __cdecl thk_poll_appy(u32 ref) { vxd_poll_appy(ref); }
void __cdecl thk_batch_appy(u32 ref) { vxd_batch_appy(ref); }
void __cdecl thk_ps2_appy(u32 ref) { vxd_ps2_appy(ref); }
void __cdecl thk_restore_appy(u32 ref) { vxd_restore_appy(ref); }
#endif

/* Most cases ask what a poll does, not when it is due. */
static int paced_polls;

static void fire_timer(void)
{
#if defined(WIN9X) && defined(PKG_HID)
    if (!paced_polls) {
        appy_done_ms -= APPY_IDLE_MS;
        programs_end = 0;
    }
#endif
    mock_poll_timeout = 0;
    mock_context = 1;
    vxd_timer(vmm_cur_vm(), &fakecrs);
    mock_context = 0;
}

#ifdef WIN9X
static void fire_key_timer(void)
{
    if (!mock_key_timeout) return;
    mock_key_timeout = 0;
    mock_context = 1;
    vxd_keyretry();
    mock_context = 0;
}
#endif

static int fails, checks;

static void check(int ok, const char *what)
{
    checks++;
    if (ok) {
#ifdef PKG_HID
        if (verbose) printf("PASS: %s\n", what);
#endif
        return;
    }
    printf("FAIL: %s\n", what);
    fails++;
}

/* Capture the real register and flag state on both sides of a service call.
   The stack argument is for the cdecl arrival thunk; the PLAT service ignores it. */
struct service_frame { u32 edi, esi, ebp, esp, ebx, edx, ecx, eax, flags; };
extern void capture_service(u32 entry, u32 arg, struct service_frame *frames);
#pragma aux capture_service = "stc" "pushfd" "pushad" "push edx" "call eax" \
    "lea esp, [esp+4]" "pushfd" "pushad" \
    "mov edi, [esp+36]" "mov esi, esp" "mov ecx, 18" "cld" "rep movsd" \
    "add esp, 36" "popad" "popfd" \
    parm [eax] [edx] [edi]

#ifndef PKG_HID
static void check_plat_service_marker(u32 entry)
{
    struct service_frame frames[2];

    capture_service(entry, 0, frames);
    check(frames[0].eax == 0x0122 && frames[0].ecx == 0x80000013UL &&
          !(frames[0].flags & 1),
          "PlatGetVersion: EAX is 0122h and ECX is 80000013h with carry clear");
}

static void check_plat_pm_marker(void)
{
    fakecrs.eax = 0;
    fakecrs.ecx = 0;
    vxd_pmapi(VMH, &fakecrs);
    check(fakecrs.eax == 0x0122 && fakecrs.ecx == 0x80000013UL,
          "PLAT PM API function 0: EAX is 0122h and ECX is 80000013h");
}
#endif

#ifdef WIN9X
static void fire_batch_timeout(void)
{
    mock_batch_timeout = 0;
    mock_context = 1;
    vxd_pnpbatch(vmm_cur_vm(), &fakecrs);
    mock_context = 0;
}

static void dispatch_batch(void)
{
    if (batch_priority) {
        batch_priority = 0;
        mock_context = 2;
        vxd_dispatch_batch();
    }
    if (batch_appy) {
        void (__cdecl *fn)(u32) = batch_appy;
        batch_appy = NULL;
        mock_context = 3;
        fn(0);
    }
    mock_context = 0;
}

static void fire_batch(void)
{
    fire_batch_timeout();
    dispatch_batch();
}

static void dispatch_ps2(void)
{
    if (ps2_appy) {
        void (__cdecl *fn)(u32) = ps2_appy;
        ps2_appy = NULL;
        mock_context = 5;
        fn(0);
        mock_context = 0;
    }
}

#ifdef PKG_HID
static void dispatch_priority(struct mock_priority *events, unsigned *count,
                              void (__cdecl *fn)(void), u32 *handle)
{
    if (*count &&
        (!(events[0].flags & PEF_WAIT_FOR_STI) || !mock_irq_mask) &&
        (!(events[0].flags & PEF_WAIT_NOT_CRIT) || !crit_depth)) {
        int context = mock_context;
        retire_priority(events, count, events[0].handle);
        if (handle) *handle = 0;
        mock_context = 7;
        fn();
        mock_context = context;
    }
}

static void dispatch_serial_first(void)
{
    dispatch_priority(mock_serial_events, &mock_serial_priority, thk_serial_event, NULL);
}

static void dispatch_arrival_first(void)
{
    dispatch_priority(mock_arrival_event, &mock_arrival_count, thk_hid_arrival, &hid_arrival_priority);
    if (mock_arrival_appy) {
        void (__cdecl *fn)(u32) = mock_arrival_appy;
        int context = mock_context;
        mock_arrival_appy = NULL;
        mock_context = 7;
        fn(0);
        mock_context = context;
    }
}
#endif

static void dispatch_poll_priority(void)
{
    if (!poll_priority) return;
    poll_priority = 0;
    mock_context = 2;
    vxd_dispatch_poll();
    mock_context = 0;
}

static void dispatch_events(void)
{
#ifdef PKG_HID
    dispatch_arrival_first();
#endif
#if defined(PKG_HID) && defined(WIN9X)
    /* The 98 and Me input event runs on each tick, also with no client. */
    if (m_pending && input_event()) {
        mock_context = 2;
        vxd_vmevent(VMH, &fakecrs);
        mock_context = 0;
    }
    if (m_gpending) {
        mock_context = 2;
        vxd_vmgated(VMH, &fakecrs);
        mock_context = 0;
    }
#endif
    dispatch_poll_priority();
    if (poll_appy) {
        void (__cdecl *fn)(u32) = poll_appy;
        poll_appy = NULL;
        mock_context = 4;
        fn(0);
        mock_context = 0;
    }
#ifdef PKG_HID
    dispatch_serial_first();
#endif
    if (mock_global_queued || mock_version < 0x400) {
        mock_global_queued = 0;
        mock_context = 6;
        vxd_event(VMH, &fakecrs);
        mock_context = 0;
    }
}

static struct wincb cb_storage;

static void dispatch_global_event(void)
{
    dispatch_events();
}

static void reset_mocks(void)
{
#if defined(WIN9X) && defined(PKG_HID)
    memset(&kbdm, 0, sizeof(kbdm));
    kbd_hooked = key_rest = 0;
    mock_filter_hooked = mock_unhook_fails = 0;
#endif
    fakevm.high = 0;
    fakevm.client = (u32)&fakecrs;
    memset(&fakecrs, 0, sizeof(fakecrs));
    mock_systime = 0;
    mock_rdtsc = 0;
    mock_version = 0x400;
    mock_init_state = 0;
    mock_winsys = 0;
    mock_winusb = 0;
    mock_winmouse = 0;
    mock_virtualize_ok = 1;
    mock_hook_ok = 1;
    mock_unhook_ok = 1;
    mock_heap_fail = 0;
    mock_page_fail = 0;
    mock_kbc_begin = -1;
    mock_kbc_ambiguous = 0;
#if defined(PKG_HID) && defined(WIN9X)
    kernel_gone = 0;
    client_seen = input_due = m_keys_want = m_keys_pending = m_client_keys = 0;
    m_gpending = 0;
    /* The older I2C cases drive hid_i2c_poll as the only reader. */
    hid_i2c_set_event_input(0);
#endif
#ifdef PKG_HID
    hid_ps2_port_owned = hid_cm_plat_ps2 = hid_cm_foreign_ps2 = hid_cm_plat_smbus = 0;
    hid_cm_ps2_read = hid_cm_ps2_known = 0;
#endif
    n_force_default = 0;
    n_global_event = 0;
    n_priority_event = 0;
    n_set_timeout = 0;
    n_delivered = 0;
    memset(delivered, 0, sizeof(delivered));
    mock_config_dir[0] = 0;
    mock_sysini[0] = 0;
    n_sysini = 0;
}

/* A control message can arrive with cb still pointing into the previous session. */
static void test_control_before_bss_clear(void)
{
    cb = (struct wincb *)1;
    check(vxd_control(0x07, 0, 0, 0, 0) == 0, "early VM message ignores stale cb");
    check(vxd_control(0x03, 0, 0, 0, 0) == 0, "early non-VM message ignores stale cb");
    cb = NULL;
}

#ifndef PKG_HID
/* each WINUSB indicator alone turns the pointer, I2C and SMBus parts off */
static void test_coexistence(void)
{
    cb = &cb_storage;
    memset(&cb_storage, 0, sizeof(cb_storage));
    mock_winsys = 1;
    vxd_coexist_check();
    check((cb->opts & OPT_NOI2C) != 0, "WINUSB.SYS: OPT_NOI2C set");
    check((cb->opts2 & OPT2_NOPS2) != 0, "WINUSB.SYS: OPT2_NOPS2 set");
    check((cb->opts2 & OPT2_NOTP) != 0, "WINUSB.SYS: OPT2_NOTP set");
    check((cb->opts2 & OPT2_NOSMB) != 0, "WINUSB.SYS: OPT2_NOSMB set");
    mock_winsys = 0;

    memset(&cb_storage, 0, sizeof(cb_storage));
    mock_winusb = 1;
    vxd_coexist_check();
    check((cb->opts & OPT_NOI2C) != 0, "WINUSB VxD: OPT_NOI2C set");
    check((cb->opts2 & OPT2_NOPS2) != 0, "WINUSB VxD: OPT2_NOPS2 set");
    check((cb->opts2 & OPT2_NOTP) != 0, "WINUSB VxD: OPT2_NOTP set");
    check((cb->opts2 & OPT2_NOSMB) != 0, "WINUSB VxD: OPT2_NOSMB set");
    mock_winusb = 0;

    memset(&cb_storage, 0, sizeof(cb_storage));
    mock_winmouse = 1;
    vxd_coexist_check();
    check((cb->opts & OPT_NOI2C) != 0, "WINMOUSE.DRV: OPT_NOI2C set");
    check((cb->opts2 & OPT2_NOPS2) != 0, "WINMOUSE.DRV: OPT2_NOPS2 set");
    check((cb->opts2 & OPT2_NOTP) != 0, "WINMOUSE.DRV: OPT2_NOTP set");
    check((cb->opts2 & OPT2_NOSMB) != 0, "WINMOUSE.DRV: OPT2_NOSMB set");
    mock_winmouse = 0;

    memset(&cb_storage, 0, sizeof(cb_storage));
    vxd_coexist_check();
    check((cb->opts & OPT_NOI2C) == 0, "none: OPT_NOI2C stays clear");
    check((cb->opts2 & (OPT2_NOPS2 | OPT2_NOTP | OPT2_NOSMB)) == 0, "none: opts2 stays clear");
}

/* a late dynamic load has no VMM profile services: the WINMOUSE.DRV indicator is then read
   from SYSTEM.INI directly, so a PS/2 devnode started then still stands down */
static void test_coexistence_late(void)
{
    cb = &cb_storage;
    memset(&cb_storage, 0, sizeof(cb_storage));
    mock_init_state = 0x30000000UL;              /* VxD init completed: profile services gone */
    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=winmouse.drv\r\n[386Enh]\r\n");
    n_sysini = (int)strlen(mock_sysini);
    coexist_check(&fakecrs, 1);
    check((cb->opts & OPT_NOI2C) != 0, "late load: WINMOUSE.DRV in SYSTEM.INI sets OPT_NOI2C");
    check((cb->opts2 & OPT2_NOPS2) != 0, "late load: WINMOUSE.DRV sets OPT2_NOPS2");
    check((cb->opts2 & OPT2_NOTP) != 0, "late load: WINMOUSE.DRV sets OPT2_NOTP");
    check((cb->opts2 & OPT2_NOSMB) != 0, "late load: WINMOUSE.DRV sets OPT2_NOSMB");
    check(!strncmp(mock_open_path, "C:\\WINDOWS\\SYSTEM.INI", sizeof("C:\\WINDOWS\\SYSTEM.INI")), "late load: uses SystemRoot");
    mock_system_root = NULL;
    mock_open_path[0] = 0;
    check(mouse_is_winmouse() == -1 && !mock_open_path[0], "late load without SystemRoot skips file I/O");
    memset(cb, 0, sizeof(*cb));
    cb->magic = WIN_MAGIC;
    n_core_init = 0;
    winmouse_checked = 0;
    check(device_init(VMH, &fakecrs) == 1 && !n_core_init && !poll_timer,
          "late device init: an unknown WINMOUSE state keeps hardware stopped");
    check(vxd_coexist_check() == -1 && vxd_core_start_pnp() == -1 && !n_core_init && !poll_timer,
          "late load: unknown mouse driver defers core startup");
    mock_winusb = 1;
    check(vxd_coexist_check() == -1 && vxd_core_start_pnp() == -1 && !n_core_init && !poll_timer,
          "late load: known WINUSB VxD does not bypass an unknown mouse driver");
    mock_winusb = 0;
    memset(cb, 0, sizeof(*cb));
    cb->magic = WIN_MAGIC;
    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=other.drv");
    n_sysini = strlen(mock_sysini);
    mock_sysini_zero_at = 0;
    mcb_sel = 1;
    check(coexist_check(&fakecrs, 1) == -1 && vxd_core_start_pnp_appy() == -1 &&
          !n_core_init && !core_up && !poll_timer,
          "late load: zero read defers hardware even with a registered mouse callback");
    mcb_sel = 0;
    mock_sysini_zero_at = (u32)-1;
    check(vxd_core_start_pnp_appy() == 0 && n_core_init == 1 && !(cb->opts & OPT_NOI2C),
          "late load: core starts when the check can be completed");
    vxd_control(0x06, VMH, 0, 0, 0);
    pnp_init();                  /* the following cases use a fresh mock image */
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=winmouse.drv\r\n");
    n_sysini = strlen(mock_sysini);

    mock_system_root = NULL;

    mock_init_state = 0;
    strcpy(mock_config_dir, "D:\\WIN\\");
    mock_exec_dir = "D:\\WIN\\SYSTEM\\";
    vxd_coexist_check();
    mock_init_state = 0x30000000UL;
    mock_config_dir[0] = 0;
    mock_exec_dir = NULL;
    check(mouse_is_winmouse(), "late load: cached config directory finds WINMOUSE.DRV");
    check(!strncmp(mock_open_path, "D:\\WIN\\SYSTEM.INI", sizeof("D:\\WIN\\SYSTEM.INI")), "late load: uses cached config directory");
    check(vxd_ps2_reg_path(mock_open_path, sizeof(mock_open_path)) &&
          !strncmp(mock_open_path, "D:\\WIN\\SYSTEM\\PLATPS.REG", sizeof("D:\\WIN\\SYSTEM\\PLATPS.REG")), "regfile: uses cached exec directory");
    exec_dir[0] = 0;
    mock_init_state = 0;
    mock_exec_dir = "D:\\WIN\\SYSTEM";
    check(vxd_ps2_reg_path(mock_open_path, sizeof(mock_open_path)) &&
          !strcmp(mock_open_path, "D:\\WIN\\SYSTEM\\PLATPS.REG"), "regfile: adds missing cached separator");
    check(!vxd_ps2_reg_path(mock_open_path, 4), "regfile: refuses a truncated path");
    mock_exec_dir = NULL;
    mock_init_state = 0x30000000UL;
    mock_bad_open_path = "D:\\WIN\\SYSTEM.INI";
    mock_system_root = "C:\\WINDOWS";
    check(mouse_is_winmouse() && !strcmp(mock_open_path, "C:\\WINDOWS\\SYSTEM.INI"),
          "late load: failed cached open falls back to SystemRoot");
    mock_system_root = "";
    check(vxd_platmou_selected() < 0, "late load: empty SystemRoot is unavailable");
    mock_system_root = NULL;
    mock_bad_open_path = NULL;
    check(n_late_icode == 0, "late load: never calls init-only path services");
    mock_init_state = 0;
    n_sysini = 0;
}

#endif

static void test_ifs_r0io(void)
{
    char bytes[3];
    struct ifs_r0_regs regs;
    u32 h, err, result;
    h = ifs_r0io(0xD500, 0x22, 0, 0x12, "PLATPS.TMP", NULL, &err, NULL);
    result = ifs_r0io(0xD603, h, 3, 0, "ABC", NULL, &err, &regs);
    check(!err && result == 3 && regs.eax == 0xD603 && regs.ecx == 3,
          "IFSMgr: D603 succeeds with the byte count in ECX");
    result = ifs_r0io(0xD602, h, 3, 0, bytes, NULL, &err, &regs);
    check(!err && result == 3 && regs.eax == 0xD602 && regs.ecx == 3 && !strncmp(bytes, "ABC", 3),
          "IFSMgr: D602 succeeds with the byte count in ECX");
    mock_write_fail = 1;
    result = ifs_r0io(0xD601, h, 3, 0, "ABC", NULL, &err, &regs);
    check(err == 1 && result == 5 && regs.eax == 5 && regs.ecx == 3,
          "IFSMgr: a failed write returns the EAX error even when ECX is nonzero");
    mock_write_fail = 0;
    ifs_r0io(0xD700, h, 0, 0, NULL, NULL, &err, NULL);
    mock_regtemp[0] = 0;
}

static void test_sysini_parser(void)
{
    mock_init_state = 0x30000000UL;
    strcpy(mock_sysini, "[boot]\r\n \tmouse.drv \t= \tWinMouse.Drv \t");
    n_sysini = (int)strlen(mock_sysini);
    mock_system_root = "C:\\WINDOWS";
    check(mouse_driver_is("winmouse.drv") == 1 && vxd_platmou_selected() == 0,
          "SYSTEM.INI: a complete read finishes the last line and keeps match and nonmatch");
    mock_sysini_zero_at = 0;
    check(mouse_driver_is("winmouse.drv") == -1, "SYSTEM.INI: zero read before the reported size is unknown");
    mock_sysini_zero_at = (u32)-1;

    /* The section name and the key cross separate read boundaries. */
    memset(mock_sysini, 'x', 4605);
    strcpy(mock_sysini + 4605, "\n[boot]\r\n;");
    memset(mock_sysini + 4615, 'x', 498);
    strcpy(mock_sysini + 5113, "\r\nmouse.drv=winmouse.drv\r\n");
    n_sysini = (int)strlen(mock_sysini);
    check(mouse_driver_is("winmouse.drv") == 1, "SYSTEM.INI: finds late boot section and split mouse.drv line");
    memset(mock_sysini, 'x', 512);
    strcpy(mock_sysini + 512, "\n[boot]\nmouse.drv=winmouse.drv\n");
    n_sysini = (int)strlen(mock_sysini);
    mock_overread_count = 1;
    check(mouse_driver_is("winmouse.drv") == -1, "SYSTEM.INI: oversized count is unknown");
    mock_overread_count = 0;
    strcpy(mock_sysini, "[boot]\nmouse.drv=winmouse.drv");
    n_sysini = (int)strlen(mock_sysini);
    memset(mock_sysini + n_sysini, ' ', 4600);
    strcpy(mock_sysini + n_sysini + 4600, "\nmouse.drv=other.drv\n");
    n_sysini = (int)strlen(mock_sysini);
    check(mouse_driver_is("winmouse.drv") == 1, "SYSTEM.INI: trailing blanks preserve the first assignment");
    check(mouse_driver_is("other.drv") == 0, "SYSTEM.INI: a later duplicate cannot replace it");

    strcpy(mock_sysini, "[boot]\nmouse.drv=");
    n_sysini = (int)strlen(mock_sysini);
    memset(mock_sysini + n_sysini, 'x', 4600);
    strcpy(mock_sysini + n_sysini + 4600, "\nmouse.drv=platmou.drv\n");
    n_sysini = (int)strlen(mock_sysini);
    check(vxd_platmou_selected() < 0, "SYSTEM.INI: an unrepresentable first value is unknown");

    strcpy(mock_sysini, "[boot]\r\nmouse.drv=winmouse.drv\r\n");
    memset(mock_sysini + strlen(mock_sysini), 'x', 512);
    n_sysini = 540;
    mock_read_fail_at = 512;
    n_file_reads = 0;
    check(mouse_driver_is("winmouse.drv") == 1 && n_file_reads == 1, "SYSTEM.INI: stops reading after a match");
    mock_close_fail = 1;
    check(mouse_driver_is("winmouse.drv") == 1, "SYSTEM.INI: close failure preserves a known result");
    mock_read_fail_at = 0;
    check(vxd_platmou_selected() < 0, "SYSTEM.INI: read failure before answer is unknown");
    mock_read_fail_at = (u32)-1;

    strcpy(mock_sysini, "[boot]\n");
    n_sysini = (int)strlen(mock_sysini);
    check(vxd_platmou_selected() < 0, "SYSTEM.INI: close failure without an answer is unknown");
    mock_close_fail = 0;
    mock_open_fail = 1;
    check(vxd_platmou_selected() < 0, "SYSTEM.INI: open failure is unknown");
    mock_open_fail = 0;
    strcpy(mock_sysini, "[boot]\nmouse.drv=other.drv\nmouse.drv=platmou.drv\n");
    n_sysini = (int)strlen(mock_sysini);
    check(vxd_platmou_selected() == 0, "SYSTEM.INI: first mouse.drv determines a nonmatch");

    strcpy(mock_sysini, "[boot]\n;");
    n_sysini = (int)strlen(mock_sysini);
    memset(mock_sysini + n_sysini, 'x', 512);
    strcpy(mock_sysini + n_sysini + 512, "\n[other]\nmouse.drv=platmou.drv");
    n_sysini = (int)strlen(mock_sysini);
    n_file_reads = n_sysini_outside_reads = 0;
    /* Let the first read at EOF report success, but bound a broken loop. */
    mock_read_fail_at = (u32)n_sysini + 512;
    check(vxd_platmou_selected() == 0, "SYSTEM.INI: no mouse.drv in [boot] returns a nonmatch");
    check(n_file_reads == 2 && !n_sysini_outside_reads,
          "SYSTEM.INI: reads stay within the file including the last chunk");
    mock_read_fail_at = (u32)-1;
    mock_system_root = NULL;
    mock_init_state = 0;
    n_sysini = 0;
}

/* a failed control-block allocation stops the start before the coexistence check */
static void test_cb_alloc_failure(void)
{
    struct pnode node;
    int r;
    memset(&node, 0, sizeof(node));
    node.kind = PK_INPUT;
    node.dn = 0x1111;
    strcpy(node.id, "ACPI\\PNP0F03");
    cb = NULL;
    mock_heap_fail = 1;
    mock_winusb = 1;             /* a NULL cb would be dereferenced here without the guard */
    r = pkg_child_config(&node, DDK_CONFIG_START);
    check(r == CR_FAILURE, "cb alloc failure: CONFIG_START fails");
    check(cb == NULL, "cb alloc failure: cb stays NULL");
    mock_heap_fail = 0;
    mock_winusb = 0;
}

/* a failed ps2_start releases the IRQ 12 handle and the INT 15h hook */
static void test_ps2_route_quiesce(void)
{
    ps2_on = 1;
    ps2_id = 5;
    check(wh_ps2_quiesce_route(PS2PAD_AUX_PORT, WH_PS2_ROUTE_SMBUS, 0) == WH_NO_TARGET && ps2_on,
          "D-PS-49 a foreign provider cannot close the direct route");
    check(wh_ps2_quiesce_route(PS2PAD_AUX_PORT, 0, 0) == WH_OK && !ps2_on,
          "D-PS-49 provider admission closes before release");
    check(wh_ps2_quiesce_route(PS2PAD_AUX_PORT, 0, 0) == WH_NO_TARGET,
          "D-PS-49 an already closed route has no second owner");
    ps2_release();
}

static void test_ps2_start_failure(void)
{
    struct pnode node;
    int r;
    memset(&node, 0, sizeof(node));
    node.kind = PK_INPUT;
    node.dn = 0x2222;
    strcpy(node.id, "ACPI\\PNP0F03");
    cb = NULL;
    n_mouse_driven_log = n_mouse_released_log = 0;
    mock_kbc_begin = -1;         /* no keyboard controller: ps2_start fails */
    n_force_default = 0;
    n_core_init = n_kbc_begin = 0;
    tsc_per_ms = tsc_per_us = 0;
    r = pkg_child_config(&node, DDK_CONFIG_START);
    check(n_kbc_begin && kbc_core_initialized, "mouse start initializes the core before 8042 access");
    check(n_kbc_begin && kbc_clock_calibrated, "mouse start calibrates the clock before 8042 access");
    check(r == CR_FAILURE, "ps2_start failure: CONFIG_START fails");
    check(cb != NULL, "ps2_start failure: the control block is allocated");
    check(ps2_held() == 0, "ps2_start failure: hooks released");
    check(n_force_default == 1, "ps2_start failure: IRQ 12 given back");
    check(!n_mouse_driven_log, "ps2_start failure: no ownership line");
    check(!n_mouse_released_log, "ps2_start failure: rollback does not log a release without ownership");
    core_up = started = poll_timer = 0;     /* next test starts with a fresh VxD */
}

static void test_partial_kbc_start(void)
{
    int step;
    for (step = 0; step < 6; step++) {
        kbc_partial = 1;
        kbc_failure = step;
        kbc_ccb = 0x32;
        kbc_ccb_ready = kbc_ccb_writes = 0;
        kbc_enabled = 1;
        kbc_request = kbc_busy_reads = 0;
        keyq_head = keyq_tail = 0;
        ev_pending = 0;
        check(ps2_start(12) != 0, "8042: partial start fails");
        ps2_release();
        check(kbc_request == (step == 0 ? 0 : 2),
              "8042: a failed first command is never sent, no reply still gets two requests");
        check(kbc_enabled, "8042: re-enables the keyboard after each failure");
        check(kbc_ccb == 0x32, "8042: restores command byte after a later failure");
        check(keyq_head == 1 && keyq[0] == 0x9E, "8042: buffered scan code reaches the keyboard queue");
    }
    kbc_partial = 0;
    keyq_head = keyq_tail = ev_pending = 0;
}

static void test_final_kbc_write(void)
{
    struct pnode node;
    int smb;
    memset(&node, 0, sizeof(node));
    node.kind = PK_INPUT;
    node.dn = 0x2223;
    strcpy(node.id, "ACPI\\PNP0F03");
    mock_ccb_enable_fail = kbc_partial = 1;
    kbc_failure = 6;
    for (smb = 0; smb <= 1; smb++) {
        mock_smb_pad = smb;
        kbc_ccb = 0x32;
        kbc_ccb_ready = kbc_ccb_writes = kbc_busy_reads = 0;
        n_mouse_reset = n_smb_stop = 0;
        check(pkg_child_config(&node, DDK_CONFIG_START) == CR_FAILURE && !node.started && !ps2_held(),
              "8042: failed final command byte write fails startup and releases hooks");
        check(kbc_ccb_writes == 2 && kbc_ccb == 0x32 && kbc_enabled,
              "8042: final write failure restores the command byte and keyboard");
        check(n_mouse_reset == 2 - smb && n_smb_stop == smb,
              "8042: final write failure rolls back mouse programming");
        fakecrs.eax = 4;
        fakecrs.ebx = 0;
        vxd_pmapi(VMH, &fakecrs);
        check(!fakecrs.ebx && !ps2_status(), "8042: final write failure leaves PM API 4 inactive");
    }
    kbc_partial = mock_smb_pad = mock_ccb_enable_fail = 0;
    cancel_poll_timer();
    core_up = started = 0;
    keyq_head = keyq_tail = ev_pending = mock_global_queued = 0;
}

/* A core start failure (no DMA pool) must leave the 8042 and its hooks alone. */
static void test_core_start_failure(void)
{
    struct pnode node;
    int r;
    memset(&node, 0, sizeof(node));
    node.kind = PK_INPUT;
    node.dn = 0x3333;
    strcpy(node.id, "ACPI\\PNP0F03");
    cb = NULL;
    mock_kbc_begin = 0;
    mock_page_fail = 1;          /* the DMA pool cannot be allocated */
    n_kbc_begin = n_force_default = 0;
    r = pkg_child_config(&node, DDK_CONFIG_START);
    check(r == CR_FAILURE, "core failure: CONFIG_START fails");
    check(vxd_core_up() == 0, "core failure: the core is not up");
    check(ps2_held() == 0, "core failure: PS/2 hooks released");
    check(!n_kbc_begin && !n_force_default, "core failure: 8042 and IRQ 12 left untouched");

    mock_page_fail = 0;
    check(pkg_child_config(&node, DDK_CONFIG_START) == CR_SUCCESS, "core failure: subsequent mouse start works");
    pkg_child_config(&node, DDK_CONFIG_STOP);
    cancel_poll_timer();
    started = 0;
    mock_timeout_fail = 1;
    n_force_default = 0;
    check(pkg_child_config(&node, DDK_CONFIG_START) == CR_FAILURE && ps2_held() && !n_force_default,
          "core failure: leaves an already stopped mouse's hooks alone");
    mock_timeout_fail = 0;
    pkg_child_config(&node, DDK_CONFIG_REMOVE);
    core_up = 0;
}

#ifndef PKG_HID
static void test_pmapi_ps2_ownership(void)
{
    int state_calls = n_init_state_calls;
    cb = &cb_storage;
    memset(cb, 0, sizeof(*cb));
    cb->magic = WIN_MAGIC;
    mock_kbc_begin = 0;

    n_kbc_begin = 0;
    fakecrs.eax = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(!n_kbc_begin && !ps2_held(), "PM API: leaves PS/2 alone after a core start failure");

    mock_version = 0x30A;
    standalone = 0;
    cb_far = 0;
    vxd_refdata = 1;
    fakevm.high = (u32)cb - vxd_refdata;
    mock_timeout_fail = 1;
    n_core_init = n_v86_alloc = 0;
    check(vxd_control(0x01, VMH, 0, 0, 0) == 1 && !core_up && !n_core_init && !n_v86_alloc,
          "Device_Init: timeout failure returns failure before starting hardware");
    mock_timeout_fail = 0;
    mock_page_fail = 1;
    check(vxd_control(0x01, VMH, 0, 0, 0) == 1 && !core_up && !poll_timer && !n_v86_alloc,
          "Device_Init: DMA failure returns failure and cancels the timer");
    mock_page_fail = 0;
    check(vxd_control(0x01, VMH, 0, 0, 0) == 0, "Device_Init: DOS control block permits enhanced mode");
    check(vxd_core_up() && poll_timer && n_init_state_calls == state_calls,
          "Windows 3.x: Device_Init starts polling without calling the init-state service");
    check(n_v86_alloc == 1 && cb->vxd_entry == 0x4321 && (cb->flags & CBF_VXD),
          "Device_Init: successful retry completes the DOS callback handoff");
    check(vxd_control(0x01, VMH, 0, 0, 0) == 0 && n_core_init == 1 && n_v86_alloc == 1,
          "Device_Init: duplicate leaves the working core and callback alone");
    n_mouse_driven_log = n_mouse_released_log = 0;
    mock_kbc_begin = -1;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(!fakecrs.eax && !ps2_status() && !n_mouse_driven_log,
          "PS/2: registration alone cannot log ownership when standalone start fails");
    mock_kbc_begin = 0;
    fakecrs.eax = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(n_kbc_begin && (ps2_status() & 1), "Windows 3.x: PM API takes PS/2 with the core up");
    mock_timeout_fail = 1;
    fire_timer();
    dispatch_events();
    mock_timeout_fail = 0;
    n_core_resume = 0;
    fakecrs.eax = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(vxd_core_up() && ps2_status() && n_core_resume == 1,
          "Windows 3.x: registration recovers the poll loop and mouse");
    mock_timeout_fail = 1;
    fire_timer();
    dispatch_events();
    mock_timeout_fail = 0;
    mock_lose_timer_on_resume = 1;
    check(vxd_control(0x01, VMH, 0, 0, 0) == 1 && !vxd_core_up() && poll_suspended && !ps2_status(),
          "Device_Init: loss of the timer during resume leaves the hardware suspended");
    dispatch_events();
    mock_lose_timer_on_resume = mock_timeout_fail = 0;
    check(vxd_control(0x01, VMH, 0, 0, 0) == 0 && n_core_resume == 3 &&
          vxd_core_up() && ps2_status() && n_v86_alloc == 1,
          "Device_Init: resumes suspended hardware and retains the callback");
    /* A 3.x V86 hook lives until the static VxD goes away with Windows. */
    mock_version = 0x400;
    n_timeout_cancel = n_mouse_released_log = 0;
    vxd_control(0x05, VMH, 0, 0, 0);
    vxd_control(0x06, VMH, 0, 0, 0);
    check(n_mouse_released_log == 1 && !ps2_held(), "shutdown: logs one release across both exit messages");
    check(!poll_timer && n_timeout_cancel == 1, "shutdown: cancels the poll timeout");
    check(!cb->vxd_entry && !(cb->flags & CBF_VXD), "shutdown: clears DOS callback handoff");
    mcb_sel = fakevm.high = vxd_refdata = cb_far = 0;
    pnp_init();
}

/* an unhook failure leaves the VxD owning the mouse; the final release clears it */
#endif

static void test_unhook_ownership(void)
{
    mock_kbc_begin = -1;
    mock_unhook_ok = 1;
    check(ps2_start(12) == -1, "unhook: ps2_start fails");
    check(ps2_held() != 0, "unhook: IRQ 12 and INT 15h held after the failed start");
    mock_unhook_ok = 0;
    ps2_release();
    check(ps2_held() != 0, "unhook failure keeps ownership");
    mock_unhook_ok = 1;
    ps2_release();
    check(ps2_held() == 0, "final release clears ownership");
}

/* a press and its release are two deliveries in order, not merged into one */
static void test_queue_order(void)
{
    cb = &cb_storage;
    memset(&cb_storage, 0, sizeof(cb_storage));
    mock_kbc_begin = -1;
    memset(&fakecrs, 0, sizeof(fakecrs));
    fakecrs.eax = 1;             /* PM API 1: register the mouse callback */
    fakecrs.ecx = 0x1234;
    fakecrs.edx = 0x5678;
    n_delivered = 0;
    vxd_pmapi(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && mcb_sel == 0x1234,
          "queue: the callback stays registered while hardware is unavailable");
    plat_mouse(0, 0, 0, 0, 1);   /* press */
    plat_mouse(0, 0, 0, 0, 0);   /* release */
    mouse_priority = 0;
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == 2, "queue: press and release are two deliveries");
    check(n_delivered >= 1 && delivered[0] == 1, "queue: press delivered first");
    check(n_delivered >= 2 && delivered[1] == 0, "queue: release delivered second");
}

#ifdef PKG_HID
static void open_pointer_client(void)
{
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    mcb_sel = 7;
    sysvm = VMH;
    hid_pointer_blocked = hid_exit_closed = 0;
    m_pending = m_gpending = m_absnew = m_buttons = m_last_buttons = m_bq_last = 0;
    m_bq_head = m_bq_tail = m_usb_buttons = m_ps2_buttons = m_platform_buttons = 0;
    m_dx = m_dy = m_dz = m_dw = 0;
    n_delivered = 0;
}

static void drain_pointer(void)
{
    unsigned i;
    for (i = 0; i < 32; ++i) dispatch_events();
}

/* call i: position (or motion), the low byte of the buttons, and the DI flag */
static int delivered_as(int i, u16 x, u16 y, unsigned buttons, unsigned absolute)
{
    return i >= 0 && i < n_delivered && mouse_calls[i].dx == x && mouse_calls[i].dy == y &&
           (unsigned)(mouse_calls[i].buttons & 0xff) == buttons && (unsigned)mouse_calls[i].absolute == absolute;
}

/* A button change is delivered where it happened, not where the pointer is by
   the time the event runs: a drag's press lands on the touch-down point. */
static void test_absolute_button_edges(void)
{
    unsigned i;

    open_pointer_client();
    plat_mouse_abs(100, 200, 0, 0, 0);
    plat_mouse_abs(100, 200, 0, 0, 1);   /* press */
    plat_mouse_abs(300, 400, 0, 0, 1);   /* drag, before anything is delivered */
    plat_mouse_abs(300, 400, 0, 0, 0);   /* release */
    plat_mouse_abs(500, 600, 0, 0, 0);
    drain_pointer();
    check(n_delivered == 3 && delivered_as(0, 100, 200, 1, 1) && delivered_as(1, 300, 400, 0, 1) &&
          delivered_as(2, 500, 600, 0, 1) && m_bq_head == m_bq_tail && !m_absnew,
          "absolute pointer: press and release are delivered at their own positions");

    /* PS/2 motion that arrives while the press is delivered still arrives. */
    open_pointer_client();
    plat_mouse_abs(100, 200, 0, 0, 1);
    plat_mouse_abs(100, 200, 0, 0, 0);
    ps2_motion_in_mouse_dispatch = 1;
    drain_pointer();
    check(!ps2_motion_in_mouse_dispatch && n_delivered == 2 && delivered_as(0, 100, 200, 1, 1) &&
          delivered_as(1, 7, 0, 0, 0),
          "absolute pointer: relative motion after a queued position arrives");

    /* The same while a later position waits behind the press. */
    open_pointer_client();
    plat_mouse_abs(100, 200, 0, 0, 1);
    plat_mouse_abs(300, 400, 0, 0, 1);
    ps2_motion_in_mouse_dispatch = 1;
    drain_pointer();
    check(n_delivered == 3 && delivered_as(0, 100, 200, 1, 1) && delivered_as(1, 300, 400, 1, 1) &&
          delivered_as(2, 7, 0, 1, 0),
          "absolute pointer: relative motion survives a held position");

    /* A wheel waiting with the change keeps the batch whole, at the position
       the wheel was turned at. */
    open_pointer_client();
    plat_mouse_abs(100, 200, 0, 0, 1);
    plat_mouse_abs(300, 400, 1, 0, 1);
    drain_pointer();
    check(n_delivered == 1 && delivered_as(0, 300, 400, 1, 1) && mouse_calls[0].dz == 1,
          "absolute pointer: a wheel stays with its position");

    /* A batch kept whole goes out at the latest position: the release queued
       behind it does not take the pointer back. */
    open_pointer_client();
    plat_mouse_abs(100, 200, 0, 0, 1);
    plat_mouse_abs(300, 400, 0, 0, 0);
    plat_mouse_abs(500, 600, 1, 0, 0);
    drain_pointer();
    check(n_delivered == 2 && delivered_as(0, 500, 600, 1, 1) && delivered_as(1, 0, 0, 0, 0),
          "absolute pointer: no queued change takes the pointer back");
    mcb_sel = 0;
    mcb_off = 0;
    m_pending = m_gpending = m_absnew = m_buttons = m_last_buttons = m_bq_last = 0;
    m_bq_head = m_bq_tail = m_usb_buttons = m_ps2_buttons = 0;
}
#endif

/* the unload refuses while an event or the timer is outstanding, allows when clean */
static void test_unload(void)
{
    u32 r;
    cb = &cb_storage;
    memset(&cb_storage, 0, sizeof(cb_storage));
    cb_storage.magic = WIN_MAGIC;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1, "unload refused with a registered mouse client");
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
#if defined(WIN9X) && defined(PKG_HID)
    mock_guard_held = 1;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1, "unload refused while the VMOUSE guard stays");
    mock_guard_held = 0;
    mock_guard_removes = 0;
#endif
    r = vxd_control(0x1C, VMH, 0, 0, 0);
    check(r == 0, "unload allowed when nothing is held");
#if defined(WIN9X) && defined(PKG_HID)
    check(mock_guard_removes == 1, "unload removes the VMOUSE guard");
#endif
    /* Independent unload cases reuse the mock image's C globals. */
    i2cif_image_ready();

    n_priority_event = 0;
    plat_kick();
    check(n_priority_event == 1, "unload: a poll event is scheduled");
    r = vxd_control(0x1C, VMH, 0, 0, 0);
    check(r == 1, "unload refused with a queued poll event");
    dispatch_events();    /* drain */

    n_priority_event = 0;
    mcb_sel = 1;
    plat_mouse(1, 0, 0, 0, 0);
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    check(n_priority_event == 1, "unload: a mouse event is scheduled");
    r = vxd_control(0x1C, VMH, 0, 0, 0);
    check(r == 1, "unload refused with a queued mouse event");
    mouse_priority = 0;
    vxd_vmevent(VMH, &fakecrs);  /* drain */

    pnp_init();                  /* simulate a new image after the successful unload */
    vxd_core_start_pnp();
    r = vxd_control(0x1C, VMH, 0, 0, 0);
    check(r == 1, "unload refused while the poll timer runs");
}

/* a second input start (static boot followed by a devnode start, or Disable then Enable)
   must not arm another recurring poll timer: vxd_timer re-arms the one timer it was given */
static void test_repeated_start(void)
{
    struct pnode node;
    int r;
    /* a fresh VxD life: the drivers are compiled whole, so reset the platform state that a
       load would give anew and that tvxdstub cannot reach */
    core_up = 0;
    started = 0;
    poll_timer = 0;
    memset(&node, 0, sizeof(node));
    node.kind = PK_INPUT;
    node.dn = 0x4444;
    strcpy(node.id, "ACPI\\PNP0F03");
    cb = NULL;
    mock_kbc_begin = 0;          /* ps2_start succeeds */
    n_set_timeout = n_mouse_driven_log = 0;
    r = pkg_child_config(&node, DDK_CONFIG_START);
    check(r == CR_SUCCESS, "repeat start: first CONFIG_START succeeds");
    check((ps2_status() & 1) && !n_mouse_driven_log, "mouse start: hardware alone cannot log ownership");
    check(vxd_core_up() != 0, "repeat start: core is up");
    check(n_set_timeout == 1, "repeat start: one poll timer armed");

    pkg_child_config(&node, DDK_CONFIG_STOP);
    n_set_timeout = 0;
    r = pkg_child_config(&node, DDK_CONFIG_START);
    check(r == CR_SUCCESS, "repeat start: re-enable CONFIG_START succeeds");
    check(n_set_timeout == 0, "repeat start: no second poll timer");

    pkg_child_config(&node, DDK_CONFIG_STOP);
    n_kbc_begin = 0;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(!n_kbc_begin && !ps2_status(), "PM API: leaves a disabled mouse stopped");
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    mock_mouse_selection = "other.drv";
    check(pkg_child_config(&node, DDK_CONFIG_START) == CR_FAILURE && !n_kbc_begin,
          "mouse start: leaves the controller alone when another driver is selected");
    mock_init_state = 0x30000000UL;
    mock_open_fail = 1;
    check(pkg_child_config(&node, DDK_CONFIG_START) == CR_FAILURE && !n_kbc_begin,
          "mouse start: unavailable selection cannot grant ownership");
    mock_init_state = 0;
    mock_open_fail = 0;
    mock_mouse_selection = "platmou.drv";
    pkg_child_config(&node, DDK_CONFIG_REMOVE);
}

static void test_poll_timeout_failure(void)
{
    struct pnode *node, *pci;

    pnp_init();
    pnp_active = 1;
    node = pnp_node_alloc();
    node->dn = 0x4544;
    node->kind = PK_INPUT;
    strcpy(node->id, "ACPI\\PNP0F03");
    pkg_child_config(node, DDK_CONFIG_REMOVE);
    core_up = started = poll_timer = 0;

    mock_timeout_fail = 1;
    check(pkg_child_config(node, DDK_CONFIG_START) == CR_FAILURE, "timeout: CONFIG_START fails");
    check(!node->started && !vxd_core_up() && !poll_timer, "timeout: start leaves no poll loop");
    check(!ps2_held(), "timeout: PS/2 hooks released");

    mock_timeout_fail = 0;
    check(pkg_child_config(node, DDK_CONFIG_START) == CR_SUCCESS && vxd_core_up(), "timeout: next start retries");
    mock_timeout_fail = 1;
    fire_timer();
    check(!poll_timer && !vxd_core_up(), "timeout: failed rearm marks poll loop down");
    mock_timeout_fail = 0;
    n_core_poll = n_core_shutdown = 0;
    dispatch_events();
    check(vxd_core_up() && ps2_status() && n_core_poll == 1 && !n_core_shutdown,
          "timeout: event recovers polling without removing the mouse");

    pci = pnp_node_alloc();
    pci->kind = PK_PCI;
    strcpy(pci->id, "PCI\\VEN_8086&DEV_1234");
    pci->dn = 0x4545;
    pci->started = 2;
    mock_version = 0x040A;
    mock_timeout_fail = mock_priority_fail = 1;
    mock_global_queued = 0;
    fire_timer();
    check(poll_deferred && !mock_global_queued && !ev_pending && !poll_timer,
          "timeout: failed timer and event allocations leave no phantom callback");
    fakecrs.eax = 2;
    fakecrs.ecx = 0x87654321;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && poll_deferred && fakecrs.ecx == 0x87654321,
          "timeout: V86 poll reports a priority allocation failure and preserves ECX");
    mock_priority_fail = 0;
    vxd_retry_poll();
    dispatch_events();
    check(!started && !ps2_held() && n_core_shutdown == 1 && pci->started == 1 && !node->started,
          "timeout: sustained failure releases hardware and queues enabled nodes for recovery");
    fakecrs.eax = 0;
    vxd_pmapi(VMH, &fakecrs);
    check(!fakecrs.ebx, "timeout: version call reports polling stopped");
    fakecrs.eax = 4;
    fakecrs.ebx = 0;
    vxd_pmapi(VMH, &fakecrs);
    check(!fakecrs.ebx, "timeout: status reports PS/2 inactive");
    n_kbc_begin = 0;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && !n_kbc_begin && !ps2_held(),
          "PM API: reports timer failure and leaves the mouse released");
    mock_timeout_fail = 0;
    n_set_timeout = n_core_resume = 0;
    fakecrs.eax = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(vxd_core_up() && ps2_status() && node->started, "timeout: registration recovers the managed mouse");
    check(n_set_timeout == 1 && n_core_resume == 1, "timeout: recovery resumes the core and arms one timer");
    n_pci_started = 0;
    ms_base += 500;
    plat_kick();
    dispatch_events();
    check(n_pci_started == 1 && pci->started == 2, "timeout: polling resumes enabled PCI controllers");

    mock_timeout_fail = 1;
    fire_timer();
    dispatch_events();
    mock_timeout_fail = 0;
    check(vxd_core_start_pnp_appy() == 0 && node->started && ps2_status(),
          "timeout: PCI recovery also restores an already registered mouse");

    mock_timeout_fail = 1;
    fire_timer();
    dispatch_events();
    mock_timeout_fail = 0;
    check(vxd_core_start_pnp() == 0 && ps2_resume_pending && !node->started,
          "timeout: non-Appy recovery defers mouse registration");
    fire_timer();
    dispatch_events();
    check(node->started && ps2_status() && !ps2_resume_pending,
          "timeout: the next Appy poll restores the registered mouse");
    mock_version = 0x045A;
    mock_timeout_fail = 1;
    fire_timer();
    dispatch_events();
    mock_timeout_fail = 0;
    check(device_init(VMH, &fakecrs) == 0 && ps2_resume_pending && !node->started,
          "timeout: device init on ME also defers mouse registration");
    fire_timer();
    dispatch_events();
    check(node->started && ps2_status(), "timeout: Appy poll re-registers the mouse after device init");
    mock_version = 0x0400;

    mock_timeout_fail = 1;
    fire_timer();
    dispatch_events();
    mock_timeout_fail = 0;
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    dispatch_ps2();                 /* finish any registry callback queued by the running poll */
    n_core_shutdown = n_page_free = n_heap_free = 0;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 0 && !poll_suspended && !n_core_shutdown,
          "unload: suspended hardware was already shut down");
    check(n_page_free == 1 && n_heap_free == 1 && !dma_pool && !owned_cb,
          "unload: frees the DMA pool and standalone control block");
    mcb_sel = ps2_managed = ps2_owner = 0;
    i2cif_image_ready();              /* Reopen the mock image before starting another core. */
    pnp_init();

    mock_kbc_begin = 0;
    check(vxd_core_start_pnp() == 0, "timeout: standalone core starts without devnodes");
    mock_timeout_fail = 1;
    fire_timer();
    dispatch_events();
    mock_timeout_fail = 0;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(vxd_core_up() && ps2_status(), "timeout: registration recovers a standalone 9x core");
    vxd_mouse_release();
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
}

static void test_late_mouse_registration(void)
{
    struct pnode *node;

    pnp_init();
    node = pnp_node_alloc();
    node->kind = PK_INPUT;
    node->dn = 0x4546;
    strcpy(node->id, "ACPI\\PNP0F03");
    mock_init_state = 0x30000000UL;
    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=platmou.drv\r\n");
    n_sysini = strlen(mock_sysini);
    n_kbc_begin = 0;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, node->dn, 0, 0) == CR_FAILURE && !n_kbc_begin,
          "mouse start: an on-disk change cannot claim PS/2 before registration");
    mock_open_fail = 1;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, node->dn, 0, 0) == CR_FAILURE && node->state,
          "mouse start: unknown selection retains a pending request");
    core_up = started = poll_timer = 0;
    n_cm_setup = mock_cm_started = 0;
    mock_cm_setup_fail = 1;
    n_mouse_driven_log = n_mouse_released_log = 0;
    mock_irq = 11;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && n_cm_setup == 1 && !node->started && !ps2_status(),
          "mouse start: CM refusal leaves the failed devnode and IRQ alone");
    check(!n_mouse_driven_log && !n_mouse_released_log, "mouse start: failed registration logs no transition");
    mock_cm_setup_fail = 0;
    fakecrs.eax = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(vxd_core_up() && ps2_status() && mock_cm_started && node->started &&
          !node->state && n_cm_setup == 2 && ps2_irqno == 11,
          "mouse start: CM retries a deferred start with its allocated IRQ");
    check(!fakecrs.eax && n_mouse_driven_log == 1, "mouse start: successful registration logs ownership");
    fakecrs.eax = 4;
    vxd_pmapi(VMH, &fakecrs);
    check(!fakecrs.eax && (fakecrs.ebx & 1), "mouse start: PM API 4 reports the logged ownership");
    fakecrs.eax = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(!fakecrs.eax && n_mouse_driven_log == 1, "mouse start: repeated registration logs no new ownership");
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    check(!fakecrs.eax && ps2_status() && n_mouse_released_log == 1,
          "PM API 2: logs release even with the IRQ still active");
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    check(n_mouse_released_log == 1, "PM API 2: repeated unregister does not log a release");
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(!fakecrs.eax && n_mouse_driven_log == 2,
          "PM API 1: registering again logs a new ownership transition");
    mock_irq = 12;
    pkg_child_config(node, DDK_CONFIG_REMOVE);
    check(n_mouse_released_log == 2, "mouse removal: logs the release of the active mouse");
    pnp_init();
    mcb_sel = 0;
    mock_open_fail = 0;
    mock_init_state = 0;
}

static void test_reclaim_failure(void)
{
    mock_kbc_begin = 0;
    mock_smb_pad = 1;
    check(ps2_start(12) == 0 && (ps2_status() & 8), "reclaim: SMBus pad is active");
    n_mouse_reset = n_smb_stop = n_pad_off = 0;
    mock_virtualize_ok = 0;
    n_file_reads = 0;
    mcb_sel = 0;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && !n_file_reads, "reclaim: registration reports failure and skips adoption");
    fakecrs.eax = 4;
    vxd_pmapi(VMH, &fakecrs);
    check(!(fakecrs.ebx & 1), "reclaim: the status read after registration selects BIOS input");
    check(!ps2_status() && !ps2_held(), "reclaim: IRQ failure releases the mouse and hooks");
    check(n_mouse_reset == 1 && n_smb_stop == 1 && n_pad_off == 1,
          "reclaim: stops SMBus, frees touchpad state and resets BIOS mouse mode");
    ps2_release();
    check(n_mouse_reset == 1 && n_smb_stop == 1, "reclaim: subsequent release is safe");
    mock_virtualize_ok = 1;
    mock_smb_pad = 0;
}

static void test_batch_timeout_failure(void)
{
    struct pnode *p, *q;

    pnp_init();
    pnp_active = 1;
    p = pnp_node_alloc();
    p->kind = PK_PCI;
    strcpy(p->id, "PCI\\VEN_8086&DEV_1234");
    p->dn = 0x5555;
    q = pnp_node_alloc();
    q->kind = PK_PCI;
    strcpy(q->id, "PCI\\VEN_8086&DEV_1234");
    q->dn = 0x5556;
    q->bdf = 1;
    mock_timeout_fail = 1;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE &&
          !p->started && !batch_timer, "PCI batch: timeout failure rejects first start");
    mock_timeout_fail = 0;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS && batch_timer,
          "PCI batch: next start schedules a batch");
    mock_timeout_fail = 1;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, q->dn, 0, 0) == CR_SUCCESS && batch_timer,
          "PCI batch: failed replacement leaves existing timeout armed");
    mock_timeout_fail = 0;
    core_up = started = poll_timer = 0;
    n_pci_started = 0;
    mock_poll_fail = 1;
    n_private_problem = 0;
    fire_batch();
    check(!batch_timer && !p->started && !q->started && !n_pci_started && n_private_problem == 2,
          "PCI batch: poll allocation failure reports rejected starts without retrying forever");
    mock_poll_fail = 0;
    mock_page_fail = 1;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    check(!batch_timer && !p->started && n_private_problem == 3,
          "PCI batch: DMA allocation failure reports the rejected start");
    mock_page_fail = 0;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    vxd_cmconfig(DDK_CONFIG_START, 0, q->dn, 0, 0);
    mock_pci_reject = 1;
    fire_batch();
    mock_pci_reject = 0;
    check(!p->started && !q->started && n_private_problem == 5,
          "PCI batch: core rejection clears accepted starts and reports both failures");
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    vxd_cmconfig(DDK_CONFIG_START, 0, q->dn, 0, 0);
    fire_batch();
    check(n_pci_started == 2 && p->started == 2 && q->started == 2 && !batch_timer,
          "PCI batch: new starts can succeed after the failures");
    mock_timeout_fail = 1;
    check(vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_SUSPEND, p->dn, 0, 0) == CR_FAILURE &&
          !p->started && !batch_timer, "PCI batch: resume reports failed scheduling");
    mock_timeout_fail = 0;
    core_up = started = poll_timer = 0;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS, "PCI batch: queues start again");
    mock_other_vm = mock_priority_fail = 1;
    fire_batch_timeout();
    check(batch_timer && !batch_vm_event && p->started == 1, "PCI batch: priority failure falls back to timer");
    mock_timeout_fail = 1;
    n_private_problem = 0;
    fire_batch_timeout();
    check(!batch_timer && !batch_vm_event && p->started == 1 && !n_private_problem && restart_pci,
          "PCI batch: an exhausted timeout leaves a retry without calling CONFIGMG");
    mock_other_vm = mock_priority_fail = mock_timeout_fail = 0;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS, "PCI batch: another start is accepted");
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p->dn, 0, 0);
    n_pci_started = 0;
    fire_batch();
    check(!p->started && !n_pci_started, "PCI batch: stopping a pending node prevents startup");
    pnp_init();
}

static void test_large_batch(void)
{
    int i;
    pnp_init();
    pnp_active = 1;
    n_pci_started = 0;
    for (i = 0; i < 33; i++) {
        struct pnode *p = pnp_node_alloc();
        p->dn = 0x6000 + i;
        p->kind = PK_PCI;
        strcpy(p->id, "PCI\\VEN_8086&DEV_1234");
        p->bdf = i;
        p->started = 1;
    }
    fire_batch();
    check(n_pci_started == 32 && restart_pci && pnp_nodes[32].started == 1,
          "PCI batch: the first pass leaves the 33rd controller pending");
    ms_base += 500;
    pnp_input_tick(0);
    check(n_pci_started == 33 && !restart_pci && pnp_nodes[32].started == 2,
          "PCI batch: polling drains the rest of a full batch");

    pnp_nodes[0].started = pnp_nodes[1].started = 1;
    n_private_problem = 0;
    mock_drop_problem_node = pnp_nodes[1].dn;
    mock_pci_reject = 1;
    fire_batch();
    mock_pci_reject = 0;
    check(n_private_problem == 1 && !pnp_nodes[1].dn && !n_hw_under_crit,
          "PCI batch: CM reentry can remove a node before its notification");
    pnp_init();
}

static void test_i2c_owners(void)
{
    static const char *const amd[] = { "ACPI\\AMD0010\\0", "ACPI\\AMDI0010\\0", "ACPI\\AMDI0510\\0" };
    struct pnode *p[3], *replacement;
    int i, polls, shutdowns;
    pnp_init();
    pnp_active = mock_i2c = 1;
    core_up = started = poll_timer = 1;
    poll_suspended = poll_transition = poll_deferred = 0;
    for (i = 0; i < 3; i++) {
        p[i] = pnp_node_alloc();
        p[i]->dn = 0x7200 + i;
        p[i]->kind = PK_PCI;
        strcpy(p[i]->id, "PCI\\VEN_8086&DEV_1234");
        p[i]->bdf = 0xA8 + i;
        mock_pci_window[i] = mock_pci_bar[i] = 0xF1201000UL + i * 0x2000UL;
        pci_result[i] = 1 - i;
        check(vxd_cmconfig(DDK_CONFIG_START, 0, p[i]->dn, 0, 0) == CR_SUCCESS, "I2C: queues CONFIG_START");
    }
    i2c_busy = 1;
    polls = n_core_poll;
    fire_batch();
    plat_kick();
    dispatch_events();
    check(!pci_starts[0] && n_core_poll == polls && batch_timer, "I2C: busy defers batch and suppresses poll");
    i2c_busy = 0;
    mock_pci_refresh_fail = 1;
    fire_batch();
    mock_pci_refresh_fail = 0;
    check(!pci_starts[0] && p[0]->retry_pci, "I2C: failed PCI refresh leaves the owner retryable");
    mock_pci_device = 0x4321;
    fire_batch();
    mock_pci_device = 0;
    check(!pci_starts[0] && p[0]->retry_pci, "I2C: a different Intel function at the same BDF cannot start");
    for (i = 0; i < 3; i++) mock_pci_window[i] = mock_pci_bar[i] + 0x4000;
    fire_batch();
    for (i = 0; i < 3; i++) mock_pci_window[i] = mock_pci_bar[i];
    check(!pci_starts[0] && p[0]->retry_pci, "I2C: unallocated live BAR cannot start");
    fire_batch();
    check(p[0]->started == 2 && p[1]->started == 2 && p[2]->retry_pci && !p[2]->started &&
          restart_pci && !pci_starts[3], "I2C: results 1 and 0 start, -1 retries, unhanded stays off");
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p[2]->dn, 0, 0);
    ms_base += 500;
    pnp_input_tick(0);
    check(!p[2]->retry_pci && pci_starts[2] == 1 && !pci_hw_stops[2], "I2C: STOP cancels the failed start");
    vxd_cmconfig(DDK_CONFIG_START, 0, p[2]->dn, 0, 0);
    fire_batch();
    pci_result[2] = 1;
    ms_base += 500;
    pnp_input_tick(0);
    check(p[2]->started == 2 && !p[2]->retry_pci && pci_starts[2] == 3, "I2C: next batch retries a failed function");

    vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_SUSPEND, p[0]->dn, 0, 0);
    check(pci_sw_stops[0] == 1 && !pci_hw_stops[0] && p[0]->started == 1, "I2C: APM retires the old window in software before restart");
    fire_batch();
    mock_pci_bar[0] += 0x4000;
    mock_timeout_fail = 1;
    check(vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_CRITICAL, p[0]->dn, 0, 0) == CR_FAILURE &&
          !pci_hw_stops[0] && pci_sw_stops[0] == 2 && p[0]->retry_pci && (ev_pending & EV_POLL),
          "I2C: a lost APM batch timeout kicks polling for the software-retired owner");
    mock_timeout_fail = 0;
    mock_pci_window[0] = mock_pci_bar[0];
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p[1]->dn, 0, 0);
    vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_SUSPEND, p[1]->dn, 0, 0);
    check(pci_hw_stops[1] == 1 && !p[1]->started && !p[1]->retry_pci, "I2C: APM leaves a stopped owner off");
    ms_base += 500;
    pnp_input_tick(0);
    check(p[0]->started == 2 && pci_starts[0] == 3, "I2C: polling runs the failed APM retry");

    mock_gone_pci = p[2]->dn;
    mock_pci_bar[0] += 0x4000;       /* firmware moved BAR before APM or CM updated */
    mock_timeout_fail = mock_priority_fail = 1;
    i2c_busy = 1;
    ev_pending = 0;
    shutdowns = n_core_shutdown;
    fire_timer();
    check(poll_deferred && started && !ev_pending && n_core_shutdown == shutdowns && !pci_sw_stops[2],
          "I2C: failure of both allocations cannot suspend inside an owner operation");
    mock_priority_fail = 0;
    fire_timer();
    dispatch_events();
    check(poll_deferred && n_core_shutdown == shutdowns && !pci_sw_stops[2],
          "I2C: the event also defers shutdown and sweep while busy");
    i2c_busy = 0;
    mock_global_fail = mock_other_vm = mock_priority_fail = 1;
    fakecrs.eax = 2;
    vxd_v86api(VMH, &fakecrs);
    check(poll_deferred && started && !ev_pending && n_core_shutdown == shutdowns && !pci_sw_stops[2],
          "I2C: a DOS-box poll cannot suspend or query PnP when scheduling fails");
    mock_priority_fail = 0;
    fakecrs.eax = 2;
    vxd_v86api(VMH, &fakecrs);
    check(ev_pending == EV_POLL && mock_event_vm == VMH && n_core_shutdown == shutdowns,
          "I2C: a DOS-box poll schedules recovery in the system VM");
    mock_other_vm = 0;
    dispatch_events();
    mock_global_fail = 0;
    check(poll_suspended && p[0]->started == 1 && !p[2]->dn && pci_sw_stops[2] == 1 &&
          !pci_hw_stops[2] && !p[1]->started && !pci_starts[3],
          "I2C: suspend retires vanished owner before hardware shutdown");
    check(pci_sw_stops[0] == 3 && !pci_hw_stops[0] && !pci_live[0],
          "I2C: suspend retires a live devnode with a stale BAR without hardware access");
    polls = n_global_event;
    vxd_retry_poll();
    check(!poll_deferred && n_global_event == polls, "I2C: a suspended core has no deferred poll");
    mock_timeout_fail = 0;
    mcb_sel = 0;
    check(vxd_core_start_pnp() == 0, "I2C: poll timer recovers");
    ms_base += 500;
    pnp_input_tick(0);
    check(!p[0]->started && p[0]->retry_pci && !pci_live[0],
          "I2C: recovery waits for CM to allocate the moved BAR");
    mock_pci_window[0] = mock_pci_bar[0];
    ms_base += 500;
    pnp_input_tick(0);
    check(p[0]->started == 2 && p[0]->window == mock_pci_bar[0] && pci_starts[0] == 4 && pci_starts[1] == 1 && pci_starts[2] == 3 &&
          !pci_starts[3], "I2C: recovery restarts only the enabled, present devnode");
    vxd_cmconfig(DDK_CONFIG_START, 0, p[1]->dn, 0, 0);
    fire_batch();
    check(p[1]->started == 2 && pci_starts[1] == 2, "I2C: CONFIG_START reopens a stopped devnode");

    mock_gone_pci = p[0]->dn;
    mock_new_id = "PCI\\VEN_8086&DEV_1234\\BUS_00&DEV_15&FUNC_00";
    check(pnp_new_devnode(0x7210, 0) == CR_SUCCESS && pci_sw_stops[0] == 4,
          "I2C: replacement retires vanished owner at the same BDF");
    replacement = pnp_node_by_dn(0x7210);
    vxd_cmconfig(DDK_CONFIG_START, 0, 0x7210, 0, 0);
    fire_batch();
    check(replacement && replacement->started == 2 &&
          vxd_cmconfig(DDK_CONFIG_REMOVE, 0, mock_gone_pci, 0, 0) == CR_DEFAULT && pci_live[0],
          "I2C: late removal cannot stop the replacement");
    shutdowns = pci_hw_stops[0];
    vxd_cmconfig(DDK_CONFIG_PREREMOVE, 0, 0x7210, 0, 0);
    vxd_cmconfig(DDK_CONFIG_STOP, 0, 0x7210, 0, 0);
    check(pci_hw_stops[0] == shutdowns + 1 && !pci_live[0] && replacement->dn,
          "I2C: verified PREREMOVE stops hardware once even when STOP follows");
    vxd_cmconfig(DDK_CONFIG_START, 0, 0x7210, 0, 0);
    fire_batch();
    vxd_cmconfig(DDK_CONFIG_REMOVE, 0, 0x7210, 0, 0);
    check(pci_hw_stops[0] == shutdowns + 2 && !pci_live[0], "I2C: verified REMOVE stops live hardware");
    replacement = pnp_node_alloc();
    replacement->dn = 0x7211;
    replacement->kind = PK_PCI;
    strcpy(replacement->id, "PCI\\VEN_8086&DEV_1234");
    replacement->bdf = 0xA8;
    vxd_cmconfig(DDK_CONFIG_START, 0, replacement->dn, 0, 0);
    fire_batch();
    mock_pci_window[0] = 0;
    vxd_cmconfig(DDK_CONFIG_REMOVE, 0, replacement->dn, 0, 0);
    check(pci_hw_stops[0] == shutdowns + 2 && pci_sw_stops[0] == 5 && !pci_live[0],
          "I2C: REMOVE without verified resources retires in software");
    replacement = pnp_node_alloc();
    replacement->dn = 0x7212;
    replacement->kind = PK_PCI;
    strcpy(replacement->id, "PCI\\VEN_8086&DEV_1234");
    replacement->bdf = 0xA8;
    mock_pci_window[0] = mock_pci_bar[0];
    vxd_cmconfig(DDK_CONFIG_START, 0, replacement->dn, 0, 0);
    fire_batch();
    mock_pci_bar[0] += 0x4000;
    vxd_cmconfig(DDK_CONFIG_STOP, 0, replacement->dn, 0, 0);
    check(pci_hw_stops[0] == shutdowns + 2 && pci_sw_stops[0] == 6 &&
          !pci_live[0] && !replacement->window && !replacement->started,
          "I2C: STOP with a stale window retires in software");
    for (i = 0; i < 3; i++) {
        struct pnode *a;
        mock_new_id = amd[i];
        check(pnp_new_devnode(0x7220 + i, 0) == CR_SUCCESS, "I2C: accepts AMD ACPI ID");
        a = pnp_node_by_dn(0x7220 + i);
        check(a && a->kind == PK_ACPI_I2C &&
              vxd_cmconfig(DDK_CONFIG_START, 0, a->dn, 0, 0) == CR_SUCCESS &&
              vxd_cmconfig(DDK_CONFIG_STOP, 0, a->dn, 0, 0) == CR_SUCCESS &&
              !a->started && !batch_timer, "I2C: AMD devnode claims no controller");
    }
    mock_gone_pci = p[1]->dn;
    ms_base += 500;
    pnp_input_tick(0);
    check(!p[1]->dn && pci_sw_stops[1] == 1 && pci_hw_stops[1] == 1,
          "I2C: periodic sweep retires an invalid devnode without hardware I/O");
    mock_gone_pci = 0;
    mock_i2c = 0;
    mock_new_id = NULL;
    pnp_init();
}

static void test_mouse_owner(void)
{
    struct pnode *p, *q;
    pnp_init();
    p = pnp_node_alloc();
    p->dn = 0x4560;
    p->kind = PK_INPUT;
    strcpy(p->id, "ACPI\\PNP0F03");
    q = pnp_node_alloc();
    q->dn = 0x4561;
    q->kind = PK_INPUT;
    strcpy(q->id, "ACPI\\PNP0F0B");
    mock_kbc_begin = 0;
    n_kbc_begin = 0;
    mock_log_conf_fail = 1;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE && !ps2_held() && !n_kbc_begin,
          "mouse resources: a failed allocation lookup leaves PS/2 untouched");
    mock_log_conf_fail = 0;
    mock_irq = 0;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE && !ps2_held() && !n_kbc_begin,
          "mouse resources: no allocated IRQ cannot fall back to IRQ 12");
    mock_irq = 16;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE && !ps2_held() && !n_kbc_begin,
          "mouse resources: an invalid IRQ cannot fall back to IRQ 12");
    mock_irq = 11;
    mock_f4_fail = 1;
    mock_smb_pad = 1;
    cb->opts2 |= OPT2_NOSMB;
    n_mouse_reset = n_pad_off = 0;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE && !p->started && !ps2_held(),
          "mouse programming: failed streaming enable releases the hooks");
    check(n_mouse_reset == 2 && n_pad_off == 2,
          "mouse programming: a pad and then a mouse that refuse the enable are reset, the touchpad state is freed");
    n_cm_setup = 0;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && n_cm_setup == 1 && !ps2_status() && !p->started,
          "mouse start: a failed first devnode start cannot fall back to standalone IRQ 12");
    mock_f4_fail = mock_smb_pad = 0;
    cb->opts2 &= ~OPT2_NOSMB;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(p->started && ps2_owner == p->dn && ps2_irqno == 11,
          "mouse start: registration retries the failed node on its allocated IRQ");
    mock_irq = 12;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, q->dn, 0, 0) == CR_FAILURE && !q->started,
          "mouse owner: a second node cannot claim an active mouse");
    vxd_cmconfig(DDK_CONFIG_STOP, 0, q->dn, 0, 0);
    vxd_cmconfig(DDK_CONFIG_REMOVE, 0, q->dn, 0, 0);
    check(p->started && ps2_status() && ps2_irqno == 11,
          "mouse owner: stopping and removing a non-owner preserves the first mouse");
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p->dn, 0, 0);
    check(!ps2_status() && ps2_irqh && ps2_irqno == 11, "mouse resources: stop keeps the old IRQ chaining");
    n_force_default = 0;
    mock_irqattr = 0x81;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS && ps2_irqno == 12 && n_force_default == 1,
          "mouse resources: restart switches IRQ independently of its attributes");
    mock_irqattr = 0;
    check(vxd_cmconfig(DDK_CONFIG_TEST, 0, p->dn, 0, 0) == CR_SUCCESS && ps2_status() && p->started,
          "mouse resources: the removal query keeps the active mouse");
    check(vxd_cmconfig(DDK_CONFIG_PREREMOVE, 0, p->dn, 0, 0) == CR_SUCCESS &&
          !ps2_status() && !ps2_held() && !p->started && p->dn && p->dn == ps2_owner,
          "mouse resources: preremove releases hardware while keeping the devnode");
    mock_irq = 10;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS && ps2_irqno == 10,
          "mouse resources: start after preremove uses the new configuration");
    mock_version = 0x040A;
    check(vxd_cmconfig(DDK_CONFIG_PREREMOVE2, 0, p->dn, 0, 0) == CR_SUCCESS &&
          !ps2_status() && !ps2_held() && !p->started && p->dn == ps2_owner,
          "mouse resources: Windows 98 PREREMOVE2 releases IRQ and INT 15h");
    mock_version = 0x0400;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS &&
          vxd_cmconfig(DDK_CONFIG_PREREMOVE2, 0, p->dn, 0, 0) == CR_SUCCESS && !ps2_held(),
          "mouse resources: Windows 95 PREREMOVE2 also releases the active mouse");
    vxd_cmconfig(DDK_CONFIG_REMOVE, 0, p->dn, 0, 0);
    check(!ps2_status() && !ps2_held() && !ps2_owner, "mouse owner: removing the owner releases its resources");
    check(ps2_start(12) == 0, "mouse handover: starts with a standalone claim");
    p = pnp_node_alloc();
    p->dn = 0x4562;
    p->kind = PK_INPUT;
    strcpy(p->id, "ACPI\\PNP0F03");
    mock_irq = 0;
    n_force_default = 0;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE &&
          ps2_status() && !n_force_default && !ps2_owner,
          "mouse handover: a missing IRQ leaves the standalone mouse running");
    mock_irq = mock_reject_irq = 11;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE &&
          ps2_status() && ps2_irqno == 12 && !ps2_owner,
          "mouse handover: rejected IRQ restores the standalone mouse");
    mock_reject_irq = 0;
    mock_irq = 12;
    n_force_default = 0;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS &&
          ps2_owner == p->dn && ps2_status() && !n_force_default,
          "mouse handover: an unchanged IRQ transfers without reprogramming");
    vxd_cmconfig(DDK_CONFIG_REMOVE, 0, p->dn, 0, 0);
    mcb_sel = ps2_managed = 0;
    check(!n_hw_under_crit && !crit_depth, "lifecycle: mouse, core and CM callbacks run outside the critical section");
}

#if defined(PKG_HID) && defined(WIN9X)
static void input_event_slow_read(void)
{
    mock_systime += 250;
}

static void input_event_reregister(void)
{
    /* AX=1 from inside the callback: a new generation and baseline. */
    during_far_call = NULL;
    ++m_generation;
    m_last_buttons = 0x5A;
}

/* Windows 98 and Me: the input event reads and delivers outside the gates. */
static void test_input_event(void)
{
    struct crs regs;
    u32 generation;
    int saved_started = started, delivered_before, bad_context;
    int saved_closed = hid_exit_closed, saved_blocked = hid_pointer_blocked;
    u32 saved_rate, saved_step, saved_limit;

    reset_mocks();
    hid_exit_closed = hid_pointer_blocked = 0;
    saved_rate = tsc_per_ms;
    tsc_per_ms = 0;                 /* plat_ms follows the VMM clock */
    saved_step = mock_systime_step;
    saved_limit = clock_limit;
    mock_systime_step = 0;
    clock_limit = 0;
    mock_version = 0x40A;
    vxd_input_init();
    mcb_sel = 1;
    m_client_keys = 1;              /* as registered with HID_PM_MOUSE_KEYS */
    m_pending = 0;
    m_last_buttons = m_buttons = m_usb_buttons = 0;
    m_bq_head = m_bq_tail = 0;
    m_bq_last = 0;
    n_far_calls = n_delivered = 0;
    mock_systime = 10000;
    input_window = 0;
    input_charge = 0;
    plat_mouse(0, 0, 0, 0, 1);
    check(m_pending && mock_mouse_event_flags == 0x29 && mock_mouse_event_boost == 0x200000UL,
          "input event: Windows 98 delivery uses flags 29h above the critical section boost");
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == 1 && delivered[0] == 1 && far_call_di[0] == HID_MOUSE_RAISED && !m_pending,
          "input event: the client receives the press marked as from the input event");

    /* The timer marks the read due with no report and no client. */
    started = 1;
    mcb_sel = 0;
    n_core_poll_input = 0;
    input_due = 1;
    queue_mouse_event();
    check(m_pending && mock_mouse_event_flags == 0x29,
          "input event: a due read queues the event without a client");
    vxd_vmevent(VMH, &fakecrs);
    check(n_core_poll_input == 1 && !input_due && !m_pending,
          "input event: the event reads once and returns");
    hid_exit_closed = 1;
    input_due = 1;
    m_pending = 1;
    vxd_vmevent(VMH, &fakecrs);
    check(n_core_poll_input == 1 && !m_pending, "input event: no read after exit has closed admission");
    hid_exit_closed = 0;
    m_pending = 0;
    mcb_sel = 1;

    /* The read and the calls of a slow second step down to 1000h, not drop input. */
    during_core_poll_input = input_event_slow_read;
    input_due = 1;
    queue_mouse_event();
    vxd_vmevent(VMH, &fakecrs);
    during_core_poll_input = NULL;
    plat_mouse(5, 0, 0, 0, 1);
    check(m_pending && mock_mouse_event_boost == 0x1000UL && mock_mouse_event_flags == 0x29,
          "input event: a used budget steps the event down to boost 1000h");
    delivered_before = n_delivered;
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == delivered_before + 1, "input event: the stepped-down event still delivers");
    mock_systime += 1000;
    plat_mouse(5, 0, 0, 0, 1);
    check(mock_mouse_event_boost == 0x200000UL, "input event: the next second gets the raised boost again");
    vxd_vmevent(VMH, &fakecrs);

    /* One raised dispatch makes at most eight calls; the rest goes to a
       new event, queued after the time is charged. */
    {
        int i, before = n_delivered, events;
        for (i = 0; i < 10; ++i) plat_mouse(0, 0, 0, 0, i & 1 ? 1 : 0);
        events = n_priority_event;
        vxd_vmevent(VMH, &fakecrs);
        check(n_delivered == before + 8 && m_pending && n_priority_event == events + 1,
              "input event: a long batch is split after eight calls into a new event");
        vxd_vmevent(VMH, &fakecrs);
        check(n_delivered == before + 10 && !m_pending,
              "input event: the next event delivers the rest in order");
        /* A refused continuation is left to the retry timer, not dropped. */
        for (i = 0; i < 10; ++i) plat_mouse(0, 0, 0, 0, i & 1 ? 1 : 0);
        if (poll_timer) vmm_cancel_timeout(poll_timer);
        poll_timer = 0;
        if (key_timer) vmm_cancel_timeout(key_timer);
        key_timer = 0;
        mock_priority_fail = 1;
        vxd_vmevent(VMH, &fakecrs);
        mock_priority_fail = 0;
        check(n_delivered == before + 18 && !m_pending && key_timer,
              "input event: a refused continuation arms the retry timer");
        vxd_keyretry();
        vxd_vmevent(VMH, &fakecrs);
        check(n_delivered == before + 20 && !m_pending,
              "input event: the retry delivers the rest");
    }
    /* A client that did not register for the key protocol gets no 4Bh call. */
    m_client_keys = 0;
    mock_keys_events = 0;
    n_far_calls = 0;
    plat_mouse(0, 0, 0, 0, 0x08 | 1);
    check(mock_mouse_event_flags == 0x4B,
          "input event: a client without the key protocol keeps the 4Bh delivery");
    vxd_vmevent(VMH, &fakecrs);
    check(n_far_calls == 1 && !(far_call_di[0] & HID_MOUSE_RAISED),
          "input event: the 4Bh delivery is not marked raised");
    plat_mouse(0, 0, 0, 0, 1);
    vxd_vmevent(VMH, &fakecrs);
    check(!mock_keys_events && !m_keys_want,
          "input event: AH is not read from a client without the key protocol");
    /* A gated event queued for it runs after a key-protocol client registered. */
    m_pending = 0;
    plat_mouse(0, 0, 0, 0, 0x08 | 1);
    check(m_gpending && !m_pending, "input event: legacy delivery is queued on the gated event");
    m_client_keys = 1;
    ++m_generation;
    n_far_calls = 0;
    vxd_vmgated(VMH, &fakecrs);
    check(!n_far_calls && !m_gpending && m_pending && mock_mouse_event_flags == 0x29,
          "input event: a stale gated event hands the work to the input event");
    vxd_vmevent(VMH, &fakecrs);
    check(n_far_calls == 1 && (far_call_di[0] & HID_MOUSE_RAISED),
          "input event: the key-protocol client is called raised");
    plat_mouse(0, 0, 0, 0, 1);
    while (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    if (m_keys_pending) vxd_mousekeys(VMH, &fakecrs);
    m_keys_want = 0;
    /* A stale gated event still queued while the re-registered client's
       long batch has its 29h continuation refused: the retry timer
       delivers the rest, though the gated slot is taken. */
    {
        u32 saved_poll = poll_timer;
        int k, base;
        m_client_keys = 0;
        plat_mouse(0, 0, 0, 0, 0);          /* the release goes to the gated event */
        check(m_gpending && !m_pending, "input event: a legacy release is queued on the gated event");
        vxd_vmgated(VMH, &fakecrs);
        check(!MOUSE_PENDING, "input event: the gated event delivers the legacy release");
        plat_mouse(5, 0, 0, 0, 0);          /* the legacy client's gated event */
        check(m_gpending, "input event: a legacy batch is queued on the gated event");
        /* AX=1 with the key protocol drops the queued batch and resets
           the baseline; the gated event stays queued. */
        memset(&regs, 0, sizeof(regs));
        regs.eax = 1;
        regs.ecx = mcb_sel;
        regs.edx = mcb_off;
        regs.edi = HID_PM_MOUSE_KEYS;
        vxd_pmapi(VMH, &regs);
        check(m_client_keys && m_gpending && m_bq_tail == m_bq_head && !m_dx,
              "input event: AX=1 with the key protocol flushes the batch, the gated slot stays");
        n_delivered = n_far_calls = 0;   /* the record holds 16 calls */
        base = 0;
        for (k = 0; k < 10; ++k) plat_mouse(0, 0, 0, 0, k & 1 ? 0 : 1);
        if (poll_timer) vmm_cancel_timeout(poll_timer);
        poll_timer = 0;
        if (key_timer) vmm_cancel_timeout(key_timer);
        key_timer = 0;
        mock_priority_fail = 1;
        vxd_vmevent(VMH, &fakecrs);
        mock_priority_fail = 0;
        check(n_delivered == base + 8 && !m_pending && m_gpending && key_timer,
              "input event: a refused continuation arms the retry timer beside a stale gated slot");
        vxd_keyretry();
        check(m_pending && mock_mouse_event_flags == 0x29,
              "input event: the retry queues the input event");
        n_far_calls = 0;
        vxd_vmevent(VMH, &fakecrs);
        check(n_delivered == base + 10 && n_far_calls == 2 && (far_call_di[0] & HID_MOUSE_RAISED),
              "input event: the retried input event delivers the rest raised");
        vxd_vmgated(VMH, &fakecrs);
        check(!m_gpending && n_delivered == base + 10,
              "input event: the stale gated event then finds nothing to deliver");
        poll_timer = saved_poll;
        key_timer = 0;
    }

    /* Back and forward: recorded by the client, sent from a 4Bh event. */
    mock_keys_events = 0;
    n_far_calls = 0;
    plat_mouse(0, 0, 0, 0, 0x08 | 1);
    vxd_vmevent(VMH, &fakecrs);
    check(mock_keys_events == 1 && m_keys_pending && (far_call_di[0] & HID_MOUSE_RAISED),
          "input event: a back press queues the 4Bh keys event");
    fire_timer();
    check(mock_keys_events == 1, "input event: one keys event at a time");
    n_far_calls = 0;
    vxd_mousekeys(VMH, &fakecrs);
    check(!m_keys_pending && n_far_calls == 1 && far_call_di[0] == HID_MOUSE_KEYS,
          "input event: the keys event calls the client for the recorded keys");
    m_keys_pending = 1;             /* a wakeup whose demand AX=2 cleared */
    m_keys_want = 0;
    n_far_calls = 0;
    vxd_mousekeys(VMH, &fakecrs);
    check(!m_keys_pending && !n_far_calls, "input event: a stale keys wakeup makes no call");
    plat_mouse(0, 0, 0, 0, 1);
    vxd_vmevent(VMH, &fakecrs);
    check(mock_keys_events == 1, "input event: a release queues no keys event");

    /* A registration during the call keeps its own baseline. */
    generation = m_generation;
    n_far_calls = 0;
    during_far_call = input_event_reregister;
    plat_mouse(0, 0, 0, 0, 3);
    vxd_vmevent(VMH, &fakecrs);
    check(m_generation == generation + 1 && n_far_calls == 2 && (far_call_cx[1] >> 8) == 0x5A &&
          m_last_buttons == 3,
          "input event: the baseline of a client registered during the call is kept");

    /* AX=2 always succeeds and ends the registration's generation. */
    generation = m_generation;
    memset(&regs, 0, sizeof(regs));
    regs.eax = 2;
    vxd_pmapi(VMH, &regs);
    check(!regs.eax && !mcb_sel && m_generation == generation + 1 && !m_client_keys,
          "input event: AX=2 unregisters and advances the generation");
    m_keys_want = 1;
    queue_keys_event();
    check(!m_keys_pending, "input event: no keys event without a client");
    m_keys_want = 0;

    /* Once a client has registered, the image stays until Windows exits. */
    client_seen = 1;
    check(vxd_control(0x1C, VMH, 0, 0, 0) != 0, "input event: 1Ch is refused after a client registered");
    client_seen = 0;

    /* Windows 95 (VMM 0400h) uses the input event; its gated events use 09h. */
    mock_version = 0x400;
    mock_systime += 1000;
    vxd_input_init();
    mcb_sel = 1;
    m_client_keys = 1;
    n_core_poll_input = n_far_calls = n_priority_event = mock_keys_events = 0;
    m_pending = 0;
    m_gpending = 0;
    m_keys_want = m_keys_pending = 0;
    bad_context = n_bad_context;
    input_due = 1;
    queue_mouse_event();
    check(m_pending && !m_gpending && n_priority_event == 1 &&
          mock_mouse_event_flags == 0x29 && mock_mouse_event_boost == 0x200000UL,
          "input event: Windows 95 queues a due read on the input event");
    vxd_vmevent(VMH, &fakecrs);
    check(n_core_poll_input == 1 && !input_due && !m_pending,
          "input event: Windows 95 reads from the input event");
    plat_mouse(0, 0, 0, 0, 0x08);
    check(m_pending && !m_gpending && mock_mouse_event_flags == 0x29,
          "input event: Windows 95 queues the input event for a key-protocol client");
    vxd_vmevent(VMH, &fakecrs);
    check(n_far_calls == 1 && (far_call_di[0] & HID_MOUSE_RAISED) &&
          mock_keys_events == 1 && m_keys_pending,
          "input event: Windows 95 calls the client raised and queues the keys event");
    check(n_bad_context == bad_context, "input event: the Windows 95 keys event uses flags 09h");
    n_far_calls = 0;
    vxd_mousekeys(VMH, &fakecrs);
    check(!m_keys_pending && n_far_calls == 1 && far_call_di[0] == HID_MOUSE_KEYS,
          "input event: Windows 95 sends the recorded keys from the 09h keys event");
    m_client_keys = 0;
    n_far_calls = 0;
    plat_mouse(0, 0, 0, 0, 1);
    check(m_gpending && !m_pending && mock_mouse_event_flags == 0x09 &&
          mock_mouse_event_boost == 0x1000UL,
          "input event: Windows 95 delivers a client without the key protocol from a 09h event");
    vxd_vmgated(VMH, &fakecrs);
    check(!m_gpending && n_far_calls == 1 && !(far_call_di[0] & HID_MOUSE_RAISED),
          "input event: the Windows 95 09h delivery is not marked raised");
    m_keys_want = 0;
    input_due = 0;
    mock_version = 0x30A;
    plat_mouse(0, 0, 0, 0, 0);
    check(mock_mouse_event_flags == 0x09 && mock_mouse_event_boost == 0x1000UL,
          "input event: Windows 3.x keeps its 09h delivery");
    vxd_vmevent(VMH, &fakecrs);
    mcb_sel = 0;
    started = saved_started;
    hid_exit_closed = saved_closed;
    hid_pointer_blocked = saved_blocked;
    tsc_per_ms = saved_rate;
    mock_systime_step = saved_step;
    clock_limit = saved_limit;
}
#endif

static void test_mouse_event_failure(void)
{
    u32 saved_version = mock_version;

    mock_version = 0x040A;
    mcb_sel = 1;
    m_pending = 0;
    n_delivered = 0;
    mock_mouse_event_flags = 0;
    plat_mouse(0, 0, 0, 0, 1);
    check(mock_mouse_event_flags == 0x4B,
          "mouse delivery: priority event waits for STI, critical sections and nested execution");
    mouse_priority = 0;
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == 1 && delivered[0] == 1, "mouse delivery: the client receives a press");
    mock_priority_fail = 1;
    n_priority_event = 0;
    plat_mouse(0, 0, 0, 0, 0);
    check(!m_pending && n_priority_event == 1 && n_delivered == 1,
          "mouse delivery: failed scheduling leaves the release queued");
    mock_priority_fail = 0;
    mock_version = 0x045A;
    mock_mouse_event_flags = 0;
    fire_timer();
    check(m_pending && n_priority_event >= 2 && mock_event_vm == VMH,
          "mouse delivery: the timer schedules a system VM callback without another report");
    check(mock_mouse_event_flags == 0x4B,
          "mouse delivery: Windows Me uses the default priority event flags");
    mouse_priority = 0;
    vxd_vmevent(VMH, &fakecrs);
    check(!m_pending && n_delivered == 2 && delivered[1] == 0,
          "mouse delivery: the retried callback delivers the release");

    mock_version = 0x0400;
    mock_mouse_event_flags = 0;
    plat_mouse(0, 0, 0, 0, 1);
    check(mock_mouse_event_flags == 0x09,
          "mouse delivery: Windows 95 priority event waits for STI, "
          "without the critical-section and nested-execution waits");
    mouse_priority = 0;
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == 3 && delivered[2] == 1,
          "mouse delivery: the Windows 95 callback delivers the press");
    plat_mouse(0, 0, 0, 0, 0);
    mouse_priority = 0;
    vxd_vmevent(VMH, &fakecrs);

    mock_version = 0x030A;
    mock_mouse_event_flags = 0;
    plat_mouse(0, 0, 0, 0, 1);
    check(mock_mouse_event_flags == 0x09,
          "mouse delivery: Windows 3.x uses priority event flags 09h");
    mouse_priority = 0;
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == 5 && delivered[4] == 1,
          "mouse delivery: the Windows 3.x callback delivers the press");
    plat_mouse(0, 0, 0, 0, 0);
    mouse_priority = 0;
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == 6 && delivered[5] == 0,
          "mouse delivery: the Windows 3.x callback delivers the release");
    mock_version = saved_version;
    dispatch_global_event();
    mcb_sel = 0;
}

static void test_keyboard_drain(void)
{
    u8 keys[80];

    /* The preceding fixture leaves a simulated running core. */
    arm_poll_timer();
    memset(keys, 0x1E, sizeof(keys));
    keys[sizeof(keys) - 1] = 0x9E;
    mock_init_state = 0;
    keyq_head = keyq_tail = ev_pending = n_keys = 0;
    mock_global_queued = 0;
    plat_key(keys, sizeof(keys));
    dispatch_global_event();
    check(!n_keys && keyq_head != keyq_tail, "keys: wait for VKD to be ready");

    mock_init_state = 0x20000000UL;
    mock_key_limit = 64;
    plat_kick();
    dispatch_global_event();
    check(n_keys == 64 && keyq_head != keyq_tail, "keys: full batch leaves backlog pending");
    mock_key_limit = 8;
    plat_kick();
    dispatch_global_event();
    check(n_keys == 72 && keyq_head != keyq_tail, "keys: VKD backpressure retains remaining bytes");
    plat_kick();
    dispatch_global_event();
    check(n_keys == 80 && mock_last_key == 0x9E && keyq_head == keyq_tail,
          "keys: next event delivers the release without another producer");
    cancel_poll_timer();
    mock_init_state = 0;
    plat_key(keys + sizeof(keys) - 1, 1);
    dispatch_global_event();
    check(mock_key_timeout && key_timer && !ev_pending && n_keys == 80,
          "keys: a suspended poll loop schedules its own keyboard retry");
    mock_init_state = 0x20000000UL;
    mock_global_fail = 1;
    fire_key_timer();
    check(mock_key_timeout && key_timer && !ev_pending && n_keys == 80,
          "keys: a failed event allocation keeps the delayed retry armed");
    mock_global_fail = 0;
    fire_key_timer();
    dispatch_global_event();
    check(n_keys == 81 && mock_last_key == 0x9E && keyq_head == keyq_tail && !key_timer && !mock_key_timeout,
          "keys: delayed retry drains the queue when VKD becomes ready");
    mock_init_state = 0;
}

static void test_keyboard_state_guard(void)
{
    u8 key = 0x1E;
    u32 saved_version = mock_version;
    int state_calls = n_init_state_calls;
    mock_version = 0x40A;
    mock_init_state = 0x20000000UL;
    keyq_head = keyq_tail = ev_pending = n_keys = mock_global_queued = 0;
    plat_key(&key, 1);
    mock_irq_mask = 1;
    dispatch_global_event();
    check(n_init_state_calls == state_calls && !n_keys && keyq_head != keyq_tail,
          "keys: 98 global event with IF clear leaves the queue and skips the dynalink");
    mock_version = 0x400;
    plat_kick();
    dispatch_global_event();
    check(n_init_state_calls == state_calls + 1 && n_keys == 1 && keyq_head == keyq_tail,
          "keys: 95 global event keeps its legacy init state call");
    mock_irq_mask = mock_init_state = 0;
    mock_version = saved_version;
}

static void test_global_event_failure(void)
{
    u8 key = 0x9E;
    ev_pending = mock_global_queued = n_keys = 0;
    mock_init_state = 0x20000000UL;
    mock_global_fail = 1;
    plat_key(&key, 1);
    dispatch_global_event();
    check(!ev_pending && !n_keys && keyq_head != keyq_tail,
          "keys: allocation failure leaves work queued without claiming an event");
    mock_global_fail = 0;
    fire_timer();
    dispatch_global_event();
    check(n_keys == 1 && mock_last_key == key && keyq_head == keyq_tail,
          "keys: the next poll delivers the release without another producer");

    mock_priority_fail = 1;
    fire_timer();
    check(!ev_pending && !mock_global_queued && poll_timer,
          "poll: failed event allocation leaves the timer available for retry");
    mock_priority_fail = 0;
    n_core_poll = 0;
    fire_timer();
    dispatch_global_event();
    check(n_core_poll == 1 && !ev_pending, "poll: next timer callback queues a real event");
    mock_init_state = 0;
}

static void test_keyboard_start(void)
{
    struct pnode node;

    memset(&node, 0, sizeof(node));
    node.kind = PK_INPUT;
    strcpy(node.id, "ACPI\\PNP0303");
    core_up = started = poll_timer = 0;
    kbc_kbd_sink = NULL;
    mock_page_fail = 1;
    check(pkg_child_config(&node, DDK_CONFIG_START) == CR_FAILURE, "keyboard: core failure stops CONFIG_START");
    check(!kbc_kbd_sink && !node.started, "keyboard: failed start leaves the sink uninstalled");
    mock_page_fail = 0;
    check(pkg_child_config(&node, DDK_CONFIG_START) == CR_SUCCESS, "keyboard: CONFIG_START succeeds with core up");
    check(kbc_kbd_sink == vxd_kbd_sink, "keyboard: successful start installs the VKD sink");
}

static void ps2_test_boot(void)
{
    ps2_adopt_done = ps2_n = ps2_attempted = ps2_adopt_failed = ps2_saved = ps2_backup_dirty = ps2_stand_ins = 0;
    ps2_pre_refreshes = 0;
    pnp_ps2_regfile();
}

static void ps2_test_new_mouse(const char *loader)
{
    memset(mock_mou_backup, 0, sizeof(mock_mou_backup));
    mock_old_options_saved = mock_old_desc_saved = 0;
    mock_had_options[0] = mock_adopt_pending[0] = 0;
    mock_adopt_pending_present = 0;
    mock_regfile[0] = mock_regprevious[0] = mock_regpre[0] = 0;
    mock_desc[0] = mock_options[0] = 0;
    mock_deleted_options = 0;
    memset(mock_extra, 0, sizeof(mock_extra));
    memset(mock_extra_old, 0, sizeof(mock_extra_old));
    strcpy(mock_mouse_loader, loader);
    mock_mouse_selection = "PLATMOU.DRV";
}

static void test_ps2_publish_check(void)
{
    int replacing;
    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=platmou.drv\r\n");
    n_sysini = strlen(mock_sysini);
    for (replacing = 0; replacing < 2; replacing++) {
        int writes = n_file_write;
        ps2_test_new_mouse("*vmouse");
        if (replacing) strcpy(mock_regfile, "previous complete backup");
        mock_rename_no_file = 1;
        n_ps2_publish_fail_logs = n_ps2_write_register_logs = 0;
        memset(ps2_file_logs, 0, sizeof(ps2_file_logs));
        memset(ps2_register_logs, 0, sizeof(ps2_register_logs));
        ps2_test_boot();
        check(n_file_write == writes + 1 && !ps2_saved && !ps2_adopt_done &&
              !strcmp(mock_mouse_loader, "*vmouse") && ps2_published(ps2_dns[0]) == 0 &&
              !mock_regtemp[0] && !mock_regprevious[0] &&
              !strcmp(mock_regfile, replacing ? "previous complete backup" : ""),
              "backup: a successful rename without a file skips adoption and rolls back");
        check(n_ps2_publish_fail_logs == 1 && n_ps2_write_register_logs == 1,
              "backup: logs the failed publish and the raw write registers");
        mock_rename_no_file = 0;
        ms_base += 2000;
        pnp_ps2_regfile();
        check(n_file_write == writes + 2 && ps2_adopt_done &&
              name_is(mock_mouse_loader, "plat.vxd") && ps2_published(ps2_dns[0]) == 1 &&
              pnp_findstr(mock_regfile, "REGEDIT4"),
              "backup: the next poll retries publication before adopting the node");
    }
}

static void test_ps2_backup_read_count(void)
{
    static struct ps2_pre_values values;
    unsigned i;

    mock_system_root = "C:\\WINDOWS";
    ps2_test_new_mouse("PLAT.VXD");
    strcpy(mock_regpre, "REGEDIT4\r\n"
           "[" PS2_CLASS_KEY "Mouse\\0000]\r\n"
           "\"DevLoader\"=\"*vendor\"\r\n"
           "\"DriverDesc\"=\"Vendor mouse driver\"\r\n"
           "[" PS2_ENUM_KEY "ACPI\\PNP0F03]\r\n"
           "\"DeviceDesc\"=\"Vendor mouse\"\r\n");
    memset(&ps2_read_logs, 0, sizeof(ps2_read_logs));
    memset(n_ps2_pre_logs, 0, sizeof(n_ps2_pre_logs));
    n_ps2_read_return_logs = 0;
    mock_ps2_read_chunk = 32;
    for (i = 0; i < 6; i++)
        check(ps2_read_backup(1, "PRE", 0, &values) == 1 &&
              !strcmp(values.value[PS2_LOADER], "*vendor"),
              "backup read: the fixture is accepted over multiple short reads");
    mock_ps2_read_chunk = 0;
    check(n_ps2_read_return_logs == 8, "backup read: logs two read returns on each of four attempts");
    for (i = 0; i < ARRAY_SIZE(n_ps2_pre_logs); i++)
        check(n_ps2_pre_logs[i] == 4, ps2_pre_log_formats[i]);

    strcpy(values.value[PS2_LOADER], "untouched");
    mock_ps2_overread_count = 1;
    check(ps2_read_backup(1, "PRE", 0, &values) == -1 &&
          !mock_ps2_overread_count && !strcmp(values.value[PS2_LOADER], "untouched"),
          "backup read: a count above the first request skips parsing");

    /* After a partial read, an unchecked count can wrap back into the buffer. */
    mock_ps2_read_chunk = 32;
    mock_ps2_overread_count = 2;
    check(ps2_read_backup(1, "PRE", 0, &values) == -1 &&
          !mock_ps2_overread_count && !strcmp(values.value[PS2_LOADER], "untouched"),
          "backup read: a later oversized count skips parsing without wrapping");
    mock_ps2_short_read = 1;
    check(ps2_read_backup(1, "PRE", 0, &values) == -1 &&
          !strcmp(values.value[PS2_LOADER], "untouched"),
          "backup read: a short read followed by zero is retryable");
    check(!ps2_backup_have_disk(1, 0) && !mock_mou_backup[0].kind[0],
          "backup read: a short PRE read leaves PlatBackup unset");
    mock_ps2_short_read = 0;
    mock_ps2_read_chunk = 0;
    check(ps2_backup_have_disk(1, 0) == 1 && !strcmp(mock_mou_backup[0].kind, "real") &&
          !strcmp(mock_mou_backup[0].old[PS2_LOADER], "*vendor"),
          "backup read: a complete retry saves the real backup");
    mock_regpre[0] = 0;
}

extern unsigned have_disk_make_pre(const char *enum_path, const char *class_path,
                                   char *text, unsigned capacity);

static void check_have_disk_values(const struct ps2_pre_values *values)
{
    static const char *const expected[PS2_VALUE_COUNT] = {
        "*vmouse", "Standard PS/2 Port Mouse", "MSMOUSE.INF", "StdPS2",
        NULL, "Standard PS/2 Port Mouse", NULL, "PS2", NULL,
        "(Standard mouse types)", "Microsoft", " 4-23-1999", "*PNP0F0E"
    };
    unsigned i;
    char message[80];
    check(!values->missing && !values->skipped && !values->stand_in,
          "Have Disk: PRE contains real values without restore metadata");
    for (i = 0; i < PS2_VALUE_COUNT; i++) {
        int present = (values->present & (1U << i)) != 0;
        sprintf(message, "Have Disk: original %s", ps2_value_names[i]);
        check(expected[i] ? present && !strcmp(values->value[i], expected[i]) :
                           !present, message);
    }
}

static void test_ps2_have_disk(const char *enum_path, const char *class_path)
{
    static const char *const ids[] = { "Root\\*PNP0F0E\\0000", "ROOT\\*PNP0F0E\\0000" };
    static const char *const drivers[] = { "Mouse\\0000", "Mouse\\0001" };
    static struct ps2_pre_values values;
    char id[200], driver[64];
    unsigned i, j, len;
    int exact, fallback, result;

    mock_system_root = "C:\\WINDOWS";
    ps2_test_new_mouse("PLAT.VXD");
    len = have_disk_make_pre(enum_path, class_path, mock_regpre, sizeof(mock_regpre));
    printf("Have Disk: generated PRE %u bytes, limit %u\n", len, (unsigned)PS2_REG_MAX);
    check(len == 421, "Have Disk: writer publishes the 421-byte PRE fixture");
    if (!len || len >= PS2_REG_MAX - 1) return;
    mock_regpre[len] = 0;
    check(strlen(mock_regpre) == len, "Have Disk: generated PRE has no embedded NUL");
    mock_regpre_bytes = len;

    /* After Have Disk, the hardware Driver value may name a new class key. */
    for (i = 0; i < ARRAY_SIZE(ids); i++) {
        mock_new_id = ids[i];
        for (j = 0; j < ARRAY_SIZE(drivers); j++) {
            mock_mouse_driver_key = drivers[j];
            result = ps2_export_keys(1, id, sizeof(id), driver, sizeof(driver));
            check(result == 1 && !strcmp(id, ids[i]) && !strcmp(driver, drivers[j]),
                  "Have Disk: VxD gets the device ID and class key from CM");
            if (result != 1) continue;
            exact = ps2_parse(mock_regpre, driver, id, 0, &values);
            check(exact == (j == 0), "Have Disk: exact parse matches the original class key");
            if (exact) check_have_disk_values(&values);
            fallback = ps2_parse(mock_regpre, NULL, id, 0, &values);
            check(fallback, "Have Disk: NULL-driver parse matches on the device ID");
            if (fallback) check_have_disk_values(&values);
            result = ps2_read_backup(1, "PRE", 0, &values);
            printf("Have Disk: %s / %s: exact=%d fallback=%d read=%d\n",
                   id, driver, exact, fallback, result);
            check(result == 1, "Have Disk: VxD accepts the generated PRE");
            if (result == 1) check_have_disk_values(&values);
        }
    }
    /* The old loop read again at offset 421, took the mock's requested count
       for bytes read, and rejected the PRE at PS2_REG_MAX. */
    mock_mouse_driver_key = drivers[0];
    check(ps2_backup_have_disk(1, 0) == 1 && !strcmp(mock_mou_backup[0].kind, "real") &&
          !strcmp(mock_mou_backup[0].old[0], "*vmouse") &&
          !strcmp(mock_mou_backup[0].old[2], "MSMOUSE.INF"),
          "Have Disk: Mouse\\0000 on ROOT\\*PNP0F0E\\0000 chooses the real backup");
    mock_mouse_driver_key = NULL;

    /* Append harmless blank lines so length is the only reason to reject it. */
    memset(mock_regpre + len, '\n', PS2_REG_MAX - len);
    mock_regpre_bytes = PS2_REG_MAX - 1;
    check(ps2_read_backup(1, "PRE", 0, &values) == 1,
          "Have Disk: PRE one byte below the size limit still parses");
    mock_regpre_bytes++;
    values.present = ~0U;
    check(ps2_read_backup(1, "PRE", 0, &values) == 0 && values.present == ~0U,
          "Have Disk: PRE at the size limit is rejected before parsing");

    /* The C-string prefix is the complete valid PRE, with bytes beyond its NUL. */
    mock_regpre[len] = 0;
    mock_regpre_bytes = len + 2;
    values.present = ~0U;
    check(ps2_read_backup(1, "PRE", 0, &values) == 0 && values.present == ~0U,
          "Have Disk: strlen shorter than the byte count is rejected before parsing");
    mock_regpre_bytes = 0;
    mock_regpre[0] = 0;
    mock_new_id = NULL;
}

static void test_ps2_persistent_backup(void)
{
    static const char pre[] =
        "REGEDIT4\r\n\r\n"
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0000]\r\n"
        "\"DevLoader\"=\"*vendor\"\r\n"
        "\"DriverDesc\"=\"Vendor mouse driver\"\r\n"
        "\"InfPath\"=\"VENDOR.INF\"\r\n"
        "\"InfSection\"=\"PS2.Vendor\"\r\n"
        "\"MouseDriver\"=\"vendor.drv\"\r\n"
        "\"MouseType\"=\"PS2\"\r\n"
        "\"ComInfo\"=\"serial disabled\"\r\n"
        "\"ProviderName\"=\"Vendor provider\"\r\n"
        "\"DriverDate\"=\"Original date\"\r\n"
        "\"MatchingDeviceId\"=\"*PNP0F03\"\r\n"
        "\"Unrelated\"=\"ignore this\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\ACPI\\PNP0F03]\r\n"
        "\"DeviceDesc\"=\"Vendor \\\"wheel\\\" mouse\"\r\n"
        "\"Mfg\"=\"Vendor manufacturer\"\r\n"
        "\"DriverDesc\"=\"wrong section\"\r\n";
    int writes = n_file_write;

    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=platmou.drv\r\n");
    n_sysini = strlen(mock_sysini);
    ps2_test_new_mouse("*live");
    strcpy(mock_options, "Live options");
    strcpy(mock_desc, "Live mouse");
    strcpy(mock_mou_backup[0].current[0], "Live driver");
    strcpy(mock_mou_backup[0].current[1], "LIVE.INF");
    strcpy(mock_mou_backup[0].current[2], "Live.PS2");
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == ++writes && name_is(mock_mouse_loader, "plat.vxd"),
          "backup: first start publishes the live settings and adopts the mouse");
    check(!strcmp(mock_mou_backup[0].kind, "real") && !strcmp(mock_mou_backup[0].written, "1") &&
          pnp_findstr(mock_regfile, "\"DevLoader\"=\"*live\"") &&
          pnp_findstr(mock_regfile, "\"Options\"=\"Live options\""),
          "backup: real registry values are marked after publication");
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == writes, "backup: second start reuses the file");
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == writes, "backup: third start reuses the file");
    mock_regfile[0] = 0;
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == ++writes &&
          pnp_findstr(mock_regfile, "\"InfSection\"=\"Live.PS2\"") &&
          !strcmp(mock_mou_backup[0].written, "1"), "backup: a missing file is rebuilt from saved values");
    check(pnp_ps2_restore() == 1 && !strcmp(mock_mouse_loader, "*live") &&
          !strcmp(mock_mou_backup[0].current[0], "Live driver") && !strcmp(mock_desc, "Live mouse"),
          "backup: restore reinstates live values");

    ps2_test_new_mouse("PLAT.VXD");
    strcpy(mock_regpre, pre);
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == ++writes && !strcmp(mock_mou_backup[0].kind, "real") &&
          !strcmp(mock_mou_backup[0].old[0], "*vendor") && !strcmp(mock_mou_backup[0].old[2], "VENDOR.INF"),
          "Have Disk: the matching PRE supplies the saved driver values");
    check(pnp_findstr(mock_regfile, "\"DeviceDesc\"=\"Vendor \\\"wheel\\\" mouse\"") &&
          pnp_findstr(mock_regfile, "\"Options\"=\"\"") && !pnp_findstr(mock_regfile, "\"=-") &&
          !pnp_findstr(mock_regfile, "Unrelated") && !pnp_findstr(mock_regfile, "wrong section"),
          "Have Disk: the export preserves allowed values and records missing Options");
    check(pnp_ps2_restore() == 1 && !strcmp(mock_mouse_loader, "*vendor") &&
          !strcmp(mock_mou_backup[0].current[2], "PS2.Vendor") &&
          !strcmp(mock_desc, "Vendor \"wheel\" mouse") && mock_deleted_options,
          "Have Disk: DOS-box restore puts back real values and removes Options if it was absent");
    check(!strcmp(mock_extra[PS2_MOUSE_DRIVER], "vendor.drv") &&
          !strcmp(mock_extra[PS2_MOUSE_TYPE], "PS2") &&
          !strcmp(mock_extra[PS2_COM_INFO], "serial disabled") &&
          !strcmp(mock_extra[PS2_MFG], "Vendor manufacturer") &&
          !strcmp(mock_extra[PS2_PROVIDER], "Vendor provider") &&
          !strcmp(mock_extra[PS2_DRIVER_DATE], "Original date") &&
          !strcmp(mock_extra[PS2_MATCHING_ID], "*PNP0F03"),
          "Have Disk: restore preserves the mouse data and device identity");
    check(!mock_mou_backup[0].kind[0] && !mock_mou_backup[0].written[0] &&
          !mock_mou_backup[0].old[0][0] && !mock_mou_backup[0].missing[0] &&
          !mock_had_options[0] && !mock_old_options_saved && !mock_old_desc_saved &&
          !mock_adopt_pending[0],
          "Have Disk: restore clears backup bookkeeping");

    ps2_test_new_mouse("PLAT.VXD");
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == ++writes && !strcmp(mock_mou_backup[0].kind, "stand-in") &&
          !strcmp(mock_mou_backup[0].written, "1") &&
          !pnp_findstr(mock_regfile, ";PLAT:") && !pnp_findstr(mock_regfile, "\"PlatOld") &&
          pnp_findstr(mock_regfile, "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0000\\PLATPS]") &&
          pnp_findstr(mock_regfile, "\"PlatBackup\"=\"stand-in\""),
          "Have Disk: missing PRE writes and labels the stand-ins once");
    ps2_test_boot();
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == writes, "Have Disk: stand-in exports survive restarts");
    mock_delete_fail = "PlatAdoptPending";
    check(pnp_ps2_restore() < 0 && mock_adopt_pending[0] == '3' &&
          !strcmp(mock_mouse_loader, "*vmouse") && !strcmp(mock_desc, "Standard PS/2 Port Mouse"),
          "Have Disk: failed marker deletion preserves the stand-in result");
    ps2_test_boot();
    check(!strcmp(mock_mouse_loader, "*vmouse") && mock_adopt_pending[0] == '3' && !ps2_n,
          "Have Disk: reboot during stand-in cleanup leaves the restored mouse alone");
    mock_delete_fail = NULL;
    check(pnp_ps2_restore() == PS2_RESTORE_STAND_IN + 1 && !mock_adopt_pending_present,
          "Have Disk: successful cleanup reports the stand-ins and removes the marker");

    ps2_test_new_mouse("PLAT.VXD");
    strcpy(mock_regpre, pre);
    ((char *)pnp_findstr(mock_regpre, "Enum\\ACPI\\PNP0F03"))[-1] = 'X';
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == ++writes && !strcmp(mock_mou_backup[0].kind, "stand-in") &&
          !strcmp(mock_mou_backup[0].old[0], "*vmouse"), "Have Disk: a different Enum key cannot supply values");
    ps2_test_new_mouse("PLAT.VXD");
    strcpy(mock_regpre, pre);
    ((char *)pnp_findstr(mock_regpre, "Mouse\\0000"))[-1] = '5';
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == ++writes && !strcmp(mock_mou_backup[0].kind, "real"),
          "Have Disk: the Enum instance matches even after the Mouse class key changes");

    ps2_test_new_mouse("PLAT.VXD");
    ps2_test_boot();
    writes++;
    strcpy(mock_regpre, pre);
    ps2_attempt_ms = plat_ms() - 2000;
    pnp_ps2_regfile();
    check(ps2_adopt_done && !ps2_stand_ins && n_file_write == ++writes &&
          !strcmp(mock_mou_backup[0].kind, "real") &&
          pnp_findstr(mock_regfile, "\"DevLoader\"=\"*vendor\""),
          "Have Disk: a PRE that arrives in the same session upgrades a stand-in");

    mock_regpre[0] = 0;
    memset(mock_mou_backup, 0, sizeof(mock_mou_backup));
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == ++writes && !strcmp(mock_mou_backup[0].kind, "real") &&
          !strcmp(mock_mou_backup[0].old[0], "*vendor"),
          "Have Disk: a wiped class key recovers the original values from REG");
    strcpy(mock_regprevious, mock_regfile);
    mock_regfile[0] = 0;
    memset(mock_mou_backup, 0, sizeof(mock_mou_backup));
    ps2_test_boot();
    check(ps2_adopt_done && n_file_write == ++writes && !strcmp(mock_mou_backup[0].kind, "real"),
          "Have Disk: a wiped class key also recovers the original values from BAK");

    mock_delete_fail = "PlatOldMissing";
    check(pnp_ps2_restore() < 0 && !strcmp(mock_mouse_loader, "*vendor") &&
          mock_adopt_pending[0] == '2', "restore: interrupted cleanup records its progress");
    ps2_test_boot();
    check(!strcmp(mock_mouse_loader, "*vendor") && mock_adopt_pending[0] == '2' && !ps2_n,
          "restore: reboot after failed cleanup leaves the restored mouse alone");
    mock_delete_fail = NULL;
    mock_mouse_loader[0] = 0;
    check(pnp_ps2_restore() < 0 && mock_adopt_pending[0] == '2',
          "restore: a pending cleanup cannot report success with a missing loader");
    strcpy(mock_mouse_loader, "PLAT.VXD");
    mock_delete_fail = "PlatAdoptPending";
    check(pnp_ps2_restore() < 0 && !strcmp(mock_mouse_loader, "*vendor"),
          "restore: a pending cleanup restores a re-adopted loader before retrying deletion");
    check(mock_adopt_pending[0] == '2' && !mock_mou_backup[0].missing[0],
          "restore: failure to delete the marker leaves it after clearing the backup");
    ps2_test_boot();
    check(!strcmp(mock_mouse_loader, "*vendor") && mock_adopt_pending[0] == '2' && !ps2_n,
          "restore: reboot after final deletion fails leaves the restored mouse alone");
    mock_delete_fail = NULL;
    check(pnp_ps2_restore() == 1 && !mock_adopt_pending_present,
          "restore: retry deletes the remaining marker");
    check(pnp_ps2_restore() == 0 && !mock_adopt_pending[0] && !mock_mou_backup[0].missing[0],
          "restore: retry clears the backup and a further uninstall has nothing to restore");
    strcpy(mock_mouse_loader, "PLAT.VXD");
    strcpy(mock_regpre, pre);
    ((char *)pnp_findstr(mock_regpre, "*vendor"))[-6] = 'V';
    ps2_test_boot();
    check(!strcmp(mock_mou_backup[0].old[0], "*Vendor"),
          "Have Disk: reinstall after restore reads the fresh PRE");

    /* Final real-mode REGEDIT state: the driver is restored and the marker is empty. */
    ps2_test_new_mouse("*vmouse");
    mock_adopt_pending_present = 1;
    ps2_test_boot();
    check(ps2_adopt_done && name_is(mock_mouse_loader, "plat.vxd") &&
          mock_adopt_pending[0] == '1' && !strcmp(mock_mou_backup[0].old[0], "*vmouse"),
          "reinstall: an empty marker after DOS-mode uninstall allows adoption");

    ps2_test_new_mouse("*vmouse");
    mock_adopt_pending_present = 1;
    strcpy(mock_adopt_pending, "0");
    ps2_test_boot();
    check(ps2_adopt_done && name_is(mock_mouse_loader, "plat.vxd") &&
          mock_adopt_pending[0] == '1' && !strcmp(mock_mou_backup[0].old[0], "*vmouse"),
          "reinstall: the legacy zero marker allows adoption");
    check(pkg_devnode_kind("MOUSE\\SERIAL\\0000") != PK_INPUT &&
          pkg_devnode_kind("MOUSE\\PS2\\0000") != PK_INPUT,
          "the Mouse enumerator alone does not identify an INF-supported PS/2 device");

    ps2_test_new_mouse("*vmouse");
    mock_system_root = NULL;
    ps2_adopt_done = ps2_n = ps2_attempted = ps2_adopt_failed = ps2_saved = ps2_backup_dirty = ps2_stand_ins = 0;
}

static void test_ps2_optional_values(void)
{
    const char *loader = "*vmouse";
    int i, reads, attempt;
    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=platmou.drv\r\n");
    n_sysini = strlen(mock_sysini);

    for (i = 0; i < 2; i++) {
        ps2_test_new_mouse("PLAT.VXD");
        strcpy(mock_mou_backup[0].old[0], loader);
        if (i) strcpy(mock_mou_backup[0].missing, "000000");
        strcpy(mock_extra[PS2_MOUSE_DRIVER], "existing.drv");
        strcpy(mock_extra[PS2_MFG], "Existing vendor");
        ps2_test_boot();
        check(ps2_adopt_done && pnp_findstr(mock_regfile, "\"DevLoader\"=\"*vmouse\"") &&
              !pnp_findstr(mock_regfile, "\"MouseDriver\"") && !pnp_findstr(mock_regfile, "\"Mfg\""),
              "legacy PS/2 backup: REG omits optional values outside the mask");
        check(pnp_ps2_restore() == 1 && !strcmp(mock_extra[PS2_MOUSE_DRIVER], "existing.drv") &&
              !strcmp(mock_extra[PS2_MFG], "Existing vendor"),
              "legacy PS/2 backup: live restore also leaves those values alone");
    }

    ps2_test_new_mouse(loader);
    strcpy(mock_extra[PS2_COM_INFO], "opaque data");
    strcpy(mock_extra[PS2_MOUSE_TYPE], "PS2");
    mock_com_info_error = DDK_CR_WRONG_TYPE;
    ps2_test_boot();
    check(ps2_adopt_done && name_is(mock_mouse_loader, "plat.vxd"),
          "adoption: wrong type for optional data does not block driver adoption");
    check(mock_mou_backup[0].missing[PS2_COM_INFO] == '2' && !pnp_findstr(mock_regfile, "\"ComInfo\""),
          "adoption: wrong type for optional data omits it from the backup");
    check(pnp_findstr(mock_regfile, "\"MouseType\"=\"PS2\"") != NULL,
          "adoption: saves valid optional data alongside a skipped value");
    memset(mock_mou_backup, 0, sizeof(mock_mou_backup));
    ps2_test_boot();
    check(ps2_adopt_done && mock_mou_backup[0].missing[PS2_COM_INFO] == '2' &&
          pnp_ps2_restore() == 1 && !strcmp(mock_extra[PS2_COM_INFO], "opaque data"),
          "recovery from REG preserves omitted optional values on live restore");

    ps2_test_new_mouse("PLAT.VXD");
    strcpy(mock_regpre, "REGEDIT4\n[" PS2_CLASS_KEY "Mouse\\0000]\n"
           "\"DevLoader\"=\"*vmouse\"\n\"DriverDesc\"=\"Vendor driver\"\n"
           "\"ComInfo\"=hex:01,02\n[" PS2_ENUM_KEY "ACPI\\PNP0F03]\n");
    strcpy(mock_extra[PS2_COM_INFO], "opaque data");
    ps2_test_boot();
    check(ps2_adopt_done && mock_mou_backup[0].missing[PS2_COM_INFO] == '2' &&
          !pnp_findstr(mock_regfile, "\"ComInfo\"") && pnp_ps2_restore() == 1 &&
          !strcmp(mock_extra[PS2_COM_INFO], "opaque data"),
          "Have Disk: skipped optional PRE values stay untouched on either restore route");
    mock_com_info_error = 0;

    for (i = 0; i < 2; i++) {
        ps2_test_new_mouse("PLAT.VXD");
        if (i)
            strcpy(mock_regpre, "REGEDIT4\n[" PS2_CLASS_KEY "Mouse\\0000]\n"
                   "\"DevLoader\"=\"*vmouse\"\n\"DriverDesc\"=\"Other mouse\"\n"
                   "[" PS2_ENUM_KEY "ACPI\\OTHER]\n");
        ps2_test_boot();
        reads = n_pre_attributes;
        for (attempt = 0; attempt < PS2_PRE_REFRESH_LIMIT + 2; attempt++) {
            ps2_attempt_ms = plat_ms() - 2000;
            pnp_ps2_regfile();
        }
        check(ps2_adopt_done && ps2_stand_ins && n_pre_attributes == reads + PS2_PRE_REFRESH_LIMIT &&
              !pnp_ps2_adopt_due(plat_ms()), i ? "Have Disk: unmatched PRE has a bounded refresh window" :
                                               "Have Disk: absent PRE has a bounded refresh window");
    }

    ps2_test_new_mouse("*vmouse");
    mock_system_root = NULL;
    ps2_adopt_done = ps2_n = ps2_attempted = ps2_adopt_failed = ps2_saved = ps2_backup_dirty = ps2_stand_ins = 0;
    ps2_pre_refreshes = 0;
}

static void test_ps2_adoption(void)
{
    int i, reads;
    dispatch_ps2();
    ps2_write_failures = 0;
    ps2_paths_logged = 0;
    memset(ps2_file_logs, 0, sizeof(ps2_file_logs));
    n_ps2_open_logs = n_ps2_path_logs = n_ps2_cannot_write_logs = 0;
    pnp_init();
    check(vxd_core_start_pnp() == 0, "adoption: starts the core without a PLAT devnode");
    cb->opts2 &= ~OPT2_NOPS2;
    ps2_adopt_done = ps2_n = ps2_attempted = ps2_adopt_failed = 0;
    strcpy(mock_mouse_loader, "*vmouse");
    mock_mouse_selection = "mouse.drv";
    pnp_ps2_regfile();
    check(ps2_adopt_done && !ps2_n && name_is(mock_mouse_loader, "*vmouse"),
          "adoption: controller-only install keeps Windows mouse driver");

    ps2_adopt_done = ps2_attempted = 0;
    mock_init_state = 0x30000000UL;
    exec_dir[0] = config_dir[0] = 0;
    mock_system_root = "C:\\WINDOWS";
    mock_read_fail_at = 0;
    n_file_reads = 0;
    fakecrs.eax = fakecrs.ecx = 1;
    vxd_pmapi(VMH, &fakecrs);
    check(n_file_reads && !ps2_n && !ps2_adopt_done && ps2_attempted == 1,
          "adoption: PM registration can read SYSTEM.INI and allows a transient failure");
    reads = n_file_reads;
    ms_base += 500;
    pnp_input_tick(1);
    check(!ps2_appy && n_file_reads == reads, "adoption: a 500 ms poll cannot retry SYSTEM.INI");
    for (i = 0; i < 7; i++) {
        ms_base += 2000;
        plat_kick();
        reads = n_file_reads;
        dispatch_events();
        check(n_file_reads == reads, "adoption: the poll itself never opens SYSTEM.INI");
        dispatch_ps2();
    }
    check(!ps2_adopt_done && !ps2_n, "adoption: more than five unknown selections remain retryable");

    mock_read_fail_at = (u32)-1;
    strcpy(mock_sysini, "[boot]\r\nmouse.drv = PLATMOU.DRV\r\n");
    n_sysini = (int)strlen(mock_sysini);
    mock_no_root = 1;
    for (i = 0; i < 7; i++) {
        ms_base += 2000;
        pnp_ps2_regfile();
    }
    check(!ps2_adopt_done && !ps2_n, "adoption: repeated root lookup failure remains retryable");
    mock_no_root = 0;
    mock_no_mouse_node = 1;
    ms_base += 2000;
    pnp_ps2_regfile();
    check(!ps2_adopt_done && !ps2_n, "adoption: missing mouse devnode remains retryable");

    mock_no_mouse_node = 0;
    strcpy(mock_options, "Vendor settings");
    mock_backup_fail = 1;
    ms_base += 2000;
    pnp_ps2_regfile();
    mock_backup_fail = 0;
    check(!ps2_adopt_done && !ps2_n &&
          !strcmp(mock_mouse_loader, "*vmouse") && !strcmp(mock_options, "Vendor settings"),
          "adoption: a failed registry backup leaves the loader intact and can retry");

    n_file_write = 0;
    mock_driver_read_fail = 1;
    ms_base += 2000;
    pnp_ps2_regfile();
    mock_driver_read_fail = 0;
    check(ps2_n == 1 && !ps2_saved && !n_file_write && !strcmp(mock_mouse_loader, "*vmouse"),
          "adoption: an unavailable registry path leaves the backup retryable");

    check(!ps2_backup_path(mock_open_path, sizeof(mock_open_path), "R", "BAK") &&
          !ps2_backup_path(mock_open_path, sizeof(mock_open_path), "PLATPS.BAK", "TMP"),
          "regfile: suffix replacement rejects a short path and a wrong extension");

    strcpy(mock_regtemp, "stale temporary file");
    mock_temp_readonly = 1;
    ms_base += 2000;
    pnp_ps2_regfile();
    check(!ps2_saved && !n_file_write && !strcmp(mock_mouse_loader, "*vmouse") &&
          !mock_regtemp[0] && !mock_temp_readonly,
          "adoption: failed open removes the stale read-only temporary file");

    mock_bad_open_path = "C:\\WINDOWS\\SYSTEM\\PLATPS.TMP";
    for (i = 0; i < 3; i++) {
        ms_base += 2000;
        pnp_ps2_regfile();
    }
    mock_bad_open_path = NULL;
    check(n_ps2_open_logs == 2 && n_ps2_path_logs == 3 && n_ps2_cannot_write_logs == 3,
          "adoption: repeated open failures log twice, each path once, and three write warnings");

    strcpy(mock_regfile, "previous complete backup");
    mock_short_write = 1;
    mock_reenter_open = 1;
    ms_base += 2000;
    pnp_ps2_regfile();
    mock_short_write = 0;
    check(ps2_n == 1 && !ps2_saved && n_file_write == 1 && !strcmp(mock_mouse_loader, "*vmouse"),
          "adoption: a short backup write excludes reentry and leaves the loader intact");
    check(mock_restore_during_export < 0, "uninstall: a restore during backup I/O returns a retryable failure");
    check(!strcmp(mock_regfile, "previous complete backup") && !mock_regtemp[0],
          "adoption: a short write leaves the old backup and removes the temporary file");

    mock_close_fail = 1;
    mock_mouse_selection = "PLATMOU.DRV";
    mock_init_state = 0;
    ms_base += 2000;
    pnp_ps2_regfile();
    mock_close_fail = 0;
    mock_init_state = 0x30000000UL;
    mock_mouse_selection = NULL;
    check(!ps2_saved && n_file_write == 2 && !strcmp(mock_mouse_loader, "*vmouse"),
          "adoption: a close failure leaves the backup retryable");
    check(!strcmp(mock_regfile, "previous complete backup"),
          "adoption: a close failure leaves the old backup intact");

    mock_promote_fail = 1;
    ms_base += 2000;
    pnp_ps2_regfile();
    mock_promote_fail = 0;
    check(!ps2_saved && !strcmp(mock_regfile, "previous complete backup") && !mock_regprevious[0],
          "adoption: a failed rename restores the previous complete backup");

    mock_promote_fail = mock_rollback_fail = 1;
    ms_base += 2000;
    pnp_ps2_regfile();
    mock_promote_fail = mock_rollback_fail = 0;
    check(!ps2_saved && !mock_regfile[0] && !mock_regtemp[0] &&
          !strcmp(mock_regprevious, "previous complete backup"),
          "adoption: failed promotion and rollback retain the sole complete BAK for recovery");
    pnp_ps2_log_write_failures();
    check(ps2_logged_failure_total == 8 && n_ps2_cannot_write_logs == 3 && n_ps2_path_logs == 3,
          "adoption: the summary includes all failures after the diagnostic limits");

    mock_second_mouse = 1;
    mock_adopt_fail_value = "DevLoader";
    ms_base += 2000;
    pnp_ps2_regfile();
    mock_adopt_fail_value = NULL;
    check(!strcmp(mock_open_path, "C:\\WINDOWS\\SYSTEM\\PLATPS.TMP"),
          "regfile: uses the SystemRoot SYSTEM directory");
    check(!ps2_adopt_done && ps2_saved == 3 && n_file_write == 5 && !mock_regprevious[0] &&
          !strcmp(mock_mouse_loader, "*vmouse") && !mock_options[0] &&
          !strcmp(mock_old_options, "Vendor settings"),
          "adoption: the complete backup exists before a partial registry write");
    check(pnp_findstr(mock_regfile, "Services\\Class\\Mouse\\0001") != NULL,
          "regfile: covers the second staged mouse before pruning");
    mock_gone_mouse = 2;
    mock_second_mouse = 0;
    mock_promote_fail = 1;
    ms_base += 2000;
    pnp_ps2_regfile();
    mock_promote_fail = 0;
    check(!ps2_adopt_done && ps2_backup_dirty && ps2_saved == 1 &&
          pnp_findstr(mock_regfile, "Services\\Class\\Mouse\\0001"),
          "adoption: failed rewrite keeps pruning dirty even when the saved mask equals wanted");
    ms_base += 2000;
    pnp_ps2_regfile();
    check(ps2_adopt_done && ps2_n == 1 && ps2_saved == 1 && !ps2_backup_dirty &&
          name_is(mock_mouse_loader, "plat.vxd") && n_file_write == 7,
          "adoption: a prune-only retry republishes the backup");
    mock_gone_mouse = 0;
    check(pnp_findstr(mock_regfile, "\"Options\"=\"Vendor settings\"") &&
          !pnp_findstr(mock_regfile, "Services\\Class\\Mouse\\0001") &&
          !pnp_findstr(mock_regfile, "PNP0F0B"),
          "regfile: keeps the first node's options and drops both sections for the vanished node");

    mock_second_mouse = 1;
    mock_gone_mouse = 2;
    mock_gone_mouse_after = 3;    /* present until its values have been read */
    ps2_adopt_done = 0;
    ms_base += 2000;
    pnp_ps2_regfile();
    check(ps2_adopt_done && ps2_n == 1 && ps2_saved == 1 && n_file_write == 8 &&
          !pnp_findstr(mock_regfile, "PNP0F0B"),
          "regfile: a devnode lost during export does not abort publication for the survivor");
    mock_gone_mouse = 0;

    {
        static const u32 errors[] = { DDK_CR_NO_SUCH_VALUE, DDK_CR_WRONG_TYPE, DDK_CR_BUFFER_SMALL };
        int written = n_file_write;
        mock_second_mouse = 0;
        mock_driver_missing = 1;
        strcpy(mock_regprevious, "previous complete backup");
        for (i = 0; i < ARRAY_SIZE(errors); i++) {
            mock_driver_error = errors[i];
            ps2_adopt_done = 0;
            ms_base += 2000;
            pnp_ps2_regfile();
            check(!ps2_adopt_done && ps2_n == 1 && ps2_saved == 1 && n_file_write == written &&
                  mock_regprevious[0] && pnp_findstr(mock_regfile, "Mouse\\0000"),
                  "adoption: transient Driver errors preserve staged nodes and both backups");
        }
        mock_driver_missing = 0;
        mock_empty_id = 1;
        ms_base += 2000;
        pnp_ps2_regfile();
        check(!ps2_adopt_done && ps2_n == 1 && ps2_saved == 1 && n_file_write == written,
              "adoption: an empty device ID is retryable");
        mock_empty_id = 0;
        mock_gone_mouse = 1;
        ms_base += 2000;
        pnp_ps2_regfile();
        check(ps2_adopt_done && !ps2_n && !ps2_saved && n_file_write == written &&
              mock_regprevious[0] && pnp_findstr(mock_regfile, "Mouse\\0000"),
              "adoption: pruning every vanished devnode keeps the previous complete backups");
        mock_gone_mouse = 0;
    }

    mock_options_read_fail = "PlatOldOptions";
    check(pnp_ps2_restore() < 0 && name_is(mock_mouse_loader, "plat.vxd") && mock_adopt_pending[0] == '1',
          "uninstall: a saved Options read failure preserves the loader and pending marker");
    mock_options_read_fail = NULL;
    mock_restore_fail = 1;
    check(pnp_ps2_restore() < 0 && name_is(mock_mouse_loader, "plat.vxd"),
          "uninstall: a failed Options restore leaves the loader available for retry");
    mock_restore_fail = 0;
    mock_version = 0x0400;
    mock_version = 0x030A;
    fakecrs.eax = 3;
    fakecrs.ecx = 0x87654321;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && !restore_appy && fakecrs.ecx == 0x87654321,
          "uninstall: legacy fn 3 fails on a pre-4.0 VMM and preserves ECX");
    fakecrs.eax = 4;
    fakecrs.ecx = 0x87654321;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFD && !restore_appy && fakecrs.ecx == 0x87654321,
          "uninstall: fn 4 reports failure on a pre-4.0 VMM and preserves ECX");
    mock_version = 0x0400;
    fail_appy = thk_restore_appy;
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFD && !restore_appy, "uninstall: failed Appy allocation reports failure");
    fail_appy = NULL;
    mock_no_root = 1;
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    if (restore_appy) {
        restore_appy(0);
        restore_appy = NULL;
    }
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFD && !restore_complete && !restore_appy,
          "uninstall: failure has its own result and consuming it queues nothing");
    fakecrs.eax = 3;
    vxd_v86api(VMH, &fakecrs);
    if (restore_appy) {
        restore_appy(0);
        restore_appy = NULL;
    }
    fakecrs.eax = 3;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && restore_complete && !restore_appy,
          "uninstall: fn 3 observes a failure using the legacy error code");
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFD && !restore_complete && !restore_appy,
          "uninstall: fn 4 consumes the same failure without queuing work");
    mock_no_root = 0;
    mock_second_mouse = mock_second_restore_fail = 1;
    strcpy(mock_second_loader, "PLAT.VXD");
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    restore_appy(0);
    restore_appy = NULL;
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFD && name_is(mock_mouse_loader, "*vmouse") &&
          name_is(mock_second_loader, "plat.vxd") && mock_regfile[0] && mock_regprevious[0],
          "uninstall: a failed second restore overrides the first success and preserves recovery data");
    mock_second_restore_fail = 0;
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    restore_appy(0);
    restore_appy = NULL;
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == PLAT_PS2_STAND_IN && !name_is(mock_second_loader, "plat.vxd"),
          "uninstall: a retry restores the one remaining adopted node");
    mock_second_mouse = 0;
    strcpy(mock_mouse_loader, "PLAT.VXD");
    fakecrs.eax = 3;
    vxd_v86api(VMH, &fakecrs);
    check(!fakecrs.eax && restore_appy, "uninstall: Windows 95 fn 3 accepts the restore");
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFE && restore_appy && name_is(mock_mouse_loader, "plat.vxd"),
          "uninstall: the V86 API queues registry work instead of running CONFIGMG");
    if (restore_appy) {
        restore_appy(0);
        restore_appy = NULL;
    }
    fakecrs.eax = 3;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 1 && restore_complete && !restore_appy &&
          name_is(mock_mouse_loader, "*vmouse") && !strcmp(mock_options, "Vendor settings"),
          "uninstall: fn 3 observes the count without consuming it");
    fakecrs.eax = 3;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 1 && restore_complete && !restore_appy,
          "uninstall: a legacy function-3-only repeat reads the previous result");
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 1 && !restore_complete && !restore_appy && !mock_adopt_pending[0],
          "uninstall: fn 4 receives the completed count after the marker is removed");
    fakecrs.eax = 3;
    vxd_v86api(VMH, &fakecrs);
    check(!fakecrs.eax && restore_appy, "uninstall: a later fn 3 starts a new restore");
    if (restore_appy) {
        restore_appy(0);
        restore_appy = NULL;
    }
    fakecrs.eax = 4;
    vxd_v86api(VMH, &fakecrs);
    check(!fakecrs.eax && !restore_complete && !restore_appy,
          "uninstall: fn 4 consumes the result of the new restore");

    mock_init_state = 0;
    mock_system_root = NULL;
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
}

static void init_static_test(u32 version)
{
    bss_pending = 0; /* Sys_Critical_Init has completed before Device_Init. */
    mock_version = version;
#ifndef PKG_HID
    winmouse_checked = winmouse_present = 0;
#endif
    n_ps2_ready = mock_bios_reporting = com_port = 0;
    core_up = started = poll_timer = poll_suspended = poll_transition = 0;
    static_boot = deferred_boot = mcb_sel = vxd_refdata = 0;
    pm_mouse_pending = pm_mouse_bios_only = ps2_resume_pending = 0;
#ifndef PKG_HID
    boot_options_pending = ini_read = 0;
#endif
    ps2_owner = ps2_managed = 0;
    cb = &cb_storage;
    memset(cb, 0, sizeof(*cb));
    cb->magic = WIN_MAGIC;
    mock_init_state = 0x20000000UL;
    mock_mouse_selection = "platmou.drv";
    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=platmou.drv\r\n");
    n_sysini = strlen(mock_sysini);
    n_core_init = n_timeout_cancel = n_pnp_init = n_private_problem = 0;
}

static void register_static_mouse(void)
{
    fakecrs.eax = fakecrs.ecx = 1;
    fakecrs.ebx = PLAT_PM_MOUSE_ASYNC;
    vxd_pmapi(VMH, &fakecrs);
}

static void test_win95_static_boot(void)
{
    init_static_test(0x400);
    cb = NULL;
    owned_cb = NULL;
    mock_boot_options = "/D";
    check(vxd_control(0x01, VMH, 0, 0, 0) == 0 && n_pnp_init == 1 &&
          vxd_core_up() && n_core_init == 1 && poll_timer && mock_last_timeout_ms == 16 &&
          !batch_timer && !batch_vm_event && cb && (cb->opts & OPT_DEBUG),
          "Windows 95: Device_Init starts the core and its 16 ms poll with profile options");
    check(cb && owned_cb == cb && cb->version == 0x0122 && cb->caps == 0x80000013UL,
          "PLAT standalone control block: version is 0122h and caps is 80000013h");
    vxd_control(0x05, VMH, 0, 0, 0);
    check(vxd_core_up() && !pnp_shutting_down(),
          "Windows 95: System_Exit keeps legacy start admission until critical exit");
    mock_boot_options = NULL;
    vxd_control(0x06, VMH, 0, 0, 0);
    vmm_heap_free(owned_cb);
    cb = &cb_storage;
    owned_cb = NULL;
}

static void test_pm_mouse_shutdown(void)
{
    const u32 config[] = {CONFIG_PRESHUTDOWN, CONFIG_SHUTDOWN};
    int dynamic, i, winhid_lookups = n_winhid_lookups;

    for (dynamic = 0; dynamic < 2; dynamic++) {
        for (i = 0; i < 2; i++) {
            int writes = n_file_write;
            init_static_test(dynamic ? 0x40A : 0x400);
            if (dynamic) {
                dyn_state = DYN_NEW;
                mock_guard_installs = 0;
                check(vxd_control(0x1B, VMH, 0, 0, 0) == 0 && vxd_core_start_pnp() == 0,
                      "dynamic PM mouse: dynamic initialization and core startup succeed");
#ifdef PKG_HID
                check(mock_guard_installs == 1, "a dynamic load sets the VMOUSE guard");
#endif
            } else vxd_control(0x01, VMH, 0, 0, 0);
            ps2_test_new_mouse("*vmouse");
            ps2_adopt_done = ps2_attempted = ps2_n = ps2_saved = ps2_backup_dirty = ps2_stand_ins = 0;
            check(vxd_core_up() && pnp_ps2_adopt_due(plat_ms()),
                  "PM mouse: the running core is ready to stage a PS/2 backup");
            vxd_cmconfig(config[i], 0, 0, 0, 0);
            register_static_mouse();
            check(pnp_shutting_down() && !fakecrs.eax && mcb_sel && !ps2_attempted &&
                  !ps2_n && n_file_write == writes && !mock_regfile[0] &&
                  !strcmp(mock_mouse_loader, "*vmouse"),
                  "PM mouse: late registration succeeds without staging or writing a PS/2 backup");
            fakecrs.eax = 2;
            vxd_pmapi(VMH, &fakecrs);
            vxd_control(0x06, VMH, 0, 0, 0);
        }
    }
    mock_mouse_loader[0] = 0;
    n_winhid_lookups = winhid_lookups;
}

static void test_static_boot(u32 version)
{
    char options[1024];
    int timeouts, state_calls, reads, hw = n_kbc_begin;
    u32 arrival[] = { (u32)mock_winhid_arrival };
    init_static_test(version);
    cb = NULL;
    owned_cb = NULL;
    memcpy(&mock_winhid_ddb[DDB_NAME], PLAT_WINHID_DDB_NAME, 8);
    mock_winhid = 1;
    mock_winhid_ddb[DDB_SERVICES] = (u32)arrival;
    mock_winhid_ddb[DDB_SERVICE_COUNT] = 1;
    memset(options, ' ', sizeof(options) - sizeof("/NOPS2"));
    memcpy(options, "/D /COM1", sizeof("/D /COM1") - 1);
    strcpy(options + sizeof(options) - sizeof("/NOPS2"), "/NOPS2");
    mock_boot_options = options;
    mock_init_reenter = 1;
    timeouts = n_set_timeout;
    state_calls = n_init_state_calls;
    check(vxd_control(0x01, VMH, 0, 0, 0) == 0 && n_pnp_init == 1 &&
          !pnp_nnodes && !n_core_init && !poll_timer && batch_timer &&
          n_set_timeout == timeouts + 1 && mock_last_timeout_ms == 60000 &&
          n_init_state_calls == state_calls,
          "static Device_Init: holds the start behind one long timeout without devnodes, polling or a state query");
    check(cb && owned_cb == cb && com_port == 0x3F8 && (cb->opts & OPT_DEBUG) &&
          !strcmp(mock_parsed_options, options) && (cb->opts2 & OPT2_NOPS2),
          "static Device_Init: allocates the control block and parses all boot options");
    mock_boot_options = NULL;
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=winmouse.drv\r\n");
    n_sysini = strlen(mock_sysini);
    reads = n_file_reads;
    vxd_control(0x31, VMH, 0, 0, 0); /* Kernel32_Initialized */
    check(batch_timer && mock_last_timeout_ms == 1000 && n_timeout_cancel == 1 &&
          n_set_timeout == timeouts + 2 && !batch_priority && !n_core_init,
          "static Kernel32_Initialized: replaces the held timeout with the one-second start");
    n_timeout_cancel = 0;
    fire_batch_timeout();
    check(n_init_state_calls == state_calls && batch_priority && !n_core_init,
          "static timeout: queues the priority event without querying state or starting the core");
    dispatch_batch();
    check(!n_core_init && !poll_timer && batch_timer && mock_last_timeout_ms == 1000,
          "static Appy: early VMM state keeps the core cold and rearms at one second");
    mock_init_state = SYSSTATE_KERNEL32INITED - 1;
    fire_batch();
    check(!n_core_init && !poll_timer && batch_timer && mock_last_timeout_ms == 1000 &&
          n_kbc_begin == hw, "static Appy: later bootstrap states keep the quiet wait");
    mock_init_state = SYSSTATE_KERNEL32INITED;
    mock_irq_mask = 1;
    state_calls = n_init_state_calls;
    fire_batch();
    mock_irq_mask = 0;
    check(n_init_state_calls == state_calls && !n_core_init && mock_last_timeout_ms == 1000,
          "static Appy: IF clear prevents the init-state dynalink and defers startup");
    fire_batch();
    check(vxd_core_up() && n_core_init == 1 && !batch_timer && !pnp_nnodes,
          "static Appy: starts at KERNEL32INITED without any device request");
    check(!mcb_sel && !(cb->opts & OPT_NOI2C) && n_file_reads == reads,
          "static Appy: the cached boot selection wins over a conflicting SYSTEM.INI");
    check(vxd_control(0x01, VMH, 0, 0, 0) == 0 && n_pnp_init == 1 && !batch_timer &&
          n_core_init == 1, "static Device_Init: duplicate preserves the running core");
    check(!n_winhid_lookups && !n_plat_arrivals, "static Device_Init: does not notify winhid");
    mock_winhid = 0;
    mock_winhid_ddb[DDB_SERVICES] = 0;
    n_core_shutdown = 0;
    vxd_control(0x05, VMH, 0, 0, 0);
    check(vxd_core_up() && pnp_shutting_down() && !n_core_shutdown,
          "static System_Exit: closes admission and leaves core cleanup for critical exit");
    vxd_control(0x06, VMH, 0, 0, 0);
    check(!vxd_core_up() && pnp_shutting_down() && n_core_shutdown == 1 && n_timeout_cancel == 1,
          "static critical exit: shuts down the core and PnP once");

    vmm_heap_free(owned_cb);
    cb = &cb_storage;
    owned_cb = NULL;
}

static void test_static_wait_limit(int if_clear)
{
    int i, paced = 1, times = n_set_timeout, state_calls = n_init_state_calls;
    init_static_test(0x45A);
    mock_init_state = 0;
    n_wait_limit_logs = 0;
    vxd_control(0x01, VMH, 0, 0, 0);
    mock_irq_mask = if_clear;
    for (i = 0; i < 119 && batch_timer; i++) {
        fire_batch();
        paced &= batch_timer && !n_core_init && !poll_timer && mock_last_timeout_ms == 1000;
    }
    check(paced && i == 119 && n_set_timeout == times + 120 && !n_wait_limit_logs,
          "static wait limit: stays cold and rearms at one second through try 119");
    fire_batch();
    mock_irq_mask = 0;
    check(vxd_core_up() && n_core_init == 1 && poll_timer && mock_last_timeout_ms == 16 &&
          !batch_timer && n_init_state_calls == state_calls + (if_clear ? 0 : 120),
          "static wait limit: starts through Appy on try 120 with zero state or IF clear");
    fire_batch();
    check(n_wait_limit_logs == 1 && wait_limit_tries == 120 &&
          wait_limit_state == (if_clear ? SYSSTATE_IF_CLEAR : 0),
          "static wait limit: logs the fallback once with its state and try count");
    vxd_control(0x06, VMH, 0, 0, 0);
}

/* The order of the messages of a start. Nothing of the batch is scheduled
   before Kernel32_Initialized; Windows 95 has no deferred start. */
static void test_static_boot_order(u32 version)
{
    int times, cancels;

    init_static_test(version);
    mock_boot_options = "/NOPS2";
    times = n_set_timeout;
    vxd_control(0x01, VMH, 0, 0, 0); /* Device_Init */
    mock_boot_options = NULL;
    if (version == 0x400) {
        check(!batch_timer && !batch_core_start, "boot order 95: the core starts without a batch");
        vxd_control(0x02, VMH, 0, 0, 0);
        vxd_control(0x31, VMH, 0, 0, 0);
        check(!batch_timer && !batch_core_start, "boot order 95: the messages queue no batch");
        vxd_control(0x06, VMH, 0, 0, 0);
        return;
    }
    vxd_control(0x02, VMH, 0, 0, 0); /* Init_Complete */
    vxd_control(0x03, VMH, 0, 0, 0);
    register_static_mouse();
    check(fakecrs.eax == PLAT_PM_MOUSE_PENDING && n_set_timeout == times + 1 &&
          mock_last_timeout_ms == 60000 && batch_timer && !batch_priority && !batch_appy,
          "boot order: messages and a mouse registration before KERNEL32 add no work");
    mock_init_state = SYSSTATE_KERNEL32INITED;
    cancels = n_timeout_cancel;
    vxd_control(0x31, VMH, 0, 0, 0);
    check(n_timeout_cancel == cancels + 1 && n_set_timeout == times + 2 &&
          mock_last_timeout_ms == 1000 && !n_core_init,
          "boot order: Kernel32_Initialized arms the one-second start");
    vxd_control(0x31, VMH, 0, 0, 0);
    check(n_set_timeout == times + 2, "boot order: a second message arms nothing");
    fire_batch();
    check(vxd_core_up() && n_core_init == 1, "boot order: the start runs after the message");
    vxd_control(0x06, VMH, 0, 0, 0);

    /* The message never comes: the long timeout starts the batch. */
    init_static_test(version);
    mock_boot_options = "/NOPS2";
    vxd_control(0x01, VMH, 0, 0, 0);
    mock_boot_options = NULL;
    mock_init_state = SYSSTATE_KERNEL32INITED;
    fire_batch();
    check(vxd_core_up() && n_core_init == 1, "boot order: without the message the start still runs");
    vxd_control(0x06, VMH, 0, 0, 0);

    /* No time-out for the one-second start: the long one stays. */
    init_static_test(version);
    mock_boot_options = "/NOPS2";
    vxd_control(0x01, VMH, 0, 0, 0);
    mock_boot_options = NULL;
    cancels = n_timeout_cancel;
    mock_timeout_fail = 1;
    vxd_control(0x31, VMH, 0, 0, 0);
    mock_timeout_fail = 0;
    check(batch_timer && n_timeout_cancel == cancels,
          "boot order: a failed one-second time-out leaves the long one armed");
    mock_init_state = SYSSTATE_KERNEL32INITED;
    fire_batch();
    check(vxd_core_up() && n_core_init == 1, "boot order: the long time-out then starts the core");
    vxd_control(0x06, VMH, 0, 0, 0);

    /* A shutdown while held withdraws the timeout. */
    init_static_test(version);
    mock_boot_options = "/NOPS2";
    vxd_control(0x01, VMH, 0, 0, 0);
    mock_boot_options = NULL;
    vxd_control(0x05, VMH, 0, 0, 0);
    vxd_control(0x06, VMH, 0, 0, 0);
    check(!batch_timer && !vxd_core_up(), "boot order: a shutdown while held leaves no timeout");
}

static void test_static_queue_recovery(void)
{
    struct pnode *key;
    int i, timeouts;
    u32 clock_step = mock_systime_step;
    init_static_test(0x40A);
    mock_boot_options = "/NOPS2";
    mock_timeout_fail = 1;
    vxd_control(0x01, VMH, 0, 0, 0);
    mock_boot_options = NULL;
    check(!batch_timer && batch_core_start == BATCH_BOOT && !pnp_nnodes,
          "static recovery: initial timeout failure retains the independent boot request");
    mock_timeout_fail = 0;
    mock_guard_installs = 0;
    vxd_control(0x02, VMH, 0, 0, 0); /* Init_Complete */
#ifdef PKG_HID
    check(mock_guard_installs == 1, "Init_Complete sets the VMOUSE guard");
#endif
    check(batch_timer && mock_last_timeout_ms == 60000,
          "static recovery: Init_Complete retries the failed allocation, still held");

    mock_priority_fail = mock_timeout_fail = 1;
    fire_batch_timeout();
    check(!batch_timer && !batch_vm_event && batch_core_start == BATCH_BOOT && batch_queue_failures == 1,
          "static recovery: priority event and replacement timeout failure retain the request");
    mock_priority_fail = mock_timeout_fail = 0;
    vxd_control(0x31, VMH, 0, 0, 0); /* Kernel32_Initialized */
    check(batch_timer && mock_last_timeout_ms == 1000 && !batch_queue_failures,
          "static recovery: Kernel32_Initialized rearms the cold batch");

    fail_appy = thk_batch_appy;
    mock_timeout_fail = 1;
    fire_batch();
    check(!batch_timer && !batch_vm_event && batch_core_start == BATCH_BOOT && batch_queue_failures == 1,
          "static recovery: failed Appy allocation and replacement timeout retain the request");
    fail_appy = NULL;
    mock_timeout_fail = 0;
    vxd_cmenum(CONFIG_ENUMERATE, 0, 0, 0, 0);
    check(batch_timer && mock_last_timeout_ms == 1000,
          "static recovery: a later PnP callback rearms the cold batch");

    mock_timeout_fail = 1;
    fire_batch();
    mock_timeout_fail = 0;
    vxd_control(0x03, VMH, 0, 0, 0); /* ordinary Control message */
    mock_init_state = SYSSTATE_KERNEL32INITED;
    fire_batch();
    check(vxd_core_up() && n_core_init == 1 && !pnp_nnodes && !batch_queue_failures,
          "static recovery: an ordinary Control message recovers the quiet rearm and starts without devnodes");
    vxd_control(0x06, VMH, 0, 0, 0);

    init_static_test(0x40A);
    mock_systime_step = 0;
    mock_timeout_fail = 1;
    timeouts = n_set_timeout;
    vxd_control(0x01, VMH, 0, 0, 0);
    for (i = 0; i < 125; i++) {
        mock_systime++;
        vxd_control(0x02, VMH, 0, 0, 0);
    }
    check(n_set_timeout == timeouts + 126 && !batch_timer && !batch_vm_event && !vxd_core_up(),
          "static recovery: a burst of 126 failures in 125 ms does not exhaust the time limit");
    mock_timeout_fail = 0;
    mock_systime_step = clock_step;
    vxd_control(0x02, VMH, 0, 0, 0);
    mock_init_state = SYSSTATE_KERNEL32INITED;
    fire_batch();
    check(vxd_core_up() && n_core_init == 1 && !batch_queue_failures,
          "static recovery: allocation after the burst reaches Appy and starts the core");
    vxd_control(0x06, VMH, 0, 0, 0);

    init_static_test(0x40A);
    mock_systime_step = 0;
    mock_systime = 0xFFFFFF00UL;
    vxd_control(0x01, VMH, 0, 0, 0);
    key = pnp_node_alloc();
    key->dn = 0x5556;
    key->kind = PK_INPUT;
    strcpy(key->id, "ACPI\\PNP0303");
    register_static_mouse();
    check(fakecrs.eax == PLAT_PM_MOUSE_PENDING && pm_mouse_pending &&
          vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS &&
          key->core_pending && !key->started,
          "static recovery: PLATMOU and the keyboard have accepted starts before expiry");
    fail_appy = thk_batch_appy;
    mock_timeout_fail = 1;
    fire_batch();
    timeouts = n_set_timeout;
    mock_systime += 119999UL;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(n_set_timeout == timeouts + 1 && !batch_timer && !vxd_core_up() &&
          pm_mouse_pending && key->core_pending && !n_ps2_ready && !n_private_problem,
          "static recovery: accepted starts are still pending just before expiry across clock wrap");
    mock_systime++;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(n_set_timeout == timeouts + 1 && !batch_timer && !batch_vm_event && !vxd_core_up() &&
          !pm_mouse_pending && pm_mouse_bios_only && n_ps2_ready == 1 && mock_bios_reporting &&
          !key->core_pending && !key->started && !key->retry_pci &&
          n_private_problem == 1 && last_problem_dn == key->dn,
          "static recovery: expiry completes the PM and keyboard starts with failure");
    mock_timeout_fail = 0;
    fail_appy = NULL;
    mock_systime_step = clock_step;
    vxd_cmenum(CONFIG_ENUMERATE, 0, 0, 0, 0);
    mock_init_state = SYSSTATE_KERNEL32INITED;
    fire_batch();
    check(vxd_core_up() && n_core_init == 1 && !key->started &&
          n_private_problem == 1 && n_ps2_ready == 1 && mock_bios_reporting,
          "static recovery: a later PnP retry starts the core without replaying failed requests");
    vxd_control(0x06, VMH, 0, 0, 0);

    init_static_test(0x40A);
    mock_systime_step = 0;
    mock_timeout_fail = 1;
    vxd_control(0x01, VMH, 0, 0, 0);
    mock_systime += 119999UL;
    mock_timeout_fail = 0;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(batch_timer && !batch_queue_failures,
          "static recovery: a successful timeout ends the allocation failure window");
    mock_timeout_fail = mock_priority_fail = 1;
    fire_batch_timeout();
    mock_systime++;
    timeouts = n_set_timeout;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(n_set_timeout == timeouts + 1 && batch_queue_failures == 2,
          "static recovery: a failure after timeout success can retry past the old deadline");
    mock_timeout_fail = mock_priority_fail = 0;
    vxd_control(0x06, VMH, 0, 0, 0);

    /* The timer allocation keeps succeeding while the event allocation fails:
       the window still expires and every accepted start completes once. */
    init_static_test(0x40A);
    mock_systime_step = 0;
    vxd_control(0x01, VMH, 0, 0, 0);
    key = pnp_node_alloc();
    key->dn = 0x5557;
    key->kind = PK_INPUT;
    strcpy(key->id, "ACPI\\PNP0303");
    register_static_mouse();
    check(fakecrs.eax == PLAT_PM_MOUSE_PENDING && pm_mouse_pending &&
          vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS &&
          key->core_pending && !key->started,
          "static recovery: starts accepted before an event-only allocation failure");
    fail_appy = thk_batch_appy;
    for (i = 0; i < 125 && batch_timer; i++) {
        mock_systime += 1000;
        fire_batch();
    }
    check(i > 100 && i < 125 && !batch_timer && !batch_vm_event && !vxd_core_up() &&
          pm_mouse_pending && key->core_pending && !n_private_problem,
          "static recovery: timer successes do not hold the event failure window open");
    timeouts = n_set_timeout;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(!pm_mouse_pending && pm_mouse_bios_only && n_ps2_ready == 1 && mock_bios_reporting &&
          !key->core_pending && !key->started &&
          n_private_problem == 1 && last_problem_dn == key->dn && !batch_queue_failures,
          "static recovery: event-only failure expiry completes each accepted start once");
    vxd_control(0x02, VMH, 0, 0, 0);
    check(n_ps2_ready == 1 && n_private_problem == 1, "static recovery: expiry completes only once");
    fail_appy = NULL;
    vxd_cmenum(CONFIG_ENUMERATE, 0, 0, 0, 0);
    check(batch_timer, "static recovery: a later PnP callback re-arms the core start after expiry");
    vxd_control(0x06, VMH, 0, 0, 0);

    /* A lifecycle rearm or a new PLATMOU registration between failed events
       must not restart or erase the window. */
    init_static_test(0x40A);
    mock_systime_step = 0;
    vxd_control(0x01, VMH, 0, 0, 0);
    key = pnp_node_alloc();
    key->dn = 0x5558;
    key->kind = PK_INPUT;
    strcpy(key->id, "ACPI\\PNP0303");
    check(vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS && key->core_pending,
          "static recovery: keyboard start accepted before interleaved rearms");
    fail_appy = thk_batch_appy;
    mock_systime += 1000;
    fire_batch();
    mock_timeout_fail = 1;
    mock_systime += 1000;
    fire_batch();
    mock_timeout_fail = 0;
    for (i = 0; i < 100; i++) {
        mock_systime += 1000;
        vxd_cmenum(CONFIG_ENUMERATE, 0, 0, 0, 0);
        if (batch_timer) fire_batch();
        else { mock_timeout_fail = 1; fire_batch(); mock_timeout_fail = 0; }
    }
    check(batch_queue_failures && key->core_pending && !n_private_problem,
          "static recovery: lifecycle rearms keep the window running");
    mock_systime += 21000;
    fire_batch();
    register_static_mouse();
    check(batch_queue_failures && key->core_pending && !n_private_problem,
          "static recovery: a PLATMOU registration after expiry keeps the window");
    vxd_control(0x02, VMH, 0, 0, 0);
    check(!key->core_pending && n_private_problem == 1 && last_problem_dn == key->dn &&
          !pm_mouse_pending && pm_mouse_bios_only,
          "static recovery: expiry after interleaved rearms completes every accepted start once");
    fail_appy = NULL;
    vxd_control(0x06, VMH, 0, 0, 0);

    /* Expiry observed by a callback while a timer or a priority event is
       outstanding, with no earlier timer failure. */
    init_static_test(0x40A);
    mock_systime_step = 0;
    vxd_control(0x01, VMH, 0, 0, 0);
    key = pnp_node_alloc();
    key->dn = 0x5559;
    key->kind = PK_INPUT;
    strcpy(key->id, "ACPI\\PNP0303");
    register_static_mouse();
    check(fakecrs.eax == PLAT_PM_MOUSE_PENDING && pm_mouse_pending &&
          vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS && key->core_pending,
          "static recovery: starts accepted before timer-only rearms");
    fail_appy = thk_batch_appy;
    for (i = 0; i < 119; i++) {
        mock_systime += 1000;
        fire_batch();
    }
    check(batch_timer && batch_queue_failures && !restart_pci && key->core_pending,
          "static recovery: successful timer rearms leave the window running");
    mock_systime += 2000;
    n_ps2_ready = 0;
    n_timeout_cancel = 0;
    n_bad_context = 0;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(!batch_timer && !batch_vm_event && !pm_mouse_pending && pm_mouse_bios_only &&
          !key->core_pending && n_ps2_ready == 1 && n_private_problem == 1 &&
          n_timeout_cancel == 1 && !n_bad_context,
          "static recovery: a callback at the deadline cancels the live timer and completes once");
    vxd_control(0x02, VMH, 0, 0, 0);
    check(n_ps2_ready == 1 && n_private_problem == 1 && n_timeout_cancel == 1,
          "static recovery: a second callback after the timer expiry replays nothing");
    vxd_control(0x06, VMH, 0, 0, 0);

    init_static_test(0x40A);
    mock_systime_step = 0;
    vxd_control(0x01, VMH, 0, 0, 0);
    key = pnp_node_alloc();
    key->dn = 0x555A;
    key->kind = PK_INPUT;
    strcpy(key->id, "ACPI\\PNP0303");
    check(vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS && key->core_pending,
          "static recovery: keyboard start accepted before the priority-event order");
    fail_appy = thk_batch_appy;
    for (i = 0; i < 125 && batch_timer; i++) {
        mock_systime += 1000;
        fire_batch();
    }
    register_static_mouse();
    check(fakecrs.eax == PLAT_PM_MOUSE_PENDING && pm_mouse_pending && batch_timer,
          "static recovery: a late registration is accepted and rearms the timer");
    fire_batch_timeout();
    check(batch_vm_event && key->core_pending,
          "static recovery: the rearmed timer queued a priority event");
    n_ps2_ready = 0;
    n_bad_context = 0;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(!batch_vm_event && !batch_timer && !batch_priority && !pm_mouse_pending && pm_mouse_bios_only &&
          !key->core_pending && n_ps2_ready == 1 && n_private_problem == 1 && !n_bad_context,
          "static recovery: expiry cancels the priority event and completes PLATMOU and the keyboard once");
    dispatch_batch();
    vxd_control(0x02, VMH, 0, 0, 0);
    check(n_ps2_ready == 1 && n_private_problem == 1 && !pm_mouse_pending && !key->core_pending,
          "static recovery: a late dispatch and a second callback replay nothing");
    fail_appy = NULL;
    fail_appy = NULL;
    mock_systime_step = clock_step;
    vxd_control(0x06, VMH, 0, 0, 0);
}

static void test_static_shutdown_gate(void)
{
    int i;
    const u32 messages[] = {0x04, 0x05, 0x24, 0x32};
    const u32 state[] = {SYSSTATE_KERNEL32TERMINATED, 0xE0000000UL};
    int nmsg = sizeof(messages) / sizeof(messages[0]);
    u32 timer, event;

    init_static_test(0x45A);
    vxd_control(0x01, VMH, 0, 0, 0);
    timer = batch_timer;
    mock_other_vm = 1;
    vxd_control(0x0A, vmm_cur_vm(), 0, 0, 0); /* VM_TERMINATE */
    check(!pnp_shutting_down() && timer && batch_timer == timer && batch_pending(),
          "DOS box: VM_TERMINATE preserves the queued boot timeout and start admission");
    mock_other_vm = 0;
    fire_batch_timeout();
    event = batch_vm_event;
    mock_other_vm = 1;
    vxd_control(0x27, vmm_cur_vm(), 0, 0, 0); /* VM_TERMINATE2 */
    mock_other_vm = 0;
    register_static_mouse();
    check(!pnp_shutting_down() && event && batch_vm_event == event && batch_priority &&
          fakecrs.eax == PLAT_PM_MOUSE_PENDING,
          "DOS box: VM_TERMINATE2 preserves the queued event and accepts a new start");
    mock_init_state = SYSSTATE_KERNEL32INITED;
    dispatch_batch();
    check(vxd_core_up() && !pm_mouse_pending && n_ps2_ready == 1,
          "DOS box: the preserved batch starts the core and completes the PM request");
    vxd_control(0x06, VMH, 0, 0, 0);

    for (i = 0; i < nmsg + sizeof(state) / sizeof(state[0]); i++) {
        init_static_test(0x45A);
        vxd_control(0x01, VMH, 0, 0, 0);
        register_static_mouse();
        mock_init_state = i < nmsg ? SYSSTATE_KERNEL32INITED : state[i - nmsg];
        if (i < nmsg) vxd_control(messages[i], VMH, 0, 0, 0);
        fire_batch();   /* also exercise a stale timeout after cancellation */
        register_static_mouse();
        check(pnp_shutting_down() && !batch_timer && !batch_vm_event && !batch_pending() &&
              !pm_mouse_pending && !n_ps2_ready && !n_core_init && fakecrs.eax == 0xFFFF,
              "static shutdown: Control or the Appy state gate cancels a cold boot without a PLAT devnode");
        vxd_control(0x06, VMH, 0, 0, 0);
    }
}

/* record 0027 sections 3.3 and 7: the PnP ids the gate reads, and the
   absolute sink of the PS/2 route */
static void test_ps2_identity_and_absolute(void)
{
#ifdef PKG_HID
    WH_PS2_IDENTITY id;
    struct pnode *key, *pad;

    reset_mocks();
    gate_owner = 0;                 /* a start without a devnode */
    memset(&id, 0, sizeof(id));
    check(wh_ps2_identity(WH_PS2_AUX_PORT, &id) == WH_ABSENT, "PS/2 identity: no mouse devnode names nothing");
    key = pnp_node_alloc();
    key->dn = 0x5556;
    key->kind = PK_INPUT;
    strcpy(key->id, "ACPI\\PNP0303");
    check(wh_ps2_identity(WH_PS2_AUX_PORT, &id) == WH_ABSENT, "PS/2 identity: a keyboard devnode is no pad");
    pad = pnp_node_alloc();
    pad->dn = 0x5557;
    pad->kind = PK_INPUT;
    strcpy(pad->id, "ACPI\\FLT0101\\0");
    check(pkg_devnode_kind(pad->id) == PK_INPUT, "PS/2 identity: a FocalTech devnode is an input device");
    check(wh_ps2_identity(WH_PS2_AUX_PORT, &id) == WH_OK && !strcmp(id.pnp[0], "FLT0101") && !id.pnp[1][0] &&
          !id.manufacturer[0], "PS/2 identity: the pad's own id without the enumerator and instance");
    memset(&id, 0, sizeof(id));
    strcpy(pad->id, "BIOS\\*PNP0F13\\00");
    check(wh_ps2_identity(WH_PS2_AUX_PORT, &id) == WH_OK && !strcmp(id.pnp[0], "PNP0F13"),
          "PS/2 identity: a BIOS devnode loses its star");
    check(wh_ps2_identity(WH_PS2_AUX_PORT + 1, &id) == WH_ABSENT, "PS/2 identity: only the aux port");
    {
        int i;

        for (i = 0; i < WH_PS2_PNP_IDS; i++) {
            pad = pnp_node_alloc();
            pad->dn = 0x5560 + i;
            pad->kind = PK_INPUT;
            strcpy(pad->id, i < WH_PS2_PNP_IDS - 1 ? "ACPI\\PNP0F03\\0" : "ACPI\\FLT0102\\0");
        }
        gate_owner = pad->dn;
        memset(&id, 0, sizeof(id));
        check(wh_ps2_identity(WH_PS2_AUX_PORT, &id) == WH_OK && !strcmp(id.pnp[0], "FLT0102") && !id.pnp[1][0],
              "PS/2 identity: the devnodes before it do not hide it");
        gate_owner = 0;
    }
#endif

    reset_mocks();
    vxd_ps2_mouse_abs(1234, 5678, 0, 0, 1);
    check(m_absnew && m_absx == 1234 && m_absy == 5678 && m_ps2_buttons == 1 && !m_usb_buttons && m_buttons == 1,
          "PS/2 absolute: position with the PS/2 buttons");
    plat_mouse_abs(10, 10, 0, 0, 0);
    check(m_buttons == 1, "PS/2 absolute: another pointer's release keeps the PS/2 press");
    vxd_ps2_mouse(0, 0, 0, 0, 0);
    check(!m_buttons, "PS/2 absolute: a relative PS/2 packet releases it");
    reset_mocks();
}

static void test_static_start_requests(void)
{
    struct pnode *key, *mouse, *amd;
    int hw, timeouts, state_calls;
    init_static_test(0x40A);
    vxd_control(0x01, VMH, 0, 0, 0);
    key = pnp_node_alloc();
    key->dn = 0x5556;
    key->kind = PK_INPUT;
    strcpy(key->id, "ACPI\\PNP0303");
    mouse = pnp_node_alloc();
    mouse->dn = 0x5557;
    mouse->kind = PK_INPUT;
    strcpy(mouse->id, "ACPI\\PNP0F13");
    amd = pnp_node_alloc();
    amd->dn = 0x5558;
    amd->kind = PK_ACPI_I2C;
    mock_init_state = SYSSTATE_KERNEL32INITED - 1;
    hw = n_kbc_begin;
    state_calls = n_init_state_calls;
    register_static_mouse();
    check(fakecrs.eax == PLAT_PM_MOUSE_PENDING && !mock_bios_reporting &&
          vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS && key->core_pending && !key->started &&
          vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0) == CR_SUCCESS &&
          mouse->core_pending && !mouse->started &&
          vxd_cmconfig(DDK_CONFIG_START, 0, amd->dn, 0, 0) == CR_SUCCESS && amd->started &&
          !poll_timer && !n_core_init && n_kbc_begin == hw && n_init_state_calls == state_calls,
          "static entry points: PM and CONFIG_START defer below the gate without hardware or a state query");
    fire_batch();
    timeouts = n_set_timeout;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, amd->dn, 0, 0) == CR_SUCCESS && n_set_timeout == timeouts,
          "static wait: a new request shares the existing one-second timeout");
    mock_init_state = SYSSTATE_KERNEL32INITED;
    register_static_mouse();
    check(fakecrs.eax == PLAT_PM_MOUSE_PENDING &&
          vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS &&
          vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0) == CR_SUCCESS &&
          !n_core_init && !poll_timer && n_kbc_begin == hw,
          "static entry points: Appy-only even after the threshold is reached");
    vxd_cmconfig(DDK_CONFIG_STOP, 0, key->dn, 0, 0);
    vxd_cmconfig(DDK_CONFIG_STOP, 0, mouse->dn, 0, 0);
    vxd_cmconfig(DDK_CONFIG_STOP, 0, amd->dn, 0, 0);
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    check(!key->started && !key->core_pending && !pm_mouse_pending && batch_timer &&
          batch_core_start == BATCH_BOOT,
          "static cancellation: STOP and PM unregister leave the independent boot request");
    mock_page_fail = 1;
    fire_batch();
    check(!n_core_init && !batch_pending() && !batch_timer,
          "static core failure: failed boot completes its request");

    mock_init_state = 0x20000000UL;
    register_static_mouse();
    vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0);
    fire_batch();
    vxd_cmconfig(DDK_CONFIG_STOP, 0, key->dn, 0, 0);
    check(batch_timer && batch_core_start == BATCH_PM && !key->started,
          "static cancellation: keyboard STOP preserves the PM request");
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    timeouts = n_set_timeout;
    fire_batch();
    check(!batch_pending() && !batch_timer && !n_core_init && n_set_timeout == timeouts,
          "static cancellation: removing the last requester cancels the wakeup");
    check(vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS &&
          key->core_pending && !key->started,
          "static keyboard: CM accepts a deferred start while the keyboard stays stopped");
    fire_batch();
    vxd_cmconfig(DDK_CONFIG_STOP, 0, key->dn, 0, 0);
    fire_batch();
    check(!batch_timer && !batch_pending() && !n_core_init && !key->started,
          "static keyboard: stopping the sole requester cancels the one-second wait");
    vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0);
    mock_init_state = SYSSTATE_KERNEL32INITED;
    fire_batch();
    mock_page_fail = 0;
    check(!key->started && !key->core_pending && !batch_timer && !vxd_core_up() &&
          n_private_problem == 1 && last_problem_dn == key->dn,
          "static keyboard: failed core startup clears the start and signals CM");

    register_static_mouse();
    vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0);
    check(batch_timer && pm_mouse_pending && mouse->core_pending,
          "static shutdown: starts are pending before PRESHUTDOWN");
    vxd_cmconfig(CONFIG_PRESHUTDOWN, 0, key->dn, 0, 0);
    fire_batch();
    register_static_mouse();
    check(fakecrs.eax == 0xFFFF && !pm_mouse_pending && !mouse->core_pending && !n_ps2_ready &&
          vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_FAILURE &&
          vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0) == CR_FAILURE &&
          vxd_cmconfig(DDK_CONFIG_START, 0, amd->dn, 0, 0) == CR_FAILURE &&
          vxd_core_start_pnp() == -1 && !batch_timer && !n_core_init,
          "static shutdown: PM, input and AMD starts refuse to queue or start the core");
    vxd_control(0x06, VMH, 0, 0, 0);
}

static void test_static_start_completion(void)
{
    struct pnode *key, *mouse;
    init_static_test(0x45A);
    vxd_control(0x01, VMH, 0, 0, 0);
    key = pnp_node_alloc();
    key->dn = 0x5556;
    key->kind = PK_INPUT;
    strcpy(key->id, "ACPI\\PNP0303");
    mouse = pnp_node_alloc();
    mouse->dn = 0x5557;
    mouse->kind = PK_INPUT;
    strcpy(mouse->id, "ACPI\\PNP0F13");
    check(vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0) == CR_SUCCESS &&
          mouse->core_pending && !mouse->started,
          "static mouse: CM can queue the start before PLATMOU registers");
    register_static_mouse();
    mock_init_state = SYSSTATE_KERNEL32INITED;
    mock_page_fail = 1;
    fire_batch();
    mock_page_fail = 0;
    check(!pm_mouse_pending && pm_mouse_bios_only && n_ps2_ready == 1 && mock_bios_reporting &&
          !mouse->started && !mouse->core_pending && n_private_problem == 1 && last_problem_dn == mouse->dn &&
          !batch_timer && !vxd_core_up(),
          "static mouse: failed core start reports failure to CM and selects the BIOS path");

    register_static_mouse();
    check(vxd_cmconfig(DDK_CONFIG_START, 0, key->dn, 0, 0) == CR_SUCCESS &&
          vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0) == CR_SUCCESS,
          "static input: fresh requests can queue after startup failed");
    fire_batch();
    check(vxd_core_up() && key->started && mouse->started && !key->core_pending &&
          !mouse->core_pending && ps2_owner == mouse->dn && ps2_status() &&
          n_ps2_ready == 2 && !mock_bios_reporting && n_private_problem == 1,
          "static input: Appy completes the accepted keyboard and mouse starts");
    vxd_control(0x06, VMH, 0, 0, 0);
}

static void test_static_mouse_fallback(void)
{
    struct pnode *mouse;
    int resets, allocs, saved_irq = mock_irq;
    init_static_test(0x45A);
    vxd_control(0x01, VMH, 0, 0, 0);
    n_ps2_ready = mock_bios_reporting = n_mouse_reset = 0;
    register_static_mouse();
    check(fakecrs.eax == PLAT_PM_MOUSE_PENDING && !n_ps2_ready && !ps2_held(),
          "static PLATMOU: waits to select the BIOS or VxD path");
    fire_batch();
    check(!n_ps2_ready && !mock_bios_reporting && !ps2_held(),
          "static PLATMOU: leaves the reporting decision pending below the gate");
    mock_ccb_enable_fail = kbc_partial = 1;
    kbc_failure = 6;
    kbc_ccb = 0x32;
    kbc_ccb_ready = kbc_ccb_writes = kbc_busy_reads = 0;
    mock_init_state = SYSSTATE_KERNEL32INITED;
    fire_batch();
    check(vxd_core_up() && !pm_mouse_pending && !ps2_held() && !ps2_status() &&
          n_ps2_ready == 1 && mock_ps2_ready_context == 3 && mock_bios_reporting &&
          mock_resets_at_ps2_ready == 2 && kbc_ccb == 0x32 && kbc_enabled,
          "static PLATMOU: the Appy callback selects BIOS reporting after a failed auxiliary IRQ enable");
    resets = n_mouse_reset;
    allocs = n_cm_alloc;
    mock_irq = 12;
    mouse = pnp_node_alloc();
    mouse->dn = 0x5557;
    mouse->kind = PK_INPUT;
    strcpy(mouse->id, "ACPI\\PNP0F13");
    check(vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0) == CR_FAILURE &&
          pm_mouse_bios_only && n_mouse_reset == resets && n_cm_alloc == allocs && !mouse->started &&
          n_ps2_ready == 1 && mock_bios_reporting,
          "static PLATMOU: a later CONFIG_START leaves the BIOS mouse alone after failed takeover");
    mock_irq = saved_irq;
    kbc_partial = mock_ccb_enable_fail = 0;
    keyq_head = keyq_tail = ev_pending = mock_global_queued = 0;
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    vxd_control(0x06, VMH, 0, 0, 0);
    static_boot = 0;
    mock_system_root = NULL;
}

#ifndef PKG_HID
static void test_probe_system_vm(void)
{
    struct pnode *p;

    pnp_init();
    core_up = started = poll_timer = 0;
    winsys_checked = 0;
    cb = &cb_storage;
    memset(cb, 0, sizeof(*cb));
    cb->magic = WIN_MAGIC;
    mock_init_state = 0;
    mock_mouse_selection = "platmou.drv";
    mock_other_vm = mock_winsys = 1;
    n_dos_probes = 0;
    check(vxd_coexist_check() == -1 && !n_dos_probes,
          "coexistence: defers an unverified DOS probe from another VM");
    mock_winusb = 1;
    check(vxd_coexist_check() == 0 && !n_dos_probes && (cb->opts & OPT_NOI2C),
          "coexistence: finds a WINUSB VxD even when the DOS probe cannot run");
    mock_winusb = 0;
    cb->opts = cb->opts2 = 0;
    p = pnp_node_alloc();
    p->kind = PK_PCI;
    strcpy(p->id, "PCI\\VEN_8086&DEV_1234");
    p->dn = 0x5656;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS, "coexistence: PCI start queues a batch");
    fire_batch_timeout();
    check(batch_vm_event && mock_event_vm == VMH && !core_up && !n_dos_probes,
          "coexistence: PCI batch defers hardware until it runs in the system VM");
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1, "unload: preserves the queued system VM batch");
    mock_other_vm = 0;
    dispatch_batch();
    check(core_up && !batch_vm_event && n_dos_probes == 1 && !mock_v86_nest && (cb->opts2 & OPT2_NOPS2) &&
          (cb->opts & OPT_NOI2C), "coexistence: system VM batch finds the V86 WINUSB responder and unwinds");
    mock_winsys = 0;
    memset(cb, 0, sizeof(*cb));
    check(vxd_coexist_check() == 0 && n_dos_probes == 2 && !(cb->opts & OPT_NOI2C),
          "coexistence: a new system VM probe refreshes the cached result");
    mock_winsys = 1;
    mock_other_vm = 1;
    check(vxd_coexist_check() == 0 && n_dos_probes == 2 && !(cb->opts & OPT_NOI2C),
          "coexistence: a non-system VM uses the last checked DOS result");
}

static void test_amd_dynamic_start(void)
{
    u32 dn = 0x7220;
    int init = n_core_init, pci = n_pci_started;
    bss_pending = 0;                /* the dynamic loader has initialized the VxD */
    pnp_init();
    core_up = started = poll_timer = poll_suspended = poll_transition = 0;
    cb = &cb_storage;
    memset(cb, 0, sizeof(*cb));
    cb->magic = WIN_MAGIC;
    mock_winsys = winsys_checked = 0;
    mock_new_id = "ACPI\\AMDI0010\\0";
    mock_other_vm = 1;
    check(pnp_new_devnode(dn, 0) == CR_SUCCESS && vxd_cmconfig(DDK_CONFIG_START, 0, dn, 0, 0) == CR_SUCCESS &&
          batch_timer && n_core_init == init, "I2C: AMD-only dynamic start queues core initialization");
    fire_batch_timeout();
    check(batch_vm_event && mock_event_vm == VMH && n_core_init == init,
          "I2C: AMD-only dynamic start waits for the system VM");
    mock_other_vm = 0;
    fail_appy = thk_batch_appy;
    mock_timeout_fail = 1;
    dispatch_batch();
    check(!vxd_core_up() && !batch_timer && !batch_vm_event && pnp_node_by_dn(dn)->started == 1,
          "cold start: Appy and replacement timeout failure leave AMD start pending");
    fail_appy = NULL;
    mock_timeout_fail = 0;
    vxd_control(0x09, VMH, 0, 0, 0);
    check(batch_timer, "cold start: the next VM callback rearms the accepted start");

    mock_priority_fail = mock_timeout_fail = 1;
    fire_batch_timeout();
    check(!vxd_core_up() && !batch_timer && !batch_vm_event && pnp_node_by_dn(dn)->started == 1,
          "cold start: losing the priority event and its timeout also leaves AMD pending");
    mock_priority_fail = mock_timeout_fail = 0;
    vxd_cmconfig(DDK_CONFIG_TEST, DDK_TEST_CAN_STOP, dn, 0, 0);
    check(batch_timer, "cold start: a CM callback also rearms the accepted start");
    mock_init_state = SYSSTATE_KERNEL32INITED - 1;
    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[boot]\r\nmouse.drv=platmou.drv\r\n");
    n_sysini = strlen(mock_sysini);
    fire_batch();
    mock_init_state = 0;
    mock_system_root = NULL;
    check(vxd_core_up() && n_core_init == init + 1 && n_pci_started == pci && !pnp_node_by_dn(dn)->started,
          "I2C: AMD dynamic start ignores the bootstrap gate and hands over no PCI function");
    vxd_cmconfig(DDK_CONFIG_REMOVE, 0, dn, 0, 0);
    check(vxd_core_up() && !pnp_node_by_dn(dn), "I2C: removing an AMD devnode leaves the core up");

    cancel_poll_timer();
    core_up = started = 0;
    pnp_new_devnode(dn, 0);
    vxd_cmconfig(DDK_CONFIG_START, 0, dn, 0, 0);
    vxd_cmconfig(DDK_CONFIG_STOP, 0, dn, 0, 0);
    fire_batch();
    check(!core_up && !pnp_node_by_dn(dn)->started,
          "I2C: stopping a queued AMD devnode cancels core startup");

    vxd_cmconfig(DDK_CONFIG_START, 0, dn, 0, 0);
    mock_gone_pci = dn;
    fire_batch();
    check(!core_up && !pnp_node_by_dn(dn), "I2C: a vanished AMD trigger cannot start the core");
    mock_gone_pci = 0;

    pnp_new_devnode(dn, 0);
    vxd_cmconfig(DDK_CONFIG_START, 0, dn, 0, 0);
    mock_poll_fail = 1;
    n_private_problem = 0;
    fire_batch();
    check(!core_up && n_private_problem == 1 && last_problem_dn == dn && !pnp_node_by_dn(dn)->started,
          "I2C: an AMD trigger reports core startup failure to CM");
    mock_poll_fail = 0;

    vxd_cmconfig(DDK_CONFIG_START, 0, dn, 0, 0);
    mock_new_id = "PCI\\VEN_8086&DEV_1234\\BUS_00&DEV_15&FUNC_00";
    pnp_new_devnode(dn + 1, 0);
    vxd_cmconfig(DDK_CONFIG_START, 0, dn + 1, 0, 0);
    mock_pci_reject = 1;
    n_private_problem = 0;
    fire_batch();
    check(vxd_core_up() && n_private_problem == 1 && last_problem_dn == dn + 1 && !pnp_node_by_dn(dn)->started,
          "I2C: unrelated PCI rejection leaves the AMD core start satisfied");
    mock_pci_reject = 0;
    mock_new_id = NULL;
}

#endif

static void test_pci_start_revoked(void)
{
    struct pnode *p;
    int sw_stops = pci_sw_stops[0], hw_stops = pci_hw_stops[0];
    int starts = pci_starts[0];

    pnp_init();
    core_up = started = poll_timer = 1;
    mock_i2c = 1;
    pci_result[0] = 0;  /* success with no HID child still attaches a controller */
    p = pnp_node_alloc();
    p->kind = PK_PCI;
    p->bdf = 0xA8;
    p->dn = mock_start_cm_dn = 0x7574;
    strcpy(p->id, "PCI\\VEN_8086&DEV_1234");
    mock_pci_window[0] = mock_pci_bar[0] = 0xF1201000UL;
    mock_start_cm_func = DDK_CONFIG_STOP;
    mock_start_cm_restart = 1;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    /* The notification stops the unpublished owner. The mock still reports
       success, so the batch also runs its software-stop safety net. */
    check(p->started == 1 && !p->window && !pci_live[0] && batch_timer &&
          pci_starts[0] == starts + 1 && pci_sw_stops[0] == sw_stops + 2,
          "PCI batch: STOP inside start retires the attachment and preserves a new START");
    mock_start_cm_restart = 0;
    fire_batch();
    check(p->started == 2 && pci_live[0] && pci_starts[0] == starts + 2,
          "PCI batch: fresh START gets its own handover");
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p->dn, 0, 0);

    pci_result[0] = 1;
    mock_start_cm_func = DDK_CONFIG_REMOVE;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    check(!p->dn && !p->started && !pci_live[0] &&
          pci_sw_stops[0] == sw_stops + 4 && pci_hw_stops[0] == hw_stops + 1,
          "PCI batch: REMOVE inside start retires the original BDF in software");
    mock_i2c = 0;
    pnp_init();
}

static void test_apm_abi_and_poll_validation(void)
{
    struct pnode *p;
    int gone_stops, polls;
    pnp_init();
    pnp_active = core_up = started = poll_timer = 1;
    ev_pending = 0;
    mock_other_vm = i2c_busy = 0;
    mock_i2c = pci_result[0] = 1;
    p = pnp_node_alloc();
    p->dn = 0x7575;
    p->kind = PK_PCI;
    p->bdf = 0xA8;
    strcpy(p->id, "PCI\\VEN_8086&DEV_1234");
    mock_pci_window[0] = mock_pci_bar[0] = p->window = 0xF1201000UL;

    mock_version = 0x0400;
    p->started = 2;
    vxd_cmconfig(DDK_CONFIG_APM, DDK95_TEST_SUSPEND | DDK95_APM_UI, p->dn, 0, 0);
    check(p->started == 2 && !p->apm_parked && !batch_timer, "APM 95: a suspend query leaves the owner active");
    vxd_cmconfig(DDK_CONFIG_APM, DDK95_SUSPEND_OK | DDK95_APM_UI, p->dn, 0, 0);
    check(p->apm_parked && !p->started && !batch_timer, "APM 95: suspend-success parks without queuing hardware");
    vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_STANDBY | DDK95_APM_UI, p->dn, 0, 0);
    check(!p->apm_parked && p->started == 1 && batch_timer, "APM 95: flagged standby resume schedules restart");

    mock_version = 0x040A;
    p->started = 2;
    batch_timer = 0;
    vxd_cmconfig(DDK_CONFIG_APM, DDK98_QUERY_D3 | DDK98_ARM_WAKEUP, p->dn, 0, 0);
    check(p->started == 2 && !p->apm_parked && !batch_timer, "APM 98: a wake-enabled D3 query leaves the owner active");
    vxd_cmconfig(DDK_CONFIG_APM, DDK98_SET_D1 | DDK98_SUSPEND_LOCKED, p->dn, 0, 0);
    check(p->apm_parked && !p->started && !batch_timer, "APM 98: flagged SET_D1 parks the owner");
    mock_version = 0x045A;
    p->started = 2;
    vxd_cmconfig(DDK_CONFIG_APM, DDK98_SET_D2, p->dn, 0, 0);
    check(p->apm_parked && !p->started && !batch_timer, "APM ME: bare SET_D2 cannot start the owner");
    vxd_cmconfig(DDK_CONFIG_APM, DDK98_RESUME_D0 | DDK98_APM_CRITICAL, p->dn, 0, 0);
    check(p->started == 1 && batch_timer, "APM ME: flagged RESUME_D0 queues a fresh handover");
    fire_batch_timeout();
    check(p->started == 1 && batch_priority && !batch_appy, "APM: the timeout queues the priority event alone");
    dispatch_batch();
    check(p->started == 2 && p->window == mock_pci_bar[0], "APM: the callable event opens the new owner");

    plat_kick();
    dispatch_events();
    {
        int i, allocs = n_cm_alloc, core_polls = n_core_poll;
        for (i = 0; i < 15; i++) {
            plat_kick();
            dispatch_events();
        }
        check(n_cm_alloc == allocs && n_core_poll == core_polls + 15 && !owner_polls,
              "I2C poll: natural counter expiry keeps every core poll");
        plat_kick();
        dispatch_events();
        check(n_cm_alloc == allocs + 1, "I2C poll: the sixteenth poll checks mapped resources");
    }

    polls = n_core_poll;
    mock_config_during_status = p->dn;
    vxd_cmconfig(DDK_CONFIG_TEST, DDK_TEST_CAN_STOP, p->dn, 0, 0);
    plat_kick();
    dispatch_events();
    check(n_core_poll == polls && !owner_polls,
          "I2C poll: a CONFIG callback during validation defers the core poll");
    plat_kick();
    dispatch_events();
    check(n_core_poll == polls + 1 && owner_polls,
          "I2C poll: the next full validation resumes core polling");

    gone_stops = pci_sw_stops[0];
    polls = n_core_poll;
    mock_pci_window[0] += 0x1000;
    vxd_cmconfig(DDK_CONFIG_TEST, DDK_TEST_CAN_STOP, p->dn, 0, 0);
    expect_pci_retired = 1;
    plat_kick();
    dispatch_events();
    check(pci_sw_stops[0] == gone_stops + 1 && !p->window && n_core_poll == polls + 1,
          "I2C poll: a CONFIG callback forces validation of a changed allocation before the next poll");
    p->started = 2;
    p->window = mock_pci_bar[0];
    pci_live[0] = 1;
    mock_gone_pci = p->dn;
    vxd_cmconfig(DDK_CONFIG_TEST, DDK_TEST_CAN_STOP, p->dn, 0, 0);
    plat_kick();
    dispatch_events();
    check(!p->dn && pci_sw_stops[0] == gone_stops + 2,
          "I2C poll: a vanished mapped devnode is retired at validation");
    check(!polled_stale_pci, "I2C poll: the core never receives a stale PCI owner after CONFIG");

    p->dn = 0x7576;
    p->kind = PK_PCI;
    p->bdf = mock_smb_bdf;
    p->started = 2;
    p->window = 0;
    mock_smb_live = 1;
    mock_gone_pci = p->dn;
    mock_gone_pci_status = DDK_CR_NO_SUCH_DEVNODE;
    {
        int allocs = n_cm_alloc, status_calls = n_cm_status;
        plat_kick();
        dispatch_events();
        check(!p->dn && !mock_smb_live && !polled_stale_smb && n_cm_status > status_calls &&
              n_cm_alloc == allocs, "SMBus poll: a vanished port owner is retired before polling with no mapping query");
    }
    mock_gone_pci = 0;
    p->dn = 0x7577;
    p->kind = PK_PCI;
    p->bdf = mock_smb_bdf ^ 1;
    p->started = 0;
    mock_smb_live = 1;
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p->dn, 0, 0);
    check(mock_smb_live, "SMBus owner: stopping an unstarted devnode at another BDF leaves the pad active");
    mock_smb_live = 0;
    mock_gone_pci_status = DDK_CR_INVALID_DEVNODE;
    expect_pci_retired = 0;
    mock_gone_pci = mock_i2c = 0;
    mock_version = 0x0400;
    pnp_init();
}

static void lose_timer_during_appy(void)
{
    int context = mock_context;
    int priorities = n_priority_event;

    mock_timeout_fail = 1;
    fire_timer();
    mock_timeout_fail = 0;
    mock_context = context;
    check(started && !poll_timer && poll_deferred && (ev_pending & EV_POLL) &&
          n_priority_event == priorities,
          "poll: timeout defers a lost timer without replacing the running Appy poll");
}

static void test_appy_lost_timer(void)
{
    int polls = n_core_poll;

    pnp_init();
    started = core_up = poll_timer = 1;
    poll_deferred = poll_transition = ev_pending = 0;
    fire_timer();
    during_core_poll = lose_timer_during_appy;
    dispatch_events();
    during_core_poll = NULL;
    check(n_core_poll == polls + 1 && poll_timer && !poll_deferred && !ev_pending,
          "poll: Appy completion rearms the timer without another event");
    fire_timer();
    dispatch_events();
    check(n_core_poll == polls + 2 && poll_timer, "poll: polling continues on the next tick");
}

static void test_deferred_event_failures(void)
{
    static const u32 wake[][2] = {{0x0A, 0}, {0x31, 0}, {0x1A, 2}, {0x1A, 3}};
    struct pnode *p;
    unsigned i;
    int polls;
    pnp_init();
    mock_version = 0x045A;
    started = core_up = poll_timer = 1;
    poll_transition = 0;
    ev_pending = 0;
    mock_global_queued = 0;
    mock_priority_fail = 1;
    check(!queue_event(EV_POLL | EV_KEYS) && ev_pending == EV_KEYS && mock_global_queued,
          "event: a failed combined poll still queues keyboard work");
    mock_priority_fail = 0;
    for (i = 0; i < sizeof(wake) / sizeof(wake[0]); i++) {
        polls = n_core_poll;
        fail_appy = thk_poll_appy;
        mock_timeout_fail = 1;
        fire_timer();
        dispatch_events();
        check(poll_deferred && !poll_timer && !ev_pending && n_core_poll == polls,
              "event: ME Appy and timer failures leave a deferred poll");
        fail_appy = NULL;
        mock_timeout_fail = 0;
        vxd_control(0x1A, VMH, 0, 1, 0);
        check(poll_deferred && !ev_pending, "event: a suspend request leaves polling deferred");
        vxd_control(wake[i][0], VMH, 0, wake[i][1], 0);
        check(poll_priority && (ev_pending & EV_POLL),
              "event: a VM lifecycle, Kernel32 init or power resume message queues the deferred poll");
        dispatch_events();
        check(!poll_deferred && poll_timer && n_core_poll == polls + 1,
              "event: the retried Appy poll rearms the timer");
    }
    started = poll_timer = 0;
    polls = n_set_timeout;
    run_poll(1);
    check(n_set_timeout == polls, "event: stale Appy work cannot rearm a stopped core");

    p = pnp_node_alloc();
    p->dn = 0x7578;
    p->kind = PK_PCI;
    p->started = 1;
    check(batch_schedule(p), "exit: batch timer queues");
    check(batch_timer && !batch_vm_event && pnp_batch_vm_pending(),
          "exit: a batch timer alone keeps the VxD busy");
    fire_batch_timeout();
    check(batch_priority && batch_vm_event, "exit: batch owns a priority event");
    pnp_exit();
    check(!batch_priority && !pnp_batch_vm_pending(), "exit: cancels the pending priority event");

    starting_pci = p;
    check(pnp_batch_vm_pending(), "exit: a PCI start alone keeps the VxD busy");
    starting_pci = NULL;
    in_sync = 1;
    check(pnp_batch_vm_pending(), "exit: PnP synchronization alone keeps the VxD busy");
    in_sync = 0;
    ps2_appy_event = shell_appy_event(thk_ps2_appy, 0);
    check(pnp_batch_vm_pending(), "exit: a PS/2 Appy event alone keeps the VxD busy");
    pnp_exit();

    pnp_init();
    p = pnp_node_alloc();
    p->dn = 0x7579;
    p->kind = PK_PCI;
    p->started = 1;
    batch_schedule(p);
    fire_batch_timeout();
    batch_priority = 0;
    vxd_dispatch_batch();
    ps2_appy_event = shell_appy_event(thk_ps2_appy, 0);
    fire_batch_timeout();       /* stale timeout cannot replace an outstanding Appy handle */
    check(batch_appy && !batch_priority && batch_is_appy, "event: timeout preserves a live batch Appy handle");
    pnp_exit();
    check(!batch_appy && !ps2_appy && !pnp_batch_vm_pending(), "exit: cancels both PnP Appy events");
    mock_version = 0x0400;
    pnp_init();
}

static void test_no_tsc(void)
{
    core_up = started = poll_timer = poll_transition = poll_suspended = 0;
    cb = &cb_storage;
    memset(cb, 0, sizeof(*cb));
    cb->magic = WIN_MAGIC;
    cb->tsc_khz = 1000000;           /* a handover value cannot override CPUID */
    mock_rdtsc = 0;
    tsc_per_us = tsc_per_ms = 0;
    mock_tsc = 0;
    check(vxd_core_start_pnp() == 0 && !tsc_per_ms && !mock_rdtsc,
          "486: startup skips RDTSC even with a DOS calibration value");
    plat_ms();
    plat_udelay(1);
    check(!mock_rdtsc, "486: time and delays use the fallbacks");
    mock_tsc = 1;
}

static void test_smbus_handover(void)
{
    struct pnode *p, *mouse;
    u32 handle, saved_tsc_per_ms;
    int tries;
    ps2_release();
    pnp_init();
    check(vxd_core_start_pnp() == 0, "SMBus owner: starts PnP polling");
    cb->opts2 &= ~(OPT2_NOPS2 | OPT2_NOSMB | OPT2_NOTP);
    mock_smb_enforce = mock_smb_pad = 1;
    mock_smb_bar = 0xEFA0;
    mock_smb_alloc = 0xEF80;
    mock_smb_length = 32;
    mouse = pnp_node_alloc();
    mouse->dn = 0x7581;
    mouse->kind = PK_INPUT;
    strcpy(mouse->id, "ACPI\\PNP0F03");
    mcb_sel = 1;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0) == CR_SUCCESS &&
          mouse->started && ps2_id == 5 && !mock_smb_live,
          "SMBus owner: an untracked i801 leaves the managed pad on PS/2");
    handle = ps2_irqh;
    mock_new_id = "PCI\\VEN_8086&DEV_1234\\BUS_00&DEV_1F&FUNC_04";
    check(pnp_new_devnode(0x7580, 0) == CR_SUCCESS, "SMBus owner: driver registration");
    p = pnp_node_by_dn(0x7580);
    check(p != NULL, "SMBus owner: matching PCI node tracked");
    if (!p) return;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    run_poll(1);
    check(!p->smb_port && !mock_smb_live && ps2_id == 5,
          "SMBus owner: a different CM port range cannot authorize SMBus");
    mock_smb_alloc = mock_smb_bar;
    mock_smb_length = 16;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    run_poll(1);
    check(!p->smb_port && !mock_smb_live, "SMBus owner: a short CM range cannot authorize SMBus");
    mock_smb_length = 32;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    run_poll(1);
    check(p->started == 2 && p->smb_port == mock_smb_bar && mock_smb_live && ps2_id == 6,
          "SMBus owner: matching live handover upgrades the PS/2 pad");
    vxd_cmconfig(DDK_CONFIG_APM, DDK95_SUSPEND_OK | DDK95_APM_UI, p->dn, 0, 0);
    run_poll(1);
    check(p->apm_parked && !mock_smb_live && !ps2_status() && ps2_irqh == handle,
          "SMBus APM: park retires the transport without restarting it before resume");
    vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_SUSPEND, p->dn, 0, 0);
    fire_batch();
    run_poll(1);
    check(mock_smb_live && ps2_id == 6 && ps2_irqh == handle,
          "SMBus APM: resume with a live grant reinitializes the pad");
    mock_smb_reject = 1;
    vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_CRITICAL, p->dn, 0, 0);
    fire_batch();
    run_poll(1);
    check(!mock_smb_live && ps2_id == 5 && ps2_status() && ps2_irqh == handle,
          "SMBus APM: a pad that no longer answers on SMBus restarts on PS/2");
    mock_smb_reject = 0;
    mock_smb_alloc -= 32;
    run_poll(1);
    check(!p->smb_port && !mock_smb_live && !polled_stale_smb,
          "SMBus owner: changed allocation revokes the grant before polling");

    mock_smb_alloc = mock_smb_bar;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    run_poll(1);
    check(mock_smb_live && ps2_id == 6, "SMBus recovery: a fresh grant reattaches the pad");
    saved_tsc_per_ms = tsc_per_ms;
    tsc_per_ms = mock_systime_step = 0;
    mock_systime = 0xFFFFFF00UL;
    mock_f4_fail = 1;
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p->dn, 0, 0);
    tries = n_kbc_begin;
    pnp_smbus_mouse();
    check(n_kbc_begin == tries + 2 && !ps2_status() && ps2_irqh == handle,
          "SMBus recovery: stop and first restart run once and keep the IRQ claim");
    tries = n_kbc_begin;
    mock_systime += 1999;
    pnp_smbus_mouse();
    check(n_kbc_begin == tries, "SMBus recovery: polls wait for two seconds across clock wrap");
    mock_systime++;
    pnp_smbus_mouse();
    check(n_kbc_begin == tries + 1, "SMBus recovery: first delayed attempt runs at two seconds");
    mock_systime += 2000;
    pnp_smbus_mouse();
    check(n_kbc_begin == tries + 2, "SMBus recovery: second delayed attempt runs at two seconds");
    mock_systime += 2000;
    pnp_smbus_mouse();
    check(n_kbc_begin == tries + 2 && !ps2_status(), "SMBus recovery: polls stop after three failed attempts");

    mock_kbc_begin = -1;
    tries = n_kbc_begin;
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    run_poll(1);
    check(p->smb_port == mock_smb_bar && mouse->started && !ps2_status() &&
          ps2_irqh == handle && int15_hooked && n_kbc_begin == tries + 1,
          "SMBus recovery: fresh grant makes one attempt after exhaustion");
    mock_systime += 2000;
    pnp_smbus_mouse();
    mock_systime += 2000;
    pnp_smbus_mouse();
    mock_systime += 2000;
    pnp_smbus_mouse();
    check(n_kbc_begin == tries + 3 && !ps2_status(),
          "SMBus recovery: fresh grant resets the three-attempt budget");

    check(vxd_cmconfig(DDK_CONFIG_STOP, 0, mouse->dn, 0, 0) == CR_SUCCESS &&
          !mouse->started && ps2_irqh == handle && int15_hooked,
          "SMBus recovery: mouse stop leaves the IRQ and INT 15h claims held");
    mock_kbc_begin = 0;
    mock_f4_fail = 0;
    tries = n_kbc_begin;
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p->dn, 0, 0);
    vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0);
    fire_batch();
    run_poll(1);
    check(p->smb_port == mock_smb_bar && !ps2_status() && n_kbc_begin == tries,
          "SMBus recovery: fresh grant leaves a stopped mouse off");
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p->dn, 0, 0);

    mock_systime_step = 100;
    tsc_per_ms = saved_tsc_per_ms;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, mouse->dn, 0, 0) == CR_SUCCESS &&
          mouse->started && ps2_status() && ps2_id == 5,
          "SMBus recovery: normal CONFIG_START can restart the stopped mouse");
    vxd_cmconfig(DDK_CONFIG_REMOVE, 0, mouse->dn, 0, 0);
    mcb_sel = 0;
    mock_smb_enforce = mock_smb_pad = 0;
    mock_new_id = NULL;
    pnp_exit();
    pnp_init();
}

static void test_touch_registry(void)
{
    int found;

    mock_touch_closes = 0;
    mock_touch_len = 4;
    mock_touch_type = 4;
    check(vxd_touch_config("TouchHoldTime", 111, &found) == 900 && found,
          "touch registry: accepts a four-byte REG_DWORD");
    mock_touch_type = 3;
    check(vxd_touch_config("TouchHoldTime", 111, &found) == 900 && found,
          "touch registry: accepts a four-byte REG_BINARY");
    mock_touch_len = 3;
    check(vxd_touch_config("TouchHoldTime", 111, &found) == 111 && !found,
          "touch registry: rejects a short REG_BINARY");
    mock_touch_type = 4;
    check(vxd_touch_config("TouchHoldTime", 111, &found) == 111 && !found,
          "touch registry: rejects a short REG_DWORD");
    mock_touch_len = 4;
    mock_touch_type = 1;
    check(vxd_touch_config("TouchHoldTime", 111, &found) == 111 && !found,
          "touch registry: rejects a four-byte value with the wrong type");
    check(vxd_touch_config("TouchEnable", 1, &found) == 1 && !found && mock_touch_closes == 6,
          "touch registry: defaults a missing value and closes the key on every query");
}

/* Invoke the register ABI through addresses taken from the assembled DDB. */
extern const struct i2c_bus_if *call_plat_bus(u32 entry);
#pragma aux call_plat_bus = "call eax" parm [eax] value [eax]

static int service_state_preserved(const struct service_frame *frames, u32 eax)
{
    struct service_frame before = frames[1];
    before.esp -= sizeof(before);
    before.eax = eax;
    return !memcmp(&frames[0], &before, sizeof(before));
}

void __cdecl mock_plat_arrived(const u32 *ddb)
{
    const u32 *services;
    struct service_frame frames[2];
    const struct i2c_bus_if *bus;
    int total = -1, complete = -1;
    n_plat_arrivals++;
    check(ddb == WINCORE_DDB, "PLAT arrival: EAX supplies the PLAT DDB");
    if (ddb != WINCORE_DDB) return;
    services = (const u32 *)ddb[DDB_SERVICES];
    capture_service(services[PLAT_GET_BUS_INTERFACE], 0, frames);
    bus = (const struct i2c_bus_if *)frames[0].eax;
    check(bus == i2cif_get() && !vxd_core_up(),
          "PLAT arrival: winhid obtains the bus table before the core starts");
    check(service_state_preserved(frames, (u32)i2cif_get()),
          "PLAT arrival: bus service preserves registers except EAX and preserves flags");
    if (bus == i2cif_get()) {
        bus->inventory(NULL, 0, I2C_OWN_ALL, &total, &complete);
        check(total == 0 && complete == 0, "PLAT arrival: inventory is empty and incomplete");
    }
}

extern int call_plat_control(u32 entry, u32 msg, u32 vm, u32 signature,
                             u32 initial_esi, struct service_frame *frames);
#pragma aux call_plat_control = "stc" "pushfd" "pushad" "call edi" "pushfd" "pushad" \
    "mov edi, [esp+60]" "mov esi, esp" "mov ecx, 18" "cld" "rep movsd" \
    "popad" "popfd" "lea esp, [esp+36]" "setc al" "movzx eax, al" \
    parm [edi] [eax] [ebx] [edx] [esi] [ecx] value [eax]

static int control_ignored(u32 control, u32 message, u32 signature, u32 esi)
{
    struct service_frame frames[2];
    if (call_plat_control(control, message, VMH, signature, esi, frames)) return 0;
    frames[0].flags = frames[1].flags;  /* The control ABI specifies carry only. */
    return service_state_preserved(frames, message);
}

#ifdef PKG_HID
extern void call_hid_arrival(u32 entry, u32 ddb);
#pragma aux call_hid_arrival = "call edx" parm [edx] [eax]

extern int call_hid_pointer(u32 entry, const struct hid_pointer_report *report);
#pragma aux call_hid_pointer = "call eax" "setnc al" "movzx eax, al" \
    parm [eax] [esi] value [eax]

/* Call service 2 with ESI the report and a sentinel in EAX; frames[0]
   holds the registers and flags after the call, frames[1] before it. */
#define HID_TEST_EAX 0xA5A5A5A5UL
extern void capture_hid_pointer(u32 entry, const struct hid_pointer_report *report,
                                struct service_frame *frames);
#pragma aux capture_hid_pointer = "pushfd" "pushad" "mov esi, edx" "mov ecx, eax" \
    "mov eax, 0A5A5A5A5h" "call ecx" "pushfd" "pushad" \
    "mov edi, [esp+36]" "mov esi, esp" "mov ecx, 18" "cld" "rep movsd" \
    "add esp, 36" "popad" "popfd" \
    parm [eax] [edx] [edi]

/* 1 queued (CF clear, EAX kept), 0 refused (CF set, EAX kept), 2 closed
   (CF set, EAX HID_POINTER_CLOSED), -1 any other answer or a changed
   register or interrupt flag. */
static int hid_pointer_answer(u32 entry, const struct hid_pointer_report *report)
{
    struct service_frame frames[2];
    const struct service_frame *after = &frames[0], *before = &frames[1];

    capture_hid_pointer(entry, report, frames);
    if (after->ebx != before->ebx || after->edx != before->edx || after->ebp != before->ebp ||
        after->edi != before->edi || after->esi != (u32)report || after->ecx != entry ||
        ((after->flags ^ before->flags) & 0x200)) return -1;
    if (!(after->flags & 1)) return after->eax == HID_TEST_EAX ? 1 : -1;
    if (after->eax == HID_TEST_EAX) return 0;
    return after->eax == HID_POINTER_CLOSED ? 2 : -1;
}

static int hid_platform_slots_clear(void)
{
    unsigned i;

    for (i = 0; i < HID_POINTER_SOURCES; i++)
        if (hid_pointer_sources[i].buttons) return 0;
    return !m_platform_buttons;
}

static void hid_test_arrive_during_check(void)
{
    const u32 *services = (const u32 *)WINCORE_DDB[DDB_SERVICES];

    hid_test_during_version = NULL;
    hid_test_version = HID_PLAT_INTREE_I2C_MIN_VERSION;
    mock_plat_ddb = 0;
    call_hid_arrival(services[HID_PLAT_ARRIVED], (u32)hid_test_plat);
    dispatch_events();
}

static void test_hid_nested_arrival(void)
{
    const u32 *services = (const u32 *)WINCORE_DDB[DDB_SERVICES];
    unsigned calls = hid_test_calls;
    u32 version = hid_test_version, caps = hid_test_caps;
    u32 ddb = mock_plat_ddb;
    int refreshed;
    unsigned bus_calls;

    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    call_hid_arrival(services[HID_PLAT_ARRIVED], (u32)hid_test_plat);
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_during_version = hid_test_arrive_during_check;
    refreshed = hid_coexist_refresh();
    mock_plat_ddb = (u32)hid_test_plat;
    dispatch_events();
    check(refreshed && hid_test_calls == calls + 2 &&
          hid_last_refusal[HID_I2C].reason == 11,
          "HID arrival: refresh services the nested arrival once its DDB is visible");

    calls = hid_test_calls;
    hid_test_version = version;
    call_hid_arrival(services[HID_PLAT_ARRIVED], (u32)hid_test_plat);
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_during_version = hid_test_arrive_during_check;
    dispatch_events();
    mock_plat_ddb = (u32)hid_test_plat;
    dispatch_events();
    check(hid_test_calls == calls + 2 && hid_last_refusal[HID_I2C].reason == 11,
          "HID arrival: an arrival check rechecks a nested arrival");

    calls = hid_test_calls;
    hid_test_version = HID_PLAT_INTREE_I2C_MIN_VERSION;
    bus_calls = hid_test_bus_calls;
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_INPUT | PLAT_CAP_BUS;
    call_hid_arrival(services[HID_PLAT_ARRIVED], (u32)hid_test_plat);
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    mock_plat_ddb = (u32)hid_test_plat;
    dispatch_events();
    check(hid_test_calls == calls + 1 && hid_test_bus_calls == bus_calls + 1,
          "HID arrival: visible PLAT takes precedence over the notification facts");

    hid_test_version = version;
    hid_test_caps = caps;
    mock_plat_ddb = ddb;
}

extern void call_hid_api(u32 entry, u32 vm, struct crs *client);
#pragma aux call_hid_api = "push ebp" "mov ebp, edx" "call eax" "pop ebp" \
    parm [eax] [ebx] [edx] modify exact [];

static void run_diag_appy(void)
{
    void (__cdecl *run)(u32) = mock_diag_appy;
    mock_diag_appy = NULL;
    if (run) {
        diag_in_event = 2;
        run(0);
        diag_in_event = 0;
    }
}

/* HID_Screen_Touch (record 0040), through the service table. */
extern u32 call_hid_screen(u32 entry, struct hid_screen_call *call);
#pragma aux call_hid_screen = "call eax" parm [eax] [esi] value [eax]

static u32 usb_touch(u32 entry, struct hid_screen_call *c, unsigned long op, unsigned long source,
                     unsigned long buttons, long x, long y, long dz)
{
    memset(c, 0, sizeof(*c));
    c->size = sizeof(*c);
    c->version = HID_SCREEN_ABI;
    c->op = op;
    c->source = source;
    c->absolute = 1;
    c->buttons = buttons;
    c->x = x;
    c->y = y;
    c->dz = dz;
    return call_hid_screen(entry, c);
}

static void test_hid_screen_touch(const u32 *services)
{
    u32 entry = services[HID_SCREEN_TOUCH];
    struct hid_screen_call c;
    unsigned long a, b, id[SCREENSINK_SOURCES + 1];
    unsigned i;
    int ok;

    screensink_reset(&hid_screen_sink);
    m_sink_buttons = 0;
    open_pointer_client();

    ok = usb_touch(entry, &c, HID_SCREEN_OPEN, 0, 0, 0, 0, 0) == HID_SCREEN_OK && (a = c.source) != 0;
    ok = ok && usb_touch(entry, &c, HID_SCREEN_OPEN, 0, 0, 0, 0, 0) == HID_SCREEN_OK &&
         (b = c.source) != 0 && b != a;
    check(ok, "USB touch: two screens get two ids");
    check(hid_exit_busy(), "USB touch: an open source refuses a dynamic unload");

    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 100, 200, 0);
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 100, 200, 0);
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 300, 400, 0);
    ok = usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 300, 400, 0) == HID_SCREEN_OK;
    drain_pointer();
    check(ok && n_delivered >= 2 && delivered_as(0, 100, 200, 1, 1) &&
          delivered_as(n_delivered - 1, 300, 400, 0, 1),
          "USB touch: a drag's press and release land where they were made");

    /* Fill the queue of button changes; the next change is kept back. */
    open_pointer_client();
    for (i = 0; i < MBQLEN - 1; ++i)
        usb_touch(entry, &c, HID_SCREEN_REPORT, a, (i & 1) ^ 1, 10 + i, 20, 0);
    ok = m_bq_tail == 0 && m_bq_head == MBQLEN - 1;
    check(ok && usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 900, 900, 0) == HID_SCREEN_BUSY &&
          m_sink_buttons == 1 && m_absx == 10 + MBQLEN - 2,
          "USB touch: a full queue keeps a button change back and changes nothing");
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 901, 901, 0) == HID_SCREEN_OK && m_absx == 901,
          "USB touch: a full queue still takes a move");
    drain_pointer();
    ok = usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 902, 902, 0) == HID_SCREEN_OK;
    drain_pointer();
    check(ok && !m_buttons && delivered_as(n_delivered - 1, 902, 902, 0, 1),
          "USB touch: the change kept back goes once the queue has room");

    /* A button change does not pass a wheel that waits. */
    open_pointer_client();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 1, 1, 1);
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 2, 2, 0) == HID_SCREEN_BUSY && !m_buttons,
          "USB touch: a press waits behind a wheel not yet delivered");
    drain_pointer();
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 2, 2, 0) == HID_SCREEN_OK && m_buttons == 1,
          "USB touch: the press goes after the wheel");
    drain_pointer();

    /* Another mouse moving before delivery does not move the press. */
    open_pointer_client();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 100, 200, 0);
    drain_pointer();
    n_delivered = 0;
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 300, 400, 0);
    plat_mouse(5, 6, 0, 0, 0);
    drain_pointer();
    check(n_delivered >= 2 && delivered_as(0, 300, 400, 1, 1) && m_buttons == 1,
          "USB touch: motion that comes later does not move a screen's press");
    check(usb_touch(entry, &c, HID_SCREEN_RELEASE, a, 0, 0, 0, 0) == HID_SCREEN_OK && !m_buttons &&
          screensink_busy(&hid_screen_sink), "USB touch: a release keeps the source open");
    drain_pointer();

    /* Another mouse that never stops: motion of it waits at every try. The
       press and the lift are taken at once and the motion follows them. */
    open_pointer_client();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 100, 200, 0);
    drain_pointer();
    n_delivered = 0;
    for (i = 0; i < 100; ++i) {
        plat_mouse(5, 6, 0, 0, 0);
        if (usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 300, 400, 0) == HID_SCREEN_OK) break;
    }
    check(i == 0 && m_buttons == 1, "USB touch: another mouse that keeps moving does not hold a press back");
    drain_pointer();
    check(n_delivered >= 2 && delivered_as(0, 300, 400, 1, 1),
          "USB touch: the press goes where it was made, the motion after it");
    for (i = 0; i < 100; ++i) {
        plat_mouse(5, 6, 0, 0, 0);
        if (usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 300, 400, 0) == HID_SCREEN_OK) break;
    }
    check(i == 0 && !m_buttons, "USB touch: another mouse that keeps moving does not hold a lift back");
    drain_pointer();
    /* Another mouse's wheel holds nothing back either. */
    open_pointer_client();
    plat_mouse(0, 0, 0, 1, 0);
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 2, 2, 0) == HID_SCREEN_OK && m_buttons == 1,
          "USB touch: another mouse's wheel does not hold a press back");
    drain_pointer();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 2, 2, 0);
    drain_pointer();
    /* The screen's own wheel does, until it is delivered, and no longer. */
    open_pointer_client();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 1, 1, 1);
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 2, 2, 0) == HID_SCREEN_BUSY &&
          usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 2, 2, 0) == HID_SCREEN_BUSY,
          "USB touch: a press stays behind the screen's own wheel however often it asks");
    drain_pointer();
    plat_mouse(5, 6, 0, 0, 0);
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 2, 2, 0) == HID_SCREEN_OK,
          "USB touch: once it is delivered another mouse's motion holds nothing");
    drain_pointer();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 2, 2, 0);
    drain_pointer();
    /* The same for the screen's own motion in relative mode. */
    open_pointer_client();
    memset(&c, 0, sizeof(c));
    c.size = sizeof(c);
    c.version = HID_SCREEN_ABI;
    c.op = HID_SCREEN_REPORT;
    c.source = a;
    c.x = 30;
    check(call_hid_screen(entry, &c) == HID_SCREEN_OK &&
          usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 2, 2, 0) == HID_SCREEN_BUSY,
          "USB touch: a press does not overtake the screen's own motion");
    drain_pointer();
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 2, 2, 0) == HID_SCREEN_OK,
          "USB touch: and goes after it");
    drain_pointer();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 2, 2, 0);
    drain_pointer();

    /* Before a client registers, a source is given only where SYSTEM.INI is
       read to name our mouse driver. */
    open_pointer_client();
    mcb_sel = 0;
    hid_mouse_selection = HID_MOUSE_FOREIGN;
    check(usb_touch(entry, &c, HID_SCREEN_OPEN, 0, 0, 0, 0, 0) == HID_SCREEN_REFUSED,
          "USB touch: no source beside another mouse driver");
    hid_mouse_selection = HID_MOUSE_UNKNOWN;
    mock_init_state = SYSSTATE_IF_CLEAR;        /* SYSTEM.INI cannot be read */
    check(usb_touch(entry, &c, HID_SCREEN_OPEN, 0, 0, 0, 0, 0) == HID_SCREEN_REFUSED,
          "USB touch: no source while the mouse driver is not known");
    mock_init_state = 0x40000000UL;
    hid_mouse_selection = HID_MOUSE_RDC;
    ok = usb_touch(entry, &c, HID_SCREEN_OPEN, 0, 0, 0, 0, 0) == HID_SCREEN_OK;
    check(ok, "USB touch: a source before our mouse driver registers");
    usb_touch(entry, &c, HID_SCREEN_CLOSE, c.source, 0, 0, 0, 0);

    /* An older change of another mouse keeps its hands off the position a
       screen's change carries. */
    open_pointer_client();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 10, 20, 0);
    drain_pointer();
    n_delivered = 0;
    plat_mouse(0, 0, 0, 0, 2);
    plat_mouse(0, 0, 0, 0, 0);
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 300, 400, 0);
    plat_mouse(5, 6, 0, 0, 0);
    drain_pointer();
    ok = 0;
    for (i = 0; i < (unsigned)n_delivered; ++i)
        ok |= delivered_as(i, 300, 400, 1, 1);
    check(ok && n_delivered >= 3 && !mouse_calls[0].absolute && !mouse_calls[1].absolute,
          "USB touch: the screen's press goes where it was made behind another mouse's change");
    plat_mouse(0, 0, 0, 0, 0);
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 300, 400, 0);
    drain_pointer();

    /* The same for a change that itself carries a position not yet delivered. */
    open_pointer_client();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 10, 20, 0);
    drain_pointer();
    n_delivered = 0;
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 50, 60, 0);
    plat_mouse(0, 0, 0, 0, 2);
    plat_mouse(0, 0, 0, 0, 0);
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 300, 400, 0);
    plat_mouse(5, 6, 0, 0, 0);
    drain_pointer();
    ok = 0;
    for (i = 0; i < (unsigned)n_delivered; ++i)
        ok |= delivered_as(i, 300, 400, 1, 1);
    check(ok && n_delivered >= 3 && !delivered_as(0, 300, 400, 2, 1) && !delivered_as(1, 300, 400, 0, 1),
          "USB touch: an older click does not go to the place of a later touch");
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 300, 400, 0);
    drain_pointer();

    /* With no mouse client nothing drains: nothing is kept back. */
    mcb_sel = 0;
    ok = 1;
    for (i = 0; i < 3 * MBQLEN; ++i)
        ok = ok && usb_touch(entry, &c, HID_SCREEN_REPORT, a, i & 1, 5, 5, 0) == HID_SCREEN_OK;
    check(ok, "USB touch: without a mouse client no report is kept back");

    open_pointer_client();
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 5, 5, 0);
    usb_touch(entry, &c, HID_SCREEN_REPORT, b, 1, 6, 6, 0);
    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 0, 5, 5, 0);
    check(m_buttons == 1, "USB touch: one screen's lift keeps the other's button");
    ok = usb_touch(entry, &c, HID_SCREEN_CLOSE, b, 0, 0, 0, 0) == HID_SCREEN_OK;
    check(ok && !m_buttons, "USB touch: a close releases what the source held");
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, b, 1, 0, 0, 0) == HID_SCREEN_REFUSED && !m_buttons,
          "USB touch: a closed id is refused");
    ok = usb_touch(entry, &c, HID_SCREEN_OPEN, 0, 0, 0, 0, 0) == HID_SCREEN_OK && c.source != b && c.source != a;
    check(ok, "USB touch: an id is not given twice");
    usb_touch(entry, &c, HID_SCREEN_CLOSE, c.source, 0, 0, 0, 0);

    for (i = 0; i < SCREENSINK_SOURCES; ++i) {
        ok = usb_touch(entry, &c, HID_SCREEN_OPEN, 0, 0, 0, 0, 0) == HID_SCREEN_OK;
        id[i] = ok ? c.source : 0;
    }
    check(!id[SCREENSINK_SOURCES - 1], "USB touch: a source more than there are places is refused");
    for (i = 0; i < SCREENSINK_SOURCES; ++i)
        if (id[i]) usb_touch(entry, &c, HID_SCREEN_CLOSE, id[i], 0, 0, 0, 0);

    memset(&c, 0, sizeof(c));
    c.size = sizeof(c) - 1;
    c.version = HID_SCREEN_ABI;
    c.op = HID_SCREEN_OPEN;
    ok = call_hid_screen(entry, &c) == HID_SCREEN_REFUSED && !c.source;
    c.size = sizeof(c);
    c.version = HID_SCREEN_ABI + 1;
    ok = ok && call_hid_screen(entry, &c) == HID_SCREEN_REFUSED && !c.source;
    check(ok, "USB touch: another size or version is refused");

    usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 5, 5, 0);
    hid_pointer_blocked = 1;
    ok = usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 7, 7, 0) == HID_SCREEN_REFUSED && !m_buttons;
    ok = ok && usb_touch(entry, &c, HID_SCREEN_OPEN, 0, 0, 0, 0, 0) == HID_SCREEN_REFUSED;
    check(ok, "USB touch: with another mouse driver the pointer is refused and released");
    hid_pointer_blocked = 0;
    hid_exit_closed = 1;
    check(usb_touch(entry, &c, HID_SCREEN_REPORT, a, 1, 7, 7, 0) == HID_SCREEN_CLOSED && !m_buttons,
          "USB touch: at exit nothing is taken");
    check(usb_touch(entry, &c, HID_SCREEN_CLOSE, a, 0, 0, 0, 0) == HID_SCREEN_OK &&
          !screensink_busy(&hid_screen_sink), "USB touch: a close is taken at exit too");
    hid_exit_closed = 0;
    drain_pointer();
}

static void test_hid_pointer_sources(const u32 *services)
{
    u32 entry = services[HID_POINTER_DELIVER];
    struct hid_pointer_report report = { sizeof(report), 1, 0, 0, 0, 0, 0, 0 };
    unsigned i;
    int accepted = 1;
    u32 ddb = mock_plat_ddb;

    call_hid_pointer(entry, &report);
    mcb_sel = 1;
    m_bq_tail = m_bq_head;
    m_absnew = m_dx = m_dy = m_dz = m_dw = 0;
    n_delivered = 0;
    report.source = 0;
    report.buttons = 1;
    accepted &= call_hid_pointer(entry, &report);
    report.source = 0x100;
    report.x = 9;
    report.buttons = 0;
    accepted &= call_hid_pointer(entry, &report);
    check(accepted && m_dx == 9 && m_buttons == 1,
          "HID pointer sources: motion on a second full-width source ID preserves the first press");
    report.absolute = 1;
    report.buttons = 1;
    accepted &= call_hid_pointer(entry, &report);
    report.source = 0;
    report.buttons = 0;
    accepted &= call_hid_pointer(entry, &report);
    report.source = 0x100;
    accepted &= call_hid_pointer(entry, &report);
    if (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    check(accepted && n_delivered == 2 && delivered[0] == 1 && delivered[1] == 0,
          "HID pointer sources: overlapping presses queue one press and the last release");

    report.absolute = 0;
    report.x = 0;
    report.buttons = 4;
    call_hid_pointer(entry, &report);
    vxd_ps2_mouse(0, 0, 0, 0, 1);
    plat_mouse(0, 0, 0, 0, 2);
    plat_mouse_abs(33, 44, 0, 0, 2);
    check(m_buttons == 7 && m_absnew && m_absx == 33 && m_absy == 44,
          "HID pointer local sources: PS/2 or SMBus and I2C or touch keep the platform press");
    report.buttons = 0;
    call_hid_pointer(entry, &report);
    check(m_buttons == 3,
          "HID pointer local sources: platform release preserves PS/2 or SMBus and I2C or touch");
    plat_mouse_abs(33, 44, 0, 0, 0);
    vxd_ps2_mouse(0, 0, 0, 0, 0);

    report.buttons = 1;
    accepted = 1;
    for (i = 0; i < 8; ++i) {
        report.source = i;
        accepted &= call_hid_pointer(entry, &report);
    }
    report.source = 8;
    report.buttons = 2;
    accepted &= !call_hid_pointer(entry, &report);
    report.buttons = 0;
    report.x = 3;
    accepted &= call_hid_pointer(entry, &report);
    report.x = 0;
    for (i = 0; i < 8; ++i) {
        report.source = i;
        accepted &= call_hid_pointer(entry, &report);
        if (i < 7) accepted &= m_buttons == 1;
    }
    check(accepted && !m_buttons && m_dx == 3,
          "HID pointer capacity: full table admits motion and every tracked release");
    report.source = 8;
    report.x = 0;
    report.buttons = 2;
    check(call_hid_pointer(entry, &report) && m_buttons == 2,
          "HID pointer capacity: a release permits a new source to press");
    vxd_ps2_mouse(0, 0, 0, 0, 1);
    if (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    n_delivered = 0;

    mock_plat_ddb = 0;
    accepted = mock_key_timeout && key_timer;
    mock_key_timeout = 0;
    vxd_keyretry();
    if (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    check(accepted && m_buttons == 1 && n_delivered == 1 && delivered[0] == 1 &&
          !key_timer,
          "HID pointer departure: without a core poll, platform loss delivers the local level");
    check(!call_hid_pointer(entry, &report) && m_buttons == 1,
          "HID pointer departure: reports require a published platform DDB");
    mock_plat_ddb = ddb;
    call_hid_pointer(entry, &report);
    call_hid_arrival(services[HID_PLAT_ARRIVED], ddb);
    check(m_buttons == 1 && m_bq_last == 1,
          "HID pointer departure: a new platform load releases the old buttons at the same DDB");
    dispatch_events();
    if (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);

    report.source = 1;
    report.buttons = 4;
    call_hid_pointer(entry, &report);
    mock_winusb = 1;
    memcpy(&hid_test_winusb[DDB_NAME], "WINUSB  ", 8);
    accepted = hid_coexist_refresh();
    report.x = 5;
    check(accepted && hid_pointer_answer(entry, &report) == 0 && !m_dx &&
          m_buttons == 1 && m_bq_last == 1,
          "HID pointer blocking: coexistence queues a release and refuses further platform input with EAX kept");
    mock_winusb = 0;
    hid_coexist_refresh();
    report.x = report.buttons = 0;
    check(call_hid_pointer(entry, &report) && m_buttons == 1,
          "HID pointer blocking: reopening the route leaves the old platform press cleared");

    vxd_ps2_mouse(0, 0, 0, 0, 0);
    if (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    if (key_timer) {
        mock_key_timeout = 0;
        vxd_keyretry();
    }
    mcb_sel = 0;
}

static void test_hid_services(void)
{
    const u32 *services = (const u32 *)WINCORE_DDB[DDB_SERVICES];
    u32 control = WINCORE_DDB[DDB_CONTROL];
    struct service_frame frames[2];
    struct hid_pointer_report report = { sizeof(report), 1, 0, 7, -4, 1, -1, 1 };
    struct dioc_params dio = {0};
    u32 version[3], returned = 0, expected;
    struct crs regs;
    unsigned mode;

    check(services && WINCORE_DDB[DDB_SERVICE_COUNT] == 4, "HID DDB: four entries");
    if (!services || WINCORE_DDB[DDB_SERVICE_COUNT] != 4) return;
    capture_service(services[HID_GET_VERSION], 0, frames);
    check(frames[0].eax == 0x0100 && frames[0].ecx == 0x80003f0fUL &&
          frames[0].edx == RDCH_DRV_VXD && !(frames[0].flags & 1),
          "HID version: service returns version, supported capabilities and driver code");
    /* Record 0007, section 8.4: PM function 0 uses the RDCHID API version. */
    memset(&regs, 0, sizeof(regs));
    vxd_pmapi(VMH, &regs);
    check(regs.eax == 0x0100 && regs.ecx == 0x80003f0fUL,
          "RDCHID PM API function 0: EAX is 0100h and ECX is 80003F0Fh");
    /* Bit 20 (806h carries zoom detents) is the NT agent's; RDCHID refuses 806h to 808h. */
    check(!(frames[0].ecx & 0x00100000UL), "HID version: the 9x capability word leaves bit 20 clear");

    bss_pending = 1;
    check(hid_pointer_answer(services[HID_POINTER_DELIVER], &report) == 2,
          "HID pointer: answers closed (CF set, EAX HID_POINTER_CLOSED) before initialization");
    check(!vxd_control(0x1B, VMH, 0, 0, 0), "HID: dynamic initialization succeeds");
    hid_cancel_arrival();
    n_priority_event = 0;
    memcpy(&hid_test_plat[DDB_NAME], "PLAT    ", 8);
    hid_test_table[0] = (u32)hid_test_get_version;
    hid_test_table[1] = (u32)hid_test_bus_service;
    hid_test_plat[DDB_SERVICES] = (u32)hid_test_table;
    hid_test_plat[DDB_SERVICE_COUNT] = 2;
    hid_test_plat[DDB_SERVICE_COUNT] = 1;
    call_hid_arrival(services[HID_PLAT_ARRIVED], (u32)hid_test_plat);
    check(!n_priority_event, "HID arrival: rejects a DDB without both PLAT services");
    hid_test_plat[DDB_SERVICE_COUNT] = 2;
    call_hid_arrival(services[HID_PLAT_ARRIVED], (u32)hid_test_plat);
    check(!hid_test_calls && n_priority_event == 1, "HID arrival: queues work without calling PLAT");
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1, "HID arrival: queued check keeps the image loaded");
    dispatch_events();
    check(!hid_test_calls && mock_retry_timer,
          "HID arrival: unpublished DDB waits for a new lookup");
    for (mode = 0; mock_retry_timer && mode < 100; ++mode) {
        void (__cdecl *retry)(void) = mock_retry_timer;
        mock_retry_timer = NULL;
        retry();
        dispatch_events();
    }
    check(mode >= 20 && mode < 100 && !hid_test_calls,
          "HID arrival: a platform that never appears ends the lookups");
    call_hid_arrival(services[HID_PLAT_ARRIVED], (u32)hid_test_plat);
    dispatch_events();
    mock_plat_ddb = (u32)hid_test_plat;
    if (mock_retry_timer) {
        void (__cdecl *retry)(void) = mock_retry_timer;
        mock_retry_timer = NULL;
        retry();
        dispatch_events();
    }
    check(hid_test_calls == 1, "HID arrival: retry discovers the newly published DDB");
    vxd_control(0x02, VMH, 0, 0, 0);
    check(hid_test_calls == 2, "HID: Init_Complete rechecks PLAT");
    test_hid_nested_arrival();

    report.size--;
    check(hid_pointer_answer(services[HID_POINTER_DELIVER], &report) == 0 && !m_dx,
          "HID pointer: truncated report fails with carry, EAX kept, and leaves the queue alone");
    report.size++;
    check(hid_pointer_answer(services[HID_POINTER_DELIVER], &report) == 1 && m_dx == 7 &&
          m_dy == -4 && m_dz == 1 && m_dw == -1 && m_buttons == 1,
          "HID pointer: relative report feeds the existing queue with carry clear");
    report.absolute = 1;
    report.x = 1234;
    report.y = 5678;
    report.buttons = 2;
    check(call_hid_pointer(services[HID_POINTER_DELIVER], &report) && m_absnew &&
          m_absx == 1234 && m_absy == 5678 && m_buttons == 2,
          "HID pointer: absolute report feeds the existing queue with carry clear");
    test_hid_pointer_sources(services);

    dio.code = DIOC_OPEN;
    call_plat_control(control, W32_DEVICEIOCONTROL, VMH, 0, (u32)&dio, frames);
    check(frames[0].eax == 0, "HID DeviceIoControl: open succeeds");
    dio.code = DIOC_CLOSEHANDLE;
    call_plat_control(control, W32_DEVICEIOCONTROL, VMH, 0, (u32)&dio, frames);
    check(frames[0].eax == 0, "HID DeviceIoControl: close succeeds");
    dio.code = 0x52480000UL;
    call_plat_control(control, W32_DEVICEIOCONTROL, VMH, 0, (u32)&dio, frames);
    check(frames[0].eax == ERROR_NOT_SUPPORTED, "HID DeviceIoControl: old version code returns 50");
    expected = 0x80003f0eUL;
    hid_test_own_options = "/NOPS2";
    hid_read_own_options();
    hid_refused = 0;
    capture_service(services[HID_GET_VERSION], 0, frames);
    check(frames[0].ecx == expected && frames[0].edx == RDCH_DRV_VXD,
          "HID version: service includes I2C when allowed by coexistence and settings");
    hid_refused = 1U << HID_SMBUS;
    expected = 0x80003f0cUL;
    dio.code = RDCHCTL_GET_VERSION;
    dio.out = version;
    dio.out_size = 2 * sizeof(u32) - 1;
    dio.returned = &returned;
    call_plat_control(control, W32_DEVICEIOCONTROL, VMH, 0, (u32)&dio, frames);
    check(frames[0].eax == ERROR_INSUFFICIENT_BUFFER && returned == 0,
          "HID DeviceIoControl: short version buffer returns 122");
    version[2] = RDCH_UNKNOWN;
    dio.out_size = 2 * sizeof(u32);
    call_plat_control(control, W32_DEVICEIOCONTROL, VMH, 0, (u32)&dio, frames);
    check(frames[0].eax == 0 && returned == 2 * sizeof(u32) &&
          version[0] == 0x0100 && version[1] == (expected | RDCHCAP_STATUS | RDCHCAP_CALIB | RDCHCAP_STREAM_CHECK) &&
          version[2] == RDCH_UNKNOWN,
          "HID DeviceIoControl: eight bytes return version and gated capabilities");
    dio.out_size = sizeof(version);
    call_plat_control(control, W32_DEVICEIOCONTROL, VMH, 0, (u32)&dio, frames);
    check(frames[0].eax == 0 && returned == sizeof(version) &&
          version[0] == 0x0100 && version[1] == (expected | RDCHCAP_STATUS | RDCHCAP_CALIB | RDCHCAP_STREAM_CHECK) &&
          version[2] == RDCH_DRV_VXD,
          "HID DeviceIoControl: twelve bytes also return the driver code");

    for (mode = 0; mode < 2; mode++) {
        memset(&regs, 0, sizeof(regs));
        regs.edx = RDCH_UNKNOWN;
        regs.eflags = 1;
        call_hid_api(WINCORE_DDB[mode ? DDB_V86_API : DDB_PM_API], VMH, &regs);
        check(regs.eax == 0x0100 && regs.ecx == expected && regs.edx == RDCH_DRV_VXD &&
              !(regs.eflags & 1), "HID PM/V86 API: version layout matches the control entry");
    }
    hid_refused |= 1U << HID_I2C;
    capture_service(services[HID_GET_VERSION], 0, frames);
    check(frames[0].ecx == (expected & ~RDCHCAP_I2C_HID),
          "HID version: service omits I2C when coexistence refuses it");
    hid_test_own_options = "/NOPS2 /NOHIDI";
    hid_read_own_options();
    hid_refused &= ~(1U << HID_I2C);
    capture_service(services[HID_GET_VERSION], 0, frames);
    check(frames[0].ecx == (expected & ~RDCHCAP_I2C_HID),
          "HID version: service omits I2C when disabled by a setting");
    hid_test_own_options = NULL;
    hid_read_own_options();
    hid_coexist_refresh();
    fakecrs.eax = PLAT_API_GET_BUS_TABLE;
    fakecrs.edx = 0x12345678;
    fakecrs.ecx = 0x87654321;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && fakecrs.edx == 0x12345678 && fakecrs.ecx == 0x87654321,
          "HID V86 API: function 20h has no bus table answer");

    check(!pnp_ps2_adopt_due(plat_ms()), "HID: no legacy INF adoption");
    vxd_restore_appy(0);
    check(restore_complete && restore_result < 0, "HID: no restore of move-check backups");

    thk_hid_diag();
    run_diag_appy();
    {
        /* Each way of closing, with two platform sources holding buttons;
           a truncated report still gets the closed answer. */
        static const char *const ways[] = {"CONFIG_PRESHUTDOWN", "CONFIG_SHUTDOWN", "System_VM_Terminate"};
        unsigned way;

        for (way = 0; way < ARRAY_SIZE(ways); way++) {
            report.absolute = 0;
            report.x = report.y = 0;
            report.source = 1;
            report.buttons = 1;
            check(hid_pointer_answer(services[HID_POINTER_DELIVER], &report) == 1,
                  "HID pointer closing: first source press is queued with registers kept");
            report.source = 2;
            report.buttons = 2;
            check(hid_pointer_answer(services[HID_POINTER_DELIVER], &report) == 1 &&
                  m_platform_buttons == 3, "HID pointer closing: second source press is queued");
            if (way == 0) vxd_cmconfig(CONFIG_PRESHUTDOWN, 0, 0, 0, 0);
            else if (way == 1) vxd_cmconfig(CONFIG_SHUTDOWN, 0, 0, 0, 0);
            else vxd_control(0x04, VMH, 0, 0, 0);
            report.size--;
            report.buttons = 0;
            check(hid_pointer_answer(services[HID_POINTER_DELIVER], &report) == 2 &&
                  hid_platform_slots_clear(), ways[way]);
            report.size++;
            /* Reopen for the next way; the fixture alone does this. */
            shutting_down = 0;
            hid_exit_closed = 0;
        }
        report.source = 1;
    }
    report.buttons = 1;
    call_hid_pointer(services[HID_POINTER_DELIVER], &report);
    check(!vxd_control(0x1C, VMH, 0, 0, 0) && !key_timer && !m_buttons,
          "HID pointer departure: a platform hold alone does not prevent dynamic unload");
    report.buttons = 0;
    check(hid_pointer_answer(services[HID_POINTER_DELIVER], &report) == 2 && !m_buttons,
          "HID pointer: after dynamic exit a release answers closed with no buttons held");
    mock_key_timeout = 0;
}

static void hid_test_clear_diag(void)
{
    hid_diag_shutdown();
    hid_snap_closed = 0;
    hid_unloading = 0;
    hid_diag_retried = 0;
    diag_events = diag_writes = diag_flushes = diag_bad_context = 0;
    diag_appy_requests = diag_appy_cancels = 0;
    diag_appy_fail = 0;
    diag_during_flush = NULL;
    mock_diag_appy = NULL;
    log_init();
    diag_saved_mask = level_writes = 0;
    hid_diag_event = hid_diag_ready = 0;
    memset(&hid_refusal_slots, 0, sizeof(hid_refusal_slots));
    memset(&hid_refusal_once, 0, sizeof(hid_refusal_once));
    memset(hid_once_bus, 0, sizeof(hid_once_bus));
    memset(hid_refusal_bus, 0, sizeof(hid_refusal_bus));
    memset(hid_last_refusal, 0, sizeof(hid_last_refusal));
    hid_evidence.count = 0;
    hid_diag_pnp_id("");
    hid_diag_begin(HID_PS2_DIAG, 12);
}

static void fire_aux_event(void)
{
    if (!mock_aux_event) return;
    mock_aux_event = 0;
    thk_ps2_aux_event();
}

static void run_aux_timeout(u32 ms)
{
    u32 handle = mock_aux_timer;
    mock_systime = ms;
    mock_aux_timer = 0;
    mock_context = 1;
    if (handle) thk_ps2_aux_timer();
    mock_context = 0;
}

static void aux_tick(u32 ms)
{
    run_aux_timeout(ms);
    fire_aux_event();
}

static void aux_run_window(u32 first)
{
    unsigned i;
    for (i = 0; i <= 100; i += 20) aux_tick(first + i);
}

static void aux_reset_fixture(int poll)
{
    ps2_release();
    fire_aux_event();
    aux_poll_logged = hid_ps2_port_owned = 0;
    mock_aux_status = mock_aux_reads = mock_aux_burst = mock_aux_rate_40 = 0;
    mock_aux_ccb = 0x32;
    mock_aux_ccb_reads = mock_aux_unlocked = mock_vtd_bad_context = 0;
    mock_aux_ccb_delay = mock_aux_ccb_pending = mock_aux_locked_reads = 0;
    mock_aux_key = -1;
    mock_vtd_minimum = 1;
    poll_timer = 0;
    mock_vtd_begin = mock_vtd_end = mock_vtd_fail = 0;
    mock_systime = mock_systime_step = tsc_per_ms = tsc_per_us = 0;
    mock_kbc_begin = 0;
    mock_smb_pad = mock_timeout_fail = mock_poll_fail = mock_priority_fail = 0;
    mock_version = 0x0400;
    hid_refused = hid_settings_off = 0;
    hid_test_own_options = NULL;
    mock_plat_ddb = 0;
    strcpy(mock_mouse_loader, "RDCHID.VXD");
    mock_poll_setting = (u32)poll;
    hid_read_own_options();
    if (cb) cb->opts2 &= ~OPT2_NOPS2;
    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_DIAG);
}

static void aux_fixture(int poll)
{
    aux_reset_fixture(poll);
    check(ps2_start(11) == 0, "aux IRQ: starts with the devnode IRQ");
}

static int aux_refusal(unsigned reason, int fallback)
{
    struct rdch_refusal refusal;
    unsigned i, j;
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if (!(hid_refusal_slots.present & (1U << i)) ||
            rdch_refusal_read(&refusal, hid_refusal_slots.record[i], RDCH_RF_SIZE) != RDCH_READ_OK ||
            refusal.reason != reason || refusal.id.function != RDCH_FN_PS2) continue;
        if (refusal.irq_line != 11 || refusal.detail != 11 || refusal.detail2 != 100 ||
            refusal.step != RDCH_STEP_RESOURCES ||
            !!(refusal.flags & RDCH_RF_F_FALLBACK) != fallback) return 0;
        for (j = 0; j < refusal.value_count; ++j)
            if (refusal.values[j].code == RDCH_VALUE_KBC_COMMAND_BYTE)
                return 0;
        return 1;
    }
    return 0;
}

static void test_aux_seed(unsigned slot, unsigned function, unsigned reason,
                          const char *pnp)
{
    struct rdch_refusal record = {0};

    record.id.driver = RDCH_DRV_VXD;
    record.id.function = function;
    record.id.pci_loc = record.id.bus_addr = RDCH_UNKNOWN;
    strcpy(record.id.pnp_hid, pnp);
    record.reason = reason;
    record.step = RDCH_STEP_RESOURCES;
    record.uptime_ms = 250;
    record.attempt = 1;
    rdch_refusal_write(diag_saved[slot], &record);
    diag_saved_mask |= 1U << slot;
}

/* /NOSTICKSCROLL from the Options value to the lone stick's packets. */
static void test_stick_scroll_option(void)
{
    static const char *const options[] = {"/D", "/D /NOSTICKSCROLL", NULL};
    unsigned i;

    for (i = 0; i < 3; i++) {
        int off = i == 1;

        aux_reset_fixture(0);
        hid_test_own_options = options[i];
        hid_read_own_options();
        check(ps2tp_noscroll == off && !hid_own_opts2, "stick scroll: the Options value sets winhid's own flag alone");
        stick = 1;
        st_mid = 0;
        m_buttons = m_dy = m_dz = 0;
        relative_pointer(NULL, 4, 0, 8, 0, 0);
        check(off ? m_buttons == 4 && !m_dz : !m_buttons && m_dz,
              off ? "stick scroll: off, the middle button is held" : "stick scroll: on, the middle button scrolls");
        relative_pointer(NULL, 0, 0, 0, 0, 0);
        stick = 0;
    }
    aux_reset_fixture(0);
}

static int pad_cfg_is(int tap, int tapdrag, int swipe, int scroll, int edge, int tap_ms, int drag_ms,
                      int speed, int scroll_speed)
{
    return ptp_cfg.tap == tap && ptp_cfg.tapdrag == tapdrag && ptp_cfg.swipe == swipe &&
           ptp_cfg.scroll == scroll && ptp_cfg.edge == edge && ptp_cfg.tap_ms == tap_ms &&
           ptp_cfg.drag_ms == drag_ms && ptp_cfg.speed == speed && ptp_cfg.scroll_speed == scroll_speed;
}

static int pad_cfg_more(int draglock, int pinch, int accel)
{
    return ptp_cfg.draglock == draglock && ptp_cfg.pinch == pinch && ptp_cfg.accel == accel;
}

/* The pad's and the stick's settings from the registry: in range they are taken, anything else is
   as if it were not there, and a later read without them goes back to what the driver always did. */
static void test_pad_settings(void)
{
    static const struct test_pad_value set[] = {
        {"TouchpadTap", 4, 4, 0}, {"TouchpadTapDrag", 3, 4, 0}, {"TouchpadSwipe", 4, 4, 0},
        {"TouchpadScroll", 4, 4, 1}, {"TouchpadEdgeScroll", 4, 4, 0}, {"TouchpadTapTime", 4, 4, 80},
        {"TouchpadSpeed", 4, 4, 1000}, {"TouchpadScrollSpeed", 4, 4, 10}, {"StickMiddleScroll", 4, 4, 0},
        {"StickSensitivity", 4, 4, 255}, {"StickSpeed", 4, 4, 0}, {"StickResetCheck", 4, 4, 0},
        {"TouchpadDragLock", 4, 4, 1}, {"TouchpadPinch", 3, 4, 1}, {"TouchpadAccel", 4, 4, 0}, {NULL, 0, 0, 0}};
    static const struct test_pad_value high[] = {
        {"TouchpadTap", 4, 4, 2}, {"TouchpadTapDrag", 4, 4, 2}, {"TouchpadSwipe", 4, 4, 2},
        {"TouchpadScroll", 4, 4, 3}, {"TouchpadEdgeScroll", 4, 4, 1}, {"TouchpadTapTime", 4, 4, 1001},
        {"TouchpadSpeed", 4, 4, 9}, {"TouchpadScrollSpeed", 4, 4, 1001}, {"StickMiddleScroll", 4, 4, 2},
        {"StickSensitivity", 4, 4, 256}, {"StickSpeed", 4, 4, 0xFFFFFFFFUL}, {"StickResetCheck", 4, 4, 2},
        {"TouchpadDragLock", 4, 4, 2}, {"TouchpadPinch", 4, 4, 2}, {"TouchpadAccel", 4, 4, 2}, {NULL, 0, 0, 0}};
    static const struct test_pad_value text[] = {
        {"TouchpadTap", 1, 4, 0}, {"TouchpadTapDrag", 4, 2, 0}, {"TouchpadSwipe", 1, 4, 0},
        {"TouchpadScroll", 1, 4, 0}, {"TouchpadEdgeScroll", 1, 4, 0}, {"TouchpadTapTime", 4, 2, 80},
        {"TouchpadSpeed", 1, 4, 200}, {"TouchpadScrollSpeed", 1, 4, 200}, {"StickMiddleScroll", 1, 4, 0},
        {"StickSensitivity", 1, 4, 5}, {"StickSpeed", 4, 2, 5}, {"StickResetCheck", 1, 4, 0},
        {"TouchpadDragLock", 1, 4, 1}, {"TouchpadPinch", 4, 2, 1}, {"TouchpadAccel", 1, 4, 0}, {NULL, 0, 0, 0}};
    /* what RDCMOU.INF and RDCSMBD.INF write (hdrcheck.py holds the two together) */
    static const struct test_pad_value inf[] = {
        {"TouchpadTap", 3, 4, 1}, {"TouchpadTapDrag", 3, 4, 1}, {"TouchpadSwipe", 3, 4, 1},
        {"TouchpadScroll", 3, 4, 2}, {"TouchpadEdgeScroll", 3, 4, 2}, {"TouchpadTapTime", 3, 4, 300},
        {"TouchpadSpeed", 3, 4, 100}, {"TouchpadScrollSpeed", 3, 4, 100}, {"StickMiddleScroll", 3, 4, 1},
        {"StickSensitivity", 3, 4, 0xFFFFFFFFUL}, {"StickSpeed", 3, 4, 0xFFFFFFFFUL}, {"StickResetCheck", 3, 4, 1},
        {"TouchpadDragLock", 3, 4, 0}, {"TouchpadPinch", 3, 4, 0}, {"TouchpadAccel", 3, 4, 1},
        {"TouchpadTwoFingerRight", 3, 4, 1}, {"TouchpadCornerRight", 3, 4, 1}, {NULL, 0, 0, 0}};
    const struct test_pad_value *bad[] = {NULL, high, text, inf};
    unsigned i;

    aux_reset_fixture(0);
    hid_test_own_options = "/D";
    test_pad_values = set;
    hid_read_own_options();
    check(pad_cfg_is(0, 0, 0, 1, 0, 80, 80, 1000, 10) && pad_cfg_more(1, 1, 0), "pad settings: every value in range is taken");
    check(ps2tp_noscroll && ps2tp_noask && ps2tp_stick_cfg.Present ==
          (TP_PRESENT(TP_SET_SENSITIVITY) | TP_PRESENT(TP_SET_SPEED)) &&
          ps2tp_stick_cfg.Value[TP_SET_SENSITIVITY] == 255 && !ps2tp_stick_cfg.Value[TP_SET_SPEED],
          "pad settings: the stick's four are taken");
    for (i = 0; i < 4; i++) {
        test_pad_values = bad[i];
        hid_read_own_options();
        check(ptp_cfg.two_right && ptp_cfg.corner_right && pad_cfg_is(1, 1, 1, 2, 2, 300, 300, 100, 100) && pad_cfg_more(0, 0, 1) && !ps2tp_noscroll && !ps2tp_noask && !ps2tp_stick_cfg.Present,
              i == 0 ? "pad settings: none there, the driver's own behaviour" :
              i == 1 ? "pad settings: out of range counts as not there" :
              i == 2 ? "pad settings: a wrong type or size counts as not there" :
              "pad settings: what the INFs write is the driver's own behaviour");
        test_pad_values = set;
        hid_read_own_options();
    }
    test_pad_values = NULL;
    /* wheel detents that wait for the callback are held in its 16 bits */
    aux_reset_fixture(0);
    mouse_event(0, 0, 30000, -30000);
    mouse_event(0, 0, 30000, -30000);
    check(m_dz == 32767 && m_dw == -32767, "pad settings: waiting wheel detents do not wrap");
    m_dz = m_dw = 0;
    hid_test_own_options = "/D /NOSTICKSCROLL";
    hid_read_own_options();
    check(ps2tp_noscroll, "pad settings: the switch alone still turns middle scrolling off");
#ifdef WIN9X
    /* a pinch's Ctrl goes the way of the keys and is waited for */
    keyq_tail = keyq_head;
    check(ptp_ctrl && !ptp_ctrl(PTP_CTRL_WAITS) && ptp_ctrl(PTP_CTRL_DOWN) && ptp_ctrl(PTP_CTRL_WAITS) &&
          keyq[(keyq_head + sizeof(keyq) - 1) % sizeof(keyq)] == 0x1D, "pad settings: Ctrl is queued");
    keyq_tail = keyq_head;
    check(ptp_ctrl(PTP_CTRL_UP) && keyq[(keyq_head + sizeof(keyq) - 1) % sizeof(keyq)] == 0x9D && !key_owed,
          "pad settings: and let go");
    keyq_tail = keyq_head;
#endif
    hid_test_own_options = NULL;
    hid_read_own_options();
    aux_reset_fixture(0);
}

/* Record 0013, section 14.3: the real start and stop publish the stick. */
static void test_ps2_stick_rows(void)
{
    u8 block[RDCH_ST_HEADER_SIZE + 4 * RDCH_ST_ENTRY_SIZE], *row = block + RDCH_ST_HEADER_SIZE;
    u32 written = 0;

    aux_reset_fixture(0);
    hid_diag_set_ready();
    hid_snap_closed = 0;
    memset(hid_status_slots, 0, sizeof(hid_status_slots));
    mock_smb_pad = mock_smb_reject = mock_stick_found = 1;
    check(!ps2_start(11) && ps2_id == 5, "stick: PS/2 touch pad starts");
    mock_smb_pad = mock_smb_reject = 0;
    check(!hid_status_answer(block, sizeof(block), &written) && rdch_get16(block + 10) == 2 &&
          rdch_get16(row + 8) == RDCH_ST_KIND_PAD &&
          rdch_get16(row + RDCH_ST_ENTRY_SIZE + 8) == RDCH_ST_KIND_STICK &&
          rdch_get32(row + RDCH_ST_ENTRY_SIZE) == 1 &&
          rdch_get32(row + 4) == rdch_get32(row + RDCH_ST_ENTRY_SIZE + 4),
          "stick: the pad start publishes its stick beside the pad");
    ps2_stop();
    check(!hid_status_answer(block, sizeof(block), &written) && !rdch_get16(block + 10),
          "stick: the stop removes the pad and its stick");
    aux_reset_fixture(0);
    hid_diag_set_ready();
    mock_smb_pad = mock_smb_reject = 1;
    mock_stick_found = 0;
    check(!ps2_start(11) && ps2_id == 5 &&
          !hid_status_answer(block, sizeof(block), &written) && rdch_get16(block + 10) == 1 &&
          rdch_get16(row + 8) == RDCH_ST_KIND_PAD, "stick: no evidence, no stick row");
    mock_smb_pad = mock_smb_reject = 0;
    ps2_stop();
    aux_reset_fixture(0);
}

static void test_aux_refusal_restart(void)
{
    struct rdch_identity id;
    unsigned i, writes;

    aux_reset_fixture(0);
    hid_log_set_serial(0);
    test_aux_seed(0, RDCH_FN_PS2, RDCH_REASON_PS2_NO_INTERRUPT, "PNP0F13");
    test_aux_seed(1, RDCH_FN_PS2, RDCH_REASON_INTERRUPT_POLLED, "");
    test_aux_seed(2, RDCH_FN_TOUCHPAD, RDCH_REASON_PS2_NO_INTERRUPT, "");
    hid_read_diagnostics();
    hid_diag_pnp_id("PNP0F13");
    hid_entry_identity(&id, hid_diag_probe(HID_PS2_DIAG));
    rdch_first_reason(&hid_refusal_once, &id, RDCH_REASON_PS2_NO_INTERRUPT);
    hid_diag_set_ready();
    mock_smb_pad = mock_smb_reject = 1;
    check(!ps2_start(11) && ps2_id == 5, "aux restart: PS/2 touch pad starts");
    mock_smb_pad = mock_smb_reject = 0;
    thk_hid_diag();
    run_diag_appy();
    check(!hid_diag_pending() && !diag_events && !diag_writes && hid_refusal_once.count == 1 &&
          rdch_get32(hid_refusal_slots.record[0] + RDCH_RF_REASON) == RDCH_REASON_PS2_NO_INTERRUPT &&
          rdch_get32(hid_refusal_slots.record[0] + RDCH_RF_UPTIME_MS) == 250 &&
          rdch_get32(hid_refusal_slots.record[1] + RDCH_RF_REASON) == RDCH_REASON_INTERRUPT_POLLED &&
          rdch_get32(hid_refusal_slots.record[2] + RDCH_RF_REASON) == RDCH_REASON_PS2_NO_INTERRUPT,
          "aux restart: idle start keeps the earlier IRQ records and writes nothing");

    mock_systime = 600;
    mock_aux_status = 0x21;
    mock_aux_data = 8;
    writes = diag_writes;
    mock_context = 1;
    ps2_hwint(ps2_irqh);
    mock_context = 0;
    check(diag_writes == writes && hid_diag_pending() && !hid_refusal_once.count,
          "aux restart: the first IRQ queues the clear without registry calls");
    thk_hid_diag();
    run_diag_appy();
    for (i = 0; i < 3; ++i)
        check(rdch_get32(diag_saved[i] + RDCH_RF_STEP) == RDCH_STEP_CLEARED &&
              rdch_get32(diag_saved[i] + RDCH_RF_UPTIME_MS) == 600,
              "aux restart: the first IRQ persists the clear for a matching identity");
    writes = diag_writes;
    mock_aux_status = 0x21;
    ps2_hwint(ps2_irqh);
    thk_hid_diag();
    run_diag_appy();
    check(diag_writes == writes && diag_flushes == 1,
          "aux restart: the second IRQ writes nothing more");

    aux_reset_fixture(0);
    hid_log_set_serial(0);
    test_aux_seed(0, RDCH_FN_PS2, RDCH_REASON_PS2_PROTOCOL, "");
    hid_read_diagnostics();
    hid_diag_set_ready();
    cb->opts2 |= OPT2_NOTP;
    check(!ps2_start(11), "aux restart: mouse starts after reason 32");
    thk_hid_diag();
    run_diag_appy();
    check(diag_flushes == 1 && rdch_get32(diag_saved[0] + RDCH_RF_STEP) == RDCH_STEP_CLEARED,
          "aux restart: reason 32 still clears at start");

    aux_reset_fixture(0);
    hid_log_set_serial(0);
    test_aux_seed(0, RDCH_FN_PS2, RDCH_REASON_PS2_NO_INTERRUPT, "");
    hid_read_diagnostics();
    hid_diag_set_ready();
    mock_smb_pad = 1;
    check(!ps2_start(11) && ps2_id == 6, "aux restart: pad starts on SMBus");
    thk_hid_diag();
    run_diag_appy();
    check(diag_flushes == 1 && rdch_get32(diag_saved[0] + RDCH_RF_STEP) == RDCH_STEP_CLEARED,
          "aux restart: SMBus mode clears the IRQ refusal at start");

    aux_reset_fixture(1);
    hid_log_set_serial(0);
    test_aux_seed(0, RDCH_FN_PS2, RDCH_REASON_INTERRUPT_POLLED, "");
    hid_read_diagnostics();
    hid_diag_set_ready();
    cb->opts2 |= OPT2_NOTP;
    check(!ps2_start(11), "aux restart: polling enabled for the mouse");
    mock_aux_status = 0x21;
    mock_aux_data = 8;
    aux_run_window(20);
    aux_tick(122);
    thk_hid_diag();
    run_diag_appy();
    check(aux_polled && mock_aux_reads && !aux_delivered &&
          rdch_get32(diag_saved[0] + RDCH_RF_REASON) == RDCH_REASON_INTERRUPT_POLLED &&
          rdch_get32(diag_saved[0] + RDCH_RF_ATTEMPT) == 2,
          "aux restart: polled bytes keep reason 23 and count the new attempt");

    aux_reset_fixture(0);
    hid_log_set_serial(0);
    test_aux_seed(0, RDCH_FN_PS2, RDCH_REASON_PS2_NO_INTERRUPT, "");
    hid_read_diagnostics();
    hid_diag_set_ready();
    cb->opts2 |= OPT2_NOTP;
    check(!ps2_start(11), "aux restart: mouse starts for another IRQ check");
    mock_aux_status = 0x21;
    aux_run_window(20);
    thk_hid_diag();
    run_diag_appy();
    check(rdch_get32(diag_saved[0] + RDCH_RF_REASON) == RDCH_REASON_PS2_NO_INTERRUPT &&
          rdch_get32(diag_saved[0] + RDCH_RF_ATTEMPT) == 2 &&
          rdch_get32(diag_saved[0] + RDCH_RF_UPTIME_MS) == 120,
          "aux restart: a missing IRQ replaces reason 34 and counts the new attempt");
    ps2_release();
}

static void test_aux_refusal_once(void)
{
    static const char line[] = "ps2: the PS/2 mouse port has data";
    const char *first, *second;
    unsigned i;

    aux_fixture(0);
    for (i = 0; i < 2; ++i) {
        if (i) check(!ps2_start(11), "aux diagnosis: restarts before IRQ proof");
        mock_aux_status = 0x21;
        aux_run_window(20 + 200 * i);
    }
    first = pnp_findstr(hid_log_head()->text, line);
    check(first && !pnp_findstr(first + 1, line) &&
          hid_refusal_slots.present == 1 &&
          rdch_get32(hid_refusal_slots.record[0] + RDCH_RF_ATTEMPT) == 2,
          "aux diagnosis: two refusals count twice and print once before IRQ proof");

    check(!ps2_start(11), "aux diagnosis: restarts to prove IRQ delivery");
    mock_aux_status = 0x21;
    mock_aux_data = 8;
    ps2_hwint(ps2_irqh);
    ps2_release();
    check(!ps2_start(11), "aux diagnosis: restarts after IRQ proof");
    mock_aux_status = 0x21;
    aux_run_window(420);
    first = pnp_findstr(hid_log_head()->text, line);
    second = first ? pnp_findstr(first + 1, line) : NULL;
    check(second && !pnp_findstr(second + 1, line) &&
          rdch_get32(hid_refusal_slots.record[0] + RDCH_RF_ATTEMPT) == 1,
          "aux diagnosis: another refusal prints after the interrupt proves recovery");
}

static void test_aux_irq(void)
{
    struct rdch_evidence *ev;
    aux_fixture(0);
    ev = hid_diag_probe(HID_PS2_DIAG);
    check(!poll_timer && mock_aux_timer, "aux IRQ: the independent timer works with normal polling off");
    aux_run_window(20);
    check(!ev->reason && ps2_status() && !mock_aux_ccb_reads,
          "aux IRQ: an empty buffer proves nothing");
    mock_aux_status = 0x21;
    aux_tick(140);
    mock_aux_status = 1;
    aux_tick(160);
    mock_aux_status = 0x21;
    aux_tick(180);
    aux_tick(200);
    aux_tick(220);
    aux_tick(240);
    aux_tick(260);
    aux_tick(279);
    check(!ev->reason && ps2_status(), "aux IRQ: keyboard status restarts the 100 ms window");
    aux_tick(280);
    check(ev->reason == RDCH_REASON_PS2_NO_INTERRUPT && ev->state == RDCH_STATE_DECLINED &&
          ev->irq_line == 11 && !ps2_held(), "aux IRQ: 100 ms refuses and releases the port");
    check(mock_aux_reads == 1 && mock_aux_locked_reads == 1 &&
          aux_refusal(RDCH_REASON_PS2_NO_INTERRUPT, 0),
          "aux IRQ: reason 34 drains the stuck aux byte under the lock and omits the command byte");
    check(pnp_findstr(hid_log_head()->text, "IRQ 11 never arrived; the pointing device") &&
          !pnp_findstr(hid_log_head()->text, "8042 command byte read"),
          "aux IRQ: default log names the IRQ and device without a controller reply verdict");

    aux_fixture(0);
    mock_aux_status = 0x21;
    aux_tick(20);
    aux_tick(40);
    aux_tick(60);
    aux_tick(80);
    aux_tick(100);
    run_aux_timeout(120);
    mock_aux_status = 0;    /* Controller output became idle before the event. */
    fire_aux_event();
    check(!mock_aux_ccb_reads && aux_refusal(RDCH_REASON_PS2_NO_INTERRUPT, 0),
          "aux IRQ: refuses without a diagnostic read when the output became idle");

    aux_fixture(0);
    mock_aux_data = 8;
    mock_aux_status = 0x21;
    ps2_hwint(ps2_irqh);
    mock_aux_status = 0x21;
    mock_aux_data = 0;
    aux_run_window(20);
    check(mock_aux_reads == 2 && !hid_diag_probe(HID_PS2_DIAG)->reason && ps2_status() &&
          rdch_get32(hid_evidence.entry[0] + RDCH_EV_AUX_LOST_EDGES) == 1,
          "aux IRQ: one lost edge drains once and increments evidence with no refusal");
    check(pnp_findstr(hid_log_head()->text, "ps2: an aux byte waited without IRQ 11; read once") != NULL,
          "aux IRQ: lost edge logs the devnode IRQ");
    ps2_release();

    mock_smb_pad = 1;
    check(!ps2_start(11) && smbtp_active() && !mock_aux_timer,
          "aux IRQ: intentional SMBus silence never arms the watch");
    ps2_release();
    mock_smb_pad = 0;
    mock_f4_fail = 1;
    check(ps2_start(11) != 0 && !mock_aux_timer, "aux IRQ: a failed enable never arms the watch");
    ps2_release();
    mock_f4_fail = 0;
}

static void test_aux_ccb_privacy(void)
{
    struct rdch_snapshot_block block;
    char ring[1024];
    u8 snapshot[RDCH_SN_MAX];
    rdch_u32 bytes, offset;
    int index, reserved = 0;
    const struct hid_probe *probe;

    aux_fixture(1);
    mock_aux_status = 0x21;
    aux_run_window(20);
    /* Both reserved bits are clear, so the delayed reply can be mistaken for this key. */
    mock_aux_key = 0x12;
    mock_aux_ccb_delay = 100;
    aux_tick(122);
    check(!mock_aux_ccb_reads && !mock_aux_ccb_pending,
          "aux poll privacy: polling does not request a controller reply");
    hid_log_copy(ring, sizeof(ring) - 1, &bytes);
    ring[bytes] = 0;
    check(pnp_findstr(ring, "IRQ 11 never arrived; the PS/2 mouse port is polled") != NULL &&
          pnp_findstr(ring, "8042 command byte read") == NULL &&
          pnp_findstr(ring, "8042 aux interrupt bit") == NULL,
          "aux poll privacy: ring gives polling result without a controller reply verdict");
    probe = hid_bus(HID_PS2_DIAG);
    check(probe->setup.regs[0] == RDCH_UNKNOWN,
          "aux poll privacy: evidence does not store the command byte");
    check(aux_refusal(RDCH_REASON_INTERRUPT_POLLED, 1),
          "aux poll privacy: refusal does not store the in-flight key");
    index = probe->index;
    if (index >= 0) {
        bytes = hid_snapshot_answer(index, snapshot, sizeof(snapshot));
        offset = RDCH_SN_SIZE;
        while (offset < bytes && rdch_snapshot_next(&block, snapshot, bytes, &offset) == RDCH_READ_OK)
            if (block.type == RDCH_SN_PS2_8042)
                reserved = block.length == 12 && rdch_get32(block.data) == RDCH_UNKNOWN;
    }
    check(reserved, "aux poll privacy: snapshot preserves the reserved slot without the key");
    mock_aux_ccb_pending = 0;
    ps2_release();
    fire_aux_event();
}

static void test_ps2_poll_setting(void)
{
    mock_poll_setting = 1;
    mock_poll_type = WINHID_REG_BINARY;
    hid_read_own_options();
    check(ps2_poll_enabled, "Ps2Poll: accepts four-byte REG_BINARY");
    mock_poll_size = 3;
    hid_read_own_options();
    check(!ps2_poll_enabled, "Ps2Poll: rejects a short REG_BINARY");
    mock_poll_size = sizeof(u32);
    mock_poll_type = WINHID_REG_DWORD;
    hid_read_own_options();
    check(ps2_poll_enabled, "Ps2Poll: still accepts REG_DWORD");
}

static void test_aux_poll_ambiguity(void)
{
    int begins;

    aux_fixture(1);
    begins = n_kbc_begin;
    mock_kbc_ambiguous = 1;
    mock_aux_status = 0x21;
    mock_aux_data = 8;
    aux_run_window(20);
    check(n_kbc_begin == begins + 2 && aux_polled && ps2_status() &&
          mock_aux_rate_40 == 1 && !aux_refusal(RDCH_REASON_PS2_NO_INTERRUPT, 0),
          "aux poll: ambiguous first setup retries before deciding whether to refuse");
    ps2_release();
    fire_aux_event();

    aux_fixture(1);
    begins = n_kbc_begin;
    mock_kbc_ambiguous = 2;
    mock_aux_status = 0x21;
    mock_aux_data = 8;
    aux_run_window(20);
    check(!mock_kbc_ambiguous && n_kbc_begin == begins + 3 && !ps2_held() &&
          !mock_aux_rate_40 && !aux_refusal(RDCH_REASON_PS2_NO_INTERRUPT, 0),
          "aux poll: two ambiguous reads release the port without a refusal");
    fire_aux_event();

    aux_fixture(1);
    begins = n_kbc_begin;
    mock_kbc_ambiguous = 1;
    mock_kbc_begin = KBC_FAILED;
    mock_aux_status = 0x21;
    mock_aux_data = 8;
    aux_run_window(20);
    check(n_kbc_begin == begins + 3 && ps2_held() && !ps2_status() &&
          aux_refusal(RDCH_REASON_PS2_NO_INTERRUPT, 0) && aux_timer,
          "aux poll: hard second failure closes input and schedules hand-back");
    mock_kbc_begin = 0;
    aux_tick(220);
    check(!ps2_held() && !ps2_release_pending,
          "aux poll: deferred hand-back releases the controller claim");
    fire_aux_event();
}

static void test_aux_poll(void)
{
    {
        int begins;
        aux_reset_fixture(0);
        mock_virtualize_ok = 0;
        begins = n_kbc_begin;
        check(ps2_start(11) != 0 && !ps2_held() && n_kbc_begin == begins,
              "D-PS-55 failed IRQ claim unwinds its new BIOS hook before touching the controller");
        mock_virtualize_ok = 1;
        ps2_release();
    }

    aux_fixture(0);
    check(aux_program_poll_rate() == KBC_FAILED && !mock_aux_rate_40,
          "D-PS-54 denied polling cannot reprogram an IRQ stream");
    ps2_release();
    fire_aux_event();

    {
        u32 flags;

        aux_fixture(0);
        relative_mouse.rx.count = 1;
        relative_mouse.rx.bat_candidate = 1;
        mock_pad_protocol_fallback = 1;
        flags = irq_save();
        ps2_reset();
        irq_restore(flags);
        mock_pad_protocol_fallback = 0;
        check(!relative_mouse.rx.count && !relative_mouse.rx.bat_candidate,
              "D-PS-55 confirmed owner reset clears pending relative receive state");
        ps2_release();
    }

    aux_fixture(1);
    mock_aux_status = 0x21;
    mock_aux_data = 8;
    aux_run_window(20);
    check(mock_vtd_begin == 1 && ps2_status() && mock_aux_rate_40 == 1 &&
          mock_last_timeout_ms == 2 && !mock_aux_ccb_reads,
          "aux poll: begins once at event time at 40 samples/s and requests a 2 ms tick");
    check(pnp_findstr(hid_log_head()->text,
                      "ps2: IRQ 11 never arrived; the PS/2 mouse port is polled every 2 ms (Ps2Poll 1)") != NULL,
          "aux poll: reports the devnode IRQ and the requested interval");
    transaction_active = 1;
    aux_tick(122);
    check(!mock_aux_reads, "aux poll: skips a pending byte during controller commands");
    transaction_active = 0;
    aux_tick(124);
    check(!mock_aux_ccb_reads && aux_refusal(RDCH_REASON_INTERRUPT_POLLED, 1),
          "aux poll: a drain permits publishing fallback reason 23 without reading the CCB");
    mock_aux_status = 1;
    aux_tick(126);
    check(mock_aux_reads == 1 && mock_aux_status == 1 && !mock_aux_unlocked,
          "aux poll: leaves a keyboard byte waiting and reads aux under the interrupt lock");
    mock_aux_status = 0x21;
    mock_aux_data = 0;
    ps2_hwint(ps2_irqh);
    check(mock_vtd_end == 0 && relative_mouse.rx.count == 2, "aux poll: late IRQ keeps packet and defers End");
    aux_tick(128);
    check(mock_vtd_end == 1 && !mock_vtd_bad_context, "aux poll: ends once at event time");
    mock_aux_status = 0x21;
    ps2_hwint(ps2_irqh);
    check(relative_mouse.rx.count == 0, "aux poll: the next IRQ completes the packet");
    ps2_release();
    fire_aux_event();
    check(mock_vtd_end == 1, "aux poll: release after the late IRQ does not repeat End");

    aux_fixture(1);
    mock_vtd_fail = 1;
    mock_aux_status = 0x21;
    mock_aux_burst = 10;
    aux_run_window(20);
    aux_tick(122);
    check(mock_aux_reads == 8 && mock_aux_status == 0x21,
          "aux poll: one tick reads at most eight bytes");
    ps2_release();
    fire_aux_event();
    check(mock_vtd_begin == 1 && !mock_vtd_end && !mock_vtd_bad_context,
          "aux poll: failed Begin never calls End");

    aux_fixture(1);
    mock_vtd_minimum = 2;
    mock_aux_status = 0x21;
    aux_run_window(20);
    ps2_release();
    fire_aux_event();
    check(!mock_vtd_begin && !mock_vtd_end, "aux poll: checks the VTD minimum before Begin");
}

static unsigned aux_log_count(const char *line)
{
    const char *p = hid_log_head()->text;
    unsigned count = 0;

    while ((p = pnp_findstr(p, line)) != NULL) {
        ++p;
        ++count;
    }
    return count;
}

static void test_aux_poll_once(void)
{
    static const char polling[] = "ps2: IRQ 11 never arrived";
    static const char ccb[] = "ps2: 8042 command byte read ";
    struct pnode *node;
    unsigned i, slot;
    u32 now, attempt;

    aux_reset_fixture(1);
    node = pnp_node_alloc();
    check(node != NULL, "aux poll APM: allocate devnode for repeated IRQ loss");
    if (!node) return;
    node->kind = PK_INPUT;
    node->dn = 0x7183;
    strcpy(node->id, "ACPI\\PNP0F03");
    ps2_managed = 1;
    ps2_owner = node->dn;
    mock_irq = 11;
    core_up = started = poll_timer = mcb_sel = 1;
    poll_suspended = poll_transition = pm_mouse_bios_only = 0;
    node->state = MOUSE_APM_PARKED;

    for (i = 0; i < 3; ++i) {
        now = 20 + 200 * i;
        check(vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_STANDBY, node->dn, 0, 0) ==
              CR_SUCCESS && node->started && mock_aux_timer && !aux_delivered,
              "aux poll APM: resume re-arms IRQ detection");
        mock_aux_status = 0x21;
        mock_aux_data = 8;
        aux_run_window(now);
        mock_aux_ccb = i == 1 ? 0x30 : 0x32;
        aux_tick(now + 102);
        check(aux_polled && aux_refusal(RDCH_REASON_INTERRUPT_POLLED, 1),
              "aux poll APM: polling publishes a refusal without the command byte");
        if (i == 1) {
            check(aux_log_count(polling) == 1,
                  "aux poll APM: repeated reason 23 logs the polling line once before IRQ proof");
            check(aux_log_count(ccb) == 0,
                  "aux poll APM: repeated reason 23 omits the controller reply verdict before IRQ proof");
            attempt = 0;
            for (slot = 0; slot < RDCH_RF_SLOTS; ++slot) {
                const u8 *record = hid_refusal_slots.record[slot];
                if ((hid_refusal_slots.present & (1U << slot)) &&
                    rdch_get32(record + RDCH_RF_REASON) == RDCH_REASON_INTERRUPT_POLLED)
                    attempt = rdch_get32(record + RDCH_RF_ATTEMPT);
            }
            check(attempt == 2,
                  "aux poll APM: repeated reason 23 still advances the attempt count");
            mock_aux_status = 0x21;
            ps2_hwint(ps2_irqh);
            fire_aux_event();
            check(aux_delivered && !aux_polled &&
                  !aux_refusal(RDCH_REASON_INTERRUPT_POLLED, 1),
                  "aux poll APM: real IRQ delivery clears reason 23");
        }
        vxd_cmconfig(DDK_CONFIG_APM, DDK95_SUSPEND_OK, node->dn, 0, 0);
        fire_aux_event();
    }
    check(aux_log_count(polling) == 2 && aux_log_count(ccb) == 0,
          "aux poll APM: renewed IRQ loss logs polling again without a controller reply verdict");
    node->dn = 0;
    ps2_owner = ps2_managed = mcb_sel = 0;
}

static void test_aux_poll_evidence(void)
{
    static const char *const cases[2][2] = {
        { "aux IRQ recovery: mouse before reason 23", "aux IRQ recovery: mouse after reason 23" },
        { "aux IRQ recovery: protocol fallback before reason 23",
          "aux IRQ recovery: protocol fallback after reason 23" }
    };
    unsigned pad, reported;

    for (pad = 0; pad < 2; ++pad) {
        for (reported = 0; reported < 2; ++reported) {
            struct rdch_evidence *ev;
            const u8 *raw;
            u32 state, reason, route;
            unsigned writes;

            aux_reset_fixture(1);
            hid_diag_set_ready();
            mock_pad_protocol_fallback = pad;
            check(!ps2_start(11), "aux IRQ recovery: port starts");
            mock_pad_protocol_fallback = 0;
            ev = hid_diag_probe(HID_PS2_DIAG);
            state = ev->state;
            reason = ev->reason;
            route = ev->route;
            raw = hid_evidence.entry[ev->index];
            check(state == (pad ? RDCH_STATE_FALLBACK : RDCH_STATE_SERVED) &&
                  reason == (pad ? RDCH_REASON_PS2_PROTOCOL : 0) && route == RDCH_ROUTE_PS2,
                  "aux IRQ recovery: evidence records the initial mouse route");

            mock_aux_status = 0x21;
            mock_aux_data = 8;
            aux_run_window(20);
            if (reported) aux_tick(122);
            check(aux_polled && (reported ?
                  aux_refusal(RDCH_REASON_INTERRUPT_POLLED, 1) : aux_report_poll),
                  "aux IRQ recovery: polling reaches the intended diagnosis phase");
            thk_hid_diag();
            run_diag_appy();
            writes = diag_writes;

            mock_aux_status = 0x21;
            mock_context = 1;
            ps2_hwint(ps2_irqh);
            mock_context = 0;
            check(diag_writes == writes && !diag_bad_context && !mock_vtd_end,
                  "aux IRQ recovery: IRQ does no registry or VTD work");
            aux_tick(124);
            thk_hid_diag();
            run_diag_appy();
            check(!aux_polled && !aux_report_poll && mock_vtd_end == 1 &&
                  ev->state == state && ev->reason == reason && ev->route == route &&
                  rdch_get32(raw + RDCH_EV_STATE) == state &&
                  rdch_get32(raw + RDCH_EV_REASON) == reason &&
                  rdch_get32(raw + RDCH_EV_ROUTE) == route &&
                  !aux_refusal(RDCH_REASON_INTERRUPT_POLLED, 1) &&
                  diag_writes == writes + 2 * reported &&
                  (!reported || rdch_get32(diag_saved[0] + RDCH_RF_STEP) == RDCH_STEP_CLEARED),
                  cases[pad][reported]);
            ps2_release();
            fire_aux_event();
        }
    }
}

static void test_aux_exits(void)
{
    struct pnode *node = pnp_node_alloc();
    unsigned exit;
    int timers;
    check(node != NULL, "aux poll: allocate an APM devnode");
    if (!node) return;
    ps2_managed = 1;
    node->kind = PK_INPUT;
    node->dn = 0x7182;
    strcpy(node->id, "ACPI\\PNP0F03");
    mock_irq = 11;
    for (exit = 0; exit < 5; ++exit) {
        aux_fixture(1);
        ps2_owner = node->dn;
        node->started = 1;
        node->state = 0;
        mock_aux_status = 0x21;
        aux_run_window(20);
        check(mock_vtd_begin == 1, "aux poll exit: starts with one VTD reference");
        switch (exit) {
        case 0:
            mock_priority_fail = 1;
            timers = n_set_timeout;
            ps2_release();
            check(mock_aux_timer && !mock_aux_event && !mock_vtd_end && !aux_polled,
                  "aux poll exit: defers End to the timeout when the priority event cannot queue");
            run_aux_timeout(150);
            check(n_set_timeout == timers + 1 && mock_vtd_end == 1 &&
                  !mock_aux_event && !mock_aux_timer && !mock_vtd_bad_context,
                  "aux poll exit: global timeout re-arms then finishes End after priority allocation fails");
            break;
        case 1:
            strcpy(mock_mouse_loader, "PLAT.VXD");
            hid_coexist_refresh();
            break;
        case 2:
            vxd_cmconfig(DDK_CONFIG_APM, DDK95_SUSPEND_OK, node->dn, 0, 0);
            check(!ps2_status() && node->state == MOUSE_APM_PARKED,
                  "aux IRQ APM: suspend parks the port");
            check(!pnp_ps2_register() && !ps2_status(), "aux IRQ APM: registration cannot wake a parked port");
            break;
        case 3:
            static_boot = 1;
            vxd_control(0x05, VMH, 0, 0, 0);
            static_boot = 0;
            break;
        case 4:
            check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && mock_aux_timer &&
                  aux_polled && !mock_aux_event && !mock_vtd_end,
                  "aux poll exit: refused unload leaves the polled pad armed");
            ps2_release();
            break;
        }
        if (exit != 0)
            check(!mock_vtd_end && !aux_polled, "aux poll exit: ends mode immediately and defers End");
        aux_tick(150);
        mock_priority_fail = 0;
        fire_aux_event();
        check(mock_vtd_end == 1 && !mock_vtd_bad_context, "aux poll exit: deferred End runs once");
        if (exit == 3) {
            hid_exit_closed = shutting_down = hid_i2c_closing = 0;
            serial_exit = SERIAL_RUNNING;
        }
        if (exit == 2) {
            mock_aux_status = 0;
            mock_poll_setting = 0;
            hid_read_own_options();
            core_up = started = poll_timer = mcb_sel = 1;
            poll_suspended = poll_transition = pm_mouse_bios_only = 0;
            check(!vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_STANDBY, node->dn, 0, 0) &&
                  node->started && mock_aux_timer && !aux_delivered,
                  "aux IRQ APM: resume re-enables on the devnode IRQ and re-arms");
            mcb_sel = 0;
            mock_aux_status = 0x21;
            aux_run_window(170);
            check(aux_refusal(RDCH_REASON_PS2_NO_INTERRUPT, 0),
                  "aux IRQ APM: missing delivery is detected afresh after resume");
        }
    }
    ps2_release();
    fire_aux_event();
    mock_systime_step = 100;
}

static void record_during_diag_flush(void)
{
    diag_during_flush = NULL;
    hid_diag_refuse(HID_SMB_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_NO_MEMORY,
                    0, 0, 0, 0, 0, 0);
}

static void test_hid_diag_dynamic_ready(void)
{
    static const u32 versions[] = { 0x40A, 0x45A };
    static const u8 packet[] = { 8, 0xab, 2 };
    u16 previous_port = com_port;
    unsigned i, stop;
    int calls, bad_context;

    for (i = 0; i < sizeof(versions) / sizeof(versions[0]); i++) {
        for (stop = 0; stop < 4; stop++) {
            reset_mocks();
            hid_test_clear_diag();
            static_boot = deferred_boot = shutting_down = hid_exit_closed = 0;
            hid_unloading = 0;
            serial_exit = SERIAL_RUNNING;
            dyn_state = DYN_NEW;
            mock_plat_ddb = 0;
            mock_version = versions[i];
            mock_init_state = 0x40000000UL;
            mock_irq_mask = 1;
            calls = n_init_state_calls;
            bad_context = n_bad_context;
            mock_priority_fail = stop == 3;
            check(!vxd_control(0x1B, VMH, 0, 0, 0) && n_init_state_calls == calls &&
                  !hid_diag_ready, "dynamic diagnostics: IF clear leaves readiness unqueried");
            hid_cancel_arrival();
            mock_irq_mask = 0;
            if (stop == 3) {
                void (__cdecl *retry)(void) = mock_diag_retry;
                mock_priority_fail = 0;
                mock_diag_retry = NULL;
                if (retry) retry();
                check(retry && diag_events == 1 && n_init_state_calls == calls,
                      "dynamic diagnostics: a timer recovers a failed priority event allocation");
            }
            if (stop == 1 || stop == 2) {
                u32 msg = stop == 1 ? 0x1C : 0x05;
                check(diag_events == 1 && n_bad_context == bad_context,
                      "dynamic diagnostics: readiness check is pending in the system VM");
                check(!vxd_control(msg, VMH, 0, 0, 0) && !diag_events,
                      "dynamic diagnostics: unload or exit cancels the readiness event");
                thk_hid_diag();
                check(n_init_state_calls == calls && !hid_diag_ready,
                      "dynamic diagnostics: cancelled work cannot query or enable diagnostics");
                continue;
            }
            hid_log_init(RDCH_LEVEL_DIAG);
            com_port = 0x3F8;
            hid_log_set_serial(1);
            mock_serial_bytes = mock_serial_masked = 0;
            mock_serial_watch = 1;
            hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_RESOURCES, RDCH_REASON_INTERRUPT_CONNECT,
                            0, 12, 0, 0, 0, 0);
            hid_diag_report(HID_PS2_DIAG, packet, sizeof(packet));
            check(!diag_writes && !mock_serial_bytes,
                  "dynamic diagnostics: no output from the guarded load");
            thk_hid_diag();
            run_diag_appy();
            check(n_init_state_calls == calls + 1 && hid_diag_ready && !diag_events &&
                  n_bad_context == bad_context && !diag_bad_context && diag_flushes == 1 &&
                  mock_serial_bytes && !mock_serial_masked &&
                  pnp_findstr(hid_log_head()->text, "ps2: report 3 bytes: 08 ab 02"),
                  "dynamic diagnostics: system VM event enables registry, COM1 and packet output");
            mock_serial_watch = 0;
            hid_log_set_serial(0);
            com_port = previous_port;
            vxd_control(0x1C, VMH, 0, 0, 0);
        }
    }
    hid_test_clear_diag();
    mock_version = 0x400;
    reset_mocks();
    hid_test_clear_diag();
    static_boot = deferred_boot = shutting_down = hid_exit_closed = hid_unloading = 0;
    serial_exit = SERIAL_RUNNING;
    dyn_state = DYN_NEW;
    mock_plat_ddb = 0;
    mock_version = 0x45A;
    mock_init_state = SYSSTATE_KERNEL32TERMINATED;
    mock_irq_mask = 0;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && kernel_gone,
          "Appy pace: a load after Kernel32_Shutdown asks for no poll");
    hid_cancel_arrival();
    kernel_gone = 0;
}

static void test_hid_diag_event_retry(void)
{
    void (__cdecl *retry)(void);
    int armed;

    hid_test_clear_diag();
    hid_diag_ready = 1;
    mock_priority_fail = 1;
    hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_RESOURCES, RDCH_REASON_INTERRUPT_CONNECT,
                    0, 12, 0, 0, 0, 0);
    retry = mock_diag_retry;
    mock_diag_retry = NULL;
    armed = retry != NULL;
    mock_priority_fail = 0;
    if (retry) retry();
    check(armed && diag_events == 1,
          "diag registry: refused priority event retries without a poll timer");
    hid_diag_shutdown();
    hid_test_clear_diag();
}

static void test_hid_diag_registry(void)
{
    unsigned slot;
    struct rdch_evidence *ev;
    struct rdch_refusal record;
    u32 previous;

    hid_test_clear_diag();
    ev = hid_diag_probe(HID_PS2_DIAG);
    ev->protocol = RDCH_PROTOCOL_PS2;
    hid_diag_publish(HID_PS2_DIAG, RDCH_STATE_SERVED);
    hid_diag_ready = 1;
    thk_hid_diag();
    check(!diag_events && !diag_writes && !diag_flushes,
          "diag registry: a successful first start writes nothing");

    hid_diag_ready = 0;
    hid_refused = hid_settings_off = 0;
    if (cb) cb->opts2 &= ~OPT2_NOPS2;
    mock_virtualize_ok = 0;
    check(ps2_start(12) != 0, "diag: IRQ attach failure reaches the PS/2 start path");
    mock_virtualize_ok = 1;
    check(!diag_events && !hid_diag_pending(),
          "diag registry: a refusal before Init_Complete queues no work");
    thk_hid_diag();
    check(!diag_events && !diag_writes && !diag_flushes,
          "diag registry: a refusal before Init_Complete is only in memory");
    mock_plat_ddb = 0;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(diag_events == 1 && !diag_writes && !diag_flushes,
          "diag registry: Init_Complete queues the write without doing it");
    thk_hid_diag();
    check(mock_diag_appy && !diag_writes && !diag_flushes && hid_diag_pending(),
          "diag registry: priority event requests Appy without registry calls");
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1,
          "diag registry: waiting Appy prevents dynamic unload");
    run_diag_appy();
    check(diag_appy_requests == 1 && diag_saved_mask && diag_writes >= 2 &&
          diag_flushes == 1 && !diag_bad_context,
          "diag registry: Appy writes binary slots and Overwritten, then flushes");
    for (slot = 0; slot < RDCH_RF_SLOTS; ++slot)
        if ((diag_saved_mask & (1U << slot)) &&
            rdch_get32(diag_saved[slot] + RDCH_RF_FUNCTION) == RDCH_FN_PS2) break;
    check(slot < RDCH_RF_SLOTS && rdch_refusal_read(&record, diag_saved[slot], RDCH_RF_SIZE) == RDCH_READ_OK &&
          record.reason == RDCH_REASON_INTERRUPT_CONNECT && record.id.driver == RDCH_DRV_VXD &&
          record.irq_line == 12 && record.detail == 12 && record.attempt == 1,
          "diag registry: refusal carries VxD and IRQ identity");
    previous = diag_writes;
    memset(&hid_refusal_slots, 0, sizeof(hid_refusal_slots));
    hid_read_diagnostics();
    check(slot < RDCH_RF_SLOTS && (hid_refusal_slots.present & (1U << slot)) &&
          !hid_refusal_slots.dirty && diag_writes == previous,
          "diag registry: a fresh image reloads the prior refusal without writing");
    mock_context = 1;
    ev->protocol = RDCH_PROTOCOL_PS2;
    hid_diag_publish(HID_PS2_DIAG, RDCH_STATE_SERVED);
    mock_context = 0;
    check(diag_writes == previous && diag_events == 1,
          "diag registry: a successful start from the poll path only queues the clear");
    diag_fail_flush_once = 1;
    thk_hid_diag();
    run_diag_appy();
    check(diag_events == 1 && hid_refusal_slots.dirty && diag_flushes == 2,
          "diag registry: failed flush leaves the changed slots pending for retry");
    thk_hid_diag();
    run_diag_appy();
    check(slot < RDCH_RF_SLOTS && rdch_get32(diag_saved[slot] + RDCH_RF_STEP) == RDCH_STEP_CLEARED &&
          rdch_get32(diag_saved[slot] + RDCH_RF_REASON) == 0 && diag_flushes == 3 && !diag_bad_context &&
          !hid_refusal_slots.dirty,
          "diag registry: Appy persists and flushes the clear");

    hid_test_clear_diag();
    hid_diag_set_ready();
    hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_INTERRUPT_CONNECT,
                    0, 12, 0, 0, 0, 0);
    thk_hid_diag();
    hid_log_set_level(RDCH_LEVEL_DIAG);
    hid_diag_report(HID_PS2_DIAG, (const u8 *)"", 0);
    check(mock_diag_appy && diag_events == 1,
          "diag registry: a report queues its own priority event while Appy waits");
    thk_hid_diag();
    check(mock_diag_appy && !hid_report_count && diag_appy_requests == 1,
          "diag registry: report event leaves the existing Appy request alone");
    hid_log_set_serial(1);
    hid_log_emit("serial\n", 7);
    check(mock_diag_appy && diag_events == 1 && hid_log_serial_pending(),
          "diag registry: a serial line queues a priority event while Appy waits");
    thk_hid_diag();
    hid_log_set_serial(0);
    diag_during_flush = record_during_diag_flush;
    run_diag_appy();
    check(diag_events == 1 && hid_refusal_slots.dirty && diag_flushes == 1,
          "diag registry: a refusal recorded during Appy remains dirty");
    thk_hid_diag();
    run_diag_appy();
    check(diag_appy_requests == 2 && diag_flushes == 2 && !hid_refusal_slots.dirty,
          "diag registry: the later Appy request writes the new refusal");

    record_during_diag_flush();
    thk_hid_diag();
    hid_diag_shutdown();
    check(diag_appy_cancels == 1 && !mock_diag_appy && !hid_diag_pending(),
          "diag registry: shutdown cancels the waiting Appy request");

    hid_test_clear_diag();
    hid_diag_set_ready();
    record_during_diag_flush();
    diag_appy_fail = 1;
    thk_hid_diag();
    thk_hid_diag();
    check(diag_appy_requests == 1 && !diag_events && !diag_flushes &&
          hid_refusal_slots.dirty,
          "diag registry: refused Appy request waits for a timer before retrying");
    if (mock_diag_retry) {
        void (__cdecl *retry)(void) = mock_diag_retry;
        mock_diag_retry = NULL;
        retry();
    }
    thk_hid_diag();
    thk_hid_diag();
    check(diag_appy_requests == 2 && !diag_events && !diag_flushes &&
          !mock_diag_retry && hid_refusal_slots.dirty,
          "diag registry: refused Appy request retries only once");
    hid_diag_shutdown();
}

static u32 hid_test_dioc(struct dioc_params *dio)
{
    struct service_frame frames[2];
    call_plat_control(WINCORE_DDB[DDB_CONTROL], W32_DEVICEIOCONTROL, VMH, 0, (u32)dio, frames);
    return frames[0].eax;
}

#include "../../win32/rdchmon/monstatus.h"

static void test_hid_status(void)
{
    struct dioc_params dio = {0};
    u32 storage[RDCH_ST_MAX_BLOCK / sizeof(u32)], returned = 0, generation;
    u8 *block = (u8 *)storage, *i2c;
    unsigned slot, rank = NO_DEVICE;
    int present = 0, missing = 0, pad = 0, incomplete = 0;

    bss_pending = 0;
    hid_snap_closed = 0;
    memset(hid_status_slots, 0, sizeof(hid_status_slots));
    dio.out = storage;
    dio.out_size = sizeof(storage);
    dio.returned = &returned;
    dio.code = RDCHCTL_GET_VERSION;
    check(!hid_test_dioc(&dio) && (storage[1] & RDCHCAP_STATUS),
          "Status cap is set with empty census");
    dio.code = RDCHCTL_STATUS;
    check(!hid_test_dioc(&dio) && returned == RDCH_ST_HEADER_SIZE &&
          rdch_get16(block + 10) == 0 &&
          mon_status_reply(block, returned, &rank, &present, &missing, &pad, &incomplete, NULL) &&
          mon_status_rank(rank, present, incomplete) == NO_DEVICE,
          "9x tray source reads the empty VxD census");

    hid_status_pad_start(HID_PS2_DIAG);
    hid_status_pad_start(HID_SMB_DIAG);
    slot = hid_status_i2c_start(HID_STATUS_SCREEN | HID_STATUS_PEN);
    hid_status_i2c_activity(slot, 0, RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING,
                            RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_PEN_IN_RANGE);
    dio.code = RDCHCTL_GET_VERSION;
    check(!hid_test_dioc(&dio) && (storage[1] & RDCHCAP_STATUS),
          "Status cap is set for DIOC with live rows");
    check(!(hid_version_caps(&returned, 0) & RDCHCAP_STATUS),
          "Status is absent from the PM and V86 version caps");
    dio.code = RDCHCTL_STATUS;
    dio.out_size = RDCH_ST_HEADER_SIZE - 1;
    check(hid_test_dioc(&dio) == ERROR_INSUFFICIENT_BUFFER && returned == 0,
          "Status below header size fails without bytes");
    dio.out_size = RDCH_ST_HEADER_SIZE + RDCH_ST_ENTRY_SIZE;
    check(!hid_test_dioc(&dio) && returned == RDCH_ST_HEADER_SIZE &&
          rdch_get16(block + 4) == RDCH_ST_HEADER_SIZE + 4 * RDCH_ST_ENTRY_SIZE &&
          (rdch_get16(block + 8) & RDCH_ST_F_OVERFLOW) && rdch_get16(block + 10) == 4,
          "Status short buffer returns overflow header and retry size");
    dio.out_size = sizeof(storage);
    check(!hid_test_dioc(&dio) && returned == RDCH_ST_HEADER_SIZE + 4 * RDCH_ST_ENTRY_SIZE &&
          !(rdch_get16(block + 8) & RDCH_ST_F_OVERFLOW), "Status full buffer returns four rows");
    i2c = block + RDCH_ST_HEADER_SIZE + 2 * RDCH_ST_ENTRY_SIZE;
    check(rdch_get32(block + RDCH_ST_HEADER_SIZE) == 1 &&
          rdch_get32(block + RDCH_ST_HEADER_SIZE + RDCH_ST_ENTRY_SIZE) == 2 &&
          rdch_get16(block + RDCH_ST_HEADER_SIZE + 8) == RDCH_ST_KIND_PAD &&
          rdch_get16(block + RDCH_ST_HEADER_SIZE + RDCH_ST_ENTRY_SIZE + 8) == RDCH_ST_KIND_PAD &&
          rdch_get32(i2c) == slot && rdch_get16(i2c + 8) == RDCH_ST_KIND_SCREEN &&
          rdch_get32(i2c + RDCH_ST_ENTRY_SIZE) == slot &&
          rdch_get16(i2c + RDCH_ST_ENTRY_SIZE + 8) == RDCH_ST_KIND_PEN,
          "Status rows identify PS/2, SMBus and both I2C collections");
    check(mon_status_reply(block, returned, &rank, &present, &missing, &pad, &incomplete, NULL) &&
          rank == TOUCHING && present && pad && !missing && !incomplete,
          "9x tray source reads live VxD Status rows");
    generation = rdch_get32(i2c + 4);
    hid_status_i2c_stop(slot);
    check(!hid_test_dioc(&dio) && rdch_get16(block + 10) == 2,
          "Status retires the old I2C generation on stop");
    check(hid_status_i2c_start(HID_STATUS_PAD) == slot, "Status reuses the vacant slot");
    check(!hid_test_dioc(&dio) && rdch_get16(i2c + 8) == RDCH_ST_KIND_PAD &&
          rdch_get32(i2c + 4) && rdch_get32(i2c + 4) != generation,
          "Status replug advances generation and reports the I2C pad");
    hid_diag_close_admission();
    dio.code = RDCHCTL_GET_VERSION;
    check(!hid_test_dioc(&dio) && !(storage[1] & RDCHCAP_STATUS),
          "Status cap is clear after admission closes");
    dio.code = RDCHCTL_STATUS;
    storage[0] = RDCH_UNKNOWN;
    check(hid_test_dioc(&dio) == ERROR_NOT_SUPPORTED && !returned &&
          storage[0] == RDCH_UNKNOWN, "Status rejects the stale endpoint after admission closes");
    hid_snap_closed = 0;
    hid_status_i2c_stop(slot);
    hid_status_pad_stop(HID_PS2_DIAG);
    hid_status_pad_stop(HID_SMB_DIAG);
}

static void test_aux_refusal_scrub(void)
{
    struct rdch_refusal record = {0};
    struct dioc_params dio = {0};
    u8 buffer[RDCH_LG_SIZE + RDCH_RF_SIZE];
    u8 expected[RDCH_RF_SIZE];
    u32 returned;

    hid_test_clear_diag();
    record.id.driver = RDCH_DRV_VXD;
    record.id.function = RDCH_FN_PS2;
    record.id.pci_loc = record.id.bus_addr = RDCH_UNKNOWN;
    strcpy(record.id.pnp_hid, "PNP0F13");
    record.irq_line = 12;
    record.reason = RDCH_REASON_PS2_NO_INTERRUPT;
    record.step = RDCH_STEP_RESOURCES;
    record.attempt = 3;
    record.value_count = 3;
    record.values[0].code = RDCH_VALUE_PS2;
    record.values[0].value = 1;
    record.values[1].code = RDCH_VALUE_KBC_COMMAND_BYTE;
    record.values[1].value = 0x12;
    record.values[2].code = RDCH_VALUE_PS2_IDENTIFY;
    record.values[2].value = 3;
    rdch_refusal_write(diag_saved[0], &record);
    diag_saved_mask = 1;

    record.values[1] = record.values[2];
    record.value_count = 2;
    rdch_refusal_write(expected, &record);
    hid_read_diagnostics();
    dio.code = RDCHCTL_GET_DIAGNOSTICS;
    dio.out = (u32 *)buffer;
    dio.out_size = sizeof(buffer);
    dio.returned = &returned;
    check(!hid_test_dioc(&dio) && returned == sizeof(buffer) &&
          !memcmp(buffer + RDCH_LG_SIZE, expected, sizeof(expected)),
          "aux refusal load: live reply omits the retired value and preserves the record");
    check(!diag_writes && rdch_get32(diag_saved[0] + RDCH_RF_VALUE_COUNT) == 3,
          "aux refusal load: the registry write waits for readiness");

    hid_diag_set_ready();
    thk_hid_diag();
    run_diag_appy();
    check(diag_writes && diag_flushes == 1 && !hid_refusal_slots.dirty &&
          !memcmp(diag_saved[0], expected, sizeof(expected)),
          "aux refusal write: persisted bytes omit the retired value and preserve the record");
    hid_test_clear_diag();
}

static u32 hid_test_api(u32 api, u32 size, int v86, u8 *data, u32 *carry)
{
    struct crs regs = {0};
    u32 previous = fakevm.high;
    regs.eax = api;
    regs.esi = size;
    if (v86) {
        regs.ecx = 0x1000;
        regs.edx = 0x100;
        fakevm.high = (u32)data - 0x10100;
        call_hid_api(WINCORE_DDB[DDB_V86_API], VMH, &regs);
    } else {
        regs.ecx = 0x1237;
        diag_pm_base = (u32)data;
        call_hid_api(WINCORE_DDB[DDB_PM_API], VMH, &regs);
    }
    fakevm.high = previous;
    *carry = regs.eflags & 1;
    return regs.eax;
}

static void test_hid_reserved_controls(void)
{
    static const u32 codes[] = {
        RDCHCTL_TOUCH_810, RDCHCTL_TOUCH_811, RDCHCTL_TOUCH_812, RDCHCTL_TOUCH_813
    };
    struct dioc_params dio = {0};
    u32 carry, result, returned, word;
    unsigned i;
    int mode;

    /* Serial touch now owns these numbers. A headerless request still
       cannot reach a device or return payload data through either entry. */
    serial_real_io = 1;
    dio.out = &word;
    dio.out_size = sizeof(word);
    dio.returned = &returned;
    for (i = 0; i < ARRAY_SIZE(codes); ++i) {
        dio.code = codes[i];
        word = returned = RDCH_UNKNOWN;
        check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER && word == RDCH_UNKNOWN &&
              returned == 0, "HID DIOC: touch function refuses a missing header without output");
        /* 813h has no API function. */
        for (mode = 0; i < 3 && mode < 2; ++mode) {
            result = hid_test_api(RDCHAPI_TOUCH_35 + i, 0, mode, NULL, &carry);
            check(result == RDCH_UNKNOWN && carry,
                  "HID PM/V86 API: missing touch header sets carry and FFFFFFFFh");
        }
    }
    serial_real_io = 0;
}

static void test_hid_dioc_ranges(void)
{
    struct dioc_params dio = {0};
    u32 carry, result, returned = RDCH_UNKNOWN;

    dio.code = RDCHCTL_GET_VERSION;
    dio.returned = &returned;
    dio.in = (const void *)0xbffffffcUL;
    dio.in_size = 4;
    result = hid_test_dioc(&dio);
    check(result == ERROR_INVALID_PARAMETER && returned == RDCH_UNKNOWN,
          "HID DIOC: input reaching kernel space is refused before touching the byte count");
    dio.returned = NULL;
    dio.in = (const void *)0xfffffffcUL;
    dio.in_size = 8;
    check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER, "HID DIOC: wrapping input is refused");
    dio.in = NULL;
    dio.in_size = 0;
    dio.out = (u32 *)0xbffffffcUL;
    dio.out_size = 4;
    check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER, "HID DIOC: output reaching kernel space is refused");
    dio.out = (u32 *)0xffffffffUL;
    dio.out_size = 4;
    check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER, "HID DIOC: wrapping output is refused");

    check(hid_test_api(RDCHAPI_GET_LOG, 4, 0, (u8 *)0xbffffffcUL, &carry) == RDCH_UNKNOWN &&
          carry, "HID PM API: a buffer reaching kernel space is refused");

    /* The pre-fix entry dereferences returned unconditionally. Only probe
     * that field once the entry has demonstrated that it validates ranges. */
    if (result != ERROR_INVALID_PARAMETER) return;
    dio.out = NULL;
    dio.out_size = 0;
    dio.returned = (u32 *)0xbffffffcUL;
    check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER, "HID DIOC: count reaching kernel space is refused");
    dio.returned = (u32 *)0xfffffffeUL;
    check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER, "HID DIOC: wrapping count is refused");
}

static void serial_test_irq(void)
{
    int context = mock_context;
    mock_context = 1;
    vxd_queue_serial();
    mock_context = context;
}

static void fire_hid_retry(void);
static void reset_serial_lifecycle(void);
static void test_hid_serial_unload(void)
{
    unsigned stops = serial_stops;

    reset_serial_lifecycle();
    mock_global_queued = 0;
    static_boot = mcb_sel = restore_event = poll_transition = poll_timer = 0;
    key_timer = ev_pending = m_pending = hid_plat_event = hid_checking = 0;
    core_up = started = 0;
    hid_test_clear_diag();
    serial_ready = 1;
    started = core_up = poll_timer = 1;
    serial_enter = 0;
    vxd_queue_serial();
    dispatch_global_event();
    serial_enter = 1;
    mock_timeout_fail = mock_global_fail = mock_priority_fail = 1;
    fire_timer();
    run_poll(1);
    mock_timeout_fail = mock_global_fail = mock_priority_fail = 0;
    check(!started && poll_suspended && !poll_timer && serial_deferred && !ev_pending,
          "serial drain stays deferred after poll timer failure suspends the core");
    check(!vxd_control(0x1C, VMH, 0, 0, 0) && !serial_ready &&
          !serial_deferred && serial_stops == stops + 1,
          "serial unload retires deferred work after polling is suspended");
    stops = serial_stops;
    hid_exit_closed = hid_unloading = hid_i2c_closing = 0;
    serial_exit = SERIAL_RUNNING;
    serial_ready = 1;
    serial_deferred = started = core_up = poll_suspended = poll_transition = 0;
    serial_irq_on_restore = 1;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && serial_ready &&
          serial_event && serial_stops == stops,
          "serial unload refuses notification after the general busy check");
    dispatch_serial_first();
    serial_ready = 1;
    serial_irq_on_restore = 3;
    check(!vxd_control(0x1C, VMH, 0, 0, 0) && !serial_ready &&
          !serial_event && !ev_pending && serial_stops == stops + 1,
          "serial unload closes notification admission before restoring interrupts");
    serial_irq_on_restore = 0;
    hid_exit_closed = hid_unloading = hid_i2c_closing = 0;
    serial_exit = SERIAL_RUNNING;
    serial_ready = 1;
    stops = serial_stops;
    serial_stop_blocked = 1;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && !serial_ready &&
          serial_stops == stops + 1, "serial unload refuses unresolved VCOMM teardown");
    serial_stop_blocked = 0;
    check(!vxd_control(0x1C, VMH, 0, 0, 0) && serial_stops == stops + 2,
          "serial unload retries VCOMM teardown with admission closed");
}

static void test_hid_serial_unload_keys(void)
{
    const u8 press = 0x1d;

    hid_exit_closed = hid_unloading = hid_i2c_closing = 0;
    serial_exit = SERIAL_RUNNING;
    serial_ready = 1;
    keyq_head = keyq_tail = ev_pending = mock_global_queued = n_keys = 0;
    mock_init_state = 0x20000000UL;
    mock_key_limit = 1;
    plat_key(&press, 1);
    dispatch_global_event();
    check(n_keys == 1 && mock_last_key == press && !ev_pending,
          "serial Ctrl make delivered before exit");
    serial_ctrl_held = 1;

    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && !serial_ready &&
          (ev_pending & EV_KEYS) && mock_global_queued && keyq_head != keyq_tail,
          "serial unload waits for the Ctrl break queued by stop");
    dispatch_global_event();
    check(n_keys == 2 && mock_last_key == 0x9d && !ev_pending && keyq_head == keyq_tail,
          "serial Ctrl break delivered after refused exit");
    check(!vxd_control(0x1C, VMH, 0, 0, 0),
          "serial unload succeeds after the Ctrl break drains");

    hid_exit_closed = hid_unloading = hid_i2c_closing = 0;
    serial_exit = SERIAL_RUNNING;
    serial_ready = 1;
    serial_ctrl_held = mock_global_fail = 1;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && key_timer &&
          !ev_pending && keyq_head != keyq_tail,
          "serial unload arms a key retry when VMM cannot queue the break");
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && key_timer,
          "serial unload waits for the pending key timer");
    mock_global_fail = 0;
    fire_key_timer();
    dispatch_global_event();
    check(n_keys == 3 && mock_last_key == 0x9d && !ev_pending && !key_timer &&
          !vxd_control(0x1C, VMH, 0, 0, 0),
          "serial unload succeeds after the delayed key break");
}

static void test_hid_serial_version(void)
{
    static const u32 bits = RDCHCAP_SERIAL_TOUCH | RDCHCAP_TOUCH_FUNCTIONS;
    struct dioc_params dio = {0};
    struct crs regs;
    u32 reply[3], returned;
    unsigned i;
    dio.code = RDCHCTL_GET_VERSION;
    dio.out = reply;
    dio.out_size = sizeof(reply);
    dio.returned = &returned;
    serial_ready = core_up = started = poll_timer = 1;
    for (i = 0; i < 2; ++i) {
        serial_test_serving = i;
        check(!hid_test_dioc(&dio) && (reply[1] & bits) == (i ? bits : 0),
              "serial DIOC version reflects service availability");
        memset(&regs, 0, sizeof(regs));
        vxd_pmapi(VMH, &regs);
        check((regs.ecx & bits) == (i ? bits : 0), "serial PM version reflects service availability");
        memset(&regs, 0, sizeof(regs));
        vxd_v86api(VMH, &regs);
        check((regs.ecx & bits) == (i ? bits : 0), "serial V86 version reflects service availability");
    }
    serial_test_serving = 0;
    serial_ready = core_up = started = poll_timer = 0;
}

static void serial_plat_during_drain(void)
{
    hid_plat_arrived((u32)hid_test_plat);
    dispatch_events();
}

static void reset_serial_lifecycle(void)
{
    hid_cancel_arrival();
    hid_exit_closed = hid_unloading = hid_i2c_closing = 0;
    kernel_gone = 0;
    serial_reload_pending = 0;
    hid_mouse_selection = HID_MOUSE_UNKNOWN;
    poll_suspended = poll_transition = 0;
    serial_exit = SERIAL_RUNNING;
    serial_event = serial_shutdown_pending = mock_serial_priority = 0;
    hid_plat_event = hid_arrival_pending = hid_serial_refresh = hid_arrival_priority = hid_arrival_wait = hid_arrival_dynamic = 0;
    mock_arrival_count = 0;
    hook_port_open();
    pnp_init();
}

static void test_hid_serial_integration(void)
{
    static const u32 codes[] = { RDCHCTL_TOUCH_810, RDCHCTL_TOUCH_811,
                                RDCHCTL_TOUCH_812, RDCHCTL_TOUCH_813 };
    struct dioc_params dio = {0};
    struct rdch_evidence entry = {0};
    struct rdch_refusal refusal = {0};
    u8 buffer[RDCH_EV_SIZE] = {0};
    u32 returned, carry;
    unsigned i;

    hid_test_clear_diag();
    mock_version = 0x400;
    reset_serial_lifecycle();
    ev_pending = 0;
    serial_ready = 1;
    serial_events = 0;
    serial_test_configured = 1;
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_version = HID_PLAT_INTREE_I2C_MIN_VERSION;
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    mock_init_state = 0;
    mock_boot_options = "/D /COM1";
    hid_test_own_options = "/D /COM1";
    hid_read_own_options();
    i = serial_opens;
    hid_coexist_refresh();
    dispatch_events();
    check(serial_opens == i + 1 && !serial_legacy &&
          serial_own_opts == (OPT_DEBUG | OPT_COM1) &&
          serial_platform_opts == (OPT_DEBUG | OPT_COM1),
          "serial coexistence passes both parsed debug option words");
    mock_winusb = 1;
    hid_coexist_refresh();
    dispatch_events();
    check(serial_opens == i + 2 && serial_legacy && !serial_platform_opts,
          "serial coexistence exposes the WINUSB match without consulting PLAT");
    mock_winusb = 0;
    mock_plat_ddb = 0; /* The arrival service can precede Get_DDB. */
    i = serial_opens;
    during_serial_event = serial_plat_during_drain;
    vxd_queue_serial();
    dispatch_global_event();
    during_serial_event = NULL;
    check(serial_opens == i, "serial PLAT arrival waits for a locked drain");
    mock_plat_ddb = (u32)hid_test_plat;
    mock_systime += 50;
    fire_hid_retry();
    dispatch_events();
    check(serial_opens == i + 1 && serial_platform_opts == (OPT_DEBUG | OPT_COM1),
          "serial PLAT arrival retries the COM1 decision after the locked drain");
    serial_test_configured = 0;
    mock_boot_options = NULL;
    mock_plat_ddb = 0;
    hid_own_opts = 0;
    serial_events = 0;
    vxd_queue_serial();
    check(serial_event && mock_serial_priority && !mock_global_queued && !serial_events,
          "serial callback queues a priority event without parsing");
    serial_enter = 0;
    dispatch_global_event();
    check(serial_deferred && !serial_events && !serial_event,
          "serial priority event defers while pointer polling owns the lock");
    serial_enter = 1;
    vxd_queue_serial();
    dispatch_global_event();
    check(!serial_deferred && serial_events == 1,
          "serial priority event drains under the pointer lock");
    i = serial_events;
    serial_test_due = 1;
    core_up = started = poll_timer = 1;
    fire_timer();
    check(serial_event && serial_events == i,
          "serial timer queues due work without calling VCOMM");
    dispatch_global_event();
    check(serial_events == i + 1, "serial timer work dispatches at event time");
    serial_test_due = 0;
    core_up = started = poll_timer = 0;
    ev_pending = 0;
    serial_ready = 0;

    dio.in = buffer;
    dio.in_size = sizeof(buffer);
    dio.out = (u32 *)buffer;
    dio.out_size = sizeof(buffer);
    dio.returned = &returned;
    rdch_put32(buffer, SER_HEADER_SIZE);
    rdch_put32(buffer + 4, SER_HEADER_VERSION);
    for (i = 0; i < ARRAY_SIZE(codes); ++i) {
        dio.code = codes[i];
        check(!hid_test_dioc(&dio) && serial_code == codes[i] && returned == SER_HEADER_SIZE,
              "serial touch DIOC routes to the serial module");
        if (i == 3) break;
        check(hid_test_api(RDCHAPI_TOUCH_35 + i, sizeof(buffer), 0, buffer, &carry) ==
              SER_HEADER_SIZE && !carry && serial_code == codes[i],
              "serial touch PM API routes to the serial module");
        check(hid_test_api(RDCHAPI_TOUCH_35 + i, sizeof(buffer), 1, buffer, &carry) ==
              SER_HEADER_SIZE && !carry && serial_code == codes[i],
              "serial touch V86 API routes to the serial module");
    }
    dio.code = RDCHCTL_TOUCH_811;
    dio.in_size = SER_HEADER_SIZE + sizeof(struct tw_cmd) - 1;
    check(core_pointer_enter(), "serial touch test holds the pointer lock");
    returned = 1;
    check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER && returned == 0,
          "short serial touch command returns invalid parameter with the pointer lock held");
    ++dio.in_size;
    rdch_put32(buffer + 4, SER_HEADER_VERSION + 1);
    returned = 1;
    check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER && returned == 0,
          "invalid serial touch command header returns invalid parameter with the pointer lock held");
    rdch_put32(buffer + 4, SER_HEADER_VERSION);
    returned = 1;
    check(hid_test_dioc(&dio) == ERROR_BUSY && returned == 0,
          "valid serial touch command header returns busy with the pointer lock held");
    core_pointer_leave();
    dio.in_size = sizeof(buffer);
    check(serial_controls == 10, "serial controls ran once through each transport");

    hid_test_clear_diag();
    refusal.id.function = RDCH_FN_SERIAL_TOUCH;
    refusal.id.pci_loc = refusal.id.bus_addr = RDCH_UNKNOWN;
    refusal.step = RDCH_STEP_IDENTIFY;
    refusal.reason = RDCH_REASON_SERIAL_NO_ANSWER;
    hid_diag_record(&refusal);
    entry.function = RDCH_FN_SERIAL_TOUCH;
    entry.route = RDCH_ROUTE_SERIAL;
    entry.protocol = RDCH_PROTOCOL_SERIAL_TOUCH;
    entry.state = RDCH_STATE_SERVED;
    entry.fw1 = TW_SER_ELO;
    hid_diag_serial(&entry, 1);
    dio.code = RDCHCTL_LIST_DEVICES;
    check(!hid_test_dioc(&dio) && returned == RDCH_EV_SIZE &&
          rdch_get32(buffer + RDCH_EV_FUNCTION) == RDCH_FN_SERIAL_TOUCH &&
          rdch_get32(buffer + RDCH_EV_FW1) == TW_SER_ELO,
          "serial evidence appears in the shared list");
    check(rdch_get32(hid_refusal_slots.record[0] + RDCH_RF_STEP) == RDCH_STEP_CLEARED &&
          hid_refusal_slots.present, "successful serial open clears the refusal slot");
    dio.code = RDCHCTL_GET_SNAPSHOT;
    rdch_put32(buffer, 0);
    check(!hid_test_dioc(&dio) && returned == RDCH_SN_SIZE,
          "serial snapshot has no PS/2 or SMBus blocks");
}

static void test_hid_diag_origin(void)
{
    u8 buffer[RDCH_LG_SIZE + RDCH_RF_SLOTS * RDCH_RF_SIZE];
    struct rdch_refusal record = {0};
    struct dioc_params dio = {0};
    u32 returned, rc, valid = 0x10, mask = 0xff10;

    hid_test_clear_diag();
    record.id.driver = RDCH_DRV_VXD;
    record.id.function = RDCH_FN_PS2;
    record.step = RDCH_STEP_SYSTEM;
    record.reason = RDCH_REASON_INTERRUPT_CONNECT;
    rdch_refusal_write(diag_saved[2], &record);
    record.id.function = RDCH_FN_I2CHID;
    rdch_refusal_write(diag_saved[6], &record);
    diag_saved_mask = (1U << 2) | (1U << 6);
    hid_read_diagnostics();
    hid_diag_record(&record);
    record.id.function = RDCH_FN_SMBUS;
    hid_diag_record(&record);

    dio.code = RDCHCTL_GET_DIAGNOSTICS;
    dio.out = (u32 *)buffer;
    dio.out_size = sizeof(buffer);
    dio.returned = &returned;
    rc = hid_test_dioc(&dio);
    check(!rc && returned == RDCH_LG_SIZE + 3 * RDCH_RF_SIZE &&
          (rdch_get32(buffer + RDCH_LG_FLAGS) & mask) == (valid | 0x500) &&
          rdch_get32(buffer + RDCH_LG_SIZE + RDCH_RF_FUNCTION) == RDCH_FN_SMBUS &&
          rdch_get32(buffer + RDCH_LG_SIZE + RDCH_RF_SIZE + RDCH_RF_FUNCTION) == RDCH_FN_PS2 &&
          rdch_get32(buffer + RDCH_LG_SIZE + 2 * RDCH_RF_SIZE + RDCH_RF_FUNCTION) == RDCH_FN_I2CHID,
          "diag origin: new and re-recorded slots follow answer order across gaps");

    record.id.function = RDCH_FN_PS2;
    hid_diag_started(&record.id);
    rc = hid_test_dioc(&dio);
    check(!rc && returned == RDCH_LG_SIZE + 3 * RDCH_RF_SIZE &&
          (rdch_get32(buffer + RDCH_LG_FLAGS) & mask) == (valid | 0x700) &&
          rdch_get32(buffer + RDCH_LG_SIZE + RDCH_RF_SIZE + RDCH_RF_STEP) == RDCH_STEP_CLEARED,
          "diag origin: a cleared refusal is recorded in the current start");

    hid_diag_set_ready();
    thk_hid_diag();
    run_diag_appy();
    rc = hid_test_dioc(&dio);
    check(!rc && !hid_refusal_slots.dirty && diag_flushes == 1 &&
          (rdch_get32(buffer + RDCH_LG_FLAGS) & mask) == (valid | 0x700),
          "diag origin: flushing to the registry preserves current origins");

    memset(&hid_refusal_slots, 0, sizeof(hid_refusal_slots));
    hid_read_diagnostics();
    rc = hid_test_dioc(&dio);
    check(!rc && returned == RDCH_LG_SIZE + 3 * RDCH_RF_SIZE &&
          (rdch_get32(buffer + RDCH_LG_FLAGS) & mask) == valid,
          "diag origin: registry records reloaded in a fresh image are historical");

    dio.out_size = RDCH_LG_SIZE;
    rc = hid_test_dioc(&dio);
    check(!rc && returned == RDCH_LG_SIZE &&
          rdch_get32(buffer + RDCH_LG_BYTES) == RDCH_LG_SIZE + 3 * RDCH_RF_SIZE &&
          (rdch_get32(buffer + RDCH_LG_FLAGS) & mask) == valid,
          "diag origin: a header alone advertises support without record bits");

    dio.code = RDCHCTL_GET_LOG;
    rc = hid_test_dioc(&dio);
    check(!rc && returned == RDCH_LG_SIZE &&
          !(rdch_get32(buffer + RDCH_LG_FLAGS) & mask),
          "diag origin: log answer has no origin flags");
}

#ifdef TEST_VXD_ENTRY
static const u8 *snapshot_find(const u8 *buffer, u32 size, u32 index, u32 type, u32 *length)
{
    struct rdch_snapshot snapshot;
    struct rdch_snapshot_block block;
    rdch_u32 bytes, offset = RDCH_SN_SIZE;
    if (rdch_snapshot_read(&snapshot, buffer, size, &bytes) != RDCH_READ_OK ||
        bytes != size || snapshot.index != index) return NULL;
    while (offset < bytes && rdch_snapshot_next(&block, buffer, bytes, &offset) == RDCH_READ_OK) {
        if (block.type != type) continue;
        if (rdch_sn_block_read(&block, type) != RDCH_READ_OK) return NULL;
        *length = block.length;
        return block.data;
    }
    return NULL;
}

static u32 *snapshot_dioc_returned;
static int snapshot_dioc_seen, snapshot_dioc_store_at_release;

static void snapshot_dioc_release(void)
{
    if (hid_snap_in_progress) snapshot_dioc_seen = 1;
    else if (snapshot_dioc_seen) {
        snapshot_dioc_store_at_release = *snapshot_dioc_returned != 0;
        diag_after_unlock = NULL;
    }
}

static int snapshot_has(const u8 *buffer, u32 size, u32 index, u32 type)
{
    u32 length;
    return snapshot_find(buffer, size, index, type, &length) != NULL;
}
#endif

static void test_hid_diag_transport(void)
{
    static u8 buffer[RDCH_HEAD_SIZE + 16384 + RDCH_LG_SIZE + 1];
    static const struct {
        u32 code, api, minimum;
    } reads[] = {
        { RDCHCTL_GET_DIAGNOSTICS, RDCHAPI_GET_DIAGNOSTICS, RDCH_LG_SIZE },
        { RDCHCTL_GET_LOG, RDCHAPI_GET_LOG, RDCH_LG_SIZE },
        { RDCHCTL_LIST_DEVICES, RDCHAPI_LIST_DEVICES, RDCH_EV_SIZE },
        { RDCHCTL_GET_SNAPSHOT, RDCHAPI_GET_SNAPSHOT, RDCH_SN_SIZE }
    };
    struct dioc_params dio = {0};
    struct rdch_snapshot snapshot;
    struct rdch_snapshot_block block;
    struct rdch_evidence *ev;
    u8 packet[] = { 8, 1, 2 };
    u32 word = 0, returned, carry, bytes, offset, needed;
    unsigned i, j, packets;
    int mode;

    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_NORMAL);
    ev = hid_diag_probe(HID_PS2_DIAG);
    ev->protocol = RDCH_PROTOCOL_PS2;
    hid_diag_publish(HID_PS2_DIAG, RDCH_STATE_SERVED);
    hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_INTERRUPT_CONNECT,
                    0, 12, 0, 0, 0, 0);
    hid_diag_report(HID_PS2_DIAG, packet, sizeof(packet));
    hid_log_init(RDCH_LEVEL_NORMAL);
    hid_log_emit("11-byte log", 11);

    dio.in = &word;
    dio.in_size = sizeof(word);
    dio.out = (u32 *)buffer;
    dio.returned = &returned;
    for (i = 0; i < ARRAY_SIZE(reads); ++i) {
        dio.code = reads[i].code;
        dio.out_size = reads[i].minimum - 1;
        memset(buffer, 0xcc, sizeof(buffer));
        check(hid_test_dioc(&dio) == ERROR_INSUFFICIENT_BUFFER &&
              buffer[0] == 0xcc, "diag DIOC: short buffer gets no partial write");
        dio.out_size = reads[i].minimum;
        mock_heap_fail = 1;
        bytes = hid_test_dioc(&dio);
        mock_heap_fail = 0;
        check(bytes == ERROR_NOT_ENOUGH_MEMORY && !returned && buffer[0] == 0xcc,
              "diag DIOC: allocation failure leaves the output untouched");
        bytes = hid_test_dioc(&dio);
        check(!bytes && returned == reads[i].minimum && buffer[returned] == 0xcc,
              "diag DIOC: minimum buffer gets a complete header or entry");
        if (bytes || returned != reads[i].minimum) continue;
        needed = reads[i].api == RDCHAPI_LIST_DEVICES ? RDCH_EV_SIZE : rdch_get32(buffer + 8);
        for (j = 0; j < 2; ++j) {
            dio.out_size = needed + j;
            memset(buffer, 0xcc, sizeof(buffer));
            diag_caller = buffer;
            diag_caller_size = dio.out_size;
            diag_locked_writes = 0;
            bytes = hid_test_dioc(&dio);
            diag_caller = NULL;
            check(!bytes && returned == needed && buffer[returned] == 0xcc,
                  "diag DIOC: exact and large buffers get the complete answer");
            check(!diag_locked_writes, "diag DIOC: caller output stays untouched while locked");
        }
        if (reads[i].api == RDCHAPI_GET_LOG)
            check(rdch_get32(buffer + RDCH_LG_DROPPED) == RDCH_UNKNOWN &&
                  rdch_get32(buffer + RDCH_LG_RING_BYTES) == 11 &&
                  !memcmp(buffer + rdch_get32(buffer + RDCH_LG_RING_OFFSET), "11-byte log", 11),
                  "diag DIOC: ring bytes and unknown drop count are returned");
        for (mode = 0; mode < 2; ++mode) {
            memset(buffer, 0xcc, sizeof(buffer));
            rdch_put32(buffer, 0);
            bytes = hid_test_api(reads[i].api, reads[i].minimum - 1, mode, buffer, &carry);
            check(carry && bytes >= reads[i].minimum && !rdch_get32(buffer) && buffer[4] == 0xcc,
                  "diag PM/V86: short buffer reports required size without writing");
            bytes = hid_test_api(reads[i].api, reads[i].minimum, mode, buffer, &carry);
            check(!carry && bytes == reads[i].minimum && buffer[bytes] == 0xcc,
                  "diag PM/V86: minimum buffer gets a complete header or entry");
            for (j = 0; j < 2; ++j) {
                memset(buffer, 0xcc, sizeof(buffer));
                rdch_put32(buffer, 0);
                bytes = hid_test_api(reads[i].api, needed + j, mode, buffer, &carry);
                check(!carry && bytes == needed && buffer[bytes] == 0xcc,
                      "diag PM/V86: exact and large buffers get the complete answer");
            }
        }
    }

    check(rdch_snapshot_read(&snapshot, buffer, sizeof(buffer), &bytes) == RDCH_READ_OK &&
          snapshot.level == 1, "diag snapshot: level 1 answer decodes");
    offset = RDCH_SN_SIZE;
    packets = 0;
    while (offset < bytes && rdch_snapshot_next(&block, buffer, bytes, &offset) == RDCH_READ_OK)
        if (block.type == RDCH_SN_PS2_PACKETS) ++packets;
    check(!packets, "diag snapshot: level 1 withholds packet block");
    check(snapshot_has(buffer, bytes, word, RDCH_SN_IDENTITY) &&
          snapshot_has(buffer, bytes, word, RDCH_SN_BINDING),
          "diag snapshot: PS/2 identity and binding validate");

    {
        struct crs regs = {0};
        u32 previous = fakevm.high;

        fakevm.high = (u32)buffer - (0xa0000UL - RDCH_SN_SIZE);
        regs.ecx = 0x9fff;
        regs.edx = 16 - RDCH_SN_SIZE + 0x100;
        regs.ecx -= 0x10;
        regs.esi = RDCH_SN_SIZE;
        regs.eax = RDCHAPI_GET_SNAPSHOT;
        rdch_put32(buffer, 0);
        call_hid_api(WINCORE_DDB[DDB_V86_API], VMH, &regs);
        check(!(regs.eflags & 1), "snapshot V86: span ending at A0000h fits");
        ++regs.esi;
        regs.eax = RDCHAPI_GET_SNAPSHOT;
        rdch_put32(buffer, 0);
        call_hid_api(WINCORE_DDB[DDB_V86_API], VMH, &regs);
        check((regs.eflags & 1) && regs.eax == RDCH_UNKNOWN && !rdch_get32(buffer),
              "snapshot V86: rejects a span one byte past A0000h");
        regs.eax = RDCHAPI_GET_SNAPSHOT;
        regs.ecx = 0x1000;
        regs.edx = 0xffff;
        call_hid_api(WINCORE_DDB[DDB_V86_API], VMH, &regs);
        check((regs.eflags & 1) && regs.eax == RDCH_UNKNOWN,
              "snapshot V86: rejects a span crossing the segment boundary");
        fakevm.high = previous;

        regs.eax = RDCHAPI_GET_SNAPSHOT;
        regs.ecx = 0x1237;
        regs.edx = 0;
        regs.esi = RDCH_SN_SIZE;
        diag_pm_base = 0xc0000000UL - RDCH_SN_SIZE + 1;
        call_hid_api(WINCORE_DDB[DDB_PM_API], VMH, &regs);
        check((regs.eflags & 1) && regs.eax == RDCH_UNKNOWN,
              "snapshot PM: rejects mapping that crosses the user address ceiling");
        regs.eax = RDCHAPI_GET_SNAPSHOT;
        regs.ecx = 0x4327;
        call_hid_api(WINCORE_DDB[DDB_PM_API], VMH, &regs);
        check((regs.eflags & 1) && regs.eax == RDCH_UNKNOWN,
              "snapshot PM: rejects an invalid selector span");
    }

    dio.code = RDCHCTL_SET_LEVEL;
    dio.in_size = 3;
    check(hid_test_dioc(&dio) == ERROR_INSUFFICIENT_BUFFER &&
          !level_writes, "diag DIOC: Set level rejects a short input");
    dio.in_size = 4;
    word = 3;
    check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER &&
          !level_writes, "diag DIOC: Set level refuses 3 without writing");
    dio.in = buffer;
    for (j = 0; j < 2; ++j) {
        rdch_put32(buffer, 2);
        dio.in_size = 4 + j;
        check(!hid_test_dioc(&dio) &&
              level_writes == j + 1 && hid_test_level == 2 && hid_log_head()->level == 2,
              "diag DIOC: Set level changes the live and registry value");
    }
    for (mode = 0; mode < 2; ++mode) {
        rdch_put32(buffer, 0);
        bytes = hid_test_api(RDCHAPI_SET_LEVEL, 3, mode, buffer, &carry);
        check(carry && bytes == 4, "diag PM/V86: Set level rejects a short input");
        rdch_put32(buffer, 3);
        bytes = hid_test_api(RDCHAPI_SET_LEVEL, 4, mode, buffer, &carry);
        check(carry && bytes == RDCH_UNKNOWN, "diag PM/V86: Set level refuses 3");
        for (j = 0; j < 2; ++j) {
            rdch_put32(buffer, 2);
            bytes = hid_test_api(RDCHAPI_SET_LEVEL, 4 + j, mode, buffer, &carry);
            check(!carry && !bytes && hid_test_level == 2 && hid_log_head()->level == 2,
                  "diag PM/V86: Set level changes the live and registry value");
        }
    }
    check(level_writes == 6, "diag registry: only valid Set level operations wrote");
    for (j = 0; j < 20; ++j) {
        packet[1] = (u8)j;
        hid_diag_report(HID_PS2_DIAG, packet, sizeof(packet));
    }
    rdch_put32(buffer, 0);
    bytes = hid_test_api(RDCHAPI_GET_SNAPSHOT, sizeof(buffer), 1, buffer, &carry);
    check(!carry && rdch_snapshot_read(&snapshot, buffer, bytes, &needed) == RDCH_READ_OK &&
          snapshot.level == 2, "diag snapshot: level 2 answer decodes");
    offset = RDCH_SN_SIZE;
    packets = 0;
    while (offset < bytes && rdch_snapshot_next(&block, buffer, bytes, &offset) == RDCH_READ_OK) {
        if (block.type != RDCH_SN_PS2_PACKETS) continue;
        ++packets;
        check(block.length == 64 && block.data[0] == 3 && block.data[2] == 4 &&
              block.data[62] == 19, "diag snapshot: last 16 pointing packets in order");
    }
    check(packets == 1, "diag snapshot: level 2 includes the packet block");
    rdch_put32(buffer, 1);
    hid_test_api(RDCHAPI_SET_LEVEL, 4, 0, buffer, &carry);
    rdch_put32(buffer, 2);
    hid_test_api(RDCHAPI_SET_LEVEL, 4, 0, buffer, &carry);
    check(!hid_snapshots[0].report_count,
          "diag snapshot: leaving level 2 discards the captured history");

    {
        struct rdch_evidence i2c = {0};
        i2c.function = RDCH_FN_I2CHID;
        i2c.state = RDCH_STATE_SERVED;
        i2c.protocol = RDCH_PROTOCOL_I2C_MOUSE;
        word = hid_diag_i2c_device(&i2c);
        dio.code = RDCHCTL_GET_SNAPSHOT;
        dio.in = &word;
        dio.in_size = sizeof(word);
        dio.out_size = sizeof(buffer);
        memset(buffer, 0xcc, sizeof(buffer));
        snapshot_dioc_returned = &returned;
        snapshot_dioc_seen = snapshot_dioc_store_at_release = 0;
        diag_after_unlock = snapshot_dioc_release;
        check(hid_test_dioc(&dio) == 0 &&
              snapshot_has(buffer, returned, word, RDCH_SN_IDENTITY),
              "diag snapshot: I2C DIOC returns a valid identity");
        diag_after_unlock = NULL;
        check(snapshot_dioc_seen && snapshot_dioc_store_at_release,
              "snapshot DIOC stores the caller byte count before releasing admission");
        for (mode = 0; mode < 2; ++mode) {
            rdch_put32(buffer, word);
            bytes = hid_test_api(RDCHAPI_GET_SNAPSHOT, sizeof(buffer), mode, buffer, &carry);
            check(!carry && snapshot_has(buffer, bytes, word, RDCH_SN_IDENTITY),
                  "diag snapshot: I2C identity through PM/V86");
        }
        word = RDCH_SN_SCOPE_DRIVER;
        dio.out_size = RDCH_SN_SIZE;
        check(hid_test_dioc(&dio) == 0 && returned == RDCH_SN_SIZE &&
              rdch_get32(buffer + 8) > returned,
              "diag snapshot: driver scope returns its retry size");
        dio.out_size = RDCH_SN_MAX;
        check(hid_test_dioc(&dio) == 0 &&
              snapshot_has(buffer, returned, word, RDCH_SN_DRIVER) &&
              snapshot_has(buffer, returned, word, RDCH_SN_PLATFORM),
              "diag snapshot: driver scope returns driver and pairing blocks");
        {
            const u8 *driver = snapshot_find(buffer, returned, word, RDCH_SN_DRIVER, &needed);
            check(driver && rdch_get32(driver + RDCH_SN_DRV_BUILD) == RDCH_BUILD_ID,
                  "snapshot driver: reports the running image build ID");
        }
        for (mode = 0; mode < 2; ++mode) {
            rdch_put32(buffer, word);
            bytes = hid_test_api(RDCHAPI_GET_SNAPSHOT, RDCH_SN_MAX, mode, buffer, &carry);
            check(!carry && snapshot_has(buffer, bytes, word, RDCH_SN_DRIVER) &&
                  rdch_get32(buffer + 20) == 0,
                  "diag snapshot: PM/V86 driver scope has function zero");
        }
        --word;
        check(hid_test_dioc(&dio) == ERROR_INVALID_PARAMETER && returned == 0,
              "diag snapshot: the other unsigned high index is invalid");
    }
}

static unsigned snapshot_reprobe_unlocks;

static void snapshot_reprobe(void)
{
    if (!hid_snap_in_progress || !snapshot_caller) return;
    if (--snapshot_reprobe_unlocks) return;
    diag_after_unlock = NULL;
    hid_diag_probe(HID_PS2_DIAG)->protocol = RDCH_PROTOCOL_ELAN;
    hid_diag_publish(HID_PS2_DIAG, RDCH_STATE_SERVED);
}

static void test_snapshot_reprobe(void)
{
    static u8 answer[RDCH_SN_MAX];
    u32 bytes;
    hid_test_clear_diag();
    hid_diag_begin(HID_PS2_DIAG, RDCH_UNKNOWN);
    hid_diag_probe(HID_PS2_DIAG)->protocol = RDCH_PROTOCOL_SYNAPTICS;
    hid_diag_publish(HID_PS2_DIAG, RDCH_STATE_SERVED);
    snapshot_caller = answer;
    snapshot_reprobe_unlocks = 2;
    diag_after_unlock = snapshot_reprobe;
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    diag_after_unlock = NULL;
    snapshot_caller = NULL;
    check(!snapshot_reprobe_unlocks && snapshot_has(answer, bytes, 0, RDCH_SN_BINDING) &&
          !snapshot_has(answer, bytes, 0, RDCH_SN_PS2_8042),
          "snapshot reprobe: old evidence cannot acquire the new publication's capture");
    hid_test_clear_diag();
}

static void test_snapshot_inventory_reconcile(void)
{
    static struct acpi_hidi2c a;
    unsigned order;

    hid_test_clear_diag();
    strcpy(a.seg, "TPD1");
    for (order = 0; order < 2; ++order) {
        struct hid_snap_inventory_row row;
        hid_snap_row_count = 0;
        hid_snap_row(RDCH_SN_INV_I2C, 0xfb, 0, 0x15, 1, 0, 0, &a, NULL, NULL, "I2C0", 0);
        hid_snap_row(RDCH_SN_INV_I2C, I2C_OWN_UNKNOWN, 0, 0x15, 1, 0, 0, &a, NULL, NULL, "I2C0", 0);
        if (order) {
            row = hid_snap_rows[0];
            hid_snap_rows[0] = hid_snap_rows[1];
            hid_snap_rows[1] = row;
        }
        /* A resolved update removes an earlier unresolved row and preserves later rows. */
        hid_snap_row(RDCH_SN_INV_I2C, 0xfb, 0, 0x16, 1, 0, 0, &a, NULL, NULL, "I2C0", 0);
        hid_snap_row(RDCH_SN_INV_I2C, 0xfb, 0, 0x15, 1, RDCH_SN_INV_TAKEN,
                     0, &a, NULL, NULL, "I2C0", 0);
        check(hid_snap_row_count == 2 &&
              rdch_get32(hid_snap_rows[0].entry + RDCH_SN_INV_ENTRY_OUTCOME) == RDCH_SN_INV_TAKEN &&
              rdch_get16(hid_snap_rows[1].entry + RDCH_SN_INV_ENTRY_ADDRESS) == 0x16,
              "inventory reconciliation keeps both resolved rows in order");
    }
    hid_test_clear_diag();
}

static void test_snapshot_binding_bounds(void)
{
    static struct rdch_hid hid;
    static const u8 desc[] = {
        0x05, 0x01, 0x09, 0x02, 0xa1, 0x01,
        0x19, 0x30, 0x29, 0x31, 0x75, 8, 0x95, 1, 0x81, 2, 0xc0
    };
    u8 binding[RDCH_SN_BINDING_SIZE] = {0};

    struct rdch_snapshot_block descriptor, selected;
    u8 raw[RDCH_SN_DESC_DATA + sizeof(desc)] = {0};
    u32 id;

    rdch_put32(raw + RDCH_SN_DESC_DECLARED, sizeof(desc));
    memcpy(raw + RDCH_SN_DESC_DATA, desc, sizeof(desc));
    rdch_put32(binding + RDCH_SN_BIND_PAGE, 1);
    rdch_put32(binding + RDCH_SN_BIND_USAGE, 2);
    hid_snap_block(&descriptor, RDCH_SN_REPORT_DESC, raw, sizeof(raw));
    hid_snap_block(&selected, RDCH_SN_BINDING, binding, sizeof(binding));
    check(rdch_hid_capture_length(&hid, &descriptor, &selected, &id) == 1,
          "snapshot binding fixture describes one byte");
    rdch_hid_binding_fields(&hid, desc, sizeof(desc), binding);
    check(rdch_get16(binding + RDCH_SN_BIND_FIELDS + 3 * RDCH_SN_BIND_FIELD_SIZE +
                     RDCH_SN_BIND_FIELD_BITS) == 8 &&
          !rdch_get16(binding + RDCH_SN_BIND_FIELDS + 4 * RDCH_SN_BIND_FIELD_SIZE +
                      RDCH_SN_BIND_FIELD_BITS),
          "snapshot binding ignores a usage beyond the declared report count");
}

static void test_snapshot_inventory(void)
{
    static u8 buffer[RDCH_SN_MAX];
    struct rdch_evidence *smbus;
    const u8 *p;
    u32 bytes, length;
    unsigned i, kinds = 0;

    hid_test_clear_diag();
    hid_snap_ps2_acpi("LEN2068");
    hid_snap_smb_inventory(RDCH_SN_INV_SMB_CONTROLLER, 0xfb, 0x51a38086UL,
                           0xffffU, RDCH_SN_INV_TAKEN, 0, NULL);
    hid_snap_smb_inventory(RDCH_SN_INV_SMB_ADDRESS, 0xfb, 0x51a38086UL,
                           0x2c, RDCH_SN_INV_RMI4, 0, NULL);
    hid_snap_smb_inventory(RDCH_SN_INV_PASSTHROUGH, 0xfb, 0x51a38086UL,
                           0x2c, RDCH_SN_INV_NOT_TAKEN, RDCH_REASON_SMBUS_F03_NOT_OPEN, NULL);
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, buffer, sizeof(buffer));
    p = snapshot_find(buffer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_INVENTORY, &length);
    if (p && rdch_get32(p) == 4) {
        p += RDCH_SN_INV_ENTRIES;
        for (i = 0; i < 4; ++i, p += RDCH_SN_INVENTORY_ENTRY) {
            u32 kind = rdch_get32(p + RDCH_SN_INV_ENTRY_KIND);
            u32 outcome = rdch_get32(p + RDCH_SN_INV_ENTRY_OUTCOME);
            if (kind == RDCH_SN_INV_ACPI &&
                !strcmp((const char *)p + RDCH_SN_INV_ENTRY_HID, "LEN2068")) kinds |= 1;
            if (kind == RDCH_SN_INV_SMB_CONTROLLER && outcome == RDCH_SN_INV_TAKEN &&
                rdch_get32(p + RDCH_SN_INV_ENTRY_PCI_LOCATION) == 0xfb) kinds |= 2;
            if (kind == RDCH_SN_INV_SMB_ADDRESS && outcome == RDCH_SN_INV_RMI4 &&
                rdch_get16(p + RDCH_SN_INV_ENTRY_ADDRESS) == 0x2c) kinds |= 4;
            if (kind == RDCH_SN_INV_PASSTHROUGH && outcome == RDCH_SN_INV_NOT_TAKEN &&
                rdch_get32(p + RDCH_SN_INV_ENTRY_REASON) == RDCH_REASON_SMBUS_F03_NOT_OPEN &&
                !rdch_get16(p + RDCH_SN_INV_ENTRY_IDENTITY)) kinds |= 8;
        }
    }
    check(kinds == 15, "diag snapshot: LEN2068, SMBus controller, RMI4 at 2Ch and passive F03 presence");
    hid_diag_begin(HID_SMB_DIAG, RDCH_UNKNOWN);
    smbus = hid_diag_probe(HID_SMB_DIAG);
    smbus->protocol = RDCH_PROTOCOL_RMI4_SMBUS;
    smbus->bus_addr = 0x2c;
    smbus->pci_loc = 0xfb;
    hid_diag_publish(HID_SMB_DIAG, RDCH_STATE_SERVED);
    bytes = hid_snapshot_answer(0, buffer, sizeof(buffer));
    p = snapshot_find(buffer, bytes, 0, RDCH_SN_IDENTITY, &length);
    check(p && rdch_get16(p + RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_SMB_ADDRESS) == 0x2c &&
          rdch_get32(p + RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_SMB_PCI) == 0xfb &&
          snapshot_has(buffer, bytes, 0, RDCH_SN_BINDING) &&
          snapshot_has(buffer, bytes, 0, RDCH_SN_SMB_RMI),
          "diag snapshot: SMBus identity, binding and RMI4 query blocks validate");
    hid_test_clear_diag();
}

static void test_hid_report_log(void)
{
    static const u8 packet[] = { 8, 0xab, 2 };
    static const char ps2_line[] = "ps2: report 3 bytes: 08 ab 02\n";
    static const char smb_line[] = "smb: report 3 bytes: 08 ab 02\n";
    static const char long_line[] =
        "smb: report 40 bytes:"
        " ab ab ab ab ab ab ab ab ab ab ab ab ab ab ab ab"
        " ab ab ab ab ab ab ab ab ab ab ab ab ab ab ab ab ...\n";
    const struct rdch_log_head *head = hid_log_head();
    u8 long_packet[40], queued[3] = { 8, 0xab, 0 };
    unsigned before, i;
    char line[48];
    int ordered;

    hid_test_clear_diag();
    hid_diag_begin(HID_SMB_DIAG, RDCH_UNKNOWN);
    hid_diag_probe(HID_PS2_DIAG)->protocol = RDCH_PROTOCOL_PS2;
    hid_diag_publish(HID_PS2_DIAG, RDCH_STATE_SERVED);
    hid_log_init(RDCH_LEVEL_NORMAL);
    hid_diag_set_ready();
    before = head->bytes;
    hid_diag_report(HID_PS2_DIAG, packet, sizeof(packet));
    thk_hid_diag();
    check(head->bytes == before, "diag log: level 1 omits pointing reports");

    hid_log_set_level(RDCH_LEVEL_DIAG);
    mock_context = 1;
    hid_diag_report(HID_PS2_DIAG, packet, sizeof(packet));
    mock_context = 0;
    hid_diag_report(HID_SMB_DIAG, packet, sizeof(packet));
    check(hid_diag_pending() && diag_events == 1 && head->bytes == before,
          "diag log: report logging is deferred to one event");
    {
        u16 previous_port = com_port;
        int previous_serial = hid_log_serial_enabled();
        com_port = 0x3F8;
        hid_log_set_serial(1);
        mock_serial_bytes = mock_serial_masked = 0;
        mock_serial_watch = 1;
        thk_hid_diag();
        mock_serial_watch = 0;
        check(mock_serial_bytes == sizeof(ps2_line) + sizeof(smb_line) &&
              !mock_serial_masked, "diag log: COM1 output runs with interrupts enabled");
        hid_log_set_serial(previous_serial);
        com_port = previous_port;
    }
    check(head->bytes == before + sizeof(ps2_line) - 1 + sizeof(smb_line) - 1 &&
          !memcmp(head->text + before, ps2_line, sizeof(ps2_line) - 1) &&
          !memcmp(head->text + before + sizeof(ps2_line) - 1, smb_line, sizeof(smb_line) - 1),
          "diag log: level 2 prints exactly one line for each pointing report");
    before = head->bytes;
    memset(long_packet, 0xab, sizeof(long_packet));
    hid_diag_report(HID_SMB_DIAG, long_packet, sizeof(long_packet));
    thk_hid_diag();
    check(head->bytes == before + sizeof(long_line) - 1 &&
          !memcmp(head->text + before, long_line, sizeof(long_line) - 1),
          "diag log: long reports keep the original length and at most 32 bytes");

    before = head->bytes;
    hid_diag_report(HID_PS2_DIAG, packet, sizeof(packet));
    check(hid_save_level(RDCH_LEVEL_NORMAL) && hid_save_level(RDCH_LEVEL_DIAG),
          "diag log: lower and restore the live level");
    thk_hid_diag();
    check(head->bytes == before && !hid_diag_pending(),
          "diag log: leaving level 2 discards reports waiting for the event");
    hid_log_init(RDCH_LEVEL_DIAG);
    before = head->bytes;
    for (i = 0; i < 17; ++i) {
        queued[2] = (u8)i;
        hid_diag_report(HID_PS2_DIAG, queued, sizeof(queued));
    }
    thk_hid_diag();
    ordered = head->bytes == before + 16 * (sizeof(ps2_line) - 1);
    for (i = 1; ordered && i <= 16; ++i) {
        sprintf(line, "ps2: report 3 bytes: 08 ab %02x\n", i);
        ordered = !memcmp(head->text + before, line, sizeof(ps2_line) - 1);
        before += sizeof(ps2_line) - 1;
    }
    check(ordered && !hid_diag_pending(),
          "diag log: overflow drops the oldest of 17 reports");

    before = head->bytes;
    hid_diag_report(HID_PS2_DIAG, packet, sizeof(packet));
    hid_diag_shutdown();
    ordered = !diag_events && !hid_diag_pending() && !hid_report_count;
    hid_diag_report(HID_PS2_DIAG, packet, sizeof(packet));
    thk_hid_diag();
    check(ordered && head->bytes == before && !diag_events && !hid_diag_pending(),
          "diag log: shutdown clears pending reports and cancels the event");
    hid_log_init(RDCH_LEVEL_NORMAL);
}

static void test_hid_ring(void)
{
    static char ring[RDCH_VXD_RING_SIZE];
    static const char ordered[] = "first\nwinlib: bad free\nlast\n";
    static const char serial[] = "first\r\nwinlib: bad free\r\nlast\r\n";
    char line[129];
    u32 n, before, i;
    const u32 lines = sizeof(ring) / (sizeof(line) - 1) + 2;
    u16 previous_port = com_port;

    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_NORMAL);
    hid_diag_set_ready();
    com_port = 0x3F8;
    hid_log_set_serial(1);
    mock_serial_watch = 1;
    mock_serial_bytes = mock_serial_masked = 0;
    before = log_printf_calls;
    hid_log_emit("first\n", 6);
    kprintf("winlib: bad free\n");
    hid_log_emit("last\n", 5);
    check(log_printf_calls == before,
          "log ring: hid_log_emit never calls kprintf or formats under the lock");
    hid_log_copy(ring, sizeof(ring), &n);
    check(n == sizeof(ordered) - 1 && !memcmp(ring, ordered, n),
          "log ring: winlib line stays between the RDCHID lines");
    thk_hid_diag();
    check(mock_serial_bytes == sizeof(serial) - 1 && !mock_serial_masked &&
          !memcmp(mock_serial_output, serial, sizeof(serial) - 1),
          "log ring: absorbed winlib line goes through the serial queue");

    /* Record 0006, 3.2: winlib's own lines have no level. */
    hid_log_set_serial(0);
    hid_diag_shutdown();
    hid_log_init(RDCH_LEVEL_OFF);
    log_init();
    hid_log_copy(ring, sizeof(ring), &i);
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: filtered\n"));
    kprintf("winlib: bad free\n");
    hid_log_copy(ring, sizeof(ring), &n);
    check(n == i + 17 && !memcmp(ring + i, "winlib: bad free\n", 17),
          "log ring: level 0 keeps winlib's own line and no RDCHID line");

    mock_serial_watch = 0;
    hid_log_set_serial(0);
    hid_diag_shutdown();
    hid_log_init(RDCH_LEVEL_NORMAL);
    log_init();
    for (i = 0; i < lines; ++i) {
        memset(line, 'A' + i % 26, sizeof(line) - 1);
        line[sizeof(line) - 1] = 0;
        hid_log_emit(line, sizeof(line) - 1);
    }
    hid_log_copy(ring, sizeof(ring), &n);
    check(n == sizeof(ring) && ring[0] == 'C' && ring[128] == 'D' &&
          ring[sizeof(ring) - 1] == 'A' + (lines - 1) % 26,
          "log ring: wrap retains the newest bytes in order");
    hid_log_copy(ring, 129, &n);
    check(n == 129 && ring[0] == 'A' + (lines - 2) % 26 &&
          ring[1] == 'A' + (lines - 1) % 26 && ring[128] == ring[1],
          "log ring: short copy returns the newest bytes oldest first");
    com_port = previous_port;
}

static void test_hid_i2c_report_privacy(void)
{
    static const u8 packet[] = { 1, 0, 0x12, 0x24, 0x1e, 0, 0, 0 };
    char ring[128];
    u32 bytes;
    u16 previous_port = com_port;
    int previous_serial = hid_log_serial_enabled();

    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_DIAG);
    hid_diag_set_ready();
    com_port = 0x3F8;
    hid_log_set_serial(1);
    mock_serial_bytes = 0;
    mock_serial_watch = 1;
    hid_diag_report(HID_I2C_DIAG, packet, sizeof(packet));
    thk_hid_diag();
    hid_log_copy(ring, sizeof(ring), &bytes);
    check(bytes == 0, "I2C report privacy: ring has no per-report line");
    check(mock_serial_bytes == 0, "I2C report privacy: serial copy has no per-report line");
    mock_serial_watch = 0;
    hid_log_set_serial(previous_serial);
    com_port = previous_port;
    hid_diag_shutdown();
}

static void test_hid_serial_log(void)
{
    static const char notice[] = "serial log: dropped 2 lines\r\n";
    static const char timer_line[] = "ps2: timer\r\n";
    char line[200];
    u16 previous_port = com_port;
    int previous_serial = hid_log_serial_enabled();
    u32 f;
    unsigned i;

    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_NORMAL);
    hid_diag_set_ready();
    com_port = 0x3F8;
    hid_log_set_serial(1);
    mock_serial_bytes = mock_serial_masked = mock_serial_polls = 0;
    mock_serial_watch = 1;

    f = irq_save();
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2: timer\n"));
    irq_restore(f);
    check(!mock_serial_bytes && !mock_serial_polls && hid_diag_pending() && diag_events == 1,
          "serial log: masked caller queues without touching COM1");
    thk_hid_diag();
    check(mock_serial_bytes == sizeof(timer_line) - 1 && mock_serial_polls == mock_serial_bytes &&
          !mock_serial_masked && !memcmp(mock_serial_output, timer_line, sizeof(timer_line) - 1),
          "serial log: diagnostics event sends the caller's line with interrupts enabled");

    memset(line, 'x', sizeof(line) - 1);
    line[sizeof(line) - 1] = 0;
    mock_serial_bytes = mock_serial_masked = mock_serial_polls = 0;
    f = irq_save();
    for (i = 0; i < 12; ++i) hid_log_emit(line, sizeof(line) - 1);
    irq_restore(f);
    check(!mock_serial_bytes && !mock_serial_polls,
          "serial log: queue overflow cannot touch COM1 from the masked caller");
    thk_hid_diag();
    thk_hid_diag();
    check(mock_serial_bytes == 10 * (sizeof(line) - 1) + sizeof(notice) - 1 &&
          mock_serial_polls == mock_serial_bytes && !mock_serial_masked && !hid_diag_pending() &&
          !memcmp(mock_serial_output + 10 * (sizeof(line) - 1), notice, sizeof(notice) - 1),
          "serial log: overflow reports two dropped lines once");
    mock_serial_watch = 0;
    hid_log_set_serial(previous_serial);
    com_port = previous_port;
    hid_diag_shutdown();
}

static unsigned hid_test_reason(unsigned function, rdch_u32 *detail)
{
    unsigned i;
    for (i = 0; i < RDCH_RF_SLOTS; i++) {
        const rdch_u8 *raw = hid_refusal_slots.record[i];
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_get32(raw + RDCH_RF_FUNCTION) == function) {
            *detail = rdch_get32(raw + RDCH_RF_DETAIL);
            return rdch_get32(raw + RDCH_RF_REASON);
        }
    }
    return 0;
}

static void test_hid_bus_refusal(void)
{
    struct hid_coexist_facts facts = {0};
    struct hid_refusal refusal;
    struct rdch_refusal record;
    unsigned slot, i;
    int found = 0;

    hid_test_clear_diag();
    facts.plat_present = facts.plat_valid = 1;
    facts.version = HID_PLAT_INTREE_I2C_MIN_VERSION;
    facts.caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    refusal = hid_coexist_bus_header(I2C_IF_VERSION + 1, sizeof(struct i2c_bus_if),
                                    I2C_IF_VERSION, sizeof(struct i2c_bus_if));
    hid_record_coexist_refusal(HID_I2C, &refusal, &facts);
    for (slot = 0; slot < RDCH_RF_SLOTS; slot++) {
        if (!(hid_refusal_slots.present & (1U << slot)) ||
            rdch_refusal_read(&record, hid_refusal_slots.record[slot],
                              RDCH_RF_SIZE) != RDCH_READ_OK ||
            record.reason != RDCH_REASON_PLATFORM_TOO_OLD) continue;
        for (i = 0; i < record.value_count; i++)
            if (record.values[i].code == RDCH_VALUE_I2C_IF_VERSION &&
                record.values[i].value == I2C_IF_VERSION + 1) found = 1;
    }
    check(found, "coexistence: reason 11 records the bus interface version in VALUES");
}

static unsigned kbc_aux_delivered;
static u8 kbc_aux_last, kbc_first_replay, kbc_second_replay;
static int kbc_replayed;

static void kbc_test_stray(u8 byte)
{
    ++kbc_aux_delivered;
    kbc_aux_last = byte;
}

static void kbc_test_replay(const u8 *bytes, int count)
{
    if (!kbc_replayed && count) {
        kbc_first_replay = bytes[0];
        kbc_second_replay = count > 1 ? bytes[1] : 0;
    }
    kbc_replayed += count;
}

static void test_hid_kbc_reply(void)
{
    u8 saved = 0;
    int result;
    void (*previous_stray)(u8) = kbc_stray;
    void (*previous_sink)(const u8 *, int) = kbc_kbd_sink;

    hid_test_clear_diag();
    kbc_kbd_sink = kbc_test_replay;
    kbc_partial = 1;
    kbc_late_key = 0x1E;
    kbc_failure = 6;
    kbc_ccb = 0x32;
    kbc_request = kbc_ccb_writes = kbc_busy_reads = 0;
    result = real_kbc_begin(&saved);
    check(result == 0 && saved == 0x32 && kbc_ccb_writes == 1 && kbc_request == 2,
          "8042: a late keyboard byte precedes matching replies on two requests");
    check(hid_bus(HID_PS2_DIAG)->setup.regs[0] == RDCH_UNKNOWN,
          "8042: controller setup keeps its command byte out of evidence");
    check(kbd_nsave == 2 && kbd_save[0] == 0x9e && kbd_save[1] == 0x1e,
          "8042: the late keyboard byte joins the keyboard queue");
    if (!result) real_kbc_end(saved, 0);

    kbc_ccb = 0x32;
    kbc_request = 0;
    kbc_late_key = 0x12;
    kbc_second_key = 0x24;
    kbc_reply_wait = 10;
    result = real_kbc_begin(&saved);
    check(result == 0 && saved == 0x32 &&
          kbd_nsave == 3 && kbd_save[1] == 0x12 && kbd_save[2] == 0x24,
          "8042: two closely spaced bytes after 20h are replayed before the real reply");
    if (!result) real_kbc_end(saved, 0);

    kbc_ccb = 0x32;
    kbc_request = 0;
    kbc_second_key = kbc_reply_wait = 0;
    kbc_interleave_aux = 1;
    kbc_stray = kbc_test_stray;
    kbc_aux_delivered = kbc_aux_last = 0;
    result = real_kbc_begin(&saved);
    check(result == 0 && saved == 0x32 && kbc_request == 2 &&
          kbd_nsave == 2 && kbd_save[1] == 0x12,
          "8042: a plausible late key is queued before a quiet confirmation");
    check(kbc_aux_delivered == 1 && kbc_aux_last == 0xA5 && !mock_aux_status,
          "8042: aux output during confirmation reaches the stray handler once");
    if (!result) real_kbc_end(saved, 0);
    kbc_stray = previous_stray;
    kbc_interleave_aux = 0;

    kbc_request = kbc_ccb_writes = kbc_replayed = 0;
    kbc_ccb = 0x32;
    kbc_late_key = 0;
    kbc_confirmation_key = 0x1E;
    /* Fifty empty 50 us polls put the extra output inside the quiet window. */
    kbc_confirmation_delay = 50;
    saved = 0x55;
    result = real_kbc_begin(&saved);
    check(result == -2 && kbc_request == 2 && !kbc_confirmation_pending,
          "8042: extra output during the confirmation quiet window is ambiguous");
    check(saved == 0x55 && kbc_ccb == 0x32 && !kbc_ccb_writes &&
          kbc_enabled && !kbc_command_active() && kbc_replayed == 2 &&
          kbc_first_replay == 0x9E && kbc_second_replay == 0x1E,
          "8042: ambiguity restores both proven keyboard bytes in wire order");
    if (!result) real_kbc_end(saved, 0);
    kbc_confirmation_key = kbc_confirmation_pending = kbc_confirmation_delay = 0;

    kbc_request = kbc_ccb_writes = 0;
    kbc_ccb = 0x88;
    result = real_kbc_begin(&saved);
    check(result == -2 && kbc_request == 2 && !kbc_ccb_writes && kbc_enabled &&
          hid_bus(HID_PS2_DIAG)->setup.regs[0] == RDCH_UNKNOWN,
          "8042: matching replies with reserved bits set leave the command byte unknown");
    if (!result) real_kbc_end(saved, 0);
    kbc_request = kbc_ccb_writes = kbc_replayed = 0;
    kbc_failure = 1;
    result = real_kbc_begin(&saved);
    check(result == -1 && kbc_request == 2 && !kbc_ccb_writes &&
          kbc_enabled && !kbc_command_active(),
          "8042: two requests without a reply return timeout and reopen the keyboard");
    if (!result) real_kbc_end(saved, 0);

    kbc_kbd_sink = previous_sink;
    kbc_partial = 0;
    keyq_head = keyq_tail = ev_pending = 0;
}

static void test_hid_hold_text(void)
{
    static const struct {
        u32 version, caps;
        const char *text;
    } cases[] = {
        { 0x122, PLAT_CAP_VALID | PLAT_CAP_BUS | PLAT_CAP_INPUT,
          "the platform's input driver is active" },
        { 0x122, PLAT_CAP_VALID, "the platform does not offer its I2C interface" },
        { 0x121, PLAT_CAP_VALID | PLAT_CAP_BUS,
          "the platform is too old to say if it runs its own I2C client" },
        { 0x122, PLAT_CAP_VALID | PLAT_CAP_BUS | PLAT_CAP_INTREE_I2C,
          "the platform still runs its own I2C client" }
    };
    struct hid_coexist_facts facts = {0};
    struct hid_refusal refusals[HID_FUNCTIONS];
    struct rdch_refusal record;
    unsigned i, slot, previous;

    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_NORMAL);
    facts.plat_present = facts.plat_valid = 1;
    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        facts.version = cases[i].version;
        facts.caps = cases[i].caps;
        hid_coexist_decide(&facts, refusals);
        previous = hid_log_head()->bytes;
        hid_record_coexist_refusal(HID_I2C, &refusals[HID_I2C], &facts);
        check(refusals[HID_I2C].line &&
              hid_log_head()->bytes - previous == strlen(refusals[HID_I2C].line) &&
              !memcmp(hid_log_head()->text + previous, refusals[HID_I2C].line,
                      hid_log_head()->bytes - previous),
              "coexistence: a changed I2C hold logs its cause");
        for (slot = 0; slot < RDCH_RF_SLOTS; slot++)
            if ((hid_refusal_slots.present & (1U << slot)) &&
                rdch_refusal_read(&record, hid_refusal_slots.record[slot], RDCH_RF_SIZE) == RDCH_READ_OK &&
                record.id.function == RDCH_FN_I2CHID) break;
        check(slot < RDCH_RF_SLOTS && record.reason == RDCH_REASON_PLATFORM_INPUT_ACTIVE &&
              !strcmp(record.text, cases[i].text),
              "coexistence: stored I2C refusal text matches the hold cause");
    }
}

static void hid_test_gate(unsigned refused, const char *what)
{
    check(hid_coexist_refresh() && hid_refused == refused, what);
}

static void test_hid_coexistence(void)
{
    const unsigned all = (1U << HID_FUNCTIONS) - 1;
    const unsigned ps2 = 1U << HID_PS2, smb = 1U << HID_SMBUS;
    const unsigned pad = 1U << HID_TOUCHPAD, i2c = 1U << HID_I2C;
    const struct rdch_log_head *head = hid_log_head();
    struct pnode *p;
    rdch_u32 detail = 0, logged;
    unsigned calls, lookups;
    int kbc;

    check(!vxd_control(0x1B, VMH, 0, 0, 0), "coexistence: reload RDCHID after unload");
    hid_cancel_arrival();
    mock_plat_ddb = 0;
    hid_test_gate(i2c, "coexistence: absent PLAT leaves non-I2C routes open");
    check(hid_test_reason(RDCH_FN_I2CHID, &detail) == 10 && !detail,
          "coexistence: absence is recorded in memory");
    check(pnp_findstr(head->text, "i2c: the platform's I2C driver is not running\n") != NULL,
          "coexistence: absence is in the log head");

    calls = hid_test_calls;
    mock_plat_ddb = (u32)hid_test_plat;
    memcpy(&hid_test_plat[DDB_NAME], "OTHER   ", 8);
    hid_test_gate(all, "coexistence: wrong PLAT DDB name is treated as old");
    memcpy(&hid_test_plat[DDB_NAME], "PLAT    ", 8);
    hid_test_plat[DDB_SERVICE_COUNT] = 1;
    hid_test_gate(all, "coexistence: PLAT DDB lacks the split service count");
    hid_test_plat[DDB_SERVICE_COUNT] = 2;
    hid_test_plat[DDB_SERVICES] = 0;
    hid_test_gate(all, "coexistence: PLAT DDB lacks a service pointer");
    hid_test_plat[DDB_SERVICES] = (u32)hid_test_table;
    hid_test_table[1] = 0;
    hid_test_gate(all, "coexistence: null bus entry blocks version service");
    check(hid_test_calls == calls, "coexistence: no service called on malformed PLAT DDBs");
    hid_test_table[1] = (u32)hid_test_bus_service;

    hid_test_version = 0x120;
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    hid_test_gate(all, "coexistence: ignores caps below version 0121h");
    hid_test_version = 0x121;
    hid_test_caps = PLAT_CAP_BUS;
    hid_test_gate(all, "coexistence: ignores caps with no marker");
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_INPUT | PLAT_CAP_BUS;
    check(hid_test_reason(RDCH_FN_TOUCHPAD, &detail) == 3 && detail == RDCH_FN_TOUCHPAD,
          "coexistence: touch pad has its own refusal and detail");

    mock_boot_options = "/nops2";
    hid_test_gate(all, "coexistence: early profile alone lacks NOKBC");
    mock_boot_options = "/nops2 /nokbc";
    hid_test_gate(smb | pad | i2c, "coexistence: early profile grants PS/2");
    mock_boot_options = "/nops2 /nokbc /nosmb";
    hid_test_gate(pad | i2c, "coexistence: early profile grants SMBus");
    mock_boot_options = "/nops2 /nokbc /nosmb /notp";
    hid_test_gate(i2c, "coexistence: early profile grants the touch pad");
    check(hid_test_reason(RDCH_FN_I2CHID, &detail) == 3 && detail == RDCH_FN_I2CHID,
          "coexistence: active platform input holds I2C with function detail");

    mock_init_state = SYSSTATE_KERNEL32INITED;
    mock_system_root = "C:\\WINDOWS";
    strcpy(mock_sysini, "[PlatDrv]\nOptions=/NOPS2");
    n_sysini = strlen(mock_sysini);
    hid_test_gate(all, "coexistence: file NOPS2 alone cannot grant PS/2");
    strcpy(mock_sysini, "[PlatDrv]\nOptions=/NOKBC");
    n_sysini = strlen(mock_sysini);
    hid_test_gate(all, "coexistence: file NOKBC alone cannot grant PS/2");
    strcpy(mock_sysini, "[boot]\nOptions=/NOTP\n[PlatDrv]\n Options = /nops2, /nokbc");
    n_sysini = strlen(mock_sysini);
    hid_test_gate(smb | pad | i2c, "coexistence: late read uses PLATDRV Options in the file");
    strlcat(mock_sysini, " /NOSMB", sizeof(mock_sysini));
    n_sysini = strlen(mock_sysini);
    hid_test_gate(pad | i2c, "coexistence: file NOSMB independently grants SMBus");
    strlcat(mock_sysini, " /NOTP", sizeof(mock_sysini));
    n_sysini = strlen(mock_sysini);
    hid_test_gate(i2c, "coexistence: file NOTP independently grants the touch pad");
    strcpy(mock_sysini, "[PlatDrv]\n Options = \t\"/D /NOPS2 /NOKBC /NOSMB /NOTP\" \t");
    n_sysini = strlen(mock_sysini);
    hid_test_gate(i2c, "coexistence: double-quoted file Options grants the touch pad");
    strcpy(mock_sysini, "[PlatDrv]\n Options = \t'/D /NOPS2 /NOKBC /NOSMB /NOTP' \t");
    n_sysini = strlen(mock_sysini);
    hid_test_gate(i2c, "coexistence: single-quoted file Options grants the touch pad");

    hid_test_dos_present = 1;
    fakevm.high = (u32)&hid_test_dos_cb - 0x2000;
    hid_test_dos_cb.magic = WIN_MAGIC;
    hid_test_dos_cb.size = sizeof(hid_test_dos_cb);
    hid_test_gate(all, "coexistence: DOS control block takes precedence over file switches");
    hid_test_dos_cb.opts2 = OPT2_NOPS2;
    hid_test_gate(all, "coexistence: DOS PS/2 requires both words");
    hid_test_dos_cb.opts2 = 0;
    hid_test_dos_cb.opts = OPT_NOKBC;
    hid_test_gate(all, "coexistence: DOS NOKBC alone cannot grant PS/2");
    hid_test_dos_cb.opts2 = OPT2_NOPS2;
    hid_test_gate(smb | pad | i2c, "coexistence: DOS grants PS/2");
    hid_test_dos_cb.opts2 |= OPT2_NOTP;
    hid_test_gate(smb | i2c, "coexistence: DOS grants touch pad independently");
    hid_test_dos_cb.opts2 |= OPT2_NOSMB;
    hid_test_gate(i2c, "coexistence: DOS grants SMBus independently");
    check(!mock_v86_nest, "coexistence: DOS query ends nested V86 execution");
    hid_test_dos_present = fakevm.high = 0;

    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    hid_test_gate(i2c, "coexistence: Step A without a defined I2C client bit holds I2C");
    hid_test_caps |= PLAT_CAP_INTREE_I2C;
    hid_test_gate(i2c, "coexistence: Step A with the proposed bit set holds I2C");
    mock_winusb = 1;
    memcpy(&hid_test_winusb[DDB_NAME], "WINUSB X", 8);
    hid_test_gate(i2c, "coexistence: wrong WINUSB name is ignored");
    memcpy(&hid_test_winusb[DDB_NAME], "WINUSB  ", 8);
    lookups = hid_test_plat_lookups;
    hid_test_gate(all, "coexistence: exact WINUSB name holds every function");
    check(hid_test_plat_lookups == lookups, "coexistence: WINUSB match short circuits PLAT");
    check(hid_test_reason(RDCH_FN_PS2, &detail) == 2 && !detail &&
          hid_test_reason(RDCH_FN_I2CHID, &detail) == 2 && !detail,
          "coexistence: WINUSB writes reason 2");
    mock_winusb = 0;

    /* The taken-back devnode is visible in CM even before it joins our table. */
    strcpy(mock_mouse_loader, "pLat.VxD");
    vxd_control(0x02, VMH, 0, 0, 0);
    check(hid_refused == (ps2 | i2c) && hid_test_reason(RDCH_FN_PS2, &detail) == 3 &&
          detail == RDCH_FN_PS2, "coexistence: Init_Complete records a PS/2 node taken back by PLAT");
    check(pnp_findstr(head->text, "vxd: the platform's driver took the PS/2 mouse back\n") == NULL,
          "coexistence: a different detail for the same reason does not repeat the log");
    logged = head->bytes;
    p = pnp_node_alloc();
    p->kind = PK_INPUT;
    p->dn = 1;
    strcpy(p->id, "ACPI\\PNP0F03");
    kbc = n_kbc_begin;
    calls = hid_test_calls;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE &&
          n_kbc_begin == kbc && hid_test_calls == calls + 1 && !p->started,
          "coexistence: devnode start rechecks and refusal leaves the 8042 alone");
    check(head->bytes == logged, "coexistence: repeated refusal logs once");
    strcpy(mock_mouse_loader, "RDCHID.VXD");
    calls = hid_test_calls;
    check(hid_coexist_refresh() && hid_refused == i2c && hid_test_calls == calls + 1,
          "coexistence: clearing the conflicting loader permits PS/2 again");

    mcb_sel = 1;
    mock_kbc_begin = 0;
    mock_smb_pad = 1;
    hid_test_caps |= PLAT_CAP_INPUT;
    strcpy(mock_sysini, "[PLATDRV]\nOptions=/NOPS2 /NOKBC /NOSMB");
    n_sysini = strlen(mock_sysini);
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS &&
          p->started && !(ps2_status() & 8) && !smbtp_active(),
          "coexistence: missing NOTP leaves the PS/2 pad in mouse mode");
    vxd_cmconfig(DDK_CONFIG_STOP, 0, p->dn, 0, 0);
    strcpy(mock_sysini, "[PLATDRV]\nOptions=/NOPS2 /NOKBC /NOTP");
    n_sysini = strlen(mock_sysini);
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS &&
          p->started && (ps2_status() & 8) && !smbtp_active(),
          "coexistence: missing NOSMB keeps a touch pad on PS/2");
    {
        WH_PS2_IDENTITY id;
        struct pnode *other = pnp_node_alloc();

        other->dn = 2;
        other->kind = PK_INPUT;
        strcpy(other->id, "ACPI\\FLT0101");
        memset(&id, 0, sizeof(id));
        check(wh_ps2_identity(WH_PS2_AUX_PORT, &id) == WH_OK && !strcmp(id.pnp[0], "PNP0F03") && !id.pnp[1][0],
              "PS/2 identity: a start asks about its own devnode");
        memset(other, 0, sizeof(*other));
    }
    strcpy(mock_mouse_loader, "PLAT.VXD");
    vxd_control(0x02, VMH, 0, 0, 0);
    check(!ps2_held() && !p->started, "coexistence: a new refusal releases an already held port");
    mcb_sel = 0;

    strcpy(mock_mouse_loader, "RDCHID.VXD");
    strcpy(mock_sysini, "[PLATDRV]\nOptions=/NOPS2 /NOKBC /NOSMB /NOTP");
    n_sysini = strlen(mock_sysini);
    vxd_control(0x01, VMH, 0, 0, 0);
    check(hid_coexist_refresh() && hid_coexist_allowed(HID_PS2) &&
          hid_coexist_allowed(HID_SMBUS) && hid_coexist_allowed(HID_TOUCHPAD),
          "coexistence: PLATDRV switches leave RDCHID routes on");
    hid_test_own_options = "/NOPS2 /NOKBC /NOSMB /NOTP /NOHIDI";
    vxd_control(0x01, VMH, 0, 0, 0);
    check(!hid_coexist_allowed(HID_PS2) && !hid_coexist_allowed(HID_SMBUS) &&
          !hid_coexist_allowed(HID_TOUCHPAD), "coexistence: own registry options turn the routes off");
    check(head->level == 1 && head->level_read == 1 &&
          !strncmp(head->text, "vxd: RDCHID 1.0, log level 1\n", 29),
          "log: missing DebugLevel defaults to one and first line reports it");
    hid_test_level_type = 4;
    hid_test_level = 0;
    vxd_control(0x01, VMH, 0, 0, 0);
    check(!head->level && !head->bytes && !dbg_level,
          "log: Device_Init applies zero and suppresses RDCHID messages");
    hid_test_level = 9;
    hid_test_own_options = "/D /NOPS2 /NOKBC /NOSMB /NOTP /NOHIDI";
    vxd_control(0x01, VMH, 0, 0, 0);
    check(head->level == 2 && head->level_read == 9 && !dbg_level && hid_log_serial_enabled() &&
          !strncmp(head->text, "vxd: RDCHID 1.0, log level 2\n", 29),
          "log: Device_Init clamps the setting and enables the debug copy");
    hid_test_level_type = 3;
    hid_test_level = 0;
    vxd_control(0x01, VMH, 0, 0, 0);
    check(!head->level && !head->level_read, "log: Device_Init accepts a four-byte binary level");
    hid_test_level_size = 1;
    vxd_control(0x01, VMH, 0, 0, 0);
    check(head->level == 1 && head->level_read == 1,
          "log: Device_Init ignores a short binary level");
    hid_test_level_size = sizeof(u32);
    hid_test_level_type = REG_SZ;
    vxd_control(0x01, VMH, 0, 0, 0);
    check(head->level == 1 && head->level_read == 1,
          "log: Device_Init ignores a setting with the wrong type");
    check((cb->opts & (OPT_NOKBC | OPT_NOI2C)) == (OPT_NOKBC | OPT_NOI2C),
          "coexistence: own registry options use the private control block");
    check(cb && owned_cb == cb && cb->version == 0x0122 && cb->caps == 0,
          "RDCHID standalone control block: version is 0122h and caps is zero");
}

#else
static void test_plat_services(void)
{
    const u32 *services = (const u32 *)WINCORE_DDB[DDB_SERVICES];
    u32 control = WINCORE_DDB[DDB_CONTROL];
    struct service_frame frames[2];
    check(services && WINCORE_DDB[DDB_SERVICE_COUNT] == 2, "PLAT DDB: two entries");
    if (!services || WINCORE_DDB[DDB_SERVICE_COUNT] != 2) return;
    check_plat_service_marker(services[PLAT_GET_VERSION]);
    check_plat_pm_marker();
    sysvm = 0;
    bss_pending = 1;
    check(!call_plat_bus(services[PLAT_GET_BUS_INTERFACE]), "PLAT bus: unavailable before image init");
    fakecrs.eax = PLAT_API_GET_BUS_TABLE;
    fakecrs.edx = 0x12345678;
    fakecrs.ecx = 0x87654321;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && !fakecrs.edx && fakecrs.ecx == 0x87654321,
          "PLAT V86 bus: unavailable before image init");
    mock_version = 0x030A;
    check(control_ignored(control, PLAT_QUERY_MSG, PLAT_QUERY_SIG, 1),
          "PLAT query: uninitialized image ignores the message");

    check(!call_plat_control(control, 0x00, VMH, 0, 0, frames) && !vxd_core_up(),
          "PLAT bus: critical init initializes the image with a cold core");
    check(call_plat_bus(services[PLAT_GET_BUS_INTERFACE]) == i2cif_get() &&
          i2cif_get()->size == sizeof(struct i2c_bus_if) && i2cif_get()->version == I2C_IF_VERSION,
          "PLAT bus: returns the versioned table");
    fakecrs.eax = PLAT_API_GET_BUS_TABLE;
    vxd_v86api(VMH, &fakecrs);
    check(!fakecrs.eax && fakecrs.edx == (u32)i2cif_get() && fakecrs.ecx == PLAT_QUERY_SIG,
          "PLAT V86 bus: returns the table and signature with a cold core");
    fakecrs.eax = PLAT_API_GET_BUS_TABLE;
    fakecrs.edx = 0x12345678;
    fakecrs.ecx = 0x87654321;
    vxd_v86api(VMH + 0x1000, &fakecrs);
    check(fakecrs.eax == 0xFFFF && !fakecrs.edx && fakecrs.ecx == 0x87654321,
          "PLAT V86 bus: rejects a DOS box VM and preserves ECX");
    fakecrs.eax = PLAT_API_GET_BUS_TABLE + 1;
    fakecrs.edx = 0x12345678;
    vxd_v86api(VMH, &fakecrs);
    check(fakecrs.eax == 0xFFFF && fakecrs.edx == 0x12345678 && fakecrs.ecx == 0x87654321,
          "PLAT V86 bus: unknown function preserves EDX and ECX");
    mock_version = 0x0300;
    check(control_ignored(control, PLAT_QUERY_MSG, PLAT_QUERY_SIG, 0),
          "PLAT query: 3.0 clears carry and preserves registers");
    mock_version = 0x030A;
    check(control_ignored(control, PLAT_QUERY_MSG, PLAT_QUERY_SIG, 0),
          "PLAT query: 3.1 clears carry and preserves registers");
    check(control_ignored(control, PLAT_QUERY_MSG, 0, 0),
          "PLAT query: ignores the message with zero signature");
    check(control_ignored(control, PLAT_QUERY_MSG, PLAT_QUERY_SIG ^ 1, 1),
          "PLAT query: ignores the message with alternate signature");
    check(control_ignored(control, PLAT_QUERY_MSG + 1, PLAT_QUERY_SIG, 1),
          "PLAT query: ignores the adjacent control number");
    mock_version = 0x0400;
    check(control_ignored(control, PLAT_QUERY_MSG, PLAT_QUERY_SIG, 0),
          "PLAT query: 9x clears carry and preserves registers");
}

static void test_plat_arrival(void)
{
    u32 arrival[] = { (u32)mock_winhid_arrival };
    struct service_frame frames[2];
    unsigned char *name = (unsigned char *)&mock_winhid_ddb[DDB_NAME];
    memcpy(name, PLAT_WINHID_DDB_NAME, 8);
    mock_winhid_ddb[DDB_SERVICES] = (u32)arrival;
    mock_winhid_ddb[DDB_SERVICE_COUNT] = 1;
    mock_winhid = 1;
    dyn_state = DYN_NEW;
    bss_pending = 1;
    mock_plat_ddb = (u32)mock_winhid_ddb;   /* Another VxD owns the PLAT id. */
    check(vxd_control(0x1B, VMH, 0, 0, 0) == 1 && !n_winhid_lookups && !n_plat_arrivals,
          "PLAT arrival: duplicate PLAT id aborts init before notifying winhid");
    mock_plat_ddb = 0;                  /* PLAT is still absent from the VMM lookup. */
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && n_winhid_lookups == 1 && n_plat_arrivals == 1,
          "PLAT arrival: first successful dynamic init calls winhid once");
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && n_winhid_lookups == 1 && n_plat_arrivals == 1,
          "PLAT arrival: repeat dynamic init leaves winhid alone");
    name[7] = 'X';
    dyn_state = DYN_NEW;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && n_winhid_lookups == 2 && n_plat_arrivals == 1,
          "PLAT arrival: wrong DDB name makes no call");
    memcpy(name, PLAT_WINHID_DDB_NAME, 8);
    mock_winhid_ddb[DDB_SERVICE_COUNT] = 0;
    dyn_state = DYN_NEW;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && n_winhid_lookups == 3 && n_plat_arrivals == 1,
          "PLAT arrival: zero service count makes no call");
    mock_winhid_ddb[DDB_SERVICE_COUNT] = 1;
    arrival[0] = 0;
    dyn_state = DYN_NEW;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && n_winhid_lookups == 4 && n_plat_arrivals == 1,
          "PLAT arrival: null service entry makes no call");
    mock_winhid_ddb[DDB_SERVICES] = 0;
    dyn_state = DYN_NEW;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && n_winhid_lookups == 5 && n_plat_arrivals == 1,
          "PLAT arrival: null service table makes no call");
    mock_winhid = 0;
    dyn_state = DYN_NEW;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && n_winhid_lookups == 6 && n_plat_arrivals == 1,
          "PLAT arrival: absent winhid makes no call");

    arrival[0] = (u32)mock_winhid_arrival;
    mock_winhid_ddb[DDB_SERVICES] = (u32)arrival;
    capture_service((u32)vxd_call_plat_arrived, (u32)mock_winhid_ddb, frames);
    check(n_plat_arrivals == 2 && service_state_preserved(frames, frames[1].eax),
          "PLAT arrival: thunk restores registers and flags after winhid returns");
    mock_winhid_ddb[DDB_SERVICES] = 0;
}


#endif

#ifdef PKG_HID
/* Keep the move-check-only fixture available to the shared mock functions. */
#undef PKG_HID
#define log_copy legacy_log_copy
#include "touchhost.h"
#define log_init legacy_log_init
#define TouchHostSize i2c_stub_TouchHostSize
#define TouchHostEnabled i2c_stub_TouchHostEnabled
#define TouchHostLoadConfig i2c_stub_TouchHostLoadConfig
#define TouchHostReport i2c_stub_TouchHostReport
#define TouchHostTick i2c_stub_TouchHostTick
#define TouchHostScreenContacts i2c_stub_TouchHostScreenContacts
#define TouchHostActivity i2c_stub_TouchHostActivity
#define TouchHostHasPen i2c_stub_TouchHostHasPen
#define TouchHostReportId i2c_stub_TouchHostReportId
#define tw_stricmp i2c_stub_tw_stricmp
#define TouchHostInit fixture_touch_init
#define TouchHostReset fixture_touch_reset
int tw_stricmp(const char *a, const char *b);
unsigned TouchHostSize(void);
int TouchHostEnabled(TOUCHHOST_READER reader, void *ctx);
void TouchHostLoadConfig(struct tw_config *cfg, TOUCHHOST_READER reader, void *ctx);
int TouchHostReport(void *state, const unsigned char *rep, int len, tw_u32 now_ms);
void TouchHostTick(void *state, tw_u32 now_ms);
unsigned TouchHostScreenContacts(const void *state);
unsigned TouchHostActivity(const void *state);
int TouchHostInit(void *state, const unsigned char *rd, int rdlen,
                  const struct tw_config *cfg, TOUCHHOST_SINK sink, void *ctx,
                  unsigned char *modeRep, int modeMax, unsigned char *modeId);
void TouchHostReset(void *state);
#include "tvxdi2c.inc"
#undef TouchHostReset
#undef TouchHostInit
#undef TouchHostSize
#undef TouchHostEnabled
#undef TouchHostLoadConfig
#undef TouchHostReport
#undef TouchHostTick
#undef TouchHostScreenContacts
#undef TouchHostActivity
#undef TouchHostHasPen
#undef TouchHostReportId
#undef tw_stricmp
#undef log_init
#undef log_copy
#define PKG_HID
#else
#include "tvxdi2c.inc"
#endif

#ifdef PKG_HID
static int i2c_refusal_at(u32 owner, u32 address, struct rdch_refusal *r)
{
    unsigned i;
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_refusal_read(r, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
            r->id.function == RDCH_FN_I2CHID && r->id.pci_loc == owner &&
            r->id.bus_addr == address) return 1;
    }
    return 0;
}

static unsigned i2c_lines(const char *line)
{
    const struct rdch_log_head *head = hid_log_head();
    unsigned count = 0, i, len = strlen(line);
    for (i = 0; i + len <= head->bytes; ++i)
        if (!memcmp(head->text + i, line, len)) ++count;
    return count;
}

#include "thidi2c.inc"

static void i2c_refusal_fixture(void)
{
    reset_mocks();
    hid_test_clear_diag();
    hid_exit_closed = shutting_down = 0;
    dyn_state = DYN_NEW;
    vxd_control(0x1B, VMH, 0, 0, 0);
    hid_cancel_arrival();
    hid_diag_ready = 0;
    hid_log_init(RDCH_LEVEL_NORMAL);
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    hid_test_version = 0x122;
    hid_test_bus = &fixture_bus;
    hid_mouse_selection = HID_MOUSE_RDC;
    touch_device = pci_live[0] = 1;
    i2c_revoked = touch_only = 0;
    touch_init_result = 3;
    fixture_desc_reg = 1;
    fixture_nack_reg = 0xFFFF;
    fixture_desc_count = wait_registration = 0;
    fixture_total = fixture_complete = 1;
    memset(&fixture_entry, 0, sizeof(fixture_entry));
    fixture_entry.owner = test_bus.bdf;
    fixture_entry.device.nresource = 1;
    fixture_entry.device.resource[0].addr = 0x15;
    fixture_entry.device.descreg = 0x1234;
    strcpy(fixture_entry.device.seg, "TPD0");
    strcpy(fixture_entry.device.hid, "PNP0C50");
    strcpy(fixture_entry.device.resource[0].path, "I2C0");
    hid_i2c_core_start();
}

static void same_segment_inventory(struct i2c_inventory_entry *buf, int max,
                                   u32 owner, int *total, int *complete)
{
    close_inventory(buf, max, owner, total, complete);
    if (max && *total) strcpy(buf->device.seg, "TPD0");
}

static int reject_second_descriptor(i2c_handle h, int addr, const u8 *w, int wn,
                                    u8 *r, int rn)
{
    if (h == 2 && wn == 2 && rn == 30) return -1;
    return close_xfer(h, addr, w, wn, r, rn);
}

static void test_i2c_same_segment(void)
{
    struct i2c_bus_if bus = fixture_bus;
    struct rdch_refusal r;
    unsigned i, state[2];
    int refuse;

    bus.inventory = same_segment_inventory;
    bus.open_bus = close_open;
    for (refuse = 0; refuse <= 1; ++refuse) {
        i2c_refusal_fixture();
        close_nowners = 2;
        close_target = 0;
        close_kind = CLOSE_MOUSE;
        close_point = CLOSE_POLL;
        close_armed = close_blocked = close_shutdown_done = 0;
        bus.xfer = refuse ? reject_second_descriptor : close_xfer;
        if (refuse) wait_registration = 1;
        hid_i2c_connect(&bus, hid_test_version);
        if (refuse) {
            seen_client->attach(test_bus.bdf + 1);
            seen_client->attach(test_bus.bdf);
        } else {
            seen_client->attach(test_bus.bdf + 1);
        }
        state[0] = state[1] = 0;
        for (i = 0; i < hid_evidence.count; ++i) {
            const u8 *raw = hid_evidence.entry[i];
            u32 owner = rdch_get32(raw + RDCH_EV_PCI_LOC) - test_bus.bdf;
            if (owner < 2 && !strcmp((const char *)raw + RDCH_EV_ACPI_PATH, "TPD0"))
                state[owner] = rdch_get32(raw + RDCH_EV_STATE);
        }
        if (refuse) {
            check(state[0] == RDCH_STATE_SERVED && state[1] == RDCH_STATE_DECLINED &&
                  i2c_refusal_at(test_bus.bdf + 1, 0x16, &r) &&
                  r.reason == RDCH_REASON_HID_DESC_INVALID &&
                  hid_refusal_once.count == 1 &&
                  hid_refusal_once.entry[0].id.pci_loc == test_bus.bdf + 1,
                  "I2C identity: serving TPD0 preserves the other controller's refusal");
        } else {
            check(state[0] == RDCH_STATE_SERVED && state[1] == RDCH_STATE_SERVED,
                  "I2C identity: two controllers each serve their TPD0");
        }
        hid_i2c_stop();
    }
}

static void firmware_segment_inventory(struct i2c_inventory_entry *buf, int max,
                                       u32 owner, int *total, int *complete)
{
    same_segment_inventory(buf, max, owner == I2C_OWN_NONE ? test_bus.bdf : owner,
                           total, complete);
    if (max && *total) buf->owner = owner;
}

static i2c_handle firmware_segment_open(const char *path, u32 owner)
{
    return close_open(path, owner == I2C_OWN_NONE ? test_bus.bdf : owner);
}

static void test_i2c_firmware_segment(void)
{
    struct i2c_bus_if bus = fixture_bus;
    const u8 *firmware = hid_evidence.entry[0];
    const u8 *pci = hid_evidence.entry[1];

    i2c_refusal_fixture();
    bus.inventory = firmware_segment_inventory;
    bus.open_bus = firmware_segment_open;
    bus.xfer = close_xfer;
    close_nowners = 2;
    close_target = 0;
    close_kind = CLOSE_MOUSE;
    close_point = CLOSE_POLL;
    close_armed = close_blocked = close_shutdown_done = 0;
    close_power_ons[0] = close_power_ons[1] = 0;
    wait_registration = 1;
    hid_i2c_connect(&bus, hid_test_version);
    seen_client->attach(I2C_OWN_NONE);
    seen_client->attach(test_bus.bdf + 1);
    check(close_power_ons[0] == 1 && close_power_ons[1] == 1 &&
          hid_evidence.count == 2 &&
          rdch_get32(firmware + RDCH_EV_PCI_LOC) == RDCH_UNKNOWN &&
          rdch_get32(firmware + RDCH_EV_STATE) == RDCH_STATE_SERVED &&
          rdch_get32(pci + RDCH_EV_PCI_LOC) == test_bus.bdf + 1 &&
          rdch_get32(pci + RDCH_EV_STATE) == RDCH_STATE_SERVED,
          "I2C identity: firmware TPD0 started first and PCI TPD0 both serve");
    hid_i2c_stop();
}

static int reject_mode_xfer(i2c_handle h, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    int result;
    if (wn > 4 && w[0] == 4 && w[3] == 3) return -1;
    if (touch_only && wn == 2 && w[0] == 2 && rn == sizeof(close_screen_desc)) {
        memcpy(r, close_screen_desc, rn);
        return 0;
    }
    result = fixture_xfer(h, addr, w, wn, r, rn);
    if (!result && touch_only && wn == 2 && w[0] == 1 && rn == 30) {
        r[4] = sizeof(close_screen_desc);
        r[5] = 0;
    }
    return result;
}

/* A touch pad with button 1 alone and a Pad Type feature report (ID 2). */
static const u8 type_pad_desc[] = {
    0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    0x09, 0x22, 0xA1, 0x02,
    0x15, 0x00, 0x25, 0x01, 0x09, 0x42, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x07, 0x81, 0x01,
    0x75, 0x08, 0x25, 0x0A, 0x09, 0x51, 0x81, 0x02,
    0x05, 0x01, 0x26, 0x70, 0x17, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02,
    0x26, 0xA0, 0x0F, 0x09, 0x31, 0x81, 0x02,
    0xC0,
    0x05, 0x0D, 0x25, 0x0A, 0x75, 0x08, 0x09, 0x54, 0x81, 0x02,
    0x05, 0x09, 0x09, 0x01, 0x25, 0x01, 0x75, 0x01, 0x81, 0x02, 0x75, 0x07, 0x81, 0x01,
    0x05, 0x0D, 0x85, 0x02, 0x09, 0x59, 0x25, 0x0F, 0x75, 0x08, 0xB1, 0x02,
    0xC0
};
static int type_fail;
static unsigned type_reads;
static u8 type_desc[sizeof(type_pad_desc) + 4];
static int type_desc_len;

/* The descriptor with a Pad Type report of that many bytes. */
static void type_report_bytes(int bytes)
{
    int n = (int)sizeof(type_pad_desc) - 1;

    memcpy(type_desc, type_pad_desc, n);
    if (bytes > 1) {
        type_desc[n++] = 0x95;                          /* constant bytes after it */
        type_desc[n++] = (u8)(bytes - 1);
        type_desc[n++] = 0xB1;
        type_desc[n++] = 0x03;
    }
    type_desc[n++] = 0xC0;
    type_desc_len = n;
}

static int pad_type_xfer(i2c_handle h, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    int result;

    if (wn == 6 && w[2] == 0x32 && w[3] == 2) {         /* GET_REPORT, feature 2 */
        ++type_reads;
        if (type_fail) return type_fail;
        memset(r, 0, rn);
        r[0] = (u8)rn;
        r[2] = 2;
        return 0;
    }
    if (touch_only && wn == 2 && w[0] == 2 && rn == type_desc_len) {
        memcpy(r, type_desc, rn);
        return 0;
    }
    result = fixture_xfer(h, addr, w, wn, r, rn);
    if (!result && touch_only && wn == 2 && w[0] == 1 && rn == 30) {
        r[4] = (u8)type_desc_len;
        r[5] = 0;
    }
    return result;
}

static void test_i2c_pad_type_retry(void)
{
    static const int fail[] = { I2C_XFER_BUSY, I2C_IF_NOT_READY };
    struct i2c_bus_if bus = fixture_bus;
    unsigned i;

    bus.xfer = pad_type_xfer;
    type_report_bytes(1);
    for (i = 0; i < 2; ++i) {
        i2c_refusal_fixture();
        fixture_entry.device.descreg = 1;
        touch_only = 1;
        type_fail = fail[i];
        type_reads = 0;
        hid_i2c_connect(&bus, hid_test_version);
        check(type_reads == 1, "I2C Pad Type: it is asked for");
        type_fail = 0;
        mock_systime += 600;
        hid_i2c_discover();
        check(type_reads == 2 && hid_evidence.count &&
              rdch_get32(hid_evidence.entry[hid_evidence.count - 1] + RDCH_EV_STATE) == RDCH_STATE_SERVED,
              "I2C Pad Type: a busy or unready bus has the set-up tried again");
        hid_i2c_stop();
    }
    /* a numbered report of 69 bytes is the longest that fits the reply */
    for (i = 69; i <= 70; ++i) {
        type_report_bytes((int)i);
        i2c_refusal_fixture();
        fixture_entry.device.descreg = 1;
        touch_only = 1;
        type_fail = 0;
        type_reads = 0;
        hid_i2c_connect(&bus, hid_test_version);
        check(type_reads == (i == 69) && hid_evidence.count &&
              rdch_get32(hid_evidence.entry[hid_evidence.count - 1] + RDCH_EV_STATE) == RDCH_STATE_SERVED,
              "I2C Pad Type: a report too long for the reply is not asked for");
        hid_i2c_stop();
    }
    touch_only = 0;
}

static void test_i2c_mode_refusal(void)
{
    struct i2c_bus_if bus = fixture_bus;
    struct rdch_refusal r;
    int touch;

    bus.xfer = reject_mode_xfer;

    for (touch = 0; touch <= 1; ++touch) {
        i2c_refusal_fixture();
        fixture_entry.device.descreg = 1;
        touch_only = touch;
        if (!touch) {
            memset(&r, 0, sizeof(r));
            r.id.function = RDCH_FN_I2CHID;
            r.id.pci_loc = test_bus.bdf;
            r.id.bus_addr = 0x15;
            strcpy(r.id.acpi_path, "TPD0");
            strcpy(r.id.pnp_hid, "PNP0C50");
            r.step = RDCH_STEP_IDENTIFY;
            r.reason = RDCH_REASON_HID_SETUP;
            hid_diag_record(&r);
        }
        hid_i2c_connect(&bus, hid_test_version);
        if (touch)
            check(recorded_setup_failure(4, -1) &&
                  i2c_lines("i2c: TPD0: HID device setup failed\n") == 1,
                  "I2C mode refusal: touch-only failure retains step 4 and the write result");
        else
            check(i2c_refusal_at(test_bus.bdf, 0x15, &r) &&
                  r.step == RDCH_STEP_PROTOCOL && r.reason == RDCH_REASON_DEVICE_MODE &&
                  (r.flags & RDCH_RF_F_FALLBACK) && r.attempt == 2 &&
                  hid_diag_write_pending &&
                  hid_evidence.count &&
                  rdch_get32(hid_evidence.entry[hid_evidence.count - 1] + RDCH_EV_PROTOCOL) ==
                      RDCH_PROTOCOL_I2C_MOUSE &&
                  rdch_get32(hid_evidence.entry[hid_evidence.count - 1] + RDCH_EV_STATE) ==
                      RDCH_STATE_FALLBACK &&
                  rdch_get32(hid_evidence.entry[hid_evidence.count - 1] + RDCH_EV_REASON) ==
                      RDCH_REASON_DEVICE_MODE,
                  "I2C fallback: a start-time mode failure reports reduced mouse service");
        hid_i2c_stop();
    }
    touch_only = 0;
}

static int runtime_mode_xfer(i2c_handle h, int addr, const u8 *w, int wn,
                             u8 *r, int rn)
{
    int result;
    if (wn == 2 && w[0] == 2 && rn == sizeof(close_mouse_desc) + 2) {
        memcpy(r, close_mouse_desc, 6);
        r[6] = 0x85; /* Mouse report ID. */
        r[7] = 1;
        memcpy(r + 8, close_mouse_desc + 6, sizeof(close_mouse_desc) - 6);
        return 0;
    }
    {
        int mouse = !wn && touch_inject_mouse;
        result = fixture_xfer(h, addr, w, wn, r, rn);
        if (!result && mouse && rn == 40) r[0] = 6; /* ID, buttons, X and Y. */
    }
    if (!result && wn == 2 && w[0] == 1 && rn == 30)
        r[4] = sizeof(close_mouse_desc) + 2;
    return result;
}

static void test_i2c_runtime_fallback(void)
{
    struct i2c_bus_if bus = fixture_bus;
    const u8 *raw = hid_evidence.entry[0];
    struct rdch_refusal r;
    u32 status[RDCH_ST_MAX_BLOCK / sizeof(u32)], used, generation;
    u8 *bytes = (u8 *)status, *screen = bytes + RDCH_ST_HEADER_SIZE;
    struct dioc_params dio = {0};
    int writes, present, missing, pad, incomplete;
    unsigned rank, other;
    u32 other_generation;

    i2c_refusal_fixture();
    fixture_entry.device.descreg = 1;
    bus.xfer = runtime_mode_xfer;
    hid_i2c_connect(&bus, hid_test_version);
    check(hid_evidence.count == 1 &&
          rdch_get32(raw + RDCH_EV_PROTOCOL) == RDCH_PROTOCOL_I2C_TOUCHSCREEN &&
          rdch_get32(raw + RDCH_EV_STATE) == RDCH_STATE_SERVED,
          "I2C fallback: starts as a served touch screen");
    dio.code = RDCHCTL_STATUS;
    dio.out = status;
    dio.out_size = sizeof(status);
    dio.returned = &used;
    check(!hid_test_dioc(&dio) && rdch_get16(bytes + 10) == 2 &&
          rdch_get16(screen + 8) == RDCH_ST_KIND_SCREEN &&
          (rdch_get32(screen + 12) & RDCH_ST_S_ENABLED),
          "I2C Status: live client publishes the screen and pen");
    generation = rdch_get32(screen + 4);
    writes = touch_mode_writes;
    mock_systime += 100;
    touch_inject_mouse = 1;
    hid_i2c_poll();
    check(touch_mode_writes == writes + 1 && !touch_inject_mouse,
          "I2C fallback: first mouse report requests touch mode again");
    mock_systime += 1000;
    touch_inject_mouse = 1;
    hid_i2c_poll();
    check(!touch_inject_mouse && hid_evidence.count == 1 &&
          rdch_get32(raw + RDCH_EV_PROTOCOL) == RDCH_PROTOCOL_I2C_MOUSE &&
          rdch_get32(raw + RDCH_EV_STATE) == RDCH_STATE_FALLBACK &&
          rdch_get32(raw + RDCH_EV_REASON) == RDCH_REASON_DEVICE_MODE &&
          rdch_get32(raw + RDCH_EV_CONTACTS) == 0 &&
          i2c_refusal_at(test_bus.bdf, 0x15, &r) &&
          r.step == RDCH_STEP_PROTOCOL && r.reason == RDCH_REASON_DEVICE_MODE &&
          (r.flags & RDCH_RF_F_FALLBACK) && hid_diag_write_pending,
          "I2C fallback: persistent mouse reports update evidence and queue a refusal");
    rank = NO_DEVICE;
    present = missing = pad = incomplete = 0;
    check(!hid_test_dioc(&dio) && used == RDCH_ST_HEADER_SIZE && !rdch_get16(bytes + 10) &&
          mon_status_reply(bytes, used, &rank, &present, &missing, &pad, &incomplete, NULL) &&
          mon_status_rank(rank, present, incomplete) == NO_DEVICE,
          "I2C Status: a mouse fallback retires the screen and pen rows");
    other = hid_status_i2c_start(HID_STATUS_PAD);
    check(!hid_test_dioc(&dio) && rdch_get16(bytes + 10) == 1, "I2C Status: another pad takes the slot");
    other_generation = rdch_get32(screen + 4);
    mock_systime += 100;
    hid_i2c_poll();
    hid_i2c_stop();
    check(!hid_test_dioc(&dio) && rdch_get16(bytes + 10) == 1 &&
          rdch_get32(screen) == other && rdch_get32(screen + 4) == other_generation &&
          rdch_get16(screen + 8) == RDCH_ST_KIND_PAD,
          "I2C Status: the fallen-back device leaves a reused slot alone");
    hid_status_i2c_stop(other);
    check(!hid_test_dioc(&dio) && used == RDCH_ST_HEADER_SIZE &&
          !rdch_get16(bytes + 10),
          "I2C Status: stopping the only device retires its rows");
    hid_i2c_connect(&bus, hid_test_version);
    check(rdch_get32(raw + RDCH_EV_STATE) == RDCH_STATE_SERVED &&
          i2c_refusal_at(test_bus.bdf, 0x15, &r) && r.step == RDCH_STEP_CLEARED,
          "I2C fallback: restored touch service clears the refusal");
    check(!hid_test_dioc(&dio) && rdch_get32(screen + 4) != generation &&
          (rdch_get32(screen + 12) & RDCH_ST_S_ENABLED),
          "I2C Status: live reprobe advances generation and restores the screen");
    hid_i2c_stop();
}

static void test_i2c_final_refusals(void)
{
    static const struct {
        const char *test, *text;
        unsigned step, reason, reads, address;
        int result;
    } cases[] = {
        { "I2C refusal: NACK at the hint", "HID descriptor not valid",
          RDCH_STEP_IDENTIFY, RDCH_REASON_HID_DESC_INVALID, 1, 0x15, -1 },
        { "I2C refusal: invalid data at the hint and all six registers", "HID descriptor not valid",
          RDCH_STEP_IDENTIFY, RDCH_REASON_HID_DESC_INVALID, 7, 0x15, 0 },
        { "I2C refusal: all resources unusable", "no resources",
          RDCH_STEP_SYSTEM, RDCH_REASON_NO_RESOURCES, 0, 0x15, 0 },
        { "I2C refusal: no free device slot", "no resources",
          RDCH_STEP_SYSTEM, RDCH_REASON_NO_RESOURCES, 0, 0x19, 0 }
    };
    unsigned i, j;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        struct rdch_refusal r;
        char line[96];
        int evidence = 0, expected_reads;

        i2c_refusal_fixture();
        if (i == 0) fixture_nack_reg = 0x1234;
        if (i == 1) fixture_desc_reg = 0x7777;
        if (i == 2) fixture_entry.device.resource[0].path[0] = 0;
        if (i == 3) {
            fixture_entry.device.descreg = 1;
            fixture_distinct_addresses = 1;
            fixture_total = 5;
        }
        expected_reads = i == 3 ? 4 : cases[i].reads;
        hid_i2c_connect(&fixture_bus, hid_test_version);
        check(fixture_desc_count == (unsigned)expected_reads,
              "I2C refusal: only eligible descriptor registers are read");
        hid_i2c_core_start();
        for (j = 0; j < hid_evidence.count; ++j) {
            const u8 *raw = hid_evidence.entry[j];
            if (rdch_get32(raw + RDCH_EV_PCI_LOC) == test_bus.bdf &&
                rdch_get32(raw + RDCH_EV_BUS_ADDR) == cases[i].address &&
                rdch_get32(raw + RDCH_EV_STATE) == RDCH_STATE_DECLINED &&
                rdch_get32(raw + RDCH_EV_REASON) == cases[i].reason)
                ++evidence;
        }
        sprintf(line, "i2c: TPD0: %s\n", cases[i].text);
        check(i2c_refusal_at(test_bus.bdf, cases[i].address, &r) &&
              r.step == cases[i].step && r.reason == cases[i].reason && r.attempt == 1 &&
              (s32)r.detail2 == cases[i].result && !strcmp(r.text, cases[i].text) &&
              !strcmp(r.id.acpi_path, "TPD0") && !strcmp(r.id.pnp_hid, "PNP0C50") &&
              evidence == 1 && i2c_lines(line) == 1, cases[i].test);
        hid_i2c_stop();
        fixture_distinct_addresses = 0;
    }
}

static void test_setting_refusals(void)
{
    static const unsigned functions[] = {
        RDCH_FN_PS2, RDCH_FN_SMBUS, RDCH_FN_TOUCHPAD, RDCH_FN_I2CHID
    };
    static const unsigned codes[] = {
        RDCH_VALUE_PS2, RDCH_VALUE_SMBUS, RDCH_VALUE_PS2_TOUCHPAD, RDCH_VALUE_I2C_HID
    };
    static const char *const lines[] = {
        "ps2: switched off by a setting\n", "smb: switched off by a setting\n",
        "vxd: touch pad: switched off by a setting\n", "i2c: switched off by a setting\n"
    };
    unsigned i, j, calls, added, found, versions;
    struct rdch_refusal r;

    i2c_refusal_fixture();
    mock_plat_ddb = 0;
    hid_test_own_options = "/NOPS2 /NOSMB /NOTP /NOHIDI";
    calls = hid_test_bus_calls;
    added = image_adds;
    hid_init_log();
    hid_refresh_coexistence(0, 1);
    check(hid_test_reason(RDCH_FN_I2CHID, &r.detail) == RDCH_REASON_SETTING &&
          !i2c_lines("i2c: the platform's I2C driver is not running"),
          "settings refusal: NOHIDI takes priority over missing PLAT");
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_caps |= PLAT_CAP_INPUT;
    versions = hid_test_calls;
    hid_refresh_coexistence(0, 1);
    check(hid_test_calls == versions, "settings refusal: NOHIDI skips I2C-only PLAT discovery");
    hid_coexist_refresh();
    hid_coexist_refresh();
    check(hid_test_bus_calls == calls && image_adds == added,
          "settings refusal: NOHIDI makes no connection to PLAT");
    found = 0;
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if (!(hid_refusal_slots.present & (1U << i)) ||
            rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) != RDCH_READ_OK)
            continue;
        for (j = 0; j < ARRAY_SIZE(functions); ++j)
            if (r.id.function == functions[j] && r.step == RDCH_STEP_SETTING &&
                r.reason == RDCH_REASON_SETTING && r.detail == codes[j] && !r.detail2 &&
                r.value_count && r.values[0].code == codes[j] && !r.values[0].value &&
                !strcmp(r.text, "switched off by a setting") && i2c_lines(lines[j]) == 1)
                found |= 1U << j;
    }
    check(found == 15, "settings refusal: each own option has its record and one level-1 line");

    /* Keep the saved records but start with a fresh image's diagnostics. */
    memcpy(diag_saved, hid_refusal_slots.record, sizeof(diag_saved));
    diag_saved_mask = hid_refusal_slots.present;
    memset(&hid_refusal_slots, 0, sizeof(hid_refusal_slots));
    memset(&hid_refusal_once, 0, sizeof(hid_refusal_once));
    memset(hid_once_bus, 0, sizeof(hid_once_bus));
    memset(hid_refusal_bus, 0, sizeof(hid_refusal_bus));
    memset(hid_last_refusal, 0, sizeof(hid_last_refusal));
    hid_test_own_options = NULL;
    hid_test_caps &= ~PLAT_CAP_INPUT;
    hid_init_log();
    hid_coexist_refresh();
    found = 0;
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if (!(hid_refusal_slots.dirty & (1U << i)) ||
            rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) != RDCH_READ_OK ||
            r.step != RDCH_STEP_CLEARED) continue;
        for (j = 0; j < ARRAY_SIZE(functions); ++j)
            if (r.id.function == functions[j]) found |= 1U << j;
    }
    check(found == 15 && hid_i2c_connected(),
          "settings refusal: the next enabled start clears all four saved records");
    hid_i2c_stop();
}

static void test_i2c_platform_refusal_clear(void)
{
    static const char line[] = "the platform's I2C driver is not running\n";
    struct rdch_refusal r;

    i2c_refusal_fixture();
    mock_plat_ddb = 0;
    hid_coexist_refresh();
    check(i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
          r.reason == RDCH_REASON_PLATFORM_ABSENT && i2c_lines(line) == 1,
          "I2C refusal: platform absence is recorded and logged");
    mock_plat_ddb = (u32)hid_test_plat;
    wait_registration = 1;
    i2c_arrive();
    check(i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
          r.reason == RDCH_REASON_PLATFORM_ABSENT,
          "I2C refusal: registration pending preserves platform refusal");
    fire_hid_retry();
    dispatch_events();
    check(i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) && r.step == RDCH_STEP_CLEARED,
          "I2C refusal: platform registration clears the general identity");
    mock_plat_ddb = 0;
    hid_coexist_refresh();
    check(i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
          r.reason == RDCH_REASON_PLATFORM_ABSENT && r.attempt == 1 && i2c_lines(line) == 2,
          "I2C refusal: subsequent platform loss is recorded and logged again");
    hid_i2c_stop();
}

static void test_i2c_descriptor_no_hint(void)
{
    unsigned probed;

    for (probed = 0; probed <= 1; ++probed) {
        i2c_refusal_fixture();
        fixture_entry.probed = probed;
        fixture_entry.device.descreg = 0xFFFF;
        fixture_desc_reg = 0x20;
        fixture_nack_reg = 1;
        hid_i2c_connect(&fixture_bus, hid_test_version);
        check(fixture_desc_count == 2 && fixture_desc_trace[0] == 1 &&
              fixture_desc_trace[1] == 0x20 && hid_evidence.count == 1 &&
              rdch_get32(hid_evidence.entry[0] + RDCH_EV_STATE) == RDCH_STATE_SERVED,
              probed ? "I2C descriptor: legacy probe reaches 0020h after a NACK at 0001h" :
                       "I2C descriptor: ACPI without a hint reaches 0020h after a NACK at 0001h");
        hid_i2c_stop();
    }
}

static void test_i2c_inventory_no_memory(void)
{
    static const char line[] = "i2c: no memory\n";
    struct rdch_refusal r;
    unsigned i;
    int before;

    i2c_refusal_fixture();
    fixture_entry.device.descreg = 1;
    fixture_total = 12;
    fail_i2c_alloc_size = fixture_total * sizeof(fixture_entry);
    before = inventory_calls;
    hid_i2c_connect(&fixture_bus, hid_test_version);
    for (i = 0; i < 3; ++i) {
        mock_systime += 600;
        hid_i2c_discover();
    }
    check(inventory_calls == before + 4 && !hid_refusal_slots.present && !i2c_lines(line),
          "I2C inventory memory: initial attempt and first three retries stay silent");
    for (i = 0; i < 3; ++i) {
        mock_systime += 600;
        hid_i2c_discover();
    }
    check(inventory_calls == before + 5 && !hid_i2c_discovery_due() &&
          i2c_refusal_at(test_bus.bdf, RDCH_UNKNOWN, &r) && r.step == RDCH_STEP_SYSTEM &&
          r.reason == RDCH_REASON_NO_MEMORY && r.detail == 0 && r.attempt == 1 &&
          !strcmp(r.text, "no memory") && i2c_lines(line) == 1,
          "I2C inventory memory: last retry records reason 63 for the controller and logs once");

    fail_i2c_alloc_size = 0;
    hid_i2c_core_start();
    check(i2c_refusal_at(test_bus.bdf, RDCH_UNKNOWN, &r) && r.step == RDCH_STEP_CLEARED &&
          hid_evidence.count == 1 &&
          rdch_get32(hid_evidence.entry[0] + RDCH_EV_STATE) == RDCH_STATE_SERVED &&
          i2c_lines(line) == 1,
          "I2C inventory memory: successful scan clears the controller refusal");
    hid_i2c_stop();
}

static void test_i2c_inventory_refusal_clear(void)
{
    static const char line[] = "i2c: ACPI tables not fully read\n";
    struct rdch_refusal r = {0};
    unsigned i;
    int silent;

    i2c_refusal_fixture();
    fixture_entry.probed = 1;
    fixture_complete = 0;
    hid_i2c_connect(&fixture_bus, hid_test_version);
    check(!hid_refusal_slots.dirty && !hid_refusal_slots.present && !i2c_lines(line),
          "I2C refusal: incomplete inventory with no previous record stays silent");
    /* A saved controller refusal must survive a pending replacement scan. */
    r.id.function = RDCH_FN_I2CHID;
    r.id.pci_loc = test_bus.bdf;
    r.id.bus_addr = RDCH_UNKNOWN;
    r.step = RDCH_STEP_ACPI;
    r.reason = RDCH_REASON_ACPI_INCOMPLETE;
    hid_diag_record(&r);
    fixture_complete = 1;
    fixture_entry.device.descreg = 1;
    mock_systime += 600;
    hid_i2c_discover();
    check(i2c_refusal_at(test_bus.bdf, RDCH_UNKNOWN, &r) && r.step == RDCH_STEP_CLEARED,
          "I2C refusal: complete inventory clears the controller identity");
    hid_i2c_stop();

    i2c_refusal_fixture();
    fixture_entry.probed = 1;
    fixture_complete = 0;
    hid_i2c_connect(&fixture_bus, hid_test_version);
    silent = 1;
    for (i = 0; i < 4; ++i) {
        silent &= !hid_refusal_slots.present && !i2c_lines(line);
        mock_systime += 600;
        hid_i2c_discover();
    }
    check(silent, "I2C refusal: incomplete inventory stays silent until the last retry");
    mock_systime += 600;
    check(i2c_refusal_at(test_bus.bdf, RDCH_UNKNOWN, &r) && r.step == RDCH_STEP_ACPI &&
          r.reason == RDCH_REASON_ACPI_INCOMPLETE && r.attempt == 1 && i2c_lines(line) == 1 &&
          !hid_i2c_discovery_due() && !fixture_desc_count,
          "I2C refusal: persistent incomplete inventory gives one final refusal and line");
    hid_i2c_stop();
}

enum retry_failure {
    RETRY_OPEN, RETRY_HINT, RETRY_NO_HINT, RETRY_POWER, RETRY_RESET_CMD,
    RETRY_RESET_READ, RETRY_REPORT_DESC, RETRY_TOUCH_MODE, RETRY_ALLOCATION
};

static enum retry_failure retry_failure;
static int fail_retry_setup;
static unsigned retry_failures;

static i2c_handle retry_test_open(const char *path, u32 owner)
{
    if (fail_retry_setup && retry_failure == RETRY_OPEN) {
        ++retry_failures;
        return 0;
    }
    return fixture_open(path, owner);
}

static int retry_test_xfer(i2c_handle h, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    if (fail_retry_setup &&
        (((retry_failure == RETRY_HINT || retry_failure == RETRY_NO_HINT) &&
          wn == 2 && rn == 30 && w[0] == 1 && w[1] == 0) ||
         (retry_failure == RETRY_POWER && wn == 4 && w[3] == 8 && !w[2]) ||
         (retry_failure == RETRY_RESET_CMD && wn == 4 && w[3] == 1) ||
         (retry_failure == RETRY_RESET_READ && !wn && rn == 40) ||
         (retry_failure == RETRY_REPORT_DESC && wn == 2 && rn != 30) ||
         (retry_failure == RETRY_TOUCH_MODE && wn > 4 && w[3] == 3))) {
        ++retry_failures;
        return retry_failure == RETRY_TOUCH_MODE ? I2C_IF_NOT_READY : I2C_XFER_BUSY;
    }
    if (fail_retry_setup && retry_failure == RETRY_ALLOCATION && wn == 4 && w[3] == 1)
        ++retry_failures;
    return fixture_xfer(h, addr, w, wn, r, rn);
}

static unsigned desc_first_reads, desc_busy_reads, desc_later_reads;
static int desc_busy;

static int busy_guess_xfer(i2c_handle h, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    if (wn == 2 && rn == 30) {
        if (w[0] == 1) {
            ++desc_first_reads;
            if (fixture_entry.device.descreg == 1 && desc_busy) return I2C_XFER_BUSY;
        }
        if (w[0] == 2) ++desc_later_reads;
        if (w[0] == 0x20) {
            ++desc_busy_reads;
            if (desc_busy) return I2C_XFER_BUSY;
        }
    }
    return fixture_xfer(h, addr, w, wn, r, rn);
}

static void test_i2c_busy_descriptor_guesses(void)
{
    struct i2c_bus_if bus = fixture_bus;
    struct rdch_refusal r;
    unsigned scenario, i;

    bus.xfer = busy_guess_xfer;
    for (scenario = 0; scenario < 3; ++scenario) {
        i2c_refusal_fixture();
        fixture_entry.probed = scenario != 2;
        fixture_entry.device.descreg = scenario == 2 ? 1 : 0xFFFF;
        if (fixture_entry.probed)
            fixture_entry.device.seg[0] = fixture_entry.device.hid[0] = 0;
        fixture_desc_reg = scenario ? 0x20 : 2;
        desc_first_reads = desc_busy_reads = desc_later_reads = 0;
        desc_busy = 1;
        hid_i2c_connect(&bus, hid_test_version);
        if (!scenario) {
            check(desc_first_reads == 1 && desc_busy_reads == 1 && desc_later_reads == 1 &&
                  hid_evidence.count && rdch_get32(hid_evidence.entry[0] + RDCH_EV_STATE) == RDCH_STATE_SERVED,
                  "I2C descriptor progress: a busy guess does not hide a later valid register");
        } else if (scenario == 2) {
            fixture_nack_reg = 1;
            desc_busy = 0;
            mock_systime += 600;
            hid_i2c_discover();
            check(desc_first_reads == 2 && desc_busy_reads == 2 && desc_later_reads == 1 &&
                  hid_evidence.count && rdch_get32(hid_evidence.entry[0] + RDCH_EV_STATE) == RDCH_STATE_SERVED,
                  "I2C descriptor progress: a retrying hint can NACK while another guess succeeds");
        } else {
            for (i = 0; i < 4; ++i) {
                mock_systime += 600;
                hid_i2c_discover();
            }
            check(desc_first_reads == 1 && desc_busy_reads == 5 && desc_later_reads == 1 &&
                  i2c_refusal_at(test_bus.bdf, 0x15, &r) &&
                  r.reason == RDCH_REASON_HID_SETUP && (s32)r.detail2 == I2C_XFER_BUSY,
                  "I2C descriptor progress: budget exhaustion reports the transfer and remembers rejected guesses");
            desc_busy = 0;
            hid_i2c_core_start();
            check(hid_evidence.count &&
                  rdch_get32(hid_evidence.entry[hid_evidence.count - 1] + RDCH_EV_STATE) == RDCH_STATE_SERVED,
                  "I2C descriptor progress: a fresh start retries an exhausted address");
        }
        hid_i2c_stop();
    }
    fixture_desc_reg = 1;
    fixture_nack_reg = 0xFFFF;
}

static int alternate_held, alternate_slow;
static unsigned alternate_attempts[2];

static int alternate_xfer(i2c_handle h, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    if (wn == 2 && rn == 30 && w[0] == 1 && w[1] == 0) {
        ++alternate_attempts[addr - 0x15];
        if (addr == 0x15 || alternate_held) {
            if (addr == 0x15 && alternate_slow) mock_systime += 1000;
            return I2C_XFER_BUSY;
        }
    }
    return fixture_xfer(h, 0x15, w, wn, r, rn);
}

static void test_i2c_alternate_resources(void)
{
    static struct i2c_bus_if bus;
    struct rdch_refusal r;
    int scenario, pass;

    for (scenario = 0; scenario < 4; ++scenario) {
        i2c_refusal_fixture();
        bus = fixture_bus;
        bus.xfer = alternate_xfer;
        fixture_entry.device.descreg = 1;
        fixture_entry.device.nresource = 2;
        fixture_entry.device.resource[1] = fixture_entry.device.resource[0];
        fixture_entry.device.resource[1].addr = 0x16;
        alternate_attempts[0] = alternate_attempts[1] = 0;
        alternate_held = scenario != 0;
        alternate_slow = 0;
        hid_i2c_connect(&bus, hid_test_version);
        for (pass = 0; pass < 6; ++pass) {
            if (scenario >= 2 && pass == 3) {
                alternate_held = scenario == 3;
                alternate_slow = 1;
            }
            mock_systime += 600;
            hid_i2c_discover();
        }
        if (alternate_held) {
            check(alternate_attempts[0] == 5 && alternate_attempts[1] == 5 &&
                  hid_refusal_slots.present == 1 &&
                  i2c_refusal_at(test_bus.bdf, 0x15, &r) && r.attempt == 1 &&
                  r.reason == RDCH_REASON_HID_SETUP &&
                  i2c_lines("i2c: TPD0: HID device setup failed") == 1,
                  scenario == 1 ?
                  "I2C alternate resources: both held through their final attempt give one refusal" :
                  "I2C alternate resources: a yield preserves the first of two final failures");
        } else {
            unsigned attempts = scenario == 0 ? 1 : 5;
            check(alternate_attempts[0] == attempts && alternate_attempts[1] == attempts &&
                  !hid_refusal_slots.present && hid_evidence.count == 1 &&
                  rdch_get32(hid_evidence.entry[0] + RDCH_EV_BUS_ADDR) == 0x16 &&
                  rdch_get32(hid_evidence.entry[0] + RDCH_EV_STATE) == RDCH_STATE_SERVED,
                  scenario == 0 ?
                  "I2C alternate resources: the second serves in the first pass" :
                  "I2C alternate resources: the second keeps its last attempt across a slow first");
        }
        hid_i2c_stop();
    }
}

static void late_owner_inventory(struct i2c_inventory_entry *buf, int max, u32 owner,
                                 int *total, int *complete)
{
    *complete = fixture_entry.owner != I2C_OWN_UNKNOWN;
    *total = owner == I2C_OWN_ALL || owner == fixture_entry.owner;
    if (max && *total) *buf = fixture_entry;
}

static i2c_handle late_owner_open(const char *path, u32 owner)
{
    (void)path;
    return owner == test_bus.bdf + 1 ? 1 : 0;
}

static int one_served_tpd0(u32 owner, u32 address)
{
    const u8 *entry = hid_evidence.entry[0];
    unsigned i;
    struct rdch_refusal r;
    if (hid_evidence.count != 1 ||
        rdch_get32(entry + RDCH_EV_STATE) != RDCH_STATE_SERVED ||
        rdch_get32(entry + RDCH_EV_PCI_LOC) != owner ||
        rdch_get32(entry + RDCH_EV_BUS_ADDR) != address ||
        strcmp((const char *)entry + RDCH_EV_ACPI_PATH, "TPD0")) return 0;
    for (i = 0; i < RDCH_RF_SLOTS; ++i)
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
            r.step != RDCH_STEP_CLEARED && !strcmp(r.id.acpi_path, "TPD0")) return 0;
    for (i = 0; i < hid_refusal_once.count; ++i)
        if (!strcmp(hid_refusal_once.entry[i].id.acpi_path, "TPD0")) return 0;
    return 1;
}

static void test_i2c_owner_retry(void)
{
    static const char line[] = "i2c: TPD0: ACPI device has no certain owner\n";
    struct i2c_bus_if bus = fixture_bus;
    struct rdch_refusal r;
    unsigned i;
    int resolve;

    bus.inventory = late_owner_inventory;
    bus.open_bus = late_owner_open;
    for (resolve = 0; resolve <= 1; ++resolve) {
        i2c_refusal_fixture();
        fixture_entry.owner = I2C_OWN_UNKNOWN;
        fixture_entry.device.descreg = 1;
        hid_i2c_connect(&bus, hid_test_version);
        for (i = 0; i < 3; ++i) {
            mock_systime += 600;
            hid_i2c_discover();
        }
        check(!hid_refusal_slots.present && !hid_evidence.count && !i2c_lines(line),
              "I2C owner retry: reason 14 stays silent before the last retry");
        if (resolve) {
            fixture_entry.owner = test_bus.bdf + 1;
            seen_client->attach(fixture_entry.owner);
        }
        mock_systime += 600;
        hid_i2c_discover();
        if (resolve) {
            check(one_served_tpd0(test_bus.bdf + 1, 0x15) && !i2c_lines(line),
                  "I2C owner retry: second controller leaves one served device and no refusal");
        } else {
            check(i2c_refusal_at(RDCH_UNKNOWN, 0x15, &r) &&
                  r.reason == RDCH_REASON_ACPI_OWNER_UNCERTAIN && r.attempt == 1 &&
                  hid_evidence.count == 1 && i2c_lines(line) == 1 && !hid_i2c_discovery_due(),
                  "I2C owner retry: still unknown at the last retry records reason 14 once");
            seen_client->attach(test_bus.bdf + 1);
            for (i = 0; i < 4; ++i) {
                mock_systime += 600;
                hid_i2c_discover();
            }
            check(i2c_refusal_at(RDCH_UNKNOWN, 0x15, &r) && r.attempt == 1 &&
                  hid_evidence.count == 1 && i2c_lines(line) == 1,
                  "I2C owner retry: another controller does not repeat the final refusal");
        }
        hid_i2c_stop();
    }
}

static void test_i2c_resume_refusal_clear(void)
{
    struct i2c_bus_if bus = fixture_bus;
    struct rdch_refusal r = {0};
    unsigned i;

    i2c_refusal_fixture();
    bus.xfer = alternate_xfer;
    alternate_held = 1;
    alternate_slow = 0;
    fixture_entry.device.descreg = 1;
    fixture_entry.device.nresource = 2;
    fixture_entry.device.resource[1] = fixture_entry.device.resource[0];
    fixture_entry.device.resource[1].addr = 0x16;
    hid_i2c_connect(&bus, hid_test_version);
    for (i = 0; i < 4; ++i) {
        mock_systime += 600;
        hid_i2c_discover();
    }
    check(i2c_refusal_at(test_bus.bdf, 0x15, &r) &&
          r.reason == RDCH_REASON_HID_SETUP && hid_evidence.count == 1,
          "I2C resume refusal: neither address answers on the first start");
    check(r.hid_ids == RDCH_UNKNOWN && r.hid_version == RDCH_UNKNOWN,
          "I2C refusal ids: unread descriptor leaves both fields unknown");
    r.id.pci_loc = RDCH_UNKNOWN;
    r.id.bus_addr = 0x17;
    r.reason = RDCH_REASON_ACPI_OWNER_UNCERTAIN;
    r.step = RDCH_STEP_ACPI;
    hid_diag_record(&r);
    r.id.bus_addr = 0x18;
    {
        struct hid_i2c_diag_bus unresolved = hid_i2c_diag_bus(I2C_OWN_UNKNOWN, 0, NULL);
        hid_first_refusal_reason(&r.id, r.reason, &unresolved);
    }
    strcpy(r.id.acpi_path, "TPD1");
    hid_diag_record(&r);
    hid_snap_i2c_refuse(hid_snap_i2c_new(&fixture_entry.device, I2C_OWN_UNKNOWN, NULL,
        0x15, 1, NULL, NULL, 0, 0), RDCH_STEP_ACPI, RDCH_REASON_ACPI_OWNER_UNCERTAIN, 0, 0);
    hid_snap_i2c_candidate(&fixture_entry.device, fixture_entry.device.resource[1].path,
                           I2C_OWN_UNKNOWN, 0x16, 1, RDCH_REASON_ACPI_OWNER_UNCERTAIN);
    seen_client->suspend(test_bus.bdf);
    alternate_held = 0;
    seen_client->resume(test_bus.bdf);
    check(one_served_tpd0(test_bus.bdf, 0x16) &&
          i2c_refusal_at(RDCH_UNKNOWN, 0x18, &r) && r.reason == RDCH_REASON_ACPI_OWNER_UNCERTAIN,
          "I2C resume refusal: serving the second address clears every TPD0 refusal and reuses evidence");
    check(!hid_last_refused, "snapshot refusal: resolved owner clears the unresolved capture");
    {
        unsigned taken = 0, unresolved = 0;
        for (i = 0; i < hid_snap_row_count; ++i) {
            const u8 *p = hid_snap_rows[i].entry;
            if (rdch_get32(p + RDCH_SN_INV_ENTRY_KIND) != RDCH_SN_INV_I2C ||
                rdch_get16(p + RDCH_SN_INV_ENTRY_ADDRESS) != 0x16) continue;
            taken += rdch_get32(p + RDCH_SN_INV_ENTRY_OUTCOME) == RDCH_SN_INV_TAKEN;
            unresolved += rdch_get32(p + RDCH_SN_INV_ENTRY_PCI_LOCATION) == I2C_OWN_UNKNOWN;
        }
        check(taken == 1 && !unresolved, "snapshot inventory: resolving ownership replaces the unresolved row");
    }
    hid_i2c_stop();
}

static void test_snapshot_i2c_inventory(void)
{
    struct i2c_bus_if bus = fixture_bus;
    static u8 answer[RDCH_SN_MAX];
    const u8 *p;
    u32 bytes, length;
    unsigned outcomes = 0, row;

    i2c_refusal_fixture();
    bus.xfer = alternate_xfer;
    alternate_held = alternate_slow = 0;
    fixture_entry.device.descreg = 1;
    fixture_entry.device.nresource = 2;
    fixture_entry.device.resource[1] = fixture_entry.device.resource[0];
    fixture_entry.device.resource[1].addr = 0x16;
    hid_i2c_connect(&bus, hid_test_version);
    for (row = 0; row < hid_snap_row_count; ++row) {
        p = hid_snap_rows[row].entry;
        if (rdch_get32(p + RDCH_SN_INV_ENTRY_PCI_LOCATION) != test_bus.bdf) continue;
        if (rdch_get16(p + RDCH_SN_INV_ENTRY_ADDRESS) == 0x15 &&
            rdch_get32(p + RDCH_SN_INV_ENTRY_OUTCOME) == RDCH_SN_INV_NOT_TAKEN) outcomes |= 1;
        if (rdch_get16(p + RDCH_SN_INV_ENTRY_ADDRESS) == 0x16 &&
            rdch_get32(p + RDCH_SN_INV_ENTRY_OUTCOME) == RDCH_SN_INV_TAKEN) outcomes |= 2;
    }
    check(outcomes == 3, "snapshot inventory: both attempted resource addresses are retained");
    for (row = 1; row <= 9; ++row) seen_client->attach(test_bus.bdf + row);
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_PLATFORM, &length);
    check(p && rdch_get32(p + RDCH_SN_PLAT_CONTROLLERS) == 10 &&
          rdch_get32(p + RDCH_SN_PLAT_CLAIMED) == 9,
          "snapshot inventory: owner limit leaves the tenth announcement unclaimed");
    hid_i2c_stop();
}

static int alternate_mode_xfer(i2c_handle h, int addr, const u8 *w, int wn,
                               u8 *r, int rn)
{
    if (addr == 0x15 || alternate_held) return alternate_xfer(h, addr, w, wn, r, rn);
    return reject_mode_xfer(h, 0x15, w, wn, r, rn);
}

static void test_i2c_alternate_fallback(void)
{
    struct i2c_bus_if bus = fixture_bus;
    struct rdch_refusal r = {0};
    unsigned i;
    const u8 *raw = hid_evidence.entry[0];

    i2c_refusal_fixture();
    bus.xfer = alternate_mode_xfer;
    alternate_held = 1;
    alternate_slow = 0;
    fixture_entry.device.descreg = 1;
    fixture_entry.device.nresource = 2;
    fixture_entry.device.resource[1] = fixture_entry.device.resource[0];
    fixture_entry.device.resource[1].addr = 0x16;
    hid_i2c_connect(&bus, hid_test_version);
    for (i = 0; i < 4; ++i) {
        mock_systime += 600;
        hid_i2c_discover();
    }
    check(i2c_refusal_at(test_bus.bdf, 0x15, &r) && r.reason == RDCH_REASON_HID_SETUP,
          "I2C alternate fallback: the first start records a setup refusal");
    r.id.pci_loc = test_bus.bdf + 1;
    hid_diag_record(&r);
    r.id.pci_loc = RDCH_UNKNOWN;
    r.id.bus_addr = 0x17;
    hid_diag_record(&r);
    r.id.bus_addr = 0x18;
    r.reason = RDCH_REASON_ACPI_OWNER_UNCERTAIN;
    r.step = RDCH_STEP_ACPI;
    hid_diag_record(&r);
    seen_client->suspend(test_bus.bdf);
    alternate_held = 0;
    seen_client->resume(test_bus.bdf);
    check(hid_evidence.count == 1 && rdch_get32(raw + RDCH_EV_BUS_ADDR) == 0x16 &&
          rdch_get32(raw + RDCH_EV_STATE) == RDCH_STATE_FALLBACK &&
          i2c_refusal_at(test_bus.bdf, 0x15, &r) && r.step == RDCH_STEP_CLEARED &&
          i2c_refusal_at(test_bus.bdf, 0x16, &r) && r.reason == RDCH_REASON_DEVICE_MODE &&
          (r.flags & RDCH_RF_F_FALLBACK) &&
          i2c_refusal_at(test_bus.bdf + 1, 0x15, &r) && r.reason == RDCH_REASON_HID_SETUP &&
          i2c_refusal_at(RDCH_UNKNOWN, 0x17, &r) && r.reason == RDCH_REASON_HID_SETUP &&
          i2c_refusal_at(RDCH_UNKNOWN, 0x18, &r) && r.step == RDCH_STEP_CLEARED &&
          hid_refusal_once.count == 3,
          "I2C alternate fallback: clears old setup and keeps current mode refusal");
    hid_i2c_stop();
}

static void test_i2c_descriptor_refusal_ids(void)
{
    struct rdch_refusal r;

    i2c_refusal_fixture();
    fixture_entry.device.descreg = 1;
    fixture_bad_report = 1;
    hid_i2c_connect(&fixture_bus, hid_test_version);
    check(i2c_refusal_at(test_bus.bdf, 0x15, &r) && r.reason == RDCH_REASON_HID_SETUP &&
          r.hid_ids == 0x123406CBUL && r.hid_version == 0x0234,
          "I2C refusal ids: report descriptor failure preserves HID vendor, product and version");
    fixture_bad_report = 0;
    hid_i2c_stop();
}

static void test_i2c_retry_exhaustion(void)
{
    static const struct {
        const char *name, *text;
        unsigned step, reason;
        u32 detail;
        s32 result;
    } cases[] = {
        { "open_bus", "controller does not open", RDCH_STEP_CONTROLLER,
          RDCH_REASON_CONTROLLER_OPEN, 0, 0 },
        { "HID descriptor with hint", "HID device setup failed", RDCH_STEP_IDENTIFY,
          RDCH_REASON_HID_SETUP, 7, I2C_XFER_BUSY },
        { "HID descriptor without hint", "HID device setup failed", RDCH_STEP_IDENTIFY,
          RDCH_REASON_HID_SETUP, 7, I2C_XFER_BUSY },
        { "power command", "HID device setup failed", RDCH_STEP_IDENTIFY,
          RDCH_REASON_HID_SETUP, 1, I2C_XFER_BUSY },
        { "reset command", "no answer to the reset", RDCH_STEP_POWER,
          RDCH_REASON_HID_RESET, 0, 0 },
        { "reset reply", "no answer to the reset", RDCH_STEP_POWER,
          RDCH_REASON_HID_RESET, 0, 0 },
        { "report descriptor", "HID device setup failed", RDCH_STEP_IDENTIFY,
          RDCH_REASON_HID_SETUP, 3, I2C_XFER_BUSY },
        { "touch mode", "HID device setup failed", RDCH_STEP_IDENTIFY,
          RDCH_REASON_HID_SETUP, 4, I2C_IF_NOT_READY },
        { "setup allocation", "HID device setup failed", RDCH_STEP_IDENTIFY,
          RDCH_REASON_HID_SETUP, 6, (s32)RDCH_UNKNOWN }
    };
    static struct i2c_bus_if bus;
    unsigned i, recover, j;

    bus = fixture_bus;
    bus.open_bus = retry_test_open;
    bus.xfer = retry_test_xfer;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        for (recover = 0; recover < 2; ++recover) {
            unsigned records = 0, served = 0;
            int record_ok = 0;
            char message[100], line[100];
            const char *logged;

            reset_mocks();
            hid_test_clear_diag();
            hid_log_init(RDCH_LEVEL_NORMAL);
            touch_device = 1;
            touch_only = i == RETRY_TOUCH_MODE;
            pci_live[0] = 1;
            i2c_revoked = 0;
            fixture_total = fixture_complete = 1;
            memset(&fixture_entry, 0, sizeof(fixture_entry));
            fixture_entry.owner = test_bus.bdf;
            fixture_entry.device.nresource = 1;
            fixture_entry.device.resource[0].addr = 0x15;
            strcpy(fixture_entry.device.resource[0].path, "I2C0");
            strcpy(fixture_entry.device.seg, "TPD1");
            strcpy(fixture_entry.device.hid, "PNP0C50");
            fixture_entry.device.descreg = i == RETRY_NO_HINT ? 0xFFFF : 1;
            if (i == RETRY_HINT) {
                fixture_entry.device.nresource = 2;
                fixture_entry.device.resource[1].addr = 0x16;
                strcpy(fixture_entry.device.resource[1].path, "I2C0");
            }
            retry_failure = (enum retry_failure)i;
            fail_retry_setup = 1;
            fail_i2c_alloc_size = i == RETRY_ALLOCATION ? 42 : 0;
            retry_failures = 0;
            hid_i2c_core_start();
            check(!hid_i2c_connect(&bus, HID_PLAT_INTREE_I2C_MIN_VERSION),
                  "I2C retry exhaustion: connects to the fixture");
            for (j = 0; j < 7; ++j) {
                if (j == 3) {
                    check(!hid_refusal_slots.present,
                          "I2C retry exhaustion: no refusal before the final retry");
                    fail_retry_setup = !recover;
                    if (recover) fail_i2c_alloc_size = 0;
                }
                mock_systime += 600;
                hid_i2c_discover();
            }
            if (i == RETRY_HINT || i == RETRY_NO_HINT) {
                const struct hid_i2c_snapshot *failed = hid_last_refused;
                check(recover ? !failed : failed &&
                      rdch_get32(failed->refused + RDCH_SN_REF_REASON) == RDCH_REASON_HID_SETUP &&
                      rdch_get32(failed->refused + RDCH_SN_REF_DETAIL) == 7,
                      "snapshot retry: block 23 records only terminal descriptor busy");
            }
            if (!recover && (i == RETRY_RESET_READ || i == RETRY_ALLOCATION)) {
                const struct hid_i2c_snapshot *failed = hid_last_refused;
                check(failed && failed->report_bytes == RDCH_SN_DESC_DATA &&
                      rdch_get32(failed->descriptor + RDCH_SN_DESC_DECLARED) != 0 &&
                      !rdch_get32(failed->descriptor + RDCH_SN_DESC_FLAGS) &&
                      !rdch_get32(failed->descriptor + RDCH_SN_DESC_STATUS),
                      "snapshot setup failure keeps the declared length when no report was read");
            }
            if (!recover && i != RETRY_HINT && i != RETRY_NO_HINT) hid_i2c_core_start();
            for (j = 0; j < RDCH_RF_SLOTS; ++j) {
                struct rdch_refusal r;
                if (!(hid_refusal_slots.present & (1U << j)) ||
                    rdch_refusal_read(&r, hid_refusal_slots.record[j], RDCH_RF_SIZE) != RDCH_READ_OK)
                    continue;
                ++records;
                record_ok = r.id.function == RDCH_FN_I2CHID && r.id.pci_loc == test_bus.bdf &&
                            r.id.bus_addr == 0x15 && !strcmp(r.id.acpi_path, "TPD1") &&
                            !strcmp(r.id.pnp_hid, "PNP0C50") && r.reason == cases[i].reason &&
                            r.step == cases[i].step && r.attempt == 1 && r.detail == cases[i].detail &&
                            (s32)r.detail2 == cases[i].result &&
                            (i != RETRY_RESET_READ ||
                             (r.waited_ms >= 10 && r.wait_limit_ms == 1000));
            }
            for (j = 0; j < hid_evidence.count; ++j)
                if (rdch_get32(hid_evidence.entry[j] + RDCH_EV_STATE) == RDCH_STATE_SERVED)
                    ++served;
            sprintf(line, "i2c: TPD1: %s\n", cases[i].text);
            logged = pnp_findstr(hid_log_head()->text, line);
            sprintf(message, "I2C retry exhaustion: %s %s", cases[i].name,
                    recover ? "recovers without a refusal" : "records one final refusal");
            check(recover ? !records && !logged && served == 1 &&
                  retry_failures == (i == RETRY_HINT ? 8 : 4) :
                  records == 1 && record_ok && !served && retry_failures == (i == RETRY_HINT ? 10 : 5) &&
                  logged && !pnp_findstr(logged + 1, line), message);
            hid_i2c_stop();
        }
    }
    fail_i2c_alloc_size = 0;
    touch_device = touch_only = fail_retry_setup = 0;
}

static void *unload_touch_state, *unload_touch_context;
static TOUCHHOST_SINK unload_touch_sink;
static int unload_touch_capture, unload_touch_ctrl;

int i2c_stub_TouchHostInit(void *state, const unsigned char *rd, int rdlen,
                  const struct tw_config *cfg, TOUCHHOST_SINK sink, void *ctx,
                  unsigned char *mode, int max, unsigned char *id)
{
    int result = fixture_touch_init(state, rd, rdlen, cfg, sink, ctx, mode, max, id);
    if (unload_touch_capture && result > 0) {
        unload_touch_state = state;
        unload_touch_context = ctx;
        unload_touch_sink = sink;
    }
    return result;
}

static void unload_touch_key(int make)
{
    struct touchhost_event event = {0};

    event.kind = TOUCHHOST_KEY;
    event.data.key.scan = 0x1D;
    event.data.key.make = make;
    unload_touch_ctrl = make;
    unload_touch_sink(unload_touch_context, &event);
}

/* The stub host maps nothing: capture has its own fixtures (tvxdcal.c). */
void i2c_stub_TouchHostSetGate(void *state, TOUCHHOST_GATE gate, void *ctx)
{ (void)state; (void)gate; (void)ctx; }
int i2c_stub_TouchHostSetFit(void *state, const struct rdch_cal_record *record)
{ (void)state; (void)record; return 1; }
void i2c_stub_TouchHostRelease(void *state) { (void)state; }

void i2c_stub_TouchHostReset(void *state)
{
    if (state == unload_touch_state) {
        if (unload_touch_ctrl) unload_touch_key(0);
        unload_touch_state = NULL;
    }
    fixture_touch_reset(state);
}

static void test_hid_unload_touch_ctrl(void)
{
    unsigned keys;
    int global, priority, timers, sleeps;
    u32 result;

    reset_mocks();
    hid_test_clear_diag();
    touch_reset_counters();
    static_boot = deferred_boot = shutting_down = hid_exit_closed = 0;
    hid_unloading = 0;
    serial_exit = SERIAL_RUNNING;
    dyn_state = DYN_NEW;
    check(!vxd_control(0x1B, VMH, 0, 0, 0), "unload Ctrl: dynamic load");
    hid_cancel_arrival();
    hid_i2c_closing = 0;
    mock_init_state = 0x20000000UL;
    mock_systime_step = tsc_per_ms = tsc_per_us = 0;
    fail_i2c_alloc_size = 0;
    mock_key_limit = 64;
    mock_key_timeout = 0;
    keyq_head = keyq_tail = key_timer = ev_pending = mock_global_queued = 0;
    poll_timer = m_pending = mcb_sel = 0;

    close_bus = fixture_bus;
    close_bus.inventory = close_inventory;
    close_bus.open_bus = close_open;
    close_bus.xfer = close_xfer;
    close_bus.gpio_get = close_gpio;
    close_point = CLOSE_SETUP;
    close_kind = CLOSE_SCREEN;
    close_target = close_armed = close_shutdown_done = 0;
    close_nowners = 1;
    close_blocked = close_polling = wait_registration = 0;
    unload_touch_capture = 1;
    hid_i2c_core_start();
    check(!hid_i2c_connect(&close_bus, HID_PLAT_INTREE_I2C_MIN_VERSION) && unload_touch_state,
          "unload Ctrl: I2C attached a touch host");
    unload_touch_capture = 0;
    if (unload_touch_state) unload_touch_key(1);
    dispatch_events();
    check(unload_touch_ctrl && mock_last_key == 0x1D && !ev_pending,
          "unload Ctrl: VKD received the make and the host still holds Ctrl");

    keys = n_keys;
    global = n_global_event;
    priority = n_priority_event;
    timers = n_set_timeout;
    plat_mouse(3, 4, 0, 0, 0);
    sleeps = close_sleeps[0];
    deferred_busy_left = 1;
    deferred_busy_calls = deferred_elapsed = 0;
    result = vxd_control(0x1C, VMH, 0, 0, 0);
    check(!result && deferred_busy_calls == 1 && close_sleeps[0] == sleeps + 1,
          "I2C sleep: dynamic unload retries a busy idle device");
    deferred_busy_left = deferred_busy_calls = 0;
    check(!result && !hid_i2c_connected() && !unload_touch_ctrl &&
          n_keys == keys + 1 && mock_last_key == 0x9D && keyq_head == keyq_tail,
          "unload Ctrl: successful exit delivers the release directly to VKD");
    check(!ev_pending && !m_pending && !key_timer && !mock_global_queued && !mock_key_timeout &&
          n_global_event == global && n_priority_event == priority && n_set_timeout == timers &&
          !m_dx && !m_dy,
          "unload Ctrl: successful exit leaves no queued callback, timer or motion");

    ev_pending = mock_global_queued = m_dx = m_dy = 0;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && dyn_state == DYN_INIT && !hid_exit_closed,
          "unload Ctrl: the dynamic load entry reopens callback admission");
    hid_cancel_arrival();
    hid_i2c_core_start();
    check(!hid_i2c_connect(&close_bus, HID_PLAT_INTREE_I2C_MIN_VERSION),
          "unload Ctrl: the reloaded driver can connect again");
    vxd_control(0x06, VMH, 0, 0, 0);
}

static int mouse_route_register(const struct i2c_client *client)
{
    (void)client;
    return 0;
}

static void mouse_route_setup(void)
{
    static struct i2c_bus_if bus;

    reset_mocks();
    hid_test_clear_diag();
    static_boot = deferred_boot = hid_exit_closed = 0;
    hid_mouse_selection = HID_MOUSE_UNKNOWN;
    hid_foreign_mouse_logged = 0;
    dyn_state = DYN_NEW;
    pnp_init();
    check(!vxd_control(0x00, VMH, 0, 0, 0), "mouse route: critical init");
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    hid_test_version = HID_PLAT_INTREE_I2C_MIN_VERSION;
    bus = fixture_bus;
    bus.register_client = mouse_route_register;
    hid_test_bus = &bus;
    mock_open_fail = 0;
}

static void test_hid_dynamic_load(void)
{
    enum { PLAT_PRESENT, PLAT_LATE, DEVNODE_FIRST, DEVNODE_FIRST_ALLOC_FAIL,
           NODE_UNSTARTED, NODE_REFUSED, REFRESH_FIRST,
           POLL_REFUSED_95, POLL_REFUSED_98, POLL_EXHAUSTED,
           PLAT_ABSENT, PLAT_NO_BUS, ALL_DECLINED, NODE_AFTER_IDLE, PLAT_AFTER_REFUSAL };
    struct rdch_refusal r;
    unsigned mode, round;

    for (mode = PLAT_PRESENT; mode <= PLAT_AFTER_REFUSAL; ++mode) {
        int init, scans, regs;
        unsigned lookups;
        int poll_fail = mode >= POLL_REFUSED_95 && mode <= POLL_EXHAUSTED;
        int early_node = mode >= DEVNODE_FIRST && mode <= NODE_REFUSED;

        mouse_route_setup();
        hid_cancel_arrival();
        hid_i2c_stop();
        pnp_init();
        cb = NULL;
        core_up = started = poll_timer = poll_suspended = 0;
        mock_hid_core_start = 1;
        mock_version = mode == PLAT_PRESENT || mode == POLL_REFUSED_95 ? 0x400 : 0x40A;
        mock_init_state = 0x40000000UL;
        hid_test_bus = &fixture_bus;
        fixture_total = 0;
        fixture_complete = 1;
        wait_registration = fixture_addref_error = 0;
        if (mode == PLAT_LATE || mode == PLAT_ABSENT || mode == NODE_AFTER_IDLE) mock_plat_ddb = 0;
        if (mode == PLAT_LATE) fail_arrival_once = 1;
        if (mode == PLAT_NO_BUS) hid_test_caps = PLAT_CAP_VALID;
        init = n_core_init;
        scans = inventory_calls;
        regs = registrations;
        lookups = hid_test_plat_lookups;
        check(!vxd_control(0x1B, VMH, 0, 0, 0) &&
              (mode == PLAT_LATE ? mock_retry_timer != NULL : hid_arrival_priority) &&
              hid_test_plat_lookups == lookups && n_core_init == init,
              "dynamic load: queues the pairing check without running it inline");
        check(vxd_control(0x1C, VMH, 0, 0, 0) == 1,
              "dynamic load: queued priority work or startup retry vetoes exit");
        if (mode == PLAT_LATE) fire_hid_retry();
        if (early_node) {
            mock_new_id = mode == NODE_REFUSED ? "ACPI\\PNP0F03" : "ACPI\\PNP0303";
            check(vxd_control(0x22, 2, 0, 0, 0) == CR_SUCCESS,
                  "dynamic load: Configuration Manager registers an RDCHID devnode");
            mock_new_id = NULL;
        }
        if (mode == DEVNODE_FIRST || mode == DEVNODE_FIRST_ALLOC_FAIL) {
            check(vxd_cmconfig(CONFIG_START, 0, 2, 0, 0) == CR_SUCCESS &&
                  vxd_core_up() && n_core_init == init + 1 &&
                  !hid_i2c_connected() && registrations == regs,
                  "dynamic load: CONFIG_START supplies the core for deferred pairing");
        } else if (mode == NODE_REFUSED) {
            hid_mouse_selection = HID_MOUSE_RDC;
            strcpy(mock_mouse_loader, "RDCHID.VXD");
            check(vxd_cmconfig(CONFIG_START, 0, 2, 0, 0) == CR_FAILURE &&
                  !pnp_has_start_owner() && n_core_init == init,
                  "dynamic load: mouse CONFIG_START without a PM client refuses before core start");
        } else if (mode == REFRESH_FIRST) {
            check(hid_coexist_refresh() && hid_dynamic_start && hid_arrival_priority &&
                  !hid_i2c_connected() && registrations == regs && n_core_init == init &&
                  vxd_control(0x1C, VMH, 0, 0, 0) == 1,
                  "dynamic load: an intervening refresh preserves startup and defers pairing");
        }
        if (mode == PLAT_ABSENT) {
            hid_arrival_priority = 0;
            mock_context = 2;
            hid_dispatch_arrival();
            mock_context = 0;
            check(mock_arrival_appy && vxd_control(0x1C, VMH, 0, 0, 0) == 1,
                  "dynamic load: pending Appy pairing vetoes exit");
        }
        if (mode == DEVNODE_FIRST_ALLOC_FAIL || mode == PLAT_AFTER_REFUSAL) {
            fail_appy = thk_hid_arrival_appy;
            mock_retry_timeout_fail = 1;
        }
        mock_poll_fail = poll_fail;
        dispatch_events();
        if (mode == PLAT_AFTER_REFUSAL) {
            check(hid_start_refused && !hid_dynamic_core && !vxd_core_up() &&
                  !pnp_has_start_owner() && !hid_arrival_work_pending() &&
                  !hid_arrival_priority && !mock_arrival_appy && !mock_retry_timer &&
                  !hid_i2c_connected() && registrations == regs && inventory_calls == scans &&
                  i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
                  r.reason == RDCH_REASON_NO_RESOURCES && r.step == RDCH_STEP_SYSTEM &&
                  hid_snap_platform[RDCH_SN_PLAT_PAIRING / 4] == RDCH_REASON_NO_RESOURCES,
                  "dynamic load: terminal reason 61 leaves no pending startup");
            fail_appy = NULL;
            mock_retry_timeout_fail = 0;
            hid_plat_arrived(mock_plat_ddb);
            check(hid_dynamic_start && !hid_start_refused && !hid_arrival_rounds,
                  "dynamic load: PLAT re-arrival opens a fresh startup window");
            dispatch_events();
        }
        if (mode == DEVNODE_FIRST_ALLOC_FAIL) {
            check(vxd_core_up() && pnp_has_start_owner() && hid_arrival_work_pending() &&
                  !hid_arrival_priority && !mock_arrival_appy && !mock_retry_timer &&
                  !hid_i2c_connected() && registrations == regs && inventory_calls == scans,
                  "dynamic load: PnP core keeps pending pairing when both allocations fail");
            fail_appy = NULL;
            mock_retry_timeout_fail = 0;
            for (round = 0; round < 4; ++round) {
                fire_timer();
                dispatch_events();
            }
        }
        if (poll_fail) {
            check(hid_dynamic_start && mock_retry_timer && !hid_i2c_connected() &&
                  n_core_init == init && !vxd_core_up() &&
                  i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
                  r.reason == RDCH_REASON_NO_RESOURCES &&
                  vxd_control(0x1C, VMH, 0, 0, 0) == 1,
                  "dynamic load: a refused poll timer leaves startup pending and vetoes exit");
            if (mode == POLL_EXHAUSTED) {
                for (round = 0; round < HID_ARRIVAL_LOOKUPS; ++round) {
                    fire_hid_retry();
                    dispatch_events();
                }
                check(!hid_dynamic_start && !mock_retry_timer && !poll_timer &&
                      !hid_arrival_priority && !mock_arrival_appy && !hid_i2c_connected() &&
                      n_core_init == init && i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
                      r.reason == RDCH_REASON_NO_RESOURCES &&
                      hid_snap_platform[RDCH_SN_PLAT_PAIRING / 4] == RDCH_REASON_NO_RESOURCES,
                      "dynamic load: exhausted startup stays refused without scheduling more work");
            } else {
                mock_poll_fail = 0;
                fire_hid_retry();
                dispatch_events();
            }
            mock_poll_fail = 0;
        }
        if (mode == PLAT_ABSENT || mode == PLAT_LATE || mode == NODE_AFTER_IDLE) {
            check(!hid_i2c_connected() && n_core_init == init + 1 &&
                  i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
                  r.reason == RDCH_REASON_PLATFORM_ABSENT,
                  "dynamic load: missing PLAT records the platform-absent reason");
            for (round = hid_arrival_rounds; round < HID_ARRIVAL_LOOKUPS; ++round) {
                fire_hid_retry();
                dispatch_events();
            }
            check(!poll_timer && poll_suspended && !vxd_core_up() &&
                  !mock_retry_timer && !hid_i2c_connected(),
                  "dynamic load: absent PLAT at the lookup bound quiesces the standalone core");
            if (mode == PLAT_LATE) {
                mock_plat_ddb = (u32)hid_test_plat;
                hid_plat_arrived(mock_plat_ddb);
                check(hid_coexist_refresh() && !hid_i2c_connected() &&
                      hid_dynamic_start && !vxd_core_up(),
                      "dynamic load: a refresh defers pairing until the late PLAT restart");
                dispatch_events();
            }
        }
        if (mode == ALL_DECLINED) {
            check(vxd_core_up() && hid_i2c_connected(),
                  "dynamic load: deferred startup pairs before the functions are declined");
            hid_settings_off = (1U << HID_FUNCTIONS) - 1;
            check(hid_coexist_refresh(), "dynamic load: refresh applies the declined functions");
            check(!poll_timer && poll_suspended && !vxd_core_up() &&
                  !hid_i2c_connected() && n_core_init == init + 1,
                  "dynamic load: all functions declined quiesces the standalone core");
        }
        if (mode == PLAT_NO_BUS) {
            check(hid_coexist_allowed(HID_PS2) && !pnp_has_start_owner() && !mcb_sel &&
                  !poll_timer && poll_suspended && !hid_i2c_connected() &&
                  !mock_retry_timer && n_core_init == init + 1 && registrations == regs &&
                  hid_last_refusal[HID_I2C].hold == HID_I2C_HOLD_NO_BUS &&
                  i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
                  r.reason == RDCH_REASON_PLATFORM_INPUT_ACTIVE,
                  "dynamic load: present PLAT without BUS leaves no running function");
        }
        if (mode == PLAT_ABSENT || mode == PLAT_NO_BUS || mode == ALL_DECLINED ||
            mode == POLL_EXHAUSTED) {
            thk_hid_diag();
            run_diag_appy();
            check(!vxd_control(0x1C, VMH, 0, 0, 0) && !hid_i2c_connected(),
                  "dynamic load: quiescent image accepts 1Ch");
        } else if (mode == NODE_AFTER_IDLE) {
            mock_new_id = "ACPI\\PNP0303";
            check(vxd_control(0x22, 2, 0, 0, 0) == CR_SUCCESS &&
                  vxd_cmconfig(CONFIG_START, 0, 2, 0, 0) == CR_SUCCESS &&
                  pnp_has_start_owner() && vxd_core_up() && n_core_init == init + 1,
                  "dynamic load: CONFIG_START resumes the idle core with PLAT still absent");
            mock_new_id = NULL;
            vxd_control(0x05, VMH, 0, 0, 0);
            vxd_control(0x06, VMH, 0, 0, 0);
        } else {
            check(hid_i2c_connected() && registrations == regs + 1 &&
                  vxd_core_up() && n_core_init == init + 1 && inventory_calls > scans,
                  "dynamic load: client registers and the ready core scans its inventory");
            if (poll_fail)
                check(!hid_dynamic_start && !mock_retry_timer &&
                      !hid_snap_platform[RDCH_SN_PLAT_PAIRING / 4],
                      "dynamic load: successful retry clears the startup refusal");
            if (mode == PLAT_PRESENT) {
                mock_new_id = "ACPI\\PNP0303";
                check(vxd_control(0x22, 2, 0, 0, 0) == CR_SUCCESS,
                      "dynamic load: a devnode registers after deferred startup");
                mock_new_id = NULL;
            }
            if (mode == PLAT_PRESENT || mode == NODE_UNSTARTED || mode == NODE_REFUSED) {
                if (mode == NODE_REFUSED) {
                    mcb_sel = 7;
                    mock_kbc_begin = 0;
                }
                check(vxd_cmconfig(CONFIG_START, 0, 2, 0, 0) == CR_SUCCESS &&
                      pnp_has_start_owner() && n_core_init == init + 1,
                      "dynamic load: a later CONFIG_START reuses the core");
                mcb_sel = 0;
            }
            check(vxd_control(0x1C, VMH, 0, 0, 0) == 1,
                  "dynamic load: running poll timer still vetoes exit");
            vxd_control(0x05, VMH, 0, 0, 0);
            vxd_control(0x06, VMH, 0, 0, 0);
        }
        mock_hid_core_start = 0;
        mock_mouse_loader[0] = 0;
    }
}

static void test_hid_start_wakeup_failure(void)
{
    struct rdch_refusal r;
    unsigned failure, adds, releases;
    int init, regs;

    mouse_route_setup();
    init = n_core_init;
    mock_priority_fail = mock_retry_timeout_fail = 1;
    check(vxd_control(0x1B, VMH, 0, 0, 0) == 1 &&
          dyn_state == DYN_NEW && bss_pending && pnp_shutting_down() &&
          !hid_arrival_work_pending() && !hid_arrival_priority && !mock_retry_timer &&
          !hid_diag_pending() && !poll_timer && n_core_init == init,
          "dynamic load: both initial allocations fail and initialization unwinds");

    mock_retry_timeout_fail = 0;
    hid_test_bus = &fixture_bus;
    adds = image_adds;
    releases = image_releases;
    regs = registrations;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && !hid_arrival_priority && mock_retry_timer,
          "dynamic load: another load can arm the fallback timeout");
    check(hid_coexist_refresh() && hid_dynamic_start && mock_retry_timer &&
          !vxd_core_up() && !hid_i2c_connected() && registrations == regs && image_adds == adds,
          "dynamic load: refresh before retry leaves the client and image reference untouched");
    mock_retry_timeout_fail = 1;
    fire_hid_retry();
    check(hid_arrival_rounds == 1 && !hid_arrival_work_pending() &&
          !hid_arrival_priority && !mock_retry_timer && !poll_timer && n_core_init == init &&
          i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
          r.reason == RDCH_REASON_NO_RESOURCES && r.step == RDCH_STEP_SYSTEM &&
          hid_snap_platform[RDCH_SN_PLAT_PAIRING / 4] == RDCH_REASON_NO_RESOURCES,
          "dynamic load: both retry allocations fail and record terminal reason 61");
    check(!hid_i2c_connected() && registrations == regs &&
          image_adds == adds && image_releases == releases,
          "dynamic load: retry allocation failure leaves no client or PLAT image reference");
    mock_priority_fail = mock_retry_timeout_fail = 0;
    dispatch_events();
    thk_hid_diag();
    run_diag_appy();
    check(!vxd_control(0x1C, VMH, 0, 0, 0),
          "dynamic load: terminal allocation failure allows unload");

    for (failure = 0; failure < 2; ++failure) {
        mouse_route_setup();
        mock_version = 0x40A;
        mock_init_state = 0x40000000UL;
        check(!vxd_control(0x1B, VMH, 0, 0, 0) && hid_arrival_priority,
              "dynamic load: admitted startup has priority work");
        if (failure == 0) fail_appy = thk_hid_arrival_appy;
        else mock_poll_fail = 1;
        mock_retry_timeout_fail = 1;
        dispatch_events();
        check(hid_start_refused && !hid_arrival_work_pending() && !hid_arrival_priority &&
              !mock_arrival_appy && !hid_retry_timer && !mock_retry_timer && !poll_timer &&
              !vxd_core_up() && !hid_i2c_connected() && n_core_init == init &&
              i2c_refusal_at(RDCH_UNKNOWN, RDCH_UNKNOWN, &r) &&
              r.reason == RDCH_REASON_NO_RESOURCES && r.step == RDCH_STEP_SYSTEM &&
              hid_snap_platform[RDCH_SN_PLAT_PAIRING / 4] == RDCH_REASON_NO_RESOURCES,
              failure == 0 ? "dynamic load: Appy and timeout refusals end startup" :
                             "dynamic load: failed core start and retry timeout end startup");
        fail_appy = NULL;
        mock_poll_fail = mock_retry_timeout_fail = 0;
        thk_hid_diag();
        run_diag_appy();
        check(!vxd_control(0x1C, VMH, 0, 0, 0),
              "dynamic load: terminal refusal allows 1Ch after diagnostics drain");
    }
}

static void test_hid_ps2_start_ambiguity(void)
{
    struct pnode *p;
    char ring[1024];
    rdch_u32 bytes;
    unsigned commands;
    u32 release_slot;
    int begins, released;

    mouse_route_setup();
    vxd_control(0x1B, VMH, 0, 0, 0);
    hid_cancel_arrival();
    hid_mouse_selection = HID_MOUSE_RDC;
    strcpy(mock_mouse_loader, "RDCHID.VXD");
    mock_mouse_selection = "rdcmou.drv";
    mcb_sel = 7;
    ps2_owner = ps2_managed = 0;
    p = pnp_node_alloc();
    p->dn = 1;
    p->kind = PK_INPUT;
    strcpy(p->id, "ACPI\\PNP0F03");
    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_DIAG);
    hid_diag_ready = 1;

    mock_kbc_begin = -2;
    begins = n_kbc_begin;
    released = n_force_default;
    commands = mock_ps2_aux_commands;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_FAILURE &&
          n_kbc_begin == begins + 2 && mock_ps2_aux_commands == commands,
          "PS/2 ambiguity: CONFIG_START declines before programming the device");
    check(!p->started && !ps2_owner && !ps2_status() && !ps2_held() &&
          n_force_default == released + 1,
          "PS/2 ambiguity: CONFIG_START returns the IRQ and removes the BIOS hook");
    check(!hid_refusal_slots.present && !hid_refusal_slots.dirty &&
          !hid_diag_pending() && !diag_events && !diag_writes,
          "PS/2 ambiguity: CONFIG_START records no refusal");
    hid_log_copy(ring, sizeof(ring) - 1, &bytes);
    ring[bytes] = 0;
    check(!pnp_findstr(ring, "ps2: no keyboard controller"),
          "PS/2 ambiguity: CONFIG_START emits no missing-controller message");

    mock_kbc_begin = 0;
    mock_kbc_ambiguous = 1;
    begins = n_kbc_begin;
    check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS &&
          n_kbc_begin == begins + 2 && p->started && ps2_owner == p->dn &&
          ps2_status() && ps2_held(),
          "PS/2 ambiguity: CONFIG_START succeeds after one ambiguous read");
    begins = n_kbc_begin;
    released = n_mouse_reset;
    aux_release_mask = aux_release_begins = -1;
    m_ps2_buttons = m_buttons = m_bq_last = 1;
    release_slot = m_bq_head;
    mcb_sel = 0;
    mock_kbc_ambiguous = 1;
    check(vxd_cmconfig(DDK_CONFIG_REMOVE, 0, p->dn, 0, 0) == CR_SUCCESS &&
          n_kbc_begin == begins + 2 && n_mouse_reset == released + 1 &&
          !ps2_owner && !ps2_held(),
          "PS/2 ambiguity: release retries once before resetting the device");
    check(!mock_pad_off_masked, "PS/2 release: engine cleanup runs with interrupts enabled");
    check(!m_ps2_buttons && !m_buttons && !aux_release_mask && aux_release_begins == begins &&
          m_bq_head == (release_slot + 1) % MBQLEN && !m_bq[release_slot],
          "PS/2 release: the held button is released before locking the controller");
    mcb_sel = 7;

    ps2_managed = 0;
    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_DIAG);
    hid_diag_ready = 1;
    mock_kbc_ambiguous = 2;
    begins = n_kbc_begin;
    released = n_force_default;
    register_ps2();
    hid_log_copy(ring, sizeof(ring) - 1, &bytes);
    ring[bytes] = 0;
    check(n_kbc_begin == begins + 2 && n_force_default == released + 1 &&
          !ps2_held() && !hid_refusal_slots.present && !hid_diag_pending() &&
          !pnp_findstr(ring, "ps2: no keyboard controller"),
          "PS/2 ambiguity: standalone registration rolls back without a refusal or message");
    check(!register_ps2() && n_kbc_begin == begins + 3 && ps2_status() && ps2_held(),
          "PS/2 ambiguity: standalone registration can retry");

    mcb_sel = 0;
    vxd_control(0x06, VMH, 0, 0, 0);
    hid_test_clear_diag();
    mock_mouse_selection = NULL;
    mock_mouse_loader[0] = 0;
}

static void test_hid_arrival_recovery(void)
{
    unsigned i, calls;

    for (i = 0; i < 6; ++i) {
        mouse_route_setup();
        check(!vxd_control(0x1B, VMH, 0, 0, 0), "HID arrival: initialize the test image");
        hid_cancel_arrival();
        hid_test_clear_diag();
        calls = hid_test_calls;
        if (i == 0) {
            hid_plat_arrived(mock_plat_ddb);
            mock_plat_ddb = 0;
            dispatch_events();
            check(hid_test_calls == calls && !hid_i2c_connected(),
                  "HID arrival: unloading PLAT before dispatch makes no service call");
        } else {
            fail_arrival_once = 1;
            mock_retry_timeout_fail = i == 3;
            if (i == 2) {
                started = 1;
                arm_poll_timer();
            }
            hid_plat_arrived(mock_plat_ddb);
            if (i == 3) {
                mock_retry_timeout_fail = 0;
                hid_coexist_refresh();
                dispatch_events();
                check(hid_test_calls == calls + 1 && hid_i2c_connected() && !mock_retry_timer,
                      "HID arrival: next check recovers a refused event and timeout");
            } else if (i >= 4) {
                int armed = mock_retry_timer != NULL;
                u32 result = vxd_control(i == 4 ? 0x05 : 0x1C, VMH, 0, 0, 0);
                fire_hid_retry();
                dispatch_events();
                check(armed && !result && !mock_retry_timer && hid_test_calls == calls &&
                      !hid_i2c_connected(), i == 4 ?
                      "HID arrival: System_Exit cancels an arrival retry" :
                      "HID arrival: dynamic unload cancels an arrival retry");
            } else {
                fire_hid_retry();
                dispatch_events();
                check(hid_test_calls == calls + 1 && hid_i2c_connected(),
                      i == 1 ? "HID arrival: refused event retries without a poll timer" :
                               "HID arrival: refused event retries with a poll timer");
                cancel_poll_timer();
                started = 0;
            }
        }
        vxd_control(0x06, VMH, 0, 0, 0);
    }
}

static void test_hid_arrival_ownership(void)
{
    unsigned walks, i;
    static const u32 versions[] = { 0x040A, 0x045A };

    for (i = 0; i < ARRAY_SIZE(versions); ++i) {
        mouse_route_setup();
        mock_version = versions[i];
        vxd_control(0x1B, VMH, 0, 0, 0);
        hid_cancel_arrival();
        hid_mouse_selection = HID_MOUSE_RDC;
        mock_kbc_begin = 0;
        mock_loader_read_fail = 1;
        ps2_owner = ps2_managed = 0;
        strcpy(mock_mouse_loader, "Vendor.vxd");
        check(!vxd_core_start_pnp_appy() && register_ps2() == -1 && !ps2_held(),
              "HID arrival ownership: a failed first read cannot grant the port");
        mock_loader_read_fail = 0;
        hid_coexist_refresh();
        check(hid_ps2_port_owned && !hid_coexist_allowed(HID_PS2),
              "HID arrival ownership: fixture confirms a foreign loader");

        mock_loader_read_fail = 1;
        hid_plat_arrived(mock_plat_ddb);
        walks = mock_coexist_cm_walks;
        dispatch_priority(mock_arrival_event, &mock_arrival_count, thk_hid_arrival, &hid_arrival_priority);
        check(mock_coexist_cm_walks == walks && hid_ps2_port_owned,
              "HID arrival ownership: priority event preserves the decision and defers CM");
        dispatch_events();
        check(mock_coexist_cm_walks > walks && hid_ps2_port_owned && !hid_coexist_allowed(HID_PS2),
              "HID arrival ownership: failed Appy loader read retains the foreign owner");
        mock_loader_read_fail = 0;
        mock_no_root = 1;
        hid_coexist_refresh();
        check(hid_ps2_port_owned && !hid_coexist_allowed(HID_PS2),
              "HID arrival ownership: failed CM tree walk retains the foreign owner");
        mock_no_root = 0;
        strcpy(mock_mouse_loader, "*vmouse");
        walks = mock_coexist_cm_walks;
        fail_appy = thk_hid_arrival_appy;
        hid_plat_arrived(mock_plat_ddb);
        dispatch_events();
        check(mock_coexist_cm_walks == walks && hid_ps2_port_owned && mock_retry_timer,
              "HID arrival ownership: Appy allocation failure retains the decision and arms a retry");
        fail_appy = NULL;
        fire_hid_retry();
        dispatch_events();
        check(!hid_ps2_port_owned && hid_coexist_allowed(HID_PS2),
              "HID arrival ownership: successful Appy refresh can free the port");

        walks = mock_coexist_cm_walks;
        hid_plat_arrived(mock_plat_ddb);
        dispatch_priority(mock_arrival_event, &mock_arrival_count, thk_hid_arrival, &hid_arrival_priority);
        check(mock_arrival_appy != NULL, "HID arrival ownership: fixture queues Appy work before exit");
        vxd_control(0x06, VMH, 0, 0, 0);
        check(!mock_arrival_appy && mock_coexist_cm_walks == walks,
              "HID arrival ownership: critical exit cancels queued Appy work");
        mock_mouse_loader[0] = 0;
    }
}

static void test_hid_arrival_window(void)
{
    enum { ROUNDS = 2000 / 50 };
    unsigned scenario, round, lookups, calls;
    int armed;

    for (scenario = 0; scenario < 4; ++scenario) {
        mouse_route_setup();
        check(!vxd_control(0x1B, VMH, 0, 0, 0), "HID arrival window: initialize the test image");
        hid_cancel_arrival();
        lookups = hid_test_plat_lookups;
        calls = hid_test_calls;
        mock_priority_fail = 1;
        hid_plat_arrived((u32)hid_test_plat);
        for (round = 0; round < ROUNDS - 2; ++round) fire_hid_retry();
        armed = mock_retry_timer && hid_test_plat_lookups == lookups &&
                mock_last_timeout_ms == 50;

        if (scenario == 1 || scenario == 2) {
            mock_plat_ddb = 0;
            mock_priority_fail = 0;
        }
        fire_hid_retry();
        dispatch_events();
        armed = armed && mock_retry_timer != NULL;

        if (scenario == 1) mock_plat_ddb = (u32)hid_test_plat;
        fire_hid_retry();
        dispatch_events();

        if (scenario == 0) {
            check(armed && !mock_retry_timer && !hid_arrival_pending &&
                  hid_test_plat_lookups == lookups && hid_test_calls == calls,
                  "HID arrival window: persistent refusal ends at two seconds");
            mock_priority_fail = 0;
            check(hid_coexist_refresh() && hid_test_calls == calls + 1 &&
                  hid_i2c_connected() && !mock_retry_timer,
                  "HID arrival window: a full check finds PLAT after expiry");
        } else if (scenario == 1) {
            check(armed && !mock_retry_timer && hid_test_plat_lookups == lookups + 2 &&
                  hid_test_calls == calls + 1 && hid_i2c_connected(),
                  "HID arrival window: a granted event finds PLAT in the last round");
        } else if (scenario == 2) {
            check(armed && !mock_retry_timer && !hid_arrival_pending &&
                  hid_test_plat_lookups == lookups + 2 && hid_test_calls == calls,
                  "HID arrival window: refusals and empty lookups share the two seconds");
        } else {
            armed = armed && !mock_retry_timer && !hid_arrival_pending;
            hid_plat_arrived((u32)hid_test_plat);
            for (round = 0; round < ROUNDS - 1; ++round) fire_hid_retry();
            armed = armed && mock_retry_timer != NULL && hid_test_plat_lookups == lookups;
            mock_priority_fail = 0;
            fire_hid_retry();
            dispatch_events();
            check(armed && !mock_retry_timer && hid_test_calls == calls + 1 &&
                  hid_i2c_connected(),
                  "HID arrival window: a second notification gets a fresh two seconds");
        }
        vxd_control(0x06, VMH, 0, 0, 0);
    }
}

static void unregister_during_coexistence(void)
{
    struct crs regs = {0};
    hid_test_during_version = NULL;
    regs.eax = 2;
    vxd_pmapi(VMH, &regs);
}

static int mouse_route_start_smbus(void)
{
    struct pnode *p = pnp_node_alloc();

    p->dn = 0x7580;
    p->kind = PK_PCI;
    p->bdf = mock_smb_bdf;
    return vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS;
}

static void test_hid_mouse_route(void)
{
    static const char line[] =
        "vxd: mouse.drv in SYSTEM.INI is another driver; RDCHID serves no pointer\n";
    static const char *const selections[] = {
        "mouse.drv", "rdcmou.drv", "C:\\WINDOWS\\SYSTEM\\RdCmOu.DrV", NULL
    };
    static const unsigned functions[] = { RDCH_FN_PS2, RDCH_FN_SMBUS,
                                          RDCH_FN_TOUCHPAD, RDCH_FN_I2CHID };
    unsigned i, j, count, records, calls;
    const struct rdch_log_head *head;
    const char *next;
    int smb;
    u32 detail;

    for (i = 0; i < sizeof(selections) / sizeof(selections[0]); i++) {
        mouse_route_setup();
        mock_mouse_selection = selections[i];
        check(!vxd_control(0x01, VMH, 0, 0, 0), "mouse route: static Device_Init");
        mock_init_state = 0x30000000UL;
        mock_open_fail = 1;
        vxd_control(0x02, VMH, 0, 0, 0);
        smb = mouse_route_start_smbus();
        if (!i) {
            check(!smb && !smbtp_active() && !hid_i2c_connected(),
                  "mouse route: foreign boot driver keeps SMBus and I2C off");
            head = hid_log_head();
            count = 0;
            for (next = head->text; (next = pnp_findstr(next, line)) != NULL;
                 next += sizeof(line) - 1) count++;
            check(count == 1, "mouse route: one log line across all checks");
            records = 0;
            for (j = 0; j < RDCH_RF_SLOTS; j++)
                if (hid_refusal_slots.present & (1U << j)) records++;
            check(records == HID_FUNCTIONS, "mouse route: exactly four refusal records");
            for (j = 0; j < HID_FUNCTIONS; j++)
                check(hid_test_reason(functions[j], &detail) == RDCH_REASON_OTHER_DRIVER,
                      "mouse route: each pointer function records reason 2");
            mock_kbc_begin = 0;
            mock_smb_pad = 1;
            fakecrs.eax = 1;
            fakecrs.ecx = 7;
            fakecrs.edx = 1;
            vxd_pmapi(VMH, &fakecrs);
            check(mcb_sel && hid_coexist_allowed(HID_SMBUS) && hid_i2c_connected(),
                  "mouse route: live registration overrides the foreign boot driver");
            check(!ps2_start(12) && smbtp_active() && ps2_held(),
                  "mouse route: registered client can claim the SMBus pad");
            mock_smb_pad = 0;
            hid_test_during_version = unregister_during_coexistence;
            hid_coexist_refresh();
            dispatch_events();
            check(!mcb_sel && !hid_i2c_connected() &&
                  !hid_coexist_allowed(HID_SMBUS) && !hid_coexist_allowed(HID_PS2) &&
                  !smbtp_active() && !ps2_held(),
                  "mouse route: unregister during a check holds PS/2 and SMBus and stops I2C");
            for (j = 0; j < HID_FUNCTIONS; j++) {
                unsigned slot;
                count = 0;
                for (slot = 0; slot < RDCH_RF_SLOTS; slot++) {
                    const u8 *raw = hid_refusal_slots.record[slot];
                    if ((hid_refusal_slots.present & (1U << slot)) &&
                        rdch_get32(raw + RDCH_RF_FUNCTION) == functions[j] &&
                        rdch_get32(raw + RDCH_RF_REASON) == RDCH_REASON_OTHER_DRIVER)
                        ++count;
                }
                check(count == 1, "mouse route: foreign unregister has one refusal per function");
            }
        } else {
            check(smb && hid_i2c_connected(), "mouse route: RDCMOU or unknown keeps normal start");
            if (i == 1) {
                fakecrs.eax = 1;
                fakecrs.ecx = 7;
                fakecrs.edx = 1;
                vxd_pmapi(VMH, &fakecrs);
                calls = hid_test_calls;
                fakecrs.eax = 2;
                vxd_pmapi(VMH, &fakecrs);
                check(!fakecrs.eax && !mcb_sel && hid_i2c_connected() && hid_test_calls == calls,
                      "mouse route: RDC unregister makes no extra coexistence check");
            }
        }
        vxd_control(0x05, VMH, 0, 0, 0);
        vxd_control(0x06, VMH, 0, 0, 0);
    }

    mouse_route_setup();
    check(!vxd_control(0x1B, VMH, 0, 0, 0), "mouse route: dynamic load");
    hid_cancel_arrival();
    mock_init_state = 0x40000000UL;
    strcpy(mock_sysini, "[boot]\n mouse.drv = \tC:\\WINDOWS\\SYSTEM\\RdCmOu.DrV \t");
    n_sysini = strlen(mock_sysini);
    check(vxd_platmou_selected() == 1, "mouse route: unquoted file path selects RDCMOU");
    strcpy(mock_sysini, "[boot]\n mouse.drv = \t\" C:\\WINDOWS\\SYSTEM\\RdCmOu.DrV \t\" \t");
    n_sysini = strlen(mock_sysini);
    check(vxd_platmou_selected() == 1, "mouse route: double-quoted file path selects RDCMOU");
    strcpy(mock_sysini, "[boot]\n mouse.drv = \t' C:\\WINDOWS\\SYSTEM\\RdCmOu.DrV \t' \t");
    n_sysini = strlen(mock_sysini);
    check(vxd_platmou_selected() == 1, "mouse route: single-quoted file path selects RDCMOU");
    strcpy(mock_sysini, "[boot]\nmouse.drv=Vendor.Drv\n");
    n_sysini = strlen(mock_sysini);
    n_file_reads = 0;
    mock_open_fail = 1;
    check(hid_coexist_refresh() && hid_i2c_connected(),
          "mouse route: unreadable dynamic selection leaves routes open");
    mock_open_fail = 0;
    hid_refresh_coexistence(0, 1);
    check(!n_file_reads && hid_i2c_connected(),
          "mouse route: I2C-only check does not retry an unknown selection");
    check(hid_coexist_refresh() && !hid_i2c_connected() && n_file_reads == 1,
          "mouse route: next full check reads the dynamic selection");
    strcpy(mock_sysini, "[boot]\nmouse.drv=RDCMOU.DRV\n");
    n_sysini = strlen(mock_sysini);
    check(hid_coexist_refresh() && !hid_i2c_connected() && n_file_reads == 1,
          "mouse route: a known dynamic selection is cached");
    vxd_control(0x06, VMH, 0, 0, 0);
}
#endif

#ifdef PKG_HID
static void hid_poll_fixture(void)
{
    reset_mocks();
    cb = &cb_storage;
    memset(cb, 0, sizeof(*cb));
    cb->magic = WIN_MAGIC;
    sysvm = VMH;
    core_up = started = poll_transition = poll_suspended = 0;
    poll_timer = key_timer = ev_pending = m_pending = 0;
    static_boot = deferred_boot = shutting_down = hid_exit_closed = 0;
    hid_unloading = 0;
    serial_exit = SERIAL_RUNNING;
    mock_poll_fail = mock_timeout_fail = mock_priority_fail = 0;
    mock_systime_step = 100;
    mock_tsc = 1;
    tsc_per_us = tsc_per_ms = 0;
}

#ifdef RDCH_I2C_TRACE
static void test_poll_stage_trace(void)
{
    const char *log, *pending;
    hid_poll_fixture();
    pnp_init();
    started = core_up = 1;
    mock_systime_step = 0;
    mock_systime = 10000;
    trace_window_started = trace_timer_seen = trace_stage_seen = 0;
    trace_event_max = trace_appy_max = trace_pending_max = 0;
    hid_log_init(RDCH_LEVEL_DIAG);

    fire_timer();
    mock_systime = 10120;
    fire_timer();
    mock_systime = 10160;
    mock_context = 2;
    poll_priority = 0;
    vxd_dispatch_poll();
    mock_context = 0;
    mock_systime = 10700;
    fire_timer();
    mock_systime = 10790;
    dispatch_events();

    mock_systime = 10800;
    fire_timer();
    mock_systime = 10820;
    mock_context = 2;
    poll_priority = 0;
    vxd_dispatch_poll();
    mock_context = 0;
    mock_systime = 10870;
    dispatch_events();

    log = hid_log_head()->text;
    check(strstr(log, "i2c-trace poll event-entry 10160 160\n") &&
          strstr(log, "i2c-trace poll appy-entry 10790 630\n") &&
          !strstr(log, "i2c-trace poll event-entry 10820 ") &&
          !strstr(log, "i2c-trace poll appy-entry 10870 "),
          "poll trace: slow entries measure each stage and fast entries stay quiet");
    check(!strstr(log, "i2c-trace poll stage ") && !strstr(log, "queue-pending"),
          "poll trace: summary waits for the end of the window");

    mock_systime = 11000;
    fire_timer();
    pending = strstr(log, "i2c-trace timer queue-pending ");
    check(pending && strstr(pending, "queue-pending 11000 700\n") &&
          !strstr(pending + 1, "i2c-trace timer queue-pending "),
          "poll trace: pending samples produce one maximum");
    check(strstr(log, "i2c-trace poll stage 11000 160 630\n") != NULL,
          "poll trace: the window keeps the maximum of each stage");
    mock_systime = 11020;
    mock_context = 2;
    poll_priority = 0;
    vxd_dispatch_poll();
    mock_context = 0;
    mock_systime = 11070;
    dispatch_events();
    mock_systime = 12000;
    fire_timer();
    check(strstr(log, "i2c-trace poll stage 12000 20 50\n") != NULL,
          "poll trace: the next summary keeps fast entries and resets its maxima");
    dispatch_events();
    cancel_poll_timer();
    started = core_up = 0;
}
#endif

static void test_hid_tsc(void)
{
    hid_poll_fixture();
    mock_systime_step = 0;
    mock_tsc_step = 0x1000000UL;
    clock_calls = 0;
    clock_limit = 180;
    core_start(VMH, &fakecrs, 1, 0);
    check(core_up && clock_calls <= 35 && tsc_per_us == 4000 && !tsc_per_ms,
          "TSC: core start returns with a conservative delay on a frozen clock");

    core_up = 0;
    tsc_per_us = tsc_per_ms = 0;
    clock_calls = 0;
    mock_systime_step = 1;
    clock_freeze_at = 4;
    check(!start_polling(VMH, &fakecrs, 1, 0) && clock_calls <= 40 &&
          tsc_per_us == 4000 && !tsc_per_ms,
          "TSC: fresh polling returns when the clock freezes in the measurement window");
    core_up = started = 0;
    cancel_poll_timer();
    clock_freeze_at = clock_calls = 0;
    check(!start_polling(VMH, &fakecrs, 1, 0), "TSC: fresh start arms the poll timer");
    check(tsc_per_ms && clock_calls < 65,
          "TSC: a fresh polling start calibrates only once");
    tsc_per_us = 2;
    tsc_per_ms = 2000;
    mock_systime_step = 0;
    clock_calls = 0;
    check(!start_polling(VMH, &fakecrs, 1, 0) && clock_calls <= 35 &&
          tsc_per_us == 2 && tsc_per_ms == 2000,
          "TSC: a polling restart returns on a frozen clock and keeps its calibration");

    clock_limit = 0;
    mock_systime_step = 1;
    clock_tracks_time = 1;
    clock_calls = 0;
    check(!start_polling(VMH, &fakecrs, 1, 0) && tsc_per_us == 2 && tsc_per_ms == 2000 &&
          clock_calls >= 50 && clock_calls < 65,
          "TSC: a restart calibrates once and keeps the normal rate calculation");
    /* A short-window rate that is wrong by half is replaced once two long
       windows agree. The mock counter is 32 bits wide, so it starts low. */
    mock_rdtsc = 1000;
    calibrate_tsc();
    check(settle_due, "TSC: a calibration opens the long window");
    tsc_per_ms = 300000;
    mock_systime += 1000;
    mock_rdtsc += 1000UL * 200000UL;
    settle_rate();
    check(tsc_per_ms == 300000 && settle_due, "TSC: no new rate before the long window");
    mock_systime += 3000;
    mock_rdtsc += 3000UL * 200000UL;
    settle_rate();
    check(tsc_per_ms == 300000 && settle_due, "TSC: one long window alone sets no rate");
    mock_systime += 5000;               /* standby: the counter stood still in it */
    mock_rdtsc += 3000UL * 200000UL;
    settle_rate();
    check(tsc_per_ms == 300000 && settle_due, "TSC: a window with a standby in it agrees with none");
    mock_rdtsc = 1000;                  /* the counter was reset */
    mock_systime += 4000;
    settle_rate();
    check(tsc_per_ms == 300000 && settle_due, "TSC: a window with a counter reset sets no rate");
    mock_systime += 4000;
    mock_rdtsc += 4000UL * 200000UL;
    settle_rate();
    check(tsc_per_ms == 300000 && settle_due, "TSC: the first good window after it sets no rate");
    mock_systime += 4000;
    mock_rdtsc += 4000UL * 200000UL;
    settle_rate();
    check(tsc_per_ms > 199000 && tsc_per_ms < 201000 && !settle_due,
          "TSC: two agreeing windows replace the rate");
    clock_calls = 0;
    have_tsc = 0;
    calibrate_tsc();
    check(!clock_calls, "TSC: no TSC returns without reading system time");
    clock_tracks_time = 0;
    mock_tsc_step = 1000;
    mock_systime_step = 100;
    cancel_poll_timer();
    started = core_up = 0;
}

/* Delays of a CPU without a TSC: real, whatever a port cycle takes. */
static void test_hid_port_delay(void)
{
    static const u32 cycle[] = { 60, 100, 700, 1000, 1400, 100, 1000, 200 };
    static const u32 timer[] = { 60, 100, 700, 1000, 1400, 1000, 6000, 60000 };
    static const u32 asked[] = { 2, 50, 1000, 2500 };
    u32 keep_us = tsc_per_us, keep_ms = tsc_per_ms, start, took, reads;
    int keep_have = have_tsc, mode;
    unsigned i, j;

    tsc_per_us = tsc_per_ms = 0;
    have_tsc = 0;
    for (mode = 2; mode <= 3; mode++) {
        for (i = 0; i < sizeof(cycle) / sizeof(cycle[0]); i++) {
            mock_pit_mode = mode;
            mock_pit_period = 0x10000UL;
            mock_port_ns = cycle[i];
            mock_pit_ns = timer[i];
            mock_time_ns = 0;
            port_measured = 0;
            /* one of the measurements is stopped for 30 ms */
            mock_port80_reads = 0;
            mock_port_stall_at = 1500000UL / cycle[i] + 200;
            mock_port_stall_ns = 30000000UL;
            calibrate_tsc();
            mock_port_stall_at = 0;
            for (j = 0; j < sizeof(asked) / sizeof(asked[0]); j++) {
                start = mock_time_ns;
                plat_udelay(asked[j]);
                took = mock_time_ns - start;
                check(took >= asked[j] * 1000 && took <= asked[j] * 2000 + 2000,
                      "port delay: as long as asked and at most twice that");
            }
        }
    }
    /* a later start keeps the longer delay */
    mock_pit_ns = 1000;
    mock_pit_longest = 0;
    mock_port_ns = 100;
    calibrate_tsc();
    reads = port_reads_ms;
    mock_port_ns = 1000;
    calibrate_tsc();
    check(reads > 10000 && port_reads_ms == reads, "port delay: a slower port later makes no delay shorter");
    mock_port_ns = 60;
    calibrate_tsc();
    check(port_reads_ms > reads, "port delay: a faster port later makes the reads more");

    mock_pit_period = 1193;             /* a timer that reloads each millisecond */
    mock_pit_mode = 2;
    mock_port_ns = 1000;
    port_measured = 0;
    mock_time_ns = 0;
    calibrate_tsc();
    check(mock_pit_longest <= 600000UL, "port delay: interrupts wait less than a timer period");
    start = mock_time_ns;
    plat_udelay(1000);
    check(port_measured && mock_time_ns - start >= 1000000UL && mock_time_ns - start <= 2000000UL,
          "port delay: a short timer period is measured too");

    /* what the timer does not tell: a mode without periods, a count that stands
       still, a decimal one, one not loaded yet, one read by its low byte alone */
    for (mode = 0; mode < 5; mode++) {
        static const int odd[] = { 0, 0, 0x01, 0x40, 0x20 };

        mock_pit_mode = mode ? 2 : 0;
        mock_pit_period = mode == 1 ? 1 : 0x10000UL;
        mock_pit_odd = odd[mode];
        port_measured = 0;
        port_reads_ms = PORT_READS_BLIND;
        mock_port80_reads = 0;
        calibrate_tsc();
        check(!port_measured && mock_port80_reads <= 1024, "port delay: a useless timer is left soon");
        mock_port80_reads = 0;
        plat_udelay(50);
        check(mock_port80_reads == 200, "port delay: without a measurement four reads are a microsecond");
    }
    mock_pit_odd = 0;
    /* a millisecond of mode 3 is two rounds of the count: a run of about one
       round looks like none, at the read time of a run and near it */
    mock_pit_mode = 3;
    mock_pit_period = 1194;
    for (i = 0; i < 1500; i++) {
        mock_pit_ns = i % 3 * 200 + 100;
        mock_port_ns = 60 + i / 3;
        port_measured = 0;
        port_reads_ms = PORT_READS_BLIND;
        mock_time_ns = 0;
        calibrate_tsc();
        start = mock_time_ns;
        plat_udelay(1000);
        check(port_measured && mock_time_ns - start >= 1000000UL,
              "port delay: a run of a whole round of the count is told");
    }
    /* a period shorter than the run of reads: the count goes round unseen */
    mock_port_ns = 100;
    mock_pit_ns = 1000;
    mock_pit_mode = 2;
    for (mock_pit_period = 2; mock_pit_period < 300; mock_pit_period += 7) {
        port_measured = 0;
        port_reads_ms = PORT_READS_BLIND;
        calibrate_tsc();
        start = mock_time_ns;
        plat_udelay(704);
        check(mock_time_ns - start >= 704UL * PORT_READS_BLIND / 1000 * 100 && port_reads_ms <= 165000UL,
              "port delay: a very short period gives no wild count");
    }
    check(!mock_pit_unlocked && !mock_pit_writes, "port delay: the timer is only read, and locked");

    mock_port80_reads = 0;
    tsc_per_us = 2;
    tsc_per_ms = 2000;
    have_tsc = 1;
    mock_tsc_step = 1000;
    plat_udelay(50);
    check(!mock_port80_reads, "port delay: a TSC is used when there is one");
    mock_port_ns = 0;
    port_measured = 0;
    port_reads_ms = PORT_READS_BLIND;
    tsc_per_us = keep_us;
    tsc_per_ms = keep_ms;
    have_tsc = keep_have;
}

static void test_hid_tsc_reset(void)
{
    u32 before, reset, rate;
    int restarted;

    hid_poll_fixture();
    mock_systime_step = 1;
    mock_rdtsc = 0x60000000UL;
    clock_tracks_time = 1;
    restarted = !start_polling(VMH, &fakecrs, 1, 0);
    rate = tsc_per_ms;
    mock_rdtsc += 400000;
    before = plat_ms();

    clock_tracks_time = mock_systime_step = 0;
    clock_calls = 0;
    clock_limit = 180;
    mock_tsc_step = 0x1000000UL;
    mock_rdtsc = 0;
    restarted &= !start_polling(VMH, &fakecrs, 1, 0);
    reset = plat_ms();
    check(restarted && clock_calls < 40 && rate && tsc_per_ms == rate && reset >= before,
          "TSC reset: stalled calibration keeps the rate and monotonic time");
    mock_rdtsc += rate * 8;
    check(plat_ms() >= reset + 8,
          "TSC reset: calibrated time advances while VMM time is frozen");

    before = plat_ms();
    mock_rdtsc = 0;
    reset = plat_ms();
    mock_rdtsc += rate * 8;
    check(reset == before && plat_ms() >= reset + 8,
          "TSC reset: a second reset rebases and advances again");

    clock_limit = clock_tracks_time = 0;
    mock_stalled_tsc_reads = mock_tsc_step = 0;
    plat_udelay(10);
    check(mock_stalled_tsc_reads <= 2048,
          "TSC reset: a short delay falls back to port reads when the TSC stalls");
    mock_tsc_step = 1000;
    mock_systime_step = 100;
    cancel_poll_timer();
    started = core_up = 0;
}

static unsigned pm_ps2_status(void)
{
    struct crs regs = {0};
    regs.eax = 4;
    vxd_pmapi(VMH, &regs);
    return regs.ebx & 0xffff;
}

static void test_hid_pm_ps2_owners(void)
{
    const char *saved_options = mock_boot_options;

    mouse_route_setup();
    vxd_control(0x1B, VMH, 0, 0, 0);
    hid_cancel_arrival();
    hid_mouse_selection = HID_MOUSE_FOREIGN;
    hid_coexist_refresh();
    check(pm_ps2_status() == 0x20, "PS/2 status: foreign mouse selection holds the port");
    hid_mouse_selection = HID_MOUSE_RDC;
    mock_boot_options = "";
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS | PLAT_CAP_INPUT;
    hid_settings_off = 1U << HID_PS2;
    hid_coexist_refresh();
    check(pm_ps2_status() == 0x20, "PS/2 status: own disable setting leaves PLAT ownership visible");
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    strcpy(mock_mouse_loader, "PLAT.VXD");
    hid_coexist_refresh();
    check(pm_ps2_status() == 0x20, "PS/2 status: PLAT DevLoader holds the port with split input");
    strcpy(mock_mouse_loader, "*vmouse");
    hid_coexist_refresh();
    check(pm_ps2_status() == 0, "PS/2 status: own disable setting alone leaves BIOS fallback available");
    mock_winusb = 1;
    memcpy(&hid_test_winusb[DDB_NAME], "WINUSB  ", 8);
    hid_coexist_refresh();
    check(pm_ps2_status() == 0x20, "PS/2 status: WINUSB holds the port");
    mock_winusb = 0;
    mock_mouse_loader[0] = 0;
    hid_settings_off = 0;
    mock_boot_options = saved_options;
    vxd_control(0x06, VMH, 0, 0, 0);
}

static void test_hid_smbus_plat_devnode(void)
{
    u32 detail;

    mouse_route_setup();
    vxd_control(0x1B, VMH, 0, 0, 0);
    hid_cancel_arrival();
    mock_mouse_selection = "rdcmou.drv";
    strcpy(mock_mouse_loader, "*vmouse");
    mock_smb_enforce = 1;
    mock_cm_pci_id = "PCI\\VEN_8086&DEV_1234\\BUS_00&DEV_1F&FUNC_03";
    hid_coexist_refresh();
    check(hid_coexist_allowed(HID_SMBUS),
          "SMBus loader: a PLAT PCI node whose function is not SMBus leaves SMBus allowed");
    mock_cm_pci_id = "PCI\\VEN_8086&DEV_1234\\BUS_00&DEV_1F&FUNC_04";
    hid_coexist_refresh();
    check(!pnp_node_by_dn(3) && !hid_coexist_allowed(HID_SMBUS) &&
          hid_test_reason(RDCH_FN_SMBUS, &detail) == RDCH_REASON_OTHER_DRIVER,
          "SMBus loader: CM-only PLAT controller records reason 2");
    mock_cm_pci_id = NULL;
    mock_smb_enforce = 0;
    mock_mouse_loader[0] = 0;
    vxd_control(0x06, VMH, 0, 0, 0);
}

static void test_hid_foreign_ps2_loader(void)
{
    static const char *const loaders[] = {
        "Vendor.vxd", "*VMOUSE", "RdChId.VxD", "Vendor.vxd", "*vmouse"
    };
    unsigned i;
    u32 detail;

    for (i = 0; i < ARRAY_SIZE(loaders); ++i) {
        mouse_route_setup();
        vxd_control(0x1B, VMH, 0, 0, 0);
        hid_cancel_arrival();
        mock_mouse_selection = "rdcmou.drv";
        mock_kbc_begin = 0;
        ps2_owner = ps2_managed = 0;
        mock_no_root = mock_no_mouse_node = mock_log_conf_fail = 0;
        hid_test_own_options = NULL;
        hid_read_own_options();
        mock_second_mouse = i == 0;
        strcpy(mock_mouse_loader, i == 0 ? "*vmouse" : loaders[i]);
        strcpy(mock_second_loader, "Vendor.vxd");
        if (i == 3) {
            strcpy(mock_mouse_loader, "RDCHID.VXD");
            hid_coexist_refresh();
            strcpy(mock_mouse_loader, loaders[i]);
        }
        mock_loader_read_fail = i == 3;
        check(!vxd_core_start_pnp_appy(), "PS/2 loader: fixture starts the core");
        fakecrs.eax = 1;
        fakecrs.ecx = 7;
        fakecrs.edx = 1;
        vxd_pmapi(VMH, &fakecrs);
        if (i == 0) {
            struct hid_pointer_report report = {0};
            check(!fakecrs.eax && mouse_registered && mcb_sel && !ps2_held() &&
                  hid_i2c_connected() && hid_coexist_allowed(HID_SMBUS) &&
                  hid_test_reason(RDCH_FN_PS2, &detail) == RDCH_REASON_OTHER_DRIVER,
                  "PS/2 loader: foreign second devnode leaves PS/2 off and keeps the callback and I2C");
            check((fakecrs.ebx & 0x20) && pm_ps2_status() == 0x20,
                  "PS/2 loader: registration and AX=4 say to leave the port alone");
            n_ps2_ready = 0;
            pm_mouse_pending = 1;
            vxd_pm_start_complete(0);
            check(n_ps2_ready == 1 && mock_ps2_ready_status == 0x20 &&
                  mouse_registered && pm_ps2_status() == 0x20,
                  "PS/2 loader: READY preserves leave-alone even if the core attempt failed");
            check(pm_mouse_bios_only && pm_ps2_status() == 0x20,
                  "PS/2 loader: BIOS-only state preserves leave-alone");
            vxd_mouse_release();
            ps2_resume_pending = 1;
            run_poll(1);
            check(!ps2_held() && pm_ps2_status() == 0x20,
                  "PS/2 loader: deferred resume leaves the foreign port alone");
            report.size = sizeof(report);
            report.source = 1;
            report.buttons = 1;
            check(hid_pointer_deliver(&report), "PS/2 loader: PLAT pointer reports still reach RDCHID");
            report.buttons = 0;
            hid_pointer_deliver(&report);
            if (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
        } else {
            check(!fakecrs.eax && mouse_registered && ps2_status(),
                  i == 3 ? "PS/2 loader: a registry error retains a verified free decision" :
                           "PS/2 loader: Windows and RDCHID loaders permit start");
            check(pnp_findstr(hid_log_head()->text, "vxd: mouse driven by RDCHID\n") != NULL,
                  "PS/2 loader: log says vxd: mouse driven by RDCHID");
            if (i == 1) {
                int begins = n_kbc_begin;
                strcpy(mock_mouse_loader, "Vendor.vxd");
                ps2_recover_irq = 12;
                ps2_recover_left = PS2_RECOVER_ATTEMPTS;
                ps2_on = 0;
                ps2_recover_ms = plat_ms() - PS2_RECOVER_INTERVAL;
                ps2_recover_smbus(0, 0);
                check(n_kbc_begin == begins && !ps2_held() && mouse_registered &&
                      hid_i2c_connected(),
                      "PS/2 loader: an SMBus recovery start checks for a newly foreign loader");
            } else if (i == 2) {
                struct pnode *p = pnp_node_alloc();
                p->dn = 1;
                p->kind = PK_INPUT;
                strcpy(p->id, "ACPI\\PNP0F03");
                mock_irq = 12;
                check(vxd_cmconfig(DDK_CONFIG_START, 0, p->dn, 0, 0) == CR_SUCCESS &&
                      pkg_ps2_apm(p, -1) == CR_SUCCESS && p->state == MOUSE_APM_PARKED,
                      "PS/2 loader: APM fixture parks a managed port");
                strcpy(mock_mouse_loader, "Vendor.vxd");
                check(pkg_ps2_apm(p, 1) == CR_FAILURE && !ps2_held() && mouse_registered,
                      "PS/2 loader: APM resume leaves a newly foreign port alone");
            } else if (i == 4) {
                strcpy(mock_mouse_loader, "Vendor.vxd");
                fakecrs.eax = 1;
                vxd_pmapi(VMH, &fakecrs);
                check(!fakecrs.eax && mouse_registered && !ps2_held() && hid_i2c_connected() &&
                      (fakecrs.ebx & 0x20) && pm_ps2_status() == 0x20,
                      "PS/2 loader: callback re-registration does not reclaim a newly foreign port");
            }
        }
        fakecrs.eax = 2;
        vxd_pmapi(VMH, &fakecrs);
        vxd_control(0x06, VMH, 0, 0, 0);
        mock_mouse_loader[0] = mock_second_loader[0] = 0;
        mock_second_mouse = mock_loader_read_fail = 0;
    }
}

static void test_hid_ps2_takeover(void)
{
    static const char *const tests[] = {
        "PS/2 takeover: active SMBus recovery retires without 8042 access",
        "PS/2 takeover: coexistence retires without 8042 access",
        "PS/2 takeover: stop retires without 8042 access",
        "PS/2 takeover: release retires without 8042 access",
        "PS/2 takeover: poll suspend and resume leave the port alone",
        "PS/2 takeover: APM suspend and resume leave the port alone",
        "PS/2 takeover: static System_Exit leaves the port alone",
        "PS/2 takeover: critical exit leaves the port alone",
        "PS/2 takeover: CM stop leaves the port alone",
        "PS/2 takeover: CM remove leaves the port alone",
        "PS/2 takeover: IRQ and pending auxiliary work leave the port alone",
        "PS/2 takeover: polled mode ends its VTD period without 8042 access"
    };
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(tests); ++i) {
        struct pnode *p = NULL;
        int begins, resets;
        unsigned accesses, commands;
        mouse_route_setup();
        vxd_control(0x1B, VMH, 0, 0, 0);
        hid_cancel_arrival();
        hid_mouse_selection = HID_MOUSE_RDC;
        mock_kbc_begin = 0;
        strcpy(mock_mouse_loader, "RDCHID.VXD");
        check(hid_coexist_refresh() && !ps2_start(12), "PS/2 takeover: fixture starts the port");
        m_ps2_buttons = 1;
        if (i == 5 || i == 8 || i == 9) {
            p = pnp_node_alloc();
            p->dn = 1;
            p->kind = PK_INPUT;
            strcpy(p->id, "ACPI\\PNP0F03");
            ps2_owner = p->dn;
            p->started = 1;
        }
        strcpy(mock_mouse_loader, "Vendor.vxd");
        begins = n_kbc_begin;
        resets = n_mouse_reset;
        accesses = mock_kbc_port_access;
        commands = mock_ps2_aux_commands;
        if (i == 0) {
            ps2_id = 6;
            mock_smb_live = 0;
            ps2_recover_smbus(0, 0);
        } else if (i == 1) {
            hid_coexist_refresh();
        } else if (i == 4) {
            mcb_sel = 7;
            started = 1;
            cancel_poll_timer();
            mock_poll_fail = 1;
            run_poll(1);
            mock_poll_fail = 0;
            ps2_resume_pending = 1;
            started = 1;
            run_poll(1);
        } else if (i == 5) {
            vxd_cmconfig(DDK_CONFIG_APM, DDK95_SUSPEND_OK, p->dn, 0, 0);
            vxd_cmconfig(DDK_CONFIG_APM, DDK95_RESUME_SUSPEND, p->dn, 0, 0);
        } else if (i == 8 || i == 9) {
            vxd_cmconfig(i == 8 ? DDK_CONFIG_STOP : DDK_CONFIG_REMOVE, 0, p->dn, 0, 0);
        } else {
            /* System exit, IRQ and aux work cannot query CM for themselves. */
            hid_ps2_port_owned = 1;
            if (i == 2) vxd_mouse_stop();
            if (i == 3) vxd_mouse_release();
            if (i == 6) {
                static_boot = 1;
                vxd_control(0x05, VMH, 0, 0, 0);
            }
            if (i == 7) vxd_control(0x06, VMH, 0, 0, 0);
            if (i == 10) {
                ps2_hwint(ps2_irqh);
                ps2_aux_timeout();
                aux_fault = 1;
                ps2_aux_event();
                vxd_mouse_release();
            }
            if (i == 11) {
                unsigned ended = mock_vtd_end;
                aux_polled = aux_period_held = 1;
                vxd_mouse_release();
                fire_aux_event();
                check(!aux_period_held && mock_vtd_end == ended + 1,
                      "PS/2 takeover: polled mode returns one VTD period");
            }
        }
        check(n_kbc_begin == begins && n_mouse_reset == resets &&
              mock_kbc_port_access == accesses && mock_ps2_aux_commands == commands &&
              !ps2_held() && !ps2_on && !aux_timer && !aux_watch &&
              !m_ps2_buttons && !ps2_recover_irq, tests[i]);
        mcb_sel = 0;
        vxd_control(0x06, VMH, 0, 0, 0);
        started = static_boot = 0;
        mock_mouse_loader[0] = 0;
    }
}

static void test_hid_route_release(void)
{
    int release, i;
    for (release = 0; release < 2; release++) {
        hid_poll_fixture();
        hid_refused = hid_settings_off = hid_pointer_blocked = 0;
        mock_kbc_begin = 0;
        check(!ps2_start(12), "route release: fixture starts an active mouse");
        mcb_sel = 7;
        mcb_off = 1;
        m_platform_buttons = m_usb_buttons = m_ps2_buttons = 0;
        m_bq_head = m_bq_tail = m_bq_last = m_last_buttons = m_buttons = 0;
        m_dx = m_dy = m_dz = m_dw = m_absnew = 0;
        plat_mouse(0, 0, 0, 0, 2);
        vxd_ps2_mouse(0, 0, 0, 0, 1);
        if (release) vxd_mouse_release();
        else vxd_mouse_stop();
        while (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
        check(n_delivered == 3 && delivered[0] == 2 && delivered[1] == 3 &&
              delivered[2] == 2 && !m_ps2_buttons,
              release ? "route release: PS/2 release preserves queued edges and I2C buttons" :
                        "route release: PS/2 stop preserves queued edges and I2C buttons");
    }
    vxd_ps2_mouse(0, 0, 0, 0, 1);
    hid_pointer_blocked = 1;
    plat_mouse_abs(10, 10, 0, 0, 2);
    check(!m_usb_buttons && m_ps2_buttons == 1 && m_buttons == 1 && !m_absnew,
          "route release: blocked I2C clears only its buttons and discards the report");
    hid_pointer_blocked = 0;
    while (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);

    vxd_mouse_release();
    while (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    n_delivered = 0;
    for (i = 0; i < MBQLEN - 1; i++)
        vxd_ps2_mouse(0, 0, 0, 0, (i & 1) == 0);
    vxd_mouse_stop();
    while (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == MBQLEN && delivered[MBQLEN - 2] == 1 &&
          delivered[MBQLEN - 1] == 0,
          "route release: final release follows all edges already queued in a full ring");
    /* the same with no stop: a tap's release that finds the ring full while the callback
       waits, with motion after it */
    n_delivered = 0;
    for (i = 0; i < MBQLEN - 1; i++)
        vxd_ps2_mouse(0, 0, 0, 0, (i & 1) == 0);
    vxd_ps2_mouse(0, 0, 0, 0, 0);
    vxd_ps2_mouse(5, 5, 0, 0, 0);
    while (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == MBQLEN && delivered[0] == 1 && delivered[MBQLEN - 2] == 1 &&
          delivered[MBQLEN - 1] == 0 && !m_buttons && !m_last_buttons && !MOUSE_WORK(),
          "full ring: the button's release still arrives, last, and nothing is left down");
    mcb_sel = 0;
}

static void test_hid_input_event_retry(void)
{
    static const u8 key = 0x1e;

    hid_poll_fixture();
    mock_init_state = 0x20000000UL;
    keyq_head = keyq_tail = ev_pending = n_keys = mock_global_queued = 0;
    mock_key_timeout = 0;
    mock_key_limit = 1;
    mock_global_fail = 1;
    plat_key(&key, 1);
    mock_global_fail = 0;
    if (mock_key_timeout) {
        mock_key_timeout = 0;
        vxd_keyretry();
        dispatch_global_event();
    }
    check(n_keys == 1 && mock_last_key == key && keyq_head == keyq_tail && !key_timer,
          "input retry: refused first key event drains without a poll timer");
    keyq_tail = keyq_head;
    mock_key_limit = 0;

    mcb_sel = 1;
    mcb_off = 0;
    m_dx = m_dy = m_dz = m_dw = m_absnew = m_last_buttons = 0;
    m_bq_head = m_bq_tail = m_bq_last = m_usb_buttons = m_ps2_buttons = 0;
    n_delivered = 0;
    mock_priority_fail = 1;
    plat_mouse(1, 0, 0, 0, 1);
    mock_priority_fail = 0;
    if (mock_key_timeout) {
        mock_key_timeout = 0;
        vxd_keyretry();
        if (MOUSE_PENDING) vxd_vmevent(VMH, &fakecrs);
    }
    check(n_delivered == 1 && delivered[0] == 1 && !m_pending && !key_timer,
          "input retry: refused mouse event drains without a poll timer");
    mcb_sel = 0;
}

static void test_hid_closed_exit(void)
{
    int timers, global, priority, shutdowns = n_core_shutdown;
    static const u8 key = 0x1e;

    hid_poll_fixture();
    static_boot = deferred_boot = 1;
    started = core_up = 1;
    arm_poll_timer();
    key_timer = vmm_set_timeout(50, (void *)thk_keyretry, 0);
    vxd_control(0x04, VMH + 0x1000, 0, 0, 0);
    check(poll_timer && key_timer, "exit: another VM leaves the poll and key timers armed");
    vxd_control(0x04, VMH, 0, 0, 0);
    check(!poll_timer && !key_timer && core_up && n_core_shutdown == shutdowns,
          "exit: system VM termination cancels timers before hardware shutdown");
    vxd_control(0x05, VMH, 0, 0, 0);
    check(!poll_timer && !key_timer && core_up && pnp_shutting_down() &&
          n_core_shutdown == shutdowns,
          "static System_Exit: closes admission and leaves core cleanup for critical exit");

    mcb_sel = 1;
    timers = n_set_timeout;
    global = n_global_event;
    priority = n_priority_event;
    fire_timer();
    plat_key(&key, 1);
    vxd_keyretry();
    vxd_ps2_mouse(1, 1, 0, 0, 0);
    aux_arm_timer(2);
    aux_queue_event();
    plat_kick();
    check(!poll_timer && !key_timer && n_set_timeout == timers &&
          n_global_event == global && n_priority_event == priority &&
          !poll_transition && !poll_suspended && !mock_aux_timer && !mock_aux_event,
          "exit: late poll, key, mouse and aux work queues nothing after system VM termination");
    mcb_sel = 0;
    vxd_control(0x06, VMH, 0, 0, 0);
    vxd_control(0x06, VMH, 0, 0, 0);
    check(!core_up && n_core_shutdown == shutdowns + 1,
          "exit: critical exit shuts the core down once after timers were cancelled");

    hid_poll_fixture();
    core_up = started = 1;
    arm_poll_timer();
    vxd_control(0x05, VMH, 0, 0, 0);
    check(!core_up && !poll_timer && n_core_shutdown == shutdowns + 2,
          "exit: a non-static System_Exit still shuts down the core immediately");
}
/* Use the shipping serial module and core with the lifecycle service mocks. */
#define sertouch_init real_sertouch_init
#define sertouch_configured real_sertouch_configured
#define sertouch_serving real_sertouch_serving
#define sertouch_port_held real_sertouch_port_held
#define sertouch_due real_sertouch_due
#define sertouch_sample_work real_sertouch_sample_work
#define sertouch_open real_sertouch_open
#define sertouch_stop real_sertouch_stop
#define sertouch_event real_sertouch_event
#define sertouch_control real_sertouch_control
#define sertouch_owe_release real_sertouch_owe_release
#define sertouch_release_pending real_sertouch_release_pending
#define sertouch_release real_sertouch_release
#define sertouch_options_due real_sertouch_options_due
#define sertouch_reload real_sertouch_reload
#define sertouch_expire_options_wait real_sertouch_expire_options_wait
static int serial_arrival_on_alloc, serial_shutdown_on_alloc;
static void *serial_alloc(u32 size)
{
    if (serial_arrival_on_alloc) {
        serial_arrival_on_alloc = 0;
        strcpy(mock_sysini, "[PLATDRV]\nOptions=/COM1\n");
        n_sysini = strlen(mock_sysini);
        hid_plat_arrived((u32)hid_test_plat);
    }
    if (serial_shutdown_on_alloc) {
        serial_shutdown_on_alloc = 0;
        vxd_control(0x32, VMH, 0, 0, 0);
    }
    return kmalloc(size);
}
#define kmalloc serial_alloc
#define refuse serial_refuse
/* Exercise a decoder that can complete a frame on the protocol change byte. */
static int mock_serial_transition;
static int test_serial_byte(struct tw_ser *decoder, u8 byte, struct tw_frame *frame)
{
    int served = tw_ser_byte(decoder, byte, frame);
    if (served && mock_serial_transition) decoder->proto = TW_SER_PENMOUNT;
    return served;
}

#define tw_ser_byte test_serial_byte
#include "sertouch.c"
#undef tw_ser_byte
#undef refuse
#undef kmalloc
#undef sertouch_expire_options_wait
#undef sertouch_owe_release
#undef sertouch_release_pending
#undef sertouch_release
#undef sertouch_options_due
#undef sertouch_reload
#undef sertouch_init
#undef sertouch_configured
#undef sertouch_serving
#undef sertouch_port_held
#undef sertouch_due
#undef sertouch_sample_work
#undef sertouch_open
#undef sertouch_stop
#undef sertouch_event
#undef sertouch_control

#define cb hid_core_cb
#define pointer_poll_busy hid_pointer_busy
#define start_ms hid_core_start_ms
#define core_init hid_core_init
#define core_poll hid_core_poll
#define core_shutdown hid_core_shutdown
#define core_suspend hid_core_suspend
#define core_resume hid_core_resume
#define core_irq hid_core_irq
#define core_api hid_core_api
#define core_pointer_enter hid_core_pointer_enter
#define core_pointer_leave hid_core_pointer_leave
#define core_poll_input hid_core_poll_input
#define core_flags hid_core_flags
#undef CORENAME
#include <corent.c>
#undef core_init
#undef core_poll
#undef core_shutdown
#undef core_suspend
#undef core_resume
#undef core_irq
#undef core_api
#undef core_pointer_enter
#undef core_pointer_leave
#undef core_poll_input
#undef core_flags
#undef start_ms
#undef pointer_poll_busy
#undef cb

void sertouch_sample_work(void)
{
    real_sertouch_sample_work();
}

static void sample_test_work(void)
{
    u32 f = irq_save();
    sertouch_sample_work();
    irq_restore(f);
}

static int test_stop_serial(void)
{
    sample_test_work();
    return real_sertouch_stop();
}

static void test_open_serial(u32 own, u32 platform, int legacy, int options_known, int new_arrival)
{
    sample_test_work();
    real_sertouch_open(own, platform, legacy, options_known, new_arrival);
}

static void test_drain_serial(void)
{
    sample_test_work();
    real_sertouch_event();
}

#define real_sertouch_stop test_stop_serial
#define real_sertouch_open test_open_serial
#define real_sertouch_event test_drain_serial

static int serial_remove_fail, serial_close_fail, serial_open_fail, serial_ack_fail;
static int mock_serial_late_exit, serial_arrival_on_close;
static int serial_suspend_on_read;
static unsigned serial_calls_at_read;
static jmp_buf resume_serial_read;
static unsigned serial_vcomm_calls, serial_calls_at_shutdown;
static enum { VCOMM_IDLE, VCOMM_READ, VCOMM_CLEAR, VCOMM_STATE, VCOMM_CLOSE } serial_interrupt;

static int interrupt_vcomm(int call)
{
    if (serial_interrupt != call) return 0;
    serial_interrupt = VCOMM_IDLE;
    serial_calls_at_shutdown = serial_vcomm_calls;
    vxd_control(call == VCOMM_CLOSE ? 0x05 : 0x32, VMH, 0, 0, 0);
    return 1;
}

static void check_vcomm_context(void)
{
    int ok = (!mock_context || mock_context == 4 || mock_context == 7) &&
             !crit_depth && !mock_irq_mask && !mock_serial_late_exit;
    ++serial_vcomm_calls;
    if (!ok) ++n_bad_context;
    check(ok, "VCOMM runs only where paging is allowed");
}
static unsigned serial_removes, serial_closes, serial_vcomm_opens;
static int watch_serial_close, serial_closed_with_input_admission_shut;
static u32 serial_error = 6;
/* Every open gets a handle of its own. */
#define SERIAL_LAST_HANDLE (0x100UL + serial_vcomm_opens)
static void (*during_vcomm_open)(void);
u32 __cdecl vcomm_open(char *name, u32 vm)
{
    return mock_open_hooked ? open_hook(name, vm) : vcomm_open_body(name, vm);
}
static u32 __cdecl vcomm_open_body(char *name, u32 vm)
{
    if (mock_thread != 1) return 0x20A1;
    check_vcomm_context();
    check(!strncmp(name, "COM", 3) && vm == (u32)-1, "the hook passes both arguments on");
    ++serial_vcomm_opens;
    if (during_vcomm_open) during_vcomm_open();
    return serial_open_fail ? 0 : SERIAL_LAST_HANDLE;
}
int __cdecl vcomm_state(u32 port, struct ser_dcb *dcb, u32 mask)
{ check_vcomm_context(); (void)port; (void)dcb; (void)mask; return !interrupt_vcomm(VCOMM_STATE); }
int __cdecl vcomm_setup(u32 port, u8 *rx, u32 nrx, u8 *tx, u32 ntx, void *qsb)
{ check_vcomm_context(); (void)port; (void)rx; (void)nrx; (void)tx; (void)ntx; (void)qsb; return 1; }
int __cdecl vcomm_close(u32 port)
{
    check_vcomm_context();
    (void)port;
    check(hid_pointer_busy, "serial shutdown holds the pointer lock for VCOMM close");
    ++serial_closes;
    if (watch_serial_close) serial_closed_with_input_admission_shut = hid_exit_closed;
    if (serial_arrival_on_close) {
        serial_arrival_on_close = 0;
        hid_plat_arrived((u32)hid_test_plat);
        check(!hid_plat_event, "dynamic exit blocks PLAT scheduling during VCOMM close");
    }
    return !interrupt_vcomm(VCOMM_CLOSE) && !serial_close_fail;
}
int __cdecl vcomm_escape(u32 port, u32 fn, u32 in, u32 *out)
{ check_vcomm_context(); (void)port; (void)fn; (void)in; (void)out; return 1; }
int __cdecl vcomm_rx_mask(u32 port, u32 mask, u32 *events)
{ check_vcomm_context(); (void)port; (void)mask; (void)events; return 1; }
int __cdecl vcomm_ack(u32 port, u32 mask, u32 *events)
{ check_vcomm_context(); (void)port; (void)mask; (void)events; return !serial_ack_fail; }
static const u8 *serial_packet;
static u32 serial_packet_size;
int __cdecl vcomm_read(u32 port, u8 *buf, u32 size, u32 *done)
{
    check_vcomm_context();
    *done = 0;
    if (serial_packet_size && serial_packet_size <= size && port == SERIAL_LAST_HANDLE) {
        memcpy(buf, serial_packet, serial_packet_size);
        *done = serial_packet_size;
        serial_packet_size = 0;
    }
    if (serial_suspend_on_read) {
        serial_suspend_on_read = 0;
        poll_timer = 0;
        mock_poll_fail = 1;
        /* Resume the read at the point where CONFIGMG can yield. */
        if (!setjmp(resume_serial_read)) run_poll(1);
        serial_calls_at_read = serial_vcomm_calls;
        mock_poll_fail = 0;
        mock_poll_timeout = 0;
    }
    return !interrupt_vcomm(VCOMM_READ);
}
struct ser_comstat;
int __cdecl vcomm_clear_error(u32 port, struct ser_comstat *stat, u32 *error)
{ check_vcomm_context(); (void)port; (void)stat; *error = 0; return !interrupt_vcomm(VCOMM_CLEAR); }
int __cdecl vcomm_notify(u32 port, ser_notify_fn fn, u32 ref)
{
    check_vcomm_context();
    (void)port; (void)ref;
    if (fn) return 1;
    check(hid_pointer_busy, "serial shutdown holds the pointer lock for notification removal");
    ++serial_removes;
    return !serial_remove_fail;
}
u32 __cdecl vcomm_error(u32 port) { check_vcomm_context(); (void)port; return serial_error; }

static void init_real_serial_default(void)
{
    const char *saved = hid_test_serial_setting;
    if (!saved) hid_test_serial_setting = "COM4";
    real_sertouch_init();
    hid_test_serial_setting = saved;
}

static void prepare_real_serial(void)
{
    /* Each fixture starts a fresh VxD image. */
    vxd_control(0x00, VMH, 0, 0, 0);
    reset_serial_lifecycle();
    core_up = started = serial_ready = serial_real_stop = serial_real_io = 1;
    arm_poll_timer();
    init_real_serial_default();
}

static void start_real_serial(void)
{
    prepare_real_serial();
    test_open_serial(0, 0, 0, 1, 0);
    dispatch_global_event();
}

static int serial_break_during_release;

static void watch_serial_break(u8 scan)
{
    if (scan == 0x9d) serial_break_during_release = hid_exit_closed && serial_exit == SERIAL_STOPPING;
}

static void test_serial_vm_terminate(int owed)
{
    struct tw_out down = {0};
    TOUCH_STATE *engine;
    unsigned closes;

    mock_key_limit = KEY_BATCH;
    start_real_serial();
    static_boot = 1;
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    down.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &down);
    dispatch_events();
    closes = serial_closes;
    watch_serial_close = 1;
    serial_closed_with_input_admission_shut = serial_break_during_release = 0;
    mock_key_delivery = watch_serial_break;
    if (owed) core_pointer_enter();
    mock_serial_event_fail = owed;
    vxd_control(0x04, VMH, 0, 0, 0);
    check(hid_exit_closed && (owed ? poll_timer != 0 : poll_timer == 0),
          "system VM termination closes input and retains polling only for owed work");
    if (owed) {
        core_pointer_leave();
        check(serial_shutdown_pending && key_timer && serial_closes == closes,
              "closed input still has a key timer for the owed serial stop");
        mock_serial_event_fail = 0;
        mock_systime += KEY_RETRY_MS;
        fire_key_timer();
        dispatch_events();
        check(!serial.port && !serial_shutdown_pending && serial_closes == closes + 1,
              "key timer completes the owed serial stop after input closes");
    } else {
        check(!serial.port && serial_closes == closes + 1 && serial_closed_with_input_admission_shut,
              "system VM termination closes input admission before stopping the port");
        check(serial_break_during_release && mock_last_key == 0x9d,
              "system VM termination delivers the Ctrl break after closing admission");
    }
    mock_key_delivery = NULL;
    watch_serial_close = 0;
    serial_real_stop = serial_real_io = core_up = started = static_boot = 0;
}

static void test_finish_input_exit_key_state(void)
{
    static const u8 key = 0x1d, no_keys[sizeof(key_down)] = {0};

    reset_serial_lifecycle();
    mock_global_fail = 1;
    plat_key(&key, 1);
    check(key_owed && keyq_head != keyq_tail, "input exit fixture reserves a key break");
    finish_input_exit();
    check(!key_owed && keyq_head == keyq_tail &&
          !memcmp(key_down, no_keys, sizeof(key_down)),
          "finish_input_exit clears the queue, key_down and key_owed");
    mock_global_fail = 0;
    if (key_timer) vmm_cancel_timeout(key_timer);
    key_timer = 0;
}

static void test_hid_serial_poll_tick(void)
{
    struct tw_frame frame = {0};
    u32 now;

    tsc_per_ms = 0;
    start_real_serial();
    now = plat_ms();
    frame.app = TW_APP_TOUCHSCREEN;
    frame.n = 1;
    frame.c[0].flags = TW_CF_TIP | TW_CF_RANGE;
    frame.c[0].x = frame.c[0].y = 20000;
    TouchHostFrame(serial.host, &frame, now);
    frame.n = 0;
    TouchHostFrame(serial.host, &frame, now + 60);
    check(m_serial_buttons & TW_BTN_LEFT, "serial core poll starts with a pending tap release");
    mock_systime += 500;
    hid_core_flags = CF_STARTED;
    hid_core_poll();
    check(!(m_serial_buttons & TW_BTN_LEFT), "serial core_poll delivers the tap release");
    core_pointer_enter();
    real_sertouch_stop();
    core_pointer_leave();
    serial_real_io = serial_real_stop = core_up = started = poll_timer = serial_ready = 0;
}

static void suspend_serial_poll(void);

static void finish_serial_exit_case(void)
{
    core_pointer_enter();
    real_sertouch_stop();
    core_pointer_leave();
    serial_real_stop = serial_real_io = serial_ready = 0;
    cancel_poll_timer();
    static_boot = core_up = started = 0;
}

static void test_serial_button_sources(void)
{
    struct tw_out pointer = {0};
    TOUCH_STATE *engine;
    u32 head;

    reset_mocks();
    start_real_serial();
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    pointer.flags = TW_OUT_ABS;
    pointer.x = 1000;
    plat_mouse_abs(10, 20, 0, 0, TW_BTN_LEFT);
    head = m_bq_head;
    engine->emit(engine->ctx, &pointer);
    check(m_buttons == TW_BTN_LEFT && m_bq_head == head && m_absx == 1000,
          "serial motion with no button preserves the I2C hold");
    pointer.buttons = engine->buttons = TW_BTN_LEFT;
    engine->emit(engine->ctx, &pointer);
    check(m_serial_buttons == TW_BTN_LEFT && m_bq_head == head,
          "the same button on serial and I2C has one press edge");
    core_pointer_enter();
    check(real_sertouch_stop() && !m_serial_buttons && m_usb_buttons == TW_BTN_LEFT &&
          m_buttons == TW_BTN_LEFT && m_bq_head == head,
          "serial close resets only the serial hold");
    core_pointer_leave();
    plat_mouse_abs(10, 20, 0, 0, 0);
    check(!m_buttons && m_bq_head == (head + 1) % MBQLEN,
          "I2C releases the shared button after serial closes");

    test_open_serial(0, 0, 0, 1, 0);
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    engine->buttons = TW_BTN_LEFT;
    engine->emit(engine->ctx, &pointer);
    head = m_bq_head;
    plat_mouse_abs(30, 40, 0, 0, 0);
    check(m_buttons == TW_BTN_LEFT && m_bq_head == head && m_absx == 30,
          "I2C motion with no button preserves the serial hold");
    plat_mouse_abs(40, 50, 0, 0, 0);
    check(m_buttons == TW_BTN_LEFT && m_bq_head == head,
          "another I2C report with no button queues no release");
    core_pointer_enter();
    check(real_sertouch_stop() && !m_buttons && m_bq_head == (head + 1) % MBQLEN,
          "serial close releases its own button when I2C holds none");
    core_pointer_leave();
    finish_serial_exit_case();
}

static void test_serial_mouse_route(void)
{
    static const u32 codes[] = { RDCHCTL_TOUCH_810, RDCHCTL_TOUCH_811,
                                RDCHCTL_TOUCH_812, RDCHCTL_TOUCH_813 };
    const u32 touch_caps = RDCHCAP_SERIAL_TOUCH | RDCHCAP_TOUCH_FUNCTIONS;
    struct tw_out down = {0};
    TOUCH_STATE *engine;
    u8 req[SER_HEADER_SIZE + sizeof(struct tw_cmd)] = {0};
    u8 reply[SER_HEADER_SIZE + sizeof(struct tw_touch)];
    u32 detail, driver, written, head;
    unsigned opens, closes, i;
    int keys;

    reset_mocks();
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    mock_key_limit = KEY_BATCH;
    prepare_real_serial();
    hid_mouse_selection = HID_MOUSE_FOREIGN;
    opens = serial_vcomm_opens;
    keys = n_keys;
    hid_refresh_mouse_route();
    dispatch_events();
    check(!serial.port && serial_vcomm_opens == opens && n_keys == keys &&
          !(hid_version_caps(&driver, 1) & touch_caps) &&
          hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == RDCH_REASON_OTHER_DRIVER,
          "foreign mouse selection refuses serial with no port, capability or key output");
    rdch_put32(req, SER_HEADER_SIZE);
    rdch_put32(req + 4, SER_HEADER_VERSION);
    for (i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i)
        check(real_sertouch_control(codes[i], req, sizeof(req), reply, sizeof(reply), &written, 0) == 21,
              "foreign mouse selection makes the serial control unavailable");

    fakecrs.eax = 1;
    fakecrs.ecx = 7;
    fakecrs.edx = 1;
    vxd_pmapi(VMH, &fakecrs);
    dispatch_events();
    check(sertouch_serving() && serial_vcomm_opens == opens + 1 &&
          (hid_version_caps(&driver, 1) & touch_caps) == touch_caps,
          "RDC mouse registration refreshes and admits serial touch");

    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    down.flags = TW_OUT_ABS;
    down.buttons = engine->buttons = TW_BTN_LEFT;
    down.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &down);
    dispatch_events();
    check(m_serial_buttons == TW_BTN_LEFT && mock_last_key == 0x1d && n_keys == keys + 1,
          "serial contact holds a button and Ctrl with the RDC route");
    head = m_bq_head;
    closes = serial_closes;
    fakecrs.eax = 2;
    vxd_pmapi(VMH, &fakecrs);
    check(!sertouch_serving() && !(hid_version_caps(&driver, 1) & touch_caps),
          "serial service is unavailable as soon as the RDC route is lost");
    dispatch_events();
    check(!serial.port && serial_closes == closes + 1 && !m_serial_buttons &&
          m_bq_head == (head + 1) % MBQLEN && n_keys == keys + 2 && mock_last_key == 0x9d,
          "route loss closes serial and releases its button and Ctrl once");
    hid_refresh_mouse_route();
    dispatch_events();
    check(serial_closes == closes + 1 && m_bq_head == (head + 1) % MBQLEN && n_keys == keys + 2,
          "rechecking the foreign route queues no further releases");
    finish_serial_exit_case();
}

static void test_serial_shutdown_queued_break(void)
{
    struct tw_out ctrl = {0};
    TOUCH_STATE *engine;
    int keys;

    reset_mocks();
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    mock_key_limit = KEY_BATCH;
    start_real_serial();
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    ctrl.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &ctrl);
    dispatch_events();
    keys = n_keys;
    check(mock_last_key == 0x1d, "shutdown fixture starts with Ctrl delivered");

    mock_key_limit = 0;
    vxd_control(0x32, VMH, 0, 0, 0);
    check(!serial.port && !serial_shutdown_pending && n_keys == keys && keyq_head != keyq_tail,
          "Kernel32 shutdown stops serial while VKD refuses the break");

    mock_key_limit = KEY_BATCH;
    serial_break_during_release = 0;
    mock_key_delivery = watch_serial_break;
    vxd_control(0x04, VMH, 0, 0, 0);
    check(hid_exit_closed && serial_break_during_release && keyq_head == keyq_tail &&
          n_keys == keys + 1 && mock_last_key == 0x9d,
          "system VM termination delivers the queued break in release-only mode");
    vxd_control(0x05, VMH, 0, 0, 0);
    dispatch_events();
    check(n_keys == keys + 1, "shutdown delivers the queued break exactly once");
    mock_key_delivery = NULL;
    finish_serial_exit_case();
}

static void test_route_loss_serial_event(void)
{
    static const u8 packet[] = {0xc0, 0x10, 0x20, 0x10, 0x20};
    void *host;
    unsigned opens, frees;
    u32 step = mock_systime_step;

    reset_mocks();
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    mcb_sel = 0;
    mock_systime_step = tsc_per_ms = 0;
    hid_test_serial_setting = "COM4 mtouch";
    start_real_serial();
    host = serial.host;
    opens = serial_vcomm_opens;
    frees = n_heap_free;
    mock_systime += 2000;
    hid_mouse_selection = HID_MOUSE_FOREIGN;
    hid_refresh_mouse_route();
    dispatch_priority(mock_arrival_event, &mock_arrival_count, thk_hid_arrival, &hid_arrival_priority);
    check(mock_arrival_appy != NULL, "route check is queued at Appy time");
    vxd_queue_serial();
    dispatch_serial_first();
    check(serial.host == host && serial_vcomm_opens == opens && n_heap_free == frees,
          "F1 priority event preserves the live host before the route check");
    /* Recover the old fixture's leaked host so the frame check can still run. */
    if (!serial.host) serial.host = host;
    mcb_sel = 7;
    vxd_queue_serial();
    dispatch_serial_first(); /* Empty the route loss backlog first. */
    serial_packet = packet;
    serial_packet_size = sizeof(packet);
    vxd_queue_serial();
    dispatch_serial_first();
    check(!serial_packet_size && serial.decoder.down && serial.host == host,
          "F1 restored route serves a frame with the original host");
    finish_serial_exit_case();
    reset_serial_lifecycle();
    mcb_sel = 0;
    hid_test_serial_setting = NULL;
    mock_systime_step = step;
}

static void interpose_key_event(u8 scan)
{
    (void)scan;
    mock_key_delivery = NULL;
    vxd_event(VMH, &fakecrs);
}

static void interpose_exit_drain(u8 scan)
{
    (void)scan;
    mock_key_delivery = NULL;
    hid_drain_exit_keys();
}

static void test_key_consumer_owner(int exit_first)
{
    static const u8 scans[] = {0x1d, 0xe0, 0x38, 0x9d, 0xe0, 0xb8};
    u8 stream[16];
    u32 end;

    reset_mocks();
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    reset_serial_lifecycle();
    mock_key_limit = 2;
    keyq_tail = keyq_head = sizeof(keyq) - 2;
    plat_key(scans, sizeof(scans));
    end = keyq_head;
    mock_key_stream = stream;
    mock_key_stream_size = 0;
    mock_key_delivery = exit_first ? interpose_key_event : interpose_exit_drain;
    if (exit_first) hid_drain_exit_keys();
    else vxd_event(VMH, &fakecrs);
    hid_drain_exit_keys();
    check(mock_key_stream_size == sizeof(scans) && !memcmp(stream, scans, sizeof(scans)) &&
          keyq_head == end && keyq_tail == end,
          exit_first ? "F2 exit drain owns the full wrapped byte stream" :
                       "F2 key event owns the full wrapped byte stream");
    mock_key_stream = NULL;
    mock_key_delivery = NULL;
    if (key_timer) vmm_cancel_timeout(key_timer);
    key_timer = 0;
    dispatch_events();
}

static void test_dormant_serial_refresh(int refuse)
{
    u32 rc, closes;

    reset_mocks();
    start_real_serial();
    cancel_poll_timer();
    suspend_serial_poll();
    poll_transition = 0;
    dispatch_events();
    static_boot = mcb_sel = m_pending = 0;
    hid_test_clear_diag();
    hid_serial_refresh = 1;
    serial_close_fail = refuse;
    closes = serial_closes;
    rc = vxd_control(0x1c, VMH, 0, 0, 0);
    check(serial_closes == closes + 1 &&
          (refuse ? rc && hid_serial_refresh : !rc && !hid_serial_refresh),
          refuse ? "F4 refused unload keeps the dormant refresh" :
                   "F4 suspended polling allows unload to retire the dormant refresh");
    serial_close_fail = 0;
    finish_serial_exit_case();
    reset_serial_lifecycle();
}

static void test_terminate_key_stream(int pause, int physical)
{
    static const u8 extended[] = {0xe0, 0x38};
    static const u8 pause_key[] = {0xe1, 0x1d, 0x45, 0xe1, 0x9d, 0xc5};
    static const u8 synthetic[] = {0x38, 0x9d};
    static const u8 handback[] = {0xfa, 0xaa, 0xfe};
    const u8 *sequence = pause ? pause_key : extended;
    unsigned length = pause ? sizeof(pause_key) : sizeof(extended);
    u8 stream[32], expected[8];
    unsigned count, i;

    reset_mocks();
    reset_serial_lifecycle();
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    mock_key_limit = physical ? 0 : 1;
    keyq_head = keyq_tail = sizeof(keyq) - 1;
    mock_key_stream = stream;
    mock_key_stream_size = 0;
    if (physical) {
        /* The suffix can go direct to VKD via IRQ 1. The next queued
           synthetic key must keep its own classification. */
        vxd_kbd_sink(extended, 1);
        length = 1;
    } else {
        plat_key(sequence, length);
        dispatch_global_event();
        check(mock_key_stream_size == 1, "VKD accepted only the key prefix");
    }
    plat_key(synthetic, sizeof(synthetic));
    vxd_control(0x04, VMH, 0, 0, 0);
    if (physical) vxd_kbd_sink(handback, sizeof(handback));
    mock_key_limit = KEY_BATCH;
    fire_key_timer();
    dispatch_events();
    if (physical) {
        u8 suffix = extended[1];
        check(mock_key_stream_size == 1 && stream[0] == 0xe0,
              "raw 8042 prefix reaches VKD before the synthetic break");
        vkd_force_keys(&suffix, 1); /* IRQ 1 delivers the suffix directly. */
        length = sizeof(extended);
        for (i = 0; i < 3 && mock_key_timeout; ++i) {
            fire_key_timer();
            dispatch_events();
        }
    }
    memcpy(expected, sequence, length);
    expected[length] = 0x9d;
    count = length + 1;
    if (physical) expected[count++] = 0xaa;
    check(mock_key_stream_size == count && !memcmp(stream, expected, count),
          physical ? "04h preserves raw handbacks and synthetic framing" :
                     "04h completes the accepted prefix before the break");
    vxd_control(0x05, VMH, 0, 0, 0);
    mock_key_stream = NULL;
    dispatch_events();
    reset_serial_lifecycle();
}

static void test_terminate_release_delivery(int interpose)
{
    static const u8 make = 0x38;
    struct tw_out down = {0};
    TOUCH_STATE *engine;
    unsigned keys;

    reset_mocks();
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    start_real_serial();
    mcb_sel = 7;
    sysvm = VMH;
    hid_pointer_blocked = 0;
    m_pending = m_absnew = m_buttons = m_last_buttons = m_bq_last = 0;
    m_bq_head = m_bq_tail = m_usb_buttons = m_ps2_buttons = m_platform_buttons = 0;
    mock_key_limit = KEY_BATCH;
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    down.flags = TW_OUT_ABS;
    down.buttons = engine->buttons = TW_BTN_LEFT;
    down.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &down);
    vxd_vmevent(VMH, &fakecrs);
    dispatch_events();
    keys = n_keys;
    check(n_delivered == 1 && delivered[0] == TW_BTN_LEFT,
          "termination fixture delivered the serial button down");
    mock_key_limit = 0;
    plat_key(&make, 1);
    /* The release of the held button comes with motion and a new press:
       only the release may reach the client. */
    plat_serial_mouse_abs(200, 400, 3, 4, TW_BTN_RIGHT);
    if (interpose) {
        terminate_in_mouse_dispatch = 1;
        vxd_vmevent(VMH, &fakecrs);
        check(!terminate_in_mouse_dispatch && hid_exit_closed,
              "04h ran inside mouse dispatch after the input snapshot");
    } else {
        vxd_control(0x04, VMH, 0, 0, 0);
    }
    plat_key(&make, 1);
    vxd_ps2_mouse(1, 2, 0, 0, TW_BTN_RIGHT);
    vxd_vmevent(VMH, &fakecrs);
    dispatch_events();
    check(n_delivered == 2 && mouse_calls[1].buttons == (TW_BTN_LEFT << 8) &&
          !mouse_calls[1].dx && !mouse_calls[1].dy && !mouse_calls[1].dz &&
          !mouse_calls[1].dw && !mouse_calls[1].absolute,
          interpose ? "04h revalidates staged mouse motion and buttons" :
                      "04h sends a mouse release with no motion or absolute flag");
    check(n_keys == keys && keyq_head != keyq_tail, "termination fixture leaves a refused break");
    mock_key_limit = KEY_BATCH;
    fire_key_timer();
    dispatch_events();
    vxd_control(0x05, VMH, 0, 0, 0);
    dispatch_events();
    check(n_keys == keys + 1 && mock_last_key == 0x9d && keyq_head == keyq_tail,
          "F5 VKD recovery after VM termination delivers the break once");
    finish_serial_exit_case();
    reset_serial_lifecycle();
    mcb_sel = 0;
}

static void test_terminate_ps2_release(void)
{
    reset_mocks();
    reset_serial_lifecycle();
    mock_version = 0x40a;
    mcb_sel = 7;
    sysvm = VMH;
    m_pending = m_absnew = m_buttons = m_last_buttons = m_bq_last = 0;
    m_bq_head = m_bq_tail = m_usb_buttons = m_ps2_buttons = m_platform_buttons = m_serial_buttons = 0;
    vxd_ps2_mouse(0, 0, 0, 0, TW_BTN_LEFT);
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == 1 && delivered[0] == TW_BTN_LEFT, "PS/2 press reached the mouse client");
    vxd_control(0x04, VMH, 0, 0, 0);
    vxd_ps2_mouse(1, 2, 3, 4, 0);
    vxd_vmevent(VMH, &fakecrs);
    check(n_delivered == 2 && mouse_calls[1].buttons == (TW_BTN_LEFT << 8) &&
          !mouse_calls[1].dx && !mouse_calls[1].dy && !mouse_calls[1].dz &&
          !mouse_calls[1].dw && !mouse_calls[1].absolute,
          "04h retires the delivered PS/2 press");
    vxd_control(0x05, VMH, 0, 0, 0);
    reset_serial_lifecycle();
}

static void test_serial_packet_protocol(void)
{
    static const u8 packet[] = {0xc0, 0x10, 0x20, 0x10, 0x20};

    reset_mocks();
    hid_test_serial_setting = "COM4 mtouch";
    start_real_serial();
    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_DIAG);
    mock_serial_transition = 1;
    serial_packet = packet;
    serial_packet_size = sizeof(packet);
    vxd_queue_serial();
    dispatch_serial_first();
    check(serial.decoder.proto == TW_SER_PENMOUNT && !serial_packet_size,
          "packet fixture serves a frame on the protocol change byte");
    check(pnp_findstr(hid_log_head()->text, "sertouch: COM4: packet penmount 1") != NULL,
          "F6 packet summary names the protocol that served the frame");
    mock_serial_transition = 0;
    finish_serial_exit_case();
    hid_test_serial_setting = NULL;
}

static void test_shutdown_in_vcomm(int call)
{
    unsigned closes;

    start_real_serial();
    serial_real_io = static_boot = 1;
    closes = serial_closes;
    core_pointer_enter();
    if (call == VCOMM_STATE) {
        real_sertouch_stop();
        closes = serial_closes;
    }
    serial_interrupt = call;
    if (call == VCOMM_STATE) real_sertouch_open(0, 0, 0, 1, 0);
    else if (call == VCOMM_CLOSE) {
        core_pointer_leave();
        vxd_control(0x32, VMH, 0, 0, 0);
        core_pointer_enter();
    } else real_sertouch_event();
    core_pointer_leave();
    check(serial_interrupt == VCOMM_IDLE && serial_vcomm_calls == serial_calls_at_shutdown,
          call == VCOMM_READ ? "shutdown in read ends the drain" :
          call == VCOMM_CLEAR ? "shutdown in clear error ends the drain" :
          call == VCOMM_STATE ? "shutdown in setup ends port setup" :
          "System_Exit in close ends VCOMM calls");
    dispatch_events();
    if (call == VCOMM_CLOSE) {
        check(serial_vcomm_calls == serial_calls_at_shutdown && serial.port && !serial_shutdown_pending,
              "System_Exit retires the interrupted stop");
        kfree(serial.host);
        memset(&serial, 0, sizeof(serial));
    } else {
        check(serial_closes == closes + 1 && !serial.port && !serial_shutdown_pending,
              "shutdown still closes the port after interrupted work");
    }
    finish_serial_exit_case();
    serial_real_io = 0;
}

static void fire_serial_key_timer(u32 elapsed)
{
    if (!mock_key_timeout) return;
    mock_systime += elapsed;
    fire_key_timer();
}

static int serial_exit_on_restore;

static void exit_at_serial_admission(void)
{
    if (!hid_pointer_busy ||
        (serial_exit_on_restore < 0 ? !hid_unloading : !serial_running)) return;
    hid_test_restore = NULL;
    serial_calls_at_shutdown = serial_vcomm_calls;
    vxd_control(0x05, VMH, 0, 0, 0);
}

static void restore_at_serial_drain(void)
{
    u32 f = irq_save();
    during_serial_event = NULL;
    hid_test_restore = exit_at_serial_admission;
    irq_restore(f);
}

static void suspend_at_reload_admission(void)
{
    if (!hid_pointer_busy || !serial_running || serial_reload_pending) return;
    hid_test_restore = NULL;
    suspend_serial_poll();
    suspend_polling();
}

/* The event has taken the request, but the reload has not read the registry. */
static void test_suspension_at_reload_admission(void)
{
    u32 generation;
    unsigned reads;

    hid_test_serial_setting = "COM4";
    start_real_serial();
    serial_real_io = 1;
    generation = sertouch_settings_generation();
    hid_test_serial_setting = "COM2";
    check(vxd_request_serial_reload(), "reload is accepted before its event is suspended");
    reads = mock_touch_closes;
    hid_test_restore = suspend_at_reload_admission;
    dispatch_serial_first();
    check(!hid_test_restore && poll_suspended && mock_touch_closes == reads,
          "suspension at reload admission stops the reload before the registry");
    check(serial_reload_pending && (serial_event || key_timer),
          "reload stopped at admission stays pending with an event or a timer");
    if (!serial_event) fire_serial_key_timer(50);
    dispatch_serial_first();
    check(!serial_reload_pending && serial.number == 2 &&
          sertouch_settings_generation() == generation + 1, "the next event applies the stopped reload once");
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
    hid_test_serial_setting = NULL;
}

static void test_exit_at_serial_admission(int unload)
{
    cb = &cb_storage;
    start_real_serial();
    serial_real_io = 1;
    if (!unload) {
        static_boot = 1;
        serial.closing = SER_CLOSE_DUE;
        vxd_queue_serial();
    }
    serial_exit_on_restore = unload ? -1 : 2;
    if (unload) {
        cancel_poll_timer();
        hid_test_restore = exit_at_serial_admission;
    } else {
        during_serial_event = restore_at_serial_drain;
    }
    if (unload) vxd_control(0x1C, VMH, 0, 0, 0);
    else dispatch_serial_first();
    if (!hid_test_restore)
        printf("Serial %s admission: %u VCOMM calls after System_Exit\n",
               unload ? "stop" : "drain", serial_vcomm_calls - serial_calls_at_shutdown);
    check(!hid_test_restore && serial_exit == SERIAL_AT_SYSTEM_EXIT &&
          serial_vcomm_calls == serial_calls_at_shutdown && serial.port,
          unload ? "System_Exit at dynamic stop admission leaves VCOMM alone" :
                   "System_Exit at drain admission leaves VCOMM alone");
    hid_test_restore = NULL;
    kfree(serial.host);
    memset(&serial, 0, sizeof(serial));
    finish_serial_exit_case();
    serial_real_io = 0;
}

static void check_suspension_during_validation(void)
{
    hid_test_owner_status = NULL;
    check(!started && poll_suspended && !work_current() && serial.stale_bytes &&
          serial.release_owed, "poll owner validation sees the waiting read invalidated");
    longjmp(resume_serial_read, 1);
}

static void test_suspend_during_read_validation(void)
{
    cb = &cb_storage;
    start_real_serial();
    serial_real_io = 1;
    pnp_nnodes = 1;
    pnp_nodes[0].kind = PK_PCI;
    pnp_nodes[0].dn = 42;
    pnp_nodes[0].started = 2;
    hid_test_owner_status = check_suspension_during_validation;
    serial_suspend_on_read = 1;
    vxd_queue_serial();
    dispatch_serial_first();
    check(!hid_test_owner_status && serial_vcomm_calls == serial_calls_at_read,
          "a read returning during owner validation makes no more VCOMM calls");
    check(serial.port && !serial.release_owed,
          "the interrupted drain pays the release before unlocking");
    hid_test_owner_status = NULL;
    pnp_validate_owners(1);
    suspend_polling();
    pnp_init();
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
}

static void test_arrival_busy_pacing(void)
{
    unsigned i;
    int reads, early_reads, retry_reads;
    u32 clock_step = mock_systime_step;

    cb = &cb_storage;
    mock_init_state = SYSSTATE_KERNEL32INITED;
    tsc_per_ms = mock_systime_step = 0;
    start_real_serial();
    serial_real_io = 1;
    mock_plat_ddb = (u32)hid_test_plat;
    strcpy(mock_config_dir, "C:\\WIN\\");
    strcpy(mock_sysini, "[PLATDRV]\nOptions=/COM1\n");
    n_sysini = strlen(mock_sysini);
    cache_init_dirs();
    reads = mock_file_opens;
    core_pointer_enter();
    hid_plat_arrived((u32)hid_test_plat);
    dispatch_events();
    for (i = 0; i < 49; ++i) {
        ++mock_systime;
        fire_timer();
        dispatch_events();
    }
    early_reads = mock_file_opens - reads;
    check(early_reads == 2 && hid_serial_wait && !hid_plat_event,
          "PLAT options are read once across 49 busy polling opportunities");
    ++mock_systime;
    fire_hid_retry();
    dispatch_events();
    retry_reads = mock_file_opens - reads;
    check(retry_reads == 4 && hid_serial_wait,
          "a still-busy PLAT check reads options once more at 50 ms");
    core_pointer_leave();
    mock_systime += 50;
    fire_hid_retry();
    dispatch_events();
    printf("PLAT option file opens through 49, 50 and 100 ms: %d, %d, %d\n",
           early_reads, retry_reads, mock_file_opens - reads);
    check(mock_file_opens == reads + 6 && !hid_serial_wait && !hid_plat_event,
          "the paced PLAT check completes after the lock is released");
    mock_plat_ddb = 0;
    mock_config_dir[0] = 0;
    cancel_poll_timer();
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
    mock_systime_step = clock_step;
}

static void test_serial_dynamic_exit(void)
{
    cb = &cb_storage;
    pnp_init();
    static_boot = 0;
    serial_removes = serial_closes = 0;
    start_real_serial();
    cancel_poll_timer();
    serial_close_fail = 1;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && !serial_ready &&
          serial_shutdown_pending && !key_timer && !ev_pending && serial.port &&
          serial_removes == 1 && serial_closes == 1,
          "exit 9: refused unload owes a stop to the next exit request");
    check(!hid_exit_closed && !hid_unloading,
          "failed serial unload restores admission without closing input");
    serial_close_fail = 0;
    check(!vxd_control(0x1C, VMH, 0, 0, 0) && !serial_shutdown_pending &&
          !serial.port && !key_timer && !ev_pending &&
          serial_removes == 1 && serial_closes == 2,
          "exit 9: successful unload clears the owed stop");
    check(hid_exit_closed && hid_i2c_closing && hid_snap_closed && !hid_retry_timer,
          "successful serial unload commits input, I2C and diagnostic closure");
    finish_serial_exit_case();
}

static int dispatch_serial_appy(void)
{
    void (__cdecl *fn)(u32) = mock_serial_appy;

    if (!fn) return 0;
    mock_serial_appy = NULL;
    mock_context = 4;
    fn(0);
    mock_context = 0;
    return 1;
}

static void finish_port_case(void)
{
    mock_appy_state = 3;
    mock_thread = 1;
    during_vcomm_open = NULL;
    serial_ack_fail = 0;
    serial_error = 6;
    mock_serial_appy = NULL;
    serial_appy = 0;
    finish_serial_exit_case();
}

static void test_port_application_time(void)
{
    unsigned opens = serial_vcomm_opens, closes, requests, calls = serial_vcomm_calls;

    prepare_real_serial();
    requests = mock_serial_appy_calls;
    mock_appy_state = 1;
    test_open_serial(0, 0, 0, 1, 0);
    check(serial_vcomm_calls == calls && serial_vcomm_opens == opens && !serial.port,
          "port time: no VCOMM call before application time");
    check(serial_appy && mock_serial_appy_calls == requests + 1, "port time: the open requests application time");
    fire_timer();
    check(!serial_event && !serial_deferred, "port time: the timer queues no port work while a request is pending");
    vxd_queue_serial();
    dispatch_serial_first();
    check(serial_vcomm_calls == calls && mock_serial_appy_calls == requests + 1,
          "port time: a serial event leaves the open owed and makes no second request");
    check(dispatch_serial_appy() && !serial_appy && !serial_at_appy && real_sertouch_serving() &&
          serial_vcomm_opens == opens + 1, "port time: application time opens and sets up the port");
    calls = serial_vcomm_calls;
    vxd_queue_serial();
    dispatch_serial_first();
    check(serial_vcomm_calls > calls && !serial_appy && real_sertouch_serving(),
          "port time: the serial event still reads");

    closes = serial_closes;
    serial_ack_fail = 1;
    serial_error = SER_IE_NOPEN;
    vxd_queue_serial();
    dispatch_serial_first();
    check(serial.port && serial.closing && serial_closes == closes && serial_appy,
          "port time: a lost port waits for application time to close");
    serial_ack_fail = 0;
    dispatch_serial_appy();
    check(!serial.port && serial_closes == closes + 1, "port time: application time closes the lost port");

    /* VMM refuses the request: the next tick asks again. */
    mock_systime += SER_RETRY_MS;
    mock_serial_appy_fail = 1;
    requests = mock_serial_appy_calls;
    fire_timer();
    dispatch_serial_first();
    check(!serial_appy && mock_serial_appy_calls == requests + 1, "port time: a refused request is not pending");
    mock_serial_appy_fail = 0;
    fire_timer();
    dispatch_serial_first();
    check(serial_appy && dispatch_serial_appy() && real_sertouch_serving(),
          "port time: the next tick repeats a refused request");
    finish_port_case();
}

static void test_port_exit_without_application_time(void)
{
    unsigned closes, calls;

    start_real_serial();
    static_boot = 1;
    closes = serial_closes;
    calls = serial_vcomm_calls;
    mock_appy_state = 1;
    vxd_control(0x32, VMH, 0, 0, 0);
    check(serial.port && serial_shutdown_pending && serial_vcomm_calls == calls && serial_appy,
          "port exit: Kernel32_Shutdown leaves the close owed and returns");
    mock_appy_state = 0;
    mock_systime += KEY_RETRY_MS;
    fire_key_timer();
    dispatch_serial_first();
    check(!serial.port && !serial_shutdown_pending && serial_closes == closes + 1,
          "port exit: the retry closes once application time has ended");
    vxd_control(0x05, VMH, 0, 0, 0);
    check(!serial_appy && !mock_serial_appy, "port exit: System_Exit cancels the pending request");
    static_boot = 0;
    finish_port_case();
}

static void test_port_unload_without_application_time(void)
{
    unsigned closes;

    cb = &cb_storage;
    pnp_init();
    static_boot = 0;
    start_real_serial();
    cancel_poll_timer();
    closes = serial_closes;
    mock_appy_state = 1;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && serial.port && serial_closes == closes &&
          serial_shutdown_pending && serial_appy && mock_open_hooked,
          "port unload: outside application time the unload is refused and the close requested");
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && serial.port && serial_appy,
          "port unload: a second request asks for application time again");
    dispatch_serial_appy();
    check(!serial.port && serial_closes == closes + 1 && !serial_shutdown_pending,
          "port unload: application time closes the port");
    if (key_timer) fire_key_timer();
    dispatch_events();
    cancel_poll_timer();
    check(!vxd_control(0x1C, VMH, 0, 0, 0) && !mock_open_hooked && !mock_semaphores,
          "port unload: the next unload succeeds and removes the hook");
    finish_port_case();

    /* The first open waits for application time that never comes. */
    prepare_real_serial();
    mock_appy_state = 1;
    test_open_serial(0, 0, 0, 1, 0);
    cancel_poll_timer();
    check(serial_appy && !vxd_control(0x1C, VMH, 0, 0, 0) && !serial_appy && !mock_serial_appy,
          "port unload: a queued open request does not keep RDCHID loaded");
    finish_port_case();
}

/* RDCHID's thread returns from VCOMM while the other thread waits. */
static void end_own_open(void)
{
    check(open_waiters == 1 && !open_count && open_owner == 1, "port open: the other program waits before VCOMM");
    mock_thread = 1;
    vxd_serial_open_end();
    mock_thread = 2;
}

/* A nested open on the owner's own thread passes. */
static void nest_own_open(void)
{
    vxd_open_enter();
    vxd_open_leave();
}

static void test_port_hook_at_load(void)
{
    u32 state = mock_init_state;

    hid_cancel_arrival();
    mouse_route_setup();
    unhook_port_open();
    serial_test_configured = 1;
    mock_init_state = 0x40000000UL;
    mock_priority_fail = mock_retry_timeout_fail = 1;
    check(vxd_control(0x1B, VMH, 0, 0, 0) == 1 && !mock_open_hooked && !mock_semaphores,
          "port open: a refused load leaves no hook behind");
    mock_priority_fail = mock_retry_timeout_fail = 0;
    mouse_route_setup();
    mock_init_state = 0x40000000UL;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && mock_open_hooked,
          "port open: a load while Windows starts sets the hook");
    hid_cancel_arrival();
    unhook_port_open();
    mouse_route_setup();
    mock_init_state = SYSSTATE_KERNEL32INITED;
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && !mock_open_hooked,
          "port open: a load into a running Windows sets no hook");
    hid_cancel_arrival();
    serial_test_configured = 0;
    mock_init_state = state;
}

static void test_port_open_overlap(void)
{
    unsigned opens;

    prepare_real_serial();
    opens = serial_vcomm_opens;
    mock_thread = 2;
    vxd_open_enter();
    mock_thread = 1;
    test_open_serial(0, 0, 0, 1, 0);
    check(serial_vcomm_opens == opens && !serial.port && open_retry,
          "port open: another program's open keeps RDCHID out of VCOMM");
    fire_timer();
    check(!serial_event, "port open: the timer waits for the other open to end");
    mock_thread = 2;
    vxd_open_leave();
    mock_thread = 1;
    check(serial_event && !open_retry, "port open: the end of the other open queues the serial event");

    during_vcomm_open = nest_own_open;
    dispatch_serial_first();
    during_vcomm_open = NULL;
    check(serial_vcomm_opens == opens + 1 && real_sertouch_serving() && !open_owner && !open_count && !open_inside,
          "port open: RDCHID opens once the other open has ended");

    /* RDCHID is in VCOMM when another program opens a port. */
    mock_open_signals = mock_open_waits = mock_open_tokens = mock_open_stuck = 0;
    check(vxd_serial_open_begin() == 1, "port open: RDCHID becomes the owner");
    during_open_wait = end_own_open;
    mock_thread = 2;
    check(open_hook("LPT1", 5) == 0x20A1, "port open: the hook returns VCOMM's result");
    during_open_wait = NULL;
    check(mock_open_waits == 1 && mock_open_signals == 1 && !mock_open_tokens && !mock_open_stuck,
          "port open: the waiting program is released once");
    check(!open_owner && !open_count && !open_inside && !open_waiters, "port open: the counters return to zero");

    vxd_open_enter();
    mock_thread = 1;
    static_boot = 0;
    dispatch_events();
    if (key_timer) fire_key_timer();
    dispatch_events();
    cancel_poll_timer();
    check(!hid_exit_busy() && keyq_head == keyq_tail, "port open: nothing but the hook can refuse the unload");
    check(open_inside == 1 && vxd_control(0x1C, VMH, 0, 0, 0) == 1 && mock_open_hooked,
          "port open: a thread inside the hook refuses the unload");
    mock_thread = 2;
    vxd_open_leave();
    mock_thread = 1;
    dispatch_events();
    if (key_timer) fire_key_timer();
    dispatch_events();
    cancel_poll_timer();
    mock_open_unhook_fail = 1;
    check(!hid_exit_busy() && keyq_head == keyq_tail, "port open: nothing but the unhook can refuse the unload");
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && mock_open_hooked, "port open: a refused unhook refuses the unload");
    mock_open_unhook_fail = 0;
    if (key_timer) fire_key_timer();
    dispatch_events();
    cancel_poll_timer();
    check(!vxd_control(0x1C, VMH, 0, 0, 0) && !mock_open_hooked, "port open: unhooking frees the unload");
    finish_port_case();
}

static void test_port_open_protection(int semaphore)
{
    unsigned opens;

    prepare_real_serial();
    unhook_port_open();
    opens = serial_vcomm_opens;
    if (semaphore) mock_semaphore_fail = 1;
    else mock_open_hook_fail = 1;
    vxd_control(0x02, VMH, 0, 0, 0);
    dispatch_events();
    check(!open_hooked && serial_vcomm_opens == opens && !serial.port && serial.retrying,
          "port open: without the hook RDCHID refuses to open and retries");
    mock_semaphore_fail = mock_open_hook_fail = 0;
    /* Programs run by now, so the retry sets no hook. */
    mock_systime += SER_RETRY_MS;
    test_drain_serial();
    check(!mock_open_hooked && serial_vcomm_opens == opens && !serial.port,
          "port open: a retry sets no late hook");
    finish_port_case();

    prepare_real_serial();
    unhook_port_open();
    vxd_control(0x02, VMH, 0, 0, 0);
    check(mock_open_hooked, "port open: Init_Complete sets the hook for a configured port");
    unhook_port_open();
    hid_test_serial_setting = "";
    real_sertouch_init();
    hid_test_serial_setting = NULL;
    vxd_control(0x02, VMH, 0, 0, 0);
    check(!mock_open_hooked, "port open: no hook without a configured port");
    finish_port_case();
}

static void test_serial_exit_arrival(int during_close)
{
    unsigned version_calls;

    start_real_serial();
    cancel_poll_timer();
    mock_plat_ddb = (u32)hid_test_plat;
    serial_arrival_on_close = during_close;
    serial_close_fail = !during_close;
    check(vxd_control(0x1C, VMH, 0, 0, 0) == 1 && !serial_ready,
          during_close ? "dynamic exit refuses an arrival during close" :
                         "dynamic exit refuses an unfinished close");
    if (!during_close) hid_plat_arrived((u32)hid_test_plat);
    check(hid_plat_event && hid_arrival_priority, "refused dynamic exit admits a PLAT check");
    version_calls = hid_test_calls;
    dispatch_events();
    check(!hid_plat_event && hid_test_calls == version_calls + 1 && !serial_ready,
          "PLAT check runs after refused exit without reopening serial admission");
    serial_close_fail = 0;
    check(!vxd_control(0x1C, VMH, 0, 0, 0), "dynamic exit succeeds after the PLAT check");
    mock_plat_ddb = 0;
    finish_serial_exit_case();
}

static void notify_again_during_check(void)
{
    hid_test_during_version = NULL;
    hid_plat_arrived((u32)hid_test_plat);
    mock_arrival_fail = 1;
}

static void test_idle_arrival_retry(int source)
{
    unsigned calls;

    start_real_serial();
    cancel_poll_timer();
    mock_plat_ddb = (u32)hid_test_plat;
    if (source == 0) {
        mock_arrival_fail = serial_arrival_on_close = 1;
        check(vxd_control(0x1C, VMH, 0, 0, 0) == 1,
              "arrival during close refuses idle unload");
    } else if (source == 1) {
        mock_arrival_fail = 1;
        hid_plat_arrived(mock_plat_ddb);
    } else {
        hid_plat_arrived(mock_plat_ddb);
        hid_test_during_version = notify_again_during_check;
        dispatch_events();
    }
    check(hid_arrival_pending && !hid_plat_event && hid_retry_timer && mock_last_timeout_ms == 50,
          source == 0 ? "refused unload arms the idle arrival retry" :
          source == 1 ? "PLAT notification arms the idle arrival retry" :
                        "end of check arms the idle arrival retry");

    mock_arrival_fail = 0;
    calls = hid_test_calls;
    fire_hid_retry();
    check(hid_plat_event && vxd_control(0x1C, VMH, 0, 0, 0) == 1,
          "queued arrival check keeps the image loaded after retry");
    dispatch_events();
    dispatch_events();
    check(hid_test_calls == calls + 1 && !hid_plat_event && !hid_arrival_pending && !hid_retry_timer,
          "idle arrival retry runs the latched check once");
    check(!vxd_control(0x1C, VMH, 0, 0, 0), "unload succeeds after idle arrival retry");
    mock_plat_ddb = 0;
    finish_serial_exit_case();
}

static void test_serial_open_during_shutdown(void)
{
    unsigned opens;

    start_real_serial();
    opens = serial_vcomm_opens;
    core_pointer_enter();
    real_sertouch_stop();
    core_pointer_leave();
    serial_shutdown_on_alloc = 1;
    core_pointer_enter();
    real_sertouch_open(0, 0, 0, 1, 0);
    core_pointer_leave();
    check(!serial_shutdown_on_alloc && !serial_ready &&
          serial_vcomm_opens == opens && !serial.port && !serial.host,
          "serial allocation racing shutdown cannot enter VCOMM open");
    dispatch_events();
    finish_serial_exit_case();
}

static void test_serial_reload_api(int v86)
{
    u8 request[SER_HEADER_SIZE + sizeof(struct tw_cmd)] = {0}, buffer[sizeof(request)];
    struct tw_cmd cmd = {0};
    struct dioc_params dio = {0};
    u32 carry, event;
    u32 returned, reply[SER_HEADER_SIZE / sizeof(u32)];
    unsigned calls, reads;
    static const unsigned ops[] = { TWC_CALIB_ON, TWC_CALIB_OFF, TWC_MARK, TWC_SETCFG, TWC_LOG };
    unsigned i;

    hid_test_clear_diag();
    hid_test_serial_setting = "COM4";
    start_real_serial();
    serial_real_io = 1;
    rdch_put32(request, SER_HEADER_SIZE);
    rdch_put32(request + 4, SER_HEADER_VERSION);
    cmd.magic = TW_MAGIC;
    calls = serial_vcomm_calls;
    reads = mock_touch_closes;
    for (i = 0; i < sizeof(ops) / sizeof(ops[0]); ++i) {
        cmd.op = ops[i];
        memcpy(request + SER_HEADER_SIZE, &cmd, sizeof(cmd));
        memcpy(buffer, request, sizeof(buffer));
        hid_test_api(RDCHAPI_TOUCH_36, sizeof(buffer), v86, buffer, &carry);
        check(carry == (i != 2) && serial_vcomm_calls == calls && mock_touch_closes == reads,
              "811h non-reload command needs neither registry nor VCOMM");
    }
    cmd.op = TWC_RELOAD;
    memcpy(request + SER_HEADER_SIZE, &cmd, sizeof(cmd));
    hid_test_serial_setting = "COM2";
    mock_priority_fail = 1;
    memcpy(buffer, request, sizeof(buffer));
    check(hid_test_api(RDCHAPI_TOUCH_36, sizeof(buffer), v86, buffer, &carry) == RDCH_UNKNOWN &&
          carry && !serial_event && serial_vcomm_calls == calls && mock_touch_closes == reads,
          "36h reload reports busy when serial scheduling is refused");
    mock_priority_fail = 0;
    memcpy(buffer, request, sizeof(buffer));
    check(hid_test_api(RDCHAPI_TOUCH_36, sizeof(buffer), v86, buffer, &carry) == SER_HEADER_SIZE &&
          !carry && serial_event && serial_vcomm_calls == calls && mock_touch_closes == reads &&
          serial.open_number == 4, "36h reload queues without inline registry or VCOMM work");
    event = serial_event;
    memcpy(buffer, request, sizeof(buffer));
    check(hid_test_api(RDCHAPI_TOUCH_36, sizeof(buffer), v86, buffer, &carry) == SER_HEADER_SIZE &&
          !carry && event && serial_event == event, "36h reload merges a second pending request");
    reads = mock_touch_closes;
    dispatch_serial_first();
    i = mock_touch_closes;
    dispatch_events();
    check(serial.open_number == 2 && i > reads && mock_touch_closes == i,
          "36h reload applies once in the serial event");
    hid_test_serial_setting = "COM3";
    dio.code = RDCHCTL_TOUCH_811;
    dio.in = request;
    dio.in_size = sizeof(request);
    dio.out = reply;
    dio.out_size = sizeof(reply);
    dio.returned = &returned;
    check(!hid_test_dioc(&dio) && returned == SER_HEADER_SIZE && serial.open_number == 3,
          "811h DIOC reload applies synchronously");
    finish_serial_exit_case();
    dispatch_events();
    hid_test_serial_setting = NULL;
    serial_real_io = serial_ready = 0;
}

static void test_serial_options_unknown(int variant)
{
    rdch_u32 detail;
    unsigned opens = serial_vcomm_opens, i;
    int reads;
    u32 clock_step = mock_systime_step;

    cb = &cb_storage;
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    mock_systime_step = 0;
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    hid_test_version = HID_PLAT_INTREE_I2C_MIN_VERSION;
    hid_test_serial_setting = variant == 3 ? "COM2 elo" : "COM1 elo";
    mock_open_fail = serial_real_io = serial_real_stop = 1;
    strcpy(mock_config_dir, "C:\\WIN\\");
    vxd_control(0x00, VMH, 0, 0, 0);
    reset_serial_lifecycle();
    hid_test_clear_diag();
    hid_own_opts = 0;
    tsc_per_ms = 0;
    cache_init_dirs();
    core_up = serial_ready = 1;
    started = variant != 7;
    if (started) arm_poll_timer();
    memset(&serial, 0, sizeof(serial));
    sertouch_init();
    if (variant == 8) hid_plat_arrived(mock_plat_ddb);
    hid_coexist_refresh();
    dispatch_events();
    check(serial_vcomm_opens == opens + (variant == 3),
          "serial unknown PLAT options block only COM1");
    if (variant == 8) {
        check(hid_com1_seen && hid_com1_unresolved && !hid_serial_refresh && !hid_arrival_pending,
              "COM1 waits for options after validated PLAT publication");
        mock_plat_ddb = 0;
        mock_open_fail = 0;
        mock_systime += 2000;
        fire_timer();
        dispatch_events();
        check(!hid_com1_unresolved && serial_vcomm_opens == opens + 1 && serial.port,
              "options-only retry settles COM1 after PLAT disappears");
    } else if (variant == 7) {
        unsigned files = mock_file_opens;
        mock_systime += 70000;
        mock_open_fail = 0;
        strcpy(mock_sysini, "[platdrv]\n");
        n_sysini = strlen(mock_sysini);
        tsc_per_us = cb->tsc_khz = 1;
        check(!start_polling(VMH, &fakecrs, 1, 0), "serial options fixture starts polling");
        dispatch_events();
        check(mock_file_opens > files && serial_vcomm_opens == opens + 1 &&
              !hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail),
              "first poll start after 70 seconds reads options before expiry");
        cancel_poll_timer();
    } else if (variant >= 4) {
        unsigned files = mock_file_opens;
        suspend_serial_poll();
        suspend_polling();
        mock_systime += 70000;
        dispatch_events();
        check(mock_file_opens == files && !hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail),
              "suspended serial options neither reread nor expire");
        mock_open_fail = variant == 6;
        strcpy(mock_sysini, variant == 4 ? "[platdrv]\n" : "[platdrv]\nOptions=/D /COM1\n");
        n_sysini = strlen(mock_sysini);
        tsc_per_us = cb->tsc_khz = 1;
        check(!start_polling(VMH, &fakecrs, 1, 0), "serial options fixture resumes polling");
        dispatch_events();
        check(mock_file_opens > files, "resumed serial options are checked immediately");
        if (variant == 4)
            check(serial_vcomm_opens == opens + 1 && !hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail),
                  "readable options after resume permit COM1");
        else if (variant == 5)
            check(serial_vcomm_opens == opens && hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == 56,
                  "readable options after resume detect the COM1 debug copy");
        else {
            mock_systime += 59999;
            fire_timer();
            dispatch_events();
            check(!hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail),
                  "unreadable options have not expired just before 60 seconds after resume");
            ++mock_systime;
            fire_timer();
            dispatch_events();
            check(hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == 55,
                  "unreadable options expire at 60 seconds after resume");
        }
        cancel_poll_timer();
    } else if (variant < 2) {
        mock_open_fail = 0;
        strcpy(mock_sysini, variant ? "[platdrv]\n" : "[platdrv]\nOptions=/D /COM1\n");
        n_sysini = strlen(mock_sysini);
        reads = n_file_reads;
        mock_systime += 1999;
        fire_timer();
        dispatch_events();
        check(serial_vcomm_opens == opens && n_file_reads == reads,
              "serial options retry waits two seconds without rereading");
        ++mock_systime;
        fire_timer();
        dispatch_events();
        if (variant) {
            check(serial_vcomm_opens == opens + 1 && !hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail),
                  "serial options file without the entry permits COM1");
        } else {
            check(serial_vcomm_opens == opens && hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == 56 &&
                  detail == 1, "serial options retry finds the COM1 debug copy");
        }
    } else if (variant == 2) {
        for (i = 0; i < 30; ++i) {
            mock_systime += 2000;
            fire_timer();
            dispatch_events();
        }
        check(serial_vcomm_opens == opens && hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == 55 &&
              detail == 1, "serial options retry expires with reason 55");
        for (i = 0; i < RDCH_RF_SLOTS; ++i) {
            const u8 *record = hid_refusal_slots.record[i];
            if ((hid_refusal_slots.present & (1U << i)) &&
                rdch_get32(record + RDCH_RF_FUNCTION) == RDCH_FN_SERIAL_TOUCH) break;
        }
        check(i < RDCH_RF_SLOTS &&
              rdch_get32(hid_refusal_slots.record[i] + RDCH_RF_WAITED_MS) == 60000 &&
              rdch_get32(hid_refusal_slots.record[i] + RDCH_RF_WAIT_LIMIT_MS) == 60000,
              "serial options refusal records elapsed time and limit");
        hid_plat_arrived(mock_plat_ddb);
        hid_coexist_refresh();
        check(serial_vcomm_opens == opens, "direct refresh never opens a serial port");
        core_pointer_enter();
        dispatch_events();
        core_pointer_leave();
        mock_systime += HID_RETRY_MS;
        fire_hid_retry();
        dispatch_events();
        mock_open_fail = 0;
        strcpy(mock_sysini, "[platdrv]\n");
        n_sysini = strlen(mock_sysini);
        mock_systime += 2000;
        fire_timer();
        dispatch_events();
        check(serial_vcomm_opens == opens + 1 && !hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail),
              "serial PLAT arrival renews an expired options window");
    }
    core_pointer_enter();
    if (serial_real_stop) sample_test_work();
    sertouch_stop();
    core_pointer_leave();
    cancel_poll_timer();
    mock_open_fail = serial_real_io = serial_real_stop = 0;
    mock_plat_ddb = 0;
    hid_test_serial_setting = NULL;
    mock_config_dir[0] = 0;
    mock_systime_step = clock_step;
}

static void test_serial_controller_options(int variant)
{
    unsigned opens = serial_vcomm_opens;
    rdch_u32 detail;
    u32 old_step = mock_systime_step;

    cb = &cb_storage;
    mock_version = 0x40a;
    mock_systime_step = tsc_per_ms = 0;
    vxd_control(0, VMH, 0, 0, 0);
    reset_serial_lifecycle();
    hid_test_clear_diag();
    hid_own_opts = 0;
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_serial_setting = "COM1 elo";
    hid_test_serial_node_id = variant == 3 ? "ACPI\\PNP0F03\\1" :
                              variant == 4 ? "ACPI\\AMDI0010\\1" :
                                             "PCI\\VEN_8086&DEV_A36B\\1";
    strcpy(mock_mouse_loader, "PLAT.VXD");
    strcpy(mock_options, variant == 7 ? "/D" : variant == 1 || variant == 2 || variant >= 5 ? "" : "/COM1");
    hid_test_own_options = variant == 5 ? "/COM1" : variant == 7 ? "/D" : "";
    hid_read_own_options();
    if (variant == 6) {
        hid_test_dos_present = 1;
        fakevm.high = (u32)&hid_test_dos_cb - 0x2000;
        hid_test_dos_cb.magic = WIN_MAGIC;
        hid_test_dos_cb.size = sizeof(hid_test_dos_cb);
        hid_test_dos_cb.opts = OPT_COM1;
    }
    mock_options_read_fail = variant == 2 ? "Options" : NULL;
    mock_open_fail = 0;
    strcpy(mock_config_dir, "C:\\WIN\\");
    strcpy(mock_sysini, variant == 1 ? "[PLATDRV]\nOptions=/COM1\n" : "[PLATDRV]\n");
    n_sysini = strlen(mock_sysini);
    cache_init_dirs();
    core_up = started = serial_ready = serial_real_io = serial_real_stop = 1;
    arm_poll_timer();
    real_sertouch_init();
    hid_coexist_refresh();
    dispatch_events();
    check(serial_vcomm_opens == opens + (variant == 7), variant == 2 ?
          "unreadable controller options defer COM1" :
          variant == 1 ? "SYSTEM.INI /COM1 alone reserves COM1" :
          variant == 3 ? "PS/2 software /COM1 alone reserves COM1" :
          variant == 4 ? "ACPI controller /COM1 alone reserves COM1" :
          variant == 5 ? "RDCHID /COM1 alone reserves COM1" :
          variant == 6 ? "PLAT DOS control block /COM1 alone reserves COM1" :
          variant == 7 ? "/D alone permits COM1" :
                         "PCI controller /COM1 alone reserves COM1");
    if (variant == 2) {
        check(real_sertouch_options_due() == 0, "controller options wait before retrying");
        mock_systime += 2000;
        check(real_sertouch_options_due(), "controller options are due again after two seconds");
    } else if (variant != 7) {
        check(hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == 56 && detail == 1,
              "/COM1 alone records reason 56 and COM1 detail");
    }
    core_pointer_enter();
    real_sertouch_stop();
    core_pointer_leave();
    cancel_poll_timer();
    serial_real_stop = serial_real_io = serial_ready = core_up = started = 0;
    mock_options_read_fail = NULL;
    hid_test_own_options = NULL;
    hid_test_dos_present = fakevm.high = 0;
    hid_test_serial_node_id = NULL;
    mock_options[0] = mock_mouse_loader[0] = 0;
    mock_plat_ddb = 0;
    hid_test_serial_setting = NULL;
    mock_systime_step = old_step;
}

static u32 serial_reload_request(int defer)
{
    u8 request[SER_HEADER_SIZE + sizeof(struct tw_cmd)] = {0};
    u32 reply[SER_HEADER_SIZE / sizeof(u32)];
    struct tw_cmd cmd = {0};
    struct dioc_params dio = {0};
    u32 written;

    cmd.magic = TW_MAGIC;
    cmd.op = TWC_RELOAD;
    rdch_put32(request, SER_HEADER_SIZE);
    rdch_put32(request + 4, SER_HEADER_VERSION);
    memcpy(request + SER_HEADER_SIZE, &cmd, sizeof(cmd));
    dio.code = RDCHCTL_TOUCH_811;
    dio.in = request;
    dio.in_size = sizeof(request);
    dio.out = reply;
    dio.out_size = sizeof(reply);
    dio.returned = &written;
    if (defer) {
        u32 carry;
        hid_test_api(RDCHAPI_TOUCH_36, sizeof(request), 0, request, &carry);
        return carry;
    }
    return hid_test_dioc(&dio);
}

static int reload_for_overlap(void)
{
    hid_test_serial_setting = "COM1";
    return !serial_reload_request(0);
}

static void test_serial_registry_reload(int variant)
{
    struct tw_config cfg;
    unsigned closes;
    u32 port;
    int fault = variant < 2 || variant == 7;

    hid_test_serial_setting = "COM4";
    mock_touch_type = WINHID_REG_DWORD;
    mock_touch_len = sizeof(mock_touch_value);
    mock_touch_value = 1200;
    start_real_serial();
    serial_real_io = 1;
    hid_log_init(RDCH_LEVEL_NORMAL);
    serial.calibrating = 1;
    port = serial.port;
    cfg = serial.cfg;
    closes = serial_closes;
    mock_touch_value = 1500;
    hid_test_serial_setting = variant == 4 ? "" : "COM2";
    if (variant == 0 || variant == 2)
        mock_touch_open_result = variant ? TEST_REG_MISSING : TEST_REG_IO_FAILED;
    if (variant == 1 || variant == 3 || variant == 6 || variant == 7)
        mock_serial_query_result = variant == 3 ? TEST_REG_MISSING :
                                   variant == 6 ? TEST_REG_MORE_DATA : TEST_REG_IO_FAILED;
    if (variant == 5) mock_serial_type = 3;
    if (variant == 8) mock_touch_query_result = TEST_REG_IO_FAILED;
    if (variant == 7) {
        const char line[] = "sertouch: cannot read serial touch settings\n";
        u32 before = hid_log_head()->bytes;
        check(!serial_reload_request(1), "36h accepts the reload before the registry read");
        dispatch_serial_first();
        dispatch_events();
        check(!serial_reload_pending && !serial_event && hid_log_head()->bytes == before + sizeof(line) - 1 &&
              !memcmp(hid_log_head()->text + before, line, sizeof(line) - 1),
              "36h registry read error logs once and completes");
    } else {
        u32 result = serial_reload_request(0);
        check(result == (fault ? 30 : 0),
              variant == 0 ? "DIOC reports a key read fault" :
              variant == 1 ? "DIOC reports a SerialTouch read fault" :
                             "DIOC accepts absent settings or a Touch value default");
    }
    if (fault) {
        check(serial.port == port && serial.open_number == 4 && serial.number == 4 &&
              serial.calibrating && serial_closes == closes && !memcmp(&cfg, &serial.cfg, sizeof(cfg)) &&
              !memcmp(&cfg, &TouchHostEngine(serial.host)->cfg, sizeof(cfg)),
              "registry read fault preserves the port, setting, calibration and configuration");
    } else if (variant == 8) {
        check(serial.open_number == 2 && serial.calibrating && serial.cfg.hold_ms == 900,
              "Touch value read fault uses its default and opens the replacement");
    } else {
        check(!serial.port && !serial.number && serial_closes == closes + 1,
              "absent or unusable serial setting closes the port");
    }
    mock_touch_open_result = mock_serial_query_result = mock_touch_query_result = 0;
    mock_serial_type = REG_SZ;
    if (fault)
        check(!serial_reload_request(0) && serial.open_number == 2 && serial.calibrating &&
              serial.cfg.hold_ms == 1500,
              "reload after the registry fault opens the replacement with calibration");
    mock_touch_len = mock_touch_type = 0;
    mock_touch_value = 900;
    finish_serial_exit_case();
    dispatch_events();
    hid_test_serial_setting = NULL;
    serial_real_io = serial_ready = 0;
}

static void test_serial_registry_load_error(void)
{
    const char line[] = "sertouch: cannot read serial touch settings\n";
    vxd_control(0, VMH, 0, 0, 0);
    reset_serial_lifecycle();
    memset(&serial, 0, sizeof(serial));
    hid_log_init(RDCH_LEVEL_NORMAL);
    hid_test_serial_setting = "COM2";
    mock_touch_open_result = TEST_REG_IO_FAILED;
    real_sertouch_init();
    check(!serial.number && !serial.port && hid_log_head()->bytes == sizeof(line) - 1 &&
          !memcmp(hid_log_head()->text, line, sizeof(line) - 1),
          "registry read fault at load logs once and configures no port");
    mock_touch_open_result = 0;
    hid_test_serial_setting = NULL;
}

static void test_serial_reload_pending_options(void)
{
    rdch_u32 detail;
    unsigned opens;

    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    hid_test_serial_setting = "COM2";
    start_real_serial();
    serial_real_io = 1;
    hid_test_clear_diag();
    test_open_serial(0, OPT_COM1, 0, 1, 0);
    serial.calibrating = 1;
    opens = serial_vcomm_opens;
    mock_plat_ddb = 0;
    hid_serial_refresh = 1;
    hid_queue_arrival(0);
    check(hid_plat_event && serial.open_number == 2 && serial.port,
          "COM2 is calibrating with a fresh PLAT check queued");
    check(reload_for_overlap() && !serial.port && serial.options_waiting && !serial.options_known &&
          serial.calibrating && !hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail),
          "COM1 reload waits for the queued check without a stale debug refusal");
    dispatch_events();
    check(serial.port && serial.open_number == 1 && serial.calibrating &&
          serial_vcomm_opens == opens + 1 && !hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail),
          "queued check opens COM1 with calibration after PLAT leaves");
    finish_serial_exit_case();
    dispatch_events();
    hid_test_serial_setting = NULL;
    serial_real_io = serial_ready = 0;
}

static u32 reload_registry_interrupt;

static void suspend_serial_poll(void)
{
    u32 f = irq_save();
    poll_timer = 0;
    mark_poll_suspended();
    poll_transition = 1;
    irq_restore(f);
}

static void interrupt_reload_registry(void)
{
    serial_calls_at_shutdown = serial_vcomm_calls;
    if (reload_registry_interrupt) {
        vxd_control(reload_registry_interrupt, VMH, 0, 0, 0);
    } else {
        suspend_serial_poll();
        suspend_polling();
    }
}

static void test_serial_reload_registry_interrupt(u32 message)
{
    unsigned closes, opens;

    cb = &cb_storage;
    mock_init_state = 0x40000000UL;
    hid_test_serial_setting = "COM4";
    start_real_serial();
    serial_real_io = static_boot = 1;
    closes = serial_closes;
    opens = serial_vcomm_opens;
    reload_registry_interrupt = message;
    hid_test_during_serial_setting = interrupt_reload_registry;
    check(reload_for_overlap(), "DIOC reload accepts the registry change during interruption");
    hid_test_during_serial_setting = NULL;
    check(serial_vcomm_calls == serial_calls_at_shutdown && serial.open_number == 4 && serial.number == 1,
          message == 0x32 ? "shutdown in reload registry read leaves VCOMM to the owed stop" :
                            "suspension in reload registry read leaves VCOMM to resume");
    if (message == 0x32) {
        dispatch_events();
        check(serial_closes == closes + 1 && !serial.port && !serial_shutdown_pending,
              "the owed stop closes the port left by the reload");
    } else {
        check(!start_polling(VMH, &fakecrs, 1, 0), "polling resumes after interrupted reload");
        dispatch_serial_first();
        check(serial_closes == closes + 1 && serial_vcomm_opens == opens + 1 &&
              serial.open_number == 1 && sertouch_serving(),
              "first event after resume closes the old port and opens the new port");
    }
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
    dispatch_events();
    hid_test_serial_setting = NULL;
}

static void test_serial_reload_timer(void)
{
    u8 request[SER_HEADER_SIZE + sizeof(struct tw_cmd)] = {0};
    struct tw_cmd cmd = {0};
    u32 carry, generation;
    unsigned closes, reads;

    hid_test_serial_setting = "COM4";
    start_real_serial();
    serial_real_io = 1;
    closes = serial_closes;
    generation = sertouch_settings_generation();
    rdch_put32(request, SER_HEADER_SIZE);
    rdch_put32(request + 4, SER_HEADER_VERSION);
    cmd.magic = TW_MAGIC;
    cmd.op = TWC_RELOAD;
    memcpy(request + SER_HEADER_SIZE, &cmd, sizeof(cmd));
    hid_test_serial_setting = "COM2";
    check(hid_test_api(RDCHAPI_TOUCH_36, sizeof(request), 0, request, &carry) == SER_HEADER_SIZE &&
          !carry && serial_event, "36h reload is accepted before polling suspends");
    core_pointer_enter();
    suspend_serial_poll();
    suspend_polling();
    sertouch_release();
    dispatch_serial_first();
    check(serial_reload_pending && !serial_event && key_timer && mock_last_timeout_ms == 50,
          "busy serial event arms a timer for the accepted reload");
    core_pointer_leave();
    fire_serial_key_timer(50);
    dispatch_serial_first();
    reads = mock_touch_closes;
    fire_serial_key_timer(50);
    dispatch_events();
    check(!serial_reload_pending && !key_timer && serial.number == 2 && !serial.port &&
          serial_closes == closes + 1 && sertouch_settings_generation() == generation + 1 &&
          mock_touch_closes == reads, "timer applies the accepted reload once without a notification");
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
    hid_test_serial_setting = NULL;
}

static void arrival_inside_registry_read(void)
{
    check(sertouch_configured(), "arrival sees COM2 throughout the COM1 registry read");
    dispatch_events();
}

static void reload_inside_arrival(void)
{
    check(reload_for_overlap(), "DIOC reload succeeds while the arrival check has sampled COM2");
}

static void test_unlisted_plat(int scenario)
{
    u32 saved_ddb[sizeof(hid_test_plat) / sizeof(hid_test_plat[0])];
    u32 saved_table[2];
    u32 saved_version = hid_test_version, saved_caps = hid_test_caps;
    unsigned calls, round;

    hid_test_serial_setting = "COM2";
    start_real_serial();
    serial_real_io = 1;
    mock_plat_ddb = 0;
    hid_test_version = HID_PLAT_INTREE_I2C_MIN_VERSION;
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    if (scenario == 2) {
        cancel_poll_timer();
        mock_arrival_fail = 1;
    }
    if (scenario == 3) mock_plat_ddb = (u32)hid_test_plat;
    hid_plat_arrived((u32)hid_test_plat);
    if (scenario == 3) {
        hid_test_during_init_state = reload_inside_arrival;
        dispatch_events();
        mock_plat_ddb = 0;
        check(!hid_plat_event && hid_serial_refresh && hid_serial_wait,
              "settings change defers a fresh serial check");
    }
    calls = hid_test_calls;
    memcpy(saved_ddb, hid_test_plat, sizeof(saved_ddb));
    memcpy(saved_table, hid_test_table, sizeof(saved_table));
    memset(hid_test_plat, 0xa5, sizeof(hid_test_plat));
    memset(hid_test_table, 0xa5, sizeof(hid_test_table));
    if (scenario == 1) {
        core_pointer_enter();
        dispatch_events();
        check(!hid_plat_event && hid_arrival_pending, "busy pointer lock latches the consumed PLAT arrival");
        core_pointer_leave();
    }
    mock_arrival_fail = 0;
    dispatch_events();
    for (round = 0; hid_retry_timer && round <= HID_ARRIVAL_LOOKUPS; ++round) {
        mock_systime += HID_RETRY_MS;
        fire_hid_retry();
        dispatch_events();
    }
    check(!hid_plat_event && !hid_arrival_pending && !hid_retry_timer &&
          hid_test_calls == calls && hid_coexist_allowed(HID_PS2),
          scenario == 0 ? "unlisted PLAT exhausts lookup rounds without a DDB service call" :
          scenario == 1 ? "lookup stays bounded while a pointer lock delays serial work" :
          scenario == 2 ? "refused event retries lookup without using the retired DDB" :
                          "settings retry reacquires PLAT facts without using the retired DDB");
    memcpy(hid_test_plat, saved_ddb, sizeof(saved_ddb));
    memcpy(hid_test_table, saved_table, sizeof(saved_table));
    hid_test_version = saved_version;
    hid_test_caps = saved_caps;
    cancel_poll_timer();
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
    hid_test_serial_setting = NULL;
}

/* A refused image reference opens one lookup budget per PLAT notification:
   a later check without a notification, such as the COM1 follow-up, does
   not open another. */
static void test_lookup_budget_once(void)
{
    u32 f;
    int opened, reopened, renewed;

    mouse_route_setup();
    hid_cancel_arrival();
    hid_i2c_stop();
    core_up = started = poll_timer = 1;
    fixture_image_addref_error = I2C_IF_NOT_READY;
    hid_coexist_refresh();
    f = irq_save();
    opened = hid_arrival_pending && !hid_arrival_rounds;
    hid_arrival_rounds = HID_ARRIVAL_LOOKUPS;
    hid_expire_arrival();
    irq_restore(f);
    hid_cancel_retry();
    hid_coexist_refresh();
    f = irq_save();
    reopened = hid_arrival_pending;
    irq_restore(f);
    hid_plat_arrived(mock_plat_ddb);
    f = irq_save();
    renewed = hid_arrival_pending && !hid_arrival_rounds;
    irq_restore(f);
    check(opened && !reopened && renewed,
          "a refused image reference opens one lookup budget per PLAT notification");
    /* A granted last round that holds nothing ends the budget too. */
    dispatch_events();
    hid_cancel_retry();
    f = irq_save();
    hid_arrival_pending = 1;
    hid_arrival_rounds = HID_ARRIVAL_LOOKUPS;
    irq_restore(f);
    hid_arrival_at_appy(0);
    hid_cancel_retry();
    f = irq_save();
    opened = hid_arrival_pending;
    irq_restore(f);
    hid_coexist_refresh();
    f = irq_save();
    reopened = hid_arrival_pending;
    irq_restore(f);
    check(!opened && !reopened && hid_lookup_spent,
          "a granted last lookup that holds nothing ends the budget");
    /* So does a last round whose probe a foreign mouse route skips. */
    hid_plat_arrived(mock_plat_ddb);
    dispatch_events();
    hid_cancel_retry();
    f = irq_save();
    hid_arrival_pending = 1;
    hid_arrival_rounds = HID_ARRIVAL_LOOKUPS;
    irq_restore(f);
    hid_mouse_selection = HID_MOUSE_FOREIGN;
    hid_arrival_at_appy(0);
    hid_cancel_retry();
    hid_mouse_selection = HID_MOUSE_UNKNOWN;
    hid_coexist_refresh();
    f = irq_save();
    reopened = hid_arrival_pending;
    irq_restore(f);
    check(!reopened && hid_lookup_spent && hid_lookup_spent_generation == hid_plat_generation,
          "a last lookup skipped for a foreign mouse ends the budget");
    /* A held image ends the spent budget: a later refusal gets its own. */
    fixture_image_addref_error = 0;
    hid_coexist_refresh();
    renewed = !hid_lookup_spent;
    hid_i2c_stop();
    fixture_image_addref_error = I2C_IF_NOT_READY;
    hid_coexist_refresh();
    f = irq_save();
    reopened = hid_arrival_pending && !hid_arrival_rounds;
    irq_restore(f);
    check(renewed && reopened, "a held image lets a later refusal open a new lookup budget");
    fixture_image_addref_error = 0;
    hid_cancel_arrival();
    core_up = started = poll_timer = 0;
    dispatch_events();
}

/* Serial touch reads and ticks through the core poll: the dynamic load's
   idle core stays up while it is configured. */
static void test_dynamic_core_serial(void)
{
    hid_test_serial_setting = "COM2";
    start_real_serial();
    hid_i2c_stop();
    mcb_sel = 0;
    {
        u32 f = irq_save();
        int lookup_wait, lookup_open, notified_wait, notified_open;
        /* The startup lookup and its queued callback are no PLAT notification. */
        hid_arrival_pending = hid_arrival_dynamic = 1;
        hid_plat_event = 1;
        lookup_wait = vxd_serial_check_pending();
        lookup_open = vxd_serial_open_allowed(0, 1);
        hid_arrival_dynamic = 0;
        notified_wait = vxd_serial_check_pending();
        notified_open = vxd_serial_open_allowed(0, 2);
        hid_arrival_pending = hid_plat_event = hid_serial_refresh = 0;
        irq_restore(f);
        check(!lookup_wait && lookup_open && notified_wait && !notified_open,
              "dynamic load: a queued startup lookup neither holds a COM1 reload nor an open");
    }
    hid_dynamic_core = 1;
    hid_quiesce_dynamic_core();
    check(vxd_core_up() && started && !poll_suspended && serial.port,
          "dynamic load: configured serial touch keeps the standalone core");
    hid_test_serial_setting = NULL;
    check(!serial_reload_request(0), "dynamic load: a reload turns serial touch off");
    dispatch_events();
    hid_quiesce_dynamic_core();
    check(!vxd_core_up() && !started && poll_suspended && !serial.port,
          "dynamic load: the core quiesces once serial touch is off");
    hid_dynamic_core = 0;
    finish_serial_exit_case();
    poll_suspended = 0;
}

static void test_serial_lookup_before_com1(int publish)
{
    unsigned opens, round;
    rdch_u32 detail;

    hid_test_serial_setting = publish == 2 ? "COM1" : "COM2";
    start_real_serial();
    opens = serial_vcomm_opens;
    mock_plat_ddb = publish == 2 ? (u32)hid_test_plat : 0;
    strcpy(mock_config_dir, "C:\\WIN\\");
    strcpy(mock_sysini, "[PLATDRV]\nOptions=/COM1\n");
    n_sysini = strlen(mock_sysini);
    cache_init_dirs();
    if (publish == 2) fail_appy = thk_hid_arrival_appy;
    hid_plat_arrived((u32)hid_test_plat);
    if (publish != 2)
        check(reload_for_overlap(), "COM1 reload is accepted while PLAT publication is pending");
    dispatch_events();
    for (round = 0; round < HID_ARRIVAL_LOOKUPS; ++round) {
        check(hid_arrival_pending && hid_retry_timer && serial_vcomm_opens == opens,
              "unlisted PLAT keeps COM1 closed while a lookup round is owed");
        if (publish == 1 && round == 1) mock_plat_ddb = (u32)hid_test_plat;
        mock_systime += HID_RETRY_MS;
        fire_hid_retry();
        dispatch_events();
        if (publish == 1 && round == 1) break;
    }
    if (publish != 1) {
        if (!publish)
            check(!hid_arrival_pending && serial_vcomm_opens == opens && !serial.port,
                  "F3 last empty PLAT round keeps COM1 closed");
        if (publish == 2)
            check(vxd_core_up() && !hid_arrival_pending && hid_retry_timer &&
                  hid_serial_refresh && hid_serial_arrival && serial_vcomm_opens == opens,
                  "F3 last refused Appy round on a running core hands COM1 to a scheduled serial check");
        fail_appy = NULL;
        mock_plat_ddb = (u32)hid_test_plat;
        mock_systime += 2000;
        if (hid_retry_timer) fire_hid_retry();
        else fire_timer();
        dispatch_events();
    }
    check(!hid_arrival_pending && serial_vcomm_opens == opens && !serial.port &&
          hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == 56 && detail == 1,
          publish == 1 ? "published PLAT supplies /COM1 and refuses the open" :
          publish == 2 ? "F3 later pageable check resolves the final Appy refusal" :
                         "F3 PLAT published after lookup expiry refuses the open");
    mock_plat_ddb = 0;
    hid_test_serial_setting = NULL;
    mock_config_dir[0] = 0;
    finish_serial_exit_case();
}

static void notify_during_core_allocation(void)
{
    mock_during_heap_alloc = NULL;
    hid_plat_arrived((u32)hid_test_plat);
}

static void test_arrival_after_core_start_fails(void)
{
    unsigned lookups = hid_test_plat_lookups;

    vxd_control(0, VMH, 0, 0, 0);
    reset_serial_lifecycle();
    hid_test_clear_diag();
    cb = NULL;
    mock_plat_ddb = (u32)hid_test_plat;
    mock_heap_fail = mock_arrival_fail = 1;
    mock_during_heap_alloc = notify_during_core_allocation;
    check(start_polling(VMH, &fakecrs, 1, 0) && !poll_timer && !core_up,
          "failed core allocation cancels the poll timer");
    check(!mock_during_heap_alloc && !hid_plat_event && hid_retry_timer &&
          mock_last_timeout_ms == 50, "poll cancellation arms the pending arrival retry");
    mock_heap_fail = mock_arrival_fail = 0;
    fire_hid_retry();
    dispatch_events();
    dispatch_events();
    check(!hid_retry_timer && !hid_arrival_pending && !hid_plat_event && hid_test_plat_lookups == lookups + 1,
          "poll cancellation retry runs exactly one arrival check");
    check(!vxd_control(0x1C, VMH, 0, 0, 0), "unload succeeds after the cancellation retry");
    mock_plat_ddb = 0;
    cb = &cb_storage;
}

static void test_serial_reload_overlap(int nested_arrival)
{
    unsigned opens, applies;
    rdch_u32 detail;

    cb = &cb_storage;
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    hid_test_serial_setting = "COM2";
    start_real_serial();
    serial_real_io = 1;
    opens = serial_vcomm_opens;
    applies = serial_opens;
    hid_test_clear_diag();
    hid_own_opts = 0;
    mock_plat_ddb = 0; /* PLAT can publish after notifying RDCHID. */
    hid_test_serial_node_id = "PCI\\VEN_8086&DEV_A36B\\1";
    strcpy(mock_mouse_loader, "PLAT.VXD");
    strcpy(mock_options, "/COM1");
    strcpy(mock_config_dir, "C:\\WIN\\");
    strcpy(mock_sysini, "[PLATDRV]\n");
    n_sysini = strlen(mock_sysini);
    cache_init_dirs();
    hid_plat_arrived((u32)hid_test_plat);
    if (nested_arrival) {
        hid_test_during_serial_setting = arrival_inside_registry_read;
        check(reload_for_overlap(), "DIOC reload succeeds with an arrival dispatched during registry read");
        hid_test_during_serial_setting = NULL;
    } else {
        mock_plat_ddb = (u32)hid_test_plat;
        hid_test_during_init_state = reload_inside_arrival;
        dispatch_events();
    }
    check(serial_opens == applies && !hid_plat_event && hid_retry_timer &&
          (nested_arrival ? hid_arrival_pending : hid_serial_refresh && hid_serial_wait),
          "overlapping reload leaves a lookup or serial recheck owed");
    mock_plat_ddb = (u32)hid_test_plat;
    mock_systime += 50;
    fire_hid_retry();
    dispatch_events();
    check(!serial.port && serial_vcomm_opens == opens &&
          hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == 56 && detail == 1,
          "COM2 to COM1 reload overlapping PLAT never opens the debug port");
    finish_serial_exit_case();
    dispatch_events();
    serial_real_io = serial_ready = 0;
    mock_plat_ddb = 0;
    hid_test_serial_setting = hid_test_serial_node_id = NULL;
    mock_options[0] = mock_mouse_loader[0] = mock_config_dir[0] = 0;
}

static void serial_ready_during_options(void)
{
    hid_check_dynamic_ready();
}

static void test_serial_early_dynamic(int checking)
{
    unsigned opens = serial_vcomm_opens;

    dyn_state = 0;
    kernel_gone = 0;            /* the load clears it */
    serial_exit = SERIAL_RUNNING;
    serial_ready = 0;
    hid_test_clear_diag();
    mock_version = 0x40a;
    mock_init_state = 0x30000000UL;
    serial_real_io = serial_real_stop = 1;
    hid_test_serial_setting = "COM2 elo";
    check(!vxd_control(0x1B, VMH, 0, 0, 0) && !hid_diag_ready && !serial_ready,
          "serial early dynamic init defers readiness");
    cb = &cb_storage;
    core_up = started = poll_timer = 1;
    vxd_poll_appy(0);
    check(serial_vcomm_opens == opens, "serial early dynamic poll waits for VxD init");
    mock_init_state = 0x40000000UL;
    if (checking) {
        u32 caps = hid_test_caps;
        mock_plat_ddb = (u32)hid_test_plat;
        hid_test_caps |= PLAT_CAP_INPUT;
        hid_test_during_init_state = serial_ready_during_options;
        hid_coexist_refresh();
        hid_test_during_init_state = NULL;
        hid_test_caps = caps;
        check(serial_ready && hid_plat_event && serial_vcomm_opens == opens,
              "serial readiness during coexistence queues a fresh check");
    } else {
        vxd_poll_appy(0);
        vxd_poll_appy(0);
    }
    dispatch_events();
    check(serial_ready && hid_diag_ready && serial_vcomm_opens == opens + 1,
          checking ? "fresh coexistence check opens serial once" :
                     "serial early dynamic poll opens once without Init_Complete");
    mock_plat_ddb = 0;
    core_pointer_enter();
    if (serial_real_stop) sample_test_work();
    sertouch_stop();
    core_pointer_leave();
    hid_test_serial_setting = NULL;
    serial_real_io = serial_real_stop = 0;
}

static void test_serial_retry_poll(int arrival)
{
    unsigned opens;
    u32 old_step = mock_systime_step;

    cb = &cb_storage;
    mock_version = 0x40a;
    mock_systime_step = tsc_per_ms = 0;
    vxd_control(0, VMH, 0, 0, 0);
    reset_serial_lifecycle();
    core_up = started = serial_ready = serial_real_stop = serial_real_io = 1;
    arm_poll_timer();
    init_real_serial_default();
    serial_open_fail = 1;
    real_sertouch_open(0, 0, 0, 1, 0);
    serial_open_fail = 0;
    opens = serial_vcomm_opens;

    mock_systime += 1999;
    fire_timer();
    dispatch_events();
    check(serial_vcomm_opens == opens, "serial poll waits two seconds after a failed open");
    ++mock_systime;
    fire_timer();
    if (arrival) {
        mock_plat_ddb = (u32)hid_test_plat;
        vxd_queue_serial();
        hid_plat_arrived((u32)hid_test_plat);
    }
    check(serial_vcomm_opens == opens, "serial timer and PLAT notification do not open");
    vmm_begin_crit();
    dispatch_serial_first();
    check(serial_event && serial_vcomm_opens == opens,
          "serial priority event waits for the critical section");
    vmm_end_crit();
    dispatch_serial_first();
    check(serial_vcomm_opens == opens + !arrival,
          arrival ? "serial event waits for the pending PLAT decision" :
                    "serial poll dispatch retries the failed open");
    if (arrival) {
        dispatch_events();
        check(serial_vcomm_opens == opens + 1, "PLAT check opens after the pending decision");
    }
    mock_plat_ddb = 0;
    core_pointer_enter();
    real_sertouch_stop();
    core_pointer_leave();
    cancel_poll_timer();
    serial_real_stop = serial_real_io = serial_ready = core_up = started = 0;
    mock_systime_step = old_step;
}

static void test_serial_open_gate(int path)
{
    struct tw_cmd cmd = {0};
    u8 request[SER_HEADER_SIZE + sizeof(cmd)] = {0}, reply[SER_HEADER_SIZE];
    u32 written, detail, old_step = mock_systime_step;
    unsigned opens = serial_vcomm_opens;

    cb = &cb_storage;
    mock_version = 0x40a;
    mock_systime_step = tsc_per_ms = 0;
    vxd_control(0, VMH, 0, 0, 0);
    reset_serial_lifecycle();
    hid_test_clear_diag();
    hid_own_opts = 0;
    mock_plat_ddb = (u32)hid_test_plat;
    mock_open_fail = 0;
    strcpy(mock_config_dir, "C:\\WIN\\");
    strcpy(mock_sysini, "[PLATDRV]\n");
    n_sysini = strlen(mock_sysini);
    cache_init_dirs();
    hid_test_serial_setting = path == 1 ? "COM2" : "COM1";
    core_up = started = serial_ready = serial_real_io = serial_real_stop = 1;
    arm_poll_timer();
    real_sertouch_init();
    if (path == 0) {
        serial_open_fail = 1;
        core_pointer_enter();
        real_sertouch_open(0, 0, 0, 1, 0);
        core_pointer_leave();
        serial_open_fail = 0;
        opens = serial_vcomm_opens;
        mock_systime += 2000;
        serial_arrival_on_alloc = 1;
        vxd_queue_serial();
        dispatch_serial_first();
    } else if (path == 1) {
        hid_coexist_refresh();
        dispatch_events();
        check(serial.open_number == 2 && serial.port, "serial reload starts with COM2 serving");
        opens = serial_vcomm_opens;
        strcpy(mock_sysini, "[PLATDRV]\nOptions=/COM1\n");
        n_sysini = strlen(mock_sysini);
        hid_plat_arrived((u32)hid_test_plat);
        hid_test_serial_setting = "COM1";
        cmd.magic = TW_MAGIC;
        cmd.op = TWC_RELOAD;
        rdch_put32(request, SER_HEADER_SIZE);
        rdch_put32(request + 4, SER_HEADER_VERSION);
        memcpy(request + SER_HEADER_SIZE, &cmd, sizeof(cmd));
        core_pointer_enter();
        check(!real_sertouch_control(RDCHCTL_TOUCH_811, request, sizeof(request),
                                     reply, sizeof(reply), &written, 0),
              "serial reload accepts the changed port setting");
        core_pointer_leave();
    } else {
        serial_arrival_on_alloc = 1;
        hid_plat_arrived((u32)hid_test_plat);
        dispatch_events();
    }
    check(!serial_arrival_on_alloc && hid_arrival_pending && serial_vcomm_opens == opens && !serial.port,
          path == 0 ? "arrival during serial event blocks its open" :
          path == 1 ? "latched arrival blocks COM1 open during reload" :
                      "newer arrival blocks open by the running coexistence check");
    dispatch_events();
    check(!serial.port && serial_vcomm_opens == opens &&
          hid_test_reason(RDCH_FN_SERIAL_TOUCH, &detail) == 56 && detail == 1,
          "pending coexistence check refuses COM1 without opening it");
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
    mock_plat_ddb = 0;
    hid_test_serial_setting = NULL;
    mock_systime_step = old_step;
}

static void fill_key_queue(void)
{
    static const u8 keys[] = {0x20, 0xe0, 0x1d, 0x21};
    unsigned i;

    plat_key(keys, sizeof(keys));
    for (i = 0; i < sizeof(keyq); ++i) plat_key(keys, 1);
}

static void test_full_key_shutdown(void)
{
    struct tw_out ctrl = {0};
    TOUCH_STATE *engine;

    mock_version = 0x40a;
    mock_init_state = 0x20000000UL;
    mock_key_limit = 64;
    start_real_serial();
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    ctrl.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &ctrl);
    dispatch_events();
    check(mock_last_key == 0x1d, "full shutdown queue starts with Ctrl delivered");
    fill_key_queue();
    vxd_control(0x32, VMH, 0, 0, 0);
    check(!serial.port && mock_last_key == 0x9d, "full shutdown queue delivers Ctrl break");
    finish_serial_exit_case();
}

static void test_shutdown_key_timer_with_poll(void)
{
    struct tw_out ctrl = {0};
    TOUCH_STATE *engine;
    u32 delivered;

    mock_version = 0x40a;
    mock_init_state = 0x20000000UL;
    mock_key_limit = 64;
    start_real_serial();
    serial_real_io = 1;
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    ctrl.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &ctrl);
    dispatch_events();
    check(mock_last_key == 0x1d, "shutdown key timer fixture delivers Ctrl make");
    mock_key_limit = 0;
    mock_global_fail = 1;
    vxd_control(0x32, VMH, 0, 0, 0);
    check(!serial.port && !serial_shutdown_pending && keyq_head != keyq_tail && poll_timer &&
          key_timer && mock_key_timeout == key_timer,
          "shutdown arms the key timer for the owed break with polling armed");
    mock_poll_fail = 1;
    fire_timer();
    check(!poll_timer && !mock_poll_timeout, "shutdown poll timer fails to rearm");
    mock_global_fail = mock_poll_fail = 0;
    mock_key_limit = 64;
    fire_key_timer();
    dispatch_events();
    check(mock_last_key == 0x9d && keyq_head == keyq_tail,
          "shutdown key timer delivers Ctrl break after poll rearm fails");
    delivered = n_keys;
    vxd_control(0x06, VMH, 0, 0, 0);
    fire_key_timer();
    dispatch_events();
    check(n_keys == delivered && !key_timer && !mock_key_timeout,
          "critical exit leaves no key retry or delivery");
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
}

/* serve: 0 nothing, 1 all events, 2 the reserved event but not SHELL's. */
static int paced_ticks(int ms, int serve)
{
    int before = n_poll_appy;

    for (; ms > 0; ms -= 16) {
        mock_systime += 16;
        fire_timer();
        if (serve == 1) dispatch_events();
        else if (serve) dispatch_poll_priority();
    }
    return n_poll_appy - before;
}

/* Ticks until an event is reserved, or with shell set, until SHELL has it. */
static void wait_for_poll(int shell)
{
    int i;

    for (i = 0; i < 1000 && !(shell ? poll_appy != NULL : ev_pending & EV_POLL); i++)
        paced_ticks(16, shell ? 2 : 0);
    check(i < 1000, "Appy pace: a look is asked for in time");
}

/* Record 0025, section 3.1.1: how often the poll goes to application time. */
static void test_appy_pace(int version)
{
    u32 step = mock_systime_step;
    int i, n, before_ends;

    mock_version = version;
    reset_serial_lifecycle();
    mock_init_state = 0x40000000UL;
    mock_systime_step = tsc_per_ms = 0;
    cb = &cb_storage;
    started = core_up = 1;
    ev_pending = serial_ready = serial_init_pending = serial_deferred = poll_deferred = ps2_resume_pending = 0;
    poll_priority = 0;
    poll_appy = NULL;
    paced_polls = 1;
    n = n_core_poll;
    paced_ticks(1100, 1);
    n = n_core_poll - n;
    check(n >= 1 && n <= 2, "Appy pace: the first polls after a start");
    n = n_core_poll;
    i = paced_ticks(10000, 1);
    check(i >= 9 && i <= 10 && n_core_poll - n == i, "Appy pace: an idle core asks once a second");

    mock_smb_recover = 1;
    check(paced_ticks(160, 1) == 10, "Appy pace: a pad to set up again gets each tick");
    mock_smb_recover = 0;
    ps2_resume_pending = 1;
    check(paced_ticks(64, 1) == 1 && !ps2_resume_pending, "Appy pace: a resume is served at once and only once");
    serial_init_pending = 1;
    mock_init_state = 0;
    check(paced_ticks(160, 1) == 10, "Appy pace: a load that waits for Windows gets each tick");
    mock_init_state = 0x40000000UL;
    serial_init_pending = 0;

    /* PS/2 and SMBus steps of the poll itself. */
    if (version >= 0x40A) {
        ps2_on = ps2_id = 0;
        ps2_recover_irq = 12;
        ps2_recover_ms = plat_ms() - PS2_RECOVER_INTERVAL + 320;
        appy_done_ms = plat_ms();
        paced_ticks(300, 0);
        check(!(ev_pending & EV_POLL), "Appy pace: nothing is reserved before a timed PS/2 restart is due");
        check(paced_ticks(48, 0) == 0 && (ev_pending & EV_POLL),
              "Appy pace: a timed PS/2 restart asks when its time comes");
        ps2_recover_irq = 0;
        dispatch_events();
        paced_ticks(32, 1);
        ps2_on = 1;
        ps2_id = 3;
        relative_reprobe = 1;
        fire_timer();
        check(ev_pending & EV_POLL, "Appy pace: a PS/2 mouse that reset itself asks at once");
        relative_reprobe = ps2_on = ps2_id = 0;
        dispatch_events();
        paced_ticks(32, 1);
        smb_reprobe = 1;
        fire_timer();
        check(ev_pending & EV_POLL, "Appy pace: a new SMBus grant asks at once");
        dispatch_events();
        check(!smb_reprobe && !paced_ticks(160, 1), "Appy pace: the grant is served once");
        pnp_active = restart_pci = 1;
        last_sync_ms = plat_ms() - 480;
        i = paced_ticks(16, 0);
        n = ev_pending & EV_POLL;
        paced_ticks(16, 0);
        check(!i && !n && (ev_pending & EV_POLL), "Appy pace: a controller to restart asks after its 500 ms");
        restart_pci = pnp_active = 0;
        dispatch_events();
        paced_ticks(32, 1);
    }

    /* One request at a time in both stages, however long Windows takes. */
    paced_ticks(1100, 1);
    n_poll_twice = 0;
    check(!paced_ticks(20000, 0) && (ev_pending & EV_POLL) && poll_priority,
          "Appy pace: one event is reserved at most");
    n = n_poll_appy;
    dispatch_poll_priority();
    paced_ticks(20000, 2);
    check(n_poll_appy == n + 1 && poll_appy && !n_poll_twice && !poll_priority,
          "Appy pace: one request is in SHELL's queue at most");
    dispatch_events();
    check(!(ev_pending & EV_POLL), "Appy pace: the late poll ends its request");

    /* A tick that asks for no poll loses the timer: each way back. */
    mock_poll_fail = 1;
    n = n_poll_appy;
    mock_systime += 16;
    fire_timer();
    check(!poll_timer && poll_deferred && mock_key_timeout && n_poll_appy == n && started,
          "Appy pace: a timer lost between two looks is noted at once");
    fire_key_timer();
    check(!poll_timer && (ev_pending & EV_POLL), "Appy pace: the key timer asks for the poll that arms it");
    mock_poll_fail = 0;
    dispatch_events();
    check(poll_timer && !poll_deferred && started && !poll_suspended, "Appy pace: the lost timer runs again");
    if (mock_key_timeout) fire_key_timer();

    /* The first program ends while an event is reserved. */
    wait_for_poll(0);
    n = n_poll_appy;
    vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
    dispatch_events();
    check(n_poll_appy == n && !(ev_pending & EV_POLL) && poll_timer,
          "Appy pace: a look reserved before the first program ended is dropped");
    check(paced_ticks(4200, 1) >= 1, "Appy pace: a dropped look is made up for");

    /* A session ends: one program after the other goes. */
    for (i = n = 0; i < 40; i++) {
        vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
        n += paced_ticks(480, 1);
    }
    check(!n, "Appy pace: no look at the devices while programs end");
    mock_smb_live = 1;
    for (i = n = 0; i < 10; i++) {
        vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
        n += paced_ticks(480, 1);
    }
    check(n >= 3, "Appy pace: with an SMBus pad in use the look does not wait");
    mock_smb_live = 0;
    vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
    n = n_poll_appy;
    fakecrs.eax = 2;
    vxd_v86api(VMH, &fakecrs);
    dispatch_events();
    check(fakecrs.eax == 0 && n_poll_appy == n + 1, "Appy pace: a poll a program asks for is not held");
    vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
    ps2_resume_pending = 1;
    check(paced_ticks(32, 1) == 1, "Appy pace: work that is due does not wait for programs");
    n = paced_ticks(4200, 1);
    check(n >= 1 && n <= 2, "Appy pace: the look comes back when no program ends, as after a cancelled restart");

    for (i = n = 0; i < 200; i++) {
        vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
        n += paced_ticks(480, 1);
    }
    check(n >= 2 && n <= 4, "Appy pace: programs that end all the time hold the look back for 30 s at most");

    /* A program ends between every tick and its event. */
    before_ends = n_poll_appy;
    for (i = n = 0; i < 6000; i++) {
        n += paced_ticks(16, 0);
        vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
        dispatch_events();
    }
    check(n_poll_appy > 0 && n_poll_appy - before_ends >= 2,
          "Appy pace: a program that ends before the event does not put the look off again");

    /* The clock starts anew, as after a standby. */
    vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
    mock_systime = 0;
    n = paced_ticks(4200, 1);
    check(n >= 1, "Appy pace: a clock that starts anew does not stop the polls");

    /* The timer is lost while programs end. */
    paced_ticks(1100, 1);
    vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
    mock_poll_fail = 1;
    n = n_poll_appy;
    mock_systime += 16;
    fire_timer();
    for (i = 0; i < 5; i++) {
        mock_systime += 50;
        fire_key_timer();
        dispatch_events();
    }
    check(!poll_timer && n_poll_appy == n && mock_key_timeout,
          "Appy pace: a timer lost while programs end is tried again without Appy time");
    mock_poll_fail = 0;
    fire_key_timer();
    dispatch_events();
    check(poll_timer && !poll_deferred && n_poll_appy == n && started,
          "Appy pace: it runs again while programs still end");
    if (mock_key_timeout) fire_key_timer();
    check(paced_ticks(4200, 1) >= 1, "Appy pace: and the looks come back");

    /* Kernel32_Shutdown finds a request in SHELL's queue. */
    wait_for_poll(1);
    vxd_control(0x32, VMH, 0, 0, 0);
    n = n_core_poll;
    dispatch_events();
    check(n_core_poll == n && !(ev_pending & EV_POLL),
          "Appy pace: a request left from before Kernel32_Shutdown does nothing");
    ps2_resume_pending = 1;
    check(!paced_ticks(5000, 1) && poll_timer, "Appy pace: no poll goes to Appy time after Kernel32_Shutdown");
    poll_deferred = 1;
    vxd_retry_poll();
    n = n_poll_appy;
    dispatch_events();
    check(n_poll_appy == n && !(ev_pending & EV_POLL), "Appy pace: nor does one that was put off");
    vxd_control(0x31, VMH, 0, 0, 0);
    check(paced_ticks(32, 1) >= 1 && !ps2_resume_pending, "Appy pace: Kernel32_Initialized lets it go there again");

    paced_ticks(3000, 1);
    wait_for_poll(0);
    n = n_poll_appy;
    vxd_control(0x04, VMH, 0, 0, 0);
    dispatch_events();
    check(n_poll_appy == n && !(ev_pending & EV_POLL), "Appy pace: a look reserved before the system VM ends is dropped");
    check(!paced_ticks(5000, 1), "Appy pace: nothing goes to Appy time once the system VM ends");
    paced_polls = 0;
    mock_systime_step = step;
    started = core_up = 0;
    cancel_poll_timer();
    ev_pending = 0;
    reset_serial_lifecycle();
}

/* Neither the poll timer nor the key timer can be armed: nothing else would
   ask again, so the tick that finds it out does. */
static void test_appy_no_timer(int version, int held)
{
    u32 step = mock_systime_step;
    int n;

    mock_version = version;
    reset_serial_lifecycle();
    mock_init_state = 0x40000000UL;
    mock_systime_step = tsc_per_ms = 0;
    cb = &cb_storage;
    started = core_up = 1;
    ev_pending = serial_ready = serial_init_pending = serial_deferred = poll_deferred = ps2_resume_pending = 0;
    poll_priority = 0;
    poll_appy = NULL;
    paced_polls = 1;
    paced_ticks(1100, 1);
    if (held) {
        wait_for_poll(0);
        n = n_poll_appy;
        vxd_control(TERMINATE_THREAD, VMH, 0, 0, 0);
        cancel_poll_timer();
        mock_poll_fail = mock_key_timeout_fail = 1;
        dispatch_poll_priority();
        check(n_poll_appy == n + 1, "Appy pace: a held request goes on when no timer can ask again");
    } else {
        appy_done_ms = plat_ms();
        mock_poll_fail = mock_key_timeout_fail = 1;
        mock_systime += 16;
        fire_timer();
        check(!poll_timer && !mock_key_timeout && (ev_pending & EV_POLL),
              "Appy pace: with no timer to arm the tick reserves its event");
    }
    /* SHELL runs it while the timers still fail: the poll is left marked or
       suspended, never armed by nothing and forgotten. */
    dispatch_events();
    check(poll_timer || key_timer || poll_deferred || poll_suspended || (ev_pending & EV_POLL),
          "Appy pace: after a double failure the poll is marked or suspended");
    mock_poll_fail = mock_key_timeout_fail = 0;
    vxd_retry_poll();
    dispatch_events();
    if (!poll_suspended) {
        mock_systime += 16;
        fire_timer();
        check(poll_timer, "Appy pace: after a double failure the timer comes back");
    }
    paced_polls = 0;
    mock_systime_step = step;
    started = core_up = 0;
    cancel_poll_timer();
    ev_pending = 0;
    poll_priority = 0;
    poll_appy = NULL;
    reset_serial_lifecycle();
}

static void test_appy_serial(void)
{
    u32 step = mock_systime_step, now;

    mock_version = 0x40a;
    start_real_serial();
    mock_systime_step = tsc_per_ms = 0;
    ps2_resume_pending = serial_init_pending = poll_deferred = programs_end = 0;
    mock_systime += 10000;
    now = appy_done_ms = plat_ms();
    serial.decoder.down = 0;
    serial.last_contact = now - 2999;
    check(sertouch_serving() && appy_poll_due(now), "Appy pace: a serial screen's gesture timers get each tick");
    serial.last_contact = now - 3000;
    check(!appy_poll_due(now), "Appy pace: a serial screen at rest does not ask");
    serial.decoder.down = 1;
    check(appy_poll_due(now), "Appy pace: a finger that rests on a serial screen gets each tick");
    serial.decoder.down = 0;
    serial.decoder.n = 1;
    {
        int proto = serial.decoder.proto;
        serial.decoder.proto = TW_SER_AUTO + 1;
        check(appy_poll_due(now), "Appy pace: a serial packet begun gets each tick");
        serial.decoder.proto = proto;
    }
    serial.decoder.n = 0;
    {
        struct tw_frame frame = {0};
        struct tw_engine *engine;

        frame.app = TW_APP_TOUCHSCREEN;
        frame.n = 1;
        frame.c[0].flags = TW_CF_TIP | TW_CF_RANGE;
        frame.c[0].x = frame.c[0].y = 20000;
        serve_frame(&frame, plat_ms());
        frame.c[0].flags = 0;
        serve_frame(&frame, plat_ms());
        engine = TouchHostEngine(serial.host);
        engine->ctrlpend = 1;
        serial.decoder.down = 0;
        serial.last_contact = now - 5000;
        check(appy_poll_due(now), "Appy pace: a key the gestures still owe gets each tick");
        engine->ctrlpend = 0;
    }
    if (ev_pending & EV_POLL) dispatch_events();
    paced_polls = 1;
    serial.decoder.down = 1;
    appy_done_ms = plat_ms();
    fire_timer();
    check(ev_pending & EV_POLL, "Appy pace: the timer asks at once for a serial screen in use");
    paced_polls = 0;
    dispatch_events();
    serial.decoder.down = 0;
    mock_systime_step = step;
    finish_serial_exit_case();
}

static void test_key_queue_reservations(void)
{
    static const u8 pause[] = {0xe1, 0x1d, 0x45, 0xe1, 0x9d, 0xc5};
    static const u8 ext[] = {0xe0, 0x1d};
    static const u8 ext_break[] = {0xe0, 0x9d};
    static const u8 plain[] = {0x1d};
    static const u8 plain_break[] = {0x9d};
    static const u8 pair[] = {0x20, 0xa0};
    static const u8 other[] = {0x21};
    static const u8 mixed[] = {0x21, 0x9d};
    u32 i, head;

    vxd_control(0x06, VMH, 0, 0, 0);
    vxd_control(0, VMH, 0, 0, 0);
    mock_init_state = 0x20000000UL;
    mock_key_limit = 64;
    plat_key(plain, sizeof(plain));
    plat_key(ext, sizeof(ext));
    while (drain_keys()) {}
    dispatch_events();
    for (i = 0; i < sizeof(keyq); ++i) plat_key(plain, sizeof(plain));
    check((keyq_head + sizeof(keyq) - keyq_tail) % sizeof(keyq) == 252,
          "plain and E0 Ctrl reserve separate breaks");
    head = keyq_head;
    plat_key(other, sizeof(other));
    check(keyq_head == head, "full queue refuses a make without adding a reservation");
    plat_key(mixed, sizeof(mixed));
    check(keyq_head == (head + 1) % sizeof(keyq),
          "a refused make leaves the break beside it in the queue");
    plat_key(ext_break, sizeof(ext_break));
    plat_key(plain_break, sizeof(plain_break));
    while (drain_keys()) {}
    dispatch_events();
    check(mock_last_key == 0x9d && keyq_head == keyq_tail, "both reserved breaks reach VKD from a full queue");
    for (i = 0; i < 126; ++i) plat_key(pair, sizeof(pair));
    head = keyq_head;
    plat_key(plain_break, sizeof(plain_break));
    plat_key(ext_break, sizeof(ext_break));
    check(keyq_head == (head + 3) % sizeof(keyq),
          "balanced sequences and unmatched breaks use all the room after release");
    while (drain_keys()) {}
    dispatch_events();
    for (i = 0; i < 42; ++i) plat_key(pause, sizeof(pause));
    head = keyq_head;
    plat_key(plain_break, sizeof(plain_break));
    plat_key(ext_break, sizeof(ext_break));
    check(keyq_head == (head + 3) % sizeof(keyq), "Pause leaves no reservation");
    while (drain_keys()) {}
    dispatch_events();

    plat_key(ext, sizeof(ext));
    vxd_control(0x06, VMH, 0, 0, 0);
    vxd_control(0, VMH, 0, 0, 0);
    for (i = 0; i < 126; ++i) plat_key(pair, sizeof(pair));
    head = keyq_head;
    plat_key(plain_break, sizeof(plain_break));
    plat_key(ext_break, sizeof(ext_break));
    check(keyq_head == (head + 3) % sizeof(keyq), "queue reset drops all reservations");
    while (drain_keys()) {}
    dispatch_events();
}

static void test_physical_key_replay(void)
{
    static const u8 handback[] = {0xfa, 0xe0, 0xfe};
    const u8 next = 0x20, release = 0xa2;
    unsigned i, delivered;
    u32 head;
    int matches = 1;

    vxd_control(0x06, VMH, 0, 0, 0);
    vxd_control(0, VMH, 0, 0, 0);
    mock_init_state = 0x20000000UL;
    mock_key_limit = 64;
    delivered = n_keys;
    for (i = 1; i < 128; ++i) {
        u8 make = (u8)i, brk = make | 0x80;
        vxd_kbd_sink(&make, 1);
        dispatch_events();
        matches &= n_keys == delivered + 1 && mock_last_key == make;
        vkd_force_keys(&brk, 1); /* IRQ 1 delivers the break directly. */
        delivered += 2;
    }
    check(matches && !key_owed && keyq_head == keyq_tail,
          "physical makes with direct breaks leave no queue reservation");

    fill_key_queue();
    head = keyq_head;
    vxd_kbd_sink(&release, 1);
    check(keyq_head == (head + 1) % sizeof(keyq) && keyq[head] == release && key_owed == 4,
          "physical break uses replay space and leaves synthesized breaks owed");
    while (drain_keys()) {}
    dispatch_events();

    head = keyq_head;
    vxd_kbd_sink(handback, sizeof(handback));
    matches = keyq_head == (head + 1) % sizeof(keyq) && keyq[head] == 0xe0;
    dispatch_events();
    {
        u8 suffix = 0x1d;
        vkd_force_keys(&suffix, 1);
    }
    vxd_kbd_sink(&next, 1);
    matches &= keyq_head == (head + 2) % sizeof(keyq) &&
               keyq[(head + 1) % sizeof(keyq)] == next;
    check(matches, "physical prefix and next handback replay as separate bytes");
    while (drain_keys()) {}
    dispatch_events();
}

static void test_random_key_queue(void)
{
    u32 seed = 0x6321UL, i, owed = 0;
    u8 down[2][32] = {{0}};
    unsigned refused = 0, missed_breaks = 0, mismatches = 0, drains = 0;

    vxd_control(0x06, VMH, 0, 0, 0);
    vxd_control(0, VMH, 0, 0, 0);
    mock_init_state = 0x20000000UL;
    mock_key_limit = 32;
    for (i = 0; i < 12000; ++i) {
        u32 head = keyq_head, tail = keyq_tail, room, next;
        unsigned extended, scan, release, n;
        u8 bytes[2], *key;
        int expected, accepted;

        seed = seed * 1664525UL + 1013904223UL;
        if ((seed >> 24) == 0) {
            drain_keys();
            ++drains;
            continue;
        }
        extended = (unsigned)(seed >> 23) & 1;
        scan = (unsigned)(seed >> 17) & 31;
        release = ((seed >> 14) & 7) < 2;
        n = 1 + extended;
        bytes[0] = 0xe0;
        bytes[extended] = (u8)(scan + 1 + (release ? 0x80 : 0));
        key = &down[extended][scan];
        next = owed - (*key ? n : 0) + (release ? 0 : n);
        room = (tail + sizeof(keyq) - head - 1) % sizeof(keyq);
        expected = room >= n + next + (release && *key ? 0 : 256);
        plat_key(bytes, n);
        accepted = keyq_head != head;
        mismatches += accepted != expected;
        missed_breaks += release && *key && !accepted;
        refused += !release && !accepted;
        if (accepted) {
            owed = next;
            *key = !release;
        }
    }
    check(drains && refused && !missed_breaks && !mismatches,
          "randomized key queue admits every owed break");
    for (i = 0; i < 64; ++i) {
        unsigned e = (unsigned)(i / 32), scan = (unsigned)(i % 32);
        u8 bytes[2];
        if (!down[e][scan]) continue;
        bytes[0] = 0xe0;
        bytes[e] = (u8)(0x81 + scan);
        plat_key(bytes, 1 + e);
    }
    while (drain_keys()) {}
    for (i = 0; i < sizeof(keyq); ++i) {
        const u8 release = 0x9d;
        plat_key(&release, 1);
    }
    check(!key_owed && (keyq_head + sizeof(keyq) - keyq_tail) % sizeof(keyq) == 255,
          "randomized key queue owes nothing and leaves replay space after all breaks");
    while (drain_keys()) {}
    dispatch_events();
}

static void test_serial_priority_registration(void)
{
    unsigned before = mock_serial_event_calls;
    u32 a, b;

    reset_serial_lifecycle();
    serial_ready = 1;
    serial_test_irq();
    serial_test_irq();
    serial_test_irq();
    check(serial_event && mock_serial_priority == 1 && mock_serial_event_calls == before + 1,
          "three serial notifications register one event");
    dispatch_serial_first();
    a = vmm_priority_event(0, VMH, PEF_SYSTEM_WORK, 0, (void *)thk_serial_event, 0);
    b = vmm_priority_event(0, VMH, PEF_SYSTEM_WORK, 0, (void *)thk_serial_event, 0);
    vmm_cancel_priority_event(a, VMH);
    check(a && b && a != b && mock_serial_priority == 1 && mock_serial_events[0].handle == b,
          "cancelling one mock serial registration leaves the other pending");
    vmm_cancel_priority_event(b, VMH);
    check(!mock_serial_priority, "cancelling the remaining serial registration leaves none");
    {
        int errors = n_bad_context;
        vmm_cancel_priority_event(b, VMH);
        check(n_bad_context == errors + 1, "cancel rejects a retired priority event");
        n_bad_context = errors;
        vmm_cancel_priority_event(0, VMH);
        check(n_bad_context == errors, "zero priority event cancellation is ignored");
    }
    serial_ready = 0;
}

static void test_serial_failed_stop_retry(void)
{
    struct tw_out ctrl = {0};
    TOUCH_STATE *engine;
    unsigned removes = serial_removes, closes = serial_closes;

    cb = &cb_storage;
    mock_version = 0x40a;
    mock_init_state = 0x20000000UL;
    mock_key_limit = 64;
    pnp_init();
    start_real_serial();
    static_boot = 1;
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    ctrl.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &ctrl);
    dispatch_events();
    check(mock_last_key == 0x1d, "normal serial shutdown starts with Ctrl held");
    fill_key_queue();
    serial_close_fail = 1;
    vxd_control(0x32, VMH, 0, 0, 0);
    check(serial_shutdown_pending && serial_event && serial.port && mock_last_key == 0x9d,
          "failed normal stop keeps the port and drains the Ctrl break");
    dispatch_events();
    check(serial_shutdown_pending && !serial_event && key_timer && mock_last_timeout_ms == 50,
          "failed shutdown event arms a 50 ms retry");
    serial_close_fail = 0;
    mock_systime += 16;
    fire_timer();
    dispatch_events();
    check(serial_removes == removes + 1 && serial_closes == closes + 2,
          "poll leaves the failed shutdown event paced by the key timer");
    fire_serial_key_timer(34);
    dispatch_events();
    check(serial_removes == removes + 1 && serial_closes == closes + 3 && !serial.port,
          "shutdown event retries only the unfinished VCOMM close");
    finish_serial_exit_case();
}

static void test_shutdown_with_armed_key_timer(void)
{
    unsigned attempts, closes = serial_closes;
    u32 old_step = mock_systime_step;

    start_real_serial();
    tsc_per_ms = mock_systime_step = 0;
    key_timer = vmm_set_timeout(KEY_RETRY_MS, (void *)thk_keyretry, 0);
    mock_serial_event_fail = 1;
    core_pointer_enter();
    vxd_control(0x32, VMH, 0, 0, 0);
    core_pointer_leave();
    mock_serial_event_fail = 0;
    attempts = mock_serial_event_calls;
    fire_serial_key_timer(1);
    check(!serial_event && mock_serial_event_calls == attempts && key_timer && serial_shutdown_pending,
          "key timer armed before shutdown cannot queue an early stop");
    dispatch_serial_first();
    fire_serial_key_timer(50);
    dispatch_serial_first();
    check(serial_closes == closes + 1 && !serial.port && !serial_shutdown_pending,
          "rearmed key timer completes the owed stop");
    mock_systime_step = old_step;
    finish_serial_exit_case();
}

static void test_shutdown_poll_with_no_key_timer(int terminate)
{
    static const u8 release = 0x9d;
    unsigned keys = n_keys, attempts, closes = serial_closes;
    u32 old_step = mock_systime_step;

    start_real_serial();
    tsc_per_ms = mock_systime_step = 0;
    mock_serial_event_fail = mock_key_timeout_fail = 1;
    attempts = mock_serial_event_calls;
    core_pointer_enter();
    vxd_control(terminate ? 0x04 : 0x32, VMH, 0, 0, 0);
    core_pointer_leave();
    check(mock_serial_event_calls == attempts + 1 && serial_shutdown_pending && !key_timer,
          "blocked shutdown tries the serial event and key timer");
    if (terminate) {
        check(mock_poll_timeout && poll_timer == mock_poll_timeout,
              "04h retains an armed timeout after both scheduling refusals");
        mock_key_limit = KEY_BATCH;
        mock_global_fail = 1;
        plat_key(&release, 1);
    }
    mock_systime += 49;
    if (mock_poll_timeout) fire_timer();
    check(mock_serial_event_calls == attempts + 1 && serial_closes == closes,
          "shutdown poll waits 50 ms after the blocked stop");
    ++mock_systime;
    mock_global_fail = 0;
    if (mock_poll_timeout) fire_timer();
    dispatch_events();
    check(mock_serial_event_calls == attempts + 2 && !serial_event && !key_timer,
          "shutdown poll retries the serial event when only the poll timer works");
    if (terminate)
        check(n_keys == keys + 1 && mock_last_key == release && keyq_tail == keyq_head &&
              serial_shutdown_pending && serial_closes == closes,
              "04h poll fallback delivers the queued break before serial stop");
    mock_serial_event_fail = 0;
    ++mock_systime;
    if (mock_poll_timeout) fire_timer();
    dispatch_events();
    check(mock_serial_event_calls == attempts + 3 && serial_closes == closes + 1 &&
          !serial.port && !serial_shutdown_pending && !key_timer,
          "shutdown poll completes the stop while the key timer remains refused");
    mock_key_timeout_fail = mock_global_fail = 0;
    mock_systime_step = old_step;
    finish_serial_exit_case();
}

static void test_serial_shutdown_order(int first, int locked, int refuse_timeout)
{
    unsigned removes = serial_removes, closes = serial_closes, stops, queued;
    int cancelled;
    void *host;
    u32 port, old_step = mock_systime_step;

    cb = &cb_storage;
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    pnp_init();
    start_real_serial();
    static_boot = 1;
    tsc_per_ms = mock_systime_step = 0;
    host = serial.host;
    port = serial.port;
    if (first) {
        if (locked) core_pointer_enter();
        mock_priority_fail = mock_global_fail = locked;
        mock_timeout_fail = refuse_timeout;
        vxd_control(first, VMH, 0, 0, 0);
        check(!serial_ready && serial_shutdown_pending == locked &&
              serial_removes == removes + !locked && serial_closes == closes + !locked,
              "first normal shutdown message closes admission and tries the stop");
        check(!!key_timer == (locked && !refuse_timeout),
              "first shutdown message arms the key timer when the event is refused");
        stops = serial_stops;
        vxd_control(first == 0x04 ? 0x32 : 0x04, VMH, 0, 0, 0);
        check(serial_stops == stops && serial_shutdown_pending == locked,
              "second normal shutdown message leaves the serial stop unchanged");
        if (locked) core_pointer_leave();
        mock_priority_fail = mock_global_fail = mock_timeout_fail = 0;
        if (locked && !refuse_timeout) {
            fire_serial_key_timer(50);
            dispatch_events();
            check(serial_closes == closes + 1 && !serial.port,
                  "shutdown key timer queues a pageable stop");
        }
        if (locked && refuse_timeout) {
            mock_systime += 16;
            if (first == 0x04) retry_keys();
            else fire_timer();
            check(serial_closes == closes && key_timer, "shutdown retry rearms the refused key timer");
            if (refuse_timeout == 2) {
                fire_serial_key_timer(50);
                dispatch_events();
                check(serial_closes == closes + 1 && !serial.port,
                      "shutdown retry recovers from both refusals");
            }
        }
    } else {
        vxd_queue_serial();
    }
    stops = serial_stops;
    cancelled = mock_serial_cancelled;
    mock_serial_late_exit = 1;
    vxd_control(0x05, VMH, 0, 0, 0);
    check(!serial_ready && !serial_shutdown_pending && serial_stops == stops,
          "System_Exit retires the stop without calling VCOMM");
    if (!first)
        check(mock_serial_cancelled == cancelled + 1, "System_Exit cancels the serial priority event");
    if (!first || refuse_timeout == 1) {
        u8 req[SER_HEADER_SIZE] = {0}, reply[SER_HEADER_SIZE + sizeof(struct tw_touch)];
        u32 written;
        check(serial.port == port && serial.host == host,
              "System_Exit keeps the handle and queue buffers for VCOMM");
        rdch_put32(req, SER_HEADER_SIZE);
        rdch_put32(req + 4, SER_HEADER_VERSION);
        check(real_sertouch_control(RDCHCTL_TOUCH_812, req, sizeof(req), reply, sizeof(reply), &written, 0) == 21,
              "serial controls report unavailable after System_Exit");
    }
    queued = n_priority_event + mock_global_queued;
    mock_context = 1;
    serial_notify(1, 0, 4, 1);
    mock_context = 0;
    check(!serial_event && !mock_serial_priority, "late serial notification queues no priority event");
    vxd_serial_event(); /* Simulate delivery of a callback already dispatched. */
    dispatch_events();
    if (!first) {
        unsigned i;
        u32 delivered;

        cancel_poll_timer();
        keyq_tail = 0;
        keyq_head = 1;
        keyq[0] = 0x9d;
        memset(key_down, 0, sizeof(key_down));
        key_down[0x38 >> 3] = 1;
        key_owed = 1;
        key_timer = vmm_set_timeout(KEY_RETRY_MS, (void *)thk_keyretry, 0);
        check(key_timer && mock_key_timeout == key_timer,
              "critical exit starts with a queued break, an owed break and a key timer");
        delivered = n_keys;
        vxd_control(0x06, VMH, 0, 0, 0);
        fire_key_timer();
        dispatch_events();
        for (i = 0; i < sizeof(key_down) && !key_down[i]; ++i) {}
        check(!key_timer && !mock_key_timeout && keyq_head == keyq_tail &&
              !key_owed && i == sizeof(key_down) && n_keys == delivered,
              "critical exit cancels the key timer and discards breaks and reservations");
    } else vxd_control(0x06, VMH, 0, 0, 0);
    check(n_priority_event + mock_global_queued == queued && serial_stops == stops,
          "late notification and critical exit leave VCOMM alone");
    mock_serial_late_exit = 0;
    core_pointer_enter();
    real_sertouch_stop();
    core_pointer_leave();
    static_boot = serial_real_stop = 0;
    mock_systime_step = old_step;
}

static void test_serial_poll_key_retry(void)
{
    struct tw_out down = {0};
    TOUCH_STATE *engine;
    int delivered;

    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    start_real_serial();
    serial_real_io = 1;
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    down.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &down);
    dispatch_events();
    delivered = n_keys;
    check(mock_last_key == 0x1d && keyq_head == keyq_tail,
          "serial Ctrl make delivered before Appy poll");
    poll_timer = 0;
    mock_poll_fail = mock_global_fail = 1;
    mock_context = 4;
    ev_pending |= EV_POLL;
    vxd_poll_appy(0);
    mock_context = 0;
    check(poll_suspended && !poll_timer && !ev_pending && keyq_head != keyq_tail,
          "suspended Appy poll leaves the Ctrl break queued");
    check(key_timer && mock_key_timeout == key_timer && mock_last_timeout_ms == 50,
          "suspended Appy poll arms the key retry despite EV_POLL");
    mock_poll_fail = mock_global_fail = 0;
    fire_key_timer();
    dispatch_events();
    check(n_keys == delivered + 1 && mock_last_key == 0x9d && keyq_head == keyq_tail,
          "key timeout delivers the Ctrl break after poll suspension");
    /* Keep the following fixture independent even when the retry was missed. */
    mock_context = 6;
    vxd_event(VMH, &fakecrs);
    mock_context = 0;
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
}

static void test_serial_timer_cancel(void)
{
    u32 poll_handle, key_handle;

    start_real_serial();
    poll_handle = poll_timer;
    serial_real_io = 1;
    serial.release_owed = 1;
    retry_keys();
    key_handle = key_timer;
    check(poll_handle && key_handle && poll_handle != key_handle &&
          mock_poll_timeout == poll_handle && mock_key_timeout == key_handle,
          "poll and key timeouts are independently armed");
    vxd_queue_serial();
    dispatch_serial_first();
    check(!key_timer && !mock_key_timeout && mock_poll_timeout == poll_handle,
          "serial event cancels the key timer and leaves the poll timer armed");
    cancel_poll_timer();
    {
        int errors = n_bad_context;
        vmm_cancel_timeout(key_handle);
        check(n_bad_context == errors + 1, "cancel rejects a retired timeout");
        n_bad_context = errors;
        vmm_cancel_timeout(0);
        check(n_bad_context == errors, "zero timeout cancellation is ignored");
    }
    finish_serial_exit_case();
    serial_real_io = serial_ready = 0;
}

static void test_serial_lost_poll(int by_notification)
{
    struct tw_frame frame = {0};
    int polls;
    u32 old_step = mock_systime_step;

    mock_version = 0x40a;
    start_real_serial();
    tsc_per_ms = mock_systime_step = 0;
    poll_suspended = poll_transition = poll_deferred = 0;
    polls = n_core_poll;
    serial_real_io = mock_serial_poll_tick = 1;
    frame.app = TW_APP_TOUCHSCREEN;
    frame.n = 1;
    frame.c[0].flags = TW_CF_TIP | TW_CF_RANGE;
    frame.c[0].x = frame.c[0].y = 20000;
    serial.decoder.down = 1;
    serve_frame(&frame, plat_ms());
    frame.c[0].x += 5000;
    serve_frame(&frame, plat_ms());
    check(m_serial_buttons & TW_BTN_LEFT, "lost poll starts with a serial contact held");

    mock_poll_fail = mock_priority_fail = 1;
    fire_timer();
    check(poll_deferred && !poll_suspended && !vxd_core_up(),
          "lost poll defers after VMM refuses the timeout and priority event");
    check(key_timer && mock_key_timeout == key_timer && mock_last_timeout_ms == 50,
          "lost poll arms a key retry without queued keys");
    mock_poll_fail = mock_priority_fail = 0;
    if (by_notification) {
        serial_notify(1, 0, 4, 1);
        dispatch_serial_first();
    } else fire_serial_key_timer(50);
    mock_systime += 251;
    dispatch_events();
    check(vxd_core_up() && n_core_poll == polls + 1 && !(m_serial_buttons & TW_BTN_LEFT),
          by_notification ? "serial notification recovers polling and ends the contact" :
                            "key timer alone recovers polling and ends the contact");
    if (by_notification) fire_key_timer();
    cancel_poll_timer();
    finish_serial_exit_case();
    serial_real_io = serial_ready = mock_serial_poll_tick = 0;
    mock_systime_step = old_step;
}

static void dispatch_serial_on_shutdown(void)
{
    if (serial_exit != SERIAL_STOPPING) return;
    hid_test_restore = NULL;
    dispatch_serial_first();
}

static unsigned exit_reg_calls, exit_file_calls, exit_keyq_head;

static void exit_during_serial_read(void)
{
    vxd_control(0x05, VMH, 0, 0, 0);
    exit_reg_calls = mock_reg_calls;
    exit_file_calls = mock_file_calls;
    exit_keyq_head = keyq_head;
    serial_calls_at_shutdown = serial_vcomm_calls;
}

static void setup_serial_options_fixture(void)
{
    cb = &cb_storage;
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    mock_systime_step = tsc_per_ms = 0;
    mock_plat_ddb = (u32)hid_test_plat;
    strcpy(mock_config_dir, "C:\\WIN\\");
    strcpy(mock_sysini, "[PLATDRV]\\nOptions=/COM1\\n");
    n_sysini = strlen(mock_sysini);
    mock_open_fail = 0;
}

static void test_serial_exit_during_settings(int source)
{
    struct tw_out down = {0};
    TOUCH_STATE *engine;
    u32 generation;
    unsigned adds, releases;

    hid_i2c_stop();
    adds = image_adds;
    releases = image_releases;
    setup_serial_options_fixture();
    hid_test_serial_setting = source == 2 ? "COM1" : "COM4";
    start_real_serial();
    cache_init_dirs();
    serial_real_io = static_boot = 1;
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    down.flags = TW_OUT_ABS;
    down.buttons = engine->buttons = TW_BTN_LEFT;
    down.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &down);
    check((m_serial_buttons & TW_BTN_LEFT) && engine->keys,
          "interrupted serial settings fixture holds drag and Ctrl");
    generation = serial.settings_generation;

    if (source == 2) {
        hid_mouse_selection = HID_MOUSE_RDC;
        hid_test_bus = &fixture_bus;
        hid_test_version = HID_PLAT_INTREE_I2C_MIN_VERSION;
        hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
        hid_settings_off &= ~(1U << HID_I2C);
        hid_test_during_ini_read = exit_during_serial_read;
        hid_plat_arrived((u32)hid_test_plat);
        dispatch_events();
    } else {
        if (source == 0) hid_test_during_serial_setting = exit_during_serial_read;
        else hid_test_during_touch_setting = exit_during_serial_read;
        hid_test_serial_setting = "COM2";
        serial_reload_request(0);
        hid_test_during_serial_setting = NULL;
    }
    check(serial_exit == SERIAL_AT_SYSTEM_EXIT, "serial settings read delivered System_Exit");
    check(mock_reg_calls == exit_reg_calls && mock_file_calls == exit_file_calls,
          source == 0 ? "System_Exit in SerialTouch stops registry and file calls" :
          source == 1 ? "System_Exit in first Touch value stops registry and file calls" :
                        "System_Exit in PLAT options stops registry and file calls");
    check(serial.settings_generation == generation && serial.port && !serial_shutdown_pending &&
          serial_vcomm_calls == serial_calls_at_shutdown,
          "System_Exit during serial settings read leaves settings and VCOMM alone");
    check(engine->buttons == TW_BTN_LEFT && engine->keys == TW_KEY_CTRL &&
          !m_serial_buttons && keyq_head == exit_keyq_head,
          "System_Exit during serial settings read preserves engine state while final exit closes input");

    if (source == 2)
        check(image_adds == adds + 1 && image_releases == releases + 1 && !hid_i2c_connected(),
              "System_Exit during serial options releases the held I2C bus reference");
    kfree(serial.host);
    memset(&serial, 0, sizeof(serial));
    finish_serial_exit_case();
    mock_plat_ddb = serial_real_io = 0;
    hid_test_serial_setting = NULL;
}

static void resume_inside_options_read(void)
{
    interrupt_reload_registry();
    check(!start_polling(VMH, &fakecrs, 1, 0), "polling resumes inside serial options read");
}

static void test_serial_options_suspend(int retry)
{
    unsigned calls, closes;

    setup_serial_options_fixture();
    hid_test_serial_setting = "COM2";
    start_real_serial();
    cache_init_dirs();
    serial_real_io = 1;
    core_pointer_enter();
    real_sertouch_open(0, 0, 0, 0, 0);
    core_pointer_leave();
    serial_close_fail = 1;
    check(reload_for_overlap() && serial.open_number == 2 && serial.options_waiting,
          "serial options suspension fixture leaves COM2 waiting for close");
    serial_close_fail = 0;
    mock_read_fail_at = 0;
    mock_systime += SER_RETRY_MS;
    calls = serial_vcomm_calls;
    closes = serial_closes;
    reload_registry_interrupt = 0;
    hid_test_during_ini_read = retry == 2 ? resume_inside_options_read : interrupt_reload_registry;
    if (retry) {
        fire_timer();
    } else {
        hid_plat_arrived((u32)hid_test_plat);
    }
    dispatch_arrival_first();
    check(!hid_test_during_ini_read && poll_suspended == (retry != 2) &&
          serial_vcomm_calls == calls && serial.open_number == 2 && hid_serial_refresh,
          retry == 2 ? "options retry discards its work sample after suspend and resume in the read" :
          retry == 1 ? "options retry leaves the close pending across suspension in the read" :
                       "PLAT arrival leaves the close pending across suspension in the read");
    if (retry != 2)
        check(!start_polling(VMH, &fakecrs, 1, 0), "polling resumes after serial options read");
    dispatch_events();
    check(serial_closes == closes + 1 && !serial.port && serial.options_waiting,
          "resumed options check finishes the pending close and waits for readable options");
    mock_read_fail_at = (u32)-1;
    strcpy(mock_sysini, "[PLATDRV]\n");
    n_sysini = strlen(mock_sysini);
    mock_systime += SER_RETRY_MS;
    fire_timer();
    dispatch_events();
    check(serial.open_number == 1 && sertouch_serving(),
          "readable options after the resumed close permit COM1");
    finish_serial_exit_case();
    mock_plat_ddb = serial_real_io = serial_ready = 0;
    fire_serial_key_timer(50);
    dispatch_events();
    hid_test_serial_setting = NULL;
}

static void test_serial_close_loss(u32 error, int strict)
{
    unsigned closes, opens;
    int lost = error == SER_IE_NOPEN || error == SER_IE_HARDWARE;

    hid_test_serial_setting = "COM4";
    start_real_serial();
    serial_real_io = 1;
    closes = serial_closes;
    opens = serial_vcomm_opens;
    serial_remove_fail = 1;
    serial_error = error;
    if (strict) {
        core_pointer_enter();
        check(!real_sertouch_stop() && serial.port && serial_closes == closes,
              "serial stop still holds a port when removal returns IE_NOPEN");
        core_pointer_leave();
    } else {
        hid_test_serial_setting = "COM2";
        check(!serial_reload_request(0), "serial reload accepts COM2 after removal failure");
        check(lost ? serial_closes == closes + 1 && serial_vcomm_opens == opens + 1 &&
                     serial.open_number == 2 : serial_closes == closes && serial.open_number == 4,
              error == SER_IE_NOPEN ? "serial reload closes after removal returns IE_NOPEN" :
              error == SER_IE_HARDWARE ? "serial reload closes after removal returns IE_HARDWARE" :
                                          "serial reload waits after other removal errors");
    }
    serial_remove_fail = 0;
    serial_error = 6;
    finish_serial_exit_case();
    serial_ready = serial_real_io = 0;
    hid_test_serial_setting = NULL;
    /* The next case starts a different image. */
    memset(&serial, 0, sizeof(serial));
}

static void test_loader_system_exit(int first, int pci)
{
    struct pnode *p;
    unsigned mask = 1U << HID_PS2, reg_after, tree_after;
    int i, refreshed;

    reset_serial_lifecycle();
    static_boot = 1;
    hid_refused = mask;
    strcpy(mock_mouse_loader, "RDCHID.VXD");
    mock_second_mouse = !first && !pci;
    mock_no_root = mock_smb_enforce = pci;
    for (i = 0; i < (first ? 1 : pci ? 3 : 0); ++i) {
        p = pnp_node_alloc();
        p->kind = pci ? PK_PCI : PK_INPUT;
        p->dn = i + 1;
        strcpy(p->id, pci ? "PCI\\VEN_8086&DEV_1234\\BUS_00&DEV_1F&FUNC_04" : "ACPI\\PNP0F03");
    }
    loader_queries = 0;
    exit_loader_at = first ? 1 : 2;
    refreshed = hid_coexist_refresh();
    reg_after = mock_reg_calls - loader_exit_reg;
    tree_after = mock_tree_calls - loader_exit_tree;
    printf("DevLoader exit (%s): %u queries, %u further registry calls, %u further tree calls\n",
           first ? "cached PS/2" : pci ? "PCI" : "PS/2 tree", loader_queries, reg_after, tree_after);
    check(loader_queries == exit_loader_at && !reg_after && !tree_after,
          "coexistence stops Configuration Manager calls after System_Exit");
    check(!refreshed && vxd_serial_system_exit() && !hid_checking && hid_refused == mask,
          "coexistence leaves its decision intact after System_Exit");
    exit_loader_at = mock_no_root = mock_smb_enforce = mock_second_mouse = static_boot = 0;
    mock_mouse_loader[0] = 0;
    hid_refused = 0;
    reset_serial_lifecycle();
}

static void test_lost_notification_exit(int remove_failed, int unload)
{
    unsigned closes, opens;
    u32 first, second, returned, generation = 0;
    u32 storage[RDCH_ST_MAX_BLOCK / sizeof(u32)];
    u8 *block = (u8 *)storage, *row = block + RDCH_ST_HEADER_SIZE;
    struct dioc_params dio = {0};
    static const u8 touch[] = {0xc0, 127, 31, 127, 95};

    if (!unload) {
        hid_snap_closed = 0;
        memset(hid_status_slots, 0, sizeof(hid_status_slots));
    }
    hid_test_serial_setting = "COM4 mtouch";
    start_real_serial();
    serial_real_io = 1;
    closes = serial_closes;
    opens = serial_vcomm_opens;
    dio.code = RDCHCTL_STATUS;
    dio.out = storage;
    dio.out_size = sizeof(storage);
    dio.returned = &returned;
    if (!unload) {
        serial_packet = touch;
        serial_packet_size = sizeof(touch);
        vxd_queue_serial();
        dispatch_serial_first();
        check(!hid_test_dioc(&dio) && rdch_get16(block + 10) == 1 &&
              rdch_get16(row + 8) == RDCH_ST_KIND_SCREEN && rdch_get32(row + 4) &&
              rdch_get32(row + 12) == (RDCH_ST_S_PRESENT |
                                      RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING) &&
              row[20] == 1 && !row[21],
              "serial-only Status shows the served screen and held contact");
        generation = rdch_get32(row + 4);
    }
    serial_ack_fail = 1;
    serial_error = SER_IE_NOPEN;
    serial_remove_fail = remove_failed;
    vxd_queue_serial();
    dispatch_serial_first();
    check(!serial.port && serial_closes == closes + 1,
          "port loss closes the handle before exit or retry");
    if (!unload)
        check(!hid_test_dioc(&dio) && returned == RDCH_ST_HEADER_SIZE &&
              !rdch_get16(block + 10), "serial port loss removes the Status row");
    serial_remove_fail = serial_ack_fail = 0;
    serial_error = 6;
    if (unload) {
        cancel_poll_timer();
        first = vxd_control(0x1C, VMH, 0, 0, 0);
        if (remove_failed) {
            second = vxd_control(0x1C, VMH, 0, 0, 0);
            printf("Lost notification dynamic exit: %lu, %lu\n",
                   (unsigned long)first, (unsigned long)second);
            check(first == 1 && second == 1 && serial_ready,
                  "unconfirmed notification removal refuses both unload requests");
        } else {
            check(!first, "confirmed notification removal permits unload");
        }
    } else {
        mock_systime += 2000;
        vxd_queue_serial();
        dispatch_serial_first();
        check(serial_vcomm_opens == opens + 1 && real_sertouch_serving(),
              "a lost notification does not prevent a replacement port from serving");
        check(!hid_test_dioc(&dio) && rdch_get16(block + 10) == 1 &&
              rdch_get16(row + 8) == RDCH_ST_KIND_SCREEN &&
              rdch_get32(row + 4) && rdch_get32(row + 4) != generation &&
              !(rdch_get32(row + 12) & RDCH_ST_S_TOUCHING),
              "the replacement serial port starts a fresh Status generation");
        serial_packet = touch;
        serial_packet_size = sizeof(touch);
        vxd_queue_serial();
        dispatch_serial_first();
        check(!serial_packet_size && serial.decoder.down && real_sertouch_serving(),
              "the replacement port reads and decodes a packet");
        first = vxd_control(0x32, VMH, 0, 0, 0);
        check(!first && !serial.port && !serial_shutdown_pending &&
              !serial_event && serial_closes == closes + 2,
              "normal shutdown completes after a lost notification");
    }
    hid_test_serial_setting = NULL;
    finish_serial_exit_case();
    serial_ready = serial_real_io = 0;
    /* The next case starts a different image. */
    memset(&serial, 0, sizeof(serial));
}

static void test_serial_priority_conditions(int arrival, int critical)
{
    unsigned work = arrival ? serial_opens : serial_events;
    u32 f = 0;

    reset_serial_lifecycle();
    serial_ready = 1;
    if (arrival) {
        mock_plat_ddb = (u32)hid_test_plat;
        hid_plat_arrived(mock_plat_ddb);
    }
    else vxd_queue_serial();
    if (critical) vmm_begin_crit();
    else f = irq_save();
    if (arrival) dispatch_events();
    else dispatch_serial_first();
    check(arrival ? !!hid_arrival_priority : !!mock_serial_priority,
          arrival ? (critical ? "PLAT priority event waits for the critical section" :
                                "PLAT priority event waits for interrupts") :
                    (critical ? "serial priority event waits for the critical section" :
                                "serial priority event waits for interrupts"));
    if (critical) vmm_end_crit();
    else irq_restore(f);
    dispatch_events();
    check(arrival ? !hid_arrival_priority : !mock_serial_priority,
          "priority event dispatches after its restriction clears");
    check(arrival ? !hid_plat_event && !hid_arrival_pending && serial_opens == work + 1 :
                    !serial_event && serial_events == work + 1,
          "the driver clears its handle and handles the priority event once");
    serial_ready = 0;
    mock_plat_ddb = 0;
}

static void test_serial_inline_stop(void)
{
    unsigned closes = serial_closes;
    u32 old_step = mock_systime_step;

    start_real_serial();
    tsc_per_ms = mock_systime_step = 0;
    serial_close_fail = 1;
    vxd_queue_serial();
    hid_test_restore = dispatch_serial_on_shutdown;
    vxd_control(0x32, VMH, 0, 0, 0);
    check(!hid_test_restore && serial_shutdown_pending && serial_closes == closes + 1,
          "shutdown admission leaves the first stop attempt to the inline caller");
    serial_close_fail = 0;
    dispatch_serial_first();
    check(!serial.port && !serial_shutdown_pending, "serial retry closes after the inline attempt");
    finish_serial_exit_case();
    mock_systime_step = old_step;
}

static void test_hid_log_uart(void)
{
    u32 f;
    u16 old_port = com_port;

    com_port = 0x3f8;
    mock_log_uart = 1;
    mock_log_uart_writes = 0;
    hid_log_serial_clear();
    hid_log_set_serial(1);
    f = irq_save();
    hid_log_emit("test", 4);
    check(!mock_log_uart_writes && hid_log_serial_pending(),
          "HID log queues the debug copy from a masked caller");
    irq_restore(f);
    hid_log_serial_drain();
    check(mock_log_uart_writes == 4 && !mock_log_uart_mask,
          "HID log debug UART writes the queued line once with interrupts enabled");
    hid_log_set_serial(0);
    mock_log_uart = 0;
    com_port = old_port;
}

/* Count the census rows of the fixed serial Status slot. */
static unsigned serial_status_rows(void)
{
    u32 storage[RDCH_ST_MAX_BLOCK / sizeof(u32)], returned = 0;
    u8 *block = (u8 *)storage;
    struct dioc_params dio = {0};
    unsigned i, rows, found = 0;

    dio.code = RDCHCTL_STATUS;
    dio.out = storage;
    dio.out_size = sizeof(storage);
    dio.returned = &returned;
    if (hid_test_dioc(&dio) || returned < RDCH_ST_HEADER_SIZE) return 99;
    rows = rdch_get16(block + 10);
    for (i = 0; i < rows; ++i)
        if (rdch_get32(block + RDCH_ST_HEADER_SIZE + i * RDCH_ST_ENTRY_SIZE) ==
            HID_STATUS_SERIAL + 1) ++found;
    return found;
}

static void test_serial_suspension(int locked)
{
    struct tw_out down = {0};
    TOUCH_STATE *engine;
    u8 req[SER_HEADER_SIZE] = {0}, reply[SER_HEADER_SIZE + sizeof(struct tw_touch)];
    u32 written;
    unsigned opens, i;

    cb = &cb_storage;
    mock_version = 0x40a;
    mock_init_state = 0x40000000UL;
    start_real_serial();
    serial_real_io = 1;
    opens = serial_vcomm_opens;
    engine = (TOUCH_STATE *)TouchHostEngine(serial.host);
    down.flags = TW_OUT_ABS;
    down.buttons = engine->buttons = TW_BTN_LEFT;
    down.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &down);
    dispatch_events();
    check((m_serial_buttons & TW_BTN_LEFT) && engine->keys, "serial suspension starts with drag and Ctrl held");
    if (!locked) {
        hid_snap_closed = 0;
        check(serial_status_rows() == 1, "served serial screen is in the Status census");
    }
    if (!locked) {
        mock_key_limit = 64;
        fill_key_queue();
    }
    if (locked) core_pointer_enter();
    suspend_serial_poll();
    if (locked >= 2) mock_priority_fail = mock_timeout_fail = 1;
    suspend_polling();
    if (locked) {
        if (locked == 2)
            check(!serial_event && !key_timer && serial.release_owed,
                  "serial event and key timer are both refused with release owed");
        dispatch_global_event();
        if (locked == 3) {
            mock_timeout_fail = 0;
            mock_global_fail = 1;
        }
        core_pointer_leave();
        if (locked == 3) {
            check(key_timer && mock_last_timeout_ms == 50 && keyq_head != keyq_tail,
                  "serial pointer owner arms 50 ms key retry after a refused break event");
            mock_global_fail = 0;
        }
        if (locked == 2)
            check(!serial.release_owed && !engine->keys,
                  "serial pointer owner releases input even when event and timeout are refused");
        fire_serial_key_timer(50);
    }
    mock_priority_fail = mock_timeout_fail = 0;
    dispatch_events();
    for (i = 0; !locked && mock_key_timeout && i < 4; ++i) {
        fire_serial_key_timer(50);
        dispatch_events();
    }
    check(!(m_serial_buttons & TW_BTN_LEFT) && !engine->keys && serial.port && mock_last_key == 0x9d,
          locked ? "serial suspension releases drag and Ctrl after a busy lock" :
                   "serial suspension releases drag and Ctrl under a free lock");
    rdch_put32(req, SER_HEADER_SIZE);
    rdch_put32(req + 4, SER_HEADER_VERSION);
    check(real_sertouch_control(RDCHCTL_TOUCH_812, req, sizeof(req), reply, sizeof(reply), &written, 0) == 21,
          "serial 812h reports not ready while suspended");
    if (!locked)
        check(serial_status_rows() == 0, "suspended serial polling leaves the Status census");
    check(!start_polling(VMH, &fakecrs, 1, 0), "serial polling resumes");
    if (!locked)
        check(serial_status_rows() == 1, "resumed serial polling returns to the Status census");
    check(!real_sertouch_control(RDCHCTL_TOUCH_812, req, sizeof(req), reply, sizeof(reply), &written, 0) &&
          serial_vcomm_opens == opens, "serial 812h serves after resume without reopening");
    core_pointer_enter();
    if (serial_real_stop) sample_test_work();
    sertouch_stop();
    core_pointer_leave();
    serial_real_io = serial_real_stop = 0;
}

#endif

#ifdef PKG_HID
#define INPUT_POLL_LIFE
#include "tinputpoll.c"
#endif

int main(int argc, char **argv)
{
    reset_mocks();
#ifdef PKG_HID
    if (argc == 2 && !strcmp(argv[1], "--input-poll"))
        return test_production_input_poll();
    verbose = argc > 1;
    check(open_hook_header(), "port open: VMM finds the next handler through the hook's header");
    test_hid_services();
    test_hid_coexistence();
    test_hid_bus_refusal();
    test_hid_hold_text();
    test_hid_kbc_reply();
    test_hid_diag_event_retry();
    test_hid_diag_registry();
    test_hid_reserved_controls();
    test_hid_dioc_ranges();
    test_hid_status();
    test_hid_diag_origin();
    test_hid_diag_transport();
    test_snapshot_inventory_reconcile();
    test_snapshot_binding_bounds();
    test_snapshot_inventory();
    test_snapshot_reprobe();
    test_hid_report_log();
    test_hid_ring();
    test_hid_serial_log();
    test_hid_i2c_report_privacy();
    test_aux_refusal_scrub();
    test_aux_refusal_restart();
    test_ps2_stick_rows();
    test_stick_scroll_option();
    test_pad_settings();
    test_aux_refusal_once();
    test_aux_irq();
    test_aux_ccb_privacy();
    test_ps2_poll_setting();
    test_aux_poll();
    test_aux_poll_ambiguity();
    test_aux_poll_evidence();
    test_aux_poll_once();
    test_aux_exits();
    test_hid_i2c_client();
    test_i2c_busy_descriptor_guesses();
    test_i2c_retry_exhaustion();
    test_i2c_pad_type_retry();
    test_i2c_alternate_resources();
    test_i2c_final_refusals();
    test_i2c_same_segment();
    test_i2c_firmware_segment();
    test_i2c_mode_refusal();
    test_i2c_runtime_fallback();
    test_i2c_platform_refusal_clear();
    test_i2c_descriptor_no_hint();
    test_i2c_inventory_no_memory();
    test_i2c_inventory_refusal_clear();
    test_i2c_owner_retry();
    test_i2c_resume_refusal_clear();
    test_snapshot_i2c_inventory();
    test_i2c_alternate_fallback();
    test_i2c_descriptor_refusal_ids();
    test_setting_refusals();
    test_hid_platform_i2c();
    test_hid_tsc();
    test_hid_port_delay();
    test_hid_tsc_reset();
#ifdef RDCH_I2C_TRACE
    test_poll_stage_trace();
#endif
    test_hid_foreign_ps2_loader();
    test_hid_pm_ps2_owners();
    test_hid_smbus_plat_devnode();
    test_hid_ps2_takeover();
    test_hid_route_release();
    test_hid_input_event_retry();
    test_hid_closed_exit();
    test_hid_ps2_start_ambiguity();
    test_hid_dynamic_load();
    test_hid_start_wakeup_failure();
    test_hid_arrival_recovery();
    test_hid_arrival_ownership();
    test_hid_arrival_window();
    test_hid_mouse_route();
#ifdef WIN9X
    test_input_event();
#endif
    test_hid_unload_touch_ctrl();
    test_i2c_deferred_sleep();
    test_i2c_busy_deferred_sleep();
    test_i2c_sleep_budget();
    test_i2c_fresh_discovery();
    test_i2c_firmware_bus_identity();
    test_i2c_firmware_inventory_restart();
    test_i2c_input_log();
    test_i2c_keyboard();
    test_i2c_keyboard_merge();
    test_snapshot_critical_exit();
    test_snapshot_closed_admission();
    test_i2c_snapshot();
    test_hid_diag_dynamic_ready();
    test_hid_serial_integration();
    test_hid_serial_version();
    test_hid_serial_unload();
    test_hid_serial_unload_keys();
    test_hid_serial_poll_tick();
    test_serial_retry_poll(1);
    test_serial_retry_poll(0);
    test_serial_shutdown_order(0x04, 0, 0);
    test_serial_shutdown_order(0x32, 1, 0);
    test_serial_shutdown_order(0x04, 1, 1);
    test_serial_shutdown_order(0x04, 1, 2);
    test_shutdown_in_vcomm(VCOMM_READ);
    test_shutdown_in_vcomm(VCOMM_CLEAR);
    test_shutdown_in_vcomm(VCOMM_STATE);
    test_shutdown_in_vcomm(VCOMM_CLOSE);
    test_serial_failed_stop_retry();
    test_shutdown_poll_with_no_key_timer(0);
    test_shutdown_poll_with_no_key_timer(1);
    test_shutdown_with_armed_key_timer();
    test_serial_shutdown_order(0, 0, 0);
    test_serial_dynamic_exit();
    test_port_application_time();
    test_port_exit_without_application_time();
    test_port_unload_without_application_time();
    test_port_open_overlap();
    test_port_open_protection(0);
    test_port_open_protection(1);
    test_port_hook_at_load();
    test_serial_vm_terminate(0);
    test_serial_vm_terminate(1);
    test_finish_input_exit_key_state();
    test_serial_exit_arrival(1);
    test_serial_exit_arrival(0);
    test_idle_arrival_retry(0);
    test_idle_arrival_retry(1);
    test_idle_arrival_retry(2);
    test_serial_open_during_shutdown();
    test_serial_reload_api(0);
    test_serial_reload_api(1);
    test_serial_reload_overlap(1);
    test_serial_reload_overlap(0);
    test_serial_reload_registry_interrupt(0x32);
    test_serial_reload_registry_interrupt(0);
    test_serial_reload_timer();
    test_serial_options_unknown(0);
    test_serial_options_unknown(1);
    test_serial_options_unknown(2);
    test_serial_options_unknown(3);
    test_serial_options_unknown(4);
    test_serial_options_unknown(5);
    test_serial_options_unknown(6);
    test_serial_options_unknown(7);
    test_serial_options_unknown(8);
    test_serial_registry_reload(0);
    test_serial_registry_reload(1);
    test_serial_registry_reload(2);
    test_serial_registry_reload(3);
    test_serial_registry_reload(4);
    test_serial_registry_reload(5);
    test_serial_registry_reload(6);
    test_serial_registry_reload(7);
    test_serial_registry_reload(8);
    test_serial_registry_load_error();
    test_serial_reload_pending_options();
    test_serial_controller_options(0);
    test_serial_controller_options(1);
    test_serial_controller_options(2);
    test_serial_controller_options(3);
    test_serial_controller_options(4);
    test_serial_controller_options(5);
    test_serial_controller_options(6);
    test_serial_controller_options(7);
    test_serial_open_gate(0);
    test_serial_open_gate(1);
    test_serial_open_gate(2);
    test_serial_early_dynamic(0);
    test_serial_early_dynamic(1);
    test_serial_poll_key_retry();
    test_serial_timer_cancel();
    test_unlisted_plat(0);
    test_unlisted_plat(1);
    test_unlisted_plat(2);
    test_unlisted_plat(3);
    test_serial_lookup_before_com1(1);
    test_serial_lookup_before_com1(0);
    test_serial_lookup_before_com1(2);
    test_dynamic_core_serial();
    test_lookup_budget_once();
    test_arrival_after_core_start_fails();
    test_serial_suspension(0);
    test_serial_suspension(1);
    test_serial_suspension(2);
    test_serial_suspension(3);
    test_full_key_shutdown();
    test_shutdown_key_timer_with_poll();
    test_appy_pace(0x45A);
    test_appy_pace(0x40A);
    test_appy_pace(0x400);
    test_appy_no_timer(0x45A, 0);
    test_appy_no_timer(0x45A, 1);
    test_appy_no_timer(0x40A, 0);
    test_appy_no_timer(0x40A, 1);
    test_appy_no_timer(0x400, 0);
    test_appy_serial();
    test_key_queue_reservations();
    test_physical_key_replay();
    test_random_key_queue();
    test_serial_priority_registration();
    test_serial_priority_conditions(0, 0);
    test_serial_priority_conditions(0, 1);
    test_serial_priority_conditions(1, 0);
    test_serial_priority_conditions(1, 1);
    test_serial_exit_during_settings(0);
    test_serial_exit_during_settings(1);
    test_serial_exit_during_settings(2);
    test_serial_options_suspend(2);
    test_serial_options_suspend(1);
    test_serial_options_suspend(0);
    test_serial_close_loss(SER_IE_NOPEN, 0);
    test_serial_close_loss(SER_IE_HARDWARE, 0);
    test_serial_close_loss(6, 0);
    test_serial_close_loss(SER_IE_NOPEN, 1);
    test_exit_at_serial_admission(1);
    test_exit_at_serial_admission(0);
    test_suspension_at_reload_admission();
    test_suspend_during_read_validation();
    test_arrival_busy_pacing();
    test_serial_lost_poll(1);
    test_serial_lost_poll(0);
    test_serial_inline_stop();
    test_hid_log_uart();
    test_loader_system_exit(1, 0);
    test_loader_system_exit(0, 0);
    test_loader_system_exit(0, 1);
    test_lost_notification_exit(1, 1);
    test_lost_notification_exit(1, 0);
    test_lost_notification_exit(0, 1);
    check(!n_bad_context, "RDCHID work runs in the required VMM contexts");
    reset_mocks();
    test_absolute_button_edges();
    reset_mocks();
    test_serial_button_sources();
    test_serial_mouse_route();
    test_serial_shutdown_queued_break();
    test_route_loss_serial_event();
    test_key_consumer_owner(0);
    test_key_consumer_owner(1);
    test_dormant_serial_refresh(0);
    test_dormant_serial_refresh(1);
    test_terminate_key_stream(0, 0);
    test_terminate_key_stream(1, 0);
    test_terminate_key_stream(0, 1);
    test_terminate_ps2_release();
    test_terminate_release_delivery(0);
    test_terminate_release_delivery(1);
    test_serial_packet_protocol();
    test_ps2_identity_and_absolute();
    reset_mocks();
    test_hid_screen_touch((const u32 *)WINCORE_DDB[DDB_SERVICES]);
    check(!n_far_unmasked, "every client call is staged with interrupts masked");
    printf("RDCHID life: %d checks, %d failed\n", checks, fails);
    return fails != 0;
#else
    if (argc == 3) {
        test_ps2_have_disk(argv[1], argv[2]);
        printf("Have Disk: %d checks, %d failed\n", checks, fails);
        return fails != 0;
    }
    if (argc > 1) verbose = 1;
    test_control_before_bss_clear();
    test_coexistence();
    test_coexistence_late();
    test_ifs_r0io();
    test_sysini_parser();
    mock_mouse_selection = "platmou.drv";
    test_cb_alloc_failure();
    test_ps2_route_quiesce();
    test_ps2_start_failure();
    test_partial_kbc_start();
    test_final_kbc_write();
    test_core_start_failure();
    test_pmapi_ps2_ownership();
    test_unhook_ownership();
    test_queue_order();
    test_unload();
    test_repeated_start();
    test_poll_timeout_failure();
    test_late_mouse_registration();
    test_reclaim_failure();
    test_mouse_owner();
    test_mouse_event_failure();
    test_keyboard_start();
    test_batch_timeout_failure();
    test_large_batch();
    test_i2c_owners();
    test_i2c_interface();
    test_i2c_touch_lifecycle();
    test_i2c_start_cancelled();
    test_keyboard_drain();
    test_keyboard_state_guard();
    test_global_event_failure();
    test_ps2_adoption();
    test_touch_registry();
    test_ps2_publish_check();
    test_ps2_backup_read_count();
    test_ps2_persistent_backup();
    test_ps2_optional_values();
    test_win95_static_boot();
    test_pm_mouse_shutdown();
    test_static_boot(0x40A);
    test_static_boot(0x45A);
    test_static_wait_limit(0);
    test_static_wait_limit(1);
    test_static_boot_order(0x400);
    test_static_boot_order(0x40A);
    test_static_boot_order(0x45A);
    test_static_queue_recovery();
    test_static_shutdown_gate();
    test_static_start_requests();
    test_static_start_completion();
    test_static_mouse_fallback();
    test_static_firmware_i2c();
    mock_version = 0x400;
    test_plat_services();
    test_plat_arrival();
    test_probe_system_vm();
    test_amd_dynamic_start();
    test_pci_start_revoked();
    test_apm_abi_and_poll_validation();
    test_deferred_event_failures();
    test_appy_lost_timer();
    test_smbus_handover();
    test_no_tsc();
    test_plat_bus_exit();
    test_ps2_identity_and_absolute();
    check(!n_bad_context, "CONFIGMG and IFSMgr never run from a timer or restricted priority event");
    check(!n_bad_ps2_file_regs, "regfile: open, write, close and rename use the expected registers");
    if (fails) {
        printf("tvxdlife: %d of %d check(s) failed\n", fails, checks);
        return 1;
    }
    printf("tvxdlife: all %d checks passed\n", checks);
    return 0;
#endif
}
#else
#include "tvxdi2c.inc"

static int keep_timer_lost;

static void lose_timer_in_poll(void)
{
    i2c_busy = mock_timeout_fail = mock_global_fail = 1;
    fire_timer();
    check(started && !poll_timer && !poll_transition && !poll_suspended &&
          !n_core_shutdown && !ev_pending,
          "Windows 3.x: timer failure inside core_poll leaves suspension to the caller");
    i2c_busy = 0;
    mock_timeout_fail = keep_timer_lost;
}

static void test_win31_poll(int v86, int suspend)
{
    started = core_up = poll_timer = 1;
    poll_suspended = poll_transition = 0;
    n_core_poll = n_core_shutdown = mock_timeout_fail = mock_global_fail = 0;
    keep_timer_lost = suspend;
    during_core_poll = lose_timer_in_poll;
    if (v86) {
        fakecrs.eax = 2;
        vxd_v86api(VMH, &fakecrs);
        check(!fakecrs.eax && !crit_depth,
              "Windows 3.x: V86 function 2 completes and leaves VMM critical");
    } else {
        plat_kick();
        check(mock_global_queued && ev_pending == EV_POLL,
              "Windows 3.x: polling queues a global event");
        mock_global_queued = 0;
        vxd_event(VMH, &fakecrs);
    }
    check(n_core_poll == 1 && !ev_pending && !poll_transition && !n_hw_under_crit,
          "Windows 3.x: recovery completes after one poll and outside VMM critical");
    if (suspend) {
        check(!poll_timer && !started && poll_suspended && n_core_shutdown == 1,
              v86 ? "Windows 3.x: V86 function 2 suspends after persistent failure" :
                    "Windows 3.x: poll event suspends after persistent failure");
    } else {
        check(poll_timer && started && !poll_suspended && !n_core_shutdown,
              v86 ? "Windows 3.x: V86 function 2 rearms the timer after core_poll" :
                    "Windows 3.x: poll event rearms the timer after core_poll");
    }
}

static void test_win31_marker(void)
{
    const u32 *services = (const u32 *)WINCORE_DDB[DDB_SERVICES];

    check(services && WINCORE_DDB[DDB_SERVICE_COUNT] == 2, "PLAT.386 DDB: two entries");
    if (services && WINCORE_DDB[DDB_SERVICE_COUNT] == 2)
        check_plat_service_marker(services[PLAT_GET_VERSION]);
    check_plat_pm_marker();
    check(vxd_standalone_cb("") == 0 && cb && owned_cb == cb &&
          cb->version == 0x0122 && cb->caps == 0x80000013UL,
          "PLAT.386 standalone control block: version is 0122h and caps is 80000013h");
    vmm_heap_free(owned_cb);
    cb = owned_cb = NULL;
    standalone = 0;
}

int main(void)
{
    mock_version = 0x30A;
    test_win31_marker();
    test_win31_poll(0, 0);
    test_win31_poll(0, 1);
    test_win31_poll(1, 0);
    test_win31_poll(1, 1);
    printf("Windows 3.x markers and poll recovery: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
#endif
