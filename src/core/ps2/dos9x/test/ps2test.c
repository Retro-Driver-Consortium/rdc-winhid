/* ps2test.c - host harness: ps2tp.c and ptp.c against models of a Synaptics (absolute mode,
   W, AGM, clickpad, pass-through TrackPoint), the Synaptics 7.4 of the HP Mini 5103 (two
   buttons of its own below the pad), an ELAN v4 and ALPS v2 PS/2 touchpads */
#include "tp.h"
#ifdef PKG_HID
#include "hidlog.h"
#include "vxddiag.h"

static struct rdch_evidence evidence;
static int kbc_log_enabled, kbc_log_lines, kbc_diag_records;

const struct rdch_log_head *hid_log_head(void) { return NULL; }
int rdch_log_allows(const struct rdch_log_head *head, rdch_u32 level) { (void)head; (void)level; return kbc_log_enabled; }
void hid_log_emit(const char *line, int length) { (void)line; (void)length; kbc_log_lines++; }
struct rdch_evidence *hid_diag_probe(unsigned fn) { (void)fn; return &evidence; }
void hid_diag_query(unsigned fn, unsigned op, unsigned addr, const u8 *data, unsigned len)
{
    (void)fn; (void)op; (void)addr; (void)data; (void)len;
}
static unsigned pass_rows, pass_outcome, pass_reason;
static u8 pass_id[2];

void hid_snap_ps2_passthrough(unsigned outcome, unsigned reason, const u8 *identity)
{
    pass_reason = reason;
    ++pass_rows;
    pass_outcome = outcome;
    memset(pass_id, 0, sizeof(pass_id));
    if (identity) memcpy(pass_id, identity, sizeof(pass_id));
}

static unsigned report_count;
static u8 report_bytes[6];

void hid_diag_report(unsigned fn, const u8 *data, unsigned len)
{
    unsigned i;

    (void)fn;
    report_count++;
    for (i = 0; i < len && i < sizeof(report_bytes); ++i)
        report_bytes[i] = data[i];
}
int hid_diag_refuse(unsigned fn, unsigned step, unsigned reason, u32 status,
                    u32 detail, u32 detail2, u32 flags, u32 waited, u32 limit)
{
    (void)fn; (void)step; (void)reason; (void)status; (void)detail;
    (void)detail2; (void)flags; (void)waited; (void)limit;
    return 0;
}
#endif

#if defined(PKG_HID) || defined(TEST_KBC)
#include "../../../engine/dos9x/ptp.c"
#ifndef PS2_TRACE_H
#define TEST_PACKET_PAUSE
#ifdef WIN9X                        /* RDCHID.VXD: the pause rule without the watch */
void hid_status_stick_activity(unsigned fn) { (void)fn; }
void hid_status_pad_activity(unsigned fn, int touching) { (void)fn; (void)touching; }
#else
#define TEST_SELF_RESET
#define S4_STATIC                   /* the watch of RDCHID.386 */
#endif
#endif
#include "../ps2tp.c"
#undef S4_STATIC
#else
#include "../../../core/ptp.c"
#include "../../../core/ps2tp.c"
#endif

#if defined(PKG_HID) || defined(TEST_KBC)
struct kbc_fixture {
    unsigned count;
    u8 bytes[40];
    unsigned aux_mask;
};

static const struct kbc_fixture *kbc_sequence;
static unsigned kbc_requests, kbc_pos, kbc_count, kbc_writes, kbc_aux_enables;
static u32 kbc_next_byte, kbc_busy_until, kbc_busy_for, kbc_ae_busy_for;
static u32 kbc_stall_after_write, kbc_d4_stall;
static int kbc_late_slot = -1;
static unsigned kbc_fixtures = 2;
static u8 kbc_written_byte;
static unsigned kbc_aux_count, kbc_reenables;
static int kbc_disabled, kbc_burst_now;
static int kbc_ack_test;
static unsigned kbc_returned_count;
static u8 kbc_returned[40];

static u8 inb(unsigned port)
{
    if (port == 0x64) {
        u8 status = now_us < kbc_busy_until ? 2 : 0;
        if (kbc_pos < kbc_count && now_us >= kbc_next_byte) {
            status |= 1;
            if (kbc_pos < sizeof(unsigned) * 8 &&
                (kbc_sequence[kbc_requests - 1].aux_mask & (1U << kbc_pos)))
                status |= 0x20;
        }
        return status;
    }
    kbc_next_byte = now_us + (kbc_burst_now ? 0 : 500);
    if (kbc_requests == 2 && (int)kbc_pos == kbc_late_slot)
        kbc_next_byte += 5000;
    return kbc_sequence[kbc_requests - 1].bytes[kbc_pos++];
}

static void outb(unsigned port, u8 byte)
{
    if (port == 0x60) {
        kbc_writes++;
        kbc_written_byte = byte;
        if (kbc_stall_after_write) kbc_busy_until = now_us + kbc_stall_after_write;
        if (kbc_ack_test && kbc_requests < 3) {
            kbc_count = kbc_sequence[kbc_requests].count;
            kbc_pos = 0;
            kbc_next_byte = now_us;
            kbc_requests++;
        }
    } else if (byte == 0xD4) {
        if (kbc_d4_stall) kbc_busy_until = now_us + kbc_d4_stall;
    } else if (byte == 0xAD) {
        kbc_disabled = 1;
    } else if (byte == 0xAE) {
        CHECK(kbc_pos == kbc_count || kbc_count > 32, "reply drained before keyboard enable");
        kbc_disabled = 0;
        if (++kbc_reenables == 1 && kbc_ae_busy_for)
            kbc_busy_until = now_us + kbc_ae_busy_for;
    } else if (byte == 0xA8) {
        kbc_aux_enables++;
    } else if (byte == 0x20) {
        CHECK(kbc_disabled && kbc_requests < kbc_fixtures, "20h while keyboard is disabled");
        kbc_count = kbc_requests < kbc_fixtures ? kbc_sequence[kbc_requests].count : 0;
        kbc_requests++;
        kbc_pos = 0;
        kbc_next_byte = now_us;
        if (kbc_requests == 1 && kbc_busy_for) kbc_busy_until = now_us + kbc_busy_for;
    }
}

#ifdef PKG_HID
void hid_diag_controller(unsigned fn, unsigned reg, u32 value)
{
    (void)fn; (void)reg; (void)value;
    kbc_diag_records++;
}
#endif

#include "../kbc.c"

static void kbc_collect_aux(u8 byte)
{
    CHECK(byte == 0xA5, "aux output is routed intact");
    kbc_aux_count++;
}

static void kbc_collect_keys(const u8 *bytes, int count)
{
    CHECK(count <= (int)sizeof(kbc_returned), "keyboard replay count is bounded");
    if (count <= (int)sizeof(kbc_returned)) memcpy(kbc_returned, bytes, count);
    kbc_returned_count = count;
}

static void test_kbc_ack(void)
{
    static const struct kbc_fixture late[] = {
        {3, {0x12, 0xA5, 0xFE}, 6}, {1, {0xFA}, 1}, {0, {0}, 0}
    };
    static const struct kbc_fixture refused[] = {
        {2, {0xA5, 0xFC}, 3}, {1, {0xFA}, 1}, {0, {0}, 0}
    };
    static const struct kbc_fixture silent[] = {
        {1, {0xFE}, 1}, {0, {0}, 0}, {0, {0}, 0}
    };
    u32 saved_time = now_us;

    kbc_ack_test = 1;
    kbc_kbd_sink = kbc_collect_keys;
    kbc_stray = kbc_collect_aux;
    kbc_aux_count = kbc_count = kbc_requests = 0;
    kbc_sequence = late;
    CHECK(!aux_cmd(0xF5) && kbc_requests == 2 && kbc_aux_count == 1,
          "D-PS-51 ordinary AUX data precedes a resend and final ACK");
    kbc_kbd_restore();
    CHECK(kbc_returned_count == 1 && kbc_returned[0] == 0x12,
          "D-PS-51 preserve foreign keyboard input during command ACK");

    kbc_aux_count = kbc_count = kbc_requests = 0;
    kbc_sequence = refused;
    CHECK(aux_cmd(0xF5) && kbc_requests == 1 && kbc_aux_count == 1,
          "D-PS-51 terminal FC stops the transaction");

    kbc_count = kbc_requests = 0;
    kbc_sequence = silent;
    now_us = 0;
    CHECK(aux_cmd(0xF5) && kbc_requests == 2 && now_us <= 30000,
          "D-PS-51 resend shares the original 30 ms reply budget");
    {
        static const struct kbc_fixture resend[] = {
            {1, {0xFE}, 1}, {1, {0xFE}, 1}, {1, {0xFA}, 1}
        };
        now_us = 0;
        kbc_count = kbc_requests = 0;
        kbc_sequence = resend;
        kbc_busy_until = kbc_stall_after_write = kbc_d4_stall = 9000;
        CHECK(aux_cmd(0xF5) && kbc_requests == 1 && now_us <= 30000,
              "D-PS-51 both IBF waits and FE consume a single 30 ms command budget");
        kbc_busy_until = kbc_stall_after_write = kbc_d4_stall = 0;
    }
    kbc_ack_test = 0;
    kbc_kbd_sink = NULL;
    kbc_stray = NULL;
    now_us = saved_time;
}

static void test_kbc_source_sample(void)
{
    static const struct kbc_fixture sequence = {3, {0x12, 0xA5, 0x24}, 2};
    u32 saved_time = now_us;
    u8 byte = 0xFF;
    unsigned i;

    kbc_sequence = &sequence;
    kbc_requests = 1;
    kbc_pos = 0;
    kbc_count = sequence.count;
    kbc_next_byte = now_us;
    kbc_kbd_sink = kbc_collect_keys;
    CHECK(wh_ps2_read_aux(1, &byte) == WH_IDLE && byte == 0xFF && kbc_pos == 0,
          "D-PS-50 an AUX-only sample leaves a keyboard byte in the controller");
    CHECK(kbc_read(1, 2) == 0xA5 && kbc_read(1, 2) < 0,
          "D-PS-50 serial sampling takes only the auxiliary byte");
    kbc_kbd_restore();
    CHECK(kbc_returned_count == 2 && kbc_returned[0] == 0x12 && kbc_returned[1] == 0x24,
          "D-PS-50 foreign bytes retain their controller order");
    for (i = 0; i <= sizeof(kbd_save); i++) other(0, (u8)i);
    CHECK(wh_ps2_preserve_foreign_input(1) == WH_FULL && kbd_nsave == sizeof(kbd_save),
          "D-PS-50 a saturated foreign queue reports full");
    kbc_kbd_forget();
    {
        static const struct kbc_fixture release[] = {
            {1, {0x9E}, 0}, {1, {0x9E}, 0}, {1, {0xFA}, 1}
        };
        unsigned j;

        kbc_sequence = release;
        kbc_requests = kbc_count = kbc_ack_test = 1;
        kbc_pos = 0;
        kbc_next_byte = now_us;
        for (j = 0; j < sizeof(kbd_save); ++j) other(0, (u8)j);
        CHECK(kbc_read(1, 2) < 0 && !kbc_pos,
              "D-PS-50 AUX reply must leave the first unsavable keyboard break pending");
        kbd_full = 0;
        CHECK(aux_cmd(0xF5) && kbc_requests == 2 && !kbc_pos,
              "D-PS-51 ACK wait must leave the first unsavable keyboard break pending");
        kbc_ack_test = 0;
    }
    kbc_kbd_forget();
    kbc_kbd_sink = NULL;
    kbc_count = 0;
    now_us = saved_time;
}

