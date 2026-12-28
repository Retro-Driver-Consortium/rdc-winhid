/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_MONSTREAM_H
#define RDCH_MONSTREAM_H
#include "serialwire.h"
#include "twcore.h"

struct mon_stream {
    const void *owner;
    rdch_u32 id, started, ended;
    unsigned consecutive;
    enum rdch_stream_state state;
};

void mon_stream_start(struct mon_stream *, const void *, rdch_u32, rdch_u32);
void mon_stream_tick(struct mon_stream *, rdch_u32);
void mon_stream_frame(struct mon_stream *, int, rdch_u32);
/* AUTO recognized the controller: the check that was waiting for it is verified */
void mon_stream_detected(struct mon_stream *, rdch_u32);
void mon_stream_port_busy(struct mon_stream *, rdch_u32);
void mon_stream_cancel(struct mon_stream *, rdch_u32);
void mon_stream_forget(struct mon_stream *);
int mon_stream_running(const struct mon_stream *);
struct rdch_cal_record;
int mon_serial_start_record(struct rdch_cal_record *, const rdch_u8 *, int size,
                            int backup, unsigned protocol, rdch_u32 baud);
int mon_serial_readback(const rdch_u8 *, int, const rdch_u8 *, rdch_u8 *);
int mon_serial_byte(struct tw_ser *, tw_u8, struct tw_frame *);
#endif
