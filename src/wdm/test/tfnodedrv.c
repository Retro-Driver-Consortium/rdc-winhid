/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Function nodes and profiles in RDCTOUCH.SYS (record 0030, sections 4 and 5): the lifecycle
 * kernel stubs with a composite USB lower stack in place of the harness's own. The device has
 * a keyboard interface 0 and a touch screen interface 1 under an interface association.
 */
#ifdef FNODE_DRIVER_INCLUDE
static NTSTATUS NodeCallDriver(PDEVICE_OBJECT device, PIRP irp);
static NTSTATUS NodeProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                             ULONG len, PVOID data, PULONG used);
#undef IoCallDriver
#define IoCallDriver NodeCallDriver
#undef IoGetDeviceProperty
#define IoGetDeviceProperty NodeProperty
#include "../../core/touch/bind/tbind.h"
static const struct tb_profile *NodeLookup(tw_u16 vid, tw_u16 pid, int mi, tw_u16 bcd, int cls);
#define tb_lookup NodeLookup
#ifndef FNODE_DRIVER_SOURCE
#define FNODE_DRIVER_SOURCE "../rdctouch.c"
#endif
#include FNODE_DRIVER_SOURCE
#undef tb_lookup
#else
#define FNODE_DRIVER_INCLUDE
#define RDCTOUCH_SOURCE "tfnodedrv.c"
#define main lifecycle_main
#include "trdclife.c"
#undef main
#undef IoCallDriver
#undef IoGetDeviceProperty

/* A single-contact touch screen: a tip bit and two 16-bit axes, no report id. */
static const UCHAR node_report[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x42,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07,
    0x81, 0x03, 0x05, 0x01, 0x26, 0xFF, 0x3F, 0x75, 0x10, 0x95, 0x01, 0x09,
    0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0, 0xC0,
};

/* The same screen as report 1, with Input Mode and the two switches of selective reporting
 * in one feature report, 3. */
static const UCHAR shared_report[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x42,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07,
    0x81, 0x03, 0x05, 0x01, 0x26, 0xFF, 0x3F, 0x75, 0x10, 0x95, 0x01, 0x09,
    0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0, 0xC0,
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x03,
    0x09, 0x22, 0xA1, 0x02, 0x09, 0x52, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02,
    0x09, 0x57, 0x09, 0x58, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0xB1, 0x02, 0x95, 0x06, 0xB1, 0x03,
    0xC0, 0xC0,
};

static const UCHAR node_device[] = {
    18, 1, 0, 2, 0xEF, 2, 1, 8, 0x09, 0x12, 0x08, 0x00, 0x00, 0x01, 0, 0, 0, 1
};

#define TOUCH_INTERFACE(cls) \
    9, 4, 1, 0, 1, cls, 0, 0, 0, \
    9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(node_report), 0, \
    7, 5, 0x82, 3, 8, 0, 10

static const UCHAR node_full[] = {
    9, 2, 67, 0, 2, 1, 0, 0xA0, 18,
    8, 11, 0, 2, 3, 0, 0, 0,
    9, 4, 0, 0, 1, 3, 1, 1, 0,
    9, 0x21, 0x11, 1, 0, 1, 0x22, 63, 0,
    7, 5, 0x81, 3, 8, 0, 10,
    TOUCH_INTERFACE(3)
};
static const UCHAR node_cut[] = {
    9, 2, 34, 0, 1, 1, 0, 0xA0, 18,
    TOUCH_INTERFACE(3)
};

/* One interface under an association descriptor one byte too long. */
static const UCHAR node_odd[] = {
    9, 2, 43, 0, 1, 1, 0, 0xA0, 18,
    9, 11, 1, 1, 3, 0, 0, 0, 0,
    TOUCH_INTERFACE(3)
};

static const WCHAR ids_function[] =
    L"USB\\VID_1209&PID_0008&REV_0100&MI_01\0USB\\VID_1209&PID_0008&MI_01\0";
static const WCHAR ids_missing[] =
    L"USB\\VID_1209&PID_0008&REV_0100&MI_03\0USB\\VID_1209&PID_0008&MI_03\0";
static const WCHAR ids_whole[] =
    L"USB\\VID_1209&PID_0008&REV_0100\0USB\\VID_1209&PID_0008\0";

