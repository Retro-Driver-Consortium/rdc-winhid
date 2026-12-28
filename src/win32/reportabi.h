/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_REPORTABI_H
#define CF_REPORTABI_H

#include <windows.h>
#include <setupapi.h>
#include <stddef.h>

/* Windows 7 WDK usbioctl.h and usbspec.h, x86 user-mode contracts. */
#pragma pack(push, 1)
typedef struct {
    UCHAR bLength, bDescriptorType;
    USHORT bcdUSB;
    UCHAR bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0;
    USHORT idVendor, idProduct, bcdDevice;
    UCHAR iManufacturer, iProduct, iSerialNumber, bNumConfigurations;
} CF_USB_DEVICE_DESCRIPTOR;

typedef struct {
    UCHAR bLength, bDescriptorType, bEndpointAddress, bmAttributes;
    USHORT wMaxPacketSize;
    UCHAR bInterval;
} CF_USB_ENDPOINT_DESCRIPTOR;

typedef struct {
    CF_USB_ENDPOINT_DESCRIPTOR EndpointDescriptor;
    ULONG ScheduleOffset;
} CF_USB_PIPE_INFO;

#define CF_USB_CONNECTION(speed_type, speed_member) \
    ULONG ConnectionIndex; \
    CF_USB_DEVICE_DESCRIPTOR DeviceDescriptor; \
    UCHAR CurrentConfigurationValue; \
    speed_type speed_member; \
    BOOLEAN DeviceIsHub; \
    USHORT DeviceAddress; \
    ULONG NumberOfOpenPipes, ConnectionStatus; \
    CF_USB_PIPE_INFO PipeList[1]

typedef struct { CF_USB_CONNECTION(BOOLEAN, LowSpeed); } CF_USB_CONNECTION_INFO;
typedef struct { CF_USB_CONNECTION(UCHAR, Speed); } CF_USB_CONNECTION_INFO_EX;
#undef CF_USB_CONNECTION

typedef struct {
    ULONG ConnectionIndex;
    struct {
        UCHAR bmRequest, bRequest;
        USHORT wValue, wIndex, wLength;
    } SetupPacket;
    UCHAR Data[1];
} CF_USB_DESCRIPTOR_REQUEST;

typedef struct {
    UCHAR bDescriptorLength, bDescriptorType, bNumberOfPorts;
    USHORT wHubCharacteristics;
    UCHAR bPowerOnToPowerGood, bHubControlCurrent, bRemoveAndPowerMask[64];
    BOOLEAN HubIsBusPowered;
} CF_USB_HUB_INFORMATION;

typedef struct {
    ULONG NodeType;
    union {
        CF_USB_HUB_INFORMATION HubInformation;
        ULONG NumberOfInterfaces;
    } u;
} CF_USB_NODE_INFORMATION;

typedef struct { ULONG ActualLength; WCHAR Name[1]; } CF_USB_NAME;
typedef struct { ULONG ConnectionIndex, ActualLength; WCHAR Name[1]; } CF_USB_PORT_NAME;
#pragma pack(pop)

#define CF_USB_IOCTL(function) (0x220000UL | ((function) << 2))
#define CF_USB_ROOT_HUB_NAME CF_USB_IOCTL(258)
#define CF_USB_HCD_DRIVERKEY_NAME CF_USB_IOCTL(265)
#define CF_USB_NODE_INFORMATION_IOCTL CF_USB_IOCTL(258)
#define CF_USB_CONNECTION_INFORMATION CF_USB_IOCTL(259)
#define CF_USB_DESCRIPTOR_FROM_CONNECTION CF_USB_IOCTL(260)
#define CF_USB_CONNECTION_NAME CF_USB_IOCTL(261)
#define CF_USB_CONNECTION_DRIVERKEY_NAME CF_USB_IOCTL(264)
#define CF_USB_CONNECTION_INFORMATION_EX CF_USB_IOCTL(274)
#define CF_USB_HOST_CONTROLLER_GUID \
    {0x3abf6f2d, 0x71c4, 0x462a, {0x8a, 0x92, 0x1e, 0x68, 0x61, 0xe6, 0xaf, 0x27}}

/* Windows 7 WDK hidsdi.h and hidpi.h. No preparsed data layout. */
#pragma pack(push, 8)
typedef struct cf_hid_preparsed *CF_HID_PREPARSED;
typedef struct {
    ULONG Size;
    USHORT VendorID, ProductID, VersionNumber;
} CF_HIDD_ATTRIBUTES;

