/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHDIAG_H
#define RDCHDIAG_H

#include "../core/store/rdchword.h"

#define RDCH_DIAG_VERSION 1U
#define RDCH_RF_MAGIC_RHRF 0x46524852UL
#define RDCH_LG_MAGIC_RHLG 0x474c4852UL
#define RDCH_UNKNOWN 0xffffffffUL

/* Record 0006, section 4.3. All word fields use little-endian byte order. */
#define RDCH_RF_MAGIC                     0
#define RDCH_RF_VERSION                   4
#define RDCH_RF_BYTES                     8
#define RDCH_RF_DRIVER                    12
#define RDCH_RF_DRIVER_VER                16
#define RDCH_RF_UPTIME_MS                 20
#define RDCH_RF_FUNCTION                  24
#define RDCH_RF_STEP                      28
#define RDCH_RF_REASON                    32
#define RDCH_RF_STATUS                    36
#define RDCH_RF_DETAIL                    40
#define RDCH_RF_DETAIL2                   44
#define RDCH_RF_FLAGS                     48
#define RDCH_RF_ATTEMPT                   52
#define RDCH_RF_WAITED_MS                 56
#define RDCH_RF_WAIT_LIMIT_MS             60
#define RDCH_RF_PCI_LOC                   64
#define RDCH_RF_PCI_ID                    68
#define RDCH_RF_PCI_CLASS                 72
#define RDCH_RF_BUS_ADDR                  76
#define RDCH_RF_BUS_SPEED_KHZ             80
#define RDCH_RF_INTERRUPT                 84
#define RDCH_RF_HID_IDS                   88
#define RDCH_RF_HID_VERSION               92
#define RDCH_RF_PS2_ID                    96
#define RDCH_RF_ACPI_STA                  100
#define RDCH_RF_VALUE_COUNT               104
#define RDCH_RF_RESERVED                  108
#define RDCH_RF_PNP_HID                   112
#define RDCH_RF_PNP_CID                   128
#define RDCH_RF_ACPI_PATH                 144
#define RDCH_RF_VALUES                    192
#define RDCH_RF_TEXT                      256
#define RDCH_RF_SIZE 320U
#define RDCH_RF_LIMIT 512U
#define RDCH_RF_SLOTS 8U
#define RDCH_RF_VALUE_MAX 8U
#define RDCH_RF_VALUE_SIZE 8U
#define RDCH_PNP_SIZE 16U
#define RDCH_PATH_SIZE 48U
#define RDCH_RF_TEXT_SIZE 64U

#define RDCH_DRV_DOS                      1
#define RDCH_DRV_CORE386                  2
#define RDCH_DRV_VXD                      3
#define RDCH_DRV_PS2                      4
#define RDCH_DRV_SMBUS                    5
#define RDCH_DRV_I2CHID                   6
#define RDCH_DRV_TOUCH                    7
#define RDCH_DRV_TSER                     8
#define RDCH_FN_PS2                       1
#define RDCH_FN_SMBUS                     2
#define RDCH_FN_I2CHID                    3
#define RDCH_FN_USB_TOUCH                 4
#define RDCH_FN_SERIAL_TOUCH              5
#define RDCH_FN_TOUCHPAD                  6 /* Separate coexistence refusal, record 0007, section 6. */

/* Record 0006, section 4.4 and record 0007, section 9 (reason 34). */
#define RDCH_STEP_CLEARED                 0
#define RDCH_STEP_SETTING                 1
#define RDCH_STEP_COEXISTENCE             2
#define RDCH_STEP_PLATFORM                3
#define RDCH_STEP_CONTROLLER              4
#define RDCH_STEP_ACPI                    5
#define RDCH_STEP_RESOURCES               6
#define RDCH_STEP_IDENTIFY                7
#define RDCH_STEP_PROTOCOL                8
#define RDCH_STEP_HANDOFF                 9
#define RDCH_STEP_POWER                   10
#define RDCH_STEP_SYSTEM                  11
#define RDCH_STEP_OTHER                   12

