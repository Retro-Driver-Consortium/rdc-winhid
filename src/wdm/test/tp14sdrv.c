/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Reuse the lifecycle kernel stubs and insert a P14s USB lower stack
 * where the harness includes the driver. The harness itself is shared.
 */
#ifdef P14S_DRIVER_INCLUDE
static NTSTATUS P14sCallDriver(PDEVICE_OBJECT device, PIRP irp);
static NTSTATUS P14sProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                             ULONG len, PVOID data, PULONG used);
#undef IoCallDriver
#define IoCallDriver P14sCallDriver
#undef IoGetDeviceProperty
#define IoGetDeviceProperty P14sProperty
#ifndef P14S_DRIVER_SOURCE
#define P14S_DRIVER_SOURCE "../rdctouch.c"
#endif
#include P14S_DRIVER_SOURCE
#else
#define P14S_DRIVER_INCLUDE
#define RDCTOUCH_SOURCE "tp14sdrv.c"
#define main lifecycle_main
#include "trdclife.c"
#include "../../core/diag/findings.h"
#undef main
#undef IoCallDriver
#undef IoGetDeviceProperty

/* The USB descriptor stub uses synthetic EP0 size, bcdHID, bmAttributes and string indices.
 * The VID/PID, bcdDevice, interrupt endpoints (including packet sizes and
 * intervals), and HID report descriptor length match the dump.
 */
static const UCHAR p14s_device[] = {
    18, 1, 0, 2, 0, 0, 0, 64, 0xF3, 0x04, 0x4A, 0x2D, 0x11, 0x57, 0, 0, 0, 1
};

