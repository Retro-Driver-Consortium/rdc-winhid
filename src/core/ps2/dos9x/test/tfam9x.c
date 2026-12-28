/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfam9x.c - the whole DOS and 9x probe order of record 0027 section 3.2 with
 * every family on, through the shipping controller code: kbc.c and ps2tp.c
 * run against an 8042 with the devices of test/famall.h on its aux port. Each
 * device must be found for what it is, named so in the evidence, and a mouse
 * must stay one. The register access of the Sentelic pads goes through the
 * single send of kbc.c (section 6.3).
 *
 * Built as RDCHID.VXD and RDCHID.386 have the two files (PKG_HID) and as the
 * resident DOS core has them (RDCH_DOS_RESIDENT, without evidence).
 */
#include "tp.h"
#ifdef PKG_HID
#include "hidlog.h"
#include "vxddiag.h"
#endif

static void check(int ok, const char *what, const char *of);
static void trace_line(const char *f, ...);      /* famall.h */

/* ---- the 8042 ---- */
static void dev_write(int b);
static int dev_read(void);
static int dev_byte = -1, aux_prefix;
static u8 inb(u16 port)
{
    int b;

    if (dev_byte < 0) dev_byte = dev_read();
    if (port == 0x64) return dev_byte < 0 ? 0 : 0x21;
    b = dev_byte;
    dev_byte = -1;
    return (u8)(b < 0 ? 0 : b);
}
static void outb(u16 port, u8 v)
{
    if (port == 0x64) {
        aux_prefix = v == 0xD4;
        return;
    }
    if (!aux_prefix) return;
    aux_prefix = 0;
    dev_byte = -1;                              /* a host byte ends the packet being sent */
    dev_write(v);
}

#ifdef RDCH_DOS_RESIDENT
int (*kbc_aux_frame_pending)(void);     /* rdchdos.c: no relative report is pending here */
void dos_aux_drop_frame(void) { }
#endif
#include "../kbc.c"

/* ---- diagnostics ---- */
#ifdef PKG_HID
static struct rdch_evidence evidence;
static struct rdch_log_head log_all;
static char log_text[1024];
const struct rdch_log_head *hid_log_head(void) { return &log_all; }
int rdch_log_allows(const struct rdch_log_head *h, rdch_u32 l) { (void)h; (void)l; return 1; }
void hid_log_emit(const char *line, int n)
{
    (void)n;
    if (strlen(log_text) + strlen(line) < sizeof(log_text)) strcat(log_text, line);
}
struct rdch_evidence *hid_diag_probe(unsigned fn) { (void)fn; return &evidence; }
void hid_diag_query(unsigned f, unsigned o, unsigned a, const u8 *d, unsigned n)
{ (void)f; (void)o; (void)a; (void)d; (void)n; }
void hid_snap_ps2_passthrough(unsigned o, unsigned r, const u8 *i) { (void)o; (void)r; (void)i; }
void hid_diag_report(unsigned f, const u8 *d, unsigned n) { (void)f; (void)d; (void)n; }
void hid_diag_controller(unsigned f, unsigned r, u32 v) { (void)f; (void)r; (void)v; }
int hid_diag_refuse(unsigned fn, unsigned step, unsigned reason, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f)
{
    (void)fn; (void)step; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    evidence.reason = reason;
    return 0;
}
#endif

/* ---- the engine ---- */
struct ptp { void (*out)(void *, int, int, int, int, int, int); void *ctx; };
static struct ptp engine;
static unsigned frames, most, moves, positions;
struct ptp *ptp_new_abs(s32 a, s32 b, s32 c, s32 d, u32 e, u32 f, void (*o)(int, int, int, int, int))
{
    (void)o;
    trace_line("engine x %d..%d y %d..%d, %u, flags %X", a, b, c, d, e, f);
    return &engine;
}
void ptp_free(struct ptp *p) { (void)p; }
void ptp_set_sink(struct ptp *p, void (*o)(void *, int, int, int, int, int, int), void *ctx) { p->out = o; p->ctx = ctx; }
void ptp_set_buttons(struct ptp *p, int s) { (void)p; (void)s; }
struct ptp_cfg ptp_cfg;
void ptp_seed_buttons(struct ptp *p, int b) { (void)p; (void)b; }
void ptp_contacts(struct ptp *p, const struct ptp_contact *c, int n, int buttons)
{
    int i;

    (void)p;
    trace_line("frame %d, buttons %d", n, buttons);
    for (i = 0; i < n; i++) trace_line("  %u: %d %d", c[i].id, c[i].x, c[i].y);
    frames++;
    if ((unsigned)n > most) most = (unsigned)n;
}
void ptp_relative(struct ptp *p, int b, int x, int y, int z) { (void)p; (void)b; (void)x; (void)y; (void)z; }
int ptp_physical_buttons(struct ptp *p) { (void)p; return 0; }
void ptp_cancel_tap(struct ptp *p) { (void)p; }
int ptp_pending(const struct ptp *p) { (void)p; return 0; }