static void test_kbc_command_byte(void)
{
    static const struct {
        const char *name;
        struct kbc_fixture sequence[2];
        int result;
        unsigned keys;
        unsigned aux;
        unsigned requests;
        unsigned second_keys;
    } cases[] = {
        { "in-flight scan", {{2, {0x12, 0x32}}, {1, {0x32}}}, 0, 1 },
        { "reserved bit 3", {{1, {0x3A}}, {1, {0x3A}}}, -2, 0 },
        { "reserved bit 7", {{1, {0xB2}}, {1, {0xB2}}}, -2, 0 },
        { "two in-flight scans", {{3, {0x12, 0x24, 0x32}}, {1, {0x32}}}, 0, 2 },
        { "no reply", {{0, {0}}, {0, {0}}}, -1, 0 },
        { "unconfirmed candidate", {{1, {0x32}}, {0, {0}}}, -2, 0 },
        { "conflicting candidates", {{1, {0x12}}, {1, {0x32}}}, -2, 0 },
        { "interleaved aux", {{2, {0xA5, 0x32}, 1}, {2, {0xA5, 0x32}, 1}}, 0, 0, 2 },
        { "D-PS-52 AUX before and after the matching CCB",
          {{3, {0x32, 0xA5, 0xA5}, 6}, {2, {0xA5, 0x32}, 1}}, 0, 0, 3, 2 },
        { "D-PS-52 extra confirmation output", {{2, {0x2A, 0x32}}, {4, {0x12, 0xAA, 0xA5, 0x32}, 4}},
          -2, 1, 1, 2, 2 },
        { "maximum initial prefix",
          {{9, {0x12, 0x24, 0x12, 0x24, 0x12, 0x24, 0x12, 0xAA, 0x32}},
           {1, {0x32}}}, 0, 8 },
        { "overlong initial burst",
          {{11, {0x92, 0xA4, 0x92, 0xA4, 0x92, 0xA4, 0x92, 0xA4, 0x92, 0xAA, 0x32}},
           {0, {0}}}, -2, 10, 0, 1 }
    };
    static const u32 busy_periods[] = { 220000, 350000, 500000 };
    unsigned i;
    u32 start_us = now_us;
    int before = fails;

    kbc_kbd_sink = kbc_collect_keys;
    kbc_stray = kbc_collect_aux;
    for (i = 0; i < ARRAY_SIZE(cases); i++) {
        u8 saved = 0xFF;
        int result;

        now_us = 0;
        kbc_sequence = cases[i].sequence;
        kbc_requests = kbc_pos = kbc_count = kbc_writes = kbc_aux_enables = 0;
        kbc_returned_count = kbc_aux_count = 0;
#ifdef PKG_HID
        kbc_log_enabled = 1;
        kbc_log_lines = kbc_diag_records = 0;
#endif
        result = kbc_begin(&saved);
#ifdef PKG_HID
        kbc_log_enabled = 0;
        CHECK(kbc_log_lines == 0 && (!result || kbc_diag_records == 0),
              "%s: declined command-byte setup emits no log or diagnostic record", cases[i].name);
#endif
        CHECK(result == cases[i].result, "%s: setup outcome", cases[i].name);
        CHECK(kbc_requests == (cases[i].requests ? cases[i].requests : 2),
              "%s: command-byte request count", cases[i].name);
        if (!cases[i].result) {
            CHECK(saved == 0x32 && kbc_writes == 1 && kbc_aux_enables == 1,
                  "%s: confirmed reply programs the controller", cases[i].name);
        } else {
            CHECK(saved == 0xFF && !kbc_writes && !kbc_aux_enables && !kbc_disabled,
                  "%s: declined setup leaves command byte untouched", cases[i].name);
        }
        CHECK(kbc_pos == kbc_count && kbc_aux_count == cases[i].aux,
              "%s: all reply output consumed and aux routed", cases[i].name);
        if (!result) kbc_end(saved, 1);
        CHECK(kbc_returned_count == cases[i].keys + cases[i].second_keys &&
              !memcmp(kbc_returned, cases[i].sequence[0].bytes, cases[i].keys) &&
              !memcmp(kbc_returned + cases[i].keys, cases[i].sequence[1].bytes, cases[i].second_keys),
              "%s: replay only the keyboard prefix in order", cases[i].name);
#ifdef PKG_HID
        CHECK(!kbc_command_active(), "%s: controller transaction released", cases[i].name);
#endif
    }
    {
        static const struct kbc_fixture pending[] = {
            {33, {0}, 0}, {1, {0x32}, 0}
        };
        u8 saved = 0xFF;

        now_us = 0;
        kbc_sequence = pending;
        kbc_requests = 1;
        kbc_count = pending[0].count;
        kbc_pos = 0;
        kbc_next_byte = 0;
        kbc_burst_now = 1;
        /* Fill the entire prefix before 20h. The next burst is inadmissible. */
        CHECK(kbc_begin(&saved) == KBC_CCB_AMBIGUOUS && kbc_requests == 1 &&
              saved == 0xFF && !kbc_disabled && kbc_pos == 32 && kbc_returned_count == 32,
              "D-PS-52 full prefix declines before requesting a command byte");
        kbc_count = kbc_burst_now = 0;
    }
    {
        /* Saved scans leave one or two staging slots. A scan ahead of a
           requested reply takes the last one; the reply must be read and
           dropped, never left for the keyboard owner after AE. */
        static struct kbc_fixture exhausted[2][3];
        unsigned k, j;

        for (k = 0; k < 2; k++) {
            unsigned prefix = 31 - k;
            u8 saved = 0xFF;
            int leaked = 0;

            exhausted[k][0].count = prefix;
            for (j = 0; j < prefix; j++) exhausted[k][0].bytes[j] = (u8)(0x80 + j);
            if (k) {
                exhausted[k][1].count = 1;
                exhausted[k][1].bytes[0] = 0x32;
            }
            exhausted[k][1 + k].count = 2;
            exhausted[k][1 + k].bytes[0] = 0xAA;
            exhausted[k][1 + k].bytes[1] = 0x32;
            now_us = 0;
            kbc_sequence = exhausted[k];
            kbc_fixtures = 3;
            kbc_requests = 1;
            kbc_count = prefix;
            kbc_pos = kbc_writes = kbc_aux_enables = kbc_reenables = 0;
            kbc_returned_count = 0;
            kbc_next_byte = 0;
            kbc_burst_now = 1;
            kbc_lost = 0;
            CHECK(kbc_begin(&saved) == KBC_CCB_AMBIGUOUS && saved == 0xFF &&
                  kbc_requests == 2 + k && !kbc_writes && !kbc_disabled &&
                  !kbc_command_active(),
                  "D-PS-52 staging exhausted after request %u declines and reopens", k + 1);
            CHECK(kbc_pos == kbc_count && kbc_lost == 1,
                  "D-PS-52 request %u reply is consumed and counted before AE", k + 1);
            for (j = 0; j < kbc_returned_count && j < sizeof(kbc_returned); j++)
                leaked |= kbc_returned[j] == 0x32;
            CHECK(!leaked && kbc_returned_count == prefix + k &&
                  kbc_returned[0] == 0x80 && kbc_returned[prefix - 1] == (u8)(0x80 + prefix - 1) &&
                  (!k || kbc_returned[prefix] == 0xAA),
                  "D-PS-52 request %u replays saved scans and never the reply", k + 1);
        }
        kbc_fixtures = 2;
        kbc_count = kbc_burst_now = 0;
    }
    {
        static const struct kbc_fixture ambiguity[][2] = {
            {{1, {0x32}}, {2, {0xAA, 0x22}}},
            {{2, {0x32, 0xAA}}, {1, {0x32}}},
            {{1, {0x32}}, {2, {0x22, 0xAA}}},
            {{1, {0x32}}, {3, {0x9E, 0x32, 0xAA}}}
        };

        for (i = 0; i < ARRAY_SIZE(ambiguity); i++) {
            u8 saved = 0xFF;

            now_us = 0;
            kbc_sequence = ambiguity[i];
            kbc_requests = kbc_pos = kbc_count = kbc_reenables = 0;
            kbc_writes = kbc_returned_count = 0;
            kbc_late_slot = i == 2 ? 0 : i == 3 ? 1 : -1;
            CHECK(kbc_begin(&saved) == KBC_CCB_AMBIGUOUS && saved == 0xFF &&
                  !kbc_writes && !kbc_disabled && kbc_pos == kbc_count,
                  "D-PS-52 ambiguous read %u declines programming and reopens", i);
            if (i == 3) {
                CHECK(kbc_returned_count == 2 && kbc_returned[0] == 0x9E && kbc_returned[1] == 0xAA,
                      "D-PS-52 a matching noisy confirmation also preserves a later break");
            } else {
                CHECK(kbc_returned_count == 1 && kbc_returned[0] == 0xAA,
                      "D-PS-52 ambiguous read %u preserves the proven break without a CCB replay", i);
            }
        }
        kbc_late_slot = -1;
    }
    kbc_ae_busy_for = 5000;
    for (i = 0; i < ARRAY_SIZE(busy_periods); i++) {
        static const struct kbc_fixture prefix[] = {{2, {0xAA, 0x32}}, {1, {0x32}}};
        u8 saved = 0xFF;

        now_us = 0;
        kbc_sequence = prefix;
        kbc_requests = kbc_pos = kbc_count = kbc_reenables = 0;
        kbc_returned_count = 0;
        /* Block 20h confirmation and at least the first AEh attempt. */
        kbc_busy_for = busy_periods[i];
        kbc_busy_until = 0;
        {
            int expected = i == ARRAY_SIZE(busy_periods) - 1 ?
                           KBC_CLOSE_FAILED : KBC_CCB_AMBIGUOUS;
            CHECK(kbc_begin(&saved) == expected &&
                  saved == 0xFF && kbc_requests == 1, "busy cleanup reports its outcome");
        }
        if (i < ARRAY_SIZE(busy_periods) - 1) {
            CHECK(!kbc_command_active(), "busy cleanup releases the controller transaction");
            CHECK(!kbc_disabled && kbc_reenables == 1 && kbc_returned_count == 1 &&
                  kbc_returned[0] == prefix[0].bytes[0] &&
                  now_us >= kbc_busy_until,
                  "cleanup reopens before replay after a %lu us busy period",
                  (unsigned long)kbc_busy_for);
        } else {
            CHECK(kbc_disabled && !kbc_reenables && !kbc_returned_count &&
                  kbc_command_active() && now_us < 400000,
                  "D-PS-53 busy reopen retains the transaction and saved break");
            now_us = kbc_busy_until;
            CHECK(!kbc_retry_rollback() && !kbc_disabled && !kbc_command_active() &&
                  kbc_reenables == 1 && !kbc_writes && kbc_returned_count == 1 &&
                  kbc_returned[0] == prefix[0].bytes[0],
                  "D-PS-53 foreground retry reopens and replays the saved break");
            CHECK(!kbc_retry_rollback() && kbc_reenables == 1 && kbc_returned_count == 1,
                  "D-PS-53 a completed reopen does not repeat replay");
        }
    }
    kbc_busy_for = kbc_ae_busy_for = 0;
    {
        u8 saved = 0xFF;
        now_us = 0;
        kbc_sequence = cases[6].sequence;
        kbc_requests = kbc_pos = kbc_count = kbc_reenables = 0;
        kbc_busy_until = 0;
        kbc_ae_busy_for = 110000;
        CHECK(kbc_begin(&saved) == -2 && kbc_reenables == 2 &&
              !kbc_disabled && now_us >= kbc_busy_until,
              "cleanup waits for keyboard enable to leave the input buffer");
        kbc_ae_busy_for = 0;
    }
    {
        u8 saved = 0xFF;
        kbc_sequence = cases[0].sequence;
        kbc_requests = kbc_pos = kbc_count = kbc_reenables = kbc_returned_count = 0;
        if (!kbc_begin(&saved)) {
            kbc_stall_after_write = 150000;
            CHECK(!kbc_end_checked(saved, 1) && !kbc_disabled &&
                  kbc_reenables == 1 && kbc_returned_count == 1,
                  "closing setup retries keyboard enable after writing the command byte");
            kbc_stall_after_write = 0;
        } else {
            CHECK(0, "closing setup fixture confirms the command byte");
        }
    }
    {
        u8 saved = 0xFF;
        now_us = 0;
        kbc_sequence = cases[0].sequence;
        kbc_requests = kbc_pos = kbc_count = kbc_reenables = kbc_returned_count = 0;
        kbc_busy_until = 0;
        if (!kbc_begin(&saved)) {
            kbc_stall_after_write = 200000;
            kbc_end(saved, 1);
            kbc_stall_after_write = 0;
            CHECK(!kbc_disabled && kbc_reenables == 1 && kbc_returned_count == 1,
                  "closing setup reopens when IBF clears at the deadline");
        } else {
            CHECK(0, "deadline fixture confirms the command byte");
        }
    }
    {
        u8 saved = 0xFF;

        now_us = 0;
        kbc_sequence = cases[0].sequence;
        kbc_requests = kbc_pos = kbc_count = kbc_reenables = kbc_returned_count = 0;
        kbc_busy_until = 0;
        if (!kbc_begin(&saved)) {
            kbc_stall_after_write = 500000;
            CHECK(kbc_end_checked(saved, 1) && kbc_disabled &&
                  !kbc_returned_count && kbd_nsave == 1,
                  "D-PS-53 checked close retains keyboard replay until rollback");
            kbc_stall_after_write = kbc_busy_until = 0;
            kbc_restore_ccb(saved);
            CHECK(!kbc_disabled && kbc_returned_count == 1 && kbc_returned[0] == 0x12,
                  "D-PS-53 rollback replays the saved prefix once");
        } else {
            CHECK(0, "D-PS-53 fixture confirms the command byte");
        }
    }
    {
        wh_u32 owner = 0, other = 0;

        kbc_sequence = cases[0].sequence;
        kbc_requests = kbc_pos = kbc_count = kbc_reenables = kbc_returned_count = 0;
        CHECK(wh_ps2_begin_transaction(WH_PS2_AUX_PORT, 0, &owner) == WH_OK &&
              owner && wh_ps2_begin_transaction(WH_PS2_AUX_PORT, 0, &other) == WH_BUSY &&
              !other && kbc_requests == 2, "D-PS-53 a second owner cannot borrow AUX");
        CHECK(wh_ps2_end_transaction(owner + 1, WH_PS2_RESTORE_CCB) == WH_IO &&
              kbc_disabled && !kbc_returned_count, "D-PS-53 a stale close cannot release AUX");
        kbc_busy_until = now_us + 500000;
        CHECK(wh_ps2_end_transaction(owner, WH_PS2_RESTORE_CCB) == WH_TIMEOUT &&
              !kbc_returned_count && kbc_disabled && kbd_nsave == 1,
              "D-PS-53 failed rollback retains the owner and the saved prefix");
        kbc_busy_until = 0;
        CHECK(wh_ps2_end_transaction(owner, WH_PS2_RESTORE_CCB) == WH_OK &&
              !kbc_disabled && kbc_returned_count == 1,
              "D-PS-53 only the current owner can close and replay");
    }
    {
        u8 saved = 0xFF;

        now_us = 0;
        kbc_sequence = cases[0].sequence;
        kbc_requests = kbc_pos = kbc_count = kbc_writes = kbc_aux_enables = 0;
        kbc_reenables = kbc_returned_count = 0;
        kbc_busy_until = 0;
        /* IBF blocks A8 and both restore commands, then clears for AE. */
        kbc_stall_after_write = 300001;
        CHECK(kbc_begin(&saved) == KBC_CLOSE_FAILED && saved == 0xFF &&
              kbc_writes == 1 && kbc_written_byte == 0x10 && !kbc_aux_enables &&
              kbc_reenables == 1 && !kbc_disabled && kbc_command_active(),
              "D-PS-53 failed begin retains rollback ownership even after AE");
        kbc_stall_after_write = 0;
        CHECK(!kbc_retry_rollback() && !kbc_command_active() &&
              kbc_writes == 2 && kbc_written_byte == 0x32 &&
              !kbc_disabled && kbc_returned_count == 1 && kbc_returned[0] == 0x12,
              "D-PS-53 retry restores the original CCB and replays the prefix");
    }
    now_us = 0;
    kbc_aux_enables = 0;
    kbc_busy_until = 100000;
    CHECK(kbc_cmd(0xA8) == 0 && now_us == 100000 && kbc_aux_enables == 1,
          "command is sent when IBF clears at 100000 us");
    now_us = 0;
    kbc_aux_enables = 0;
    kbc_busy_until = 100001;
    CHECK(kbc_cmd(0xA8) == KBC_FAILED && now_us == 100000 && !kbc_aux_enables,
          "command is refused when IBF clears at 100001 us");
    kbc_busy_until = 0;
#ifdef RDCH_DOS_RESIDENT
    {
        static const struct kbc_fixture foreign[2] = {
            {3, {0x12, 0xA5, 0x02}, 2}, {1, {0x02}}
        };
        u8 saved = 0xFF;
        kbc_sequence = foreign;
        kbc_requests = kbc_pos = kbc_count = kbc_reenables = 0;
        kbc_returned_count = kbc_aux_count = kbc_writes = kbc_aux_enables = 0;
        CHECK(kbc_begin_unclaimed(&saved) == KBC_FOREIGN_ROUTE &&
              kbc_requests == 2 && kbc_pos == kbc_count &&
              saved == 0xFF && !kbc_disabled && !kbc_writes && !kbc_aux_enables,
              "confirmed foreign route leaves aux configuration untouched");
        CHECK(kbc_returned_count == 1 && kbc_returned[0] == foreign[0].bytes[0] &&
              kbc_aux_count == 1, "foreign preflight replays in-flight output");

        kbc_sequence = cases[8].sequence;
        kbc_requests = kbc_pos = kbc_count = kbc_returned_count = kbc_aux_count = 0;
        CHECK(kbc_begin_unclaimed(&saved) == KBC_CCB_AMBIGUOUS &&
              kbc_requests == 2 && kbc_pos == kbc_count &&
              saved == 0xFF && !kbc_disabled && !kbc_writes && !kbc_aux_enables &&
              !kbc_returned_count && kbc_aux_count == 1,
              "ambiguous foreign preflight drains the issued reply and reopens");
    }
#endif
    kbc_stray = NULL;
    kbc_kbd_sink = NULL;
    now_us = start_us;
    if (fails == before) puts("8042 command byte: ok");
}
#endif

