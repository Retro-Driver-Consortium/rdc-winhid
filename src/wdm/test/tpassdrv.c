/* SPDX-License-Identifier: GPL-2.0-or-later */

/* The pass-through collections of RDCTOUCH.SYS (record 0030, section 6.1): the lifecycle kernel
 * stubs with a touch screen whose interface also carries other collections. tpass.c has its own
 * tests; these are of the driver's use of it.
 */
#ifdef PASS_DRIVER_INCLUDE
static NTSTATUS PassCallDriver(PDEVICE_OBJECT device, PIRP irp);
static NTSTATUS PassProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                             ULONG len, PVOID data, PULONG used);
#undef IoCallDriver
#define IoCallDriver PassCallDriver
#undef IoGetDeviceProperty
#define IoGetDeviceProperty PassProperty
#ifndef PASS_DRIVER_SOURCE
#define PASS_DRIVER_SOURCE "../rdctouch.c"
#endif
#include PASS_DRIVER_SOURCE
#else
#define PASS_DRIVER_INCLUDE
#define RDCTOUCH_SOURCE "tpassdrv.c"
#define main lifecycle_main
#include "trdclife.c"
#undef main
#undef IoCallDriver
#undef IoGetDeviceProperty

/* Report 1: a tip bit and two 16-bit axes. */
#define TOUCH \
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x42, \
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07, \
    0x81, 0x03, 0x05, 0x01, 0x26, 0xFF, 0x3F, 0x75, 0x10, 0x95, 0x01, 0x09, \
    0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0, 0xC0

#define CONSUMER(id) \
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, (id), 0x19, 0x00, 0x2A, 0x3C, 0x02, \
    0x15, 0x00, 0x26, 0x3C, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0

static const UCHAR composite_report[] = {
    TOUCH,
    /* Report 2: a boot keyboard without its reserved byte, and five lights. */
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x02,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x95, 0x05, 0x91, 0x02, 0x95, 0x03, 0x91, 0x03,
    0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x25, 0x65, 0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0xC0,
    CONSUMER(3),
    /* Report 9: System Control with three feature bytes. */
    0x05, 0x01, 0x09, 0x80, 0xA1, 0x01, 0x85, 0x09, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x03, 0x09, 0x02, 0xB1, 0x02, 0xC0
};
static const UCHAR mouse_report[] = {
    TOUCH,
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x03, 0x05, 0x09, 0x19, 0x01, 0x29, 0x08,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31,
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xC0
};
/* A vendor collection is not presented. */
static const UCHAR none_report[] = {
    TOUCH, 0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x04, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x03, 0x09, 0x02, 0x81, 0x02, 0xC0
};
/* The touch screen's own report id used again, for a feature report. */
static const UCHAR refused_report[] = {
    TOUCH, 0x05, 0x01, 0x09, 0x80, 0xA1, 0x01, 0x85, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x03, 0x09, 0x02, 0xB1, 0x02, 0xC0
};

static const UCHAR pass_device[] = {
    18, 1, 0, 2, 0, 0, 0, 8, 0x09, 0x12, 0x08, 0x00, 0x00, 0x01, 0, 0, 0, 1
};
static UCHAR pass_config[] = {
    9, 2, 34, 0, 1, 1, 0, 0xA0, 18,
    9, 4, 0, 0, 1, 3, 0, 0, 0,
    9, 0x21, 0x11, 1, 0, 1, 0x22, 0, 0,
    7, 5, 0x81, 3, 16, 0, 10
};

static const UCHAR *hid_report;
static ULONG hid_report_bytes;
static BOOLEAN fail_pass_pool;
static unsigned requests, resets;
static UCHAR sent_request, sent_data[16], answer_id;
static USHORT sent_value;
static ULONG sent_bytes;

static NTSTATUS PassProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                             ULONG len, PVOID data, PULONG used)
{
    static const WCHAR ids[] = L"USB\\VID_1209&PID_0008\0";
    CHECK(device && prop == DevicePropertyHardwareID && len >= sizeof(ids));
    memcpy(data, ids, sizeof(ids));
    *used = sizeof(ids);
    return STATUS_SUCCESS;
}

