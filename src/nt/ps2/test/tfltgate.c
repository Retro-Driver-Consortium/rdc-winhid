/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfltgate.c - host fixture of the FocalTech gate and the owned bare mouse in
 * the 2000 to 7 filter (record 0027 section 3.2), and of the absolute sink
 * for the Lifebook touch screen (section 7), and of its single send for a
 * Sentelic pad (section 6.3). The real wdmps2.c runs with the
 * real PS/2 core against the scripted device of focaldev.h; i8042prt is
 * played here: it sets the mouse up byte by byte, hands every byte to the
 * filter's hook first and frames what the hook leaves it.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include "wdm/wdm.h"
#include "ntdd8042.h"
#include "rdchctl_nt.h"
#include "focaldev.h"

static int Fails;
static void check(int ok, const char *what)
{
    if (!ok) Fails++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

/* ---- the kernel ---- */
static FOCALDEV Dev;
static ULONG Now, StallUs;
static int Synchronized, Dead;
static char Log[4096];
ULONG UsbDebugLevel = LOG_INFO;

static void (*OnTime)(void);            /* another processor runs meanwhile */
ULONG OsTimeMs(void)
{
    void (*act)(void) = OnTime;

    OnTime = NULL;
    if (act) act();
    return Now;
}
void UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int UsbFormat(char *b, int size, const char *f, ...)
{
    va_list ap;
    int n;
    va_start(ap, f);
    n = vsnprintf(b, (size_t)size, f, ap);
    va_end(ap);
    return n;
}
void UsbLog(ULONG level, const char *f, ...)
{
    size_t n = strlen(Log);
    va_list ap;
    (void)level;
    va_start(ap, f);
    if (n < sizeof(Log)) vsnprintf(Log + n, sizeof(Log) - n, f, ap);
    va_end(ap);
}
static ULONG WantTouchpad = 1, WantByd;
ULONG OsGetConfig(const char *name, ULONG d)
{
    return strcmp(name, "Ps2Touchpad") ? d : WantTouchpad;
}
void *OsAlloc(ULONG n) { return calloc(1, n); }
void OsFree(void *p) { free(p); }

/* A keyboard byte waits in the controller for i8042prt; only a filter that
   polls the port can take it. */
static int KeyWaits;
static unsigned KeysTaken;
static unsigned HoldReplies;            /* bytes to leave in the device (a slow self test) */
static LONG BusyUs[2];                  /* the controller keeps the filter's next D4 or byte, or is busy before it */
static void (*WhileBusy)(void);         /* another processor acts meanwhile */
static int BusyAt;                      /* 0 before the D4, 1 between it and its byte */
static int InputHeld;
static int input_full(void);
UCHAR READ_PORT_UCHAR(PUCHAR port)
{
    if (KeyWaits) {
        if ((size_t)port == 0x64) return 0x01;
        KeyWaits = 0;
        KeysTaken++;
        return 0x1E;
    }
    if ((size_t)port == 0x64) return (UCHAR)((Dev.head - Dev.tail <= HoldReplies ? 0 : 0x21) | (input_full() ? 0x02 : 0));
    return (UCHAR)fd_get(&Dev);
}
/* the lock between the hook and the filter's own port work */
static unsigned Held, LockFaults, HookLocks, LooseWrites;
static int InHook;
void KeInitializeSpinLock(PKSPIN_LOCK l) { *l = 0; }
void KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK l)
{
    if (*l || !Synchronized) LockFaults++;
    *l = 1;
    Held++;
    if (InHook) HookLocks++;
}
void KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK l)
{
    if (!*l) LockFaults++;
    *l = 0;
    Held--;
}
static int GoneAt = -1, SleepAt = -1;   /* removal or suspend behind this many bytes of the filter */
static void stopped(void);
static int AuxPrefix;
static int AtPrefix;                    /* 1 sleep, 2 removal, 3 i8042prt, right behind a D4 */
static unsigned PortWrites;             /* the filter's, D4 and bytes */
static int KbdShut;                     /* the keyboard interface (issue 0009) */
static unsigned KbdShuts, KbdLeftShut;
static unsigned ArmedWaits;             /* waits outside the lock while the next data byte goes to the mouse */
static unsigned LateWrites;             /* into a full input buffer */
static unsigned CutHolds = 2;           /* of its replies: 3 leaves the hook without any */
static int CutAt = -1;                  /* i8042prt restarts the mouse behind this many bytes of the filter */
static int AtEnable;                    /* the device moves this far as soon as it is enabled */
static void owner_restart(void);
static void prefix_event(void);
void WRITE_PORT_UCHAR(PUCHAR port, UCHAR v)
{
    PortWrites++;
    if (InputHeld) LateWrites++;
    if ((size_t)port == 0x64 && v == 0xAD) { KbdShut = 1; KbdShuts++; }
    if ((size_t)port == 0x64 && v == 0xAE) KbdShut = 0;
    if ((size_t)port == 0x64) {
        AuxPrefix = v == 0xD4;
        if (AuxPrefix && AtPrefix) prefix_event();
    }
    else if (AuxPrefix) {
        AuxPrefix = 0;
        if (!Held && !InHook) LooseWrites++;
        fd_write(&Dev, v);
        if ((GoneAt >= 0 && Dev.nsent == (unsigned)GoneAt) || (SleepAt >= 0 && Dev.nsent == (unsigned)SleepAt))
            stopped();
        if (v == 0xF4 && AtEnable) fd_motion(&Dev, AtEnable, 0, 0);
        if (CutAt >= 0 && Dev.nsent == (unsigned)CutAt) {
            CutAt = -1;
            Dev.tail = Dev.head;        /* a command ends what the device was sending */
            HoldReplies = CutHolds;
            owner_restart();
        }
    }
}
static int input_full(void)
{
    LONG *left = &BusyUs[AuxPrefix != 0];

    InputHeld = !InHook && !Dev.owner && *left > 0;
    if (InputHeld && WhileBusy && AuxPrefix == BusyAt) {
        void (*act)(void) = WhileBusy;

        WhileBusy = NULL;
        act();
    }
    return InputHeld;
}
/* The interrupt runs whenever the worker waits with the interrupts on. */
static void pump(void);
static __thread int OnStopper;
static void stopper_gives(void);
static ULONG HeldUs, LongestUs;         /* the wait inside the present and the longest synchronized section */
static void held(int on)
{
    Synchronized += on ? 1 : -1;
    if (on && Synchronized == 1) HeldUs = 0;
}
void KeStallExecutionProcessor(ULONG us)
{
    if (OnStopper) {                    /* it spins: the other processor goes on */
        stopper_gives();
        sched_yield();
        return;
    }
    if (BusyUs[AuxPrefix != 0] > 0) BusyUs[AuxPrefix != 0] -= (LONG)us;
    StallUs += us;
    while (StallUs >= 1000) { StallUs -= 1000; Now++; }
    if (Synchronized) {
        HeldUs += us;
        if (HeldUs > LongestUs) LongestUs = HeldUs;
    } else {
        if (AuxPrefix) ArmedWaits++;
        pump();
    }
}
void OsSleepMs(ULONG ms)
{
    if (Synchronized) {
        KeStallExecutionProcessor(ms * 1000);
        return;
    }
    if (AuxPrefix) ArmedWaits++;
    if (BusyUs[AuxPrefix != 0] > 0) BusyUs[AuxPrefix != 0] -= (LONG)ms * 1000;
    Now += ms;
    pump();
}
static void (*BeforeSync)(void);        /* i8042prt acts just before the filter holds it off */
static unsigned SyncSkip;               /* not at the first ones */
static void before_sync(void)
{
    void (*act)(void) = BeforeSync;

    if (act && SyncSkip) {
        SyncSkip--;
        return;
    }
    BeforeSync = NULL;
    if (act && !Synchronized) act();
}
BOOLEAN KeSynchronizeExecution(PKINTERRUPT i, PKSYNCHRONIZE_ROUTINE fn, PVOID ctx)
{
    BOOLEAN r;
    (void)i;
    before_sync();
    held(1);
    r = fn(ctx);
    held(0);
    return r;
}
LONG InterlockedExchange(PLONG p, LONG v) { LONG old = *p; *p = v; return old; }
void KeRaiseIrql(KIRQL n, KIRQL *o)
{
    *o = 0;
    if (n == HIGH_LEVEL) {
        before_sync();
        held(1);
    }
}
void KeLowerIrql(KIRQL o) { (void)o; if (Synchronized) held(0); }
void WdmLock(void) { }
void WdmUnlock(void) { }
NTSTATUS WdmComplete(PIRP i, NTSTATUS s, ULONG n) { (void)i; (void)n; return s; }
NTSTATUS WdmPass(WDM_EXT *x, PIRP i) { (void)x; (void)i; return STATUS_SUCCESS; }
NTSTATUS WdmForwardSync(PDEVICE_OBJECT d, PIRP i) { (void)d; (void)i; return STATUS_NOT_SUPPORTED; }
NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP i) { (void)d; (void)i; return STATUS_SUCCESS; }
PDEVICE_OBJECT IoGetAttachedDeviceReference(PDEVICE_OBJECT d) { return d; }
PIRP IoAllocateIrp(CCHAR s, BOOLEAN q) { (void)s; (void)q; return NULL; }
void IoFreeIrp(PIRP i) { (void)i; }
void ObDereferenceObject(PVOID p) { (void)p; }
void ExFreePool(PVOID p) { (void)p; }
BOOLEAN NtMouseInvertWheel(void) { return 1; }
void NtChannelMouse(RDC_MOUSE_ROUTE *r, unsigned short *f, LONG w, LONG *p) { (void)r; (void)f; (void)w; (void)p; }
void RdcApplyLevel(void) { }

