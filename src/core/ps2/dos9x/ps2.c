/* ps2.c - PS/2 mouse on the 8042 auxiliary port, driven by the VxD (Windows 3.x 386 enhanced
   mode and Windows 95/98/ME). The mouse is switched to IntelliMouse Explorer mode (wheel and
   buttons 4 and 5, 4-byte packets) or IntelliMouse mode (wheel) when it answers to the knock
   sequences, and its packets take the path of the USB mice: vxd_ps2_mouse() -> WINMOUSE.DRV.
   Synaptics and ELAN touchpads are switched to their absolute protocols first (ps2tp.c:
   two-finger scrolling, taps, clickpads); one that has an SMBus companion (Synaptics
   InterTouch, ELAN) may run on SMBus instead (smbtp.c), its PS/2 side then stays silent.
   The 8042 itself is driven by kbc.c. The keyboard stays with VKD. */
#include "vxd.h"
#include "hidtrace.h"
#include "vxdhost.h"
#include "usb.h"
#include "kbcoutcome.h"
#ifndef PS2_DOS9X
#define PS2_DOS9X
#endif
#include "../mouse.h"
#include "../tpoint.h"
#ifdef PKG_HID
#include "coexist.h"
#include "vxddiag.h"
#include "ps2aux.h"
#ifdef HID_LIVE
#include "vxdlive.h"
static struct rdch_live_data rel_live;
static u8 stick_variant;
#endif
#define PS2_SMBUS_ALLOWED() hid_coexist_allowed(HID_SMBUS)
#define PS2_PAD_ALLOWED() (hid_coexist_allowed(HID_TOUCHPAD) && !(cb && (cb->opts2 & OPT2_NOTP)))
#else
#define PS2_SMBUS_ALLOWED() 1
#define PS2_PAD_ALLOWED() (!(cb && (cb->opts2 & OPT2_NOTP)))
#endif

#define KBC_STAT    0x64
#define ST_OBF      0x01            /* output buffer full */
#define ST_IBF      0x02            /* input buffer full */
#define ST_AUX      0x20            /* the output buffer holds mouse data */

static struct vid ps2vid;
static u32 ps2_irqh;
static int ps2_irqno;
static volatile int ps2_on, ps2_quiesced;
static u8 ps2_id;                   /* 0 standard, 3 IntelliMouse, 4 IntelliMouse Explorer,
                                       5 touchpad (ps2tp.c), 6 touchpad on SMBus (smbtp.c) */
static int ps2_smbus_capable, ps2_smbus_tried, ps2_recover_irq;
static int ps2_recover_left, ps2_exhausted_irq;
static u32 ps2_recover_ms;
#define PS2_RECOVER_ATTEMPTS 3
#define PS2_RECOVER_INTERVAL 2000UL
static PS2_MOUSE relative_mouse;
static PS2PAD relative_sink;
static u32 n_pkts;
static int relative_reprobe;
static PS2_RESET_WATCH native_watch;    /* the native FocalTech stream */
static u8 stick;                    /* an IBM TrackPoint: the middle button scrolls */
static u8 st_mid, st_moved;
extern u8 ps2tp_noscroll;           /* /NOSTICKSCROLL: the middle button is an ordinary button */
extern int ps2tp_no_scroll(int middle);     /* the same, after a change; middle: the button is held */
static u8 st_btn;                   /* the lone stick's middle button in the last packet */
extern TP_SETTINGS ps2tp_stick_cfg;
static int st_sy, st_sx;


static void ps2_byte(u8 b);
extern int kbc_aux_sample(u8 *status, u8 *byte);
extern wh_s32 wh_ps2_read_aux(wh_u32 port, wh_u8 *byte);
extern void kbc_restore_ccb(u8 ccb);
extern int kbc_end_checked(u8 ccb, int aux_int);
extern void __cdecl thk_int15(void);
#ifdef S4_STATIC
extern void s4_aux_reset(int failed);
#endif
extern u32 __cdecl vmm_hook_v86_int(u32 n, void *f);
extern u32 __cdecl vmm_unhook_v86_int(u32 n, void *f);
static int int15_hooked;
static u32 n_bioscalls;

/* aux bytes that are no answer while the mouse runs: packet bytes */
static void stray(u8 b)
{
    if (ps2_on) ps2_byte(b);
}

static BOOLEAN relative_send(void *ctx, UCHAR byte)
{
    (void)ctx;
    return (BOOLEAN)(!aux_cmd(byte));
}

static int relative_read(void *ctx, ULONG ms)
{
    (void)ctx;
    return kbc_read(1, ms);
}

static const PS2PAD_IO relative_io = { NULL, relative_send, relative_read };

static wh_s32 relative_parameters(void *host, wh_u8 *rate, wh_u8 *resolution)
{
    (void)host;
    *rate = 100;
    *resolution = 3;
    return WH_OK;
}

static int ps2_begin(u8 *ccb)
{
    kbc_stray = stray;
    return kbc_begin(ccb);
}

/* SMBus polling is independent of the PS/2 IRQ admission gate. */
static void ps2_smbus_out(int dx, int dy, int dz, int dw, int buttons)
{
    u32 flags = irq_save();
    if (ps2_on && ps2_id == 6) vxd_ps2_mouse(dx, dy, dz, dw, buttons);
    irq_restore(flags);
}

/* A FocalTech pad is reset by its own set-up and again when that fails, and a
   self test may take 2.5 s. These waits let the interrupts of the caller run
   between the polls. The controller transaction stays open: it keeps the
   keyboard and the aux interrupt closed at the controller and saves the
   keyboard's bytes, so nobody else reads the port meanwhile. */
static u32 wait_flags;
static volatile int wait_open;

static void wait_window(void)
{
    wait_open = 1;
    irq_restore(wait_flags);
    (void)irq_save();
    wait_open = 0;
}

static int wait_read(u32 ms)
{
    int b = -1;

    while (ms--) {
        b = kbc_read(1, 1);
        if (b >= 0) break;
        wait_window();
    }
    return b;
}

static int wait_cmd(u8 c)
{
    wait_window();
    return aux_cmd(c);
}

static int wait_once(u8 c)
{
    return kbc_io.once(c);
}

static const struct ps2io wait_io = { wait_cmd, wait_read, wait_once };

/* Record 0027 section 3.2, a FocalTech pad: its native mode, or reset, enable
   and nothing else, served as a plain three-byte mouse. */