static void PassDescriptor(PURB urb)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *req = &urb->UrbControlDescriptorRequest;
    const UCHAR *data;
    ULONG bytes;

    if (req->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE) {
        data = pass_device;
        bytes = sizeof(pass_device);
    } else if (req->DescriptorType == USB_CONFIGURATION_DESCRIPTOR_TYPE) {
        data = pass_config;
        bytes = sizeof(pass_config);
    } else {
        CHECK(req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE);
        data = hid_report;
        bytes = hid_report_bytes;
    }
    if (bytes > req->TransferBufferLength) bytes = req->TransferBufferLength;
    memcpy(req->TransferBuffer, data, bytes);
    req->TransferBufferLength = bytes;
}

static void PassClassRequest(PURB urb)
{
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *req = &urb->UrbControlVendorClassRequest;
    UCHAR *data = req->TransferBuffer;
    ULONG i;

    CHECK(level == PASSIVE_LEVEL && !req->Index);
    if (req->Request == 0x0A) {
        if (fail_pass_pool) {
            fail_pool_size = FIELD_OFFSET(PASS, Reports) + 8 * TP_SLOTS;
            fail_pool_request = sync_requests + 1;
        }
        return;
    }
    requests++;
    sent_request = req->Request;
    sent_value = req->Value;
    sent_bytes = req->TransferBufferLength;
    CHECK(sent_bytes && sent_bytes <= sizeof(sent_data));
    memcpy(sent_data, data, sent_bytes);
    if (req->Request == 0x01) {
        data[0] = answer_id ? answer_id : (UCHAR)req->Value;
        for (i = 1; i < sent_bytes; i++) data[i] = (UCHAR)(0xA0 + i);
    } else CHECK(req->Request == 0x09);
}

static NTSTATUS PassCallDriver(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    PURB urb;

    if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) return CallDriver(device, irp);
    CHECK(sp->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB);
    urb = sp->Parameters.Others.Argument1;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_CLASS_INTERFACE:
        PassClassRequest(urb);
        break;
    case URB_FUNCTION_SELECT_CONFIGURATION: {
        NTSTATUS status = CallDriver(device, irp);
        if (urb->UrbSelectConfiguration.ConfigurationDescriptor) {
            PUSBD_PIPE_INFORMATION pipe = &urb->UrbSelectConfiguration.Interface.Pipes[0];
            pipe->MaximumPacketSize = 16;
            pipe->Interval = 10;
        }
        return status;
    }
    case URB_FUNCTION_RESET_PIPE:
        resets++;
        break;
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
        CHECK(level == DISPATCH_LEVEL && !interrupt_irp);
        interrupt_irp = irp;
        return STATUS_PENDING;
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE:
        PassDescriptor(urb);
        break;
    default:
        return CallDriver(device, irp);
    }
    urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    CompleteLower(device, irp, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

/* One report from the interrupt pipe. */
static void Send(const UCHAR *report, ULONG bytes)
{
    if (!interrupt_irp) RunDpc();
    CHECK(interrupt_irp != NULL);
    memcpy(extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBuffer, report, bytes);
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = bytes;
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
}

/* The class's next read gets exactly this. The caller has queued a report. */
static BOOLEAN ReadIs(const UCHAR *want, ULONG bytes)
{
    TEST_IRP read;
    UCHAR report[16];
    if (!extension.Pass->Queue.count && !extension.Releases && !extension.ReportPending &&
        extension.Qh == extension.Qt)
        return FALSE;
    memset(report, 0xEE, sizeof(report));
    if (Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) != STATUS_PENDING ||
        read.irp.IoStatus.Status != STATUS_SUCCESS || read.irp.IoStatus.Information != bytes)
        return FALSE;
    return !memcmp(report, want, bytes) && report[bytes] == 0xEE;
}

static NTSTATUS Transfer(ULONG code, UCHAR id, UCHAR *buffer, ULONG bytes, ULONG_PTR *done)
{
    TEST_IRP packet;
    HID_XFER_PACKET pk;
    NTSTATUS status;
    pk.reportBuffer = buffer;
    pk.reportBufferLen = bytes;
    pk.reportId = id;
    status = Ioctl(&packet, code, &pk, sizeof(pk), 0);
    CHECK(packet.irp.IoStatus.Status == status);
    if (done) *done = packet.irp.IoStatus.Information;
    return status;
}

