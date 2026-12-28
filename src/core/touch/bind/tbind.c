/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tbind.c - the USB touch binding framework of record 0030: the profile lookup (section 4.2),
 * function selection from a configuration descriptor (sections 5.1 and 5.2) and the
 * start-program interpreter (section 4.4).
 *
 * Descriptor layouts are those of USB 2.0 sections 9.6.3 (configuration), 9.6.5 (interface)
 * and 9.6.6 (endpoint), the Interface Association Descriptor of the USB ECN of that name
 * (type 0Bh, 8 bytes), and the HID descriptor of HID 1.11 section 6.2.1. The bounds checks
 * follow ValidateConfig in src/wdm/rdctouch.c, which they are to replace in slice S2.
 */
#include "tbind.h"

/* ---------------------------------------------------------------- profiles */

static const struct tb_profile table[] = {
#include "tbprof.inc"
    { 0, 0, 0, 0, 0, 0, 0, 0, NULL, 0UL, NULL, NULL, NULL, 0 }    /* end; never matched */
};

/* Record 0030 section 4.2: release 1's behaviour. */
static const struct tb_profile default_profile = {
    0, 0, TB_MI_ANY, 0x0000, 0xFFFF, 1, TB_CLASS_ANY, TB_TRANSPORT_HID, "hid", 0UL, "-", NULL,
    "default", 0
};

const struct tb_profile *tb_default_profile(void)
{
    return &default_profile;
}

const struct tb_profile *tb_profiles(int *n)
{
    if (n) *n = (int)(sizeof(table) / sizeof(table[0])) - 1;
    return table;
}

const struct tb_profile *tb_lookup_in(const struct tb_profile *t, int n, tw_u16 vid,
                                      tw_u16 pid, int mi, tw_u16 bcd, int cls)
{
    const struct tb_profile *best = NULL;
    int i, score, top = -1;
    if (!t) return NULL;
    for (i = 0; i < n; i++) {
        const struct tb_profile *p = t + i;
        if (p->vid != vid || p->pid != pid || !p->decoder) continue;
        if (p->mi != TB_MI_ANY && p->mi != mi) continue;
        if (!p->bcd_any && (bcd < p->bcd_lo || bcd > p->bcd_hi)) continue;
        if (p->cls != TB_CLASS_ANY && p->cls != cls) continue;
        /* Section 4.2: the interface scope first, then the bcd range, then the class. */
        score = (p->mi != TB_MI_ANY ? 4 : 0) + (p->bcd_any ? 0 : 2) +
                (p->cls != TB_CLASS_ANY ? 1 : 0);
        if (score > top) {
            top = score;
            best = p;
        }
    }
    return best;
}

const struct tb_profile *tb_lookup(tw_u16 vid, tw_u16 pid, int mi, tw_u16 bcd, int cls)
{
    int n;
    const struct tb_profile *t = tb_profiles(&n), *p;
    p = tb_lookup_in(t, n, vid, pid, mi, bcd, cls);
    return p ? p : &default_profile;
}

/* ---------------------------------------------------------------- function selection */

#define D_DEVICE    1
#define D_CONFIG    2
#define D_IFACE     4
#define D_ENDPOINT  5
#define D_IAD       0x0B
#define D_HID       0x21
#define D_REPORT    0x22

#define EP_CONTROL  0
#define EP_ISO      1
#define EP_BULK     2
#define EP_INTR     3

static tw_u16 rd16(const tw_u8 *p)
{
    return (tw_u16)(p[0] | ((tw_u16)p[1] << 8));
}

static const char *const reasons[TB_SEL_N] = {
    "selected",
    "bad argument",
    "configuration length",
    "configuration header",
    "descriptor length",
    "nested device or configuration descriptor",
    "interface descriptor",
    "interface count",
    "whole device with more than one interface",
    "interface not present",
    "whole device with alternate settings",
    "interface association descriptor",
    "endpoint descriptor",
    "endpoint count",
    "interface class",
    "HID descriptor",
    "no IN endpoint",
    "no OUT endpoint",
    "endpoint the transport does not use"
};

const char *tb_sel_reason(int result)
{
    return result >= 0 && result < TB_SEL_N ? reasons[result] : "?";
}

