/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_VXDSLOT_H
#define RDCH_VXDSLOT_H

/* The I2C places of the Status table of record 0013, section 3. */
#define HID_STATUS_I2C_SLOTS 4
#define HID_STATUS_I2C_FIRST 2U /* after PS/2 and SMBus */
/* The place among the I2C slots of a number hid_status_i2c_start returned;
 * HID_STATUS_I2C_SLOTS or more for any other number. */
#define HID_STATUS_I2C_LOCAL(slot) ((unsigned)(slot) - 1U - HID_STATUS_I2C_FIRST)

#endif
