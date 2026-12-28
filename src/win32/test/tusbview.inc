/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../usbview-work.h"
#include "../../core/diag/test/cff3.h"

static unsigned usb_aliases, usb_files, usb_configs, usb_reports, usb_ports;
static int usb_mode, usb_report_fixture, usb_join_reads, usb_ordering, usb_reverse;
static unsigned usb_ex, usb_legacy, usb_waits, usb_cancels, usb_event_closes, usb_selected_body;
enum {
    USB_EMPTY = 30, USB_BAD_STATUS, USB_UNKNOWN_STATUS = USB_BAD_STATUS + 9,
    USB_BAD_PREFIX, USB_OVERSIZE, USB_WRONG_PORT, USB_GENERIC_ERROR,
    USB_TRUNCATED_PIPES, USB_TOO_MANY_PIPES, USB_UNKNOWN_SPEED,
    USB_EQUAL_KEYS, USB_EQUAL_KEYS_LIMIT, USB_EQUAL_KEYS_REVERSED,
    USB_CONTROLLER_INTERFACE, USB_LEGACY_PCI, USB_SPLIT, USB_SPLIT_TIE, USB_SPLIT_TIE_REVERSED,
    USB_DESC_BAD_PREFIX, USB_DESC_OVERSIZE, USB_DESC_CHANGED_HEADER,
    USB_DESC_UNREAD_HEADER, USB_DESC_DUPLICATE_VALUE, USB_DESC_DENIED,
    USB_NAME_BAD_LENGTH, USB_NAME_NO_TERMINATOR, USB_NAME_DENIED, USB_INFO_BAD_SIZE,
    USB_INFO_DENIED, USB_ALIAS_DENIED,
    USB_MALFORMED_PROOF, USB_OTHER_INTERFACE, USB_SINGLE_INTERFACE,
    USB_FULL_RENDER_CUT, USB_SHORT_THEN_CUT,
    USB_SIBLING_KEY_CHANGED, USB_SIBLING_PIPES_CHANGED, USB_SIBLING_KEY_MISSING,
    USB_ZERO_BYTE_MAIN, USB_ZERO_FIELD_SIZE,
    USB_SPLIT_UNREADABLE, USB_FIRST_KEY_DENIED, USB_REPEAT_REPLACED,
    USB_ALLOC_REQUEST, USB_ALLOC_HUB, USB_ALLOC_STAGE, USB_ALLOC_ROW, USB_DENIED_HUB,
    USB_ALT_SUBSET, USB_ALT_SUBSET_REVERSED, USB_AMBIGUOUS_ENDPOINT,
    USB_SPLIT_LIVE_OWNER, USB_SPLIT_LIVE_OPTIONAL, USB_ROUTE_CONFLICT,
    USB_COMBINED, USB_COMBINED_REVERSED, USB_LEGACY_SETUP, USB_CONTROLLER_DEDUPE, USB_SPLIT_LIVE_NODE, USB_SPLIT_DIRECT_SERVICE, USB_REPEAT_LIVE_MAPPING, USB_STORAGE_CHILDREN, USB_SPLIT_STACK, USB_INTERLEAVED, USB_INTERLEAVED_REVERSED, USB_INTERLEAVED_CUT, USB_INTERLEAVED_CUT_REVERSED, USB_SPLIT_LIVE_MISSING, USB_PARENT_UNREADABLE, USB_PARENT_VANISHED, USB_STORAGE_PARENT_UNREADABLE, USB_PAD_LISTED,
    USB_SUPER_PACKET, USB_LEGACY_PACKET, USB_SPLIT_OTHER_MINIDRIVER, USB_SPLIT_PARENT_STACK, USB_SPLIT_REPARENTED,
    USB_98_KEYS, USB_NT_PADDED_KEYS, USB_98_KEYS_MISMATCH, USB_98_KEYS_EXTRA, USB_SPLIT_PARENT_UNREAD, USB_UNGIVEN, USB_KEYS_UNGIVEN, USB_LAST_MODE
};
static struct cf_read_budget *usb_budget;
static DWORD usb_equal_bytes;
static unsigned usb_sibling_requests, usb_storage_properties;

static int usb_wide_packet(void)
{
    return usb_mode == 25 || usb_mode == 26 ||
           usb_mode == USB_SUPER_PACKET || usb_mode == USB_LEGACY_PACKET;
}

static unsigned usb_packet_word(void)
{
    if (usb_mode == USB_SUPER_PACKET || usb_mode == USB_LEGACY_PACKET) return 1024;
    return usb_mode == 25 ? 0x1300 : 0x1b00;
}

static int usb_interleaved(void)
{
    return usb_mode >= USB_INTERLEAVED && usb_mode <= USB_INTERLEAVED_CUT_REVERSED;
}

static int usb_subset_alternate(void)
{
    return usb_mode == USB_ALT_SUBSET || usb_mode == USB_ALT_SUBSET_REVERSED;
}

/* The traced 98 SE mouse behind PIIX3 UHCI, a decoy controller and
 * device whose class keys add the trailing WCHAR, and in the mismatch
 * mode no devnode with the reply's keys. The extra mode puts two WCHARs
 * after the terminator. usb98_reads records the properties read per node. */
static unsigned long usb98_reads[6];

static int usb_98_keys(void)
{
    return usb_mode == USB_98_KEYS || usb_mode == USB_NT_PADDED_KEYS ||
           usb_mode == USB_98_KEYS_MISMATCH || usb_mode == USB_98_KEYS_EXTRA;
}

static const char *usb98_id(ULONG node)
{
    switch (node) {
    case 60: return "PCI\\VEN_8086&DEV_7020&SUBSYS_11001AF4&REV_01\\PRIVATE_PCI";
    case 61: return "USB\\ROOT_HUB\\PRIVATE_ROOT";
    case 62: return "PCI\\VEN_1234&DEV_5678\\PRIVATE_DECOY_PCI";
    case 63: return "USB\\ROOT_HUB\\PRIVATE_DECOY_ROOT";
    case 64: return "USB\\VID_0627&PID_0001\\PRIVATE_MOUSE";
    case 65: return "USB\\VID_1234&PID_5678\\PRIVATE_DECOY";
    }
    return NULL;
}

static ULONG usb98_property(ULONG node, ULONG property, PULONG type, void *data, PULONG size)
{
    static const char pci[] = "PCI\\VEN_8086&DEV_7020&SUBSYS_11001AF4&REV_01\0";
    static const char decoy_pci[] = "PCI\\VEN_1234&DEV_5678\0";
    static const char mouse[] = "USB\\VID_0627&PID_0001\0";
    static const char decoy[] = "USB\\VID_1234&PID_5678\0";
    const char *value = NULL;
    unsigned n = 0;
    int mismatch = usb_mode == USB_98_KEYS_MISMATCH;
    if (node >= 60 && node <= 65 && property < 32) usb98_reads[node - 60] |= 1UL << property;
    if (property == 2 && (node == 60 || node == 62 || node == 64 || node == 65)) {
        value = node == 60 ? pci : node == 62 ? decoy_pci : node == 64 ? mouse : decoy;
        n = node == 60 ? sizeof pci : node == 62 ? sizeof decoy_pci :
            node == 64 ? sizeof mouse : sizeof decoy;
        *type = REG_MULTI_SZ;
    } else if (property == 10 && (node == 60 || node == 62 || node == 64 || node == 65)) {
        value = node == 60 ? (mismatch ? "USB\\0001" : "USB\\0000") :
                node == 64 ? (mismatch ? "HID\\0001" : "HID\\0000") :
                node == 62 ? "USB\\0000X" : "HID\\0000X";
        n = strlen(value) + 1;
        *type = REG_SZ;
    } else return 1;
    if (n > *size) return 1;
    memcpy(data, value, n);
    *size = n;
    return 0;
}

static int usb_sibling_recheck(void)
{
    return usb_mode >= USB_SIBLING_KEY_CHANGED && usb_mode <= USB_SIBLING_KEY_MISSING;
}
#define USB_LONG_REPORT (sizeof cff3_descriptor + 12000U)

static int usb_class_fallback(void)
{
    return (usb_mode >= 17 && usb_mode <= 22) ||
           (usb_mode >= USB_MALFORMED_PROOF && usb_mode <= USB_SINGLE_INTERFACE) ||
           usb_mode == USB_REPEAT_REPLACED || usb_mode == USB_REPEAT_LIVE_MAPPING ||
           usb_mode == USB_SHORT_THEN_CUT || (usb_mode == USB_ZERO_BYTE_MAIN || usb_mode == USB_ZERO_FIELD_SIZE);
}
static unsigned usb_controller_key, usb_pci_bus, usb_pci_address;
static int usb_equal_keys(void)
{
    return usb_mode >= USB_EQUAL_KEYS && usb_mode <= USB_EQUAL_KEYS_REVERSED;
}

static unsigned combined_requests, combined_root_opens, combined_controller_reads;
static const char combined_peer[] = "PRIVATE_PEER";
static const char combined_rdc[] = "PRIVATE_SECOND";

static int usb_combined(void)
{
    return usb_mode == USB_COMBINED || usb_mode == USB_COMBINED_REVERSED;
}

static int usb_parent_stack(void)
{
    return usb_mode == USB_SPLIT_PARENT_STACK || usb_mode == USB_SPLIT_PARENT_UNREAD;
}

static int usb_legacy_stack(void)
{
    return usb_mode == USB_SPLIT_STACK || usb_mode == USB_SPLIT_OTHER_MINIDRIVER ||
           usb_parent_stack();
}

static int usb_split(void)
{
    return (usb_mode >= USB_SPLIT && usb_mode <= USB_SPLIT_TIE_REVERSED) || usb_mode == USB_UNGIVEN ||
           usb_mode == USB_SPLIT_UNREADABLE || usb_mode == USB_SPLIT_LIVE_OWNER ||
           usb_mode == USB_SPLIT_LIVE_OPTIONAL || usb_mode == USB_SPLIT_LIVE_NODE ||
           usb_mode == USB_SPLIT_DIRECT_SERVICE || usb_legacy_stack() ||
           usb_mode == USB_SPLIT_LIVE_MISSING || usb_mode == USB_SPLIT_REPARENTED || usb_combined();
}

static const BYTE usb_composite_config[] = {
    9, 2, 52, 0, 2, 1, 7, 128, 50,
    9, 4, 2, 0, 1, 3, 0, 0, 8,
    9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof cff3_descriptor, 0,
    7, 5, 0x81, 3, 4, 0, 10,
    9, 4, 1, 0, 0, 3, 0, 0, 8,
    9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof cff3_descriptor, 0
};

static HANDLE usb_open(void *ctx, const char *name, DWORD access, DWORD sharing,
                       DWORD disposition, DWORD flags, DWORD *error)
{
    (void)ctx;
    if (access == 0 && usb_mode >= 17) {
        check(!strcmp(name, "PRIVATE_CLASS") && sharing == (FILE_SHARE_READ | FILE_SHARE_WRITE) &&
              disposition == OPEN_EXISTING && !flags && usb_files == 1,
              "live fallback reopens the same HID group with zero access");
        ++usb_files;
        *error = ERROR_SUCCESS;
        return (HANDLE)500;
    }
    check(access == GENERIC_WRITE && sharing == FILE_SHARE_WRITE &&
          disposition == OPEN_EXISTING && flags == FILE_FLAG_OVERLAPPED, "USB open ABI");
    check(!usb_files, "USB closes the controller before the hub");
    *error = ERROR_FILE_NOT_FOUND;
    if (!strncmp(name, "\\\\.\\HCD", 7)) {
        ++usb_aliases;
        if (usb_ordering && !strcmp(name, "\\\\.\\HCD6")) {
            ++usb_files;
            return usb_reverse ? (HANDLE)300 : (HANDLE)301;
        }
        if ((usb_mode == USB_ALIAS_DENIED || usb_combined()) && !strcmp(name, "\\\\.\\HCD2")) {
            *error = ERROR_ACCESS_DENIED;
            return INVALID_HANDLE_VALUE;
        }
        if (strcmp(name, "\\\\.\\HCD4") && (!usb_combined() || strcmp(name, "\\\\.\\HCD5")))
            return INVALID_HANDLE_VALUE;
        ++usb_files;
        return usb_ordering && usb_reverse ? (HANDLE)301 : (HANDLE)300;
    }
    if (!strcmp(name, "PRIVATE_CONTROLLER")) {
        if (usb_mode != USB_CONTROLLER_INTERFACE && !usb_combined()) return INVALID_HANDLE_VALUE;
        ++usb_files;
        return (HANDLE)300;
    }
    if ((usb_mode == 28 || usb_mode == 29 || usb_combined()) && !strcmp(name, "\\\\.\\PRIVATE_A")) {
        if (usb_mode == 29) return INVALID_HANDLE_VALUE;
        ++usb_files;
        return (HANDLE)402;
    }
    if ((usb_mode == 28 || usb_mode == 29 || usb_combined()) && !strcmp(name, "\\\\.\\PRIVATE_B")) {
        ++usb_files;
        return (HANDLE)403;
    }
    if (usb_ordering && !strcmp(name, "\\\\.\\PRIVATE_TWO")) {
        ++usb_files;
        return (HANDLE)401;
    }
    check(!strcmp(name, "\\\\.\\PRIVATE_HUB"), "complete root name");
    if (usb_mode == 1 || usb_report_fixture == 2) return INVALID_HANDLE_VALUE;
    if (usb_mode == USB_DENIED_HUB) {
        *error = ERROR_ACCESS_DENIED;
        return INVALID_HANDLE_VALUE;
    }
    ++usb_files;
    if (usb_combined()) ++combined_root_opens;
    return (HANDLE)400;
}

static HANDLE usb_event(void *ctx) { (void)ctx; return (HANDLE)200; }

static void usb_close(void *ctx, HANDLE file)
{
    (void)ctx;
    if (file != (HANDLE)200) --usb_files;
    else ++usb_event_closes;
}

static BOOL usb_legacy_mouse(DWORD code, void *in, DWORD in_size, void *outp,
                             DWORD cap, DWORD *got, DWORD *error)
{
    /* Sizes and public fields from the 98 SE trace. The name and
     * descriptor bytes the trace did not capture are reconstructed. */
    static const WCHAR controller_key[] = {'U','S','B','\\','0','0','0','0',0,'X','Y'};
    static const WCHAR device_key[] = {'H','I','D','\\','0','0','0','0',0,'X','Y'};
    DWORD extra = usb_mode == USB_98_KEYS_EXTRA ? sizeof(WCHAR) : 0;
    DWORD key_bytes = sizeof controller_key - sizeof(WCHAR) + extra;
    static const BYTE config[] = {
        9, 2, 34, 0, 1, 1, 0, 0x80, 50, 9, 4, 0, 0, 1, 3, 1, 2, 0,
        9, 0x21, 0x11, 1, 0, 1, 0x22, 52, 0, 7, 5, 0x81, 3, 4, 0, 10
    };
    if (code == CF_USB_HCD_DRIVERKEY_NAME) {
        CF_USB_NAME *reply = outp;
        check(!in && !in_size && (cap == 6 || cap == 24 + extra), "98 SE controller key sizes");
        reply->ActualLength = 24 + extra;
        if (cap == 24 + extra) memcpy(reply->Name, controller_key, key_bytes);
        *got = cap;
    } else if (code == CF_USB_CONNECTION_DRIVERKEY_NAME) {
        CF_USB_PORT_NAME *reply = outp;
        check(in == outp && in_size == cap && (cap == 10 || cap == 28 + extra) &&
              reply->ConnectionIndex == 1, "98 SE device key sizes and index");
        reply->ActualLength = 28 + extra;
        if (cap == 28 + extra) memcpy(reply->Name, device_key, key_bytes);
        *got = cap;
    } else if (code == CF_USB_CONNECTION_INFORMATION) {
        CF_USB_CONNECTION_INFO *reply = outp;
        check(in == outp && in_size == 387 && cap == 387 &&
              reply->ConnectionIndex == 1, "98 SE connection request");
        ++usb_ports;
        reply->DeviceDescriptor.bLength = 18;
        reply->DeviceDescriptor.bDescriptorType = 1;
        reply->DeviceDescriptor.idVendor = 0x0627;
        reply->DeviceDescriptor.idProduct = 1;
        reply->DeviceDescriptor.bNumConfigurations = 1;
        reply->CurrentConfigurationValue = 1;
        reply->DeviceAddress = 2;
        reply->ConnectionStatus = 1;
        reply->NumberOfOpenPipes = 1;
        memcpy(&reply->PipeList[0].EndpointDescriptor, config + 27, 7);
        *got = 46;
    } else if (code == CF_USB_DESCRIPTOR_FROM_CONNECTION) {
        CF_USB_DESCRIPTOR_REQUEST *req = outp;
        check(in == outp && in_size == cap && cap == 12 + (DWORD)req->SetupPacket.wLength &&
              req->ConnectionIndex == 1 && !req->SetupPacket.wIndex &&
              !req->SetupPacket.bmRequest && !req->SetupPacket.bRequest,
              "98 SE descriptor request prefix and setup fields");
        if (req->SetupPacket.wValue == 0x0200) {
            ++usb_configs;
            check(cap == 21 || cap == 46, "98 SE configuration header and body sizes");
            if (cap == 21 || cap == 46) memcpy(req->Data, config, cap - 12);
            *got = cap;
        } else {
            ++usb_reports;
            check(req->SetupPacket.wValue == 0x2200 && cap == 64, "98 SE report request size");
            *error = ERROR_CRC;
            *got = 0;
            return FALSE;
        }
    } else return FALSE;
    return TRUE;
}

