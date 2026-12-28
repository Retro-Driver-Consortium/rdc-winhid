/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "hiddump.h"

/* HID 1.11, sections 6.2.2 and 6.2.2.4 to 6.2.2.8.
 * HID Usage Tables: Generic Desktop, Button, Consumer and Digitizers pages. */
struct usage_name {
    rdch_u16 id;
    const char RDCH_FARDATA *name;
};

static const struct usage_name RDCH_FARDATA desktop[] = {
    {1,"Pointer"},{2,"Mouse"},{4,"Joystick"},{5,"Game Pad"},{6,"Keyboard"},
    {7,"Keypad"},{8,"Multi-axis Controller"},{0x30,"X"},{0x31,"Y"},{0x32,"Z"},
    {0x33,"Rx"},{0x34,"Ry"},{0x35,"Rz"},{0x36,"Slider"},{0x37,"Dial"},
    {0x38,"Wheel"},{0x39,"Hat Switch"},{0x3a,"Counted Buffer"},
    {0x3b,"Byte Count"},{0x3c,"Motion Wakeup"},{0x3d,"Start"},{0x3e,"Select"},
    {0x80,"System Control"},{0x81,"System Power Down"},{0x82,"System Sleep"},
    {0x83,"System Wake Up"},{0x84,"System Context Menu"},{0x85,"System Main Menu"},
    {0x86,"System App Menu"},{0x87,"System Menu Help"},{0x88,"System Menu Exit"},
    {0x89,"System Menu Select"},{0x8a,"System Menu Right"},{0x8b,"System Menu Left"},
    {0x8c,"System Menu Up"},{0x8d,"System Menu Down"},
    {0x8e,"System Cold Restart"},{0x8f,"System Warm Restart"},
    {0x90,"D-pad Up"},{0x91,"D-pad Down"},{0x92,"D-pad Right"},{0x93,"D-pad Left"},
    {0,0}
};
static const struct usage_name RDCH_FARDATA digitizers[] = {
    {1,"Digitizer"},{2,"Pen"},{3,"Light Pen"},{4,"Touch Screen"},{5,"Touch Pad"},
    {6,"Whiteboard"},{0x20,"Stylus"},{0x21,"Puck"},{0x22,"Finger"},
    {0x30,"Tip Pressure"},{0x31,"Barrel Pressure"},{0x32,"In Range"},
    {0x33,"Touch"},{0x34,"Untouch"},{0x35,"Tap"},{0x36,"Quality"},
    {0x37,"Data Valid"},{0x38,"Transducer Index"},{0x39,"Tablet Function Keys"},
    {0x3a,"Program Change Keys"},{0x3b,"Battery Strength"},{0x3c,"Invert"},
    {0x3d,"X Tilt"},{0x3e,"Y Tilt"},{0x3f,"Azimuth"},{0x40,"Altitude"},
    {0x41,"Twist"},{0x42,"Tip Switch"},{0x43,"Secondary Tip Switch"},
    {0x44,"Barrel Switch"},{0x45,"Eraser"},{0x46,"Tablet Pick"},
    {0x47,"Confidence"},{0x48,"Width"},{0x49,"Height"},{0x51,"Contact Identifier"},
    {0x52,"Device Mode"},{0x53,"Device Identifier"},{0x54,"Contact Count"},
    {0x55,"Contact Count Maximum"},{0x56,"Scan Time"},{0x57,"Surface Switch"},
    {0x58,"Button Switch"},{0x59,"Pad Type"},{0x5a,"Secondary Barrel Switch"},
    {0,0}
};
static const struct usage_name RDCH_FARDATA consumer[] = {
    {1,"Consumer Control"},{2,"Numeric Key Pad"},{0x238,"AC Pan"},
    {0x22d,"AC Zoom In"},{0x22e,"AC Zoom Out"},{0x22f,"AC Zoom"},
    {0x233,"AC Scroll Up"},{0x234,"AC Scroll Down"},{0x235,"AC Scroll"},
    {0,0}
};
static const char RDCH_FARDATA *const RDCH_FARDATA main_names[16] = {
    0,0,0,0,0,0,0,0,"Input","Output","Collection","Feature","End Collection",0,0,0
};
static const char RDCH_FARDATA *const RDCH_FARDATA global_names[16] = {
    "Usage Page","Logical Minimum","Logical Maximum","Physical Minimum",
    "Physical Maximum","Unit Exponent","Unit","Report Size","Report ID",
    "Report Count","Push","Pop",0,0,0,0
};
static const char RDCH_FARDATA *const RDCH_FARDATA local_names[16] = {
    "Usage","Usage Minimum","Usage Maximum","Designator Index","Designator Minimum",
    "Designator Maximum",0,"String Index","String Minimum","String Maximum","Delimiter",0,0,0,0,0
};
static const char RDCH_FARDATA *const RDCH_FARDATA report_names[] = {
    "Input","Output","Feature"
};
static const char RDCH_FARDATA *const RDCH_FARDATA collection_names[] = {
    "Physical","Application","Logical","Report","Named Array","Usage Switch","Usage Modifier"
};

static void clear(void *p, unsigned n)
{
    rdch_u8 *b = p;
    while (n--) *b++ = 0;
}

static void fault(struct rdch_hid *h, const struct hid_walk *w,
                  unsigned kind, unsigned where)
{
    if (!w->replay && h->fault_at[kind] == UINT_MAX) h->fault_at[kind] = where;
}

