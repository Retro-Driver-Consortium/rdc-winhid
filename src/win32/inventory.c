/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "client.h"
#include "hosted.h"
#include "../core/diag/rptout.h"
#include "reportpnp.h"

/* SetupAPI class property number from the Windows 7 WDK. */
#ifndef SPCRP_UPPERFILTERS
#define SPCRP_UPPERFILTERS 0x00000011UL
#endif

static void field(struct cf_output *o, const char *name, const char *s, unsigned n)
{
    unsigned i = 0;
    while (i < n && s[i]) ++i;
    if (!i) return;
    cf_text(o, name);
    cf_private_text(o, s, i, &app.privacy);
}

static void status_field(struct cf_output *o, const char *name, DWORD status)
{
    cf_text(o, name);
    cf_hex(o, status, 8);
}

static void filters(struct cf_output *o, const char *s, DWORD n)
{
    DWORD i = 0, end;
    while (i < n && s[i]) {
        for (end = i; end < n && s[end]; ++end) {}
        field(o, " - upper filter: ", s + i, end - i);
        if (end == n) break;
        i = end + 1;
    }
}

static int prefix(const char *name, const char *start)
{
    char text[24];
    unsigned i, n = lstrlenA(start);
    if (n >= sizeof(text)) return 0;
    for (i = 0; i < n; ++i) {
        if (!name[i]) return 0;
        text[i] = name[i];
    }
    text[i] = 0;
    return lstrcmpiA(text, start) == 0;
}

static int device_class(const char *name)
{
    return lstrcmpiA(name, "Mouse") == 0 || lstrcmpiA(name, "Keyboard") == 0 ||
           lstrcmpiA(name, "HIDClass") == 0 || lstrcmpiA(name, "HID") == 0;
}

/* Windows 2000 can leave the class name unset on a device that has a class
 * GUID: its own i8042prt keyboard and mouse are such devices. */
static const char *class_from_guid(const GUID *guid)
{
    static const GUID input[] = {
        { 0x4d36e96f, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } },
        { 0x4d36e96b, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } },
        { 0x745a17a0, 0x74d3, 0x11d0, { 0xb6, 0xfe, 0x00, 0xa0, 0xc9, 0x0f, 0x57, 0xda } }
    };
    static const char *const names[] = { "Mouse", "Keyboard", "HIDClass" };
    unsigned i, j;
    const BYTE *a = (const BYTE *)guid, *b;
    for (i = 0; i < sizeof(input) / sizeof(input[0]); ++i) {
        b = (const BYTE *)&input[i];
        for (j = 0; j < sizeof(GUID) && a[j] == b[j]; ++j) {}
        if (j == sizeof(GUID)) return names[i];
    }
    return "";
}

static int hex_digit(int c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

static int smbus_id(const char *id, DWORD size)
{
    static const char class_id[] = "PCI\\CC_0C05";
    const unsigned len = sizeof(class_id) - 1;
    return (size == len || (size == len + 2 && hex_digit(id[len]) &&
           hex_digit(id[len + 1]))) && prefix(id, class_id);
}

static int i2c_id(const char *id, DWORD size)
{
    if (size > 5 && prefix(id, "ACPI\\")) {
        id += 5;
        size -= 5;
    }
    if (size && id[0] == '*') {
        ++id;
        --size;
    }
    return (size == 7 && prefix(id, "PNP0C50")) ||
           (size == 8 && prefix(id, "ACPI0C50"));
}

static int optional_value(LONG rc, int *ok)
{
    if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND) *ok = 0;
    return rc == ERROR_SUCCESS;
}

static int inventory_text(HKEY key, const char *name, char *text, DWORD size, int *ok)
{
    LONG rc = cf_reg_text_result(key, name, text, size);
    if (size) text[size - 1] = 0;
    return optional_value(rc, ok);
}

enum id_routes { ID_SMBUS = 1, ID_I2C = 2 };

static int registry_ids(HKEY key, const char *value, char *primary, DWORD capacity, int *ok)
{
    /* Keep a terminator beyond the bytes the registry can write. */
    char local[513], *ids = local;
    DWORD type, buffer_capacity = sizeof(local) - 1, size = buffer_capacity, at, end, last;
    LONG rc = RegQueryValueExA(key, value, NULL, &type, (BYTE *)ids, &size);
    int routes = 0;

    if (rc == ERROR_MORE_DATA && size > buffer_capacity && size != (DWORD)-1) {
        buffer_capacity = size;
        ids = GlobalAlloc(GMEM_FIXED, buffer_capacity + 1);
        if (!ids) {
            *ok = 0;
            return 0;
        }
        rc = RegQueryValueExA(key, value, NULL, &type, (BYTE *)ids, &size);
    }
    ids[buffer_capacity] = 0;
    if (rc == ERROR_SUCCESS && size > buffer_capacity) rc = ERROR_INVALID_DATA;
    if (rc == ERROR_SUCCESS && type != REG_SZ && type != REG_MULTI_SZ &&
        !(primary && type == REG_EXPAND_SZ)) rc = ERROR_INVALID_DATA;
    if (optional_value(rc, ok) && primary && size <= capacity - 2) {
        for (at = 0; at < size && ids[at]; ++at) primary[at] = ids[at];
        primary[at] = 0;
    }
    if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_MULTI_SZ)) {
        /* On 9x a string can hold a comma-separated list of IDs. */
        for (at = 0; at < size && ids[at]; at = end + 1) {
            for (end = at; end < size && ids[end] &&
                 (type == REG_MULTI_SZ || ids[end] != ','); ++end) {}
            last = end;
            if (type == REG_SZ) {
                while (at < last && ids[at] == ' ') ++at;
                while (last > at && ids[last - 1] == ' ') --last;
            }
            if (smbus_id(ids + at, last - at)) routes |= ID_SMBUS;
            if (i2c_id(ids + at, last - at)) routes |= ID_I2C;
            if (end == size || (type == REG_SZ && !ids[end])) break;
        }
    }
    if (ids != local) GlobalFree(ids);
    return routes;
}

static const char *bus(const char *id, const char *service)
{
    if (prefix(id, "ACPI\\PNP0C50") || prefix(id, "ACPI\\ACPI0C50") ||
        prefix(service, "hidi2c") || prefix(service, "rdchidi") ||
        prefix(service, "rdchidc") || prefix(service, "plathidi")) return "I2C HID";
    if (prefix(service, "rdcsmb") || prefix(service, "platsmb")) return "SMBus";
    if (prefix(service, "i8042") || prefix(service, "rdcps2") ||
        prefix(service, "platps2") || prefix(id, "*PNP0F") ||
        prefix(id, "ACPI\\PNP0F") || prefix(id, "ACPI\\PNP03")) return "PS/2";
    if (prefix(service, "rdctouch")) return "USB HID touch screen";
    if (prefix(id, "USB\\") || prefix(service, "hidusb")) return "USB HID";
    if (prefix(service, "rdctser")) return "Serial touch screen";
    return NULL;
}

void (*cf_device_seen)(const struct cf_seen *);