/* Endpoint kinds of the served interface at alternate 0. */
struct epcount {
    int intr_in, intr_out, bulk_in, bulk_out, iso;
};

/* The first walk: the structure of every descriptor and the distinct interfaces. */
struct walk {
    int present;                    /* distinct interface numbers */
    int ifdescs;                    /* interface descriptors */
    int first_number;               /* the number of the first interface descriptor */
    int in_iad;                     /* an IAD's group holds interface mi */
};

static int check_header(const tw_u8 *cfg, tw_u32 len)
{
    if (len < 9) return TB_SEL_CFG_LENGTH;
    if (cfg[0] != 9 || cfg[1] != D_CONFIG) return TB_SEL_CFG_HEADER;
    if (rd16(cfg + 2) != len) return TB_SEL_CFG_LENGTH;
    if (!cfg[4] || !cfg[5]) return TB_SEL_CFG_HEADER;
    return TB_SEL_OK;
}

static int walk_all(const tw_u8 *cfg, tw_u32 len, int mi, struct walk *w)
{
    tw_u32 off = 9, prev;
    int seen_iface = 0;
    w->present = w->ifdescs = w->in_iad = 0;
    w->first_number = -1;
    while (off < len) {
        const tw_u8 *p = cfg + off;
        if (len - off < 2 || p[0] < 2 || p[0] > len - off) return TB_SEL_DESC_LENGTH;
        switch (p[1]) {
        case D_DEVICE:
        case D_CONFIG:
            return TB_SEL_DESC_NESTED;
        case D_IFACE:
            if (p[0] != 9) return TB_SEL_IFACE_DESC;
            {
                int fresh = 1;
                /* Each interface and alternate pair appears once (USB 2.0 section 9.6.5). */
                for (prev = 9; prev < off; prev += cfg[prev]) {
                    if (cfg[prev + 1] != D_IFACE) continue;
                    if (cfg[prev + 2] == p[2]) {
                        fresh = 0;
                        if (cfg[prev + 3] == p[3]) return TB_SEL_IFACE_DESC;
                    }
                }
                if (fresh) w->present++;
            }
            if (w->first_number < 0) w->first_number = p[2];
            w->ifdescs++;
            seen_iface = 1;
            break;
        case D_ENDPOINT:
            if (!seen_iface || p[0] < 7) return TB_SEL_ENDPOINT_DESC;
            break;
        case D_IAD:
            /* Section 5.1: an &MI_nn node serves interface nn alone; an IAD around it is
               noted and otherwise left to the parent. */
            if (p[0] != 8) return TB_SEL_IAD_DESC;
            if (mi >= 0 && p[2] <= mi && (int)p[2] + p[3] > mi) w->in_iad = 1;
            break;
        }
        off += p[0];
    }
    return TB_SEL_OK;
}

static int has_alt0(const tw_u8 *cfg, tw_u32 len, int number)
{
    tw_u32 off;
    for (off = 9; off < len; off += cfg[off])
        if (cfg[off + 1] == D_IFACE && cfg[off + 2] == number && cfg[off + 3] == 0) return 1;
    return 0;
}

/* The interface a node serves, after the structure walk: its number, or a refusal. */
static int served_number(const tw_u8 *cfg, tw_u32 len, int mi, const struct walk *w)
{
    if (mi < 0) {
        /* Record 0030 section 5.1, as release 1: one interface, at alternate 0 only. */
        if (w->present != 1) return -TB_SEL_IFACE_COUNT;
        if (w->ifdescs != 1) return -TB_SEL_ALTERNATES;
        if (!has_alt0(cfg, len, w->first_number)) return -TB_SEL_NO_INTERFACE;
        return w->first_number;
    }
    /* A parent may pass the full descriptor or one cut down to the function. */
    if (!w->present || w->present > cfg[4]) return -TB_SEL_IFACE_COUNT;
    if (!has_alt0(cfg, len, mi)) return -TB_SEL_NO_INTERFACE;
    return mi;
}

/* The second walk, for the served interface: its alternate 0, its HID descriptor and its
   endpoints, checked as ValidateConfig checks them (7-byte endpoints, interrupt or bulk with
   no attribute bits beyond the type, unique addresses). */
