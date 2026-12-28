/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "calrecord.h"
#include "../../win32/rdchmon/serialwire.h"
#include "rdchbind.h"

#define I2C "Services\\RDCHIDI\\Parameters"
#define TSER "Services\\RDCTSER\\Parameters"
#define HOSTED "Services\\WDMHOST\\Drivers\\RDCTOUCH\\Parameters"
#define SYSTEM_SET "SYSTEM\\CurrentControlSet\\"

struct migration {
    const char *binding;
    char parent[SETUP_NAME + sizeof(SYSTEM_SET)];
    struct cal_store_port port;
};

static int offline(SC_HANDLE scm, const char *name)
{
    SC_HANDLE service = OpenServiceA(scm, name, SERVICE_QUERY_STATUS);
    SERVICE_STATUS state;
    int stopped;

    if (!service)
        return GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST;
    stopped = QueryServiceStatus(service, &state) && state.dwCurrentState == SERVICE_STOPPED;
    CloseServiceHandle(service);
    return stopped;
}

static enum cal_store_outcome exact_binding(void *context)
{
    struct migration *m = context;
    char name[SETUP_NAME];
    HKEY key;
    DWORD at, length;
    LONG result;
    int exact = 0;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, m->parent, 0, KEY_ENUMERATE_SUB_KEYS, &key) != ERROR_SUCCESS)
        return CAL_STORE_UNAVAILABLE;
    for (at = 0;; ++at) {
        length = sizeof(name);
        result = RegEnumKeyExA(key, at, name, &length, NULL, NULL, NULL, NULL);
        if (result != ERROR_SUCCESS)
            break;
        if (!lstrcmpiA(name, m->binding)) {
            exact = !lstrcmpA(name, m->binding);
            break;
        }
    }
    RegCloseKey(key);
    return exact ? CAL_STORE_OK : CAL_STORE_KEY_CONFLICT;
}

static int migrate_port(void *context, const struct rdch_ini *ini, struct cal_store_port *out)
{
    const struct migration *m = context;
    (void)ini;
    *out = m->port;
    return 1;
}

static int owned(const struct setup_entry *e, unsigned owner)
{
    return e->owners == owner &&
           (e->flags & (ENTRY_OWNED | ENTRY_CALIBRATION | ENTRY_SHARED)) ==
           (ENTRY_OWNED | ENTRY_CALIBRATION);
}

static int configured(const struct setup_generation *g, struct migration *m, unsigned *com)
{
    const char *setting = real_calrecord_serial(g, 0);
    unsigned protocol;

    if (!setting || !rdch_serial_parse(setting, com, &protocol, &m->port.baud) ||
        !protocol)  /* auto names no binding to migrate to */
        return 0;
    m->port.protocol = protocol;
    return 1;
}

static int optional_dword(HKEY key, const char *name, rdch_u32 *value)
{
    DWORD type, size = sizeof(*value);
    LONG status = RegQueryValueExA(key, name, NULL, &type, (BYTE *)value, &size);
    if (status == ERROR_FILE_NOT_FOUND)
        return 0;
    return status == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(*value) ? 1 : -1;
}

