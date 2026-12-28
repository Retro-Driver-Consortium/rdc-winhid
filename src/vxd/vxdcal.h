/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_VXDCAL_H
#define RDCH_VXDCAL_H

#include "vxddiag.h"
#include "calibload.h"
#include "calibfeed.h"

/* Record 0013 on 95, 98 and Me: the calibration producer of RDCHID.VXD.
 * A unit is one physical delivery owner; its index is its Status slot, so
 * its wire id is index + 1 and its generation is the Status generation. */
#define VXDCAL_UNITS 8U
/* The serial screen's Status slot follows the two pad slots and the I2C
 * slots (vxdstatus.inc). */
#define VXDCAL_SERIAL (2U + HID_STATUS_I2C_SLOTS)

struct vxdcal_ops {
    /* Release the output held for this owner. Called with interrupts off. */
    void (*release)(void *ctx);
    /* Publish a record to delivery; a mode 0 record removes a fit.
     * Returns zero when delivery rejects it. */
    int (*fit)(void *ctx, const struct rdch_cal_record *record);
    /* Null, or: a stream check starts, and input already received is not to
     * reach it. Called with interrupts off. Nonzero: vxdcal_fenced follows,
     * and the check waits for it. */
    int (*fence)(void *ctx);
};

struct vxdcal_start {
    unsigned kinds;           /* Status kind bits: screen, pen */
    const char *binding;      /* null or empty: no saved calibration */
    unsigned protocol;        /* serial: TW_SER_* from 1; zero for HID */
    rdch_u32 baud;            /* serial port rate; zero for HID */
    int required;             /* no delivery without a valid fit */
    /* A serial screen: capture-ready and stream-checkable before the
     * controller is known (controller auto, protocol zero). */
    int serial;
    /* The same port again, now with its protocol: a stream check stays. */
    int rebind;
    const struct vxdcal_ops *ops;
    void *ctx;
    /* Null, or asked under the interrupt lock after the store was read:
     * zero leaves the unit unpublished, as its owner stopped meanwhile. */
    int (*current)(void *current_ctx);
    void *current_ctx;
};

/* Task context: reads the store. */
void vxdcal_start(unsigned index, const struct vxdcal_start *start);
void vxdcal_stop(unsigned index);
/* The same, only for the unit started with this ctx. */
void vxdcal_stop_owner(unsigned index, const void *ctx);

/* Every decoded finger or pen frame of the owner, before orientation and
 * range. Nonzero: the frame is consumed by capture and must not reach
 * delivery. */
int vxdcal_frame(unsigned index, const struct tw_frame *frame);
/* Zero while a required fit is missing: decode, but deliver nothing. */
int vxdcal_delivers(unsigned index);
int vxdcal_capturing(unsigned index);
/* A lease or a write token is out. */
int vxdcal_held(unsigned index);
/* The serial decoder refused a packet: a running stream check starts over. */
void vxdcal_bad_frame(unsigned index);
/* The decoder gave up its controller: a stream check, running or passed,
 * was that controller's and ends cancelled. */
void vxdcal_protocol_lost(unsigned index);
/* A fit is stored under this binding for this protocol and rate. At appy time. */
int vxdcal_has_fit(const char *binding, unsigned protocol, u32 baud);
/* A stream check is counting frames. */
int vxdcal_checking(unsigned index);
/* The port has been asked what it held when the check started: the check
 * takes frames from here, and its two seconds count from here. */
void vxdcal_fenced(unsigned index);
/* Fill the calibration members of one Status row. */
void vxdcal_status(unsigned index, struct rdch_st_row *row);

/* DeviceIoControl 816h to 81Ch. Returns a Win32 error code; in and out may
 * be the same buffer. */
int vxdcal_is_code(u32 code);
u32 vxdcal_ioctl(u32 code, const void *in, u32 in_size, void *out,
                 u32 out_size, u32 *written);

/* The Status census keeps the generations. */
u32 hid_status_generation(unsigned index);

#endif
