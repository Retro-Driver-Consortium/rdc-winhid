/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../core/diag/findings.h"
#include "../core/diag/snapexport.h"
#include "privacy.h"
#include "reportpnp.h"
#include "rdchctl.h"

/* Report headings, state descriptions and messages follow record 0007, section 12. */
static const struct {
    const char *heading;
    enum cf_reader reader;
    int read_log;
} sections[CF_PARTS] = {
    { "System", CF_READ_SYSTEM, 0 },
    { "Devices", CF_READ_DEVICES, 0 },
    { "Device detail", CF_READ_DETAIL, 0 },
    { "USB devices winhid does not serve", CF_READ_OTHER_USB, 0 },
    { "Platform inventory", CF_READ_INVENTORY, 0 },
    { "Refusal records", CF_READ_REFUSALS, 0 },
    { "Drivers and logs", CF_READ_DRIVERS, 1 },
    { "Settings", CF_READ_SETTINGS, 0 },
    { "Calibration store", CF_READ_CAL_STORE, 0 },
    { "Coexistence", CF_READ_COEXISTENCE, 0 },
    { "Setup log", CF_READ_SETUP, 0 }
};

void cf_bytes(struct cf_output *o, const void *s, unsigned n)
{
    if (!o->failed && n && !o->write(o->context, s, n)) o->failed = 1;
}

void cf_text(struct cf_output *o, const char *s)
{
    unsigned n = 0;
    while (s[n]) ++n;
    cf_bytes(o, s, n);
}

int cf_reg_number(rdch_u32 type, const rdch_u8 *bytes, rdch_u32 len, rdch_u32 *out)
{
    /* Win32 REG_BINARY (3) and REG_DWORD (4). The 9x INFs use REG_BINARY. */
    if ((type != 3 && type != 4) || len != 4) return 0;
    *out = rdch_get32(bytes);
    return 1;
}

void cf_number(struct cf_output *o, rdch_u32 n)
{
    char reversed[10], text[10];
    unsigned i, len = 0;
    do {
        reversed[len++] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    for (i = 0; i < len; ++i) text[i] = reversed[len - 1 - i];
    cf_bytes(o, text, len);
}

void cf_hex(struct cf_output *o, rdch_u32 n, unsigned width)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[8];
    unsigned i;
    if (width > sizeof(text)) width = sizeof(text);
    for (i = width; i != 0; n >>= 4) text[--i] = digits[n & 15];
    cf_bytes(o, text, width);
}

void cf_dump(struct cf_output *o, const rdch_u8 *p, unsigned n)
{
    unsigned i;
    for (i = 0; i < n && !o->failed; ++i) {
        cf_hex(o, p[i], 2);
        cf_text(o, (i % 16 == 15 || i + 1 == n) ? "\r\n" : " ");
    }
}

static void snapshot_text(void *context, const char *bytes, unsigned length);

static int bounded_write(void *context, const void *bytes, unsigned length)
{
    struct rdch_out *limit = context;
    rdch_out_bytes(limit, bytes, length);
    return !((const struct cf_output *)limit->context)->failed;
}

rdch_u32 cf_output_room(const struct cf_output *out)
{
    const struct rdch_out *limit;
    if (out->failed) return 0;
    if (out->write != bounded_write) return RDCH_OUT_REPORT_CAP;
    limit = out->context;
    return limit->cut || ((const struct cf_output *)limit->context)->failed ? 0 :
           limit->cap - limit->used;
}

int cf_report(struct cf_output *o, cf_part_fn read_part, cf_flush_fn flush, void *ctx)
{
    unsigned part, missing = 0;
    int status;
    const char *separator = "Incomplete: ";
    struct rdch_out limit;
    struct cf_output body = { bounded_write, NULL, 0 };
    const rdch_u32 part_reserve = 256;
    rdch_u32 remaining = RDCH_OUT_REPORT_CAP - 2048 - CF_PARTS * part_reserve;

    body.context = &limit;
    for (part = 0; part < CF_PARTS; ++part) {
        cf_text(o, sections[part].heading);
        cf_text(o, "\r\n");
        if (o->failed) return CF_FAILED;
        rdch_out_init(&limit, snapshot_text, o, remaining + part_reserve);
        status = read_part(ctx, sections[part].reader, &body);
        if (status < 0 || body.failed) return CF_FAILED;
        if (!status) missing |= 1U << part;
        if (sections[part].read_log && cf_output_room(&body) && !read_part(ctx, CF_READ_LOG, &body))
            missing |= 1U << part;
        if (limit.cut) missing |= 1U << part;
        if (limit.used > remaining) remaining = 0;
        else remaining -= limit.used;
        cf_text(o, "\r\n");
        if (o->failed || !flush(o->context)) return CF_FAILED;
    }
    rdch_out_init(&limit, snapshot_text, o, 1024);
    cf_text(&body, "End of the report.\r\n");
    for (part = 0; part < CF_PARTS; ++part) {
        if (missing & (1U << part)) {
            cf_text(&body, separator);
            cf_text(&body, sections[part].heading);
            separator = ", ";
        }
    }
    if (missing) cf_text(&body, "\r\n");
    if (o->failed || !flush(o->context)) return CF_FAILED;
    return missing ? CF_INCOMPLETE : CF_DONE;
}

static int fold_key(int ch)
{
    return ch >= 'a' && ch <= 'z' ? ch - ('a' - 'A') : ch;
}

int cf_hardware_key_matches(const char *hardware_key, const char *instance)
{
    static const char root[] = "ENUM\\";
    unsigned i;

    if (!*instance) return 0;
    for (i = 0; root[i] && fold_key(hardware_key[i]) == root[i]; ++i) {}
    if (!root[i]) hardware_key += i;
    while (*instance && fold_key(*hardware_key) == fold_key(*instance)) {
        ++hardware_key;
        ++instance;
    }
    return !*hardware_key && !*instance;
}

int cf_redirected(int valid_handle, unsigned file_type)
{
    /* Win32 FILE_TYPE_DISK and FILE_TYPE_PIPE. */
    return valid_handle && (file_type == 1 || file_type == 3);
}

const char *cf_driver(rdch_u32 driver)
{
    static const char *const names[] = {
        "Unknown driver", "RDCHID.EXE", "RDCHID.386", "RDCHID.VXD",
        "RDCPS2.SYS", "RDCSMB.SYS", "RDCHIDI.SYS", "RDCTOUCH.SYS", "RDCTSER.SYS"
    };
    if (driver >= sizeof(names) / sizeof(names[0])) driver = 0;
    return names[driver];
}

