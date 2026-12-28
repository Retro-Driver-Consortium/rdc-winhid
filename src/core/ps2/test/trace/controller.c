/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Included after the DOS/9x pad fixture to share its clock and trace sink. */
#include "vxd.h"
#include "alpspad_core.h"
#ifdef PKG_HID
#include "coexist.h"
#endif

static AlpsCore controller_pad;
static int controller_command, controller_ccb_reply, controller_key;
static int controller_reject_enable, controller_resend_disable;
static u8 controller_ccb;
static int controller_reply, controller_explorer, controller_ids;
#ifdef PS2_CONTROLLER_DECISIONS
static u8 controller_device_id, controller_trackpoint;
static int controller_irq_refused, controller_ambiguous, controller_bad_bat;
static int controller_syn, controller_guest_prefix;
/* D-PS-54 worker observations: F3 commands and their argument on the wire,
   2 ms poll timers admitted, relative reports delivered. */
static int controller_rate_next, controller_rates, controller_rate;
static int controller_poll_timers, controller_pointers, controller_pointer_dx;
static int controller_pointer_dy, controller_wheel, controller_level, controller_middles;
#endif

static u8 inb(u16 port)
{
    int value = -1;
    if (port == 0x64)
        return controller_key >= 0 || controller_ccb_reply ? 1 :
               controller_reply >= 0 || controller_pad.count ? 0x21 : 0;

    if (controller_key >= 0) {
        value = controller_key;
        controller_key = -1;
        trace_reply("port-keyboard", value, now_us);
    } else if (controller_ccb_reply) {
        controller_ccb_reply = 0;
        value = controller_ccb;
#ifdef PS2_CONTROLLER_DECISIONS
        if (controller_ambiguous) value ^= (--controller_ambiguous & 1) ? 0x20 : 0;
#endif
        trace_reply("port-ccb", value, now_us);
    } else {
        value = controller_reply;
        controller_reply = -1;
        if (value < 0) value = core_read(&controller_pad);
        trace_reply("port-aux", value, now_us);
    }
    CHECK(value >= 0, "unrequested controller data read");
    return (u8)value;
}

static void outb(u16 port, u8 value)
{
    const int purpose = controller_command;
    printf("port-write %02X %02X us=%u\n", port, value, now_us);
    if (port == 0x64) {
        controller_command = value;
        if (value == 0x20) controller_ccb_reply = 1;
        return;
    }
    controller_command = 0;
    if (purpose == 0x60)
        controller_ccb = value;
    else if (purpose == 0xD4) {
#ifdef PS2_CONTROLLER_DECISIONS
        if (controller_rate_next) {
            controller_rate = value;
            controller_rate_next = 0;
        } else if (value == 0xF3 && !controller_pad.arg) {
            controller_rates++;
            controller_rate_next = 1;
        }
#endif
        if (value == 0xF4 && controller_reject_enable) {
#ifdef PS2_CONTROLLER_DECISIONS
            controller_pad.enabled = 1;   /* Reporting changed before the ACK was lost. */
#endif
            controller_reply = 0xFC;
        } else if (value == 0xF5 && controller_resend_disable) {
            controller_resend_disable = 0;
            controller_reply = 0xFE;
        } else {
            int identify = value == 0xF2 && !controller_pad.arg;
#ifdef PS2_CONTROLLER_DECISIONS
            if (value == 0xFF && !controller_pad.arg) controller_device_id = 0;
#endif
#ifdef PS2_CONTROLLER_DECISIONS
            if (controller_syn) {
                int queries = guest_queries;

                dev_cmd(value);
                if (queries != guest_queries) core_put(&controller_pad, 0x80);
                while (op < on) core_put(&controller_pad, outq[op++]);
                while (guest_nread) core_put(&controller_pad, guest_bytes[sizeof(guest_bytes) - guest_nread--]);
                return;
            }
            if (value == 0xE1 && controller_trackpoint) {
                core_put(&controller_pad, 0xFA);
                core_put(&controller_pad, controller_trackpoint);
                core_put(&controller_pad, 0x42);
                return;
            }
#endif
            core_write(&controller_pad, value);
#ifdef PS2_CONTROLLER_DECISIONS
            if (value == 0xFF && controller_bad_bat)
                controller_pad.fifo[(controller_pad.head + 1) % sizeof(controller_pad.fifo)] = 0xFC;
#endif
            if (identify && controller_explorer) {
                CHECK(controller_pad.count == 2, "identify ACK and ID");
                controller_pad.fifo[(controller_pad.head + 1) % sizeof(controller_pad.fifo)] =
                    ++controller_ids == 1 ? 3 : 4;
#ifdef PS2_CONTROLLER_DECISIONS
                controller_device_id = controller_ids == 1 ? 3 : 4;
#endif
            }
        }
    } else CHECK(0, "unexpected controller write");
}