static void bound(struct rdch_hid *h, struct hid_walk *w, unsigned kind, unsigned off)
{
    fault(h, w, kind, off);
    w->stopped = 1;
}

static void suffix_hex(struct rdch_out *o, rdch_u32 n, unsigned width)
{
    rdch_out_hex(o, n, width);
    rdch_out_text(o, "h");
}

static void value(struct rdch_out *o, rdch_u32 n, int sign)
{
    if (sign && n > 0x7fffffffUL) {
        rdch_out_text(o, "-");
        n = (rdch_u32)0 - n;
    }
    rdch_out_number(o, n);
}

static const char RDCH_FARDATA *page_name(unsigned page)
{
    switch (page) {
    case 1: return "Generic Desktop";
    case 7: return "Keyboard/Keypad";
    case 9: return "Button";
    case 12: return "Consumer";
    case 13: return "Digitizers";
    default: return 0;
    }
}

static void page_text(struct rdch_out *o, unsigned page)
{
    const char RDCH_FARDATA *name = page_name(page);
    if (page >= 0xff00U) {
        rdch_out_text(o, "Vendor ");
        suffix_hex(o, page, 4);
    } else {
        suffix_hex(o, page, page > 255 ? 4 : 2);
        if (name) {
            rdch_out_text(o, " ");
            rdch_out_text(o, name);
        }
    }
}

static void usage_text(struct rdch_out *o, rdch_u32 code)
{
    const struct usage_name RDCH_FARDATA *entry = 0;
    unsigned page = (unsigned)(code >> 16), id = (rdch_u16)code;
    page_text(o, page);
    rdch_out_text(o, ":");
    suffix_hex(o, id, id > 255 ? 4 : 2);
    switch (page) {
    case 1: entry = desktop; break;
    case 12: entry = consumer; break;
    case 13: entry = digitizers; break;
    }
    if (entry) {
        while (entry->name && entry->id != id) ++entry;
        if (entry->name) {
            rdch_out_text(o, " ");
            rdch_out_text(o, entry->name);
        }
    } else if (page == 9 && id) {
        rdch_out_text(o, " Button ");
        rdch_out_number(o, id);
    }
}

static int overlaps(unsigned lo, unsigned hi, unsigned start, unsigned end)
{
    return lo <= end && hi >= start;
}

static int sensitive(rdch_u32 low, rdch_u32 high)
{
    unsigned page = (unsigned)(low >> 16);
    unsigned lo = (rdch_u16)low, hi = (rdch_u16)high;
    if (page != (unsigned)(high >> 16) || lo > hi) return 1;
    return page == 7 || page == 12 || (page == 1 &&
        (overlaps(lo, hi, 0x80, 0x8f) || overlaps(lo, hi, 0xa0, 0xb7) ||
         overlaps(lo, hi, 0xc0, 0xe2) || overlaps(lo, hi, 0x9b, 0x9b)));
}

static int contains(rdch_u32 lo, rdch_u32 hi, rdch_u32 usage)
{
    return (lo >> 16) == (hi >> 16) && lo <= usage && hi >= usage;
}

static void local_fault(struct rdch_hid *h, struct hid_walk *w, unsigned offset)
{
    fault(h, w, RDCH_HID_LOCAL, offset);
    w->local.invalid = 1;
}

static void local_item(struct rdch_hid *h, struct hid_walk *w, unsigned tag,
                       rdch_u32 usage, rdch_u32 raw, unsigned off)
{
    struct hid_local *l = &w->local;
    struct hid_usage *span;
    if (tag == 10) {
        if (raw == 1 && !l->open && !l->pending) {
            ++l->set;
            l->open = 1;
        } else if (!raw && l->open && !l->pending) l->open = 0;
        else local_fault(h, w, off);
        return;
    }
    if (tag > 2) return;
    if (!w->replay && usage >> 16 == 7) h->keyboard = 1;
    if (tag == 2) {
        if (!l->pending) {
            local_fault(h, w, off);
            return;
        }
        span = &l->usage[l->pending - 1];
        l->pending = 0;
        span->high = usage;
        if (!contains(span->low, span->high, span->low))
            local_fault(h, w, off);
        if (sensitive(span->low, span->high)) l->sensitive = 1;
        return;
    }
    if (tag == 1 && l->pending) local_fault(h, w, off);
    if (l->count == RDCH_HID_USAGES) {
        bound(h, w, RDCH_HID_LOCAL, off);
        return;
    }
    span = &l->usage[l->count++];
    span->low = span->high = usage;
    span->set = l->open ? l->set : 0;
    if (tag == 1) l->pending = l->count;
    if (sensitive(usage, usage)) l->sensitive = 1;
}

static void indent(struct rdch_out *o, unsigned depth)
{
    unsigned i;
    if (depth > 8) {
        rdch_out_text(o, "[");
        rdch_out_number(o, depth);
        rdch_out_text(o, "] ");
    }
    for (i = 0; i < depth && i < 8; ++i) rdch_out_text(o, "  ");
}