const char *cf_reason(rdch_u32 reason)
{
    /* Record 0006, section 4.4, with the additions in record 0007. */
    static const struct { unsigned code; const char *text; } reasons[] = {
        { 1, "switched off by a setting" },
        { 2, "served by another driver" },
        { 3, "the platform's input driver is active" },
        { 4, "another touch pad filter on this mouse" },
        { 10, "the platform's I2C driver is not running" },
        { 11, "the platform's I2C interface cannot be read" },
        { 12, "controller not found on PCI" },
        { 13, "could not open the controller" },
        { 14, "cannot tell which controller owns the device" },
        { 15, "ACPI evidence incomplete" },
        { 16, "ACPI device list full" },
        { 17, "ACPI says the device is absent" },
        { 18, "HID descriptor address unknown" },
        { 20, "invalid HID descriptor" },
        { 21, "HID reset failed" },
        { 22, "HID setup failed" },
        { 23, "no interrupt: polled" },
        { 30, "no PS/2 device answered" },
        { 31, "PS/2 reset failed" },
        { 32, "PS/2 protocol unsupported" },
        { 33, "PS/2 protocol lost" },
        { 34, "no interrupt from the PS/2 mouse port" },
        { 40, "SMBus host not found" },
        { 41, "SMBus disabled by firmware" },
        { 42, "SMBus pad id unknown" },
        { 43, "SMBus pad model unsupported" },
        { 44, "SMBus pad did not answer" },
        { 45, "PS/2 side did not release the pad" },
        { 46, "pad in its boot loader" },
        { 47, "no sensor function on the pad" },
        { RDCH_REASON_SMBUS_F03_NOT_OPEN, "TrackPoint pass-through not opened" },
        { 50, "no touch collection" },
        { 51, "could not set device mode" },
        { 55, "serial device did not answer" },
        { 56, "serial touch would use the debug copy port" },
        { 60, "lower driver did not start" },
        { 61, "no resources" },
        { 62, "could not connect the interrupt" },
        { 63, "no memory" },
        { 64, "could not connect the class driver" },
        { 99, "other" }
    };
    unsigned i;
    for (i = 0; i < sizeof(reasons) / sizeof(reasons[0]); ++i)
        if (reasons[i].code == reason) return reasons[i].text;
    return "unknown reason";
}

int cf_version(const rdch_u8 *p, unsigned n, rdch_u32 *version, rdch_u32 *caps)
{
    if (n != 12 || rdch_get32(p + 8) != RDCH_DRV_VXD ||
        !(rdch_get32(p + 4) & RDCHCAP_VALID)) return 0;
    *version = rdch_get32(p);
    *caps = rdch_get32(p + 4);
    return 1;
}

static void number_line(struct cf_output *o, const char *label, rdch_u32 value)
{
    cf_text(o, label);
    cf_number(o, value);
    cf_text(o, "\r\n");
}

static void hex_line(struct cf_output *o, const char *label, rdch_u32 value)
{
    cf_text(o, label);
    cf_hex(o, value, 8);
    cf_text(o, "\r\n");
}

static const char *const packet_prefix[] = { "ps2: report ", "smb: report ", "i2c: report " };
static const char packet_bytes[] = " bytes:";
static const char withheld[] = "Withheld below log level 2.\r\n";

static int log_word(const char **p, const char *end, const char *word, int cut)
{
    while (*word && *p < end && **p == *word) {
        ++*p;
        ++word;
    }
    return !*word || (cut && *p == end);
}

