/* SPDX-License-Identifier: GPL-2.0-only */
/* RMI4 F03 PS/2 pass-through transport. It follows Linux v6.12
 * drivers/input/rmi4/rmi_f03.c (copyright Red Hat and Lyude Paul, GPL-2.0-only):
 * rmi_f03_initialize for the query, rmi_f03_pt_open for the pending output,
 * rmi_f03_pt_write for the transmit register and rmi_f03_attention for the
 * output buffers. Record 0027, section 10, defines the synchronous transport
 * over it, the steps that hand the byte stream between the transport and the
 * stick decoder (take, quiesce, set-up, give back, a later transaction from
 * the worker, the failure path) and the quiet mark that ends all traffic to
 * a stick left inside a command.
 */
#include "rmif03.h"

#define RMIF03_DEVICE_COUNT        0x07
#define RMIF03_BYTES_PER_DEVICE    0x07
#define RMIF03_BYTES_SHIFT         4
#define RMIF03_QUERY2_MAX          (RMIF03_DEVICE_COUNT * RMIF03_BYTES_PER_DEVICE)

#define PS2_ACK                    0xFA
#define PS2_RESEND                 0xFE
#define PS2_ERROR                  0xFC
#define PS2_BAT                    0xAA
#define PS2_ENABLE                 0xF4
#define PS2_DISABLE                0xF5
#define PS2_DEFAULTS               0xF6
#define PS2_RESET                  0xFF
/* The longest legal answer, FA with read-ID's variant and firmware. A longer
 * run that fills every output buffer may have lost bytes behind it. */
#define RMIF03_ANSWER_MAX          3

/* RMIF03.Command: how far a multi-byte TrackPoint command (TpReadReg,
 * TpWriteReg, TpToggleBit) has gone. Anything but NONE means that the stick
 * may take the next byte as an argument. */
#define RMIF03_CMD_NONE            0
#define RMIF03_CMD_PREFIX          1       /* E2 sent */
#define RMIF03_CMD_OPERATION       2       /* 81 or 47 sent, the location follows */
#define RMIF03_CMD_LOCATION        3       /* the location sent, the value follows */
#define RMIF03_CMD_VALUE           4       /* the value sent: its acknowledgement ends it */
#define RMIF03_CMD_READ            5       /* a read location sent: the reply ends it */

static void QueueReply(RMIF03 *F, wh_u8 Byte)
{
    if (F->ReplyCount == RMIF03_REPLY_MAX) {
        ++F->Overflows;
        return;
    }
    F->Reply[(F->ReplyHead + F->ReplyCount) % RMIF03_REPLY_MAX] = Byte;
    ++F->ReplyCount;
}

int RmiF03Init(RMIF03 *F, const RMIF03_BUS *Bus, wh_u16 Query, wh_u16 Data, wh_u8 Quiet)
{
    wh_u8 query1, query2[RMIF03_QUERY2_MAX], length;
    wh_u8 *p = (wh_u8 *)F;
    unsigned i;

    for (i = 0; i < sizeof(*F); ++i) p[i] = 0;
    F->Bus = *Bus;
    F->Query = Query;
    F->Data = Data;
    if (Quiet) {
        /* An earlier command of this boot was interrupted: no traffic at all. */
        F->Quiet = 1;
        F->Reason = RMIF03_REASON_QUIET;
        F->State = RMIF03_OFF;
        return -1;
    }
    if (F->Bus.Read(F->Bus.Ctx, Query, &query1, 1) < 0) {
        ++F->BusErrors;
        return -1;
    }
    F->Devices = (wh_u8)(query1 & RMIF03_DEVICE_COUNT);
    length = (wh_u8)(F->Devices * ((query1 >> RMIF03_BYTES_SHIFT) & RMIF03_BYTES_PER_DEVICE));
    /* The first image sensors have no second query: one device, seven buffers. */
    if (length < 1) {
        F->Devices = 1;
        F->QueueLength = 7;
    } else {
        if (F->Bus.Read(F->Bus.Ctx, (wh_u16)(Query + 1), query2, length) < 0) {
            ++F->BusErrors;
            return -1;
        }
        F->QueueLength = (wh_u8)(query2[0] & RMIF03_QUEUE_MAX);
    }
    if (!F->QueueLength) return -1;
    F->ObLength = (wh_u8)(F->QueueLength * RMIF03_OB_SIZE);
    return 0;
}

/* The data bytes of output buffers; flagged buffers are counted. F->Valid is
 * the number of buffers that held anything, flagged ones included. */
static int Decode(RMIF03 *F, const wh_u8 *Obs, wh_u32 Length, wh_u8 *Out, int Max)
{
    wh_u32 i;
    int n = 0;

    F->Valid = 0;
    for (i = 0; i + 1 < Length; i += RMIF03_OB_SIZE) {
        if (!(Obs[i] & RMIF03_RX_DATA)) continue;
        ++F->Valid;
        if (F->Seen < RMIF03_FIRST) F->First[F->Seen] = Obs[i + 1];
        ++F->Seen;
        if (Obs[i] & RMIF03_OB_ERROR) {
            ++F->WireErrors;
            continue;
        }
        if (n == Max) {
            ++F->Overflows;
            continue;
        }
        Out[n++] = Obs[i + 1];
    }
    return n;
}

static wh_u32 Now(RMIF03 *F)
{
    return F->Bus.Now(F->Bus.Ctx) + F->Stopped;
}

/* One wait between looks. Every budget is measured with the host's clock; one
 * that stands still through many waits (more than its own tick could explain)
 * is counted on by hand, so that every loop here still ends. */