#include "ps2model.h"

static const struct ps2io io_ = { io_cmd, io_read };

static void bytes(const u8 *b, int n)
{
    int i;
    for (i = 0; i < n; i++) { now_us += 100; ps2tp_byte(b[i]); }
}

static void run(u32 ms)
{
    u32 end = now_us + ms * 1000;
    while (now_us < end) { now_us += 1000; ps2tp_tick(); ptp_tick(); }
}

/* ---------------------------------------------------------------- Synaptics packets */
static void syn(int x, int y, int z, int w, int press)
{
    u8 b[6];
    b[0] = (u8)(0x80 | (((w >> 2) & 3) << 4) | (((w >> 1) & 1) << 2));
    b[1] = (u8)((((y >> 8) & 0x0F) << 4) | ((x >> 8) & 0x0F));
    b[2] = (u8)z;
    b[3] = (u8)(0xC0 | (((x >> 12) & 1) << 4) | (((y >> 12) & 1) << 5) | ((w & 1) << 2) | (press ? 1 : 0));
    b[4] = (u8)x;
    b[5] = (u8)y;
    bytes(b, 6);
    run(12);
}

/* advanced gesture mode: the position of the second finger (W 2 packet) */
static void syn_2nd(int x, int y)
{
    u8 b[6];
    int w = 2;
    x >>= 1;
    y >>= 1;
    b[0] = (u8)(0x80 | (((w >> 2) & 3) << 4) | (((w >> 1) & 1) << 2));
    b[1] = (u8)x;
    b[2] = (u8)y;
    b[3] = (u8)(0xC0 | ((w & 1) << 2));
    b[4] = (u8)(((x >> 8) & 0x0F) | (((y >> 8) & 0x0F) << 4));
    b[5] = 0x10;
    bytes(b, 6);
}

/* a pad with buttons of its own: left / right in bytes 1 and 4 alike (no middle button) */
static void syn_btn(int x, int y, int z, int w, int btn)
{
    u8 b[6];
    b[0] = (u8)(0x80 | (((w >> 2) & 3) << 4) | (((w >> 1) & 1) << 2) | (btn & 3));
    b[1] = (u8)((((y >> 8) & 0x0F) << 4) | ((x >> 8) & 0x0F));
    b[2] = (u8)z;
    b[3] = (u8)(0xC0 | (((x >> 12) & 1) << 4) | (((y >> 12) & 1) << 5) | ((w & 1) << 2) | (btn & 3));
    b[4] = (u8)x;
    b[5] = (u8)y;
    bytes(b, 6);
    run(12);
}

static void syn_stick(int dx, int dy, int btn)
{
    u8 b[6];
    int w = 3;
    b[0] = (u8)(0x80 | (((w >> 2) & 3) << 4) | (((w >> 1) & 1) << 2));
    b[1] = (u8)(btn | 0x08 | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0));
    b[2] = 0;
    b[3] = (u8)(0xC0 | ((w & 1) << 2));
    b[4] = (u8)dx;
    b[5] = (u8)dy;
    bytes(b, 6);
    run(12);
}