static void item_text(struct rdch_out *o, const rdch_u8 *p, unsigned off,
                      unsigned n, unsigned depth, unsigned type, unsigned tag,
                      rdch_u32 raw, rdch_u32 signed_value, rdch_u32 usage,
                      const struct hid_global *g)
{
    const char RDCH_FARDATA *name;
    unsigned i;
    rdch_out_hex(o, off, 4);
    rdch_out_text(o, " ");
    for (i = 0; i <= n; ++i) {
        rdch_out_text(o, " ");
        rdch_out_hex(o, p[i], 2);
    }
    for (; i < 5; ++i) rdch_out_text(o, "   ");
    rdch_out_text(o, "  ");
    indent(o, depth);
    name = type == 0 ? main_names[tag] : type == 1 ? global_names[tag] :
           type == 2 ? local_names[tag] : 0;
    rdch_out_text(o, name ? name : "Reserved item");
    rdch_out_text(o, " ");
    if (type == 1 && tag == 0) page_text(o, (unsigned)raw);
    else if (type == 2 && tag <= 2) usage_text(o, usage);
    else if (type == 0 && tag == 10 && raw < 7) {
        rdch_out_text(o, collection_names[(unsigned)raw]);
        rdch_out_text(o, " ");
        suffix_hex(o, raw, 2);
    } else if (type == 1 && (tag == 1 || tag == 3 ||
             (tag == 2 && g->logical_min > 0x7fffffffUL) ||
             (tag == 4 && g->physical_min > 0x7fffffffUL))) {
        value(o, signed_value, 1);
    } else if (type == 1 && tag >= 2 && tag <= 4) value(o, raw, 0);
    else if (type == 1 && tag == 5) value(o, (raw & 8) ?
              (raw & 15) - (rdch_u32)16 : raw & 15, 1);
    else suffix_hex(o, raw, n ? 2 * n : 2);
    rdch_out_text(o, "\r\n");
}

static void collection(struct rdch_hid *h, struct hid_walk *w, unsigned kind,
                       unsigned offset)
{
    rdch_u32 usage = w->local.count ? w->local.usage[0].low : 0;
    unsigned i;
    ++w->epoch;
    if (!w->replay && !w->depth) {
        if (kind != 1 || !w->local.count || w->local.count != 1 ||
            w->local.usage[0].high != usage || !(usage >> 16) || !(usage & 0xffffUL) ||
            h->roots == RDCH_HID_APPS)
            h->invalid_roots = 1;
        else h->root_usage[h->roots++] = usage;
    }
    if (w->depth == RDCH_HID_DEPTH) bound(h, w, RDCH_HID_DEPTH_LIMIT, offset);
    if (w->depth < RDCH_HID_DEPTH) {
        w->path[w->depth].usage = usage;
        w->path[w->depth].kind = kind;
        w->path[w->depth].sensitive = w->local.sensitive;
        w->path[w->depth].app = 0;
        w->path[w->depth].finger_id = 256;
        if (kind == 1)
            for (i = 0; i < w->local.count; ++i)
                if (contains(w->local.usage[i].low, w->local.usage[i].high, 0x00010006UL) ||
                    contains(w->local.usage[i].low, w->local.usage[i].high, 0x00010007UL))
                {
                    w->path[w->depth].sensitive = 1;
                    if (!w->replay) h->keyboard = 1;
                }
    }
    ++w->depth;
    if (w->replay || w->stopped) return;
    if (kind == 1) {
        if (h->apps == RDCH_HID_APPS) {
            bound(h, w, RDCH_HID_APP_LIMIT, offset);
            return;
        }
        h->app[h->apps].usage = usage;
        w->path[w->depth - 1].app = ++h->apps;
    }
    if (kind == 1 && (usage >> 16) == 13) {
        h->digitizer = 1;
        if (usage == 0x000d0002UL) h->pen = 1;
    }
    if ((kind == 2 && (usage == 0x000d0020UL || usage == 0x000d0022UL)) ||
        (kind == 0 && usage == 0x000d0020UL)) {
        for (i = w->depth - 1; i; --i) {
            if (w->path[i - 1].kind != 1) continue;
            if ((w->path[i - 1].usage >> 16) == 13) {
                if (kind == 2) {
                    ++h->contacts;
                    if (usage == 0x000d0022UL)
                        ++h->app[w->path[i - 1].app - 1].fingers;
                } else ++h->physical_styli;
            }
            break;
        }
    }
    if ((usage >> 16) >= 0xff00UL) {
        for (i = 0; i < h->vendor_count; ++i)
            if (h->vendors[i] == usage) return;
        if (h->vendor_count < RDCH_HID_FIELDS) h->vendors[h->vendor_count++] = usage;
    }
}

static void global_item(struct rdch_hid *h, struct hid_walk *w, unsigned tag,
                        rdch_u32 raw, rdch_u32 sv, unsigned offset)
{
    struct hid_global *g = &w->global;
    switch (tag) {
    case 0: g->page = raw & 0xffffUL; break;
    case 1: g->logical_min = sv; break;
    case 2: g->logical_max = g->logical_min > 0x7fffffffUL ? sv : raw; break;
    case 3: g->physical_min = sv; break;
    case 4: g->physical_max = g->physical_min > 0x7fffffffUL ? sv : raw; break;
    case 5: g->unit_exp = (raw & 8) ? (raw & 15) - (rdch_u32)16 : raw & 15; break;
    case 6: g->unit = raw; break;
    case 7: g->size = raw; break;
    case 8:
        g->id = (unsigned)raw;
        if (!w->replay) h->ids_used = 1;
        break;
    case 9: g->count = raw; break;
    case 10:
        if (w->push < RDCH_HID_PUSH) w->pushed[w->push] = *g;
        else if (w->push == RDCH_HID_PUSH) bound(h, w, RDCH_HID_PUSH_LIMIT, offset);
        ++w->push;
        break;
    case 11:
        if (!w->push) fault(h, w, RDCH_HID_POP, offset);
        else if (--w->push < RDCH_HID_PUSH) *g = w->pushed[w->push];
        break;
    }
}

