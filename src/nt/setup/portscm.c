/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "setupreal.h"
#include "realenc.h"

static int service_name(const struct setup_object *object)
{
    unsigned i, n = real_text_length(object->name, SETUP_NAME);
    if (real_text_length(object->value, sizeof(object->value)) == sizeof(object->value))
        return 0;
    if (!n || n == SETUP_NAME)
        return 0;
    if (object->kind == OBJ_START) {
        if (lstrcmpA(object->value, "") && lstrcmpA(object->value, "Start"))
            return 0;
    } else if (object->kind != OBJ_SERVICE || object->value[0]) {
        return 0;
    }
    for (i = 0; i < n; ++i)
        if (object->name[i] == '\\' || object->name[i] == '/')
            return 0;
    return 1;
}

static enum setup_status scm_error(DWORD error)
{
    switch (error) {
    case ERROR_SERVICE_DOES_NOT_EXIST:
        return PORT_NO_CHANGE;
    case ERROR_SERVICE_MARKED_FOR_DELETE:
    case ERROR_SERVICE_CANNOT_ACCEPT_CTRL:
        return PORT_PENDING;
    }
    return PORT_FAILURE;
}

static enum setup_status scm_open(const struct setup_object *object, DWORD manager_access,
                                 DWORD service_access, SC_HANDLE *manager, SC_HANDLE *service)
{
    if (!service_name(object))
        return PORT_FAILURE;
    *manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT | manager_access);
    if (!*manager)
        return PORT_FAILURE;
    *service = OpenServiceA(*manager, object->name, service_access);
    if (!*service)
        return scm_error(GetLastError());
    return PORT_OK;
}

static void close_handles(SC_HANDLE manager, SC_HANDLE service)
{
    if (service)
        CloseServiceHandle(service);
    if (manager)
        CloseServiceHandle(manager);
}

static int driver_type(DWORD type)
{
    return type == SERVICE_KERNEL_DRIVER || type == SERVICE_FILE_SYSTEM_DRIVER;
}

/* Keep the SCM spelling and reject strings the core cannot round-trip. */
static int capture_text(const WCHAR *text, int multi, char *bytes)
{
    WCHAR check[SETUP_DATA];
    BOOL substituted = FALSE;
    int count = 0, n, i;
    if (!text || !*text) {
        bytes[0] = 0;
        bytes[1] = 0;
        return 1;
    }
    do {
        while (count < SETUP_DATA && text[count])
            ++count;
        if (++count >= SETUP_DATA)
            return 0;
    } while (multi && text[count]);
    if (multi)
        ++count;
    n = WideCharToMultiByte(CP_ACP, 0, text, count, bytes, SETUP_DATA,
                            NULL, &substituted);
    if (!n || substituted ||
        MultiByteToWideChar(CP_ACP, 0, bytes, n, check, SETUP_DATA) != count)
        return 0;
    for (i = 0; i < count; ++i)
        if (check[i] != text[i])
            return 0;
    return 1;
}

static int capture_service(struct setup_snapshot *snapshot, const QUERY_SERVICE_CONFIGW *config, int tagged)
{
    struct real_service_data data;
    char display[SETUP_DATA], group[SETUP_DATA], image[SETUP_DATA], dependencies[SETUP_DATA];
    if (!driver_type(config->dwServiceType) || (config->dwTagId && !tagged) ||
        (config->lpServiceStartName && *config->lpServiceStartName) ||
        !capture_text(config->lpDisplayName, 0, display) ||
        !capture_text(config->lpLoadOrderGroup, 0, group) ||
        !capture_text(config->lpBinaryPathName, 0, image) ||
        !capture_text(config->lpDependencies, 1, dependencies) || !*image)
        return 0;
    data.start = config->dwStartType;
    data.type = config->dwServiceType;
    data.error = config->dwErrorControl;
    data.display = display;
    data.group = group;
    data.image = image;
    data.dependencies = dependencies;
    return real_encode_service(snapshot, &data);
}

/* The open service's configuration as the core encodes it. */
static enum setup_status service_snapshot(SC_HANDLE service, struct setup_snapshot *snapshot)
{
    HANDLE heap;
    QUERY_SERVICE_CONFIGW *config;
    DWORD size = 0, error;
    enum setup_status status = PORT_FAILURE;
    real_snapshot_clear(snapshot);
    if (QueryServiceConfigW(service, NULL, 0, &size))
        return PORT_FAILURE;
    error = GetLastError();
    if (error != ERROR_INSUFFICIENT_BUFFER || size < sizeof(*config))
        return scm_error(error);
    heap = GetProcessHeap();
    config = HeapAlloc(heap, 0, size);
    if (!config)
        return PORT_FAILURE;
    if (!QueryServiceConfigW(service, config, size, &size))
        status = scm_error(GetLastError());
    else if (capture_service(snapshot, config, 0))
        status = PORT_OK;
    HeapFree(heap, 0, config);
    return status;
}

