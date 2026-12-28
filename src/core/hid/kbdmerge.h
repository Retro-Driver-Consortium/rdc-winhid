/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Two keyboards that share one scan code stream (record 0001, section 8.2):
 * the PS/2 keyboard, seen as VKD receives its bytes, and the I2C keyboards
 * whose keys RDCHID forces. A key held on both goes up only when both have
 * let go, and no I2C byte goes between the bytes of a PS/2 E0 or E1 sequence.
 * All calls are made with interrupts disabled.
 */
#ifndef RDCH_KBDMERGE_H
#define RDCH_KBDMERGE_H

struct kbd_merge {
    unsigned char ps2[32], i2c[32];     /* held keys: set 1 code, +128 after E0 */
    unsigned char prefix;               /* an E0 is waiting for its code */
    unsigned char e1_left;              /* bytes left of an E1 sequence */
    unsigned char keyboards;            /* merging is on: 0 changes nothing */
};

#define KBM_PASS (-1)
#define KBM_DROP (-2)

/* A byte of the PS/2 keyboard. Returns KBM_PASS, KBM_DROP, or the byte to
   give VKD instead: a release after E0 that must not reach it becomes the
   fake shift release E0 AAh, which keyboard drivers discard. */
int kbm_ps2(struct kbd_merge *m, unsigned char code);
/* A whole key of an I2C keyboard (1, 2 or 6 bytes). Returns 0 when it is a
   release of a key the PS/2 keyboard still holds: nothing is sent then. */
int kbm_i2c(struct kbd_merge *m, const unsigned char *sc, unsigned n);
/* Nonzero while a PS/2 sequence is open. */
int kbm_blocked(const struct kbd_merge *m);

#endif
