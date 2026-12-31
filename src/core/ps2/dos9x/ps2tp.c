/* ps2tp.c - touchpads on the PS/2 auxiliary port (PNP0F13 / SYN.... / ELAN....): the pads of the
   build's family mask are switched from their mouse emulation to their native protocols, and their
   fingers go to the gesture engine of ptp.c (pointer, two-finger scrolling, taps, clickpad
   buttons). The port itself belongs to the platform (the VxD's ps2.c in Windows 3.x enhanced
   mode and 95/98/ME, platdos.c in DOS and the other Windows modes): it sends the commands
   through struct ps2io while the aux interrupt is off and hands every aux byte to
   ps2tp_byte() afterwards.
     Synaptics (synaptics.c of Linux): identify (E8 00 x4, E9: 47h), queries as "sliced"
     commands (E6, E8 x4, E9), absolute mode with W (mode byte as sliced command, F3 14h),
     advanced gesture mode for the second finger, clickpads, pass-through (TrackPoint) packets.
     The older absolute format has one finger and no W mode.
     ELAN (elantech.c): E6 x3 E9 = 3Ch 03h C8h/00h, firmware version, hardware versions 1, 2, 3
     and 4 (register writes as sliced or F8 custom commands), multi-finger head / motion / status
     packets of version 4, the TrackPoint packets of versions 3 and 4.
     ALPS v1 to v8 (alps.c of Linux): E6/E7/EC reports, model-specific absolute packets,
     edge scrolling of one-finger pads and DualPoint stick packets.
     FocalTech (by PnP id), Lifebook touch screens (by system identity), Cypress, Sentelic and, when
     a setting names it, BYD: record 0027.
   A pad the mask leaves out stays in its mouse emulation. A pad that also
   speaks SMBus (Synaptics InterTouch, ELAN with host notify) may be taken over by smbtp.c. */
#include "usb.h"
#include "hidtrace.h"
#include "ps2priv.h"
#include "mouse.h"
#include "tpoint.h"
#include "ptpcfg.h"
#ifdef HID_LIVE
#include "vxdlive.h"
static struct rdch_live_data stick_live;
static u8 stick_variant;
#endif
#ifdef PKG_HID
#include "vxddiag.h"
#include "ps2aux.h"
#endif

void ptp_cancel_tap(struct ptp *p);

void ptp_set_sink(struct ptp *p, void (*out)(void *, int, int, int, int, int, int), void *ctx);

#define T_NONE      0
#define T_SYN       1
#define T_ELAN      2
#define T_ALPS      3

static BOOLEAN wire_send(void *ctx, UCHAR byte);
static int wire_read(void *ctx, ULONG ms);
static PS2PAD_IO wire = { NULL, wire_send, wire_read };
static struct ptp *pad;
static void (*sink)(int dx, int dy, int dz, int dw, int buttons);
static void (*abs_sink)(int x, int y, int dz, int dw, int buttons);
static PS2PAD pad_state;
static int padbtn, stickbtn;
#ifdef RDCH_DOS_RESIDENT
static int relative_buttons_pending;
/* Deferred bytes were dropped: a stick button's release may be among them,
   and the next whole report of the pad tells. */
static u8 doubt_buttons;

static void seed_pad_buttons(unsigned buttons)
{
    extern void ptp_seed_buttons(struct ptp *p, int buttons);

    padbtn = pad_state.PadButtons = (u8)buttons;
    ptp_seed_buttons(pad_state.DosEngine, buttons);
}
#endif
static u32 n_pkt, n_bad;
/* RDCHID.386 and RDCHID.VXD keep a Synaptics packet that pauses (ps2tp_byte_at).
   The first pads have no stick behind them and packets of another form. */
#if defined(S4_STATIC) || (defined(PKG_HID) && defined(WIN9X))
#define PACKET_PAUSE_MS 500
#if PS2_FAM_SYN_OLD
#define PACKET_CAN_PAUSE (pad_state.Proto == T_SYN && pad_state.Ver != PS2_SYN_OLDABS)
#else
#define PACKET_CAN_PAUSE (pad_state.Proto == T_SYN)
#endif
static u32 last_byte_ms;
/* The decoder drops a packet that pauses for more than 40 ms. Bytes can be read
   late, and the clock of Windows 3.x can go on by a whole timer tick at once. A
   stick states the release of its button once, so keep the packet for less than
   PACKET_PAUSE_MS. A byte that looks like the first of a packet is taken for one
   after more than 40 ms: the old packet may have lost its end. */
#define PACKET_KEPT(b, at) \
    (PACKET_CAN_PAUSE && pad_state.Count && (at) - last_byte_ms < PACKET_PAUSE_MS && \
     ((at) - last_byte_ms <= 40 || ((b) & 0xC8) != 0x80))
#endif
#ifdef S4_STATIC
static u8 self_reset;               /* 1: the pad said AA, 2: AA 00. Until the set-up runs. */
#endif
static s32 xmin, xmax, ymin, ymax;
static char name[48];

static u8 relative_ready;
#ifdef RDCH_DOS_RESIDENT
/* Room for a held report and whole raw queues (63 bytes) before the next poll. */
#define PS2_DEFERRED_BYTES 124
#else
#define PS2_DEFERRED_BYTES 16
#endif
static struct {
    ULONG time[PS2_DEFERRED_BYTES];
    UCHAR byte[PS2_DEFERRED_BYTES];
    unsigned count;
    wh_u16 lost;
} deferred;
#ifdef PKG_HID
/* D-PS-16: keep PKG_HID edge policy here until the S2 engine merge. */
#define WH_PROFILE_D_PS_16 1
static u8 syn_onefinger, syn_edge, syn_down;
static s32 syn_edge_pos, syn_edge_rem;
#endif
static int stick_scroll, stick_moved, stick_mid;
static struct ptp_cfg edge_cfg;     /* the settings an edge's finger began with */
u8 ps2tp_noscroll;                  /* /NOSTICKSCROLL (hostopt.c) or StickMiddleScroll 0 */
u8 ps2tp_noscroll_next;             /* changed (record 0048): 1 it scrolls, 2 it does not */
u8 ps2tp_noask;                     /* StickResetCheck 0 (smbtp.c) */
TP_SETTINGS ps2tp_stick_cfg;        /* a stick's settings; none present: its own values */
#ifdef RDCH_DOS_RESIDENT
static u8 lone_stick;               /* a TrackPoint with no pad on the port */
static WH_PS2_MOUSE_RX lone_rx;
static u8 lone_reset;               /* it announced a reset of its own: reporting is off */
#define LONE_RESET_ERRORS 12        /* what rdchdos.c takes for a lost protocol */
#endif
/* Keep the v2 right-edge engine policy until S2 (D-PS-30). */
#define WH_PROFILE_D_PS_30_V2_EDGE 1
static u8 alps_touch, alps_edge;
static int alps_extra, alps_edge_y, alps_edge_rem;
static ULONG alps_probe_e7, alps_probe_ec;

#ifdef PKG_HID
static void ps2_pad_evidence(unsigned protocol, u32 fw1, u32 fw2, u32 fw3, u32 fw4)
{
    struct rdch_evidence *ev = hid_diag_probe(HID_PS2_DIAG);
    ev->protocol = protocol;
    ev->fw1 = fw1;
    ev->fw2 = fw2;
    ev->fw3 = fw3;
    ev->fw4 = fw4;
    strlcpy(ev->model, name, sizeof(ev->model));
}