static void controller_keyboard(const u8 *data, int count)
{
    printf("keyboard count=%d", count);
    trace_bytes(data, (unsigned)count);
}

#include "kbc.c"
#define pkt relative_packet
#include "ps2.c"
#undef pkt

void __cdecl thk_int15(void) {}
static void thk_hwint(void) {}
u32 __cdecl vmm_hook_v86_int(u32 n, void *callback)
{
    printf("hook-v86 %u present=%d\n", n, callback != NULL);
    return 0;
}
u32 __cdecl vmm_unhook_v86_int(u32 n, void *callback)
{
    printf("unhook-v86 %u present=%d\n", n, callback != NULL);
    return 0;
}

static void vxd_ps2_mouse(int dx, int dy, int wheel, int pan, int buttons)
{
    TRACE_POINTER("vxd-pointer", dx, dy, wheel, pan, buttons);
#ifdef PS2_CONTROLLER_DECISIONS
    controller_pointers++;
    controller_pointer_dx = dx;
    controller_pointer_dy += dy;
    controller_wheel += wheel;
    if ((buttons & 4) && !(controller_level & 4)) controller_middles++;
    controller_level = buttons;
#endif
}
void vxd_ps2_mouse_abs(int x, int y, int wheel, int pan, int buttons)
{
    TRACE_POINTER("vxd-pointer-abs", x, y, wheel, pan, buttons);
}
static void vxd_input_init(void) { puts("input-init"); }
static void vxd_mouse_release(void) { puts("mouse-release"); }
static u32 vpicd_virtualize(struct vid *v)
{
    printf("irq-virtualize %u options=%u timeout=%u\n", v->irq, v->options, v->iret_timeout);
#ifdef PS2_CONTROLLER_DECISIONS
    if (controller_irq_refused) return 0;
#endif
    return 1;
}
static void vpicd_unmask(u32 irq) { printf("irq-unmask %u\n", irq); }
static void vpicd_phys_eoi(u32 irq) { printf("irq-eoi %u\n", irq); }
static void vpicd_force_default(u32 irq) { printf("irq-default %u\n", irq); }
static u32 vmm_version(void) { puts("vmm-version 0400"); return 0x400; }
static int smbtp_start(int kind, u8 addr, void (*out)(int, int, int, int, int))
{
    printf("smbus-start %d %02X sink=%d\n", kind, addr, out != NULL);
    return -1;
}
#ifdef PS2_CONTROLLER_DECISIONS
static int controller_smb_live, controller_smb_stops, controller_buttons;
#endif
static int smbtp_active(void) { puts("smbus-active 0"); return 0; }
static int smbtp_reached(void) { return 0; }
static void smbtp_stop(void)
{
#ifdef PS2_CONTROLLER_DECISIONS
    controller_smb_live = 0;
    controller_smb_stops++;
#endif
    puts("smbus-stop");
}

#ifdef PKG_HID
void thk_ps2_aux_timer(void) {}
void thk_ps2_aux_event(void) {}
u32 vtd_minimum(void) { puts("vtd-minimum 1"); return 1; }
int vtd_begin_period(u32 ms) { printf("vtd-begin %u\n", ms); return 1; }
void vtd_end_period(u32 ms) { printf("vtd-end %u\n", ms); }
u32 vtd_current_period(void) { puts("vtd-period 1"); return 1; }
static u32 vmm_set_timeout(u32 ms, void *callback, u32 ref)
{
    printf("timer-set %u callback=%d ref=%u\n", ms, callback != NULL, ref);
#ifdef PS2_CONTROLLER_DECISIONS
    if (ms == AUX_POLL_MS) controller_poll_timers++;
#endif
    return 1;
}
static void vmm_cancel_timeout(u32 timer) { printf("timer-cancel %u\n", timer); }
static u32 vmm_sys_vm(void) { puts("system-vm 1"); return 1; }
static u32 vmm_priority_event(u32 priority, u32 vm, u32 flags, u32 timeout,
                              void *callback, u32 ref)
{
    printf("priority-event %u %u %u %u callback=%d ref=%u\n",
           priority, vm, flags, timeout, callback != NULL, ref);
    return 1;
}