/* Report descriptor from src/core/touch/test/host/tp14s.c. */
static const UCHAR p14s_desc[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x75, 0x01, 0x81, 0x03, 0x75, 0x06, 0x09, 0x51, 0x25, 0x3F, 0x81, 0x02,
    0x26, 0xFF, 0x00, 0x75, 0x08, 0x09, 0x48, 0x81, 0x02, 0x09, 0x49, 0x81,
    0x02, 0x95, 0x01, 0x05, 0x01, 0xA4, 0x26, 0x50, 0x0D, 0x75, 0x10, 0x55,
    0x0F, 0x65, 0x11, 0x09, 0x30, 0x35, 0x00, 0x46, 0x35, 0x01, 0x95, 0x02,
    0x81, 0x02, 0x26, 0x50, 0x07, 0x46, 0xAE, 0x00, 0x09, 0x31, 0x81, 0x02,
    0xB4, 0xC0, 0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x05, 0x0D, 0x09, 0x42,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x01,
    0x81, 0x03, 0x75, 0x06, 0x09, 0x51, 0x25, 0x3F, 0x81, 0x02, 0x26, 0xFF,
    0x00, 0x75, 0x08, 0x09, 0x48, 0x81, 0x02, 0x09, 0x49, 0x81, 0x02, 0x95,
    0x01, 0x05, 0x01, 0xA4, 0x26, 0x50, 0x0D, 0x75, 0x10, 0x55, 0x0F, 0x65,
    0x11, 0x09, 0x30, 0x35, 0x00, 0x46, 0x35, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x26, 0x50, 0x07, 0x46, 0xAE, 0x00, 0x09, 0x31, 0x81, 0x02, 0xB4, 0xC0,
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x05, 0x0D, 0x09, 0x42, 0x15, 0x00,
    0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x01, 0x81, 0x03,
    0x75, 0x06, 0x09, 0x51, 0x25, 0x3F, 0x81, 0x02, 0x26, 0xFF, 0x00, 0x75,
    0x08, 0x09, 0x48, 0x81, 0x02, 0x09, 0x49, 0x81, 0x02, 0x95, 0x01, 0x05,
    0x01, 0xA4, 0x26, 0x50, 0x0D, 0x75, 0x10, 0x55, 0x0F, 0x65, 0x11, 0x09,
    0x30, 0x35, 0x00, 0x46, 0x35, 0x01, 0x95, 0x02, 0x81, 0x02, 0x26, 0x50,
    0x07, 0x46, 0xAE, 0x00, 0x09, 0x31, 0x81, 0x02, 0xB4, 0xC0, 0x05, 0x0D,
    0x09, 0x22, 0xA1, 0x02, 0x05, 0x0D, 0x09, 0x42, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x01, 0x81, 0x03, 0x75, 0x06,
    0x09, 0x51, 0x25, 0x3F, 0x81, 0x02, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x09,
    0x48, 0x81, 0x02, 0x09, 0x49, 0x81, 0x02, 0x95, 0x01, 0x05, 0x01, 0xA4,
    0x26, 0x50, 0x0D, 0x75, 0x10, 0x55, 0x0F, 0x65, 0x11, 0x09, 0x30, 0x35,
    0x00, 0x46, 0x35, 0x01, 0x95, 0x02, 0x81, 0x02, 0x26, 0x50, 0x07, 0x46,
    0xAE, 0x00, 0x09, 0x31, 0x81, 0x02, 0xB4, 0xC0, 0x05, 0x0D, 0x09, 0x22,
    0xA1, 0x02, 0x05, 0x0D, 0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
    0x95, 0x01, 0x81, 0x02, 0x75, 0x01, 0x81, 0x03, 0x75, 0x06, 0x09, 0x51,
    0x25, 0x3F, 0x81, 0x02, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x09, 0x48, 0x81,
    0x02, 0x09, 0x49, 0x81, 0x02, 0x95, 0x01, 0x05, 0x01, 0xA4, 0x26, 0x50,
    0x0D, 0x75, 0x10, 0x55, 0x0F, 0x65, 0x11, 0x09, 0x30, 0x35, 0x00, 0x46,
    0x35, 0x01, 0x95, 0x02, 0x81, 0x02, 0x26, 0x50, 0x07, 0x46, 0xAE, 0x00,
    0x09, 0x31, 0x81, 0x02, 0xB4, 0xC0, 0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x05, 0x0D, 0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01,
    0x81, 0x02, 0x75, 0x01, 0x81, 0x03, 0x75, 0x06, 0x09, 0x51, 0x25, 0x3F,
    0x81, 0x02, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x09, 0x48, 0x81, 0x02, 0x09,
    0x49, 0x81, 0x02, 0x95, 0x01, 0x05, 0x01, 0xA4, 0x26, 0x50, 0x0D, 0x75,
    0x10, 0x55, 0x0F, 0x65, 0x11, 0x09, 0x30, 0x35, 0x00, 0x46, 0x35, 0x01,
    0x95, 0x02, 0x81, 0x02, 0x26, 0x50, 0x07, 0x46, 0xAE, 0x00, 0x09, 0x31,
    0x81, 0x02, 0xB4, 0xC0, 0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x05, 0x0D,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x75, 0x01, 0x81, 0x03, 0x75, 0x06, 0x09, 0x51, 0x25, 0x3F, 0x81, 0x02,
    0x26, 0xFF, 0x00, 0x75, 0x08, 0x09, 0x48, 0x81, 0x02, 0x09, 0x49, 0x81,
    0x02, 0x95, 0x01, 0x05, 0x01, 0xA4, 0x26, 0x50, 0x0D, 0x75, 0x10, 0x55,
    0x0F, 0x65, 0x11, 0x09, 0x30, 0x35, 0x00, 0x46, 0x35, 0x01, 0x95, 0x02,
    0x81, 0x02, 0x26, 0x50, 0x07, 0x46, 0xAE, 0x00, 0x09, 0x31, 0x81, 0x02,
    0xB4, 0xC0, 0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x05, 0x0D, 0x09, 0x42,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x01,
    0x81, 0x03, 0x75, 0x06, 0x09, 0x51, 0x25, 0x3F, 0x81, 0x02, 0x26, 0xFF,
    0x00, 0x75, 0x08, 0x09, 0x48, 0x81, 0x02, 0x09, 0x49, 0x81, 0x02, 0x95,
    0x01, 0x05, 0x01, 0xA4, 0x26, 0x50, 0x0D, 0x75, 0x10, 0x55, 0x0F, 0x65,
    0x11, 0x09, 0x30, 0x35, 0x00, 0x46, 0x35, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x26, 0x50, 0x07, 0x46, 0xAE, 0x00, 0x09, 0x31, 0x81, 0x02, 0xB4, 0xC0,
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x05, 0x0D, 0x09, 0x42, 0x15, 0x00,
    0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x01, 0x81, 0x03,
    0x75, 0x06, 0x09, 0x51, 0x25, 0x3F, 0x81, 0x02, 0x26, 0xFF, 0x00, 0x75,
    0x08, 0x09, 0x48, 0x81, 0x02, 0x09, 0x49, 0x81, 0x02, 0x95, 0x01, 0x05,
    0x01, 0xA4, 0x26, 0x50, 0x0D, 0x75, 0x10, 0x55, 0x0F, 0x65, 0x11, 0x09,
    0x30, 0x35, 0x00, 0x46, 0x35, 0x01, 0x95, 0x02, 0x81, 0x02, 0x26, 0x50,
    0x07, 0x46, 0xAE, 0x00, 0x09, 0x31, 0x81, 0x02, 0xB4, 0xC0, 0x05, 0x0D,
    0x09, 0x22, 0xA1, 0x02, 0x05, 0x0D, 0x09, 0x42, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x01, 0x81, 0x03, 0x75, 0x06,
    0x09, 0x51, 0x25, 0x3F, 0x81, 0x02, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x09,
    0x48, 0x81, 0x02, 0x09, 0x49, 0x81, 0x02, 0x95, 0x01, 0x05, 0x01, 0xA4,
    0x26, 0x50, 0x0D, 0x75, 0x10, 0x55, 0x0F, 0x65, 0x11, 0x09, 0x30, 0x35,
    0x00, 0x46, 0x35, 0x01, 0x95, 0x02, 0x81, 0x02, 0x26, 0x50, 0x07, 0x46,
    0xAE, 0x00, 0x09, 0x31, 0x81, 0x02, 0xB4, 0xC0, 0x05, 0x0D, 0x09, 0x56,
    0x55, 0x00, 0x65, 0x00, 0x27, 0xFF, 0xFF, 0xFF, 0x7F, 0x95, 0x01, 0x75,
    0x20, 0x81, 0x02, 0x09, 0x54, 0x25, 0x7F, 0x95, 0x01, 0x75, 0x08, 0x81,
    0x02, 0x85, 0x0A, 0x09, 0x55, 0x25, 0x0A, 0xB1, 0x02, 0x85, 0x44, 0x06,
    0x00, 0xFF, 0x09, 0xC5, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x96,
    0x00, 0x01, 0xB1, 0x02, 0xC0, 0x06, 0xFF, 0x01, 0x09, 0x01, 0xA1, 0x01,
    0x85, 0x02, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x40, 0x09,
    0x00, 0x81, 0x02, 0xC0, 0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01, 0x85,
    0x03, 0x75, 0x08, 0x95, 0x3F, 0x09, 0x01, 0x91, 0x02, 0xC0, 0x06, 0x01,
    0xFF, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x04, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x13, 0x09, 0x00, 0x81, 0x02, 0xC0,
};

