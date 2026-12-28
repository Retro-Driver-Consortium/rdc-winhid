/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "facthash.h"
#include "setupreal.h"
#include "realenc.h"

#define REAL_NATIVE_VIEW 0x0100
#define REG_PATH (SETUP_NAME + sizeof("SYSTEM\\CurrentControlSet\\"))

typedef LONG (WINAPI *real_open_key)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
typedef LONG (WINAPI *real_delete_key)(HKEY, LPCSTR, REGSAM, DWORD);

static int prefix(const char *text, const char *upper)
{
    while (*upper) {
        char ch = *text++;
        if (ch >= 'a' && ch <= 'z')
            ch -= 'a' - 'A';
        if (ch != *upper++)
            return 0;
    }
    return 1;
}

static int component(const char *text, const char *upper)
{
    if (!prefix(text, upper))
        return 0;
    while (*upper++)
        ++text;
    return !*text || *text == '\\';
}

static int control_path(const char *name)
{
    if (component(name, "CURRENTCONTROLSET"))
        return 1;
    if (!prefix(name, "CONTROLSET"))
        return 0;
    name += sizeof("CONTROLSET") - 1;
    return name[0] >= '0' && name[0] <= '9' && name[1] >= '0' &&
           name[1] <= '9' && name[2] >= '0' && name[2] <= '9' &&
           (name[0] != '0' || name[1] != '0' || name[2] != '0') &&
           (!name[3] || name[3] == '\\');
}

static int registry_path(const struct setup_object *object, char *path)
{
    const char *name = object->name;
    unsigned i;
    if (real_text_length(name, SETUP_NAME) == SETUP_NAME ||
        real_text_length(object->value, sizeof(object->value)) == sizeof(object->value))
        return 0;
    if (prefix(name, "HKLM\\"))
        name += 5;
    if (!*name || *name == '\\')
        return 0;
    for (i = 0; name[i]; ++i)
        if (name[i] == '/' || (name[i] == '\\' && (!name[i + 1] || name[i + 1] == '\\')))
            return 0;
    if (component(name, "SERVICES") || component(name, "CONTROL"))
        lstrcpyA(path, "SYSTEM\\CurrentControlSet\\");
    else if (control_path(name))
        lstrcpyA(path, "SYSTEM\\");
    else if (component(name, "SYSTEM") || component(name, "SOFTWARE") ||
             component(name, "HARDWARE")) {
        if (prefix(name, "SYSTEM\\CONTROLSET") &&
            !control_path(name + sizeof("SYSTEM\\") - 1))
            return 0;
        path[0] = 0;
    } else {
        return 0;
    }
    lstrcatA(path, name);
    return 1;
}

static LONG open_key(const struct real_system *system, const char *path,
                     REGSAM access, HKEY *key)
{
    real_open_key open = RegOpenKeyExA;
    if (system->family == SETUP_NT_X64) {
        if (system->arch != ARCH_AMD64 ||
            system->os_major < 5 || (system->os_major == 5 && system->os_minor < 2))
            return ERROR_NOT_SUPPORTED;
        open = (real_open_key)real_resolve("advapi32.dll", "RegOpenKeyExA", OS_OTHER);
        if (!open)
            return ERROR_NOT_SUPPORTED;
        access |= REAL_NATIVE_VIEW;
    }
    return open(HKEY_LOCAL_MACHINE, path, 0, access, key);
}