static int ps2_program_gated(int *rollback_attempted)
{
    stick = 0;
    if (ps2tp_gate() == PS2_GATE_FOCALTECH && PS2_PAD_ALLOWED() &&
        ps2tp_prepare(&wait_io) && ps2tp_probe(&wait_io, vxd_ps2_mouse) && ps2tp_enable()) return 5;
    *rollback_attempted = 1;
    return ps2tp_bare(&wait_io) ? -1 : 0;
}

#if PS2_FAM_VMMOUSE
#define PS2_MOUSE_ONLY() ps2tp_is_mouse()
#else
#define PS2_MOUSE_ONLY() 0
#endif

/* probe and program the mouse: -1 none, else the device id in use */
static int ps2_program(int *rollback_attempted)
{
    int id, pad;
    ps2_smbus_capable = ps2_smbus_tried = 0;
    ps2tp_set_abs(vxd_ps2_mouse_abs);
    if (!ps2tp_gate_open()) return ps2_program_gated(rollback_attempted);
    if (!ps2tp_prepare(&kbc_io)) return -1;
    pad = PS2_PAD_ALLOWED() && ps2tp_probe(&kbc_io, vxd_ps2_mouse);
    if (pad) {
        u8 sa;
        int k = ps2tp_kind(&sa);
        ps2_smbus_capable = sa && !(cb && (cb->opts2 & OPT2_NOSMB));
#ifdef PKG_HID
        if (sa) {
            struct rdch_evidence *ev = hid_diag_probe(HID_PS2_DIAG);
            ev->companion = RDCH_FN_SMBUS;
            ev->companion_addr = sa;
        }
#endif
        /* The switch stays inside the controller transaction, interrupts off:
           the port must not be read between the identify and the switch, and
           the way back needs it. The set-up's time is bounded (smbtp.c). */
        if (PS2_SMBUS_ALLOWED() && ps2_smbus_capable) {
            if (!smbtp_start(k, sa, ps2_smbus_out)) {
#ifdef PKG_HID
                hid_diag_probe(HID_PS2_DIAG)->companion_pci = hid_diag_probe(HID_SMB_DIAG)->pci_loc;
#endif
                ps2tp_off();                            /* the PS/2 side stays silent */
                return 6;
            }
            /* A pad the switch reached may answer nothing on PS/2 any more: reset
               it and set it up again, this time without SMBus (synaptics.c of
               Linux resets the pad around the switch). Only then: the reset adds
               its bounded waits to the time the keyboard is held, and a pad that
               refused the version read is left as it was. */
            if (smbtp_reached()) {
                ps2tp_off();
                ps2_smbus_tried = 1;    /* no second switch behind this set-up */
                /* A failure here leaves the caller's own reset to try again. */
                if (!ps2tp_restore(&kbc_io) || !ps2tp_prepare(&kbc_io)) {
                    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2: no reset after the SMBus switch\n"));
                    return -1;
                }
                pad = ps2tp_probe(&kbc_io, vxd_ps2_mouse);
            }
#ifdef PKG_HID
            hid_diag_probe(HID_PS2_DIAG)->reason = hid_diag_probe(HID_SMB_DIAG)->reason;
#endif
        }
    }
    if (pad) {
        if (ps2tp_enable()) return 5;                   /* streaming on */
        /* Set up but not enabled: a reset makes a plain mouse of it, and
           fails for a device that is gone. */
#ifdef PKG_HID
        hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_PROTOCOL, RDCH_REASON_PS2_PROTOCOL,
                        0, hid_diag_probe(HID_PS2_DIAG)->protocol, RDCH_UNKNOWN, RDCH_RF_F_FALLBACK, 0, 0);
#endif
        ps2_smbus_capable = 0;
        ps2tp_off();
    }
    if (PS2_PAD_ALLOWED()) {
        if (!ps2tp_restore(&kbc_io)) {
            *rollback_attempted = 1;
            return -1;
        }
        /* The reset established defaults before negotiation. Any
           subsequent setup failure needs its own recovery. */
        if (aux_cmd(0xF5)) return -1;
    }
    {
        wh_u8 mode;
        TP_INFO info;
        if (wh_ps2_mouse_mode(&relative_io, WH_PS2_MOUSE_PROBE, &mode) != WH_OK) return -1;
        stick = (u8)(TpDetectRoute(TP_DIRECT, &relative_io, NULL, mode, &info) != 0);
#ifdef HID_LIVE
        stick_variant = info.Variant;
#endif
        if (stick) {
            /* Record 0027, section 9: the set-up is the button information, the
               safety step and the settings the host read, if any. */
            if (!TpStart(&relative_io, &info, &ps2tp_stick_cfg) && (info.Start & TP_START_LOST)) {
                /* The next command would be the argument it waits for. */
                WH_PS2_RESET reset;

                if (wh_ps2_reset(&relative_io, &reset) != WH_OK) return -1;
            }
        }
        if (Ps2MouseApply(&relative_io, relative_parameters, NULL) != WH_OK) return -1;
        id = mode;
#ifdef PKG_HID
        {
            struct rdch_evidence *ev = hid_diag_probe(HID_PS2_DIAG);
            hid_diag_query(HID_PS2_DIAG, 0, 0xF2, &mode, 1);
            if (!ev->protocol) {
                ev->fw1 = mode;
                ev->x_res = ev->y_res = 8;
            }
            if (stick) {
                u8 answer[2];
                answer[0] = info.Variant;
                answer[1] = info.Firmware;
                hid_diag_query(HID_PS2_DIAG, 0, TP_READ_ID, answer, 2);
                if (info.Start & TP_START_BUTTONS_READ)
                    hid_diag_query(HID_PS2_DIAG, 0, TP_EXT_BTN, &info.Buttons, 1);
                ev->fw2 = info.Firmware;
            }
        }
#endif
    }
    return id;
}

/* ---- packets ---- */
static void relative_pointer(void *ctx, UCHAR buttons, LONG x, LONG y, SHORT wheel, SHORT pan)
{
    int btn = buttons, dx = (int)x, dy = (int)y, dz = wheel, dw = pan, middle;
    (void)ctx;
    n_pkts++;
#ifdef HID_LIVE
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, &rel_live, plat_ms(), buttons, x, y, wheel, pan);
#endif
#ifdef PKG_HID
    hid_diag_report(HID_PS2_DIAG, relative_mouse.rx.bytes, relative_mouse.id ? 4 : 3);
