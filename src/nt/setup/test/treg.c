/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static LONG WINAPI fixture_open(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
static LONG WINAPI fixture_create(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM,
                                  LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);
static LONG WINAPI fixture_close(HKEY);
static LONG WINAPI fixture_key_info(HKEY, LPWSTR, LPDWORD, LPDWORD, LPDWORD,
                                    LPDWORD, LPDWORD, LPDWORD, LPDWORD,
                                    LPDWORD, LPDWORD, PFILETIME);
static LONG WINAPI fixture_remove(HANDLE);
static LONG WINAPI fixture_set(HKEY, LPCWSTR, DWORD, DWORD, const BYTE *, DWORD);
static LONG WINAPI fixture_delete(HKEY, LPCWSTR);
static LONG WINAPI fixture_value(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
static SC_HANDLE WINAPI fixture_manager(LPCSTR, LPCSTR, DWORD);
static SC_HANDLE WINAPI fixture_service(SC_HANDLE, LPCSTR, DWORD);
static BOOL WINAPI fixture_scm_close(SC_HANDLE);
static BOOL WINAPI fixture_query(SC_HANDLE, LPQUERY_SERVICE_CONFIGA, DWORD, LPDWORD);
static BOOL WINAPI fixture_query_w(SC_HANDLE, LPQUERY_SERVICE_CONFIGW, DWORD, LPDWORD);
static BOOL WINAPI fixture_change(SC_HANDLE, DWORD, DWORD, DWORD, LPCSTR, LPCSTR,
                                  LPDWORD, LPCSTR, LPCSTR, LPCSTR, LPCSTR);
#define RegOpenKeyExA fixture_open
#define RegCreateKeyExA fixture_create
#define RegCloseKey fixture_close
#define RegFlushKey fixture_flush
static LONG WINAPI fixture_flush(HKEY);
#define RegSetValueExW fixture_set
#define RegDeleteValueW fixture_delete
#define RegQueryValueExW fixture_value
#define OpenSCManagerA fixture_manager
#define OpenServiceA fixture_service
#define CloseServiceHandle fixture_scm_close
#define QueryServiceConfigA fixture_query
#define QueryServiceConfigW fixture_query_w
#define ChangeServiceConfigA fixture_change
#define RegQueryInfoKeyW fixture_key_info
#ifndef TEST_REGISTRY_SOURCE
#define TEST_REGISTRY_SOURCE "../portreg.c"
#endif
#include TEST_REGISTRY_SOURCE
#ifndef TEST_SCM_PORT_SOURCE
#define TEST_SCM_PORT_SOURCE "../portscm.c"
#endif
#include TEST_SCM_PORT_SOURCE

static int failures, parent_exists, created, value_present, sets, changes;
static LONG open_error, set_error;
static int key_paths, remove_calls, hidi_paths, replace_on_write_open;
static struct fixture_key {
    int exists;
    char cls[52];
    DWORD values, children, type;
    BYTE start;
} keys[3], replacement;
static int replacement_open, drift_on_write_open, appear_on_write_open, retype_on_write_open;
static int vanish_on_write_open;
static DWORD service_error, query_error, change_error;
static SC_HANDLE scm_handle;
static int unexpected_probe_success, lossy_image;
static DWORD service_tag;
/* The configuration beside the image path. */
static DWORD config_type = SERVICE_KERNEL_DRIVER, config_start = SERVICE_DEMAND_START;
static DWORD config_error = SERVICE_ERROR_NORMAL;
#define FIXTURE_DEPENDENCIES "+FixtureGroup\0Other\0"
static char config_group[64], config_display[64];
static char config_dependencies[64] = FIXTURE_DEPENDENCIES;
static char image[SETUP_DATA];

#define CHECK(condition) do {     if (!(condition)) {         printf("FAIL line %d: %s\n", __LINE__, #condition);         ++failures;     } } while (0)

/* The Add/Remove Programs key, holding one value as it is stored. */
static LONG WINAPI fixture_flush(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}

static int arp_key;
static DWORD arp_type, arp_size;
static BYTE arp_data[512];

/* One open key whose long list the driver's entry holds. */
static int list_key, list_opens;

void *real_resolve(const char *module, const char *name, enum setup_os gate)
{
    if ((key_paths || list_key) && !strcmp(module, "ntdll.dll") &&
        !strcmp(name, "NtDeleteKey") && gate == OS_NT31)
        return (void *)fixture_remove;
    (void)module;
    (void)name;
    (void)gate;
    return NULL;
}

/* The hosted touch entry, on keys[2]: bit 0 HostStatus, 1 HostDevices, 2 another value. */
static int host_entry;
static unsigned host_values;

static unsigned host_bit(LPCWSTR name)
{
    return !lstrcmpW(name, L"HostStatus") ? 1U : !lstrcmpW(name, L"HostDevices") ? 2U : 0;
}

/* No key from this path down is there. */
static const char *lost_from;
static DWORD list_size, list_type;
static BYTE list_data[0x4000];

static LONG WINAPI fixture_open(HKEY root, LPCSTR path, DWORD reserved,
                                REGSAM access, PHKEY key)
{
    if (arp_key) {
        CHECK(root == HKEY_LOCAL_MACHINE && !reserved && access &&
              !lstrcmpiA(path, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID"));
        *key = (HKEY)&arp_key;
        return ERROR_SUCCESS;
    }
    if (list_key) {
        CHECK(root == HKEY_LOCAL_MACHINE && !reserved && access && path[0]);
        if (lost_from && !_strnicmp(path, lost_from, strlen(lost_from)))
            return ERROR_FILE_NOT_FOUND;
        ++list_opens;
        *key = (HKEY)&list_key;
        return ERROR_SUCCESS;
    }
    if (key_paths) {
        unsigned i;
        static const char *const paths[] = {
            "Software", "Software\\RDC", "Software\\RDC\\WinHid"
        };
        static const char *const hidi[] = {
            "SYSTEM\\CurrentControlSet\\Services",
            "SYSTEM\\CurrentControlSet\\Services\\RDCHIDI",
            "SYSTEM\\CurrentControlSet\\Services\\RDCHIDI\\Parameters"
        };
        CHECK(root == HKEY_LOCAL_MACHINE && !reserved && access);
        if (open_error)
            return open_error;
        if (host_entry) {
            CHECK(!lstrcmpiA(path, "SYSTEM\\CurrentControlSet\\" SETUP_TOUCH_KEY));
            *key = (HKEY)&keys[2];
            return keys[2].exists ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
        }
        for (i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i)
            if (!lstrcmpiA(path, hidi_paths ? hidi[i] : paths[i]) && keys[i].exists) {
                if (hidi_paths && i == 1 && (access & KEY_SET_VALUE) && replace_on_write_open) {
                    replacement = keys[i];
                    replacement.cls[3] = 'F';
                    replacement_open = 1;
                    replace_on_write_open = 0;
                }
                if (hidi_paths && i == 1 && (access & KEY_SET_VALUE) && drift_on_write_open) {
                    keys[i].start = 23;
                    drift_on_write_open = 0;
                }
                /* Another writer adds Start, or rewrites it with the same
                 * bytes under another type, after the earlier check. */
                if (hidi_paths && i == 1 && (access & KEY_SET_VALUE) && appear_on_write_open) {
                    keys[i].values = 1;
                    keys[i].start = 4;
                    appear_on_write_open = 0;
                }
                if (hidi_paths && i == 1 && (access & KEY_SET_VALUE) && retype_on_write_open) {
                    keys[i].type = REG_BINARY;
                    retype_on_write_open = 0;
                }
                if (hidi_paths && i == 1 && (access & KEY_SET_VALUE) && vanish_on_write_open) {
                    keys[i].values = 0;
                    vanish_on_write_open = 0;
                }
                *key = hidi_paths && i == 1 && replacement_open ?
                       (HKEY)&replacement : (HKEY)&keys[i];
                return ERROR_SUCCESS;
            }
        return ERROR_FILE_NOT_FOUND;
    }
    CHECK(root == HKEY_LOCAL_MACHINE && !reserved && access == KEY_SET_VALUE);
    CHECK(!strcmp(path, "SOFTWARE\\RDC\\WinHID"));
    if (open_error)
        return open_error;
    if (!parent_exists)
        return ERROR_FILE_NOT_FOUND;
    *key = (HKEY)&parent_exists;
    return ERROR_SUCCESS;
}

static LONG WINAPI fixture_create(HKEY root, LPCSTR path, DWORD reserved, LPSTR cls,
                                  DWORD options, REGSAM access, LPSECURITY_ATTRIBUTES security,
                                  PHKEY key, LPDWORD disposition)
{
    if (key_paths) {
        unsigned i = root == (HKEY)&keys[0] ? 1 : 2;
        CHECK(root == (HKEY)&keys[i - 1] && keys[i - 1].exists);
        CHECK(!strcmp(path, hidi_paths ? (i == 1 ? "RDCHIDI" : "Parameters") :
                                        (i == 1 ? "RDC" : "WinHid")) && reserved == 0);
        CHECK(cls && strlen(cls) < sizeof(keys[i].cls) && !security);
        CHECK(options == REG_OPTION_NON_VOLATILE && (access & KEY_SET_VALUE));
        *key = (HKEY)&keys[i];
        *disposition = REG_OPENED_EXISTING_KEY;
        if (!keys[i].exists) {
            ++created;
            keys[i].exists = 1;
            strcpy(keys[i].cls, cls);
            ++keys[i - 1].children;
            *disposition = REG_CREATED_NEW_KEY;
        }
        return ERROR_SUCCESS;
    }
    (void)cls;
    (void)options;
    (void)security;
    (void)disposition;
    if (!parent_exists && !open_error) {
        ++created;
        parent_exists = 1;
    }
    return fixture_open(root, path, reserved, access, key);
}

static LONG WINAPI fixture_close(HKEY key)
{
    if (arp_key) {
        CHECK(key == (HKEY)&arp_key);
        return ERROR_SUCCESS;
    }
    if (list_key) {
        CHECK(key == (HKEY)&list_key);
        return ERROR_SUCCESS;
    }
    if (key_paths)
        CHECK(key == (HKEY)&keys[0] || key == (HKEY)&keys[1] || key == (HKEY)&keys[2] ||
              (hidi_paths && key == (HKEY)&replacement));
    else
        CHECK(key == (HKEY)&parent_exists);
    return ERROR_SUCCESS;
}

static LONG WINAPI fixture_set(HKEY key, LPCWSTR name, DWORD reserved, DWORD type,
                               const BYTE *data, DWORD size)
{
    if (arp_key) {
        CHECK(key == (HKEY)&arp_key && !lstrcmpiW(name, L"UninstallString") && !reserved &&
              size <= sizeof(arp_data));
        memcpy(arp_data, data, size);
        arp_size = size;
        arp_type = type;
        ++sets;
        return ERROR_SUCCESS;
    }
    if (list_key) {
        CHECK(!lstrcmpW(name, L"HardwareIds") && size <= sizeof(list_data));
        memcpy(list_data, data, size);
        list_size = size;
        list_type = type;
        ++sets;
        return ERROR_SUCCESS;
    }
    if (hidi_paths) {
        struct fixture_key *item = (struct fixture_key *)key;
        CHECK((item == &keys[1] || item == &replacement) && !reserved && !lstrcmpW(name, L"Start"));
        CHECK(type == REG_DWORD && size == 4 && (data[0] == 4 || data[0] == 1));
        item->values = 1;
        item->start = data[0];
        item->type = type;
        ++sets;
        return ERROR_SUCCESS;
    }
    if (key_paths) {
        CHECK(keys[2].exists && key == (HKEY)&keys[2] && !reserved);
        ++keys[2].values;
    } else
        CHECK(parent_exists && key == (HKEY)&parent_exists && !reserved);
    CHECK(name[0] == 'I' && type == REG_DWORD && size == 4 && data[0] == 1);
    ++sets;
    if (!set_error)
        value_present = 1;
    return set_error;
}

static LONG WINAPI fixture_value(HKEY key, LPCWSTR name, LPDWORD reserved,
                                 LPDWORD type, LPBYTE data, LPDWORD size)
{
    const struct fixture_key *item = (const struct fixture_key *)key;
    if (arp_key) {
        DWORD room = data ? *size : 0;
        CHECK(!lstrcmpiW(name, L"UninstallString"));
        if (!arp_size)
            return ERROR_FILE_NOT_FOUND;
        *type = arp_type;
        if (size)
            *size = arp_size;
        if (data && room < arp_size)
            return ERROR_MORE_DATA;
        if (data)
            memcpy(data, arp_data, arp_size);
        return ERROR_SUCCESS;
    }
    if (list_key) {
        DWORD room = *size;
        CHECK(!lstrcmpW(name, L"HardwareIds"));
        if (!list_size)
            return ERROR_FILE_NOT_FOUND;
        *type = list_type;
        *size = list_size;
        if (data && room < list_size)
            return ERROR_MORE_DATA;
        if (data)
            memcpy(data, list_data, list_size);
        return ERROR_SUCCESS;
    }
    if (host_entry)
        return host_values & host_bit(name) ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    CHECK(hidi_paths && (item == &keys[1] || item == &replacement) &&
          !lstrcmpW(name, L"Start") && !reserved && *size >= 4);
    if (!item->values)
        return ERROR_FILE_NOT_FOUND;
    *type = item->type ? item->type : REG_DWORD;
    *size = 4;
    memset(data, 0, 4);
    data[0] = item->start;
    return ERROR_SUCCESS;
}

static LONG WINAPI fixture_delete(HKEY key, LPCWSTR name)
{
    if (host_entry) {
        CHECK(host_values & host_bit(name));
        host_values &= ~host_bit(name);
        --keys[2].values;
        return ERROR_SUCCESS;
    }
    if (hidi_paths) {
        struct fixture_key *item = (struct fixture_key *)key;
        CHECK((item == &keys[1] || item == &replacement) && !lstrcmpW(name, L"Start"));
        if (!item->values)
            return ERROR_FILE_NOT_FOUND;
        --item->values;
        return ERROR_SUCCESS;
    }
    if (key_paths)
        CHECK(keys[2].exists && key == (HKEY)&keys[2] && name[0] == 'I');
    else
        CHECK(parent_exists && key == (HKEY)&parent_exists && name[0] == 'I');
    if (!value_present)
        return ERROR_FILE_NOT_FOUND;
    value_present = 0;
    if (key_paths)
        --keys[2].values;
    return ERROR_SUCCESS;
}

static LONG WINAPI fixture_key_info(HKEY key, LPWSTR cls, LPDWORD length,
                                    LPDWORD reserved, LPDWORD children, LPDWORD child_name,
                                    LPDWORD child_class, LPDWORD values, LPDWORD value_name,
                                    LPDWORD data, LPDWORD security, PFILETIME timestamp)
{
    const struct fixture_key *item = (const struct fixture_key *)key;
    DWORD i, size = (DWORD)strlen(item->cls);
    /* NT 3.1 and 3.5 end a process that leaves out a result. */
    CHECK(!reserved && children && child_name && child_class && values && value_name &&
          data && security && timestamp);
    CHECK(item->exists);
    if (*length <= size)
        return ERROR_MORE_DATA;
    for (i = 0; i <= size; ++i)
        cls[i] = (WCHAR)item->cls[i];
    *length = size;
    if (children)
        *children = item->children;
    if (values)
        *values = item->values;
    return ERROR_SUCCESS;
}

static int add_on_remove;

static LONG WINAPI fixture_remove(HANDLE key)
{
    struct fixture_key *item = key;
    CHECK(item == &keys[1] || item == &keys[2]);
    ++remove_calls;
    if (add_on_remove && item == &keys[1])
        ++item->values;
    if (!item->exists || item->children)
        return -1;
    memset(item, 0, sizeof(*item));
    --(item - 1)->children;
    return 0;
}

static SC_HANDLE WINAPI fixture_manager(LPCSTR machine, LPCSTR database, DWORD access)
{
    CHECK(!machine && !database && (access & SC_MANAGER_CONNECT));
    return scm_handle;
}

static SC_HANDLE WINAPI fixture_service(SC_HANDLE manager, LPCSTR name, DWORD access)
{
    CHECK(manager == scm_handle && (!strcmp(name, "Fixture") || !strcmp(name, "WDMHOST") || !strcmp(name, "RDCTSER") || !strcmp(name, "RDCPS2")) && access);
    if (service_error) {
        SetLastError(service_error);
        return NULL;
    }
    return scm_handle;
}

static BOOL WINAPI fixture_scm_close(SC_HANDLE handle)
{
    CHECK(handle == scm_handle);
    return TRUE;
}

static BOOL WINAPI fixture_query(SC_HANDLE service, LPQUERY_SERVICE_CONFIGA config,
                                 DWORD size, LPDWORD needed)
{
    CHECK(service == scm_handle);
    if (!config) {
        CHECK(!size);
        *needed = sizeof(*config);
        SetLastError(unexpected_probe_success ? ERROR_SERVICE_MARKED_FOR_DELETE :
                     query_error ? query_error : ERROR_INSUFFICIENT_BUFFER);
        return unexpected_probe_success;
    }
    CHECK(size == sizeof(*config));
    memset(config, 0, sizeof(*config));
    config->dwServiceType = config_type;
    config->dwStartType = config_start;
    config->dwErrorControl = config_error;
    config->lpBinaryPathName = lossy_image ? "?.sys" : image;
    config->lpDependencies = config_dependencies;
    config->lpLoadOrderGroup = config_group;
    config->lpDisplayName = config_display;
    return TRUE;
}

static BOOL WINAPI fixture_query_w(SC_HANDLE service, LPQUERY_SERVICE_CONFIGW config,
                                   DWORD size, LPDWORD needed)
{
    QUERY_SERVICE_CONFIGA narrow_config;
    static WCHAR dependencies[64], group[64], display[64];
    unsigned i;
    static WCHAR wide_image[SETUP_DATA];
    if (!fixture_query(service, config ? &narrow_config : NULL, size, needed))
        return FALSE;
    if (config) {
        memset(config, 0, sizeof(*config));
        config->dwServiceType = narrow_config.dwServiceType;
        config->dwStartType = narrow_config.dwStartType;
        config->dwErrorControl = narrow_config.dwErrorControl;
        config->lpBinaryPathName = wide_image;
        for (i = 0; i < 64; ++i)
            dependencies[i] = (unsigned char)config_dependencies[i];
        CHECK(MultiByteToWideChar(CP_ACP, 0, config_group, -1, group, 64));
        CHECK(MultiByteToWideChar(CP_ACP, 0, config_display, -1, display, 64));
        config->lpDependencies = dependencies;
        config->lpLoadOrderGroup = group;
        config->lpDisplayName = display;
        config->dwTagId = service_tag;
        CHECK(MultiByteToWideChar(CP_ACP, 0, narrow_config.lpBinaryPathName, -1,
                                  wide_image, SETUP_DATA));
        if (lossy_image)
            wide_image[0] = 0xd800;
    }
    return TRUE;
}

/* The fields the last change passed. */
enum { CHANGE_TYPE = 1, CHANGE_START = 2, CHANGE_ERROR = 4, CHANGE_PATH = 8,
       CHANGE_GROUP = 16, CHANGE_DEPENDENCIES = 32, CHANGE_DISPLAY = 64,
       CHANGE_NONE = 128, CHANGE_EVERY = 127 };
static int change_form;
static DWORD wanted_start = SERVICE_DEMAND_START;

static BOOL WINAPI fixture_change(SC_HANDLE service, DWORD type, DWORD start, DWORD error,
                                  LPCSTR path, LPCSTR group, LPDWORD tag, LPCSTR dependencies,
                                  LPCSTR account, LPCSTR password, LPCSTR display)
{
    change_form = (type != SERVICE_NO_CHANGE ? CHANGE_TYPE : 0) |
                  (start != SERVICE_NO_CHANGE ? CHANGE_START : 0) |
                  (error != SERVICE_NO_CHANGE ? CHANGE_ERROR : 0) |
                  (path ? CHANGE_PATH : 0) | (group ? CHANGE_GROUP : 0) |
                  (dependencies ? CHANGE_DEPENDENCIES : 0) | (display ? CHANGE_DISPLAY : 0);
    CHECK(service == scm_handle && !tag && !account && !password);
    CHECK(start == SERVICE_NO_CHANGE || start == wanted_start);
    if (change_error) {
        SetLastError(change_error);
        return FALSE;
    }
    ++changes;
    if (path)
        strcpy(image, path);
    if (type != SERVICE_NO_CHANGE)
        config_type = type;
    if (start != SERVICE_NO_CHANGE)
        config_start = start;
    if (error != SERVICE_NO_CHANGE)
        config_error = error;
    if (group)
        strcpy(config_group, group);
    if (display)
        strcpy(config_display, display);
    if (dependencies) {
        unsigned n = 0;
        while (dependencies[n])
            n += lstrlenA(dependencies + n) + 1;
        memset(config_dependencies, 0, sizeof(config_dependencies));
        memcpy(config_dependencies, dependencies, n);
    }
    return TRUE;
}

static void registry_values(void)
{
    struct real_system system = { 0 };
    struct setup_registry_port port;
    struct setup_object object = { OBJ_VALUE, "SOFTWARE\\RDC\\WinHID", "Identity" };
    struct setup_snapshot present, absent;
    real_fill_registry(&system, &port);
    real_encode_dword(&present, 1);
    real_snapshot_clear(&absent);
    absent.presence = STATE_ABSENT;

    CHECK(port.write(&system, &object, &present) == PORT_FAILURE);
    CHECK(!created && !parent_exists && !sets && !value_present);

    parent_exists = created = sets = value_present = 0;
    set_error = ERROR_ACCESS_DENIED;
    CHECK(port.write(&system, &object, &present) == PORT_FAILURE);
    CHECK(!created && !parent_exists && !sets && !value_present);

    parent_exists = 1;
    created = sets = 0;
    CHECK(port.write(&system, &object, &present) == PORT_FAILURE);
    CHECK(!created && parent_exists && sets == 1 && !value_present);
    set_error = 0;
    open_error = ERROR_ACCESS_DENIED;
    CHECK(port.write(&system, &object, &present) == PORT_FAILURE);
    CHECK(!created && parent_exists && sets == 1 && !value_present);
    open_error = 0;
    CHECK(port.write(&system, &object, &present) == PORT_OK);
    CHECK(port.write(&system, &object, &absent) == PORT_OK);
    CHECK(port.write(&system, &object, &absent) == PORT_NO_CHANGE);
    CHECK(!created && parent_exists && sets == 2 && !value_present);
    parent_exists = 0;
    CHECK(port.write(&system, &object, &absent) == PORT_NO_CHANGE);
}

/* What Add/Remove Programs runs is the stored text: REG_SZ and the full path,
 * while the core goes on naming the installed Setup alone. */
static void uninstall_command(void)
{
    struct real_system system = { 0 };
    struct setup_registry_port port;
    struct setup_object object = { OBJ_VALUE,
        "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID",
        "UninstallString" };
    struct setup_snapshot logical, live, other;
    static const struct {
        const char *dir;
        const WCHAR *stored;
    } cases[] = {
        { "C:\\WINNT\\RDCHID", L"C:\\WINNT\\RDCHID\\SETUP.EXE /uninstall" },
        { "C:\\WIN NT\\RDCHID", L"\"C:\\WIN NT\\RDCHID\\SETUP.EXE\" /uninstall" }
    };
    unsigned i;
    real_fill_registry(&system, &port);
    system.os = OS_NT40;
    real_snapshot_clear(&logical);
    logical.presence = STATE_PRESENT;
    logical.type = SETUP_COMMAND;
    logical.length = sizeof("SETUP.EXE /uninstall");
    memcpy(logical.bytes, "SETUP.EXE /uninstall", logical.length);
    arp_key = 1;
    for (i = 0; i < 2; ++i) {
        DWORD bytes = (DWORD)(lstrlenW(cases[i].stored) + 1) * sizeof(WCHAR);
        strcpy(system.install_dir, cases[i].dir);
        arp_size = 0;
        CHECK(port.write(&system, &object, &logical) == PORT_OK);
        CHECK(arp_type == REG_SZ && arp_size == bytes &&
              !memcmp(arp_data, cases[i].stored, bytes));
        CHECK(real_registry_read(&system, &object, &live) == PORT_OK &&
              live.presence == STATE_PRESENT && live.type == SETUP_COMMAND &&
              live.length == logical.length &&
              !memcmp(live.bytes, logical.bytes, logical.length));
        /* Stored as it should be: the repair leaves it. */
        sets = 0;
        real_uninstall_repair(&system);
        CHECK(!sets);
        /* An earlier build's entry is ours, and is stored again. */
        arp_type = SETUP_COMMAND;
        arp_size = logical.length;
        memcpy(arp_data, logical.bytes, logical.length);
        CHECK(real_registry_read(&system, &object, &live) == PORT_OK &&
              live.type == SETUP_COMMAND && live.length == logical.length);
        real_uninstall_repair(&system);
        CHECK(arp_type == REG_SZ && arp_size == bytes &&
              !memcmp(arp_data, cases[i].stored, bytes));
    }
    /* Another program's text is not this command and is not written over. */
    arp_type = REG_SZ;
    arp_size = sizeof(L"C:\\OTHER.EXE /uninstall");
    memcpy(arp_data, L"C:\\OTHER.EXE /uninstall", arp_size);
    sets = 0;
    real_uninstall_repair(&system);
    CHECK(!sets && real_registry_read(&system, &object, &other) == PORT_OK &&
          other.type == REG_SZ);
    arp_key = 0;
    sets = 0;
}

static void registry_key_paths(void)
{
    struct real_system system = { 0 };
    struct setup_registry_port port = { 0 };
    struct setup_step step = { 0 };
    struct setup_affected set;
    struct setup_snapshot tag, readback, obsolete;
    char deep_class[sizeof(keys[2].cls)];
    const struct setup_object shallow = { OBJ_KEY, "Software\\RDC", "" };
    const struct setup_object deep = { OBJ_KEY, "Software\\RDC\\WinHid", "" };
    key_paths = 1;
    keys[0].exists = 1;
    created = sets = 0;
    real_fill_registry(&system, &port);
    step.object.kind = OBJ_VALUE;
    strcpy(step.object.name, deep.name);
    strcpy(step.object.value, "Identity");
    real_encode_dword(&step.intended, 1);
    step.expected.presence = step.inverse.presence = STATE_ABSENT;
    memset(&set, 0, sizeof(set));

    CHECK(system.fact_registry_value(&system, &step, 0, &set) == PORT_OK);
    CHECK(set.count == 2 && !strcmp(set.related[0].object.name, shallow.name) &&
          !strcmp(set.related[1].object.name, deep.name));
    CHECK(set.related[0].track && set.related[0].first_original.presence == STATE_ABSENT);
    CHECK(port.write(&system, &step.object, &step.intended) == PORT_FAILURE && !created);
    CHECK(port.describe_keys && port.remove_key);
    if (!port.describe_keys || !port.remove_key) {
        key_paths = 0;
        return;
    }

    real_snapshot_clear(&tag);
    tag.presence = STATE_PRESENT;
    tag.type = SETUP_KEY_CREATION;
    tag.length = 24;
    tag.bytes[0] = 0x12;
    obsolete = tag;
    obsolete.bytes[0] = 0x34;
    CHECK(port.write(&system, &deep, &tag) == PORT_CONFLICT && !created);
    CHECK(port.write(&system, &shallow, &tag) == PORT_OK && created == 1);
    CHECK(port.describe_keys(&system, &step, 0, &set) == PORT_OK &&
          set.count == 1 && !strcmp(set.related[0].object.name, deep.name));
    CHECK(port.write(&system, &deep, &tag) == PORT_OK && created == 2);
    strcpy(deep_class, keys[2].cls);
    CHECK(port.write(&system, &deep, &obsolete) == PORT_CONFLICT && created == 2);
    CHECK(port.read(&system, &deep, &readback) == PORT_OK &&
          !memcmp(&tag, &readback, sizeof(tag)));
    CHECK(port.write(&system, &step.object, &step.intended) == PORT_OK);
    CHECK(port.write(&system, &step.object, &step.inverse) == PORT_OK);

    SetLastError(NO_ERROR);
    CHECK(port.remove_key(&system, &shallow, &tag) == PORT_CONFLICT && keys[1].exists);
    CHECK(GetLastError() == ERROR_DIR_NOT_EMPTY);
    keys[2].values = 1;
    CHECK(port.remove_key(&system, &deep, &tag) == PORT_CONFLICT && keys[2].values == 1);
    keys[2].values = 0;
    keys[2].children = 1;
    CHECK(port.remove_key(&system, &deep, &tag) == PORT_CONFLICT &&
          !remove_calls && keys[2].children == 1);
    keys[2].children = 0;
    CHECK(port.remove_key(&system, &deep, &obsolete) == PORT_CONFLICT && keys[2].exists);
    /* Another key in its place is not one that stays for what it holds. */
    keys[2].values = 1;
    SetLastError(NO_ERROR);
    CHECK(port.remove_key(&system, &deep, &obsolete) == PORT_CONFLICT);
    CHECK(GetLastError() != ERROR_DIR_NOT_EMPTY);
    keys[2].values = 0;
    CHECK(port.remove_key(&system, &deep, &tag) == PORT_OK && !keys[2].exists);
    CHECK(port.remove_key(&system, &deep, &tag) == PORT_NO_CHANGE);
    keys[1].cls[0] = 0;
    CHECK(port.remove_key(&system, &shallow, &tag) == PORT_CONFLICT && keys[1].exists);
    CHECK(keys[0].exists && keys[1].exists);
    /* The host's own two values go with its entry, another program's do not. */
    {
        static const struct setup_object entry = { OBJ_KEY, SETUP_TOUCH_KEY, "" };
        static const struct { unsigned values, count; int gone; } cases[] = {
            { 3, 2, 1 }, { 1, 1, 1 }, { 7, 3, 0 }, { 4, 1, 0 }
        };
        unsigned i;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            memset(&keys[2], 0, sizeof(keys[2]));
            keys[2].exists = 1;
            strcpy(keys[2].cls, deep_class);
            keys[1].children = 1;
            keys[2].values = cases[i].count;
            host_values = cases[i].values;
            host_entry = 1;
            CHECK(port.remove_key(&system, &entry, &obsolete) == PORT_CONFLICT &&
                  host_values == cases[i].values);
            CHECK(port.remove_key(&system, &entry, &tag) == (cases[i].gone ? PORT_OK : PORT_CONFLICT));
            CHECK(keys[2].exists == !cases[i].gone && (cases[i].gone || host_values == cases[i].values));
            host_entry = 0;
        }
    }
    key_paths = 0;
}

static void fixture_configuration(void)
{
    strcpy(image, "System32\\drivers\\RDCTSER.SYS");
    config_type = SERVICE_KERNEL_DRIVER;
    config_start = SERVICE_DEMAND_START;
    config_error = SERVICE_ERROR_NORMAL;
    strcpy(config_group, "Base");
    strcpy(config_display, "A name");
    memset(config_dependencies, 0, sizeof(config_dependencies));
    memcpy(config_dependencies, FIXTURE_DEPENDENCIES, sizeof(FIXTURE_DEPENDENCIES));
}

/* A change, and the change back, pass only the fields that differ, for every
 * service: the rest are "no change". Where the present configuration cannot
 * be read, every field is written. */
static void changed_fields(void)
{
    static const char *const names[] = { "RDCTSER", "RDCPS2", "Fixture" };
    struct real_system system = { 0 };
    struct setup_services_port port;
    struct setup_object object = { OBJ_SERVICE, "Fixture", "" };
    struct setup_snapshot before, wanted, after;
    struct real_service_data data;
    unsigned i, n;
    scm_handle = (SC_HANDLE)&changes;
    real_fill_services(&system, &port);
    for (n = 0; n < sizeof(names) / sizeof(names[0]); ++n)
        for (i = 0; i < 12; ++i) {
            int expected = 0, back;
            strcpy(object.name, names[n]);
            fixture_configuration();
            CHECK(port.configuration(&system, &object, &before) == PORT_OK);
            if (!real_decode_service(&before, &data)) {
                CHECK(0);
                return;
            }
            if (i == 1 || i == 3 || i == 11) {
                data.image = "System32\\drivers\\RDCTSERB.SYS";
                expected |= CHANGE_PATH;
            }
            if (i == 2 || i == 3) {
                data.start = SERVICE_SYSTEM_START;
                expected |= CHANGE_START;
            }
            if (i == 4 || i == 8) {
                data.group = i == 4 ? "Pointer Port" : "";
                expected |= CHANGE_GROUP;
            }
            if (i == 5 || i == 10) {
                /* The second differs by a soft hyphen alone. */
                data.display = i == 5 ? "Another name" : "A na\255me";
                expected |= CHANGE_DISPLAY;
            }
            if (i == 6) {
                data.error = SERVICE_ERROR_IGNORE;
                expected |= CHANGE_ERROR;
            }
            if (i == 7 || i == 9) {
                data.dependencies = i == 7 ? "+FixtureGroup\0More\0" : "\0";
                expected |= CHANGE_DEPENDENCIES;
            }
            if (i == 11) {
                data.type = SERVICE_FILE_SYSTEM_DRIVER;
                expected |= CHANGE_TYPE;
            }
            CHECK(real_encode_service(&wanted, &data));
            for (back = 0; back < 2; ++back) {
                const struct setup_snapshot *to = back ? &before : &wanted;
                wanted_start = !back && (expected & CHANGE_START) ? SERVICE_SYSTEM_START :
                                                                    SERVICE_DEMAND_START;
                change_form = CHANGE_NONE;
                CHECK(port.configure(&system, &object, to) == PORT_OK && change_form == expected);
                CHECK(port.configuration(&system, &object, &after) == PORT_OK &&
                      after.length == to->length && !memcmp(after.bytes, to->bytes, to->length));
            }
        }
    fixture_configuration();
    CHECK(port.configuration(&system, &object, &before) == PORT_OK);
    wanted_start = SERVICE_DEMAND_START;
    query_error = ERROR_ACCESS_DENIED;
    change_form = CHANGE_NONE;
    CHECK(port.configure(&system, &object, &before) == PORT_OK && change_form == CHANGE_EVERY);
    query_error = 0;
    fixture_configuration();
    config_group[0] = config_display[0] = 0;
    changes = 0;
}

static void service_paths(void)
{
    struct real_system system = { 0 };
    struct setup_services_port port;
    struct setup_object object = { OBJ_SERVICE, "Fixture", "" };
    struct setup_snapshot prefixed, relative;
    struct real_service_data data;
    const char *original = "\\sYsTeMrOoT\\System32\\Drivers\\Fixture.sys";
    const char *shorter = "System32\\Drivers\\Fixture.sys";
    scm_handle = (SC_HANDLE)&changes;
    real_fill_services(&system, &port);

    strcpy(image, original);
    CHECK(port.configuration(&system, &object, &prefixed) == PORT_OK);
    if (real_decode_service(&prefixed, &data)) {
        CHECK(!strcmp(data.image, original));
        CHECK(!memcmp(data.dependencies, "+FixtureGroup\0Other\0",
                      sizeof("+FixtureGroup\0Other\0")));
    } else {
        CHECK(0);
    }
    strcpy(image, shorter);
    CHECK(port.configuration(&system, &object, &relative) == PORT_OK);
    CHECK(prefixed.length != relative.length);
    /* A Tag would be lost if Setup wrote the service back. The driver host,
     * which it only reads, can have one. */
    service_tag = 3;
    CHECK(port.configuration(&system, &object, &relative) == PORT_FAILURE);
    strcpy(object.name, "WDMHOST");
    CHECK(port.configuration(&system, &object, &relative) == PORT_OK &&
          real_decode_service(&relative, &data) && !strcmp(data.image, shorter));
    /* And nothing sends it to a writer. */
    CHECK(port.configure(&system, &object, &relative) == PORT_FAILURE);
    relative.presence = STATE_ABSENT;
    CHECK(port.configure(&system, &object, &relative) == PORT_FAILURE &&
          port.stop(&system, &object, &relative) == PORT_FAILURE && !changes);
    strcpy(object.name, "Fixture");
    service_tag = 0;
    CHECK(port.configuration(&system, &object, &relative) == PORT_OK);
    CHECK(port.configure(&system, &object, &prefixed) == PORT_OK);
    CHECK(changes == 1 && !strcmp(image, original));

    query_error = ERROR_ACCESS_DENIED;
    CHECK(port.configuration(&system, &object, &relative) == PORT_FAILURE);
    query_error = ERROR_SERVICE_CANNOT_ACCEPT_CTRL;
    CHECK(port.configuration(&system, &object, &relative) == PORT_PENDING);
    query_error = ERROR_SERVICE_DOES_NOT_EXIST;
    CHECK(port.configuration(&system, &object, &relative) == PORT_OK &&
          relative.presence == STATE_ABSENT);
    query_error = 0;
    unexpected_probe_success = 1;
    CHECK(port.configuration(&system, &object, &relative) == PORT_FAILURE);
    unexpected_probe_success = 0;
    lossy_image = 1;
    CHECK(port.configuration(&system, &object, &relative) == PORT_FAILURE);
    lossy_image = 0;
    service_error = ERROR_DUPLICATE_SERVICE_NAME;
    CHECK(port.configuration(&system, &object, &relative) == PORT_FAILURE);
    CHECK(port.live(&system, &object, &relative) == PORT_FAILURE);
    service_error = 0;
    change_error = ERROR_DUPLICATE_SERVICE_NAME;
    CHECK(port.configure(&system, &object, &prefixed) == PORT_CONFLICT);
    change_error = ERROR_ACCESS_DENIED;
    CHECK(port.configure(&system, &object, &prefixed) == PORT_FAILURE);
    change_error = 0;

    relative.presence = STATE_PRESENT;
    relative.length = 0;
    CHECK(port.configure(&system, &object, &relative) == PORT_FAILURE);
    object.kind = OBJ_START;
    CHECK(port.configure(&system, &object, &relative) == PORT_FAILURE);
    CHECK(port.stop(&system, &object, &relative) == PORT_FAILURE);
    CHECK(changes == 1);
}

static void legacy_hidi_paths(void)
{
    struct real_system system = { 0 };
    struct setup_registry_port port;
    struct setup_step step;
    struct setup_affected set;
    struct setup_object key = { OBJ_KEY, SETUP_HIDI_KEY, "" };
    struct setup_object foreign = { OBJ_VALUE, SETUP_HIDI_KEY, "Foreign" };
    struct setup_object neighbor = { OBJ_VALUE, "Services\\plati2c", "Start" };
    struct setup_snapshot tag = { STATE_PRESENT, SETUP_KEY_CREATION, 24, { 1 } };
    struct setup_snapshot observed;
    memset(&step, 0, sizeof(step));
    memset(&set, 0, sizeof(set));
    memset(keys, 0, sizeof(keys));
    keys[0].exists = key_paths = hidi_paths = 1;
    system.family = SETUP_NT34;
    system.os = OS_NT40;
    step.object = key;
    step.object.kind = OBJ_VALUE;
    strcpy(step.object.value, "Start");
    step.intended.presence = STATE_PRESENT;
    step.intended.type = SETUP_DWORD;
    step.intended.length = 4;
    step.intended.bytes[0] = 4;
    step.expected.presence = step.inverse.presence = STATE_ABSENT;
    real_fill_registry(&system, &port);
    CHECK(port.describe_keys(&system, &step, 0, &set) == PORT_CONFLICT);
    system.legacy_hidi_exact = 1;
    CHECK(port.describe_keys(&system, &step, 0, &set) == PORT_OK && set.count == 1 &&
          !strcmp(key.name, set.related[0].object.name));
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.expected) == PORT_FAILURE);
    CHECK(port.write(&system, &key, &tag) == PORT_OK && keys[1].exists);
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.expected) == PORT_CONFLICT && !keys[1].values);
    system.hidi_root_tag = tag;
    CHECK(port.read(&system, &key, &observed) == PORT_OK && observed.bytes[0] == tag.bytes[0]);
    replace_on_write_open = 1;
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.expected) == PORT_CONFLICT && !replacement.values);
    CHECK(replacement_open && !replace_on_write_open);
    replacement_open = 0;
    appear_on_write_open = 1;
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.expected) == PORT_CONFLICT &&
          !appear_on_write_open && keys[1].values == 1 && keys[1].start == 4 && !keys[1].type);
    keys[1].values = 0;
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.expected) == PORT_OK && keys[1].values == 1);
    retype_on_write_open = 1;
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.intended) == PORT_CONFLICT &&
          !retype_on_write_open && keys[1].type == REG_BINARY);
    keys[1].type = REG_DWORD;
    vanish_on_write_open = 1;
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.intended) == PORT_CONFLICT &&
          !vanish_on_write_open && !keys[1].values);
    keys[1].values = 1;
    step.expected = step.intended;
    step.intended.bytes[0] = 1;
    drift_on_write_open = 1;
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.expected) == PORT_CONFLICT && keys[1].start == 23);
    keys[1].start = 4;
    CHECK(port.read(&system, &key, &observed) == PORT_OK && observed.bytes[0] == tag.bytes[0]);
    replace_on_write_open = 1;
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.expected) == PORT_CONFLICT && replacement.start == 4);
    CHECK(replacement_open && !replace_on_write_open);
    replacement_open = 0;
    CHECK(port.write_checked(&system, &step.object, &step.intended, &step.expected) == PORT_OK && keys[1].values == 1);
    CHECK(port.write(&system, &foreign, &step.intended) == PORT_FAILURE);
    CHECK(port.write(&system, &neighbor, &step.intended) == PORT_FAILURE);
    CHECK(port.remove_key(&system, &key, &tag) == PORT_CONFLICT && keys[1].exists);
    step.expected = step.intended;
    CHECK(port.read(&system, &key, &observed) == PORT_OK && observed.bytes[0] == tag.bytes[0]);
    replace_on_write_open = 1;
    CHECK(port.write_checked(&system, &step.object, &step.inverse, &step.expected) == PORT_CONFLICT && replacement.values == 1);
    CHECK(replacement_open && !replace_on_write_open);
    replacement_open = 0;
    drift_on_write_open = 1;
    CHECK(port.write_checked(&system, &step.object, &step.inverse, &step.expected) == PORT_CONFLICT && keys[1].start == 23);
    keys[1].values = 1;
    keys[1].start = 1;
    CHECK(port.write_checked(&system, &step.object, &step.inverse, &step.expected) == PORT_OK && !keys[1].values);
    {
        int before = remove_calls;
        add_on_remove = 1;
        CHECK(port.remove_key(&system, &key, &tag) == PORT_CONFLICT &&
              keys[1].exists && remove_calls == before);
        add_on_remove = 0;
    }
    CHECK(keys[0].exists);
    hidi_paths = key_paths = 0;
}