#include "../ps2tp.c"
#include "famall.h"

static int Failed, Checks;
static void check(int ok, const char *what, const char *of)
{
    Checks++;
    if (ok) return;
    printf("FAIL %s: %s\n", what, of);
    Failed++;
}

static WH_PS2_IDENTITY host;
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    if (port != PS2PAD_AUX_PORT || (!host.pnp[0][0] && !host.product[0])) return WH_ABSENT;
    *id = host;
    return WH_OK;
}

static void moved(int dx, int dy, int dz, int dw, int b)
{
    trace_line("pointer %d %d, wheel %d, pan %d, buttons %d", dx, dy, dz, dw, b);
    if (dx || dy) moves++;
}
static void positioned(int x, int y, int dz, int dw, int b)
{
    (void)dz; (void)dw;
    trace_line("absolute %d %d, buttons %d", x, y, b);
    positions++;
}

#ifdef RDCH_DOS_RESIDENT
/* Deferred bytes beyond the buffer are dropped, maybe a stick button's
   release. It stays down until the next whole report of the pad, and goes
   then only if that report does not hold it. */
static int last_buttons, sent;
static void held(int dx, int dy, int dz, int dw, int b)
{
    (void)dx; (void)dy; (void)dz; (void)dw;
    last_buttons = b;
    sent++;
}
static void overflow(int stick)
{
    stickbtn = stick;
    padbtn = 0;
    deferred.count = 0;
    deferred.lost = 1;
    sent = 0;
    ps2tp_tick();
}
static void dropped(void)
{
    sink = held;
    overflow(2);
    check(!sent && stickbtn == 2, "overflow: nothing is released before the pad reports", "dropped deferred bytes");
    Ps2DosFrame(&pad_state, NULL, 0, 0);
    check(sent == 1 && !last_buttons && !stickbtn, "overflow: a button the next report lacks goes up",
          "dropped deferred bytes");
    overflow(3);
    Ps2DosFrame(&pad_state, NULL, 0, 2);
    check(sent == 1 && last_buttons == 2 && stickbtn == 2, "overflow: only the released button goes up",
          "dropped deferred bytes");
    overflow(2);
    Ps2DosFrame(&pad_state, NULL, 0, 2);
    check(!sent && stickbtn == 2, "overflow: a button still held is not split", "dropped deferred bytes");
    Ps2DosFrame(&pad_state, NULL, 0, 0);
    check(stickbtn == 2, "overflow: only the first report after it decides", "dropped deferred bytes");
    overflow(2);
    Ps2StickButtons(&pad_state, 2);             /* a wired stick button, unchanged */
    Ps2DosFrame(&pad_state, NULL, 0, 0);
    check(stickbtn == 2, "overflow: a button the stick itself reported stays", "dropped deferred bytes");
    stickbtn = 0;
}
#endif

static void device(const ALL_CASE *c)
{
    ps2tp_off();
    ps2tp_new_device();
    dev_init(c);
    dev_byte = -1;
    memset(&host, 0, sizeof(host));
    strcpy(host.pnp[0], c->pnp);
    strcpy(host.product, c->product);
#ifdef PKG_HID
    memset(&evidence, 0, sizeof(evidence));
    log_text[0] = 0;
#endif
    frames = most = moves = positions = 0;
    now_us += 5000000;
}