/* The provider of a driver's class key, "" where it has none. */
static void provider_of(const char *class_key, char *out, unsigned size)
{
    /* Windows 95 to Me and NT keep the class keys in different places. */
    const char *classes = app.vxd ? CF_SERVICES "\\Class" :
                                    "SYSTEM\\CurrentControlSet\\Control\\Class";
    char path[CF_PATH];
    HKEY key;
    out[0] = 0;
    if (!cf_join(path, classes, class_key) ||
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    if (!cf_reg_text(key, "ProviderName", out, size)) out[0] = 0;
    out[size - 1] = 0;
    RegCloseKey(key);
}

/* seen, where asked for: 1 and the problem code for a device that is there. */
static int live_status(struct cf_output *o, HKEY live, const char *instance, DWORD *seen)
{
    HKEY node;
    DWORD i, n, status_value, problem_value;
    LONG rc, status = ERROR_FILE_NOT_FOUND, problem = ERROR_FILE_NOT_FOUND;
    char name[256], hardware_key[CF_PATH];
    int found, unreadable = 0, there = 0;

    if (!live) goto unavailable;
    for (i = 0; ; ++i) {
        n = sizeof(name);
        rc = RegEnumKeyExA(live, i, name, &n, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS ||
            RegOpenKeyExA(live, name, 0, KEY_READ, &node) != ERROR_SUCCESS)
            goto unavailable;
        found = cf_reg_text(node, "HardWareKey", hardware_key, sizeof(hardware_key));
        hardware_key[sizeof hardware_key - 1] = 0;
        if (!found || !*hardware_key) {
            unreadable = 1;
            RegCloseKey(node);
            continue;
        }
        found = cf_hardware_key_matches(hardware_key, instance);
        if (found) {
            there = 1;
            status = cf_dword(node, "Status", &status_value);
            problem = cf_dword(node, "Problem", &problem_value);
        }
        RegCloseKey(node);
        if (found) break;
    }
    if ((rc == ERROR_NO_MORE_ITEMS && unreadable) ||
        (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND) ||
        (problem != ERROR_SUCCESS && problem != ERROR_FILE_NOT_FOUND))
        goto unavailable;
    if (seen) {
        /* Working is said only of a device Windows has started (DN_STARTED)
         * and has no problem with (DN_HAS_PROBLEM). */
        *seen = problem == ERROR_SUCCESS && problem_value ? problem_value :
                status == ERROR_SUCCESS && (status_value & 0x408) == 8 ? CF_WORKING :
                (DWORD)CF_STATE_UNKNOWN;
        return there;
    }
    if (status == ERROR_SUCCESS) status_field(o, " - status: ", status_value);
    else cf_text(o, " - status: none");
    if (problem == ERROR_SUCCESS) status_field(o, " - problem: ", problem_value);
    else cf_text(o, " - problem: none");
    return 1;

unavailable:
    if (!seen) cf_text(o, " - status unavailable - problem unavailable");
    return 0;
}

struct inventory_row_text {
    struct inventory_row_text *next;
    unsigned size;
    int cut;
    char hardware[256], location[256], cls[80];
    char text[1];
};

struct row_text {
    char bytes[8192];
    unsigned length;
};

static int row_write(void *context, const void *bytes, unsigned length)
{
    struct row_text *line = context;
    if (length > sizeof line->bytes - line->length) return 0;
    CopyMemory(line->bytes + line->length, bytes, length);
    line->length += length;
    return 1;
}

static int row_compare(const struct inventory_row_text *a, const struct inventory_row_text *b)
{
    int order = lstrcmpiA(a->hardware, b->hardware);
    unsigned i, n;
    if (!order) order = lstrcmpiA(a->location, b->location);
    if (!order) order = lstrcmpiA(a->cls, b->cls);
    if (order) return order;
    n = a->size < b->size ? a->size : b->size;
    for (i = 0; i < n; ++i)
        if (a->text[i] != b->text[i]) return (unsigned char)a->text[i] - (unsigned char)b->text[i];
    return a->size == b->size ? 0 : a->size < b->size ? -1 : 1;
}

static int keep_row(struct inventory_row_text **head, const struct inventory_row_text *key,
                    const struct row_text *line, rdch_u32 *memory)
{
    struct inventory_row_text *row, **where, *tail;
    unsigned size = sizeof *row + line->length;
    row = GlobalAlloc(GMEM_FIXED, size);
    if (!row) return 0;
    CopyMemory(row, key, sizeof *row);
    row->size = line->length;
    CopyMemory(row->text, line->bytes, line->length);
    where = head;
    while (*where && row_compare(*where, row) <= 0) {
        if ((*where)->cut) {
            GlobalFree(row);
            return 1;
        }
        where = &(*where)->next;
    }
    row->next = *where;
    *where = row;
    *memory += size;
    if (*memory <= 1024UL * 1024UL) return 1;
    /* Retain the first excluded row as the upper bound for later inserts. */
    for (where = head, size = 0; (row = *where) != NULL; where = &row->next) {
        size += sizeof *row + row->size;
        if (!row->cut && size <= 1024UL * 1024UL) continue;
        *memory = size - sizeof *row - row->size;
        row->cut = 1;
        tail = row->next;
        row->next = NULL;
        while (tail) {
            row = tail;
            tail = tail->next;
            GlobalFree(row);
        }
        break;
    }
    return 1;
}

static int output_rows(struct cf_output *out, struct inventory_row_text *row)
{
    int ok = 1;
    while (row) {
        struct inventory_row_text *next = row->next;
        if (row->cut) {
            cf_text(out, RDCH_OUT_CUT_NOTE);
            ok = 0;
        } else cf_bytes(out, row->text, row->size);
        GlobalFree(row);
        row = next;
    }
    return ok;
}

static int public_location(char *out, const char *text)
{
    BYTE path[RDCH_SN_PATH_SIZE] = {0};
    unsigned i, j, n = lstrlenA(text);
    if (n && n < sizeof path && *text == '\\') {
        CopyMemory(path, text, n);
        if (rdch_sn_namespace_path(path, sizeof path)) {
            lstrcpyA(out, text);
            return 1;
        }
    }
    if (n == 20 && prefix(text, "Port_#") && prefix(text + 10, ".Hub_#")) {
        for (i = 6; i < 20; ++i) {
            if (i >= 10 && i < 16) continue;
            if (text[i] < '0' || text[i] > '9') return 0;
        }
        lstrcpyA(out, text);
        return 1;
    }
    /* SetupAPI location paths can encode a namespace as ACPI(x)#ACPI(y). */
    for (i = 0, j = 0; prefix(text + i, "ACPI(");) {
        unsigned start = i += 5;
        if (j >= sizeof path - 1) return 0;
        path[j++] = start == 5 ? '\\' : '.';
        while (text[i] && text[i] != ')' && j < sizeof path - 1) path[j++] = text[i++];
        if (text[i] != ')' || i == start) return 0;
        if (!text[++i]) {
            path[j] = 0;
            if (!rdch_sn_namespace_path(path, sizeof path)) return 0;
            lstrcpyA(out, (const char *)path);
            return 1;
        }
        if (text[i++] != '#') return 0;
    }
    return 0;
}

/* The device of an Enum key, for the Devices list: present ones only. */
static void seen_9x(HKEY key, HKEY live, const char *instance, const char *cls,
                    const char *service, int *ok)
{
    static char name[256], desc[256], provider[64], list[512], path[CF_PATH];
    static char loader[64], minidriver[64];
    struct cf_seen seen;
    DWORD problem = 0;
    HKEY driver = NULL;
    int read = 1;
    if (!live_status(NULL, live, instance, &problem)) return;
    if (!inventory_text(key, "FriendlyName", desc, sizeof(desc), ok) || !desc[0])
        if (!inventory_text(key, "DeviceDesc", desc, sizeof(desc), ok)) lstrcpynA(desc, cls, 80);
    cf_zero(list, sizeof list);
    name[0] = provider[0] = loader[0] = minidriver[0] = 0;
    if (inventory_text(key, "Driver", name, sizeof(name), &read) && name[0]) {
        provider_of(name, provider, sizeof provider);
        if (cf_join(path, CF_SERVICES "\\Class", name) &&
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &driver) == ERROR_SUCCESS)
            inventory_text(driver, "UpperFilters", list, sizeof(list) - 2, ok);
        else
            driver = NULL;
    }
    if (!list[0]) inventory_text(key, "UpperFilters", list, sizeof(list) - 2, ok);
    /* Windows 95 to Me have no service: a driver of ours is the DevLoader or
     * the NTMPDriver of the class key, which Setup writes without a provider. */
    if (driver) {
        if (!cf_reg_text(driver, "DevLoader", loader, sizeof(loader) - 1)) loader[0] = 0;
        if (!cf_reg_text(driver, "NTMPDriver", minidriver, sizeof(minidriver) - 1))
            minidriver[0] = 0;
        RegCloseKey(driver);
    }
    seen.name = desc;
    seen.cls = cls;
    seen.service = service;
    seen.provider = provider;
    seen.filters = list;
    seen.loader = loader;
    seen.minidriver = minidriver;
    seen.keyed = name[0] ? 1 : read ? 0 : -1;
    if (!read) *ok = 0;
    seen.state = (int)problem;
    cf_device_seen(&seen);
}

static int enum9x_leaf(struct inventory_row_text **rows, rdch_u32 *memory,
                        HKEY key, HKEY live, const char *instance, const char *device_id)
{
    HKEY driver;
    DWORD cfg;
    char name[256], cls[80], desc[256], service[256], id[256], driver_path[CF_PATH], list[512];
    char loader[256];
    const char *route;
    int ok = 1;
    struct row_text *line;
    struct inventory_row_text sort_key;
    struct cf_output output = {row_write, NULL, 0};
    struct cf_output *o = &output;
    int routes;
    id[0] = 0;
    if (device_id) lstrcpynA(id, device_id, sizeof(id));
    routes = registry_ids(key, "HardwareID", id, sizeof(id), &ok);
    routes |= registry_ids(key, "CompatibleIDs", NULL, 0, &ok);
    inventory_text(key, "Class", cls, sizeof(cls), &ok);
    inventory_text(key, "Service", service, sizeof(service), &ok);
    route = bus(id, service);
    if ((routes & ID_I2C) || i2c_id(id, lstrlenA(id))) route = "I2C HID";
    if (routes & ID_SMBUS) route = "SMBus";
    if (!routes && !device_class(cls) && (!route || lstrcmpA(route, "I2C HID") != 0))
        return ok;
    if (cf_device_seen) {
        seen_9x(key, live, instance, cls, service, &ok);
        return ok;
    }
    line = GlobalAlloc(GMEM_FIXED, sizeof *line);
    if (!line) return 0;
    line->length = 0;
    output.context = line;
    if (!inventory_text(key, "DeviceDesc", desc, sizeof(desc), &ok)) lstrcpyA(desc, cls);
    field(o, "", desc, sizeof(desc));
    field(o, " - ", cls, sizeof(cls));
    if (route) field(o, " - ", route, lstrlenA(route));
    field(o, " - driver: ", service, sizeof(service));
    loader[0] = 0;
    if (inventory_text(key, "Driver", name, sizeof(name), &ok) && name[0]) {
        if (!service[0]) field(o, " - class driver: ", name, sizeof(name));
        if (cf_join(driver_path, CF_SERVICES "\\Class", name) &&
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, driver_path, 0, KEY_READ, &driver) == ERROR_SUCCESS) {
            if (inventory_text(driver, "UpperFilters", list, sizeof(list), &ok))
                filters(o, list, sizeof(list));
            inventory_text(driver, "DevLoader", loader, sizeof(loader), &ok);
            RegCloseKey(driver);
        } else ok = 0;
    }
    if (!live_status(o, live, instance, NULL)) ok = 0;
    if (optional_value(cf_dword(key, "ConfigFlags", &cfg), &ok))
        status_field(o, " - configuration flags: ", cfg);
    if (inventory_text(key, "UpperFilters", list, sizeof(list), &ok))
        filters(o, list, sizeof(list));
    if (loader[0]) {
        if (route && lstrcmpA(route, "PS/2") == 0 && lstrcmpiA("Mouse", cls) == 0)
            field(o, " - DevLoader of the PS/2 mouse: ", loader, sizeof(loader));
        else
            field(o, " - DevLoader: ", loader, sizeof(loader));
    }
    cf_text(o, "\r\n");
    cf_zero(&sort_key, sizeof sort_key);
    lstrcpynA(sort_key.hardware, id, sizeof sort_key.hardware);
    lstrcpynA(sort_key.cls, cls, sizeof sort_key.cls);
    if (inventory_text(key, "LocationInformation", desc, sizeof desc, &ok))
        public_location(sort_key.location, desc);
    ok = !o->failed && keep_row(rows, &sort_key, line, memory) && ok;
    GlobalFree(line);
    return ok;
}