static void number(struct rdch_out *o, const char *label, rdch_u32 n, int sign)
{
    rdch_out_text(o, label);
    value(o, n, sign);
}

/* Each adjacent alternative starts at the same element. Once the
 * alternatives end, common usages resume after the longest alternative. */
struct usage_position {
    rdch_u32 next, base, end;
    unsigned set;
};

static rdch_u32 usage_position(struct usage_position *pos,
                              const struct hid_usage *span, rdch_u32 width)
{
    rdch_u32 first;
    if (span->set != pos->set) {
        if (!pos->set) pos->base = pos->end = pos->next;
        pos->next = span->set ? pos->base : pos->end;
        pos->set = span->set;
    }
    first = pos->next;
    pos->next += width;
    if (pos->next > pos->end) pos->end = pos->next;
    return first;
}

static void field_text(struct rdch_out *o, struct hid_walk *w, unsigned offset,
                       rdch_u32 flags)
{
    const struct hid_global *g = &w->global;
    const struct hid_local *l = &w->local;
    unsigned i;
    if (w->last_epoch != w->epoch) {
        rdch_out_text(o, "  ");
        for (i = 0; i < w->depth; ++i) {
            if (i) rdch_out_text(o, " > ");
            usage_text(o, w->path[i].usage);
        }
        rdch_out_text(o, "\r\n");
        w->last_epoch = w->epoch;
    }
    number(o, "    Bit ", offset, 0);
    number(o, ", size ", g->size, 0);
    number(o, ", count ", g->count, 0);
    if (l->count) {
        struct usage_position pos = {0,0,0,0};
        rdch_u32 left;
        unsigned set = 0;
        int associated = 0;
        rdch_out_text(o, ", usage ");
        for (i = 0; i < l->count; ++i) {
            const struct hid_usage *span = &l->usage[i];
            rdch_u32 high = span->high, width = high >= span->low ? high - span->low + 1 : 0;
            rdch_u32 first = usage_position(&pos, span, width);
            int assign = !(flags & 2) || first < g->count;
            left = first < g->count ? g->count - first : 0;
            if (i) rdch_out_text(o, set && span->set && set != span->set ? " / " : ", ");
            if (span->set && span->set != set) rdch_out_text(o, "{");
            if (!assign) rdch_out_text(o, "(");
            if ((flags & 2) && assign) {
                if (width > left) {
                    width = left;
                    high = span->low + width - 1;
                }
                associated = 1;
            }
            usage_text(o, span->low);
            if (high != span->low) {
                rdch_out_text(o, " .. ");
                usage_text(o, high);
            }
            if (!assign) rdch_out_text(o, ")");
            else if (high != span->high) {
                rdch_out_text(o, " (through ");
                usage_text(o, span->high);
                rdch_out_text(o, ")");
            }
            set = span->set;
            if (set && (i + 1 == l->count || l->usage[i + 1].set != set))
                rdch_out_text(o, "}");
        }
        left = g->count > pos.end ? g->count - pos.end : 0;
        if ((flags & 2) && left && associated) {
            number(o, " (last usage repeats ", left, 0);
            rdch_out_text(o, ")");
        }
    }
    rdch_out_text(o, "\r\n");
    number(o, "      Logical ", g->logical_min, 1);
    number(o, "..", g->logical_max, g->logical_min > 0x7fffffffUL);
    if (!g->physical_min && !g->physical_max) {
        number(o, ", physical ", g->logical_min, 1);
        number(o, "..", g->logical_max, g->logical_min > 0x7fffffffUL);
    } else {
        number(o, ", physical ", g->physical_min, 1);
        number(o, "..", g->physical_max, g->physical_min > 0x7fffffffUL);
    }
    rdch_out_text(o, ", unit ");
    suffix_hex(o, g->unit, 8);
    number(o, ", exponent ", g->unit_exp, 1);
    rdch_out_text(o, "\r\n      ");
    rdch_out_text(o, flags & 1 ? "Constant, " : "Data, ");
    rdch_out_text(o, flags & 2 ? "Variable, " : "Array, ");
    rdch_out_text(o, flags & 4 ? "Relative" : "Absolute");
    if (flags & 0x40) rdch_out_text(o, ", Null");
    rdch_out_text(o, " (");
    suffix_hex(o, flags, 8);
    rdch_out_text(o, ")\r\n");
}

#define INPUT_SAFE 1U
#define INPUT_EXCLUDED 2U

static unsigned input_policy(const struct hid_walk *w)
{
    unsigned i, policy = 0;
    for (i = 0; i < w->depth; ++i) {
        rdch_u32 usage = w->path[i].usage;
        unsigned page = (unsigned)(usage >> 16), id = (rdch_u16)usage;
        if (w->path[i].kind != 1) continue;
        if (w->path[i].sensitive || sensitive(usage, usage) ||
            (page == 1 && (id == 6 || id == 7)))
            policy |= INPUT_EXCLUDED;
        if (page == 13 || (page == 1 && (id == 1 || id == 2))) policy |= INPUT_SAFE;
    }
    return policy;
}

