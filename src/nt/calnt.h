/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALNT_H
#define RDCH_CALNT_H

/* The calibration producer of the NT images that own a touch screen
 * (record 0013): store load, Identity, capture, Save, Reset and Apply over
 * src/core/calib, with records under the service's Parameters\Calibration.
 * Include ntdrv.h or the image's kernel headers first. */
#include "calibload.h"
#include "calibfeed.h"
#include "inifmt.h"

typedef struct _NT_CAL NT_CAL;

/* Every callback runs at passive level with the image's delivery lock held.
 * Kind is RDCH_ST_KIND_*; 0 means all collections. */
typedef struct {
    /* Release the collection's held buttons and keys. */
    void (*Release)(void *Context, unsigned Kind);
    /* Put a mode 0 or 2 record in force in the delivery engine; NULL removes
     * the fit. FALSE rejects the record and keeps the one in force. */
    BOOLEAN (*Fit)(void *Context, const struct rdch_cal_record *Record);
    /* Serial routes; NULL on HID routes. Save flag Verify (section 5.4). */
    enum rdch_cap_result (*Verify)(void *Context, const void *Owner, rdch_u32 Token,
                                   const struct rdch_cal_record *Record);
    /* A stream check is running. */
    BOOLEAN (*Busy)(void *Context);
    /* RDCHCTL_CAL_STREAM for this slot. Buffer is the request and the reply. */
    NTSTATUS (*Stream)(void *Context, NT_CAL *Cal, const void *Owner, UCHAR *Buffer,
                       ULONG In, ULONG Out, ULONG *Used);
    /* A handle of the control device is closing; called for every slot. */
    void (*Cleanup)(void *Context, const void *Owner);
    /* Zero: no capture now, for instance on a port that is not open. */
    BOOLEAN (*Ready)(void *Context);
} NT_CAL_OPS;

struct _NT_CAL {
    LIST_ENTRY Link;
    const NT_CAL_OPS *Ops;
    void *Context;
    struct rdch_cap Cap;
    struct rdch_cap_feed Feed;
    ULONG Epoch;            /* console epoch of the lease */
    ULONG Protocol, Baud;   /* serial credentials; zero on HID */
    BOOLEAN Required, Linked;
    char Id[RDCH_INI_ID_MAX + 1];
};

typedef struct _NT_CAL_START {
    ULONG Id, Generation;   /* of the Status rows */
    ULONG Kinds;            /* bits indexed by RDCH_ST_KIND_SCREEN and _PEN */
    const char *Binding;    /* rdch_bind_*; NULL when unidentified */
    ULONG Protocol, Baud;   /* TW_SER protocol and verified baud, or zero */
    BOOLEAN Required;       /* no delivery without a valid fit */
} NT_CAL_START;

/* Once, before any slot: the image's delivery lock. */
void NtCalInit(void (*Lock)(void), void (*Unlock)(void));
/* Delivery lock held. Start reads the store and puts its record in force. A
 * slot is stopped before it is started again. The struct is zeroed by the
 * caller before its first use and stays in place until stopped. */
void NtCalStart(NT_CAL *Cal, const NT_CAL_OPS *Ops, void *Context, const NT_CAL_START *Start);
void NtCalStop(NT_CAL *Cal);
/* Delivery lock held, for every finger or pen frame before mapping. TRUE:
 * do not deliver it (capture, a held touch, or a required fit is missing). */
BOOLEAN NtCalFrame(NT_CAL *Cal, const struct tw_frame *Frame, BOOLEAN Broken);
struct rdch_st_row;
/* Delivery lock held: sets the calibration fields of a screen or pen row. */
/* Directly after NtCalStart, for a route that delivered before it: the
 * collections (bits by RDCH_ST_KIND_*) with a touch or pen on the screen. */
void NtCalHeld(NT_CAL *Cal, unsigned Down);
void NtCalRow(NT_CAL *Cal, struct rdch_st_row *Row);
/* Delivery lock held, from the image's worker: ends expired leases. */
void NtCalTick(void);
/* The control device. These take the delivery lock. The caller has checked
 * that the handle was opened for write. */
NTSTATUS NtCalIoctl(PIRP Irp, PIO_STACK_LOCATION Stack);
void NtCalCleanup(PFILE_OBJECT File);
/* Record 0048, around a Reload. FALSE: a calibration has a lease. After TRUE none
 * begins until the call with FALSE. */
BOOLEAN NtCalReload(BOOLEAN Begins);

#endif