static int log_hex(int c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

static int packet_data(const char *p, const char *end, int cut)
{
    while (p < end) {
        if (*p++ != ' ') return 0;
        if (p == end) return cut;
        if (*p == '.') return log_word(&p, end, "...", cut) && p == end;
        if (!log_hex(*p++)) return 0;
        if (p == end) return cut;
        if (!log_hex(*p++)) return 0;
    }
    return 1;
}

static int packet_count(const char *p, const char *end, int cut)
{
    const char *start = p;
    while (p < end && *p >= '0' && *p <= '9') ++p;
    return p != start && log_word(&p, end, packet_bytes, cut) && packet_data(p, end, cut);
}

static int packet_line(const char *p, const char *end, int cut)
{
    unsigned i;
    const char *at;

    for (i = 0; i < sizeof(packet_prefix) / sizeof(packet_prefix[0]); ++i) {
        at = p;
        if (log_word(&at, end, packet_prefix[i], 0) && packet_count(at, end, cut))
            return 1;
    }
    return 0;
}

static int packet_tail(const char *p, const char *end, int cut)
{
    const char *at, *word;
    unsigned i;

    if (p == end) return 0;
    /* A wrapped ring can start between the two digits of a byte. */
    at = p;
    if (log_hex(*at)) {
        ++at;
        if (at < end && log_hex(*at)) ++at;
    }
    if (packet_data(at, end, cut)) return 1;
    if (*p == '.') {
        at = p;
        while (at < end && *at == '.' && at - p < 3) ++at;
        if (at == end) return 1;
    }

    /* The ring can also start in the header, before any of the data. */
    if (packet_count(p, end, cut)) return 1;
    for (word = packet_bytes; *word; ++word) {
        at = p;
        if (log_word(&at, end, word, 0) && packet_data(at, end, cut)) return 1;
    }
    for (i = 0; i < sizeof(packet_prefix) / sizeof(packet_prefix[0]); ++i) {
        for (word = packet_prefix[i] + 1; *word; ++word) {
            at = p;
            if (log_word(&at, end, word, 0) && packet_count(at, end, cut)) return 1;
        }
    }
    return 0;
}

static void log_text(struct cf_output *o, const rdch_u8 *p, unsigned n,
                     const struct cf_private_paths *paths, int redact, int full)
{
    const char *line = (const char *)p, *end = line + n, *eol, *next;
    const char *start = line;

    if (!redact) cf_private_text(o, line, n, paths);
    else {
        int in_run = 0;
        /* Keep adjacent text together so the privacy filter sees continuations. */
        while (line < end && !o->failed) {
            for (eol = line; eol < end && *eol != '\r' && *eol != '\n'; ++eol) {}
            next = eol;
            if (next < end && *next++ == '\r' && next < end && *next == '\n') ++next;
            if (packet_line(line, eol, eol == end)) {
                if (!in_run) {
                    cf_private_text(o, start, (unsigned)(line - start), paths);
                    cf_text(o, withheld);
                }
                start = next;
                in_run = 1;
            } else if (full && line == (const char *)p && packet_tail(line, eol, eol == end)) {
                start = next;
            } else {
                in_run = 0;
            }
            line = next;
        }
        if (line > start && !o->failed) cf_private_text(o, start, (unsigned)(line - start), paths);
    }
    cf_text(o, "\r\n");
}

int cf_log_level(const rdch_u8 *p, unsigned n, rdch_u32 *level)
{
    rdch_u32 driver, head, ring;

    if (n < RDCH_LG_SIZE || rdch_get32(p) != RDCH_LG_MAGIC_RHLG ||
        rdch_get32(p + RDCH_LG_VERSION) != RDCH_DIAG_VERSION ||
        rdch_get32(p + RDCH_LG_BYTES) != n ||
        rdch_get32(p + RDCH_LG_REFUSALS)) return 0;
    driver = rdch_get32(p + RDCH_LG_DRIVER);
    if (driver < RDCH_DRV_VXD || driver > RDCH_DRV_TSER) return 0;
    head = rdch_get32(p + RDCH_LG_HEAD_BYTES);
    ring = rdch_get32(p + RDCH_LG_RING_BYTES);
    if (head > n - RDCH_LG_SIZE || ring != n - RDCH_LG_SIZE - head ||
        rdch_get32(p + RDCH_LG_HEAD_OFFSET) != (head ? RDCH_LG_SIZE : 0) ||
        rdch_get32(p + RDCH_LG_RING_OFFSET) != (ring ? RDCH_LG_SIZE + head : 0)) return 0;
    *level = rdch_get32(p + RDCH_LG_LEVEL);
    return *level <= RDCH_LEVEL_MAX;
}

rdch_u32 cf_export_level(enum cf_export_mode mode)
{
    return mode == CF_EXPORT_LEVEL2 ? RDCH_LEVEL_DIAG : RDCH_LEVEL_NORMAL;
}

int cf_snapshot_request(rdch_u32 caps, rdch_u32 index, rdch_u32 function)
{
    if (!(caps & RDCHCAP_GET_SNAPSHOT)) return 0;
    if (index == RDCH_SN_SCOPE_DRIVER)
        return !function && (caps & RDCHCAP_SNAPSHOT_DETAIL);
    return function >= RDCH_FN_PS2 && function <= RDCH_FN_TOUCHPAD &&
           (function != RDCH_FN_I2CHID || (caps & RDCHCAP_SNAPSHOT_DETAIL));
}

int cf_evidence_after(const struct rdch_evidence *a, const struct rdch_evidence *b)
{
    if (a->route != b->route) return a->route > b->route;
    if (a->route == RDCH_ROUTE_PLATFORM_I2C && a->pci_loc != b->pci_loc)
        return a->pci_loc > b->pci_loc;
    if (a->bus_addr != b->bus_addr) return a->bus_addr > b->bus_addr;
    if ((a->route == RDCH_ROUTE_SMBUS || a->route == RDCH_ROUTE_PS2_TO_SMBUS) &&
        a->pci_loc != b->pci_loc) return a->pci_loc > b->pci_loc;
    return a->index > b->index;
}

int cf_export_log(struct cf_output *o, const rdch_u8 *p, unsigned n,
                  const struct cf_private_paths *paths, enum cf_export_mode mode)
{
    rdch_u32 head, ring, dropped, flags, level;
    int redact;
    static const char empty[] = "No log bytes captured.\r\n";

    if (!cf_log_level(p, n, &level)) return 0;
    head = rdch_get32(p + RDCH_LG_HEAD_BYTES);
    ring = rdch_get32(p + RDCH_LG_RING_BYTES);
    flags = rdch_get32(p + RDCH_LG_FLAGS);
    redact = level < RDCH_LEVEL_DIAG || mode != CF_EXPORT_LEVEL2;
    hex_line(o, "Log flags: ", flags);
    if (flags & RDCH_LG_F_HEAD_FULL) cf_text(o, "Start head full.\r\n");
    if (flags & RDCH_LG_F_FULL) cf_text(o, "Ring full.\r\n");
    dropped = rdch_get32(p + RDCH_LG_DROPPED);
    if (dropped != RDCH_UNKNOWN) number_line(o, "Bytes lost: ", dropped);
    cf_text(o, "Start head\r\n");
    if (head) log_text(o, p + RDCH_LG_SIZE, (unsigned)head, paths, redact, 0);
    else cf_text(o, empty);
    cf_text(o, "Ring (oldest first)\r\n");
    if (ring) log_text(o, p + RDCH_LG_SIZE + head, (unsigned)ring, paths, redact,
                       (flags & RDCH_LG_F_FULL) != 0);
    else cf_text(o, empty);
    return !o->failed;
}

int cf_log(struct cf_output *o, const rdch_u8 *p, unsigned n,
           const struct cf_private_paths *paths)
{
    return cf_export_log(o, p, n, paths, CF_EXPORT_LEVEL2);
}

static int refusal_header(struct cf_output *o, const struct rdch_refusal *r, int current)
{
    cf_text(o, cf_driver(r->id.driver));
    cf_text(o, current ? " (current start)" : " (from an earlier start)");
    if (r->step) {
        cf_text(o, " - Why: ");
        cf_text(o, cf_reason(r->reason));
    } else {
        cf_text(o, " - Refusal cleared.");
    }
    cf_text(o, "\r\n");
    return !o->failed;
}

int cf_refusal_summary(struct cf_output *o, const rdch_u8 *p, unsigned n, int current)
{
    struct rdch_refusal r;
    return rdch_refusal_read(&r, p, n) == RDCH_READ_OK &&
           rdch_get32(p + RDCH_RF_BYTES) == n && refusal_header(o, &r, current);
}

static void record_text(struct cf_output *o, const char *name, const char *text, unsigned n)
{
    unsigned i = 0;
    while (i < n && text[i] >= ' ' && text[i] <= '~') ++i;
    if (!i) return;
    cf_text(o, name);
    cf_bytes(o, text, i);
    cf_text(o, "\r\n");
}

int cf_refusal_decode(struct rdch_refusal *record, const rdch_u8 *p, unsigned n)
{
    return rdch_refusal_read(record, p, n) == RDCH_READ_OK &&
           rdch_get32(p + RDCH_RF_BYTES) == n && !rdch_get32(p + RDCH_RF_RESERVED) &&
           rdch_sn_model_id(p + RDCH_RF_PNP_HID, RDCH_PNP_SIZE) &&
           rdch_sn_model_id(p + RDCH_RF_PNP_CID, RDCH_PNP_SIZE) &&
           rdch_sn_namespace_path(p + RDCH_RF_ACPI_PATH, RDCH_PATH_SIZE);
}

int cf_refusal(struct cf_output *o, const rdch_u8 *p, unsigned n, int current)
{
    static const char *const steps[] = {
        "Cleared", "Setting", "Coexistence", "Platform", "Controller",
        "ACPI", "Resources", "Identify", "Protocol", "Handoff", "Power",
        "System", "Other"
    };
    struct rdch_refusal r;
    unsigned i;
    if (!cf_refusal_decode(&r, p, n)) return 0;
    refusal_header(o, &r, current);
    hex_line(o, "Driver version: ", r.driver_ver);
    number_line(o, "Uptime (ms): ", r.uptime_ms);
    number_line(o, "Function: ", r.id.function);
    number_line(o, "Step: ", r.step);
    if (r.step < sizeof(steps) / sizeof(steps[0])) {
        cf_text(o, steps[r.step]);
        cf_text(o, "\r\n");
    }
    number_line(o, "Reason: ", r.reason);
    hex_line(o, "Status: ", r.status);
    hex_line(o, "Detail: ", r.detail);
    hex_line(o, "Detail 2: ", r.detail2);
    hex_line(o, "Flags: ", r.flags);
    number_line(o, "Attempt: ", r.attempt);
    number_line(o, "Waited (ms): ", r.waited_ms);
    number_line(o, "Wait limit (ms): ", r.wait_limit_ms);
    if (r.id.pci_loc != RDCH_UNKNOWN) hex_line(o, "PCI location: ", r.id.pci_loc);
    if (r.pci_id != RDCH_UNKNOWN) hex_line(o, "PCI id: ", r.pci_id);
    if (r.pci_class != RDCH_UNKNOWN) hex_line(o, "PCI class: ", r.pci_class);
    if (r.bus_speed_khz != RDCH_UNKNOWN) number_line(o, "Bus speed (kHz): ", r.bus_speed_khz);
    if (r.hid_ids != RDCH_UNKNOWN) hex_line(o, "HID ids: ", r.hid_ids);
    if (r.hid_version != RDCH_UNKNOWN) hex_line(o, "HID version: ", r.hid_version);
    if (r.ps2_id != RDCH_UNKNOWN) hex_line(o, "PS/2 id: ", r.ps2_id);
    if (r.acpi_sta != RDCH_UNKNOWN) hex_line(o, "ACPI state: ", r.acpi_sta);
    if (r.id.bus_addr != RDCH_UNKNOWN) hex_line(o, "Bus address: ", r.id.bus_addr);
    if (r.irq_line != RDCH_UNKNOWN) hex_line(o, "Interrupt: ", r.irq_line);
    for (i = 0; i < r.value_count; ++i) {
        rdch_u32 code = r.values[i].code;
        if (code < RDCH_VALUE_I2C_HID || code > RDCH_VALUE_TOUCH_ENABLE ||
            code == RDCH_VALUE_KBC_COMMAND_BYTE) continue;
        cf_text(o, "Evidence value ");
        cf_number(o, r.values[i].code);
        hex_line(o, ": ", r.values[i].value);
    }
    record_text(o, "PNP HID: ", r.id.pnp_hid, sizeof(r.id.pnp_hid));
    record_text(o, "PNP CID: ", r.pnp_cid, sizeof(r.pnp_cid));
    record_text(o, "ACPI path: ", r.id.acpi_path, sizeof(r.id.acpi_path));
    return !o->failed;
}

static int valid_records(const rdch_u8 *p, unsigned n, int query)
{
    /* Match the capture bounds and record layouts in vxddiag.c. */
    unsigned header = query ? 4 : 1, length_byte = query ? 1 : 0;
    unsigned offset = 0, count = 0, len;

    if (query ? n > 2048 : n == 0) return 0;
    while (offset < n) {
        if (n - offset < header) return 0;
        len = p[offset + length_byte];
        if (len > n - offset - header || (!query && (len > 96 || count == 16)))
            return 0;
        offset += header + len;
        ++count;
    }
    return 1;
}

static int valid_block(const struct rdch_snapshot_block *b, rdch_u32 level)
{
    switch (b->type) {
    case RDCH_SN_PS2_ID:
        return b->length == 4;
    case RDCH_SN_PS2_STATE:
        return b->length == 40;
    case RDCH_SN_PS2_8042:
    case RDCH_SN_SMB_HOST:
        return b->length == 12;
    case RDCH_SN_PS2_QUERY:
    case RDCH_SN_SMB_RMI:
    case RDCH_SN_SMB_ELAN:
        return valid_records(b->data, b->length, 1);
    case RDCH_SN_PS2_PACKETS:
    case RDCH_SN_SMB_REPORTS:
        return level >= RDCH_LEVEL_DIAG && valid_records(b->data, b->length, 0);
    default:
        return 1;
    }
}

static void decode_block(struct cf_output *o, const struct rdch_snapshot_block *b)
{
    static const char *const ps2[] = {
        "Protocol: ", "State: ", "Reason: ", "Route: ",
        "X minimum: ", "X maximum: ", "Y minimum: ", "Y maximum: ",
        "X units/mm: ", "Y units/mm: "
    };
    const rdch_u8 *p = b->data;
    unsigned n = (unsigned)b->length, i, len, item;
    switch (b->type) {
    case RDCH_SN_PS2_ID:
        hex_line(o, "Identity: ", rdch_get32(p));
        break;
    case RDCH_SN_PS2_STATE:
        for (i = 0; i < sizeof(ps2) / sizeof(ps2[0]); ++i)
            hex_line(o, ps2[i], rdch_get32(p + i * 4));
        break;
    case RDCH_SN_PS2_8042:
    case RDCH_SN_SMB_HOST:
        if (b->type == RDCH_SN_SMB_HOST) hex_line(o, "Host status: ", rdch_get32(p));
        hex_line(o, b->type == RDCH_SN_PS2_8042 ? "8042 status byte: " : "Host configuration: ",
                 rdch_get32(p + 4));
        hex_line(o, b->type == RDCH_SN_PS2_8042 ? "Aux interrupt evidence: " : "Host notify: ",
                 rdch_get32(p + 8));
        break;
    case RDCH_SN_PS2_QUERY:
    case RDCH_SN_SMB_ELAN:
    case RDCH_SN_SMB_RMI:
        for (i = 0; i < n; i += 4 + len) {
            len = p[i + 1];
            cf_text(o, "Operation ");
            cf_number(o, p[i]);
            cf_text(o, ", address ");
            cf_hex(o, rdch_get16(p + i + 2), 4);
            cf_text(o, "\r\n");
            cf_dump(o, p + i + 4, len);
        }
        break;
    case RDCH_SN_PS2_PACKETS:
    case RDCH_SN_SMB_REPORTS:
        for (i = 0, item = 1; i < n; i += 1 + len) {
            len = p[i];
            number_line(o, "Report ", item++);
            cf_dump(o, p + i + 1, len);
        }
        break;
    }
}

static void snapshot_text(void *context, const char *bytes, unsigned length)
{
    cf_bytes(context, bytes, length);
}

int cf_snapshot(struct cf_output *o, const rdch_u8 *p, unsigned n,
                rdch_u32 driver, rdch_u32 function, rdch_u32 index)
{
    static const struct {
        const char *label;
        rdch_u32 function;
    } known[] = {
        { NULL, 0 },
        { "PS/2 identify", RDCH_FN_PS2 },
        { "PS/2 queries", RDCH_FN_PS2 },
        { "8042 state", RDCH_FN_PS2 },
        { "PS/2 protocol state", RDCH_FN_PS2 },
        { "PS/2 packets", RDCH_FN_PS2 },
        { "SMBus RMI4 queries", RDCH_FN_SMBUS },
        { "SMBus ELAN queries", RDCH_FN_SMBUS },
        { "SMBus host state", RDCH_FN_SMBUS },
        { "SMBus reports", RDCH_FN_SMBUS }
    };
    struct rdch_snapshot s;
    struct rdch_snapshot_block b;
    rdch_u32 size, offset = RDCH_SN_SIZE;

    if (rdch_snapshot_read(&s, p, n, &size) != RDCH_READ_OK ||
        size != n || size <= RDCH_SN_SIZE || s.driver != driver || s.function != function ||
        s.index != index || s.level > RDCH_LEVEL_MAX) return 0;
    while (offset != size) {
        if (rdch_snapshot_next(&b, p, size, &offset) != RDCH_READ_OK) return 0;
        if (b.type && b.type < sizeof(known) / sizeof(known[0]) &&
            (known[b.type].function != function || !valid_block(&b, s.level))) return 0;
    }
    if (!o) return 1;
    cf_text(o, cf_driver(s.driver));
    cf_text(o, "\r\n");
    number_line(o, "Driver device index: ", s.index);
    number_line(o, "Function: ", s.function);
    hex_line(o, "Flags: ", s.flags);
    number_line(o, "Log level: ", s.level);
    if (s.flags & RDCH_SN_F_QUERY_DROPPED) cf_text(o, "Some start queries did not fit.\r\n");
    if (s.flags & RDCH_SN_F_DROPPED) {
        struct rdch_out notes;
        rdch_out_init(&notes, snapshot_text, o, RDCH_OUT_DEVICE_CAP);
        rdch_snapshot_drop_notes(&notes, &s);
    }
    if (s.level < RDCH_LEVEL_DIAG) cf_text(o, withheld);
    offset = RDCH_SN_SIZE;
    while (offset != size && !o->failed) {
        if (rdch_snapshot_next(&b, p, size, &offset) != RDCH_READ_OK) return 0;
        if (!b.type || b.type >= sizeof(known) / sizeof(known[0])) {
            number_line(o, "Skipped unknown block: ", b.type);
            continue;
        }
        cf_text(o, known[b.type].label);
        cf_text(o, "\r\n");
        decode_block(o, &b);
    }
    return !o->failed;
}

static const char device_digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";

void cf_device_number(struct cf_output *o, unsigned number)
{
    if (number >= 36) cf_device_number(o, number / 36);
    cf_bytes(o, device_digits + number % 36, 1);
}

static const char not_kept[] = "not kept by this driver\r\n";

static const char *transport(rdch_u32 route)
{
    switch (route) {
    case RDCH_ROUTE_PS2: return "PS/2";
    case RDCH_ROUTE_SMBUS:
    case RDCH_ROUTE_PS2_TO_SMBUS: return "SMBus";
    case RDCH_ROUTE_PLATFORM_I2C: return "I2C";
    case RDCH_ROUTE_USB: return "USB";
    case RDCH_ROUTE_SERIAL: return "Serial";
    default: return "Unknown transport";
    }
}

static int detail_heading(struct cf_output *o, const char *title, int present)
{
    cf_text(o, title);
    cf_text(o, "\r\n");
    if (!present) cf_text(o, not_kept);
    return present;
}

static void route_path(struct cf_output *o, const BYTE *ports, unsigned depth)
{
    unsigned i;
    for (i = 0; i < depth; ++i) {
        if (i) cf_text(o, ".");
        cf_number(o, ports[i]);
    }
    cf_text(o, "\r\n");
}

void cf_usb_route_text(struct cf_output *o, const struct cf_usb_route *route)
{
    static const char *const speed[] = {NULL, "low speed", "full speed", "high speed", "non-low speed"};
    cf_text(o, "Port path: ");
    if (route && route->depth) route_path(o, route->ports, route->depth);
    else cf_text(o, "not read on this system\r\n");
    cf_text(o, "Parent hub: ");
    if (route && route->depth == 1) cf_text(o, "Root hub\r\n");
    else if (route && route->depth > 1) route_path(o, route->ports, route->depth - 1);
    else cf_text(o, "not read on this system\r\n");
    cf_text(o, "Host controller: ");
    if (route && route->pci_model) {
        cf_hex(o, route->pci_vendor, 4);
        cf_text(o, ":");
        cf_hex(o, route->pci_device, 4);
        cf_text(o, "\r\n");
    } else cf_text(o, "not read on this system\r\n");
    cf_text(o, "Controller service: ");
    cf_text(o, route && *route->service ? route->service : "not read on this system");
    cf_text(o, "\r\n");
    cf_text(o, "Windows USB location: ");
    cf_text(o, route && *route->location ? route->location : "not read on this system");
    cf_text(o, "\r\n");
    cf_text(o, "PCI location: ");
    if (route && route->pci_address)
        cf_hex(o, ((DWORD)route->bus << 8) | (route->device << 3) | route->function, 8);
    else cf_text(o, "not read on this system");
    cf_text(o, "\r\n");
    cf_text(o, "USB speed: ");
    cf_text(o, route && route->speed && route->speed < sizeof speed / sizeof speed[0] ?
               speed[route->speed] : "not read on this system");
    cf_text(o, "\r\n");
}

static void identity_text(struct cf_output *o, const struct rdch_snapshot_block *b,
                          const struct cf_usb_route *route)
{
    const rdch_u8 *p = b->data + RDCH_SN_ID_ROUTE_DATA;
    unsigned route_size = 0;
    switch (rdch_get32(b->data)) {
    case RDCH_ROUTE_USB:
        hex_line(o, "VID: ", rdch_get16(p + RDCH_SN_ID_USB_VID));
        hex_line(o, "PID: ", rdch_get16(p + RDCH_SN_ID_USB_PID));
        hex_line(o, "bcdDevice: ", rdch_get16(p + RDCH_SN_ID_USB_BCD));
        number_line(o, "Interface: ", p[RDCH_SN_ID_USB_INTERFACE]);
        hex_line(o, "Class: ", p[RDCH_SN_ID_USB_CLASS]);
        hex_line(o, "Subclass: ", p[RDCH_SN_ID_USB_SUBCLASS]);
        hex_line(o, "Protocol: ", p[RDCH_SN_ID_USB_PROTOCOL]);
        cf_text(o, "USB route\r\n");
        if (route) cf_usb_route_text(o, route);
        else cf_text(o, "not read on this system\r\n");
        route_size = RDCH_SN_ID_USB_SIZE;
        break;
    case RDCH_ROUTE_PLATFORM_I2C:
        hex_line(o, "Bus address: ", rdch_get16(p + RDCH_SN_ID_I2C_ADDRESS));
        number_line(o, "Speed (kHz): ", rdch_get32(p + RDCH_SN_ID_I2C_SPEED));
        hex_line(o, "HID descriptor register: ", rdch_get16(p + RDCH_SN_ID_I2C_REGISTER));
        route_size = 8;
        break;
    case RDCH_ROUTE_SMBUS:
    case RDCH_ROUTE_PS2_TO_SMBUS:
        hex_line(o, "Bus address: ", rdch_get16(p + RDCH_SN_ID_SMB_ADDRESS));
        hex_line(o, "PCI location: ", rdch_get32(p + RDCH_SN_ID_SMB_PCI));
        route_size = 6;
        break;
    case RDCH_ROUTE_SERIAL:
        hex_line(o, "Port base: ", rdch_get16(p + RDCH_SN_ID_SERIAL_PORT));
        number_line(o, "Interrupt: ", p[RDCH_SN_ID_SERIAL_IRQ]);
        number_line(o, "Baud: ", rdch_get32(p + RDCH_SN_ID_SERIAL_BAUD));
        number_line(o, "Data bits: ", p[RDCH_SN_ID_SERIAL_BITS]);
        number_line(o, "Parity: ", p[RDCH_SN_ID_SERIAL_PARITY]);
        number_line(o, "Stop bits: ", p[RDCH_SN_ID_SERIAL_STOP]);
        route_size = 10;
        break;
    }
    p += route_size;
    record_text(o, "_HID: ", (const char *)p + RDCH_SN_ID_ACPI_HID, 16);
    record_text(o, "_CID: ", (const char *)p + RDCH_SN_ID_ACPI_CID, 16);
    record_text(o, "_CID: ", (const char *)p + RDCH_SN_ID_ACPI_CID + 16, 16);
    hex_line(o, "ACPI state: ", rdch_get32(p + RDCH_SN_ID_ACPI_STA));
    record_text(o, "ACPI path: ", (const char *)p + RDCH_SN_ID_ACPI_PATH, 48);
}

static void detail_words(struct cf_output *o, const rdch_u8 *p,
                         const char *const *labels, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i) hex_line(o, labels[i], rdch_get32(p + i * 4));
}