static void test_synaptics(void)
{
    int i;
    u8 sa;
    model = 1;
    CHECK(ps2tp_probe(&io_, plat_mouse) == 1, "Synaptics not found");
    CHECK(mode == 0xC5, "D-PS-09 modern Synaptics disables hardware gestures");
    CHECK(agm, "advanced gesture mode not set");
    CHECK(ps2tp_kind(&sa) == 1 && sa == 0x2C, "kind / SMBus address %02x", sa);
    CHECK(xmax == 5600 && ymax == 4576, "range %d %d", (int)xmax, (int)ymax);
    printf("synaptics: %d commands, %s\n", n_cmds, ps2tp_name());
    /* one finger to the right: pointer right */
    ev_reset();
    for (i = 0; i < 30; i++) syn(2000 + i * 40, 3000, 60, 6, 0);
    syn(0, 0, 0, 0, 0);
    run(100);
    printf("  move right: dx %d dy %d wheel %d clicks %d\n", ev_dx, ev_dy, ev_dz, ev_clicks[0]);
    CHECK(ev_dx > 50 && abs(ev_dy) < 3 && !ev_dz && !ev_clicks[0], "one-finger move");
    /* one finger up (raw y grows): pointer up */
    ev_reset();
    for (i = 0; i < 30; i++) syn(3000, 2000 + i * 40, 60, 6, 0);
    syn(0, 0, 0, 0, 0);
    run(100);
    CHECK(ev_dy < -50 && abs(ev_dx) < 3, "one-finger move up: dy %d", ev_dy);
    /* two fingers (W 0) down: wheel towards the user (negative) */
    ev_reset();
    for (i = 0; i < 40; i++) syn(3000, 3500 - i * 40, 70, 0, 0);
    syn(0, 0, 0, 0, 0);
    run(100);
    printf("  two-finger scroll down: wheel %d pointer %d %d\n", ev_dz, ev_dx, ev_dy);
    CHECK(ev_dz < -3 && !ev_dx && !ev_dy, "two-finger scroll");
    /* tap: left click; two-finger tap: right click */
    ev_reset();
    syn(3000, 3000, 60, 6, 0); syn(3002, 3000, 60, 6, 0); syn(0, 0, 0, 0, 0);
    run(300);
    CHECK(ev_clicks[0] == 1 && !ev_lastbtn, "tap: clicks %d", ev_clicks[0]);
    /* tap and drag: the button stays down while the finger moves, up when it lifts */
    ev_reset();
    syn(3000, 3000, 60, 6, 0); syn(3002, 3000, 60, 6, 0); syn(0, 0, 0, 0, 0);
    run(50);
    for (i = 0; i < 30; i++) syn(3000 + i * 40, 3000, 60, 6, 0);
    CHECK(ev_btn == 1 && ev_dx > 30, "tap and drag: buttons %d dx %d", ev_btn, ev_dx);
    syn(0, 0, 0, 0, 0);
    run(300);
    CHECK(ev_clicks[0] == 1 && !ev_lastbtn, "drag ends: clicks %d btn %d", ev_clicks[0], ev_lastbtn);
    /* tap and drag at the pace of a hand: the second touch a quarter of a second later */
    ev_reset();
    syn(3000, 3000, 60, 6, 0); syn(3002, 3000, 60, 6, 0); syn(0, 0, 0, 0, 0);
    run(250);
    for (i = 0; i < 30; i++) syn(3000 + i * 40, 3000, 60, 6, 0);
    CHECK(ev_btn == 1 && ev_dx > 30, "slow tap and drag: buttons %d dx %d", ev_btn, ev_dx);
    syn(0, 0, 0, 0, 0);
    run(400);
    CHECK(ev_clicks[0] == 1 && !ev_lastbtn, "slow drag ends: clicks %d btn %d", ev_clicks[0], ev_lastbtn);
    /* double tap: two clicks */
    ev_reset();
    syn(3000, 3000, 60, 6, 0); syn(3002, 3000, 60, 6, 0); syn(0, 0, 0, 0, 0);
    run(50);
    syn(3000, 3000, 60, 6, 0); syn(3002, 3000, 60, 6, 0); syn(0, 0, 0, 0, 0);
    run(300);
    CHECK(ev_clicks[0] == 2 && !ev_lastbtn, "double tap: clicks %d", ev_clicks[0]);
    /* three fingers (W 1) to the right: back (button 4) */
    ev_reset();
    for (i = 0; i < 30; i++) syn(2000 + i * 80, 3000, 70, 1, 0);
    syn(0, 0, 0, 0, 0);
    run(300);
    CHECK(ev_clicks[3] == 1 && !ev_dx, "three-finger swipe: back %d pointer %d", ev_clicks[3], ev_dx);
    ev_reset();
    syn(3000, 3000, 60, 0, 0); syn(3002, 3000, 60, 0, 0); syn(0, 0, 0, 0, 0);
    run(100);
    CHECK(ev_clicks[1] == 1 && !ev_clicks[0], "two-finger tap: right %d left %d", ev_clicks[1], ev_clicks[0]);
    /* clickpad press with one finger: left button held while pressed */
    ev_reset();
    syn(3000, 3000, 80, 6, 0);
    for (i = 0; i < 10; i++) syn(3000, 3000, 90, 6, 1);
    CHECK(ev_btn == 1, "clickpad press: buttons %d", ev_btn);
    syn(3000, 3000, 80, 6, 0); syn(0, 0, 0, 0, 0);
    run(100);
    CHECK(ev_clicks[0] == 1 && !ev_btn, "clickpad release: clicks %d btn %d", ev_clicks[0], ev_btn);
    /* clickpad: the thumb presses the button area at the bottom, another finger drags:
       the left button (not the right one of a two-finger click) */
    ev_reset();
    syn_2nd(3000, 3500); syn(3000, 1500, 80, 0, 0);
    for (i = 0; i < 20; i++) {
        syn_2nd(3000 + i * 40, 3500);
        syn(3000, 1500, 90, 0, 1);
    }
    CHECK(ev_btn == 1 && ev_dx > 30, "clickpad thumb drag: buttons %d dx %d", ev_btn, ev_dx);
    syn(3000, 1500, 80, 0, 0); syn(0, 0, 0, 0, 0);
    run(100);
    CHECK(ev_clicks[0] == 1 && !ev_clicks[1] && !ev_btn, "clickpad thumb drag ends: left %d right %d",
          ev_clicks[0], ev_clicks[1]);
    /* TrackPoint through the pass-through port: motion, middle-button scrolling */
    ev_reset();
    for (i = 0; i < 5; i++) syn_stick(10, 0, 0);
    CHECK(ev_dx == 50, "stick motion %d", ev_dx);
    ev_reset();
    for (i = 0; i < 10; i++) syn_stick(0, -10, 4);
    syn_stick(0, 0, 0);
    CHECK(ev_dz < 0 && !ev_dy && !ev_clicks[2], "stick scroll: wheel %d dy %d middle %d", ev_dz, ev_dy, ev_clicks[2]);
#ifndef PS2_TRACE_H
    ps2tp_noscroll = 1;
    ev_reset();
    for (i = 0; i < 10; i++) syn_stick(0, -10, 4);
    CHECK(!ev_dz && ev_dy == 100 && ev_btn == 4 && ev_clicks[2] == 1,
          "no stick scroll: the held middle button drags, wheel %d dy %d button %d", ev_dz, ev_dy, ev_btn);
    syn_stick(0, 0, 0);
    CHECK(!ev_btn && ev_clicks[2] == 1, "no stick scroll: one middle down and up");
    ps2tp_noscroll = 0;
#endif
    /* resynchronization after a lost byte */
    {
        u8 junk[2] = { 0x12, 0x34 };
        u32 bad0, bad1;
        ps2tp_stats(&bad0);
        bytes(junk, 2);
        ev_reset();
        for (i = 0; i < 10; i++) syn(2000 + i * 40, 3000, 60, 6, 0);
        ps2tp_stats(&bad1);
        CHECK(bad1 > bad0 && ev_dx > 10, "resync: bad %u dx %d", bad1 - bad0, ev_dx);
    }
#ifdef TEST_SELF_RESET
    /* a pad that reset itself: AA 00 after a silence, and nothing after it */
    {
        static const u8 announced[2] = { 0xAA, 0x00 };
        static const u8 packet[6] = { 0xAA, 0x00, 0x00, 0xC0, 0x00, 0x00 };
        u32 bad0, bad1;

        ps2tp_stats(&bad0);
        bytes(announced, 2);
        run(20);
        ps2tp_stats(&bad1);
        CHECK(bad1 - bad0 < 12, "AA 00 without a silence before it is noise: %u", bad1 - bad0);
        run(150);
        bytes(announced, 1);
        run(20);
        ps2tp_stats(&bad1);
        CHECK(bad1 - bad0 < 12, "AA alone is no reset: %u", bad1 - bad0);
        run(150);
        bytes(packet, sizeof(packet));
        run(20);
        ps2tp_stats(&bad0);
        run(20);
        ps2tp_stats(&bad1);
        CHECK(bad1 == bad0, "a report that begins with AA 00 is no reset: %u", bad1 - bad0);
        run(150);
        bytes(announced, 2);
        run(1);
        ps2tp_stats(&bad0);
        run(1);
        ps2tp_stats(&bad1);
        CHECK(bad1 - bad0 >= 12, "a pad that reset itself counts as lost: %u", bad1 - bad0);
        CHECK(ps2tp_probe(&io_, plat_mouse) == 1, "the pad is set up again");
        ps2tp_stats(&bad0);
        run(10);
        ps2tp_stats(&bad1);
        CHECK(bad1 == bad0, "the set-up ends the count: %u", bad1 - bad0);
    }
#endif
#ifdef TEST_PACKET_PAUSE
    {
        {
            /* a packet that pauses is whole; one that lost its end does not
               take the next one with it */
            static const u8 press[6] = { 0x81, 0x00, 0x00, 0xC1, 0x00, 0x00 };
            static const u8 release[6] = { 0x80, 0x00, 0x00, 0xC0, 0x00, 0x00 };
            int cut;

            for (cut = 1; cut < 6; cut++) {
                bytes(press, 6);
                CHECK(ev_btn == 1, "the button goes down: %d", ev_btn);
                bytes(release, cut);
                run(200);
                bytes(release + cut, 6 - cut);
                CHECK(!ev_btn, "a release that pauses after %d bytes arrives: %d", cut, ev_btn);
                bytes(press, 6);
                bytes(press, cut);
                run(100);
                bytes(release, 6);
                CHECK(!ev_btn, "a release behind a packet of %d bytes arrives: %d", cut, ev_btn);
            }
            bytes(press, 6);
            for (cut = 0; cut < 6; cut++) {
                bytes(release + cut, 1);
                run(200);
            }
            CHECK(!ev_btn, "each pause counts by itself: %d", ev_btn);
            {
                /* the fifth byte looks like a first one, without a pause before it */
                static const u8 like[6] = { 0x80, 0x00, 0x00, 0xC0, 0x84, 0x00 };

                bytes(press, 6);
                bytes(like, 2);
                run(200);
                bytes(like + 2, 4);
                CHECK(!ev_btn, "only the byte after the pause is asked: %d", ev_btn);
            }
            /* less than half a second is a pause, half a second is the end */
            bytes(press, 6);
            bytes(release, 3);
            run(498);
            bytes(release + 3, 3);
            CHECK(!ev_btn, "a pause of just under half a second is kept: %d", ev_btn);
            bytes(press, 6);
            bytes(release, 3);
            run(501);
            bytes(release + 3, 3);
            CHECK(ev_btn == 1, "a pause of half a second ends the packet: %d", ev_btn);
            bytes(release, 6);
#ifdef WIN9X
            /* the same for bytes kept back while the pad is set up */
            bytes(press, 6);
            for (cut = 0; cut < 6; cut++) {
                if (cut == 3) now_us += 200000;
                defer_pad_byte(release[cut], OsTimeMs());
            }
            ps2tp_tick();
            CHECK(!ev_btn, "a release that pauses in the queue arrives: %d", ev_btn);
#endif
        }
    }
#endif
    /* again after the BIOS reset it */
    dev_cmd(0xFF);
    mode = 0;
    CHECK(ps2tp_reprogram(&io_) == 1 && mode == 0xC5, "reprogram: mode %02x", mode);
}

/* the HP Mini 5103: Synaptics 7.4, two buttons below the pad (GitHub issue #8: a released
   button stayed down until the finger moved again) */
