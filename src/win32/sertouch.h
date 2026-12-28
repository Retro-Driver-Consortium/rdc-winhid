/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_SERTOUCH_H
#define RDCH_SERTOUCH_H

#include <windows.h>
#include "twcore.h"

struct serial_port {
    HANDLE handle, claim;
    DCB prior_dcb;
    COMMTIMEOUTS prior_timeouts;
    int restore;
    DWORD error;
};
enum port_result { PORT_FAILED, PORT_OPEN, PORT_BUSY };

typedef BOOL (WINAPI *ser_cancel_fn)(HANDLE);
struct tagINPUT;
typedef UINT (WINAPI *ser_input_fn)(UINT, struct tagINPUT *, int);
typedef int (WINAPI *ser_metrics_fn)(int);
typedef int (WINAPI *ser_scale_fn)(int, int, int);

struct ser_touch_sink {
    ser_input_fn send;
    ser_metrics_fn metrics;
    ser_scale_fn scale;
    unsigned buttons, modifiers, key;
    int horizontal;
};

struct ser_touch_retry {
    DWORD reason, error, detail, flags, attempts, waited, limit;
    DWORD start, last;
};

enum port_result ser_touch_open(struct serial_port *, unsigned, tw_u32,
                                DWORD (*claim)(const char *, HANDLE *));
void ser_touch_close(struct serial_port *);
void ser_touch_cancel(HANDLE, OVERLAPPED *, int *, ser_cancel_fn);
/* With empty, no read is started: the outstanding one ends with the bytes it has
   taken, and *empty says that it took none and the line holds none. */
int ser_touch_read(HANDLE, OVERLAPPED *, int *, BYTE *, DWORD, int, int *empty, DWORD *, DWORD *,
                   ser_cancel_fn);
int ser_touch_sink_init(struct ser_touch_sink *, int);
void ser_touch_emit(struct ser_touch_sink *, const struct tw_out *, int);
int ser_touch_config(DWORD, struct tw_config *);
void ser_touch_failed(struct ser_touch_retry *, DWORD, unsigned, DWORD);
int ser_touch_due(struct ser_touch_retry *, DWORD);

#endif