static int missing(LONG error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

static enum setup_status result(LONG error)
{
    if (error == ERROR_SUCCESS)
        return PORT_OK;
    if (missing(error))
        return PORT_NO_CHANGE;
    return PORT_FAILURE;
}

static char *parent_path(char *path)
{
    char *leaf = path;
    while (*path) {
        if (*path == '\\')
            leaf = path;
        ++path;
    }
    if (*leaf != '\\')
        return NULL;
    *leaf++ = 0;
    return leaf;
}

/* The legacy RDCHIDI registration is the one typed service-root route. */
static int service_root(const char *path)
{
    if (!prefix(path, "SYSTEM\\"))
        return 0;
    path += sizeof("SYSTEM\\") - 1;
    if (!prefix(path, "CONTROLSET") && !prefix(path, "CURRENTCONTROLSET\\"))
        return 0;
    while (*path && *path != '\\')
        ++path;
    if (!prefix(path, "\\SERVICES"))
        return 0;
    path += sizeof("\\SERVICES") - 1;
    if (!*path)
        return 1;
    if (*path++ != '\\')
        return 0;
    while (*path && *path != '\\')
        ++path;
    return !*path;
}

/* Record 0011 section 7.6.9: under the rdc-winwdm host only the
 * Drivers entries of the setup_hosted rows and their subkeys are Setup's to
 * write. */
static int foreign_host(const char *path)
{
    static const char drivers[] = "SERVICES\\WDMHOST\\DRIVERS\\";
    const char *at;
    char leaf[16];
    unsigned row, i;
    if (!prefix(path, "SYSTEM\\"))
        return 0;
    at = path + sizeof("SYSTEM\\") - 1;
    while (*at && *at != '\\')
        ++at;
    if (!*at || !component(at + 1, "SERVICES\\WDMHOST"))
        return 0;
    if (!prefix(++at, drivers))
        return 1;
    at += sizeof(drivers) - 1;
    for (i = 0; at[i] && at[i] != '\\' && i < sizeof(leaf) - 1; ++i)
        leaf[i] = at[i];
    leaf[i] = 0;
    for (row = 0; row < SETUP_HOSTED_COUNT; ++row)
        if (!lstrcmpiA(leaf, setup_hosted[row].name))
            return 0;
    return 1;
}

/* The host's own list of drivers: HOSTCTL host register may leave it to the
 * first driver, so Setup may make it. */
static int host_list(const char *path)
{
    const char *at = path;
    if (!prefix(path, "SYSTEM\\"))
        return 0;
    for (at += sizeof("SYSTEM\\") - 1; *at && *at != '\\'; ++at)
        ;
    return *at && !lstrcmpiA(at + 1, SETUP_TOUCH_HOST "\\Drivers");
}

static int hidi_key(const struct real_system *r, const struct setup_object *o)
{
    return r->family == SETUP_NT34 && r->legacy_hidi_exact &&
           !lstrcmpiA(o->name, SETUP_HIDI_KEY);
}

static int hidi_value(const struct real_system *r, const struct setup_object *o)
{
#define NAME(s) s,
    static const char *const names[] = { SETUP_HIDI_VALUES(NAME) };
#undef NAME
    unsigned i;
    if (o->kind != OBJ_VALUE || !hidi_key(r, o))
        return 0;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (!lstrcmpiA(o->value, names[i]))
            return 1;
    return 0;
}

typedef LONG (WINAPI *real_nt_delete_key)(HANDLE);

static real_nt_delete_key key_remover(void)
{
    return (real_nt_delete_key)real_resolve("ntdll.dll", "NtDeleteKey", OS_NT31);
}

static enum setup_status value_effects(void *ctx, const struct setup_step *step,
                                       int inverse, struct setup_affected *set)
{
    static const struct setup_effect empty;
    const struct real_system *r = ctx;
    struct setup_object part = step->object;
    char path[REG_PATH];
    HKEY key;
    LONG error;
    unsigned i, left, right;
    set->count = 0;
    if (!registry_path(&step->object, path) || foreign_host(path) ||
        (service_root(path) && !hidi_value(r, &step->object)))
        return PORT_CONFLICT;
    if (inverse && step->related_count) {
        if (step->related_count > SETUP_RELATED_LIMIT || !key_remover())
            return PORT_CONFLICT;
        set->count = step->related_count;
        for (i = 0; i < set->count; ++i)
            set->related[i] = step->related[i];
        return PORT_OK;
    }
    error = open_key(ctx, path, KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
    if (error == ERROR_SUCCESS) {
        RegCloseKey(key);
        return PORT_OK;
    }
    if (!missing(error))
        return PORT_FAILURE;
    if ((inverse ? step->inverse.presence : step->intended.presence) == STATE_ABSENT)
        return PORT_OK;
    if (!key_remover())
        return PORT_CONFLICT;
    part.kind = OBJ_KEY;
    part.value[0] = 0;
    for (;;) {
        struct setup_effect *effect;
        if (set->count == SETUP_RELATED_LIMIT || !registry_path(&part, path) ||
            (foreign_host(path) && !host_list(path)) || (service_root(path) && !hidi_key(r, &part)))
            return PORT_CONFLICT;
        effect = &set->related[set->count++];
        *effect = empty;
        effect->object = part;
        effect->expected.presence = effect->inverse.presence =
            effect->first_original.presence = STATE_ABSENT;
        effect->intended.presence = STATE_PRESENT;
        effect->intended.type = SETUP_KEY_CREATION;
        effect->track = 1;
        if (!parent_path(part.name) || !registry_path(&part, path))
            return PORT_CONFLICT;
        error = open_key(ctx, path, KEY_CREATE_SUB_KEY, &key);
        if (error == ERROR_SUCCESS) {
            RegCloseKey(key);
            break;
        }
        if (!missing(error))
            return PORT_FAILURE;
        /* A separate SCM transition owns this service root. */
        if (service_root(path) && r->fact_staged_service &&
            prefix(part.name, "SERVICES\\") &&
            !lstrcmpA(part.name + sizeof("Services\\") - 1, r->fact_staged_service))
            break;
    }
    for (left = 0, right = set->count - 1; left < right; ++left, --right) {
        struct setup_effect swap = set->related[left];
        set->related[left] = set->related[right];
        set->related[right] = swap;
    }
    return PORT_OK;
}

static const char hex[] = "0123456789abcdef";

static int tag_class(const struct setup_snapshot *tag, char *name)
{
    unsigned i;
    if (tag->presence != STATE_PRESENT || tag->type != SETUP_KEY_CREATION ||
        tag->length != KEY_TAG_BYTES)
        return 0;
    lstrcpyA(name, "RDC");
    for (i = 0; i < KEY_TAG_BYTES; ++i) {
        name[3 + 2 * i] = hex[tag->bytes[i] >> 4];
        name[4 + 2 * i] = hex[tag->bytes[i] & 15];
    }
    name[3 + 2 * KEY_TAG_BYTES] = 0;
    return 1;
}

static enum setup_status read_key_class(HKEY key, struct setup_snapshot *image,
                                       DWORD *children, DWORD *values)
{
    WCHAR name[3 + 2 * KEY_TAG_BYTES + 1];
    DWORD length = sizeof(name) / sizeof(name[0]);
    DWORD keys, key_length, class_length, count, name_length, data_length, security;
    FILETIME written;
    unsigned i, high, low;
    /* NT 3.5 ends a process that leaves out one of the results. */
    LONG error = RegQueryInfoKeyW(key, name, &length, NULL, &keys, &key_length, &class_length,
                                  &count, &name_length, &data_length, &security, &written);
    if (error == ERROR_SUCCESS || error == ERROR_MORE_DATA) {
        if (children)
            *children = keys;
        if (values)
            *values = count;
    }
    real_snapshot_clear(image);
    image->presence = STATE_PRESENT;
    if (error == ERROR_MORE_DATA)
        return PORT_OK;
    if (error != ERROR_SUCCESS)
        return PORT_FAILURE;
    if (length != 3 + 2 * KEY_TAG_BYTES ||
        name[0] != 'R' || name[1] != 'D' || name[2] != 'C')
        return PORT_OK;
    for (i = 0; i < KEY_TAG_BYTES; ++i) {
        for (high = 0; high < 16 && hex[high] != name[3 + 2 * i]; ++high)
            ;
        for (low = 0; low < 16 && hex[low] != name[4 + 2 * i]; ++low)
            ;
        if (high == 16 || low == 16)
            return PORT_OK;
        image->bytes[i] = (unsigned char)((high << 4) | low);
    }
    image->type = SETUP_KEY_CREATION;
    image->length = KEY_TAG_BYTES;
    return PORT_OK;
}

static enum setup_status create_key(void *ctx, char *path, const struct setup_snapshot *tag)
{
    const struct real_system *r = ctx;
    char name[3 + 2 * KEY_TAG_BYTES + 1], *leaf = parent_path(path);
    HKEY parent, key;
    DWORD disposition;
    REGSAM access = KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_CREATE_SUB_KEY;
    LONG error;
    if (!leaf || !tag_class(tag, name))
        return PORT_CONFLICT;
    error = open_key(r, path, KEY_CREATE_SUB_KEY, &parent);
    if (error != ERROR_SUCCESS)
        return PORT_CONFLICT;
    if (r->family == SETUP_NT_X64)
        access |= REAL_NATIVE_VIEW;
    error = RegCreateKeyExA(parent, leaf, 0, name, REG_OPTION_NON_VOLATILE,
                           access, NULL, &key, &disposition);
    RegCloseKey(parent);
    if (error != ERROR_SUCCESS)
        return PORT_FAILURE;
    RegCloseKey(key);
    return disposition == REG_CREATED_NEW_KEY ? PORT_OK : PORT_CONFLICT;
}

/* The driver host writes how a driver's start ended into its entry. These
 * two values go with the entry; beside any other value they stay. */
static int host_notes(HKEY key, DWORD values)
{
    static const WCHAR *const names[] = { L"HostStatus", L"HostDevices" };
    unsigned i, seen = 0;
    DWORD type;
    for (i = 0; i < 2; ++i)
        if (RegQueryValueExW(key, names[i], NULL, &type, NULL, NULL) == ERROR_SUCCESS)
            seen |= 1U << i;
    if (!seen || (seen & 1) + (seen >> 1) != values)
        return 0;
    for (i = 0; i < 2; ++i)
        if ((seen & (1U << i)) && RegDeleteValueW(key, names[i]) != ERROR_SUCCESS)
            return 0;
    return 1;
}

static enum setup_status remove_key(void *ctx, const struct setup_object *object,
                                   const struct setup_snapshot *tag)
{
    struct setup_snapshot image;
    char path[REG_PATH];
    HKEY key;
    DWORD children, values;
    unsigned i;
    LONG error;
    enum setup_status status;
    int host = 0, filled = 0;
    real_nt_delete_key remove;
    if (object->kind != OBJ_KEY || !registry_path(object, path) ||
        (foreign_host(path) && !host_list(path)))
        return PORT_CONFLICT;
    /* A service-root handle binds identity, but does not exclude value
     * writers between the count query and NtDeleteKey. */
    if (service_root(path)) {
        if (!hidi_key(ctx, object))
            return PORT_CONFLICT;
        error = open_key(ctx, path, KEY_QUERY_VALUE, &key);
        if (missing(error))
            return PORT_NO_CHANGE;
        if (error == ERROR_SUCCESS)
            RegCloseKey(key);
        return PORT_CONFLICT;
    }
    remove = key_remover();
    if (!remove)
        return PORT_FAILURE;
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i)
        host |= !lstrcmpiA(object->name, setup_hosted[i].key);
    error = open_key(ctx, path, KEY_QUERY_VALUE | DELETE | (host ? KEY_SET_VALUE : 0), &key);
    if (missing(error))
        return PORT_NO_CHANGE;
    if (error != ERROR_SUCCESS) {
        SetLastError(error);    /* for the log's line */
        return error == ERROR_ACCESS_DENIED ? PORT_CONFLICT : PORT_FAILURE;
    }
    status = read_key_class(key, &image, &children, &values);
    if (status == PORT_OK) {
        status = PORT_CONFLICT;
        if (image.type == SETUP_KEY_CREATION && image.type == tag->type &&
            image.length == tag->length && !children) {
            for (i = 0; i < tag->length && image.bytes[i] == tag->bytes[i]; ++i)
                ;
            if (i == tag->length && (!values || (host && host_notes(key, values)))) {
                /* Delete the verified object by handle even if its name is reused. */
                if (remove(key) >= 0)
                    status = PORT_OK;
                else {
                    status = read_key_class(key, &image, &children, &values);
                    status = status == PORT_OK && (children || values) ? PORT_CONFLICT : PORT_FAILURE;
                }
            }
        }
        /* The key is the one Setup made and stays for what it holds. */
        if (status == PORT_CONFLICT && (children || values) && image.type == tag->type &&
            image.length == tag->length) {
            for (i = 0; i < tag->length; ++i)
                if (image.bytes[i] != tag->bytes[i])
                    break;
            filled = i == tag->length;
        }
    }
    RegCloseKey(key);
    if (filled)
        SetLastError(ERROR_DIR_NOT_EMPTY);
    return status;
}

static int text_type(DWORD type)
{
    return type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ;
}

/* The core uses ANSI strings. Admit only a byte-for-byte round trip to
 * the UTF-16 registry image, including any embedded or trailing NULs. */
static int narrow(const WCHAR *wide, int count, char *bytes, int capacity)
{
    WCHAR check[SETUP_DATA];
    BOOL substituted = FALSE;
    int n, i;
    if (!count)
        return 0;
    n = WideCharToMultiByte(CP_ACP, 0, wide, count, bytes, capacity,
                            NULL, &substituted);
    if (!n || substituted ||
        MultiByteToWideChar(CP_ACP, 0, bytes, n, check, SETUP_DATA) != count)
        return -1;
    for (i = 0; i < count; ++i)
        if (check[i] != wide[i])
            return -1;
    return n;
}

static int group_name(const WCHAR *name, unsigned length, const char *wanted)
{
    unsigned i;
    for (i = 0; i < length && wanted[i]; ++i) {
        WCHAR c = name[i];
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
        if (c != (WCHAR)wanted[i])
            return 0;
    }
    return i == length && !wanted[i];
}

/* With a group name in upper case, *early also tells whether its last entry
 * comes before the first of the two input class groups. */
static enum setup_status read_group_order(HKEY key, struct setup_snapshot *snapshot,
                                          const char *group, int *early)
{
    WCHAR list[4096];
    DWORD size = sizeof(list), type;
    unsigned count, at = 0, end, base = 0, pointer = 0, own = 0, keyboards = 0, pointers = 0;
    struct fact_hash hash;
    LONG error = RegQueryValueExW(key, L"List", NULL, &type, (LPBYTE)list, &size);
    if (error != ERROR_SUCCESS)
        return result(error);
    if (type != REG_MULTI_SZ || size > sizeof(list) || size % sizeof(WCHAR))
        return PORT_FAILURE;
    count = (unsigned)(size / sizeof(WCHAR));
    if (count < 2 || list[count - 1] || list[count - 2])
        return PORT_FAILURE;
    while (at + 1 < count && list[at]) {
        end = at;
        while (list[end])
            ++end;
        if (group_name(list + at, end - at, "BASE")) {
            if (base)
                return PORT_FAILURE;
            base = at + 1;
        } else if (group_name(list + at, end - at, "POINTER PORT")) {
            if (pointer)
                return PORT_FAILURE;
            pointer = at + 1;
        } else if (!keyboards && group_name(list + at, end - at, "KEYBOARD CLASS"))
            keyboards = at + 1;
        else if (!pointers && group_name(list + at, end - at, "POINTER CLASS"))
            pointers = at + 1;
        if (group && group_name(list + at, end - at, group))
            own = at + 1;
        at = end + 1;
    }
    if (at != count - 1)
        return PORT_FAILURE;
    snapshot->presence = STATE_PRESENT;
    snapshot->type = SETUP_GROUP_ORDER;
    snapshot->length = 33;
    snapshot->bytes[0] = (unsigned char)(base && pointer && base < pointer);
    hash_begin(&hash);
    hash_add(&hash, list, (unsigned)size);
    hash_end(&hash, snapshot->bytes + 1);
    if (group)
        *early = own && own < keyboards && own < pointers;
    return PORT_OK;
}

static enum setup_status read_value(HKEY key, const char *value,
                                    struct setup_snapshot *snapshot)
{
    WCHAR name[32], wide[SETUP_DATA];
    DWORD length = sizeof(wide), type;
    LONG error;
    unsigned i;
    int n;
    if (!MultiByteToWideChar(CP_ACP, 0, value, -1, name, 32))
        return PORT_FAILURE;
    error = RegQueryValueExW(key, name, NULL, &type, (LPBYTE)wide, &length);
    if (error != ERROR_SUCCESS)
        return result(error);
    if (text_type(type)) {
        if (length % sizeof(WCHAR))
            return PORT_FAILURE;
        n = narrow(wide, (int)(length / sizeof(WCHAR)),
                   (char *)snapshot->bytes, SETUP_DATA);
        if (n < 0)
            return PORT_FAILURE;
        length = (DWORD)n;
    } else {
        if (length > SETUP_DATA)
            return PORT_FAILURE;
        for (i = 0; i < length; ++i)
            snapshot->bytes[i] = ((const BYTE *)wide)[i];
    }
    snapshot->presence = STATE_PRESENT;
    snapshot->type = (unsigned)type;
    snapshot->length = (unsigned)length;
    return PORT_OK;
}

static int removal_command_value(const struct setup_object *o)
{
    static const char prefix_key[] = "SOFTWARE\\RDC\\PLATFORM\\SETUP\\";
    const char *id = o->name + sizeof(prefix_key) - 1;
    unsigned i;
    if (o->kind != OBJ_VALUE || !prefix(o->name, prefix_key) ||
        !prefix(o->value, "REMOVALCOMMAND") || o->value[sizeof("RemovalCommand")-1])
        return 0;
    for (i = 0; i < SETUP_PROVIDER_ID && id[i]; ++i) {
        char c = id[i];
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '_' && c != '-')
            return 0;
    }
    return i && i < SETUP_PROVIDER_ID;
}

