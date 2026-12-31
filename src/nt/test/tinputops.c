/*
 * Drive the real keyboard and pointer IOCTLs with optional input operations.
 * Build once for the legacy ports and once for the WDM button-count path.
 */
#include <stdio.h>
#include <string.h>
#include "../ntdrv.h"
#include "../platimg.h"

#undef IoCompleteRequest
#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#define IoCompleteRequest TestCompleteRequest
#define KeAcquireSpinLock TestAcquireSpinLock
#define KeReleaseSpinLock TestReleaseSpinLock

#undef IoAcquireCancelSpinLock
#undef IoReleaseCancelSpinLock
#define IoAcquireCancelSpinLock TestAcquireCancel
#define IoReleaseCancelSpinLock TestReleaseCancel
static int CancelHeld;

static VOID NTAPI TestAcquireCancel(PKIRQL old) { *old = 0; CancelHeld++; }
static VOID NTAPI TestReleaseCancel(KIRQL old) { (void)old; CancelHeld--; }
static VOID NTAPI TestCompleteRequest(PIRP irp, CCHAR boost)
{
    (void)irp;
    (void)boost;
    if (CancelHeld) puts("FAIL channel completes with cancel lock held");
}
#ifdef USB_WDM
#undef SharedUserData
static ULONG SharedData[256];
#define SharedUserData SharedData
#define IoGetRequestorSessionId TestRequestSession
static ULONG RequestSession;
NTSTATUS NTAPI TestRequestSession(PIRP irp, PULONG session)
{ (void)irp; *session = RequestSession; return STATUS_SUCCESS; }
#endif
static PKSPIN_LOCK HeldLock;
static KIRQL TestIrql;
static unsigned LockErrors;
static VOID NTAPI TestAcquireSpinLock(PKSPIN_LOCK lock, PKIRQL old)
{
    if (HeldLock != NULL) LockErrors++;
    HeldLock = lock;
    *old = TestIrql;
    TestIrql = DISPATCH_LEVEL;
}
static VOID NTAPI TestReleaseSpinLock(PKSPIN_LOCK lock, KIRQL old)
{
    if (HeldLock != lock || TestIrql != DISPATCH_LEVEL) LockErrors++;
    TestIrql = old;
    HeldLock = NULL;
}

/* Stubs for the other entry points in the input translation unit. */
#undef KeRaiseIrql
#undef KeLowerIrql
#undef ObDereferenceObject
#undef InterlockedIncrement
#undef InterlockedDecrement
#undef InterlockedExchange
#define KeRaiseIrql TestRaiseIrql
#define KeLowerIrql TestLowerIrql
#define ObDereferenceObject TestDereference
#define InterlockedIncrement TestIncrement
#define InterlockedDecrement TestDecrement
#define InterlockedExchange TestExchange
#define RtlInitUnicodeString TestInitUnicodeString
#define RtlCreateRegistryKey TestCreateRegistryKey
#define RtlWriteRegistryValue TestWriteRegistryValue

static VOID NTAPI TestRaiseIrql(KIRQL irql, PKIRQL old)
{ *old = TestIrql; TestIrql = irql; }
static VOID NTAPI TestLowerIrql(KIRQL irql)
{ TestIrql = irql; }
static LONG NTAPI TestDereference(PVOID object)
{ (void)object; return 0; }
static LONG NTAPI TestIncrement(volatile LONG *value)
{ return ++*value; }
static LONG NTAPI TestDecrement(volatile LONG *value)
{ return --*value; }
static LONG NTAPI TestExchange(volatile LONG *value, LONG replacement)
{
    LONG old = *value;
    *value = replacement;
    return old;
}
static VOID NTAPI TestInitUnicodeString(PUNICODE_STRING dst, PCWSTR name)
{ dst->Buffer = (PWSTR)name; }

#ifndef USB_WDM
/* Class settings the driver touches, keyboard and pointer. */
static unsigned ClassKeys[2], ClassWrites[2];
static unsigned ClassIndex(PCWSTR path)
{ return path[0] == L'K' ? 0 : 1; }
static NTSTATUS NTAPI TestCreateRegistryKey(ULONG relative, PWSTR path)
{ (void)relative; ClassKeys[ClassIndex(path)]++; return STATUS_NOT_IMPLEMENTED; }
static NTSTATUS NTAPI TestWriteRegistryValue(ULONG relative, PWSTR path, PWSTR name,
                                            ULONG type, PVOID data, ULONG length)
{
    (void)relative; (void)name; (void)type; (void)data; (void)length;
    ClassWrites[ClassIndex(path)]++;
    return STATUS_NOT_IMPLEMENTED;
}
#endif

#ifdef USB_WDM
#undef ObReferenceObject
#define ObReferenceObject TestReference
static PKSPIN_LOCK ReferenceLock;
static VOID TestReference(PVOID object) { (void)object; ReferenceLock = HeldLock; }
#endif

#ifdef RDC_WDM_PINCH
#include "../wdm/wdm.h"
#endif

#ifdef USB_WDM
#define MmGetSystemRoutineAddress TestSessionRoutine
static PVOID NTAPI TestSessionRoutine(PUNICODE_STRING Name);
#else
#define ZwOpenKey TestProductOpen
#define ZwQueryValueKey TestProductQuery
#define ZwClose TestProductClose
static NTSTATUS ProductOpenStatus, ProductQueryStatus;
static const WCHAR *ProductSuite;
static ULONG ProductSuiteBytes, ProductSuiteType = REG_MULTI_SZ;
static unsigned ProductReads;

static NTSTATUS NTAPI TestProductOpen(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    if (Access != KEY_QUERY_VALUE || wcscmp(Attributes->ObjectName->Buffer,
        L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ProductOptions"))
        return STATUS_INVALID_PARAMETER;
    *Key = (HANDLE)1;
    return ProductOpenStatus;
}

static NTSTATUS NTAPI TestProductQuery(HANDLE Key, PUNICODE_STRING Name,
                                     KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer,
                                     ULONG Capacity, PULONG Bytes)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = Buffer;

    ++ProductReads;
    if (Key != (HANDLE)1 || wcscmp(Name->Buffer, L"ProductSuite") || Class != KeyValuePartialInformation)
        return STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(ProductQueryStatus)) return ProductQueryStatus;
    *Bytes = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + ProductSuiteBytes;
    if (*Bytes > Capacity) return STATUS_BUFFER_TOO_SMALL;
    value->Type = ProductSuiteType;
    value->DataLength = ProductSuiteBytes;
    memcpy(value->Data, ProductSuite, ProductSuiteBytes);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI TestProductClose(HANDLE Key)
{ return Key == (HANDLE)1 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER; }

#endif
#include "ntinput.c"

#ifdef USB_WDM
static RDC_SESSION_CALLBACK TestSessionCallback;
static unsigned SessionLookups, SessionUnregisters;
static ULONG NotifiedSession;
static BOOLEAN MissingSessionExport, FailSessionRegistration;
static BOOLEAN LocalSession;

static NTSTATUS NTAPI TestRegisterSession(ULONG Class, RDC_SESSION_CALLBACK Callback,
                                          PVOID Request, ULONG Size, PVOID Registration)
{
    const RDC_SESSION_NOTIFICATION *n = Request;
    if (Class || Size != sizeof(*n) || n->Size != Size || n->Flags ||
        n->IoObject != (PVOID)1 || n->EventMask != 0x0c || n->Context)
        return STATUS_INVALID_PARAMETER;
    if (FailSessionRegistration) return STATUS_UNSUCCESSFUL;
    TestSessionCallback = Callback;
    *(PVOID *)Registration = (PVOID)2;
    return STATUS_SUCCESS;
}

static VOID NTAPI TestUnregisterSession(PVOID Registration)
{
    if (Registration == (PVOID)2) ++SessionUnregisters;
    TestSessionCallback = NULL;
}

static NTSTATUS NTAPI TestQuerySession(ULONG Class, PVOID Session, PVOID Buffer, ULONG Size)
{
    RDC_SESSION_INFORMATION *info = Buffer;
    if (Class || Session != (PVOID)3 || Size != sizeof(*info)) return STATUS_INVALID_PARAMETER;
    info->SessionId = NotifiedSession;
    info->LocalSession = LocalSession;
    return STATUS_SUCCESS;
}

static PVOID NTAPI TestSessionRoutine(PUNICODE_STRING Name)
{
    ++SessionLookups;
    if (!wcscmp(Name->Buffer, L"IoRegisterContainerNotification")) return (PVOID)TestRegisterSession;
    if (!wcscmp(Name->Buffer, L"IoUnregisterContainerNotification")) return (PVOID)TestUnregisterSession;
    if (!wcscmp(Name->Buffer, L"IoGetContainerInformation")) return MissingSessionExport ? NULL : (PVOID)TestQuerySession;
    return NULL;
}
#endif

PDRIVER_OBJECT NtRefDriver(const WCHAR *Name, BOOLEAN *Absent)
{ (void)Name; (void)Absent; return NULL; }

static unsigned LogCalls;

void UsbLog(ULONG level, const char *format, ...)
{
    (void)level;
    (void)format;
    LogCalls++;
}

static ULONG InvertWheel;

static ULONG DisableKeyboard;

static ULONG SwapButtons;
ULONG OsGetConfig(const char *name, ULONG fallback)
{
    if (strcmp(name, "DisableKeyboard") == 0)
        return DisableKeyboard;
    if (strcmp(name, "MouseSwapButtons") == 0)
        return SwapButtons;
    return strcmp(name, "MouseInvertWheel") == 0 ? InvertWheel : fallback;
}
static ULONG NowMs, WheelMode;
static BOOLEAN ClockBeforeFetch;
volatile ULONG RdcSetSerial;
ULONG RdcGetConfig(const char *name, ULONG fallback)
{ return strcmp(name, "WheelMode") == 0 ? WheelMode : OsGetConfig(name, fallback); }
ULONG OsTimeMs(void)
{ return ClockBeforeFetch && !CancelHeld ? NowMs - 1 : NowMs; }
static unsigned Wakes;
void OsWakeWorker(void)
{ Wakes++; }
VOID KeInitializeSpinLock(PKSPIN_LOCK lock)
{ *lock = 0; }
KIRQL KeGetCurrentIrql(void)
{ return TestIrql; }
BOOLEAN MmIsAddressValid(PVOID address)
{ (void)address; return FALSE; }
NTSTATUS IoGetDeviceObjectPointer(PUNICODE_STRING name, ACCESS_MASK access,
                                 PFILE_OBJECT *file, PDEVICE_OBJECT *dev)
{ (void)name; (void)access; (void)file; (void)dev; return STATUS_NOT_IMPLEMENTED; }

#ifndef USB_WDM
UNICODE_STRING NtRegistryPath;
BOOLEAN NtQueryDword(const WCHAR *path, const WCHAR *name, ULONG *out)
{ (void)path; (void)name; (void)out; return FALSE; }
NTSTATUS IoCreateDevice(PDRIVER_OBJECT drv, ULONG size, PUNICODE_STRING name,
                        DEVICE_TYPE type, ULONG flags, BOOLEAN exclusive, PDEVICE_OBJECT *device)
{
    (void)drv; (void)size; (void)name; (void)type; (void)flags; (void)exclusive; (void)device;
    return STATUS_NOT_IMPLEMENTED;
}
VOID IoDeleteDevice(PDEVICE_OBJECT device)
{ (void)device; }

void UsbMemSet(void *dst, int val, ULONG size)
{ memset(dst, val, size); }
void UsbMemCpy(void *dst, const void *src, ULONG size)
{ memcpy(dst, src, size); }
#endif

static ULONG Version = 4, MinorVersion;

static BOOLEAN NTAPI ReadVersion(PULONG major, PULONG minor, PULONG build, PUNICODE_STRING csd)
{
    (void)build;
    if (csd != NULL) {
        csd->Buffer = L"Service Pack 3";
        csd->Length = sizeof(L"Service Pack 3") - sizeof(WCHAR);
    }
    *major = Version;
    *minor = MinorVersion;
    return FALSE;                        /* free build */
}

PVOID NtKernelExport(const char *name)
{ return Version != 0 && strcmp(name, "PsGetVersion") == 0 ? (PVOID)ReadVersion : NULL; }

static int Checks, Failures;
static ULONG Led, Delay, Rate;
static unsigned Trace;
static BOOLEAN HidWheel;
static ULONG Ps2Buttons;

static void Check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s\n", what);
        Failures++;
    }
}