static void ps2_pad_range(s32 xres, s32 yres, u32 caps, unsigned contacts, unsigned buttons)
{
    struct rdch_evidence *ev = hid_diag_probe(HID_PS2_DIAG);
    ev->caps = caps;
    ev->contacts = contacts;
    ev->buttons = buttons;
    ev->x_min = xmin;
    ev->y_min = ymin;
    ev->x_max = xmax;
    ev->y_max = ymax;
    ev->x_res = xres;
    ev->y_res = yres;
    ev->width = xres ? (xmax - xmin) * 10 / xres : 0;
    ev->height = yres ? (ymax - ymin) * 10 / yres : 0;
    if (!xres || !yres) ev->caps |= RDCH_CAP_ASSUMED_SIZE;
}

static void ps2_pad_no_memory(void)
{
    hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_NO_MEMORY,
                    0, 0, 0, RDCH_RF_F_FALLBACK, 0, 0);
}
#endif

/* ---------------------------------------------------------------- port helpers */

static BOOLEAN wire_send(void *ctx, UCHAR byte)
{
    const struct ps2io *port = ctx;
    return (BOOLEAN)(port->cmd(byte) == 0);
}

static int wire_read(void *ctx, ULONG ms)
{
    const struct ps2io *port = ctx;
    return port->read(ms);
}

wh_s32 wh_ps2_send_once(const PS2PAD_IO *transaction, wh_u8 byte)
{
    const struct ps2io *port = transaction->Ctx;

    return port->once(byte) == 0 ? WH_OK : WH_NACK;
}

static void bind_io(const struct ps2io *port)
{
    wire.Ctx = (void *)port;
}

ULONG Ps2DosTimeMs(void)
{
    return plat_ms();
}

void Ps2DosSynQuery(UCHAR query, const UCHAR *reply)
{
#ifdef PKG_HID
    hid_diag_query(HID_PS2_DIAG, 1, query, reply, 3);
#else
    (void)query;
    (void)reply;
#endif
}

ULONG Ps2ProbeTimeMs(void)
{
    return OsTimeMs();
}

wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    if (host != PS2PAD_AUX_PORT) return WH_INVALID;
    plat_udelay(us);
    return WH_OK;
}

void Ps2DosQuery(UCHAR op, UCHAR query, const UCHAR *reply)
{
#ifdef PKG_HID
    hid_diag_query(HID_PS2_DIAG, op, query, reply, 3);
#else
    (void)op;
    (void)query;
    (void)reply;
#endif
}

void Ps2DosReport(const UCHAR *bytes, unsigned count)
{
#ifdef PKG_HID
    hid_diag_report(HID_PS2_DIAG, bytes, count);
#else
    (void)bytes;
    (void)count;
#endif
}

/* ---------------------------------------------------------------- output */

/* pad and stick buttons are kept apart: a report of one does not release the other's */
static void pad_out(int dx, int dy, int dz, int dw, int b)
{
    padbtn = b;
    sink(dx, dy, dz, dw, padbtn | stickbtn);
}

static void alps_pad_out(int dx, int dy, int dz, int dw, int b)
{
    pad_out(dx, dy, dz, dw, b | alps_extra);
}

/* Keep the DOS/9x pad stick's any-motion cancellation and 8-count
   vertical scroll until S2. The direct VxD stick has its own route. */
#define WH_PROFILE_D_PS_40_STICK_MIDDLE 1
/* Changed only while the middle button is up. */
int ps2tp_no_scroll(int middle)
{
    if (ps2tp_noscroll_next && !middle) {
        ps2tp_noscroll = (u8)(ps2tp_noscroll_next - 1);
        ps2tp_noscroll_next = 0;
    }
    return ps2tp_noscroll;
}

int ps2tp_scroll_waits(void)
{
    return ps2tp_noscroll_next &&
           (stick_mid || (stickbtn & 4) ||
            (pad && pad_state.Stick && pad_state.Proto == T_ALPS && pad_state.Ver == 2 && (ptp_physical_buttons(pad) & 4)));
}

/* A finger scrolls at the edge with the settings it began with. */
int ps2tp_edge_held(void)
{
#ifdef PKG_HID
    return syn_edge || alps_edge;
#else
    return 0;
#endif
}

static void stick_out(int dx, int dy, int b)
{
    int dz = 0;
#ifdef HID_LIVE
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, &stick_live, plat_ms(), (rdch_u32)(b & 7), dx, dy, 0, 0);
#endif
#ifdef RDCH_DOS_RESIDENT
    doubt_buttons = 0;                  /* the stick's own buttons */
#endif
#if defined(PKG_HID) && defined(WIN9X)
    hid_status_stick_activity(HID_PS2_DIAG);
#endif
#ifdef RDCH_DOS_RESIDENT
    if (relative_buttons_pending) {
        relative_buttons_pending = 0;
        seed_pad_buttons(0);
    }
#endif
    if (pad_state.Proto == T_ALPS && pad_state.Ver == 2 && (ptp_physical_buttons(pad) & 4)) {
        /* Middle went down in a pad frame; keep it a regular button. */
        ptp_relative(pad, b, dx, dy, 0);
        return;
    }
    if (ps2tp_no_scroll(stick_mid || (stickbtn & 4))) {
        if (pad_state.Proto == T_ALPS && pad_state.Ver == 2) {
            ptp_relative(pad, b & 7, dx, dy, 0);
        } else {
            stickbtn = b & 7;
            sink(dx, dy, 0, 0, padbtn | stickbtn);
        }
        return;
    }
    if (WH_PROFILE_D_PS_40_STICK_MIDDLE && (b & 4)) {
        if (!stick_mid) {
            stick_mid = 1;
            stick_moved = 0;
            stick_scroll = 0;
        }
        if (dx || dy) stick_moved = 1;
        stick_scroll += dy;
        dz = stick_scroll / 8;
        stick_scroll -= dz * 8;
        dx = dy = 0;
    } else if (stick_mid) {
        stick_mid = 0;
        if (!stick_moved) {
            if (pad_state.Proto == T_ALPS && pad_state.Ver == 2) ptp_relative(pad, b | 4, 0, 0, 0);
            else sink(0, 0, 0, 0, padbtn | (b & 3) | 4);   /* still: a middle click */
        }
    }
    if (pad_state.Proto == T_ALPS && pad_state.Ver == 2) {
        /* ALPS v2 shares these buttons across absolute and relative packets. */
        ptp_relative(pad, b & (WH_PROFILE_D_PS_40_STICK_MIDDLE ? 3 : 7), dx, dy, -dz);
    } else {
        stickbtn = b & (WH_PROFILE_D_PS_40_STICK_MIDDLE ? 3 : 7);
        sink(dx, dy, -dz, 0, padbtn | stickbtn);
    }
}

/* ---------------------------------------------------------------- Synaptics */

#ifdef PKG_HID
static void syn_pad_out(int dx, int dy, int dz, int dw, int buttons)
{
    /* A drag takes over even on the packet that presses the button. */
    if (buttons) syn_edge = 0;
    if (syn_edge) {
        dx = dy = 0;
        if (!dz && !dw && buttons == padbtn) return;
    }
    pad_out(dx, dy, dz, dw, buttons);
}