int hid_coexist_allowed(enum hid_function fn) { printf("coexist %d 1\n", fn); return 1; }
int hid_ps2_refresh(void)
{
    CHECK(0, "unexpected refresh from the controller scenarios");
    return 0;
}
int hid_ps2_port_taken(void) { puts("foreign-owner 0"); return 0; }
void vxd_release_aux_buttons(void)
{
#ifdef PS2_CONTROLLER_DECISIONS
    controller_buttons = 0;
#endif
    puts("release-aux-buttons");
}
void hid_diag_aux_polling(void) { puts("diag-aux-polling"); }
void hid_diag_aux_proven(void) { puts("diag-aux-proven"); }
void hid_diag_aux_lost_edge(void) { puts("diag-aux-lost-edge"); }
void hid_diag_begin(unsigned fn, unsigned irq)
{
    printf("diag-begin %u %u\n", fn, irq);
    memset(&evidence, 0, sizeof(evidence));
}
void hid_diag_controller(unsigned fn, unsigned reg, u32 val)
{
    printf("diag-controller %u %u %u\n", fn, reg, val);
}
void hid_diag_publish(unsigned fn, unsigned state) { printf("diag-publish %u %u\n", fn, state); }
void hid_diag_stop(unsigned fn) { printf("diag-stop %u\n", fn); }
#endif

static void controller_case(int reject_enable, int explorer)
{
    int result;
    core_init(&controller_pad, core_model(0x6303C8), 1);
    controller_ccb = 0x23;
    controller_ccb_reply = 0;
    controller_command = 0;
    controller_key = 0x9D;
    controller_reply = -1;
    controller_reject_enable = reject_enable;
    controller_explorer = explorer;
    controller_ids = 0;
    cb->opts2 = explorer ? OPT2_NOTP : 0;
    controller_resend_disable = !reject_enable;
    kbc_kbd_sink = controller_keyboard;
    now_us = 1000000;
    puts("start irq=12");
    result = ps2_start(12);
    printf("start-result %d id=%u ccb=%02X\n", result, ps2_id, controller_ccb);
    CHECK(result == (reject_enable ? -1 : 0), "controller start");
    if (explorer) {
        static const u8 packets[][4] = {
            { 0x09, 0x05, 0x03, 0x31 }, /* buttons four and five, wheel */
            { 0x08, 0x00, 0x00, 0x42 }, /* pan with no extra-button bits */
            { 0x08, 0x00, 0x00, 0x82 }, /* extended vertical wheel */
            { 0x49, 0x55, 0x05, 0x00 }, /* overflow */
        };
        unsigned i, j;
        CHECK(ps2_id == 4, "Explorer protocol selected");
        for (i = 0; i < ARRAY_SIZE(packets); i++) {
            for (j = 0; j < ARRAY_SIZE(packets[i]); j++) core_put(&controller_pad, packets[i][j]);
            printf("irq-result %u\n", ps2_hwint(ps2_irqh));
        }
        core_put(&controller_pad, 0x08);
        printf("irq-result %u\n", ps2_hwint(ps2_irqh));
        run(41);
        for (j = 0; j < 4; j++) core_put(&controller_pad, packets[0][j]);
        printf("irq-result %u\n", ps2_hwint(ps2_irqh));
    } else if (!reject_enable) {
        core_touch(&controller_pad, 400, 300, 60, 1, 0);
        core_sample(&controller_pad);
        while (controller_pad.count) {
            int consumed = (int)ps2_hwint(ps2_irqh);
            printf("irq-result %d\n", consumed);
            CHECK(controller_pad.count == 0, "IRQ drained model packet");
            if (controller_pad.count) break;
        }
        run(25);
    }
    puts("release");
    ps2_release();
    printf("released held=%d ccb=%02X absolute=%d enabled=%d\n",
           ps2_held(), controller_ccb, controller_pad.absolute, controller_pad.enabled);
    CHECK(!ps2_held() && !controller_pad.absolute && !controller_pad.enabled,
          "controller teardown");
}

#ifdef PS2_CONTROLLER_DECISIONS
static void controller_stray_guest(u8 byte)
{
    if (byte == 0x80) controller_guest_prefix++;
}

