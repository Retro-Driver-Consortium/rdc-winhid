/* kbc.c - the 8042 keyboard controller seen from the mouse side: commands to the auxiliary
   (PS/2 mouse / touchpad) device with the aux interrupt off, polled answers. Keyboard bytes
   that arrive meanwhile are kept and handed back afterwards: to kbc_kbd_sink (the platform's
   keyboard queue: one byte at a time once the owner has read the previous one, or VKD), else
   through the controller (D2h, as if the keyboard had sent them); aux bytes that are no answer go to kbc_stray (the packet decoder
   while the mouse runs). Used by the VxD (ps2.c) and by the DOS core (platdos.c). */
#include "usb.h"
#include "hidtrace.h"
#include "kbcoutcome.h"
#include "wh_transport.h"
#ifdef PKG_HID
#include "vxddiag.h"
#include "ps2aux.h"
#endif

#ifdef S4_STATIC
#include "s4kbc.h"
#endif

#define KBC_DATA    0x60
#define KBC_STAT    0x64
#define ST_OBF      0x01
#define ST_IBF      0x02
#define ST_AUX      0x20
#define CCB_AINT    0x02
#define CCB_ADIS    0x20
#define CCB_RESERVED 0x88
#ifndef S4_STATIC
#define KBC_SAVE_BYTES 32
#endif

void (*kbc_stray)(u8 b);
#ifdef RDCH_DOS_RESIDENT
extern int (*kbc_aux_frame_pending)(void);
extern void dos_aux_drop_frame(void);
#define KBC_ACK_PARTIAL (-2)
#endif
void (*kbc_kbd_sink)(const u8 *b, int n);
/* Set by a host that leaves keyboard bytes to their interrupt and the command byte to
   itself; 0, as here, for every other. A transaction then holds the keyboard off and
   nothing more: no keyboard byte is read, so none is saved or replayed, no 20h is sent
   and no 60h write is made; kbc_host_ccb stands for the command byte.  The host sets
   both before the first transaction and does not change the option afterwards; it has
   the keyboard interface on when a transaction begins, keeps IRQ 12 from the replies
   read here (masked at the 8259), and sets the command byte's aux interrupt bit itself. */
u8 kbc_no_capture, kbc_host_ccb;
static u8 kbd_save[KBC_SAVE_BYTES], ccb_stage[KBC_SAVE_BYTES];
static int ccb_nstage;
/* Controller output read and dropped because no staging slot was left. */
static unsigned kbc_lost;
static int kbd_nsave;
static u8 kbd_full;

/* A nonzero reference owns both the CCB and the keyboard replay buffer. */
static wh_u32 transaction_serial;
static volatile wh_u32 transaction_active;
static u8 transaction_ccb, transaction_ccb_valid, rollback_pending, reopen_pending, reopen_drain;

/* Controller transactions hold the interrupt lock. The flag also keeps
   RDCHID's poll and timeout readers out of a transaction. */
int kbc_command_active(void)
{
    return transaction_active != 0;
}

int kbc_wait_in(void)
{
    u32 i;
    for (i = 0; i < 50000; i++) {
        if (!(inb(KBC_STAT) & ST_IBF)) return 0;
        plat_udelay(2);
    }
    return (inb(KBC_STAT) & ST_IBF) ? -1 : 0;
}

int kbc_cmd(u8 c)
{
    if (kbc_wait_in()) return -1;
    outb(KBC_STAT, c);
    return 0;
}

int kbc_write(u8 c, u8 d)
{
    /* no write of the command byte; an aux interface it had off is put off again */
    if (kbc_no_capture && c == 0x60) return (d & CCB_ADIS) ? kbc_cmd(0xA7) : 0;
    if (kbc_cmd(c) || kbc_wait_in()) return -1;
    outb(KBC_DATA, d);
    return 0;
}

static void other(u8 st, u8 b)
{
    if (!(st & ST_AUX)) {
        if (kbd_nsave < (int)sizeof(kbd_save)) kbd_save[kbd_nsave++] = b;
        else kbd_full = 1;
    } else if (kbc_stray) {
        kbc_stray(b);
    }
}