static int same_text_field(const char *a, const char *b)
{
    return !lstrcmpA(a, b);
}

static int same_dependencies(const char *a, const char *b)
{
    for (;;) {
        if (lstrcmpA(a, b))
            return 0;
        if (!*a)
            return 1;
        a += lstrlenA(a) + 1;
        b += lstrlenA(b) + 1;
    }
}

#ifndef SETUP_INF_ENGINE
/* Byte for byte, as a write is verified: lstrcmpA collates, and takes some
 * different texts as equal. A list ends with an empty text. */
static int same_bytes(const char *a, const char *b, int list)
{
    int start = 1;
    for (;; ++a, ++b) {
        if (*a != *b)
            return 0;
        if (!*a && (!list || start))
            return 1;
        start = !*a;
    }
}
#endif

static enum setup_status configuration(void *ctx, const struct setup_object *object,
                                       struct setup_snapshot *snapshot)
{
    SC_HANDLE manager = NULL, service = NULL;
    HANDLE heap;
    QUERY_SERVICE_CONFIGW *config;
    DWORD size = 0, error;
    enum setup_status status;
    (void)ctx;
    real_snapshot_clear(snapshot);
    status = scm_open(object, 0, SERVICE_QUERY_CONFIG, &manager, &service);
    if (status == PORT_OK) {
        status = PORT_FAILURE;
        if (!QueryServiceConfigW(service, NULL, 0, &size)) {
            error = GetLastError();
            if (error == ERROR_INSUFFICIENT_BUFFER && size >= sizeof(*config)) {
                heap = GetProcessHeap();
                config = HeapAlloc(heap, 0, size);
                if (config) {
                    if (!QueryServiceConfigW(service, config, size, &size)) {
                        status = scm_error(GetLastError());
                    } else if (object->kind == OBJ_START && config->dwStartType <= SERVICE_DISABLED) {
                        real_encode_dword(snapshot, config->dwStartType);
                        status = PORT_OK;
                    } else if (object->kind == OBJ_SERVICE &&
                               capture_service(snapshot, config, !lstrcmpiA(object->name, "WDMHOST"))) {
                        /* The driver host can have a Tag (read on NT 4.0). Setup
                         * reads that service and never writes it. */
                        status = PORT_OK;
                    }
                    HeapFree(heap, 0, config);
                }
            } else {
                status = scm_error(error);
            }
        }
    }
    if (status == PORT_NO_CHANGE) {
        snapshot->presence = STATE_ABSENT;
        status = PORT_OK;
    }
    close_handles(manager, service);
    return status;
}

static enum setup_status live(void *ctx, const struct setup_object *object,
                              struct setup_snapshot *snapshot)
{
    SC_HANDLE manager = NULL, service = NULL;
    SERVICE_STATUS current;
    enum setup_status status;
    (void)ctx;
    real_snapshot_clear(snapshot);
    status = scm_open(object, 0, SERVICE_QUERY_STATUS, &manager, &service);
    if (status == PORT_OK) {
        if (QueryServiceStatus(service, &current))
            real_encode_dword(snapshot, current.dwCurrentState);
        else
            status = scm_error(GetLastError());
    }
    if (status == PORT_NO_CHANGE) {
        snapshot->presence = STATE_ABSENT;
        status = PORT_OK;
    }
    close_handles(manager, service);
    return status;
}

static int service_key(const struct setup_object *object, struct setup_object *key)
{
    static const struct setup_object base = { OBJ_SUBTREE, "Services\\", "" };
    if (!service_name(object) ||
        real_text_length(object->name, SETUP_NAME) >= SETUP_NAME - (sizeof("Services\\") - 1))
        return 0;
    *key = base;
    lstrcatA(key->name, object->name);
    return 1;
}

static enum setup_status flush_hive(void *ctx, const struct setup_object *object)
{
    struct setup_object key;
    return service_key(object, &key) ? real_registry_flush(ctx, &key) : PORT_FAILURE;
}

