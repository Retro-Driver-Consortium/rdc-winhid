/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Generated from src/core/hid/kbdhold.tsv by gen_kbdhold.py. */
#ifndef KBDHOLD_TABLE_H
#define KBDHOLD_TABLE_H

#define KBDHOLD_KEY_COUNT 11
#define KBDHOLD_ROW_SIZE 30
#define KBDHOLD_RESULT_MASK 7
#define KBDHOLD_SUPPRESS_BIT 8
#define KBDHOLD_RULES 2
#define KBDHOLD_PHYSICAL_MAKE 2
#define KBDHOLD_PHYSICAL_BREAK 6
#define KBDHOLD_I2C_MAKE 10
#define KBDHOLD_I2C_BREAK 18
#define KBDHOLD_I2C_RESET 26

static const unsigned char kbdhold_table[KBDHOLD_KEY_COUNT][KBDHOLD_ROW_SIZE] = {
    { 0x00, 0x1D, /* LCtrl */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0x00, 0x2A, /* LShift */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0x00, 0x38, /* LAlt */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0xE0, 0x5B, /* LWin */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0xE0, 0x1D, /* RCtrl */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0x00, 0x36, /* RShift */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0xE0, 0x38, /* RAlt */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0xE0, 0x5C, /* RWin */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0x00, 0x3A, /* Caps */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0x00, 0x45, /* Num */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
    { 0x00, 0x46, /* Scroll */
      1, 1, 3, 3, 0, 0, 10, 10, 4, 5, 6, 7, 4, 5, 6, 7, 0, 9, 10, 11, 0, 9, 10, 11, 0, 9, 10, 11 },
};

#endif