#define RDCH_REASON_SETTING               1
#define RDCH_REASON_OTHER_DRIVER          2
#define RDCH_REASON_PLATFORM_INPUT_ACTIVE 3
#define RDCH_REASON_OTHER_TOUCHPAD_FILTER 4
#define RDCH_REASON_PLATFORM_ABSENT       10
#define RDCH_REASON_PLATFORM_TOO_OLD      11
#define RDCH_REASON_PCI_NOT_FOUND         12
#define RDCH_REASON_CONTROLLER_OPEN       13
#define RDCH_REASON_ACPI_OWNER_UNCERTAIN  14
#define RDCH_REASON_ACPI_INCOMPLETE       15
#define RDCH_REASON_ACPI_LIST_FULL        16
#define RDCH_REASON_ACPI_NOT_PRESENT      17
#define RDCH_REASON_HID_DESC_ADDR         18
#define RDCH_REASON_HID_DESC_INVALID      20
#define RDCH_REASON_HID_RESET             21
#define RDCH_REASON_HID_SETUP             22
#define RDCH_REASON_INTERRUPT_POLLED      23
#define RDCH_REASON_PS2_NO_DEVICE         30
#define RDCH_REASON_PS2_RESET             31
#define RDCH_REASON_PS2_PROTOCOL          32
#define RDCH_REASON_PS2_PROTOCOL_LOST     33
#define RDCH_REASON_PS2_NO_INTERRUPT      34 /* Resources: no interrupt from the PS/2 mouse port. */
#define RDCH_REASON_SMBUS_NO_HOST         40
#define RDCH_REASON_SMBUS_FIRMWARE        41
#define RDCH_REASON_SMBUS_PAD_ID          42
#define RDCH_REASON_SMBUS_PAD_MODEL       43
#define RDCH_REASON_SMBUS_NO_ANSWER       44
#define RDCH_REASON_SMBUS_PS2_NOT_RELEASED 45
#define RDCH_REASON_BOOT_LOADER           46
#define RDCH_REASON_NO_SENSOR             47
#define RDCH_REASON_SMBUS_F03_NOT_OPEN    48
#define RDCH_REASON_TOUCH_COLLECTION      50
#define RDCH_REASON_DEVICE_MODE           51
#define RDCH_REASON_SERIAL_NO_ANSWER      55
#define RDCH_REASON_SERIAL_DEBUG_PORT     56 /* Resources: the port carries the debug copy (/COM1). */
#define RDCH_REASON_LOWER_START           60
#define RDCH_REASON_NO_RESOURCES          61
#define RDCH_REASON_INTERRUPT_CONNECT     62
#define RDCH_REASON_NO_MEMORY             63
#define RDCH_REASON_CLASS_CONNECT         64
#define RDCH_REASON_OTHER                 99

#define RDCH_RF_F_FALLBACK                (1UL << 0)
#define RDCH_RF_F_RETRYING                (1UL << 1)
#define RDCH_RF_F_PLATFORM_ABSENT         (1UL << 2)
#define RDCH_RF_F_TEST                    (1UL << 3)
#define RDCH_INTERRUPT_GPIO (1UL << 31)
#define RDCH_INTERRUPT_POLLED (1UL << 30)

#define RDCH_ONCE_MAX 16U
/* Record 0006, section 4.6, with extra codes for controller and protocol evidence
 * and the I2C interface version in record 0007, sections 9 and 7. */
#define RDCH_VALUE_I2C_HID                1
#define RDCH_VALUE_SMBUS                  2
#define RDCH_VALUE_SMBUS_TOUCHPAD         3
#define RDCH_VALUE_PS2                    4
#define RDCH_VALUE_PS2_TOUCHPAD           5
#define RDCH_VALUE_DISABLE_MOUSE          6
#define RDCH_VALUE_DISABLE_KEYBOARD       7
#define RDCH_VALUE_ACPI_STA               8
#define RDCH_VALUE_CRS_I2C_ADDR           9
#define RDCH_VALUE_CRS_I2C_SPEED          10
#define RDCH_VALUE_DSM_DESC_REG           11
#define RDCH_VALUE_ACPI_TABLES_READ       12
#define RDCH_VALUE_ACPI_TABLES_LISTED     13
#define RDCH_VALUE_ACPI_OWNER_CANDIDATES  14
#define RDCH_VALUE_PS2_IDENTIFY           15
#define RDCH_VALUE_SYN_CAPS               16
#define RDCH_VALUE_SYN_EXT_CAPS           17
#define RDCH_VALUE_ELAN_FIRMWARE          18
#define RDCH_VALUE_ALPS_SIGNATURE         19
#define RDCH_VALUE_PROTOCOL               20
#define RDCH_VALUE_SMBUS_HOST_STATUS      21
#define RDCH_VALUE_SMBUS_HOST_CONFIG      22
#define RDCH_VALUE_SMBUS_HOST_NOTIFY      23
#define RDCH_VALUE_PLATFORM_VERSION       24
#define RDCH_VALUE_PLATFORM_CAPS          25
#define RDCH_VALUE_KBC_COMMAND_BYTE       26 /* Retired. May occur in earlier records. */
#define RDCH_VALUE_PCI_ID                 27
#define RDCH_VALUE_I2C_IF_VERSION         28
#define RDCH_VALUE_TOUCH_ENABLE           29

/* Record 0006, section 5. */
#define RDCH_EV_BYTES                     0
#define RDCH_EV_VERSION                   4
#define RDCH_EV_INDEX                     8
#define RDCH_EV_FUNCTION                  12
#define RDCH_EV_PROTOCOL                  16
#define RDCH_EV_STATE                     20
#define RDCH_EV_REASON                    24
#define RDCH_EV_ROUTE                     28
#define RDCH_EV_CAPS                      32
#define RDCH_EV_CONTACTS                  36
#define RDCH_EV_BUTTONS                   40
#define RDCH_EV_X_MIN                     44
#define RDCH_EV_X_MAX                     48
#define RDCH_EV_Y_MIN                     52
#define RDCH_EV_Y_MAX                     56
#define RDCH_EV_X_RES                     60
#define RDCH_EV_Y_RES                     64
#define RDCH_EV_WIDTH                     68
#define RDCH_EV_HEIGHT                    72
#define RDCH_EV_FW1                       76
#define RDCH_EV_FW2                       80
#define RDCH_EV_FW3                       84
#define RDCH_EV_FW4                       88
#define RDCH_EV_COMPANION                 92
#define RDCH_EV_COMPANION_ADDR            96
#define RDCH_EV_COMPANION_PCI             100
#define RDCH_EV_PCI_LOC                   104
#define RDCH_EV_PCI_ID                    108
#define RDCH_EV_BUS_ADDR                  112
#define RDCH_EV_INTERRUPT                 116
#define RDCH_EV_ACPI_STA                  120
#define RDCH_EV_RESERVED                  124
#define RDCH_EV_PNP_ID                    128
#define RDCH_EV_MODEL                     144
#define RDCH_EV_ACPI_PATH                 176
#define RDCH_EV_AUX_LOST_EDGES             224
#define RDCH_EV_RESERVED_TAIL             228
#define RDCH_EV_SIZE 256U
#define RDCH_EV_MAX 16U
#define RDCH_EV_MODEL_SIZE 32U