static const struct tb_profile vendor_profile = {
    0x1209, 8, TB_MI_ANY, 0, 0xFFFF, 1, TB_CLASS_ANY, TB_TRANSPORT_VENDOR,
    "itm", 0, "-", NULL, "test-only vendor row", 1
};
static const struct tb_profile quirk_profile = {
    0x1209, 8, 1, 0, 0xFFFF, 1, 3, TB_TRANSPORT_HID, "hid", 1, "-", NULL, "test-only quirk row", 1
};

static const UCHAR *config, *hid_report = node_report;
static ULONG hid_report_bytes = sizeof(node_report);
static unsigned mode_stalls, feature_writes;
static ULONG config_bytes;
static const WCHAR *node_ids;
static ULONG node_ids_bytes;
static const struct tb_profile *forced;
static unsigned idle_requests, resets, lookups;
static int lookup_mi, lookup_class;

static const struct tb_profile *NodeLookup(tw_u16 vid, tw_u16 pid, int mi, tw_u16 bcd, int cls)
{
    CHECK(vid == 0x1209 && pid == 8 && bcd == 0x0100);
    lookups++;
    lookup_mi = mi;
    lookup_class = cls;
    return forced ? forced : tb_lookup(vid, pid, mi, bcd, cls);
}

static NTSTATUS NodeProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                             ULONG len, PVOID data, PULONG used)
{
    CHECK(device && prop == DevicePropertyHardwareID && len >= node_ids_bytes);
    if (!node_ids_bytes) return STATUS_UNSUCCESSFUL;
    memcpy(data, node_ids, node_ids_bytes);
    *used = node_ids_bytes;
    return STATUS_SUCCESS;
}

static void NodeSelect(PURB urb)
{
    PUSBD_INTERFACE_INFORMATION info = &urb->UrbSelectConfiguration.Interface;
    PUSBD_PIPE_INFORMATION pipe = &info->Pipes[0];

    if (!urb->UrbSelectConfiguration.ConfigurationDescriptor) {
        deselects++;
        return;
    }
    /* Interface 1 alone, at alternate 0. */
    CHECK(urb->UrbHeader.Length == GET_SELECT_CONFIGURATION_REQUEST_SIZE(1, 1));
    CHECK(info->Length == GET_USBD_INTERFACE_SIZE(1) && info->NumberOfPipes == 1);
    CHECK(info->InterfaceNumber == 1 && !info->AlternateSetting);
    CHECK(!memcmp(urb->UrbSelectConfiguration.ConfigurationDescriptor, config, config_bytes));
    CHECK(!pipe->PipeHandle && pipe->MaximumTransferSize == MAX_READ);
    pipe->EndpointAddress = 0x82;
    pipe->MaximumPacketSize = 8;
    pipe->Interval = 10;
    pipe->PipeType = UsbdPipeTypeInterrupt;
    pipe->PipeHandle = &interrupt_irp;
    urb->UrbSelectConfiguration.ConfigurationHandle = &selects;
    info->InterfaceHandle = &idle_requests;
    selects++;
}

static void NodeDescriptor(PURB urb)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *req = &urb->UrbControlDescriptorRequest;
    const UCHAR *data;
    ULONG bytes;

    CHECK(!req->Index);
    if (req->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE) {
        data = node_device;
        bytes = sizeof(node_device);
    } else if (req->DescriptorType == USB_CONFIGURATION_DESCRIPTOR_TYPE) {
        data = config;
        bytes = config_bytes;
    } else {
        CHECK(req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE);
        CHECK(req->Hdr.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE);
        CHECK(req->LanguageId == 1);
        data = hid_report;
        bytes = hid_report_bytes;
    }
    if (bytes > req->TransferBufferLength) bytes = req->TransferBufferLength;
    memcpy(req->TransferBuffer, data, bytes);
    req->TransferBufferLength = bytes;
}

