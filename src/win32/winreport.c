/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "client.h"
#include "calcli/calmain.h"
#include "../core/diag/snapexport.h"
#include "../core/diag/sha256.h"
#include "reportstore.h"
#include "hidclass.h"
#include "usbview.h"
#include "../core/store/rdchbind.h"
#include <stddef.h>

typedef VOID (WINAPI *system_info_fn)(LPSYSTEM_INFO);

static const char not_read[] = "not read on this system\r\n";

#define CF_SOURCE_COUNT 6
#define CF_DEVICE_COUNT (CF_SOURCE_COUNT * RDCH_EV_MAX)

struct report_refusal;

struct report_source {
    HANDLE handle;
    rdch_u32 driver, version, caps;
    BYTE *scope;
    DWORD scope_size;
    DWORD error;
    int gateway;
};

struct report_device {
    rdch_u32 store_state;
    int has_calibration;
    struct rdch_evidence item;
    unsigned source;
    DWORD size, needed;
    BYTE *snapshot;
    rdch_u32 address[3], revision;
    USHORT usage_page, usage;
    ULONG node;
    BYTE usage_known, node_known, tied;
    struct cf_usb_route usb_route;
    BYTE *sort_text;
    unsigned sort_size;
};

static const char *const states[] = {
    "Unknown state", "Served", "Served with fewer features", "Not started",
    "Served by another driver", "Left to Windows", "Stopped"
};
static const char *const protocols[] = {
    "Unknown protocol", "PS/2", "PS/2 IntelliMouse", "PS/2 Explorer",
    "PS/2 Synaptics", "PS/2 ALPS", "PS/2 ELAN", "PS/2 TrackPoint",
    "SMBus RMI4", "SMBus ELAN", "I2C HID touch pad", "I2C HID mouse",
    "I2C HID keyboard", "I2C HID touch screen", "I2C HID pen",
    "USB HID touch screen", "Serial touch screen"
};

struct report_context {
    const char *origin;
    struct rdch_evidence devices[RDCH_EV_MAX];
    unsigned device_count;
    struct report_source source[CF_SOURCE_COUNT];
    struct report_device detail[CF_DEVICE_COUNT];
    unsigned detail_count;
    int sources_open, detail_ok, detail_captured, image_revert_failed;
    enum cf_export_mode mode;
    cf_detail_fn sidecar;
    void *sidecar_context;
    struct report_refusal *refusals, **refusal_next;
    struct cf_readers readers;
    struct cf_read_budget budget;
    struct cf_pnp_index pnp_index;
    struct cf_hid_fact *hid_facts;
    unsigned hid_count;
    int r4_ready, r4_blocked;
};

static const char *label(const char *const *labels, unsigned count, rdch_u32 index)
{
    return labels[index < count ? index : 0];
}

static const struct cf_loader report_loader = {LoadLibraryA, GetProcAddress, FreeLibrary};
static struct cf_win_io report_win_io;
static struct cf_r4_pending report_pending;

static int report_r4_init(struct report_context *ctx)
{
    if (!cf_hid_system(app.vxd, app.os.dwMajorVersion, app.os.dwMinorVersion)) return 0;
    if (!ctx->r4_ready) {
        if (ctx->r4_blocked || !cf_r4_poll(&report_pending)) {
            ctx->r4_blocked = 1;
            return 0;
        }
        cf_r4_bind(&ctx->readers, &report_loader);
        cf_r4_win_io(&ctx->readers, &report_win_io, &report_loader, GetModuleHandleA("KERNEL32.DLL"));
        ctx->readers.nt = !app.vxd;
        ctx->readers.index = &ctx->pnp_index;
        ctx->r4_ready = 1;
    }
    return 1;
}

static int report_r4_timeout(struct cf_output *o)
{
    cf_text(o, "USB request stage: ");
    cf_text(o, report_pending.stage);
    cf_text(o, report_pending.descriptor ? "\r\nDescriptor read status: timed out\r\n" :
                                          "\r\nUSB connection status: timed out\r\n");
    return 0;
}

static void value(struct cf_output *o, const char *name, rdch_u32 n)
{
    cf_text(o, name);
    cf_number(o, n);
    cf_text(o, "\r\n");
}

static void word(struct cf_output *o, const char *name, rdch_u32 n)
{
    cf_text(o, name);
    cf_hex(o, n, 8);
    cf_text(o, "\r\n");
}

static int fixed_text(struct cf_output *o, const char *name, const char *text,
                       unsigned n, int version)
{
    unsigned used = 0;
    while (used < n && text[used]) ++used;
    if (!used) return 0;
    cf_text(o, name);
    if (version) cf_private_version_text(o, text, used, &app.privacy);
    else cf_private_text(o, text, used, &app.privacy);
    cf_text(o, "\r\n");
    return !o->failed;
}

int cf_legacy_log_scale(const char *service)
{
    /* src/nt/build.py links img_ps2.c, img_smb.c and img_hidi.c to the pinned
       platform NT host. Its src/host/nt/winusbnt.h defines LOG_ERR=1,
       LOG_INFO=2, LOG_DBG=3 and LOG_TRACE=4 for all three images. */
    return !lstrcmpiA(service, "platps2") || !lstrcmpiA(service, "platsmb") ||
           !lstrcmpiA(service, "plathidi");
}

static void level_line(struct cf_output *o, const char *driver, DWORD level)
{
    cf_text(o, driver);
    value(o, " log level: ", level);
}

static void log_warning(struct cf_output *o, rdch_u32 level, enum cf_export_mode mode)
{
    if (level == RDCH_LEVEL_DIAG)
        cf_text(o, mode == CF_EXPORT_ORDINARY ?
                "The log level is 2: pointer and touch reports are in the log; this file leaves them out.\r\n" :
                "The log level is 2: pointer and touch reports are in the log.\r\n");
}

static void configured_level_line(struct cf_output *o, const char *driver, DWORD level)
{
    level_line(o, driver, level);
    if (cf_legacy_log_scale(driver) ? level >= 3 : level == RDCH_LEVEL_DIAG)
        cf_text(o, "Pointer and touch reports may be in the log.\r\n");
}

static int log_unavailable(struct cf_output *o)
{
    if (app.vxd && app.device == INVALID_HANDLE_VALUE) cf_text(o, "RDCHID.VXD is not loaded.\r\n");
    else cf_text(o, CF_UNAVAILABLE);
    return 0;
}

static BYTE *get_log(DWORD *got)
{
    BYTE *buf;
    if (!app.vxd || !(app.caps & RDCHCAP_GET_LOG)) return NULL;
    buf = GlobalAlloc(GMEM_FIXED, CF_LOG_MAX);
    if (buf && (!cf_ioctl(RDCHCTL_GET_LOG, NULL, buf, CF_LOG_MAX, got) || *got > CF_LOG_MAX)) {
        GlobalFree(buf);
        return NULL;
    }
    return buf;
}

static int read_log(struct cf_output *o, int report, enum cf_export_mode mode)
{
    DWORD got = 0;
    rdch_u32 level;
    BYTE *buf;
    int ok = 0;

    if (o->failed) return 0;
    buf = get_log(&got);
    if (!buf) return log_unavailable(o);
    if (cf_log_level(buf, got, &level) && rdch_get32(buf + RDCH_LG_DRIVER) == RDCH_DRV_VXD) {
        if (report) level_line(o, "RDCHID.VXD", level);
        log_warning(o, level, mode);
        ok = cf_export_log(o, buf, got, &app.privacy, mode);
    }
    GlobalFree(buf);
    if (!ok && !o->failed) cf_text(o, CF_UNAVAILABLE);
    return ok;
}

int cf_read_log(struct cf_output *o)
{
    return read_log(o, 0, CF_EXPORT_ORDINARY);
}

int cf_view_log(struct cf_output *o)
{
    return read_log(o, 0, CF_EXPORT_LEVEL2);
}

static void evidence_text(struct cf_output *o, struct rdch_evidence e, rdch_u32 driver)
{
    cf_text(o, label(protocols, sizeof(protocols) / sizeof(protocols[0]), e.protocol));
    cf_text(o, " (");
    cf_text(o, cf_driver(driver));
    cf_text(o, ") - ");
    cf_text(o, label(states, sizeof(states) / sizeof(states[0]), e.state));
    if (e.reason) {
        cf_text(o, " - Why: ");
        cf_text(o, cf_reason(e.reason));
    }
    cf_text(o, "\r\n");
    value(o, "Device index: ", e.index);
    fixed_text(o, "Model: ", e.model, sizeof(e.model), 0);
    fixed_text(o, "PNP id: ", e.pnp_id, sizeof e.pnp_id, 0);
    fixed_text(o, "ACPI path: ", e.acpi_path, sizeof e.acpi_path, 0);
    value(o, "Function: ", e.function);
    value(o, "Protocol: ", e.protocol);
    value(o, "Route: ", e.route);
    word(o, "Capabilities: ", e.caps);
    value(o, "Contacts: ", e.contacts);
    value(o, "Buttons: ", e.buttons);
    value(o, "Width (0.1 mm): ", e.width);
    value(o, "Height (0.1 mm): ", e.height);
    word(o, "X minimum: ", e.x_min);
    word(o, "X maximum: ", e.x_max);
    word(o, "Y minimum: ", e.y_min);
    word(o, "Y maximum: ", e.y_max);
    value(o, "X units/mm: ", e.x_res);
    value(o, "Y units/mm: ", e.y_res);
    word(o, "Firmware 1: ", e.fw1);
    word(o, "Firmware 2: ", e.fw2);
    word(o, "Firmware 3: ", e.fw3);
    word(o, "Firmware 4: ", e.fw4);
    value(o, "Companion: ", e.companion);
    word(o, "Companion address: ", e.companion_addr);
    word(o, "Companion PCI location: ", e.companion_pci);
    word(o, "PCI location: ", e.pci_loc);
    word(o, "PCI id: ", e.pci_id);
    word(o, "Bus address: ", e.bus_addr);
    word(o, "Interrupt: ", e.irq_line);
    word(o, "ACPI state: ", e.acpi_sta);
    value(o, "Recovered PS/2 aux bytes: ", e.aux_lost_edges);
}

#define CF_LIST_BYTES (RDCH_EV_MAX * RDCH_EV_SIZE)

static const struct {
    rdch_u32 driver;
    const char *path;
} control_sources[CF_SOURCE_COUNT] = {
    { RDCH_DRV_VXD, NULL },
    { RDCH_DRV_PS2, "\\\\.\\RDCPS2" },
    { RDCH_DRV_SMBUS, "\\\\.\\RDCSMB" },
    { RDCH_DRV_I2CHID, "\\\\.\\RDCHIDI" },
    { RDCH_DRV_TOUCH, "\\\\.\\RdcTouch" },
    { RDCH_DRV_TSER, "\\\\.\\RDCTSER" }
};

static int source_call(const struct report_source *src, DWORD code, const DWORD *index,
                       void *buf, DWORD size, DWORD *got)
{
    *got = 0;
    if (src->driver == RDCH_DRV_VXD) return cf_ioctl(code, index, buf, size, got);
    if (src->gateway && buf) cf_zero(buf, size);
    return src->handle != INVALID_HANDLE_VALUE &&
           DeviceIoControl(src->handle, code, (void *)index, index ? sizeof *index : 0,
                           buf, size, got, NULL);
}

static void open_sources(struct report_context *ctx)
{
    struct report_source *src;
    BYTE reply[12];
    DWORD n;
    unsigned i;
    if (ctx->sources_open) return;
    ctx->sources_open = 1;
    for (i = 0; i < CF_SOURCE_COUNT; ++i) {
        src = &ctx->source[i];
        src->driver = control_sources[i].driver;
        src->handle = INVALID_HANDLE_VALUE;
        if (src->driver == RDCH_DRV_VXD) {
            if (app.vxd) {
                src->version = app.version;
                src->caps = app.caps;
            }
            continue;
        }
        if (app.vxd && src->driver != RDCH_DRV_TOUCH) continue;
        src->gateway = src->driver == RDCH_DRV_TOUCH && app.vxd &&
                       app.os.dwMajorVersion == 4 && app.os.dwMinorVersion == 0;
        if (src->gateway) src->handle = cal_device_open(CAL_USB, 0);
        else src->handle = CreateFileA(control_sources[i].path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       NULL, OPEN_EXISTING, 0, NULL);
        if (src->handle == INVALID_HANDLE_VALUE) {
            src->error = GetLastError();
            continue;
        }
        if (source_call(src, RDCHCTL_GET_VERSION, NULL, reply, sizeof reply, &n) &&
            (n == 8 || (n == sizeof reply && rdch_get32(reply + 8) == src->driver)) &&
            (rdch_get32(reply + 4) & RDCHCAP_VALID)) {
            src->caps = rdch_get32(reply + 4);
            src->version = rdch_get32(reply);
        } else src->error = ERROR_INVALID_DATA;
    }
}

static void close_sources(struct report_context *ctx)
{
    unsigned i;
    cf_r4_free_index(&ctx->pnp_index, &ctx->readers);
    if (ctx->r4_ready) cf_r4_unbind(&ctx->readers, &report_loader);
    if (ctx->hid_facts) GlobalFree(ctx->hid_facts);
    for (i = 0; i < ctx->detail_count; ++i)
        if (ctx->detail[i].snapshot) GlobalFree(ctx->detail[i].snapshot);
    for (i = 0; i < CF_SOURCE_COUNT; ++i) {
        if (ctx->source[i].scope) GlobalFree(ctx->source[i].scope);
        if (ctx->sources_open && ctx->source[i].handle != INVALID_HANDLE_VALUE) {
            if (ctx->source[i].gateway) cal_device_close(CAL_USB, ctx->source[i].handle);
            else CloseHandle(ctx->source[i].handle);
        }
    }
}

static int usb_sort(const struct report_device *a, const struct report_device *b)
{
    const struct cf_usb_route *p = &a->usb_route, *q = &b->usb_route;
    unsigned i, n;
    int order;
    for (i = 0; i < 3; ++i)
        if (a->address[i] != b->address[i]) return a->address[i] > b->address[i] ? 1 : -1;
    if (p->pci_address != q->pci_address) return q->pci_address - p->pci_address;
    if (p->pci_address) {
        if (p->bus != q->bus) return p->bus - q->bus;
        if (p->device != q->device) return p->device - q->device;
        if (p->function != q->function) return p->function - q->function;
    }
    if (!p->depth != !q->depth) return !p->depth - !q->depth;
    n = p->depth < q->depth ? p->depth : q->depth;
    for (i = 0; i < n; ++i)
        if (p->ports[i] != q->ports[i]) return p->ports[i] - q->ports[i];
    if (p->depth != q->depth) return p->depth - q->depth;
    if (a->revision != b->revision) return a->revision > b->revision ? 1 : -1;
    if (a->item.state != b->item.state) return a->item.state > b->item.state ? 1 : -1;
    if (a->item.reason != b->item.reason) return a->item.reason > b->item.reason ? 1 : -1;
    if (a->usage_page != b->usage_page) return (int)a->usage_page - b->usage_page;
    if (a->usage != b->usage) return (int)a->usage - b->usage;
    if (p->pci_model != q->pci_model) return q->pci_model - p->pci_model;
    if (p->pci_vendor != q->pci_vendor) return (int)p->pci_vendor - q->pci_vendor;
    if (p->pci_device != q->pci_device) return (int)p->pci_device - q->pci_device;
    order = lstrcmpA(p->location, q->location);
    return order ? order : lstrcmpA(p->service, q->service);
}


struct detail_sort_text {
    BYTE *text;
    unsigned capacity, used;
};

static int detail_sort_write(void *context, const void *bytes, unsigned length)
{
    struct detail_sort_text *s = context;
    if (length > s->capacity - s->used) return 0;
    CopyMemory(s->text + s->used, bytes, length);
    s->used += length;
    return 1;
}

static void canonical_detail(struct detail_sort_text *text, const struct report_source *src,
                             const struct report_device *d)
{
    struct cf_output o = {detail_sort_write, NULL, 0};
    char slot[2][48];
    unsigned at = 0, end, used = 0, size[2], k;
    text->used = 0;
    o.context = text;
    cf_device_detail(&o, 0, src->driver, src->version, &d->item, d->snapshot, d->size,
                     d->needed, &d->usb_route);
    size[0] = wsprintfA(slot[0], "Device index: %lu\r\n", d->item.index);
    size[1] = wsprintfA(slot[1], "Driver device index: %lu\r\n", d->item.index);
    while (at < text->used) {
        for (end = at; end < text->used && text->text[end] != '\n'; ++end) {}
        if (end < text->used) ++end;
        if (at) {
            for (k = 0; k < 2; ++k) {
                unsigned i = 0;
                if (size[k] != end - at) continue;
                while (i < size[k] && text->text[at + i] == (BYTE)slot[k][i]) ++i;
                if (i == size[k]) break;
            }
            if (k == 2) {
                unsigned i;
                for (i = 0; i < end - at; ++i) text->text[used + i] = text->text[at + i];
                used += end - at;
            }
        }
        at = end;
    }
    text->used = used;
}

static int stage_detail_keys(struct report_context *ctx)
{
    struct detail_sort_text scratch;
    unsigned i, j;
    DWORD kept = 0;
    int ok = 1;
    scratch.text = NULL;
    scratch.capacity = RDCH_OUT_DEVICE_CAP;
    for (i = 0; i < ctx->detail_count; ++i) {
        struct report_device *d = &ctx->detail[i];
        if (d->item.route != RDCH_ROUTE_USB) continue;
        for (j = 0; j < ctx->detail_count; ++j) {
            struct report_device *other = &ctx->detail[j];
            if (i != j && d->source == other->source && other->item.route == RDCH_ROUTE_USB &&
                !usb_sort(d, other)) break;
        }
        if (j == ctx->detail_count) continue;
        if (!scratch.text) scratch.text = GlobalAlloc(GMEM_FIXED, scratch.capacity);
        if (!scratch.text) {
            ok = 0;
            break;
        }
        canonical_detail(&scratch, &ctx->source[d->source], d);
        if (scratch.used > RDCH_OUT_REPORT_CAP - kept) {
            ok = 0;
            break;
        }
        d->sort_text = GlobalAlloc(GMEM_FIXED, scratch.used ? scratch.used : 1);
        if (!d->sort_text) {
            ok = 0;
            break;
        }
        CopyMemory(d->sort_text, scratch.text, scratch.used);
        d->sort_size = scratch.used;
        kept += scratch.used;
    }
    if (scratch.text) GlobalFree(scratch.text);
    /* Comparing a mixture of populated and missing keys is not transitive. */
    if (!ok) {
        for (i = 0; i < ctx->detail_count; ++i) {
            if (ctx->detail[i].sort_text) GlobalFree(ctx->detail[i].sort_text);
            ctx->detail[i].sort_text = NULL;
        }
    }
    return ok;
}

static int usb_detail_order(const struct report_device *a, const struct report_device *b)
{
    int result = usb_sort(a, b);
    unsigned i, n;
    if (result || !a->sort_text || !b->sort_text) return result;
    n = a->sort_size < b->sort_size ? a->sort_size : b->sort_size;
    for (i = 0; i < n; ++i)
        if (a->sort_text[i] != b->sort_text[i]) return (int)a->sort_text[i] - b->sort_text[i];
    return (int)a->sort_size - (int)b->sort_size;
}

static int device_after(const struct report_device *a, const struct report_device *b)
{
    int order;
    if (a->source != b->source) return a->source > b->source;
    if (a->item.route != b->item.route || a->item.route != RDCH_ROUTE_USB)
        return cf_evidence_after(&a->item, &b->item);
    order = usb_detail_order(a, b);
    return order ? order > 0 : a->item.index > b->item.index;
}

static int sort_devices(struct report_context *ctx)
{
    struct report_device item;
    unsigned i, j;
    int ok = stage_detail_keys(ctx);
    for (i = 1; i < ctx->detail_count; ++i) {
        item = ctx->detail[i];
        for (j = i; j && device_after(&ctx->detail[j - 1], &item); --j)
            ctx->detail[j] = ctx->detail[j - 1];
        ctx->detail[j] = item;
    }
    for (i = 1; i < ctx->detail_count; ++i) {
        struct report_device *a = &ctx->detail[i - 1], *b = &ctx->detail[i];
        if (a->source == b->source && a->item.route == RDCH_ROUTE_USB &&
            b->item.route == RDCH_ROUTE_USB && !usb_detail_order(a, b))
            a->tied = b->tied = 1;
    }
    for (i = 0; i < ctx->detail_count; ++i) {
        if (ctx->detail[i].sort_text) GlobalFree(ctx->detail[i].sort_text);
        ctx->detail[i].sort_text = NULL;
    }
    return ok;
}

static int collect_devices(struct report_context *ctx)
{
    BYTE *buf;
    struct report_device *d;
    DWORD got, off;
    unsigned i;
    int ok = 1;
    buf = NULL;
    open_sources(ctx);
    for (i = 0; i < CF_SOURCE_COUNT; ++i) {
        if (!(ctx->source[i].caps & RDCHCAP_LIST_DEVICES)) continue;
        if (!buf) buf = GlobalAlloc(GMEM_FIXED, CF_LIST_BYTES);
        if (!buf) return 0;
        if (!source_call(&ctx->source[i], RDCHCTL_LIST_DEVICES, NULL, buf, CF_LIST_BYTES, &got) ||
            got > CF_LIST_BYTES || got % RDCH_EV_SIZE) {
            ok = 0;
            continue;
        }
        for (off = 0; off < got; off += RDCH_EV_SIZE) {
            d = &ctx->detail[ctx->detail_count];
            if (rdch_evidence_read(&d->item, buf + off, RDCH_EV_SIZE) != RDCH_READ_OK ||
                d->item.index == RDCH_SN_SCOPE_DRIVER) {
                ok = 0;
                continue;
            }
            d->source = i;
            d->address[0] = d->address[1] = d->address[2] = d->revision = RDCH_UNKNOWN;
            /* RDCTOUCH evidence packs VID and PID into Firmware 1. */
            if (d->item.route == RDCH_ROUTE_USB && d->item.fw1 != RDCH_UNKNOWN) {
                d->address[0] = d->item.fw1 & 0xffffU;
                d->address[1] = d->item.fw1 >> 16;
            }
            ++ctx->detail_count;
        }
    }
    if (buf) GlobalFree(buf);
    return ok;
}

static void bit_names(struct cf_output *o, const char *heading, rdch_u32 flags,
                      const char *const *names, unsigned count)
{
    unsigned i;
    const char *separator = "";
    cf_text(o, heading);
    for (i = 0; i < count; ++i) {
        if (!(flags & (1UL << i)) || !names[i]) continue;
        cf_text(o, separator);
        cf_text(o, names[i]);
        separator = ", ";
    }
    if (!*separator) cf_text(o, "none");
    cf_text(o, "\r\n");
}

