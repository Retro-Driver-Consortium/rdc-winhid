/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdchwheel.h - the wheel queue of a WDM driver that rdc-winwdm hosts on Windows 95 and
 * NT 3.1 to 4.0, where the HID class passes on no wheel or only a part of it (design record
 * 0034, section 7). RDCHMON.EXE asks for the detents with RDCHCTL_WHEEL_WAIT (rdchctl.h) and
 * scrolls. The driver has the control device; this file answers the request.
 *
 * One queue a driver, fed by all its devices. The first valid wait claims it for its file
 * object. The claim ends at the cleanup of that file object, when the last device stops, and
 * after two seconds without a waiting request. Nothing here waits, and no request belongs to
 * a device, so a stop never waits for a reader.
 *
 * It uses the file object's FsContext2. The image has to stay loaded once a wait was taken.
 */
#ifndef RDCHWHEEL_H
#define RDCHWHEEL_H

/* The capabilities to add to the answer to RDCHCTL_GET_VERSION. */
#define RDCH_WHEEL_CAPS (RDCHCAP_WHEEL_WAIT | RDCHCAP_WHEEL_ZOOM)

/* Once, in DriverEntry. MaxWaitMs: a wait is answered with no detents after so long; 0, it
   waits for ever. The gateway of Windows 95 has few places, so there it is 1000. */
void RdchWheelInit(ULONG MaxWaitMs);

/* PASSIVE_LEVEL to DISPATCH_LEVEL, no spin lock held. */
void RdchWheelDevice(BOOLEAN Started);      /* TRUE: one more is started; FALSE: one stops */
void RdchWheelDeliver(void);                /* answers a wait with what the calls below left */

/* RDCHCTL_WHEEL_WAIT. Completes the request or keeps it; its result is the dispatch
   routine's. The buffer has room for one LONG (vertical detents, positive away from the
   user), two (and horizontal, positive to the right) or three (and zoom). Detents that a
   narrower wait has no room for stay for a later one. */
NTSTATUS RdchWheelWait(PIRP Irp);

/* IRP_MJ_CLEANUP of the control device; the caller completes that request. */
void RdchWheelCleanup(PFILE_OBJECT File);

/* The rest: up to DISPATCH_LEVEL, a device's own spin lock may be held, and RdchWheelDeliver is
   owed once it is not. */

/* TRUE: a started device's input opens; FALSE: it closes, for a power-down or a stop. With the
   last one the detents are forgotten, and a wait ends with none. */
void RdchWheelAwake(BOOLEAN Awake);

/* Which of the two a reader has room for and so gets; nobody else gets them then. */
#define RDCH_WHEEL_VERTICAL     1
#define RDCH_WHEEL_HORIZONTAL   2
ULONG RdchWheelEvent(LONG Vertical, LONG Horizontal);

/* TRUE: a reader with room for a zoom gets it. */
BOOLEAN RdchWheelZoom(LONG Detents);

/* PASSIVE_LEVEL, on Windows NT, once its software keys are there (when a program opens the
   control device): the mouse class of NT 4.0 with Service Pack 3 or later gives programs the
   vertical wheel itself. */
BOOLEAN RdchWheelNative(void);

#endif