static void Pause(RMIF03 *F)
{
    wh_u32 before = F->Bus.Now(F->Bus.Ctx);

    F->Bus.Wait(F->Bus.Ctx, RMIF03_POLL_MS);
    if (F->Bus.Now(F->Bus.Ctx) != before) F->Still = 0;
    else if (F->Still < RMIF03_STILL_WAITS) ++F->Still;
    else F->Stopped += RMIF03_POLL_MS;
}

/* One read of the output buffers into Bytes; -1 on a bus error. */
static int Poll(RMIF03 *F, wh_u8 *Bytes)
{
    wh_u8 obs[RMIF03_QUEUE_MAX * RMIF03_OB_SIZE];

    if (F->Bus.Attend) {
        wh_u32 bits = 0;

        unsigned tries = 0;

        /* Without the status read, empty buffers say nothing. One refused read
           must not end an exchange: a command cut off here silences the stick
           for the rest of the boot. */
        while (F->Bus.Attend(F->Bus.Ctx, &bits) != 0)
            if (++tries >= RMIF03_SEND_TRIES) {
                ++F->BusErrors;
                return -1;
            }
        F->Status |= bits;
    }
    if (F->Bus.Read(F->Bus.Ctx, (wh_u16)(F->Data + RMIF03_OB_OFFSET), obs, F->ObLength) < 0) {
        ++F->BusErrors;
        return -1;
    }
    return Decode(F, obs, F->ObLength, Bytes, RMIF03_QUEUE_MAX);
}

/* Reads the buffers until they are empty; what they held is counted and dropped. */
static int Drain(RMIF03 *F)
{
    wh_u8 bytes[RMIF03_QUEUE_MAX];
    unsigned reads;

    F->Stray += F->ReplyCount;
    F->ReplyHead = F->ReplyCount = 0;
    for (reads = 0; reads < RMIF03_DRAIN_READS; ++reads) {
        int n = Poll(F, bytes);

        if (n < 0) return -1;
        if (!F->Valid) return 0;
        F->Stray += (wh_u32)n;
    }
    return 0;
}

int RmiF03Take(RMIF03 *F, const wh_u8 *InFlight, wh_u32 Length)
{
    wh_u8 bytes[RMIF03_QUEUE_MAX];
    unsigned tries;

    if (!F->ObLength || F->Quiet) return -1;
    if (InFlight) F->Stray += (wh_u32)Decode(F, InFlight, Length, bytes, RMIF03_QUEUE_MAX);
    F->Pos = F->BatSeen = 0;
    F->ReplayPending = 0;
    F->State = RMIF03_OWNED;
    F->Step = RMIF03_STEP_TAKE;
    /* no command is out: one failed read does not cost the stick */
    for (tries = 0; tries < RMIF03_SEND_TRIES; ++tries)
        if (Drain(F) == 0) {
            /* pending output consumed, then the attention on (rmi_f03_pt_open) */
            if (!F->Bus.Listen || F->Bus.Listen(F->Bus.Ctx, 1) == 0) return 0;
            ++F->BusErrors;
        }
    F->State = RMIF03_CLOSED;
    return -1;
}

/* Step 6: a failure that leaves a multi-byte command unfinished, or its end
 * unknown, leaves the stick at an unknown position inside it. No later byte,
 * F5 and F6 included, could be known not to be its argument, so the transport
 * sends none: the mark stays for the rest of the boot. */
static wh_u8 Interrupted(RMIF03 *F)
{
    if (F->Command != RMIF03_CMD_NONE) F->Quiet = 1;
    return 0;
}

/* What the byte about to be sent does to the command position. The position
 * moves before the write: a byte whose fate is unknown counts as taken. */
static void Advance(RMIF03 *F, wh_u8 Byte)
{
    switch (F->Command) {
    case RMIF03_CMD_NONE:
        if (Byte == TP_COMMAND) F->Command = RMIF03_CMD_PREFIX;
        break;
    case RMIF03_CMD_PREFIX:
        F->Command = (wh_u8)(Byte == TP_WRITE_MEM || Byte == TP_TOGGLE ? RMIF03_CMD_OPERATION :
                             RMIF03_CMD_READ);
        break;
    case RMIF03_CMD_OPERATION:
        F->Command = RMIF03_CMD_LOCATION;
        break;
    case RMIF03_CMD_LOCATION:
        F->Command = RMIF03_CMD_VALUE;
        break;
    }
}

/* One read during a command or reply. -1 when the exchange cannot go on: a
 * bus error, output buffers so full that bytes may be lost, or a flagged
 * buffer while a multi-byte command is outstanding. */
static int Receive(RMIF03 *F, wh_u8 *Bytes)
{
    wh_u32 wire = F->WireErrors;
    int n = Poll(F, Bytes);

    if (n < 0) return -1;
    if (F->Valid == F->QueueLength && F->Valid > RMIF03_ANSWER_MAX) {
        ++F->Overflows;
        return -1;
    }
    if (F->Command != RMIF03_CMD_NONE && F->WireErrors != wire) return -1;
    return n;
}