static void host_entries(void)
{
    static const struct { const char *path; int foreign; } paths[] = {
        { "SYSTEM\\CurrentControlSet\\Services\\WDMHOST", 1 },
        { "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers", 1 },
        { "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\OTHER", 1 },
        { "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCUPAD2", 1 },
        { "SYSTEM\\CurrentControlSet\\Services\\wdmhost\\drivers\\rdcupad", 0 },
        { "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCUPAD\\Parameters", 0 },
        { "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCTOUCH", 0 },
        { "SYSTEM\\CurrentControlSet\\Services\\WDMHOSTS", 0 }
    };
    unsigned i;
    for (i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i)
        CHECK(foreign_host(paths[i].path) == paths[i].foreign);
}

/* The keys a first hosted driver needs, on a host without a list of drivers
 * and on a PC whose host HOSTCTL has yet to register. */
/* The product sets no backup provider: a driver's own subkey reads as
 * present, and Setup does not remove it. */
static void subtree_without_backups(void)
{
    struct real_system system = { 0 };
    struct setup_object key = { OBJ_SUBTREE, "Services\\RDCSMB\\Parameters\\Calibration", "" };
    struct setup_snapshot seen, gone;
    struct setup_registry_port port;
    int opens;
    memset(&gone, 0, sizeof(gone));
    gone.presence = STATE_ABSENT;
    real_fill_registry(&system, &port);
    list_key = 1;
    CHECK(real_registry_read(&system, &key, &seen) == PORT_OK && seen.presence == STATE_PRESENT &&
          !seen.type && !seen.length);
    opens = list_opens;
    CHECK(port.write(&system, &key, &gone) == PORT_FAILURE && list_opens == opens);
    lost_from = "SYSTEM\\CurrentControlSet\\Services\\RDCSMB";
    CHECK(real_registry_read(&system, &key, &seen) == PORT_OK && seen.presence == STATE_ABSENT);
    lost_from = NULL;
    list_key = 0;
}

