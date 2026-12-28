/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "hidclass.h"
#include "client.h"
#include "../core/diag/rptout.h"

#define HID_LINKS 256U
#define HID_CAPS 512U
#define HID_ROW_BYTES (192U * 1024U)

struct hid_row {
    struct hid_row *next;
    unsigned size, i2c_fact, link_offset;
    USHORT vid, pid, page, usage;
    char location[21], model[256];
    char text[1];
};

struct hid_work {
    CF_HIDP_LINK_COLLECTION_NODE links[HID_LINKS];
    CF_HIDP_VALUE_CAPS values[HID_CAPS];
    CF_HIDP_BUTTON_CAPS buttons[HID_CAPS];
    DWORD pages[65536];
    char *paths[CF_HID_LIMIT];
    char text[HID_ROW_BYTES];
    char property[CF_PNP_BUFFER];
    union {
        DWORD align;
        char bytes[CF_PNP_BUFFER];
    } path;
    unsigned length;
};

int cf_hid_system(int legacy, DWORD major, DWORD minor)
{
    return legacy ? major == 4 && (minor == 10 || minor == 90) :
                    major == 5 || (major == 6 && minor <= 1);
}

int cf_hid_input(unsigned page, unsigned usage)
{
    return (page == 1 && (usage == 1 || usage == 2 || (usage >= 4 && usage <= 8))) ||
           page == 13 || (page == 12 && usage == 1);
}

static void number(struct cf_output *o, const char *prefix, DWORD n)
{
    cf_text(o, prefix);
    cf_number(o, n);
}

static void signed_number(struct cf_output *o, const char *prefix, LONG n)
{
    cf_text(o, prefix);
    if (n < 0) cf_text(o, "-");
    cf_number(o, n < 0 ? 0UL - (ULONG)n : (ULONG)n);
}

static void hex(struct cf_output *o, const char *prefix, DWORD n, unsigned width)
{
    cf_text(o, prefix);
    cf_hex(o, n, width);
    cf_text(o, "h");
}

static void attribute(struct cf_output *o, const char *label, int valid, USHORT n)
{
    if (valid) hex(o, label, n, 4);
    else {
        cf_text(o, label);
        cf_text(o, "<unreadable>");
    }
    cf_text(o, "\r\n");
}

static int link_indexes(const CF_HIDP_LINK_COLLECTION_NODE *nodes, ULONG count)
{
    ULONG i, parent, depth;
    for (i = 0; i < count; ++i) {
        if (nodes[i].Parent >= count || nodes[i].NextSibling >= count ||
            nodes[i].FirstChild >= count || nodes[i].NumberOfChildren >= count)
            return 0;
        parent = i;
        for (depth = 0; parent && depth < count; ++depth) {
            parent = nodes[parent].Parent;
            if (parent >= count) return 0;
        }
        if (parent) return 0;
    }
    return count == 0 || !nodes[0].Parent;
}

static int links(struct cf_output *o, const struct cf_readers *r, struct cf_read_budget *budget,
                 struct hid_work *work, CF_HID_PREPARSED data, ULONG requested, ULONG *actual)
{
    ULONG i, count = requested;
    *actual = 0;
    if (count) cf_zero(work->links, sizeof work->links);
    if (count > HID_LINKS || (count && (!cf_r4_charge(budget, 0, 0) ||
        r->hid.links(work->links, &count, data) != CF_HIDP_SUCCESS ||
        count > requested || !link_indexes(work->links, count)))) {
        cf_text(o, "Link collections: unavailable\r\n");
        return 0;
    }
    *actual = count;
    number(o, "Link collections: ", count);
    cf_text(o, "\r\n");
    for (i = 0; i < count; ++i) {
        const CF_HIDP_LINK_COLLECTION_NODE *node = &work->links[i];
        number(o, "Link collection ", i);
        number(o, ": parent ", node->Parent);
        number(o, ", type ", node->Collection & 255);
        hex(o, ", usage page ", node->LinkUsagePage, 4);
        hex(o, ", usage ", node->LinkUsage, 4);
        cf_text(o, "\r\n");
    }
    return 1;
}