static BOOLEAN Logged(const char *text)
{
    ULONG at, n = (ULONG)strlen(text);
    for (at = 0; at + n <= sizeof(g_Ring); at++)
        if (!memcmp(g_Ring + at, text, n)) return TRUE;
    return FALSE;
}

/* The descriptor as the class gets it: the generated part first and the vendor part last. */
static ULONG Presented(UCHAR *copy, ULONG size)
{
    static UCHAR generated[1024];
    ULONG bytes = TouchBuildDescriptor(generated, sizeof(generated));
    HID_DESCRIPTOR hd;
    TEST_IRP packet;

    CHECK(Ioctl(&packet, IOCTL_HID_GET_DEVICE_DESCRIPTOR, &hd, sizeof(hd), 0) == STATUS_SUCCESS);
    CHECK(hd.DescriptorList[0].wReportLength == extension.UpLen && extension.UpLen <= size);
    CHECK(Ioctl(&packet, IOCTL_HID_GET_REPORT_DESCRIPTOR, copy, size, 0) == STATUS_SUCCESS);
    CHECK(packet.irp.IoStatus.Information == extension.UpLen);
    CHECK(bytes && !memcmp(copy, generated, bytes));
    CHECK(!memcmp(copy + extension.UpLen - sizeof(g_Vendor), g_Vendor, sizeof(g_Vendor)));
    CHECK(extension.VendorUp);
    return extension.UpLen - bytes - sizeof(g_Vendor);
}

static const UCHAR pressed[] = {2, 2, 4, 0, 0, 0, 0, 0}, pressed_up[] = {4, 2, 4, 0, 0, 0, 0, 0};
static const UCHAR released[] = {4, 0, 0, 0, 0, 0, 0, 0};
static const UCHAR touch[] = {1, 1, 0xFF, 0x3F, 0, 0}, lifted[] = {1, 0, 0xFF, 0x3F, 0, 0};

static void Composite(void)
{
    static UCHAR copy[1024];
    static const UCHAR consumer[] = {3, 0xE9, 0}, consumer_up[] = {5, 0xE9, 0};
    static const UCHAR consumer_zero[] = {5, 0, 0};
    TEST_IRP read;
    UCHAR report[16], buffer[16];
    ULONG frames;
    ULONG_PTR done;
    unsigned lines;

    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Pass && Presented(copy, sizeof(copy)) != 0);
    CHECK(extension.Pass->Map.up[2] == 4 && extension.Pass->Map.up[3] == 5 &&
          extension.Pass->Map.up[9] == 6 && extension.Pass->Map.ids == 3);
    CHECK(Logged("other collections of the device are presented"));
    puts("PASS the device's other collections are presented between release 1's own");

    debug_level = RDCH_LEVEL_DIAG;
    CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_SUCCESS);
    RunDpc();
    frames = extension.Eng.st.frames;
    lines = debug_lines;
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Send(pressed, sizeof(pressed));
    CHECK(read.irp.IoStatus.Information == 8);
    CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS && !memcmp(report, pressed_up, 8));
    CHECK(extension.Eng.st.frames == frames && !extension.CaptureCount && debug_lines == lines);
    puts("PASS a key reaches the class under its presented id, and neither the log nor the capture");

    /* A read shorter than the report leaves it for the next one. */
    Send(consumer, sizeof(consumer));
    Send(pressed, sizeof(pressed));
    CHECK(extension.Pass->Queue.count == 2);
    CHECK(ReadIs(consumer_up, sizeof(consumer_up)));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, 4, 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Status == STATUS_BUFFER_TOO_SMALL);
    CHECK(extension.Pass->Queue.count == 1);
    CHECK(ReadIs(pressed_up, sizeof(pressed_up)));
    puts("PASS reports that wait keep their order, and a short read loses none");

    /* Another console session: what is held ends before the next report. */
    extension.Pass->Epoch += 77;
    Send(lifted, sizeof(lifted));
    CHECK(ReadIs(released, sizeof(released)));
    CHECK(ReadIs(consumer_zero, sizeof(consumer_zero)) && !extension.Pass->Queue.count);
    puts("PASS a console session change ends the held reports");

    /* The device stays quiet: the class's read alone must not get the other session's report. */
    Send(consumer, sizeof(consumer));
    CHECK(ReadIs(consumer_up, sizeof(consumer_up)));
    Send(pressed, sizeof(pressed));
    extension.Pass->Epoch += 77;
    CHECK(ReadIs(consumer_zero, sizeof(consumer_zero)) && !extension.Pass->Queue.count);
