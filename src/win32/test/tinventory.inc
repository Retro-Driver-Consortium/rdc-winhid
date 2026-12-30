/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../client.h"

enum mock_key { ENUM_ROOT = 1, ENUM_BUS, ENUM_DEVICE, ENUM_INSTANCE, CLASS_KEY,
                LIVE_ROOT, LIVE_NODE };
enum mock_live { LIVE_PRESENT, LIVE_ABSENT, LIVE_OPEN_FAIL, LIVE_ENUM_FAIL, LIVE_NODE_FAIL, LIVE_KEY_FAIL };
static enum mock_live live_mode;
static int system_device;
static const char *device_desc;
static const char *fixture_class, *fixture_driver, *fixture_bios;
/* The BIOS inventory values refuse to be read. */
static int fixture_bios_denied;
static int fixture_nt, fixture_nt_ports;
static DWORD long_pnp_property;
static int fail_pnp_retry, long_class_filters, long_port_values;
/* 1: no device has a class name; 2: the same, and the mouse is a keyboard. */
static int no_class_name;
static char long_inventory_value[1300];
static int acpi_order_fixture;
#define PORT_SERVICES ((HKEY)21)
#define PORT_SERVICE ((HKEY)22)
#define PORT_MAP ((HKEY)23)
static const char nt_driver[] = "{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}\\0000";
static const char nt_custom_driver[] = "{80E841CA-1A01-4BEB-B41F-1BD467C47C4D}\\0000";
static const char *fixture_legacy_bios;
#define FIXTURE_LEGACY_BIOS_KEY ((HKEY)21)
#define FIXTURE_BIOS_KEY ((HKEY)20)

static const char *class_loader, *hardware_ids, *compatible_ids;
static DWORD hardware_size, compatible_size, compatible_type;
static HKEY failed_value_key;
static const char *failed_value;
static LONG value_error, class_open_error;

