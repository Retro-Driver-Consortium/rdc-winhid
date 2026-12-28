/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ptp.h"

#ifdef RDC_WDM_PINCH
/* The PS/2 fixture has no touch agent to accept the route. */
BOOLEAN RdcAgentPinchRoute(const USB_KEY_EVENT *event)
{
    if (event) printf("agent-key %u %u\n", event->MakeCode, event->Flags);
    puts("agent-route 0");
    return FALSE;
}

void RdcAgentPinchZoom(SHORT detents)
{
    printf("agent-zoom %d\n", detents);
}
#endif
