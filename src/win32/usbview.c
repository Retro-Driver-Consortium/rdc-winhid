/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "usbview-work.h"
#include "client.h"
#include "../core/diag/findings.h"

#define USB_PORT_LIMIT 4096U
#ifndef CF_USB_ITEM_LIMIT
#define CF_USB_ITEM_LIMIT 4096U
#endif
#define USB_DEVICE_LIMIT 1024U
#define USB_HUB_LIMIT 256U
#define USB_CONTROLLER_LIMIT 64U
#define USB_PAYLOAD 65535U
#define USB_PREFIX offsetof(CF_USB_DESCRIPTOR_REQUEST, Data)
#define USB_CONNECTION_PREFIX offsetof(CF_USB_CONNECTION_INFO_EX, PipeList)
#define USB_CONNECTION_SIZE (USB_CONNECTION_PREFIX + USB_PIPE_LIMIT * sizeof(CF_USB_PIPE_INFO))
#define USB_NO_ALIAS 10U

struct usb_hub {
    char path[CF_PNP_BUFFER];
    struct cf_usb_route route;
    unsigned alias;
    USHORT child, next;
};

struct usb_row {
    struct usb_row *next;
    struct cf_usb_route route;
    unsigned vid, pid, revision, iface, alias, size;
    const char *stage, *status;
    unsigned page_count, unknown, items;
    char data[1];
};

struct usb_text {
    const char *bytes;
    unsigned size;
};

struct usb_pnp_cache {
    char *key, *controller_key;
    ULONG parent;
    BYTE key_read, parent_status, controller_read;
};

struct usb_live_hid {
    ULONG node;
    char *path;
    struct cf_usb_node ancestry;
};

struct usb_view {
    const struct cf_readers *r;
    struct cf_read_budget *budget;
    struct cf_r4_pending *pending;
    const struct cf_hid_fact *facts;
    unsigned fact_count;
    cf_hid_owner_fn owner;
    void *owner_context;
    int ex, incomplete, stop;
    unsigned hubs, controllers, ports, devices, rows, items, distinct_pages;
    DWORD saved, cap, descriptor_used;
    struct cf_usb_route deadline_route;
    unsigned deadline_iface, deadline_alias;
    int deadline;
    unsigned descriptor_lines;
    char *stage_buffer;
    int output_cut, descriptor_line_cut;
    struct usb_hub *hub;
    struct cf_hub_ancestry hub_ancestry;
    struct usb_pnp_cache *pnp;
    struct usb_live_hid *live_hid;
    unsigned live_count;
    int live_read, live_complete;
    struct usb_row *rows_head, *pending_rows;
    struct cf_output stage_out;
    struct rdch_out stage, descriptor;
    char name[CF_PNP_BUFFER], key[CF_PNP_BUFFER], scratch[CF_PNP_BUFFER];
    DWORD reply[CF_PNP_BUFFER / sizeof(DWORD)];
    WCHAR wide[CF_PNP_BUFFER / sizeof(WCHAR)];
    BYTE request[USB_PREFIX + USB_PAYLOAD], config[USB_PAYLOAD];
    BYTE alternatives[256][32], hid_number[256];
    USHORT endpoint_owner[256];
    struct rdch_hid hid;
    DWORD pages[65536], unknown;
    USHORT staged_pages[256 * RDCH_HID_APPS + CF_HID_LIMIT];
    unsigned staged_count, staged_unknown;
};

static void part_limit(struct usb_view *);
static const char connection_stage[] = "connection information";
static const char recheck_stage[] = "connection recheck";
static const char report_stage[] = "report descriptor";
static const char config_header_stage[] = "configuration header";
static const char config_body_stage[] = "configuration body";
static const char refused[] = "Windows refused this request without administrator rights.\r\n";
static const char request_failed[] = "The USB request failed.\r\n";

int cf_usb_system(int legacy, DWORD major, DWORD minor, DWORD build)
{
    if (legacy)
        return major == 4 && (minor == 90 || (minor == 10 && LOWORD(build) >= 2222));
    return major == 5 || (major == 6 && minor <= 1);
}

static int bytes_order(const void *left, const void *right, unsigned size)
{
    const BYTE *a = left, *b = right;
    while (size--) {
        if (*a != *b) return *a < *b ? -1 : 1;
        ++a;
        ++b;
    }
    return 0;
}

static int number_order(unsigned a, unsigned b)
{
    return a != b ? (a < b ? -1 : 1) : 0;
}

static int text_order(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return number_order((BYTE)*a, (BYTE)*b);
}

static int route_order(const struct cf_usb_route *a, const struct cf_usb_route *b)
{
    int order = number_order(b->pci_address, a->pci_address);
    if (!order) order = number_order(a->bus, b->bus);
    if (!order) order = number_order(a->device, b->device);
    if (!order) order = number_order(a->function, b->function);
    if (!order) order = bytes_order(a->ports, b->ports, sizeof a->ports);
    if (!order) order = number_order(b->pci_model, a->pci_model);
    if (!order) order = number_order(a->pci_vendor, b->pci_vendor);
    if (!order) order = number_order(a->pci_device, b->pci_device);
    if (!order) order = text_order(a->service, b->service);
    if (!order) order = text_order(a->location, b->location);
    return order;
}

static int row_order(const struct usb_row *a, const struct usb_row *b)
{
    int order = route_order(&a->route, &b->route);
    if (!order) order = number_order(a->vid, b->vid);
    if (!order) order = number_order(a->pid, b->pid);
    if (!order) order = number_order(a->revision, b->revision);
    if (!order) order = number_order(a->iface, b->iface);
    if (!order) order = text_order(a->stage, b->stage);
    if (!order) order = text_order(a->status, b->status);
    if (!order) order = number_order(a->alias, b->alias);
    if (!order) order = bytes_order(a->data, b->data, a->size < b->size ? a->size : b->size);
    if (!order) order = number_order(a->size, b->size);
    return order;
}

static int stage_write(void *context, const void *s, unsigned n)
{
    rdch_out_bytes(&((struct usb_view *)context)->stage, s, n);
    return 1;
}

static void capture_bytes(void *context, const char *s, unsigned n)
{
    struct usb_view *v = context;
    CopyMemory(v->stage_buffer + v->stage.used, s, n);
}

static void begin_row(struct usb_view *v)
{
    rdch_out_init(&v->stage, capture_bytes, v, v->cap - v->saved);
    v->stage_out.write = stage_write;
    v->stage_out.context = v;
    v->stage_out.failed = 0;
}

static void queue_row(struct usb_view *v, const struct cf_usb_route *route,
                      const CF_USB_DEVICE_DESCRIPTOR *device, unsigned iface, unsigned alias,
                      const char *stage, const char *status, const struct usb_text *text,
                      unsigned spans, const USHORT *usage, unsigned page_count, unsigned unknown)
{
    struct usb_row *row;
    unsigned i, size = 0, at = 0, pages = v->distinct_pages;
    for (i = 0; i < spans; ++i) size += text[i].size;
    if (!size && !page_count && !unknown) return;
    if (size && v->items == CF_USB_ITEM_LIMIT) {
        part_limit(v);
        return;
    }
    for (i = 0; i < page_count; ++i)
        if (!v->pages[usage[i]]++) ++pages;
    /* A page can take seven bytes including its delimiter and wrap. */
    if (pages * 7UL + size > v->cap - v->saved) {
        v->stop = v->incomplete = v->output_cut = 1;
        row = NULL;
    } else {
        row = cf_r4_alloc(v->r, CF_R4_ALLOC_USB_ROW, sizeof *row + size + page_count * sizeof(USHORT));
    }
    if (!row) {
        for (i = 0; i < page_count; ++i) --v->pages[usage[i]];
        v->incomplete = v->stop = 1;
        return;
    }
    row->route = *route;
    if (device) {
        row->vid = device->idVendor;
        row->pid = device->idProduct;
        row->revision = device->bcdDevice;
    }
    row->iface = iface;
    row->alias = route->depth ? USB_NO_ALIAS : alias;
    row->stage = stage;
    row->status = status;
    row->size = size;
    for (i = 0; i < spans; ++i) {
        if (text[i].size) CopyMemory(row->data + at, text[i].bytes, text[i].size);
        at += text[i].size;
    }
    row->page_count = page_count;
    row->unknown = unknown;
    if (page_count)
        CopyMemory(row->data + size, usage, page_count * sizeof(USHORT));
    row->items = size != 0;
    v->items += row->items;
    v->distinct_pages = pages;
    v->unknown += unknown;
    v->saved += size;
    ++v->rows;
    row->next = v->pending_rows;
    v->pending_rows = row;
}

static void release_row(struct usb_view *v, struct usb_row *row)
{
    unsigned i;
    USHORT page;
    for (i = 0; i < row->page_count; ++i) {
        CopyMemory(&page, row->data + row->size + i * sizeof page, sizeof page);
        if (!--v->pages[page]) --v->distinct_pages;
    }
    v->unknown -= row->unknown;
    v->items -= row->items;
    v->saved -= row->size;
    --v->rows;
    GlobalFree(row);
}

static void finish_rows(struct usb_view *v)
{
    struct usb_row *row, **link;
    while ((row = v->pending_rows) != NULL) {
        v->pending_rows = row->next;
        if (v->stop || v->budget->cut) {
            release_row(v, row);
        } else {
            for (link = &v->rows_head; *link && row_order(*link, row) <= 0; link = &(*link)->next) {}
            row->next = *link;
            *link = row;
        }
    }
}

static void save_row(struct usb_view *v, const struct cf_usb_route *route,
                     unsigned alias, const char *stage, const char *status)
{
    struct usb_text text;
    struct usb_row **link, *row;
    if (v->stage.cut) {
        v->output_cut = v->incomplete = v->stop = 1;
    } else {
        text.bytes = v->stage_buffer;
        text.size = v->stage.used;
        queue_row(v, route, NULL, 256, alias, stage, status, &text, 1, NULL, 0, 0);
    }
    finish_rows(v);
    if (!v->stop) return;
    if (route->depth) alias = USB_NO_ALIAS;
    for (link = &v->rows_head; (row = *link) != NULL;) {
        if (!route_order(&row->route, route) && row->alias == alias &&
            !text_order(row->stage, stage) && !text_order(row->status, status)) {
            *link = row->next;
            release_row(v, row);
        } else link = &row->next;
    }
}

static void discard_device_group(struct usb_view *v, const struct cf_usb_route *route,
                                 const CF_USB_DEVICE_DESCRIPTOR *d)
{
    struct usb_row **link = &v->rows_head, *row;
    while ((row = *link) != NULL) {
        /* The unread interface keys can still tie any row of this model and route. */
        if (route_order(&row->route, route) || row->vid != d->idVendor ||
            row->pid != d->idProduct || row->revision != d->bcdDevice) {
            link = &row->next;
            continue;
        }
        *link = row->next;
        release_row(v, row);
    }
}

static void decimal_line(struct cf_output *o, const char *s, unsigned n)
{
    cf_text(o, s);
    cf_number(o, n);
    cf_text(o, "\r\n");
}

static void path_line(struct cf_output *o, const struct cf_usb_route *route)
{
    unsigned i;
    if (!route->depth) return;
    cf_text(o, "Port path: ");
    for (i = 0; i < route->depth; ++i) {
        if (i) cf_text(o, ".");
        cf_number(o, route->ports[i]);
    }
    cf_text(o, "\r\n");
}

static int vanished(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ||
           error == ERROR_DEVICE_NOT_CONNECTED;
}