/* Bit per kind: the first entry of that kind the Devices page lists is one the
 * capture chooser takes. */
unsigned cf_devices_capture;
/* The kinds already listed, and whether the source being listed can capture. */
static unsigned kinds_listed;
static int source_captures;

/* What the chooser asks of a row, from the read the page itself shows. */
static void note_capture(const struct rdch_st_row *row)
{
    unsigned bit = 1U << row->kind;

    if (kinds_listed & bit) return;
    kinds_listed |= bit;
    if (source_captures && (row->caps & RDCH_ST_CAP_SAVE) && cal_offered(row))
        cf_devices_capture |= bit;
}

static int status_rows(struct cf_output *o, const struct cal_status *status)
{
    /* Report tokens; the Devices page adds the labels (record 0013, section 14.6). */
    static const char *const kinds[RDCH_ST_KIND_LAST + 1] = {
        NULL, "pad", "screen", "pen", "refusal", "stick"
    };
    static const char *const states[] = {
        "Present", "Enabled", "Touching", "Pen in range", "Calibrating",
        "Fault or refused", "Native", "Activity available"
    };
    static const char *const reasons[] = {
        "Manual off", NULL, "External mouse", "Binding refused", "Device fault",
        "Capture", "Activity unavailable", "Policy unavailable", NULL, "Serial stream unverified"
    };
    static const char *const capabilities[] = {
        "Capture", "Manual pad toggle", "Optional fit", "Shared tuple",
        "Capture-ready with delivery off", "Save", "Reset"
    };
    unsigned i, flags = status->flags;
    cf_text(o, flags & RDCH_ST_F_WITHHELD ?
            "Activity withheld.\r\n" : "Activity available to this caller.\r\n");
    for (i = 0; i < status->count; ++i) {
        const struct rdch_st_row *row = &status->rows[i];
        value(o, "Status id: ", row->id);
        cf_text(o, "Kind: ");
        cf_text(o, kinds[row->kind]);
        cf_text(o, "\r\n");
        bit_names(o, "State: ", row->state, states, sizeof states / sizeof states[0]);
        bit_names(o, "Reason: ", row->reason, reasons, sizeof reasons / sizeof reasons[0]);
        value(o, "Fit required: ", row->fit_required);
        value(o, "Calibration valid: ", row->cal_valid);
        bit_names(o, "Capabilities: ", row->caps, capabilities,
                  sizeof capabilities / sizeof capabilities[0]);
        if (cal_needed(row, NULL, RDCH_CAL_UNBOUND))
            cf_text(o, "Needs calibration\r\n");
    }
    /* A newer driver's kinds: listed, never interpreted (section 14.2). */
    for (i = 0; i < status->unknown; ++i) {
        value(o, "Status id: ", status->unknown_id[i]);
        value(o, "Kind: unknown ", status->unknown_kind[i]);
    }
    if (flags & RDCH_ST_F_OVERFLOW) cf_text(o, "Status table overflow.\r\n");
    return !(flags & RDCH_ST_F_OVERFLOW);
}

static int status_source(struct cf_output *o, const struct report_source *src)
{
    BYTE bytes[RDCH_ST_MAX_BLOCK];
    struct cal_status status;
    DWORD n;
    cf_text(o, cf_driver(src->driver));
    cf_text(o, "\r\n");
    if (!(src->caps & RDCHCAP_STATUS)) {
        if (src->error) value(o, "Status unavailable, error: ", src->error);
        else cf_text(o, "Status unavailable.\r\n");
        return 1;
    }
    if (!source_call(src, RDCHCTL_STATUS, NULL, bytes, sizeof bytes, &n) ||
        !cal_status_decode(&status, bytes, n)) {
        cf_text(o, "Status could not be read.\r\n");
        return 0;
    }
    return status_rows(o, &status);
}

/* On 2000 to 7 RDCHMON reads the serial screen and answers its Status
 * (record 0013, section 14.4). Its pipe is absent when no reader runs. */
static int serial_status(struct cf_output *o, int *unread)
{
    struct cal_status status;
    HANDLE handle;
    DWORD error;
    int ok;
    if (app.vxd || app.os.dwMajorVersion < 5) return 1;
    handle = cal_device_open(CAL_SERIAL, 0);
    if (handle == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return 1;
        cf_text(o, "RDCHMON.EXE\r\n");
        value(o, "Status unavailable, error: ", error);
        *unread = 1;
        return 0;
    }
    cf_text(o, "RDCHMON.EXE\r\n");
    ok = cal_status_read(&status, CAL_SERIAL, &handle);
    /* The reader serves one connection, and a row's fit check opens its own. */
    cal_device_close(CAL_SERIAL, handle);
    if (!ok) cf_text(o, "Status could not be read.\r\n");
    else ok = status_rows(o, &status);
    if (!ok) *unread = 1;
    return ok;
}

static int capture_devices(struct report_context *ctx);

static int report_devices(struct cf_output *o, struct report_context *ctx)
{
    unsigned i;
    int unread = 0, ok = cf_windows_devices(o);
    if (!cf_output_room(o)) return 0;
    if (!collect_devices(ctx)) ok = 0;
    ctx->detail_ok = capture_devices(ctx);
    for (i = 0; i < ctx->detail_count; ++i) {
        const struct report_device *d = &ctx->detail[i];
        evidence_text(o, d->item, ctx->source[d->source].driver);
        if (!d->source && ctx->device_count < RDCH_EV_MAX)
            ctx->devices[ctx->device_count++] = d->item;
    }
    if (!ctx->detail_count) cf_text(o, CF_UNAVAILABLE);
    cf_text(o, "Status\r\n");
    for (i = 0; i < CF_SOURCE_COUNT && cf_output_room(o); ++i)
        if ((i == 0 && app.vxd) || ctx->source[i].caps || ctx->source[i].error)
            if (!status_source(o, &ctx->source[i])) ok = 0;
    if (cf_output_room(o) && !serial_status(o, &unread)) ok = 0;
    if (ctx->budget.early_cut || ctx->budget.cut) {
        cf_text(o, "Stopped at the read limit.\r\n");
        ok = 0;
    }
    return ok;
}

static int fetch_snapshot(const struct report_source *src, DWORD index, DWORD function,
                          BYTE *wire, BYTE *clean, struct rdch_sn_export *work,
                          DWORD *size, DWORD *needed, enum cf_export_mode mode)
{
    DWORD n, total;
    unsigned attempt;
    *size = *needed = 0;
    if (!cf_snapshot_request(src->caps, index, function)) return 0;
    for (attempt = 0; attempt < 2; ++attempt) {
        if (!source_call(src, RDCHCTL_GET_SNAPSHOT, &index, wire, RDCH_SN_MAX, &n) ||
            n > RDCH_SN_MAX) return 0;
        if (n < RDCH_SN_SIZE || rdch_get32(wire) != RDCH_SN_MAGIC_RHSN ||
            rdch_get32(wire + 4) != RDCH_DIAG_VERSION ||
            rdch_get32(wire + 12) != src->driver || rdch_get32(wire + 16) != index ||
            rdch_get32(wire + 20) != function || rdch_get32(wire + 28) > RDCH_LEVEL_MAX) return 0;
        total = rdch_get32(wire + 8);
        if (total > n) {
            *needed = total;
            if (!attempt && n == RDCH_SN_SIZE && total <= RDCH_SN_MAX) continue;
            return 0;
        }
        if (total != n || n <= RDCH_SN_SIZE) return 0;
        *size = rdch_sn_reserialize_level(work, clean, RDCH_SN_MAX, wire, n, cf_export_level(mode));
        if (*size <= RDCH_SN_SIZE) *size = 0;
        *needed = 0;
        return *size != 0;
    }
    return 0;
}

static struct rdch_snapshot_block snapshot_block(const BYTE *wire, DWORD size, rdch_u32 type)
{
    struct rdch_snapshot_block b, empty = {0, 0, NULL};
    rdch_u32 offset = RDCH_SN_SIZE;
    while (offset < size && rdch_snapshot_next(&b, wire, size, &offset) == RDCH_READ_OK)
        if (b.type == type) return b;
    return empty;
}


static int served_usb(const struct report_context *ctx, const struct report_device *d)
{
    return d->item.route == RDCH_ROUTE_USB &&
           (d->item.state == RDCH_STATE_SERVED || d->item.state == RDCH_STATE_FALLBACK) &&
           ctx->source[d->source].driver == RDCH_DRV_TOUCH;
}

static int usb_candidate(const struct report_context *ctx, const struct report_device *d,
                         const struct cf_usb_identity *usb)
{
    return served_usb(ctx, d) && d->address[0] == usb->vid && d->address[1] == usb->pid &&
           (!usb->revision_known || d->revision == RDCH_UNKNOWN || d->revision == usb->revision) &&
           (!usb->interface_known || d->address[2] == RDCH_UNKNOWN ||
            d->address[2] == usb->interface_number);
}

static void report_usb_routes(struct report_context *ctx)
{
    struct cf_readers *r = &ctx->readers;
    struct cf_pnp_index *index = &ctx->pnp_index;
    struct route_work {
        unsigned matches[CF_DEVICE_COUNT], candidates[CF_DEVICE_COUNT];
        struct cf_usb_route routes[CF_DEVICE_COUNT];
        ULONG physical[CF_DEVICE_COUNT];
        char scratch[CF_PNP_BUFFER];
    } *work;
    unsigned i, j, count;
    int have_model;
    struct cf_usb_node pnp;
    struct cf_usb_identity model;
    char id[256], service[64];
    DWORD size, type;
    HDEVINFO set;

    for (i = 0; i < ctx->detail_count && !served_usb(ctx, &ctx->detail[i]); ++i) {}
    if (i == ctx->detail_count) return;
    if (!cf_r4_pnp_index(index, r, &ctx->budget, 0) || !r->pnp.property) return;
    work = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *work);
    if (!work) return;
    set = index->set[0];
    for (i = 0; i < index->count; ++i) {
        SP_DEVINFO_DATA *node = &index->nodes[i].data;
        if (index->nodes[i].enumerator) continue;
        if (!cf_r4_charge(&ctx->budget, 0, 0)) break;
        size = type = 0;
        have_model = r->pnp.property(set, node, SPDRP_HARDWAREID, &type, (BYTE *)work->scratch,
                                     CF_PNP_BUFFER, &size) &&
                     cf_r4_model_id(id, work->scratch, size, type) && cf_r4_usb_id(id, &model);
        if (!have_model && r->nt) continue;
        if (have_model) {
            for (j = 0; j < ctx->detail_count && !usb_candidate(ctx, &ctx->detail[j], &model); ++j) {}
            if (j == ctx->detail_count) continue;
        }
        cf_r4_ancestry(r, &ctx->budget, 0, !app.vxd, node->DevInst, &pnp, work->scratch);
        if (pnp.contradictory || !pnp.physical_known) continue;
        /* The 9x hardware-ID property can lack multi-string framing.
         * Use the live USB instance's model only with verified stack evidence. */
        if (!have_model) {
            if (!pnp.legacy_touch || !pnp.model_known) continue;
            model = pnp.usb;
        }
        if (pnp.model_known &&
            (model.vid != pnp.usb.vid || model.pid != pnp.usb.pid ||
             (model.revision_known && pnp.usb.revision_known &&
              model.revision != pnp.usb.revision) ||
             (model.interface_known && pnp.usb.interface_known &&
              model.interface_number != pnp.usb.interface_number))) continue;
        if (!cf_r4_charge(&ctx->budget, 0, 0)) break;
        size = type = 0;
        if (r->pnp.property(set, node, SPDRP_SERVICE, &type, (BYTE *)work->scratch,
                            CF_PNP_BUFFER, &size)) {
            if (type != REG_SZ || size > CF_PNP_BUFFER ||
                !cf_r4_service(service, work->scratch, cf_r4_sz_size(work->scratch, size)) ||
                lstrcmpiA(service, "RDCTOUCH")) continue;
        } else if (lstrcmpiA(pnp.service, "RDCTOUCH") &&
                   !cf_r4_touch_stack(r, &ctx->budget, 0, node->DevInst, work->scratch, NULL)) continue;
        count = 0;
        for (j = 0; j < ctx->detail_count; ++j) {
            const struct report_device *d = &ctx->detail[j];
            if (!usb_candidate(ctx, d, &model) ||
                (pnp.model_known && !usb_candidate(ctx, d, &pnp.usb)) ||
                !cf_r4_compatible_route(&d->usb_route, &pnp.route) ||
                (d->node_known && d->node != pnp.physical)) continue;
            work->candidates[count++] = j;
        }
        for (j = 0; j < count; ++j) {
            unsigned candidate = work->candidates[j];
            if (count > 1 || (work->matches[candidate] && pnp.physical != work->physical[candidate]))
                work->matches[candidate] = 2;
            else if (!work->matches[candidate]) {
                work->physical[candidate] = pnp.physical;
                work->matches[candidate] = 1;
                work->routes[candidate] = pnp.route;
            }
        }
    }
    for (i = 0; i < ctx->detail_count; ++i) {
        if (!ctx->budget.cut && !ctx->budget.early_cut && work->matches[i] == 1) {
            ctx->detail[i].node = work->physical[i];
            ctx->detail[i].node_known = 1;
            ctx->detail[i].usb_route = work->routes[i];
        } else cf_zero(&ctx->detail[i].usb_route, sizeof ctx->detail[i].usb_route);
    }
    GlobalFree(work);
}

static int i2c_candidate(const struct report_context *ctx, const struct report_device *d,
                         const struct cf_hid_fact *fact)
{
    struct rdch_snapshot_block hid;
    if (fact->physical_known || !fact->attributes ||
        ctx->source[d->source].driver != RDCH_DRV_I2CHID ||
        d->item.route != RDCH_ROUTE_PLATFORM_I2C ||
        (d->item.state != RDCH_STATE_SERVED && d->item.state != RDCH_STATE_FALLBACK) ||
        (d->usage_known && fact->classified &&
         (d->usage_page != fact->page || d->usage != fact->usage))) return 0;
    /* HID over I2C 1.0, section 5.1.1. The block carries model fields. */
    hid = snapshot_block(d->snapshot, d->size, RDCH_SN_HID_DESC);
    return hid.data && hid.length == 30 && rdch_get16(hid.data + 20) == fact->vid &&
           rdch_get16(hid.data + 22) == fact->pid && rdch_get16(hid.data + 24) == fact->revision;
}

static int report_i2c_owner(const struct report_context *ctx, const struct cf_hid_fact *fact,
                            unsigned *ordinal)
{
    unsigned i, candidate = 0, devices = 0, collections = 0;
    for (i = 0; i < ctx->detail_count; ++i) {
        if (!i2c_candidate(ctx, &ctx->detail[i], fact)) continue;
        candidate = i;
        ++devices;
    }
    if (!devices) return 0;
    if (devices == 1 && !ctx->detail[candidate].tied) {
        for (i = 0; i < ctx->hid_count; ++i) {
            const struct cf_hid_fact *peer = &ctx->hid_facts[i];
            if ((peer == fact || peer->i2c_owner) &&
                i2c_candidate(ctx, &ctx->detail[candidate], peer)) ++collections;
        }
        if (collections == 1) *ordinal = candidate;
    }
    return 1;
}

static int report_hid_owner(void *context, const struct cf_hid_fact *fact, const char *id,
                            const char *service, unsigned *ordinal)
{
    struct report_context *ctx = context;
    struct cf_usb_identity usb;
    unsigned i, matches = 0;
    (void)id;
    *ordinal = (unsigned)-1;
    if (service && !lstrcmpiA(service, "RDCHIDI")) return report_i2c_owner(ctx, fact, ordinal);
    if (!fact->attributes || (service && (!fact->physical_known || lstrcmpiA(service, "RDCTOUCH"))))
        return 0;
    usb.vid = fact->vid;
    usb.pid = fact->pid;
    usb.revision = fact->revision;
    usb.revision_known = 1;
    usb.interface_number = fact->interface_number;
    usb.interface_known = fact->interface_known;
    /* A 9x HID child can expose a translated usage. Its verified
     * parent stack binds the USB interface, independently of that usage. */
    for (i = 0; i < ctx->detail_count; ++i) {
        struct report_device *d = &ctx->detail[i];
        if (!usb_candidate(ctx, d, &usb) || !cf_r4_compatible_route(&d->usb_route, &fact->route) ||
            (!fact->legacy_touch_parent && d->usage_known && fact->classified &&
             (d->usage_page != fact->page || d->usage != fact->usage)) ||
            (fact->physical_known && d->node_known && d->node != fact->physical)) continue;
        ++matches;
        if (service && d->node_known && !d->tied) *ordinal = i;
    }
    if (matches != 1) *ordinal = (unsigned)-1;
    return matches != 0;
}

static int capture_devices(struct report_context *ctx)
{
    BYTE *wire = GlobalAlloc(GMEM_FIXED, 2 * RDCH_SN_MAX);
    struct rdch_sn_export *work = GlobalAlloc(GMEM_FIXED, sizeof *work);
    unsigned i;
    int ok = wire && work;
    if (ok) for (i = 0; i < ctx->detail_count; ++i) {
        struct report_device *d = &ctx->detail[i];
        struct report_source *src = &ctx->source[d->source];
        struct rdch_snapshot_block id;
        const BYTE *p;
        if (!(src->caps & RDCHCAP_GET_SNAPSHOT) ||
            (!(src->caps & RDCHCAP_SNAPSHOT_DETAIL) && d->item.function == RDCH_FN_I2CHID))
            continue;
        if (!fetch_snapshot(src, d->item.index, d->item.function, wire, wire + RDCH_SN_MAX,
                            work, &d->size, &d->needed, ctx->mode)) {
            if ((src->caps & RDCHCAP_SNAPSHOT_DETAIL) || d->needed) ok = 0;
            continue;
        }
        {
            struct rdch_snapshot_block cal = snapshot_block(wire + RDCH_SN_MAX, d->size, RDCH_SN_CALIB);
            d->has_calibration = cal.data != NULL;
            if (cal.length == RDCH_SN_CAL_STORE_SIZE)
                d->store_state = rdch_get32(cal.data + RDCH_SN_CAL_STORE_STATE);
        }
        d->snapshot = GlobalAlloc(GMEM_FIXED, d->size);
        if (!d->snapshot) {
            d->size = 0;
            ok = 0;
            continue;
        }
        CopyMemory(d->snapshot, wire + RDCH_SN_MAX, d->size);
        id = snapshot_block(d->snapshot, d->size, RDCH_SN_IDENTITY);
        if (id.data && rdch_get32(id.data) == RDCH_ROUTE_USB) {
            p = id.data + RDCH_SN_ID_ROUTE_DATA;
            d->address[0] = rdch_get16(p + RDCH_SN_ID_USB_VID);
            d->address[1] = rdch_get16(p + RDCH_SN_ID_USB_PID);
            d->address[2] = p[RDCH_SN_ID_USB_INTERFACE];
            d->revision = rdch_get16(p + RDCH_SN_ID_USB_BCD);
        }
        id = snapshot_block(d->snapshot, d->size, RDCH_SN_BINDING);
        if (id.data && rdch_get32(id.data + RDCH_SN_BIND_PAGE)) {
            d->usage_known = 1;
            d->usage_page = (USHORT)rdch_get32(id.data + RDCH_SN_BIND_PAGE);
            d->usage = (USHORT)rdch_get32(id.data + RDCH_SN_BIND_USAGE);
        }
    }
    if (wire) GlobalFree(wire);
    if (work) GlobalFree(work);
    if (report_r4_init(ctx)) report_usb_routes(ctx);
    ctx->detail_captured = 1;
    return sort_devices(ctx) && ok;
}

static int report_detail(struct cf_output *o, struct report_context *ctx)
{
    unsigned i;
    int ok = ctx->detail_ok;
    if (!cf_output_room(o)) return 0;
    if (!ctx->detail_captured) {
        ok = collect_devices(ctx);
        if (!capture_devices(ctx)) ok = 0;
    }
    for (i = 0; i < ctx->detail_count && cf_output_room(o); ++i) {
        const struct report_device *d = &ctx->detail[i];
        const struct report_source *src = &ctx->source[d->source];
        if (!cf_device_detail(o, i, src->driver, src->version, &d->item,
                              d->snapshot, d->size, d->needed, &d->usb_route) &&
            (d->snapshot || d->needed || (src->caps & RDCHCAP_SNAPSHOT_DETAIL))) ok = 0;
        cf_text(o, "\r\n");
        if (ctx->sidecar)
            ctx->sidecar(ctx->sidecar_context, i, src->driver, src->version, &d->item,
                         d->snapshot, d->size, d->needed, &d->usb_route);
    }
    cf_text(o, "HID devices Windows serves\r\n");
    if (!cf_output_room(o)) return 0;
    if (report_r4_init(ctx)) {
        ctx->hid_facts = GlobalAlloc(GMEM_FIXED, CF_HID_LIMIT * sizeof *ctx->hid_facts);
        if (ctx->hid_facts) {
            if (!cf_hid_report(o, &ctx->readers, &ctx->budget, ctx->hid_facts, &ctx->hid_count,
                               report_hid_owner, ctx)) ok = 0;
        } else {
            cf_text(o, "HID class information is unavailable.\r\n");
            ok = 0;
        }
    } else if (ctx->r4_blocked) ok = report_r4_timeout(o);
    else cf_text(o, not_read);
    return ok;
}

int cf_visit_details(cf_detail_fn visit, void *context, unsigned *count, enum cf_export_mode mode)
{
    struct report_context *c;
    unsigned i;
    int ok;
    c = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *c);
    *count = 0;
    if (!c) return 0;
    c->mode = mode;
    ok = collect_devices(c);
    if (!capture_devices(c)) ok = 0;
    *count = c->detail_count;
    for (i = 0; i < c->detail_count; ++i) {
        const struct report_device *d = &c->detail[i];
        const struct report_source *src = &c->source[d->source];
        if (!visit(context, i, src->driver, src->version, &d->item,
                   d->snapshot, d->size, d->needed, &d->usb_route)) ok = 0;
    }
    close_sources(c);
    GlobalFree(c);
    return ok;
}

/* Whether cf_snapshots would find a device to save. The device lists alone
 * say so: no snapshot is asked for and no PnP node is read. */
int cf_snapshot_present(void)
{
    struct report_context *c = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *c);
    int present;
    if (!c) return 0;
    collect_devices(c);
    present = c->detail_count != 0;
    close_sources(c);
    GlobalFree(c);
    return present;
}

struct inventory_row {
    const BYTE *entry, *paths;
    rdch_u32 driver;
};