/* the PDO's ids and the kernel's system strings */
static const WCHAR *HardwareIds, *CompatibleIds;
static ULONG HardwareBytes, CompatibleBytes, PropertyReads;
#define IDS(text) text, sizeof(text)
NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT pdo, DEVICE_REGISTRY_PROPERTY prop, ULONG size, PVOID data, PULONG length)
{
    const WCHAR *ids = prop == DevicePropertyHardwareID ? HardwareIds : CompatibleIds;
    ULONG bytes = prop == DevicePropertyHardwareID ? HardwareBytes : CompatibleBytes;

    (void)pdo;
    PropertyReads++;
    if (!ids) return STATUS_OBJECT_NAME_NOT_FOUND;
    *length = bytes;
    if (size < bytes) return STATUS_BUFFER_TOO_SMALL;
    memcpy(data, ids, bytes);
    return STATUS_SUCCESS;
}
static ULONG wide(const WCHAR *s) { ULONG n = 0; while (s[n]) n++; return n; }
static int same(const WCHAR *a, const WCHAR *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
void RtlInitUnicodeString(PUNICODE_STRING d, const WCHAR *s)
{ d->Buffer = (PWSTR)s; d->Length = d->MaximumLength = (unsigned short)(wide(s) * sizeof(WCHAR)); }
BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING a, PUNICODE_STRING b, BOOLEAN i) { (void)i; return same(a->Buffer, b->Buffer); }
static const WCHAR *Maker, *Product, *Board;
static ULONG SystemAt, SystemOpens;     /* the kernel makes the key at this time, */
static ULONG ProductAt;                 /* and the product name at this one */
NTSTATUS ZwOpenKey(PHANDLE key, ACCESS_MASK access, OBJECT_ATTRIBUTES *attr)
{
    (void)access;
    SystemOpens++;
    if (!Product || (LONG)(Now - SystemAt) < 0 || !same(attr->Name->Buffer, L"\\Registry\\Machine\\Hardware\\Description\\System\\BIOS"))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *key = (HANDLE)1;
    return STATUS_SUCCESS;
}
NTSTATUS ZwEnumerateKey(HANDLE k, ULONG i, KEY_INFORMATION_CLASS c, PVOID d, ULONG s, PULONG l)
{ (void)k; (void)i; (void)c; (void)d; (void)s; (void)l; return STATUS_OBJECT_NAME_NOT_FOUND; }
NTSTATUS ZwQueryValueKey(HANDLE k, PUNICODE_STRING name, KEY_VALUE_INFORMATION_CLASS c, PVOID data, ULONG size, PULONG length)
{
    PKEY_VALUE_PARTIAL_INFORMATION v = data;
    const WCHAR *s = same(name->Buffer, L"SystemManufacturer") ? Maker :
                     same(name->Buffer, L"SystemProductName") && (LONG)(Now - ProductAt) >= 0 ? Product :
                     same(name->Buffer, L"BaseBoardProduct") ? Board : NULL;
    ULONG bytes;

    (void)k; (void)c;
    if (!s) return STATUS_OBJECT_NAME_NOT_FOUND;
    bytes = (wide(s) + 1) * (ULONG)sizeof(WCHAR);
    *length = (ULONG)offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + bytes;
    if (size < *length) return STATUS_BUFFER_OVERFLOW;
    v->Type = REG_SZ;
    v->DataLength = bytes;
    memcpy(v->Data, s, bytes);
    return STATUS_SUCCESS;
}
NTSTATUS ZwClose(HANDLE k) { (void)k; return STATUS_SUCCESS; }

#define PS2_NT_CLOCK_TEST
#include "wdmps2.c"
/* The driver's own is part of the live data, which this build leaves out. */
int StickHeld(PFLT *F) { return F->Scroll.Held || ((F->Prev | F->Pad.StickButtons) & 4); }
#include "ps2priv.h"
#include "gateengine.h"

/* ---- the class driver ---- */
static unsigned Events, FromOwner;
static int InOwner;
static LONG SumX, SumY;
static MOUSE_INPUT_DATA Last;
static unsigned Buttons;
static void ClassService(PDEVICE_OBJECT d, PMOUSE_INPUT_DATA s, PMOUSE_INPUT_DATA e, PULONG used)
{
    (void)d;
    for (; s < e; s++) {
        Events++;
        if (InOwner) FromOwner++;
        Last = *s;
        if (!(s->Flags & MOUSE_MOVE_ABSOLUTE)) { SumX += s->LastX; SumY += s->LastY; }
        if (s->ButtonFlags & UMOU_LEFT_DOWN) Buttons |= 1;
        if (s->ButtonFlags & UMOU_LEFT_UP) Buttons &= ~1U;
        if (s->ButtonFlags & UMOU_RIGHT_DOWN) Buttons |= 2;
        if (s->ButtonFlags & UMOU_RIGHT_UP) Buttons &= ~2U;
        (*used)++;
    }
}

/* ---- i8042prt ---- */
/* its set-up of an XP system: reset, id, resolution, scaling and status, the
   wheel knock, rate, enable */
static const UCHAR OwnerSetup[] = {
    0xFF, 0xF2, 0xE8, 3, 0xE6, 0xE6, 0xE6, 0xE9, 0xF3, 200, 0xF3, 100, 0xF3, 80, 0xF2, 0xF3, 100, 0xF4
};
static struct { DEVICE_OBJECT dev; WDM_EXT x; PFLT f; } Fdo;
static DEVICE_OBJECT Pdo;
#define F (&Fdo.f)
static CONNECT_DATA Class;
static INTERNAL_I8042_HOOK_MOUSE Hook;
static MOUSE_STATE OwnState;
static MOUSE_RESET_SUBSTATE OwnSub;
static unsigned OwnAt, OwnNeed, OwnGot, OwnReady;
static UCHAR OwnId, OwnPkt[4];
static unsigned OwnCount, OwnBytes;

