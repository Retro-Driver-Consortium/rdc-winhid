/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#ifdef _WIN64
#include "toolhelp64.h"
#else
#include <tlhelp32.h>
#endif
#include "setupreal.h"
#include "restartlogic.h"
#include "setupui.h"
#include "../../include/rdchctl.h"
#include "../../include/rdchdiag.h"
#include "../../include/rdchmonstop.h"

#define AGENT_NAME "RDCHMON.EXE"
#define AGENT_FILE "RDCHID\\RDCHMON.EXE"
#define AGENT_WINDOW "RdcHidMon"
/* The program's own close window and its release allowance come first. */
#define AGENT_GRACE_MS (RDCHMON_CLOSE_MS + RDCHMON_RELEASE_MS)
#define AGENT_EXIT_MS 5000UL
#define CONFIRM_CLASS "RdcSetupInput"
#define CONFIRM_MS 30000UL

static int terminated(const char *name, unsigned limit)
{
    while (limit--)
        if (!*name++)
            return 1;
    return 0;
}

static void clear_restart(void *data, unsigned size)
{
    unsigned char *byte = data;
    while (size--)
        *byte++ = 0;
}

static enum setup_status service_state(SC_HANDLE manager, const char *name,
                                       int running)
{
    SERVICE_STATUS status;
    DWORD error;
    SC_HANDLE service = OpenServiceA(manager, name, SERVICE_QUERY_STATUS);
    if (!service) {
        error = GetLastError();
        if (error == ERROR_SERVICE_DOES_NOT_EXIST)
            return running ? PORT_CONFLICT : PORT_OK;
        return PORT_FAILURE;
    }
    if (!QueryServiceStatus(service, &status)) {
        CloseServiceHandle(service);
        return PORT_FAILURE;
    }
    CloseServiceHandle(service);
    if (status.dwCurrentState == SERVICE_RUNNING)
        return running ? PORT_OK : PORT_CONFLICT;
    if (status.dwCurrentState == SERVICE_STOPPED)
        return running ? PORT_CONFLICT : PORT_OK;
    return PORT_PENDING;
}

static enum setup_status legacy_platform_released(SC_HANDLE manager)
{
    union {
        QUERY_SERVICE_CONFIGW config;
        BYTE buffer[1024];
    } query;
    SERVICE_STATUS live;
    SC_HANDLE service = OpenServiceA(manager, "plathidi", SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);
    HKEY key;
    DWORD needed, type, start, size = sizeof(start);
    LONG error;
    int absent = !service;

    if (absent) {
        if (GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST)
            return PORT_FAILURE;
    } else {
        BOOL read = QueryServiceConfigW(service, &query.config, sizeof(query), &needed) &&
                    QueryServiceStatus(service, &live);
        CloseServiceHandle(service);
        if (!read)
            return PORT_FAILURE;
        if (query.config.dwStartType != SERVICE_DISABLED || live.dwCurrentState == SERVICE_RUNNING)
            return PORT_CONFLICT;
        if (live.dwCurrentState != SERVICE_STOPPED)
            return PORT_PENDING;
    }
    error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Services\\plathidi",
                          0, KEY_QUERY_VALUE, &key);
    if (error == ERROR_SUCCESS) {
        error = RegQueryValueExA(key, "Start", NULL, &type, (BYTE *)&start, &size);
        RegCloseKey(key);
    }
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        return absent ? PORT_OK : PORT_CONFLICT;
    if (error == ERROR_MORE_DATA)
        return PORT_CONFLICT;
    if (error != ERROR_SUCCESS)
        return PORT_FAILURE;
    return !absent && type == REG_DWORD && size == sizeof(start) && start == SERVICE_DISABLED ?
           PORT_OK : PORT_CONFLICT;
}

static enum setup_status legacy_i2c_config(SC_HANDLE manager)
{
    union {
        QUERY_SERVICE_CONFIGW config;
        BYTE buffer[1024];
    } query;
    QUERY_SERVICE_CONFIGW *cfg = &query.config;
    SC_HANDLE service;
    enum setup_status result = PORT_FAILURE;
    DWORD needed;

    service = OpenServiceA(manager, "RDCHIDI", SERVICE_QUERY_CONFIG);
    if (!service)
        return PORT_FAILURE;
    if (QueryServiceConfigW(service, cfg, sizeof(query), &needed)) {
        const WCHAR *dep = cfg->lpDependencies;
        result = PORT_CONFLICT;
        if (cfg->dwServiceType == SERVICE_KERNEL_DRIVER &&
            cfg->dwStartType == SERVICE_SYSTEM_START &&
            cfg->dwErrorControl == SERVICE_ERROR_NORMAL &&
            !cfg->dwTagId &&
            cfg->lpLoadOrderGroup && !lstrcmpiW(cfg->lpLoadOrderGroup, L"Pointer Port") &&
            cfg->lpBinaryPathName &&
            (!lstrcmpiW(cfg->lpBinaryPathName, L"System32\\Drivers\\RDCHIDI.SYS") ||
             !lstrcmpiW(cfg->lpBinaryPathName, L"\\SystemRoot\\System32\\Drivers\\RDCHIDI.SYS")) &&
            (!dep || !*dep))
            result = PORT_OK;
    }
    CloseServiceHandle(service);
    return result;
}

/* With ports, the answer must carry the fourth dword of RDCPS2. */
static enum setup_status control_device(const char *link, const char *device,
                                        DWORD driver, DWORD capability, DWORD *ports)
{
    char target[SETUP_ROOT], path[SETUP_ROOT];
    DWORD reply[4], length, error;
    DWORD wanted = ports ? sizeof(reply) : 3 * sizeof(reply[0]);
    HANDLE handle;
    BOOL read;

    if (!QueryDosDeviceA(link, target, sizeof(target))) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND)
            return PORT_PENDING;
        return PORT_FAILURE;
    }
    if (lstrcmpiA(target, device))
        return PORT_CONFLICT;
    lstrcpyA(path, "\\\\.\\");
    lstrcatA(path, link);
    handle = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_DEVICE_NOT_CONNECTED ?
               PORT_PENDING : PORT_FAILURE;
    }
    read = DeviceIoControl(handle, RDCHCTL_GET_VERSION, NULL, 0, reply,
                           wanted, &length, NULL);
    CloseHandle(handle);
    if (!read || length != wanted || !(reply[1] & RDCHCAP_VALID))
        return PORT_FAILURE;
    if (ports)
        *ports = reply[3];
    return reply[2] == driver && (reply[1] & capability) ? PORT_OK : PORT_CONFLICT;
}

