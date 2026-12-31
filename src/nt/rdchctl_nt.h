/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHCTL_NT_H
#define RDCHCTL_NT_H

/* Called after the shared entry and any image-specific wrappers. */
void RdcCtlInstall(PDRIVER_OBJECT Driver);
#ifdef RDC_NT_SERIAL
void RdcCtlRemove(void);
#endif

/* ntinput.c: Windows' class driver has connected to the port.
 * img_ps2.c: the RDCH_PORT_* bits of rdchctl.h. */
BOOLEAN NtInputAttached(BOOLEAN Keyboard);
ULONG NtPs2PortState(void);

struct rdch_st_row;
struct rdch_live_row;
ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max);
/* Record 0047: at most RDCH_LV_MAX_ROWS + 1 rows, under the Status gate. */
ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max);
/* Record 0048, under the Status gate, behind RdcSetReload: what else the image
   does with new settings, and names what does not take effect. */
struct rdch_reload;
void NtReload(struct rdch_reload *R);
BOOLEAN NtMouseHeld(void);              /* a change of the Mouse* settings waits */
void NtStatusStart(PDRIVER_OBJECT Driver);
ULONG NtStatusConsoleEpoch(PULONG Session);
#ifdef USB_WDM
ULONG NtStatusIsrEpoch(void);
#endif
BOOLEAN NtStatusCallerActive(PIRP Irp, ULONG Console);
ULONG NtStatusRefusal(struct rdch_st_row *Rows, ULONG Max);
#ifdef USB_WDM
void NtStatusNoteRefusal(void);
ULONG NtStatusAppendRefusal(struct rdch_st_row *Rows, ULONG Max, ULONG Count);
#endif

#ifdef USB_WDM
void NtChannelInit(void);
void NtStatusStop(void);
#endif
void NtChannelStart(PDEVICE_OBJECT Device);
void NtChannelStop(PDEVICE_OBJECT Device);
void NtChannelCleanup(PDEVICE_OBJECT Device, PFILE_OBJECT File);
NTSTATUS NtChannelIoctl(PDEVICE_OBJECT Device, PIRP Irp, BOOLEAN CanGrab);

typedef struct {
    ULONG Epoch;
    USHORT Observed;
    USHORT Suppressed;
    USHORT Held;                        /* buttons down, before the swap: their down bits */
    USHORT Swap;                        /* of MouseSwapButtons, since the last press */
} RDC_MOUSE_ROUTE;
BOOLEAN NtMouseInvertWheel(void);
void OsMousePan(LONG Pan);
void NtChannelMouse(RDC_MOUSE_ROUTE *Route, USHORT *Flags, LONG Wheel, LONG *Pan);
BOOLEAN NtChannelZoom(LONG Detents);
#ifdef RDC_WDM_PINCH
void NtInputPortZoom(PDEVICE_OBJECT Dev, SHORT Detents);
#endif

#endif
