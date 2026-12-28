/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tbind.h - the USB touch binding framework of record 0030: the profile lookup (section 4),
 * function selection from a configuration descriptor (section 5) and the start-program
 * interpreter (section 4.4). Plain C89, no C library, no allocation.
 */
#ifndef TBIND_H
#define TBIND_H

#include "../core/twcore.h"

/* ---- profiles (record 0030, section 4) ---- */

#define TB_TRANSPORT_HID        1   /* HID class interface with a report descriptor */
#define TB_TRANSPORT_VENDOR     2   /* vendor packets on an interrupt IN endpoint */
#define TB_TRANSPORT_VENDOR_BULK 3  /* vendor packets on one bulk IN and OUT (tb_select only) */
#define TB_TRANSPORT_WACOM      4   /* a HID class interface read as Wacom packets (profile only;
                                       tb_select takes TB_TRANSPORT_HID) */

/* tb_profile.mi and the node argument of tb_lookup */
#define TB_MI_WHOLE     (-1)        /* the whole-device node */
#define TB_MI_ANY       (-2)        /* row only: the whole-device node or any function node */
/* tb_profile.cls and the class arguments */
#define TB_CLASS_ANY    (-1)

/* Quirk bits (TB_Q_*) arrive with the first table row that needs them (section 4.2). */

struct tb_profile {
    tw_u16 vid, pid;
    tw_s16 mi;                      /* TB_MI_WHOLE, TB_MI_ANY or an interface number */
    tw_u16 bcd_lo, bcd_hi;          /* inclusive bcdDevice range */
    tw_u8  bcd_any;                 /* the row says "*" for bcd */
    tw_s16 cls;                     /* interface class, TB_CLASS_ANY for "*" */
    tw_u8  transport;               /* TB_TRANSPORT_HID or TB_TRANSPORT_VENDOR */
    const char *decoder;
    tw_u32 quirks;
    const char *start;              /* "-": the transport's default program */
    const char *group;              /* pen-touch tag, NULL for none */
    const char *source;
    tw_u8  test;                    /* a test-only row */
};

/* The most specific row of the built-in table for a node (mi TB_MI_WHOLE, or the &MI_nn
   number) whose selected interface has class cls: a numbered or whole mi before any, then a
   bcd range before "*", then a named class before "*". The default profile when no row
   matches; never NULL. The generator rejects overlapping rows, so the order only matters for
   tables that bypass it. */
const struct tb_profile *tb_lookup(tw_u16 vid, tw_u16 pid, int mi, tw_u16 bcd, int cls);
/* The same over any table (the host tests' fixtures); NULL when no row matches. */
const struct tb_profile *tb_lookup_in(const struct tb_profile *t, int n, tw_u16 vid,
                                      tw_u16 pid, int mi, tw_u16 bcd, int cls);
const struct tb_profile *tb_default_profile(void);
/* The built-in table and its row count. */
const struct tb_profile *tb_profiles(int *n);

/* ---- function selection (record 0030, section 5) ---- */

#define TB_MAXEP    4               /* endpoints kept per interface */
#define TB_MAXPACKET 1024           /* as RDCTOUCH.SYS's ValidateConfig */