static int pointer_usages(const struct hid_local *local)
{
    const struct usage_name RDCH_FARDATA *entry;
    unsigned i, page, low, high, usage;
    if (!local->count) return 0;
    for (i = 0; i < local->count; ++i) {
        page = (unsigned)(local->usage[i].low >> 16);
        low = (rdch_u16)local->usage[i].low;
        high = (rdch_u16)local->usage[i].high;
        if (page != (unsigned)(local->usage[i].high >> 16) || low > high) return 0;
        if (page == 9 && low) continue;
        if (page == 1 && low >= 0x30 && high <= 0x38) continue;
        if (page != 13) return 0;
        for (entry = digitizers; entry->name && entry->id < low; ++entry) {}
        for (usage = low; entry->name && entry->id == usage; ++entry, ++usage)
            if (usage == high) break;
        if (usage != high || !entry->name || entry->id != high) return 0;
    }
    return 1;
}

static void field_facts(struct rdch_hid_application *app, const struct hid_walk *w,
                         unsigned type, unsigned start, rdch_u32 flags)
{
    struct usage_position pos = {0,0,0,0};
    rdch_u32 first, count = w->global.count;
    unsigned j, bit;
    for (j = 0; j < w->local.count; ++j) {
        const struct hid_usage *span = &w->local.usage[j];
        rdch_u32 lo = span->low, hi = span->high;
        if (hi < lo) continue;
        first = usage_position(&pos, span, hi - lo + 1);
        if (flags & 2) {
            if (first >= count) continue;
            if (hi - lo >= count - first) hi = lo + count - first - 1;
        }
        if (type == 0 && contains(lo, hi, 0x000d0032UL))
            app->in_range[w->global.id / 8] |= (rdch_u8)(1U << (w->global.id % 8));
        if (type == 2 && contains(lo, hi, 0x000d0052UL)) app->device_mode = 1;
        if (type == 2 && contains(lo, hi, 0x000d0055UL)) {
            bit = (unsigned)(start + (w->global.id ? 8U : 0U) +
                (first + 0x000d0055UL - lo) * w->global.size);
            if (!app->contact_max) {
                app->contact_max = 1;
                app->maximum_id = (rdch_u8)w->global.id;
                app->maximum_bit = (rdch_u16)bit;
                if ((flags & 2) && w->global.size <= 32 &&
                    (span->high != 0x000d0055UL || pos.next >= count ||
                     (j + 1 < w->local.count && w->local.usage[j + 1].set == span->set)))
                    app->maximum_size = (rdch_u8)w->global.size;
            } else if (app->maximum_id != w->global.id || app->maximum_bit != bit ||
                       app->maximum_size != w->global.size) app->maximum_size = 0;
        }
    }
}

static void finger_input(struct rdch_hid_application *app, struct hid_walk *w, unsigned id)
{
    unsigned i;
    for (i = w->depth; i; --i) {
        struct hid_collection *c = &w->path[i - 1];
        if (c->kind == 1) break;
        if (c->kind != 2 || c->usage != 0x000d0022UL) continue;
        if (c->finger_id == 256) {
            c->finger_id = id;
            if (!app->finger_inputs) app->finger_id = (rdch_u16)id;
            ++app->finger_inputs;
        }
        if (app->finger_id != id) app->finger_id = 256;
        break;
    }
}

/* A Feature may carry several fields or usage alternatives under one ID. */
static int feature_field_safe(const struct hid_local *local, rdch_u32 flags)
{
    unsigned i;
    if (flags & 1) return 1; /* Constant padding. */
    if (!local->count || local->invalid || (flags & 0x100)) return 0;
    for (i = 0; i < local->count; ++i) {
        rdch_u32 usage;
        for (usage = local->usage[i].low; ; ++usage) {
            switch (usage) {
            case 0x000D0052UL: case 0x000D0055UL: case 0x000D0057UL:
            case 0x000D0058UL: case 0x000D0059UL: case 0x000D0060UL:
                break;
            default: return 0;
            }
            if (usage == local->usage[i].high) break;
        }
    }
    return 1;
}

static void binding_fields(const struct hid_walk *w, unsigned start)
{
    static const rdch_u32 usage[] = {
        0xD0042UL, 0xD0032UL, 0xD0051UL, 0x10030UL, 0x10031UL, 0xD0048UL,
        0xD0049UL, 0xD0030UL, 0xD0054UL, 0xD0056UL, 0x90001UL
    };
    struct usage_position pos = {0,0,0,0};
    unsigned i, j;
    for (i = 0; i < w->local.count; ++i) {
        const struct hid_usage *span = &w->local.usage[i];
        rdch_u32 first = usage_position(&pos, span, span->high - span->low + 1);
        for (j = 0; j < sizeof(usage) / sizeof(usage[0]); ++j) {
            rdch_u8 *field = w->binding + RDCH_SN_BIND_FIELDS + j * RDCH_SN_BIND_FIELD_SIZE;
            rdch_u32 index = first + usage[j] - span->low;
            if (contains(span->low, span->high, usage[j]) && index < w->global.count &&
                !rdch_get16(field + RDCH_SN_BIND_FIELD_BITS)) {
                rdch_put16(field + RDCH_SN_BIND_FIELD_OFFSET, (rdch_u16)(start + index * w->global.size));
                rdch_put16(field + RDCH_SN_BIND_FIELD_BITS, (rdch_u16)w->global.size);
            }
        }
    }
}