static void migrate_hosted_configuration(struct migration *m)
{
    static const char *const names[] = {
        "TouchRotation", "TouchSwapXY", "TouchInvertX", "TouchInvertY",
        "TouchXMin", "TouchXMax", "TouchYMin", "TouchYMax"
    };
    static const char state[] = "LegacyConfigurationState";
    struct cal_setup_touch_settings legacy, normalized;
    rdch_u32 *inputs[] = { &legacy.rotation, &legacy.swap, &legacy.invert_x, &legacy.invert_y,
                           &legacy.x_min, &legacy.x_max, &legacy.y_min, &legacy.y_max };
    const rdch_u32 *values[] = {
        &normalized.rotation, &normalized.swap, &normalized.invert_x, &normalized.invert_y,
        &normalized.x_min, &normalized.x_max, &normalized.y_min, &normalized.y_max
    };
    struct rdch_reg_gate gate;
    struct rdch_reg_os os;
    HKEY source = NULL, binding = NULL;
    char attributed[193], path[sizeof(m->parent) + sizeof(attributed)];
    DWORD type, kind, left = 0, length = sizeof(attributed);
    rdch_u32 value;
    unsigned i;
    int found;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, CAL_SETUP_HOSTED_ROOT, 0, KEY_QUERY_VALUE,
                      &source) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExA(source, CAL_SETUP_HOSTED_ATTRIBUTION, NULL, &type,
                         (BYTE *)attributed, &length) != ERROR_SUCCESS ||
        type != REG_SZ || length > sizeof(attributed) ||
        length != (DWORD)lstrlenA(m->binding) + 1 ||
        attributed[length - 1] || lstrcmpA(attributed, m->binding) ||
        !rdch_winreg_os(&rdch_winapi_real, &os) ||
        rdch_reg_acquire(&gate, &rdch_winreg_ops, (void *)&rdch_winapi_real, &os) != RDCH_REG_CURRENT)
        goto done;
    lstrcpyA(path, m->parent);
    lstrcatA(path, "\\");
    lstrcatA(path, m->binding);
    if (exact_binding(m) != CAL_STORE_OK ||
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                      &binding) != ERROR_SUCCESS ||
        RegQueryValueExA(binding, "TouchCalData", NULL, &kind, NULL, &left) != ERROR_FILE_NOT_FOUND ||
        RegQueryValueExA(binding, "TouchCalBackup", NULL, &kind, NULL, &left) != ERROR_FILE_NOT_FOUND)
        goto leave;
    found = optional_dword(binding, state, &value);
    if (found < 0 || (found && value != 0))
        goto leave;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (!found && optional_dword(binding, names[i], &value) != 0)
            goto leave;
        {
            int read = optional_dword(source, names[i], inputs[i]);
            if (read < 0)
                goto leave;
            if (!read)
                *inputs[i] = 0xffffffffUL;
        }
    }
    if (!cal_setup_touch_configuration(&legacy, 0, 0, &normalized))
        goto leave;

    /* Mark the transaction before the first DWORD. A retry can write the
     * whole group again. The producer must inherit while state is zero. */
    value = 0;
    if (RegSetValueExA(binding, state, 0, REG_DWORD, (BYTE *)&value, sizeof(value)) != ERROR_SUCCESS ||
        RegFlushKey(binding) != ERROR_SUCCESS)
        goto leave;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (RegSetValueExA(binding, names[i], 0, REG_DWORD,
                          (const BYTE *)values[i], sizeof(value)) != ERROR_SUCCESS)
            goto leave;
    if (RegFlushKey(binding) != ERROR_SUCCESS)
        goto leave;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (optional_dword(binding, names[i], &value) != 1 || value != *values[i])
            goto leave;
    value = 1;
    if (RegSetValueExA(binding, state, 0, REG_DWORD, (BYTE *)&value, sizeof(value)) == ERROR_SUCCESS)
        RegFlushKey(binding);
leave:
    if (binding)
        RegCloseKey(binding);
    rdch_reg_release(&gate);
done:
    RegCloseKey(source);
}

