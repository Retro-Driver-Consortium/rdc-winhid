/*
 * ntinput.c - keyboard and pointer port devices for kbdclass/mouclass.
 *
 * The wheel and button channel comes from the arrived WINUSB 1.4 code
 * and is served by the image's RDCHMON control device (record 0009).
 *
 * Departure from WINUSB 1.4: NtInputCreate returns a failure when a port
 * cannot be created (the arrived code discarded it), so the host can leave
 * the i8042 to i8042prt instead of taking it over with no port to reach.
 */

#include "ntdrv.h"
#include "platimg.h"
#include "ptp.h"
#include "rdchctl_nt.h"
#include "rdchset.h"
#include "rdchsetrd.h"
#include "../win32/rdchmon/rdchmon_ioctl.h"

#include "rdcpinch.h"

#ifdef RDC_NT_SERIAL
#include "rdctser.h"
#endif

#define KBD_PORT_BASE L"\\Device\\KeyboardPort"
#define MOU_PORT_BASE L"\\Device\\PointerPort"

typedef NT_PORT_STATE PORT_STATE;
typedef NT_CLASS_SERVICE CLASS_SERVICE;

static const NT_INPUT_OPS NoOps = { 0 };
static const NT_INPUT_OPS *InputOps = &NoOps;

void NtInputRegisterOps(const NT_INPUT_OPS *Ops)
{
    InputOps = Ops != NULL ? Ops : &NoOps;
}

static PORT_STATE Kbd;
#ifndef USB_WDM
static RDC_CTRL_STATE LegacyCtrl;
#endif
static PORT_STATE Mou;
#define LENT_TRIES      40              /* searches for it, one per key at most once a second */
static PORT_STATE Lent;                 /* the class driver of another keyboard port (below) */
static volatile LONG LentWanted;
static ULONG LentTries;
static ULONG LentLastTry;
static BOOLEAN SetupChecked;
static BOOLEAN InTextSetup;
static PDRIVER_OBJECT InputDriver;
static KSPIN_LOCK InputLock;
static KEYBOARD_TYPEMATIC_PARAMETERS Typematic = { 0, 30, 500 };
static KEYBOARD_INDICATOR_PARAMETERS Indicators = { 0, 0 };

#define USB_WHEEL_DELTA 120
#ifndef MOUSE_HWHEEL
#define MOUSE_HWHEEL 0x0800             /* WDK 7.1 ntddmou.h, mouse button flags */
#endif
static ULONG OsServicePack;
static ULONG OsVersion;                 /* major << 8 | minor */
static ULONG NtOsVersion(void);
static BOOLEAN WheelMessages(void);

static void MakeName(WCHAR *Buf, const WCHAR *Base, ULONG N)
{
    WCHAR digits[12];
    int n = 0;
    int i = 0;

    while (*Base) {
        Buf[i++] = *Base++;
    }
    do {
        digits[n++] = (WCHAR)(L'0' + N % 10);
        N /= 10;
    } while (N != 0);
    while (n > 0) {
        Buf[i++] = digits[--n];
    }
    Buf[i] = 0;
}

#ifndef USB_WDM
static NTSTATUS CreatePort(PDRIVER_OBJECT Drv, PORT_STATE *P, ULONG Kind, const WCHAR *Base,
                           const WCHAR *MapKey, DEVICE_TYPE Type)
{
    WCHAR name[64];
    UNICODE_STRING uname;
    NT_EXT *ext;
    NTSTATUS st = STATUS_UNSUCCESSFUL;
    ULONG len;
    ULONG n;

    /* like the port drivers of NT, take the first free \Device\xxxPortN */
    for (n = 0; n < 8; n++) {
        MakeName(name, Base, n);
        RtlInitUnicodeString(&uname, name);
        st = IoCreateDevice(Drv, sizeof(NT_EXT), &uname, Type, 0, FALSE, &P->Device);
        if (NT_SUCCESS(st)) {
            break;
        }
    }
    if (!NT_SUCCESS(st)) {
        UsbLog(LOG_ERR, "cannot create input port device (%x)\n", st);
        return st;
    }
    P->Number = n;
    ext = (NT_EXT *)P->Device->DeviceExtension;
    ext->Kind = Kind;
    ext->Number = P->Number;
    ext->Self = P->Device;
    P->Device->Flags |= DO_BUFFERED_IO;
    P->Device->Flags &= ~DO_DEVICE_INITIALIZING;

    len = NtRegistryPath.Length + sizeof(WCHAR);
    st = RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, (PWSTR)MapKey, name, REG_SZ, NtRegistryPath.Buffer, len);
    if (!NT_SUCCESS(st)) {
        /* the class driver finds the port only through DEVICEMAP; a port it
           cannot find would be dead, so the unpublished device is deleted */
        UsbLog(LOG_ERR, "cannot publish input port (%x)\n", st);
        IoDeleteDevice(P->Device);
        P->Device = NULL;
        return st;
    }
    return STATUS_SUCCESS;
}

/* kbdclass and mouclass must serve more than one port (the PS/2 one and ours) into
   KeyboardClass0 / PointerClass0, the devices the window system reads.  usbinst sets
   it; a system that text-mode setup installed the driver on has never seen usbinst, so
   the driver sets it itself.  Both class drivers start after platnt.sys (groups Keyboard
   Class / Pointer Class), so it counts from this boot on. */
static void ClassParams(BOOLEAN Keyboard)
{
    static const WCHAR *keys[] = { L"Kbdclass\\Parameters", L"Mouclass\\Parameters" };
    static const WCHAR *full[] = { L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Kbdclass\\Parameters",
                                   L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Mouclass\\Parameters" };
    ULONG one = 1, v;
    int i;

    for (i = Keyboard ? 0 : 1; i < 2; i++) {
        v = 0;
        if (NtQueryDword(full[i], L"ConnectMultiplePorts", &v) && v == 1) {
            continue;
        }
        RtlCreateRegistryKey(RTL_REGISTRY_SERVICES, (PWSTR)keys[i]);
        if (NT_SUCCESS(RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, (PWSTR)keys[i], L"ConnectMultiplePorts",
                                             REG_DWORD, &one, sizeof(one)))) {
            UsbLog(LOG_INFO, "%s: ConnectMultiplePorts set to 1 (was %u)\n", i ? "mouclass" : "kbdclass", v);
        }
    }
}
#endif

#ifdef USB_WDM
static PORT_STATE *PortFor(PDEVICE_OBJECT Dev, PORT_STATE *Default)
{
    NT_EXT *ext = Dev != NULL ? (NT_EXT *)Dev->DeviceExtension : NULL;

    return ext != NULL && ext->InputPort != NULL ? ext->InputPort : Default;
}

#endif

static PKSPIN_LOCK PortLock(PORT_STATE *Port)
{
#ifdef USB_WDM
    if (Port != &Kbd && Port != &Mou && Port != &Lent)
        return &Port->Lock;
#else
    (void)Port;
#endif
    return &InputLock;
}

static RDC_CTRL_STATE *PortCtrlState(PORT_STATE *Port, PDEVICE_OBJECT Dev)
{
#ifdef RDC_WDM_PINCH
    return Port != &Kbd ? &RdcPinchOf(Dev)->Ctrl : NULL;
#elif !defined(USB_WDM)
    (void)Dev;
    return Port == &Kbd ? &LegacyCtrl : NULL;
#else
    (void)Port;
    (void)Dev;
    return NULL;
#endif
}

static BOOLEAN SyncPortCtrl(PORT_STATE *Port, RDC_CTRL_STATE *Pinch)
{
    BOOLEAN down = (BOOLEAN)(Pinch->PhysicalDown || Pinch->SyntheticDown);
    BOOLEAN sent;

    if (down && Pinch->BreakPending) return FALSE;
    sent = NtInputSendCtrl(Port->Service, Port->ClassDevice, down, &Pinch->Down);
    Pinch->BreakPending = (BOOLEAN)(!down && !sent);
    return sent;
}

static void RetryPortBreak(PORT_STATE *Port, RDC_CTRL_STATE *Pinch)
{
    if (Pinch->BreakPending &&
        NtInputSendCtrl(Port->Service, Port->ClassDevice, FALSE, &Pinch->Down))
        Pinch->BreakPending = FALSE;
}

static BOOLEAN PortCtrl(PORT_STATE *Port, RDC_CTRL_STATE *Pinch, BOOLEAN Down)
{
    if (Down && Pinch->BreakPending) return FALSE;
    Pinch->SyntheticDown = Down;
    if (!Down && Pinch->PhysicalDown) {
        RetryPortBreak(Port, Pinch);
        return (BOOLEAN)!Pinch->BreakPending;
    }
    if (SyncPortCtrl(Port, Pinch)) return TRUE;
    Pinch->SyntheticDown = FALSE;
    return FALSE;
}

static BOOLEAN PortCtrlOwed(PORT_STATE *Port, RDC_CTRL_STATE *Pinch)
{
    return (BOOLEAN)(Port->Service != NULL && Port->ClassDevice != NULL &&
                     (Pinch->BreakPending ||
                      (Pinch->PhysicalDown && !Pinch->Down && Port->Enabled > 0)));
}

static void RetryPortCtrl(PORT_STATE *Port, RDC_CTRL_STATE *Pinch)
{
    RetryPortBreak(Port, Pinch);
    if (Pinch->PhysicalDown && !Pinch->Down && Port->Enabled > 0)
        SyncPortCtrl(Port, Pinch);
}