static const char *io_status(DWORD error)
{
    if (error == ERROR_ACCESS_DENIED) return "refused";
    if (error == ERROR_TIMEOUT) return "timed out";
    return "failed";
}

/* A request that Windows or the device answers with a plain failure gives
 * nothing to save: the row says so, and no part counts as missing for it. */
static int not_given(const char *status)
{
    return !lstrcmpA(status, "failed");
}

static void status_text(struct cf_output *o, const struct cf_usb_route *route,
                         unsigned alias, unsigned iface, const char *stage,
                         const char *status, const char *message, int descriptor)
{
    cf_text(o, "USB request stage: ");
    cf_text(o, stage);
    cf_text(o, "\r\n");
    if (alias < USB_NO_ALIAS && !route->depth) decimal_line(o, "USB controller alias: HCD", alias);
    path_line(o, route);
    if (iface < 256) decimal_line(o, "Interface: ", iface);
    cf_text(o, descriptor ? "Descriptor read status: " : "USB connection status: ");
    cf_text(o, status);
    cf_text(o, "\r\n");
    if (message) cf_text(o, message);
}

static void failure(struct usb_view *v, const struct cf_usb_route *route, unsigned alias,
                    const char *stage, const char *status, const char *message, int descriptor)
{
    if (v->pending->request) {
        v->deadline = 1;
        v->deadline_route = *route;
        v->deadline_alias = alias;
        v->deadline_iface = 256;
        return;
    }
    begin_row(v);
    status_text(&v->stage_out, route, alias, 256, stage, status, message, descriptor);
    save_row(v, route, alias, stage, status);
    v->incomplete = 1;
}

static enum cf_r4_result request(struct usb_view *v, HANDLE file, DWORD code,
                                  void *buffer, DWORD in, DWORD cap, DWORD work,
                                  const char *stage, DWORD *got, DWORD *error)
{
    enum cf_r4_result rc = cf_r4_request(v->r, v->budget, v->pending, file, code,
                                        in ? buffer : NULL, in, buffer, cap, work, stage, got, error);
    if (rc == CF_R4_TIMEOUT || rc == CF_R4_LIMIT) v->stop = v->incomplete = 1;
    return rc;
}

static int names(struct usb_view *v, HANDLE file, DWORD code, unsigned port,
                 const char *stage, char *dest, DWORD *error)
{
    int port_name = code == CF_USB_CONNECTION_NAME || code == CF_USB_CONNECTION_DRIVERKEY_NAME;
    int padded_key = !v->r->nt &&
                     (code == CF_USB_HCD_DRIVERKEY_NAME || code == CF_USB_CONNECTION_DRIVERKEY_NAME);
    unsigned prefix = port_name ? offsetof(CF_USB_PORT_NAME, Name) : offsetof(CF_USB_NAME, Name);
    DWORD size = prefix + sizeof(WCHAR), got, length;
    unsigned pass, i, chars;
    int ansi_size;
    BOOL substituted;
    const WCHAR *name;
    enum cf_r4_result rc;
    for (pass = 0; pass != 2; ++pass) {
        cf_zero(v->reply, size);
        if (port_name) v->reply[0] = port;
        rc = request(v, file, code, v->reply, port_name ? size : 0, size, 0, stage, &got, error);
        if (rc != CF_R4_READ && (rc != CF_R4_FAILED || *error != ERROR_INSUFFICIENT_BUFFER))
            return 0;
        if (got < prefix || got > size || (port_name && v->reply[0] != port)) break;
        length = v->reply[port_name];
        if (length < prefix + sizeof(WCHAR) || length > CF_PNP_BUFFER ||
            (length - prefix) % sizeof(WCHAR)) break;
        if (length > size && !pass) {
            size = length;
            continue;
        }
        if (rc != CF_R4_READ || got != length) break;
        name = (const WCHAR *)((const BYTE *)v->reply + prefix);
        chars = (length - prefix) / sizeof(WCHAR);
        for (i = 0; i < chars && name[i] >= 0x20; ++i) {}
        if (!i || i == chars || name[i]) break;
        /* The 98 DDK USBView reads driver keys through their first NUL. */
        if (chars - i - 1 > (unsigned)padded_key) break;
        chars = i + 1;
        substituted = FALSE;
        ansi_size = WideCharToMultiByte(CP_ACP, 0, name, chars, dest, CF_PNP_BUFFER, NULL, &substituted);
        if (!ansi_size || substituted ||
            MultiByteToWideChar(CP_ACP, 0, dest, ansi_size, v->wide, chars) != (int)chars ||
            bytes_order(name, v->wide, chars * sizeof(WCHAR))) break;
        *error = ERROR_SUCCESS;
        return 1;
    }
    *error = ERROR_INVALID_DATA;
    return 0;
}

static const char *connection(struct usb_view *v, HANDLE hub, unsigned port, int recheck,
                              struct usb_connection *c, DWORD *error)
{
    static const char *const states[] = {
        NULL, NULL, "failed enumeration", "general failure", "overcurrent",
        "insufficient power", "insufficient bandwidth", "hub nested too deeply",
        "device in legacy hub", "enumerating", "reset"
    };
    CF_USB_CONNECTION_INFO_EX *info = (CF_USB_CONNECTION_INFO_EX *)v->reply;
    enum cf_r4_result rc;
    int ex = v->ex;
    DWORD got;
    unsigned i, j;
    const char *stage = recheck ? recheck_stage : connection_stage;
    for (;;) {
        if (v->ports == USB_PORT_LIMIT) {
            part_limit(v);
            return "failed";
        }
        ++v->ports;
        cf_zero(info, USB_CONNECTION_SIZE);
        info->ConnectionIndex = port;
        rc = request(v, hub, ex ? CF_USB_CONNECTION_INFORMATION_EX :
                     CF_USB_CONNECTION_INFORMATION, info, USB_CONNECTION_SIZE,
                     USB_CONNECTION_SIZE, 0, stage, &got, error);
        if (!ex || rc != CF_R4_FAILED ||
            (*error != ERROR_INVALID_FUNCTION && *error != ERROR_NOT_SUPPORTED)) break;
        ex = 0;
    }
    if (rc != CF_R4_READ) return io_status(*error);
    if (got < USB_CONNECTION_PREFIX || got > USB_CONNECTION_SIZE ||
        info->ConnectionIndex != port) return "malformed";
    cf_zero(c, sizeof *c);
    CopyMemory(&c->info, info, USB_CONNECTION_PREFIX);
    if (info->ConnectionStatus != 1)
        return info->ConnectionStatus < sizeof states / sizeof states[0] ?
            states[info->ConnectionStatus] : "unknown";
    if (info->DeviceDescriptor.bLength != 18 || info->DeviceDescriptor.bDescriptorType != 1 ||
        !info->DeviceDescriptor.bNumConfigurations || !info->DeviceAddress || info->DeviceAddress > 127 ||
        info->DeviceIsHub > 1) return "malformed";
    if (ex) c->speed = info->Speed <= 2 ? info->Speed + 1 : 0;
    else c->speed = info->Speed <= 1 ? (info->Speed ? 1 : 4) : 0;
    if (info->NumberOfOpenPipes > USB_PIPE_LIMIT ||
        info->NumberOfOpenPipes > (got - USB_CONNECTION_PREFIX) / sizeof(CF_USB_PIPE_INFO))
        return "incomplete pipe list";
    for (i = 0; i < info->NumberOfOpenPipes; ++i) {
        const CF_USB_ENDPOINT_DESCRIPTOR *ep = &((const CF_USB_PIPE_INFO *)
            ((const BYTE *)info + USB_CONNECTION_PREFIX))[i].EndpointDescriptor;
        if (ep->bLength != 7 || ep->bDescriptorType != 5 ||
            (ep->bEndpointAddress & 0x70) || !(ep->bEndpointAddress & 15))
            return "incomplete pipe list";
        for (j = 0; j < i; ++j)
            if (ep->bEndpointAddress == c->pipes[j].EndpointDescriptor.bEndpointAddress)
                return "incomplete pipe list";
        CopyMemory(&c->pipes[i].EndpointDescriptor, ep, sizeof *ep);
    }
    c->complete = 1;
    return NULL;
}


/* Windows 7 WDK setupapi.h and cfgmgr32.h use distinct property numbers. */
static DWORD node_property(struct usb_view *v, const struct cf_pnp_node *node,
                           DWORD sp, DWORD cm, DWORD expected, char *data)
{
    DWORD type = 0, n = CF_PNP_BUFFER;
    ULONG cm_type = 0, cm_n = CF_PNP_BUFFER;
    const struct cf_readers *r = v->r;
    if (node->enumerator >= 2) {
        return cf_r4_node_property(r, v->budget, 1, node->data.DevInst, sp, cm,
                                   expected, data, &cm_n, v->scratch) ? cm_n : 0;
    }
    if ((r->nt || !r->pnp.cm_property) && r->pnp.property &&
        cf_r4_charge(v->budget, 1, 0)) {
        SP_DEVINFO_DATA info = node->data;
        if (r->pnp.property(r->index->set[node->enumerator], &info, sp, &type,
                            (BYTE *)data, n, &n))
            return type == expected && n <= CF_PNP_BUFFER ? n : 0;
    }
    if (r->pnp.cm_property && cf_r4_charge(v->budget, 1, 0) &&
        !r->pnp.cm_property(node->data.DevInst, cm, &cm_type, data, &cm_n, 0) &&
        cm_type == expected && cm_n <= CF_PNP_BUFFER) return cm_n;
    return 0;
}

static int complete_sz(const char *s, DWORD n)
{
    DWORD i;
    if (n < 2 || s[n - 1]) return 0;
    for (i = 0; i + 1 < n; ++i) if (!s[i]) return 0;
    return 1;
}

static const struct cf_pnp_node *key_node(struct usb_view *v, const char *key,
                                          BYTE *contradictory)
{
    const struct cf_pnp_node *found = NULL, *node;
    struct usb_pnp_cache *cache;
    const char *candidate;
    unsigned i;
    DWORD n;
    if (!v->r->index || !v->r->index->complete) return NULL;
    for (i = 0; i < v->r->index->count && !v->budget->cut; ++i) {
        node = &v->r->index->nodes[i];
        if (node->enumerator) continue;
        cache = v->pnp ? &v->pnp[i] : NULL;
        if (cache && cache->key_read) candidate = cache->key;
        else {
            n = node_property(v, node, SPDRP_DRIVER, 10, REG_SZ, v->scratch);
            candidate = complete_sz(v->scratch, n) ? v->scratch : NULL;
            if (cache && !v->budget->cut) {
                if (candidate) {
                    cache->key = GlobalAlloc(GMEM_FIXED, n);
                    if (cache->key) CopyMemory(cache->key, candidate, n);
                }
                cache->key_read = !candidate || cache->key != NULL;
            }
        }
        if (!candidate || lstrcmpiA(candidate, key)) continue;
        if (found) {
            *contradictory = 1;
            return NULL;
        }
        found = node;
    }
    return v->budget->cut || !v->r->index->complete ? NULL : found;
}