#define RDCH_STATE_SERVED                 1
#define RDCH_STATE_FALLBACK               2
#define RDCH_STATE_DECLINED               3
#define RDCH_STATE_OTHER_DRIVER           4
#define RDCH_STATE_LEFT_TO_WINDOWS        5
#define RDCH_STATE_STOPPED                6
#define RDCH_PROTOCOL_PS2                 1
#define RDCH_PROTOCOL_INTELLIMOUSE        2
#define RDCH_PROTOCOL_EXPLORER            3
#define RDCH_PROTOCOL_SYNAPTICS           4
#define RDCH_PROTOCOL_ALPS                5
#define RDCH_PROTOCOL_ELAN                6
#define RDCH_PROTOCOL_TRACKPOINT          7
#define RDCH_PROTOCOL_RMI4_SMBUS          8
#define RDCH_PROTOCOL_ELAN_SMBUS          9
#define RDCH_PROTOCOL_I2C_TOUCHPAD        10
#define RDCH_PROTOCOL_I2C_MOUSE           11
#define RDCH_PROTOCOL_I2C_KEYBOARD        12
#define RDCH_PROTOCOL_I2C_TOUCHSCREEN     13
#define RDCH_PROTOCOL_I2C_PEN             14
#define RDCH_PROTOCOL_USB_TOUCH           15
#define RDCH_PROTOCOL_SERIAL_TOUCH        16
#define RDCH_ROUTE_PS2                    1
#define RDCH_ROUTE_SMBUS                  2
#define RDCH_ROUTE_PS2_TO_SMBUS           3
#define RDCH_ROUTE_PLATFORM_I2C           4
#define RDCH_ROUTE_USB                    5
#define RDCH_ROUTE_SERIAL                 6
#define RDCH_COMPANION_NONE               0
#define RDCH_COMPANION_SMBUS              1
#define RDCH_COMPANION_I2C                2
#define RDCH_CAP_CLICKPAD                 (1UL << 0)
#define RDCH_CAP_SEPARATE_BUTTONS         (1UL << 1)
#define RDCH_CAP_MIDDLE_BUTTON            (1UL << 2)
#define RDCH_CAP_MULTITOUCH               (1UL << 3)
#define RDCH_CAP_PALM_WIDTH               (1UL << 4)
#define RDCH_CAP_PRESSURE                 (1UL << 5)
#define RDCH_CAP_STICK_PASSTHROUGH        (1UL << 6)
#define RDCH_CAP_HORIZONTAL_WHEEL         (1UL << 7)
#define RDCH_CAP_HYBRID                   (1UL << 8)
#define RDCH_CAP_PEN                      (1UL << 9)
#define RDCH_CAP_ASSUMED_SIZE             (1UL << 10)

/* Record 0006, sections 3 and 8.2. */
#define RDCH_LG_MAGIC                     0
#define RDCH_LG_VERSION                   4
#define RDCH_LG_BYTES                     8
#define RDCH_LG_DRIVER                    12
#define RDCH_LG_DRIVER_VER                16
#define RDCH_LG_LEVEL                     20
#define RDCH_LG_LEVEL_READ                24
#define RDCH_LG_FLAGS                     28
#define RDCH_LG_RING_SIZE                 32
#define RDCH_LG_DROPPED                   36
#define RDCH_LG_HEAD_OFFSET               40
#define RDCH_LG_HEAD_BYTES                44
#define RDCH_LG_RING_OFFSET               48
#define RDCH_LG_RING_BYTES                52
#define RDCH_LG_REFUSALS                  56
#define RDCH_LG_UPTIME_MS                 60
#define RDCH_LG_SIZE 64U
#define RDCH_HEAD_SIZE 2048U
#ifdef RDCH_I2C_TRACE
#define RDCH_LOG_RING_SIZE (1024UL * 1024UL)
#else
#define RDCH_LOG_RING_SIZE 16384U
#endif
#define RDCH_VXD_RING_SIZE RDCH_LOG_RING_SIZE

#define RDCH_LG_F_FULL                    (1UL << 0)
#define RDCH_LG_F_HEAD_FULL               (1UL << 1)
#define RDCH_LG_F_DEBUG_COPY              (1UL << 2)
#define RDCH_LG_F_TEST                    (1UL << 3)
/* Get diagnostics only: bits 8 to 15 mark current-start records in answer order. */
#define RDCH_LG_F_ORIGIN                  (1UL << 4)
#define RDCH_LG_ORIGIN_SHIFT              8
/* Record 0006, 3.2: three levels, as rdc-usb-windows (maintainers). */
#define RDCH_LEVEL_OFF                    0
#define RDCH_LEVEL_NORMAL                 1  /* default: errors and information */
#define RDCH_LEVEL_DIAG                   2  /* also protocol steps and per-report lines */
#define RDCH_LEVEL_MAX                    RDCH_LEVEL_DIAG

