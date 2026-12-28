/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHPEER_H
#define RDCHPEER_H

#include <stddef.h>
#include <stdint.h>

/* Byte offsets, except that the three header references encode paragraphs. */
#define RDCH_PEER_SIGNATURE               0x42484452
#define RDCH_PEER_VERSION                 1
#define RDCH_PEER_MAX_SIZE                4096
#define RDCH_PEER_OFFSET_UNIT             16
#define RDCH_PEER_SIG_OFF                 0
#define RDCH_PEER_VERSION_OFF             4
#define RDCH_PEER_SIZE_OFF                6
#define RDCH_PEER_SETTINGS_REF_OFF        8
#define RDCH_PEER_CALIB_REF_OFF           9
#define RDCH_PEER_LOCK_REF_OFF            10
#define RDCH_PEER_RESERVED_OFF            11
#define RDCH_PEER_SETTINGS_SIZE_OFF       12
#define RDCH_PEER_CALIB_SIZE_OFF          14
#define RDCH_PEER_HEADER_SIZE             16
#define RDCH_PEER_SETTINGS_OFF            16
#define RDCH_PEER_SETTINGS_SEQ_OFF        16
#define RDCH_PEER_SETTINGS_DATA_OFF       18
#define RDCH_PEER_SETTINGS_SIZE           512
#define RDCH_PEER_CALIB_OFF               528
#define RDCH_PEER_CALIB_SIZE              256
#define RDCH_PEER_CALIB_COUNT             4
#define RDCH_PEER_CALIB_SLOT_SIZE         64
#define RDCH_PEER_LOCK_OFF                784
#define RDCH_PEER_LOCK_SEQ_OFF            784
#define RDCH_PEER_LOCK_FLAGS_OFF          786
#define RDCH_PEER_LOCK_SOURCE_OFF         787
#define RDCH_PEER_LOCK_RESERVED_OFF       788
#define RDCH_PEER_LOCK_SIZE               8
#define RDCH_PEER_EVIDENCE_OFF            792
#define RDCH_PEER_EVIDENCE_SEQ_OFF        792
#define RDCH_PEER_EVIDENCE_COUNT_OFF      794
#define RDCH_PEER_SNAPSHOT_SIZE_OFF       796
#define RDCH_PEER_EVIDENCE_RECORDS_OFF    798
#define RDCH_PEER_EVIDENCE_COUNT          16
#define RDCH_PEER_EVIDENCE_RECORD_SIZE    32
#define RDCH_PEER_SNAPSHOT_OFF            1310
#define RDCH_PEER_SNAPSHOT_MAX_SIZE       1024
#define RDCH_PEER_BLOCK_SIZE              2334

/* Settings payload starts with little-endian resident opts and opts2. */
#define RDCH_DOS_SETTINGS_OPTIONS_SIZE 6
#define RDCH_DOS_LOCK_SOURCE_BIOS 1

#pragma pack(push, 1)
struct rdch_peer_header {
    uint32_t sig;
    uint16_t version;
    uint16_t size;
    uint8_t settings_off;
    uint8_t calib_off;
    uint8_t lock_off;
    uint8_t reserved;
    uint16_t settings_size;
    uint16_t calib_size;
};

struct rdch_peer_lock {
    uint16_t seq;
    uint8_t flags;
    uint8_t source;
    uint8_t reserved[4];
};

struct rdch_peer_evidence {
    uint16_t seq;
    uint16_t count;
    uint16_t snapshot_size;
    uint8_t records[RDCH_PEER_EVIDENCE_COUNT][RDCH_PEER_EVIDENCE_RECORD_SIZE];
    uint8_t snapshot[RDCH_PEER_SNAPSHOT_MAX_SIZE];
};

struct rdch_peer_block {
    struct rdch_peer_header header;
    uint16_t settings_seq;
    uint8_t settings[RDCH_PEER_SETTINGS_SIZE - sizeof(uint16_t)];
    uint8_t calib[RDCH_PEER_CALIB_COUNT][RDCH_PEER_CALIB_SLOT_SIZE];
    struct rdch_peer_lock lock;
    struct rdch_peer_evidence evidence;
};
#pragma pack(pop)