static void owner_write(UCHAR b)
{
    Dev.owner = 1;
    fd_write(&Dev, b);
    Dev.owner = 0;
}
static unsigned owner_replies(UCHAR b, int arg)
{
    if (arg) return 1;
    return b == 0xFF ? 3 : b == 0xF2 ? 2 : b == 0xE9 ? 4 : 1;
}
static void owner_send(void)
{
    static UCHAR previous;
    UCHAR b = OwnerSetup[OwnAt];

    OwnNeed = owner_replies(b, previous == 0xE8 || previous == 0xF3);
    previous = OwnNeed == 1 && (previous == 0xE8 || previous == 0xF3) ? 0 : b;
    OwnGot = 0;
    owner_write(b);
}
static void owner_restart(void)
{
    OwnState = MouseResetting;
    OwnSub = ExpectingReset;
    OwnAt = 0;
    OwnReady = 0;
    owner_send();
}
static void owner_byte(UCHAR b)
{
    MOUSE_INPUT_DATA d;
    ULONG used = 0;

    if (OwnState == MouseResetting) {
        if (OwnerSetup[OwnAt] == 0xF2 && OwnGot == 1) OwnId = b;
        OwnGot++;
        if (OwnAt == 0) OwnSub = OwnGot < 2 ? ExpectingReset : OwnGot == 2 ? ExpectingResetId : ExpectingGetDeviceIdACK;
        if (OwnGot < OwnNeed) return;
        if (++OwnAt < sizeof(OwnerSetup)) {
            owner_send();
            return;
        }
        OwnState = MouseIdle;
        OwnReady = 1;
        OwnCount = 0;
        return;
    }
    if (OwnState == MouseExpectingACK) {
        if (b == 0xFA) OwnState = MouseIdle;
        return;
    }
    OwnBytes++;
    OwnPkt[OwnCount++] = b;
    if (OwnCount < (OwnId ? 4U : 3U)) return;
    OwnCount = 0;
    memset(&d, 0, sizeof(d));
    d.LastX = OwnPkt[1] - (OwnPkt[0] & 0x10 ? 256 : 0);
    d.LastY = -(OwnPkt[2] - (OwnPkt[0] & 0x20 ? 256 : 0));
    InOwner = 1;
    if (Class.ClassService) ((CLASS_SERVICE)Class.ClassService)(Class.ClassDeviceObject, &d, &d + 1, &used);
    InOwner = 0;
}
static unsigned HookBytes;
static int StateCopy;                   /* a filter in between hands a copy down */
/* the interrupt: every waiting byte, the filter's hook first */
static void pump(void)
{
    while (Dev.head - Dev.tail > HoldReplies) {
        UCHAR b = (UCHAR)fd_get(&Dev);
        BOOLEAN go = TRUE;
        MOUSE_STATE state = OwnState;

        if (Hook.IsrRoutine) {
            held(1);
            InHook = 1;
            Hook.IsrRoutine(Hook.Context, NULL, NULL, 0x21, &b, &go, StateCopy ? &state : &OwnState,
                            OwnState == MouseResetting ? &OwnSub : NULL);
            InHook = 0;
            HookBytes++;
            held(0);
        }
        if (go) owner_byte(b);
        Now += 1;
    }
}
/* the worker: service and poll each 10 ms */
static void run(ULONG ms)
{
    ULONG end = Now + ms;

    while ((LONG)(end - Now) > 0) {
        pump();
        Service(FALSE);
        pump();
        Poll();
        Now += 10;
    }
}

static NTSTATUS request(ULONG code, PVOID data, ULONG size)
{
    IRP irp;

    memset(&irp, 0, sizeof(irp));
    irp.Stack.MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    irp.Stack.Parameters.DeviceIoControl.IoControlCode = code;
    irp.Stack.Parameters.DeviceIoControl.Type3InputBuffer = data;
    irp.Stack.Parameters.DeviceIoControl.InputBufferLength = size;
    return FilterIoctl(&Fdo.x, &irp);
}

static unsigned AttachWrites;
static void attach(int family, int xp)
{
    INTERNAL_I8042_START_INFORMATION info;

    memset(&Fdo, 0, sizeof(Fdo));
    Fdo.dev.DeviceExtension = &Fdo.x;
    Fdo.x.Nt.Self = &Fdo.dev;
    Fdo.x.Pdo = &Pdo;
    fd_init(&Dev, family);
    Events = FromOwner = Buttons = 0;
    SumX = SumY = 0;
    OwnBytes = 0;
    HoldReplies = 0;
    Log[0] = 0;
    Dead = 0;
    PropertyReads = 0;
    KeyWaits = 0;
    KeysTaken = SystemOpens = 0;
    if (KbdShut) KbdLeftShut++;
    KbdShut = 0;
    LongestUs = 0;
    BusyUs[0] = BusyUs[1] = 0;
    AuxPrefix = InputHeld = 0;
    WhileBusy = NULL;
    BeforeSync = NULL;
    SyncSkip = 0;
    Now += 100000;
    FilterAttach(&Fdo.x);
    AttachWrites = Dev.writes;
    memset(&Hook, 0, sizeof(Hook));
    Class.ClassDeviceObject = &Pdo;
    Class.ClassService = (PVOID)ClassService;
    request(IOCTL_INTERNAL_MOUSE_CONNECT, &Class, sizeof(Class));
    request(IOCTL_INTERNAL_I8042_HOOK_MOUSE, &Hook, sizeof(Hook));
    info.Size = sizeof(info);
    info.InterruptObject = xp ? &Pdo : NULL;
    request(IOCTL_INTERNAL_I8042_MOUSE_START_INFORMATION, &info, sizeof(info));
    Pads.Flink = NULL;
    FilterStart(&Fdo.x);
    Init(NULL);
    Fdo.x.Active = TRUE;
    owner_restart();
    pump();
}

static void focal_ids(void)
{
    HardwareIds = L"ACPI\\FLT0101\0*FLT0101\0";
    HardwareBytes = sizeof(L"ACPI\\FLT0101\0*FLT0101\0");
    CompatibleIds = L"*PNP0F13\0";
    CompatibleBytes = sizeof(L"*PNP0F13\0");
    Product = NULL;
}

/* a set-up that fails: the owned bare state, from an idle device */
static void owned(int xp)
{
    focal_ids();
    attach(FD_FOCAL, xp);
    Dev.size_x = 0;
    run(2000);
}

static void healthy(int xp)
{
    unsigned char p[6];
    unsigned i;

    focal_ids();
    attach(FD_FOCAL, xp);
    check(!AttachWrites && F->Pad.Gate == PS2_GATE_FOCALTECH && PropertyReads == 4,
          "gate: answered from the hardware ids at attach, before any command");
    check(OwnReady && !Dev.nsent, "gate: i8042prt finishes its own set-up first");
    run(1000);
    check(F->Native && fd_sent(&Dev, 0) == 0xF2 && !Dev.bad,
          xp ? "native: Get Device ID, then the family's set-up alone" :
               "native: Windows 2000 needs no enable to start it");
    check(!F->RestorePending && fd_sent(&Dev, Dev.nsent - 1) == 0xF4, "native: reporting on, no owner restore pending");
    foc_touch(p, 1, 0);
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    foc_abs(p, 1, 800, 800, 1, 0);
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    run(300);                                   /* past the tap time */
    foc_rel(p, 1, 60, 40, 0, 0, 0, 0);
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    run(20);
    foc_rel(p, 1, 60, 40, 0, 0, 0, 0);
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    run(20);
    check(SumX > 0 && SumY < 0 && !FromOwner, "native: a finger moves the pointer through the class callback");
}

static void silent_id(void)
{
    focal_ids();
    attach(FD_FOCAL, 1);
    Dev.fail_at = (int)Dev.writes;              /* the filter's first command */
    Dev.fail_how = FD_FAIL_SILENT;
    run(1500);
    check(F->Native && !Dev.bad, "native: an unanswered Get Device ID does not stop the FocalTech path");
}

static void failed_setup(int xp)
{
    unsigned at, idle = 1, bare = 1, three = 1, owns = 1, clean = 1, first = 1;

    for (at = 0; at < 22; at++) {
        unsigned from;

        focal_ids();
        attach(FD_FOCAL, xp);
        from = Dev.writes;
        Dev.fail_at = (int)(from + first + at);  /* past the id */
        Dev.fail_how = FD_FAIL_REFUSE;
        if (at == 0) Dev.size_x = 0;            /* Set Defaults may fail: fail the size instead */
        run(1500);
        if (OwnId != 3) check(0, "failure: i8042prt used four-byte packets before");
        if (F->Native || F->Pad.Gate != PS2_GATE_OWNED_BARE || F->BareHold) idle = 0;
        if (Dev.nsent < 2 || fd_sent(&Dev, Dev.nsent - 2) != 0xFF || fd_sent(&Dev, Dev.nsent - 1) != 0xF4 ||
            Dev.id || Dev.native || !Dev.enabled) bare = 0;
        if (Dev.bad) clean = 0;
        fd_motion(&Dev, 5, -7, 1);
        fd_motion(&Dev, 2, 3, 1);
        run(30);
        if (SumX != 7 || SumY != 4 || Buttons != 1) three = 0;
        if (FromOwner || OwnBytes) owns = 0;
    }
    check(idle, "failure: an idle device completes the recovery, at every byte");
    check(bare, "failure: the recovery is a reset and an enable, back at three bytes");
    check(clean, "failure: no forbidden command from detection to recovery");
    check(three, "failure: three-byte packets reach the class callback after four-byte ones");
    check(owns, "failure: i8042prt gets none of the stream");
}