static void binding_text(struct cf_output *o, const rdch_u8 *p)
{
    static const char *const words[] = {
        "Mode: ", "Usage page: ", "Usage: ", "Report ID: ", "Read buffer: ",
        "Longest input report: ", "Contacts: ", "Contacts served: "
    };
    static const char *const fields[] = {
        "Tip", "In Range", "Contact id", "X", "Y", "Width", "Height", "Pressure",
        "Contact Count", "Scan Time", "Buttons"
    };
    unsigned i;
    detail_words(o, p, words, sizeof words / sizeof words[0]);
    p += RDCH_SN_BIND_FIELDS;
    for (i = 0; i < sizeof fields / sizeof fields[0]; ++i, p += RDCH_SN_BIND_FIELD_SIZE) {
        if (!rdch_get16(p + RDCH_SN_BIND_FIELD_BITS)) continue;
        cf_text(o, fields[i]);
        cf_text(o, ", bit offset ");
        cf_number(o, rdch_get16(p + RDCH_SN_BIND_FIELD_OFFSET));
        number_line(o, ", bits ", rdch_get16(p + RDCH_SN_BIND_FIELD_BITS));
    }
    number_line(o, "Ignored collections: ", rdch_get32(p));
}

/* Record 0030 section 5.3. rdch_sn_block_read has checked that each text ends in a NUL. */
static void profile_text(struct cf_output *o, const rdch_u8 *p)
{
    static const char *const sends[] = {
        "Unknown", "HID reports", "Vendor packets", "Vendor packets on bulk pipes"
    };
    static const char *const counters[] = {
        "Packets with a frame: ", "Packets dropped: ", "Frames lost: ",
        "Failed acknowledgements: "
    };
    unsigned transport = p[RDCH_SN_PROF_TRANSPORT], scope = rdch_get16(p + RDCH_SN_PROF_MI);
    hex_line(o, "VID: ", rdch_get16(p + RDCH_SN_PROF_VID));
    hex_line(o, "PID: ", rdch_get16(p + RDCH_SN_PROF_PID));
    cf_text(o, "Row interface: ");
    if (scope == 0xFFFF) cf_text(o, "whole device");
    else if (scope == 0xFFFE) cf_text(o, "any");
    else cf_number(o, scope);
    cf_text(o, "\r\nRow interface class: ");
    if (rdch_get16(p + RDCH_SN_PROF_CLASS) == 0xFFFF) cf_text(o, "any");
    else cf_hex(o, rdch_get16(p + RDCH_SN_PROF_CLASS), 2);
    cf_text(o, "\r\nInterface: ");
    if (p[RDCH_SN_PROF_FLAGS] & RDCH_SN_PROF_F_NODE) cf_text(o, "unknown");
    else if (p[RDCH_SN_PROF_FLAGS] & RDCH_SN_PROF_F_WHOLE) cf_text(o, "whole device");
    else cf_number(o, p[RDCH_SN_PROF_NODE_MI]);
    cf_text(o, "\r\nInterface class: ");
    if (!(p[RDCH_SN_PROF_FLAGS] & RDCH_SN_PROF_F_CLASS)) cf_text(o, "unknown");
    else cf_hex(o, p[RDCH_SN_PROF_NODE_CLASS], 2);
    cf_text(o, "\r\nDevice sends: ");
    cf_text(o, sends[transport < 4 ? transport : 0]);
    cf_text(o, "\r\nDecoder: ");
    cf_text(o, (const char *)p + RDCH_SN_PROF_DECODER);
    cf_text(o, "\r\nStart program: ");
    cf_text(o, (const char *)p + RDCH_SN_PROF_START);
    cf_text(o, "\r\n");
    hex_line(o, "Quirks: ", rdch_get32(p + RDCH_SN_PROF_QUIRKS));
    cf_text(o, "Source: ");
    cf_text(o, (const char *)p + RDCH_SN_PROF_SOURCE);
    cf_text(o, "\r\n");
    if (p[RDCH_SN_PROF_FLAGS] & RDCH_SN_PROF_F_DEFAULT)
        cf_text(o, "No profile row names this device; the default profile is used.\r\n");
    if (p[RDCH_SN_PROF_FLAGS] & RDCH_SN_PROF_F_TEST) cf_text(o, "A test-only profile row.\r\n");
    if (transport < 2) return;
    detail_words(o, p + RDCH_SN_PROF_PACKETS, counters, sizeof counters / sizeof counters[0]);
    if (p[RDCH_SN_PROF_FIRMWARE]) {
        cf_text(o, "Controller firmware: ");
        cf_number(o, p[RDCH_SN_PROF_FIRMWARE + 1]);
        cf_text(o, ".");
        cf_number(o, p[RDCH_SN_PROF_FIRMWARE + 2]);
        cf_text(o, "\r\n");
    }
}