static const UCHAR p14s_config[] = {
    9, 2, 41, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 3, 0, 0, 0,
    9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(p14s_desc) & 255, sizeof(p14s_desc) >> 8,
    7, 5, 0x81, 3, 64, 0, 1,
    7, 5, 0x02, 3, 64, 0, 2
};

#define P14S_REPORT_LEN 116
#define P14S_READ_LEN 128
#define P14S_PACKET_LEN 64

static unsigned idle_requests, maxc_requests;

static NTSTATUS P14sProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                            ULONG len, PVOID data, PULONG used)
{
    static const WCHAR ids[] = L"USB\\VID_04F3&PID_2D4A\0";
    CHECK(device && prop == DevicePropertyHardwareID && len >= sizeof(ids));
    memcpy(data, ids, sizeof(ids));
    *used = sizeof(ids);
    return STATUS_SUCCESS;
}

static void P14sDescriptor(PURB urb)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *req = &urb->UrbControlDescriptorRequest;
    const UCHAR *data;
    ULONG bytes;

    CHECK(!req->Index && !req->LanguageId);
    switch (req->DescriptorType) {
    case USB_DEVICE_DESCRIPTOR_TYPE:
        data = p14s_device;
        bytes = sizeof(p14s_device);
        break;
    case USB_CONFIGURATION_DESCRIPTOR_TYPE:
        data = p14s_config;
        bytes = sizeof(p14s_config);
        CHECK(req->TransferBufferLength == 9 || req->TransferBufferLength == bytes);
        break;
    default:
        CHECK(req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE);
        data = p14s_desc;
        bytes = sizeof(p14s_desc);
        break;
    }
    CHECK(req->Hdr.Function == (data == p14s_desc ? URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE :
                               URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE));
    CHECK(req->TransferBufferLength == bytes ||
          (data == p14s_config && req->TransferBufferLength == 9));
    memcpy(req->TransferBuffer, data, req->TransferBufferLength);
}