static void failed_recovery(void)
{
    static const struct { int skip, how; const char *step, *what; } steps[] = {
        { 0, FD_FAIL_REFUSE, "step 1", "give up: a refused recovery reset" },
        { 0, FD_FAIL_BAT, "step 2", "give up: a failed self test" },
        { 0, FD_FAIL_ID, "step 3", "give up: a wrong id" },
        { 1, FD_FAIL_REFUSE, "step 4", "give up: a refused enable" }
    };
    unsigned i;

    for (i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        unsigned sent;
        int quiet;

        owned(1);
        /* i8042prt restarts it; the recovery that follows fails */
        owner_restart();
        pump();
        Dev.fail_at = (int)Dev.writes + steps[i].skip;
        Dev.fail_how = steps[i].how;
        Log[0] = 0;
        run(1500);
        sent = Dev.nsent;
        Events = 0;
        Dev.enabled = 1;
        fd_motion(&Dev, 9, 9, 1);
        run(3000);
        quiet = Dev.nsent == sent && !Events && F->BareHold && !OwnBytes;
        check(quiet && strstr(Log, steps[i].step) != NULL && !Dev.bad, steps[i].what);
        fd_self_reset(&Dev);
        run(1500);
        fd_motion(&Dev, 4, 0, 0);
        run(30);
        check(!F->BareHold && Events && SumX && !Dev.id, "give up: a reset reply brings the device back");
    }
    /* a device that never recovers gets a bounded number of resets */
    owned(1);
    {
        unsigned resets = Dev.resets, n;

        for (n = 0; n < 8; n++) {
            Dev.fail_at = (int)Dev.writes;
            Dev.fail_how = FD_FAIL_BAT;
            fd_self_reset(&Dev);
            run(1500);
        }
        check(Dev.resets - resets <= BARE_TRIES, "give up: at most three resets in a row");
        Dev.fail_at = -1;
        owner_restart();
        run(3000);
        fd_motion(&Dev, 4, 0, 0);
        run(30);
        check(!F->BareHold && SumX == 4, "give up: a restart by i8042prt tries again");
    }
}

static void stream_reset(int xp)
{
    unsigned from;

    owned(xp);
    fd_motion(&Dev, 1, 0, 1);
    run(20);
    check(SumX == 1 && Buttons == 1, "reset: plain motion before");
    from = Dev.nsent;
    fd_self_reset(&Dev);
    run(60);
    fd_put(&Dev, 0x09);                         /* bytes behind the reset reply */
    fd_put(&Dev, 0x44);
    fd_put(&Dev, 0x00);
    fd_put(&Dev, 0x09);
    pump();
    Poll();
    check(SumX == 1 && F->BareHold && Buttons == 0, "reset: motion stops at the reset reply and the button goes up");
    run(300);
    check(Dev.nsent == from && SumX == 1, "reset: nothing is delivered while the recovery is due");
    AtEnable = 1;
    run(1500);
    AtEnable = 0;
    check(!F->BareHold && fd_only_bare(&Dev, from) && Dev.enabled && !Dev.bad,
          "reset: reset and enable bring it back");
    check(SumX == 2, "reset: a report right behind the enable is delivered");
    fd_motion(&Dev, 2, 0, 0);
    run(20);
    check(SumX == 4, "reset: delivery starts at a fresh packet");
    /* AA inside a packet is motion */
    from = Dev.resets;
    fd_put(&Dev, 0x18); fd_put(&Dev, 0xAA); fd_put(&Dev, 0x00);
    run(20);
    check(Dev.resets == from && SumX == 4 + 0xAA - 256 && !F->BareHold, "reset: AA 00 inside a packet is motion");
    run(100);
    fd_motion(&Dev, 1, 0, 0);
    run(1500);
    check(Dev.resets == from, "reset: AA 00 with motion behind it stays motion");
    /* and with nothing behind it, the button of a drag held */
    SumX = 0;
    fd_put(&Dev, 0x09); fd_put(&Dev, 0xAA); fd_put(&Dev, 0x00);
    run(2000);
    check(Dev.resets == from && SumX == 0xAA && Buttons == 1 && !F->BareHold,
          "reset: AA 00 that ends a packet is motion, however long the rest behind it");
    fd_motion(&Dev, 1, 0, 0);
    run(100);
    /* AA 00 5 is a report too: right button, vertical overflow, 0 across */
    fd_put(&Dev, 0xAA); fd_put(&Dev, 0x00);
    run(10);
    fd_put(&Dev, 0x05);
    run(10);
    check(Buttons == 2 && !F->BareHold, "reset: a third byte close behind AA 00 completes a report");
    fd_motion(&Dev, 1, 0, 0);
    run(1500);
    check(Dev.resets == from && !Buttons, "reset: and no reset follows it");
    /* a poll that comes late finds the pair and other bytes behind it */
    SumX = 0;
    fd_self_reset(&Dev);
    pump();
    Now += 100;
    fd_put(&Dev, 0x08); fd_put(&Dev, 0x08);
    fd_put(&Dev, 0x09); fd_put(&Dev, 0x44); fd_put(&Dev, 0x00);
    pump();
    Poll();
    check(F->BareHold && !SumX && !Buttons, "reset: a late poll delivers nothing behind the reset reply");
}

/* the reset reply comes when a report was cut off, after its first or its
   second byte */
static void stream_reset_inside(void)
{
    unsigned cut;

    for (cut = 1; cut <= 2; cut++) {
        unsigned from;

        owned(1);
        fd_motion(&Dev, 1, 0, 1);
        run(20);
        from = Dev.nsent;
        fd_put(&Dev, 0x09);
        if (cut == 2) fd_put(&Dev, 0x02);
        run(300);                               /* its self test */
        fd_self_reset(&Dev);
        run(200);
        check(Dev.nsent == from, "reset inside: nothing is sent before the silence");
        run(1500);
        check(fd_only_bare(&Dev, from) && Dev.enabled && !F->BareHold,
              cut == 1 ? "reset inside: found behind one byte of a report" : "reset inside: found behind two bytes of a report");
        SumX = 0;
        fd_motion(&Dev, 3, 0, 0);
        run(20);
        check(SumX == 3 && !Buttons, "reset inside: motion again");
    }
}

/* the waits of the whole transaction: a self test that never comes, with the
   interrupts on and a key pressed meanwhile */
static void waits(int xp)
{
    focal_ids();
    attach(FD_FOCAL, xp);
    Dev.fail_at = (int)Dev.writes + 2;          /* the reset of the family's set-up */
    Dev.fail_how = FD_FAIL_TAIL;
    LongestUs = 0;
    run(4000);
    check(F->Pad.Gate == PS2_GATE_OWNED_BARE && !F->BareHold && Dev.enabled, "waits: a missing self test ends in the bare mouse");
    check(LongestUs < 1000, xp ? "waits: no reply is waited for with the interrupts held" :
                                 "waits: nor on Windows 2000");
    owner_restart();
    pump();
    LongestUs = 0;
    Dev.fail_at = (int)Dev.writes;
    Dev.fail_how = FD_FAIL_TAIL;
    run(4500);
    check(F->BareHold && F->BareFault == PS2_BARE_NO_BAT && LongestUs < 1000, "waits: nor in the recovery");
    Dev.fail_at = -1;
    fd_self_reset(&Dev);
    run(1500);
    check(!F->BareHold && Dev.enabled, "waits: a late reset reply is answered");
}

/* a byte of the keyboard is i8042prt's to read */
static void keyboard(void)
{
    focal_ids();
    attach(FD_FOCAL, 1);
    KeyWaits = 1;
    run(3000);
    check(F->Native && KeyWaits && !KeysTaken, "waits: a waiting key is left to i8042prt");
}

