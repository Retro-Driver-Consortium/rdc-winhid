/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHGATE_H
#define RDCHGATE_H

#include "rdchword.h"

#define RDCH_GATE_SIZE 24
#define RDCH_GATE_UNAVAILABLE 1 /* No further grant is supported. */
#define RDCH_GATE_MALFORMED 2
#define RDCH_GATE_SHORT 3
#define RDCH_GATE_UNAUTHORIZED 4

/* Zero-initialize once for the loaded driver's lifetime. Serialize calls
 * and teardown in the host. Clearing ownership preserves the sequence. */
struct rdch_gate {
    rdch_u32 vm;
    rdch_u16 task;
    rdch_u32 token;
    rdch_u32 last_token;
};

/* Transport result. Zero means the request was replaced by a wire reply.
 * The host must validate the caller's writable span before dispatch. */
unsigned rdch_gate_call(struct rdch_gate *gate, rdch_u32 vm,
                        rdch_u32 system_vm, rdch_u8 *wire,
                        unsigned capacity, int pm);
int rdch_gate_task_exit(struct rdch_gate *gate, rdch_u32 vm,
                        rdch_u16 task, rdch_u16 notified_task, rdch_u32 token);
void rdch_gate_destroy_vm(struct rdch_gate *gate, rdch_u32 vm,
                          rdch_u32 system_vm);
void rdch_gate_clear(struct rdch_gate *gate);

#endif
