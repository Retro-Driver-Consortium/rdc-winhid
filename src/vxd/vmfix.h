/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_VMFIX_H
#define RDCH_VMFIX_H

/* Record 0039: VMOUSE.VXD of 98, 98 SE and Me must not cancel an event that is
   no longer its own. */

#include "rdchdiag.h"

enum vmfix_state {
    VMFIX_OFF,          /* not this Windows */
    VMFIX_ON,
    VMFIX_NO_VMOUSE,    /* no VxD of device 000Ch */
    VMFIX_NO_ROUTINE,   /* its cancel routine is not the one that was read */
    VMFIX_NO_HOOK,      /* VMM did not take the hook */
    VMFIX_NO_LAYOUT     /* VMM's event node is not the one that was read */
};

struct vmfix_site {
    rdch_u32 ret;       /* offset in the window of the address the call returns to */
    rdch_u32 slot;      /* the service slot of an already patched call, or 0 */
    rdch_u32 low, high; /* the procedures of VMOUSE's report events */
};

int vmfix_find(const unsigned char *code, rdch_u32 size, struct vmfix_site *site);
/* The handle that VMM is to cancel; 0 when the call must do nothing. */
rdch_u32 __cdecl vmfix_filter(rdch_u32 ret, const rdch_u32 *node, rdch_u32 handle, rdch_u32 data);
int vmfix_install(void);        /* enum vmfix_state */
int vmfix_remove(void);         /* nonzero when no hook is left */
rdch_u32 vmfix_refused(void);

#endif