static int usage_valid(unsigned link, unsigned range, unsigned strings, unsigned designators,
                       const CF_HIDP_USAGE *usage,
                       ULONG link_count)
{
    return (!link || link < link_count) && range <= 1 &&
           (!range || (usage->Range.UsageMin <= usage->Range.UsageMax &&
                       usage->Range.DataIndexMin <= usage->Range.DataIndexMax)) &&
           (!strings || usage->Range.StringMin <= usage->Range.StringMax) &&
           (!designators || usage->Range.DesignatorMin <= usage->Range.DesignatorMax);
}

static void usage_text(struct cf_output *o, unsigned id, unsigned link, unsigned page,
                       int range, const CF_HIDP_USAGE *usage)
{
    hex(o, "  Report ", id, 2);
    number(o, ", link ", link);
    hex(o, ", usage page ", page, 4);
    if (range) {
        hex(o, ", usages ", usage->Range.UsageMin, 4);
        hex(o, "..", usage->Range.UsageMax, 4);
    } else hex(o, ", usage ", usage->NotRange.Usage, 4);
    cf_text(o, "\r\n");
}

static void value_text(struct cf_output *o, const CF_HIDP_VALUE_CAPS *cap)
{
    ULONG exponent = cap->UnitsExp;
    usage_text(o, cap->ReportID, cap->LinkCollection, cap->UsagePage, cap->IsRange, &cap->Usage);
    number(o, "    Bit size ", cap->BitSize);
    number(o, ", count ", cap->ReportCount);
    cf_text(o, "\r\n");
    signed_number(o, "      Logical ", cap->LogicalMin);
    signed_number(o, "..", cap->LogicalMax);
    signed_number(o, ", physical ", cap->PhysicalMin);
    signed_number(o, "..", cap->PhysicalMax);
    hex(o, ", unit ", cap->Units, 8);
    signed_number(o, ", exponent ", exponent >= 8 && exponent <= 15 ?
                                      (LONG)exponent - 16 : (LONG)exponent);
    cf_text(o, "\r\n");
}

static int groups(struct cf_output *o, const struct cf_readers *r, struct cf_read_budget *budget,
                  struct hid_work *w, CF_HID_PREPARSED data, const CF_HIDP_CAPS *caps,
                  ULONG link_count)
{
    static const char *const types[] = {"Input", "Output", "Feature"};
    USHORT values[3], buttons[3], count;
    unsigned type, i, kept_values = 0, kept_buttons = 0;
    int all = 1, ok;
    values[0] = caps->NumberInputValueCaps;
    values[1] = caps->NumberOutputValueCaps;
    values[2] = caps->NumberFeatureValueCaps;
    buttons[0] = caps->NumberInputButtonCaps;
    buttons[1] = caps->NumberOutputButtonCaps;
    buttons[2] = caps->NumberFeatureButtonCaps;
    for (type = 0; type < 3; ++type) {
        count = values[type];
        if (count) cf_zero(w->values, sizeof w->values);
        cf_text(o, types[type]);
        cf_text(o, " value capabilities: ");
        ok = count <= HID_CAPS - kept_values && (!count ||
             (cf_r4_charge(budget, 0, 0) &&
             r->hid.values(type, w->values, &count, data) == CF_HIDP_SUCCESS && count <= values[type]));
        for (i = 0; ok && i < count; ++i) {
            const CF_HIDP_VALUE_CAPS *v = &w->values[i];
            ok = usage_valid(v->LinkCollection, v->IsRange, v->IsStringRange,
                             v->IsDesignatorRange, &v->Usage, link_count) &&
                 v->LogicalMin <= v->LogicalMax && v->PhysicalMin <= v->PhysicalMax;
        }
        if (ok) {
            cf_number(o, count);
            cf_text(o, "\r\n");
            kept_values += count;
            for (i = 0; i < count; ++i) value_text(o, &w->values[i]);
        } else {
            cf_text(o, "unavailable\r\n");
            all = 0;
        }
        count = buttons[type];
        if (count) cf_zero(w->buttons, sizeof w->buttons);
        cf_text(o, types[type]);
        cf_text(o, " button capabilities: ");
        ok = count <= HID_CAPS - kept_buttons && (!count ||
             (cf_r4_charge(budget, 0, 0) &&
             r->hid.buttons(type, w->buttons, &count, data) == CF_HIDP_SUCCESS && count <= buttons[type]));
        for (i = 0; ok && i < count; ++i) {
            const CF_HIDP_BUTTON_CAPS *b = &w->buttons[i];
            ok = usage_valid(b->LinkCollection, b->IsRange, b->IsStringRange,
                             b->IsDesignatorRange, &b->Usage, link_count);
        }
        if (ok) {
            cf_number(o, count);
            cf_text(o, "\r\n");
            kept_buttons += count;
            for (i = 0; i < count; ++i) {
                const CF_HIDP_BUTTON_CAPS *b = &w->buttons[i];
                usage_text(o, b->ReportID, b->LinkCollection, b->UsagePage, b->IsRange, &b->Usage);
            }
        } else {
            cf_text(o, "unavailable\r\n");
            all = 0;
        }
    }
    return all;
}