static void main_field(struct rdch_out *o, struct rdch_hid *h, struct hid_walk *w,
                       unsigned type, rdch_u32 flags, unsigned offset)
{
    unsigned id = w->global.id, i, bits, start, app = 0;
    rdch_u32 size = w->global.size, count = w->global.count;
    struct rdch_hid_report *r;
    if (w->stopped || id > 255) return;
    if (w->fields == RDCH_HID_FIELDS) {
        bound(h, w, RDCH_HID_FIELD_LIMIT, offset);
        return;
    }
    ++w->fields;
    /* The replay only emits fields through the first pass's table boundary. */
    if (w->replay && (type != w->selected_type || id != w->selected_id ||
                      w->selected_overflow)) return;
    if (!w->replay) {
        if (!type && !h->input_seen[id]) {
            h->input_seen[id] = 1;
            h->input_valid[id] = 1;
        }
        for (i = w->depth; i && w->path[i - 1].kind != 1; --i) {}
        if (!type && w->local.invalid) h->input_valid[id] = 0;
        if (!i) {
            fault(h, w, RDCH_HID_OUTSIDE, offset);
            if (!type) h->input_valid[id] = 0;
        }
        else app = w->path[i - 1].app;
        for (i = 0; i < h->reports[type] && h->report[type][i].id != id; ++i) {}
        if (i == h->reports[type]) {
            if (i == RDCH_HID_IDS) {
                bound(h, w, RDCH_HID_ID_LIMIT, offset);
                return;
            }
            h->report[type][i].id = (rdch_u8)id;
            ++h->reports[type];
        }
        h->input_policy[id] |= (rdch_u8)(input_policy(w) &
            (type == 0 ? (INPUT_SAFE | INPUT_EXCLUDED) : INPUT_EXCLUDED));
        if (w->local.sensitive) h->input_policy[id] |= INPUT_EXCLUDED;
        if (!type && !(flags & 1) && size && count && !pointer_usages(&w->local))
            h->input_policy[id] |= INPUT_EXCLUDED;
        if (type == 0 && app) {
            if (!h->input_app[id]) h->input_app[id] = (rdch_u8)app;
            else if (h->input_app[id] != app) h->input_app[id] = 255;
        }
    } else {
        for (i = 0; i < h->reports[type] && h->report[type][i].id != id; ++i) {}
        if (i == h->reports[type]) return;
    }
    r = &h->report[type][i];
    if (!w->replay && type == 2 && !feature_field_safe(&w->local, flags))
        r->feature_unsafe = 1;
    if (!w->replay && r->too_long) return;
    start = w->replay ? w->selected_bits : r->bits;
    if (size && count > (65535UL - start - (id ? 8 : 0)) / size) {
        if (!w->replay) {
            if (h->fault_at[RDCH_HID_BITS] == UINT_MAX) h->fault_id = id;
            fault(h, w, RDCH_HID_BITS, offset);
            r->too_long = 1;
        } else w->selected_overflow = 1;
        return;
    }
    bits = (unsigned)(size * count);
    if (w->replay) {
        if (w->binding) {
            if ((flags & 3) == 2 && size && count) binding_fields(w, start + (id ? 8U : 0U));
        } else field_text(o, w, start + (id ? 8U : 0U), flags);
        w->selected_bits += bits;
    } else {
        r->bits = (rdch_u16)(start + bits);
        if (app && bits) {
            struct rdch_hid_application *facts = &h->app[app - 1];
            if (!type) facts->input_seen[id / 8] |= (rdch_u8)(1U << (id % 8));
            if (flags & 1) return;
            if (!type) finger_input(facts, w, id);
            field_facts(facts, w, type, start, flags);
            if (facts->in_range[id / 8] & (1U << (id % 8))) h->in_range = 1;
            if (facts->device_mode) h->device_mode = 1;
            if (facts->contact_max && !h->contact_max) {
                h->contact_max = 1;
                h->contact_max_id = facts->maximum_id;
            }
        }
    }
}

/* HID 1.11, sections 6.2.2.4 to 6.2.2.8. */
static int short_item_valid(unsigned type, unsigned tag, unsigned n, rdch_u32 value)
{
    if (!type) {
        switch (tag) {
        case 8: return !(value & ~0x17fUL);
        case 9:
        case 11: return !(value & ~0x1ffUL);
        case 10: return n <= 1 && (value <= 6 || value >= 0x80);
        case 12: return n == 0;
        default: return 0;
        }
    }
    if (type == 1) {
        switch (tag) {
        case 0: return n == 1 || n == 2;
        case 5: return n == 1 && value <= 0x0f;
        case 6: return n && !(value & 0xf0000000UL) &&
                       ((value & 15U) <= 4U || (value & 15U) == 15U);
        case 8: return n == 1 && value;
        case 10:
        case 11: return n == 0;
        default: return tag <= 9 && n != 0;
        }
    }
    if (type == 2 && local_names[tag]) return tag == 10 ? n == 1 && value <= 1 : n != 0;
    return 0;
}

