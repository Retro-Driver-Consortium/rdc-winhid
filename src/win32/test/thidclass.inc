/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../hidclass.h"

static unsigned hid_opened, hid_closed, hid_freed, hid_destroyed, hid_arrays;
static unsigned hid_mode, hid_reverse, hid_loads, hid_unloads, hid_missing;
static unsigned hid_resolved, hid_cf3_keys, hid_cf3_services;
static unsigned hid_busy_extra, hid_busy_usb_reads, hid_busy_hid_reads;
static int hid_empty, hid_pnp_fixture, hid_tied, hid_topology;
static DWORD hid_error;
static const GUID hid_guid = {1, 2, 3, {4}};
static const char *const hid_paths[] = {
    "0PRIVATE_MOUSE", "1PRIVATE_KEYBOARD", "2PRIVATE_PEN", "3PRIVATE_CONSUMER",
    "4PRIVATE_SECURITY", "5PRIVATE_POWER", "6PRIVATE_VENDOR", "0PRIVATE_MOUSE", "7PRIVATE_P14S"
};

static void WINAPI hid_get_guid(GUID *guid) { *guid = hid_guid; }

static HDEVINFO WINAPI hid_devices(const GUID *guid, PCSTR name, HWND win, DWORD flags)
{
    if (hid_pnp_fixture && name) {
        check(!guid && !win && flags == (DIGCF_PRESENT | DIGCF_ALLCLASSES),
              "PnP index opens only a present enumerator");
        return (HDEVINFO)(!strcmp(name, "USB") ? 8 : 9);
    }
    if (guid && guid->Data1 == 0x3abf6f2d) {
        check(!name && !win && flags == (DIGCF_PRESENT | DIGCF_DEVICEINTERFACE),
              "present controller interface set");
        return (HDEVINFO)11;
    }
    check(guid && guid->Data1 == 1 && !name && !win &&
          flags == (DIGCF_PRESENT | DIGCF_DEVICEINTERFACE), "present HID interface set");
    return (HDEVINFO)7;
}

static BOOL WINAPI hid_interface(HDEVINFO set, PSP_DEVINFO_DATA node, const GUID *guid,
                                 DWORD index, PSP_DEVICE_INTERFACE_DATA iface)
{
    DWORD count = hid_topology ? 4 : hid_tied ? 2 : hid_pnp_fixture ? 9 : 8;
    if (set == (HDEVINFO)11) {
        hid_error = ERROR_NO_MORE_ITEMS;
        return FALSE;
    }
    check(set == (HDEVINFO)7 && !node && guid->Data1 == 1 && iface->cbSize == 28,
          "interface ABI and enumeration contract");
    if (hid_empty || index == count) {
        hid_error = ERROR_NO_MORE_ITEMS;
        return FALSE;
    }
    iface->Flags = hid_reverse ? count - 1 - index : index;
    return TRUE;
}