static void controller_syn_guest(void)
{
    u8 ccb;

    core_init(&controller_pad, core_model(0x33020A), 1);
    model = controller_syn = 1;
    controller_ccb = 0x23;
    controller_key = controller_reply = -1;
    guest_model = 3;
    argfor = guest_queries = controller_guest_prefix = 0;
    kbc_stray = controller_stray_guest;
    CHECK(!kbc_begin(&ccb) && ps2tp_prepare(&kbc_io) && ps2tp_probe(&kbc_io, plat_mouse) &&
          ps2tp_enable() && guest_queries == 1 && controller_guest_prefix == 1 &&
          strstr(pad_state.Info, "ELAN, firmware 42") && !deferred.count && !controller_pad.count,
          "D-PS-48 controller ACK can split an ordinary report before wrapped identity");
    kbc_stray = NULL;
    guest_model = controller_syn = 0;
    kbc_restore_ccb(ccb);
    ps2tp_off();
}

/* An Explorer mouse whose IRQ never arrives: the watchdog worker decides
   between releasing the port and polling it at 40 Hz. */
static void controller_poll_worker(void)
{
    static const u8 report[4] = {0x08, 0x05, 0x00, 0x00};
    unsigned i;

    core_init(&controller_pad, core_model(0x33020A), 1);
    controller_ccb = 0x23;
    controller_key = controller_reply = -1;
    controller_explorer = 1;
    controller_reject_enable = controller_ids = 0;
    cb->opts2 = OPT2_NOTP;
    now_us = 1000000;
    CHECK(ps2_start(12) == 0 && ps2_id == 4 && aux_watch,
          "D-PS-54 worker fixture starts an Explorer mouse under the watchdog");

    ps2_set_poll(0);
    aux_fault = 1;
    controller_rates = controller_poll_timers = 0;
    ps2_aux_event();
    CHECK(!controller_rates && !controller_poll_timers && !aux_polled && !aux_watch,
          "D-PS-54 disabled polling releases the port without a rate command or poll timer");

    ps2_set_poll(1);
    aux_watch = aux_fault = 1;
    ps2_aux_event();
    CHECK(controller_rates == 1 && controller_rate == 40 && controller_poll_timers == 1 &&
          aux_polled && aux_poll_period == AUX_POLL_MS,
          "D-PS-54 enabled polling programs 40 Hz and admits the 2 ms poll timer");
    controller_pointers = 0;
    for (i = 0; i < sizeof(report); i++) ps2_byte(report[i]);
    CHECK(ps2_id == 4 && controller_device_id == 4 && controller_pointers == 1 &&
          controller_pointer_dx == 5,
          "D-PS-54 the negotiated four-byte format survives the rate change");
    ps2_set_poll(0);
    ps2_aux_disarm();
    ps2_release();
    cb->opts2 = 0;
    controller_explorer = 0;
}

static void controller_stick(int dy, int buttons)
{
    ps2_byte((u8)(0x08 | buttons | (dy > 0 ? 0x20 : 0)));
    ps2_byte(0);
    ps2_byte((u8)-dy);
}

static void controller_stick_reset(void)
{
    controller_pointers = controller_pointer_dy = controller_wheel = 0;
    controller_level = controller_middles = 0;
}

/* The lone stick's middle button (ps2.c): it scrolls, or with /NOSTICKSCROLL
   it is held and dragged like any button. */
static void controller_stick_middle(void)
{
    controller_stick_reset();
    controller_stick(8, 4);
    controller_stick(8, 4);
    CHECK(controller_wheel == -2 && !controller_pointer_dy && !controller_middles, "stick middle scrolls");
    controller_stick(0, 0);
    CHECK(!controller_middles, "stick middle after scrolling is no click");
    controller_stick(0, 4);
    CHECK(!controller_middles, "stick middle waits for its release");
    controller_stick(0, 0);
    CHECK(controller_middles == 1 && !controller_level, "still stick middle is one click");
    ps2tp_noscroll = 1;
    controller_stick_reset();
    controller_stick(0, 4);
    CHECK(controller_level == 4 && controller_middles == 1, "no stick scroll: middle goes down at once");
    controller_stick(8, 4);
    CHECK(controller_pointer_dy == 8 && !controller_wheel && controller_level == 4, "no stick scroll: middle drags");
    controller_stick(0, 0);
    CHECK(!controller_level && controller_middles == 1, "no stick scroll: middle is released");
    ps2tp_noscroll = 0;
}