typedef HDEVINFO (WINAPI *create_set_fn)(const GUID *, HWND);
typedef BOOL (WINAPI *open_device_fn)(HDEVINFO, PCSTR, HWND, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *device_property_fn)(HDEVINFO, PSP_DEVINFO_DATA, DWORD,
                                         PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL (WINAPI *destroy_set_fn)(HDEVINFO);
typedef DWORD (WINAPI *devnode_status_fn)(PULONG, PULONG, DWORD, ULONG);

/* cfg.h: an enumerated binding is live only when its devnode is started. */
#define RDC_DN_STARTED 0x00000008UL
#define RDC_DN_HAS_PROBLEM 0x00000400UL

static enum setup_status function_owner(const struct setup_object *function,
                                        const char *rdc, const char *platform,
                                        const char *wanted)
{
    create_set_fn create_set;
    open_device_fn open_device;
    device_property_fn property;
    destroy_set_fn destroy_set;
    devnode_status_fn status;
    HDEVINFO set;
    SP_DEVINFO_DATA data;
    ULONG flags, problem;
    DWORD type, length;
    char service[SETUP_NAME];
    enum setup_status result = PORT_FAILURE;

    /* SetupAPI's PnP route starts on Windows 2000. */
    create_set = (create_set_fn)real_resolve("SETUPAPI.DLL", "SetupDiCreateDeviceInfoList", OS_OTHER);
    open_device = (open_device_fn)real_resolve("SETUPAPI.DLL", "SetupDiOpenDeviceInfoA", OS_OTHER);
    property = (device_property_fn)real_resolve("SETUPAPI.DLL",
                                                "SetupDiGetDeviceRegistryPropertyA", OS_OTHER);
    destroy_set = (destroy_set_fn)real_resolve("SETUPAPI.DLL",
                                              "SetupDiDestroyDeviceInfoList", OS_OTHER);
    status = (devnode_status_fn)real_resolve("CFGMGR32.DLL", "CM_Get_DevNode_Status", OS_OTHER);
    if (!create_set || !open_device || !property || !destroy_set || !status)
        return PORT_PENDING;
    set = create_set(NULL, NULL);
    if (set == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    clear_restart(&data, sizeof(data));
    data.cbSize = sizeof(data);
    if (!open_device(set, function->name, NULL, 0, &data) ||
        status(&flags, &problem, data.DevInst, 0) != 0) {
        result = PORT_PENDING;
    } else if (!(flags & RDC_DN_STARTED)) {
        result = wanted ? PORT_PENDING : PORT_OK;
    } else if (flags & RDC_DN_HAS_PROBLEM) {
        result = PORT_PENDING;
    } else if (property(set, &data, SPDRP_SERVICE, &type, (BYTE *)service,
                        sizeof(service), &length) &&
               type == REG_SZ && length && length <= sizeof(service) &&
               service[length - 1] == '\0') {
        if (wanted)
            result = lstrcmpiA(service, wanted) ? PORT_CONFLICT : PORT_OK;
        else
            result = !lstrcmpiA(service, rdc) || !lstrcmpiA(service, platform) ?
                     PORT_CONFLICT : PORT_OK;
    }
    if (!destroy_set(set))
        return PORT_FAILURE;
    return result;
}

/* The VC6 headers precede Raw Input. These are the Winuser.h XP layouts. */
#define RDC_WM_INPUT 0x00ff
#define RDC_RID_INPUT 0x10000003UL
#define RDC_RIDI_DEVICENAME 0x20000007UL
#define RDC_RAW_MOUSE 0
#define RDC_RAW_KEYBOARD 1

struct raw_registration {
    USHORT page, usage;
    DWORD flags;
    HWND window;
};

struct raw_device {
    HANDLE device;
    DWORD type;
};

struct raw_event {
    DWORD type, size;
    HANDLE device;
    WPARAM code;
    union {
        struct {
            USHORT flags;
            DWORD buttons, state;
            LONG x, y;
            DWORD extra;
        } mouse;
        struct {
            USHORT scan, flags, reserved, key;
            UINT message;
            ULONG extra;
        } keyboard;
    } data;
};

typedef BOOL (WINAPI *register_raw_fn)(const struct raw_registration *, UINT, UINT);
typedef UINT (WINAPI *raw_list_fn)(struct raw_device *, PUINT, UINT);
typedef UINT (WINAPI *raw_info_fn)(HANDLE, UINT, LPVOID, PUINT);
typedef UINT (WINAPI *raw_data_fn)(HANDLE, UINT, LPVOID, PUINT, UINT);
typedef BOOL (WINAPI *open_interface_fn)(HDEVINFO, PCSTR, DWORD, PSP_DEVICE_INTERFACE_DATA);
typedef BOOL (WINAPI *interface_detail_fn)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA,
                                           PSP_DEVICE_INTERFACE_DETAIL_DATA_A, DWORD,
                                           PDWORD, PSP_DEVINFO_DATA);

struct input_check {
    const char *instance;
    HDEVINFO set;
    raw_info_fn info;
    raw_data_fn data;
    open_device_fn open_device;
    open_interface_fn open_interface;
    interface_detail_fn detail;
    devnode_status_fn status;
    DWORD type_mask, start;
    enum setup_status result;
};

static struct input_check *active_check;

/* The symbolic link must resolve to the recorded instance itself. A sibling,
 * a HID collection on another devnode, and an anonymous packet are insufficient. */
static int recorded_raw_device(struct input_check *check, HANDLE device)
{
    SP_DEVICE_INTERFACE_DATA interface_data;
    union {
        SP_DEVICE_INTERFACE_DETAIL_DATA_A detail;
        char bytes[sizeof(DWORD) + SETUP_ROOT];
    } path;
    SP_DEVINFO_DATA given, recorded;
    char link[SETUP_ROOT];
    UINT size = sizeof(link), length;
    ULONG flags, problem;

    if (!device)
        return 0;
    clear_restart(link, sizeof(link));
    length = check->info(device, RDC_RIDI_DEVICENAME, link, &size);
    if (!length || length == (UINT)-1 || length >= sizeof(link) ||
        !terminated(link, sizeof(link)))
        return 0;
    clear_restart(&interface_data, sizeof(interface_data));
    clear_restart(&given, sizeof(given));
    clear_restart(&recorded, sizeof(recorded));
    interface_data.cbSize = sizeof(interface_data);
    given.cbSize = recorded.cbSize = sizeof(given);
    if (!check->open_interface(check->set, link, 0, &interface_data))
        return 0;
    path.detail.cbSize = sizeof(path.detail);
    if (!check->detail(check->set, &interface_data, &path.detail, sizeof(path), NULL, &given) ||
        !check->open_device(check->set, check->instance, NULL, 0, &recorded) ||
        given.DevInst != recorded.DevInst)
        return 0;
    return check->status(&flags, &problem, given.DevInst, 0) == 0 &&
           (flags & RDC_DN_STARTED) && !(flags & RDC_DN_HAS_PROBLEM);
}

static int recorded_activity(struct input_check *check, const struct raw_event *event,
                             UINT size)
{
    if (size != event->size)
        return 0;
    if (event->type == RDC_RAW_KEYBOARD) {
        if (size < FIELD_OFFSET(struct raw_event, data) +
                                           sizeof(event->data.keyboard) ||
            !(check->type_mask & (1UL << RDC_RAW_KEYBOARD)) ||
            (event->data.keyboard.flags & 1) || !event->data.keyboard.key ||
            event->data.keyboard.key == VK_ESCAPE || event->data.keyboard.key == 0xff)
            return 0;
    } else if (event->type != RDC_RAW_MOUSE || size != sizeof(*event) ||
               !(check->type_mask & (1UL << RDC_RAW_MOUSE)) ||
               (!(event->data.mouse.buttons & 0xffffUL) &&
                !event->data.mouse.x && !event->data.mouse.y)) {
        return 0;
    }
    return recorded_raw_device(check, event->device);
}

static LRESULT CALLBACK input_window(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    struct input_check *check = active_check;
    struct raw_event event;
    UINT size = sizeof(event), bytes;

    if (check && check->result == PORT_PENDING) {
        if (msg == WM_CLOSE || (msg == WM_KEYDOWN && wp == VK_ESCAPE) ||
            GetTickCount() - check->start >= CONFIRM_MS) {
            check->result = PORT_CONFLICT;
            return 0;
        }
        if (msg == RDC_WM_INPUT && wp == 0 && GetForegroundWindow() == window) {
            bytes = check->data((HANDLE)lp, RDC_RID_INPUT, &event, &size,
                                FIELD_OFFSET(struct raw_event, data));
            if (bytes >= FIELD_OFFSET(struct raw_event, data) && bytes <= sizeof(event) &&
                recorded_activity(check, &event, bytes))
                check->result = PORT_OK;
        }
    }
    return DefWindowProcA(window, msg, wp, lp);
}

static enum setup_status input_dialog(struct input_check *check, register_raw_fn register_raw)
{
    WNDCLASSA klass;
    HINSTANCE instance = GetModuleHandleA(NULL);
    HWND window;
    MSG msg;
    BOOL got;
    UINT_PTR timer;
    UINT count = 0, i;
    struct raw_registration registration[2];

    clear_restart(&klass, sizeof(klass));
    klass.lpfnWndProc = input_window;
    klass.hInstance = instance;
    klass.hCursor = LoadCursorA(NULL, IDC_ARROW);
    klass.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    klass.lpszClassName = CONFIRM_CLASS;
    if (!RegisterClassA(&klass))
        return PORT_FAILURE;
    window = CreateWindowExA(0, CONFIRM_CLASS, SETUP_TITLE,
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                             CW_USEDEFAULT, CW_USEDEFAULT, 330, 120,
                             NULL, NULL, instance, NULL);
    check->result = PORT_FAILURE;
    for (i = 0; window && i < 2; ++i) {
        if (!(check->type_mask & (1UL << i)))
            continue;
        if (!CreateWindowExA(0, "STATIC", i == RDC_RAW_KEYBOARD ? "Keyboard" : "Mouse",
                             WS_CHILD | WS_VISIBLE | SS_CENTER,
                             16, 18 + count * 24, 280, 24, window, NULL, instance, NULL))
            break;
        registration[count].page = 1;
        registration[count].usage = i == RDC_RAW_KEYBOARD ? 6 : 2;
        registration[count].flags = 0;
        registration[count++].window = window;
    }
    if (i == 2 && count && register_raw(registration, count, sizeof(registration[0]))) {
        timer = SetTimer(window, 1, 100, NULL);
        if (timer) {
            check->start = GetTickCount();
            check->result = PORT_PENDING;
            active_check = check;
            ShowWindow(window, SW_SHOW);
            while (check->result == PORT_PENDING) {
                got = GetMessageA(&msg, NULL, 0, 0);
                if (got <= 0) {
                    if (!got)
                        PostQuitMessage((int)msg.wParam);
                    check->result = PORT_FAILURE;
                    break;
                }
                if (GetTickCount() - check->start >= CONFIRM_MS)
                    check->result = PORT_CONFLICT;
                else if (msg.hwnd == window || IsChild(window, msg.hwnd))
                    DispatchMessageA(&msg);
                else if (msg.message == RDC_WM_INPUT)
                    DefWindowProcA(msg.hwnd, msg.message, msg.wParam, msg.lParam);
            }
            active_check = NULL;
            KillTimer(window, timer);
        }
        for (i = 0; i < count; ++i) {
            registration[i].flags = 1; /* RIDEV_REMOVE */
            registration[i].window = NULL;
        }
        if (!register_raw(registration, count, sizeof(registration[0])))
            check->result = PORT_FAILURE;
    }
    if (window)
        DestroyWindow(window);
    UnregisterClassA(CONFIRM_CLASS, instance);
    return check->result;
}

static enum setup_status confirm_input(const struct real_system *sys,
                                        const struct setup_object *function, int smb)
{
    struct input_check check;
    struct raw_device devices[64];
    register_raw_fn register_raw;
    raw_list_fn list;
    create_set_fn create_set;
    destroy_set_fn destroy_set;
    UINT count = sizeof(devices) / sizeof(devices[0]), i, length;
    enum setup_status result = PORT_PENDING;

    if (sys->os_major < 5 || (sys->os_major == 5 && !sys->os_minor))
        return PORT_PENDING;
    clear_restart(&check, sizeof(check));
    register_raw = (register_raw_fn)real_resolve("USER32.DLL", "RegisterRawInputDevices", OS_OTHER);
    list = (raw_list_fn)real_resolve("USER32.DLL", "GetRawInputDeviceList", OS_OTHER);
    check.info = (raw_info_fn)real_resolve("USER32.DLL", "GetRawInputDeviceInfoA", OS_OTHER);
    check.data = (raw_data_fn)real_resolve("USER32.DLL", "GetRawInputData", OS_OTHER);
    create_set = (create_set_fn)real_resolve("SETUPAPI.DLL", "SetupDiCreateDeviceInfoList", OS_OTHER);
    destroy_set = (destroy_set_fn)real_resolve("SETUPAPI.DLL", "SetupDiDestroyDeviceInfoList", OS_OTHER);
    check.open_device = (open_device_fn)real_resolve("SETUPAPI.DLL", "SetupDiOpenDeviceInfoA", OS_OTHER);
    check.open_interface = (open_interface_fn)real_resolve("SETUPAPI.DLL", "SetupDiOpenDeviceInterfaceA", OS_OTHER);
    check.detail = (interface_detail_fn)real_resolve("SETUPAPI.DLL", "SetupDiGetDeviceInterfaceDetailA", OS_OTHER);
    check.status = (devnode_status_fn)real_resolve("CFGMGR32.DLL", "CM_Get_DevNode_Status", OS_OTHER);
    if (!register_raw || !list || !check.info || !check.data || !create_set ||
        !destroy_set || !check.open_device || !check.open_interface || !check.detail || !check.status)
        return PORT_PENDING;
    length = list(devices, &count, sizeof(devices[0]));
    if (!length || length > sizeof(devices) / sizeof(devices[0]))
        return PORT_PENDING;
    check.set = create_set(NULL, NULL);
    if (check.set == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    check.instance = function->name;
    for (i = 0; i < length; ++i)
        if ((devices[i].type == RDC_RAW_MOUSE ||
             (!smb && devices[i].type == RDC_RAW_KEYBOARD)) &&
            recorded_raw_device(&check, devices[i].device))
            check.type_mask |= 1UL << devices[i].type;
    if (check.type_mask)
        result = input_dialog(&check, register_raw);
    if (!destroy_set(check.set))
        return PORT_FAILURE;
    return result;
}

/* The boot after a switch between i8042prt and RDCPS2. RDCPS2 is accepted
 * when it alone runs and serves the ports there were before: the caller
 * names the pointer only if i8042prt had one. i8042prt is accepted when it
 * alone runs and published the keyboard. A PC that has lost its mouse
 * meanwhile must still get its keyboard back, so the pointer is not asked. */
static enum setup_status ps2_verify(struct real_system *sys, enum setup_verify what,
                                    unsigned component, const struct setup_object *pointer)
{
    SC_HANDLE manager;
    enum setup_status result;
    struct real_input_ports keyboard;
    DWORD ports, needed = RDCH_PORT_KEYBOARD | (pointer ? RDCH_PORT_POINTER : 0);
    int rdc = what == VERIFY_RDC_INPUT;

    if (!(component & CMP_PS2) || sys->family != SETUP_NT34)
        return PORT_FAILURE;
    manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!manager)
        return PORT_FAILURE;
    result = service_state(manager, "RDCPS2", rdc);
    if (result == PORT_OK)
        result = service_state(manager, "i8042prt", !rdc);
    CloseServiceHandle(manager);
    if (result != PORT_OK)
        return result;
    if (rdc) {
        result = control_device("RDCPS2", "\\Device\\RdcPs2", RDCH_DRV_PS2, RDCHCAP_PS2, &ports);
        return result != PORT_OK ? result :
               (ports & needed) == needed ? PORT_OK : PORT_CONFLICT;
    }
    real_input_ports(sys, real_registry_enumerate, 0, &keyboard);
    if (!keyboard.read)
        return PORT_FAILURE;
    return keyboard.stock ? PORT_OK : PORT_CONFLICT;
}

static enum setup_status pad_smbus(void *context, int *present)
{
    DWORD ports;
    enum setup_status result = control_device("RDCPS2", "\\Device\\RdcPs2", RDCH_DRV_PS2,
                                              RDCHCAP_PS2, &ports);
    (void)context;
    *present = result == PORT_OK && (ports & RDCH_PAD_SMBUS);
    return result;
}

typedef DWORD (WINAPI *dos_device_query)(LPCSTR, LPSTR, DWORD);

/* RDCTSER runs whether or not it could open its port, and reports the
 * refusal through its control device in the running boot. Diagnostics keep
 * refusals of earlier boots, so they are not read here. An unanswered
 * request is not a refusal. */
static int serial_refusal(void)
{
    DWORD reply[RDCH_EV_SIZE / sizeof(DWORD)], length = 0;
    BOOL read;
    HANDLE handle = CreateFileA("\\\\.\\RDCTSER", GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (handle == INVALID_HANDLE_VALUE)
        return 0;
    read = DeviceIoControl(handle, RDCHCTL_LIST_DEVICES, NULL, 0, reply, sizeof(reply),
                           &length, NULL);
    CloseHandle(handle);
    return read && length == sizeof(reply) && reply[RDCH_EV_BYTES / 4] == RDCH_EV_SIZE &&
           reply[RDCH_EV_VERSION / 4] == RDCH_DIAG_VERSION &&
           reply[RDCH_EV_FUNCTION / 4] == RDCH_FN_SERIAL_TOUCH &&
           reply[RDCH_EV_STATE / 4] == RDCH_STATE_DECLINED &&
           reply[RDCH_EV_REASON / 4] == RDCH_REASON_SERIAL_NO_ANSWER;
}

/* Record 0011 section 7.6.9: RDCTSER's SCM state in the booted set, and
 * for a release that the recorded COM link still names its SERIALCOMM
 * device. The device and COM name are the plan's effective port. */
static enum setup_status serial_verify(struct real_system *sys, enum setup_verify what,
                                       unsigned component, const struct setup_object *port)
{
    SC_HANDLE manager;
    enum setup_status result;
    char target[SETUP_NAME + 8];
    dos_device_query query;
    if (!(component & CMP_SERIAL) || !port || port->kind != OBJ_DEVICE || !port->name[0] ||
        !terminated(port->name, sizeof(port->name)) ||
        !terminated(port->value, sizeof(port->value)))
        return PORT_FAILURE;
    manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!manager)
        return PORT_FAILURE;
    result = service_state(manager, "RDCTSER", what == VERIFY_RDC_SERIAL);
    CloseServiceHandle(manager);
    if (what == VERIFY_RDC_SERIAL) {
        /* A refused port keeps the component installed; Setup reports it. */
        sys->serial_refused[0] = 0;
        if (result == PORT_OK && serial_refusal()) {
            const char *name = port->value[0] ? port->value : "?";
            unsigned i;
            for (i = 0; name[i] && i < sizeof(sys->serial_refused) - 1; ++i)
                sys->serial_refused[i] = name[i];
            sys->serial_refused[i] = 0;
        }
        return result;
    }
    if (result != PORT_OK || !port->value[0])
        return result;
    query = (dos_device_query)real_resolve("kernel32.dll", "QueryDosDeviceA", OS_NT31);
    if (!query)
        return PORT_PENDING;
    if (!query(port->value, target, sizeof(target)))
        return PORT_CONFLICT;
    target[sizeof(target) - 1] = 0;
    return !lstrcmpiA(target, port->name) ? PORT_OK : PORT_CONFLICT;
}

static enum setup_status restart_verify(void *context, enum setup_verify what,
                                         unsigned component,
                                         const struct setup_object *function,
                                         int timed, int interactive)
{
    struct real_system *sys = context;
    SC_HANDLE manager;
    enum setup_status result;
    const char *rdc, *platform, *wanted;
    int rdc_live, platform_live, smb, bus = 1;
    int legacy_activation = sys->os_major < 5 && what == VERIFY_RDC_I2C;
    int legacy_release = sys->os_major < 5 && what == VERIFY_RELEASED_I2C;
    unsigned long boot, control;

    if (what == VERIFY_BOOT)
        return real_restart_boot(context, &boot, &control);
    /* The drivers answer this themselves; nobody has to press a key. */
    if (what == VERIFY_RDC_INPUT || what == VERIFY_STOCK_INPUT)
        return ps2_verify(sys, what, component, function);
    if (what == VERIFY_RDC_SERIAL || what == VERIFY_RELEASED_SERIAL)
        return serial_verify(sys, what, component, function);
    if (timed && !interactive && !legacy_activation)
        return PORT_PENDING;
    if (!function || function->kind != OBJ_DEVICE || !function->name[0] ||
        !terminated(function->name, sizeof(function->name)))
        return PORT_FAILURE;
    smb = 0;
    switch (what) {
    case VERIFY_RDC_I2C:
    case VERIFY_PLATFORM_I2C:
    case VERIFY_RELEASED_I2C:
    case VERIFY_I2C_STOOD_DOWN:
        if (!(component & CMP_HIDI))
            return PORT_FAILURE;
        rdc = "RDCHIDI";
        platform = "plathidi";
        rdc_live = what == VERIFY_RDC_I2C;
        platform_live = what == VERIFY_PLATFORM_I2C;
        break;
    case VERIFY_RDC_SMB:
    case VERIFY_PLATFORM_SMB:
    case VERIFY_RELEASED_SMB:
        if (!(component & CMP_SMB))
            return PORT_FAILURE;
        smb = 1;
        rdc = "RDCSMB";
        platform = "platsmb";
        rdc_live = what == VERIFY_RDC_SMB;
        platform_live = what == VERIFY_PLATFORM_SMB;
        break;
    default:
        return PORT_FAILURE;
    }
    manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!manager)
        return PORT_FAILURE;
    /* Without its bus driver RDCHIDI cannot start. That holds nothing up: a
     * reversed uninstall leaves it registered, as it was before. */
    if (legacy_activation) {
        result = service_state(manager, "plati2c", 1);
        bus = result == PORT_OK;
        if (!bus && result != PORT_CONFLICT) {
            CloseServiceHandle(manager);
            return result;
        }
        if (!bus) {
            /* One that is registered and did not start is a failed install. */
            SC_HANDLE stopped = OpenServiceA(manager, "plati2c", SERVICE_QUERY_STATUS);
            if (stopped) {
                CloseServiceHandle(stopped);
                CloseServiceHandle(manager);
                return PORT_CONFLICT;
            }
        }
    }
    result = bus ? service_state(manager, rdc, rdc_live) : PORT_OK;
    if (result == PORT_OK)
        result = (legacy_release || legacy_activation) ? legacy_platform_released(manager) :
                 service_state(manager, platform, platform_live);
    if (result == PORT_OK && legacy_release && lstrcmpiA(function->name, "PLATI2C\\HID"))
        result = PORT_CONFLICT;
    if (result == PORT_OK && legacy_activation) {
        if (lstrcmpiA(function->name, "PLATI2C\\HID"))
            result = PORT_CONFLICT;
        if (result == PORT_OK)
            result = legacy_i2c_config(manager);
        if (result == PORT_OK) {
            /* The keyboard behind the controller is the way back. */
            result = service_state(manager, "i8042prt", 1);
            if (result != PORT_OK)
                result = service_state(manager, "RDCPS2", 1);
            if (result == PORT_OK)
                result = service_state(manager, "kbdclass", 1);
            if (result == PORT_CONFLICT)
                result = PORT_PENDING;
        }
    }
    CloseServiceHandle(manager);
    if (result != PORT_OK)
        return result;
    /* DEVICEMAP port ordinals and driver-wide controls cannot prove a
     * physical I2C or SMBus function stayed associated across a boot. */
    if (sys->os_major < 5) {
        /* The legacy route stands down the entire service before switching
         * owners. APPLY independently verifies the boot and journaled Start. */
        if (what == VERIFY_I2C_STOOD_DOWN && !lstrcmpiA(function->name, "PLATI2C\\HID"))
            return PORT_OK;
        if (legacy_release)
            return PORT_OK;
        /* RDCSMB takes the pad from RDCPS2 only after it has answered on
         * SMBus and gives it back otherwise. RDCPS2 knows whether a pad was
         * lost on the way; one that was unplugged holds nothing. */
        if (smb && !lstrcmpiA(function->name, "RDCPS2\\Pad")) {
            if (what == VERIFY_RDC_SMB) {
                DWORD ports = 0;
                result = control_device("RDCSMB", "\\Device\\RdcSmb", RDCH_DRV_SMBUS,
                                        RDCHCAP_SMBUS, NULL);
                if (result == PORT_OK)
                    result = control_device("RDCPS2", "\\Device\\RdcPs2", RDCH_DRV_PS2,
                                            RDCHCAP_PS2, &ports);
                return result != PORT_OK ? result :
                       ports & RDCH_PAD_LOST ? PORT_CONFLICT : PORT_OK;
            }
            if (what == VERIFY_RELEASED_SMB)
                return PORT_OK;
        }
        /* RDCHIDI adds devices and takes none from another driver, and the
         * keyboard above still works, so its answer is enough. */
        if (what == VERIFY_RDC_I2C)
            return !bus ? PORT_OK : control_device("RDCHIDI", "\\Device\\RdcHidi",
                                  RDCH_DRV_I2CHID, RDCHCAP_I2C_HID, NULL);
        return PORT_PENDING;
    }
    wanted = rdc_live ? rdc : (platform_live ? platform : NULL);
    result = function_owner(function, rdc, platform, wanted);
    if (result == PORT_OK && rdc_live)
        result = smb ?
                 control_device("RDCSMB", "\\Device\\RdcSmb", RDCH_DRV_SMBUS, RDCHCAP_SMBUS, NULL) :
                 control_device("RDCHIDI", "\\Device\\RdcHidi", RDCH_DRV_I2CHID, RDCHCAP_I2C_HID, NULL);
    if (result == PORT_OK && timed) {
        if (!wanted)
            return PORT_PENDING;
        result = confirm_input(sys, function, smb);
        if (result == PORT_OK)
            result = function_owner(function, rdc, platform, wanted);
    }
    return result;
}

