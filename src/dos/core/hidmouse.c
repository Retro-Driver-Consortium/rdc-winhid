/* hidmouse.c - HID mouse, tablet and touch screen input for pointers on transports other
   than USB (HID over I2C). A report descriptor walk (HID 1.11, the HID Usage Tables) finds
   the Generic Desktop Mouse and Pointer and the Digitizer collections: buttons 1-5, X and Y
   relative or absolute, the wheel, AC Pan, the digitizer tip switch as button 1 and barrel
   and eraser as button 2. Reports come out in WINUSB's conventions: buttons bit 0 left ..
   bit 4 forward, dz positive away from the user, absolute positions 0..65535, delivered by
   plat_mouse or plat_mouse_abs. */
#include "usb.h"
#include "hidtrace.h"
#include "i2cbus.h"
#include "hidwalk.h"

struct hidfield { s16 off; u16 size; u8 sign; u8 abs; s32 lmin, lmax; };

struct mouselayout {
    u8 repid;
    struct hidfield bx[5], fx, fy, fw, fp;
    struct hidfield b2;             /* barrel and eraser: two fields, one button 2 */
    u8 nbtn;
};

struct hiddev {
    void (*sink)(void *, int, int, int, int, int, int);
    void *sink_ctx;
    struct mouselayout digitizer, mouse;
    const struct mouselayout *active, *alternate;
    const struct mouselayout *fallback;
};

static void init_layout(struct mouselayout *m)
{
    int i;
    m->fx.off = m->fy.off = m->fw.off = m->fp.off = m->b2.off = -1;
    for (i = 0; i < 5; i++) m->bx[i].off = -1;
}

static s32 getbits(const u8 *d, u32 len, const struct hidfield *f)
{
    hid_u32 bit, size, value;
    if (!f->size || f->off < 0) return 0;
    bit = (hid_u32)f->off;
    size = f->size > 32 ? 32 : f->size;
    if (bit / 8 >= len) return 0;
    /* A short report contributes the low bits that actually arrived. */
    if ((bit + size - 1) / 8 >= len) size = len * 8 - bit;
    value = GetBits(d, len, bit, size);
    if (f->sign && f->size < 32 && (value & (1UL << (f->size - 1))))
        value |= ~0UL << f->size;
    return (s32)value;
}

struct mouse_globals {
    hid_u32 page, size, count, lmax;
    hid_s32 lmin;
    u8 id;
};

struct mouse_usages {
    hid_u32 list[16], min;
    unsigned count;
};

static void mouse_item(struct mouselayout *m, int *idset, const struct mouse_globals *g,
                       const struct mouse_usages *usages, hid_u32 off, hid_u32 flags);