static void controller_decisions(void)
{
    wh_u16 period = 0;
    wh_u8 rate = 0;

    controller_syn_guest();
    controller_irq_refused = 1;
    CHECK(wh_ps2_claim_aux(WH_PS2_AUX_PORT, 12) == WH_IO && !int15_hooked && !ps2_irqh,
          "D-PS-55 failed IRQ claim releases its new BIOS hook");
    controller_irq_refused = 0;
    ps2_on = 1;
    ps2_set_poll(0);
    CHECK(wh_ps2_poll_rate(WH_PS2_AUX_PORT, ps2_id, &period, &rate) == WH_DENIED && !period && !rate,
          "D-PS-54 polling policy prevents programming the rate");
    ps2_on = 0;
    controller_poll_worker();
    core_init(&controller_pad, core_model(0x33020A), 1);
    controller_ccb = 0x23;
    controller_key = -1;
    controller_reply = -1;
    controller_explorer = controller_reject_enable = 1;
    now_us = 1000000;
    CHECK(ps2_start(12) == -1 && controller_ids >= 2,
          "D-PS-48 F4 failed after Explorer negotiation");
    CHECK(controller_device_id == 0 && !controller_pad.enabled && controller_ccb == 0x23,
          "D-PS-48 rollback restores default framing and stops reporting");
    CHECK(wh_ps2_release_aux(WH_PS2_AUX_PORT + 1, 0) == WH_IO && ps2_held(),
          "D-PS-49 foreign release leaves the AUX claim intact");
    ps2_release();

    core_init(&controller_pad, core_model(0x33020A), 1);
    controller_explorer = controller_reject_enable = 0;
    controller_trackpoint = TP_VARIANT_ELAN;
    CHECK(ps2_start(12) == 0 && ps2_id == 0 && stick,
          "D-PS-44 direct relative setup recognizes a non-IBM TrackPoint");
    controller_stick_middle();
    controller_trackpoint = 0;
    now_us += 301000;
    ps2_byte(0xAA);
    ps2_byte(0);
    now_us += 41000;
    ps2_byte(0x08);
    CHECK(ps2_relative_restart_due(), "D-PS-45 relative BAT makes the host restart due");
    ps2_release();

    CHECK(wh_ps2_claim_aux(WH_PS2_AUX_PORT, 12) == WH_OK, "D-PS-49 claim fixture AUX");
    ps2_id = 6;
    ps2_on = controller_smb_live = controller_buttons = 1;
    controller_smb_stops = 0;
    controller_pad.enabled = 1;
    CHECK(wh_ps2_quiesce_route(WH_PS2_AUX_PORT, WH_PS2_ROUTE_SMBUS, 0) == WH_OK && !ps2_on,
          "D-PS-49 quiesce closes SMBus route admission");
    controller_ambiguous = 4;
    CHECK(wh_ps2_release_aux(WH_PS2_AUX_PORT, 0) == WH_PENDING && ps2_held() &&
          int15_hooked && ps2_quiesced && controller_pad.enabled,
          "D-PS-55 ambiguous CCB leaves the release pending");
    {
        struct crs bios = {0};
        u32 irq = ps2_irqh;

        bios.eax = 0xC201;
        CHECK(!ps2_hwint(irq), "D-PS-55 pending hand-back owns the IRQ");
        CHECK(!vxd_int15(0, &bios) && (bios.ebx & 0xFFFF) == 0xAA &&
              controller_pad.enabled, "D-PS-55 pending hand-back answers BIOS without reprogramming");
    }
    controller_bad_bat = 1;
    CHECK(wh_ps2_release_aux(WH_PS2_AUX_PORT, 0) == WH_PENDING && ps2_held() &&
          int15_hooked && ps2_quiesced,
          "D-PS-55 failed BAT leaves the release pending");
    controller_bad_bat = 0;
    CHECK(wh_ps2_release_aux(WH_PS2_AUX_PORT, 0) == WH_OK && !ps2_held() &&
          !controller_smb_live && controller_smb_stops == 1 &&
          !controller_buttons && !controller_pad.enabled,
          "D-PS-49 release retires the quiesced SMBus provider and held buttons");
    {
        struct crs bios = {0};

        bios.eax = 0xC201;
        CHECK(ps2_hwint(12) && vxd_int15(0, &bios),
              "D-PS-55 retired AUX route chains IRQ and BIOS");
    }
}
#endif

static void controller_scenarios(void)
{
    puts("@@ controller-alps");
    controller_case(0, 0);
    puts("@@ controller-enable-failure");
    controller_case(1, 0);
    puts("@@ controller-explorer");
    controller_case(0, 1);
}