static enum setup_status scm_config_error(DWORD error)
{
    if (error == ERROR_SERVICE_EXISTS || error == ERROR_DUPLICATE_SERVICE_NAME)
        return PORT_CONFLICT;
    return scm_error(error);
}

/* The driver host belongs to rdc-winwdm: only its own HOSTCTL changes it, and
 * a Tag it has would be lost here. */
static int host_service(const struct setup_object *object)
{
    return !lstrcmpiA(object->name, "WDMHOST");
}

static enum setup_status configure(void *ctx, const struct setup_object *object,
                                   const struct setup_snapshot *snapshot)
{
    SC_HANDLE manager = NULL, service = NULL;
    struct real_service_data data;
    struct setup_snapshot after;
    enum setup_status status;
    DWORD access, manager_access = 0;
    int deleting = snapshot->presence == STATE_ABSENT;
    if (!service_name(object) || host_service(object))
        return PORT_FAILURE;
    if (object->kind == OBJ_START) {
        if (snapshot->presence != STATE_PRESENT || snapshot->type != SETUP_DWORD ||
            snapshot->length != 4 || snapshot->bytes[0] > SERVICE_DISABLED ||
            snapshot->bytes[1] || snapshot->bytes[2] || snapshot->bytes[3])
            return PORT_FAILURE;
        data.start = snapshot->bytes[0];
        access = SERVICE_CHANGE_CONFIG;
    } else if (deleting) {
        access = DELETE;
    } else {
        if (!real_decode_service(snapshot, &data) || !driver_type(data.type) || !*data.image)
            return PORT_FAILURE;
        access = SERVICE_CHANGE_CONFIG | SERVICE_QUERY_CONFIG;
        manager_access = SC_MANAGER_CREATE_SERVICE;
    }

    status = scm_open(object, manager_access, access, &manager, &service);
    if (status == PORT_OK) {
        if (deleting) {
            if (!DeleteService(service))
                status = scm_error(GetLastError());
        } else if (object->kind == OBJ_START) {
            if (!ChangeServiceConfigA(service, SERVICE_NO_CHANGE, data.start, SERVICE_NO_CHANGE,
                                      NULL, NULL, NULL, NULL, NULL, NULL, NULL))
                status = scm_error(GetLastError());
        } else {
#ifdef SETUP_INF_ENGINE
            struct setup_snapshot now;
            struct real_service_data old;
            int path_only = 0, start_only = 0;
            /* Record 0011 section 7.6.9: for RDCTSER a change of only the
             * image path is the generation selector, written as that one SCM
             * field; a change of only Start writes only Start. */
            if (!lstrcmpiA(object->name, "RDCTSER") &&
                service_snapshot(service, &now) == PORT_OK && real_decode_service(&now, &old) &&
                old.type == data.type && old.error == data.error &&
                same_text_field(old.display, data.display) &&
                same_text_field(old.group, data.group) &&
                same_dependencies(old.dependencies, data.dependencies)) {
                path_only = old.start == data.start && !same_text_field(old.image, data.image);
                start_only = old.start != data.start && same_text_field(old.image, data.image);
            }
            if (path_only ?
                !ChangeServiceConfigA(service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
                                      SERVICE_NO_CHANGE, data.image, NULL, NULL, NULL,
                                      NULL, NULL, NULL) :
                start_only ?
                !ChangeServiceConfigA(service, SERVICE_NO_CHANGE, data.start, SERVICE_NO_CHANGE,
                                      NULL, NULL, NULL, NULL, NULL, NULL, NULL) :
                !ChangeServiceConfigA(service, data.type, data.start, data.error,
                                      data.image, data.group, NULL, data.dependencies,
                                      NULL, NULL, data.display))
                status = scm_config_error(GetLastError());
#else
            struct setup_snapshot now;
            struct real_service_data old;
            int known;
            /* Only what differs from the present configuration is passed:
             * repeating the unchanged values has stopped the service manager
             * of Windows NT 3.1. Where that cannot be read, all is written,
             * so that an undo is not held. */
            known = service_snapshot(service, &now) == PORT_OK &&
                    real_decode_service(&now, &old);
            if (!ChangeServiceConfigA(service,
                    known && old.type == data.type ? SERVICE_NO_CHANGE : data.type,
                    known && old.start == data.start ? SERVICE_NO_CHANGE : data.start,
                    known && old.error == data.error ? SERVICE_NO_CHANGE : data.error,
                    known && same_bytes(old.image, data.image, 0) ? NULL : data.image,
                    known && same_bytes(old.group, data.group, 0) ? NULL : data.group, NULL,
                    known && same_bytes(old.dependencies, data.dependencies, 1) ? NULL :
                        data.dependencies,
                    NULL, NULL,
                    known && same_bytes(old.display, data.display, 0) ? NULL : data.display))
                status = scm_config_error(GetLastError());
#endif
        }
    } else if (status == PORT_NO_CHANGE && manager_access) {
        service = CreateServiceA(manager, object->name, data.display, SERVICE_QUERY_CONFIG,
                                 data.type, data.start, data.error, data.image, data.group,
                                 NULL, data.dependencies, NULL, NULL);
        status = service ? PORT_OK : scm_config_error(GetLastError());
    } else if (status == PORT_NO_CHANGE && !deleting) {
        status = PORT_CONFLICT;
    }
    close_handles(manager, service);

    if (deleting && status == PORT_OK) {
        /* Our own handle must be closed before testing for a held deletion. */
        if (flush_hive(ctx, object) != PORT_OK)
            return PORT_FAILURE;
        status = live(ctx, object, &after);
        if (status != PORT_OK)
            return status;
        if (after.presence != STATE_ABSENT)
            return PORT_PENDING;
        status = configuration(ctx, object, &after);
        if (status == PORT_OK && after.presence != STATE_ABSENT)
            return PORT_PENDING;
    }
    return status;
}

