/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tdrv.c - host test of rdcutpad.sys as a driver: rdcutpub.c, rdcutpmd.c and rdcutpos.c with
 * the real pad core and engine over the small kernel of wdm.h, and a USB stack below that
 * completes at once, later, with an error, or not until it is cancelled. Built by build.sh.
 *
 *   tdrv [rounds]       rounds of the random part
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "rdcutpdv.h"
#include "rdchctl.h"
#include "rdchwheel.h"
#include "rdchreload.h"
#include "../../../../core/usbpad/test/padrd.h"

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath);

static pthread_mutex_t G = PTHREAD_MUTEX_INITIALIZER;   /* the dispatcher and the USB stack */
static pthread_cond_t C;
static __thread int Spins, AtDispatch;
static __thread KTHREAD *Self;
static __thread unsigned Seed;
static int First, Fails, Checks, Jitter, Pool, Threads, NoThread;
static int On9x;                    /* Windows 95, 98 and Me: a thread's object is not to be touched */
static KTHREAD *LastThread;
static int SlowEnd;                 /* a thread takes its time to end: who does not wait for it is caught */

static const char *volatile Last = "the first check";
static void chk(int c, const char *what)
{
    Last = what;
    __sync_fetch_and_add(&Checks, 1);
    if (!c) {
        __sync_fetch_and_add(&Fails, 1);
        printf("FAIL %s\n", what);
        if (First) {
            fflush(stdout);
            _exit(1);
        }
    }
}

static unsigned rnd(unsigned n)
{
    if (!Seed)
        Seed = (unsigned)(uintptr_t)&Seed ^ (unsigned)time(NULL);
    return (unsigned)rand_r(&Seed) % n;
}

static void jitter(void)
{
    if (Jitter && rnd(8) == 0)
        usleep(rnd(150));
}

static LONGLONG volatile Due;       /* not 0: what runs now has to be over by then */
static LONGLONG now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (LONGLONG)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* ---- memory, text, registry ---- */

void RtlZeroMemory(void *d, size_t n) { memset(d, 0, n); }
void RtlFillMemory(void *d, size_t n, UCHAR v) { memset(d, v, n); }
void RtlCopyMemory(void *d, const void *s, size_t n) { memcpy(d, s, n); }
void RtlInitUnicodeString(PUNICODE_STRING u, PCWSTR s)
{
    USHORT n = 0;
    while (s[n])
        n++;
    u->Buffer = (PWCHAR)s;
    u->Length = u->MaximumLength = (USHORT)(n * sizeof(WCHAR));
}
PVOID ExAllocatePoolWithTag(int t, size_t n, ULONG tag)
{
    void *p = malloc(n);
    (void)t; (void)tag;
    memset(p, 0xA5, n);
    __sync_fetch_and_add(&Pool, 1);
    return p;
}
VOID ExFreePool(PVOID p)
{
    __sync_fetch_and_sub(&Pool, 1);
    free(p);
}
static struct { ULONG Hosted, WheelMode, Pinch, Terminal, Speed, NoGestures, Gone, Broken; const WCHAR *Version, *Pack; } Reg;

static void wheel_again(void);

static int is(PUNICODE_STRING n, PCWSTR s)
{
    ULONG k;
    for (k = 0; k < n->Length / sizeof(WCHAR); k++)
        if (n->Buffer[k] != s[k])
            return 0;
    return s[k] == 0;
}
static int KeysOpen;
static NTSTATUS open_key(HANDLE *h, OBJECT_ATTRIBUTES *o);
NTSTATUS ZwOpenKey(HANDLE *h, ULONG a, OBJECT_ATTRIBUTES *o)
{
    NTSTATUS status = open_key(h, o);
    (void)a;
    KeysOpen += status == STATUS_SUCCESS;
    return status;
}
static NTSTATUS open_key(HANDLE *h, OBJECT_ATTRIBUTES *o)
{
    if (is(o->Name, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\rdcutpad\\Parameters")) {
        if (Reg.Gone)
            return STATUS_UNSUCCESSFUL;
        *h = (HANDLE)1;
        return STATUS_SUCCESS;
    }
    if (is(o->Name, L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ProductOptions")) {
        *h = (HANDLE)3;
        return Reg.Terminal ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
    }
    *h = (HANDLE)2;
    return is(o->Name, L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion") ?
        STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}
NTSTATUS ZwQueryValueKey(HANDLE h, PUNICODE_STRING n, int c, PVOID b, ULONG l, ULONG *g)
{
    PKEY_VALUE_PARTIAL_INFORMATION v = b;
    const WCHAR *text = is(n, L"CurrentVersion") ? Reg.Version : is(n, L"CSDVersion") ? Reg.Pack : NULL;
    ULONG number = is(n, L"HostedWheel") ? Reg.Hosted : is(n, L"WheelMode") ? Reg.WheelMode :
                   is(n, L"TouchpadPinch") ? Reg.Pinch : is(n, L"TouchpadSpeed") ? Reg.Speed : 0;
    static const WCHAR suite[] = L"Terminal Server\0";
    (void)c;
    if (h == (HANDLE)3) {
        v->Type = REG_MULTI_SZ;
        v->DataLength = sizeof(suite);
        memcpy(v->Data, suite, sizeof(suite));
        *g = offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(suite);
        return STATUS_SUCCESS;
    }
    if (h == (HANDLE)2 && text) {
        for (v->DataLength = 0; text[v->DataLength / 2]; v->DataLength += 2) {}
        v->DataLength += 2;
        chk(offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + v->DataLength <= l, "a text value fits");
        memcpy(v->Data, text, v->DataLength);
        return STATUS_SUCCESS;
    }
    if (h != (HANDLE)1 || (!number && !(Reg.NoGestures && is(n, L"TouchpadGestures"))))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Reg.Broken && is(n, L"TouchpadSpeed"))
        return STATUS_UNSUCCESSFUL;
    v->Type = REG_DWORD;
    v->DataLength = 4;
    memcpy(v->Data, &number, 4);
    return STATUS_SUCCESS;
}
NTSTATUS ZwClose(HANDLE h) { KeysOpen -= h == (HANDLE)1 || h == (HANDLE)2 || h == (HANDLE)3; return STATUS_SUCCESS; }
NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG w, ULONG a, HANDLE *h)
{
    (void)d; (void)a;
    *h = (HANDLE)1;
    if (w != PLUGPLAY_REGKEY_DRIVER || Reg.Gone)
        return STATUS_UNSUCCESSFUL;
    KeysOpen++;
    return STATUS_SUCCESS;
}

/* ---- the dispatcher ---- */

static void lock(void) { pthread_mutex_lock(&G); }
static void unlock(void) { pthread_mutex_unlock(&G); }

VOID KeInitializeEvent(PKEVENT e, int kind, BOOLEAN state)
{
    lock();
    e->Synchronization = kind == SynchronizationEvent;
    e->Signalled = state;
    unlock();
}
LONG KeSetEvent(PKEVENT e, LONG i, BOOLEAN w)
{
    (void)i; (void)w;
    lock();
    e->Signalled = 1;
    pthread_cond_broadcast(&C);
    unlock();
    return 0;
}
VOID KeClearEvent(PKEVENT e)
{
    lock();
    e->Signalled = 0;
    unlock();
}
NTSTATUS KeWaitForSingleObject(PVOID o, int r, int m, BOOLEAN a, LARGE_INTEGER *t)
{
    KEVENT *e = o;
    LONGLONG end = t ? now_us() - t->QuadPart / 10 : 0;
    NTSTATUS st = STATUS_SUCCESS;
    (void)r; (void)m; (void)a;
    chk(!On9x || o != (PVOID)LastThread, "on 9x nobody waits on a thread");
    if (Spins || AtDispatch) {
        chk(0, "a wait under a spin lock or in a completion");
        abort();
    }
    jitter();
    lock();
    while (!e->Signalled) {
        struct timespec ts;
        if (!t) {
            pthread_cond_wait(&C, &G);
            continue;
        }
        if (now_us() >= end) {
            st = STATUS_TIMEOUT;
            break;
        }
        ts.tv_sec = end / 1000000;
        ts.tv_nsec = end % 1000000 * 1000;
        pthread_cond_timedwait(&C, &G, &ts);
    }
    if (st == STATUS_SUCCESS && e->Synchronization)
        e->Signalled = 0;
    unlock();
    return st;
}
VOID KeInitializeSpinLock(KSPIN_LOCK *l) { pthread_mutex_init(&l->Mutex, NULL); }
VOID KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *i)
{
    jitter();
    pthread_mutex_lock(&l->Mutex);
    Spins++;
    *i = 0;
}
VOID KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL i)
{
    (void)i;
    Spins--;
    pthread_mutex_unlock(&l->Mutex);
    jitter();
}
VOID KeQueryTickCount(LARGE_INTEGER *t) { t->QuadPart = now_us() / 1000; }
ULONG KeQueryTimeIncrement(void) { return 10000; }

static KTIMER *Timers;
static PKDPC SecondDpc;        /* of the last timer set for a second */

VOID KeInitializeTimer(KTIMER *t) { memset(t, 0, sizeof(*t)); }
VOID KeInitializeDpc(PKDPC d, PKDEFERRED_ROUTINE r, PVOID c) { d->Routine = r; d->Context = c; }
static BOOLEAN untimer(KTIMER *t)
{
    KTIMER **p;
    if (!t->Set)
        return FALSE;
    for (p = &Timers; *p != t; p = &(*p)->Next) {}
    *p = t->Next;
    t->Set = 0;
    return TRUE;
}
BOOLEAN KeSetTimer(KTIMER *t, LARGE_INTEGER due, PKDPC d)
{
    BOOLEAN was;
    lock();
    was = untimer(t);
    t->Due = now_us() - due.QuadPart / 10;
    t->Dpc = d;
    if (due.QuadPart == -10000000)
        SecondDpc = d;
    t->Set = 1;
    t->Next = Timers;
    Timers = t;
    unlock();
    return was;
}
BOOLEAN KeCancelTimer(KTIMER *t)
{
    BOOLEAN was;
    lock();
    was = untimer(t);
    unlock();
    return was;
}
static void *clock_thread(void *x)
{
    (void)x;
    AtDispatch = 1;
    for (;;) {
        KTIMER *t;
        PKDPC d = NULL;
        lock();
        for (t = Timers; t; t = t->Next)
            if (t->Due <= now_us()) {
                d = t->Dpc;
                untimer(t);
                break;
            }
        unlock();
        if (d)
            d->Routine(d, d->Context, NULL, NULL);
        else
            usleep(500);
    }
    return NULL;
}

/* ---- threads ---- */

struct start { VOID (*Routine)(PVOID); PVOID Context; KTHREAD *Object; };

VOID ObReferenceObject(PVOID o)
{
    chk(!On9x, "on 9x nobody takes a thread's object");
    __sync_fetch_and_add(&((KTHREAD *)o)->References, 1);
}
VOID ObDereferenceObject(PVOID o)
{
    if (__sync_sub_and_fetch(&((KTHREAD *)o)->References, 1) == 0)
        free(o);
}
PKTHREAD KeGetCurrentThread(void) { return Self; }
NTSTATUS PsTerminateSystemThread(NTSTATUS st)
{
    KTHREAD *me = Self;
    (void)st;
    jitter();
    if (SlowEnd)
        usleep(30000);
    __sync_fetch_and_sub(&Threads, 1);
    KeSetEvent(&me->Head, 0, FALSE);
    ObDereferenceObject(me);
    pthread_exit(NULL);
}
static void *thread_main(void *p)
{
    struct start s = *(struct start *)p;
    free(p);
    Self = s.Object;
    s.Routine(s.Context);
    return NULL;
}
NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG a, PVOID o, HANDLE pr, PVOID c, VOID (*r)(PVOID), PVOID x)
{
    struct start *s;
    pthread_t t;
    if (NoThread)
        return STATUS_INSUFFICIENT_RESOURCES;
    s = malloc(sizeof(*s));
    (void)a; (void)o; (void)pr; (void)c;
    s->Routine = r;
    s->Context = x;
    s->Object = calloc(1, sizeof(KTHREAD));
    s->Object->References = 1;
    LastThread = s->Object;
    __sync_fetch_and_add(&Threads, 1);
    pthread_create(&t, NULL, thread_main, s);
    pthread_detach(t);
    *h = NULL;
    return STATUS_SUCCESS;
}

/* ---- IRPs ---- */

PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP i) { return &i->Stack[i->At]; }
PIO_STACK_LOCATION IoGetNextIrpStackLocation(PIRP i) { return &i->Stack[i->At - 1]; }
VOID IoCopyCurrentIrpStackLocationToNext(PIRP i)
{
    i->Stack[i->At - 1] = i->Stack[i->At];
    i->Stack[i->At - 1].Completion = NULL;
    i->Stack[i->At - 1].Pending = FALSE;
}
VOID IoSkipCurrentIrpStackLocation(PIRP i) { i->At++; }
VOID IoSetCompletionRoutine(PIRP i, PIO_COMPLETION_ROUTINE r, PVOID c, BOOLEAN s, BOOLEAN e, BOOLEAN x)
{
    (void)s; (void)e; (void)x;
    i->Stack[i->At - 1].Completion = r;
    i->Stack[i->At - 1].Context = c;
}
VOID IoMarkIrpPending(PIRP i) { i->Stack[i->At].Pending = TRUE; }
static PIRP Sent;                       /* the IRP inside IoCancelIrp or IoCallDriver */
VOID IoInitializeIrp(PIRP i, USHORT size, CCHAR n)
{
    (void)size;
    lock();
    if (i == Sent) {
        chk(0, "no IRP is set up while it is being cancelled");
        abort();
    }
    memset(i, 0, sizeof(*i));
    i->Top = i->At = n;
    unlock();
}
PIRP IoAllocateIrp(CCHAR n, BOOLEAN q)
{
    PIRP i = ExAllocatePoolWithTag(0, sizeof(*i), 0);
    (void)q;
    IoInitializeIrp(i, 0, n);
    return i;
}
VOID IoFreeIrp(PIRP i) { ExFreePool(i); }
/* A cancellation that meets the driver at the worst moment: CancelOnSet, just when it has put
   its routine in; CancelOnTake, just before it takes the routine back, which so comes later. */