enum rdch_read_result {
    RDCH_READ_INVALID, RDCH_READ_OK, RDCH_READ_UNKNOWN
};

struct rdch_identity {
    rdch_u32 driver, function, pci_loc, bus_addr;
    char acpi_path[RDCH_PATH_SIZE];
    char pnp_hid[RDCH_PNP_SIZE];
};

struct rdch_value {
    rdch_u32 code, value;
};

/* Decoded fields. Fixed-width strings may occupy the whole field. */
struct rdch_refusal {
    struct rdch_identity id;
    rdch_u32 driver_ver, uptime_ms, step, reason, status, detail, detail2;
    rdch_u32 flags, attempt, waited_ms, wait_limit_ms, pci_id, pci_class;
    rdch_u32 bus_speed_khz, irq_line, hid_ids, hid_version, ps2_id, acpi_sta;
    rdch_u32 value_count;
    char pnp_cid[RDCH_PNP_SIZE];
    struct rdch_value values[RDCH_RF_VALUE_MAX];
    char text[RDCH_RF_TEXT_SIZE];
};

/* Use the masks to distinguish unused slots from cleared records. */
struct rdch_slots {
    rdch_u8 record[RDCH_RF_SLOTS][RDCH_RF_SIZE];
    unsigned present, dirty;
    rdch_u32 overwritten;
    unsigned current; /* Slots written during this start, independent of flushes. */
};

struct rdch_once_entry {
    struct rdch_identity id;
    rdch_u32 reason;
};

struct rdch_once {
    struct rdch_once_entry entry[RDCH_ONCE_MAX];
    unsigned count;
};

struct rdch_evidence {
    rdch_u32 index, function, protocol, state, reason, route, caps;
    rdch_u32 contacts, buttons;
    rdch_u32 x_min, x_max, y_min, y_max; /* Logical range, raw words. */
    rdch_u32 x_res, y_res, width, height, fw1, fw2, fw3, fw4;
    rdch_u32 companion, companion_addr, companion_pci;
    rdch_u32 pci_loc, pci_id, bus_addr, irq_line, acpi_sta, aux_lost_edges;
    char pnp_id[RDCH_PNP_SIZE], model[RDCH_EV_MODEL_SIZE];
    char acpi_path[RDCH_PATH_SIZE];
};

struct rdch_evidence_table {
    rdch_u8 entry[RDCH_EV_MAX][RDCH_EV_SIZE];
    unsigned count;
};

struct rdch_log_head {
    rdch_u32 level, level_read, bytes;
    int full;
    char text[RDCH_HEAD_SIZE];
};

struct rdch_log_info {
    rdch_u32 driver, driver_ver, uptime_ms, flags;
    rdch_u32 ring_size, ring_bytes;
    /* Monotonic (or saturated), or RDCH_UNKNOWN if unavailable. */
    rdch_u32 ring_total;
};

#if defined(RDC_NT_SERIAL) || defined(RDCTSER_TEST)
#define RDCH_LOG_RING_BYTES 8192U
#else
#define RDCH_LOG_RING_BYTES RDCH_LOG_RING_SIZE
#endif
#if !RDCH_LOG_RING_BYTES || (RDCH_LOG_RING_BYTES & (RDCH_LOG_RING_BYTES - 1U))
#error RDCH_LOG_RING_BYTES must be a power of two
#endif

/* The host serializes appends and copies. A short copy returns the newest
 * requested bytes in chronological order. */
struct rdch_log_ring {
    rdch_u32 pos, bytes;
    char text[RDCH_LOG_RING_BYTES];
};

void rdch_ring_init(struct rdch_log_ring *ring);
void rdch_ring_append(struct rdch_log_ring *ring, const char *text, rdch_u32 n);
rdch_u32 rdch_ring_copy(const struct rdch_log_ring *ring, char *dst, rdch_u32 max);

/* Write the header and, when the whole answer fits, the head. Return the
 * full answer size, the header size for a short answer, or zero. */
rdch_u32 rdch_log_prefix(rdch_u8 *dst, rdch_u32 size,
                         const struct rdch_log_head *head,
                         const struct rdch_log_info *info);

typedef void (*rdch_log_copy_fn)(char *dst, rdch_u32 max, rdch_u32 *outlen);

rdch_u16 rdch_get16(const rdch_u8 *src);
rdch_u32 rdch_get32(const rdch_u8 *src);
void rdch_put16(rdch_u8 *dst, rdch_u16 value);
void rdch_put32(rdch_u8 *dst, rdch_u32 value);

void rdch_refusal_write(rdch_u8 *dst, const struct rdch_refusal *record);
int rdch_refusal_remove_ccb(rdch_u8 *raw); /* Call after validating the record. */
enum rdch_read_result rdch_refusal_read(struct rdch_refusal *record,
                                       const rdch_u8 *src, rdch_u32 size);
int rdch_same_identity(const struct rdch_identity *a,
                       const struct rdch_identity *b);