/* The hosted row whose HardwareIds value this is, when its list is longer
 * than a snapshot. */
static const struct setup_hosted *long_list(const struct setup_object *o)
{
    unsigned i;
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i)
        if (setup_hosted[i].list && o->kind == OBJ_VALUE &&
            !lstrcmpiA(o->name, setup_hosted[i].key) && !lstrcmpiA(o->value, "HardwareIds"))
            return &setup_hosted[i];
    return NULL;
}

#define LONG_LIST_LIMIT 0x10000UL
static enum setup_status read_list(HKEY key, struct setup_snapshot *snapshot)
{
    struct fact_hash hash;
    BYTE *data;
    DWORD size = 0, type = 0;
    enum setup_status status = PORT_FAILURE;
    LONG error = RegQueryValueExW(key, L"HardwareIds", NULL, &type, NULL, &size);
    if (missing(error))
        return PORT_NO_CHANGE;
    if ((error != ERROR_SUCCESS && error != ERROR_MORE_DATA) || size > LONG_LIST_LIMIT ||
        (data = HeapAlloc(GetProcessHeap(), 0, size + 1)) == NULL)
        return PORT_FAILURE;
    if (RegQueryValueExW(key, L"HardwareIds", NULL, &type, data, &size) == ERROR_SUCCESS) {
        hash_begin(&hash);
        hash_add(&hash, data, size);
        /* Another type is another value. */
        if (type != REG_MULTI_SZ)
            hash_add(&hash, &type, sizeof(type));
        hash_end(&hash, snapshot->bytes);
        snapshot->presence = STATE_PRESENT;
        snapshot->type = SETUP_ID_LIST;
        snapshot->length = 32;
        status = PORT_OK;
    }
    HeapFree(GetProcessHeap(), 0, data);
    return status;
}

