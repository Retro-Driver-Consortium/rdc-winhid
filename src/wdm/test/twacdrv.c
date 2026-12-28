/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Wacom tablets in RDCTOUCH.SYS (record 0030, sections 8.4 and 8.5): the lifecycle kernel
 * stubs with a USB lower stack that has one HID interface, the mode feature and the built-in
 * profile rows. The packets are written from the formats of wacom_graphire_irq, wacom_tpc_pen
 * and wacom_tpc_mt_touch of wacom_wac.c; no code is copied.
 */
#ifdef TABLET_DRIVER_INCLUDE
static NTSTATUS PanelCallDriver(PDEVICE_OBJECT device, PIRP irp);
static NTSTATUS PanelProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                              ULONG len, PVOID data, PULONG used);
#undef IoCallDriver
#define IoCallDriver PanelCallDriver
#undef IoGetDeviceProperty
#define IoGetDeviceProperty PanelProperty
#ifndef TABLET_DRIVER_SOURCE
#define TABLET_DRIVER_SOURCE "../rdctouch.c"
#endif
#include TABLET_DRIVER_SOURCE
#else
#define TABLET_DRIVER_INCLUDE
#define RDCTOUCH_SOURCE "twacdrv.c"
#define main lifecycle_main
#include "trdclife.c"
#undef main
#undef IoCallDriver
#undef IoGetDeviceProperty

/* the placeholder of a pen tablet: a mouse (report 1) and the mode feature (report 2) */
static const UCHAR mouse_report[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03,
    0x81, 0x02, 0x95, 0x05, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08,
    0x95, 0x03, 0x81, 0x06, 0xC0,
    0x85, 0x02, 0x06, 0x00, 0xFF, 0x09, 0x01, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0
};
/* a Tablet PC stylus: X 0..26202, Y 0..16325, pressure 0..255 */
static const UCHAR stylus_report[] = {
    0x05, 0x0D, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x20, 0xA1, 0x00,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x26, 0x5A, 0x66, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x26, 0xC5, 0x3F, 0x81, 0x02,
    0x05, 0x0D, 0x09, 0x30, 0x26, 0xFF, 0x00, 0x81, 0x02, 0xC0, 0xC0
};
/* two-finger touch: X and Y 0..4095, the mode feature is report 3 */
static const UCHAR finger_report[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0xC0,
    0x85, 0x03, 0x06, 0x00, 0xFF, 0x09, 0x01, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0
};

static UCHAR device_bytes[] = {
    18, 1, 0, 2, 0, 0, 0, 8, 0x09, 0x12, 0x09, 0x00, 0x00, 0x01, 0, 0, 0, 1
};
static UCHAR tablet_config[] = {
    9, 2, 34, 0, 1, 1, 0, 0xA0, 18,
    9, 4, 0, 0, 1, 3, 1, 2, 0,
    9, 0x21, 0x10, 1, 0, 1, 0x22, 0, 0,
    7, 5, 0x81, 3, 16, 0, 4
};

static const UCHAR *hid_report;
static ULONG hid_report_bytes;
static BOOLEAN stuck;
static UCHAR mode_value = 1;
static unsigned writes, reads;
static UCHAR mode_id;

static NTSTATUS PanelProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                              ULONG len, PVOID data, PULONG used)
{
    static const WCHAR ids[] = L"USB\\VID_1209&PID_0009&REV_0100\0USB\\VID_1209&PID_0009\0";
    CHECK(device && prop == DevicePropertyHardwareID && len >= sizeof(ids));
    memcpy(data, ids, sizeof(ids));
    *used = sizeof(ids);
    return STATUS_SUCCESS;
}

static void TabletDescriptor(PURB urb)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *req = &urb->UrbControlDescriptorRequest;
    const UCHAR *data = device_bytes;
    ULONG bytes = sizeof(device_bytes);

    if (req->DescriptorType == USB_CONFIGURATION_DESCRIPTOR_TYPE) {
        data = tablet_config;
        bytes = sizeof(tablet_config);
    } else if (req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
        data = hid_report;
        bytes = hid_report_bytes;
    } else
        CHECK(req->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE);
    if (bytes > req->TransferBufferLength) bytes = req->TransferBufferLength;
    memcpy(req->TransferBuffer, data, bytes);
    req->TransferBufferLength = bytes;
}