/* Zero-initialize the tables. Serialize their use in the host. */
/* Collectors with an additional in-memory identity keep it beside the wire slots.
 * Pass NULL for a wire-only lookup. A missing match returns RDCH_RF_SLOTS,
 * which asks the writer to choose a slot and the clearer to leave slots alone. */
unsigned rdch_find_refusal(const struct rdch_slots *slots, const struct rdch_identity *id,
                           const rdch_u32 *detection_ids, rdch_u32 detection_id);
unsigned rdch_store_refusal(struct rdch_slots *slots, const struct rdch_refusal *record,
                            unsigned slot);
int rdch_clear_refusal(struct rdch_slots *slots, const struct rdch_identity *id,
                       unsigned slot, rdch_u32 driver_ver, rdch_u32 uptime_ms);
unsigned rdch_record_refusal(struct rdch_slots *slots,
                             const struct rdch_refusal *record);
/* Also forgets the successful identity's once-per-reason entries. */
int rdch_record_started(struct rdch_slots *slots, struct rdch_once *once,
                        const struct rdch_identity *id, rdch_u32 driver_ver,
                        rdch_u32 uptime_ms);
int rdch_first_reason(struct rdch_once *once, const struct rdch_identity *id,
                      rdch_u32 reason);

void rdch_evidence_write(rdch_u8 *dst, const struct rdch_evidence *entry);
enum rdch_read_result rdch_evidence_read(struct rdch_evidence *entry,
                                        const rdch_u8 *src, rdch_u32 size);
int rdch_evidence_add(struct rdch_evidence_table *table,
                      const struct rdch_evidence *entry);

void rdch_log_init(struct rdch_log_head *head, rdch_u32 level_read);
int rdch_log_set_level(struct rdch_log_head *head, rdch_u32 level);
int rdch_log_allows(const struct rdch_log_head *head, rdch_u32 level);
/* Offer text only after the level check. */
void rdch_log_capture(struct rdch_log_head *head, const char *line, rdch_u32 n);

/* Keep the head and ring snapshot stable through the copy. The callback
 * returns the oldest-first snapshot, with info->ring_bytes bytes.
 * Return bytes written, or zero if the buffer cannot hold the header.
 * For a short answer the caller gets the required length in BYTES. */
rdch_u32 rdch_log_answer(rdch_u8 *dst, rdch_u32 size,
                        const struct rdch_log_head *head,
                        const struct rdch_log_info *info, rdch_log_copy_fn copy);
rdch_u32 rdch_diagnostics_answer(rdch_u8 *dst, rdch_u32 size,
                                const struct rdch_log_head *head,
                                const struct rdch_log_info *info,
                                const struct rdch_slots *slots);

/* Record 0007, section 10.4. Eight little-endian dwords, then
 * blocks of (type, payload length, payload), with no padding. */
#define RDCH_SN_MAGIC_RHSN 0x4e534852UL
#define RDCH_SN_SIZE 32U
#define RDCH_SN_BLOCK_SIZE 8U
#define RDCH_SN_F_QUERY_DROPPED 1U
#define RDCH_SN_PS2_ID       1U
#define RDCH_SN_PS2_QUERY    2U
#define RDCH_SN_PS2_8042     3U /* First word reserved as RDCH_UNKNOWN. */
#define RDCH_SN_PS2_STATE    4U
#define RDCH_SN_PS2_PACKETS  5U
#define RDCH_SN_SMB_RMI      6U
#define RDCH_SN_SMB_ELAN     7U
#define RDCH_SN_SMB_HOST     8U
#define RDCH_SN_SMB_REPORTS  9U

/* Device report, record 0016, sections 5.2 and 5.3. */
#define RDCH_SN_IDENTITY       10U
#define RDCH_SN_HID_DESC       11U
#define RDCH_SN_REPORT_DESC    12U
#define RDCH_SN_PRESENTED_DESC 13U
#define RDCH_SN_USB_DEVICE     14U
#define RDCH_SN_USB_CONFIG     15U
#define RDCH_SN_FEATURES       16U
#define RDCH_SN_BINDING        17U
#define RDCH_SN_TRANSFER       18U
#define RDCH_SN_SERIAL         19U
#define RDCH_SN_PLATFORM       20U
#define RDCH_SN_DRIVER         21U
#define RDCH_SN_CALIB          22U
#define RDCH_SN_REFUSED_START  23U
#define RDCH_SN_INVENTORY      24U
#define RDCH_SN_HID_REPORTS    25U
#define RDCH_SN_PROFILE        26U /* record 0030 section 5.3: the USB touch profile row */
#define RDCH_SN_TYPE_LAST      RDCH_SN_PROFILE