static BOOL usb_submit(void *ctx, HANDLE file, DWORD code, void *in, DWORD in_size,
                        void *outp, DWORD cap, DWORD *got, OVERLAPPED *io, DWORD *error)
{
    static const BYTE cfg[] = {9, 2, 18, 0, 1, 1, 7, 128, 50, 9, 4, 0, 0, 0, 8, 0, 0, 8};
    static const BYTE hid_cfg[] = {
        9, 2, 34, 0, 1, 1, 7, 128, 50, 9, 4, 2, 0, 1, 3, 0, 0, 8,
        9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof cff3_descriptor, 0,
        7, 5, 0x81, 3, 4, 0, 10
    };
    static const BYTE mixed[] = {5, 0x0d, 9, 4, 0xa1, 1, 0xc0,
                                 6, 0, 0xff, 9, 1, 0xa1, 1, 0xc0};
    static const BYTE other_interface[] = {
        9, 4, 1, 0, 1, 3, 0, 0, 8,
        9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof mixed, 0,
        7, 5, 0x82, 3, 8, 0, 10
    };
    static const BYTE global_only[] = {5, 0x0d};
    static const BYTE wide_report[] = {5, 0x0d, 9, 4, 0xa1, 1, 0x75, 8, 0x96,
                                       0, 4, 9, 0x42, 0x81, 2, 0xc0};
    static const WCHAR windows_key[] = {'P','R','I','V','A','T','E','_','C','F','3','_','K','E','Y',0};
    static const WCHAR driver_key[] = {'P','R','I','V','A','T','E','_','K','E','Y',0};
    static const WCHAR downstream[] = {'P','R','I','V','A','T','E','_','A',0};
    static const WCHAR two[] = {'P','R','I','V','A','T','E','_','T','W','O',0};
    static const WCHAR hub[] = {'P','R','I','V','A','T','E','_','H','U','B',0};
    int long_report = usb_mode == USB_FULL_RENDER_CUT ||
                      (usb_mode == USB_SHORT_THEN_CUT && file == (HANDLE)401);
    (void)ctx;
    check(io && io->hEvent == (HANDLE)200, "USB submission has its own event");
    *error = ERROR_NOT_SUPPORTED;
    if (usb_98_keys() &&
        code != CF_USB_ROOT_HUB_NAME && code != CF_USB_NODE_INFORMATION_IOCTL)
        return usb_legacy_mouse(code, in, in_size, outp, cap, got, error);
    if (((usb_mode == USB_LEGACY_PCI || usb_mode == USB_ROUTE_CONFLICT || usb_mode == USB_LEGACY_SETUP) &&
         file == (HANDLE)300 && code == CF_USB_HCD_DRIVERKEY_NAME) ||
        ((usb_mode == USB_CONTROLLER_DEDUPE || usb_combined()) && code == CF_USB_HCD_DRIVERKEY_NAME)) {
        CF_USB_NAME *reply = outp;
        check(!in && !in_size && (cap == 6 || cap == 4 + sizeof driver_key),
              "legacy controller key uses the HCD name ABI");
        ++usb_controller_key;
        reply->ActualLength = 4 + sizeof driver_key;
        if (cap >= reply->ActualLength) memcpy(reply->Name, driver_key, sizeof driver_key);
        *got = cap;
        return TRUE;
    }
    if ((file == (HANDLE)300 || file == (HANDLE)301) && code == CF_USB_ROOT_HUB_NAME) {
        CF_USB_NAME *reply = outp;
        reply->ActualLength = 4 + sizeof hub;
        if (cap >= reply->ActualLength)
            memcpy(reply->Name, file == (HANDLE)300 ? hub : two, sizeof hub);
        *got = cap < reply->ActualLength ? cap : reply->ActualLength;
        if (usb_mode == USB_NAME_BAD_LENGTH) ++reply->ActualLength;
        if (usb_mode == USB_NAME_NO_TERMINATOR && cap >= reply->ActualLength)
            reply->Name[sizeof hub / sizeof(WCHAR) - 1] = 'x';
        if (usb_mode == USB_NAME_DENIED) {
            *error = ERROR_ACCESS_DENIED;
            return FALSE;
        }
        return TRUE;
    }
    if (file != (HANDLE)400 && file != (HANDLE)401 &&
        file != (HANDLE)402 && file != (HANDLE)403) return FALSE;
    if ((((usb_mode == 28 || usb_mode == 29) && file == (HANDLE)400) ||
         (usb_combined() && (file == (HANDLE)400 || file == (HANDLE)402))) &&
        code == CF_USB_CONNECTION_NAME) {
        CF_USB_PORT_NAME *reply = outp;
        reply->ActualLength = 8 + sizeof downstream;
        if (cap >= reply->ActualLength) {
            memcpy(reply->Name, downstream, sizeof downstream);
            if (reply->ConnectionIndex == 2 || file == (HANDLE)402) reply->Name[8] = 'B';
        }
        *got = cap < reply->ActualLength ? cap : reply->ActualLength;
        return TRUE;
    }
    if (code == CF_USB_NODE_INFORMATION_IOCTL) {
        CF_USB_NODE_INFORMATION *reply = outp;
        reply->u.HubInformation.bNumberOfPorts =
            (BYTE)(usb_interleaved() ? 2 : usb_combined() ? (file == (HANDLE)400 ? 4 : 1) : usb_report_fixture && usb_mode < 17 ? 3 : (usb_mode == 28 || usb_mode == 29) && file == (HANDLE)400 ? 2 : 1);
        *got = sizeof *reply;
        if (usb_mode == USB_INFO_BAD_SIZE) --*got;
        if (usb_mode == USB_INFO_DENIED) {
            *error = ERROR_ACCESS_DENIED;
            return FALSE;
        }
        return TRUE;
    }
    if (code == CF_USB_CONNECTION_DRIVERKEY_NAME) {
        CF_USB_PORT_NAME *reply = outp;
        WCHAR alternate_key[32];
        const WCHAR *key = driver_key;
        unsigned key_size = sizeof driver_key, i;
        /* Two ports whose device does not answer. */
        if (usb_mode == USB_KEYS_UNGIVEN) {
            *error = ERROR_GEN_FAILURE;
            return FALSE;
        }
        if (usb_parent_stack() || (usb_combined() && reply->ConnectionIndex > 1)) {
            const char *s = usb_parent_stack() ? fixture_driver :
                            reply->ConnectionIndex == 2 ? combined_peer : combined_rdc;
            for (i = 0; s[i]; ++i) alternate_key[i] = (WCHAR)s[i];
            alternate_key[i++] = 0;
            key = alternate_key;
            key_size = i * sizeof(WCHAR);
        } else if (hid_pnp_fixture && reply->ConnectionIndex == 1) {
            key = windows_key;
            key_size = sizeof windows_key;
        } else if ((!usb_report_fixture && usb_mode != 4 && usb_mode != 5 && usb_mode != 6 &&
                    usb_mode != USB_STORAGE_CHILDREN && usb_mode != USB_PARENT_UNREADABLE &&
                    usb_mode != USB_PARENT_VANISHED && usb_mode != USB_STORAGE_PARENT_UNREADABLE) ||
                   (usb_report_fixture && usb_mode < 17 && reply->ConnectionIndex != 3)) return FALSE;
        if ((usb_mode == USB_SIBLING_KEY_MISSING && usb_ports == 2) ||
            (usb_mode == USB_FIRST_KEY_DENIED && usb_ports == 1)) {
            *error = ERROR_ACCESS_DENIED;
            return FALSE;
        }
        reply->ActualLength = 8 + key_size;
        if (cap >= reply->ActualLength) {
            ++usb_join_reads;
            memcpy(reply->Name, key, key_size);
        }
        *got = cap < reply->ActualLength ? cap : reply->ActualLength;
        return TRUE;
    }
    if (code == CF_USB_CONNECTION_INFORMATION || code == CF_USB_CONNECTION_INFORMATION_EX) {
        CF_USB_CONNECTION_INFO_EX *reply = outp;
        ULONG port = *(ULONG *)in;
        ++usb_ports;
        if (code == CF_USB_CONNECTION_INFORMATION_EX) {
            ++usb_ex;
            if (usb_mode == 8 || usb_mode == 9 || usb_mode == 10) {
                *error = usb_mode == 8 ? ERROR_INVALID_FUNCTION :
                         usb_mode == 9 ? ERROR_NOT_SUPPORTED : ERROR_ACCESS_DENIED;
                return FALSE;
            }
        } else ++usb_legacy;
        check((usb_report_fixture || (usb_mode == 28 || usb_mode == 29) ? port >= 1 && port <= (usb_combined() ? 4UL : 3UL) : port == 1) &&
              cap == 35 + 32 * 11, "USB connection pipe ABI");
        memset(reply, 0, cap);
        reply->ConnectionIndex = port;
        reply->ConnectionStatus = 1;
        reply->DeviceAddress = (usb_mode == 2 && usb_ports == 2) ||
                               (usb_mode == USB_REPEAT_REPLACED && usb_configs == 4) ? 7 : 6;
        reply->DeviceDescriptor.bLength = 18;
        reply->DeviceDescriptor.bDescriptorType = 1;
        reply->DeviceDescriptor.idVendor = 0x1234;
        reply->DeviceDescriptor.idProduct = 0x5678;
        reply->DeviceDescriptor.iSerialNumber = 9;
        reply->DeviceDescriptor.bNumConfigurations = 1;
        reply->CurrentConfigurationValue = 1;
        *got = 35;
        if (usb_mode >= USB_EMPTY && usb_mode <= USB_UNKNOWN_STATUS)
            reply->ConnectionStatus = usb_mode == USB_EMPTY ? 0 : usb_mode - USB_BAD_STATUS + 2;
        if (usb_mode == USB_BAD_PREFIX) --*got;
        if (usb_mode == USB_OVERSIZE) *got = cap + 1;
        if (usb_mode == USB_WRONG_PORT) ++reply->ConnectionIndex;
        if (usb_mode == USB_GENERIC_ERROR) {
            *error = ERROR_GEN_FAILURE;
            return FALSE;
        }
        if (usb_mode == USB_TRUNCATED_PIPES || usb_mode == USB_TOO_MANY_PIPES) {
            reply->NumberOfOpenPipes = usb_mode == USB_TRUNCATED_PIPES ? 2 : 33;
            memcpy(reply->PipeList, hid_cfg + 27, 7);
            *got = usb_mode == USB_TRUNCATED_PIPES ? 46 : cap;
        }
        if (usb_mode == USB_UNKNOWN_SPEED) reply->Speed = 255;
        if (usb_mode == USB_PAD_LISTED) {
            reply->DeviceDescriptor.idVendor = 0x045e;
            reply->DeviceDescriptor.idProduct = 0x02ea;
            reply->DeviceDescriptor.bDeviceClass = 0xff;
        }
        if (usb_ordering || file == (HANDLE)402 || file == (HANDLE)403) {
            reply->DeviceDescriptor.idVendor = file == (HANDLE)400 || file == (HANDLE)402 ? 0x0430 : 0x04f3;
            reply->DeviceDescriptor.idProduct = file == (HANDLE)400 || file == (HANDLE)402 ? 0x056a : 0x2d4a;
        }
        if (usb_equal_keys()) {
            reply->DeviceDescriptor.idVendor = 0x0430;
            reply->DeviceDescriptor.idProduct = 0x056a;
            reply->Speed = file == (HANDLE)400 ? 2 : 1;
        }
        if (usb_combined() && file == (HANDLE)403) {
            reply->ConnectionStatus = 2;
            return TRUE;
        }
        if ((usb_combined() && (port == 4 || file == (HANDLE)402)) ||
            ((usb_mode == 28 || usb_mode == 29) && file == (HANDLE)400)) {
            reply->DeviceIsHub = TRUE;
            reply->DeviceDescriptor.bDeviceClass = 9;
            if (usb_combined()) return TRUE;
        }
        if (usb_mode == USB_CONTROLLER_INTERFACE || usb_mode == USB_LEGACY_PCI ||
            usb_mode == USB_LEGACY_SETUP || usb_mode == USB_CONTROLLER_DEDUPE) {
            reply->DeviceDescriptor.idVendor = 0x0430;
            reply->DeviceDescriptor.idProduct = 0x056a;
        }
        if (usb_interleaved()) {
            if (port == 2) {
                reply->ConnectionStatus = 2;
                return TRUE;
            }
            if (usb_mode >= USB_INTERLEAVED_CUT && usb_ports == 5)
                usb_budget->calls = CF_READ_CALLS;
        }
        if (usb_report_fixture) {
            if (usb_mode == 23 || usb_mode == USB_DESC_UNREAD_HEADER ||
                usb_mode == USB_DESC_DUPLICATE_VALUE) {
                reply->DeviceDescriptor.bNumConfigurations = 2;
                reply->CurrentConfigurationValue = 3;
            }
            reply->DeviceDescriptor.idVendor = port == 3 ? 0x04f3 : 0x0430;
            reply->DeviceDescriptor.idProduct = port == 3 ? 0x2d4a : 0x056a;
            reply->DeviceDescriptor.bcdDevice = 0x0100;
            if (usb_combined()) {
                reply->DeviceDescriptor.idVendor = 0x0430;
                reply->DeviceDescriptor.idProduct = 0x056a;
            } else if (port == 2) reply->ConnectionStatus = 0;
            if (port == 1) {
                reply->Speed = 2;
                reply->NumberOfOpenPipes = 1;
                memcpy(reply->PipeList, hid_cfg + 27, 7);
                if (usb_wide_packet())
                    reply->PipeList[0].EndpointDescriptor.wMaxPacketSize = usb_packet_word();
                if (usb_mode == USB_SUPER_PACKET) reply->Speed = 3;
                if (usb_mode == USB_LEGACY_PACKET) reply->Speed = 0;
                *got += 11;
                if (usb_subset_alternate()) {
                    static const BYTE ep[] = {7, 5, 2, 3, 8, 0, 10};
                    reply->NumberOfOpenPipes = 2;
                    memcpy(&reply->PipeList[1].EndpointDescriptor, ep, sizeof ep);
                    *got += 11;
                }
                if (usb_sibling_recheck()) {
                    reply->NumberOfOpenPipes = 2;
                    memcpy(&reply->PipeList[1].EndpointDescriptor, other_interface + 18, 7);
                    if (usb_mode == USB_SIBLING_PIPES_CHANGED && usb_ports == 2)
                        ++reply->PipeList[0].EndpointDescriptor.wMaxPacketSize;
                    *got += 11;
                }
            }
        }
        return TRUE;
    }
    if (code == CF_USB_DESCRIPTOR_FROM_CONNECTION) {
        CF_USB_DESCRIPTOR_REQUEST *req = in;
        unsigned j;
        check(cap >= 12 && req->SetupPacket.wLength == cap - 12,
              "descriptor payload fits the exact request");
        for (j = 0; j < cap - 12; ++j)
            if (req->Data[j]) break;
        check(j == cap - 12, "entire descriptor payload starts zeroed");
        check((req->SetupPacket.wValue & 0xff00) == 0x200 ||
              req->SetupPacket.wValue == 0x2200, "only configuration and report descriptors requested");
        if ((req->SetupPacket.wValue & 0xff00) == 0x200) {
            if (usb_mode == USB_EQUAL_KEYS && file == (HANDLE)401 && usb_configs == 2)
                usb_equal_bytes = usb_budget->bytes;
            ++usb_configs;
            check(in == outp && in_size == cap && cap == 12 + (DWORD)req->SetupPacket.wLength &&
                  (req->ConnectionIndex == 1 || usb_combined() ||
                   (usb_report_fixture && req->ConnectionIndex == 3)) &&
                  !req->SetupPacket.bRequest && !req->SetupPacket.bmRequest && !req->SetupPacket.wIndex &&
                  (cap == 21 || cap == (DWORD)(usb_mode == 24 || usb_sibling_recheck() ? 71 :
                   usb_subset_alternate() ? 78 : usb_mode == USB_AMBIGUOUS_ENDPOINT ? 62 :
                   (usb_split() || usb_interleaved()) ? 64 : usb_report_fixture ? 46 : 30)),
                  "configuration descriptor ABI");
            memcpy(req->Data, usb_report_fixture ? hid_cfg : cfg, cap > 46 ? 34 : cap - 12);
            if (usb_subset_alternate()) {
                req->Data[2] = 66;
                if (cap == 78) {
                    BYTE *subset = req->Data + (usb_mode == USB_ALT_SUBSET ? 9 : 41);
                    BYTE *complete = req->Data + (usb_mode == USB_ALT_SUBSET ? 34 : 9);
                    static const BYTE out_ep[] = {7, 5, 2, 3, 8, 0, 10};
                    memcpy(subset, hid_cfg + 9, 25);
                    memcpy(complete, hid_cfg + 9, 25);
                    subset[16] = sizeof cff3_descriptor - 1;
                    complete[3] = 1;
                    complete[4] = 2;
                    memcpy(complete + 25, out_ep, sizeof out_ep);
                }
            }
            if (usb_mode == USB_AMBIGUOUS_ENDPOINT) {
                req->Data[2] = 50;
                req->Data[4] = 2;
                if (cap == 62) {
                    memcpy(req->Data + 34, other_interface, 9);
                    req->Data[34 + 5] = 8;
                    memcpy(req->Data + 43, hid_cfg + 27, 7);
                }
            }
            if (usb_split() || usb_interleaved()) memcpy(req->Data, usb_composite_config, cap - 12);
            if (usb_mode == 23) {
                req->Data[5] = req->SetupPacket.wValue == 0x200 ? 7 : 3;
                if (cap != 21 && req->SetupPacket.wValue == 0x201) ++usb_selected_body;
            }
            if (usb_mode == USB_DESC_CHANGED_HEADER && cap > 21) ++req->Data[8];
            if (usb_mode == USB_DESC_DUPLICATE_VALUE) req->Data[5] = 3;
            if (usb_mode == USB_DESC_UNREAD_HEADER && req->SetupPacket.wValue == 0x200) {
                *error = ERROR_GEN_FAILURE;
                return FALSE;
            }
            if (usb_mode == USB_DESC_DENIED) {
                *error = ERROR_ACCESS_DENIED;
                return FALSE;
            }
            if (long_report && cap > 21) {
                req->Data[25] = (BYTE)(USB_LONG_REPORT & 255);
                req->Data[26] = (BYTE)(USB_LONG_REPORT >> 8);
            }
            if (usb_sibling_recheck()) {
                req->Data[2] = 59;
                req->Data[4] = 2;
                if (cap == 71) {
                    req->Data[25] = sizeof mixed;
                    memcpy(req->Data + 34, other_interface, sizeof other_interface);
                }
            }
            if (usb_mode == 24) {
                req->Data[2] = 59;
                if (cap == 71) {
                    memcpy(req->Data + 34, hid_cfg + 9, 25);
                    req->Data[12] = 1;
                    req->Data[25] = sizeof cff3_descriptor - 1;
                    req->Data[29] = 0x82;
                }
            }
            if (usb_wide_packet() && cap == 46) {
                req->Data[25] = sizeof wide_report;
                req->Data[31] = (BYTE)usb_packet_word();
                req->Data[32] = (BYTE)(usb_packet_word() >> 8);
            }
            if (usb_report_fixture && req->ConnectionIndex == 3 && cap == 46) req->Data[11] = 0;
            if ((usb_mode == 18 || usb_equal_keys()) && cap == 46) req->Data[25] = sizeof mixed;
            if (usb_mode == 19 && cap == 46) req->Data[25] = sizeof global_only;
            if (usb_mode == 21 && cap == 46) req->Data[19] = 3;
            *got = cap;
            return TRUE;
        }
        ++usb_reports;
        if (usb_interleaved()) {
            check(req->ConnectionIndex == 1 && (req->SetupPacket.wIndex == 1 || req->SetupPacket.wIndex == 2) &&
                  cap == 12 + sizeof cff3_descriptor, "both interfaces are read on each root");
            memcpy(req->Data, cff3_descriptor, sizeof cff3_descriptor);
            *got = cap;
            return TRUE;
        }
        if (usb_combined()) {
            unsigned port = req->ConnectionIndex, iface = req->SetupPacket.wIndex;
            check(port >= 1 && port <= 3 && (iface == 2 || (iface == 1 && port == 2)) &&
                  req->SetupPacket.wValue == 0x2200 && req->SetupPacket.wLength == sizeof cff3_descriptor,
                  "only the Windows peers receive type 22h in the combined topology");
            if (port <= 3 && iface <= 2) combined_requests |= 1U << (port * 3 + iface);
            if (cap != 12 + sizeof cff3_descriptor) return FALSE;
            memcpy(req->Data, cff3_descriptor, sizeof cff3_descriptor);
            *got = cap;
            return TRUE;
        }
        if (usb_mode == 7 && req->SetupPacket.wValue == 0x2200) {
            r4_pending_io = io;
            r4_pending_bytes = in;
            *error = ERROR_IO_PENDING;
            return FALSE;
        }
        if (usb_mode == USB_DESC_BAD_PREFIX || usb_mode == USB_DESC_OVERSIZE) {
            *got = usb_mode == USB_DESC_BAD_PREFIX ? 11 : cap + 1;
            return TRUE;
        }
        if ((usb_mode == 12 || usb_mode == 13 || usb_mode == 22 || usb_mode == USB_UNGIVEN) &&
            req->SetupPacket.wValue == 0x2200) {
            *error = ERROR_GEN_FAILURE;
            return FALSE;
        }
        if (usb_sibling_recheck() && req->SetupPacket.wValue == 0x2200) {
            check(req->ConnectionIndex == 1 && (req->SetupPacket.wIndex == 1 || req->SetupPacket.wIndex == 2) &&
                  req->SetupPacket.wLength == sizeof mixed && in == outp && cap == in_size &&
                  cap == 12 + sizeof mixed, "both siblings have independent report requests");
            if (req->SetupPacket.wIndex <= 2) usb_sibling_requests |= 1U << req->SetupPacket.wIndex;
            memcpy(req->Data, mixed, sizeof mixed);
            *got = cap;
            return TRUE;
        }
        if (usb_report_fixture && req->ConnectionIndex == 1 && req->SetupPacket.wValue == 0x2200) {
            unsigned requested = (usb_mode == 18 || usb_equal_keys()) ? sizeof mixed :
                                 usb_mode == 19 ? sizeof global_only :
                                 usb_wide_packet() ? sizeof wide_report :
                                 long_report ? USB_LONG_REPORT : sizeof cff3_descriptor;
            check(req->SetupPacket.wIndex == 2 && req->SetupPacket.wLength == requested &&
                  in == outp && cap == in_size && cap == 12 + requested &&
                  !req->SetupPacket.bmRequest && !req->SetupPacket.bRequest,
                  "CF-F3 report descriptor request uses interface two and the device recipient");
            if (long_report) {
                unsigned j;
                memcpy(req->Data, cff3_descriptor, sizeof cff3_descriptor - 1);
                for (j = sizeof cff3_descriptor - 1; j < requested - 1; j += 2) {
                    req->Data[j] = 5;
                    req->Data[j + 1] = 0x0d;
                }
                req->Data[requested - 1] = cff3_descriptor[sizeof cff3_descriptor - 1];
            } else
                memcpy(req->Data, (usb_mode == 18 || usb_equal_keys()) ? mixed : usb_mode == 19 ? global_only :
                       usb_wide_packet() ? wide_report : cff3_descriptor, requested);
            if (usb_mode == USB_MALFORMED_PROOF) req->Data[requested - 1] = 0x06;
            if ((usb_mode == USB_ZERO_BYTE_MAIN || usb_mode == USB_ZERO_FIELD_SIZE)) {
                static const BYTE root[] = {5, 0x0d, 9, 4, 0xa1, 1, 0x75, 8, 0x95, 1};
                memcpy(req->Data, root, sizeof root);
                for (j = sizeof root; j < requested - 3; j += 2) {
                    req->Data[j] = 0x05;
                    req->Data[j + 1] = 0x0d;
                }
                req->Data[requested - 3] = 0x81;
                req->Data[requested - 2] = 2;
                if (usb_mode == USB_ZERO_BYTE_MAIN) {
                    req->Data[requested - 3] = 0x80;
                    req->Data[requested - 2] = 0x80;
                } else req->Data[7] = 0;
                req->Data[requested - 1] = 0xc0;
            }
            if (usb_mode == USB_SUPER_PACKET || usb_mode == USB_LEGACY_PACKET) req->Data[9] = 1;
            *got = usb_mode == 17 || usb_mode == 20 || usb_mode == USB_OTHER_INTERFACE ||
                   usb_mode == USB_SINGLE_INTERFACE || usb_mode == USB_REPEAT_REPLACED ||
                   usb_mode == USB_REPEAT_LIVE_MAPPING ||
                   (usb_mode == USB_SHORT_THEN_CUT && !long_report) ? cap - 1 : cap;
            return TRUE;
        }
        check(0, "storage and RDC-owned interfaces get no report or string request");
    }
    return FALSE;
}