static int class_evidence(struct usb_view *v, const struct cf_pnp_node *node)
{
    static const char tag[] = "USB\\Class_";
    int storage = 0;
    DWORD size, i, start;
    unsigned k;
    int hid = 0;
    size = node_property(v, node, SPDRP_COMPATIBLEIDS, 3, REG_MULTI_SZ, v->scratch);
    if (size < 2 || v->scratch[size - 1] || v->scratch[size - 2]) return -1;
    for (start = 0; start + 1 < size; start = i + 1) {
        for (i = start; i < size && v->scratch[i]; ++i) {}
        if (i == start) return start == size - 2 && !start ? 0 : -1;
        if (i == size) return -1;
        for (k = 0; start + k < i; ++k) {
            unsigned c = (BYTE)v->scratch[start + k];
            if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') &&
                !(c >= '0' && c <= '9') && c != '\\' && c != '_' && c != '&' &&
                c != '-' && c != '+' && c != '.') return -1;
        }
        for (k = 0; k < sizeof tag - 1 && start + k < i; ++k) {
            unsigned c = (BYTE)v->scratch[start + k], t = (BYTE)tag[k];
            if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
            if (t >= 'a' && t <= 'z') t -= 'a' - 'A';
            if (c != t) break;
        }
        if (k == sizeof tag - 1 && start + k + 2 <= i && v->scratch[start + k] == '0' &&
            (start + k + 2 == i || v->scratch[start + k + 2] == '&')) {
            if (v->scratch[start + k + 1] == '3') hid = 1;
            if (v->scratch[start + k + 1] == '8') storage = 1;
        }
    }
    return hid ? 1 : storage ? 2 : 0;
}

static void controller_route(struct usb_view *v, ULONG node, struct cf_usb_route *route)
{
    struct cf_usb_node ancestry;
    cf_r4_ancestry(v->r, v->budget, 1, v->r->nt, node, &ancestry, v->scratch);
    route->controller_known = 1;
    route->controller_node = node;
    route->pci_model = ancestry.route.pci_model;
    route->pci_vendor = ancestry.route.pci_vendor;
    route->pci_device = ancestry.route.pci_device;
    route->pci_address = ancestry.route.pci_address;
    route->bus = ancestry.route.bus;
    route->device = ancestry.route.device;
    route->function = ancestry.route.function;
    CopyMemory(route->service, ancestry.route.service, sizeof route->service);
}

static int same_model(const struct cf_usb_identity *usb, const CF_USB_DEVICE_DESCRIPTOR *d)
{
    return usb->vid == d->idVendor && usb->pid == d->idProduct &&
           (!usb->revision_known || usb->revision == d->bcdDevice);
}

static int same_path(const struct cf_usb_route *a, const struct cf_usb_route *b)
{
    return a->depth == b->depth && !bytes_order(a->ports, b->ports, a->depth);
}

int cf_r4_compatible_route(const struct cf_usb_route *a, const struct cf_usb_route *b)
{
    return (!a->controller_known || !b->controller_known || a->controller_node == b->controller_node) &&
           (!a->root_known || !b->root_known || a->root_node == b->root_node) &&
           (!a->depth || !b->depth || same_path(a, b)) &&
           (!a->pci_address || !b->pci_address ||
            (a->bus == b->bus && a->device == b->device && a->function == b->function)) &&
           (!a->pci_model || !b->pci_model ||
            (a->pci_vendor == b->pci_vendor && a->pci_device == b->pci_device));
}

static void enrich_route(struct cf_usb_route *route, const struct cf_usb_route *extra)
{
    if (!route->controller_known && extra->controller_known) {
        route->controller_known = 1;
        route->controller_node = extra->controller_node;
    }
    if (!route->root_known && extra->root_known) {
        route->root_known = 1;
        route->root_node = extra->root_node;
    }
    if (!route->pci_model && extra->pci_model) {
        route->pci_model = 1;
        route->pci_vendor = extra->pci_vendor;
        route->pci_device = extra->pci_device;
    }
    if (!route->pci_address && extra->pci_address) {
        route->pci_address = 1;
        route->bus = extra->bus;
        route->device = extra->device;
        route->function = extra->function;
    }
    if (!route->service[0]) lstrcpyA(route->service, extra->service);
    if (!route->location[0]) lstrcpyA(route->location, extra->location);
}

static void discard_unread_port(struct usb_view *v, const struct cf_usb_route *route)
{
    struct usb_row **link = &v->rows_head, *row;
    while ((row = *link) != NULL) {
        /* Private controller identity cannot separate equal public row keys. */
        if (same_path(&row->route, route) &&
            (!route->pci_address || !row->route.pci_address ||
             (route->bus == row->route.bus && route->device == row->route.device &&
              route->function == row->route.function)) &&
            (!route->pci_model || !row->route.pci_model ||
             (route->pci_vendor == row->route.pci_vendor && route->pci_device == row->route.pci_device))) {
            *link = row->next;
            release_row(v, row);
        } else link = &row->next;
    }
}

enum usb_parent_result { USB_PARENT_FAILED, USB_PARENT_FOUND, USB_PARENT_GONE };

static enum usb_parent_result port_parent(struct usb_view *, unsigned, ULONG *);

static const char *root_controller_key(struct usb_view *v, unsigned i, ULONG *parent)
{
    const struct cf_readers *r = v->r;
    struct usb_pnp_cache *cache = v->pnp ? &v->pnp[i] : NULL;
    ULONG size = CF_PNP_BUFFER, child = r->index->nodes[i].data.DevInst;
    if (cache && cache->controller_read) {
        *parent = cache->parent;
        return cache->controller_key;
    }
    if (cache) cache->controller_read = 1;
    cf_zero(v->scratch, sizeof v->scratch);
    if (!cf_r4_charge(v->budget, 1, 0) || r->pnp.id(child, v->scratch, CF_PNP_BUFFER, 0) ||
        bytes_order(v->scratch, "USB\\ROOT_HUB", 12) || port_parent(v, i, parent) != USB_PARENT_FOUND ||
        !cf_r4_node_property(r, v->budget, 1, *parent, SPDRP_DRIVER, 10,
                             REG_SZ, v->scratch, &size, v->scratch) ||
        !complete_sz(v->scratch, size)) return NULL;
    if (cache) {
        cache->controller_key = GlobalAlloc(GMEM_FIXED, size);
        if (cache->controller_key) CopyMemory(cache->controller_key, v->scratch, size);
    }
    return v->scratch;
}

static int controller_from_key(struct usb_view *v, const char *key, ULONG *node, ULONG *root)
{
    const struct cf_readers *r = v->r;
    const char *candidate;
    ULONG child, parent;
    unsigned i;
    int found = 0;
    if (!r->index || !r->index->complete || !r->pnp.id || !r->pnp.parent)
        return 0;
    for (i = 0; i < r->index->count && !v->budget->cut; ++i) {
        if (r->index->nodes[i].enumerator) continue;
        candidate = root_controller_key(v, i, &parent);
        if (!candidate || lstrcmpiA(candidate, key)) continue;
        child = r->index->nodes[i].data.DevInst;
        if (found && (*node != parent || *root != child)) return 0;
        *node = parent;
        *root = child;
        found = 1;
    }
    return found && !v->budget->cut;
}

static int rdc_service(const char *s)
{
    return !lstrcmpiA(s, "RDCTOUCH");
}

#define CF_CM_NO_SUCH_NODE 0x0dUL

static enum usb_parent_result port_parent(struct usb_view *v, unsigned i, ULONG *parent)
{
    struct usb_pnp_cache *cache = v->pnp ? &v->pnp[i] : NULL;
    enum usb_parent_result result;
    ULONG status;
    if (cache && cache->parent_status) {
        *parent = cache->parent;
        return (enum usb_parent_result)(cache->parent_status - 1);
    }
    if (!cf_r4_charge(v->budget, 1, 0)) return USB_PARENT_FAILED;
    *parent = 0;
    status = v->r->pnp.parent(parent, v->r->index->nodes[i].data.DevInst, 0);
    result = !status ? USB_PARENT_FOUND :
             status == CF_CM_NO_SUCH_NODE ? USB_PARENT_GONE : USB_PARENT_FAILED;
    if (cache) {
        cache->parent = *parent;
        cache->parent_status = (BYTE)(result + 1);
    }
    return result;
}

static int child_evidence(struct usb_view *v, const struct cf_pnp_node *child,
                          const struct cf_usb_route *route, const CF_USB_DEVICE_DESCRIPTOR *d,
                          struct usb_evidence *e, int storage)
{
    struct cf_usb_node p;
    unsigned iface;
    DWORD n;
    int c;
    enum cf_legacy_minidriver other = CF_LEGACY_UNREAD;
    cf_r4_usb_walk(v->r, v->budget, child->data.DevInst, &p, v->scratch, &v->hub_ancestry,
                   e->physical_read ? &e->physical : NULL);
    if (p.model_known && (p.usb.vid != d->idVendor || p.usb.pid != d->idProduct)) return 1;
    if (p.contradictory || !p.physical_known || p.physical != e->physical.physical ||
        !p.usb.interface_known || !same_model(&p.usb, d) ||
        !cf_r4_compatible_route(route, &p.route)) return p.physical_known;
    c = class_evidence(v, child);
    if (c == 1) e->hid_child = 1;
    if (c < 0 && !storage) e->readable = 0;
    iface = p.usb.interface_number;
    n = node_property(v, child, SPDRP_SERVICE, 5, REG_SZ, v->scratch);
    p.service[0] = 0;
    if (n) cf_r4_service(p.service, v->scratch, n);
    if (e->mappings[iface]) e->mappings[iface] = 2;
    else {
        e->mappings[iface] = 1;
        e->interface_node[iface] = child->data.DevInst;
    }
    if (rdc_service(p.service) || (!p.service[0] &&
        (cf_r4_touch_stack(v->r, v->budget, 1, child->data.DevInst, v->scratch,
                           e->physical.legacy_touch ? &other : NULL) ||
         (e->physical.legacy_touch && other == CF_LEGACY_NONE)))) e->ownership[iface] = 1;
    else if (!lstrcmpiA(p.service, "HidUsb") || other == CF_LEGACY_HIDUSB) e->windows[iface] = 1;
    return 1;
}

static int live_children(struct usb_view *v, ULONG parent, unsigned depth,
                         const struct cf_usb_route *route, const CF_USB_DEVICE_DESCRIPTOR *d,
                         struct usb_evidence *e, int storage)
{
    const struct cf_pnp_api *api = &v->r->pnp;
    struct cf_pnp_node child;
    ULONG node, status;
    unsigned i, n;
    if (!api->child || !api->sibling || !api->id || !cf_r4_charge(v->budget, 1, 0)) return 0;
    status = api->child(&node, parent, 0);
    for (i = 0; !status && i < CF_PNP_MAX_NODES; ++i) {
        if (!cf_r4_charge(v->budget, 1, 0)) return 0;
        for (n = 0; n < CF_PNP_BUFFER; ++n) v->scratch[n] = (char)0xff;
        if (api->id(node, v->scratch, CF_PNP_BUFFER, 0)) return 0;
        for (n = 0; n < CF_PNP_BUFFER && v->scratch[n]; ++n) {}
        if (!n || n == CF_PNP_BUFFER) return 0;
        if ((v->scratch[0] == 'H' || v->scratch[0] == 'h') &&
            (v->scratch[1] == 'I' || v->scratch[1] == 'i') &&
            (v->scratch[2] == 'D' || v->scratch[2] == 'd') && v->scratch[3] == '\\')
            e->hid_child = 1;
        else if (!depth) {
            cf_zero(&child, sizeof child);
            child.enumerator = 2;
            child.data.DevInst = node;
            if (!child_evidence(v, &child, route, d, e, storage)) return 0;
            if (!e->hid_child && !live_children(v, node, 1, route, d, e, storage)) return 0;
        }
        if (!cf_r4_charge(v->budget, 1, 0)) return 0;
        status = api->sibling(&node, node, 0);
    }
    return status == CF_CM_NO_SUCH_NODE;
}

