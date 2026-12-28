/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "padset.h"


#define SERVICES "System\\CurrentControlSet\\Services\\"
#define MACHINE_KEY "Software\\RDC\\WinHid"
#define OPTIONS_MAX 1024

static LONG real_open(void *context, const char *path, REGSAM access, int create, HKEY *key)
{
    (void)context;
    if (create)
        return RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, REG_OPTION_NON_VOLATILE,
                               access, NULL, key, NULL);
    return RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, access, key);
}

static LONG real_remove(void *context, HKEY key, const char *name)
{
    (void)context;
    return RegDeleteValueA(key, name);
}

static void real_close(void *context, HKEY key)
{
    (void)context;
    RegCloseKey(key);
}

static LONG real_query(void *context, HKEY key, const char *name, DWORD *type, BYTE *data,
                       DWORD *size)
{
    (void)context;
    return RegQueryValueExA(key, name, NULL, type, data, size);
}

static LONG real_set(void *context, HKEY key, const char *name, DWORD type, const BYTE *data,
                     DWORD size)
{
    (void)context;
    return RegSetValueExA(key, name, 0, type, data, size);
}

const struct padset_registry padset_windows_registry = {
    NULL, real_open, real_close, real_query, real_set, real_remove
};

unsigned padset_fields(const struct padset_device *device, const struct padset_system *os)
{
    return padmodel_fields(device->place, device->pad, device->stick, os);
}

int padset_key(unsigned place, const struct padset_system *os, char *path)
{
    static const char *const services[] = { "rdcps2", "rdcsmb", "rdchidi" };

    if (place == PADSET_RDCHID) {
        lstrcpyA(path, MACHINE_KEY);
        return os->win9x;
    }
    if (os->win9x) return 0;
    lstrcpyA(path, SERVICES);
    if (place == PADSET_USB)
        /* rdc-winwdm's host keeps its drivers' settings under its service. */
        lstrcatA(path, os->major < 5 ? "WDMHOST\\Drivers\\RDCUTPAD" : "rdcutpad");
    else if (place < PADSET_USB)
        lstrcatA(path, services[place]);
    else
        return 0;
    lstrcatA(path, "\\Parameters");
    return 1;
}

/* One stored number as the driver takes it: REG_DWORD, or on Windows 95, 98
 * and Me also four bytes of REG_BINARY. */
static int number(const struct padset_registry *registry, HKEY key, int binary,
                  const char *name, DWORD *value, DWORD *type)
{
    DWORD kind, size = sizeof(DWORD), got = 0;

    if (registry->query(registry->context, key, name, &kind, (BYTE *)&got, &size) !=
            ERROR_SUCCESS || size != sizeof(got) ||
        (kind != REG_DWORD && !(binary && kind == REG_BINARY)))
        return 0;
    *value = got;
    if (type) *type = kind;
    return 1;
}

/* The Options text: 1 read, 0 absent, -1 something the driver does not take. */
static int binary_taken(unsigned place, const struct padset_system *os)
{
    return os->win9x || place == PADSET_USB;
}

/* RDCHID takes a text of up to OPTIONS_MAX - 2 characters. */
static int options(const struct padset_registry *registry, HKEY key, char *text)
{
    DWORD type, size = OPTIONS_MAX - 1;
    LONG rc = registry->query(registry->context, key, "Options", &type, (BYTE *)text, &size);

    text[rc == ERROR_SUCCESS && size < OPTIONS_MAX ? size : 0] = 0;
    if (rc == ERROR_FILE_NOT_FOUND) return 0;
    if (rc != ERROR_SUCCESS || type != REG_SZ) return -1;
    return 1;
}

static void load_key(const struct padset_registry *registry, const char *path, unsigned place,
                     const struct padset_system *os, struct padset_values *values,
                     unsigned *seen)
{
    HKEY key;
    unsigned i;
    DWORD value;

    if (registry->open(registry->context, path, KEY_QUERY_VALUE, 0, &key) != ERROR_SUCCESS)
        return;
    for (i = 0; i < PADSET_FIELDS; ++i) {
        unsigned long taken;

        if (*seen & PADSET_BIT(i)) continue;
        if (!number(registry, key, binary_taken(place, os), padset_name(i), &value, NULL))
            continue;
        *seen |= PADSET_BIT(i);
        if (padmodel_takes(i, place, value, &taken)) values->value[i] = taken;
    }
    registry->close(registry->context, key);
}

/* The values one of the place's keys gives. */
static void load_values(const struct padset_registry *registry, unsigned place,
                        const char *first, const struct padset_system *os,
                        struct padset_values *values)
{
    unsigned seen = 0;
    char path[PADSET_PATH], text[OPTIONS_MAX];
    HKEY key;

    padmodel_absent(values);
    load_key(registry, first, place, os, values, &seen);
    /* The NT kernel drivers take a value missing under Parameters from the
     * service key. */
    if (!os->win9x && place < PADSET_USB) {
        lstrcpyA(path, first);
        path[lstrlenA(path) - lstrlenA("\\Parameters")] = 0;
        load_key(registry, path, place, os, values, &seen);
    }
    if (place == PADSET_RDCHID &&
        registry->open(registry->context, first, KEY_QUERY_VALUE, 0, &key) ==
            ERROR_SUCCESS) {
        if (options(registry, key, text) == 1 && padmodel_drop_no_scroll(text))
            values->value[PADSET_MIDDLE] = 0;
        registry->close(registry->context, key);
    }
}