static void P14sSelect(PURB urb)
{
    PUSBD_INTERFACE_INFORMATION info = &urb->UrbSelectConfiguration.Interface;
    unsigned i;

    CHECK(level == PASSIVE_LEVEL);
    if (!urb->UrbSelectConfiguration.ConfigurationDescriptor) {
        CHECK(!urb->UrbSelectConfiguration.ConfigurationHandle);
        deselects++;
        return;
    }
    CHECK(urb->UrbHeader.Length == GET_SELECT_CONFIGURATION_REQUEST_SIZE(1, 2));
    CHECK(info->Length == GET_USBD_INTERFACE_SIZE(2) && info->NumberOfPipes == 2);
    CHECK(!info->InterfaceNumber && !info->AlternateSetting);
    CHECK(!memcmp(urb->UrbSelectConfiguration.ConfigurationDescriptor,
                  p14s_config, sizeof(p14s_config)));
    for (i = 0; i < 2; i++) {
        const UCHAR *ep = p14s_config + 27 + i * 7;
        PUSBD_PIPE_INFORMATION pipe = &info->Pipes[i];

        CHECK(!pipe->PipeHandle && pipe->MaximumTransferSize == MAX_READ);
        pipe->EndpointAddress = ep[2];
        pipe->MaximumPacketSize = ep[4];
        pipe->Interval = ep[6];
        pipe->PipeType = UsbdPipeTypeInterrupt;
        pipe->PipeHandle = i ? (PVOID)&selects : (PVOID)&interrupt_irp;
    }
    urb->UrbSelectConfiguration.ConfigurationHandle = &selects;
    info->InterfaceHandle = &maxc_requests;
    selects++;
}

static void P14sClassRequest(PURB urb)
{
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *req = &urb->UrbControlVendorClassRequest;
    UCHAR *data = req->TransferBuffer;

    CHECK(level == PASSIVE_LEVEL && !req->Index);
    if (req->Request == 0x0A) {
        CHECK(req->Value == 0 && req->TransferBufferLength == 0);
        CHECK(req->TransferFlags == (USBD_TRANSFER_DIRECTION_OUT | USBD_SHORT_TRANSFER_OK));
        CHECK(!idle_requests && !maxc_requests);
        idle_requests++;
    } else {
        CHECK(req->Request == 0x01 && req->Value == 0x030A);
        CHECK(req->TransferBufferLength == 2);
        CHECK(req->TransferFlags == (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK));
        CHECK(idle_requests == 1 && !maxc_requests);
        data[0] = 0x0A;
        data[1] = 10;
        maxc_requests++;
    }
}