#ifdef WIN9X
    if (stick) hid_status_stick_activity(HID_PS2_DIAG);
#endif
#endif
    middle = st_mid || st_btn;
    st_btn = (u8)(buttons & 4);
    if (stick && !ps2tp_no_scroll(middle)) {
        /* TrackPoint: the stick scrolls while the middle button is held (both directions),
           the middle button alone clicks */
        if (btn & 4) {
            if (!st_mid) {
                st_mid = 1;
                st_moved = 0;
                st_sx = st_sy = 0;
            }
            if (dx || dy) st_moved = 1;
            st_sy += dy;
            st_sx += dx;
            dz = st_sy / 8;
            dw = st_sx / 8;
            st_sy -= dz * 8;
            st_sx -= dw * 8;
            dz = -dz;
            dx = dy = 0;
            btn &= ~4;
        } else if (st_mid) {
            st_mid = 0;
            if (!st_moved) vxd_ps2_mouse(0, 0, 0, 0, btn | 4);
        }
    }
    vxd_ps2_mouse(dx, dy, dz, dw, btn);
}

/* Record 0048: a change of middle-button scrolling waits for its button. */
int ps2_stick_held(void)
{
    return stick && (st_mid || st_btn);
}

static void ps2_byte(u8 b)
{
    if (ps2_id == 5) {
        if (!ps2tp_gate_open()) Ps2ResetWatch(&native_watch, b, plat_ms());
        ps2tp_byte(b);
    } else if (ps2_id < 5 && !relative_reprobe) {
        if (Ps2MouseFeed(&relative_mouse, plat_ms(), b, &relative_sink) == WH_NOT_READY)
            relative_reprobe = 1;
    }
}

#ifdef PKG_HID
#define AUX_WATCH_MS 20
#define AUX_WINDOW_MS 100
#define AUX_POLL_MS 2
#define AUX_PERIOD_MS 1

extern void __cdecl thk_ps2_aux_timer(void);
extern void __cdecl thk_ps2_aux_event(void);
extern u32 __cdecl vtd_minimum(void);
extern int __cdecl vtd_begin_period(u32 ms);
extern void __cdecl vtd_end_period(u32 ms);
extern u32 __cdecl vtd_current_period(void);

static u32 aux_timer, aux_event, aux_wait_start, aux_poll_start;
static int aux_watch, aux_waiting, aux_delivered, aux_fault;
static volatile int aux_polled;
static int aux_report_poll, aux_period_held, aux_force_refuse;
static int aux_poll_logged;
static int aux_timer_running, aux_work_running;
static wh_u16 aux_poll_period;

static void aux_work(u32 f);
static unsigned ps2_poll_enabled;

void ps2_set_poll(unsigned enabled)
{
    ps2_poll_enabled = enabled;
}

/* All timeout and event bookkeeping runs under the interrupt lock.
   The independent one-shot also works when the general poll is off. */
static wh_s32 aux_schedule_rx(wh_s32 delay)
{
    if (delay > 0) {
        if (!aux_timer)
            aux_timer = vmm_set_timeout((u32)delay, (void *)thk_ps2_aux_timer, 0);
        return aux_timer ? WH_OK : WH_FULL;
    }
    if (aux_work_running) return WH_OK;
    if (!aux_event)
        aux_event = vmm_priority_event(0x1000, vmm_sys_vm(), PEF_SYSTEM_WORK,
                                       0, (void *)thk_ps2_aux_event, 0);
    return aux_event ? WH_OK : WH_FULL;
}

wh_s32 wh_ps2_schedule_rx(wh_u32 host, wh_u32 instance, wh_u32 deadline)
{
    if (host != PS2PAD_AUX_PORT || instance != PS2PAD_AUX_PORT) return WH_NO_TARGET;
    return aux_schedule_rx((wh_s32)(deadline - plat_ms()));
}

static wh_s32 aux_arm_timer(unsigned ms)
{
    return aux_schedule_rx(ms);
}

static void aux_cancel_timer(void)
{
    if (aux_timer) vmm_cancel_timeout(aux_timer);
    aux_timer = 0;
}

static void aux_queue_event(void)
{
    (void)wh_ps2_schedule_rx(PS2PAD_AUX_PORT, PS2PAD_AUX_PORT, plat_ms());
}

static int ps2_release_pending;

static int aux_pending_work(void)
{
    if (ps2_release_pending) return 1;
    if (!aux_polled && aux_period_held) return 1;
    if (hid_ps2_port_taken()) return 0;
    return aux_fault || (aux_report_poll && (plat_ms() - aux_poll_start >= AUX_WINDOW_MS ||
                         (!kbc_command_active() && !(inb(KBC_STAT) & (ST_OBF | ST_IBF)))));
}

static int aux_report(int polled)
{
    return hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_RESOURCES,
                           polled ? RDCH_REASON_INTERRUPT_POLLED : RDCH_REASON_PS2_NO_INTERRUPT,
                           0, ps2_irqno, AUX_WINDOW_MS, polled ? RDCH_RF_F_FALLBACK : 0, 0, 0);
}

void ps2_aux_disarm(void)
{
    u32 f = irq_save();
    aux_watch = aux_waiting = aux_fault = aux_polled = 0;
    if (aux_report_poll) {
        aux_report_poll = 0;
        /* Record the fallback before the port passes to another owner. */
        aux_report(1);
    }
    if (aux_period_held) {
        aux_queue_event();
        if (!aux_event) aux_arm_timer(AUX_POLL_MS);
    } else {
        aux_cancel_timer();
    }
    irq_restore(f);
}

int ps2_aux_pending(void)
{
    return aux_timer || aux_event || aux_period_held || aux_timer_running || aux_work_running;
}

static void aux_enable_watch(void)
{
    aux_delivered = aux_waiting = aux_fault = aux_force_refuse = 0;
    aux_watch = ps2_id != 6;
    if (aux_watch) aux_arm_timer(AUX_WATCH_MS);
}

static void aux_irq_delivered(void)
{
    if (!aux_delivered) {
        aux_delivered = 1;
        if (aux_watch) {
            aux_poll_logged = 0;
            hid_diag_aux_proven();
        }
    }
    aux_waiting = aux_fault = 0;
    if (aux_polled) {
        aux_polled = aux_report_poll = 0;
        aux_queue_event();
    }
}