static enum setup_status restart_request(void *context)
{
    struct real_system *sys = context;
    HANDLE token;
    TOKEN_PRIVILEGES enable, previous;
    DWORD length;
    BOOL started = FALSE;

    /* The entry calls this port only after an explicit restart answer. */
    if (!sys->request || sys->request->mode != SETUP_INTERACTIVE)
        return PORT_FAILURE;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return PORT_FAILURE;
    enable.PrivilegeCount = 1;
    enable.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueA(NULL, SE_SHUTDOWN_NAME, &enable.Privileges[0].Luid)) {
        SetLastError(ERROR_SUCCESS);
        if (AdjustTokenPrivileges(token, FALSE, &enable, sizeof(previous), &previous, &length) &&
            GetLastError() == ERROR_SUCCESS) {
            started = ExitWindowsEx(EWX_REBOOT, 0);
            AdjustTokenPrivileges(token, FALSE, &previous, 0, NULL, NULL);
        }
    }
    CloseHandle(token);
    return started ? PORT_OK : PORT_FAILURE;
}

typedef HANDLE (WINAPI *snapshot_fn)(DWORD, DWORD);
typedef BOOL (WINAPI *process_fn)(HANDLE, LPPROCESSENTRY32);
typedef BOOL (WINAPI *module_fn)(HANDLE, LPMODULEENTRY32);
typedef BOOL (WINAPI *session_fn)(DWORD, DWORD *);
typedef BOOL (WINAPI *enum_modules_fn)(HANDLE, HMODULE *, DWORD, DWORD *);
typedef DWORD (WINAPI *image_path_fn)(HANDLE, HMODULE, LPSTR, DWORD);
typedef DWORD (WINAPI *mapped_name_fn)(HANDLE, LPVOID, LPSTR, DWORD);
typedef BOOL (WINAPI *full_image_fn)(HANDLE, DWORD, LPSTR, DWORD *);
typedef DWORD (WINAPI *image_file_fn)(HANDLE, LPSTR, DWORD);