enum tb_sel_result {
    TB_SEL_OK = 0,
    TB_SEL_BAD_ARG,                 /* a null pointer, an unknown transport, a bad class */
    TB_SEL_CFG_LENGTH,              /* shorter than a configuration descriptor, or wTotalLength
                                       is not the length read */
    TB_SEL_CFG_HEADER,              /* bLength, bDescriptorType, bConfigurationValue or
                                       bNumInterfaces of the configuration descriptor */
    TB_SEL_DESC_LENGTH,             /* a descriptor with bLength below 2 or past the end */
    TB_SEL_DESC_NESTED,             /* a device or configuration descriptor inside */
    TB_SEL_IFACE_DESC,              /* an interface descriptor of the wrong length, or a repeated
                                       interface and alternate pair */
    TB_SEL_IFACE_COUNT,             /* the interfaces present disagree with bNumInterfaces */
    TB_SEL_MULTI_INTERFACE,         /* a whole device with more than one interface */
    TB_SEL_NO_INTERFACE,            /* interface nn absent at alternate 0 */
    TB_SEL_ALTERNATES,              /* a whole device with alternate settings (release 1 rule) */
    TB_SEL_IAD_DESC,                /* an IAD that is not 8 bytes */
    TB_SEL_ENDPOINT_DESC,           /* an endpoint outside an interface, of the wrong length,
                                       a bad or repeated address, a zero or oversized packet,
                                       or an interrupt endpoint with interval 0 */
    TB_SEL_ENDPOINT_COUNT,          /* endpoints disagree with bNumEndpoints */
    TB_SEL_CLASS,                   /* the interface class is not the transport's or the
                                       profile's */
    TB_SEL_HID_DESC,                /* hid: no HID descriptor, two, a bad length, or not
                                       exactly one report descriptor entry of nonzero length */
    TB_SEL_NO_IN,                   /* no interrupt IN (bulk: no bulk IN) */
    TB_SEL_NO_OUT,                  /* bulk: no bulk OUT */
    TB_SEL_EXTRA_ENDPOINT,          /* a second IN or OUT of a kind, or a kind the transport
                                       does not use */
    TB_SEL_N
};

struct tb_endpoint {
    tw_u8  address;                 /* 0: none */
    tw_u8  attributes;
    tw_u16 max_packet;
    tw_u8  interval;
};

struct tb_iface {
    tw_u8  number;
    tw_u8  alternates;              /* alternate settings present; served at 0 */
    tw_u8  cls, subclass, protocol;
    tw_u8  nep;                     /* endpoints of alternate 0 */
    tw_u16 hid_version;             /* bcdHID, 0 without a HID descriptor */
    tw_u16 report_length;           /* report descriptor length, 0 without one */
    struct tb_endpoint ep[TB_MAXEP];/* the first TB_MAXEP endpoints of alternate 0 */
};

struct tb_selection {
    tw_u8  config_value;
    tw_u8  num_interfaces;          /* bNumInterfaces as read */
    tw_u8  present;                 /* distinct interface numbers in the descriptor */
    tw_u8  whole;                   /* a whole device: the caller owns the configuration */
    tw_u8  in_iad;                  /* interface nn lies in an IAD's group; served alone */
    struct tb_iface ifc;            /* the served interface */
    struct tb_endpoint in;          /* its served IN endpoint */
    struct tb_endpoint out;         /* its OUT endpoint, address 0 for none */
};

/* Select the interface a node serves from its configuration descriptor (len bytes as read).
   mi TB_MI_WHOLE is a whole device; mi 0 to 255 is the &MI_nn function, served alone from a
   full or a parent-cut-down descriptor. transport is TB_TRANSPORT_*. cls is the profile's
   interface class for the vendor transports (TB_CLASS_ANY: any class but HID's 03h); the
   hid transport always needs class 03h and ignores it. */
int tb_select(const tw_u8 *cfg, tw_u32 len, int mi, int transport, int cls,
              struct tb_selection *out);
/* The class of the interface a node would serve (interface nn, or a whole device's one
   interface) at alternate 0, for tb_lookup; -1 when the descriptor is malformed or the
   interface is absent. */
int tb_iface_class(const tw_u8 *cfg, tw_u32 len, int mi);
const char *tb_sel_reason(int result);

/* ---- start programs (record 0030, section 4.4) ---- */

enum tb_step_kind {
    TB_STEP_CLASS_SET_FEATURE,      /* SET_REPORT, feature (HID 1.11, section 7.2.2) */
    TB_STEP_CLASS_GET_FEATURE,      /* GET_REPORT, feature (HID 1.11, section 7.2.1) */
    TB_STEP_VENDOR_OUT,
    TB_STEP_VENDOR_IN,
    TB_STEP_CLASS_OUT,
    TB_STEP_CLASS_IN,
    TB_STEP_STANDARD_OUT,           /* a standard request (USB 2.0 section 9.4), e.g. the
                                       e2i CLEAR_FEATURE of an endpoint */
    TB_STEP_STANDARD_IN,
    TB_STEP_WAIT,                   /* delay_ms */
    TB_STEP_CHECK,                  /* the last IN reply against data / mask */
    TB_STEP_BULK_OUT,               /* the function's bulk OUT pipe */
    TB_STEP_BULK_IN,                /* the function's bulk IN pipe */
    TB_STEP_N
};