static NTSTATUS NodeCallDriver(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    PURB urb;

    if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) return CallDriver(device, irp);
    CHECK(sp->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB);
    urb = sp->Parameters.Others.Argument1;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_CLASS_INTERFACE:
        if (hid_report == shared_report && urb->UrbControlVendorClassRequest.Request == 0x09) {
            CHECK(urb->UrbControlVendorClassRequest.Value == 0x0303);
            CHECK(urb->UrbControlVendorClassRequest.Index == 1);
            feature_writes++;
            if (!mode_stalls) break;
            mode_stalls--;
            urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
            CompleteLower(device, irp, STATUS_SUCCESS);
            return STATUS_SUCCESS;
        }
        /* The descriptor has no mode, selective or contact count feature: SET_IDLE alone. */
        CHECK(urb->UrbControlVendorClassRequest.Request == 0x0A);
        CHECK(!urb->UrbControlVendorClassRequest.Value);
        CHECK(urb->UrbControlVendorClassRequest.Index == 1);
        idle_requests++;
        break;
    case URB_FUNCTION_SELECT_CONFIGURATION:
        NodeSelect(urb);
        break;
    case URB_FUNCTION_RESET_PIPE:
        CHECK(urb->UrbPipeRequest.PipeHandle == &interrupt_irp);
        resets++;
        break;
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
        CHECK(level == DISPATCH_LEVEL && !interrupt_irp);
        CHECK(urb->UrbBulkOrInterruptTransfer.PipeHandle == &interrupt_irp);
        interrupt_irp = irp;
        return STATUS_PENDING;
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE:
        NodeDescriptor(urb);
        break;
    default:
        CHECK(0 && "a request a function node may not send");
    }
    urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    CompleteLower(device, irp, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static void CheckProfile(unsigned node_mi, unsigned flags, const char *decoder)
{
    const UCHAR *block;
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_PROFILE);
    CHECK(block != NULL);
    CHECK(rdch_get16(block + RDCH_SN_PROF_VID) == 0x1209);
    CHECK(rdch_get16(block + RDCH_SN_PROF_PID) == 8);
    CHECK(block[RDCH_SN_PROF_TRANSPORT] == TB_TRANSPORT_HID);
    CHECK(block[RDCH_SN_PROF_NODE_MI] == node_mi);
    CHECK(block[RDCH_SN_PROF_NODE_CLASS] == 3);
    CHECK(block[RDCH_SN_PROF_FLAGS] == flags);
    CHECK(!strcmp((const char *)block + RDCH_SN_PROF_DECODER, decoder));
    CHECK(!strcmp((const char *)block + RDCH_SN_PROF_START, "-"));
}

static void Served(void)
{
    TEST_IRP read;
    UCHAR report[8];
    static const UCHAR touch[] = {1, 0xFF, 0x3F, 0, 0};
    ULONG frames;

    Pnp(IRP_MN_START_DEVICE);
    CHECK(selects == 1 && idle_requests == 1 && lookups == 1);
    CHECK(lookup_mi == 1 && lookup_class == 3);
    CHECK(!extension.OwnsConfig && extension.Iface == 1);
    CHECK(extension.ReportLen == 5 && extension.ReadLen == 8);
    CheckProfile(1, RDCH_SN_PROF_F_DEFAULT | RDCH_SN_PROF_F_CLASS, "hid");
    /* The association spans two interfaces; the calibration still names this one. */
    CHECK(extension.CalibrationId[0] != 0);
    RunDpc();
    CHECK(interrupt_irp != NULL);
    frames = extension.Eng.st.frames;
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    memcpy(extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBuffer, touch, sizeof(touch));
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = sizeof(touch);
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    CHECK(extension.Eng.st.frames == frames + 1 && read.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(report[0] == TOUCH_REPORT_ABSOLUTE);
    puts("PASS the function node selects interface 1 alone and its touch reaches the class");

    /* A stalled read recovers on the function's own pipe and interface. */
    RunDpc();
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_STALL_PID);
    RunDpc();
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(resets == 1 && idle_requests == 2 && interrupt_irp);
    puts("PASS reader recovery resets the function's pipe and replays SET_IDLE to interface 1");

    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!interrupt_irp && !deselects);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(selects == 2 && !deselects && !extension.OwnsConfig);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && !interrupt_irp && selects == 2 && !deselects);
    puts("PASS the function node never deselects the configuration");
}

/* The lookup's walk refuses the association; the interface check of a whole device does not. */
static void OddAssociation(void)
{
    Pnp(IRP_MN_START_DEVICE);
    CHECK(selects == 1 && lookup_mi == TB_MI_WHOLE && lookup_class < 0);
    CheckProfile(0, RDCH_SN_PROF_F_DEFAULT | RDCH_SN_PROF_F_CLASS | RDCH_SN_PROF_F_WHOLE, "hid");
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    puts("PASS the profile block names the class the interface check read");
}