static void host_key_effects(void)
{
    static struct setup_affected set;
    struct real_system system = { 0 };
    struct setup_step step;
    memset(&step, 0, sizeof(step));
    step.action = STEP_WRITE;
    step.object.kind = OBJ_VALUE;
    strcpy(step.object.name, SETUP_PAD_KEY);
    strcpy(step.object.value, "Start");
    step.intended.presence = STATE_PRESENT;
    system.family = SETUP_NT34;
    list_key = 1;
    lost_from = "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers";
    CHECK(value_effects(&system, &step, 0, &set) == PORT_OK && set.count == 2 &&
          !lstrcmpiA(set.related[0].object.name, SETUP_TOUCH_HOST "\\Drivers") &&
          !lstrcmpiA(set.related[1].object.name, SETUP_PAD_KEY));
    lost_from = "SYSTEM\\CurrentControlSet\\Services\\WDMHOST";
    CHECK(value_effects(&system, &step, 0, &set) == PORT_CONFLICT);
    system.fact_staged_service = "WDMHOST";
    CHECK(value_effects(&system, &step, 0, &set) == PORT_OK && set.count == 2);
    strcpy(step.object.name, SETUP_TOUCH_HOST "\\Drivers\\OTHER");
    CHECK(value_effects(&system, &step, 0, &set) == PORT_CONFLICT);
    lost_from = NULL;
    list_key = 0;
}

