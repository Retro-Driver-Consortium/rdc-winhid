/*
 * Exercise the split images, pad transport and SMBus worker with fake
 * hardware and a synchronous I/O manager.
 */
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "../ntdrv.h"
#include "../padif.h"
#include "../i2cif_query.h"
#include "platsmb.h"

static DEVICE_OBJECT Ps2Device, SmbDevice, I2cDevice;
static FILE_OBJECT Ps2Object, SmbObject, I2cObject;
static int Ps2Refs, SmbRefs, I2cRefs, I2cTableRefs, Checks, Failures;
static BOOLEAN Ps2Present, SmbPresent, I2cPresent, Small, Pending, Wake, AllowTake, AllowReturn;
static BOOLEAN Ps2Input, SmbInput, PointerReady, AuxPresent;
static int Takes, Returns, DirectProbes, ElanProbes;
static unsigned Ports;
static BOOLEAN PlatNtPresent, PlatPs2Present, PlatNtLoaded;
static FILE_OBJECT PlatformFile;
static DRIVER_OBJECT PlatformDriver;
static int PlatformRefs;
static ULONG SmbusMode, Override;
static BOOLEAN AnsweringPad;
static int RmiAttaches, F5Count;
static unsigned Ps2Reply;
static USHORT RmiAddress[8];
static UCHAR RmiLength[8];
static NTSTATUS I8042KeyStatus, I8042StartStatus;
static ULONG I8042Start;
static NTSTATUS Ps2KeyStatus, Ps2StartStatus;
static ULONG Ps2Start, Ps2StartType;
static BOOLEAN NotifyOnQuery;
static IRP Request;
static IO_STACK_LOCATION Stack;
static IO_STATUS_BLOCK *Result;
static BOOLEAN AuxReady, AuxSignal;
static int AuxTakes, AuxReleases;

static void Check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s\n", what);
        Failures++;
    }
}

#define IoCompleteRequest TestComplete
#define ObDereferenceObject TestDereference
#define RtlInitUnicodeString TestInitString
#define KeInitializeEvent TestInitEvent
#define KeWaitForSingleObject TestWait
#define KeSetEvent TestSetEvent
#define ZwOpenKey TestOpenKey
#define ZwQueryValueKey TestQueryValueKey
#define ZwClose TestCloseKey

static VOID NTAPI TestComplete(PIRP irp, CCHAR boost)
{ (void)irp; (void)boost; }
static LONG NTAPI TestDereference(PVOID obj)
{
    int *refs = obj == &I2cObject ? &I2cRefs : obj == &Ps2Object ? &Ps2Refs : &SmbRefs;
    if (obj == &PlatformFile || obj == &PlatformDriver) refs = &PlatformRefs;
    Check(*refs > 0, "file reference is held before close");
    return --*refs;
}
static VOID NTAPI TestInitString(PUNICODE_STRING dst, PCWSTR text)
{ dst->Buffer = (PWSTR)text; }
static VOID NTAPI TestInitEvent(PKEVENT ev, EVENT_TYPE type, BOOLEAN state);
static NTSTATUS NTAPI TestWait(PVOID obj, KWAIT_REASON reason, KPROCESSOR_MODE mode,
                              BOOLEAN alertable, PLARGE_INTEGER timeout);
static LONG NTAPI TestSetEvent(PKEVENT ev, KPRIORITY increment, BOOLEAN wait);

static void Notify(void);