static void parse_mouse(struct hiddev *h, const u8 *p, int n)
{
    struct mouse_globals g, stack[8];
    struct mouse_usages usages;
    struct mouselayout *layouts[2], *open = NULL;
    /* Composite devices can use any ID. Only Input consumes pointer bits. */
    u16 offsets[256];
    unsigned depth = 0, sp = 0, skipped = 0;
    int declared = 0, closed = 0, idset = 0, pos = 0, slot;

    init_layout(&h->digitizer);
    init_layout(&h->mouse);
    memset(&g, 0, sizeof(g));
    memset(&usages, 0, sizeof(usages));
    memset(offsets, 0, sizeof(offsets));
    while (pos < n) {
        u8 prefix = p[pos];
        unsigned size = prefix & 3, type = (prefix >> 2) & 3, tag = prefix >> 4;
        hid_u32 data = 0;
        unsigned i;

        /* Use the HID 1.11 sections 6.2.2.2-3 lengths to keep item payloads opaque. */
        if (prefix == 0xFE) {
            if (n - pos < 3 || p[pos + 1] > n - pos - 3) break;
            pos += 3 + p[pos + 1];
            continue;
        }
        if (size == 3) size = 4;
        if (size > (unsigned)(n - pos - 1)) break;
        for (i = 0; i < size; i++) data |= (hid_u32)p[pos + 1 + i] << (8 * i);

        if (type == 1) {
            switch (tag) {
            case 0: g.page = data; break;
            case 1:
                if (size == 1) g.lmin = (s8)(u8)data;
                else if (size == 2) g.lmin = (s16)(u16)data;
                else g.lmin = (hid_s32)data;
                break;
            case 2: g.lmax = data; break;
            case 7: g.size = data; break;
            case 8:
                g.id = (u8)data;
                break;
            case 9: g.count = data; break;
            case 0xA:
                if (sp < 8) stack[sp++] = g;
                else if (declared && !open) goto choose_layouts;
                else skipped++;
                break;
            case 0xB:
                if (skipped) skipped--;
                else if (sp) g = stack[--sp];
                else if (declared && !open) goto choose_layouts;
                break;
            }
            if (g.size > 0xFFFFUL || (tag == 8 && (!data || data > 0xFF))) break;
        } else if (type == 2) {
            hid_u32 usage = size == 4 ? data : (g.page << 16) | data;
            if (tag == 0 && usages.count < 16) usages.list[usages.count++] = usage;
            else if (tag == 1) usages.min = usage;
        } else if (type == 0) {
            if (tag == 0xA) {
                struct mouselayout *m = NULL;
                depth++;
                if (!open && data == 1 && usages.count) {
                    hid_u32 usage = usages.list[0];
                    if (usage == 0x00010002UL || usage == 0x00010001UL)
                        m = &h->mouse;
                    else if (usage == 0x000D0001UL || usage == 0x000D0002UL ||
                             usage == 0x000D0004UL)
                        m = &h->digitizer;
                    if (m && (!declared || m != layouts[0])) {
                        layouts[declared++] = open = m;
                        idset = 0;
                    }
                }
            } else if (tag == 0xC) {
                if (!depth) break;
                if (--depth == 0 && open) {
                    open = NULL;
                    if (++closed == 2) break;
                }
            } else if (tag == 8 && g.count) {
                hid_u32 off = offsets[g.id], last, next;
                if (g.count > 0xFFFFUL) break;
                last = off + (g.count - 1) * g.size;
                if (last > 0x7FFFUL) break;
                if (open && g.size && !(data & 1) && (usages.count || usages.min))
                    mouse_item(open, &idset, &g, &usages, off, data);
                /* Saturate once no later field can fit in hidfield.off. */
                next = last + g.size;
                offsets[g.id] = (u16)(next > 0x8000UL ? 0x8000UL : next);
            }
            usages.count = 0;
            usages.min = 0;
        }
        pos += 1 + (int)size;
    }

choose_layouts:
    for (slot = 0; slot < declared; slot++) {
        const struct mouselayout *m = layouts[slot];

        /* Keep the legacy first layout if the descriptor ends after its axes. */
        if (slot > 0 && slot >= closed) break;
        if (m->fx.off < 0 || m->fy.off < 0) continue;
        if (m == &h->mouse) h->fallback = m;
        if (!h->active) h->active = m;
        else if (h->active->repid && m->repid && h->active->repid != m->repid)
            h->alternate = m;
    }
}

static void mouse_item(struct mouselayout *m, int *idset, const struct mouse_globals *g,
                       const struct mouse_usages *usages, hid_u32 off, hid_u32 flags)
{
    hid_u32 f;

    for (f = 0; f < g->count; f++) {
        hid_u32 u;
        struct hidfield fld;

        /* Preserve the pointer's explicit-list precedence and open range. */
        if (usages->count)
            u = usages->list[f < usages->count ? f : usages->count - 1];
        else
            u = usages->min + f;
        if (!u) continue;
        if (!*idset) {
            m->repid = g->id;
            *idset = 1;
        }
        if (g->id != m->repid) break;

        fld.off = (s16)(off + f * g->size);
        fld.size = (u16)g->size;
        fld.sign = g->lmin < 0;
        fld.abs = !(flags & 4);
        fld.lmin = (s32)g->lmin;
        fld.lmax = (s32)g->lmax;
        if ((u >> 16) == 9 && (u & 0xFFFF) >= 1 && (u & 0xFFFF) <= 5) {
            m->bx[(u & 0xFFFF) - 1] = fld;
            if ((int)(u & 0xFFFF) > m->nbtn) m->nbtn = (u8)(u & 0xFFFF);
        } else if (u == 0x000D0042UL && m->bx[0].off < 0) {     /* tip switch */
            m->bx[0] = fld;
            if (m->nbtn < 1) m->nbtn = 1;
        } else if (u == 0x000D0044UL || u == 0x000D0045UL) { /* barrel, eraser: button 2 */
            if (m->bx[1].off < 0) m->bx[1] = fld;
            else m->b2 = fld;
            if (m->nbtn < 2) m->nbtn = 2;
        } else if (u == 0x00010030UL && m->fx.off < 0) {
            if (!fld.abs && fld.size < 32) fld.sign = 1;
            m->fx = fld;
        } else if (u == 0x00010031UL && m->fy.off < 0) {
            if (!fld.abs) fld.sign = 1;
            m->fy = fld;
        } else if (u == 0x00010038UL) {
            fld.sign = 1;
            m->fw = fld;
        } else if (u == 0x000C0238UL) {
            fld.sign = 1;
            m->fp = fld;
        }
    }
}