static int enum9x(struct inventory_row_text **rows, rdch_u32 *memory,
                  HKEY key, HKEY live, int depth, const char *instance, const char *device_id)
{
    HKEY child;
    LONG rc;
    DWORD i, n;
    char name[256], child_path[CF_PATH];
    int ok = 1;
    if (depth == 3) return enum9x_leaf(rows, memory, key, live, instance, device_id);
    for (i = 0;; ++i) {
        n = sizeof(name);
        rc = RegEnumKeyExA(key, i, name, &n, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) { ok = 0; break; }
        if (RegOpenKeyExA(key, name, 0, KEY_READ, &child) != ERROR_SUCCESS) {
            ok = 0;
            continue;
        }
        if (!cf_join(child_path, instance, name) ||
            !enum9x(rows, memory, child, live, depth + 1, child_path,
                    depth == 1 ? name : device_id))
            ok = 0;
        RegCloseKey(child);
    }
    return ok;
}

struct inventory_buffer {
    char local[256];
    char *heap;
    DWORD capacity;
};

static char *buffer_data(struct inventory_buffer *buffer)
{
    return buffer->heap ? buffer->heap : buffer->local;
}

static DWORD buffer_size(const struct inventory_buffer *buffer)
{
    return buffer->heap ? buffer->capacity : sizeof(buffer->local);
}

static void free_buffer(struct inventory_buffer *buffer)
{
    if (buffer->heap) GlobalFree(buffer->heap);
}

static int grow_buffer(struct inventory_buffer *buffer, DWORD size)
{
    char *data;

    if (size <= buffer_size(buffer)) return 0;
    data = GlobalAlloc(GMEM_FIXED, size);
    if (!data) return 0;
    free_buffer(buffer);
    buffer->heap = data;
    buffer->capacity = size;
    return 1;
}

static LONG nt_enum(HKEY key, DWORD index, struct inventory_buffer *name, DWORD *n,
                    int values)
{
    LONG rc;

    do {
        *n = buffer_size(name);
        rc = values ? RegEnumValueA(key, index, buffer_data(name), n, NULL, NULL, NULL, NULL) :
                      RegEnumKeyExA(key, index, buffer_data(name), n, NULL, NULL, NULL, NULL);
        if (rc != ERROR_MORE_DATA) break;
        /* Enumeration can report a short buffer without giving the name length. */
    } while (buffer_size(name) <= MAXDWORD / 2 && grow_buffer(name, buffer_size(name) * 2));
    return rc;
}

static LONG nt_value(HKEY key, const char *name, struct inventory_buffer *buffer,
                     DWORD *type, DWORD *size)
{
    LONG rc;
    DWORD capacity = buffer_size(buffer) - 2;

    *size = capacity;
    rc = RegQueryValueExA(key, name, NULL, type, (BYTE *)buffer_data(buffer), size);
    if (rc == ERROR_MORE_DATA && *size <= MAXDWORD - 2 && grow_buffer(buffer, *size + 2)) {
        capacity = buffer_size(buffer) - 2;
        *size = capacity;
        rc = RegQueryValueExA(key, name, NULL, type, (BYTE *)buffer_data(buffer), size);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_MORE_DATA;
    }
    if (rc != ERROR_SUCCESS) return rc;
    if (*size > capacity) return ERROR_MORE_DATA;
    /* Registry strings need not include the terminator in their stored data. */
    buffer_data(buffer)[*size] = 0;
    buffer_data(buffer)[*size + 1] = 0;
    return ERROR_SUCCESS;
}

static LONG nt_text(HKEY key, const char *name, struct inventory_buffer *buffer)
{
    DWORD type, size;
    LONG rc = nt_value(key, name, buffer, &type, &size);

    if (rc == ERROR_SUCCESS && type != REG_SZ && type != REG_EXPAND_SZ && type != REG_MULTI_SZ)
        return ERROR_INVALID_DATA;
    return rc;
}

static int nt_ports(struct cf_output *o)
{
    HKEY services, key, map;
    DWORD i, j, n, type, size, state;
    rdch_u32 start;
    LONG rc;
    char path[CF_PATH], *entry, *group;
    struct inventory_buffer name = { 0 }, value = { 0 };
    SC_HANDLE manager;
    int ok = 1;
    static const char *const maps[] = { "PointerPort", "KeyboardPort" };

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_SERVICES, 0, KEY_READ, &services)
        != ERROR_SUCCESS) return 0;
    manager = cf_open_scm();
    for (i = 0; !o->failed; ++i) {
        rc = nt_enum(services, i, &name, &n, 0);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) { ok = 0; break; }
        entry = buffer_data(&name);
        /* The Devices list has the ports below, not the services. */
        if (cf_device_seen) break;
        if (RegOpenKeyExA(services, entry, 0, KEY_READ, &key) != ERROR_SUCCESS) {
            ok = 0;
            continue;
        }
        if (optional_value(nt_text(key, "Group", &value), &ok)) {
            group = buffer_data(&value);
            if (lstrcmpiA(group, "Pointer Port") == 0 || lstrcmpiA(group, "Keyboard Port") == 0) {
                field(o, "", entry, n);
                field(o, " - ", group, lstrlenA(group));
                if (optional_value(nt_value(key, "Start", &value, &type, &size), &ok)) {
                    if (cf_reg_number(type, (BYTE *)buffer_data(&value), size, &start))
                        status_field(o, " - start type: ", start);
                    else ok = 0;
                }
                if (cf_service_status(manager, entry, &state))
                    status_field(o, " - service state: ", state);
                cf_text(o, "\r\n");
            }
        }
        RegCloseKey(key);
    }
    RegCloseKey(services);

    for (j = 0; j < sizeof(maps) / sizeof(maps[0]); ++j) {
        if (!cf_join(path, "HARDWARE\\DEVICEMAP", maps[j])) { ok = 0; continue; }
        rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &map);
        if (!optional_value(rc, &ok)) continue;
        for (i = 0; !o->failed; ++i) {
            rc = nt_enum(map, i, &name, &n, 1);
            if (rc == ERROR_NO_MORE_ITEMS) break;
            if (rc != ERROR_SUCCESS) { ok = 0; break; }
            entry = buffer_data(&name);
            if (nt_text(map, entry, &value) == ERROR_SUCCESS) {
                const char *port = cf_basename(entry);
                const char *service = cf_basename(buffer_data(&value));
                if (cf_device_seen) {
                    struct cf_seen seen = { 0 };
                    seen.name = j ? "Keyboard" : "Pointing device";
                    seen.cls = j ? "Keyboard" : "Mouse";
                    seen.service = service;
                    seen.provider = "";
                    seen.filters = "";
                    seen.keyed = 1;
                    seen.state = CF_STATE_UNKNOWN;
                    /* NT 4.0 tells whether a driver runs; 3.x is not asked. */
                    if (app.os.dwMajorVersion >= 4 &&
                        cf_service_status(manager, service, &state))
                        seen.state = state == SERVICE_RUNNING ? CF_WORKING : CF_NOT_WORKING;
                    cf_device_seen(&seen);
                    continue;
                }
                field(o, "Windows port: ", port, lstrlenA(port));
                field(o, " - driver: ", service, lstrlenA(service));
                cf_text(o, "\r\n");
            } else ok = 0;
        }
        RegCloseKey(map);
    }
    cf_close_scm(manager);
    free_buffer(&value);
    free_buffer(&name);
    cf_hosted_devices(o);
    return ok && !o->failed;
}

typedef HDEVINFO (WINAPI *class_devs_fn)(const GUID *, PCSTR, HWND, DWORD);
typedef BOOL (WINAPI *enum_info_fn)(HDEVINFO, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *property_fn)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL (WINAPI *class_property_fn)(const GUID *, DWORD, PDWORD, PBYTE, DWORD,
                                         PDWORD, PCSTR, PVOID);
typedef BOOL (WINAPI *destroy_info_fn)(HDEVINFO);
typedef DWORD (WINAPI *node_status_fn)(PULONG, PULONG, DWORD, ULONG);

struct pnp_reader {
    property_fn get;
    class_property_fn get_class;
    HDEVINFO set;
    SP_DEVINFO_DATA node;
};

static DWORD pnp_property(struct pnp_reader *reader, DWORD id, int class_property,
                          struct inventory_buffer *buffer, int *ok)
{
    DWORD type, needed, capacity;
    DWORD error = ERROR_SUCCESS;
    int retry = 0;
    BOOL read;