/* Match the NT PS/2 pad's automatic edge zones and latch the edge at touch-down. */
static void syn_edge_scroll(int n, int was_touching, int dragging, s32 x, s32 y, int *dz, int *dw)
{
    s32 pos, step;
    int detents;

    if (n != 1 || dragging) {
        syn_edge = 0;
        return;
    }
    if (!was_touching) {
        edge_cfg = ptp_cfg;
        if (x >= xmax - (xmax - xmin) * 8 / 100) syn_edge = 1;
        else if (!pad_state.ClickPad && y <= ymin + (ymax - ymin) * 10 / 100) syn_edge = 2;
        syn_edge_pos = syn_edge == 1 ? y : x;
        syn_edge_rem = 0;
        return;
    }
    if (!syn_edge) return;
    pos = syn_edge == 1 ? y : x;
    /* travel counted in hundredths of the scroll speed: exactly in proportion to it */
    step = (ymax - ymin) / 24;
    if (step < 1) step = 1;
    step *= 100;
    syn_edge_rem += (pos - syn_edge_pos) * (s32)edge_cfg.scroll_speed;
    syn_edge_pos = pos;
    detents = (int)(syn_edge_rem / step);
    syn_edge_rem %= step;
    if (edge_cfg.scroll != 2) detents = -detents;    /* as the NT engine's edge */
    if (syn_edge == 1) *dz = detents;       /* raw Y grows upwards */
    else *dw = detents;
}
#endif

void Ps2DosSynIdentify(ULONG ident)
{
#ifdef PKG_HID
    strlcpy(name, "Synaptics", sizeof(name));
    ps2_pad_evidence(RDCH_PROTOCOL_SYNAPTICS, ident, 0, 0, 0);
#else
    (void)ident;
#endif
}

void Ps2DosSynEvidence(PS2PAD *p)
{
    ksnprintf(name, sizeof(name), "Synaptics %u.%u", (unsigned)(p->Ident & 15),
              (unsigned)(p->Ident >> 16));
    Ps2PadName(p, name);
#ifdef PKG_HID
    ps2_pad_evidence(RDCH_PROTOCOL_SYNAPTICS, p->Ident, p->Caps, 0, p->Model);
#endif
}

void Ps2DosSynRefused(const PS2PAD *p)
{
    (void)p;
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: %s touchpad (model %06lx): old absolute format, left in mouse mode\n",
            name, (u32)p->Model));
}

void Ps2DosSynRange(const PS2PAD *p)
{
    xmin = p->MinX; xmax = p->MaxX; ymin = p->MinY; ymax = p->MaxY;
#ifdef PKG_HID
    ps2_pad_evidence(RDCH_PROTOCOL_SYNAPTICS, p->Ident, p->Caps, p->Ext0C, p->Model);
    ps2_pad_range(p->XRes, p->YRes, (p->ClickPad ? RDCH_CAP_CLICKPAD : RDCH_CAP_SEPARATE_BUTTONS) |
                  ((p->Caps & 0x40000UL) ? RDCH_CAP_MIDDLE_BUTTON : 0) |
                  (p->Agm ? RDCH_CAP_MULTITOUCH : 0) |
                  ((p->Caps & 0x80) ? RDCH_CAP_STICK_PASSTHROUGH : 0) |
                  RDCH_CAP_PRESSURE, p->Agm ? 2 : 1, (p->Caps & 0x40000UL) ? 3 : 2);
#endif
}

void Ps2DosSynMode(UCHAR mode)
{
#ifdef PKG_HID
    hid_diag_query(HID_PS2_DIAG, 5, 0x14, &mode, 1);
#else
    (void)mode;
#endif
}

static void dos_pointer(void *ctx, UCHAR buttons, LONG dx, LONG dy, SHORT wheel, SHORT pan)
{
    const PS2PAD *p = ctx;

    if (p->Proto == PS2PAD_ALPS) {
        alps_pad_out(dx, dy, wheel, pan, buttons);
        return;
    }
#ifdef PKG_HID
    if (p->Proto == PS2PAD_SYNAPTICS) {
        syn_pad_out(dx, dy, wheel, pan, buttons);
        return;
    }
#endif
    pad_out(dx, dy, wheel, pan, buttons);
}

static void engine_pointer(void *ctx, int absolute, int dx, int dy, int dz, int dw, int buttons)
{
    PS2PAD *p = ctx;

    (void)absolute;
    p->PadButtons = (UCHAR)buttons;
    wh_emit_pointer(p, dx, dy, dz, dw, (UCHAR)(buttons | p->StickButtons));
}

void Ps2DosReleaseEngine(PS2PAD *p)
{
    if (p->DosEngine) ptp_free(p->DosEngine);
    p->DosEngine = NULL;
    if (p == &pad_state) pad = NULL;
}

void Ps2DosElanIdentify(PS2PAD *p)
{
    ksnprintf(name, sizeof(name), "ELAN v%u (firmware %06lx)", p->Ver, (u32)p->Fw);
    Ps2PadName(p, name);
#ifdef PKG_HID
    ps2_pad_evidence(RDCH_PROTOCOL_ELAN, p->Fw, p->Ver, 0, 0);
#endif
    /* v1 is native where its family is built in */
    if (!p->Ver || (p->Ver == 1 && !PS2_FAM_ELAN_V1))
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: %s touchpad: left in mouse mode\n", name));
}

void Ps2DosAlpsIdentify(UCHAR ver, const UCHAR *e6, const UCHAR *e7, const UCHAR *ec)
{
    alps_probe_e7 = Ps2Be3(e7);
    alps_probe_ec = Ps2Be3(ec);
#ifdef PKG_HID
    strlcpy(name, pad_state.Name, sizeof(name));
    hid_diag_query(HID_PS2_DIAG, 4, 0xE6, e6, 3);
    hid_diag_query(HID_PS2_DIAG, 4, 0xE7, e7, 3);
    hid_diag_query(HID_PS2_DIAG, 4, 0xEC, ec, 3);
    ps2_pad_evidence(RDCH_PROTOCOL_ALPS, alps_probe_e7, alps_probe_ec, ver, 0);
#else
    (void)ver;
    (void)e6;
#endif
}