static NTSTATUS NTAPI TestOpenKey(PHANDLE key, ACCESS_MASK access, POBJECT_ATTRIBUTES attrs)
{
    Check(access == KEY_QUERY_VALUE, "open service keys for reading");
    if (wcscmp(attrs->ObjectName->Buffer,
               L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\i8042prt") == 0) {
        if (NT_SUCCESS(I8042KeyStatus)) *key = &I8042Start;
        return I8042KeyStatus;
    }
    Check(wcscmp(attrs->ObjectName->Buffer,
                 L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCPS2") == 0,
          "open the RDCPS2 service key");
    if (NT_SUCCESS(Ps2KeyStatus)) *key = &Ps2Object;
    return Ps2KeyStatus;
}

static NTSTATUS NTAPI TestQueryValueKey(HANDLE key, PUNICODE_STRING name,
                                       KEY_VALUE_INFORMATION_CLASS info, PVOID buffer,
                                       ULONG length, PULONG result)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = buffer;

    Check((key == &Ps2Object || key == &I8042Start) && wcscmp(name->Buffer, L"Start") == 0 &&
          info == KeyValuePartialInformation && length >= sizeof(*value),
          "read the peer service Start value");
    if (key == &I8042Start) {
        if (!NT_SUCCESS(I8042StartStatus)) return I8042StartStatus;
        value->Type = REG_DWORD;
        value->DataLength = sizeof(I8042Start);
        memcpy(value->Data, &I8042Start, sizeof(I8042Start));
        *result = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(I8042Start);
        return STATUS_SUCCESS;
    }
    if (NotifyOnQuery) Notify();
    if (!NT_SUCCESS(Ps2StartStatus)) return Ps2StartStatus;
    value->Type = Ps2StartType;
    value->DataLength = sizeof(Ps2Start);
    memcpy(value->Data, &Ps2Start, sizeof(Ps2Start));
    *result = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(Ps2Start);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI TestCloseKey(HANDLE key)
{
    Check(key == &Ps2Object || key == &I8042Start, "close the service key");
    return STATUS_SUCCESS;
}

#define Service ServicePad
#include "smbtp.c"
#undef Service
#include "smbtpdec.c"

#define UsbPollWantMs Ps2PollHint
#define References Ps2References
#define Reference Ps2Reference
#define Dereference Ps2Dereference
#define GiveBack Ps2ImageGiveBack
#define Interface Ps2Interface
#define InputOps Ps2InputOps
#define Control Ps2Control
#define Init Ps2Init
#define Service Ps2Service
#define Shutdown Ps2Shutdown
#define PlatImage Ps2Image
#include <img_ps2.c>
#undef UsbPollWantMs
#undef References
#undef Reference
#undef Dereference
#undef GiveBack
#undef Interface
#undef InputOps
#undef Control
#undef Init
#undef Service
#undef Shutdown
#undef PlatImage

static VOID NTAPI TestInitEvent(PKEVENT ev, EVENT_TYPE type, BOOLEAN state)
{
    if ((PVOID)ev != &AuxWorker) return;
    Check(type == SynchronizationEvent && state, "aux lock starts as a signalled synchronization event");
    AuxReady = TRUE;
    AuxSignal = state;
}

static NTSTATUS NTAPI TestWait(PVOID obj, KWAIT_REASON reason, KPROCESSOR_MODE mode,
                              BOOLEAN alertable, PLARGE_INTEGER timeout)
{
    if (obj != &AuxWorker) return STATUS_SUCCESS;
    Check(AuxReady && AuxSignal, "aux lock acquired while available on this thread");
    Check(reason == Executive && mode == KernelMode && !alertable && timeout == NULL,
          "aux lock waits indefinitely in kernel mode without alerts");
    AuxSignal = FALSE;
    AuxTakes++;
    return STATUS_SUCCESS;
}

static LONG NTAPI TestSetEvent(PKEVENT ev, KPRIORITY increment, BOOLEAN wait)
{
    LONG previous = AuxSignal;

    Check((PVOID)ev == &AuxWorker && AuxReady && !AuxSignal, "aux lock released while held");
    Check(increment == IO_NO_INCREMENT && !wait, "aux lock release neither boosts nor waits");
    AuxSignal = TRUE;
    AuxReleases++;
    return previous;
}

static void CheckAuxPass(int before, const char *what)
{
    Check(AuxReady && AuxSignal && AuxTakes == before + 1 && AuxReleases == AuxTakes, what);
}

/* Keep the scripted hand-over and give-back fixtures. The boot pass uses
   the real SMBus worker and records standalone probes at the bus. */
#define SmbusTouchpadTakeOver TestTakeOver
#define SmbusSetPs2GiveBack TestSetPs2GiveBack
#define SmbusSuspend TestSmbSuspend
#define SmbusResume TestSmbResume
#define SmbusShutdown TestSmbShutdown
static BOOLEAN TestTakeOver(const SMB_PS2_IO *io);
static void TestSetPs2GiveBack(SMB_PS2_GIVE_BACK cb);
static void TestSmbSuspend(void);
static void TestSmbResume(void);
static void TestSmbShutdown(void);
#include "../img_smb.c"
#undef SmbusTouchpadTakeOver
#undef SmbusSetPs2GiveBack
#undef SmbusSuspend
#undef SmbusResume
#undef SmbusShutdown
#include "../ntservice.c"

#define InputOps CombinedInputOps
#define Init CombinedInit
#define Service CombinedService
#define Shutdown CombinedShutdown
#define PlatImage CombinedImage
#include "imgcomb.c"
#undef InputOps
#undef Init
#undef Service
#undef Shutdown
#undef PlatImage

#include "rdcrefuse.c"
#include "../padif.c"
/* The fixture serves only the native query. Use the provider source's
   query-only configuration, then build the legacy client. */
#define USB_WDM
#include "../i2cif.c"
#undef USB_WDM
#include "../i2c/nt/i2copen.c"

KIRQL NTAPI KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }

NTSTATUS IoGetDeviceObjectPointer(PUNICODE_STRING name, ACCESS_MASK access,
                                  PFILE_OBJECT *file, PDEVICE_OBJECT *device)
{
    (void)access;
    if ((PlatNtPresent && wcscmp(name->Buffer, L"\\Device\\PlatNt") == 0) ||
        (PlatPs2Present && wcscmp(name->Buffer, L"\\Device\\PlatPs2") == 0)) {
        *file = &PlatformFile;
        *device = &Ps2Device;
        PlatformRefs++;
        return STATUS_SUCCESS;
    }
    if (wcscmp(name->Buffer, PAD_PS2_NAME) == 0 && Ps2Present) {
        *file = &Ps2Object;
        *device = &Ps2Device;
        Ps2Refs++;
        return STATUS_SUCCESS;
    }
    if (wcscmp(name->Buffer, PAD_SMB_NAME) == 0 && SmbPresent) {
        *file = &SmbObject;
        *device = &SmbDevice;
        SmbRefs++;
        return STATUS_SUCCESS;
    }
    if (wcscmp(name->Buffer, PLAT_I2C_NAME) == 0 && I2cPresent) {
        *file = &I2cObject;
        *device = &I2cDevice;
        I2cRefs++;
        return STATUS_SUCCESS;
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

PIRP IoBuildDeviceIoControlRequest(ULONG code, PDEVICE_OBJECT dev, PVOID in,
                                  ULONG inSize, PVOID out, ULONG outSize,
                                  BOOLEAN internal, PKEVENT done, PIO_STATUS_BLOCK ios)
{
    (void)dev; (void)in; (void)inSize; (void)done;
    memset(&Request, 0, sizeof(Request));
    Request.Tail.Overlay.CurrentStackLocation = &Stack;
    Request.RequestorMode = KernelMode;
    Request.AssociatedIrp.SystemBuffer = out;
    Stack.MajorFunction = internal ? IRP_MJ_INTERNAL_DEVICE_CONTROL : IRP_MJ_DEVICE_CONTROL;
    Stack.Parameters.DeviceIoControl.IoControlCode = code;
    Stack.Parameters.DeviceIoControl.OutputBufferLength = outSize;
    Check(internal, "queries use internal device control");
    Result = ios;
    return &Request;
}

static void TakeI2c(void) { I2cTableRefs++; }
static void DropI2c(void) { I2cTableRefs--; }
static int InventoryI2c(int *controllers, int *candidates, BOOLEAN *fallback)
{ (void)controllers; (void)candidates; (void)fallback; return I2C_OK; }
static int OpenI2c(int c, int candidate, UCHAR a, I2C_TARGET **t, I2C_TARGET_INFO *i)
{ (void)c; (void)candidate; (void)a; (void)t; (void)i; return I2C_NO_TARGET; }
static void CloseI2c(I2C_TARGET *t) { (void)t; }
static int WriteI2c(I2C_TARGET *t, const UCHAR *buf, ULONG len)
{ (void)t; (void)buf; (void)len; return I2C_OK; }
static int ReadI2c(I2C_TARGET *t, BOOLEAN fast, UCHAR *buf, ULONG len)
{ (void)t; (void)fast; (void)buf; (void)len; return I2C_OK; }
static int WriteReadI2c(I2C_TARGET *t, BOOLEAN fast, const UCHAR *w, ULONG wl, UCHAR *r, ULONG rl)
{ (void)t; (void)fast; (void)w; (void)wl; (void)r; (void)rl; return I2C_OK; }
static int EvalI2c(I2C_TARGET *t, I2C_METHOD m, I2C_METHOD_RESULT *r)
{ (void)t; (void)m; (void)r; return I2C_OK; }
static int GpioI2c(I2C_TARGET *t, I2C_GPIO_OP op, BOOLEAN *v)
{ (void)t; (void)op; (void)v; return I2C_NO_TARGET; }
static int PollI2c(I2C_TARGET *t, I2C_POLL_OP op, UCHAR *buf, ULONG len)
{ (void)t; (void)op; (void)buf; (void)len; return I2C_IDLE; }
static int StateI2c(I2C_TARGET *t) { (void)t; return I2C_OK; }

static I2C_BUS TestI2c = {
    sizeof(I2C_BUS), I2C_BUS_VERSION, TakeI2c, DropI2c,
    InventoryI2c, OpenI2c, CloseI2c, WriteI2c, ReadI2c, WriteReadI2c,
    EvalI2c, GpioI2c, PollI2c, StateI2c, CloseI2c
};

NTSTATUS NTAPI IoCallDriver(PDEVICE_OBJECT dev, PIRP irp)
{
    NTSTATUS status;

    if (dev == &I2cDevice) {
        status = NtI2cQuery(irp, &TestI2c);
    } else if (Small && dev == &Ps2Device) {
        PAD_PS2_IF old = Ps2Interface;
        old.Header.Size = sizeof(old.Header);
        status = NtPadQuery(irp, &old.Header);
    } else {
        status = dev == &Ps2Device ? Ps2Image.ControlIoctl(irp) : PlatImage.ControlIoctl(irp);
    }
    *Result = irp->IoStatus;
    return Pending ? STATUS_PENDING : status;
}

static BOOLEAN Send(void *ctx, UCHAR b)
{
    (void)ctx;
    if (b == 0xF5) F5Count++;
    return TRUE;
}
static int Read(void *ctx, ULONG ms)
{
    static const UCHAR replies[] = {
        0x00, 0x47, 0x07,  /* initial signature */
        0x00, 0x47, 0x07,  /* identity, firmware 7.0 */
        0xC0, 0x47, 0x00,  /* extended capabilities, four queries */
        0x00, 0x00, 0x00,  /* extended query 09 */
        0x00, 0x40, 0x00   /* query 0C, InterTouch */
    };

    (void)ctx; (void)ms;
    if (!AnsweringPad) return 0;
    return Ps2Reply < sizeof(replies) ? replies[Ps2Reply++] : -1;
}
static const SMB_PS2_IO Io = { NULL, Send, Read };
static SMB_PS2_GIVE_BACK ModuleGiveBack;
static SMB_PS2_TAKE_OVER BootTakeOver;

const SMB_PS2_IO *NtPs2PadIo(void) { return &Io; }
BOOLEAN NtPs2Mouse(void) { return Ps2Input; }

BOOLEAN NtPs2HandOver(SMB_PS2_TAKE_OVER take)
{
    BOOLEAN taken;

    Ps2Input = FALSE;
    taken = take(&Io);
    if (!taken) Ps2Input = TRUE;
    return taken;
}

void NtPs2Shutdown(void) { }
BOOLEAN NtPs2SmbusGiveBack(void)
{
    Check(State == PAD_RETURNING && !SmbInput, "PS/2 restores only after SMBus stops reporting");
    Returns++;
    if (AllowReturn) Ps2Input = TRUE;
    return AllowReturn;
}

static BOOLEAN TestTakeOver(const SMB_PS2_IO *io)
{
    Check(State == PAD_HANDING && !Ps2Input, "only the PS/2 side starts hand-over");
    Check(Ps2Refs == 1 && Ps2References == 1, "the PS/2 reference covers callbacks");
    Takes++;
    if (AnsweringPad) return SmbusTouchpadTakeOver(io);
    Check(io != NULL && io->Send(io->Ctx, 0xf5) && io->Read(io->Ctx, 30) == 0,
          "SMBus uses the offered PS/2 commands");
    SmbInput = AllowTake;
    return AllowTake;
}

static void TestSetPs2GiveBack(SMB_PS2_GIVE_BACK cb) { ModuleGiveBack = cb; }
static void TestSmbSuspend(void) { SmbInput = FALSE; }
static void TestSmbResume(void)
{
    if (ModuleGiveBack != NULL) ModuleGiveBack();
}
static void TestSmbShutdown(void) { SmbInput = FALSE; SmbusShutdown(); }

struct _SMB_HOST { int unused; };
static SMB_HOST Host;
int SmbHostCount;
ULONG SmbHostWaited;
void SmbHostProbe(UCHAR bus, UCHAR dev, UCHAR fn, ULONG id, ULONG classCode)
{ (void)bus; (void)dev; (void)fn; (void)id; (void)classCode; SmbHostCount = 1; }
SMB_HOST *SmbHostGet(int index) { (void)index; return &Host; }
int SmbHostPorts(SMB_HOST *h) { (void)h; return 1; }
const char *SmbHostName(SMB_HOST *h) { (void)h; return "test host"; }
BOOLEAN SmbHostReady(SMB_HOST *h) { (void)h; return TRUE; }
BOOLEAN SmbHostIdle(SMB_HOST *h) { (void)h; return TRUE; }
void SmbHostService(SMB_HOST *h) { (void)h; }
void SmbHostSettle(SMB_HOST *h) { SmbHostService(h); }
void SmbHostStart(SMB_HOST *h) { (void)h; }
int SmbHostDescribe(SMB_HOST *h, char *buf, int size)
{ (void)h; (void)buf; (void)size; return 0; }
static UCHAR SynapticsAddress(void)
{
    return (Override & 0xFF) ? (UCHAR)Override : RMI_ADDR;
}

int SmbReadByteData(SMB_HOST *h, UCHAR port, UCHAR addr, UCHAR cmd)
{
    Check(h == &Host && port == 0 && addr == SynapticsAddress() && cmd == 0xFD,
          "standalone discovery reads the RMI SMBus version");
    DirectProbes++;
    return AnsweringPad ? 1 : SMB_NACK;  /* RMI SMBus version 2 */
}
int SmbWriteByte(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c)
{ (void)h; (void)p; (void)a; (void)c; return SMB_NACK; }
int SmbReadBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c, UCHAR *b)
{
    if (AnsweringPad && a == SynapticsAddress() && c < 8) {
        static const UCHAR f01[] = { 0x10, 0x30, 0x40, 0x50, 1, 0x01 };
        static const UCHAR f11[] = { 0x60, 0x70, 0x80, 0x90, 1, 0x11 };

        memset(b, 0, SMB_BLOCK_MAX);
        switch (RmiAddress[c]) {
        case 0xE9: memcpy(b, f01, sizeof(f01)); break;
        case 0xE3: memcpy(b, f11, sizeof(f11)); break;
        case 0x61: b[0] = 0x10; break;  /* F11 absolute reporting */
        }
        return RmiLength[c];
    }
    Check(h == &Host && p == 0 && a == (Override ? (UCHAR)(Override >> 8) : ELAN_ADDR) &&
          c == 0xA7, "standalone discovery reads the ELAN hello");
    ElanProbes++;
    return SMB_NACK;
}
int SmbWriteBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c, const UCHAR *b, ULONG n)
{
    if (!AnsweringPad || h != &Host || p != 0 || a != SynapticsAddress()) return SMB_NACK;
    if (c >= 0x80 && c < 0x88 && n == 4) {
        RmiAddress[c - 0x80] = (USHORT)(b[0] | (b[1] << 8));
        RmiLength[c - 0x80] = b[2];
        return SMB_OK;
    }
    return c < 8 ? SMB_OK : SMB_NACK;
}
int SmbStartReadBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c)
{ (void)h; (void)p; (void)a; (void)c; return SMB_NACK; }
int SmbCollect(SMB_HOST *h, UCHAR *b) { (void)h; (void)b; return SMB_NACK; }