static void SetHidLeds(ULONG led)
{ Led = led; Trace = Trace * 10 + 1; }
static void SetPs2Leds(ULONG led)
{ Led = led; Trace = Trace * 10 + 2; }
static void SetHidRate(ULONG delay, ULONG rate)
{ Delay = delay; Rate = rate; Trace = Trace * 10 + 3; }
static void SetPs2Rate(ULONG delay, ULONG rate)
{ Delay = delay; Rate = rate; Trace = Trace * 10 + 4; }
static BOOLEAN GetHidWheel(void)
{ Trace = Trace * 10 + 5; return HidWheel; }
static BOOLEAN GetPs2Wheel(void)
{ Trace = Trace * 10 + 6; return TRUE; }
static ULONG GetPs2Buttons(void)
{ Trace = Trace * 10 + 7; return Ps2Buttons; }
static ULONG GetHidButtons(void)
{ Trace = Trace * 10 + 8; return 5; }

static const NT_INPUT_OPS Both = {
    SetPs2Leds, SetPs2Rate, GetPs2Wheel, GetPs2Buttons,
    SetHidLeds, SetHidRate, GetHidWheel, GetHidButtons
};

static const NT_INPUT_OPS HidOnly = {
    NULL, NULL, NULL, NULL, SetHidLeds, SetHidRate, GetHidWheel, GetHidButtons
};

static NTSTATUS Ioctl(ULONG kind, ULONG code, PVOID buffer, ULONG size)
{
    DEVICE_OBJECT dev;
    NT_EXT ext;
    IRP irp;
    IO_STACK_LOCATION stack;

    memset(&irp, 0, sizeof(irp));
    memset(&stack, 0, sizeof(stack));
    memset(&ext, 0, sizeof(ext));
    ext.Kind = kind;
    dev.DeviceExtension = &ext;
    irp.Tail.Overlay.CurrentStackLocation = &stack;
    irp.AssociatedIrp.SystemBuffer = buffer;
    stack.MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    stack.Parameters.DeviceIoControl.IoControlCode = code;
    stack.Parameters.DeviceIoControl.InputBufferLength = size;
    stack.Parameters.DeviceIoControl.OutputBufferLength = size;
    return NtInputIoctl(&dev, &irp);
}

static VOID NTAPI PortClass(PVOID Class, PVOID Start, PVOID End, PVOID Consumed)
{
    (void)Class; (void)Start; (void)End; (void)Consumed;
}

static void InternalIoctls(ULONG Kind, PORT_STATE *Port, const ULONG *Codes)
{
    static const struct {
        UCHAR Major;
        KPROCESSOR_MODE Mode;
        NTSTATUS Status;
    } refused[] = {
        { IRP_MJ_DEVICE_CONTROL, UserMode, STATUS_ACCESS_DENIED },
        { IRP_MJ_DEVICE_CONTROL, KernelMode, STATUS_INVALID_DEVICE_REQUEST },
        { IRP_MJ_INTERNAL_DEVICE_CONTROL, UserMode, STATUS_ACCESS_DENIED },
    };
    DEVICE_OBJECT dev = { 0 }, cls = { 0 };
#ifdef RDC_WDM_PINCH
    struct { WDM_EXT Ext; NT_PORT_STATE Port; RDC_PINCH_PORT Pinch; } child = { 0 };
    NT_EXT *ext = &child.Ext.Nt;
#else
    NT_EXT extension = { 0 };
    NT_EXT *ext = &extension;
#ifdef USB_WDM
    NT_PORT_STATE state = { 0 };
#endif
#endif
    IRP irp = { 0 };
    IO_STACK_LOCATION stack = { 0 };
    CONNECT_DATA data = { &cls, (PVOID)PortClass };
    unsigned i;

    ext->Kind = Kind;
    dev.DeviceExtension = ext;
#ifdef USB_WDM
    /* Model the child so dispatch has to resolve its state from the device. */
#ifdef RDC_WDM_PINCH
    Port = &child.Port;
#else
    Port = &state;
#endif
    NtInputInitPort(&dev, Port);
#endif
    stack.DeviceObject = &dev;
    irp.Tail.Overlay.CurrentStackLocation = &stack;
    for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
        stack.MajorFunction = refused[i].Major;
        irp.RequestorMode = refused[i].Mode;
        stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(data);
        stack.Parameters.DeviceIoControl.Type3InputBuffer = &data;
        stack.Parameters.DeviceIoControl.IoControlCode = Codes[0];
        Check(NtInputIoctl(&dev, &irp) == refused[i].Status &&
              Port->Service == NULL && Port->ClassDevice == NULL &&
              Port->Owner == NULL && Port->Enabled == 0,
              "port IOCTL refuses CONNECT and leaves the port idle");
        stack.Parameters.DeviceIoControl.InputBufferLength = 0;
        stack.Parameters.DeviceIoControl.Type3InputBuffer = NULL;
        stack.Parameters.DeviceIoControl.IoControlCode = Codes[1];
        Check(NtInputIoctl(&dev, &irp) == refused[i].Status &&
              Port->Service == NULL && Port->ClassDevice == NULL &&
              Port->Owner == NULL && Port->Enabled == 0,
              "port IOCTL refuses ENABLE and leaves the port idle");
    }

    irp.RequestorMode = KernelMode;
    stack.MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(data);
    stack.Parameters.DeviceIoControl.Type3InputBuffer = &data;
    stack.Parameters.DeviceIoControl.IoControlCode = Codes[0];
    Check(NtInputIoctl(&dev, &irp) == STATUS_SUCCESS &&
          Port->Service == PortClass && Port->ClassDevice == &cls && Port->Enabled == 0,
          "port IOCTL accepts kernel CONNECT on the internal major");
#ifdef USB_WDM
    Check(Port->Owner == &dev && Kbd.Service == NULL && Mou.Service == NULL,
          "port IOCTL keeps kernel CONNECT on the WDM child");
#endif
    stack.Parameters.DeviceIoControl.InputBufferLength = 0;
    stack.Parameters.DeviceIoControl.Type3InputBuffer = NULL;
    stack.Parameters.DeviceIoControl.IoControlCode = Codes[1];
    Check(NtInputIoctl(&dev, &irp) == STATUS_SUCCESS && Port->Enabled == 1,
          "port IOCTL counts kernel ENABLE");

    stack.MajorFunction = IRP_MJ_DEVICE_CONTROL;
    for (i = 1; i < 4; i++) {
        stack.Parameters.DeviceIoControl.IoControlCode = Codes[i];
        Check(NtInputIoctl(&dev, &irp) == STATUS_INVALID_DEVICE_REQUEST &&
              Port->Enabled == 1 && Port->Service == PortClass && Port->ClassDevice == &cls,
              i == 1 ? "port IOCTL rejects ENABLE on the public major" :
              i == 2 ? "port IOCTL rejects DISABLE on the public major" :
                       "port IOCTL rejects DISCONNECT on the public major");
    }
    {
        union {
            KEYBOARD_ATTRIBUTES Keyboard;
            MOUSE_ATTRIBUTES Mouse;
        } attrs;
        ULONG code = Kind == EXT_KBD ? IOCTL_KEYBOARD_QUERY_ATTRIBUTES : IOCTL_MOUSE_QUERY_ATTRIBUTES;

        stack.Parameters.DeviceIoControl.IoControlCode = code;
        stack.Parameters.DeviceIoControl.OutputBufferLength = sizeof(attrs);
        irp.AssociatedIrp.SystemBuffer = &attrs;
        Check(NtInputIoctl(&dev, &irp) == STATUS_INVALID_DEVICE_REQUEST,
              "port IOCTL rejects kernel buffered query on the public major");
        irp.RequestorMode = UserMode;
        Check(NtInputIoctl(&dev, &irp) == STATUS_ACCESS_DENIED,
              "port IOCTL rejects user buffered query on the public major");
        stack.MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
        stack.Parameters.DeviceIoControl.OutputBufferLength = 0;
        irp.AssociatedIrp.SystemBuffer = NULL;
        for (i = 1; i < 4; i++) {
            stack.Parameters.DeviceIoControl.IoControlCode = Codes[i];
            Check(NtInputIoctl(&dev, &irp) == STATUS_ACCESS_DENIED &&
                  Port->Enabled == 1 && Port->Service == PortClass,
                  "port IOCTL rejects user connection changes on the internal major");
        }
        stack.Parameters.DeviceIoControl.IoControlCode = code;
        stack.Parameters.DeviceIoControl.OutputBufferLength = sizeof(attrs);
        irp.AssociatedIrp.SystemBuffer = &attrs;
        Check(NtInputIoctl(&dev, &irp) == STATUS_SUCCESS &&
              irp.IoStatus.Information != 0, "port IOCTL serves user buffered internal query");
        stack.Parameters.DeviceIoControl.OutputBufferLength = 0;
        irp.AssociatedIrp.SystemBuffer = NULL;
    }
    irp.RequestorMode = KernelMode;
    stack.Parameters.DeviceIoControl.IoControlCode = Codes[2];
    Check(NtInputIoctl(&dev, &irp) == STATUS_SUCCESS && Port->Enabled == 0,
          "port IOCTL counts kernel DISABLE");
#ifdef USB_WDM
    stack.Parameters.DeviceIoControl.IoControlCode = Codes[1];
    Check(NtInputIoctl(&dev, &irp) == STATUS_SUCCESS && Port->Enabled == 1,
          "port IOCTL counts kernel ENABLE before disconnect");
    stack.Parameters.DeviceIoControl.IoControlCode = Codes[3];
    Check(NtInputIoctl(&dev, &irp) == STATUS_SUCCESS && Port->Service == NULL &&
          Port->ClassDevice == NULL && Port->Owner == NULL && Port->Enabled == 0,
          Kind == EXT_KBD ? "port IOCTL kernel keyboard DISCONNECT clears the WDM connection" :
                            "port IOCTL kernel mouse DISCONNECT clears the WDM connection");
    /* A failed routing check can leave a stack callback in the shared port. */
    memset(&Kbd, 0, sizeof(Kbd));
    memset(&Mou, 0, sizeof(Mou));
#else
    memset(Port, 0, sizeof(*Port));
#endif
}

static void SetKeyboard(void)
{
    KEYBOARD_INDICATOR_PARAMETERS leds = { 0, 3 };
    KEYBOARD_TYPEMATIC_PARAMETERS rate = { 0, 25, 750 };

    Check(Ioctl(EXT_KBD, IOCTL_KEYBOARD_SET_INDICATORS, &leds, sizeof(leds)) == STATUS_SUCCESS,
          "set LEDs");
    Check(Ioctl(EXT_KBD, IOCTL_KEYBOARD_SET_TYPEMATIC, &rate, sizeof(rate)) == STATUS_SUCCESS,
          "set typematic");
}