    for (;;) {
        capacity = buffer_size(buffer) - 1;
        needed = 0;
        if (class_property)
            read = reader->get_class(&reader->node.ClassGuid, id, &type,
                                     (BYTE *)buffer_data(buffer), capacity, &needed, NULL, NULL);
        else
            read = reader->get(reader->set, &reader->node, id, &type,
                               (BYTE *)buffer_data(buffer), capacity, &needed);
        if (read) {
            if (needed <= capacity && (type == REG_MULTI_SZ || (!class_property && type == REG_SZ))) {
                buffer_data(buffer)[needed] = 0;
                return needed;
            }
            break;
        }
        error = GetLastError();
        if (!retry && error == ERROR_INSUFFICIENT_BUFFER && needed < MAXDWORD &&
            grow_buffer(buffer, needed + 1)) {
            retry = 1;
            continue;
        }
        break;
    }
    buffer_data(buffer)[0] = 0;
    /* SetupAPI also uses ERROR_INVALID_DATA for an unset property. Before
     * Vista it has no class filters to give (ERROR_INVALID_REG_PROPERTY), and a
     * device without a class has no class key (ERROR_KEY_DOES_NOT_EXIST). */
    if (retry || read || (error != ERROR_INVALID_DATA && error != ERROR_FILE_NOT_FOUND &&
        !(class_property && (error == 0xe0000204UL ||
                             (error == 0xe0000209UL && app.os.dwMajorVersion < 6))))) *ok = 0;
    return 0;
}

/* The device the reader stands at, for the Devices list. */
static void pnp_seen(struct pnp_reader *reader, struct inventory_buffer *value,
                     const char *class_name, const char *service_name, node_status_fn status, int *ok)
{
    static char name[256], provider[64], list[512];
    struct cf_seen seen;
    ULONG flags, problem;
    DWORD n, at, bytes;
    unsigned used = 0;
    int read = 1;
    n = pnp_property(reader, SPDRP_FRIENDLYNAME, 0, value, ok);
    if (!n) n = pnp_property(reader, SPDRP_DEVICEDESC, 0, value, ok);
    lstrcpynA(name, n ? buffer_data(value) : class_name, sizeof name);
    provider[0] = 0;
    seen.keyed = pnp_property(reader, SPDRP_DRIVER, 0, value, &read) != 0;
    if (!read) {
        seen.keyed = -1;
        *ok = 0;
    }
    if (seen.keyed > 0)
        provider_of(buffer_data(value), provider, sizeof provider);
    cf_zero(list, sizeof list);
    bytes = pnp_property(reader, SPDRP_UPPERFILTERS, 0, value, ok);
    for (at = 0; at < bytes && used + 2 < sizeof list; ++at) list[used++] = buffer_data(value)[at];
    /* One NUL ends the last name, so that the class's filters follow it. */
    while (used && !list[used - 1]) --used;
    if (used) list[used++] = 0;
    bytes = reader->get_class ? pnp_property(reader, SPCRP_UPPERFILTERS, 1, value, ok) : 0;
    for (at = 0; at < bytes && used + 2 < sizeof list; ++at) list[used++] = buffer_data(value)[at];
    seen.name = name;
    seen.cls = class_name;
    seen.service = service_name;
    seen.provider = provider;
    seen.filters = list;
    seen.loader = seen.minidriver = "";
    seen.state = CF_STATE_UNKNOWN;
    /* Working is said only of a device Windows has started (DN_STARTED). */
    if (status && status(&flags, &problem, reader->node.DevInst, 0) == 0 &&
        (problem || (flags & 0x408) == 8))
        seen.state = (int)problem;
    cf_device_seen(&seen);
}