static wh_u8 Send(void *Ctx, wh_u8 Byte)
{
    RMIF03 *f = (RMIF03 *)Ctx;
    wh_u8 bytes[RMIF03_QUEUE_MAX];
    unsigned tries;

    if (f->Quiet) return 0;
    /* a reply still owed: this byte could not be told from an argument */
    if (f->Command == RMIF03_CMD_READ) return Interrupted(f);
    /* Unread replies of an earlier command cannot answer this one. */
    f->Stray += f->ReplyCount;
    f->ReplyHead = f->ReplyCount = 0;
    Advance(f, Byte);
    for (tries = 0; tries < RMIF03_SEND_TRIES; ++tries) {
        wh_u32 start;
        int reply = -1;

        if (f->Bus.Write(f->Bus.Ctx, f->Data, Byte) < 0) {
            ++f->BusErrors;
            return Interrupted(f);
        }
        ++f->Sent;
        start = Now(f);
        for (;;) {
            wh_u32 at = Now(f);
            int n = Receive(f, bytes), i;

            if (n < 0) return Interrupted(f);
            for (i = 0; i < n; ++i) {
                if (reply >= 0) {
                    QueueReply(f, bytes[i]);
                } else if (bytes[i] == PS2_ACK || bytes[i] == PS2_RESEND || bytes[i] == PS2_ERROR) {
                    reply = bytes[i];
                } else {
                    ++f->Stray;         /* no expected reply: counted, dropped */
                }
            }
            if (reply >= 0) break;
            if (at - start >= RMIF03_ACK_MS) {
                ++f->Timeouts;
                return Interrupted(f);
            }
            Pause(f);
        }
        if (reply == PS2_ACK) {
            if (f->Command == RMIF03_CMD_VALUE) f->Command = RMIF03_CMD_NONE;
            return 1;
        }
        if (reply == PS2_ERROR) {
            ++f->Refusals;
            return Interrupted(f);
        }
        /* FE: what followed belongs to no command; send the byte again. */
        ++f->Resends;
        f->Stray += f->ReplyCount;
        f->ReplyHead = f->ReplyCount = 0;
    }
    ++f->Refusals;
    return Interrupted(f);
}

static int Read(void *Ctx, wh_u32 Ms)
{
    RMIF03 *f = (RMIF03 *)Ctx;
    wh_u8 bytes[RMIF03_QUEUE_MAX];
    wh_u32 start = Now(f);

    if (f->Quiet) return -1;
    for (;;) {
        wh_u32 at = Now(f);
        int n, i;

        if (f->ReplyCount) {
            wh_u8 byte = f->Reply[f->ReplyHead];

            f->ReplyHead = (wh_u8)((f->ReplyHead + 1) % RMIF03_REPLY_MAX);
            --f->ReplyCount;
            if (f->Command == RMIF03_CMD_READ) f->Command = RMIF03_CMD_NONE;
            return byte;
        }
        n = Receive(f, bytes);
        if (n < 0) {
            (void)Interrupted(f);
            return -1;
        }
        for (i = 0; i < n; ++i) QueueReply(f, bytes[i]);
        if (n) continue;
        if (at - start >= Ms) {
            ++f->Timeouts;
            (void)Interrupted(f);
            return -1;
        }
        Pause(f);
    }
}

const PS2PAD_IO *RmiF03Io(RMIF03 *F)
{
    if (F->State != RMIF03_OWNED) return 0;
    F->Io.Ctx = F;
    F->Io.Send = Send;
    F->Io.Read = Read;
    return &F->Io;
}

typedef struct _MARKS {
    wh_u32 Bus, Overflows, Wire, Timeouts, Stray;
} MARKS;

static void Mark(const RMIF03 *F, MARKS *M)
{
    M->Bus = F->BusErrors;
    M->Overflows = F->Overflows;
    M->Wire = F->WireErrors;
    M->Timeouts = F->Timeouts;
    M->Stray = F->Stray;
}

/* The reason of a failure since the counts were taken. */
static wh_u8 Trouble(const RMIF03 *F, const MARKS *M)
{
    if (F->BusErrors != M->Bus) return RMIF03_REASON_BUS;
    if (F->Overflows != M->Overflows) return RMIF03_REASON_OVERFLOW;
    if (F->WireErrors != M->Wire) return RMIF03_REASON_FLAGGED;
    if (F->Timeouts != M->Timeouts) return RMIF03_REASON_NO_ACK;
    return RMIF03_REASON_REFUSED;
}

/* Waits until the output buffers have stayed empty for RMIF03_QUIET_MS: the
 * read that ends the window starts that long after the last read that brought
 * anything, so a coarse clock hides nothing. Returns the buffers discarded on
 * the way, -1 on a bus error, -2 when no window ended within
 * RMIF03_DRAIN_MS. */
static int Silence(RMIF03 *F)
{
    wh_u8 bytes[RMIF03_QUEUE_MAX];
    wh_u32 start = Now(F), last = start;
    int seen = 0;

    for (;;) {
        wh_u32 at = Now(F);
        int n = Poll(F, bytes);

        if (n < 0) return -1;
        F->Stray += (wh_u32)n;
        if (F->Valid) {
            seen += F->Valid;
            last = Now(F);
        }
        if (at - start > RMIF03_DRAIN_MS) return -2;
        if (!F->Valid && at - last >= RMIF03_QUIET_MS) return seen;
        Pause(F);
    }
}

/* Writes one byte with no claim to its acknowledgement: what comes back may
 * be motion. */
static int Put(RMIF03 *F, wh_u8 Byte)
{
    if (F->Quiet) return -1;
    if (F->Bus.Write(F->Bus.Ctx, F->Data, Byte) < 0) {
        ++F->BusErrors;
        return -1;
    }
    ++F->Sent;
    return 0;
}