static void Mouse(USHORT identifier, USHORT buttons)
{
    MOUSE_ATTRIBUTES a;

    Check(Ioctl(EXT_MOUSE, IOCTL_MOUSE_QUERY_ATTRIBUTES, &a, sizeof(a)) == STATUS_SUCCESS,
          "query mouse attributes");
    Check(a.MouseIdentifier == identifier && a.NumberOfButtons == buttons, "mouse attributes");
}

static DEVICE_OBJECT LentClassDevice;
static ULONG LentKeys;
static VOID NTAPI LentClass(PVOID Class, PVOID Start, PVOID End, PVOID Consumed)
{
    Check(Class == &LentClassDevice && HeldLock == NULL && TestIrql == DISPATCH_LEVEL,
          "pinch setup keys reach the lent class outside the connection lock");
    *(PULONG)Consumed = (ULONG)((PKEYBOARD_INPUT_DATA)End - (PKEYBOARD_INPUT_DATA)Start);
    LentKeys += *(PULONG)Consumed;
}


#ifdef USB_WDM
static DEVICE_OBJECT Classes[2];
static ULONG Reports[2];
static MOUSE_INPUT_DATA Packets[2];
static ULONG PacketCount;
static MOUSE_INPUT_DATA FirstPort;       /* the last packet of Classes[0] */

static VOID ClassService(PVOID Class, PVOID Start, PVOID End, PVOID Consumed)
{
    MOUSE_INPUT_DATA *packet = (MOUSE_INPUT_DATA *)Start;
    ULONG count = (ULONG)((MOUSE_INPUT_DATA *)End - packet);

    *(PULONG)Consumed = count;
    if (Class == &Classes[0]) {
        Reports[0] += count;
        FirstPort = *packet;
    }
    if (Class == &Classes[1]) {
        Reports[1] += count;
        while (packet != End) {
            if (PacketCount < sizeof(Packets) / sizeof(Packets[0]))
                Packets[PacketCount] = *packet;
            PacketCount++;
            packet++;
        }
    }
}

static void HorizontalWheel(PDEVICE_OBJECT Dev, BOOLEAN Supported)
{
    USB_MOUSE_EVENT event = { 0 };

    PacketCount = 0;
    event.Pan = 2;
    NtInputPortMouse(Dev, &event);
    if (!Supported) {
        Check(PacketCount == 0, "Pan dropped without supported mouclass");
        return;
    }
    Check(PacketCount == 1 && Packets[0].ButtonFlags == 0x0800 &&
          (SHORT)Packets[0].ButtonData == 240, "Pan right is one horizontal record at +240");

    PacketCount = 0;
    event.Pan = -1;
    event.Wheel = 3;
    event.ButtonFlags = UMOU_WHEEL | UMOU_LEFT_DOWN;
    event.X = 5;
    NtInputPortMouse(Dev, &event);
    Check(PacketCount == 2 && Packets[0].ButtonFlags == (MOUSE_WHEEL | MOUSE_LEFT_BUTTON_DOWN) &&
          (SHORT)Packets[0].ButtonData == 360 && Packets[0].LastX == 5,
          "Pan follows the existing wheel, button and motion record");
    Check(PacketCount == 2 && Packets[1].ButtonFlags == 0x0800 &&
          (SHORT)Packets[1].ButtonData == -120 && Packets[1].Flags == MOUSE_MOVE_RELATIVE &&
          Packets[1].LastX == 0 && Packets[1].LastY == 0,
          "Pan left is a separate horizontal record at -120");

    PacketCount = 0;
    InvertWheel = 1;
    MouSpeed = -1;
    NtInputPortMouse(Dev, &event);
    Check(PacketCount == 2 && (SHORT)Packets[0].ButtonData == -360 &&
          (SHORT)Packets[1].ButtonData == 120, "Pan and vertical wheel both invert");
}

static void SeparatePorts(BOOLEAN Supported)
{
    DEVICE_OBJECT dev[2] = { 0 };
    NT_EXT ext[2] = { 0 };
    struct { NT_PORT_STATE Port; RDC_MOUSE_ROUTE Buttons; } state[2] = { 0 };
    IRP irp = { 0 };
    IO_STACK_LOCATION stack = { 0 };
    CONNECT_DATA data;
    USB_MOUSE_EVENT event = { 0 };
    ULONG i;

    stack.MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    irp.RequestorMode = KernelMode;
    stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(data);
    stack.Parameters.DeviceIoControl.Type3InputBuffer = &data;
    data.ClassService = (PVOID)ClassService;
    event.X = 1;
    for (i = 0; i < 2; i++) {
        ext[i].Kind = EXT_MOUSE;
        dev[i].DeviceExtension = &ext[i];
        NtInputInitPort(&dev[i], &state[i].Port);
        stack.DeviceObject = &dev[i];
        data.ClassDeviceObject = &Classes[i];
        Check(NT_SUCCESS(Connect(&state[i].Port, &stack, EXT_MOUSE, "pointer")), "each WDM port connects independently");
        NtInputEnable(EXT_MOUSE, TRUE, &dev[i]);
        stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_MOUSE_ENABLE;
        Check(MouIoctl(&state[i].Port, &irp, &stack) == STATUS_SUCCESS && state[i].Port.Enabled == 2,
              "port enable IOCTL shares the open count");
        NtInputEnable(EXT_MOUSE, FALSE, &dev[i]);
        ReferenceLock = NULL;
        NtInputPortMouse(&dev[i], &event);
        Check(ReferenceLock == &state[i].Port.Lock && HeldLock == NULL,
              "delivery pins the class device under the port lock and releases the lock");
    }
    Check(Reports[0] == 1 && Reports[1] == 1, "each port delivers only to its class callback");
    /* Record 0048: both hold the left button, and a changed swap waits for each one's own. */
    event.X = 0;
    event.ButtonFlags = UMOU_LEFT_DOWN;
    NtInputPortMouse(&dev[0], &event);
    NtInputPortMouse(&dev[1], &event);
    Check(MouHeld == 2, "two mice hold a button");
    SwapButtons = 1;
    RdcSetSerial += 2;
    event.ButtonFlags = UMOU_LEFT_UP;
    PacketCount = 0;
    NtInputPortMouse(&dev[1], &event);
    Check(PacketCount == 1 && Packets[0].ButtonFlags == MOUSE_LEFT_BUTTON_UP, "a press ends with the buttons it began with");
    event.ButtonFlags = UMOU_LEFT_DOWN;
    PacketCount = 0;
    NtInputPortMouse(&dev[1], &event);
    Check(PacketCount == 1 && Packets[0].ButtonFlags == MOUSE_RIGHT_BUTTON_DOWN, "the next one is swapped");
    event.ButtonFlags = UMOU_LEFT_UP;
    NtInputPortMouse(&dev[0], &event);
    Check(FirstPort.ButtonFlags == MOUSE_LEFT_BUTTON_UP, "and another mouse's old press is not");
    Check(MouHeld == 1, "the other mouse's press still holds a change back");
    NtInputPortMouse(&dev[1], &event);
    Check(!MouHeld, "none does");
    event.ButtonFlags = UMOU_LEFT_DOWN;
    NtInputPortMouse(&dev[0], &event);
    SwapButtons = 0;
    RdcSetSerial += 2;
    Reports[0] = Reports[1] = 1;
    event.ButtonFlags = 0;
    event.X = 1;
    NtInputDisconnect(EXT_MOUSE, &dev[0]);
    Check(!MouHeld, "a mouse that leaves holds nothing");
    stack.DeviceObject = &dev[0];
    stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_MOUSE_DISABLE;
    Check(MouIoctl(&state[0].Port, &irp, &stack) == STATUS_SUCCESS && state[0].Port.Enabled == 0,
          "port disable after disconnect keeps the count at zero");
    NtInputPortMouse(&dev[0], &event);
    NtInputPortMouse(&dev[1], &event);
    Check(Reports[0] == 1 && Reports[1] == 2, "disconnect affects only the matching port");
    HorizontalWheel(&dev[1], Supported);
#ifdef RDC_WDM_PINCH
    {
        DEVICE_OBJECT control = { 0 };
        FILE_OBJECT helper = { 0 };
        IRP wait = { 0 };
        IO_STACK_LOCATION frame = { 0 };
        LONG out[3];
        PacketCount = 0;

        NtChannelStart(&control);
        frame.FileObject = &helper;
        frame.Parameters.DeviceIoControl.IoControlCode = RDCHCTL_WHEEL_WAIT;
        frame.Parameters.DeviceIoControl.OutputBufferLength = sizeof(out);
        wait.Tail.Overlay.CurrentStackLocation = &frame;
        wait.AssociatedIrp.SystemBuffer = out;
        Check(NtChannelIoctl(&control, &wait, FALSE) == STATUS_PENDING, "channel delayed helper has a pending wait");
        WheelMode = 2;
        MouSpeed = -1;
        InvertWheel = 1;
        NtInputPortZoom(&dev[1], 2);
        Check(PacketCount == 1 && Packets[0].ButtonFlags == MOUSE_WHEEL &&
              Packets[0].ButtonData == 240 && WheelIrp == &wait,
              "channel keyboard zoom keeps its direction and leaves helper pending in WheelMode 2");
        WheelMode = InvertWheel = 0;
        MouSpeed = -1;
        NtChannelStop(&control);
        Check(WheelIrp == NULL && wait.IoStatus.Status == STATUS_CANCELLED,
              "channel zoom fixture drains the helper wait at rundown");
        if (WheelIrp == &wait) {
            /* Keep the test IRP in scope until the failing path is cleaned up. */
            NtChannelStart(&control);
            NtChannelCleanup(&control, &helper);
            NtChannelStop(&control);
        }
    }
#endif
    {
        DEVICE_OBJECT control = { 0 };
        ULONG before;
        ULONG first = Reports[0];
        NtChannelStart(&control);
        state[0].Port.Service = ClassService;
        state[0].Port.ClassDevice = &Classes[0];
        state[0].Port.Enabled = 1;
        event.X = 0;
        event.ButtonFlags = UMOU_MIDDLE_DOWN;
        before = PacketCount;
        MouseInput(&state[1].Port, &event);
        MouCap = RDCHMON_CAP_GRAB;
        MouLastFetch = NowMs;
        MouseInput(&state[0].Port, &event);
        event.ButtonFlags = UMOU_MIDDLE_UP;
        MouseInput(&state[1].Port, &event);
        MouCapReset();
        MouseInput(&state[0].Port, &event);
        Check(PacketCount == before + 2 && Reports[0] == first,
              "channel interleaved ports pair releases across capture reset");
        NtChannelStop(&control);
        state[0].Port.Service = NULL;
        state[0].Port.ClassDevice = NULL;
    }

}

#ifdef RDC_WDM_PINCH
static int PinchMake, PinchBreak;
static BOOLEAN RejectPinch;

static VOID NTAPI PinchClass(PVOID Class, PVOID Start, PVOID End, PVOID Consumed)
{
    PKEYBOARD_INPUT_DATA data = (PKEYBOARD_INPUT_DATA)Start;

    Check(HeldLock != NULL && TestIrql == DISPATCH_LEVEL && Class == &Classes[0] && End == data + 1 && data->MakeCode == 0x1D,
          "pinch child sends Left Ctrl to its own class under the port lock");
    if (RejectPinch) return;
    if (data->Flags == KEY_MAKE) PinchMake++;
    if (data->Flags == KEY_BREAK) PinchBreak++;
    *(PULONG)Consumed = 1;
}