/* i8042prt restarts the mouse in the moment the filter begins */
static unsigned RestartSent, RestartPorts;
static int untouched(void) { return Dev.nsent == RestartSent && PortWrites == RestartPorts; }
static void restart_now(void)
{
    RestartSent = Dev.nsent;
    RestartPorts = PortWrites;
    owner_restart();
    HoldReplies = 2;                            /* its self test takes a while */
    pump();
}
/* the same, and no reply has come yet: the hook knows nothing */
static void restart_unseen(void)
{
    RestartSent = Dev.nsent;
    RestartPorts = PortWrites;
    Dev.tail = Dev.head;                        /* a command ends what the device was sending */
    HoldReplies = 3;
    owner_restart();
}
static void stopped(void)
{
    RestartSent = Dev.nsent;
    RestartPorts = PortWrites;
    if (SleepAt >= 0) Fdo.x.Sleeping = TRUE;
    else Fdo.x.Gone = TRUE;
    GoneAt = SleepAt = -1;
}
static void remove_now(void) { stopped(); }
static void prefix_event(void)
{
    if (AtPrefix == 1) Fdo.x.Sleeping = TRUE;
    else if (AtPrefix == 2) Fdo.x.Gone = TRUE;
    else F->ResetBytes++;                       /* the hook saw a reset of i8042prt's */
    AtPrefix = 0;
}

/* i8042prt begins, or the removal does, before each synchronized step of the
   filter */
static void between(int xp, int bare, int removal)
{
    unsigned at, silent = 1, back = 1;

    LockFaults = LooseWrites = HookLocks = HookBytes = 0;
    for (at = 0; at < 200; at++) {
        if (bare) {
            owned(xp);
            fd_self_reset(&Dev);
        } else {
            focal_ids();
            attach(FD_FOCAL, xp);
        }
        SyncSkip = at;
        BeforeSync = removal ? remove_now : restart_unseen;
        run(2500);
        if (BeforeSync) break;                  /* there are no more */
        if (!untouched()) silent = 0;
        if (removal) continue;
        HoldReplies = 0;
        run(4000);
        if (Dev.bad || !OwnReady || OwnId != 3 ||
            (bare ? F->BareHold || F->BareTries || !fd_only_bare(&Dev, RestartSent) : !F->Native)) back = 0;
    }
    BeforeSync = NULL;
    check(at > (bare ? 3U : 24U) && at < 200, "between: every step was tried");
    check(silent, removal ? "between: nothing is written once the removal has begun" :
                            "between: nothing is written into i8042prt's set-up before its first reply");
    check(back, "between: the filter's own set-up follows when i8042prt is done");
    check(!LockFaults && !LooseWrites && !Held, "between: every byte is written under the lock");
    check(HookLocks >= HookBytes, "between: which the hook takes for each byte");
}

/* the removal or a suspend comes while a reply is waited for */
static void stopped_inside(int suspend)
{
    unsigned at, silent = 1, back = 1;

    for (at = 1; at < 60; at++) {
        focal_ids();
        attach(FD_FOCAL, 1);
        if (suspend) SleepAt = (int)(Dev.nsent + at);
        else GoneAt = (int)(Dev.nsent + at);
        run(2500);
        if (GoneAt >= 0 || SleepAt >= 0) break;
        if (Dev.nsent != RestartSent || F->Pad.Gate != PS2_GATE_FOCALTECH) silent = 0;
        if (!suspend) continue;
        FilterSuspend(&Fdo.x);
        fd_reset_state(&Dev);
        Fdo.x.Sleeping = FALSE;
        FilterResume(&Fdo.x);
        owner_restart();
        run(4000);
        if (!F->Native || Dev.bad) back = 0;
    }
    GoneAt = SleepAt = -1;
    check(at == 24 && silent, suspend ? "stopped: a suspend ends the transaction, not the family" :
                                        "stopped: a removal ends the transaction, no recovery follows");
    if (suspend) check(back, "stopped: the pad is native again after the resume");
}

/* i8042prt gave its set-up up in the middle and keeps the state */
static void abandoned(void)
{
    unsigned from;

    focal_ids();
    attach(FD_FOCAL, 1);
    OwnState = MouseExpectingACK;
    from = Dev.nsent;
    run(15000);
    check(Dev.nsent == from, "abandoned: i8042prt is waited for");
    run(10000);
    check(F->Native, "abandoned: but not for ever");
}

/* a filter of another mouse attaches on another processor meanwhile */
static void attach_other(void)
{
    static struct { DEVICE_OBJECT dev; WDM_EXT x; PFLT f; } other;
    static DEVICE_OBJECT pdo;
    const WCHAR *ids = HardwareIds;
    ULONG bytes = HardwareBytes;

    memset(&other, 0, sizeof(other));
    other.x.Nt.Self = &other.dev;
    other.x.Pdo = &pdo;
    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    FilterAttach(&other.x);
    check(other.f.Gate == PS2_GATE_OPEN, "two: the other mouse is open");
    HardwareIds = ids;
    HardwareBytes = bytes;
}
static void two_attach(void)
{
    focal_ids();
    OnTime = attach_other;
    attach(FD_FOCAL, 1);
    check(F->Gate == PS2_GATE_FOCALTECH && F->Pad.Gate == PS2_GATE_FOCALTECH, "two: each device answers for itself");
    run(1500);
    check(F->Native && !Dev.bad, "two: and is served by its family");
}

/* the controller is busy, before the D4 or with it, and i8042prt or the
   removal begins meanwhile */
static void busy(int xp)
{
    unsigned at, silent = 1, back = 1, gone = 1;

    LateWrites = 0;
    focal_ids();
    attach(FD_FOCAL, xp);
    LongestUs = 0;
    BusyUs[0] = 15000;
    run(1500);
    check(F->Native && !Dev.bad && BusyUs[0] <= 0, "busy: a slow controller is waited for");
    check(LongestUs < 1000 && !LateWrites, "busy: with the interrupts on");
    attach(FD_FOCAL, xp);
    ArmedWaits = 0;
    BusyUs[1] = 15000;
    run(1500);
    check(F->Native && !Dev.bad && BusyUs[1] <= 0 && !LateWrites, "busy: so is one that takes the D4 late");
    check(!ArmedWaits, "busy: which lets no keyboard byte in between");
    attach(FD_FOCAL, xp);
    LongestUs = 0;
    BusyUs[0] = 1000000000;
    run(3000);
    check(!Dev.nsent && !F->Native && LongestUs < 1000, "busy: a dead controller holds the interrupts no longer");
    attach(FD_FOCAL, xp);
    LongestUs = 0;
    BusyUs[1] = 1000000000;
    run(3000);
    check(!Dev.nsent && !F->Native && LongestUs <= PORT_PAIR_US + 1000, "busy: nor one that never takes the D4");
    for (at = 0; at < 2; at++) {
        attach(FD_FOCAL, xp);
        BusyAt = (int)at;
        BusyUs[at] = 500;
        WhileBusy = restart_unseen;
        run(2500);
        if (WhileBusy || !untouched()) silent = 0;
        HoldReplies = 0;
        run(4000);
        if (Dev.bad || !OwnReady || OwnId != 3 || !F->Native) back = 0;
        attach(FD_FOCAL, xp);
        BusyUs[at] = 500;
        WhileBusy = remove_now;
        run(2500);
        /* before the D4 nothing more; a D4 that is out gets its byte, and only that */
        if (WhileBusy || (at ? Dev.nsent != RestartSent + 1 || PortWrites != RestartPorts + 1 || AuxPrefix : !untouched()))
            gone = 0;
    }
    check(silent, "busy: nothing is written into a set-up of i8042prt that began in the wait");
    check(back, "busy: the filter's own set-up follows");
    check(gone, "busy: a removal in the wait gets at most the byte a D4 is waiting for");
}

