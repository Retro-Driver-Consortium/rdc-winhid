/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchgate.h"
#include "../../include/rdchctl.h"

#define TRY_ACQUIRE 1
#define RELEASE 2
#define WIN16_CALLER 2
#define BUSY 5
#define STALE 6

static rdch_u16 word(const rdch_u8 *wire)
{
    return (rdch_u16)(wire[0] | ((rdch_u16)wire[1] << 8));
}

void rdch_gate_clear(struct rdch_gate *gate)
{
    gate->vm = 0;
    gate->task = 0;
    gate->token = 0;
}

int rdch_gate_task_exit(struct rdch_gate *gate, rdch_u32 vm,
                        rdch_u16 task, rdch_u16 notified_task, rdch_u32 token)
{
    if (!token || gate->token != token || gate->vm != vm ||
        gate->task != task || task != notified_task)
        return 0;
    rdch_gate_clear(gate);
    return 1;
}

void rdch_gate_destroy_vm(struct rdch_gate *gate, rdch_u32 vm,
                          rdch_u32 system_vm)
{
    if (vm && vm == system_vm)
        rdch_gate_clear(gate);
}

unsigned rdch_gate_call(struct rdch_gate *gate, rdch_u32 vm,
                        rdch_u32 system_vm, rdch_u8 *wire,
                        unsigned capacity, int pm)
{
    unsigned command, result = 0, i;
    rdch_u16 task;
    rdch_u32 token, reply_token = 0;

    if (capacity < RDCH_GATE_SIZE)
        return RDCH_GATE_SHORT;
    if (!wire || capacity != RDCH_GATE_SIZE || word(wire) != 1 ||
        word(wire + 2) != capacity || word(wire + 4) != RDCHAPI_INI_GATE ||
        word(wire + 6))
        return RDCH_GATE_MALFORMED;

    command = word(wire + 8);
    task = word(wire + 12);
    token = (rdch_u32)word(wire + 16) | ((rdch_u32)word(wire + 18) << 16);
    if ((command != TRY_ACQUIRE && command != RELEASE) ||
        word(wire + 14) || word(wire + 20) || word(wire + 22))
        return RDCH_GATE_MALFORMED;

    if (!pm)
        result = RDCH_RESULT_REFUSED_ROUTE;
    else if (word(wire + 10) != WIN16_CALLER || !task)
        return RDCH_GATE_MALFORMED;
    else if (!vm || vm != system_vm)
        return RDCH_GATE_UNAUTHORIZED;
    else if (command == RELEASE) {
        /* ToolHelp cleanup sends the same Release as an explicit caller. */
        if (!rdch_gate_task_exit(gate, vm, task, task, token))
            result = STALE;
    } else if (gate->token) {
        if (gate->vm != vm || gate->task != task || !token)
            result = BUSY;
        else if (gate->token != token)
            result = STALE;
        else
            reply_token = token;
    } else if (token)
        result = STALE;
    else {
        if (gate->last_token == (rdch_u32)0xffffffffUL)
            return RDCH_GATE_UNAVAILABLE;
        gate->vm = vm;
        gate->task = task;
        gate->token = ++gate->last_token;
        reply_token = gate->token;
    }

    if (result == BUSY) {
        wire[10] = WIN16_CALLER;
        wire[11] = wire[12] = wire[13] = 0;
    }
    wire[6] = (rdch_u8)result;
    for (i = 0; i != 4; ++i)
        wire[16 + i] = (rdch_u8)(reply_token >> (8 * i));
    return 0;
}