/* A stick that has sent nothing to any command is reset: psmouse resets a PS/2 device
 * it cannot talk to. The acknowledgement comes at once, the self test's reply
 * (AA, or FC when it failed) and the device id only when the test is done.
 * Nonzero when the whole reply came, FA AA and the id of a mouse: nothing else
 * goes to the stick without it. */
static int ResetOnce(RMIF03 *F, int *Lost)
{
    static const wh_u8 want[3] = { PS2_ACK, PS2_BAT, 0x00 };
    wh_u8 bytes[RMIF03_QUEUE_MAX];
    wh_u32 start;
    int n, i, got = 0;

    if (Put(F, PS2_RESET) < 0) return 0;
    start = Now(F);
    for (;;) {
        wh_u32 at = Now(F);

        n = Poll(F, bytes);
        if (n < 0) {                                /* the reply may still be coming */
            *Lost = 1;
            n = 0;
        } else if (n != F->Valid) return 0;         /* uncertain */
        for (i = 0; i < n && got < 3; ++i) {
            if (bytes[i] == want[got]) ++got;
            else if (got) return 0;                 /* FC, or another device's id */
        }
        if (got == 3) break;
        if (at - start >= RMIF03_BAT_MS) return 0;
        Pause(F);
    }
    return Silence(F) >= 0 || Silence(F) >= 0;      /* one failed read is no verdict */
}

/* A failed read may have taken part of the reply with it: then one fresh reset,
 * whose whole reply is asked for again. */
static int Reset(RMIF03 *F)
{
    int lost = 0;

    if (ResetOnce(F, &lost)) return 1;
    return lost && ResetOnce(F, &lost);
}

/* Step 2, quiesce. While the stick may still be reporting, a queued motion
 * byte can equal FA, so an acknowledgement is not recognised by value alone.
 * A round: Disable, silence, Disable again, then exactly one FA followed by
 * silence. Any other byte, or one after the FA, means reporting was still on
 * (an idle stick can be quiet through a window and move again): the next
 * round. So does a flagged buffer in the second exchange, the FA's own
 * included, and a drain that finds no quiet window in time. Nothing here
 * changes a register. */
static wh_u8 Quiesce(RMIF03 *F)
{
    wh_u8 reason = RMIF03_REASON_NO_ACK;
    unsigned round;

    F->Stray += F->ReplyCount;
    F->ReplyHead = F->ReplyCount = 0;
    for (round = 0; round < RMIF03_QUIESCE_ROUNDS; ++round) {
        wh_u8 bytes[RMIF03_QUEUE_MAX], valid;
        wh_u32 start;
        int n, after;

        if (Put(F, PS2_DISABLE) < 0) return RMIF03_REASON_BUS;
        n = Silence(F);
        if (n == -1) return RMIF03_REASON_BUS;
        if (n == -2) {
            ++F->Busy;
            reason = RMIF03_REASON_BUSY;
            continue;
        }
        if (Put(F, PS2_DISABLE) < 0) return RMIF03_REASON_BUS;
        start = Now(F);
        for (;;) {
            wh_u32 at = Now(F);

            n = Poll(F, bytes);
            if (n < 0) return RMIF03_REASON_BUS;
            if (F->Valid || at - start >= RMIF03_ACK_MS) break;
            Pause(F);
        }
        valid = F->Valid;
        if (!valid) continue;               /* no answer at all: another round */
        after = Silence(F);
        if (after == -1) return RMIF03_REASON_BUS;
        if (n == 1 && valid == 1 && bytes[0] == PS2_ACK && after == 0) return RMIF03_REASON_NONE;
        F->Stray += (wh_u32)n;
        ++F->Busy;
        reason = RMIF03_REASON_BUSY;
    }
    return reason;
}

/* Step 4, give back, only on a stream proven silent with reporting off: the
 * first byte after Enable is its acknowledgement, and what follows it is
 * whole motion packets, which wait for the stick decoder. */
static wh_u8 GiveBack(RMIF03 *F)
{
    wh_u8 bytes[RMIF03_QUEUE_MAX];
    unsigned tries;

    F->ReplyHead = F->ReplyCount = 0;
    for (tries = 0; tries < RMIF03_SEND_TRIES; ++tries) {
        wh_u32 start;
        int n, i;

        if (Put(F, PS2_ENABLE) < 0) return 0;
        start = Now(F);
        for (;;) {
            wh_u32 at = Now(F);

            n = Poll(F, bytes);
            if (n < 0) return 0;
            if (F->Valid) break;
            if (at - start >= RMIF03_ACK_MS) {
                ++F->Timeouts;
                return 0;
            }
            Pause(F);
        }
        if (n != F->Valid) return 0;        /* a flagged buffer: the ACK or a packet is damaged */
        if (n == 1 && bytes[0] == PS2_RESEND) {
            ++F->Resends;
            continue;
        }
        if (bytes[0] != PS2_ACK) return 0;
        for (i = 1; i < n; ++i) QueueReply(F, bytes[i]);
        F->Pos = F->BatSeen = 0;
        /* a set-up on the stick's word: it is asked whether that helped */
        F->Asked = F->Answer = F->HeldN = F->Whole = F->Bat = F->Stall = F->Missed = 0;
        F->Tail = F->Late = F->Forget = F->Ran = F->Ever = F->Holds = 0;
        F->Doubt = (wh_u8)(F->Word.Repairs != 0);
        F->Heard = Now(F);
        F->State = RMIF03_STREAMING;
        return 1;
    }
    ++F->Refusals;
    return 0;
}

