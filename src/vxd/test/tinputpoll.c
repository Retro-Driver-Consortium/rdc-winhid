/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef INPUT_POLL_LIFE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tvxdstub.h"

extern u32 dbg_level;
void pool_init(u32 lin, u32 phys, u32 size);
u32 pool_free_bytes(void);

#include "../platvxd.c"
#include "../screensink.c"
#else
/* Use the lifecycle fixture's VMM mocks and keep its other core separate. */
#undef CORENAME
#define cb input_poll_cb
#define core_flags input_poll_flags
#define start_ms input_poll_start_ms
#define pointer_poll_busy input_poll_busy
#define core_pointer_enter input_poll_pointer_enter
#define core_pointer_leave input_poll_pointer_leave
#define core_init input_poll_init
#define core_irq input_poll_irq
#define core_shutdown input_poll_shutdown
#define core_suspend input_poll_suspend
#define core_resume input_poll_resume
#define core_api input_poll_api
#define core_poll input_poll_appy
#define core_poll_input input_poll_dispatch
#define hid_i2c_poll input_poll_appy_i2c
#define hid_i2c_poll_event input_poll_i2c
#define smbtp_poll input_poll_appy_smbus
#define smbtp_poll_event input_poll_smbus
#define ps2tp_tick input_poll_ps2
#define ptp_tick input_poll_ptp

void hid_i2c_poll(void);
void hid_i2c_poll_event(void);
void smbtp_poll(void);
void smbtp_poll_event(void);
void ps2tp_tick(void);
void ptp_tick(void);
#endif
#include "corent.c"
#ifdef INPUT_POLL_LIFE
#undef core_poll_input
#else
/* The serial touch module is not linked here. A tick can owe a release,
   which must be paid while the pointer lock is still held. */
static int release_owed, releases, release_unlocked, raise_release;
int sertouch_release_pending(void) { return release_owed; }
void sertouch_release(void)
{
    if (!pointer_poll_busy) ++release_unlocked;
    release_owed = 0;
    ++releases;
}
void sertouch_tick(void) { }
/* The PnP module is not linked here either: no shutdown runs. */
int pnp_shutting_down(void) { return 0; }
#endif

enum { POLL_I2C = 1, POLL_SMBUS, TICK_PS2, TICK_PTP };
static unsigned calls[8], count;
#ifndef INPUT_POLL_LIFE
static void (__cdecl *queued)(void);
static struct crs regs;

static void check(int passed, const char *message)
{
    if (!passed) {
        fprintf(stderr, "%s\n", message);
        exit(1);
    }
}

#endif

static void record(unsigned call)
{
    if (count < ARRAY_SIZE(calls)) calls[count] = call;
    ++count;
}

void hid_i2c_poll_event(void) { record(POLL_I2C); }
void smbtp_poll_event(void) { record(POLL_SMBUS); }
void ps2tp_tick(void) { record(TICK_PS2); }
void ptp_tick(void)
{
    record(TICK_PTP);
#ifndef INPUT_POLL_LIFE
    if (raise_release) {
        raise_release = 0;
        release_owed = 1;
    }
#endif
}

#ifndef INPUT_POLL_LIFE
u32 irq_save(void) { return 0; }
void irq_restore(u32 flags) { (void)flags; }
u32 __cdecl vmm_version(void) { return 0x40A; }
u32 __cdecl vmm_system_time(void) { return 0; }
u64 __cdecl cpu_rdtsc64(void) { return 0; }

void __cdecl thk_vmevent(void) { vxd_vmevent(sysvm, &regs); }
void __cdecl thk_vmgated(void) {}
void __cdecl thk_mousekeys(void) {}
void __cdecl thk_keyretry(void) {}

u32 __cdecl vmm_priority_event(u32 boost, u32 vm, u32 flags, u32 ref,
                               void *func, u32 timeout)
{
    (void)boost; (void)ref; (void)timeout;
    check(vm == sysvm && flags == 0x29 && func == (void *)thk_vmevent && !queued,
          "expected one 29h input event for the system VM");
    queued = thk_vmevent;
    return 1;
}

u32 __cdecl vmm_set_timeout(u32 ms, void *func, u32 ref)
{
    (void)ms; (void)func; (void)ref;
    check(0, "unexpected retry timer");
    return 0;
}

void __cdecl vmm_save_client(void *buf, struct crs *c) { (void)buf; (void)c; }
void __cdecl vmm_restore_client(void *buf, struct crs *c) { (void)buf; (void)c; }
void __cdecl vmm_begin_nest(struct crs *c) { (void)c; }
void __cdecl vmm_end_nest(struct crs *c) { (void)c; }
void __cdecl vmm_resume_exec(struct crs *c) { (void)c; }
void __cdecl vmm_far_call(u32 seg, u32 off, struct crs *c)
{
    (void)seg; (void)off; (void)c;
    check(0, "unexpected mouse delivery");
}

#endif

static void dispatch_input_poll(void)
{
#ifdef INPUT_POLL_LIFE
    int before = n_priority_event;
#else
    void (__cdecl *event)(void);
#endif
    input_due = 1;
    queue_mouse_event();
#ifdef INPUT_POLL_LIFE
    check(m_pending && n_priority_event == before + 1 && mock_mouse_event_flags == 0x29,
          "input event was not queued at 29h");
    vxd_vmevent(VMH, &fakecrs);
#else
    check(queued && m_pending, "input event was not queued");
    event = queued;
    queued = NULL;
    event();
#endif
    check(!m_pending && !input_due, "input event did not consume the reservation");
}

static unsigned appy_i2c;

void hid_i2c_poll(void)
{
    unsigned before = count;
    ++appy_i2c;
    check(pointer_poll_busy, "Appy poll did not acquire the pointer lock");
    dispatch_input_poll();
    check(count == before, "nested input event ran pointer pollers");
    check(pointer_poll_busy, "nested input event released the Appy pointer lock");
}
void smbtp_poll(void) { record(POLL_SMBUS); }

static void check_input_poll(void)
{
    dispatch_input_poll();
    check(count == 4, "input event must call all four pollers once");
    check(calls[0] == POLL_I2C && calls[1] == POLL_SMBUS &&
          calls[2] == TICK_PS2 && calls[3] == TICK_PTP,
          "input event poll order must be I2C, SMBus, PS/2, PTP");
    check(!pointer_poll_busy, "input event did not release the pointer lock");
    count = 0;
}

#ifdef INPUT_POLL_LIFE
static int test_production_input_poll(void)
{
    mock_version = 0x40A;
    sysvm = VMH;
    use_production_input_poll = 1;
#else
int main(void)
{
    sysvm = 1;
#endif
    started = 1;                    /* Test core admission with the VxD active. */
    dispatch_input_poll();
    check(!count, "input event polled with CF_STARTED clear");

    core_flags = CF_STARTED;
    check_input_poll();
    core_poll();
    check(appy_i2c == 1, "Appy poll must read I2C once");
    check(count == 3 && calls[0] == POLL_SMBUS && calls[1] == TICK_PS2 &&
          calls[2] == TICK_PTP && !pointer_poll_busy,
          "Appy poll did not finish after the nested event");
    count = 0;
    check_input_poll();
#ifndef INPUT_POLL_LIFE
    raise_release = 1;
    check_input_poll();
    check(releases == 1 && !release_owed && !release_unlocked,
          "a release owed during an input tick is paid before the pointer lock clears");
#endif
#ifdef INPUT_POLL_LIFE
    printf("VxD input poll: %d checks, %d failed\n", checks, fails);
    return fails != 0;
#else
    puts("VxD input poll checks passed");
    return 0;
#endif
}