static BOOL WINAPI hid_detail(HDEVINFO set, PSP_DEVICE_INTERFACE_DATA iface,
    CF_SP_INTERFACE_DETAIL *detail, DWORD size, PDWORD needed, PSP_DEVINFO_DATA node)
{
    const char *path = hid_paths[iface->Flags];
    *needed = 4 + strlen(path) + 1;
    check(set == (HDEVINFO)7, "interface detail set");
    if (!detail) {
        check(!size && !node, "null detail size probe");
        hid_error = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    check(detail->cbSize == 5 && node->cbSize == 28 && size == *needed,
          "detail ABI and exact allocation");
    strcpy(detail->DevicePath, path);
    node->DevInst = path[0] - '0';
    return TRUE;
}

/* A hardware ID given as these bytes instead. */
static const char *hid_id_text;
static unsigned hid_whole;
static DWORD hid_id_size;

static BOOL WINAPI hid_property(HDEVINFO set, PSP_DEVINFO_DATA node, DWORD property,
                               PDWORD type, PBYTE data, DWORD cap, PDWORD size)
{
    static const char model[] = "HID\\VID_1234&PID_4321\\PRIVATE_INSTANCE\0";
    static const char p14s[] = "HID\\VID_04F3&PID_2D4A\\PRIVATE_P14S\0";
    static const char usb[] = "USB\\VID_04F3&PID_2D4A&REV_0100\0";
    static const char combined[] = "HID\\VID_0430&PID_056A\\PRIVATE_SAME_MODEL\0";
    (void)set;
    if (hid_topology && node->DevInst < 4 && property == SPDRP_HARDWAREID) {
        *size = sizeof combined;
        *type = REG_MULTI_SZ;
        memcpy(data, combined, *size);
        return TRUE;
    }
    if (node->DevInst == 7 || node->DevInst == 8) {
        if (property == SPDRP_HARDWAREID) {
            *type = REG_MULTI_SZ;
            if (node->DevInst == 7) {
                *size = sizeof p14s;
                memcpy(data, p14s, *size);
            } else {
                *size = sizeof usb;
                memcpy(data, usb, *size);
            }
            return TRUE;
        }
    }
    if (property != SPDRP_HARDWAREID) {
        hid_error = ERROR_INVALID_DATA;
        return FALSE;
    }
    check(cap == CF_PNP_BUFFER, "bounded property read");
    if (hid_whole) {
        /* Windows 98 SE: a plain string with the size of the whole buffer. */
        *type = REG_SZ;
        *size = cap;
        memset(data, hid_whole == 2 ? 'A' : 0, cap);
        if (hid_whole == 1) memcpy(data, model, strlen(model));
        return TRUE;
    }
    *type = REG_MULTI_SZ;
    *size = hid_id_text ? hid_id_size : sizeof model - (hid_mode == 7);
    memcpy(data, hid_id_text ? hid_id_text : model, *size);
    return TRUE;
}

static BOOL WINAPI hid_destroy(HDEVINFO set)
{
    check(set == (HDEVINFO)11 || set == (HDEVINFO)7 || set == (HDEVINFO)8 || set == (HDEVINFO)9, "destroy the enumerated set");
    ++hid_destroyed;
    return TRUE;
}

static HANDLE hid_open(void *context, const char *path, DWORD access, DWORD share,
                       DWORD disposition, DWORD flags, DWORD *error)
{
    (void)context;
    check(!access && share == (FILE_SHARE_READ | FILE_SHARE_WRITE) &&
          disposition == OPEN_EXISTING && !flags, "zero access HID open");
    if (hid_mode == 1 && *path == '1') {
        *error = ERROR_DEVICE_NOT_CONNECTED;
        return INVALID_HANDLE_VALUE;
    }
    ++hid_opened;
    return (HANDLE)(unsigned)(*path - '0' + 1);
}

static DWORD hid_last_error(void *context)
{
    (void)context;
    return hid_error;
}

static void hid_close(void *context, HANDLE file)
{
    (void)context;
    check(file != INVALID_HANDLE_VALUE && hid_freed > hid_closed,
          "preparsed block freed before close");
    ++hid_closed;
}

static BOOLEAN WINAPI hid_attributes(HANDLE file, CF_HIDD_ATTRIBUTES *attr)
{
    check(attr->Size == 12 && !attr->VendorID && !attr->ProductID && !attr->VersionNumber,
          "zeroed attributes and ABI Size");
    attr->VendorID = file == (HANDLE)8 ? 0x04f3 : 0x1234;
    attr->ProductID = file == (HANDLE)8 ? 0x2d4a : 0x4321;
    attr->VersionNumber = 0x0100;
    if (hid_mode == 9) attr->Size = 4;
    if (hid_topology) {
        attr->VendorID = 0x0430;
        attr->ProductID = 0x056a;
    }
    if (hid_tied) attr->VersionNumber += (USHORT)(unsigned)file;
    return TRUE;
}

static BOOLEAN WINAPI hid_preparsed(HANDLE file, CF_HID_PREPARSED *data)
{
    *data = (CF_HID_PREPARSED)file;
    return TRUE;
}

static BOOLEAN WINAPI hid_free(CF_HID_PREPARSED data)
{
    check(data != NULL, "only acquired preparsed data freed");
    ++hid_freed;
    return TRUE;
}

static LONG WINAPI hid_caps(CF_HID_PREPARSED data, CF_HIDP_CAPS *caps)
{
    static const USHORT pages[] = {1, 1, 13, 12, 0xf1d0, 0x84, 0xff00, 13};
    static const USHORT usages[] = {2, 6, 4, 1, 1, 1, 1, 4};
    unsigned index = (unsigned)data - 1;
    caps->UsagePage = hid_topology ? 13 : pages[index];
    caps->Usage = hid_topology ? 4 : hid_tied ? 2 : usages[index];
    caps->InputReportByteLength = 9;
    caps->OutputReportByteLength = 2;
    caps->FeatureReportByteLength = 3;
    caps->NumberLinkCollectionNodes = 2;
    caps->NumberInputValueCaps = 1;
    caps->NumberOutputButtonCaps = hid_mode == 6 ? 513 : 1;
    return hid_mode == 2 && index == 1 ? 0 : CF_HIDP_SUCCESS;
}

static LONG WINAPI hid_links(CF_HIDP_LINK_COLLECTION_NODE *node, PULONG n, CF_HID_PREPARSED data)
{
    ++hid_arrays;
    check(*n == 2 && ((unsigned)data <= 4 || (hid_pnp_fixture && (unsigned)data == 8)), "link capacity and privacy");
    node[0].FirstChild = 1;
    node[0].NumberOfChildren = 1;
    node[0].Collection = 1;
    node[1].LinkUsagePage = 1;
    node[1].LinkUsage = 0x30;
    if (hid_mode == 3) *n = 3;
    return CF_HIDP_SUCCESS;
}

static LONG WINAPI hid_values(ULONG type, CF_HIDP_VALUE_CAPS *cap, PUSHORT n, CF_HID_PREPARSED data)
{
    ++hid_arrays;
    check(!type && *n == 1 && ((unsigned)data <= 4 || (hid_pnp_fixture && (unsigned)data == 8)), "value capacity, type and privacy");
    cap->UsagePage = 1;
    cap->ReportID = 2;
    cap->LinkCollection = 1;
    cap->IsRange = 1;
    cap->Usage.Range.UsageMin = 0x30;
    cap->Usage.Range.UsageMax = 0x31;
    cap->LogicalMin = -127;
    cap->LogicalMax = 127;
    cap->PhysicalMin = -10;
    cap->PhysicalMax = 10;
    cap->UnitsExp = 15;
    cap->BitSize = 8;
    cap->ReportCount = 2;
    if (hid_mode == 4) *n = 2;
    return CF_HIDP_SUCCESS;
}

static LONG WINAPI hid_buttons(ULONG type, CF_HIDP_BUTTON_CAPS *cap, PUSHORT n, CF_HID_PREPARSED data)
{
    ++hid_arrays;
    check(type == 1 && *n == 1 && ((unsigned)data <= 4 || (hid_pnp_fixture && (unsigned)data == 8)), "button capacity, type and privacy");
    cap->UsagePage = 9;
    cap->ReportID = 3;
    cap->LinkCollection = 1;
    cap->IsRange = 1;
    cap->Usage.Range.UsageMin = 1;
    cap->Usage.Range.UsageMax = 5;
    if (hid_mode == 5) *n = 2;
    return CF_HIDP_SUCCESS;
}

enum hid_group_reply {GROUP_ZERO, GROUP_AT, GROUP_OVER, GROUP_FAILED, GROUP_EXTRA, GROUP_INVALID, GROUP_COMPETE};
static enum hid_group_reply group_reply;
static unsigned group_target, group_calls, group_seen;

static unsigned group_size(unsigned group)
{
    unsigned cap = group ? 512 : 256;
    if (group_reply == GROUP_COMPETE && group) return group <= 2 ? 300 : group <= 4 ? 213 : 212;
    if (group != group_target) {
        if ((group_reply == GROUP_AT || group_reply == GROUP_OVER) && group && group_target &&
            (group & 1) == (group_target & 1)) return 0;
        return 1;
    }
    if (group_reply == GROUP_ZERO) return 0;
    if (group_reply == GROUP_AT) return cap;
    if (group_reply == GROUP_OVER) return cap + 1;
    return 1;
}

static LONG WINAPI group_caps(CF_HID_PREPARSED data, CF_HIDP_CAPS *caps)
{
    LONG status = hid_caps(data, caps);
    if ((unsigned)data != 1) return status;
    caps->NumberLinkCollectionNodes = (USHORT)group_size(0);
    caps->NumberInputValueCaps = (USHORT)group_size(1);
    caps->NumberInputButtonCaps = (USHORT)group_size(2);
    caps->NumberOutputValueCaps = (USHORT)group_size(3);
    caps->NumberOutputButtonCaps = (USHORT)group_size(4);
    caps->NumberFeatureValueCaps = (USHORT)group_size(5);
    caps->NumberFeatureButtonCaps = (USHORT)group_size(6);
    return status;
}

static LONG group_result(unsigned group, unsigned count)
{
    check(count == group_size(group), "HID group receives its exact allocated count");
    group_seen |= 1U << group;
    if (group != group_target) return CF_HIDP_SUCCESS;
    ++group_calls;
    return group_reply == GROUP_FAILED ? 0 : CF_HIDP_SUCCESS;
}

static LONG WINAPI group_links(CF_HIDP_LINK_COLLECTION_NODE *nodes, PULONG count, CF_HID_PREPARSED data)
{
    LONG status;
    if ((unsigned)data != 1) return hid_links(nodes, count, data);
    status = group_result(0, *count);
    if (group_target == 0 && group_reply == GROUP_EXTRA) ++*count;
    if (group_target == 0 && group_reply == GROUP_INVALID) nodes[0].Parent = (USHORT)*count;
    return status;
}

static LONG WINAPI group_values(ULONG type, CF_HIDP_VALUE_CAPS *caps, PUSHORT count, CF_HID_PREPARSED data)
{
    LONG status;
    unsigned group = (unsigned)type * 2 + 1;
    if ((unsigned)data != 1) return hid_values(type, caps, count, data);
    status = group_result(group, *count);
    if (group_target == group && group_reply == GROUP_EXTRA) ++*count;
    if (group_target == group && group_reply == GROUP_INVALID) caps[0].LinkCollection = 2;
    return status;
}

static LONG WINAPI group_buttons(ULONG type, CF_HIDP_BUTTON_CAPS *caps, PUSHORT count, CF_HID_PREPARSED data)
{
    LONG status;
    unsigned group = (unsigned)type * 2 + 2;
    if ((unsigned)data != 1) return hid_buttons(type, caps, count, data);
    status = group_result(group, *count);
    if (group_target == group && group_reply == GROUP_EXTRA) ++*count;
    if (group_target == group && group_reply == GROUP_INVALID) caps[0].LinkCollection = 2;
    return status;
}

static void test_hid_groups(const struct cf_readers *base, struct cf_hid_fact *facts)
{
    static const char *const groups[] = {
        "Link collections", "Input value capabilities", "Input button capabilities",
        "Output value capabilities", "Output button capabilities",
        "Feature value capabilities", "Feature button capabilities"
    };
    struct cf_readers r = *base;
    struct cf_read_budget budget;
    unsigned count;
    char line[80];
    int ok;

    r.hid.caps = group_caps;
    r.hid.links = group_links;
    r.hid.values = group_values;
    r.hid.buttons = group_buttons;
    for (group_target = 0; group_target < sizeof groups / sizeof groups[0]; ++group_target)
        for (group_reply = GROUP_ZERO; group_reply <= GROUP_INVALID; ++group_reply) {
            group_calls = 0;
            hid_opened = hid_closed = hid_freed = hid_destroyed = 0;
            memset(&budget, 0, sizeof budget);
            reset();
            ok = cf_hid_report(&out, &r, &budget, facts, &count, NULL, NULL);
            if (group_reply <= GROUP_AT)
                sprintf(line, "%s: %u\r\n", groups[group_target], group_size(group_target));
            else sprintf(line, "%s: unavailable\r\n", groups[group_target]);
            check(ok == (group_reply <= GROUP_AT) && strstr(output, line) &&
                  group_calls == (unsigned)(group_reply != GROUP_ZERO && group_reply != GROUP_OVER),
                  line);
            check(strstr(output, (group_target && !(group_target & 1)) ? "Feature value capabilities: 1\r\n" :
                  "Feature button capabilities: 1\r\n") && hid_opened == hid_closed &&
                  hid_freed == hid_closed && hid_destroyed == 1,
                  "independent HID capability groups and cleanup survive group rejection");
        }
    group_reply = GROUP_COMPETE;
    group_seen = 0;
    memset(&budget, 0, sizeof budget);
    reset();
    check(!cf_hid_report(&out, &r, &budget, facts, &count, NULL, NULL) &&
          group_seen == 0x67 && strstr(output, "Input value capabilities: 300\r\n") &&
          strstr(output, "Input button capabilities: 300\r\n") &&
          strstr(output, "Output value capabilities: unavailable\r\n") &&
          strstr(output, "Output button capabilities: unavailable\r\n") &&
          strstr(output, "Feature value capabilities: 212\r\n") &&
          strstr(output, "Feature button capabilities: 212\r\n"),
          "over-budget output capability groups leave room for the exact feature groups");
}

static HMODULE WINAPI hid_load(LPCSTR name)
{
    ++hid_loads;
    if (!strcmp(name, "HID.DLL")) return (HMODULE)1;
    if (!strcmp(name, "SETUPAPI.DLL")) return (HMODULE)2;
    if (!strcmp(name, "CFGMGR32.DLL")) return (HMODULE)3;
    return NULL;
}

static BOOL WINAPI hid_unload(HMODULE module)
{
    check((unsigned)module >= 1 && (unsigned)module <= 3 &&
          !(hid_unloads & (1U << (unsigned)module)), "module unloaded once");
    hid_unloads |= 1U << (unsigned)module;
    return TRUE;
}

static ULONG WINAPI hid_cm_parent(PULONG parent, ULONG node, ULONG flags)
{
    (void)flags;
    if (hid_pnp_fixture && (node == 12 || node == 13)) {
        *parent = node == 13 ? 12 : 9;
        return 0;
    }
    if (!hid_pnp_fixture || node < 7 || node >= 10) return 1;
    *parent = node + 1;
    return 0;
}

static ULONG WINAPI hid_cm_child(PULONG child, ULONG node, ULONG flags)
{
    (void)flags;
    if (node != 8 && node != 12) return 0x0d;
    *child = node == 8 ? 7 : 13;
    return 0;
}

static ULONG WINAPI hid_cm_sibling(PULONG child, ULONG node, ULONG flags)
{
    (void)child;
    (void)node;
    (void)flags;
    return 0x0d;
}

static ULONG WINAPI hid_setup_parent(PULONG parent, ULONG node, ULONG flags)
{
    return hid_cm_parent(parent, node, flags);
}

static BOOL WINAPI hid_pnp_next(HDEVINFO set, DWORD index, PSP_DEVINFO_DATA node)
{
    unsigned usb = set == (HDEVINFO)8;
    unsigned real = usb ? 3 : 1;
    check((usb || set == (HDEVINFO)9) && node->cbSize == 28, "PnP node enumeration ABI");
    if (hid_busy_extra) {
        if (usb) ++hid_busy_usb_reads;
        else ++hid_busy_hid_reads;
    }
    if (index >= real + hid_busy_extra) {
        hid_error = ERROR_NO_MORE_ITEMS;
        return FALSE;
    }
    if (index >= real) node->DevInst = (usb ? 100 : 200) + index;
    else node->DevInst = usb ? (index ? 11 + index : 8) : 7;
    return TRUE;
}

static ULONG WINAPI hid_cm_id(ULONG node, PCHAR id, ULONG cap, ULONG flags)
{
    static const char *const ids[] = {"HID\\VID_04F3&PID_2D4A\\PRIVATE_HID",
        "USB\\VID_04F3&PID_2D4A\\PRIVATE_USB", "USB\\ROOT_HUB20\\PRIVATE_ROOT",
        "PCI\\VEN_1234&DEV_5678\\PRIVATE_PCI"};
    (void)flags;
    check(cap == CF_PNP_BUFFER, "bounded CM node identifier");
    if (node == 12 || node == 13) {
        strcpy(id, node == 12 ? "USB\\VID_0430&PID_056A\\PRIVATE_CF3" :
                               "USB\\VID_0430&PID_056A&MI_02\\PRIVATE_HIDUSB");
        return 0;
    }
    if (node < 7 || node > 10) return 1;
    strcpy(id, ids[node - 7]);
    return 0;
}

static ULONG WINAPI hid_cm_property(ULONG node, ULONG property, PULONG type, void *data,
                                   PULONG size, ULONG flags)
{
    const char *text = NULL;
    ULONG n;
    static const char pci[] = "PCI\\VEN_1234&DEV_5678\0";
    static const char hid[] = "USB\\Class_03\0";
    (void)flags;
    if ((node == 10 && property == 2) || (node == 12 && property == 3)) {
        n = node == 10 ? sizeof pci : sizeof hid;
        if (*size < n) return 1;
        memcpy(data, node == 10 ? pci : hid, n);
        *size = n;
        *type = REG_MULTI_SZ;
        return 0;
    }
    if (node == 12 && property == 10) {
        ++hid_cf3_keys;
        text = "PRIVATE_CF3_KEY";
    }
    if (node == 13 && property == 5) {
        ++hid_cf3_services;
        text = "HidUsb";
    }
    if (node == 12 && property == 14) text = "port_#0001.hub_#0001";
    if (node == 8 && property == 10) text = "PRIVATE_KEY";
    if (node == 8 && property == 5) text = "RDCTOUCH";
    if (node == 8 && property == 14) text = "port_#0003.hub_#0001";
    if (node == 10 && property == 5) text = "usbehci";
    if (text) {
        n = strlen(text) + 1;
        if (n > *size) return 1;
        memcpy(data, text, n);
        *size = n;
        *type = REG_SZ;
        return 0;
    }
    if (node == 10 && (property == 22 || property == 29) && *size == sizeof(ULONG)) {
        *(PULONG)data = property == 22 ? 0 : 0x00030001UL;
        *type = REG_DWORD;
        return 0;
    }
    return 1;
}

static ULONG WINAPI hid_setup_id(ULONG node, PCHAR id, ULONG cap, ULONG flags)
{
    return hid_cm_id(node, id, cap, flags);
}

static ULONG WINAPI hid_setup_property(ULONG node, ULONG property, PULONG type, void *data,
                                      PULONG size, ULONG flags)
{
    return hid_cm_property(node, property, type, data, size, flags);
}

static FARPROC WINAPI hid_resolve(HMODULE module, LPCSTR name)
{
    static const struct { const char *name; unsigned module; FARPROC proc; } exports[] = {
        {"HidD_GetHidGuid", 1, (FARPROC)hid_get_guid},
        {"HidD_GetAttributes", 1, (FARPROC)hid_attributes},
        {"HidD_GetPreparsedData", 1, (FARPROC)hid_preparsed},
        {"HidD_FreePreparsedData", 1, (FARPROC)hid_free},
        {"HidP_GetCaps", 1, (FARPROC)hid_caps},
        {"HidP_GetLinkCollectionNodes", 1, (FARPROC)hid_links},
        {"HidP_GetValueCaps", 1, (FARPROC)hid_values},
        {"HidP_GetButtonCaps", 1, (FARPROC)hid_buttons},
        {"SetupDiGetClassDevsA", 2, (FARPROC)hid_devices},
        {"SetupDiEnumDeviceInterfaces", 2, (FARPROC)hid_interface},
        {"SetupDiGetDeviceInterfaceDetailA", 2, (FARPROC)hid_detail},
        {"SetupDiGetDeviceRegistryPropertyA", 2, (FARPROC)hid_property},
        {"SetupDiDestroyDeviceInfoList", 2, (FARPROC)hid_destroy}
    };
    unsigned i;
    ++hid_resolved;
    if (hid_pnp_fixture && (unsigned)module == 2 && !strcmp(name, "SetupDiEnumDeviceInfo"))
        return (FARPROC)hid_pnp_next;
    if (hid_missing != 15) {
        int cm = (unsigned)module == 3 && hid_missing != 14;
        int setup = (unsigned)module == 2;
        if (!strcmp(name, "CM_Get_Device_IDA")) {
            if (cm) return (FARPROC)hid_cm_id;
            if (setup) return (FARPROC)hid_setup_id;
        }
        if (!strcmp(name, "CM_Get_DevNode_Registry_PropertyA")) {
            if (cm) return (FARPROC)hid_cm_property;
            if (setup) return (FARPROC)hid_setup_property;
        }
        if (cm || setup) {
            if (!strcmp(name, "CM_Get_Child")) return (FARPROC)hid_cm_child;
            if (!strcmp(name, "CM_Get_Sibling")) return (FARPROC)hid_cm_sibling;
        }
        if (!strcmp(name, "CM_Get_Parent")) {
            if (cm) return (FARPROC)hid_cm_parent;
            if (setup) return (FARPROC)hid_setup_parent;
        }
    }
    for (i = 0; i < sizeof exports / sizeof exports[0]; ++i)
        if (exports[i].module == (unsigned)module && !strcmp(name, exports[i].name))
            return hid_missing == i + 1 ? NULL : exports[i].proc;
    return NULL;
}

struct hid_cap_fixture {
    const struct cf_readers *readers;
    struct cf_hid_fact *facts;
    unsigned room;
    int collect_detail;
};

static int hid_capped_write(void *context, const void *bytes, unsigned size)
{
    const struct hid_cap_fixture *f = context;
    if (f->collect_detail) return collect(NULL, bytes, size);
    return 1;
}

static int hid_capped_part(void *context, enum cf_reader part, struct cf_output *o)
{
    static const char pad[] = "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx";
    struct hid_cap_fixture *f = context;
    struct cf_read_budget budget;
    unsigned count, room;
    int result;
    if (part != CF_READ_DETAIL) return 1;
    while ((room = cf_output_room(o)) > f->room + sizeof pad + 4)
        cf_text(o, pad);
    cf_text(o, "\r\n");
    f->collect_detail = 1;
    memset(&budget, 0, sizeof budget);
    result = cf_hid_report(o, f->readers, &budget, f->facts, &count, NULL, NULL);
    f->collect_detail = 0;
    return result;
}

static int hid_capped_flush(void *context)
{
    (void)context;
    return 1;
}

static unsigned hid_row_allocations;
static unsigned hid_path_allocations;

static int hid_row_failure(void *context, enum cf_r4_allocation site)
{
    (void)context;
    return site == CF_R4_ALLOC_HID_ROW && ++hid_row_allocations == 2;
}

static int hid_path_failure(void *context, enum cf_r4_allocation site)
{
    (void)context;
    return site == CF_R4_ALLOC_HID_PATH && ++hid_path_allocations == 2;
}

static void test_hid_tied(const struct cf_readers *base, struct cf_hid_fact *facts)
{
    struct cf_readers r = *base;
    struct cf_read_budget budget;
    struct hid_cap_fixture cap;
    struct cf_output bounded = {hid_capped_write, NULL, 0};
    unsigned count, calls, order;
    bounded.context = &cap;
    hid_tied = 1;
    hid_opened = hid_closed = hid_freed = hid_destroyed = 0;
    memset(&budget, 0, sizeof budget);
    reset();
    check(cf_hid_report(&out, &r, &budget, facts, &count, NULL, NULL) && count == 2 &&
          strstr(output, "HID version: 0101") && strstr(output, "HID version: 0102"),
          "both tied HID rows are visible with room for the group");
    cap.readers = &r;
    cap.facts = facts;
    cap.room = used - 160;
    cap.collect_detail = 0;
    calls = budget.calls;
    for (order = 0; order < 2; ++order) {
        hid_reverse = order;
        r.allocation_fails = hid_row_failure;
        hid_row_allocations = hid_opened = hid_closed = hid_freed = hid_destroyed = 0;
        memset(&budget, 0, sizeof budget);
        reset();
        check(!cf_hid_report(&out, &r, &budget, facts, &count, NULL, NULL) && count == 2 &&
              hid_row_allocations == 2 && hid_opened == hid_closed && hid_closed == hid_freed &&
              hid_destroyed == 1 && !strstr(output, "Hardware ID:"),
              "allocation failure rolls back the tied HID group in either order");
        r.allocation_fails = hid_path_failure;
        hid_path_allocations = hid_opened = hid_closed = hid_freed = hid_destroyed = 0;
        memset(&budget, 0, sizeof budget);
        reset();
        check(!cf_hid_report(&out, &r, &budget, facts, &count, NULL, NULL) && count == 1 &&
              hid_path_allocations == 2 && hid_opened == hid_closed && hid_closed == hid_freed &&
              hid_destroyed == 1 && !strstr(output, "Hardware ID:"),
              "an unread HID path withholds potentially tied rows in either order");
        r.allocation_fails = NULL;
        memset(&budget, 0, sizeof budget);
        budget.calls = CF_READ_RESERVE - calls + 2;
        reset();
        check(!cf_hid_report(&out, &r, &budget, facts, &count, NULL, NULL) &&
              strstr(output, "Stopped at the read limit.") && !strstr(output, "Hardware ID:"),
              "a capability read cut withholds both tied HID rows in either order");
        reset();
        check(cf_report(&bounded, hid_capped_part, hid_capped_flush, &cap) == CF_INCOMPLETE &&
              strstr(output, RDCH_OUT_CUT_NOTE) && !strstr(output, "Hardware ID:"),
              "a wrapped sink cut withholds both tied HID rows in either order");
    }
    hid_tied = hid_reverse = 0;
}

static void test_hid_class(void)
{
    static const struct cf_loader loader = {hid_load, hid_resolve, hid_unload};
    static struct cf_hid_fact facts[CF_HID_LIMIT];
    static char first[sizeof output];
    static const char *const omissions[] = {
        "HID collection status: changed while read", "1 (usage unknown)",
        "Link collections: unavailable", "Input value capabilities: unavailable",
        "Output button capabilities: unavailable", "Output button capabilities: unavailable",
        "Hardware ID: <unreadable>"
    };
    struct cf_readers readers;
    struct cf_read_budget budget;
    unsigned count, i;
    int ok;
    char id[256], location[21];

    hid_empty = 0;
    check(cf_hid_system(1, 4, 10) && cf_hid_system(0, 5, 0) &&
          cf_hid_system(0, 6, 1) && !cf_hid_system(1, 4, 0) &&
          !cf_hid_system(0, 4, 0) && !cf_hid_system(0, 6, 2), "HID OS gates");
    for (i = 0; i <= 15; ++i) {
        hid_missing = i;
        hid_loads = hid_unloads = hid_resolved = 0;
        cf_r4_bind(&readers, &loader);
        check(cf_r4_has_hid(&readers) == (i == 0 || i >= 14), "required HID exports");
        check(readers.pnp.parent == (i == 15 ? NULL : i == 14 ? hid_setup_parent : hid_cm_parent),
              "CM parent priority and optional export fallback");
        check(readers.pnp.id == (i == 15 ? NULL : i == 14 ? hid_setup_id : hid_cm_id),
              "CM device ID priority and optional export fallback");
        check(readers.pnp.cm_property ==
              (i == 15 ? NULL : i == 14 ? hid_setup_property : hid_cm_property),
              "CM property priority and optional export fallback");
        check(hid_loads == 3 && hid_resolved >= 13, "runtime module and export ledger");
        cf_r4_unbind(&readers, &loader);
        check(hid_unloads == 14, "runtime library cleanup ledger");
    }
    hid_missing = hid_unloads = 0;
    cf_r4_bind(&readers, &loader);
    readers.io.open = hid_open;
    readers.io.close = hid_close;
    readers.io.error = hid_last_error;
    for (i = 0; i < 10; ++i) {
        hid_mode = i == 8 ? 0 : i;
        hid_reverse = i == 8;
        hid_opened = hid_closed = hid_freed = hid_destroyed = hid_arrays = 0;
        count = 0;
        memset(&budget, 0, sizeof budget);
        reset();
        readers.nt = hid_mode == 7;
        ok = cf_hid_report(&out, &readers, &budget, facts, &count, NULL, NULL);
        check(count == (hid_mode == 1 ? 6U : 7U) && hid_opened == count &&
              hid_opened == hid_closed && hid_freed == hid_closed && hid_destroyed == 1,
              "distinct HID paths and balanced acquisition ledger");
        check(!strstr(output, "PRIVATE_") && !strstr(output, "Bit offset"),
              "HID class privacy and no fabricated offsets");
        if (hid_mode == 9) {
            check(!ok && !facts[0].attributes && !strstr(output, "HID VID: 1234"),
                  "successful attribute call with wrong returned Size is rejected");
            continue;
        }
        if (hid_mode) {
            if (hid_mode == 3)
                check(strstr(output, "Input value capabilities: unavailable") &&
                      !strstr(output, "usages 0030h..0031h"),
                      "value capabilities cannot reference rejected links");
            check(!ok && strstr(output, omissions[hid_mode - 1]), omissions[hid_mode - 1]);
            continue;
        }
        check(ok && hid_arrays == 12 && strstr(output, "Input report length: 9 bytes") &&
              strstr(output, "Link collection 1: parent 0, type 0") &&
              strstr(output, "usages 0030h..0031h") && strstr(output, "Logical -127..127") &&
              strstr(output, "usages 0001h..0005h") &&
              strstr(output, "Feature button capabilities: 0") &&
              strstr(output, "3 other HID collections"), "listed and withheld HID capabilities");
        if (i == 0) strcpy(first, output);
        else check(!strcmp(first, output), "shuffled HID interfaces match every byte");
    }
    hid_mode = 7;
    hid_reverse = 0;
    readers.nt = 0;
    count = 0;
    memset(&budget, 0, sizeof budget);
    reset();
    ok = cf_hid_report(&out, &readers, &budget, facts, &count, NULL, NULL);
    check(ok && strstr(output, "Hardware ID: HID\\VID_1234&PID_4321\r\n") &&
          !strstr(output, "PRIVATE_"), "Windows 98 reads a hardware ID given as one string");
    {
        static const struct {
            const char *bytes;
            DWORD size;
            int read;
            const char *name;
        } forms[] = {
            { "HID\\VID_1234&PID_4321\\PRIVATE_A,HID\\VID_1234", 45, 1,
              "Windows 98 takes the first of a comma separated list" },
            { "HID\\VID_1234", 4, 0, "a cut hardware ID stays a failed read" },
            { "HID\\VID_1234\0HID\\X", 19, 0, "two strings without an end are a failed read" },
            { "HID\\VID 1234\1", 14, 0, "an ID with other characters is a failed read" }
        };
        unsigned f;

        for (f = 0; f < sizeof forms / sizeof forms[0]; ++f) {
            hid_id_text = forms[f].bytes;
            hid_id_size = forms[f].size;
            count = 0;
            memset(&budget, 0, sizeof budget);
            reset();
            ok = cf_hid_report(&out, &readers, &budget, facts, &count, NULL, NULL);
            check(ok == forms[f].read && !strstr(output, "PRIVATE_"), forms[f].name);
        }
        hid_id_text = NULL;
    }
    for (hid_whole = 1; hid_whole <= 2; ++hid_whole) {
        count = 0;
        memset(&budget, 0, sizeof budget);
        reset();
        ok = cf_hid_report(&out, &readers, &budget, facts, &count, NULL, NULL);
        if (hid_whole == 1)
            check(ok && strstr(output, "Hardware ID: HID\\VID_1234&PID_4321\r\n") &&
                  !strstr(output, "PRIVATE_"),
                  "a hardware ID sized as the whole buffer is read to its end");
        else
            check(!ok && strstr(output, "Hardware ID: <unreadable>"),
                  "a buffer with no terminator is a failed read");
    }
    hid_whole = 0;
    check(cf_r4_model_id(id, "USB\\VID_1234\\PRIVATE\0", 22, REG_MULTI_SZ) &&
          !strcmp(id, "USB\\VID_1234"), "discard instance portion of model ID");
    check(cf_r4_location(location, "port_#0002.hub_#0001", 21) &&
          !strcmp(location, "Port_#0002.Hub_#0001") &&
          !cf_r4_location(location, "Port_#000x.Hub_#0001", 21), "strict USB location");
    memset(&budget, 0, sizeof budget);
    budget.calls = CF_READ_RESERVE - 1;
    check(cf_r4_charge(&budget, 0, 0) && !cf_r4_charge(&budget, 0, 0) &&
          budget.early_cut && cf_r4_charge(&budget, 1, CF_READ_BYTES) &&
          !cf_r4_charge(&budget, 1, 1) && budget.cut, "shared calls and descriptor limits");
    memset(&budget, 0, sizeof budget);
    check(cf_r4_descriptor_work(&budget, CF_READ_BYTES - 1) &&
          cf_r4_descriptor_work(&budget, 1) &&
          !cf_r4_descriptor_work(&budget, 1) && budget.cut && !budget.calls,
          "descriptor passes spend bytes without spending external read calls");
    memset(&budget, 0, sizeof budget);
    budget.calls = CF_READ_RESERVE - 1;
    reset();
    check(!cf_hid_report(&out, &readers, &budget, facts, &count, NULL, NULL),
          "the HID scan stops before the part 4 reserve");
    check(strstr(output, "Stopped at the read limit.") && !count &&
          budget.calls == CF_READ_RESERVE && budget.early_cut,
          "detail names the exhausted read share without probing");
    hid_mode = hid_reverse = 0;
    test_hid_groups(&readers, facts);
    test_hid_tied(&readers, facts);
    cf_r4_unbind(&readers, &loader);
}

static void test_r4_ancestry_cache(void)
{
    static const struct cf_loader loader = {hid_load, hid_resolve, hid_unload};
    struct cf_pnp_index index;
    struct cf_readers readers;
    struct cf_read_budget budget;
    struct cf_usb_node node;
    char scratch[CF_PNP_BUFFER];
    DWORD calls;

    hid_pnp_fixture = 1;
    hid_unloads = 0;
    memset(&index, 0, sizeof index);
    memset(&budget, 0, sizeof budget);
    cf_r4_bind(&readers, &loader);
    readers.nt = 1;
    readers.index = &index;
    cf_r4_ancestry(&readers, &budget, 0, 1, 7, &node, scratch);
    calls = budget.calls;
    check(calls && node.physical_known && node.physical == 8 && node.route.depth == 1 &&
          node.route.ports[0] == 3 && node.route.pci_address && node.route.bus == 0,
          "bounded HID ancestry proves physical node, port and zero PCI bus");
    cf_r4_ancestry(&readers, &budget, 0, 1, 7, &node, scratch);
    check(budget.calls == calls && node.physical == 8,
          "repeated early join reuses evidence within the report");
    cf_r4_ancestry(&readers, &budget, 1, 1, 7, &node, scratch);
    check(budget.calls > calls && node.physical == 8,
          "hub reads can recheck ancestry without stale cache evidence");
    cf_r4_free_index(&index, &readers);
    cf_r4_unbind(&readers, &loader);
    hid_pnp_fixture = 0;
}


static unsigned bound_nodes, bound_node_reads, bound_sets_closed, bound_parents;

static HDEVINFO WINAPI bound_pnp_devices(const GUID *guid, PCSTR enumerator, HWND window, DWORD flags)
{
    check(!guid && !window && flags == (DIGCF_PRESENT | DIGCF_ALLCLASSES),
          "bounded PnP index reads only present enumerator nodes");
    if (!strcmp(enumerator, "USB")) return (HDEVINFO)51;
    check(!strcmp(enumerator, "HID"), "unrelated enumerators do not consume index slots");
    return (HDEVINFO)52;
}

static BOOL WINAPI bound_pnp_node(HDEVINFO set, DWORD item, PSP_DEVINFO_DATA result)
{
    check((set == (HDEVINFO)51 || set == (HDEVINFO)52) && result->cbSize == 28,
          "bounded PnP enumeration uses the node ABI");
    ++bound_node_reads;
    if (!item && set == (HDEVINFO)52) {
        result->DevInst = 1;
        return TRUE;
    }
    if (set == (HDEVINFO)51 && item < bound_nodes) {
        result->DevInst = item + 1;
        return TRUE;
    }
    hid_error = ERROR_NO_MORE_ITEMS;
    return FALSE;
}

static BOOL WINAPI bound_pnp_destroy(HDEVINFO set)
{
    check(set == (HDEVINFO)51 || set == (HDEVINFO)52, "bounded PnP cleanup closes an acquired set");
    ++bound_sets_closed;
    return TRUE;
}

static ULONG WINAPI bound_parent(PULONG parent, ULONG node, ULONG flags)
{
    check(!flags, "bounded ancestry uses the default parent lookup");
    ++bound_parents;
    *parent = !bound_nodes ? (node == 1 ? 2 : 1) : node + 1;
    return 0;
}

static ULONG WINAPI bound_id(ULONG node, PCHAR id, ULONG size, ULONG flags)
{
    check(!flags && size == CF_PNP_BUFFER, "bounded ancestry uses the fixed ID buffer");
    strcpy(id, node == bound_nodes ? "PCI\\VEN_1234&DEV_5678\\PRIVATE_ID" : "USB\\ROOT_HUB\\PRIVATE_ROOT");
    return 0;
}

static ULONG WINAPI bound_pci_property(ULONG node, ULONG property, PULONG type,
                                       void *out, PULONG n, ULONG flags)
{
    static const char model[] = "PCI\\VEN_1234&DEV_5678\0";
    if (flags || node != bound_nodes || property != 2 || *n < sizeof model) return 1;
    *type = REG_MULTI_SZ;
    *n = sizeof model;
    memcpy(out, model, *n);
    return 0;
}

static void test_r4_pnp_limits(void)
{
    struct cf_pnp_index index;
    struct cf_read_budget budget;
    struct cf_readers r;
    struct cf_usb_node node;
    char scratch[CF_PNP_BUFFER];
    unsigned over;
    int ok;

    memset(&r, 0, sizeof r);
    r.pnp.devices = bound_pnp_devices;
    r.pnp.node = bound_pnp_node;
    r.pnp.destroy = bound_pnp_destroy;
    r.io.error = hid_last_error;
    r.pnp.parent = bound_parent;
    r.pnp.id = bound_id;
    r.pnp.cm_property = bound_pci_property;
    for (over = 0; over <= 1; ++over) {
        memset(&index, 0, sizeof index);
        memset(&budget, 0, sizeof budget);
        bound_nodes = CF_PNP_MAX_NODES + over;
        bound_node_reads = bound_sets_closed = 0;
        ok = cf_r4_pnp_index(&index, &r, &budget, 1);
        check(ok == !over && index.count == CF_PNP_MAX_NODES &&
              bound_node_reads == CF_PNP_MAX_NODES + (over ? 1 : 3),
              "PnP capacity counts distinct nodes and stops on the first extra node");
        cf_r4_free_index(&index, &r);
        check(bound_sets_closed == (over ? 1U : 2U), "PnP index frees acquired sets at either boundary");

        memset(&budget, 0, sizeof budget);
        bound_nodes = 32 + over;
        bound_parents = 0;
        cf_r4_ancestry(&r, &budget, 1, 0, 1, &node, scratch);
        check(!!node.route.pci_model == !over && bound_parents == 31 + over,
              "ancestry inspects the last permitted node and leaves the next one unread");
    }
    memset(&budget, 0, sizeof budget);
    memset(&index, 0, sizeof index);
    budget.calls = CF_READ_RESERVE - 2;
    budget.early_cut = budget.cut = 0;
    bound_nodes = 12;
    bound_node_reads = bound_sets_closed = 0;
    check(!cf_r4_pnp_index(&index, &r, &budget, 0) && budget.early_cut &&
          index.count == 1 && bound_node_reads == 1,
          "early share stops the present index mid-enumerator");
    check(cf_r4_pnp_index(&index, &r, &budget, 1) && index.count == 12 &&
          bound_node_reads == 15 && budget.calls == CF_READ_RESERVE + 15,
          "part four resumes indexing without repeating charged reads");
    cf_r4_free_index(&index, &r);
    check(bound_sets_closed == 2, "resumed enumeration releases both sets");
    memset(&budget, 0, sizeof budget);
    bound_nodes = 0;
    bound_parents = 0;
    cf_r4_ancestry(&r, &budget, 1, 0, 1, &node, scratch);
    check(!node.route.pci_model && bound_parents == 2, "ancestry stops at a repeated private node");
}



static DWORD bound_path_size;
static unsigned bound_path_reads;

static BOOL WINAPI bound_interface(HDEVINFO set, PSP_DEVINFO_DATA node, const GUID *guid,
                                    DWORD index, PSP_DEVICE_INTERFACE_DATA iface)
{
    check(set == (HDEVINFO)51 && !node && guid && !index && iface->cbSize == 28,
          "interface boundary initializes the enumeration structure");
    return TRUE;
}

static BOOL WINAPI bound_detail(HDEVINFO set, PSP_DEVICE_INTERFACE_DATA iface,
                                CF_SP_INTERFACE_DETAIL *detail, DWORD cap, PDWORD needed,
                                PSP_DEVINFO_DATA node)
{
    check(set == (HDEVINFO)51 && iface->cbSize == 28, "interface boundary uses the enumerated handle");
    *needed = bound_path_size;
    if (!detail) {
        check(!cap && !node, "interface boundary starts with the null detail probe");
        hid_error = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    ++bound_path_reads;
    check(cap == CF_PNP_BUFFER && detail->cbSize == 5 && node->cbSize == 28,
          "interface detail read receives the maximum bounded allocation and ABI sizes");
    memset(detail->DevicePath, 'A', cap - offsetof(CF_SP_INTERFACE_DETAIL, DevicePath) - 1);
    ((BYTE *)detail)[cap - 1] = 0;
    node->DevInst = 10;
    return TRUE;
}

static void test_r4_wire_bounds(void)
{
    static const GUID guid = {1, 0, 0, {0}};
    static char property[CF_PNP_BUFFER + 1];
    DWORD error;
    struct cf_readers r;
    struct cf_read_budget budget;
    SP_DEVINFO_DATA node;
    DWORD reply[CF_PNP_BUFFER / sizeof(DWORD)];
    char model[256];
    unsigned over;
    int result;

    memset(&r, 0, sizeof r);
    r.pnp.next_interface = bound_interface;
    r.pnp.detail = bound_detail;
    r.io.error = hid_last_error;
    for (over = 0; over <= 1; ++over) {
        bound_path_size = CF_PNP_BUFFER + over;
        bound_path_reads = 0;
        memset(&budget, 0, sizeof budget);
        result = cf_r4_interface(&r, &budget, 0, (HDEVINFO)51, &guid, 0, reply, &node, &error);
        check(result == (over ? -1 : 1) && bound_path_reads == (unsigned)!over &&
              budget.calls == 3 - over,
              "interface path at the cap is read and an oversized path stops before the second call");
    }
    memset(property, 'A', sizeof property);
    property[255] = 0;
    property[CF_PNP_BUFFER - 2] = property[CF_PNP_BUFFER - 1] = property[CF_PNP_BUFFER] = 0;
    check(cf_r4_model_id(model, property, CF_PNP_BUFFER, REG_MULTI_SZ) && strlen(model) == 255 &&
          !cf_r4_model_id(model, property, CF_PNP_BUFFER + 1, REG_MULTI_SZ),
          "model and property bytes at the cap are accepted and extra property bytes are rejected");
    property[255] = 'A';
    property[256] = property[257] = 0;
    check(!cf_r4_model_id(model, property, 258, REG_MULTI_SZ), "one extra public model byte is rejected");
}