#define RDCH_PEER_AT(type, field, offset) \
    (offsetof(struct type, field) == RDCH_PEER_##offset)

typedef char rdch_peer_header_layout[
    sizeof(struct rdch_peer_header) == RDCH_PEER_HEADER_SIZE &&
    RDCH_PEER_AT(rdch_peer_header, sig, SIG_OFF) &&
    RDCH_PEER_AT(rdch_peer_header, version, VERSION_OFF) &&
    RDCH_PEER_AT(rdch_peer_header, size, SIZE_OFF) &&
    RDCH_PEER_AT(rdch_peer_header, settings_off, SETTINGS_REF_OFF) &&
    RDCH_PEER_AT(rdch_peer_header, calib_off, CALIB_REF_OFF) &&
    RDCH_PEER_AT(rdch_peer_header, lock_off, LOCK_REF_OFF) &&
    RDCH_PEER_AT(rdch_peer_header, reserved, RESERVED_OFF) &&
    RDCH_PEER_AT(rdch_peer_header, settings_size, SETTINGS_SIZE_OFF) &&
    RDCH_PEER_AT(rdch_peer_header, calib_size, CALIB_SIZE_OFF) ? 1 : -1];

#define RDCH_PEER_PART_AT(part, type, field, offset) \
    (RDCH_PEER_##part##_OFF + offsetof(struct type, field) == RDCH_PEER_##offset)

typedef char rdch_peer_block_layout[
    sizeof(struct rdch_peer_block) == RDCH_PEER_BLOCK_SIZE &&
    RDCH_PEER_BLOCK_SIZE <= RDCH_PEER_MAX_SIZE &&
    RDCH_PEER_AT(rdch_peer_block, settings_seq, SETTINGS_SEQ_OFF) &&
    RDCH_PEER_SETTINGS_OFF == RDCH_PEER_SETTINGS_SEQ_OFF &&
    RDCH_PEER_AT(rdch_peer_block, settings, SETTINGS_DATA_OFF) &&
    RDCH_PEER_SETTINGS_OFF + RDCH_PEER_SETTINGS_SIZE == RDCH_PEER_CALIB_OFF &&
    RDCH_PEER_AT(rdch_peer_block, calib, CALIB_OFF) &&
    RDCH_PEER_CALIB_COUNT * RDCH_PEER_CALIB_SLOT_SIZE == RDCH_PEER_CALIB_SIZE &&
    RDCH_PEER_AT(rdch_peer_block, lock, LOCK_OFF) &&
    sizeof(struct rdch_peer_lock) == RDCH_PEER_LOCK_SIZE &&
    RDCH_PEER_PART_AT(LOCK, rdch_peer_lock, seq, LOCK_SEQ_OFF) &&
    RDCH_PEER_PART_AT(LOCK, rdch_peer_lock, flags, LOCK_FLAGS_OFF) &&
    RDCH_PEER_PART_AT(LOCK, rdch_peer_lock, source, LOCK_SOURCE_OFF) &&
    RDCH_PEER_PART_AT(LOCK, rdch_peer_lock, reserved, LOCK_RESERVED_OFF) &&
    RDCH_PEER_AT(rdch_peer_block, evidence, EVIDENCE_OFF) &&
    RDCH_PEER_PART_AT(EVIDENCE, rdch_peer_evidence, seq, EVIDENCE_SEQ_OFF) &&
    RDCH_PEER_PART_AT(EVIDENCE, rdch_peer_evidence, count, EVIDENCE_COUNT_OFF) &&
    RDCH_PEER_PART_AT(EVIDENCE, rdch_peer_evidence, snapshot_size, SNAPSHOT_SIZE_OFF) &&
    RDCH_PEER_PART_AT(EVIDENCE, rdch_peer_evidence, records, EVIDENCE_RECORDS_OFF) &&
    RDCH_PEER_PART_AT(EVIDENCE, rdch_peer_evidence, snapshot, SNAPSHOT_OFF) ? 1 : -1];

/* Latest complete evidence retained by the DOS core for diagnostics. */
extern const struct rdch_peer_evidence *rdch_peer_latest_evidence;

/* On failure the caller must discard the destination. */
int rdch_peer_read_evidence(const volatile struct rdch_peer_evidence *from,
                            struct rdch_peer_evidence *to);

#undef RDCH_PEER_PART_AT
#undef RDCH_PEER_AT

#endif
