/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_CALRECORD_H
#define RDC_CALRECORD_H

#include "setupreal.h"
#include "../../win32/calcli/calsetup.h"
#include "../../win32/store/winstore.h"

struct real_calrecord {
    struct real_system *system;
    struct setup_workspace *work;
    struct setup_ports ports;
    struct setup_apply_port apply;
    struct setup_stamp stamp;
    void *mutex;
    unsigned long identity;
};

extern const struct rdch_receipt_io real_calibration_receipts;
int real_calrecord_open(struct real_calrecord *, struct real_system *,
                        struct setup_workspace *);
int real_calrecord_load(void *, struct cal_finish *, rdch_u32 *);
int real_calrecord_admit(void *);
void real_calrecord_leave(void *);
int real_calrecord_checkpoint(void *, const struct cal_finish *);
int real_calrecord_public_open(struct real_calrecord *, struct real_system *);
rdch_u32 real_calrecord_hosted_boot(void);
rdch_u32 real_calrecord_boot(struct real_calrecord *, int establish);
int real_calrecord_console(void);
const char *real_calrecord_serial(const struct setup_generation *, int modern);

#endif