/* Setup writes only the list it holds; the digest says which. */
static LONG write_list(HKEY key, const struct setup_hosted *h, const struct setup_snapshot *s)
{
    WCHAR *wide;
    unsigned n = 0, i;
    LONG error;
    if (s->length != 32)
        return ERROR_INVALID_DATA;
    for (i = 0; i < 32; ++i)
        if (s->bytes[i] != h->digest[i])
            return ERROR_INVALID_DATA;
    while (h->list[n])
        n += lstrlenA(h->list + n) + 1;
    ++n;
    wide = HeapAlloc(GetProcessHeap(), 0, n * sizeof(WCHAR));
    if (!wide)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (i = 0; i < n; ++i)
        wide[i] = (unsigned char)h->list[i];
    error = RegSetValueExW(key, L"HardwareIds", 0, REG_MULTI_SZ, (const BYTE *)wide,
                           n * sizeof(WCHAR));
    HeapFree(GetProcessHeap(), 0, wide);
    return error;
}

/* Add/Remove Programs runs the stored text as it stands. The core names the
 * installed Setup alone ("SETUP.EXE /uninstall", SETUP_COMMAND), as it does
 * for a shell item, and this port stores the full path (record 0011), quoted
 * where it holds a space. */
static const struct setup_object uninstall_object = {
    OBJ_VALUE, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID",
    "UninstallString"
};
static const char uninstall_logical[] = "SETUP.EXE /uninstall";

static int uninstall_value(const struct setup_object *o)
{
    return o->kind == OBJ_VALUE && !lstrcmpiA(o->name, uninstall_object.name) &&
           !lstrcmpiA(o->value, uninstall_object.value);
}

