/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../rdchgate.h"

static rdch_u8 wire[RDCH_GATE_SIZE];

static void request(unsigned command, unsigned task, rdch_u32 token)
{
    unsigned i;
    memset(wire, 0, sizeof(wire));
    wire[0] = 1;
    wire[2] = RDCH_GATE_SIZE;
    wire[4] = 0x42;
    wire[8] = (rdch_u8)command;
    wire[10] = 2;
    wire[12] = (rdch_u8)task;
    wire[13] = (rdch_u8)(task >> 8);
    for (i = 0; i != 4; ++i)
        wire[16 + i] = (rdch_u8)(token >> (8 * i));
}

static rdch_u32 reply(unsigned result)
{
    assert(wire[6] == result && wire[7] == 0);
    assert(wire[14] == 0 && wire[15] == 0);
    assert(wire[20] == 0 && wire[21] == 0 && wire[22] == 0 && wire[23] == 0);
    return (rdch_u32)wire[16] | ((rdch_u32)wire[17] << 8) |
           ((rdch_u32)wire[18] << 16) | ((rdch_u32)wire[19] << 24);
}

static rdch_u32 call(struct rdch_gate *gate, unsigned command, unsigned task,
                     rdch_u32 token, unsigned result)
{
    request(command, task, token);
    assert(rdch_gate_call(gate, 100, 100, wire, sizeof(wire), 1) == 0);
    assert(wire[8] == command && wire[10] == 2);
    if (result == 5)
        assert(wire[12] == 0 && wire[13] == 0);
    else
        assert(wire[12] == (task & 255) && wire[13] == (task >> 8));
    return reply(result);
}

static void failure(struct rdch_gate *gate, unsigned size, rdch_u32 vm,
                    int pm, unsigned result)
{
    rdch_u8 saved[sizeof(wire)];
    rdch_u32 token = gate->token;
    rdch_u32 last = gate->last_token;
    memcpy(saved, wire, sizeof(wire));
    assert(rdch_gate_call(gate, vm, 100, wire, size, pm) == result);
    assert(!memcmp(saved, wire, sizeof(wire)));
    assert(gate->token == token && gate->last_token == last);
}

int main(void)
{
    static const unsigned malformed[] = {0, 2, 4, 6, 8, 10, 12, 14, 20, 23};
    struct rdch_gate gate = {0, 0, 0, 0};
    unsigned i;
    rdch_u32 first, second;

    request(1, 1, 0);
    failure(&gate, 0, 100, 1, 3);
    failure(&gate, 23, 100, 1, 3);
    failure(&gate, 25, 100, 1, 2);
    failure(&gate, 24, 99, 1, 4);
    failure(&gate, 24, 0, 1, 4);
    for (i = 0; i < sizeof(malformed) / sizeof(malformed[0]); ++i) {
        request(1, 1, 0);
        wire[malformed[i]] ^= 1;
        failure(&gate, 24, 100, 1, 2);
    }

    first = call(&gate, 1, 0x4321, 0, 0);
    assert(first != 0);
    assert(call(&gate, 1, 0x4321, first, 0) == first);
    assert(call(&gate, 1, 0x4321, 0, 5) == 0);
    assert(call(&gate, 1, 0x1234, first, 5) == 0);
    assert(call(&gate, 1, 0x4321, first + 1, 6) == 0);
    assert(call(&gate, 2, 0x1234, first, 6) == 0);
    assert(call(&gate, 2, 0x4321, 0, 6) == 0);
    assert(!rdch_gate_task_exit(&gate, 99, 0x4321, 0x4321, first));
    assert(!rdch_gate_task_exit(&gate, 100, 0x4321, 0x1234, first));
    rdch_gate_destroy_vm(&gate, 99, 100);
    request(2, 0x4321, first);
    failure(&gate, 24, 99, 1, 4);
    assert(rdch_gate_call(&gate, 100, 100, wire, 24, 0) == 0);
    assert(reply(10) == 0 && gate.token == first && gate.last_token == first);
    assert(rdch_gate_task_exit(&gate, 100, 0x4321, 0x4321, first));
    assert(call(&gate, 2, 0x4321, first, 6) == 0);
    assert(call(&gate, 1, 0x4321, first, 6) == 0);
    second = call(&gate, 1, 0x4321, 0, 0);
    assert(second > first);
    assert(!rdch_gate_task_exit(&gate, 100, 0x4321, 0x4321, first));
    assert(call(&gate, 2, 0x4321, first, 6) == 0);
    assert(call(&gate, 2, 0x4321, second, 0) == 0);
    assert(call(&gate, 2, 0x4321, second, 6) == 0);
    assert(call(&gate, 1, 1, 0, 0) > second);
    rdch_gate_destroy_vm(&gate, 100, 100);
    assert(!gate.token && !gate.vm && !gate.task);
    assert(call(&gate, 1, 1, 0, 0) > second);
    rdch_gate_clear(&gate);
    assert(!gate.token && !gate.vm && !gate.task);
    gate.last_token = (rdch_u32)0xfffffffeUL;
    assert(call(&gate, 1, 1, 0, 0) == (rdch_u32)0xffffffffUL);
    assert(call(&gate, 1, 1, gate.token, 0) == (rdch_u32)0xffffffffUL);
    assert(call(&gate, 2, 1, gate.token, 0) == 0);
    request(1, 1, 0);
    failure(&gate, 24, 100, 1, 1);
    puts("INI writer gate fixtures passed");
    return 0;
}