/* S2 will give both engines the same physical-geometry interface. */
#define WH_PROFILE_D_PS_22_ELAN_ENGINE_SIZE 1
wh_s32 wh_ps2_bind_engine(PS2PAD *p, wh_u32 flags)
{
    BOOLEAN use_size = (BOOLEAN)(p->Proto != PS2PAD_ELANTECH || WH_PROFILE_D_PS_22_ELAN_ENGINE_SIZE);
    u32 xum = use_size && p->XRes ? (u32)((p->MaxX - p->MinX) * 1000L / p->XRes) : 0;
    u32 yum = use_size && p->YRes ? (u32)((p->MaxY - p->MinY) * 1000L / p->YRes) : 0;

    if (p != &pad_state) {
        p->DosEngine = ptp_new_abs(p->MinX, p->MaxX, p->MinY, p->MaxY, xum, yum, NULL);
        if (!p->DosEngine) return WH_NO_MEMORY;
        ptp_set_sink(p->DosEngine, engine_pointer, p);
        ptp_set_buttons(p->DosEngine, !(flags & PTP_PAD_CLICKPAD));
        return WH_OK;
    }
    xmin = p->MinX; xmax = p->MaxX; ymin = p->MinY; ymax = p->MaxY;
#ifdef PKG_HID
    syn_onefinger = !(p->Caps & 0x800000UL) || (flags & PTP_PAD_ONEFINGER) != 0;
    syn_down = syn_edge = 0;
#endif
    if (p->Proto == PS2PAD_SYNAPTICS) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: %s touchpad, caps %06lx ext %06lx %06lx, %ld-%ld x %ld-%ld, %ld x %ld units/mm%s%s%s\n",
                name, (u32)p->Caps, (u32)p->ExtCap, (u32)p->Ext0C, xmin, xmax, ymin, ymax,
                (s32)p->XRes, (s32)p->YRes, p->ClickPad ? ", clickpad" : "",
                p->Agm ? ", second finger" : "", p->Stick ? ", pass-through port" : ""));
    } else if (p->Proto == T_ELAN) {
#ifdef PKG_HID
        ps2_pad_evidence(RDCH_PROTOCOL_ELAN, p->Fw, p->Ver, p->CompanionAddress != 0, p->ESamples[1]);
        ps2_pad_range(p->XRes, p->YRes, RDCH_CAP_MULTITOUCH |
                      (p->ClickPad ? RDCH_CAP_CLICKPAD : RDCH_CAP_SEPARATE_BUTTONS) |
                      (p->Stick ? RDCH_CAP_STICK_PASSTHROUGH : 0) | (p->ElanMiddle ? RDCH_CAP_MIDDLE_BUTTON : 0) |
                      (p->Fw >= 0x020800UL ? RDCH_CAP_PRESSURE : 0), p->Ver >= 4 ? 5 : p->Ver == 2 ? 4 : 3,
                      p->ElanMiddle ? 3 : 2);
#endif
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: %s touchpad, caps %02x %02x %02x, 0-%ld x 0-%ld, %ld x %ld units/mm%s%s%s\n",
                name, p->ECap[0], p->ECap[1], p->ECap[2], xmax, ymax, (s32)p->XRes, (s32)p->YRes,
                p->ClickPad ? ", clickpad" : "", p->Stick ? ", TrackPoint" : "", p->Crc ? ", CRC" : ""));
    }
    pad = ptp_new_abs(p->MinX, p->MaxX, p->MinY, p->MaxY, xum, yum, NULL);
    p->DosEngine = pad;
    if (pad) ptp_set_sink(pad, engine_pointer, p);
#ifdef PKG_HID
    if (p->Proto == T_ALPS) {
        if (p->Ver == 1 || p->Ver == 2 || p->Ver == 6) ps2_pad_range(0, 0, RDCH_CAP_SEPARATE_BUTTONS, 1, 2);
        else ps2_pad_range(0, 0, RDCH_CAP_MULTITOUCH |
                           (p->ClickPad ? RDCH_CAP_CLICKPAD : RDCH_CAP_SEPARATE_BUTTONS),
                           p->Ver == 7 || p->Ver == 8 ? 4 : 2, 2);
    }
#endif
    if (!pad) {
#ifdef PKG_HID
        ps2_pad_no_memory();
#endif
        return WH_NO_MEMORY;
    }
    ptp_set_buttons(pad, !(flags & PTP_PAD_CLICKPAD));
    if (p->Proto == T_ALPS && p->Ver != 2) strlcpy(name, p->Name, sizeof(name));
    if (p->Proto == T_ALPS && p->Ver == 2) {
        alps_touch = alps_edge = 0;
        alps_extra = alps_edge_rem = stick_mid = 0;
        ksnprintf(name, sizeof(name), "ALPS v2 (%02x %02x %02x)",
                  (unsigned)(alps_probe_e7 >> 16), (unsigned)((alps_probe_e7 >> 8) & 255), (unsigned)(alps_probe_e7 & 255));
        Ps2PadName(p, name);
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: %s touchpad, EC %02x %02x %02x, 0-1023 x 0-767%s\n",
                name, (unsigned)(alps_probe_ec >> 16), (unsigned)((alps_probe_ec >> 8) & 255), (unsigned)(alps_probe_ec & 255),
                p->Stick ? ", DualPoint" : ""));
    }
    return WH_OK;
}

#ifdef RDCH_DOS_RESIDENT
/* The stick reported its own buttons: nothing about them is in doubt. */
void Ps2DosStickSeen(void)
{
    doubt_buttons = 0;
}

/* A pad report after dropped bytes holds b: what a stick source holds beyond
   it goes up. No up is made before that report, so a button held through the
   overflow is never split. */
static void settle_buttons(int b)
{
    if (!doubt_buttons) return;
    doubt_buttons = 0;
    if (stickbtn & ~b) {
        stickbtn &= b;
        sink(0, 0, 0, 0, padbtn | stickbtn);
    }
}
#endif

void Ps2DosFrame(PS2PAD *p, const PTP_TOUCH *t, ULONG n, UCHAR buttons)
{
    struct ptp_contact c[5];
    ULONG i;
#ifdef PKG_HID
    int dz = 0, dw = 0;
#endif
    if (n > ARRAY_SIZE(c)) n = ARRAY_SIZE(c);
    for (i = 0; i < n; i++) {
        c[i].id = (u8)t[i].Id;
        c[i].x = t[i].X;
        c[i].y = t[i].Y;
    }
#ifdef RDCH_DOS_RESIDENT
    if (p == &pad_state) relative_buttons_pending = 0;
#endif
    ptp_contacts(p->DosEngine, c, (int)n, buttons);
#ifdef RDCH_DOS_RESIDENT
    if (p == &pad_state) settle_buttons(buttons);
#endif
#ifdef PKG_HID
    if (p != &pad_state) return;
#ifdef WIN9X
    hid_status_pad_activity(HID_PS2_DIAG, n != 0);
#endif
    if (WH_PROFILE_D_PS_16 && p->Proto == PS2PAD_SYNAPTICS && syn_onefinger && (ptp_cfg.edge || syn_edge))
        syn_edge_scroll((int)n, syn_down, buttons || padbtn, n ? t[0].X : 0, n ? ymax + ymin - t[0].Y : 0, &dz, &dw);
    syn_down = n != 0;
    if (dz || dw) {
        ptp_cancel_tap(pad);
        pad_out(0, 0, dz, dw, padbtn);
    }
#endif
}

void Ps2DosStick(PS2PAD *p, LONG dx, LONG dy, UCHAR buttons)
{
    if (p == &pad_state) {
        stick_out(dx, dy, buttons);
    } else {
        p->StickButtons = buttons;
        wh_emit_pointer(p, dx, dy, 0, 0, (UCHAR)(p->PadButtons | buttons));
    }
}

UCHAR Ps2DosStickState(const PS2PAD *p)
{
    return p == &pad_state ? (UCHAR)(stickbtn | (stick_mid ? 4 : 0)) : p->StickButtons;
}

int ptp_pending(const struct ptp *p);

BOOLEAN Ps2DosBusy(const PS2PAD *p)
{
    return (BOOLEAN)ptp_pending(p->DosEngine);
}

/* The touch in progress ends without a click. */
void Ps2DosCancelTap(PS2PAD *p)
{
    ptp_cancel_tap(p->DosEngine);
}