/* tb_step.flags */
#define TB_SF_REQUIRED      0x01    /* a failure refuses the start; otherwise logged, go on */
#define TB_SF_RETRY_STALL   0x02    /* retried only after a stall; another error ends it */
#define TB_SF_EXACT         0x04    /* IN: fewer bytes than length is a failure */
#define TB_SF_ALT           0x08    /* CHECK: one of a list; the list is this step and the
                                       CHECK steps after it up to the first without TB_SF_ALT,
                                       and passes when any of them matches */
#define TB_SF_SELFLEN       0x10    /* IN: the reply counts only when its byte len_offset is
                                       present and equals the number of bytes read (NEXIO) */
#define TB_SF_STALL_OK      0x20    /* a transfer whose last try stalled counts as done (the
                                       3M asynchronous report request of mtouch_init); any
                                       other final error still fails */

/* tb_step.replay: when a step runs again after a resume, a pipe reset or a recovery */
#define TB_REPLAY_START     0       /* only at start */
#define TB_REPLAY_ALWAYS    1       /* every recovery, on every node */
#define TB_REPLAY_WHOLE     2       /* recoveries of a whole-device node only */

/* tb_run modes */
#define TB_MODE_START               0   /* start of a whole-device node: every step */
#define TB_MODE_RECOVERY_WHOLE      1   /* always and whole steps */
#define TB_MODE_RECOVERY_FUNCTION   2   /* always steps; whole steps are skipped and logged */
#define TB_MODE_START_FUNCTION      3   /* start of a function node: start and always steps;
                                           whole steps are skipped and logged */
/* On a function node (the two function modes) a program with a required whole step is
   refused as a bad step before anything is sent: such a profile is not admitted there. */

/*
 * One step. Control steps: bmRequestType must agree with the kind in direction and type
 * (USB 2.0 section 9.3.1) and name the device, the interface or an endpoint as recipient;
 * HID feature steps name the interface, and a step to the device must be marked
 * TB_REPLAY_WHOLE unless it is a standard GET_DESCRIPTOR read (record 0030, section 5.1).
 * An IN has at most one CHECK list. length is wLength, or the bulk transfer size.
 * data holds ndata bytes: for an OUT the bytes sent (ndata == length), for an IN the bytes
 * the buffer holds before the read (a short reply leaves the rest of them, as the Linux init
 * functions fill their buffers first), for a CHECK the expected bytes, compared under mask
 * (NULL: all bits) at check_offset of the buffer as the last IN left it.
 *
 * A transfer that fails is sent again up to retries times, delay_ms apart (with
 * TB_SF_RETRY_STALL only after a stall). A CHECK that does not match re-runs the IN step it
 * checks, with the OUT step just before that IN when there is one, up to retries times,
 * delay_ms apart. keep, when not 0, hands a good IN reply to io->capture before the buffer
 * is reused: after the CHECK that reads it passes, or at once when no CHECK reads it; a
 * reply a CHECK rejects is never handed over. timeout_ms goes to the host, 0 for its default.
 */
struct tb_step {
    tw_u8  kind;                    /* TB_STEP_* */
    tw_u8  bmRequestType;
    tw_u8  bRequest;
    tw_u8  flags;                   /* TB_SF_* */
    tw_u16 wValue, wIndex;
    tw_u16 length;
    tw_u16 ndata;
    const tw_u8 *data;
    const tw_u8 *mask;
    tw_u16 check_offset;            /* CHECK */
    tw_u8  len_offset;              /* TB_SF_SELFLEN */
    tw_u8  retries;
    tw_u16 delay_ms;                /* WAIT: the time; others: between tries */
    tw_u16 timeout_ms;
    tw_u8  replay;                  /* TB_REPLAY_* */
    tw_u8  keep;                    /* capture tag, 0 none */
};

