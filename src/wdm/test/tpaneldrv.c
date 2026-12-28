/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Vendor packet panels in RDCTOUCH.SYS (record 0030, section 8): the lifecycle kernel stubs
 * with a USB lower stack that has one vendor interface. The profile row is this fixture's.
 * The packets are written from the formats of usbtouchscreen.c's egalax_read_data,
 * mtouch_read_data, gunze_read_data and nexio_read_data; no code is copied.
 */
#ifdef PANEL_DRIVER_INCLUDE
static NTSTATUS PanelCallDriver(PDEVICE_OBJECT device, PIRP irp);
static BOOLEAN PanelCancelIrp(PIRP irp);
static PIRP PanelAllocateIrp(CCHAR stack, BOOLEAN quota);
static NTSTATUS PanelProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                              ULONG len, PVOID data, PULONG used);
#undef IoCallDriver
#define IoCallDriver PanelCallDriver
#undef IoCancelIrp
#define IoCancelIrp PanelCancelIrp
#undef IoAllocateIrp
#define IoAllocateIrp PanelAllocateIrp
#undef IoGetDeviceProperty
#define IoGetDeviceProperty PanelProperty
#include "../../core/touch/bind/tbind.h"
static const struct tb_profile *PanelLookup(tw_u16 vid, tw_u16 pid, int mi, tw_u16 bcd, int cls);
#define tb_lookup PanelLookup
#ifndef PANEL_DRIVER_SOURCE
#define PANEL_DRIVER_SOURCE "../rdctouch.c"
#endif
#include PANEL_DRIVER_SOURCE
#undef tb_lookup
#else
#define PANEL_DRIVER_INCLUDE
#define RDCTOUCH_SOURCE "tpaneldrv.c"
#define main lifecycle_main
#include "trdclife.c"
#undef main
#undef IoCallDriver
#undef IoCancelIrp
#undef IoAllocateIrp
#undef IoGetDeviceProperty

static const UCHAR panel_device[] = {
    18, 1, 0, 2, 0, 0, 0, 8, 0x09, 0x12, 0x07, 0x00, 0x00, 0x01, 0, 0, 0, 1
};

static UCHAR interrupt_config[] = {
    9, 2, 25, 0, 1, 1, 0, 0xA0, 18,
    9, 4, 0, 0, 1, 0xFF, 0, 0, 0,
    7, 5, 0x81, 3, 8, 0, 10
};
static const UCHAR bulk_config[] = {
    9, 2, 32, 0, 1, 1, 0, 0xA0, 18,
    9, 4, 0, 0, 2, 0xFF, 0, 0, 0,
    7, 5, 0x81, 2, 64, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0
};

static struct tb_profile profile = {
    0x1209, 7, TB_MI_WHOLE, 0, 0xFFFF, 1, TB_CLASS_ANY, TB_TRANSPORT_VENDOR,
    NULL, 0, "-", NULL, "test-only vendor panel", 1
};

static const UCHAR *config;
static ULONG config_bytes, read_bytes, packet_size;
static BOOLEAN function_node, unread_ids, inline_acks, fail_allocation;
static unsigned ack_depth, ack_deepest;
static unsigned stalls;
static int fail_control = -1;
static PIRP ack_irp;
static PURB ack_urb;
static unsigned acks, ack_cancels, resets, bulk_in, bulk_out;
static char requests[256];

static void Request(const char *text)
{
    CHECK(strlen(requests) + strlen(text) + 2 < sizeof(requests));
    if (requests[0]) strcat(requests, " ");
    strcat(requests, text);
}

static const struct tb_profile *PanelLookup(tw_u16 vid, tw_u16 pid, int mi, tw_u16 bcd, int cls)
{
    CHECK(vid == 0x1209 && pid == 7 && bcd == 0x0100 && cls == 0xFF);
    CHECK(mi == (function_node ? 0 : TB_MI_WHOLE));
    return &profile;
}