int RmiF03Configure(RMIF03 *F, TP_INFO *Info, const TP_SETTINGS *Settings)
{
    const PS2PAD_IO *io = RmiF03Io(F);
    wh_u8 ok = 0, silent = 0, reason;
    wh_u8 bytes[RMIF03_QUEUE_MAX];
    MARKS marks;
    wh_u32 seen, errors;

    Info->Variant = 0;
    Info->Start = 0;
    Info->Applied = 0;
    Info->Uncertain = 0;
    if (!io) return RMIF03_FAILED;
    F->Step = RMIF03_STEP_QUIESCE;
    seen = F->Seen;                 /* what the drain dropped is no answer */
    errors = F->BusErrors;
    /* Step 2: reporting off; nothing has been written yet when it fails. */
    F->Reason = Quiesce(F);
    if (F->Reason == RMIF03_REASON_NONE) {
        /* Step 3: the transaction; every byte read belongs to it. */
        Mark(F, &marks);
        F->Step = RMIF03_STEP_IDENTIFY;
        if (!TpDetect(io, Info)) {
            F->Reason = Trouble(F, &marks);
            /* FE or FC to read-ID is a stick without the TrackPoint protocol */
            if (F->Reason == RMIF03_REASON_REFUSED) F->Reason = RMIF03_REASON_NO_ID;
        } else if (!Settings) {
            /* No mark would outlive an interrupted command: none is sent. */
            F->Reason = RMIF03_REASON_NO_MARK;
        } else {
            F->Step = RMIF03_STEP_SETUP;
            ok = TpStart(io, Info, Settings);
            if (F->Quiet || !ok) {
                ok = 0;
                F->Reason = Trouble(F, &marks);
            }
        }
        if (F->Quiet) {
            /* Step 6: inside a command. No further byte, the stick is off. */
            Info->Start |= TP_START_FAILED;
            F->State = RMIF03_OFF;
            if (F->Bus.Listen) (void)F->Bus.Listen(F->Bus.Ctx, 0);
            return RMIF03_FAILED;
        }
        /* The silence of step 2 still holds when nothing came unasked. */
        silent = (wh_u8)(ok && F->Stray == marks.Stray && !F->ReplyCount && Poll(F, bytes) == 0 && !F->Valid);
    }
    if (F->Reason != RMIF03_REASON_NONE && F->Reason != RMIF03_REASON_NO_ID) Info->Start |= TP_START_FAILED;
    /* Step 6, at a command boundary: the quiesce again, then the give-back. */
    F->Step = RMIF03_STEP_GIVE_BACK;
    if ((silent || Quiesce(F) == RMIF03_REASON_NONE) &&
        /* a stick with no read-ID may be in remote mode: Set Defaults puts it
           in stream mode, ahead of Enable */
        (Info->Variant || (Put(F, PS2_DEFAULTS) == 0 && Silence(F) != -1)) && GiveBack(F))
        return ok ? RMIF03_TRACKPOINT : RMIF03_PLAIN;
    /* One reopen. Set Defaults may be lost and an idle stick is quiet either
       way, so the rounds of the quiesce, not a drain, prove reporting off. */
    ++F->Reopens;
    Info->Start |= TP_START_FAILED;
    F->Step = RMIF03_STEP_REOPEN;
    reason = RMIF03_REASON_BUS;
    /* silent only where every transfer of the set-up went through */
    if (F->Seen == seen && F->BusErrors == errors && !Reset(F)) {
        F->State = RMIF03_OFF;
        if (F->Bus.Listen) (void)F->Bus.Listen(F->Bus.Ctx, 0);
        return RMIF03_FAILED;
    }
    if (Put(F, PS2_DEFAULTS) == 0 && Silence(F) != -1) {
        reason = Quiesce(F);
        if (reason == RMIF03_REASON_NONE) {
            if (GiveBack(F)) {
                if (F->Reason == RMIF03_REASON_NONE || F->Reason == RMIF03_REASON_NO_ID)
                    F->Reason = RMIF03_REASON_NO_ACK;
                return RMIF03_PLAIN;
            }
            reason = RMIF03_REASON_ENABLE;
        }
    }
    /* An Enable whose acknowledgement was lost may have been taken. The stick
       is at a command boundary, so it can be told to stop. */
    if (reason == RMIF03_REASON_ENABLE || reason == RMIF03_REASON_BUS) (void)Quiesce(F);
    F->Reason = reason;
    F->State = RMIF03_OFF;
    if (F->Bus.Listen) (void)F->Bus.Listen(F->Bus.Ctx, 0);
    return RMIF03_FAILED;
}

int RmiF03Streaming(const RMIF03 *F)
{
    return F->State == RMIF03_STREAMING;
}

int RmiF03Quiet(const RMIF03 *F)
{
    return F->Quiet;
}

int RmiF03Again(const RMIF03 *F)
{
    return F->State != RMIF03_STREAMING && !F->Quiet && (F->BusErrors || F->WireErrors || F->Seen);
}

int RmiF03ReplayPending(const RMIF03 *F)
{
    return F->ReplayPending;
}

void RmiF03Hush(RMIF03 *F)
{
    if (F->State == RMIF03_STREAMING && F->Bus.Now) F->Heard = Now(F);
}

void RmiF03Lost(RMIF03 *F)
{
    F->Doubt = F->Tail = 1;
    F->Whole = F->Bat = F->Answer = F->HeldN = F->Slid = 0;
    RmiF03Hush(F);
}

void RmiF03Stalled(RMIF03 *F)
{
    if (!F->Stall) F->Stall = 1;
}

static int Askable(const RMIF03 *F)
{
    return F->State == RMIF03_STREAMING && !F->ReplayPending && F->Doubt && !F->Word.Off &&
           F->Missed < RMIF03_ASK_TRIES;
}