volatile ULONG RdcSetSerial;
ULONG RdcGetConfig(const char *name, ULONG def) { (void)name; return def; }
/* The registry mark of rdcf03.c: no interrupted TrackPoint in this fixture. */
BOOLEAN RdcF03Quiet(void) { return FALSE; }
BOOLEAN RdcF03Arm(void) { return TRUE; }
void RdcF03Finish(BOOLEAN Interrupted) { (void)Interrupted; }

ULONG OsGetConfig(const char *name, ULONG def)
{
    if (strcmp(name, "Smbus") == 0) return SmbusMode;
    if (strcmp(name, "SmbusTouchpad") == 0) return Override;
    return def;
}
ULONG OsPciRead(UCHAR bus, UCHAR dev, UCHAR fn, ULONG offset, int size)
{
    (void)bus; (void)fn; (void)size;
    return dev != 0 ? 0 : offset == 0 ? 0x29308086 : offset == 8 ? 0x0c050000 : 0;
}
ULONG OsTimeMs(void) { return 0; }
void OsStallUs(ULONG us) { (void)us; }
void OsSleepMs(ULONG ms) { (void)ms; }
void *OsAlloc(ULONG size) { return calloc(1, size); }
void OsFree(void *p) { free(p); }
void UsbMemSet(void *dst, int value, ULONG n) { memset(dst, value, n); }
int UsbMemCmp(const void *a, const void *b, ULONG n) { return memcmp(a, b, n); }
int UsbFormat(char *buf, int size, const char *fmt, ...)
{
    int n;
    va_list args;
    va_start(args, fmt);
    n = _vsnprintf(buf, size, fmt, args);
    va_end(args);
    return n;
}
int AcpiInit(void) { return 0; }
const ACPI_TABLE *AcpiTable(int index) { (void)index; return NULL; }
void *HidExtAdd(UCHAR kind, const HID_MOUSE_LAYOUT *layout, HID_LED_FN leds, void *ctx)
{
    (void)kind; (void)layout; (void)leds; (void)ctx;
    if (!AnsweringPad) return NULL;
    RmiAttaches++;
    SmbInput = TRUE;
    return &Host;
}
void HidExtRemove(void *handle)
{
    if (handle == &Host) SmbInput = FALSE;
}
void HidExtMouse(void *handle, UCHAR buttons, LONG dx, LONG dy, SHORT wheel, SHORT pan)
{ (void)handle; (void)buttons; (void)dx; (void)dy; (void)wheel; (void)pan; }
void PtpInit(PTP_STATE *s, const HID_PTP_LAYOUT *l) { (void)s; (void)l; }
void PtpReport(PTP_STATE *s, const UCHAR *r, ULONG l, void *m)
{ (void)s; (void)r; (void)l; (void)m; }
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }
void NtSmbClaimInit(PDRIVER_OBJECT drv) { (void)drv; }
void NtInputRegisterOps(const NT_INPUT_OPS *ops) { (void)ops; }
NTSTATUS NtInputCreate(PDRIVER_OBJECT drv) { (void)drv; Ports++; return STATUS_SUCCESS; }
PDRIVER_OBJECT NtRefDriver(const WCHAR *name, BOOLEAN *absent)
{
    Check(wcscmp(name, L"\\Driver\\platnt") == 0, "look up the combined platform driver");
    (void)absent;
    if (!PlatNtLoaded) return NULL;
    PlatformRefs++;
    return &PlatformDriver;
}
NTSTATUS NtInputCreatePorts(PDRIVER_OBJECT drv, BOOLEAN keyboard)
{ (void)drv; Ports++; Check(!keyboard, "SMBus creates only a pointer port"); return STATUS_SUCCESS; }
static ULONG Ps2Mode = 2;
BOOLEAN NtPs2Wanted(void)
{ return (BOOLEAN)(Ps2Mode != 0 && !NtI8042prtActive()); }
void NtPs2Init(void)
{
    if (NtI8042prtActive() || !AuxPresent) return;
    Ps2Input = BootTakeOver == NULL || !BootTakeOver(&Io);
}
void NtPs2SetSmbusTakeOver(SMB_PS2_TAKE_OVER take) { BootTakeOver = take; }
void PlatScan(PDRIVER_OBJECT drv, BOOLEAN combined) { (void)drv; (void)combined; }
void RdcApplyLevel(void) {}