static void bounded_descriptor(void *context, const char *bytes, unsigned n)
{
    rdch_out_bytes(context, bytes, n);
}

static int descriptor_text(struct rdch_out *device, struct rdch_hid *hid,
                            const struct rdch_snapshot_block *b,
                            const struct rdch_usb_input *input,
                            const struct rdch_snapshot_block *binding,
                            const struct rdch_snapshot_block *features)
{
    struct rdch_out descriptor;
    struct rdch_out *limit = &descriptor;
    const rdch_u8 *p = b->data;
    unsigned n = (unsigned)b->length - RDCH_SN_DESC_DATA;
    rdch_u32 flags = rdch_get32(p + RDCH_SN_DESC_FLAGS);
    rdch_u32 declared = rdch_get32(p + RDCH_SN_DESC_DECLARED);
    rdch_out_init(limit, bounded_descriptor, device, RDCH_OUT_DESCRIPTOR_CAP);
    rdch_out_text(limit, "Length as read: ");
    rdch_out_number(limit, n);
    rdch_out_text(limit, "\r\nDeclared length: ");
    rdch_out_number(limit, declared);
    rdch_out_text(limit, "\r\n");
    if (flags & RDCH_SN_DESC_NOW) rdch_out_text(limit, "read now, not at start\r\n");
    if (flags & RDCH_SN_DESC_FAILED) {
        rdch_out_text(limit, "Descriptor read status: ");
        rdch_out_hex(limit, rdch_get32(p + RDCH_SN_DESC_STATUS), 8);
        rdch_out_text(limit, "\r\n");
    }
    rdch_out_dump(limit, p + RDCH_SN_DESC_DATA, n, 0);
    rdch_hid_dump(limit, hid, p + RDCH_SN_DESC_DATA, n);
    rdch_findings(limit, hid, n, declared, flags, input, binding, features);
    return !limit->cut;
}