#ifdef RDCTOUCH_NT_CONTROL
    /* And with a read that waits, the held key ends without anything from the device. */
    Send(pressed, sizeof(pressed));
    CHECK(ReadIs(pressed_up, sizeof(pressed_up)));
    if (queued) RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    for (lines = 0; lines < 5; lines++) if (gesture_timed) RunDpc();
    CHECK(extension.Pass->Queue.holding && !extension.Pass->Queue.count);
    g_ConsoleEpoch++;
    if (gesture_timed) RunDpc();
    CHECK(read.irp.IoStatus.Information == 8 && !memcmp(report, released, sizeof(released)));
    if (gesture_timed) RunDpc();
    CHECK(!gesture_timed && !extension.Pass->Queue.holding);
#endif
    puts("PASS a quiet device's keys end at a console session change");

    /* The touch screen beside them, then both with touch disabled. */
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Send(touch, sizeof(touch));
    CHECK(extension.Eng.st.frames > frames && read.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(report[0] == TOUCH_REPORT_ABSOLUTE);
    Send(lifted, sizeof(lifted));
    ResetReports(&extension, FALSE);
    extension.Enabled = FALSE;
    while (extension.Releases)
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Send(pressed, sizeof(pressed));
    CHECK(ReadIs(pressed_up, sizeof(pressed_up)));
    extension.Enabled = TRUE;
    puts("PASS touch works beside them, and they work with touch disabled");

    /* The device's lights; report 2 is the driver's own keyboard and stays here. */
    memset(buffer, 0, sizeof(buffer));
    buffer[0] = 4;
    buffer[1] = 5;
    CHECK(Transfer(IOCTL_HID_WRITE_REPORT, 4, buffer, 2, &done) == STATUS_SUCCESS);
    CHECK(requests == 1);
    CHECK(sent_request == 0x09 && sent_value == 0x0202 && sent_bytes == 2 && done == 2);
    CHECK(sent_data[0] == 2 && sent_data[1] == 5);
    CHECK(buffer[0] == 4 && buffer[1] == 5);
    CHECK(Transfer(IOCTL_HID_SET_OUTPUT_REPORT, 4, buffer, 8, NULL) == STATUS_SUCCESS);
    CHECK(requests == 2 && sent_value == 0x0202 && sent_bytes == 2);
    CHECK(Transfer(IOCTL_HID_WRITE_REPORT, 4, buffer, 1, NULL) == STATUS_BUFFER_TOO_SMALL);
    buffer[0] = 2;
    CHECK(Transfer(IOCTL_HID_WRITE_REPORT, 2, buffer, 2, NULL) == STATUS_SUCCESS);
    CHECK(Transfer(IOCTL_HID_WRITE_REPORT, 5, buffer, 3, NULL) == STATUS_SUCCESS);
    CHECK(requests == 2);
    puts("PASS the lights go to the device, and the driver's own keyboard's stay local");

    memset(buffer, 0, sizeof(buffer));
    CHECK(Transfer(IOCTL_HID_GET_FEATURE, 6, buffer, 8, &done) == STATUS_SUCCESS);
    CHECK(requests == 3 && sent_request == 0x01 && sent_value == 0x0309 && sent_bytes == 4);
    CHECK(buffer[0] == 6 && buffer[1] == 0xA1 && buffer[3] == 0xA3 && !buffer[4] && done == 4);
    CHECK(Transfer(IOCTL_HID_SET_FEATURE, 6, buffer, 4, NULL) == STATUS_SUCCESS);
    CHECK(requests == 4 && sent_request == 0x09 && sent_value == 0x0309 && sent_data[0] == 9 &&
          sent_data[3] == 0xA3);
    CHECK(Transfer(IOCTL_HID_GET_INPUT_REPORT, 4, buffer, 8, &done) == STATUS_SUCCESS);
    CHECK(requests == 5 && sent_value == 0x0102 && sent_bytes == 8 && buffer[0] == 4 && done == 8);
    CHECK(Transfer(IOCTL_HID_GET_FEATURE, 4, buffer, 8, NULL) == STATUS_NOT_SUPPORTED);
    CHECK(Transfer(IOCTL_HID_GET_INPUT_REPORT, 1, buffer, 8, NULL) == STATUS_NOT_SUPPORTED);
    CHECK(requests == 5);
    answer_id = 8;
    CHECK(Transfer(IOCTL_HID_GET_FEATURE, 6, buffer, 8, NULL) == STATUS_DEVICE_DATA_ERROR);
    answer_id = 0;
    puts("PASS feature and input requests use the device's id, type and length");

    /* A stalled read: the key delivered above is held, and the recovery ends it. */
    if (!interrupt_irp) RunDpc();
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_STALL_PID);
    RunDpc();
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(resets == 1 && ReadIs(released, sizeof(released)));
    CHECK(!extension.Pass->Queue.count);
    puts("PASS a reader recovery ends the held key");

    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!extension.Pass && !extension.Up);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Pass && !extension.Pass->Queue.count);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    puts("PASS stop, start and removal release what they hold");
}