void I2cHidInit(void) {}
void I2cHidShutdown(void) {}
void I2cControllerService(void) {}
void I2cHidService(void) {}
void NtPs2Poll(void) {}
void NtPs2Service(void) {}
void NtClockCheck(void) {}
void NtInputService(void) {}
BOOLEAN NtInputPointerReady(void) { return PointerReady; }
void UsbMemCpy(void *dst, const void *src, ULONG n) { memcpy(dst, src, n); }
void HidService(void) {}
void HidTick(void) {}
void HidSetLeds(ULONG leds) { (void)leds; }
void HidSetTypematic(ULONG delay, ULONG rate) { (void)delay; (void)rate; }
BOOLEAN HidMouseHasWheel(void) { return TRUE; }
ULONG HidMouseButtons(void) { return 3; }
void NtPs2SetLeds(ULONG value) { (void)value; }
void NtPs2SetTypematic(ULONG delay, ULONG rate) { (void)delay; (void)rate; }
BOOLEAN NtPs2MouseWheel(void) { return TRUE; }
ULONG NtPs2MouseButtons(void) { return 3; }
NTSTATUS NtInputIoctl(PDEVICE_OBJECT dev, PIRP irp)
{ (void)dev; (void)irp; return STATUS_SUCCESS; }
void UsbLog(ULONG level, const char *format, ...) { (void)level; (void)format; }
void OsWakeWorker(void) { Wake = TRUE; }
LONG NtAtomicAdd(volatile LONG *value, LONG delta)
{ return *value += delta; }
LONG NtAtomicSwap(volatile LONG *value, LONG next)
{ LONG old = *value; *value = next; return old; }