/* RDCH_SN_PROFILE: the row of the profile table a USB touch node is served by */
#define RDCH_SN_PROFILE_SIZE    116U
#define RDCH_SN_PROF_VID        0U  /* u16 */
#define RDCH_SN_PROF_PID        2U  /* u16 */
#define RDCH_SN_PROF_MI         4U  /* u16: the row's interface, FFFFh whole, FFFEh any */
#define RDCH_SN_PROF_CLASS      6U  /* u16: the row's interface class, FFFFh any */
#define RDCH_SN_PROF_TRANSPORT  8U  /* u8: 1 hid, 2 vendor, 3 vendor bulk */
#define RDCH_SN_PROF_NODE_MI    9U  /* u8: the node's interface, 0 with F_WHOLE or F_NODE */
#define RDCH_SN_PROF_NODE_CLASS 10U /* u8: the class of the interface served, 0 unless F_CLASS */
#define RDCH_SN_PROF_FLAGS      11U /* u8: RDCH_SN_PROF_F_* */
#define RDCH_SN_PROF_QUIRKS     12U /* u32 */
#define RDCH_SN_PROF_DECODER    16U /* RDCH_SN_PROF_TEXT bytes, NUL padded */
#define RDCH_SN_PROF_START      32U /* RDCH_SN_PROF_TEXT bytes, NUL padded */
#define RDCH_SN_PROF_SOURCE     48U /* RDCH_SN_PROF_SOURCE_MAX bytes, NUL padded */
/* a vendor packet panel (transports 2 and 3); zero for the others */
#define RDCH_SN_PROF_PACKETS    96U  /* u32: packets that gave a frame */
#define RDCH_SN_PROF_DROPPED    100U /* u32: reads or packets dropped */
#define RDCH_SN_PROF_LOST       104U /* u32: frames beyond one read's room */
#define RDCH_SN_PROF_ACK_FAILED 108U /* u32: NEXIO acknowledgements that failed */
#define RDCH_SN_PROF_FIRMWARE   112U /* u8 known, u8 major, u8 minor, u8 zero (3M) */
#define RDCH_SN_PROF_TEXT       16U
#define RDCH_SN_PROF_SOURCE_MAX 48U
#define RDCH_SN_PROF_F_DEFAULT  1U  /* no row matched: the default profile */
#define RDCH_SN_PROF_F_TEST     2U  /* a test-only row */
#define RDCH_SN_PROF_F_CLASS    4U  /* NODE_CLASS was read: FFh is the vendor class */
#define RDCH_SN_PROF_F_WHOLE    8U  /* the node is the whole device, not a function */
#define RDCH_SN_PROF_F_NODE     16U /* the node's hardware ids were not read: scope unknown */

#define RDCH_SN_MAX 16384U
#define RDCH_SN_F_DROPPED 2U
#define RDCH_SN_F_REFUSED 4U
#define RDCH_SN_F_DROPPED_25 0x0100U
#define RDCH_SN_F_DROPPED_13 0x0200U
#define RDCH_SN_F_ORDINARY   0x0400U /* saved at level 1 from a level-2 answer */
#define RDCH_SN_SCOPE_DRIVER 0xFFFFFFFFUL
#define RDCH_SN_REPORT_DESC_MAX 4096U
#define RDCH_SN_CONFIG_MAX 1024U
#define RDCH_SN_FEATURE_MAX 64U
#define RDCH_SN_FEATURE_COUNT 8U
#define RDCH_SN_REPORT_MAX 128U
#define RDCH_SN_REPORT_COUNT 16U
#define RDCH_SN_INVENTORY_COUNT 32U
#define RDCH_SN_INVENTORY_ENTRY 100U
#define RDCH_SN_PATH_COUNT 32U
#define RDCH_SN_PATH_SIZE 48U
#define RDCH_SN_REFUSED_MAX 8192U
#define RDCH_SN_REFUSED_VALUE_MAX 8232U
#define RDCH_SN_HID_DESC_SIZE 30U
#define RDCH_SN_HID_DESC_DATA 0U
#define RDCH_SN_USB_DEVICE_SIZE 18U
#define RDCH_SN_USB_DEVICE_DATA 0U
#define RDCH_SN_BINDING_SIZE 84U
#define RDCH_SN_TRANSFER_SIZE 32U
#define RDCH_SN_SERIAL_SIZE 24U
#define RDCH_SN_PLATFORM_SIZE 24U
#define RDCH_SN_DOS_PATH_MAX 80U
#define RDCH_SN_CAL_TERMS_MAX 16U
#define RDCH_SN_ID_ACPI_SIZE 100U
#define RDCH_SN_DESC_CUT 1U
#define RDCH_SN_DESC_FAILED 2U
#define RDCH_SN_DESC_NOW 4U
#define RDCH_SN_CFG_CUT 1U
#define RDCH_SN_BIND_KEYBOARD 1U
#define RDCH_SN_CAL_REQUIRED 1U
#define RDCH_SN_CAL_VALID 2U
#define RDCH_SN_CAL_CRC_VALID 4U
#define RDCH_SN_CAL_PENDING 8U
#define RDCH_SN_REPORT_CUT 1U
#define RDCH_SN_DROP_REPORTS 1U
#define RDCH_SN_DROP_PRESENTED 2U

#define RDCH_SN_ID_ROUTE 0U
#define RDCH_SN_ID_FLAGS 4U
#define RDCH_SN_ID_ROUTE_DATA 8U

#define RDCH_SN_ID_USB_VID 0U
#define RDCH_SN_ID_USB_PID 2U
#define RDCH_SN_ID_USB_BCD 4U
#define RDCH_SN_ID_USB_INTERFACE 6U
#define RDCH_SN_ID_USB_CLASS 7U
#define RDCH_SN_ID_USB_SUBCLASS 8U
#define RDCH_SN_ID_USB_PROTOCOL 9U
#define RDCH_SN_ID_USB_CONFIG 10U
#define RDCH_SN_ID_USB_SPEED 11U
#define RDCH_SN_ID_USB_ALTERNATE 12U
#define RDCH_SN_ID_USB_ENDPOINT 13U
#define RDCH_SN_ID_USB_SIZE 14U
#define RDCH_SN_USB_UNKNOWN 255U

