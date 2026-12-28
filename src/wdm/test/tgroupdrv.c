/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Groups in RDCTOUCH.SYS (record 0030, section 7.2): up to three function nodes over the
 * lifecycle kernel stubs, whose per-device state is swapped when another node is selected.
 * tgroup.c has its own tests; these are of the driver's use of it.
 */
#ifdef GROUP_DRIVER_INCLUDE
static NTSTATUS GroupCallDriver(PDEVICE_OBJECT device, PIRP irp);
static NTSTATUS GroupProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                              ULONG len, PVOID data, PULONG used);
#undef IoCallDriver
#define IoCallDriver GroupCallDriver
#undef IoGetDeviceProperty
#define IoGetDeviceProperty GroupProperty
#include "../../core/touch/bind/tbind.h"
#include "../../core/touch/bind/tgroup.h"
static const struct tb_profile *GroupLookup(tw_u16 vid, tw_u16 pid, int mi, tw_u16 bcd, int cls);
static int GroupTestRelease(struct tg_member *list, struct tg_member *m);
#define tb_lookup GroupLookup
#define tg_release GroupTestRelease
#ifndef GROUP_DRIVER_SOURCE
#define GROUP_DRIVER_SOURCE "../rdctouch.c"
#endif
#include GROUP_DRIVER_SOURCE
#undef tb_lookup
#undef tg_release
#else
#define GROUP_DRIVER_INCLUDE
#define RDCTOUCH_SOURCE "tgroupdrv.c"
#define main lifecycle_main
#include "trdclife.c"
#undef main
#undef IoCallDriver
#undef IoGetDeviceProperty

/* Report 1 of both nodes: two switches, six bits of padding, X and Y of 16 bits. The pen's are
 * Tip Switch and In Range; the touch screen has Tip Switch twice, of which the first counts. */
#define AXES \
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02, 0x95, 0x06, 0x81, 0x03, \
    0x05, 0x01, 0x26, 0xFF, 0x3F, 0x75, 0x10, 0x95, 0x01, 0x09, 0x30, 0x81, 0x02, \
    0x09, 0x31, 0x81, 0x02
static const UCHAR pen_report[] = {
    0x05, 0x0D, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x42, 0x09, 0x32, AXES, 0xC0
};
static const UCHAR touch_report[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x42, 0x09, 0x00,
    AXES, 0xC0, 0xC0
};

static const UCHAR node_device[] = {
    18, 1, 0, 2, 0xEF, 2, 1, 8, 0x09, 0x12, 0x08, 0x00, 0x00, 0x01, 0, 0, 0, 1
};

static const struct tb_profile rows[] = {
    { 0x1209, 8, 0, 0, 0xFFFF, 1, 3, TB_TRANSPORT_HID, "hid", 0, "-", "tab1", "test-only pen row", 1 },
    { 0x1209, 8, 1, 0, 0xFFFF, 1, 3, TB_TRANSPORT_HID, "hid", 0, "-", "tab1", "test-only touch row", 1 },
    { 0x1209, 8, 2, 0, 0xFFFF, 1, 3, TB_TRANSPORT_HID, "hid", 0, "-", "tab1", "test-only touch row", 1 }
};

/* A node, and the harness's state of its worker, reader and timers while another is selected. */
static struct {
    DEVX x;
    DEVICE_OBJECT fdo;
    HID_DEVICE_EXTENSION hid;
    const WCHAR *instance;
    UCHAR config[34];
    PVOID worker, context;
    BOOLEAN terminated;
    LONG refs;
#ifndef RDCTOUCH_NT_CONTROL
    PKEVENT end_event, last_signal;
#endif
    PIRP interrupt;
    PKDPC queued, timed, gesture_timed;
} dev[3];
static unsigned current;
static BOOLEAN tagged = TRUE;
static unsigned id_queries, released;
static BOOLEAN unread;                  /* the class does not read the node that releases */