static NTSTATUS PanelCallDriver(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *req;
    PURB urb;

    if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) return CallDriver(device, irp);
    urb = sp->Parameters.Others.Argument1;
    urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_SELECT_CONFIGURATION: {
        PUSBD_INTERFACE_INFORMATION info = &urb->UrbSelectConfiguration.Interface;
        if (!urb->UrbSelectConfiguration.ConfigurationDescriptor) {
            deselects++;
            break;
        }
        CHECK(info->NumberOfPipes == 1);
        info->Pipes[0].EndpointAddress = 0x81;
        info->Pipes[0].MaximumPacketSize = 16;
        info->Pipes[0].PipeType = UsbdPipeTypeInterrupt;
        info->Pipes[0].PipeHandle = &interrupt_irp;
        urb->UrbSelectConfiguration.ConfigurationHandle = &selects;
        selects++;
        break;
    }
    case URB_FUNCTION_RESET_PIPE:
        break;
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE:
        TabletDescriptor(urb);
        break;
    case URB_FUNCTION_CLASS_INTERFACE:
        /* The mode feature alone: SET_REPORT and GET_REPORT of the model's report. */
        req = &urb->UrbControlVendorClassRequest;
        CHECK((req->Value >> 8) == 3 && !req->Index && req->TransferBufferLength == 2);
        mode_id = (UCHAR)req->Value;
        if (req->Request == 9) {
            writes++;
            CHECK(((UCHAR *)req->TransferBuffer)[0] == mode_id);
            if (!stuck) mode_value = ((UCHAR *)req->TransferBuffer)[1];
        } else {
            CHECK(req->Request == 1);
            reads++;
            ((UCHAR *)req->TransferBuffer)[0] = mode_id;
            ((UCHAR *)req->TransferBuffer)[1] = mode_value;
        }
        break;
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
        CHECK(level == DISPATCH_LEVEL && !interrupt_irp);
        interrupt_irp = irp;
        return STATUS_PENDING;
    default:
        CHECK(0 && "a request a tablet does not take");
    }
    CompleteLower(device, irp, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static void Packet(const void *data, ULONG bytes)
{
    if (!interrupt_irp) RunDpc();
    CHECK(interrupt_irp && bytes <= extension.ReadLen);
    memcpy(extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBuffer, data, bytes);
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = bytes;
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
}

static void StartTabletCase(const UCHAR *descriptor, ULONG bytes)
{
    hid_report = descriptor;
    hid_report_bytes = bytes;
    tablet_config[25] = (UCHAR)bytes;
    native_mode = TRUE;
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
}

static void Boot(const UCHAR *descriptor, ULONG bytes)
{
    StartTabletCase(descriptor, bytes);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Native && extension.Panel && extension.Panel->Model);
    RunDpc();
    CHECK(interrupt_irp != NULL);
}

static TEST_IRP packet;
static UCHAR report[TWC_REPORT_MAX];

static void Ask(void)
{
    memset(report, 0xEE, sizeof(report));
    CHECK(Ioctl(&packet, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
}

static void Got(const UCHAR *expect, ULONG bytes)
{
    if (packet.irp.IoStatus.Information != bytes || memcmp(report, expect, bytes)) {
        ULONG i;
        printf("got %lu:", (ULONG)packet.irp.IoStatus.Information);
        for (i = 0; i < bytes; i++) printf(" %02X", report[i]);
        printf("\n");
    }
    CHECK(packet.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(packet.irp.IoStatus.Information == bytes && !memcmp(report, expect, bytes));
}

static void Remove(void)
{
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && !interrupt_irp);
}

/* x at the right edge, y 0, tip and side switch, pressure 511 */
static const UCHAR pen_packet[] = {2, 0x83, 0xDE, 0x27, 0, 0, 0xFF, 0x01};
static const UCHAR pen_expect[] = {TWC_ID_PEN, 0x13, 0xFF, 0x7F, 0, 0, 0xFF, 0x01};
static const UCHAR mouse_packet[] = {1, 1, 10, 0xF6, 1};
static const UCHAR mouse_expect[] = {TWC_ID_MOUSE, 1, 10, 0xF6, 1};

static void Graphire(void)
{
    UCHAR lifted[] = {TWC_ID_PEN, 0, 0xFF, 0x7F, 0, 0, 0, 0};
    Boot(mouse_report, sizeof(mouse_report));
    CHECK(writes == 1 && reads == 1 && mode_id == 2 && mode_value == 2 && extension.ModeSet);
    /* One endpoint packet: the longest report fits it. */
    CHECK(extension.ReadLen == 16);
    Ask();
    Packet(pen_packet, sizeof(pen_packet));
    Got(pen_expect, sizeof(pen_expect));
    /* A pen down at a recovery is lifted, though the tablet sends nothing more. */
    Ask();
    if (!interrupt_irp) RunDpc();
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_STALL_PID);
    RunDpc();
    CHECK(extension.ResetRequested);
    SwitchToFiber(worker_fiber);
    Got(lifted, sizeof(lifted));
    CHECK(writes == 2 && reads == 2);
    RunDpc();
    Remove();
    puts("PASS a Graphire: the mode switch, a pen report, the lift and the switch at recovery");
}

static void Stuck(void)
{
    stuck = TRUE;
    Boot(mouse_report, sizeof(mouse_report));
    CHECK(writes == 6 && reads == 6 && !extension.ModeSet);
    Ask();
    Packet(mouse_packet, sizeof(mouse_packet));
    Got(mouse_expect, sizeof(mouse_expect));
    /* A button held at a recovery is released. */
    Ask();
    if (!interrupt_irp) RunDpc();
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_STALL_PID);
    RunDpc();
    SwitchToFiber(worker_fiber);
    {
        static const UCHAR up[] = {TWC_ID_MOUSE, 0, 0, 0, 0};
        Got(up, sizeof(up));
    }
    RunDpc();
    Remove();
    puts("PASS a tablet left in mouse mode is started, its mouse reports presented");
}