#define RDCH_SN_ID_I2C_ADDRESS 0U
#define RDCH_SN_ID_I2C_SPEED 2U
#define RDCH_SN_ID_I2C_REGISTER 6U

#define RDCH_SN_ID_PS2_PORT 0U
#define RDCH_SN_ID_PS2_IRQ 4U
#define RDCH_SN_ID_PS2_SIZE 8U

#define RDCH_SN_ID_SMB_ADDRESS 0U
#define RDCH_SN_ID_SMB_PCI 2U

#define RDCH_SN_ID_SERIAL_PORT 0U
#define RDCH_SN_ID_SERIAL_IRQ 2U
#define RDCH_SN_ID_SERIAL_BAUD 3U
#define RDCH_SN_ID_SERIAL_BITS 7U
#define RDCH_SN_ID_SERIAL_PARITY 8U
#define RDCH_SN_ID_SERIAL_STOP 9U

#define RDCH_SN_ID_ACPI_HID 0U
#define RDCH_SN_ID_ACPI_CID 16U
#define RDCH_SN_ID_ACPI_STA 48U
#define RDCH_SN_ID_ACPI_PATH 52U

#define RDCH_SN_DESC_DECLARED 0U
#define RDCH_SN_DESC_FLAGS 4U
#define RDCH_SN_DESC_STATUS 8U
#define RDCH_SN_DESC_DATA 12U

#define RDCH_SN_CFG_DECLARED 0U
#define RDCH_SN_CFG_FLAGS 4U
#define RDCH_SN_CFG_DATA 8U

#define RDCH_SN_FEAT_ID 0U
#define RDCH_SN_FEAT_LENGTH 1U
#define RDCH_SN_FEAT_PAGE 2U
#define RDCH_SN_FEAT_USAGE 4U
#define RDCH_SN_FEAT_RESERVED 6U
#define RDCH_SN_FEAT_STATUS 8U
#define RDCH_SN_FEAT_DATA 12U

#define RDCH_SN_BIND_MODE 0U
#define RDCH_SN_BIND_PAGE 4U
#define RDCH_SN_BIND_USAGE 8U
#define RDCH_SN_BIND_ID 12U
#define RDCH_SN_BIND_READ 16U
#define RDCH_SN_BIND_LONGEST 20U
#define RDCH_SN_BIND_CONTACTS 24U
#define RDCH_SN_BIND_SERVED 28U
#define RDCH_SN_BIND_FIELDS 32U
#define RDCH_SN_BIND_IGNORED 76U
#define RDCH_SN_BIND_FLAGS 80U

#define RDCH_SN_XFER_COMPLETED 0U
#define RDCH_SN_XFER_DELIVERED 4U
#define RDCH_SN_XFER_SHORT 8U
#define RDCH_SN_XFER_LONG 12U
#define RDCH_SN_XFER_UNKNOWN_ID 16U
#define RDCH_SN_XFER_FAILURES 20U
#define RDCH_SN_XFER_STATUS 24U
#define RDCH_SN_XFER_LONGEST 28U

#define RDCH_SN_SER_PROTOCOL 0U
#define RDCH_SN_SER_CHECK 4U
#define RDCH_SN_SER_BYTES 8U
#define RDCH_SN_SER_FRAMES 12U
#define RDCH_SN_SER_ERRORS 16U
#define RDCH_SN_SER_RESYNCS 20U

#define RDCH_SN_PLAT_INTERFACE 0U
#define RDCH_SN_PLAT_CAPS 4U
#define RDCH_SN_PLAT_VERSION 8U
#define RDCH_SN_PLAT_PAIRING 12U
#define RDCH_SN_PLAT_CONTROLLERS 16U
#define RDCH_SN_PLAT_CLAIMED 20U

#define RDCH_SN_DRV_CODE 0U
#define RDCH_SN_DRV_VERSION 4U
#define RDCH_SN_DRV_BUILD 8U
#define RDCH_SN_DRV_FLAVOUR 12U
#define RDCH_SN_DRV_OPTIONS 16U
#define RDCH_SN_DRV_DEVICES 20U
#define RDCH_SN_DRV_UPTIME 24U
#define RDCH_SN_DRV_PATH 28U

#define RDCH_SN_CAL_MODE 0U
#define RDCH_SN_CAL_POINTS 4U
#define RDCH_SN_CAL_REVISION 8U
#define RDCH_SN_CAL_CRC 12U
#define RDCH_SN_CAL_ROTATION 16U
#define RDCH_SN_CAL_FLAGS 20U
#define RDCH_SN_CAL_TERMS 24U
#define RDCH_SN_CAL_STORE_STATE 24U
#define RDCH_SN_CAL_STORE_UNKNOWN 0U
#define RDCH_SN_CAL_STORE_SAME 1U
#define RDCH_SN_CAL_STORE_DIFFERENT 2U
#define RDCH_SN_CAL_STORE_DAMAGED 3U
#define RDCH_SN_CAL_STORE_TERMS 28U
#define RDCH_SN_CAL_STORE_SIZE (RDCH_SN_CAL_STORE_TERMS + 4 * RDCH_SN_CAL_TERMS_MAX)

