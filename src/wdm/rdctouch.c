/*
 * RDCTOUCH.SYS - USB touch HID minidriver under hidclass.sys.
 * Translate mode uses the presentation of design record 0002, 5.3.
 * Native mode presents the original device's descriptor and reports.
 *
 * Arrived as TOUCHWIN's twwdm.c.
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#ifdef RDCTOUCH_NT_CONTROL
#ifndef _NTIFS_
#include <ntifs.h>
/* Keep the Windows 2000 export even when pool tagging is enabled. */
#undef ExFreePool
/* The kit hides this declaration at the NTDDI levels used here. */
NTSYSAPI NTSTATUS NTAPI RtlSetGroupSecurityDescriptor(PSECURITY_DESCRIPTOR Sd, PSID Group,
                                                     BOOLEAN Defaulted);
#endif
#else
/* ntddk.h redirects ExFreePool to a later kernel export. */
#include <wdm.h>
#endif
#include <hidport.h>
#include <usbdi.h>
#include <usbdlib.h>
#ifdef RDCTOUCH_NT_CONTROL
#include <usbbusif.h>
#endif

#include "descbuild.h"
#ifndef RDCTOUCH_NT_CONTROL
#include "rdcscreen95.h"
#endif
#include "../include/rdctctl.h"
#include "../include/rdchctl.h"
#include "../include/rdchdiag.h"
#include "../core/status/rdchstat.h"
#include "../core/status/rdchlive.h"
#include "../core/status/rdchreload.h"
#include "../core/calib/calib.h"
#include "../core/touch/core/twlive.h"
#include "../core/diag/snapexport.h"
#include "../core/store/rdchbind.h"
#include "../core/calib/calibload.h"
#ifndef RDCTOUCH_NT_CONTROL
#include "../core/wheel/rdchwheel.h"
#endif
#include "../core/touch/bind/tbind.h"
#include "../core/touch/bind/tbpanel.h"
#include "../core/touch/bind/tpass.h"
#include "../core/touch/bind/tgroup.h"
#include "../core/touch/vendor/tvstart.h"
#include "../core/touch/wacom/twcdesc.h"

#ifdef RDCTOUCH_NT_CONTROL
#define TOUCH_KERNEL_HANDLE OBJ_KERNEL_HANDLE
#else
#define TOUCH_KERNEL_HANDLE 0
#endif

/* TWCTL opens the FF54h/57h collection directly. The guest INF gives it a null install. */
static const UCHAR g_Vendor[] = {
    0x06, 0x54, 0xFF, 0x09, 0x57, 0xA1, 0x01,
    0x85, TW_REPID_INFO, 0x09, 0x02, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 64, 0xB1, 0x02,
    0x85, TW_REPID_CMD, 0x09, 0x03, 0x95, (UCHAR)sizeof(struct tw_cmd), 0xB1, 0x02,
    0x85, TW_REPID_TOUCH, 0x09, 0x04, 0x95, (UCHAR)sizeof(struct tw_touch), 0xB1, 0x02,
    0xC0,
};

#define QLEN    64
/* The contacts of a collection that a halted reader can release: their reports, one
 * contact each at the worst, fit the queue beside a pen's and a mouse's. */
#define NATIVE_CONTACTS (QLEN - 4)

/* What HID class holds of a collection in native mode, by the reports it was given. */
typedef struct {
    UCHAR n, buttons;               /* contacts that are down; a pad or mouse button */
    struct {
        LONG id, x, y, w, h, press;
        UCHAR conf, seen, up;       /* in this frame; up: forgotten when the frame is whole */
        UCHAR slot;                 /* its place in a report of a device without a count */
    } c[NATIVE_CONTACTS];
} NATIVE_HELD;
#define MAX_PACKET 1024
#define MAXRD   0xFFFFUL
/* Pipes[].MaximumTransferSize stays at its PAGE_SIZE default, so a read
 * longer than one page is refused at Start (pre-XP stacks reject more). */
#define MAX_READ  PAGE_SIZE
#define READ_FAILURE_LIMIT 3
#define READ_RETRY_TIME 1000000 /* 100 ms in 100 ns units */
#define REPORT_INPUT    0
#define REPORT_OUTPUT   1
#define REPORT_FEATURE  2

/* Record 0002, section 24: RDCTOUCH's detail codes for RDCH_REASON_OTHER. */
#define TOUCH_DETAIL_CONFIG 1
#define TOUCH_DETAIL_REPORT 2
#define TOUCH_DETAIL_READ_LENGTH 3
#define TOUCH_DETAIL_READER_HALTED 4
#define TOUCH_DETAIL_WORKER 5
#define TOUCH_DETAIL_INPUT_GONE 6
#define TOUCH_DETAIL_PROFILE 7
#define TOUCH_DETAIL_PROGRAM 8
#define PANEL_FRAMES 16                 /* frames kept from one read of a vendor panel */
#define START_STEPS 8                   /* tb_hid_program writes at most 5 */
#define START_TIMEOUT 5000              /* USB_CTRL_SET_TIMEOUT, for a step that names none */
#define START_BUFFER 64                 /* tb_run's transfer buffer: the default program's
                                           features are at most 16 bytes */
#define TOUCH_DRIVER_VERSION 0x01000000UL

#define SNAP_ID_SIZE (RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_SIZE + RDCH_SN_ID_ACPI_SIZE)
#define SNAP_DESC_SIZE (RDCH_SN_DESC_DATA + RDCH_SN_REPORT_DESC_MAX)
#define SNAP_CONFIG_SIZE (RDCH_SN_CFG_DATA + RDCH_SN_CONFIG_MAX)
#define SNAP_RECORD_SIZE (RDCH_SN_REPORT_DATA + RDCH_SN_REPORT_MAX)
#define SNAP_FEATURE_SIZE (RDCH_SN_FEAT_DATA + 16)
#define SNAP_CAL_SIZE RDCH_SN_CAL_STORE_SIZE
#define SNAP_IDENTITY_MAX (4 * RDCH_SN_BLOCK_SIZE + SNAP_ID_SIZE + SNAP_DESC_SIZE + \
                           SNAP_CONFIG_SIZE + RDCH_SN_USB_DEVICE_SIZE)
C_ASSERT(RDCH_SN_SIZE + SNAP_IDENTITY_MAX + 7 * RDCH_SN_BLOCK_SIZE + SNAP_DESC_SIZE +
         SNAP_FEATURE_SIZE + RDCH_SN_BINDING_SIZE + RDCH_SN_TRANSFER_SIZE +
         RDCH_SN_PROFILE_SIZE + SNAP_CAL_SIZE + RDCH_SN_REPORT_COUNT * SNAP_RECORD_SIZE <=
         RDCH_SN_MAX);
C_ASSERT(RDCH_SN_REF_BLOCKS + SNAP_IDENTITY_MAX <= RDCH_SN_REFUSED_MAX);
C_ASSERT(RDCH_SN_SIZE + 2 * RDCH_SN_BLOCK_SIZE + RDCH_SN_DRV_PATH +
         RDCH_SN_REFUSED_MAX <= RDCH_SN_MAX);

struct snap_descriptors {
    UCHAR identity[SNAP_ID_SIZE], device[RDCH_SN_USB_DEVICE_SIZE];
    UCHAR config[SNAP_CONFIG_SIZE], report[SNAP_DESC_SIZE];
};

#define MOUSE_READERS 8
/* Record 0030 section 8.1: a panel that sends vendor packets instead of HID reports. Its
 * frames become reports of tb_panel_desc, which stands in for the device's descriptor. */
typedef struct _PANEL {
    const struct tv_family *Family;
    const struct tv_program *Start;
    struct tv_state State;              /* the reader's; reset only while it is quiet */
    struct tw_frame Frames[PANEL_FRAMES];
    struct tb_panel Last;
    UCHAR Report[TB_PANEL_BYTES];
    UCHAR Ack[sizeof(tv_nexio_ack)];
    URB AckUrb;
    UCHAR Buffer[TV_START_BUFSIZE];     /* tb_run's */
    /* A Wacom protocol tablet (section 8.4), when Model is set: its reports are those of
     * twc_desc, its mode switch a program of its own, its mouse mode parsed by Device. */
    const struct twc_model *Model;
    struct twc_state Twc;
    struct twc_out Decoded;
    struct tw_hid Device;               /* the device's own descriptor, parsed */
    struct tv_program TwcProgram;
    struct tb_step TwcSteps[TWC_PROGRAM_MAX];
    UCHAR TwcReport[TWC_REPORT_MAX];
    UCHAR TwcLift[TWC_REPORT_MAX];      /* ReleasePanel's, apart from the reader's */
    ULONG RawSize;                      /* the longest packet */
} PANEL;

/* Record 0030 section 6.1: the device's other collections in translate mode. The map does not
 * change while the device is started; the queue is under Lock. */
typedef struct _PASS {
    struct tp_map Map;
    struct tp_queue Queue;
    ULONG Epoch;                        /* the console session of the reports delivered */
    UCHAR Reports[1];                   /* TP_SLOTS times the longest input report */
} PASS;

typedef struct _DEVX {
    PDEVICE_OBJECT Lower, Pdo;
#ifdef RDCTOUCH_NT_CONTROL
    PDEVICE_OBJECT Fdo;
#endif
    KSPIN_LOCK Lock;
    LIST_ENTRY SnapshotLink;
    /* the USB device */
    USB_DEVICE_DESCRIPTOR Dd;
    USB_CONFIGURATION_DESCRIPTOR ConfigHead;
    PUSB_CONFIGURATION_DESCRIPTOR Cd;
    PURB    Sel;
    USBD_PIPE_HANDLE In, Out;           /* Out: a bulk panel's (NEXIO) */
    USHORT  InMax, HidVersion;
    UCHAR UsbSpeed;
    UCHAR   Iface;
    UCHAR  *Rd;                         /* the device's report descriptor */
    ULONG   RdLen;
    ULONG DeviceBytes, ConfigHeadBytes, ConfigBytes, ReportBytes;
    BOOLEAN ConfigValidated;
    NTSTATUS ReportStatus;
    UCHAR UsbClass, UsbSubclass, UsbProtocol, Alternate, Endpoint;
    BOOLEAN ReportRequested, Keyboard, TransferSafe;
    UCHAR Binding[RDCH_SN_BINDING_SIZE];
    /* Record 0030: the node (TB_MI_WHOLE or the &MI_nn interface), its profile row and
       the profile's start program. */
    int Mi, ProfileClass;
    const struct tb_profile *Profile;
    UCHAR ProfileBlock[RDCH_SN_PROFILE_SIZE];
    struct tb_step HidProgram[START_STEPS];
    const struct tb_step *Program;
    int ProgramSteps;
    PANEL *Panel;
    struct tg_member Group;             /* its tag is NULL: never in a group */
    BOOLEAN GroupLifted;                /* the gesture is over; its last output may be on its way */
    tw_u32 GroupLiftMs;
    PASS *Pass;                         /* NULL: release 1's descriptor alone */
    PIRP AckIrp, AckCancel;             /* the one acknowledgement in flight */
    KEVENT AckIdle;
    LONGLONG AckStarted;
    ULONG AcksOwed;
    BOOLEAN AckWatch;                   /* the worker's next wait ends at the deadline */
    BOOLEAN AckExpired;                 /* the one in flight is counted as failed already */
    BOOLEAN AckPump, IdsRead;           /* IdsRead: the node's hardware ids were read */
    ULONG PanelPackets, PanelDropped, PanelLost, AckFailures;
    UCHAR PanelFirmware[3];             /* known, major, minor */
    UCHAR ModeReport[16], SelectReport[16], StartBuffer[START_BUFFER];
    UCHAR StartFeature[SNAP_FEATURE_SIZE];
    ULONG FeatureBytes, CaptureLength, CaptureId, CaptureEpoch, CaptureNext, CaptureCount;
    UCHAR Captured[RDCH_SN_REPORT_COUNT][SNAP_RECORD_SIZE];
    ULONG Transfers[RDCH_SN_TRANSFER_SIZE / 4];
    USHORT  ReportBits[3][256];
    UCHAR  *Up;                         /* the descriptor hidclass gets */
    ULONG   UpLen;
    BOOLEAN Native, Enabled, ModeSet, VendorUp;
    BOOLEAN Stopping, OwnsConfig, SurpriseRemoved, Powered, InD0;
    LONG Outstanding;
    KEVENT  Idle, Submitted, ReadIdle;
    KEVENT  Work, WorkerReady;
#ifndef RDCTOUCH_NT_CONTROL
    KEVENT  WorkerEnded;
#endif
    PVOID   Worker;
    LIST_ENTRY PowerQueue;
    ULONG   PowerBelow;
    KEVENT  PowerClear;
    BOOLEAN ConfigBusy, Removed, Started;
    ULONG   Submitting;
    /* the interrupt pipe reader */
    PIRP    RdIrp, CancelIrp;
    URB     RdUrb;
    UCHAR   *RdBuf;
    ULONG   ReadLen, ReportLen;
    /* hidclass's reads waiting, and reports waiting for them */
    LIST_ENTRY Reads;
    struct tw_out Q[QLEN], PendingReport, LastPointer[2];
    ULONG Releases;
    UCHAR  *NativeQ;
    /* Behind the queue in the same block: one report to build a release in, and what is
     * held of each collection. Releasing: a halted reader's releases are not all taken. */
    UCHAR *NativeScratch;
    NATIVE_HELD *Held;
    BOOLEAN Releasing;
    struct {
        ULONGLONG Frame;
        USHORT Length;
        signed char Collection;
        BOOLEAN Empty;
    } NativeEntry[QLEN];
    ULONGLONG NativeFrame[TW_MAXDIGI], DeliveredFrame[TW_MAXDIGI], DroppedFrame[TW_MAXDIGI];
    BOOLEAN Draining, ReportPending;
    ULONG   Qh, Qt;
    /* TOUCHWIN */
    struct tw_hid Hid, NativeHid;
    ULONG NativeDown, InputPenDown, DeliveredPenDown;
    struct tw_engine Eng;
    ULONG ActivityEpoch;
    ULONG NativeActivityEpoch[TW_MAXDIGI];
    ULONG NativeContact, NativePenTip, NativeFrameTip;
    int GestureOwner;                   /* digitizer index plus one */
    BOOLEAN PenOwnerInRange, PenOwnerTip, PenOwnerRepeats;
    ULONG PenOwnerFrameLen;
    struct {
        UCHAR *Data;
        ULONG Length;
    } PenPartial[TW_MAXDIGI];
    tw_u32 PenOwnerLastMs;
    struct {
        USHORT X, Y;
        BOOLEAN Valid;
    } MousePosition[TW_MAXDIGI];
    struct tw_config Cfg;
    UCHAR   LastKeys, LastKey;
    UCHAR   Maxc;
    KTIMER  Timer;
    KDPC    Dpc, ReadDpc;
    BOOLEAN TimerOn;
    KTIMER RetryTimer;
    BOOLEAN ReadScheduled, ReadTimed, ReadHalted, ReadAgain, ReadRetryOwed;
    LONGLONG ReadRetryDue;
    BOOLEAN ResetNeeded, ResetRequested, RestoreNeeded, BadNativeLogged, ReadGone;
    ULONG ReadFailures, ReadCancels;
    ULONG DiagIndex, RefusalReasons, RefusalAttempts;
    struct rdch_cap Capture;
    const UCHAR *CalibrationReadback;
    const WCHAR *CaptureRoot;
#ifndef RDCTOUCH_NT_CONTROL
    WCHAR Hosted95Root[260];
    char Hosted95Path[260];
    USHORT Hosted95PathLength;
#endif
    ULONG CaptureSlot, CaptureInputMask;
    ULONG CaptureEpochOwner, ToolEpoch, ToolUp, BrokenCaptureFrame, WaitForUp, ToolDown;
    UCHAR OrphanPackets[TW_MAXDIGI];
    ULONG FillGeneration, FitSequence, FitRevision;
    USHORT FitRotation;
    BOOLEAN FitSealVerified, CaptureNameVerified;
    char CalibrationId[RDCH_INI_ID_MAX + 1];
    UCHAR StatusKinds;
    struct tw_live LiveTouch;           /* record 0047 */
    BOOLEAN BindingRefused;
#ifndef RDCTOUCH_NT_CONTROL
    KEVENT LevelReadIdle;
#endif
    ULONG CollectionUsage;
    NTSTATUS HaltStatus, ModeFailureStatus;
    ULONG ModeWaited, ModeWaitLimit;
    BOOLEAN CaptureClearPending;
    BOOLEAN HaltPending, RegistryClear, RefusalSeeded, SettingRefused, SettingSaved;
    KEVENT RefusalGate, ReloadGate;
    struct tw_config Want;                      /* under g_ReloadGate: what a Reload has read */
    BOOLEAN WantRead, WantEnabled;
    ULONG ReloadPass;                           /* the last pass of a Reload that saw it */
    ULONG SettingsTaken, WantAfter;             /* counts TakeSettings; a newer reading stays */
    UCHAR ReportOwner[QLEN], PendingOwner, PointerOwner[2], KeysOwner;
    BOOLEAN ResettingReports;
#ifndef RDCTOUCH_NT_CONTROL
    BOOLEAN WheelOn, WheelAwake;        /* the queue counts it; its input is open */
    UCHAR WheelRest;                    /* 98 and 98 SE: reports owed that end a wheel step */
    BOOLEAN ScreenRoute;                /* 95: the pointer goes to RDCHID.VXD (record 0040) */
    ULONG ScreenId;                     /* its open source there, 0 none */
    UCHAR PositionRest;                 /* 98, 98 SE and Me: the same after an absolute report HID took */
    BOOLEAN RestPause;                  /* the next report at rest waits for a tick */
    ULONG TouchCount;                   /* absolute reports given to HID */
    PVOID ClassExt;                     /* of the FDO; a collection's extension points to it */
    struct {
        PFILE_OBJECT File;
        ULONG Count;                    /* TouchCount when its last pending read began */
        BOOLEAN Empty;                  /* and HID held nothing for it then */
    } Reader[MOUSE_READERS];            /* the handles that read the absolute collection */
    BOOLEAN ReadersFull;                /* one more came: which have taken all is not known again */
    struct tw_out LastEmitted;
    /* The place the last queued absolute report gives the pointer, until a
     * relative move or a lost report makes it unsure. */
    BOOLEAN Placed;
    tw_u16 PlacedX, PlacedY;
    tw_u8 PlacedButtons;
#endif
} DEVX;

static WCHAR g_Parameters[300], g_CalibrationService[300];
static const WCHAR *g_CalibrationRoot;
static BOOLEAN g_CalibrationParameters;
#ifndef RDCTOUCH_NT_CONTROL
#include "rdchproduct.h"
static BOOLEAN g_DeviceParameters, g_HostedNt, g_Hosted95, g_HostUnknown, g_StatusWithhold;
static UCHAR g_Windows98;           /* its own HID mouse path: 1 the first edition, 2 98 SE */
static BOOLEAN g_WindowsMe;         /* issue 0014: one mouse collection where the device needs no other */
static char g_HostedCalPath[260];
static USHORT g_HostedCalPathLength;
static BOOLEAN g_NativeWheel;       /* the host's mouse class gives programs the vertical wheel */
static PDRIVER_OBJECT g_HostedDriver;
#endif
static KSPIN_LOCK g_SlotLock;
static DEVX *g_Slots[RDCTCTL_SLOTS];
static LIST_ENTRY g_SnapshotDevices;
static LONG g_FillGeneration;
/* Record 0030 section 7.2. Taken after a device lock; no device lock is taken under it. */
static KSPIN_LOCK g_GroupLock;
static struct tg_member *g_GroupMembers;
/* Control operations serialize grants across all slots through g_ControlGate. */
static rdch_u32 g_CaptureToken;
static struct rdch_st_state g_Status;
#ifdef RDCTOUCH_NT_CONTROL
static KSPIN_LOCK g_ConsoleLock;
static ULONG g_ConsoleSession, g_ConsoleEpoch;
#endif
static PDEVICE_OBJECT g_Control;
static KEVENT g_ControlGate;
/* One Reload at a time. No calibration begins while g_Reloading is set; it is
 * set under g_ControlGate, where the leases are looked at. */
static KEVENT g_ReloadGate;
static volatile BOOLEAN g_Reloading;
static ULONG g_Devices, g_NextControlName;
static BOOLEAN g_ControlFailed, g_SlotsFull;
static const WCHAR g_ControlPrefix[] = L"\\Device\\RdcTouch";
static const WCHAR g_LinkName[] = L"\\DosDevices\\RdcTouch";
static PDRIVER_DISPATCH g_ClassDispatch[IRP_MJ_MAXIMUM_FUNCTION + 1];

/* The device that keeps the image loaded; NULL under rdc-winwdm's host on NT. See DriverEntry. */
static PDEVICE_OBJECT g_Anchor;
#ifdef RDCTOUCH_NT_CONTROL
typedef NTSTATUS (NTAPI *SET_COMPLETION_EX)(PDEVICE_OBJECT, PIRP, PIO_COMPLETION_ROUTINE,
                                             PVOID, BOOLEAN, BOOLEAN, BOOLEAN);
static SET_COMPLETION_EX g_SetCompletionEx;
static PDRIVER_OBJECT g_Driver;
static LONG g_ImageRetained;
#endif

#ifndef RDCTOUCH_NT_CONTROL
/* Under rdc-winwdm, on NT 3.1 to 4.0 or Windows 95. */
static BOOLEAN Hosted(void)
{
    return g_HostedNt || g_Hosted95;
}
#endif

#define DX(d) ((DEVX *)((HID_DEVICE_EXTENSION *)(d)->DeviceExtension)->MiniDeviceExtension)

static KSPIN_LOCK g_DiagLock;
static KEVENT g_DebugLevelGate;
static struct rdch_log_head g_Head;
static char g_Ring[RDCH_VXD_RING_SIZE];
static ULONG g_RingNext, g_RingBytes;
static ULONG g_NextDiagIndex, g_OnceCount;
static struct rdch_evidence_table g_Evidence;
static struct rdch_slots g_Refusals;
static ULONG g_RefusalOwner[RDCH_RF_SLOTS];

/* The start gate protects the passive-level parsing and registry workspace.
 * The diagnostics lock publishes a complete refusal to control readers. */
static KEVENT g_SnapshotStartGate;
static struct snap_descriptors g_StartDescriptors;
static struct rdch_hid g_StartHid;
static UCHAR g_RefusedPayload[RDCH_SN_REFUSED_MAX];
static UCHAR g_RefusedValue[RDCH_SN_REFUSED_VALUE_MAX];
static UCHAR g_LastRefused[RDCH_SN_REFUSED_MAX];
static ULONG g_LastRefusedBytes, g_CaptureEpoch;
static ULONG g_LastRefusedOwner;

/* With the diagnostics lock held after the level check. */
static void CaptureLog(const DEVX *X, const char *Text, char *Line, ULONG Size)
{
    ULONG len, first;
    if (X) tw_fmt(Line, Size, "rdctouch: device %u: %s\n", X->DiagIndex, Text);
    else tw_fmt(Line, Size, "rdctouch: %s\n", Text);
    for (len = 0; Line[len]; len++) {}
    rdch_log_capture(&g_Head, Line, len);
    first = sizeof(g_Ring) - g_RingNext;
    if (first > len) first = len;
    RtlCopyMemory(g_Ring + g_RingNext, Line, first);
    RtlCopyMemory(g_Ring, Line + first, len - first);
    g_RingNext = (g_RingNext + len) % sizeof(g_Ring);
    g_RingBytes += len;
    if (g_RingBytes > sizeof(g_Ring)) g_RingBytes = sizeof(g_Ring);
}

static void Log(ULONG Level, const DEVX *X, const char *Text)
{
    char line[192];
    KIRQL irql;
    KeAcquireSpinLock(&g_DiagLock, &irql);
    if (Level == RDCH_LEVEL_OFF || Level > g_Head.level) {
        KeReleaseSpinLock(&g_DiagLock, irql);
        return;
    }
    CaptureLog(X, Text, line, sizeof(line));
    KeReleaseSpinLock(&g_DiagLock, irql);
    DbgPrint("%s", line);
}

static void SetTouchCompletion(DEVX *X, PIRP Irp, PIO_COMPLETION_ROUTINE Routine,
                               PVOID Ctx)
{
#ifdef RDCTOUCH_NT_CONTROL
    if (g_SetCompletionEx) {
        KIRQL irql;
        BOOLEAN first;
        if (NT_SUCCESS(g_SetCompletionEx(X->Fdo, Irp, Routine, Ctx, TRUE, TRUE, TRUE)))
            return;
        /* Publish the flag after taking the reference, before any CPU
         * can use the plain completion.
         */
        KeAcquireSpinLock(&g_DiagLock, &irql);
        first = !g_ImageRetained;
        if (first) {
            ObReferenceObject(g_Driver);
            InterlockedIncrement(&g_ImageRetained);
        }
        KeReleaseSpinLock(&g_DiagLock, irql);
        if (first) Log(RDCH_LEVEL_NORMAL, NULL, "completion registration refused; driver image retained");
    }
#else
    (void)X;
#endif
    IoSetCompletionRoutine(Irp, Routine, Ctx, TRUE, TRUE, TRUE);
}

static void CopyRing(char *To, rdch_u32 Bytes, rdch_u32 *Written)
{
    ULONG first, oldest = (g_RingNext + sizeof(g_Ring) - g_RingBytes) % sizeof(g_Ring);
    first = sizeof(g_Ring) - oldest;
    if (first > Bytes) first = Bytes;
    RtlCopyMemory(To, g_Ring + oldest, first);
    RtlCopyMemory(To + first, g_Ring, Bytes - first);
    *Written = Bytes;
}

static BOOLEAN DiagnosticsEnabled(void)
{
    KIRQL irql;
    BOOLEAN enabled;
    KeAcquireSpinLock(&g_DiagLock, &irql);
    enabled = g_Head.level == RDCH_LEVEL_DIAG;
    KeReleaseSpinLock(&g_DiagLock, irql);
    return enabled;
}

static void EngLog(void *Ctx, const char *Text)
{
    char line[96];
    unsigned i;
    if (!DiagnosticsEnabled()) return;
    /* The core's multi-finger log suffix contains an action code. Its
     * zoom line can name a modifier. Keep only the gesture description. */
    for (i = 0; i < sizeof(line) - 1 && Text[i] &&
         !(Text[i] == '(' && Text[i + 1] == 'C') &&
         !(Text[i] == ',' && Text[i + 1] == ' '); i++)
        line[i] = Text[i];
    while (i && line[i - 1] == ' ') i--;
    line[i] = 0;
    Log(RDCH_LEVEL_DIAG, Ctx, line);
}

/* Uptime in 100 ns units, advancing with the system clock. */
static LONGLONG Uptime(void)
{
    LARGE_INTEGER t;
    KeQueryTickCount(&t);
    return t.QuadPart * KeQueryTimeIncrement();
}

static tw_u32 NowMs(void)
{
    return (tw_u32)(Uptime() / 10000);
}

/* With the diagnostics lock held. The allowance lasts until start or removal. */
static void ClearRefusalLog(DEVX *X)
{
    ULONG i;
    for (i = 0; i < 32; i++) if (X->RefusalReasons & (1UL << i)) g_OnceCount--;
    X->RefusalReasons = 0;
}

/* With the diagnostics lock held. The driver key outlives the live slot. */
static void ClearLiveRefusal(DEVX *X)
{
    ULONG i;
    for (i = 0; i < RDCH_RF_SLOTS; i++) {
        if (g_RefusalOwner[i] == X->DiagIndex + 1) {
            g_RefusalOwner[i] = 0;
            g_Refusals.present &= ~(1U << i);
            break;
        }
    }
}

static void LogRefusal(DEVX *X, ULONG ReasonBit, NTSTATUS Status, const char *Text)
{
    KIRQL irql;
    char line[192], text[96];
    BOOLEAN log;
    tw_fmt(text, sizeof(text), "%s (%x)", Text, (ULONG)Status);
    KeAcquireSpinLock(&g_DiagLock, &irql);
    log = g_Head.level >= RDCH_LEVEL_NORMAL &&
        !(X->RefusalReasons & ReasonBit) && g_OnceCount < RDCH_ONCE_MAX;
    if (log) {
        X->RefusalReasons |= ReasonBit;
        g_OnceCount++;
        CaptureLog(X, text, line, sizeof(line));
    }
    KeReleaseSpinLock(&g_DiagLock, irql);
    if (log) DbgPrint("%s", line);
}

static NTSTATUS OpenDriverKey(DEVX *X, ACCESS_MASK Access, PHANDLE Key)
{
    return IoOpenDeviceRegistryKey(X->Pdo, PLUGPLAY_REGKEY_DRIVER, Access, Key);
}

/* With RefusalGate held so the registry decision and live record stay in order. */
static void WriteRefusal(DEVX *X, ULONG Step, ULONG Reason, NTSTATUS Status,
                         ULONG Detail, ULONG Detail2, ULONG Flags, ULONG ReasonBit,
                         ULONG Waited, ULONG WaitLimit, const char *Text, BOOLEAN KnownOnly,
                         BOOLEAN SameAttempt, ULONG UptimeMs)
{
    struct rdch_refusal record, old;
    union {
        ULONG query[(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + RDCH_RF_LIMIT +
                     sizeof(ULONG) - 1) / sizeof(ULONG)];
        UCHAR bytes[RDCH_RF_SIZE];
    } buffer;
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buffer.query;
    UNICODE_STRING name;
    HANDLE key;
    ULONG got, i, slot, spare;
    BOOLEAN write = Step != RDCH_STEP_CLEARED, known = FALSE;
    BOOLEAN setting = Reason == RDCH_REASON_SETTING;
    KIRQL irql;
    NTSTATUS st;

    if (KnownOnly && X->RegistryClear) return;
    /* The setting remains the refusal while it is active. */
    if (!X->Enabled) {
        if (Step == RDCH_STEP_CLEARED || Reason == RDCH_REASON_DEVICE_MODE) return;
        if (Reason == RDCH_REASON_OTHER && Detail == TOUCH_DETAIL_READER_HALTED) {
            LogRefusal(X, ReasonBit, Status, Text);
            return;
        }
    }
    if (setting && X->SettingSaved) return;
    if (setting && X->SettingRefused) SameAttempt = TRUE;
    KeAcquireSpinLock(&X->Lock, &irql);
    X->SettingRefused = setting;
    KeReleaseSpinLock(&X->Lock, irql);
    X->SettingSaved = FALSE;
    X->RegistryClear = FALSE;
    RtlZeroMemory(&record, sizeof(record));
    record.id.driver = RDCH_DRV_TOUCH;
    record.id.function = RDCH_FN_USB_TOUCH;
    record.id.pci_loc = record.id.bus_addr = record.irq_line = record.acpi_sta = RDCH_UNKNOWN;
    record.driver_ver = TOUCH_DRIVER_VERSION;
    record.uptime_ms = UptimeMs;
    record.step = Step;
    record.reason = Reason;
    record.status = Status;
    record.detail = Detail;
    record.detail2 = Detail2;
    record.flags = Flags;
    record.waited_ms = Waited;
    record.wait_limit_ms = WaitLimit;
    record.hid_ids = X->Dd.idVendor | ((ULONG)X->Dd.idProduct << 16);
    record.hid_version = X->HidVersion;
    if (Reason == RDCH_REASON_DEVICE_MODE ||
        (Reason == RDCH_REASON_OTHER && Detail == TOUCH_DETAIL_READER_HALTED)) {
        record.value_count = 1;
        record.values[0].code = RDCH_VALUE_PROTOCOL;
        record.values[0].value = RDCH_PROTOCOL_USB_TOUCH;
    } else if (Reason == RDCH_REASON_SETTING) {
        record.value_count = 1;
        record.values[0].code = Detail;
        record.values[0].value = Detail2;
    }
    if (Text) {
        for (i = 0; i < sizeof(record.text) - 1 && Text[i]; i++) record.text[i] = Text[i];
    }
    RtlInitUnicodeString(&name, L"RdcHidRefusal");
    st = OpenDriverKey(X, KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
    if (NT_SUCCESS(st)) {
        if (!X->RefusalSeeded || !write) {
            st = ZwQueryValueKey(key, &name, KeyValuePartialInformation,
                                 buffer.query, sizeof(buffer.query), &got);
            /* An oversized value cannot contain a supported refusal. */
            known = NT_SUCCESS(st) || st == STATUS_OBJECT_NAME_NOT_FOUND ||
                    st == STATUS_BUFFER_OVERFLOW || st == STATUS_BUFFER_TOO_SMALL;
            if (NT_SUCCESS(st) && value->Type == REG_BINARY &&
                rdch_refusal_read(&old, value->Data, value->DataLength) == RDCH_READ_OK &&
                old.step != RDCH_STEP_CLEARED && old.id.driver == RDCH_DRV_TOUCH &&
                old.id.function == RDCH_FN_USB_TOUCH) {
                if (!X->RefusalSeeded && Step != RDCH_STEP_CLEARED) {
                    ULONG room = MAXULONG - X->RefusalAttempts;
                    X->RefusalAttempts += old.attempt < room ? old.attempt : room;
                }
                if (Step == RDCH_STEP_CLEARED) write = TRUE;
            }
            if (known) X->RefusalSeeded = TRUE;
        }
    } else key = NULL;
    /* Keep live attempts while the saved count is unknown or a write fails. */
    if (Step != RDCH_STEP_CLEARED) {
        if (!SameAttempt && X->RefusalAttempts != MAXULONG) X->RefusalAttempts++;
        record.attempt = X->RefusalAttempts;
    }
    if (key) {
        if (write && X->RefusalSeeded) {
            rdch_refusal_write(buffer.bytes, &record);
            st = ZwSetValueKey(key, &name, 0, REG_BINARY, buffer.bytes, sizeof(buffer.bytes));
            if (setting) X->SettingSaved = NT_SUCCESS(st);
        }
        if (Step == RDCH_STEP_CLEARED)
            X->RegistryClear = write ? NT_SUCCESS(st) : known;
        ZwClose(key);
    }
    if (Step == RDCH_STEP_CLEARED) {
        X->RefusalAttempts = 0;
        X->RefusalSeeded = TRUE;
    }

    KeAcquireSpinLock(&g_DiagLock, &irql);
    if (Step == RDCH_STEP_CLEARED) {
        ClearLiveRefusal(X);
    } else {
        spare = RDCH_RF_SLOTS;
        for (slot = 0; slot < RDCH_RF_SLOTS; slot++) {
            if (g_RefusalOwner[slot] == X->DiagIndex + 1) break;
            if (!g_RefusalOwner[slot] && spare == RDCH_RF_SLOTS) spare = slot;
        }
        if (slot == RDCH_RF_SLOTS) {
            slot = spare;
            if (slot == RDCH_RF_SLOTS) {
                slot = 0;
                for (i = 1; i < RDCH_RF_SLOTS; i++) {
                    if ((LONG)(rdch_get32(g_Refusals.record[i] + RDCH_RF_UPTIME_MS) -
                               rdch_get32(g_Refusals.record[slot] + RDCH_RF_UPTIME_MS)) < 0)
                        slot = i;
                }
            }
        }
        g_RefusalOwner[slot] = X->DiagIndex + 1;
        g_Refusals.present |= 1U << slot;
        rdch_refusal_write(g_Refusals.record[slot], &record);
    }
    KeReleaseSpinLock(&g_DiagLock, irql);
    if (Step != RDCH_STEP_CLEARED) LogRefusal(X, ReasonBit, Status, Text);
}

static void Refusal(DEVX *X, ULONG Step, ULONG Reason, NTSTATUS Status,
                    ULONG Detail, ULONG Detail2, ULONG Flags, ULONG ReasonBit,
                    ULONG Waited, ULONG WaitLimit, const char *Text, BOOLEAN KnownOnly)
{
    KeWaitForSingleObject(&X->RefusalGate, Executive, KernelMode, FALSE, NULL);
    WriteRefusal(X, Step, Reason, Status, Detail, Detail2, Flags, ReasonBit,
                 Waited, WaitLimit, Text, KnownOnly, FALSE, NowMs());
    KeSetEvent(&X->RefusalGate, 0, FALSE);
}

static void WriteModeRefusal(DEVX *X, BOOLEAN SameAttempt)
{
    WriteRefusal(X, RDCH_STEP_PROTOCOL, RDCH_REASON_DEVICE_MODE, X->ModeFailureStatus,
                 X->Hid.mode_id, 0, RDCH_RF_F_FALLBACK, 1UL << 0,
                 X->ModeWaited, X->ModeWaitLimit, "device mode not set", FALSE, SameAttempt, NowMs());
}

static void UpdateSettingRefusal(DEVX *X)
{
    if (!X->Enabled)
        WriteRefusal(X, RDCH_STEP_SETTING, RDCH_REASON_SETTING, STATUS_SUCCESS,
                     RDCH_VALUE_TOUCH_ENABLE, 0, 0, 1UL << 6, 0, 0,
                     "switched off by a setting", FALSE, FALSE, NowMs());
    else if (X->SettingRefused) {
        if (!X->ModeSet && X->Hid.mode.off >= 0) WriteModeRefusal(X, TRUE);
        else WriteRefusal(X, RDCH_STEP_CLEARED, 0, STATUS_SUCCESS,
                          0, 0, 0, 0, 0, 0, NULL, TRUE, FALSE, NowMs());
    }
}

static void ClearRefusal(DEVX *X, BOOLEAN KnownOnly)
{
    Refusal(X, RDCH_STEP_CLEARED, 0, STATUS_SUCCESS, 0, 0, 0, 0, 0, 0, NULL, KnownOnly);
}

static void Evidence(DEVX *X, ULONG State, ULONG Reason)
{
    struct rdch_evidence e;
    const struct tw_digi *range = NULL;
    KIRQL irql;
    ULONG i;
    unsigned buttons = 0;
    char line[100];

    RtlZeroMemory(&e, sizeof(e));
    e.index = X->DiagIndex;
    e.function = RDCH_FN_USB_TOUCH;
    e.protocol = RDCH_PROTOCOL_USB_TOUCH;
    e.state = State;
    e.reason = Reason;
    e.route = RDCH_ROUTE_USB;
    e.pci_loc = e.bus_addr = e.irq_line = e.acpi_sta = RDCH_UNKNOWN;
    e.fw1 = e.fw2 = e.fw3 = RDCH_UNKNOWN;
    if (X->Dd.bLength == sizeof(X->Dd) && X->Dd.bDescriptorType == USB_DEVICE_DESCRIPTOR_TYPE) {
        e.fw1 = X->Dd.idVendor | ((ULONG)X->Dd.idProduct << 16);
        e.fw2 = X->Dd.bcdDevice;
    }
    if (X->RdLen) e.fw3 = X->RdLen;
    for (i = 0; i < (ULONG)X->Hid.ndigi; i++) {
        const struct tw_digi *d = &X->Hid.d[i];
        unsigned j;
        if (d->app == TW_APP_PEN) e.caps |= RDCH_CAP_PEN;
        if (d->app != TW_APP_MOUSE && d->nslots) {
            if (!range || (range->app == TW_APP_PEN && d->app != TW_APP_PEN)) range = d;
            if (e.contacts < d->nslots) e.contacts = d->nslots;
            if (d->count.off >= 0 && X->Maxc > d->nslots) e.caps |= RDCH_CAP_HYBRID;
        }
        for (j = 0; j < RTL_NUMBER_OF(d->btn); j++)
            if (d->btn[j].off >= 0) buttons |= 1U << j;
    }
    for (; buttons; buttons >>= 1) e.buttons += buttons & 1;
    if (e.contacts < X->Maxc) e.contacts = X->Maxc;
    if (e.contacts > 1) e.caps |= RDCH_CAP_MULTITOUCH;
    if (range) {
        e.x_min = range->s[0].x.lmin;
        e.x_max = range->s[0].x.lmax;
        e.y_min = range->s[0].y.lmin;
        e.y_max = range->s[0].y.lmax;
    }
    if (e.fw1 != RDCH_UNKNOWN)
        tw_fmt(e.model, sizeof(e.model), "USB touch screen %4x:%4x",
               (ULONG)X->Dd.idVendor, (ULONG)X->Dd.idProduct);
    else
        tw_fmt(e.model, sizeof(e.model), "USB touch device");
    KeAcquireSpinLock(&g_DiagLock, &irql);
    /* Preserve detection order even when starts complete out of order. */
    for (i = 0; i < g_Evidence.count; i++) {
        if (rdch_get32(g_Evidence.entry[i] + RDCH_EV_INDEX) >= e.index) break;
    }
    if (i < g_Evidence.count && rdch_get32(g_Evidence.entry[i] + RDCH_EV_INDEX) == e.index) {
        rdch_evidence_write(g_Evidence.entry[i], &e);
    } else if (g_Evidence.count < RDCH_EV_MAX) {
        unsigned j;
        for (j = g_Evidence.count++; j > i; j--)
            RtlCopyMemory(g_Evidence.entry[j], g_Evidence.entry[j - 1], RDCH_EV_SIZE);
        rdch_evidence_write(g_Evidence.entry[i], &e);
    }
    KeReleaseSpinLock(&g_DiagLock, irql);
    tw_fmt(line, sizeof(line), "%s, state %u, reason %u, contacts %u",
           e.model, State, Reason, (ULONG)e.contacts);
    Log(RDCH_LEVEL_DIAG, X, line);
}

/* The caller serializes this with changes to Enabled and ModeSet. */
static void EvidenceRunning(DEVX *X)
{
    if (!X->Enabled) Evidence(X, RDCH_STATE_DECLINED, RDCH_REASON_SETTING);
    else if (!X->ModeSet && X->Hid.mode.off >= 0)
        Evidence(X, RDCH_STATE_FALLBACK, RDCH_REASON_DEVICE_MODE);
    else Evidence(X, RDCH_STATE_SERVED, 0);
}

static void EvidenceStopped(DEVX *X, BOOLEAN Disconnected)
{
    KIRQL irql;
    unsigned i;
    KeAcquireSpinLock(&g_DiagLock, &irql);
    for (i = 0; i < g_Evidence.count; i++) {
        UCHAR *entry = g_Evidence.entry[i];
        if (rdch_get32(entry + RDCH_EV_INDEX) == X->DiagIndex &&
            (Disconnected || rdch_get32(entry + RDCH_EV_STATE) <= RDCH_STATE_FALLBACK ||
             rdch_get32(entry + RDCH_EV_REASON) == RDCH_REASON_SETTING)) {
            rdch_put32(entry + RDCH_EV_STATE, RDCH_STATE_STOPPED);
            if (Disconnected) rdch_put32(entry + RDCH_EV_REASON, 0);
            break;
        }
    }
    KeReleaseSpinLock(&g_DiagLock, irql);
}

static void RemoveDiagnostics(DEVX *X)
{
    KIRQL irql;
    unsigned i;
    KeAcquireSpinLock(&g_DiagLock, &irql);
    ClearLiveRefusal(X);
    ClearRefusalLog(X);
    for (i = 0; i < g_Evidence.count; i++) {
        if (rdch_get32(g_Evidence.entry[i] + RDCH_EV_INDEX) == X->DiagIndex) {
            --g_Evidence.count;
            for (; i < g_Evidence.count; i++)
                RtlCopyMemory(g_Evidence.entry[i], g_Evidence.entry[i + 1], RDCH_EV_SIZE);
            break;
        }
    }
    KeReleaseSpinLock(&g_DiagLock, irql);
}

/* ---------------------------------------------------------------- settings (PASSIVE_LEVEL) */
static ULONG ReadDword(HANDLE Key, PCWSTR Name, ULONG Def, NTSTATUS *Status)
{
    UNICODE_STRING ns;
    ULONG got, v = Def;
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG) - 1) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION pi = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    NTSTATUS st;
    RtlInitUnicodeString(&ns, Name);
    st = ZwQueryValueKey(Key, &ns, KeyValuePartialInformation, pi, sizeof(buf), &got);
    if (Status && NT_SUCCESS(*Status) && !NT_SUCCESS(st) && st != STATUS_OBJECT_NAME_NOT_FOUND)
        *Status = st;
    /* The 9x INF processor writes these values as REG_BINARY. */
    if (NT_SUCCESS(st) && (pi->Type == REG_DWORD || pi->Type == REG_BINARY) && pi->DataLength == sizeof(v))
        RtlCopyMemory(&v, pi->Data, sizeof(v));
    return v;
}

static ULONG RegDword(HANDLE Key, PCWSTR Name, ULONG Def, NTSTATUS *Status)
{
    ULONG v = ReadDword(Key, Name, Def, Status);
    return v <= 0x7FFFFFFFUL ? v : Def;
}

#ifndef RDCTOUCH_NT_CONTROL
/* 1 for the hosted 95 loader, 0 for NTKERN and -1 for an unknown loader. */
static int Hosted95(PUNICODE_STRING Path)
{
    static const WCHAR loaders[][8] = {L"*ntkern", L"*wdmkit"};
    OBJECT_ATTRIBUTES oa;
    UNICODE_STRING name;
    HANDLE key;
    ULONG got, i, host, length;
    ULONG buffer[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(loaders[0]) +
                  sizeof(ULONG)) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buffer;
    WCHAR *data = (WCHAR *)value->Data;
    NTSTATUS st;
    InitializeObjectAttributes(&oa, Path, OBJ_CASE_INSENSITIVE | TOUCH_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&key, KEY_QUERY_VALUE, &oa))) return -1;
    RtlInitUnicodeString(&name, L"DevLoader");
    st = ZwQueryValueKey(key, &name, KeyValuePartialInformation, buffer, sizeof(buffer), &got);
    ZwClose(key);
    if (!NT_SUCCESS(st) || got < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||
        got > sizeof(buffer) || value->Type != REG_SZ)
        return -1;
    length = value->DataLength;
    if (length > got - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data))
        return -1;
    if (length != sizeof(loaders[0]) && length != sizeof(loaders[0]) - sizeof(WCHAR))
        return -1;
    if (length == sizeof(loaders[0]) && data[RTL_NUMBER_OF(loaders[0]) - 1])
        return -1;
    for (host = 0; host < RTL_NUMBER_OF(loaders); ++host) {
        for (i = 0; i < RTL_NUMBER_OF(loaders[0]) - 1; ++i) {
            WCHAR c = data[i];
            if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
            if (c != loaders[host][i]) break;
        }
        if (i == RTL_NUMBER_OF(loaders[0]) - 1) return host;
    }
    return -1;
}

/* Windows writes its version number at installation: 4.10.1998 is 98 first
 * edition, 4.10.2222 98 SE. IoIsWdmVersionAvailable has the same answer on both.
 * 0 is any other Windows.
 */
static UCHAR Windows98(void)
{
    static const WCHAR first[] = L"4.10.1998", either[] = L"4.10.", me[] = L"4.90.";
    OBJECT_ATTRIBUTES oa;
    UNICODE_STRING name;
    HANDLE key;
    ULONG got, buffer[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 32 * sizeof(WCHAR)) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buffer;
    NTSTATUS st;
    ULONG i;
    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\Software\\Microsoft\\Windows\\CurrentVersion");
    InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | TOUCH_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&key, KEY_QUERY_VALUE, &oa))) return 0;
    RtlInitUnicodeString(&name, L"VersionNumber");
    st = ZwQueryValueKey(key, &name, KeyValuePartialInformation, buffer, sizeof(buffer), &got);
    ZwClose(key);
    if (!NT_SUCCESS(st) || value->Type != REG_SZ || value->DataLength < sizeof(first) - sizeof(WCHAR))
        return 0;
    for (i = 0; me[i]; i++)
        if (((const WCHAR *)value->Data)[i] != me[i]) break;
    g_WindowsMe = !me[i];
    for (i = 0; first[i]; i++)
        if (((const WCHAR *)value->Data)[i] != first[i]) break;
    return !first[i] ? 1 : i >= RTL_NUMBER_OF(either) - 1 ? 2 : 0;
}
#endif

static NTSTATUS OpenParameters(DEVX *X, PHANDLE Key)
{
    OBJECT_ATTRIBUTES oa;
    UNICODE_STRING name;
    HANDLE driverKey = NULL;
    NTSTATUS st;
#ifndef RDCTOUCH_NT_CONTROL
    if (g_Hosted95) {
        if (!X) return STATUS_OBJECT_NAME_NOT_FOUND;
        KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
        st = STATUS_OBJECT_NAME_NOT_FOUND;
        if (X->Hosted95PathLength) {
            RtlInitUnicodeString(&name, X->Hosted95Root);
            InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | TOUCH_KERNEL_HANDLE,
                                       NULL, NULL);
            st = ZwOpenKey(&driverKey, KEY_QUERY_VALUE, &oa);
        }
        KeSetEvent(&g_ControlGate, 0, FALSE);
        if (!NT_SUCCESS(st)) return st;
    } else if (g_DeviceParameters) {
        if (!X) return STATUS_OBJECT_NAME_NOT_FOUND;
        st = OpenDriverKey(X, KEY_QUERY_VALUE, &driverKey);
        if (!NT_SUCCESS(st)) return st;
    }
#else
    (void)X;
#endif
    RtlInitUnicodeString(&name, driverKey ? L"Parameters" : g_Parameters);
    InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | TOUCH_KERNEL_HANDLE, driverKey, NULL);
    st = ZwOpenKey(Key, KEY_QUERY_VALUE, &oa);
    if (driverKey) ZwClose(driverKey);
    return st;
}

static ULONG ReadDebugLevel(DEVX *X)
{
    HANDLE key;
    ULONG level = RDCH_UNKNOWN;
    if (NT_SUCCESS(OpenParameters(X, &key))) {
        level = ReadDword(key, L"DebugLevel", RDCH_UNKNOWN, NULL);
        ZwClose(key);
    }
    return level;
}

static void LoadDebugLevel(void)
{
    ULONG level = ReadDebugLevel(NULL);
    rdch_log_init(&g_Head, RDCH_LEVEL_NORMAL);
    g_Head.level_read = level;
    rdch_log_set_level(&g_Head, level);
}

#ifndef RDCTOUCH_NT_CONTROL
static void LoadStartLevel(DEVX *X)
{
    ULONG level;
    KIRQL irql;
    if (!g_DeviceParameters && !g_Hosted95) return;
    KeWaitForSingleObject(&g_DebugLevelGate, Executive, KernelMode, FALSE, NULL);
    level = ReadDebugLevel(X);
    KeAcquireSpinLock(&g_DiagLock, &irql);
    g_Head.level_read = level;
    if (level > RDCH_LEVEL_MAX) level = RDCH_LEVEL_NORMAL;
    if (g_Head.level != level) g_CaptureEpoch++;
    rdch_log_set_level(&g_Head, level);
    KeReleaseSpinLock(&g_DiagLock, irql);
    KeSetEvent(&g_DebugLevelGate, 0, FALSE);
}
#endif

static const struct {
    const char *Registry;
    const char *Core;
} g_Settings[] = {
    /* Keep HoldTime first for the host zero-value override below. */
    {"TouchHoldTime", "HoldTime"},
    {"TouchTwoFingerTapTime", "TwoFingerTapTime"},
    {"TouchDoubleTapTime", "DoubleTapTime"},
    {"TouchTapSlop", "TapSlop"},
    {"TouchDoubleTapSlop", "DoubleTapSlop"},
    {"TouchScrollStep", "ScrollStep"},
    {"TouchZoomStep", "ZoomStep"},
    {"TouchRotation", "Rotation"},
    {"TouchSwapXY", "SwapXY"},
    {"TouchInvertX", "InvertX"},
    {"TouchInvertY", "InvertY"},
    {"TouchXMin", "XMin"},
    {"TouchXMax", "XMax"},
    {"TouchYMin", "YMin"},
    {"TouchYMax", "YMax"},
    {"TouchHold", "RightClickHold"},
    {"TouchTwoFingerTap", "TwoFingerTap"},
    {"TouchTwoFingerScroll", "TwoFingerScroll"},
    {"TouchPinchZoom", "PinchZoom"},
    {"TouchNaturalScroll", "NaturalScroll"},
    {"TouchHorizontalScroll", "HorizontalScroll"},
    {"TouchDoubleTapSnap", "DoubleTapSnap"},
    {"TouchPenHold", "PenHold"},
    {"TouchMultiFinger", "MultiFinger"},
    {"TouchThreeFingerTap", "ThreeFingerTap"},
    {"TouchThreeFingerLeft", "ThreeFingerLeft"},
    {"TouchThreeFingerRight", "ThreeFingerRight"},
    {"TouchThreeFingerUp", "ThreeFingerUp"},
    {"TouchThreeFingerDown", "ThreeFingerDown"},
    {"TouchFourFingerTap", "FourFingerTap"},
    {"TouchFourFingerLeft", "FourFingerLeft"},
    {"TouchFourFingerRight", "FourFingerRight"},
    {"TouchFourFingerUp", "FourFingerUp"},
    {"TouchFourFingerDown", "FourFingerDown"},
    {"TouchFeedback", "Feedback"},
    {"TouchZoomCtrlHold", "ZoomCtrlHold"},
};

static NTSTATUS LoadConfig(DEVX *X, struct tw_config *c, BOOLEAN *enabled)
{
    HANDLE h;
    ULONG i, v;
    int k;
    WCHAR name[40];
    BOOLEAN holdOff = FALSE;
    NTSTATUS st;
    tw_config_default(c);
    *enabled = TRUE;
    st = OpenParameters(X, &h);
    if (st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(st)) return st;
    /* Zero disables hold even when TouchHold is set. The core clamps HoldTime. */
    for (i = 0; i < RTL_NUMBER_OF(g_Settings); i++) {
        for (k = 0; g_Settings[i].Registry[k]; k++) name[k] = (WCHAR)g_Settings[i].Registry[k];
        name[k] = 0;
        v = RegDword(h, name, (ULONG)-1, &st);
        if (v != (ULONG)-1) {
            if (v == 0 && i == 0) holdOff = TRUE;
            else tw_config_set(c, g_Settings[i].Core, (tw_s32)v);
        }
    }
    if (holdOff) c->flags &= ~TWF_HOLD;
    v = RegDword(h, L"TouchNative", 0, &st);
    if (v > 2) v = 0;
    if (v == 1 || (v == 0 && RegDword(h, L"TouchNativeAuto", 0, &st) == 1))
        c->flags |= TWF_NATIVE;
    v = RegDword(h, L"TouchEnable", 1, &st);
    if (v > 1) v = 1;
    *enabled = v == 1;
    ZwClose(h);
    return st;
}

/* ---------------------------------------------------------------- URBs */
/* SubmitSync and ForwardWait wait for the event, which precedes callback return. */
static NTSTATUS NTAPI SyncDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Ctx)
{
    (void)D; (void)Irp;
    KeSetEvent((PKEVENT)Ctx, 0, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static BOOLEAN RecoveryOpen(DEVX *X)
{
    KIRQL irql;
    BOOLEAN open;
    KeAcquireSpinLock(&X->Lock, &irql);
    open = !X->Stopping && !X->ReadGone;
    KeReleaseSpinLock(&X->Lock, irql);
    return open;
}

static BOOLEAN UrbCancelled(USBD_STATUS Status)
{
    /* The Windows 98 and 2000 DDK values pass USBD_SUCCESS. */
    return Status == 0x00010000L || Status == 0x00020000L || Status == 0xC0010000L;
}

static BOOLEAN UrbSucceeded(USBD_STATUS Status)
{
    return USBD_SUCCESS(Status) && !UrbCancelled(Status);
}

static BOOLEAN DeviceGone(NTSTATUS Status, USBD_STATUS Usb)
{
    return Status == STATUS_DEVICE_NOT_CONNECTED || Status == STATUS_NO_SUCH_DEVICE ||
           Status == STATUS_DELETE_PENDING || Usb == USBD_STATUS_DEVICE_GONE;
}

static BOOLEAN ReaderDisconnected(DEVX *X, LIST_ENTRY *Reads);
static void LogReaderDisconnect(DEVX *X, ULONG Status);
static void CompleteDisconnectedReads(DEVX *X, LIST_ENTRY *Reads);

typedef struct {
    KEVENT Done;
    NTSTATUS Status;
    ULONGLONG CompletedAt;
} USB_SYNC;

static NTSTATUS NTAPI SubmitDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Context)
{
    USB_SYNC *sync = Context;
    (void)D;
    sync->CompletedAt = KeQueryInterruptTime();
    sync->Status = Irp->IoStatus.Status;
    KeSetEvent(&sync->Done, 0, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* At PASSIVE_LEVEL without Lock, under the submission, worker or PnP lifetime. */
static NTSTATUS SubmitSync(DEVX *X, PURB U, ULONG Ms, BOOLEAN Recovery)
{
    KEVENT ev;
    PIRP irp;
    PURB urb;
    USHORT bytes = U->UrbHeader.Length;
    PIO_STACK_LOCATION sp;
    NTSTATUS st;
    LARGE_INTEGER t;
    irp = IoAllocateIrp(X->Lower->StackSize, FALSE);
    if (!irp) return STATUS_INSUFFICIENT_RESOURCES;
    urb = ExAllocatePool(NonPagedPool, bytes);
    if (!urb) {
        IoFreeIrp(irp);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(urb, U, bytes);
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    sp->Parameters.Others.Argument1 = urb;
    if (Recovery && !RecoveryOpen(X)) {
        ExFreePool(urb);
        IoFreeIrp(irp);
        return STATUS_DEVICE_NOT_READY;
    }
    SetTouchCompletion(X, irp, SyncDone, &ev);
    IoCallDriver(X->Lower, irp);
    t.QuadPart = -(LONGLONG)Ms * 10000;
    if (KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, &t) == STATUS_TIMEOUT) {
        IoCancelIrp(irp);
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
    }
    st = irp->IoStatus.Status;
    RtlCopyMemory(U, urb, bytes);
    ExFreePool(urb);
    IoFreeIrp(irp);
    if (DeviceGone(st, U->UrbHeader.Status)) {
        LIST_ENTRY reads;
        BOOLEAN disconnected;
        KIRQL irql;
        InitializeListHead(&reads);
        KeAcquireSpinLock(&X->Lock, &irql);
        disconnected = X->Started && ReaderDisconnected(X, &reads);
        KeReleaseSpinLock(&X->Lock, irql);
        if (disconnected)
            LogReaderDisconnect(X, DeviceGone(st, USBD_STATUS_SUCCESS) ? (ULONG)st : U->UrbHeader.Status);
        CompleteDisconnectedReads(X, &reads);
        return STATUS_DEVICE_NOT_CONNECTED;
    }
    if (NT_SUCCESS(st) && !UrbSucceeded(U->UrbHeader.Status)) return STATUS_DEVICE_DATA_ERROR;
    return st;
}

/* At PASSIVE_LEVEL without Lock, under the submission, worker or PnP lifetime. */
static NTSTATUS SubmitBindingString(DEVX *X, PURB U, ULONGLONG Deadline)
{
    USB_SYNC sync;
    ULONGLONG now;
    PIRP irp;
    PURB urb;
    USHORT bytes = U->UrbHeader.Length;
    PIO_STACK_LOCATION sp;
    NTSTATUS st;
    LARGE_INTEGER t;
    if (KeQueryInterruptTime() >= Deadline) return STATUS_IO_TIMEOUT;
    irp = IoAllocateIrp(X->Lower->StackSize, FALSE);
    if (!irp) return STATUS_INSUFFICIENT_RESOURCES;
    urb = ExAllocatePool(NonPagedPool, bytes);
    if (!urb) {
        IoFreeIrp(irp);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (KeQueryInterruptTime() >= Deadline) {
        ExFreePool(urb);
        IoFreeIrp(irp);
        return STATUS_IO_TIMEOUT;
    }
    RtlCopyMemory(urb, U, bytes);
    KeInitializeEvent(&sync.Done, NotificationEvent, FALSE);
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    sp->Parameters.Others.Argument1 = urb;
    SetTouchCompletion(X, irp, SubmitDone, &sync);
    IoCallDriver(X->Lower, irp);
    now = KeQueryInterruptTime();
    t.QuadPart = now < Deadline ? -(LONGLONG)(Deadline - now) : 0;
    st = KeWaitForSingleObject(&sync.Done, Executive, KernelMode, FALSE, &t);
    if (st == STATUS_TIMEOUT) {
        IoCancelIrp(irp);
        KeWaitForSingleObject(&sync.Done, Executive, KernelMode, FALSE, NULL);
        st = STATUS_IO_TIMEOUT;
    } else {
        st = sync.CompletedAt < Deadline ? sync.Status : STATUS_IO_TIMEOUT;
    }
    RtlCopyMemory(U, urb, bytes);
    ExFreePool(urb);
    IoFreeIrp(irp);
    return st;
}

/* At PASSIVE_LEVEL, class requests can wait for the lower USB stack. */
static int ClassReqFor(DEVX *X, BOOLEAN In, UCHAR Req, USHORT Value, void *Data, ULONG Len,
                    NTSTATUS *Status, BOOLEAN Recovery)
{
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST u;
    UCHAR *buf = ExAllocatePool(NonPagedPool, Len ? Len : 1);
    NTSTATUS st;
    if (!buf) {
        if (Status) *Status = STATUS_INSUFFICIENT_RESOURCES;
        return -1;
    }
    if (!In && Len) RtlCopyMemory(buf, Data, Len);
    RtlZeroMemory(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = URB_FUNCTION_CLASS_INTERFACE;
    u.TransferFlags = (In ? USBD_TRANSFER_DIRECTION_IN : USBD_TRANSFER_DIRECTION_OUT) | USBD_SHORT_TRANSFER_OK;
    u.TransferBuffer = buf;
    u.TransferBufferLength = Len;
    u.Request = Req;
    u.Value = Value;
    u.Index = X->Iface;
    st = SubmitSync(X, (PURB)&u, 2000, Recovery);
    if (NT_SUCCESS(st) && u.TransferBufferLength > Len) st = STATUS_DEVICE_DATA_ERROR;
    if (NT_SUCCESS(st) && In && u.TransferBufferLength)
        RtlCopyMemory(Data, buf, u.TransferBufferLength);
    ExFreePool(buf);
    if (Status) *Status = st;
    return NT_SUCCESS(st) ? (int)u.TransferBufferLength : -1;
}

static int ClassReq(DEVX *X, BOOLEAN In, UCHAR Req, USHORT Value, void *Data, ULONG Len,
                    NTSTATUS *Status)
{
    return ClassReqFor(X, In, Req, Value, Data, Len, Status, FALSE);
}

/* ---------------------------------------------------------------- reports to hidclass */
static VOID NTAPI ReadCancel(PDEVICE_OBJECT D, PIRP Irp);

/* Hold under Lock. Start owns one reference until Stop closes admission,
 * so only Start can take the count from zero. Each queued HID read owns
 * another reference through completion, including completion by cancellation.
 */
static void HoldRequest(DEVX *X)
{
    if (InterlockedIncrement(&X->Outstanding) == 1) KeClearEvent(&X->Idle);
}

/* WDM 1.0 has no KeFlushQueuedDpcs. Each queued callback owns a reference.
 * Release outside Lock and make setting Idle the final access to the extension.
 */
static void ReleaseRequest(DEVX *X)
{
    if (InterlockedDecrement(&X->Outstanding) == 0) KeSetEvent(&X->Idle, 0, FALSE);
}

static void CompleteRequest(DEVX *X, PIRP Irp, NTSTATUS Status, ULONG Bytes)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Bytes;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    ReleaseRequest(X);
}

/* Under Lock. ResetNeeded stays set between pipe reset attempts. */
static BOOLEAN ReaderAcceptsInput(const DEVX *X)
{
    return !X->Stopping && !X->SurpriseRemoved && !X->ReadHalted && !X->ReadGone &&
        !X->ResetRequested && !X->ResetNeeded;
}

static BOOLEAN ReaderReady(const DEVX *X)
{
    return X->Powered && ReaderAcceptsInput(X);
}

static unsigned EncodePointer(struct tw_out *Pending, UCHAR *Report)
{
#ifndef RDCTOUCH_NT_CONTROL
    if (g_Windows98) return TouchEncodePointer98(Pending, Report, g_Windows98 == 1);
#endif
    return TouchEncodePointer(Pending, Report);
}

#define RELEASE_ABS  1
#define RELEASE_REL  2
#define RELEASE_KEYS 4

static void ArmTimer(DEVX *X);

#ifndef RDCTOUCH_NT_CONTROL
/* Under Lock. Every handle that reads the absolute collection, MOUHID's among
 * them, has all that HID was given for it (MouseRead). MOUHID shares the
 * collection, and nothing here tells which handle is its. */
static BOOLEAN AllTaken(const DEVX *X)
{
    ULONG i, readers = 0;
    if (X->ReadersFull) return FALSE;
    if (!X->TouchCount) return TRUE;
    for (i = 0; i < MOUSE_READERS; i++) {
        if (!X->Reader[i].File) continue;
        if (!X->Reader[i].Empty || X->Reader[i].Count != X->TouchCount) return FALSE;
        readers++;
    }
    return readers != 0;
}
#endif

/* Under Lock, for a pointer report HID takes. VMOUSE.VXD of 98, 98 SE and Me
 * keeps the handle of the event it queued for the last report. The event of a
 * relative report clears it, that of an absolute one does not, and the next
 * change of focus cancels whatever event has the handle by then. When that is
 * the VMM's own, no time-out runs again and Windows stands still. So relative
 * reports at rest follow a touch: two, as VMOUSE drops one that comes too soon.
 */
static void OweRest(DEVX *X, BOOLEAN Relative, BOOLEAN Step)
{
#ifndef RDCTOUCH_NT_CONTROL
    /* VMOUSE.VXD of 98 and 98 SE keeps the last wheel step until the next
     * relative report and gives it to programs with every absolute one, in
     * place of a button. Reports at rest end it. */
    if (Step) X->WheelRest = (UCHAR)(g_Windows98 ? 2 : 0);
    else if (Relative && X->WheelRest) --X->WheelRest;
    if (!g_DeviceParameters || g_HostUnknown) return;
    if (Relative) X->RestPause = TRUE;
    if (!Relative) {
        X->PositionRest = 2;
        X->TouchCount++;
    } else if (X->PositionRest && AllTaken(X)) --X->PositionRest;
#else
    (void)X; (void)Relative; (void)Step;
#endif
}

#ifndef RDCTOUCH_NT_CONTROL
/* Under Lock, when Drain has nothing left to send. The relative reports are a
 * collection of their own to MOUHID.VXD, which reads each collection for
 * itself. One could pass a button's release that HID still has; it makes VMOUSE
 * forget the button, and the release is then no change. So one goes out only
 * when every reader has the last absolute report, and it is made for the read
 * at hand and never queued. They are a tick apart: VMOUSE drops one that comes
 * before it has passed on the one before. None goes out while a button is held
 * under the finger, and the ones after a touch wait for the end of the gesture. */
static BOOLEAN RestNow(DEVX *X)
{
    /* None for a wheel step while a scroll or a pinch still makes steps:
       VMOUSE would drop the step that comes right after one. */
    return ((X->WheelRest && X->Eng.state != TWS_SCROLL && X->Eng.state != TWS_ZOOM) ||
            (X->PositionRest && !tw_engine_busy(&X->Eng))) && !X->LastPointer[0].buttons &&
        X->Powered && !X->Native && !X->RestPause && AllTaken(X);
}

static void MakeRest(DEVX *X, struct tw_out *Out)
{
    *Out = X->LastEmitted;
    Out->flags = (tw_u8)((Out->flags & ~TW_OUT_ABS) | TW_OUT_REL);
    Out->dx = Out->dy = Out->wheel = Out->hwheel = 0;
    Out->buttons = X->LastPointer[1].buttons;   /* what is held stays, what was let go too */
    Out->keys = X->LastKeys;
    Out->key = X->LastKey;
}
#endif

/* Under Lock, ahead of the FIFO and any partial report. */
static ULONG EncodeRelease(DEVX *X, UCHAR *Report, ULONG Max)
{
    struct tw_out out = {0};
    ULONG n, bit;
    unsigned pointer;

    if (X->Releases & RELEASE_KEYS) {
        n = TOUCH_KEYBOARD_BYTES;
        if (Max >= n) {
            TouchEncodeKeyboard(&out, Report);
            X->LastKeys = X->LastKey = 0;
            X->Releases &= ~RELEASE_KEYS;
        }
        return n;
    }
    pointer = (X->Releases & RELEASE_ABS) ? 0 : 1;
    bit = pointer ? RELEASE_REL : RELEASE_ABS;
    n = pointer ? TOUCH_RELATIVE_BYTES : TOUCH_ABSOLUTE_BYTES;
    if (Max >= n) {
        out.flags = pointer ? TW_OUT_REL : 0;
        out.x = X->LastPointer[pointer].x;
        out.y = X->LastPointer[pointer].y;
        EncodePointer(&out, Report);
        X->LastPointer[pointer].buttons = 0;
        X->Releases &= ~bit;
        OweRest(X, (BOOLEAN)pointer, FALSE);
    }
    return n;
}

#ifndef RDCTOUCH_NT_CONTROL
/* Windows 95 (record 0040). The HID class of rdc-usb-windows posts an absolute
 * pointer in a way that can lose the first touch's place, so where RDCHID.VXD
 * takes the pointer the descriptor has the keyboard alone and every pointer
 * report goes to its HID_Screen_Touch service, keys still through HID. A
 * source stays open as long as the device is started, so the VxD stays loaded.
 * Under Lock, or before the reader starts. */
static ULONG ScreenAsk(DEVX *X, ULONG Op, ULONG Absolute, const struct tw_out *Out, ULONG Buttons)
{
    struct hid_screen_call call;
    ULONG result;

    RtlZeroMemory(&call, sizeof(call));
    call.size = sizeof(call);
    call.version = HID_SCREEN_ABI;
    call.op = Op;
    call.source = X->ScreenId;
    call.absolute = Absolute;
    call.buttons = Buttons;
    if (Out) {
        call.x = Absolute ? (LONG)Out->x : (LONG)Out->dx;
        call.y = Absolute ? (LONG)Out->y : (LONG)Out->dy;
        call.dz = Out->wheel;
        call.dw = Out->hwheel;
    }
    result = RdcScreen95Call(&call);
    if (Op == HID_SCREEN_OPEN && result == HID_SCREEN_OK) X->ScreenId = call.source;
    return result;
}

static void ScreenClose(DEVX *X)
{
    if (!X->ScreenRoute) return;
    if (X->ScreenId) (void)ScreenAsk(X, HID_SCREEN_CLOSE, 0, NULL, 0);
    X->ScreenId = 0;
    X->LastPointer[0].buttons = X->LastPointer[1].buttons = 0;
    X->Releases &= ~(RELEASE_ABS | RELEASE_REL);
}

/* At once and however full the VxD's queue is. The source stays open. */
static void ScreenRelease(DEVX *X)
{
    if (!X->ScreenRoute) return;
    (void)ScreenAsk(X, HID_SCREEN_RELEASE, 0, NULL, 0);
    X->LastPointer[0].buttons = X->LastPointer[1].buttons = 0;
    X->Releases &= ~(RELEASE_ABS | RELEASE_REL);
}

static void ScreenStart(DEVX *X)
{
    X->ScreenRoute = FALSE;
    X->ScreenId = 0;
    if (!g_Hosted95 || X->Native || !RdcScreen95Present()) return;
    if (ScreenAsk(X, HID_SCREEN_OPEN, 0, NULL, 0) == HID_SCREEN_OK) X->ScreenRoute = TRUE;
    else Log(RDCH_LEVEL_NORMAL, X, "RDCHID.VXD does not take the pointer; it goes through HID");
}

/* Whether what Drain sends next is a pointer report for the VxD. */
static BOOLEAN ScreenNext(const DEVX *X)
{
    const struct tw_out *next;

    if (!X->ScreenRoute) return FALSE;
    if (X->Releases) return (X->Releases & (RELEASE_ABS | RELEASE_REL)) != 0;
    if (X->ReportPending) next = &X->PendingReport;
    else if (X->Qh != X->Qt) next = &X->Q[X->Qt];
    else return FALSE;
    return next->keys == X->LastKeys && next->key == X->LastKey;
}

/* FALSE when the VxD cannot queue it yet: nothing is taken then. A refusal
   drops the report. The VxD has one level for each button, and every report of
   the engine carries the whole level, so the last one sent is the only one
   that holds anything; the other pointer collection's is cleared. */
static BOOLEAN ScreenSend(DEVX *X)
{
    unsigned pointer;
    ULONG result;

    if (X->Releases) {
        struct tw_out out;
        pointer = (X->Releases & RELEASE_ABS) ? 0 : 1;
        RtlZeroMemory(&out, sizeof(out));
        out.x = X->LastPointer[pointer].x;
        out.y = X->LastPointer[pointer].y;
        result = ScreenAsk(X, HID_SCREEN_REPORT, !pointer, &out, 0);
        if (result == HID_SCREEN_BUSY) return FALSE;
        X->LastPointer[0].buttons = X->LastPointer[1].buttons = 0;
        X->Releases &= ~(RELEASE_ABS | RELEASE_REL);
        return TRUE;
    }
    if (!X->ReportPending) {
        X->PendingReport = X->Q[X->Qt];
        X->PendingOwner = X->ReportOwner[X->Qt];
        X->Qt = (X->Qt + 1) % QLEN;
        X->ReportPending = TRUE;
    }
    pointer = (X->PendingReport.flags & TW_OUT_REL) != 0;
    result = ScreenAsk(X, HID_SCREEN_REPORT, !pointer, &X->PendingReport, X->PendingReport.buttons);
    if (result == HID_SCREEN_BUSY) return FALSE;
    X->ReportPending = FALSE;
    X->PointerOwner[pointer] = X->PendingOwner;
    X->LastPointer[pointer] = X->PendingReport;
    X->LastPointer[!pointer].buttons = 0;
    if (result != HID_SCREEN_OK) X->LastPointer[pointer].buttons = 0;
    return TRUE;
}
#endif

static BOOLEAN NativeNeedsRelease(const DEVX *X, int Collection)
{
    /* A frame HID class has begun may carry its first down contact later. */
    return (X->NativeDown & (1UL << Collection)) != 0 ||
           X->NativeHid.partial[Collection].expect != 0;
}

static BOOLEAN NativeAllowed(const DEVX *X, int Collection)
{
    /* A halted reader's releases go out whatever the setting says, a hovering pen's too. */
    return Collection < 0 || X->Enabled || X->Releasing || NativeNeedsRelease(X, Collection);
}

static BOOLEAN NativeBegun(const DEVX *X, int Collection, ULONGLONG Number)
{
    return Collection >= 0 && Number == X->DeliveredFrame[Collection] &&
           X->NativeHid.partial[Collection].expect != 0;
}

/* Under Lock. Undecoded reports each occupy a frame of their own. */
static void DropNativeFrame(DEVX *X, ULONG Slot)
{
    int collection = X->NativeEntry[Slot].Collection;
    ULONGLONG number = X->NativeEntry[Slot].Frame;
    ULONG read, write = Slot;
    if (collection >= 0 && number == X->NativeFrame[collection])
        X->DroppedFrame[collection] = number;
    for (read = (Slot + 1) % QLEN; read != X->Qh; read = (read + 1) % QLEN) {
        if (collection >= 0 && X->NativeEntry[read].Collection == collection &&
            X->NativeEntry[read].Frame == number) continue;
        if (write != read) {
            X->NativeEntry[write] = X->NativeEntry[read];
            RtlCopyMemory(X->NativeQ + write * X->ReportLen, X->NativeQ + read * X->ReportLen,
                          X->NativeEntry[read].Length);
        }
        write = (write + 1) % QLEN;
    }
    X->Qh = write;
}

/* Under Lock. Retain the FIFO order of reports still admitted. */
static void DropSuppressedNative(DEVX *X)
{
    ULONG slot;

    if (!X->Native || X->Enabled) return;
    for (slot = X->Qt; slot != X->Qh;) {
        if (NativeAllowed(X, X->NativeEntry[slot].Collection)) slot = (slot + 1) % QLEN;
        else DropNativeFrame(X, slot);
    }
}

static BOOLEAN NativeEmpty(const struct tw_frame *Frame)
{
    return !Frame->buttons && (Frame->app == TW_APP_MOUSE || !Frame->n);
}

/* The gesture decoder keeps hovering contacts and can infer a tip from
 * proximity. Use the actual pen switches for native release accounting.
 */
static BOOLEAN NativePenDown(const struct tw_hid *Hid, int Collection, const UCHAR *Report,
                             ULONG Bytes, BOOLEAN Continuation, ULONG *Down, ULONG *Tip)
{
    const struct tw_digi *pen = &Hid->d[Collection];
    const struct tw_partial *partial = &Hid->partial[Collection];
    ULONG bit = 1UL << Collection;
    LONG count;
    int slot;

    if (Hid->anyid) {
        Report++;
        Bytes--;
    }
    if (!Continuation) {
        *Down &= ~bit;
        if (Tip) *Tip &= ~bit;
    }
    count = Continuation ? partial->expect - partial->got :
        tw_hid_get(Report, Bytes, &pen->count);
    if (tw_hid_get(Report, Bytes, &pen->btn[0]) || tw_hid_get(Report, Bytes, &pen->btn[1]))
        *Down |= bit;
    for (slot = 0; slot < pen->nslots && (count <= 0 || slot < count); slot++)
        if (tw_hid_get(Report, Bytes, &pen->s[slot].tip)) {
            *Down |= bit;
            if (Tip) *Tip |= bit;
        }
    return (BOOLEAN)((*Down & bit) != 0);
}

/* Under Lock, before tw_hid_input takes the report: note which contacts it puts down
 * and which it lifts. A contact counts as down from the first report that says so. */
static void NativeHold(DEVX *X, int Collection, const UCHAR *Report, ULONG Bytes,
                       BOOLEAN Continuation)
{
    const struct tw_digi *d = &X->NativeHid.d[Collection];
    const struct tw_partial *partial = &X->NativeHid.partial[Collection];
    NATIVE_HELD *h = &X->Held[Collection];
    LONG count, first = Continuation ? partial->got : 0;
    int i, k, slots = d->nslots;
    if (X->NativeHid.anyid) {
        Report++;
        Bytes--;
    }
    if (!Continuation)
        for (i = 0; i < h->n; i++) h->c[i].seen = h->c[i].up = 0;
    if (d->count.off >= 0) {
        count = Continuation ? partial->expect - partial->got :
            tw_hid_get(Report, Bytes, &d->count);
        if (count >= 0 && count < slots) slots = count;
    }
    h->buttons = (UCHAR)((tw_hid_get(Report, Bytes, &d->btn[0]) != 0) |
                         ((tw_hid_get(Report, Bytes, &d->btn[1]) != 0) << 1) |
                         ((tw_hid_get(Report, Bytes, &d->btn[2]) != 0) << 2));
    for (k = 0; k < slots; k++) {
        const struct tw_slot *f = &d->s[k];
        LONG id = f->id.off >= 0 ? tw_hid_get(Report, Bytes, &f->id) : first + k;
        BOOLEAN down;
        if (d->app == TW_APP_MOUSE) down = h->buttons != 0;
        else if (f->tip.off >= 0) down = tw_hid_get(Report, Bytes, &f->tip) != 0;
        else down = tw_hid_get(Report, Bytes, &f->range) != 0;
        if (d->app == TW_APP_PEN)
            down = down || h->buttons || tw_hid_get(Report, Bytes, &f->range) != 0;
        for (i = 0; i < h->n && h->c[i].id != id; i++) ;
        if (i == h->n) {
            if (!down) continue;
            if (h->n < NATIVE_CONTACTS) h->n++;
            else {      /* full: one this frame has not named makes room */
                for (i = 0; i < NATIVE_CONTACTS && h->c[i].seen; i++) ;
                if (i == NATIVE_CONTACTS) continue;
            }
            h->c[i].seen = 0;
        } else if (!down && h->c[i].seen && !h->c[i].up) continue;     /* an unused slot */
        h->c[i].id = id;
        h->c[i].slot = (UCHAR)k;
        h->c[i].x = tw_hid_get(Report, Bytes, &f->x);
        h->c[i].y = tw_hid_get(Report, Bytes, &f->y);
        h->c[i].w = tw_hid_get(Report, Bytes, &f->w);
        h->c[i].h = tw_hid_get(Report, Bytes, &f->h);
        h->c[i].press = tw_hid_get(Report, Bytes, &f->press);
        h->c[i].conf = (UCHAR)(tw_hid_get(Report, Bytes, &f->conf) != 0);
        h->c[i].seen = 1;
        h->c[i].up = (UCHAR)!down;
    }
}

/* Under Lock, the frame whole: a contact it lifts or leaves out is no longer down. */
static void NativeSettle(DEVX *X, int Collection)
{
    NATIVE_HELD *h = &X->Held[Collection];
    int i, n = 0, di;
    for (i = 0; i < h->n; i++)
        if (h->c[i].seen && !h->c[i].up) h->c[n++] = h->c[i];
    h->n = (UCHAR)n;
    for (di = 0; di < X->Hid.ndigi; di++)
        if (X->Held[di].n || X->Held[di].buttons) return;
    X->Releasing = FALSE;
}

/* Track the frames HID class sees, including hybrid frames split across reads. */
static void NativeDelivered(DEVX *X, int Collection, ULONGLONG Number, const UCHAR *Report, ULONG Bytes)
{
    struct tw_hid *hid = &X->NativeHid;
    struct tw_frame f;
    ULONG bit;
    BOOLEAN complete, down, pen;
    if (Collection < 0) return;
    bit = 1UL << Collection;
    pen = hid->d[Collection].app == TW_APP_PEN;
    if (pen)
        down = NativePenDown(hid, Collection, Report, Bytes,
                             NativeBegun(X, Collection, Number), &X->DeliveredPenDown, NULL);
    NativeHold(X, Collection, Report, Bytes, NativeBegun(X, Collection, Number));
    X->DeliveredFrame[Collection] = Number;
    complete = (BOOLEAN)tw_hid_input(hid, Report, Bytes, &f);
    if (!pen)
        down = !NativeEmpty(complete ? &f : &hid->partial[Collection].frame);
    if (complete) NativeSettle(X, Collection);
    if (down) X->NativeDown |= bit;
    else if (complete) X->NativeDown &= ~bit;
}

/* Called without the lock. Complete in queue order across the timer and USB callbacks. */
static ULONG ConsoleEpoch(ULONG *Session);
static void ArmTimer(DEVX *X);
static void GroupDelivered(DEVX *X);

/* Under Lock, when the reader is reset or the console session has changed. */
static void PassReset(DEVX *X)
{
    if (X->Pass) tp_queue_reset(&X->Pass->Queue, &X->Pass->Map);
}

/* Under Lock. No report queued in one console session is delivered in another. */
static void PassSession(DEVX *X)
{
    ULONG epoch;
    if (!X->Pass) return;
    epoch = ConsoleEpoch(NULL);
    if (X->Pass->Epoch == epoch) return;
    X->Pass->Epoch = epoch;
    PassReset(X);
}

/* Under Lock. */
static BOOLEAN PassWaiting(DEVX *X)
{
    PassSession(X);
    return X->Pass && X->Pass->Queue.count;
}

/* Under Lock, at the end of a drain. A held key's device may stay quiet through a change of the
 * console session, so the timer looks for one while a key is held. */
static void PassWatch(DEVX *X)
{
#ifdef RDCTOUCH_NT_CONTROL
    if (X->Pass && X->Pass->Queue.holding && !X->TimerOn && ReaderReady(X)) ArmTimer(X);
#else
    (void)X;                            /* one console session */
#endif
}

/* Under Lock, with a report waiting. A read too short for the report leaves it queued. The
 * bytes returned stay valid until the next report is queued. */
static const UCHAR *PassNext(DEVX *X, ULONG Max, ULONG *Bytes)
{
    const UCHAR *report = tp_queue_peek(&X->Pass->Queue, Bytes);
    if (Max >= *Bytes) tp_queue_pop(&X->Pass->Queue, &X->Pass->Map);
    return report;
}

/* Under Lock. A reader halted by its failure limit reads no more, so a button or
 * key that was down would stay down: the releases ResetReports owes still go out,
 * to the reads the HID class sends again. Nothing else does. A device that is
 * gone or stopping takes them with it, and a powered-down one gets them in D0. */
static BOOLEAN HaltLift(const DEVX *X)
{
    return X->ReadHalted &&
        (X->Releases || (X->Pass && X->Pass->Queue.count) || ((X->Panel || X->Native) && X->Qh != X->Qt)) &&
        X->Powered && !X->Stopping && !X->SurpriseRemoved && !X->ReadGone;
}

static void Drain(DEVX *X)
{
    KIRQL irql;
#ifndef RDCTOUCH_NT_CONTROL
    if (Hosted()) RdchWheelDeliver();
#endif
    KeAcquireSpinLock(&X->Lock, &irql);
    if (X->Draining || (!ReaderReady(X) && !HaltLift(X))) {
        KeReleaseSpinLock(&X->Lock, irql);
        return;
    }
    X->Draining = TRUE;
    HoldRequest(X);
#ifndef RDCTOUCH_NT_CONTROL
#define SOMETHING_TO_SEND(X) (PassWaiting(X) || (X)->Releases || (X)->ReportPending || (X)->Qh != (X)->Qt || RestNow(X))
#else
#define SOMETHING_TO_SEND(X) (PassWaiting(X) || (X)->Releases || (X)->ReportPending || (X)->Qh != (X)->Qt)
#endif
    while ((ReaderReady(X) && SOMETHING_TO_SEND(X)) || HaltLift(X)) {
        PLIST_ENTRY le;
        PIRP irp;
        ULONG max;
        const UCHAR *src;
        UCHAR report[TOUCH_KEYBOARD_BYTES];
        ULONG n;
        int collection = -1;
        NTSTATUS st = STATUS_SUCCESS;
#ifndef RDCTOUCH_NT_CONTROL
        if (ScreenNext(X)) {
            if (ScreenSend(X)) continue;
            if (!X->TimerOn) ArmTimer(X);
            break;
        }
#endif
        if (IsListEmpty(&X->Reads)) break;
        if (X->Native) {
            src = X->NativeQ + X->Qt * X->ReportLen;
            n = X->NativeEntry[X->Qt].Length;
            collection = X->NativeEntry[X->Qt].Collection;
        }
        le = RemoveHeadList(&X->Reads);
        irp = CONTAINING_RECORD(le, IRP, Tail.Overlay.ListEntry);
        max = IoGetCurrentIrpStackLocation(irp)->Parameters.DeviceIoControl.OutputBufferLength;
        if (IoSetCancelRoutine(irp, NULL) == NULL) {
            InitializeListHead(le);
            continue;
        }
        if (X->Native) {
            if (max >= n) {
                NativeDelivered(X, collection, X->NativeEntry[X->Qt].Frame, src, n);
                X->Qt = (X->Qt + 1) % QLEN;
            }
        } else if (X->Releases) {
            src = report;
            n = EncodeRelease(X, report, max);
        } else if (X->Pass && X->Pass->Queue.count) {
            src = PassNext(X, max, &n);
        } else {
            const struct tw_out *next = X->ReportPending ? &X->PendingReport : &X->Q[X->Qt];
            BOOLEAN key;
#ifndef RDCTOUCH_NT_CONTROL
            struct tw_out rest;
            BOOLEAN resting = !X->ReportPending && X->Qh == X->Qt;
            if (resting) {
                MakeRest(X, &rest);
                next = &rest;
            }
#else
            const BOOLEAN resting = FALSE;
#endif
            key = next->keys != X->LastKeys || next->key != X->LastKey;
            n = key ? TOUCH_KEYBOARD_BYTES :
                (next->flags & TW_OUT_REL ? TOUCH_RELATIVE_BYTES : TOUCH_ABSOLUTE_BYTES);
            src = report;
            if (max >= n) {
                struct tw_out *pending = &X->PendingReport;
                /* A short buffer leaves both the FIFO and any remainder intact. */
                if (!X->ReportPending) {
                    *pending = *next;
                    X->PendingOwner = resting ? (UCHAR)X->GestureOwner : X->ReportOwner[X->Qt];
                    if (!resting) X->Qt = (X->Qt + 1) % QLEN;
                    X->ReportPending = TRUE;
                }
                if (key) {
                    TouchEncodeKeyboard(pending, report);
                    X->KeysOwner = X->PendingOwner;
                    X->LastKeys = pending->keys;
                    X->LastKey = pending->key;
                } else {
                    unsigned pointer = (pending->flags & TW_OUT_REL) != 0;
                    X->PointerOwner[pointer] = X->PendingOwner;
                    X->LastPointer[pointer] = *pending;
                    OweRest(X, (BOOLEAN)pointer, pending->wheel || pending->hwheel);
                    EncodePointer(pending, report);
                    if (!pending->wheel && !pending->hwheel &&
                        (!(pending->flags & TW_OUT_REL) || (!pending->dx && !pending->dy)))
                        X->ReportPending = FALSE;
                }
            }
        }
        if (max < n) {
            st = STATUS_BUFFER_TOO_SMALL;
            n = 0;
        } else {
            RtlCopyMemory(irp->UserBuffer, src, n);
            if (X->Native && X->TransferSafe) X->Transfers[RDCH_SN_XFER_DELIVERED / 4]++;
            DropSuppressedNative(X);
        }
#ifndef RDCTOUCH_NT_CONTROL
        {
            /* On 98 and Me at DISPATCH_LEVEL, so that HID has the report in its
             * queue before a thread of MOUHID reads again: MouseRead goes by
             * that. */
            BOOLEAN stay = g_DeviceParameters && !g_HostUnknown;
            KIRQL level;
            KeReleaseSpinLock(&X->Lock, stay ? DISPATCH_LEVEL : irql);
            CompleteRequest(X, irp, st, n);
            KeAcquireSpinLock(&X->Lock, &level);
            if (!stay) irql = level;
        }
#else
        KeReleaseSpinLock(&X->Lock, irql);
        CompleteRequest(X, irp, st, n);
        KeAcquireSpinLock(&X->Lock, &irql);
#endif
    }
#ifndef RDCTOUCH_NT_CONTROL
    if (X->RestPause && !X->TimerOn && ReaderReady(X)) ArmTimer(X);
#endif
    X->Draining = FALSE;
    GroupDelivered(X);
    PassWatch(X);
    KeReleaseSpinLock(&X->Lock, irql);
    ReleaseRequest(X);
}

/* Under Lock, with a full queue. Keep the first complete release for
 * each collection that HID class sees as down or has begun reading.
 * The frame in progress can also be the release. They carry the lift if
 * all protected packets fit in the 63-packet FIFO. A hybrid count of 64
 * can exceed that bound. Keep the oldest-packet fallback for a protected
 * incoming packet in that case.
 */
static BOOLEAN MakeNativeRoom(DEVX *X, int Collection, ULONGLONG Number, BOOLEAN Empty)
{
    ULONG firstEmpty = 0, slot;
    ULONGLONG emptyFrame[TW_MAXDIGI];

    for (slot = X->Qt; slot != X->Qh; slot = (slot + 1) % QLEN) {
        int collection = X->NativeEntry[slot].Collection;
        ULONGLONG frame = X->NativeEntry[slot].Frame;
        ULONG bit;
        BOOLEAN begun = NativeBegun(X, collection, frame);
        if (collection < 0) break;
        bit = 1UL << collection;
        if (!NativeNeedsRelease(X, collection)) break;
        if (X->NativeEntry[slot].Empty) {
            if (!(firstEmpty & bit)) {
                firstEmpty |= bit;
                emptyFrame[collection] = frame;
            }
            if (frame == emptyFrame[collection]) continue;
        }
        if (begun || (frame == X->NativeFrame[collection] && X->Hid.partial[collection].expect))
            continue;
        break;
    }
    if (slot != X->Qh) {
        DropNativeFrame(X, slot);
        return Collection < 0 || X->DroppedFrame[Collection] != Number;
    }
    if (NativeBegun(X, Collection, Number) ||
        (Collection >= 0 && NativeNeedsRelease(X, Collection) &&
         (X->Hid.partial[Collection].expect ||
          (Empty && (!(firstEmpty & (1UL << Collection)) || emptyFrame[Collection] == Number))))) {
        X->Qt = (X->Qt + 1) % QLEN;
        return TRUE;
    }
    if (Collection >= 0) X->DroppedFrame[Collection] = Number;
    return FALSE;
}

#ifndef RDCTOUCH_NT_CONTROL
/* Under the lock, with a full queue. While the VxD answers busy the queue can
   fill behind a button change: a plain move goes first, the oldest one. */
static BOOLEAN ScreenDropMove(DEVX *X)
{
    ULONG i, j;
    const struct tw_out *before;

    if (!X->ScreenRoute || X->Native) return FALSE;
    before = X->ReportPending ? &X->PendingReport : &X->LastPointer[0];
    for (i = X->Qt; i != X->Qh; i = (i + 1) % QLEN) {
        const struct tw_out *o = &X->Q[i];
        if (!o->wheel && !o->hwheel && o->buttons == before->buttons &&
            o->keys == before->keys && o->key == before->key) {
            for (j = (i + 1) % QLEN; j != X->Qh; i = j, j = (j + 1) % QLEN) {
                X->Q[i] = X->Q[j];
                X->ReportOwner[i] = X->ReportOwner[j];
            }
            X->Qh = i;
            return TRUE;
        }
        before = o;
    }
    return FALSE;
}
#endif

#ifndef RDCTOUCH_NT_CONTROL
/* In a queued report's flags: an absolute one sent as a relative report,
   because it moves nothing from the place queued ahead of it. */
#define QUEUED_STILL 0x80

/* Under the lock, after an absolute report was lost from a full queue: the
   first still one behind it takes the place there again. */
static BOOLEAN RestorePlace(DEVX *X)
{
    ULONG i;

    for (i = X->Qt; i != X->Qh; i = (i + 1) % QLEN) {
        if (X->Q[i].flags & QUEUED_STILL) {
            X->Q[i].flags = (tw_u8)((X->Q[i].flags & ~(QUEUED_STILL | TW_OUT_REL)) | TW_OUT_ABS);
            return TRUE;
        }
        if (!(X->Q[i].flags & TW_OUT_REL)) return TRUE;
    }
    return FALSE;
}
#endif

/* Under the lock. */
static ULONG ReserveReport(DEVX *X)
{
    ULONG slot, next;
#ifndef RDCTOUCH_NT_CONTROL
    if ((X->Qh + 1) % QLEN == X->Qt) (void)ScreenDropMove(X);
#endif
    slot = X->Qh;
    next = (slot + 1) % QLEN;
    if (next == X->Qt) {
#ifndef RDCTOUCH_NT_CONTROL
        BOOLEAN place = !(X->Q[X->Qt].flags & TW_OUT_REL);
#endif
        X->Qt = (X->Qt + 1) % QLEN;
#ifndef RDCTOUCH_NT_CONTROL
        if (place && !RestorePlace(X)) X->Placed = FALSE;
#endif
    }
    X->Qh = next;
    return slot;
}

static VOID NTAPI ReadCancel(PDEVICE_OBJECT D, PIRP Irp)
{
    DEVX *X = DX(D);
    KIRQL irql;
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&X->Lock, &irql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&X->Lock, irql);
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    /* The last release must run at DISPATCH_LEVEL, and the extension
     * can be gone before the lock is released. The native anchor keeps
     * the image mapped through the return (record 0002, 6.3).
     */
    KeAcquireSpinLock(&g_DiagLock, &irql);
    ReleaseRequest(X);
    KeReleaseSpinLock(&g_DiagLock, irql);
}

#ifndef RDCTOUCH_NT_CONTROL
/* Under Lock. The HID class of rdc-winwdm passes no wheel on below NT 4.0,
 * and no horizontal one there. RDCHMON takes it from the control device and
 * scrolls (record 0034, section 7). A pinch without a reader keeps its wheel
 * beside its Ctrl key.
 */
static void TakeWheel(DEVX *X, struct tw_out *Out)
{
    ULONG taken;
    if (!X->WheelAwake || (!Out->wheel && !Out->hwheel)) return;
    if (Out->keys & TW_KEY_CTRL) {
        if (Out->wheel && RdchWheelZoom(Out->wheel)) Out->wheel = 0;
        return;
    }
    taken = RdchWheelEvent(g_NativeWheel ? 0 : Out->wheel, Out->hwheel);
    if ((taken & RDCH_WHEEL_VERTICAL) && !g_NativeWheel) Out->wheel = 0;
    if (taken & RDCH_WHEEL_HORIZONTAL) Out->hwheel = 0;
}

/* Under Lock, after a change of WheelOn or Powered. Drain delivers. */
static void WheelGate(DEVX *X)
{
    BOOLEAN awake = X->WheelOn && X->Powered;
    if (awake != X->WheelAwake) {
        X->WheelAwake = awake;
        RdchWheelAwake(awake);
    }
}
#else
#define WheelGate(X) ((void)0)
#endif

/* Under the device lock at DISPATCH_LEVEL, retain even multi-report events as one entry. */
static void Emit(void *Ctx, const struct tw_out *o)
{
    DEVX *X = (DEVX *)Ctx;
    char line[96];
    ULONG slot;
    if (X->Native || !X->Enabled || X->ResettingReports) return;
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, tw_live_sent(&X->LiveTouch), NowMs(), o->buttons, 0, 0, o->wheel, o->hwheel);
    if (!X->Capture.lease.value && DiagnosticsEnabled()) {
        if (o->flags & TW_OUT_ABS)
            tw_fmt(line, sizeof(line), "pointer x=%u y=%u buttons=%u",
                   (ULONG)o->x, (ULONG)o->y, (ULONG)o->buttons);
        else
            tw_fmt(line, sizeof(line), "pointer dx=%d dy=%d wheel=%d hwheel=%d buttons=%u",
                   (LONG)o->dx, (LONG)o->dy, (LONG)o->wheel, (LONG)o->hwheel, (ULONG)o->buttons);
        Log(RDCH_LEVEL_DIAG, X, line);
    }
#ifndef RDCTOUCH_NT_CONTROL
    /* A move after a wheel step whose reports at rest are still owed: one goes
       ahead of it in the queue, or VMOUSE gives the step again with the move. */
    if (X->WheelRest && X->Eng.state != TWS_SCROLL && X->Eng.state != TWS_ZOOM &&
        !(o->flags & TW_OUT_REL) && !o->buttons && !o->wheel && !o->hwheel &&
        X->Placed && !X->PlacedButtons && (o->x != X->PlacedX || o->y != X->PlacedY)) {
        slot = ReserveReport(X);
        X->ReportOwner[slot] = X->GestureOwner;
        MakeRest(X, &X->Q[slot]);
        X->Q[slot].keys = X->LastEmitted.keys;  /* as queued, not as HID has them yet */
        X->Q[slot].key = X->LastEmitted.key;
    }
#endif
    slot = ReserveReport(X);
    X->ReportOwner[slot] = X->GestureOwner;
    X->Q[slot] = *o;
#ifndef RDCTOUCH_NT_CONTROL
    TakeWheel(X, &X->Q[slot]);
    /* 98 and 98 SE: a wheel step goes in a relative report (MOUHID leaves it
       out of an absolute one). Where the pointer stays, that one alone:
       VMOUSE drops a report that comes before it has passed on the one before,
       and the absolute report ahead of every step left it no time. A still
       change of keys goes the same way: VMOUSE would give the last wheel step
       again with an absolute report, as when a pinch lets Ctrl go. */
    if (g_Windows98 && !(o->flags & TW_OUT_REL) &&
        (X->Q[slot].wheel || X->Q[slot].hwheel || o->keys != X->LastEmitted.keys) && !o->buttons &&
        X->Placed && !X->PlacedButtons && o->x == X->PlacedX && o->y == X->PlacedY) {
        X->Q[slot].flags = (tw_u8)((X->Q[slot].flags & ~TW_OUT_ABS) | TW_OUT_REL | QUEUED_STILL);
        X->Q[slot].dx = X->Q[slot].dy = 0;
    } else if (!(o->flags & TW_OUT_REL)) {
        X->Placed = TRUE;
        X->PlacedX = o->x;
        X->PlacedY = o->y;
        X->PlacedButtons = o->buttons;
    } else if (o->dx || o->dy) {
        X->Placed = FALSE;
    }
    X->LastEmitted = *o;
#endif
}

/* ---------------------------------------------------------------- the interrupt pipe */
static NTSTATUS NTAPI ReadDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Ctx);
static void TakeReads(DEVX *X, LIST_ENTRY *Reads);
static void ResetReports(DEVX *X, BOOLEAN KeepNativeFrame);
static void ReleasePanel(DEVX *X);
static void GroupRelease(DEVX *X);
/* Remember the tail of an interrupted hybrid frame when discarding its prefix. */
static void ResetCollectionInput(DEVX *X, unsigned Collection)
{
    struct tw_partial *p = &X->Hid.partial[Collection];
    if (p->expect > p->got)
        X->OrphanPackets[Collection] = p->expect - p->got;
    X->ToolUp &= ~(1UL << Collection);
    X->BrokenCaptureFrame &= ~(1UL << Collection);
    X->PenPartial[Collection].Length = 0;
    RtlZeroMemory(p, sizeof(*p));
}

static void TickCapture(DEVX *X, ULONG Epoch)
{
    if (X->Capture.lease.value && X->CaptureEpochOwner != Epoch)
        rdch_cap_cleanup(&X->Capture, X->Capture.lease.owner);
    rdch_cap_tick(&X->Capture);
}
/* Under Lock. Keep the reads admitted before the halt together even if
 * D0 reopens the queue before their completions run.
 */
static void HaltReader(DEVX *X, LIST_ENTRY *Reads)
{
    if (X->Capture.lease.value)
        rdch_cap_cleanup(&X->Capture, X->Capture.lease.owner);
    X->ReadHalted = TRUE;
    if (X->Native && X->NativeQ) X->Releasing = TRUE;
    ResetReports(X, FALSE);
#ifndef RDCTOUCH_NT_CONTROL
    ScreenRelease(X);
#endif
    PassReset(X);
    ReleasePanel(X);                    /* the queue went with the reset */
    GroupRelease(X);                    /* nothing more of it is delivered */
    TakeReads(X, Reads);
}

static void BeginSubmission(DEVX *X)
{
    HoldRequest(X);
    if (X->Submitting++ == 0) KeClearEvent(&X->Submitted);
}

/* Under Lock. The deadline has the resolution of the system clock. */
static LONGLONG ReadRetryRemaining(DEVX *X)
{
    return X->ReadRetryOwed ? X->ReadRetryDue - Uptime() : 0;
}

/* Under Lock. Successful completions defer to a DPC so an inline USB
 * completion cannot recurse. Failed submissions wait before retrying.
 */
static void ScheduleRead(DEVX *X, BOOLEAN retry)
{
    LARGE_INTEGER delay;
    LONGLONG remaining;
    if (retry) {
        X->ReadRetryDue = Uptime() + READ_RETRY_TIME;
        X->ReadRetryOwed = TRUE;
    }
    if (X->Stopping || !X->Powered || X->ReadHalted || X->RdIrp ||
        X->ReadScheduled || X->ResetRequested)
        return;
    if (X->Submitting) {
        X->ReadAgain = TRUE;
        return;
    }
    remaining = ReadRetryRemaining(X);
    if (remaining > 0) {
        delay.QuadPart = -remaining;
        KeSetTimer(&X->RetryTimer, delay, &X->ReadDpc);
    } else if (!KeInsertQueueDpc(&X->ReadDpc, NULL, NULL)) return;
    X->ReadTimed = remaining > 0;
    X->ReadScheduled = TRUE;
    HoldRequest(X);
}

/* Called under Lock, including after a lower-stack call completes inline. */
static void EndSubmission(DEVX *X)
{
    if (--X->Submitting == 0) {
        KeSetEvent(&X->Submitted, 0, FALSE);
        if (X->ReadAgain) {
            X->ReadAgain = FALSE;
            ScheduleRead(X, FALSE);
        }
    }
}

static void ArmTimer(DEVX *X)
{
    LARGE_INTEGER t;
    /* One system tick keeps click release and hold within the clock resolution. */
    t.QuadPart = -(LONGLONG)KeQueryTimeIncrement();
    HoldRequest(X);
    X->TimerOn = TRUE;
    KeSetTimer(&X->Timer, t, &X->Dpc);
}

static void EndGesture(DEVX *X);

static void ClearPenOwner(DEVX *X)
{
    X->PenOwnerInRange = X->PenOwnerRepeats = FALSE;
    X->PenOwnerFrameLen = 0;
}

static void ResetPenPartials(DEVX *X)
{
    int i;
    for (i = 0; i < X->Hid.ndigi; i++) X->PenPartial[i].Length = 0;
}

/* Under Lock. FALSE drops the frame whole, because the other function of the group has the
 * pointer. A device with touch disabled gives no output and so never takes it. */
static BOOLEAN GroupFrame(DEVX *X, const struct tw_frame *Frame)
{
    KIRQL irql;
    BOOLEAN taken;
    if (!X->Group.tag || !X->Enabled ||
        (Frame->app != TW_APP_PEN && Frame->app != TW_APP_TOUCHSCREEN)) return TRUE;
    KeAcquireSpinLock(&g_GroupLock, &irql);
    taken = (BOOLEAN)tg_frame(&X->Group, Frame->n != 0);
    KeReleaseSpinLock(&g_GroupLock, irql);
    return taken;
}

/* Under Lock. */
static void GroupRelease(DEVX *X)
{
    KIRQL irql;
    int result;
    X->GroupLifted = FALSE;
    if (!X->Group.tag) return;
    KeAcquireSpinLock(&g_GroupLock, &irql);
    result = tg_release(g_GroupMembers, &X->Group);
    KeReleaseSpinLock(&g_GroupLock, irql);
    if (result == TG_FORMED) Log(RDCH_LEVEL_NORMAL, X, "pen and touch group formed");
}

/* Under Lock, when this device's gesture is over. The drain that follows gives the pointer up. */
static void GroupLift(DEVX *X)
{
    if (X->GroupLifted || !X->Group.owns) return;
    X->GroupLifted = TRUE;
    X->GroupLiftMs = NowMs();
}

/* How long the other function waits for a HID class that does not read this one's last output. */
#define GROUP_DELIVERY_MS 1000

/* Under Lock, at the end of a drain. The pointer is given up once the class has all of this
 * device's output, so that the other function's cannot reach the system first. That includes the
 * end of a tap's click and of a gesture's keys, which the engine gives on a tick after the lift.
 * Output that is not read in time is dropped, but for the release it still owes. */
static void GroupDelivered(DEVX *X)
{
    if (!X->GroupLifted || !ReaderReady(X)) return;
    if (!tw_engine_busy(&X->Eng) && !X->Eng.buttons) {
        if (!X->Releases && !X->ReportPending && X->Qh == X->Qt) {
            GroupRelease(X);
            return;
        }
        if (NowMs() - X->GroupLiftMs >= GROUP_DELIVERY_MS) {
            ResetReports(X, FALSE);
            GroupRelease(X);
            return;
        }
    }
    if (!X->TimerOn) ArmTimer(X);
}

/* Under Lock, with the device started and in D0. */
static void GroupJoin(DEVX *X)
{
    KIRQL irql;
    int result;
    if (!X->Group.tag) return;
    KeAcquireSpinLock(&g_GroupLock, &irql);
    result = tg_join(&g_GroupMembers, &X->Group);
    KeReleaseSpinLock(&g_GroupLock, irql);
    if (result == TG_FORMED) Log(RDCH_LEVEL_NORMAL, X, "pen and touch group formed");
    else if (result == TG_MANY) Log(RDCH_LEVEL_NORMAL, X, "group not formed: more than one partner");
    else if (result == TG_ALONE) Log(RDCH_LEVEL_DIAG, X, "group not formed: no partner yet");
}

/* Under Lock. The other function runs alone from its next frame. */
static void GroupLeave(DEVX *X)
{
    KIRQL irql;
    if (!X->Group.tag) return;
    KeAcquireSpinLock(&g_GroupLock, &irql);
    tg_leave(&g_GroupMembers, &X->Group);
    KeReleaseSpinLock(&g_GroupLock, irql);
}

/* The silence after which a pen that repeats its report is taken to be gone. With the tip or a
 * button down the wait is long: a system can be late to read the pipe for more than 200 ms,
 * and a release then breaks a drag in two. */
#define PEN_GONE_MS         200
#define PEN_GONE_HELD_MS    2000

/* Under Lock. HID 1.11 section 7.2.4 allows silence at idle rate zero. */
static void ExpirePenOwner(DEVX *X, tw_u32 Now)
{
    tw_u32 limit = X->PenOwnerTip || X->Eng.buttons ? PEN_GONE_HELD_MS : PEN_GONE_MS;

    if (X->PenOwnerRepeats && Now - X->PenOwnerLastMs >= limit) {
        X->Eng.st.rawdown = 0;
        EndGesture(X);
        X->GestureOwner = 0;
        GroupLift(X);
    }
}

static void TickEngine(DEVX *X)
{
    tw_u32 now = NowMs();
    ExpirePenOwner(X, now);
    tw_engine_tick(&X->Eng, now);
    if ((X->PenOwnerRepeats || tw_engine_busy(&X->Eng)) && !X->TimerOn) ArmTimer(X);
}

/* Called under Lock, with a rundown reference held by the caller. */
static BOOLEAN CountReaderFailure(DEVX *X, NTSTATUS status, LIST_ENTRY *Reads)
{
    if (++X->ReadFailures >= READ_FAILURE_LIMIT) {
        HaltReader(X, Reads);
        /* A later disconnect takes the same locks and supersedes this halt. */
        Evidence(X, RDCH_STATE_STOPPED, RDCH_REASON_OTHER);
        X->HaltPending = TRUE;
        X->HaltStatus = status;
        KeSetEvent(&X->Work, 0, FALSE);
        return TRUE;
    }
    return FALSE;
}

static void RecordReadFailure(DEVX *X, NTSTATUS Status)
{
    if (!X->TransferSafe) return;
    X->Transfers[RDCH_SN_XFER_FAILURES / 4]++;
    X->Transfers[RDCH_SN_XFER_STATUS / 4] = Status;
}

static void ReaderFailure(DEVX *X, NTSTATUS status, LIST_ENTRY *Reads)
{
    RecordReadFailure(X, status);
    X->ReadCancels = 0;
    if (!CountReaderFailure(X, status, Reads)) ScheduleRead(X, TRUE);
}

static VOID NTAPI TimerDpc(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2)
{
    DEVX *X = (DEVX *)Ctx;
    KIRQL irql;
    (void)Dpc; (void)A1; (void)A2;
    KeAcquireSpinLock(&X->Lock, &irql);
    X->TimerOn = FALSE;
#ifndef RDCTOUCH_NT_CONTROL
    X->RestPause = FALSE;
#endif
    if (X->Capture.lease.value || X->Capture.write.value) {
        TickCapture(X, ConsoleEpoch(NULL));
        if (X->Capture.lease.value || X->Capture.write.value) ArmTimer(X);
    }
    if (ReaderReady(X)) TickEngine(X);
    KeReleaseSpinLock(&X->Lock, irql);
    Drain(X);
    ReleaseRequest(X);
}

static VOID NTAPI ReadDpc(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2)
{
    DEVX *X = (DEVX *)Ctx;
    KIRQL irql;
    PIRP irp = NULL;
    LONGLONG remaining;
    LIST_ENTRY reads;
    (void)Dpc; (void)A1; (void)A2;
    InitializeListHead(&reads);
    KeAcquireSpinLock(&X->Lock, &irql);
    remaining = ReadRetryRemaining(X);
    if (remaining <= 0) X->ReadRetryOwed = FALSE;
    X->ReadScheduled = X->ReadTimed = FALSE;
    if (!X->Stopping && X->Powered && !X->ReadHalted && !X->ReadGone && !X->ResetRequested) {
        if (remaining > 0) ScheduleRead(X, FALSE);
        else if (X->ResetNeeded) {
            X->ResetRequested = TRUE;
            KeSetEvent(&X->Work, 0, FALSE);
        } else if (X->Submitting) X->ReadAgain = TRUE;
        else {
            /* The DDK permits allocation at DISPATCH_LEVEL. Account for
             * failure before another CPU can schedule a new submission.
             */
            irp = IoAllocateIrp(X->Lower->StackSize, FALSE);
            if (!irp) ReaderFailure(X, STATUS_INSUFFICIENT_RESOURCES, &reads);
            else {
                PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
                RtlZeroMemory(&X->RdUrb, sizeof(X->RdUrb));
                UsbBuildInterruptOrBulkTransferRequest(&X->RdUrb,
                    sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER), X->In, X->RdBuf,
                    NULL, X->ReadLen, USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK, NULL);
                sp->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
                sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
                sp->Parameters.Others.Argument1 = &X->RdUrb;
                SetTouchCompletion(X, irp, ReadDone, X);
                X->RdIrp = irp;
                KeClearEvent(&X->ReadIdle);
                HoldRequest(X);         /* interrupt completion */
                BeginSubmission(X);    /* dispatch, including inline completion */
            }
        }
    }
    KeReleaseSpinLock(&X->Lock, irql);
    if (irp) {
        IoCallDriver(X->Lower, irp);
        KeAcquireSpinLock(&X->Lock, &irql);
        EndSubmission(X);
        KeReleaseSpinLock(&X->Lock, irql);
        ReleaseRequest(X);
    }
    CompleteDisconnectedReads(X, &reads);
    ReleaseRequest(X);
}

/* Under Lock. Suppression and overflow both discard a frame as a unit. */
static void QueueNative(DEVX *X, const UCHAR *Report, ULONG Bytes, int Collection,
                        ULONGLONG Number, BOOLEAN Continuation, BOOLEAN Empty)
{
    ULONG slot;
    if (Collection >= 0 && X->DroppedFrame[Collection] == Number) return;
    if (!NativeAllowed(X, Collection)) {
        X->DroppedFrame[Collection] = Number;
        return;
    }
    if (Continuation && Empty) {
        for (slot = X->Qt; slot != X->Qh; slot = (slot + 1) % QLEN) {
            if (X->NativeEntry[slot].Collection != Collection ||
                X->NativeEntry[slot].Frame != Number) continue;
            /* Overflow must see the complete release as one frame. */
            X->NativeEntry[slot].Empty = TRUE;
        }
    }
    if ((X->Qh + 1) % QLEN == X->Qt && !MakeNativeRoom(X, Collection, Number, Empty)) return;
    slot = ReserveReport(X);
    RtlCopyMemory(X->NativeQ + slot * X->ReportLen, Report, Bytes);
    X->NativeEntry[slot].Length = (USHORT)Bytes;
    X->NativeEntry[slot].Collection = (signed char)Collection;
    X->NativeEntry[slot].Frame = Number;
    X->NativeEntry[slot].Empty = Empty;
}

/* Under Lock, queue the outgoing owner's release ahead of the new input. */
static void EndGesture(DEVX *X)
{
    const struct tw_digi *owner = &X->Hid.d[X->GestureOwner - 1];
    if (owner->app == TW_APP_MOUSE && owner->rel && X->Eng.buttons) {
        struct tw_out release = {0};
        release.flags = TW_OUT_REL;
        /* The engine reset publishes button changes on the absolute report. */
        X->Eng.buttons = 0;
        Emit(X, &release);
    }
    tw_engine_reset(&X->Eng);
    ClearPenOwner(X);
}

/* The previous complete frame follows the USB buffer. */
static void TrackPenOwner(DEVX *X, BOOLEAN Tip, const UCHAR *Report, ULONG Bytes, tw_u32 Now)
{
    UCHAR *previous = X->RdBuf + X->ReadLen;
    ULONG i;

    if (X->PenOwnerTip != Tip) {
        X->PenOwnerRepeats = FALSE;
        X->PenOwnerFrameLen = 0;
    }
    if (!X->PenOwnerRepeats && Bytes && X->PenOwnerFrameLen == Bytes) {
        for (i = 0; i < Bytes && previous[i] == Report[i]; i++) ;
        X->PenOwnerRepeats = i == Bytes;
    }
    RtlCopyMemory(previous, Report, Bytes);
    X->PenOwnerFrameLen = Bytes;
    X->PenOwnerInRange = TRUE;
    X->PenOwnerTip = Tip;
    X->PenOwnerLastMs = Now;
}

#ifdef RDCTOUCH_NT_CONTROL
#include "rdchsession.h"
static ULONG ConsoleSession(void)
{
    /* Record 0013, section 3.1. The 2000 DDK predates ActiveConsoleId. */
    if (SharedUserData->NtMajorVersion > 5 ||
        (SharedUserData->NtMajorVersion == 5 && SharedUserData->NtMinorVersion >= 1))
        return *(volatile ULONG *)((PUCHAR)SharedUserData + 0x2d8);
    return 0;
}
#endif

#ifdef RDCTOUCH_NT_CONTROL
static NTSTATUS NTAPI ConsoleSessionEvent(PVOID Session, PVOID Object, ULONG Event, PVOID Context,
                                         PVOID Payload, ULONG Length)
{
    KIRQL old;

    (void)Object;
    (void)Context;
    if (SessionAffectsConsole(Session, Event, Payload, Length, ConsoleSession())) {
        KeAcquireSpinLock(&g_ConsoleLock, &old);
        g_ConsoleEpoch = NextConsoleEpoch(g_ConsoleEpoch);
        KeReleaseSpinLock(&g_ConsoleLock, old);
    }
    return STATUS_SUCCESS;
}
#endif

#ifdef RDCTOUCH_NT_CONTROL
/* Called at initialization and under the control gate on retry. */
static BOOLEAN ConsoleNotificationsArmed(void)
{
    KIRQL old;

    if (SharedUserData->NtMajorVersion < 6 ||
        (SharedUserData->NtMajorVersion == 6 && SharedUserData->NtMinorVersion < 1) ||
        SessionRegistration)
        return TRUE;
    if (!RegisterSessionNotifications(g_Driver, ConsoleSessionEvent)) return FALSE;
    KeAcquireSpinLock(&g_ConsoleLock, &old);
    g_ConsoleEpoch = NextConsoleEpoch(g_ConsoleEpoch);
    KeReleaseSpinLock(&g_ConsoleLock, old);
    return TRUE;
}
#endif

static ULONG ConsoleEpoch(ULONG *Session)
{
#ifdef RDCTOUCH_NT_CONTROL
    KIRQL old;
    ULONG epoch, session;

    KeAcquireSpinLock(&g_ConsoleLock, &old);
    session = ConsoleSession();
    if (session != g_ConsoleSession) {
        g_ConsoleSession = session;
        g_ConsoleEpoch = NextConsoleEpoch(g_ConsoleEpoch);
    }
    epoch = g_ConsoleEpoch;
    KeReleaseSpinLock(&g_ConsoleLock, old);
    if (Session) *Session = session;
    return epoch;
#else
    if (Session) *Session = 0;
    return 1;
#endif
}

/* Under Lock, with a report of the length its descriptor gives. TRUE takes it: the engine, the
 * log and the captured reports never see what may be a key. */
static BOOLEAN PassInput(DEVX *X, const UCHAR *R, ULONG N)
{
    if (!X->Pass) return FALSE;
    PassSession(X);
    if (tp_queue_put(&X->Pass->Queue, &X->Pass->Map, R, N) < 0) return FALSE;
    if (X->TransferSafe) X->Transfers[RDCH_SN_XFER_DELIVERED / 4]++;
    return TRUE;
}

/* Under Lock, with a frame this session gets, before the engine has it. */
static void LiveFrame(DEVX *X, const struct tw_frame *F)
{
    if (X->Enabled && RDCH_LIVE_ON(&rdch_live)) tw_live_frame(&X->LiveTouch, F, NowMs());
}

static void Input(DEVX *X, const UCHAR *R, ULONG N)
{
    KIRQL irql;
    struct tw_frame f;
    BOOLEAN frame, continuation = FALSE, pen = FALSE, penDown = FALSE;
    int collection;
    ULONGLONG number = 0;
    ULONG prefix = X->Hid.anyid ? 1 : 0;
    USHORT bits = N ? X->ReportBits[REPORT_INPUT][prefix ? R[0] : 0] : 0;
    ULONG expected = (bits + 7UL) / 8 + prefix;
    const UCHAR *penFrame = R;
    ULONG penBytes = expected, epoch, frameEpoch, reports = 1;
    KeAcquireSpinLock(&X->Lock, &irql);
    if (!ReaderAcceptsInput(X)) {
        KeReleaseSpinLock(&X->Lock, irql);
        return;
    }
    if (X->TransferSafe) {
        X->Transfers[RDCH_SN_XFER_COMPLETED / 4]++;
        if (N > X->Transfers[RDCH_SN_XFER_LONGEST / 4])
            X->Transfers[RDCH_SN_XFER_LONGEST / 4] = N;
    }
    /* A panel's report is this driver's own, whatever its reads hold. */
    if (!bits || N != expected || (N > X->ReadLen && !X->Panel)) {
        BOOLEAN log = X->Native && !X->BadNativeLogged;
        if (X->TransferSafe) {
            ULONG drop = !bits && N ? RDCH_SN_XFER_UNKNOWN_ID :
                N < expected || !N ? RDCH_SN_XFER_SHORT : RDCH_SN_XFER_LONG;
            X->Transfers[drop / 4]++;
        }
        if (log) X->BadNativeLogged = TRUE;
        if (!X->Native) {
            X->ToolUp = 0;
            X->BrokenCaptureFrame = (1UL << X->Hid.ndigi) - 1;
        }
        KeReleaseSpinLock(&X->Lock, irql);
        if (log) Log(RDCH_LEVEL_NORMAL, X, "dropped native input with invalid report ID or length");
        return;
    }
    if (PassInput(X, R, N)) goto drain;
    collection = tw_hid_collection(&X->Hid, R[0]);
    epoch = ConsoleEpoch(NULL);
    TickCapture(X, epoch);
    if (X->ToolEpoch != epoch) {
        X->ToolEpoch = epoch;
        X->ToolUp = 0;
    }
    if (!X->Capture.lease.value && N == X->CaptureLength && (!prefix || R[0] == X->CaptureId)) {
        KIRQL diagIrql;
        KeAcquireSpinLock(&g_DiagLock, &diagIrql);
        if (g_Head.level == RDCH_LEVEL_DIAG) {
            if (X->CaptureEpoch != g_CaptureEpoch) {
                X->CaptureEpoch = g_CaptureEpoch;
                X->CaptureNext = X->CaptureCount = 0;
            }
            rdch_sn_report_write(X->Captured[X->CaptureNext], SNAP_RECORD_SIZE, R, N, 0);
            X->CaptureNext = (X->CaptureNext + 1) % RDCH_SN_REPORT_COUNT;
            if (X->CaptureCount < RDCH_SN_REPORT_COUNT) X->CaptureCount++;
        }
        KeReleaseSpinLock(&g_DiagLock, diagIrql);
    }
    if (collection >= 0) {
        const struct tw_digi *d = &X->Hid.d[collection];
        tw_s32 count = tw_hid_get(R + prefix, expected - prefix, &d->count);
        unsigned orphan = X->OrphanPackets[collection];
        X->ToolUp &= ~(1UL << collection);
        if (d->count.off >= 0 && count == 0 && orphan) {
            X->OrphanPackets[collection] = orphan > d->nslots ? orphan - d->nslots : 0;
            goto drain;
        }
        X->OrphanPackets[collection] = 0;
        /* A positive count replaces the partial frame even before it fills. */
        continuation = X->Hid.partial[collection].expect && count == 0;
        if (!continuation) X->BrokenCaptureFrame &= ~(1UL << collection);
        /* Each earlier report in an unfinished frame filled every packet slot. */
        if (continuation && !X->Native && d->nslots)
            reports += X->Hid.partial[collection].got / d->nslots;
        pen = d->app == TW_APP_PEN;
        if (X->PenPartial[collection].Data && !X->Native &&
            !(X->WaitForUp & (1UL << collection)) &&
            !(pen && X->Capture.lease.value && X->Capture.lease.kind == RDCH_ST_KIND_PEN)) {
            penFrame = X->PenPartial[collection].Data;
            penBytes = continuation ? X->PenPartial[collection].Length : 0;
            /* A continuation after reset cannot supply the missing prefix. */
            if (!continuation || penBytes) {
                RtlCopyMemory(X->PenPartial[collection].Data + penBytes, R, expected);
                penBytes += expected;
            }
            X->PenPartial[collection].Length = penBytes;
        }
        if (X->Native) {
            if (!continuation) ++X->NativeFrame[collection];
            number = X->NativeFrame[collection];
            if (pen)
                penDown = NativePenDown(&X->Hid, collection, R, expected, continuation,
                                        &X->InputPenDown, &X->NativeFrameTip);
        }
    }
    frame = tw_hid_input_epoch(&X->Hid, R, expected, &f, epoch, &frameEpoch);
    if (X->Native && frame && collection >= 0 && X->Enabled) {
        ULONG bit = 1UL << collection;
        X->NativeActivityEpoch[collection] = frameEpoch;
        if (f.n) X->NativeContact |= bit;
        else X->NativeContact &= ~bit;
        X->NativePenTip = (X->NativePenTip & ~bit) | (X->NativeFrameTip & bit);
        if (frameEpoch == epoch) LiveFrame(X, &f);
    }
    if (X->Native)
        QueueNative(X, R, expected, collection, number, continuation,
                    frame && (pen ? !penDown : NativeEmpty(&f)));
    if (!X->Native && frame && (f.app == TW_APP_TOUCHSCREEN || f.app == TW_APP_PEN)) {
        ULONG bit = 1UL << collection;
        unsigned kind = pen ? RDCH_ST_KIND_PEN : RDCH_ST_KIND_SCREEN;
        unsigned flags = 0;
        if (f.physical_flags & TW_CF_TIP) flags |= RDCH_CAP_DOWN;
        if (f.physical_flags & TW_CF_RANGE) flags |= RDCH_CAP_IN_RANGE;
        if (f.physical_flags & TW_CF_ERASER) flags |= RDCH_CAP_WRONG_TOOL;
        if (f.physical_contacts > 1) flags |= RDCH_CAP_MULTIPLE;
        if (!frameEpoch || (X->BrokenCaptureFrame & bit) || (f.physical_flags & TW_CF_NOCONF))
            flags |= RDCH_CAP_DISCONTINUITY;
        if (rdch_cap_valid_lift(flags)) {
            X->ToolUp |= bit;
            X->ToolDown &= ~bit;
        } else X->ToolDown |= bit;
        if (X->Capture.lease.value && X->Capture.lease.kind == kind) {
            /* A lift seen here ends what an earlier capture left down. */
            if (rdch_cap_valid_lift(flags)) X->WaitForUp &= ~bit;
            rdch_cap_sample(&X->Capture, f.n ? f.c[0].x : 0, f.n ? f.c[0].y : 0, flags);
            goto drain;
        }
        if (X->WaitForUp & bit) {
            if (rdch_cap_valid_lift(flags)) X->WaitForUp &= ~bit;
            goto drain;
        }
    }
    if (DiagnosticsEnabled() && collection >= 0 && X->Hid.d[collection].app != TW_APP_MOUSE) {
        char line[80];
        if (frame && !X->Native)
            tw_fmt(line, sizeof(line), "touch report contacts=%u buttons=%u",
                   (ULONG)f.n, (ULONG)f.buttons);
        else
            tw_fmt(line, sizeof(line), "touch report bytes=%u", expected);
        Log(RDCH_LEVEL_DIAG, X, line);
    }
    if (frame && !X->Native) {
        BOOLEAN active = f.n || f.buttons || f.dx || f.dy || f.wheel;
        tw_u32 now = NowMs();
        ExpirePenOwner(X, now);
        if (!GroupFrame(X, &f)) goto drain;
        if (frameEpoch == epoch) LiveFrame(X, &f);
        if (f.app == TW_APP_MOUSE && !f.rel) {
            USHORT x = f.c[0].x, y = f.c[0].y;
            active = f.buttons || f.wheel ||
                (X->MousePosition[collection].Valid &&
                 (X->MousePosition[collection].X != x || X->MousePosition[collection].Y != y));
            X->MousePosition[collection].X = x;
            X->MousePosition[collection].Y = y;
            X->MousePosition[collection].Valid = TRUE;
        }
        /* Keep the pen owner's proximity even when pen hold uses touch gestures. */
        if (X->GestureOwner == collection + 1 ||
            (active && !(f.app == TW_APP_TOUCHSCREEN && X->PenOwnerInRange))) {
            if (X->GestureOwner != collection + 1) {
                if (X->GestureOwner) EndGesture(X);
                X->GestureOwner = collection + 1;
            }
            if (f.app == TW_APP_PEN && f.n)
                TrackPenOwner(X, (f.c[0].flags & TW_CF_TIP) != 0, penFrame, penBytes, now);
            else
                ClearPenOwner(X);
            if (X->Enabled) {
                X->ActivityEpoch = frameEpoch;
                if (!X->Native && X->TransferSafe)
                    X->Transfers[RDCH_SN_XFER_DELIVERED / 4] += reports;
            }
            if (RDCH_LIVE_ON(&rdch_live)) tw_live_tool(&X->LiveTouch, f.app, f.n || active);
            tw_engine_frame(&X->Eng, &f, now);
            if (X->Powered && (X->PenOwnerRepeats || tw_engine_busy(&X->Eng)) &&
                !X->TimerOn) ArmTimer(X);
        }
        if (X->Group.tag && f.app != TW_APP_MOUSE) {
            if (f.n) X->GroupLifted = FALSE;
            else GroupLift(X);
        }
    }
drain:
    KeReleaseSpinLock(&X->Lock, irql);
    Drain(X);
}

/* ---------------------------------------------------------------- vendor packet panels */
static NTSTATUS NTAPI AckDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Ctx);
#define ACK_TIMEOUT 20000000LL          /* 2 s, in 100 ns units */

/* Under Lock. A panel that misses an acknowledgement may send nothing more, and a stalled OUT
 * pipe stays halted, so the worker resets the pipes and starts the panel again. While the gate
 * is closed the need stays noted: PowerDone acts on it if the device keeps its power. */
static void AckMissed(DEVX *X)
{
    BOOLEAN ready = ReaderReady(X);
    X->AcksOwed = 0;
    if (X->Stopping) return;
    X->ResetNeeded = TRUE;
    if (!ready) return;
    X->ResetRequested = TRUE;
    KeSetEvent(&X->Work, 0, FALSE);
}

static void AckFailed(DEVX *X, ULONG Count)
{
    X->AckFailures += Count;
    Log(RDCH_LEVEL_DIAG, X, "panel acknowledgement failed");
    AckMissed(X);
}

/* Under Lock. Section 8.1 item 5: one acknowledgement is in flight and each other one owed
 * waits for it. PumpAcks submits the IRP returned, if any. */
static PIRP NextAck(DEVX *X)
{
    PIO_STACK_LOCATION sp;
    PURB urb;
    PIRP irp;
    if (X->AcksOwed && !ReaderReady(X)) AckMissed(X);
    if (!X->AcksOwed || X->AckIrp) return NULL;
    irp = IoAllocateIrp(X->Lower->StackSize, FALSE);
    if (!irp) {
        AckFailed(X, X->AcksOwed);
        return NULL;
    }
    X->AcksOwed--;
    sp = IoGetNextIrpStackLocation(irp);
    urb = &X->Panel->AckUrb;
    RtlCopyMemory(X->Panel->Ack, tv_nexio_ack, sizeof(tv_nexio_ack));
    RtlZeroMemory(urb, sizeof(*urb));
    UsbBuildInterruptOrBulkTransferRequest(urb, sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER),
        X->Out, X->Panel->Ack, NULL, sizeof(X->Panel->Ack), USBD_TRANSFER_DIRECTION_OUT, NULL);
    sp->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    sp->Parameters.Others.Argument1 = urb;
    SetTouchCompletion(X, irp, AckDone, X);
    X->AckIrp = irp;
    X->AckStarted = Uptime();
    X->AckExpired = FALSE;
    /* A panel that never takes it leaves the transfer pending: the worker has a deadline. */
    if (!X->AckWatch) {
        X->AckWatch = TRUE;
        KeSetEvent(&X->Work, 0, FALSE);
    }
    KeClearEvent(&X->AckIdle);
    HoldRequest(X);         /* completion */
    BeginSubmission(X);     /* dispatch */
    return irp;
}

/* Under Lock. While the gate is closed QuiesceUsb cancels the acknowledgement instead. */
static BOOLEAN AckWaits(const DEVX *X)
{
    return X->AckIrp && ReaderReady(X) && !X->ResetRequested;
}

/* From a completion, whose reference keeps the extension. One caller at a time submits, so a
 * lower stack that completes inline returns here and does not nest: the completion finds the
 * pump busy, and the loop sends what it left owed. */
static void PumpAcks(DEVX *X)
{
    KIRQL irql;
    PIRP irp;
    KeAcquireSpinLock(&X->Lock, &irql);
    if (!X->AckPump) {
        X->AckPump = TRUE;
        while ((irp = NextAck(X)) != NULL) {
            KeReleaseSpinLock(&X->Lock, irql);
            IoCallDriver(X->Lower, irp);
            KeAcquireSpinLock(&X->Lock, &irql);
            EndSubmission(X);
            KeReleaseSpinLock(&X->Lock, irql);
            ReleaseRequest(X);
            KeAcquireSpinLock(&X->Lock, &irql);
        }
        X->AckPump = FALSE;
    }
    KeReleaseSpinLock(&X->Lock, irql);
}

static NTSTATUS NTAPI AckDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Ctx)
{
    DEVX *X = (DEVX *)Ctx;
    BOOLEAN canceling;
    KIRQL irql;
    (void)D;
    KeAcquireSpinLock(&X->Lock, &irql);
    canceling = X->AckCancel == Irp;
    X->AckIrp = NULL;
    if (!canceling && !X->AckExpired &&
        (!NT_SUCCESS(Irp->IoStatus.Status) ||
         !UrbSucceeded(X->Panel->AckUrb.UrbHeader.Status))) AckFailed(X, 1);
    KeSetEvent(&X->AckIdle, 0, FALSE);
    KeReleaseSpinLock(&X->Lock, irql);
    /* The worker owns the IRP while it may call IoCancelIrp. */
    if (!canceling) IoFreeIrp(Irp);
    PumpAcks(X);
    ReleaseRequest(X);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* One read of a Wacom tablet: a decoded frame, or a report of its mouse mode, as a report of
 * the presented descriptor. */
static void TabletInput(DEVX *X, const UCHAR *Data, ULONG Bytes)
{
    PANEL *p = X->Panel;
    struct tw_frame mouse;
    KIRQL irql;
    int kind, n = 0;
    if (Bytes > X->ReadLen) p->Twc.dropped++;
    else {
        kind = twc_input(&p->Twc, Data, Bytes, &p->Decoded);
        if (kind == TWC_MOUSE) {
            if (tw_hid_input(&p->Device, Data, Bytes, &mouse) && mouse.app == TW_APP_MOUSE) {
                n = twc_mouse_report(&mouse, p->TwcReport);
            }
        } else if (kind == TWC_PEN || kind == TWC_TOUCH)
            n = twc_report(&p->Twc, kind, &p->Decoded, X->Native, p->TwcReport);
    }
    if (n) Input(X, p->TwcReport, n);
    KeAcquireSpinLock(&X->Lock, &irql);
    X->PanelPackets = p->Twc.packets;
    X->PanelDropped = p->Twc.dropped;
    KeReleaseSpinLock(&X->Lock, irql);
}

/* One read of a panel, from ReadDone: only one read is in flight. */
static void PanelInput(DEVX *X, const UCHAR *Data, ULONG Bytes)
{
    PANEL *p = X->Panel;
    struct tw_frame lift;
    tw_u32 lost = p->State.lost;
    BOOLEAN ack;
    KIRQL irql;
    int i, n = 0;
    if (p->Model) {
        TabletInput(X, Data, Bytes);
        return;
    }
    if (Bytes > X->ReadLen) p->State.dropped++;
    else n = tv_input(&p->State, Data, Bytes, p->Frames, NULL, PANEL_FRAMES);
    for (i = 0; i < n; i++) {
        tb_panel_report(&p->Last, &p->Frames[i], p->Report);
        Input(X, p->Report, sizeof(p->Report));
    }
    /* Frames beyond the room of one read end in the decoder's last state. */
    if (p->State.lost != lost && !p->State.touch) {
        RtlZeroMemory(&lift, sizeof(lift));
        tb_panel_report(&p->Last, &lift, p->Report);
        Input(X, p->Report, sizeof(p->Report));
    }
    KeAcquireSpinLock(&X->Lock, &irql);
    X->PanelPackets = p->State.packets;
    X->PanelDropped = p->State.dropped;
    X->PanelLost = p->State.lost;
    ack = p->State.ack != 0;
    p->State.ack = 0;
    if (ack) X->AcksOwed++;
    KeReleaseSpinLock(&X->Lock, irql);
    if (ack) PumpAcks(X);
}

/* Under Lock, before the first read after a recovery. A lifted panel may send nothing more, so
 * a contact given to the HID class in native mode is ended here; translated input is ended by
 * ResetReports. A second lift is harmless. */
static void ReleasePanel(DEVX *X)
{
    struct tw_frame lift;
    UCHAR report[TB_PANEL_BYTES];
    if (!X->Panel || !X->Native) return;
    if (X->Panel->Model) {
        /* The pen or touch is collection 0 of the presented descriptor, the mouse 1. A
         * frame may be queued, taken or dropped by a suspend, so whatever was ever down is
         * released: a second lift is harmless. */
        int n = twc_release(&X->Panel->Twc, X->Panel->TwcLift);
        if (n) QueueNative(X, X->Panel->TwcLift, n, 0, ++X->NativeFrame[0], FALSE, TRUE);
        if (X->Panel->Twc.moused) {
            UCHAR up[TWC_MOUSE_BYTES] = { TWC_ID_MOUSE };
            QueueNative(X, up, sizeof(up), 1, ++X->NativeFrame[1], FALSE, TRUE);
        }
        return;
    }
    if (!(X->NativeDown & 1) && X->Qh == X->Qt) return;
    RtlZeroMemory(&lift, sizeof(lift));
    tb_panel_report(&X->Panel->Last, &lift, report);
    QueueNative(X, report, sizeof(report), 0, ++X->NativeFrame[0], FALSE, TRUE);
}

/* The read and the start program are quiet: forget a partial packet, keep the counts. */
static void ResetPanel(DEVX *X)
{
    PANEL *p = X->Panel;
    tw_u32 packets, dropped, lost;
    if (!p) return;
    if (p->Model) {
        twc_reset(&p->Twc);
        return;
    }
    packets = p->State.packets;
    dropped = p->State.dropped;
    lost = p->State.lost;
    tv_reset(&p->State, p->Family);
    p->State.packets = packets;
    p->State.dropped = dropped;
    p->State.lost = lost;
}

/* Under Lock, including when Stop needs to decide whether to unconfigure. */
static BOOLEAN ReaderDisconnected(DEVX *X, LIST_ENTRY *Reads)
{
    if (X->ReadGone) return FALSE;
    X->ReadGone = TRUE;
    rdch_cap_stop(&X->Capture);
    HaltReader(X, Reads);
    EvidenceStopped(X, TRUE);
    return TRUE;
}

static void LogReaderDisconnect(DEVX *X, ULONG Status)
{
    char line[64];
    tw_fmt(line, sizeof(line), "interrupt reader stopped: device gone (%x)", Status);
    Log(RDCH_LEVEL_NORMAL, X, line);
}

static NTSTATUS NTAPI ReadDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Ctx)
{
    DEVX *X = (DEVX *)Ctx;
    ULONG n = X->RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength;
    NTSTATUS st = Irp->IoStatus.Status;
    USBD_STATUS usb = X->RdUrb.UrbHeader.Status;
    enum { READ_GONE, READ_CANCELLED, READ_SUCCESS, READ_PIPE_ERROR, READ_OTHER } result;
    BOOLEAN canceling, disconnected = FALSE;
    ULONG disconnectStatus = (ULONG)st;
    LIST_ENTRY reads;
    KIRQL irql;
    (void)D;
    InitializeListHead(&reads);
    KeAcquireSpinLock(&X->Lock, &irql);
    canceling = X->CancelIrp == Irp;
    if (DeviceGone(st, usb)) result = READ_GONE;
    /* The worker's cancellation status can accompany a real pipe error. */
    else if (UrbCancelled(usb) || (st == STATUS_CANCELLED && (!canceling || USBD_SUCCESS(usb))))
        result = READ_CANCELLED;
    else if (!USBD_SUCCESS(usb)) result = READ_PIPE_ERROR;
    else if (NT_SUCCESS(st)) result = READ_SUCCESS;
    else result = READ_OTHER;
    if (result == READ_SUCCESS) {
        KeReleaseSpinLock(&X->Lock, irql);
        if (X->Panel) PanelInput(X, X->RdBuf, n);
        else Input(X, X->RdBuf, n);
        KeAcquireSpinLock(&X->Lock, &irql);
        canceling = X->CancelIrp == Irp;
    }
    X->RdIrp = NULL;
    KeSetEvent(&X->ReadIdle, 0, FALSE);
    /* Closing admission cannot clear a halt on the pipe. */
    if (!X->Stopping && result == READ_PIPE_ERROR)
        X->ResetNeeded = TRUE;
    if (result == READ_GONE) {
        if (ReaderAcceptsInput(X))
            RecordReadFailure(X, NT_SUCCESS(st) ? STATUS_DEVICE_NOT_CONNECTED : st);
        disconnected = ReaderDisconnected(X, &reads);
        if (!DeviceGone(st, USBD_STATUS_SUCCESS)) disconnectStatus = (ULONG)usb;
    } else if (result == READ_SUCCESS && ReaderAcceptsInput(X)) {
        X->ReadFailures = X->ReadCancels = 0;
        if (!canceling) ScheduleRead(X, !n || n > X->ReadLen);
    } else if (result != READ_SUCCESS && !canceling && !X->Stopping && !X->ReadHalted &&
               !X->ReadGone && !X->ResetRequested) {
        if (result == READ_CANCELLED) {
            RecordReadFailure(X, STATUS_CANCELLED);
            if (++X->ReadCancels >= READ_FAILURE_LIMIT) {
                X->ReadFailures++;
                disconnected = TRUE;
                if (st != STATUS_CANCELLED) disconnectStatus = (ULONG)usb;
            } else if (!CountReaderFailure(X, STATUS_CANCELLED, &reads)) ScheduleRead(X, TRUE);
        } else {
            ReaderFailure(X, NT_SUCCESS(st) ? STATUS_DEVICE_DATA_ERROR : st, &reads);
        }
    }
    if (disconnected && result != READ_GONE) {
        HaltReader(X, &reads);
        EvidenceStopped(X, TRUE);
    }
    KeReleaseSpinLock(&X->Lock, irql);
    /* The worker owns a read IRP while it may call IoCancelIrp. */
    if (!canceling) IoFreeIrp(Irp);
    if (disconnected) LogReaderDisconnect(X, disconnectStatus);
    CompleteDisconnectedReads(X, &reads);
    ReleaseRequest(X);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* At PASSIVE_LEVEL with the submission gate closed. Only the worker
 * cancels the published read, so completion cannot free it under IoCancelIrp.
 */
static void QuiesceUsb(DEVX *X)
{
    KIRQL irql;
    PIRP irp;
    KeWaitForSingleObject(&X->Submitted, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&X->Lock, &irql);
    irp = X->CancelIrp = X->RdIrp;
    KeReleaseSpinLock(&X->Lock, irql);
    if (irp) {
        IoCancelIrp(irp);
        KeWaitForSingleObject(&X->ReadIdle, Executive, KernelMode, FALSE, NULL);
        KeAcquireSpinLock(&X->Lock, &irql);
        X->CancelIrp = NULL;
        KeReleaseSpinLock(&X->Lock, irql);
        IoFreeIrp(irp);
    }
    if (!X->Panel) return;
    /* The closed gate stops a new acknowledgement as it does a new read. None owed here is
     * sent once the gate opens again. */
    KeAcquireSpinLock(&X->Lock, &irql);
    irp = X->AckCancel = X->AckIrp;
    if (irp || X->AcksOwed) AckMissed(X);
    KeReleaseSpinLock(&X->Lock, irql);
    if (!irp) return;
    IoCancelIrp(irp);
    KeWaitForSingleObject(&X->AckIdle, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&X->Lock, &irql);
    X->AckCancel = NULL;
    KeReleaseSpinLock(&X->Lock, irql);
    IoFreeIrp(irp);
}

/* The interrupt read has completed and no new one can post during reset.
 * usbdi.h calls the WDM 1.0 reset-and-clear-stall URB RESET_PIPE.
 */
static NTSTATUS ResetPipe(DEVX *X, USBD_PIPE_HANDLE Pipe, ULONG Ms, BOOLEAN Recovery)
{
    struct _URB_PIPE_REQUEST u;
    RtlZeroMemory(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = URB_FUNCTION_RESET_PIPE;
    u.PipeHandle = Pipe;
    return SubmitSync(X, (PURB)&u, Ms, Recovery);
}

/* ---------------------------------------------------------------- start programs */
/* Record 0030 section 4.4: the profile's start program runs in tb_run over the class
 * request helper. The default HID program is release 1's ProgramInput step for step:
 * the Device Mode feature with one retry 75 ms later, the selective reporting feature
 * and SET_IDLE(0), replayed at recovery, then at start only the Contact Count Maximum.
 */
struct start_io {
    DEVX *X;
    BOOLEAN Recovery, ModePhase, ModeTried, ModeOk, MaxcTried;
    UCHAR ModeTries;
    NTSTATUS Stopped, ModeStatus, MaxcStatus;
    ULONG ModeStart, ModeEnd, ReplyBytes;
    USHORT ModeValue, MaxcValue;
    UCHAR *Reply;
};

/* The status of a step from its request's own statuses. A closed recovery ends the program. */
static int StepStatus(struct start_io *s, NTSTATUS Status, USBD_STATUS Usb)
{
    if (Status == STATUS_DEVICE_NOT_CONNECTED ||
        (s->Recovery && Status == STATUS_DEVICE_NOT_READY && !RecoveryOpen(s->X))) {
        s->Stopped = Status;
        return TB_IO_GONE;
    }
    if (NT_SUCCESS(Status)) return TB_IO_OK;
    if (Usb == USBD_STATUS_STALL_PID || Usb == USBD_STATUS_ENDPOINT_HALTED) return TB_IO_STALL;
    return UrbCancelled(Usb) ? TB_IO_TIMEOUT : TB_IO_ERROR;
}

/* A panel's vendor requests, and its CLEAR_FEATURE of the endpoint halt (USB 2.0 section
 * 9.4.1), which goes as a pipe reset so that both ends agree on the data toggle. */
static int PanelControl(struct start_io *s, UCHAR Type, UCHAR Request, USHORT Value, USHORT Index,
                        UCHAR *Data, USHORT Length, ULONG Ms, tw_u32 *Done)
{
    static const USHORT functions[] = { URB_FUNCTION_VENDOR_DEVICE, URB_FUNCTION_VENDOR_INTERFACE,
                                        URB_FUNCTION_VENDOR_ENDPOINT };
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST u;
    DEVX *X = s->X;
    BOOLEAN in = (Type & 0x80) != 0;
    unsigned recipient = Type & 0x1F;
    UCHAR *buf;
    NTSTATUS st;
    int step;
    if (Type == 0x02 && Request == 0x01)
        return Value || Length || Index != X->Endpoint ? TB_IO_ERROR :
            StepStatus(s, ResetPipe(X, X->In, Ms, s->Recovery), USBD_STATUS_SUCCESS);
    if ((Type & 0x60) != 0x40 || recipient >= RTL_NUMBER_OF(functions) ||
        (recipient == 1 && Index != X->Iface)) return TB_IO_ERROR;
    buf = ExAllocatePool(NonPagedPool, Length ? Length : 1);
    if (!buf) return TB_IO_ERROR;
    RtlZeroMemory(buf, Length ? Length : 1);
    if (!in) RtlCopyMemory(buf, Data, Length);
    RtlZeroMemory(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = functions[recipient];
    u.TransferFlags = (in ? USBD_TRANSFER_DIRECTION_IN : USBD_TRANSFER_DIRECTION_OUT) | USBD_SHORT_TRANSFER_OK;
    u.TransferBuffer = buf;
    u.TransferBufferLength = Length;
    u.Request = Request;
    u.Value = Value;
    u.Index = Index;
    st = SubmitSync(X, (PURB)&u, Ms, s->Recovery);
    step = StepStatus(s, st, u.Hdr.Status);
    if (step == TB_IO_OK && u.TransferBufferLength > Length) step = TB_IO_ERROR;
    if (step == TB_IO_OK) {
        if (in) RtlCopyMemory(Data, buf, u.TransferBufferLength);
        *Done = u.TransferBufferLength;
    }
    ExFreePool(buf);
    return step;
}

static int StartBulk(void *Ctx, int In, tw_u8 *Data, tw_u32 Length, tw_u16 TimeoutMs, tw_u32 *Done)
{
    struct start_io *s = (struct start_io *)Ctx;
    DEVX *X = s->X;
    struct _URB_BULK_OR_INTERRUPT_TRANSFER u;
    NTSTATUS st;
    int step;
    *Done = 0;
    if (!X->Out) return TB_IO_ERROR;
    RtlZeroMemory(&u, sizeof(u));
    UsbBuildInterruptOrBulkTransferRequest((PURB)&u, sizeof(u), In ? X->In : X->Out, Data, NULL, Length,
        (In ? USBD_TRANSFER_DIRECTION_IN : USBD_TRANSFER_DIRECTION_OUT) | USBD_SHORT_TRANSFER_OK, NULL);
    st = SubmitSync(X, (PURB)&u, TimeoutMs ? TimeoutMs : START_TIMEOUT, s->Recovery);
    step = StepStatus(s, st, u.Hdr.Status);
    if (step == TB_IO_OK) *Done = u.TransferBufferLength;
    return step;
}

static int StartControl(void *Ctx, tw_u8 Type, tw_u8 Request, tw_u16 Value, tw_u16 Index,
                        tw_u8 *Data, tw_u16 Length, tw_u16 TimeoutMs, tw_u32 *Done)
{
    struct start_io *s = (struct start_io *)Ctx;
    BOOLEAN in = (Type & 0x80) != 0, mode;
    NTSTATUS st;
    int got;
    *Done = 0;
    if (s->X->Panel && !s->X->Panel->Model)
        return PanelControl(s, Type, Request, Value, Index, Data, Length,
                            TimeoutMs ? TimeoutMs : START_TIMEOUT, Done);
    /* A HID function gets class requests to its own interface only, within ClassReqFor's 2 s. */
    if ((Type & 0x7F) != 0x21 || Index != s->X->Iface) return TB_IO_ERROR;
    mode = s->ModePhase && !in && Request == 0x09 && Value == s->ModeValue;
    if (!mode) s->ModePhase = FALSE;
    if (mode && !s->ModeTried) {
        s->ModeTried = TRUE;
        s->ModeStart = NowMs();
    }
    got = ClassReqFor(s->X, in, Request, Value, Data, Length, &st, s->Recovery);
    if (mode) {
        s->ModeStatus = st;
        s->ModeOk = got == (int)Length;
        s->ModeEnd = NowMs();
        /* The selective reporting feature can share the report: it is the next step. */
        if (s->ModeOk || ++s->ModeTries > s->X->Program[0].retries) s->ModePhase = FALSE;
    }
    if (in && Request == 0x01 && Value == s->MaxcValue) {
        s->MaxcTried = TRUE;
        s->MaxcStatus = st;
    }
    if (st == STATUS_DEVICE_NOT_CONNECTED) {
        s->Stopped = st;
        return TB_IO_GONE;
    }
    if (got < 0) return TB_IO_ERROR;
    *Done = (tw_u32)got;
    return TB_IO_OK;
}

static void StartWait(void *Ctx, tw_u32 Ms)
{
    struct start_io *s = (struct start_io *)Ctx;
    /* KeDelayExecutionThread is not in the WDM 1.0 import list, so wait on an
     * event nobody signals, at PASSIVE_LEVEL. */
    KEVENT never;
    LARGE_INTEGER wait;
    if (s->Recovery && !RecoveryOpen(s->X)) {
        s->Stopped = STATUS_DEVICE_NOT_READY;
        return;
    }
    /* A panel just resumed can refuse the first Device Mode request. */
    if (s->ModePhase) Log(RDCH_LEVEL_DIAG, s->X, "Device Mode first write failed, retrying once");
    KeInitializeEvent(&never, NotificationEvent, FALSE);
    wait.QuadPart = -(LONGLONG)Ms * 10000;
    KeWaitForSingleObject(&never, Executive, KernelMode, FALSE, &wait);
}

static int StartGone(void *Ctx)
{
    struct start_io *s = (struct start_io *)Ctx;
    if (!s->Stopped && s->Recovery && !RecoveryOpen(s->X)) s->Stopped = STATUS_DEVICE_NOT_READY;
    return s->Stopped != 0;
}

static void StartKeep(void *Ctx, int Step, tw_u8 Keep, const tw_u8 *Reply, tw_u32 Length)
{
    struct start_io *s = (struct start_io *)Ctx;
    (void)Step;
    /* mtouch_get_fw_revision's bytes of the 3M controller id. */
    if (Keep == TV_KEEP_MTOUCH_FW && Length >= 5) {
        KIRQL irql;
        KeAcquireSpinLock(&s->X->Lock, &irql);
        s->X->PanelFirmware[0] = 1;
        s->X->PanelFirmware[1] = Reply[3];
        s->X->PanelFirmware[2] = Reply[4];
        KeReleaseSpinLock(&s->X->Lock, irql);
        return;
    }
    if (Keep != TB_KEEP_CCM || !s->Reply || Length > 16) return;
    RtlCopyMemory(s->Reply, Reply, Length);
    s->ReplyBytes = Length;
}

static const struct tb_io g_StartIo = { StartControl, StartBulk, StartWait, StartGone, NULL, StartKeep };

static void StartContext(DEVX *X, struct start_io *s, BOOLEAN Recovery)
{
    RtlZeroMemory(s, sizeof(*s));
    s->X = X;
    s->Recovery = Recovery;
    s->ModeStatus = STATUS_DEVICE_DATA_ERROR;
    s->MaxcStatus = STATUS_DEVICE_DATA_ERROR;
    s->ModeValue = (USHORT)(0x0300 | X->Hid.mode_id);
    s->MaxcValue = (USHORT)(0x0300 | X->Hid.maxc_id);
    s->ModePhase = X->ProgramSteps > 0 && X->Program[0].kind == TB_STEP_CLASS_SET_FEATURE &&
                   X->Program[0].wValue == s->ModeValue && X->Program[0].retries;
}

/* The steps replayed at recovery come first; those marked start follow them. */
static int ReplayedSteps(const DEVX *X)
{
    int i;
    for (i = 0; i < X->ProgramSteps && X->Program[i].replay != TB_REPLAY_START; i++) {}
    return i;
}

/* The default HID program (tb_hid_program) from the parsed descriptor, or the panel's. */
static BOOLEAN BuildProgram(DEVX *X)
{
    int mode = tw_hid_find(&X->Hid, TW_APP_TOUCHPAD) >= 0 ? 3 : 2;
    int n = tw_hid_mode_report(&X->Hid, mode, X->ModeReport, sizeof(X->ModeReport));
    int sel = tw_hid_select_report(&X->Hid, X->SelectReport, sizeof(X->SelectReport));
    int maxc = 0;
    if (X->Panel) {
        X->Program = X->Panel->Start->steps;
        X->ProgramSteps = X->Panel->Start->nsteps;
        return TRUE;
    }
    if (X->Hid.maxc.off >= 0) {
        maxc = tw_hid_feature_len(&X->Hid, X->Hid.maxc_id);
        if (maxc <= 0 || maxc > 16) maxc = 0;
    }
    X->Program = X->HidProgram;
    X->ProgramSteps = tb_hid_program(X->HidProgram, RTL_NUMBER_OF(X->HidProgram), X->Iface,
                                     X->ModeReport, (tw_u16)(n > 0 ? n : 0), X->Hid.mode_id,
                                     X->SelectReport, (tw_u16)(sel > 0 ? sel : 0), X->Hid.sel_id,
                                     (tw_u16)maxc, X->Hid.maxc_id, X->Hid.anyid);
    return X->ProgramSteps > 0;
}

static int StartMode(const DEVX *X, BOOLEAN Recovery)
{
    if (X->Mi == TB_MI_WHOLE) return Recovery ? TB_MODE_RECOVERY_WHOLE : TB_MODE_START;
    return Recovery ? TB_MODE_RECOVERY_FUNCTION : TB_MODE_START_FUNCTION;
}

/* HID 1.11 sections 7.2.2 and 7.2.4. Reset can restore device defaults. */
static NTSTATUS ProgramInput(DEVX *X, BOOLEAN Recovery, BOOLEAN *Fallback)
{
    char t[48];
    KIRQL irql;
    int mode = tw_hid_find(&X->Hid, TW_APP_TOUCHPAD) >= 0 ? 3 : 2, run;
    struct start_io s;
    struct tb_run_result r;
    BOOLEAN set;
    ULONG modeWaited, modeLimit;
    StartContext(X, &s, Recovery);
    modeLimit = s.ModePhase ? 4075 : 0;
    RtlZeroMemory(&r, sizeof(r));
    r.buf = X->Panel ? X->Panel->Buffer : X->StartBuffer;
    r.bufsize = X->Panel ? sizeof(X->Panel->Buffer) : sizeof(X->StartBuffer);
    /* Only the HID program keeps its start steps for later (RunStartSteps). */
    run = tb_run(X->Program, Recovery || X->Panel ? X->ProgramSteps : ReplayedSteps(X),
                 StartMode(X, Recovery), &g_StartIo, &s, &r);
    if (run == TB_RUN_GONE) return s.Stopped ? s.Stopped : STATUS_DEVICE_NOT_CONNECTED;
    if (run != TB_RUN_OK) return STATUS_DEVICE_DATA_ERROR;
    if (X->Panel && X->Panel->Model && r.optional_failures)
        Log(RDCH_LEVEL_NORMAL, X, "tablet mode not confirmed");
    /* The tablet's switch is confirmed by its own read-back. */
    set = X->Panel && X->Panel->Model ? X->ProgramSteps && !r.optional_failures : s.ModeOk;
    modeWaited = s.ModeTried ? s.ModeEnd - s.ModeStart : 0;
    KeWaitForSingleObject(&X->RefusalGate, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&X->Lock, &irql);
    if (Recovery && (X->Stopping || X->ReadGone)) {
        KeReleaseSpinLock(&X->Lock, irql);
        KeSetEvent(&X->RefusalGate, 0, FALSE);
        return STATUS_DEVICE_NOT_READY;
    }
    X->ModeSet = set;
    X->ModeFailureStatus = NT_SUCCESS(s.ModeStatus) ? STATUS_DEVICE_DATA_ERROR : s.ModeStatus;
    X->ModeWaited = modeWaited;
    X->ModeWaitLimit = modeLimit;
    KeReleaseSpinLock(&X->Lock, irql);
    *Fallback = !set && X->Hid.mode.off >= 0;
    if (set && !(X->Panel && X->Panel->Model)) {
        tw_fmt(t, sizeof(t), "Device Mode %u: set", (ULONG)mode);
        Log(RDCH_LEVEL_DIAG, X, t);
    } else if (*Fallback) WriteModeRefusal(X, FALSE);
    KeSetEvent(&X->RefusalGate, 0, FALSE);
    return STATUS_SUCCESS;
}

/* The program's start-only steps after ProgramInput (the Contact Count Maximum): the
 * bytes read as ClassReq returned them, -1 on failure, with *Status as release 1 had it. */
static int RunStartSteps(DEVX *X, UCHAR *Reply, NTSTATUS *Status)
{
    struct start_io s;
    struct tb_run_result r;
    int first = ReplayedSteps(X), run;
    StartContext(X, &s, FALSE);
    s.ModePhase = FALSE;
    s.Reply = Reply;
    RtlZeroMemory(&r, sizeof(r));
    r.buf = X->StartBuffer;
    r.bufsize = sizeof(X->StartBuffer);
    run = tb_run(X->Program + first, X->ProgramSteps - first, StartMode(X, FALSE),
                 &g_StartIo, &s, &r);
    if (run == TB_RUN_GONE) {
        *Status = s.Stopped ? s.Stopped : STATUS_DEVICE_NOT_CONNECTED;
        return -1;
    }
    *Status = s.MaxcTried ? s.MaxcStatus : STATUS_DEVICE_DATA_ERROR;
    /* A short reply or a wrong report id is a failed check: nothing was kept. */
    if (run != TB_RUN_OK || (NT_SUCCESS(*Status) && !s.ReplyBytes)) {
        if (NT_SUCCESS(*Status)) *Status = STATUS_DEVICE_DATA_ERROR;
        return -1;
    }
    return NT_SUCCESS(*Status) ? (int)s.ReplyBytes : -1;
}

static NTSTATUS NTAPI PowerDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Ctx);

/* Under Lock, before sending the request. */
static void TrackPower(DEVX *X, PIRP Irp)
{
    if (!X->PowerBelow++) KeClearEvent(&X->PowerClear);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    SetTouchCompletion(X, Irp, PowerDone, X);
}

static void WaitPowerClear(DEVX *X)
{
    KIRQL irql;
    ULONG below;
    do {
        KeWaitForSingleObject(&X->PowerClear, Executive, KernelMode, FALSE, NULL);
        /* The event can be set before the completion leaves the extension. */
        KeAcquireSpinLock(&X->Lock, &irql);
        below = X->PowerBelow;
        KeReleaseSpinLock(&X->Lock, irql);
    } while (below);
}

static void BeginConfig(DEVX *X)
{
    KIRQL irql;
    KeAcquireSpinLock(&X->Lock, &irql);
    X->ConfigBusy = TRUE;
    KeReleaseSpinLock(&X->Lock, irql);
    WaitPowerClear(X);
}

/* A stopped device has no worker to forward the queue. */
static void EndConfig(DEVX *X, BOOLEAN removed)
{
    KIRQL irql;
    PDEVICE_OBJECT lower = X->Lower;
    for (;;) {
        PLIST_ENTRY entry;
        PIRP irp;
        KeAcquireSpinLock(&X->Lock, &irql);
        if (IsListEmpty(&X->PowerQueue)) {
            X->Removed = removed;
            X->ConfigBusy = FALSE;
            KeReleaseSpinLock(&X->Lock, irql);
            break;
        }
        entry = RemoveHeadList(&X->PowerQueue);
        irp = CONTAINING_RECORD(entry, IRP, Tail.Overlay.ListEntry);
        if (!removed) TrackPower(X, irp);
        KeReleaseSpinLock(&X->Lock, irql);
        if (removed) {
            /* The queue already marked the request pending. */
            PoStartNextPowerIrp(irp);
            IoCopyCurrentIrpStackLocationToNext(irp);
        }
        PoCallDriver(lower, irp);
    }
}

/* A dedicated thread keeps reset and the power-down wait at PASSIVE_LEVEL
 * without adding the later I/O work-item imports.
 */
#define CAPTURE_RETRY_LIMIT 3
#define CAPTURE_RETRY_DELAY 1000000LL /* 100 ms, in 100 ns units */

static NTSTATUS ClearRefusedStart(DEVX *X);

static void LogCaptureFailure(DEVX *X, const char *Action, NTSTATUS Status)
{
    char line[96];
    tw_fmt(line, sizeof(line), "refused-start capture %s failed, status %8x",
           Action, (ULONG)Status);
    Log(RDCH_LEVEL_NORMAL, X, line);
}

static VOID NTAPI DeviceWorker(PVOID Context)
{
    DEVX *X = (DEVX *)Context;
    unsigned clearRetries = 0;
    LONGLONG clearDue = 0;
#ifdef RDCTOUCH_NT_CONTROL
    X->Worker = KeGetCurrentThread();
    ObReferenceObject(X->Worker);
#else
    X->Worker = X;
#endif
    KeSetEvent(&X->WorkerReady, 0, FALSE);
    for (;;) {
        KIRQL irql;
        PIRP power = NULL;
        BOOLEAN stopping, recover, halted, clear;
        NTSTATUS haltStatus;
        LARGE_INTEGER wait;
        LONGLONG due = clearDue;
        KeAcquireSpinLock(&X->Lock, &irql);
        X->AckWatch = AckWaits(X);
        if (X->AckWatch && (!due || X->AckStarted + ACK_TIMEOUT < due))
            due = X->AckStarted + ACK_TIMEOUT;
        KeReleaseSpinLock(&X->Lock, irql);
        if (due) {
            wait.QuadPart = Uptime() - due;
            if (wait.QuadPart > 0) wait.QuadPart = 0;
        }
        KeWaitForSingleObject(&X->Work, Executive, KernelMode, FALSE, due ? &wait : NULL);
        KeAcquireSpinLock(&X->Lock, &irql);
        stopping = X->Stopping;
        if (!stopping && AckWaits(X) && Uptime() - X->AckStarted >= ACK_TIMEOUT) {
            X->AckExpired = TRUE;
            AckFailed(X, 1);
        }
        clear = X->CaptureClearPending;
        halted = X->HaltPending;
        haltStatus = X->HaltStatus;
        X->HaltPending = FALSE;
        if (!stopping && !X->ConfigBusy && !X->PowerBelow && !IsListEmpty(&X->PowerQueue)) {
            PLIST_ENTRY entry = RemoveHeadList(&X->PowerQueue);
            power = CONTAINING_RECORD(entry, IRP, Tail.Overlay.ListEntry);
            TrackPower(X, power);
        }
        recover = !stopping && X->Powered && X->ResetRequested;
        if (recover) X->RestoreNeeded = FALSE;
        KeReleaseSpinLock(&X->Lock, irql);
        if (halted) {
            Refusal(X, RDCH_STEP_OTHER, RDCH_REASON_OTHER, haltStatus,
                    TOUCH_DETAIL_READER_HALTED, 0, 0, 1UL << 4, 0, 0, "interrupt reader halted", FALSE);
        }
        if (power || stopping) QuiesceUsb(X);
        if (power) PoCallDriver(X->Lower, power);
        if (clear && (stopping || (clearRetries < CAPTURE_RETRY_LIMIT && Uptime() >= clearDue))) {
            NTSTATUS clearStatus;
            KeWaitForSingleObject(&X->RefusalGate, Executive, KernelMode, FALSE, NULL);
            clearStatus = ClearRefusedStart(X);
            KeSetEvent(&X->RefusalGate, 0, FALSE);
            KeAcquireSpinLock(&X->Lock, &irql);
            X->CaptureClearPending = !NT_SUCCESS(clearStatus);
            KeReleaseSpinLock(&X->Lock, irql);
            if (!stopping) clearRetries++;
            clearDue = 0;
            if (!NT_SUCCESS(clearStatus)) {
                if (!stopping && clearRetries < CAPTURE_RETRY_LIMIT)
                    clearDue = Uptime() + CAPTURE_RETRY_DELAY;
                else if (!stopping || clearRetries < CAPTURE_RETRY_LIMIT)
                    LogCaptureFailure(X, "clear", clearStatus);
            }
        }
        if (stopping) break;
        if (recover) {
            NTSTATUS st = STATUS_SUCCESS;
            BOOLEAN reset, fallback = FALSE, fail = FALSE;
            LIST_ENTRY reads;
            InitializeListHead(&reads);
            QuiesceUsb(X);
            KeAcquireSpinLock(&X->Lock, &irql);
            reset = X->ResetNeeded;
            KeReleaseSpinLock(&X->Lock, irql);
            if (reset) st = ResetPipe(X, X->In, 2000, TRUE);
            if (reset && X->Out && NT_SUCCESS(st)) st = ResetPipe(X, X->Out, 2000, TRUE);
            ResetPanel(X);
            if (NT_SUCCESS(st)) {
                st = ProgramInput(X, TRUE, &fallback);
                if (st == STATUS_DEVICE_NOT_READY) continue;
            }
            if (st == STATUS_DEVICE_NOT_CONNECTED) continue;
            if (NT_SUCCESS(st)) {
                KeWaitForSingleObject(&X->RefusalGate, Executive, KernelMode, FALSE, NULL);
                if (!X->Enabled) UpdateSettingRefusal(X);
                else if (!fallback)
                    WriteRefusal(X, RDCH_STEP_CLEARED, 0, STATUS_SUCCESS,
                                 0, 0, 0, 0, 0, 0, NULL, TRUE, FALSE, NowMs());
                KeSetEvent(&X->RefusalGate, 0, FALSE);
            }
            KeAcquireSpinLock(&X->Lock, &irql);
            if (X->Stopping || X->ReadGone) {
                KeReleaseSpinLock(&X->Lock, irql);
                continue;
            }
            /* A stalled pipe can lose the outgoing owner's release frame. */
            if (reset && NT_SUCCESS(st)) {
                if (!X->Native) ResetReports(X, FALSE);
                PassReset(X);
            }
            X->ResetRequested = X->RestoreNeeded;
            X->ResetNeeded = !NT_SUCCESS(st);
            /* Power admission may close before the pass finishes. A pass that
             * ends in fallback still serves the device and counts as none.
             */
            if (!NT_SUCCESS(st)) {
                X->ReadCancels = 0;
                fail = CountReaderFailure(X, st, &reads);
            }
            if (NT_SUCCESS(st)) {
                EvidenceRunning(X);
                ReleasePanel(X);
                if (X->Powered && !X->ReadHalted && !X->ResetRequested) {
                    TickEngine(X);
                    ScheduleRead(X, FALSE);
                }
            } else if (!fail) ScheduleRead(X, TRUE);
            KeReleaseSpinLock(&X->Lock, irql);
            CompleteDisconnectedReads(X, &reads);
            if (!fail) Drain(X);
        }
    }
#ifndef RDCTOUCH_NT_CONTROL
    KeSetEvent(&X->WorkerEnded, 0, FALSE);
#endif
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ---------------------------------------------------------------- start and stop */
/* USB 2.0 section 9.6 and HID 1.11 section 6.2.1. USBD receives only a
 * complete single-interface configuration with no alternate settings.
 */
static BOOLEAN ValidateConfig(DEVX *X, ULONG len, PUSB_INTERFACE_DESCRIPTOR *iface,
                              UCHAR *inAddress)
{
    const UCHAR *p = (const UCHAR *)X->Cd + sizeof(*X->Cd);
    const UCHAR *end = (const UCHAR *)X->Cd + len;
    ULONG endpoints = 0, addresses = 0;
    BOOLEAN hid = FALSE;
    if (X->Cd->bLength != sizeof(*X->Cd) ||
        X->Cd->bDescriptorType != USB_CONFIGURATION_DESCRIPTOR_TYPE ||
        X->Cd->wTotalLength != len || X->Cd->bNumInterfaces != 1 ||
        !X->Cd->bConfigurationValue)
        return FALSE;
    *iface = NULL;
    *inAddress = 0;
    X->RdLen = 0;
    while (p < end) {
        if (end - p < 2 || p[0] < 2 || p[0] > end - p) return FALSE;
        switch (p[1]) {
        case USB_CONFIGURATION_DESCRIPTOR_TYPE:
        case USB_DEVICE_DESCRIPTOR_TYPE:
            return FALSE;
        case USB_INTERFACE_DESCRIPTOR_TYPE:
            if (*iface || p[0] != sizeof(USB_INTERFACE_DESCRIPTOR) ||
                p[3] != 0 || !p[4] || p[5] != 3) return FALSE;
            *iface = (PUSB_INTERFACE_DESCRIPTOR)p;
            break;
        case USB_ENDPOINT_DESCRIPTOR_TYPE: {
            UCHAR address;
            ULONG bit, packet;
            if (!*iface || p[0] != sizeof(USB_ENDPOINT_DESCRIPTOR)) return FALSE;
            address = p[2];
            bit = 1UL << ((address & 15) + ((address & 0x80) ? 16 : 0));
            packet = p[4] | ((ULONG)p[5] << 8);
            if (!(address & 15) || (address & 0x70) || (addresses & bit) ||
                p[3] != USB_ENDPOINT_TYPE_INTERRUPT || !p[6] || !packet ||
                packet > MAX_PACKET) return FALSE;
            if (address & 0x80) {
                if (*inAddress) return FALSE;
                *inAddress = address;
            }
            addresses |= bit;
            endpoints++;
            break;
        }
        case HID_HID_DESCRIPTOR_TYPE: {
            ULONG i;
            if (!*iface || hid || p[0] < 6 || !p[5] || 6UL + 3UL * p[5] != p[0])
                return FALSE;
            hid = TRUE;
            X->HidVersion = (USHORT)(p[2] | (p[3] << 8));
            for (i = 6; i < p[0]; i += 3)
                if (p[i] == HID_REPORT_DESCRIPTOR_TYPE) {
                    if (X->RdLen) return FALSE;
                    X->RdLen = p[i + 1] | ((ULONG)p[i + 2] << 8);
                    if (!X->RdLen || X->RdLen > MAXRD) return FALSE;
                }
            break;
        }
        }
        p += p[0];
    }
    return *iface && *inAddress && X->RdLen && endpoints == (*iface)->bNumEndpoints;
}

/* USB composite enumeration documents MI-qualified IDs for child PDOs.
 * Require the whole-device VID/PID ID before ever deselecting. A failed
 * property query or a function-specific ID leaves ownership with the bus.
 */
static BOOLEAN WholeDevice(DEVX *X)
{
    WCHAR ids[256];
    char whole[22];
    ULONG bytes, i, end;
    tw_fmt(whole, sizeof(whole), "USB\\VID_%4x&PID_%4x",
           (unsigned long)X->Dd.idVendor, (unsigned long)X->Dd.idProduct);
    if (!NT_SUCCESS(IoGetDeviceProperty(X->Pdo, DevicePropertyHardwareID,
                                        sizeof(ids), ids, &bytes))) return FALSE;
    for (i = 0; i < bytes / sizeof(ids[0]) && ids[i]; i = end + 1) {
        ULONG j;
        for (end = i; end < bytes / sizeof(ids[0]) && ids[end]; end++) {}
        if (end - i != sizeof(whole) - 1 || end == bytes / sizeof(ids[0])) continue;
        for (j = 0; j < sizeof(whole) - 1; j++) {
            WCHAR c = ids[i + j];
            if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
            if (c != (WCHAR)whole[j]) break;
        }
        if (j == sizeof(whole) - 1) return TRUE;
    }
    return FALSE;
}

static int HexValue(WCHAR c)
{
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return c - L'a' + 10;
    if (c >= L'A' && c <= L'F') return c - L'A' + 10;
    return -1;
}

static BOOLEAN SameText(const WCHAR *Id, const char *Text, ULONG Count)
{
    ULONG i;
    for (i = 0; i < Count; i++) {
        WCHAR c = Id[i];
        if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
        if (c != (WCHAR)Text[i]) return FALSE;
    }
    return TRUE;
}

/* Record 0030 section 5.1: a node whose hardware ids end in &MI_nn is the function node
 * of interface nn; any other node is served as a whole device. A failed property query
 * leaves the release 1 route (ValidateConfig, no ownership without the whole-device id).
 */
static int FunctionInterface(DEVX *X)
{
    WCHAR ids[256];
    ULONG bytes, i, end, count;
    if (!NT_SUCCESS(IoGetDeviceProperty(X->Pdo, DevicePropertyHardwareID,
                                        sizeof(ids), ids, &bytes))) return TB_MI_WHOLE;
    X->IdsRead = TRUE;
    count = bytes / sizeof(ids[0]);
    for (i = 0; i < count && ids[i]; i = end + 1) {
        int hi, lo;
        for (end = i; end < count && ids[end]; end++) {}
        if (end == count || end - i < 14 || !SameText(ids + i, "USB\\VID_", 8) ||
            !SameText(ids + end - 6, "&MI_", 4)) continue;
        hi = HexValue(ids[end - 2]);
        lo = HexValue(ids[end - 1]);
        if (hi >= 0 && lo >= 0) return hi * 16 + lo;
    }
    return TB_MI_WHOLE;
}

static BOOLEAN SameName(const char *A, const char *B)
{
    if (!A || !B) return FALSE;
    while (*A && *A == *B) { A++; B++; }
    return *A == *B;
}

/* The start program of a vendor packet row: its own, or its decoder's for "-". */
static const struct tv_program *PanelStart(const struct tb_profile *P)
{
    if (P->transport != TB_TRANSPORT_VENDOR || !tv_find(P->decoder)) return NULL;
    return tv_start_find(SameName(P->start, "-") ? P->decoder : P->start);
}

/* Record 0030 sections 8.4 and 8.5: the device's descriptor names the function (pen or
 * touch), its ranges and its mouse mode; the presented one takes its place. */
static BOOLEAN ReadReportSizes(DEVX *X);

static ULONG LongestInput(DEVX *X)
{
    ULONG id, longest = 0, usage = X->CollectionUsage;
    /* 0: the descriptor cannot be walked, and the function cannot be told. */
    if (ReadReportSizes(X))
        for (id = 0; id < RTL_NUMBER_OF(X->ReportBits[REPORT_INPUT]); id++) {
            ULONG bits = X->ReportBits[REPORT_INPUT][id];
            ULONG len = (bits + 7UL) / 8 + (id != 0);
            if (bits && len > longest) longest = len;
        }
    /* Start reads both again, from the presented descriptor. */
    X->CollectionUsage = usage;
    return longest;
}

static NTSTATUS StartTablet(DEVX *X)
{
    const struct twc_model *m = twc_find(X->Dd.idVendor, X->Dd.idProduct, X->Dd.bcdDevice);
    PANEL *p;
    UCHAR *rd;
    char t[64];
    ULONG longest;
    int n;
    if (!m || m->family != twc_family(X->Profile->decoder)) {
        Log(RDCH_LEVEL_NORMAL, X, "tablet model unknown");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    p = ExAllocatePool(NonPagedPool, sizeof(*p));
    if (!p) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(p, sizeof(*p));
    p->Model = m;
    tw_hid_parse(&p->Device, X->Rd, (int)X->RdLen);
    rd = ExAllocatePool(NonPagedPool, TWC_DESC_MAX);
    if (!rd) {
        ExFreePool(p);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    longest = LongestInput(X);
    n = longest && twc_start(&p->Twc, m, &p->Device, longest) ? twc_desc(&p->Twc, rd, TWC_DESC_MAX) : -1;
    if (n <= 0) {
        Log(RDCH_LEVEL_NORMAL, X, "tablet function not served: touch pad");
        ExFreePool(rd);
        ExFreePool(p);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    /* As Linux sizes its transfer, by the longest report, though never below the family's
     * packet. A larger read would wait after a packet that fills the endpoint. */
    p->RawSize = max(longest, twc_packet(&p->Twc));
    p->TwcProgram.steps = p->TwcSteps;
    p->TwcProgram.nsteps = (tw_u8)max(0, twc_program(&p->Twc, p->TwcSteps, TWC_PROGRAM_MAX, X->Iface));
    p->Start = &p->TwcProgram;
    ExFreePool(X->Rd);
    X->Rd = rd;
    X->RdLen = X->ReportBytes = n;
    X->Panel = p;
    tw_fmt(t, sizeof(t), "Wacom tablet: %s, maximum %u x %u", p->Twc.is_touch ? "touch" : "pen",
           (unsigned long)p->Twc.xmax, (unsigned long)p->Twc.ymax);
    Log(RDCH_LEVEL_NORMAL, X, t);
    return STATUS_SUCCESS;
}

/* The HID transport is served with the default program and the vendor transport with every
 * family of tvendor.c. Other decoders, programs and quirks arrive with their slices. */
static BOOLEAN ProfileServed(const struct tb_profile *P)
{
    if (P->quirks) return FALSE;
    if (P->transport == TB_TRANSPORT_HID)
        return SameName(P->decoder, "hid") && SameName(P->start, "-");
    if (P->transport == TB_TRANSPORT_WACOM)
        return twc_family(P->decoder) >= 0 && SameName(P->start, "-");
    return PanelStart(P) != NULL;
}

/* The transport tb_select checks the interface for. */
static int ProfileTransport(const struct tb_profile *P)
{
    const struct tv_family *family = P->transport == TB_TRANSPORT_VENDOR ? tv_find(P->decoder) : NULL;
    if (P->transport == TB_TRANSPORT_WACOM) return TB_TRANSPORT_HID;
    return family && (family->flags & TV_FF_BULK) ? TB_TRANSPORT_VENDOR_BULK : P->transport;
}

static void ProfileText(UCHAR *To, const char *From, ULONG Size)
{
    ULONG i;
    for (i = 0; From && i < Size && From[i]; i++) To[i] = (UCHAR)From[i];
}

/* Record 0030 section 5.3: the profile block of the device report. */
static void FillProfileBlock(DEVX *X)
{
    const struct tb_profile *p = X->Profile;
    UCHAR *b = X->ProfileBlock, flags = 0;
    RtlZeroMemory(b, sizeof(X->ProfileBlock));
    if (!p) return;
    if (p == tb_default_profile()) flags |= RDCH_SN_PROF_F_DEFAULT;
    if (p->test) flags |= RDCH_SN_PROF_F_TEST;
    if (X->ProfileClass >= 0) flags |= RDCH_SN_PROF_F_CLASS;
    if (!X->IdsRead) flags |= RDCH_SN_PROF_F_NODE;
    else if (X->Mi == TB_MI_WHOLE) flags |= RDCH_SN_PROF_F_WHOLE;
    rdch_put16(b + RDCH_SN_PROF_VID, p == tb_default_profile() ? X->Dd.idVendor : p->vid);
    rdch_put16(b + RDCH_SN_PROF_PID, p == tb_default_profile() ? X->Dd.idProduct : p->pid);
    rdch_put16(b + RDCH_SN_PROF_MI, (USHORT)p->mi);
    rdch_put16(b + RDCH_SN_PROF_CLASS, (USHORT)p->cls);
    b[RDCH_SN_PROF_TRANSPORT] = (UCHAR)ProfileTransport(p);
    b[RDCH_SN_PROF_NODE_MI] = (UCHAR)(X->Mi == TB_MI_WHOLE ? 0 : X->Mi);
    b[RDCH_SN_PROF_NODE_CLASS] = (UCHAR)(X->ProfileClass < 0 ? 0 : X->ProfileClass);
    b[RDCH_SN_PROF_FLAGS] = flags;
    rdch_put32(b + RDCH_SN_PROF_QUIRKS, p->quirks);
    ProfileText(b + RDCH_SN_PROF_DECODER, p->decoder, RDCH_SN_PROF_TEXT - 1);
    ProfileText(b + RDCH_SN_PROF_START, p->start, RDCH_SN_PROF_TEXT - 1);
    ProfileText(b + RDCH_SN_PROF_SOURCE, p->source, RDCH_SN_PROF_SOURCE_MAX - 1);
}

/* Record 0030 sections 5.1 and 5.2 on a function node, interface nn at alternate 0 from the
 * full or the cut-down descriptor the parent returned, and on any node of a vendor panel. */
static BOOLEAN SelectFunction(DEVX *X, ULONG len, PUSB_INTERFACE_DESCRIPTOR *iface,
                              UCHAR *inAddress, UCHAR *outAddress)
{
    struct tb_selection sel;
    const UCHAR *p = (const UCHAR *)X->Cd + sizeof(*X->Cd);
    const UCHAR *end = (const UCHAR *)X->Cd + len;
    char t[96];
    int r;
    *iface = NULL;
    *inAddress = 0;
    X->RdLen = 0;
    r = tb_select((const tw_u8 *)X->Cd, len, X->Mi, ProfileTransport(X->Profile),
                  X->Profile->cls, &sel);
    if (r != TB_SEL_OK) {
        if (X->Mi == TB_MI_WHOLE) tw_fmt(t, sizeof(t), "device refused: %s", tb_sel_reason(r));
        else tw_fmt(t, sizeof(t), "function interface %u refused: %s", (ULONG)X->Mi,
                    tb_sel_reason(r));
        Log(RDCH_LEVEL_NORMAL, X, t);
        return FALSE;
    }
    for (; p < end; p += p[0])
        if (p[1] == USB_INTERFACE_DESCRIPTOR_TYPE && p[2] == sel.ifc.number && p[3] == 0) {
            *iface = (PUSB_INTERFACE_DESCRIPTOR)p;
            break;
        }
    if (!*iface || !(*iface)->bNumEndpoints || !sel.in.address) return FALSE;
    *inAddress = sel.in.address;
    *outAddress = sel.out.address;
    if (ProfileTransport(X->Profile) == TB_TRANSPORT_HID) {
        if (!sel.ifc.report_length || sel.ifc.report_length > MAXRD) return FALSE;
        X->HidVersion = sel.ifc.hid_version;
        X->RdLen = sel.ifc.report_length;
    }
    if (X->Mi != TB_MI_WHOLE) tw_fmt(t, sizeof(t), "function node: interface %u of %u", (ULONG)X->Mi,
           (ULONG)X->Cd->bNumInterfaces);
    else tw_fmt(t, sizeof(t), "vendor packet panel: interface %u", (ULONG)sel.ifc.number);
    Log(RDCH_LEVEL_DIAG, X, t);
    return TRUE;
}

#ifdef RDCTOUCH_NT_CONTROL
static UCHAR QueryUsbSpeed(DEVX *X)
{
    static const GUID usbdi = {0xb1a96a13, 0x3de0, 0x4574,
        {0x9b, 0x01, 0xc0, 0x8f, 0xea, 0xb3, 0x18, 0xd6}};
    USB_BUS_INTERFACE_USBDI_V1 bus;
    PIO_STACK_LOCATION sp;
    PIRP irp = IoAllocateIrp(X->Lower->StackSize, FALSE);
    KEVENT done;
    UCHAR speed = RDCH_SN_USB_UNKNOWN;
    if (!irp) return speed;
    RtlZeroMemory(&bus, sizeof(bus));
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_PNP;
    sp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    sp->Parameters.QueryInterface.InterfaceType = &usbdi;
    sp->Parameters.QueryInterface.Version = USB_BUSIF_USBDI_VERSION_1;
    sp->Parameters.QueryInterface.Size = sizeof(bus);
    sp->Parameters.QueryInterface.Interface = (PINTERFACE)&bus;
    SetTouchCompletion(X, irp, SyncDone, &done);
    if (IoCallDriver(X->Lower, irp) == STATUS_PENDING)
        KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
    /* USBDI V1 reports high speed. A negative result does not distinguish
     * low and full speed, and V0 has no per-device speed callback. */
    if (NT_SUCCESS(irp->IoStatus.Status) && bus.InterfaceDereference) {
        if (bus.Version == USB_BUSIF_USBDI_VERSION_1 && bus.Size >= sizeof(bus) &&
            bus.IsDeviceHighSpeed && bus.IsDeviceHighSpeed(bus.BusContext))
            speed = 2; /* UsbHighSpeed in USB_DEVICE_SPEED. */
        bus.InterfaceDereference(bus.BusContext);
    }
    IoFreeIrp(irp);
    return speed;
}
#endif

enum string_result { STRING_GOOD, STRING_DETERMINISTIC, STRING_TRANSIENT };

static enum string_result FetchString(DEVX *X, UCHAR Index, USHORT Language,
                                      UCHAR *Bytes, ULONG Size, ULONGLONG Deadline,
                                      BOOLEAN Header)
{
    URB urb;
    NTSTATUS st;
    ULONG returned;
    /* USB 2.0 sections 9.4.3 and 9.6.7. */
    RtlZeroMemory(&urb, sizeof(urb));
    UsbBuildGetDescriptorRequest(&urb, sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST),
                                 USB_STRING_DESCRIPTOR_TYPE, Index, Language,
                                 Bytes, NULL, Size, NULL);
    st = SubmitBindingString(X, &urb, Deadline);
    if (DeviceGone(st, urb.UrbHeader.Status) || UrbCancelled(urb.UrbHeader.Status) ||
        st == STATUS_CANCELLED || st == STATUS_IO_TIMEOUT || st == STATUS_TIMEOUT ||
        st == STATUS_PENDING)
        return STRING_TRANSIENT;
#ifndef RDCTOUCH_NT_CONTROL
    /* WinWDM whole-device control maps transport errors to this pair too. */
    if (!g_DeviceParameters && st == STATUS_UNSUCCESSFUL &&
        urb.UrbHeader.Status == USBD_STATUS_STALL_PID)
        return STRING_TRANSIENT;
#endif
    /* Lower stacks can report a USB stall as a generic IRP I/O error. */
    if (urb.UrbHeader.Status == USBD_STATUS_STALL_PID &&
        (NT_SUCCESS(st) || st == STATUS_UNSUCCESSFUL || st == STATUS_DEVICE_DATA_ERROR ||
         st == STATUS_IO_DEVICE_ERROR))
        return STRING_DETERMINISTIC;
    if (!NT_SUCCESS(st) || urb.UrbHeader.Status != USBD_STATUS_SUCCESS)
        return STRING_TRANSIENT;
    returned = urb.UrbControlDescriptorRequest.TransferBufferLength;
    if (returned < 2 || returned > Size || Bytes[1] != USB_STRING_DESCRIPTOR_TYPE ||
        Bytes[0] < (Index ? 2 : 4) || (Bytes[0] & 1) || (!Header && returned != Bytes[0]))
        return STRING_DETERMINISTIC;
    return STRING_GOOD;
}

static USHORT StringLanguage(const UCHAR *Bytes)
{
    USHORT language = 0, id;
    unsigned i;
    for (i = 2; i < Bytes[0]; i += 2) {
        id = rdch_get16(Bytes + i);
        if (id == 0x0409) return id;
        if (!language) language = id;
    }
    return language;
}

static enum string_result ReadBindingString(DEVX *X, UCHAR Index, USHORT Language, UCHAR *Bytes)
{
    ULONGLONG deadline = KeQueryInterruptTime() + 5000000;
    enum string_result result = FetchString(X, Index, Language, Bytes, 255, deadline, FALSE);
    if (result != STRING_DETERMINISTIC) return result;

    deadline = KeQueryInterruptTime() + 5000000;
    result = FetchString(X, Index, Language, Bytes, 2, deadline, TRUE);
    if (result != STRING_GOOD) return result;
    return FetchString(X, Index, Language, Bytes, Bytes[0], deadline, FALSE);
}

static void ReadCalibrationId(DEVX *X)
{
    UCHAR *bytes;
    unsigned i, count = 0, offset;
    BOOLEAN associated = FALSE;
    rdch_u16 units[126];
    enum string_result result = STRING_DETERMINISTIC;

    X->CalibrationId[0] = 0;
    /* USB ECN Interface Association Descriptor, section 9.6.4. */
    for (offset = X->Cd->bLength; offset < X->ConfigBytes; offset += bytes[0]) {
        bytes = (UCHAR *)X->Cd + offset;
        if (bytes[1] != 11) continue;
        if (bytes[0] != 8 || !bytes[3] || (unsigned)bytes[2] + bytes[3] > 256)
            return;
        if (X->Iface >= bytes[2] && X->Iface - bytes[2] < bytes[3]) {
            /* ValidateConfig admits only the served interface on a whole device. A function
             * node serves its interface alone, whatever the association holds (0030, 5.1). */
            if (associated || (bytes[3] != 1 && X->Mi == TB_MI_WHOLE)) return;
            associated = TRUE;
        }
    }
    if (X->Dd.iSerialNumber) {
        bytes = ExAllocatePool(NonPagedPool, 255);
        if (!bytes) return;
        result = ReadBindingString(X, 0, 0, bytes);
        if (result == STRING_GOOD) {
            USHORT language = StringLanguage(bytes);
            if (!language) {
                ExFreePool(bytes);
                return;
            }
            result = ReadBindingString(X, X->Dd.iSerialNumber, language, bytes);
            if (result == STRING_GOOD) {
                count = (bytes[0] - 2) / 2;
                for (i = 0; i < count; ++i) units[i] = rdch_get16(bytes + 2 + 2 * i);
            }
        }
        ExFreePool(bytes);
    }
    if (result != STRING_TRANSIENT)
        rdch_bind_usb(X->CalibrationId, sizeof(X->CalibrationId), X->Dd.idVendor,
                      X->Dd.idProduct, X->Iface, units, count);
}

static NTSTATUS Configure(DEVX *X, ULONG *Detail, BOOLEAN *BindingRefused)
{
    URB u;
    PUSB_INTERFACE_DESCRIPTOR id;
    PUSBD_INTERFACE_INFORMATION ii;
    NTSTATUS st;
    ULONG i, len;
    USHORT selectLength;
    UCHAR inAddress, outAddress = 0;
    USBD_PIPE_TYPE pipeType;
    /* USB 2.0 section 9.6.6: at most 15 nonzero endpoints per direction. */
    C_ASSERT(GET_SELECT_CONFIGURATION_REQUEST_SIZE(1, 30) <= MAXUSHORT &&
             GET_USBD_INTERFACE_SIZE(30) <= MAXUSHORT);
    *Detail = TOUCH_DETAIL_CONFIG;
    RtlZeroMemory(&u, sizeof(u));
    UsbBuildGetDescriptorRequest(&u, sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST), USB_DEVICE_DESCRIPTOR_TYPE, 0, 0, &X->Dd, NULL, sizeof(X->Dd), NULL);
    st = SubmitSync(X, &u, 2000, FALSE);
    if (!NT_SUCCESS(st)) return st;
    X->DeviceBytes = min(u.UrbControlDescriptorRequest.TransferBufferLength, sizeof(X->Dd));
    if (u.UrbControlDescriptorRequest.TransferBufferLength != sizeof(X->Dd) ||
        X->Dd.bLength != sizeof(X->Dd) || X->Dd.bDescriptorType != USB_DEVICE_DESCRIPTOR_TYPE ||
        !X->Dd.bNumConfigurations) goto invalid;
    UsbBuildGetDescriptorRequest(&u, sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST), USB_CONFIGURATION_DESCRIPTOR_TYPE, 0, 0, &X->ConfigHead, NULL, sizeof(X->ConfigHead), NULL);
    st = SubmitSync(X, &u, 2000, FALSE);
    if (!NT_SUCCESS(st)) return st;
    X->ConfigHeadBytes = min(u.UrbControlDescriptorRequest.TransferBufferLength, sizeof(X->ConfigHead));
    if (X->ConfigHeadBytes != sizeof(X->ConfigHead) ||
        u.UrbControlDescriptorRequest.TransferBufferLength != sizeof(X->ConfigHead) ||
        X->ConfigHead.bLength != sizeof(X->ConfigHead) ||
        X->ConfigHead.bDescriptorType != USB_CONFIGURATION_DESCRIPTOR_TYPE)
        goto invalid;
    len = X->ConfigHead.wTotalLength;
    if (len < sizeof(X->ConfigHead) || len > 4096) goto invalid;
    X->Cd = ExAllocatePool(NonPagedPool, len);
    if (!X->Cd) return STATUS_INSUFFICIENT_RESOURCES;
    UsbBuildGetDescriptorRequest(&u, sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST), USB_CONFIGURATION_DESCRIPTOR_TYPE, 0, 0, X->Cd, NULL, len, NULL);
    st = SubmitSync(X, &u, 2000, FALSE);
    if (!NT_SUCCESS(st)) return st;
    X->ConfigBytes = min(u.UrbControlDescriptorRequest.TransferBufferLength, len);
    if (u.UrbControlDescriptorRequest.TransferBufferLength != len) goto invalid;
    /* Record 0030 sections 4.2 and 5.1: the node, its profile row, the interface checks. */
    X->IdsRead = FALSE;
    X->Mi = FunctionInterface(X);
    X->ProfileClass = tb_iface_class((const tw_u8 *)X->Cd, len, X->Mi);
    X->Profile = tb_lookup(X->Dd.idVendor, X->Dd.idProduct, X->Mi, X->Dd.bcdDevice,
                           X->ProfileClass);
    FillProfileBlock(X);
    if (!ProfileServed(X->Profile)) {
        Log(RDCH_LEVEL_NORMAL, X, "profile not served by this driver yet");
        *Detail = TOUCH_DETAIL_PROFILE;
        goto invalid;
    }
    /* A panel's program may send requests to the device: not on a node that may be a function. */
    if (X->Profile->transport == TB_TRANSPORT_VENDOR && !X->IdsRead) {
        Log(RDCH_LEVEL_NORMAL, X, "vendor packet panel refused: hardware ids unread");
        goto invalid;
    }
    if (X->Mi == TB_MI_WHOLE && ProfileTransport(X->Profile) == TB_TRANSPORT_HID ?
            !ValidateConfig(X, len, &id, &inAddress) :
            !SelectFunction(X, len, &id, &inAddress, &outAddress))
        goto invalid;
    if (X->Profile->transport == TB_TRANSPORT_VENDOR) {
        X->Panel = ExAllocatePool(NonPagedPool, sizeof(*X->Panel));
        if (!X->Panel) return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(X->Panel, sizeof(*X->Panel));
        X->Panel->Family = tv_find(X->Profile->decoder);
        X->Panel->Start = PanelStart(X->Profile);
        tv_reset(&X->Panel->State, X->Panel->Family);
    }
    pipeType = ProfileTransport(X->Profile) == TB_TRANSPORT_VENDOR_BULK ?
        UsbdPipeTypeBulk : UsbdPipeTypeInterrupt;
    X->ConfigValidated = TRUE;
    X->Iface = id->bInterfaceNumber;
    X->UsbClass = id->bInterfaceClass;
    X->UsbSubclass = id->bInterfaceSubClass;
    X->UsbProtocol = id->bInterfaceProtocol;
    /* The lookup's own walk may have refused what the interface check above accepts. */
    X->ProfileClass = id->bInterfaceClass;
    FillProfileBlock(X);
    /* ValidateConfig requires one interface with at least one pipe. The
     * 98 USB stacks export the request builder only under a decorated name.
     */
    selectLength = (USHORT)GET_SELECT_CONFIGURATION_REQUEST_SIZE(1, id->bNumEndpoints);
    X->Sel = ExAllocatePool(NonPagedPool, selectLength);
    if (!X->Sel) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(X->Sel, selectLength);
    UsbBuildSelectConfigurationRequest(X->Sel, selectLength, X->Cd);
    ii = &X->Sel->UrbSelectConfiguration.Interface;
    ii->Length = (USHORT)GET_USBD_INTERFACE_SIZE(id->bNumEndpoints);
    ii->InterfaceNumber = id->bInterfaceNumber;
    ii->AlternateSetting = id->bAlternateSetting;
    ii->NumberOfPipes = id->bNumEndpoints;
    /* The 98 and 2000 DDKs (USBDI.H) use PAGE_SIZE. The XP and later
     * USB.H default is 0xFFFFFFFF. Our reads fit in one page on all stacks.
     */
    for (i = 0; i < ii->NumberOfPipes; i++)
        ii->Pipes[i].MaximumTransferSize = MAX_READ;
    st = SubmitSync(X, X->Sel, 3000, FALSE);
    if (!NT_SUCCESS(st)) return st;
    /* Section 5.1: a function node never owns (or deselects) the configuration. */
    X->OwnsConfig = X->Mi == TB_MI_WHOLE && WholeDevice(X);
    X->Alternate = id->bAlternateSetting;
    ii = &X->Sel->UrbSelectConfiguration.Interface;
    X->In = X->Out = NULL;
    if (ii->NumberOfPipes != id->bNumEndpoints ||
        ii->Length < FIELD_OFFSET(USBD_INTERFACE_INFORMATION, Pipes) +
                     ii->NumberOfPipes * sizeof(ii->Pipes[0]))
        goto invalid;
    for (i = 0; i < ii->NumberOfPipes; i++) {
        PUSBD_PIPE_INFORMATION pi = &ii->Pipes[i];
        if (outAddress && pi->PipeType == UsbdPipeTypeBulk && pi->EndpointAddress == outAddress)
            X->Out = pi->PipeHandle;
        if (pi->PipeType == pipeType && pi->EndpointAddress == inAddress) {
            X->In = pi->PipeHandle;
            X->InMax = pi->MaximumPacketSize;
            if (X->In) X->Endpoint = pi->EndpointAddress;
        }
    }
    if (!X->In || !X->InMax || X->InMax > MAX_PACKET ||
        (pipeType == UsbdPipeTypeBulk && !X->Out)) goto invalid;
    if (X->Panel) {
        /* No report descriptor is requested; the panel's own stands in (section 8.1). */
        *Detail = TOUCH_DETAIL_REPORT;
        X->Rd = ExAllocatePool(NonPagedPool, sizeof(tb_panel_desc));
        if (!X->Rd) return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(X->Rd, tb_panel_desc, sizeof(tb_panel_desc));
        X->RdLen = X->ReportBytes = sizeof(tb_panel_desc);
        X->ReportStatus = STATUS_SUCCESS;
        return STATUS_SUCCESS;
    }
    /* the report descriptor (GET_DESCRIPTOR 22h of the interface) */
    *Detail = TOUCH_DETAIL_REPORT;
    X->ReportRequested = TRUE;
    X->ReportStatus = STATUS_INSUFFICIENT_RESOURCES;
    X->Rd = ExAllocatePool(NonPagedPool, X->RdLen);
    if (!X->Rd) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(&u, sizeof(u));
    u.UrbControlDescriptorRequest.Hdr.Length = sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST);
    u.UrbControlDescriptorRequest.Hdr.Function = URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE;
    u.UrbControlDescriptorRequest.TransferBuffer = X->Rd;
    u.UrbControlDescriptorRequest.TransferBufferLength = X->RdLen;
    u.UrbControlDescriptorRequest.DescriptorType = 0x22;
    u.UrbControlDescriptorRequest.LanguageId = X->Iface;
    st = SubmitSync(X, &u, 2000, FALSE);
    if (NT_SUCCESS(st)) {
        X->ReportBytes = min(u.UrbControlDescriptorRequest.TransferBufferLength, X->RdLen);
        if (u.UrbControlDescriptorRequest.TransferBufferLength != X->RdLen)
            st = STATUS_DEVICE_DATA_ERROR;
    }
    X->ReportStatus = st;
    if (NT_SUCCESS(st) && X->Profile->transport == TB_TRANSPORT_WACOM) {
        st = StartTablet(X);
        if (st == STATUS_DEVICE_CONFIGURATION_ERROR) goto invalid;
    }
    return st;

invalid:
    *BindingRefused = TRUE;
    return STATUS_DEVICE_CONFIGURATION_ERROR;
}

/* HID 1.11 section 6.2.2. Track every report, including collections
 * the digitizer parser ignores, for native ID and class-transfer bounds.
 */
static BOOLEAN ReadReportSizes(DEVX *X)
{
    struct report_globals {
        ULONG size, count, id, page;
    } g = {0, 0, 0, 0}, stack[4];
    const UCHAR *p = X->Rd, *end = X->Rd + X->RdLen;
    unsigned depth = 0, collections = 0;
    ULONG usage = 0;
    BOOLEAN numbered = FALSE;
    RtlZeroMemory(X->ReportBits, sizeof(X->ReportBits));
    while (p < end) {
        UCHAR item = *p++;
        unsigned bytes = item & 3, i;
        ULONG value = 0;
        USHORT *bits;
        if (item == 0xFE) {
            if (end - p < 2 || p[0] > end - p - 2) return FALSE;
            p += 2 + p[0];
            continue;
        }
        if (bytes == 3) bytes = 4;
        if (bytes > (unsigned)(end - p)) return FALSE;
        for (i = 0; i < bytes; i++) value |= (ULONG)*p++ << (8 * i);
        switch (item & 0xFC) {
        case 0x04: g.page = value; break;
        case 0x08:
            if (!usage) usage = bytes == 4 ? value : (g.page << 16) | value;
            break;
        case 0xA0:
            if (!collections && value == 1 && !X->CollectionUsage) X->CollectionUsage = usage;
            collections++;
            break;
        case 0xC0:
            if (!collections) return FALSE;
            collections--;
            break;
        case 0x74: g.size = value; break;
        case 0x94: g.count = value; break;
        case 0x84:
            if (!value || value > 255) return FALSE;
            g.id = value;
            numbered = TRUE;
            break;
        case 0xA4:
            if (depth == RTL_NUMBER_OF(stack)) return FALSE;
            stack[depth++] = g;
            break;
        case 0xB4:
            if (!depth) return FALSE;
            g = stack[--depth];
            break;
        case 0x80:
        case 0x90:
        case 0xB0:
            i = (item & 0xFC) == 0x80 ? REPORT_INPUT :
                (item & 0xFC) == 0x90 ? REPORT_OUTPUT : REPORT_FEATURE;
            bits = &X->ReportBits[i][g.id];
            if (!g.count || !g.size) break;
            if (g.size > (0xFFFFUL - *bits) / g.count) return FALSE;
            *bits = (USHORT)(*bits + g.size * g.count);
            break;
        }
        if (!(item & 0x0C)) usage = 0;
    }
    return !depth && !collections && (!numbered || !(X->ReportBits[REPORT_INPUT][0] ||
        X->ReportBits[REPORT_OUTPUT][0] || X->ReportBits[REPORT_FEATURE][0]));
}

/* HID 1.11 section 5.6: one report can span several USB packets. Request
 * a full last packet so padding cannot overflow the transfer buffer.
 */
static NTSTATUS AllocateReader(DEVX *X)
{
    ULONG id, largest = 0, previous = 0, partials = 0;
    ULONG penBytes[TW_MAXDIGI] = {0};
    UCHAR *partial;
    int i;
    for (id = 0; id < RTL_NUMBER_OF(X->ReportBits[REPORT_INPUT]); id++) {
        ULONG bits = X->ReportBits[REPORT_INPUT][id];
        ULONG len = (bits + 7UL) / 8 + (id != 0);
        if (bits && len > largest) largest = len;
    }
    if (!largest) return STATUS_DEVICE_CONFIGURATION_ERROR;
    X->ReportLen = largest;
    /* A panel's reads hold the packets its reports are made from. */
    if (X->Panel) largest = X->Panel->Model ? X->Panel->RawSize : X->Panel->Family->rept_size;
    X->ReadLen = ((largest + X->InMax - 1) / X->InMax) * X->InMax;
    if (X->Panel) largest = X->ReportLen;
    if (X->ReadLen > MAX_READ) return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (i = 0; i < X->Hid.ndigi; i++) {
        const struct tw_digi *d = &X->Hid.d[i];
        ULONG len, reports = 1;
        if (d->app != TW_APP_PEN) continue;
        len = (X->ReportBits[REPORT_INPUT][d->repid] + 7UL) / 8 + X->Hid.anyid;
        /* tw_hid_input caps the hybrid Contact Count at 64. */
        if (d->count.off >= 0 && d->nslots) {
            reports = (64UL + d->nslots - 1) / d->nslots;
            penBytes[i] = len * reports;
            partials += penBytes[i];
        }
        if (len * reports > previous) previous = len * reports;
    }
    X->RdBuf = ExAllocatePool(NonPagedPool, X->ReadLen + previous + partials);
    if (!X->RdBuf) return STATUS_INSUFFICIENT_RESOURCES;
    partial = X->RdBuf + X->ReadLen + previous;
    RtlZeroMemory(X->PenPartial, sizeof(X->PenPartial));
    for (i = 0; i < X->Hid.ndigi; i++) {
        if (penBytes[i]) X->PenPartial[i].Data = partial;
        partial += penBytes[i];
    }
    if (X->Native) {
        X->NativeQ = ExAllocatePool(NonPagedPool, largest * (QLEN + 1) + TW_MAXDIGI * sizeof(NATIVE_HELD) + 8);
        if (!X->NativeQ) return STATUS_INSUFFICIENT_RESOURCES;
        X->NativeScratch = X->NativeQ + largest * QLEN;
        X->Held = (NATIVE_HELD *)(X->NativeQ + ((largest * (QLEN + 1) + 7UL) & ~7UL));
        RtlZeroMemory(X->Held, TW_MAXDIGI * sizeof(NATIVE_HELD));
        X->Releasing = FALSE;
    }
    return STATUS_SUCCESS;
}

#ifndef RDCTOUCH_NT_CONTROL
/* A touch pad or a relative mouse in the device itself. */
static BOOLEAN RelativeSource(const struct tw_hid *Hid)
{
    int i;
    for (i = 0; i < Hid->ndigi; i++)
        if (Hid->d[i].app == TW_APP_TOUCHPAD || (Hid->d[i].app == TW_APP_MOUSE && Hid->d[i].rel)) return TRUE;
    return FALSE;
}
#endif
/* Present the device's other collections behind the generated ones. FALSE leaves release 1's
 * descriptor to the caller, with nothing allocated and the reason in the log. */
static BOOLEAN PassBuild(DEVX *X)
{
    struct scratch {
        struct tp_work Work;
        struct tp_map Map;
        UCHAR Base[1];
    } *s;
    struct tp_in in;
    ULONG base = TouchBuildDescriptor(NULL, 0), stride;
    PASS *pass = NULL;
    UCHAR *up = NULL;
    int result;
    if (X->Native || X->Panel) return FALSE;
#ifndef RDCTOUCH_NT_CONTROL
    /* 95, 98 and Me keep their own pointer paths (issue 0014, record 0040): a second mouse
       collection there was never read. */
    if (g_Windows98 || g_WindowsMe || g_Hosted95) return FALSE;
#endif
    s = ExAllocatePool(NonPagedPool, FIELD_OFFSET(struct scratch, Base) + base);
    if (!s) goto memory;
    TouchBuildDescriptor(s->Base, base);
    in.rd = X->Rd;
    in.rdlen = X->RdLen;
    in.base = s->Base;
    in.baselen = base;
    in.vendor = g_Vendor;
    in.vendorlen = sizeof(g_Vendor);
    in.mode = X->Hid.mode.off >= 0;
    result = tp_build(&in, NULL, MAXRD, &s->Map, &s->Work);
    if (result == TP_OK) {
        stride = tp_stride(&s->Map);
        up = ExAllocatePool(NonPagedPool, s->Map.len);
        pass = ExAllocatePool(NonPagedPool, FIELD_OFFSET(PASS, Reports) + stride * TP_SLOTS);
        if (!up || !pass) goto memory;
        result = tp_build(&in, up, s->Map.len, &s->Map, &s->Work);
    }
    if (result == TP_OK) {
        pass->Map = s->Map;
        tp_queue_init(&pass->Queue, pass->Reports, stride);
        pass->Epoch = ConsoleEpoch(NULL);
        X->Up = up;
        X->UpLen = s->Map.len;
        X->VendorUp = TRUE;
        X->Pass = pass;
    } else {
        if (up) ExFreePool(up);
        if (pass) ExFreePool(pass);
    }
    ExFreePool(s);
    if (result != TP_NONE) Log(RDCH_LEVEL_NORMAL, X, tp_reason(result));
    return result == TP_OK;
memory:
    if (up) ExFreePool(up);
    if (pass) ExFreePool(pass);
    if (s) ExFreePool(s);
    Log(RDCH_LEVEL_NORMAL, X, "other collections left out: no memory");
    return FALSE;
}

/* The instance id the parent gives this node, to X->Group.parent. FALSE when the driver below
 * does not answer or its answer names no parent (tg_parent_of). */
static BOOLEAN GroupParent(DEVX *X)
{
    PIO_STACK_LOCATION sp;
    PIRP irp = IoAllocateIrp(X->Lower->StackSize, FALSE);
    KEVENT done;
    BOOLEAN read = FALSE;
    if (!irp) return FALSE;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_PNP;
    sp->MinorFunction = IRP_MN_QUERY_ID;
    sp->Parameters.QueryId.IdType = BusQueryInstanceID;
    SetTouchCompletion(X, irp, SyncDone, &done);
    if (IoCallDriver(X->Lower, irp) == STATUS_PENDING)
        KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
    if (NT_SUCCESS(irp->IoStatus.Status) && irp->IoStatus.Information) {
        PWCHAR id = (PWCHAR)irp->IoStatus.Information;
        read = (BOOLEAN)tg_parent_of(id, 200, &X->Group.parent);
        ExFreePool(id);
    }
    IoFreeIrp(irp);
    return read;
}

/* At start, before any frame: whether this node can be a member of its profile's group. A node
 * with no pen-touch tag asks nothing and logs nothing. */
static void GroupRead(DEVX *X)
{
    BOOLEAN pen = tw_hid_find(&X->Hid, TW_APP_PEN) >= 0;
    BOOLEAN touch = tw_hid_find(&X->Hid, TW_APP_TOUCHSCREEN) >= 0;
    const char *refused = NULL;
    RtlZeroMemory(&X->Group, sizeof(X->Group));
    X->GroupLifted = FALSE;
    if (!X->Profile || !X->Profile->group) return;
    if (X->Native) refused = "group not formed: native reports";
    else if (pen == touch) refused = "group not formed: not a pen or a touch screen alone";
    else if (X->Mi == TB_MI_WHOLE || !GroupParent(X))
        refused = "group not formed: the common parent is not shown";
    if (refused) {
        Log(RDCH_LEVEL_NORMAL, X, refused);
        return;
    }
    X->Group.kind = pen ? TG_PEN : TG_TOUCH;
    X->Group.tag = X->Profile->group;
}

/* The native descriptor and reports must stay paired. */
static NTSTATUS BuildUp(DEVX *X)
{
#ifndef RDCTOUCH_NT_CONTROL
    ULONG n = X->Native ? X->RdLen : X->ScreenRoute ? TouchBuildKeyboardDescriptor(NULL, 0) :
                                                      TouchBuildDescriptor(NULL, 0);
#else
    ULONG n = X->Native ? X->RdLen : TouchBuildDescriptor(NULL, 0);
#endif
    ULONG type, id;
    if (PassBuild(X)) return STATUS_SUCCESS;
    X->VendorUp = !X->Native || X->Hid.anyid;
    if (X->Native) {
        for (type = 0; type < RTL_NUMBER_OF(X->ReportBits); type++)
            for (id = TW_REPID_INFO; id <= TW_REPID_TOUCH; id++)
                if (X->ReportBits[type][id]) X->VendorUp = FALSE;
        if (!X->Hid.anyid) Log(RDCH_LEVEL_NORMAL, X, "vendor collection omitted for unnumbered native reports");
        else if (!X->VendorUp) Log(RDCH_LEVEL_NORMAL, X, "vendor collection omitted because a native report uses F0h, F1h or F2h");
    }
    if (n > MAXRD) return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (n > MAXRD - sizeof(g_Vendor)) X->VendorUp = FALSE;
    X->UpLen = n + (X->VendorUp ? sizeof(g_Vendor) : 0);
    X->Up = ExAllocatePool(NonPagedPool, X->UpLen);
    if (!X->Up) return STATUS_INSUFFICIENT_RESOURCES;
    if (X->Native) RtlCopyMemory(X->Up, X->Rd, n);
#ifndef RDCTOUCH_NT_CONTROL
    else if (X->ScreenRoute) TouchBuildKeyboardDescriptor(X->Up, n);
#endif
    else TouchBuildDescriptor(X->Up, n);
#ifndef RDCTOUCH_NT_CONTROL
    /* MOUHID.VXD of Me at times leaves one of two mouse collections that are
       installed in one start unopened (issue 0014). The reports at rest of
       OweRest then reach nobody: on Me what keeps the stop of issue 0010 away
       is RDCHID.VXD's guard of VMOUSE.VXD (record 0039), which the same Setup
       installs. */
    if (!X->Native && g_WindowsMe && !RelativeSource(&X->Hid)) (void)TouchUnclaimRelative(X->Up, n);
#endif
    if (X->VendorUp) RtlCopyMemory(X->Up + n, g_Vendor, sizeof(g_Vendor));
    return STATUS_SUCCESS;
}

static void SnapshotBlock(struct rdch_snapshot_block *Block, ULONG Type,
                          const UCHAR *Data, ULONG Bytes)
{
    Block->type = Type;
    Block->data = Data;
    Block->length = Bytes;
}

static ULONG SnapshotDescriptor(UCHAR *To, const UCHAR *From, ULONG Bytes,
                                ULONG Declared, NTSTATUS Status)
{
    ULONG kept = min(Bytes, RDCH_SN_REPORT_DESC_MAX);
    rdch_put32(To + RDCH_SN_DESC_DECLARED, Declared);
    rdch_put32(To + RDCH_SN_DESC_FLAGS, (!NT_SUCCESS(Status) ? RDCH_SN_DESC_FAILED : 0) |
               (kept < Bytes ? RDCH_SN_DESC_CUT : 0));
    rdch_put32(To + RDCH_SN_DESC_STATUS, Status);
    if (kept) RtlCopyMemory(To + RDCH_SN_DESC_DATA, From, kept);
    return RDCH_SN_DESC_DATA + kept;
}

static unsigned SnapshotDescriptors(const DEVX *X, struct snap_descriptors *Copy,
                                    struct rdch_snapshot_block *Blocks)
{
    UCHAR *usb = Copy->identity + RDCH_SN_ID_ROUTE_DATA;
    const UCHAR *config = (const UCHAR *)(X->ConfigBytes ? X->Cd : &X->ConfigHead);
    ULONG received = X->ConfigBytes ? X->ConfigBytes : X->ConfigHeadBytes;
    ULONG bytes = min(received, RDCH_SN_CONFIG_MAX);
    unsigned count = 0;
    RtlZeroMemory(Copy->identity, sizeof(Copy->identity));
    rdch_put32(Copy->identity + RDCH_SN_ID_ROUTE, RDCH_ROUTE_USB);
    rdch_put32(usb + RDCH_SN_ID_USB_SIZE + RDCH_SN_ID_ACPI_STA, RDCH_UNKNOWN);
    if (X->DeviceBytes == sizeof(X->Dd)) {
        rdch_put16(usb + RDCH_SN_ID_USB_VID, X->Dd.idVendor);
        rdch_put16(usb + RDCH_SN_ID_USB_PID, X->Dd.idProduct);
        rdch_put16(usb + RDCH_SN_ID_USB_BCD, X->Dd.bcdDevice);
    }
    if (X->ConfigValidated) {
        usb[RDCH_SN_ID_USB_INTERFACE] = X->Iface;
        usb[RDCH_SN_ID_USB_CLASS] = X->UsbClass;
        usb[RDCH_SN_ID_USB_SUBCLASS] = X->UsbSubclass;
        usb[RDCH_SN_ID_USB_PROTOCOL] = X->UsbProtocol;
        usb[RDCH_SN_ID_USB_CONFIG] = X->Cd->bConfigurationValue;
    } else {
        usb[RDCH_SN_ID_USB_INTERFACE] = usb[RDCH_SN_ID_USB_CLASS] = RDCH_SN_USB_UNKNOWN;
        usb[RDCH_SN_ID_USB_SUBCLASS] = usb[RDCH_SN_ID_USB_PROTOCOL] = RDCH_SN_USB_UNKNOWN;
        if (X->ConfigHeadBytes == sizeof(X->ConfigHead))
            usb[RDCH_SN_ID_USB_CONFIG] = X->ConfigHead.bConfigurationValue;
    }
    usb[RDCH_SN_ID_USB_SPEED] = X->DeviceBytes ? X->UsbSpeed : RDCH_SN_USB_UNKNOWN;
    usb[RDCH_SN_ID_USB_ALTERNATE] = X->ConfigBytes ? X->Alternate : RDCH_SN_USB_UNKNOWN;
    usb[RDCH_SN_ID_USB_ENDPOINT] = X->ConfigBytes ? X->Endpoint : RDCH_SN_USB_UNKNOWN;
    SnapshotBlock(Blocks + count++, RDCH_SN_IDENTITY, Copy->identity, sizeof(Copy->identity));
    if (X->DeviceBytes) {
        RtlCopyMemory(Copy->device, &X->Dd, X->DeviceBytes);
        SnapshotBlock(Blocks + count++, RDCH_SN_USB_DEVICE, Copy->device, X->DeviceBytes);
    }
    if (bytes) {
        rdch_put32(Copy->config + RDCH_SN_CFG_DECLARED, X->ConfigHead.wTotalLength);
        rdch_put32(Copy->config + RDCH_SN_CFG_FLAGS, bytes < received ? RDCH_SN_CFG_CUT : 0);
        RtlCopyMemory(Copy->config + RDCH_SN_CFG_DATA, config, bytes);
        SnapshotBlock(Blocks + count++, RDCH_SN_USB_CONFIG, Copy->config, RDCH_SN_CFG_DATA + bytes);
    }
    if (X->ReportRequested) {
        bytes = SnapshotDescriptor(Copy->report, X->Rd, X->ReportBytes, X->RdLen, X->ReportStatus);
        SnapshotBlock(Blocks + count++, RDCH_SN_REPORT_DESC, Copy->report, bytes);
    }
    return count;
}

/* The primary touch collection describes the binding and its capture. */
static void PrepareSnapshot(DEVX *X, const UCHAR *Feature, ULONG FeatureLength)
{
    struct rdch_snapshot_block original, binding;
    int selected = tw_hid_find(&X->Hid, TW_APP_TOUCHSCREEN);
    const struct tw_digi *d;
    UCHAR *b = X->Binding;
    ULONG bytes, usage, declared = RDCH_UNKNOWN, served = RDCH_UNKNOWN, slots;
    const struct rdch_hid_application *facts;
    rdch_u32 captureId = 0;
    unsigned i, app;

    if (selected < 0) selected = tw_hid_find(&X->Hid, TW_APP_TOUCHPAD);
    if (selected < 0) selected = tw_hid_find(&X->Hid, TW_APP_PEN);
    d = &X->Hid.d[selected];
    usage = d->app == TW_APP_TOUCHSCREEN ? 4 : d->app == TW_APP_TOUCHPAD ? 5 : 2;
    RtlZeroMemory(b, RDCH_SN_BINDING_SIZE);
    rdch_put32(b + RDCH_SN_BIND_MODE, X->Native ? 1 : 2);
    rdch_put32(b + RDCH_SN_BIND_PAGE, 13);
    rdch_put32(b + RDCH_SN_BIND_USAGE, usage);
    rdch_put32(b + RDCH_SN_BIND_ID, d->repid);
    rdch_put32(b + RDCH_SN_BIND_READ, X->ReadLen);
    rdch_put32(b + RDCH_SN_BIND_LONGEST, X->ReportLen);
    rdch_put32(b + RDCH_SN_BIND_CONTACTS, RDCH_UNKNOWN);
    rdch_put32(b + RDCH_SN_BIND_SERVED, RDCH_UNKNOWN);
    {
        const struct tw_slot *slot = &d->s[0];
        const struct tw_field *fields[] = { &slot->tip, &slot->range, &slot->id, &slot->x,
            &slot->y, &slot->w, &slot->h, &slot->press, &d->count, &d->scan, &d->btn[0] };
        for (i = 0; i < RTL_NUMBER_OF(fields); i++) {
            const struct tw_field *f = fields[i];
            UCHAR *field = b + RDCH_SN_BIND_FIELDS + i * RDCH_SN_BIND_FIELD_SIZE;
            if (f->off >= 0) {
                rdch_put16(field + RDCH_SN_BIND_FIELD_OFFSET, (USHORT)f->off);
                rdch_put16(field + RDCH_SN_BIND_FIELD_BITS, f->size);
            }
        }
    }
    KeWaitForSingleObject(&g_SnapshotStartGate, Executive, KernelMode, FALSE, NULL);
    bytes = SnapshotDescriptor(g_StartDescriptors.report, X->Rd, X->ReportBytes,
                               X->RdLen, X->ReportStatus);
    SnapshotBlock(&original, RDCH_SN_REPORT_DESC, g_StartDescriptors.report, bytes);
    SnapshotBlock(&binding, RDCH_SN_BINDING, b, RDCH_SN_BINDING_SIZE);
    X->CaptureLength = rdch_hid_capture_length(&g_StartHid, &original, &binding, &captureId);
    if (X->RdLen > RDCH_SN_REPORT_DESC_MAX)
        rdch_hid_dump(NULL, &g_StartHid, X->Rd, X->RdLen);
    app = g_StartHid.input_app[d->repid];
    if (d->app == TW_APP_PEN && app && app <= g_StartHid.apps &&
        g_StartHid.app[app - 1].usage == 0x000D0001UL) {
        /* The touch core also binds a pen under the Digitizer application. */
        rdch_put32(b + RDCH_SN_BIND_USAGE, 1);
        if (X->RdLen <= RDCH_SN_REPORT_DESC_MAX)
            X->CaptureLength = rdch_hid_capture_length(&g_StartHid, &original, &binding, &captureId);
    }
    if (FeatureLength && rdch_hid_feature_safe(&g_StartHid, X->Hid.maxc_id, FeatureLength)) {
        X->StartFeature[RDCH_SN_FEAT_LENGTH] = (UCHAR)FeatureLength;
        RtlCopyMemory(X->StartFeature + RDCH_SN_FEAT_DATA, Feature, FeatureLength);
        X->FeatureBytes += FeatureLength;
    }
    X->CaptureInputMask = 0;
    if (g_StartHid.original_valid) {
        unsigned i;
        for (i = 0; i < (unsigned)X->Hid.ndigi; ++i) {
            unsigned id = X->Hid.d[i].repid;
            unsigned inputApp = g_StartHid.input_app[id];
            if (g_StartHid.input_valid[id] && inputApp && inputApp <= g_StartHid.apps)
                X->CaptureInputMask |= 1UL << i;
        }
    }
    X->CaptureId = captureId;
    X->Keyboard = (BOOLEAN)g_StartHid.keyboard;
    X->TransferSafe = g_StartHid.original_valid && !X->Keyboard;
    if (!g_StartHid.original_valid) X->CaptureLength = 0;
    if (X->Panel) {
        /* These reports are made here: the device report shows the panel's own counts. */
        X->CaptureLength = 0;
        X->TransferSafe = FALSE;
    }
    slots = RDCH_UNKNOWN;
    facts = rdch_hid_application(&g_StartHid, b);
    if (g_StartHid.original_valid && facts && app && app <= g_StartHid.apps &&
        facts == &g_StartHid.app[app - 1]) {
        if (facts->fingers && facts->finger_inputs == facts->fingers && facts->finger_id == d->repid)
            slots = facts->fingers;
        else if (!facts->fingers && d->nslots < TW_MAXSLOTS)
            slots = d->nslots;
        if (X->Maxc && facts->maximum_id == X->Hid.maxc_id &&
            facts->maximum_size == X->Hid.maxc.size &&
            facts->maximum_bit == X->Hid.maxc.off + (X->Hid.anyid ? 8 : 0))
            declared = X->Maxc;
        else if (!facts->contact_max && d->count.off < 0)
            declared = slots;
        if (X->Native) served = d->count.off >= 0 ? declared : slots;
        else if (d->nslots) {
            served = d->nslots;
            if (d->count.off >= 0 && d->count.size) {
                ULONG bits = d->count.size - d->count.sign;
                ULONG count = (1UL << min(bits, 4)) - 1;
                /* A zero count with no partial frame consumes every packet slot. */
                served = min(TW_MAXSLOTS, max(served, count));
            }
        }
    }
    rdch_put32(b + RDCH_SN_BIND_CONTACTS, declared);
    rdch_put32(b + RDCH_SN_BIND_SERVED, served);
    if (X->Keyboard) rdch_put32(b + RDCH_SN_BIND_FLAGS, RDCH_SN_BIND_KEYBOARD);
    if (g_StartHid.original_valid && g_StartHid.apps > (unsigned)X->Hid.ndigi)
        rdch_put32(b + RDCH_SN_BIND_IGNORED, g_StartHid.apps - X->Hid.ndigi);
    KeSetEvent(&g_SnapshotStartGate, 0, FALSE);
}

static void SaveRefusedStart(DEVX *X, ULONG Step, ULONG Reason, ULONG Detail, ULONG Detail2,
                             ULONG UptimeMs)
{
    struct rdch_snapshot_block blocks[4], refusal;
    struct rdch_snapshot header = {RDCH_DRV_TOUCH, RDCH_SN_SCOPE_DRIVER, 0, RDCH_SN_F_REFUSED, 0};
    unsigned i, count, used = RDCH_SN_REF_BLOCKS;
    ULONG bytes;
    KIRQL irql;
    HANDLE key;
    KEVENT delay;
    LARGE_INTEGER wait;
    NTSTATUS st;
    UNICODE_STRING name;
    KeWaitForSingleObject(&g_SnapshotStartGate, Executive, KernelMode, FALSE, NULL);
    rdch_put32(g_RefusedPayload + RDCH_SN_REF_STEP, Step);
    rdch_put32(g_RefusedPayload + RDCH_SN_REF_REASON, Reason);
    rdch_put32(g_RefusedPayload + RDCH_SN_REF_DETAIL, Detail);
    rdch_put32(g_RefusedPayload + RDCH_SN_REF_DETAIL2, Detail2);
    rdch_put32(g_RefusedPayload + RDCH_SN_REF_UPTIME, UptimeMs);
    count = SnapshotDescriptors(X, &g_StartDescriptors, blocks);
    for (i = 0; i < count; i++) {
        struct rdch_snapshot_block *b = blocks + i;
        if (b->type == RDCH_SN_USB_CONFIG && X->ConfigHeadBytes &&
            rdch_sn_block_read(b, RDCH_SN_USB_CONFIG) != RDCH_READ_OK) {
            UCHAR *config = g_StartDescriptors.config;
            rdch_put32(config + RDCH_SN_CFG_FLAGS, 0);
            RtlCopyMemory(config + RDCH_SN_CFG_DATA, &X->ConfigHead, X->ConfigHeadBytes);
            b->length = RDCH_SN_CFG_DATA + X->ConfigHeadBytes;
        }
        used += rdch_sn_block_write(g_RefusedPayload + used, sizeof(g_RefusedPayload) - used, blocks + i);
    }
    SnapshotBlock(&refusal, RDCH_SN_REFUSED_START, g_RefusedPayload, used);
    if (rdch_sn_block_read(&refusal, RDCH_SN_REFUSED_START) != RDCH_READ_OK) {
        KeSetEvent(&g_SnapshotStartGate, 0, FALSE);
        return;
    }
    bytes = rdch_snapshot_write(g_RefusedValue, sizeof(g_RefusedValue), &header, &refusal, 1);
    KeAcquireSpinLock(&g_DiagLock, &irql);
    RtlCopyMemory(g_LastRefused, g_RefusedPayload, used);
    g_LastRefusedBytes = used;
    g_LastRefusedOwner = X->DiagIndex;
    KeReleaseSpinLock(&g_DiagLock, irql);
    RtlInitUnicodeString(&name, L"RdcHidRefusedStart");
    KeInitializeEvent(&delay, NotificationEvent, FALSE);
    wait.QuadPart = -CAPTURE_RETRY_DELAY;
    for (i = 0; ; i++) {
        st = OpenDriverKey(X, KEY_SET_VALUE, &key);
        if (NT_SUCCESS(st)) {
            st = ZwSetValueKey(key, &name, 0, REG_BINARY, g_RefusedValue, bytes);
            ZwClose(key);
        }
        if (i == CAPTURE_RETRY_LIMIT ||
            (st != STATUS_INSUFFICIENT_RESOURCES && st != STATUS_NO_MEMORY &&
             st != STATUS_DEVICE_BUSY && st != STATUS_IO_TIMEOUT &&
             st != STATUS_REGISTRY_IO_FAILED && st != STATUS_RETRY)) break;
        KeWaitForSingleObject(&delay, Executive, KernelMode, FALSE, &wait);
    }
    KeSetEvent(&g_SnapshotStartGate, 0, FALSE);
    if (!NT_SUCCESS(st)) LogCaptureFailure(X, "write", st);
}

/* RefusalGate serializes passive registry work for this device. */
static NTSTATUS ClearRefusedStart(DEVX *X)
{
    HANDLE key;
    UNICODE_STRING name;
    NTSTATUS st;
#ifdef RDCTOUCH_NT_CONTROL
    st = OpenDriverKey(X, KEY_SET_VALUE, &key);
#else
    KEY_VALUE_PARTIAL_INFORMATION query;
    ULONG size;
    st = OpenDriverKey(X, KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
#endif
    if (!NT_SUCCESS(st)) return st;
    RtlInitUnicodeString(&name, L"RdcHidRefusedStart");
#ifdef RDCTOUCH_NT_CONTROL
    st = ZwDeleteValueKey(key, &name);
#else
    st = ZwQueryValueKey(key, &name, KeyValuePartialInformation, &query, sizeof(query), &size);
    /* WDM 1.0 on 98 has no value deletion export. Invalidate the saved answer. */
    if (st == STATUS_BUFFER_OVERFLOW || st == STATUS_BUFFER_TOO_SMALL ||
        (NT_SUCCESS(st) && query.DataLength))
        st = ZwSetValueKey(key, &name, 0, REG_BINARY, &query, 0);
#endif
    ZwClose(key);
    return st == STATUS_OBJECT_NAME_NOT_FOUND ? STATUS_SUCCESS : st;
}

static void CaptureStartRefusal(DEVX *X, ULONG Step, ULONG Reason, NTSTATUS Status,
                                ULONG Detail, ULONG Detail2, ULONG ReasonBit, const char *Text)
{
    ULONG uptime;
    KeWaitForSingleObject(&X->RefusalGate, Executive, KernelMode, FALSE, NULL);
    uptime = NowMs();
    WriteRefusal(X, Step, Reason, Status, Detail, Detail2, 0, ReasonBit,
                 0, 0, Text, FALSE, FALSE, uptime);
    SaveRefusedStart(X, Step, Reason, Detail, Detail2, uptime);
    KeSetEvent(&X->RefusalGate, 0, FALSE);
}

static NTSTATUS StartRefused(DEVX *X, NTSTATUS Status, ULONG Detail)
{
    ULONG reason, step, detail2 = 0, reasonBit;
    const char *text;
    if (Status == STATUS_INSUFFICIENT_RESOURCES ||
        (Status == STATUS_NO_MEMORY && Detail != TOUCH_DETAIL_WORKER)) {
        reason = RDCH_REASON_NO_MEMORY;
        step = RDCH_STEP_SYSTEM;
        detail2 = Detail = 0;
        reasonBit = 1UL << 2;
        text = "no memory";
    } else if (!Detail) {
        reason = RDCH_REASON_TOUCH_COLLECTION;
        step = RDCH_STEP_IDENTIFY;
        Detail = X->CollectionUsage >> 16;
        detail2 = X->CollectionUsage & 0xFFFF;
        reasonBit = 1UL << 3;
        text = "not a touch collection this driver serves";
    } else {
        reason = RDCH_REASON_OTHER;
        step = RDCH_STEP_OTHER;
        reasonBit = 1UL << 4;
        text = Detail == TOUCH_DETAIL_CONFIG ? "the device's configuration failed" :
            Detail == TOUCH_DETAIL_READ_LENGTH ? "read length above one page" :
            Detail == TOUCH_DETAIL_WORKER ? "worker thread not created" :
            Detail == TOUCH_DETAIL_INPUT_GONE ? "device disconnected during input setup" :
            Detail == TOUCH_DETAIL_PROFILE ? "profile not served by this driver yet" :
            Detail == TOUCH_DETAIL_PROGRAM ? "start program failed" :
            "report descriptor unreadable or invalid";
    }
    CaptureStartRefusal(X, step, reason, Status, Detail, detail2, reasonBit, text);
    Evidence(X, RDCH_STATE_DECLINED, reason);
    return Status;
}

static ULONG NextFillGeneration(void)
{
    ULONG generation = (ULONG)InterlockedIncrement(&g_FillGeneration);
    if (!generation) generation = (ULONG)InterlockedIncrement(&g_FillGeneration);
    return generation;
}

#ifndef RDCTOUCH_NT_CONTROL
static void ResolveHosted95Root(DEVX *X);
#endif
static void StartCapture(DEVX *X, const struct rdch_cal_record *Record);
static BOOLEAN ReadStartCalibration(DEVX *X, struct rdch_cal_record *Record,
                                    BOOLEAN *SealVerified);

static NTSTATUS Start(DEVX *X, BOOLEAN *BindingRefused)
{
    NTSTATUS st;
    ULONG detail;
    BOOLEAN fallback, enabled;
    UCHAR kinds = 0;
    char t[120];
    UCHAR fb[16];
    ULONG featureLength = 0;
    struct rdch_cal_record fit;
    BOOLEAN haveFit, sealVerified;
    int n;
    KIRQL irql;
    HANDLE thread;
#ifdef RDCTOUCH_NT_CONTROL
    OBJECT_ATTRIBUTES attrs;
#endif
    KeAcquireSpinLock(&X->Lock, &irql);
    X->ReadGone = FALSE;
    X->FitRevision = 0;
    X->FitSealVerified = FALSE;
    ++X->FitSequence;
    KeReleaseSpinLock(&X->Lock, irql);
    RtlZeroMemory(&X->Dd, sizeof(X->Dd));
    X->Hid.ndigi = 0;
    X->Maxc = 0;
    X->HidVersion = 0;
    X->RdLen = X->ReadLen = X->CollectionUsage = 0;
    X->CaptureClearPending = FALSE;
    X->UsbSpeed = RDCH_SN_USB_UNKNOWN;
    X->DeviceBytes = X->ConfigHeadBytes = X->ConfigBytes = X->ReportBytes = X->FeatureBytes = 0;
    X->CaptureLength = X->CaptureNext = X->CaptureCount = 0;
    X->ConfigValidated = X->ReportRequested = X->Keyboard = X->TransferSafe = FALSE;
    X->Iface = X->UsbClass = X->UsbSubclass = X->UsbProtocol = 0;
    X->Mi = TB_MI_WHOLE;
    X->ProfileClass = -1;
    X->Profile = NULL;
    X->Program = NULL;
    X->ProgramSteps = 0;
    X->PanelPackets = X->PanelDropped = X->PanelLost = X->AckFailures = 0;
    X->AcksOwed = 0;
    RtlZeroMemory(X->PanelFirmware, sizeof(X->PanelFirmware));
    RtlZeroMemory(X->ProfileBlock, sizeof(X->ProfileBlock));
    X->Alternate = X->Endpoint = RDCH_SN_USB_UNKNOWN;
    RtlZeroMemory(&X->ConfigHead, sizeof(X->ConfigHead));
    RtlZeroMemory(X->Transfers, sizeof(X->Transfers));
#ifndef RDCTOUCH_NT_CONTROL
    if (g_Hosted95) ResolveHosted95Root(X);
    LoadStartLevel(X);
#endif
    st = Configure(X, &detail, BindingRefused);
    if (!NT_SUCCESS(st)) return StartRefused(X, st, detail);
    ReadCalibrationId(X);
    if (!ReadReportSizes(X)) {
        *BindingRefused = TRUE;
        return StartRefused(X, STATUS_DEVICE_CONFIGURATION_ERROR, TOUCH_DETAIL_REPORT);
    }
    tw_hid_parse(&X->Hid, X->Rd, (int)X->RdLen);
    if (!tw_hid_is_touch(&X->Hid)) {
        *BindingRefused = TRUE;
        return StartRefused(X, STATUS_DEVICE_CONFIGURATION_ERROR, 0);
    }
    if (tw_hid_find(&X->Hid, TW_APP_TOUCHSCREEN) >= 0) kinds |= 1 << RDCH_ST_KIND_SCREEN;
    if (tw_hid_find(&X->Hid, TW_APP_PEN) >= 0) kinds |= 1 << RDCH_ST_KIND_PEN;
    if (!kinds) kinds = 1 << RDCH_ST_KIND_REFUSAL;
    (void)LoadConfig(X, &X->Cfg, &enabled);
    KeAcquireSpinLock(&X->Lock, &irql);
    X->StatusKinds = kinds;
    X->Enabled = enabled;
    /* The INF supplies the host policy for automatic mode. */
    X->Native = (X->Cfg.flags & TWF_NATIVE) != 0;
    KeReleaseSpinLock(&X->Lock, irql);
    if (X->Native) X->NativeHid = X->Hid;
    X->NativeDown = X->InputPenDown = X->DeliveredPenDown = 0;
    X->NativeContact = X->NativePenTip = X->NativeFrameTip = 0;
    RtlZeroMemory(X->NativeActivityEpoch, sizeof(X->NativeActivityEpoch));
    X->ActivityEpoch = 0;
    X->GestureOwner = 0;
    ClearPenOwner(X);
    RtlZeroMemory(X->MousePosition, sizeof(X->MousePosition));
    RtlZeroMemory(X->NativeFrame, sizeof(X->NativeFrame));
    RtlZeroMemory(X->DeliveredFrame, sizeof(X->DeliveredFrame));
    RtlZeroMemory(X->DroppedFrame, sizeof(X->DroppedFrame));
    st = AllocateReader(X);
    if (!NT_SUCCESS(st)) {
        *BindingRefused = st == STATUS_DEVICE_CONFIGURATION_ERROR;
        return StartRefused(X, st, X->ReadLen > MAX_READ ? TOUCH_DETAIL_READ_LENGTH : TOUCH_DETAIL_REPORT);
    }
    tw_fmt(t, sizeof(t), "USB %4x:%4x, report descriptor %u bytes, %u collection(s), %s mode",
           (unsigned long)X->Dd.idVendor, (unsigned long)X->Dd.idProduct, (unsigned long)X->RdLen,
           (unsigned long)X->Hid.ndigi, X->Native ? "native" : "translate");
    Log(RDCH_LEVEL_NORMAL, X, t);
    if (!BuildProgram(X)) return StartRefused(X, STATUS_INSUFFICIENT_RESOURCES, 0);
    st = ProgramInput(X, FALSE, &fallback);
    if (!NT_SUCCESS(st))
        return StartRefused(X, st, st == STATUS_DEVICE_NOT_CONNECTED ? TOUCH_DETAIL_INPUT_GONE :
                            TOUCH_DETAIL_PROGRAM);
    X->Maxc = !X->Panel ? 0 : !X->Panel->Model ? 1 : X->Panel->Twc.is_touch ? X->Panel->Twc.ncontacts : 0;
    if (!X->Panel && X->Hid.maxc.off >= 0) {
        n = tw_hid_feature_len(&X->Hid, X->Hid.maxc_id);
        if (n > 0 && n <= (int)sizeof(fb)) {
            int received = RunStartSteps(X, fb, &st);
            UCHAR *feature = X->StartFeature;
            RtlZeroMemory(feature, RDCH_SN_FEAT_DATA);
            feature[RDCH_SN_FEAT_ID] = X->Hid.maxc_id;
            rdch_put16(feature + RDCH_SN_FEAT_PAGE, 13);
            rdch_put16(feature + RDCH_SN_FEAT_USAGE, 0x55);
            if (NT_SUCCESS(st) &&
                (received != n || (X->Hid.anyid && fb[0] != X->Hid.maxc_id)))
                st = STATUS_DEVICE_DATA_ERROR;
            rdch_put32(feature + RDCH_SN_FEAT_STATUS, st);
            X->FeatureBytes = RDCH_SN_FEAT_DATA;
            if (NT_SUCCESS(st)) {
                featureLength = (ULONG)received;
                X->Maxc = (UCHAR)tw_hid_maxc_value(&X->Hid, fb, n);
                tw_fmt(t, sizeof(t), "Contact Count Maximum %u", (unsigned long)X->Maxc);
                Log(RDCH_LEVEL_DIAG, X, t);
            }
            if (st == STATUS_DEVICE_NOT_CONNECTED) return StartRefused(X, st, TOUCH_DETAIL_INPUT_GONE);
        }
    }
    tw_engine_init(&X->Eng, &X->Cfg, Emit, EngLog, X);
    X->KeysOwner = X->PointerOwner[0] = X->PointerOwner[1] = 0;
    X->LastKeys = X->LastKey = 0;
    RtlZeroMemory(&X->LastPointer, sizeof(X->LastPointer));
    X->Releases = 0;
    X->Qh = X->Qt = 0;
    X->ReportPending = FALSE;
#ifndef RDCTOUCH_NT_CONTROL
    X->Placed = FALSE;
    ScreenStart(X);
#endif
    st = BuildUp(X);
    if (!NT_SUCCESS(st)) return StartRefused(X, st, TOUCH_DETAIL_REPORT);
    GroupRead(X);
    KeClearEvent(&X->WorkerReady);
#ifndef RDCTOUCH_NT_CONTROL
    KeClearEvent(&X->WorkerEnded);
#endif
    KeClearEvent(&X->Work);
#ifdef RDCTOUCH_NT_CONTROL
    InitializeObjectAttributes(&attrs, NULL, TOUCH_KERNEL_HANDLE, NULL, NULL);
    st = PsCreateSystemThread(&thread, SYNCHRONIZE, &attrs, NULL, NULL, DeviceWorker, X);
#else
    /* NTKERN of Windows 98 SE refuses object attributes (STATUS_INVALID_PARAMETER_3)
     * and SYNCHRONIZE as the access (STATUS_INVALID_PARAMETER_2).
     */
    st = PsCreateSystemThread(&thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, DeviceWorker, X);
#endif
    if (!NT_SUCCESS(st)) return StartRefused(X, st, TOUCH_DETAIL_WORKER);
    ZwClose(thread);
    KeWaitForSingleObject(&X->WorkerReady, Executive, KernelMode, FALSE, NULL);
    if (!X->Enabled) {
        KeWaitForSingleObject(&X->RefusalGate, Executive, KernelMode, FALSE, NULL);
        /* A saved refusal starts a new attempt. An unsaved one still needs its retry. */
        KeAcquireSpinLock(&X->Lock, &irql);
        if (X->SettingSaved) X->SettingSaved = X->SettingRefused = FALSE;
        KeReleaseSpinLock(&X->Lock, irql);
        UpdateSettingRefusal(X);
        KeSetEvent(&X->RefusalGate, 0, FALSE);
    } else if (!fallback) ClearRefusal(X, FALSE);
#ifdef RDCTOUCH_NT_CONTROL
    X->UsbSpeed = QueryUsbSpeed(X);
#endif
    PrepareSnapshot(X, fb, featureLength);
#ifndef RDCTOUCH_NT_CONTROL
    if (Hosted()) RdchWheelDevice(TRUE);
#endif
    KeWaitForSingleObject(&X->RefusalGate, Executive, KernelMode, FALSE, NULL);
    st = ClearRefusedStart(X);
    KeSetEvent(&X->RefusalGate, 0, FALSE);
    haveFit = ReadStartCalibration(X, &fit, &sealVerified);
    EvidenceRunning(X);
    KeAcquireSpinLock(&X->Lock, &irql);
    X->CaptureClearPending = !NT_SUCCESS(st);
    X->ReadFailures = X->ReadCancels = 0;
    X->ResetRequested = X->RestoreNeeded = X->ResetNeeded = X->BadNativeLogged = FALSE;
    X->ReadRetryOwed = FALSE;
    X->BindingRefused = FALSE;
    X->HaltStatus = STATUS_SUCCESS;
    X->FillGeneration = NextFillGeneration();
    if (haveFit && tw_cal_set_fit(&X->Eng, &fit)) {
        X->FitRevision = fit.revision;
        X->FitRotation = fit.rotation;
        X->FitSealVerified = sealVerified;
        ++X->FitSequence;
    }
    X->ReadAgain = X->ReadHalted = X->Stopping = X->ConfigBusy = FALSE;
    X->Started = TRUE;
    if (X->InD0) GroupJoin(X);
    StartCapture(X, X->FitRevision ? &fit : NULL);
    {
        KIRQL diagIrql;
        KeAcquireSpinLock(&g_DiagLock, &diagIrql);
        if (g_LastRefusedOwner == X->DiagIndex) g_LastRefusedBytes = 0;
        KeReleaseSpinLock(&g_DiagLock, diagIrql);
    }
    HoldRequest(X);                     /* Start owns the admission reference. */
    X->Powered = (BOOLEAN)IsListEmpty(&X->PowerQueue);
#ifndef RDCTOUCH_NT_CONTROL
    X->WheelOn = Hosted();
#endif
    WheelGate(X);
    if (X->Powered) ScheduleRead(X, FALSE);
    if (!X->Powered || X->CaptureClearPending) KeSetEvent(&X->Work, 0, FALSE);
    KeReleaseSpinLock(&X->Lock, irql);
    return STATUS_SUCCESS;
}

static void FreeConfig(DEVX *X, BOOLEAN connected)
{
    if (X->OwnsConfig && connected && !X->ReadGone && X->InD0) {
        URB urb;
        NTSTATUS st;
        RtlZeroMemory(&urb, sizeof(urb));
        UsbBuildSelectConfigurationRequest(&urb, sizeof(struct _URB_SELECT_CONFIGURATION), NULL);
        st = SubmitSync(X, &urb, 2000, FALSE);
        if (!NT_SUCCESS(st)) {
            char line[64];
            tw_fmt(line, sizeof(line), "USB unconfigure request failed (%x)", (ULONG)st);
            Log(RDCH_LEVEL_NORMAL, X, line);
        }
    }
#ifndef RDCTOUCH_NT_CONTROL
    ScreenClose(X);
    X->ScreenRoute = FALSE;
#endif
    X->OwnsConfig = FALSE;
    X->DeviceBytes = X->ConfigHeadBytes = X->ConfigBytes = X->ReportBytes = 0;
    X->ConfigValidated = X->ReportRequested = FALSE;
    if (X->Cd) { ExFreePool(X->Cd); X->Cd = NULL; }
    if (X->Sel) { ExFreePool(X->Sel); X->Sel = NULL; }
    if (X->Rd) { ExFreePool(X->Rd); X->Rd = NULL; }
    if (X->Up) { ExFreePool(X->Up); X->Up = NULL; }
    if (X->NativeQ) { ExFreePool(X->NativeQ); X->NativeQ = NULL; }
    if (X->RdBuf) { ExFreePool(X->RdBuf); X->RdBuf = NULL; }
    if (X->Panel) { ExFreePool(X->Panel); X->Panel = NULL; }
    if (X->Pass) { ExFreePool(X->Pass); X->Pass = NULL; }
    X->Out = NULL;
}

static void UnlistDevice(DEVX *X);

static void Stop(DEVX *X, BOOLEAN connected, BOOLEAN removed)
{
    KIRQL irql, slotIrql = PASSIVE_LEVEL;
    ULONG releases;
    BOOLEAN unlist = X->SurpriseRemoved || removed;
#ifndef RDCTOUCH_NT_CONTROL
    BOOLEAN wheel;
#endif
    LIST_ENTRY reads;
    InitializeListHead(&reads);
    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    if (unlist) KeAcquireSpinLock(&g_SlotLock, &slotIrql);
    KeAcquireSpinLock(&X->Lock, &irql);
    rdch_cap_stop(&X->Capture);
#ifndef RDCTOUCH_NT_CONTROL
    ScreenClose(X);
#endif
    releases = !X->Stopping;
    X->Stopping = TRUE;
    X->ConfigBusy = TRUE;
    X->FitRevision = 0;
    X->FitSealVerified = FALSE;
    ++X->FitSequence;
    X->Powered = FALSE;
    WheelGate(X);
#ifndef RDCTOUCH_NT_CONTROL
    wheel = X->WheelOn;
    X->WheelOn = FALSE;
#endif
    GroupLeave(X);
    X->Group.tag = NULL;
    TakeReads(X, &reads);
    if (X->ReadTimed && KeCancelTimer(&X->RetryTimer)) {
        X->ReadTimed = X->ReadScheduled = FALSE;
        releases++;
    }
    if (X->TimerOn && KeCancelTimer(&X->Timer)) {
        X->TimerOn = FALSE;
        releases++;
    }
    if (X->Worker) KeSetEvent(&X->Work, 0, FALSE);
    if (unlist) UnlistDevice(X);
    KeReleaseSpinLock(&X->Lock, irql);
    if (unlist) KeReleaseSpinLock(&g_SlotLock, slotIrql);
    KeSetEvent(&g_ControlGate, 0, FALSE);
#ifndef RDCTOUCH_NT_CONTROL
    if (wheel) {
        RdchWheelDevice(FALSE);         /* a reader's request ends with the last screen */
        RdchWheelDeliver();
    }
#endif
    while (releases) {
        releases--;
        ReleaseRequest(X);
    }
    CompleteDisconnectedReads(X, &reads);
    if (X->Worker) {
#ifdef RDCTOUCH_NT_CONTROL
        KeWaitForSingleObject(X->Worker, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(X->Worker);
#else
        KEVENT never;
        LARGE_INTEGER wait;

        KeWaitForSingleObject(&X->WorkerEnded, Executive, KernelMode, FALSE, NULL);
        /* Give the worker time to reach PsTerminateSystemThread after its signal. */
        wait.QuadPart = -100000;
        KeInitializeEvent(&never, NotificationEvent, FALSE);
        KeWaitForSingleObject(&never, Executive, KernelMode, FALSE, &wait);
#endif
        X->Worker = NULL;
    }
    KeWaitForSingleObject(&X->Idle, Executive, KernelMode, FALSE, NULL);
    WaitPowerClear(X);
    /* An admitted USB request can report removal while Stop waits. */
    KeAcquireSpinLock(&X->Lock, &irql);
    X->Started = FALSE;
    if (!X->ReadGone) EvidenceStopped(X, FALSE);
    KeReleaseSpinLock(&X->Lock, irql);
    FreeConfig(X, connected);
    EndConfig(X, removed);
}

/* Drop pre-transition output; release only buttons or keys already sent. */
static void SetField(UCHAR *Report, ULONG Bytes, const struct tw_field *Field, LONG Value)
{
    ULONG i, bit;
    if (Field->off < 0) return;
    for (i = 0; i < Field->size && i < 32; i++) {
        bit = (ULONG)Field->off + i;
        if ((bit >> 3) < Bytes && (((ULONG)Value >> i) & 1))
            Report[bit >> 3] |= (UCHAR)(1 << (bit & 7));
    }
}

/* Under Lock, with an empty queue: in native mode the releases are reports of the
 * device's own form. One frame for each collection that holds something, naming its
 * contacts where they were, with every tip, range and button off. */
static void ReleaseNative(DEVX *X)
{
    int di, k;
    BOOLEAN any = FALSE;
    if (X->Panel) {
        /* A panel's lift is ReleasePanel's, queued already; with none queued
         * nothing is being released. */
        if (X->Qh == X->Qt) X->Releasing = FALSE;
        return;
    }
    for (di = 0; di < X->Hid.ndigi; di++) {
        const struct tw_digi *d = &X->Hid.d[di];
        const NATIVE_HELD *h = &X->Held[di];
        ULONG prefix = X->Hid.anyid ? 1 : 0;
        ULONG bytes = (X->ReportBits[REPORT_INPUT][d->repid] + 7UL) / 8 + prefix;
        UCHAR *report = X->NativeScratch, *fields = report + prefix;
        /* A device without a count has all its contacts in one report, each in its place. */
        int n = h->n, at = 0, step = d->count.off < 0 ? NATIVE_CONTACTS : d->nslots ? d->nslots : 1;
        if (!n && !h->buttons) continue;
        any = TRUE;
        ++X->NativeFrame[di];
        do {
            RtlZeroMemory(report, bytes);
            if (prefix) report[0] = d->repid;
            SetField(fields, bytes - prefix, &d->count, at ? 0 : n);
            for (k = 0; k < step && at + k < n; k++) {
                const struct tw_slot *f = &d->s[d->count.off < 0 ? h->c[at + k].slot : k];
                SetField(fields, bytes - prefix, &f->id, h->c[at + k].id);
                if (d->app != TW_APP_MOUSE || !d->rel) {
                    SetField(fields, bytes - prefix, &f->x, h->c[at + k].x);
                    SetField(fields, bytes - prefix, &f->y, h->c[at + k].y);
                }
                SetField(fields, bytes - prefix, &f->w, h->c[at + k].w);
                SetField(fields, bytes - prefix, &f->h, h->c[at + k].h);
                SetField(fields, bytes - prefix, &f->conf, h->c[at + k].conf);
            }
            QueueNative(X, report, bytes, di, X->NativeFrame[di], (BOOLEAN)(at != 0), TRUE);
            at += step;
        } while (at < n);
    }
    if (!any) X->Releasing = FALSE;
}

static void ResetReports(DEVX *X, BOOLEAN KeepNativeFrame)
{
    int i;
    X->ResettingReports = TRUE;
    tw_engine_reset(&X->Eng);
    X->ResettingReports = FALSE;
    X->Eng.st.rawdown = 0;
    X->GestureOwner = 0;
    ClearPenOwner(X);
    ResetPenPartials(X);
    X->ActivityEpoch = 0;
    RtlZeroMemory(X->NativeActivityEpoch, sizeof(X->NativeActivityEpoch));
    RtlZeroMemory(X->MousePosition, sizeof(X->MousePosition));
    /* Drain still owes queued native releases and other collections' input. */
    if (!X->Native || !KeepNativeFrame) X->Qh = X->Qt = 0;
    X->ReportPending = FALSE;
#ifndef RDCTOUCH_NT_CONTROL
    if (X->WheelRest) X->WheelRest = 2;
    X->Placed = FALSE;
#endif
    if (!X->Native)
        for (i = 0; i < X->Hid.ndigi; ++i) ResetCollectionInput(X, i);
    else if (!KeepNativeFrame) tw_hid_restart(&X->Hid);
    if (!KeepNativeFrame) tw_hid_restart(&X->NativeHid);
    /* Rebuild the debt from delivered state so another halt keeps only unpaid releases. */
    X->Releases = 0;
    if (!X->Native) {
        if (X->LastKeys || X->LastKey) X->Releases |= RELEASE_KEYS;
        if (X->LastPointer[0].buttons) X->Releases |= RELEASE_ABS;
        if (X->LastPointer[1].buttons) X->Releases |= RELEASE_REL;
    } else if (X->Releasing && !KeepNativeFrame) {
        ReleaseNative(X);               /* again if a power-down emptied the queue */
    }
    GroupLift(X);
}

/* ---------------------------------------------------------------- HID IOCTLs */
static NTSTATUS BeginUsbRequest(DEVX *X)
{
    KIRQL irql;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    KeAcquireSpinLock(&X->Lock, &irql);
    if (!ReaderReady(X)) {
        KeReleaseSpinLock(&X->Lock, irql);
        return STATUS_DEVICE_NOT_READY;
    }
    BeginSubmission(X);
    KeReleaseSpinLock(&X->Lock, irql);
    return STATUS_SUCCESS;
}

static void EndUsbRequest(DEVX *X)
{
    KIRQL irql;
    KeAcquireSpinLock(&X->Lock, &irql);
    EndSubmission(X);
    KeReleaseSpinLock(&X->Lock, irql);
    ReleaseRequest(X);
}

static NTSTATUS NativeReport(DEVX *X, PIRP Irp, HID_XFER_PACKET *pk, BOOLEAN Get, ULONG Type)
{
    USHORT bits = X->ReportBits[Type][pk->reportId];
    ULONG len, prefix = X->Hid.anyid ? 0 : 1;
    USHORT value = (USHORT)(((Type + 1) << 8) | pk->reportId);
    UCHAR *report;
    NTSTATUS st;
    int transferred;
    if (!bits) return STATUS_NOT_SUPPORTED;
    if (X->Panel) {
        /* The descriptor is this driver's, so nothing is asked of the device. */
        if (!Get || Type != REPORT_FEATURE ||
            pk->reportId != (X->Panel->Model ? TWC_ID_MAXIMUM : TB_PANEL_MAXIMUM) || !X->Maxc)
            return STATUS_NOT_SUPPORTED;
        if (pk->reportBufferLen < 2) return STATUS_BUFFER_TOO_SMALL;
        pk->reportBuffer[0] = pk->reportId;
        pk->reportBuffer[1] = X->Maxc;
        Irp->IoStatus.Information = 2;
        return STATUS_SUCCESS;
    }
    /* Send only the bytes described by the device, even if HidClass pads the
     * collection's buffers to the length of its longest report.
     */
    len = (bits + 7UL) / 8 + (X->Hid.anyid ? 1 : 0);
    if (pk->reportBufferLen < len + prefix) return STATUS_BUFFER_TOO_SMALL;
    report = pk->reportBuffer + prefix;
    st = BeginUsbRequest(X);
    if (!NT_SUCCESS(st)) return st;
    transferred = ClassReq(X, Get, Get ? 0x01 : 0x09, value, report, len, &st);
    EndUsbRequest(X);
    if (!NT_SUCCESS(st)) return st;
    if (transferred != (int)len) return STATUS_DEVICE_DATA_ERROR;
    if (Get && X->Hid.anyid && report[0] != pk->reportId) return STATUS_DEVICE_DATA_ERROR;
    if (Get && prefix) pk->reportBuffer[0] = 0;
    Irp->IoStatus.Information = len + prefix;
    return STATUS_SUCCESS;
}

/* The bytes of a pass-through report with its id, 0 for a report that is not one. */
static ULONG PassLength(const DEVX *X, ULONG Type, UCHAR Id)
{
    return X->Pass ? X->Pass->Map.bytes[Type][Id] : 0;
}

/* A report PassLength knows, as the class request of its type with the device's own id. The
 * copy keeps the caller's buffer as it was. */
static NTSTATUS PassTransfer(DEVX *X, PIRP Irp, HID_XFER_PACKET *pk, BOOLEAN Get, ULONG Type)
{
    ULONG len = PassLength(X, Type, pk->reportId);
    UCHAR device = X->Pass->Map.down[pk->reportId], *report;
    NTSTATUS st;
    int transferred;
    if (pk->reportBufferLen < len) return STATUS_BUFFER_TOO_SMALL;
    report = ExAllocatePool(NonPagedPool, len);
    if (!report) return STATUS_INSUFFICIENT_RESOURCES;
    if (Get) RtlZeroMemory(report, len);
    else RtlCopyMemory(report, pk->reportBuffer, len);
    report[0] = device;
    st = BeginUsbRequest(X);
    if (NT_SUCCESS(st)) {
        transferred = ClassReq(X, Get, Get ? 0x01 : 0x09, (USHORT)(((Type + 1) << 8) | device),
                               report, len, &st);
        EndUsbRequest(X);
        if (NT_SUCCESS(st) && (transferred != (int)len || (Get && report[0] != device)))
            st = STATUS_DEVICE_DATA_ERROR;
    }
    if (NT_SUCCESS(st)) {
        if (Get) {
            RtlCopyMemory(pk->reportBuffer, report, len);
            pk->reportBuffer[0] = pk->reportId;
        }
        Irp->IoStatus.Information = len;
    }
    ExFreePool(report);
    return st;
}

static NTSTATUS FillInfo(DEVX *X, struct tw_info *in, UCHAR Count)
{
    KIRQL irql;
    KeAcquireSpinLock(&X->Lock, &irql);
    if (!ReaderReady(X)) {
        KeReleaseSpinLock(&X->Lock, irql);
        return STATUS_DEVICE_NOT_READY;
    }
    if (X->Capture.lease.value) {
        KeReleaseSpinLock(&X->Lock, irql);
        return STATUS_DEVICE_BUSY;
    }
    tw_info_fill(in, &X->Eng);
    in->flags = TWI_DEVICE | (X->Native ? TWI_NATIVE : 0) | (X->ModeSet ? TWI_MODESET : 0);
    in->ndev = Count;
    in->vid = X->Dd.idVendor;
    in->pid = X->Dd.idProduct;
    in->app = X->Hid.ndigi ? X->Hid.d[0].app : 0;
    in->maxc = X->Maxc;
    KeReleaseSpinLock(&X->Lock, irql);
    return STATUS_SUCCESS;
}

static NTSTATUS FillContacts(DEVX *X, struct tw_touch *t)
{
    KIRQL irql;
    KeAcquireSpinLock(&X->Lock, &irql);
    if (!ReaderReady(X)) {
        KeReleaseSpinLock(&X->Lock, irql);
        return STATUS_DEVICE_NOT_READY;
    }
    if (X->Capture.lease.value) {
        KeReleaseSpinLock(&X->Lock, irql);
        return STATUS_DEVICE_BUSY;
    }
    tw_touch_fill(t, &X->Eng, NowMs());
    t->flags = (tw_u8)(TWI_DEVICE | (X->Native ? TWI_NATIVE : 0));
    KeReleaseSpinLock(&X->Lock, irql);
    return STATUS_SUCCESS;
}

/* X->Lock and X->RefusalGate held. */
static void TakeSettings(DEVX *X, struct tw_config *Config, BOOLEAN Enabled)
{
    BOOLEAN changed = X->Enabled != Enabled;

    ResetReports(X, TRUE);
    X->Enabled = Enabled;
    DropSuppressedNative(X);
    /* Reload cannot change the descriptor hidclass already parsed. */
    Config->flags &= ~TWF_NATIVE;
    if (X->Native) Config->flags |= TWF_NATIVE;
    tw_engine_config(&X->Eng, Config);
    ++X->FitSequence;
    ++X->SettingsTaken;
    if (changed) EvidenceRunning(X);
}

static NTSTATUS RunCommand(DEVX *X, struct tw_cmd *c, BOOLEAN Get)
{
    KIRQL irql;
    BOOLEAN enabled = TRUE;
    NTSTATUS st = STATUS_SUCCESS;
    if (Get) {
        KeAcquireSpinLock(&X->Lock, &irql);
        if (!ReaderReady(X)) {
            KeReleaseSpinLock(&X->Lock, irql);
            return STATUS_DEVICE_NOT_READY;
        }
        RtlZeroMemory(c, sizeof(*c));
        c->magic = TW_MAGIC;
        c->op = TWC_GETCFG;
        c->cfg = X->Eng.cfg;
        KeReleaseSpinLock(&X->Lock, irql);
        return STATUS_SUCCESS;
    }
    if (c->magic != TW_MAGIC) return STATUS_INVALID_PARAMETER;
    if (c->op == TWC_SETCFG || c->op == TWC_LOG) return STATUS_ACCESS_DENIED;
    if (c->op != TWC_RELOAD && c->op != TWC_MARK)
        return STATUS_NOT_SUPPORTED;
    if (c->op == TWC_RELOAD) {
        if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
        KeWaitForSingleObject(&X->ReloadGate, Executive, KernelMode, FALSE, NULL);
        st = LoadConfig(X, &c->cfg, &enabled);
        if (!NT_SUCCESS(st)) {
            KeSetEvent(&X->ReloadGate, 0, FALSE);
            return st;
        }
        /* Keep a recovery decision from replacing the setting transition. */
        KeWaitForSingleObject(&X->RefusalGate, Executive, KernelMode, FALSE, NULL);
    }
    KeAcquireSpinLock(&X->Lock, &irql);
    if (!ReaderReady(X)) st = STATUS_DEVICE_NOT_READY;
    else switch (c->op) {
    case TWC_MARK:
        Log(RDCH_LEVEL_DIAG, X, "test window ready");
        break;
    case TWC_RELOAD:
        TakeSettings(X, &c->cfg, enabled);
        break;
    }
    KeReleaseSpinLock(&X->Lock, irql);
    if (c->op == TWC_RELOAD) {
        if (NT_SUCCESS(st)) UpdateSettingRefusal(X);
        KeSetEvent(&X->RefusalGate, 0, FALSE);
        KeSetEvent(&X->ReloadGate, 0, FALSE);
    }
    if (!NT_SUCCESS(st) || c->op == TWC_MARK) return st;
    Drain(X);
    Log(RDCH_LEVEL_NORMAL, X, "settings changed");
    return STATUS_SUCCESS;
}

static NTSTATUS Feature(DEVX *X, PIRP Irp, HID_XFER_PACKET *pk, BOOLEAN Get)
{
    if (X->VendorUp && pk->reportId == TW_REPID_INFO && Get) {
        struct tw_info in;
        NTSTATUS st;
        if (pk->reportBufferLen < 1 + sizeof(in)) return STATUS_BUFFER_TOO_SMALL;
        st = FillInfo(X, &in, 1);
        if (!NT_SUCCESS(st)) return st;
        pk->reportBuffer[0] = TW_REPID_INFO;
        RtlCopyMemory(pk->reportBuffer + 1, &in, sizeof(in));
        Irp->IoStatus.Information = 1 + sizeof(in);
        return STATUS_SUCCESS;
    }
    if (X->VendorUp && pk->reportId == TW_REPID_TOUCH && Get) {
        struct tw_touch t;
        NTSTATUS st;
        if (pk->reportBufferLen < 1 + sizeof(t)) return STATUS_BUFFER_TOO_SMALL;
        st = FillContacts(X, &t);
        if (!NT_SUCCESS(st)) return st;
        pk->reportBuffer[0] = TW_REPID_TOUCH;
        RtlCopyMemory(pk->reportBuffer + 1, &t, sizeof(t));
        Irp->IoStatus.Information = 1 + sizeof(t);
        return STATUS_SUCCESS;
    }
    if (X->VendorUp && pk->reportId == TW_REPID_CMD) {
        struct tw_cmd c;
        NTSTATUS st;
        if (pk->reportBufferLen < 1 + sizeof(c))
            return Get ? STATUS_BUFFER_TOO_SMALL : STATUS_INVALID_PARAMETER;
        if (!Get) RtlCopyMemory(&c, pk->reportBuffer + 1, sizeof(c));
        st = RunCommand(X, &c, Get);
        if (Get && NT_SUCCESS(st)) {
            pk->reportBuffer[0] = TW_REPID_CMD;
            RtlCopyMemory(pk->reportBuffer + 1, &c, sizeof(c));
            Irp->IoStatus.Information = 1 + sizeof(c);
        }
        return st;
    }
    if (PassLength(X, REPORT_FEATURE, pk->reportId))
        return PassTransfer(X, Irp, pk, Get, REPORT_FEATURE);
    if (!X->Native) return STATUS_NOT_SUPPORTED;
    return NativeReport(X, Irp, pk, Get, REPORT_FEATURE);
}

static NTSTATUS TransferReport(DEVX *X, PIRP Irp, PIO_STACK_LOCATION Sp)
{
    ULONG code = Sp->Parameters.DeviceIoControl.IoControlCode;
    BOOLEAN input = code == IOCTL_HID_GET_INPUT_REPORT;
    BOOLEAN get = input || code == IOCTL_HID_GET_FEATURE;
    BOOLEAN feature = code == IOCTL_HID_GET_FEATURE || code == IOCTL_HID_SET_FEATURE;
    ULONG length = get ? Sp->Parameters.DeviceIoControl.OutputBufferLength :
        Sp->Parameters.DeviceIoControl.InputBufferLength;
    HID_XFER_PACKET *pk;
    KIRQL irql;
    if (length < sizeof(*pk)) return STATUS_BUFFER_TOO_SMALL;
    pk = (HID_XFER_PACKET *)Irp->UserBuffer;
    if (!pk || !pk->reportBuffer || !pk->reportBufferLen) return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&X->Lock, &irql);
    if (X->Stopping || !X->Powered || X->ReadGone ||
        ((feature || X->Native) && !ReaderReady(X))) {
        KeReleaseSpinLock(&X->Lock, irql);
        return STATUS_DEVICE_NOT_READY;
    }
    if (feature) {
        NTSTATUS st;
        /* The worker waits for an admitted feature request before reprogramming. */
        BeginSubmission(X);
        KeReleaseSpinLock(&X->Lock, irql);
        st = Feature(X, Irp, pk, get);
        EndUsbRequest(X);
        return st;
    }
    KeReleaseSpinLock(&X->Lock, irql);
    if (PassLength(X, input ? REPORT_INPUT : REPORT_OUTPUT, pk->reportId))
        return PassTransfer(X, Irp, pk, input, input ? REPORT_INPUT : REPORT_OUTPUT);
    if (input)
        return X->Native ? NativeReport(X, Irp, pk, TRUE, REPORT_INPUT) : STATUS_NOT_SUPPORTED;
    /* Translate mode accepts the keyboard's LED reports without a USB write. */
    return X->Native ? NativeReport(X, Irp, pk, FALSE, REPORT_OUTPUT) : STATUS_SUCCESS;
}

/* USB 2.0 sections 9.4.3 and 9.6.7. HidClass passes the index or string
 * selector in the low word of Type3InputBuffer and the LANGID in the high word.
 */
static NTSTATUS GetString(DEVX *X, PIRP Irp, PIO_STACK_LOCATION Sp, BOOLEAN Indexed)
{
    ULONG_PTR request = (ULONG_PTR)Sp->Parameters.DeviceIoControl.Type3InputBuffer;
    USHORT index = (USHORT)request;
    ULONG max = Sp->Parameters.DeviceIoControl.OutputBufferLength;
    struct _URB_CONTROL_DESCRIPTOR_REQUEST u;
    UCHAR *buf;
    ULONG bytes;
    NTSTATUS st;
    if (!Irp->UserBuffer) return STATUS_INVALID_PARAMETER;
    if (!Indexed) {
        switch (index) {
        case HID_STRING_ID_IMANUFACTURER: index = X->Dd.iManufacturer; break;
        case HID_STRING_ID_IPRODUCT: index = X->Dd.iProduct; break;
        case HID_STRING_ID_ISERIALNUMBER: index = X->Dd.iSerialNumber; break;
        default: return STATUS_INVALID_PARAMETER;
        }
    }
    if (!index || index > 255) return STATUS_INVALID_PARAMETER;
    st = BeginUsbRequest(X);
    if (!NT_SUCCESS(st)) return st;
    buf = ExAllocatePool(NonPagedPool, 255);
    if (!buf) {
        EndUsbRequest(X);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE;
    u.TransferBuffer = buf;
    u.TransferBufferLength = 255;
    u.DescriptorType = USB_STRING_DESCRIPTOR_TYPE;
    u.Index = (UCHAR)index;
    u.LanguageId = (USHORT)(request >> 16);
    st = SubmitSync(X, (PURB)&u, 2000, FALSE);
    EndUsbRequest(X);
    if (NT_SUCCESS(st)) {
        if (u.TransferBufferLength < 2 || buf[0] < 2 || (buf[0] & 1) ||
            buf[0] > u.TransferBufferLength || buf[1] != USB_STRING_DESCRIPTOR_TYPE) {
            st = STATUS_DEVICE_DATA_ERROR;
        } else if (max < buf[0]) {
            st = STATUS_BUFFER_TOO_SMALL;
        } else {
            bytes = buf[0] - 2;
            RtlCopyMemory(Irp->UserBuffer, buf + 2, bytes);
            RtlZeroMemory((UCHAR *)Irp->UserBuffer + bytes, sizeof(WCHAR));
            Irp->IoStatus.Information = bytes + sizeof(WCHAR);
        }
    }
    ExFreePool(buf);
    return st;
}

static NTSTATUS NTAPI DispatchIoctl(PDEVICE_OBJECT D, PIRP Irp)
{
    DEVX *X = DX(D);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG olen = sp->Parameters.DeviceIoControl.OutputBufferLength;
    NTSTATUS st = STATUS_SUCCESS;
    KIRQL irql;
    Irp->IoStatus.Information = 0;
    KeAcquireSpinLock(&X->Lock, &irql);
    if (X->Stopping) {
        KeReleaseSpinLock(&X->Lock, irql);
        Irp->IoStatus.Status = STATUS_DEVICE_NOT_READY;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_DEVICE_NOT_READY;
    }
    HoldRequest(X);
    KeReleaseSpinLock(&X->Lock, irql);
    switch (code) {
    case IOCTL_HID_GET_DEVICE_DESCRIPTOR: {
        HID_DESCRIPTOR hd;
        if (!Irp->UserBuffer) { st = STATUS_INVALID_PARAMETER; break; }
        if (olen < sizeof(hd)) { st = STATUS_BUFFER_TOO_SMALL; break; }
        RtlZeroMemory(&hd, sizeof(hd));
        hd.bLength = sizeof(hd);
        hd.bDescriptorType = HID_HID_DESCRIPTOR_TYPE;
        hd.bcdHID = 0x0111;
        hd.bNumDescriptors = 1;
        hd.DescriptorList[0].bReportType = HID_REPORT_DESCRIPTOR_TYPE;
        hd.DescriptorList[0].wReportLength = (USHORT)X->UpLen;
        RtlCopyMemory(Irp->UserBuffer, &hd, sizeof(hd));
        Irp->IoStatus.Information = sizeof(hd);
        break;
    }
    case IOCTL_HID_GET_REPORT_DESCRIPTOR:
        if (!Irp->UserBuffer) { st = STATUS_INVALID_PARAMETER; break; }
        if (!X->Up) { st = STATUS_DEVICE_NOT_READY; break; }
        if (olen < X->UpLen) { st = STATUS_BUFFER_TOO_SMALL; break; }
        RtlCopyMemory(Irp->UserBuffer, X->Up, X->UpLen);
        Irp->IoStatus.Information = X->UpLen;
        break;
    case IOCTL_HID_GET_DEVICE_ATTRIBUTES: {
        HID_DEVICE_ATTRIBUTES *a = (HID_DEVICE_ATTRIBUTES *)Irp->UserBuffer;
        if (!a) { st = STATUS_INVALID_PARAMETER; break; }
        if (olen < sizeof(*a)) { st = STATUS_BUFFER_TOO_SMALL; break; }
        RtlZeroMemory(a, sizeof(*a));
        a->Size = sizeof(*a);
        a->VendorID = X->Dd.idVendor;
        a->ProductID = X->Dd.idProduct;
        a->VersionNumber = X->Dd.bcdDevice;
        Irp->IoStatus.Information = sizeof(*a);
        break;
    }
    case IOCTL_HID_READ_REPORT:
        /* A halted or gone reader keeps the read queued and cancellable. The
         * 98 SE and Me HID classes send a new read from inside the completion
         * of one that reports the device not connected, so completing it here
         * would recurse without bound (docs/testing/rdctouch-98se-unplug.md).
         */
        KeAcquireSpinLock(&X->Lock, &irql);
        if (X->Stopping || !Irp->UserBuffer) {
            st = X->Stopping ? STATUS_DEVICE_NOT_READY : STATUS_INVALID_PARAMETER;
            KeReleaseSpinLock(&X->Lock, irql);
            break;
        }
        HoldRequest(X);
        IoMarkIrpPending(Irp);
        IoSetCancelRoutine(Irp, ReadCancel);
        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL) {
            KeReleaseSpinLock(&X->Lock, irql);
            CompleteRequest(X, Irp, STATUS_CANCELLED, 0);
        } else {
            InsertTailList(&X->Reads, &Irp->Tail.Overlay.ListEntry);
            KeReleaseSpinLock(&X->Lock, irql);
            Drain(X);
        }
        ReleaseRequest(X);
        return STATUS_PENDING;
    case IOCTL_HID_GET_INPUT_REPORT:
    case IOCTL_HID_GET_FEATURE:
    case IOCTL_HID_SET_FEATURE:
    case IOCTL_HID_WRITE_REPORT:
    case IOCTL_HID_SET_OUTPUT_REPORT:
        st = TransferReport(X, Irp, sp);
        break;
    case IOCTL_HID_ACTIVATE_DEVICE:
    case IOCTL_HID_DEACTIVATE_DEVICE:
        break;
    case IOCTL_HID_GET_STRING:
    case IOCTL_HID_GET_INDEXED_STRING:
        st = GetString(X, Irp, sp, code == IOCTL_HID_GET_INDEXED_STRING);
        break;
    case IOCTL_GET_PHYSICAL_DESCRIPTOR:  /* Only the report descriptor is advertised. */
    case IOCTL_HID_SEND_IDLE_NOTIFICATION_REQUEST:
    default:
        st = STATUS_NOT_SUPPORTED;
        break;
    }
    CompleteRequest(X, Irp, st, (ULONG)Irp->IoStatus.Information);
    return st;
}

#ifdef RDCTOUCH_NT_CONTROL
#define CONTROL_WRITE (FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES | WRITE_DAC | WRITE_OWNER | DELETE)

typedef struct {
    UCHAR Revision, Count;
    SID_IDENTIFIER_AUTHORITY Authority;
    ULONG SubAuthority[2];
} CONTROL_SID;

static CONTROL_SID g_Everyone = { 1, 1, SECURITY_WORLD_SID_AUTHORITY, { 0, 0 } };
static CONTROL_SID g_System = { 1, 1, SECURITY_NT_AUTHORITY, { 18, 0 } };
static CONTROL_SID g_Admins = { 1, 2, SECURITY_NT_AUTHORITY, { 32, 544 } };
static SECURITY_DESCRIPTOR g_ControlSecurity;
static union {
    ACL Header;
    ULONG Buffer[18];  /* ACL header and three allow ACEs for these SIDs. */
} g_ControlAcl;
static NTSTATUS g_ControlSecurityStatus;
static const UCHAR g_WriteOpen;

static NTSTATUS BuildControlSecurity(void)
{
    NTSTATUS st;

    st = RtlCreateSecurityDescriptor(&g_ControlSecurity, SECURITY_DESCRIPTOR_REVISION);
    if (!NT_SUCCESS(st)) return st;
    st = RtlCreateAcl(&g_ControlAcl.Header, sizeof(g_ControlAcl), ACL_REVISION);
    if (!NT_SUCCESS(st)) return st;
    st = RtlAddAccessAllowedAce(&g_ControlAcl.Header, ACL_REVISION, FILE_GENERIC_READ, &g_Everyone);
    if (!NT_SUCCESS(st)) return st;
    st = RtlAddAccessAllowedAce(&g_ControlAcl.Header, ACL_REVISION, FILE_ALL_ACCESS, &g_Admins);
    if (!NT_SUCCESS(st)) return st;
    st = RtlAddAccessAllowedAce(&g_ControlAcl.Header, ACL_REVISION, FILE_ALL_ACCESS, &g_System);
    if (!NT_SUCCESS(st)) return st;
    st = RtlSetOwnerSecurityDescriptor(&g_ControlSecurity, &g_System, FALSE);
    if (!NT_SUCCESS(st)) return st;
    st = RtlSetGroupSecurityDescriptor(&g_ControlSecurity, &g_Admins, FALSE);
    if (!NT_SUCCESS(st)) return st;
    return RtlSetDaclSecurityDescriptor(&g_ControlSecurity, TRUE, &g_ControlAcl.Header, FALSE);
}

static NTSTATUS SecureControl(PDEVICE_OBJECT Device)
{
    HANDLE handle;
    NTSTATUS st = g_ControlSecurityStatus;

    if (!NT_SUCCESS(st)) return st;
    st = ObOpenObjectByPointer(Device, OBJ_KERNEL_HANDLE, NULL, WRITE_DAC, NULL, KernelMode, &handle);
    if (NT_SUCCESS(st)) {
        st = ZwSetSecurityObject(handle, DACL_SECURITY_INFORMATION, &g_ControlSecurity);
        ZwClose(handle);
    }
    return st;
}

static NTSTATUS ControlCreate(PIRP Irp, PIO_STACK_LOCATION Sp)
{
    PFILE_OBJECT file = Sp->FileObject;
    PIO_SECURITY_CONTEXT context = Sp->Parameters.Create.SecurityContext;
    GENERIC_MAPPING mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
    ACCESS_MASK desired, granted = 0;
    PSECURITY_SUBJECT_CONTEXT subject;
    PPRIVILEGE_SET privileges = NULL;
    BOOLEAN kernelOpen = Irp->RequestorMode == KernelMode && !(Sp->Flags & SL_FORCE_ACCESS_CHECK);
    BOOLEAN allowed;
    NTSTATUS st;

    if (!file) return STATUS_INVALID_PARAMETER;
    if (file->FileName.Length != 0) return STATUS_OBJECT_NAME_NOT_FOUND;
    file->FsContext = NULL;
    if (!context || (!kernelOpen && !context->AccessState)) return STATUS_ACCESS_DENIED;
    desired = context->AccessState ? context->AccessState->OriginalDesiredAccess : context->DesiredAccess;
    RtlMapGenericMask(&desired, &mapping);
    if (kernelOpen) {
        granted = (desired & MAXIMUM_ALLOWED) ? FILE_ALL_ACCESS : desired;
    } else {
        subject = &context->AccessState->SubjectSecurityContext;
        SeLockSubjectContext(subject);
        allowed = SeAccessCheck(&g_ControlSecurity, subject, TRUE, desired, 0, &privileges,
                                &mapping, UserMode, &granted, &st);
        SeUnlockSubjectContext(subject);
        if (privileges) SeFreePrivileges(privileges);
        if (!allowed && (desired & CONTROL_WRITE)) return STATUS_ACCESS_DENIED;
        if (!allowed) granted = 0;
    }
    if (granted & FILE_WRITE_DATA) file->FsContext = (PVOID)&g_WriteOpen;
    return STATUS_SUCCESS;
}
#endif

/* Object names are changed at PASSIVE_LEVEL. Serialize first add and last
 * remove without holding the slot lock across the object manager calls.
 */
static void ControlAdded(PDRIVER_OBJECT Drv, DEVX *X)
{
    ULONG i;
    KIRQL irql;
    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    X->DiagIndex = g_NextDiagIndex++;
    KeAcquireSpinLock(&g_SlotLock, &irql);
    InsertTailList(&g_SnapshotDevices, &X->SnapshotLink);
    for (i = 0; i < RDCTCTL_SLOTS; i++) {
        if (!g_Slots[i]) {
            X->FillGeneration = NextFillGeneration();
            X->CaptureSlot = i + 1;
            g_Slots[i] = X;
            break;
        }
    }
    KeReleaseSpinLock(&g_SlotLock, irql);
    Evidence(X, RDCH_STATE_STOPPED, 0);
    if (i == RDCTCTL_SLOTS && !g_SlotsFull) {
        g_SlotsFull = TRUE;
        Log(RDCH_LEVEL_NORMAL, NULL, "control device slots full");
    }
    ++g_Devices;
    if (!g_Control) {
        WCHAR objectName[RTL_NUMBER_OF(g_ControlPrefix) + 10];
        char suffix[11];
        UNICODE_STRING name, link;
        PDEVICE_OBJECT device;
        NTSTATUS st = STATUS_INSUFFICIENT_RESOURCES;
        ULONG j, prefix = RTL_NUMBER_OF(g_ControlPrefix) - 1;
        /* An open handle can retain the retired object's name. Never wrap. */
        if (g_NextControlName != MAXULONG) {
            tw_fmt(suffix, sizeof(suffix), "%u", g_NextControlName++);
            RtlCopyMemory(objectName, g_ControlPrefix, prefix * sizeof(WCHAR));
            for (j = 0; suffix[j]; j++) objectName[prefix + j] = (WCHAR)suffix[j];
            objectName[prefix + j] = 0;
            RtlInitUnicodeString(&name, objectName);
            RtlInitUnicodeString(&link, g_LinkName);
            st = IoCreateDevice(Drv, 0, &name, RDCTCTL_TYPE, FILE_DEVICE_SECURE_OPEN,
                                FALSE, &device);
        }
        if (NT_SUCCESS(st)) {
#ifdef RDCTOUCH_NT_CONTROL
            st = SecureControl(device);
            if (NT_SUCCESS(st))
#endif
                st = IoCreateSymbolicLink(&link, &name);
            if (NT_SUCCESS(st)) {
#ifndef RDCTOUCH_NT_CONTROL
                g_StatusWithhold = g_HostedNt && RdcLegacyWithholdStatus();
#endif
                KeAcquireSpinLock(&g_SlotLock, &irql);
                g_Control = device;
                g_ControlFailed = FALSE;
                device->Flags &= ~DO_DEVICE_INITIALIZING;
                KeReleaseSpinLock(&g_SlotLock, irql);
            } else {
                IoDeleteDevice(device);
            }
        }
        if (!NT_SUCCESS(st) && !g_ControlFailed) {
            g_ControlFailed = TRUE;
            Log(RDCH_LEVEL_NORMAL, NULL, "control device creation failed");
        }
    }
    KeSetEvent(&g_ControlGate, 0, FALSE);
}

/* With the slot and device locks held so lookup sees the same transition. */
static void UnlistDevice(DEVX *X)
{
    ULONG i;
    RemoveEntryList(&X->SnapshotLink);
    InitializeListHead(&X->SnapshotLink);
    for (i = 0; i < RDCTCTL_SLOTS; i++) {
        if (g_Slots[i] == X) {
            g_Slots[i] = NULL;
            break;
        }
    }
}

static void ControlRemoved(void)
{
    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    if (--g_Devices == 0 && g_Control) {
        UNICODE_STRING link;
        KIRQL irql;
        PDEVICE_OBJECT device = g_Control;
        KeAcquireSpinLock(&g_SlotLock, &irql);
        g_Control = NULL;
        KeReleaseSpinLock(&g_SlotLock, irql);
        RtlInitUnicodeString(&link, g_LinkName);
        IoDeleteSymbolicLink(&link);
        IoDeleteDevice(device);
    }
    KeSetEvent(&g_ControlGate, 0, FALSE);
}

static NTSTATUS ControlLookup(PDEVICE_OBJECT D, ULONG Index, DEVX **Found, UCHAR *Count)
{
    DEVX *x = NULL;
    ULONG i;
    KIRQL irql, deviceIrql;
    NTSTATUS st = STATUS_NO_SUCH_DEVICE;
    *Count = 0;
    KeAcquireSpinLock(&g_SlotLock, &irql);
    if (D == g_Control) {
        for (i = 0; i < RDCTCTL_SLOTS; i++) {
            if (!g_Slots[i]) continue;
            if (*Count == Index) x = g_Slots[i];
            ++*Count;
        }
        if (x) {
            /* Removal cannot unlist this extension before we take its reference. */
            KeAcquireSpinLock(&x->Lock, &deviceIrql);
            if (!ReaderReady(x)) {
                st = STATUS_DEVICE_NOT_READY;
            } else {
                HoldRequest(x);
                *Found = x;
                st = STATUS_SUCCESS;
            }
            KeReleaseSpinLock(&x->Lock, deviceIrql);
        }
    }
    KeReleaseSpinLock(&g_SlotLock, irql);
    return st;
}

#ifndef RDCTOUCH_NT_CONTROL
static ULONG ReadFirstDeviceLevel(PDEVICE_OBJECT D)
{
    DEVX *x = NULL;
    KIRQL irql;
    ULONG i, level = RDCH_UNKNOWN;
    KeAcquireSpinLock(&g_SlotLock, &irql);
    if (D == g_Control) {
        for (i = 0; i < RDCTCTL_SLOTS; i++) {
            if (!g_Slots[i]) continue;
            x = g_Slots[i];
            /* The level gate allows a single registry reference. Removal
             * unlists the slot before waiting for that reference to drop.
             */
            KeClearEvent(&x->LevelReadIdle);
            break;
        }
    }
    KeReleaseSpinLock(&g_SlotLock, irql);
    if (x) {
        level = ReadDebugLevel(x);
        KeSetEvent(&x->LevelReadIdle, 0, FALSE);
    }
    return level;
}
#endif

/* The registry is the authority for changes. Serialize the read and apply
 * so concurrent requests cannot apply their readings out of order.
 */
static NTSTATUS SetDebugLevel(PDEVICE_OBJECT D, ULONG Requested)
{
    ULONG level;
    KIRQL slotIrql, diagIrql;
    NTSTATUS st = STATUS_ACCESS_DENIED;
    if (Requested > RDCH_LEVEL_MAX) return STATUS_INVALID_PARAMETER;
    KeWaitForSingleObject(&g_DebugLevelGate, Executive, KernelMode, FALSE, NULL);
#ifndef RDCTOUCH_NT_CONTROL
    if (g_DeviceParameters || g_Hosted95) level = ReadFirstDeviceLevel(D);
    else
#endif
    level = ReadDebugLevel(NULL);
    KeAcquireSpinLock(&g_SlotLock, &slotIrql);
    if (D != g_Control) st = STATUS_NO_SUCH_DEVICE;
    else {
        KeAcquireSpinLock(&g_DiagLock, &diagIrql);
        g_Head.level_read = level;
        if (level == Requested) {
            if (g_Head.level != level) g_CaptureEpoch++;
            rdch_log_set_level(&g_Head, level);
            st = STATUS_SUCCESS;
        }
        KeReleaseSpinLock(&g_DiagLock, diagIrql);
    }
    KeReleaseSpinLock(&g_SlotLock, slotIrql);
    KeSetEvent(&g_DebugLevelGate, 0, FALSE);
    return st;
}

/* The caller holds the slot and one device lock. Use the parsed input
 * collections for both modes; NativeHid decodes a copy of the same descriptor.
 */
static int CaptureCollection(const DEVX *X, unsigned Kind)
{
    int i, selected = -1;
    int app = Kind == RDCH_ST_KIND_SCREEN ? TW_APP_TOUCHSCREEN : TW_APP_PEN;

    for (i = 0; i < X->Hid.ndigi; ++i) {
        if (X->Hid.d[i].app != app) continue;
        if (selected >= 0) return -1;
        selected = i;
    }
    if (selected < 0 || !X->Hid.d[selected].nslots ||
        !(X->CaptureInputMask & (1UL << selected))) return -1;
    for (i = 0; i < X->Hid.d[selected].nslots; ++i)
        if (X->Hid.d[selected].s[i].tip.off < 0 &&
            X->Hid.d[selected].s[i].range.off < 0) return -1;
    for (i = 0; i < X->Hid.ndigi; ++i)
        if (i != selected && X->Hid.d[i].repid == X->Hid.d[selected].repid) return -1;
    return selected;
}

static BOOLEAN CaptureAvailable(const DEVX *X, unsigned Kind)
{
#ifndef RDCTOUCH_NT_CONTROL
    if (g_StatusWithhold) return FALSE;
#endif
    return X->Started && !X->Native && X->Capture.route.binding_len &&
           ReaderReady(X) && CaptureCollection(X, Kind) >= 0;
}

static void StatusFit(const DEVX *X, struct rdch_st_row *Row)
{
    Row->caps = 0;
    Row->cal_valid = 0;
    if (!X->Native && X->Started && !X->Stopping) {
        Row->caps = RDCH_ST_CAP_OPTIONAL_FIT;
        Row->cal_valid = X->Eng.fit_mode == 2;
        if (CaptureAvailable(X, Row->kind)) {
            Row->caps |= RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET;
            if (!X->Enabled) Row->caps |= RDCH_ST_CAP_CAPTURE_READY;
        }
    }
}

static ULONG StatusRows(const DEVX *X, ULONG Id, ULONG Epoch, struct rdch_st_row *Rows)
{
    struct rdch_st_row row = {0};
    ULONG count = 0;
    UCHAR kinds = X->StatusKinds;
    BOOLEAN fault = X->ReadHalted || !NT_SUCCESS(X->HaltStatus) ||
                    X->ReadGone || X->SurpriseRemoved;
    BOOLEAN activity = !fault && ReaderReady(X) &&
                       (kinds & ((1 << RDCH_ST_KIND_SCREEN) | (1 << RDCH_ST_KIND_PEN)));
    BOOLEAN fresh = X->ActivityEpoch == Epoch && X->Enabled;
    BOOLEAN touching = FALSE, penRange = FALSE, penTip = FALSE;
    int i;

    row.id = Id;
    row.generation = X->FillGeneration;
    row.state = RDCH_ST_S_PRESENT;
    if (X->Enabled && ReaderReady(X)) row.state |= RDCH_ST_S_ENABLED;
    if (X->Native) row.state |= RDCH_ST_S_NATIVE;
    if (X->Capture.lease.value) {
        row.state |= RDCH_ST_S_CALIBRATING;
        row.reason |= RDCH_ST_R_CAPTURE;
    }
    if (fault) row.reason |= RDCH_ST_R_DEVICE_FAULT;
    if (X->SettingRefused || X->BindingRefused) row.reason |= RDCH_ST_R_BINDING_REFUSED;
    if (row.reason & ~RDCH_ST_R_CAPTURE) row.state |= RDCH_ST_S_FAULT_OR_REFUSED;
    if (kinds && !X->Enabled) row.reason |= RDCH_ST_R_MANUAL_OFF;
    if (activity) {
        row.state |= RDCH_ST_S_ACTIVITY_AVAILABLE;
        if (X->Native && X->Enabled) {
            for (i = 0; i < X->Hid.ndigi; ++i) {
                ULONG bit = 1UL << i;
                if (X->NativeActivityEpoch[i] != Epoch || !(X->NativeContact & bit)) continue;
                if (X->Hid.d[i].app == TW_APP_TOUCHSCREEN) touching = TRUE;
                if (X->Hid.d[i].app == TW_APP_PEN) {
                    penRange = TRUE;
                    if (X->NativePenTip & bit) penTip = TRUE;
                }
            }
        } else if (fresh && X->GestureOwner &&
            X->Hid.d[X->GestureOwner - 1].app == TW_APP_TOUCHSCREEN) {
            for (i = 0; i < TW_MAXSLOTS; i++)
                if (X->Eng.t[i].used) {
                    touching = TRUE;
                    break;
                }
        }
        if (!X->Native && fresh && X->PenOwnerInRange) {
            penRange = TRUE;
            penTip = X->PenOwnerTip;
        }
    } else row.reason |= RDCH_ST_R_ACTIVITY_UNAVAILABLE;

    if (kinds & (1 << RDCH_ST_KIND_SCREEN)) {
        row.kind = RDCH_ST_KIND_SCREEN;
        StatusFit(X, &row);
        Rows[count] = row;
        if (touching) Rows[count].state |= RDCH_ST_S_TOUCHING;
        ++count;
    }
    if (kinds & (1 << RDCH_ST_KIND_PEN)) {
        row.kind = RDCH_ST_KIND_PEN;
        StatusFit(X, &row);
        Rows[count] = row;
        if (penRange) {
            Rows[count].state |= RDCH_ST_S_PEN_IN_RANGE;
            if (penTip) Rows[count].state |= RDCH_ST_S_TOUCHING;
        }
        ++count;
    }
    if (!count) {
        row.kind = RDCH_ST_KIND_REFUSAL;
        Rows[count++] = row;
    }
    return count;
}

static NTSTATUS StatusIoctl(PDEVICE_OBJECT D, PIRP Irp, UCHAR *Buffer, ULONG Out)
{
    struct rdch_st_row rows[RDCTCTL_SLOTS * 2];
    UCHAR block[RDCH_ST_MAX_BLOCK];
    ULONG i, count = 0, used = 0;
    ULONG console, epoch, publishEpoch;
    KIRQL irql, deviceIrql;
    BOOLEAN active = TRUE;
    NTSTATUS st = STATUS_SUCCESS;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (Out < RDCH_ST_HEADER_SIZE) return STATUS_BUFFER_TOO_SMALL;
    if (!Buffer) return STATUS_INVALID_PARAMETER;

    /* The gate orders readers with Stop, slot addition and endpoint retirement. */
    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    if (D != g_Control) {
        KeSetEvent(&g_ControlGate, 0, FALSE);
        return STATUS_NO_SUCH_DEVICE;
    }
#ifdef RDCTOUCH_NT_CONTROL
    active = ConsoleNotificationsArmed();
#endif
    epoch = ConsoleEpoch(&console);
#ifdef RDCTOUCH_NT_CONTROL
    {
        ULONG session;
        active = active && console != MAXULONG &&
                 NT_SUCCESS(IoGetRequestorSessionId(Irp, &session)) && session == console;
    }
#else
    active = !g_StatusWithhold;
#endif
    KeAcquireSpinLock(&g_SlotLock, &irql);
    for (i = 0; i < RDCTCTL_SLOTS; i++) {
        DEVX *x = g_Slots[i];
        if (!x) continue;
        KeAcquireSpinLock(&x->Lock, &deviceIrql);
        TickCapture(x, epoch);
        count += StatusRows(x, i + 1, epoch, rows + count);
        KeReleaseSpinLock(&x->Lock, deviceIrql);
    }
    KeReleaseSpinLock(&g_SlotLock, irql);

    if (rdch_st_update(&g_Status, rows, count)) st = STATUS_INTERNAL_ERROR;
    else {
        publishEpoch = ConsoleEpoch(NULL);
        used = rdch_st_answer(&g_Status, active && epoch == publishEpoch, block, Out);
    }
    if (NT_SUCCESS(st)) {
        RtlCopyMemory(Buffer, block, used);
        Irp->IoStatus.Information = used;
    }
    KeSetEvent(&g_ControlGate, 0, FALSE);
    return st;
}

/* Record 0047. The gate, the console rule and the rows are those of Status. A
 * caller without the right starts no collection. */
static NTSTATUS LiveIoctl(PDEVICE_OBJECT D, PIRP Irp, UCHAR *Buffer, ULONG Out)
{
    static struct rdch_live_row live[RDCH_LV_MAX_ROWS + 1];     /* under the gate */
    struct rdch_st_row rows[2];
    ULONG i, k, n, count = 0, used = 0, console, epoch;
    tw_u32 now;
    KIRQL irql, deviceIrql;
    BOOLEAN active = TRUE;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (Out < RDCH_LV_HEADER_SIZE) return STATUS_BUFFER_TOO_SMALL;
    if (!Buffer) return STATUS_INVALID_PARAMETER;
    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    if (D != g_Control) {
        KeSetEvent(&g_ControlGate, 0, FALSE);
        return STATUS_NO_SUCH_DEVICE;
    }
#ifdef RDCTOUCH_NT_CONTROL
    active = ConsoleNotificationsArmed();
#endif
    epoch = ConsoleEpoch(&console);
#ifdef RDCTOUCH_NT_CONTROL
    {
        ULONG session;
        active = active && console != MAXULONG &&
                 NT_SUCCESS(IoGetRequestorSessionId(Irp, &session)) && session == console;
    }
#else
    active = !g_StatusWithhold;
#endif
    if (active) {
        now = NowMs();
        rdch_live_ask(&rdch_live, now, epoch);
        KeAcquireSpinLock(&g_SlotLock, &irql);
        for (i = 0; i < RDCTCTL_SLOTS; i++) {
            DEVX *x = g_Slots[i];
            if (!x) continue;
            KeAcquireSpinLock(&x->Lock, &deviceIrql);
            TickCapture(x, epoch);
            n = StatusRows(x, i + 1, epoch, rows);
            for (k = 0; k < n && count <= RDCH_LV_MAX_ROWS; k++) {
                const struct rdch_st_row *st = &rows[k];
                struct rdch_live_row *row = &live[count];
                if (st->kind != RDCH_ST_KIND_SCREEN && st->kind != RDCH_ST_KIND_PEN) continue;
                ++count;
                rdch_live_row(row, st->id, st->generation, st->kind, (st->state & RDCH_ST_S_ENABLED) != 0);
                if (st->state & RDCH_ST_S_CALIBRATING) {
                    row->flags |= RDCH_LV_S_BUSY;
                    continue;
                }
                row->max_contacts = (rdch_u16)(st->kind == RDCH_ST_KIND_PEN ? 1 : x->Maxc);
                tw_live_row(row, &x->LiveTouch, now,
                            (st->state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE)) != 0,
                            x->Native ? NULL : &x->Eng, &x->Hid);
            }
            KeReleaseSpinLock(&x->Lock, deviceIrql);
        }
        KeReleaseSpinLock(&g_SlotLock, irql);
        /* The console may have gone to another session meanwhile. */
        if (epoch == ConsoleEpoch(NULL))
            used = rdch_live_answer(live, count, &rdch_live, now, Buffer, Out);
    }
    if (!used) used = rdch_live_withheld(Buffer, Out);
    Irp->IoStatus.Information = used;
    KeSetEvent(&g_ControlGate, 0, FALSE);
    return STATUS_SUCCESS;
}

/* The stored level again, as SetDebugLevel reads it. TRUE: another one works now. */
static BOOLEAN ReloadLevel(PDEVICE_OBJECT D)
{
    ULONG level;
    KIRQL irql;
    BOOLEAN changed;

    KeWaitForSingleObject(&g_DebugLevelGate, Executive, KernelMode, FALSE, NULL);
#ifndef RDCTOUCH_NT_CONTROL
    if (g_DeviceParameters || g_Hosted95) level = ReadFirstDeviceLevel(D);
    else
#else
    (void)D;
#endif
    level = ReadDebugLevel(NULL);
    KeAcquireSpinLock(&g_DiagLock, &irql);
    changed = level != g_Head.level_read;
    if (changed) {
        g_Head.level_read = level;
        if (level > RDCH_LEVEL_MAX) level = RDCH_LEVEL_NORMAL;
        if (g_Head.level != level) g_CaptureEpoch++;
        rdch_log_set_level(&g_Head, level);
    }
    KeReleaseSpinLock(&g_DiagLock, irql);
    KeSetEvent(&g_DebugLevelGate, 0, FALSE);
    return changed;
}

/* Record 0048: no calibration has the lease, and none begins before the end. */
static NTSTATUS ReloadBegins(PDEVICE_OBJECT D)
{
    NTSTATUS st = STATUS_SUCCESS;
    PLIST_ENTRY entry;
    KIRQL irql, deviceIrql;
    ULONG i;

    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&g_SlotLock, &irql);
    if (D != g_Control) st = STATUS_NO_SUCH_DEVICE;
    for (i = 0; NT_SUCCESS(st) && i < RDCTCTL_SLOTS; i++) {
        DEVX *x = g_Slots[i];
        if (!x) continue;
        KeAcquireSpinLock(&x->Lock, &deviceIrql);
        if (x->Capture.lease.value) st = STATUS_DEVICE_BUSY;
        KeReleaseSpinLock(&x->Lock, deviceIrql);
    }
    for (entry = g_SnapshotDevices.Flink; entry != &g_SnapshotDevices; entry = entry->Flink)
        CONTAINING_RECORD(entry, DEVX, SnapshotLink)->WantRead = FALSE;
    KeReleaseSpinLock(&g_SlotLock, irql);
    if (NT_SUCCESS(st)) g_Reloading = TRUE;
    KeSetEvent(&g_ControlGate, 0, FALSE);
    return st;
}

/* A sleeping device keeps its settings over the wake, so it takes new ones too. */
static BOOLEAN ReloadReady(const DEVX *X)
{
    return (BOOLEAN)(X->Started && !X->Stopping && !X->SurpriseRemoved && !X->ReadGone);
}

/* A device this pass has not seen: others may come and go meanwhile, and one
 * without a slot counts too. */
static DEVX *ReloadDevice(PDEVICE_OBJECT D, ULONG Pass, NTSTATUS *Status)
{
    DEVX *found = NULL;
    PLIST_ENTRY entry;
    KIRQL irql, deviceIrql;

    KeAcquireSpinLock(&g_SlotLock, &irql);
    if (D != g_Control) *Status = STATUS_NO_SUCH_DEVICE;
    else for (entry = g_SnapshotDevices.Flink; entry != &g_SnapshotDevices && !found; entry = entry->Flink) {
        DEVX *x = CONTAINING_RECORD(entry, DEVX, SnapshotLink);
        if (x->ReloadPass == Pass) continue;
        x->ReloadPass = Pass;
        KeAcquireSpinLock(&x->Lock, &deviceIrql);
        if (ReloadReady(x)) {
            HoldRequest(x);
            found = x;
        }
        KeReleaseSpinLock(&x->Lock, deviceIrql);
    }
    KeReleaseSpinLock(&g_SlotLock, irql);
    return found;
}

/* Each device reads its settings again, as TWC_RELOAD does. First all are only
 * read: when one device's values cannot be read, nothing changes. The driver
 * has no copy of a device that is not running: its next start reads. */
static NTSTATUS ReloadDevices(PDEVICE_OBJECT D, struct rdch_reload *Reload)
{
    UCHAR differs[RTL_NUMBER_OF(g_Settings)];
    UCHAR enable = 0, native = 0, apply;
    static ULONG pass;                          /* under g_ReloadGate */
    ULONG k;
    KIRQL irql;
    NTSTATUS st = STATUS_SUCCESS;
    DEVX *x;

    RtlZeroMemory(differs, sizeof(differs));
    for (apply = 0; apply < 2; apply++)
    for (++pass; (x = ReloadDevice(D, pass, &st)) != NULL || !NT_SUCCESS(st); ) {
        BOOLEAN differ;

        if (!NT_SUCCESS(st)) return st;
        if (!apply) {
            x->WantAfter = x->SettingsTaken;
            st = LoadConfig(x, &x->Want, &x->WantEnabled);
            x->WantRead = (BOOLEAN)NT_SUCCESS(st);
            ReleaseRequest(x);
            if (!NT_SUCCESS(st)) return st;
            continue;
        }
        KeWaitForSingleObject(&x->RefusalGate, Executive, KernelMode, FALSE, NULL);
        KeAcquireSpinLock(&x->Lock, &irql);
        differ = FALSE;
        /* One that started or read its settings since has the stored ones. */
        if (x->WantRead && x->WantAfter == x->SettingsTaken && ReloadReady(x)) {
            differ = x->Enabled != x->WantEnabled;
            if (differ) enable = 1;
            if (((x->Want.flags & TWF_NATIVE) != 0) != (x->Native != 0)) native = 1;
            for (k = 0; k < RTL_NUMBER_OF(g_Settings); k++)
                if (tw_config_get(&x->Want, g_Settings[k].Core) != tw_config_get(&x->Eng.cfg, g_Settings[k].Core))
                    differs[k] = 1, differ = TRUE;
            /* A device whose settings stay as they are keeps its touch. */
            if (differ) TakeSettings(x, &x->Want, x->WantEnabled);
        }
        KeReleaseSpinLock(&x->Lock, irql);
        if (differ) UpdateSettingRefusal(x);
        KeSetEvent(&x->RefusalGate, 0, FALSE);
        if (differ) {
            Drain(x);
            Log(RDCH_LEVEL_NORMAL, x, "settings changed");
        }
        ReleaseRequest(x);
    }
    for (k = 0; k < RTL_NUMBER_OF(g_Settings); k++) Reload->changed = (rdch_u16)(Reload->changed + differs[k]);
    Reload->changed = (rdch_u16)(Reload->changed + enable);
    if (native) rdch_reload_wait(Reload, "TouchNative", 0, RDCH_RL_WAIT_DEVICE);
    return STATUS_SUCCESS;
}

static NTSTATUS ReloadIoctl(PDEVICE_OBJECT D, PIRP Irp, UCHAR *Buffer, ULONG In, ULONG Out)
{
    struct rdch_reload reload;
    NTSTATUS st;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (In) return STATUS_INVALID_PARAMETER;
    if (Out < RDCH_RL_HEADER_SIZE) return STATUS_BUFFER_TOO_SMALL;
    if (!Buffer) return STATUS_INVALID_PARAMETER;
    rdch_reload_init(&reload, RDCH_RL_G_TOUCH | RDCH_RL_G_DIRECTION | RDCH_RL_G_START);
    KeWaitForSingleObject(&g_ReloadGate, Executive, KernelMode, FALSE, NULL);
    st = ReloadBegins(D);
    if (NT_SUCCESS(st)) {
        st = ReloadDevices(D, &reload);
        g_Reloading = FALSE;
    }
    if (NT_SUCCESS(st) && ReloadLevel(D)) ++reload.changed;
    KeSetEvent(&g_ReloadGate, 0, FALSE);
    if (NT_SUCCESS(st)) Irp->IoStatus.Information = rdch_reload_answer(&reload, Buffer, Out);
    return st;
}

/* The control gate owns this copy until the answer is serialized. */
static struct {
    struct snap_descriptors descriptors;
    UCHAR presented[SNAP_DESC_SIZE], binding[RDCH_SN_BINDING_SIZE], profile[RDCH_SN_PROFILE_SIZE];
    UCHAR feature[SNAP_FEATURE_SIZE], transfer[RDCH_SN_TRANSFER_SIZE], cal[SNAP_CAL_SIZE];
    UCHAR reports[RDCH_SN_REPORT_COUNT * SNAP_RECORD_SIZE];
    UCHAR driver[RDCH_SN_DRV_PATH], refused[RDCH_SN_REFUSED_MAX];
    struct rdch_hid parser;
} g_SnapshotCopy;

static unsigned CopyDeviceSnapshot(const DEVX *X, const struct rdch_snapshot *Header,
                                   ULONG CaptureEpoch, struct rdch_snapshot_block *Blocks)
{
    unsigned i, count = SnapshotDescriptors(X, &g_SnapshotCopy.descriptors, Blocks);
    ULONG bytes, slot;
    UCHAR *cal = g_SnapshotCopy.cal;

    if (!X->Native && X->UpLen) {
        bytes = SnapshotDescriptor(g_SnapshotCopy.presented, X->Up, X->UpLen, X->UpLen, STATUS_SUCCESS);
        SnapshotBlock(Blocks + count++, RDCH_SN_PRESENTED_DESC, g_SnapshotCopy.presented, bytes);
    }
    if (X->FeatureBytes) {
        RtlCopyMemory(g_SnapshotCopy.feature, X->StartFeature, X->FeatureBytes);
        SnapshotBlock(Blocks + count++, RDCH_SN_FEATURES, g_SnapshotCopy.feature, X->FeatureBytes);
    }
    RtlCopyMemory(g_SnapshotCopy.binding, X->Binding, sizeof(X->Binding));
    SnapshotBlock(Blocks + count++, RDCH_SN_BINDING, g_SnapshotCopy.binding, sizeof(X->Binding));
    if (X->Profile) {
        RtlCopyMemory(g_SnapshotCopy.profile, X->ProfileBlock, sizeof(X->ProfileBlock));
        rdch_put32(g_SnapshotCopy.profile + RDCH_SN_PROF_PACKETS, X->PanelPackets);
        rdch_put32(g_SnapshotCopy.profile + RDCH_SN_PROF_DROPPED, X->PanelDropped);
        rdch_put32(g_SnapshotCopy.profile + RDCH_SN_PROF_LOST, X->PanelLost);
        rdch_put32(g_SnapshotCopy.profile + RDCH_SN_PROF_ACK_FAILED, X->AckFailures);
        RtlCopyMemory(g_SnapshotCopy.profile + RDCH_SN_PROF_FIRMWARE, X->PanelFirmware,
                      sizeof(X->PanelFirmware));
        SnapshotBlock(Blocks + count++, RDCH_SN_PROFILE, g_SnapshotCopy.profile,
                      sizeof(X->ProfileBlock));
    }
    if (X->TransferSafe) {
        for (i = 0; i < RTL_NUMBER_OF(X->Transfers); i++)
            rdch_put32(g_SnapshotCopy.transfer + 4 * i, X->Transfers[i]);
        SnapshotBlock(Blocks + count++, RDCH_SN_TRANSFER, g_SnapshotCopy.transfer,
                      sizeof(g_SnapshotCopy.transfer));
    }

    /* The 92-byte form leaves revision and CRC private. */
    RtlZeroMemory(cal, SNAP_CAL_SIZE);
    if (!X->Native && X->Eng.fit_mode == 2) {
        rdch_put32(cal + RDCH_SN_CAL_MODE, 2);
        rdch_put32(cal + RDCH_SN_CAL_POINTS, 4);
        rdch_put32(cal + RDCH_SN_CAL_ROTATION, X->FitRotation);
        rdch_put32(cal + RDCH_SN_CAL_FLAGS, RDCH_SN_CAL_VALID);
        for (i = 0; i < RTL_NUMBER_OF(X->Eng.fit_q); ++i)
            rdch_put32(cal + RDCH_SN_CAL_STORE_TERMS + 4 * i, (rdch_u32)X->Eng.fit_q[i]);
    } else if (!X->Native && !X->FitRevision) {
        const struct tw_config *cfg = &X->Eng.cfg;
        rdch_put32(cal + RDCH_SN_CAL_ROTATION, cfg->rotate);
        rdch_put32(cal + RDCH_SN_CAL_FLAGS, tw_cal_fit_valid(cfg) ? RDCH_SN_CAL_VALID : 0);
        rdch_put32(cal + RDCH_SN_CAL_STORE_TERMS, cfg->xmin);
        rdch_put32(cal + RDCH_SN_CAL_STORE_TERMS + 4, cfg->xmax);
        rdch_put32(cal + RDCH_SN_CAL_STORE_TERMS + 8, cfg->ymin);
        rdch_put32(cal + RDCH_SN_CAL_STORE_TERMS + 12, cfg->ymax);
    }
    if (!X->Native && X->FitSealVerified)
        rdch_put32(cal + RDCH_SN_CAL_FLAGS,
                   rdch_get32(cal + RDCH_SN_CAL_FLAGS) | RDCH_SN_CAL_CRC_VALID);
    SnapshotBlock(Blocks + count++, RDCH_SN_CALIB, cal, SNAP_CAL_SIZE);

    if (Header->level == RDCH_LEVEL_DIAG && X->CaptureEpoch == CaptureEpoch && X->CaptureCount) {
        bytes = 0;
        slot = (X->CaptureNext + RDCH_SN_REPORT_COUNT - X->CaptureCount) % RDCH_SN_REPORT_COUNT;
        for (i = 0; i < X->CaptureCount; i++) {
            const UCHAR *record = X->Captured[slot];
            ULONG length = RDCH_SN_REPORT_DATA + rdch_get16(record + RDCH_SN_REPORT_LENGTH);
            RtlCopyMemory(g_SnapshotCopy.reports + bytes, record, length);
            bytes += length;
            slot = (slot + 1) % RDCH_SN_REPORT_COUNT;
        }
        SnapshotBlock(Blocks + count++, RDCH_SN_HID_REPORTS, g_SnapshotCopy.reports, bytes);
    }
    return count;
}

static unsigned CopyDriverSnapshot(struct rdch_snapshot_block *Blocks)
{
    UCHAR *b = g_SnapshotCopy.driver;
    ULONG flavour, build = 0;
#ifdef RDCH_BUILD_ID
    build = RDCH_BUILD_ID;
#endif
    /* build.py force-includes the generated build ID header; host tests leave it 0. */
#if defined(_WIN64)
    flavour = 6; /* NT x64 */
#elif defined(RDCTOUCH_NT_CONTROL)
    flavour = 5; /* NT x86 */
#else
    flavour = g_DeviceParameters ? 7 : 8; /* WDM 1.0 or hosted */
#endif
    rdch_put32(b + RDCH_SN_DRV_CODE, RDCH_DRV_TOUCH);
    rdch_put32(b + RDCH_SN_DRV_VERSION, TOUCH_DRIVER_VERSION);
    rdch_put32(b + RDCH_SN_DRV_BUILD, build);
    rdch_put32(b + RDCH_SN_DRV_FLAVOUR, flavour);
    rdch_put32(b + RDCH_SN_DRV_OPTIONS, g_Head.level_read);
    rdch_put32(b + RDCH_SN_DRV_DEVICES, g_Evidence.count);
    rdch_put32(b + RDCH_SN_DRV_UPTIME, NowMs());
    SnapshotBlock(Blocks, RDCH_SN_DRIVER, b, sizeof(g_SnapshotCopy.driver));
    if (!g_LastRefusedBytes) return 1;
    RtlCopyMemory(g_SnapshotCopy.refused, g_LastRefused, g_LastRefusedBytes);
    SnapshotBlock(Blocks + 1, RDCH_SN_REFUSED_START, g_SnapshotCopy.refused, g_LastRefusedBytes);
    return 2;
}

typedef struct {
    const WCHAR *Root;
    BOOLEAN Parameters;
    ULONG Generation, Sequence, Revision;
    char Id[RDCH_INI_ID_MAX + 1];
} CAL_SNAPSHOT;

typedef struct {
    NTSTATUS Status;
    ULONG Type, Size;
    UCHAR Bytes[RDCH_SEAL_BYTES];
} CAL_VALUE;

typedef struct {
    NTSTATUS Open[4], NameStatus;
    BOOLEAN Conflict, Missing;
    CAL_VALUE Value[2];
} CAL_OBSERVATION;

static BOOLEAN SameBytes(const void *Left, const void *Right, ULONG Size)
{
    const UCHAR *a = Left, *b = Right;
    while (Size--)
        if (*a++ != *b++) return FALSE;
    return TRUE;
}

static NTSTATUS OpenCalKey(HANDLE Parent, PCWSTR Path, ACCESS_MASK Access, PHANDLE Key)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa;
    RtlInitUnicodeString(&name, Path);
    InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | TOUCH_KERNEL_HANDLE, Parent, NULL);
    return ZwOpenKey(Key, Access, &oa);
}

static void ReadCalValue(HANDLE Key, PCWSTR Name, CAL_VALUE *Value)
{
    ULONG buffer[(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + RDCH_SEAL_BYTES + 3) / 4];
    PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)buffer;
    UNICODE_STRING name;
    ULONG used = 0;
    RtlInitUnicodeString(&name, Name);
    Value->Status = ZwQueryValueKey(Key, &name, KeyValuePartialInformation, info, sizeof(buffer), &used);
    if (!NT_SUCCESS(Value->Status)) {
        if (Value->Status == STATUS_BUFFER_TOO_SMALL || Value->Status == STATUS_BUFFER_OVERFLOW)
            Value->Size = used;
        return;
    }
    if (used > sizeof(buffer) || used < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||
        info->DataLength > used - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||
        info->DataLength > sizeof(Value->Bytes)) {
        Value->Status = STATUS_BUFFER_OVERFLOW;
        return;
    }
    Value->Type = info->Type;
    Value->Size = info->DataLength;
    RtlCopyMemory(Value->Bytes, info->Data, Value->Size);
}

static NTSTATUS FindCalSpelling(HANDLE Parent, PCWSTR Id, PBOOLEAN Conflict,
                                PBOOLEAN Missing)
{
    /* A registry key name is at most 255 characters. */
    ULONG buffer[(FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + 255 * sizeof(WCHAR) + 3) / 4];
    PKEY_BASIC_INFORMATION info = (PKEY_BASIC_INFORMATION)buffer;
    UNICODE_STRING wanted, candidate;
    ULONG index, used;
    NTSTATUS status;
    BOOLEAN exact = FALSE, twin = FALSE;
    RtlInitUnicodeString(&wanted, Id);
    for (index = 0;; ++index) {
        status = ZwEnumerateKey(Parent, index, KeyBasicInformation, info, sizeof(buffer), &used);
        if (status == STATUS_NO_MORE_ENTRIES) break;
        if (!NT_SUCCESS(status)) return status;
        if (used > sizeof(buffer) || used < FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) ||
            info->NameLength > used - FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) ||
            info->NameLength % sizeof(WCHAR))
            return STATUS_DATA_ERROR;
        if (info->NameLength != wanted.Length) continue;
        candidate.Length = candidate.MaximumLength = wanted.Length;
        candidate.Buffer = info->Name;
        if (SameBytes(candidate.Buffer, wanted.Buffer, wanted.Length)) {
            if (exact) return STATUS_DATA_ERROR;
            exact = TRUE;
        } else if (RtlEqualUnicodeString(&wanted, &candidate, TRUE))
            twin = TRUE;
    }
    *Conflict = twin;
    *Missing = !exact && !twin;
    return exact && !twin ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS CheckCalName(HANDLE Key, PCWSTR Id, PBOOLEAN Conflict)
{
    ULONG buffer[(FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + 255 * sizeof(WCHAR) + 3) / 4];
    PKEY_BASIC_INFORMATION info = (PKEY_BASIC_INFORMATION)buffer;
    ULONG used = 0;
    UNICODE_STRING wanted;
    NTSTATUS status = ZwQueryKey(Key, KeyBasicInformation, info, sizeof(buffer), &used);

    if (!NT_SUCCESS(status)) return status;
    if (used > sizeof(buffer) || used < FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) ||
        info->NameLength > used - FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) ||
        info->NameLength % sizeof(WCHAR))
        return STATUS_DATA_ERROR;
    RtlInitUnicodeString(&wanted, Id);
    if (info->NameLength != wanted.Length || !SameBytes(info->Name, wanted.Buffer, wanted.Length))
        *Conflict = TRUE;
    return STATUS_SUCCESS;
}

static void ObserveCalibration(const CAL_SNAPSHOT *Snapshot, PCWSTR Id, CAL_OBSERVATION *Seen,
                               BOOLEAN CanonicalOnly)
{
    HANDLE root, parameters, calibration, binding;
#ifdef RDCTOUCH_NT_CONTROL
    BOOLEAN bracket = FALSE;
#else
    /* The 9x name query cannot be relied on to return the stored spelling. */
    BOOLEAN bracket = !g_HostedNt;
#endif
    RtlZeroMemory(Seen, sizeof(*Seen));
    Seen->Open[0] = OpenCalKey(NULL, Snapshot->Root, KEY_ENUMERATE_SUB_KEYS, &root);
    if (!NT_SUCCESS(Seen->Open[0])) {
        Seen->Missing = Seen->Open[0] == STATUS_OBJECT_NAME_NOT_FOUND;
        return;
    }
    parameters = root;
    if (Snapshot->Parameters)
        Seen->Open[1] = OpenCalKey(root, L"Parameters", KEY_ENUMERATE_SUB_KEYS, &parameters);
    Seen->Missing = Seen->Open[1] == STATUS_OBJECT_NAME_NOT_FOUND;
    if (NT_SUCCESS(Seen->Open[1])) {
        Seen->Open[2] = OpenCalKey(parameters, L"Calibration", KEY_ENUMERATE_SUB_KEYS, &calibration);
        Seen->Missing = Seen->Open[2] == STATUS_OBJECT_NAME_NOT_FOUND;
        if (NT_SUCCESS(Seen->Open[2])) {
            Seen->Open[3] = FindCalSpelling(calibration, Id, &Seen->Conflict, &Seen->Missing);
            if (NT_SUCCESS(Seen->Open[3]))
                Seen->Open[3] = OpenCalKey(calibration, Id, KEY_QUERY_VALUE, &binding);
            if (NT_SUCCESS(Seen->Open[3])) {
                if (!bracket)
                    Seen->NameStatus = CheckCalName(binding, Id, &Seen->Conflict);
                if (NT_SUCCESS(Seen->NameStatus) && !Seen->Conflict) {
                    ReadCalValue(binding, L"TouchCalData", &Seen->Value[0]);
                    if (!CanonicalOnly)
                        ReadCalValue(binding, L"TouchCalBackup", &Seen->Value[1]);
                    if (bracket) {
                        BOOLEAN missing = FALSE;
                        Seen->NameStatus = FindCalSpelling(calibration, Id, &Seen->Conflict, &missing);
                        if (missing)
                            Seen->Open[3] = STATUS_KEY_DELETED;
                    }
                    if (Seen->Value[0].Status == STATUS_KEY_DELETED ||
                        Seen->Value[1].Status == STATUS_KEY_DELETED)
                        Seen->Open[3] = STATUS_KEY_DELETED;
                }
                ZwClose(binding);
            }
            ZwClose(calibration);
        }
        if (Snapshot->Parameters) ZwClose(parameters);
    }
    ZwClose(root);
}

static enum rdch_bind_open CalibrationOutcome(NTSTATUS Status)
{
    if (NT_SUCCESS(Status)) return RDCH_BIND_OK;
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND) return RDCH_BIND_MISSING;
    if (Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_BUFFER_OVERFLOW)
        return RDCH_BIND_OVERSIZE;
    return RDCH_BIND_ERROR;
}

static enum rdch_bind_value ClassifyCalValue(const CAL_VALUE *Value, int Canonical,
                                              rdch_u32 *Revision)
{
    return rdch_bind_classify(CalibrationOutcome(Value->Status), Value->Type == REG_BINARY,
                              Value->Size, Value->Bytes, Canonical, Revision);
}

#ifndef RDCTOUCH_NT_CONTROL
static USHORT HostedCalibrationPath(const WCHAR *Path, ULONG Characters, char *Relative,
                                     ULONG Capacity)
{
    UNICODE_STRING machine, prefix;
    ULONG i, start, length;
    WCHAR previous = L'\\';

    RtlInitUnicodeString(&machine, L"\\Registry\\Machine\\");
    start = machine.Length / sizeof(WCHAR);
    if (Characters <= start || Characters - start >= Capacity) return 0;
    prefix.Buffer = (PWCHAR)Path;
    prefix.Length = prefix.MaximumLength = machine.Length;
    if (!RtlEqualUnicodeString(&prefix, &machine, TRUE)) return 0;

    length = Characters - start;
    for (i = 0; i < length; ++i) {
        WCHAR ch = Path[start + i];
        if (ch < 0x20 || ch > 0x7e || (ch == L'\\' && previous == L'\\'))
            return 0;
        Relative[i] = (char)ch;
        previous = ch;
    }
    if (previous == L'\\') return 0;
    Relative[length] = 0;
    return (USHORT)length;
}

static ULONG ReadHosted95Binding(DEVX *X, WCHAR *Binding, ULONG Capacity)
{
    ULONG bytes, i, chars, separator = 0;

    /* The 95 host's Driver property reads the live PDO's Driver link.
     * Its software-key fallback expands that link below Services\Class.
     * ZwQueryKey on the host only exposes the key leaf.
     */
    if (!NT_SUCCESS(IoGetDeviceProperty(X->Pdo, DevicePropertyDriverKeyName,
                                        Capacity, Binding, &bytes)) ||
        bytes < 4 * sizeof(WCHAR) || bytes > Capacity || bytes % sizeof(WCHAR))
        return 0;
    chars = bytes / sizeof(WCHAR) - 1;
    if (Binding[chars]) return 0;
    for (i = 0; i < chars; ++i) {
        WCHAR ch = Binding[i];
        if (ch == L'\\') {
            if (!i || separator || i + 1 == chars) return 0;
            separator = i;
        }
        if (ch < 0x20 || ch > 0x7e || ch == L'/' ||
            (ch == L'.' && Binding[i + 1] == L'.'))
            return 0;
    }
    return separator ? chars : 0;
}

static void ResolveHosted95Root(DEVX *X)
{
    static const WCHAR classes[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Class\\";
    static const WCHAR suffix[] = L"\\Parameters";
    const ULONG prefix = RTL_NUMBER_OF(classes) - 1;
    const ULONG capacity = sizeof(X->Hosted95Root) - sizeof(classes) -
                           sizeof(suffix) + 2 * sizeof(WCHAR);
    struct {
        WCHAR Root[RTL_NUMBER_OF(X->Hosted95Root)];
        char Path[RTL_NUMBER_OF(X->Hosted95Path)];
    } *resolved = ExAllocatePool(NonPagedPool, sizeof(*resolved));
    ULONG chars;
    USHORT length = 0;
    KIRQL irql;

    if (resolved) {
        chars = ReadHosted95Binding(X, resolved->Root + prefix, capacity);
        if (chars) {
            RtlCopyMemory(resolved->Root, classes, prefix * sizeof(WCHAR));
            RtlCopyMemory(resolved->Root + prefix + chars, suffix, sizeof(suffix));
            length = HostedCalibrationPath(resolved->Root,
                prefix + chars + RTL_NUMBER_OF(suffix) - 1, resolved->Path,
                sizeof(X->Hosted95Path));
            resolved->Root[prefix + chars] = 0;
        }
    }
    /* Control readers borrow the root across passive registry I/O. Publish
     * the root and Identity path together under the device lock. */
    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&X->Lock, &irql);
    X->Hosted95PathLength = length;
    if (length) {
        RtlCopyMemory(X->Hosted95Root, resolved->Root, (prefix + chars + 1) * sizeof(WCHAR));
        RtlCopyMemory(X->Hosted95Path, resolved->Path, length + 1);
    }
    KeReleaseSpinLock(&X->Lock, irql);
    KeSetEvent(&g_ControlGate, 0, FALSE);
    if (resolved) ExFreePool(resolved);
}
#endif

static void CalibrationLocator(const DEVX *X, CAL_SNAPSHOT *Snapshot)
{
    if (X->Native || !X->CalibrationId[0]) return;
#ifndef RDCTOUCH_NT_CONTROL
    if (g_Hosted95) {
        if (!X->Hosted95PathLength) return;
        Snapshot->Root = X->Hosted95Root;
        Snapshot->Parameters = TRUE;
    } else
#endif
    {
        if (!g_CalibrationRoot || !*g_CalibrationRoot) return;
        Snapshot->Root = g_CalibrationRoot;
        Snapshot->Parameters = g_CalibrationParameters;
    }
    RtlCopyMemory(Snapshot->Id, X->CalibrationId, sizeof(Snapshot->Id));
}

static BOOLEAN CalibrationRootUnchanged(const DEVX *X, const CAL_SNAPSHOT *Snapshot)
{
#ifndef RDCTOUCH_NT_CONTROL
    if (g_Hosted95)
        return Snapshot->Root == X->Hosted95Root && X->Hosted95PathLength;
#else
    (void)X;
#endif
    return Snapshot->Root == g_CalibrationRoot && Snapshot->Parameters == g_CalibrationParameters;
}

static void DecodeCalBinding(const CAL_VALUE *Value, int Canonical,
                             struct rdch_cal_record *Record, struct rdch_load_binding *Binding)
{
    switch (ClassifyCalValue(Value, Canonical, NULL)) {
    case RDCH_BIND_A:
        Binding->value = RDCH_LOAD_ABSENT;
        break;
    case RDCH_BIND_D:
        Binding->value = RDCH_LOAD_DAMAGED;
        break;
    case RDCH_BIND_V:
        if (rdch_cal_decode(Record, Value->Bytes, Value->Size, Canonical) == RDCH_SEAL_VALID) {
            Binding->value = RDCH_LOAD_VALID;
            Binding->record = Record;
            break;
        }
        Binding->value = RDCH_LOAD_DAMAGED;
        break;
    default:
        Binding->value = RDCH_LOAD_UNAVAILABLE;
        break;
    }
}

static void WidenCalibrationId(const CAL_SNAPSHOT *Snapshot, PWCHAR Id)
{
    unsigned i;

    for (i = 0; Snapshot->Id[i]; ++i) Id[i] = (WCHAR)Snapshot->Id[i];
    Id[i] = 0;
}

static BOOLEAN ReadStartCalibration(DEVX *X, struct rdch_cal_record *Record,
                                    BOOLEAN *SealVerified)
{
    CAL_SNAPSHOT snapshot = {0};
    CAL_OBSERVATION seen;
    struct rdch_load_context context = {0};
    struct rdch_load_binding canonical = {0}, backup = {0};
    struct rdch_cal_record c, b;
    struct rdch_load_decision decision;
    WCHAR id[RDCH_INI_ID_MAX + 1];
    unsigned i;

    X->CaptureNameVerified = FALSE;
    CalibrationLocator(X, &snapshot);
    if (!snapshot.Root) return FALSE;
    WidenCalibrationId(&snapshot, id);
    ObserveCalibration(&snapshot, id, &seen, FALSE);
    for (i = 0; i < RTL_NUMBER_OF(seen.Open); ++i) {
        if (NT_SUCCESS(seen.Open[i])) continue;
#ifndef RDCTOUCH_NT_CONTROL
        /* A missing installed Parameters root cannot authorize first capture. */
        if (g_Hosted95 && i < 2) return FALSE;
#endif
        X->CaptureNameVerified = seen.Missing;
        return FALSE;
    }
    if (seen.Conflict || !NT_SUCCESS(seen.NameStatus)) return FALSE;
    X->CaptureNameVerified = TRUE;

    DecodeCalBinding(&seen.Value[0], 1, &c, &canonical);
    DecodeCalBinding(&seen.Value[1], 0, &b, &backup);
    context.kind = X->StatusKinds & (1 << RDCH_ST_KIND_SCREEN) ?
                   RDCH_ST_KIND_SCREEN : RDCH_ST_KIND_PEN;
    context.delivery = RDCH_LOAD_START;
    context.source = RDCH_LOAD_REGISTRY_PAIR;
    decision = rdch_load_decide(&context, &canonical, &backup);
    if (!decision.record) return FALSE;
    *Record = *decision.record;
    /* The selected value passed validation, including the CRC for a seal. */
    *SealVerified = seen.Value[decision.action == RDCH_LOAD_BACKUP ? 1 : 0].Size == RDCH_SEAL_BYTES;
    return TRUE;
}

static rdch_u32 CaptureClock(void *Context)
{
    (void)Context;
    return NowMs();
}

/* ControlIoctl checks the real IRP and file before entering the core. */
static int CaptureAuthorized(void *Context, rdch_u32 Operation, const void *Owner)
{
    DEVX *x = Context;
    (void)Operation; (void)Owner;
    if (x && x->Capture.lease.value && x->CaptureEpochOwner != ConsoleEpoch(NULL))
        rdch_cap_cleanup(&x->Capture, x->Capture.lease.owner);
    return 1;
}

static int CaptureAllowed(void *Context, rdch_u32 Operation, unsigned Kind, unsigned Flags)
{
    DEVX *x = Context;

#ifndef RDCTOUCH_NT_CONTROL
    if (g_StatusWithhold) return 0;
#endif
    if (Operation == RDCHCTL_CAL_IDENTITY)
        return !x->Native && !x->Stopping && !x->ReadGone;
    if (Operation == RDCHCTL_CAL_SAVE && Flags == RDCH_CAP_VERIFY) return 0;
    if (Operation == RDCHCTL_CAL_BEGIN) {
        ULONG i;
        /* A source-less hold or queued event cannot be released selectively. */
        if ((x->ReportPending && !x->PendingOwner) ||
            ((x->LastKeys || x->LastKey) && !x->KeysOwner) ||
            (x->LastPointer[0].buttons && !x->PointerOwner[0]) ||
            (x->LastPointer[1].buttons && !x->PointerOwner[1]) ||
            (!x->GestureOwner && (x->Eng.buttons || tw_engine_busy(&x->Eng))))
            return 0;
        for (i = x->Qt; i != x->Qh; i = (i + 1) % QLEN)
            if (!x->ReportOwner[i]) return 0;
    }
    return CaptureAvailable(x, Kind);
}

static BOOLEAN SameCaptureRoot(const DEVX *A, const DEVX *B)
{
#ifndef RDCTOUCH_NT_CONTROL
    if (g_Hosted95) {
        unsigned i;
        if (A->Hosted95PathLength != B->Hosted95PathLength) return FALSE;
        for (i = 0; i < A->Hosted95PathLength; ++i) {
            char a = A->Hosted95Path[i], b = B->Hosted95Path[i];
            if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
            if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
            if (a != b) return FALSE;
        }
        return TRUE;
    }
#endif
    return A->CaptureRoot == B->CaptureRoot;
}

static int CaptureLocatorBusy(void *Context)
{
    DEVX *x = Context;
    unsigned i;

    for (i = 0; i < RDCTCTL_SLOTS; ++i) {
        DEVX *peer = g_Slots[i];
        KIRQL irql;
        BOOLEAN busy;
        if (!peer || peer == x) continue;
        KeAcquireSpinLock(&peer->Lock, &irql);
        busy = peer->Capture.running && SameCaptureRoot(peer, x) &&
               (peer->Capture.lease.value || peer->Capture.write.value) &&
               SameBytes(peer->CalibrationId, x->CalibrationId,
                         x->Capture.route.binding_len + 1);
        KeReleaseSpinLock(&peer->Lock, irql);
        if (busy) return 1;
    }
    return 0;
}

/* Output is shared at the report IDs, so retain its source at each stage. */
static void ResetCaptureCollection(DEVX *X, unsigned Collection)
{
    unsigned owner = Collection + 1;
    unsigned src, dst = X->Qt;
    BOOLEAN release = X->GestureOwner == (int)owner;

    if (X->GestureOwner == owner) {
        X->ResettingReports = TRUE;
        tw_engine_reset(&X->Eng);
        X->ResettingReports = FALSE;
        X->Eng.st.rawdown = 0;
        X->GestureOwner = 0;
        X->ActivityEpoch = 0;
        ClearPenOwner(X);
    }
    for (src = X->Qt; src != X->Qh; src = (src + 1) % QLEN) {
        if (X->ReportOwner[src] == owner) continue;
        X->Q[dst] = X->Q[src];
        X->ReportOwner[dst] = X->ReportOwner[src];
        dst = (dst + 1) % QLEN;
    }
    X->Qh = dst;
#ifndef RDCTOUCH_NT_CONTROL
    X->Placed = FALSE;
#endif
    if (X->ReportPending && X->PendingOwner == owner) X->ReportPending = FALSE;
    if (X->KeysOwner == owner && (X->LastKeys || X->LastKey)) X->Releases |= RELEASE_KEYS;
    if (X->PointerOwner[0] == owner && X->LastPointer[0].buttons) X->Releases |= RELEASE_ABS;
    if (X->PointerOwner[1] == owner && X->LastPointer[1].buttons) X->Releases |= RELEASE_REL;
    ResetCollectionInput(X, Collection);
    if (release) GroupLift(X);
}

/* The collection's tool is on the screen by its last frame, or by one that has
 * begun.
 */
static ULONG ToolStays(const DEVX *X, int Collection)
{
    const struct tw_partial *p = &X->Hid.partial[Collection];
    ULONG bit = 1UL << Collection;
    return p->expect > p->got ? bit : X->ToolDown & bit;
}

/* Such a finger or pen gives no input until it lifts. One that had lifted before
 * works at the next touch.
 */
static void CaptureLeave(void *Context, unsigned Kind)
{
    DEVX *x = Context;
    int i;

    if (Kind) {
        i = CaptureCollection(x, Kind);
        x->WaitForUp |= ToolStays(x, i);
        ResetCaptureCollection(x, i);
        return;
    }
    for (i = 0; i < x->Hid.ndigi; ++i) {
        int app = x->Hid.d[i].app;
        if (app == TW_APP_TOUCHSCREEN || app == TW_APP_PEN)
            x->WaitForUp |= ToolStays(x, i);
    }
    ResetReports(x, FALSE);
}

static int CaptureEnter(void *Context, unsigned Kind)
{
    DEVX *x = Context;
    int collection = CaptureCollection(x, Kind);
    /* Down only when a contact is known down. A digitizer keeps reporting a
     * contact that stays, so a screen with no report since the start is
     * untouched and its first touch is the first target's. */
    /* A contact the last capture left on the screen is known down too. */
    int up = !(ToolStays(x, collection) | (x->WaitForUp & (1UL << collection)));

    ResetCaptureCollection(x, collection);
    x->CaptureNext = x->CaptureCount = 0;
    return up;
}

static enum rdch_cap_result CaptureCandidate(void *Context, unsigned Flags,
    const void *Owner, rdch_u32 Token, const struct rdch_cal_record *Record)
{
    DEVX *x = Context;
    UCHAR encoded[RDCH_CAL_BYTES];
    (void)Owner; (void)Token;
    /* USB uses only the normalized affine and reset modes. */
    if (Record->mode != 0 && Record->mode != 2) return RDCH_CAP_INVALID;
    if (Flags == RDCH_CAP_REAPPLY &&
        (!x->CalibrationReadback || !rdch_cal_encode(encoded, sizeof(encoded), Record) ||
         !SameBytes(encoded, x->CalibrationReadback, sizeof(encoded))))
        return RDCH_CAP_INVALID;
    return RDCH_CAP_OK;
}

static enum rdch_cap_result CaptureConfirm(void *Context, const void *Owner,
    const rdch_u8 *Expected, rdch_u8 *Actual)
{
    DEVX *x = Context;
    (void)Owner;
    if (!x->CalibrationReadback || !SameBytes(Expected, x->CalibrationReadback, RDCH_CAL_BYTES))
        return RDCH_CAP_INVALID;
    RtlCopyMemory(Actual, x->CalibrationReadback, RDCH_CAL_BYTES);
    /* A halted reader keeps its in-force fit. Start will read the store again. */
    return x->ReadHalted ? RDCH_CAP_DEFERRED : RDCH_CAP_OK;
}

static const struct rdch_cap_host g_CaptureHost = {
    CaptureClock, CaptureAuthorized, CaptureAllowed, CaptureLocatorBusy,
    CaptureEnter, CaptureLeave, CaptureCandidate, CaptureConfirm
};

static void StartCapture(DEVX *X, const struct rdch_cal_record *Record)
{
    struct rdch_cap_route route = {0};
    CAL_SNAPSHOT locator = {0};

    CalibrationLocator(X, &locator);
    X->CaptureRoot = locator.Root ? g_CalibrationRoot : NULL;
    route.id = X->CaptureSlot;
    route.generation = X->FillGeneration;
    route.kinds = X->StatusKinds;
    route.bounds[1] = route.bounds[3] = 65535;
#ifdef RDCTOUCH_NT_CONTROL
    route.bind_owner = TRUE;
    route.store = 3;
#else
    route.store = (g_HostedNt || g_Hosted95) ? 4 : 2;
#endif
    if (locator.Root && X->CaptureNameVerified) {
        route.binding = X->CalibrationId;
        while (route.binding[route.binding_len]) ++route.binding_len;
#ifndef RDCTOUCH_NT_CONTROL
        if (g_HostedNt && g_HostedCalPathLength) {
            route.path = g_HostedCalPath;
            route.path_len = g_HostedCalPathLength;
        } else if (g_Hosted95) {
            route.path = X->Hosted95Path;
            route.path_len = X->Hosted95PathLength;
        }
#endif
    }
    X->WaitForUp = X->ToolUp = X->ToolDown = X->BrokenCaptureFrame = 0;
    RtlZeroMemory(X->OrphanPackets, sizeof(X->OrphanPackets));
    rdch_cap_init(&X->Capture, &g_CaptureHost, X, &g_CaptureToken);
    rdch_cap_start(&X->Capture, &route, Record);
}

static BOOLEAN ReadCanonicalCalibration(const CAL_SNAPSHOT *Snapshot, UCHAR *Record,
                                    BOOLEAN *Sealed)
{
    CAL_OBSERVATION seen;
    CAL_VALUE *value = &seen.Value[0];
    WCHAR id[RDCH_INI_ID_MAX + 1];
    unsigned i;

    WidenCalibrationId(Snapshot, id);
    ObserveCalibration(Snapshot, id, &seen, TRUE);
    for (i = 0; i < RTL_NUMBER_OF(seen.Open); ++i)
        if (!NT_SUCCESS(seen.Open[i])) return FALSE;
    if (seen.Conflict || !NT_SUCCESS(seen.NameStatus) || !NT_SUCCESS(value->Status) ||
        value->Type != REG_BINARY) return FALSE;
    *Sealed = value->Size == RDCH_SEAL_BYTES;
    return rdch_seal_decode(Record, value->Bytes, value->Size, 1);
}

static NTSTATUS CaptureIoctl(PDEVICE_OBJECT D, PIRP Irp, PIO_STACK_LOCATION Sp,
                             ULONG Code, UCHAR *Buffer, ULONG In, ULONG Out)
{
    static struct rdch_cap absent = {&g_CaptureHost};
    static const NTSTATUS transport[] = {
        STATUS_SUCCESS, STATUS_INVALID_DEVICE_REQUEST, STATUS_INVALID_PARAMETER,
        STATUS_BUFFER_TOO_SMALL, STATUS_ACCESS_DENIED
    };
    CAL_SNAPSHOT locator = {0};
    UCHAR record[RDCH_CAL_BYTES];
    DEVX *x;
    struct rdch_cap *cap;
    const void *owner = NULL;
    unsigned used = 0;
    ULONG id = Buffer && In >= 24 ? rdch_get32(Buffer + 4) : 0;
    ULONG epoch;
    KIRQL slotIrql, irql;
    enum rdch_cap_result result;
    BOOLEAN readback = FALSE, sealed = FALSE, drain = FALSE;
    rdch_u32 lease;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    if (D != g_Control) {
        KeSetEvent(&g_ControlGate, 0, FALSE);
        return STATUS_NO_SUCH_DEVICE;
    }
#ifdef RDCTOUCH_NT_CONTROL
    {
        ULONG session, console;
        if (!ConsoleNotificationsArmed()) {
            KeSetEvent(&g_ControlGate, 0, FALSE);
            return STATUS_ACCESS_DENIED;
        }
        epoch = ConsoleEpoch(&console);
        owner = Sp->FileObject;
        if (!Sp->FileObject || Sp->FileObject->FsContext != &g_WriteOpen ||
            console == MAXULONG || !NT_SUCCESS(IoGetRequestorSessionId(Irp, &session)) ||
            session != console) {
            KeSetEvent(&g_ControlGate, 0, FALSE);
            return STATUS_ACCESS_DENIED;
        }
    }
#else
    (void)Sp;
    epoch = ConsoleEpoch(NULL);
#endif
    if (Code == RDCHCTL_CAL_BEGIN && g_Reloading) {
        KeSetEvent(&g_ControlGate, 0, FALSE);
        return STATUS_DEVICE_BUSY;
    }
    x = id && id <= RDCTCTL_SLOTS ? g_Slots[id - 1] : NULL;
    if (x && Buffer && In >= 24 && rdch_get16(Buffer) == 1 && !rdch_get32(Buffer + 20)) {
        BOOLEAN apply = Code == RDCHCTL_CAL_APPLY && In == 24 && Out >= 24 &&
                        !rdch_get16(Buffer + 2) && !rdch_get16(Buffer + 14);
        BOOLEAN reapply = Code == RDCHCTL_CAL_SAVE && In == 88 && Out >= 32 &&
                          rdch_get16(Buffer + 2) == RDCH_CAL_BYTES &&
                          rdch_get16(Buffer + 14) == RDCH_CAP_REAPPLY &&
                          !rdch_get32(Buffer + 16);
        unsigned kind = rdch_get16(Buffer + 12);
        /* The gate pins the slot across passive registry I/O. Dispatch checks
         * the owner, generation and tokens again under the delivery lock. */
        KeAcquireSpinLock(&x->Lock, &irql);
        if (x->Capture.running && !x->SurpriseRemoved &&
            x->FillGeneration == rdch_get32(Buffer + 8) &&
            ((apply && x->Capture.write.value &&
              x->Capture.write.value == rdch_get32(Buffer + 16) &&
              x->Capture.write.kind == kind && x->Capture.write.owner == owner) ||
             (reapply && (kind == RDCH_ST_KIND_SCREEN || kind == RDCH_ST_KIND_PEN) &&
              CaptureAvailable(x, kind))))
            CalibrationLocator(x, &locator);
        KeReleaseSpinLock(&x->Lock, irql);
        if (locator.Root) readback = ReadCanonicalCalibration(&locator, record, &sealed);
    }
    KeAcquireSpinLock(&g_SlotLock, &slotIrql);
    if (x) KeAcquireSpinLock(&x->Lock, &irql);
    cap = x && x->Capture.host ? &x->Capture : &absent;
    if (x && x->SurpriseRemoved) rdch_cap_stop(&x->Capture);
    if (epoch != ConsoleEpoch(NULL)) result = RDCH_CAP_UNAUTHORIZED;
    else {
        struct rdch_cal_record previous;
        int hadRecord;
        lease = cap->lease.value;
        if (Code == RDCHCTL_CAL_APPLY) {
            previous = cap->installed;
            hadRecord = cap->has_record;
        }
        if (x) x->CalibrationReadback = readback ? record : NULL;
        result = rdch_cap_call(cap, Code, owner, Buffer, In, Buffer, Out, &used);
        if (x) {
            drain = lease != cap->lease.value;
            x->CalibrationReadback = NULL;
            if (result == RDCH_CAP_OK && Code == RDCHCTL_CAL_BEGIN &&
                rdch_get16(Buffer + 20) == RDCH_CAP_OK)
                x->CaptureEpochOwner = epoch;
            if (result == RDCH_CAP_OK && Code == RDCHCTL_CAL_APPLY &&
                rdch_get16(Buffer + 20) == RDCH_CAP_OK) {
                /* CaptureLeave queued releases before the fit was published. */
                drain = TRUE;
                if (tw_cal_set_fit(&x->Eng, &cap->installed) == 1) {
                    x->FitRevision = cap->installed.revision;
                    x->FitRotation = cap->installed.rotation;
                    x->FitSealVerified = sealed;
                    ++x->FitSequence;
                } else {
                    cap->installed = previous;
                    cap->has_record = hadRecord;
                    rdch_put32(Buffer + 16, 0);
                    rdch_put16(Buffer + 20, RDCH_CAP_INVALID);
                }
            }
            if ((cap->lease.value || cap->write.value) && !x->TimerOn) ArmTimer(x);
        }
    }
    if (x) {
        if (drain) HoldRequest(x);
        KeReleaseSpinLock(&x->Lock, irql);
    }
    KeReleaseSpinLock(&g_SlotLock, slotIrql);
    KeSetEvent(&g_ControlGate, 0, FALSE);
    if (drain) {
        Drain(x);
        ReleaseRequest(x);
    }
    Irp->IoStatus.Information = used;
    return transport[result];
}

#ifdef RDCTOUCH_NT_CONTROL
static void CleanupCapture(PDEVICE_OBJECT D, PFILE_OBJECT File)
{
    DEVX *owners[RDCTCTL_SLOTS];
    unsigned count = 0, i;
    KIRQL irql;

    if (!File) return;
    KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    File->FsContext = NULL;
    if (D == g_Control) for (i = 0; i < RDCTCTL_SLOTS; ++i) {
        DEVX *x = g_Slots[i];
        if (!x) continue;
        KeAcquireSpinLock(&x->Lock, &irql);
        if (x->Capture.lease.owner == File) {
            HoldRequest(x);
            owners[count++] = x;
        }
        rdch_cap_cleanup(&x->Capture, File);
        KeReleaseSpinLock(&x->Lock, irql);
    }
    KeSetEvent(&g_ControlGate, 0, FALSE);
    for (i = 0; i < count; ++i) {
        Drain(owners[i]);
        ReleaseRequest(owners[i]);
    }
}
#endif

/* Capture only immutable registry input and publication counters. The
 * device can stop or be removed while the registry is being read. */
static void CaptureCalibration(PDEVICE_OBJECT D, ULONG Index, CAL_SNAPSHOT *Snapshot)
{
    KIRQL irql, deviceIrql;
    PLIST_ENTRY entry;
    RtlZeroMemory(Snapshot, sizeof(*Snapshot));
    KeAcquireSpinLock(&g_SlotLock, &irql);
    if (D == g_Control) {
        for (entry = g_SnapshotDevices.Flink; entry != &g_SnapshotDevices; entry = entry->Flink) {
            DEVX *x = CONTAINING_RECORD(entry, DEVX, SnapshotLink);
            if (x->DiagIndex != Index) continue;
            KeAcquireSpinLock(&x->Lock, &deviceIrql);
            if (x->Started && !x->Stopping && !x->ReadGone && !x->SurpriseRemoved) {
                CalibrationLocator(x, Snapshot);
                Snapshot->Generation = x->FillGeneration;
                Snapshot->Sequence = x->FitSequence;
                Snapshot->Revision = x->FitRevision;
            }
            KeReleaseSpinLock(&x->Lock, deviceIrql);
            break;
        }
    }
    KeReleaseSpinLock(&g_SlotLock, irql);
}

static void CompareCalibration(const CAL_SNAPSHOT *Snapshot, struct rdch_bind_observation *State)
{
    CAL_OBSERVATION previous, current;
    WCHAR id[RDCH_INI_ID_MAX + 1];
    unsigned i;

    RtlZeroMemory(State, sizeof(*State));
    if (!Snapshot->Root) return;
    State->bound = 1;
    State->route = Snapshot->Parameters ? RDCH_BIND_ROUTE_PARAMETERS : RDCH_BIND_ROUTE_DIRECT;
    State->revision = Snapshot->Revision;
    WidenCalibrationId(Snapshot, id);
    ObserveCalibration(Snapshot, id, &previous, FALSE);
    for (i = 0; i < 2; ++i) {
        ObserveCalibration(Snapshot, id, &current, FALSE);
        if (SameBytes(&previous, &current, sizeof(current))) break;
        RtlCopyMemory(&previous, &current, sizeof(previous));
    }
    if (i == 2) return;
    State->settled = TRUE;
    State->conflict = current.Conflict;
    for (i = 0; i < RTL_NUMBER_OF(State->open); ++i)
        State->open[i] = CalibrationOutcome(current.Open[i]);
    if (!NT_SUCCESS(current.NameStatus)) State->open[3] = RDCH_BIND_ERROR;
    State->canonical = ClassifyCalValue(&current.Value[0], 1, &State->canonical_revision);
    State->backup = ClassifyCalValue(&current.Value[1], 0, NULL);
}

static NTSTATUS SnapshotIoctl(PDEVICE_OBJECT D, UCHAR *Buffer, ULONG In, ULONG Out,
                              PULONG_PTR Used)
{
    struct rdch_snapshot header = {RDCH_DRV_TOUCH, 0, 0, 0, 0};
    struct rdch_snapshot_block blocks[11];
    CAL_SNAPSHOT fit;
    struct rdch_bind_observation calibration;
    KIRQL slotIrql, deviceIrql, diagIrql;
    unsigned count = 0, dropped;
    NTSTATUS st = STATUS_NO_SUCH_DEVICE;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (In < 4 || Out < RDCH_SN_SIZE) return STATUS_BUFFER_TOO_SMALL;
    if (!Buffer) return STATUS_INVALID_PARAMETER;
    header.index = rdch_get32(Buffer);
#ifndef RDCTOUCH_NT_CONTROL
    /* Keep the hosted PDO and its root pinned through registry observation. */
    if (g_Hosted95)
        KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
#endif
    if (header.index != RDCH_SN_SCOPE_DRIVER) {
        CaptureCalibration(D, header.index, &fit);
        CompareCalibration(&fit, &calibration);
    }
#ifndef RDCTOUCH_NT_CONTROL
    if (!g_Hosted95)
#endif
        KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&g_SlotLock, &slotIrql);
    if (D == g_Control) {
        if (header.index == RDCH_SN_SCOPE_DRIVER) {
            KeAcquireSpinLock(&g_DiagLock, &diagIrql);
            header.level = g_Head.level;
            count = CopyDriverSnapshot(blocks);
            KeReleaseSpinLock(&g_DiagLock, diagIrql);
        } else {
            PLIST_ENTRY entry;
            for (entry = g_SnapshotDevices.Flink; entry != &g_SnapshotDevices; entry = entry->Flink) {
                DEVX *x = CONTAINING_RECORD(entry, DEVX, SnapshotLink);
                if (x->DiagIndex != header.index) continue;
                st = STATUS_DEVICE_NOT_READY;
                KeAcquireSpinLock(&x->Lock, &deviceIrql);
                if (x->Capture.lease.value) st = STATUS_DEVICE_BUSY;
                else if (x->Started && !x->Stopping && !x->ReadGone && !x->SurpriseRemoved) {
                    ULONG epoch;
                    KeAcquireSpinLock(&g_DiagLock, &diagIrql);
                    header.level = g_Head.level;
                    epoch = g_CaptureEpoch;
                    KeReleaseSpinLock(&g_DiagLock, diagIrql);
                    header.function = RDCH_FN_USB_TOUCH;
                    count = CopyDeviceSnapshot(x, &header, epoch, blocks);
                    calibration.unchanged = CalibrationRootUnchanged(x, &fit) && !x->Native &&
                        fit.Generation == x->FillGeneration && fit.Sequence == x->FitSequence &&
                        fit.Revision == x->FitRevision &&
                        SameBytes(fit.Id, x->CalibrationId, sizeof(fit.Id));
                    rdch_put32(g_SnapshotCopy.cal + RDCH_SN_CAL_STORE_STATE,
                               rdch_bind_state(&calibration));
                }
                KeReleaseSpinLock(&x->Lock, deviceIrql);
                break;
            }
        }
    }
    KeReleaseSpinLock(&g_SlotLock, slotIrql);
    if (count) {
        count = rdch_sn_prepare(&header, blocks, count, &dropped, &g_SnapshotCopy.parser);
        if (count) {
            *Used = rdch_snapshot_write(Buffer, Out, &header, blocks, count);
            st = STATUS_SUCCESS;
        } else st = STATUS_INTERNAL_ERROR;
    }
    KeSetEvent(&g_ControlGate, 0, FALSE);
    return st;
}

static NTSTATUS DiagnosticIoctl(PDEVICE_OBJECT D, ULONG Code, UCHAR *Buffer,
                                ULONG In, ULONG Out, PULONG_PTR Used)
{
    struct rdch_log_info info;
    KIRQL slotIrql, diagIrql;
    NTSTATUS st = STATUS_SUCCESS;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (Code == RDCHCTL_SET_LEVEL) {
        if (D != g_Control) return STATUS_NO_SUCH_DEVICE;
        if (!Buffer && (In || Out)) return STATUS_INVALID_PARAMETER;
        if (In < 4) return STATUS_BUFFER_TOO_SMALL;
        return SetDebugLevel(D, rdch_get32(Buffer));
    }
    /* The slot lock keeps the control object current through the copy. */
    KeAcquireSpinLock(&g_SlotLock, &slotIrql);
    if (D != g_Control) st = STATUS_NO_SUCH_DEVICE;
    else if (!Buffer && (In || Out)) st = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(st) && Code == RDCHCTL_GET_LOG) {
        unsigned i;
        for (i = 0; i < RDCTCTL_SLOTS; ++i) {
            DEVX *x = g_Slots[i];
            KIRQL irql;
            if (!x) continue;
            KeAcquireSpinLock(&x->Lock, &irql);
            if (x->Capture.lease.value) st = STATUS_DEVICE_BUSY;
            KeReleaseSpinLock(&x->Lock, irql);
        }
    }
    if (NT_SUCCESS(st)) switch (Code) {
    case RDCHCTL_GET_VERSION:
        if (Out < 8) {
            st = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        rdch_put32(Buffer, 0x0100);
        rdch_put32(Buffer + 4, RDCHCAP_VALID | RDCHCAP_USB_TOUCH | RDCHCAP_GET_LOG |
                   RDCHCAP_GET_DIAGNOSTICS | RDCHCAP_LIST_DEVICES | RDCHCAP_SET_LEVEL |
                   RDCHCAP_TOUCH_FUNCTIONS | RDCHCAP_STATUS | RDCHCAP_LIVE | RDCHCAP_RELOAD | RDCHCAP_GET_SNAPSHOT |
                   RDCHCAP_SNAPSHOT_DETAIL | RDCHCAP_CALIB
#ifndef RDCTOUCH_NT_CONTROL
                   | (Hosted() ? RDCH_WHEEL_CAPS : 0)
#endif
                   );
        *Used = 8;
        if (Out >= 12) {
            rdch_put32(Buffer + 8, RDCH_DRV_TOUCH);
            *Used = 12;
        }
        break;
    case RDCHCTL_LIST_DEVICES:
        KeAcquireSpinLock(&g_DiagLock, &diagIrql);
        if (Out < g_Evidence.count * RDCH_EV_SIZE) st = STATUS_BUFFER_TOO_SMALL;
        else if (g_Evidence.count) {
            *Used = g_Evidence.count * RDCH_EV_SIZE;
            RtlCopyMemory(Buffer, g_Evidence.entry, *Used);
        }
        KeReleaseSpinLock(&g_DiagLock, diagIrql);
        break;
    case RDCHCTL_GET_LOG:
    case RDCHCTL_GET_DIAGNOSTICS:
        if (Out < RDCH_LG_SIZE) {
            st = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        RtlZeroMemory(&info, sizeof(info));
        info.driver = RDCH_DRV_TOUCH;
        info.driver_ver = TOUCH_DRIVER_VERSION;
        info.uptime_ms = NowMs();
        info.flags = RDCH_LG_F_DEBUG_COPY;
        info.ring_size = sizeof(g_Ring);
        info.ring_total = RDCH_UNKNOWN;
        KeAcquireSpinLock(&g_DiagLock, &diagIrql);
        info.ring_bytes = g_RingBytes;
        if (Code == RDCHCTL_GET_LOG)
            *Used = rdch_log_answer(Buffer, Out, &g_Head, &info, CopyRing);
        else
            *Used = rdch_diagnostics_answer(Buffer, Out, &g_Head, &info, &g_Refusals);
        KeReleaseSpinLock(&g_DiagLock, diagIrql);
        break;
    default:
        st = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    KeReleaseSpinLock(&g_SlotLock, slotIrql);
    return st;
}

static NTSTATUS ControlIoctl(PDEVICE_OBJECT D, PIRP Irp, PIO_STACK_LOCATION Sp)
{
    struct rdctctl_header *h = Irp->AssociatedIrp.SystemBuffer;
    ULONG in = Sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG out = Sp->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG code = Sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG bytes = sizeof(*h);
    struct tw_cmd cmd;
    BOOLEAN get = FALSE;
    DEVX *x;
    UCHAR count;
    NTSTATUS st;
#ifdef RDCTOUCH_NT_CONTROL
    if ((code == RDCHCTL_SET_LEVEL || code == RDCHCTL_RELOAD || code == IOCTL_RDCTCTL_COMMAND) &&
        (!Sp->FileObject || Sp->FileObject->FsContext != &g_WriteOpen))
        return STATUS_ACCESS_DENIED;
#endif
    switch (code) {
    case RDCHCTL_GET_VERSION:
    case RDCHCTL_GET_DIAGNOSTICS:
    case RDCHCTL_GET_LOG:
    case RDCHCTL_LIST_DEVICES:
    case RDCHCTL_SET_LEVEL:
        return DiagnosticIoctl(D, code, (UCHAR *)h, in, out, &Irp->IoStatus.Information);
    case RDCHCTL_CAL_BEGIN:
    case RDCHCTL_CAL_READ:
    case RDCHCTL_CAL_END:
    case RDCHCTL_CAL_SAVE:
    case RDCHCTL_CAL_IDENTITY:
    case RDCHCTL_CAL_APPLY:
        return CaptureIoctl(D, Irp, Sp, code, (UCHAR *)h, in, out);
    case RDCHCTL_STATUS:
        return StatusIoctl(D, Irp, (UCHAR *)h, out);
    case RDCHCTL_LIVE:
        return LiveIoctl(D, Irp, (UCHAR *)h, out);
    case RDCHCTL_RELOAD:
        return ReloadIoctl(D, Irp, (UCHAR *)h, in, out);
    case RDCHCTL_GET_SNAPSHOT:
        return SnapshotIoctl(D, (UCHAR *)h, in, out, &Irp->IoStatus.Information);
    }
    if (code != IOCTL_RDCTCTL_INFO && code != IOCTL_RDCTCTL_COMMAND &&
        code != IOCTL_RDCTCTL_CONTACTS && code != IOCTL_RDCTCTL_GETCFG)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (in < sizeof(*h) || out < sizeof(*h)) return STATUS_BUFFER_TOO_SMALL;
    if (!h) return STATUS_INVALID_PARAMETER;
    st = STATUS_SUCCESS;
    if (h->size != sizeof(*h) || h->version != RDCTCTL_VERSION) {
        st = STATUS_INVALID_PARAMETER;
    } else if (code == IOCTL_RDCTCTL_INFO) {
        bytes += sizeof(struct tw_info);
    } else if (code == IOCTL_RDCTCTL_CONTACTS) {
        bytes += sizeof(struct tw_touch);
    } else if (code == IOCTL_RDCTCTL_GETCFG) {
        get = TRUE;
        bytes += sizeof(cmd);
    } else if (in < sizeof(*h) + sizeof(cmd)) {
        st = STATUS_BUFFER_TOO_SMALL;
    } else {
        RtlCopyMemory(&cmd, h + 1, sizeof(cmd));
        get = cmd.op == TWC_GETCFG;
        if (get) bytes += sizeof(cmd);
        if (cmd.magic != TW_MAGIC) st = STATUS_INVALID_PARAMETER;
    }
    if (NT_SUCCESS(st) && out < bytes) st = STATUS_BUFFER_TOO_SMALL;
    if (NT_SUCCESS(st)) st = ControlLookup(D, h->index, &x, &count);
    if (NT_SUCCESS(st)) {
        if (code == IOCTL_RDCTCTL_INFO) {
            st = FillInfo(x, (struct tw_info *)(h + 1), count);
        } else if (code == IOCTL_RDCTCTL_CONTACTS) {
            st = FillContacts(x, (struct tw_touch *)(h + 1));
        } else {
            st = RunCommand(x, &cmd, get);
            if (get && NT_SUCCESS(st)) RtlCopyMemory(h + 1, &cmd, sizeof(cmd));
        }
        ReleaseRequest(x);
    }
    if (NT_SUCCESS(st)) {
        h->result = (ULONG)st;
        Irp->IoStatus.Information = bytes;
    }
    return st;
}

#ifndef RDCTOUCH_NT_CONTROL
/* Under g_SlotLock. The device a collection belongs to. HIDCLASS.SYS of 98,
 * 98 SE and Me keeps the address of the FDO's extension in the first entries of
 * a collection's one (read in memory of 98 SE and Me, at different places). */
static DEVX *CollectionOwner(PDEVICE_OBJECT D)
{
    PLIST_ENTRY entry;
    DEVX *owner = NULL;
    PVOID *ext = (PVOID *)D->DeviceExtension;
    ULONG i, n = D->Size > sizeof(DEVICE_OBJECT) ? (D->Size - sizeof(DEVICE_OBJECT)) / sizeof(PVOID) : 0;
    if (!ext) return NULL;
    if (n > 16) n = 16;
    for (entry = g_SnapshotDevices.Flink; entry != &g_SnapshotDevices; entry = entry->Flink) {
        DEVX *x = CONTAINING_RECORD(entry, DEVX, SnapshotLink);
        if (x->ClassExt == ext) return NULL;            /* an FDO */
        for (i = 0; i < n && ext[i] != x->ClassExt; i++) {}
        if (i < n) {
            if (owner) return NULL;
            owner = x;
        }
    }
    return owner;
}

/* A read of a collection on its way to the class, on 98, 98 SE and Me. MOUHID
 * reads again only after it has given VMOUSE what it had, and the class leaves
 * a read pending only when it holds nothing for that handle. So a pending read
 * of the absolute collection says that this reader has taken every absolute
 * report that was given to HID before the read began. */
static NTSTATUS MouseRead(PDEVICE_OBJECT D, PIRP Irp, PIO_STACK_LOCATION Sp)
{
    PFILE_OBJECT file = Sp->FileObject;
    KIRQL irql, deviceIrql;
    ULONG count = 0, i = MOUSE_READERS;
    NTSTATUS st;
    DEVX *x;
    KeAcquireSpinLock(&g_SlotLock, &irql);
    x = file ? CollectionOwner(D) : NULL;
    if (x) {
        KeAcquireSpinLock(&x->Lock, &deviceIrql);
        if (!x->Stopping) {
            for (i = 0; i < MOUSE_READERS && x->Reader[i].File != file; i++) {}
            if (i == MOUSE_READERS)
                for (i = 0; i < MOUSE_READERS && x->Reader[i].File; i++) {}
            if (i == MOUSE_READERS) x->ReadersFull = TRUE;
            else {
                x->Reader[i].File = file;
                x->Reader[i].Empty = FALSE;
                count = x->TouchCount;
                HoldRequest(x);
            }
        }
        KeReleaseSpinLock(&x->Lock, deviceIrql);
    }
    KeReleaseSpinLock(&g_SlotLock, irql);
    st = g_ClassDispatch[IRP_MJ_READ](D, Irp);
    if (i == MOUSE_READERS) return st;
    if (st == STATUS_PENDING) {
        KeAcquireSpinLock(&x->Lock, &irql);
        if (x->Reader[i].File == file) {
            x->Reader[i].Count = count;
            x->Reader[i].Empty = TRUE;
        }
        KeReleaseSpinLock(&x->Lock, irql);
        Drain(x);
    }
    ReleaseRequest(x);
    return st;
}

/* What a reader that goes had not taken no longer holds the others back. */
static void MouseClosed(PFILE_OBJECT File)
{
    PLIST_ENTRY entry;
    KIRQL irql, deviceIrql;
    ULONG i;
    DEVX *owner;
    do {
        owner = NULL;
        KeAcquireSpinLock(&g_SlotLock, &irql);
        for (entry = g_SnapshotDevices.Flink; entry != &g_SnapshotDevices && !owner; entry = entry->Flink) {
            DEVX *x = CONTAINING_RECORD(entry, DEVX, SnapshotLink);
            KeAcquireSpinLock(&x->Lock, &deviceIrql);
            for (i = 0; i < MOUSE_READERS; i++) {
                if (x->Reader[i].File != File) continue;
                x->Reader[i].File = NULL;
                if (!x->Stopping) {
                    HoldRequest(x);
                    owner = x;
                }
            }
            KeReleaseSpinLock(&x->Lock, deviceIrql);
        }
        KeReleaseSpinLock(&g_SlotLock, irql);
        if (owner) {
            Drain(owner);
            ReleaseRequest(owner);
        }
    } while (owner);
}
#endif

static NTSTATUS NTAPI DispatchControl(PDEVICE_OBJECT D, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    UCHAR mj = sp->MajorFunction;
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    if (D == g_Anchor) {
        if (mj == IRP_MJ_POWER) PoStartNextPowerIrp(Irp);
        Irp->IoStatus.Information = 0;
    } else
    /* A deleted control object can still receive cleanup and close while a
     * handle holds it alive. Its private type survives clearing g_Control.
     */
    if (D->DeviceType != RDCTCTL_TYPE) {
#ifndef RDCTOUCH_NT_CONTROL
        if (g_DeviceParameters && !g_HostUnknown && g_ClassDispatch[mj]) {
            if (mj == IRP_MJ_READ && sp->Parameters.Read.Length == TOUCH_ABSOLUTE_BYTES)
                return MouseRead(D, Irp, sp);
            if (mj == IRP_MJ_CLOSE && sp->FileObject) MouseClosed(sp->FileObject);
        }
#endif
        if (g_ClassDispatch[mj]) return g_ClassDispatch[mj](D, Irp);
        Irp->IoStatus.Information = 0;
    } else {
        switch (mj) {
        case IRP_MJ_CREATE:
            Irp->IoStatus.Information = 0;
#ifdef RDCTOUCH_NT_CONTROL
            st = ControlCreate(Irp, sp);
#else
            st = (sp->FileObject && sp->FileObject->FileName.Length)
                 ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
            /* By now Windows has its software keys. */
            if (NT_SUCCESS(st) && g_HostedNt) g_NativeWheel = RdchWheelNative();
#endif
            break;
        case IRP_MJ_CLOSE:
        case IRP_MJ_CLEANUP:
#ifdef RDCTOUCH_NT_CONTROL
            if (mj == IRP_MJ_CLEANUP) CleanupCapture(D, sp->FileObject);
#else
            if (mj == IRP_MJ_CLEANUP && Hosted() && sp->FileObject) RdchWheelCleanup(sp->FileObject);
#endif
            Irp->IoStatus.Information = 0;
            st = STATUS_SUCCESS;
            break;
        case IRP_MJ_DEVICE_CONTROL:
            Irp->IoStatus.Information = 0;
#ifndef RDCTOUCH_NT_CONTROL
            if (Hosted() && D == g_Control &&
                sp->Parameters.DeviceIoControl.IoControlCode == RDCHCTL_WHEEL_WAIT) {
                /* The queue's timer and cancel routine are in this image. */
                g_HostedDriver->DriverUnload = NULL;
                return RdchWheelWait(Irp);
            }
#endif
            st = ControlIoctl(D, Irp, sp);
            break;
        case IRP_MJ_PNP:
            st = Irp->IoStatus.Status;
            break;
        case IRP_MJ_POWER:
            PoStartNextPowerIrp(Irp);
            st = Irp->IoStatus.Status;
            break;
        default:
            Irp->IoStatus.Information = 0;
            break;
        }
    }
    Irp->IoStatus.Status = st;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

/* ---------------------------------------------------------------- PnP and power */
static NTSTATUS ForwardWait(DEVX *X, PIRP Irp)
{
    KEVENT ev;
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    SetTouchCompletion(X, Irp, SyncDone, &ev);
    if (IoCallDriver(X->Lower, Irp) == STATUS_PENDING) KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
    return Irp->IoStatus.Status;
}

/* Under Lock. A cancel routine that already owns an IRP completes it. */
static void TakeReads(DEVX *X, LIST_ENTRY *Reads)
{
    while (!IsListEmpty(&X->Reads)) {
        PLIST_ENTRY le = RemoveHeadList(&X->Reads);
        PIRP irp = CONTAINING_RECORD(le, IRP, Tail.Overlay.ListEntry);
        if (IoSetCancelRoutine(irp, NULL) != NULL) InsertTailList(Reads, le);
        else InitializeListHead(le);
    }
}

static void CompleteDisconnectedReads(DEVX *X, LIST_ENTRY *Reads)
{
    while (!IsListEmpty(Reads)) {
        PLIST_ENTRY le = RemoveHeadList(Reads);
        PIRP irp = CONTAINING_RECORD(le, IRP, Tail.Overlay.ListEntry);
        CompleteRequest(X, irp, STATUS_DEVICE_NOT_CONNECTED, 0);
    }
}

static NTSTATUS NTAPI DispatchPnp(PDEVICE_OBJECT D, PIRP Irp)
{
    DEVX *X = DX(D);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st;
    switch (sp->MinorFunction) {
    case IRP_MN_START_DEVICE: {
        /* A rebalance can send another start while the worker is running. */
        BOOLEAN bindingRefused = FALSE;
        BOOLEAN start = !X->Worker;
        if (start) {
            KIRQL irql;
            BeginConfig(X);
            KeAcquireSpinLock(&g_DiagLock, &irql);
            ClearRefusalLog(X);
            KeReleaseSpinLock(&g_DiagLock, irql);
        }
        st = ForwardWait(X, Irp);
        if (NT_SUCCESS(st) && start) {
            KIRQL irql;
            KeAcquireSpinLock(&X->Lock, &irql);
            X->InD0 = TRUE;
            KeReleaseSpinLock(&X->Lock, irql);
            st = Start(X, &bindingRefused);
            if (!NT_SUCCESS(st))
                FreeConfig(X, !X->SurpriseRemoved && st != STATUS_DEVICE_NOT_CONNECTED);
        } else if (start) {
            CaptureStartRefusal(X, RDCH_STEP_SYSTEM, RDCH_REASON_LOWER_START, st, 0, 0,
                                1UL << 5, "the driver below refused the start");
            Evidence(X, RDCH_STATE_DECLINED, RDCH_REASON_LOWER_START);
        }
        if (!NT_SUCCESS(st) && start) {
            KIRQL irql;
            KeAcquireSpinLock(&X->Lock, &irql);
            X->BindingRefused = bindingRefused;
            X->HaltStatus = bindingRefused ? STATUS_SUCCESS : st;
            KeReleaseSpinLock(&X->Lock, irql);
            EndConfig(X, FALSE);
        } else if (NT_SUCCESS(st) && !start) {
            KIRQL irql;
            KeAcquireSpinLock(&X->Lock, &irql);
            X->FillGeneration = NextFillGeneration();
            KeReleaseSpinLock(&X->Lock, irql);
        }
        Irp->IoStatus.Status = st;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return st;
    }
    case IRP_MN_SURPRISE_REMOVAL: {
        KIRQL irql;
        KeAcquireSpinLock(&X->Lock, &irql);
        X->SurpriseRemoved = TRUE;
        rdch_cap_stop(&X->Capture);
        KeReleaseSpinLock(&X->Lock, irql);
        /* fall through */
    }
    case IRP_MN_STOP_DEVICE:
        Stop(X, !X->SurpriseRemoved, FALSE);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_REMOVE_DEVICE:
        Stop(X, !X->SurpriseRemoved, TRUE);
#ifndef RDCTOUCH_NT_CONTROL
        if (g_DeviceParameters || g_Hosted95)
            KeWaitForSingleObject(&X->LevelReadIdle, Executive, KernelMode, FALSE, NULL);
#endif
        RemoveDiagnostics(X);
        ControlRemoved();
#ifdef RDCTOUCH_NT_CONTROL
        {
            KAFFINITY active = KeQueryActiveProcessors();
            /* A passive thread runs after the callbacks at raised IRQL. */
            while (active) {
                KAFFINITY processor = active & (~active + 1);
                KeSetSystemAffinityThread(processor);
                KeRevertToUserAffinityThread();
                active &= ~processor;
            }
        }
#endif
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(X->Lower, Irp);
}

static NTSTATUS NTAPI PowerDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Ctx)
{
    DEVX *X = (DEVX *)Ctx;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN d0 = sp->Parameters.Power.State.DeviceState == PowerDeviceD0;
    BOOLEAN succeeded = (BOOLEAN)NT_SUCCESS(Irp->IoStatus.Status);
    BOOLEAN drain = FALSE;
    KIRQL irql;
    (void)D;
    if (Irp->PendingReturned) IoMarkIrpPending(Irp);
    PoStartNextPowerIrp(Irp);
    KeAcquireSpinLock(&X->Lock, &irql);
    if (succeeded) {
        /* A contact from before power-down cannot carry its hold into D0. */
        if (X->InD0 && !d0 && !X->Stopping) {
            if (X->Capture.lease.value)
                rdch_cap_cleanup(&X->Capture, X->Capture.lease.owner);
            ResetReports(X, FALSE);
            PassReset(X);
            GroupLeave(X);
        }
        if (d0 && !X->InD0 && X->Started && !X->Stopping && !X->ReadGone) GroupJoin(X);
        X->InD0 = d0;
    }
    if (!--X->PowerBelow) KeSetEvent(&X->PowerClear, 0, FALSE);
    if (!X->Stopping) {
        if (succeeded && d0 && !X->ReadGone) {
            X->ReadHalted = FALSE;
            X->HaltStatus = STATUS_SUCCESS;
            X->ReadFailures = X->ReadCancels = 0;
            X->ReadRetryOwed = FALSE;
            X->ResetRequested = X->RestoreNeeded = TRUE;
        }
        if (!IsListEmpty(&X->PowerQueue)) KeSetEvent(&X->Work, 0, FALSE);
        else if (!X->PowerBelow && X->InD0 && !X->ReadGone) {
            X->Powered = TRUE;
            WheelGate(X);
            if (X->ResetNeeded && !X->ReadHalted && !X->ReadRetryOwed)
                X->ResetRequested = TRUE;
            if (X->ResetRequested) KeSetEvent(&X->Work, 0, FALSE);
            else if (X->ResetNeeded && !X->ReadHalted) ScheduleRead(X, FALSE);
            else {
                TickEngine(X);
                ScheduleRead(X, FALSE);
                HoldRequest(X);
                drain = TRUE;
            }
        }
    }
    KeReleaseSpinLock(&X->Lock, irql);
    if (drain) {
        Drain(X);
        ReleaseRequest(X);
    }
    return STATUS_CONTINUE_COMPLETION;
}

static NTSTATUS NTAPI DispatchPower(PDEVICE_OBJECT D, PIRP Irp)
{
    DEVX *X = DX(D);
    PDEVICE_OBJECT lower = X->Lower;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    KIRQL irql;
    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == DevicePowerState) {
        BOOLEAN d0 = sp->Parameters.Power.State.DeviceState == PowerDeviceD0;
        KeAcquireSpinLock(&X->Lock, &irql);
        if (!X->Removed) {
            /* A repeat D0 must idle the reader before the lower driver changes state. */
            if (!X->ConfigBusy && (X->Stopping ||
                (d0 && !X->InD0 && IsListEmpty(&X->PowerQueue) && !X->PowerBelow))) {
                TrackPower(X, Irp);
                KeReleaseSpinLock(&X->Lock, irql);
                return PoCallDriver(lower, Irp);
            }
            X->Powered = FALSE;
            WheelGate(X);
#ifndef RDCTOUCH_NT_CONTROL
            if (!d0) ScreenRelease(X);
#endif
            IoMarkIrpPending(Irp);
            InsertTailList(&X->PowerQueue, &Irp->Tail.Overlay.ListEntry);
            if (!X->ConfigBusy) KeSetEvent(&X->Work, 0, FALSE);
            KeReleaseSpinLock(&X->Lock, irql);
#ifndef RDCTOUCH_NT_CONTROL
            if (Hosted()) RdchWheelDeliver();
#endif
            return STATUS_PENDING;
        }
        KeReleaseSpinLock(&X->Lock, irql);
    }
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(lower, Irp);
}

static NTSTATUS NTAPI DispatchOther(PDEVICE_OBJECT D, PIRP Irp)
{
    DEVX *X = DX(D);
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(X->Lower, Irp);
}

static NTSTATUS NTAPI AddDevice(PDRIVER_OBJECT Drv, PDEVICE_OBJECT Fdo)
{
    HID_DEVICE_EXTENSION *h = (HID_DEVICE_EXTENSION *)Fdo->DeviceExtension;
    DEVX *X = (DEVX *)h->MiniDeviceExtension;
    RtlZeroMemory(X, sizeof(*X));
    X->Stopping = TRUE;
    X->Lower = h->NextDeviceObject;
    X->Pdo = h->PhysicalDeviceObject;
#ifdef RDCTOUCH_NT_CONTROL
    X->Fdo = Fdo;
#else
    KeInitializeEvent(&X->LevelReadIdle, NotificationEvent, TRUE);
#endif
    KeInitializeSpinLock(&X->Lock);
    KeInitializeEvent(&X->Idle, NotificationEvent, TRUE);
    KeInitializeEvent(&X->Submitted, NotificationEvent, TRUE);
    KeInitializeEvent(&X->ReadIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&X->AckIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&X->Work, SynchronizationEvent, FALSE);
    KeInitializeEvent(&X->WorkerReady, NotificationEvent, FALSE);
#ifndef RDCTOUCH_NT_CONTROL
    KeInitializeEvent(&X->WorkerEnded, NotificationEvent, FALSE);
#endif
    KeInitializeEvent(&X->RefusalGate, SynchronizationEvent, TRUE);
    KeInitializeEvent(&X->ReloadGate, SynchronizationEvent, TRUE);
    InitializeListHead(&X->Reads);
    InitializeListHead(&X->PowerQueue);
    KeInitializeEvent(&X->PowerClear, NotificationEvent, TRUE);
    KeInitializeTimer(&X->Timer);
    KeInitializeTimer(&X->RetryTimer);
    KeInitializeDpc(&X->Dpc, TimerDpc, X);
    KeInitializeDpc(&X->ReadDpc, ReadDpc, X);
#ifndef RDCTOUCH_NT_CONTROL
    X->ClassExt = Fdo->DeviceExtension;
#endif
    tw_config_default(&X->Cfg);
    tw_engine_init(&X->Eng, &X->Cfg, Emit, EngLog, X);
    ControlAdded(Drv, X);
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    Log(RDCH_LEVEL_NORMAL, X, "device added");
    return STATUS_SUCCESS;
}

static VOID NTAPI Unload(PDRIVER_OBJECT Drv)
{
#ifdef RDCTOUCH_NT_CONTROL
    UnregisterSessionNotifications();
#endif
    (void)Drv;
}

#ifndef RDCTOUCH_NT_CONTROL
static void SetHostedCalibrationPath(ULONG Characters)
{
    g_HostedCalPathLength = g_HostedNt ?
        HostedCalibrationPath(g_Parameters, Characters, g_HostedCalPath, sizeof(g_HostedCalPath)) : 0;
}
#endif

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT Drv, PUNICODE_STRING Path)
{
    HID_MINIDRIVER_REGISTRATION r;
    static const WCHAR suffix[] = L"\\Parameters";
    NTSTATUS st;
    ULONG i;
#ifndef RDCTOUCH_NT_CONTROL
    int host;
#endif
    if (Path->Length % sizeof(WCHAR)) return STATUS_INVALID_PARAMETER;
    if (Path->Length > sizeof(g_Parameters) - sizeof(suffix)) return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(g_CalibrationService, Path->Buffer, Path->Length);
    g_CalibrationService[Path->Length / sizeof(WCHAR)] = 0;
    g_CalibrationRoot = g_CalibrationService;
    g_CalibrationParameters = TRUE;
    RtlCopyMemory(g_Parameters, Path->Buffer, Path->Length);
    RtlCopyMemory(g_Parameters + Path->Length / sizeof(WCHAR), suffix, sizeof(suffix));
#ifndef RDCTOUCH_NT_CONTROL
    /* NT hosting uses an absolute RegistryPath. WinWDM on 95 uses the
     * 9x path form but installs its own DevLoader (record 0002, 7.1).
     */
    g_HostedNt = Path->Length && Path->Buffer[0] == L'\\';
    host = Path->Length && !g_HostedNt ? Hosted95(Path) : 0;
    g_Hosted95 = host == 1;
    g_HostUnknown = host < 0;
    g_DeviceParameters = Path->Length && !g_HostedNt && !g_Hosted95;
    /* An unknown loader is left as it was. */
    g_Windows98 = g_DeviceParameters && !g_HostUnknown ? Windows98() : 0;
    SetHostedCalibrationPath(Path->Length / sizeof(WCHAR) + RTL_NUMBER_OF(suffix) - 1);
    if (g_DeviceParameters) {
        g_CalibrationRoot = L"\\Registry\\Machine\\Software\\RDC\\WinHid";
        g_CalibrationParameters = FALSE;
    }
    /* An unknown 9x host gets no calibration store: 95 must not reach the
     * 98/Me machine store through a failed loader probe.
     */
    if (g_HostUnknown || g_Hosted95) g_CalibrationRoot = NULL;
    g_HostedDriver = Drv;
    g_NativeWheel = FALSE;
    /* The gateway of Windows 95 has few places for waiting requests. */
    RdchWheelInit(g_Hosted95 ? 1000 : 0);
#endif
    Drv->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = DispatchIoctl;
    Drv->MajorFunction[IRP_MJ_PNP] = DispatchPnp;
    Drv->MajorFunction[IRP_MJ_POWER] = DispatchPower;
    Drv->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = DispatchOther;
    Drv->DriverExtension->AddDevice = AddDevice;
    Drv->DriverUnload = Unload;
    RtlZeroMemory(&r, sizeof(r));
    r.Revision = HID_REVISION;
    r.DriverObject = Drv;
    r.RegistryPath = Path;
    r.DeviceExtensionSize = sizeof(DEVX);
    r.DevicesArePolled = FALSE;
    KeInitializeSpinLock(&g_SlotLock);
    KeInitializeSpinLock(&g_GroupLock);
    InitializeListHead(&g_SnapshotDevices);
#ifdef RDCTOUCH_NT_CONTROL
    KeInitializeSpinLock(&g_ConsoleLock);
    g_ConsoleSession = 0;
    g_ConsoleEpoch = 1;
#endif
    rdch_st_init(&g_Status, RDCH_ST_F_CAPTURE_ABI);
    KeInitializeSpinLock(&g_DiagLock);
    KeInitializeEvent(&g_DebugLevelGate, SynchronizationEvent, TRUE);
    KeInitializeEvent(&g_SnapshotStartGate, SynchronizationEvent, TRUE);
    g_LastRefusedOwner = g_LastRefusedBytes = g_CaptureEpoch = 0;
    LoadDebugLevel();
    KeInitializeEvent(&g_ControlGate, SynchronizationEvent, TRUE);
    KeInitializeEvent(&g_ReloadGate, SynchronizationEvent, TRUE);
#ifdef RDCTOUCH_NT_CONTROL
    {
        UNICODE_STRING name;
        g_Driver = Drv;
        RtlInitUnicodeString(&name, L"IoSetCompletionRoutineEx");
        g_SetCompletionEx = (SET_COMPLETION_EX)MmGetSystemRoutineAddress(&name);
    }
    g_ControlSecurityStatus = BuildControlSecurity();
#endif
    /* Keep the image mapped (record 0002, 6.3). On 2000 and later plain completions and cancel
     * routines can then always return. On 95, 98 and Me a thread of this driver, or a read that
     * passes through it, still has instructions to run after it has said that it is done, and nothing
     * there tells when it has left; with no device left the system could free the image
     * under it.
     */
#ifndef RDCTOUCH_NT_CONTROL
    if (!g_HostedNt)
#endif
    {
        st = IoCreateDevice(Drv, 0, NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN,
                            FALSE, &g_Anchor);
        if (!NT_SUCCESS(st)) return st;
        g_Anchor->Flags &= ~DO_DEVICE_INITIALIZING;
    }
    st = HidRegisterMinidriver(&r);
    if (!NT_SUCCESS(st) && g_Anchor) {
        IoDeleteDevice(g_Anchor);
        g_Anchor = NULL;
    }
    if (NT_SUCCESS(st)) {
#ifdef RDCTOUCH_NT_CONTROL
        ConsoleNotificationsArmed();
#endif
        for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
            g_ClassDispatch[i] = Drv->MajorFunction[i];
            Drv->MajorFunction[i] = DispatchControl;
        }
    }
    Log(RDCH_LEVEL_NORMAL, NULL, NT_SUCCESS(st) ? "HID minidriver registered" : "HidRegisterMinidriver failed");
    return st;
}