/* The stored text and its length with the NUL, or 0 where it does not fit. */
static unsigned uninstall_text(const struct real_system *system, char *out)
{
    static const char program[] = "\\SETUP.EXE", arguments[] = " /uninstall";
    const char *dir = system->install_dir;
    unsigned n = 0, i, size, quoted = 0;
    for (size = 0; dir[size]; ++size)
        if (dir[size] == ' ')
            quoted = 1;
    if (!size || size + sizeof(program) - 1 + sizeof(arguments) + 2 * quoted > SETUP_DATA)
        return 0;
    if (quoted)
        out[n++] = '"';
    for (i = 0; i < size; ++i)
        out[n++] = dir[i];
    for (i = 0; program[i]; ++i)
        out[n++] = program[i];
    if (quoted)
        out[n++] = '"';
    for (i = 0; i < sizeof(arguments); ++i)
        out[n++] = arguments[i];
    return n;
}

static int snapshot_text(const struct setup_snapshot *s, const char *text, unsigned length)
{
    unsigned i;
    if (s->length != length)
        return 0;
    for (i = 0; i < length; ++i)
        if (s->bytes[i] != (unsigned char)text[i])
            return 0;
    return 1;
}

enum setup_status real_registry_read(void *ctx, const struct setup_object *object,
                                     struct setup_snapshot *snapshot)
{
    struct real_system *system = ctx;
    const struct real_registry_backups *backups = system->reg_priv;
    char path[REG_PATH], *leaf;
    HKEY key, parent;
    LONG error;
    enum setup_status status = PORT_FAILURE;
    real_snapshot_clear(snapshot);
    if ((object->kind != OBJ_VALUE && object->kind != OBJ_SUBTREE && object->kind != OBJ_KEY) ||
        !registry_path(object, path))
        return PORT_FAILURE;
    error = open_key(system, path, KEY_QUERY_VALUE, &key);
    if (missing(error)) {
        snapshot->presence = STATE_ABSENT;
        return PORT_OK;
    }
    if (error != ERROR_SUCCESS)
        return PORT_FAILURE;
    if (object->kind == OBJ_VALUE) {
        if (prefix(path, "SYSTEM\\CURRENTCONTROLSET\\CONTROL\\SERVICEGROUPORDER") &&
            !path[sizeof("SYSTEM\\CURRENTCONTROLSET\\CONTROL\\SERVICEGROUPORDER") - 1] &&
            prefix(object->value, "LIST") && !object->value[4])
            status = read_group_order(key, snapshot, NULL, NULL);
        else
            status = long_list(object) ? read_list(key, snapshot) :
                                         read_value(key, object->value, snapshot);
    }
    else if (object->kind == OBJ_KEY)
        status = read_key_class(key, snapshot, NULL, NULL);
    RegCloseKey(key);
#ifndef SETUP_INF_ENGINE
    /* Without a backup provider a subtree cannot be saved, so only its
     * presence is read: a driver's and a program's own subkeys must not stop
     * the reading of the registry. write_tree refuses to remove one. */
    if (object->kind == OBJ_SUBTREE && !backups) {
        snapshot->presence = STATE_PRESENT;
        return PORT_OK;
    }
#endif
    if (object->kind == OBJ_SUBTREE && backups && backups->capture) {
        leaf = parent_path(path);
        if (!leaf || open_key(system, path, KEY_READ, &parent) != ERROR_SUCCESS)
            return PORT_FAILURE;
        status = backups->capture(system, object, parent, leaf, snapshot);
        RegCloseKey(parent);
        if (status != PORT_OK || snapshot->presence != STATE_PRESENT ||
            snapshot->type != SETUP_BACKUP || !snapshot->length || snapshot->length > SETUP_DATA)
            return PORT_FAILURE;
    }
    if (status == PORT_NO_CHANGE) {
        snapshot->presence = STATE_ABSENT;
        return PORT_OK;
    }
    if (status == PORT_OK && snapshot->type == REG_SZ && removal_command_value(object))
        snapshot->type = SETUP_COMMAND;
    /* Only the exact stored form is this installation's command. An earlier
     * build stored the logical text with the logical type, which reads as the
     * command too; real_uninstall_repair writes it again. */
    if (status == PORT_OK && snapshot->type == REG_SZ && uninstall_value(object)) {
        char command[SETUP_DATA];
        unsigned n = uninstall_text(system, command), i;
        if (n && snapshot_text(snapshot, command, n)) {
            for (i = 0; i < SETUP_DATA; ++i)
                snapshot->bytes[i] = i < sizeof(uninstall_logical) ?
                                     (unsigned char)uninstall_logical[i] : 0;
            snapshot->length = sizeof(uninstall_logical);
            snapshot->type = SETUP_COMMAND;
        }
    }
    return status;
}

static enum setup_status group_early(void *ctx, const char *group, int *early)
{
    static const struct setup_object list = { OBJ_VALUE, "Control\\ServiceGroupOrder", "List" };
    char path[REG_PATH], name[SETUP_NAME];
    struct setup_snapshot snapshot;
    enum setup_status status;
    unsigned i;
    HKEY key;
    LONG error;
    *early = 0;
    for (i = 0; i < sizeof(name) - 1 && group[i]; ++i)
        name[i] = (char)(group[i] >= 'a' && group[i] <= 'z' ? group[i] - ('a' - 'A') : group[i]);
    name[i] = 0;
    if (!i || group[i] || !registry_path(&list, path))
        return PORT_FAILURE;
    error = open_key(ctx, path, KEY_READ, &key);
    if (error != ERROR_SUCCESS)
        return result(error);
    status = read_group_order(key, &snapshot, name, early);
    RegCloseKey(key);
    return status;
}

#define ID_LIST_LIMIT 0x40000UL
/* Reads the whole list: the drivers of rdc-usb-windows list many times more
 * IDs than a snapshot holds. An unterminated last ID counts as found, since
 * it cannot be cleared; an ID outside ASCII or too long is none of ours. */