#define RDCH_SN_REF_STEP 0U
#define RDCH_SN_REF_REASON 4U
#define RDCH_SN_REF_DETAIL 8U
#define RDCH_SN_REF_DETAIL2 12U
#define RDCH_SN_REF_UPTIME 16U
#define RDCH_SN_REF_BLOCKS 20U

#define RDCH_SN_IMAGE_VXD 3U

#define RDCH_SN_ACPI_PARTIAL 0x00010000UL /* driver-scope snapshot flag */

#define RDCH_SN_INV_ACPI 1U
#define RDCH_SN_INV_I2C 2U
#define RDCH_SN_INV_SMB_CONTROLLER 3U
#define RDCH_SN_INV_SMB_ADDRESS 4U
#define RDCH_SN_INV_PASSTHROUGH 5U
#define RDCH_SN_INV_KEYBOARD 6U
#define RDCH_SN_INV_TAKEN 1U
#define RDCH_SN_INV_NOT_TAKEN 2U
#define RDCH_SN_INV_NO_ANSWER 3U
#define RDCH_SN_INV_RMI4 4U
#define RDCH_SN_INV_ELAN 5U
#define RDCH_SN_INV_NOT_TRIED 6U

#define RDCH_SN_INV_COUNT 0U
#define RDCH_SN_INV_ENTRIES 4U

#define RDCH_SN_INV_ENTRY_KIND 0U
#define RDCH_SN_INV_ENTRY_OUTCOME 4U
#define RDCH_SN_INV_ENTRY_REASON 8U
#define RDCH_SN_INV_ENTRY_PCI_LOCATION 12U
#define RDCH_SN_INV_ENTRY_PCI_ID 16U
#define RDCH_SN_INV_ENTRY_ADDRESS 20U
#define RDCH_SN_INV_ENTRY_REGISTER 22U
#define RDCH_SN_INV_ENTRY_SPEED 24U
#define RDCH_SN_INV_ENTRY_IRQ 28U
#define RDCH_SN_INV_ENTRY_STA 32U
#define RDCH_SN_INV_ENTRY_PATH 36U
#define RDCH_SN_INV_ENTRY_CID_COUNT 40U
#define RDCH_SN_INV_ENTRY_HID 44U
#define RDCH_SN_INV_ENTRY_CID 60U
#define RDCH_SN_INV_ENTRY_IDENTITY 92U

#define RDCH_SN_REPORT_LENGTH 0U
#define RDCH_SN_REPORT_FLAGS 2U
#define RDCH_SN_REPORT_DATA 4U

#define RDCH_SN_BIND_FIELD_SIZE 4U
#define RDCH_SN_BIND_FIELD_OFFSET 0U
#define RDCH_SN_BIND_FIELD_BITS 2U
#define RDCH_SN_BIND_TIP 0U
#define RDCH_SN_BIND_RANGE 1U
#define RDCH_SN_BIND_CONTACT_ID 2U
#define RDCH_SN_BIND_X 3U
#define RDCH_SN_BIND_Y 4U
#define RDCH_SN_BIND_WIDTH 5U
#define RDCH_SN_BIND_HEIGHT 6U
#define RDCH_SN_BIND_PRESSURE 7U
#define RDCH_SN_BIND_CONTACT_COUNT 8U
#define RDCH_SN_BIND_SCAN_TIME 9U
#define RDCH_SN_BIND_BUTTONS 10U

struct rdch_snapshot {
    rdch_u32 driver, index, function, flags, level;
};

struct rdch_snapshot_block {
    rdch_u32 type, length;
    const rdch_u8 *data;
};

/* Insufficient space for the complete answer yields only the header,
 * with the required size at offset 8. Below level 2 report blocks are omitted. */
rdch_u32 rdch_snapshot_write(rdch_u8 *dst, rdch_u32 size,
                             const struct rdch_snapshot *snapshot,
                             const struct rdch_snapshot_block *blocks, unsigned count);
enum rdch_read_result rdch_snapshot_read(struct rdch_snapshot *snapshot,
                                         const rdch_u8 *src, rdch_u32 size,
                                         rdch_u32 *bytes);
enum rdch_read_result rdch_snapshot_next(struct rdch_snapshot_block *block,
                                         const rdch_u8 *src, rdch_u32 bytes,
                                         rdch_u32 *offset);

int rdch_usb_device_valid(const rdch_u8 *, unsigned);
/* Returns the validated prefix length in complete, excluding a partial child. */
int rdch_usb_config_valid(const rdch_u8 *, unsigned, rdch_u32, unsigned, unsigned *complete);

/* Validated payload view and bounded wire writers. */
int rdch_sn_model_id(const rdch_u8 *, unsigned);
int rdch_sn_namespace_path(const rdch_u8 *, unsigned);
int rdch_sn_keyboard_id(const rdch_u8 *);
enum rdch_read_result rdch_sn_block_read(const struct rdch_snapshot_block *,
                                        rdch_u32 expected_type);
unsigned rdch_sn_block_write(rdch_u8 *, unsigned, const struct rdch_snapshot_block *);
unsigned rdch_sn_report_write(rdch_u8 *, unsigned, const rdch_u8 *,
                              unsigned length, unsigned flags);
#endif