#ifdef USB_WDM
void NtInputInitPort(PDEVICE_OBJECT Dev, NT_PORT_STATE *Port)
{
    NT_EXT *ext = (NT_EXT *)Dev->DeviceExtension;

    NtOsVersion();                      /* resolve the export at PASSIVE_LEVEL */
    KeInitializeSpinLock(&Port->Lock);
    Port->Device = Dev;
    Port->Typematic = Typematic;
    Port->Indicators = Indicators;
    ext->InputPort = Port;
}
#endif

static void MouseLeaves(PORT_STATE *Port);

/* An old WDM stack's removal must not disconnect a replacement stack. */
static void DisconnectPort(PORT_STATE *Port, ULONG Kind, PDEVICE_OBJECT Dev)
{
    PKSPIN_LOCK lock = PortLock(Port);
    KIRQL old;
    BOOLEAN done = FALSE;

    KeAcquireSpinLock(lock, &old);
    if (Port->Owner == Dev || Port->Owner == NULL) {
        RDC_CTRL_STATE *pinch = Kind == EXT_KBD ? PortCtrlState(Port, Dev) : NULL;

        if (pinch != NULL) {
            BOOLEAN gone = FALSE;
#ifdef RDC_WDM_PINCH
            gone = ((WDM_EXT *)Dev->DeviceExtension)->Gone;
#endif
            if (gone) pinch->PhysicalDown = FALSE;
            if (!PortCtrl(Port, pinch, FALSE) && gone) {
                pinch->Down = pinch->BreakPending = FALSE;
            }
        }
        Port->Service = NULL;
        Port->ClassDevice = NULL;
        InterlockedExchange(&Port->Enabled, 0);
        Port->Owner = NULL;
        if (Kind != EXT_KBD) MouseLeaves(Port);
        done = TRUE;
    }
    KeReleaseSpinLock(lock, old);
    UsbLog(LOG_DBG, "%s class driver %s\n", (Kind == EXT_KBD) ? "keyboard" : "pointer",
           done ? "disconnected" : "of an old device stack gone");
}

static void EnablePort(PORT_STATE *Port, ULONG Kind, BOOLEAN Enable, PDEVICE_OBJECT Dev)
{
    PKSPIN_LOCK lock = PortLock(Port);
    KIRQL old;
    BOOLEAN wake = FALSE;

    KeAcquireSpinLock(lock, &old);
    if (Port->Owner == NULL || Port->Owner == Dev) {
        RDC_CTRL_STATE *pinch = Kind == EXT_KBD ? PortCtrlState(Port, Dev) : NULL;

        if (Enable)
            InterlockedIncrement(&Port->Enabled);
        else if (Port->Enabled > 0) {
            if (Port->Enabled == 1 && pinch != NULL)
                PortCtrl(Port, pinch, FALSE);
            InterlockedDecrement(&Port->Enabled);
        }
        if (pinch != NULL) wake = PortCtrlOwed(Port, pinch);
    }
    KeReleaseSpinLock(lock, old);
    if (wake) OsWakeWorker();
    UsbLog(LOG_DBG, "%s port %s\n", (Kind == EXT_KBD) ? "keyboard" : "pointer", Enable ? "opened" : "closed");
}

#ifdef USB_WDM
void NtInputDisconnect(ULONG Kind, PDEVICE_OBJECT Dev)
{
    DisconnectPort(PortFor(Dev, Kind == EXT_KBD ? &Kbd : &Mou), Kind, Dev);
}

void NtInputEnable(ULONG Kind, BOOLEAN Enable, PDEVICE_OBJECT Dev)
{
    EnablePort(PortFor(Dev, Kind == EXT_KBD ? &Kbd : &Mou), Kind, Enable, Dev);
}
#endif

NTSTATUS NtInputCreatePorts(PDRIVER_OBJECT Drv, BOOLEAN Keyboard)
{
    NTSTATUS st = STATUS_SUCCESS;

    KeInitializeSpinLock(&InputLock);
    InputDriver = Drv;
#ifndef USB_WDM
    NtOsVersion();                          /* at PASSIVE_LEVEL, before the first event */
#endif

#ifndef USB_WDM
    /* DisableKeyboard decides before any class setting: a mouse-only driver
       never writes Kbdclass ConnectMultiplePorts, so NT 3.1 keeps its single
       keyboard stream (record 0011 section 7.6.9). */
    if (Keyboard && OsGetConfig("DisableKeyboard", 0)) {
        Keyboard = FALSE;
    }
    ClassParams(Keyboard);
    /* Windows 2000 / XP: the keyboard and the mouse are devices of the platnt bus (wdmbus.c) */
    if (Keyboard) {
        st = CreatePort(Drv, &Kbd, EXT_KBD, KBD_PORT_BASE, L"KEYBOARDPORT", FILE_DEVICE_8042_PORT);
    }
    if (!OsGetConfig("DisableMouse", 0)) {
        NTSTATUS mst = CreatePort(Drv, &Mou, EXT_MOUSE, MOU_PORT_BASE, L"POINTERPORT", FILE_DEVICE_8042_PORT);
        if (NT_SUCCESS(st)) {
            st = mst;                       /* keep the first failure */
        }
    }
#else
    (void)Keyboard;
#endif
    UsbLog(LOG_INFO, "keyboard port %u, pointer port %u\n", Kbd.Number, Mou.Number);
    return st;
}

NTSTATUS NtInputCreate(PDRIVER_OBJECT Drv)
{
    return NtInputCreatePorts(Drv, TRUE);
}

#ifdef RDC_NT_SERIAL
static void DeletePort(PORT_STATE *Port, const WCHAR *Base, const WCHAR *MapKey)
{
    WCHAR name[64];

    if (Port->Device == NULL) return;
    MakeName(name, Base, Port->Number);
    RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, (PWSTR)MapKey, name);
    IoDeleteDevice(Port->Device);
    Port->Device = NULL;
}

void NtSerialDeletePorts(void)
{
    DeletePort(&Mou, MOU_PORT_BASE, L"POINTERPORT");
    DeletePort(&Kbd, KBD_PORT_BASE, L"KEYBOARDPORT");
}
#endif

#ifndef USB_WDM
BOOLEAN NtInputAttached(BOOLEAN Keyboard)
{
    const PORT_STATE *port = Keyboard ? &Kbd : &Mou;
    KIRQL old;
    BOOLEAN attached;

    KeAcquireSpinLock(&InputLock, &old);
    attached = (BOOLEAN)(port->Service != NULL && port->ClassDevice != NULL);
    KeReleaseSpinLock(&InputLock, old);
    return attached;
}
#endif

BOOLEAN NtInputPointerReady(void)
{
    KIRQL old;
    BOOLEAN ready;

    KeAcquireSpinLock(&InputLock, &old);
    ready = (BOOLEAN)(Mou.Service != NULL && Mou.ClassDevice != NULL && Mou.Enabled > 0);
    KeReleaseSpinLock(&InputLock, old);
    return ready;
}

/* the port devices live as long as the driver; platnt is never unloaded, so
   there is no counterpart that would delete them */

/* ------------------------------------------------------------------ */
/* Data delivery (DISPATCH_LEVEL or below)                              */
/* ------------------------------------------------------------------ */

/* Returns the number of packets the class took. */
static ULONG Deliver(PORT_STATE *P, PVOID Start, PVOID End)
{
    KIRQL old = 0;
    BOOLEAN raised = FALSE;
    ULONG consumed = 0;
    CLASS_SERVICE svc;
    PDEVICE_OBJECT cls;
#ifdef USB_WDM
    BOOLEAN pin = P->Device != NULL && P != &Kbd && P != &Mou;

    if (pin)
        KeAcquireSpinLock(&P->Lock, &old);
#endif
    svc = P->Service;
    cls = svc != NULL && P->Enabled > 0 ? P->ClassDevice : NULL;
#ifdef USB_WDM
    if (pin) {
        if (cls != NULL)
            ObReferenceObject(cls);
        KeReleaseSpinLock(&P->Lock, old);
    }
#endif
    if (cls == NULL)
        return 0;
    if (KeGetCurrentIrql() < DISPATCH_LEVEL) {
        KeRaiseIrql(DISPATCH_LEVEL, &old);
        raised = TRUE;
    }
    svc(cls, Start, End, &consumed);
    if (raised)
        KeLowerIrql(old);
#ifdef USB_WDM
    if (pin)
        ObDereferenceObject(cls);
#endif
    return consumed;
}

static BOOLEAN KbdUsesLent(void)
{
    return (BOOLEAN)(Lent.Service != NULL && (InTextSetup || Kbd.Service == NULL));
}

/* Only Left Ctrl goes to the class under the connection lock, because the
   keyboard and a pinch share it. One caller delivers a port's keys in order. */
