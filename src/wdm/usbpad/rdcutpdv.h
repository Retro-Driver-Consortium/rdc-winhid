/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcutpdv.h - rdcutpad.sys, the USB touch pad HID minidriver (design record 0034): the
 * device and its files. The HID minidriver interface declarations are those of the game pad
 * driver (../pad/rdcupdmd.h).
 */
#ifndef RDCUTPDV_H
#define RDCUTPDV_H

#include <wdm.h>
#include <usbdi.h>
#include <usbioctl.h>
#include <hidclass.h>
#include "rdcuphid.h"
#include "upad.h"
#include "ufam.h"

#define UT_TAG          'ptuR'
#define UT_ERROR_LIMIT  8       /* consecutive IN errors before the retries become slow */
#define UT_ANSWER_MS    5000    /* how long a request of the start waits for the pad's answer */
#define UT_LATER_MS     1000    /* after an error, or at a stop: the pad may be gone */
#define UT_LOOK_MS      50      /* a recovery's request looks this often for a stop */
#define UT_MODE_TRIES   10      /* a second apart, for a pad that did not take its mode */
#define UT_TICK_MS      20
#define UT_DESC_MAX     256     /* the presented report descriptor */
#define UT_FAMILY_STEPS 16      /* more than any family's mode switch takes */
#define UT_BACK_TRIES   3       /* of a family's way back to mouse mode, */
#define UT_BACK_MS      100     /* this far apart */

#ifndef USBD_STATUS_DEVICE_GONE /* not in the 2000 DDK */
#define USBD_STATUS_DEVICE_GONE ((USBD_STATUS)0xC0007000L)
#endif

struct UT_DEV;

/* The interrupt IN, one at a time: a pad may spread its fingers over several reports, and
   the engine needs those in their order. */
typedef struct UT_XFER {
    PIRP Irp;
    struct _URB_BULK_OR_INTERRUPT_TRANSFER Urb;
    PUCHAR Buf;
    BOOLEAN Busy;               /* owned by the USB stack, or on its way there */
    BOOLEAN Submitting;         /* IoCallDriver has not returned */
    BOOLEAN Again;              /* it ended meanwhile, and the next one is due */
} UT_XFER;

typedef struct UT_DEV {
    PDEVICE_OBJECT Fdo, Lower, Pdo;
    KSPIN_LOCK Lock;            /* also guards Pad */
    KEVENT IoIdle;              /* signalled when Outstanding is 0 */
    KEVENT HeldIdle;            /* signalled when Held is 0 */
    LONG Outstanding;           /* these two under Lock */
    LONG Held;                  /* requests from above between their arrival and their
                                   completion: reads, power IRPs, a deactivation */
    BOOLEAN Started, Stopping, Releasing, PoweredDown, Inactive, Present;
    BOOLEAN Asleep;             /* the last device power change that succeeded left D0 */
    BOOLEAN WheelOn;            /* the wheel queue counts it as started */
    BOOLEAN WheelAwake;         /* and as awake */
    ULONG Polls;                /* a removal's waits for the class driver's child, so far */
    BOOLEAN Quit;               /* the worker takes no more power IRPs */
    PIRP PowerIrp;              /* a power-down the worker is to take */
    PIRP LateIrp;               /* one that came during the stop, to be sent on after it */

    USB_DEVICE_DESCRIPTOR DevDesc;
    USBD_CONFIGURATION_HANDLE ConfigHandle;
    UCHAR Interface, InAddr, SubClass, Protocol;
    USBD_PIPE_HANDLE InPipe;
    ULONG ReadLen;
    ULONG Errors;               /* consecutive IN errors */
    UT_XFER In;

    UPAD *Pad;
    BOOLEAN Gestures;           /* the setting it was started with */
    const struct ufam *Family;  /* NULL: by the report descriptor */
    void *FamState;

    KTIMER Timer;
    KDPC Dpc;
    BOOLEAN TimerArmed;
    PVOID Thread;               /* the worker, referenced */
    KEVENT Work;                /* one of the wishes below, a power-down or the stop */
    KEVENT StartDone, WorkerEnded;
    NTSTATUS StartStatus;
    BOOLEAN WorkWanted;         /* put the mode back and arm the read */
    BOOLEAN ResetWanted;        /* reset the pipe first */
    BOOLEAN Resume;             /* the device is in D0 again: open the gate */
    BOOLEAN Retry;              /* the pad keeps failing: try again in a second */
    BOOLEAN Gone;               /* the pad was reported gone: nothing is asked of it any more */
    BOOLEAN Recovering;         /* the worker's own: its requests make way for a stop */
    BOOLEAN Silent;             /* the worker's own: the pad did not answer one of them */
    BOOLEAN Patient;            /* the worker's own: the pad is there, and may take its time */
    BOOLEAN Unheard;            /* silent twice, and no report since: only read (Lock) */
    ULONG Reports;              /* that came, for the worker to see one that comes meanwhile (Lock) */
    ULONG ModeTries;            /* the worker's own: tries left to set the mode */

    UCHAR ReportDesc[UT_DESC_MAX];
    USHORT ReportDescLen;
    LIST_ENTRY Reads;           /* pending IOCTL_HID_READ_REPORT, each in Held */
    BOOLEAN Delivering;         /* one thread at a time completes them with data */
} UT_DEV;

#define UT_DEV_OF(fdo) \
    ((UT_DEV *)((PHID_DEVICE_EXTENSION)(fdo)->DeviceExtension)->MiniDeviceExtension)

/* rdcutpos.c */
void UtSettingsInit(PUNICODE_STRING path);
void UtLoadSettings(PDEVICE_OBJECT pdo);
struct rdch_reload;
BOOLEAN UtReadAgain(PDEVICE_OBJECT pdo, struct rdch_reload *r, BOOLEAN *pinch);
BOOLEAN UtOnNt(void);
BOOLEAN UtHosted(void);
BOOLEAN UtHostedNt(void);

/* rdcutpub.c */
NTSTATUS UtUsbStart(UT_DEV *dev);
VOID UtUsbStop(UT_DEV *dev, BOOLEAN present);
VOID UtUsbFree(UT_DEV *dev);
VOID UtUsbResume(UT_DEV *dev);
BOOLEAN UtUsbPowerDown(UT_DEV *dev, PIRP irp);
VOID UtHoldLocked(UT_DEV *dev);
VOID UtArmTimerLocked(UT_DEV *dev);
BOOLEAN UtHold(UT_DEV *dev);
VOID UtDrop(UT_DEV *dev);
VOID UtUsbActivate(UT_DEV *dev, BOOLEAN active);

/* rdcutpmd.c */
VOID UtDeliver(UT_DEV *dev);
VOID UtFailReads(UT_DEV *dev, NTSTATUS status);

/* rdcutplv.c */
VOID UtLiveInit(PDRIVER_OBJECT driver);
VOID UtLiveAdded(UT_DEV *dev);
VOID UtLiveRemoved(UT_DEV *dev);
VOID UtLiveReport(VOID);
VOID UtWheelMode(VOID);         /* rdcutpch.c: the setting changed */

/* rdcutpch.c */
VOID UtWheelInit(PDRIVER_OBJECT driver);
BOOLEAN UtWheelDevice(PDEVICE_OBJECT device);
NTSTATUS UtKeepImage(VOID);
NTSTATUS UtWheelRefuse(PIRP irp);
VOID UtWheelPad(UT_DEV *dev, BOOLEAN started);
VOID UtWheelGateLocked(UT_DEV *dev);
VOID UtWheelTake(UT_DEV *dev, PUCHAR report);
VOID UtWheelDeliver(VOID);

#endif