static int fill_iface(const tw_u8 *cfg, tw_u32 len, int number, struct tb_iface *f,
                      struct epcount *c)
{
    tw_u32 off, addresses = 0;
    int cur = 0, hid = 0, declared = 0;
    f->number = (tw_u8)number;
    for (off = 9; off < len; off += cfg[off]) {
        const tw_u8 *p = cfg + off;
        switch (p[1]) {
        case D_IFACE:
            cur = p[2] == number && p[3] == 0;
            if (p[2] == number) f->alternates++;
            if (cur) {
                declared = p[4];
                f->cls = p[5];
                f->subclass = p[6];
                f->protocol = p[7];
            }
            break;
        case D_ENDPOINT: {
            tw_u8 address = p[2], attr = p[3];
            tw_u16 packet = rd16(p + 4);
            tw_u32 bit;
            int type = attr & 3;
            if (!cur) break;
            bit = 1UL << ((address & 15) + ((address & 0x80) ? 16 : 0));
            if (p[0] != 7 || !(address & 15) || (address & 0x70) || (addresses & bit) ||
                type == EP_CONTROL || !packet || packet > TB_MAXPACKET ||
                (type == EP_INTR && !p[6]) || (attr & ~3))
                return TB_SEL_ENDPOINT_DESC;
            addresses |= bit;
            if (f->nep < TB_MAXEP) {
                struct tb_endpoint *e = f->ep + f->nep;
                e->address = address;
                e->attributes = attr;
                e->max_packet = packet;
                e->interval = p[6];
            }
            if (f->nep == 255) return TB_SEL_ENDPOINT_COUNT;
            f->nep++;
            if (type == EP_ISO) c->iso++;
            else if (type == EP_BULK) {
                if (address & 0x80) c->bulk_in++; else c->bulk_out++;
            } else {
                if (address & 0x80) c->intr_in++; else c->intr_out++;
            }
            break;
        }
        case D_HID: {
            int i, reports = 0;
            /* 21h is the HID descriptor only in a HID class interface; other classes reuse
               the type for their own functional descriptors. */
            if (!cur || f->cls != 3) break;
            if (hid || p[0] < 6 || !p[5] || 6 + 3 * p[5] != p[0]) return TB_SEL_HID_DESC;
            hid = 1;
            f->hid_version = rd16(p + 2);
            for (i = 6; i < p[0]; i += 3)
                if (p[i] == D_REPORT) {
                    if (reports++) return TB_SEL_HID_DESC;
                    f->report_length = rd16(p + i + 1);
                    if (!f->report_length) return TB_SEL_HID_DESC;
                }
            if (!reports) return TB_SEL_HID_DESC;
            break;
        }
        }
    }
    return f->nep == declared ? TB_SEL_OK : TB_SEL_ENDPOINT_COUNT;
}

static void pick(const struct tb_iface *f, int in, int bulk, struct tb_endpoint *e)
{
    int i;
    for (i = 0; i < f->nep && i < TB_MAXEP; i++) {
        const struct tb_endpoint *x = f->ep + i;
        if (!(x->address & 0x80) == !in && ((x->attributes & 3) == EP_BULK) == !!bulk) {
            *e = *x;
            return;
        }
    }
}