static int nt_pnp(struct cf_output *dest)
{
    HMODULE setup = LoadLibraryA("SETUPAPI.DLL"), cfg = LoadLibraryA("CFGMGR32.DLL");
    class_devs_fn open;
    enum_info_fn next;
    destroy_info_fn close;
    node_status_fn status;
    struct pnp_reader reader;
    struct inventory_buffer cls = { 0 }, ids = { 0 }, service = { 0 }, value = { 0 };
    struct inventory_row_text *rows = NULL, key;
    struct row_text *line;
    struct cf_output output = { row_write, NULL, 0 };
    struct cf_output *o = &output;
    rdch_u32 memory = 0;
    DWORD i, n, at;
    ULONG flags, problem;
    const char *route, *text, *class_name, *service_name;
    int ok = 0, row_cut = 0;
    line = GlobalAlloc(GMEM_FIXED, sizeof *line);
    if (!line) goto done;
    o->context = line;
    if (!setup) goto done;
    open = (class_devs_fn)GetProcAddress(setup, "SetupDiGetClassDevsA");
    next = (enum_info_fn)GetProcAddress(setup, "SetupDiEnumDeviceInfo");
    reader.get = (property_fn)GetProcAddress(setup, "SetupDiGetDeviceRegistryPropertyA");
    reader.get_class = (class_property_fn)GetProcAddress(setup, "SetupDiGetClassRegistryPropertyA");
    close = (destroy_info_fn)GetProcAddress(setup, "SetupDiDestroyDeviceInfoList");
    status = cfg ? (node_status_fn)GetProcAddress(cfg, "CM_Get_DevNode_Status") : NULL;
    if (!status) status = (node_status_fn)GetProcAddress(setup, "CM_Get_DevNode_Status");
    if (!open || !next || !reader.get || !close) goto done;
    reader.set = open(NULL, NULL, NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (reader.set == INVALID_HANDLE_VALUE) goto done;
    ok = 1;
    for (i = 0; !o->failed; ++i) {
        reader.node.cbSize = sizeof(reader.node);
        if (!next(reader.set, i, &reader.node)) {
            if (GetLastError() != ERROR_NO_MORE_ITEMS) ok = 0;
            break;
        }
        pnp_property(&reader, SPDRP_CLASS, 0, &cls, &ok);
        pnp_property(&reader, SPDRP_HARDWAREID, 0, &ids, &ok);
        pnp_property(&reader, SPDRP_SERVICE, 0, &service, &ok);
        class_name = buffer_data(&cls);
        if (!*class_name) class_name = class_from_guid(&reader.node.ClassGuid);
        service_name = buffer_data(&service);
        route = bus(buffer_data(&ids), service_name);
        if (!route) {
            n = pnp_property(&reader, SPDRP_COMPATIBLEIDS, 0, &value, &ok);
            text = buffer_data(&value);
            for (at = 0; at < n && text[at]; at += lstrlenA(text + at) + 1) {
                if (prefix(text + at, "ACPI\\PNP0C50") || prefix(text + at, "ACPI\\ACPI0C50")) {
                    route = "I2C HID";
                    break;
                }
            }
        }
        if (!device_class(class_name) && (!route || lstrcmpA(route, "I2C HID") != 0)) continue;
        if (cf_device_seen) {
            pnp_seen(&reader, &value, class_name, service_name, status, &ok);
            continue;
        }
        cf_zero(&key, sizeof key);
        line->length = 0;
        lstrcpynA(key.hardware, buffer_data(&ids), sizeof key.hardware);
        lstrcpynA(key.cls, class_name, sizeof key.cls);
        if (app.os.dwMajorVersion >= 6) {
            n = pnp_property(&reader, 0x23, 0, &value, &ok); /* SPDRP_LOCATION_PATHS */
            text = buffer_data(&value);
            for (at = 0; at < n && text[at]; at += lstrlenA(text + at) + 1)
                if (public_location(key.location, text + at)) break;
        }
        if (!key.location[0] && pnp_property(&reader, SPDRP_LOCATION_INFORMATION, 0, &value, &ok))
            public_location(key.location, buffer_data(&value));
        n = pnp_property(&reader, SPDRP_FRIENDLYNAME, 0, &value, &ok);
        if (!n) n = pnp_property(&reader, SPDRP_DEVICEDESC, 0, &value, &ok);
        if (n) field(o, "", buffer_data(&value), n);
        else field(o, "", class_name, lstrlenA(class_name));
        field(o, " - ", class_name, lstrlenA(class_name));
        if (route) field(o, " - ", route, lstrlenA(route));
        if (service_name[0]) field(o, " - driver: ", service_name, lstrlenA(service_name));
        else if ((n = pnp_property(&reader, SPDRP_DRIVER, 0, &value, &ok)) != 0) {
            text = buffer_data(&value);
            if (cf_class_guid_reference(text, lstrlenA(text), &reader.node.ClassGuid)) {
                cf_text(o, " - class driver: ");
                cf_text(o, text);
            } else {
                field(o, " - class driver: ", text, n);
            }
        }
        if (status && status(&flags, &problem, reader.node.DevInst, 0) == 0) {
            status_field(o, " - status: ", flags);
            status_field(o, " - problem: ", problem);
        } else {
            cf_text(o, " - status unavailable");
            ok = 0;
        }
        n = pnp_property(&reader, SPDRP_UPPERFILTERS, 0, &value, &ok);
        if (n) filters(o, buffer_data(&value), n);
        if (reader.get_class) {
            n = pnp_property(&reader, SPCRP_UPPERFILTERS, 1, &value, &ok);
            if (n) filters(o, buffer_data(&value), n);
        }
        cf_text(o, "\r\n");
        if (o->failed) {
            row_cut = 1;
            o->failed = 0;
            line->length = 0;
            ok = 0;
            continue;
        }
        if (!keep_row(&rows, &key, line, &memory)) ok = 0;
    }
    close(reader.set);
    if (!output_rows(dest, rows)) ok = 0;
    else if (row_cut) cf_text(dest, RDCH_OUT_CUT_NOTE);
    free_buffer(&value);
    free_buffer(&service);
    free_buffer(&ids);
    free_buffer(&cls);
done:
    if (line) GlobalFree(line);
    if (cfg) FreeLibrary(cfg);
    if (setup) FreeLibrary(setup);
    return ok && !dest->failed;
}

int cf_windows_devices(struct cf_output *o)
{
    HKEY root, live;
    int ok;
    if (app.vxd) {
        struct inventory_row_text *rows = NULL;
        rdch_u32 memory = 0;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Enum", 0, KEY_READ, &root) != ERROR_SUCCESS)
            ok = 0;
        else {
            if (RegOpenKeyExA(HKEY_DYN_DATA, "Config Manager\\Enum", 0, KEY_READ, &live)
                != ERROR_SUCCESS) live = NULL;
            ok = enum9x(&rows, &memory, root, live, 0, "", NULL) && live != NULL;
            if (!output_rows(o, rows)) ok = 0;
            if (live) RegCloseKey(live);
            RegCloseKey(root);
        }
    } else if (app.os.dwMajorVersion >= 5) {
        ok = nt_pnp(o);
    } else {
        ok = nt_ports(o);
    }
    if (!ok && !o->failed) cf_text(o, "Some Windows device information could not be read.\r\n");
    return ok;
}


static FARPROC r4_symbol(const struct cf_loader *loader, HMODULE module, const char *name)
{
    return module ? loader->resolve(module, name) : NULL;
}

static FARPROC r4_cm_symbol(const struct cf_readers *r, const struct cf_loader *loader,
                           const char *name)
{
    FARPROC address = r4_symbol(loader, r->cm_module, name);
    return address ? address : r4_symbol(loader, r->setup_module, name);
}

void cf_r4_bind(struct cf_readers *r, const struct cf_loader *loader)
{
    cf_zero(r, sizeof *r);
    r->hid_module = loader->load("HID.DLL");
    r->setup_module = loader->load("SETUPAPI.DLL");
    r->cm_module = loader->load("CFGMGR32.DLL");
#define CF_BIND(table, field, type, module, name) \
    r->table.field = (type)r4_symbol(loader, r->module, name)
    CF_BIND(hid, guid, cf_hid_guid_fn, hid_module, "HidD_GetHidGuid");
    CF_BIND(hid, attributes, cf_hid_attributes_fn, hid_module, "HidD_GetAttributes");
    CF_BIND(hid, preparsed, cf_hid_preparsed_fn, hid_module, "HidD_GetPreparsedData");
    CF_BIND(hid, free_preparsed, cf_hid_free_fn, hid_module, "HidD_FreePreparsedData");
    CF_BIND(hid, caps, cf_hid_caps_fn, hid_module, "HidP_GetCaps");
    CF_BIND(hid, links, cf_hid_links_fn, hid_module, "HidP_GetLinkCollectionNodes");
    CF_BIND(hid, values, cf_hid_values_fn, hid_module, "HidP_GetValueCaps");
    CF_BIND(hid, buttons, cf_hid_buttons_fn, hid_module, "HidP_GetButtonCaps");
    CF_BIND(pnp, devices, cf_pnp_devs_fn, setup_module, "SetupDiGetClassDevsA");
    CF_BIND(pnp, next_interface, cf_pnp_interface_fn, setup_module, "SetupDiEnumDeviceInterfaces");
    CF_BIND(pnp, detail, cf_pnp_detail_fn, setup_module, "SetupDiGetDeviceInterfaceDetailA");
    CF_BIND(pnp, node, cf_pnp_node_fn, setup_module, "SetupDiEnumDeviceInfo");
    CF_BIND(pnp, property, cf_pnp_property_fn, setup_module, "SetupDiGetDeviceRegistryPropertyA");
    CF_BIND(pnp, destroy, cf_pnp_destroy_fn, setup_module, "SetupDiDestroyDeviceInfoList");
#undef CF_BIND
    r->pnp.create_set = (HDEVINFO (WINAPI *)(const GUID *, HWND))
        r4_symbol(loader, r->setup_module, "SetupDiCreateDeviceInfoList");
    r->pnp.open_node = (BOOL (WINAPI *)(HDEVINFO, PCSTR, HWND, DWORD, PSP_DEVINFO_DATA))
        r4_symbol(loader, r->setup_module, "SetupDiOpenDeviceInfoA");
    r->pnp.parent = (cf_cm_parent_fn)r4_cm_symbol(r, loader, "CM_Get_Parent");
    r->pnp.status = (node_status_fn)r4_cm_symbol(r, loader, "CM_Get_DevNode_Status");
    r->pnp.child = (cf_cm_parent_fn)r4_cm_symbol(r, loader, "CM_Get_Child");
    r->pnp.sibling = (cf_cm_parent_fn)r4_cm_symbol(r, loader, "CM_Get_Sibling");
    r->pnp.id = (cf_cm_id_fn)r4_cm_symbol(r, loader, "CM_Get_Device_IDA");
    r->pnp.cm_property = (cf_cm_property_fn)r4_cm_symbol(r, loader, "CM_Get_DevNode_Registry_PropertyA");
}

void cf_r4_unbind(struct cf_readers *r, const struct cf_loader *loader)
{
    if (r->cm_module) loader->unload(r->cm_module);
    if (r->setup_module) loader->unload(r->setup_module);
    if (r->hid_module) loader->unload(r->hid_module);
    cf_zero(r, sizeof *r);
}

int cf_r4_has_hid(const struct cf_readers *r)
{
    return r->hid.guid && r->hid.attributes && r->hid.preparsed && r->hid.free_preparsed &&
           r->hid.caps && r->hid.links && r->hid.values && r->hid.buttons &&
           r->pnp.devices && r->pnp.next_interface && r->pnp.detail &&
           r->pnp.property && r->pnp.destroy;
}

int cf_r4_descriptor_work(struct cf_read_budget *budget, DWORD bytes)
{
    if (budget->cut || budget->bytes > CF_READ_BYTES || bytes > CF_READ_BYTES - budget->bytes) {
        budget->cut = 1;
        return 0;
    }
    budget->bytes += bytes;
    return 1;
}

int cf_r4_charge(struct cf_read_budget *budget, int usb, DWORD bytes)
{
    if (budget->cut || budget->calls >= CF_READ_CALLS ||
        budget->bytes > CF_READ_BYTES || bytes > CF_READ_BYTES - budget->bytes) {
        budget->cut = 1;
        return 0;
    }
    if (!usb && budget->calls >= CF_READ_CALLS - CF_READ_RESERVE) {
        budget->early_cut = 1;
        return 0;
    }
    if (!cf_r4_descriptor_work(budget, bytes)) return 0;
    ++budget->calls;
    return 1;
}

static int r4_token(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '&' ||
           c == '.' || c == '*';
}

int cf_r4_model_id(char *out, const char *data, DWORD size, DWORD type)
{
    DWORD at, end, i, component, slashes, model, first = 0, length = 0;
    out[0] = 0;
    if (type != REG_MULTI_SZ || size < 2 || size > CF_PNP_BUFFER ||
        data[size - 1] || data[size - 2]) return 0;
    for (at = 0; at < size - 1 && data[at]; at = end + 1) {
        for (end = at; data[end]; ++end) {}
        component = at;
        slashes = 0;
        model = end;
        for (i = at; i < end; ++i) {
            if (data[i] == '\\' && i > component && i - component <= 255 && slashes < 2) {
                if (++slashes == 2) model = i;
                component = i + 1;
            } else if (!r4_token((unsigned char)data[i])) break;
        }
        if (!length && i == end && i > component && i - component <= 255 && model - at <= 255) {
            first = at;
            length = model - at;
        }
    }
    if (at != size - 1 || !length) return 0;
    CopyMemory(out, data + first, length);
    out[length] = 0;
    return 1;
}

int cf_r4_location(char *out, const char *data, DWORD size)
{
    unsigned i;
    out[0] = 0;
    if (size != 21 || data[20] || !prefix(data, "Port_#") || !prefix(data + 10, ".Hub_#"))
        return 0;
    for (i = 6; i < 20; ++i) {
        if (i >= 10 && i < 16) continue;
        if (data[i] < '0' || data[i] > '9') return 0;
    }
    CopyMemory(out, "Port_#", 6);
    CopyMemory(out + 6, data + 6, 4);
    CopyMemory(out + 10, ".Hub_#", 6);
    CopyMemory(out + 16, data + 16, 5);
    return 1;
}

/* 1 is a verified detail, 0 is end of enumeration, -1 is a bad detail
 * that can be skipped, and -2 ends the scan with incomplete coverage. */
int cf_r4_interface(const struct cf_readers *r, struct cf_read_budget *budget, int usb,
                    HDEVINFO set, const GUID *guid, DWORD index, void *buffer,
                    SP_DEVINFO_DATA *node, DWORD *error)
{
    SP_DEVICE_INTERFACE_DATA iface;
    CF_SP_INTERFACE_DETAIL *detail = buffer;
    DWORD required = 0, actual = 0, n;
    *error = ERROR_SUCCESS;
    if (!cf_r4_charge(budget, usb, 0)) return -2;
    cf_zero(&iface, sizeof iface);
    iface.cbSize = sizeof iface;
    if (!r->pnp.next_interface(set, NULL, guid, index, &iface)) {
        *error = r->io.error(r->context);
        return *error == ERROR_NO_MORE_ITEMS ? 0 : -2;
    }
    if (!cf_r4_charge(budget, usb, 0)) return -2;
    if (r->pnp.detail(set, &iface, NULL, 0, &required, NULL)) return -1;
    *error = r->io.error(r->context);
    if (*error != ERROR_INSUFFICIENT_BUFFER || required <= sizeof *detail ||
        required > CF_PNP_BUFFER) return -1;
    if (!cf_r4_charge(budget, usb, 0)) return -2;
    cf_zero(node, sizeof *node);
    node->cbSize = sizeof *node;
    /* The terminator must have been written by SetupAPI. */
    for (n = 0; n < required; ++n) ((BYTE *)buffer)[n] = 0xff;
    detail->cbSize = sizeof *detail;
    if (!r->pnp.detail(set, &iface, detail, required, &actual, node)) {
        *error = r->io.error(r->context);
        return -1;
    }
    if (actual <= sizeof *detail || actual > required) return -1;
    n = offsetof(CF_SP_INTERFACE_DETAIL, DevicePath);
    if (!((const BYTE *)buffer)[n]) return -1;
    while (n < actual && ((const BYTE *)buffer)[n]) ++n;
    return n < actual ? 1 : -1;
}


static HANDLE r4_open(void *context, const char *path, DWORD access, DWORD sharing,
                      DWORD disposition, DWORD flags, DWORD *error)
{
    HANDLE file;
    (void)context;
    file = CreateFileA(path, access, sharing, NULL, disposition, flags, NULL);
    *error = file == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    return file;
}

static DWORD r4_error(void *context)
{
    (void)context;
    return GetLastError();
}

static void r4_close(void *context, HANDLE handle)
{
    (void)context;
    CloseHandle(handle);
}

static HANDLE r4_event(void *context)
{
    struct cf_win_io *win = context;
    return win->event(NULL, TRUE, FALSE, NULL);
}

static BOOL r4_submit(void *context, HANDLE file, DWORD code, void *in, DWORD in_size,
                      void *out, DWORD out_size, DWORD *actual, OVERLAPPED *io, DWORD *error)
{
    BOOL read;
    (void)context;
    read = DeviceIoControl(file, code, in, in_size, out, out_size, actual, io);
    *error = read ? ERROR_SUCCESS : GetLastError();
    return read;
}

static DWORD r4_wait(void *context, HANDLE event, DWORD timeout)
{
    struct cf_win_io *win = context;
    return win->wait(event, timeout);
}

static BOOL r4_complete(void *context, HANDLE file, OVERLAPPED *io, DWORD *actual, DWORD *error)
{
    struct cf_win_io *win = context;
    BOOL read = win->complete(file, io, actual, FALSE);
    *error = read ? ERROR_SUCCESS : GetLastError();
    return read;
}

static void r4_cancel(void *context, HANDLE file)
{
    struct cf_win_io *win = context;
    win->cancel(file);
}

void cf_r4_win_io(struct cf_readers *r, struct cf_win_io *win,
                  const struct cf_loader *loader, HMODULE kernel)
{
    r->context = win;
    r->io.open = r4_open;
    r->io.close = r4_close;
    r->io.error = r4_error;
    win->event = (cf_event_fn)r4_symbol(loader, kernel, "CreateEventA");
    win->wait = (cf_wait_fn)r4_symbol(loader, kernel, "WaitForSingleObject");
    win->complete = (cf_complete_fn)r4_symbol(loader, kernel, "GetOverlappedResult");
    win->cancel = (cf_cancel_fn)r4_symbol(loader, kernel, "CancelIo");
    if (win->event && win->wait && win->complete && win->cancel) {
        r->io.event = r4_event;
        r->io.submit = r4_submit;
        r->io.wait = r4_wait;
        r->io.complete = r4_complete;
        r->io.cancel = r4_cancel;
    }
}

HANDLE cf_r4_open_usb(const struct cf_readers *r, struct cf_read_budget *budget,
                      const char *path, DWORD *error)
{
    *error = ERROR_SUCCESS;
    if (!r->io.open || !cf_r4_charge(budget, 1, 0)) return INVALID_HANDLE_VALUE;
    return r->io.open(r->context, path, GENERIC_WRITE, FILE_SHARE_WRITE, OPEN_EXISTING,
                      FILE_FLAG_OVERLAPPED, error);
}

struct r4_request {
    OVERLAPPED io;
    DWORD actual;
    BYTE bytes[1];
};

int cf_r4_poll(struct cf_r4_pending *pending)
{
    struct r4_request *request = pending->request;
    if (!request) return 1;
    if (pending->wait(pending->context, request->io.hEvent, 0) != WAIT_OBJECT_0) return 0;
    pending->close(pending->context, request->io.hEvent);
    GlobalFree(request);
    cf_zero(pending, sizeof *pending);
    return 1;
}

void *cf_r4_alloc(const struct cf_readers *r, enum cf_r4_allocation site, DWORD size)
{
    if (r->allocation_fails && r->allocation_fails(r->context, site)) return NULL;
    return GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, size);
}