struct module_information {
    LPVOID base;
    DWORD size;
    LPVOID entry;
};
typedef BOOL (WINAPI *module_info_fn)(HANDLE, HMODULE, struct module_information *, DWORD);

struct running_agent {
    DWORD pid;
    HANDLE process;
    const BYTE *base;
    DWORD size;
    int past_others;                    /* another session's does not end the look */
};

static enum setup_status record_agent(struct running_agent *agent, HANDLE process,
                                       DWORD pid, const char *actual, const char *wanted,
                                       const BYTE *base, DWORD size)
{
    char full[SETUP_ROOT];
    DWORD length;

    length = GetFullPathNameA(actual, sizeof(full), full, NULL);
    if (!length || length >= sizeof(full))
        return PORT_FAILURE;
    if (lstrcmpiA(full, wanted))
        return PORT_NO_CHANGE;
    if (agent->process)
        return PORT_CONFLICT;
    if (!base || size < sizeof(IMAGE_NT_HEADERS32))
        return PORT_PENDING;
    agent->pid = pid;
    agent->process = process;
    agent->base = base;
    agent->size = size;
    return PORT_OK;
}

/* The installed path in the kernel's form, on the drive's current target.
 * A substituted or redirected drive names another form and stays unmatched. */
static int device_path(const char *wanted, char *device)
{
    char drive[3];
    DWORD length;

    if (wanted[1] != ':' || wanted[2] != '\\')
        return 0;
    drive[0] = wanted[0];
    drive[1] = ':';
    drive[2] = 0;
    length = QueryDosDeviceA(drive, device, SETUP_ROOT);
    if (!length || length > SETUP_ROOT ||
        (DWORD)lstrlenA(device) + lstrlenA(wanted + 2) >= SETUP_ROOT)
        return 0;
    lstrcatA(device, wanted + 2);
    return 1;
}