static int check_transport(struct tb_selection *s, int transport, int cls,
                           const struct epcount *c)
{
    const struct tb_iface *f = &s->ifc;
    if (transport == TB_TRANSPORT_HID) {
        /* Record 0030 section 5.2, as ValidateConfig: class 3, one report descriptor, one
           interrupt IN, an optional interrupt OUT the driver does not use. */
        if (f->cls != 3) return TB_SEL_CLASS;
        if (!f->report_length) return TB_SEL_HID_DESC;
        if (c->bulk_in || c->bulk_out || c->iso || c->intr_in > 1 || c->intr_out > 1)
            return TB_SEL_EXTRA_ENDPOINT;
        if (!c->intr_in) return TB_SEL_NO_IN;
        pick(f, 1, 0, &s->in);
        pick(f, 0, 0, &s->out);
        return TB_SEL_OK;
    }
    /* Section 5.2: the profile names the class. A "*" profile never takes a HID class
       interface: those are the HID transport's unless a row names 03h. */
    if (cls == TB_CLASS_ANY ? f->cls == 3 : f->cls != cls) return TB_SEL_CLASS;
    if (transport == TB_TRANSPORT_VENDOR) {
        /* Section 5.2: one interrupt IN; unlike HID, no OUT endpoint is allowed. */
        if (c->bulk_in || c->bulk_out || c->iso || c->intr_in > 1 || c->intr_out)
            return TB_SEL_EXTRA_ENDPOINT;
        if (!c->intr_in) return TB_SEL_NO_IN;
        pick(f, 1, 0, &s->in);
        return TB_SEL_OK;
    }
    /* Bulk (NEXIO): exactly one bulk IN and one bulk OUT. The record names no other
       endpoint for this transport, so interrupt and isochronous endpoints are refused. */
    if (c->iso || c->intr_in || c->intr_out || c->bulk_in > 1 || c->bulk_out > 1)
        return TB_SEL_EXTRA_ENDPOINT;
    if (!c->bulk_in) return TB_SEL_NO_IN;
    if (!c->bulk_out) return TB_SEL_NO_OUT;
    pick(f, 1, 1, &s->in);
    pick(f, 0, 1, &s->out);
    return TB_SEL_OK;
}

static void clear(void *p, tw_u32 n)
{
    tw_u8 *b = (tw_u8 *)p;
    while (n--) *b++ = 0;
}

int tb_select(const tw_u8 *cfg, tw_u32 len, int mi, int transport, int cls,
              struct tb_selection *out)
{
    struct walk w;
    struct epcount c;
    int r, number;
    if (!out) return TB_SEL_BAD_ARG;
    clear(out, sizeof(*out));
    if (!cfg || mi > 255 || (mi < 0 && mi != TB_MI_WHOLE) || cls < TB_CLASS_ANY ||
        cls > 255 || transport < TB_TRANSPORT_HID || transport > TB_TRANSPORT_VENDOR_BULK)
        return TB_SEL_BAD_ARG;
    r = check_header(cfg, len);
    if (r) return r;
    out->num_interfaces = cfg[4];
    out->config_value = cfg[5];
    if (mi < 0 && cfg[4] != 1) return TB_SEL_MULTI_INTERFACE;
    r = walk_all(cfg, len, mi, &w);
    if (r) return r;
    out->present = (tw_u8)w.present;
    number = served_number(cfg, len, mi, &w);
    if (number < 0) return -number;
    out->whole = (tw_u8)(mi < 0);
    out->in_iad = (tw_u8)w.in_iad;
    clear(&c, sizeof(c));
    r = fill_iface(cfg, len, number, &out->ifc, &c);
    if (r) return r;
    return check_transport(out, transport, cls, &c);
}

int tb_iface_class(const tw_u8 *cfg, tw_u32 len, int mi)
{
    struct walk w;
    tw_u32 off;
    int number;
    if (!cfg || mi > 255 || (mi < 0 && mi != TB_MI_WHOLE) || check_header(cfg, len) ||
        (mi < 0 && cfg[4] != 1) || walk_all(cfg, len, mi, &w))
        return -1;
    number = served_number(cfg, len, mi, &w);
    if (number < 0) return -1;
    for (off = 9; off < len; off += cfg[off])
        if (cfg[off + 1] == D_IFACE && cfg[off + 2] == number && cfg[off + 3] == 0)
            return cfg[off + 5];
    return -1;
}

/* ---------------------------------------------------------------- start programs */

static int is_in(int kind)
{
    return kind == TB_STEP_CLASS_GET_FEATURE || kind == TB_STEP_VENDOR_IN ||
           kind == TB_STEP_CLASS_IN || kind == TB_STEP_STANDARD_IN || kind == TB_STEP_BULK_IN;
}

static int is_out(int kind)
{
    return kind == TB_STEP_CLASS_SET_FEATURE || kind == TB_STEP_VENDOR_OUT ||
           kind == TB_STEP_CLASS_OUT || kind == TB_STEP_STANDARD_OUT || kind == TB_STEP_BULK_OUT;
}

static int is_bulk(int kind)
{
    return kind == TB_STEP_BULK_IN || kind == TB_STEP_BULK_OUT;
}

static int prev_in(const struct tb_step *steps, int i)
{
    while (--i >= 0)
        if (is_in(steps[i].kind)) return i;
    return -1;
}