static int inventory_after(const struct inventory_row *a, const struct inventory_row *b)
{
    static const unsigned keys[] = { RDCH_SN_INV_ENTRY_KIND, RDCH_SN_INV_ENTRY_PCI_LOCATION };
    rdch_u32 x, y;
    unsigned i;
    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        x = rdch_get32(a->entry + keys[i]);
        y = rdch_get32(b->entry + keys[i]);
        if (x != y) return x > y;
    }
    x = rdch_get16(a->entry + RDCH_SN_INV_ENTRY_ADDRESS);
    y = rdch_get16(b->entry + RDCH_SN_INV_ENTRY_ADDRESS);
    if (x != y) return x > y;
    for (i = 0; i < 16; ++i) {
        x = a->entry[RDCH_SN_INV_ENTRY_HID + i];
        y = b->entry[RDCH_SN_INV_ENTRY_HID + i];
        if (x != y) return x > y;
        if (!x) break;
    }
    if (a->driver != b->driver) return a->driver > b->driver;
    for (i = 0; i < RDCH_SN_INVENTORY_ENTRY; ++i) {
        if (i >= RDCH_SN_INV_ENTRY_PATH && i < RDCH_SN_INV_ENTRY_PATH + 4) continue;
        if (a->entry[i] != b->entry[i]) return a->entry[i] > b->entry[i];
    }
    x = rdch_get32(a->entry + RDCH_SN_INV_ENTRY_PATH);
    y = rdch_get32(b->entry + RDCH_SN_INV_ENTRY_PATH);
    if (x == RDCH_UNKNOWN || y == RDCH_UNKNOWN) return x > y;
    for (i = 0; i < RDCH_SN_PATH_SIZE; ++i) {
        unsigned left = a->paths[x * RDCH_SN_PATH_SIZE + i];
        unsigned right = b->paths[y * RDCH_SN_PATH_SIZE + i];
        if (left != right) return left > right;
        if (!left) break;
    }
    return 0;
}

static void identity_source(struct cf_output *o, const char *field, unsigned bits)
{
    static const char *const flags[] = {"literal", "returned", "method", "written", "evaluated"};
    unsigned i, printed = 0;
    bits &= 0x1f;
    cf_text(o, field);
    for (i = 0; i < sizeof flags / sizeof flags[0]; ++i) {
        if (!(bits & (1U << i))) continue;
        if (printed++) cf_text(o, ", ");
        cf_text(o, flags[i]);
    }
    if (!printed) cf_text(o, "not supplied");
    cf_text(o, "\r\n");
}

static void inventory_row_text(struct cf_output *o, const struct inventory_row *r)
{
    static const char *const kinds[] = {
        "Unknown inventory entry", "ACPI input node", "I2C HID candidate",
        "SMBus controller", "SMBus address probed", "Pass-through device", "PS/2 keyboard"
    };
    static const char *const outcomes[] = {
        "Unknown outcome", "taken", "not taken", "no answer", "RMI4 found", "ELAN found", "not tried"
    };
    const BYTE *p = r->entry;
    rdch_u32 kind = rdch_get32(p + RDCH_SN_INV_ENTRY_KIND);
    rdch_u32 reason = rdch_get32(p + RDCH_SN_INV_ENTRY_REASON);
    rdch_u32 path = rdch_get32(p + RDCH_SN_INV_ENTRY_PATH);
    rdch_u32 cid = rdch_get32(p + RDCH_SN_INV_ENTRY_CID_COUNT);
    cf_text(o, cf_driver(r->driver));
    cf_text(o, " - ");
    cf_text(o, label(kinds, sizeof kinds / sizeof kinds[0], kind));
    cf_text(o, " - ");
    cf_text(o, label(outcomes, sizeof outcomes / sizeof outcomes[0],
                      rdch_get32(p + RDCH_SN_INV_ENTRY_OUTCOME)));
    if (reason) {
        cf_text(o, " - Why: ");
        cf_text(o, reason == RDCH_REASON_PLATFORM_ABSENT ?
                "the platform is not installed" : cf_reason(reason));
    }
    cf_text(o, "\r\n");
    if (kind == 1 || kind == 2) {
        fixed_text(o, "_HID: ", (const char *)p + RDCH_SN_INV_ENTRY_HID, 16, 0);
        value(o, "_CID count: ", cid);
        if (cid) fixed_text(o, "_CID: ", (const char *)p + RDCH_SN_INV_ENTRY_CID, 16, 0);
        if (cid > 1) fixed_text(o, "_CID: ", (const char *)p + RDCH_SN_INV_ENTRY_CID + 16, 16, 0);
        word(o, "ACPI state: ", rdch_get32(p + RDCH_SN_INV_ENTRY_STA));
        if (path != RDCH_UNKNOWN)
            fixed_text(o, "ACPI path: ", (const char *)r->paths + path * RDCH_SN_PATH_SIZE,
                       RDCH_SN_PATH_SIZE, 0);
    }
    if (kind >= 2 && kind <= 4) {
        word(o, "PCI location: ", rdch_get32(p + RDCH_SN_INV_ENTRY_PCI_LOCATION));
        word(o, "PCI id: ", rdch_get32(p + RDCH_SN_INV_ENTRY_PCI_ID));
        if (kind != 3) word(o, "Bus address: ", rdch_get16(p + RDCH_SN_INV_ENTRY_ADDRESS));
        if (kind == 2) {
            static const char *const paths[] = {
                "not queried", "present", "absent", "invalid", "truncated", "ambiguous"
            };
            const BYTE *evidence = p + RDCH_SN_INV_ENTRY_IDENTITY;
            word(o, "HID descriptor register: ", rdch_get16(p + RDCH_SN_INV_ENTRY_REGISTER));
            value(o, "Speed (kHz): ", rdch_get32(p + RDCH_SN_INV_ENTRY_SPEED));
            value(o, "Interrupt: ", rdch_get32(p + RDCH_SN_INV_ENTRY_IRQ));
            cf_text(o, "Controller path: ");
            cf_text(o, evidence[0] < sizeof paths / sizeof paths[0] ? paths[evidence[0]] : paths[0]);
            cf_text(o, "\r\n");
            identity_source(o, "_HID source: ", evidence[1]);
            identity_source(o, "_CID source: ", evidence[2]);
            identity_source(o, "_STA source: ", evidence[3]);
        }
    }
    if (kind == 5 || kind == 6) {
        cf_text(o, "Identity\r\n");
        if (kind == 6 && !rdch_sn_keyboard_id(p + RDCH_SN_INV_ENTRY_IDENTITY))
            cf_text(o, "not read\r\n");
        else cf_dump(o, p + RDCH_SN_INV_ENTRY_IDENTITY, kind == 6 ? 2 : 8);
    }
}

static int report_inventory(struct cf_output *o, struct report_context *ctx)
{
    struct inventory_row rows[CF_SOURCE_COUNT * RDCH_SN_INVENTORY_COUNT], row;
    struct rdch_snapshot_block b;
    BYTE *wire;
    struct rdch_sn_export *work;
    DWORD size, needed, entries;
    unsigned i, j, k, count = 0;
    int ok = 1;
    open_sources(ctx);
    wire = GlobalAlloc(GMEM_FIXED, 2 * RDCH_SN_MAX);
    work = GlobalAlloc(GMEM_FIXED, sizeof *work);
    for (i = 0; i < CF_SOURCE_COUNT; ++i) {
        struct report_source *src = &ctx->source[i];
        if (!(src->caps & RDCHCAP_SNAPSHOT_DETAIL)) continue;
        if (!wire || !work || !fetch_snapshot(src, RDCH_SN_SCOPE_DRIVER, 0, wire,
                                               wire + RDCH_SN_MAX, work, &size, &needed, ctx->mode) ||
            !(src->scope = GlobalAlloc(GMEM_FIXED, size))) {
            ok = 0;
            continue;
        }
        src->scope_size = size;
        CopyMemory(src->scope, wire + RDCH_SN_MAX, size);
        b = snapshot_block(src->scope, size, RDCH_SN_INVENTORY);
        if (!b.data) continue;
        entries = rdch_get32(b.data);
        for (j = 0; j < entries; ++j) {
            row.entry = b.data + RDCH_SN_INV_ENTRIES + j * RDCH_SN_INVENTORY_ENTRY;
            row.paths = b.data + RDCH_SN_INV_ENTRIES + entries * RDCH_SN_INVENTORY_ENTRY + 4;
            row.driver = src->driver;
            for (k = count; k && inventory_after(&rows[k - 1], &row); --k)
                rows[k] = rows[k - 1];
            rows[k] = row;
            ++count;
        }
    }
    if (wire) GlobalFree(wire);
    if (work) GlobalFree(work);
    if (!count) cf_text(o, not_read);
    for (i = 0; i < count; ++i) inventory_row_text(o, &rows[i]);
    if (!app.vxd) cf_text(o, "The keyboard's identity is not read on this system.\r\n");
    return ok;
}

struct calibration_value {
    BYTE bytes[RDCH_SEAL_BYTES];
    DWORD size;
    LONG result;
};

static void calibration_read(HKEY key, struct calibration_value *v, const char *name)
{
    DWORD type = 0;
    cf_zero(v, sizeof *v);
    v->size = sizeof v->bytes;
    v->result = RegQueryValueExA(key, name, NULL, &type, v->bytes, &v->size);
    if (v->result == ERROR_SUCCESS && (type != REG_BINARY || v->size > sizeof v->bytes))
        v->result = ERROR_INVALID_DATA;
}

static int calibration_equal(const struct calibration_value *a, const struct calibration_value *b)
{
    unsigned i;
    if (a->result != b->result || a->size != b->size) return 0;
    if (a->result != ERROR_SUCCESS) return 1;
    for (i = 0; i < a->size; ++i)
        if (a->bytes[i] != b->bytes[i]) return 0;
    return 1;
}

enum calibration_health { CAL_ABSENT, CAL_UNREADABLE, CAL_DAMAGED, CAL_VALID };

static enum calibration_health calibration_health(struct cf_output *o, const char *name,
                              const struct calibration_value *v, BYTE *record, int legacy)
{
    enum calibration_health health;
    const char *message, *crc = "unavailable\r\n";
    cf_text(o, name);
    cf_text(o, ": ");
    if (v->result == ERROR_SUCCESS) {
        static const char *const seals[] = {
            "damaged (format)\r\n", "damaged (check value)\r\n", "invalid calibration\r\n", "valid\r\n"
        };
        int seal = cf_store_classify(record, v->bytes, v->size, legacy);
        message = seals[seal];
        health = seal == CF_SEAL_VALID ? CAL_VALID : CAL_DAMAGED;
        if (seal == CF_SEAL_BAD_CRC) crc = "not valid\r\n";
        else if (v->size == RDCH_SEAL_BYTES && seal >= CF_SEAL_BAD_RECORD) crc = "valid\r\n";
    } else if (v->result == ERROR_FILE_NOT_FOUND) {
        message = "absent\r\n";
        health = CAL_ABSENT;
    } else if (v->result == ERROR_INVALID_DATA || v->result == ERROR_MORE_DATA) {
        message = "damaged value (type or size)\r\n";
        health = CAL_DAMAGED;
    } else {
        message = crc = "<unreadable>\r\n";
        health = CAL_UNREADABLE;
    }
    cf_text(o, message);
    if (health != CAL_ABSENT) {
        cf_text(o, name);
        cf_text(o, " CRC: ");
        cf_text(o, crc);
    }
    return health;
}

static int calibration_name_order(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int calibration_spelling(HKEY root, const char *wanted)
{
    char name[256];
    DWORD at, len;
    unsigned wanted_len = lstrlenA(wanted);
    int exact = 0;
    LONG result;
    for (at = 0;; ++at) {
        len = sizeof name;
        result = RegEnumKeyExA(root, at, name, &len, NULL, NULL, NULL, NULL);
        if (result == ERROR_NO_MORE_ITEMS) return exact;
        if (result == ERROR_MORE_DATA) continue;
        if (result != ERROR_SUCCESS || len >= sizeof name) return 0;
        if (len != wanted_len) continue;
        if (!lstrcmpiA(name, wanted)) {
            if (calibration_name_order(name, wanted) || exact) return 0;
            exact = 1;
        }
    }
}

static int calibration_binding(struct cf_output *o, HKEY root, HKEY key, const char *name)
{
    struct calibration_value first[2], last[2];
    BYTE canon[RDCH_CAL_BYTES], backup[RDCH_CAL_BYTES];
    const BYTE *record;
    unsigned i, mode;
    enum calibration_health canonical, secondary;
    int valid;
    calibration_read(key, &first[0], "TouchCalData");
    calibration_read(key, &first[1], "TouchCalBackup");
    for (i = 0; i < 2; ++i) {
        calibration_read(key, &last[0], "TouchCalData");
        calibration_read(key, &last[1], "TouchCalBackup");
        if (calibration_equal(&first[0], &last[0]) && calibration_equal(&first[1], &last[1]))
            break;
        first[0] = last[0];
        first[1] = last[1];
    }
    if (i == 2 || !calibration_spelling(root, name)) {
        cf_text(o, "changed while read\r\n");
        return 0;
    }
    canonical = calibration_health(o, "Saved calibration", &last[0], canon, 1);
    secondary = calibration_health(o, "Backup calibration", &last[1], backup, 0);
    valid = canonical == CAL_VALID;
    record = valid ? canon : secondary == CAL_VALID ? backup : NULL;
    if (record) {
        if (!valid) cf_text(o, "Fit from the backup calibration.\r\n");
        mode = rdch_get16(record + 4);
        value(o, "Mode: ", mode);
        value(o, "Points: ", rdch_get16(record + 6));
        if (mode == 2)
            for (i = 8; i < 32; i += 4) word(o, "Fit term: ", rdch_get32(record + i));
        if (mode == 4) {
            for (i = 32; i < 48; i += 2) word(o, "Fit term: ", rdch_get16(record + i));
            word(o, "Flags: ", rdch_get16(record + 48));
        }
    }
    return (valid && (secondary == CAL_VALID || secondary == CAL_ABSENT)) ||
           (canonical == CAL_ABSENT && secondary == CAL_ABSENT);
}

struct calibration_entry {
    struct calibration_entry *next;
    enum rdch_bind_family family;
    char name[1];
};

static int calibration_store(struct cf_output *o, HKEY root, REGSAM view,
                             unsigned *number)
{
    char name[RDCH_INI_ID_MAX + 1];
    struct calibration_entry *entries = NULL, *entry, **link;
    HKEY key;
    DWORD at, len;
    LONG result;
    int ok = 1;
    enum rdch_bind_family family;

    /* Ordinals share one enumeration. Later spelling checks verify only
     * the selected key. */
    for (at = 0; !o->failed; ++at) {
        len = sizeof name;
        result = RegEnumKeyExA(root, at, name, &len, NULL, NULL, NULL, NULL);
        if (result == ERROR_NO_MORE_ITEMS) break;
        if (result != ERROR_MORE_DATA && result != ERROR_SUCCESS) goto incomplete;
        family = result == ERROR_MORE_DATA || len >= sizeof name ?
                 RDCH_BIND_UNKNOWN : rdch_bind_parse(name, len);
        if (family == RDCH_BIND_UNKNOWN) {
            value(o, "unrecognized binding ", ++*number);
            ok = 0;
            continue;
        }
        for (link = &entries; *link; link = &(*link)->next)
            if (calibration_name_order((*link)->name, name) >= 0) break;
        if (*link && !calibration_name_order((*link)->name, name)) continue;
        entry = GlobalAlloc(GMEM_FIXED, sizeof *entry + len);
        if (!entry) goto incomplete;
        entry->family = family;
        lstrcpyA(entry->name, name);
        entry->next = *link;
        *link = entry;
    }
    while (entries && !o->failed) {
        entry = entries;
        value(o, "binding ", ++*number);
        cf_text(o, entry->family == RDCH_BIND_USB ? "USB binding\r\n" :
                   entry->family == RDCH_BIND_I2C ? "I2C binding\r\n" : "Serial binding\r\n");
        if (!calibration_spelling(root, entry->name)) {
            cf_text(o, "changed while read\r\n");
            ok = 0;
        } else {
            result = RegOpenKeyExA(root, entry->name, 0, KEY_READ | view, &key);
            if (result == ERROR_SUCCESS) {
                if (!calibration_binding(o, root, key, entry->name))
                    ok = 0;
                RegCloseKey(key);
            } else {
                cf_text(o, result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND ?
                        "changed while read\r\n" : "Calibration store could not be read.\r\n");
                ok = 0;
            }
        }
        entries = entry->next;
        GlobalFree(entry);
    }
    if (!o->failed) return ok;

incomplete:
    while (entries) {
        entry = entries;
        entries = entry->next;
        GlobalFree(entry);
    }
    return 0;
}

static int calibration_census(struct cf_output *o, const char *owner, LONG result, HKEY key,
                              REGSAM view, unsigned *number)
{
    int ok = 0;
    if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND) return 1;
    cf_text(o, owner);
    cf_text(o, "\r\n");
    if (result == ERROR_SUCCESS) {
        unsigned before = *number;
        ok = calibration_store(o, key, view, number);
        RegCloseKey(key);
        if (ok && *number == before) cf_text(o, "No stored calibration.\r\n");
    }
    if (!ok) cf_text(o, "Calibration store could not be read.\r\n");
    return ok;
}

static int hosted_touch_stores(struct cf_output *o, unsigned *number);

static int report_calibration(struct cf_output *o, struct report_context *ctx)
{
    static const struct { rdch_u32 driver; const char *service; } owners[] = {
        { RDCH_DRV_I2CHID, "rdchidi" }, { RDCH_DRV_TOUCH, "rdctouch" }, { RDCH_DRV_TSER, "rdctser" }
    };
    HKEY root = NULL;
    LONG rc;
    unsigned i, number = 0;
    int ok = 1;
    int hosted = app.vxd ? app.os.dwMajorVersion == 4 && app.os.dwMinorVersion == 0 :
                           app.os.dwMajorVersion < 5;
    if (app.vxd) {
        rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_MACHINE_KEY "\\Calibration", 0, KEY_READ, &root);
        if (!calibration_census(o, hosted ? "RDCHID.VXD" : "RDCHID.VXD and RDCTOUCH.SYS",
                                rc, root, 0, &number)) ok = 0;
    }
    for (i = 0; i < sizeof owners / sizeof owners[0]; ++i) {
        if (owners[i].driver == RDCH_DRV_TOUCH && hosted) {
            if (app.vxd) {
                if (!hosted_touch_stores(o, &number)) ok = 0;
                continue;
            }
            rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                              CF_SERVICES "\\WDMHOST\\Drivers\\RDCTOUCH\\Parameters\\Calibration",
                              0, KEY_READ, &root);
        } else {
            if (app.vxd) continue;
            rc = cf_service_key(owners[i].service, "Parameters\\Calibration", &root);
        }
        if (!calibration_census(o, cf_driver(owners[i].driver), rc, root, 0, &number)) ok = 0;
    }
    if (!app.vxd && app.os.dwMajorVersion >= 5) {
        SYSTEM_INFO info;
        system_info_fn native = (system_info_fn)GetProcAddress(
            GetModuleHandleA("KERNEL32.DLL"), "GetNativeSystemInfo");
        REGSAM view = 0;
        if (native) {
            native(&info);
            if (info.wProcessorArchitecture == 9 || info.wProcessorArchitecture == 6)
                view = 0x0100; /* KEY_WOW64_64KEY */
        }
        rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_MACHINE_KEY "\\Serial\\Parameters\\Calibration",
                          0, KEY_READ | view, &root);
        if (!calibration_census(o, "Serial touch store", rc, root, view, &number)) ok = 0;
    }
    if (ctx) for (i = 0; i < ctx->detail_count; ++i) {
        const struct report_device *d = &ctx->detail[i];
        if (!d->has_calibration || d->store_state == RDCH_SN_CAL_STORE_SAME) continue;
        cf_text(o, "Calibration comparison for device: ");
        cf_device_number(o, i);
        cf_text(o, "\r\n");
        cf_text(o, d->store_state == RDCH_SN_CAL_STORE_DIFFERENT ?
                "The saved calibration is not the one in use.\r\n" :
                d->store_state == RDCH_SN_CAL_STORE_DAMAGED ?
                "The saved calibration could not be checked.\r\n" :
                "The saved and in-use calibrations could not be compared.\r\n");
    }
    if (ok && !number) cf_text(o, "No stored calibration.\r\n");
    return ok;
}