static int write_row(void *context, const void *data, unsigned n)
{
    struct hid_work *w = context;
    if (n > sizeof w->text - w->length) return 0;
    CopyMemory(w->text + w->length, data, n);
    w->length += n;
    return 1;
}

static int row_key_order(const struct hid_row *a, const struct hid_row *b)
{
    int order;
    if (a->vid != b->vid) return (int)a->vid - b->vid;
    if (a->pid != b->pid) return (int)a->pid - b->pid;
    if (a->page != b->page) return (int)a->page - b->page;
    if (a->usage != b->usage) return (int)a->usage - b->usage;
    order = lstrcmpA(a->location, b->location);
    return order ? order : lstrcmpA(a->model, b->model);
}

static int row_order(const struct hid_row *a, const struct hid_row *b)
{
    unsigned i, n;
    int order = row_key_order(a, b);
    if (order) return order;
    n = a->size < b->size ? a->size : b->size;
    for (i = 0; i < n; ++i)
        if (a->text[i] != b->text[i]) return (unsigned char)a->text[i] - (unsigned char)b->text[i];
    return (int)a->size - (int)b->size;
}

static int save_row(const struct cf_readers *r, struct hid_row **rows, const struct hid_row *key,
                    const struct hid_work *w, DWORD *remaining)
{
    struct hid_row *row;
    unsigned size = sizeof *row + w->length;
    if (w->length > *remaining) return 0;
    row = cf_r4_alloc(r, CF_R4_ALLOC_HID_ROW, size);
    if (!row) return 0;
    *row = *key;
    row->size = w->length;
    CopyMemory(row->text, w->text, w->length);
    while (*rows && row_order(*rows, row) <= 0) rows = &(*rows)->next;
    row->next = *rows;
    *rows = row;
    *remaining -= w->length;
    return 1;
}

static int property(const struct cf_readers *r, struct cf_read_budget *budget,
                    struct hid_work *w, HDEVINFO set, SP_DEVINFO_DATA *node,
                    DWORD property_id, DWORD *type, DWORD *n)
{
    *n = 0;
    if (!cf_r4_charge(budget, 0, 0) ||
        !r->pnp.property(set, node, property_id, type, (PBYTE)w->property,
                         sizeof w->property, n) || *n > sizeof w->property)
        return 0;
    if (*type == REG_SZ) *n = cf_r4_sz_size(w->property, *n);
    return 1;
}

/* Windows 98 and Me can give the IDs as one comma separated string. Its
 * first ID is framed and then held to the same rules as any other. */
static int string_model_id(char *out, char *data, DWORD size, DWORD capacity, DWORD type)
{
    DWORD n;

    if ((type != REG_SZ && type != REG_MULTI_SZ) || size < 2) return 0;
    for (n = 0; n < size && data[n]; ++n) {}
    /* One string, ended by its only terminator. */
    if (n != size - 1) return 0;
    for (n = 0; data[n] && data[n] != ','; ++n) {}
    if (n + 2 > capacity) return 0;
    data[n] = data[n + 1] = 0;
    return cf_r4_model_id(out, data, n + 2, REG_MULTI_SZ);
}

static void collection_text(struct cf_output *o, const struct hid_row *key,
                            const struct cf_hid_fact *fact, const CF_HIDP_CAPS *caps)
{
    attribute(o, "HID VID: ", fact->attributes, fact->vid);
    attribute(o, "HID PID: ", fact->attributes, fact->pid);
    attribute(o, "HID version: ", fact->attributes, fact->revision);
    hex(o, "Usage page: ", key->page, 4);
    cf_text(o, "\r\n");
    hex(o, "Usage: ", key->usage, 4);
    cf_text(o, "\r\n");
    number(o, "Input report length: ", caps->InputReportByteLength);
    cf_text(o, " bytes\r\n");
    number(o, "Output report length: ", caps->OutputReportByteLength);
    cf_text(o, " bytes\r\n");
    number(o, "Feature report length: ", caps->FeatureReportByteLength);
    cf_text(o, " bytes\r\n");
}

