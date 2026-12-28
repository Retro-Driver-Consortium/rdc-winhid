/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ps2opt.c - defaults of the optional host calls of record 0027 sections 3.3
 * and 7: no source, WH_ABSENT; and of the single send of section 6.3. An
 * adapter that implements a call defines WH_PS2_HOST_IDENTITY,
 * WH_PS2_HOST_VMW_BACKDOOR, WH_PS2_HOST_VMW_CPUID or WH_PS2_HOST_SEND_ONCE
 * for this file.
 */
#include "wh_transport.h"

#ifndef WH_PS2_HOST_IDENTITY
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    (void)port; (void)id;
    return WH_ABSENT;
}
#endif

#ifndef WH_PS2_HOST_VMW_BACKDOOR
wh_s32 wh_vmw_backdoor(wh_u32 regs[WH_VMW_REGS])
{
    (void)regs;
    return WH_ABSENT;
}
#endif

#ifndef WH_PS2_HOST_VMW_CPUID
wh_s32 wh_ps2_hypervisor(wh_u32 sig[3])
{
    (void)sig;
    return WH_ABSENT;
}
#endif

#ifndef WH_PS2_HOST_SEND_ONCE
wh_s32 wh_ps2_send_once(const PS2PAD_IO *transaction, wh_u8 byte)
{
    return wh_ps2_send(transaction, byte);
}
#endif