/* Keep the DOS/9x v2 contact filtering and merged buttons until S2. */
#define WH_PROFILE_D_PS_34_V2_DELIVERY 1
void Ps2AlpsFrame(PS2PAD *p, PTP_TOUCH *t, UCHAR btn, UCHAR extra, SHORT wheel)
{
    struct ptp_contact c;
    UCHAR touching = p->Touching;

    if (p != &pad_state) {
        Ps2EngineFrame(p, t, touching, btn);
        if (wheel || extra) wh_emit_pointer(p, 0, 0, wheel, 0, (UCHAR)(btn | extra | p->StickButtons));
        return;
    }

    p->Packets++;

    if (touching && !alps_touch) {
        edge_cfg = ptp_cfg;
        alps_edge = WH_PROFILE_D_PS_30_V2_EDGE && ptp_cfg.edge && t->X >= 896;
        alps_edge_y = t->Y;
        alps_edge_rem = 0;
    } else if (!touching) {
        alps_edge = 0;
    }
    alps_touch = touching;
    if (alps_edge) {
        /* travel times the scroll speed in percent: 32 units a detent at 100 */
        alps_edge_rem += (t->Y - alps_edge_y) * (int)edge_cfg.scroll_speed;
        alps_edge_y = t->Y;
        {
            int detents = alps_edge_rem / 3200;

            wheel -= edge_cfg.scroll != 2 ? -detents : detents;
            alps_edge_rem %= 3200;
        }
    }
    alps_extra = WH_PROFILE_D_PS_34_V2_DELIVERY ? extra : 0;
    c.id = (u8)t->Id;
    c.x = t->X;
    c.y = t->Y;
    if (WH_PROFILE_D_PS_34_V2_DELIVERY && stick_mid) {
        if (btn & 4) btn &= ~4;
        else stick_out(0, 0, btn);
    }
#if defined(PKG_HID) && defined(WIN9X)
    hid_status_pad_activity(HID_PS2_DIAG, touching);
#endif
    ptp_contacts(pad, &c, touching && !(WH_PROFILE_D_PS_34_V2_DELIVERY && alps_edge), btn);
#ifdef RDCH_DOS_RESIDENT
    settle_buttons(btn);
#endif
    if (WH_PROFILE_D_PS_34_V2_DELIVERY && (wheel || (padbtn & 24) != extra))
        alps_pad_out(0, 0, wheel, 0, padbtn & 7);
}

/* D-PS-36: an external mouse retains its own middle button. */
void Ps2DosAlpsRelative(PS2PAD *p, const UCHAR *b, LONG dx, LONG dy, BOOLEAN buttons)
{
    if (p != &pad_state) {
        Ps2DosStick(p, dx, dy, buttons ? b[0] & 7 : p->StickButtons);
        return;
    }
    if (p->Stick) {
        if (buttons) Ps2DosReport(b, 3);
        stick_out(dx, dy, buttons ? b[0] & 7 : ptp_physical_buttons(pad) | (stick_mid ? 4 : 0));
    } else {
        if (buttons) stickbtn = b[0] & 7;
        sink(dx, dy, 0, 0, padbtn | stickbtn);
    }
}

/* a touch screen position of a pad family */
static void abs_out(void *ctx, UCHAR buttons, ULONG x, ULONG y, SHORT wheel)
{
    (void)ctx;
    padbtn = buttons;
    if (abs_sink) abs_sink((int)x, (int)y, wheel, 0, padbtn | stickbtn);
}

void ps2tp_set_abs(void (*out)(int x, int y, int dz, int dw, int buttons))
{
    abs_sink = out;
    pad_state.OutAbs = out ? abs_out : NULL;
}

UCHAR ps2tp_gate(void)
{
    return Ps2PadGate(&pad_state, PS2PAD_AUX_PORT);
}

int ps2tp_gate_open(void)
{
    return ps2tp_gate() == PS2_GATE_OPEN;
}

void ps2tp_new_device(void)
{
    pad_state.Gate = PS2_GATE_UNREAD;
}

/* Record 0027 families without a protocol code of their own in the evidence:
   a PS/2 device under its own name. Of the others only a failed set-up says
   more than their own lines. */
static void family_evidence(void)
{
    if (pad_state.Probe.family < PS2PAD_FOCALTECH) {
        if (pad_state.Proto == T_NONE && pad_state.Probe.status != WH_UNSUPPORTED && pad_state.Info[0])
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: %s\n", pad_state.Info));
        return;
    }
    strlcpy(name, pad_state.Name, sizeof(name));
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: %s\n", pad_state.Info));
#ifdef PKG_HID
    ps2_pad_evidence(RDCH_PROTOCOL_PS2, 0, pad_state.Probe.version, 0, 0);
    if (pad_state.Proto == PS2PAD_FOCALTECH) {
        ps2_pad_range(0, 0, RDCH_CAP_MULTITOUCH | RDCH_CAP_CLICKPAD, 5, 1);
    } else if (pad_state.Proto == PS2PAD_CYPRESS) {
        ps2_pad_range(pad_state.XRes, pad_state.YRes, RDCH_CAP_MULTITOUCH | RDCH_CAP_CLICKPAD, 5, 2);
    } else if (pad_state.Proto == PS2PAD_SENTELIC && !pad_state.Fam.Sentelic.Relative) {
        ps2_pad_range(0, 0, RDCH_CAP_MULTITOUCH | RDCH_CAP_SEPARATE_BUTTONS, 2, 2);
    } else if (pad_state.Proto == PS2PAD_SENTELIC) {
        /* its own gestures arrive as motion, a wheel and buttons */
        struct rdch_evidence *ev = hid_diag_probe(HID_PS2_DIAG);

        ev->caps = RDCH_CAP_SEPARATE_BUTTONS | RDCH_CAP_HORIZONTAL_WHEEL;
        ev->buttons = 5;
    } else if (pad_state.Proto == PS2PAD_BYD) {
        ps2_pad_range(pad_state.XRes, pad_state.YRes, RDCH_CAP_SEPARATE_BUTTONS, 1, 2);
    } else if (pad_state.Proto == PS2PAD_LIFEBOOK) {
        struct rdch_evidence *ev = hid_diag_probe(HID_PS2_DIAG);

        ev->caps = RDCH_CAP_SEPARATE_BUTTONS;
        ev->contacts = 1;
        ev->buttons = 2;
        ev->x_max = pad_state.MaxX;
        ev->y_max = pad_state.MaxY;
    }
#endif
}

/* The caller holds the controller transaction across prepare, probe and
   stream enable or relative rollback. A FocalTech pad gets no command here:
   its own set-up resets it, and without that set-up ps2tp_restore does. */
int ps2tp_prepare(const struct ps2io *port)
{
    UCHAR gate = ps2tp_gate();

    bind_io(port);
    relative_ready = pad_state.Probe.reset_failed = 0;
    if (gate != PS2_GATE_OPEN) return gate == PS2_GATE_FOCALTECH;
    return (Ps2Cmd(&wire, 0xF5) || Ps2Cmd(&wire, 0xF5)) && Ps2Cmd(&wire, 0xF6);
}

int ps2tp_restore(const struct ps2io *port)
{
    WH_PS2_RESET reset;
    bind_io(port);
    if (ps2tp_gate() != PS2_GATE_OPEN) {
        /* The Enable of the caller's rollback completes the bare set-up. */
        if (pad_state.Gate == PS2_GATE_FOCALTECH) pad_state.Gate = PS2_GATE_OWNED_BARE;
        return wh_ps2_reset(&wire, &reset) == WH_OK;
    }
    if (pad_state.Probe.reset_failed) return 0;
    if (relative_ready) return 1;
    wh_ps2_settle_status(&wire, &pad_state.Probe.reply_missing);
    if (wh_ps2_reset(&wire, &reset) != WH_OK) {
        pad_state.Probe.reset_failed = 1;
        return 0;
    }
    pad_state.Probe.route_uncertain = 0;
    relative_ready = 1;
    return 1;
}

