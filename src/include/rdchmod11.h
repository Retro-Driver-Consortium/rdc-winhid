/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHMOD11_H
#define RDCHMOD11_H

#include <stddef.h>
#include <stdint.h>

/* Mirrors module interface 1.1 and is checked against the pinned winmod.h. */
#define PLAT_SVC_CAPS 10
#define PLAT_SVC_PEER 11
#define PLAT_MOD_IF_MINOR 1
#define WIN_RING_SRC_MOD_I2C 0x11
#define RDCH_MOD_PEER_FUNCTION 0x0B
#define RDCH_MOD_PEER_OWNER_BX 0x4452
#define RDCH_MOD_PEER_OWNER_CX 0x4843
#define RDCH_MOD_PEER_OWNER 0x48434452UL
#define RDCH_MOD_PEER_CLEAR_LENGTH 0
#define RDCH_MOD_PEER_SUCCESS 0
#define RDCH_MOD_PEER_REFUSED 0xFFFF
#define RDCH_MOD_PEER_SLOT_SIGNATURE 0x52454550UL /* bytes P E E R */
#define RDCH_MOD_PEER_SLOT_VERSION 1
#define RDCH_MOD_PEER_SLOT_SIZE 24
#define RDCH_MOD_CAPS_SIZE 8
#define RDCH_MOD_PEER_WINDOW 0x400000UL /* linear+length must lie in the core 4 MB window */
#define RDCH_MOD_CLIENT_FREE_VERSION 0x0123
#define RDCH_MOD_CLIENT_FREE_MASK 0x80000013UL
#define RDCH_MOD_CLIENT_FREE_WORD 0x80000002UL

#pragma pack(push, 1)
struct rdch_mod_caps {
    uint16_t version;
    uint16_t size;
    uint32_t word;
};

struct rdch_mod_peer_slot {
    uint32_t signature;
    uint16_t version;
    uint16_t size;
    uint32_t owner;
    uint32_t linear;
    uint32_t length;
    uint32_t generation;
};
#pragma pack(pop)

typedef char rdch_mod_caps_layout[
    sizeof(struct rdch_mod_caps) == 8 &&
    offsetof(struct rdch_mod_caps, version) == 0 &&
    offsetof(struct rdch_mod_caps, size) == 2 &&
    offsetof(struct rdch_mod_caps, word) == 4 ? 1 : -1];

typedef char rdch_mod_peer_slot_layout[
    sizeof(struct rdch_mod_peer_slot) == 24 &&
    offsetof(struct rdch_mod_peer_slot, signature) == 0 &&
    offsetof(struct rdch_mod_peer_slot, version) == 4 &&
    offsetof(struct rdch_mod_peer_slot, size) == 6 &&
    offsetof(struct rdch_mod_peer_slot, owner) == 8 &&
    offsetof(struct rdch_mod_peer_slot, linear) == 12 &&
    offsetof(struct rdch_mod_peer_slot, length) == 16 &&
    offsetof(struct rdch_mod_peer_slot, generation) == 20 ? 1 : -1];

#endif