/* The last step of the CHECK list that starts at i. */
static int list_end(const struct tb_step *steps, int n, int i)
{
    while (i < n && steps[i].kind == TB_STEP_CHECK && (steps[i].flags & TB_SF_ALT)) i++;
    return i < n && steps[i].kind == TB_STEP_CHECK ? i : -1;
}

static int function_mode(int mode)
{
    return mode == TB_MODE_START_FUNCTION || mode == TB_MODE_RECOVERY_FUNCTION;
}

/* Section 4.4: start steps run only at a start; whole steps never on a function node. */
static int runs_in(const struct tb_step *s, int mode)
{
    if (s->replay == TB_REPLAY_WHOLE) return !function_mode(mode);
    if (s->replay == TB_REPLAY_START)
        return mode == TB_MODE_START || mode == TB_MODE_START_FUNCTION;
    return 1;
}

/* The CHECK that reads the reply of IN step i, -1 none: a later transfer ends the reply. */
static int checked_by(const struct tb_step *steps, int n, int i)
{
    int k;
    for (k = i + 1; k < n; k++) {
        if (steps[k].kind == TB_STEP_CHECK) return k;
        if (is_in(steps[k].kind) || is_out(steps[k].kind)) return -1;
    }
    return -1;
}

#define SF_ALL (TB_SF_REQUIRED | TB_SF_RETRY_STALL | TB_SF_EXACT | TB_SF_ALT | TB_SF_SELFLEN | \
                TB_SF_STALL_OK)

/* USB 2.0 section 9.3.1: bit 7 direction, bits 6-5 type (0 standard, 1 class, 2 vendor),
   bits 4-0 recipient (0 device, 1 interface, 2 endpoint). */
static int valid_step(const struct tb_step *steps, int n, int i, const struct tb_io *io,
                      const struct tb_run_result *r)
{
    const struct tb_step *s = steps + i;
    int type = (s->bmRequestType >> 5) & 3, in = (s->bmRequestType & 0x80) != 0;
    int recip = s->bmRequestType & 0x1F, want;
    if ((s->flags & ~SF_ALL) || s->replay > TB_REPLAY_WHOLE) return 0;
    if ((s->flags & TB_SF_ALT) && s->kind != TB_STEP_CHECK) return 0;
    if ((s->flags & (TB_SF_EXACT | TB_SF_SELFLEN)) && !is_in(s->kind)) return 0;
    if ((s->flags & TB_SF_STALL_OK) && !is_in(s->kind) && !is_out(s->kind)) return 0;
    if (s->keep && !is_in(s->kind)) return 0;
    switch (s->kind) {
    case TB_STEP_WAIT:
        return 1;
    case TB_STEP_CHECK: {
        int j = prev_in(steps, i), k;
        if (!s->ndata || !s->data || j < 0 || list_end(steps, n, i) < 0 ||
            steps[j].replay != s->replay || (tw_u32)s->check_offset + s->ndata > r->bufsize)
            return 0;
        /* One CHECK list per IN, so that a kept reply is handed over once, after every
           check of it has passed. */
        if (i > 0 && steps[i - 1].kind == TB_STEP_CHECK && (steps[i - 1].flags & TB_SF_ALT))
            return 1;
        for (k = j + 1; k < i; k++)
            if (steps[k].kind == TB_STEP_CHECK) return 0;
        return 1;
    }
    case TB_STEP_CLASS_SET_FEATURE:
        if (s->bRequest != 0x09 || (s->wValue >> 8) != 3 || recip != 1) return 0;
        want = 1;
        break;
    case TB_STEP_CLASS_GET_FEATURE:
        if (s->bRequest != 0x01 || (s->wValue >> 8) != 3 || recip != 1) return 0;
        want = 1;
        break;
    case TB_STEP_VENDOR_OUT:
    case TB_STEP_VENDOR_IN:
        want = 2;
        break;
    case TB_STEP_CLASS_OUT:
    case TB_STEP_CLASS_IN:
        want = 1;
        break;
    case TB_STEP_STANDARD_OUT:
    case TB_STEP_STANDARD_IN:
        want = 0;
        break;
    case TB_STEP_BULK_OUT:
    case TB_STEP_BULK_IN:
        if (!io->bulk || s->bmRequestType || s->length > r->bufsize) return 0;
        if (s->kind == TB_STEP_BULK_IN)
            return s->length && s->ndata <= s->length && (!s->ndata || s->data);
        return s->ndata == s->length && (!s->length || s->data);
    default:
        return 0;
    }
    if (type != want || in != is_in(s->kind) || recip > 2 || s->length > r->bufsize) return 0;
    /* Sections 4.4 and 5.1: a request to the device reaches every function of it, so it is
       marked whole and never sent on a function node; the standard GET_DESCRIPTOR read is
       the one device request a function node may send. */
    if (recip == 0 && s->replay != TB_REPLAY_WHOLE &&
        !(s->kind == TB_STEP_STANDARD_IN && s->bRequest == 0x06))
        return 0;
    if (in) return s->ndata <= s->length && (!s->ndata || s->data);
    return s->ndata == s->length && (!s->length || s->data);
}