/* VKD can run between polls at event time. Keep the status and data
   reads together so a stale status cannot select the wrong source. */
static int kbc_take(u8 *status, u8 *byte, int only_aux)
{
    u32 flags = irq_save();
    int ready;

    *status = inb(KBC_STAT);
    ready = (*status & ST_OBF) && (!(only_aux || kbc_no_capture) || (*status & ST_AUX));
    if (ready && !(*status & ST_AUX) && kbd_nsave == (int)sizeof(kbd_save)) {
        kbd_full = 1;
        ready = 0;
    }
    if (ready) *byte = inb(KBC_DATA);
    irq_restore(flags);
    return ready;
}

static int kbc_output(u8 *status, u8 *byte)
{
    return kbc_take(status, byte, 0);
}

int kbc_aux_sample(u8 *status, u8 *byte)
{
    return kbc_take(status, byte, 1);
}

wh_s32 wh_ps2_read_aux(wh_u32 port, wh_u8 *byte)
{
    u8 status;
    if (port != WH_PS2_AUX_PORT) return WH_NO_TARGET;
    return kbc_aux_sample(&status, byte) ? WH_OK : WH_IDLE;
}

wh_s32 wh_ps2_preserve_foreign_input(wh_u32 port)
{
    if (port != WH_PS2_AUX_PORT) return WH_NO_TARGET;
    return kbd_full ? WH_FULL : WH_OK;
}

/* next byte of the wanted source (aux != 0: the aux device, else keyboard / controller) */
int kbc_read(int aux, u32 ms)
{
    u32 i;
    for (i = 0; i < ms * 20; i++) {
        u8 st, b;
        if (kbc_output(&st, &b)) {
            if (!(st & ST_AUX) == !aux) return b;
            other(st, b);
            if (wh_ps2_preserve_foreign_input(WH_PS2_AUX_PORT) == WH_FULL) return -1;
            continue;
        }
        if (kbd_full) break;
        plat_udelay(50);
    }
    return -1;
}

void kbc_flush(void)
{
    int n;
    u8 st, b;
    for (n = 0; n < 32 && kbc_output(&st, &b); n++) other(st, b);
}

/* Hand the saved keyboard bytes back. The transaction state is left alone. */
static void kbc_kbd_replay(void)
{
    int i;
    ccb_nstage = 0;
    kbd_full = 0;
    if (kbc_kbd_sink && kbd_nsave) {
        /* a key release must never get lost (a Shift that stays down): the bytes go through
           the queue, the owner reads one before the next one is injected */
        kbc_kbd_sink(kbd_save, kbd_nsave);
        kbd_nsave = 0;
    }
    for (i = 0; i < kbd_nsave; i++) {
        u32 n;
        kbc_write(0xD2, kbd_save[i]);
        for (n = 0; n < 2000 && (inb(KBC_STAT) & ST_OBF); n++) plat_udelay(10);
    }
    kbd_nsave = 0;
}

static void kbc_release_transaction(void)
{
    rollback_pending = transaction_ccb_valid = reopen_pending = reopen_drain = 0;
    transaction_active = 0;
}

void kbc_kbd_restore(void)
{
    rollback_pending = 0;
    kbc_kbd_replay();
    kbc_release_transaction();
}

/* IBM PS/2 Hardware Interface Technical Reference, keyboard controller
   command byte: bits 7 and 3 are reserved. Scans and the 20h reply use
   the same output source bit, so stage both bursts until they agree. */
static int ccb_stage_room(void)
{
    return !kbd_full && ccb_nstage + kbd_nsave < (int)sizeof(kbd_save);
}

static int kbc_ccb_burst(void)
{
    int count = 0, byte;

    while (ccb_stage_room() && (byte = kbc_read(0, count ? 3 : 30)) >= 0) {
        ccb_stage[ccb_nstage++] = (u8)byte;
        count++;
    }
    return count;
}