static enum setup_status id_list(void *ctx, const struct setup_object *o,
                                 int (*test)(const struct setup_system *, const char *),
                                 const struct setup_system *system, int *found)
{
    char path[REG_PATH], id[64];
    WCHAR name[32], *wide;
    DWORD size = 0, type = 0, count, at, n;
    enum setup_status status = PORT_FAILURE;
    HKEY key;
    LONG error;
    *found = 0;
    if (o->kind != OBJ_VALUE || !registry_path(o, path) ||
        !MultiByteToWideChar(CP_ACP, 0, o->value, -1, name, 32))
        return PORT_FAILURE;
    error = open_key(ctx, path, KEY_READ, &key);
    if (missing(error))
        return PORT_OK;
    if (error != ERROR_SUCCESS)
        return PORT_FAILURE;
    error = RegQueryValueExW(key, name, NULL, &type, NULL, &size);
    if (missing(error) || ((error == ERROR_SUCCESS || error == ERROR_MORE_DATA) && type != REG_MULTI_SZ))
        status = PORT_OK;
    else if ((error == ERROR_SUCCESS || error == ERROR_MORE_DATA) && size <= ID_LIST_LIMIT &&
             !(size % sizeof(WCHAR)) &&
             (wide = HeapAlloc(GetProcessHeap(), 0, size + sizeof(WCHAR))) != NULL) {
        if (RegQueryValueExW(key, name, NULL, &type, (LPBYTE)wide, &size) == ERROR_SUCCESS &&
            type == REG_MULTI_SZ && !(size % sizeof(WCHAR))) {
            count = size / sizeof(WCHAR);
            for (at = 0; !*found && at < count && wide[at]; at += n + 1) {
                for (n = 0; at + n < count && wide[at + n]; ++n)
                    if (n < sizeof(id) - 1)
                        id[n] = wide[at + n] < 128 ? (char)wide[at + n] : '?';
                id[n < sizeof(id) ? n : sizeof(id) - 1] = 0;
                *found = at + n == count || (n < sizeof(id) && test(system, id));
            }
            status = PORT_OK;
        }
        HeapFree(GetProcessHeap(), 0, wide);
    }
    RegCloseKey(key);
    return status;
}

enum setup_status real_registry_control_set(struct real_system *system, unsigned long *set)
{
    static const struct setup_object current = { OBJ_VALUE, "SYSTEM\\Select", "Current" };
    struct setup_snapshot snapshot;
    unsigned i;
    *set = 0;
    if (real_registry_read(system, &current, &snapshot) != PORT_OK ||
        snapshot.presence != STATE_PRESENT || snapshot.type != SETUP_DWORD ||
        snapshot.length != 4)
        return PORT_FAILURE;
    for (i = 0; i < 4; ++i)
        *set |= (unsigned long)snapshot.bytes[i] << (8 * i);
    return *set && *set <= 999 ? PORT_OK : PORT_FAILURE;
}

#ifndef SETUP_INF_ENGINE
/* The keys below which the calibration program saves. What it saves there is
 * not part of the inventory (calkeep.h); its names can be longer than a
 * record's. */
static int keeps_calibration(const struct setup_object *scope)
{
    return !lstrcmpiA(scope->name, SETUP_PS2_KEY "\\Parameters") ||
           !lstrcmpiA(scope->name, SETUP_HIDI_KEY "\\Parameters") ||
           !lstrcmpiA(scope->name, SETUP_TOUCH_KEY "\\Parameters") ||
           !lstrcmpiA(scope->name, SETUP_TSER_KEY "\\Parameters");
}
#endif

static enum setup_status walk(void *ctx, const struct setup_object *scope,
                              HKEY key, unsigned *index, struct setup_entry *entry)
{
    struct real_system *system = ctx;
    static const struct setup_entry empty = { 0 };
    struct setup_object child = *scope;
    DWORD i, count;
    WCHAR name[SETUP_NAME];
    char path[REG_PATH];
    HKEY next;
    unsigned base = real_text_length(scope->name, SETUP_NAME);
    LONG error;
    enum setup_status status;
    child.kind = OBJ_VALUE;
    for (i = 0; ; ++i) {
        count = sizeof(name) / sizeof(name[0]);
        error = RegEnumValueW(key, i, name, &count, NULL, NULL, NULL, NULL);
        if (error == ERROR_NO_MORE_ITEMS)
            break;
        if (error != ERROR_SUCCESS ||
            narrow(name, (int)count + 1, child.value, sizeof(child.value)) < 0)
            return PORT_FAILURE;
#ifndef SETUP_INF_ENGINE
        if (keeps_calibration(scope) && !lstrcmpiA(child.value, "LegacyConfigurationBinding"))
            continue;
#endif
        if (*index == 0) {
            *entry = empty;
            entry->object = child;
            status = read_value(key, child.value, &entry->live);
            return status == PORT_NO_CHANGE ? PORT_FAILURE : status;
        }
        --*index;
    }
    child.kind = OBJ_SUBTREE;
    child.value[0] = 0;
    for (i = 0; ; ++i) {
        count = sizeof(name) / sizeof(name[0]);
        error = RegEnumKeyExW(key, i, name, &count, NULL, NULL, NULL, NULL);
        if (error == ERROR_NO_MORE_ITEMS)
            return PORT_NO_CHANGE;
#ifndef SETUP_INF_ENGINE
        if (error == ERROR_SUCCESS && keeps_calibration(scope) &&
            (!lstrcmpiW(name, L"Calibration") || !lstrcmpiW(name, L"CalibrationStatus")))
            continue;
#endif
        if (error != ERROR_SUCCESS || base + 2 >= SETUP_NAME ||
            narrow(name, (int)count + 1, child.name + base + 1, SETUP_NAME - base - 1) < 0)
            return PORT_FAILURE;
        child.name[base] = '\\';
        if (*index == 0) {
            *entry = empty;
            entry->object = child;
            if (hidi_key(system, scope)) {
                entry->live.presence = STATE_PRESENT;
                return PORT_OK;
            }
            status = real_registry_read(ctx, &child, &entry->live);
            return status == PORT_OK && entry->live.presence != STATE_PRESENT ?
                   PORT_FAILURE : status;
        }
        --*index;
        if (!registry_path(&child, path) || open_key(system, path, KEY_READ, &next) != ERROR_SUCCESS)
            return PORT_FAILURE;
        status = walk(ctx, &child, next, index, entry);
        RegCloseKey(next);
        if (status != PORT_NO_CHANGE)
            return status;
    }
}

/* The name of a key's index-th subkey: PORT_NO_CHANGE past the last one
 * or for an absent key. Record 0011 section 7.6.9 reads host entries and
 * the hardware description through it. */