static ULONG WINAPI usb_cm_id(ULONG node, PCHAR id, ULONG cap, ULONG flags)
{
    (void)flags;
    check(cap == CF_PNP_BUFFER, "bounded USB PnP ID");
    if (usb_98_keys()) {
        const char *s = usb98_id(node);
        if (!s) return 1;
        strcpy(id, s);
        return 0;
    }
    if (usb_combined() && node < 4)
        strcpy(id, node == 3 ? "HID\\VID_0430&PID_056A&MI_02\\PRIVATE_CLASS" :
                              "HID\\VID_0430&PID_056A&MI_01\\PRIVATE_CLASS");
    else if (usb_combined() && (node == 40 || node == 44))
        strcpy(id, "USB\\VID_0430&PID_056A\\PRIVATE_PEER");
    else if (usb_combined() && (node == 41 || node == 42 || node == 45 || node == 46))
        strcpy(id, node == 41 || node == 45 ? "USB\\VID_0430&PID_056A&MI_01\\PRIVATE_INTERFACE" :
                                             "USB\\VID_0430&PID_056A&MI_02\\PRIVATE_INTERFACE");
    else if (node == 37 || node == 43) strcpy(id, "USB\\ROOT_HUB\\PRIVATE_ROOT");
    else if (node == 38 || node == 42) strcpy(id, "PCI\\VEN_1234&DEV_5678\\PRIVATE_PCI");
    else if ((node == 39 || node == 47) && usb_split()) strcpy(id, "USB\\VID_0430&PID_056A&MI_01\\PRIVATE_RDC");
    else if (node == 36 && usb_split()) strcpy(id, "USB\\VID_0430&PID_056A&MI_02\\PRIVATE_WINDOWS");
    else if (node == 47 && usb_mode == USB_REPEAT_LIVE_MAPPING)
        strcpy(id, "HID\\VID_0430&PID_056A&MI_01\\PRIVATE_SECOND_HID");
    else if (node == 36 && usb_mode == USB_REPEAT_LIVE_MAPPING)
        strcpy(id, "HID\\VID_0430&PID_056A\\PRIVATE_HID");
    else if (node == 36 && (usb_mode == USB_SINGLE_INTERFACE || usb_mode == USB_REPEAT_REPLACED))
        strcpy(id, "HID\\VID_0430&PID_056A\\PRIVATE_HID");
    else if (node == 36 && usb_mode == USB_OTHER_INTERFACE)
        strcpy(id, "HID\\VID_0430&PID_056A&MI_01\\PRIVATE_HID");
    else if (usb_mode == USB_STORAGE_CHILDREN && (node == 36 || node == 39))
        strcpy(id, node == 36 ? "USB\\VID_1234&PID_5678&MI_01\\PRIVATE_STORAGE_IF" :
                                "USB\\VID_1234&PID_5670&MI_02\\PRIVATE_UNRELATED_IF");
    else if (node == 36 && usb_mode >= 17) strcpy(id, "HID\\VID_0430&PID_056A&MI_02\\PRIVATE_HID");
    else if (node == 35 || (node == 40 && (usb_sibling_recheck() || usb_mode == USB_SPLIT_REPARENTED)))
        strcpy(id, usb_mode >= 17 && usb_mode != USB_STORAGE_CHILDREN && usb_mode != USB_PARENT_UNREADABLE &&
                    usb_mode != USB_PARENT_VANISHED && usb_mode != USB_STORAGE_PARENT_UNREADABLE ? "USB\\VID_0430&PID_056A\\PRIVATE_ID" :
                                   "USB\\VID_1234&PID_5678\\PRIVATE_ID");
    else return 1;
    return 0;
}

static ULONG WINAPI usb_cm_property(ULONG node, ULONG property, PULONG type, void *data,
                                    PULONG size, ULONG flags)
{
    static const char storage[] = "USB\\Class_08\0";
    static const char pci[] = "PCI\\VEN_1234&DEV_5678\0";
    static const char hid[] = "USB\\CLASS_03&SubClass_00\0";
    const char *value = NULL;
    unsigned n = 0;
    (void)flags;
    if (usb_98_keys()) return usb98_property(node, property, type, data, size);
    if (usb_mode == USB_STORAGE_CHILDREN && property == 3 && (node == 36 || node == 39)) {
        usb_storage_properties |= 1U << (node == 36 ? 0 : 1);
        if (*size < 1) return 1;
        *(char *)data = 'X';
        *size = 1;
        *type = REG_MULTI_SZ;
        return 0;
    }
    if (node == 38 || (node == 42 && !usb_combined())) {
        if (property == 2 && *size >= sizeof pci) {
            *size = sizeof pci;
            *type = REG_MULTI_SZ;
            memcpy(data, pci, *size);
            return 0;
        }
        if (property == 22 || property == 29) {
            check((usb_mode == USB_CONTROLLER_INTERFACE || usb_mode == USB_ROUTE_CONFLICT) &&
                  *size == sizeof(DWORD),
                  "only NT reads numeric PCI properties in the CM namespace");
            if (property == 22) ++usb_pci_bus;
            else ++usb_pci_address;
            *(DWORD *)data = property == 22 ? 0 : node == 38 ? 0x00030002UL : 0x00040002UL;
            *size = sizeof(DWORD);
            *type = REG_DWORD;
            return 0;
        }
        if (property == 5) value = "usbehci";
        if (property == 10) {
            if (usb_combined()) ++combined_controller_reads;
            value = "PRIVATE_KEY";
        }
        if (!value) return 1;
        n = strlen(value) + 1;
        *type = REG_SZ;
    } else if (usb_combined() && (node == 40 || node == 44)) {
        if (property == 10) {
            value = node == 40 ? combined_peer : combined_rdc;
            n = strlen(value) + 1;
            *type = REG_SZ;
        } else if (property == 3) {
            value = hid;
            n = sizeof hid;
            *type = REG_MULTI_SZ;
        }
    } else if (usb_combined() && (node == 41 || node == 42 || node == 45 || node == 46)) {
        if (property != 5) return 1;
        value = node == 45 ? "RDCTOUCH" : "HidUsb";
        n = strlen(value) + 1;
        *type = REG_SZ;
    } else if (usb_split() && (node == 36 || node == 39 || node == 47)) {
        if (usb_legacy_stack() && !usb_parent_stack() && node == 39 && property == 10)
            value = "HIDClass\\0001";
        if (usb_parent_stack() && node == 36 && property == 10)
            value = usb_mode == USB_SPLIT_PARENT_STACK ? "HIDClass\\0002" : "HIDClass\\0004";
        /* The RDC interface key opens under the WDM loader and names no minidriver. */
        if (usb_parent_stack() && node == 39 && property == 10)
            value = "HIDClass\\0003";
        if (property == 5 && !usb_parent_stack() &&
            !((usb_mode == USB_SPLIT_UNREADABLE || usb_legacy_stack()) && node == 39))
            value = node != 36 && !(usb_mode == USB_SPLIT_LIVE_OWNER && usb_join_reads > 1)
                  ? "RDCTOUCH" : "HidUsb";
        if (!value) return 1;
        n = strlen(value) + 1;
        *type = REG_SZ;
    } else if (node == 40 && usb_mode == USB_SIBLING_KEY_CHANGED && usb_join_reads == 2 && property == 10) {
        value = "PRIVATE_KEY";
        n = strlen(value) + 1;
        *type = REG_SZ;
    } else if (node != 35) return 1;
    if (node == 35 && property == 5 && usb_mode == USB_SPLIT_UNREADABLE) {
        value = "usbccgp";
        n = strlen(value) + 1;
        *type = REG_SZ;
    }
    if (node == 35 && property == 10) {
        value = usb_parent_stack() ? fixture_driver :
                (usb_mode == 6 || usb_mode == USB_SIBLING_KEY_CHANGED) && usb_join_reads == 2 ?
                "PRIVATE_REPLACEMENT" : "PRIVATE_KEY";
        n = strlen(value) + 1;
        *type = REG_SZ;
    }
    if (node == 35 && property == 14 && usb_mode == USB_ROUTE_CONFLICT) {
        value = "Port_#0001.Hub_#0001";
        n = strlen(value) + 1;
        *type = REG_SZ;
    }
    if (node == 35 && property == 3) {
        static const char neutral[] = "USB\\Class_ff\0";
        if (usb_mode == USB_SPLIT_LIVE_OPTIONAL && usb_join_reads > 1) return 1;
        value = usb_mode == 5 || (usb_mode >= 17 && usb_mode != USB_STORAGE_CHILDREN &&
                               usb_mode != USB_STORAGE_PARENT_UNREADABLE) ? hid : storage;
        n = value == hid ? sizeof hid : sizeof storage;
        if (usb_mode == USB_PARENT_UNREADABLE || usb_mode == USB_PARENT_VANISHED) {
            value = neutral;
            n = sizeof neutral;
        }
        *type = REG_MULTI_SZ;
    }
    if (!value || n > *size) return 1;
    memcpy(data, value, n);
    *size = n;
    return 0;
}