static PIRP CancelOnTake;
static int CancelOnSet;
struct late { PDRIVER_CANCEL Routine; PIRP Irp; };
static void *late_cancel(void *x)
{
    struct late *l = x;
    AtDispatch = 1;
    l->Routine(NULL, l->Irp);
    free(l);
    return NULL;
}

PDRIVER_CANCEL IoSetCancelRoutine(PIRP i, PDRIVER_CANCEL r)
{
    if (r && CancelOnSet) {
        CancelOnSet = 0;
        i->Cancel = TRUE;
    }
    if (!r && i == CancelOnTake) {
        struct late *l = malloc(sizeof(*l));
        pthread_t t;
        CancelOnTake = NULL;
        i->Cancel = TRUE;
        l->Routine = __sync_lock_test_and_set(&i->CancelRoutine, NULL);
        l->Irp = i;
        pthread_create(&t, NULL, late_cancel, l);
        pthread_detach(t);
        return NULL;
    }
    return __sync_lock_test_and_set(&i->CancelRoutine, r);
}
VOID IoReleaseCancelSpinLock(KIRQL q) { (void)q; }

static struct { int Run, CancelSome, Moves, Wheel, Pan, Buttons, Ctrl, Ended, Releases, Steps, Told, Other; } H;
/* A report counts where it is completed: the two readers wake in any order. */
static void got_report(PIRP i)
{
    const UCHAR *r = i->UserBuffer;
    if (i->Stack[1].MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL ||
        i->Stack[1].Parameters.DeviceIoControl.IoControlCode != IOCTL_HID_READ_REPORT ||
        i->IoStatus.Status != STATUS_SUCCESS)
        return;
    lock();
    if (r[0] == UPAD_ID_MOUSE) {
        H.Moves += (short)(r[2] | r[3] << 8);
        H.Wheel += (signed char)r[6];
        H.Pan += (signed char)r[7];
        H.Releases += H.Buttons && !r[1];
        H.Steps += (r[2] | r[3]) != 0;
        H.Buttons = r[1];
        H.Other += r[1] || r[2] || r[3] || r[4] || r[5];
    } else {
        H.Ctrl += r[1];
    }
    unlock();
}

VOID IoCompleteRequest(PIRP i, CCHAR b)
{
    int was = AtDispatch;
    (void)b;
    if (Spins) {
        chk(0, "a completion under a spin lock");
        abort();
    }
    jitter();
    while (i->At < i->Top) {
        PIO_COMPLETION_ROUTINE r = i->Stack[i->At].Completion;
        PVOID c = i->Stack[i->At].Context;
        i->PendingReturned = i->Stack[i->At].Pending;
        i->At++;
        if (!r && i->PendingReturned && i->At < i->Top)
            IoMarkIrpPending(i);
        if (r) {
            NTSTATUS st;
            AtDispatch = 1;
            st = r(NULL, i, c);
            AtDispatch = was;
            if (st == STATUS_MORE_PROCESSING_REQUIRED)
                return;
        }
    }
    if (__sync_add_and_fetch(&i->Completions, 1) != 1)
        chk(0, "an IRP is completed once");
    got_report(i);
    KeSetEvent(&i->Done, 0, FALSE);
}

/* ---- the USB stack below ---- */

static UT_DEV *Dev;
static DEVICE_OBJECT Lower = { 1, 0, NULL };
static struct {
    PIRP Read;                  /* the interrupt IN it holds */
    PIRP Later[8];              /* completions the bus thread makes */
    NTSTATUS LaterStatus[8];
    int NLater;
    int AtOnce, ErrorsAtOnce;   /* so many reads end at once, well or with an error */
    PIRP Mute;                  /* a request that gets no answer */
    int Silent, Asked;          /* 1: control requests hang, 2: they fail on the bus; how many came */
    int Gone, Hold;             /* unplugged; Hold: power IRPs end 20 ms later */
    int DeafOnce;               /* one cancellation comes before it has a cancel routine */
    int NoMode;                 /* so many SET_REPORT requests are refused */
    NTSTATUS PowerStatus, StartStatus;
    int Mode, ModeSets, Resets, Reads, Asleep, SaidAsleep;
    int Nest, MostNested;
    int Configured, NextPower;
} L;
/* An Apple trackpad in the pad's place: its ids, and the class requests it got. */
static struct {
    USHORT Pid;                 /* 0: the pad */
    int N, Refuse, Descriptors, Switch;
    struct { UCHAR Request, Data[2]; USHORT Value, Index; } Log[16];
} A;
static const UCHAR *Desc = PadDesc;
static ULONG DescLen = sizeof(PadDesc);
/* The trackpad's mouse mode: the boot mouse, three bytes. */
static const UCHAR AppleDesc[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02, 0x75, 0x05, 0x95, 0x01, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xC0, 0xC0
};

static NTSTATUS finish(PIRP i, NTSTATUS st)
{
    i->IoStatus.Status = st;
    IoCompleteRequest(i, 0);
    return st;
}

static NTSTATUS later(PIRP i, NTSTATUS st)
{
    IoMarkIrpPending(i);
    lock();
    L.LaterStatus[L.NLater] = st;
    L.Later[L.NLater++] = i;
    unlock();
    return STATUS_PENDING;
}

static void *bus_thread(void *x)
{
    (void)x;
    AtDispatch = 1;
    for (;;) {
        PIRP i = NULL;
        NTSTATUS st = 0;
        lock();
        if (L.NLater) {
            i = L.Later[0];
            st = L.LaterStatus[0];
            L.NLater--;
            memmove(L.Later, L.Later + 1, sizeof(L.Later) - sizeof(L.Later[0]));
            memmove(L.LaterStatus, L.LaterStatus + 1, sizeof(L.LaterStatus) - sizeof(L.LaterStatus[0]));
        }
        unlock();
        if (i) {
            if (L.Hold && i->Stack[i->At].MajorFunction == IRP_MJ_POWER)
                usleep(20000);
            finish(i, st);
        } else {
            usleep(200);
        }
    }
    return NULL;
}

static NTSTATUS report(PIRP i, const UCHAR *d, ULONG n)
{
    struct _URB_BULK_OR_INTERRUPT_TRANSFER *u = i->Stack[i->At].Parameters.Others.Argument1;
    chk(n <= u->TransferBufferLength, "a report fits the read");
    memcpy(u->TransferBuffer, d, n);
    u->TransferBufferLength = n;
    u->Hdr.Status = 0;
    return finish(i, STATUS_SUCCESS);
}

/* The pad's own mouse report: one step right. */
#define PAD_MOUSE_ID 5
static const UCHAR Step[] = { PAD_MOUSE_ID, 0, 1, 0 };

static NTSTATUS read_urb(PIRP i)
{
    enum { HELD, DATA, ERR, CANCELLED, GONE } what = HELD;
    lock();
    L.Reads++;
    if (L.Asleep)
        L.SaidAsleep++;
    if (L.Gone)
        what = GONE;
    else if (i->Cancel && !L.DeafOnce)
        what = CANCELLED;
    else if (L.AtOnce > 0)
        L.AtOnce--, what = DATA;
    else if (L.ErrorsAtOnce > 0)
        L.ErrorsAtOnce--, what = ERR;
    else {
        if (L.Read)
            chk(0, "one read at a time");
        L.Read = i;
    }
    unlock();
    switch (what) {
    case GONE:
        return finish(i, STATUS_DEVICE_NOT_CONNECTED);
    case CANCELLED:
        return finish(i, STATUS_CANCELLED);
    case ERR:
        return finish(i, STATUS_DEVICE_DATA_ERROR);
    case DATA: {
        NTSTATUS st;
        int deep = __sync_add_and_fetch(&L.Nest, 1);
        if (deep > L.MostNested)
            L.MostNested = deep;
        st = report(i, Step, sizeof(Step));
        __sync_fetch_and_sub(&L.Nest, 1);
        return st;
    }
    default:
        return STATUS_PENDING;
    }
}

/* The device's side: a report, or an error, for the read the stack holds. */
static int feed(const UCHAR *d, ULONG n)
{
    PIRP i;
    int was = AtDispatch;
    lock();
    i = L.Read;
    L.Read = NULL;
    unlock();
    if (!i)
        return 0;
    AtDispatch = 1;
    if (d)
        report(i, d, n);
    else
        finish(i, STATUS_DEVICE_DATA_ERROR);
    AtDispatch = was;
    return 1;
}

BOOLEAN IoCancelIrp(PIRP i)
{
    PDRIVER_CANCEL r;
    int mine = 0, slow;
    lock();
    Sent = i;
    unlock();
    jitter();
    lock();
    i->Cancel = TRUE;
    slow = Jitter && rnd(2);
    if (L.DeafOnce && L.Read == i) {
        L.DeafOnce = 0;
    } else if (L.Read == i) {
        L.Read = NULL;
        mine = 1;
    } else if (L.Mute == i) {
        L.Mute = NULL;
        mine = 1;
    }
    Sent = NULL;
    unlock();
    if (mine) {
        if (slow)
            later(i, STATUS_CANCELLED);
        else
            finish(i, STATUS_CANCELLED);
        return TRUE;
    }
    r = IoSetCancelRoutine(i, NULL);
    if (r) {
        jitter();
        r(i->Stack[i->At].DeviceObject, i);
    }
    return r != NULL;
}

static NTSTATUS urb(PIRP i)
{
    struct _URB_HEADER *h = i->Stack[i->At].Parameters.Others.Argument1;
    static const UCHAR dev[18] = { 18, 1, 0, 2, 0, 0, 0, 64, 0x09, 0x12, 0x0C, 0, 0, 1, 0, 0, 0, 1 };
    UCHAR cfg[34] = { 9, 2, 34, 0, 1, 1, 0, 0xA0, 50, 9, 4, 0, 0, 1, 3, 0, 0, 0,
                      9, 0x21, 0x11, 1, 0, 1, 0x22, 0, 0, 7, 5, 0x81, 3, 64, 0, 8 };
    NTSTATUS st = STATUS_SUCCESS;

    cfg[25] = (UCHAR)DescLen;
    cfg[26] = (UCHAR)(DescLen >> 8);
    if (A.Pid) {
        cfg[11] = 1;            /* the trackpad interface, a mouse by its protocol */
        cfg[15] = 1;
        cfg[16] = 2;
    }
    h->Status = 0;
    if (h->Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER)
        return read_urb(i);
    if (L.Gone || (L.Silent && h->Function == URB_FUNCTION_CLASS_INTERFACE))
        __sync_fetch_and_add(&L.Asked, 1);
    if (L.Gone)
        return finish(i, STATUS_DEVICE_NOT_CONNECTED);
    if (L.Silent && h->Function == URB_FUNCTION_CLASS_INTERFACE) {
        /* as Windows 98 SE does for a pad that was unplugged */
        if (L.Silent == 2) {
            h->Status = (USBD_STATUS)0x80000800;
            return finish(i, STATUS_DEVICE_DATA_ERROR);
        }
        lock();
        chk(!L.Mute, "one request at a time");
        L.Mute = i;
        unlock();
        return STATUS_PENDING;
    }
    if (L.Asleep)
        __sync_fetch_and_add(&L.SaidAsleep, 1);
    switch (h->Function) {
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE: {
        struct _URB_CONTROL_DESCRIPTOR_REQUEST *u = (void *)h;
        const UCHAR *d = u->DescriptorType == 1 ? dev : u->DescriptorType == 2 ? cfg : Desc;
        ULONG n = u->DescriptorType == 1 ? sizeof(dev) : u->DescriptorType == 2 ? sizeof(cfg) : DescLen;
        if (n > u->TransferBufferLength)
            n = u->TransferBufferLength;
        memcpy(u->TransferBuffer, d, n);
        if (A.Pid && u->DescriptorType == 1 && n == sizeof(dev)) {
            UCHAR *id = (UCHAR *)u->TransferBuffer + 8;
            id[0] = 0xAC;
            id[1] = 0x05;
            id[2] = (UCHAR)A.Pid;
            id[3] = (UCHAR)(A.Pid >> 8);
        }
        if (h->Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE)
            A.Descriptors++;
        u->TransferBufferLength = n;
        break;
    }
    case URB_FUNCTION_SELECT_CONFIGURATION: {
        struct _URB_SELECT_CONFIGURATION *u = (void *)h;
        L.Configured = u->ConfigurationDescriptor != NULL;
        if (L.Configured) {
            u->ConfigurationHandle = &L;
            u->Interface.Pipes[0].EndpointAddress = 0x81;
            u->Interface.Pipes[0].PipeHandle = &L;
        }
        break;
    }
    case URB_FUNCTION_CLASS_INTERFACE: {
        struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *u = (void *)h;
        if (A.Pid) {
            UCHAR *data = u->TransferBuffer;
            lock();
            if (A.N < 16) {
                A.Log[A.N].Request = u->Request;
                A.Log[A.N].Value = u->Value;
                A.Log[A.N].Index = u->Index;
                if (u->TransferBufferLength >= 2)
                    memcpy(A.Log[A.N].Data, data, 2);
                A.N++;
            }
            if (u->TransferFlags & USBD_TRANSFER_DIRECTION_IN) {
                memset(data, 0x11, u->TransferBufferLength);
                data[0] = 8;
            } else if (A.Refuse) {
                A.Refuse--;
                st = STATUS_UNSUCCESSFUL;
            } else if (u->Request == 9) {
                A.Switch = data[0];
            }
            unlock();
            break;
        }
        if (u->Request == 9) {
            lock();
            if (L.NoMode < 0) {
                st = STATUS_DEVICE_DATA_ERROR;
                h->Status = USBD_STATUS_STALL_PID;
            } else if (L.NoMode > 0) {
                L.NoMode--;
                st = STATUS_UNSUCCESSFUL;
            } else {
                L.Mode = ((UCHAR *)u->TransferBuffer)[1];
            }
            L.ModeSets++;
            unlock();
        }
        break;
    }
    case URB_FUNCTION_RESET_PIPE:
        L.Resets++;
        break;
    }
    if (Jitter && rnd(3) == 0)
        return later(i, st);
    return finish(i, st);
}

NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP i)
{
    PIO_STACK_LOCATION s;
    NTSTATUS st;
    chk(d == &Lower, "the driver calls the driver below");
    if (Spins) {
        chk(0, "IoCallDriver under a spin lock");
        abort();
    }
    jitter();
    i->At--;
    s = &i->Stack[i->At];
    if (s->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL)
        st = urb(i);
    else if (s->MajorFunction == IRP_MJ_POWER) {
        st = L.PowerStatus;
        if (NT_SUCCESS(st))
            L.Asleep = s->Parameters.Power.State.DeviceState != PowerDeviceD0;
        st = L.Hold || (Jitter && rnd(2)) ? later(i, st) : finish(i, st);
    } else {
        st = finish(i, s->MinorFunction == IRP_MN_START_DEVICE ? L.StartStatus : STATUS_SUCCESS);
    }
    jitter();
    return st;
}
VOID PoStartNextPowerIrp(PIRP i) { (void)i; __sync_fetch_and_add(&L.NextPower, 1); }

/* ---- the HID class driver's side ---- */

static DRIVER_OBJECT Driver;
static DRIVER_EXTENSION Extension;
static DEVICE_OBJECT Fdo, Control, Kept;
static HID_DEVICE_EXTENSION Hid;
static int NoLink, Controls, Keeps, NoKeep;
static DEVICE_OBJECT LiveDevice[2];     /* the live data's, and the one before it */
static int Lives, LiveLinks, LiveNames;
static WCHAR LiveName[2][32];
unsigned char SharedPage[0x300];        /* version and console session */
static ULONG Session;                   /* the caller's */
static int NoSession, MoveConsole, Dispatch;
KIRQL KeGetCurrentIrql(void) { return Dispatch ? DISPATCH_LEVEL : PASSIVE_LEVEL; }
NTSTATUS IoGetRequestorSessionId(PIRP i, PULONG s)
{
    (void)i;
    if (NoSession)
        return STATUS_UNSUCCESSFUL;
    *s = Session;
    if (MoveConsole && --MoveConsole == 0)
        *(ULONG *)(SharedPage + 0x2D8) = 7;
    return STATUS_SUCCESS;
}
static void windows(ULONG major, ULONG minor, ULONG console)
{
    *(ULONG *)(SharedPage + 0x26C) = major;
    *(ULONG *)(SharedPage + 0x270) = minor;
    *(ULONG *)(SharedPage + 0x2D8) = console;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT d, ULONG x, PUNICODE_STRING n, ULONG t, ULONG c, BOOLEAN e, PDEVICE_OBJECT *o)
{
    (void)d; (void)x; (void)c; (void)e;
    if (t == 0x8D43) {
        int k = LiveNames++ & 1;
        memcpy(LiveName[k], n->Buffer, n->Length + 2);
        chk(Lives == 0 && memcmp(LiveName[0], LiveName[1], sizeof(LiveName[0])), "one live device, never by an old name");
        Lives++;
        LiveDevice[k].Flags = DO_DEVICE_INITIALIZING;
        LiveDevice[k].DeviceType = t;
        *o = &LiveDevice[k];
        return STATUS_SUCCESS;
    }
    if (!n) {                   /* the one that keeps the image on 9x */
        if (NoKeep)
            return STATUS_INSUFFICIENT_RESOURCES;
        chk(On9x && Threads == 0, "the image is kept before there is a thread, and on 9x alone");
        Keeps++;
        Kept.Flags = DO_DEVICE_INITIALIZING;
        *o = &Kept;
        return STATUS_SUCCESS;
    }
    Controls++;
    Control.Flags = DO_DEVICE_INITIALIZING;
    *o = &Control;
    return STATUS_SUCCESS;
}
#define LIVE (&LiveDevice[(LiveNames - 1) & 1])
VOID IoDeleteDevice(PDEVICE_OBJECT d)
{
    if (d->DeviceType == 0x8D43) {
        chk(d == LIVE, "the live device");
        Lives--;
        return;
    }
    chk(d == &Control, "its own device");
    Controls--;
}
NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING l, PUNICODE_STRING n)
{
    (void)n;
    if (NoLink)
        return STATUS_UNSUCCESSFUL;
    if (is(l, L"\\DosDevices\\RdcTPadL"))
        LiveLinks++;
    return STATUS_SUCCESS;
}
NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING l)
{
    chk(is(l, L"\\DosDevices\\RdcTPadL"), "its own link");
    LiveLinks--;
    return STATUS_SUCCESS;
}

/* The class driver's own entry, which it puts over the driver's. */
static PDRIVER_DISPATCH MiniPnp;
static pthread_t ClassThread;
static int ClassCalls;
static NTSTATUS class_pnp(PDEVICE_OBJECT d, PIRP i)
{
    ClassThread = pthread_self();
    ClassCalls++;
    return MiniPnp(d, i);
}
/* Its unload routine goes over the driver's too: only there does it forget the driver object. */
static VOID (*MiniUnload)(PDRIVER_OBJECT);
static int Registered;
static VOID class_unload(PDRIVER_OBJECT d)
{
    chk(Registered == 1, "the class driver knows the driver");
    Registered = 0;
    MiniUnload(d);
}
static DEVICE_OBJECT Child;             /* the class driver's child: who reads the pad holds it open */
static PDRIVER_DISPATCH MiniCreate, MiniClose;
static int RefuseOpen;
/* As the class driver: its own children it serves, the rest is the minidriver's. */
static NTSTATUS class_create(PDEVICE_OBJECT d, PIRP i)
{
    if (d == &Child)
        return RefuseOpen ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    return MiniCreate(d, i);
}
static int Closed;
static NTSTATUS class_close(PDEVICE_OBJECT d, PIRP i)
{
    if (d != &Child)
        return MiniClose(d, i);
    __atomic_store_n(&Closed, 1, __ATOMIC_SEQ_CST);
    return STATUS_SUCCESS;
}
NTSTATUS HidRegisterMinidriver(PHID_MINIDRIVER_REGISTRATION r)
{
    MiniCreate = r->DriverObject->MajorFunction[IRP_MJ_CREATE];
    MiniClose = r->DriverObject->MajorFunction[IRP_MJ_CLOSE];
    r->DriverObject->MajorFunction[IRP_MJ_CREATE] = class_create;
    r->DriverObject->MajorFunction[IRP_MJ_CLOSE] = class_close;
    MiniUnload = r->DriverObject->DriverUnload;
    r->DriverObject->DriverUnload = class_unload;
    Registered = 1;
    chk(r->DeviceExtensionSize == sizeof(UT_DEV) && !r->DevicesArePolled, "registration");
    MiniPnp = r->DriverObject->MajorFunction[IRP_MJ_PNP];
    r->DriverObject->MajorFunction[IRP_MJ_PNP] = class_pnp;
    return STATUS_SUCCESS;
}

static PIRP make(UCHAR major, UCHAR minor)
{
    PIRP i = calloc(1, sizeof(*i));
    i->Top = 2;
    i->At = 1;
    i->Stack[1].MajorFunction = major;
    i->Stack[1].MinorFunction = minor;
    i->Stack[1].DeviceObject = &Fdo;
    i->IoStatus.Status = STATUS_NOT_SUPPORTED;
    return i;
}

static NTSTATUS wait_free(PIRP i)
{
    NTSTATUS st;
    KeWaitForSingleObject(&i->Done, 0, 0, FALSE, NULL);
    st = i->IoStatus.Status;
    free(i);
    return st;
}

static NTSTATUS pnp(UCHAR minor)
{
    PIRP i = make(IRP_MJ_PNP, minor);
    Driver.MajorFunction[IRP_MJ_PNP](&Fdo, i);
    return wait_free(i);
}

static PIRP control_free(void)
{
    static IRP i;
    i = *make(IRP_MJ_CREATE, 0);
    return &i;
}

static PIRP power_irp(int state)
{
    PIRP i = make(IRP_MJ_POWER, IRP_MN_SET_POWER);
    i->Stack[1].Parameters.Power.Type = DevicePowerState;
    i->Stack[1].Parameters.Power.State.DeviceState = state;
    return i;
}

static NTSTATUS power(int state)
{
    PIRP i = power_irp(state);
    if (Driver.MajorFunction[IRP_MJ_POWER](&Fdo, i) == STATUS_PENDING) {
        KeWaitForSingleObject(&i->Done, 0, 0, FALSE, NULL);
        KeSetEvent(&i->Done, 0, FALSE);
        chk(i->PendingReturned, "a pending power IRP comes back marked so");
    }
    return wait_free(i);
}

static NTSTATUS ioctl(ULONG code)
{
    PIRP i = make(IRP_MJ_INTERNAL_DEVICE_CONTROL, 0);
    i->Stack[1].Parameters.DeviceIoControl.IoControlCode = code;
    Driver.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL](&Fdo, i);
    return wait_free(i);
}

/* hidclass.sys keeps reads pending; two threads each with one, sometimes cancelled. */

static void *reader(void *x)
{
    (void)x;
    while (__atomic_load_n(&H.Run, __ATOMIC_SEQ_CST)) {
        UCHAR buf[UPAD_REPORT_MAX];
        PIRP i = make(IRP_MJ_INTERNAL_DEVICE_CONTROL, 0);
        LARGE_INTEGER t;
        NTSTATUS st;
        i->UserBuffer = buf;
        i->Stack[1].Parameters.DeviceIoControl.IoControlCode = IOCTL_HID_READ_REPORT;
        i->Stack[1].Parameters.DeviceIoControl.OutputBufferLength = sizeof(buf);
        Driver.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL](&Fdo, i);
        for (;;) {
            t.QuadPart = H.CancelSome && rnd(3) == 0 ? -(LONGLONG)rnd(20000) : -500000;
            if (KeWaitForSingleObject(&i->Done, 0, 0, FALSE, &t) != STATUS_TIMEOUT)
                break;
            if (H.CancelSome || !__atomic_load_n(&H.Run, __ATOMIC_SEQ_CST))
                IoCancelIrp(i);
        }
        st = i->IoStatus.Status;
        free(i);
        if (st == STATUS_DEVICE_NOT_CONNECTED)
            __sync_fetch_and_add(&H.Told, 1);
        if (st != STATUS_SUCCESS && st != STATUS_CANCELLED)
            usleep(1000);
    }
    __sync_fetch_and_add(&H.Ended, 1);
    return NULL;
}

static void readers(int run)
{
    pthread_t t;
    int k;
    if (run) {
        __atomic_store_n(&H.Run, 1, __ATOMIC_SEQ_CST);
        H.Ended = 0;
        for (k = 0; k < 2; k++) {
            pthread_create(&t, NULL, reader, NULL);
            pthread_detach(t);
        }
    } else {
        __atomic_store_n(&H.Run, 0, __ATOMIC_SEQ_CST);
        while (__atomic_load_n(&H.Ended, __ATOMIC_SEQ_CST) < 2)
            usleep(1000);
    }
}

#define UNTIL(c, ms) ({ int n_ = (ms), is_; while (!(is_ = (c) != 0) && n_-- > 0) usleep(1000); is_; })

static void add(void)
{
    lock();
    memset(&L, 0, sizeof(L));
    unlock();
    memset(&H, 0, sizeof(H));
    Dev = malloc(sizeof(UT_DEV));
    memset(Dev, 0xA5, sizeof(*Dev));
    Hid.NextDeviceObject = &Lower;
    Hid.PhysicalDeviceObject = &Lower;
    Hid.MiniDeviceExtension = Dev;
    Fdo.DeviceExtension = &Hid;
    Driver.DriverExtension->AddDevice(&Driver, &Fdo);
}

/* What must hold once a stop, a removal or a failed start has returned. */
static void quiet(const char *what)
{
    char t[120];
    snprintf(t, sizeof(t), "%s: no read, timer, thread or request is left", what);
    if (On9x)
        chk(UNTIL(Threads == 0, 500), "on 9x the thread ends by itself");
    lock();
    chk(!L.Read && !Timers && Threads == 0 && Dev->Outstanding == 0 && Dev->Held == 0 &&
        IsListEmpty(&Dev->Reads) && !Dev->PowerIrp && !Dev->LateIrp, t);
    unlock();
}