static int transfer(const struct tb_step *steps, int i, const struct tb_io *io, void *ctx,
                    struct tb_run_result *r, tw_u32 *valid)
{
    const struct tb_step *s = steps + i;
    tw_u32 done = 0, k;
    int st, in = is_in(s->kind);
    /* The OUT bytes share the buffer with the reply, so any transfer ends the reply. */
    r->reply_len = 0;
    r->reply_step = -1;
    *valid = 0;
    for (k = 0; k < s->ndata; k++) r->buf[k] = s->data[k];
    if (is_bulk(s->kind))
        st = io->bulk(ctx, in, r->buf, s->length, s->timeout_ms, &done);
    else
        st = io->control(ctx, s->bmRequestType, s->bRequest, s->wValue, s->wIndex, r->buf,
                         s->length, s->timeout_ms, &done);
    if (st != TB_IO_OK) return st;
    if (!in) return done == s->length ? TB_IO_OK : TB_IO_SHORT;
    /* An IN longer than asked overran. */
    if (done > s->length) return TB_IO_ERROR;
    if ((s->flags & TB_SF_EXACT) && done < s->length) return TB_IO_SHORT;
    if ((s->flags & TB_SF_SELFLEN) && (done <= s->len_offset || r->buf[s->len_offset] != done))
        return TB_IO_SHORT;
    r->reply_len = done;
    r->reply_step = i;
    *valid = done > s->ndata ? done : s->ndata;
    return TB_IO_OK;
}

static int transfer_retried(const struct tb_step *steps, int i, const struct tb_io *io,
                            void *ctx, struct tb_run_result *r, tw_u32 *valid)
{
    const struct tb_step *s = steps + i;
    int st = transfer(steps, i, io, ctx, r, valid), tries = 0;
    while (st != TB_IO_OK && st != TB_IO_GONE && tries < s->retries &&
           (!(s->flags & TB_SF_RETRY_STALL) || st == TB_IO_STALL)) {
        tries++;
        if (s->delay_ms) io->wait(ctx, s->delay_ms);
        if (io->gone(ctx)) return TB_IO_GONE;
        st = transfer(steps, i, io, ctx, r, valid);
    }
    /* mtouch_init: tries that end on stalls alone do not fail the start. */
    if (st == TB_IO_STALL && (s->flags & TB_SF_STALL_OK)) st = TB_IO_OK;
    return st;
}

/* Hand a reply to the host's capture once nothing is left to reject it. */
static void capture(const struct tb_step *steps, int i, const struct tb_io *io, void *ctx,
                    const struct tb_run_result *r)
{
    if (steps[i].keep && io->capture && r->reply_step == i)
        io->capture(ctx, i, steps[i].keep, r->buf, r->reply_len);
}

static int matches(const struct tb_step *s, const struct tb_run_result *r, tw_u32 valid)
{
    tw_u32 k;
    if (r->reply_step < 0 || (tw_u32)s->check_offset + s->ndata > valid) return 0;
    for (k = 0; k < s->ndata; k++) {
        tw_u8 m = (tw_u8)(s->mask ? s->mask[k] : 0xFF);
        if ((r->buf[s->check_offset + k] & m) != (s->data[k] & m)) return 0;
    }
    return 1;
}