static unsigned walk(struct rdch_out *o, struct rdch_hid *h, const rdch_u8 *p,
                     unsigned length, unsigned type, unsigned id, int replay, rdch_u8 *binding)
{
    struct hid_walk *w = &h->walk;
    unsigned off = 0, n, i, prefix, tag, kind, depth, limit = length;
    rdch_u32 raw, sv, usage;
    clear(w, sizeof *w);
    w->replay = replay;
    w->binding = binding;
    w->selected_type = type;
    w->selected_id = id;
    w->last_epoch = UINT_MAX;
    w->idless_offset = UINT_MAX;
    while (off < length) {
        prefix = p[off];
        if (prefix == 0xfe) {
            if (!replay) h->unsupported = 1;
            if (length - off < 3 || p[off + 1] > length - off - 3) {
                fault(h, w, RDCH_HID_TRUNCATED, off);
                if (!replay) rdch_out_dump(o, p + off, length - off, off);
                break;
            }
            n = p[off + 1];
            if (!replay && o) {
                rdch_out_hex(o, off, 4);
                rdch_out_text(o, "  FE ");
                rdch_out_hex(o, n, 2);
                rdch_out_text(o, " ");
                rdch_out_hex(o, p[off + 2], 2);
                rdch_out_text(o, "        ");
                indent(o, w->depth);
                rdch_out_text(o, "Long item ");
                suffix_hex(o, p[off + 2], 2);
                number(o, ", length ", n, 0);
                rdch_out_text(o, "\r\n");
                rdch_out_dump(o, p + off + 3, n, off + 3);
            }
            off += n + 3;
            continue;
        }
        n = prefix & 3;
        if (n == 3) n = 4;
        if (n > length - off - 1) {
            fault(h, w, RDCH_HID_TRUNCATED, off);
            if (!replay) rdch_out_dump(o, p + off, length - off, off);
            break;
        }
        raw = 0;
        for (i = 0; i < n; ++i) raw |= (rdch_u32)p[off + 1 + i] << (8 * i);
        sv = raw;
        if (n && n < 4 && (p[off + n] & 0x80))
            sv |= (rdch_u32)0xffffffffUL << (8 * n);
        tag = prefix >> 4;
        kind = (prefix >> 2) & 3;
        usage = n == 4 ? raw : (w->global.page << 16) | raw;
        depth = w->depth;
        if (!kind && tag == 12 && depth) --depth;
        if (!replay && o) item_text(o, p + off, off, n, depth, kind, tag,
                                    raw, sv, usage, &w->global);
        /* USB disclosure needs stronger proof than the diagnostic renderer. */
        if (!replay && !kind &&
            ((tag == 10 && n != 1) ||
             ((tag == 8 || tag == 9 || tag == 11) &&
              (!n || !w->global.size || !w->global.count))))
            h->invalid_main = 1;
        if (!short_item_valid(kind, tag, n, raw)) {
            if (kind == 1 && tag == 8) {
                if (!replay) h->ids_used = 1;
                fault(h, w, n == 1 ? RDCH_HID_ZERO_ID : RDCH_HID_ID_WIDTH, off);
                w->global.id = 256;
            } else fault(h, w, RDCH_HID_ITEM, off);
            if (kind == 2) w->local.invalid = 1;
            if (!kind && tag == 8 && w->global.id < 256 && !replay) {
                h->input_seen[w->global.id] = 1;
                h->input_valid[w->global.id] = 0;
            } else if (kind != 2 && (kind != 0 || (tag != 9 && tag != 11)))
                w->lengths_unknown = 1;
            if (!kind) clear(&w->local, sizeof w->local);
            off += n + 1;
            continue;
        }
        if (kind == 1) {
            global_item(h, w, tag, raw, sv, off);
            if (!replay && tag == 11 && h->root_bytes == off && h->root_bytes)
                h->root_bytes = off + n + 1;
        }
        else if (kind == 2) local_item(h, w, tag, usage, raw, off);
        else if (kind == 0) {
            if (w->local.open || w->local.pending) local_fault(h, w, off);
            if (tag == 10) collection(h, w, (unsigned)(raw & 255), off);
            else if (tag == 12) {
                if (w->depth) {
                    --w->depth;
                    if (!replay && !w->depth) h->root_bytes = off + n + 1;
                } else fault(h, w, RDCH_HID_END, off);
                ++w->epoch;
            } else if (tag == 8 || tag == 9 || tag == 11) {
                if (!w->global.id && w->idless_offset == UINT_MAX) w->idless_offset = off;
                main_field(o, h, w, tag == 11 ? 2 : tag - 8, raw, off);
            }
            clear(&w->local, sizeof w->local);
        }
        if (w->stopped && limit == length) limit = off;
        off += n + 1;
    }
    if (h->ids_used && w->idless_offset != UINT_MAX) {
        fault(h, w, RDCH_HID_MIXED, w->idless_offset);
        if (!replay) h->input_valid[0] = 0;
    }
    if (w->depth) fault(h, w, RDCH_HID_UNCLOSED, w->depth);
    if (!replay && (w->push || w->local.open || w->local.pending)) h->unsupported = 1;
    if (!replay && (w->stopped || w->lengths_unknown || h->unsupported ||
        h->fault_at[RDCH_HID_TRUNCATED] != UINT_MAX || h->fault_at[RDCH_HID_POP] != UINT_MAX ||
        h->fault_at[RDCH_HID_END] != UINT_MAX || h->fault_at[RDCH_HID_UNCLOSED] != UINT_MAX))
        clear(h->input_valid, sizeof h->input_valid);
    return limit;
}

