/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Reuse the lifecycle kernel stubs and insert a CF-F3 USB lower stack
 * where the harness includes the driver. The harness itself is shared.
 */
#ifdef CF_F3_DRIVER_INCLUDE
static NTSTATUS CfF3CallDriver(PDEVICE_OBJECT device, PIRP irp);
static NTSTATUS CfF3Property(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                             ULONG len, PVOID data, PULONG used);
#undef IoCallDriver
#define IoCallDriver CfF3CallDriver
#undef IoGetDeviceProperty
#define IoGetDeviceProperty CfF3Property
#include "../rdctouch.c"
#include "twheel.h"
#else
#define CF_F3_DRIVER_INCLUDE
#define RDCTOUCH_SOURCE "tcff3drv.c"
#define main lifecycle_main
#include "trdclife.c"
#include "../../core/diag/hiddump.h"
#undef main
#undef IoCallDriver
#undef IoGetDeviceProperty

static const UCHAR cf_f3_device[] = {
    18, 1, 0, 2, 0, 0, 0, 8, 0x30, 0x04, 0x6A, 0x05, 2, 0, 1, 2, 0, 1
};

/* The CF-F3's own report descriptor from the maintainers' dump. */
static const UCHAR cf_f3_report[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x09, 0x20, 0xA1, 0x00, 0x09, 0x42,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07,
    0x81, 0x03, 0x05, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x3F, 0x55, 0x0E, 0x65,
    0x11, 0x35, 0x00, 0x46, 0x61, 0x0A, 0x75, 0x10, 0x95, 0x01, 0x09, 0x30,
    0x81, 0x02, 0x46, 0xC9, 0x07, 0x75, 0x10, 0x95, 0x01, 0x09, 0x31, 0x81,
    0x02, 0xC0, 0x05, 0x0D, 0x55, 0x0C, 0x66, 0x01, 0x10, 0x47, 0xFF, 0xFF,
    0x00, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0x75, 0x10, 0x95, 0x01, 0x09,
    0x56, 0x81, 0x02, 0x06, 0x00, 0xFF, 0x09, 0xC5, 0x15, 0x00, 0x26, 0xFF,
    0x00, 0x75, 0x08, 0x96, 0x00, 0x01, 0xB1, 0x02, 0xC0,
};

static const UCHAR cf_f3_config[] = {
    9, 2, 34, 0, 1, 1, 0, 0xA0, 18,
    9, 4, 0, 0, 1, 3, 1, 2, 0,
    9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(cf_f3_report), 0,
    7, 5, 0x81, 3, 8, 0, 10
};

static unsigned idle_requests;

static NTSTATUS CfF3Property(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                             ULONG len, PVOID data, PULONG used)
{
    static const WCHAR ids[] = L"USB\\VID_0430&PID_056A\0";
    NTSTATUS status = Property(device, prop, len, data, used);
    CHECK(status == STATUS_SUCCESS && *used == sizeof(ids));
    memcpy(data, ids, sizeof(ids));
    return status;
}

static NTSTATUS CfF3CallDriver(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    PURB urb;
    const UCHAR *data;
    ULONG bytes;
    NTSTATUS status;

    if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) return CallDriver(device, irp);
    urb = sp->Parameters.Others.Argument1;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_CLASS_INTERFACE:
        CHECK(urb->UrbControlVendorClassRequest.Request == 0x0A);
        CHECK(urb->UrbControlVendorClassRequest.Value == 0);
        CHECK(urb->UrbControlVendorClassRequest.TransferBufferLength == 0);
        idle_requests++;
        return CallDriver(device, irp);
    case URB_FUNCTION_SELECT_CONFIGURATION:
        status = CallDriver(device, irp);
        if (urb->UrbSelectConfiguration.ConfigurationDescriptor) {
            PUSBD_PIPE_INFORMATION pipe = &urb->UrbSelectConfiguration.Interface.Pipes[0];
            pipe->MaximumPacketSize = 8;
            pipe->Interval = 10;
        }
        return status;
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
        CHECK(level == DISPATCH_LEVEL && !interrupt_irp);
        CHECK(urb->UrbBulkOrInterruptTransfer.TransferBufferLength == 8);
        CHECK(urb->UrbBulkOrInterruptTransfer.PipeHandle == &interrupt_irp);
        interrupt_irp = irp;
        return STATUS_PENDING;
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE:
        switch (urb->UrbControlDescriptorRequest.DescriptorType) {
        case USB_DEVICE_DESCRIPTOR_TYPE:
            data = cf_f3_device;
            bytes = sizeof(cf_f3_device);
            break;
        case USB_CONFIGURATION_DESCRIPTOR_TYPE:
            data = cf_f3_config;
            bytes = sizeof(cf_f3_config);
            break;
        case HID_REPORT_DESCRIPTOR_TYPE:
            data = cf_f3_report;
            bytes = sizeof(cf_f3_report);
            break;
        default:
            return CallDriver(device, irp);
        }
        if (bytes > urb->UrbControlDescriptorRequest.TransferBufferLength)
            bytes = urb->UrbControlDescriptorRequest.TransferBufferLength;
        memcpy(urb->UrbControlDescriptorRequest.TransferBuffer, data, bytes);
        urb->UrbControlDescriptorRequest.TransferBufferLength = bytes;
        urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
        CompleteLower(device, irp, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    default:
        return CallDriver(device, irp);
    }
}