static void PowerDown(void)
{
    static TEST_IRP power;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    Send(pressed, sizeof(pressed));
    CHECK(ReadIs(pressed_up, sizeof(pressed_up)) && !extension.Pass->Queue.count);
    RunDpc();
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(!extension.InD0 && !interrupt_irp);
    CHECK(extension.Pass->Queue.count == 1);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_SUCCESS);
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(extension.Powered && ReadIs(released, sizeof(released)));
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    puts("PASS a power down ends the held key once the device is back");
}

static void Mouse(void)
{
    static const UCHAR moved[] = {3, 1, 5, 0xFB}, moved_up[] = {4, 1, 5, 0xFB};
    static UCHAR copy[1024];
    ULONG frames;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Pass && Presented(copy, sizeof(copy)) != 0);
    RunDpc();
    frames = extension.Eng.st.frames;
    Send(moved, sizeof(moved));
    CHECK(ReadIs(moved_up, sizeof(moved_up)));
    CHECK(extension.Eng.st.frames == frames && !extension.Eng.buttons);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    puts("PASS a mouse with no mode feature bypasses the engine");
}

/* Release 1's descriptor, byte for byte, and its touch. */
static void Release1(const char *name, const char *reason)
{
    static UCHAR copy[1024];
    TEST_IRP read;
    UCHAR report[16];
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!extension.Pass && Presented(copy, sizeof(copy)) == 0);
    CHECK(reason ? Logged(reason) : !Logged("other collections"));
    CHECK(!fail_pool_request);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Send(touch, sizeof(touch));
    CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS && report[0] == TOUCH_REPORT_ABSOLUTE);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    printf("PASS %s: release 1's descriptor alone\n", name);
}

#define DEVICE(r) (hid_report = (r), hid_report_bytes = sizeof(r))

int __cdecl main(int argc, char **argv)
{
    static DEVX pass_extension;
    const char *name = argc == 2 ? argv[1] : "";

    setvbuf(stdout, NULL, _IONBF, 0);
    extension_pages = &pass_extension;
    main_fiber = ConvertThreadToFiber(NULL);
    CHECK(main_fiber != NULL);
    lower.StackSize = 2;
    DEVICE(composite_report);
    if (!strcmp(name, "mouse")) DEVICE(mouse_report);
    else if (!strcmp(name, "none")) DEVICE(none_report);
    else if (!strcmp(name, "refused")) DEVICE(refused_report);
    pass_config[25] = (UCHAR)hid_report_bytes;
    pass_config[26] = (UCHAR)(hid_report_bytes >> 8);
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    if (!strcmp(name, "composite")) Composite();
    else if (!strcmp(name, "power")) PowerDown();
    else if (!strcmp(name, "mouse")) Mouse();
    else if (!strcmp(name, "none")) Release1("nothing to pass", NULL);
    else if (!strcmp(name, "refused"))
        Release1("a layout that is refused", "other collections left out: a report ID is shared");
    else {
        CHECK(!strcmp(name, "memory"));
        fail_pass_pool = TRUE;
        Release1("no memory for the queue", "other collections left out: no memory");
    }
    return 0;
}
#endif