void real_setup_migrate(struct real_calrecord *record)
{
    static const struct {
        unsigned owner;
        const char *service, *parameters;
        enum cal_store_kind kind;
    } routes[] = {
        { CMP_HIDI, "RDCHIDI", I2C, CAL_STORE_NT },
        { CMP_SERIAL, "RDCTSER", TSER, CAL_STORE_NT },
        { CMP_HOSTED, "WDMHOST", HOSTED, CAL_STORE_HOSTED }
    };
    const struct setup_generation *g = &record->work->inventory;
    struct cal_store_location where = {0};
    struct migration m;
    struct cal_store *store;
    const struct setup_entry *e;
    SC_HANDLE scm;
    SC_LOCK lock;
    unsigned route, i, length, com, prefix_length, n;
    char root[SETUP_NAME], prefix[SETUP_NAME], ini[SETUP_ROOT], id[] = "COM1", serial_id[32], *buffers;
    int serial_configured;

    if (!(g->components & (CMP_HIDI | CMP_SERIAL | CMP_HOSTED)) || !real_calrecord_admit(record))
        return;
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_LOCK | SC_MANAGER_CONNECT);
    lock = scm ? LockServiceDatabase(scm) : NULL;
    store = VirtualAlloc(NULL, sizeof(*store), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!lock || !store)
        goto done;

    where.context = &m;
    for (route = 0; route < sizeof(routes) / sizeof(routes[0]); ++route) {
        if (!(g->components & routes[route].owner) || !offline(scm, routes[route].service))
            continue;
        lstrcpyA(root, SYSTEM_SET);
        lstrcatA(root, routes[route].parameters);
        where.registry_root = root;
        lstrcpyA(m.parent, root);
        lstrcatA(m.parent, "\\Calibration");
        where.check_binding = exact_binding;
        where.port = NULL;
        serial_configured = routes[route].owner == CMP_SERIAL && configured(g, &m, &com);
        if (serial_configured) {
            if (!rdch_bind_serial(serial_id, sizeof(serial_id), com,
                                  (enum rdch_bind_protocol)(m.port.protocol - 1)))
                continue;
            where.port = migrate_port;
        }
        length = lstrlenA(routes[route].parameters);
        for (i = 0; i < g->count; ++i) {
            e = &g->entries[i];
            if (!owned(e, routes[route].owner))
                continue;
            if (e->object.kind == OBJ_FILE && serial_configured && com <= 4 &&
                !lstrcmpA(e->object.name, "RDCHID\\RDCHID.INI") &&
                (unsigned)lstrlenA(record->system->install_dir) <= sizeof(ini) - sizeof("\\RDCHID.INI")) {
                lstrcpyA(ini, record->system->install_dir);
                lstrcatA(ini, "\\RDCHID.INI");
                where.ini_path = ini;
                where.check_binding = NULL;
                id[3] = (char)('0' + com);
                buffers = VirtualAlloc(NULL, 2 * RDCH_INI_MAX, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
                if (buffers) {
                    if (cal_store_open(store, id, CAL_STORE_INI, NULL, &rdch_winapi_real,
                                       &where, buffers, buffers + RDCH_INI_MAX) == CAL_STORE_OK)
                        cal_setup_migrate(store, 1);
                    VirtualFree(buffers, 0, MEM_RELEASE);
                }
                where.check_binding = exact_binding;
                where.ini_path = NULL;
            }
            if (e->object.kind != OBJ_VALUE || lstrcmpA(e->object.value, "TouchCalData") ||
                (unsigned)lstrlenA(e->object.name) <= length + sizeof("\\Calibration\\") - 1)
                continue;
            prefix_length = length + sizeof("\\Calibration\\") - 1;
            for (n = 0; n < prefix_length; ++n)
                prefix[n] = e->object.name[n];
            prefix[n] = 0;
            lstrcpyA(ini, routes[route].parameters);
            lstrcatA(ini, "\\Calibration\\");
            if (lstrcmpA(prefix, ini))
                continue;
            m.binding = e->object.name + length + sizeof("\\Calibration\\") - 1;
            if (routes[route].owner == CMP_SERIAL &&
                (!serial_configured || lstrcmpA(serial_id, m.binding)))
                continue;
            if (cal_store_open(store, m.binding, routes[route].kind, NULL, &rdch_winapi_real,
                               &where, NULL, NULL) != CAL_STORE_OK)
                continue;
            if (routes[route].owner == CMP_HOSTED)
                migrate_hosted_configuration(&m);
            cal_setup_migrate(store, 1);
        }
    }
done:
    if (store) VirtualFree(store, 0, MEM_RELEASE);
    if (lock) UnlockServiceDatabase(lock);
    if (scm) CloseServiceHandle(scm);
    real_calrecord_leave(record);
}
