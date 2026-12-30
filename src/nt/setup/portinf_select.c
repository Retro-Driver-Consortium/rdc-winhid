/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "portinf_api.h"
#include "../../include/apple-id.h"
#include "portinf_x86.h"
#include "realsys.h"
#include "setupreal.h"

/* nt-x86 durable identity, the driver a device runs on and the per-role
 * selectors (record 0011, section 7.6.8 item 3). Every read is exact: an unreadable,
 * truncated, mistyped or ambiguous value answers PORT_CONFLICT, and
 * every device set, registry key and INF handle opened here is closed
 * before the function returns, on every path.
 *
 * Status conventions beyond the interface comments:
 * - x86_identity returns PORT_NO_CHANGE when the instance is not in the
 *   device set at all (qualified absence); out then holds only the ID.
 * - x86_select for X86_HIDI takes the verified platform bus function as
 *   parent; the child roles take their parent role's current selection. */

#define CR_OK 0UL
#define CR_NO_SUCH_DEVNODE 0x0DUL
#define WALK_LIMIT 65535U
#define LINE_LIMIT 4096U
#define PARENT_DEPTH 32U
#define DECORATIONS 8U
#define ROOT_DEVNODE "HTREE\\ROOT\\0"
#define MOUSE_CLASS "{4D36E96F-E325-11CE-BFC1-08002BE10318}"
#define SMBUS_CLASS_ID "PCI\\CC_0C05"

typedef BOOL (WINAPI *S_Property)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, PDWORD, PBYTE, DWORD, PDWORD);
typedef DWORD (WINAPI *S_Status)(PULONG, PULONG, DWORD, ULONG);
typedef DWORD (WINAPI *S_Parent)(PDWORD, DWORD, ULONG);
typedef DWORD (WINAPI *S_DeviceId)(DWORD, PSTR, ULONG, ULONG);
typedef HINF (WINAPI *S_OpenInf)(PCSTR, PCSTR, DWORD, PUINT);
typedef VOID (WINAPI *S_CloseInf)(HINF);
typedef BOOL (WINAPI *S_FirstLine)(HINF, PCSTR, PCSTR, PINFCONTEXT);
typedef BOOL (WINAPI *S_NextLine)(PINFCONTEXT, PINFCONTEXT);
typedef BOOL (WINAPI *S_Field)(PINFCONTEXT, DWORD, PSTR, DWORD, PDWORD);

struct sel_api {
    struct inf_api inf;
    S_Property property;
    P_OpenDriverKey driver_key;
    P_QueryValue query;
    P_CloseKey close_key;
    S_Status status;
    S_Parent parent;
    S_DeviceId device_id;
    S_OpenInf open_inf;
    S_CloseInf close_inf;
    S_FirstLine first;
    S_NextLine next;
    S_Field field;
};

static int load(const struct x86_state *st, struct sel_api *a)
{
    if (!st || !st->r)
        return 0;
    real_zero(a, sizeof(*a));
    if (!real_inf_api_load(st->r, &a->inf))
        return 0;
    a->property = (S_Property)real_resolve("setupapi.dll", "SetupDiGetDeviceRegistryPropertyA", OS_OTHER);
    a->driver_key = (P_OpenDriverKey)real_resolve("setupapi.dll", "SetupDiOpenDevRegKey", OS_OTHER);
    a->query = (P_QueryValue)real_resolve("advapi32.dll", "RegQueryValueExA", OS_OTHER);
    a->close_key = (P_CloseKey)real_resolve("advapi32.dll", "RegCloseKey", OS_OTHER);
    a->status = (S_Status)real_resolve("cfgmgr32.dll", "CM_Get_DevNode_Status", OS_OTHER);
    a->parent = (S_Parent)real_resolve("cfgmgr32.dll", "CM_Get_Parent", OS_OTHER);
    a->device_id = (S_DeviceId)real_resolve("cfgmgr32.dll", "CM_Get_Device_IDA", OS_OTHER);
    a->open_inf = (S_OpenInf)real_resolve("setupapi.dll", "SetupOpenInfFileA", OS_OTHER);
    a->close_inf = (S_CloseInf)real_resolve("setupapi.dll", "SetupCloseInfFile", OS_OTHER);
    a->first = (S_FirstLine)real_resolve("setupapi.dll", "SetupFindFirstLineA", OS_OTHER);
    a->next = (S_NextLine)real_resolve("setupapi.dll", "SetupFindNextLine", OS_OTHER);
    a->field = (S_Field)real_resolve("setupapi.dll", "SetupGetStringFieldA", OS_OTHER);
    return a->property && a->driver_key && a->query && a->close_key &&
           a->status && a->parent && a->device_id && a->open_inf && a->close_inf &&
           a->first && a->next && a->field;
}

/* --- text helpers ------------------------------------------------------ */

static int same(const char *a, const char *b)
{
    return !lstrcmpiA(a, b);
}

static void copy_bytes(void *to, const void *from, unsigned n)
{
    unsigned char *d = to;
    const unsigned char *s = from;
    while (n--)
        *d++ = *s++;
}

static int put_text(char *out, unsigned size, const char *in)
{
    if ((unsigned)lstrlenA(in) + 1 > size)
        return 0;
    lstrcpyA(out, in);
    return 1;
}

/* Length of the enumerator part of an ID ("PCI" of "PCI\VEN_..."). */
static unsigned enumerator_length(const char *id)
{
    unsigned n = 0;
    while (id[n] && id[n] != '\\')
        ++n;
    return id[n] == '\\' ? n : 0;
}