typedef struct {
    USHORT Usage, UsagePage;
    USHORT InputReportByteLength, OutputReportByteLength, FeatureReportByteLength;
    USHORT Reserved[17], NumberLinkCollectionNodes;
    USHORT NumberInputButtonCaps, NumberInputValueCaps, NumberInputDataIndices;
    USHORT NumberOutputButtonCaps, NumberOutputValueCaps, NumberOutputDataIndices;
    USHORT NumberFeatureButtonCaps, NumberFeatureValueCaps, NumberFeatureDataIndices;
} CF_HIDP_CAPS;

typedef struct {
    USHORT LinkUsage, LinkUsagePage, Parent, NumberOfChildren, NextSibling, FirstChild;
    ULONG Collection; /* Low eight bits are the type. */
    void *UserContext;
} CF_HIDP_LINK_COLLECTION_NODE;

typedef union {
    struct {
        USHORT UsageMin, UsageMax, StringMin, StringMax, DesignatorMin, DesignatorMax;
        USHORT DataIndexMin, DataIndexMax;
    } Range;
    struct {
        USHORT Usage, Reserved1, StringIndex, Reserved2, DesignatorIndex, Reserved3;
        USHORT DataIndex, Reserved4;
    } NotRange;
} CF_HIDP_USAGE;

#define CF_HID_CAP_PREFIX \
    USHORT UsagePage; \
    UCHAR ReportID; \
    BOOLEAN IsAlias; \
    USHORT BitField, LinkCollection, LinkUsage, LinkUsagePage; \
    BOOLEAN IsRange, IsStringRange, IsDesignatorRange, IsAbsolute

typedef struct {
    CF_HID_CAP_PREFIX;
    ULONG Reserved[10];
    CF_HIDP_USAGE Usage;
} CF_HIDP_BUTTON_CAPS;

typedef struct {
    CF_HID_CAP_PREFIX;
    BOOLEAN HasNull;
    UCHAR Reserved;
    USHORT BitSize, ReportCount, Reserved2[5];
    ULONG UnitsExp, Units;
    LONG LogicalMin, LogicalMax, PhysicalMin, PhysicalMax;
    CF_HIDP_USAGE Usage;
} CF_HIDP_VALUE_CAPS;
#undef CF_HID_CAP_PREFIX
#pragma pack(pop)

#define CF_HIDP_SUCCESS ((LONG)0x00110000L)
typedef void (WINAPI *cf_hid_guid_fn)(GUID *);
typedef BOOLEAN (WINAPI *cf_hid_attributes_fn)(HANDLE, CF_HIDD_ATTRIBUTES *);
typedef BOOLEAN (WINAPI *cf_hid_preparsed_fn)(HANDLE, CF_HID_PREPARSED *);
typedef BOOLEAN (WINAPI *cf_hid_free_fn)(CF_HID_PREPARSED);
typedef LONG (WINAPI *cf_hid_caps_fn)(CF_HID_PREPARSED, CF_HIDP_CAPS *);
typedef LONG (WINAPI *cf_hid_links_fn)(CF_HIDP_LINK_COLLECTION_NODE *, PULONG, CF_HID_PREPARSED);
typedef LONG (WINAPI *cf_hid_values_fn)(ULONG, CF_HIDP_VALUE_CAPS *, PUSHORT, CF_HID_PREPARSED);
typedef LONG (WINAPI *cf_hid_buttons_fn)(ULONG, CF_HIDP_BUTTON_CAPS *, PUSHORT, CF_HID_PREPARSED);

typedef HDEVINFO (WINAPI *cf_pnp_devs_fn)(const GUID *, PCSTR, HWND, DWORD);
typedef BOOL (WINAPI *cf_pnp_interface_fn)(HDEVINFO, PSP_DEVINFO_DATA, const GUID *,
                                           DWORD, PSP_DEVICE_INTERFACE_DATA);