static void KbdInput(PORT_STATE *Port, RDC_CTRL_STATE *Pinch,
                     const USB_KEY_EVENT *Events, ULONG Count)
{
    KEYBOARD_INPUT_DATA data[48];
    ULONG i, first = 0;
    PKSPIN_LOCK lock = PortLock(Port);
    KIRQL old;
    BOOLEAN wake = FALSE, blocked = FALSE;

    if (Count > 48) Count = 48;
    for (i = 0; i < Count; i++) {
        data[i].UnitId = 0;
        data[i].MakeCode = Events[i].MakeCode;
        data[i].Flags = Events[i].Flags;
        data[i].Reserved = 0;
        data[i].ExtraInformation = 0;
    }

    if (Port == &Kbd) {
        KeAcquireSpinLock(lock, &old);
        /* text-mode setup reads the keyboard it started with: the lent class device goes first there */
        if (KbdUsesLent()) {
            Port = &Lent;
            Pinch = NULL;
        } else if (Lent.Service == NULL && (Kbd.Service == NULL || !SetupChecked || InTextSetup) &&
                   !LentWanted && LentTries < LENT_TRIES) {
            /* (text-mode setup: also when kbdclass is on our port - setup reads the keyboard it
               started with; a search that came too early is tried again with the next key) */
            LentWanted = 1;                     /* the worker looks for a class driver (NtInputService) */
            wake = TRUE;
        }
        KeReleaseSpinLock(lock, old);
    }
    if (Pinch != NULL) {
        for (i = 0; i < Count; i++) {
            if (Events[i].MakeCode != 0x1D ||
                (Events[i].Flags != KEY_MAKE && Events[i].Flags != KEY_BREAK))
                continue;
            if (!blocked && i != first && Port->Enabled > 0)
                blocked = (BOOLEAN)(Deliver(Port, data + first, data + i) != i - first);
            KeAcquireSpinLock(lock, &old);
            Pinch->PhysicalDown = (BOOLEAN)(Events[i].Flags == KEY_MAKE);
            if (!blocked && (Port->Enabled > 0 || !Pinch->PhysicalDown))
                blocked = (BOOLEAN)!SyncPortCtrl(Port, Pinch);
            else if (!Pinch->PhysicalDown && !Pinch->SyntheticDown && Pinch->Down)
                Pinch->BreakPending = TRUE;
            if (PortCtrlOwed(Port, Pinch)) wake = TRUE;
            KeReleaseSpinLock(lock, old);
            first = i + 1;
        }
    }
    /* As with one class packet batch, a declined packet stops the suffix. */
    if (!blocked && first != Count)
        Deliver(Port, data + first, data + Count);
    if (wake) OsWakeWorker();
}

#ifdef RDC_WDM_PINCH
BOOLEAN NtInputPortPinch(PDEVICE_OBJECT Dev, const USB_KEY_EVENT *Event)
{
    PORT_STATE *port = PortFor(Dev, NULL);
    RDC_PINCH_PORT *pinch;
    KIRQL old;
    BOOLEAN ready, wake;

    if (port == NULL) return FALSE;
    if (Event != NULL && (Event->MakeCode != 0x1D ||
        (Event->Flags != KEY_MAKE && Event->Flags != KEY_BREAK))) return FALSE;
    pinch = RdcPinchOf(Dev);
    KeAcquireSpinLock(&port->Lock, &old);
    ready = (BOOLEAN)(port->Service != NULL && port->ClassDevice != NULL &&
                      !((WDM_EXT *)Dev->DeviceExtension)->Gone && !pinch->Ctrl.BreakPending &&
                      port->Enabled > 0 && !pinch->DevicePower.Sleeping && !pinch->SystemPower.Sleeping);
    if (Event != NULL && (ready || Event->Flags == KEY_BREAK))
        ready = PortCtrl(port, &pinch->Ctrl, (BOOLEAN)(Event->Flags == KEY_MAKE));
    wake = PortCtrlOwed(port, &pinch->Ctrl);
    KeReleaseSpinLock(&port->Lock, old);
    if (wake) OsWakeWorker();
    return ready;
}

void NtInputRetryPinchBreak(PDEVICE_OBJECT Dev)
{
    PORT_STATE *port = PortFor(Dev, NULL);
    RDC_PINCH_PORT *pinch;
    KIRQL old;

    if (port == NULL) return;
    pinch = RdcPinchOf(Dev);
    KeAcquireSpinLock(&port->Lock, &old);
    RetryPortCtrl(port, &pinch->Ctrl);
    KeReleaseSpinLock(&port->Lock, old);
}

/* These updates run with the WDM port's remove lock held. */
void NtInputPinchPowerStart(PDEVICE_OBJECT Dev, ULONG_PTR Request, BOOLEAN System, BOOLEAN Down)
{
    PORT_STATE *port = PortFor(Dev, NULL);
    RDC_PINCH_PORT *pinch = RdcPinchOf(Dev);
    RDC_PINCH_POWER *power = System ? &pinch->SystemPower : &pinch->DevicePower;
    KIRQL old;

    KeAcquireSpinLock(&port->Lock, &old);
    power->Request = Request;
    if (Down) {
        power->Previous = power->Sleeping;
        power->Sleeping = TRUE;
        PortCtrl(port, &pinch->Ctrl, FALSE);
    }
    KeReleaseSpinLock(&port->Lock, old);
}

void NtInputPinchPowerDone(PDEVICE_OBJECT Dev, ULONG_PTR Request, BOOLEAN System, BOOLEAN Down,
                           NTSTATUS Status)
{
    PORT_STATE *port = PortFor(Dev, NULL);
    RDC_PINCH_PORT *pinch = RdcPinchOf(Dev);
    RDC_PINCH_POWER *power = System ? &pinch->SystemPower : &pinch->DevicePower;
    KIRQL old;

    KeAcquireSpinLock(&port->Lock, &old);
    if (power->Request == Request) {
        power->Request = 0;
        if (NT_SUCCESS(Status) && !Down)
            power->Sleeping = FALSE;
        else if (!NT_SUCCESS(Status) && Down)
            power->Sleeping = power->Previous;
    }
    KeReleaseSpinLock(&port->Lock, old);
}
#endif

#ifndef RDC_WDM_PINCH
BOOLEAN RdcLegacyPinchPath(void)
{
    return (BOOLEAN)(Kbd.Device != NULL && WheelMessages());
}

BOOLEAN RdcLegacyPinchKey(BOOLEAN Down)
{
    RDC_CTRL_STATE *pinch = PortCtrlState(&Kbd, NULL);
    BOOLEAN ready = FALSE, wake;
    KIRQL old;

    if (pinch == NULL) return FALSE;
    KeAcquireSpinLock(&InputLock, &old);
    if (!Down || (RdcLegacyPinchPath() && !KbdUsesLent() &&
                  Kbd.Service != NULL && Kbd.ClassDevice != NULL && Kbd.Enabled > 0)) {
        if (Down) RetryPortBreak(&Kbd, pinch);
        ready = PortCtrl(&Kbd, pinch, Down);
    }
    wake = PortCtrlOwed(&Kbd, pinch);
    KeReleaseSpinLock(&InputLock, old);
    if (wake) OsWakeWorker();
    return ready;
}
#endif

void OsKbdInput(const USB_KEY_EVENT *Events, ULONG Count)
{
    KbdInput(&Kbd, PortCtrlState(&Kbd, NULL), Events, Count);
}

#ifdef USB_WDM
void NtInputPortKbd(PDEVICE_OBJECT Dev, const USB_KEY_EVENT *Events, ULONG Count)
{
    PORT_STATE *port = PortFor(Dev, NULL);

    if (port != NULL)
        KbdInput(port, PortCtrlState(port, Dev), Events, Count);
}
#endif

/* ------------------------------------------------------------------ */
/* Keys for the class driver of another keyboard                        */
/* ------------------------------------------------------------------ */
/*
 * Text-mode setup of NT 3.x / 4.0 loads platnt.sys from the driver disk
 * (TXTSETUP.OEM) long after kbdclass, which connected to the ports there
 * were then and to no later one.  When a key comes and no class driver
 * listens to our keyboard port, the keys go to the class device of the PS/2
 * keyboard (i8042prt) - setup reads that one: its connect data (class device
 * object, class service callback, as kbdclass gave them in
 * IOCTL_INTERNAL_KEYBOARD_CONNECT) is in the port's device extension.  It is
 * recognised by what it points to: a keyboard class device of another driver,
 * and a callback inside that driver's image.  Windows 2000 / XP text-mode
 * setup: the same when kbdclass does not come onto our keyboard device.
 */
static BOOLEAN KernelPtr(const void *P, ULONG Size)
{
    return (BOOLEAN)(P != NULL && (LONG_PTR)P < 0 && ((ULONG_PTR)P & (sizeof(PVOID) - 1)) == 0 &&
                     MmIsAddressValid((PVOID)P) && MmIsAddressValid((PUCHAR)P + Size - 1));
}

/* the loaded image (MZ / PE header) that contains A, and its size */
static PUCHAR ImageOf(const void *A, ULONG *Size)
{
    PUCHAR p = (PUCHAR)((ULONG_PTR)A & ~(ULONG_PTR)0xFFF);
    int i;

    for (i = 0; i < 512 && (LONG_PTR)p < 0 && MmIsAddressValid(p); i++, p -= 0x1000) {
        ULONG e = *(ULONG *)(p + 0x3C);
        if (p[0] == 'M' && p[1] == 'Z' && e >= 0x40 && e < 0x1000 - 0x58 && *(ULONG *)(p + e) == 0x00004550) {
            *Size = *(ULONG *)(p + e + 0x50);   /* OptionalHeader.SizeOfImage, PE32 and PE32+ */
            return p;
        }
    }
    return NULL;
}