static DWORD usb_wait(void *context, HANDLE event, DWORD delay)
{
    (void)context;
    check(event == (HANDLE)200 && delay == (usb_waits ? 0UL : 2000UL),
          "hub descriptor has a deadline and a later save only polls");
    ++usb_waits;
    return r4_signalled ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

static void usb_cancel(void *context, HANDLE file)
{
    (void)context;
    check(file == (HANDLE)400 && usb_waits == 1 && usb_files == 1, "hub cancels on the issuing thread");
    ++usb_cancels;
}

static int usb_stall(void *context, DWORD error)
{
    (void)context;
    return (usb_mode == 13 || usb_mode == 22) && error == ERROR_GEN_FAILURE;
}

static ULONG WINAPI usb_parent(PULONG parent, ULONG node, ULONG flags)
{
    (void)flags;
    if (usb_98_keys()) {
        if (node < 61 || node > 65) return 1;
        *parent = node == 61 ? 60 : node == 63 ? 62 : node == 64 ? 61 : 63;
        return 0;
    }
    if (usb_combined() && node < 4) {
        static const ULONG parents[] = {39, 45, 41, 36};
        *parent = parents[node];
    } else if (usb_combined() && (node == 41 || node == 42)) *parent = 40;
    else if (usb_combined() && (node == 45 || node == 46)) *parent = 44;
    else if (node == 37) *parent = 38;
    else if (node == 35 && usb_mode == USB_ROUTE_CONFLICT) *parent = 43;
    else if (node == 43) *parent = 42;
    else if (node == 40 && usb_mode == USB_SPLIT_REPARENTED) *parent = 37;
    else if (usb_mode == USB_STORAGE_CHILDREN && node == 39) *parent = 35;
    else if (node == 36 && (usb_mode == USB_PARENT_UNREADABLE || usb_mode == USB_STORAGE_PARENT_UNREADABLE)) return 1;
    else if (node == 36 && usb_mode == USB_PARENT_VANISHED) return 0x0d;
    else if (usb_mode == USB_SPLIT_REPARENTED && node == 39 && usb_join_reads > 1) *parent = 40;
    else if (node == 36 || (node == 47 && usb_mode == USB_REPEAT_LIVE_MAPPING) ||
             (usb_split() && (node == 39 || node == 47))) *parent = 35;
    else return 1;
    return 0;
}

static ULONG usb_tree_next(PULONG result, ULONG parent, ULONG after)
{
    ULONG node, actual;
    if (usb_mode >= 4 && usb_mode <= 6) return 0x0d;
    for (node = after + 1; node <= 47; ++node) {
        if (!node && !usb_combined()) continue;
        if (usb_mode == USB_SPLIT_LIVE_NODE && node == 39) continue;
        if (node == 47 && usb_mode != USB_SPLIT_LIVE_NODE &&
            !(usb_mode == USB_REPEAT_LIVE_MAPPING && usb_configs == 4)) continue;
        /* The child list can still name a node whose parent has changed. */
        if ((usb_mode == USB_SPLIT_REPARENTED && node == 39 && parent == 35) ||
            (!usb_parent(&actual, node, 0) && actual == parent)) {
            *result = node;
            return 0;
        }
    }
    return 0x0d;
}

static DWORD WINAPI usb_stack_status(PULONG status, PULONG problem, DWORD node, ULONG flags)
{
    (void)flags;
    if ((usb_mode == USB_SPLIT_LIVE_MISSING && usb_join_reads > 1) ||
        (node != 35 && node != 39 && !(usb_parent_stack() && node == 36))) return 0x0d;
    *status = 0x08;
    *problem = 0;
    return 0;
}

static ULONG WINAPI usb_tree_child(PULONG result, ULONG node, ULONG flags)
{
    (void)flags;
    return usb_tree_next(result, node, (ULONG)-1);
}

static ULONG WINAPI usb_tree_sibling(PULONG result, ULONG node, ULONG flags)
{
    ULONG parent;
    if (usb_parent(&parent, node, flags)) return 0x0d;
    return usb_tree_next(result, parent, node);
}

static BOOL WINAPI usb_detail(HDEVINFO set, PSP_DEVICE_INTERFACE_DATA iface,
    CF_SP_INTERFACE_DETAIL *detail, DWORD size, PDWORD needed, PSP_DEVINFO_DATA node)
{
    const char *path = set == (HDEVINFO)11 ? "PRIVATE_CONTROLLER" : "PRIVATE_CLASS";
    (void)iface;
    check(set == (HDEVINFO)7 || ((usb_mode == 27 || usb_mode == USB_CONTROLLER_INTERFACE || usb_combined()) && set == (HDEVINFO)11), "USB detail set");
    *needed = 4 + strlen(path) + 1;
    if (!detail) {
        hid_error = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    check(size == *needed && detail->cbSize == 5 && node->cbSize == 28, "class fallback detail ABI");
    strcpy(detail->DevicePath, path);
    node->DevInst = set == (HDEVINFO)11 ? 38 : iface->Flags ? 47 : 36;
    return TRUE;
}

static BOOL WINAPI usb_interface(HDEVINFO set, PSP_DEVINFO_DATA node, const GUID *guid,
                                 DWORD index, PSP_DEVICE_INTERFACE_DATA iface)
{
    if (set == (HDEVINFO)11 && !index && (usb_mode == 27 || usb_mode == USB_CONTROLLER_INTERFACE || usb_combined())) {
        check(!node && guid->Data1 == 0x3abf6f2d && iface->cbSize == 28, "controller interface ABI");
        return TRUE;
    }
    if (set == (HDEVINFO)7 &&
        (!index || (index == 1 && usb_mode == USB_REPEAT_LIVE_MAPPING && usb_configs == 4))) {
        iface->Flags = index;
        check(!node && guid->Data1 == 1 && iface->cbSize == 28, "class fallback interface ABI");
        return TRUE;
    }
    hid_error = ERROR_NO_MORE_ITEMS;
    return FALSE;
}

static BOOLEAN WINAPI usb_attrs(HANDLE file, CF_HIDD_ATTRIBUTES *attr)
{
    check(file == (HANDLE)500 && attr->Size == sizeof *attr, "class fallback attributes ABI");
    attr->VendorID = 0x0430;
    attr->ProductID = 0x056a;
    attr->VersionNumber = 0x0100;
    return TRUE;
}

static BOOLEAN WINAPI usb_preparsed(HANDLE file, CF_HID_PREPARSED *p)
{
    check(file == (HANDLE)500, "class fallback preparsed data comes from the live handle");
    *p = (CF_HID_PREPARSED)500;
    return TRUE;
}

static BOOLEAN WINAPI usb_free(CF_HID_PREPARSED p)
{
    check(p == (CF_HID_PREPARSED)500, "class fallback frees preparsed data");
    return TRUE;
}

static LONG WINAPI usb_caps(CF_HID_PREPARSED p, CF_HIDP_CAPS *caps)
{
    check(p == (CF_HID_PREPARSED)500, "class fallback checks the live parse");
    memset(caps, 0, sizeof *caps);
    caps->UsagePage = usb_mode == 20 ? 0xff00 : 0x000d;
    caps->Usage = 4;
    return CF_HIDP_SUCCESS;
}

static void *usb_split_context(const struct cf_readers *, struct cf_output *, struct cf_read_budget *);
static int report_hid_owner(void *, const struct cf_hid_fact *, const char *, const char *, unsigned *);

static unsigned usb_reparent_links;

static int usb_reparent_owner(void *context, const struct cf_hid_fact *fact,
                              const char *name, const char *service, unsigned *ordinal)
{
    (void)context;
    (void)name;
    if (!service || strcmp(service, "RDCTOUCH") || !fact->physical_known ||
        fact->physical != 35 || fact->interface_number != 1) return 0;
    ++usb_reparent_links;
    *ordinal = 0;
    return 1;
}

static BOOL WINAPI usb_r1_property(HDEVINFO set, PSP_DEVINFO_DATA node, DWORD prop,
                                   PDWORD type, PBYTE out, DWORD cap, PDWORD size)
{
    static const char rdc[] = "USB\\VID_0430&PID_056A&MI_01\0";
    static const char windows[] = "USB\\VID_0430&PID_056A&MI_02\0";
    int first = node->DevInst == 39 || (usb_combined() && (node->DevInst == 41 || node->DevInst == 45));
    const char *id = first ? rdc : windows;
    (void)set;
    /* Windows 98 SE sizes a string as the whole buffer it was given. */
    if (prop == SPDRP_SERVICE && first && usb_mode == USB_UNGIVEN) {
        *type = REG_SZ;
        *size = cap;
        memset(out, 0, cap);
        memcpy(out, "RDCTOUCH", sizeof "RDCTOUCH");
        return TRUE;
    }
    if (prop == SPDRP_SERVICE && first && usb_mode == USB_SPLIT_DIRECT_SERVICE) {
        static const char service[] = "HidUsb";
        if (sizeof service > cap) return FALSE;
        *type = REG_SZ;
        *size = sizeof service;
        memcpy(out, service, *size);
        return TRUE;
    }
    if (prop != SPDRP_HARDWAREID ||
        (!first && node->DevInst != 36 &&
         (!usb_combined() || (node->DevInst != 42 && node->DevInst != 46)))) {
        hid_error = ERROR_INVALID_DATA;
        return FALSE;
    }
    *size = first ? sizeof rdc : sizeof windows;
    if (*size > cap) return FALSE;
    *type = REG_MULTI_SZ;
    memcpy(out, id, *size);
    return TRUE;
}

static unsigned usb_setup_opens, usb_setup_closes, usb_setup_keys;

static HDEVINFO WINAPI usb_setup_set(const GUID *guid, HWND win)
{
    check(!guid && !win, "controller property fallback opens a temporary information set");
    return (HDEVINFO)17;
}

static BOOL WINAPI usb_setup_open(HDEVINFO set, PCSTR id, HWND win, DWORD flags, PSP_DEVINFO_DATA node)
{
    check(set == (HDEVINFO)17 && !win && !flags && node->cbSize == sizeof *node &&
          !strcmp(id, "PCI\\VEN_1234&DEV_5678\\PRIVATE_PCI"),
          "temporary information set verifies the actual PCI devnode");
    node->DevInst = 38;
    ++usb_setup_opens;
    return TRUE;
}

static BOOL WINAPI usb_setup_close(HDEVINFO set)
{
    if (set != (HDEVINFO)17) return hid_destroy(set);
    ++usb_setup_closes;
    return TRUE;
}

static BOOL WINAPI usb_setup_controller_property(HDEVINFO set, PSP_DEVINFO_DATA node, DWORD property,
                                                  PDWORD type, PBYTE data, DWORD cap, PDWORD size)
{
    static const char model[] = "PCI\\VEN_1234&DEV_5678\0";
    const char *value;
    check(set == (HDEVINFO)17 && node->DevInst == 38, "controller SetupAPI property set");
    *type = REG_SZ;
    if (property == SPDRP_DRIVER) {
        ++usb_setup_keys;
        value = "PRIVATE_KEY";
    } else if (property == SPDRP_SERVICE) value = "usbehci";
    else if (property == SPDRP_HARDWAREID) {
        value = model;
        *type = REG_MULTI_SZ;
    } else return FALSE;
    *size = *type == REG_MULTI_SZ ? sizeof model : strlen(value) + 1;
    if (*size > cap) return FALSE;
    memcpy(data, value, *size);
    return TRUE;
}

static unsigned usb_alloc_failures;
static const struct cf_pnp_index *usb_live_index;

static HDEVINFO WINAPI usb_index_devices(const GUID *guid, PCSTR name, HWND win, DWORD flags)
{
    if (!name) return hid_devices(guid, name, win, flags);
    check(!guid && !win && flags == (DIGCF_PRESENT | DIGCF_ALLCLASSES),
          "live USB evidence enumerates present nodes");
    return (HDEVINFO)(!strcmp(name, "USB") ? 8 : 9);
}

static BOOL WINAPI usb_index_node(HDEVINFO set, DWORD ordinal, PSP_DEVINFO_DATA node)
{
    unsigned i, kind = set == (HDEVINFO)9;
    check(node->cbSize == sizeof *node, "live USB node enumeration ABI");
    for (i = 0; i < usb_live_index->count; ++i) {
        if (usb_live_index->nodes[i].enumerator != kind) continue;
        if (ordinal-- == 0) {
            node->DevInst = usb_live_index->nodes[i].data.DevInst;
            if (usb_mode == USB_SPLIT_LIVE_NODE && node->DevInst == 39)
                node->DevInst = 47;
            return TRUE;
        }
    }
    hid_error = ERROR_NO_MORE_ITEMS;
    return FALSE;
}

static int usb_allocation_fails(void *context, enum cf_r4_allocation site)
{
    (void)context;
    if ((int)site != usb_mode - USB_ALLOC_REQUEST || usb_alloc_failures) return 0;
    ++usb_alloc_failures;
    return 1;
}

struct usb_bounded_fixture {
    const struct cf_readers *r;
    const struct cf_hid_fact *fact;
    struct cf_r4_pending *pending;
    struct cf_read_budget *budget;
    unsigned room;
    int capture;
};

static int usb_bounded_write(void *context, const void *bytes, unsigned size)
{
    const struct usb_bounded_fixture *f = context;
    return f->capture ? collect(NULL, bytes, size) : 1;
}

static int usb_bounded_part(void *context, enum cf_reader part, struct cf_output *o)
{
    static const char padding[] = "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx";
    struct usb_bounded_fixture *f = context;
    int result;
    if (part != CF_READ_OTHER_USB) return 1;
    while (cf_output_room(o) > f->room + sizeof padding + 4)
        cf_text(o, padding);
    cf_text(o, "\r\n");
    f->capture = 1;
    result = cf_usb_report(o, f->r, f->budget, f->pending, 1, f->fact, f->fact != NULL, NULL, NULL);
    f->capture = 0;
    return result;
}

struct combined_report_fixture {
    const struct cf_readers *readers;
    struct cf_read_budget *budget;
    struct cf_r4_pending *pending;
    void *ownership;
};

static int combined_report_part(void *context, enum cf_reader reader, struct cf_output *o)
{
    struct combined_report_fixture *f = context;
    if (reader == CF_READ_DETAIL) {
        cf_text(o, "HID devices Windows serves\r\n");
        f->ownership = usb_split_context(f->readers, o, f->budget);
    }
    if (reader == CF_READ_OTHER_USB)
        return cf_usb_report(o, f->readers, f->budget, f->pending, 1, NULL, 0,
                             report_hid_owner, f->ownership);
    return 1;
}

static void test_usb_view(void)
{
    struct cf_readers r;
    struct cf_read_budget budget;
    struct cf_r4_pending pending;
    struct cf_pnp_index index;
    struct cf_pnp_node node, extra[10];
    struct cf_hid_fact fact;
    static const struct cf_loader loader = {hid_load, hid_resolve, hid_unload};
    static char ordered[4096], tied[8192], combined[32768], interleaved[32768];
    int ok;
    memset(&index, 0, sizeof index);
    memset(&node, 0, sizeof node);
    memset(&fact, 0, sizeof fact);
    fact.physical = node.data.DevInst = 35;
    fact.node = 36;
    fact.vid = 0x0430;
    fact.pid = 0x056a;
    fact.revision = 0x0100;
    fact.page = 0x000d;
    fact.usage = 4;
    fact.interface_number = 2;
    fact.physical_known = fact.classified = fact.attributes = fact.interface_known = 1;
    index.count = 1;
    index.complete = 1;
    index.nodes = &node;
    check(sizeof(CF_USB_PIPE_INFO) == 11 &&
          sizeof(CF_HIDP_LINK_COLLECTION_NODE) == 20 &&
          offsetof(CF_HIDP_LINK_COLLECTION_NODE, UserContext) == 16, "USB and HID array ABI");
    check(cf_usb_system(1, 4, 10, 2222) && !cf_usb_system(1, 4, 10, 1998) &&
          cf_usb_system(0, 5, 0, 0) && !cf_usb_system(0, 6, 2, 0), "USB OS gates");
    for (usb_mode = 0; usb_mode != USB_LAST_MODE; ++usb_mode) {
        r4_fake_init(&r);
        if (usb_combined()) {
            struct cf_io_api io = r.io;
            hid_loads = hid_unloads = 0;
            cf_r4_bind(&r, &loader);
            r.io = io;
        }
        fixture_hidusb = usb_parent_stack();
        if (usb_legacy_stack()) {
            fixture_touch_stack = usb_mode == USB_SPLIT_OTHER_MINIDRIVER ? 2 : 1;
            fixture_driver = usb_parent_stack() ? "HIDClass\\0000" : "HIDClass\\0001";
        }
        if (usb_mode == USB_NT_PADDED_KEYS) r.nt = 1;
        r.io.open = usb_open;
        r.io.event = usb_event;
        r.io.submit = usb_submit;
        r.io.close = usb_close;
        usb_alloc_failures = 0;
        if (usb_mode >= USB_ALLOC_REQUEST && usb_mode <= USB_ALLOC_ROW)
            r.allocation_fails = usb_allocation_fails;
        if (usb_mode >= 4 && usb_mode <= 6) {
            r.index = &index;
            r.pnp.id = usb_cm_id;
            r.pnp.cm_property = usb_cm_property;
        }
        usb_report_fixture = usb_mode == 7 || usb_mode == 12 || usb_mode == 13 || (usb_mode >= 17 && usb_mode <= 26) ||
                             (usb_mode >= USB_DESC_BAD_PREFIX && usb_mode <= USB_DESC_DENIED) ||
                             (usb_mode >= USB_MALFORMED_PROOF && usb_mode < USB_ALLOC_REQUEST) ||
                             usb_mode == USB_ALLOC_ROW || usb_equal_keys() ||
                             usb_subset_alternate() || usb_mode == USB_AMBIGUOUS_ENDPOINT ||
                             usb_mode == USB_ROUTE_CONFLICT || usb_mode == USB_REPEAT_LIVE_MAPPING || usb_wide_packet() || usb_interleaved();
        usb_ordering = usb_mode == 15 || usb_mode == 16 || usb_equal_keys() ||
                       usb_mode == USB_SHORT_THEN_CUT || usb_mode == USB_CONTROLLER_DEDUPE || usb_interleaved();
        fact.interface_known = usb_mode != USB_SINGLE_INTERFACE && usb_mode != USB_REPEAT_REPLACED &&
                               usb_mode != USB_REPEAT_LIVE_MAPPING;
        fact.interface_number = usb_mode == USB_OTHER_INTERFACE ? 1 : 2;
        if (usb_class_fallback()) {
            r.index = &index;
            r.pnp.id = usb_cm_id;
            r.pnp.cm_property = usb_cm_property;
            r.pnp.parent = usb_parent;
            r.pnp.devices = hid_devices;
            r.pnp.next_interface = usb_interface;
            r.pnp.detail = usb_detail;
            r.pnp.property = hid_property;
            r.pnp.destroy = hid_destroy;
            r.io.error = hid_last_error;
            r.hid.guid = hid_get_guid;
            r.hid.attributes = usb_attrs;
            r.hid.preparsed = usb_preparsed;
            r.hid.free_preparsed = usb_free;
            r.hid.caps = usb_caps;
            r.hid.links = hid_links;
            r.hid.values = hid_values;
            r.hid.buttons = hid_buttons;
        }
        usb_reverse = usb_mode == 16 || usb_mode == USB_EQUAL_KEYS_REVERSED ||
                      usb_mode == USB_INTERLEAVED_REVERSED || usb_mode == USB_INTERLEAVED_CUT_REVERSED;
        index.nodes = &node;
        index.count = 1;
        if (usb_sibling_recheck()) {
            r.index = &index;
            r.pnp.id = usb_cm_id;
            r.pnp.cm_property = usb_cm_property;
            memset(extra, 0, sizeof extra);
            extra[0] = node;
            extra[1].data.DevInst = 40;
            index.nodes = extra;
            index.count = 2;
        }
        usb_storage_properties = 0;
        if (usb_mode == USB_STORAGE_CHILDREN || usb_mode == USB_PARENT_UNREADABLE || usb_mode == USB_PARENT_VANISHED || usb_mode == USB_STORAGE_PARENT_UNREADABLE) {
            r.index = &index;
            r.pnp.id = usb_cm_id;
            r.pnp.cm_property = usb_cm_property;
            r.pnp.parent = usb_parent;
            memset(extra, 0, sizeof extra);
            extra[0] = node;
            extra[1].data.DevInst = 36;
            extra[2].data.DevInst = 39;
            index.nodes = extra;
            index.count = usb_mode == USB_STORAGE_CHILDREN ? 3 : 2;
        }
        usb_controller_key = usb_pci_bus = usb_pci_address = combined_controller_reads = 0;
        if (usb_mode == USB_CONTROLLER_INTERFACE || usb_mode == USB_LEGACY_PCI ||
            usb_mode == USB_ROUTE_CONFLICT || usb_mode == USB_LEGACY_SETUP ||
            usb_mode == USB_CONTROLLER_DEDUPE || usb_split()) {
            r.index = &index;
            r.pnp.id = usb_cm_id;
            r.pnp.cm_property = usb_cm_property;
            r.pnp.parent = usb_parent;
            r.nt = usb_mode == USB_CONTROLLER_INTERFACE || usb_mode == USB_ROUTE_CONFLICT;
            memset(extra, 0, sizeof extra);
            index.nodes = extra;
            if (usb_split()) {
                usb_report_fixture = 1;
                extra[0] = node;
                extra[1].data.DevInst = 36;
                extra[2].data.DevInst = 39;
                index.count = 3;
                if (usb_combined()) {
                    static const ULONG nodes[] = {35, 36, 37, 39, 40, 41, 42, 44, 45, 46};
                    unsigned i;
                    index.count = sizeof nodes / sizeof nodes[0];
                    for (i = 0; i < index.count; ++i)
                        extra[i].data.DevInst = nodes[usb_mode == USB_COMBINED_REVERSED ?
                                                          index.count - 1 - i : i];
                }
            } else {
                extra[0].data.DevInst = 37;
                if (usb_mode == USB_ROUTE_CONFLICT) {
                    extra[1] = node;
                    index.count = 2;
                }
            }
        }
        memset(usb98_reads, 0, sizeof usb98_reads);
        if (usb_98_keys()) {
            /* Decoys first, so a key read past its terminator would select them. */
            static const ULONG nodes[] = {62, 63, 65, 60, 61, 64};
            unsigned k;
            r.index = &index;
            r.pnp.id = usb_cm_id;
            r.pnp.cm_property = usb_cm_property;
            r.pnp.parent = usb_parent;
            memset(extra, 0, sizeof extra);
            index.nodes = extra;
            index.count = sizeof nodes / sizeof nodes[0];
            for (k = 0; k < index.count; ++k) extra[k].data.DevInst = nodes[k];
        }
        if (usb_mode == 27 || usb_mode == USB_CONTROLLER_INTERFACE || usb_combined()) {
            r.pnp.devices = hid_devices;
            r.pnp.next_interface = usb_interface;
            r.pnp.detail = usb_detail;
            r.pnp.destroy = hid_destroy;
            r.io.error = hid_last_error;
        }
        if (r.index) {
            usb_live_index = r.index;
            if (usb_legacy_stack() || usb_mode == USB_SPLIT_LIVE_MISSING)
                r.pnp.status = usb_stack_status;
            r.pnp.child = usb_tree_child;
            r.pnp.sibling = usb_tree_sibling;
            r.pnp.devices = usb_index_devices;
            r.pnp.node = usb_index_node;
            r.pnp.destroy = hid_destroy;
            r.io.error = hid_last_error;
        }
        usb_setup_opens = usb_setup_closes = usb_setup_keys = 0;
        if (usb_mode == USB_LEGACY_SETUP) {
            r.pnp.cm_property = NULL;
            r.pnp.create_set = usb_setup_set;
            r.pnp.open_node = usb_setup_open;
            r.pnp.destroy = usb_setup_close;
            r.pnp.property = usb_setup_controller_property;
        }
        usb_ex = usb_legacy = usb_waits = usb_cancels = usb_event_closes = usb_selected_body = 0;
        r.io.wait = usb_wait;
        r.io.cancel = usb_cancel;
        r.io.descriptor_stall = usb_stall;
        memset(&budget, 0, sizeof budget);
        memset(&pending, 0, sizeof pending);
        usb_aliases = usb_files = usb_configs = usb_reports = usb_ports = usb_join_reads = 0;
        usb_sibling_requests = combined_requests = combined_root_opens = usb_reparent_links = 0;
        if (usb_mode == 3) budget.calls = CF_READ_CALLS;
        if (usb_mode == 0) budget.calls = CF_READ_RESERVE;
        if (usb_mode == 14) budget.bytes = CF_READ_BYTES;
        usb_budget = &budget;
        if (usb_mode > USB_EQUAL_KEYS && usb_mode <= USB_EQUAL_KEYS_REVERSED) budget.bytes = CF_READ_BYTES - usb_equal_bytes + 1;
        reset();
        if (usb_combined()) {
            struct combined_report_fixture f;
            f.readers = &r;
            f.budget = &budget;
            f.pending = &pending;
            f.ownership = NULL;
            ok = cf_report(&out, combined_report_part, hid_capped_flush, &f);
        } else {
            ok = cf_usb_report(&out, &r, &budget, &pending,
                               usb_mode != 11 && usb_mode != USB_LEGACY_PCI && usb_mode != USB_LEGACY_SETUP &&
                               usb_mode != USB_LEGACY_PACKET && !usb_98_keys(),
                               &fact, usb_class_fallback() ? 1 : 0,
                               usb_mode == USB_SPLIT_REPARENTED ? usb_reparent_owner :
                               usb_split() ? report_hid_owner : NULL,
                               usb_split() && usb_mode != USB_SPLIT_REPARENTED ?
                               usb_split_context(&r, &out, NULL) : NULL);
        }
        check(!usb_files && !strstr(output, "PRIVATE_"), "hub cleanup and privacy");
        if (usb_mode <= 6)
            check(!usb_reports && usb_ex == usb_ports && !usb_legacy, "storage ledger and XP EX path");
        if (usb_mode == 0)
            check(ok && usb_aliases == 10 && usb_configs == 2 && usb_ports == 2,
                  "unjoined class-zero storage may fetch configuration from the reserve");
        if (usb_mode == 0) {
            memset(&budget, 0, sizeof budget);
            memset(&pending, 0, sizeof pending);
            usb_aliases = usb_files = usb_configs = usb_reports = usb_ports = 0;
            usb_ex = 0;
            reset();
            inventory_allocations = inventory_live = 0;
            /* The view, hub table, staging buffer, discovery requests and
             * first port row precede the connected HID port workspace. */
            inventory_failed_bytes = 0;
            inventory_fail_at = 9;
            ok = cf_usb_report(&out, &r, &budget, &pending, 1, NULL, 0, NULL, NULL);
            inventory_fail_at = 0;
            check(!ok && inventory_allocations >= 9 && !inventory_live &&
                  inventory_failed_bytes == sizeof(struct port_work) &&
                  usb_configs < 2 && !usb_files && !pending.request,
                  "USB port workspace allocation failure skips one port and releases scratch");
        }
        if (usb_mode == 1)
            check(!ok && !usb_ports && strstr(output, "USB connection status: changed while read"),
                  "vanished hub path is incomplete");
        if (usb_mode == 2)
            check(!ok && usb_ports == 2 && strstr(output, "USB connection status: changed while read"),
                  "address change defeats publication");
        if (usb_mode == 3)
            check(!ok && !usb_aliases && strstr(output, "Stopped at the read limit."),
                  "limit stops before an open");
        if (usb_mode == 4)
            check(ok && usb_ports == 2 && usb_join_reads == 2 && !usb_configs,
                  "joined class-zero storage skips both configuration requests");
        if (usb_mode == 5)
            check(ok && usb_ports == 2 && usb_configs == 2 && usb_join_reads == 2,
                  "Class_03 evidence admits the storage-class peer configuration");
        if (usb_mode == 6)
            check(!ok && usb_ports == 2 && !usb_configs && strstr(output, "connection recheck"),
                  "the repeated driver key must still identify the original live node");
        if (usb_mode == 7) {
            check(!ok && usb_ports == 1 && usb_reports == 1 && usb_waits == 1 && usb_cancels == 1 &&
                  !r4_completions && pending.request && pending.descriptor &&
                  r4_pending_io->hEvent == (HANDLE)200 &&
                  ((CF_USB_DESCRIPTOR_REQUEST *)r4_pending_bytes)->SetupPacket.wIndex == 2 &&
                  strstr(output, "USB request stage: report descriptor") &&
                  strstr(output, "Descriptor read status: timed out"),
                  "hung report request stops USB reads and keeps the cancelled operation alive");
            check(!cf_r4_poll(&pending), "pending hub event survives the next poll");
            r4_signalled = 1;
            check(cf_r4_poll(&pending) && usb_waits == 3, "signalled hub request is reclaimed");
        }
        if (usb_mode == 8 || usb_mode == 9)
            check(ok && usb_ex == 2 && usb_legacy == 2, "only unsupported EX errors allow legacy retry");
        if (usb_mode == 10)
            check(!ok && usb_ex == 1 && !usb_legacy && !usb_configs &&
                  strstr(output, "Windows refused this request without administrator rights."),
                  "EX denial is preserved and has no retry");
        if (usb_mode == 11)
            check(ok && !usb_ex && usb_legacy == 2 && usb_configs == 2, "legacy never uses EX");
        if (usb_mode == 12)
            check(ok && strstr(output, "The USB request failed.") &&
                  !strstr(output, "Descriptor read status: stalled"), "generic failure does not prove stall");
        if (usb_mode == 13)
            check(!ok && strstr(output, "Descriptor read status: stalled") &&
                  strstr(output, "The device refused this request."), "explicit stall evidence is preserved");
        if (usb_mode == 14)
            check(!ok && usb_ports == 1 && !usb_configs && strstr(output, "Stopped at the read limit."),
                  "descriptor work stops before issuing a request or publishing the port");
        if (usb_mode == 15) {
            const char *a = strstr(output, "VID: 0430");
            const char *b = strstr(output, "VID: 04F3");
            check(ok && a && b && a < b && usb_ports == 4 && usb_configs == 4 &&
                  used < sizeof ordered, "tied paths sort by model before discovery order");
            if (used < sizeof ordered) strcpy(ordered, output);
        }
        if (usb_mode == 16)
            check(ok && !strcmp(ordered, output), "controller order shuffle preserves every emitted byte");
        if (usb_mode == 17)
            check(!ok && usb_reports == 1 && strstr(output, "The report descriptor is 104 bytes; 105 were declared.") &&
                  strstr(output, "USB descriptors") && !strstr(output, "Items\r\n"),
                  "same-interface class fallback permits short lengths and F3 without report bytes");
        if (usb_mode == 18)
            check(ok && usb_reports == 1 && strstr(output, "details are withheld") &&
                  strstr(output, "1 other HID collections") && !strstr(output, "Items\r\n"),
                  "mixed roots withhold report bytes and count the other collection");
        if (usb_mode == 19)
            check(!ok && usb_reports == 1 && strstr(output, "USB descriptors") &&
                  !strstr(output, "Items\r\n"), "an empty root set grants no report disclosure");
        if (usb_mode == 20)
            check(!ok && usb_reports == 1 && strstr(output, "USB request stage: connection recheck") &&
                  !strstr(output, "USB descriptors"), "a changed live class group invalidates staged disclosure");
        if (usb_mode == 21)
            check(!ok && !usb_reports && strstr(output, "Descriptor read status: malformed") &&
                  !strstr(output, "USB descriptors"), "configuration string child is withheld");
        if (usb_mode == 22)
            check(ok && usb_reports == 1 && strstr(output, "Descriptor read status: stalled") &&
                  strstr(output, "USB descriptors") && !strstr(output, "Items\r\n"),
                  "proved stall with live class fallback leaves coverage complete");
        if (usb_mode == 23)
            check(ok && usb_configs == 3 && usb_selected_body == 1 && usb_reports == 1,
                  "configuration value three selects descriptor index one");
        if (usb_mode == 24)
            check(ok && usb_configs == 2 && usb_reports == 1 && strstr(output, "endpoint carries 4:"),
                  "alternate selection uses the uniquely matching interrupt pipe");
        if (usb_mode == 25)
            check(ok && usb_reports == 1 && strstr(output, "endpoint carries 768: one report takes 2 transfers."),
                  "high-bandwidth F1 uses bytes per transaction");
        if (usb_mode == 26)
            check(ok && usb_reports == 1 && !strstr(output, "the interrupt IN endpoint carries"),
                  "reserved high-bandwidth encoding suppresses F1");
        if (usb_mode == 27)
            check(!ok && usb_configs == 2 && strstr(output, "USB request stage: controller open") &&
                  strstr(output, "USB connection status: changed while read"),
                  "vanished controller interface leaves the independent alias readable");
        if (usb_mode == 28) {
            const char *a = strstr(output, "Port path: 1.1\r\nParent hub: 1");
            const char *b = strstr(output, "Port path: 2.1\r\nParent hub: 2");
            check(ok && a && b && a < b && usb_ports == 8 && usb_configs == 4,
                  "two downstream hubs have numeric parent paths and no ancestor handle");
        }
        if (usb_mode == 29)
            check(!ok && usb_configs == 2 && strstr(output, "Port path: 2.1") &&
                  strstr(output, "USB request stage: hub open\r\nPort path: 1\r\nUSB connection status: changed while read"),
                  "vanished downstream hub leaves its independent sibling readable");
        if (usb_mode == USB_EMPTY)
            check(ok && usb_ports == 1 && !usb_configs && !strstr(output, "connection information"),
                  "empty port is ordinary absence");
        if (usb_mode >= USB_BAD_STATUS && usb_mode <= USB_UNKNOWN_STATUS) {
            static const char *const states[] = {
                "failed enumeration", "general failure", "overcurrent", "insufficient power",
                "insufficient bandwidth", "hub nested too deeply", "device in legacy hub",
                "enumerating", "reset", "unknown"
            };
            char line[96];
            sprintf(line, "USB connection status: %s\r\n", states[usb_mode - USB_BAD_STATUS]);
            check(!ok && usb_ex == 1 && !usb_legacy && !usb_configs && strstr(output, line),
                  "each partial port state has an exact status and does not start a descriptor read");
        }
        if (usb_mode >= USB_BAD_PREFIX && usb_mode <= USB_GENERIC_ERROR)
            check(!ok && usb_ex == 1 && !usb_legacy && !usb_configs &&
                  strstr(output, usb_mode == USB_GENERIC_ERROR ?
                         "USB connection status: failed" : "USB connection status: malformed"),
                  "invalid or failed EX replies never trigger legacy fallback");
        if (usb_mode == USB_TRUNCATED_PIPES || usb_mode == USB_TOO_MANY_PIPES)
            check(!ok && usb_ex == 2 && !usb_legacy && usb_configs == 2 &&
                  strstr(output, "USB connection status: incomplete pipe list"),
                  "partial pipe lists retain connection evidence without decoding pipes");
        if (usb_mode == USB_UNKNOWN_SPEED)
            check(ok && usb_ex == 2 && usb_configs == 2, "an unknown EX speed retains connection evidence");
        if (usb_mode == USB_EQUAL_KEYS)
            check(ok && usb_configs == 4 && usb_reports == 2 && usb_ports == 4 && usb_equal_bytes &&
                  strstr(output, "VID: 0430") && strstr(output, "2 other HID collections"), "both physical devices fit in the equal-key group");
        if (usb_mode > USB_EQUAL_KEYS && usb_mode <= USB_EQUAL_KEYS_REVERSED)
            check(!ok && usb_configs == 2 && usb_reports == 1 && usb_ports == 3 &&
                  strstr(output, "Stopped at the read limit.") && !strstr(output, "VID: 0430") &&
                  !strstr(output, "1 other HID collections"),
                  "a stopped second device discards the entire equal-key group in either order");
        if (usb_mode == USB_CONTROLLER_INTERFACE || usb_mode == USB_LEGACY_PCI)
            check(ok && usb_ports == 2 && strstr(output, "Port path: 1") &&
                  strstr(output, "Host controller: 1234:5678") &&
                  strstr(output, usb_mode == USB_CONTROLLER_INTERFACE ?
                         "PCI location: 0000001A" : "PCI location: not read on this system") &&
                  strstr(output, "Controller service: usbehci") &&
                  usb_controller_key == (usb_mode == USB_LEGACY_PCI ? 2U : 0U) &&
                  usb_pci_bus == (unsigned)(usb_mode == USB_CONTROLLER_INTERFACE) &&
                  usb_pci_address == usb_pci_bus,
                  "controller interface or typed alias key supplies the public PCI route");
        if (usb_98_keys()) {
            int rejected = usb_mode == USB_NT_PADDED_KEYS || usb_mode == USB_98_KEYS_EXTRA;
            int selected = usb_mode == USB_98_KEYS;
            unsigned k, exact = 1;
            for (k = 0; k < 6; ++k) {
                /* Key scans read only CM_DRP_DRIVER. The matched controller
                 * gives its hardware ID and service; the matched device
                 * gives its compatible IDs, service and location. */
                unsigned long want = rejected ? 0 : 1UL << 10;
                if (selected && k == 0) want |= 1UL << 2 | 1UL << 5;
                if (selected && k == 4) want |= 1UL << 3 | 1UL << 5 | 1UL << 14;
                if (usb98_reads[k] != want) exact = 0;
            }
            check((rejected ? !ok : ok != 0) && usb_configs == 2 && usb_reports == 1 &&
                  (strstr(output, "USB request stage: controller driver key") != NULL) == rejected &&
                  (strstr(output, "USB request stage: device driver key") != NULL) == rejected &&
                  (strstr(output, "USB connection status: malformed") != NULL) == rejected &&
                  strstr(output, "Interface: 0\r\nUSB request stage: report descriptor\r\n"
                                 "Port path: 1\r\nDescriptor read status: failed\r\n"
                                 "The USB request failed.\r\n") &&
                  !strstr(output, "Descriptor read status: stalled") &&
                  !strstr(output, "HID\\0000") && !strstr(output, "USB\\0000"),
                  "9x key padding is private and a CRC error is reported as a failed report read");
            check(exact, "98 SE driver keys select only the devnodes whose class keys match through the terminator");
        }
        if (usb_mode == USB_LEGACY_SETUP)
            check(ok && !usb_ex && usb_legacy == 2 && usb_setup_keys == 1 &&
                  usb_setup_opens == 3 && usb_setup_closes == usb_setup_opens &&
                  strstr(output, "Host controller: 1234:5678") &&
                  strstr(output, "PCI location: not read on this system"),
                  "legacy controller properties use SetupAPI when the CM property export is absent");
        if (usb_mode == USB_CONTROLLER_DEDUPE)
            check(ok && usb_controller_key == 4 && usb_ports == 2 && usb_configs == 2 && !usb_files,
                  "the same verified controller is walked once across different root names");
        if (usb_mode == USB_UNGIVEN)
            check(ok && usb_reports == 1 && strstr(output, "Descriptor read status: failed"),
                  "a report descriptor that gets a plain failure counts as nothing missing");
        if (usb_mode == USB_KEYS_UNGIVEN)
            check(ok && strstr(output, "USB request stage: device driver key\r\nPort path: 1\r\n"
                                       "USB connection status: failed"),
                  "a port with no driver key is reported and counts as nothing missing");
        if (usb_split() && usb_mode != USB_UNGIVEN && usb_mode != USB_SPLIT_UNREADABLE && usb_mode != USB_SPLIT_LIVE_OWNER &&
            usb_mode != USB_SPLIT_LIVE_NODE && usb_mode != USB_SPLIT_DIRECT_SERVICE && !usb_legacy_stack() && usb_mode != USB_SPLIT_LIVE_MISSING && usb_mode != USB_SPLIT_REPARENTED && !usb_combined())
            check(ok && usb_configs == 2 && usb_reports == 1 && usb_join_reads == 2 &&
                  strstr(output, usb_mode == USB_SPLIT_TIE || usb_mode == USB_SPLIT_TIE_REVERSED ?
                         "Interface: 1\r\nThe matching Device entry could not be identified." :
                         "Interface: 1\r\nsee Device 1") &&
                  strstr(output, "Interface: 2\r\nUSB descriptors") &&
                  (!strstr(output, "see Device ") || usb_mode == USB_SPLIT ||
                   usb_mode == USB_SPLIT_LIVE_OPTIONAL) &&
                  (usb_mode != USB_SPLIT || strstr(output, "Device 1: RDCTOUCH.SYS")),
                  "split ownership suppresses only the served request and withholds a tied link");
        if (usb_mode == USB_SPLIT_STACK)
            check(ok && usb_reports == 1 && strstr(output, "Interface: 1\r\nsee Device 1\r\n"),
                  "a started legacy stack with the node's RDC minidriver serves its interface");
        if (usb_mode == USB_SPLIT_PARENT_STACK)
            check(ok && usb_reports == 1 && strstr(output, "Interface: 1\r\nsee Device 0\r\n") &&
                  strstr(output, "Interface: 2\r\nUSB descriptors"),
                  "legacy USB child inherits the parent binding and preserves a Windows sibling");
        /* The unread sibling stays a candidate: its descriptor is read and
         * the single Device entry is not linked to either interface. */
        if (usb_mode == USB_SPLIT_PARENT_UNREAD)
            check(ok && usb_reports == 1 &&
                  strstr(output, "Interface: 1\r\nThe matching Device entry could not be identified.\r\n") &&
                  strstr(output, "Interface: 2\r\nUSB descriptors") && !strstr(output, "see Device "),
                  "a legacy sibling whose class key cannot be read gets no inherited RDC binding");
        if (usb_mode == USB_SPLIT_OTHER_MINIDRIVER)
            check(!ok && usb_reports == 1 && !strstr(output, "see Device ") &&
                  strstr(output, "Interface: 2\r\nUSB descriptors"),
                  "a started 9x node with no Service and another NTMPDriver cannot supply an RDC link");
        if (usb_mode == USB_SPLIT_UNREADABLE)
            check(!ok && usb_reports == 1 && strstr(output, "Interface: 2\r\nUSB descriptors") &&
                  !strstr(output, "Interface: 1"), "unknown composite binding vetoes only the RDC candidate");
        if (usb_combined()) {
            const char *hub = strstr(output, "\r\nUSB devices winhid does not serve\r\n");
            const char *note = "The matching Device entry could not be identified.";
            const char *first = strstr(output, note);
            const char *second = first ? strstr(first + 1, note) : NULL;
            const char *windows = strstr(output, "HID VID: 0430");
            cf_r4_unbind(&r, &loader);
            check(ok == CF_INCOMPLETE && combined_root_opens == 1 && hid_loads == 3 && hid_unloads == 14 &&
                  usb_controller_key == 4 && combined_controller_reads == 1,
                  "loaded controller interface and aliases share one root pass");
            check(usb_ports == 11 && usb_reports == 4 && usb_join_reads == 6,
                  "nested hub requests leave every connected device's reads intact");
            check(hub && strstr(hub, "USB controller alias: HCD2\r\n") &&
                  strstr(hub, "Port path: 4.1.1\r\nUSB connection status: failed enumeration\r\n"),
                  "combined topology preserves controller and nested port failures");
            check(combined_requests == ((1U << 5) | (1U << 7) | (1U << 8) | (1U << 11)) &&
                  hub && second && second < hub && strstr(hub, note) && !strstr(output, "see Device ") &&
                  strstr(hub, "End of the report.\r\n") &&
                  windows && windows < hub,
                  "both views retain the Windows collections and withhold the two tied RDC links");
            if (usb_mode == USB_COMBINED) {
                check(used < sizeof combined, "combined topology fits the comparison buffer");
                if (used < sizeof combined) strcpy(combined, output);
            } else check(!strcmp(combined, output),
                         "combined topology preserves bytes with shuffled HID and PnP nodes and live slots");
        }
        if (usb_mode == USB_SPLIT_REPARENTED)
            check(!ok && usb_join_reads == 2 && usb_reports == 1 && usb_reparent_links == 1 &&
                  !strstr(output, "see Device ") && !strstr(output, "Interface: 1\r\n") &&
                  strstr(output, "Interface: 2\r\nUSB descriptors") &&
                  strstr(output, "USB connection status: changed while read"),
                  "reparented interface cannot publish its staged RDC link");
        if (usb_mode == USB_SPLIT_LIVE_OWNER)
            check(!ok && usb_reports == 1 && !strstr(output, "Interface: 1\r\n") &&
                  strstr(output, "Interface: 2\r\nUSB descriptors") &&
                  strstr(output, "USB connection status: changed while read"),
                  "changed RDC ownership removes its row and preserves the Windows sibling");
        if (usb_mode == USB_SPLIT_DIRECT_SERVICE)
            check(ok && usb_reports == 1 && !strstr(output, "see Device ") &&
                  strstr(output, "The matching Device entry could not be identified."),
                  "an explicit Windows interface service cannot supply an RDC Device link");
        if (usb_mode == USB_SPLIT_LIVE_MISSING)
            check(!ok && usb_join_reads == 2 && usb_reports == 1 &&
                  strstr(output, "USB request stage: connection recheck\r\n") &&
                  strstr(output, "The USB request failed.\r\n") &&
                  !strstr(output, "Interface: 1\r\n") && !strstr(output, "Interface: 2\r\n"),
                  "current presence failure discards both siblings despite the cached physical join");
        if (usb_mode == USB_SPLIT_LIVE_NODE)
            check(!ok && usb_reports == 1 && !strstr(output, "Interface: 1\r\n") &&
                  strstr(output, "Interface: 2\r\nUSB descriptors") &&
                  strstr(output, "USB connection status: changed while read"),
                  "a replaced interface devnode invalidates only its own staged row");
        if (usb_mode == USB_ROUTE_CONFLICT)
            check(!ok && usb_controller_key == 2 && !usb_configs && !usb_reports &&
                  strstr(output, "USB request stage: device driver key\r\nPort path: 1\r\n"
                                 "USB connection status: changed while read"),
                  "equal numeric USB paths on conflicting PCI branches cannot authorize a descriptor");
        if (usb_mode == USB_PARENT_UNREADABLE || usb_mode == USB_STORAGE_PARENT_UNREADABLE)
            check(ok && usb_configs == 2 && !usb_reports && usb_join_reads == 2,
                  "an unavailable parent lookup leaves the HID gate unresolved until configuration");
        if (usb_mode == USB_PARENT_VANISHED)
            check(ok && !usb_configs && !usb_reports && usb_join_reads == 2,
                  "a vanished unrelated node leaves a readable join and does not admit configuration");
        if (usb_mode == USB_PAD_LISTED)
            check(ok && usb_configs == 2 && !usb_reports && strstr(output, "VID: 045E\r\nPID: 02EA") &&
                  !strstr(output, "Items\r\n"), "a listed game pad retains its identity without HID evidence");
        if (usb_mode == USB_SUPER_PACKET || usb_mode == USB_LEGACY_PACKET)
            check(ok && usb_reports == 1 &&
                  strstr(output, "endpoint carries 1024:"),
                  "newer EX and legacy non-low-speed connections keep large interrupt packets");
        if (usb_mode == USB_STORAGE_CHILDREN)
            check(ok && !usb_configs && !usb_reports && usb_join_reads == 2 &&
                  usb_storage_properties == 1,
                  "readable storage excludes descriptors despite a malformed matching child and an unrelated child");
        if (usb_interleaved()) {
            const char *first = strstr(output, "Interface: 1\r\n");
            const char *second = first ? strstr(first + 1, "Interface: 1\r\n") : NULL;
            const char *two = strstr(output, "Interface: 2\r\n");
            const char *failure = strstr(output, "USB connection status: failed enumeration\r\n");
            int cut = usb_mode >= USB_INTERLEAVED_CUT;
            check(!ok && usb_reports == 4 && first && second && two && second < two &&
                  !!strstr(output, "Stopped at the read limit.") == cut &&
                  (cut ? !failure : failure && strstr(failure + 1, "USB connection status: failed enumeration\r\n")),
                  "interfaces interleave globally and equal-key failures survive or roll back together");
            if (usb_reverse) check(!strcmp(output, interleaved), "interface and failure order survives discovery reversal");
            else {
                check(used < sizeof interleaved, "interleaved topology fits the comparison buffer");
                if (used < sizeof interleaved) strcpy(interleaved, output);
            }
        }
        if (usb_mode == USB_FIRST_KEY_DENIED)
            check(!ok && strstr(output, "USB request stage: device driver key\r\n") &&
                  strstr(output, "Windows refused this request without administrator rights."),
                  "first driver-key denial is distinct from an unjoined node");
        if (usb_mode == USB_REPEAT_LIVE_MAPPING)
            check(!ok && usb_configs == 4 && usb_reports == 1 &&
                  strstr(output, "USB connection status: changed while read") &&
                  !strstr(output, "USB descriptors"),
                  "a live conflicting interface defeats the single-interface fallback");
        if (usb_mode == USB_REPEAT_REPLACED)
            check(!ok && usb_configs == 4 && usb_reports == 1 &&
                  strstr(output, "USB connection status: changed while read") &&
                  !strstr(output, "USB descriptors"), "equal repeat bytes cannot hide a replaced connection");
        if (usb_mode == USB_DESC_BAD_PREFIX || usb_mode == USB_DESC_OVERSIZE)
            check(!ok && usb_reports == 1 && strstr(output, "Descriptor read status: malformed") &&
                  !strstr(output, "Items\r\n"), "descriptor reply byte count must fit both ends of the buffer");
        if (usb_mode >= USB_DESC_CHANGED_HEADER && usb_mode <= USB_DESC_DENIED)
            check((usb_mode == USB_DESC_UNREAD_HEADER ? ok != 0 : !ok) && !usb_reports && usb_configs >= 1 && usb_configs <= 2 &&
                  strstr(output, usb_mode == USB_DESC_DENIED ?
                         "Descriptor read status: refused" : "USB request stage: configuration"),
                  "unproved configurations stop before any report descriptor request");
        if (usb_mode >= USB_NAME_BAD_LENGTH && usb_mode <= USB_INFO_DENIED)
            check(!ok && !usb_ports && !usb_configs &&
                  strstr(output, usb_mode <= USB_NAME_DENIED ?
                         "USB request stage: root hub name" : "USB request stage: hub information") &&
                  strstr(output, usb_mode == USB_NAME_DENIED || usb_mode == USB_INFO_DENIED ?
                         "USB connection status: refused" : "USB connection status: malformed"),
                  "name and hub information failures preserve the public request stage and outcome");
        if (usb_mode == USB_ALIAS_DENIED)
            check(!ok && usb_aliases == 10 && usb_configs == 2 &&
                  strstr(output, "USB controller alias: HCD2") &&
                  strstr(output, "Windows refused this request without administrator rights."),
                  "denied alias is reported and absent aliases do not stop discovery");
        if (usb_mode == USB_SPLIT_TIE) {
            check(used < sizeof tied, "slot tie fixture keeps the complete hub view");
            if (used < sizeof tied) strcpy(tied, output);
        }
        if (usb_mode == USB_SPLIT_TIE_REVERSED)
            check(used < sizeof tied && !strcmp(tied, output),
                  "reversing live slots preserves all hub view bytes and withholds the tied reference");
        if (usb_mode == USB_MALFORMED_PROOF || (usb_mode == USB_ZERO_BYTE_MAIN || usb_mode == USB_ZERO_FIELD_SIZE))
            check(!ok && usb_reports == 1 && strstr(output, "USB descriptors") &&
                  strstr(output, "Descriptor read status: malformed") && !strstr(output, "Items\r\n"),
                  "an invalid Main item or tail permits only configuration through live class fallback");
        if (usb_mode == USB_OTHER_INTERFACE)
            check(!ok && usb_reports == 1 && strstr(output, "1 (usage unknown)") &&
                  !strstr(output, "USB descriptors") && !strstr(output, "Length as read:"),
                  "a class collection on another interface leaves a short report unclassified");
        if (usb_mode == USB_SINGLE_INTERFACE)
            check(!ok && usb_reports == 1 && usb_configs == 4 && strstr(output, "USB descriptors") &&
                  strstr(output, "Length as read: 104") && !strstr(output, "Items\r\n"),
                  "single-interface fallback requires a live class read and repeats the configuration");
        if (usb_mode == USB_SINGLE_INTERFACE || usb_mode == 7) {
            struct usb_bounded_fixture f;
            struct cf_output dest = {usb_bounded_write, NULL, 0};
            dest.context = &f;
            f.r = &r;
            f.fact = usb_mode == 7 ? NULL : &fact;
            f.pending = &pending;
            f.budget = &budget;
            f.room = usb_mode == 7 ? 720 : 900;
            f.capture = 0;
            usb_configs = usb_reports = usb_ports = usb_join_reads = 0;
            usb_waits = usb_cancels = r4_signalled = 0;
            memset(&budget, 0, sizeof budget);
            reset();
            check(cf_report(&dest, usb_bounded_part, hid_capped_flush, &f) == CF_INCOMPLETE &&
                  usb_reports == 1 && !usb_files, "bounded USB part keeps the descriptor request ledger");
            if (usb_mode == USB_SINGLE_INTERFACE)
                check(strstr(output, "Length as read: 104\r\nDeclared length: 105\r\n"
                                     "Descriptor read status: short\r\n") &&
                      strstr(output, "The report descriptor is 104 bytes; 105 were declared.") &&
                      strstr(output, "After the cut, not judged.") && !strstr(output, "Items\r\n"),
                      "the same device keeps short lengths and F3 when its configuration hits the part cap");
            else {
                check(pending.request && usb_cancels == 1 &&
                      strstr(output, "USB request stage: report descriptor\r\nPort path: 1\r\n"
                                     "Interface: 2\r\nDescriptor read status: timed out\r\n"),
                      "a pending request keeps its complete deadline outcome at the part cap");
                r4_signalled = 1;
                check(cf_r4_poll(&pending), "bounded-part timeout is reclaimed after completion");
            }
        }
        if (usb_mode == USB_FULL_RENDER_CUT)
            check(!ok && usb_reports == 1 && usb_ports == 2 &&
                  strstr(output, "Length as read: 12105\r\nDeclared length: 12105\r\n") &&
                  strstr(output, "After the cut, not judged.") &&
                  !strstr(output, "Descriptor read status: short") &&
                  !strstr(output, "the interrupt IN endpoint carries"),
                  "a fully acquired report keeps equal lengths and skips findings when its render is cut");
        if (usb_mode == USB_SHORT_THEN_CUT) {
            const char *full = strstr(output, "Length as read: 12105");
            const char *items = strstr(output, "Items\r\n");
            check(!ok && usb_reports == 2 && usb_ports == 4 &&
                  strstr(output, "Length as read: 104\r\nDeclared length: 105\r\nDescriptor read status: short\r\n") &&
                  strstr(output, "The report descriptor is 104 bytes; 105 were declared.") &&
                  strstr(output, "Length as read: 12105\r\nDeclared length: 12105\r\n") &&
                  strstr(output, "After the cut, not judged.") && full && (!items || items > full),
                  "the measured short lengths and finding survive a subsequent descriptor render cut");
        }
        if (usb_mode == USB_SIBLING_PIPES_CHANGED)
            check(!ok && usb_sibling_requests == 6 && usb_reports == 2 && usb_ports == 2 &&
                  strstr(output, "USB connection status: changed while read") &&
                  strstr(output, "Interface: 1\r\n") && !strstr(output, "Interface: 2\r\n") &&
                  strstr(output, "1 other HID collections"),
                  "live pipe change leaves the independent sibling and only its usage counts");
        if (usb_sibling_recheck() && usb_mode != USB_SIBLING_PIPES_CHANGED)
            check(!ok && usb_sibling_requests == 6 && usb_reports == 2 && usb_ports == 2 &&
                  strstr(output, "USB request stage: connection recheck") &&
                  strstr(output, usb_mode == USB_SIBLING_KEY_MISSING ?
                         "USB connection status: refused" : "USB connection status: changed while read") &&
                  !strstr(output, "VID: 0430") && !strstr(output, "other HID collections"),
                  "shared recheck failure discards both staged interfaces and their counts");
        if (usb_mode >= USB_ALLOC_REQUEST && usb_mode <= USB_ALLOC_ROW)
            check(!ok && usb_alloc_failures == 1 && !usb_files && !pending.request &&
                  !strstr(output, "Items\r\n") &&
                  (usb_mode == USB_ALLOC_REQUEST || usb_mode == USB_ALLOC_ROW || !usb_aliases),
                  "one failing USB allocation leaves no pending request or unverified output");
        if (usb_subset_alternate())
            check(ok && usb_configs == 2 && usb_reports == 1 &&
                  strstr(output, "the interrupt IN endpoint carries 4:"),
                  "an alternate cannot match only a proper subset of the interface pipes");
        if (usb_mode == USB_AMBIGUOUS_ENDPOINT)
            check(ok && usb_reports == 1 && strstr(output, "Items\r\n") &&
                  !strstr(output, "the interrupt IN endpoint carries"),
                  "a pipe shared by interface candidates cannot support F1");
        if (usb_mode == USB_DENIED_HUB)
            check(!ok && usb_aliases == 10 && !usb_ports && !usb_configs && !usb_reports &&
                  strstr(output, "USB request stage: hub open\r\n") &&
                  strstr(output, "USB hub could not be opened.\r\nWindows refused this request without administrator rights.\r\n"),
                  "denied hub open records refusal and starts no hub requests");
    }
    fixture_touch_stack = 0;
    fixture_driver = NULL;
    usb_mode = usb_report_fixture = usb_ordering = usb_reverse = 0;
}


/* The port-local recheck has to coexist with a report-wide class enumeration. */
static unsigned scale_devices, scale_enums, scale_tiers, scale_hid_reads, scale_pci_reads;
static unsigned scale_location_reads, scale_leaves, scale_enum_ends;
static int scale_move_hid, scale_hid_moved;

static unsigned scale_ports(void)
{
    return scale_devices / scale_leaves;
}

static unsigned scale_hub_node(unsigned branch, unsigned tier)
{
    return 50 + branch * 4 + tier;
}

static HANDLE scale_open(void *ctx, const char *name, DWORD access, DWORD sharing,
                         DWORD disposition, DWORD flags, DWORD *error)
{
    unsigned branch, tier;
    char path[24];
    for (branch = 0; branch < scale_leaves; ++branch)
        for (tier = 0; tier < scale_tiers; ++tier) {
            sprintf(path, "\\\\.\\PRIVATE_HUB_%u", scale_hub_node(branch, tier));
            if (strcmp(path, name)) continue;
            check(!usb_files, "parent hub closed before opening downstream hub");
            if (scale_move_hid && branch == 1 && tier + 1 == scale_tiers) {
                check(scale_enum_ends == 1 && scale_enums == scale_devices,
                      "first leaf hub mapped all HID entries before the parent change");
                scale_hid_moved = 1;
            }
            ++usb_files;
            *error = ERROR_SUCCESS;
            return (HANDLE)(500 + scale_hub_node(branch, tier));
        }
    return usb_open(ctx, name, access, sharing, disposition, flags, error);
}

static ULONG WINAPI scale_parent(PULONG parent, ULONG node, ULONG flags)
{
    (void)flags;
    if (node >= 300 && node < 300 + scale_devices)
        *parent = scale_hid_moved && node == 300 + scale_ports() ? 200 : node - 100;
    else if (node >= 200 && node < 200 + scale_devices) *parent = node - 100;
    else if (node >= 100 && node < 100 + scale_devices)
        *parent = scale_tiers ? scale_hub_node((node - 100) / scale_ports(), scale_tiers - 1) : 37;
    else if (node >= 50 && node < 90) *parent = (node - 50) % 4 ? node - 1 : 37;
    else if (node == 37) *parent = 38;
    else return 0x0d;
    return 0;
}

static ULONG WINAPI scale_id(ULONG node, PCHAR id, ULONG cap, ULONG flags)
{
    if (node >= 300 && node < 300 + scale_devices) {
        ++scale_hid_reads;
        return usb_cm_id(36, id, cap, flags);
    }
    if (node >= 200 && node < 200 + scale_devices)
        strcpy(id, "USB\\VID_0430&PID_056A&MI_02\\PRIVATE_INTERFACE");
    else if (node >= 100 && node < 100 + scale_devices) return usb_cm_id(35, id, cap, flags);
    else if (node >= 50 && node < 90)
        strcpy(id, "USB\\VID_1234&PID_0001\\PRIVATE_TIER");
    else if (node >= 400 && node < 400 + scale_devices / 2)
        strcpy(id, "USB\\VID_1234&PID_5678\\PRIVATE_STORAGE");
    else return usb_cm_id(node, id, cap, flags);
    return 0;
}

static ULONG WINAPI scale_property(ULONG node, ULONG prop, PULONG type, void *data,
                                  PULONG size, ULONG flags)
{
    char key[24];
    unsigned port;
    if (prop == 14 && ((node >= 50 && node < 90) ||
                       (node >= 100 && node < 100 + scale_devices))) {
        if (node < 90) port = (node - 50) % 4 ? 1 : 1 + (node - 50) / 4;
        else {
            ++scale_location_reads;
            port = 1 + (node - 100) % scale_ports();
        }
        sprintf(key, "Port_#%04u.Hub_#0001", port);
        if (*size < strlen(key) + 1) return 1;
        *size = strlen(key) + 1;
        *type = REG_SZ;
        memcpy(data, key, *size);
        return 0;
    }
    if (node >= 100 && node < 100 + scale_devices) {
        if (prop != 10) return usb_cm_property(35, prop, type, data, size, flags);
        sprintf(key, "PRIVATE_%u", (unsigned)(node - 99));
        if (*size < strlen(key) + 1) return 1;
        *size = strlen(key) + 1;
        *type = REG_SZ;
        memcpy(data, key, *size);
        return 0;
    }
    if (node >= 400 && node < 400 + scale_devices / 2 && prop == 10) {
        sprintf(key, "PRIVATE_STORAGE_%u", (unsigned)(node - 400));
        if (*size < strlen(key) + 1) return 1;
        *size = strlen(key) + 1;
        *type = REG_SZ;
        memcpy(data, key, *size);
        return 0;
    }
    if (node == 38 && prop == 2) ++scale_pci_reads;
    if (node == 38 && (prop == 22 || prop == 29)) return 1;
    return usb_cm_property(node, prop, type, data, size, flags);
}

static ULONG WINAPI scale_child(PULONG child, ULONG node, ULONG flags)
{
    (void)flags;
    if ((node >= 100 && node < 100 + scale_devices) ||
        (node >= 200 && node < 200 + scale_devices)) {
        *child = node + 100;
        return 0;
    }
    return 0x0d;
}

static ULONG WINAPI scale_sibling(PULONG child, ULONG node, ULONG flags)
{
    (void)child;
    (void)node;
    (void)flags;
    return 0x0d;
}

static BOOL WINAPI scale_interface(HDEVINFO set, PSP_DEVINFO_DATA node, const GUID *guid,
                                   DWORD ordinal, PSP_DEVICE_INTERFACE_DATA iface)
{
    if (set == (HDEVINFO)7 && ordinal < scale_devices) {
        ++scale_enums;
        iface->Flags = ordinal;
        return TRUE;
    }
    if (set == (HDEVINFO)7 && ordinal == scale_devices) ++scale_enum_ends;
    return usb_interface(set, node, guid, ordinal ? ordinal : scale_devices, iface);
}

static BOOL WINAPI scale_detail(HDEVINFO set, PSP_DEVICE_INTERFACE_DATA iface,
    CF_SP_INTERFACE_DETAIL *detail, DWORD size, PDWORD needed, PSP_DEVINFO_DATA node)
{
    BOOL ok = usb_detail(set, iface, detail, size, needed, node);
    if (ok) node->DevInst = 300 + iface->Flags;
    return ok;
}

static BOOL scale_submit(void *ctx, HANDLE file, DWORD code, void *in, DWORD in_size,
                         void *outp, DWORD cap, DWORD *got, OVERLAPPED *io, DWORD *error)
{
    ULONG port, handle = (ULONG)file;
    unsigned branch = handle >= 550 ? (handle - 550) / 4 : 0;
    unsigned tier = handle >= 550 ? (handle - 550) % 4 : 0;
    int leaf = !scale_tiers || (handle >= 550 && tier + 1 == scale_tiers);
    BOOL ok;
    if (handle >= 400 && !leaf && code == CF_USB_CONNECTION_NAME) {
        CF_USB_PORT_NAME *name = outp;
        char path[24];
        unsigned i, node = handle == 400 ? scale_hub_node(name->ConnectionIndex - 1, 0) :
                                          scale_hub_node(branch, tier + 1);
        sprintf(path, "PRIVATE_HUB_%u", node);
        name->ActualLength = 8 + (strlen(path) + 1) * sizeof(WCHAR);
        if (cap >= name->ActualLength)
            for (i = 0; i <= strlen(path); ++i) name->Name[i] = path[i];
        *got = cap < name->ActualLength ? cap : name->ActualLength;
        return TRUE;
    }
    if (handle >= 400 && leaf && code == CF_USB_CONNECTION_DRIVERKEY_NAME) {
        CF_USB_PORT_NAME *name = outp;
        char key[24];
        unsigned i;
        sprintf(key, "PRIVATE_%u", (unsigned)name->ConnectionIndex + branch * scale_ports());
        name->ActualLength = 8 + (strlen(key) + 1) * sizeof(WCHAR);
        if (cap >= name->ActualLength)
            for (i = 0; i <= strlen(key); ++i) name->Name[i] = key[i];
        *got = cap < name->ActualLength ? cap : name->ActualLength;
        return TRUE;
    }
    if (handle >= 400 && (code == CF_USB_CONNECTION_INFORMATION_EX ||
                               code == CF_USB_DESCRIPTOR_FROM_CONNECTION)) {
        port = *(ULONG *)in;
        *(ULONG *)in = 1;
        ok = usb_submit(ctx, (HANDLE)400, code, in, in_size, outp, cap, got, io, error);
        if (ok && code == CF_USB_CONNECTION_INFORMATION_EX && !leaf)
            ((CF_USB_CONNECTION_INFO_EX *)outp)->DeviceIsHub = 1;
        *(ULONG *)outp = port;
        return ok;
    }
    ok = usb_submit(ctx, handle >= 400 ? (HANDLE)400 : file, code, in, in_size, outp, cap, got, io, error);
    if (ok && handle >= 400 && code == CF_USB_NODE_INFORMATION_IOCTL)
        ((CF_USB_NODE_INFORMATION *)outp)->u.HubInformation.bNumberOfPorts =
            (BYTE)(leaf ? scale_ports() : handle == 400 ? scale_leaves : 1);
    return ok;
}

static void test_usb_scale(void)
{
    static struct cf_pnp_node nodes[140];
    static struct cf_hid_fact facts[40];
    struct cf_pnp_index index;
    struct cf_readers r;
    struct cf_read_budget budget;
    struct cf_r4_pending pending;
    struct cf_output out = { collect, NULL, 0 };
    static const unsigned cases[][3] = {
        {0, 1, 20}, {0, 1, 40}, {2, 2, 20}, {2, 2, 40}, {4, 2, 20}, {4, 2, 40},
        {2, 5, 40}, {2, 10, 40}, {4, 5, 40}, {4, 10, 40},
        {2, 2, 20}
    };
    unsigned i, count, run;
    usb_mode = 19;
    usb_report_fixture = 1;
    r4_fake_init(&r);
    r.nt = 1;
    r.io.open = scale_open;
    r.io.event = usb_event;
    r.io.submit = scale_submit;
    r.io.close = usb_close;
    r.io.error = hid_last_error;
    r.pnp.id = scale_id;
    r.pnp.cm_property = scale_property;
    r.pnp.parent = scale_parent;
    r.pnp.child = scale_child;
    r.pnp.sibling = scale_sibling;
    r.pnp.devices = hid_devices;
    r.pnp.next_interface = scale_interface;
    r.pnp.detail = scale_detail;
    r.pnp.property = hid_property;
    r.pnp.destroy = hid_destroy;
    r.hid.guid = hid_get_guid;
    r.hid.attributes = usb_attrs;
    r.hid.preparsed = usb_preparsed;
    r.hid.free_preparsed = usb_free;
    r.hid.caps = usb_caps;
    r.hid.links = hid_links;
    r.hid.values = hid_values;
    r.hid.buttons = hid_buttons;
    r.index = &index;
    for (run = 0; run < sizeof cases / sizeof cases[0]; ++run) {
        scale_tiers = cases[run][0];
        scale_leaves = cases[run][1];
        scale_devices = cases[run][2];
        scale_move_hid = run + 1 == sizeof cases / sizeof cases[0];
        scale_hid_moved = 0;
        memset(&index, 0, sizeof index);
        memset(nodes, 0, sizeof nodes);
        memset(facts, 0, sizeof facts);
        memset(&budget, 0, sizeof budget);
        memset(&pending, 0, sizeof pending);
        index.nodes = nodes;
        index.complete = 1;
        for (i = 0; i < scale_devices; ++i) {
            nodes[index.count++].data.DevInst = 100 + i;
            nodes[index.count++].data.DevInst = 200 + i;
            nodes[index.count].enumerator = 1;
            nodes[index.count++].data.DevInst = 300 + i;
            facts[i].node = 300 + i;
            facts[i].physical = 100 + i;
            facts[i].vid = 0x0430;
            facts[i].pid = 0x056a;
            facts[i].revision = 0x0100;
            facts[i].page = 0x000d;
            facts[i].usage = 4;
            facts[i].interface_number = 2;
            facts[i].physical_known = facts[i].classified = facts[i].attributes = facts[i].interface_known = 1;
        }
        for (i = 0; i < scale_devices / 2; ++i)
            nodes[index.count++].data.DevInst = 400 + i;
        reset();
        scale_location_reads = scale_enum_ends = 0;
        scale_hid_reads = scale_pci_reads = scale_enums = usb_reports = usb_files = 0;
        budget.calls = CF_READ_RESERVE;
        cf_usb_report(&out, &r, &budget, &pending, 1, facts, scale_devices, NULL, NULL);
        count = 0;
        {
            const char *row = output;
            while ((row = strstr(row, "USB descriptors")) != NULL) {
                ++count;
                ++row;
            }
        }
        if (scale_move_hid) {
            check(scale_hid_moved && count == scale_devices - 1 &&
                  !strstr(output, "see Device ") &&
                  strstr(output, "USB request stage: connection recheck\r\nPort path: 2.1.1\r\nUSB connection status: changed while read\r\n") &&
                  !strstr(output, "Stopped at the read limit."),
                  "HID reparented after the first hub cannot publish for its old physical node");
            continue;
        }
        printf("SCALE %u tiers, %u leaves, %u devices: %lu calls, %u rows, %u HID entries\n",
               scale_tiers, scale_leaves, scale_devices, budget.calls - CF_READ_RESERVE, count, scale_enums);
        check(scale_hid_reads == 2 * scale_devices && scale_pci_reads == scale_leaves,
              "SCALE reads HID maps once and controller ancestry once per leaf hub");
        check(scale_location_reads == 2 * scale_devices,
              "SCALE child checks reuse the physical node read in each evidence pass");
        check(usb_reports == scale_devices && count == scale_devices && !usb_files &&
              scale_enums == scale_devices && scale_enum_ends == 1 &&
              budget.calls <= CF_READ_RESERVE + 100 * scale_devices &&
              !strstr(output, "Stopped at the read limit."), "SCALE bounds USB/HID publication calls and retains all rows");
    }
    scale_move_hid = scale_hid_moved = 0;
    {
        struct cf_hub_ancestry hub;
        struct cf_usb_node node;
        char scratch[CF_PNP_BUFFER];
        memset(&hub, 0, sizeof hub);
        memset(&budget, 0, sizeof budget);
        cf_r4_usb_walk(&r, &budget, 100, &node, scratch, &hub, NULL);
        check(hub.node == scale_hub_node(0, scale_tiers - 1) &&
              node.route.depth == 3 && node.route.ports[0] == 1,
              "first port establishes the walked hub branch");
        cf_r4_usb_walk(&r, &budget, 100 + scale_ports() + 1, &node, scratch, &hub, NULL);
        check(node.route.depth == 3 && node.route.ports[0] == 2 &&
              node.route.ports[1] == 1 && node.route.ports[2] == 2,
              "port whose parent differs from the walked hub retains its own route");
    }
    usb_mode = usb_report_fixture = 0;
}

enum usb_boundary {BOUND_PORTS, BOUND_DEVICES, BOUND_HUBS, BOUND_DEPTH, BOUND_CYCLE, BOUND_CONTROLLERS, BOUND_MIXED};
static enum usb_boundary usb_boundary;
static unsigned usb_boundary_size, usb_boundary_reads, usb_boundary_opened, usb_boundary_active;

static HANDLE boundary_open(void *context, const char *name, DWORD access, DWORD sharing,
                            DWORD disposition, DWORD flags, DWORD *error)
{
    unsigned node = 300;
    (void)context;
    (void)access;
    (void)sharing;
    (void)disposition;
    (void)flags;
    *error = ERROR_FILE_NOT_FOUND;
    if (!strncmp(name, "\\\\.\\HCD", 7)) {
        if (strcmp(name, "\\\\.\\HCD4")) return INVALID_HANDLE_VALUE;
    } else if (usb_boundary == BOUND_CONTROLLERS &&
               sscanf(name, "PRIVATE_CONTROLLER%u", &node) == 1) {
        node += 301;
    } else {
        check(sscanf(name, "\\\\.\\PRIVATE_HUB%u", &node) == 1, "bounded topology uses its private hub name");
        node += 400;
        ++usb_boundary_opened;
    }
    check(!usb_boundary_active, "bounded topology closes every upstream handle");
    ++usb_boundary_active;
    return (HANDLE)node;
}

static void boundary_close(void *context, HANDLE handle)
{
    (void)context;
    if (handle != (HANDLE)200) --usb_boundary_active;
}

static BOOL boundary_submit(void *context, HANDLE handle, DWORD code, void *in, DWORD in_size,
                            void *outp, DWORD cap, DWORD *got, OVERLAPPED *io, DWORD *error)
{
    unsigned node = (unsigned)handle, port = in ? *(ULONG *)in : 0, child, prefix;
    unsigned ports = 0, i;
    char name[32];
    WCHAR *wide;
    (void)context;
    (void)in_size;
    (void)io;
    *error = ERROR_NOT_SUPPORTED;
    if (node >= 400 && code == CF_USB_NODE_INFORMATION_IOCTL) {
        CF_USB_NODE_INFORMATION *info = outp;
        if (usb_boundary == BOUND_PORTS)
            ports = node == 400 ? 16 : node == 416 ? usb_boundary_size : 255;
        if (usb_boundary == BOUND_DEVICES)
            ports = node == 400 ? 5 : node == 404 ? usb_boundary_size : node == 405 ? 0 : 255;
        if (usb_boundary == BOUND_HUBS)
            ports = node == 400 ? 255 : node == 401 ? usb_boundary_size : 0;
        if (usb_boundary == BOUND_DEPTH || usb_boundary == BOUND_CYCLE)
            ports = node < 407U + usb_boundary_size;
        if (usb_boundary == BOUND_MIXED) ports = usb_boundary_size;
        info->u.HubInformation.bNumberOfPorts = (BYTE)ports;
        *got = sizeof *info;
        return TRUE;
    }
    if (code == CF_USB_CONNECTION_INFORMATION_EX) {
        CF_USB_CONNECTION_INFO_EX *info = outp;
        ++usb_boundary_reads;
        memset(info, 0, cap);
        info->ConnectionIndex = port;
        *got = 35;
        if (usb_boundary == BOUND_PORTS && node != 400) return TRUE;
        if (usb_boundary == BOUND_MIXED) {
            info->ConnectionStatus = port == 1 ? 1 : 2;
            info->DeviceAddress = 2;
            info->DeviceDescriptor.bLength = 18;
            info->DeviceDescriptor.bDescriptorType = 1;
            info->DeviceDescriptor.bNumConfigurations = 1;
            info->DeviceDescriptor.idVendor = 0x04f3;
            info->DeviceDescriptor.idProduct = 0x2d4a;
            return TRUE;
        }
        info->ConnectionStatus = 1;
        info->CurrentConfigurationValue = 1;
        info->DeviceAddress = 2;
        info->DeviceIsHub = usb_boundary != BOUND_DEVICES || node == 400;
        info->DeviceDescriptor.bLength = 18;
        info->DeviceDescriptor.bDescriptorType = 1;
        info->DeviceDescriptor.bNumConfigurations = 1;
        info->DeviceDescriptor.bDeviceClass = info->DeviceIsHub ? 9 : 8;
        return TRUE;
    }
    if (code != CF_USB_ROOT_HUB_NAME && code != CF_USB_CONNECTION_NAME) return FALSE;
    child = !port ? node - 300 : usb_boundary == BOUND_CYCLE ? 0 :
            node == 400 ? port : usb_boundary == BOUND_HUBS ? 256 : node - 399;
    prefix = port ? 8 : 4;
    sprintf(name, "PRIVATE_HUB%u", child);
    ((DWORD *)outp)[!!port] = prefix + 2 * (strlen(name) + 1);
    if (cap >= ((DWORD *)outp)[!!port]) {
        wide = (WCHAR *)((BYTE *)outp + prefix);
        for (i = 0; i <= strlen(name); ++i) wide[i] = name[i];
    }
    *got = cap;
    return TRUE;
}

static BOOL WINAPI boundary_interface(HDEVINFO set, PSP_DEVINFO_DATA node, const GUID *guid,
                                      DWORD index, PSP_DEVICE_INTERFACE_DATA iface)
{
    check(set == (HDEVINFO)11 && !node && guid->Data1 == 0x3abf6f2d && iface->cbSize == 28,
          "controller boundary enumerates present host-controller interfaces");
    if (index >= usb_boundary_size) {
        hid_error = ERROR_NO_MORE_ITEMS;
        return FALSE;
    }
    iface->Reserved = index;
    return TRUE;
}

static BOOL WINAPI boundary_detail(HDEVINFO set, PSP_DEVICE_INTERFACE_DATA iface,
                                    CF_SP_INTERFACE_DETAIL *detail, DWORD cap, PDWORD needed,
                                    PSP_DEVINFO_DATA node)
{
    char name[32];
    (void)set;
    sprintf(name, "PRIVATE_CONTROLLER%u", (unsigned)iface->Reserved);
    *needed = 4 + strlen(name) + 1;
    if (!detail) {
        hid_error = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    check(cap == *needed && detail->cbSize == 5 && node->cbSize == 28,
          "controller boundary uses the bounded interface detail ABI");
    strcpy(detail->DevicePath, name);
    node->DevInst = (ULONG)iface->Reserved + 1;
    return TRUE;
}

static void test_usb_boundaries(void)
{
    static const unsigned limit_size[] = {239, 254, 0, 0, 0, 63};
    struct cf_readers r;
    struct cf_read_budget budget;
    struct cf_r4_pending pending;
    unsigned over;
    int ok;

    memset(&budget, 0, sizeof budget);
    budget.calls = CF_READ_CALLS - 1;
    check(cf_r4_charge(&budget, 1, 0) && !cf_r4_charge(&budget, 1, 0) &&
          budget.calls == CF_READ_CALLS && budget.cut, "total external calls stop at the exact allowance");

    for (usb_boundary = BOUND_PORTS; usb_boundary <= BOUND_CONTROLLERS; ++usb_boundary)
        for (over = 0; over <= 1; ++over) {
            if (usb_boundary == BOUND_CYCLE && over) break;
            r4_fake_init(&r);
            r.io.open = boundary_open;
            r.io.event = usb_event;
            r.io.submit = boundary_submit;
            r.io.close = boundary_close;
            if (usb_boundary == BOUND_CONTROLLERS) {
                r.pnp.devices = hid_devices;
                r.pnp.next_interface = boundary_interface;
                r.pnp.detail = boundary_detail;
                r.pnp.destroy = hid_destroy;
                r.io.error = hid_last_error;
            }
            memset(&budget, 0, sizeof budget);
            memset(&pending, 0, sizeof pending);
            usb_boundary_size = limit_size[usb_boundary] + over;
            usb_boundary_active = usb_boundary_reads = usb_boundary_opened = 0;
            reset();
            ok = cf_usb_report(&out, &r, &budget, &pending, 1, NULL, 0, NULL, NULL);
            check(!usb_boundary_active && ok == !over &&
                  !!strstr(output, "Stopped at the read limit.") == !!over,
                  "topology boundaries preserve cleanup and report a limit only when more work exists");
            if (usb_boundary == BOUND_PORTS)
                check(usb_boundary_reads == 4096 && usb_boundary_opened == 17, "port request boundary includes rechecks");
            if (usb_boundary == BOUND_DEVICES)
                check(usb_boundary_reads == 2048 + over && usb_boundary_opened == (over ? 5U : 6U),
                      "connected device boundary stops before the extra device recheck");
            if (usb_boundary == BOUND_HUBS)
                check(usb_boundary_opened == (over ? 2U : 256U), "hub boundary prevents opening the extra distinct hub");
            if (usb_boundary == BOUND_DEPTH)
                check(usb_boundary_opened == 8 && usb_boundary_reads == 14, "depth boundary preserves seven numeric hops");
            if (usb_boundary == BOUND_CONTROLLERS)
                check(usb_boundary_opened == (over ? 0U : 64U) && !usb_boundary_reads,
                      "controller boundary counts distinct roots across interfaces and aliases");
            if (usb_boundary == BOUND_CYCLE)
                check(usb_boundary_opened == 1 && usb_boundary_reads == 2, "repeated root is never reopened as a child");
        }
}

#ifdef CF_USB_ITEM_LIMIT
static void test_usb_mixed_items(void)
{
    struct cf_readers r;
    struct cf_read_budget budget;
    struct cf_r4_pending pending;
    unsigned over;
    r4_fake_init(&r);
    r.io.open = boundary_open;
    r.io.event = usb_event;
    r.io.submit = boundary_submit;
    r.io.close = boundary_close;
    usb_boundary = BOUND_MIXED;
    for (over = 0; over <= 1; ++over) {
        usb_boundary_size = 3 + over;
        usb_boundary_active = usb_boundary_reads = 0;
        memset(&budget, 0, sizeof budget);
        memset(&pending, 0, sizeof pending);
        reset();
        check(!cf_usb_report(&out, &r, &budget, &pending, 1, NULL, 0, NULL, NULL) &&
              !usb_boundary_active && usb_boundary_reads == 4 + over &&
              strstr(output, "VID: 04F3") && strstr(output, "Port path: 2\r\n") &&
              strstr(output, "Port path: 3\r\n") && !strstr(output, "Port path: 4\r\n") &&
              !!strstr(output, "Stopped at the read limit.") == !!over,
              "one connected row and failed ports share the exact item limit");
    }
}
#endif
