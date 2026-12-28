/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHBIND_H
#define RDCHBIND_H

#include "inifmt.h"

enum rdch_bind_family { RDCH_BIND_UNKNOWN, RDCH_BIND_USB, RDCH_BIND_I2C, RDCH_BIND_SERIAL };
enum rdch_bind_protocol {
    RDCH_BIND_ELO, RDCH_BIND_MTOUCH, RDCH_BIND_PENMOUNT, RDCH_BIND_EGALAX, RDCH_BIND_ELO6B,
    RDCH_BIND_ELO4B, RDCH_BIND_ELO3B, RDCH_BIND_PENMOUNT6000, RDCH_BIND_PENMOUNT3000,
    RDCH_BIND_PROTOCOLS     /* the count; a serial protocol id (TW_SER_*) is 1 to this */
};
enum rdch_bind_open { RDCH_BIND_OK, RDCH_BIND_MISSING, RDCH_BIND_ERROR, RDCH_BIND_OVERSIZE };
enum rdch_bind_value { RDCH_BIND_A, RDCH_BIND_V, RDCH_BIND_D, RDCH_BIND_U };

enum rdch_bind_route { RDCH_BIND_ROUTE_NONE, RDCH_BIND_ROUTE_PARAMETERS, RDCH_BIND_ROUTE_DIRECT };

struct rdch_bind_observation {
    unsigned bound, settled, unchanged, conflict;
    enum rdch_bind_route route;
    enum rdch_bind_open open[4]; /* Root, Parameters, Calibration, binding. */
    enum rdch_bind_value canonical, backup;
    rdch_u32 canonical_revision, revision;
};

/* The interface argument is the served interface or the IAD's first interface. */
int rdch_bind_usb(char *out, unsigned cap, unsigned vid, unsigned pid, unsigned iface,
                  const rdch_u16 *units, unsigned count);
int rdch_bind_i2c(char *out, unsigned cap, unsigned vid, unsigned pid, unsigned address,
                  int ten_bit, const char *path, unsigned len);
int rdch_bind_serial(char *out, unsigned cap, unsigned com, enum rdch_bind_protocol protocol);
enum rdch_bind_family rdch_bind_parse(const char *id, rdch_u32 len);
unsigned rdch_bind_state(const struct rdch_bind_observation *observation);
enum rdch_bind_value rdch_bind_classify(enum rdch_bind_open status, int binary, rdch_u32 len,
                                       const rdch_u8 *bytes, int canonical, rdch_u32 *revision);

#endif