static int reports(const ALL_CASE *c)
{
    int i;
    u8 status, byte;

    if (!ps2tp_enable()) return 0;
    if (c->script) return 1;                    /* no engine behind the replies */
    for (i = 0; i < 12; i++) {
        famdev_touch(&Dev, 1, 300 + i * 20, 300 + i * 10, 60, 0);
        while (kbc_aux_sample(&status, &byte)) ps2tp_byte(byte);
        now_us += 10000;
        ps2tp_tick();
    }
    if (c->proto == PS2PAD_LIFEBOOK) return positions != 0 && !frames;
    if (!c->contacts) return moves != 0 && !frames;
    return most == 1 && !positions && !pad_state.Resyncs;
}

#ifdef PKG_HID
static unsigned protocol(const ALL_CASE *c)
{
    return c->proto == PS2PAD_SYNAPTICS ? RDCH_PROTOCOL_SYNAPTICS : c->proto == PS2PAD_ALPS ? RDCH_PROTOCOL_ALPS :
           c->proto == PS2PAD_ELANTECH ? RDCH_PROTOCOL_ELAN : RDCH_PROTOCOL_PS2;
}

static void evidence_of(const ALL_CASE *c)
{
    check(!strcmp(evidence.model, c->model) && evidence.protocol == protocol(c), "evidence: the name", c->what);
    check((int)evidence.contacts == c->contacts && !evidence.reason && evidence.caps &&
          (!evidence.contacts || (evidence.x_max > evidence.x_min && evidence.y_max > evidence.y_min)),
          "evidence: contacts and range", c->what);
    check(!strstr(log_text, "left in mouse mode"), "log: no native pad is left in mouse mode", c->what);
}
#endif

static void every_family(void)
{
    wh_u8 id;
    int i, r;

    for (i = 0; i < ALL_CASES; i++) {
        const ALL_CASE *c = &All[i];

        device(c);
        r = ps2tp_prepare(&kbc_io) && ps2tp_probe(&kbc_io, moved);
        check(r == (c->proto != PS2PAD_NONE) && pad_state.Proto == c->proto, "identified", c->what);
        check(dev_order(c), "probed in the order of the record", c->what);
        if (c->proto != PS2PAD_NONE) {
            const char *n = ps2tp_name();

            check(pad_state.Ver == c->ver && !strncmp(n, c->model, strlen(c->model)), "generation and name", c->what);
#ifdef PKG_HID
            evidence_of(c);
#endif
            check(reports(c), "reports", c->what);
            continue;
        }
        check(pad_state.Probe.status == WH_ABSENT && !pad_state.Probe.family && !*ps2tp_name(), "no family claimed", c->what);
#ifdef PKG_HID
        check(!evidence.protocol && !evidence.model[0] && !log_text[0], "evidence: no name for a mouse", c->what);
#endif
        check(ps2tp_restore(&kbc_io) && wh_ps2_mouse_mode(&wire, WH_PS2_MOUSE_PROBE, &id) == WH_OK && id == c->id,
              "a plain mouse as before", c->what);
        if (c->script == S_STICK)
            check(!aux_cmd(0xE1) && aux_read(1) == 0x01 && aux_read(1) == 0x0E, "still a stick", c->what);
    }
}

static const ALL_CASE *of(int family)
{
    const ALL_CASE *c = &All[0];

    while (c->family != family) c++;
    return c;
}

/* Record 0027 section 6.3 */
static void single_send(void)
{
    static const UCHAR read0[] = { 0xF3, 0x66, 0x88, 0xF3, 0x66, 0x00, 0xE9 };
    int at;

    device(of(FAM_SENTELIC));
    (void)ps2tp_prepare(&kbc_io);
    (void)ps2tp_probe(&kbc_io, moved);
    at = dev_sent(read0, sizeof(read0), 0);
    check(at >= 0, "once: each refused byte goes out once", "Sentelic");
    device(of(FAM_SENTELIC));
    RefuseAt = (unsigned)at + 1;
    check(ps2tp_prepare(&kbc_io) && ps2tp_probe(&kbc_io, moved) && Sent[at] == 0xF3 && Sent[at + 1] == 0xF3,
          "once: an ordinary command is still repeated", "Sentelic");
}