static enum setup_status same_device_name(const char *name, DWORD length, DWORD capacity,
                                          const char *wanted)
{
    char device[SETUP_ROOT];
    if (!length || length >= capacity || !device_path(wanted, device))
        return PORT_PENDING;
    return lstrcmpiA(name, device) ? PORT_NO_CHANGE : PORT_OK;
}

/* Module and loader records are written by the process itself. The kernel
 * names the file behind an image mapping: PORT_OK is the installed file,
 * PORT_NO_CHANGE another file, PORT_PENDING an unanswered or unreadable query. */
static enum setup_status mapped_image(HANDLE process, const BYTE *base, const char *wanted)
{
    mapped_name_fn mapped;
    MEMORY_BASIC_INFORMATION mapping;
    char name[SETUP_ROOT];
    DWORD length;

    mapped = (mapped_name_fn)real_resolve("PSAPI.DLL", "GetMappedFileNameA", OS_NT351);
    if (!mapped || !base ||
        !VirtualQueryEx(process, base, &mapping, sizeof(mapping)) ||
        mapping.Type != MEM_IMAGE || mapping.AllocationBase != (LPVOID)base)
        return PORT_PENDING;
    length = mapped(process, (LPVOID)base, name, sizeof(name));
    if (length && length < sizeof(name))
        name[length] = 0;
    return same_device_name(name, length, sizeof(name), wanted);
}

/* A mapping can be a secondary one. The process's primary executable is
 * named by the kernel from its creation, on XP and later only
 * (PORT_NO_CHANGE is another file). PORT_DEFERRED: this system has no such
 * reader, so nothing contradicts the loader's record. */
static enum setup_status primary_image(HANDLE process, const char *wanted)
{
    full_image_fn full;
    image_file_fn file;
    char name[SETUP_ROOT];
    DWORD length = sizeof(name);

    full = (full_image_fn)real_resolve("KERNEL32.DLL", "QueryFullProcessImageNameA", OS_OTHER);
    file = (image_file_fn)real_resolve("PSAPI.DLL", "GetProcessImageFileNameA", OS_OTHER);
    if (full) {
        /* PROCESS_NAME_NATIVE keeps the kernel's device form. */
        if (!full(process, 1, name, &length))
            return PORT_PENDING;
    } else if (file) {
        length = file(process, name, sizeof(name));
    } else {
        return PORT_DEFERRED;
    }
    if (length && length < sizeof(name))
        name[length] = 0;
    return same_device_name(name, length, sizeof(name), wanted);
}

/* A process outside the stop still holds the installed file when the
 * kernel names it as its primary image or as the mapping at its base. */
static int holds_image(HANDLE process, const BYTE *base, const char *wanted)
{
    return primary_image(process, wanted) == PORT_OK ||
           mapped_image(process, base, wanted) != PORT_NO_CHANGE;
}