int RmiF03Keep(const RMIF03 *F)
{
    return Askable(F) && F->Bus.Now && F->Bus.Now(F->Bus.Ctx) + F->Stopped - F->HoldAt < RMIF03_KEEP_MS;
}

int RmiF03Hold(RMIF03 *F, int Held)
{
    if (!Held && F->Bus.Now) F->HoldAt = Now(F);
    F->Holds = (wh_u8)RmiF03Keep(F);
    return F->Holds;
}

int RmiF03Ran(RMIF03 *F)
{
    int ran = F->Ran;

    F->Ran = 0;
    return ran;
}

void RmiF03Empty(RMIF03 *F)
{
    if (F->Stall == 1) F->Stall = 0;
}

/* Half a packet, or the AA of a reset reply, that waits too long for its rest. */
static int Overdue(const RMIF03 *F)
{
    return (F->Pos || F->BatSeen) && F->Bus.Now &&
           F->Bus.Now(F->Bus.Ctx) + F->Stopped - F->ByteAt >= RMIF03_HALF_MS;
}

int RmiF03Doubt(const RMIF03 *F)
{
    if (F->State != RMIF03_STREAMING || F->ReplayPending) return 0;
    if (Overdue(F)) return 1;
    return F->HeldN || F->Tail || F->Asked || Askable(F);
}

int RmiF03Ask(RMIF03 *F)
{
    unsigned doublings = F->Missed < RMIF03_ASK_DOUBLINGS ? F->Missed : RMIF03_ASK_DOUBLINGS;
    wh_u32 quiet = F->Holds && !F->Missed ? RMIF03_ASK_HELD_MS : (wh_u32)RMIF03_ASK_MS << doublings;

    /* Valid: the last read of the buffers brought something */
    if (!Askable(F) || F->HeldN || F->Valid ||
        Now(F) - F->Heard < quiet) return 0;
    /* a half packet this old has lost its rest */
    F->Pos = F->BatSeen = F->Bat = F->Whole = F->Answer = F->Tail = 0;
    F->Asked = F->Ever = 1;
    F->Holds = 0;
    ++F->Missed;
    ++F->Sent;
    F->Heard = Now(F);
    return 1;
}

void RmiF03Unasked(RMIF03 *F)
{
    F->Asked = 0;
    --F->Missed;
    --F->Sent;
}

int RmiF03Forget(RMIF03 *F)
{
    int forget = F->Forget;

    F->Forget = 0;
    return forget;
}

wh_u8 RmiF03Level(const RMIF03 *F)
{
    /* status request: bit 0 right, 1 middle, 2 left */
    return (wh_u8)((F->Said & 4 ? 1 : 0) | (F->Said & 1 ? 2 : 0) | (F->Said & 2 ? 4 : 0));
}

/* The answer to the question is FA, status, resolution, rate. Whether an FA inside a
 * packet is motion or the answer that cut the packet short is told by the bytes behind it:
 * in motion the next packet's first byte, whose bit 3 is set, stands in the place of the
 * status or of the resolution, and fits neither. FA itself is no first byte of a packet. */
static int Fits(unsigned At, wh_u8 Byte)
{
    if (At == 1) return !(Byte & 0x88);
    if (At == 2) return Byte <= 3;
    return Byte == 10 || Byte == 20 || Byte == 40 || Byte == 60 || Byte == 80 || Byte == 100 || Byte == 200;
}

static int First(wh_u8 Byte)
{
    return (Byte & 0x08) && !(Byte & 0xC0);
}

typedef struct _BYTES {
    wh_u8 *Out;
    int Max, N;
} BYTES;

static void Hear(RMIF03 *F, wh_u8 Status, const BYTES *B)
{
    F->ToldAt = (wh_u8)B->N;
    F->Said = Status;
    F->Answer = F->Asked = F->Missed = F->Doubt = F->HeldN = F->Holds = 0;
    ++F->Told;
    if ((Status & 0x60) == 0x20) {          /* stream mode, reporting on */
        F->Word.Proven = 1;
        F->Word.Repairs = 0;
    } else if (!F->Word.Proven && F->Word.Repairs) {
        F->Word.Off = 1;                    /* behind an acknowledged Enable: not its word */
    } else if (F->Word.Repairs < RMIF03_REPAIRS) {
        ++F->Word.Repairs;
        F->ReplayPending = 1;
        ++F->Replays;
    }
}

/* What a byte handed on says of the doubt. A stick that reset itself sends no packet: two
 * whole ones begun behind the loss end it, and one alone may be put together from the
 * rests of others. */
static void Watch(RMIF03 *F, wh_u8 Byte)
{
    /* AA 00 inside a packet is motion, unless bytes or polls are missing before it */
    if (F->Bat && Byte == 0x00 && (F->Doubt || F->Stall || F->Late)) {
        F->Doubt = 1;
        F->Whole = 0;
    } else if (F->Whole && (F->Pos || First(Byte))) {
        if (++F->Whole == 6) F->Whole = F->Doubt = F->Missed = F->Word.Repairs = 0;
    } else if (F->Whole) {
        F->Whole = 0;
    } else if (F->Doubt && F->Pos == 0 && First(Byte)) {
        F->Whole = 1;
    }
    F->Bat = (wh_u8)(Byte == PS2_BAT);
}

static void Give(RMIF03 *F, BYTES *B, wh_u8 Byte)
{
    if (B->N < B->Max) B->Out[B->N++] = Byte;
    else ++F->Overflows;
}