#ifdef RDCH_DOS_RESIDENT
/* The DOS core has no ps2.c. A TrackPoint alone on the port (record 0001,
   section 19.2) is set up here as ps2.c does it, on a device that is quiet at
   its defaults, and reports three-byte packets. */
static int lone_start(void)
{
    TP_INFO info;
    int id;

    lone_stick = 0;
    if (!Ps2Cmd(&wire, 0xF2) || (id = wire.Read(wire.Ctx, 100)) < 0 ||
        !TpDetectRoute(TP_DIRECT, &wire, NULL, (UCHAR)id, &info)) return 0;
    if (!TpStart(&wire, &info, &ps2tp_stick_cfg)) return 0;
    if (!Ps2Arg(&wire, 0xE8, 3)) return 0;
    lone_rx.count = lone_rx.bat_candidate = 0;
    stickbtn = stick_scroll = stick_moved = stick_mid = lone_reset = 0;
    return lone_stick = 1;
}

/* As ps2.c's relative_reprobe. The errors go on until the set-up has run, so
   that good reports from before the reset do not hide them. */
static void lone_check(wh_s32 status)
{
    if (status == WH_NOT_READY && !lone_reset) {
        lone_reset = 1;
        sink(0, 0, 0, 0, 0);            /* no report states the release */
    }
}

static void lone_byte(u8 b, u32 at)
{
    WH_PS2_RELATIVE event;
    u32 errors = lone_rx.errors;
    wh_s32 status = wh_ps2_mouse_frame(&lone_rx, at, 0, b);

    lone_check(status);
    if (status == WH_OK) {
        lone_reset = 0;
        n_pkt++;
        Ps2MouseDecode(0, lone_rx.bytes, 0, &event);
        stick_out(event.x, event.y, event.buttons);
    }
    n_bad += lone_rx.errors - errors;
}
#endif

/* the device is reset to its defaults (F6) with streaming off (F5): a touchpad of the build's
   families is switched to its native protocol; 1 when one was, else 0.
   'out' receives the mouse events. Streaming is switched on by the caller (F4). */
int ps2tp_probe(const struct ps2io *p, void (*out)(int dx, int dy, int dz, int dw, int buttons))
{
    deferred.count = deferred.lost = 0;
#ifdef S4_STATIC
    self_reset = 0;
#endif
    bind_io(p);
    sink = out ? out : plat_mouse;
    padbtn = stickbtn = 0;
#ifdef RDCH_DOS_RESIDENT
    relative_buttons_pending = lone_stick = 0;
#endif
    stick_scroll = stick_moved = stick_mid = 0;
    alps_touch = alps_edge = 0;
    alps_extra = alps_edge_y = alps_edge_rem = 0;
#ifdef PKG_HID
    syn_onefinger = syn_edge = syn_down = 0;
    syn_edge_pos = syn_edge_rem = 0;
#endif
    n_pkt += pad_state.WirePackets;
    n_bad += pad_state.WireErrors;
    relative_ready = 0;
    Ps2PadDetect(&pad_state, &wire, dos_pointer, &pad_state);
    family_evidence();
    if (pad_state.Proto == T_NONE) {
#ifdef PKG_HID
        {
            const struct rdch_evidence *ev = hid_diag_probe(HID_PS2_DIAG);
            if (pad_state.Probe.status != WH_OK && ev->protocol &&
                ev->reason != RDCH_REASON_NO_MEMORY)
                hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_PROTOCOL, RDCH_REASON_PS2_PROTOCOL,
                                0, ev->protocol, RDCH_UNKNOWN, RDCH_RF_F_FALLBACK, 0, 0);
        }
#endif
        Ps2DosReleaseEngine(&pad_state);
        if (ps2tp_gate_open() && !pad_state.Probe.reset_failed && pad_state.Probe.route_uncertain &&
            pad_state.Probe.status != WH_PENDING) {
            if (Ps2Cmd(&wire, 0xEA)) pad_state.Probe.route_uncertain = 0;
            else (void)ps2tp_restore(p);
        }
#ifdef RDCH_DOS_RESIDENT
        /* No pad family answered. The read-ID follows a reset, because the
           last pad probe can upset a TrackPoint. Whatever comes of it, the
           caller's rollback resets the device again: another mouse is left
           as the pad probes alone leave it. */
        if (ps2tp_gate_open() && pad_state.Probe.status == WH_ABSENT && ps2tp_restore(p)) {
            relative_ready = 0;
            if (Ps2Cmd(&wire, 0xF5) && lone_start()) return 1;
            pad_state.Probe.reply_missing = 2;
        }
#endif
        return 0;
    }
    return 1;
}

/* the same touchpad again after someone else (the BIOS) reset it: 1 when it is back */
int ps2tp_reprogram(const struct ps2io *p)
{
    void (*out)(int, int, int, int, int) = sink;

#ifdef RDCH_DOS_RESIDENT
    if (lone_stick) return ps2tp_prepare(p) && lone_start();
#endif
    if (pad_state.Proto == T_NONE || !ps2tp_prepare(p)) return 0;
    return ps2tp_probe(p, out);
}

static void defer_pad_byte(u8 byte, ULONG now)
{
    unsigned n = deferred.count;
    if (n == PS2_DEFERRED_BYTES) {
        if (deferred.lost < 0xFFFFU) deferred.lost++;
        return;
    }
    deferred.byte[n] = byte;
    deferred.time[n] = now;
    deferred.count = n + 1;
}

struct syn_guest_rx {
    const PS2PAD_IO *port;
    unsigned count;
    UCHAR frame[6];
};

/* Synaptics PS/2 TouchPad Interfacing Guide, Pass-Through: guest replies
   carry a logical byte in byte 1 of a six-byte W=3 packet. An ordinary
   report may have started before the last host command ACK. */
static int syn_guest_read(void *ctx, ULONG ms)
{
    struct syn_guest_rx *rx = ctx;
    ULONG start = Ps2ProbeTimeMs();
    unsigned scanned, n;
    UCHAR *frame = rx->frame;

    for (scanned = 0; scanned < 24; scanned++) {
        ULONG elapsed = Ps2ProbeTimeMs() - start;
        int b;

        if (elapsed >= ms || (b = rx->port->Read(rx->port->Ctx, ms - elapsed)) < 0)
            return -1;
        frame[rx->count++] = (UCHAR)b;
        while (rx->count && ((frame[0] & 0xC0) != 0x80 ||
               (rx->count >= 4 && (frame[3] & 0xC0) != 0xC0))) {
            rx->count--;
            for (n = 0; n < rx->count; n++) frame[n] = frame[n + 1];
        }
        if (rx->count != 6) continue;
        rx->count = 0;
        if ((frame[0] & 0xFC) == 0x84 && (frame[3] & 0xCC) == 0xC4) return frame[1];
        for (n = 0; n < 6; n++) defer_pad_byte(frame[n], OsTimeMs());
    }
    return -1;
}

