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
    if (F->Bus.Read(F->Bus.Ctx, Query, &query1, 1) < 0) return -1;
    F->Devices = (wh_u8)(query1 & RMIF03_DEVICE_COUNT);
    length = (wh_u8)(F->Devices * ((query1 >> RMIF03_BYTES_SHIFT) & RMIF03_BYTES_PER_DEVICE));
    /* The first image sensors have no second query: one device, seven buffers. */
    if (length < 1) {
        F->Devices = 1;
        F->QueueLength = 7;
    } else {
        if (F->Bus.Read(F->Bus.Ctx, (wh_u16)(Query + 1), query2, length) < 0) return -1;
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

int RmiF03ReplayPending(const RMIF03 *F)
{
    return F->ReplayPending;
}

int RmiF03Attention(RMIF03 *F, const wh_u8 *Obs, wh_u32 Length, wh_u8 *Out, int Max)
{
    wh_u8 bytes[RMIF03_REPLY_MAX + RMIF03_QUEUE_MAX];
    int n = 0, i, k = 0;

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
    } else if (Obs) {
        n += Decode(F, Obs, F->ObLength, bytes + n, RMIF03_QUEUE_MAX);
    }
    if (F->State != RMIF03_STREAMING || F->ReplayPending) {
        F->Stray += (wh_u32)n;
        return 0;
    }
    for (i = 0; i < n; ++i) {
        wh_u8 b = bytes[i];

        if (F->BatSeen) {
            F->BatSeen = 0;
            if (b == 0x00) {
                /* psmouse's reconnect test: AA 00 where a packet starts. The
                   rest is no motion; the worker replays the set-up. */
                F->ReplayPending = 1;
                ++F->Replays;
                F->Stray += (wh_u32)(n - i - 1);
                break;
            }
            /* AA was a packet's first byte after all */
            if (k < Max) Out[k++] = PS2_BAT; else ++F->Overflows;
            F->Pos = 1;
        }
        if (F->Pos == 0 && b == PS2_BAT) {
            F->BatSeen = 1;
            continue;
        }
        if (F->Pos == 0 && !(b & 0x08)) {
            /* not a first byte: the decoder resynchronises, the position stays */
        } else {
            F->Pos = (wh_u8)((F->Pos + 1) % 3);
        }
        if (k < Max) Out[k++] = b; else ++F->Overflows;
    }
    return k;
}