/* io statuses */
#define TB_IO_OK        0
#define TB_IO_STALL     1
#define TB_IO_ERROR     2
#define TB_IO_TIMEOUT   3
#define TB_IO_GONE      4           /* the device is gone or the start was abandoned */
#define TB_IO_MISMATCH  5           /* tb_run: a CHECK did not match */
#define TB_IO_SHORT     6           /* tb_run: a short OUT, a short TB_SF_EXACT IN, or a
                                       TB_SF_SELFLEN reply of the wrong length */
#define TB_IO_SKIPPED   7           /* tb_run: a whole step left out of a function recovery */

/* The host's transfers. done receives the bytes moved. A host may leave bulk NULL when no
   program it runs has a bulk step, and log and capture NULL. */
struct tb_io {
    int  (*control)(void *ctx, tw_u8 bmRequestType, tw_u8 bRequest, tw_u16 wValue,
                    tw_u16 wIndex, tw_u8 *data, tw_u16 length, tw_u16 timeout_ms,
                    tw_u32 *done);
    int  (*bulk)(void *ctx, int in, tw_u8 *data, tw_u32 length, tw_u16 timeout_ms,
                 tw_u32 *done);
    void (*wait)(void *ctx, tw_u32 ms);
    int  (*gone)(void *ctx);        /* nonzero: stop now */
    void (*log)(void *ctx, int step, int status);   /* an optional step failed or skipped */
    void (*capture)(void *ctx, int step, tw_u8 keep, const tw_u8 *reply, tw_u32 len);
};

#define TB_RUN_OK       0
#define TB_RUN_FAILED   1           /* a required transfer failed: step, io_status */
#define TB_RUN_MISMATCH 2           /* a required CHECK did not match */
#define TB_RUN_GONE     3
#define TB_RUN_BAD_STEP 4           /* a step that cannot run as written */

struct tb_run_result {
    tw_u8 *buf;                     /* set by the caller: the transfer buffer */
    tw_u32 bufsize;                 /* set by the caller */
    int    status;                  /* TB_RUN_* */
    int    step;                    /* the step that stopped the program, -1 */
    int    io_status;               /* its last TB_IO_* status */
    tw_u32 reply_len;               /* bytes of the last IN reply in buf */
    int    reply_step;              /* the step whose reply is in buf, -1 */
    int    optional_failures;
    int    skipped_whole;           /* whole steps left out on a function node */
    tw_u32 failed_mask;             /* bit i: optional step i (below 32) failed */
};

int tb_run(const struct tb_step *steps, int n, int mode, const struct tb_io *io, void *ctx,
           struct tb_run_result *r);

/* tb_hid_program's keep tag for the Contact Count Maximum reply */
#define TB_KEEP_CCM     1

/*
 * The default HID program, release 1's start step for step (record 0030, section 4.4):
 * the Device Mode or Input Mode feature when mode_len is not 0 (one retry, 75 ms later),
 * the selective reporting feature when sel_len is not 0, SET_IDLE(0) (HID 1.11, section
 * 7.2.4), all optional and replayed always; then, when ccm_len is not 0, the Contact Count
 * Maximum GET_REPORT (exact length, kept under TB_KEEP_CCM, and when ccm_check_id its first
 * byte checked to be ccm_id), optional and run only at start. The bytes are the caller's
 * (tw_hid_mode_report, tw_hid_select_report) and must outlive the steps. Returns the steps
 * written, -1 when max is too small.
 */
int tb_hid_program(struct tb_step *steps, int max, tw_u8 iface,
                   const tw_u8 *mode, tw_u16 mode_len, tw_u8 mode_id,
                   const tw_u8 *sel, tw_u16 sel_len, tw_u8 sel_id,
                   tw_u16 ccm_len, tw_u8 ccm_id, int ccm_check_id);

#endif