static int descriptor_parts(struct cf_output *o, struct rdch_out *limit,
                             const struct rdch_snapshot_block *b, rdch_u32 route)
{
    static const char *const hid_fields[] = {
        "Length: ", "bcdVersion: ", "Report descriptor length: ",
        "Report descriptor register: ", "Input register: ", "Maximum input length: ",
        "Output register: ", "Maximum output length: ", "Command register: ",
        "Data register: ", "VID: ", "PID: ", "bcdDevice: "
    };
    struct rdch_usb *usb;
    struct rdch_hid *hid;
    int ok;
    struct rdch_usb_input input = {0, 0, 0};
    const struct rdch_snapshot_block *cfg = &b[RDCH_SN_USB_CONFIG];
    const struct rdch_snapshot_block *dev = &b[RDCH_SN_USB_DEVICE];
    const struct rdch_snapshot_block *desc = &b[RDCH_SN_HID_DESC];
    unsigned i;
    if (route == RDCH_ROUTE_USB && detail_heading(o, "USB descriptors", cfg->data || dev->data)) {
        if (!dev->data) detail_heading(o, "USB device descriptor", 0);
        if (!cfg->data) detail_heading(o, "USB configuration descriptor", 0);
        usb = GlobalAlloc(GMEM_FIXED, sizeof *usb);
        if (!usb) return 0;
        rdch_usb_dump(limit, usb, dev->data, (unsigned)dev->length,
                      cfg->data ? cfg->data + RDCH_SN_CFG_DATA : NULL,
                      cfg->data ? (unsigned)cfg->length - RDCH_SN_CFG_DATA : 0,
                      cfg->data ? (unsigned)rdch_get32(cfg->data + RDCH_SN_CFG_FLAGS) : 0);
        rdch_usb_select(usb, &input, &b[RDCH_SN_IDENTITY]);
        GlobalFree(usb);
    }
    if (route == RDCH_ROUTE_PLATFORM_I2C && detail_heading(o, "HID descriptor", desc->data != NULL)) {
        for (i = 0; i < sizeof hid_fields / sizeof hid_fields[0]; ++i)
            hex_line(o, hid_fields[i], rdch_get16(desc->data + i * 2));
        rdch_out_dump(limit, desc->data, (unsigned)desc->length, 0);
        input.report_length = rdch_get16(desc->data + 4);
    }
    if ((route == RDCH_ROUTE_USB || route == RDCH_ROUTE_PLATFORM_I2C ||
         b[RDCH_SN_REPORT_DESC].data) &&
        detail_heading(o, "Report descriptor", b[RDCH_SN_REPORT_DESC].data != NULL)) {
        hid = GlobalAlloc(GMEM_FIXED, sizeof *hid);
        if (!hid) return 0;
        ok = descriptor_text(limit, hid, &b[RDCH_SN_REPORT_DESC], &input,
                             &b[RDCH_SN_BINDING], &b[RDCH_SN_FEATURES]);
        GlobalFree(hid);
        return ok;
    }
    return 1;
}