static LONG mock_value_error(HKEY key, const char *name)
{
    if (key == failed_value_key && failed_value && !strcmp(name, failed_value))
        return value_error;
    return ERROR_SUCCESS;
}
static LONG WINAPI mock_start_query(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
struct cf_app app;

static int fixture_hidusb;

static LONG WINAPI mock_open(HKEY parent, LPCSTR name, DWORD options, REGSAM access, PHKEY key)
{
    (void)options;
    (void)access;
    if (parent == HKEY_LOCAL_MACHINE && !strcmp(name, "Enum")) *key = (HKEY)ENUM_ROOT;
    else if (fixture_nt_ports && parent == HKEY_LOCAL_MACHINE && !strcmp(name, CF_SERVICES))
        *key = PORT_SERVICES;
    else if (fixture_nt_ports && parent == PORT_SERVICES && !strcmp(name, "i8042prt"))
        *key = PORT_SERVICE;
    else if (fixture_nt_ports && parent == HKEY_LOCAL_MACHINE &&
             !strcmp(name, "HARDWARE\\DEVICEMAP\\PointerPort"))
        *key = PORT_MAP;
    else if (fixture_hidusb && parent == HKEY_LOCAL_MACHINE &&
             (!strcmp(name, CF_SERVICES "\\Class\\HIDClass\\0002") ||
              !strcmp(name, CF_SERVICES "\\Class\\HID\\0002")))
        *key = (HKEY)0x643;
    else if (fixture_hidusb && parent == HKEY_LOCAL_MACHINE &&
             (!strcmp(name, CF_SERVICES "\\Class\\HIDClass\\0003") ||
              !strcmp(name, CF_SERVICES "\\Class\\HID\\0003")))
        *key = (HKEY)0x644;
    else if (fixture_driver && parent == HKEY_LOCAL_MACHINE &&
             !strncmp(name, CF_SERVICES "\\Class\\", sizeof(CF_SERVICES "\\Class\\") - 1) &&
             !strcmp(name + sizeof(CF_SERVICES "\\Class\\") - 1, fixture_driver))
        *key = (HKEY)CLASS_KEY;
    else if (parent == HKEY_LOCAL_MACHINE &&
             !strcmp(name, system_device ? CF_SERVICES "\\Class\\System\\0000" :
                                           CF_SERVICES "\\Class\\Mouse\\0000"))
        *key = (HKEY)CLASS_KEY;
    else if (parent == HKEY_DYN_DATA && !strcmp(name, "Config Manager\\Enum")) {
        if (live_mode == LIVE_OPEN_FAIL) return ERROR_ACCESS_DENIED;
        *key = (HKEY)LIVE_ROOT;
    } else if (parent == (HKEY)LIVE_ROOT && !strcmp(name, "00000001")) {
        if (live_mode == LIVE_NODE_FAIL) return ERROR_ACCESS_DENIED;
        *key = (HKEY)LIVE_NODE;
    } else if ((parent == (HKEY)ENUM_ROOT && !strcmp(name, "ROOT")) ||
               (parent == (HKEY)ENUM_BUS && !strcmp(name, "*PNP0F13")) ||
               (parent == (HKEY)ENUM_DEVICE && !strcmp(name, "0000"))) {
        *key = (HKEY)((ULONG_PTR)parent + 1);
    } else return ERROR_FILE_NOT_FOUND;
    if (*key == (HKEY)CLASS_KEY && class_open_error) return class_open_error;
    return ERROR_SUCCESS;
}

static LONG WINAPI mock_enum(HKEY key, DWORD index, LPSTR name, LPDWORD len,
                             LPDWORD reserved, LPSTR cls, LPDWORD cls_size, PFILETIME stamp)
{
    const char *entry;
    (void)reserved;
    (void)cls;
    (void)cls_size;
    (void)stamp;
    if (index) return ERROR_NO_MORE_ITEMS;
    switch ((ULONG_PTR)key) {
    case (ULONG_PTR)PORT_SERVICES: entry = "i8042prt"; break;
    case ENUM_ROOT: entry = "ROOT"; break;
    case ENUM_BUS: entry = "*PNP0F13"; break;
    case ENUM_DEVICE: entry = "0000"; break;
    case LIVE_ROOT:
        if (live_mode == LIVE_ENUM_FAIL) return ERROR_ACCESS_DENIED;
        if (live_mode == LIVE_ABSENT) return ERROR_NO_MORE_ITEMS;
        entry = "00000001";
        break;
    default: return ERROR_NO_MORE_ITEMS;
    }
    *len = strlen(entry);
    strcpy(name, entry);
    return ERROR_SUCCESS;
}

static LONG WINAPI mock_close(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}

static int fixture_touch_stack, full_inventory_text;
static unsigned inventory_desc_reads;

static LONG WINAPI mock_inventory_query(HKEY key, LPCSTR name, LPDWORD reserved,
                                        LPDWORD type, LPBYTE data, LPDWORD size)
{
    const char *ids;
    DWORD n;
    LONG rc = mock_value_error(key, name);
    (void)reserved;
    /* 0x644 is a WDM-loaded class key with no NTMPDriver value. */
    if ((((fixture_touch_stack && key == (HKEY)CLASS_KEY) || key == (HKEY)0x643) &&
         (!strcmp(name, "DevLoader") || !strcmp(name, "NTMPDriver"))) ||
        (key == (HKEY)0x644 && !strcmp(name, "DevLoader"))) {
        const char *text = !strcmp(name, "DevLoader") ? "*ntkern" :
                           key == (HKEY)CLASS_KEY && fixture_touch_stack == 1 ? "RDCTOUCH.SYS" : "hidusb.sys";
        unsigned n = strlen(text) + 1;
        if (*size < n) return ERROR_MORE_DATA;
        memcpy(data, text, n);
        *size = n;
        *type = REG_SZ;
        return ERROR_SUCCESS;
    }
    if (rc != ERROR_SUCCESS) return rc;
    if (key == PORT_SERVICE && !strcmp(name, "Start")) {
        static const BYTE start[] = { 1, 0, 0, 0 };
        ids = (const char *)start;
        n = sizeof(start);
        *type = REG_DWORD;
    } else if (key == PORT_SERVICE && !strcmp(name, "Group")) {
        ids = "Pointer Port";
        n = strlen(ids) + 1;
        *type = REG_SZ;
    } else if (key == PORT_MAP && !strcmp(name, "\\Device\\PointerPort0")) {
        ids = long_port_values ? long_inventory_value :
              "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\i8042prt";
        n = strlen(ids) + 1;
        *type = REG_SZ;
    } else if (key != (HKEY)ENUM_INSTANCE || !system_device) return ERROR_FILE_NOT_FOUND;
    else if (!strcmp(name, "HardwareID")) {
        ids = hardware_ids;
        n = hardware_size;
        *type = REG_SZ;
    } else if (!strcmp(name, "CompatibleIDs")) {
        ids = compatible_ids;
        n = compatible_size;
        *type = compatible_type;
    } else return ERROR_FILE_NOT_FOUND;
    if (!ids) return ERROR_FILE_NOT_FOUND;
    if (n > *size) {
        *size = n;
        return ERROR_MORE_DATA;
    }
    if (key == PORT_MAP && long_port_values == 2) return ERROR_ACCESS_DENIED;
    if (data) memcpy(data, ids, n);
    *size = n;
    return ERROR_SUCCESS;
}

#include <setupapi.h>

static HDEVINFO WINAPI mock_pnp_open(const GUID *guid, PCSTR enumerator, HWND hwnd, DWORD flags)
{
    (void)guid;
    (void)enumerator;
    (void)hwnd;
    (void)flags;
    return (HDEVINFO)1;
}

static BOOL WINAPI mock_pnp_next(HDEVINFO set, DWORD index, PSP_DEVINFO_DATA node)
{
    static const GUID hid = { 0x745a17a0, 0x74d3, 0x11d0,
        { 0xb6, 0xfe, 0x00, 0xa0, 0xc9, 0x0f, 0x57, 0xda } };
    static const GUID mouse = { 0x4d36e96f, 0xe325, 0x11ce,
        { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
    static const GUID custom = { 0x80e841ca, 0x1a01, 0x4beb,
        { 0xb4, 0x1f, 0x1b, 0xd4, 0x67, 0xc4, 0x7c, 0x4d } };

    (void)set;
    if (index >= 2) {
        SetLastError(ERROR_NO_MORE_ITEMS);
        return FALSE;
    }
    node->DevInst = acpi_order_fixture == 2 ? index ^ 1 : index;
    node->ClassGuid = index ? mouse : fixture_nt == 2 ? custom : hid;
    if (no_class_name == 2 && index) node->ClassGuid.Data1 = 0x4d36e96b;
    return TRUE;
}

static int oversized_first_row;

static BOOL WINAPI mock_pnp_property(HDEVINFO set, PSP_DEVINFO_DATA node, DWORD id,
                                      PDWORD type, PBYTE data, DWORD size, PDWORD needed)
{
    static const char filters[] = "mouclass\0moufilter\0";
    static const char hardware[] = "ACPI\\PNP0C50\0";
    const char *value;
    DWORD n = 0;

    (void)set;
    *type = REG_SZ;
    switch (id) {
    case SPDRP_CLASS:
        if (no_class_name) {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        value = node->DevInst && !acpi_order_fixture ? "Mouse" : fixture_nt == 2 ? "ExampleClass" : "HIDClass";
        break;
    case SPDRP_DRIVER: value = fixture_nt > 1 ? nt_custom_driver : nt_driver; break;
    case 0x23:
        if (!acpi_order_fixture) {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        value = node->DevInst ? "ACPI(_SB_)#ACPI(AAAA)" : "ACPI(_SB_)#ACPI(ZZZZ)";
        break;
    case SPDRP_FRIENDLYNAME:
        value = acpi_order_fixture ? (node->DevInst ? "Zulu panel" : "Alpha panel") :
                node->DevInst ? "HID-compliant mouse" : "I2C HID Device";
        break;
    case SPDRP_SERVICE:
        if (node->DevInst) value = "mouhid";
        else {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        break;
    case SPDRP_HARDWAREID:
        value = hardware;
        n = sizeof(hardware);
        *type = REG_MULTI_SZ;
        break;
    case SPDRP_UPPERFILTERS:
        value = filters;
        n = sizeof(filters);
        *type = REG_MULTI_SZ;
        break;
    default:
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (oversized_first_row && !node->DevInst && id == SPDRP_UPPERFILTERS) {
        static char many[5000];
        unsigned i;
        for (i = 0; i + 5 < sizeof many; i += 4) memcpy(many + i, "abc", 4);
        value = many;
        n = sizeof many;
    }
    if (long_pnp_property == id) {
        value = long_inventory_value;
        n = sizeof(long_inventory_value);
    }
    if (!n) n = strlen(value) + 1;
    *needed = n;
    if (n > size) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    if (fail_pnp_retry && long_pnp_property == id) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    memcpy(data, value, n);
    return TRUE;
}

static DWORD class_filter_error;

static BOOL WINAPI mock_pnp_class_property(const GUID *guid, DWORD id, PDWORD type, PBYTE data,
                                           DWORD size, PDWORD needed, PCSTR machine, PVOID reserved)
{
    (void)guid;
    (void)id;
    (void)machine;
    (void)reserved;
    if (class_filter_error) {
        SetLastError(class_filter_error);
        return FALSE;
    }
    if (!long_class_filters) {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    *needed = sizeof(long_inventory_value);
    if (size < *needed) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    if (fail_pnp_retry) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    *type = REG_MULTI_SZ;
    memcpy(data, long_inventory_value, *needed);
    return TRUE;
}

static BOOL WINAPI mock_pnp_close(HDEVINFO set)
{
    (void)set;
    return TRUE;
}

/* The devnode status of the two readers: DN_STARTED is 8 and DN_HAS_PROBLEM
 * is 0x400. */
static DWORD fixture_live_status = 8, fixture_pnp_flags = 0x180200aUL;
static int seen_state;

static void see_state(const struct cf_seen *seen)
{
    seen_state = seen->state;
}

static DWORD WINAPI mock_pnp_status(PULONG flags, PULONG problem, DWORD inst, ULONG reserved)
{
    (void)inst;
    (void)reserved;
    *flags = fixture_pnp_flags;
    *problem = 0;
    return 0;
}

static HMODULE WINAPI mock_inventory_library(LPCSTR name)
{
    return fixture_nt && !strcmp(name, "SETUPAPI.DLL") ? (HMODULE)1 : NULL;
}

static BOOL WINAPI mock_inventory_free(HMODULE module)
{
    return module == (HMODULE)1;
}

static FARPROC WINAPI mock_inventory_proc(HMODULE module, LPCSTR name)
{
    (void)module;
    if (!strcmp(name, "SetupDiGetClassDevsA")) return (FARPROC)mock_pnp_open;
    if (!strcmp(name, "SetupDiEnumDeviceInfo")) return (FARPROC)mock_pnp_next;
    if (!strcmp(name, "SetupDiGetDeviceRegistryPropertyA")) return (FARPROC)mock_pnp_property;
    if (!strcmp(name, "SetupDiGetClassRegistryPropertyA")) return (FARPROC)mock_pnp_class_property;
    if (!strcmp(name, "SetupDiDestroyDeviceInfoList")) return (FARPROC)mock_pnp_close;
    if (!strcmp(name, "CM_Get_DevNode_Status")) return (FARPROC)mock_pnp_status;
    return NULL;
}

#define LoadLibraryA mock_inventory_library
#define FreeLibrary mock_inventory_free
#define GetProcAddress mock_inventory_proc
static LONG WINAPI mock_port_enum(HKEY key, DWORD index, LPSTR name, LPDWORD n,
                                 LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    (void)reserved;
    (void)type;
    (void)data;
    (void)size;
    if (key != PORT_MAP || index) return ERROR_NO_MORE_ITEMS;
    strcpy(name, "\\Device\\PointerPort0");
    *n = strlen(name);
    return ERROR_SUCCESS;
}

#define GlobalAlloc inventory_alloc
#define GlobalFree inventory_free
#define RegEnumValueA mock_port_enum
#define RegQueryValueExA mock_inventory_query
#define RegOpenKeyExA mock_open
#define RegEnumKeyExA mock_enum
#define RegCloseKey mock_close
/* nt_ports asks for the hosted devices' lines; hosted.c has its own test. */
#define cf_hosted_devices mock_hosted_devices
#include "../inventory.c"
#undef cf_hosted_devices
void mock_hosted_devices(struct cf_output *o)
{
    cf_text(o, "hosted lines here\r\n");
}
#undef GlobalAlloc
#undef GlobalFree
#undef RegOpenKeyExA
#undef RegEnumValueA
#undef GetProcAddress
#undef FreeLibrary
#undef LoadLibraryA
#undef RegQueryValueExA
#undef RegEnumKeyExA
#undef RegCloseKey

LONG cf_reg_text_result(HKEY key, const char *name, char *buf, DWORD len)
{
    const char *value = "";
    LONG rc = mock_value_error(key, name);
    buf[0] = 0;
    if (rc != ERROR_SUCCESS) return rc;
    if ((fixture_bios_denied == 1 &&
         (key == FIXTURE_BIOS_KEY || key == FIXTURE_LEGACY_BIOS_KEY)) ||
        (fixture_bios_denied == 2 && key == FIXTURE_BIOS_KEY && !strcmp(name, "BIOSVersion")))
        return ERROR_ACCESS_DENIED;
    if (full_inventory_text && key == (HKEY)ENUM_INSTANCE && !strcmp(name, "DeviceDesc")) {
        memset(buf, 'x', len);
        return ERROR_SUCCESS;
    }
    if (full_inventory_text && key == (HKEY)LIVE_NODE && !strcmp(name, "HardWareKey")) {
        memset(buf, 'k', len);
        return ERROR_SUCCESS;
    }
    if (key == PORT_SERVICE && !strcmp(name, "Group")) value = "Pointer Port";
    else if (key == PORT_MAP && !strcmp(name, "\\Device\\PointerPort0"))
        value = long_port_values ? long_inventory_value :
                "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\i8042prt";
    else if (key == FIXTURE_BIOS_KEY) {
        if (!strcmp(name, "SystemManufacturer")) value = "Example Computer";
        if (!strcmp(name, "SystemProductName")) value = "Example Laptop";
        if (!strcmp(name, "BIOSVersion")) value = fixture_bios;
        if (value && !*value) return ERROR_SUCCESS;
    } else if (key == FIXTURE_LEGACY_BIOS_KEY && !strcmp(name, "SystemBiosVersion")) {
        value = fixture_legacy_bios;
        if (value && !*value) return ERROR_SUCCESS;
    } else if (key == (HKEY)ENUM_INSTANCE) {
        if (!strcmp(name, "Class"))
            value = fixture_class ? fixture_class : (system_device ? "System" : "Mouse");
        if (!strcmp(name, "DeviceDesc")) {
            ++inventory_desc_reads;
            value = device_desc ? device_desc : (system_device ? "PCI controller" : "PS/2 mouse");
        }
        if (!strcmp(name, "Driver"))
            value = fixture_driver ? fixture_driver :
                    system_device ? (class_loader ? "System\\0000" : "") : "Mouse\\0000";
        if (!strcmp(name, "DevLoader")) value = "STALE.VXD";
        if (!strcmp(name, "HardwareID")) {
            DWORD type, size = len - 2;
            if (mock_inventory_query(key, name, NULL, &type, (BYTE *)buf, &size) == ERROR_SUCCESS) {
                buf[size] = buf[size + 1] = 0;
                return ERROR_SUCCESS;
            }
        }
    } else if (key == (HKEY)CLASS_KEY && !strcmp(name, "DevLoader"))
        value = class_loader ? class_loader : "RDCHID.VXD";
    else if (key == (HKEY)CLASS_KEY && fixture_driver && !strcmp(name, "UpperFilters")) {
        static const char filters[] = "mouclass\0moufilter\0";
        if (len < sizeof(filters)) return ERROR_MORE_DATA;
        memcpy(buf, filters, sizeof(filters));
        return ERROR_SUCCESS;
    }
    else if (key == (HKEY)LIVE_NODE && !strcmp(name, "HardWareKey")) {
        if (live_mode == LIVE_KEY_FAIL) return ERROR_ACCESS_DENIED;
        value = "Enum\\ROOT\\*PNP0F13\\0000";
    }
    if (!*value) return ERROR_FILE_NOT_FOUND;
    if (strlen(value) >= len) return ERROR_MORE_DATA;
    strcpy(buf, value);
    return ERROR_SUCCESS;
}

int cf_reg_text(HKEY key, const char *name, char *buf, DWORD len)
{
    return cf_reg_text_result(key, name, buf, len) == ERROR_SUCCESS;
}

static DWORD nt_test_level;

LONG cf_dword(HKEY key, const char *name, DWORD *value)
{
    LONG rc = mock_value_error(key, name);
    if (rc != ERROR_SUCCESS) return rc;
    if (key == PORT_SERVICE && !strcmp(name, "Start")) {
        *value = 1;
        return ERROR_SUCCESS;
    }
    if (key == (HKEY)CLASS_KEY && !strcmp(name, "DebugLevel")) {
        *value = nt_test_level;
        return ERROR_SUCCESS;
    }
    if (key == (HKEY)ENUM_INSTANCE && system_device && !strcmp(name, "ConfigFlags")) {
        *value = 32;
        return ERROR_SUCCESS;
    }
    if (key == (HKEY)CLASS_KEY) {
        BYTE bytes[4];
        DWORD type, size = sizeof(bytes);
        rdch_u32 number;
        LONG rc = mock_start_query(key, name, NULL, &type, bytes, &size);
        if (rc != ERROR_SUCCESS) return rc;
        if (!cf_reg_number(type, bytes, size, &number)) return ERROR_INVALID_DATA;
        *value = number;
        return ERROR_SUCCESS;
    }
    if (key != (HKEY)LIVE_NODE) return ERROR_FILE_NOT_FOUND;
    *value = !strcmp(name, "Status") ? fixture_live_status : 0;
    return ERROR_SUCCESS;
}

/* Only the NT port fixture supplies service state. */
SC_HANDLE cf_open_scm(void) { return NULL; }
void cf_close_scm(SC_HANDLE handle) { (void)handle; }
int cf_service_status(SC_HANDLE handle, const char *name, DWORD *state)
{
    (void)handle;
    if (!fixture_nt_ports || strcmp(name, "i8042prt")) return 0;
    *state = SERVICE_RUNNING;
    return 1;
}
static void test_smbus_inventory(void)
{
    static const char hw[] = "pci\\cc_0c05";
    static const char compatible[] = "PCI\\VEN_1234, PCI\\CC_0C05AF,PCI\\CC_0C01";
    static const char multi[] = "PCI\\VEN_1234\0PCI\\CC_0C05\0";
    static const char near_matches[] =
        "XPCI\\CC_0C05\0PCI\\CC_0C050\0PCI\\CC_0C050G\0PCI\\CC_0C050001\0PCI\\CC_0C06\0";
    static const struct {
        const char *hw, *compatible, *loader, *expected;
        DWORD hw_size, compatible_size, type;
    } cases[] = {
        { hw, NULL, "PLAT.VXD", " - DevLoader: PLAT.VXD", sizeof(hw), 0, REG_SZ },
        { NULL, compatible, "RDCHID.VXD", " - DevLoader: RDCHID.VXD", 0, sizeof(compatible), REG_SZ },
        { NULL, multi, NULL, "", 0, sizeof(multi), REG_MULTI_SZ },
        { NULL, near_matches, "PLAT.VXD", NULL, 0, sizeof(near_matches), REG_MULTI_SZ }
    };
    static const char *const names[] = {
        "SMBus inventory shows the PLAT DevLoader",
        "SMBus inventory shows the RDCHID DevLoader",
        "SMBus inventory shows an unbound controller",
        "SMBus inventory skips unrelated System devices"
    };
    unsigned i;
    int ok;

    app.vxd = 1;
    system_device = 1;
    live_mode = LIVE_PRESENT;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        hardware_ids = cases[i].hw;
        hardware_size = cases[i].hw_size;
        compatible_ids = cases[i].compatible;
        compatible_size = cases[i].compatible_size;
        compatible_type = cases[i].type;
        class_loader = cases[i].loader;
        ok = cf_windows_devices(&out);
        if (cases[i].expected) {
            ok = ok && strstr(output, "PCI controller - System - SMBus") &&
                 strstr(output, " - status: 00000008 - problem: 00000000") &&
                 strstr(output, " - configuration flags: 00000020") &&
                 !strstr(output, "STALE.VXD");
            if (class_loader) ok = ok && strstr(output, cases[i].expected);
            else ok = ok && !strstr(output, "DevLoader") && !strstr(output, "class driver");
        } else ok = ok && !output[0];
        check(ok, names[i]);
        if (ok) printf("PASS %s\n", names[i]);
    }
    fixture_class = "";
    class_loader = NULL;
    for (i = 0; i < 2; ++i) {
        const char *name = i ? "9x inventory finds SMBus by compatible ID without Class" :
                              "9x inventory finds SMBus by hardware ID without Class";
        hardware_ids = i ? NULL : hw;
        hardware_size = sizeof(hw);
        compatible_ids = i ? multi : NULL;
        compatible_size = sizeof(multi);
        compatible_type = REG_MULTI_SZ;
        reset();
        ok = cf_windows_devices(&out) && strstr(output, "PCI controller - SMBus") &&
             strstr(output, " - status: 00000008") && !strstr(output, "class driver");
        check(ok, name);
        if (ok) printf("PASS %s\n", name);
    }
    fixture_class = NULL;
    system_device = 0;
    hardware_ids = compatible_ids = NULL;
}

static int loader_seen;

static void see_loader(const struct cf_seen *seen)
{
    if (seen->loader && !strcmp(seen->loader, "RDCHID.VXD")) loader_seen = 1;
}

static void test_i2c_inventory(void)
{
    static const char hw[] = "*PNP0C50";
    static const char other_hw[] = "ACPI\\OTHER";
    static const char compatible[] = "ACPI\\OTHER\0ACPI\\ACPI0C50\0";
    static const char bound_hw[] = "ACPI\\PNP0C50";
    int ok;

    app.vxd = 1;
    system_device = 1;
    live_mode = LIVE_PRESENT;
    class_loader = NULL;
    fixture_class = "";
    device_desc = "Unbound touch device";
    hardware_ids = hw;
    hardware_size = sizeof(hw);
    reset();
    ok = cf_windows_devices(&out) && strstr(output, "Unbound touch device - I2C HID") &&
         strstr(output, " - status: 00000008") && !strstr(output, "class driver");
    check(ok, "9x inventory shows unbound I2C HID hardware ID without a class");
    if (ok) puts("PASS 9x inventory shows unbound I2C HID hardware ID without a class");

    fixture_class = "System";
    device_desc = "System touch device";
    hardware_ids = other_hw;
    hardware_size = sizeof(other_hw);
    compatible_ids = compatible;
    compatible_size = sizeof(compatible);
    compatible_type = REG_MULTI_SZ;
    reset();
    ok = cf_windows_devices(&out) && strstr(output, "System touch device - System - I2C HID");
    check(ok, "9x inventory shows System I2C HID compatible ID");
    if (ok) puts("PASS 9x inventory shows System I2C HID compatible ID");

    fixture_class = "HIDClass";
    fixture_driver = "HIDClass\\0000";
    device_desc = "Bound touch device";
    hardware_ids = bound_hw;
    hardware_size = sizeof(bound_hw);
    compatible_ids = NULL;
    reset();
    ok = cf_windows_devices(&out) && strstr(output, "Bound touch device - HIDClass - I2C HID") &&
         strstr(output, " - DevLoader: RDCHID.VXD");
    check(ok, "9x inventory keeps the bound I2C HID DevLoader");
    reset();
    loader_seen = 0;
    cf_device_seen = see_loader;
    ok = cf_windows_devices(&out) && loader_seen;
    cf_device_seen = NULL;
    check(ok, "9x Devices list gets the DevLoader, which names our driver");
    if (ok) puts("PASS 9x inventory keeps the bound I2C HID DevLoader");
    cf_device_seen = see_state;
    seen_state = 99;
    reset();
    ok = cf_windows_devices(&out) && seen_state == CF_WORKING;
    fixture_live_status = 0x408;
    reset();
    ok = ok && cf_windows_devices(&out) && seen_state == CF_STATE_UNKNOWN;
    cf_device_seen = NULL;
    fixture_live_status = 8;
    check(ok, "9x Devices list: a started device with a problem is not said to work");

    system_device = 0;
    fixture_class = fixture_driver = device_desc = hardware_ids = NULL;
}

static void test_windows_inventory(void)
{
    app.vxd = 1;
    reset();
    live_mode = LIVE_PRESENT;
    check(cf_windows_devices(&out) && strstr(output, "DevLoader of the PS/2 mouse: RDCHID.VXD") &&
          !strstr(output, "STALE.VXD"), "inventory reads DevLoader from the class software key");
    check(strstr(output, "status: 00000008") != NULL, "inventory matches the live node");
    reset();
    live_mode = LIVE_ABSENT;
    check(cf_windows_devices(&out) && strstr(output, "status: none"),
          "inventory distinguishes an absent live node");
    for (live_mode = LIVE_OPEN_FAIL; live_mode <= LIVE_KEY_FAIL; ++live_mode) {
        reset();
        check(!cf_windows_devices(&out) && strstr(output, "status unavailable") &&
              strstr(output, "problem unavailable") && !strstr(output, "status: none") &&
              !strstr(output, "problem: none"), "inventory propagates a live registry failure");
    }
}

static void test_inventory_registry_reads(void)
{
    static const struct {
        enum mock_key key;
        const char *value;
    } cases[] = {
        { CLASS_KEY, "DevLoader" },
        { ENUM_INSTANCE, "Class" },
        { ENUM_INSTANCE, "HardwareID" },
        { ENUM_INSTANCE, "CompatibleIDs" },
        { ENUM_INSTANCE, "Driver" },
        { ENUM_INSTANCE, "DeviceDesc" },
        { ENUM_INSTANCE, "Service" },
        { ENUM_INSTANCE, "ConfigFlags" },
        { ENUM_INSTANCE, "UpperFilters" },
        { CLASS_KEY, "UpperFilters" }
    };
    static const char incomplete[] = "Some Windows device information could not be read.\r\n";
    char name[96];
    unsigned i;
    int ok;

    app.vxd = 1;
    live_mode = LIVE_PRESENT;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        failed_value_key = (HKEY)cases[i].key;
        failed_value = cases[i].value;
        value_error = ERROR_ACCESS_DENIED;
        reset();
        ok = !cf_windows_devices(&out) && strstr(output, incomplete) != NULL;
        if (i == 1) ok = ok && !strstr(output, "PS/2 mouse");
        sprintf(name, "9x inventory marks a read failure of %s incomplete", failed_value);
        check(ok, name);
        if (ok) printf("PASS %s\n", name);

        value_error = ERROR_FILE_NOT_FOUND;
        reset();
        ok = cf_windows_devices(&out) && !strstr(output, incomplete);
        if (!i) ok = ok && !strstr(output, "DevLoader");
        sprintf(name, "9x inventory stays complete without the %s value", failed_value);
        check(ok, name);
        if (ok) printf("PASS %s\n", name);
    }
    failed_value = NULL;
    class_open_error = ERROR_ACCESS_DENIED;
    reset();
    ok = !cf_windows_devices(&out) && strstr(output, incomplete) &&
         strstr(output, " - class driver: Mouse\\0000") && !strstr(output, "DevLoader");
    class_open_error = 0;
    check(ok, "9x inventory marks an unreadable class key incomplete");
    if (ok) puts("PASS 9x inventory marks an unreadable class key incomplete");
}

static void test_nt_started_with_problem(void)
{
    int ok;

    app.vxd = 0;
    app.os.dwMajorVersion = 5;
    fixture_nt = 1;
    cf_device_seen = see_state;
    seen_state = 99;
    reset();
    ok = cf_windows_devices(&out) && seen_state == CF_WORKING;
    fixture_pnp_flags |= 0x400;
    reset();
    ok = ok && cf_windows_devices(&out) && seen_state == CF_STATE_UNKNOWN;
    cf_device_seen = NULL;
    fixture_pnp_flags = 0x180200aUL;
    fixture_nt = 0;
    check(ok, "NT Devices list: a started device with a problem is not said to work");
}

static void test_nt_inventory_long_values(void)
{
    static const char incomplete[] = "Some Windows device information could not be read.";
    static const char *const names[] = {
        "NT inventory retries a long device upper filter list",
        "NT inventory retries a long class upper filter list",
        "NT inventory retries a long friendly name",
        "NT inventory retries a long registry port mapping"
    };
    static const DWORD properties[] = { SPDRP_UPPERFILTERS, 0, SPDRP_FRIENDLYNAME, 0 };
    unsigned i;
    int ok;

    app.vxd = 0;
    for (i = 0; i < sizeof(properties) / sizeof(properties[0]); ++i) {
        memset(long_inventory_value, 'x', sizeof(long_inventory_value));
        if (i < 2) {
            memcpy(long_inventory_value + 1280, "\0lastfilter\0", 12);
            long_inventory_value[1292] = 0;
        } else if (i == 2)
            strcpy(long_inventory_value + 1280, "final device name");
        else
            strcpy(long_inventory_value + 1280, "\\lastportdriver");
        app.os.dwMajorVersion = i == 3 ? 4 : 5;
        fixture_nt = i != 3;
        fixture_nt_ports = i == 3;
        long_pnp_property = properties[i];
        long_class_filters = i == 1;
        long_port_values = i == 3;
        reset();
        ok = cf_windows_devices(&out) && !strstr(output, incomplete) &&
             strstr(output, i < 2 ? " - upper filter: lastfilter" :
                    i == 2 ? "final device name" : " - driver: lastportdriver");
        check(ok, names[i]);
        if (ok) printf("PASS %s\n", names[i]);
        if (i == 3)
            check(strstr(output, "hosted lines here") != NULL,
                  "the list of NT 3.1 to 4.0 asks for the hosted devices");

        fail_pnp_retry = 1;
        if (i == 3) long_port_values = 2;
        reset();
        ok = !cf_windows_devices(&out) && strstr(output, incomplete);
        check(ok, "NT inventory marks an unreadable value incomplete");
        if (ok) puts("PASS NT inventory marks an unreadable value incomplete");
        fail_pnp_retry = 0;
    }
    fixture_nt = 1;
    fixture_nt_ports = long_port_values = long_class_filters = 0;
    long_pnp_property = 0;
    app.os.dwMajorVersion = 5;
    {
        static const DWORD absent[] = { 0xe0000209UL, 0xe0000204UL };
        for (i = 0; i < 2; ++i) {
            class_filter_error = absent[i];
            reset();
            ok = cf_windows_devices(&out) && !strstr(output, incomplete);
            check(ok, "class filters Windows does not give are not a failed read");
            if (ok) puts("PASS class filters Windows does not give are not a failed read");
        }
        app.os.dwMajorVersion = 6;
        class_filter_error = 0xe0000209UL;
        reset();
        check(!cf_windows_devices(&out) && strstr(output, incomplete),
              "Vista and later have class filters, so a refused property is a failed read");
        app.os.dwMajorVersion = 5;
        class_filter_error = ERROR_ACCESS_DENIED;
        reset();
        check(!cf_windows_devices(&out) && strstr(output, incomplete),
              "refused class filters leave the device list incomplete");
        class_filter_error = 0;
    }
    no_class_name = 1;
    reset();
    ok = cf_windows_devices(&out) && strstr(output, "HID-compliant mouse - Mouse - ") &&
         strstr(output, "I2C HID Device - HIDClass - ");
    check(ok, "a mouse and a HID device without a class name are listed by class GUID");
    if (ok) puts("PASS a mouse and a HID device without a class name are listed by class GUID");
    no_class_name = 2;
    reset();
    ok = cf_windows_devices(&out) && strstr(output, "HID-compliant mouse - Keyboard - ") != NULL;
    check(ok, "a keyboard without a class name is listed by class GUID");
    if (ok) puts("PASS a keyboard without a class name is listed by class GUID");
    no_class_name = 0;
    oversized_first_row = 1;
    reset();
    ok = cf_windows_devices(&out);
    {
        const char *last_device = strstr(output, "HID-compliant mouse");
        const char *cut = strstr(output, "Cut at the size limit.");
        check(!ok && last_device && cut, "NT inventory continues after an oversized row");
        check(last_device && cut && cut > last_device,
              "NT inventory marks the cut after the sorted device rows");
    }
    oversized_first_row = 0;
    long_pnp_property = SPDRP_FRIENDLYNAME;
    strcpy(long_inventory_value, "First device");
    for (i = 2; i <= 3; ++i) {
        inventory_allocations = inventory_live = 0;
        inventory_fail_at = i;
        reset();
        ok = cf_windows_devices(&out);
        check(!ok && inventory_allocations > inventory_fail_at && !inventory_live &&
              (strstr(output, "HID-compliant mouse") || strstr(output, "First device")),
              "inventory allocation failure leaves an independent row and frees acquired storage");
    }
    inventory_allocations = inventory_live = 0;
    inventory_fail_at = 2;
    memset(long_inventory_value, 'x', sizeof long_inventory_value);
    strcpy(long_inventory_value + 1280, "final device name");
    reset();
    check(!cf_windows_devices(&out) && inventory_allocations > inventory_fail_at && !inventory_live &&
          strstr(output, "final device name") && strstr(output, incomplete),
          "failed property-buffer growth preserves a subsequent long inventory name");
    inventory_fail_at = 0;
    long_pnp_property = 0;
    fixture_nt = 0;
}

static void test_inventory_stack_cases(void)
{
    char text[256], ids[600], instance[CF_PATH];
    int ok = 1;

    full_inventory_text = 1;
    check(inventory_text((HKEY)ENUM_INSTANCE, "DeviceDesc", text, sizeof text, &ok) &&
          ok && text[sizeof text - 2] == 'x' && !text[sizeof text - 1],
          "9x inventory terminates a full description");
    memset(instance, 'k', sizeof instance);
    instance[sizeof instance - 1] = 0;
    live_mode = LIVE_PRESENT;
    reset();
    check(live_status(&out, (HKEY)LIVE_ROOT, instance, NULL) && strstr(output, "status: 00000008"),
          "9x live status terminates a full hardware key");
    full_inventory_text = 0;

    memset(ids, 'x', sizeof ids);
    memcpy(ids + 512 - 8, ",PNP0C50", 8);
    system_device = 1;
    compatible_ids = ids;
    compatible_type = REG_SZ;
    compatible_size = 512;
    check(registry_ids((HKEY)ENUM_INSTANCE, "CompatibleIDs", NULL, 0, &ok) == ID_I2C && ok,
          "9x registry ID scan keeps the final ID in a full local value");
    memcpy(ids + 512 - 8, "xxxxxxxx", 8);
    memcpy(ids + sizeof ids - 8, ",PNP0C50", 8);
    compatible_size = sizeof ids;
    inventory_track_ids = 1;
    check(registry_ids((HKEY)ENUM_INSTANCE, "CompatibleIDs", NULL, 0, &ok) == ID_I2C &&
          ok && inventory_id_terminated,
          "9x registry ID scan terminates a full heap value");
    inventory_track_ids = 0;
    compatible_ids = NULL;
    compatible_size = 0;
    system_device = 0;

    app.vxd = 1;
    inventory_desc_reads = 0;
    inventory_allocations = inventory_live = 0;
    inventory_fail_at = 1;
    reset();
    check(!cf_windows_devices(&out) && inventory_allocations == 1 && !inventory_live &&
          !inventory_desc_reads && !strstr(output, "PS/2 mouse"),
          "9x inventory reports failure when leaf scratch is unavailable");
    inventory_allocations = inventory_live = 0;
    app.vxd = 0;
    app.os.dwMajorVersion = 5;
    fixture_nt = 1;
    reset();
    check(!cf_windows_devices(&out) && inventory_allocations == 1 && !inventory_live &&
          !strstr(output, "HID-compliant mouse"),
          "NT inventory reports failure when row scratch is unavailable");
    inventory_fail_at = 0;
    fixture_nt = 0;
}

static void test_inventory_privacy(void)
{
    DWORD original_major = app.os.dwMajorVersion;
    int ok;
    int original_nt = fixture_nt;
    app.vxd = 0;
    app.os.dwMajorVersion = 6;
    fixture_nt = 1;
    for (acpi_order_fixture = 1; acpi_order_fixture <= 2; ++acpi_order_fixture) {
        const char *first;
        reset();
        cf_windows_devices(&out);
        first = strstr(output, "Zulu panel");
        check(first && strstr(first, "Alpha panel"), "public ACPI path sorts same-model Windows rows");
    }
    acpi_order_fixture = 0;
    app.os.dwMajorVersion = original_major;
    fixture_nt = original_nt;

    /* The report passes the device lines of NT 3.1 to 4.0 through as they are. */
    {
        static const char lines[] = "USB game pad - driver: RDCUPAD\r\n"
                                    "USB touch screen - driver: RDCTOUCH\r\n";
        reset();
        cf_private_text(&out, lines, sizeof(lines) - 1, &app.privacy);
        check(!strcmp(output, lines), "the report keeps the hosted device lines");
    }

    app.vxd = 1;
    live_mode = LIVE_PRESENT;
    device_desc = "USB\\VID_1111&PID_2222\\UniqueSerial123";
    reset();
    ok = cf_windows_devices(&out) &&
         strstr(output, "USB\\VID_1111&PID_2222\\<address or identifier> - Mouse") &&
         !strstr(output, "UniqueSerial123");
    device_desc = NULL;
    check(ok, "Windows device inventory redacts USB instance serials");
    if (ok) puts("PASS Windows device inventory redacts USB instance serials");
}