static NTSTATUS P14sCallDriver(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    PURB urb;

    if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) return CallDriver(device, irp);
    CHECK(sp->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB);
    urb = sp->Parameters.Others.Argument1;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_CLASS_INTERFACE:
        P14sClassRequest(urb);
        break;
    case URB_FUNCTION_SELECT_CONFIGURATION:
        P14sSelect(urb);
        break;
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
        CHECK(level == DISPATCH_LEVEL && !interrupt_irp);
        CHECK(urb->UrbBulkOrInterruptTransfer.TransferBufferLength == P14S_READ_LEN);
        CHECK(urb->UrbBulkOrInterruptTransfer.PipeHandle == &interrupt_irp);
        CHECK(urb->UrbBulkOrInterruptTransfer.TransferFlags ==
              (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK));
        interrupt_irp = irp;
        return STATUS_PENDING;
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE:
        P14sDescriptor(urb);
        break;
    default:
        CHECK(0);
    }
    urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    CompleteLower(device, irp, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static unsigned PanelX(unsigned slot) { return slot * 3408 / 9; }
static unsigned PanelY(unsigned slot) { return (9 - slot) * 1872 / 9; }
static unsigned ScaledX(unsigned slot) { return PanelX(slot) * 65535UL / 3408; }
static unsigned ScaledY(unsigned slot) { return PanelY(slot) * 65535UL / 1872; }

static void MakeReport(UCHAR *report, unsigned count, ULONG scan)
{
    unsigned i;
    memset(report, 0, P14S_REPORT_LEN);
    report[0] = 1;
    for (i = 0; i < count; i++) {
        UCHAR *p = report + 1 + 11 * i;
        unsigned x = PanelX(i), y = PanelY(i);

        p[0] = (UCHAR)(1 | ((i + 1) << 2));
        p[1] = 12;
        p[2] = 14;
        p[3] = p[5] = (UCHAR)x;
        p[4] = p[6] = (UCHAR)(x >> 8);
        p[7] = p[9] = (UCHAR)y;
        p[8] = p[10] = (UCHAR)(y >> 8);
    }
    report[111] = (UCHAR)scan;
    report[112] = (UCHAR)(scan >> 8);
    report[113] = (UCHAR)(scan >> 16);
    report[114] = (UCHAR)(scan >> 24);
    report[115] = (UCHAR)count;
}

static void CompleteReport(const UCHAR *report, ULONG copied, ULONG transferred)
{
    struct _URB_BULK_OR_INTERRUPT_TRANSFER *read = &extension.RdUrb.UrbBulkOrInterruptTransfer;

    if (!interrupt_irp) RunDpc();
    CHECK(interrupt_irp && read->TransferBuffer == extension.RdBuf);
    CHECK(copied <= read->TransferBufferLength);
    memcpy(read->TransferBuffer, report, copied);
    read->TransferBufferLength = transferred;
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
}

static void CheckContacts(unsigned count, ULONG frame, ULONG samples)
{
    struct tw_info info;
    struct tw_touch touch;
    unsigned i;

    if (native_mode) {
        const struct tw_frame *f = &extension.Hid.partial[0].frame;
        CHECK(f->n == count);
        for (i = 0; i < count; i++)
            CHECK(f->c[i].x == ScaledX(i) && f->c[i].y == ScaledY(i));
        return;
    }
    CHECK(FillInfo(&extension, &info, 1) == STATUS_SUCCESS);
    CHECK(!!info.rawdown == (count != 0));
    CHECK(info.rawseq == samples && extension.Eng.st.frames == frame);
    tw_touch_fill(&touch, &extension.Eng, 0);
    CHECK(touch.n == count);
    for (i = 0; i < count; i++) {
        CHECK(touch.p[i].id == i + 1 && touch.p[i].flags == TWT_DOWN);
        CHECK(touch.p[i].x == ScaledX(i) && touch.p[i].y == ScaledY(i));
    }
    i = count ? count - 1 : 9;
    CHECK(info.rawx == ScaledX(i) && info.rawy == ScaledY(i));
}

static void CheckDropped(const UCHAR *report, ULONG copied, ULONG transferred)
{
    struct tw_partial before;
    ULONG frames = extension.Eng.st.frames, samples = extension.Eng.st.rawseq;
    ULONGLONG native_frame = extension.NativeFrame[0];
    ULONG head = extension.Qh;

    memcpy(&before, &extension.Hid.partial[0], sizeof(before));
    CompleteReport(report, copied, transferred);
    CHECK(extension.Eng.st.frames == frames);
    CHECK(extension.Eng.st.rawseq == samples && extension.Qh == head);
    CHECK(extension.NativeFrame[0] == native_frame);
    CHECK(!memcmp(&before, &extension.Hid.partial[0], sizeof(before)));
}

static void CheckLongReports(ULONG head)
{
    UCHAR report[P14S_READ_LEN];
    ULONG len, frames = extension.Eng.st.frames, samples = extension.Eng.st.rawseq;

    MakeReport(report, 10, 0x01020309UL);
    memset(report + P14S_REPORT_LEN, 0xA5, sizeof(report) - P14S_REPORT_LEN);
    CompleteReport(report, P14S_REPORT_LEN, P14S_REPORT_LEN);
    CheckContacts(10, ++frames, ++samples);
    for (len = P14S_REPORT_LEN + 1; len <= P14S_READ_LEN; len++) {
        CheckDropped(report, len, len);
        CHECK(extension.Qh == head);
    }
    MakeReport(report, 0, 0x0102030AUL);
    CompleteReport(report, P14S_REPORT_LEN, P14S_REPORT_LEN);
    CheckContacts(0, frames + 1, samples);
}

static void FindingText(void *context, const char *text, unsigned size)
{
    strncat((char *)context, text, size);
}

static void CheckSnapshotFindings(void)
{
    static struct rdch_hid parsed;
    char text[2048] = {0};
    struct rdch_out out;
    struct rdch_usb usb;
    struct rdch_usb_input input;
    struct rdch_snapshot_block binding, identity;
    const UCHAR *device, *config, *original;
    ULONG bytes = (ULONG)snapshot_bytes;
    device = FindSnapshotBlock(snapshot_data, bytes, RDCH_SN_USB_DEVICE);
    config = FindSnapshotBlock(snapshot_data, bytes, RDCH_SN_USB_CONFIG);
    original = FindSnapshotBlock(snapshot_data, bytes, RDCH_SN_REPORT_DESC);
    CHECK(device && config && original);
    CHECK(!memcmp(original + RDCH_SN_DESC_DATA, p14s_desc, sizeof(p14s_desc)));
    identity.type = RDCH_SN_IDENTITY;
    identity.length = RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_SIZE + RDCH_SN_ID_ACPI_SIZE;
    identity.data = FindSnapshotBlock(snapshot_data, bytes, identity.type);
    binding.type = RDCH_SN_BINDING;
    binding.length = RDCH_SN_BINDING_SIZE;
    binding.data = FindSnapshotBlock(snapshot_data, bytes, binding.type);
    CHECK(identity.data && binding.data);
    CHECK(rdch_usb_dump(NULL, &usb, device, sizeof(p14s_device), config + RDCH_SN_CFG_DATA,
                        sizeof(p14s_config), rdch_get32(config + RDCH_SN_CFG_FLAGS)));
    rdch_usb_select(&usb, &input, &identity);
    CHECK(input.packet == 64);
    rdch_hid_dump(NULL, &parsed, original + RDCH_SN_DESC_DATA, sizeof(p14s_desc));
    rdch_out_init(&out, FindingText, text, sizeof(text) - 1);
    rdch_findings(&out, &parsed, sizeof(p14s_desc), sizeof(p14s_desc), 0, &input, &binding, NULL);
    CHECK(strstr(text, "116 bytes; the interrupt IN endpoint carries 64: one report takes 2 transfers."));
    CHECK(strstr(text, "The driver reads 128 bytes (2 packets)"));
}

static void CheckHidRead(const UCHAR *report, ULONG len)
{
    static const UCHAR absolute[] = {TOUCH_REPORT_ABSOLUTE, 0, 255, 127, 255, 127, 0, 0};
    TEST_IRP read;
    UCHAR upstream[P14S_READ_LEN];
    ULONG frames = extension.Eng.st.frames;
    unsigned completions = completed;

    memset(upstream, 0xCC, sizeof(upstream));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, upstream, sizeof(upstream), 0) == STATUS_PENDING);
    CHECK(completed == completions);
    CompleteReport(report, len, len);
    CHECK(completed == completions + 1 && last_completed == &read.irp);
    CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS);
    if (native_mode) {
        CHECK(read.irp.IoStatus.Information == P14S_REPORT_LEN);
        CHECK(!memcmp(upstream, report, P14S_REPORT_LEN));
        CHECK(upstream[P14S_REPORT_LEN] == 0xCC);
        CHECK(extension.Eng.st.frames == frames);
    } else {
        CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES);
        CHECK(!memcmp(upstream, absolute, sizeof(absolute)));
        CHECK(extension.Eng.st.frames == frames + 1);
    }
}