int cf_refused_detail(struct cf_output *dest, const struct rdch_snapshot_block *ref)
{
    struct rdch_out limit;
    struct cf_output body = { bounded_write, NULL, 0 };
    struct rdch_snapshot_block b[RDCH_SN_TYPE_LAST + 1] = {{0, 0, NULL}}, item;
    rdch_u32 offset = RDCH_SN_REF_BLOCKS, route = 0;
    if (rdch_sn_block_read(ref, RDCH_SN_REFUSED_START) != RDCH_READ_OK) return 0;
    while (offset < ref->length) {
        item.type = rdch_get32(ref->data + offset);
        item.length = rdch_get32(ref->data + offset + 4);
        item.data = ref->data + offset + RDCH_SN_BLOCK_SIZE;
        b[item.type] = item;
        offset += RDCH_SN_BLOCK_SIZE + item.length;
    }
    body.context = &limit;
    rdch_out_init(&limit, snapshot_text, dest, RDCH_OUT_DEVICE_CAP);
    detail_heading(&body, "Refused start", 1);
    number_line(&body, "Step: ", rdch_get32(ref->data + RDCH_SN_REF_STEP));
    number_line(&body, "Reason: ", rdch_get32(ref->data + RDCH_SN_REF_REASON));
    hex_line(&body, "Detail: ", rdch_get32(ref->data + RDCH_SN_REF_DETAIL));
    hex_line(&body, "Detail 2: ", rdch_get32(ref->data + RDCH_SN_REF_DETAIL2));
    number_line(&body, "Uptime (ms): ", rdch_get32(ref->data + RDCH_SN_REF_UPTIME));
    if (detail_heading(&body, "Identity", b[RDCH_SN_IDENTITY].data != NULL)) {
        route = rdch_get32(b[RDCH_SN_IDENTITY].data);
        identity_text(&body, &b[RDCH_SN_IDENTITY], NULL);
    }
    return descriptor_parts(&body, &limit, b, route) && !limit.cut && !dest->failed;
}