static void other_text(struct cf_output *o, const struct hid_work *w, unsigned other,
                       unsigned unknown)
{
    unsigned i;
    const char *separator = "";
    if (other) {
        number(o, "", other);
        cf_text(o, " other HID collections (usage pages ");
        for (i = 0; i < 65536; ++i) if (w->pages[i]) {
            hex(o, separator, i, 4);
            separator = ", ";
        }
        cf_text(o, ").\r\n");
    }
    if (unknown) {
        number(o, "", unknown);
        cf_text(o, " (usage unknown)\r\n");
    }
}

static const char class_note[] =
    "The HID class gives programs neither the report descriptor nor bit offsets; this is its reading of the device.\r\n";
static const char changed_note[] = "HID collection status: changed while read\r\n";
static const char unreadable_note[] = "Some HID collection information could not be read.\r\n";
static const char limit_note[] = "Stopped at the read limit.\r\n";

static void measure_bytes(void *context, const char *bytes, unsigned size)
{
    (void)context;
    (void)bytes;
    (void)size;
}

static int measure_write(void *context, const void *bytes, unsigned size)
{
    rdch_out_bytes(context, bytes, size);
    return 1;
}

int cf_hid_report(struct cf_output *out, const struct cf_readers *r, struct cf_read_budget *budget,
                  struct cf_hid_fact *facts, unsigned *count, cf_hid_owner_fn owner, void *context)
{
    struct cf_output o = {write_row, NULL, 0};
    struct hid_work *w;
    struct hid_row *rows = NULL, *row, *end, key;
    struct rdch_out measure, group;
    int publish;
    struct cf_output measured = {measure_write, NULL, 0};
    HDEVINFO set = INVALID_HANDLE_VALUE;
    GUID guid;
    DWORD index, error, n, type, link_count, remaining = cf_output_room(out);
    unsigned paths = 0, i, unknown = 0, other = 0, ordinal;
    int result, acquired, unreadable = 0, changed = 0, cut = 0, note = 0;
    int unknown_key = 0;
    char service[64];
    struct cf_usb_node parent;
    enum cf_legacy_minidriver own;
    *count = 0;
    if (!remaining) return 0;
    if (!cf_r4_has_hid(r) || !r->io.open || !r->io.close || !r->io.error) {
        cf_text(out, "HID class information is unavailable.\r\n");
        return 0;
    }
    w = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *w);
    if (!w) {
        cf_text(out, "HID class information is unavailable.\r\n");
        return 0;
    }
    o.context = w;
    if (!cf_r4_charge(budget, 0, 0)) goto finish;
    r->hid.guid(&guid);
    if (!cf_r4_charge(budget, 0, 0)) goto finish;
    set = r->pnp.devices(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) {
        cf_text(out, "HID class information is unavailable.\r\n");
        GlobalFree(w);
        return 0;
    }
    for (index = 0; !out->failed && !budget->early_cut && !budget->cut; ++index) {
        SP_DEVINFO_DATA node;
        CF_HIDD_ATTRIBUTES attr;
        CF_HID_PREPARSED data = NULL;
        CF_HIDP_CAPS caps;
        struct cf_hid_fact *fact;
        HANDLE file;
        const char *path = ((CF_SP_INTERFACE_DETAIL *)w->path.bytes)->DevicePath;
        result = cf_r4_interface(r, budget, 0, set, &guid, index, w->path.bytes, &node, &error);
        if (!result) break;
        if (result < 0) {
            if (!budget->early_cut && !budget->cut) unreadable = 1;
            if (result == -2) break;
            continue;
        }
        for (i = 0; i < paths && lstrcmpiA(w->paths[i], path); ++i) {}
        if (i < paths) continue;
        if (paths == CF_HID_LIMIT) {
            unknown_key = unreadable = 1;
            break;
        }
        n = lstrlenA(path) + 1;
        w->paths[paths] = cf_r4_alloc(r, CF_R4_ALLOC_HID_PATH, n);
        if (!w->paths[paths]) {
            unknown_key = unreadable = 1;
            break;
        }
        CopyMemory(w->paths[paths++], path, n);
        if (!cf_r4_charge(budget, 0, 0)) break;
        file = r->io.open(r->context, path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          OPEN_EXISTING, 0, &error);
        if (file == INVALID_HANDLE_VALUE) {
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ||
                error == ERROR_DEVICE_NOT_CONNECTED) changed = 1;
            else {
                unreadable = 1;
                ++unknown;
            }
            continue;
        }
        fact = &facts[(*count)++];
        cf_zero(fact, sizeof *fact);
        fact->node = node.DevInst;
        cf_zero(&attr, sizeof attr);
        attr.Size = sizeof attr;
        if (cf_r4_charge(budget, 0, 0) && r->hid.attributes(file, &attr) &&
            attr.Size == sizeof attr) {
            fact->attributes = 1;
            fact->vid = attr.VendorID;
            fact->pid = attr.ProductID;
            fact->revision = attr.VersionNumber;
        } else unreadable = 1;
        cf_zero(&caps, sizeof caps);
        acquired = cf_r4_charge(budget, 0, 0) && r->hid.preparsed(file, &data) && data;
        if (!acquired ||
            !cf_r4_charge(budget, 0, 0) || r->hid.caps(data, &caps) != CF_HIDP_SUCCESS ||
            !caps.UsagePage) {
            ++unknown;
            unreadable = 1;
        } else {
            fact->page = caps.UsagePage;
            fact->usage = caps.Usage;
            fact->classified = 1;
            cf_r4_ancestry(r, budget, 0, r->nt, node.DevInst, &parent, w->property);
            if (!parent.contradictory && parent.model_known && (!fact->attributes ||
                (parent.usb.vid == fact->vid && parent.usb.pid == fact->pid &&
                 (!parent.usb.revision_known || parent.usb.revision == fact->revision)))) {
                fact->physical = parent.physical;
                fact->physical_known = parent.physical_known;
                fact->interface_number = parent.usb.interface_number;
                fact->interface_known = parent.usb.interface_known;
                fact->route = parent.route;
            }
            if (!cf_hid_input(fact->page, fact->usage)) {
                ++other;
                ++w->pages[fact->page];
            } else {
                cf_zero(&key, sizeof key);
                key.vid = fact->vid;
                key.pid = fact->pid;
                key.page = fact->page;
                key.usage = fact->usage;
                if (!property(r, budget, w, set, &node, SPDRP_HARDWAREID, &type, &n))
                    unreadable = 1;
                else if (!cf_r4_model_id(key.model, w->property, n, type) &&
                         (r->nt || !string_model_id(key.model, w->property, n,
                                                    sizeof w->property, type)))
                    unreadable = 1;
                if (property(r, budget, w, set, &node, SPDRP_LOCATION_INFORMATION, &type, &n) &&
                    type == REG_SZ) cf_r4_location(key.location, w->property, n);
                service[0] = 0;
                own = CF_LEGACY_UNREAD;
                if (owner && property(r, budget, w, set, &node, SPDRP_SERVICE, &type, &n) &&
                    type == REG_SZ) cf_r4_service(service, w->property, n);
                if (owner && !service[0] && fact->physical_known &&
                    cf_r4_touch_stack(r, budget, 0, fact->node, w->property, &own))
                    lstrcpyA(service, "RDCTOUCH");
                /* A collection whose own class key names hidusb.sys stays with
                 * Windows whatever its parent's binding. */
                if (!service[0] && fact->physical_known && parent.service[0] &&
                    own != CF_LEGACY_HIDUSB) {
                    fact->legacy_touch_parent = parent.legacy_touch;
                    lstrcpyA(service, parent.service);
                }
                fact->i2c_owner = !fact->physical_known && !lstrcmpiA(service, "RDCHIDI");
                w->length = 0;
                o.failed = 0;
                cf_text(&o, "Hardware ID: ");
                cf_text(&o, *key.model ? key.model : "<unreadable>");
                cf_text(&o, "\r\n");
                if (owner && !budget->cut && !budget->early_cut &&
                    owner(context, fact, key.model, service, &ordinal)) {
                    if (fact->i2c_owner) {
                        key.i2c_fact = *count;
                        key.link_offset = w->length;
                        ordinal = (unsigned)-1;
                    }
                    if (ordinal == (unsigned)-1)
                        cf_text(&o, "The matching Device entry could not be identified.\r\n");
                    else {
                        cf_text(&o, "see Device ");
                        cf_device_number(&o, ordinal);
                        cf_text(&o, "\r\n");
                    }
                } else {
                    note = 1;
                    collection_text(&o, &key, fact, &caps);
                    if (!links(&o, r, budget, w, data, caps.NumberLinkCollectionNodes, &link_count)) {
                        unreadable = 1;
                    }
                    if (!groups(&o, r, budget, w, data, &caps, link_count)) unreadable = 1;
                }
                cf_text(&o, "\r\n");
                if (o.failed || budget->early_cut || budget->cut ||
                    !save_row(r, &rows, &key, w, &remaining)) {
                    struct hid_row **p = &rows;
                    cut = !budget->early_cut && !budget->cut;
                    /* The failed row can share a public key with rows already staged. */
                    while (*p) {
                        row = *p;
                        if (!row_key_order(&key, row)) {
                            *p = row->next;
                            GlobalFree(row);
                        } else p = &row->next;
                    }
                }
            }
        }
        if (acquired && !r->hid.free_preparsed(data)) unreadable = 1;
        r->io.close(r->context, file);
        if (cut) break;
    }