/* One byte of motion, or of the reset reply. */
static void Motion(RMIF03 *F, wh_u8 b, BYTES *B)
{
    Watch(F, b);
    if (F->BatSeen) {
        F->BatSeen = 0;
        if (b == 0x00) {
            /* psmouse's reconnect test: AA 00 where a packet starts. The
               rest is no motion; the worker replays the set-up. */
            F->ReplayPending = 1;
            ++F->Replays;
            return;
        }
        /* AA was a packet's first byte after all, of motion past the range */
        F->Pos = F->Drop = 1;
    }
    if (F->Pos == 0 && b == PS2_BAT) {
        F->BatSeen = 1;
        return;
    }
    if (F->Pos == 0 && !(b & 0x08)) {
        /* not a first byte: the decoder resynchronises, the position stays */
        F->Drop = 0;
    } else {
        /* Motion past the range is no motion. All three bytes go: the decoders would take
           its second for a first one. */
        if (F->Pos == 0) F->Drop = (wh_u8)((b & 0xC0) != 0);
        F->Pos = (wh_u8)((F->Pos + 1) % 3);
    }
    if (!F->Drop) Give(F, B, b);
}

/* What starts here is a packet's first byte or silence. */
static void Aligned(RMIF03 *F)
{
    F->Tail = F->HeldN = F->Answer = F->Pos = F->BatSeen = 0;
    F->Forget = 1;
}

/* Every first byte has bit 3. Motion past the range on both axes at once (C8) is left out:
 * small steps to the left and down are F8 to FF. */
static int Could(wh_u8 Byte)
{
    return (Byte & 0x08) && (Byte & 0xC0) != 0xC0;
}

static void Take(RMIF03 *F, wh_u8 b, BYTES *B);

/* Behind a loss the stream may begin inside a packet or an answer, and the rest of either
 * can look like a first byte. In each of the three places a packet may start at, the last
 * byte is looked at: the true place always holds a first byte, so when only one does, it is
 * the one. Until then nothing goes out. */
static void Align(RMIF03 *F, wh_u8 b, BYTES *B)
{
    wh_u8 held[6], n, i, k = 0, at = 0;

    if (F->HeldN == 6) {                        /* still as open: the oldest three go */
        for (i = 0; i < 3; ++i) F->Held[i] = F->Held[i + 3];
        F->HeldN = 3;
        F->Slid = 1;
    }
    F->Held[F->HeldN++] = b;
    n = F->HeldN;
    /* the answer itself may come yet: the read that failed need not have taken it */
    if (F->Asked) {
        if (F->Answer && Fits(F->Answer, b)) ++F->Answer;
        else F->Answer = (wh_u8)(b == PS2_ACK);
        if (F->Answer == 4) {
            wh_u8 status = F->Held[n - 3];

            Aligned(F);
            Hear(F, status, B);
        }
        if (F->Answer || !F->Tail) return;
    }
    if (n == 2 && !F->Slid && F->Held[0] == PS2_BAT && b == 0x00) {
        k = 1;                                  /* a reset reply */
    } else {
        if (n < 3) return;
        for (i = (wh_u8)(n - 3); i < n; ++i) if (Could(F->Held[i])) { ++k; at = i; }
        while (at >= 3 && Could(F->Held[at - 3])) at -= 3;
        if (k != 1 || n - at < 3) return;
    }
    for (i = at; i < n; ++i) held[i] = F->Held[i];
    Aligned(F);
    for (i = at; i < n && !F->ReplayPending; ++i) Take(F, held[i], B);
}

/* One byte of the stream. While a question is out a packet waits until it is whole and no
 * answer can hide in it. */
static void Take(RMIF03 *F, wh_u8 b, BYTES *B)
{
    if (F->Tail) {
        Align(F, b, B);
        return;
    }
    /* An answer, or FE or FC, can come behind the time given to it: none of the three is a
       packet's first byte. */
    if ((!F->Asked && !F->HeldN && !(F->Ever && (b == PS2_ACK || b == PS2_RESEND || b == PS2_ERROR))) ||
        F->Pos || F->BatSeen) {
        Motion(F, b, B);
        return;
    }
    if (!F->HeldN && !First(b)) {
        if (b == PS2_RESEND || b == PS2_ERROR) F->Asked = 0;    /* refused: no answer comes */
        else if (b != PS2_ACK) Motion(F, b, B);
        else {
            F->Held[F->HeldN++] = b;
            F->Answer = 1;
        }
        return;
    }
    F->Held[F->HeldN++] = b;
    if (!F->Answer) {
        if (b == PS2_ACK) F->Answer = 1;
    } else if (Fits(F->Answer, b)) {
        if (++F->Answer == 4) Hear(F, F->Held[F->HeldN - 3], B);
        return;
    } else {
        /* motion, or an FA of motion right before that of the answer */
        F->Answer = (wh_u8)(b == PS2_ACK && F->HeldN == 3 && F->Held[0] != PS2_ACK);
    }
    if (!F->Answer && (F->HeldN >= 3 || F->Held[0] == PS2_ACK)) {
        wh_u8 held[6], n = F->HeldN, i, k = (wh_u8)(F->Held[0] == PS2_ACK ? 1 : 3);

        /* A whole packet goes out, a lone FA goes nowhere; what is behind them is
           looked at again. */
        for (i = 0; i < n; ++i) held[i] = F->Held[i];
        F->HeldN = 0;
        for (i = 0; k == 3 && i < 3; ++i) Motion(F, held[i], B);
        for (i = k; i < n && !F->ReplayPending; ++i) Take(F, held[i], B);
    }
}

