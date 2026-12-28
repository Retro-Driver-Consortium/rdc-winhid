/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * See rdcupv95.h. The image runs in ring 0 under rdc-winwdm, so on Windows
 * 95 it can call the VMM. It tells the two hosts apart by the ring 0 code
 * selector: 28h on the Windows 9x VMM, 08h on Windows NT. The VxD is looked
 * up on every call, so none is held across an unload.
 */
#include "rdcupv95.h"

/* int 20h with the VMM service number after it; the VMM rewrites the site
 * into a near call the first time it runs. */
#define VMMCALL(service) \
    __asm _emit 0xCD __asm _emit 0x20 \
    __asm _emit ((service) & 0xFF) __asm _emit (((service) >> 8) & 0xFF) \
    __asm _emit 0x01 __asm _emit 0x00

#define VMM_GET_DDB              0x0146
#define VMM_DIRECTED_SYS_CONTROL 0x0147

static const char vxdName[8] = { 'R', 'D', 'C', 'U', 'P', 'A', 'D', ' ' };

int XpBr95Host(void)
{
    unsigned short selector;

    __asm mov selector, cs
    return selector == 0x28;
}

void XpBr95Send(const XP_BRIDGE *br)
{
    const char *name = vxdName;

    if (!XpBr95Host())          /* Windows NT has no VMM to call */
        return;
    /* The C operands go into registers before pushad moves the stack. Get_DDB
     * keeps ESI. No VxD can unload between the two calls: nothing here waits. */
    __asm {
        mov esi, br
        mov edi, name
        pushad
        xor eax, eax            /* no device id: by name */
    }
    VMMCALL(VMM_GET_DDB)
    __asm {
        test ecx, ecx
        jz done
        mov eax, XP_95_MSG
    }
    VMMCALL(VMM_DIRECTED_SYS_CONTROL)
    __asm {
    done:
        popad
    }
}
