/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * vmwhost.c - the PS/2 decoder's two host calls for the VMware absolute mouse
 * (record 0027 section 7) in the 95/98/Me VxD and the DOS core, built by
 * Watcom for the flat model: the hypervisor's name from CPUID and the backdoor IN with the
 * full register set.
 */
#include "wh_transport.h"

/* The ID flag of EFLAGS toggles only where CPUID exists. */
extern unsigned VmwHasCpuid(void);
#pragma aux VmwHasCpuid =           \
    "pushfd"                        \
    "pop eax"                       \
    "mov ecx, eax"                  \
    "xor eax, 200000h"              \
    "push eax"                      \
    "popfd"                         \
    "pushfd"                        \
    "pop eax"                       \
    "xor eax, ecx"                  \
    "push ecx"                      \
    "popfd"                         \
    "and eax, 200000h"              \
    value [eax] modify [ecx];

/* out: EAX, EBX, ECX, EDX */
extern void VmwCpuid(unsigned leaf, unsigned *out);
#pragma aux VmwCpuid =              \
    ".586"                          \
    "cpuid"                         \
    "mov [esi], eax"                \
    "mov [esi+4], ebx"              \
    "mov [esi+8], ecx"              \
    "mov [esi+12], edx"             \
    parm [eax] [esi] modify [eax ebx ecx edx];

/* EBP is left alone: its default segment is the stack's. */
extern void VmwIn(wh_u32 *regs);
#pragma aux VmwIn =                 \
    "push esi"                      \
    "mov eax, [esi]"                \
    "mov ebx, [esi+4]"              \
    "mov ecx, [esi+8]"              \
    "mov edx, [esi+12]"             \
    "mov edi, [esi+20]"             \
    "mov esi, [esi+16]"             \
    "in eax, dx"                    \
    "xchg esi, [esp]"               \
    "mov [esi], eax"                \
    "mov [esi+4], ebx"              \
    "mov [esi+8], ecx"              \
    "mov [esi+12], edx"             \
    "mov [esi+20], edi"             \
    "pop dword ptr [esi+16]"        \
    parm [esi] modify [eax ebx ecx edx edi esi];

wh_s32 wh_ps2_hypervisor(wh_u32 sig[3])
{
    unsigned r[4];

    if (!VmwHasCpuid()) return WH_ABSENT;
    VmwCpuid(0, r);
    if (!r[0]) return WH_ABSENT;
    VmwCpuid(1, r);
    if (!(r[2] & 0x80000000u)) return WH_ABSENT;       /* no hypervisor present */
    VmwCpuid(0x40000000u, r);
    sig[0] = r[1];
    sig[1] = r[2];
    sig[2] = r[3];
    return WH_OK;
}

wh_s32 wh_vmw_backdoor(wh_u32 regs[WH_VMW_REGS])
{
    VmwIn(regs);
    return WH_OK;
}