static int normalize_axis(s32 value, const struct hidfield *f)
{
    u32 range = 32767UL, pos = 0;

    if (f->sign ? f->lmax > f->lmin : (u32)f->lmax > (u32)f->lmin)
        range = (u32)f->lmax - (u32)f->lmin;
    if (f->sign ? value > f->lmin : (u32)value > (u32)f->lmin)
        pos = (u32)value - (u32)f->lmin;
    if (pos > range) pos = range;
    /* Shift both operands until multiplying by 65535 fits in 32 bits. */
    while (range > 0xFFFFUL) {
        range >>= 1;
        pos >>= 1;
    }
    return (int)(pos * 65535UL / range);
}

static int mouse_report(struct hiddev *h, const u8 *r, u32 len)
{
    const struct mouselayout *m = h->active;
    int b = 0, i;
    s32 dx, dy, dw = 0, dp = 0;
    if (!len) return 0;
    if (m->repid) {
        if (r[0] != m->repid) {
            m = h->alternate;
            if (!m || r[0] != m->repid) return 0;
        }
        r++;
        len--;
    }
    for (i = 0; i < m->nbtn && i < 5; i++)
        if (getbits(r, len, &m->bx[i])) b |= 1 << i;
    if (m->b2.off >= 0 && getbits(r, len, &m->b2)) b |= 2;   /* barrel and eraser share button 2 */
    dx = getbits(r, len, &m->fx);
    dy = getbits(r, len, &m->fy);
    dw = getbits(r, len, &m->fw);
    dp = getbits(r, len, &m->fp);
    if (m->fx.abs && m->fy.abs) {
        int x = normalize_axis(dx, &m->fx);
        int y = normalize_axis(dy, &m->fy);
        if (h->sink) h->sink(h->sink_ctx, 1, x, y, (int)dw, (int)dp, b);
        else plat_mouse_abs(x, y, (int)dw, (int)dp, b);
    } else if (h->sink) {
        h->sink(h->sink_ctx, 0, (int)dx, (int)dy, (int)dw, (int)dp, b);
    } else {
        plat_mouse((int)dx, (int)dy, (int)dw, (int)dp, b);
    }
    return 1;
}

struct hiddev *hid_mouse_new_checked(const u8 *rd, int n, int *nomem)
{
    struct hiddev *h = kmalloc(sizeof(*h));
    const struct mouselayout *m;
    if (nomem) *nomem = !h;
    if (!h) return NULL;
    memset(h, 0, sizeof(*h));
    parse_mouse(h, rd, n);
    if (!h->active) {
        kfree(h);
        return NULL;
    }
    for (m = h->active; m; m = m == h->active ? h->alternate : NULL) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "hidmouse: %s, %d buttons%s\n",
                      m->fx.abs ? "tablet / touch screen" : "mouse", m->nbtn,
                      m->fw.off >= 0 ? ", wheel" : ""));
    }
    return h;
}

struct hiddev *hid_mouse_new(const u8 *rd, int n)
{
    return hid_mouse_new_checked(rd, n, NULL);
}

void hid_mouse_input(struct hiddev *h, const u8 *r, u32 len)
{
    mouse_report(h, r, len);
}

void hid_mouse_set_sink(struct hiddev *h, void (*sink)(void *, int, int, int, int, int, int), void *ctx)
{
    h->sink = sink;
    h->sink_ctx = ctx;
}

void hid_mouse_release_buttons(struct hiddev *h)
{
    if (h->sink) h->sink(h->sink_ctx, 0, 0, 0, 0, 0, 0);
    else plat_mouse(0, 0, 0, 0, 0);
}

#if defined(PKG_HID) || defined(TEST_VXD_ENTRY)
int hid_mouse_report_id(const struct hiddev *h)
{
    return h->active->repid;
}

int hid_mouse_input_checked(struct hiddev *h, const u8 *r, u32 len)
{
    return mouse_report(h, r, len);
}
#endif

/* the report id of the first Generic Desktop Mouse or Pointer application collection (it may follow a
   touch screen collection), 0 when there is none or its reports carry no id (i2c.c: a device in touch mode that reports through
   its mouse collection has lost the mode; reports of a digitizer collection are touch reports) */
int hid_mouse_fallback_id(const struct hiddev *h)
{
    return h->fallback ? h->fallback->repid : 0;
}

void hid_mouse_use_fallback(struct hiddev *h)
{
    if (h && h->fallback) {
        h->active = h->fallback;
        h->alternate = NULL;
    }
}

void hid_mouse_free(struct hiddev *h)
{
    if (h) kfree(h);
}