static int kbc_ccb_reply(int *requested)
{
    int c, first, second, i;

    if (!ccb_stage_room()) return KBC_CCB_AMBIGUOUS;
    if (kbc_cmd(0x20)) return KBC_FAILED;
    *requested = 1;
    first = kbc_ccb_burst();
    if (first > 9 || !ccb_stage_room()) return KBC_CCB_AMBIGUOUS;
    if (kbc_cmd(0x20)) return first ? KBC_CCB_AMBIGUOUS : KBC_FAILED;
    second = kbc_ccb_burst();
    if (!first && !second) return KBC_FAILED;
    if (!first || !second || !ccb_stage_room()) return KBC_CCB_AMBIGUOUS;
    c = ccb_stage[first - 1];
    if ((c & CCB_RESERVED) || c != ccb_stage[ccb_nstage - 1])
        return KBC_CCB_AMBIGUOUS;

    /* A matching tail makes the preceding bytes attributable. Only a
       clean second burst can authorize a command byte write. */
    for (i = 0; i < first - 1; i++) other(0, ccb_stage[i]);
    for (i = first; i < ccb_nstage - 1; i++) other(0, ccb_stage[i]);
    /* Keep evidence for attributed bytes that arrive during recovery. */
    ccb_stage[0] = (u8)c;
    ccb_nstage = second != 1;
    return second != 1 ? KBC_CCB_AMBIGUOUS : c;
}

/* A failed burst can leave output behind the bytes already staged.
   Account for it in the same order before reopening the keyboard. With
   staging exhausted, a requested 20h reply may still be in the controller.
   Read it anyway and drop it: after AE it would reach the keyboard owner
   as a scan. Losing a scan in that window is the lesser fault. */
static void kbc_drain_reply(void)
{
    unsigned i;
    for (i = 0; i < 30 * 20; i++) {
        u32 flags = irq_save();
        u8 st = inb(KBC_STAT), b = 0;

        if (st & ST_OBF) b = inb(KBC_DATA);
        irq_restore(flags);
        if (st & ST_OBF) {
            if (st & ST_AUX) other(st, b);
            else if (ccb_stage_room()) ccb_stage[ccb_nstage++] = b;
            else if (kbc_lost < 0xFFFFU) kbc_lost++;
        }
        plat_udelay(50);
    }
}

static void kbc_preserve_staged_scans(void)
{
    int i;

    /* When the bursts disagree, only bytes outside the CCB bit layout
       can be attributed. Without any plausible reply, even a reserved
       value may be a malformed response and is left out of replay. */
    for (i = 0; i < ccb_nstage; i++)
        if (!(ccb_stage[i] & CCB_RESERVED)) break;
    if (i == ccb_nstage) return;
    for (i = 0; i < ccb_nstage; i++)
        if (ccb_stage[i] & CCB_RESERVED) other(0, ccb_stage[i]);
}

static int kbc_enable_keyboard(u8 *drain_reply, int recover)
{
    int tries, result = KBC_FAILED;

    for (tries = 0; tries < 2; tries++) {
        int ready = !kbc_wait_in();
        if (drain_reply && *drain_reply) {
            /* A 20h still in IBF can produce output after the first drain. */
            kbc_drain_reply();
            if (ready) *drain_reply = 0;
            else if (tries == 1 && !(inb(KBC_STAT) & ST_IBF)) {
                kbc_drain_reply();
                *drain_reply = 0;
                ready = 1;
            }
        }
        if (ready && (!drain_reply || !*drain_reply)) {
            outb(KBC_STAT, 0xAE);
            if (!kbc_wait_in()) {
                result = 0;
                break;
            }
        }
    }
    if (result && (!drain_reply || !*drain_reply) && !(inb(KBC_STAT) & ST_IBF)) {
        outb(KBC_STAT, 0xAE);
        if (!kbc_wait_in()) result = 0;
    }
    /* DOS handoff can spend one more wait completing the close. */
    if (result && recover && (!drain_reply || !*drain_reply) &&
        !kbc_cmd(0xAE) && !kbc_wait_in()) result = 0;
    if (result)
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "kbc: cannot enable keyboard interface\n"));
    return result;
}

static int kbc_reopen_keyboard(int drain_reply, int recover)
{
    reopen_pending = 1;
    if (drain_reply) reopen_drain = 1;
    if (kbc_enable_keyboard(&reopen_drain, recover)) return KBC_CLOSE_FAILED;
    kbc_preserve_staged_scans();
    kbc_kbd_restore();
    return 0;
}

