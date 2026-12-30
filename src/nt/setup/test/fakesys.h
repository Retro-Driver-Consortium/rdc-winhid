/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_FAKESYS_H
#define RDC_FAKESYS_H
#include "../setupcore.h"

#define FAKE_LIMIT (2 * SETUP_LIMIT)
#define FAKE_TRACE 1024
#define FAKE_QUEUE 32
enum fake_call { FAKE_READ, FAKE_WRITE, FAKE_FLUSH, FAKE_RESTART, FAKE_VERIFY };
struct fake_trace {
    enum fake_call call;
    enum setup_kind kind;
};
struct fake_slot {
    struct setup_object object;
    struct setup_snapshot live, durable, file_data, service_live;
    int delete_pending;
    unsigned inf_oem, durable_inf_oem, inf_receipt;
};
struct fake_deferred {
    unsigned slot;
    int delete_file;
};
struct fake_system {
    struct fake_slot slots[FAKE_LIMIT];
    struct fake_trace trace[FAKE_TRACE];
    struct setup_snapshot backup_live, backup_durable, agent;
    struct fake_deferred queue[FAKE_QUEUE];
    struct setup_snapshot staged[FAKE_QUEUE], durable_staged[FAKE_QUEUE];
    unsigned queued, durable_queued, fail_boot_entry;
    unsigned agent_pending, agent_starts, agent_owed, agent_timeout, agent_calls;
    unsigned agent_instance;
    int agent_holds;                  /* a running monitor keeps its file */
    unsigned count, calls, reads, writes, flushes, restarts;
    unsigned fail_read, fail_write, fail_flush;
    unsigned long boot, control_set, previous_control_set, next_control_set;
    struct setup_object lkg_object;
    struct setup_snapshot lkg_value;
    int input_ok, stock_input_ok, split_file_flush, reject_loaded;
    int input_timeout, verifier_failure;
    int boot_rdc_i2c, boot_platform_i2c, boot_rdc_smb, boot_platform_smb, boot_rdc_serial;
    int wrong_serial_port;
    int wrong_i2c_owner, wrong_smb_owner;
    int boot_stock, boot_rdc, live_service_pending, hold_delete;
    int hive_flush, lazy_registry, key_paths;
    int hidi_key_paths;
    unsigned deferred_per_boot, deferred_flushes, verify_calls, sc_live_calls;
    unsigned partial_write, barriers, fail_barrier, inf_writes, sc_config_writes;
    unsigned inf_next_oem, inf_consumers;
    int inf_lose_receipt, inf_log_tie, inf_competing_copy;
    struct setup_object inf_unplanned;
    struct setup_snapshot inf_redetection;
    unsigned fat_fault;
    struct setup_object fat_target;
    struct setup_snapshot fat_intermediate;
    enum setup_verify last_verify;
    unsigned corrupt_readback;
    /* The nth file or service deletion, and every later one of that
     * object, answers hold_status; held_object names it. */
    unsigned hold_nth, deletes;
    enum setup_status hold_status;
    struct setup_object held_object;
    void (*observe)(enum fake_call, const struct setup_object *);
    void (*checkpoint)(void);
};
void fake_ports(struct fake_system *, struct setup_ports *);
enum setup_status fake_barrier(struct fake_system *);
void fake_power_loss(struct fake_system *);
enum setup_status fake_file_intermediate(void *, const struct setup_step *,
                                         const struct setup_snapshot *);
#endif
