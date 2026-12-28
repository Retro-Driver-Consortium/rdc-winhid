/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * i2cseq.h - the step programs of the I2C route (record 0031, section 2): ordered transport,
 * GPIO, ACPI and wait steps, kept as data in src/core and run by each I2C core with its own
 * platform calls. Nothing here touches a bus, a GPIO or ACPI.
 */
#ifndef I2CSEQ_H
#define I2CSEQ_H

#include "../../touch/core/twcore.h"

/* i2cs_step.op */
#define I2CS_END            0
#define I2CS_WRITE          1   /* data[0 .. n-1] to the target */
#define I2CS_READ           2   /* len bytes from the target */
#define I2CS_WRITE_READ     3   /* data[0 .. n-1], then len bytes (a repeated start) */
#define I2CS_WAIT           4   /* len milliseconds */
#define I2CS_RESET_ASSERT   5   /* the reset line to its active level */
#define I2CS_RESET_RELEASE  6
#define I2CS_RESET_INPUT    7   /* the reset line back to input (high impedance) */
#define I2CS_INT_OUTPUT     8   /* the interrupt line as an output at raw level value (record
                                   0031, P3); value I2CS_V_ADDR14: 1 when the target address
                                   is 14h, else 0 */
#define I2CS_INT_INPUT      9   /* the interrupt line back to input */
#define I2CS_SUPPLY_ON      10  /* the panel supplies on: _PS0 or nothing on ACPI (P6) */
#define I2CS_SUPPLY_OFF     11
#define I2CS_ACPI_PS0       12
#define I2CS_ACPI_PS3       13
#define I2CS_ACPI_INTO      14  /* the INTO method with value (P4) */
#define I2CS_ACPI_INTI      15  /* the INTI method (P4) */

#define I2CS_V_ADDR14       0xFF

/* i2cs_step.flags */
#define I2CS_F_OPTIONAL     0x01    /* a failure is logged and the program goes on */
#define I2CS_F_IF_RESET     0x02    /* only when the target has a reset line */
#define I2CS_F_IF_GPIO      0x04    /* only when the reset line is a plain GPIO (not ACPI's) */
#define I2CS_F_IF_NO_RESET  0x08    /* only when the target has no reset line */

struct i2cs_step {
    tw_u8  op;                      /* I2CS_* */
    tw_u8  value;                   /* INT_OUTPUT, ACPI_INTO */
    tw_u8  flags;                   /* I2CS_F_* */
    tw_u8  n;                       /* bytes in data */
    tw_u16 len;                     /* READ, WRITE_READ: bytes read; WAIT: milliseconds */
    const tw_u8 *data;              /* WRITE, WRITE_READ */
};

#endif