/* The command byte stays owed, but the keyboard may run again. Bytes saved
   in the transaction go back now, ahead of any live scan: replayed after
   the rollback, a saved make would follow its own live break. A 20h reply
   still owed is drained first, as in kbc_reopen_keyboard. */
static void kbc_reopen_early(void)
{
    if (kbc_enable_keyboard(&reopen_drain, 0)) return;
    kbc_preserve_staged_scans();
    kbc_kbd_replay();
}

void kbc_kbd_forget(void)
{
    kbd_full = 0;
    kbd_nsave = 0;
}

#ifdef RDCH_DOS_RESIDENT
/* An intervening owner invalidated the command byte and staged input. */
void kbc_retire_transaction(void)
{
    kbc_kbd_forget();
    ccb_nstage = 0;
    kbc_release_transaction();
}
#endif

/* Spend one budget across both IBF waits and every reply slot, in 2 us units. */
static int kbc_wait_in_budget(unsigned *left)
{
    while (*left && (inb(KBC_STAT) & ST_IBF)) {
        --*left;
        plat_udelay(2);
    }
    return *left ? 0 : -1;
}

/* Ordinary input goes back through its source route while the command
   owner waits for control bytes. */
static int kbc_wait_ack(unsigned *left)
{
#ifdef RDCH_DOS_RESIDENT
    int held = -1;
#endif
    while (*left) {
        u8 status, byte;
        unsigned ticks = *left < 25 ? *left : 25;

        *left -= ticks;
        if (kbc_output(&status, &byte)) {
#ifdef RDCH_DOS_RESIDENT
            if ((status & ST_AUX) && held >= 0) {
                other(status, (u8)held);
                held = -1;
            }
#endif
            if ((status & ST_AUX) && (byte == 0xFA || byte == 0xFE || byte == 0xFC)) {
#ifdef RDCH_DOS_RESIDENT
                /* A following AUX byte proves this was not the final reply.
                   Hold it until then, so a truncated report cannot move. */
                if (kbc_aux_frame_pending && kbc_aux_frame_pending()) {
                    held = byte;
                    continue;
                }
#endif
                return byte;
            }
            other(status, byte);
        }
        if (kbd_full) break;
        plat_udelay(ticks * 2);
    }
#ifdef RDCH_DOS_RESIDENT
    if (kbc_aux_frame_pending && kbc_aux_frame_pending() && !kbd_full)
        return KBC_ACK_PARTIAL;
#endif
    return -1;
}

/* a command to the aux device; 0 when acknowledged (FAh), sent up to 'sends' times while it
   answers FEh */
static int aux_send(u8 c, int sends)
{
    int r, tries;
    unsigned left = 30000 / 2;
#ifdef RDCH_DOS_RESIDENT
    int retried_partial = 0;
#endif
    for (tries = 0; tries < sends && left && !kbd_full; tries++) {
        if (kbc_wait_in_budget(&left)) return -1;
        outb(KBC_STAT, 0xD4);
        if (kbc_wait_in_budget(&left)) return -1;
#ifdef RDCH_DOS_RESIDENT
        if (kbc_aux_frame_pending) {
            u8 status, byte;

            /* The device can already have started a report before D4.
               Move any visible prefix through the decoder before writing
               the command. The ACK wait carries the rest of that frame. */
            while (left && !kbd_full && kbc_output(&status, &byte)) {
                --left;
                other(status, byte);
            }
            if (!left || kbd_full) return -1;
        }
#endif
        outb(KBC_DATA, c);
        r = kbc_wait_ack(&left);
#ifdef PKG_HID
        hid_diag_controller(HID_PS2_DIAG, 2, r < 0 ? RDCH_UNKNOWN : (u32)r);
#endif
        if (r == 0xFA) return 0;
#ifdef RDCH_DOS_RESIDENT
        if (r == KBC_ACK_PARTIAL) {
            dos_aux_drop_frame();
            if (retried_partial) return -1;
            retried_partial = 1;
            left = 30000 / 2;
            continue;
        }
#endif
        if (r != 0xFE) return -1;
    }
    return -1;
}