/* 28 FA 00: motion down, which holds the value of an acknowledgement */
static void motion_fa(void)
{
    fd_put(&Dev, 0x28); fd_put(&Dev, 1); fd_put(&Dev, 0xFA); fd_put(&Dev, 0);
}
/* Windows 2000: the kick to a controller that takes no byte */
static void busy_kick(void)
{
    unsigned at, again = 0, armed = 0, motion = 1, held_long = 0;

    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    CompatibleIds = NULL;
    Product = NULL;
    for (at = 0; at < 2; at++) {
        attach(FD_MOUSE, 0);
        ArmedWaits = 0;
        LongestUs = 0;
        BusyUs[at] = 1000000000;
        BusyAt = (int)at;
        WhileBusy = motion_fa;
        run(700);
        if (F->Kick || F->Detections || strstr(Log, "does not answer") == NULL) armed = 1;
        if (LongestUs > PORT_PAIR_US + 1000) held_long = 1;
        if (ArmedWaits) again = 1;
        BusyUs[at] = AuxPrefix = 0;
        motion_fa();
        run(50);
        if (F->Detections || Dev.nsent || FromOwner != 2) motion = 0;
    }
    check(!armed, "kick: a byte that never went out is not waited for");
    check(motion, "kick: and motion is not taken for its acknowledgement");
    check(!again, "kick: a controller that never takes the D4 is not tried again");
    check(!held_long, "kick: nor are the interrupts held for the controller");
    attach(FD_MOUSE, 0);
    BusyUs[0] = BusyUs[1] = 15000;
    ArmedWaits = 0;
    run(520);
    check(F->Detections == 1 && Dev.nsent && !ArmedWaits, "kick: a slow controller gets it");
    run(4000);
    check(Dev.id == 3 && !F->RestorePending, "kick: and the detection runs");
}

/* i8042prt sets the mouse up again while a native click is held */
static void held_restart(int xp)
{
    unsigned char p[6];
    unsigned i;

    focal_ids();
    attach(FD_FOCAL, xp);
    run(1500);
    foc_abs(p, 1, 800, 800, 1, 1);
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    run(50);
    check(F->Native && Buttons == 1, "held: a native click is down");
    owner_restart();
    run(60);
    check(!F->Native && !Buttons, "held: it goes up when i8042prt sets the mouse up again");
    i = Events;
    run(200);
    check(Events == i, "held: once");
    run(2000);
    check(F->Native && !Buttons && !Dev.bad, "held: and stays up in the native mode after it");
}

/* the pad resets itself in the native mode */
static void native_reset(int xp)
{
    unsigned char p[6];
    unsigned from, i;

    focal_ids();
    attach(FD_FOCAL, xp);
    run(1500);
    foc_abs(p, 1, 800, 800, 1, 1);
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    run(50);
    check(Buttons == 1, "native reset: the button is down before");
    from = Dev.nsent;
    p[4] = 0xAA;                                /* a packet may end like it */
    p[5] = 0;
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    run(2000);
    check(Dev.nsent == from && F->Native, "native reset: AA 00 at the end of a packet is none");
    fd_self_reset(&Dev);
    run(200);
    check(Dev.nsent == from && F->Native, "native reset: silence behind the reply is waited for");
    run(200);
    check(!F->Native && !Buttons, "native reset: found, and the button goes up");
    run(1500);
    check(F->Native && Dev.native && Dev.enabled && !Dev.bad && Dev.nsent > from,
          "native reset: the family's set-up runs again");
}

static void race(void)
{
    unsigned n;

    BeforeSync = restart_now;
    for (n = 0; BeforeSync && n < 500; n++) run(10);
}
static void raced(int xp)
{
    owned(xp);
    fd_self_reset(&Dev);
    SyncSkip = 1;                               /* the first one asks for the recovery */
    race();
    run(400);
    check(untouched() && OwnState == MouseResetting, "race: no command once i8042prt has begun");
    HoldReplies = 0;
    run(4000);
    check(OwnReady && OwnId == 3 && !F->BareHold && fd_only_bare(&Dev, RestartSent) && !F->BareTries,
          "race: the recovery runs when i8042prt is done");
}
static void raced_open(int xp)
{
    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    CompatibleIds = NULL;
    Product = NULL;
    attach(FD_MOUSE, xp);
    race();
    run(400);
    check(!Dev.nsent && untouched() && OwnState == MouseResetting, "race: nor on the way to another pad's probes");
    HoldReplies = 0;
    run(4000);
    check(OwnReady && Dev.nsent && Dev.id == 3 && !F->RestorePending, "race: which run when i8042prt is done");
}

/* i8042prt restarts it behind the n-th byte of the filter's transaction */
static void cut_off(int bare, unsigned holds)
{
    unsigned at, clean = 1, replies = 1, back = 1;

    CutHolds = holds;
    for (at = 1; at < 60; at++) {
        unsigned cut;

        if (bare) {
            owned(1);
            fd_self_reset(&Dev);
        } else {
            focal_ids();
            attach(FD_FOCAL, 1);
        }
        CutAt = (int)(cut = Dev.nsent + at);
        run(1500);
        if (CutAt >= 0) break;                  /* the transaction was shorter */
        if (Dev.nsent != cut || OwnState != MouseResetting) clean = 0;
        HoldReplies = 0;
        run(100);
        if (!OwnReady || OwnId != 3) replies = 0;
        run(4000);
        if (Dev.bad) clean = 0;
        if (bare ? F->BareHold || !Dev.enabled || !fd_only_bare(&Dev, cut) || F->BareTries :
                   !F->Native || F->Pad.Gate != PS2_GATE_FOCALTECH) back = 0;
    }
    CutAt = -1;
    CutHolds = 2;
    check(at == (bare ? 3U : 24U) && clean, bare ? "cut off: the recovery sends nothing into i8042prt's set-up" :
                                                   "cut off: nor does the family's set-up");
    check(replies, bare ? "cut off: i8042prt gets its replies in the recovery" : "cut off: i8042prt gets its replies in the set-up");
    check(back, bare ? "cut off: the recovery runs again" : "cut off: the family's set-up runs again, the pad is native");
}

/* i8042prt restarts and leaves the device in four-byte mode, with motion */
static void restarted(int resume)
{
    ULONG sum;
    unsigned from;

    owned(1);
    fd_motion(&Dev, 10, 0, 1);
    fd_put(&Dev, 0x08);                         /* a frame cut off by the restart */
    run(20);
    sum = (ULONG)SumX;
    if (resume) {
        FilterSuspend(&Fdo.x);
        Fdo.x.Sleeping = TRUE;
        fd_reset_state(&Dev);
        Now += 5000;
        Fdo.x.Sleeping = FALSE;
        FilterResume(&Fdo.x);
        fd_motion(&Dev, 50, 0, 0);
    }
    from = Dev.nsent;
    owner_restart();
    pump();
    check(OwnReady && OwnId == 3 && Dev.id == 3 && Dev.nsent == from,
          resume ? "resume: i8042prt gets every reply of its own set-up" :
                   "restart: i8042prt gets every reply of its own set-up");
    fd_motion(&Dev, 60, 0, 0);
    run(100);
    fd_motion(&Dev, 60, 0, 2);
    run(100);
    check((ULONG)SumX == sum && Buttons == 0 && !FromOwner && !OwnBytes && F->BareHold,
          resume ? "resume: four-byte motion is delivered by nobody" : "restart: four-byte motion is delivered by nobody");
    run(1500);
    check(!F->BareHold && !Dev.id && Dev.enabled && fd_only_bare(&Dev, from) && F->Pad.Gate == PS2_GATE_OWNED_BARE,
          resume ? "resume: the recovery runs again" : "restart: the recovery runs again");
    fd_motion(&Dev, 5, 0, 2);
    run(30);
    check((ULONG)SumX == sum + 5 && Buttons == 2 && !FromOwner && !Dev.bad,
          resume ? "resume: three-byte motion again" : "restart: three-byte motion again");
}

/* a resume where the filter sees nothing of i8042prt's set-up */
static void resume_alone(void)
{
    unsigned from;

    owned(1);
    FilterSuspend(&Fdo.x);
    Fdo.x.Sleeping = TRUE;
    Now += 5000;
    from = Dev.nsent;
    Dev.id = 3;
    Fdo.x.Sleeping = FALSE;
    FilterResume(&Fdo.x);
    fd_motion(&Dev, 50, 0, 1);
    run(200);
    check(!SumX && !Buttons && !OwnBytes, "resume: motion waits for the recovery");
    run(1000);
    fd_motion(&Dev, 5, 0, 0);
    run(30);
    check(fd_only_bare(&Dev, from) && SumX == 5, "resume: the recovery runs without a restart by i8042prt");
}