static BOOLEAN syn_guest_send(void *ctx, UCHAR byte)
{
    struct syn_guest_rx *rx = ctx;
    const PS2PAD_IO *port = rx->port;
    unsigned tries;
    int reply;

    for (tries = 0; tries < 3; tries++) {
        if (!Ps2Sliced(port, byte) || !Ps2Arg(port, 0xF3, 0x28)) return FALSE;
        reply = syn_guest_read(ctx, 50);
        if (reply == 0xFA) return TRUE;
        if (reply != 0xFE) break;
    }
    return FALSE;
}

#ifdef PKG_HID
static void ps2_guest_inventory(const TP_INFO *guest, int enabled)
{
    u8 identity[2];

    if (guest) {
        identity[0] = guest->Variant;
        identity[1] = guest->Firmware;
    }
    hid_snap_ps2_passthrough(enabled ? RDCH_SN_INV_TAKEN : RDCH_SN_INV_NOT_TAKEN,
                             enabled ? 0 : RDCH_REASON_PS2_PROTOCOL, guest ? identity : NULL);
}
#endif

static u8 stick_found;

#if PS2_FAM_VMMOUSE
/* before the port goes to another owner without ps2tp_off (record 0027
   section 7): the backdoor is given back, the claim is kept */
void ps2tp_stop_abs(void)
{
    Ps2PadStop(&pad_state);
}

/* the device behind the pad protocol is a mouse (record 0027 section 7) */
int ps2tp_is_mouse(void)
{
    return pad_state.Proto == PS2PAD_VMMOUSE;
}
#endif

int ps2tp_stick_found(void)
{
    return stick_found;
}

/* The guest behind a Synaptics pass-through port gets the TrackPoint set-up of
   record 0027, section 9. Until the 9x and DOS per-device settings reader
   exists no setting is present: the button information and the safety step.
   0: the guest may still wait for an argument, its Enable must not follow. */
static int ps2_guest_start(const PS2PAD_IO *io, TP_INFO *guest)
{
    (void)TpStart(io, guest, &ps2tp_stick_cfg);
    return !(guest->Start & TP_START_LOST);
}

int ps2tp_enable(void)
{
    TP_INFO guest;

    /* ALPS DualPoint and the Elantech trackpoint bit name the stick; a
       Synaptics pass-through port needs its guest (record 0013, s14.3). */
    stick_found = (u8)(pad_state.Stick && pad_state.Proto != T_SYN);
#ifdef HID_LIVE
    stick_variant = 0;
#endif
#ifdef RDCH_DOS_RESIDENT
    if (lone_stick) return Ps2Cmd(&wire, 0xF4);
#endif

    /* ALPS v2: a query only. The pass-through mode is the route to the glidepad
       (tpguest.c), so no register is written there.
       The owning controller keeps IRQ and poll delivery closed during this
       exchange. An unsuccessful ALPS exit requires the owner's rollback. */
    if (Ps2AlpsV2Guest(&pad_state)) {
        int deselected, stream, quiet;
#ifdef PKG_HID
        int enabled;
        int identified = Ps2AlpsV2Pass(&wire, 0xE7) &&
                         TpDetectRoute(TP_ALPS_V2_PASS, NULL, &wire, 0, &guest);
        if (identified)
#else
        if (Ps2AlpsV2Pass(&wire, 0xE7) && TpDetectRoute(TP_ALPS_V2_PASS, NULL, &wire, 0, &guest))
#endif
            TpDescribe(&guest, pad_state.Info, sizeof(pad_state.Info));
        deselected = Ps2AlpsV2Pass(&wire, 0xE6);
        stream = Ps2Cmd(&wire, 0xEA);
        quiet = Ps2Cmd(&wire, 0xF5);
#ifdef PKG_HID
        enabled = deselected && stream && quiet && Ps2Cmd(&wire, 0xF4);
        ps2_guest_inventory(identified ? &guest : NULL, enabled && identified);
        return enabled;
#else
        if (!deselected || !stream || !quiet) return 0;
#endif
    }
    if (!Ps2Cmd(&wire, 0xF4)) return 0;
    if (pad_state.Proto == T_SYN && pad_state.Stick) {
        struct syn_guest_rx rx = { &wire, 0, {0} };
        PS2PAD_IO transport = { NULL, syn_guest_send, syn_guest_read };
        int identified, enabled = 1;

        transport.Ctx = &rx;
        identified = TpDetectRoute(TP_SYNAPTICS_PASS, NULL, &transport, 0, &guest);
        if (identified) {
            TpDescribe(&guest, pad_state.Info, sizeof(pad_state.Info));
#ifdef HID_LIVE
            stick_variant = guest.Variant;
#endif
            enabled = ps2_guest_start(&transport, &guest);
        }
        enabled = enabled && syn_guest_send(&rx, 0xF4);
#ifdef PKG_HID
        stick_found = (u8)(enabled != 0);
        ps2_guest_inventory(identified ? &guest : NULL, enabled);
#endif
        if (!enabled)
            UsbFormat(pad_state.Info, sizeof(pad_state.Info), "pass-through port does not answer");
    }
    return 1;
}

#ifdef RDCH_DOS_RESIDENT
/* RDCHID.386 takes over a Synaptics pad alone: the others were not read there.
   The image has no decoder for the older format. */
int ps2tp_enhanced(void)
{
    return pad_state.Proto == T_SYN && !lone_stick && pad_state.Ver != PS2_SYN_OLDABS;
}
#endif

int ps2tp_active(void)
{
#ifdef RDCH_DOS_RESIDENT
    if (lone_stick) return 1;
#endif
    return pad_state.Proto != T_NONE;
}

wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address,
                               wh_u32 caps, wh_u8 *route)
{
    (void)caps;
    if (port != PS2PAD_AUX_PORT) return WH_DENIED;
    if ((family != PS2PAD_SYNAPTICS || address != 0x2C) &&
        (family != PS2PAD_ELANTECH || address != 0x15)) return WH_UNSUPPORTED;
    *route = WH_PS2_ROUTE_SMBUS;
    return WH_OK;
}

/* PS2PAD_* (1: Synaptics, 2: ELAN, 3: ALPS, ...); the SMBus address of its companion in *smbaddr (0: none) */
int ps2tp_kind(u8 *smbaddr)
{
    u8 route;

    if (smbaddr) {
        *smbaddr = 0;
        if (Ps2PadChooseCompanion(&pad_state, PS2PAD_AUX_PORT, &route) == WH_OK &&
            route == WH_PS2_ROUTE_SMBUS) *smbaddr = pad_state.CompanionAddress;
    }
    return pad_state.Proto;
}

/* Trackpoint buttons wired to a Synaptics pad (query 10h, bit 16): the SMBus side
   reads them from the pad's GPIOs. */
/* The pad's button is under its surface (the identify's word), for the SMBus side:
   its pad has buttons of its own where this is 0. */
int ps2tp_clickpad(void)
{
    return pad_state.ClickPad != 0;
}

int ps2tp_stick_buttons(void)
{
    return pad_state.Proto == T_SYN && (pad_state.Ext10 & 0x10000UL) != 0;
}

const char *ps2tp_name(void)
{
    if (pad_state.Proto == T_SYN) return pad_state.Name;
    return pad_state.Proto != T_NONE ? name : "";
}