/* Class, Service: a CONNECT_DATA a keyboard class driver gave port device Port */
static BOOLEAN ClassConnect(PDEVICE_OBJECT Port, PDEVICE_OBJECT Class, PVOID Service)
{
    PDRIVER_OBJECT drv;
    PUCHAR base, rd;
    ULONG size = 0;

    if (Class == Port || !KernelPtr(Class, sizeof(DEVICE_OBJECT)) || Class->Type != IO_TYPE_DEVICE ||
        Class->DeviceType != FILE_DEVICE_KEYBOARD) {
        return FALSE;
    }
    drv = Class->DriverObject;
    if (!KernelPtr(drv, sizeof(DRIVER_OBJECT)) || drv->Type != IO_TYPE_DRIVER || drv == Port->DriverObject ||
        drv == InputDriver || (LONG_PTR)Service >= 0 || !MmIsAddressValid(Service)) {
        return FALSE;
    }
    base = ImageOf(Service, &size);
    rd = (PUCHAR)drv->MajorFunction[IRP_MJ_READ];
    return (BOOLEAN)(base != NULL && rd >= base && rd < base + size && (PUCHAR)Service < base + size);
}

static BOOLEAN ScanPort(PDEVICE_OBJECT D)
{
    PUCHAR ext, end;
    PVOID *p;

    if (D == NULL || D->DriverObject == InputDriver || D->DeviceExtension == NULL ||
        D->Size <= sizeof(DEVICE_OBJECT)) {
        return FALSE;
    }
    ext = (PUCHAR)D->DeviceExtension;
    end = (PUCHAR)D + D->Size;                  /* Size: the device object and its extension */
    if (ext + (D->Size - sizeof(DEVICE_OBJECT)) < end) {
        end = ext + (D->Size - sizeof(DEVICE_OBJECT));
    }
    if (ext < (PUCHAR)D || end > ext + 0x2000) {
        return FALSE;
    }
    for (p = (PVOID *)ext; (PUCHAR)(p + 2) <= end; p++) {
        if (ClassConnect(D, (PDEVICE_OBJECT)p[0], p[1])) {
            KIRQL old;
            KeAcquireSpinLock(&InputLock, &old);
#ifndef USB_WDM
            /* After setup takes the lent route, its keys cannot release our Ctrl. */
            if (InTextSetup || Kbd.Service == NULL) {
                LegacyCtrl.PhysicalDown = FALSE;
                PortCtrl(&Kbd, &LegacyCtrl, FALSE);
            }
#endif
            Lent.ClassDevice = (PDEVICE_OBJECT)p[0];
            Lent.Service = (CLASS_SERVICE)p[1];
            InterlockedExchange(&Lent.Enabled, 1);
            KeReleaseSpinLock(&InputLock, old);
            return TRUE;
        }
    }
    return FALSE;
}

static void FindLent(void)
{
    static const WCHAR *drivers[] = { L"\\Driver\\i8042prt", L"\\Driver\\kbdhid", NULL };
    PDEVICE_OBJECT d;
    WCHAR name[40];
    int i;

    for (i = 0; drivers[i] != NULL; i++) {
        PDRIVER_OBJECT drv = NtRefDriver(drivers[i], NULL);
        BOOLEAN found = FALSE;
        if (drv == NULL) {
            continue;
        }
        for (d = drv->DeviceObject; d != NULL && !found; d = d->NextDevice) {
            found = ScanPort(d);
        }
        ObDereferenceObject(drv);
        if (found) {
            return;
        }
    }
    /* NT 3.x: the keyboard ports by name */
    for (i = 0; i < 8; i++) {
        UNICODE_STRING u;
        PFILE_OBJECT fo = NULL;
        BOOLEAN found = FALSE;
        MakeName(name, L"\\Device\\KeyboardPort", (ULONG)i);
        RtlInitUnicodeString(&u, name);
        if (!NT_SUCCESS(IoGetDeviceObjectPointer(&u, FILE_READ_ATTRIBUTES, &fo, &d))) {
            continue;
        }
        if (d->DriverObject != InputDriver) {
            PDEVICE_OBJECT e;
            for (e = d->DriverObject->DeviceObject; e != NULL && !found; e = e->NextDevice) {
                found = ScanPort(e);
            }
        }
        ObDereferenceObject(fo);
        if (found) {
            return;
        }
    }
}

/* The worker also retries class input when no further packets arrive. */
void NtInputService(void)
{
    ULONG now = OsTimeMs();
    KIRQL old;
    BOOLEAN checkSetup;

    KeAcquireSpinLock(&InputLock, &old);
#ifndef USB_WDM
    RetryPortCtrl(&Kbd, &LegacyCtrl);
#endif
    if (!LentWanted || Lent.Service != NULL) {
        KeReleaseSpinLock(&InputLock, old);
        return;
    }
    checkSetup = (BOOLEAN)!SetupChecked;
    KeReleaseSpinLock(&InputLock, old);

    if (checkSetup) {
        PDRIVER_OBJECT s = NtRefDriver(L"\\Driver\\setupdd", NULL);
        KeAcquireSpinLock(&InputLock, &old);
        SetupChecked = TRUE;
        InTextSetup = (BOOLEAN)(s != NULL);
        KeReleaseSpinLock(&InputLock, old);
        if (s != NULL) ObDereferenceObject(s);
    }
    KeAcquireSpinLock(&InputLock, &old);
    if (Kbd.Service != NULL && !InTextSetup) {
        LentWanted = 0;                         /* kbdclass is on our port: the normal case */
        KeReleaseSpinLock(&InputLock, old);
        return;
    }
    KeReleaseSpinLock(&InputLock, old);
    if (LentTries != 0 && now - LentLastTry < 1000) {
        return;
    }
    KeAcquireSpinLock(&InputLock, &old);
    LentTries++;
    LentLastTry = now;
    KeReleaseSpinLock(&InputLock, old);
    /* The search is triggered by key input, so no outcome is logged. */
    FindLent();
    KeAcquireSpinLock(&InputLock, &old);
    LentWanted = 0;
    KeReleaseSpinLock(&InputLock, old);
}

/* ------------------------------------------------------------------ */
/* Pointer settings and delivery                                        */
/* ------------------------------------------------------------------ */

/* pointer settings for every mouse and touch pad (PS/2, I2C, SMBus): MouseSpeed (percent),
   MouseAccel (the driver's own acceleration, on top of Windows'), MouseInvertWheel, MouseSwapButtons
   (left / right, for the buttons only this driver sees: NT 3.x has no such setting for the second
   mouse it may not know) */
static ULONG MouSerial;
static LONG MouHeld;                    /* mice with a button down */
static LONG MouSpeed = -1, MouAccel, MouInvWheel, MouSwap, MouRemX, MouRemY;

BOOLEAN NtMouseInvertWheel(void)
{
    return (BOOLEAN)(RdcGetConfig(RDC_SET_MouseInvertWheel, 0) != 0);
}

static void MouseSettings(void)
{
    ULONG serial = RdcSetSerial;

    if (MouSpeed < 0 || serial != MouSerial) {
        LONG s;

        RDC_SET_READ(serial)
        s = (LONG)RdcGetConfig(RDC_SET_MouseSpeed, 100);
        MouAccel = (LONG)RdcGetConfig(RDC_SET_MouseAccel, 0);
        MouInvWheel = NtMouseInvertWheel();
        MouSwap = (LONG)RdcGetConfig(RDC_SET_MouseSwapButtons, 0);
        MouSpeed = s < 10 ? 10 : s > 1000 ? 1000 : s;
        RDC_SET_READ_END(serial);
        MouSerial = serial;
    }
}

#ifdef RDC_NT_STATUS
BOOLEAN NtMouseHeld(void)
{
    return (BOOLEAN)(MouHeld != 0);
}
#endif

typedef BOOLEAN (NTAPI *PS_GET_VERSION)(PULONG, PULONG, PULONG, PUNICODE_STRING);

static ULONG NtOsVersion(void)
{
    if (OsVersion == 0) {
        PS_GET_VERSION f = (PS_GET_VERSION)NtKernelExport("PsGetVersion");
        ULONG major = 3, minor = 10;        /* NT 3.1 has no PsGetVersion */
        if (f != NULL) {
            UNICODE_STRING csd;
            USHORT i;

            RtlZeroMemory(&csd, sizeof(csd));
            f(&major, &minor, NULL, &csd);
            for (i = 0; i < csd.Length / sizeof(WCHAR); i++) {
                WCHAR c = csd.Buffer[i];
                if (c >= L'0' && c <= L'9') {
                    OsServicePack = c - L'0';
                    break;
                }
            }
        }
        OsVersion = major <= 0xFF && minor <= 0xFF ? (major << 8) | minor : 0x30A;
    }
    return OsVersion;
}

/* NT 3.x's window manager turns unknown wheel flags into virtual keys.
   In Notepad they became keypad 2 and 8 and could hang the input thread. */
static BOOLEAN WheelMessages(void)
{
    return (BOOLEAN)(OsVersion > 0x400 || (OsVersion == 0x400 && OsServicePack >= 3));
}

#ifndef USB_WDM
static BOOLEAN OsHasWheel(void)
{
    NtOsVersion();
    return WheelMessages();
}
#else
static BOOLEAN OsHasWheel(void)
{
    return TRUE;
}
#endif

/* The cancel spin lock serializes ownership, both wait slots, and all
   accumulated input. Detached IRPs are always completed outside the lock. */
static PDEVICE_OBJECT ChannelDevice;
static PFILE_OBJECT ChannelOwner;
static ULONG ChannelSession;
static BOOLEAN ChannelZoom;
static PIRP WheelIrp, MouIrp;
static LONG WheelAccum, PanAccum, ZoomAccum;
static ULONG MouCap, MouQn, MouLastFetch;
static BOOLEAN MouLost;
static ULONG MouEpoch;
static RDC_MOUSE_ROUTE LegacyRoute;
static RDCHMON_MOUSE_EVENT MouQ[RDCHMON_MAX_EVENTS];