static void test_hpmini(void)
{
    int i;
    model = 3;
    mode = agm = 0;
    CHECK(ps2tp_probe(&io_, plat_mouse) == 1, "Synaptics 7.4 not found");
    CHECK(mode == 0xC5 && !agm && !syn_clickpad, "mode %02x agm %d clickpad %d", mode, agm, syn_clickpad);
    printf("hp mini 5103: %d commands, %s\n", n_cmds, ps2tp_name());
    /* the left button, no finger on the pad: pressed and released */
    ev_reset();
    for (i = 0; i < 3; i++) syn_btn(0, 0, 0, 0, 1);
    CHECK(ev_btn == 1, "left button alone: buttons %d", ev_btn);
    for (i = 0; i < 3; i++) syn_btn(0, 0, 0, 0, 0);
    CHECK(ev_clicks[0] == 1 && !ev_btn, "left button alone released: clicks %d btn %d", ev_clicks[0], ev_btn);
    run(400);
    CHECK(ev_clicks[0] == 1 && !ev_btn, "left button alone: no tap click after it %d", ev_clicks[0]);
    /* the right button */
    ev_reset();
    for (i = 0; i < 3; i++) syn_btn(0, 0, 0, 0, 2);
    for (i = 0; i < 3; i++) syn_btn(0, 0, 0, 0, 0);
    CHECK(ev_clicks[1] == 1 && !ev_clicks[0] && !ev_btn, "right button alone: right %d left %d btn %d", ev_clicks[1],
          ev_clicks[0], ev_btn);
    /* a finger rests on the pad, the left button is clicked: released while the finger stays */
    ev_reset();
    for (i = 0; i < 5; i++) syn_btn(3000, 3000, 60, 5, 0);
    for (i = 0; i < 5; i++) syn_btn(3000, 3000, 60, 5, 1);
    for (i = 0; i < 5; i++) syn_btn(3000, 3000, 60, 5, 0);
    CHECK(ev_clicks[0] == 1 && !ev_btn, "button, resting finger: clicks %d btn %d", ev_clicks[0], ev_btn);
    syn_btn(0, 0, 0, 0, 0);
    run(400);
    CHECK(ev_clicks[0] == 1 && !ev_clicks[1] && !ev_btn, "button, resting finger: no tap after it %d", ev_clicks[0]);
    /* the left button while two fingers rest on the pad: still the left button */
    ev_reset();
    for (i = 0; i < 3; i++) syn_btn(3000, 3000, 60, 0, 0);
    for (i = 0; i < 3; i++) syn_btn(3000, 3000, 60, 0, 1);
    for (i = 0; i < 3; i++) syn_btn(3000, 3000, 60, 0, 0);
    syn_btn(0, 0, 0, 0, 0);
    run(400);
    CHECK(ev_clicks[0] == 1 && !ev_clicks[1], "left button, two fingers: left %d right %d", ev_clicks[0], ev_clicks[1]);
    /* both buttons */
    ev_reset();
    syn_btn(0, 0, 0, 0, 1); syn_btn(0, 0, 0, 0, 3);
    CHECK(ev_btn == 3, "both buttons: %d", ev_btn);
    syn_btn(0, 0, 0, 0, 1); syn_btn(0, 0, 0, 0, 0);
    CHECK(!ev_btn && ev_clicks[0] == 1 && ev_clicks[1] == 1, "both buttons released: %d", ev_btn);
    /* a tap, and the pointer */
    ev_reset();
    syn_btn(3000, 3000, 60, 5, 0); syn_btn(3002, 3000, 60, 5, 0); syn_btn(0, 0, 0, 0, 0);
    run(400);
    CHECK(ev_clicks[0] == 1 && !ev_btn, "tap: clicks %d", ev_clicks[0]);
    ev_reset();
    for (i = 0; i < 20; i++) syn_btn(2000 + i * 40, 3000, 60, 5, 0);
    syn_btn(0, 0, 0, 0, 0);
    printf("  move right: dx %d dy %d\n", ev_dx, ev_dy);
    CHECK(ev_dx > 50 && !ev_clicks[0], "move: dx %d", ev_dx);
}

/* ---------------------------------------------------------------- ELAN v4 packets */
static void el_head(int id, int x, int ydown, int btn)
{
    int y = 2000 - ydown;
    u8 b[6];
    b[0] = (u8)(0x50 | btn);
    b[1] = (u8)(0x30 | ((x >> 8) & 0x0F));
    b[2] = (u8)x;
    b[3] = (u8)(((id + 1) << 5) | 0x10 | 0x01);
    b[4] = (u8)(0x20 | ((y >> 8) & 0x0F));
    b[5] = (u8)y;
    bytes(b, 6);
    run(10);
}

static void el_motion(int id, int dx, int dydown, int sid, int dx2, int dy2down, int btn)
{
    u8 b[6];
    b[0] = (u8)(((id + 1) << 5) | btn);
    b[1] = (u8)dx;
    b[2] = (u8)-dydown;
    b[3] = (u8)(((sid + 1) << 5) | 0x10 | 0x02);
    b[4] = (u8)dx2;
    b[5] = (u8)-dy2down;
    bytes(b, 6);
    run(10);
}

static void el_status(int mask, int btn)
{
    u8 b[6] = { 0, 0, 0, 0x10, 0, 0 };
    b[0] = (u8)btn;
    b[1] = (u8)mask;
    bytes(b, 6);
    run(10);
}

static void test_elan(void)
{
    int i;
    u8 sa;
    model = 2;
    n_cmds = 0;
    CHECK(ps2tp_probe(&io_, plat_mouse) == 1, "ELAN not found");
    CHECK(ps2tp_kind(&sa) == 2 && el_hw == 4 && el_buttonpad, "ELAN kind %d hw %d", ps2tp_kind(NULL), el_hw);
    CHECK(xmax == 3000 && ymax == 2000, "ELAN range %d %d", (int)xmax, (int)ymax);
    printf("elan: %d commands, %s\n", n_cmds, ps2tp_name());
    ev_reset();
    el_status(1, 0);
    el_head(0, 1000, 1000, 0);
    for (i = 0; i < 30; i++) el_motion(0, 20, 0, -1, 0, 0, 0);
    el_status(0, 0);
    run(100);
    printf("  move right: dx %d dy %d\n", ev_dx, ev_dy);
    CHECK(ev_dx > 50 && !ev_dy && !ev_clicks[0], "ELAN move");
    ev_reset();
    el_status(3, 0);
    el_head(0, 1000, 800, 0);
    el_head(1, 1400, 800, 0);
    for (i = 0; i < 40; i++) el_motion(0, 0, 20, 1, 0, 20, 0);
    el_status(0, 0);
    run(100);
    printf("  two-finger scroll down: wheel %d\n", ev_dz);
    CHECK(ev_dz < -3 && !ev_dx && !ev_dy, "ELAN scroll");
    ev_reset();
    el_status(1, 0);
    el_head(0, 1000, 1000, 0);
    el_status(0, 0);
    run(100);
    CHECK(ev_clicks[0] == 1, "ELAN tap");
    ev_reset();
    el_status(1, 0);
    el_head(0, 1000, 1000, 0);
    el_motion(0, 0, 0, -1, 0, 0, 2);       /* the pad pressed (either bit: left on a clickpad) */
    CHECK(ev_btn == 1, "ELAN clickpad press %d", ev_btn);
    el_motion(0, 0, 0, -1, 0, 0, 0);
    el_status(0, 0);
}

/* ---------------------------------------------------------------- ALPS v2 */

static const u8 alps_reports[] = {
    0xE8, 0, 0xE6, 0xE6, 0xE6, 0xE9, 0xE8, 0, 0xE7, 0xE7, 0xE7, 0xE9,
    0xE8, 0, 0xEC, 0xEC, 0xEC, 0xE9, 0xEA
};
static const u8 alps_init_pass[] = {
    0xE7, 0xE7, 0xE7, 0xF5, 0xE9, 0xF5, 0xF5, 0xE8, 0,
    0xF5, 0xF5, 0xF5, 0xE9, 0xF5, 0xF5, 0xF5, 0xF5, 0xF4, 0xF0, 0xE6, 0xE6, 0xE6, 0xF5, 0xEA, 0xF5
};
static const u8 alps_init_plain[] = {
    0xE9, 0xF5, 0xF5, 0xE8, 0, 0xF5, 0xF5, 0xF5, 0xE9, 0xF5, 0xF5, 0xF5, 0xF5, 0xF4, 0xF0, 0xEA, 0xF5
};
#define ALPS_REPORT_START 15        /* Synaptics probe, then ELAN probe, with default resets */
#define ALPS_RESET_AT (ALPS_REPORT_START + (int)sizeof(alps_reports))
#define ALPS_SECOND_REPORT (ALPS_RESET_AT + 1)
#define ALPS_INIT_START (ALPS_SECOND_REPORT + (int)sizeof(alps_reports))

static int alps_device(u8 a, u8 b, u8 c, int nak, u8 e6first, u8 e6second, u8 rate)
{
    model = 4;
    alps_e7[0] = a; alps_e7[1] = b; alps_e7[2] = c;
    alps_e6[0] = e6first; alps_e6[1] = e6second; alps_e6[2] = rate;
    alps_ncmd = alps_drained = alps_run = alps_f5s = argfor = streaming = 0;
    alps_nak = nak;
    drains = draining = 0;
    drain_time[0] = drain_time[1] = 0;
    return ps2tp_probe(&io_, plat_mouse);
}

static int alps_test_probe(u8 a, u8 b, u8 c, int pass, const char *label)
{
    const u8 *init = pass ? alps_init_pass : alps_init_plain;
    int len = pass ? sizeof(alps_init_pass) : sizeof(alps_init_plain);
    u8 sa = 0xFF;
    int found = alps_device(a, b, c, -1, 5, 0, 10);
    printf("alps %s: %02x %02x %02x -> %s\n", label, a, b, c, found ? ps2tp_name() : "plain mouse");
    CHECK(found && ps2tp_kind(&sa) == 3 && !sa, "native ALPS v2 with no SMBus companion");
    CHECK(alps_ncmd == ALPS_INIT_START + len &&
          !memcmp(alps_commands + ALPS_REPORT_START, alps_reports, sizeof(alps_reports)) &&
          alps_commands[ALPS_RESET_AT] == 0xFF &&
          !memcmp(alps_commands + ALPS_SECOND_REPORT, alps_reports, sizeof(alps_reports)) &&
          !memcmp(alps_commands + ALPS_INIT_START, init, len),
          "D-PS-29 ALPS checks two reports separated by reset before initialization, count %d", alps_ncmd);
    CHECK(!streaming && alps_drained == (pass ? 6 : 0), "ALPS reporting off, drained %d", alps_drained);
    CHECK(pad && pad->xrange == 1023 && pad->yrange == 767 && pad->realbtn, "ALPS geometry/buttons");
    return found;
}

static void alps_frame(u8 head, int x, int y, int z, int b2, int b3)
{
    u8 b[6];
    b[0] = head;
    b[1] = (u8)(x & 127);
    b[2] = (u8)(((x >> 4) & 0x78) | b2);
    b[3] = (u8)(((y >> 3) & 0x70) | 8 | b3);
    b[4] = (u8)(y & 127);
    b[5] = (u8)z;
    bytes(b, sizeof(b));
}

static void alps_fallback(u8 a, u8 b, u8 c, const char *label)
{
    int found = alps_device(a, b, c, -1, 0, 0, 100);
    printf("alps %s: %02x %02x %02x -> %s\n", label, a, b, c, found ? ps2tp_name() : "plain mouse");
    CHECK(!found && !ps2tp_active() && !streaming &&
          alps_ncmd == ALPS_INIT_START && pad_state.Probe.status == WH_UNSUPPORTED,
          "unsupported ALPS stays quiet with its identity for owner rollback");
    CHECK(ps2tp_restore(&io_) && !streaming, "owner restores relative ALPS mode");
}