static void PhysicalPinchCtrl(void)
{
    struct { WDM_EXT Ext; NT_PORT_STATE Port; RDC_PINCH_PORT Pinch; } state = { 0 };
    DEVICE_OBJECT dev = { 0 };
    const USB_KEY_EVENT down = { 0x1D, KEY_MAKE }, up = { 0x1D, KEY_BREAK };
    int makes = PinchMake, breaks = PinchBreak;

    state.Ext.Nt.Kind = EXT_KBD;
    dev.DeviceExtension = &state.Ext;
    NtInputInitPort(&dev, &state.Port);
    state.Port.ClassDevice = &Classes[0];
    state.Port.Service = PinchClass;
    state.Port.Enabled = 1;

    NtInputPortKbd(&dev, &down, 1);
    Check(PinchMake == makes + 1, "pinch physical Left Ctrl delivered");
    Check(NtInputPortPinch(&dev, &down) && PinchMake == makes + 1,
          "pinch physical Left Ctrl held before pinch needs no second make");
    NtInputPortPinch(&dev, &up);
    Check(PinchBreak == breaks, "pinch release leaves physical Left Ctrl held");
    NtInputPortKbd(&dev, &up, 1);
    Check(PinchBreak == breaks + 1, "pinch physical release sends the final break");

    makes = PinchMake;
    breaks = PinchBreak;
    NtInputPortPinch(&dev, &down);
    NtInputPortKbd(&dev, &down, 1);
    Check(PinchMake == makes + 1, "pinch physical Left Ctrl pressed during pinch needs no second make");
    NtInputPortKbd(&dev, &up, 1);
    Check(PinchBreak == breaks, "pinch physical release leaves synthetic Left Ctrl held");
    NtInputPortPinch(&dev, &up);
    Check(PinchBreak == breaks + 1, "pinch synthetic release sends the final break");

    makes = PinchMake;
    breaks = PinchBreak;
    RejectPinch = TRUE;
    NtInputPortKbd(&dev, &down, 1);
    Check(PinchMake == makes, "pinch child physical make can be declined");
    RejectPinch = FALSE;
    NtInputRetryPinchBreak(&dev);
    Check(PinchMake == makes + 1, "pinch child worker retries a declined physical make");
    RejectPinch = TRUE;
    NtInputPortKbd(&dev, &up, 1);
    NtInputPortKbd(&dev, &down, 1);
    Check(state.Pinch.Ctrl.BreakPending, "pinch child owes a break even after the next physical press");
    RejectPinch = FALSE;
    NtInputRetryPinchBreak(&dev);
    Check(PinchBreak == breaks + 1 && PinchMake == makes + 2,
          "pinch child worker retries an owed break before the next physical make");
    NtInputPortKbd(&dev, &up, 1);

    InTextSetup = TRUE;
    Lent.Service = LentClass;
    Lent.ClassDevice = &LentClassDevice;
    Lent.Enabled = 1;
    LentKeys = 0;
    makes = PinchMake;
    OsKbdInput(&down, 1);
    Check(LentKeys == 1 && PinchMake == makes && NtInputPortPinch(&dev, &down) &&
          PinchMake == makes + 1, "pinch WDM child is independent of the setup lent keyboard");
    OsKbdInput(&up, 1);
    Check(LentKeys == 2 && state.Pinch.Ctrl.Down, "pinch lent break leaves the WDM child Ctrl held");
    NtInputPortPinch(&dev, &up);
    memset(&Lent, 0, sizeof(Lent));
    InTextSetup = FALSE;

    PinchMake = PinchBreak = 0;
}

static void PinchPort(void)
{
    struct { WDM_EXT Ext; NT_PORT_STATE Port; RDC_PINCH_PORT Pinch; } state = { 0 };
    DEVICE_OBJECT dev = { 0 };
    IO_STACK_LOCATION stack = { 0 }, power = { 0 };
    CONNECT_DATA connect = { &Classes[0], (PVOID)PinchClass };
    const USB_KEY_EVENT down = { 0x1D, KEY_MAKE }, up = { 0x1D, KEY_BREAK };
    ULONG_PTR request = (ULONG_PTR)&power;

    state.Ext.Nt.Kind = EXT_KBD;
    dev.DeviceExtension = &state.Ext;
    NtInputInitPort(&dev, &state.Port);
    stack.DeviceObject = &dev;
    stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(connect);
    stack.Parameters.DeviceIoControl.Type3InputBuffer = &connect;
    Check(!NtInputPortPinch(&dev, NULL), "pinch child route needs a class connection");
    Check(NT_SUCCESS(Connect(&state.Port, &stack, EXT_KBD, "keyboard")), "pinch child connects kbdclass");
    NtInputEnable(EXT_KBD, TRUE, &dev);
    Check(NtInputPortPinch(&dev, NULL), "pinch child route is ready after class open");
    NtInputPortPinch(&dev, &up);
    Check(PinchBreak == 0, "pinch child suppresses unmatched Ctrl break");

    RejectPinch = TRUE;
    Check(!NtInputPortPinch(&dev, &down) && !state.Pinch.Ctrl.Down, "pinch child tracks only a consumed make");
    RejectPinch = FALSE;
    NtInputPortPinch(&dev, &down);
    NtInputPortPinch(&dev, &down);
    Check(PinchMake == 1 && state.Pinch.Ctrl.Down, "pinch child makes Ctrl once while held");
    RejectPinch = TRUE;
    Check(!NtInputPortPinch(&dev, &up) && state.Pinch.Ctrl.Down, "pinch child keeps a rejected break pending");
    RejectPinch = FALSE;
    NtInputRetryPinchBreak(&dev);
    Check(PinchBreak == 1 && !state.Pinch.Ctrl.Down, "pinch child retries a rejected break");
    NtInputPortPinch(&dev, &down);
    NtInputPinchPowerStart(&dev, request, TRUE, TRUE);
    Check(PinchBreak == 2 && !state.Pinch.Ctrl.Down && !NtInputPortPinch(&dev, NULL),
          "pinch child breaks Ctrl before system sleep");
    NtInputPinchPowerDone(&dev, request, TRUE, TRUE, STATUS_SUCCESS);
    NtInputPinchPowerStart(&dev, request, TRUE, FALSE);
    Check(!NtInputPortPinch(&dev, &down), "pinch S0 request alone keeps makes blocked");
    NtInputPinchPowerDone(&dev, request, TRUE, FALSE, STATUS_SUCCESS);
    NtInputPortPinch(&dev, &down);
    NtInputDisconnect(EXT_KBD, &dev);
    Check(PinchMake == 3 && PinchBreak == 3 && !NtInputPortPinch(&dev, NULL),
          "pinch child disconnect releases Ctrl and clears the route");

    Connect(&state.Port, &stack, EXT_KBD, "keyboard");
    NtInputEnable(EXT_KBD, TRUE, &dev);
    NtInputPortPinch(&dev, &down);
    RejectPinch = TRUE;
    NtInputEnable(EXT_KBD, FALSE, &dev);
    Check(state.Pinch.Ctrl.Down && state.Pinch.Ctrl.BreakPending && state.Port.Enabled == 0,
          "pinch final close preserves a rejected break");
    NtInputDisconnect(EXT_KBD, &dev);
    Check(state.Pinch.Ctrl.Down && state.Pinch.Ctrl.BreakPending && state.Port.Service == NULL,
          "pinch disconnect preserves a rejected break with no callback");
    RejectPinch = FALSE;
    Connect(&state.Port, &stack, EXT_KBD, "keyboard");
    Check(PinchBreak == 4 && PinchMake == 4 && !state.Pinch.Ctrl.Down && !state.Pinch.Ctrl.BreakPending,
          "pinch reconnect delivers the pending break before any new make");
    NtInputEnable(EXT_KBD, TRUE, &dev);
    Check(NtInputPortPinch(&dev, &down) && PinchMake == 5,
          "pinch reconnect allows a new make after the break");

    RejectPinch = TRUE;
    NtInputPinchPowerStart(&dev, request, FALSE, TRUE);
    NtInputPinchPowerDone(&dev, request, FALSE, TRUE, STATUS_SUCCESS);
    NtInputPinchPowerStart(&dev, request, FALSE, FALSE);
    NtInputPinchPowerDone(&dev, request, FALSE, FALSE, STATUS_UNSUCCESSFUL);
    Check(state.Pinch.DevicePower.Sleeping && state.Pinch.Ctrl.BreakPending,
          "pinch failed D0 preserves device sleep and the pending break");
    NtInputPinchPowerStart(&dev, request, FALSE, FALSE);
    NtInputPinchPowerDone(&dev, request, FALSE, FALSE, STATUS_SUCCESS);
    Check(!NtInputPortPinch(&dev, &down) && state.Pinch.Ctrl.BreakPending,
          "pinch pending break still blocks makes after successful D0");
    RejectPinch = FALSE;
    NtInputRetryPinchBreak(&dev);
    Check(PinchBreak == 5 && !state.Pinch.Ctrl.BreakPending && NtInputPortPinch(&dev, &down),
          "pinch retry delivers the break and allows a new make after resume");

    RejectPinch = TRUE;
    state.Ext.Gone = TRUE;
    {
        unsigned before = LogCalls;

        NtInputDisconnect(EXT_KBD, &dev);
        Check(!state.Pinch.Ctrl.Down && !state.Pinch.Ctrl.BreakPending,
              "pinch removal discards a rejected break");
        Check(LogCalls == before + 1, "pinch removal logs only the port disconnect");
        NtInputDisconnect(EXT_KBD, &dev);
        Check(LogCalls == before + 2, "pinch repeated removal logs only the port disconnect");
    }
    RejectPinch = FALSE;
    Check(!NT_SUCCESS(Connect(&state.Port, &stack, EXT_KBD, "keyboard")),
          "pinch removed port cannot reconnect");
    NtInputEnable(EXT_KBD, TRUE, &dev);
    NtInputRetryPinchBreak(&dev);
    Check(!NtInputPortPinch(&dev, &down), "pinch removed port cannot make Ctrl");
}
#endif

static const struct {
    const char *Name;
    ULONG Major, Minor;
    BOOLEAN Supported;
} Versions[] = {
    { "Vista", 6, 0, TRUE },
    { "7", 6, 1, TRUE },
    { "2000", 5, 0, FALSE },
    { "XP", 5, 1, FALSE },
    { "2003", 5, 2, FALSE },
    { "NT4", 4, 0, FALSE },
    { "NT3", 3, 51, FALSE },
    { "unknown", 0, 0, FALSE },
    { "later", 6, 2, FALSE }
};
#endif

static void WaitInit(PIRP Irp, PIO_STACK_LOCATION Sp, PFILE_OBJECT File, ULONG Code,
                     PVOID Buffer, ULONG In, ULONG Out)
{
    memset(Irp, 0, sizeof(*Irp));
    memset(Sp, 0, sizeof(*Sp));
    Irp->Tail.Overlay.CurrentStackLocation = Sp;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Sp->FileObject = File;
    Sp->Parameters.DeviceIoControl.IoControlCode = Code;
    Sp->Parameters.DeviceIoControl.InputBufferLength = In;
    Sp->Parameters.DeviceIoControl.OutputBufferLength = Out;
}