#ifdef USB_WDM
NTKERNELAPI NTSTATUS NTAPI IoGetRequestorSessionId(PIRP Irp, PULONG Session);
#endif

static ULONG ConsoleSession(void)
{
#ifdef USB_WDM
    /* WDK 7.1 ntddk.h asserts the field offset. The 2000 DDK predates it. */
    if (OsVersion >= 0x501)
        return *(volatile ULONG *)((PUCHAR)SharedUserData + 0x2d8);
#endif
    return 0;
}

#ifdef USB_WDM
#include "rdchsession.h"
static PDRIVER_OBJECT StatusDriver;
static BOOLEAN StatusNotificationsArmed(void);
static KSPIN_LOCK StatusConsoleLock;
static ULONG StatusSession;
static volatile ULONG StatusEpoch = 1;
#else
static BOOLEAN StatusWithholdAll;
#endif

ULONG NtStatusConsoleEpoch(PULONG Session)
{
#ifdef USB_WDM
    KIRQL old;
    ULONG session, epoch;

    KeAcquireSpinLock(&StatusConsoleLock, &old);
    session = ConsoleSession();
    if (session != StatusSession) {
        StatusSession = session;
        StatusEpoch = NextConsoleEpoch(StatusEpoch);
    }
    epoch = StatusEpoch;
    KeReleaseSpinLock(&StatusConsoleLock, old);
    if (Session) *Session = session;
    return epoch;
#else
    if (Session) *Session = 0;
    return 1;
#endif
}

#ifdef USB_WDM
ULONG NtStatusIsrEpoch(void)
{
    return StatusEpoch;
}
#endif

BOOLEAN NtStatusCallerActive(PIRP Irp, ULONG Console)
{
#ifdef USB_WDM
    ULONG session;

    return (BOOLEAN)(StatusNotificationsArmed() &&
                     NT_SUCCESS(IoGetRequestorSessionId(Irp, &session)) &&
                     session != (ULONG)-1 && session == Console);
#else
    (void)Irp;
    (void)Console;
    return !StatusWithholdAll;
#endif
}

#ifdef USB_WDM
static NTSTATUS NTAPI StatusSessionEvent(PVOID Session, PVOID Object, ULONG Event, PVOID Context,
                                        PVOID Payload, ULONG Length)
{
    KIRQL old;

    (void)Object;
    (void)Context;
    if (SessionAffectsConsole(Session, Event, Payload, Length, ConsoleSession())) {
        KeAcquireSpinLock(&StatusConsoleLock, &old);
        StatusEpoch = NextConsoleEpoch(StatusEpoch);
        KeReleaseSpinLock(&StatusConsoleLock, old);
    }
    return STATUS_SUCCESS;
}

/* The Status gate serializes retries after driver initialization. */
static BOOLEAN StatusNotificationsArmed(void)
{
    KIRQL old;

    if (OsVersion < 0x601 || SessionRegistration) return TRUE;
    if (!StatusDriver || !RegisterSessionNotifications(StatusDriver, StatusSessionEvent))
        return FALSE;
    /* A same-ID handoff may have happened while registration was unavailable. */
    KeAcquireSpinLock(&StatusConsoleLock, &old);
    StatusEpoch = NextConsoleEpoch(StatusEpoch);
    KeReleaseSpinLock(&StatusConsoleLock, old);
    return TRUE;
}

void NtStatusStop(void)
{
    UnregisterSessionNotifications();
    StatusDriver = NULL;
}
#else
#include "rdchproduct.h"
#endif

void NtStatusStart(PDRIVER_OBJECT Driver)
{
#ifdef USB_WDM
    StatusDriver = Driver;
    NtOsVersion();
    StatusNotificationsArmed();
#else
    (void)Driver;
    StatusWithholdAll = RdcLegacyWithholdStatus();
#endif
}

static BOOLEAN WheelTake(PIRP Irp)
{
    LONG *out = (LONG *)Irp->AssociatedIrp.SystemBuffer;
    ULONG len = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
    BOOLEAN two = (BOOLEAN)(len >= 2 * sizeof(LONG));
    BOOLEAN three = (BOOLEAN)(len >= 3 * sizeof(LONG));

    if (!WheelAccum && (!two || !PanAccum) && (!three || !ZoomAccum)) return FALSE;
    out[0] = WheelAccum;
    WheelAccum = 0;
    if (two) {
        out[1] = PanAccum;
        PanAccum = 0;
    }
    if (three) out[2] = ZoomAccum;
    ZoomAccum = 0;
    Irp->IoStatus.Information = (three ? 3 : two ? 2 : 1) * sizeof(LONG);
    return TRUE;
}

static LONG HoldDetents(LONG Detents)
{
    return Detents > 50 ? 50 : Detents < -50 ? -50 : Detents;
}

static PIRP DetachWait(PIRP *Slot)
{
    PIRP irp = *Slot;
    if (irp != NULL) {
        IoSetCancelRoutine(irp, NULL);
        *Slot = NULL;
    }
    return irp;
}

static void CompleteWait(PIRP Irp, NTSTATUS Status)
{
    if (Irp != NULL) {
        Irp->IoStatus.Status = Status;
        if (Status == STATUS_CANCELLED) Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, (CCHAR)(Status == STATUS_SUCCESS ? IO_MOUSE_INCREMENT : IO_NO_INCREMENT));
    }
}

static void ChannelCancelPair(PIRP Wheel, PIRP Mouse)
{
    CompleteWait(Wheel, STATUS_CANCELLED);
    CompleteWait(Mouse, STATUS_CANCELLED);
}

static void MouCapReset(void)
{
    MouCap = 0;
    MouEpoch++;
    MouQn = 0;
}

static void MouCaptureLost(void)
{
    if (MouCap) MouLost = TRUE;
    MouCapReset();
}

static void MouExpire(ULONG Now)
{
    if ((MouCap || MouQn) && MouIrp == NULL && Now - MouLastFetch >= 1000)
        MouCaptureLost();
}

static void ChannelReset(PIRP *Wheel, PIRP *Mouse, BOOLEAN Handover)
{
    *Wheel = DetachWait(&WheelIrp);
    *Mouse = DetachWait(&MouIrp);
    ChannelOwner = NULL;
    ChannelZoom = FALSE;
    WheelAccum = PanAccum = ZoomAccum = 0;
    if (Handover) MouCaptureLost();
    else {
        MouCapReset();
        MouLost = FALSE;
    }
}

static void ChannelCheckConsole(ULONG Session, PIRP *Wheel, PIRP *Mouse)
{
    if (ChannelOwner != NULL && ChannelSession != Session)
        ChannelReset(Wheel, Mouse, TRUE);
}

/* Detents of zero query whether the owner has requested the zoom layout. */
static BOOLEAN WheelChannel(LONG Delta, LONG Pan, LONG Zoom, BOOLEAN ZoomOnly)
{
    KIRQL irql;
    PIRP irp = NULL, oldWheel = NULL, oldMouse = NULL;
    BOOLEAN ready;

    IoAcquireCancelSpinLock(&irql);
    ChannelCheckConsole(ConsoleSession(), &oldWheel, &oldMouse);
    ready = (BOOLEAN)(ChannelOwner != NULL && ChannelZoom);
    if (ChannelOwner != NULL && (!ZoomOnly || ready)) {
        WheelAccum += Delta;
        PanAccum += Pan;
        ZoomAccum += Zoom;
        if (WheelIrp != NULL && WheelTake(WheelIrp)) irp = DetachWait(&WheelIrp);
        PanAccum = HoldDetents(PanAccum);
        ZoomAccum = HoldDetents(ZoomAccum);
    }
    IoReleaseCancelSpinLock(irql);
    ChannelCancelPair(oldWheel, oldMouse);
    CompleteWait(irp, STATUS_SUCCESS);
    return ready;
}

/* Prepare the mouse wait's answer under the cancel spin lock. The caller
   completes the detached IRP after releasing the lock. */
static PIRP MouTake(void)
{
    PIRP irp = MouIrp;
    RDCHMON_MOUSE *o;

    if (irp == NULL || (!MouLost && MouQn == 0)) return NULL;
    MouIrp = NULL;
    IoSetCancelRoutine(irp, NULL);
    o = (RDCHMON_MOUSE *)irp->AssociatedIrp.SystemBuffer;
    RtlZeroMemory(o, sizeof(*o));
    o->Flags = MouCap;
    /* The owner must discard its old button state before seeing new events. */
    if (MouLost) MouLost = FALSE;
    else {
        o->Count = MouQn;
        RtlMoveMemory(o->Ev, MouQ, MouQn * sizeof(RDCHMON_MOUSE_EVENT));
        MouQn = 0;
    }
    MouLastFetch = OsTimeMs();
    irp->IoStatus.Status = STATUS_SUCCESS;
    irp->IoStatus.Information = sizeof(RDCHMON_MOUSE);
    return irp;
}

static void QueueButtons(USHORT Flags, USHORT Mode, ULONG Now)
{
    if (Flags == 0) return;
    MouQ[MouQn].Buttons = Flags;
    MouQ[MouQn].Grab = Mode;
    MouQ[MouQn].TimeMs = Now;
    MouQn++;
}

/* Pair each release with its own port's press. A reset ends observation
   but a press the class never saw still needs its release suppressed. */