static void test_alps_detection(void)
{
    int i;
    alps_fallback(0x33, 0x02, 0x0A, "v1 UMAX");
    alps_fallback(0x73, 0x00, 0x14, "v6 XT2");
    alps_fallback(0x73, 0x03, 0x50, "v5");
    CHECK(alps_device(0x73, 0x02, 0x0A, -1, 0, 0, 100), "ALPS E6 rate 100");
    CHECK(!alps_device(0x73, 0x02, 0x0A, -1, 8, 0, 10), "ALPS E6 first-byte mask");
    CHECK(!alps_device(0x73, 0x02, 0x0A, -1, 0, 1, 10), "ALPS E6 byte 1 must be zero");
    CHECK(!alps_device(0x73, 0x02, 0x0A, -1, 0, 0, 20), "ALPS E6 rate must be 10 or 100");
    for (i = ALPS_REPORT_START; i < ALPS_INIT_START + (int)sizeof(alps_init_pass); i++) {
        int found = alps_device(0x63, 0x03, 0xC8, i, 0, 0, 10);
        if (i == ALPS_RESET_AT) {
            CHECK(!found && !ps2tp_active() && !ps2tp_restore(&io_) && !streaming,
                  "D-PS-29 reset refusal stops before re-identification and stream setup");
        } else {
            CHECK(!found && !ps2tp_active() && ps2tp_restore(&io_) && !streaming,
                  "ALPS command %d NAK: the host verifies relative rollback", i);
        }
    }
    printf("alps D800 init NAK: plain mouse\n");
    for (drain_mode = 1; drain_mode <= 2; drain_mode++) {
        int found = alps_device(0x63, 0x03, 0xC8, -1, 0, 0, 10);
        CHECK(found && drains == 2 && alps_drained == (drain_mode == 1 ? 0 : 4) &&
              drain_time[0] == 100 && drain_time[1] == 100, "each ALPS drain has one 100 ms budget");
    }
    drain_mode = 0;
}

static void test_alps_pad(void)
{
    int i;
    if (!alps_test_probe(0x73, 0x02, 0x0A, 0, "plain v2")) return;
    ev_reset();
    alps_frame(0xF8, 391, 563, 30, 3, 0);
    CHECK(pad->nprev == 0, "pressure 30 does not start a contact");
    alps_frame(0xF8, 391, 563, 31, 0, 0);
    CHECK(pad->nprev == 1 && pad->prev[0].x == 391 && pad->prev[0].y == 563, "absolute x/y and pressure 31");
    alps_frame(0xF8, 391, 563, 25, 0, 0);
    CHECK(pad->nprev == 1, "pressure 25 retains the contact");
    alps_frame(0xF8, 391, 563, 24, 0, 0);
    CHECK(pad->nprev == 0, "pressure 24 releases the contact");
    run(400);
    CHECK(ev_clicks[0] == 1 && !ev_btn, "gesture engine tap");

    ev_reset();
    for (i = 0; i < 16; i++) {
        alps_frame(0xF8, 260 + i * 20, 200 + i * 13, 60, 0, 0);
        run(12);
    }
    alps_frame(0xF8, 0, 0, 0, 0, 0);
    CHECK(ev_dx > 200 && ev_dy > 100 && !ev_dz && !ev_clicks[0],
          "one finger moves right and down: dx %d dy %d", ev_dx, ev_dy);
    ev_reset();
    /* Upward travel still scrolls after the touch leaves the right edge. */
    alps_frame(0xF8, 920, 500, 50, 0, 0);
    alps_frame(0xF8, 850, 467, 50, 0, 0);
    alps_frame(0xF8, 860, 436, 50, 0, 0);
    alps_frame(0xF8, 0, 0, 0, 0, 0);
    CHECK(ev_dz == 2 && !ev_dx && !ev_dy && !ev_clicks[0], "one finger up on the right edge scrolls");

    {
        struct ptp_contact fingers[2] = {{0, 350, 436}, {1, 500, 436}};

        ev_reset();
        alps_frame(0xF8, 920, 436, 50, 0, 0);
        alps_frame(0xF8, 920, 500, 50, 0, 0);
        alps_frame(0xF8, 0, 0, 0, 0, 0);
        CHECK(ev_dz < 0, "ALPS right-edge scroll down: negative wheel, got %d", ev_dz);

        ev_reset();
        ptp_contacts(pad, fingers, 2, 0);
        fingers[0].y = fingers[1].y = 500;
        ptp_contacts(pad, fingers, 2, 0);
        ptp_contacts(pad, fingers, 0, 0);
        CHECK(ev_dz < 0, "PTP two-finger scroll down: negative wheel, got %d", ev_dz);
    }

    for (i = 1; i <= 4; i <<= 1) {
        alps_frame(0xF8, 0, 0, 0, 0, i);
        CHECK(ev_btn == i, "separate pad button %d", i);
        alps_frame(0xF8, 0, 0, 0, 0, 0);
        CHECK(!ev_btn, "pad button %d release", i);
    }
    alps_frame(0xF8, 391, 256, 127, 0, 0);
    CHECK(pad->nprev == 1, "pressure 127 on a pad without a stick");
    ev_reset();
    alps_frame(0xF8, 391, 256, 0, 0, 0);
    run(400);
    {
        const u8 external[] = {0x0C, 5, 2, 0x08, 0, 0};
        alps_frame(0xF8, 0, 0, 0, 0, 2);
        ev_reset();
        bytes(external, 3);
        CHECK(ev_dx == 5 && ev_dy == -2 && ev_btn == 6, "external mouse middle and independent pad right");
        bytes(external + 3, 3);
        CHECK(ev_btn == 2, "external mouse release preserves pad right");
    }
}

static void test_alps_special(void)
{
    if (alps_test_probe(0x63, 0x02, 0x50, 0, "FW_BK_1")) {
        alps_frame(0xFF, 0, 0, 0, 0, 0);
        CHECK(ev_btn == 8, "FW_BK_1 back");
        alps_frame(0xEF, 0, 0, 0, 4, 1);
        CHECK(ev_btn == 17, "FW_BK_1 forward and left");
        alps_frame(0xEF, 0, 0, 0, 0, 0);
        CHECK(!ev_btn, "FW_BK_1 release");
    }
    if (alps_test_probe(0x63, 0x02, 0x28, 0, "FW_BK_2")) {
        alps_frame(0xF8, 0, 0, 0, 0, 4);
        CHECK(ev_btn == 8, "FW_BK_2 back");
        alps_frame(0xF8, 0, 0, 0, 4, 0);
        CHECK(ev_btn == 16, "FW_BK_2 forward");
        alps_frame(0xF8, 0, 0, 0, 4, 4);
        CHECK(ev_btn == 4, "FW_BK_2 both give middle");
    }
    if (alps_test_probe(0x63, 0x02, 0x3C, 0, "wheel")) {
        ev_reset();
        alps_frame(0xBF, 0, 0, 0, 4, 0);
        CHECK(ev_dz == 5, "ALPS wheel positive");
        alps_frame(0x9F, 0, 0, 0, 0, 0);
        CHECK(ev_dz == 4, "ALPS wheel negative");
    }
    if (alps_test_probe(0x73, 0x02, 0x50, 0, "four scroll keys")) {
        ev_reset();
        alps_frame(0xFF, 0, 0, 0, 4, 5);
        CHECK(ev_btn == 5 && !ev_dz, "four scroll keys ignored, left and middle kept");
        alps_frame(0xCF, 0, 0, 0, 0, 0);
        CHECK(ev_btn == 0, "four-button pad releases middle");
    }
}

static void test_alps_middle(void)
{
    int i;

    ev_reset();
    alps_frame(0xF8, 0, 0, 0, 0, 4);
    CHECK(ev_btn == 4 && ev_n == 1 && ev_clicks[2] == 1 && !ev_dx && !ev_dy && !ev_dz && !ev_dw,
          "pad frame presses middle");
    for (i = 1; i <= 2; i++) {
        alps_frame(0xF8, 5, 24, 127, 0, 4);
        CHECK(ev_btn == 4 && ev_n == i + 1 && ev_clicks[2] == 1 &&
              ev_dx == 5 * i && ev_dy == -24 * i && !ev_dz && !ev_dw,
              "pad middle stays down during stick pointer motion without scrolling");
    }
    alps_frame(0xF8, 0, 0, 0, 0, 0);
    CHECK(!ev_btn && ev_n == 4 && ev_clicks[2] == 1 && ev_dx == 10 && ev_dy == -48 && !ev_dz && !ev_dw,
          "pad middle releases once");

    for (i = 0; i < 2; i++) {
        ev_reset();
        alps_frame(0xF8, 0, 0, 127, 0, 4);
        CHECK(!ev_n, "stick middle defers the click");
        if (i) {
            alps_frame(0xF8, 5, 24, 127, 0, 4);
            CHECK(!ev_btn && !ev_clicks[2] && !ev_dx && !ev_dy && ev_dz == 3 && !ev_dw,
                  "stick middle motion scrolls without a click");
        }
        ev_reset();
        alps_frame(0xF8, 0, 0, 0, 0, 0);
        if (i)
            CHECK(!ev_n, "pad release after stick scrolling emits no click");
        else
            CHECK(!ev_btn && ev_n == 2 && ev_clicks[2] == 1,
                  "pad release of a still stick emits one middle down and up");
        CHECK(!stick_mid && !ev_dx && !ev_dy && !ev_dz && !ev_dw, "pad release ends stick scroll mode");
        ev_reset();
        alps_frame(0xF8, 5, 24, 127, 0, 0);
        CHECK(!ev_btn && ev_n == 1 && !ev_clicks[2] && ev_dx == 5 && ev_dy == -24 && !ev_dz && !ev_dw,
              "stick moves the pointer after pad release");
    }
}

static void test_alps_stick(void)
{
    const u8 bare[] = {0x39, 0xFD, 0xFB};
    const u8 release[] = {0x08, 0, 0};
    const u8 short_pad[] = {0xF8, 7, 0, 8};
    const u8 tail[] = {0, 60};
    int i;
    u32 bad0, bad1;
    if (alps_test_probe(0x22, 0x02, 0x14, 1, "D600")) {
        ps2tp_stats(&bad0);
        alps_frame(0xF8, 200, 250, 0, 0, 1);
        ps2tp_stats(&bad1);
        CHECK(bad1 > bad0, "D600 requires exact FF header");
        ev_reset();
        alps_frame(0xFF, 200, 250, 0, 0, 1);
        CHECK(ev_btn == 1, "D600 accepts FF header");
    }
    if (!alps_test_probe(0x63, 0x03, 0xC8, 1, "D800")) return;
    ev_reset();
    alps_frame(0xFF, 383, 255, 127, 0, 2);
    CHECK(ev_dx == 383 && ev_dy == -255 && ev_btn == 2, "stick at positive limits, right");
    ev_reset();
    alps_frame(0xF8, 384, 256, 127, 0, 1);
    CHECK(ev_dx == -384 && ev_dy == 256 && ev_btn == 1, "stick at negative limits, left");
    ev_reset();
    alps_frame(0xF8, 0, 8, 127, 0, 4);
    CHECK(!ev_dx && !ev_dy && ev_dz == 1, "stick middle scrolls");
    bytes(release, sizeof(release));
#ifndef PS2_TRACE_H
    ps2tp_noscroll = 1;
    ev_reset();
    alps_frame(0xF8, 0, 8, 127, 0, 4);
    CHECK(ev_dy == -8 && !ev_dz && ev_btn == 4, "no stick scroll: the shared middle button drags");
    bytes(release, sizeof(release));
    CHECK(!ev_btn && ev_clicks[2] == 1, "no stick scroll: the shared middle button is released once");
    ps2tp_noscroll = 0;
#endif
    alps_frame(0xF8, 0, 0, 0, 0, 2);
    ev_reset();
    bytes(bare, sizeof(bare));
    CHECK(ev_dx == -3 && ev_dy == 5 && ev_btn == 1, "bare DualPoint reports the shared buttons");
    bytes(release, sizeof(release));
    CHECK(ev_btn == 0, "bare DualPoint releases the shared buttons");
    for (i = 0; i < 2; i++) {
        ev_reset();
        alps_frame(0xF8, 0, 0, i ? 0 : 127, 0, 1);
        alps_frame(0xF8, 0, 0, i ? 127 : 0, 0, 0);
        CHECK(ev_btn == 0 && ev_clicks[0] == 1,
              "exactly one left down and up across pad and stick packets");
    }

    test_alps_middle();

    ev_reset();
    ps2tp_stats(&bad0);
    bytes(short_pad, sizeof(short_pad));
    alps_frame(0xF8, 391, 563, 40, 0, 0);
    ps2tp_stats(&bad1);
    CHECK(bad1 == bad0 + 1 && pad->nprev == 1 && pad->prev[0].x == 391, "resync on header after lost bytes");

    bytes(short_pad, sizeof(short_pad));
    run(41);
    ps2tp_stats(&bad0);
    bytes(tail, sizeof(tail));
    ps2tp_stats(&bad1);
    CHECK(bad1 > bad0 && pos == 0, "40 ms inter-byte limit discards a stale partial frame");

    bytes(short_pad, sizeof(short_pad));
    run(45);
    ev_reset();
    bytes(bare, sizeof(bare));
    CHECK(!ev_n, "ignore bare packet while out of sync");
    alps_frame(0xF8, 0, 0, 0, 0, 0);
    bytes(bare, sizeof(bare));
    CHECK(ev_dx == -3 && ev_dy == 5, "accept bare packet once synchronized");
}