static int bytes_equal(const char *a, const char *b, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

static int current_record(const struct report_context *ctx, const BYTE *p, DWORD n, DWORD uptime)
{
    struct rdch_refusal r;
    unsigned i;
    if (!ctx || rdch_refusal_read(&r, p, n) != RDCH_READ_OK || r.uptime_ms > uptime) return 0;
    for (i = 0; i < ctx->device_count; ++i) {
        const struct rdch_evidence *e = &ctx->devices[i];
        if (e->function == r.id.function && e->pci_loc == r.id.pci_loc &&
            e->bus_addr == r.id.bus_addr && e->reason == r.reason &&
            bytes_equal(e->acpi_path, r.id.acpi_path, RDCH_PATH_SIZE) &&
            bytes_equal(e->pnp_id, r.id.pnp_hid, RDCH_PNP_SIZE)) return 1;
    }
    return 0;
}

static struct rdch_snapshot_block refused_identity(const struct rdch_snapshot_block *capture)
{
    struct rdch_snapshot_block b = {0, 0, NULL};
    const BYTE *p;
    rdch_u32 offset = RDCH_SN_REF_BLOCKS;
    if (!capture->data) return b;
    while (offset < capture->length) {
        p = capture->data + offset;
        b.type = rdch_get32(p);
        b.length = rdch_get32(p + 4);
        b.data = p + RDCH_SN_BLOCK_SIZE;
        if (b.type == RDCH_SN_IDENTITY) return b;
        offset += RDCH_SN_BLOCK_SIZE + b.length;
    }
    b.data = NULL;
    return b;
}

static int refused_match(const struct rdch_snapshot_block *capture, const struct rdch_refusal *record)
{
    struct rdch_snapshot_block identity = refused_identity(capture);
    const BYTE *p;
    if (!identity.data || record->step != rdch_get32(capture->data + RDCH_SN_REF_STEP) ||
        record->reason != rdch_get32(capture->data + RDCH_SN_REF_REASON) ||
        record->uptime_ms != rdch_get32(capture->data + RDCH_SN_REF_UPTIME)) return 0;
    p = identity.data + RDCH_SN_ID_ROUTE_DATA;
    switch (rdch_get32(identity.data)) {
    case RDCH_ROUTE_USB:
        return record->id.function == RDCH_FN_USB_TOUCH &&
               record->hid_ids == ((rdch_u32)rdch_get16(p) | ((rdch_u32)rdch_get16(p + 2) << 16));
    case RDCH_ROUTE_PLATFORM_I2C:
        return record->id.function == RDCH_FN_I2CHID && record->id.bus_addr == rdch_get16(p) &&
               record->detail == rdch_get32(capture->data + RDCH_SN_REF_DETAIL) &&
               record->detail2 == rdch_get32(capture->data + RDCH_SN_REF_DETAIL2) &&
               record->id.pnp_hid[0] && record->id.acpi_path[0] &&
               bytes_equal(record->id.pnp_hid, (const char *)p + 8 + RDCH_SN_ID_ACPI_HID, RDCH_PNP_SIZE) &&
               bytes_equal(record->id.acpi_path, (const char *)p + 8 + RDCH_SN_ID_ACPI_PATH, RDCH_PATH_SIZE);
    case RDCH_ROUTE_SMBUS:
    case RDCH_ROUTE_PS2_TO_SMBUS:
        return record->id.function == RDCH_FN_SMBUS && record->id.bus_addr == rdch_get16(p) &&
               record->id.pci_loc == rdch_get32(p + RDCH_SN_ID_SMB_PCI);
    case RDCH_ROUTE_SERIAL:
        return record->id.function == RDCH_FN_SERIAL_TOUCH && record->id.bus_addr == rdch_get16(p);
    case RDCH_ROUTE_PS2:
        return record->id.function == RDCH_FN_PS2;
    default: return 0;
    }
}

struct report_refusal {
    struct report_refusal *next, *owner;
    struct rdch_snapshot_block capture;
    struct rdch_refusal record;
    rdch_u32 driver;
    unsigned size;
    int current, used, live;
    BYTE raw[1];
};

static int same_refusal(const struct rdch_refusal *a, const struct rdch_refusal *b)
{
    if (a->id.function == RDCH_FN_USB_TOUCH) return 0;
    if (a->id.function == RDCH_FN_I2CHID &&
        (!a->id.acpi_path[0] || !b->id.acpi_path[0] ||
         a->id.pci_loc == RDCH_UNKNOWN || b->id.pci_loc == RDCH_UNKNOWN)) return 0;
    return rdch_same_identity(&a->id, &b->id) &&
           a->step == b->step && a->reason == b->reason && a->uptime_ms == b->uptime_ms &&
           a->status == b->status && a->detail == b->detail && a->detail2 == b->detail2;
}

static struct report_refusal *remember_refusal(struct report_context *ctx, const BYTE *raw,
                                               unsigned size, int current, int live)
{
    struct rdch_refusal record;
    struct report_refusal *row, *match = NULL;
    if (size > RDCH_RF_LIMIT || !cf_refusal_decode(&record, raw, size)) return NULL;
    if (live) for (row = ctx->refusals; row; row = row->next) {
        if (row->live || row->size != size || !same_refusal(&row->record, &record) ||
            !bytes_equal((const char *)row->raw, (const char *)raw, size)) continue;
        if (match) { match = NULL; break; }
        match = row;
    }
    if (match) {
        match->current = current;
        match->live = 1;
        return match;
    }
    row = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *row + size);
    if (!row) return NULL;
    row->record = record;
    row->size = size;
    row->current = current;
    row->live = live;
    CopyMemory(row->raw, raw, size);
    *ctx->refusal_next = row;
    ctx->refusal_next = &row->next;
    return row;
}

static int remember_capture(struct report_context *ctx, const struct rdch_snapshot_block *b,
                            rdch_u32 driver, struct report_refusal *owner)
{
    struct report_refusal *row = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *row + b->length);
    if (!row) return 0;
    row->capture = *b;
    row->capture.data = row->raw;
    row->driver = driver;
    row->owner = owner;
    CopyMemory(row->raw, b->data, b->length);
    *ctx->refusal_next = row;
    ctx->refusal_next = &row->next;
    return 1;
}

static struct report_refusal *capture_owner(struct report_refusal *first,
                                            const struct rdch_snapshot_block *capture,
                                            rdch_u32 driver, int live)
{
    struct report_refusal *row, *match = NULL;
    for (row = first; row; row = row->next) {
        if (!row->size || row->record.id.driver != driver || row->live != live ||
            !refused_match(capture, &row->record)) continue;
        /* USB scope has no instance identity. The registry class key supplies
           the association for a saved USB capture. */
        if (row->record.id.function == RDCH_FN_USB_TOUCH) continue;
        if (match) return NULL;
        match = row;
    }
    if (match && live && match->record.id.function == RDCH_FN_I2CHID && !match->current)
        return NULL;
    return match;
}

static int registry_capture(HKEY key, BYTE *buf, rdch_u32 driver,
                            struct rdch_snapshot_block *block)
{
    struct rdch_snapshot header;
    rdch_u32 total, offset = RDCH_SN_SIZE;
    DWORD size = RDCH_SN_REFUSED_VALUE_MAX, type;
    LONG rc = RegQueryValueExA(key, "RdcHidRefusedStart", NULL, &type, buf, &size);
    if (rc == ERROR_FILE_NOT_FOUND || (rc == ERROR_SUCCESS && !size)) return 0;
    if (rc != ERROR_SUCCESS || type != REG_BINARY || size > RDCH_SN_REFUSED_VALUE_MAX ||
        rdch_snapshot_read(&header, buf, size, &total) != RDCH_READ_OK || total != size ||
        header.driver != driver || header.index != RDCH_SN_SCOPE_DRIVER ||
        header.function || header.level > RDCH_LEVEL_MAX || !(header.flags & RDCH_SN_F_REFUSED) ||
        rdch_snapshot_next(block, buf, size, &offset) != RDCH_READ_OK || offset != size ||
        rdch_sn_block_read(block, RDCH_SN_REFUSED_START) != RDCH_READ_OK) return -1;
    return 1;
}

typedef int (*refusal_fn)(struct cf_output *, const rdch_u8 *, unsigned, int);

static int registry_refusals(struct cf_output *o, HKEY key, refusal_fn render, unsigned *shown,
                             struct report_context *ctx, rdch_u32 driver)
{
    unsigned i;
    DWORD size, type, overwritten;
    LONG rc;
    BYTE *buffer;
    char name[] = "Refusal0";
    struct rdch_snapshot_block saved;
    int ok = 1, captured = 0;
    int gather = ctx && ctx->sources_open;
    struct report_refusal **first = gather ? ctx->refusal_next : NULL;
    buffer = GlobalAlloc(GMEM_FIXED, RDCH_RF_LIMIT + RDCH_SN_REFUSED_VALUE_MAX);
    if (!buffer) return 0;
    if (gather && driver == RDCH_DRV_I2CHID)
        captured = registry_capture(key, buffer + RDCH_RF_LIMIT, driver, &saved);
    if (captured < 0) ok = 0;
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        size = RDCH_RF_LIMIT;
        name[7] = (char)('0' + i);
        rc = RegQueryValueExA(key, name, NULL, &type, buffer, &size);
        if (rc == ERROR_FILE_NOT_FOUND) continue;
        if (rc != ERROR_SUCCESS || type != REG_BINARY ||
            (gather && driver && (size < RDCH_RF_SIZE || rdch_get32(buffer + RDCH_RF_DRIVER) != driver)) ||
            (gather ? !remember_refusal(ctx, buffer, size, 0, 0) : !render(o, buffer, size, 0))) {
            cf_text(o, "Refusal record could not be read.\r\n");
            ok = 0;
        } else ++*shown;
    }
    rc = cf_dword(key, "Overwritten", &overwritten);
    if (rc == ERROR_SUCCESS) value(o, "Overwritten records: ", overwritten);
    else if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) ok = 0;
    /* Only records from this Diagnostics key can own its saved capture. A
       live record can coalesce with that row using its full private identity. */
    if (captured > 0 && !remember_capture(ctx, &saved, driver,
                                        capture_owner(*first, &saved, driver, 0))) ok = 0;
    GlobalFree(buffer);
    return ok;
}

typedef int (*class_key_fn)(void *, HKEY);

static int class_driver_keys(class_key_fn visit, void *context)
{
    char family[64], instance[64];
    HKEY classes, group, key;
    LONG rc;
    DWORD i, j, n;
    int ok = 1;
    rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, app.vxd ? CF_SERVICES "\\Class" :
                      "System\\CurrentControlSet\\Control\\Class", 0, KEY_READ, &classes);
    if (rc != ERROR_SUCCESS) return rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND;
    for (i = 0;; ++i) {
        n = sizeof family;
        rc = RegEnumKeyExA(classes, i, family, &n, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc == ERROR_MORE_DATA) { ok = 0; continue; }
        if (rc != ERROR_SUCCESS) { ok = 0; break; }
        rc = RegOpenKeyExA(classes, family, 0, KEY_READ, &group);
        if (rc != ERROR_SUCCESS) {
            if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) ok = 0;
            continue;
        }
        for (j = 0;; ++j) {
            n = sizeof instance;
            rc = RegEnumKeyExA(group, j, instance, &n, NULL, NULL, NULL, NULL);
            if (rc == ERROR_NO_MORE_ITEMS) break;
            if (rc == ERROR_MORE_DATA) { ok = 0; continue; }
            if (rc != ERROR_SUCCESS) { ok = 0; break; }
            /* Windows 2000 and later close a class's Properties key to
             * everyone; it is not a driver's key. */
            if (!lstrcmpiA(instance, "Properties")) continue;
            rc = RegOpenKeyExA(group, instance, 0, KEY_READ, &key);
            if (rc != ERROR_SUCCESS) {
                if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) ok = 0;
                continue;
            }
            if (!visit(context, key)) ok = 0;
            RegCloseKey(key);
        }
        RegCloseKey(group);
    }
    RegCloseKey(classes);
    return ok;
}

struct touch_refusals {
    struct cf_output *out;
    struct report_context *report;
    unsigned *shown;
};

static int touch_refusal_key(void *context, HKEY key)
{
    struct touch_refusals *r = context;
    DWORD type, n = RDCH_RF_LIMIT;
    BYTE *buffer;
    struct rdch_snapshot_block saved;
    struct report_refusal *row = NULL;
    int captured;
    LONG rc;
    buffer = GlobalAlloc(GMEM_FIXED, RDCH_RF_LIMIT + RDCH_SN_REFUSED_VALUE_MAX);
    if (!buffer) return 0;
    rc = RegQueryValueExA(key, "RdcHidRefusal", NULL, &type, buffer, &n);
    captured = registry_capture(key, buffer + RDCH_RF_LIMIT, RDCH_DRV_TOUCH, &saved);
    if (rc == ERROR_SUCCESS && type == REG_BINARY && n >= RDCH_RF_SIZE &&
        n <= RDCH_RF_LIMIT && rdch_get32(buffer + RDCH_RF_DRIVER) == RDCH_DRV_TOUCH) {
        row = remember_refusal(r->report, buffer, n, 0, 0);
        if (row) ++*r->shown;
    }
    if (captured > 0 && !remember_capture(r->report, &saved, RDCH_DRV_TOUCH,
                                        row && refused_match(&saved, &row->record) ? row : NULL))
        captured = -1;
    GlobalFree(buffer);
    return captured >= 0 && (rc == ERROR_FILE_NOT_FOUND || row != NULL);
}

static int touch_registry_refusals(struct cf_output *o, struct report_context *ctx, unsigned *shown)
{
    struct touch_refusals r;
    r.out = o;
    r.report = ctx;
    r.shown = shown;
    return class_driver_keys(touch_refusal_key, &r);
}

static int live_refusals(struct report_context *ctx,
                         struct report_source *src, unsigned *shown)
{
    BYTE reply[RDCH_LG_SIZE + RDCH_RF_SLOTS * RDCH_RF_SIZE];
    DWORD got, count, flags, i;
    int ok = 1;
    if (!source_call(src, RDCHCTL_GET_DIAGNOSTICS, NULL, reply, sizeof reply, &got) ||
        got < RDCH_LG_SIZE || got > sizeof reply ||
        rdch_get32(reply + RDCH_LG_MAGIC) != RDCH_LG_MAGIC_RHLG ||
        rdch_get32(reply + RDCH_LG_VERSION) != RDCH_DIAG_VERSION ||
        rdch_get32(reply + RDCH_LG_BYTES) != got ||
        rdch_get32(reply + RDCH_LG_DRIVER) != src->driver) return 0;
    count = rdch_get32(reply + RDCH_LG_REFUSALS);
    flags = rdch_get32(reply + RDCH_LG_FLAGS);
    if (count > RDCH_RF_SLOTS || got != RDCH_LG_SIZE + count * RDCH_RF_SIZE) return 0;
    for (i = 0; i < count; ++i) {
        const BYTE *raw = reply + RDCH_LG_SIZE + i * RDCH_RF_SIZE;
        int current = !(flags & RDCH_LG_F_ORIGIN) ||
                      (flags & (1UL << (RDCH_LG_ORIGIN_SHIFT + i))) != 0;
        if (rdch_get32(raw + RDCH_RF_DRIVER) != src->driver ||
            !remember_refusal(ctx, raw, RDCH_RF_SIZE, current, 1)) {
            ok = 0;
            continue;
        }
        ++*shown;
    }
    return ok;
}

static int render_refusals(struct cf_output *o, struct report_context *ctx,
                           refusal_fn render, unsigned *shown)
{
    struct report_refusal *row, *owner;
    unsigned i;
    int ok = 1;
    for (row = ctx->refusals; row; row = row->next) {
        if (row->size) continue;
        owner = row->owner;
        if (owner && !owner->capture.data) {
            owner->capture = row->capture;
            row->used = 1;
        }
    }
    for (i = 0; i < CF_SOURCE_COUNT; ++i) {
        struct report_source *src = &ctx->source[i];
        struct rdch_snapshot_block live = snapshot_block(src->scope, src->scope_size, RDCH_SN_REFUSED_START);
        if (!live.data) continue;
        owner = capture_owner(ctx->refusals, &live, src->driver, 1);
        if (owner) owner->capture = live;
        else if (!remember_capture(ctx, &live, src->driver, NULL)) ok = 0;
    }
    for (row = ctx->refusals; row; row = row->next) {
        if (row->size && !render(o, row->raw, row->size, row->current)) ok = 0;
        if (!row->capture.data || row->used) continue;
        if (!row->size) {
            ++*shown;
            cf_text(o, "Refused start with no matching refusal record\r\n");
            cf_text(o, cf_driver(row->driver));
            cf_text(o, "\r\n");
        }
        if (!cf_refused_detail(o, &row->capture)) ok = 0;
    }
    while ((row = ctx->refusals) != NULL) {
        ctx->refusals = row->next;
        GlobalFree(row);
    }
    return ok;
}

static int refusals(struct cf_output *o, struct report_context *ctx, refusal_fn render)
{
    BYTE reply[RDCH_LG_SIZE + RDCH_RF_SLOTS * RDCH_RF_SIZE];
    DWORD got, count, i, uptime, flags;
    unsigned shown = 0;
    int gather = ctx && ctx->sources_open;
    static const char empty[] = "No refusal records.\r\n";
    HKEY key;
    int ok = 1;
    LONG rc;
    if (gather) ctx->refusal_next = &ctx->refusals;
    if (app.vxd) {
        if ((app.caps & RDCHCAP_GET_DIAGNOSTICS) &&
            cf_ioctl(RDCHCTL_GET_DIAGNOSTICS, NULL, reply, sizeof(reply), &got) &&
            got >= RDCH_LG_SIZE && got <= sizeof(reply) &&
            rdch_get32(reply) == RDCH_LG_MAGIC_RHLG &&
            rdch_get32(reply + RDCH_LG_VERSION) == RDCH_DIAG_VERSION &&
            rdch_get32(reply + RDCH_LG_BYTES) == got &&
            rdch_get32(reply + RDCH_LG_DRIVER) == RDCH_DRV_VXD) {
            count = rdch_get32(reply + RDCH_LG_REFUSALS);
            uptime = rdch_get32(reply + RDCH_LG_UPTIME_MS);
            flags = rdch_get32(reply + RDCH_LG_FLAGS);
            if (count <= RDCH_RF_SLOTS && got == RDCH_LG_SIZE + count * RDCH_RF_SIZE) {
                for (i = 0; i < count; ++i) {
                    BYTE *p = reply + RDCH_LG_SIZE + i * RDCH_RF_SIZE;
                    int current = flags & RDCH_LG_F_ORIGIN
                        ? (flags & (1UL << (RDCH_LG_ORIGIN_SHIFT + i))) != 0
                        : current_record(ctx, p, RDCH_RF_SIZE, uptime);
                    if (gather ? !remember_refusal(ctx, p, RDCH_RF_SIZE, current, 1) :
                                 !render(o, p, RDCH_RF_SIZE, current)) {
                        cf_text(o, "Refusal record could not be read.\r\n");
                        ok = 0;
                    }
                }
                if (ctx && ctx->sources_open) {
                    if (!touch_registry_refusals(o, ctx, &shown)) ok = 0;
                    if ((ctx->source[4].caps & RDCHCAP_GET_DIAGNOSTICS) &&
                        !live_refusals(ctx, &ctx->source[4], &shown)) ok = 0;
                    if (!render_refusals(o, ctx, render, &shown)) ok = 0;
                }
                if (!ok) cf_text(o, "Refusal records could not be read.\r\n");
                else if (!count && !shown) cf_text(o, empty);
                return ok;
            }
        }
        rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_MACHINE_KEY "\\Diagnostics", 0, KEY_READ, &key);
        if (rc == ERROR_SUCCESS) {
            registry_refusals(o, key, render, &shown, ctx, RDCH_DRV_VXD);
            RegCloseKey(key);
        }
        if (ctx && ctx->sources_open) {
            touch_registry_refusals(o, ctx, &shown);
            if (ctx->source[4].caps & RDCHCAP_GET_DIAGNOSTICS)
                live_refusals(ctx, &ctx->source[4], &shown);
            render_refusals(o, ctx, render, &shown);
        }
        cf_text(o, "Live refusal records could not be read.\r\n");
        return 0;
    }
    for (i = 0; cf_services[i]; ++i) {
        rc = cf_service_key(cf_services[i], "Diagnostics", &key);
        if (rc == ERROR_SUCCESS) {
            unsigned j;
            rdch_u32 driver = 0;
            for (j = 1; j < CF_SOURCE_COUNT; ++j)
                if (!lstrcmpiA(cf_services[i], control_sources[j].path + 4)) {
                    driver = control_sources[j].driver;
                    break;
                }
            if (!registry_refusals(o, key, render, &shown, ctx, driver)) ok = 0;
            RegCloseKey(key);
        } else if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) {
            ok = 0;
        }
    }
    if (ctx && ctx->sources_open) {
        if (!touch_registry_refusals(o, ctx, &shown)) ok = 0;
        for (i = 1; i < CF_SOURCE_COUNT; ++i)
            if ((ctx->source[i].caps & RDCHCAP_GET_DIAGNOSTICS) &&
                !live_refusals(ctx, &ctx->source[i], &shown)) ok = 0;
        if (!render_refusals(o, ctx, render, &shown)) ok = 0;
    }
    if (!ok) cf_text(o, "Refusal records could not be read.\r\n");
    else if (!shown) cf_text(o, empty);
    return ok;
}

/* The window's Devices list: two lines for each device, in plain words. */
int cf_devices_incomplete;
int cf_devices_row[RDCH_ST_KIND_LAST + 1];

#define VIEW_DEVICES 40
#define VIEW_ROWS 48
#define VIEW_NAME 61            /* 60 characters of a name at most */
/* Past every source a Status row can come from. */
#define NO_STATUS CAL_SOURCE_COUNT  /* a driver of ours that sends no row */
#define NO_STATUS_GAME (NO_STATUS + 1)  /* the game pads' */
#define NO_STATUS_REST (NO_STATUS + 2)
#define NO_SOURCE CF_NO_SOURCE      /* not a driver of ours */
/* Two more states of a device in the list. */
#define VIEW_OFF (-3)               /* a setting switched its input off */

struct view_device {
    char name[VIEW_NAME];
    const char *who;
    int state;
    unsigned source;            /* of our drivers; NO_SOURCE for none */
    int pointer, keyboard;
    int from_row;               /* it is a Status row's own, no node of Windows */
    rdch_u32 row_id, generation; /* of that row */
    unsigned number;
};

struct view {
    struct view_device device[VIEW_DEVICES];
    struct { unsigned source; struct rdch_st_row row; int calibrate, say; } row[VIEW_ROWS];
    unsigned devices, rows;
    int cut;                    /* a device or a row found no room */
};

static struct view *viewing;

static const char ours_words[] = "RDC WinHID driver";

/* name begins with start, in any case. */
static int starts_with(const char *name, const char *start)
{
    char text[24];
    unsigned i, n = lstrlenA(start);
    for (i = 0; i < n && name[i]; ++i) text[i] = name[i];
    text[i] = 0;
    return !lstrcmpiA(text, start);
}

/* The source of a driver of ours by its whole name, with or without .sys or
 * .vxd; NO_SOURCE else. */
static unsigned source_of(const char *name)
{
    static const struct { const char *name; unsigned char source; } list[] = {
        { "rdchid", 0 }, { "plat", 0 }, { "rdcps2", 1 }, { "platps2", 1 }, { "rdcsmb", 2 },
        { "platsmb", 2 }, { "rdchidi", 3 }, { "rdchidc", 3 }, { "plathidi", 3 },
        { "rdctouch", 4 }, { "rdctser", 5 }, { "rdcupad", NO_STATUS_GAME }, { "rdcutpad", NO_STATUS },
        { "plati2c", NO_STATUS_REST }
    };
    char text[24];
    unsigned i, n;
    for (n = 0; n + 1 < sizeof text && name[n]; ++n) text[n] = name[n];
    text[n] = 0;
    if (name[n]) return NO_SOURCE;
    if (n > 4 && (!lstrcmpiA(text + n - 4, ".sys") || !lstrcmpiA(text + n - 4, ".vxd")))
        text[n - 4] = 0;
    for (i = 0; i < sizeof list / sizeof list[0]; ++i)
        if (!lstrcmpiA(text, list[i].name)) return list[i].source;
    return NO_SOURCE;
}

/* The loaders and minidrivers Windows 95 to Me bring. A name with "*" is a
 * driver built into VMM32. */
static int windows_loader(const char *name)
{
    static const char *const stock[] = {
        "*vkd", "*vmouse", "*ntkern", "*ios", "*configmg", "*vcomm", "*pci", "*acpi",
        "vcomm.vxd", "ntkern.vxd", "mmdevldr.vxd", "ios.vxd", "serenum.vxd", "isapnp.vxd",
        "bios.vxd", "hidusb.sys", "usbhub.sys", "uhcd.sys", "openhci.sys"
    };
    unsigned i;
    if (!name || !*name) return 1;
    for (i = 0; i < sizeof stock / sizeof stock[0]; ++i)
        if (!lstrcmpiA(name, stock[i])) return 1;
    return 0;
}

/* Windows' name as the list shows it: cut to 60 characters with "...",
 * between two of them, without blanks around it. 0 where nothing is left. */
