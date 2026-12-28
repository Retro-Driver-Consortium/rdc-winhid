/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALLINK_H
#define RDCH_CALLINK_H
#include "../client.h"
#include "calcore.h"

enum cal_source {
    CAL_VXD, CAL_PS2, CAL_SMB, CAL_I2C, CAL_USB, CAL_TSER, CAL_SERIAL, CAL_SOURCE_COUNT
};

HANDLE cal_device_open(enum cal_source, int write);
void cal_device_close(enum cal_source, HANDLE);
void cal_device_link(struct cal_link *, enum cal_source, HANDLE *);
HANDLE cal_pipe_open(void);
int cal_pipe_call(void *, rdch_u32, const rdch_u8 *, unsigned, rdch_u8 *, unsigned, unsigned *);
#endif