/* Hardware ids that cannot be read leave the release 1 route, with the node reported unknown. */
static void UnreadIds(void)
{
    Pnp(IRP_MN_START_DEVICE);
    CHECK(selects == 1 && lookup_mi == TB_MI_WHOLE && !extension.OwnsConfig);
    CheckProfile(0, RDCH_SN_PROF_F_DEFAULT | RDCH_SN_PROF_F_CLASS | RDCH_SN_PROF_F_NODE, "hid");
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    puts("PASS a node whose hardware ids were not read is reported as unknown");
}

/* Selective reporting written into the mode's own report does not count as the mode set. */
static void SharedMode(unsigned stalls)
{
    static UCHAR shared_config[sizeof(node_full)];
    memcpy(shared_config, node_full, sizeof(shared_config));
    shared_config[58] = sizeof(shared_report);
    config = shared_config;
    hid_report = shared_report;
    hid_report_bytes = sizeof(shared_report);
    mode_stalls = stalls;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!mode_stalls && idle_requests == 1);
    CHECK(feature_writes == (stalls ? stalls + 1 + (stalls == 1) : 2));
    CHECK(extension.ModeSet == (stalls < 2));
    /* A failed mode is recorded as the refusal of release 1. */
    CHECK(refusal_writes == (stalls < 2 ? 0U : 1U));
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    printf("PASS the mode's own result after %u stalls, with selective reporting in its report\n", stalls);
}

static void Refused(const char *name, ULONG detail)
{
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    CHECK(!selects && !idle_requests && !extension.Rd);
    CHECK(refusal_data && rdch_get32(refusal_data + RDCH_RF_DETAIL) == detail);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && !deselects);
    printf("PASS %s refused before any selection\n", name);
}

#define IDS(ids) (node_ids = (ids), node_ids_bytes = sizeof(ids))
#define CONFIG(c) (config = (c), config_bytes = sizeof(c))

int __cdecl main(int argc, char **argv)
{
    static DEVX node_extension;
    const char *name = argc == 2 ? argv[1] : "";

    setvbuf(stdout, NULL, _IONBF, 0);
    extension_pages = &node_extension;
    main_fiber = ConvertThreadToFiber(NULL);
    CHECK(main_fiber != NULL);
    lower.StackSize = 2;
    IDS(ids_function);
    CONFIG(node_full);
    CHECK(sizeof(node_full) == node_full[2] && sizeof(node_cut) == node_cut[2]);
    if (!strcmp(name, "whole")) IDS(ids_whole);
    else if (!strcmp(name, "association")) {
        IDS(ids_whole);
        CONFIG(node_odd);
    } else if (!strcmp(name, "unread")) {
        node_ids_bytes = 0;
        CONFIG(node_cut);
    } else if (!strcmp(name, "missing")) IDS(ids_missing);
    else if (!strcmp(name, "cut")) CONFIG(node_cut);
    else if (!strcmp(name, "vendor")) forced = &vendor_profile;
    else if (!strcmp(name, "quirk")) forced = &quirk_profile;
    else CHECK(!strcmp(name, "full") || !strncmp(name, "mode-", 5));
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    if (!strcmp(name, "whole"))
        Refused("a whole device with two interfaces", TOUCH_DETAIL_CONFIG);
    else if (!strcmp(name, "missing"))
        Refused("a function whose interface is absent", TOUCH_DETAIL_CONFIG);
    else if (forced == &vendor_profile)
        Refused("a vendor profile on a HID class interface", TOUCH_DETAIL_CONFIG);
    else if (forced)
        Refused("a profile this driver does not serve", TOUCH_DETAIL_PROFILE);
    else if (!strcmp(name, "association")) OddAssociation();
    else if (!strcmp(name, "unread")) UnreadIds();
    else if (!strcmp(name, "mode-0")) SharedMode(0);
    else if (!strcmp(name, "mode-1")) SharedMode(1);
    else if (!strcmp(name, "mode-2")) SharedMode(2);
    else Served();
    return 0;
}
#endif
