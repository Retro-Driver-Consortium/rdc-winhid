/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PLATGEN_H
#define PLATGEN_H

#include "platfloor.h"

enum platgen_family { PLATGEN_DOS, PLATGEN_VXD386, PLATGEN_VXD9X };
enum platgen_gen {
    PLATGEN_ABSENT, PLATGEN_INPUT, PLATGEN_INTERIM, PLATGEN_CLIENT_FREE,
    PLATGEN_DEVELOPMENT, PLATGEN_UNKNOWN
};
enum platgen_fn {
    PLATGEN_FN_PS2, PLATGEN_FN_SMBUS, PLATGEN_FN_I2C, PLATGEN_FN_TOUCHPAD
};
enum platgen_reason {
    PLATGEN_REASON_NONE, PLATGEN_REASON_ABSENT, PLATGEN_REASON_UNREADABLE,
    PLATGEN_REASON_BELOW_MARKER, PLATGEN_REASON_VALID_CLEAR,
    PLATGEN_REASON_INPUT_SET, PLATGEN_REASON_BIT4_UNDEFINED,
    PLATGEN_REASON_BUS_CLEAR, PLATGEN_REASON_INTREE_CLIENT,
    PLATGEN_REASON_DOS_BEFORE_CLIENT_FREE, PLATGEN_REASON_OPTS_UNREADABLE
};

enum platgen_i2c_hold {
    PLATGEN_I2C_HOLD_NONE, PLATGEN_I2C_HOLD_INPUT, PLATGEN_I2C_HOLD_NO_BUS,
    PLATGEN_I2C_HOLD_OLD, PLATGEN_I2C_HOLD_CLIENT
};

/* DOS: present if PL/AT answered, readable if the control block is non-null
 * and size >= 20, opts_readable if size >= 24.
 * VXD386: present if INT 2Fh 1684h returned an entry for 6D41h, readable
 * if V86 function 20h answered with the RDCP signature and PLAT_Get_Version
 * was called, opts_readable if the nested INT 2Fh read of the PLATDRV
 * control block succeeded with size >= 24.
 * VXD9X: present if Get_DDB(6D41h) found PLAT, readable if service 0 or
 * PM function 0 answered, opts_readable if the option words were read.
 * The version is from EAX of the version call or control block offset 4. */

struct platgen_word {
    unsigned char family, present, readable, opts_readable;
    unsigned short version;
    unsigned long caps, opts, opts2;
};

struct platgen_nt {
    unsigned char platnt, platps2, platsmb, plathidi, plati2c;
    unsigned char unreadable_mask; /* One bit per enum platgen_fn. */
};

enum platgen_gen platgen_classify_word(const struct platgen_word *w);
/* The evidence behind a generation or decision to hold a function. */
enum platgen_reason platgen_reason_word(const struct platgen_word *w);
/* Applies the coexist I2C gate to VXD9X words. The version floor
 * takes precedence over readability, validity and presence. For present
 * 9x words:
 * OLD: BELOW_MARKER, BIT4_UNDEFINED, and any UNREADABLE or VALID_CLEAR
 * word below the bit 4 floor.
 * NO_BUS: BUS_CLEAR, and any UNREADABLE or VALID_CLEAR word at or above
 * that floor.
 * CLIENT: INTREE_CLIENT.
 * INPUT: INPUT_SET or OPTS_UNREADABLE.
 * NONE: NONE.
 * ABSENT can yield OLD, NO_BUS, CLIENT or NONE under the same gate.
 *
 * For other families, NONE means platgen_serves(platgen_classify_word(w),
 * PLATGEN_FN_I2C, w) is 0 (ABSENT or CLIENT_FREE). When it is 1, the hold
 * is INPUT for INPUT, CLIENT for INTERIM and NO_BUS for UNKNOWN.
 */
enum platgen_i2c_hold platgen_i2c_hold(const struct platgen_word *w);
enum platgen_gen platgen_classify_nt(const struct platgen_nt *n);

/* Returns 1 when the platform serves or may serve the function. */
int platgen_serves(enum platgen_gen g, enum platgen_fn f,
                   const struct platgen_word *w);
int platgen_serves_nt(const struct platgen_nt *n, enum platgen_fn f);

enum platgen_component {
    PLATGEN_C_RDCHDRV, PLATGEN_C_RDCHID386, PLATGEN_C_RDCHIDVXD
};
enum platgen_level { PLATGEN_L_W0, PLATGEN_L_STEPB };

struct platgen_floor {
    unsigned char component;
    unsigned char level;
    unsigned long version_ms, version_ls;
};

/* A missing component and level pair fails closed. */
int platgen_at_level(const struct platgen_floor *table, unsigned count,
                     unsigned char component, unsigned char level,
                     unsigned long ms, unsigned long ls);

#endif