enum setup_status real_registry_subkey(void *ctx, const struct setup_object *scope,
                                       unsigned index, char *name, unsigned size)
{
    char path[REG_PATH];
    WCHAR wide[SETUP_NAME];
    DWORD count = sizeof(wide) / sizeof(wide[0]);
    HKEY key;
    LONG error;
    if ((scope->kind != OBJ_KEY && scope->kind != OBJ_VALUE) || !registry_path(scope, path) ||
        !size)
        return PORT_FAILURE;
    error = open_key(ctx, path, KEY_READ, &key);
    if (error != ERROR_SUCCESS)
        return result(error);
    /* An OBJ_VALUE scope lists the key's value names instead. */
    error = scope->kind == OBJ_KEY ?
            RegEnumKeyExW(key, index, wide, &count, NULL, NULL, NULL, NULL) :
            RegEnumValueW(key, index, wide, &count, NULL, NULL, NULL, NULL);
    RegCloseKey(key);
    if (error == ERROR_NO_MORE_ITEMS)
        return PORT_NO_CHANGE;
    if (error != ERROR_SUCCESS || narrow(wide, (int)count + 1, name, (int)size) < 0)
        return PORT_FAILURE;
    return PORT_OK;
}

enum setup_status real_registry_enumerate(void *ctx, const struct setup_object *scope,
                                          unsigned index, struct setup_entry *entry)
{
    char path[REG_PATH];
    HKEY key;
    enum setup_status status;
    LONG error;
    if ((scope->kind != OBJ_SUBTREE && scope->kind != OBJ_VALUE) ||
        !registry_path(scope, path))
        return PORT_FAILURE;
    error = open_key(ctx, path, KEY_READ, &key);
    if (error != ERROR_SUCCESS)
        return result(error);
    status = walk(ctx, scope, key, &index, entry);
    RegCloseKey(key);
    return status;
}

static LONG delete_tree(struct real_system *system, HKEY parent, const char *leaf,
                        char *path, unsigned length, real_delete_key delete_native, int preflight)
{
    HKEY key;
    LONG error;
    DWORD count;
    DWORD index = 0;
    WCHAR name[REG_PATH];
    char *child = path + length + 1;
    if (length + 2 >= REG_PATH)
        return ERROR_MORE_DATA;
    error = open_key(system, path, KEY_READ | DELETE, &key);
    if (error != ERROR_SUCCESS)
        return error;
    path[length] = '\\';
    for (;;) {
        count = sizeof(name) / sizeof(name[0]);
        error = RegEnumKeyExW(key, index, name, &count, NULL, NULL, NULL, NULL);
        if (error == ERROR_NO_MORE_ITEMS) {
            error = ERROR_SUCCESS;
            break;
        }
        if (error != ERROR_SUCCESS)
            break;
        {
            int n = narrow(name, (int)count + 1, child, REG_PATH - length - 1);
            if (n < 2) {
                error = ERROR_MORE_DATA;
                break;
            }
            error = delete_tree(system, key, child, path, length + (unsigned)n,
                                delete_native, preflight);
        }
        if (error != ERROR_SUCCESS)
            break;
        if (preflight)
            ++index;
    }
    path[length] = 0;
    RegCloseKey(key);
    if (error != ERROR_SUCCESS || preflight)
        return error;
    return delete_native ? delete_native(parent, leaf, REAL_NATIVE_VIEW, 0) :
                           RegDeleteKeyA(parent, leaf);
}

static enum setup_status write_tree(struct real_system *system,
                                    const struct setup_object *object, char *path,
                                    const struct setup_snapshot *snapshot)
{
    const struct real_registry_backups *backups = system->reg_priv;
    struct setup_snapshot before;
    char *leaf;
    char full[REG_PATH];
    HKEY parent;
    LONG error;
    enum setup_status status;
    real_delete_key delete_native = NULL;
    if (snapshot->presence == STATE_ABSENT) {
#ifndef SETUP_INF_ENGINE
        /* What cannot be saved is not removed. */
        if (!backups)
            return PORT_FAILURE;
#endif
        status = real_registry_read(system, object, &before);
        if (status != PORT_OK || before.presence == STATE_ABSENT)
            return status == PORT_OK ? PORT_NO_CHANGE : status;
        if (system->family == SETUP_NT_X64 && sizeof(void *) == 4) {
            if (system->os_major < 6)
                return PORT_FAILURE;
            delete_native = (real_delete_key)real_resolve("advapi32.dll", "RegDeleteKeyExA", OS_OTHER);
            if (!delete_native)
                return PORT_FAILURE;
        }
    } else if (snapshot->type != SETUP_BACKUP || !snapshot->length ||
               !backups || !backups->restore) {
        return PORT_FAILURE;
    }
    lstrcpyA(full, path);
    leaf = parent_path(path);
    if (!leaf)
        return PORT_FAILURE;
    error = open_key(system, path, KEY_READ | KEY_CREATE_SUB_KEY | DELETE, &parent);
    if (error != ERROR_SUCCESS)
        return missing(error) && snapshot->presence == STATE_ABSENT ?
               PORT_NO_CHANGE : PORT_FAILURE;
    if (snapshot->presence == STATE_PRESENT)
        status = backups->restore(system, object, parent, leaf, snapshot);
    else {
        unsigned length = real_text_length(full, sizeof(full));
        error = delete_tree(system, parent, leaf, full, length, delete_native, 1);
        if (error == ERROR_SUCCESS)
            error = delete_tree(system, parent, leaf, full, length, delete_native, 0);
        status = error == ERROR_SUCCESS ? PORT_OK : PORT_FAILURE;
    }
    RegCloseKey(parent);
    return status;
}