int cf_device_detail(struct cf_output *dest, unsigned number, rdch_u32 driver,
                     rdch_u32 version, const struct rdch_evidence *e,
                     const rdch_u8 *bytes, unsigned n, rdch_u32 needed, const struct cf_usb_route *usb_route)
{
    static const char *const transfer[] = {
        "Transfers completed: ", "Reports delivered: ", "Short transfers: ",
        "Long transfers: ", "Unknown report IDs: ", "Read failures: ",
        "Last failure status: ", "Longest transfer: "
    };
    static const char *const serial[] = {
        "Protocol: ", "Stream check: ", "Bytes: ", "Frames: ",
        "Framing errors: ", "Resynchronisations: "
    };
    struct rdch_out limit;
    struct cf_output body = { bounded_write, NULL, 0 };
    struct cf_output *o = &body;
    struct rdch_snapshot s = {0, 0, 0, 0, 0};
    struct rdch_snapshot_block b[RDCH_SN_TYPE_LAST + 1] = {{0, 0, NULL}}, block;
    struct rdch_hid *hid;
    rdch_u32 offset = RDCH_SN_SIZE, size, route = e->route;
    const rdch_u8 *p;
    unsigned i, len;
    int good = bytes && cf_snapshot(NULL, bytes, n, driver, e->function, e->index);
    if (good) {
        rdch_snapshot_read(&s, bytes, n, &size);
        while (offset < size && rdch_snapshot_next(&block, bytes, size, &offset) == RDCH_READ_OK)
            if (block.type && block.type <= RDCH_SN_TYPE_LAST &&
                rdch_sn_block_read(&block, block.type) == RDCH_READ_OK) b[block.type] = block;
        if (b[RDCH_SN_IDENTITY].data) route = rdch_get32(b[RDCH_SN_IDENTITY].data);
    }
    body.context = &limit;
    rdch_out_init(&limit, snapshot_text, dest, RDCH_OUT_DEVICE_CAP);
    cf_text(o, "Device ");
    cf_device_number(o, number);
    cf_text(o, ": ");
    cf_text(o, cf_driver(driver));
    cf_text(o, " index ");
    cf_number(o, e->index);
    cf_text(o, ", ");
    cf_text(o, transport(route));
    cf_text(o, "\r\n");
    if (!good) {
        if (needed) {
            number_line(o, "Function: ", e->function);
            cf_text(o, "Incomplete: the snapshot needs ");
            cf_number(o, needed);
            cf_text(o, " bytes.\r\n");
        } else cf_text(o, not_kept);
    }
    if (detail_heading(o, "Identity", b[RDCH_SN_IDENTITY].data != NULL)) {
        identity_text(o, &b[RDCH_SN_IDENTITY], usb_route);
        hex_line(o, "PCI id: ", e->pci_id);
        if (route == RDCH_ROUTE_PS2) {
            hex_line(o, "Port: ", e->bus_addr);
            hex_line(o, "Interrupt: ", e->irq_line);
        }
        if (route == RDCH_ROUTE_PLATFORM_I2C) hex_line(o, "PCI location: ", e->pci_loc);
        if (e->companion && e->companion != RDCH_UNKNOWN) {
            number_line(o, "Companion: ", e->companion);
            hex_line(o, "Companion address: ", e->companion_addr);
            hex_line(o, "Companion PCI location: ", e->companion_pci);
        }
    }
    detail_heading(o, "Binding", 1);
    hex_line(o, "Version: ", version);
    number_line(o, "State: ", e->state);
    if (e->reason) {
        cf_text(o, "Why: ");
        cf_text(o, cf_reason(e->reason));
        cf_text(o, "\r\n");
    }
    if (b[RDCH_SN_BINDING].data) binding_text(o, b[RDCH_SN_BINDING].data);
    else cf_text(o, not_kept);
    if (b[RDCH_SN_PROFILE].data) {
        detail_heading(o, "Profile", 1);
        profile_text(o, b[RDCH_SN_PROFILE].data);
    }
    if (!descriptor_parts(o, &limit, b, route)) good = 0;
    if ((route == RDCH_ROUTE_USB || b[RDCH_SN_PRESENTED_DESC].data) &&
        detail_heading(o, "Presented descriptor", b[RDCH_SN_PRESENTED_DESC].data != NULL)) {
        hid = GlobalAlloc(GMEM_FIXED, sizeof *hid);
        if (!hid) good = 0;
        else {
            if (!descriptor_text(&limit, hid, &b[RDCH_SN_PRESENTED_DESC], NULL, NULL, NULL)) good = 0;
            GlobalFree(hid);
        }
    }
    if ((route == RDCH_ROUTE_USB || route == RDCH_ROUTE_PLATFORM_I2C) &&
        detail_heading(o, "Features read at start", b[RDCH_SN_FEATURES].data != NULL)) {
        p = b[RDCH_SN_FEATURES].data;
        for (i = 0; i < b[RDCH_SN_FEATURES].length; i += RDCH_SN_FEAT_DATA + len) {
            p = b[RDCH_SN_FEATURES].data + i;
            len = p[RDCH_SN_FEAT_LENGTH];
            number_line(o, "Report ID: ", p[RDCH_SN_FEAT_ID]);
            hex_line(o, "Usage page: ", rdch_get16(p + RDCH_SN_FEAT_PAGE));
            hex_line(o, "Usage: ", rdch_get16(p + RDCH_SN_FEAT_USAGE));
            hex_line(o, "Status: ", rdch_get32(p + RDCH_SN_FEAT_STATUS));
            number_line(o, "Length: ", len);
            rdch_out_dump(&limit, p + RDCH_SN_FEAT_DATA, len, 0);
        }
    }
    if ((route == RDCH_ROUTE_PS2 || route == RDCH_ROUTE_SMBUS ||
         route == RDCH_ROUTE_PS2_TO_SMBUS || route == RDCH_ROUTE_SERIAL) &&
        detail_heading(o, "Protocol state", b[1].data || b[2].data || b[3].data ||
                       b[4].data || b[6].data || b[7].data || b[8].data || b[19].data)) {
        static const char *const names[] = {
            NULL, "PS/2 identify", "PS/2 queries", "8042 state", "PS/2 protocol state",
            NULL, "SMBus RMI4 queries", "SMBus ELAN queries", "SMBus host state"
        };
        for (i = RDCH_SN_PS2_ID; i <= RDCH_SN_SMB_HOST; ++i)
            if (names[i] && b[i].data) {
                detail_heading(o, names[i], 1);
                decode_block(o, &b[i]);
            }
        if (b[RDCH_SN_SERIAL].data)
            detail_words(o, b[RDCH_SN_SERIAL].data, serial, sizeof serial / sizeof serial[0]);
    }
    if ((route == RDCH_ROUTE_USB || route == RDCH_ROUTE_PLATFORM_I2C || route == RDCH_ROUTE_SERIAL) &&
        detail_heading(o, "Transfers", b[RDCH_SN_TRANSFER].data != NULL))
        detail_words(o, b[RDCH_SN_TRANSFER].data, transfer, sizeof transfer / sizeof transfer[0]);
    if ((e->function == RDCH_FN_USB_TOUCH || e->function == RDCH_FN_SERIAL_TOUCH ||
         e->protocol == RDCH_PROTOCOL_I2C_TOUCHSCREEN || e->protocol == RDCH_PROTOCOL_I2C_PEN ||
         b[RDCH_SN_CALIB].data) &&
        detail_heading(o, "Calibration in force", b[RDCH_SN_CALIB].data != NULL)) {
        p = b[RDCH_SN_CALIB].data;
        number_line(o, "Mode: ", rdch_get32(p + RDCH_SN_CAL_MODE));
        number_line(o, "Points: ", rdch_get32(p + RDCH_SN_CAL_POINTS));
        number_line(o, "Rotation: ", rdch_get32(p + RDCH_SN_CAL_ROTATION));
        hex_line(o, "Flags: ", rdch_get32(p + RDCH_SN_CAL_FLAGS));
        cf_text(o, rdch_get32(p + RDCH_SN_CAL_FLAGS) & RDCH_SN_CAL_CRC_VALID ?
                "CRC valid\r\n" : "CRC not valid\r\n");
        i = RDCH_SN_CAL_TERMS;
        len = b[RDCH_SN_CALIB].length;
        if (len == RDCH_SN_CAL_STORE_SIZE) {
            rdch_u32 mode = rdch_get32(p + RDCH_SN_CAL_MODE);
            i = RDCH_SN_CAL_STORE_TERMS;
            if (mode == 4) {
                for (len = i + 16; i < len; i += 2)
                    hex_line(o, "Fit term: ", rdch_get16(p + i));
                hex_line(o, "Flags: ", rdch_get32(p + i));
            } else len = i + (mode == 2 ? 24 : 0);
        }
        for (; i < len; i += 4) hex_line(o, "Fit term: ", rdch_get32(p + i));
    }
    if (!bytes) detail_heading(o, "Reports", 0);
    else if (s.flags & RDCH_SN_F_ORDINARY) {
        detail_heading(o, "Reports", 1);
        cf_text(o, "Reports are not saved in this file.\r\n");
    } else if (s.level < RDCH_LEVEL_DIAG) {
        detail_heading(o, "Reports", 1);
        cf_text(o, withheld);
    } else if (detail_heading(o, "Reports", b[5].data || b[9].data || b[25].data)) {
        if (b[5].data) decode_block(o, &b[5]);
        if (b[9].data) decode_block(o, &b[9]);
        for (i = 0; i < b[25].length; i += RDCH_SN_REPORT_DATA + len) {
            p = b[25].data + i;
            len = rdch_get16(p + RDCH_SN_REPORT_LENGTH);
            rdch_out_dump(&limit, p + RDCH_SN_REPORT_DATA, len, 0);
        }
    }
    if (s.flags & RDCH_SN_F_QUERY_DROPPED) cf_text(o, "Some start queries did not fit.\r\n");
    rdch_snapshot_drop_notes(&limit, &s);
    return good && !needed && !limit.cut && !dest->failed;
}

int cf_snapshot_base(char *base, unsigned month, unsigned day, unsigned hour,
                     unsigned minute, cf_reserve_fn reserve, void *ctx)
{
    char suffix;
    int result;

    if (!month || month > 12 || !day || day > 31 || hour > 23 || minute > 59)
        return 0;
    base[0] = "0123456789ABC"[month];
    base[1] = (char)('0' + day / 10);
    base[2] = (char)('0' + day % 10);
    base[3] = (char)('0' + hour / 10);
    base[4] = (char)('0' + hour % 10);
    base[5] = (char)('0' + minute / 10);
    base[6] = (char)('0' + minute % 10);
    base[8] = 0;
    for (suffix = 'A'; suffix <= 'Z'; ++suffix) {
        base[7] = suffix;
        result = reserve(ctx, base);
        if (result) return result > 0;
    }
    return 0;
}

int cf_snapshot_name(char *name, const char *base, unsigned index, int raw)
{
    unsigned i;
    if (index >= 36) return 0;
    for (i = 0; i < 8; ++i) {
        if (!base[i]) return 0;
        name[i] = base[i];
    }
    if (base[i]) return 0;
    name[8] = '.';
    name[9] = raw ? 'R' : 'S';
    name[10] = device_digits[index];
    name[11] = 0;
    return 1;
}

void cf_snapshot_settings_name(char *name, const char *base)
{
    const char *fixed = "RDCHSET.TXT";
    if (base) {
        while (*base) *name++ = *base++;
        fixed = ".SET";
    }
    while ((*name++ = *fixed++) != 0) {}
}

int cf_snapshot_set_available(const char *base, cf_exists_fn exists, void *ctx)
{
    char name[13];
    unsigned i, raw;
    int found;

    cf_snapshot_settings_name(name, base);
    found = exists(ctx, name);
    if (found) return found < 0 ? -1 : 0;
    for (i = 0; i < 36; ++i) {
        for (raw = 0; raw < 2; ++raw) {
            if (!cf_snapshot_name(name, base, i, raw)) return -1;
            found = exists(ctx, name);
            if (found) return found < 0 ? -1 : 0;
        }
    }
    return 1;
}