int aux_cmd(u8 c)
{
    return aux_send(c, 3);
}

/* The register access of a Sentelic pad is made of refused bytes. */
static int aux_cmd_once(u8 c)
{
    return aux_send(c, 1);
}

int aux_read(u32 ms)
{
    return kbc_read(1, ms);
}

/* Restore the saved byte after a failed setup. A busy controller may recover
   after the first write times out. The keyboard and queued bytes still go back. */
static int kbc_rollback(u8 ccb)
{
    if (kbc_write(0x60, ccb) && kbc_write(0x60, ccb))
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "kbc: cannot restore command byte\n"));
    return kbc_reopen_keyboard(0, 0);
}

static int kbc_restore_owned(void)
{
    rollback_pending = 1;
    if (kbc_write(0x60, transaction_ccb) && kbc_write(0x60, transaction_ccb)) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "kbc: cannot restore command byte\n"));
        return KBC_FAILED;
    }
    return kbc_reopen_keyboard(0, 0);
}

/* A failed begin or close left the keyboard closed or the command byte
   owed; kbc_retry_rollback completes it. */
int kbc_cleanup_owed(void)
{
    return rollback_pending || reopen_pending;
}

int kbc_retry_rollback(void)
{
    if (rollback_pending) return kbc_restore_owned();
    if (reopen_pending) return kbc_reopen_keyboard(0, 0);
    return transaction_active ? KBC_FAILED : 0;
}

/* Close the open transaction with a caller-chosen command byte. On failure
   the write and keyboard reopen stay owed to kbc_retry_rollback, and the
   keyboard is reopened now if the controller allows it. */
int kbc_close_route(u8 target)
{
    if (!transaction_active) return KBC_FAILED;
    transaction_ccb = target;
    transaction_ccb_valid = 1;
    if (!kbc_restore_owned()) return 0;
    if (rollback_pending) kbc_reopen_early();
    return KBC_CLOSE_FAILED;
}

void kbc_restore_ccb(u8 ccb)
{
    if (transaction_active && transaction_ccb_valid && ccb == transaction_ccb)
        (void)kbc_restore_owned();
    else
        kbc_rollback(ccb);
}

#ifdef S4_STATIC
/* Close even when both writes fail. The caller retains the aux snapshot
   until both operations complete. */
int s4_kbc_restore_ccb(u8 ccb)
{
    int write_failed = kbc_write(0x60, ccb) && kbc_write(0x60, ccb);
    int close = kbc_reopen_keyboard(0, 0);

    return close ? KBC_CLOSE_FAILED : write_failed ? KBC_FAILED : 0;
}
#endif

/* keyboard interface off, the command byte read, aux interrupt off and aux clock on;
   Return a negative setup outcome if the command byte cannot be used. */
static int kbc_begin_route(u8 *ccb, int check_foreign)
{
    int c, requested = 0;
    /* Only a rollback already requested by the old owner can be retried
       here. An open command or failed commit still belongs to its caller. */
    if ((rollback_pending || reopen_pending) && kbc_retry_rollback()) return KBC_CLOSE_FAILED;
    if (transaction_active) return KBC_FAILED;
    if (!++transaction_serial) ++transaction_serial;
    transaction_active = transaction_serial;
#ifndef RDCH_DOS_RESIDENT
    (void)check_foreign;
#endif
    kbd_nsave = ccb_nstage = 0;
    if (kbc_cmd(0xAD)) {
        transaction_active = 0;
        return KBC_FAILED;
    }
    if (kbc_no_capture) {
        u8 st;

        /* 2 ms for a byte already on the wire. One that came is its interrupt's: with
           it in the buffer no answer of the device could arrive, so the caller is
           refused and may ask again with interrupts on. */
        c = KBC_FAILED;
        if (kbc_wait_in()) goto restore_keyboard;     /* ADh not taken */
        plat_udelay(2000);
        kbc_flush();
        st = inb(KBC_STAT);
        if ((st & ST_IBF) || (st & (ST_OBF | ST_AUX)) == ST_OBF) goto restore_keyboard;
        c = kbc_host_ccb;
    } else {
        kbc_flush();
        c = kbc_ccb_reply(&requested);
    }
    if (c < 0) goto restore_keyboard;
#ifdef S4_STATIC
    s4_save_aux((u8)c);
#endif
#ifdef RDCH_DOS_RESIDENT
    if (check_foreign && (c & (CCB_AINT | CCB_ADIS)) == CCB_AINT) {
        if (kbc_reopen_keyboard(0, 0)) return KBC_CLOSE_FAILED;
        return KBC_FOREIGN_ROUTE;
    }
#endif
    transaction_ccb = (u8)c;
    transaction_ccb_valid = 1;
    if (kbc_write(0x60, (u8)(c & ~(CCB_AINT | CCB_ADIS))) || kbc_cmd(0xA8)) {
        if (kbc_restore_owned()) {
            /* Let the keyboard run if possible while AUX rollback is still owed. */
            kbc_reopen_early();
            return KBC_CLOSE_FAILED;
        }
        return KBC_FAILED;
    }
    *ccb = transaction_ccb;
    return 0;

restore_keyboard:
    if (kbc_reopen_keyboard(requested, 0)) return KBC_CLOSE_FAILED;
#ifdef S4_STATIC
    /* The callers begin again at once. A key that came with the opening has
       its interrupt on the way to VKD, so it is not the time. */
    if (c == KBC_CCB_AMBIGUOUS && (inb(KBC_STAT) & 0x21) == 1) return KBC_FAILED;
#endif
    return c;
}