finish:
    if (set != INVALID_HANDLE_VALUE && !r->pnp.destroy(set)) unreadable = 1;
    for (i = 0; i < paths; ++i) GlobalFree(w->paths[i]);
    /* An interrupted path can tie any staged row before its key is known. */
    while (unknown_key && rows) {
        row = rows;
        rows = row->next;
        GlobalFree(row);
    }
    if (owner && !unreadable && !changed && !cut && !budget->early_cut && !budget->cut) {
        struct hid_row **p = &rows, *linked = NULL;
        while ((row = *p) != NULL) {
            if (row->i2c_fact && owner(context, &facts[row->i2c_fact - 1], row->model, "RDCHIDI",
                                      &ordinal) && ordinal != (unsigned)-1) {
                w->length = 0;
                o.failed = 0;
                cf_text(&o, "see Device ");
                cf_device_number(&o, ordinal);
                cf_text(&o, "\r\n\r\n");
                CopyMemory(row->text + row->link_offset, w->text, w->length);
                row->size = row->link_offset + w->length;
                *p = row->next;
                row->next = linked;
                linked = row;
            } else p = &row->next;
        }
        while (linked) {
            row = linked;
            linked = row->next;
            p = &rows;
            while (*p && row_order(*p, row) <= 0) p = &(*p)->next;
            row->next = *p;
            *p = row;
        }
    }
    /* Every row ends at a line boundary, as do the heading and notices.
     * Measure the same wrapping the bounded report uses before publishing
     * any member of the next equal-key group. */
    rdch_out_init(&measure, measure_bytes, NULL, RDCH_OUT_REPORT_CAP);
    measured.context = &measure;
    if (changed) cf_text(&measured, changed_note);
    if (unreadable) cf_text(&measured, unreadable_note);
    if (budget->early_cut || budget->cut) cf_text(&measured, limit_note);
    other_text(&measured, w, other, unknown);
    remaining = cf_output_room(out);
    if (remaining >= measure.used + 2 * sizeof(RDCH_OUT_CUT_NOTE) + 2)
        remaining -= measure.used + 2 * sizeof(RDCH_OUT_CUT_NOTE) + 2;
    else remaining = 0;
    if (rows && note) {
        if (remaining >= sizeof class_note - 1) remaining -= sizeof class_note - 1;
        else remaining = 0;
    }
    while (rows) {
        rdch_out_init(&group, measure_bytes, NULL, RDCH_OUT_REPORT_CAP);
        for (end = rows; end && !row_key_order(rows, end); end = end->next)
            rdch_out_bytes(&group, end->text, end->size);
        publish = !group.cut && group.used <= remaining;
        if (!publish) {
            cut = 1;
            remaining = 0;
        } else {
            remaining -= group.used;
            if (note) {
                cf_text(out, class_note);
                note = 0;
            }
        }
        while (rows != end) {
            row = rows;
            rows = row->next;
            if (publish)
                cf_bytes(out, row->text, row->size);
            GlobalFree(row);
        }
    }
    if (cut) cf_text(out, RDCH_OUT_CUT_NOTE);
    if (budget->early_cut || budget->cut) cf_text(out, limit_note);
    if (changed) cf_text(out, changed_note);
    if (unreadable) cf_text(out, unreadable_note);
    other_text(out, w, other, unknown);
    GlobalFree(w);
    return !unreadable && !changed && !cut && !budget->early_cut && !budget->cut && !out->failed;
}
