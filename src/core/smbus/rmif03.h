/* SPDX-License-Identifier: GPL-2.0-only */
/* RMI4 F03 (PS/2 pass-through) follows Linux v6.12 drivers/input/rmi4/rmi_f03.c
 * (record 0027, section 10): the query of rmi_f03_initialize, the pending
 * output buffers consumed by rmi_f03_pt_open, the transmit register of
 * rmi_f03_pt_write and the output buffer flags of rmi_f03_attention.
 * The transport turns F03 into a synchronous PS2PAD_IO so that the PS/2
 * device modules (tpoint.c) run over it unchanged, and it keeps the one
 * owner of the F03 byte stream of section 10: the transport during a
 * transaction, the stick decoder while streaming. No platform code here:
 * the RMI register access and the wait come from the host through
 * RMIF03_BUS.
 */
#ifndef RDC_RMIF03_H
#define RDC_RMIF03_H

#include "wh_transport.h"
#include "tpoint.h"

#define RMIF03_OB_SIZE          2       /* status, data */
#define RMIF03_OB_OFFSET        2       /* output buffers after the transmit register */
#define RMIF03_RX_DATA          0x01
#define RMIF03_OB_ERROR         0xC0    /* timeout (bit 6), parity (bit 7) */
#define RMIF03_QUEUE_MAX        15      /* RMI_F03_QUEUE_LENGTH */
#define RMIF03_REPLY_MAX        16
/* RmiF03Attention's most: one read, the motion behind Enable's ACK, a held AA */
#define RMIF03_STREAM_MAX       (RMIF03_QUEUE_MAX + RMIF03_REPLY_MAX + 1)
#define RMIF03_POLL_MS          2
/* libps2 waits 200 ms for the acknowledgement of a byte */
#define RMIF03_ACK_MS           200
#define RMIF03_SEND_TRIES       3
#define RMIF03_DRAIN_READS      8
/* Quiet time of a quiesce: more than two report intervals at 40 Hz */
#define RMIF03_QUIET_MS         50
/* A drain gives up its round when no quiet window ended in this time, the
 * transfers included */
#define RMIF03_DRAIN_MS         500
#define RMIF03_QUIESCE_ROUNDS   3
/* A stick's self test after a reset */
#define RMIF03_BAT_MS           1000
/* Waits with the clock unmoved before it is taken to stand: far beyond the
 * coarsest tick (55 ms) in waits of RMIF03_POLL_MS */
#define RMIF03_STILL_WAITS      200

/* How far the set-up came, for the log */
#define RMIF03_STEP_TAKE        1
#define RMIF03_STEP_QUIESCE     2
#define RMIF03_STEP_IDENTIFY    3
#define RMIF03_STEP_SETUP       4
#define RMIF03_STEP_GIVE_BACK   5
#define RMIF03_STEP_REOPEN      6
#define RMIF03_FIRST            4       /* the first bytes seen, kept for the log */

/* Who owns the stream. */
#define RMIF03_CLOSED           0
#define RMIF03_OWNED            1       /* the transport: no F03 reads by the poller */
#define RMIF03_STREAMING        2       /* the stick decoder, after Enable's ACK */
#define RMIF03_OFF              3       /* failed: the stick is off, the pad unaffected */

/* RmiF03Configure results */
#define RMIF03_TRACKPOINT       2       /* identified and set up */
#define RMIF03_PLAIN            1       /* streaming, no register settings */
#define RMIF03_FAILED           0       /* the stick is off */

/* Reasons, for the evidence */
#define RMIF03_REASON_NONE      0
#define RMIF03_REASON_NO_ACK    1       /* a lost acknowledgement or a reply timeout */
#define RMIF03_REASON_OVERFLOW  2
#define RMIF03_REASON_BUS       3
#define RMIF03_REASON_REFUSED   4       /* FC, or FE after every retry */
#define RMIF03_REASON_NO_ID     5       /* no TrackPoint read-ID answer */
#define RMIF03_REASON_ENABLE    6       /* Enable unacknowledged even after the reopen */
#define RMIF03_REASON_BUSY      7       /* still reporting after every quiesce round */
#define RMIF03_REASON_FLAGGED   8       /* a damaged buffer during a command */
#define RMIF03_REASON_QUIET     9       /* a command of this boot was interrupted earlier */
#define RMIF03_REASON_NO_MARK   10      /* the host cannot keep the mark: no register access */

typedef struct _RMIF03_BUS {
    void *Ctx;
    /* RMI register access: zero on success, negative on a bus error, and on
     * a read that brought fewer bytes than Length: missing output buffers are
     * not empty ones. */
    int (*Read)(void *Ctx, wh_u16 Address, wh_u8 *Buffer, wh_u8 Length);
    int (*Write)(void *Ctx, wh_u16 Address, wh_u8 Byte);
    /* Waits about Ms. */
    void (*Wait)(void *Ctx, wh_u32 Ms);
    /* The host's millisecond clock, which may be coarse and may wrap. Every
     * budget is measured with it, so that the time of the transfers counts. */
    wh_u32 (*Now)(void *Ctx);
    /* Both may be NULL. Listen puts F03's interrupt enable in F01 on or off
     * and returns zero on success: rmi_f03_pt_open sets it before any byte
     * goes to the stick. Attend reads F01's interrupt status, as each read of
     * the output buffers follows one in Linux, and gives it in *Bits; nonzero
     * when it could not be read. */
    int (*Listen)(void *Ctx, int On);
    int (*Attend)(void *Ctx, wh_u32 *Bits);
} RMIF03_BUS;