static int view_name(const char *from, char out[VIEW_NAME])
{
    unsigned i = 0, n, cut = 0, wide;
    while (*from && (unsigned char)*from <= ' ') ++from;
    while (from[i]) {
        wide = from[i + 1] && IsDBCSLeadByte((BYTE)from[i]) ? 2 : 1;
        if (i + wide <= VIEW_NAME - 4) cut = i + wide;
        i += wide;
    }
    while (i && (unsigned char)from[i - 1] <= ' ') --i;
    if (i < VIEW_NAME) {
        unsigned at = 0;
        /* A first byte with nothing after it is no character. */
        while (at < i) at += IsDBCSLeadByte((BYTE)from[at]) ? 2 : 1;
        cut = at > i ? i - 1 : i;
    }
    for (n = 0; n < cut; ++n) out[n] = (unsigned char)from[n] < ' ' ? ' ' : from[n];
    if (i >= VIEW_NAME) {
        out[n++] = '.';
        out[n++] = '.';
        out[n++] = '.';
    }
    out[n] = 0;
    return n != 0;
}

static struct view_device *view_add(const char *name, const char *other)
{
    struct view_device *d;
    if (viewing->devices == VIEW_DEVICES) {
        viewing->cut = 1;
        return NULL;
    }
    d = &viewing->device[viewing->devices++];
    if (!view_name(name, d->name) && !view_name(other, d->name)) view_name("Device", d->name);
    d->source = NO_SOURCE;
    return d;
}

static void view_seen(const struct cf_seen *seen)
{
    static const char *const stock[] = {
        "i8042prt", "kbdclass", "mouclass", "sermouse", "inport", "busmouse"
    };
    struct view_device *d = view_add(seen->name, seen->cls);
    const char *filter;
    unsigned i;
    if (!d) return;
    d->state = seen->state;
    d->keyboard = !lstrcmpiA(seen->cls, "Keyboard");
    d->pointer = !lstrcmpiA(seen->cls, "Mouse");
    /* Ours is what names a driver of ours as this device's: its service, its
     * loader or minidriver, or a filter it has. */
    d->source = source_of(seen->service);
    for (i = 0; i < 2; ++i) {
        const char *name = i ? seen->minidriver : seen->loader;
        if (d->source >= NO_STATUS && name && source_of(name) != NO_SOURCE)
            d->source = source_of(name);
    }
    for (filter = seen->filters; *filter; filter += lstrlenA(filter) + 1)
        if (d->source >= NO_STATUS && source_of(filter) != NO_SOURCE)
            d->source = source_of(filter);
    if (d->source != NO_SOURCE) {
        d->who = ours_words;
    } else if (!seen->service[0] && (!seen->keyed || seen->state == 28 || seen->state == 1)) {
        d->who = "No driver";
    } else if (!lstrcmpiA(seen->provider, "Retro Driver Consortium")) {
        /* We make other drivers too: this names none of them. */
    } else if (seen->provider[0]) {
        d->who = starts_with(seen->provider, "Microsoft") || seen->provider[0] == '(' ?
                 "Windows driver" : "Other driver";
    } else if (app.vxd) {
        if ((seen->loader && seen->loader[0]) || (seen->minidriver && seen->minidriver[0]))
            d->who = windows_loader(seen->loader) && windows_loader(seen->minidriver) ?
                     "Windows driver" : "Other driver";
    } else {
        for (i = 0; i < sizeof stock / sizeof stock[0]; ++i)
            if (!lstrcmpiA(seen->service, stock[i])) d->who = "Windows driver";
        /* NT 3.x and 4.0 name no provider: a service Windows does not ship
         * is another maker's. */
        if (!d->who && seen->service[0] && app.os.dwMajorVersion < 5) d->who = "Other driver";
    }
}

static int view_discard(void *context, const void *bytes, unsigned length)
{
    (void)context;
    (void)bytes;
    (void)length;
    return 1;
}

/* RDCHID.VXD's own list has the devices Windows 95 to Me does not: those of
 * the SMBus and I2C. A PS/2 device is in Windows' list. */
static void view_vxd(void)
{
    static const char *const kinds[] = {
        "SMBus touch pad", "SMBus touch pad", "I2C HID touch pad", "I2C HID mouse",
        "I2C HID keyboard", "I2C HID touch screen", "I2C HID pen"
    };
    struct rdch_evidence e;
    struct view_device *d;
    DWORD got, i;
    BYTE *buf;
    if (!app.vxd || !(app.caps & RDCHCAP_LIST_DEVICES)) return;
    buf = GlobalAlloc(GMEM_FIXED, CF_LIST_BYTES);
    if (!buf) {
        viewing->cut = 1;
        return;
    }
    if (!cf_ioctl(RDCHCTL_LIST_DEVICES, NULL, buf, CF_LIST_BYTES, &got) || got > CF_LIST_BYTES ||
        got % RDCH_EV_SIZE)
        viewing->cut = 1;
    else
        for (i = 0; i < got; i += RDCH_EV_SIZE) {
            if (rdch_evidence_read(&e, buf + i, RDCH_EV_SIZE) != RDCH_READ_OK ||
                e.protocol < 8 || e.protocol > 14 || e.state == RDCH_STATE_OTHER_DRIVER ||
                e.state == RDCH_STATE_LEFT_TO_WINDOWS)
                continue;
            d = view_add(kinds[e.protocol - 8], "");
            if (!d) break;
            d->who = ours_words;
            d->source = 0;
            d->keyboard = e.protocol == 12;
            d->pointer = e.protocol < 12;
            d->state = e.state == RDCH_STATE_SERVED || e.state == RDCH_STATE_FALLBACK ?
                       CF_WORKING : CF_NOT_WORKING;
        }
    GlobalFree(buf);
}

static void view_status(const struct cal_status *status, enum cal_source source)
{
    unsigned i;
    for (i = 0; i < status->count; ++i) {
        const struct rdch_st_row *row = &status->rows[i];
        if (viewing->rows == VIEW_ROWS) {
            viewing->cut = 1;
            break;
        }
        if (row->kind != RDCH_ST_KIND_REFUSAL) note_capture(row);
        viewing->row[viewing->rows].source = (unsigned)source;
        viewing->row[viewing->rows].row = *row;
        viewing->row[viewing->rows++].calibrate = row->kind != RDCH_ST_KIND_REFUSAL &&
            (cal_needed(row, NULL, RDCH_CAL_UNBOUND) || cal_rotation_needed(source, row));
    }
}

/* The Status of every source, the serial screen of RDCHMON among them
 * (record 0013, section 14.4). */
static void view_sources(struct report_context *ctx)
{
    BYTE bytes[RDCH_ST_MAX_BLOCK];
    struct cal_status status;
    HANDLE handle;
    unsigned i;
    DWORD n, error;
    cf_devices_incomplete = 0;
    for (i = 0; i < CF_SOURCE_COUNT; ++i) {
        error = ctx->source[i].error;
        /* The 9x primary source: a failed open or version query leaves no caps. */
        if (ctx->source[i].driver == RDCH_DRV_VXD && app.vxd &&
            !(ctx->source[i].caps & RDCHCAP_STATUS))
            cf_devices_incomplete = 1;
        if (ctx->source[i].caps & RDCHCAP_STATUS) {
            if (!source_call(&ctx->source[i], RDCHCTL_STATUS, NULL, bytes, sizeof bytes, &n) ||
                !cal_status_decode(&status, bytes, n)) {
                cf_devices_incomplete = 1;
                continue;
            }
            /* cal_status_read takes capture away on these terms. */
            source_captures = (status.flags & RDCH_ST_F_CAPTURE_ABI) &&
                              (ctx->source[i].caps & RDCHCAP_CALIB);
            view_status(&status, (enum cal_source)i);
            if (status.flags & RDCH_ST_F_OVERFLOW) cf_devices_incomplete = 1;
        } else if (error && error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
            /* An endpoint that exists but cannot be read leaves a type unknown. */
            cf_devices_incomplete = 1;
        }
    }
    if (app.vxd || app.os.dwMajorVersion < 5) return;
    handle = cal_device_open(CAL_SERIAL, 0);
    if (handle == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
            cf_devices_incomplete = 1;
        return;
    }
    n = cal_status_read(&status, CAL_SERIAL, &handle);
    /* The reader serves one connection, and a row's fit check opens its own. */
    cal_device_close(CAL_SERIAL, handle);
    /* This read has already taken away what the reader cannot do. */
    source_captures = 1;
    if (!n) cf_devices_incomplete = 1;
    else view_status(&status, CAL_SERIAL);
}

/* The first device of source that a row of kind can be about, and in *count
 * how many there are. */
static int view_of(unsigned source, const struct rdch_st_row *row, unsigned *count)
{
    unsigned kind = row->kind;
    int pad = kind == RDCH_ST_KIND_PAD || kind == RDCH_ST_KIND_STICK, pass, at = -1;
    /* A mouse or pad of Windows is no screen. */
    int screen = kind == RDCH_ST_KIND_SCREEN || kind == RDCH_ST_KIND_PEN;
    unsigned i;
    *count = 0;
    for (pass = pad ? 0 : 1; pass < 2 && at < 0; ++pass)
        for (i = 0; i < viewing->devices; ++i) {
            const struct view_device *d = &viewing->device[i];
            if (d->source != source || d->keyboard || (!pass && !d->pointer) ||
                (screen && d->pointer) ||
                /* Another row's own entry is another device. */
                (d->from_row && (d->row_id != row->id || d->generation != row->generation)))
                continue;
            if (at < 0) at = (int)i;
            ++*count;
        }
    return at;
}

/* Each row finds its device, or adds one: the serial screen has none in
 * Windows' list. A row names no node of Windows, so it speaks of a device
 * only where it is that device's own: one it added, or the one pad of the
 * PS/2 port or the SMBus. What else it says goes to the Status part. */
static void view_join(void)
{
    static const char *const types[RDCH_ST_KIND_LAST + 1] = {
        NULL, "Touch pad", "Touch screen", "Pen", NULL, "TrackPoint"
    };
    unsigned i, j, count;
    for (i = 0; i < viewing->rows; ++i) {
        const struct rdch_st_row *row = &viewing->row[i].row;
        unsigned source = viewing->row[i].source;
        struct view_device *d = NULL;
        int say = 0, at, tied;
        if (row->state & RDCH_ST_S_FAULT_OR_REFUSED)
            say = CF_NOT_WORKING;
        else if ((row->state & RDCH_ST_S_PRESENT) && !(row->state & RDCH_ST_S_ENABLED) &&
                 (row->reason & (RDCH_ST_R_MANUAL_OFF | RDCH_ST_R_EXTERNAL_MOUSE)))
            say = VIEW_OFF;
        if (row->kind == RDCH_ST_KIND_REFUSAL) {
            viewing->row[i].say = say == CF_NOT_WORKING ? say : 0;
            continue;
        }
        at = view_of(source, row, &count);
        tied = count == 1 && (viewing->device[at].from_row ||
               ((source == CAL_PS2 || source == CAL_SMB) && viewing->device[at].pointer &&
                (row->kind == RDCH_ST_KIND_PAD || row->kind == RDCH_ST_KIND_STICK)));
        if (at < 0 && (row->state & RDCH_ST_S_PRESENT) &&
            (d = view_add(types[row->kind], "")) != NULL) {
            d->who = ours_words;
            d->source = source;
            d->from_row = 1;
            d->row_id = row->id;
            d->generation = row->generation;
            d->pointer = row->kind == RDCH_ST_KIND_PAD || row->kind == RDCH_ST_KIND_STICK;
            d->state = row->state & RDCH_ST_S_ENABLED ? CF_WORKING : CF_STATE_UNKNOWN;
            at = (int)viewing->devices - 1;
            tied = 1;
        }
        if (at >= 0 && tied && say) {
            d = &viewing->device[at];
            /* A problem Windows reports stays the word. */
            if (d->state <= CF_WORKING && d->state != CF_NOT_WORKING) d->state = say;
            say = 0;
        }
        viewing->row[i].say = say;
        /* A device that this could be about is not said to work. */
        for (j = 0; say && at >= 0 && j < viewing->devices; ++j) {
            d = &viewing->device[j];
            if (d->source == source && !d->keyboard && !d->from_row &&
                d->pointer == viewing->device[at].pointer && d->state == CF_WORKING)
                d->state = CF_STATE_UNKNOWN;
        }
        if (at >= 0 && cf_devices_row[row->kind] < 0) cf_devices_row[row->kind] = 2 * at;
    }
}

/* A line of the Status part, once. */
static void view_say(struct cf_output *o, unsigned *said, unsigned kind, unsigned what,
                     const char *type, const char *words)
{
    if (said[kind] & what) return;
    if (!said[0]) cf_text(o, "Status\r\n");
    said[0] = 1;
    said[kind] |= what;
    cf_text(o, type);
    cf_text(o, words);
    cf_text(o, "\r\n");
}

static void view_write(struct cf_output *o)
{
    static const char *const types[RDCH_ST_KIND_LAST + 1] = {
        NULL, "Touch pad", "Touch screen", "Pen", "A device", "TrackPoint"
    };
    unsigned i, j, same, at, said[RDCH_ST_KIND_LAST + 1];
    char text[VIEW_NAME + 64];
    for (i = 0; i < viewing->devices; ++i) {
        const struct view_device *d = &viewing->device[i];
        const char *state = d->state == CF_WORKING ? "working" :
                            d->state == CF_NOT_WORKING ? "not working" :
                            d->state == VIEW_OFF ? "switched off" : NULL;
        for (j = 0, same = 0, at = 0; j < viewing->devices; ++j)
            if (!lstrcmpiA(viewing->device[j].name, d->name)) {
                ++same;
                if (j <= i) at = same;
            }
        cf_text(o, d->name);
        if (same > 1) {
            wsprintfA(text, " (%u)", at);
            cf_text(o, text);
        }
        /* Two lines a device, with what is known of it on the second. */
        cf_text(o, "\r\n     ");
        if (d->state > 0) {
            wsprintfA(text, "not working (problem %u)", (unsigned)d->state);
            state = text;
        }
        if (d->who) cf_text(o, d->who);
        if (d->who && state) cf_text(o, ", ");
        if (state) cf_text(o, state);
        cf_text(o, "\r\n");
    }
    /* Only what the user can act on. */
    cf_zero(said, sizeof said);
    for (i = 0; i < viewing->rows; ++i) {
        unsigned kind = viewing->row[i].row.kind;
        if (viewing->row[i].say)
            view_say(o, said, kind, viewing->row[i].say == VIEW_OFF ? 2 : 1, types[kind],
                     kind == RDCH_ST_KIND_REFUSAL ? ": refused by the driver" :
                     viewing->row[i].say == VIEW_OFF ? ": switched off" : ": not working");
        if (viewing->row[i].calibrate)
            view_say(o, said, kind, 4, types[kind], ": needs calibration");
    }
}

/* The list as it is asked for: 1 when it is whole, 0 when a part could not be
 * read, -1 without memory. The caller drops viewing. */
static int view_collect(void)
{
    struct report_context *ctx = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *ctx);
    struct cf_output discard = { view_discard, NULL, 0 };
    unsigned i;
    int ok;
    cf_devices_incomplete = 1;
    cf_devices_capture = kinds_listed = 0;
    for (i = 0; i <= RDCH_ST_KIND_LAST; ++i) cf_devices_row[i] = -1;
    viewing = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *viewing);
    if (!ctx || !viewing) {
        if (ctx) GlobalFree(ctx);
        if (viewing) GlobalFree(viewing);
        viewing = NULL;
        return -1;
    }
    cf_device_seen = view_seen;
    ok = cf_windows_devices(&discard);
    cf_device_seen = NULL;
    view_vxd();
    open_sources(ctx);
    view_sources(ctx);
    close_sources(ctx);
    view_join();
    if (viewing->cut) ok = 0;
    GlobalFree(ctx);
    return ok;
}

int cf_view_devices(struct cf_output *o)
{
    int ok = view_collect();

    if (ok < 0) return 0;
    view_write(o);
    if (!ok) cf_text(o, "Some Windows device information could not be read.\r\n");
    GlobalFree(viewing);
    viewing = NULL;
    return ok;
}

int cf_view_list(void (*each)(void *, const struct cf_viewed *), void *context)
{
    struct cf_viewed v;
    int ok = view_collect();
    unsigned i;

    if (ok < 0) return 0;
    for (i = 0; i < viewing->devices; ++i) {
        const struct view_device *d = &viewing->device[i];

        v.name = d->name;
        v.who = d->source != NO_SOURCE ? CF_BY_RDC : !d->who ? CF_BY_UNKNOWN :
                !lstrcmpA(d->who, "Windows driver") ? CF_BY_WINDOWS :
                !lstrcmpA(d->who, "No driver") ? CF_BY_NONE : CF_BY_OTHER;
        v.state = d->state;
        v.off = d->state == VIEW_OFF;
        v.source = d->source;
        v.pointer = d->pointer;
        v.keyboard = d->keyboard;
        v.row = d->from_row ? d->row_id : 0;
        v.kind = 0;
        v.said = NULL;
        each(context, &v);
    }
    /* What a driver says that no line above tells. */
    v.name = NULL;
    v.who = CF_BY_RDC;
    v.state = CF_WORKING;
    v.off = v.pointer = v.keyboard = 0;
    for (i = 0; i < viewing->rows; ++i) {
        v.kind = viewing->row[i].row.kind;
        v.row = viewing->row[i].row.id;
        v.source = viewing->row[i].source;
        v.said = v.kind == RDCH_ST_KIND_REFUSAL && viewing->row[i].say ? "refused by the driver" :
                 viewing->row[i].say == VIEW_OFF ? "switched off" :
                 viewing->row[i].say ? "not working" : NULL;
        if (v.said) each(context, &v);
        v.said = "needs calibration";
        if (viewing->row[i].calibrate) each(context, &v);
    }
    GlobalFree(viewing);
    viewing = NULL;
    return ok;
}

static int device_key(const char *name)
{
    unsigned i;
    if (lstrlenA(name) < 7) return 0;
    for (i = 0; "Device"[i]; ++i)
        if (name[i] != "Device"[i] && name[i] != "device"[i]) return 0;
    for (; name[i]; ++i)
        if (name[i] < '0' || name[i] > '9') return 0;
    return 1;
}

static DWORD setting_string_limit(const char *name, DWORD limit)
{
    if (lstrcmpiA(name, "Options") == 0) return 1023;
    /* The per-user helper settings of record 0009, section 5. */
    if (lstrcmpiA(name, "BackKeys") == 0 || lstrcmpiA(name, "ForwardKeys") == 0 ||
        lstrcmpiA(name, "NoAutoScroll") == 0) return limit;
    return 0;
}

static int setting_type_accepted(DWORD type, DWORD string_limit, int vxd)
{
    if (string_limit) return type == REG_SZ;
    return type == REG_DWORD || (vxd && type == REG_BINARY);
}

static void setting_text(struct cf_output *o, const BYTE *bytes, DWORD len, int multi)
{
    DWORD end;

    while (len && *bytes && !o->failed) {
        for (end = 0; end < len && bytes[end]; ++end) {}
        cf_private_text(o, (const char *)bytes, end, &app.privacy);
        if (!multi || end + 1 >= len || !bytes[end + 1]) break;
        cf_text(o, " ");
        bytes += end + 1;
        len -= end + 1;
    }
}

static void stored_setting(struct cf_output *o, DWORD type, const BYTE *bytes, DWORD len)
{
    rdch_u32 number;
    DWORD i;

    if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ) {
        setting_text(o, bytes, len, type == REG_MULTI_SZ);
    } else if (type == REG_DWORD && cf_reg_number(type, bytes, len, &number)) {
        cf_number(o, number);
    } else {
        for (i = 0; i < len && !o->failed; ++i) {
            if (i) cf_text(o, " ");
            cf_hex(o, bytes[i], 2);
        }
    }
}

static int next_setting(HKEY key, int values, const char *prior, char *name,
                        DWORD *type, int *ok)
{
    char candidate[256];
    DWORD i, len, kind;
    LONG rc;
    name[0] = 0;
    for (i = 0;; ++i) {
        len = sizeof candidate;
        rc = values ? RegEnumValueA(key, i, candidate, &len, NULL, &kind, NULL, NULL) :
                      RegEnumKeyExA(key, i, candidate, &len, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) {
            *ok = 0;
            if (rc == ERROR_MORE_DATA) continue;
            break;
        }
        if ((!values && !device_key(candidate)) || lstrcmpiA(candidate, prior) <= 0 ||
            (name[0] && lstrcmpiA(candidate, name) >= 0)) continue;
        lstrcpyA(name, candidate);
        if (values) *type = kind;
    }
    return name[0] != 0;
}

static const char *image_suffix(const char *path, const char *prefix);

static int settings_values(struct cf_output *o, HKEY key, unsigned *shown, int vxd)
{
    char name[256], prior[256] = "";
    BYTE *bytes = GlobalAlloc(GMEM_FIXED, 4096);
    DWORD n, len, type, string_limit;
    rdch_u32 number;
    LONG rc;
    int stored, ok = 1;
    if (!bytes) return 0;
    while (!o->failed && next_setting(key, 1, prior, name, &type, &ok)) {
        /* Inspect sorted names before requesting their data. */
        lstrcpyA(prior, name);
        n = lstrlenA(name);
        /* A pointing stick setting that nobody set holds all ones. */
        len = 4;
        if (image_suffix(name, "Stick") && lstrcmpiA(name, "StickMiddleScroll") &&
            setting_type_accepted(type, 0, vxd) &&
            RegQueryValueExA(key, name, NULL, &type, bytes, &len) == ERROR_SUCCESS &&
            cf_reg_number(type, bytes, len, &number) && number == 0xffffffffUL) continue;
        if (!cf_setting_value_name(o, name, n, &app.privacy)) continue;
        ++*shown;
        /* The 9x INFs seed SerialTouch, which RDCHID does not read yet. */
        stored = vxd && lstrcmpiA(name, "SerialTouch") == 0;
        /* RDCHID's hid_read_own_options and vxd_touch_config accept four
           binary bytes as well as DWORDs. NT service settings use DWORDs. */
        string_limit = setting_string_limit(name, 4096);
        len = stored ? 4096 : (string_limit ? string_limit : 4);
        rc = stored || setting_type_accepted(type, string_limit, vxd)
            ? RegQueryValueExA(key, name, NULL, &type, bytes, &len) : ERROR_INVALID_DATA;
        if (stored) {
            if (rc == ERROR_SUCCESS) stored_setting(o, type, bytes, len);
            else {
                cf_text(o, "<unreadable>");
                ok = 0;
            }
        } else if (rc != ERROR_SUCCESS || !setting_type_accepted(type, string_limit, vxd) ||
                   (string_limit ? len > string_limit : !cf_reg_number(type, bytes, len, &number))) {
            cf_text(o, rc == ERROR_SUCCESS || rc == ERROR_INVALID_DATA || rc == ERROR_MORE_DATA
                       ? "<unsupported value type>" : "<unreadable>");
            ok = 0;
        } else if (string_limit) {
            setting_text(o, bytes, len, 0);
        } else {
            cf_number(o, number);
        }
        cf_text(o, "\r\n");
    }
    GlobalFree(bytes);
    return ok && !o->failed;
}