enum cf_r4_result cf_r4_request(const struct cf_readers *r, struct cf_read_budget *budget,
    struct cf_r4_pending *pending, HANDLE file, DWORD code, const void *input, DWORD in_size,
    void *output, DWORD out_size, DWORD work, const char *stage, DWORD *actual, DWORD *error)
{
    struct r4_request *request;
    DWORD size, offset;
    BOOL read;
    *actual = 0;
    *error = ERROR_SUCCESS;
    if (pending->request) return CF_R4_TIMEOUT;
    if (!r->io.event || !r->io.submit || !r->io.wait || !r->io.complete ||
        !r->io.cancel || !r->io.close) return CF_R4_FAILED;
    if (input == output) {
        offset = 0;
        size = in_size > out_size ? in_size : out_size;
    } else {
        if (in_size > MAXDWORD - 3) return CF_R4_FAILED;
        offset = (in_size + 3) & ~3UL;
        if (out_size > MAXDWORD - offset) return CF_R4_FAILED;
        size = offset + out_size;
    }
    if (size > MAXDWORD - sizeof *request || (in_size && !input) || (out_size && !output))
        return CF_R4_FAILED;
    if (!cf_r4_charge(budget, 1, work)) return CF_R4_LIMIT;
    request = cf_r4_alloc(r, CF_R4_ALLOC_REQUEST, sizeof *request + size);
    if (!request) {
        *error = ERROR_NOT_ENOUGH_MEMORY;
        return CF_R4_FAILED;
    }
    request->io.hEvent = r->io.event(r->context);
    if (!request->io.hEvent) {
        GlobalFree(request);
        return CF_R4_FAILED;
    }
    if (in_size) CopyMemory(request->bytes, input, in_size);
    read = r->io.submit(r->context, file, code, in_size ? request->bytes : NULL,
                        in_size, out_size ? request->bytes + offset : NULL,
                        out_size, &request->actual, &request->io, error);
    if (!read && *error == ERROR_IO_PENDING) {
        if (r->io.wait(r->context, request->io.hEvent, 2000) == WAIT_OBJECT_0)
            read = r->io.complete(r->context, file, &request->io, &request->actual, error);
        if (!read && (*error == ERROR_IO_PENDING || *error == ERROR_IO_INCOMPLETE)) {
            r->io.cancel(r->context, file);
            pending->request = request;
            pending->stage = stage;
            pending->descriptor = code == CF_USB_DESCRIPTOR_FROM_CONNECTION;
            pending->wait = r->io.wait;
            pending->close = r->io.close;
            pending->context = r->context;
            r->io.close(r->context, file);
            *error = ERROR_TIMEOUT;
            return CF_R4_TIMEOUT;
        }
    }
    *actual = request->actual;
    if ((read || *error == ERROR_INSUFFICIENT_BUFFER) && *actual && *actual <= out_size)
        CopyMemory(output, request->bytes + offset, *actual);
    r->io.close(r->context, request->io.hEvent);
    GlobalFree(request);
    return read ? CF_R4_READ : CF_R4_FAILED;
}


#define CF_CM_SERVICE 5UL
#define CF_CM_LOCATION 14UL
#define CF_CM_BUS 22UL
#define CF_CM_ADDRESS 29UL