static void gone(void)
{
    pnp(IRP_MN_REMOVE_DEVICE);
    quiet("remove");
    readers(0);
    chk(Pool == 0, "all memory is given back");
    chk(L.SaidAsleep == 0, "a sleeping pad is left alone");
    free(Dev);          /* whoever comes back is caught */
}

/* ---- the tests ---- */

static void test_life(void)
{
    int k;
    SlowEnd = !On9x;
    add();
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "start");
    readers(1);
    chk(L.Mode == 3 && L.Configured, "the pad is in touch pad mode after the start");
    chk(!Dev->WheelOn && !Dev->WheelAwake && !Dev->Pad->Zoom, "without the host the wheel queue hears of no pad");
    for (k = 0; k < 50; k++)
        chk(UNTIL(feed(Step, sizeof(Step)), 500), "the next read comes");
    chk(UNTIL(H.Moves == 50, 500), "every step arrives");
    chk(pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "stop");
    quiet("stop");
    chk(L.Mode == 0 && !L.Configured, "a stop leaves a mouse");
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "start again");
    chk(UNTIL(feed(Step, sizeof(Step)), 500) && UNTIL(H.Moves == 51, 500), "it works again");
    L.Gone = 1;
    feed(NULL, 0);
    pnp(IRP_MN_SURPRISE_REMOVAL);
    quiet("surprise removal");
    gone();
    SlowEnd = 0;
}

static FILE_OBJECT ChildFile[2];        /* the reader of one pad, and of the next */
static NTSTATUS child_irp(UCHAR major, int which)
{
    PIRP i = make(major, 0);
    NTSTATUS s;
    i->Stack[1].FileObject = &ChildFile[which];
    s = Driver.MajorFunction[major](&Child, i);
    free(i);
    return s;
}

/* The reader of the pad: it closes the child when its read has its answer. */
static void *closes(void *unused)
{
    struct timespec t = { 0, 2000000 };
    int k, done = 0;
    (void)unused;
    for (k = 0; k < 3000 && !done; k++) {
        pthread_mutex_lock(&Dev->Lock.Mutex);
        done = Dev->Stopping && IsListEmpty(&Dev->Reads) && !Dev->Held;    /* and completed */
        pthread_mutex_unlock(&Dev->Lock.Mutex);
        if (!done)
            nanosleep(&t, NULL);
    }
    chk(done, "the pad's reads have their answer before the child is closed");
    t.tv_nsec = 100000000;
    nanosleep(&t, NULL);
    child_irp(IRP_MJ_CLOSE, 0);
    return NULL;
}

/* A removal waits on 9x for the child to be closed, not for ever, not on NT, not with a
   second pad, and not before the pad's reads have their answer. */
static void test_closed(void)
{
    pthread_t thread;
    UT_DEV *first;
    long long began, took;
    int way;

    /* a surprise removal before the removal, and a removal alone */
    for (way = 0; way < 2; way++) {
        add();
        pnp(IRP_MN_START_DEVICE);
        readers(1);
        child_irp(IRP_MJ_CREATE, 0);
        Closed = 0;
        pthread_create(&thread, NULL, closes, NULL);
        began = now_us();
        pnp(way ? IRP_MN_REMOVE_DEVICE : IRP_MN_SURPRISE_REMOVAL);
        took = now_us() - began;
        chk(On9x ? __atomic_load_n(&Closed, __ATOMIC_SEQ_CST) && took < 4000000 : took < 80000,
            "on 9x the removal waits until the child is closed, on NT it does not");
        pthread_join(thread, NULL);
        if (way) {
            quiet("remove");
            readers(0);
            free(Dev);
        } else {
            gone();
        }
    }

    /* An open that was refused is no open. */
    add();
    pnp(IRP_MN_START_DEVICE);
    RefuseOpen = 1;
    child_irp(IRP_MJ_CREATE, 0);
    RefuseOpen = 0;
    began = now_us();
    pnp(IRP_MN_REMOVE_DEVICE);
    chk(now_us() - began < 2000000, "a refused open holds nothing");
    free(Dev);

    add();
    pnp(IRP_MN_START_DEVICE);
    child_irp(IRP_MJ_CREATE, 0);
    began = now_us();
    pnp(IRP_MN_SURPRISE_REMOVAL);
    took = now_us() - began;
    chk(!On9x || (took >= 4900000 && took < 8000000), "a child that stays open holds the removal for five seconds");
    began = now_us();
    chk(pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "the removal after a child that never closed succeeds");
    chk(now_us() - began < 2000000, "and not a second time");
    quiet("remove with the child still open");
    chk(Pool == 0, "and gives all memory back");
    free(Dev);
    /* The program closes, at last, after the pad is gone. */
    chk(child_irp(IRP_MJ_CLOSE, 0) == STATUS_SUCCESS, "a close after the removal is the class driver's alone");
    add();
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "and the next pad starts");
    began = now_us();
    H.Ended = 2;
    gone();
    chk(now_us() - began < 2000000, "and is removed without a wait");

    /* The removal has what the surprise removal left of the waits, and no new ones. */
    add();
    pnp(IRP_MN_START_DEVICE);
    Dev->Polls = 240;
    child_irp(IRP_MJ_CREATE, 0);
    began = now_us();
    pnp(IRP_MN_REMOVE_DEVICE);
    chk(now_us() - began < 1000000, "a removal has only the waits that are left");
    free(Dev);

    /* What one pad gave up on holds no other, and its late close is not the next pad's. */
    add();
    pnp(IRP_MN_START_DEVICE);
    began = now_us();
    pnp(IRP_MN_SURPRISE_REMOVAL);
    chk(now_us() - began < 2000000, "a child given up on holds no later removal");
    pnp(IRP_MN_REMOVE_DEVICE);
    free(Dev);
    add();
    pnp(IRP_MN_START_DEVICE);
    child_irp(IRP_MJ_CREATE, 1);
    child_irp(IRP_MJ_CLOSE, 0);
    began = now_us();
    pnp(IRP_MN_REMOVE_DEVICE);
    chk(!On9x || now_us() - began >= 4900000, "the next pad's open child is still waited for");
    free(Dev);
    child_irp(IRP_MJ_CLOSE, 1);

    add();
    first = Dev;
    child_irp(IRP_MJ_CREATE, 0);
    add();                              /* a second pad */
    began = now_us();
    pnp(IRP_MN_REMOVE_DEVICE);
    chk(now_us() - began < 80000, "with a second pad there the removal does not wait");
    free(Dev);
    child_irp(IRP_MJ_CLOSE, 0);
    Dev = first;
    Hid.MiniDeviceExtension = first;
    pnp(IRP_MN_REMOVE_DEVICE);
    free(Dev);
}

static void test_failed_start(void)
{
    static const UCHAR keyboard[] = { 0x05, 1, 9, 6, 0xA1, 1, 5, 7, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0, 0x25, 1,
                                      0x75, 1, 0x95, 8, 0x81, 2, 0xC0 };
    add();
    Desc = keyboard;
    DescLen = sizeof(keyboard);
    chk(!NT_SUCCESS(pnp(IRP_MN_START_DEVICE)), "a device with no pointer is refused");
    quiet("a refused start");
    chk(!L.Configured, "a refused start leaves the device unconfigured");
    Desc = PadDesc;
    DescLen = sizeof(PadDesc);
    chk(power(PowerDeviceD3) == STATUS_SUCCESS && power(PowerDeviceD0) == STATUS_SUCCESS, "power without a start");
    L.StartStatus = STATUS_UNSUCCESSFUL;
    chk(!NT_SUCCESS(pnp(IRP_MN_START_DEVICE)) && L.ModeSets == 0, "a start refused below");
    H.Ended = 2;
    gone();
}

/* An interface with input that this driver would drop is left to the system's driver. */
static void test_other(int hosted)
{
    static UCHAR d[sizeof(PadDesc) + 23];
    static const UCHAR more[23] = { 5, 1, 9, 6, 0xA1, 1, 0x85, 0x55, 5, 7, 9, 4, 0x15, 0, 0x25, 1, 0x75, 8, 0x95, 1,
                                    0x81, 2, 0xC0 };
    int k;
    memcpy(d, PadDesc, sizeof(PadDesc));
    memcpy(d + sizeof(PadDesc), more, sizeof(more));
    Desc = d;
    DescLen = sizeof(d);
    for (k = 0; k < 2; k++) {
        if (k) {
            d[sizeof(PadDesc) + 1] = 0x0C;
            d[sizeof(PadDesc) + 3] = 1;
            d[sizeof(PadDesc) + 9] = 0x0C;
        }
        add();
        chk(NT_SUCCESS(pnp(IRP_MN_START_DEVICE)) == (k && hosted),
            k ? "a pad with consumer keys" : "a pad with a keyboard is refused");
        H.Ended = 2;
        gone();
    }
    Desc = PadDesc;
    DescLen = sizeof(PadDesc);
}

/* A lower driver that ends every read at once. */
static void test_at_once(void)
{
    add();
    L.AtOnce = 500;
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    chk(UNTIL(L.AtOnce == 0 && L.Read, 3000), "reads that end at once all come");
    chk(L.MostNested == 1, "they are not nested");
    chk(UNTIL(H.Moves == 500, 1000), "and none is lost");
    gone();
}

static void test_errors(void)
{
    static const UCHAR down[] = { PAD_MOUSE_ID, 1, 0, 0 };
    LONGLONG t;
    int reads;
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    UNTIL(L.Read, 500);
    feed(NULL, 0);
    chk(UNTIL(L.Read, 500) && L.Resets == 1 && L.ModeSets == 2, "an error resets the pipe and sets the mode again");
    chk(feed(Step, sizeof(Step)) && UNTIL(H.Moves == 1, 500), "and the input goes on");
    /* An error at once, seen while the submission is still under way. */
    UNTIL(L.Read, 500);
    L.ErrorsAtOnce = 3;
    feed(NULL, 0);
    chk(UNTIL(L.Read, 1000), "errors at once are answered");
    feed(Step, sizeof(Step));
    /* A pad that fails for long is tried once a second, and comes back. */
    UNTIL(L.Read, 500);
    feed(down, sizeof(down));
    chk(UNTIL(H.Buttons == 1 && L.Read, 500), "a button is held");
    L.ErrorsAtOnce = UT_ERROR_LIMIT + 1;
    reads = L.Reads;
    t = now_us();
    feed(NULL, 0);
    chk(UNTIL(L.ErrorsAtOnce == 0, 5000) && UNTIL(L.Read, 3000), "a pad that failed for long comes back");
    chk(H.Buttons == 0, "and let go of its button meanwhile");
    chk(now_us() - t > 900000 && L.Reads - reads < UT_ERROR_LIMIT + 6, "the retries are slow");
    feed(Step, sizeof(Step));
    chk(UNTIL(H.Moves == 3, 500), "and moves the pointer");
    gone();
}

/* The pad is pulled out. Windows removes it only when the driver lets go of it, and finds the
   next pad in that port as another device before that. */
/* The pad answers the request it was sent after ms; 0 when that was taken back before. */
static int answer_late(int ms)
{
    PIRP i;

    usleep(ms * 1000);
    lock();
    i = L.Mute;
    L.Mute = NULL;
    unlock();
    if (i)
        finish(i, STATUS_SUCCESS);
    return i != NULL;
}

/* A pad that needs one and a half seconds for each request is there all the same. */
static void test_slow_pad(void)
{
    LONGLONG t;
    int k, n;

    /* After a power-down it gets the time of a start. */
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    UNTIL(L.Read, 500);
    power(PowerDeviceD3);
    L.Silent = 1;
    power(PowerDeviceD0);
    for (n = 0; n < 6 && !L.Read && UNTIL(L.Mute || L.Read, 500) && !L.Read; n++)
        chk(answer_late(1500), "a slow pad may answer after a power-down");
    chk(n > 1 && UNTIL(L.Read, 500), "and is read then");
    chk(L.Asked == n, "in one round");
    /* A power-down that comes in such a round does not wait for its five seconds. */
    L.Silent = 0;
    power(PowerDeviceD3);
    L.Silent = 1;
    power(PowerDeviceD0);
    chk(UNTIL(L.Mute, 500), "the pad is asked after the power-down");
    t = now_us();
    chk(power(PowerDeviceD3) == STATUS_SUCCESS && now_us() - t < 1800000, "the next power-down comes through in time");
    L.Silent = 0;
    power(PowerDeviceD0);
    chk(UNTIL(L.Read && L.Mode == 3, 2500), "and the pad works after it");
    /* So does the round after one that it missed. */
    L.Silent = 0;
    power(PowerDeviceD3);
    L.Silent = 1;
    power(PowerDeviceD0);
    chk(UNTIL(L.Mute, 500) && UNTIL(!L.Mute, 6000), "the first request after it is not answered");
    for (n = 0; n < 6 && !L.Read && UNTIL(L.Mute || L.Read, 1500) && !L.Read; n++)
        chk(answer_late(1500), "the next round has the time too");
    chk(n > 1 && UNTIL(L.Read, 500), "and the pad is read");
    L.Silent = 0;
    gone();
    /* The tries left to set the mode wait for a report. */
    add();
    L.NoMode = 1;
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    L.Silent = 2;
    chk(UNTIL(L.Asked, 1500), "the mode is asked for again");
    usleep(2300000);
    n = L.Asked;
    chk(n == 1, "once, when no answer comes");
    L.Silent = 0;
    k = L.ModeSets;
    chk(feed(Step, sizeof(Step)) && UNTIL(L.ModeSets > k && L.Mode == 3, 1500), "a report brings the next try");
    gone();
    /* So does one that came while the try before was waiting. */
    add();
    L.NoMode = 1;
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    L.Silent = 1;
    chk(UNTIL(L.Mute && L.Read, 1500) && feed(Step, sizeof(Step)), "a report comes meanwhile");
    chk(UNTIL(!L.Mute, 6000), "and the request has no answer");
    L.Silent = 0;
    chk(UNTIL(L.Mode == 3, 2500), "the next try comes all the same");
    gone();
    /* After an error: two short rounds, then it is only read, and asked again with time when it
       has sent something. */
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    UNTIL(L.Read, 500);
    L.Silent = 1;
    feed(NULL, 0);
    chk(UNTIL(L.Read, 5000), "a pad without an answer is read again");
    n = L.Asked;
    chk(n <= 3, "after two rounds");
    usleep(2300000);
    chk(L.Asked == n && !L.Mute, "and asked nothing more");
    chk(feed(Step, sizeof(Step)) && UNTIL(H.Moves == 1, 500), "it moves the pointer");
    for (k = 0; k < 6 && UNTIL(L.Mute, 1500); k++)
        chk(answer_late(1500), "and may take its time from then on");
    chk(k > 1 && L.Read, "until all is set");
    L.Silent = 0;
    gone();
}