static void SetMouseCapture(PDEVICE_OBJECT Dev, PFILE_OBJECT File, ULONG Code, ULONG Flags)
{
    IRP irp;
    IO_STACK_LOCATION stack;

    WaitInit(&irp, &stack, File, Code, &Flags, sizeof(Flags), sizeof(Flags));
    Check(NtChannelIoctl(Dev, &irp, TRUE) == STATUS_SUCCESS,
          "channel capture request succeeds");
}

static BOOLEAN MouseReply(PDEVICE_OBJECT Dev, PFILE_OBJECT File, RDCHMON_MOUSE *Events)
{
    IRP irp;
    IO_STACK_LOCATION stack;
    BOOLEAN answered;

    memset(Events, 0xff, sizeof(*Events));
    WaitInit(&irp, &stack, File, RDCHCTL_MOUSE_WAIT, Events, 0, sizeof(*Events));
    answered = (BOOLEAN)(NtChannelIoctl(Dev, &irp, FALSE) == STATUS_PENDING &&
                         irp.IoStatus.Status == STATUS_SUCCESS &&
                         irp.IoStatus.Information == sizeof(*Events) && irp.CancelRoutine == NULL);
    if (MouIrp == &irp) {
        IoAcquireCancelSpinLock(&irp.CancelIrql);
        irp.CancelRoutine(Dev, &irp);
    }
    return answered;
}

static void FillMouseQueue(RDC_MOUSE_ROUTE *Route)
{
    ULONG i;

    for (i = 0; i < RDCHMON_MAX_EVENTS - 1; i++)
        MouRoute(Route, (USHORT)(i & 1 ? UMOU_MIDDLE_UP : UMOU_MIDDLE_DOWN));
}