static void evidence(struct usb_view *v, HANDLE file, unsigned port,
                     const struct cf_usb_route *route, const CF_USB_DEVICE_DESCRIPTOR *d,
                     struct usb_evidence *e, DWORD *error, const struct usb_evidence *original)
{
    const struct cf_pnp_node *node, *child;
    struct cf_usb_identity model;
    char id[256];
    unsigned i;
    int c, storage;
    ULONG parent, flags, problem;
    enum usb_parent_result result;
    unsigned iface;
    DWORD n;
    cf_zero(e, sizeof *e);
    if (!names(v, file, CF_USB_CONNECTION_DRIVERKEY_NAME, port, "device driver key", v->key, error))
        return;
    if (original) {
        const char *indexed_key;
        if (!v->pnp || !v->r->index || original->key_slot >= v->r->index->count) return;
        indexed_key = v->pnp[original->key_slot].key;
        if (!indexed_key) return;
        if (lstrcmpiA(indexed_key, v->key)) {
            e->contradictory = 1;
            return;
        }
        node = &v->r->index->nodes[original->key_slot];
        if (v->r->pnp.status && (!cf_r4_charge(v->budget, 1, 0) ||
            v->r->pnp.status(&flags, &problem, node->data.DevInst, 0))) return;
        n = node_property(v, node, SPDRP_DRIVER, 10, REG_SZ, v->scratch);
        if (!complete_sz(v->scratch, n)) return;
        if (lstrcmpiA(v->scratch, v->key) || node->data.DevInst != original->physical.physical) {
            e->contradictory = 1;
            return;
        }
    } else {
        node = key_node(v, v->key, &e->contradictory);
        if (!node) return;
        e->key_slot = (unsigned)(node - v->r->index->nodes);
    }
    cf_r4_usb_walk(v->r, v->budget, node->data.DevInst, &e->physical, v->scratch,
                   &v->hub_ancestry, NULL);
    e->physical_read = e->physical.physical_known;
    if (e->physical.contradictory) {
        e->contradictory = 1;
        return;
    }
    if (!original && !e->physical.physical_known) {
        n = node_property(v, node, SPDRP_HARDWAREID, 2, REG_MULTI_SZ, v->scratch);
        if (cf_r4_model_id(id, v->scratch, n, REG_MULTI_SZ) && cf_r4_usb_id(id, &model) &&
            !model.interface_known) {
            e->physical.usb = model;
            e->physical.physical = node->data.DevInst;
            e->physical.physical_known = e->physical.model_known = 1;
        }
    }
    if (!e->physical.physical_known || !e->physical.model_known) return;
    if (e->physical.physical != node->data.DevInst || !same_model(&e->physical.usb, d) ||
        !cf_r4_compatible_route(route, &e->physical.route)) {
        e->contradictory = 1;
        return;
    }
    e->joined = 1;
    n = node_property(v, node, SPDRP_SERVICE, 5, REG_SZ, v->scratch);
    if (n) cf_r4_service(e->physical.service, v->scratch, n);
    if (!e->physical.service[0] &&
        cf_r4_touch_stack(v->r, v->budget, 1, node->data.DevInst, v->scratch, NULL)) {
        e->physical.legacy_touch = 1;
        lstrcpyA(e->physical.service, "RDCTOUCH");
    } else if (!rdc_service(e->physical.service)) e->physical.legacy_touch = 0;
    c = class_evidence(v, node);
    storage = c == 2;
    e->readable = c >= 0;
    e->hid_child = c == 1;
    if (original) {
        e->joined = live_children(v, node->data.DevInst, 0, route, d, e, storage);
        return;
    }
    if (!v->r->pnp.parent) {
        e->readable = storage;
        return;
    }
    for (i = 0; i < v->r->index->count && !v->budget->cut; ++i) {
        child = &v->r->index->nodes[i];
        if (child == node) continue;
        result = port_parent(v, i, &parent);
        if (result != USB_PARENT_FOUND) {
            if (result == USB_PARENT_FAILED) e->readable = 0;
            continue;
        }
        if (parent != node->data.DevInst) continue;
        if (child->enumerator) {
            e->hid_child = 1;
            continue;
        }
        if (!child_evidence(v, child, route, d, e, storage) && !storage) e->readable = 0;
    }
    /* The cached class parse is not live PnP evidence. Check the present
     * interface parent chain, even when its capabilities could not be read. */
    if (!e->hid_child) for (i = 0; i < v->r->index->count && !v->budget->cut; ++i) {
        child = &v->r->index->nodes[i];
        if (!child->enumerator) continue;
        if (port_parent(v, i, &parent) != USB_PARENT_FOUND) continue;
        for (iface = 0; iface < 256; ++iface) {
            if (e->mappings[iface] == 1 && e->interface_node[iface] == parent) {
                e->hid_child = 1;
                break;
            }
        }
        if (e->hid_child) break;
    }
}

static int listed(const CF_USB_DEVICE_DESCRIPTOR *d)
{
    static const USHORT ids[][2] = {
#include "usb-report-ids.inc"
        {0, 0}
    };
    unsigned i;
    for (i = 0; i + 1 < sizeof ids / sizeof ids[0]; ++i)
        if (ids[i][0] == d->idVendor && ids[i][1] == d->idProduct) return 1;
    return 0;
}

static int config_gate(const struct usb_evidence *e, const CF_USB_DEVICE_DESCRIPTOR *d)
{
    return e->hid_child || listed(d) || ((!e->joined || !e->readable) &&
           (d->bDeviceClass == 0 || d->bDeviceClass == 3 || d->bDeviceClass == 0xef));
}

static const char *descriptor(struct usb_view *v, HANDLE file, unsigned port, unsigned value,
                             unsigned iface, unsigned length, const char *stage, DWORD *actual)
{
    CF_USB_DESCRIPTOR_REQUEST *req = (CF_USB_DESCRIPTOR_REQUEST *)v->request;
    DWORD got, error, size = USB_PREFIX + length;
    enum cf_r4_result rc;
    *actual = 0;
    if (length > USB_PAYLOAD) return "malformed";
    cf_zero(req, size);
    req->ConnectionIndex = port;
    req->SetupPacket.wValue = (USHORT)value;
    req->SetupPacket.wIndex = (USHORT)iface;
    req->SetupPacket.wLength = (USHORT)length;
    rc = request(v, file, CF_USB_DESCRIPTOR_FROM_CONNECTION, req, size, size,
                 length, stage, &got, &error);
    if (rc == CF_R4_FAILED && error != ERROR_ACCESS_DENIED && value == 0x2200 &&
        v->r->io.descriptor_stall &&
        v->r->io.descriptor_stall(v->r->context, error)) return "stalled";
    if (rc != CF_R4_READ) return io_status(error);
    if (got < USB_PREFIX || got > size) return "malformed";
    *actual = got - USB_PREFIX;
    return *actual == length ? NULL : "short";
}

static int config_layout(struct usb_view *v, unsigned length, unsigned *hid_count)
{
    unsigned i, complete, off, iface, alt, address, seen = 0, active = 0;
    const BYTE *p = v->config;
    if (!cf_r4_descriptor_work(v->budget, length)) return 0;
    if (!rdch_usb_config_valid(p, length, length, 0, &complete) || complete != length) return 0;
    if (!cf_r4_descriptor_work(v->budget, length)) return 0;
    cf_zero(v->alternatives, sizeof v->alternatives);
    cf_zero(v->hid_number, sizeof v->hid_number);
    cf_zero(v->endpoint_owner, sizeof v->endpoint_owner);
    *hid_count = 0;
    for (off = 9; off < length; off += p[off]) {
        if (p[off + 1] == 5 && active) {
            address = p[off + 2];
            if (!v->endpoint_owner[address]) v->endpoint_owner[address] = (USHORT)active;
            else if (v->endpoint_owner[address] != active) v->endpoint_owner[address] = 0xffff;
        }
        if (p[off + 1] != 4) continue;
        iface = p[off + 2];
        active = iface + 1;
        alt = p[off + 3];
        if (v->alternatives[iface][alt / 8] & (1U << (alt & 7))) return 0;
        v->alternatives[iface][alt / 8] |= (BYTE)(1U << (alt & 7));
        if (p[off + 5] == 3 && !v->hid_number[iface]) {
            v->hid_number[iface] = 1;
            ++*hid_count;
        }
    }
    for (iface = 0; iface != 256; ++iface)
        for (i = 0; i != 32; ++i)
            if (v->alternatives[iface][i]) {
                ++seen;
                break;
            }
    return seen == p[4];
}

static const char *configuration(struct usb_view *v, HANDLE hub, unsigned port,
                                 const struct usb_connection *c, unsigned *length,
                                 unsigned *hid_count, const char **stage, int repeat)
{
    BYTE chosen[9];
    DWORD actual;
    unsigned i, matches = 0, index = 0, size;
    const BYTE *data = v->request + USB_PREFIX;
    const char *status, *first_failure = NULL;
    *stage = config_header_stage;
    for (i = 0; i < c->info.DeviceDescriptor.bNumConfigurations; ++i) {
        status = descriptor(v, hub, port, 0x200 | i, 0, 9, *stage, &actual);
        if (v->stop || v->budget->cut) return status;
        if (!status) {
            if (!cf_r4_descriptor_work(v->budget, 9)) return "failed";
            if (data[0] != 9 || data[1] != 2 || rdch_get16(data + 2) < 9 || !data[5])
                status = "malformed";
        }
        if (status) {
            if (!first_failure) first_failure = status;
            continue;
        }
        if (data[5] == c->info.CurrentConfigurationValue ||
            (!c->info.CurrentConfigurationValue && c->info.DeviceDescriptor.bNumConfigurations == 1)) {
            ++matches;
            index = i;
            CopyMemory(chosen, data, sizeof chosen);
        }
    }
    if (first_failure) return first_failure;
    if (matches != 1) return "malformed";
    size = rdch_get16(chosen + 2);
    *stage = config_body_stage;
    status = descriptor(v, hub, port, 0x200 | index, 0, size, *stage, &actual);
    if (status) return status;
    if (!cf_r4_descriptor_work(v->budget, size)) return "failed";
    if (bytes_order(chosen, data, sizeof chosen)) return "malformed";
    if (repeat) return size == *length && !bytes_order(v->config, data, size) ? NULL : "changed while read";
    CopyMemory(v->config, data, size);
    if (!config_layout(v, size, hid_count)) return "malformed";
    *length = size;
    return NULL;
}

static int matching_pipe(const struct usb_connection *c, const BYTE *p)
{
    unsigned i, matches = 0;
    if (!c->complete || !c->info.CurrentConfigurationValue) return 0;
    for (i = 0; i < c->info.NumberOfOpenPipes; ++i)
        if (!bytes_order(&c->pipes[i].EndpointDescriptor, p, 7)) ++matches;
    return matches == 1;
}