static void test_unplugged(void)
{
    static const UCHAR down[] = { PAD_MOUSE_ID, 1, 0, 0 };
    LONGLONG t;
    int way, k;
    PIRP i;

    /* Its requests hang: the stop does not wait for them, wherever it comes. */
    for (k = 0; k < 6; k++) {
        add();
        pnp(IRP_MN_START_DEVICE);
        readers(1);
        UNTIL(L.Read, 500);
        L.Silent = 1;
        feed(NULL, 0);
        if (k)
            chk(UNTIL(L.Mute, 500), "the recovery asks the pad");
        usleep(k * 30000);
        t = now_us();
        if (k & 1) {
            chk(power(PowerDeviceD3) == STATUS_SUCCESS && now_us() - t < 1500000, "a power-down does not wait for a silent pad");
            t = now_us();
        }
        pnp(IRP_MN_REMOVE_DEVICE);
        chk(now_us() - t < 400000, "nor does the removal");
        chk(L.Asked <= 2, "and few requests are made");
        chk(!L.Mute, "none is left below");
        quiet("remove");
        readers(0);
        free(Dev);
    }
    /* No removal comes: one request a second at most, and the pad can come back. */
    for (way = 1; way < 3; way++) {
        add();
        pnp(IRP_MN_START_DEVICE);
        readers(1);
        UNTIL(L.Read, 500);
        feed(down, sizeof(down));
        chk(UNTIL(H.Buttons == 1 && L.Read, 500), "a button is held");
        L.Silent = way;
        feed(NULL, 0);
        chk(UNTIL(H.Buttons == 0, 200), "a silent pad lets go of its button");
        usleep(3300000);
        chk(L.Asked >= 2 && L.Asked <= 9, "a silent pad is asked twice a second at most");
        L.Silent = 0;
        chk(UNTIL(L.Read, 3000) && feed(Step, sizeof(Step)) && UNTIL(H.Moves == 1, 500), "and goes on when it answers");
        gone();
    }
    /* It answers its reads and no request: it stays a pad that works. */
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    UNTIL(L.Read, 500);
    L.Silent = 2;
    feed(NULL, 0);
    for (k = 0; k < 5; k++)
        chk(UNTIL(L.Read, 2500) && feed(Step, sizeof(Step)), "a pad that answers no request is read all the same");
    chk(UNTIL(H.Moves == 5, 500), "and moves the pointer");
    feed(NULL, 0);
    chk(UNTIL(L.Read, 2500), "after a further error too");
    k = L.Resets;
    usleep(2500000);
    chk(L.Read && L.Resets == k, "and an idle read of it is left alone");
    L.Silent = 0;
    gone();
    /* A request says that the pad is gone while a read is still below, and that one ends well
       with a press: no report would release it any more. */
    add();
    L.NoMode = 5;                       /* so the mode is asked for again beside a read */
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    UNTIL(L.Read, 500);
    L.Gone = 1;
    chk(UNTIL(Dev->Gone, 2500), "a request finds the pad gone");
    feed(down, sizeof(down));
    usleep(100000);
    chk(H.Buttons == 0, "a last press after that is dropped");
    gone();
    /* A stall is an answer. */
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    UNTIL(L.Read, 500);
    L.NoMode = -1;
    t = now_us();
    feed(NULL, 0);
    chk(UNTIL(L.Read, 500) && now_us() - t < 400000, "a pad that stalls a request is read again at once");
    L.NoMode = 0;
    gone();
    /* Reported gone, by a read or by a request: nothing is asked any more, the class driver is
       told once, and what it sends then waits for the removal. */
    for (way = 0; way < 2; way++) {
        add();
        pnp(IRP_MN_START_DEVICE);
        readers(1);
        UNTIL(L.Read, 500);
        feed(down, sizeof(down));
        chk(UNTIL(H.Buttons == 1 && L.Read && Dev->Held == 2, 500), "a button is held");
        L.Gone = 1;
        if (way) {
            feed(NULL, 0);
        } else {
            lock();
            i = L.Read;
            L.Read = NULL;
            unlock();
            finish(i, STATUS_DEVICE_NOT_CONNECTED);
        }
        chk(UNTIL(H.Told >= 1, 500) && UNTIL(H.Buttons == 0, 500), "the reads end, and the button is up");
        usleep(1500000);
        chk(L.Asked <= way, "a pad that is gone is asked nothing");
        chk(H.Told <= 2 && Dev->Held == 2, "the class driver is told once, its next reads wait");
        t = now_us();
        gone();
        chk(now_us() - t < 400000, "and the removal is quick");
    }
}

/* A pad that does not take its mode at first; one that never does stays a mouse. */
static void test_mode(void)
{
    int sets;
    add();
    L.NoMode = 2;
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    chk(L.Mode == 0 && UNTIL(feed(Step, sizeof(Step)), 500) && UNTIL(H.Moves == 1, 500), "a mouse meanwhile");
    chk(UNTIL(L.Mode == 3, 4000), "the mode is asked for again");
    L.NoMode = 1;
    power(PowerDeviceD3);
    L.Mode = 0;
    L.NoMode = 1;
    power(PowerDeviceD0);
    chk(UNTIL(L.Mode == 3, 3000), "after a power-down too");
    sets = L.ModeSets;
    usleep(1500000);
    chk(L.ModeSets == sets, "and not once it is set");
    gone();
}

/* A packet of the wellspring3 family (record 0032, section 7): none or one finger at x. */
static ULONG apple_packet(UCHAR *r, int fingers, int x)
{
    memset(r, 0, 58);
    r[30] = 1;                  /* origin */
    r[32] = (UCHAR)x;
    r[33] = (UCHAR)((unsigned)x >> 8);
    r[35] = 0x0B;               /* y 2816 */
    r[40] = 0x20;               /* touch major 800 */
    r[41] = 0x03;
    r[46] = 0x2C;               /* pressure 300 */
    r[47] = 0x01;
    return fingers ? 58 : 30;
}

static void test_apple(void)
{
    static const UCHAR mouse[3] = { 0, 1, 0 };
    UCHAR r[58];
    ULONG n;
    int k, moves;

    memset(&A, 0, sizeof(A));
    A.Pid = 0x236;
    Desc = AppleDesc;
    DescLen = sizeof(AppleDesc);
    add();
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "an Apple trackpad starts");
    chk(A.N == 2 && A.Log[0].Request == 1 && A.Log[0].Value == 0x300 && A.Log[1].Request == 9 &&
        A.Log[1].Data[1] == 0x11 && A.Switch == 1 && A.Descriptors == 1,
        "its mode is read and switched, with no SET_IDLE");
    chk(Dev->Pad->MouseLen == 3, "its report descriptor names the mouse report");
    chk(Dev->ReadLen == 478, "it is read by its family's length");
    readers(1);
    for (k = 0; k <= 20; k++) {
        n = apple_packet(r, 1, -1000 + 75 * k);
        chk(UNTIL(feed(r, n), 500), "a packet is read");
    }
    n = apple_packet(r, 0, 0);
    chk(UNTIL(feed(r, n), 500) && UNTIL(H.Moves > 0, 500), "its contacts move the pointer");
    chk(power(PowerDeviceD3) == STATUS_SUCCESS && A.Switch == 8, "it sleeps in mouse mode");
    chk(power(PowerDeviceD0) == STATUS_SUCCESS && UNTIL(L.Read && A.Switch == 1, 500), "and wakes switched");
    A.Refuse = 2;
    chk(pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && A.Switch == 8 && !L.Configured,
        "a stop switches it back, refused twice all the same");
    quiet("Apple stop");
    gone();

    A.N = A.Switch = 0;
    A.Refuse = 1;
    add();
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && A.Switch == 0, "a refused switch fails no start");
    readers(1);
    moves = H.Moves;
    chk(UNTIL(L.Read, 500) && feed(mouse, sizeof(mouse)) && UNTIL(H.Moves == moves + 1, 500),
        "the pointer of its mouse mode is passed on");
    chk(UNTIL(A.Switch == 1, 3500), "and the switch is asked again");
    gone();

    memset(&A, 0, sizeof(A));
    A.Pid = 0x265;
    add();
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && A.N == 1 && A.Log[0].Request == 9 &&
        A.Log[0].Value == 0x302 && A.Log[0].Index == 1 && A.Log[0].Data[0] == 2 && A.Log[0].Data[1] == 1,
        "the Magic Trackpad 2 switch goes to its own interface");
    readers(1);
    chk(pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && A.N == 1, "nothing is sent to it at the stop");
    gone();
    memset(&A, 0, sizeof(A));
    Desc = PadDesc;
    DescLen = sizeof(PadDesc);
}

static void test_power(void)
{
    static const UCHAR down[] = { PAD_MOUSE_ID, 1, 0, 0 };
    PIRP i, i2;
    int k;
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    UNTIL(L.Read, 500);
    feed(down, sizeof(down));
    chk(UNTIL(H.Buttons == 1, 500), "a button is held");
    for (k = 0; k < 4; k++) {
        L.Hold = k & 1;
        chk(power(PowerDeviceD3) == STATUS_SUCCESS, "down");
        chk(UNTIL(H.Buttons == 0, 500), "a power-down lets the button go");
        chk(L.Mode == 0 && !L.Read, "asleep as a mouse, with no read");
        chk(power(PowerDeviceD0) == STATUS_SUCCESS, "up");
        chk(UNTIL(L.Read, 500) && L.Mode == 3, "awake, the mode is set before the read");
    }
    L.PowerStatus = STATUS_UNSUCCESSFUL;
    chk(!NT_SUCCESS(power(PowerDeviceD3)), "a refused power-down");
    chk(UNTIL(L.Read && L.Mode == 3, 500), "gives the input back");
    /* A second power-down of a sleeping pad, done and refused. */
    L.PowerStatus = STATUS_SUCCESS;
    chk(power(PowerDeviceD3) == STATUS_SUCCESS && power(PowerDeviceD3) == STATUS_SUCCESS, "down twice");
    L.PowerStatus = STATUS_UNSUCCESSFUL;
    chk(!NT_SUCCESS(power(PowerDeviceD3)), "down again, refused");
    usleep(50000);
    chk(!L.Read && L.Mode == 0, "leaves it asleep");
    L.PowerStatus = STATUS_SUCCESS;
    power(PowerDeviceD0);
    chk(UNTIL(L.Read && L.Mode == 3, 500), "and one D0 wakes it");
    /* A cancellation that finds no cancel routine yet. */
    L.DeafOnce = 1;
    Due = now_us() + 10000000;
    chk(power(PowerDeviceD3) == STATUS_SUCCESS, "a deaf stack gets a second cancellation");
    Due = 0;
    power(PowerDeviceD0);
    /* Two power-downs, against the rules, and a stop on their heels. */
    UNTIL(L.Read, 500);
    L.Hold = 1;
    i = power_irp(PowerDeviceD3);
    i2 = power_irp(PowerDeviceD3);
    Driver.MajorFunction[IRP_MJ_POWER](&Fdo, i);
    Driver.MajorFunction[IRP_MJ_POWER](&Fdo, i2);
    pnp(IRP_MN_STOP_DEVICE);
    quiet("a stop on the way to sleep");
    wait_free(i);
    wait_free(i2);
    L.SaidAsleep = 0;           /* the second one overtook the first */
    chk(L.NextPower == 17, "each power IRP lets in the next once");
    L.Hold = 0;
    L.Asleep = 0;               /* a stopped pad is started awake */
    pnp(IRP_MN_START_DEVICE);
    chk(UNTIL(L.Read, 500), "started again");
    power(PowerDeviceD3);
    pnp(IRP_MN_STOP_DEVICE);
    quiet("a stop asleep");
    L.Asleep = 0;
    pnp(IRP_MN_START_DEVICE);
    UNTIL(L.Read, 500);
    L.Hold = 1;
    L.PowerStatus = STATUS_UNSUCCESSFUL;
    i = power_irp(PowerDeviceD3);
    Driver.MajorFunction[IRP_MJ_POWER](&Fdo, i);
    UNTIL(L.NLater, 500);
    pnp(IRP_MN_STOP_DEVICE);
    chk(!L.Configured, "a refused power-down during the stop leaves the pad unconfigured");
    wait_free(i);
    gone();
}