static void Select(unsigned n)
{
#define SWAP(field, global) (dev[current].field = (global), (global) = dev[n].field)
    if (n == current) return;
    SWAP(worker, worker_fiber);
    SWAP(context, thread_context);
    SWAP(terminated, terminated);
    SWAP(refs, refs);
#ifndef RDCTOUCH_NT_CONTROL
    SWAP(end_event, worker_end_event);
    SWAP(last_signal, worker_last_signal);
#endif
    SWAP(interrupt, interrupt_irp);
    SWAP(queued, queued);
    SWAP(timed, timed);
    SWAP(gesture_timed, gesture_timed);
#undef SWAP
    current = n;
    extension_pages = &dev[n].x;
}

static const struct tb_profile *GroupLookup(tw_u16 vid, tw_u16 pid, int mi, tw_u16 bcd, int cls)
{
    CHECK(vid == 0x1209 && pid == 8 && bcd == 0x0100 && mi == (int)current && cls == 3);
    return tagged ? &rows[current] : tb_lookup(vid, pid, mi, bcd, cls);
}

/* The class has the button's release before the pointer is given up. */
static int GroupTestRelease(struct tg_member *list, struct tg_member *m)
{
    DEVX *x = CONTAINING_RECORD(m, DEVX, Group);
    CHECK(g_GroupLock && x->Lock);
    if (m->owns) {
        CHECK(x->Qh == x->Qt && !x->ReportPending && !x->Eng.buttons && (unread || !x->Releases) &&
              "a release of the pointer before the class has the last output");
        released++;
    }
    return tg_release(list, m);
}

static NTSTATUS GroupProperty(PDEVICE_OBJECT device, DEVICE_REGISTRY_PROPERTY prop,
                              ULONG len, PVOID data, PULONG used)
{
    WCHAR ids[] = L"USB\\VID_1209&PID_0008&REV_0100&MI_00\0USB\\VID_1209&PID_0008&MI_00\0";
    CHECK(device && prop == DevicePropertyHardwareID && len >= sizeof(ids));
    ids[36] = ids[sizeof(ids) / sizeof(ids[0]) - 3] = (WCHAR)(L'0' + current);
    memcpy(data, ids, sizeof(ids));
    *used = sizeof(ids);
    return STATUS_SUCCESS;
}

static void GroupDescriptor(PURB urb)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *req = &urb->UrbControlDescriptorRequest;
    const UCHAR *data;
    ULONG bytes;

    if (req->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE) {
        data = node_device;
        bytes = sizeof(node_device);
    } else if (req->DescriptorType == USB_CONFIGURATION_DESCRIPTOR_TYPE) {
        data = dev[current].config;
        bytes = sizeof(dev[current].config);
    } else {
        CHECK(req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE && req->LanguageId == current);
        data = current ? touch_report : pen_report;
        bytes = current ? sizeof(touch_report) : sizeof(pen_report);
    }
    if (bytes > req->TransferBufferLength) bytes = req->TransferBufferLength;
    memcpy(req->TransferBuffer, data, bytes);
    req->TransferBufferLength = bytes;
}

static void GroupSelect(PURB urb)
{
    PUSBD_INTERFACE_INFORMATION info = &urb->UrbSelectConfiguration.Interface;
    PUSBD_PIPE_INFORMATION pipe = &info->Pipes[0];
    CHECK(urb->UrbSelectConfiguration.ConfigurationDescriptor && info->InterfaceNumber == current);
    pipe->EndpointAddress = 0x81;
    pipe->MaximumPacketSize = 8;
    pipe->Interval = 10;
    pipe->PipeType = UsbdPipeTypeInterrupt;
    pipe->PipeHandle = &interrupt_irp;
    urb->UrbSelectConfiguration.ConfigurationHandle = &selects;
    info->InterfaceHandle = &released;
}