static void test_alps_interleave(void)
{
    const u8 stuffed[] = {0xCF, 7, 0x18, 0x3F, 0xFE, 0x80, 0x1F, 5, 60};
    const u8 bad_tail[] = {0xCF, 0, 0, 0x0F, 0x80, 0};
    const u8 invalid_header = 0x80;
    const u8 tecra_header = 0xFF;
    u32 good0, bad0, bad1;
    if (!alps_test_probe(0x62, 0x02, 0x14, 1, "interleaved")) return;
    ev_reset();
    bytes(stuffed, 6);
    CHECK(!ev_n, "interleaved packet waits at six bytes");
    bytes(stuffed + 6, 3);
    CHECK(ev_dx == -2 && ev_dy == 128 && ev_btn == 7 && pad->nprev == 1 &&
          pad->prev[0].x == 391 && pad->prev[0].y == 133, "stuffed motion without buttons then completed pad");

    good0 = ps2tp_stats(NULL);
#ifndef PS2_TRACE_H
    /* Each clock read costs 2 us: from late in a millisecond the 19 would
       count as 20. The trace corpus keeps its recorded clock. */
    now_us += 1000 - now_us % 1000;
#endif
    alps_frame(0xCF, 0, 0, 0, 0, 0x0F);
    run(19);
    CHECK(ps2tp_stats(NULL) == good0 && pad->nprev == 1, "final six-byte packet waits for 20 ms");
    run(1);
    CHECK(ps2tp_stats(NULL) == good0 + 1 && pad->nprev == 0 && ev_btn == 7, "idle flush of the final packet");

    good0 = ps2tp_stats(&bad0);
    alps_frame(0xCF, 0, 0, 0, 0, 0x0F);
    alps_frame(0xDF, 0, 0, 0, 0, 1);
    CHECK(ps2tp_stats(NULL) == good0 + 2 && ev_btn == 1, "seventh byte is the next pad header");
    bytes(bad_tail, sizeof(bad_tail));
    run(20);
    ps2tp_stats(&bad1);
    CHECK(bad1 == bad0 + 1 && ev_btn == 1, "idle flush rejects bad tail");
    alps_frame(0xCF, 0, 0, 0, 0, 0);
    CHECK(!ev_btn, "resync after invalid interleaved tail");

    good0 = ps2tp_stats(&bad0);
    bytes(bad_tail, sizeof(bad_tail));
    alps_frame(0xCF, 0, 0, 0, 0, 2);
    ps2tp_stats(&bad1);
    CHECK(ps2tp_stats(NULL) == good0 + 1 && bad1 == bad0 + 1 && ev_btn == 2, "bad tail before next valid header");

    good0 = ps2tp_stats(&bad0);
    alps_frame(0xCF, 0, 0, 0, 0, 7);
    bytes(&invalid_header, 1);
    ps2tp_stats(&bad1);
    CHECK(ps2tp_stats(NULL) == good0 && bad1 == bad0 + 1 && !pos && ev_btn == 2,
          "invalid high seventh byte discards the held packet");

    if (alps_test_probe(0x52, 0x01, 0x14, 1, "Tecra interleaved")) {
        ev_reset();
        bytes(&tecra_header, 1);
        bytes(stuffed + 1, sizeof(stuffed) - 1);
        CHECK(ev_dx == -2 && ev_dy == 128 && ev_btn == 7, "52 01 14 accepts embedded stick motion");
    }
}

#ifdef PKG_HID
static int pointer_events;

static void count_pointer(int dx, int dy, int dz, int dw, int buttons)
{
    if (dx || dy) pointer_events++;
    plat_mouse(dx, dy, dz, dw, buttons);
}

static int syn_test_probe(int profile)
{
    model = profile;
    dev_cmd(0xF6);
    return ps2tp_probe(&io_, count_pointer);
}

static void test_nav50(void)
{
    int i, dir, y;
    int before = fails;
    int found = syn_test_probe(5);
    CHECK(found && agm && syn_caps == 0xD04731UL && syn_ext0c == 0x0A0000UL,
          "NAV50 probe and AGM enable");
    if (!found) return;
    for (dir = -1; dir <= 1; dir += 2) {
        ev_reset();
        pointer_events = 0;
        for (i = 0; i < 34; i++) {
            y = 3150 + dir * i * 36;
            syn_2nd(3400, y + 300);
            syn(3000, y, 60, 0, 0);
        }
        syn(0, 0, 0, 0, 0);
        run(400);
        CHECK(ev_dz * dir > 3 && !pointer_events && !ev_dw && !ev_clicks[0] && !ev_clicks[1],
              "NAV50 scroll %s: wheel %d, pointer events %d", dir > 0 ? "up" : "down",
              ev_dz, pointer_events);
        printf("NAV50 scroll %s: wheel %d, pointer events %d\n", dir > 0 ? "up" : "down",
               ev_dz, pointer_events);
    }

    ev_reset();
    for (i = 0; i < 20; i++) syn(xmax - 100, 3500 - i * 50, 60, 5, 0);
    syn(0, 0, 0, 0, 0);
    run(400);
    CHECK(ev_dy > 50 && !ev_dz && !ev_clicks[0], "NAV50 one-finger pointer at the edge");
    ev_reset();
    syn(3000, 3000, 60, 5, 0); syn(0, 0, 0, 0, 0);
    run(400);
    CHECK(ev_clicks[0] == 1 && !ev_btn, "NAV50 one-finger tap");
    ev_reset();
    for (i = 0; i < 30; i++) syn(2000 + i * 80, 3000, 70, 1, 0);
    syn(0, 0, 0, 0, 0);
    run(400);
    CHECK(ev_clicks[3] == 1 && !ev_dx, "NAV50 W=1 three-finger swipe");
    printf("NAV50 one finger, tap and W=1: %s\n", fails == before ? "ok" : "see failures above");
}

static void test_syn_secondary(void)
{
    int before = fails;
    int found = syn_test_probe(1);
    CHECK(found, "secondary position probe");
    if (!found) return;

    syn(3000, 4100, 60, 0, 0);
    ev_reset();
    syn_2nd(3700, 2500); syn(3000, 4100, 60, 0, 0);
    CHECK(!ev_n, "first real secondary position: no jump, wheel %d dx %d dy %d", ev_dz, ev_dx, ev_dy);
    syn(3000, 4100, 60, 5, 0);
    syn(3000, 4100, 60, 0, 0);
    CHECK(pad->nprev == 2 && pad->prev[0].x == pad->prev[1].x && pad->prev[0].y == pad->prev[1].y,
          "second finger lifts and returns: use primary until fresh secondary data");

    syn_2nd(3700, 2500); syn(3000, 4100, 60, 0, 0);
    syn(0, 0, 0, 0, 0);
    run(400);
    syn(3000, 4100, 60, 0, 0);
    CHECK(pad->nprev == 2 && pad->prev[0].x == pad->prev[1].x && pad->prev[0].y == pad->prev[1].y,
          "all fingers lift and return: use primary until fresh secondary data");

    syn_2nd(3700, 2500); syn(3000, 4100, 60, 0, 0);
    dev_cmd(0xFF);
    CHECK(ps2tp_reprogram(&io_), "secondary position reprogram");
    syn(3000, 4100, 60, 0, 0);
    CHECK(pad->nprev == 2 && pad->prev[0].x == pad->prev[1].x && pad->prev[0].y == pad->prev[1].y,
          "reprogram: use primary until fresh secondary data");
    printf("Synaptics secondary position and re-touch: %s\n", fails == before ? "ok" : "see failures above");
}

static void test_syn_single(void)
{
    int i, dir;
    int before = fails;
    int found = syn_test_probe(6);
    CHECK(found && !agm && !(syn_caps & 2), "single-finger pad probe");
    if (!found) return;
    ev_reset();
    for (i = 0; i < 20; i++) syn(3000 + i * 36, 3000, 60, 0, 0);
    CHECK(pad->nprev == 1 && ev_dx > 50 && !ev_dz, "single-finger pad ignores W=0 count");
    syn(0, 0, 0, 0, 0);
    run(400);

    for (dir = -1; dir <= 1; dir += 2) {
        ev_reset();
        pointer_events = 0;
        for (i = 0; i < 20; i++) syn(xmax - 100 - i * 36, 3000 + dir * i * 50, 60, 0, 0);
        syn(0, 0, 0, 0, 0);
        run(400);
        CHECK(ev_dz * dir > 3 && !pointer_events && !ev_dw && !ev_clicks[0],
              "single-finger right-edge scroll %s: wheel %d, pointer events %d",
              dir > 0 ? "up" : "down", ev_dz, pointer_events);
    }
    ev_reset();
    pointer_events = 0;
    for (i = 0; i < 20; i++) syn(3000 + i * 50, ymin + 100, 60, 0, 0);
    syn(0, 0, 0, 0, 0);
    run(400);
    CHECK(ev_dw > 3 && !pointer_events && !ev_dz && !ev_clicks[0],
          "single-finger bottom-edge scroll: pan %d, pointer events %d", ev_dw, pointer_events);
    printf("Synaptics single-finger pointer and edge scroll: %s\n", fails == before ? "ok" : "see failures above");
}