/* The buffers were read and are empty. What was held lost its rest: a half packet, or bytes
 * that may be an answer without its end as well as a packet. They go, and the doubt asks for
 * the buttons again; where it has asked in vain, a whole packet is one. The next byte starts
 * a packet, and an answer that did not come in a second does not come. */
static void Rest(RMIF03 *F, BYTES *B)
{
    wh_u32 silent;

    if (Overdue(F)) {
        RmiF03Lost(F);                          /* its rest may have been a release */
        Aligned(F);                             /* what comes now starts a packet */
        F->Ran = 1;
    }
    if (!F->HeldN && !F->Tail && !F->Asked) return;
    silent = Now(F) - F->Heard;
    if (silent < RMIF03_HELD_MS) return;
    if (F->HeldN) {
        int packet = !F->Tail && F->HeldN == 3 && First(F->Held[0]) &&
                     (F->Word.Off || F->Missed >= RMIF03_ASK_TRIES);

        F->HeldN = F->Answer = F->Whole = 0;
        F->Doubt = 1;
        if (packet) {
            unsigned i;

            for (i = 0; i < 3; ++i) Motion(F, F->Held[i], B);
        }
    }
    if (F->Tail) Aligned(F);
    if (silent >= RMIF03_ASK_MS) F->Asked = 0;
}

int RmiF03Attention(RMIF03 *F, const wh_u8 *Obs, wh_u32 Length, wh_u8 *Out, int Max)
{
    wh_u8 bytes[RMIF03_REPLY_MAX + RMIF03_QUEUE_MAX];
    wh_u32 wire = F->WireErrors;
    BYTES out;
    int n = 0, i, full, cut = 0;

    out.Out = Out;
    out.Max = Max;
    out.N = 0;

    /* motion that came with Enable's acknowledgement goes first */
    while (F->State == RMIF03_STREAMING && F->ReplyCount) {
        bytes[n++] = F->Reply[F->ReplyHead];
        F->ReplyHead = (wh_u8)((F->ReplyHead + 1) % RMIF03_REPLY_MAX);
        --F->ReplyCount;
    }
    if (Obs && Length < F->ObLength) {
        /* The buffers that are missing may have held bytes or an error flag. */
        ++F->BusErrors;
        F->Pos = F->BatSeen = 0;
        RmiF03Lost(F);
    } else if (Obs) {
        n += Decode(F, Obs, F->ObLength, bytes + n, RMIF03_QUEUE_MAX);
        if (F->WireErrors != wire && F->Asked) {
            /* a byte is missing among these: no answer can be told from motion */
            RmiF03Lost(F);
            F->Stray += (wh_u32)n;
            n = 0;
        }
        if (F->Valid) {
            /* while a question is out half a packet is held; so is the start of an answer,
               whose rest is known by its values, unless full buffers may have lost it */
            int half = F->Pos ? F->Pos : F->HeldN && !F->Tail && (F->Held[0] != PS2_ACK || F->Full) ? F->HeldN : 0;
            int bat = n && bytes[0] == PS2_BAT && (n == 1 || (n == 2 && bytes[1] == 0x00));

            RmiF03Hush(F);
            if (half && F->Heard - F->ByteAt >= RMIF03_LATE_MS) F->Late = 1;
            else if (!half && !F->Bat) F->Late = 0;
            if (F->BatSeen && F->Heard - F->ByteAt >= RMIF03_HALF_MS && (n != 1 || bytes[0] != 0x00) &&
                (!F->Stall || n % 3 != 2)) {
                RmiF03Lost(F);              /* the AA was no reset reply, or its 00 is gone */
                F->Pos = F->BatSeen = 0;
                F->Forget = 1;
                cut = 1;
            } else if (half && F->Heard - F->ByteAt >= (wh_u32)(bat ? RMIF03_LATE_MS : RMIF03_HALF_MS)) {
                /* behind a gap between the polls the rest of a packet may come late too:
                   then so many bytes stand before the whole ones. A reset reply alone is
                   no rest. */
                if (F->Stall && !bat && half < 3 && n % 3 == 3 - half) {
                    F->Doubt = 1;
                    F->Whole = 0;
                } else {
                    RmiF03Lost(F);          /* its rest may have been a release */
                    F->Pos = 0;
                    F->Forget = 1;
                    cut = 1;
                }
            }
            F->ByteAt = F->Heard;
            F->Full = (wh_u8)(F->Valid == F->QueueLength);
        }
    }
    if (F->State != RMIF03_STREAMING || F->ReplayPending) {
        F->Stray += (wh_u32)n;
        return 0;
    }
    for (i = 0; i < n; ++i) {
        Take(F, bytes[i], &out);
        if (F->ReplayPending) {
            F->Stray += (wh_u32)(n - i - 1);
            break;
        }
    }
    if (Obs && !F->Valid && Length >= F->ObLength) Rest(F, &out);
    if (cut && !out.N) F->Ran = 1;              /* no packet behind it tells of the buttons */
    /* Buffers that ran over lose the last bytes, not the first: what they held is older
       than the loss. */
    full = Obs && (Length < F->ObLength || F->Valid == F->QueueLength);     /* a short one may have been */
    if (F->WireErrors != wire || (F->Stall && (full || F->Stall == 2))) {
        RmiF03Lost(F);
        F->Ran = 1;
    }
    if (Obs) F->Stall = (wh_u8)(F->Stall && full ? 2 : 0);
    return out.N;
}