static int r4_hex_value(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int r4_hex_field(const char *p, unsigned width, unsigned *value)
{
    unsigned i, n = 0;
    int x;
    for (i = 0; i < width; ++i) {
        x = r4_hex_value((unsigned char)p[i]);
        if (x < 0) return 0;
        n = (n << 4) | x;
    }
    if (p[i] && p[i] != '&' && p[i] != '\\') return 0;
    *value = n;
    return 1;
}

int cf_r4_usb_id(const char *id, struct cf_usb_identity *usb)
{
    unsigned n;
    cf_zero(usb, sizeof *usb);
    if ((!prefix(id, "USB\\VID_") && !prefix(id, "HID\\VID_")) ||
        !r4_hex_field(id + 8, 4, &n)) return 0;
    usb->vid = n;
    if (!prefix(id + 12, "&PID_") || !r4_hex_field(id + 17, 4, &n)) return 0;
    usb->pid = n;
    for (id += 21; *id == '&';) {
        ++id;
        if (prefix(id, "REV_") && r4_hex_field(id + 4, 4, &n)) {
            if (usb->revision_known && usb->revision != n) return 0;
            usb->revision = n;
            usb->revision_known = 1;
        }
        if (prefix(id, "MI_") && r4_hex_field(id + 3, 2, &n)) {
            if (usb->interface_known && usb->interface_number != n) return 0;
            usb->interface_number = n;
            usb->interface_known = 1;
        }
        while (*id && *id != '&' && *id != '\\') ++id;
    }
    return 1;
}

static int r4_cm_read(const struct cf_readers *r, struct cf_read_budget *budget, int usb,
                     ULONG node, ULONG property, ULONG expected, void *data, ULONG *n)
{
    ULONG type = 0, capacity = *n;
    return r->pnp.cm_property && cf_r4_charge(budget, usb, 0) &&
           !r->pnp.cm_property(node, property, &type, data, n, 0) &&
           type == expected && *n <= capacity;
}

int cf_r4_node_property(const struct cf_readers *r, struct cf_read_budget *budget, int usb,
                        ULONG node, DWORD setup_id, ULONG cm_id, ULONG expected,
                        void *data, ULONG *size, char *instance)
{
    DWORD type = 0, got = 0;
    ULONG cap = *size;
    HDEVINFO set = INVALID_HANDLE_VALUE;
    SP_DEVINFO_DATA info;
    unsigned i;
    int ok = 0, acquired = 0;

    if (r4_cm_read(r, budget, usb, node, cm_id, expected, data, size)) return 1;
    *size = 0;
    if (!r->pnp.property) return 0;
    if (r->index && r->index->nodes) for (i = 0; i < r->index->count; ++i) {
        if (r->index->nodes[i].data.DevInst == node) {
            set = r->index->set[r->index->nodes[i].enumerator];
            info = r->index->nodes[i].data;
            break;
        }
    }
    if (set == INVALID_HANDLE_VALUE) {
        if (!instance || !r->pnp.create_set || !r->pnp.open_node ||
            !r->pnp.destroy || !r->pnp.id || !cf_r4_charge(budget, usb, 0)) return 0;
        for (i = 0; i < CF_PNP_BUFFER; ++i) instance[i] = (char)0xff;
        if (r->pnp.id(node, instance, CF_PNP_BUFFER, 0)) return 0;
        for (i = 0; i < CF_PNP_BUFFER && instance[i]; ++i) {}
        if (!i || i == CF_PNP_BUFFER || !cf_r4_charge(budget, usb, 0)) return 0;
        set = r->pnp.create_set(NULL, NULL);
        if (set == INVALID_HANDLE_VALUE) return 0;
        acquired = 1;
        cf_zero(&info, sizeof info);
        info.cbSize = sizeof info;
        if (!cf_r4_charge(budget, usb, 0) ||
            !r->pnp.open_node(set, instance, NULL, 0, &info) || info.DevInst != node)
            goto done;
    }
    ok = cf_r4_charge(budget, usb, 0) &&
         r->pnp.property(set, &info, setup_id, &type, data, cap, &got) &&
         type == expected && got <= cap;
    if (ok) *size = got;
done:
    if (acquired) r->pnp.destroy(set);
    return ok;
}

int cf_r4_service(char *out, const char *s, ULONG n)
{
    unsigned i;
    out[0] = 0;
    if (n < 2 || n > 64 || s[n - 1]) return 0;
    for (i = 0; i < n - 1; ++i)
        if (!r4_token((unsigned char)s[i]) || s[i] == '*' || s[i] == '&' || s[i] == '.')
            return 0;
    CopyMemory(out, s, n);
    return 1;
}

DWORD cf_r4_sz_size(const char *s, DWORD n)
{
    DWORD i;
    for (i = 0; i < n; ++i)
        if (!s[i]) return i + 1;
    return n;
}

int cf_r4_legacy_driver_ref(const char *name)
{
    unsigned length = lstrlenA(name), i;
    if (length < 6 || name[length - 5] != '\\') return 0;
    for (i = 0; i < length - 5; ++i)
        if (!((name[i] >= 'A' && name[i] <= 'Z') ||
              (name[i] >= 'a' && name[i] <= 'z') ||
              (name[i] >= '0' && name[i] <= '9'))) return 0;
    for (i = length - 4; i < length; ++i)
        if (name[i] < '0' || name[i] > '9') return 0;
    return 1;
}

static int r4_value_is(HKEY key, const char *name, const char *expected)
{
    char value[64];
    DWORD type, n = sizeof value;
    return RegQueryValueExA(key, name, NULL, &type, (BYTE *)value, &n) == ERROR_SUCCESS &&
           type == REG_SZ && n == (DWORD)lstrlenA(expected) + 1 && !value[n - 1] &&
           !lstrcmpiA(value, expected);
}

int cf_r4_touch_stack(const struct cf_readers *r, struct cf_read_budget *budget, int usb,
                      ULONG node, char *scratch, enum cf_legacy_minidriver *other)
{
    char driver[64], path[CF_PATH];
    ULONG n = sizeof driver, status, problem;
    HKEY key;
    DWORD type, size = sizeof driver;
    LONG rc;
    int ok, loader;
    if (other) *other = CF_LEGACY_UNREAD;
    /* 98 DDK CFG.H and the 9x touch INF: a started WDM node uses the
     * loader and minidriver in the class key selected by CM_DRP_DRIVER. */
    if (r->nt || !r->pnp.status || !cf_r4_charge(budget, usb, 0) ||
        r->pnp.status(&status, &problem, node, 0) || !(status & 0x08) || (status & 0x400) ||
        !cf_r4_node_property(r, budget, usb, node, SPDRP_DRIVER, 10, REG_SZ, driver, &n, scratch) ||
        n < 2 || driver[n - 1] || n != (ULONG)lstrlenA(driver) + 1 ||
        !cf_r4_legacy_driver_ref(driver) || !cf_join(path, CF_SERVICES "\\Class", driver) ||
        !cf_r4_charge(budget, usb, 0) ||
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS) return 0;
    loader = cf_r4_charge(budget, usb, 0) && r4_value_is(key, "DevLoader", "*ntkern");
    ok = loader && cf_r4_charge(budget, usb, 0) && r4_value_is(key, "NTMPDriver", "RDCTOUCH.SYS");
    if (other && !ok && cf_r4_charge(budget, usb, 0)) {
        /* Only a value that is present and well formed, or a confirmed
         * absence under the WDM loader, is evidence; a failed read is not. */
        rc = RegQueryValueExA(key, "NTMPDriver", NULL, &type, (BYTE *)driver, &size);
        if (rc == ERROR_FILE_NOT_FOUND && loader) *other = CF_LEGACY_NONE;
        else if (rc == ERROR_SUCCESS && type == REG_SZ && size > 1 && size <= sizeof driver &&
                 !driver[size - 1] && size == (DWORD)lstrlenA(driver) + 1)
            *other = !lstrcmpiA(driver, "hidusb.sys") ? CF_LEGACY_HIDUSB : CF_LEGACY_OTHER;
    }
    RegCloseKey(key);
    return ok;
}

/* Collect only evidence from this node's current ancestry. A location
 * contributes a port only on a physical USB node below a root hub. */
static void r4_read_ancestry(const struct cf_readers *r, struct cf_read_budget *budget, int usb_part,
                    int nt, ULONG node, struct cf_usb_node *out, char *scratch,
                    struct cf_hub_ancestry *hub, const struct cf_usb_node *physical, int map_only)
{
    ULONG seen[32], next, n, bus, address;
    unsigned count = 0, i, depth = 0, port, vendor, device;
    BYTE reverse[7];
    int root = 0, gap = 0, class_id = 0;
    struct cf_usb_identity identity, hid;
    char location[21], service[64], model_id[256];
    struct cf_usb_node parent;
    enum cf_legacy_minidriver own;
    int at_physical;
    cf_zero(out, sizeof *out);
    out->route.controller = out->route.parent_hub = 0xffff;
    if (!r->pnp.id) return;
    while (count < sizeof seen / sizeof seen[0]) {
        for (i = 0; i < count; ++i) if (seen[i] == node) return;
        seen[count++] = node;
        at_physical = physical && node == physical->physical;
        if (at_physical) identity = physical->usb;
        else {
            if (!cf_r4_charge(budget, usb_part, 0)) return;
            for (i = 0; i < CF_PNP_BUFFER; ++i) scratch[i] = (char)0xff;
            if (r->pnp.id(node, scratch, CF_PNP_BUFFER, 0)) return;
            for (i = 0; i < CF_PNP_BUFFER && scratch[i]; ++i) {}
            if (i == CF_PNP_BUFFER || !i) return;
            if (count == 1 && prefix(scratch, "HID\\VID_"))
                class_id = cf_r4_usb_id(scratch, &hid);
        }
        if (at_physical || (prefix(scratch, "USB\\VID_") && cf_r4_usb_id(scratch, &identity))) {
            if (!out->model_known) {
                out->usb = class_id ? hid : identity;
                out->model_known = 1;
            }
            if (!out->physical_known) {
                if (identity.vid != out->usb.vid || identity.pid != out->usb.pid ||
                    (identity.revision_known && out->usb.revision_known &&
                     identity.revision != out->usb.revision) ||
                    (identity.interface_known && out->usb.interface_known &&
                     identity.interface_number != out->usb.interface_number)) {
                    out->contradictory = 1;
                    return;
                }
                if (identity.revision_known) {
                    out->usb.revision = identity.revision;
                    out->usb.revision_known = 1;
                }
                if (identity.interface_known) {
                    out->usb.interface_number = identity.interface_number;
                    out->usb.interface_known = 1;
                }
            }
            if (!map_only && !at_physical && !out->physical_known && !out->service[0] &&
                !out->legacy_windows &&
                (identity.interface_known || !out->usb.interface_known || !r->nt)) {
                n = sizeof service;
                if ((identity.interface_known || !out->usb.interface_known) &&
                    cf_r4_node_property(r, budget, usb_part, node, SPDRP_SERVICE,
                                        CF_CM_SERVICE, REG_SZ, service, &n, scratch))
                    cf_r4_service(out->service, service, n);
                /* An interface node passes its physical parent's stack on only
                 * when its class key confirms that no minidriver is named there.
                 * A readable non-RDC minidriver binds the interface; an unread
                 * key leaves the binding unknown, so nothing is inherited. */
                if (!out->service[0]) {
                    if (cf_r4_touch_stack(r, budget, usb_part, node, scratch,
                                          identity.interface_known ? &own : NULL)) {
                        out->legacy_touch = !identity.interface_known;
                        lstrcpyA(out->service, "RDCTOUCH");
                    } else if (identity.interface_known && !r->nt && own != CF_LEGACY_NONE)
                        out->legacy_windows = 1;
                }
            }
            if (!identity.interface_known) {
                if (!out->physical_known) {
                    out->physical_known = 1;
                    out->physical = node;
                }
                if (at_physical) {
                    out->route = physical->route;
                    return;
                }
                if (map_only) return;
                n = sizeof location;
                if (cf_r4_node_property(r, budget, usb_part, node, SPDRP_LOCATION_INFORMATION,
                                        CF_CM_LOCATION, REG_SZ, location, &n, scratch) &&
                    cf_r4_location(scratch, location, n)) {
                    if (!depth) CopyMemory(out->route.location, scratch, sizeof location);
                    port = 0;
                    for (i = 6; i < 10; ++i) port = port * 10 + scratch[i] - '0';
                    if (port && port <= 255 && depth < sizeof reverse) reverse[depth++] = port;
                    else gap = 1;
                } else gap = 1;
            }
        } else if (prefix(scratch, "USB\\ROOT_HUB") && (out->physical_known || usb_part)) {
            root = 1;
            out->route.root_known = 1;
            out->route.root_node = node;
            if (!gap) {
                out->route.depth = (BYTE)depth;
                for (i = 0; i < depth; ++i) out->route.ports[i] = reverse[depth - i - 1];
            }
        } else if ((root || (usb_part && !out->physical_known)) &&
                   prefix(scratch, "PCI\\VEN_") &&
                   r4_hex_field(scratch + 8, 4, &vendor) &&
                   prefix(scratch + 12, "&DEV_") && r4_hex_field(scratch + 17, 4, &device)) {
            out->route.controller_known = 1;
            out->route.controller_node = node;
            n = CF_PNP_BUFFER;
            if (cf_r4_node_property(r, budget, usb_part, node, SPDRP_HARDWAREID, 2,
                                    REG_MULTI_SZ, scratch, &n, scratch) &&
                cf_r4_model_id(model_id, scratch, n, REG_MULTI_SZ) &&
                prefix(model_id, "PCI\\VEN_") && r4_hex_field(model_id + 8, 4, &vendor) &&
                prefix(model_id + 12, "&DEV_") && r4_hex_field(model_id + 17, 4, &device)) {
                out->route.pci_vendor = vendor;
                out->route.pci_device = device;
                out->route.pci_model = 1;
            }
            n = sizeof service;
            if (cf_r4_node_property(r, budget, usb_part, node, SPDRP_SERVICE,
                                    CF_CM_SERVICE, REG_SZ, service, &n, scratch))
                cf_r4_service(out->route.service, service, n);
            n = sizeof bus;
            if (nt && cf_r4_node_property(r, budget, usb_part, node, 0x15,
                                         CF_CM_BUS, REG_DWORD, &bus, &n, scratch) &&
                n == sizeof bus && bus <= 255) {
                n = sizeof address;
                if (cf_r4_node_property(r, budget, usb_part, node, 0x1c,
                                        CF_CM_ADDRESS, REG_DWORD, &address, &n, scratch) &&
                    n == sizeof address && HIWORD(address) <= 31 && LOWORD(address) <= 7) {
                    out->route.pci_address = 1;
                    out->route.bus = (BYTE)bus;
                    out->route.device = (BYTE)HIWORD(address);
                    out->route.function = (BYTE)LOWORD(address);
                }
            }
            return;
        }
        if (!r->pnp.parent || !cf_r4_charge(budget, usb_part, 0) ||
            r->pnp.parent(&next, node, 0)) return;
        if (hub && !root && out->physical_known && out->physical == node && next != node) {
            /* The port's immediate parent must still match before
             * borrowing the branch read for this hub. */
            if (!hub->read) {
                r4_read_ancestry(r, budget, 1, nt, next, &parent, scratch, NULL, NULL, 0);
                hub->read = 1;
                hub->node = next;
                hub->route = parent.route;
            }
            if (next == hub->node && hub->route.root_known) {
                CopyMemory(location, out->route.location, sizeof location);
                out->route = hub->route;
                CopyMemory(out->route.location, location, sizeof location);
                if (gap || !depth || out->route.depth == sizeof out->route.ports ||
                    (next != out->route.root_node && !out->route.depth)) out->route.depth = 0;
                else out->route.ports[out->route.depth++] = reverse[0];
                return;
            }
        }
        node = next;
    }
}

void cf_r4_usb_walk(const struct cf_readers *r, struct cf_read_budget *budget, ULONG node,
                    struct cf_usb_node *out, char *scratch, struct cf_hub_ancestry *hub,
                    const struct cf_usb_node *physical)
{
    r4_read_ancestry(r, budget, 1, r->nt, node, out, scratch, hub, physical, 0);
}

struct cf_ancestry_entry {
    ULONG node;
    int usb_part, map_only;
    struct cf_usb_node evidence;
};

static void r4_cached_ancestry(const struct cf_readers *r, struct cf_read_budget *budget,
                    int usb_part, int nt, ULONG node, struct cf_usb_node *out,
                    char *scratch, int map_only)
{
    struct cf_pnp_index *index = r->index;
    unsigned i;
    if (index) {
        for (i = 0; i < index->ancestors; ++i) {
            if (index->ancestry[i].node == node && index->ancestry[i].usb_part == usb_part &&
                index->ancestry[i].map_only == map_only) {
                *out = index->ancestry[i].evidence;
                return;
            }
        }
    }
    r4_read_ancestry(r, budget, usb_part, nt, node, out, scratch, NULL, NULL, map_only);
    if (!index || budget->cut || (!usb_part && budget->early_cut) ||
        (!out->physical_known && (!usb_part || map_only || !out->route.controller_known)) ||
        index->ancestors >= CF_PNP_MAX_NODES) return;
    if (!index->ancestry)
        index->ancestry = GlobalAlloc(GMEM_FIXED, CF_PNP_MAX_NODES * sizeof *index->ancestry);
    if (index->ancestry) {
        struct cf_ancestry_entry *entry = &index->ancestry[index->ancestors++];
        entry->node = node;
        entry->usb_part = usb_part;
        entry->map_only = map_only;
        entry->evidence = *out;
    }
}

void cf_r4_ancestry(const struct cf_readers *r, struct cf_read_budget *budget, int usb_part,
                    int nt, ULONG node, struct cf_usb_node *out, char *scratch)
{
    r4_cached_ancestry(r, budget, usb_part, nt, node, out, scratch, 0);
}

void cf_r4_usb_map(const struct cf_readers *r, struct cf_read_budget *budget, ULONG node,
                   struct cf_usb_node *out, char *scratch)
{
    r4_cached_ancestry(r, budget, 1, r->nt, node, out, scratch, 1);
}

int cf_r4_pnp_index(struct cf_pnp_index *index, const struct cf_readers *r,
                     struct cf_read_budget *budget, int usb_part)
{
    static const char *const enumerators[] = {"USB", "HID"};
    unsigned pass, i;
    DWORD error;
    SP_DEVINFO_DATA data;
    if (index->nodes && (!usb_part || !index->paused)) return index->complete;
    if (!r->pnp.devices || !r->pnp.node || !r->pnp.destroy || !r->io.error) return 0;
    if (!index->nodes) {
        index->set[0] = index->set[1] = INVALID_HANDLE_VALUE;
        index->nodes = GlobalAlloc(GMEM_FIXED, CF_PNP_MAX_NODES * sizeof *index->nodes);
        if (!index->nodes) return 0;
    }
    index->paused = 0;
    for (; index->pass < sizeof enumerators / sizeof enumerators[0]; ++index->pass) {
        pass = index->pass;
        if (index->set[pass] == INVALID_HANDLE_VALUE) {
            if (!cf_r4_charge(budget, usb_part, 0)) goto limit;
            index->set[pass] = r->pnp.devices(NULL, enumerators[pass], NULL,
                                             DIGCF_PRESENT | DIGCF_ALLCLASSES);
            if (index->set[pass] == INVALID_HANDLE_VALUE) {
                error = r->io.error(r->context);
                if (error == ERROR_INVALID_DATA || error == ERROR_FILE_NOT_FOUND) continue;
                return 0;
            }
        }
        for (;; ++index->item) {
            if (!cf_r4_charge(budget, usb_part, 0)) goto limit;
            cf_zero(&data, sizeof data);
            data.cbSize = sizeof data;
            if (!r->pnp.node(index->set[pass], index->item, &data)) {
                if (r->io.error(r->context) != ERROR_NO_MORE_ITEMS) return 0;
                break;
            }
            for (i = 0; i < index->count && index->nodes[i].data.DevInst != data.DevInst; ++i) {}
            if (i < index->count) continue;
            if (index->count == CF_PNP_MAX_NODES) return 0;
            index->nodes[i].data = data;
            index->nodes[i].enumerator = (BYTE)pass;
            ++index->count;
        }
        index->item = 0;
    }
    index->complete = 1;
    return 1;

limit:
    index->paused = !usb_part && budget->early_cut;
    return 0;
}

void cf_r4_free_index(struct cf_pnp_index *index, const struct cf_readers *r)
{
    unsigned i;
    if (index->nodes) {
        for (i = 0; i < 2; ++i)
            if (index->set[i] != INVALID_HANDLE_VALUE) r->pnp.destroy(index->set[i]);
        GlobalFree(index->nodes);
    }
    if (index->ancestry) GlobalFree(index->ancestry);
    cf_zero(index, sizeof *index);
}
