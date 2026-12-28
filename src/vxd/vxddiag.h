/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef VXDDIAG_H
#define VXDDIAG_H

#ifdef PKG_HID
#include "rdchdiag.h"

/* Only the auxiliary PS/2 port and the SMBus pointing device use these. */
#define HID_PS2_DIAG RDCH_FN_PS2
#define HID_SMB_DIAG RDCH_FN_SMBUS
#ifdef WIN9X
#include "../core/status/rdchstat.h"

#include "vxdslot.h"
#define HID_STATUS_PAD    (1U << RDCH_ST_KIND_PAD)
#define HID_STATUS_SCREEN (1U << RDCH_ST_KIND_SCREEN)
#define HID_STATUS_PEN    (1U << RDCH_ST_KIND_PEN)
#define HID_STATUS_STICK  (1U << RDCH_ST_KIND_STICK)

int hid_status_available(void);
void hid_status_pad_start(unsigned function);
void hid_status_pad_stop(unsigned function);
void hid_status_pad_activity(unsigned function, int touching);
#ifndef RDCH_DOS_MODULE
void hid_status_serial_start(void);
void hid_status_serial_stop(void);
void hid_status_serial_activity(int calibrating, int touching);
#endif
/* Record 0013, section 14: a stick beside the pad, or a stick alone. */
void hid_status_stick_found(unsigned function);
void hid_status_stick_lost(unsigned function);      /* the pad stays, its stick is off */
void hid_status_stick_start(unsigned function);
/* A stick frame was decoded (motion or a button change). */
void hid_status_stick_activity(unsigned function);
/* The I2C caller holds the interrupt lock for slot publication and retirement. */
unsigned hid_status_i2c_start(unsigned kinds);
void hid_status_i2c_stop(unsigned slot);
void hid_status_i2c_restart(unsigned slot);
void hid_status_i2c_activity(unsigned slot, u32 pad, u32 screen, u32 pen);
#endif
#define HID_I2C_DIAG RDCH_FN_I2CHID
#define W32_DEVICEIOCONTROL 0x23
#define TERMINATE_THREAD 0x1F         /* VMM.INC */

struct rdch_evidence *hid_diag_probe(unsigned function);
void hid_diag_begin(unsigned function, unsigned irq);
void hid_diag_pnp_id(const char *id);
void hid_diag_publish(unsigned function, unsigned state);
void hid_diag_aux_polling(void);
void hid_diag_aux_proven(void);
void hid_diag_aux_lost_edge(void);
void hid_diag_stop(unsigned function);
void hid_diag_smb_controller_started(u32 bdf);
void hid_diag_query(unsigned function, unsigned op, unsigned address,
                    const u8 *data, unsigned length);
void hid_diag_report(unsigned function, const u8 *data, unsigned length);
void hid_diag_controller(unsigned function, unsigned reg, u32 value);
int hid_diag_refuse(unsigned function, unsigned step, unsigned reason, u32 status,
                     u32 detail, u32 detail2, u32 flags, u32 waited, u32 wait_limit);
int hid_diag_record(struct rdch_refusal *record);
int hid_same_i2c_device(const char *earlier_seg, u32 earlier_owner,
                        const char *seg, u32 owner);
int hid_diag_i2c_device(struct rdch_evidence *entry);
void hid_diag_i2c_started(u32 owner, unsigned keep_reason);
struct acpi_hidi2c;
struct hid_i2c_snapshot;
struct hid_i2c_snapshot *hid_snap_i2c_new(const struct acpi_hidi2c *acpi,
    u32 owner, const char *path, unsigned address, unsigned reg, const u8 *hid,
    const u8 *report, unsigned declared, int status);
void hid_snap_i2c_bind(struct hid_i2c_snapshot *snap, unsigned protocol, int report_id,
                       unsigned read_length, unsigned contacts, int fallback_id, int pen_id);
void hid_snap_i2c_fallback(int index);
struct rdch_i2c_publication {
    struct hid_i2c_snapshot *snapshot, *old, *refused;
    int log;
};
/* The caller holds the evidence lock through assigning the returned index. */
int hid_diag_i2c_publish_locked(struct rdch_evidence *entry, u32 owner, u32 handle,
                                const char *path, struct rdch_i2c_publication *publication);
void hid_diag_i2c_finish(const struct rdch_evidence *entry,
                         const struct rdch_i2c_publication *publication);
void hid_snap_i2c_refuse(struct hid_i2c_snapshot *snap, unsigned step, unsigned reason,
    u32 detail, u32 detail2);
#ifdef RDCH_I2C_TRACE
int hid_snap_i2c_trace_allowed(const struct hid_i2c_snapshot *snap);
#endif
void hid_snap_i2c_transfer(int index, const u8 *report, unsigned length, int status);
void hid_snap_i2c_touch_collection(int index, int pen);
void hid_snap_i2c_deliver(int index, const u8 *report, unsigned length, int calibrating);
void hid_snapshot_options(u32 options);
void hid_snap_pairing(u32 version, u32 caps, u32 interface, u32 reason);
void hid_snap_pairing_facts(u32 version, u32 caps);
void hid_snap_pairing_result(u32 reason);
void hid_snap_controller(u32 owner, int claimed);
void hid_snap_controllers_clear(void);
u32 hid_snap_i2c_pci(u32 owner);
void hid_snap_i2c_candidate(const struct acpi_hidi2c *a, const char *resource, u32 owner,
                            unsigned address, unsigned reg, unsigned reason);
void hid_snap_i2c_taken(const struct acpi_hidi2c *a, const char *resource, u32 owner,
                        u32 pci, unsigned address, unsigned reg, u32 irq);
void hid_snap_smb_inventory(unsigned kind, u32 bdf, u32 pci, unsigned address,
                            unsigned outcome, unsigned reason, const u8 *identity);
void hid_snap_ps2_passthrough(unsigned outcome, unsigned reason, const u8 *identity);
void hid_snap_ps2_acpi(const char *hid);
struct hid_i2c_snapshot *hid_diag_i2c_stopped(int index);
void hid_snap_release(struct hid_i2c_snapshot *snap);
void hid_diag_serial(struct rdch_evidence *entry, int clear);
void hid_diag_init(u32 opts2);
void hid_diag_setting_enabled(unsigned function);
void hid_diag_set_ready(void);
void hid_diag_dynamic_ready(u32 state);
/* Called with interrupts masked. */
void hid_queue_diagnostics(void);
void hid_diag_tick(void);
int vxd_hid_unloading(void);
void hid_diag_retry(void);
int hid_diag_pending(void);
void hid_diag_close_admission(void);
void hid_diag_quiesce(void);
void hid_diag_shutdown(void);
u32 __cdecl hid_version_caps(u32 *driver, int dioc);
struct crs;
void hid_diag_api(u32 vm, struct crs *client, int v86);
u32 hid_device_io(const void *params);

#endif
#endif