int __cdecl main(int argc, char **argv)
{
    static DEVX p14s_extension;
    static const unsigned counts[] = {1, 2, 10, 0};
    static const UCHAR vendor02[65] = {2}, vendor04[20] = {4};
    struct tw_cmd cmd;
    UCHAR report[P14S_READ_LEN];
    unsigned i, before, short_logs;
    ULONG head, delivered;
    const UCHAR *block;

    CHECK(argc == 1 || (argc == 2 && !strcmp(argv[1], "--native")));
    native_mode = argc == 2;
    debug_level = RDCH_LEVEL_NORMAL;
    extension_pages = &p14s_extension;
    main_fiber = ConvertThreadToFiber(NULL);
    CHECK(main_fiber != NULL);
    lower.StackSize = 2;
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    CHECK(sizeof(p14s_desc) == 945 && sizeof(p14s_config) == 41);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Native == native_mode);
    CHECK(idle_requests == 1 && maxc_requests == 1 && !extension.ModeSet && extension.Maxc == 10);
    CHECK(extension.Hid.ndigi == 1 && extension.Hid.d[0].app == TW_APP_TOUCHSCREEN);
    CHECK(extension.ReportLen == P14S_REPORT_LEN);
    CHECK(extension.ReadLen == P14S_READ_LEN);
    CHECK(extension.InMax == P14S_PACKET_LEN && extension.In == &interrupt_irp);
    CHECK(extension.ReportBits[REPORT_INPUT][2] == 64 * 8);
    CHECK(extension.ReportBits[REPORT_INPUT][4] == 19 * 8);
    CHECK(extension.ReportBits[REPORT_OUTPUT][3] == 63 * 8);
    CHECK(extension.ReportBits[REPORT_FEATURE][0x0A] == 8);
    CHECK(extension.ReportBits[REPORT_FEATURE][0x44] == 256 * 8);
    /* Release 1's descriptor, byte for byte: the collections of reports 2 to 4 are on vendor and
     * reserved pages and are not presented (record 0030, section 6). */
    CHECK(!extension.Pass);
    if (native_mode) CHECK(!memcmp(extension.Up, p14s_desc, sizeof(p14s_desc)));
    else {
        static UCHAR generated[1024];
        ULONG bytes = TouchBuildDescriptor(generated, sizeof(generated));
        CHECK(extension.UpLen == bytes + sizeof(g_Vendor) && !memcmp(extension.Up, generated, bytes));
        CHECK(!memcmp(extension.Up + bytes, g_Vendor, sizeof(g_Vendor)));
    }
    RunDpc();
    CHECK(interrupt_irp);
    puts("PASS P14s start submits 128 bytes on a 64-byte pipe and sends SET_IDLE and GET_REPORT(0Ah)");

    memset(&cmd, 0, sizeof(cmd));
    cmd.magic = TW_MAGIC;
    cmd.op = TWC_CALIB_ON;
    CHECK(RunCommand(&extension, &cmd, FALSE) == STATUS_NOT_SUPPORTED);
    extension.Enabled = FALSE;
    head = extension.Qh;
    for (i = 0; i < RTL_NUMBER_OF(counts); i++) {
        MakeReport(report, counts[i], 0x01020304UL + i);
        /* Both packets belong to this one completion. */
        CompleteReport(report, P14S_REPORT_LEN, P14S_REPORT_LEN);
        CheckContacts(counts[i], i + 1, i < 3 ? i + 1 : 3);
        CHECK(extension.Qh == head);
    }
    puts("PASS P14s complete reports publish 1, 2, 10 and 0 contacts at the expected positions");

    /* The lift left a zero count in the buffer. A driver that reads beyond
     * the first packet can still turn the tip in this prefix into a frame.
     */
    MakeReport(report, 1, 0x01020308UL);
    before = debug_lines;
    CheckDropped(report, P14S_PACKET_LEN, P14S_PACKET_LEN);
    short_logs = debug_lines - before;
    memset(report + P14S_REPORT_LEN, 0xA5, sizeof(report) - P14S_REPORT_LEN);
    CheckDropped(report, sizeof(report), P14S_READ_LEN + 1);
    puts("PASS P14s short and 129-byte completions produce no frame or engine input");
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_BINDING);
    CHECK(block && rdch_get32(block + RDCH_SN_BIND_READ) == 128);
    CHECK(rdch_get32(block + RDCH_SN_BIND_LONGEST) == 116);
    CHECK(rdch_get32(block + RDCH_SN_BIND_CONTACTS) == 10);
    CHECK(rdch_get32(block + RDCH_SN_BIND_SERVED) == 10);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_FEATURES);
    CHECK(block && block[RDCH_SN_FEAT_ID] == 0x0A && block[RDCH_SN_FEAT_LENGTH] == 2);
    CHECK(rdch_get16(block + RDCH_SN_FEAT_PAGE) == 13 &&
          rdch_get16(block + RDCH_SN_FEAT_USAGE) == 0x55);
    CHECK(rdch_get32(block + RDCH_SN_FEAT_STATUS) == STATUS_SUCCESS);
    CHECK(block[RDCH_SN_FEAT_DATA] == 0x0A && block[RDCH_SN_FEAT_DATA + 1] == 10);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_TRANSFER);
    CHECK(block && rdch_get32(block + RDCH_SN_XFER_COMPLETED) == 6);
    delivered = rdch_get32(block + RDCH_SN_XFER_DELIVERED);
    CHECK(rdch_get32(block + RDCH_SN_XFER_SHORT) == 1);
    CHECK(rdch_get32(block + RDCH_SN_XFER_LONG) == 1);
    CHECK(rdch_get32(block + RDCH_SN_XFER_LONGEST) == 129);
    CHECK(!!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_PRESENTED_DESC) ==
          !native_mode);
    CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS));
    CheckSnapshotFindings();
    debug_level = RDCH_LEVEL_DIAG;
    CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_SUCCESS);
    CheckLongReports(head);
    MakeReport(report, 1, 0x7BADCAFEUL);
    CompleteReport(report, P14S_REPORT_LEN, P14S_REPORT_LEN);
    CHECK(extension.CaptureCount != 0);
    CHECK(delivered == 0);
    cmd.op = TWC_CALIB_OFF;
    CHECK(RunCommand(&extension, &cmd, FALSE) == STATUS_NOT_SUPPORTED);
    debug_level = RDCH_LEVEL_NORMAL;
    CHECK(SetLevel(RDCH_LEVEL_NORMAL) == STATUS_SUCCESS);
    debug_level = RDCH_LEVEL_DIAG;
    CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_SUCCESS);
    MakeReport(report, 0, 0x01020309UL);
    CompleteReport(report, P14S_REPORT_LEN, P14S_REPORT_LEN);
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS);
    CHECK(block && rdch_get16(block + RDCH_SN_REPORT_LENGTH) == 116);
    CHECK(block[RDCH_SN_REPORT_DATA] == 1);
    for (i = 0; i < RDCH_SN_REPORT_COUNT + 2; i++) {
        MakeReport(report, 0, 0x01020300UL + i);
        CompleteReport(report, P14S_REPORT_LEN, P14S_REPORT_LEN);
    }
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS);
    CHECK(block);
    for (i = 0; i < RDCH_SN_REPORT_COUNT; i++) {
        CHECK(rdch_get16(block + RDCH_SN_REPORT_LENGTH) == P14S_REPORT_LEN);
        CHECK(rdch_get16(block + RDCH_SN_REPORT_FLAGS) == 0);
        CHECK(block[RDCH_SN_REPORT_DATA + 111] == i + 2);
        block += RDCH_SN_REPORT_DATA + P14S_REPORT_LEN;
    }
    debug_level = RDCH_LEVEL_NORMAL;
    CHECK(SetLevel(RDCH_LEVEL_NORMAL) == STATUS_SUCCESS);
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS));

    extension.Enabled = TRUE;
    ResetReports(&extension, FALSE);
    MakeReport(report, 1, 0x0102030BUL);
    /* Move the first contact to the far edge to trigger an absolute report. */
    report[4] = report[6] = (UCHAR)3408;
    report[5] = report[7] = 3408 >> 8;
    CheckHidRead(report, P14S_REPORT_LEN);
    if (native_mode) {
        memset(report + P14S_REPORT_LEN, 0xA5, sizeof(report) - P14S_REPORT_LEN);
        CheckDropped(report, sizeof(report), sizeof(report));
        puts("PASS P14s native reads deliver only exact-length reports");
    } else {
        puts("PASS P14s translated read delivers the absolute pointer report");
        CheckDropped(vendor02, sizeof(vendor02), sizeof(vendor02));
        CheckDropped(vendor04, sizeof(vendor04), sizeof(vendor04));
        puts("PASS P14s translated vendor inputs produce no touch frames");
    }
    CHECK(interrupt_irp == NULL);
    RunDpc();
    CHECK(interrupt_irp);
    head = extension.FillGeneration;
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_DEVICE_NOT_READY);
    CHECK(!snapshot_bytes && extension.FillGeneration == head);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && !interrupt_irp && selects == 1 && deselects == 1);
    printf("P14s short report log lines: %u\n", short_logs);
    /* The diagnostic line is written in native report mode only. */
    CHECK(short_logs == (native_mode ? 1U : 0U));
    puts("PASS P14s dropped short report: one log line in native mode, none in translate mode");
    return 0;
}
#endif