#pragma pack(push, 1)
typedef struct { DWORD cbSize; CHAR DevicePath[1]; } CF_SP_INTERFACE_DETAIL;
#pragma pack(pop)
typedef BOOL (WINAPI *cf_pnp_detail_fn)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA,
    CF_SP_INTERFACE_DETAIL *, DWORD, PDWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *cf_pnp_node_fn)(HDEVINFO, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *cf_pnp_property_fn)(HDEVINFO, PSP_DEVINFO_DATA, DWORD,
                                         PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL (WINAPI *cf_pnp_destroy_fn)(HDEVINFO);
typedef ULONG (WINAPI *cf_cm_parent_fn)(PULONG, ULONG, ULONG);
typedef ULONG (WINAPI *cf_cm_id_fn)(ULONG, PCHAR, ULONG, ULONG);
typedef ULONG (WINAPI *cf_cm_property_fn)(ULONG, ULONG, PULONG, void *, PULONG, ULONG);

#define CF_ABI_ASSERT(name, expression) typedef char cf_abi_##name[(expression) ? 1 : -1]
CF_ABI_ASSERT(hub_node_size, sizeof(CF_USB_NODE_INFORMATION) == 76);
CF_ABI_ASSERT(hub_node_type, offsetof(CF_USB_NODE_INFORMATION, NodeType) == 0);
CF_ABI_ASSERT(hub_node_union, offsetof(CF_USB_NODE_INFORMATION, u) == 4);
CF_ABI_ASSERT(hub_node_ports, offsetof(CF_USB_HUB_INFORMATION, bNumberOfPorts) == 2);
CF_ABI_ASSERT(hub_name_size, sizeof(CF_USB_NAME) == 6);
CF_ABI_ASSERT(hub_name_length, offsetof(CF_USB_NAME, ActualLength) == 0);
CF_ABI_ASSERT(hub_name_data, offsetof(CF_USB_NAME, Name) == 4);
CF_ABI_ASSERT(port_name_size, sizeof(CF_USB_PORT_NAME) == 10);
CF_ABI_ASSERT(port_name_index, offsetof(CF_USB_PORT_NAME, ConnectionIndex) == 0);
CF_ABI_ASSERT(port_name_length, offsetof(CF_USB_PORT_NAME, ActualLength) == 4);
CF_ABI_ASSERT(port_name_data, offsetof(CF_USB_PORT_NAME, Name) == 8);
CF_ABI_ASSERT(legacy_pipes, offsetof(CF_USB_CONNECTION_INFO, PipeList) == 35);
CF_ABI_ASSERT(ex_pipes, offsetof(CF_USB_CONNECTION_INFO_EX, PipeList) == 35);
CF_ABI_ASSERT(setup_packet, sizeof(((CF_USB_DESCRIPTOR_REQUEST *)0)->SetupPacket) == 8);
CF_ABI_ASSERT(descriptor_data, offsetof(CF_USB_DESCRIPTOR_REQUEST, Data) == 12);
CF_ABI_ASSERT(attributes, sizeof(CF_HIDD_ATTRIBUTES) == 12);
CF_ABI_ASSERT(attribute_size, offsetof(CF_HIDD_ATTRIBUTES, Size) == 0);
CF_ABI_ASSERT(attribute_vid, offsetof(CF_HIDD_ATTRIBUTES, VendorID) == 4);
CF_ABI_ASSERT(attribute_pid, offsetof(CF_HIDD_ATTRIBUTES, ProductID) == 6);
CF_ABI_ASSERT(attribute_version, offsetof(CF_HIDD_ATTRIBUTES, VersionNumber) == 8);
CF_ABI_ASSERT(pipe, sizeof(CF_USB_PIPE_INFO) == 11);
CF_ABI_ASSERT(caps, sizeof(CF_HIDP_CAPS) == 64);
CF_ABI_ASSERT(value, sizeof(CF_HIDP_VALUE_CAPS) == 72);
CF_ABI_ASSERT(button, sizeof(CF_HIDP_BUTTON_CAPS) == 72);
/* The public x86 stride includes the pointer at offset 16. */
CF_ABI_ASSERT(link, sizeof(CF_HIDP_LINK_COLLECTION_NODE) == 20);
CF_ABI_ASSERT(link_context, offsetof(CF_HIDP_LINK_COLLECTION_NODE, UserContext) == 16);
CF_ABI_ASSERT(interface_data, sizeof(SP_DEVICE_INTERFACE_DATA) == 28);
CF_ABI_ASSERT(devinfo_data, sizeof(SP_DEVINFO_DATA) == 28);
CF_ABI_ASSERT(detail_data, sizeof(CF_SP_INTERFACE_DETAIL) == 5);
#undef CF_ABI_ASSERT
#endif