/* Sample and take a byte under one lock. Decode before restoring flags so
   an IRQ cannot deliver the next byte ahead of this one. */
static void aux_poll_bytes(void)
{
    unsigned n;
    for (n = 0; n < 8; ++n) {
        u32 f = irq_save();
        if (!aux_polled || hid_ps2_port_taken() || kbc_command_active() ||
            (inb(KBC_STAT) & (ST_OBF | ST_AUX)) != (ST_OBF | ST_AUX)) {
            irq_restore(f);
            break;
        }
        {
            u8 byte;
            if (wh_ps2_read_aux(PS2PAD_AUX_PORT, &byte) == WH_OK) ps2_byte(byte);
        }
        irq_restore(f);
    }
}

void __cdecl ps2_aux_timeout(void)
{
    u32 now, f = irq_save();
    int poll = aux_polled;

    aux_timer = 0;
    aux_timer_running = 1;
    irq_restore(f);
    if (poll) aux_poll_bytes();

    f = irq_save();
    if (!hid_ps2_port_taken() && aux_watch && !aux_fault && !aux_polled) {
        if (kbc_command_active() ||
            (inb(KBC_STAT) & (ST_OBF | ST_AUX)) != (ST_OBF | ST_AUX)) {
            aux_waiting = 0;
        } else {
            now = plat_ms();
            if (!aux_waiting) {
                aux_wait_start = now;
                aux_waiting = 1;
            } else if (now - aux_wait_start >= AUX_WINDOW_MS) {
                aux_waiting = 0;
                if (aux_delivered) {
                    {
                        u8 byte;
                        if (wh_ps2_read_aux(PS2PAD_AUX_PORT, &byte) == WH_OK) ps2_byte(byte);
                    }
                    hid_diag_aux_lost_edge();
                    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER
                            "ps2: an aux byte waited without IRQ %d; read once\n", ps2_irqno));
                } else {
                    aux_fault = 1;
                }
            }
        }
    }
    if (aux_polled) {
        if (aux_arm_timer(aux_poll_period) != WH_OK) {
            aux_polled = aux_report_poll = 0;
            aux_force_refuse = aux_fault = 1;
        }
    } else if (aux_watch || aux_period_held) {
        aux_arm_timer(AUX_WATCH_MS);
    }
    if (aux_pending_work()) {
        aux_queue_event();
        if (!aux_event && !aux_work_running) {
            /* Windows 98 DDK, Time-Out Callback Procedures: "for other
               time-outs, the callback procedure is called at unrestricted
               event time." This callback uses Set_Global_Time_Out. */
            aux_work_running = 1;
            aux_work(f);
            f = irq_save();
        }
    }
    aux_timer_running = 0;
    irq_restore(f);
}

wh_s32 wh_ps2_poll_rate(wh_u32 port, wh_u8 mode, wh_u16 *period_ms, wh_u8 *rate_hz)
{
    if (port != PS2PAD_AUX_PORT || mode == 6) return WH_UNSUPPORTED;
    if (!ps2_on || !ps2_poll_enabled || hid_ps2_port_taken() || mode != ps2_id)
        return WH_DENIED;
    *period_ms = AUX_POLL_MS;
    *rate_hz = 40;
    return WH_OK;
}

/* The controller transaction can flush the waiting byte via the normal
   stray-byte path. F3 changes the report rate without resetting the decoder. */
static int aux_program_poll_rate(void)
{
    int rate, result;
    u8 ccb, rate_hz;

    if (wh_ps2_poll_rate(PS2PAD_AUX_PORT, ps2_id, &aux_poll_period, &rate_hz) != WH_OK)
        return KBC_FAILED;
    if (aux_arm_timer(aux_poll_period) != WH_OK) return KBC_FAILED;
    result = ps2_begin(&ccb);
    if (result) return result;
    rate = -1;
    if (!ps2tp_gate_open()) {
        /* A FocalTech pad takes no rate; it keeps its own, reporting on. */
        if (kbc_end_checked(ccb, 1)) {
            kbc_restore_ccb(ccb);
            return -1;
        }
        return 0;
    }
    if (!aux_cmd(0xF5))
        rate = ps2_id == 5 ? ps2tp_poll_rate() : (aux_cmd(0xF3) || aux_cmd(rate_hz) ? -1 : 0);
    if (aux_cmd(0xF4)) rate = -1;
    if (kbc_end_checked(ccb, 1)) {
        kbc_restore_ccb(ccb);
        return -1;
    }
    return rate;
}

void __cdecl ps2_aux_event(void)
{
    u32 f = irq_save();
    aux_event = 0;
    aux_work_running = 1;
    aux_work(f);
}