static enum setup_status stop(void *ctx, const struct setup_object *object,
                              const struct setup_snapshot *snapshot)
{
    SC_HANDLE manager = NULL, service = NULL;
    SERVICE_STATUS current;
    enum setup_status status;
    (void)ctx;
    if (host_service(object))
        return PORT_FAILURE;
    if (snapshot->presence != STATE_ABSENT &&
        (snapshot->presence != STATE_PRESENT || snapshot->type != SETUP_DWORD ||
         snapshot->length != 4 || snapshot->bytes[0] != SERVICE_STOPPED ||
         snapshot->bytes[1] || snapshot->bytes[2] || snapshot->bytes[3]))
        return PORT_FAILURE;
    status = scm_open(object, 0, SERVICE_STOP | SERVICE_QUERY_STATUS, &manager, &service);
    if (status == PORT_OK) {
        if (!QueryServiceStatus(service, &current)) {
            status = scm_error(GetLastError());
        } else if (current.dwCurrentState == SERVICE_STOPPED) {
            status = PORT_NO_CHANGE;
        } else if (current.dwCurrentState == SERVICE_STOP_PENDING) {
            status = PORT_PENDING;
        } else if (!ControlService(service, SERVICE_CONTROL_STOP, &current)) {
            DWORD error = GetLastError();
            status = error == ERROR_SERVICE_NOT_ACTIVE ? PORT_NO_CHANGE : scm_error(error);
        } else {
            status = current.dwCurrentState == SERVICE_STOPPED ? PORT_OK : PORT_PENDING;
        }
    }
    close_handles(manager, service);
    return status;
}

static enum setup_status affected(void *ctx, const struct setup_object *object,
                                  unsigned index, struct setup_entry *entry)
{
    static const struct setup_entry empty = { 0 };
    if (!service_name(object))
        return PORT_FAILURE;
    /* Start owns the one field it changes in the service entry. The SCM
     * values of Setup's own drivers are read back whole, and their Parameters
     * and Diagnostics are tracked objects of their own. */
    if (object->kind == OBJ_START || index >= 3 || !lstrcmpiA(object->name, "RDCPS2") ||
        !lstrcmpiA(object->name, "RDCSMB") || !lstrcmpiA(object->name, "RDCHIDI") ||
        !lstrcmpiA(object->name, "RDCTSER") || !lstrcmpiA(object->name, SETUP_BUS_NAME))
        return PORT_NO_CHANGE;
    *entry = empty;
    if (!service_key(object, &entry->object))
        return PORT_FAILURE;
    if (index) {
        entry->object.kind = OBJ_VALUE;
        lstrcpyA(entry->object.value, index == 1 ? "DependOnService" : "Group");
    }
    return real_registry_read(ctx, &entry->object, &entry->live);
}

void real_fill_services(struct real_system *system, struct setup_services_port *port)
{
    (void)system;
    port->configuration = configuration;
    port->live = live;
    port->configure = configure;
    port->stop = stop;
    port->affected = affected;
    port->flush_hive = flush_hive;
}