static NTSTATUS PanelProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                              ULONG len, PVOID data, PULONG used)
{
    static const WCHAR whole[] = L"USB\\VID_1209&PID_0007&REV_0100\0USB\\VID_1209&PID_0007\0";
    static const WCHAR function[] =
        L"USB\\VID_1209&PID_0007&REV_0100&MI_00\0USB\\VID_1209&PID_0007&MI_00\0";
    ULONG bytes = function_node ? sizeof(function) : sizeof(whole);
    CHECK(device && prop == DevicePropertyHardwareID && len >= bytes);
    if (unread_ids) return STATUS_UNSUCCESSFUL;
    memcpy(data, function_node ? function : whole, bytes);
    *used = bytes;
    return STATUS_SUCCESS;
}

static void PanelSelect(PURB urb)
{
    PUSBD_INTERFACE_INFORMATION info = &urb->UrbSelectConfiguration.Interface;
    unsigned i, count = config[13];

    if (!urb->UrbSelectConfiguration.ConfigurationDescriptor) {
        deselects++;
        return;
    }
    CHECK(info->NumberOfPipes == count && !info->InterfaceNumber && !info->AlternateSetting);
    for (i = 0; i < count; i++) {
        const UCHAR *ep = config + 18 + 7 * i;
        info->Pipes[i].EndpointAddress = ep[2];
        info->Pipes[i].MaximumPacketSize = ep[4];
        info->Pipes[i].Interval = ep[6];
        info->Pipes[i].PipeType = ep[3] == 2 ? UsbdPipeTypeBulk : UsbdPipeTypeInterrupt;
        info->Pipes[i].PipeHandle = i ? (PVOID)&acks : (PVOID)&interrupt_irp;
    }
    urb->UrbSelectConfiguration.ConfigurationHandle = &selects;
    selects++;
}

static void PanelDescriptor(PURB urb)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *req = &urb->UrbControlDescriptorRequest;
    const UCHAR *data = panel_device;
    ULONG bytes = sizeof(panel_device);

    CHECK(req->Hdr.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE);
    if (req->DescriptorType != USB_DEVICE_DESCRIPTOR_TYPE) {
        /* No report descriptor is ever asked of a vendor panel. */
        CHECK(req->DescriptorType == USB_CONFIGURATION_DESCRIPTOR_TYPE);
        data = config;
        bytes = config_bytes;
    }
    if (bytes > req->TransferBufferLength) bytes = req->TransferBufferLength;
    memcpy(req->TransferBuffer, data, bytes);
    req->TransferBufferLength = bytes;
}

static void PanelRequest(PURB urb)
{
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *req = &urb->UrbControlVendorClassRequest;
    char line[40];
    BOOLEAN in = (req->TransferFlags & USBD_TRANSFER_DIRECTION_IN) != 0;

    CHECK(level == PASSIVE_LEVEL && req->Hdr.Function == URB_FUNCTION_VENDOR_DEVICE);
    sprintf(line, "%s%02X:%x,%x,%lu", in ? "i" : "o", req->Request, req->Value, req->Index,
            req->TransferBufferLength);
    Request(line);
    if (req->Request == (UCHAR)fail_control || (stalls && req->Request == 1 && stalls--)) {
        urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
        return;
    }
    if (in) {
        CHECK(req->Request == 0x0A && req->TransferBufferLength == 16);
        memset(req->TransferBuffer, 0, 16);
        ((UCHAR *)req->TransferBuffer)[3] = 4;
        ((UCHAR *)req->TransferBuffer)[4] = 7;
    } else if (!req->Request)
        CHECK(!memcmp(req->TransferBuffer, "\x0A\x01" "A", 3));
}