static void Stylus(void)
{
    static const UCHAR down[] = {2, 0x21, 0x5A, 0x66, 0, 0, 200, 0};
    static const UCHAR expect[] = {TWC_ID_PEN, 0x11, 0xFF, 0x7F, 0, 0, 200, 0};
    device_bytes[12] = 2;
    Boot(stylus_report, sizeof(stylus_report));
    CHECK(!writes && !reads);
    Ask();
    Packet(down, sizeof(down));
    Got(expect, sizeof(expect));
    Remove();
    puts("PASS a Tablet PC pen: no mode switch, ranges of its descriptor");
}

static void Fingers(void)
{
    static const UCHAR two[14] = {13, 3, 0xFF, 0x0F, 0, 0, 0, 0, 0xFF, 0x0F, 0, 0, 0, 0};
    static const UCHAR expect[16] = {TWC_ID_TOUCH, 3, 0, 0, 0xFF, 0x7F, 0, 0,
                                     3, 1, 0, 0, 0, 0xFF, 0x7F, 2};
    HID_XFER_PACKET transfer;
    UCHAR feature[8] = {0};
    device_bytes[12] = 3;
    device_bytes[13] = 1;
    Boot(finger_report, sizeof(finger_report));
    CHECK(writes == 1 && mode_id == 3 && mode_value == 4 && extension.Maxc == 2);
    Ask();
    Packet(two, sizeof(two));
    Got(expect, sizeof(expect));
    transfer.reportBuffer = feature;
    transfer.reportBufferLen = sizeof(feature);
    transfer.reportId = TWC_ID_MAXIMUM;
    CHECK(Ioctl(&packet, IOCTL_HID_GET_FEATURE, &transfer, sizeof(transfer), 0) == STATUS_SUCCESS);
    CHECK(feature[0] == TWC_ID_MAXIMUM && feature[1] == 2);
    Remove();
    puts("PASS two-finger touch: mode 4, both contacts, the contact maximum");
}

/* A pen down when the reader gives up for good is lifted for the reads sent after it. */
static void Halt(void)
{
    UCHAR lifted[] = {TWC_ID_PEN, 0, 0xFF, 0x7F, 0, 0, 0, 0};
    NTSTATUS status;
    unsigned i;
    Boot(mouse_report, sizeof(mouse_report));
    Ask();
    Packet(pen_packet, sizeof(pen_packet));
    Got(pen_expect, sizeof(pen_expect));
    for (i = 1; i < READ_FAILURE_LIMIT; i++) {
        if (!interrupt_irp) RunDpc();
        CompleteInterrupt(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
        RunDpc();
    }
    if (!interrupt_irp) RunDpc();
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_CANCELED);
    CHECK(extension.ReadHalted && !extension.ReadGone);
    memset(report, 0xEE, sizeof(report));
    status = Ioctl(&packet, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
    CHECK(status == STATUS_PENDING || status == STATUS_SUCCESS);
    Got(lifted, sizeof(lifted));
    Remove();
    puts("PASS a pen down when the reader halts is lifted");
}

/* A pen only model's touch function: no driver for it. */
static void NoTouch(void)
{
    static const UCHAR wacom[] = {0x6A, 0x05, 0x90, 0x00};
    memcpy(device_bytes + 8, wacom, sizeof(wacom));
    StartTabletCase(finger_report, sizeof(finger_report));
    CHECK(!NT_SUCCESS(PnpStatus(&fdo, IRP_MN_START_DEVICE)));
    CHECK(!writes);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    puts("PASS a model without touch refuses a touch function");
}

int __cdecl main(int argc, char **argv)
{
    static DEVX tablet_extension;
    const char *name = argc == 2 ? argv[1] : "";

    setvbuf(stdout, NULL, _IONBF, 0);
    extension_pages = &tablet_extension;
    main_fiber = ConvertThreadToFiber(NULL);
    CHECK(main_fiber != NULL);
    lower.StackSize = 2;
    CHECK(sizeof(tablet_config) == tablet_config[2]);
    if (!strcmp(name, "graphire")) Graphire();
    else if (!strcmp(name, "stuck")) Stuck();
    else if (!strcmp(name, "halt")) Halt();
    else if (!strcmp(name, "stylus")) Stylus();
    else if (!strcmp(name, "fingers")) Fingers();
    else if (!strcmp(name, "no-touch")) NoTouch();
    else CHECK(0 && "unknown case");
    return 0;
}
#endif