typedef struct _RMIF03 {
    RMIF03_BUS Bus;
    PS2PAD_IO Io;
    wh_u16 Query, Data;
    wh_u8 Devices, QueueLength, ObLength;
    wh_u8 State, Reason;
    /* Bytes that followed an acknowledgement, for the next Read. */
    wh_u8 Reply[RMIF03_REPLY_MAX];
    wh_u8 ReplyHead, ReplyCount;
    /* Stream watch while streaming: packet position and a reset reply. */
    wh_u8 Pos, BatSeen, ReplayPending;
    wh_u8 Valid;                /* buffers that held anything in the last read */
    wh_u8 Command;              /* position inside a multi-byte TrackPoint command */
    wh_u8 Quiet;                /* interrupted inside one: no byte to the stick this boot */
    wh_u32 WireErrors, Overflows, Timeouts, Resends, Refusals, BusErrors;
    wh_u32 Stray, Reopens, Replays, Busy;
    /* For the log: bytes written, buffers that held anything, the first bytes
     * among them, the interrupt status bits seen and the last step. */
    wh_u32 Sent, Seen, Status;
    wh_u8 First[RMIF03_FIRST], Step;
    wh_u8 Still;                /* waits the clock has not moved in */
    wh_u32 Stopped;             /* time counted by hand on such a clock */
} RMIF03;

/* Query 1 and 2 as rmi_f03_initialize reads them. Zero on success. Quiet is
 * the host's mark from RmiF03Quiet, which it keeps for the boot across every
 * restart of the driver or the pad: while it is set F03 does not open and no
 * bus access is made. */
int RmiF03Init(RMIF03 *F, const RMIF03_BUS *Bus, wh_u16 Query, wh_u16 Data, wh_u8 Quiet);
/* Step 1, take: the caller has stopped issuing F03 reads; InFlight holds the
 * output buffers of a read that was already under way (NULL when none).
 * Those bytes, and what the buffers still hold, are counted and dropped,
 * never handed to the stick. Zero when the transport owns the stream; a
 * quiet F03 is never taken. */
int RmiF03Take(RMIF03 *F, const wh_u8 *InFlight, wh_u32 Length);
/* The synchronous transport; NULL unless the transport owns the stream. */
const PS2PAD_IO *RmiF03Io(RMIF03 *F);
/* Steps 2 to 4 and 6 after RmiF03Take: quiesce (up to three rounds of
 * Disable, silence, Disable answered by FA alone and silence), TpDetect and
 * TpStart, then Enable with its acknowledgement. Info->Applied counts the
 * confirmed writes and Info->Uncertain names the write whose last
 * acknowledgement was lost; earlier writes stay in the device.
 * A failure at a command boundary quiesces again and gives the stream back
 * as plain motion; when that fails F03 is reopened once (Set Defaults, the
 * quiesce, Enable), and when that fails too the stick is off. A failure
 * inside a multi-byte command sends nothing more and leaves the stick off
 * with RmiF03Quiet set. Info->Variant stays 0 when no TrackPoint answered.
 * Settings NULL: the host cannot keep the mark of RmiF03Quiet, so no
 * multi-byte command is sent; an identified stick gives plain motion. */
int RmiF03Configure(RMIF03 *F, TP_INFO *Info, const TP_SETTINGS *Settings);
/* A multi-byte command was interrupted, so that no byte may be sent to the
 * stick for the rest of the boot. The host records it where a restart of the
 * driver finds it and hands it to RmiF03Init. */
int RmiF03Quiet(const RMIF03 *F);
/* Whether the poller may read F03 and feed the stick decoder. */
int RmiF03Streaming(const RMIF03 *F);
/* The attention path while streaming: the device's bytes from the output
 * buffers. Flagged buffers are counted and dropped. A reset reply (AA 00 at
 * a packet start) stops the feed and asks for a replay from the worker
 * (step 5). When the transport owns the stream, bytes are counted and
 * dropped, and so is a read shorter than the output buffers, after which the
 * caller clears its partial packet. Motion that arrived with Enable's
 * acknowledgement comes first;
 * Obs NULL returns that alone. Returns the number of bytes stored in Out,
 * at most RMIF03_STREAM_MAX. */
int RmiF03Attention(RMIF03 *F, const wh_u8 *Obs, wh_u32 Length, wh_u8 *Out, int Max);
int RmiF03ReplayPending(const RMIF03 *F);

#endif