static void Reset(void)
{
    int i;

    for (i = 0; i < SmbTpCount; i++) {
        OsFree(Pads[i]->Ptp);
        OsFree(Pads[i]);
        Pads[i] = NULL;
    }
    SmbTpCount = 0;
    Check(Ps2Refs == 0 && Ps2References == 0 && SmbRefs == 0 && References == 0,
          "no retained references between starts");
    State = PAD_PS2;
    AuxReady = AuxSignal = FALSE;
    AuxTakes = AuxReleases = 0;
    Announced = Stopped = FALSE;
    Ps2Present = SmbPresent = Small = Pending = Wake = FALSE;
    AllowTake = AllowReturn = TRUE;
    PointerReady = FALSE;
    AuxPresent = TRUE;
    Ps2Input = SmbInput = OwnsPad = CheckedPs2 = FALSE;
    Inited = Ps2Seen = Ps2Taken = SplitPs2Seen = DirectDone = DirectProbeHeld = FALSE;
    SmbHostCount = Takes = Returns = DirectProbes = ElanProbes = 0;
    SplitPs2Resolved = AnsweringPad = FALSE;
    RmiAttaches = F5Count = 0;
    Ps2Reply = 0;
    Override = 0;
    SmbusMode = 2;
    BootTakeOver = NULL;
    I8042KeyStatus = I8042StartStatus = STATUS_SUCCESS;
    I8042Start = 4;
    ModuleGiveBack = NULL;
    Ps2KeyStatus = Ps2StartStatus = STATUS_SUCCESS;
    Ps2Start = 1;
    Ps2StartType = REG_DWORD;
    NotifyOnQuery = FALSE;
    ConnectPending = 1;
}

static void StartPs2(void)
{
    Ps2Image.Init(NULL);
    Ps2Present = TRUE;
    Ps2Image.Service(TRUE);
}

static void StartSmb(void)
{
    PlatImage.Init(NULL);
    SmbPresent = TRUE;
    PlatImage.Service(TRUE);
}

static void TestUnreadableI8042Start(NTSTATUS Status)
{
    Reset();
    I8042StartStatus = Status;
    CombinedImage.Init(NULL);
    CombinedImage.Service(TRUE);
    Check(!Ps2Input && DirectProbes == 0 && ElanProbes == 0,
          "an unreadable i8042prt Start leaves the controller and holds direct discovery");
    CombinedImage.Shutdown();
}

/* A boot with both services enabled is the stock machine: RDCPS2 loads but
 * publishes no port, so the class drivers see only i8042prt's. */