static void long_lists(void)
{
    struct real_system system = { 0 };
    struct setup_registry_port port;
    struct setup_object object = { OBJ_VALUE, SETUP_PAD_KEY, "HardwareIds" };
    struct setup_snapshot wanted, live;
    const struct setup_hosted *pad = setup_hosted_of(CMP_PAD);
    DWORD whole;
    unsigned i;
    system.family = SETUP_NT34;
    real_fill_registry(&system, &port);
    real_snapshot_clear(&wanted);
    wanted.presence = STATE_PRESENT;
    wanted.type = SETUP_ID_LIST;
    wanted.length = 32;
    memcpy(wanted.bytes, pad->digest, 32);
    list_key = 1;
    sets = 0;
    CHECK(port.read(&system, &object, &live) == PORT_OK && live.presence == STATE_ABSENT);
    CHECK(port.write(&system, &object, &wanted) == PORT_OK && sets == 1);
    whole = list_size;
    CHECK(whole > SETUP_DATA * sizeof(WCHAR) && list_type == REG_MULTI_SZ);
    for (i = 0; i < whole / 2; ++i)
        if (list_data[i * 2] != (BYTE)pad->list[i] || list_data[i * 2 + 1])
            break;
    CHECK(i == whole / 2 && !pad->list[i - 1] && !pad->list[i - 2]);
    CHECK(port.read(&system, &object, &live) == PORT_OK && live.type == SETUP_ID_LIST &&
          live.length == 32 && !memcmp(live.bytes, wanted.bytes, 32));
    list_type = REG_BINARY;
    CHECK(port.read(&system, &object, &live) == PORT_OK && memcmp(live.bytes, wanted.bytes, 32));
    list_type = REG_MULTI_SZ;
    list_data[0] ^= 1;
    CHECK(port.read(&system, &object, &live) == PORT_OK && memcmp(live.bytes, wanted.bytes, 32));
    /* A list Setup does not hold cannot be written. */
    sets = 0;
    CHECK(port.write(&system, &object, &live) == PORT_FAILURE && !sets);
    /* Nor under another value or key. */
    strcpy(object.value, "Other");
    CHECK(port.write(&system, &object, &wanted) == PORT_FAILURE && !sets);
    list_key = 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "legacy-hidi"))
        legacy_hidi_paths();
    else {
        registry_values();
        uninstall_command();
        registry_key_paths();
        legacy_hidi_paths();
        changed_fields();
        service_paths();
        host_entries();
        host_key_effects();
        subtree_without_backups();
        long_lists();
    }
    printf("Registry and SCM checks: %d failures\n", failures);
    return failures != 0;
}