/* The NEXIO start: two reads that find nothing, the command, three replies. */
static BOOLEAN BulkStart(PURB urb)
{
    struct _URB_BULK_OR_INTERRUPT_TRANSFER *req = &urb->UrbBulkOrInterruptTransfer;
    if (req->PipeHandle == &acks) {
        if (level != PASSIVE_LEVEL || req->TransferBufferLength != 4) return FALSE;
        CHECK(!memcmp(req->TransferBuffer, "\x82\x04\x0A\x0F", 4));
        bulk_out++;
        return TRUE;
    }
    if (level != PASSIVE_LEVEL) return FALSE;
    CHECK(req->TransferBufferLength == 1024);
    bulk_in++;
    if (!bulk_out) req->TransferBufferLength = 0;
    else {
        memcpy(req->TransferBuffer, "\x83\x04" "v1", 4);
        req->TransferBufferLength = 4;
    }
    return TRUE;
}

static NTSTATUS PanelCallDriver(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    PURB urb;
    NTSTATUS status = STATUS_SUCCESS;

    if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) return CallDriver(device, irp);
    urb = sp->Parameters.Others.Argument1;
    urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_SELECT_CONFIGURATION:
        PanelSelect(urb);
        break;
    case URB_FUNCTION_RESET_PIPE:
        CHECK(level == PASSIVE_LEVEL);
        Request(urb->UrbPipeRequest.PipeHandle == &interrupt_irp ? "R" : "Ro");
        resets++;
        break;
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
        PanelDescriptor(urb);
        break;
    case URB_FUNCTION_VENDOR_DEVICE:
        PanelRequest(urb);
        break;
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
        if (config == bulk_config && BulkStart(urb)) break;
        if (urb->UrbBulkOrInterruptTransfer.PipeHandle == &acks) {
            CHECK(!ack_irp && urb->UrbBulkOrInterruptTransfer.TransferBufferLength == 2);
            CHECK(!memcmp(urb->UrbBulkOrInterruptTransfer.TransferBuffer, "\xAA\x02", 2));
            CHECK(!(urb->UrbBulkOrInterruptTransfer.TransferFlags & USBD_TRANSFER_DIRECTION_IN));
            acks++;
            if (inline_acks) {
                if (++ack_depth > ack_deepest) ack_deepest = ack_depth;
                CompleteLower(device, irp, STATUS_SUCCESS);
                ack_depth--;
                return STATUS_SUCCESS;
            }
            ack_irp = irp;
            ack_urb = urb;
            return STATUS_PENDING;
        }
        CHECK(level == DISPATCH_LEVEL && !interrupt_irp);
        CHECK(urb->UrbBulkOrInterruptTransfer.TransferBufferLength == read_bytes);
        interrupt_irp = irp;
        return STATUS_PENDING;
    default:
        CHECK(0 && "a request a vendor panel does not take");
    }
    CompleteLower(device, irp, status);
    return status;
}

static void FinishAck(NTSTATUS status, USBD_STATUS usb)
{
    PIRP irp = ack_irp;
    KIRQL old = level;
    CHECK(irp != NULL);
    ack_irp = NULL;
    ack_urb->UrbHeader.Status = usb;
    level = DISPATCH_LEVEL;
    CompleteLower(&lower, irp, status);
    level = old;
}

static PIRP PanelAllocateIrp(CCHAR stack, BOOLEAN quota)
{
    return fail_allocation ? NULL : AllocateIrp(stack, quota);
}

static BOOLEAN PanelCancelIrp(PIRP irp)
{
    if (irp != ack_irp) return CancelIrp(irp);
    ack_cancels++;
    FinishAck(STATUS_CANCELLED, USBD_STATUS_CANCELED);
    return TRUE;
}

static void Packet(const void *data, ULONG bytes)
{
    if (!interrupt_irp) RunDpc();
    CHECK(interrupt_irp && bytes <= extension.ReadLen);
    memcpy(extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBuffer, data, bytes);
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = bytes;
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
}

static ULONG ProfileWord(ULONG offset)
{
    const UCHAR *block;
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_PROFILE);
    CHECK(block != NULL);
    /* The descriptor made for the panel is not reported as the device's. */
    CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REPORT_DESC));
    CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS));
    return rdch_get32(block + offset);
}

