/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef HID_I2C_CLIENT_H
#define HID_I2C_CLIENT_H

#include "i2cif.h"

int hid_i2c_connect(const struct i2c_bus_if *bus, u32 version);
int hid_i2c_retry(void);
int hid_i2c_connected(void);
void hid_i2c_core_start(void);
void hid_i2c_core_suspend(void);
void hid_i2c_poll(void);
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
/* Windows 98 and Me: no-GPIO devices are read from the input event. */
void hid_i2c_poll_event(void);
int hid_i2c_event_wanted(void);
void hid_i2c_set_event_input(int on);
void hid_i2c_reap_deferred(void);
/* Whether a device or a stop waits for application time. Interrupts are masked. */
int hid_i2c_appy_wanted(void);
#endif
int hid_i2c_discovery_due(void);
void hid_i2c_discover(void);
void hid_i2c_stop(void);
int hid_i2c_teardown_busy(void);
#ifdef HID_I2C_MODULE_KBD
void hid_i2c_again(void);           /* after a resume: every device is set up again */
#endif

#endif