static USHORT MouRoute(RDC_MOUSE_ROUTE *Route, USHORT Flags)
{
    KIRQL irql;
    PIRP irp, oldWheel = NULL, oldMouse = NULL;
    USHORT observed = 0, grabbed = 0, suppressed = 0;
    ULONG now;
    int i;

    if (!(Flags & 0x03FF)) return 0;
    IoAcquireCancelSpinLock(&irql);
    /* A clock sample taken before locking could predate the latest fetch. */
    now = OsTimeMs();
    ChannelCheckConsole(ConsoleSession(), &oldWheel, &oldMouse);
    MouExpire(now);
    if (MouQn >= RDCHMON_MAX_EVENTS - 1) MouCaptureLost();
    if (Route->Epoch != MouEpoch) {
        Route->Epoch = MouEpoch;
        Route->Observed = 0;
    }
    for (i = 0; i < 5; i++) {
        USHORT d = (USHORT)(1U << (2 * i));
        USHORT u = (USHORT)(d << 1);

        if (Flags & d) {
            if (MouCap & RDCHMON_CAP_GRAB) {
                Route->Observed |= d;
                Route->Suppressed |= d;
            } else if ((i == 2 && (MouCap & RDCHMON_CAP_MIDDLE)) ||
                       (i >= 3 && (MouCap & RDCHMON_CAP_XBUTTONS))) {
                Route->Observed |= d;
            }
            if (Route->Suppressed & d) suppressed |= d;
            if (Route->Observed & d) {
                if (Route->Suppressed & d) grabbed |= d;
                else observed |= d;
            }
        }
        if (Flags & u) {
            if (Route->Suppressed & d) suppressed |= u;
            if (Route->Observed & d) {
                if (Route->Suppressed & d) grabbed |= u;
                else observed |= u;
            }
            Route->Observed &= ~d;
            Route->Suppressed &= ~d;
        }
    }
    QueueButtons(observed, RDCHMON_EVENT_OBSERVED, now);
    QueueButtons(grabbed, RDCHMON_EVENT_GRABBED, now);
    irp = MouTake();
    IoReleaseCancelSpinLock(irql);
    ChannelCancelPair(oldWheel, oldMouse);
    if (irp != NULL) {
        IoCompleteRequest(irp, IO_MOUSE_INCREMENT);
    }
    return suppressed;
}

static VOID NTAPI ChannelCancel(PDEVICE_OBJECT Device, PIRP Irp)
{
    (void)Device;
    if (WheelIrp == Irp) WheelIrp = NULL;
    if (MouIrp == Irp) {
        MouIrp = NULL;
        MouLastFetch = OsTimeMs();
    }
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    CompleteWait(Irp, STATUS_CANCELLED);
}

#ifdef USB_WDM
void NtChannelInit(void)
{
    /* The PS/2 filter routes input even when the control device cannot start. */
    NtOsVersion();
    KeInitializeSpinLock(&InputLock);
    KeInitializeSpinLock(&StatusConsoleLock);
}
#endif

void NtChannelStart(PDEVICE_OBJECT Device)
{
    KIRQL irql;

    NtOsVersion();
    IoAcquireCancelSpinLock(&irql);
    ChannelDevice = Device;
    IoReleaseCancelSpinLock(irql);
}

void NtChannelStop(PDEVICE_OBJECT Device)
{
    KIRQL irql;
    PIRP wheel = NULL, mouse = NULL;

    IoAcquireCancelSpinLock(&irql);
    if (ChannelDevice == Device) {
        ChannelDevice = NULL;
        ChannelReset(&wheel, &mouse, FALSE);
    }
    IoReleaseCancelSpinLock(irql);
    ChannelCancelPair(wheel, mouse);
}

void NtChannelCleanup(PDEVICE_OBJECT Device, PFILE_OBJECT File)
{
    KIRQL irql;
    PIRP wheel = NULL, mouse = NULL;

    if (File == NULL) return;
    IoAcquireCancelSpinLock(&irql);
    File->FsContext2 = File;       /* Block a wait racing this file's cleanup. */
    if (ChannelDevice == Device && ChannelOwner == File)
        ChannelReset(&wheel, &mouse, FALSE);
    IoReleaseCancelSpinLock(irql);
    ChannelCancelPair(wheel, mouse);
}

NTSTATUS NtChannelIoctl(PDEVICE_OBJECT Device, PIRP Irp, BOOLEAN CanGrab)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT file = sp->FileObject;
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    BOOLEAN capture = (BOOLEAN)(code == RDCHCTL_MOUSE_CAPTURE || code == RDCHCTL_MOUSE_GRAB);
    ULONG out = sp->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG in = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG session = 0, console;
    PIRP oldWheel = NULL, oldMouse = NULL, mouse = NULL;
    PIRP *slot = NULL;
    NTSTATUS status;
    KIRQL irql;

#ifdef USB_WDM
    if (!NT_SUCCESS(IoGetRequestorSessionId(Irp, &session))) session = (ULONG)-1;
#endif
    IoAcquireCancelSpinLock(&irql);
    console = ConsoleSession();
    if (ChannelDevice != Device) {
        status = STATUS_DELETE_PENDING;
    } else {
        ChannelCheckConsole(console, &oldWheel, &oldMouse);
        if (file == NULL || session != console || console == (ULONG)-1 ||
            (ChannelOwner != NULL && ChannelOwner != file)) {
            status = STATUS_ACCESS_DENIED;
        } else if (file->FsContext2 != NULL || Irp->Cancel) {
            status = STATUS_CANCELLED;
        } else if ((code == RDCHCTL_WHEEL_WAIT && out < sizeof(LONG)) ||
                   (code == RDCHCTL_MOUSE_WAIT && out < sizeof(RDCHMON_MOUSE)) ||
                   (capture && in < sizeof(ULONG))) {
            status = STATUS_BUFFER_TOO_SMALL;
        } else {
            ChannelOwner = file;
            ChannelSession = session;
            status = STATUS_SUCCESS;
            MouExpire(OsTimeMs());
            if (capture) {
                PULONG data = Irp->AssociatedIrp.SystemBuffer;
                ULONG want = *data & (RDCHMON_CAP_XBUTTONS | RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB);

                if (!CanGrab) want &= ~RDCHMON_CAP_GRAB;
                if (!MouCap && want) MouLastFetch = OsTimeMs();
                if (want) MouCap = want;
                else {
                    MouCapReset();
                    MouLost = FALSE;
                }
                if (out >= sizeof(ULONG)) {
                    *data = want;
                    Irp->IoStatus.Information = sizeof(ULONG);
                }
            } else if (*(slot = code == RDCHCTL_WHEEL_WAIT ? &WheelIrp : &MouIrp) != NULL) {
                status = STATUS_DEVICE_BUSY;
            } else {
                if (slot == &WheelIrp) {
                    ChannelZoom = (BOOLEAN)(out >= 3 * sizeof(LONG));
                    if (!WheelTake(Irp)) {
                        if (!ChannelZoom) ZoomAccum = 0;
                        status = STATUS_PENDING;
                    }
                } else {
                    status = STATUS_PENDING;
                }
                if (status == STATUS_PENDING) {
                    IoMarkIrpPending(Irp);
                    IoSetCancelRoutine(Irp, ChannelCancel);
                    *slot = Irp;
                    if (slot == &MouIrp) mouse = MouTake();
                }
            }
        }
    }
    IoReleaseCancelSpinLock(irql);
    ChannelCancelPair(oldWheel, oldMouse);
    if (mouse != NULL) IoCompleteRequest(mouse, IO_MOUSE_INCREMENT);
    return status;
}

void OsMousePan(LONG Pan)
{
    if (Pan != 0) WheelChannel(0, Pan, 0, FALSE);
}

BOOLEAN NtChannelZoom(LONG Detents)
{
    return WheelChannel(0, 0, Detents, TRUE);
}

void NtChannelMouse(RDC_MOUSE_ROUTE *Route, USHORT *Flags, LONG Wheel, LONG *Pan)
{
    ULONG mode = RdcGetConfig(RDC_SET_WheelMode, RDC_SET_WheelMode_DEFAULT);
    BOOLEAN vertical = (BOOLEAN)(mode <= 1 && WheelMessages());
    BOOLEAN horizontal = (BOOLEAN)(mode <= 1 && (OsVersion == 0x600 || OsVersion == 0x601));

    *Flags &= (USHORT)~MouRoute(Route, *Flags);
    if (!vertical && (*Flags & UMOU_WHEEL)) {
        *Flags &= (USHORT)~UMOU_WHEEL;
        if (mode != 1) WheelChannel(Wheel, horizontal ? 0 : *Pan, 0, FALSE);
        if (!horizontal) *Pan = 0;
    }
    if (!horizontal && *Pan != 0) {
        if (mode != 1) OsMousePan(*Pan);
        *Pan = 0;
    }
}

static LONG MouseScale(LONG V, LONG Gain, LONG *Rem)
{
    LONG factor = MouSpeed * Gain;
    LONG a = V / 10000;
    LONG b = V - a * 10000;
    LONG t = b * factor + *Rem;
    LONG part = t / 10000;
    LONGLONG q = (LONGLONG)a * factor + part;

    /* The carry must have the sign of the full numerator after truncation. */
    t -= part * 10000;
    if (q > 0 && t < 0) {
        q--;
        t += 10000;
    } else if (q < 0 && t > 0) {
        q++;
        t -= 10000;
    }
    if (q > MAXLONG || q < (LONG)MINLONG) {
        *Rem = 0;
        return q > MAXLONG ? MAXLONG : MINLONG;
    }
    *Rem = t;
    return (LONG)q;
}