/* Enter with interrupts disabled and return with the original flags. */
static void aux_work(u32 f)
{
    int rate = KBC_FAILED, begin = 0, release = ps2_release_pending;

    /* Keep the image and work reserved while VTD runs with interrupts on. */
    if (!aux_polled && aux_period_held) {
        irq_restore(f);
        vtd_end_period(AUX_PERIOD_MS);
        f = irq_save();
        aux_period_held = 0;
    }
    if (!hid_ps2_port_taken() && aux_fault && aux_watch && !aux_delivered) {
        aux_fault = 0;
        if (ps2_poll_enabled && !aux_force_refuse) {
            aux_cancel_timer();
            rate = aux_program_poll_rate();
            if (rate == KBC_CCB_AMBIGUOUS) rate = aux_program_poll_rate();
            if (rate >= 0) {
                hid_diag_aux_polling();
                aux_polled = aux_report_poll = 1;
                aux_poll_start = plat_ms();
                begin = 1;
                /* An APM restart alone gives no proof that IRQ delivery works. */
                if (!aux_poll_logged) {
                    aux_poll_logged = 1;
                    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER
                            "ps2: IRQ %d never arrived; the PS/2 mouse port is polled every %u ms (Ps2Poll 1)\n",
                            ps2_irqno, AUX_POLL_MS));
                }
                if (rate)
                    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER
                            "ps2: ELAN rejected sample rate 40; using the pad's own rate\n"));
            }
        }
        if (!begin) {
            aux_watch = 0;
            /* Discard the packet fragment before releasing the port. */
            if (!kbc_command_active() &&
                (inb(KBC_STAT) & (ST_OBF | ST_AUX)) == (ST_OBF | ST_AUX))
            {
                u8 byte;
                (void)wh_ps2_read_aux(PS2PAD_AUX_PORT, &byte);
            }
            if (rate != KBC_CCB_AMBIGUOUS && aux_report(0))
                HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER
                        "ps2: the PS/2 mouse port has data but IRQ %d never arrived; "
                        "the %s cannot be served (Ps2Poll 1 reads it without the interrupt)\n",
                        ps2_irqno, ps2_id == 5 ? "touch pad" : "pointing device"));
            release = 1;
        }
    }
    irq_restore(f);

    if (begin && aux_polled) {
        int acquired = vtd_minimum() <= AUX_PERIOD_MS && aux_polled &&
                       vtd_begin_period(AUX_PERIOD_MS);
        if (!acquired)
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER
                    "ps2: VTD timer interrupt period %lu ms\n", vtd_current_period()));
        f = irq_save();
        aux_period_held = acquired;
        irq_restore(f);
    }
    if (release) vxd_mouse_release();

    f = irq_save();
    if (!hid_ps2_port_taken() && aux_report_poll && aux_pending_work()) {
        aux_report_poll = 0;
        aux_report(1);
    }
    aux_work_running = 0;
    if (ps2_release_pending) {
        aux_arm_timer(AUX_WINDOW_MS);
    } else if (aux_pending_work()) {
        aux_queue_event();
        if (!aux_event) aux_arm_timer(AUX_POLL_MS);
    } else if (!aux_watch && !aux_polled) {
        aux_cancel_timer();
    }
    irq_restore(f);
}
#endif

/* VPICD hardware interrupt (vxd_hwint): mouse bytes in the controller are ours, keyboard
   bytes are left to VKD */
u32 ps2_hwint(u32 h)
{
    int n = 0;
    if (h != ps2_irqh) return 1;
    if (wait_open) {
        /* an IRQ 12 from before the set-up; the byte in the controller is its reply */
        vpicd_phys_eoi(ps2_irqh);
        return 0;
    }
#ifdef PKG_HID
    if ((!ps2_on && !ps2_quiesced) || hid_ps2_port_taken()) return 1;
    /* The lower IRQ handler cannot consume the still-owned AUX stream. */
    if (ps2_quiesced || kbc_command_active()) {
        vpicd_phys_eoi(ps2_irqh);
        return 0;
    }
#else
    if (!ps2_on) return 1;
#endif
    while (n < 16) {
        u8 st, b;
        if (!kbc_aux_sample(&st, &b)) break;
#ifdef PKG_HID
        aux_irq_delivered();
        hid_diag_controller(HID_PS2_DIAG, 1, st);
#endif
        ps2_byte(b);
        n++;
    }
    if (!n) {
        /* an IRQ 12 left over from a byte read in the loop above while a keyboard byte waits:
           a BIOS mouse handler further down the chain would read port 60h and take the key
           (a lost Shift release), so it ends here; the keyboard byte has its own IRQ 1 */
        if ((inb(KBC_STAT) & (ST_OBF | ST_AUX)) != ST_OBF) return 1;
    }
    vpicd_phys_eoi(ps2_irqh);
    return 0;
}

/* INT 15h AH=C2h, the pointing device BIOS, while the mouse is ours: every call succeeds
   without touching the mouse, so that Windows' own mouse drivers (VMOUSE / MSMOUSE.VXD through
   the BIOS), DOS mouse drivers and the BIOS do not switch it back to 3-byte packets. They get
   no data: the mouse reaches the programs through WINMOUSE.DRV. */
u32 __cdecl vxd_int15(u32 vm, struct crs *c)
{
    u8 al = (u8)c->eax;
    (void)vm;
    if (((c->eax >> 8) & 0xFF) != 0xC2) return 1;
#ifdef PKG_HID
    if ((!ps2_on && !ps2_quiesced) || hid_ps2_port_taken()) return 1;
#else
    if (!ps2_on) return 1;
#endif
    if (!n_bioscalls++) HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ps2: pointing device BIOS call %04lx answered by WINUSB\n", c->eax & 0xFFFF));
    switch (al) {
    case 0x01:                                  /* reset: self test passed, device id 0 */
        c->ebx = (c->ebx & 0xFFFF0000UL) | 0x00AA;
        break;
    case 0x04:                                  /* device id */
        c->ebx &= 0xFFFF00FFUL;
        break;
    case 0x06:
        if (((c->ebx >> 8) & 0xFF) == 0) {      /* status: enabled, 100 reports/s, 8 counts/mm */
            c->ebx = (c->ebx & 0xFFFFFF00UL) | 0x20;
            c->ecx = (c->ecx & 0xFFFFFF00UL) | 3;
            c->edx = (c->edx & 0xFFFFFF00UL) | 100;
        }
        break;
    case 0x00: case 0x02: case 0x03: case 0x05: case 0x07:
        break;
    default:
        c->eax = (c->eax & 0xFFFF00FFUL) | 0x0100;     /* invalid function */
        c->eflags |= 1;
        return 0;
    }
    c->eax &= 0xFFFF00FFUL;
    c->eflags &= ~1UL;
    return 0;
}

/* Reset to the power-on packet format while the controller is open. A gated
   pad's self test gets the time wh_ps2_reset gives it in the set-up: a pad that
   passes there must not fail the stop, which its recovery begins with. The wait
   for any other device runs with the interrupts off and stays short. */
static int ps2_reset(void)
{
    int open = ps2tp_gate_open();

    if (open) aux_cmd(0xF5);
    if (!aux_cmd(0xFF)) {
        int bat = open ? kbc_read(1, 1000) : wait_read(2500);
        int id = open ? kbc_read(1, 30) : bat == 0xAA ? wait_read(200) : -1;

        if (bat == 0xAA && id == 0) {
            relative_reprobe = 0;
            wh_ps2_reset_notice(&relative_mouse.rx, plat_ms(), 0);
            return 0;
        }
    }
    return KBC_FAILED;
}

/* Windows' mouse drivers may share IRQ 12 too (MSMOUSE.VXD reads the mouse through the BIOS
   after we have started): VPICD calls the handler virtualized last first, so the IRQ is
   virtualized again once they are set up (WINMOUSE.DRV registering is that moment). */