int __cdecl main(void)
{
    static DEVX cf_f3_extension;
    static struct rdch_hid parsed;
    const UCHAR *descriptor;
    struct tw_cmd cmd;
    struct tw_info info;
    UCHAR report[7] = {1, 0, 0x10, 0, 0x20, 0xCD, 0xAB};
    ULONG queued;

    extension_pages = &cf_f3_extension;
    main_fiber = ConvertThreadToFiber(NULL);
    CHECK(main_fiber != NULL);
    lower.StackSize = 2;
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(idle_requests == 1 && !extension.ModeSet && !extension.Maxc);
    CHECK(extension.Hid.ndigi == 1 && extension.Hid.d[0].app == TW_APP_TOUCHSCREEN);
    CHECK(extension.ReportLen == 7 && extension.ReadLen == 8);
    CHECK(extension.ReportBits[REPORT_FEATURE][0] == 2048);
    /* No pass-through collection: release 1's descriptor, byte for byte. */
    {
        static UCHAR generated[1024];
        ULONG bytes = TouchBuildDescriptor(generated, sizeof(generated));
        CHECK(!extension.Pass && extension.UpLen == bytes + sizeof(g_Vendor));
        CHECK(!memcmp(extension.Up, generated, bytes));
        CHECK(!memcmp(extension.Up + bytes, g_Vendor, sizeof(g_Vendor)));
    }
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_BINDING));
    descriptor = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REPORT_DESC);
    CHECK(descriptor && rdch_get32(descriptor + RDCH_SN_DESC_DECLARED) == sizeof(cf_f3_report));
    rdch_hid_dump(NULL, &parsed, descriptor + RDCH_SN_DESC_DATA, sizeof(cf_f3_report));
    CHECK(parsed.input_bytes[0] == 7);
    RunDpc();
    CHECK(interrupt_irp);
    memset(&cmd, 0, sizeof(cmd));
    cmd.magic = TW_MAGIC;
    cmd.op = TWC_CALIB_ON;
    CHECK(RunCommand(&extension, &cmd, FALSE) == STATUS_NOT_SUPPORTED);
    extension.Enabled = FALSE;
    queued = extension.Qh;
    Input(&extension, report, sizeof(report));
    CHECK(FillInfo(&extension, &info, 1) == STATUS_SUCCESS);
    CHECK(info.rawdown && info.rawseq == 1);
    CHECK(info.rawx == 4096UL * 65535 / 16383 && info.rawy == 8192UL * 65535 / 16383);
    report[0] = 0;
    Input(&extension, report, sizeof(report));
    CHECK(FillInfo(&extension, &info, 1) == STATUS_SUCCESS);
    CHECK(!info.rawdown && info.rawseq == 1 && extension.Qh == queued);
    cmd.op = TWC_CALIB_OFF;
    CHECK(RunCommand(&extension, &cmd, FALSE) == STATUS_NOT_SUPPORTED);

    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && !interrupt_irp && selects == 1 && deselects == 1);
    puts("PASS CF-F3 driver start uses report protocol without feature access");
    puts("PASS CF-F3 driver decodes tip samples with delivery disabled");
    return 0;
}
#endif