static struct usb_setting select_setting(struct usb_view *v, const struct usb_connection *c,
                                         unsigned length, unsigned iface)
{
    struct usb_setting s = {0, 0, 0, 0}, unique = {0, 0, 0, 0}, matched = {0, 0, 0, 0};
    unsigned off, next, n, i, count = 0, matches = 0, report_count, endpoints, in;
    unsigned hid_descriptors, first = 0, first_size = 0, active_pipes = 0;
    DWORD addresses, bit;
    int pipe, hid, equivalent = 1;
    const BYTE *p = v->config, *q;
    if (!cf_r4_descriptor_work(v->budget, 2UL * length)) return s;
    if (c->complete) for (i = 0; i < c->info.NumberOfOpenPipes; ++i)
        if (v->endpoint_owner[c->pipes[i].EndpointDescriptor.bEndpointAddress] == iface + 1)
            ++active_pipes;
    for (off = 9; off < length; off = next) {
        next = off + p[off];
        if (p[off + 1] != 4 || p[off + 2] != iface) continue;
        ++count;
        hid = p[off + 5] == 3;
        pipe = 1;
        cf_zero(&s, sizeof s);
        s.offset = off;
        report_count = endpoints = in = hid_descriptors = 0;
        addresses = 0;
        for (; next < length && p[next + 1] != 4; next += n) {
            q = p + next;
            n = q[0];
            if (q[1] == 0x21 && hid) {
                ++hid_descriptors;
                if (n >= 6 && n == 6 + 3U * q[5])
                    for (i = 6; i < n; i += 3)
                        if (q[i] == 0x22) {
                            ++report_count;
                            s.length = rdch_get16(q + i + 1);
                        }
            } else if (q[1] == 5) {
                ++endpoints;
                bit = 1UL << ((q[2] & 15) + ((q[2] & 0x80) ? 16 : 0));
                if ((addresses & bit) || v->endpoint_owner[q[2]] != iface + 1 ||
                    !matching_pipe(c, q)) pipe = 0;
                addresses |= bit;
                if ((q[2] & 0x80) && (q[3] & 3) == 3) {
                    ++in;
                    s.packet = rdch_get16(q + 4);
                }
            }
        }
        if (report_count != 1 || hid_descriptors != 1) s.length = 0;
        pipe = pipe && c->complete && endpoints == p[off + 4] && endpoints == active_pipes;
        if (!pipe || in != 1) s.packet = 0;
        if (s.packet) s.uses_pipes = 1;
        if (count == 1) {
            unique = s;
            first = off;
            first_size = next - off;
        } else if (equivalent &&
                   (first_size != next - off || bytes_order(p + first + 4, p + off + 4, first_size - 4)))
            equivalent = 0;
        if (pipe) {
            matched = s;
            matched.uses_pipes = 1;
            ++matches;
        }
    }
    if (matches == 1) return matched;
    if (count && equivalent) return unique;
    cf_zero(&s, sizeof s);
    return s;
}

static unsigned transaction_bytes(unsigned word, unsigned speed)
{
    unsigned packet = word & 0x7ff, extra = (word >> 11) & 3;
    if ((word & 0xe000) || extra == 3 || (extra && speed != 3) ||
        packet > 1024 || (speed == 1 && packet > 8) ||
        (speed == 2 && packet > 64)) return 0;
    if (speed == 3 && ((extra == 1 && packet < 513) || (extra == 2 && packet < 683))) return 0;
    return packet;
}


static int same_fact(const struct cf_hid_fact *f, const struct usb_evidence *e,
                     const CF_USB_DEVICE_DESCRIPTOR *d, const struct cf_usb_route *route,
                     unsigned iface, unsigned hid_count)
{
    return f->physical_known && f->physical == e->physical.physical &&
           (!f->attributes || (f->vid == d->idVendor && f->pid == d->idProduct &&
                              f->revision == d->bcdDevice)) &&
           cf_r4_compatible_route(&f->route, route) &&
           (f->interface_known ? f->interface_number == iface : hid_count == 1);
}

static int class_usage(struct usb_view *v, const struct usb_evidence *e,
                       const CF_USB_DEVICE_DESCRIPTOR *d, const struct cf_usb_route *route,
                       unsigned iface, unsigned hid_count, int *single)
{
    unsigned i, saved = v->staged_count;
    int input = 0, found = 0, conflict = 0;
    *single = 0;
    if (!e->joined) return 0;
    for (i = 0; i < v->fact_count; ++i) {
        const struct cf_hid_fact *f = &v->facts[i];
        if (!f->physical_known || f->physical != e->physical.physical) continue;
        if (f->interface_known && f->interface_number != iface) {
            if (!v->hid_number[f->interface_number]) conflict = 1;
            continue;
        }
        if (!f->interface_known && hid_count != 1) continue;
        if (!same_fact(f, e, d, route, iface, hid_count) || !f->attributes || !f->classified)
            break;
        found = 1;
        if (!f->interface_known) *single = 1;
        if (cf_hid_input(f->page, f->usage)) input = 1;
        else v->staged_pages[v->staged_count++] = f->page;
    }
    if (i != v->fact_count || (*single && conflict)) {
        v->staged_count = saved;
        return 0;
    }
    return input ? 1 : found ? 2 : 0;
}

/* Snapshot the present interface set and its node associations once per USB report.
 * Each row still reopens and verifies the HID collections it depends on. */