static int settings_key(struct cf_output *o, HKEY key, const char *name, unsigned *shown, int vxd)
{
    char child[256], prior[256] = "";
    HKEY device;
    int ok;
    cf_text(o, name);
    cf_text(o, "\r\n");
    ok = settings_values(o, key, shown, vxd);
    while (!o->failed && next_setting(key, 0, prior, child, NULL, &ok)) {
        lstrcpyA(prior, child);
        if (RegOpenKeyExA(key, child, 0, KEY_READ, &device) != ERROR_SUCCESS) {
            ok = 0;
            continue;
        }
        cf_text(o, child);
        cf_text(o, "\r\n");
        if (!settings_values(o, device, shown, vxd)) ok = 0;
        RegCloseKey(device);
    }
    return ok;
}

int cf_read_settings(struct cf_output *o)
{
    HKEY key;
    LONG rc;
    unsigned i, shown = 0;
    int ok = 1, machine_unavailable = 0;
    if (app.vxd) {
        rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_MACHINE_KEY, 0, KEY_READ, &key);
        if (rc == ERROR_SUCCESS) {
            if (!settings_key(o, key, "HKLM\\" CF_MACHINE_KEY, &shown, 1)) ok = 0;
            RegCloseKey(key);
        } else {
            cf_text(o, "Machine settings could not be read.\r\n");
            machine_unavailable = 1;
            ok = 0;
        }
    } else {
        for (i = 0; cf_services[i]; ++i) {
            rc = cf_service_key(cf_services[i], "Parameters", &key);
            if (rc == ERROR_SUCCESS) {
                if (!settings_key(o, key, cf_services[i], &shown, 0)) ok = 0;
                RegCloseKey(key);
            } else if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) {
                ok = 0;
            }
        }
    }
    rc = RegOpenKeyExA(HKEY_CURRENT_USER, CF_MACHINE_KEY, 0, KEY_READ, &key);
    if (rc == ERROR_SUCCESS) {
        if (!settings_key(o, key, "HKCU\\" CF_MACHINE_KEY, &shown, 0)) ok = 0;
        RegCloseKey(key);
    } else if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) {
        ok = 0;
    }
    if (!ok && !machine_unavailable)
        cf_text(o, "Settings could not be read.\r\n");
    else if (ok && !shown)
        cf_text(o, "No settings found.\r\n");
    return ok;
}

typedef UINT (WINAPI *firmware_fn)(DWORD, DWORD, PVOID, DWORD);

static unsigned smbios_find(const BYTE *buf, unsigned size, unsigned start)
{
    unsigned end;
    for (end = start; end + 1 < size; ++end)
        if (!buf[end] && !buf[end + 1]) return end;
    return size;
}

static int smbios_string(struct cf_output *o, const char *name, const BYTE *buf,
                          unsigned start, unsigned end, unsigned index, int version)
{
    unsigned at, count = 1;
    if (!index) return 0;
    for (at = start; at <= end; ++at) {
        if (!buf[at]) {
            if (count == index)
                return fixed_text(o, name, (const char *)buf + start, at - start, version);
            start = at + 1;
            ++count;
        }
    }
    return 0;
}

struct system_fields {
    int maker, model, bios;
    int broken; /* the SMBIOS structure chain ends wrongly */
};

/* *failed is set when a table Windows has could not be read. */
static void smbios(struct cf_output *o, struct system_fields *fields, int *failed)
{
    firmware_fn read = (firmware_fn)GetProcAddress(GetModuleHandleA("KERNEL32.DLL"),
                                                   "GetSystemFirmwareTable");
    DWORD provider = 0x52534d42UL; /* RSMB */
    BYTE *buf;
    unsigned n, size, pos, len, end;

    /* A size of nothing is a machine without the table. */
    if (!read || !(n = read(provider, 0, NULL, 0))) return;
    if (n < 8 || n > 1024 * 1024UL) {
        *failed = 1;
        return;
    }
    buf = GlobalAlloc(GMEM_FIXED, n);
    if (!buf) {
        *failed = 1;
        return;
    }
    if (read(provider, 0, buf, n) != n) *failed = 1;
    else {
        size = rdch_get32(buf + 4);
        if (size > n - 8) *failed = 1;
        else {
            size += 8;
            for (pos = 8; pos + 4 <= size; pos = end + 2) {
                len = buf[pos + 1];
                if (len < 4 || len > size - pos) {
                    fields->broken = 1;
                    break;
                }
                if (buf[pos] == 127) break;
                end = smbios_find(buf, size, pos + len);
                if (end == size) {
                    fields->broken = 1;
                    break;
                }
                if (len < 6) continue;
                if (buf[pos] == 0 && !fields->bios) {
                    fields->bios = smbios_string(o, "BIOS version: ", buf, pos + len, end,
                                                 buf[pos + 5], 1);
                } else if (buf[pos] == 1) {
                    if (!fields->maker)
                        fields->maker = smbios_string(o, "Computer maker: ", buf, pos + len, end,
                                                      buf[pos + 4], 0);
                    if (!fields->model)
                        fields->model = smbios_string(o, "Computer model: ", buf, pos + len, end,
                                                      buf[pos + 5], 0);
                }
            }
            /* Fewer bytes than a structure header are left. */
            if (pos < size && size - pos < 4) fields->broken = 1;
        }
    }
    GlobalFree(buf);
}

/* *failed is set by a read that failed for another reason than the value not
 * being there. */
static int registry_system_text(struct cf_output *o, HKEY key, const char *name,
                                const char *label, int version, int *failed)
{
    char data[256];
    LONG rc = cf_reg_text_result(key, name, data, sizeof(data));
    if (rc != ERROR_SUCCESS) {
        if (rc != ERROR_FILE_NOT_FOUND) *failed = 1;
        return 0;
    }
    return fixed_text(o, label, data, sizeof(data), version);
}

static int source_log_level(const struct report_source *src, DWORD *level)
{
    BYTE header[RDCH_LG_SIZE];
    DWORD got;
    if (!(src->caps & RDCHCAP_GET_LOG) ||
        !source_call(src, RDCHCTL_GET_LOG, NULL, header, sizeof header, &got) ||
        got != sizeof header || rdch_get32(header + RDCH_LG_MAGIC) != RDCH_LG_MAGIC_RHLG ||
        rdch_get32(header + RDCH_LG_VERSION) != RDCH_DIAG_VERSION ||
        rdch_get32(header + RDCH_LG_BYTES) < got ||
        rdch_get32(header + RDCH_LG_BYTES) > CF_LOG_MAX ||
        rdch_get32(header + RDCH_LG_DRIVER) != src->driver)
        return 0;
    *level = rdch_get32(header + RDCH_LG_LEVEL);
    return *level <= RDCH_LEVEL_MAX;
}

static void level_unavailable(struct cf_output *o, const char *driver)
{
    cf_text(o, driver);
    cf_text(o, " log level: <unreadable>\r\n");
}

static int service_log_level(struct cf_output *o, const char *service, const char *label)
{
    HKEY key;
    BYTE bytes[4];
    DWORD type, size = sizeof bytes;
    LONG rc = cf_service_key(service, "Parameters", &key);
    if (rc == ERROR_SUCCESS) {
        rc = RegQueryValueExA(key, "DebugLevel", NULL, &type, bytes, &size);
        RegCloseKey(key);
        if (rc == ERROR_SUCCESS && type == REG_DWORD && size == sizeof bytes) {
            configured_level_line(o, label, rdch_get32(bytes));
            return 1;
        }
    }
    if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) {
        level_unavailable(o, label);
        return -1;
    }
    return 0;
}

static int system_log_levels(struct cf_output *o, struct report_context *ctx)
{
    unsigned i, j;
    int ok = 1;
    DWORD level;
    open_sources(ctx);
    for (i = 0; i < CF_SOURCE_COUNT; ++i) {
        const struct report_source *src = &ctx->source[i];
        const char *name = cf_driver(src->driver);
        int configured;
        if (i == 0 && !app.vxd) continue;
        if (app.vxd && i != 0 && src->driver != RDCH_DRV_TOUCH) continue;
        if (source_log_level(src, &level)) {
            level_line(o, name, level);
            log_warning(o, level, ctx->mode);
            continue;
        }
        if (i == 0) {
            HKEY key;
            configured = 0;
            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_MACHINE_KEY, 0, KEY_READ, &key) == ERROR_SUCCESS) {
                configured = cf_dword(key, "DebugLevel", &level) == ERROR_SUCCESS &&
                             level <= RDCH_LEVEL_MAX;
                RegCloseKey(key);
            }
            if (configured) configured_level_line(o, name, level);
        } else configured = service_log_level(o, control_sources[i].path + 4, name);
        if (configured < 0) ok = 0;
        if (!configured && (i == 0 || src->handle != INVALID_HANDLE_VALUE ||
                            src->error == ERROR_ACCESS_DENIED)) {
            level_unavailable(o, name);
            ok = 0;
        }
    }
    if (!app.vxd) for (i = 0; cf_services[i]; ++i) {
        for (j = 1; j < CF_SOURCE_COUNT; ++j)
            if (!lstrcmpiA(cf_services[i], control_sources[j].path + 4)) break;
        if (j == CF_SOURCE_COUNT && service_log_level(o, cf_services[i], cf_services[i]) < 0)
            ok = 0;
    }
    return ok;
}

/* Windows 8.1 and later name 6.2 to a program without their entry in its
 * manifest; RtlGetVersion names the running one. */
static void real_version(OSVERSIONINFOW *version)
{
    typedef LONG (WINAPI *version_query)(OSVERSIONINFOW *);
    version_query query;
    OSVERSIONINFOW wide = {0};

    version->dwMajorVersion = app.os.dwMajorVersion;
    version->dwMinorVersion = app.os.dwMinorVersion;
    version->dwBuildNumber = app.os.dwBuildNumber;
    if (app.vxd || app.os.dwMajorVersion * 256 + app.os.dwMinorVersion < 0x602)
        return;
    query = (version_query)GetProcAddress(GetModuleHandleA("NTDLL.DLL"), "RtlGetVersion");
    wide.dwOSVersionInfoSize = sizeof(wide);
    if (query && query(&wide) == 0)
        *version = wide;
}

static int system_part(struct cf_output *o, struct report_context *ctx)
{
    struct system_fields fields = {0};
    SYSTEM_INFO si;
    SYSTEMTIME time;
    HKEY key;
    system_info_fn native = (system_info_fn)GetProcAddress(GetModuleHandleA("KERNEL32.DLL"),
                                                          "GetNativeSystemInfo");
    int ok, failed = 0;
    LONG rc = ERROR_SUCCESS;
    OSVERSIONINFOW version;
    real_version(&version);
    cf_text(o, "RDCHCF32 1.0\r\nWindows ");
    cf_number(o, version.dwMajorVersion);
    cf_text(o, ".");
    cf_number(o, version.dwMinorVersion);
    cf_text(o, ", build ");
    cf_number(o, app.vxd ? LOWORD(version.dwBuildNumber) : version.dwBuildNumber);
    if (app.os.szCSDVersion[0]) {
        cf_text(o, " ");
        cf_text(o, app.os.szCSDVersion);
    }
    cf_text(o, "\r\n");
    if (native) native(&si);
    else GetSystemInfo(&si);
    value(o, "Processor architecture: ", si.wProcessorArchitecture);
    smbios(o, &fields, &failed);
    if ((!fields.maker || !fields.model || !fields.bios) &&
        (rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS",
                            0, KEY_READ, &key)) == ERROR_SUCCESS) {
        if (!fields.maker)
            fields.maker = registry_system_text(o, key, "SystemManufacturer",
                                               "Windows BIOS inventory, computer maker: ", 0, &failed);
        if (!fields.model)
            fields.model = registry_system_text(o, key, "SystemProductName",
                                               "Windows BIOS inventory, computer model: ", 0, &failed);
        if (!fields.bios)
            fields.bios = registry_system_text(o, key, "BIOSVersion",
                                              "Windows BIOS inventory, BIOS version: ", 1, &failed);
        RegCloseKey(key);
    }
    if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND) failed = 1;
    rc = ERROR_SUCCESS;
    if (!fields.bios && (rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System",
                                            0, KEY_READ, &key)) == ERROR_SUCCESS) {
        fields.bios = registry_system_text(o, key, "SystemBiosVersion",
                                          "Windows BIOS inventory, BIOS version: ", 1, &failed);
        RegCloseKey(key);
    }
    ok = fields.maker && fields.model && fields.bios;
    if (!ok) cf_text(o, "SMBIOS maker, model or BIOS version could not be read.\r\n");
    if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND) failed = 1;
    /* A value that neither the machine nor this Windows has is not a failed
     * read. A refused one counts although another key stands in for it. A
     * broken table counts when it leaves a value missing. */
    ok = !failed && (ok || !fields.broken);
    GetLocalTime(&time);
    cf_text(o, "Local time: ");
    cf_number(o, time.wYear);
    cf_text(o, "-");
    cf_number(o, time.wMonth);
    cf_text(o, "-");
    cf_number(o, time.wDay);
    cf_text(o, " ");
    cf_number(o, time.wHour);
    cf_text(o, ":");
    cf_number(o, time.wMinute);
    cf_text(o, ":");
    cf_number(o, time.wSecond);
    cf_text(o, "\r\n");
    value(o, "Minutes since Windows started: ", GetTickCount() / 60000UL);
    cf_text(o, "Made by: ");
    cf_text(o, ctx->origin);
    cf_text(o, "\r\n");
    if (!system_log_levels(o, ctx)) ok = 0;
    return ok;
}

static void image_version_text(struct cf_output *o, rdch_u32 ms, rdch_u32 ls)
{
    cf_text(o, "File version: ");
    cf_number(o, HIWORD(ms));
    cf_text(o, ".");
    cf_number(o, LOWORD(ms));
    cf_text(o, ".");
    cf_number(o, HIWORD(ls));
    cf_text(o, ".");
    cf_number(o, LOWORD(ls));
    cf_text(o, "\r\n");
}

static int image_build_id(const BYTE *build, unsigned stride, rdch_u32 *id)
{
    unsigned i, ch;
    *id = 0;
    for (i = 0; i < 8; ++i) {
        ch = build[i * stride];
        if (stride == 2 && build[i * stride + 1]) return 0;
        if (ch >= 'a' && ch <= 'f') ch -= 'a' - 'A';
        if (ch >= '0' && ch <= '9') ch -= '0';
        else if (ch >= 'A' && ch <= 'F') ch -= 'A' - 10;
        else return 0;
        *id = (*id << 4) | ch;
    }
    return !build[8 * stride] && (stride == 1 || !build[17]);
}

static void image_build_text(struct cf_output *o, rdch_u32 id, const struct report_source *src)
{
    struct rdch_snapshot_block running;
    rdch_u32 current;
    word(o, "File build: ", id);
    if (!src) return;
    running = snapshot_block(src->scope, src->scope_size, RDCH_SN_DRIVER);
    if (!running.data || rdch_get32(running.data + RDCH_SN_DRV_CODE) != src->driver) return;
    current = rdch_get32(running.data + RDCH_SN_DRV_BUILD);
    if (current == id) return;
    cf_text(o, "The running driver is build ");
    cf_hex(o, current, 8);
    cf_text(o, "; the file is build ");
    cf_hex(o, id, 8);
    cf_text(o, ". Restart to use the file.\r\n");
}

static const char *image_suffix(const char *path, const char *prefix)
{
    char c;

    while (*prefix) {
        c = *path++;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c == '/') c = '\\';
        {
            char q = *prefix++;
            if (q >= 'A' && q <= 'Z') q += 'a' - 'A';
            if (q == '/') q = '\\';
            if (c != q) return NULL;
        }
    }
    return path;
}

static int image_absolute(const char *path)
{
    return ((path[0] >= 'a' && path[0] <= 'z') || (path[0] >= 'A' && path[0] <= 'Z')) &&
           path[1] == ':' && (path[2] == '\\' || path[2] == '/');
}

typedef DWORD (WINAPI *expand_image_fn)(LPCSTR, LPSTR, DWORD);
typedef UINT (WINAPI *image_drive_type_fn)(LPCSTR);

static int public_image_basename(const char *base)
{
    static const char *const names[] = {
        "RDCHID.VXD", "RDCHIDI.SYS", "RDCTOUCH.SYS", "RDCTSER.SYS",
        "RDCPS2.SYS", "RDCSMB.SYS", "RDCHIDC.SYS", "PLATPS2.SYS", "PLATSMB.SYS",
        "PLATHIDI.SYS", "PLATI2C.SYS", "PLAT.VXD"
    };
    unsigned i;
    for (i = 0; i < sizeof names / sizeof names[0]; ++i)
        if (!lstrcmpiA(base, names[i])) return 1;
    return 0;
}

static int image_filename(const char *path, DWORD type, char *file)
{
    HMODULE kernel = GetModuleHandleA("KERNEL32.DLL");
    image_drive_type_fn drive_type;
    char expanded[CF_PATH], drive[4];
    const char *relative;
    const char *p, *next, *segment;
    DWORD n;
    if (type == REG_EXPAND_SZ) {
        expand_image_fn expand = (expand_image_fn)GetProcAddress(
            kernel, "ExpandEnvironmentStringsA");
        if (!expand || !(n = expand(path, expanded, sizeof expanded)) || n > sizeof expanded)
            return 0;
        path = expanded;
    }
    relative = image_suffix(path, "\\systemroot\\");
    if (!relative && type == REG_SZ) relative = image_suffix(path, "%systemroot%\\");
    if (relative) {
        if (!*relative || !app.windows[0] || !cf_join(file, app.windows, relative)) return 0;
    } else {
        relative = image_suffix(path, "\\??\\");
        if (relative) {
            if (!image_absolute(relative)) return 0;
            path = relative;
        }
        if (image_absolute(path)) lstrcpyA(file, path);
        else if (*path == '\\' || *path == '/' || !app.windows[0] ||
                 !cf_join(file, app.windows, path)) return 0;
    }
    if (!image_absolute(file)) return 0;
    segment = file + 3;
    for (p = segment; ; p = next) {
        next = cf_path_next(p);
        if (!*p || *p == '/' || *p == '\\') {
            if (p == segment || p[-1] == '.' || p[-1] == ' ') return 0;
            if (!*p) break;
            segment = next;
        } else if ((unsigned char)*p < 32 || *p == '%' || *p == ':' || *p == '?' ||
                   *p == '*' || *p == '<' || *p == '>' || *p == '|' || *p == '"') return 0;
    }
    drive[0] = file[0];
    drive[1] = ':';
    drive[2] = '\\';
    drive[3] = 0;
    drive_type = (image_drive_type_fn)GetProcAddress(kernel, "GetDriveTypeA");
    n = drive_type ? drive_type(drive) : DRIVE_UNKNOWN;
    return n == DRIVE_FIXED || n == DRIVE_REMOVABLE || n == DRIVE_CDROM || n == DRIVE_RAMDISK;
}

static char *image_path_text(char *path)
{
    const char *end, *last, *next, *p;

    while (*path == ' ' || *path == '\t') ++path;
    end = last = path;
    for (p = path; *p; p = next) {
        next = cf_path_next(p);
        if (*p == ' ' || *p == '\t') continue;
        last = p;
        end = next;
    }
    if (last > path && *path == '"' && *last == '"') {
        ++path;
        end = last;
    }
    if (end == path) return NULL;
    *(char *)end = 0;

    /* An image is a filename. Reject command text after quotes and
       alternate data streams before extracting the basename. */
    p = image_suffix(path, "\\??\\");
    if (!p) p = path;
    if (image_absolute(p)) p += 2;
    for (; *p; p = cf_path_next(p)) {
        if ((unsigned char)*p < 32 || *p == '"' || *p == ':' || *p == '?' ||
            *p == '*' || *p == '<' || *p == '>' || *p == '|') return NULL;
    }
    return path;
}

typedef HANDLE (WINAPI *current_process_fn)(void);
typedef BOOL (WINAPI *wow_process_fn)(HANDLE, PBOOL);
typedef BOOL (WINAPI *wow_disable_fn)(PVOID *);
typedef BOOL (WINAPI *wow_revert_fn)(PVOID);