/* The kernel drivers' Parameters key may be missing; a class key may not. */
static int may_create(const struct padset_device *device)
{
    return device->place != PADSET_USB;
}

void padset_load(const struct padset_registry *registry, const struct padset_device *device,
                 const struct padset_system *os, struct padset_values *values)
{
    if (device->keys) load_values(registry, device->place, device->key[0], os, values);
    else padmodel_absent(values);
}

/* The service key above a kernel driver's Parameters key. */
static void service_path(const char *parameters, char *path)
{
    lstrcpyA(path, parameters);
    path[lstrlenA(path) - lstrlenA("\\Parameters")] = 0;
}

LONG padset_access(const struct padset_registry *registry, const struct padset_device *device,
                   const struct padset_system *os)
{
    unsigned i;
    HKEY key;
    LONG rc;

    (void)os;
    for (i = 0; i < device->keys; ++i) {
        rc = registry->open(registry->context, device->key[i], KEY_QUERY_VALUE | KEY_SET_VALUE,
                            0, &key);
        /* A kernel driver's missing Parameters key can be created only with
         * the right to do so above it. */
        if (rc == ERROR_FILE_NOT_FOUND && device->place < PADSET_USB) {
            char path[PADSET_PATH];

            service_path(device->key[i], path);
            rc = registry->open(registry->context, path, KEY_CREATE_SUB_KEY, 0, &key);
        }
        if (rc == ERROR_FILE_NOT_FOUND && may_create(device)) continue;
        if (rc != ERROR_SUCCESS) return rc;
        registry->close(registry->context, key);
    }
    return ERROR_SUCCESS;
}

static LONG write_number(const struct padset_registry *registry, HKEY key, int binary,
                         const char *name, DWORD value)
{
    DWORD old, type = REG_DWORD;

    /* A value keeps the type it had. */
    number(registry, key, binary, name, &old, &type);
    return registry->set(registry->context, key, name, type, (const BYTE *)&value,
                         sizeof(value));
}

static LONG drop(const struct padset_registry *registry, HKEY key, const char *name)
{
    LONG rc = registry->remove(registry->context, key, name);

    return rc == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : rc;
}

static LONG save_key(const struct padset_registry *registry, HKEY key,
                     const struct padset_device *device, const struct padset_system *os,
                     const struct padset_values *before, const struct padset_values *after,
                     int defaults)
{
    int binary = binary_taken(device->place, os);
    unsigned i, mask = padset_fields(device, os);
    unsigned long power_on;
    enum padset_action action;
    const char *name;
    DWORD value;
    LONG rc;
    char text[OPTIONS_MAX];
    int vxd = device->place == PADSET_RDCHID;

    for (i = 0; i < PADSET_FIELDS; ++i) {
        if (!(mask & PADSET_BIT(i))) continue;
        action = padmodel_change(i, device->place, before->value[i], after->value[i], defaults);
        if (action == PADSET_KEEP) continue;
        if (action == PADSET_REFUSE) return ERROR_INVALID_PARAMETER;
        value = after->value[i];
        if (i == PADSET_MIDDLE && value && vxd &&
            options(registry, key, text) == 1 && padmodel_drop_no_scroll(text)) {
            rc = registry->set(registry->context, key, "Options", REG_SZ, (const BYTE *)text,
                               (DWORD)lstrlenA(text) + 1);
            if (rc != ERROR_SUCCESS) return rc;
        }
        rc = action == PADSET_DELETE ? drop(registry, key, padset_name(i)) :
                                       write_number(registry, key, binary, padset_name(i), value);
        if (rc != ERROR_SUCCESS) return rc;
    }
    if (vxd || !defaults || !(mask & PADSET_BIT(PADSET_SENSITIVITY))) return ERROR_SUCCESS;
    /* docs/using/nt-settings.md: Restore defaults writes the power-on values,
     * also where none was set, as a stick can keep one over a warm start. */
    for (i = 0; padmodel_hidden(i, &name, &power_on); ++i) {
        if (number(registry, key, binary, name, &value, NULL) && value == power_on) continue;
        rc = write_number(registry, key, binary, name, power_on);
        if (rc != ERROR_SUCCESS) return rc;
    }
    return ERROR_SUCCESS;
}

LONG padset_save(const struct padset_registry *registry, const struct padset_device *device,
                 const struct padset_system *os, const struct padset_values *before,
                 const struct padset_values *after, int defaults)
{
    unsigned i;
    HKEY key;
    LONG rc;
    struct padset_values own;
    const struct padset_values *was;

    for (i = 0; i < device->keys; ++i) {
        was = before;
        /* Windows 95, 98 and Me keep a key for each USB pad, and the keys can
         * differ: Restore defaults compares each with its own values. */
        if (defaults && os->win9x && device->place == PADSET_USB) {
            load_values(registry, PADSET_USB, device->key[i], os, &own);
            was = &own;
        }
        rc = registry->open(registry->context, device->key[i], KEY_QUERY_VALUE | KEY_SET_VALUE,
                            may_create(device), &key);
        if (rc != ERROR_SUCCESS) return rc;
        rc = save_key(registry, key, device, os, was, after, defaults);
        registry->close(registry->context, key);
        if (rc != ERROR_SUCCESS) return rc;
    }
    return ERROR_SUCCESS;
}
