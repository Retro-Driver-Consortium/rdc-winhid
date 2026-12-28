/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHEARLYDIAG_H
#define RDCHEARLYDIAG_H

#include "rdchdiag.h"

enum rdch_early_function {
    RDCH_EARLY_PS2 = RDCH_FN_PS2,
    RDCH_EARLY_SMBUS = RDCH_FN_SMBUS,
    RDCH_EARLY_I2C = RDCH_FN_I2CHID,
    RDCH_EARLY_SERIAL = RDCH_FN_SERIAL_TOUCH,
    RDCH_EARLY_PAD = RDCH_FN_TOUCHPAD
};

enum rdch_early_event {
    RDCH_EARLY_START, RDCH_EARLY_STOP, RDCH_EARLY_RETRY
};

enum rdch_early_failure {
    RDCH_EARLY_DISABLED, RDCH_EARLY_CONFLICT, RDCH_EARLY_UNAVAILABLE
};

/* Record 0010 section 6, the collector schema. Every input below is an
 * enumerated code, a bounded number or one of these name records; no input
 * carries free bytes or a pointer to anything but a schema record.
 * scripts/check_log_keys.py checks this header against that rule. */

/* Four characters of an ACPI name segment or device id, first in the low byte. */
#define RDCH_EARLY_NAME(a, b, c, d) \
    ((rdch_u32)(a) | (rdch_u32)(b) << 8 | (rdch_u32)(c) << 16 | (rdch_u32)(d) << 24)
#define RDCH_EARLY_PATH_SEGS 9U

/* Name segments from the root (ACPI 6.x section 20.2.2), zero after the
 * last. The collector writes them as \SEG.SEG in the 48-byte field. */
struct rdch_early_acpi_path {
    rdch_u32 seg[RDCH_EARLY_PATH_SEGS];
};

/* A PNP or ACPI id of seven or eight upper-case letters, digits or '_'. */
struct rdch_early_pnp_id {
    rdch_u32 word[2];
};

/* Configuration and discovery metadata. Use RDCH_UNKNOWN where a location
 * does not apply. These values and emission decisions originate at setup or
 * device lifecycle boundaries, before interpreting live input. */
struct rdch_early_device {
    enum rdch_early_function function;
    rdch_u32 pci_loc, bus_addr;
    rdch_u32 detection_id; /* Unique per physical device, stable across bus changes. */
    const struct rdch_early_acpi_path *acpi_path; /* Or NULL. */
    const struct rdch_early_pnp_id *pnp_hid; /* Or NULL. */
};

enum rdch_early_reason {
    RDCH_EARLY_REASON_NONE = 0,
    RDCH_EARLY_REASON_SETTING = RDCH_REASON_SETTING,
    RDCH_EARLY_REASON_OTHER_DRIVER = RDCH_REASON_OTHER_DRIVER,
    RDCH_EARLY_REASON_PLATFORM_INPUT_ACTIVE = RDCH_REASON_PLATFORM_INPUT_ACTIVE,
    RDCH_EARLY_REASON_PLATFORM_ABSENT = RDCH_REASON_PLATFORM_ABSENT,
    RDCH_EARLY_REASON_INTERRUPT_POLLED = RDCH_REASON_INTERRUPT_POLLED,
    RDCH_EARLY_REASON_PS2_NO_DEVICE = RDCH_REASON_PS2_NO_DEVICE,
    RDCH_EARLY_REASON_PS2_PROTOCOL = RDCH_REASON_PS2_PROTOCOL,
    RDCH_EARLY_REASON_PS2_PROTOCOL_LOST = RDCH_REASON_PS2_PROTOCOL_LOST,
    RDCH_EARLY_REASON_PS2_NO_INTERRUPT = RDCH_REASON_PS2_NO_INTERRUPT,
    RDCH_EARLY_REASON_SMBUS_NO_HOST = RDCH_REASON_SMBUS_NO_HOST,
    RDCH_EARLY_REASON_PLATFORM_TOO_OLD = RDCH_REASON_PLATFORM_TOO_OLD,
    RDCH_EARLY_REASON_PCI_NOT_FOUND = RDCH_REASON_PCI_NOT_FOUND,
    RDCH_EARLY_REASON_CONTROLLER_OPEN = RDCH_REASON_CONTROLLER_OPEN,
    RDCH_EARLY_REASON_ACPI_OWNER_UNCERTAIN = RDCH_REASON_ACPI_OWNER_UNCERTAIN,
    RDCH_EARLY_REASON_ACPI_INCOMPLETE = RDCH_REASON_ACPI_INCOMPLETE,
    RDCH_EARLY_REASON_ACPI_LIST_FULL = RDCH_REASON_ACPI_LIST_FULL,
    RDCH_EARLY_REASON_ACPI_NOT_PRESENT = RDCH_REASON_ACPI_NOT_PRESENT,
    RDCH_EARLY_REASON_HID_DESC_ADDR = RDCH_REASON_HID_DESC_ADDR,
    RDCH_EARLY_REASON_HID_DESC_INVALID = RDCH_REASON_HID_DESC_INVALID,
    RDCH_EARLY_REASON_HID_RESET = RDCH_REASON_HID_RESET,
    RDCH_EARLY_REASON_HID_SETUP = RDCH_REASON_HID_SETUP,
    RDCH_EARLY_REASON_PS2_RESET = RDCH_REASON_PS2_RESET,
    RDCH_EARLY_REASON_SMBUS_FIRMWARE = RDCH_REASON_SMBUS_FIRMWARE,
    RDCH_EARLY_REASON_SMBUS_PAD_ID = RDCH_REASON_SMBUS_PAD_ID,
    RDCH_EARLY_REASON_SMBUS_PAD_MODEL = RDCH_REASON_SMBUS_PAD_MODEL,
    RDCH_EARLY_REASON_SMBUS_NO_ANSWER = RDCH_REASON_SMBUS_NO_ANSWER,
    RDCH_EARLY_REASON_SMBUS_PS2_NOT_RELEASED = RDCH_REASON_SMBUS_PS2_NOT_RELEASED,
    RDCH_EARLY_REASON_BOOT_LOADER = RDCH_REASON_BOOT_LOADER,
    RDCH_EARLY_REASON_NO_SENSOR = RDCH_REASON_NO_SENSOR,
    RDCH_EARLY_REASON_SERIAL_NO_ANSWER = RDCH_REASON_SERIAL_NO_ANSWER
};