void rdch_hid_dump(struct rdch_out *o, struct rdch_hid *h, const rdch_u8 *p,
                   unsigned length)
{
    struct rdch_hid_report *r;
    unsigned i, type, limit;
    rdch_u32 bits;
    clear(h, sizeof *h);
    for (i = 0; i < RDCH_HID_FAULTS; ++i) h->fault_at[i] = UINT_MAX;
    rdch_out_text(o, "Items\r\n");
    /* Replay the bounded prefix for each report. This keeps the field table
     * ordered by report without retaining fields or descriptor items. */
    limit = walk(o, h, p, length, 0, 0, 0, 0);
    rdch_out_text(o, "Report table\r\n");
    for (type = 0; type < 3; ++type) {
        for (i = 0; i < h->reports[type]; ++i) {
            r = &h->report[type][i];
            bits = (rdch_u32)r->bits + (r->id ? 8 : 0);
            if (!type) {
                if (r->too_long) h->input_valid[r->id] = 0;
                else h->input_bytes[r->id] = (rdch_u16)((bits + 7) / 8);
            }
            if (!o) continue;
            rdch_out_text(o, report_names[type]);
            rdch_out_text(o, " report ");
            suffix_hex(o, r->id, 2);
            if (r->too_long) rdch_out_text(o, ": more than 65535 bits\r\n");
            else {
                number(o, ": ", bits, 0);
                number(o, " bits, ", (bits + 7) / 8, 0);
                rdch_out_text(o, " bytes\r\n");
            }
            walk(o, h, p, limit, type, r->id, 1, 0);
        }
    }
}

int rdch_hid_feature_safe(const struct rdch_hid *h, unsigned id, unsigned bytes)
{
    unsigned i;
    if (h->unsupported) return 0;
    for (i = 0; i < RDCH_HID_FAULTS; ++i)
        if (h->fault_at[i] != UINT_MAX) return 0;
    for (i = 0; i < h->reports[2]; ++i) {
        const struct rdch_hid_report *r = &h->report[2][i];
        if (r->id == id)
            return !r->too_long && !r->feature_unsafe &&
                   bytes == ((rdch_u32)r->bits + 7) / 8 + (id != 0);
    }
    return 0;
}

const struct rdch_hid_application *rdch_hid_application(const struct rdch_hid *h,
    const rdch_u8 *binding)
{
    unsigned i;
    const struct rdch_hid_application *app = 0;
    rdch_u32 page = 13, usage = 0, id;
    if (binding) {
        page = rdch_get32(binding + RDCH_SN_BIND_PAGE);
        usage = rdch_get32(binding + RDCH_SN_BIND_USAGE);
        id = rdch_get32(binding + RDCH_SN_BIND_ID);
        if (!page || page > 65535UL || !usage || usage > 65535UL || id > 255) return 0;
        i = h->input_app[id];
        if (i && i <= h->apps && h->app[i - 1].usage == ((page << 16) | usage))
            return &h->app[i - 1];
    }
    for (i = 0; i < h->apps; ++i) {
        if ((h->app[i].usage >> 16) != page ||
            (binding && (rdch_u16)h->app[i].usage != usage)) continue;
        if (app) return 0;
        app = &h->app[i];
    }
    return app;
}

unsigned rdch_hid_capture_length(struct rdch_hid *h,
    const struct rdch_snapshot_block *descriptor,
    const struct rdch_snapshot_block *binding, rdch_u32 *id)
{
    const rdch_u8 *p;
    const struct rdch_hid_application *app;
    unsigned i, length;
    h->original_valid = 0;
    if (rdch_sn_block_read(binding, RDCH_SN_BINDING) != RDCH_READ_OK ||
        rdch_sn_block_read(descriptor, RDCH_SN_REPORT_DESC) != RDCH_READ_OK)
        return 0;
    p = descriptor->data;
    length = (unsigned)(descriptor->length - RDCH_SN_DESC_DATA);
    if (!length || length != rdch_get32(p + RDCH_SN_DESC_DECLARED) ||
        (rdch_get32(p + RDCH_SN_DESC_FLAGS) & (RDCH_SN_DESC_CUT | RDCH_SN_DESC_FAILED)) ||
        rdch_get32(p + RDCH_SN_DESC_STATUS)) return 0;
    rdch_hid_dump(0, h, p + RDCH_SN_DESC_DATA, length);
    for (i = 0; i < RDCH_HID_FAULTS; ++i)
        if (h->fault_at[i] != UINT_MAX) return 0;
    if (h->unsupported) return 0;
    h->original_valid = 1;
    app = rdch_hid_application(h, binding->data);
    if (!app || ((app->usage >> 16) != 13 &&
                 app->usage != 0x00010001UL && app->usage != 0x00010002UL)) return 0;
    *id = rdch_get32(binding->data + RDCH_SN_BIND_ID);
    i = h->input_app[*id];
    if (!i || i > h->apps || app != &h->app[i - 1] ||
        h->input_policy[*id] != INPUT_SAFE)
        return 0;
    return h->input_bytes[*id];
}


void rdch_hid_binding_fields(struct rdch_hid *h, const rdch_u8 *desc,
                             unsigned length, rdch_u8 *binding)
{
    rdch_u32 id = rdch_get32(binding + RDCH_SN_BIND_ID);
    if (h->original_valid && id <= 255 && h->input_app[id] && h->input_app[id] <= h->apps)
        walk(0, h, desc, length, 0, (unsigned)id, 1, binding);
}