static void test_activate(void)
{
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    UNTIL(L.Read, 500);
    chk(ioctl(IOCTL_HID_DEACTIVATE_DEVICE) == STATUS_SUCCESS, "deactivate");
    feed(Step, sizeof(Step));
    usleep(20000);
    chk(H.Moves == 0, "an inactive pad is not read");
    chk(ioctl(IOCTL_HID_ACTIVATE_DEVICE) == STATUS_SUCCESS, "activate");
    chk(UNTIL(L.Read, 500) && feed(Step, sizeof(Step)) && UNTIL(H.Moves == 1, 500), "an active one is");
    gone();
}

/* ---- the wheel for a hosted driver ---- */

static PIRP control(UCHAR major, PFILE_OBJECT f, ULONG code, PVOID buf, ULONG len)
{
    PIRP i = make(major, 0);
    i->Stack[1].DeviceObject = &Control;
    i->Stack[1].FileObject = f;
    i->Stack[1].Parameters.DeviceIoControl.IoControlCode = code;
    i->Stack[1].Parameters.DeviceIoControl.OutputBufferLength = len;
    i->AssociatedIrp.SystemBuffer = buf;
    Driver.MajorFunction[major](&Control, i);
    return i;
}
static PIRP ask(PFILE_OBJECT f, LONG *out, ULONG longs)
{
    return control(IRP_MJ_DEVICE_CONTROL, f, RDCHCTL_WHEEL_WAIT, out, longs * 4);
}
static NTSTATUS file(UCHAR major, PFILE_OBJECT f)
{
    if (major == IRP_MJ_CREATE)
        f->FsContext2 = NULL;
    return wait_free(control(major, f, 0, NULL, 0));
}
static int waits(PIRP i)
{
    int w;
    lock();
    w = !i->Done.Signalled;
    unlock();
    return w;
}
/* The end of a wait that must come by itself; the bytes answered in *bytes. */
static NTSTATUS answer(PIRP i, ULONG *bytes)
{
    chk(UNTIL(!waits(i), 1500), "the wait ends");
    *bytes = (ULONG)i->IoStatus.Information;
    return wait_free(i);
}

/* A frame of two fingers. */
static int fingers(int x1, int x2, int y, int down)
{
    UCHAR r[23] = { 1 };
    r[1] = r[7] = (UCHAR)(down ? 3 : 1);
    r[2] = 1;
    r[8] = 2;
    r[3] = (UCHAR)x1, r[4] = (UCHAR)(x1 >> 8);
    r[9] = (UCHAR)x2, r[10] = (UCHAR)(x2 >> 8);
    r[5] = r[11] = (UCHAR)y;
    r[6] = r[12] = (UCHAR)(y >> 8);
    r[21] = 2;
    return feed(r, sizeof(r));
}
static void gesture(int spread, int down)
{
    int k;
    for (k = 0; k <= 40; k++) {
        chk(UNTIL(fingers(1200 - spread * k, 2400 + spread * k, 400 + down * k, k < 40), 500), "a frame is read");
        usleep(1000);
    }
    usleep(20000);
}
#define SCROLL gesture(0, 16)
static void sideways(void)
{
    int k;
    for (k = 0; k <= 40; k++) {
        chk(UNTIL(fingers(1200 + 30 * k, 2400 + 30 * k, 800, k < 40), 500), "a frame is read");
        usleep(1000);
    }
    usleep(20000);
}
#define PINCH gesture(20, 0)

static void test_wheel(void)
{
    FILE_OBJECT f, g;
    LONG out[3] = { 0, 0, 0 }, got;
    ULONG n;
    PIRP w;
    int plain, k;
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    SCROLL;
    plain = H.Wheel;
    chk(plain < -3, "without a reader the wheel is in the reports");
    chk(file(IRP_MJ_CREATE, &f) == STATUS_SUCCESS && file(IRP_MJ_CREATE, &g) == STATUS_SUCCESS, "opened");
    chk(wait_free(control(IRP_MJ_DEVICE_CONTROL, &f, RDCHCTL_GET_VERSION, out, 8)) == STATUS_SUCCESS &&
        (ULONG)out[1] == (RDCHCAP_VALID | RDCHCAP_WHEEL_WAIT | RDCHCAP_WHEEL_ZOOM), "the version names the wheel alone");
    chk(wait_free(control(IRP_MJ_DEVICE_CONTROL, &f, RDCHCTL_WHEEL_WAIT, out, 2)) == STATUS_BUFFER_TOO_SMALL,
        "a small buffer");
    chk(wait_free(control(IRP_MJ_DEVICE_CONTROL, &f, RDCHCTL_MOUSE_WAIT, out, 8)) == STATUS_INVALID_DEVICE_REQUEST,
        "another request");
    chk(file(IRP_MJ_POWER, NULL) == STATUS_INVALID_DEVICE_REQUEST && L.NextPower == 1 &&
        file(IRP_MJ_PNP, NULL) == STATUS_INVALID_DEVICE_REQUEST &&
        file(IRP_MJ_INTERNAL_DEVICE_CONTROL, NULL) == STATUS_INVALID_DEVICE_REQUEST, "the class's requests for it");
    SCROLL;
    chk(H.Wheel == 2 * plain, "opening it claims nothing");
    w = ask(&f, out, 2);
    chk(waits(w), "the wait waits");
    chk(wait_free(ask(&f, out, 2)) == STATUS_DEVICE_BUSY, "one wait");
    chk(wait_free(ask(&g, out, 2)) == STATUS_DEVICE_BUSY, "one reader");
    feed(Step, sizeof(Step));
    usleep(5000);
    chk(waits(w), "a move does not end it");
    SCROLL;
    chk(w->PendingReturned, "it comes back marked pending");
    chk(answer(w, &n) == STATUS_SUCCESS && n == 8 && out[0] < 0 && out[1] == 0, "a scroll does");
    got = out[0];
    chk(wait_free(ask(&f, out, 1)) == STATUS_SUCCESS, "the rest at once");
    chk(got + out[0] == plain, "no detent is lost or doubled");
    chk(H.Wheel == 2 * plain, "and none goes to the class meanwhile");
    /* cancelled, asleep, the handle closed */
    w = ask(&f, out, 2);
    IoCancelIrp(w);
    chk(answer(w, &n) == STATUS_CANCELLED, "a wait can be cancelled");
    /* one cancelled on its way claims nothing */
    file(IRP_MJ_CLEANUP, &f);
    file(IRP_MJ_CREATE, &f);
    CancelOnSet = 1;
    chk(answer(ask(&g, out, 2), &n) == STATUS_CANCELLED, "a request cancelled on its way ends");
    w = ask(&f, out, 2);
    chk(waits(w), "and claims nothing");
    /* a cancellation that comes with the detents */
    CancelOnTake = w;
    SCROLL;
    chk(answer(w, &n) == STATUS_CANCELLED && n == 0, "a cancellation wins over the detents");
    chk(wait_free(ask(&f, out, 2)) == STATUS_SUCCESS && out[0] == plain, "and the next wait gets them all");
    /* room for the vertical wheel alone */
    w = ask(&f, out, 1);
    H.Pan = 0;
    sideways();
    chk(H.Pan != 0 && waits(w), "a short wait leaves the horizontal wheel to the class");
    IoCancelIrp(w);
    wait_free(w);
    w = ask(&f, out, 2);
    H.Pan = 0;
    sideways();
    chk(answer(w, &n) == STATUS_SUCCESS && n == 8 && out[1] && H.Pan == 0, "a longer one gets it");
    wait_free(ask(&f, out, 2));
    /* a start that comes twice */
    k = L.Reads;
    w = ask(&f, out, 2);
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && L.Reads == k && waits(w), "a second start changes nothing");
    /* another pad is awake: this one's sleep is not the wheel's */
    RdchWheelDevice(TRUE);
    RdchWheelAwake(TRUE);
    power(PowerDeviceD3);
    chk(waits(w), "a wait outlasts the sleep of one pad of two");
    chk(RdchWheelEvent(3, 0) == (RDCH_WHEEL_VERTICAL | RDCH_WHEEL_HORIZONTAL), "the other feeds it");
    power(PowerDeviceD0);
    power(PowerDeviceD3);
    RdchWheelDeliver();
    chk(answer(w, &n) == STATUS_SUCCESS && n == 8 && out[0] == 3, "and its detents outlast that sleep too");
    power(PowerDeviceD0);
    chk(UNTIL(L.Read && L.Mode == 3, 500), "awake again");
    RdchWheelAwake(FALSE);
    RdchWheelDevice(FALSE);
    w = ask(&f, out, 2);
    power(PowerDeviceD3);
    chk(answer(w, &n) == STATUS_SUCCESS && n == 0, "the sleep of the last ends a wait, with nothing");
    w = ask(&f, out, 2);
    chk(waits(w), "a sleeping pad's reader waits");
    power(PowerDeviceD0);
    file(IRP_MJ_CLEANUP, &g);
    chk(waits(w), "another handle's end leaves it");
    file(IRP_MJ_CLEANUP, &f);
    chk(answer(w, &n) == STATUS_CANCELLED, "its own ends it");
    chk(wait_free(ask(&f, out, 2)) == STATUS_CANCELLED, "no wait on a closed handle");
    H.Wheel = 0;
    SCROLL;
    chk(H.Wheel == plain, "the wheel is in the reports again");
    /* a reader that stays away */
    file(IRP_MJ_CREATE, &g);
    w = ask(&g, out, 2);
    usleep(2200000);
    chk(waits(w), "a wait lasts");
    IoCancelIrp(w);
    wait_free(w);
    file(IRP_MJ_CREATE, &f);
    chk(wait_free(ask(&f, out, 2)) == STATUS_DEVICE_BUSY, "the claim outlasts a wait");
    usleep(2100000);
    H.Wheel = 0;
    SCROLL;
    chk(H.Wheel == plain, "but not for long");
    w = ask(&f, out, 2);
    chk(waits(w), "and another reader may come");
    /* a pinch */
    H.Ctrl = 0;
    PINCH;
    chk(H.Ctrl > 0 && waits(w), "a reader with no room for a zoom leaves it to the class");
    IoCancelIrp(w);
    wait_free(w);
    H.Ctrl = 0;
    out[2] = 0;
    w = ask(&f, out, 3);
    PINCH;
    chk(answer(w, &n) == STATUS_SUCCESS && n == 12 && out[2] > 0 && !out[0] && !out[1] && !H.Ctrl,
        "one with room gets the zoom and no Ctrl is pressed");
    /* one that is stopping feeds no zoom */
    w = ask(&f, out, 3);
    if (!waits(w)) {
        wait_free(w);
        w = ask(&f, out, 3);
    }
    lock();
    Dev->WheelAwake = FALSE;
    unlock();
    H.Ctrl = 0;
    PINCH;
    chk(H.Ctrl > 0 && waits(w), "a pad that stops leaves a pinch to the class");
    lock();
    Dev->WheelAwake = TRUE;
    unlock();
    /* waits of different room */
    RdchWheelEvent(1, 0);
    RdchWheelDeliver();
    chk(answer(w, &n) == STATUS_SUCCESS && n == 12 && out[0] == 1 && !out[1] && !out[2], "a detent");
    CancelOnSet = 1;
    chk(answer(ask(&f, out, 1), &n) == STATUS_CANCELLED, "a narrower wait is cancelled on its way");
    chk(RdchWheelZoom(5) && RdchWheelEvent(2, 4) == (RDCH_WHEEL_VERTICAL | RDCH_WHEEL_HORIZONTAL),
        "and changes nothing for the reader");
    chk(answer(ask(&f, out, 1), &n) == STATUS_SUCCESS && n == 4 && out[0] == 2, "a narrow wait gets what fits");
    w = ask(&f, out, 1);
    chk(waits(w), "and then waits");
    IoCancelIrp(w);
    wait_free(w);
    chk(answer(ask(&f, out, 3), &n) == STATUS_SUCCESS && n == 12 && !out[0] && out[1] == 4 && out[2] == 5,
        "a wider one gets the rest");
    /* the last pad goes */
    w = ask(&f, out, 2);
    chk(waits(w), "it waits again");
    pnp(IRP_MN_STOP_DEVICE);
    chk(!waits(w) && answer(w, &n) == STATUS_DEVICE_NOT_CONNECTED, "the stop ends the wait");
    chk(wait_free(ask(&f, out, 2)) == STATUS_DEVICE_NOT_CONNECTED, "without a pad there is none");
    pnp(IRP_MN_START_DEVICE);
    chk(Controls == 1, "one device for every start");
    w = ask(&f, out, 2);
    chk(waits(w), "the same handle works after a start");
    gone();
    chk(!waits(w) && answer(w, &n) == STATUS_DEVICE_NOT_CONNECTED, "the removal ends it too");
    /* Windows NT 4.0: its mouse class has the vertical wheel from Service Pack 3 on */
    for (k = 0; k < 4; k++) {
        static const WCHAR *const packs[] = { L"Service Pack 6", L"Service Pack 1", L"Service Pack 6", L"Service Pack 1" };
        static const ULONG modes[] = { 0, 0, 2, 1 };
        int class = k == 0 || k == 3;
        Reg.Version = L"4.0";
        Reg.Pack = packs[k];
        Reg.WheelMode = modes[k];
        add();
        pnp(IRP_MN_START_DEVICE);
        readers(1);
        file(IRP_MJ_CREATE, &f);
        w = ask(&f, out, 2);
        SCROLL;
        chk(class ? H.Wheel == plain && waits(w) : H.Wheel == 0 && !waits(w), "who gets the vertical wheel of NT 4.0");
        if (k == 0) {
            Reg.WheelMode = 2;
            wheel_again();
            SCROLL;
            chk(!waits(w), "a changed WheelMode works at once");
        }
        gone();
        wait_free(w);
    }
    Reg.Version = Reg.Pack = NULL;
    Reg.WheelMode = 0;
}