void ps2_reclaim(void)
{
    u32 f, h;
    if (!ps2_on || !ps2_irqh) return;
    f = irq_save();
#ifdef PKG_HID
    if (hid_ps2_port_taken()) {
        irq_restore(f);
        return;
    }
#endif
    vpicd_force_default(ps2_irqh);
    h = vpicd_virtualize(&ps2vid);
    ps2_irqh = h;
    if (h) vpicd_unmask(h);
    irq_restore(f);
    if (!h) {
#ifdef PKG_HID
        hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_INTERRUPT_CONNECT,
                        0, ps2_irqno, 0, 0, 0, 0);
#endif
        ps2_release();
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2: IRQ %d lost, the PS/2 mouse is left to Windows\n", ps2_irqno));
    }
}

int ps2_is_irq(u32 h)
{
    return ps2_irqh && h == ps2_irqh;
}

/* the VxD must stay loaded while the IRQ 12 handle or the INT 15h hook is held: the VPICD
   handler and the chain point into this code */
int ps2_held(void)
{
    return ps2_irqh != 0 || int15_hooked || kbc_command_active();
}

u32 ps2_status(void)
{
    if (!ps2_on || (ps2_id == 6 && !smbtp_active())) return 0;
    return 1 | (ps2_id >= 3 ? 2 : 0) | (ps2_id == 4 ? 4 : 0) | (ps2_id >= 5 ? 8 : 0);
}

static void ps2_unhook_bios(void)
{
    if (int15_hooked && vmm_version() >= 0x400 &&
        vmm_unhook_v86_int(0x15, (void *)thk_int15) == 0)
        int15_hooked = 0;
}

/* The VxD route is the IRQ line selected by its device node. */
wh_s32 wh_ps2_claim_aux(wh_u32 port, wh_u8 route)
{
    int installed = 0;
    int irq = route;

    if (port != PS2PAD_AUX_PORT || !route || route > 15) return WH_NO_TARGET;
    if (ps2_irqh && ps2_irqno != irq) return WH_BUSY;
    if (!int15_hooked && vmm_hook_v86_int(0x15, (void *)thk_int15) == 0)
        int15_hooked = installed = 1;
    if (!ps2_irqh) {
        /* shared: VKD (Windows 3.x) keeps its own handler on IRQ 12 for the BIOS mouse */
        memset(&ps2vid, 0, sizeof(ps2vid));
        ps2vid.irq = (u16)irq;
        ps2vid.options = 2;             /* VPICD_Opt_Can_Share */
        ps2vid.hw_int = (u32)thk_hwint;
        ps2vid.iret_timeout = 500;
        ps2_irqh = vpicd_virtualize(&ps2vid);
        if (!ps2_irqh) {
            if (installed) ps2_unhook_bios();
#ifdef PKG_HID
            hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_INTERRUPT_CONNECT,
                            0, (u32)irq, 0, 0, 0, 0);
#endif
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2: IRQ %d is not shareable, the PS/2 mouse is left to Windows\n", irq));
            return WH_IO;
        }
        ps2_irqno = irq;
    }
    return WH_OK;
}

int ps2_start(int irq)
{
    u32 f;
    u8 ccb;
    int id, rollback_attempted = 0;
    if (irq <= 0 || irq > 15) irq = 12;
#ifdef PKG_HID
    if (ps2_release_pending || hid_ps2_port_taken() || !hid_coexist_allowed(HID_PS2)) return -1;
#endif
    if (ps2_quiesced) return -1;
    if (ps2_on) return ps2_irqno == irq ? 0 : -1;
    if (cb && (cb->opts2 & OPT2_NOPS2)) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2: /NOPS2, the PS/2 mouse is left to Windows\n"));
        return -1;
    }
    if (ps2_irqh && ps2_irqno != irq) {
        ps2_release();
        if (ps2_irqh) return -1;
    }
#ifdef PKG_HID
    hid_diag_begin(HID_PS2_DIAG, (unsigned)irq);
#endif
    vxd_input_init();
    if (wh_ps2_claim_aux(PS2PAD_AUX_PORT, (wh_u8)irq) != WH_OK) return -1;
    f = irq_save();
    wait_flags = f;
#ifdef PKG_HID
    if (hid_ps2_port_taken()) {
        irq_restore(f);
        return -1;
    }
#endif
    id = ps2_begin(&ccb);
    if (id == KBC_CCB_AMBIGUOUS) id = ps2_begin(&ccb);
    if (id == KBC_CCB_AMBIGUOUS) {
        irq_restore(f);
        return id;
    }
    if (id) {
#ifdef PKG_HID
        hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_NO_RESOURCES,
                        0, 0, 0, 0, 0, 0);
#endif
        irq_restore(f);
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2: no keyboard controller\n"));
        return -1;
    }
    id = ps2_program(&rollback_attempted);
    if (id < 0 || kbc_end_checked(ccb, 1)) {
#ifdef PKG_HID
        if (id >= 0)
            hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_INTERRUPT_CONNECT,
                            0, (u32)irq, 0, 0, 0, 0);
        else if (hid_diag_probe(HID_PS2_DIAG)->reason != RDCH_REASON_PS2_PROTOCOL)
            hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_IDENTIFY, RDCH_REASON_PS2_NO_DEVICE,
                            0, 0, 0, 0, 0, 0);
        hid_diag_publish(HID_PS2_DIAG, RDCH_STATE_DECLINED);
#endif
        if (id == 6) smbtp_stop();
        ps2tp_off();
#ifdef PKG_HID
        vxd_release_aux_buttons();
#endif
        if (!rollback_attempted || id >= 0) ps2_reset();
        kbc_restore_ccb(ccb);
        irq_restore(f);
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER id < 0 ? "ps2: no PS/2 mouse\n" : "ps2: cannot enable auxiliary interrupt\n"));
        return -1;
    }
    ps2_id = (u8)id;
    relative_mouse.id = ps2_id;
    relative_mouse.buttons = 0;
    relative_sink.Out = relative_pointer;
    relative_reprobe = 0;
    st_mid = st_moved = st_btn = 0;
    wh_ps2_reset_notice(&relative_mouse.rx, plat_ms(), 0);
    ps2_on = 1;
    ps2_recover_irq = ps2_exhausted_irq = 0;