static int live_hid_index(struct usb_view *v)
{
    const struct cf_readers *r = v->r;
    struct usb_live_hid *entry;
    SP_DEVINFO_DATA info;
    GUID guid;
    HDEVINFO set;
    DWORD i, error;
    unsigned j, size;
    const char *path;
    int rc;
    if (v->live_read) return v->live_complete;
    v->live_read = 1;
    if (!cf_r4_has_hid(r) || !cf_r4_charge(v->budget, 1, 0)) return 0;
    r->hid.guid(&guid);
    if (!cf_r4_charge(v->budget, 1, 0)) return 0;
    set = r->pnp.devices(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return 0;
    v->live_hid = GlobalAlloc(GMEM_FIXED, CF_HID_LIMIT * sizeof *v->live_hid);
    if (v->live_hid) for (i = 0; i <= CF_HID_LIMIT; ++i) {
        rc = cf_r4_interface(r, v->budget, 1, set, &guid, i, v->reply, &info, &error);
        if (!rc && error == ERROR_NO_MORE_ITEMS) {
            v->live_complete = 1;
            break;
        }
        if (rc != 1 || i == CF_HID_LIMIT) break;
        entry = &v->live_hid[i];
        path = ((const CF_SP_INTERFACE_DETAIL *)v->reply)->DevicePath;
        size = lstrlenA(path) + 1;
        entry->path = GlobalAlloc(GMEM_FIXED, size);
        if (!entry->path) break;
        CopyMemory(entry->path, path, size);
        entry->node = info.DevInst;
        for (j = 0; j < i; ++j)
            if (v->live_hid[j].node == entry->node) break;
        if (j < i) entry->ancestry = v->live_hid[j].ancestry;
        else cf_r4_usb_map(r, v->budget, entry->node, &entry->ancestry, v->scratch);
        ++v->live_count;
        if (v->budget->cut) break;
    }
    r->pnp.destroy(set);
    return v->live_complete;
}

static void release_live_hid(struct usb_view *v)
{
    unsigned i;
    for (i = 0; i < v->live_count; ++i) GlobalFree(v->live_hid[i].path);
    if (v->live_hid) GlobalFree(v->live_hid);
}

static int live_class(struct usb_view *v, const struct usb_evidence *e, const struct cf_usb_route *route,
                      const CF_USB_DEVICE_DESCRIPTOR *d, const BYTE *used, unsigned hid_count,
                      int single)
{
    const struct cf_readers *r = v->r;
    const struct usb_live_hid *entry;
    const struct cf_usb_node *p;
    struct cf_usb_node current;
    BYTE seen[CF_HID_LIMIT] = {0};
    CF_HIDD_ATTRIBUTES a;
    CF_HIDP_CAPS caps;
    CF_HID_PREPARSED pp;
    HANDLE file;
    DWORD error;
    unsigned i, iface, fact;
    int ok;
    if (!live_hid_index(v)) return 0;
    for (i = 0; i < v->live_count; ++i) {
        entry = &v->live_hid[i];
        p = &entry->ancestry;
        if (!p->physical_known || p->physical != e->physical.physical) continue;
        cf_r4_usb_walk(r, v->budget, entry->node, &current, v->scratch, &v->hub_ancestry,
                       e->physical_read ? &e->physical : NULL);
        if (!current.physical_known || current.physical != p->physical ||
            current.contradictory || current.usb.interface_known != p->usb.interface_known ||
            (current.usb.interface_known && current.usb.interface_number != p->usb.interface_number))
            return 0;
        p = &current;
        if ((p->model_known && !same_model(&p->usb, d)) ||
            !cf_r4_compatible_route(route, &p->route)) return 0;
        if (p->usb.interface_known) {
            iface = p->usb.interface_number;
            if (single && !v->hid_number[iface]) return 0;
            if (!used[iface]) continue;
        } else {
            if (hid_count != 1) return 0;
            for (iface = 0; iface < 256 && !used[iface]; ++iface) {}
            if (iface == 256) return 0;
        }
        for (fact = 0; fact < v->fact_count; ++fact)
            if (v->facts[fact].node == entry->node && !seen[fact] &&
                v->facts[fact].attributes && v->facts[fact].classified &&
                same_fact(&v->facts[fact], e, d, route, iface, hid_count) &&
                v->facts[fact].interface_known == p->usb.interface_known) break;
        if (fact == v->fact_count || !cf_r4_charge(v->budget, 1, 0)) return 0;
        file = r->io.open(r->context, entry->path, 0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING, 0, &error);
        if (file == INVALID_HANDLE_VALUE) return 0;
        cf_zero(&a, sizeof a);
        a.Size = sizeof a;
        pp = NULL;
        ok = cf_r4_charge(v->budget, 1, 0) && r->hid.attributes(file, &a) &&
             a.Size == sizeof a && a.VendorID == d->idVendor && a.ProductID == d->idProduct &&
             a.VersionNumber == d->bcdDevice &&
             cf_r4_charge(v->budget, 1, 0) && r->hid.preparsed(file, &pp) && pp &&
             cf_r4_charge(v->budget, 1, 0) && r->hid.caps(pp, &caps) == CF_HIDP_SUCCESS;
        if (pp) r->hid.free_preparsed(pp);
        r->io.close(r->context, file);
        if (!ok || caps.UsagePage != v->facts[fact].page || caps.Usage != v->facts[fact].usage) return 0;
        seen[fact] = 1;
    }
    for (iface = 0; iface < 256; ++iface) {
        if (!used[iface]) continue;
        for (fact = 0; fact < v->fact_count; ++fact)
            if (same_fact(&v->facts[fact], e, d, route, iface, hid_count) && !seen[fact]) return 0;
    }
    return 1;
}

static void descriptor_bytes(void *context, const char *p, unsigned n)
{
    struct usb_view *v = context;
    rdch_out_bytes(&v->stage, p, n);
    if (n == 2 && p[0] == '\r' && ++v->descriptor_lines == USB_PORT_LIMIT) {
        v->descriptor.cut = 1;
        v->descriptor_line_cut = 1;
    }
}

static void descriptor_begin(struct usb_view *v, unsigned following)
{
    DWORD room = v->stage.cap - v->stage.used;
    DWORD desc_room = RDCH_OUT_DESCRIPTOR_CAP - v->descriptor_used;
    /* Leave space for the following text, the after-cut line and both cut notes. */
    following += sizeof("After the cut, not judged.\r\n") + 2 * sizeof(RDCH_OUT_CUT_NOTE) + 2;
    room = room > following ? room - following : 0;
    rdch_out_init(&v->descriptor, descriptor_bytes, v, room < desc_room ? room : desc_room);
    v->descriptor_line_cut = v->descriptor_lines >= USB_PORT_LIMIT;
    if (v->descriptor_line_cut) v->descriptor.cut = 1;
}

static void descriptor_end(struct usb_view *v)
{
    v->descriptor_used += v->descriptor.used;
    if (v->descriptor.cut) {
        if (v->descriptor_line_cut || !v->descriptor.used)
            rdch_out_text(&v->stage, RDCH_OUT_CUT_NOTE);
        rdch_out_text(&v->stage, "After the cut, not judged.\r\n");
        v->incomplete = 1;
    }
}

static void identity_text(struct cf_output *o, const struct cf_usb_route *route,
                          const CF_USB_DEVICE_DESCRIPTOR *d)
{
    cf_text(o, "VID: ");
    cf_hex(o, d->idVendor, 4);
    cf_text(o, "\r\nPID: ");
    cf_hex(o, d->idProduct, 4);
    cf_text(o, "\r\nbcdDevice: ");
    cf_hex(o, d->bcdDevice, 4);
    cf_text(o, "\r\n");
    cf_usb_route_text(o, route);
}

static void config_text(struct usb_view *v, const CF_USB_DEVICE_DESCRIPTOR *d, unsigned n,
                        unsigned following)
{
    struct rdch_usb usb;
    if (!cf_r4_descriptor_work(v->budget, 18 + 3UL * n)) return;
    descriptor_begin(v, following);
    rdch_out_text(&v->descriptor, "USB descriptors\r\n");
    rdch_usb_dump_verified(&v->descriptor, &usb, (const BYTE *)d, v->config, n);
    descriptor_end(v);
}

static void measure_descriptor_text(void *context, const char *bytes, unsigned size)
{
    (void)context;
    (void)bytes;
    (void)size;
}

static void short_text(struct rdch_out *out, unsigned actual, unsigned declared)
{
    rdch_out_text(out, "Descriptor read status: short\r\n");
    rdch_findings_short(out, actual, declared);
}

static unsigned short_finding_size(unsigned actual, unsigned declared)
{
    struct rdch_out measured;
    rdch_out_init(&measured, measure_descriptor_text, NULL, RDCH_OUT_DESCRIPTOR_CAP);
    short_text(&measured, actual, declared);
    return measured.used;
}

static void report_text(struct usb_view *v, unsigned actual, unsigned declared, unsigned packet)
{
    static const struct rdch_snapshot_block empty = {0, 0, NULL};
    struct rdch_usb_input input = {0, 0, 0};
    DWORD passes = 2 + v->hid.reports[0] + v->hid.reports[1] + v->hid.reports[2];
    cf_text(&v->stage_out, "Report descriptor\r\n");
    decimal_line(&v->stage_out, "Length as read: ", actual);
    decimal_line(&v->stage_out, "Declared length: ", declared);
    if (actual < declared) {
        short_text(&v->stage, actual, declared);
        return;
    }
    if (!cf_r4_descriptor_work(v->budget, passes * actual)) return;
    descriptor_begin(v, 0);
    rdch_out_dump(&v->descriptor, v->request + USB_PREFIX, actual, 0);
    rdch_hid_dump(&v->descriptor, &v->hid, v->request + USB_PREFIX, actual);
    if (!v->descriptor.cut) {
        input.packet = packet;
        rdch_findings(&v->descriptor, &v->hid, actual, declared, 0, &input, &empty, &empty);
    }
    descriptor_end(v);
}

static int classify(struct usb_view *v, unsigned size, unsigned *allowed)
{
    unsigned i, page, usage;
    *allowed = 0;
    if (!cf_r4_descriptor_work(v->budget, size)) return 0;
    rdch_hid_dump(NULL, &v->hid, v->request + USB_PREFIX, size);
    if (v->hid.unsupported || v->hid.invalid_roots || v->hid.invalid_main || !v->hid.roots ||
        v->hid.root_bytes != size || v->hid.walk.local.count)
        return 0;
    for (i = 0; i < RDCH_HID_FAULTS; ++i)
        if (v->hid.fault_at[i] != (unsigned)-1) return 0;
    for (i = 0; i < v->hid.roots; ++i) {
        page = (unsigned)(v->hid.root_usage[i] >> 16);
        usage = (unsigned)(v->hid.root_usage[i] & 0xffff);
        if (cf_hid_input(page, usage)) ++*allowed;
        else v->staged_pages[v->staged_count++] = (USHORT)page;
    }
    return 1;
}

static int ownership_match(struct usb_view *v, const struct usb_evidence *e,
                        const CF_USB_DEVICE_DESCRIPTOR *d, unsigned iface,
                        const struct cf_usb_route *route, const char *service, unsigned *ordinal)
{
    struct cf_hid_fact fact;
    *ordinal = (unsigned)-1;
    cf_zero(&fact, sizeof fact);
    fact.physical_known = e->joined;
    fact.physical = e->physical.physical;
    fact.attributes = fact.interface_known = 1;
    fact.interface_number = (BYTE)iface;
    fact.vid = d->idVendor;
    fact.pid = d->idProduct;
    fact.revision = d->bcdDevice;
    fact.route = *route;
    return v->owner && v->owner(v->owner_context, &fact, "", service, ordinal);
}

static void served_text(struct usb_view *v, const struct usb_evidence *e,
                        const CF_USB_DEVICE_DESCRIPTOR *d, unsigned iface,
                        const struct cf_usb_route *route)
{
    unsigned ordinal;
    if (ownership_match(v, e, d, iface, route, "RDCTOUCH", &ordinal) &&
        ordinal != (unsigned)-1) {
        cf_text(&v->stage_out, "see Device ");
        cf_device_number(&v->stage_out, ordinal);
        cf_text(&v->stage_out, "\r\n");
    } else cf_text(&v->stage_out, "The matching Device entry could not be identified.\r\n");
}

static int owned(const struct usb_evidence *e, unsigned iface, int single_hid)
{
    return e->mappings[iface] < 2 && !e->windows[iface] &&
           (e->ownership[iface] || (single_hid && !e->mappings[iface] &&
                                    rdc_service(e->physical.service)));
}

static void part_limit(struct usb_view *v)
{
    v->budget->cut = 1;
    v->stop = v->incomplete = 1;
}

static void publish_device(struct usb_view *v, const struct cf_usb_route *route,
                           const CF_USB_DEVICE_DESCRIPTOR *d, const struct usb_slice *slice,
                           unsigned identity_item, unsigned identity_end,
                           unsigned config_item, unsigned config_end)
{
    static const char empty[] = "";
    struct usb_text text[5];
    const struct usb_slice *item;
    const char *buffer = v->stage_buffer;
    unsigned i, named = 256, input = 256, first = 256, spans, start, end;
    for (i = 0; i < 256; ++i) {
        item = &slice[i];
        if (item->rejected) continue;
        if (first == 256 && item->bytes != slice[i + 1].bytes) first = i;
        if (named == 256 && item->named) named = i;
        if (input == 256 && item->input) input = i;
    }
    if (first == 256 && slice[0].bytes) {
        text[0].bytes = buffer;
        text[0].size = slice[0].bytes;
        queue_row(v, route, d, 256, USB_NO_ALIAS, empty, empty, text, 1, NULL, 0, 0);
    }
    for (i = 0; i < 256 && !v->stop; ++i) {
        item = &slice[i];
        if (item->rejected) continue;
        start = item->bytes;
        end = slice[i + 1].bytes;
        spans = 0;
        if (i == first && slice[0].bytes) {
            text[spans].bytes = buffer;
            text[spans++].size = slice[0].bytes;
        }
        if (i == named && identity_item < 256 && slice[identity_item].rejected) {
            text[spans].bytes = buffer + slice[identity_item].bytes;
            text[spans++].size = identity_end - slice[identity_item].bytes;
        }
        if (i == input && config_item < 256 && slice[config_item].rejected) {
            text[spans].bytes = buffer + start;
            text[spans++].size = item->after_interface - start;
            text[spans].bytes = buffer + slice[config_item].after_interface;
            text[spans++].size = config_end - slice[config_item].after_interface;
            start = item->after_interface;
        }
        text[spans].bytes = buffer + start;
        text[spans++].size = end - start;
        queue_row(v, route, d, i, USB_NO_ALIAS, item->state ? report_stage : empty,
                  item->state ? item->state : empty, text, spans, v->staged_pages + item->pages,
                  slice[i + 1].pages - item->pages, slice[i + 1].unknown - item->unknown);
    }
    finish_rows(v);
}

static void inspect_port(struct usb_view *v, HANDLE hub, unsigned port,
                         struct cf_usb_route *route, const struct usb_connection *c)
{
    const CF_USB_DEVICE_DESCRIPTOR *d = &c->info.DeviceDescriptor;
    struct cf_usb_route walked, live_route;
    struct usb_setting setting;
    struct port_work *work;
    struct usb_slice *item;
    DWORD error, actual, used_before = v->descriptor_used;
    unsigned lines_before = v->descriptor_lines;
    unsigned length = 0, hid_count = 0, allowed, iface = 256, ordinal;
    unsigned identity_item = 256, identity_end = 0, config_item = 256, config_end = 0;
    int named = 0, single, repeat_config = 0, pipe_dependency = 0;
    int classified, input, class_ok, incomplete = 0, changed_item = 0;
    unsigned i;
    const char *status = NULL, *stage = NULL, *message = NULL;
    work = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *work);
    if (!work) {
        v->incomplete = 1;
        return;
    }
    route->speed = c->speed;
    walked = *route;
    evidence(v, hub, port, route, d, &work->original, &error, 0);
    if (v->pending->request) goto timed_out;
    if (v->budget->cut) goto discard;
    if (work->original.contradictory) {
        failure(v, route, USB_NO_ALIAS, "device driver key", "changed while read", NULL, 0);
        goto done;
    }
    if (work->original.joined) enrich_route(route, &work->original.physical.route);
    begin_row(v);
    v->staged_count = v->staged_unknown = 0;
    if (error != ERROR_SUCCESS && error != ERROR_NOT_SUPPORTED && error != ERROR_INVALID_FUNCTION &&
        error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
        status = error == ERROR_INVALID_DATA ? "malformed" : io_status(error);
        if (!not_given(status)) incomplete = 1;
        status_text(&v->stage_out, route, USB_NO_ALIAS, 256, "device driver key", status,
                    error == ERROR_ACCESS_DENIED ? refused : request_failed, 0);
        status = NULL;
    }
    if (config_gate(&work->original, d)) {
        status = configuration(v, hub, port, c, &length, &hid_count, &stage, 0);
        if (v->pending->request) goto timed_out;
        if (v->budget->cut) goto discard;
        if (status) {
            if (!not_given(status)) incomplete = 1;
            status_text(&v->stage_out, route, USB_NO_ALIAS, 256, stage, status,
                        !lstrcmpA(status, "refused") ? refused : request_failed, 1);
        }
    }
    if (listed(d)) {
        identity_text(&v->stage_out, route, d);
        named = 1;
    }
    for (iface = 0; iface < 256 && !v->stage.cut; ++iface) {
        item = &work->slices[iface];
        item->bytes = v->stage.used;
        item->pages = v->staged_count;
        item->unknown = v->staged_unknown;
        if (!work->original.ownership[iface] && (!v->hid_number[iface] || !length)) continue;
        work->bindings[iface] = 1;
        if (owned(&work->original, iface, length && hid_count == 1)) {
            if (!named) {
                identity_text(&v->stage_out, route, d);
                identity_item = iface;
                identity_end = v->stage.used;
            }
            named = item->named = 1;
            decimal_line(&v->stage_out, "Interface: ", iface);
            served_text(v, &work->original, d, iface, route);
            continue;
        }
        if (!length || !v->hid_number[iface]) continue;
        if (work->original.mappings[iface] > 1 ||
            (!work->original.windows[iface] && ownership_match(v, &work->original, d, iface, route, NULL, &ordinal))) {
            ++v->staged_unknown;
            incomplete = 1;
            continue;
        }
        setting = select_setting(v, c, length, iface);
        if (v->budget->cut) goto discard;
        work->settings[iface] = setting;
        work->bindings[iface] = setting.uses_pipes ? 2 : 1;
        pipe_dependency |= setting.uses_pipes != 0;
        status = setting.length ? descriptor(v, hub, port, 0x2200, iface, setting.length,
                                             report_stage, &actual) : "absent";
        if (v->pending->request) goto timed_out;
        if (v->budget->cut) goto discard;
        classified = !status && classify(v, actual, &allowed);
        if (v->budget->cut) goto discard;
        class_ok = classified ? 0 : class_usage(v, &work->original, d, route, iface, hid_count, &single);
        if (class_ok) {
            work->fallback[iface] = single ? 2 : 1;
            repeat_config |= single;
        }
        input = classified ? allowed != 0 : class_ok == 1;
        if (!classified && !class_ok) {
            ++v->staged_unknown;
            if (!status || !not_given(status)) incomplete = 1;
        }
        if (!input && !status && !classified) status = "malformed";
        if (!input && !status) continue;
        item->input = item->named = input;
        if (input && !named) {
            identity_text(&v->stage_out, route, d);
            identity_item = iface;
            identity_end = v->stage.used;
            named = 1;
        }
        decimal_line(&v->stage_out, "Interface: ", iface);
        item->after_interface = v->stage.used;
        if (input && config_item == 256) {
            unsigned following = sizeof("Report descriptor\r\n") +
                                 sizeof("Length as read: ") + sizeof("Declared length: ") + 14;
            if (status && !lstrcmpA(status, "short"))
                following += short_finding_size(actual, setting.length);
            else following += sizeof("The report descriptor includes collections whose details are withheld.\r\n");
            config_text(v, d, length, following);
            config_item = iface;
            config_end = v->stage.used;
        }
        if (v->budget->cut) goto discard;
        if (input && classified && allowed == v->hid.roots)
            report_text(v, actual, setting.length, transaction_bytes(setting.packet, c->speed));
        else if (input && classified)
            cf_text(&v->stage_out, "The report descriptor includes collections whose details are withheld.\r\n");
        else if (input && status && !lstrcmpA(status, "short")) {
            report_text(v, actual, setting.length, 0);
            incomplete = 1;
        } else if (status || (input && !classified)) {
            if (!status) status = "malformed";
            item->state = status;
            message = !lstrcmpA(status, "refused") ? refused :
                      !lstrcmpA(status, "stalled") ? "The device refused this request.\r\n" :
                      !lstrcmpA(status, "failed") ? request_failed : NULL;
            status_text(&v->stage_out, route, USB_NO_ALIAS, 256, report_stage, status, message, 1);
            if (!not_given(status) && (lstrcmpA(status, "stalled") || !class_ok)) incomplete = 1;
        }
    }
    if (v->stage.cut) {
        v->output_cut = v->incomplete = v->stop = 1;
        goto discard;
    }
    work->slices[256].bytes = v->stage.used;
    work->slices[256].pages = v->staged_count;
    work->slices[256].unknown = v->staged_unknown;
    if (v->budget->cut) goto discard;
    if (repeat_config) {
        evidence(v, hub, port, route, d, &work->current, &error, &work->original);
        if (v->pending->request) goto timed_out;
        if (v->budget->cut) goto discard;
        if (!work->current.joined || work->current.physical.physical != work->original.physical.physical ||
            !config_gate(&work->current, d)) {
            status = "changed while read";
            goto changed;
        }
        status = configuration(v, hub, port, c, &length, &hid_count, &stage, 1);
        if (v->pending->request) goto timed_out;
        if (status) {
            message = !lstrcmpA(status, "refused") ? refused : request_failed;
            goto changed;
        }
    }
    status = connection(v, hub, port, 1, &work->latest, &error);
    if (v->pending->request) goto timed_out;
    if (v->budget->cut) goto discard;
    if (status && lstrcmpA(status, "incomplete pipe list")) {
        message = error == ERROR_ACCESS_DENIED ? refused : request_failed;
        goto changed;
    }
    if (work->latest.info.ConnectionStatus != 1 || work->latest.info.DeviceAddress != c->info.DeviceAddress ||
        work->latest.info.DeviceIsHub != c->info.DeviceIsHub ||
        work->latest.info.CurrentConfigurationValue != c->info.CurrentConfigurationValue ||
        bytes_order(d, &work->latest.info.DeviceDescriptor, sizeof *d)) {
        status = "changed while read";
        message = NULL;
        goto changed;
    }
    for (i = 0; pipe_dependency && i < 256; ++i) if (work->bindings[i] == 2) {
        setting = select_setting(v, &work->latest, length, i);
        if (v->budget->cut) goto discard;
        if (!work->latest.complete || work->latest.speed != c->speed ||
            setting.uses_pipes != work->settings[i].uses_pipes || setting.offset != work->settings[i].offset ||
            setting.length != work->settings[i].length || setting.packet != work->settings[i].packet)
            changed_item = work->slices[i].rejected = 1;
    }
    if (work->original.joined) {
        evidence(v, hub, port, route, d, &work->current, &error, &work->original);
        if (v->pending->request) goto timed_out;
        if (v->budget->cut) goto discard;
        live_route = walked;
        enrich_route(&live_route, &work->current.physical.route);
        if (!work->current.joined || work->current.physical.physical != work->original.physical.physical ||
            route_order(route, &live_route)) {
            status = work->current.joined || work->current.contradictory ? "changed while read" : io_status(error);
            message = work->current.joined || work->current.contradictory ? NULL :
                      (error == ERROR_ACCESS_DENIED ? refused : request_failed);
            goto changed;
        }
        for (i = 0; i < 256; ++i) if (work->bindings[i] &&
            (owned(&work->current, i, length && hid_count == 1) !=
             owned(&work->original, i, length && hid_count == 1) ||
             work->current.mappings[i] != work->original.mappings[i] ||
             (work->current.mappings[i] == 1 && work->current.interface_node[i] != work->original.interface_node[i]) ||
             work->current.ownership[i] != work->original.ownership[i] || work->current.windows[i] != work->original.windows[i])) {
            changed_item = work->slices[i].rejected = 1;
        }
        for (i = 0; i < 256; ++i) if (work->fallback[i] && !work->slices[i].rejected) {
            work->single_used[i] = 1;
            if (!live_class(v, &work->current, route, d, work->single_used, hid_count, work->fallback[i] == 2))
                changed_item = work->slices[i].rejected = 1;
            work->single_used[i] = 0;
            if (v->budget->cut) goto discard;
        }
    }
    if (v->budget->cut) goto discard;
    publish_device(v, route, d, work->slices, identity_item, identity_end, config_item, config_end);
    if (v->stop) goto discard;
    if (changed_item)
        failure(v, route, USB_NO_ALIAS, recheck_stage, "changed while read", NULL, 0);
    v->incomplete |= incomplete;
    goto done;

timed_out:
    v->deadline = 1;
    v->deadline_route = *route;
    v->deadline_alias = USB_NO_ALIAS;
    v->deadline_iface = v->pending->stage == report_stage ? iface : 256;
    goto discard;
changed:
    if (!v->budget->cut) failure(v, route, USB_NO_ALIAS, recheck_stage, status, message, 0);
discard:
    if (v->stop || v->budget->cut) discard_device_group(v, route, d);
    v->descriptor_used = used_before;
    v->descriptor_lines = lines_before;
done:
    GlobalFree(work);
}