/* The port's lock is held. */
static void MouseHolds(RDC_MOUSE_ROUTE *Route, USHORT Held)
{
    BOOLEAN was = (BOOLEAN)(Route->Held != 0);

    Route->Held = Held;
    if (!was && Held) InterlockedIncrement(&MouHeld);
    if (was && !Held) InterlockedDecrement(&MouHeld);
}

/* A mouse that goes away with a button down holds nothing any more. */
static void MouseLeaves(PORT_STATE *Port)
{
    RDC_MOUSE_ROUTE *route = &LegacyRoute;

#ifdef USB_WDM
    if (Port != &Mou) route = (RDC_MOUSE_ROUTE *)(Port + 1);
#endif
    MouseHolds(route, 0);
}

static void MouseInput(PORT_STATE *Port, const USB_MOUSE_EVENT *E)
{
    MOUSE_INPUT_DATA data[2];
    MOUSE_INPUT_DATA *d = data;
    USHORT flags = E->ButtonFlags;
    LONG pan;
    RDC_MOUSE_ROUTE *route = &LegacyRoute;
    USB_MOUSE_EVENT ev;
    LONG *remX = &MouRemX, *remY = &MouRemY;

#ifdef USB_WDM
    if (Port != &Mou) {
        /* The pinned host places the mouse role bytes after the port state. */
        route = (RDC_MOUSE_ROUTE *)(Port + 1);
        remX = &Port->RemX;
        remY = &Port->RemY;
    }
#endif
    MouseSettings();
    if (!E->Absolute) {
        /* A changed swap waits for this mouse's buttons: none must stay down. */
        if (!route->Held) route->Swap = (USHORT)(MouSwap != 0);
        if (flags & 0x03FF) {
            KIRQL old;

            /* against the end of this mouse */
            KeAcquireSpinLock(PortLock(Port), &old);
            MouseHolds(route, (USHORT)(Port->Service == NULL ? 0 : (route->Held | (flags & 0x0155)) & ~((flags & 0x02AA) >> 1)));
            KeReleaseSpinLock(PortLock(Port), old);
        }
    }
    if (!E->Absolute && (MouSpeed != 100 || MouAccel || MouInvWheel || route->Swap)) {
        LONG gain = 100;
        ev = *E;
        if (MouAccel) {
            /* faster motion goes further: x1 up to 4 counts per report, up to x2 at 20 */
            LONG v = 20;
            if (ev.X > -20 && ev.X < 20 && ev.Y > -20 && ev.Y < 20)
                v = (ev.X < 0 ? -ev.X : ev.X) + (ev.Y < 0 ? -ev.Y : ev.Y);
            gain = v <= 4 ? 100 : v >= 20 ? 200 : 100 + (v - 4) * 100 / 16;
        }
        if (MouSpeed != 100 || gain != 100) {
            ev.X = MouseScale(ev.X, gain, remX);
            ev.Y = MouseScale(ev.Y, gain, remY);
        }
        if (MouInvWheel) {
            ev.Wheel = (SHORT)-ev.Wheel;
            ev.Pan = (SHORT)-ev.Pan;
        }
        if (route->Swap) {
            USHORT f = ev.ButtonFlags, l = UMOU_LEFT_DOWN | UMOU_LEFT_UP, r = UMOU_RIGHT_DOWN | UMOU_RIGHT_UP;
            ev.ButtonFlags = (USHORT)((f & ~(l | r)) | ((f & UMOU_LEFT_DOWN) ? UMOU_RIGHT_DOWN : 0) |
                                      ((f & UMOU_LEFT_UP) ? UMOU_RIGHT_UP : 0) | ((f & UMOU_RIGHT_DOWN) ? UMOU_LEFT_DOWN : 0) |
                                      ((f & UMOU_RIGHT_UP) ? UMOU_LEFT_UP : 0));
        }
        E = &ev;
        flags = E->ButtonFlags;
    }

    pan = E->Pan;
    NtChannelMouse(route, &flags, E->Wheel, &pan);
#ifndef USB_WDM
    /* buttons 4 / 5: NT before 2000 cannot handle them */
    flags &= (USHORT)~(UMOU_B4_DOWN | UMOU_B4_UP | UMOU_B5_DOWN | UMOU_B5_UP);
#endif
    RtlZeroMemory(data, sizeof(data));
    if (flags & UMOU_WHEEL) {
        d->ButtonData = (USHORT)(SHORT)(E->Wheel * USB_WHEEL_DELTA);
    }
    if (flags != 0 || E->X != 0 || E->Y != 0 || E->Absolute) {
        d->Flags = E->Absolute ? MOUSE_MOVE_ABSOLUTE : MOUSE_MOVE_RELATIVE;
        d->ButtonFlags = flags;
        d->LastX = E->X;
        d->LastY = E->Y;
        d++;
    }
    /* The wheel axes share ButtonData, so give Pan its own record. */
    if (pan != 0) {
        d->ButtonFlags = MOUSE_HWHEEL;
        d->ButtonData = (USHORT)(SHORT)(pan * USB_WHEEL_DELTA);
        d++;
    }
    if (d != data)
        Deliver(Port, data, d);
}

void OsMouseInput(const USB_MOUSE_EVENT *E)
{
    MouseInput(&Mou, E);
}

static void MouseZoom(PORT_STATE *Port, SHORT Detents)
{
    MOUSE_INPUT_DATA data;

    RtlZeroMemory(&data, sizeof(data));
    data.ButtonFlags = MOUSE_WHEEL;
    data.ButtonData = (USHORT)(SHORT)(Detents * USB_WHEEL_DELTA);
    Deliver(Port, &data, &data + 1);
}

#ifdef RDC_WDM_PINCH
void NtInputPortZoom(PDEVICE_OBJECT Dev, SHORT Detents)
{
    PORT_STATE *port = PortFor(Dev, NULL);

    if (port != NULL) MouseZoom(port, Detents);
}
#else
void RdcLegacyPinchWheel(SHORT Detents)
{
    if (RdcLegacyPinchPath()) MouseZoom(&Mou, Detents);
}
#endif

#ifdef USB_WDM
void NtInputPortMouse(PDEVICE_OBJECT Dev, const USB_MOUSE_EVENT *E)
{
    PORT_STATE *port = PortFor(Dev, NULL);
    if (port != NULL)
        MouseInput(port, E);
}
#endif

/* ------------------------------------------------------------------ */
/* Keyboard / pointer IOCTLs (internal and regular)                     */
/* ------------------------------------------------------------------ */

