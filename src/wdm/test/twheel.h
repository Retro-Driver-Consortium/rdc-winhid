/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The wheel queue of ../../core/wheel as the RDCTOUCH.SYS host tests see it: it counts what the
   driver tells it. The queue itself is tested with rdcutpad.sys. */
#if !defined(RDCTOUCH_NT_CONTROL) && !defined(TWHEEL_H)
#define TWHEEL_H    /* tcff3drv.c brings trdclife.c in, which has it too */
#include "../../core/wheel/rdchwheel.h"
static int wheel_inits, wheel_devices, wheel_awake, wheel_delivered, wheel_cleanups, wheel_waits;
static ULONG wheel_longest;
static LONG wheel_vertical, wheel_horizontal, wheel_zoom;
static BOOLEAN wheel_reader, wheel_native;  /* a reader is there; the class gives the vertical one */

void RdchWheelInit(ULONG MaxWaitMs)
{
    wheel_inits++;
    wheel_longest = MaxWaitMs;
}

void RdchWheelDevice(BOOLEAN Started)
{
    wheel_devices += Started ? 1 : -1;
}

void RdchWheelAwake(BOOLEAN Awake)
{
    wheel_awake += Awake ? 1 : -1;
}

void RdchWheelDeliver(void)
{
    wheel_delivered++;
}

NTSTATUS RdchWheelWait(PIRP Irp)
{
    wheel_waits++;
    Irp->IoStatus.Status = STATUS_PENDING;
    return STATUS_PENDING;
}

void RdchWheelCleanup(PFILE_OBJECT File)
{
    if (File) wheel_cleanups++;
}

ULONG RdchWheelEvent(LONG Vertical, LONG Horizontal)
{
    if (!wheel_reader) return 0;
    wheel_vertical += Vertical;
    wheel_horizontal += Horizontal;
    return RDCH_WHEEL_VERTICAL | RDCH_WHEEL_HORIZONTAL;
}

BOOLEAN RdchWheelZoom(LONG Detents)
{
    if (wheel_reader) wheel_zoom += Detents;
    return wheel_reader;
}

BOOLEAN RdchWheelNative(void)
{
    return wheel_native;
}
#endif