static const char *const controller_open_stage = "controller open";
static const char *const hub_open_stage = "hub open";
static const char *const root_stage = "root hub name";
static const char *const downstream_stage = "downstream hub name";
static const char *const hub_info_stage = "hub information";
static const char *const controller_key_stage = "controller driver key";

static int hub_path(char *path, const char *name)
{
    if (name[0] == '\\') {
        if (name[1] == '\\' && (name[2] == '?' || name[2] == '.') && name[3] == '\\')
            name += 4;
        else if (name[1] == '?' && name[2] == '?' && name[3] == '\\')
            name += 4;
        else return 0;
    }
    if (!*name || lstrlenA(name) >= CF_PNP_BUFFER - 4) return 0;
    lstrcpyA(path, "\\\\.\\");
    lstrcpyA(path + 4, name);
    return 1;
}

static unsigned add_hub(struct usb_view *v, const struct cf_usb_route *route, unsigned alias)
{
    unsigned i;
    if (!hub_path(v->key, v->name)) {
        failure(v, route, alias, route->depth ? downstream_stage : root_stage, "malformed", NULL, 0);
        return 0;
    }
    for (i = 0; i < v->hubs; ++i) {
        if (lstrcmpiA(v->hub[i].path, v->key) &&
            (route->depth || v->hub[i].route.depth || !route->controller_known ||
             !v->hub[i].route.controller_known ||
             route->controller_node != v->hub[i].route.controller_node)) continue;
        if (!route->depth && !v->hub[i].route.depth &&
            cf_r4_compatible_route(&v->hub[i].route, route))
            enrich_route(&v->hub[i].route, route);
        return 0;
    }
    if (v->hubs == USB_HUB_LIMIT) {
        part_limit(v);
        return 0;
    }
    i = v->hubs++;
    lstrcpyA(v->hub[i].path, v->key);
    v->hub[i].route = *route;
    v->hub[i].alias = alias;
    return i + 1;
}

static void close_file(struct usb_view *v, HANDLE file)
{
    if (!v->pending->request) v->r->io.close(v->r->context, file);
}