static int list_matches(const struct tb_step *steps, int i, int e,
                        const struct tb_run_result *r, tw_u32 valid)
{
    for (; i <= e; i++)
        if (matches(steps + i, r, valid)) return 1;
    return 0;
}

static int stop(struct tb_run_result *r, int status, int step, int io_status)
{
    r->status = status;
    r->step = step;
    r->io_status = io_status;
    return status;
}

static void optional_failed(const struct tb_io *io, void *ctx, struct tb_run_result *r, int i,
                            int st)
{
    r->optional_failures++;
    if (i < 32) r->failed_mask |= 1UL << i;
    if (io->log) io->log(ctx, i, st);
}

int tb_run(const struct tb_step *steps, int n, int mode, const struct tb_io *io, void *ctx,
           struct tb_run_result *r)
{
    int i, st;
    tw_u32 valid = 0;
    if (!r) return TB_RUN_BAD_STEP;
    r->status = TB_RUN_OK;
    r->step = -1;
    r->io_status = TB_IO_OK;
    r->reply_len = 0;
    r->reply_step = -1;
    r->optional_failures = 0;
    r->skipped_whole = 0;
    r->failed_mask = 0;
    if (n < 0 || (n && !steps) || !io || !io->control || !io->wait || !io->gone ||
        (!r->buf && r->bufsize) || mode < TB_MODE_START || mode > TB_MODE_START_FUNCTION)
        return stop(r, TB_RUN_BAD_STEP, -1, TB_IO_OK);
    /* A program that cannot run as written sends nothing. A required whole step means the
       profile is not admitted on a function node (section 4.4). */
    for (i = 0; i < n; i++)
        if (!valid_step(steps, n, i, io, r) ||
            (function_mode(mode) && steps[i].replay == TB_REPLAY_WHOLE &&
             (steps[i].flags & TB_SF_REQUIRED)))
            return stop(r, TB_RUN_BAD_STEP, i, TB_IO_OK);
    for (i = 0; i < n; i++) {
        const struct tb_step *s = steps + i;
        int last = s->kind == TB_STEP_CHECK ? list_end(steps, n, i) : i;
        if (!runs_in(s, mode)) {
            /* Section 4.4: a function node leaves device requests out. */
            if (s->replay == TB_REPLAY_WHOLE) {
                r->skipped_whole++;
                if (io->log) io->log(ctx, i, TB_IO_SKIPPED);
            }
            i = last;
            continue;
        }
        if (io->gone(ctx)) return stop(r, TB_RUN_GONE, i, TB_IO_GONE);
        if (s->kind == TB_STEP_WAIT) {
            io->wait(ctx, s->delay_ms);
            /* A device that left during the wait is not reported as started. */
            if (io->gone(ctx)) return stop(r, TB_RUN_GONE, i, TB_IO_GONE);
            continue;
        }
        if (s->kind == TB_STEP_CHECK) {
            int ok = list_matches(steps, i, last, r, valid), tries = 0;
            while (!ok && tries < s->retries) {
                int j = prev_in(steps, i), k;
                k = j > 0 && is_out(steps[j - 1].kind) && runs_in(steps + j - 1, mode) ?
                    j - 1 : j;
                tries++;
                if (s->delay_ms) io->wait(ctx, s->delay_ms);
                if (io->gone(ctx)) return stop(r, TB_RUN_GONE, i, TB_IO_GONE);
                /* As wacom_set_device_mode retries: a failed transfer counts as a miss. */
                for (st = TB_IO_OK; k <= j && st == TB_IO_OK; k++) {
                    st = transfer_retried(steps, k, io, ctx, r, &valid);
                    if (st == TB_IO_GONE) return stop(r, TB_RUN_GONE, k, st);
                }
                ok = st == TB_IO_OK && list_matches(steps, i, last, r, valid);
            }
            if (!ok) {
                if (s->flags & TB_SF_REQUIRED)
                    return stop(r, TB_RUN_MISMATCH, i, TB_IO_MISMATCH);
                optional_failed(io, ctx, r, i, TB_IO_MISMATCH);
            } else {
                capture(steps, prev_in(steps, i), io, ctx, r);
            }
            i = last;
            continue;
        }
        st = transfer_retried(steps, i, io, ctx, r, &valid);
        if (st == TB_IO_GONE) return stop(r, TB_RUN_GONE, i, st);
        if (st != TB_IO_OK) {
            if (s->flags & TB_SF_REQUIRED) return stop(r, TB_RUN_FAILED, i, st);
            optional_failed(io, ctx, r, i, st);
        } else if (checked_by(steps, n, i) < 0) {
            capture(steps, i, io, ctx, r);
        }
    }
    return TB_RUN_OK;
}