static void Contact(unsigned n, unsigned x, unsigned y)
{
    struct tw_touch touch;
    tw_touch_fill(&touch, &extension.Eng, 0);
    CHECK(touch.n == n);
    if (!n) return;
    /* one bit is dropped on the way through the panel's own report */
    CHECK(touch.p[0].x >= x - (x != 0) && touch.p[0].x <= x + 1);
    CHECK(touch.p[0].y >= y - (y != 0) && touch.p[0].y <= y + 1);
}

static void StartPanel(const char *decoder, const UCHAR *descriptor, ULONG bytes, ULONG read)
{
    profile.decoder = decoder;
    config = descriptor;
    config_bytes = bytes;
    read_bytes = read;
    packet_size = config[22];
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(selects == 1 && extension.OwnsConfig == !function_node && extension.Maxc == 1);
    CHECK(extension.StatusKinds == 1 << RDCH_ST_KIND_SCREEN);
    RunDpc();
    CHECK(interrupt_irp != NULL);
}

/* The worker's pass over a recovery already asked for. */
static void RunRecovery(const char *expected)
{
    CHECK(extension.ResetRequested);
    requests[0] = 0;
    SwitchToFiber(worker_fiber);
    CHECK(!strcmp(requests, expected));
    RunDpc();
    CHECK(interrupt_irp != NULL);
}

static void Recover(const char *expected)
{
    if (!interrupt_irp) RunDpc();
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_STALL_PID);
    RunDpc();
    RunRecovery(expected);
}

static void RemovePanel(void)
{
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && !interrupt_irp && !ack_irp);
    CHECK(deselects == (function_node ? 0U : 1U));
}

static void Egalax(void)
{
    /* x 7FFh, y 0, down; a diagnostic packet; the second report split over two reads */
    static const UCHAR first[] = {0x81, 0x00, 0x00, 0x0F, 0x7F, 0x0A, 0x01, 'A'};
    static const UCHAR split1[] = {0x81, 0x08, 0x00}, split2[] = {0x08, 0x00};
    static const UCHAR lift[] = {0x80, 0x08, 0x00, 0x08, 0x00};
    StartPanel("egalax", interrupt_config, sizeof(interrupt_config), 16);
    CHECK(!strcmp(requests, "o00:0,0,3"));
    Packet(first, sizeof(first));
    Contact(1, 65535, 0);
    Packet(split1, sizeof(split1));
    Contact(1, 65535, 0);
    Packet(split2, sizeof(split2));
    Contact(1, 1024UL * 65535 / 2047, 1024UL * 65535 / 2047);
    CHECK(ProfileWord(RDCH_SN_PROF_PACKETS) == 2);
    /* The class byte of a vendor interface, FFh, with the flag that says it was read. */
    CHECK((ProfileWord(RDCH_SN_PROF_TRANSPORT) >> 16 & 0xFF) == 0xFF);
    CHECK(ProfileWord(RDCH_SN_PROF_TRANSPORT) >> 24 & RDCH_SN_PROF_F_CLASS);
    Recover("R o00:0,0,3");
    Contact(0, 0, 0);
    Packet(split1, sizeof(split1));
    Recover("R o00:0,0,3");
    /* The half packet before the recovery is forgotten. */
    Packet(split2, sizeof(split2));
    Contact(0, 0, 0);
    Packet(split1, sizeof(split1));
    Packet(split2, sizeof(split2));
    Contact(1, 1024UL * 65535 / 2047, 1024UL * 65535 / 2047);
    Packet(lift, sizeof(lift));
    Contact(0, 0, 0);
    RemovePanel();
    puts("PASS eGalax: the start request, split and diagnostic packets, recovery");
}