static void enable_ack(void)
{
    unsigned from;

    owned(1);
    from = Dev.nsent;
    OwnState = MouseExpectingACK;               /* i8042prt sent an enable of its own */
    owner_write(0xF4);
    pump();
    check(OwnState == MouseIdle, "enable: i8042prt gets the acknowledgement it waits for");
    check(F->BareHold, "enable: and the recovery is due");
    run(1000);
    check(!F->BareHold && fd_only_bare(&Dev, from), "enable: the recovery runs once it is done");
}

static void slow_self_test(void)
{
    unsigned from;

    owned(1);
    from = Dev.nsent;
    owner_restart();
    HoldReplies = 2;                            /* AA 00 take 1.5 s */
    run(1500);
    check(Dev.nsent == from && OwnState == MouseResetting, "restart: the filter waits for i8042prt's self test");
    HoldReplies = 0;
    run(3500);
    check(OwnReady && !F->BareHold && fd_only_bare(&Dev, from), "restart: and recovers after the set-up behind it");
}

static void native_restart(void)
{
    focal_ids();
    attach(FD_FOCAL, 1);
    run(1000);
    owner_restart();
    pump();
    check(!F->Native && OwnReady, "native: a restart by i8042prt ends the native mode");
    run(1500);
    check(F->Native && !Dev.bad, "native: the stored answer leads back to the family's set-up alone");
}

/* Ps2Byd names the family; unset, no family is named. */
static void byd_named(void)
{
    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    CompatibleIds = NULL;
    Product = NULL;
    attach(FD_MOUSE, 1);
    check(F->Pad.Select == 0, "byd: no family named without the setting");
    WantByd = 1;
    attach(FD_MOUSE, 1);
    check(F->Pad.Select == PS2PAD_BYD, "byd: the setting names the family");
    run(1500);
    WantByd = 0;
}

/* The worker's detection arrives while the device is suspended. */
static void owed_over_suspend(void)
{
    focal_ids();
    attach(FD_FOCAL, 1);
    run(3000);
    check(!F->Pending, "owed: nothing pending after the set-up");
    FilterSuspend(&Fdo.x);
    Detect(F);
    check(!F->Pending, "owed: nothing starts while suspended");
    FilterResume(&Fdo.x);
    check(F->Pending == 1, "owed: the turned-down detection is made after the resume");
    FilterSuspend(&Fdo.x);
    F->Pending = 0;
    FilterResume(&Fdo.x);
    check(!F->Pending, "owed: and only once");
    F->Kick = 1;                        /* Windows 2000: the enable's ACK is awaited */
    FilterSuspend(&Fdo.x);
    FilterResume(&Fdo.x);
    check(!F->Kick && F->Pending == 1, "owed: a kicked detection is made after the resume");
    check(!Sync(F, KickExpired, F) && F->Pending == 1, "owed: the worker's late time-out leaves it alone");
    F->Kick = 1;
    check(Sync(F, KickExpired, F) && !F->Kick, "owed: an ACK still awaited does expire");
    F->SeenBytes = F->ResetBytes;
    check(MayWrite(F), "owed: a running device may be written");
    F->Closed = 1;
    check(!MayWrite(F), "owed: nothing is written once the suspend has closed it");
    F->Closed = 0;
}

/* What comes between the two bytes of a pair to the mouse. */
static void pair_and_drop(void)
{
    int at;

    for (at = 1; at <= 3; at++) {
        unsigned sent;

        focal_ids();
        attach(FD_FOCAL, 1);
        run(3000);
        F->SeenBytes = F->ResetBytes;
        sent = Dev.nsent;
        AtPrefix = at;
        PortWrite(F, 0xF4, TRUE);
        if (at < 3) check(!AuxPrefix && Dev.nsent == sent + 1, "pair: a stop between the bytes leaves no D4 pending");
        else check(Dev.nsent == sent, "pair: a set-up of i8042prt's takes the pair over");
        AuxPrefix = 0;
        Fdo.x.Sleeping = Fdo.x.Gone = FALSE;
    }
    focal_ids();
    attach(FD_FOCAL, 1);
    run(3000);
    F->SeenBytes = F->ResetBytes;
    F->Pending = 1;                             /* a reset the hook saw */
    F->ResetBytes++;
    F->Kick = 1;                                /* and the worker's late failure */
    Sync(F, KickDrop, F);
    check(!F->Kick && F->Pending == 1, "drop: a newer request outlives the failed kick");
    F->SeenBytes = F->ResetBytes;
    Sync(F, KickDrop, F);
    check(!F->Pending, "drop: the failed request itself goes");
}

static void open_device(void)
{
    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    CompatibleIds = NULL;
    Product = NULL;
    attach(FD_MOUSE, 1);
    run(1500);
    check(F->Pad.Gate == PS2_GATE_OPEN && !F->Native && !F->RestorePending && Dev.id == 3 && Dev.bad,
          "open: another mouse is probed and restored as before");
    fd_motion(&Dev, 5, 0, 0);
    run(30);
    check(SumX == 5 && FromOwner == 1, "open: and stays with i8042prt");
}

static void not_wanted(void)
{
    WantTouchpad = 0;
    focal_ids();
    attach(FD_FOCAL, 1);
    run(3000);
    check(!Dev.nsent && !Hook.IsrRoutine, "gate: without native pads the filter sends nothing");
    WantTouchpad = 1;
}

static void bare_gate(void)
{
    focal_ids();
    attach(FD_FOCAL, 1);
    check(F->Pad.Gate == PS2_GATE_BARE && !Hook.IsrRoutine, "bare: the hook is not taken");
    run(3000);
    FilterSuspend(&Fdo.x);
    FilterResume(&Fdo.x);
    owner_restart();
    run(3000);
    Detect(F);
    check(!Dev.nsent, "bare: the filter sends nothing on any path");
    fd_motion(&Dev, 5, 0, 0);
    run(30);
    check(SumX == 5 && FromOwner == 1, "bare: the stream stays with i8042prt");
    attach(FD_FOCAL, 0);
    run(3000);
    check(!Dev.nsent, "bare: nor the kick of Windows 2000");
}

/* The kernel makes the system strings after the attach: before the detection,
   or after it found a plain mouse. */
static void late_strings(ULONG ms, ULONG gap)
{
    unsigned from;

    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    CompatibleIds = NULL;
    Maker = L"FUJITSU";
    Product = L"LifeBook B Series";
    Board = L"";
    SystemAt = Now + 100000 + ms;
    ProductAt = SystemAt + gap;                 /* looks may come between the two */
    attach(FD_LIFEBOOK, 1);
    check(!F->Identity.product[0], "late name: not there at the attach");
    run(ms < 1000 ? 1500 : 4000);
    if (ms >= 1000) check(!F->Native && Dev.id == 3, "late name: a plain mouse so far");
    run(ms);
    check(F->Native && F->Pad.Proto == PS2PAD_LIFEBOOK && Dev.native,
          ms < 1000 ? "late name: read again before the detection" : "late name: the plain mouse is detected again");
    from = SystemOpens;
    run(1000);
    check(SystemOpens == from, "late name: not read again once it is complete");
    Product = NULL;
    SystemAt = 0;
}

/* a system without the strings, and one of another name */
static void other_strings(void)
{
    unsigned from;

    Product = NULL;
    attach(FD_MOUSE, 1);
    run(200000);
    from = SystemOpens;
    run(10000);
    check(SystemOpens == from && from < 600, "late name: the look for it ends");
    /* a machine that never names its board */
    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    Maker = L"FUJITSU";
    Product = L"LifeBook B Series";
    Board = NULL;
    attach(FD_LIFEBOOK, 1);
    run(200000);
    from = SystemOpens;
    run(10000);
    check(F->Native && F->Pad.Proto == PS2PAD_LIFEBOOK && SystemOpens == from && from < 600,
          "late name: a string that never comes ends the look, not the detection");
    Board = L"";
    Product = L"Another";
    SystemAt = Now + 100000 + 5000;
    attach(FD_MOUSE, 1);
    run(4000);
    from = Dev.nsent;
    run(4000);
    check(from && Dev.nsent == from && F->Identity.product[0] == 'A', "late name: another system's mouse is left alone");
    Product = NULL;
    SystemAt = 0;
}