#ifdef PKG_HID
    {
        struct rdch_evidence *ev = hid_diag_probe(HID_PS2_DIAG);
        if (!ev->protocol) {
            ev->protocol = id == 4 ? RDCH_PROTOCOL_EXPLORER : id == 3 ? RDCH_PROTOCOL_INTELLIMOUSE :
                           stick ? RDCH_PROTOCOL_TRACKPOINT : RDCH_PROTOCOL_PS2;
            ev->buttons = id == 4 ? 5 : 3;
            ev->caps = RDCH_CAP_SEPARATE_BUTTONS | RDCH_CAP_MIDDLE_BUTTON;
            strlcpy(ev->model, stick ? "TrackPoint" : id == 4 ? "IntelliMouse Explorer" :
                    id == 3 ? "IntelliMouse" : "PS/2 mouse", sizeof(ev->model));
        }
#ifdef WIN9X
#if PS2_FAM_VMMOUSE
        /* The VMware mouse is a mouse here too: no pad row (record 0027 section 7). */
        if (id == 5 && ps2tp_is_mouse()) {
        } else
#endif
        if (id == 5) {
            hid_status_pad_start(HID_PS2_DIAG);
            if (ps2tp_stick_found()) hid_status_stick_found(HID_PS2_DIAG);
        } else if (id < 5 && stick) {
            /* A TrackPoint alone, from its identification (0013 s14.3). */
            hid_status_stick_start(HID_PS2_DIAG);
        }
#endif
        if (id == 6) ev->route = RDCH_ROUTE_PS2_TO_SMBUS;
        hid_diag_publish(HID_PS2_DIAG, ((ev->reason == RDCH_REASON_PS2_PROTOCOL ||
                        ev->reason == RDCH_REASON_NO_MEMORY) && id < 5) ||
                        (ev->reason >= RDCH_REASON_SMBUS_NO_HOST &&
                         ev->reason <= RDCH_REASON_NO_SENSOR) ?
                        RDCH_STATE_FALLBACK : RDCH_STATE_SERVED);
    }
#endif
#ifdef PKG_HID
    vpicd_unmask(ps2_irqh);
    aux_enable_watch();
    irq_restore(f);
#else
    irq_restore(f);
    vpicd_unmask(ps2_irqh);
#endif
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2: %s%s on IRQ %d\n", id == 6 ? "touchpad on SMBus, " : id == 5 && !PS2_MOUSE_ONLY() ? "touchpad " : "",
            id >= 5 ? ps2tp_name() : id == 4 ? "IntelliMouse Explorer (wheel, 5 buttons)" :
            id == 3 ? "IntelliMouse (wheel)" : !stick ? "standard mouse" :
            ps2tp_noscroll ? "TrackPoint" : "TrackPoint (middle button scrolls)", irq));
    return 0;
}

/* Close admission before retiring the provider or touching the port.
   The VxD's deferred worker still owns release of its VTD period. */
wh_s32 wh_ps2_quiesce_route(wh_u32 port, wh_u8 route, wh_u8 reason)
{
    u32 flags;
    int active;
    (void)reason;
    if (port != PS2PAD_AUX_PORT) return WH_NO_TARGET;
    flags = irq_save();
    active = ps2_on && route == (ps2_id == 6 ? WH_PS2_ROUTE_SMBUS : 0);
    if (active) {
        ps2_on = 0;
        ps2_quiesced = 1;
    }
    irq_restore(flags);
    if (!active) return WH_NO_TARGET;
#ifdef PKG_HID
    ps2_aux_disarm();
#endif
    return WH_OK;
}

/* the mouse back in its power-on mode (3-byte packets) for the BIOS and DOS mouse drivers */
#ifdef PKG_HID
static void ps2_stop_hardware(void)
#else
void ps2_stop(void)
#endif
{
    u32 f;
    u8 ccb;
    int result;
#ifndef PKG_HID
    ps2_recover_irq = ps2_exhausted_irq = 0;
#endif
    (void)wh_ps2_quiesce_route(PS2PAD_AUX_PORT, ps2_id == 6 ? WH_PS2_ROUTE_SMBUS : 0, 0);
    if (!ps2_quiesced) {
#ifdef PKG_HID
        ps2_aux_disarm();
        vxd_release_aux_buttons();
#endif
        return;
    }
    if (ps2_quiesced == 1) {
        /* Provider and button retirement precede the retryable hardware step. */
        ps2_quiesced = 2;
#ifdef PKG_HID
#ifdef WIN9X
        hid_status_pad_stop(HID_PS2_DIAG);
#endif
        hid_diag_stop(HID_PS2_DIAG);
#endif
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ps2: stop (%lu packets, %lu bad bytes)\n", n_pkts, relative_mouse.rx.errors));
        if (ps2_id == 6) {
            smbtp_stop();
#ifndef PKG_HID
            vxd_ps2_mouse(0, 0, 0, 0, 0);
#endif
        }
        ps2tp_off();
#ifdef PKG_HID
        vxd_release_aux_buttons();
#endif
    }
    f = irq_save();
    wait_flags = f;
#ifdef PKG_HID
    if (hid_ps2_port_taken()) {
        ps2_quiesced = 0;
        irq_restore(f);
        return;
    }
#endif
    result = ps2_begin(&ccb);
    if (result == KBC_CCB_AMBIGUOUS) result = ps2_begin(&ccb);
#ifdef PKG_HID
    if (!result) {
        result = ps2_reset();
        if (!result) result = kbc_end_checked(ccb, 1);
        if (result) kbc_restore_ccb(ccb);
    }
    if (!result) ps2_quiesced = 0;
#else
    if (!result) {
#ifdef S4_STATIC
        s4_aux_reset(ps2_reset());
#else
        ps2_reset();
#endif
        kbc_end(ccb, 1);
    }
    ps2_quiesced = 0;
#endif
    irq_restore(f);
}

#ifdef PKG_HID
static int ps2_smbus_switch_due(int grant)
{
    return ps2_on && ((ps2_id == 6 && !smbtp_active()) ||
                      (grant && ps2_id == 5 && ps2_smbus_capable && !ps2_smbus_tried));
}
#endif