static NTSTATUS live(PDEVICE_OBJECT d, ULONG code, void *out, ULONG room, ULONG *got);
static struct rdch_reload_head Again;
static char Waits[64];

/* Record 0048: the settings read again, and the names of those that wait for the pad. */
static NTSTATUS again(void)
{
    static UCHAR block[RDCH_RL_MAX_BLOCK];
    char name[RDCH_RL_NAME_SIZE];
    ULONG n;
    unsigned i;
    NTSTATUS status = live(LIVE, RDCHCTL_RELOAD, block, sizeof(block), &n);

    Waits[0] = 0;
    if (status != STATUS_SUCCESS)
        return status;
    chk(rdch_reload_head(&Again, block, n), "the answer to a reload");
    for (i = 0; i < Again.waiting; i++) {
        chk(rdch_reload_read(name, block, n, i) == RDCH_RL_WAIT_DEVICE, "waits for the device");
        strcat(Waits, name);
    }
    return status;
}
static void wheel_again(void) { chk(again() == STATUS_SUCCESS && Again.changed == 1 && !Again.waiting, "WheelMode"); }

/* ---- the live data ---- */

static volatile int Storm;

static UCHAR Block[RDCH_LV_MAX_BLOCK];
static NTSTATUS live(PDEVICE_OBJECT d, ULONG code, void *out, ULONG room, ULONG *got)
{
    PIRP i = make(IRP_MJ_DEVICE_CONTROL, 0);
    NTSTATUS st;
    i->Stack[1].DeviceObject = d;
    i->Stack[1].Parameters.DeviceIoControl.IoControlCode = code;
    i->Stack[1].Parameters.DeviceIoControl.OutputBufferLength = room;
    i->AssociatedIrp.SystemBuffer = out;
    Driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](d, i);
    KeWaitForSingleObject(&i->Done, 0, 0, FALSE, NULL);
    st = i->IoStatus.Status;
    *got = (ULONG)i->IoStatus.Information;
    free(i);
    return st;
}
/* 1: the pad's row; 0: withheld, 2: no row. */
static int row(struct rdch_live_row *r)
{
    struct rdch_live_head h;
    ULONG n = 0;
    chk(live(LIVE, RDCHCTL_LIVE, Block, sizeof(Block), &n) == STATUS_SUCCESS && rdch_live_head(&h, Block, n), "an answer");
    if (h.flags & RDCH_LV_F_WITHHELD)
        return 0;
    if (!h.count)
        return 2;
    chk(h.count == 1 && rdch_live_read(r, Block, n, 0) && r->kind == RDCH_LV_KIND_PAD && r->id == 1, "the pad's row");
    return 1;
}

static void test_live(const char *what, int allowed)
{
    static const UCHAR down[] = { PAD_MOUSE_ID, 2, 3, 4 }, up[] = { PAD_MOUSE_ID, 0, 0, 0 }, other[] = { 0x7E, 1, 2, 3 };
    static const UCHAR part[23] = { 1, 3, 1, 0xB0, 4, 0x20, 3, 3, 2, 0x60, 9, 0x20, 3, 0, 0, 0, 0, 0, 0, 0, 0, 4 };
    struct rdch_live_row r;
    ULONG n = 0, v[2] = { 0, 0 }, generation;
    PDEVICE_OBJECT old;

    rdch_live.on = 0;
    add();
    chk(Lives == 1 && LiveLinks == 1 && !LIVE->Flags, "the device is there with the pad");
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "start");
    readers(1);
    chk(live(LIVE, RDCHCTL_GET_VERSION, v, 8, &n) == STATUS_SUCCESS && n == 8 && (v[1] & RDCHCAP_LIVE), "it says so");
    chk(live(LIVE, RDCHCTL_GET_VERSION, v, 7, &n) == STATUS_BUFFER_TOO_SMALL && !n, "too small");
    chk(live(LIVE, RDCHCTL_LIVE, Block, RDCH_LV_HEADER_SIZE - 1, &n) == STATUS_BUFFER_TOO_SMALL && !n, "too small");
    chk(live(LIVE, RDCHCTL_WHEEL_WAIT, Block, 8, &n) == STATUS_INVALID_DEVICE_REQUEST, "nothing else");
    chk(!rdch_live.on, "no program asked");
    chk(UNTIL(fingers(1200, 2400, 800, 1), 500) && UNTIL(L.Read, 500), "two fingers");
    chk(!Dev->Pad->Live.events, "and nothing is collected");
    if (!allowed) {
        chk(row(&r) == 0 && !rdch_live.on, what);
        gone();
        return;
    }
    chk(row(&r) == 1, what);
    generation = r.generation;
    chk((r.flags & RDCH_LV_S_ENABLED) && !r.contacts && !r.hw_buttons && !r.touches &&
        !(r.flags & (RDCH_LV_S_DATA | RDCH_LV_S_CONTACTS | RDCH_LV_S_HW_BUTTONS)), "nothing from before the request");
    chk(UNTIL(feed(other, sizeof(other)), 500) && row(&r) == 1 && !r.contacts && !(r.flags & RDCH_LV_S_CONTACTS),
        "a report of neither says nothing");
    chk(UNTIL(fingers(1200, 2400, 800, 1), 500) && UNTIL(L.Read, 500), "the fingers stay");
    chk(row(&r) == 1 && (r.flags & RDCH_LV_S_CONTACTS) && r.contacts == 2 && r.fingers == 2 && r.c[0].x == 1200 &&
        r.c[1].x == 2400 && r.c[0].y == 800, "and show with the next report");
    chk(UNTIL(fingers(1210, 2410, 800, 0), 500) && UNTIL(L.Read, 500), "they leave");
    chk(UNTIL(fingers(1200, 2400, 800, 1), 500) && UNTIL(L.Read, 500), "and come");
    chk(UNTIL(row(&r) == 1 && r.touches == 2 && r.contacts == 2, 500), "a touch");
    chk(UNTIL(fingers(1210, 2410, 800, 0), 500) && UNTIL(L.Read, 500), "they leave");
    chk(UNTIL(feed(down, sizeof(down)), 500) && UNTIL(row(&r) == 1 && r.hw_buttons == 2, 500), "a button of the pad");
    chk(r.sent_buttons == 2 && r.presses[1] == 1 && r.sum_x == 3 && r.sum_y == 4 && r.contacts == 0 && r.lifts >= 1, "as sent");
    chk(UNTIL(feed(up, sizeof(up)), 500) && UNTIL(row(&r) == 1 && !r.hw_buttons && !r.sent_buttons, 500), "and up");
    ioctl(IOCTL_HID_DEACTIVATE_DEVICE);
    chk(row(&r) == 1 && !(r.flags & RDCH_LV_S_ENABLED), "switched off");
    ioctl(IOCTL_HID_ACTIVATE_DEVICE);
    /* a program that stops asking ends it */
    usleep(1100000);
    chk(UNTIL(feed(down, sizeof(down)), 500) && UNTIL(!rdch_live.on, 500), "nobody asks: nothing is collected");
    chk(row(&r) == 1 && !(r.flags & RDCH_LV_S_DATA) && !r.hw_buttons, "a new period");
    /* the pad leaves its touch mode in the middle of a frame */
    chk(UNTIL(feed(part, sizeof(part)), 500) && row(&r) == 1 && !(r.flags & (RDCH_LV_S_CONTACTS | RDCH_LV_S_HW_BUTTONS)),
        "a part of a frame says nothing");
    chk(UNTIL(feed(down, sizeof(down)), 500) && UNTIL(row(&r) == 1 && r.hw_buttons == 2, 500) && (r.flags & RDCH_LV_S_HW_BUTTONS) &&
        !(r.flags & RDCH_LV_S_CONTACTS) && !r.contacts, "the mouse's button shows all the same");
    chk(UNTIL(feed(up, sizeof(up)), 500), "and up");
    pnp(IRP_MN_STOP_DEVICE);
    chk(row(&r) == 2, "a stopped pad has no row");
    old = LIVE;
    gone();
    chk(Lives == 0 && LiveLinks == 0, "the last pad takes the device along");
    chk(live(old, RDCHCTL_LIVE, Block, sizeof(Block), &n) == STATUS_NO_SUCH_DEVICE && !n, "an old handle gets nothing");
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    chk(row(&r) == 1 && r.generation != generation, "another pad");
    chk(live(old, RDCHCTL_LIVE, Block, sizeof(Block), &n) == STATUS_NO_SUCH_DEVICE, "the old handle still does not");
    gone();
}

/* Who may have it: record 0013's rule. */
static void test_live_who(WCHAR *path)
{
    static const UCHAR down[] = { PAD_MOUSE_ID, 2, 3, 4 };
    struct rdch_live_row r;
    UNICODE_STRING name;
    ULONG n;

    windows(6, 1, 1), Session = 1;
    test_live("on Windows 7 the console's session has it", 1);
    Session = 2;
    test_live("another session has not", 0);
    Session = 0;
    test_live("nor has a service", 0);
    windows(5, 1, 0xFFFFFFFF), Session = 0xFFFFFFFF;
    test_live("nobody has between two sessions", 0);
    windows(5, 0, 5), Session = 0;
    test_live("on Windows 2000 session 0", 1);
    Session = 5;
    test_live("and no other", 0);
    windows(5, 1, 0), Session = 0, NoSession = 1;
    test_live("a caller that cannot be told", 0);
    NoSession = 0;
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    MoveConsole = 2;
    chk(row(&r) == 0, "the console went elsewhere meanwhile");
    windows(5, 1, 0);
    /* another session comes and goes between two requests */
    rdch_live.on = 0;
    chk(row(&r) == 1 && rdch_live.on, "the console's session");
    *(ULONG *)(SharedPage + 0x2D8) = 3;
    chk(UNTIL(feed(down, sizeof(down)), 500) && UNTIL(!rdch_live.on, 500), "a report for another session ends it");
    *(ULONG *)(SharedPage + 0x2D8) = 0;
    chk(row(&r) == 1 && !(r.flags & RDCH_LV_S_DATA) && !r.sent_buttons && !r.hw_buttons, "and never reaches the first");
    Dispatch = 1;
    chk(live(LIVE, RDCHCTL_LIVE, Block, sizeof(Block), &n) == STATUS_INVALID_DEVICE_STATE && !n, "not from a dispatch routine");
    Dispatch = 0;
    gone();
    Reg.Hosted = 1, NoSession = 1;
    RtlInitUnicodeString(&name, path);
    DriverEntry(&Driver, &name);
    test_live("under the host on NT everybody has the console", 1);
    Reg.Terminal = 1;
    test_live("but on Terminal Server", 0);
    Reg.Hosted = Reg.Terminal = NoSession = 0;
    Controls = 0;                       /* the wheel's device, which stays */
    DriverEntry(&Driver, &name);
}

/* What two fingers scroll while a program asks again and again, at every frame. */
static int scrolled(int asks)
{
    int k, a, wheel;

    lock();
    H.Wheel = H.Other = 0;
    unlock();
    for (k = 0; k <= 40; k++) {
        chk(UNTIL(fingers(1200, 2400, 400 + 16 * k, k < 40), 500) && UNTIL(L.Read, 500), "a frame is read");
        for (a = 0; a < asks; a++)
            chk(again() == STATUS_SUCCESS, "asked again");
        usleep(1000);
    }
    usleep(150000);
    lock();
    wheel = H.Other ? 0 : H.Wheel;      /* 0: something but the scroll came too */
    unlock();
    chk(wheel, "a scroll and nothing else");
    return wheel;
}

static void test_reload(void)
{
    int alone, pool, keys;
    UCHAR small[RDCH_RL_HEADER_SIZE];
    ULONG n;

    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    chk(again() == STATUS_SUCCESS && !Again.changed && !Again.waiting &&
        Again.groups == (RDCH_RL_G_PAD | RDCH_RL_G_MOUSE), "nothing changed");
    chk(UNTIL(fingers(1200, 2400, 800, 1), 500) && UNTIL(L.Read, 500), "two fingers");
    Reg.Speed = 300;
    chk(again() == STATUS_SUCCESS && Again.changed == 1 && !Again.waiting && (Again.flags & RDCH_RL_F_LATER), "a new speed");
    chk(UNTIL(fingers(1210, 2410, 810, 1), 500) && UNTIL(L.Read, 500) && Dev->Pad->Ptp.Speed == 100, "not in this touch");
    chk(UNTIL(fingers(1210, 2410, 810, 0), 500) && UNTIL(L.Read, 500), "they leave");
    usleep(150000);                     /* their tap's click ends */
    chk(UNTIL(fingers(1200, 2400, 800, 1), 500) && UNTIL(L.Read, 500) && Dev->Pad->Ptp.Speed == 300, "but in the next");
    chk(UNTIL(fingers(1210, 2410, 810, 0), 500) && UNTIL(L.Read, 500), "they leave");
    Reg.NoGestures = Reg.Pinch = 1;
    chk(again() == STATUS_SUCCESS && !Again.changed && !strcmp(Waits, "TouchpadGesturesTouchpadPinch") &&
        Again.device == RDCH_RL_G_PAD, "what the pad's start settles");
    chk(again() == STATUS_SUCCESS && !strcmp(Waits, "TouchpadGesturesTouchpadPinch"), "it is named until then");
    Reg.NoGestures = Reg.Pinch = 0;
    chk(again() == STATUS_SUCCESS && !Again.waiting, "or the old values are back");
    Reg.Gone = 1;
    Reg.Speed = 50;
    chk(live(LIVE, RDCHCTL_RELOAD, small, sizeof(small), &n) == STATUS_UNSUCCESSFUL && !n && OsGetConfig("TouchpadSpeed", 100) == 300,
        "settings that cannot be read change nothing");
    Reg.Gone = 0;
    Reg.Broken = 1;
    chk(live(LIVE, RDCHCTL_RELOAD, small, sizeof(small), &n) == STATUS_UNSUCCESSFUL && !n && OsGetConfig("TouchpadSpeed", 100) == 300,
        "nor does a single one");
    Reg.Broken = 0;
    chk(live(LIVE, RDCHCTL_RELOAD, small, sizeof(small) - 1, &n) == STATUS_BUFFER_TOO_SMALL && !n, "too small");
    Reg.Pinch = 1;
    pnp(IRP_MN_STOP_DEVICE);
    pnp(IRP_MN_START_DEVICE);
    chk(again() == STATUS_SUCCESS && !Again.waiting && !Again.changed, "the next start takes them");
    Reg.Pinch = 0;
    chk(again() == STATUS_SUCCESS && !Again.waiting && Again.changed == 1, "pinch off needs no start");
    alone = scrolled(0);
    pool = Pool;
    keys = KeysOpen;
    chk(alone && scrolled(25) == alone && scrolled(0) == alone, "a thousand requests in a scroll leave it as it is");
    chk(Pool == pool && KeysOpen == keys, "and take no memory and no key");
    Reg.Speed = 0;
    gone();
}