/* Update and removal change the one installed image every session shares.
 * A process of another session is never stopped, but its mapping holds them. */
static enum setup_status session_image(snapshot_fn snapshot, module_fn module, DWORD flags,
                                       DWORD pid, const char *wanted)
{
    HANDLE process, modules;
    MODULEENTRY32 image;
    enum setup_status result = PORT_PENDING;

    process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process)
        return PORT_PENDING;
    modules = snapshot(flags, pid);
    if (modules != INVALID_HANDLE_VALUE) {
        image.dwSize = sizeof(image);
        if (module(modules, &image))
            result = holds_image(process, image.modBaseAddr, wanted) ? PORT_PENDING : PORT_NO_CHANGE;
        CloseHandle(modules);
    }
    CloseHandle(process);
    return result;
}

static enum setup_status find_toolhelp(const struct real_system *sys, const char *wanted,
                                       struct running_agent *agent, DWORD access)
{
    snapshot_fn snapshot;
    process_fn first, next;
    module_fn module;
    session_fn session;
    HANDLE list, process, modules;
    PROCESSENTRY32 entry;
    MODULEENTRY32 image;
    DWORD own_session, other_session, flags = TH32CS_SNAPMODULE;
    BOOL more;
    enum setup_status result = PORT_OK, item;

    snapshot = (snapshot_fn)real_resolve("KERNEL32.DLL", "CreateToolhelp32Snapshot", OS_OTHER);
    first = (process_fn)real_resolve("KERNEL32.DLL", "Process32First", OS_OTHER);
    next = (process_fn)real_resolve("KERNEL32.DLL", "Process32Next", OS_OTHER);
    module = (module_fn)real_resolve("KERNEL32.DLL", "Module32First", OS_OTHER);
    session = (session_fn)real_resolve("KERNEL32.DLL", "ProcessIdToSessionId", OS_OTHER);
    if (!snapshot || !first || !next || !module || !session ||
        !session(GetCurrentProcessId(), &own_session))
        return PORT_FAILURE;
    if (sys->arch == ARCH_AMD64 && (sys->os_major > 5 || sys->os_minor >= 2))
        flags |= 0x10; /* TH32CS_SNAPMODULE32 in the newer SDK. */
    list = snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    entry.dwSize = sizeof(entry);
    for (more = first(list, &entry); more; more = next(list, &entry)) {
        if (lstrcmpiA(basename_of(entry.szExeFile), AGENT_NAME))
            continue;
        if (!session(entry.th32ProcessID, &other_session)) {
            result = PORT_PENDING;
            break;
        }
        if (other_session != own_session) {
            if (session_image(snapshot, module, flags, entry.th32ProcessID, wanted) !=
                PORT_NO_CHANGE && !agent->past_others) {
                result = PORT_PENDING;
                break;
            }
            continue;
        }
        process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE | access,
                              FALSE, entry.th32ProcessID);
        if (!process) {
            result = PORT_PENDING;
            break;
        }
        modules = snapshot(flags, entry.th32ProcessID);
        item = PORT_PENDING;
        if (modules != INVALID_HANDLE_VALUE) {
            image.dwSize = sizeof(image);
            if (module(modules, &image) && WaitForSingleObject(process, 0) == WAIT_TIMEOUT)
                item = record_agent(agent, process, entry.th32ProcessID, image.szExePath,
                                    wanted, image.modBaseAddr, image.modBaseSize);
            /* A record naming another path is the process's own claim. */
            if (item == PORT_NO_CHANGE && holds_image(process, image.modBaseAddr, wanted))
                item = PORT_PENDING;
            CloseHandle(modules);
        }
        if (item != PORT_OK)
            CloseHandle(process);
        if (item != PORT_OK && item != PORT_NO_CHANGE) {
            result = item;
            break;
        }
    }
    if (result == PORT_OK && GetLastError() != ERROR_NO_MORE_FILES)
        result = PORT_FAILURE;
    CloseHandle(list);
    return result;
}

typedef LONG (WINAPI *query_process_fn)(HANDLE, ULONG, PVOID, ULONG, PULONG);

#ifdef _WIN64
/* NT 3.1 and 3.5 have no 64-bit edition. */
static enum setup_status legacy_image(HANDLE process, DWORD pid, const char *wanted,
                                      struct running_agent *agent)
{
    (void)process; (void)pid; (void)wanted; (void)agent;
    return PORT_PENDING;
}
#else
struct legacy_module {
    LIST_ENTRY load_order, memory_order, init_order;
    const BYTE *base;
    void *entry;
    ULONG size;
    USHORT path_length, path_capacity;
    const WCHAR *path;
};

static enum setup_status legacy_image(HANDLE process, DWORD pid, const char *wanted,
                                      struct running_agent *agent)
{
    query_process_fn query_process;
    /* The x86 loader layouts are from winternl.h. Check the main image
     * by its base and read its loader path instead of the command line. */
    DWORD basic[6], peb[4], read, returned;
    const BYTE *head;
    LIST_ENTRY list;
    struct legacy_module image;
    MEMORY_BASIC_INFORMATION mapping;
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS nt;
    WCHAR wide[SETUP_ROOT];
    char path[SETUP_ROOT];
    BOOL substituted = FALSE;
    unsigned i;
    int length;

    query_process = (query_process_fn)real_resolve("NTDLL.DLL", "NtQueryInformationProcess", OS_NT31);
    if (!query_process ||
        query_process(process, 0, basic, sizeof(basic), &returned) < 0 ||
        returned != sizeof(basic) ||
        !ReadProcessMemory(process, (LPCVOID)basic[1], peb, sizeof(peb), &read) ||
        read != sizeof(peb) || !peb[3] ||
        !VirtualQueryEx(process, (LPCVOID)peb[2], &mapping, sizeof(mapping)) ||
        mapping.Type != MEM_IMAGE || mapping.AllocationBase != (LPVOID)peb[2])
        return PORT_PENDING;
    /* PEB_LDR_DATA.InMemoryOrderModuleList follows the x86 header and
     * InLoadOrderModuleList. A partial or changing list is unqualified. */
    head = (const BYTE *)peb[3] + 0x14;
    if (!ReadProcessMemory(process, head, &list, sizeof(list), &read) || read != sizeof(list))
        return PORT_PENDING;
    for (i = 0; i < 64 && list.Flink != (LIST_ENTRY *)head; ++i) {
        const BYTE *node = (const BYTE *)list.Flink - FIELD_OFFSET(struct legacy_module, memory_order);
        if (!ReadProcessMemory(process, node, &image, sizeof(image), &read) ||
            read != sizeof(image))
            return PORT_PENDING;
        if (image.base == (const BYTE *)peb[2])
            break;
        list = image.memory_order;
    }
    if (i == 64 || list.Flink == (LIST_ENTRY *)head || !image.path_length ||
        image.path_length % sizeof(WCHAR) || image.path_length > image.path_capacity ||
        image.path_length > sizeof(wide) ||
        !ReadProcessMemory(process, image.path, wide, image.path_length, &read) ||
        read != image.path_length)
        return PORT_PENDING;
    length = WideCharToMultiByte(CP_ACP, 0, wide, image.path_length / sizeof(WCHAR),
                                path, sizeof(path) - 1, NULL, &substituted);
    if (length < 3 || substituted || path[1] != ':' || path[2] != '\\')
        return PORT_PENDING;
    path[length] = 0;
    if ((DWORD)lstrlenA(path) != (DWORD)length ||
        !ReadProcessMemory(process, image.base, &dos, sizeof(dos), &read) ||
        read != sizeof(dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew < (LONG)sizeof(dos) || dos.e_lfanew > 65536 ||
        !ReadProcessMemory(process, image.base + dos.e_lfanew, &nt, sizeof(nt), &read) ||
        read != sizeof(nt) || nt.Signature != IMAGE_NT_SIGNATURE ||
        WaitForSingleObject(process, 0) != WAIT_TIMEOUT)
        return PORT_PENDING;
    return record_agent(agent, process, pid, path, wanted, image.base, nt.OptionalHeader.SizeOfImage);
}
#endif

/* The file system refuses a write open while any process of any session
 * maps the image. The open writes nothing. */
static enum setup_status machine_unmapped(const char *wanted)
{
    HANDLE file = CreateFileA(wanted, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD error;

    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
        return PORT_OK;
    }
    error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? PORT_OK : PORT_PENDING;
}

static enum setup_status find_desktop_agent(const struct real_system *sys, const char *wanted,
                                             struct running_agent *agent, DWORD access)
{
    enum_modules_fn modules;
    image_path_fn path;
    module_info_fn module_info;
    struct module_information info;
    DWORD length, needed, pid = 0;
    HANDLE process, singleton;
    HMODULE main_module;
    HWND window;
    char image[SETUP_ROOT];
    enum setup_status result = PORT_PENDING;