static void put3(int a, int b, int c) { fd_put(&Dev, a); fd_put(&Dev, b); fd_put(&Dev, c); }
static void touch_screen(void)
{
    unsigned char p[6];
    unsigned i;

    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    CompatibleIds = NULL;
    Maker = L"FUJITSU";
    Product = L"CF-72";
    Board = L"";
    attach(FD_LIFE6, 1);
    run(1500);
    check(F->Native && Dev.native && F->Pad.Proto == PS2PAD_LIFEBOOK, "touch screen: identified from the system strings");
    life6(p, 2048, 1024, 1, 0);
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    run(20);
    check(Last.Flags == MOUSE_MOVE_ABSOLUTE && Last.LastX == 32767 && Last.LastY == 49151 && Buttons == 1 && Events == 1,
          "touch screen: an absolute event with the press");
    put3(0x08, 5, 0);
    run(20);
    check(Last.Flags == MOUSE_MOVE_RELATIVE && SumX == 5 && Buttons == 1, "touch screen: the pad's motion stays relative");
    life6(p, 0, 0, 0, 0);
    for (i = 0; i < 6; i++) fd_put(&Dev, p[i]);
    run(20);
    check(Last.Flags == MOUSE_MOVE_ABSOLUTE && Last.LastX == 32767 && Buttons == 0, "touch screen: the lift");
    F->Upper.ClassService = NULL;
    OutAbs(F, 1, 1, 1, 0);
    check(Buttons == 0, "touch screen: no class driver, no event");
    Product = NULL;
}

#include "vmmdev.h"

/* Record 0027 section 7: delivery from the poll, and the backdoor given back
   wherever the filter gives the mouse up. */
static void vmware_attach(int xp)
{
    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    CompatibleIds = NULL;
    Maker = Product = Board = NULL;
    memset(&Bd, 0, sizeof(Bd));
    Bd.present = 1;
    Bd.version = 0x3442554AUL;
    attach(FD_MOUSE, xp);
    run(2000);
}

/* Another processor stops or suspends the filter while the detection runs in
   the hook: a second thread, which takes turns with this one. It starts at
   the backdoor's Enable and either returns or waits for the detection. */
static pthread_t Stopper;
static sem_t StopperGave;
static int StopKind, Stopping, StopperSaid;

static void stopper_gives(void)
{
    if (!StopperSaid) sem_post(&StopperGave);
    StopperSaid = 1;
}
static void *stop_thread(void *unused)
{
    (void)unused;
    OnStopper = 1;
    if (StopKind) FilterStop(&Fdo.x);
    else FilterSuspend(&Fdo.x);
    stopper_gives();
    return NULL;
}
static void stop_beside(void)
{
    BackdoorEnable = NULL;
    Stopping = 1;
    StopperSaid = 0;
    sem_init(&StopperGave, 0, 0);
    pthread_create(&Stopper, NULL, stop_thread, NULL);
    sem_wait(&StopperGave);
}

static void vmware_stop_inside(int xp, int stop)
{
    Hypervisor = "VMwareVMware";
    StopKind = stop;
    Stopping = 0;
    BackdoorEnable = stop_beside;
    vmware_attach(xp);
    if (Stopping) pthread_join(Stopper, NULL);
    check(Stopping && !Bd.enabled && !F->Native,
          stop ? "vmware: a stop beside a detection leaves the mouse relative" :
                 "vmware: a suspend beside a detection leaves the mouse relative");
    Hypervisor = NULL;
    BackdoorEnable = NULL;
}

static void vmware(int xp)
{
    Hypervisor = "VMwareVMware";
    vmware_attach(xp);
    check(F->Native && F->Pad.Proto == PS2PAD_VMMOUSE && Bd.absolute, "vmware: the filter switches the absolute pointer on");
    record(0x20, 0x8000, 0x4000, 0);
    put3(0x08, 1, 0);
    run(20);
    check(Last.Flags == MOUSE_MOVE_ABSOLUTE && Last.LastX == 0x8000 && Last.LastY == 0x4000 && Buttons == 1,
          "vmware: a queued record is delivered");
    FilterSuspend(&Fdo.x);
    check(!Bd.enabled && Buttons == 0, "vmware: a suspend switches it off and releases the button");
    vmware_attach(xp);
    FilterStop(&Fdo.x);
    check(!Bd.enabled && Bd.disables == 1, "vmware: a stop switches it off");
    vmware_attach(xp);
    owner_restart();
    pump();
    check(!Bd.enabled, "vmware: i8042prt's restart of the mouse switches it off");
    run(3000);
    check(F->Native && Bd.enabled && Bd.absolute, "vmware: and the next detection switches it on again");
    vmware_attach(xp);
    FilterSuspend(&Fdo.x);
    FilterResume(&Fdo.x);
    run(3000);
    check(F->Native && Bd.enabled && Bd.absolute, "vmware: a resume detects and switches it on again");
    Hypervisor = NULL;
}

/* the register access of a Sentelic pad, record 0027 section 6.3 */
static void single_send(int xp)
{
    unsigned char p[4];
    unsigned i;
    int at;

    HardwareIds = L"*PNP0F13\0";
    HardwareBytes = sizeof(L"*PNP0F13\0");
    CompatibleIds = NULL;
    Product = NULL;
    attach(FD_SENTELIC, xp);
    run(2000);
    at = fd_sent_at(&Dev, FspRead0, 7);
    check(F->Native && F->Pad.Proto == PS2PAD_SENTELIC && Dev.native, "once: a Sentelic pad is found");
    check(at >= 0, "once: each refused byte goes out once");
    fsp_abs(p, 400, 300, 0);
    for (i = 0; i < 4; i++) fd_put(&Dev, p[i]);
    fsp_abs(p, 440, 320, 1);
    for (i = 0; i < 4; i++) fd_put(&Dev, p[i]);
    run(20);
    check(SumX > 0 && SumY > 0 && Buttons == 1 && !FromOwner, "once: its finger moves the pointer");
    i = Dev.nsent;
    attach(FD_SENTELIC, xp);
    Dev.fail_at = (int)Dev.writes + at;
    Dev.fail_how = FD_FAIL_AGAIN;
    run(2000);
    check(F->Native && Dev.nsent == i + 1 && fd_sent(&Dev, (unsigned)at + 1) == 0xF3,
          "once: an ordinary command is still repeated");
}

ULONG RdcGetConfig(const char *n, ULONG d) { return strcmp(n, "Ps2Byd") ? d : WantByd; }
int main(void)
{
#if PS2_FAM_FOCALTECH
    healthy(1);
    healthy(0);
    silent_id();
    failed_setup(1);
    failed_setup(0);
    failed_recovery();
    stream_reset(1);
    stream_reset(0);
    stream_reset_inside();
    waits(1);
    waits(0);
    keyboard();
    raced(1);
    raced(0);
    StateCopy = 1;
    raced(1);
    raced(0);
    StateCopy = 0;
    raced_open(1);
    raced_open(0);
    cut_off(0, 2);
    cut_off(1, 2);
    cut_off(0, 3);
    cut_off(1, 3);
    StateCopy = 1;
    cut_off(0, 2);
    cut_off(1, 2);
    StateCopy = 0;
    between(1, 0, 0);
    between(0, 0, 0);
    between(1, 1, 0);
    between(1, 0, 1);
    between(0, 1, 1);
    stopped_inside(0);
    stopped_inside(1);
    abandoned();
    two_attach();
    busy(1);
    busy(0);
    busy_kick();
    held_restart(1);
    held_restart(0);
    native_reset(1);
    native_reset(0);
    restarted(0);
    restarted(1);
    resume_alone();
    enable_ack();
    slow_self_test();
    native_restart();
    not_wanted();
    byd_named();
    owed_over_suspend();
    touch_screen();
    late_strings(300, 200);
    late_strings(8000, 200);
    late_strings(8000, 2000);
    other_strings();
#else
    bare_gate();
#endif
    open_device();
    vmware(1);
    vmware(0);
    vmware_stop_inside(0, 1);
    vmware_stop_inside(0, 0);
#if PS2_FAM_SENTELIC
    single_send(1);
    single_send(0);
#endif
    pair_and_drop();
    check(KbdShuts && !KbdShut && !KbdLeftShut, "0009 no scenario leaves the keyboard shut");
    printf("%d failure(s)\n", Fails);
    return Fails != 0;
}

/* vmwhost.c: the look for the VMware Tools mouse driver, tvmwtools.c */
void VmwHostStart(void) {}