static void *poller(void *x)
{
    struct rdch_live_row r;
    while (Storm) {
        (void)row(&r);
        usleep(rnd(1000));
    }
    return x;
}

/* Everything at once, in any order, and then a removal. */
static void *helper(void *x)
{
    while (Storm) {
        FILE_OBJECT f;
        LONG out[3];
        int k;
        if (file(IRP_MJ_CREATE, &f) != STATUS_SUCCESS) {
            usleep(100);
            continue;
        }
        for (k = rnd(6); k >= 0; k--) {
            PIRP w = ask(&f, out, 1 + rnd(3));
            usleep(rnd(400));
            if (k)
                IoCancelIrp(w);
            else
                file(IRP_MJ_CLEANUP, &f);
            wait_free(w);
        }
    }
    return x;
}
static void *device(void *x)
{
    while (Storm) {
        switch (rnd(12)) {
        case 0: feed(NULL, 0); break;
        case 1: lock(); L.AtOnce = rnd(20); unlock(); break;
        case 2: lock(); L.ErrorsAtOnce = rnd(3); unlock(); break;
        case 3: case 4: case 5: case 6: fingers(1200, 2400, (int)(now_us() / 100 % 1900), 1); break;
        default: feed(Step, sizeof(Step));
        }
        usleep(rnd(300));
    }
    return x;
}
static void *sleeper(void *x)
{
    while (Storm) {
        L.PowerStatus = rnd(5) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
        power(PowerDeviceD3);
        usleep(rnd(500));
        L.PowerStatus = STATUS_SUCCESS;
        power(PowerDeviceD0);
        usleep(rnd(1500));
    }
    return x;
}
static void *switcher(void *x)
{
    while (Storm) {
        ioctl(IOCTL_HID_DEACTIVATE_DEVICE);
        usleep(rnd(300));
        ioctl(IOCTL_HID_ACTIVATE_DEVICE);
        usleep(rnd(3000));
    }
    return x;
}

static void test_storm(int rounds)
{
    void *(*const who[])(void *) = { device, sleeper, switcher, helper, poller };
    pthread_t t[5];
    int r, k, moves;
    Jitter = 1;
    for (r = 0; r < rounds; r++) {
        add();
        chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "start in the storm");
        H.CancelSome = 1;
        readers(1);
        Storm = 1;
        for (k = 0; k < 5; k++)
            pthread_create(&t[k], NULL, who[k], NULL);
        usleep(5000 + rnd(30000));
        if (r % 3 == 2) {
            /* the end comes in the middle of it */
            pnp(r % 2 ? IRP_MN_STOP_DEVICE : IRP_MN_SURPRISE_REMOVAL);
            Storm = 0;
            for (k = 0; k < 5; k++)
                pthread_join(t[k], NULL);
        } else {
            Storm = 0;
            for (k = 0; k < 5; k++)
                pthread_join(t[k], NULL);
            L.AtOnce = L.ErrorsAtOnce = 0;
            moves = H.Moves;
            chk(UNTIL(feed(Step, sizeof(Step)) && UNTIL(H.Moves > moves, 200), 4000), "the pad works after the storm");
            if (r % 4 == 1)
                L.Gone = 1;
        }
        H.CancelSome = 0;
        gone();
    }
    Jitter = 0;
}

/* Whether the class driver's start runs on the thread that asks for it. */
static int start_here(void)
{
    int here;
    add();
    readers(1);
    here = pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && pthread_equal(ClassThread, pthread_self());
    gone();
    return here;
}

/* Under the host on NT the class driver's whole start has a stack of its own. */
static void test_start_thread(WCHAR *path, WCHAR *path9x)
{
    UNICODE_STRING name;
    Reg.Hosted = 0;
    RtlInitUnicodeString(&name, path);
    chk(DriverEntry(&Driver, &name) == STATUS_SUCCESS && Driver.DriverUnload && start_here(), "without the host the entry stays the class driver's");
    Reg.Hosted = 1;
    RtlInitUnicodeString(&name, path9x);
    chk(DriverEntry(&Driver, &name) == STATUS_SUCCESS, "it loads on Windows 95");
    On9x = 1;
    chk(start_here(), "there too");
    On9x = 0;
    RtlInitUnicodeString(&name, path);
    chk(DriverEntry(&Driver, &name) == STATUS_SUCCESS &&
        !Driver.DriverUnload, "under the host on NT it is the driver's, and the image stays from the first start on");
    add();
    ClassCalls = 0;
    NoThread = 1;
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES && !ClassCalls && !Dev->Started,
        "without a thread the start fails, and nothing is started");
    NoThread = 0;
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && ClassCalls == 1 &&
        !pthread_equal(ClassThread, pthread_self()), "the class driver's start is on another thread");
    readers(1);
    chk(UNTIL(L.Read, 500) && feed(Step, sizeof(Step)) && UNTIL(H.Moves == 1, 500), "the pad works");
    chk(pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && ClassCalls == 2 && pthread_equal(ClassThread, pthread_self()),
        "a stop stays on the caller's");
    chk(UNTIL(Threads == 0, 500), "the start's thread has ended");
    L.StartStatus = STATUS_UNSUCCESSFUL;
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL, "a start refused below comes back as that");
    chk(UNTIL(Threads == 0, 500), "and its thread ends too");
    L.StartStatus = 0;
    gone();
}

/* rdc-winwdm's gateway on Windows 95 has few places: no wait takes long. */
static void test_95(WCHAR *path)
{
    UNICODE_STRING name;
    FILE_OBJECT f;
    LONG out[2];
    LONGLONG t;
    PIRP w;
    ULONG n;
    RtlInitUnicodeString(&name, path);
    DriverEntry(&Driver, &name);
    add();
    pnp(IRP_MN_START_DEVICE);
    readers(1);
    chk(!Driver.DriverUnload && Keeps == 3, "on Windows 95 the image stays too");
    file(IRP_MJ_CREATE, &f);
    t = now_us();
    w = ask(&f, out, 2);
    chk(answer(w, &n) == STATUS_SUCCESS && n == 0 && now_us() - t > 900000, "a second, and no detents");
    w = ask(&f, out, 2);
    SCROLL;
    chk(answer(w, &n) == STATUS_SUCCESS && out[0] < 0 && H.Wheel == 0, "the reader has the wheel");
    /* the timer of an earlier wait */
    wait_free(ask(&f, out, 2));
    t = now_us();
    w = ask(&f, out, 2);
    usleep(300000);
    SecondDpc->Routine(SecondDpc, SecondDpc->Context, NULL, NULL);
    chk(waits(w), "a timer that comes early ends nothing");
    chk(answer(w, &n) == STATUS_SUCCESS && n == 0 && now_us() - t > 900000, "and the wait lasts its second");
    /* a click, and one that a stop cuts short: each release comes, and the pointer is back */
    {
        static const UCHAR down[] = { 5, 1, 0, 0 }, up[] = { 5, 0, 0, 0 };
        int steps = H.Steps, x = H.Moves, rel = H.Releases;
        chk(Dev->Pad->Gap, "Windows 95 has the gap");
        chk(UNTIL(feed(down, sizeof(down)), 500) && UNTIL(feed(up, sizeof(up)), 500), "a click");
        chk(UNTIL(H.Releases == rel + 1, 500) && UNTIL(!upad_owed(Dev->Pad), 900), "released, and the timer ends the rest");
        chk(UNTIL(H.Steps == steps + 2, 500) && H.Moves == x, "a step and back");
        chk(UNTIL(feed(down, sizeof(down)), 500) && UNTIL(H.Buttons == 1, 500), "a press");
        t = now_us();
        chk(pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && H.Buttons == 0 && now_us() - t < 1500000, "a stop lets go of it, in time");
        chk(H.Steps == steps + 4 && H.Moves == x, "with its step and back");
        quiet("stop with a button down");
        chk(pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "start again");
    }
    CancelOnSet = 1;
    chk(answer(ask(&f, out, 2), &n) == STATUS_CANCELLED && !Timers, "a cancelled wait leaves no timer");
    gone();
}

static void *watchdog(void *x)
{
    int seen = -1, k;
    (void)x;
    for (;;) {
        for (k = 0; k < 20; k++) {
            sleep(1);
            if (Due && now_us() > Due) {
                printf("FAIL a stop or a wait does not end\n");
                abort();
            }
        }
        if (seen == Checks) {
            printf("FAIL nothing moved for 20 s: a deadlock after: %s\n", Last);
            abort();
        }
        seen = Checks;
    }
}

int main(int argc, char **argv)
{
    static WCHAR path[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\rdcutpad";
    static WCHAR path9x[] = L"System\\CurrentControlSet\\Services\\rdcutpad";
    UNICODE_STRING name;
    pthread_condattr_t ca;
    pthread_t t;
    int rounds = argc > 1 ? atoi(argv[1]) : 100;

    First = argc > 2;           /* an altered copy: the first failure is enough */
    setvbuf(stdout, NULL, _IOLBF, 0);
    pthread_condattr_init(&ca);
    pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&C, &ca);
    pthread_create(&t, NULL, clock_thread, NULL);
    pthread_create(&t, NULL, bus_thread, NULL);
    pthread_create(&t, NULL, watchdog, NULL);
    Driver.DriverExtension = &Extension;
    RtlInitUnicodeString(&name, path9x);
    chk(DriverEntry(&Driver, &name) == STATUS_SUCCESS, "the driver loads on 9x");
    On9x = 1;
    NoKeep = 1;
    add();
    chk(Lives == 0, "without it there is no live device: a handle could outlive the image");
    chk(pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES && Threads == 0, "without its device there is no thread");
    H.Ended = 2;
    gone();
    NoKeep = 0;
    test_failed_start();
    test_life();
    test_closed();
    chk(Keeps == 1 && !Kept.Flags, "one device keeps the image, for good");
    chk(Driver.MajorFunction[IRP_MJ_CREATE](&Kept, control_free()) == STATUS_INVALID_DEVICE_REQUEST, "and takes no requests");
    /* 98 and Me delete the driver object after the last pad: the class driver has to hear of it. */
    chk(Driver.DriverUnload == class_unload, "on 98 and Me the class driver's unload routine stays");
    if (Driver.DriverUnload)
        Driver.DriverUnload(&Driver);
    chk(!Registered, "and it forgets the driver");
    test_live("on 9x there is one session", 1);
    test_reload();
    On9x = 0;
    RtlInitUnicodeString(&name, path);
    chk(DriverEntry(&Driver, &name) == STATUS_SUCCESS && Driver.DriverUnload, "the driver loads");
    chk(Driver.MajorFunction[IRP_MJ_CREATE](&Fdo, control_free()) == STATUS_INVALID_DEVICE_REQUEST, "no way into a pad's device");
    test_life();
    test_closed();
    test_failed_start();
    test_other(0);
    test_at_once();
    test_errors();
    test_unplugged();
    test_slow_pad();
    test_mode();
    test_apple();
    test_power();
    test_activate();
    chk(Controls == 0 && Driver.DriverUnload, "where the packages do not ask for it there is no device");
    test_live_who(path);
    Reg.Hosted = Reg.Pinch = NoLink = 1;
    test_activate();
    chk(Lives == 0 && LiveLinks == 0, "nor is the live one");
    chk(Controls == 0 && Driver.DriverUnload, "a device without its link is not kept");
    NoLink = 0;
    Due = now_us() + 60000000;
    test_wheel();
    Due = 0;
    chk(!Control.Flags && !Driver.DriverUnload, "the device is ready, and the image stays");
    test_other(1);
    test_start_thread(path, path9x);     /* leaves the driver hosted for what follows */
    test_storm(rounds);
    On9x = 1;
    Due = now_us() + 60000000;
    test_95(path9x);
    Due = 0;
    printf("tdrv: %d checks, %d failed\n", Checks, Fails);
    fflush(stdout);
    _exit(Fails != 0);          /* the helper threads never end */
}