static void Mtouch(void)
{
    static const UCHAR down[11] = {0, 0, 0x40, 0, 0, 0, 0, 0x00, 0x20, 0x00, 0x40};
    static const UCHAR up[11] = {0, 0, 0, 0, 0, 0, 0, 0x00, 0x20, 0x00, 0x40};
    ULONG firmware;
    stalls = 2;
    StartPanel("mtouch", interrupt_config, sizeof(interrupt_config), 16);
    CHECK(!strcmp(requests, "i0A:0,0,16 o07:1,0,0 o01:1,1,0 o01:1,1,0 o01:1,1,0"));
    firmware = ProfileWord(RDCH_SN_PROF_FIRMWARE);
    CHECK(firmware == 0x00070401UL);
    Packet(down, sizeof(down));
    Contact(1, 0x2000UL * 65535 / 0x4000, 65535);
    Packet(down, 5);
    CHECK(ProfileWord(RDCH_SN_PROF_DROPPED) == 1);
    Packet(up, sizeof(up));
    Contact(0, 0, 0);
    Recover("R i0A:0,0,16 o07:1,0,0 o01:1,1,0");
    RemovePanel();
    puts("PASS 3M: the start sequence with its stalls, the firmware revision, recovery");
}

static void E2i(void)
{
    static const UCHAR down[] = {0xB0, 0x00, 0x7F, 0xFF, 0x00, 0x00};
    StartPanel("e2i", interrupt_config, sizeof(interrupt_config), 8);
    CHECK(!strcmp(requests, "R"));
    Packet(down, sizeof(down));
    Contact(1, 65535, 0);
    Recover("R R");
    RemovePanel();
    puts("PASS e2i: the endpoint's CLEAR_FEATURE as a pipe reset, on a function node too");
}

static void Gunze(void)
{
    static const UCHAR down[] = {0xBF, 0x00, 0x7F, 0x00};
    UCHAR small_config[sizeof(interrupt_config)];
    memcpy(small_config, interrupt_config, sizeof(small_config));
    small_config[22] = 4;
    /* The read is shorter than the panel's own report. */
    StartPanel("gunze", small_config, sizeof(small_config), 4);
    CHECK(!requests[0] && extension.ReportLen == TB_PANEL_BYTES);
    Packet(down, sizeof(down));
    Contact(1, 65535, 0);
    RemovePanel();
    puts("PASS Gunze: no start request, reads of four bytes");
}

/* x cell 4 and y cell 3 of a 10 by 8 sensor frame */
static const UCHAR nexio_down[] = {
    0xE1, 0, 18, 0, 10, 0, 8,
    0, 0, 0, 0, 90, 0, 0, 0, 0, 0,
    0, 0, 0, 90, 0, 0, 0, 0
};