/* Every report id, so that a CHECK of an id byte has bytes that outlive the caller. */
static const tw_u8 report_ids[256] = {
#define R16(b) b, b + 1, b + 2, b + 3, b + 4, b + 5, b + 6, b + 7, \
               b + 8, b + 9, b + 10, b + 11, b + 12, b + 13, b + 14, b + 15
    R16(0x00), R16(0x10), R16(0x20), R16(0x30), R16(0x40), R16(0x50), R16(0x60), R16(0x70),
    R16(0x80), R16(0x90), R16(0xA0), R16(0xB0), R16(0xC0), R16(0xD0), R16(0xE0), R16(0xF0)
#undef R16
};

static void feature(struct tb_step *s, int kind, tw_u8 iface, const tw_u8 *data, tw_u16 len,
                    tw_u8 id)
{
    clear(s, sizeof(*s));
    s->kind = (tw_u8)kind;
    s->bmRequestType = (tw_u8)(kind == TB_STEP_CLASS_SET_FEATURE ? 0x21 : 0xA1);  /* class, interface */
    s->bRequest = (tw_u8)(kind == TB_STEP_CLASS_SET_FEATURE ? 0x09 : 0x01); /* SET_ / GET_REPORT */
    s->wValue = (tw_u16)(0x0300 | id);
    s->wIndex = iface;
    s->length = len;
    s->ndata = (tw_u16)(kind == TB_STEP_CLASS_SET_FEATURE ? len : 0);
    s->data = kind == TB_STEP_CLASS_SET_FEATURE ? data : NULL;
}

int tb_hid_program(struct tb_step *steps, int max, tw_u8 iface,
                   const tw_u8 *mode, tw_u16 mode_len, tw_u8 mode_id,
                   const tw_u8 *sel, tw_u16 sel_len, tw_u8 sel_id,
                   tw_u16 ccm_len, tw_u8 ccm_id, int ccm_check_id)
{
    int n = 1 + (mode_len ? 1 : 0) + (sel_len ? 1 : 0) + (ccm_len ? 1 : 0) +
            (ccm_len && ccm_check_id ? 1 : 0);
    struct tb_step *s = steps;
    if (!steps || max < n || (mode_len && !mode) || (sel_len && !sel)) return -1;
    if (mode_len) {
        feature(s, TB_STEP_CLASS_SET_FEATURE, iface, mode, mode_len, mode_id);
        /* ProgramInput: one retry, 75 ms later; a panel just resumed can refuse the first. */
        s->retries = 1;
        s->delay_ms = 75;
        s->replay = TB_REPLAY_ALWAYS;
        s++;
    }
    if (sel_len) {
        feature(s, TB_STEP_CLASS_SET_FEATURE, iface, sel, sel_len, sel_id);
        s->replay = TB_REPLAY_ALWAYS;
        s++;
    }
    clear(s, sizeof(*s));
    s->kind = TB_STEP_CLASS_OUT;
    s->bmRequestType = 0x21;
    s->bRequest = 0x0A;             /* SET_IDLE, duration 0, all reports */
    s->wIndex = iface;
    s->replay = TB_REPLAY_ALWAYS;
    s++;
    if (ccm_len) {
        /* Start reads the maximum after the program, once, as release 1 does. */
        feature(s, TB_STEP_CLASS_GET_FEATURE, iface, NULL, ccm_len, ccm_id);
        s->flags = TB_SF_EXACT;
        s->keep = TB_KEEP_CCM;
        s->replay = TB_REPLAY_START;
        s++;
        if (ccm_check_id) {
            clear(s, sizeof(*s));
            s->kind = TB_STEP_CHECK;
            s->ndata = 1;
            s->data = report_ids + ccm_id;
            s->replay = TB_REPLAY_START;
        }
    }
    return n;
}