static void selected(void)
{
    device(of(FAM_BYD));
    pad_state.Select = PS2PAD_BYD;
    check(ps2tp_prepare(&kbc_io) && ps2tp_probe(&kbc_io, moved) && pad_state.Proto == PS2PAD_BYD, "identified", "selected BYD");
#ifdef PKG_HID
    check(!strcmp(evidence.model, "BYD") && evidence.protocol == RDCH_PROTOCOL_PS2 && evidence.contacts == 1 &&
          evidence.x_max > 0, "evidence: the name", "selected BYD");
#endif
    pad_state.Select = 0;
}

#ifdef PKG_HID
/* A family that is recognised and then fails: named, refused, and logged. */
static void failed(int family, const char *model, const char *line)
{
    const ALL_CASE *c = of(family);
    unsigned last;

    device(c);
    (void)ps2tp_prepare(&kbc_io);
    (void)ps2tp_probe(&kbc_io, moved);
    last = NSent;
    device(c);
    RefuseAt = last;                            /* the last byte of the set-up, never acknowledged */
    RefuseForever = 1;
    check(ps2tp_prepare(&kbc_io) && !ps2tp_probe(&kbc_io, moved) && !strcmp(evidence.model, model) &&
          evidence.reason == RDCH_REASON_PS2_PROTOCOL && strstr(log_text, line), "evidence: a failed set-up", c->what);
}
#endif

/* Every pad the fampad engine plays, in its native mode (BYD by its setting). */
static void trace(void)
{
    int i, r;
    unsigned n;
    u8 status, byte;

    Trace = 1;
    for (i = 0; i < ALL_CASES; i++) {
        const ALL_CASE *c = &All[i];

        if (c->script || (c->proto == PS2PAD_NONE && c->family != FAM_BYD)) continue;
        trace_line("@@ %s", c->family == FAM_BYD ? "selected BYD" : c->what);
        device(c);
        pad_state.Select = c->family == FAM_BYD ? PS2PAD_BYD : 0;
        r = ps2tp_prepare(&kbc_io) && ps2tp_probe(&kbc_io, moved);
        trace_line("probe %d version %X status %d identity %X, %s", r ? pad_state.Proto : 0, pad_state.Ver,
                   pad_state.Probe.status, pad_state.Probe.identity, ps2tp_name());
#ifdef PKG_HID
        trace_line("evidence %s, protocol %u, caps %X, contacts %u, buttons %u, x %d..%d y %d..%d", evidence.model,
                   evidence.protocol, evidence.caps, evidence.contacts, evidence.buttons, evidence.x_min, evidence.x_max,
                   evidence.y_min, evidence.y_max);
#endif
        ps2tp_enable();
        for (n = 0; (r = trace_step(n)) != 0; n++) {
            if (r == 2) {
                Ps2PadInputLost(&pad_state, 3);
                famdev_drop(&Dev);
                trace_line("lost");
            }
            while (kbc_aux_sample(&status, &byte)) ps2tp_byte(byte);
            now_us += n >= 15 ? 110000 : 10000;
            ps2tp_tick();
        }
        trace_line("packets %u, errors %u, resyncs %u", pad_state.WirePackets, pad_state.WireErrors, pad_state.Resyncs);
    }
    pad_state.Select = 0;
}

int main(int argc, char **argv)
{
    ps2tp_set_abs(positioned);
    if (argc > 1 && !strcmp(argv[1], "trace")) {
        trace();
        return 0;
    }
    every_family();
    single_send();
    selected();
#ifdef RDCH_DOS_RESIDENT
    device(of(FAM_SYN_OLD));
    check(ps2tp_prepare(&kbc_io) && ps2tp_probe(&kbc_io, moved), "identified", "dropped deferred bytes");
    dropped();
#endif
#ifdef PKG_HID
    failed(FAM_ELAN_V1, "ELAN v1 (firmware 020000)", "set-up failed, relative mode");
    failed(FAM_SYN_OLD, "Synaptics 3.2", "set-up failed, relative mode");
    failed(FAM_CYPRESS, "Cypress", "set-up failed, plain mouse");
    failed(FAM_SENTELIC, "Sentelic", "set-up failed, plain mouse");
#endif
    printf("%d checks, %d failure(s)\n", Checks, Failed);
    return Failed != 0;
}