static HANDLE open_image(const char *file, int *native)
{
    HMODULE kernel = GetModuleHandleA("KERNEL32.DLL");
    wow_process_fn probe = (wow_process_fn)GetProcAddress(kernel, "IsWow64Process");
    wow_disable_fn disable;
    wow_revert_fn revert;
    current_process_fn current;
    BOOL wow = FALSE;
    PVOID previous;
    HANDLE handle;
    *native = 0;
    if (probe) {
        current = (current_process_fn)GetProcAddress(kernel, "GetCurrentProcess");
        if (!current || !probe(current(), &wow)) return INVALID_HANDLE_VALUE;
    }
    if (!wow) return CreateFileA(file, GENERIC_READ, FILE_SHARE_READ,
                                 NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    *native = 1;
    disable = (wow_disable_fn)GetProcAddress(kernel, "Wow64DisableWow64FsRedirection");
    revert = (wow_revert_fn)GetProcAddress(kernel, "Wow64RevertWow64FsRedirection");
    if (disable && revert && disable(&previous)) {
        handle = CreateFileA(file, GENERIC_READ, FILE_SHARE_READ,
                             NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (revert(previous)) return handle;
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        *native = -1;
    }
    return INVALID_HANDLE_VALUE;
}

struct image_metadata {
    rdch_u32 ms, ls, build;
    int valid, has_build;
};

static int image_read(HANDLE file, DWORD offset, BYTE *bytes, DWORD size)
{
    LONG high = 0;
    DWORD got;
    return offset <= 0x7fffffffUL && size <= 0x7fffffffUL - offset &&
           SetFilePointer(file, (LONG)offset, &high, FILE_BEGIN) == offset && !high &&
           ReadFile(file, bytes, size, &got, NULL) && got == size;
}

static DWORD image_rva(HANDLE file, DWORD sections, unsigned count, DWORD rva, DWORD size)
{
    BYTE section[40];
    DWORD start, span, off, delta;
    unsigned i;
    for (i = 0; i < count; ++i) {
        if (!image_read(file, sections + 40UL * i, section, sizeof section)) return 0;
        start = rdch_get32(section + 12);
        span = rdch_get32(section + 16);
        off = rdch_get32(section + 20);
        if (rva < start || rva - start >= span) continue;
        delta = rva - start;
        if (size <= span - delta && off && delta <= 0x7fffffffUL &&
            off <= 0x7fffffffUL - delta) return off + delta;
    }
    return 0;
}

static int resource_read(HANDLE file, DWORD root, DWORD length, DWORD offset,
                         BYTE *bytes, unsigned size)
{
    return offset <= length && size <= length - offset && offset <= 0x7fffffffUL &&
           root <= 0x7fffffffUL - offset && image_read(file, root + offset, bytes, size);
}

static DWORD version_resource(HANDLE file, DWORD root, DWORD length, DWORD *bytes)
{
    BYTE dir[16], entry[8];
    DWORD off = 0, next = 0, at;
    unsigned depth, i, named, ids;
    /* PE resource directories have type, name and language levels. */
    for (depth = 0; depth < 3; ++depth) {
        if (!resource_read(file, root, length, off, dir, sizeof dir)) return 0;
        named = rdch_get16(dir + 12);
        ids = rdch_get16(dir + 14);
        if (!ids || named + (DWORD)ids > (length - off - sizeof dir) / sizeof entry) return 0;
        at = off + sizeof dir + named * (DWORD)sizeof entry;
        for (i = 0; i < ids; ++i, at += sizeof entry) {
            if (!resource_read(file, root, length, at, entry, sizeof entry)) return 0;
            if (depth == 2 || rdch_get32(entry) == (depth == 0 ? 16UL : 1UL)) {
                next = rdch_get32(entry + 4);
                break;
            }
        }
        if (i == ids || !!(next & 0x80000000UL) != (depth < 2)) return 0;
        off = next & 0x7fffffffUL;
    }
    if (!resource_read(file, root, length, off, dir, sizeof dir)) return 0;
    *bytes = rdch_get32(dir + 4);
    return rdch_get32(dir);
}

struct version_node {
    unsigned end, value, length, children;
};

static int version_node(const BYTE *p, unsigned at, unsigned end, unsigned stride,
                        struct version_node *node)
{
    unsigned i, size, length, type = 0;
    if (end - at < (stride == 2 ? 8U : 5U)) return 0;
    size = rdch_get16(p + at);
    length = rdch_get16(p + at + 2);
    if (stride == 2) type = rdch_get16(p + at + 4);
    if (size < (stride == 2 ? 8U : 5U) || size > end - at || type > 1) return 0;
    end = at + size;
    for (i = at + 2 * stride + 2; i + stride <= end; i += stride) {
        if (!(stride == 2 ? rdch_get16(p + i) : p[i])) break;
    }
    if (i + stride > end) return 0;
    i = (i + stride + 3) & ~3U;
    if (type) length *= 2;
    if (i > end || length > end - i) return 0;
    node->end = end;
    node->value = i;
    node->length = length;
    node->children = (i + length + 3) & ~3U;
    return 1;
}

static int version_key(const BYTE *p, unsigned end, unsigned stride, const char *key)
{
    unsigned i;
    for (i = 2 * stride + 2; i + stride <= end; i += stride, ++key) {
        if ((stride == 2 ? rdch_get16(p + i) : p[i]) != (unsigned char)*key) return 0;
        if (!*key) return 1;
    }
    return 0;
}

static void image_version_data(const BYTE *p, unsigned size, unsigned stride, struct image_metadata *meta)
{
    struct version_node root, strings, table, field;
    unsigned i, j, k;
    if (!version_node(p, 0, size, stride, &root) || !version_key(p, root.end, stride, "VS_VERSION_INFO") ||
        root.length < sizeof(VS_FIXEDFILEINFO) || rdch_get32(p + root.value) != 0xfeef04bdUL)
        return;
    meta->ms = rdch_get32(p + root.value + 8);
    meta->ls = rdch_get32(p + root.value + 12);
    meta->valid = 1;
    for (i = root.children; i < root.end && version_node(p, i, root.end, stride, &strings);
         i = (strings.end + 3) & ~3U) {
        if (!version_key(p + i, strings.end - i, stride, "StringFileInfo")) continue;
        for (j = strings.children; j < strings.end && version_node(p, j, strings.end, stride, &table);
             j = (table.end + 3) & ~3U)
            for (k = table.children; k < table.end && version_node(p, k, table.end, stride, &field);
                 k = (field.end + 3) & ~3U)
                /* The VxD's ANSI resource names it BuildID and counts its
                 * second terminator. */
                if (((field.length == 9 * stride && version_key(p + k, field.end - k, stride, "Build")) ||
                     (stride == 1 && field.length >= 9 &&
                      version_key(p + k, field.end - k, stride, "BuildID"))) &&
                    image_build_id(p + field.value, stride, &meta->build)) {
                    meta->has_build = 1;
                    return;
                }
    }
}

static void read_image_version(HANDLE file, DWORD off, DWORD bytes, unsigned stride,
                               struct image_metadata *meta)
{
    BYTE *data = GlobalAlloc(GMEM_FIXED, bytes);
    if (!data) return;
    if (image_read(file, off, data, bytes)) image_version_data(data, bytes, stride, meta);
    GlobalFree(data);
}

static void vxd_version(HANDLE file, DWORD header, struct image_metadata *meta)
{
    BYTE resource[12], span[8];
    DWORD off, length, bytes;
    const DWORD field = offsetof(IMAGE_VXD_HEADER, e32_winresoff);

    /* IMAGE_VXD_HEADER names the file extent of the ANSI Windows resources. */
    if (header > 0x7fffffffUL - field ||
        !image_read(file, header + field, span, sizeof span)) return;
    off = rdch_get32(span);
    length = rdch_get32(span + 4);
    while (off && length >= sizeof resource) {
        if (!image_read(file, off, resource, sizeof resource)) return;
        if (resource[0] != 0xff || resource[3] != 0xff) return;
        bytes = rdch_get32(resource + 8);
        if (bytes > length - sizeof resource) return;
        off += sizeof resource;
        if (rdch_get16(resource + 1) == 16 && rdch_get16(resource + 4) == 1) {
            if (bytes && bytes <= 65535) read_image_version(file, off, bytes, 1, meta);
            return;
        }
        if (bytes > 0x7fffffffUL - off) return;
        off += bytes;
        length -= sizeof resource + bytes;
    }
}

static void pe_version(HANDLE file, struct image_metadata *meta)
{
    BYTE header[64], pe[24], optional[136];
    DWORD off, sections, root, length, rva, bytes;
    unsigned count, opt, dir;
    if (!image_read(file, 0, header, sizeof header) || rdch_get16(header) != 0x5a4d) return;
    off = rdch_get32(header + 60);
    if (!image_read(file, off, pe, sizeof pe)) return;
    if (rdch_get16(pe) == IMAGE_VXD_SIGNATURE) {
        vxd_version(file, off, meta);
        return;
    }
    if (rdch_get32(pe) != 0x4550UL) return;
    count = rdch_get16(pe + 6);
    opt = rdch_get16(pe + 20);
    if (!count || count > 96 || opt < 120 ||
        !image_read(file, off + sizeof pe, optional, opt < sizeof optional ? opt : sizeof optional)) return;
    dir = rdch_get16(optional) == 0x20b ? 112 : rdch_get16(optional) == 0x10b ? 96 : 0;
    if (!dir || opt < dir + 24 || rdch_get32(optional + dir - 4) < 3) return;
    sections = off + sizeof pe + opt;
    rva = rdch_get32(optional + dir + 16);
    length = rdch_get32(optional + dir + 20);
    if (!rva || !length || !(root = image_rva(file, sections, count, rva, length))) return;
    rva = version_resource(file, root, length, &bytes);
    if (!rva || !bytes || bytes > 65535 ||
        !(off = image_rva(file, sections, count, rva, bytes))) return;
    read_image_version(file, off, bytes, 2, meta);
}

static int image_hash(struct cf_output *o, HANDLE h)
{
    struct rdch_sha256 sha;
    BYTE *bytes = NULL, digest[32];
    DWORD n, low = 0, high = 0;
    unsigned i;
    int ok = 0;
    if (h != INVALID_HANDLE_VALUE) bytes = GlobalAlloc(GMEM_FIXED, 4096);
    if (bytes) {
        rdch_sha256_init(&sha);
        while (ReadFile(h, bytes, 4096, &n, NULL) && n <= 4096) {
            if (!n) {
                ok = 1;
                break;
            }
            if (low + n < low) ++high;
            low += n;
            rdch_sha256_update(&sha, bytes, n);
        }
    }
    if (bytes) GlobalFree(bytes);
    if (!ok) {
        cf_text(o, "SHA-256: <unreadable>\r\n");
        return 0;
    }
    cf_text(o, "Size: ");
    if (high) {
        cf_text(o, "0x");
        cf_hex(o, high, 8);
        cf_hex(o, low, 8);
    } else cf_number(o, low);
    cf_text(o, " bytes\r\nSHA-256: ");
    rdch_sha256_final(&sha, digest);
    for (i = 0; i < sizeof digest; ++i) cf_hex(o, digest[i], 2);
    cf_text(o, "\r\n");
    return 1;
}

static int report_image(struct cf_output *o, const char *file,
                        const struct report_source *src, int hash, int expect_build)
{
    struct image_metadata meta = {0};
    int native = 0, ok = 1;
    HANDLE h = file ? open_image(file, &native) : INVALID_HANDLE_VALUE;
    if (native < 0) return -1;
    if (hash) ok = image_hash(o, h);
    if (h != INVALID_HANDLE_VALUE) {
        pe_version(h, &meta);
        CloseHandle(h);
    }
    if (meta.valid) image_version_text(o, meta.ms, meta.ls);
    else cf_text(o, "File version: <unreadable>\r\n");
    if (meta.has_build) image_build_text(o, meta.build, src);
    else if (expect_build) cf_text(o, "File build: <unreadable>\r\n");
    return ok && meta.valid && (!expect_build || meta.has_build);
}

static int default_image(char *file, const char *name)
{
    if (app.windows[0])
        return cf_join(file, app.windows, "System32\\drivers") && cf_join(file, file, name);
    return app.system[0] && cf_join(file, app.system, "drivers") && cf_join(file, file, name);
}

static int driver_service_image(struct cf_output *o, const char *service, SC_HANDLE manager,
                                int hash, const struct report_source *src)
{
    HKEY key;
    LONG rc = cf_service_key(service, NULL, &key);
    DWORD start, state, type, len;
    char image[CF_PATH], file[CF_PATH];
    const char *path;
    const char *base = NULL;
    int start_ok = 0, version = 0, ok, metadata;
    if ((rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) && !(src && src->caps))
        return 1;
    if (src && src->caps && (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND)) {
        lstrcpyA(image, service);
        lstrcatA(image, ".sys");
        base = image;
        version = default_image(file, base);
    }
    if (rc == ERROR_SUCCESS) {
        start_ok = cf_dword(key, "Start", &start) == ERROR_SUCCESS;
        len = sizeof(image) - 1;
        rc = RegQueryValueExA(key, "ImagePath", NULL, &type, (BYTE *)image, &len);
        RegCloseKey(key);
        if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) {
            lstrcpyA(image, service);
            lstrcatA(image, ".sys");
            base = image;
            version = default_image(file, base);
        } else if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
            DWORD i = 0;
            if (len <= sizeof image - 1) while (i < len && image[i]) ++i;
            path = NULL;
            if (len && i == len - 1) path = image_path_text(image);
            if (path) {
                version = image_filename(path, type, file);
                if (version) {
                    base = cf_basename(file);
                    if (!public_image_basename(base)) base = "renamed driver file";
                }
            }
        }
    }
    cf_text(o, service);
    cf_text(o, "\r\n");
    ok = start_ok;
    if (start_ok) value(o, "Start type: ", start);
    else {
        cf_text(o, "Start type: ");
        cf_text(o, "<unreadable>\r\n");
    }
    cf_text(o, "File: ");
    if (base && *base) cf_text(o, base);
    else {
        cf_text(o, "<unreadable>");
        ok = 0;
    }
    cf_text(o, "\r\n");
    /* The driver files carry no build stamp. */
    metadata = report_image(o, version ? file : NULL, src, hash, 0);
    if (metadata < 0) return -1;
    if (!metadata) ok = 0;
    if (cf_service_status(manager, service, &state)) value(o, "Service state: ", state);
    else {
        cf_text(o, "Service state could not be read.\r\n");
        ok = 0;
    }

    return ok;
}

static int vxd_start_type(struct cf_output *o)
{
    HKEY key;
    BYTE bytes[4];
    DWORD type, size = sizeof(bytes), i;
    rdch_u32 start;
    LONG rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_SERVICES "\\VxD\\RDCHID", 0, KEY_READ, &key);

    if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) {
        cf_text(o, "Start type: Windows device initialization\r\n");
        return 1;
    }
    if (rc == ERROR_SUCCESS) {
        rc = RegQueryValueExA(key, "Start", NULL, &type, bytes, &size);
        RegCloseKey(key);
        if (rc == ERROR_SUCCESS) {
            /* RDCSMBD.INF writes a one-byte REG_BINARY Start value. */
            if (type == REG_BINARY && size && size < sizeof(bytes)) {
                for (i = size; i < sizeof(bytes); ++i) bytes[i] = 0;
                size = sizeof(bytes);
            }
            if (cf_reg_number(type, bytes, size, &start)) {
                value(o, "Start type: ", start);
                return 1;
            }
        }
    }
    cf_text(o, "Start type: ");
    cf_text(o, "<unreadable>\r\n");
    return 0;
}

static void driver_scope_text(struct cf_output *o, const struct report_source *src)
{
    struct rdch_snapshot_block block;
    const BYTE *p;
    if (!src->caps) return;
    cf_text(o, cf_driver(src->driver));
    cf_text(o, "\r\n");
    word(o, "Capabilities: ", src->caps);
    {
        static const char *const capabilities[] = {
            "PS/2", "SMBus", "I2C HID", "Pointer delivery", "USB touch", "Serial touch",
            NULL, NULL, "Get log", "Get diagnostics", "List devices", "Get snapshot",
            "Set log level", "Snapshot detail", NULL, NULL, "Wheel wait", "Mouse wait",
            "Mouse capture", "Touch functions", "Wheel zoom", "Status", NULL,
            "Calibration", "Stream check", "Pad policy", "INI writer gate"
        };
        bit_names(o, "Supported functions: ", src->caps, capabilities,
                  sizeof capabilities / sizeof capabilities[0]);
    }
    block = snapshot_block(src->scope, src->scope_size, RDCH_SN_DRIVER);
    if (block.data && rdch_get32(block.data + RDCH_SN_DRV_CODE) == src->driver) {
        p = block.data;
        word(o, "Driver version: ", rdch_get32(p + RDCH_SN_DRV_VERSION));
        word(o, "Running build: ", rdch_get32(p + RDCH_SN_DRV_BUILD));
        value(o, "Image flavour: ", rdch_get32(p + RDCH_SN_DRV_FLAVOUR));
        word(o, "Options word: ", rdch_get32(p + RDCH_SN_DRV_OPTIONS));
        value(o, "Devices listed: ", rdch_get32(p + RDCH_SN_DRV_DEVICES));
        value(o, "Uptime (ms): ", rdch_get32(p + RDCH_SN_DRV_UPTIME));
    }
    block = snapshot_block(src->scope, src->scope_size, RDCH_SN_PLATFORM);
    if (block.data) {
        p = block.data;
        word(o, "Platform interface: ", rdch_get32(p + RDCH_SN_PLAT_INTERFACE));
        word(o, "Platform capabilities: ", rdch_get32(p + RDCH_SN_PLAT_CAPS));
        word(o, "Platform version: ", rdch_get32(p + RDCH_SN_PLAT_VERSION));
        value(o, "Platform pairing: ", rdch_get32(p + RDCH_SN_PLAT_PAIRING));
        value(o, "I2C controllers: ", rdch_get32(p + RDCH_SN_PLAT_CONTROLLERS));
        value(o, "I2C controllers claimed: ", rdch_get32(p + RDCH_SN_PLAT_CLAIMED));
    }
}

static const struct report_source *service_source(const struct report_context *ctx, const char *service)
{
    unsigned i;
    if (!ctx->sources_open) return NULL;
    for (i = 1; i < CF_SOURCE_COUNT; ++i)
        if (!lstrcmpiA(service, control_sources[i].path + 4)) return &ctx->source[i];
    return NULL;
}

static int client_images(struct cf_output *o)
{
    static const char *const images[] = {
        "RDCHCF32.EXE", "RDCHMON.EXE", "RDCHCFN.EXE", "RDCTAPI.DLL"
    };
    char file[CF_PATH];
    unsigned i;
    int result, ok = 1;
    if (!app.program[0]) return 1;
    for (i = 0; i < sizeof images / sizeof images[0]; ++i) {
        DWORD attributes;
        if (!cf_join(file, app.program, images[i])) continue;
        attributes = GetFileAttributesA(file);
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            DWORD error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) continue;
        } else if (attributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        cf_text(o, "File: ");
        cf_text(o, images[i]);
        cf_text(o, "\r\n");
        /* RDCTAPI.DLL carries no build stamp. */
        result = report_image(o, file, NULL, 1, lstrcmpiA(images[i], "RDCTAPI.DLL") != 0);
        if (result < 0) return -1;
        if (!result) ok = 0;
    }
    return ok;
}

struct legacy_images {
    char vxd[CF_PATH], touch[CF_PATH];
};

static void legacy_image_path(char *out, char *entry, const char *name, const char *relative)
{
    char *path = image_path_text(entry);
    if (out[0] || !path || lstrcmpiA(cf_basename(path), name)) return;
    if (image_absolute(path)) lstrcpyA(out, path);
    else if (*app.system) {
        if (!lstrcmpiA(path, name)) cf_join(out, app.system, relative);
        else cf_join(out, app.system, path);
    }
}

static LONG legacy_path_value(HKEY key, const char *name, char *text)
{
    DWORD length = CF_PATH, type, n;
    LONG result = RegQueryValueExA(key, name, NULL, &type, (BYTE *)text, &length);
    if (result != ERROR_SUCCESS) return result;
    if (type != REG_SZ || !length || length > CF_PATH) return ERROR_INVALID_DATA;
    for (n = 0; n < length && text[n]; ++n) {}
    return n == length - 1 ? ERROR_SUCCESS : ERROR_INVALID_DATA;
}

struct touch_store_key {
    struct touch_store_key *next;
    char path[CF_PATH];
};

static int legacy_live_walk(char *path, int touch, struct cf_output *o, unsigned *number)
{
    HKEY live, node, hardware, driver, store = NULL;
    struct touch_store_key *seen = NULL, *item;
    DWORD i, n;
    LONG rc;
    char name[64], instance[CF_PATH], key[CF_PATH], entry[CF_PATH], file[CF_PATH];
    const char *id;
    int ok = 1, ambiguous = 0;
    rc = RegOpenKeyExA(HKEY_DYN_DATA, "Config Manager\\Enum", 0, KEY_READ, &live);
    if (rc != ERROR_SUCCESS) return 0;
    for (i = 0;; ++i) {
        n = sizeof name;
        rc = RegEnumKeyExA(live, i, name, &n, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) { ok = 0; break; }
        rc = RegOpenKeyExA(live, name, 0, KEY_READ, &node);
        if (rc != ERROR_SUCCESS) {
            if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND) ok = 0;
            continue;
        }
        rc = legacy_path_value(node, "HardWareKey", instance);
        RegCloseKey(node);
        if (rc != ERROR_SUCCESS) { ok = 0; continue; }
        id = image_suffix(instance, "Enum\\");
        if (!id) id = instance;
        if (touch && !image_suffix(id, "USB\\") && !image_suffix(id, "HID\\")) continue;
        if (!cf_join(key, "Enum", id) ||
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &hardware) != ERROR_SUCCESS) {
            ok = 0;
            continue;
        }
        rc = legacy_path_value(hardware, "Driver", entry);
        RegCloseKey(hardware);
        if (rc == ERROR_FILE_NOT_FOUND) continue;
        if (rc != ERROR_SUCCESS) { ok = 0; continue; }
        if (!entry[0]) continue;
        if (!cf_r4_legacy_driver_ref(entry) || !cf_join(key, CF_SERVICES "\\Class", entry) ||
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &driver) != ERROR_SUCCESS) {
            ok = 0;
            continue;
        }
        file[0] = 0;
        rc = legacy_path_value(driver, touch ? "NTMPDriver" : "DevLoader", entry);
        if (o && rc == ERROR_SUCCESS && !lstrcmpiA(entry, "RDCTOUCH.SYS")) {
            for (item = seen; item && lstrcmpiA(item->path, key); item = item->next) {}
            if (!item) {
                item = GlobalAlloc(GMEM_FIXED, sizeof *item);
                if (item) {
                    LONG result;
                    lstrcpyA(item->path, key);
                    item->next = seen;
                    seen = item;
                    result = RegOpenKeyExA(driver, "Parameters\\Calibration", 0, KEY_READ, &store);
                    if (!calibration_census(o, "RDCTOUCH.SYS", result, store, 0, number)) ok = 0;
                } else ok = 0;
            }
        }
        RegCloseKey(driver);
        if (rc == ERROR_FILE_NOT_FOUND) continue;
        if (rc != ERROR_SUCCESS) { ok = 0; continue; }
        if (o) continue;
        if (touch && !lstrcmpiA(entry, "RDCTOUCH.SYS")) {
            if (!default_image(file, "RDCTOUCH.SYS")) { ok = 0; continue; }
            if (app.os.dwMinorVersion == 0 && GetFileAttributesA(file) == INVALID_FILE_ATTRIBUTES &&
                (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND))
                cf_join(file, app.system, "RDCTOUCH.SYS");
        } else legacy_image_path(file, entry, touch ? "RDCTOUCH.SYS" : "RDCHID.VXD",
                                 "RDCHID.VXD");
        if (!file[0]) continue;
        if (!image_filename(file, REG_SZ, key)) { ok = 0; continue; }
        if (path[0] && lstrcmpiA(path, key)) ambiguous = 1;
        else lstrcpyA(path, key);
    }
    RegCloseKey(live);
    while (seen) {
        item = seen;
        seen = item->next;
        GlobalFree(item);
    }
    if (o) return ok;
    if (ambiguous || (!ok && !touch)) path[0] = 0;
    return ok && !ambiguous && (touch || path[0]);
}

static int legacy_live_path(char *path, int touch)
{
    return legacy_live_walk(path, touch, NULL, NULL);
}

static int hosted_touch_stores(struct cf_output *o, unsigned *number)
{
    return legacy_live_walk(NULL, 1, o, number);
}

typedef DWORD (WINAPI *profile_section_fn)(LPCSTR, LPSTR, DWORD, LPCSTR);