static NTSTATUS GroupCallDriver(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    PURB urb;

    if (sp->MajorFunction == IRP_MJ_PNP && sp->MinorFunction == IRP_MN_QUERY_ID) {
        const WCHAR *id = dev[current].instance;
        CHECK(level == PASSIVE_LEVEL && irp->IoStatus.Status == STATUS_NOT_SUPPORTED);
        CHECK(sp->Parameters.QueryId.IdType == BusQueryInstanceID);
        id_queries++;
        if (id) {
            SIZE_T bytes = (wcslen(id) + 1) * sizeof(WCHAR);
            PVOID copy = Pool(NonPagedPool, bytes);
            memcpy(copy, id, bytes);
            irp->IoStatus.Information = (ULONG_PTR)copy;
        }
        CompleteLower(device, irp, id ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED);
        return id ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
    }
    if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) return CallDriver(device, irp);
    urb = sp->Parameters.Others.Argument1;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_CLASS_INTERFACE:
        CHECK(urb->UrbControlVendorClassRequest.Request == 0x0A);
        break;
    case URB_FUNCTION_SELECT_CONFIGURATION:
        GroupSelect(urb);
        break;
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
        CHECK(level == DISPATCH_LEVEL && !interrupt_irp);
        interrupt_irp = irp;
        return STATUS_PENDING;
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE:
        GroupDescriptor(urb);
        break;
    default:
        CHECK(0 && "a request these nodes do not send");
    }
    urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    CompleteLower(device, irp, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static BOOLEAN Logged(const char *text)
{
    ULONG at, n = (ULONG)strlen(text);
    for (at = 0; at + n <= sizeof(g_Ring); at++)
        if (!memcmp(g_Ring + at, text, n)) return TRUE;
    return FALSE;
}

static void Add(unsigned n, const WCHAR *instance)
{
    static const UCHAR config[] = {
        9, 2, 34, 0, 1, 1, 0, 0xA0, 18,
        9, 4, 0, 0, 1, 3, 0, 0, 0,
        9, 0x21, 0x11, 1, 0, 1, 0x22, 0, 0,
        7, 5, 0x81, 3, 8, 0, 10
    };
    Select(n);
    memcpy(dev[n].config, config, sizeof(config));
    dev[n].config[11] = (UCHAR)n;
    dev[n].config[25] = n ? sizeof(touch_report) : sizeof(pen_report);
    dev[n].instance = instance;
    AddTestDevice(&dev[n].fdo, &dev[n].hid, &dev[n].x);
}

static void Send(unsigned n, UCHAR minor)
{
    Select(n);
    PnpDevice(&dev[n].fdo, minor);
}

static void Begin(unsigned n, const WCHAR *instance)
{
    Add(n, instance);
    Send(n, IRP_MN_START_DEVICE);
    CHECK(dev[n].x.Mi == (int)n && dev[n].x.Started);
}

/* One report. Whether its frame reached the node's engine; a frame that did not left no output. */
static BOOLEAN Taken(unsigned n, const UCHAR *report, ULONG bytes)
{
    ULONG frames, head;
    Select(n);
    frames = dev[n].x.Eng.st.frames;
    head = dev[n].x.Qh;
    Input(&dev[n].x, report, bytes);
    if (dev[n].x.Eng.st.frames != frames) return TRUE;
    CHECK(dev[n].x.Qh == head);
    return FALSE;
}

/* The class reads what the node has. */
static void Deliver(unsigned n)
{
    DEVX *x = &dev[n].x;
    Select(n);
    while (x->Qh != x->Qt || x->ReportPending || x->Releases) {
        TEST_IRP read;
        UCHAR report[16];
        PIRP irp = InitIrp(&read, TRUE);
        PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
        sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_HID_READ_REPORT;
        sp->Parameters.DeviceIoControl.OutputBufferLength = sizeof(report);
        irp->UserBuffer = report;
        CHECK(DispatchIoctl(&dev[n].fdo, irp) == STATUS_PENDING);
        CHECK(irp->IoStatus.Status == STATUS_SUCCESS);
    }
}

/* Run the node's timer, with the class reading, until the pointer is given up. */
static BOOLEAN Settled(unsigned n)
{
    unsigned i;
    Select(n);
    if (queued) RunDpc();
    for (i = 0; i < 100; i++) {
        Deliver(n);
        if (!dev[n].x.Group.owns) return TRUE;
        if (!gesture_timed) return FALSE;
        RunDpc();
    }
    return FALSE;
}

/* The same with a class that does not read. */
static BOOLEAN Abandoned(unsigned n)
{
    ULONG from = ticks;
    BOOLEAN given;
    unread = TRUE;
    Select(n);
    if (queued) RunDpc();
    while (dev[n].x.Group.owns && gesture_timed && ticks - from < 200) RunDpc();
    unread = FALSE;
    given = !dev[n].x.Group.owns && ticks - from >= 95 && ticks - from <= 105;
    return given;
}

static const UCHAR hover[] = {1, 2, 0, 0x10, 0, 0x10}, tip[] = {1, 3, 0, 0x10, 0, 0x10};
static const UCHAR away[] = {1, 0, 0, 0x10, 0, 0x10};
static const UCHAR down[] = {1, 1, 0, 0x20, 0, 0x20}, lift[] = {1, 0, 0, 0x20, 0, 0x20};

#define PARENT_A L"6&1A2B3C4D&0&"
#define PARENT_B L"6&1A2B3C4E&0&"

static void Pair(void)
{
    unsigned i;
    KIRQL irql;

    Begin(0, PARENT_A L"0000");
    CHECK(id_queries == 1 && dev[0].x.Group.joined && !dev[0].x.Group.partner);
    CHECK(!Logged("group"));
    Begin(1, PARENT_A L"0001");
    CHECK(dev[0].x.Group.partner == &dev[1].x.Group && dev[1].x.Group.partner == &dev[0].x.Group);
    CHECK(Logged("pen and touch group formed"));
    puts("PASS a pen and a touch node of one parent form a group");

    CHECK(Taken(0, hover, sizeof(hover)) && dev[0].x.Group.owns);
    CHECK(Taken(1, down, sizeof(down)) == FALSE);
    CHECK(Taken(1, lift, sizeof(lift)) == FALSE);
    CHECK(Taken(0, tip, sizeof(tip)) && dev[0].x.Eng.buttons);
    CHECK(Taken(1, down, sizeof(down)) == FALSE);
    CHECK(Taken(0, away, sizeof(away)));
    /* The class has not read the pen's release yet. */
    CHECK(released == 0 && !Taken(1, down, sizeof(down)));
    Deliver(0);
    CHECK(released == 1);
    CHECK(Taken(1, down, sizeof(down)) && dev[1].x.Group.owns);
    puts("PASS the pen first: touch waits for the pen's release");

    CHECK(!Taken(0, tip, sizeof(tip)));
    ticks += 1000;
    CHECK(!Taken(0, tip, sizeof(tip)));
    /* The tap's click is still down after the lift. */
    CHECK(Taken(1, lift, sizeof(lift)) && dev[1].x.Eng.buttons && dev[1].x.Group.owns);
    CHECK(!Taken(0, tip, sizeof(tip)) && released == 1);
    CHECK(Settled(1));
    CHECK(released == 2 && Taken(0, tip, sizeof(tip)));
    puts("PASS touch first: a still contact keeps the pointer to the end of its click");

    /* The pen repeats its report and then goes silent. */
    for (i = 0; i < 3; i++) CHECK(Taken(0, tip, sizeof(tip)));
    CHECK(dev[0].x.PenOwnerRepeats && gesture_timed);
    Deliver(0);
    CHECK(!Taken(1, down, sizeof(down)));
    Select(0);
    ticks += 25;
    if (queued) RunDpc();
    while (gesture_timed && dev[0].x.PenOwnerRepeats) RunDpc();
    CHECK(Settled(0) && !dev[0].x.PenOwnerRepeats);
    CHECK(Taken(1, down, sizeof(down)) && Taken(1, lift, sizeof(lift)) && Settled(1));
    puts("PASS the pen's expiry gives the pointer up");

    CHECK(Taken(0, tip, sizeof(tip)) && dev[0].x.Group.owns);
    Select(0);
    KeAcquireSpinLock(&dev[0].x.Lock, &irql);
    ResetReports(&dev[0].x, FALSE);
    KeReleaseSpinLock(&dev[0].x.Lock, irql);
    CHECK(dev[0].x.Group.joined && Settled(0));
    CHECK(Taken(1, down, sizeof(down)) && dev[1].x.Group.owns);
    Select(1);
    KeAcquireSpinLock(&dev[1].x.Lock, &irql);
    ResetCaptureCollection(&dev[1].x, 0);
    KeReleaseSpinLock(&dev[1].x.Lock, irql);
    CHECK(dev[1].x.Group.joined && Settled(1));
    dev[1].x.Enabled = FALSE;
    CHECK(Taken(1, down, sizeof(down)));
    CHECK(!dev[1].x.Enabled && !dev[1].x.Group.owns);
    CHECK(Taken(0, tip, sizeof(tip)) && Taken(0, away, sizeof(away)) && Settled(0));
    CHECK(Taken(1, lift, sizeof(lift)));
    Select(1);
    while (gesture_timed) RunDpc();
    dev[1].x.Enabled = TRUE;
    puts("PASS a reset and a calibration give the pointer up, and a disabled node never takes it");

    /* The class stops reading the pen with its button down: its release is still owed. */
    CHECK(Taken(0, tip, sizeof(tip)));
    Deliver(0);
    CHECK(Taken(0, away, sizeof(away)) && !Taken(1, down, sizeof(down)));
    CHECK(Abandoned(0));
    CHECK(dev[0].x.Releases == RELEASE_ABS && Taken(1, down, sizeof(down)));
    CHECK(Taken(1, lift, sizeof(lift)) && Settled(1));
    Deliver(0);
    puts("PASS a class that does not read one node does not stop the other");

    CHECK(Taken(1, down, sizeof(down)) && !Taken(0, tip, sizeof(tip)));
    Send(1, IRP_MN_STOP_DEVICE);
    CHECK(!dev[0].x.Group.partner && !g_GroupMembers->next);
    CHECK(Taken(0, tip, sizeof(tip)));
    Send(1, IRP_MN_START_DEVICE);
    CHECK(dev[0].x.Group.partner == &dev[1].x.Group && !Taken(1, down, sizeof(down)));
    Send(0, IRP_MN_SURPRISE_REMOVAL);
    CHECK(!dev[1].x.Group.partner && Taken(1, down, sizeof(down)));
    Send(0, IRP_MN_REMOVE_DEVICE);
    Send(1, IRP_MN_REMOVE_DEVICE);
    CHECK(!g_GroupMembers && !allocs);
    puts("PASS a node that stops or is removed leaves the other working alone");
}

static NTSTATUS SetPower(unsigned n, DEVICE_POWER_STATE state)
{
    static TEST_IRP packet;
    PIRP irp = InitIrp(&packet, TRUE);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    Select(n);
    sp->MajorFunction = IRP_MJ_POWER;
    sp->MinorFunction = IRP_MN_SET_POWER;
    sp->Parameters.Power.Type = DevicePowerState;
    sp->Parameters.Power.State.DeviceState = state;
    return DispatchPower(&dev[n].fdo, irp);
}

static void Suspend(void)
{
    Begin(0, PARENT_A L"0000");
    Begin(1, PARENT_A L"0001");
    CHECK(Taken(0, tip, sizeof(tip)) && !Taken(1, down, sizeof(down)));
    Select(0);
    if (!interrupt_irp) RunDpc();
    CHECK(SetPower(0, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(!dev[0].x.InD0);
    CHECK(!dev[1].x.Group.partner);
    CHECK(Taken(1, down, sizeof(down)));
    CHECK(SetPower(0, PowerDeviceD0) == STATUS_SUCCESS);
    CHECK(dev[0].x.Group.partner == &dev[1].x.Group);
    SwitchToFiber(worker_fiber);
    CHECK(!Taken(0, tip, sizeof(tip)));
    CHECK(Taken(1, lift, sizeof(lift)) && Settled(1) && Taken(0, tip, sizeof(tip)));
    Send(0, IRP_MN_REMOVE_DEVICE);
    Send(1, IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    puts("PASS a suspended node leaves the group and comes back at D0");
}

/* A third node leaves while the pen and the touch screen, alone until then, are both in use. */
static void TwoOwners(void)
{
    Begin(0, PARENT_A L"0000");
    Begin(1, PARENT_A L"0001");
    Begin(2, PARENT_A L"0002");
    CHECK(Taken(0, tip, sizeof(tip)) && Taken(1, down, sizeof(down)));
    Send(2, IRP_MN_REMOVE_DEVICE);
    CHECK(dev[0].x.Group.owns && dev[1].x.Group.owns);
    CHECK(!dev[0].x.Group.partner && !dev[1].x.Group.partner);
    CHECK(Taken(0, away, sizeof(away)) && Settled(0));
    CHECK(dev[0].x.Group.partner == &dev[1].x.Group && !Taken(0, tip, sizeof(tip)));
    CHECK(Taken(1, lift, sizeof(lift)) && Settled(1) && Taken(0, tip, sizeof(tip)));
    Send(0, IRP_MN_REMOVE_DEVICE);
    Send(1, IRP_MN_REMOVE_DEVICE);
    CHECK(!g_GroupMembers && !allocs);
    puts("PASS two nodes in use become a group when the first of them is done");
}

/* Nodes that run alone, both with a gesture at once, as release 1 does. */
static void Alone(unsigned nodes, const char *name, const char *reason)
{
    unsigned i;
    CHECK(reason ? Logged(reason) : !Logged("group"));
    for (i = 0; i < nodes; i++) CHECK(!dev[i].x.Group.partner);
    if (!dev[0].x.Native) {
        CHECK(Taken(0, tip, sizeof(tip)));
        for (i = 1; i < nodes; i++)
            CHECK(Taken(i, down, sizeof(down)) && Taken(i, lift, sizeof(lift)) &&
                  Taken(i, lift, sizeof(lift)));
        CHECK(Taken(0, away, sizeof(away)));
    }
    for (i = 0; i < nodes; i++) Send(i, IRP_MN_REMOVE_DEVICE);
    CHECK(!g_GroupMembers && !allocs);
    printf("PASS %s: each node runs alone\n", name);
}

int __cdecl main(int argc, char **argv)
{
    const char *name = argc == 2 ? argv[1] : "";

    setvbuf(stdout, NULL, _IONBF, 0);
    extension_pages = &dev[0].x;
    main_fiber = ConvertThreadToFiber(NULL);
    CHECK(main_fiber != NULL);
    lower.StackSize = 2;
    native_mode = !strcmp(name, "native");
    tagged = strcmp(name, "no-tag") != 0;
    InitDriver();
    if (!strcmp(name, "pair")) Pair();
    else if (!strcmp(name, "power")) Suspend();
    else if (!strcmp(name, "two-owners")) TwoOwners();
    else if (!strcmp(name, "no-parent")) {
        Begin(0, L"0000");
        Begin(1, NULL);
        CHECK(id_queries == 2 && !dev[0].x.Group.tag && !dev[1].x.Group.tag);
        Alone(2, "instance ids that name no parent", "group not formed: the common parent is not shown");
    } else if (!strcmp(name, "two-parents")) {
        Begin(0, PARENT_A L"0000");
        Begin(1, PARENT_B L"0001");
        Alone(2, "two parents", NULL);
    } else if (!strcmp(name, "three")) {
        Begin(0, PARENT_A L"0000");
        Begin(1, PARENT_A L"0001");
        CHECK(dev[0].x.Group.partner != NULL);
        Begin(2, PARENT_A L"0002");
        Alone(3, "two touch nodes", "group not formed: more than one partner");
    } else if (!strcmp(name, "no-tag")) {
        Begin(0, PARENT_A L"0000");
        Begin(1, PARENT_A L"0001");
        CHECK(!id_queries);
        Alone(2, "no pen-touch tag", NULL);
    } else {
        CHECK(native_mode);
        Begin(0, PARENT_A L"0000");
        Begin(1, PARENT_A L"0001");
        CHECK(!id_queries);
        Alone(2, "native reports", "group not formed: native reports");
    }
    return 0;
}
#endif