static void walk_hub(struct usb_view *v, unsigned index)
{
    struct usb_hub *h = &v->hub[index - 1];
    struct cf_usb_route route;
    struct usb_connection c, check_connection;
    CF_USB_NODE_INFORMATION info;
    DWORD got, error, name_error;
    HANDLE file;
    unsigned port, child, ports;
    USHORT *next = &h->child;
    const char *status;
    enum cf_r4_result rc;
    if (v->stop || v->budget->cut) return;
    file = cf_r4_open_usb(v->r, v->budget, h->path, &error);
    if (file == INVALID_HANDLE_VALUE) {
        if (!v->budget->cut)
            failure(v, &h->route, h->alias, hub_open_stage,
                    vanished(error) ? "changed while read" : io_status(error),
                    error == ERROR_ACCESS_DENIED ?
                    "USB hub could not be opened.\r\nWindows refused this request without administrator rights.\r\n" :
                    vanished(error) ? NULL : "USB hub could not be opened.\r\n", 0);
        return;
    }
    cf_zero(&info, sizeof info);
    rc = request(v, file, CF_USB_NODE_INFORMATION_IOCTL, &info, sizeof info, sizeof info, 0,
                 hub_info_stage, &got, &error);
    if (rc != CF_R4_READ || got != sizeof info || info.NodeType) {
        if (rc != CF_R4_LIMIT)
            failure(v, &h->route, h->alias, hub_info_stage,
                    rc == CF_R4_READ ? "malformed" : io_status(error),
                    error == ERROR_ACCESS_DENIED ? refused : NULL, 0);
        close_file(v, file);
        return;
    }
    cf_zero(&v->hub_ancestry, sizeof v->hub_ancestry);
    ports = info.u.HubInformation.bNumberOfPorts;
    for (port = 1; port <= ports && !v->stop && !v->budget->cut; ++port) {
        if (h->route.depth == sizeof route.ports) {
            part_limit(v);
            break;
        }
        route = h->route;
        route.ports[route.depth++] = (BYTE)port;
        status = connection(v, file, port, 0, &c, &error);
        if (v->budget->cut) {
            discard_unread_port(v, &route);
            break;
        }
        if (status) failure(v, &route, h->alias, connection_stage, status,
                            error == ERROR_ACCESS_DENIED ? refused : NULL, 0);
        if (v->stop || (status && lstrcmpA(status, "incomplete pipe list")) ||
            c.info.ConnectionStatus != 1) continue;
        if (v->devices == USB_DEVICE_LIMIT) {
            part_limit(v);
            break;
        }
        ++v->devices;
        if (!c.info.DeviceIsHub) {
            inspect_port(v, file, port, &route, &c);
            continue;
        }
        if (!names(v, file, CF_USB_CONNECTION_NAME, port, downstream_stage, v->name, &name_error)) {
            if (!v->budget->cut)
                failure(v, &route, h->alias, downstream_stage,
                        name_error == ERROR_INVALID_DATA ? "malformed" : io_status(name_error),
                        name_error == ERROR_ACCESS_DENIED ? refused : NULL, 0);
            continue;
        }
        status = connection(v, file, port, 1, &check_connection, &error);
        if (v->budget->cut) break;
        if (status || check_connection.info.ConnectionStatus != 1 ||
            !check_connection.info.DeviceIsHub || check_connection.info.DeviceAddress != c.info.DeviceAddress ||
            check_connection.info.CurrentConfigurationValue != c.info.CurrentConfigurationValue ||
            bytes_order(&check_connection.info.DeviceDescriptor, &c.info.DeviceDescriptor,
                        sizeof c.info.DeviceDescriptor)) {
            failure(v, &route, h->alias, recheck_stage, status ? status : "changed while read",
                    error == ERROR_ACCESS_DENIED ? refused : NULL, 0);
            continue;
        }
        child = add_hub(v, &route, h->alias);
        if (child) {
            *next = (USHORT)child;
            next = &v->hub[child - 1].next;
        }
    }
    close_file(v, file);
    for (child = h->child; child && !v->stop && !v->budget->cut; child = v->hub[child - 1].next)
        walk_hub(v, child);
}

static const char *root_failure(const struct cf_usb_route *route, DWORD error)
{
    if (error == ERROR_ACCESS_DENIED) return refused;
    if (error == ERROR_TIMEOUT) return NULL;
    if ((error == ERROR_NOT_SUPPORTED || error == ERROR_INVALID_FUNCTION) &&
        (!lstrcmpiA(route->service, "rdcuxhci") || !lstrcmpiA(route->service, "rdcuehci")))
        return "The USB controller did not answer these requests.\r\n";
    return request_failed;
}

static void controller(struct usb_view *v, const char *path, unsigned alias,
                       const SP_DEVINFO_DATA *info)
{
    struct cf_usb_route route;
    DWORD error;
    ULONG node;
    HANDLE file;
    unsigned hub;
    cf_zero(&route, sizeof route);
    file = cf_r4_open_usb(v->r, v->budget, path, &error);
    if (file == INVALID_HANDLE_VALUE) {
        if (!v->budget->cut &&
            (alias == USB_NO_ALIAS || (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND))) {
            const char *status = alias == USB_NO_ALIAS && vanished(error) ?
                                 "changed while read" : io_status(error);
            begin_row(v);
            status_text(&v->stage_out, &route, alias, 256, controller_open_stage, status, NULL, 0);
            if (alias != USB_NO_ALIAS || !vanished(error))
                cf_text(&v->stage_out, "USB controller could not be opened.\r\n");
            if (error == ERROR_ACCESS_DENIED) cf_text(&v->stage_out, refused);
            save_row(v, &route, alias, controller_open_stage, status);
            v->incomplete = 1;
        }
        return;
    }
    if (info) controller_route(v, info->DevInst, &route);
    else if (names(v, file, CF_USB_HCD_DRIVERKEY_NAME, 0, controller_key_stage, v->name, &error)) {
        if (controller_from_key(v, v->name, &node, &route.root_node)) {
            controller_route(v, node, &route);
            route.root_known = 1;
        }
    } else if (v->pending->request) {
        failure(v, &route, alias, controller_key_stage, "timed out", NULL, 0);
        return;
    } else if (!v->budget->cut && error != ERROR_NOT_SUPPORTED && error != ERROR_INVALID_FUNCTION &&
               error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
        failure(v, &route, alias, controller_key_stage,
                error == ERROR_INVALID_DATA ? "malformed" : io_status(error),
                error == ERROR_ACCESS_DENIED ? refused : request_failed, 0);
    }
    if (v->budget->cut) {
        close_file(v, file);
        return;
    }
    if (!names(v, file, CF_USB_ROOT_HUB_NAME, 0, root_stage, v->name, &error)) {
        if (!v->budget->cut)
            failure(v, &route, alias, root_stage,
                    error == ERROR_INVALID_DATA ? "malformed" : io_status(error),
                    root_failure(&route, error), 0);
        close_file(v, file);
        return;
    }
    close_file(v, file);
    hub = add_hub(v, &route, alias);
    if (hub) {
        if (v->controllers == USB_CONTROLLER_LIMIT) {
            part_limit(v);
            return;
        }
        ++v->controllers;
    }
}

static void discover_controllers(struct usb_view *v)
{
    static const GUID guid = CF_USB_HOST_CONTROLLER_GUID;
    const struct cf_readers *r = v->r;
    char alias[] = "\\\\.\\HCD0";
    HDEVINFO set;
    SP_DEVINFO_DATA info;
    DWORD error, i;
    int rc;
    for (i = 0; i < USB_NO_ALIAS && !v->stop && !v->budget->cut; ++i) {
        alias[7] = (char)('0' + i);
        controller(v, alias, i, NULL);
    }
    if (!v->ex || v->stop || v->budget->cut || !r->pnp.devices ||
        !r->pnp.next_interface || !r->pnp.detail || !r->pnp.destroy || !r->io.error) return;
    if (!cf_r4_charge(v->budget, 1, 0)) return;
    set = r->pnp.devices(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) {
        error = r->io.error(r->context);
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_NO_MORE_ITEMS)
            v->incomplete = 1;
        return;
    }
    for (i = 0; !v->stop && !v->budget->cut; ++i) {
        rc = cf_r4_interface(r, v->budget, 1, set, &guid, i, v->reply, &info, &error);
        if (!rc && error == ERROR_NO_MORE_ITEMS) break;
        if (rc == -2) {
            v->incomplete = 1;
            break;
        }
        if (rc != 1) {
            v->incomplete = 1;
            if (rc == 0) break;
            continue;
        }
        lstrcpyA(v->scratch, ((const CF_SP_INTERFACE_DETAIL *)v->reply)->DevicePath);
        controller(v, v->scratch, USB_NO_ALIAS, &info);
    }
    r->pnp.destroy(set);
}

static void counts_text(struct cf_output *o, const struct usb_view *v)
{
    unsigned i, total = 0;
    int first = 1;
    for (i = 0; i < 65536UL; ++i) total += v->pages[i];
    if (total) {
        cf_number(o, total);
        cf_text(o, " other HID collections (usage pages ");
        for (i = 0; i < 65536UL; ++i) {
            if (!v->pages[i]) continue;
            if (!first) cf_text(o, ", ");
            first = 0;
            cf_hex(o, i, 4);
            cf_text(o, "h");
        }
        cf_text(o, ").\r\n");
    }
    if (v->unknown) {
        cf_number(o, v->unknown);
        cf_text(o, " (usage unknown)\r\n");
    }
}

int cf_usb_report(struct cf_output *out, const struct cf_readers *r, struct cf_read_budget *budget,
                  struct cf_r4_pending *pending, int ex, const struct cf_hid_fact *facts,
                  unsigned fact_count, cf_hid_owner_fn owner, void *context)
{
    struct usb_view *v;
    struct cf_readers readers;
    struct cf_pnp_index index;
    struct usb_row *row, *next;
    unsigned i, roots;
    int ok;
    if (!r->io.open || !r->io.event || !r->io.submit || !r->io.wait ||
        !r->io.complete || !r->io.cancel || !r->io.close) {
        cf_text(out, request_failed);
        return 0;
    }
    v = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *v);
    if (!v) {
        cf_text(out, request_failed);
        return 0;
    }
    /* Keep candidate maps local to this USB report. Its live walks must
     * neither consume nor replace the earlier parts' ancestry evidence. */
    if (r->index) {
        readers = *r;
        index = *r->index;
        index.ancestry = NULL;
        index.ancestors = 0;
        readers.index = &index;
        r = &readers;
    }
    v->r = r;
    v->budget = budget;
    v->pending = pending;
    v->facts = facts;
    v->fact_count = fact_count;
    v->owner = owner;
    v->owner_context = context;
    v->ex = ex;
    if (r->index && r->index->complete && r->index->count)
        v->pnp = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, r->index->count * sizeof *v->pnp);
    v->cap = cf_output_room(out);
    if (v->cap > RDCH_OUT_REPORT_CAP) v->cap = RDCH_OUT_REPORT_CAP;
    /* A timeout can occur after the last row fits. Reserve its stage, status
     * and maximum public context, plus the fixed summary and limit text. */
    v->cap = v->cap > 288 ? v->cap - 288 : 0;
    v->hub = cf_r4_alloc(r, CF_R4_ALLOC_HUBS, USB_HUB_LIMIT * sizeof *v->hub);
    v->stage_buffer = cf_r4_alloc(r, CF_R4_ALLOC_STAGE, v->cap ? v->cap : 1);
    if (!v->hub || !v->stage_buffer) {
        v->incomplete = 1;
        cf_text(out, request_failed);
    } else if (v->cap) {
        discover_controllers(v);
        roots = v->hubs;
        for (i = 0; i < roots && !v->stop && !budget->cut; ++i) walk_hub(v, i + 1);
    } else v->incomplete = v->output_cut = 1;
    release_live_hid(v);
    for (row = v->rows_head; row; row = next) {
        cf_bytes(out, row->data, row->size);
        next = row->next;
        GlobalFree(row);
    }
    if (v->deadline)
        status_text(out, &v->deadline_route, v->deadline_alias, v->deadline_iface,
                    pending->stage, "timed out", NULL, pending->descriptor);
    if (budget->cut) cf_text(out, "Stopped at the read limit.\r\n");
    if (v->output_cut) cf_text(out, RDCH_OUT_CUT_NOTE);
    counts_text(out, v);
    ok = !v->incomplete && !budget->cut;
    if (v->pnp) {
        for (i = 0; i < r->index->count; ++i) {
            if (v->pnp[i].key) GlobalFree(v->pnp[i].key);
            if (v->pnp[i].controller_key) GlobalFree(v->pnp[i].controller_key);
        }
        GlobalFree(v->pnp);
    }
    if (r->index && index.ancestry) GlobalFree(index.ancestry);
    if (v->stage_buffer) GlobalFree(v->stage_buffer);
    if (v->hub) GlobalFree(v->hub);
    GlobalFree(v);
    return ok;
}