static void CaptureLoss(void)
{
    DEVICE_OBJECT dev = { 0 };
    FILE_OBJECT file = { 0 }, next = { 0 };
    RDC_MOUSE_ROUTE route = { 0 };
    RDCHMON_MOUSE events;
    IRP irp;
    IO_STACK_LOCATION stack;
    ULONG i;

    NtChannelStart(&dev);
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_GRAB, RDCHMON_CAP_GRAB);
    FillMouseQueue(&route);
    Check(MouQn == RDCHMON_MAX_EVENTS - 1, "channel loss fixture fills the queue");
    Check(MouRoute(&route, UMOU_MIDDLE_UP) == UMOU_MIDDLE_UP && !MouCap && !MouQn,
          "channel loss overflow clears capture and queue but pairs a grabbed release");

    /* The inactive overflow row is otherwise unreachable without a queued event. */
    for (i = 0; i < RDCHMON_MAX_EVENTS - 1; i++)
        QueueButtons(UMOU_MIDDLE_DOWN, RDCHMON_EVENT_OBSERVED, NowMs);
    MouRoute(&route, UMOU_LEFT_DOWN);
    Check(!MouCap && !MouQn, "channel loss inactive overflow empties the queue");
    NtChannelCleanup(&dev, &next);
    next.FsContext2 = NULL;
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    MouRoute(&route, UMOU_MIDDLE_DOWN);
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_GRAB, RDCHMON_CAP_MIDDLE);
    NowMs++;
    Check(MouseReply(&dev, &file, &events) && events.Count == 0 &&
          events.Flags == RDCHMON_CAP_MIDDLE && MouLastFetch == NowMs && MouQn == 1,
          "channel loss notice survives nonzero capture and precedes queued events");
    Check(MouseReply(&dev, &file, &events) && events.Count == 1 &&
          events.Flags == RDCHMON_CAP_MIDDLE && events.Ev[0].Buttons == UMOU_MIDDLE_DOWN,
          "channel loss next wait gets the preserved press");
    Check(!MouseReply(&dev, &file, &events), "channel loss next empty wait pends");

    /* An unlocked sample can be older than a fetch on another processor. */
    ClockBeforeFetch = TRUE;
    MouRoute(&route, UMOU_MIDDLE_UP);
    ClockBeforeFetch = FALSE;
    Check(MouseReply(&dev, &file, &events) && events.Count == 1 &&
          events.Flags == RDCHMON_CAP_MIDDLE && events.Ev[0].Buttons == UMOU_MIDDLE_UP,
          "channel loss clock cannot expire a capture before its last fetch");
    MouRoute(&route, UMOU_MIDDLE_DOWN);
    Check(MouseReply(&dev, &file, &events) && events.Count == 1 &&
          events.Ev[0].Buttons == UMOU_MIDDLE_DOWN, "channel loss fixture fetches another press");

    WaitInit(&irp, &stack, &file, RDCHCTL_MOUSE_WAIT, &events, 0, sizeof(events));
    Check(NtChannelIoctl(&dev, &irp, FALSE) == STATUS_PENDING && MouIrp == &irp,
          "channel loss fixture leaves a mouse wait pending");
    NowMs += 1000;
    MouRoute(&route, UMOU_MIDDLE_UP);
    Check(MouIrp == NULL && irp.IoStatus.Status == STATUS_SUCCESS && events.Count == 1 &&
          events.Flags == RDCHMON_CAP_MIDDLE && events.Ev[0].Buttons == UMOU_MIDDLE_UP,
          "channel loss capture cannot expire with a pending mouse wait");
    if (MouIrp == &irp) {
        IoAcquireCancelSpinLock(&irp.CancelIrql);
        irp.CancelRoutine(&dev, &irp);
    }

    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, 0);
    for (i = 0; i < RDCHMON_MAX_EVENTS - 1; i++)
        QueueButtons(UMOU_MIDDLE_DOWN, RDCHMON_EVENT_OBSERVED, NowMs);
    MouRoute(&route, UMOU_LEFT_DOWN);
    Check(!MouCap && !MouQn && !MouseReply(&dev, &file, &events),
          "channel loss inactive overflow creates no notice");
    QueueButtons(UMOU_MIDDLE_DOWN, RDCHMON_EVENT_OBSERVED, NowMs);
    NowMs += 1000;
    Check(!MouseReply(&dev, &file, &events) && !MouCap && !MouQn,
          "channel loss inactive expiry empties the queue without a notice");

    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    FillMouseQueue(&route);
    NowMs += 1000;
    Check(MouseReply(&dev, &file, &events) && events.Count == 0 &&
          !events.Flags && !MouQn, "channel loss wait can discover expiry");

    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_GRAB, RDCHMON_CAP_GRAB);
    NowMs += 1000;
    MouRoute(&route, UMOU_LEFT_DOWN);
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_GRAB, RDCHMON_CAP_GRAB);
    FillMouseQueue(&route);
    MouRoute(&route, UMOU_MIDDLE_UP);
    Check(MouseReply(&dev, &file, &events) && events.Count == 0 && !events.Flags &&
          !MouseReply(&dev, &file, &events), "channel loss multiple drops give one notice");

    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    NowMs += 1000;
    MouRoute(&route, UMOU_LEFT_DOWN);
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    MouRoute(&route, UMOU_MIDDLE_DOWN);
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, 0);
    Check(!MouCap && !MouQn && !MouseReply(&dev, &file, &events),
          "channel loss zero capture clears notice and queue");

    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_GRAB, RDCHMON_CAP_GRAB);
    NowMs += 1000;
    MouRoute(&route, UMOU_LEFT_DOWN);
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_GRAB, 0);
    Check(!MouCap && !MouseReply(&dev, &file, &events),
          "channel loss zero grab clears notice");

    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    NowMs += 1000;
    MouRoute(&route, UMOU_LEFT_DOWN);
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    MouRoute(&route, UMOU_MIDDLE_DOWN);
    NtChannelCleanup(&dev, &file);
    Check(!MouCap && !MouQn && !MouseReply(&dev, &next, &events),
          "channel loss cleanup clears notice, capture and queue");

    SetMouseCapture(&dev, &next, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    NowMs += 1000;
    MouRoute(&route, UMOU_LEFT_DOWN);
    SetMouseCapture(&dev, &next, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    MouRoute(&route, UMOU_MIDDLE_DOWN);
    NtChannelStop(&dev);
    NtChannelStart(&dev);
    Check(!MouCap && !MouQn && !MouseReply(&dev, &next, &events),
          "channel loss stop clears notice, capture and queue");
    NtChannelStop(&dev);
}

static void Channel(void)
{
    DEVICE_OBJECT dev = { 0 };
    FILE_OBJECT file = { 0 }, other = { 0 };
    IRP w, m, alt;
    IO_STACK_LOCATION ws, ms, as;
    RDCHMON_MOUSE events;
    LONG data[3], a[3];
    ULONG cap;

    NtChannelStart(&dev);
    Check(!NtChannelZoom(0), "channel gate without owner");
    WaitInit(&w, &ws, &file, RDCHCTL_WHEEL_WAIT, data, 0, 12);
    Check(NtChannelIoctl(&dev, &w, FALSE) == STATUS_PENDING && NtChannelZoom(0), "channel 12-byte wait enables zoom");
    Check(NtChannelZoom(2) && w.IoStatus.Information == 12 &&
          data[0] == 0 && data[1] == 0 && data[2] == 2, "channel zoom is the third LONG");
    WheelChannel(3, 80, 80, FALSE);
    WheelChannel(-1, 5, 5, FALSE);
    WaitInit(&w, &ws, &file, RDCHCTL_WHEEL_WAIT, data, 0, 12);
    Check(NtChannelIoctl(&dev, &w, FALSE) == STATUS_SUCCESS && data[0] == 2 &&
          data[1] == 50 && data[2] == 50, "channel gathers vertical and holds positive pan and zoom");
    WheelChannel(4, -80, -80, FALSE);
    WaitInit(&w, &ws, &file, RDCHCTL_WHEEL_WAIT, data, 0, 12);
    Check(NtChannelIoctl(&dev, &w, FALSE) == STATUS_SUCCESS && data[1] == -50 && data[2] == -50,
          "channel holds negative pan and zoom");
    WheelChannel(4, -1, 9, FALSE);
    WaitInit(&w, &ws, &file, RDCHCTL_WHEEL_WAIT, data, 0, 8);
    data[2] = 99;
    Check(NtChannelIoctl(&dev, &w, FALSE) == STATUS_SUCCESS && w.IoStatus.Information == 8 &&
          data[0] == 4 && data[1] == -1 && data[2] == 99 && !NtChannelZoom(0),
          "channel 8-byte answer drops zoom without folding");
    WaitInit(&w, &ws, &file, RDCHCTL_WHEEL_WAIT, data, 0, 12);
    Check(NtChannelIoctl(&dev, &w, FALSE) == STATUS_PENDING, "channel old answer discarded held zoom");
    IoAcquireCancelSpinLock(&w.CancelIrql);
    w.CancelRoutine(&dev, &w);
    Check(w.IoStatus.Status == STATUS_CANCELLED && WheelIrp == NULL, "channel I/O cancellation detaches wait");
    WheelChannel(5, 0, 3, FALSE);
    WaitInit(&w, &ws, &file, RDCHCTL_WHEEL_WAIT, data, 0, 4);
    Check(NtChannelIoctl(&dev, &w, FALSE) == STATUS_SUCCESS && w.IoStatus.Information == 4 &&
          data[0] == 5, "channel 4-byte answer");

    WaitInit(&alt, &as, &other, RDCHCTL_WHEEL_WAIT, a, 0, 12);
    Check(NtChannelIoctl(&dev, &alt, FALSE) == STATUS_ACCESS_DENIED, "channel refuses another owner");
    WaitInit(&m, &ms, &file, RDCHCTL_MOUSE_CAPTURE, &cap, 4, 4);
    cap = RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB;
    Check(NtChannelIoctl(&dev, &m, FALSE) == STATUS_SUCCESS && cap == RDCHMON_CAP_MIDDLE,
          "channel downgrades read-only grab");
    Check(!MouRoute(&LegacyRoute, UMOU_MIDDLE_DOWN), "channel observation leaves the middle press in class");
    WaitInit(&m, &ms, &file, RDCHCTL_MOUSE_WAIT, &events, 0, sizeof(events));
    Check(NtChannelIoctl(&dev, &m, FALSE) == STATUS_PENDING && events.Count == 1 &&
          events.Flags == RDCHMON_CAP_MIDDLE &&
          events.Ev[0].Buttons == UMOU_MIDDLE_DOWN && events.Ev[0].Grab == 2,
          "channel fetch distinguishes observed middle from suppressed middle");
    Check(!MouRoute(&LegacyRoute, UMOU_MIDDLE_UP | UMOU_LEFT_DOWN), "channel observation leaves releases and other presses in class");
    WaitInit(&m, &ms, &file, RDCHCTL_MOUSE_GRAB, &cap, 4, 4);
    cap = RDCHMON_CAP_GRAB;
    Check(NtChannelIoctl(&dev, &m, TRUE) == STATUS_SUCCESS && cap == RDCHMON_CAP_GRAB &&
          MouRoute(&LegacyRoute, UMOU_MIDDLE_DOWN) == UMOU_MIDDLE_DOWN,
          "channel write handle can grab a press");
    Check(MouRoute(&LegacyRoute, UMOU_MIDDLE_UP) == UMOU_MIDDLE_UP,
          "channel write handle pairs grabbed releases");
    NowMs += 999;
    Check(MouRoute(&LegacyRoute, UMOU_RIGHT_DOWN) && MouCap == RDCHMON_CAP_GRAB,
          "channel capture lasts until deadline");
    NowMs++;
    Check(!MouRoute(&LegacyRoute, UMOU_B4_DOWN) && !MouCap, "channel capture expires at one second");
    NowMs += 1000;
    Check(MouRoute(&LegacyRoute, UMOU_RIGHT_UP) == UMOU_RIGHT_UP,
          "channel loss expiry still suppresses the unseen right release");
    Check(MouseReply(&dev, &file, &events) && events.Count == 0 && !events.Flags,
          "channel loss expiry answers the next wait with a notice");
#ifdef USB_WDM
    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
#endif

    WaitInit(&w, &ws, &file, RDCHCTL_WHEEL_WAIT, data, 0, 12);
    WaitInit(&m, &ms, &file, RDCHCTL_MOUSE_WAIT, &events, 0, sizeof(events));
    Check(NtChannelIoctl(&dev, &w, FALSE) == STATUS_PENDING &&
          NtChannelIoctl(&dev, &m, FALSE) == STATUS_PENDING, "channel two independent waits");
#ifdef USB_WDM
    OsVersion = 0x501;
    SharedData[0x2d8 / sizeof(ULONG)] = 1;
    Check(NtChannelIoctl(&dev, &alt, FALSE) == STATUS_ACCESS_DENIED &&
          w.IoStatus.Status == STATUS_CANCELLED && m.IoStatus.Status == STATUS_CANCELLED &&
          !MouCap && !NtChannelZoom(0), "channel rejects wrong session and cancels stale owner");
    RequestSession = 1;
    Check(NtChannelIoctl(&dev, &alt, FALSE) == STATUS_PENDING && NtChannelZoom(0),
          "channel grants ownership to new console session");
    Check(MouseReply(&dev, &other, &events) && events.Count == 0 && !events.Flags,
          "channel loss handover leaves a notice for the new console owner");
    Check(!MouseReply(&dev, &other, &events), "channel loss handover notice is consumed once");
    SharedData[0x2d8 / sizeof(ULONG)] = RequestSession = 0;
    Check(!MouseReply(&dev, &file, &events),
          "channel loss handover without capture creates no notice");
    Check(alt.IoStatus.Status == STATUS_CANCELLED, "channel handover cancels the second owner's wheel wait");

    SetMouseCapture(&dev, &file, RDCHCTL_MOUSE_CAPTURE, RDCHMON_CAP_MIDDLE);
    NowMs += 1000;
    MouRoute(&LegacyRoute, UMOU_LEFT_DOWN);
    SharedData[0x2d8 / sizeof(ULONG)] = RequestSession = 1;
    Check(MouseReply(&dev, &other, &events) && events.Count == 0 && !events.Flags,
          "channel loss inactive handover preserves an earlier notice");
    WaitInit(&alt, &as, &other, RDCHCTL_WHEEL_WAIT, a, 0, 12);
    Check(NtChannelIoctl(&dev, &alt, FALSE) == STATUS_PENDING, "channel new console can regain the channel");
    NtChannelCleanup(&dev, &other);
    Check(alt.IoStatus.Status == STATUS_CANCELLED && !NtChannelZoom(0), "channel cleanup cancels new owner's wait");
    SharedData[0x2d8 / sizeof(ULONG)] = RequestSession = 0;
#else
    NtChannelCleanup(&dev, &file);
    Check(w.IoStatus.Status == STATUS_CANCELLED && m.IoStatus.Status == STATUS_CANCELLED &&
          !NtChannelZoom(0), "channel cleanup cancels both waits");
#endif
    file.FsContext2 = NULL;
    WaitInit(&w, &ws, &file, RDCHCTL_WHEEL_WAIT, data, 0, 12);
    Check(NtChannelIoctl(&dev, &w, FALSE) == STATUS_PENDING, "channel wait before rundown");
    NtChannelStop(&dev);
    Check(w.IoStatus.Status == STATUS_CANCELLED && NtChannelIoctl(&dev, &w, FALSE) == STATUS_DELETE_PENDING,
          "channel rundown cancels wait and refuses new ones");
    if (WheelIrp == &w) {
        /* Keep the request live while cleaning up a failed rundown. */
        NtChannelStart(&dev);
        NtChannelCleanup(&dev, &file);
        NtChannelStop(&dev);
    }


#ifndef USB_WDM
    OsVersion = 0x333;
    Check(!OsHasWheel(), "channel automatic NT 3.51 vertical");
    OsVersion = 0x400;
    OsServicePack = 2;
    Check(!OsHasWheel(), "channel automatic NT 4 SP2 vertical");
    OsServicePack = 3;
    Check(OsHasWheel(), "channel automatic NT 4 SP3 vertical");
#endif
}

static MOUSE_INPUT_DATA Motion[2];
static ULONG MotionCount;

static VOID NTAPI MotionClass(PVOID Class, PVOID Start, PVOID End, PVOID Consumed)
{
    ULONG count = (ULONG)((PMOUSE_INPUT_DATA)End - (PMOUSE_INPUT_DATA)Start);

    (void)Class;
    if (count <= 2) memcpy(Motion, Start, count * sizeof(Motion[0]));
    MotionCount = count;
    *(PULONG)Consumed = count;
}

#ifndef USB_WDM
static KEYBOARD_INPUT_DATA Keys[8];
static ULONG KeyCount;
static BOOLEAN RejectKeys;
static USHORT RejectScan;
static DEVICE_OBJECT KeyClassDevice;
static VOID NTAPI KeyClass(PVOID Class, PVOID Start, PVOID End, PVOID Consumed)
{
    PKEYBOARD_INPUT_DATA key = (PKEYBOARD_INPUT_DATA)Start;

    Check(HeldLock == (key->MakeCode == 0x1D && key + 1 == (PKEYBOARD_INPUT_DATA)End &&
                       !(key->Flags & (KEY_E0 | KEY_E1)) ? &InputLock : NULL) &&
          TestIrql == DISPATCH_LEVEL && Class == &KeyClassDevice,
          "pinch Left Ctrl alone reaches the class under the connection lock");
    if (RejectKeys) return;
    for (; key != End; key++) {
        if (key->MakeCode == RejectScan) return;
        if (KeyCount < sizeof(Keys) / sizeof(Keys[0])) Keys[KeyCount++] = *key;
        ++*(PULONG)Consumed;
    }
}

static void LegacyPhysicalCtrl(void)
{
    const USB_KEY_EVENT stroke[] = { { 0x1E, KEY_MAKE }, { 0x1D, KEY_MAKE },
                                    { 0x30, KEY_MAKE }, { 0x1D, KEY_BREAK } };

    Kbd.ClassDevice = &KeyClassDevice;
    Kbd.Service = KeyClass;
    Kbd.Enabled = 1;
    SetupChecked = TRUE;
    KeyCount = 0;
    OsKbdInput(stroke, sizeof(stroke) / sizeof(stroke[0]));
    Check(KeyCount == 4 && Keys[0].MakeCode == 0x1E && Keys[1].MakeCode == 0x1D &&
          Keys[2].MakeCode == 0x30 && Keys[3].MakeCode == 0x1D && Keys[3].Flags == KEY_BREAK,
          "pinch legacy input preserves packet order around Left Ctrl");

    KeyCount = 0;
    RejectScan = 0x1D;
    Wakes = 0;
    OsKbdInput(stroke + 1, 2);
    Check(KeyCount == 0, "pinch legacy class cannot accept a suffix after declining Ctrl");
    Check(Wakes != 0, "pinch legacy declined physical transition wakes the worker");
    RejectScan = 0;
    RejectKeys = FALSE;
    NtInputService();
    Check(KeyCount == 1 && Keys[0].Flags == KEY_MAKE,
          "pinch legacy worker retries a declined physical make");
    RejectKeys = TRUE;
    OsKbdInput(stroke + 3, 1);
    RejectKeys = FALSE;
    NtInputService();
    Check(KeyCount == 2 && Keys[1].Flags == KEY_BREAK,
          "pinch legacy worker retries a declined physical break");
    memset(&Kbd, 0, sizeof(Kbd));
}
static NTSTATUS LegacyKeyIoctl(PDEVICE_OBJECT Dev, ULONG Code, PCONNECT_DATA ConnectData)
{
    IRP irp = { 0 };
    IO_STACK_LOCATION stack = { 0 };

    irp.Tail.Overlay.CurrentStackLocation = &stack;
    irp.RequestorMode = KernelMode;
    stack.MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    stack.DeviceObject = Dev;
    stack.Parameters.DeviceIoControl.IoControlCode = Code;
    stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(*ConnectData);
    stack.Parameters.DeviceIoControl.Type3InputBuffer = ConnectData;
    return NtInputIoctl(Dev, &irp);
}

static void LegacyPinch(void)
{
    DEVICE_OBJECT dev = { 0 }, control = { 0 };
    FILE_OBJECT file = { 0 };
    NT_EXT ext = { 0 };
    CONNECT_DATA connect = { &KeyClassDevice, (PVOID)KeyClass };
    const USB_KEY_EVENT down = { 0x1D, KEY_MAKE }, up = { 0x1D, KEY_BREAK };
    IRP wait;
    IO_STACK_LOCATION stack;
    LONG data[3];
    ULONG version = OsVersion, pack = OsServicePack;

    OsVersion = 0x400;
    OsServicePack = 3;
    Check(!RdcLegacyPinchPath(), "pinch legacy requires a published keyboard port");
    dev.DeviceExtension = &ext;
    ext.Kind = EXT_KBD;
    Kbd.Device = &dev;
    OsServicePack = 2;
    Check(!RdcLegacyPinchPath(), "pinch legacy requires wheel messages");
    OsServicePack = 3;
    Check(RdcLegacyPinchPath() && !RdcLegacyPinchKey(TRUE),
          "pinch legacy path is published before the class connects but cannot make yet");
    Check(LegacyKeyIoctl(&dev, IOCTL_INTERNAL_KEYBOARD_CONNECT, &connect) == STATUS_SUCCESS &&
          !RdcLegacyPinchKey(TRUE), "pinch legacy class must enable the port before a make");
    LegacyKeyIoctl(&dev, IOCTL_INTERNAL_KEYBOARD_ENABLE, NULL);

    KeyCount = 0;
    RejectKeys = TRUE;
    Check(!RdcLegacyPinchKey(TRUE) && KeyCount == 0,
          "pinch legacy full class queue declines a make");
    RejectKeys = FALSE;
    NtInputService();
    Check(KeyCount == 0, "pinch legacy declined synthetic make is not replayed by the worker");
    Check(RdcLegacyPinchKey(TRUE) && RdcLegacyPinchKey(TRUE) && KeyCount == 1,
          "pinch legacy make is retried on demand and sent once");
    RejectKeys = TRUE;
    Wakes = 0;
    Check(!RdcLegacyPinchKey(FALSE) && KeyCount == 1 && Wakes != 0,
          "pinch legacy declined break wakes worker");
    Check(!RdcLegacyPinchKey(TRUE) && KeyCount == 1, "pinch legacy owed break blocks a new make");
    RejectKeys = FALSE;
    NtInputService();
    Check(KeyCount == 2 && Keys[1].Flags == KEY_BREAK, "pinch legacy worker retries the synthetic break");

    OsKbdInput(&down, 1);
    Check(RdcLegacyPinchKey(TRUE) && RdcLegacyPinchKey(FALSE) && KeyCount == 3,
          "pinch legacy release leaves a physical Ctrl held before pinch");
    OsKbdInput(&up, 1);
    Check(KeyCount == 4 && Keys[3].Flags == KEY_BREAK, "pinch legacy physical release sends the final break");
    RdcLegacyPinchKey(TRUE);
    OsKbdInput(&down, 1);
    OsKbdInput(&up, 1);
    Check(KeyCount == 5 && RdcLegacyPinchKey(FALSE) && KeyCount == 6 && Keys[5].Flags == KEY_BREAK,
          "pinch legacy press and release during pinch keep the synthetic Ctrl held");

    RdcLegacyPinchKey(TRUE);
    RejectKeys = TRUE;
    LegacyKeyIoctl(&dev, IOCTL_INTERNAL_KEYBOARD_DISABLE, NULL);
    Check(Kbd.Enabled == 0 && LegacyCtrl.BreakPending,
          "pinch legacy final disable leaves a declined break pending");
    Check(LegacyKeyIoctl(&dev, IOCTL_INTERNAL_KEYBOARD_DISCONNECT, NULL) == STATUS_SUCCESS &&
          Kbd.Service == NULL && LegacyCtrl.BreakPending, "pinch legacy disconnect preserves an owed break");
    RejectKeys = FALSE;
    Check(LegacyKeyIoctl(&dev, IOCTL_INTERNAL_KEYBOARD_CONNECT, &connect) == STATUS_SUCCESS &&
          KeyCount == 8 && Keys[7].Flags == KEY_BREAK && !RdcLegacyPinchKey(TRUE),
          "pinch legacy reconnect pays the break before enabling the port");

    LegacyKeyIoctl(&dev, IOCTL_INTERNAL_KEYBOARD_ENABLE, NULL);
    Check(RdcLegacyPinchKey(TRUE), "pinch legacy reconnect allows a new make after the break");
    RejectKeys = TRUE;
    Check(!RdcLegacyPinchKey(FALSE), "pinch legacy break can become owed before another make");
    RejectKeys = FALSE;
    KeyCount = 0;
    Check(RdcLegacyPinchKey(TRUE) && KeyCount == 2 &&
          Keys[0].Flags == KEY_BREAK && Keys[1].Flags == KEY_MAKE,
          "pinch legacy retries an owed break before a new make");
    RdcLegacyPinchKey(FALSE);

    InTextSetup = TRUE;
    Lent.Service = LentClass;
    Lent.ClassDevice = &LentClassDevice;
    Lent.Enabled = 1;
    KeyCount = LentKeys = 0;
    OsKbdInput(&down, 1);
    Check(!RdcLegacyPinchKey(TRUE) && KeyCount == 0 && LentKeys == 1,
          "pinch legacy setup keeps physical Ctrl on the lent class and declines pinch");
    OsKbdInput(&up, 1);
    Check(LentKeys == 2 && KeyCount == 0, "pinch legacy setup sends the matching break to the lent class");
    memset(&Lent, 0, sizeof(Lent));
    InTextSetup = FALSE;

    NtChannelStart(&control);
    WaitInit(&wait, &stack, &file, RDCHCTL_WHEEL_WAIT, data, 0, sizeof(data));
    Check(NtChannelIoctl(&control, &wait, FALSE) == STATUS_PENDING, "pinch legacy helper is waiting");
    WheelMode = 2;
    InvertWheel = 1;
    MouSpeed = -1;
    Mou.Service = MotionClass;
    Mou.ClassDevice = &dev;
    Mou.Enabled = 1;
    MotionCount = 0;
    RdcLegacyPinchWheel(2);
    Check(MotionCount == 1 && Motion[0].ButtonFlags == MOUSE_WHEEL &&
          (SHORT)Motion[0].ButtonData == 240 && WheelIrp == &wait,
          "pinch legacy wheel keeps its direction and bypasses the helper in WheelMode 2");
    NtChannelStop(&control);
    if (WheelIrp == &wait) {
        NtChannelStart(&control);
        NtChannelCleanup(&control, &file);
        NtChannelStop(&control);
    }
    memset(&Kbd, 0, sizeof(Kbd));
    memset(&Mou, 0, sizeof(Mou));
    OsVersion = version;
    OsServicePack = pack;
    WheelMode = InvertWheel = 0;
    MouSpeed = -1;
}
#endif

static void WheelRoutes(void)
{
    static const struct {
        ULONG Version, Pack;
        BOOLEAN Vertical, Horizontal;
    } versions[] = {
        { 0x333, 0, FALSE, FALSE },             /* NT 3.51 */
        { 0x400, 2, FALSE, FALSE },
        { 0x400, 3, TRUE, FALSE },
        { 0x501, 0, TRUE, FALSE },
        { 0x600, 0, TRUE, TRUE },
        { 0x601, 0, TRUE, TRUE }
    };
    DEVICE_OBJECT dev = { 0 };
    FILE_OBJECT file = { 0 };
    USB_MOUSE_EVENT event = { 0 };
    ULONG i, version = OsVersion, pack = OsServicePack;

    Mou.Service = MotionClass;
    Mou.ClassDevice = &dev;
    Mou.Enabled = 1;
    InvertWheel = 0;
    MouSpeed = -1;
    event.ButtonFlags = UMOU_WHEEL;
    event.Wheel = 2;
    event.Pan = -3;
    for (i = 0; i < sizeof(versions) / sizeof(versions[0]); i++) {
        OsVersion = versions[i].Version;
        OsServicePack = versions[i].Pack;
        for (WheelMode = 0; WheelMode <= 2; WheelMode++) {
            IRP wait;
            IO_STACK_LOCATION stack;
            LONG data[3] = { 0 };
            BOOLEAN v = (BOOLEAN)(WheelMode != 2 && versions[i].Vertical);
            BOOLEAN h = (BOOLEAN)(WheelMode != 2 && versions[i].Horizontal);
            LONG cv = !v && WheelMode != 1 ? 2 : 0;
            LONG ch = !h && WheelMode != 1 ? -3 : 0;

            MotionCount = 0;
            NtChannelStart(&dev);
            WaitInit(&wait, &stack, &file, RDCHCTL_WHEEL_WAIT, data, 0, sizeof(data));
            NtChannelIoctl(&dev, &wait, FALSE);
            OsMouseInput(&event);
            Check(MotionCount == (ULONG)(v + h) &&
                  (!v || (Motion[0].ButtonFlags == MOUSE_WHEEL && (SHORT)Motion[0].ButtonData == 240)) &&
                  (!h || (Motion[v].ButtonFlags == MOUSE_HWHEEL && (SHORT)Motion[v].ButtonData == -360)),
                  "channel WheelMode delivers only supported class axes");
            Check(data[0] == cv && data[1] == ch &&
                  (cv || ch ? WheelIrp == NULL : WheelIrp == &wait),
                  "channel WheelMode sends only helper axes to the wait");
            NtChannelStop(&dev);
            if (WheelIrp == &wait) {
                NtChannelStart(&dev);
                NtChannelCleanup(&dev, &file);
                NtChannelStop(&dev);
            }
        }
    }
    memset(&Mou, 0, sizeof(Mou));
    WheelMode = 0;
    OsVersion = version;
    OsServicePack = pack;
}

static void MotionScale(void)
{
    DEVICE_OBJECT dev = { 0 };
    USB_MOUSE_EVENT event = { 0 };
    LONG rem = -5000;

    MouSpeed = 10;
    Check(MouseScale(10000, 100, &rem) == 999 && rem == 5000,
          "scale opposite carry truncates the complete result");
    Check(MouseScale(-10000, 100, &rem) == -999 && rem == -5000,
          "scale negative motion truncates toward zero");
    MouSpeed = 1000;
    rem = 0;
    Check(MouseScale(150000, 200, &rem) == 3000000 && rem == 0,
          "scale large input whose output fits remains exact");
    Check(MouseScale(MAXLONG, 200, &rem) == MAXLONG && rem == 0,
          "scale positive overflow saturates and clears carry");
    Check(MouseScale(MINLONG, 200, &rem) == MINLONG && rem == 0,
          "scale negative overflow saturates and clears carry");

    Mou.Service = MotionClass;
    Mou.ClassDevice = &dev;
    Mou.Enabled = 1;
    MouSpeed = 100;
    MouAccel = 1;
    event.X = MINLONG;
    event.Y = MAXLONG;
    MotionCount = 0;
    OsMouseInput(&event);
    Check(MotionCount == 1 && Motion[0].LastX == MINLONG && Motion[0].LastY == MAXLONG,
          "scale accelerated gain handles extreme axis magnitudes");
    event.X = MAXLONG;
    event.Y = 5;
    OsMouseInput(&event);
    Check(Motion[0].LastX == MAXLONG && Motion[0].LastY == 10,
          "scale gain saturates for a sum above LONG range");
    memset(&Mou, 0, sizeof(Mou));
    MouSpeed = -1;
}

int __cdecl main(int argc, char **argv)
{
    KEYBOARD_INDICATOR_PARAMETERS leds;
#ifdef USB_WDM
    const char *name = argc > 1 ? argv[1] : "Vista";
    unsigned i;

    for (i = 0; i < sizeof(Versions) / sizeof(Versions[0]); i++)
        if (strcmp(name, Versions[i].Name) == 0)
            break;
    if (i == sizeof(Versions) / sizeof(Versions[0]))
        return 2;
    Version = Versions[i].Major;
    MinorVersion = Versions[i].Minor;
#else
    (void)argc;
    (void)argv;
#endif

    {
        const ULONG kbd[] = { IOCTL_INTERNAL_KEYBOARD_CONNECT, IOCTL_INTERNAL_KEYBOARD_ENABLE,
                              IOCTL_INTERNAL_KEYBOARD_DISABLE, IOCTL_INTERNAL_KEYBOARD_DISCONNECT };
        const ULONG mou[] = { IOCTL_INTERNAL_MOUSE_CONNECT, IOCTL_INTERNAL_MOUSE_ENABLE,
                              IOCTL_INTERNAL_MOUSE_DISABLE, IOCTL_INTERNAL_MOUSE_DISCONNECT };

        InternalIoctls(EXT_KBD, &Kbd, kbd);
        InternalIoctls(EXT_MOUSE, &Mou, mou);
    }


    NtInputRegisterOps(NULL);
    SetKeyboard();
    Mouse(MOUSE_I8042_HARDWARE, 3);
    Check(Trace == 0, "NULL table has no callbacks");
    Check(Ioctl(EXT_KBD, IOCTL_KEYBOARD_QUERY_INDICATORS, &leds, sizeof(leds)) == STATUS_SUCCESS &&
          leds.LedFlags == 3, "LED settings remain queryable without a backend");

    NtInputRegisterOps(&Both);
    SetKeyboard();
    Check(Trace == 1234 && Led == 3 && Delay == 750 && Rate == 25, "HID then PS/2 with the IOCTL values");
    Trace = 0;
#ifdef USB_WDM
    Mouse(WHEELMOUSE_I8042_HARDWARE, 5);
    Check(Trace == 5678, "WDM asks PS/2 before HID for extra buttons");
    Trace = 0;
    Ps2Buttons = 5;
    HidWheel = TRUE;
    Mouse(WHEELMOUSE_I8042_HARDWARE, 5);
    Check(Trace == 57, "WDM short-circuits wheel and button queries");
#else
    Mouse(WHEELMOUSE_I8042_HARDWARE, 3);
    Check(Trace == 56, "legacy asks HID before PS/2 for a wheel");
    Trace = 0;
    Version = 3;
    OsVersion = 0;
    Mouse(MOUSE_I8042_HARDWARE, 3);
    Check(Trace == 56, "NT 3.x hides detected wheel");
    Version = 4;
    OsVersion = 0;
#endif
    Trace = 0;
    HidWheel = FALSE;
    NtInputRegisterOps(&HidOnly);
    SetKeyboard();
#ifdef USB_WDM
    Mouse(MOUSE_I8042_HARDWARE, 5);
    Check(Trace == 1358, "WDM skips all absent PS/2 operations");
#else
    Mouse(MOUSE_I8042_HARDWARE, 3);
    Check(Trace == 135, "legacy skips all absent PS/2 operations");
#endif
    NtInputRegisterOps(NULL);
    Mouse(MOUSE_I8042_HARDWARE, 3);

#ifdef USB_WDM
    SeparatePorts(Versions[i].Supported);
#ifdef RDC_WDM_PINCH
    PinchPort();
    PhysicalPinchCtrl();
#endif
#endif

    Channel();
#ifdef USB_WDM
    {
        IRP request = {0};
        ULONG console, epoch, handoff;

        OsVersion = 0x500;
        SharedData[0x2d8 / sizeof(ULONG)] = 7;
        epoch = NtStatusConsoleEpoch(&console);
        Check(!console && NtStatusCallerActive(&request, console),
              "Status uses session zero on Windows 2000");
        OsVersion = 0x501;
        handoff = NtStatusConsoleEpoch(&console);
        Check(console == 7 && handoff != epoch && !NtStatusCallerActive(&request, console),
              "Status tracks the XP console and rejects the old requester");
        RequestSession = 7;
        Check(NtStatusCallerActive(&request, console) && NtStatusConsoleEpoch(NULL) == handoff,
              "Status admits the new console without advancing a stable epoch");
        SharedData[0x2d8 / sizeof(ULONG)] = RequestSession = (ULONG)-1;
        Check(NtStatusConsoleEpoch(&console) != handoff && !NtStatusCallerActive(&request, console),
              "Status withholds activity when no console is attached");
        SharedData[0x2d8 / sizeof(ULONG)] = RequestSession = 0;
        Check(NtStatusConsoleEpoch(NULL) != epoch, "return to session zero has a new epoch");

        OsVersion = 0x600;
        NtStatusStart((PDRIVER_OBJECT)1);
        Check(!SessionLookups, "Status uses only sampling before Windows 7");
        OsVersion = 0x601;
        MissingSessionExport = TRUE;
        NtStatusStart((PDRIVER_OBJECT)1);
        Check(!NtStatusCallerActive(&request, 0), "Status withholds with a missing Windows 7 export");
        MissingSessionExport = FALSE;
        FailSessionRegistration = TRUE;
        Check(!NtStatusCallerActive(&request, 0), "Status withholds when Windows 7 registration fails");
        FailSessionRegistration = FALSE;
        Check(NtStatusCallerActive(&request, 0) && TestSessionCallback,
              "Status retries Windows 7 registration on the next request");
        NtStatusStop();
        SessionUnregisters = 0;
        NtStatusStart((PDRIVER_OBJECT)1);
        Check(TestSessionCallback != NULL, "Status registers a Windows 7 session callback");
        if (TestSessionCallback) {
            RDC_SESSION_CONNECT connect = {0, TRUE};

            epoch = NtStatusConsoleEpoch(NULL);
            LocalSession = TRUE;
            TestSessionCallback((PVOID)3, (PVOID)1, RDC_SESSION_DISCONNECTED, NULL, NULL, 0);
            handoff = NtStatusConsoleEpoch(NULL);
            Check(handoff != epoch, "Status disconnect advances the epoch before a new console sample");
            TestSessionCallback((PVOID)3, (PVOID)1, RDC_SESSION_CONNECTED, NULL, &connect, sizeof(connect));
            epoch = NtStatusConsoleEpoch(NULL);
            Check(epoch != handoff, "Status connect with the same ID advances the epoch");
            LocalSession = connect.LocalSession = FALSE;
            NotifiedSession = connect.SessionId = 8;
            TestSessionCallback((PVOID)3, (PVOID)1, RDC_SESSION_CONNECTED, NULL, &connect, sizeof(connect));
            TestSessionCallback((PVOID)3, (PVOID)1, RDC_SESSION_DISCONNECTED, NULL, NULL, 0);
            Check(NtStatusConsoleEpoch(NULL) == epoch, "Status ignores remote session transitions");
        }
        NtStatusStop();
        Check(!TestSessionCallback && SessionUnregisters == 1, "Status unregisters on stop");
    }
#else
    {
        static const WCHAR terminal[] = L"Enterprise\0Terminal Server\0";
        static const WCHAR mixed[] = L"tErMiNaL sErVeR\0";
        static const WCHAR nearMatch[] = L"Terminal Server Extra\0";
        static const WCHAR enterprise[] = L"Enterprise\0";
        static const WCHAR premature[] = L"\0Terminal Server\0";
        static const WCHAR empty[] = L"";
        static const WCHAR padded[] = L"Enterprise\0\0";
        static const WCHAR single[] = L"Enterprise";
        IRP request = {0};

        OsVersion = 0x400;
        ProductSuite = terminal;
        ProductSuiteBytes = sizeof(terminal);
        NtStatusStart(NULL);
        Check(!NtStatusCallerActive(&request, 0) && !NtStatusCallerActive(&request, 7) &&
              ProductReads == 1, "TSE withholds every caller after one ProductSuite read");
        ProductSuite = mixed;
        ProductSuiteBytes = sizeof(mixed);
        NtStatusStart(NULL);
        Check(!NtStatusCallerActive(&request, 0), "ProductSuite matches mixed-case Terminal Server");
        ProductSuite = nearMatch;
        ProductSuiteBytes = sizeof(nearMatch);
        NtStatusStart(NULL);
        Check(NtStatusCallerActive(&request, 0), "ProductSuite requires a whole entry match");
        ProductSuite = enterprise;
        ProductSuiteBytes = sizeof(enterprise);
        NtStatusStart(NULL);
        Check(NtStatusCallerActive(&request, 0), "NT without the Terminal Server suite admits activity");
        ProductOpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
        NtStatusStart(NULL);
        Check(NtStatusCallerActive(&request, 0) && ProductReads == 4,
              "ProductSuite admits NT 4.0 when ProductOptions is absent");
        ProductOpenStatus = STATUS_OBJECT_PATH_NOT_FOUND;
        NtStatusStart(NULL);
        Check(NtStatusCallerActive(&request, 0) && ProductReads == 4,
              "ProductSuite admits NT 4.0 when the ProductOptions path is absent");
        ProductOpenStatus = STATUS_SUCCESS;
        ProductQueryStatus = STATUS_ACCESS_DENIED;
        NtStatusStart(NULL);
        Check(!NtStatusCallerActive(&request, 0), "ProductSuite withholds an unreadable value");
        ProductQueryStatus = STATUS_OBJECT_NAME_NOT_FOUND;
        NtStatusStart(NULL);
        Check(NtStatusCallerActive(&request, 0), "ProductSuite admits NT 4.0 when the value is absent");
        ProductQueryStatus = STATUS_SUCCESS;
        ProductSuiteBytes = 0;
        NtStatusStart(NULL);
        Check(NtStatusCallerActive(&request, 0), "ProductSuite admits a zero-length multi-string");
        ProductSuiteType = REG_SZ;
        ProductSuiteBytes = sizeof(enterprise);
        NtStatusStart(NULL);
        Check(!NtStatusCallerActive(&request, 0), "ProductSuite rejects the wrong type");
        ProductSuiteType = REG_MULTI_SZ;
        ProductSuite = premature;
        ProductSuiteBytes = sizeof(premature);
        NtStatusStart(NULL);
        Check(!NtStatusCallerActive(&request, 0), "ProductSuite rejects data after its terminator");
        ProductSuite = padded;
        ProductSuiteBytes = sizeof(padded) - 1;
        NtStatusStart(NULL);
        Check(!NtStatusCallerActive(&request, 0), "ProductSuite rejects an odd byte length");
        ProductSuite = single;
        ProductSuiteBytes = sizeof(single);
        NtStatusStart(NULL);
        Check(!NtStatusCallerActive(&request, 0), "ProductSuite requires a final empty string");
        ProductSuite = empty;
        ProductSuiteBytes = sizeof(empty);
        NtStatusStart(NULL);
        Check(NtStatusCallerActive(&request, 0), "ProductSuite accepts the empty list");
    }
#endif
    WheelRoutes();
    MotionScale();
#ifndef USB_WDM
    LegacyPhysicalCtrl();
    LegacyPinch();
    {
        /* Record 0011 section 7.6.9: a mouse-only port set leaves Kbdclass alone. */
        DRIVER_OBJECT drv;
        memset(&drv, 0, sizeof(drv));
        DisableKeyboard = 1;
        NtInputCreatePorts(&drv, TRUE);
        Check(ClassKeys[0] == 0 && ClassWrites[0] == 0 && ClassWrites[1] == 1,
              "class DisableKeyboard leaves Kbdclass untouched");
        DisableKeyboard = 0;
        ClassKeys[0] = ClassKeys[1] = ClassWrites[0] = ClassWrites[1] = 0;
        NtInputCreatePorts(&drv, TRUE);
        Check(ClassWrites[0] == 1 && ClassWrites[1] == 1, "class keyboard port sets both classes");
    }
#endif
    CaptureLoss();
    Check(!CancelHeld, "channel leaves cancel lock free");
    Check(!LockErrors && HeldLock == NULL && TestIrql == PASSIVE_LEVEL,
          "pinch keyboard callbacks leave the connection lock and IRQL balanced");
    printf("RESULT tinputops %s (%d checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