static void TestStockOwner(void)
{
    static const struct { ULONG start, mode; NTSTATUS key, value; BOOLEAN ports; } cases[] = {
        { 0, 2, STATUS_SUCCESS, STATUS_SUCCESS, FALSE },
        { 1, 2, STATUS_SUCCESS, STATUS_SUCCESS, FALSE },
        { 3, 2, STATUS_SUCCESS, STATUS_SUCCESS, FALSE },
        { 4, 2, STATUS_ACCESS_DENIED, STATUS_SUCCESS, FALSE },
        { 4, 2, STATUS_SUCCESS, STATUS_ACCESS_DENIED, FALSE },
        { 4, 2, STATUS_SUCCESS, STATUS_OBJECT_NAME_NOT_FOUND, FALSE },
        { 4, 0, STATUS_SUCCESS, STATUS_SUCCESS, FALSE },
        { 4, 2, STATUS_SUCCESS, STATUS_SUCCESS, TRUE },
        { 1, 2, STATUS_OBJECT_NAME_NOT_FOUND, STATUS_SUCCESS, TRUE },
        { 1, 1, STATUS_SUCCESS, STATUS_SUCCESS, FALSE },
        { 4, 1, STATUS_SUCCESS, STATUS_SUCCESS, TRUE }
    };
    unsigned i, before;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        Reset();
        before = Ports;
        I8042Start = cases[i].start;
        I8042KeyStatus = cases[i].key;
        I8042StartStatus = cases[i].value;
        Ps2Mode = cases[i].mode;
        Ps2Image.Init(NULL);
        Ps2Image.Service(TRUE);
        Ps2Image.Service(FALSE);
        Check((Ports - before) == (cases[i].ports ? 1u : 0u),
              "stock owner: RDCPS2 publishes ports only when it drives the controller");
        Ps2Image.Shutdown();
    }
    Ps2Mode = 2;
}

static void TestBootProbe(void)
{
    Reset();
    Ps2KeyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    StartPs2();
    StartSmb();
    Check(DirectProbes == 0 && Takes == 0, "open PS/2 table blocks boot discovery before mouclass");
    PlatImage.Shutdown();

    Reset();
    StartSmb();
    Check(DirectProbes == 0 && Takes == 0, "configured PS/2 blocks discovery before it loads");
    StartPs2();
    PlatImage.Service(FALSE);
    Check(DirectProbes == 0 && Takes == 0, "late PS/2 notification precedes mouclass");
    PlatImage.Shutdown();

    Reset();
    Ps2KeyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    I8042Start = 1;
    StartSmb();
    Check(DirectProbes == 0 && ElanProbes == 0, "stock i8042prt blocks standalone discovery");
    PlatImage.Shutdown();

    Reset();
    Ps2KeyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    I8042KeyStatus = STATUS_ACCESS_DENIED;
    StartSmb();
    Check(DirectProbes == 0 && ElanProbes == 0, "unreadable i8042prt keeps discovery held");
    PlatImage.Shutdown();

    Reset();
    Ps2KeyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    StartSmb();
    Check(DirectProbes == 1 && ElanProbes == 1 && Takes == 0,
          "absent RDCPS2 and disabled i8042prt permit standalone discovery");
    PlatImage.Service(FALSE);
    Check(DirectProbes == 1 && ElanProbes == 1, "standalone discovery runs once");
    PlatImage.Shutdown();

    Reset();
    Ps2Start = 4;
    StartSmb();
    Check(DirectProbes == 1 && Takes == 0, "disabled service permits standalone boot discovery");
    PlatImage.Shutdown();

    Reset();
    Ps2StartStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    StartSmb();
    Check(DirectProbes == 0, "present service with missing Start keeps discovery held");
    PlatImage.Shutdown();

    Reset();
    Ps2KeyStatus = STATUS_ACCESS_DENIED;
    StartSmb();
    Check(DirectProbes == 0, "unreadable service configuration keeps discovery held");
    PlatImage.Shutdown();

    Reset();
    Ps2Start = 4;
    Ps2StartType = REG_BINARY;
    StartSmb();
    Check(DirectProbes == 0, "malformed Start keeps discovery held");
    PlatImage.Shutdown();

    Reset();
    Ps2Start = 4;
    NotifyOnQuery = TRUE;
    StartSmb();
    Check(DirectProbes == 0, "presence reported during the service check blocks discovery");
    PlatImage.Shutdown();
}

static void TestAnsweringOverride(BOOLEAN SmbFirst, BOOLEAN Take)
{
    int pass;

    Reset();
    AnsweringPad = TRUE;
    Override = 0x2D;
    SmbusMode = Take ? 2 : 1;  /* Mode 1 refuses a pad without an ACPI list match. */
    if (SmbFirst) {
        StartSmb();
        Check(DirectProbes == 0 && RmiAttaches == 0, "configured peer defers the boot override");
        StartPs2();
    } else {
        StartPs2();
        StartSmb();
    }
    PlatImage.Service(FALSE);
    Check(Ps2Input && DirectProbes == 0 && RmiAttaches == 0,
          "answering pad stays on PS/2 before the SMBus pointer port opens");
    PointerReady = TRUE;
    PlatImage.Service(FALSE);
    if (Take) {
        Check(Takes == 1 && F5Count == 1 && DirectProbes == 1 && RmiAttaches == 1 &&
              OwnsPad && State == PAD_SMBUS && SmbTpCount == 1 && Pads[0]->Ps2Io == &Io &&
              SmbInput && !Ps2Input, "answering override attaches once through PS/2 hand-off");
    } else {
        Check(Takes == 1 && Ps2Seen && Ps2Reply != 0 && F5Count == 0,
              "real take-over refuses an unlisted InterTouch pad before disabling reporting");
        for (pass = 0; pass < 3; pass++) {
            Check(Takes == 1 && DirectProbes == 0 && RmiAttaches == 0 && SmbTpCount == 0 &&
                  State == PAD_PS2 && Ps2Input && !SmbInput,
                  "refused hand-off leaves one PS/2 input source across service passes");
            PlatImage.Service(FALSE);
        }
    }
    PlatImage.Shutdown();
}