int ps2_relative_restart_due(void)
{
    u32 flags = irq_save();
    /* A FocalTech pad that reset itself stays silent until it is set up. */
    int due = ps2_on && (ps2_id == 5 ? relative_reprobe || Ps2ResetSeen(&native_watch, plat_ms()) :
        ps2_id < 5 &&
        (relative_reprobe || wh_ps2_mouse_tick(&relative_mouse.rx, plat_ms()) == WH_NOT_READY));

    if (due) relative_reprobe = 1;
    irq_restore(flags);
    return due;
}

#ifdef PKG_HID
/* Whether ps2_recover_smbus has something to do. */
int ps2_recover_due(int reprobe, int grant)
{
    return ps2_relative_restart_due() || ps2_smbus_switch_due(grant) ||
           (reprobe && grant && ps2_irqh && ps2_exhausted_irq) ||
           (ps2_recover_irq && plat_ms() - ps2_recover_ms >= PS2_RECOVER_INTERVAL);
}
#endif

/* Called in the VxD poll after validating PCI owners. If the old
   SMBus session is gone, program the pad again with the current grant,
   or fall back to PS/2. Keep the existing IRQ and INT 15h claim. */
void ps2_recover_smbus(int reprobe, int grant)
{
    int reload_relative = ps2_relative_restart_due();
    if (reprobe) ps2_smbus_tried = 0;
#ifdef PKG_HID
    if (!reload_relative && !ps2_recover_due(reprobe, grant)) return;

    /* CM can reenter while the probe reads DevLoader. Re-evaluate the
       route after it finishes, before stopping or restarting the port. */
    if (!hid_ps2_refresh()) return;
    if ((reload_relative && ps2_on && ps2_id < 6) || ps2_smbus_switch_due(grant)) {
#else
    if (reload_relative || (ps2_on && ((ps2_id == 6 && !smbtp_active()) ||
                   (grant && ps2_id == 5 && ps2_smbus_capable && !ps2_smbus_tried)))) {
#endif
        ps2_stop();
#ifdef PKG_HID
        if (hid_ps2_port_taken()) return;
#endif
        ps2_recover_irq = ps2_irqno;
        ps2_recover_left = PS2_RECOVER_ATTEMPTS;
    } else if (reprobe && grant && ps2_irqh && ps2_exhausted_irq) {
        ps2_recover_irq = ps2_exhausted_irq;
        ps2_exhausted_irq = 0;
        ps2_recover_left = PS2_RECOVER_ATTEMPTS;
    } else if (!ps2_recover_irq || plat_ms() - ps2_recover_ms < PS2_RECOVER_INTERVAL) {
        return;
    }

    /* KBC programming masks interrupts. Space failed attempts, then wait
       for a fresh SMBus grant or CONFIG_START. A normal stop cancels recovery. */
    ps2_recover_left--;
#ifdef PKG_HID
    if (ps2_quiesced) ps2_stop_hardware();
#endif
    if (ps2_start(ps2_recover_irq)) {
        ps2_recover_ms = plat_ms();
        if (!ps2_recover_left) {
            ps2_exhausted_irq = ps2_recover_irq;
            ps2_recover_irq = 0;
        }
    }
    ps2_smbus_tried = grant;
}

/* stop, give IRQ 12 back (the handle is cleared, a later ps2_start virtualizes afresh) and
   unhook INT 15h on VMM 4.0. Windows 3.x has no unhook, so the hook stays and chains while
   ps2_on is clear. This is the one adaptation of ps2.c: WINUSB kept the handle virtualized
   and the hook in place while stopped, which is safe only while the VxD stays loaded; a
   dynamic VxD that unloads must leave nothing behind. */
wh_s32 wh_ps2_release_aux(wh_u32 port, wh_u8 reason)
{
    u32 f;

    (void)reason;
    if (port != PS2PAD_AUX_PORT) return WH_IO;
#ifdef PKG_HID
    ps2_stop_hardware();
    ps2_recover_irq = ps2_exhausted_irq = 0;
    if (ps2_quiesced) return WH_PENDING;
#else
    ps2_stop();
#endif
    if (kbc_command_active()) {
        int pending;
        f = irq_save();
#ifdef PKG_HID
        pending = hid_ps2_port_taken() || kbc_retry_rollback();
#else
        pending = kbc_retry_rollback();
#endif
        irq_restore(f);
        if (pending) return WH_PENDING;
    }
    if (ps2_irqh) {
        f = irq_save();
        vpicd_force_default(ps2_irqh);
        ps2_irqh = 0;
        irq_restore(f);
    }
    ps2_unhook_bios();
    return int15_hooked ? WH_PENDING : WH_OK;
}

void ps2_release(void)
{
#ifdef PKG_HID
    wh_s32 result = wh_ps2_release_aux(PS2PAD_AUX_PORT, 0);
    u32 flags = irq_save();

    ps2_release_pending = result == WH_PENDING && (ps2_quiesced || kbc_command_active());
    if (ps2_release_pending) aux_arm_timer(AUX_WINDOW_MS);
    irq_restore(flags);
#else
    (void)wh_ps2_release_aux(PS2PAD_AUX_PORT, 0);
#endif
}

#ifdef PKG_HID
void ps2_stop(void)
{
    /* A foreign loader may already be using the port while we retire. */
    ps2_recover_irq = ps2_exhausted_irq = 0;
    if (hid_ps2_port_taken()) ps2_release();
    else ps2_stop_hardware();
}
#endif

#ifdef HID_LIVE
/* ps2_id: 5 a pad, below it the relative route, above it none. */
void ps2_live(struct rdch_live_row *row, int active, rdch_u32 now)
{
    if (ps2_id == 5) {
        ps2tp_live(row, active, now);
    } else if (ps2_id < 5) {
        rdch_live_fill(row, &rdch_live, &rel_live, now);
        row->hw_buttons = relative_mouse.buttons;
        row->flags |= RDCH_LV_S_HW_BUTTONS;
        if (stick_variant == TP_VARIANT_IBM) row->flags |= RDCH_LV_S_IBM_STICK;
    }
}

unsigned ps2_live_mouse(struct rdch_live_row *row, rdch_u32 now)
{
    if (!ps2_on || ps2_id >= 5 || stick) return 0;
    rdch_live_row(row, RDCH_LV_ID_MOUSE, 1, RDCH_LV_KIND_MOUSE, 1);
    rdch_live_fill(row, &rdch_live, &rel_live, now);
    row->hw_buttons = relative_mouse.buttons;
    row->flags |= RDCH_LV_S_HW_BUTTONS;
    return 1;
}
#endif