static enum setup_status write_registry_checked(void *ctx, const struct setup_object *object,
                                                const struct setup_snapshot *snapshot,
                                                const struct setup_snapshot *expected)
{
    const struct real_system *system = ctx;
    char path[REG_PATH], check[SETUP_DATA], stored[SETUP_DATA];
    WCHAR value[32], wide[SETUP_DATA];
    HKEY key;
    LONG error;
    DWORD length = snapshot->length, type = snapshot->type;
    const BYTE *bytes = snapshot->bytes;
    int n, i, tagged;
    if ((object->kind != OBJ_VALUE && object->kind != OBJ_SUBTREE && object->kind != OBJ_KEY) ||
        (snapshot->presence != STATE_ABSENT && snapshot->presence != STATE_PRESENT) ||
        length > SETUP_DATA || !registry_path(object, path) ||
        (foreign_host(path) && !(object->kind == OBJ_KEY && host_list(path))) ||
        (service_root(path) && !hidi_value(ctx, object) &&
         !(object->kind == OBJ_KEY && hidi_key(ctx, object))))
        return PORT_FAILURE;
    if (object->kind == OBJ_KEY)
        return create_key(ctx, path, snapshot);
    if (object->kind == OBJ_SUBTREE) {
        const char *part = path;
        while (*part && *part != '\\')
            ++part;
        if (!*part)
            return PORT_FAILURE;
        if (prefix(path, "SYSTEM\\")) {
            ++part;
            while (*part && *part != '\\')
                ++part;
            if (!*part)
                return PORT_FAILURE;
        }
        return write_tree(ctx, object, path, snapshot);
    }
    if (!MultiByteToWideChar(CP_ACP, 0, object->value, -1, value, 32))
        return PORT_FAILURE;
    if (type == SETUP_COMMAND && removal_command_value(object))
        type = REG_SZ;
    if (type == SETUP_COMMAND && snapshot->presence == STATE_PRESENT && uninstall_value(object)) {
        if (!snapshot_text(snapshot, uninstall_logical, sizeof(uninstall_logical)) ||
            !(length = uninstall_text(system, stored)))
            return PORT_FAILURE;
        bytes = (const BYTE *)stored;
        type = REG_SZ;
    }
    if (snapshot->presence == STATE_PRESENT && text_type(type) && length) {
        n = MultiByteToWideChar(CP_ACP, 0, (const char *)bytes, (int)length, wide, SETUP_DATA);
        if (!n || narrow(wide, n, check, SETUP_DATA) != (int)length)
            return PORT_FAILURE;
        for (i = 0; i < (int)length; ++i)
            if ((BYTE)check[i] != bytes[i])
                return PORT_FAILURE;
        bytes = (const BYTE *)wide;
        length = n * sizeof(WCHAR);
    }
    /* APPLY dispatches the declared key creations before opening the value. */
    tagged = hidi_value(system, object);
    error = open_key(ctx, path, KEY_SET_VALUE | (tagged ? KEY_QUERY_VALUE : 0), &key);
    if (error != ERROR_SUCCESS)
        return snapshot->presence == STATE_ABSENT ? result(error) : PORT_FAILURE;
    if (tagged) {
        const struct setup_snapshot *tag = &system->hidi_root_tag;
        struct setup_snapshot live;
        enum setup_status status = read_key_class(key, &live, NULL, NULL);
        if (status == PORT_OK) {
            if (tag->type != SETUP_KEY_CREATION || live.type != tag->type ||
                live.length != tag->length)
                status = PORT_CONFLICT;
            for (i = 0; status == PORT_OK && i < (int)tag->length; ++i)
                if (live.bytes[i] != tag->bytes[i])
                    status = PORT_CONFLICT;
        }
        if (status == PORT_OK) {
            real_snapshot_clear(&live);
            status = read_value(key, object->value, &live);
            if (status == PORT_NO_CHANGE) {
                live.presence = STATE_ABSENT;
                status = PORT_OK;
            }
            if (status == PORT_OK &&
                (!expected || live.presence != expected->presence ||
                 (live.presence == STATE_PRESENT &&
                  (live.type != expected->type || live.length != expected->length))))
                status = PORT_CONFLICT;
            for (i = 0; status == PORT_OK && i < (int)live.length; ++i)
                if (live.bytes[i] != expected->bytes[i])
                    status = PORT_CONFLICT;
        }
        if (status != PORT_OK) {
            RegCloseKey(key);
            return status;
        }
    }
    if (snapshot->presence == STATE_ABSENT)
        error = RegDeleteValueW(key, value);
    else if (type == SETUP_ID_LIST)
        error = long_list(object) ? write_list(key, long_list(object), snapshot) :
                                    ERROR_INVALID_DATA;
    else
        error = RegSetValueExW(key, value, 0, type, bytes, length);
    RegCloseKey(key);
    return snapshot->presence == STATE_ABSENT ? result(error) :
           error == ERROR_SUCCESS ? PORT_OK : PORT_FAILURE;
}

static enum setup_status write_registry(void *ctx, const struct setup_object *object,
                                        const struct setup_snapshot *snapshot)
{
    return write_registry_checked(ctx, object, snapshot, NULL);
}

/* An entry that an earlier build wrote reads as the command, so no step
 * writes it again; Add/Remove Programs cannot run it. */
void real_uninstall_repair(struct real_system *system)
{
    char path[REG_PATH];
    struct setup_snapshot command;
    DWORD type = 0;
    LONG error;
    HKEY key;
    if (system->os != OS_NT40 || !registry_path(&uninstall_object, path) ||
        open_key(system, path, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return;
    error = RegQueryValueExW(key, L"UninstallString", NULL, &type, NULL, NULL);
    RegCloseKey(key);
    if (error == ERROR_SUCCESS && type == SETUP_COMMAND &&
        real_registry_read(system, &uninstall_object, &command) == PORT_OK &&
        command.presence == STATE_PRESENT && write_registry(system, &uninstall_object, &command) == PORT_OK)
        (void)real_registry_flush(system, &uninstall_object);
}

enum setup_status real_registry_flush(void *ctx, const struct setup_object *object)
{
    char path[REG_PATH];
    HKEY key;
    LONG error;
    if (!registry_path(object, path))
        return PORT_FAILURE;
    do {
        error = open_key(ctx, path, KEY_QUERY_VALUE, &key);
        if (error == ERROR_SUCCESS) {
            error = RegFlushKey(key);
            RegCloseKey(key);
            return error == ERROR_SUCCESS ? PORT_OK : PORT_FAILURE;
        }
    } while (missing(error) && parent_path(path));
    return PORT_FAILURE;
}

void real_registry_backups(struct real_system *system, const struct real_registry_backups *backups)
{
    system->reg_priv = (void *)backups;
}

void real_fill_registry(struct real_system *system, struct setup_registry_port *port)
{
    if (!system->fact_subkey)
        system->fact_subkey = real_registry_subkey;
    if (!system->fact_id_list)
        system->fact_id_list = id_list;
    if (!system->fact_group_early)
        system->fact_group_early = group_early;
    system->fact_registry_value = value_effects;
    port->describe_keys = value_effects;
    port->remove_key = remove_key;
    port->read = real_registry_read;
    port->enumerate = real_registry_enumerate;
    port->write = write_registry;
    port->write_checked = write_registry_checked;
    port->flush = real_registry_flush;
}