static void Nexio(void)
{
    unsigned i;
    StartPanel("nexio", bulk_config, sizeof(bulk_config), 1024);
    CHECK(!requests[0] && bulk_in == 5 && bulk_out == 1);
    Packet(nexio_down, sizeof(nexio_down));
    Contact(1, 8UL * 65535 / 20, 6UL * 65535 / 16);
    CHECK(acks == 1 && ack_irp);
    /* While one is in flight the others wait; each packet gets its own. */
    for (i = 0; i < 3; i++) Packet(nexio_down, sizeof(nexio_down));
    CHECK(acks == 1);
    for (i = 1; i <= 4; i++) {
        CHECK(acks == i && ack_irp);
        FinishAck(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    }
    CHECK(acks == 4 && !ack_irp);
    CHECK(!ProfileWord(RDCH_SN_PROF_ACK_FAILED) && ProfileWord(RDCH_SN_PROF_PACKETS) == 4);
    Packet(nexio_down, sizeof(nexio_down));
    Packet(nexio_down, sizeof(nexio_down));
    CHECK(acks == 5 && ack_irp);
    /* The recovery cancels the acknowledgement before it resets either pipe, and forgets
     * the one owed. */
    Recover("R Ro");
    CHECK(ack_cancels == 1 && bulk_in == 8 && bulk_out == 2);
    CHECK(acks == 5 && !ack_irp && !extension.AcksOwed);
    Packet(nexio_down, sizeof(nexio_down));
    CHECK(acks == 6 && ack_irp);
    /* A backlog behind it completes inline without nesting. */
    for (i = 0; i < 30; i++) Packet(nexio_down, sizeof(nexio_down));
    CHECK(acks == 6);
    inline_acks = TRUE;
    FinishAck(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    CHECK(acks == 36 && !ack_irp && ack_deepest == 1);
    inline_acks = FALSE;
    /* With no memory for an acknowledgement every one owed has failed, and the panel, which
     * may wait for them, is started again without another packet. */
    for (i = 0; i < 4; i++) Packet(nexio_down, sizeof(nexio_down));
    CHECK(acks == 37 && ack_irp);
    fail_allocation = TRUE;
    FinishAck(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    fail_allocation = FALSE;
    CHECK(acks == 37 && !extension.AcksOwed && extension.AckFailures == 3);
    RunRecovery("R Ro");
    CHECK(bulk_out == 3);
    /* So is one whose transfer failed: its pipe may be halted. */
    Packet(nexio_down, sizeof(nexio_down));
    CHECK(acks == 38 && ack_irp);
    FinishAck(STATUS_UNSUCCESSFUL, USBD_STATUS_STALL_PID);
    CHECK(extension.AckFailures == 4);
    RunRecovery("R Ro");
    CHECK(bulk_out == 4);
    Packet(nexio_down, sizeof(nexio_down));
    CHECK(acks == 39 && ack_irp);
    RemovePanel();
    CHECK(ack_cancels == 2);
    puts("PASS NEXIO: the bulk start, one acknowledgement at a time, cancelled at recovery and stop");
}

static BOOLEAN late_ack;

/* The transfer fails by itself between the deadline and the worker's cancellation. */
static void FailLateAck(void)
{
    if (extension.AckFailures != 2 || !ack_irp) return;
    on_device_unlock = NULL;
    late_ack = FALSE;
    FinishAck(STATUS_UNSUCCESSFUL, USBD_STATUS_STALL_PID);
}

/* An acknowledgement the panel never takes ends at the worker's deadline, not before. */
static void NexioStuck(void)
{
    ULONG before;
    StartPanel("nexio", bulk_config, sizeof(bulk_config), 1024);
    Packet(nexio_down, sizeof(nexio_down));
    CHECK(ack_irp && extension.Work.Header.SignalState);
    /* The worker takes the deadline and waits; an acknowledgement in time needs nothing. */
    SwitchToFiber(worker_fiber);
    CHECK(ack_irp && !ack_cancels && !extension.AckFailures);
    FinishAck(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    SwitchToFiber(worker_fiber);
    CHECK(!extension.AckFailures && !extension.ResetRequested && bulk_out == 1);
    Packet(nexio_down, sizeof(nexio_down));
    CHECK(ack_irp && extension.Work.Header.SignalState);
    SwitchToFiber(worker_fiber);
    CHECK(ack_irp && !ack_cancels);
    requests[0] = 0;
    before = ticks;
    SwitchToFiber(worker_fiber);
    CHECK(ticks - before == 20000000UL / tick_increment);
    CHECK(extension.AckFailures == 1 && ack_cancels == 1 && !ack_irp);
    CHECK(!strcmp(requests, "R Ro") && bulk_out == 2);
    RunDpc();
    CHECK(interrupt_irp != NULL);
    /* One that fails after its deadline is counted once. */
    Packet(nexio_down, sizeof(nexio_down));
    SwitchToFiber(worker_fiber);
    CHECK(ack_irp && extension.AckFailures == 1);
    late_ack = TRUE;
    on_device_unlock = FailLateAck;
    SwitchToFiber(worker_fiber);
    CHECK(extension.AckFailures == 2 && !late_ack);
    CHECK(!ack_irp && ack_cancels == 1 && bulk_out == 3);
    RunDpc();
    CHECK(interrupt_irp != NULL);
    Packet(nexio_down, sizeof(nexio_down));
    CHECK(ack_irp != NULL);
    RemovePanel();
    puts("PASS NEXIO: an acknowledgement still pending at its deadline starts the panel again");
}

/* A power change the lower stack refuses leaves the panel running and owed its acknowledgement. */
static void NexioPower(void)
{
    TEST_IRP power;
    unsigned i;
    StartPanel("nexio", bulk_config, sizeof(bulk_config), 1024);
    power_status = STATUS_UNSUCCESSFUL;
    for (i = 0; i < 2; i++) {
        Packet(nexio_down, sizeof(nexio_down));
        if (!interrupt_irp) RunDpc();
        CHECK(ack_irp && interrupt_irp);
        CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING);
        CHECK(!extension.Powered);
        /* First it stalls before the worker looks, then the worker cancels it. */
        if (!i) FinishAck(STATUS_UNSUCCESSFUL, USBD_STATUS_STALL_PID);
        requests[0] = 0;
        SwitchToFiber(worker_fiber);
        CHECK(extension.Powered && !ack_irp && ack_cancels == i);
        CHECK(!strcmp(requests, "R Ro") && bulk_out == i + 2);
        CHECK(!extension.ResetNeeded && !extension.ResetRequested);
        RunDpc();
        CHECK(interrupt_irp != NULL);
    }
    power_status = STATUS_SUCCESS;
    Packet(nexio_down, sizeof(nexio_down));
    CHECK(ack_irp != NULL);
    RemovePanel();
    puts("PASS NEXIO: an acknowledgement missed in a refused power change starts the panel again");
}

static void Overflow(void)
{
    UCHAR data[64], big_config[sizeof(interrupt_config)];
    unsigned i;
    static UCHAR flood[256];
    memcpy(big_config, interrupt_config, sizeof(big_config));
    big_config[22] = 128;
    StartPanel("egalax", big_config, sizeof(big_config), 128);
    for (i = 0; i < 25; i++) {
        static const UCHAR one[] = {0x81, 0x08, 0x00, 0x08, 0x00};
        memcpy(flood + 5 * i, one, 5);
    }
    flood[5 * 24] = 0x80;
    Packet(flood, 125);
    /* The lift was the twenty-fifth packet. */
    Contact(0, 0, 0);
    CHECK(ProfileWord(RDCH_SN_PROF_LOST) == 25 - PANEL_FRAMES);
    (void)data;
    RemovePanel();
    puts("PASS a read with more packets than room ends in the last state");
}

static void Native(void)
{
    static const UCHAR down[11] = {0, 0, 0x40, 0, 0, 0, 0, 0x00, 0x40, 0x00, 0x00};
    static const UCHAR up[11] = {0, 0, 0, 0, 0, 0, 0, 0x00, 0x40, 0x00, 0x00};
    static const UCHAR expect[] = {TB_PANEL_INPUT, 3, 0, 0xFF, 0x7F, 0, 0, 1};
    TEST_IRP packet;
    HID_XFER_PACKET transfer;
    UCHAR report[16], feature[8] = {0};
    unsigned before;
    native_mode = TRUE;
    StartPanel("mtouch", interrupt_config, sizeof(interrupt_config), 16);
    CHECK(extension.Native && extension.UpLen > sizeof(tb_panel_desc));
    CHECK(!memcmp(extension.Up, tb_panel_desc, sizeof(tb_panel_desc)));
    CHECK(Ioctl(&packet, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Packet(down, sizeof(down));
    CHECK(packet.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(packet.irp.IoStatus.Information == TB_PANEL_BYTES && !memcmp(report, expect, sizeof(expect)));
    CHECK(Ioctl(&packet, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Packet(up, sizeof(up));
    CHECK(packet.irp.IoStatus.Status == STATUS_SUCCESS && report[1] == 0 && report[3] == 0xFF);
    /* A contact down at a recovery is lifted, though the panel sends nothing more. */
    CHECK(Ioctl(&packet, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Packet(down, sizeof(down));
    CHECK(packet.irp.IoStatus.Status == STATUS_SUCCESS && report[1] == 3);
    CHECK(Ioctl(&packet, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Recover("R i0A:0,0,16 o07:1,0,0 o01:1,1,0");
    CHECK(packet.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(packet.irp.IoStatus.Information == TB_PANEL_BYTES && report[1] == 0 && report[3] == 0xFF);
    before = lower_calls;
    requests[0] = 0;
    transfer.reportBuffer = feature;
    transfer.reportBufferLen = sizeof(feature);
    transfer.reportId = TB_PANEL_MAXIMUM;
    CHECK(Ioctl(&packet, IOCTL_HID_GET_FEATURE, &transfer, sizeof(transfer), 0) == STATUS_SUCCESS);
    CHECK(feature[0] == TB_PANEL_MAXIMUM && feature[1] == 1 && packet.irp.IoStatus.Information == 2);
    CHECK(!requests[0] && before == lower_calls);
    RemovePanel();
    puts("PASS native mode presents the panel's own descriptor and answers its feature");
}

static void Refused(const char *decoder, ULONG detail, const char *sent)
{
    profile.decoder = decoder;
    config = interrupt_config;
    config_bytes = sizeof(interrupt_config);
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    CHECK(!NT_SUCCESS(PnpStatus(&fdo, IRP_MN_START_DEVICE)));
    CHECK(rdch_get32(refusal_data + RDCH_RF_DETAIL) == detail && !strcmp(requests, sent));
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
}

int __cdecl main(int argc, char **argv)
{
    static DEVX panel_extension;
    const char *name = argc == 2 ? argv[1] : "";

    setvbuf(stdout, NULL, _IONBF, 0);
    extension_pages = &panel_extension;
    main_fiber = ConvertThreadToFiber(NULL);
    CHECK(main_fiber != NULL);
    lower.StackSize = 2;
    CHECK(sizeof(interrupt_config) == interrupt_config[2] && sizeof(bulk_config) == bulk_config[2]);
    if (!strcmp(name, "egalax")) Egalax();
    else if (!strcmp(name, "mtouch")) Mtouch();
    else if (!strcmp(name, "e2i")) E2i();
    else if (!strcmp(name, "e2i-function")) {
        function_node = TRUE;
        E2i();
    } else if (!strcmp(name, "gunze")) Gunze();
    else if (!strcmp(name, "nexio")) Nexio();
    else if (!strcmp(name, "nexio-power")) NexioPower();
    else if (!strcmp(name, "nexio-stuck")) NexioStuck();
    else if (!strcmp(name, "overflow")) Overflow();
    else if (!strcmp(name, "native")) Native();
    else if (!strcmp(name, "start-failure")) {
        fail_control = 0x0A;
        Refused("mtouch", TOUCH_DETAIL_PROGRAM, "i0A:0,0,16");
        puts("PASS a required start step that fails refuses the start");
    } else if (!strcmp(name, "function-whole")) {
        function_node = TRUE;
        Refused("mtouch", TOUCH_DETAIL_PROGRAM, "");
        puts("PASS a function node never sends the 3M device requests");
    } else if (!strcmp(name, "unread-ids")) {
        unread_ids = TRUE;
        Refused("mtouch", TOUCH_DETAIL_CONFIG, "");
        puts("PASS no device request on a node whose hardware ids cannot be read");
    } else if (!strcmp(name, "no-bulk")) {
        Refused("nexio", TOUCH_DETAIL_CONFIG, "");
        puts("PASS a bulk family without bulk pipes refused");
    } else CHECK(0 && "unknown case");
    return 0;
}
#endif