    /* On the PSAPI floor, the agent advertises itself on the current desktop
     * and holds the named singleton until exit. If the singleton exists
     * without a window, startup or another desktop can explain the gap.
     * On NT 4.0 Terminal Server both are per session, so absence there must
     * also hold for the whole machine. */
    window = FindWindowA(AGENT_WINDOW, AGENT_WINDOW);
    if (!window) {
        singleton = OpenMutexA(SYNCHRONIZE, FALSE, AGENT_WINDOW);
        if (singleton)
            CloseHandle(singleton);
        else if (GetLastError() == ERROR_FILE_NOT_FOUND &&
                 !FindWindowA(AGENT_WINDOW, AGENT_WINDOW))
            return sys->terminal_server ? machine_unmapped(wanted) : PORT_OK;
        return PORT_PENDING;
    }
    if (sys->terminal_server)
        return PORT_PENDING;
    if (!GetWindowThreadProcessId(window, &pid) || !pid)
        return PORT_PENDING;
    modules = (enum_modules_fn)real_resolve("PSAPI.DLL", "EnumProcessModules", OS_NT351);
    path = (image_path_fn)real_resolve("PSAPI.DLL", "GetModuleFileNameExA", OS_NT351);
    module_info = (module_info_fn)real_resolve("PSAPI.DLL", "GetModuleInformation", OS_NT351);
    process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE | access,
                          FALSE, pid);
    if (!process)
        return PORT_PENDING;
    if (!modules || !path || !module_info) {
        /* No Windows before 2000 came with PSAPI.DLL. */
        if (sys->arch == ARCH_X86)
            result = legacy_image(process, pid, wanted, agent);
    } else if (modules(process, &main_module, sizeof(main_module), &needed) &&
        needed >= sizeof(main_module) &&
        module_info(process, main_module, &info, sizeof(info))) {
        length = path(process, main_module, image, sizeof(image));
        if (length && length < sizeof(image) &&
            WaitForSingleObject(process, 0) == WAIT_TIMEOUT) {
            image[length] = '\0';
            result = record_agent(agent, process, pid, image, wanted, info.base, info.size);
        }
    }
    if (result != PORT_OK)
        CloseHandle(process);
    return result == PORT_NO_CHANGE ? PORT_PENDING : result;
}

static enum setup_status find_agent(const struct real_system *sys, const char *wanted,
                                    struct running_agent *agent, DWORD access)
{
    agent->pid = 0;
    agent->process = NULL;
    agent->past_others = 0;
    if (sys->os_major >= 5)
        return find_toolhelp(sys, wanted, agent, access);
    return find_desktop_agent(sys, wanted, agent, access);
}

static HWND agent_window(DWORD pid)
{
    HWND window = FindWindowA(AGENT_WINDOW, AGENT_WINDOW);
    DWORD owner = 0;
    if (window)
        GetWindowThreadProcessId(window, &owner);
    return owner == pid ? window : NULL;
}

static int agent_path(const struct real_system *sys, char *wanted)
{
    char path[SETUP_ROOT];
    DWORD length;
    if (lstrlenA(sys->system_root) + sizeof(AGENT_FILE) >= sizeof(path))
        return 0;
    lstrcpyA(path, sys->system_root);
    lstrcatA(path, "\\");
    lstrcatA(path, AGENT_FILE);
    length = GetFullPathNameA(path, SETUP_ROOT, wanted, NULL);
    return length && length < SETUP_ROOT;
}

static int bind_agent(const struct running_agent *agent, const char *wanted, HANDLE guard);

static enum setup_status read_agent(void *context, int *running)
{
    struct running_agent agent;
    char wanted[SETUP_ROOT];
    enum setup_status result;
    *running = 0;
    if (!agent_path(context, wanted))
        return PORT_FAILURE;
    result = find_agent(context, wanted, &agent, 0);
    if (agent.process) {
        /* Observation offers the stop only under APPLY's own binding test. */
        if (result == PORT_OK && !bind_agent(&agent, wanted, INVALID_HANDLE_VALUE))
            result = PORT_PENDING;
        *running = result == PORT_OK;
        CloseHandle(agent.process);
    }
    return result;
}

static int owns_window(HWND window, DWORD pid)
{
    DWORD owner = 0;
    return GetWindowThreadProcessId(window, &owner) && owner == pid;
}

/* Only the program's own close sequence releases the input it injected
 * (rdchmonstop.h). Without its window that can neither be asked nor seen. */
static enum setup_status stop_agent(struct running_agent *agent)
{
    HWND window = agent_window(agent->pid);
    DWORD state, code;

    /* PORT_PENDING means no close was posted. Once one may have been, only
     * the release evidence completes the stop; anything else is
     * PORT_DEFERRED, which APPLY holds until Windows restarts. */
    if (!window || !PostMessageA(window, WM_CLOSE, 0, 0))
        return PORT_PENDING;
    state = WaitForSingleObject(agent->process, AGENT_GRACE_MS);
    /* Any other exit, including one of a program without the contract,
     * leaves its cleanup unconfirmed. */
    if (state == WAIT_OBJECT_0)
        return GetExitCodeProcess(agent->process, &code) && code == RDCHMON_EXIT_RELEASED ?
               PORT_OK : PORT_DEFERRED;
    /* Only the acknowledgement on the live window allows ending the rest of
     * a slow teardown, through the handle already qualified. */
    if (state != WAIT_TIMEOUT ||
        GetWindowLongA(window, RDCHMON_MARK_INDEX) != RDCHMON_RELEASED_MARK ||
        !owns_window(window, agent->pid))
        return PORT_DEFERRED;
    if (!TerminateProcess(agent->process, RDCHMON_EXIT_RELEASED))
        return PORT_DEFERRED;
    return WaitForSingleObject(agent->process, AGENT_EXIT_MS) == WAIT_OBJECT_0 ?
           PORT_OK : PORT_DEFERRED;
}

/* The installed status program is asked to end, and no other, on Windows
 * 2000 and later: 1 it has, 0 none runs, -1 one runs on, here or in another session, or that cannot be
 * told. */
int real_stop_status(const struct real_system *sys)
{
    struct running_agent agent;
    char wanted[SETUP_ROOT];
    enum setup_status result;
    int stopped;
    if (!agent_path(sys, wanted))
        return -1;
    /* The one here is ended also where another session runs it; the look
     * after the stop finds that one. */
    agent.pid = 0;
    agent.process = NULL;
    agent.past_others = 1;
    result = find_toolhelp(sys, wanted, &agent, PROCESS_TERMINATE);
    stopped = 0;
    if (agent.process) {
        stopped = result == PORT_OK && bind_agent(&agent, wanted, INVALID_HANDLE_VALUE) &&
                  stop_agent(&agent) == PORT_OK;
        CloseHandle(agent.process);
        if (!stopped)
            return -1;
    } else if (result != PORT_OK)
        return -1;
    /* Another session's can run without one here, or beside it. */
    agent.process = NULL;
    agent.past_others = 0;
    result = find_toolhelp(sys, wanted, &agent, 0);
    if (agent.process)
        CloseHandle(agent.process);
    return result == PORT_OK && !agent.process ? stopped : -1;
}

