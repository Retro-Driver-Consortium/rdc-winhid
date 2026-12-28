/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_SERIALWIRE_H
#define RDCH_SERIALWIRE_H
#include "rdchdiag.h"

#define RDCH_SERIAL_PIPE "\\\\.\\pipe\\RdcHidSerial"
#define RDCH_SERIAL_ROOT "Software\\RDC\\WinHid\\Serial\\Parameters"
#define RDCH_SERIAL_MESSAGE 800
#define RDCH_SERIAL_REQUEST 8
#define RDCH_SERIAL_REPLY 4
#define RDCH_STREAM_MS 2000UL
#define RDCH_STREAM_KEEP_MS 30000UL

enum rdch_stream_state {
    RDCH_STREAM_RUNNING, RDCH_STREAM_VERIFIED, RDCH_STREAM_NO_FRAMES,
    RDCH_STREAM_CANCELLED, RDCH_STREAM_PORT_BUSY
};

struct rdch_pipe_request {
    rdch_u32 operation;
    unsigned length, capacity;
};

int rdch_pipe_request(struct rdch_pipe_request *, const rdch_u8 *, unsigned);
int rdch_pipe_reply(const rdch_u8 *, unsigned, unsigned, unsigned *, unsigned *);
enum rdch_pipe_connection {
    RDCH_PIPE_DROP, RDCH_PIPE_ONE_SHOT, RDCH_PIPE_KEEP
};
enum rdch_pipe_connection rdch_pipe_connection(int cross_session, int authorized, int framed);
int rdch_pipe_activity(int, rdch_u32, rdch_u32);
int rdch_pipe_authority(int, rdch_u32, rdch_u32, int);
int rdch_pipe_server(int, int, rdch_u32, rdch_u32);
int rdch_serial_parse(const char *, unsigned *, unsigned *, rdch_u32 *);
#endif
