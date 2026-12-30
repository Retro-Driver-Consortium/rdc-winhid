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
/* RmiF03Attention's most: one read, the motion behind Enable's ACK, a held AA, what
 * waited for an answer */
#define RMIF03_STREAM_MAX       (RMIF03_QUEUE_MAX + RMIF03_REPLY_MAX + 1 + 6)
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

/* The question to a silent stick: this long after the last byte of it and the last
 * transfer that failed, and doubled up to so often while no answer comes */
#define RMIF03_ASK_MS           1000
/* The first one, where a button was down at the loss: longer than any pause of a stick
 * that moves */
#define RMIF03_ASK_HELD_MS      100
#define RMIF03_ASK_DOUBLINGS    4
#define RMIF03_ASK_TRIES        8
#define RMIF03_ASK_BYTE         0xE9
#define RMIF03_HELD_MS          500
/* A button that was down when bytes were lost waits so long for the stick's word: two
 * questions */
#define RMIF03_KEEP_MS          4000
/* A half packet this old has lost its rest: a packet comes within milliseconds. A self
 * test takes longer. More than RMIF03_STALL_MS, so that a poll has come between. */
#define RMIF03_HALF_MS          300
/* Longer than any poll of a healthy PC cuts a packet */
#define RMIF03_LATE_MS          50
/* A poll this long after the one before it may have found buffers that ran over. */
#define RMIF03_STALL_MS         250
/* Set-ups made because the stick said that it does not report, with no word or
 * packet of it since */
#define RMIF03_REPAIRS          3

/* What is known of the stick's own word, which a set-up does not change. */
typedef struct _RMIF03_WORD {
    wh_u8 Off;                  /* it is never asked: by the setting, or its word is wrong */
    wh_u8 Proven;               /* it has said once that it reports */
    wh_u8 Repairs;              /* RMIF03_REPAIRS */
} RMIF03_WORD;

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
    /* Bytes of the stream may be gone, a reset reply among them (record 0027, section
       10.1). Doubt ends with the stick's answer or its next two whole packets. */
    wh_u8 Doubt, Whole;         /* Whole: bytes of packets begun since, without a break */
    wh_u8 Bat;                  /* the last byte was AA, wherever it stood */
    wh_u8 Stall;                /* 1: the buffers may have run over; 2: they came full */
    wh_u8 Asked, Answer;        /* a question is out; the answer's bytes so far */
    wh_u8 Held[6], HeldN;       /* then, or behind a loss: what is not told apart yet */
    wh_u8 Said, Told, Missed;   /* its status byte; answers read; questions without one */
    wh_u8 ToldAt;               /* how many bytes handed out stand before the last answer */
    wh_u8 Tail, Slid;           /* bytes lost: where packets start is not known; the first
                                   bytes behind the loss are held no more */
    wh_u8 Late;                 /* the packet's rest came RMIF03_LATE_MS behind its start */
    wh_u8 Forget;               /* the caller's half packet has lost its rest */
    wh_u8 Drop;                 /* the packet under way went past the range */
    wh_u8 Full;                 /* the last read that brought anything filled the buffers */
    wh_u8 Ran;                  /* the last read ended with a loss */
    wh_u8 Ever;                 /* a question went out in this stream */
    wh_u8 Holds;                /* the caller holds a button in doubt ... */
    wh_u32 HoldAt;              /* ... since then */
    wh_u32 ByteAt;              /* the last read that brought anything */
    RMIF03_WORD Word;
    wh_u32 Heard;               /* the last byte or failed transfer */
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
/* Whether a set-up that left the stick off (plain motion is not off) did so at a command
 * boundary with a transfer lost on the way or a stick that had answered something: another
 * one may do, some time later. */
int RmiF03Again(const RMIF03 *F);
#define RMIF03_AGAIN_MS         2000
#define RMIF03_AGAIN_TRIES      3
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

/* Section 10.1. A stick that reset itself is silent, and so is one at rest: when its
 * reset reply may have been lost, only the stick can tell the two apart. */
/* Bytes of the stream may be gone: a read of the buffers that failed. */
void RmiF03Lost(RMIF03 *F);
/* A button is down that may have been let go in a loss: nonzero when it is left so, for the
 * stick will be asked; then RmiF03Keep tells for how long. Held: it is left so already. */
int RmiF03Hold(RMIF03 *F, int Held);
int RmiF03Keep(const RMIF03 *F);
/* After each RmiF03Attention, behind its bytes: nonzero when the read ended with a loss. */
int RmiF03Ran(RMIF03 *F);
/* A transfer of the pad failed: the question waits for a quiet bus. */
void RmiF03Hush(RMIF03 *F);
/* The poll comes RMIF03_STALL_MS or more behind the last one. */
void RmiF03Stalled(RMIF03 *F);
/* A poll found no interrupt of the stick: the buffers held nothing, whatever the gap. */
void RmiF03Empty(RMIF03 *F);
/* The buffers are to be read at this poll, interrupt or not. */
int RmiF03Doubt(const RMIF03 *F);
/* At the end of a poll that read the buffers and lost nothing: nonzero when the caller is
 * to write RMIF03_ASK_BYTE to the transmit register and to forget a half packet. The
 * answer comes through RmiF03Attention and is not handed on. */
int RmiF03Ask(RMIF03 *F);
/* The byte was not sent, for the host was another owner's: the question does not count. */
void RmiF03Unasked(RMIF03 *F);
/* After each RmiF03Attention, before its bytes are decoded: nonzero when the half packet
 * of earlier reads is to be forgotten. */
int RmiF03Forget(RMIF03 *F);
/* The stick's buttons in its last answer, as in a packet's first byte. They hold where
 * the answer stood: behind ToldAt bytes of the same RmiF03Attention. */
wh_u8 RmiF03Level(const RMIF03 *F);

#endif