/* Record 0006 section 4.4. The setting code is one of the setting values
 * of section 4.6. Protocols are RDCH_PROTOCOL_ codes. The response is the
 * last byte (0 to FFh) of the mouse-port protocol probe. Reset counts
 * describe recovery attempts. The COM port is 1 to 4. None uses live input. */
struct rdch_early_details {
    enum rdch_early_reason reason;
    union {
        struct { rdch_u32 code, value; } setting;
        struct { rdch_u32 protocol, response; } ps2_probe;
        struct { rdch_u32 protocol, resets; } ps2_recovery;
        rdch_u32 com_port;
        struct { rdch_u32 detail, detail2; } bus_probe; /* Section 4.4 codes. */
    } data;
};

enum rdch_early_disposition {
    RDCH_EARLY_DECLINE, RDCH_EARLY_FALLBACK
};

struct rdch_early_outcome {
    enum rdch_early_reason reason;
    enum rdch_early_disposition disposition;
    const struct rdch_early_details *details;
    rdch_u32 waited_ms, wait_limit_ms;
};

struct rdch_early_observation {
    struct rdch_early_device device;
    rdch_u32 protocol, state, route; /* RDCH_PROTOCOL_, RDCH_STATE_, RDCH_ROUTE_ */
    enum rdch_early_reason reason;
};

/* One instance per image. The DOS host supplies flat extended storage and
 * the enhanced host supplies locked storage. The host serializes all access
 * and supplies stable, nonoverlapping destination buffers for readers. */
struct rdch_early_diag {
    struct rdch_log_ring ring;
    struct rdch_log_head head;
    struct rdch_slots refusals;
    rdch_u32 refusal_ids[RDCH_RF_SLOTS];
    struct rdch_early_line {
        rdch_u32 detection_id;
        unsigned function, reason, fallback, pending, cleared;
    } lines[2 * RDCH_ONCE_MAX];
    unsigned line_count, history_count;
    struct rdch_evidence_table evidence;
    rdch_u32 detection_ids[RDCH_EV_MAX];
    rdch_u32 driver, driver_ver;
};

/* Shared initialization used by the two images. */
void rdch_early_init(struct rdch_early_diag *diag, rdch_u32 driver,
                     rdch_u32 version, rdch_u32 level);

int rdch_early_set_level(struct rdch_early_diag *diag, rdch_u32 level);
/* Lifecycle events require publication. At Normal and above, a refusal
 * before publication is logged when its detection index becomes available.
 * The bounded once-per-device-and-reason list follows record 0006, 3.5. */
int rdch_early_event(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                     enum rdch_early_event event);
int rdch_early_refuse(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                      enum rdch_early_failure failure, const struct rdch_early_details *details,
                      rdch_u32 uptime_ms);
/* Supply discovery/probe metadata for reasons with details in section 4.4.
 * For an SMBus no-answer refusal the low half of bus_addr supplies DETAIL.
 * Use zero wait values for a step that did not wait. */
int rdch_early_record(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                      const struct rdch_early_outcome *outcome, rdch_u32 uptime_ms);
/* Record reduced service. Call rdch_early_started after full service resumes. */
int rdch_early_fallback(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                        enum rdch_early_reason reason, const struct rdch_early_details *details,
                        rdch_u32 uptime_ms);
int rdch_early_started(struct rdch_early_diag *diag, const struct rdch_early_device *device,
                       rdch_u32 uptime_ms);
/* Keep detection_id unique per physical device and reuse it across bus
 * changes. The first observation assigns the wire index in detection order.
 * Declined and fallback require a reason. Full service requires NONE. */
int rdch_early_publish(struct rdch_early_diag *diag,
                       const struct rdch_early_observation *observation);

/* Readers return bytes written. A short log or refusal answer that holds
 * the header supplies the retry size in RDCH_LG_BYTES. */
rdch_u32 rdch_early_log(const struct rdch_early_diag *diag, rdch_u8 *dst,
                        rdch_u32 size, rdch_u32 uptime_ms);
rdch_u32 rdch_early_refusals(const struct rdch_early_diag *diag, rdch_u8 *dst,
                             rdch_u32 size, rdch_u32 uptime_ms, rdch_u32 *overwritten);
/* Ordinal is the zero-based position in a complete refusal answer.
 * Query with the same collector state as the refusal and evidence reads.
 * RDCH_UNKNOWN means the ordinal is absent or its device is unpublished. */
rdch_u32 rdch_early_refusal_evidence(const struct rdch_early_diag *diag, unsigned ordinal);
rdch_u32 rdch_early_evidence(const struct rdch_early_diag *diag, unsigned index,
                             rdch_u8 *dst, rdch_u32 size);

#endif