static void TestConfiguredPs2NeverLoads(ULONG Address)
{
    int pass;

    Reset();
    Ps2Start = 3;
    AnsweringPad = TRUE;
    Override = Address;
    StartSmb();
    Check(DirectProbes == 0 && ElanProbes == 0, "configured peer holds boot discovery");
    PointerReady = TRUE;
    for (pass = 0; pass < 3; pass++) {
        PlatImage.Service(FALSE);
        Check(Takes == 0 && DirectProbes == 0 && ElanProbes == 0 && RmiAttaches == 0 &&
              !Ps2Input && !SmbInput, "discovery stays held when the configured peer never loads");
    }
    PlatImage.Shutdown();
}

static void TestCombinedRefusedOverride(void)
{
    int pass;

    Reset();
    AnsweringPad = TRUE;
    SmbusMode = 1;  /* No ACPI list match. */
    Override = 0x2D;
    CombinedImage.Init(NULL);
    Check(Ps2Seen && Ps2Reply != 0 && F5Count == 0 && Ps2Input,
          "combined boot take-over refuses an unlisted InterTouch pad");
    for (pass = 0; pass < 3; pass++) {
        CombinedImage.Service((BOOLEAN)(pass == 0));
        Check(DirectProbes == 0 && RmiAttaches == 0 && SmbTpCount == 0 && Ps2Input && !SmbInput,
              "combined service holds the override after a refused take-over");
    }
    CombinedImage.Shutdown();
}

static void TestOverrideWithoutAux(void)
{
    Reset();
    AnsweringPad = TRUE;
    Override = 0x2D;
    StartPs2();
    Ps2Input = FALSE;
    StartSmb();
    Check(DirectProbes == 0 && RmiAttaches == 0, "check the running peer before probing");
    PointerReady = TRUE;
    PlatImage.Service(FALSE);
    Check(Takes == 0 && DirectProbes == 1 && RmiAttaches == 1 && SmbInput && !OwnsPad,
          "an SMBus-only pad attaches when the peer has no aux device");
    PlatImage.Shutdown();
}

static void TestOverrides(void)
{
    Reset();
    Override = 0x192D;
    Ps2KeyStatus = I8042KeyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    StartSmb();
    Check(DirectProbes == 1 && ElanProbes == 1, "split SMBus-only override probes both explicit addresses at boot");
    PlatImage.Service(FALSE);
    Check(DirectProbes == 1 && ElanProbes == 1, "split override probes once");
    PlatImage.Shutdown();

    Reset();
    I8042Start = 1;
    CombinedImage.Init(NULL);
    CombinedImage.Service(TRUE);
    Check(!Ps2Input && DirectProbes == 0 && ElanProbes == 0,
          "combined host leaves the aux port to i8042prt and holds discovery");
    CombinedImage.Shutdown();

    Reset();
    I8042Start = 1;
    /* This pad has no PS/2 side for the stock driver to decode. */
    AnsweringPad = TRUE;
    Override = 0x192D;
    CombinedImage.Init(NULL);
    CombinedImage.Service(TRUE);
    Check(!Ps2Input && SmbInput && RmiAttaches == 1 && DirectProbes == 1 && ElanProbes == 1,
          "combined override attaches an SMBus-only pad alongside i8042prt");
    CombinedImage.Shutdown();
}

static void StateTable(void)
{
    static const int expected[4][5] = {
        { PAD_HANDING, -1, -1, -1, -1 },
        { -1, PAD_SMBUS, PAD_PS2, -1, -1 },
        { -1, -1, -1, PAD_RETURNING, -1 },
        { -1, -1, -1, -1, PAD_PS2 }
    };
    int s, e;

    for (s = 0; s < 4; s++) {
        for (e = 0; e < 5; e++) {
            PAD_STATE state = (PAD_STATE)s;
            int next = expected[s][e];
            int allowed = NtPadTransition(&state, (PAD_EVENT)e);

            Check(allowed == (next >= 0) && state == (PAD_STATE)(next < 0 ? s : next),
                  "state table permits only the recorded transitions");
        }
    }
}

static void TestI2cTransport(void)
{
    I2C_BUS opened;
    PFILE_OBJECT file;

    Check(!NtI2cOpen(&opened, &file) && file == NULL, "I2C provider can be absent");
    I2cPresent = TRUE;
    Pending = TRUE;
    Check(NtI2cOpen(&opened, &file) && file == &I2cObject &&
          I2cRefs == 1 && I2cTableRefs == 1, "pending I2C query completes and acquires both references");
    if (file != NULL) NtI2cClose(&opened, file);
    Check(I2cRefs == 0 && I2cTableRefs == 0, "I2C close releases both references");
    TestI2c.Size--;
    Check(!NtI2cOpen(&opened, &file) && file == NULL && I2cRefs == 0 &&
          I2cTableRefs == 0, "I2C transport refuses and releases a smaller table");
    TestI2c.Size++;
    TestI2c.Version++;
    Check(!NtI2cOpen(&opened, &file) && file == NULL && I2cRefs == 0 &&
          I2cTableRefs == 0, "I2C transport refuses and releases another version");
    TestI2c.Version--;

    Request.RequestorMode = UserMode;
    Check(NtI2cQuery(&Request, &TestI2c) == STATUS_INVALID_DEVICE_REQUEST &&
          Request.IoStatus.Information == 0, "I2C provider rejects direct user requests");
    Request.RequestorMode = KernelMode;
    Stack.MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Check(NtI2cQuery(&Request, &TestI2c) == STATUS_INVALID_DEVICE_REQUEST,
          "I2C provider requires an internal query");
    Stack.MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_PLAT_PAD_QUERY;
    Check(NtI2cQuery(&Request, &TestI2c) == STATUS_INVALID_DEVICE_REQUEST,
          "I2C provider rejects the pad query");
}