static int same_enumerator(const char *a, const char *b)
{
    unsigned n = enumerator_length(a), i;
    if (!n || n != enumerator_length(b))
        return 0;
    for (i = 0; i < n; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z')
            x = (char)(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z')
            y = (char)(y - 'a' + 'A');
        if (x != y)
            return 0;
    }
    return 1;
}

/* A nonempty REG_MULTI_SZ: strings, each nonempty, then the final NUL. */
static int multi_valid(const char *b, unsigned length)
{
    unsigned i;
    if (length < 2 || !b[0])
        return 0;
    if (b[length - 1] || b[length - 2])
        return 0;
    for (i = 0; i + 2 < length; ++i)
        if (!b[i] && !b[i + 1])
            return 0;
    return 1;
}

static int multi_has(const char *b, unsigned length, const char *id)
{
    unsigned i = 0;
    while (i < length && b[i]) {
        if (same(b + i, id))
            return 1;
        i += (unsigned)lstrlenA(b + i) + 1;
    }
    return 0;
}

static int same_chain(const char *a, const char *b)
{
    unsigned i = 0, j = 0;
    for (;;) {
        if (!a[i] || !b[j])
            return !a[i] && !b[j];
        if (!same(a + i, b + j))
            return 0;
        i += (unsigned)lstrlenA(a + i) + 1;
        j += (unsigned)lstrlenA(b + j) + 1;
        if (i >= X86_CHAIN || j >= X86_CHAIN)
            return 0;
    }
}

/* Exactly four decimal parts, each at most 65535. */
static int parse_version(const char *text, unsigned long *high, unsigned long *low)
{
    unsigned long part[4];
    unsigned n = 0, digits;
    while (n < 4) {
        part[n] = 0;
        for (digits = 0; *text >= '0' && *text <= '9'; ++text, ++digits) {
            part[n] = part[n] * 10 + (unsigned long)(*text - '0');
            if (digits == 5 || part[n] > 65535UL)
                return 0;
        }
        if (!digits)
            return 0;
        ++n;
        if (n < 4 && *text++ != '.')
            return 0;
    }
    if (*text)
        return 0;
    *high = (part[0] << 16) | part[1];
    *low = (part[2] << 16) | part[3];
    return 1;
}

static unsigned os_of(const struct x86_state *st)
{
    return (unsigned)(st->r->os_major * 256 + st->r->os_minor);
}

static int role_applies(const struct x86_state *st, enum x86_role role)
{
    unsigned os;
    if ((unsigned)role >= X86_ROLE_COUNT)
        return 0;
    os = os_of(st);
    return x86_packages[role].role == role && os >= x86_packages[role].os_low &&
           os <= x86_packages[role].os_high;
}

/* --- exact reads ------------------------------------------------------- */

/* PORT_OK with the bytes, PORT_NO_CHANGE when the property is absent,
 * PORT_CONFLICT for any other failure, a wrong type or truncation. */
static enum setup_status read_property(const struct sel_api *a, HDEVINFO h, PSP_DEVINFO_DATA d,
                                       DWORD property, DWORD type, void *buffer, unsigned size,
                                       unsigned *length)
{
    DWORD kind = 0, required = 0;
    real_zero(buffer, size);
    *length = 0;
    if (!a->property(h, d, property, &kind, buffer, size, &required))
        return GetLastError() == ERROR_INVALID_DATA ? PORT_NO_CHANGE : PORT_CONFLICT;
    if (kind != type || required > size)
        return PORT_CONFLICT;
    *length = required;
    return PORT_OK;
}

static enum setup_status read_text_property(const struct sel_api *a, HDEVINFO h,
                                            PSP_DEVINFO_DATA d, DWORD property,
                                            char *out, unsigned size)
{
    unsigned length;
    enum setup_status status = read_property(a, h, d, property, REG_SZ, out, size, &length);
    if (status == PORT_OK &&
        (!length || out[length - 1] || (unsigned)lstrlenA(out) + 1 != length || !out[0]))
        status = PORT_CONFLICT;
    if (status != PORT_OK)
        out[0] = 0;
    return status;
}

static enum setup_status read_list(const struct sel_api *a, HDEVINFO h, PSP_DEVINFO_DATA d,
                                   DWORD property, char *out, unsigned *length)
{
    enum setup_status status = read_property(a, h, d, property, REG_MULTI_SZ, out, X86_ID_LIST,
                                             length);
    /* Windows XP gives a HID collection two NULs for its compatible IDs: an
     * empty list, which is no list. NULs behind the end of one mean nothing. */
    while (status == PORT_OK && *length > 2 && !out[*length - 1] && !out[*length - 2] && !out[*length - 3])
        --*length;
    if (status == PORT_OK && !out[0] && (*length < 2 || (*length == 2 && !out[1]))) {
        *length = 0;
        return PORT_OK;
    }
    if (status == PORT_OK && !multi_valid(out, *length))
        return PORT_CONFLICT;
    if (status == PORT_NO_CHANGE)
        return PORT_OK;
    return status;
}

/* SetupAPI has one error for a value that is not there and for one it
 * cannot give. The value itself tells them apart; an empty list is none, and
 * one that cannot be looked at stays an absent one. */
static int filter_damaged(const struct sel_api *a, HDEVINFO h, PSP_DEVINFO_DATA d, DWORD property)
{
    typedef LONG (WINAPI *P_OpenKey)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
    static const char enumerated[] = "SYSTEM\\CurrentControlSet\\Enum\\";
    P_OpenKey open = (P_OpenKey)real_resolve("advapi32.dll", "RegOpenKeyExA", OS_OTHER);
    char path[sizeof(enumerated) + SETUP_ROOT];
    HKEY key;
    DWORD type = 0, length = 0;
    LONG result;
    lstrcpyA(path, enumerated);
    if (!open || !a->inf.instance(h, d, path + sizeof(enumerated) - 1, SETUP_ROOT, NULL) ||
        !real_inf_terminated(path + sizeof(enumerated) - 1, SETUP_ROOT) ||
        open(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    result = a->query(key, property == SPDRP_UPPERFILTERS ? "UpperFilters" : "LowerFilters",
                      NULL, &type, NULL, &length);
    a->close_key(key);
    return result == ERROR_SUCCESS && (type != REG_MULTI_SZ || length > 2);
}

/* Exact typed filter value or absence. */
static enum setup_status read_filter(const struct sel_api *a, HDEVINFO h, PSP_DEVINFO_DATA d,
                                     DWORD property, unsigned char *out, unsigned *length,
                                     int *present)
{
    enum setup_status status = read_property(a, h, d, property, REG_MULTI_SZ, out, X86_FILTERS,
                                             length);
    *present = status == PORT_OK;
    if (status == PORT_OK && !multi_valid((const char *)out, *length))
        return PORT_CONFLICT;
    if (status == PORT_NO_CHANGE)
        return filter_damaged(a, h, d, property) ? PORT_CONFLICT : PORT_OK;
    return status;
}

static enum setup_status read_key_text(const struct sel_api *a, HKEY key, const char *name,
                                       char *out, unsigned size, int required)
{
    DWORD type = 0, length = size;
    LONG result;
    real_zero(out, size);
    result = a->query(key, name, NULL, &type, (LPBYTE)out, &length);
    if (result == ERROR_FILE_NOT_FOUND)
        return required ? PORT_CONFLICT : PORT_OK;
    if (result != ERROR_SUCCESS || type != REG_SZ || !length || length > size ||
        out[length - 1] || (unsigned)lstrlenA(out) + 1 != length || (required && !out[0])) {
        out[0] = 0;
        return PORT_CONFLICT;
    }
    return PORT_OK;
}

/* Reopen the exact instance in a fresh set and read its ID back. */
static enum setup_status open_exact(const struct sel_api *a, const char *instance, HDEVINFO *h,
                                    PSP_DEVINFO_DATA d, char *canonical)
{
    char id[SETUP_ROOT];
    *h = INVALID_HANDLE_VALUE;
    if (!instance || !instance[0] || !real_inf_terminated(instance, SETUP_ROOT))
        return PORT_CONFLICT;
    *h = a->inf.create(NULL, NULL);
    if (*h == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    real_zero(d, sizeof(*d));
    d->cbSize = sizeof(*d);
    if (!a->inf.open(*h, instance, NULL, 0, d)) {
        enum setup_status status = GetLastError() == ERROR_NO_SUCH_DEVINST ? PORT_NO_CHANGE :
                                   PORT_CONFLICT;
        a->inf.destroy(*h);
        *h = INVALID_HANDLE_VALUE;
        return status;
    }
    real_zero(id, sizeof(id));
    if (!a->inf.instance(*h, d, id, sizeof(id), NULL) || !id[0] ||
        !real_inf_terminated(id, sizeof(id)) || !same(id, instance)) {
        a->inf.destroy(*h);
        *h = INVALID_HANDLE_VALUE;
        return PORT_CONFLICT;
    }
    if (canonical)
        lstrcpyA(canonical, id);
    return PORT_OK;
}

/* Parent chain through CM_Get_Parent and CM_Get_Device_IDA up to the
 * root devnode. A nonpresent node without a parent link has an empty
 * chain; any other chain must end at the root. */
static enum setup_status read_parents(const struct sel_api *a, DWORD node, const char *self,
                                      enum inf_presence presence, char *out)
{
    char id[SETUP_ROOT];
    DWORD parent;
    unsigned used = 0, depth, length;
    const char *last = NULL;
    DWORD cr;
    real_zero(out, X86_CHAIN);
    for (depth = 0; depth < PARENT_DEPTH; ++depth) {
        parent = 0;
        cr = a->parent(&parent, node, 0);
        if (cr == CR_NO_SUCH_DEVNODE)
            break;
        if (cr != CR_OK || !parent)
            return PORT_CONFLICT;
        real_zero(id, sizeof(id));
        if (a->device_id(parent, id, sizeof(id), 0) != CR_OK || !id[0] ||
            !real_inf_terminated(id, sizeof(id)))
            return PORT_CONFLICT;
        length = (unsigned)lstrlenA(id) + 1;
        if (used + length + 1 > X86_CHAIN)
            return PORT_CONFLICT;
        copy_bytes(out + used, id, length);
        last = out + used;
        used += length;
        node = parent;
    }
    if (depth == PARENT_DEPTH)
        return PORT_CONFLICT;
    out[used] = 0;
    if (!last)
        return same(self, ROOT_DEVNODE) || presence == INF_NONPRESENT ? PORT_OK : PORT_CONFLICT;
    return same(last, ROOT_DEVNODE) ? PORT_OK : PORT_CONFLICT;
}

static enum setup_status identity_of(const struct sel_api *a, HDEVINFO h, PSP_DEVINFO_DATA d,
                                     struct x86_instance *out)
{
    ULONG status = 0, problem = 0;
    DWORD cr;
    enum setup_status result;
    result = read_list(a, h, d, SPDRP_HARDWAREID, out->hardware, &out->hardware_len);
    if (result == PORT_OK)
        result = read_list(a, h, d, SPDRP_COMPATIBLEIDS, out->compatible, &out->compatible_len);
    if (result == PORT_OK) {
        result = read_text_property(a, h, d, SPDRP_CLASSGUID, out->class_guid, X86_GUID);
        if (result == PORT_NO_CHANGE)
            result = PORT_OK;
        else if (result == PORT_OK && lstrlenA(out->class_guid) != X86_GUID - 1)
            result = PORT_CONFLICT;
    }
    if (result != PORT_OK)
        return result;
    cr = a->status(&status, &problem, d->DevInst, 0);
    if (cr == CR_OK) {
        out->presence = INF_PRESENT;
        out->cm_status = status;
        out->cm_problem = problem;
    } else if (cr == CR_NO_SUCH_DEVNODE) {
        out->presence = INF_NONPRESENT;
    } else {
        out->presence = INF_UNRESOLVED;
    }
    return read_parents(a, d->DevInst, out->id, out->presence, out->parents);
}

enum setup_status x86_identity(struct x86_state *st, const char *instance, struct x86_instance *out)
{
    struct sel_api a;
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    enum setup_status status;
    if (!out)
        return PORT_CONFLICT;
    real_zero(out, sizeof(*out));
    if (!load(st, &a))
        return PORT_CONFLICT;
    status = open_exact(&a, instance, &h, &d, out->id);
    if (status == PORT_NO_CHANGE) {
        put_text(out->id, sizeof(out->id), instance);
        return status;
    }
    if (status != PORT_OK)
        return PORT_CONFLICT;
    status = identity_of(&a, h, &d, out);
    a.inf.destroy(h);
    if (status != PORT_OK) {
        real_zero(out, sizeof(*out));
        return PORT_CONFLICT;
    }
    return PORT_OK;
}

/* Same durable identity: instance ID and parent chain without case,
 * class GUID without case, the exact hardware and compatible ID bytes
 * and the presence. Device handles and list positions never count. */
int x86_identity_match(const struct x86_instance *a, const struct x86_instance *b)
{
    unsigned i;
    if (!a->id[0] || !same(a->id, b->id) || a->presence != b->presence ||
        a->presence == INF_UNRESOLVED || !same(a->class_guid, b->class_guid) ||
        a->hardware_len != b->hardware_len || a->compatible_len != b->compatible_len ||
        !same_chain(a->parents, b->parents))
        return 0;
    for (i = 0; i < a->hardware_len; ++i)
        if (a->hardware[i] != b->hardware[i])
            return 0;
    for (i = 0; i < a->compatible_len; ++i)
        if (a->compatible[i] != b->compatible[i])
            return 0;
    return 1;
}

/* --- binding and filters ---------------------------------------------- */

static enum setup_status instance_filters(const struct sel_api *a, HDEVINFO h, PSP_DEVINFO_DATA d,
                                          struct x86_binding *b)
{
    enum setup_status status = read_filter(a, h, d, SPDRP_UPPERFILTERS, b->upper, &b->upper_len,
                                           &b->upper_present);
    if (status == PORT_OK)
        status = read_filter(a, h, d, SPDRP_LOWERFILTERS, b->lower, &b->lower_len,
                             &b->lower_present);
    return status;
}

static int bare_name(const char *name)
{
    unsigned i;
    if (!name[0])
        return 0;
    for (i = 0; name[i]; ++i)
        if (name[i] == '\\' || name[i] == '/' || name[i] == ':')
            return 0;
    return 1;
}

static enum setup_status driver_values(const struct sel_api *a, HKEY key, struct x86_binding *b)
{
    char version[64];
    enum setup_status status;
    status = read_key_text(a, key, "InfPath", b->inf_path, sizeof(b->inf_path), 1);
    if (status == PORT_OK)
        status = read_key_text(a, key, "InfSection", b->section, sizeof(b->section), 1);
    if (status == PORT_OK)
        status = read_key_text(a, key, "InfSectionExt", b->extension, sizeof(b->extension), 0);
    if (status == PORT_OK)
        status = read_key_text(a, key, "MatchingDeviceId", b->matching_id, sizeof(b->matching_id), 1);
    if (status == PORT_OK)
        status = read_key_text(a, key, "DriverVersion", version, sizeof(version), 1);
    if (status == PORT_OK)
        status = read_key_text(a, key, "ProviderName", b->provider, sizeof(b->provider), 1);
    if (status != PORT_OK)
        return status;
    if (!bare_name(b->inf_path) || !parse_version(version, &b->version_high, &b->version_low))
        return PORT_CONFLICT;
    return PORT_OK;
}

enum setup_status x86_binding_read(struct x86_state *st, const char *instance, struct x86_binding *b)
{
    struct sel_api a;
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    HKEY key;
    enum setup_status status;
    if (!b)
        return PORT_CONFLICT;
    real_zero(b, sizeof(*b));
    if (!load(st, &a))
        return PORT_CONFLICT;
    status = open_exact(&a, instance, &h, &d, NULL);
    if (status != PORT_OK)
        return PORT_CONFLICT;
    status = read_text_property(&a, h, &d, SPDRP_SERVICE, b->service, sizeof(b->service));
    if (status == PORT_NO_CHANGE)
        status = PORT_OK;
    if (status == PORT_OK) {
        key = a.driver_key(h, &d, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
        if (key == (HKEY)INVALID_HANDLE_VALUE || !key) {
            /* A service without a driver key is half a binding. */
            if (GetLastError() == ERROR_KEY_DOES_NOT_EXIST && !b->service[0])
                b->unbound = 1;
            else
                status = PORT_CONFLICT;
        } else {
            status = driver_values(&a, key, b);
            a.close_key(key);
        }
    }
    if (status == PORT_OK)
        status = instance_filters(&a, h, &d, b);
    a.inf.destroy(h);
    if (status != PORT_OK) {
        real_zero(b, sizeof(*b));
        return PORT_CONFLICT;
    }
    return PORT_OK;
}

/* --- device walks ------------------------------------------------------ */

typedef enum setup_status (*walk_visit)(void *, const struct sel_api *, HDEVINFO,
                                        PSP_DEVINFO_DATA, const char *);

/* Every member of the all-class set, or of its present pass, through the
 * documented end-of-list result. */
static enum setup_status walk(const struct sel_api *a, int present, walk_visit visit, void *context)
{
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    char id[SETUP_ROOT];
    DWORD index;
    enum setup_status status = PORT_CONFLICT;
    h = a->inf.get_class(NULL, NULL, NULL, DIGCF_ALLCLASSES | (present ? DIGCF_PRESENT : 0));
    if (h == INVALID_HANDLE_VALUE)
        return PORT_CONFLICT;
    for (index = 0; index <= WALK_LIMIT; ++index) {
        real_zero(&d, sizeof(d));
        d.cbSize = sizeof(d);
        if (!a->inf.enum_device(h, index, &d)) {
            status = GetLastError() == ERROR_NO_MORE_ITEMS ? PORT_OK : PORT_CONFLICT;
            break;
        }
        real_zero(id, sizeof(id));
        if (!a->inf.instance(h, &d, id, sizeof(id), NULL) || !id[0] ||
            !real_inf_terminated(id, sizeof(id))) {
            status = PORT_CONFLICT;
            break;
        }
        status = visit(context, a, h, &d, id);
        if (status != PORT_OK)
            break;
        status = PORT_CONFLICT;
    }
    a->inf.destroy(h);
    return status;
}

/* --- selectors --------------------------------------------------------- */

struct membership {
    const char *id;
    unsigned found;
};

static enum setup_status member_visit(void *context, const struct sel_api *a, HDEVINFO h,
                                      PSP_DEVINFO_DATA d, const char *id)
{
    struct membership *m = context;
    (void)a;
    (void)h;
    (void)d;
    if (same(m->id, id))
        ++m->found;
    return PORT_OK;
}

/* The present pass must name a present instance exactly once. */
static enum setup_status in_present_pass(const struct sel_api *a, const char *id)
{
    struct membership m;
    enum setup_status status;
    m.id = id;
    m.found = 0;
    status = walk(a, 1, member_visit, &m);
    return status == PORT_OK && m.found == 1 ? PORT_OK : PORT_CONFLICT;
}

struct pick {
    struct x86_state *st;
    enum x86_role role;
    const struct x86_instance *parent;
    const char *reference;              /* ID whose enumerator gates the walk */
    unsigned count;
    struct x86_instance *found;         /* the first match */
    struct x86_instance candidate;
};

static int role_match(const struct pick *p, const struct x86_instance *i)
{
    const struct x86_package *pkg = &x86_packages[p->role];
    switch (p->role) {
    case X86_PS2:
        return 1;
    case X86_SMB:
        return multi_has(i->hardware, i->hardware_len, SMBUS_CLASS_ID) ||
               multi_has(i->compatible, i->compatible_len, SMBUS_CLASS_ID);
    default:
        return pkg->hardware_id && multi_has(i->hardware, i->hardware_len, pkg->hardware_id) &&
               i->parents[0] && same(i->parents, p->parent->id);
    }
}

static enum setup_status pick_visit(void *context, const struct sel_api *a, HDEVINFO h,
                                    PSP_DEVINFO_DATA d, const char *id)
{
    struct pick *p = context;
    char text[SETUP_ROOT];
    enum setup_status status;
    if (p->role == X86_PS2) {
        status = read_text_property(a, h, d, SPDRP_CLASSGUID, text, sizeof(text));
        if (status == PORT_NO_CHANGE || (status == PORT_OK && !same(text, MOUSE_CLASS)))
            return PORT_OK;
        if (status != PORT_OK)
            return PORT_CONFLICT;
        status = read_text_property(a, h, d, SPDRP_SERVICE, text, sizeof(text));
        if (status == PORT_NO_CHANGE || (status == PORT_OK && !same(text, "i8042prt")))
            return PORT_OK;
        if (status != PORT_OK)
            return PORT_CONFLICT;
    } else if (!same_enumerator(id, p->reference)) {
        return PORT_OK;
    }
    status = x86_identity(p->st, id, &p->candidate);
    if (status != PORT_OK || p->candidate.presence == INF_UNRESOLVED)
        return PORT_CONFLICT;
    if (p->candidate.presence != INF_PRESENT || !role_match(p, &p->candidate))
        return PORT_OK;
    if (++p->count > 1)
        return PORT_CONFLICT;
    copy_bytes(p->found, &p->candidate, sizeof(p->candidate));
    return PORT_OK;
}

enum setup_status x86_select(struct x86_state *st, enum x86_role role,
                             const struct x86_instance *parent, struct x86_instance *out)
{
    struct sel_api a;
    struct pick p;
    struct x86_instance fresh;
    const struct x86_package *pkg;
    enum setup_status status;
    if (!st || !out || (unsigned)role >= X86_ROLE_COUNT)
        return PORT_CONFLICT;
    real_zero(out, sizeof(*out));
    st->selected &= ~(1u << role);
    if (role == X86_PAD2 || role == X86_PADX || role == X86_TOUCH || role == X86_TOUCH7 || role == X86_UTOUCH || role == X86_UTOUCH7 || role == X86_UAPPLE || !role_applies(st, role) || !load(st, &a))
        return PORT_CONFLICT;
    pkg = &x86_packages[role];
    real_zero(&p, sizeof(p));
    p.st = st;
    p.role = role;
    p.found = out;
    if (role == X86_PS2 || role == X86_SMB) {
        if (parent)
            return PORT_CONFLICT;
        p.reference = SMBUS_CLASS_ID;
    } else if (role != X86_PS2) {
        if (!parent || !pkg->hardware_id)
            return PORT_CONFLICT;
        if (pkg->parent != X86_ROLE_COUNT &&
            ((unsigned)pkg->parent >= X86_ROLE_COUNT || !(st->selected & (1u << pkg->parent)) ||
             !x86_identity_match(parent, &st->selection[pkg->parent])))
            return PORT_CONFLICT;
        if (x86_identity(st, parent->id, &fresh) != PORT_OK || fresh.presence != INF_PRESENT ||
            !x86_identity_match(parent, &fresh))
            return PORT_CONFLICT;
        p.parent = parent;
        p.reference = pkg->hardware_id;
    }
    status = walk(&a, 0, pick_visit, &p);
    if (status == PORT_OK && p.count != 1)
        status = PORT_CONFLICT;
    if (status == PORT_OK)
        status = in_present_pass(&a, out->id);
    if (status != PORT_OK) {
        real_zero(out, sizeof(*out));
        return PORT_CONFLICT;
    }
    copy_bytes(&st->selection[role], out, sizeof(*out));
    st->selected |= 1u << role;
    return PORT_OK;
}

/* --- INF reads --------------------------------------------------------- */

/* PORT_OK with the field, PORT_NO_CHANGE past the last field of the line
 * and PORT_CONFLICT for any other failure, including truncation. */
static enum setup_status get_field(const struct sel_api *a, PINFCONTEXT line, unsigned index,
                                   char *out, unsigned size)
{
    DWORD required = 0;
    real_zero(out, size);
    if (a->field(line, index, out, size, &required))
        return real_inf_terminated(out, size) ? PORT_OK : PORT_CONFLICT;
    out[0] = 0;
    return GetLastError() == ERROR_INVALID_PARAMETER ? PORT_NO_CHANGE : PORT_CONFLICT;
}

/* PORT_OK on the next line, PORT_NO_CHANGE at the end of the section. */
static enum setup_status next_line(const struct sel_api *a, PINFCONTEXT line)
{
    if (a->next(line, line))
        return PORT_OK;
    return GetLastError() == ERROR_LINE_NOT_FOUND ? PORT_NO_CHANGE : PORT_CONFLICT;
}

static HINF open_package_inf(const struct sel_api *a, const char *dir, const char *name)
{
    char path[SETUP_ROOT];
    unsigned n;
    if (!dir || !name || !real_inf_terminated(dir, SETUP_ROOT))
        return INVALID_HANDLE_VALUE;
    n = (unsigned)lstrlenA(dir);
    if (!n || n + 1 + (unsigned)lstrlenA(name) + 1 > sizeof(path))
        return INVALID_HANDLE_VALUE;
    lstrcpyA(path, dir);
    if (path[n - 1] != '\\')
        path[n++] = '\\';
    lstrcpyA(path + n, name);
    return a->open_inf(path, NULL, INF_STYLE_WIN4, NULL);
}

struct decoration {
    unsigned version;
    int arch;
};

/* TargetOSVersion NT[arch][.major[.minor[.type]]] for x86, or for amd64,
 * where Windows reads only sections that name the architecture. Type 1 is
 * a workstation, which Setup takes the system for; it only decides which
 * IDs are offered. Return 1 when it applies to os, 0 when not, -1 when it
 * cannot be judged here (an unknown architecture, a suite mask, or a
 * malformed version). */
static int decoration_applies(const char *text, unsigned os, int amd64, struct decoration *out)
{
    unsigned part[3], parts = 0, digits;
    int other = amd64; /* well formed, for another architecture */
    const char *p = text;
    if ((p[0] != 'N' && p[0] != 'n') || (p[1] != 'T' && p[1] != 't'))
        return -1;
    p += 2;
    if (!*p || *p == '.') {
        out->arch = 0;
    } else if ((p[0] == 'x' || p[0] == 'X') && p[1] == '8' && p[2] == '6' &&
               (!p[3] || p[3] == '.')) {
        out->arch = 1;
        p += 3;
    } else {
        unsigned n = 0;
        while (p[n] && p[n] != '.')
            ++n;
        if (n == 5 && (p[0] == 'a' || p[0] == 'A') && (p[1] == 'm' || p[1] == 'M') &&
            (p[2] == 'd' || p[2] == 'D') && p[3] == '6' && p[4] == '4') {
            if (!amd64)
                return 0;
            out->arch = 1;
            other = 0;
            p += 5;
        } else if (n == 4 && (p[0] == 'i' || p[0] == 'I') && (p[1] == 'a' || p[1] == 'A') &&
                   p[2] == '6' && p[3] == '4')
            return 0;
        else
            return -1;
    }
    part[0] = part[1] = part[2] = 0;
    while (*p == '.') {
        ++p;
        if (parts == 3)
            return -1;
        for (digits = 0; *p >= '0' && *p <= '9'; ++p, ++digits) {
            part[parts] = part[parts] * 10 + (unsigned)(*p - '0');
            if (digits == 3)
                return -1;
        }
        if (!digits || part[parts] > 255)
            return -1;
        ++parts;
    }
    if (*p)
        return -1;
    out->version = part[0] * 256 + part[1];
    return !other && out->version <= os && (parts < 3 || part[2] == 1);
}

/* The models section Windows reads for this system from the single
 * [Manufacturer] line: Windows 2000 reads the undecorated name, XP and
 * later the applicable decoration that is at least as specific as every
 * other applicable one in both version and architecture, else the
 * undecorated name. Two incomparable or equal best decorations hold. An
 * x64 system never reads the undecorated name. */
static enum setup_status models_section(const struct sel_api *a, HINF h, unsigned os, int amd64,
                                        char *out, unsigned size)
{
    INFCONTEXT line;
    char base[128], text[128], names[DECORATIONS][128];
    struct decoration found[DECORATIONS], one;
    unsigned count = 0, index, i, best;
    enum setup_status status;
    int applies;
    if (!a->first(h, "Manufacturer", NULL, &line))
        return PORT_CONFLICT;
    status = get_field(a, &line, 1, base, sizeof(base));
    if (status != PORT_OK || !base[0])
        return PORT_CONFLICT;
    if (os >= 0x501) {
        for (index = 2;; ++index) {
            status = get_field(a, &line, index, text, sizeof(text));
            if (status == PORT_NO_CHANGE)
                break;
            if (status != PORT_OK || !text[0] || index > 2 + 4 * DECORATIONS)
                return PORT_CONFLICT;
            applies = decoration_applies(text, os, amd64, &one);
            if (applies < 0)
                return PORT_CONFLICT;
            if (!applies)
                continue;
            if (count == DECORATIONS)
                return PORT_CONFLICT;
            found[count] = one;
            lstrcpyA(names[count++], text);
        }
    }
    if (next_line(a, &line) != PORT_NO_CHANGE)
        return PORT_CONFLICT;
    if (!count)
        return !amd64 && put_text(out, size, base) ? PORT_OK : PORT_CONFLICT;
    for (best = 0; best < count; ++best) {
        for (i = 0; i < count; ++i)
            if (i != best && (found[i].version > found[best].version ||
                              found[i].arch > found[best].arch ||
                              (found[i].version == found[best].version &&
                               found[i].arch == found[best].arch)))
                break;
        if (i == count)
            break;
    }
    if (best == count || (unsigned)lstrlenA(base) + 1 + (unsigned)lstrlenA(names[best]) + 1 > size)
        return PORT_CONFLICT;
    lstrcpyA(out, base);
    i = (unsigned)lstrlenA(out);
    out[i++] = '.';
    lstrcpyA(out + i, names[best]);
    return PORT_OK;
}

/* Read every models line once: each names the role's install section and
 * a nonempty hardware ID. reference receives the first ID when every ID
 * shares its enumerator, else is left empty (no enumerator gate). */
static enum setup_status models_readable(const struct sel_api *a, HINF h, const char *models,
                                         const char *section, char *reference)
{
    INFCONTEXT line;
    char text[SETUP_ROOT];
    unsigned lines = 0, index;
    enum setup_status status;
    int gate = 1;
    reference[0] = 0;
    if (!section || !a->first(h, models, NULL, &line))
        return PORT_CONFLICT;
    for (;;) {
        status = get_field(a, &line, 1, text, sizeof(text));
        if (status != PORT_OK || !same(text, section))
            return PORT_CONFLICT;
        for (index = 2;; ++index) {
            status = get_field(a, &line, index, text, sizeof(text));
            if (status == PORT_NO_CHANGE && index > 2)
                break;
            if (status != PORT_OK || (index == 2 && !text[0]) || index > 64)
                return PORT_CONFLICT;
            if (!text[0])
                continue;
            if (!reference[0] && gate)
                lstrcpyA(reference, text);
            else if (gate && !same_enumerator(reference, text))
                gate = 0;
        }
        if (++lines > LINE_LIMIT)
            return PORT_CONFLICT;
        status = next_line(a, &line);
        if (status == PORT_NO_CHANGE)
            break;
        if (status != PORT_OK)
            return PORT_CONFLICT;
    }
    if (!gate || !enumerator_length(reference))
        reference[0] = 0;
    return PORT_OK;
}

/* PORT_OK when some models ID equals, without case, a string of the
 * instance's hardware ID list or, with compatible, of its compatible one;
 * PORT_NO_CHANGE when none does. */
static enum setup_status models_hold(const struct sel_api *a, HINF h, const char *models,
                                     const struct x86_instance *i, int compatible)
{
    INFCONTEXT line;
    char text[SETUP_ROOT];
    unsigned lines = 0, index;
    enum setup_status status;
    if (!a->first(h, models, NULL, &line))
        return PORT_CONFLICT;
    for (;;) {
        for (index = 2;; ++index) {
            status = get_field(a, &line, index, text, sizeof(text));
            if (status == PORT_NO_CHANGE && index > 2)
                break;
            if (status != PORT_OK || index > 64)
                return PORT_CONFLICT;
            if (text[0] && (multi_has(i->hardware, i->hardware_len, text) ||
                            (compatible && multi_has(i->compatible, i->compatible_len, text))))
                return PORT_OK;
        }
        if (++lines > LINE_LIMIT)
            return PORT_CONFLICT;
        status = next_line(a, &line);
        if (status == PORT_NO_CHANGE)
            return PORT_NO_CHANGE;
        if (status != PORT_OK)
            return PORT_CONFLICT;
    }
}

struct pads {
    struct x86_state *st;
    HINF inf;
    const char *models, *reference;
    struct x86_instance *out;
    unsigned limit, count;
    int games;                          /* the game pad roles */
    struct x86_instance candidate;
};

static enum setup_status pad_visit(void *context, const struct sel_api *a, HDEVINFO h,
                                   PSP_DEVINFO_DATA d, const char *id)
{
    struct pads *p = context;
    enum setup_status status;
    (void)h;
    (void)d;
    if (p->reference[0] && !same_enumerator(id, p->reference))
        return PORT_OK;
    status = x86_identity(p->st, id, &p->candidate);
    if (status != PORT_OK || p->candidate.presence == INF_UNRESOLVED)
        return PORT_CONFLICT;
    if (p->candidate.presence != INF_PRESENT)
        return PORT_OK;
    /* A composite device has a game pad's VID and PID as a whole, its other
     * functions included: it stays with Windows, and so do its interfaces,
     * which the INF does not name. */
    if (p->games && multi_has(p->candidate.compatible, p->candidate.compatible_len,
                              "USB\\COMPOSITE"))
        return PORT_OK;
    status = models_hold(a, p->inf, p->models, &p->candidate, 0);
    if (status == PORT_NO_CHANGE)
        return PORT_OK;
    if (status != PORT_OK || p->count == p->limit)
        return PORT_CONFLICT;
    copy_bytes(&p->out[p->count++], &p->candidate, sizeof(p->candidate));
    return PORT_OK;
}

/* The version of DriverVer in the package INF in dir. */
struct listing {
    struct x86_state *st;
    const char *ids, *parent;           /* the IDs, or the models of inf */
    HINF inf;
    const char *models;
    struct x86_instance *out;
    unsigned limit, count;
    struct x86_instance candidate;
};
static enum setup_status list_visit(void *context, const struct sel_api *a, HDEVINFO h,
                                    PSP_DEVINFO_DATA d, const char *id)
{
    struct listing *l = context;
    const char *want;
    enum setup_status status;
    (void)h;
    (void)d;
    /* Only devices that are there are in this walk. One that left it
     * since, or that cannot be read, is not one to bind. */
    if (x86_identity(l->st, id, &l->candidate) != PORT_OK || l->candidate.presence != INF_PRESENT ||
        (l->parent && !same(l->candidate.parents, l->parent)))
        return PORT_OK;
    if (l->models) {
        /* PCI\VEN and DEV alone are a compatible ID. */
        status = models_hold(a, l->inf, l->models, &l->candidate, 1);
        if (status != PORT_OK)
            return status == PORT_NO_CHANGE ? PORT_OK : status;
    } else {
        for (want = l->ids; *want; want += lstrlenA(want) + 1)
            if (multi_has(l->candidate.hardware, l->candidate.hardware_len, want) ||
                multi_has(l->candidate.compatible, l->candidate.compatible_len, want))
                break;
        if (!*want)
            return PORT_OK;
    }
    if (l->count == l->limit)
        return PORT_CONFLICT;
    copy_bytes(&l->out[l->count++], &l->candidate, sizeof(l->candidate));
    return PORT_OK;
}
enum setup_status x86_list(struct x86_state *st, const char *ids, const char *parent,
                           struct x86_instance *out, unsigned limit, unsigned *count)
{
    static struct listing l;
    struct sel_api a;
    enum setup_status status;
    *count = 0;
    if (!load(st, &a))
        return PORT_CONFLICT;
    real_zero(&l, sizeof(l));
    l.st = st;
    l.ids = ids;
    l.parent = parent;
    l.out = out;
    l.limit = limit;
    status = walk(&a, 1, list_visit, &l);
    if (status == PORT_OK)
        *count = l.count;
    return status;
}
/* Every present device that the role's INF in dir names. */
enum setup_status x86_list_models(struct x86_state *st, enum x86_role role, const char *dir,
                                  struct x86_instance *out, unsigned limit, unsigned *count)
{
    static struct listing l;
    struct sel_api a;
    char models[256];
    enum setup_status status;
    *count = 0;
    if (!load(st, &a))
        return PORT_CONFLICT;
    real_zero(&l, sizeof(l));
    l.st = st;
    l.models = models;
    l.out = out;
    l.limit = limit;
    l.inf = open_package_inf(&a, dir, x86_packages[role].inf);
    if (l.inf == INVALID_HANDLE_VALUE)
        return PORT_CONFLICT;
    status = models_section(&a, l.inf, os_of(st), REAL_INF_AMD64(st->r), models, sizeof(models));
    if (status == PORT_OK)
        status = walk(&a, 1, list_visit, &l);
    a.close_inf(l.inf);
    if (status == PORT_OK)
        *count = l.count;
    return status;
}
/* The IDs Windows gives the collections a device is known by, and those our
 * driver also serves or that carry nothing for the user. */
struct hid_kind {
    const char *is[2], *beside[3];
};
static const struct hid_kind hid_pad = {
    { "HID_DEVICE_UP:000D_U:0005", NULL },
    { "HID_DEVICE_UP:000D_U:000E", "HID_DEVICE_UP:0001_U:0002", NULL }
};
static const struct hid_kind hid_screen = {
    { "HID_DEVICE_UP:000D_U:0004", "HID_DEVICE_UP:000D_U:0002" },
    { "HID_DEVICE_UP:000D_U:000E", "HID_DEVICE_UP:0001_U:0002", "HID_DEVICE_UP:0001_U:0001" }
};

/* Without lstrcpynA, which Windows NT 3.1 lacks. */
static int begins(const char *text, const char *with)
{
    char start[20];
    unsigned i;
    for (i = 0; i < sizeof(start) - 1 && with[i] && text[i]; ++i)
        start[i] = text[i];
    start[i] = 0;
    return same(start, with);
}

static int is_kind(const struct hid_kind *k, const char *ids, unsigned length)
{
    return multi_has(ids, length, k->is[0]) || (k->is[1] && multi_has(ids, length, k->is[1]));
}

/* A keyboard on the device's interface would be lost with our driver. */
static int served(const struct hid_kind *k, const char *ids, unsigned length)
{
    unsigned at;
    if (is_kind(k, ids, length))
        return 1;
    for (at = 0; at < sizeof(k->beside) / sizeof(k->beside[0]) && k->beside[at]; ++at)
        if (multi_has(ids, length, k->beside[at]))
            return 1;
    for (at = 0; at < length && ids[at]; at += (unsigned)lstrlenA(ids + at) + 1)
        /* A page from 0100 up is a maker's, whether from FF00 or not; F1D0 is a security key's. */
        if (begins(ids + at, "HID_DEVICE_UP:") && !begins(ids + at, "HID_DEVICE_UP:00") &&
            !begins(ids + at, "HID_DEVICE_UP:F1D0"))
            return 1;
    return 0;
}

/* The maker of a touch screen or touch pad can have installed a driver for one
 * of its collections, which works above Windows' own driver of the device.
 * Windows names every INF that it did not bring itself oemN.inf. A binding
 * that cannot be read can be such a one. */
static int makers_part(struct x86_state *st, const char *id)
{
    static struct x86_binding now;
    return x86_binding_read(st, id, &now) != PORT_OK || begins(now.inf_path, "oem");
}

struct hid_devices {
    const struct hid_kind *kind;
    struct x86_state *st;
    struct x86_instance *out;
    unsigned limit, count;
    struct x86_instance candidate;
};
static enum setup_status kind_visit(void *context, const struct sel_api *a, HDEVINFO h,
                                        PSP_DEVINFO_DATA d, const char *id)
{
    struct hid_devices *p = context;
    char parent[SETUP_ROOT];
    unsigned i;
    (void)a;
    (void)h;
    (void)d;
    if (!same_enumerator(id, "HID\\") ||
        x86_identity(p->st, id, &p->candidate) != PORT_OK || p->candidate.presence != INF_PRESENT ||
        !is_kind(p->kind, p->candidate.hardware, p->candidate.hardware_len) ||
        !same_enumerator(p->candidate.parents, "USB\\") ||
        /* the untried Apple row's alone, and none of the places here */
        rdc_apple_id(p->candidate.parents))
        return PORT_OK;
    lstrcpyA(parent, p->candidate.parents);
    for (i = 0; i < p->count; ++i)
        if (same(p->out[i].id, parent))
            return PORT_OK;
    if (x86_identity(p->st, parent, &p->candidate) != PORT_OK || p->candidate.presence != INF_PRESENT)
        return PORT_OK;
    if (p->count == p->limit)
        return PORT_CONFLICT;
    copy_bytes(&p->out[p->count++], &p->candidate, sizeof(p->candidate));
    return PORT_OK;
}

/* A device with any other collection stays with Windows' own driver. */
static enum setup_status others_visit(void *context, const struct sel_api *a, HDEVINFO h,
                                      PSP_DEVINFO_DATA d, const char *id)
{
    struct hid_devices *p = context;
    enum setup_status status;
    char owner[SETUP_ROOT];
    DWORD parent = 0, cr;
    unsigned i;
    (void)h;
    if (!same_enumerator(id, "HID\\"))
        return PORT_OK;
    /* The device right above alone says whose it is. A chain that cannot be
     * read further up is no other device's matter. */
    cr = a->parent(&parent, d->DevInst, 0);
    if (cr == CR_NO_SUCH_DEVNODE)
        return PORT_OK;
    real_zero(owner, sizeof(owner));
    if (cr != CR_OK || !parent || a->device_id(parent, owner, sizeof(owner), 0) != CR_OK || !owner[0] ||
        !real_inf_terminated(owner, sizeof(owner))) {
        /* It could belong to any of them. */
        p->count = 0;
        return PORT_OK;
    }
    for (i = 0; i < p->count && !same(p->out[i].id, owner); ++i)
        ;
    if (i == p->count)
        return PORT_OK;
    status = x86_identity(p->st, id, &p->candidate);
    if (status == PORT_NO_CHANGE ||
        (status == PORT_OK && (p->candidate.presence == INF_NONPRESENT ||
                               (p->candidate.presence == INF_PRESENT &&
                                served(p->kind, p->candidate.hardware, p->candidate.hardware_len) &&
                                !makers_part(p->st, id)))))
        return PORT_OK;
    if (i != --p->count)
        copy_bytes(&p->out[i], &p->out[p->count], sizeof(p->out[i]));
    return PORT_OK;
}

enum setup_status x86_select_hid(struct x86_state *st, enum x86_role role, struct x86_instance *out,
                                 unsigned limit, unsigned *count)
{
    static struct hid_devices p;
    struct sel_api a;
    enum setup_status status;
    *count = 0;
    if (!load(st, &a))
        return PORT_CONFLICT;
    real_zero(&p, sizeof(p));
    p.kind = role == X86_TPAD ? &hid_pad : &hid_screen;
    p.st = st;
    p.out = out;
    p.limit = limit;
    status = walk(&a, 1, kind_visit, &p);
    if (status == PORT_OK && p.count)
        status = walk(&a, 1, others_visit, &p);
    if (status == PORT_OK)
        *count = p.count;
    return status;
}
int x86_package_version(struct x86_state *st, const struct x86_package *p, const char *dir,
                        unsigned long *high, unsigned long *low)
{
    struct sel_api a;
    INFCONTEXT line;
    char text[64];
    HINF h;
    int ok;
    if (!load(st, &a))
        return 0;
    h = open_package_inf(&a, dir, p->inf);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    ok = a.first(h, "Version", "DriverVer", &line) &&
         get_field(&a, &line, 2, text, sizeof(text)) == PORT_OK && parse_version(text, high, low);
    a.close_inf(h);
    return ok;
}

enum setup_status x86_select_pads(struct x86_state *st, enum x86_role role, const char *dir,
                                  struct x86_instance *out, unsigned limit, unsigned *count)
{
    struct sel_api a;
    struct pads p;
    char models[256], reference[SETUP_ROOT];
    unsigned i;
    enum setup_status status;
    if (count)
        *count = 0;
    if (!st)
        return PORT_CONFLICT;
    st->pad_count = 0;
    if (!out || !count || !limit || limit > X86_PAD_LIMIT ||
        (role != X86_PAD2 && role != X86_PADX && role != X86_TOUCH && role != X86_TOUCH7 &&
         role != X86_UTOUCH && role != X86_UTOUCH7 && role != X86_UAPPLE) ||
        !role_applies(st, role) || !load(st, &a))
        return PORT_CONFLICT;
    real_zero(&p, sizeof(p));
    p.inf = open_package_inf(&a, dir, x86_packages[role].inf);
    if (p.inf == INVALID_HANDLE_VALUE)
        return PORT_CONFLICT;
    status = models_section(&a, p.inf, os_of(st), REAL_INF_AMD64(st->r), models, sizeof(models));
    if (status == PORT_OK)
        status = models_readable(&a, p.inf, models, x86_packages[role].section, reference);
    if (status == PORT_OK) {
        p.st = st;
        p.models = models;
        p.reference = reference;
        p.out = out;
        p.limit = limit;
        p.games = role == X86_PAD2 || role == X86_PADX;
        status = walk(&a, 0, pad_visit, &p);
    }
    for (i = 0; status == PORT_OK && i < p.count; ++i)
        status = in_present_pass(&a, out[i].id);
    a.close_inf(p.inf);
    if (status != PORT_OK) {
        real_zero(out, limit * sizeof(*out));
        return PORT_CONFLICT;
    }
    for (i = 0; i < p.count; ++i)
        copy_bytes(&st->pads[i], &out[i], sizeof(*out));
    st->pad_count = p.count;
    *count = p.count;
    return PORT_OK;
}