static int loaded_headers(const struct running_agent *agent, HANDLE file)
{
    IMAGE_DOS_HEADER disk_dos, live_dos;
    IMAGE_NT_HEADERS32 disk, live; /* The agent is a 32-bit image on every system. */
    DWORD got, offset;
    SIZE_T copied;

    if (SetFilePointer(file, 0, NULL, FILE_BEGIN) != 0 ||
        !ReadFile(file, &disk_dos, sizeof(disk_dos), &got, NULL) ||
        got != sizeof(disk_dos) || disk_dos.e_magic != IMAGE_DOS_SIGNATURE ||
        disk_dos.e_lfanew < (LONG)sizeof(disk_dos) ||
        !ReadProcessMemory(agent->process, agent->base, &live_dos, sizeof(live_dos), &copied) ||
        copied != sizeof(live_dos) || live_dos.e_magic != disk_dos.e_magic ||
        live_dos.e_lfanew != disk_dos.e_lfanew)
        return 0;
    offset = (DWORD)disk_dos.e_lfanew;
    if (agent->size < sizeof(live) || offset > agent->size - sizeof(live) ||
        SetFilePointer(file, offset, NULL, FILE_BEGIN) != offset ||
        !ReadFile(file, &disk, sizeof(disk), &got, NULL) || got != sizeof(disk) ||
        !ReadProcessMemory(agent->process, agent->base + offset, &live, sizeof(live), &copied) ||
        copied != sizeof(live))
        return 0;
    return live.Signature == IMAGE_NT_SIGNATURE && disk.Signature == live.Signature &&
           live.FileHeader.Machine == IMAGE_FILE_MACHINE_I386 &&
           disk.FileHeader.Machine == live.FileHeader.Machine &&
           disk.FileHeader.TimeDateStamp == live.FileHeader.TimeDateStamp &&
           live.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC &&
           disk.OptionalHeader.Magic == live.OptionalHeader.Magic &&
           disk.OptionalHeader.CheckSum == live.OptionalHeader.CheckSum &&
           live.OptionalHeader.SizeOfImage == agent->size &&
           disk.OptionalHeader.SizeOfImage == live.OptionalHeader.SizeOfImage &&
           disk.OptionalHeader.AddressOfEntryPoint == live.OptionalHeader.AddressOfEntryPoint;
}

/* The kernel names the installed file as the primary executable and as the
 * mapping at the image base, and the live headers match the file. Before XP
 * the loader's path and the headers decide: the stop is a close request to
 * the program's own window, and only its release mark allows more. Without
 * a guard from the caller, one is held for the comparison. */
static int bind_agent(const struct running_agent *agent, const char *wanted, HANDLE guard)
{
    HANDLE own = INVALID_HANDLE_VALUE;
    enum setup_status primary = primary_image(agent->process, wanted);
    int bound;

    if (primary != PORT_DEFERRED &&
        (primary != PORT_OK || mapped_image(agent->process, agent->base, wanted) != PORT_OK))
        return 0;
    if (guard == INVALID_HANDLE_VALUE) {
        own = guard = CreateFileA(wanted, GENERIC_READ, FILE_SHARE_READ, NULL,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (guard == INVALID_HANDLE_VALUE)
            return 0;
    }
    bound = loaded_headers(agent, guard);
    if (own != INVALID_HANDLE_VALUE)
        CloseHandle(own);
    return bound;
}

static enum setup_status apply_agent(void *context, const struct setup_object *object,
                                     const struct setup_snapshot *image,
                                     const struct setup_snapshot *from,
                                     const struct setup_snapshot *to)
{
    struct real_system *sys = context;
    struct setup_object file;
    struct setup_files_port files;
    struct setup_snapshot actual;
    struct running_agent agent;
    enum setup_status result;
    STARTUPINFOA startup;
    PROCESS_INFORMATION child;
    char wanted[SETUP_ROOT];
    HANDLE guard;
    DWORD start;
    int target;

    if (object->kind != OBJ_PROCESS || !terminated(object->name, sizeof(object->name)) ||
        lstrcmpiA(object->name, AGENT_FILE) || object->value[0] ||
        image->presence != STATE_PRESENT || image->length > SETUP_DATA)
        return PORT_CONFLICT;
    if ((from->presence != STATE_ABSENT && !same_image(from, image)) ||
        (to->presence != STATE_ABSENT && !same_image(to, image)))
        return PORT_CONFLICT;
    if (!agent_path(sys, wanted))
        return PORT_FAILURE;
    target = to->presence == STATE_PRESENT;
    result = find_agent(sys, wanted, &agent, target ? 0 : PROCESS_TERMINATE);
    /* It can also have started since the plan, from its Startup entry after
     * the restart; the checks below hold for it as well. */
    if (result != PORT_OK || (!agent.process && !target))
        goto done;

    /* PLAN uses the file port's snapshot as the image token. */
    guard = CreateFileA(wanted, GENERIC_READ, FILE_SHARE_READ, NULL,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (guard == INVALID_HANDLE_VALUE) {
        result = PORT_FAILURE;
        goto done;
    }
    clear_restart(&files, sizeof(files));
    clear_restart(&file, sizeof(file));
    file.kind = OBJ_FILE;
    lstrcpyA(file.name, AGENT_FILE);
    real_fill_files(sys, &files);
    result = files.inspect ? files.inspect(sys, &file, &actual) : PORT_FAILURE;
    if (result != PORT_OK)
        goto guarded;
    if (!same_image(&actual, image)) {
        result = PORT_CONFLICT;
        goto guarded;
    }
    if (target && agent.process) {
        result = loaded_headers(&agent, guard) &&
                 WaitForSingleObject(agent.process, 0) == WAIT_TIMEOUT ? PORT_OK : PORT_PENDING;
        goto guarded;
    }
    if (!target) {
        int running;
        if (!bind_agent(&agent, wanted, guard)) {
            result = PORT_PENDING;
            goto guarded;
        }
        result = stop_agent(&agent);
        if (result == PORT_OK) {
            result = read_agent(sys, &running);
            if (result == PORT_OK && running)
                result = PORT_PENDING;
        }
        goto guarded;
    }

    clear_restart(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    /* The inverse checkpoints this child before qualifying later writes. */
    if (sys->calibration_store_lock)
        sys->calibration_store_lock(0);
    if (!CreateProcessA(wanted, NULL, NULL, NULL, FALSE, 0, NULL,
                        sys->install_dir, &startup, &child)) {
        result = PORT_FAILURE;
        goto guarded;
    }
    CloseHandle(child.hThread);

    start = GetTickCount();
    do {
        result = find_agent(sys, wanted, &agent, 0);
        if (result == PORT_OK && agent.process && agent.pid == child.dwProcessId &&
            WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT &&
            agent_window(agent.pid) && loaded_headers(&agent, guard) &&
            WaitForSingleObject(agent.process, 0) == WAIT_TIMEOUT)
            break;
        if (result == PORT_FAILURE || result == PORT_CONFLICT)
            break;
        if (agent.process) {
            CloseHandle(agent.process);
            agent.process = NULL;
        }
        result = PORT_PENDING;
        Sleep(50);
    } while (GetTickCount() - start < 5000);
    CloseHandle(child.hProcess);
guarded:
    CloseHandle(guard);
done:
    if (agent.process)
        CloseHandle(agent.process);
    return result;
}

void real_fill_restart(struct real_system *sys, struct setup_restart_port *port)
{
    port->boot = real_restart_boot;
    port->prepare_boot = sys->os_major < 6 ? real_prepare_restart_boot : NULL;
    port->verify = restart_verify;
    port->request = restart_request;
}


void real_fill_agent(struct real_system *sys, struct setup_ports *ports)
{
    ports->agent_read = read_agent;
    ports->agent_state = apply_agent;
    ports->pad_smbus = sys->family == SETUP_NT34 ? pad_smbus : NULL;
}