static int legacy_ini_driver(char *path)
{
    profile_section_fn section = (profile_section_fn)GetProcAddress(
        GetModuleHandleA("KERNEL32.DLL"), "GetPrivateProfileSectionA");
    char *lines, *p, file[CF_PATH];
    DWORD n;
    int ok = 1;
    if (!section) return 1;
    lines = GlobalAlloc(GMEM_FIXED, 32768);
    if (!lines) return 0;
    n = section("386Enh", lines, 32768, "SYSTEM.INI");
    if (n && n < 32766) {
        lines[n] = 0;
        for (p = lines; *p; p += lstrlenA(p) + 1) {
            const char *entry = image_suffix(p, "device=");
            if (!entry || lstrlenA(entry) >= sizeof file) continue;
            file[0] = 0;
            legacy_image_path(file, (char *)entry, "RDCHID.VXD", "RDCHID.VXD");
            if (!file[0]) continue;
            if (path[0] && lstrcmpiA(path, file)) { ok = 0; break; }
            lstrcpyA(path, file);
        }
    } else if (n) ok = 0;
    GlobalFree(lines);
    if (!ok) path[0] = 0;
    return ok;
}

static int legacy_images(struct cf_output *o, const struct report_context *ctx)
{
    struct legacy_images paths;
    HKEY key;
    int result, ok = 1;
    char entry[CF_PATH];
    paths.vxd[0] = paths.touch[0] = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_SERVICES "\\VxD\\RDCHID",
                     0, KEY_READ, &key) == ERROR_SUCCESS) {
        if (cf_reg_text(key, "StaticVxD", entry, sizeof entry))
            legacy_image_path(paths.vxd, entry, "RDCHID.VXD", "RDCHID.VXD");
        RegCloseKey(key);
    }
    if (!paths.vxd[0]) {
        if (!legacy_ini_driver(paths.vxd)) ok = 0;
        else if (!paths.vxd[0] && !legacy_live_path(paths.vxd, 0)) ok = 0;
    }
    if (!legacy_live_path(paths.touch, 1) &&
        (ctx->source[4].caps || paths.touch[0])) ok = 0;
    result = report_image(o, paths.vxd[0] ? paths.vxd : NULL, &ctx->source[0], 1, 1);
    if (result < 0) return -1;
    if (!result) ok = 0;
    if (paths.touch[0] || ctx->source[4].caps) {
        cf_text(o, "File: RDCTOUCH.SYS\r\n");
        result = report_image(o, paths.touch[0] ? paths.touch : NULL, &ctx->source[4], 1, 0);
        if (result < 0) return -1;
        if (!result) ok = 0;
    }
    result = client_images(o);
    return result < 0 ? -1 : result && ok;
}

static int drivers(struct cf_output *o, struct report_context *ctx)
{
    unsigned i;
    int use_i2c = 0, ok, result;
    SC_HANDLE manager;
    HKEY platform;
    if (ctx->sources_open)
        for (i = 0; i < CF_SOURCE_COUNT; ++i) driver_scope_text(o, &ctx->source[i]);
    if (app.vxd) {
        cf_text(o, "File: RDCHID.VXD\r\n");
        if (app.caps) {
            cf_text(o, "Version: ");
            cf_number(o, app.version >> 8);
            cf_text(o, ".");
            cf_number(o, app.version & 255);
            cf_text(o, "\r\nState: loaded\r\n");
        }
        ok = vxd_start_type(o);
        for (i = 0; i < ctx->device_count; ++i)
            if (ctx->devices[i].route == RDCH_ROUTE_PLATFORM_I2C) use_i2c = 1;
        if (use_i2c) {
            char path[CF_PATH];
            if (cf_join(path, app.system, "PLAT.VXD") &&
                GetFileAttributesA(path) != 0xffffffffUL) {
                cf_text(o, "Platform: PLAT.VXD\r\n");
                result = report_image(o, path, NULL, 0, 0);
                if (result < 0) return -1;
                if (!result) ok = 0;
            }
        }
        if (ctx->sources_open) {
            result = legacy_images(o, ctx);
            if (result < 0) return -1;
            if (!result) ok = 0;
        }
        return ok;
    }
    manager = cf_open_scm();
    ok = 1;
    for (i = 0; cf_services[i]; ++i) {
        result = driver_service_image(o, cf_services[i], manager, ctx->sources_open &&
                 !image_suffix(cf_services[i], "plat"), service_source(ctx, cf_services[i]));
        if (result < 0) {
            cf_close_scm(manager);
            return -1;
        }
        if (!result) ok = 0;
    }
    if (cf_service_key("rdchidi", NULL, &platform) == ERROR_SUCCESS ||
        cf_service_key("plathidi", NULL, &platform) == ERROR_SUCCESS) {
        RegCloseKey(platform);
        result = driver_service_image(o, "plati2c", manager, 0, NULL);
        if (result < 0) {
            cf_close_scm(manager);
            return -1;
        }
        if (!result) ok = 0;
    }
    result = ctx->sources_open ? driver_service_image(o, "rdctser", manager, 1,
                                                      service_source(ctx, "rdctser")) : 1;
    cf_close_scm(manager);
    if (result < 0) return -1;
    if (!result) ok = 0;
    if (ctx->sources_open) {
        result = client_images(o);
        if (result < 0) return -1;
        if (!result) ok = 0;
    }
    return ok;
}

static int profile_line(struct cf_output *o, const char *label, const char *section,
                        const char *key, int basename, unsigned *found)
{
    char text[CF_PATH];
    const char *value;
    DWORD n;

    SetLastError(ERROR_SUCCESS);
    n = GetPrivateProfileStringA(section, key, "", text, sizeof(text), "SYSTEM.INI");
    /* A missing section or key is absent, not a failed read. */
    if (n == sizeof(text) - 1 ||
        (!n && GetLastError() != ERROR_SUCCESS && GetLastError() != ERROR_FILE_NOT_FOUND)) return 0;
    value = basename ? cf_basename(text) : text;
    if (*value) {
        fixed_text(o, label, value, lstrlenA(value), 0);
        ++*found;
    }
    return 1;
}

static int coexistence(struct cf_output *o)
{
    HKEY key;
    DWORD start;
    LONG rc;
    unsigned i, found = 0;
    int ok = 1;
    static const char *const platform[] = { "platps2", "platsmb", "platnt", "plathidi" };
    if (app.vxd) {
        if (!profile_line(o, "SYSTEM.INI mouse.drv: ", "boot", "mouse.drv", 1, &found)) ok = 0;
        if (!profile_line(o, "SYSTEM.INI mouse: ", "386Enh", "mouse", 1, &found)) ok = 0;
        if (!profile_line(o, "SYSTEM.INI PLATDRV options: ", "PLATDRV", "Options", 0, &found)) ok = 0;
        if (!ok) cf_text(o, "SYSTEM.INI could not be read.\r\n");
        else if (!found) cf_text(o, "No SYSTEM.INI coexistence entries found.\r\n");
        /* This client has no DOS USB presence query (record 0006 6.3): the
         * line says so, and no save counts it as a failed read. */
        cf_text(o, "DOS USB driver presence could not be read.\r\n");
        return ok;
    }
    for (i = 0; i < sizeof(platform) / sizeof(platform[0]); ++i) {
        rc = cf_service_key(platform[i], NULL, &key);
        if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) continue;
        if (rc != ERROR_SUCCESS) {
            ok = 0;
            continue;
        }
        ++found;
        cf_text(o, platform[i]);
        if (cf_dword(key, "Start", &start) == ERROR_SUCCESS) value(o, " Start: ", start);
        else cf_text(o, "\r\n");
        RegCloseKey(key);
    }
    if (!ok)
        cf_text(o, "Platform input drivers could not be read.\r\n");
    else if (!found)
        cf_text(o, "No platform input drivers found.\r\n");
    return ok;
}

/* The newest bytes of each Setup log that a report holds, and how many logs:
 * 256 KB in all (record 0007, 10.3). */
#define SETUP_LOG_MAX 0x10000UL
#define SETUP_LOGS 4

/* The newest logs there are, the oldest first. */
struct setup_logs {
    unsigned count;
    FILETIME when[SETUP_LOGS];
    char path[SETUP_LOGS][CF_PATH];
};

static int older(const FILETIME *a, const FILETIME *b)
{
    return a->dwHighDateTime < b->dwHighDateTime ||
           (a->dwHighDateTime == b->dwHighDateTime && a->dwLowDateTime < b->dwLowDateTime);
}

static void add_setup_log(struct setup_logs *logs, const char *path, const FILETIME *when)
{
    unsigned at, i;

    for (i = 0; i < logs->count; ++i)
        if (!lstrcmpiA(logs->path[i], path)) return;
    if (logs->count == SETUP_LOGS) {
        if (!older(&logs->when[0], when)) return;
        for (i = 1; i < SETUP_LOGS; ++i) {
            logs->when[i - 1] = logs->when[i];
            lstrcpyA(logs->path[i - 1], logs->path[i]);
        }
        --logs->count;
    }
    for (at = logs->count; at && older(when, &logs->when[at - 1]); --at) {
        logs->when[at] = logs->when[at - 1];
        lstrcpyA(logs->path[at], logs->path[at - 1]);
    }
    logs->when[at] = *when;
    lstrcpyA(logs->path[at], path);
    ++logs->count;
}

/* Adds what path or its pattern finds. A file that may not be looked for
 * counts as there, oldest, so that the report names it. */
static void find_logs(const char *path, struct setup_logs *logs)
{
    WIN32_FIND_DATAA found;
    HANDLE find = FindFirstFileA(path, &found);
    FILETIME time;
    char name[CF_PATH];
    unsigned at;

    if (find == INVALID_HANDLE_VALUE) {
        time.dwLowDateTime = time.dwHighDateTime = 0;
        if (GetLastError() == ERROR_ACCESS_DENIED) add_setup_log(logs, path, &time);
        return;
    }
    do {
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        /* The pattern of the numbered logs, RDCH00nn.LOG, takes letters too. */
        if (path[lstrlenA(path) - 5] == '?' &&
            (lstrlenA(found.cFileName) != 12 || found.cFileName[6] < '0' || found.cFileName[6] > '9' ||
             found.cFileName[7] < '0' || found.cFileName[7] > '9')) continue;
        lstrcpyA(name, path);
        for (at = (unsigned)lstrlenA(name); at && name[at - 1] != '\\'; --at) {}
        if (at + lstrlenA(found.cFileName) >= sizeof name) continue;
        lstrcpyA(name + at, found.cFileName);
        time = found.ftLastWriteTime;
        add_setup_log(logs, name, &time);
    } while (FindNextFileA(find, &found));
    FindClose(find);
}

/* Where Setup writes its logs: the root of the system drive, else a temporary
 * folder; on NT also numbered names in Windows' own. */
static void find_setup_logs(struct setup_logs *logs)
{
    char path[CF_PATH], temp[CF_PATH];
    DWORD n;

    logs->count = 0;
    if (!app.windows[0] || app.windows[1] != ':') return;
    path[0] = app.windows[0];
    lstrcpyA(path + 1, ":\\RDCHINST.LOG");
    find_logs(path, logs);
    if (!app.vxd) {
        if (cf_join(path, app.windows, "Temp\\RDCHINST.LOG")) find_logs(path, logs);
        if (cf_join(path, app.windows, "Temp\\RDCH00??.LOG")) find_logs(path, logs);
        return;
    }
    n = GetEnvironmentVariableA("TMP", temp, sizeof temp);
    if (!n || n >= sizeof temp) n = GetEnvironmentVariableA("TEMP", temp, sizeof temp);
    if (n && n < sizeof temp && cf_join(path, temp, "RDCHINST.LOG")) find_logs(path, logs);
}

/* NT 3.1 has no CompareStringA. */
static int under_folder(const char *path, const char *folder)
{
    char head[CF_PATH];
    unsigned i, n = (unsigned)lstrlenA(folder);

    if (!n || n >= sizeof head || (unsigned)lstrlenA(path) <= n || path[n] != '\\') return 0;
    for (i = 0; i < n; ++i) head[i] = path[i];
    head[n] = 0;
    return !lstrcmpiA(head, folder);
}

static void setup_log_file(struct cf_output *o, const char *path)
{
    cf_text(o, "File: ");
    /* The root's file has only Setup's own name. */
    if (lstrlenA(path) == 15) cf_text(o, path);
    else if (under_folder(path, app.windows)) {
        cf_text(o, "%SystemRoot%");
        cf_text(o, path + lstrlenA(app.windows));
    } else cf_private_text(o, path, (unsigned)lstrlenA(path), &app.privacy);
    cf_text(o, "\r\n");
}

/* A run Setup starts by itself after one of the user's: the check after a
 * restart on 95 to Me, the run at logon on NT 3.x and 4.0. */
static int follow_up_run(const char *run, unsigned n)
{
    static const char head[] = "Start: switches ";
    static const char *const own[] = { "/verify", "/shellitems" };
    unsigned at, end, i, j, k;

    for (at = 0; at < n; at = end + 1) {
        for (end = at; end < n && run[end] != '\n'; ++end) {}
        for (j = 0; head[j] && at + j < end && run[at + j] == head[j]; ++j) {}
        if (head[j]) continue;
        for (i = 0; i < 2; ++i)
            for (k = at + j; k < end; ++k) {
                unsigned m;
                for (m = 0; own[i][m] && k + m < end && run[k + m] == own[i][m]; ++m) {}
                if (!own[i][m]) return 1;
            }
    }
    return 0;
}

/* Where the last run the user started begins: its heading, as the Setup of
 * either line writes it. NT's Setup writes its own heading and then the
 * detail's, one run, so the first of the two that a file has decides.
 * Returns n where no line is one. */
static unsigned last_setup_run(const char *text, unsigned n)
{
    static const char *const headings[] = { "RDC WinHID Setup\r", "---- RDC WinHID Setup run ----" };
    unsigned at, i, j, start = n;

    for (i = 0; i < 2 && start == n; ++i)
        for (at = n; at-- > 0;) {
            if (at && text[at - 1] != '\n') continue;
            for (j = 0; headings[i][j] && at + j < n && text[at + j] == headings[i][j]; ++j) {}
            if (headings[i][j]) continue;
            j = start;
            start = at;
            if (!follow_up_run(text + at, j - at)) break;
        }
    return start;
}

/* A run longer than what is read: the file's own start says whose it is. */
static int setup_file_begins(const char *path)
{
    char head[64];
    DWORD got = 0;
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, 0, NULL);
    int ours;

    if (file == INVALID_HANDLE_VALUE) return 0;
    ours = ReadFile(file, head, sizeof head, &got, NULL) && last_setup_run(head, got) == 0;
    CloseHandle(file);
    return ours;
}

/* Setup's own line of the switches it was given, names alone: the filter
 * would take "/uninstall" for a path. */
static int switch_line(const char *line, unsigned n)
{
    static const char head[] = "Start: switches ";
    unsigned i;

    for (i = 0; head[i]; ++i)
        if (i >= n || line[i] != head[i]) return 0;
    for (; i < n; ++i) {
        char c = line[i];
        if (!((c >= 'a' && c <= 'z') || c == '-' || c == ':' || c == '=' || c == ' ' ||
              (c == '/' && line[i - 1] == ' ') || c == '\r'))
            return 0;
    }
    return 1;
}

/* A run's lines, masked as the rest of the report is. */
static void setup_lines(struct cf_output *o, const char *text, unsigned n)
{
    unsigned from = 0, at, end;

    for (at = 0; at < n; at = end) {
        for (end = at; end < n && text[end] != '\n'; ++end) {}
        if (end < n) ++end;
        if (!switch_line(text + at, end - at - (end > at && text[end - 1] == '\n'))) continue;
        cf_private_text(o, text + from, at - from, &app.privacy);
        cf_bytes(o, text + at, end - at);
        from = end;
    }
    cf_private_text(o, text + from, n - from, &app.privacy);
    if (n && text[n - 1] != '\n') cf_text(o, "\r\n");
}

/* One log: its name, then the lines of its last run. */
static int one_setup_log(struct cf_output *o, const char *path)
{
    char *text;
    HANDLE file;
    DWORD size, got = 0, error;
    unsigned from = 0, run;
    int clipped;

    setup_log_file(o, path);
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        cf_text(o, "Setup log unavailable.\r\n");
        /* Setup lets only administrators read it on NT: that is an answer. */
        return error == ERROR_ACCESS_DENIED && !o->failed;
    }
    size = GetFileSize(file, NULL);
    text = size == 0xffffffffUL ? NULL : GlobalAlloc(GMEM_FIXED, SETUP_LOG_MAX);
    clipped = size != 0xffffffffUL && size > SETUP_LOG_MAX;
    if (!text || (clipped && SetFilePointer(file, -(LONG)SETUP_LOG_MAX, NULL, FILE_END) == 0xffffffffUL) ||
        !ReadFile(file, text, clipped ? SETUP_LOG_MAX : size, &got, NULL)) {
        if (text) GlobalFree(text);
        CloseHandle(file);
        cf_text(o, "Setup log unavailable.\r\n");
        return 0;
    }
    CloseHandle(file);
    if (clipped) {
        /* The line the cut goes through is left out. */
        while (from < got && text[from] != '\n') ++from;
        if (from < got) ++from;
    }
    run = last_setup_run(text + from, got - from);
    if (run < got - from) from += run;
    else if (!clipped || !setup_file_begins(path)) from = got;    /* not a log of Setup */
    if (from == got) cf_text(o, "No setup log.\r\n");
    else setup_lines(o, text + from, got - from);
    GlobalFree(text);
    return !o->failed;
}

/* The last run of each Setup log: the logon run that NT 3.x and 4.0 add after
 * an installation must not stand for the installation. */
static int setup_log(struct cf_output *o)
{
    struct setup_logs logs;
    unsigned i;
    int ok = 1;

    find_setup_logs(&logs);
    if (!logs.count) cf_text(o, "No setup log.\r\n");
    for (i = 0; i < logs.count; ++i)
        if (!one_setup_log(o, logs.path[i])) ok = 0;
    return ok && !o->failed;
}

static int report_logs(struct cf_output *o, const struct report_context *ctx)
{
    BYTE *buf = NULL;
    DWORD got;
    rdch_u32 level;
    unsigned i;
    int ok = 1, any = 0;
    if (app.vxd) {
        any = 1;
        ok = read_log(o, 1, ctx->mode);
    }
    for (i = 1; i < CF_SOURCE_COUNT; ++i) {
        const struct report_source *src = &ctx->source[i];
        if (!(src->caps & RDCHCAP_GET_LOG)) continue;
        any = 1;
        if (!buf) buf = GlobalAlloc(GMEM_FIXED, CF_LOG_MAX);
        if (buf && source_call(src, RDCHCTL_GET_LOG, NULL, buf, CF_LOG_MAX, &got) &&
            got <= CF_LOG_MAX && cf_log_level(buf, got, &level) &&
            rdch_get32(buf + RDCH_LG_DRIVER) == src->driver) {
            level_line(o, cf_driver(src->driver), level);
            log_warning(o, level, ctx->mode);
            if (!cf_export_log(o, buf, got, &app.privacy, ctx->mode)) ok = 0;
        } else {
            cf_text(o, cf_driver(src->driver));
            cf_text(o, "\r\n");
            log_unavailable(o);
            ok = 0;
        }
    }
    if (buf) GlobalFree(buf);
    /* No NT pad driver keeps a log, which is not a failed read. A driver that
     * is there and could not be opened or asked is one. */
    if (!any) log_unavailable(o);
    if (!app.vxd) for (i = 1; i < CF_SOURCE_COUNT; ++i) {
        DWORD error = ctx->source[i].error;
        if (error && error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) ok = 0;
    }
    return ok;
}

static int read_part(void *context, enum cf_reader reader, struct cf_output *o)
{
    struct report_context *ctx = context;
    switch (reader) {
    case CF_READ_SYSTEM: return system_part(o, ctx);
    case CF_READ_DEVICES: return report_devices(o, ctx);
    case CF_READ_DETAIL: return report_detail(o, ctx);
    case CF_READ_OTHER_USB:
        if (!cf_usb_system(app.vxd, app.os.dwMajorVersion, app.os.dwMinorVersion,
                           app.os.dwBuildNumber)) {
            cf_text(o, not_read);
            return 1;
        }
        if (!cf_output_room(o)) return 0;
        if (!report_r4_init(ctx)) return report_r4_timeout(o);
        if (!ctx->pnp_index.nodes || ctx->pnp_index.paused)
            cf_r4_pnp_index(&ctx->pnp_index, &ctx->readers, &ctx->budget, 1);
        return cf_usb_report(o, &ctx->readers, &ctx->budget, &report_pending,
                             !app.vxd && (app.os.dwMajorVersion > 5 || app.os.dwMinorVersion != 0),
                             ctx->hid_facts, ctx->hid_count, report_hid_owner, ctx);
    case CF_READ_INVENTORY: return report_inventory(o, ctx);
    case CF_READ_CAL_STORE: return report_calibration(o, ctx);
    case CF_READ_REFUSALS: return refusals(o, ctx, cf_refusal);
    case CF_READ_DRIVERS: {
        int status = drivers(o, ctx);
        if (status < 0) ctx->image_revert_failed = 1;
        return status;
    }
    case CF_READ_LOG: return report_logs(o, ctx);
    case CF_READ_SETTINGS: return cf_read_settings(o);
    case CF_READ_COEXISTENCE: return coexistence(o);
    case CF_READ_SETUP: return setup_log(o);
    default: return 0;
    }
}

int cf_export_report(const char *name, const char *origin, DWORD creation,
                     cf_detail_fn sidecar, void *context, enum cf_export_mode mode)
{
    struct report_context *ctx;
    struct cf_output o;
    HANDLE file;
    char temp[CF_PATH];
    int result;
    ctx = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *ctx);
    if (!ctx) return CF_FAILED;
    temp[0] = 0;
    /* A save over a file leaves that one whole until the report is. */
    file = creation == CREATE_ALWAYS && !cf_save_beside(name, temp) ? INVALID_HANDLE_VALUE :
           cf_output_file(temp[0] ? temp : name, creation);
    if (file == INVALID_HANDLE_VALUE) {
        GlobalFree(ctx);
        return cf_save_place(temp, name, CF_FAILED);
    }
    ctx->origin = origin;
    ctx->mode = mode;
    ctx->sidecar = sidecar;
    ctx->sidecar_context = context;
    o.write = cf_file_write;
    o.context = file;
    o.failed = 0;
    result = cf_report(&o, read_part, cf_file_flush, ctx);
    close_sources(ctx);
    if (ctx->image_revert_failed) {
        GlobalFree(ctx);
        CloseHandle(file);
        if (temp[0]) DeleteFileA(temp);
        if (creation == CREATE_NEW) DeleteFileA(name);
        ExitProcess(CF_FAILED);
        return CF_FAILED;
    }
    GlobalFree(ctx);
    result = cf_save_place(temp, name, cf_finish(file, result));
    if (result == CF_FAILED && creation == CREATE_NEW) DeleteFileA(name);
    return result;
}

int cf_save_report_details(const char *name, const char *origin, DWORD creation,
                           cf_detail_fn sidecar, void *context)
{
    return cf_export_report(name, origin, creation, sidecar, context, CF_EXPORT_ORDINARY);
}

int cf_save_report(const char *name, const char *origin, DWORD creation)
{
    return cf_save_report_details(name, origin, creation, NULL, NULL);
}