static void test_syn_edge_tap(void)
{
    static const struct {
        int horizontal, moved, held, button;
        const char *name;
    } cases[] = {
        { 0, 1, 0, 0, "Synaptics short right-edge scroll does not tap" },
        { 1, 1, 0, 0, "Synaptics short bottom-edge scroll does not tap" },
        { 0, 1, 1, 0, "Synaptics long edge scroll does not tap" },
        { 0, 0, 0, 0, "Synaptics stationary edge touch still taps" },
        { 0, 1, 0, 1, "Synaptics button during edge scroll clicks and drags" }
    };
    unsigned i;
    int step;

    if (!syn_test_probe(6)) {
        CHECK(0, "single-finger edge tap pad probe");
        return;
    }
    step = (ymax - ymin) / 24;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        int before = fails;
        int x = cases[i].horizontal ? 3000 : xmax - 100;
        int y = cases[i].horizontal ? ymin + 100 : 3000;
        int clicks = !cases[i].moved || cases[i].button;

        ev_reset();
        pointer_events = 0;
        syn_btn(x, y, 60, 0, 0);
        if (cases[i].moved)
            syn_btn(x + (cases[i].horizontal ? step : 0),
                    y + (cases[i].horizontal ? 0 : step), 60, 0, 0);
        CHECK(!pointer_events, "%s: pointer moved during scroll", cases[i].name);
        if (cases[i].held) {
            run(310);
            syn_btn(x, y + 2 * step, 60, 0, 0);
        }
        if (cases[i].button) {
            syn_btn(x, y + 2 * step, 60, 0, 1);
            CHECK(ev_btn == 1 && pointer_events, "%s: drag did not start", cases[i].name);
        }
        syn_btn(0, 0, 0, 0, 0);
        run(400);
        CHECK(ev_dz == (cases[i].horizontal ? 0 : cases[i].moved + cases[i].held) &&
              ev_dw == cases[i].horizontal && ev_clicks[0] == clicks && !ev_btn,
              "%s: wheel %d, pan %d, left clicks %d, buttons %d",
              cases[i].name, ev_dz, ev_dw, ev_clicks[0], ev_btn);
        if (fails == before) printf("%s: ok\n", cases[i].name);
    }
}

static void test_syn_edge_drag(void)
{
    static const char *const tests[] = {
        "Synaptics edge drag with button already down",
        "Synaptics edge drag after pressing the button during scroll",
        "Synaptics edge drag after a tap"
    };
    unsigned i;
    int j, before;

    if (!syn_test_probe(6)) {
        CHECK(0, "single-finger edge drag pad probe");
        return;
    }
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        if (i == 0) syn_btn(0, 0, 0, 0, 1);
        if (i == 2) {
            syn_btn(3000, 3000, 60, 0, 0);
            syn_btn(0, 0, 0, 0, 0);
        }
        syn_btn(xmax - 100, 3000, 60, 0, i == 0);
        if (i == 1) syn_btn(xmax - 100, 3300, 60, 0, 0);
        ev_reset();
        before = fails;
        for (j = 0; j < 8; j++)
            syn_btn(xmax - 100 - j * 36, (i == 1 ? 3300 : 3000) + (j + 1) * 55, 60, 0, i != 2);
        CHECK(ev_btn == 1 && ev_dy < -30 && !ev_dz && !ev_dw,
              "%s: button %d, dy %d, wheel %d, pan %d", tests[i], ev_btn, ev_dy, ev_dz, ev_dw);
        if (fails == before) printf("%s: ok\n", tests[i]);
        syn_btn(0, 0, 0, 0, 0);
        run(400);
    }
}
#endif

#ifndef PS2_TRACE_H
static void test_syn_guest_enable(void)
{
    static const u8 missing_sync[] = {0x84, 0x01, 0, 0xC4, 9, 3};
    static const u8 overflow[] = {0x84, 0x48, 0, 0xC4, 9, 3};
    int refused;

    model = 1;
    for (refused = 0; refused <= 3; refused++) {
        argfor = guest_enables = 0;
        guest_enable_refused = refused;
#ifdef PKG_HID
        pass_rows = 0;
#endif
        CHECK(ps2tp_prepare(&io_) && ps2tp_probe(&io_, plat_mouse) && ps2tp_enable() &&
              streaming && ps2tp_active() && guest_enables == 1,
              "D-PS-11 wrapped guest enable follows the pad F4 and keeps the pad active");
        CHECK((strstr(pad_state.Info, "port does not answer") != NULL) == (refused != 0),
              "D-PS-11 wrapped guest FC and timeout leave a refusal diagnostic");
#ifdef PKG_HID
        CHECK(pass_rows == 1 &&
              pass_outcome == (refused ? RDCH_SN_INV_NOT_TAKEN : RDCH_SN_INV_TAKEN) &&
              pass_reason == (refused ? RDCH_REASON_PS2_PROTOCOL : 0),
              "Synaptics guest outcome follows wrapped enable");
#endif
        CHECK(!guest_nread, "D-PS-11 the wrapped enable reply is consumed");
    }
    ev_reset();
    bytes(missing_sync, sizeof(missing_sync));
    bytes(overflow, sizeof(overflow));
    CHECK(!ev_dx && !ev_dy && !ev_btn, "D-PS-11 malformed guest flags are discarded");
    syn_stick(9, 3, 0);
    CHECK(ev_dx != 0, "D-PS-11 valid guest data still reaches the pointer");
    guest_enable_refused = guest_enables = 0;
    CHECK(ps2tp_prepare(&io_), "D-PS-11 quiet the fixture device after the reporting test");
    ps2tp_off();
}

static void test_guest_transport(void)
{
    int reply;
    model = 1;
    for (reply = 1; reply <= 3; reply++) {
        argfor = guest_queries = 0;
        guest_model = reply;
#ifdef PKG_HID
        pass_rows = 0;
#endif
        CHECK(ps2tp_prepare(&io_) && ps2tp_probe(&io_, plat_mouse) && ps2tp_enable() &&
              guest_queries == 1 && streaming && ps2tp_active(),
              "D-PS-48 wrapped TrackPoint probe runs under the pad owner");
        CHECK((strstr(pad_state.Info, "ELAN, firmware 42") != NULL) == (reply != 2),
              "D-PS-48 wrapped identity survives a split ordinary report before its ACK");
#ifdef PKG_HID
        if (reply != 2)
            CHECK(pass_rows == 1 && pass_outcome == RDCH_SN_INV_TAKEN && pass_id[1] == 0x42,
                  "Synaptics guest publishes the identity after enable");
#endif
        if (reply == 3)
            CHECK(!deferred.count, "D-PS-48 an orphan report suffix is not queued as a packet");
    }
    /* A TrackPoint that takes no register command: 4 still answers the
       read-ID, so it is between commands; 5 does not, and the reporting
       command could be the argument it waits for. */
    for (reply = 4; reply <= 5; reply++) {
        argfor = guest_queries = guest_enables = 0;
        guest_model = reply;
        CHECK(ps2tp_prepare(&io_) && ps2tp_probe(&io_, plat_mouse) && ps2tp_enable() &&
              streaming && ps2tp_active(), "0027 a failed guest set-up leaves the pad running");
        CHECK(guest_enables == (reply == 4), "0027 only a guest between commands is enabled");
        CHECK((strstr(pad_state.Info, "port does not answer") != NULL) == (reply == 5),
              "0027 a guest given up is reported");
    }
    guest_enables = 0;
    guest_model = 0;
    (void)ps2tp_prepare(&io_);
    ps2tp_off();
}

static void test_alps_guest(void)
{
    int fail_exit;

    for (fail_exit = 0; fail_exit <= 2; fail_exit++) {
        CHECK(alps_device(0x32, 0x02, 0x14, -1, 5, 0, 10), "D-PS-48 ALPS guest fixture probe");
        alps_guest = fail_exit == 2 ? 2 : 1;
        alps_selected = alps_guest_queries = 0;
#ifdef PKG_HID
        pass_rows = 0;
#endif
        if (fail_exit == 1) alps_nak = alps_ncmd + 5;
        CHECK(ps2tp_enable() == (fail_exit != 1) && alps_guest_queries == 1 &&
              (strstr(pad_state.Info, "ELAN, firmware 42") != NULL) == (fail_exit != 2),
              "D-PS-48 ALPS guest identifies and refuses reporting after failed deselection");
        CHECK(streaming == (fail_exit != 1) && (fail_exit == 1 || !alps_selected),
              "D-PS-48 ALPS guest returns the shared route before pad reports");
#ifdef PKG_HID
        CHECK(pass_rows == 1 && pass_id[1] == (fail_exit == 2 ? 0 : 0x42) &&
              pass_outcome == (fail_exit ? RDCH_SN_INV_NOT_TAKEN : RDCH_SN_INV_TAKEN) &&
              pass_reason == (fail_exit ? RDCH_REASON_PS2_PROTOCOL : 0),
              "ALPS guest publishes the identity and route outcome");
#endif
        alps_guest = 0;
        ps2tp_off();
    }
    CHECK(alps_device(0x32, 0x02, 0x14, -1, 5, 0, 10), "0027 ALPS guest fixture probe");
    alps_guest = 3;
    alps_selected = alps_guest_queries = 0;
    alps_ncmd = 0;
    CHECK(ps2tp_enable() && alps_guest_queries == 1 && strstr(pad_state.Info, "IBM, firmware 42") != NULL &&
          alps_ncmd < (int)sizeof(alps_commands) && !memchr(alps_commands, 0xE2, alps_ncmd),
          "0027 no register command goes through the ALPS v2 pass-through mode");
    alps_guest = 0;
    ps2tp_off();
}

static void test_syn_mode_versions(void)
{
    int extended;
    model = 1;
    syn_major = 3;
    for (extended = 0; extended <= 1; extended++) {
        syn_extended = extended;
        argfor = 0;
        CHECK(ps2tp_probe(&io_, plat_mouse) && mode == (0xC0 | extended),
              "D-PS-09 pre-4 firmware retains its C0/C1 mode");
    }
    syn_major = syn_extended = 0;
    ps2tp_off();
}

static void test_probe_lifecycle(void)
{
    int commands;
    model = 1;
    n_cmds = argfor = competing_elan = reset_attempts = 0;
    unsupported_syn = 1;
    CHECK(ps2tp_prepare(&io_) && !ps2tp_probe(&io_, plat_mouse) &&
          pad_state.Probe.status == WH_UNSUPPORTED && !competing_elan && !streaming,
          "D-PS-03 recognized Synaptics refusal suppresses competing ELAN signature");
    reset_attempts = 0;
    CHECK(ps2tp_restore(&io_) && ps2tp_restore(&io_) && reset_attempts == 1 && !streaming,
          "D-PS-03 the route verifies relative rollback once");
    unsupported_syn = 0;

    commands = n_cmds;
    quiet_refused = 1;
    CHECK(!ps2tp_prepare(&io_) && n_cmds == commands + 2,
          "D-PS-03 failed quiet checkpoint stops before defaults");
    quiet_refused = 0;
    commands = n_cmds;
    defaults_refused = 1;
    CHECK(!ps2tp_prepare(&io_) && n_cmds == commands + 2,
          "D-PS-03 failed defaults checkpoint stops before probe");
    defaults_refused = 0;
    reset_refused = 1;
    reset_attempts = 0;
    CHECK(!ps2tp_restore(&io_) && !ps2tp_restore(&io_) && reset_attempts == 1 && !streaming,
          "D-PS-03 failed reset leaves the route closed to relative setup");
    reset_refused = 0;
    reset_attempts = 0;
    ps2tp_off();
}
#endif

int main(int argc, char **argv)
{
    if (argc > 1) verbose = atoi(argv[1]);
#ifndef PS2_TRACE_H
    test_probe_lifecycle();
    test_syn_mode_versions();
    test_syn_guest_enable();
    test_guest_transport();
    test_alps_guest();
#endif
#if defined(PKG_HID) || defined(TEST_KBC)
    test_kbc_command_byte();
#ifndef PS2_TRACE_H
    test_kbc_source_sample();
    test_kbc_ack();
#endif
#endif
    if (argc < 3 || strcmp(argv[2], "alps")) {
        test_synaptics();
        test_hpmini();
        test_elan();
#ifdef PKG_HID
        test_nav50();
        test_syn_secondary();
        test_syn_single();
        test_syn_edge_tap();
        test_syn_edge_drag();
#endif
    }
    test_alps_detection();
    test_alps_pad();
    test_alps_special();
    test_alps_stick();
    test_alps_interleave();
    printf("ps2: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