int kbc_begin(u8 *ccb)
{
    int result = kbc_begin_route(ccb, 0);
#ifdef PKG_HID
    if (!result) hid_diag_controller(HID_PS2_DIAG, 1, inb(KBC_STAT));
#endif
    return result;
}

wh_s32 wh_ps2_begin_transaction(wh_u32 port, wh_u8 purpose, wh_u32 *transaction)
{
    u8 ccb;

    if (port != WH_PS2_AUX_PORT || purpose != 0) return WH_DENIED;
    if (transaction_active) return WH_BUSY;
    if (kbc_begin(&ccb)) return WH_IO;
    *transaction = transaction_active;
    return WH_OK;
}

#ifdef RDCH_DOS_RESIDENT
int kbc_begin_unclaimed(u8 *ccb)
{
    return kbc_begin_route(ccb, 1);
}
#endif

static int kbc_write_aux_ccb(u8 ccb, int aux_int)
{
    ccb &= (u8)~(CCB_AINT | CCB_ADIS);
    if (aux_int) ccb |= CCB_AINT;
    return kbc_write(0x60, ccb);
}

/* Leave the transaction open on a failed write for the caller's rollback. */
int kbc_end_checked(u8 ccb, int aux_int)
{
    /* with no write of the command byte, an aux interrupt it lacks cannot be given */
    if (kbc_no_capture && aux_int && !(kbc_host_ccb & CCB_AINT)) return KBC_FAILED;
    if (kbc_write_aux_ccb(ccb, aux_int)) return KBC_FAILED;
    return kbc_reopen_keyboard(0, 0);
}

wh_s32 wh_ps2_end_transaction(wh_u32 transaction, wh_u8 disposition)
{
    if (!transaction || transaction != transaction_active) return WH_IO;
    if (disposition == WH_PS2_RESTORE_CCB)
        return kbc_restore_owned() ? WH_TIMEOUT : WH_OK;
    if (disposition > WH_PS2_ENABLE_AUX_IRQ) return WH_IO;
    return kbc_end_checked(transaction_ccb, disposition) ? WH_TIMEOUT : WH_OK;
}

static int kbc_close(u8 ccb, int aux_int, int recover)
{
    if (kbc_write_aux_ccb(ccb, aux_int) && kbc_write_aux_ccb(ccb, aux_int))
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "kbc: cannot write auxiliary command byte\n"));
    return kbc_reopen_keyboard(0, recover);
}

void kbc_end(u8 ccb, int aux_int)
{
    kbc_close(ccb, aux_int, 0);
}

int kbc_end_handoff(u8 ccb, int aux_int)
{
    return kbc_close(ccb, aux_int, 1);
}

const struct ps2io kbc_io = { aux_cmd, aux_read, aux_cmd_once };