static void TestSkew(void)
{
    unsigned before = Ports;

    Reset();
    PlatNtPresent = TRUE;
    Ps2Image.Init(NULL);
    Ps2Image.Service(TRUE);
    Ps2Image.Poll();
    Ps2Image.Shutdown();
    Check(Ports == before && !Ps2Input && !PlatformRefs, "platnt blocks legacy PS/2");

    before = Ports;
    Reset();
    PlatNtPresent = FALSE;
    PlatPs2Present = TRUE;
    Ps2Image.Init(NULL);
    Ps2Image.Service(FALSE);
    Check(Ports == before && !Ps2Input && !PlatformRefs, "platps2 blocks legacy PS/2");
    PlatPs2Present = FALSE;

    before = Ports;
    Reset();
    PlatNtLoaded = TRUE;
    PlatImage.Init(NULL);
    PlatImage.Service(TRUE);
    PlatImage.Poll();
    PlatImage.Shutdown();
    Check(Ports == before && !Inited && !PlatformRefs, "loaded anonymous platnt blocks legacy SMBus");
    PlatNtLoaded = FALSE;

    before = Ports;
    Reset();
    StartPs2();
    StartSmb();
    Check(Ports == before + 2 && Ps2Input && Inited, "legacy startup without platform input");
}

int __cdecl main(void)
{
    PAD_PS2_IF opened;
    int before;

    StateTable();
    TestBootProbe();
    TestUnreadableI8042Start(STATUS_OBJECT_NAME_NOT_FOUND);
    TestUnreadableI8042Start(STATUS_ACCESS_DENIED);
    TestStockOwner();
    TestOverrides();
    TestCombinedRefusedOverride();
    TestAnsweringOverride(FALSE, TRUE);
    TestAnsweringOverride(TRUE, TRUE);
    TestAnsweringOverride(FALSE, FALSE);
    TestAnsweringOverride(TRUE, FALSE);
    TestConfiguredPs2NeverLoads(0);
    TestConfiguredPs2NeverLoads(0x2D);
    TestOverrideWithoutAux();
    Reset();
    StartPs2();
    Check(Ps2Input && Takes == 0, "PS/2 alone keeps input");
    before = AuxTakes;
    Ps2Image.Service(FALSE);
    CheckAuxPass(before, "aux lock covers one service pass");
    StartSmb();
    PointerReady = TRUE;
    before = AuxTakes;
    PlatImage.Service(FALSE);
    CheckAuxPass(before, "aux lock covers one hand-over");
    Check(Takes == 1 && !Ps2Input && SmbInput && State == PAD_SMBUS, "SMBus starts second");
    AllowReturn = FALSE;
    PlatImage.Suspend();
    before = AuxTakes;
    PlatImage.Resume();
    CheckAuxPass(before, "aux lock covers one refused give-back");
    Check(Returns == 1 && State == PAD_RETURNING && Ps2References == 1,
          "failed wake give-back keeps the reference and return state");
    AllowReturn = TRUE;
    before = AuxTakes;
    PlatImage.Resume();
    CheckAuxPass(before, "aux lock covers one successful give-back");
    PlatImage.Service(FALSE);
    Check(Returns == 2 && State == PAD_PS2 && Ps2Input && !SmbInput, "give-back restores PS/2");
    Check(Ps2Refs == 0 && Ps2References == 0, "successful give-back releases both references");
    PlatImage.Shutdown();

    Reset();
    StartSmb();
    Check(Takes == 0 && Ps2File == NULL, "SMBus alone cannot take a PS/2 pad");
    StartPs2();
    Check(Wake && Ps2Input && SmbRefs == 0 && References == 0, "late start notifies without retaining SMBus");
    Pending = TRUE;
    PointerReady = FALSE;
    PlatImage.Service(FALSE);
    Check(Takes == 0 && Ps2Input, "late take-over waits for an open SMBus pointer port");
    PointerReady = TRUE;
    PlatImage.Service(FALSE);
    Check(Takes == 1 && SmbInput && State == PAD_SMBUS, "late connection uses the running SMBus worker");
    before = AuxTakes;
    Ps2Image.Shutdown();
    CheckAuxPass(before, "aux lock covers one shutdown");
    PlatImage.Shutdown();
    Check(Returns == 1 && State == PAD_PS2 && Ps2Input, "SMBus shutdown gives back after PS/2 shutdown");

    Reset();
    StartPs2();
    AllowTake = FALSE;
    StartSmb();
    PointerReady = TRUE;
    PlatImage.Service(FALSE);
    Check(Takes == 1 && Ps2Input && State == PAD_PS2 && Ps2File == NULL && DirectProbes == 0,
          "failed take-over leaves PS/2 active and skips standalone discovery");
    PlatImage.Shutdown();

    Reset();
    StartPs2();
    Small = TRUE;
    StartSmb();
    PointerReady = TRUE;
    PlatImage.Service(FALSE);
    Check(Takes == 0 && Ps2Input && Ps2Refs == 0 && Ps2References == 0,
          "smaller table refused before taking any interface reference");
    opened = Ps2Interface;
    opened.Header.Version++;
    Check(!NtPadValid(&opened.Header, sizeof(opened), sizeof(opened)), "unknown version refused");
    Check(!NtPadValid(&Ps2Interface.Header, sizeof(PAD_IF_HEADER), sizeof(opened)), "short transfer refused");
    PlatImage.Shutdown();

    Check(wcscmp(Ps2Image.DeviceName, L"\\Device\\RdcPs2Pad") == 0 &&
          wcscmp(PlatImage.DeviceName, L"\\Device\\RdcSmbPad") == 0,
          "legacy pad providers publish the RDC hand-off device names");

    TestI2cTransport();
    TestSkew();
    printf("RESULT tpadif %s\n", Failures ? "FAIL" : "PASS");
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