/* the pad is driven elsewhere now (SMBus) or not at all */
void ps2tp_off(void)
{
#if PS2_FAM_VMMOUSE
    Ps2PadStop(&pad_state);
#endif
    Ps2DosReleaseEngine(&pad_state);
    deferred.count = deferred.lost = 0;
    pad_state.Proto = PS2PAD_NONE;
#ifdef RDCH_DOS_RESIDENT
    lone_stick = 0;
#endif
}

int ps2tp_bare(const struct ps2io *port)
{
    UCHAR fault;

    bind_io(port);
    ps2tp_off();
    padbtn = stickbtn = 0;
    fault = Ps2BareStart(&pad_state, &wire);
    if (fault != PS2_BARE_OK) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: FocalTech touch pad lost, no plain mouse (step %u)\n", fault));
        return -1;
    }
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ps2tp: FocalTech touch pad as a plain PS/2 mouse\n"));
    return 0;
}

#ifdef RDCH_DOS_RESIDENT
void ps2tp_carry_buttons(unsigned buttons)
{
    if (lone_stick) return;             /* its next report states every button */
    /* The relative report merges the sources. A pad frame confirms its
       own level via the engine. A stick frame drops the provisional seed
       and publishes its own level, even if the pad stays silent. */
    relative_buttons_pending = buttons && pad_state.Proto == T_SYN && pad_state.Stick;
    seed_pad_buttons(buttons);
}

void ps2tp_input_lost(void)
{
    deferred.count = deferred.lost = 0;
    Ps2PadInputLost(&pad_state, 1);
    relative_buttons_pending = 0;
    seed_pad_buttons(0);
    stickbtn = stick_mid = stick_moved = stick_scroll = 0;
}
#endif

#ifdef S4_STATIC
/* A pad that resets itself says AA 00 after the silence of its self test and
   then reports nothing: a byte right behind them makes it a packet. */
#define RESET_SILENCE_MS 100
#define RESET_ERRORS 12             /* what rdch386host.c takes for a lost protocol */

static void reset_check(u8 b, u32 now)
{
    if (now - last_byte_ms >= RESET_SILENCE_MS) self_reset = b == 0xAA;
    else self_reset = self_reset == 1 && !b ? 2 : 0;
    last_byte_ms = now;
}
#endif

/* an aux byte (interrupt time): packets are resynchronized on their constant bits */
#ifdef PKG_HID
/* Synaptics PS/2 TouchPad Interfacing Guide, Mode Byte: clearing bit 6
   selects 40 reports/s while retaining Absolute and W mode. The other
   pads use Set Sample Rate (F3h), without changing their packet format. */
int ps2tp_poll_rate(void)
{
    int failed;

    if (pad_state.Proto == T_SYN)
        return Ps2Sliced(&wire, (u8)(pad_state.SynMode & ~0x40)) && Ps2Arg(&wire, 0xF3, 0x14) ? 0 : -1;
    failed = !Ps2Arg(&wire, 0xF3, 40);
    return failed ? (pad_state.Proto == T_ELAN ? 1 : -1) : 0;
}
#endif

/* A byte for the decoder, just read or kept back during the set-up. */
#if defined(PACKET_PAUSE_MS) && !defined(S4_STATIC)
static void feed_pad(u8 b, u32 at)
{
    u32 now = PACKET_KEPT(b, at) ? pad_state.LastByteMs : at;

    last_byte_ms = at;
    Ps2PadByteAt(&pad_state, b, now);
}
#else
#define feed_pad(b, at) Ps2PadByteAt(&pad_state, b, at)
#endif

void ps2tp_byte_at(u8 b, u32 at)
{
    ULONG now = at;
    unsigned n;

#ifdef RDCH_DOS_RESIDENT
    if (lone_stick) {
        lone_byte(b, at);
        return;
    }
#endif
    if (!pad_state.Proto) return;
#ifdef S4_STATIC
    if (PACKET_KEPT(b, now)) now = pad_state.LastByteMs;
    reset_check(b, at);
#endif
    n = deferred.count;
    if (n || Ps2PadFlushDue(&pad_state, now)) {
        defer_pad_byte(b, now);
        return;
    }
    feed_pad(b, now);
#if PS2_FAM_VMMOUSE
    Ps2PadService(&pad_state);          /* the VMware queue */
#endif
}

void ps2tp_byte(u8 b)
{
    ps2tp_byte_at(b, OsTimeMs());
}

void ps2tp_tick(void)
{
    unsigned i;
    u32 f = irq_save();

#ifdef RDCH_DOS_RESIDENT
    if (lone_stick) {
        lone_check(wh_ps2_mouse_tick(&lone_rx, OsTimeMs()));
        if (lone_reset) n_bad += LONE_RESET_ERRORS;
    }
#endif
#ifdef S4_STATIC
    if (self_reset == 2) n_bad += RESET_ERRORS;
#endif
    for (i = 0; i < deferred.count; i++)
        feed_pad(deferred.byte[i], deferred.time[i]);
    deferred.count = 0;
    if (deferred.lost) {
        Ps2PadInputLost(&pad_state, deferred.lost);
        deferred.lost = 0;
#ifdef RDCH_DOS_RESIDENT
        doubt_buttons = 1;
#endif
    }
    Ps2PadTick(&pad_state);
#if PS2_FAM_VMMOUSE
    Ps2PadService(&pad_state);
#endif
    irq_restore(f);
}

static wh_s32 pad_stat(void *host, wh_u16 event_id, wh_s32 status, wh_u32 count)
{
    (void)event_id;
    if (status == WH_OK) *(u32 *)host += count;
    return WH_OK;
}

u32 ps2tp_stats(u32 *bad)
{
    u32 frames = n_pkt;

    if (bad) {
        *bad = n_bad;
        wh_diag(&pad_state, WH_PS2_DIAG_WIRE_ERRORS, pad_stat, bad);
    }
    wh_diag(&pad_state, WH_PS2_DIAG_WIRE_FRAMES, pad_stat, &frames);
    return frames;
}

#ifdef PS2_DOS9X_TEST
/* The source-inclusion fixture reads these fields to verify probe results. */
#define el_hw (pad_state.Ver)
#define el_buttonpad (pad_state.ClickPad)
#define pos (pad_state.Count)
#define syn_clickpad (pad_state.ClickPad)
#define syn_caps (pad_state.Caps)
#define syn_ext0c (pad_state.Ext0C)
#endif

#ifdef HID_LIVE
void ps2tp_live(struct rdch_live_row *row, int active, rdch_u32 now)
{
    if (row->kind == RDCH_LV_KIND_STICK) {
        rdch_live_fill(row, &rdch_live, &stick_live, now);
        row->hw_buttons = (rdch_u32)(stickbtn | (stick_mid ? 4 : 0));
        row->flags |= RDCH_LV_S_HW_BUTTONS;
        if (stick_variant == TP_VARIANT_IBM) row->flags |= RDCH_LV_S_IBM_STICK;
        return;
    }
    if (!pad) return;
    ptp_live(pad, row, active, now);
    if (pad_state.Proto == PS2PAD_SYNAPTICS ||
        (pad_state.Proto == T_ALPS && (pad_state.Ver == 1 || pad_state.Ver == 2 || pad_state.Ver == 6))) {
        row->flags |= RDCH_LV_S_PRESSURE;
        row->pressure_max = pad_state.Proto == PS2PAD_SYNAPTICS ? 255 : 127;
        if (row->contacts) row->c[0].pressure = pad_state.Pressure;
    }
}
#endif