static NTSTATUS Connect(PORT_STATE *P, PIO_STACK_LOCATION sp, ULONG Kind, const char *Name)
{
    PCONNECT_DATA cd = (PCONNECT_DATA)sp->Parameters.DeviceIoControl.Type3InputBuffer;
    KIRQL old;
    PKSPIN_LOCK lock = PortLock(P);
    RDC_CTRL_STATE *pinch = Kind == EXT_KBD ? PortCtrlState(P, sp->DeviceObject) : NULL;
    BOOLEAN wake = FALSE;

    if (sp->Parameters.DeviceIoControl.InputBufferLength < sizeof(CONNECT_DATA) || cd == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    KeAcquireSpinLock(lock, &old);
#ifdef RDC_WDM_PINCH
    if (pinch != NULL && ((WDM_EXT *)sp->DeviceObject->DeviceExtension)->Gone) {
        KeReleaseSpinLock(lock, old);
        return STATUS_NO_SUCH_DEVICE;
    }
#endif
    if (P->Service != NULL
#ifdef USB_WDM
        && P->Owner == sp->DeviceObject
#endif
       ) {
        KeReleaseSpinLock(lock, old);
        return STATUS_SHARING_VIOLATION;
    }
    P->ClassDevice = cd->ClassDeviceObject;
    P->Service = (CLASS_SERVICE)cd->ClassService;
#ifdef USB_WDM
    if (P->Owner != sp->DeviceObject) {
        InterlockedExchange(&P->Enabled, 0);     /* opens of the old stack's class device do not count */
    }
    P->Owner = sp->DeviceObject;
#endif
    if (pinch != NULL) {
        RetryPortBreak(P, pinch);
        wake = PortCtrlOwed(P, pinch);
    }
    KeReleaseSpinLock(lock, old);
    if (wake) OsWakeWorker();
    UsbLog(LOG_INFO, "%s class driver connected\n", Name);
    return STATUS_SUCCESS;
}

static NTSTATUS KbdIoctl(PORT_STATE *Port, PIRP Irp, PIO_STACK_LOCATION sp)
{
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG inLen = sp->Parameters.DeviceIoControl.InputBufferLength;
    PVOID buf = Irp->AssociatedIrp.SystemBuffer;
    PKEYBOARD_TYPEMATIC_PARAMETERS typematic = &Typematic;
    PKEYBOARD_INDICATOR_PARAMETERS indicators = &Indicators;

#ifdef USB_WDM
    if (Port != &Kbd) {
        typematic = &Port->Typematic;
        indicators = &Port->Indicators;
    }
#endif
    switch (code) {
    case IOCTL_INTERNAL_KEYBOARD_CONNECT:
        return Connect(Port, sp, EXT_KBD, "keyboard");
    case IOCTL_INTERNAL_KEYBOARD_DISCONNECT:
        DisconnectPort(Port, EXT_KBD, sp->DeviceObject);
        return STATUS_SUCCESS;
    case IOCTL_INTERNAL_KEYBOARD_ENABLE:
        EnablePort(Port, EXT_KBD, TRUE, sp->DeviceObject);
        return STATUS_SUCCESS;
    case IOCTL_INTERNAL_KEYBOARD_DISABLE:
        EnablePort(Port, EXT_KBD, FALSE, sp->DeviceObject);
        return STATUS_SUCCESS;
    case IOCTL_KEYBOARD_QUERY_ATTRIBUTES: {
        PKEYBOARD_ATTRIBUTES a = (PKEYBOARD_ATTRIBUTES)buf;
        if (outLen < sizeof(KEYBOARD_ATTRIBUTES)) {
            return STATUS_BUFFER_TOO_SMALL;
        }
        RtlZeroMemory(a, sizeof(*a));
        a->KeyboardIdentifier.Type = 4;
        a->KeyboardIdentifier.Subtype = 0;
        a->KeyboardMode = 1;
        a->NumberOfFunctionKeys = 12;
        a->NumberOfIndicators = 3;
        a->NumberOfKeysTotal = 101;
        a->InputDataQueueLength = 100;
        a->KeyRepeatMinimum.UnitId = 0;
        a->KeyRepeatMinimum.Rate = 2;
        a->KeyRepeatMinimum.Delay = 250;
        a->KeyRepeatMaximum.UnitId = 0;
        a->KeyRepeatMaximum.Rate = 30;
        a->KeyRepeatMaximum.Delay = 1000;
        Irp->IoStatus.Information = sizeof(KEYBOARD_ATTRIBUTES);
        return STATUS_SUCCESS;
    }
    case IOCTL_KEYBOARD_QUERY_TYPEMATIC:
        if (outLen < sizeof(KEYBOARD_TYPEMATIC_PARAMETERS)) {
            return STATUS_BUFFER_TOO_SMALL;
        }
        *(PKEYBOARD_TYPEMATIC_PARAMETERS)buf = *typematic;
        Irp->IoStatus.Information = sizeof(KEYBOARD_TYPEMATIC_PARAMETERS);
        return STATUS_SUCCESS;
    case IOCTL_KEYBOARD_SET_TYPEMATIC:
        if (inLen < sizeof(KEYBOARD_TYPEMATIC_PARAMETERS)) {
            return STATUS_BUFFER_TOO_SMALL;
        }
        *typematic = *(PKEYBOARD_TYPEMATIC_PARAMETERS)buf;
        if (InputOps->HidSetTypematic != NULL) {
            InputOps->HidSetTypematic(typematic->Delay, typematic->Rate);
        }
        if (InputOps->Ps2SetTypematic != NULL) {
            InputOps->Ps2SetTypematic(typematic->Delay, typematic->Rate);
        }
        return STATUS_SUCCESS;
    case IOCTL_KEYBOARD_QUERY_INDICATORS:
        if (outLen < sizeof(KEYBOARD_INDICATOR_PARAMETERS)) {
            return STATUS_BUFFER_TOO_SMALL;
        }
        *(PKEYBOARD_INDICATOR_PARAMETERS)buf = *indicators;
        Irp->IoStatus.Information = sizeof(KEYBOARD_INDICATOR_PARAMETERS);
        return STATUS_SUCCESS;
    case IOCTL_KEYBOARD_SET_INDICATORS:
        if (inLen < sizeof(KEYBOARD_INDICATOR_PARAMETERS)) {
            return STATUS_BUFFER_TOO_SMALL;
        }
        *indicators = *(PKEYBOARD_INDICATOR_PARAMETERS)buf;
        if (InputOps->HidSetLeds != NULL) {
            InputOps->HidSetLeds(indicators->LedFlags);
        }
        if (InputOps->Ps2SetLeds != NULL) {
            InputOps->Ps2SetLeds(indicators->LedFlags);
        }
        return STATUS_SUCCESS;
    case IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION: {
        ULONG need = FIELD_OFFSET(KEYBOARD_INDICATOR_TRANSLATION, IndicatorList) + 3 * sizeof(INDICATOR_LIST);
        PKEYBOARD_INDICATOR_TRANSLATION t = (PKEYBOARD_INDICATOR_TRANSLATION)buf;
        if (outLen < need) {
            return STATUS_BUFFER_TOO_SMALL;
        }
        t->NumberOfIndicatorKeys = 3;
        t->IndicatorList[0].MakeCode = 0x3A;
        t->IndicatorList[0].IndicatorFlags = KEYBOARD_CAPS_LOCK_ON;
        t->IndicatorList[1].MakeCode = 0x45;
        t->IndicatorList[1].IndicatorFlags = KEYBOARD_NUM_LOCK_ON;
        t->IndicatorList[2].MakeCode = 0x46;
        t->IndicatorList[2].IndicatorFlags = KEYBOARD_SCROLL_LOCK_ON;
        Irp->IoStatus.Information = need;
        return STATUS_SUCCESS;
    }
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static NTSTATUS MouIoctl(PORT_STATE *Port, PIRP Irp, PIO_STACK_LOCATION sp)
{
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;

    switch (code) {
    case IOCTL_INTERNAL_MOUSE_CONNECT:
        return Connect(Port, sp, EXT_MOUSE, "pointer");
    case IOCTL_INTERNAL_MOUSE_DISCONNECT:
#ifdef USB_WDM
        NtInputDisconnect(EXT_MOUSE, sp->DeviceObject);
        return STATUS_SUCCESS;
#else
        return STATUS_NOT_IMPLEMENTED;
#endif
    case IOCTL_INTERNAL_MOUSE_ENABLE:
#ifdef USB_WDM
        NtInputEnable(EXT_MOUSE, TRUE, sp->DeviceObject);
#else
        InterlockedIncrement(&Port->Enabled);
#endif
        return STATUS_SUCCESS;
    case IOCTL_INTERNAL_MOUSE_DISABLE:
#ifdef USB_WDM
        NtInputEnable(EXT_MOUSE, FALSE, sp->DeviceObject);
#else
        if (Port->Enabled > 0) {
            InterlockedDecrement(&Port->Enabled);
        }
#endif
        return STATUS_SUCCESS;
    case IOCTL_MOUSE_QUERY_ATTRIBUTES: {
        PMOUSE_ATTRIBUTES a = (PMOUSE_ATTRIBUTES)Irp->AssociatedIrp.SystemBuffer;
        if (outLen < sizeof(MOUSE_ATTRIBUTES)) {
            return STATUS_BUFFER_TOO_SMALL;
        }
        a->MouseIdentifier = (USHORT)((((InputOps->HidMouseHasWheel != NULL && InputOps->HidMouseHasWheel()) ||
                                       (InputOps->Ps2MouseWheel != NULL && InputOps->Ps2MouseWheel())) && OsHasWheel()) ?
                                      WHEELMOUSE_I8042_HARDWARE : MOUSE_I8042_HARDWARE);
#ifdef USB_WDM
        a->NumberOfButtons = (USHORT)(((InputOps->Ps2MouseButtons != NULL && InputOps->Ps2MouseButtons() > 3) ||
                                       (InputOps->HidMouseButtons != NULL && InputOps->HidMouseButtons() > 3)) ? 5 : 3);
#else
        a->NumberOfButtons = 3;
#endif
        a->SampleRate = 100;
        a->InputDataQueueLength = 100 * sizeof(MOUSE_INPUT_DATA);
        Irp->IoStatus.Information = sizeof(MOUSE_ATTRIBUTES);
        return STATUS_SUCCESS;
    }
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static BOOLEAN KernelOnlyIoctl(ULONG Code)
{
    switch (Code) {
    case IOCTL_INTERNAL_KEYBOARD_CONNECT:
    case IOCTL_INTERNAL_KEYBOARD_DISCONNECT:
    case IOCTL_INTERNAL_KEYBOARD_ENABLE:
    case IOCTL_INTERNAL_KEYBOARD_DISABLE:
    case IOCTL_INTERNAL_MOUSE_CONNECT:
    case IOCTL_INTERNAL_MOUSE_DISCONNECT:
    case IOCTL_INTERNAL_MOUSE_ENABLE:
    case IOCTL_INTERNAL_MOUSE_DISABLE:
        return TRUE;
    default:
        return FALSE;
    }
}

static NTSTATUS PortRequestAllowed(PIRP Irp, PIO_STACK_LOCATION sp)
{
    if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL)
        return Irp->RequestorMode != KernelMode ? STATUS_ACCESS_DENIED : STATUS_INVALID_DEVICE_REQUEST;
    if (Irp->RequestorMode != KernelMode && KernelOnlyIoctl(sp->Parameters.DeviceIoControl.IoControlCode))
        return STATUS_ACCESS_DENIED;
    return STATUS_SUCCESS;
}

NTSTATUS NtInputIoctl(PDEVICE_OBJECT Dev, PIRP Irp)
{
    NT_EXT *ext = (NT_EXT *)Dev->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st;

    Irp->IoStatus.Information = 0;
    UsbLog(LOG_DBG, "%s port ioctl %x\n", ext->Kind == EXT_KBD ? "keyboard" : "pointer",
           sp->Parameters.DeviceIoControl.IoControlCode);
    st = PortRequestAllowed(Irp, sp);
    if (NT_SUCCESS(st)) {
        PORT_STATE *port = ext->Kind == EXT_KBD ? &Kbd : &Mou;

#ifdef USB_WDM
        port = PortFor(Dev, port);
#endif
        st = (ext->Kind == EXT_KBD) ? KbdIoctl(port, Irp, sp) : MouIoctl(port, Irp, sp);
    }
    Irp->IoStatus.Status = st;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}
