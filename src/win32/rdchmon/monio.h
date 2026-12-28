/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHMON_IO_H
#define RDCHMON_IO_H

#include "rdchmon_ioctl.h"

typedef struct {
    OVERLAPPED Block;
    BOOL Pending;
} MON_REQUEST;

typedef struct {
    HANDLE Dev;
    BOOL CanGrab;
    BOOL NoButtons; /* Old 808h peers suppress the buttons they capture. */
    MON_REQUEST WheelIo, MouseIo, ControlIo;
    DWORD VersionReply[3];
    ULONG CaptureReply;
    RDCHMON_WHEEL Wheel;
    RDCHMON_MOUSE Mouse;
} MON_DEVICE_IO;

BOOL MonOpenDevice(MON_DEVICE_IO *d, const char *name);
void MonCloseDevice(MON_DEVICE_IO *d);
BOOL MonReopenDevice(MON_DEVICE_IO *d, const char *name, HANDLE stop);
BOOL MonReadCaps(MON_DEVICE_IO *d, HANDLE stop, DWORD *caps);
BOOL MonSetCapture(MON_DEVICE_IO *d, HANDLE stop, ULONG flags, ULONG *inForce);
BOOL MonIssueWheel(MON_DEVICE_IO *d, DWORD bytes);
BOOL MonIssueMouse(MON_DEVICE_IO *d);
BOOL MonMouseReply(const RDCHMON_MOUSE *mouse, DWORD got, ULONG capture,
                   BOOL *reapply, BOOL *lost);
BOOL MonIoResult(MON_DEVICE_IO *d, MON_REQUEST *io, DWORD *got);
LONG MonWheelZoom(const RDCHMON_WHEEL *wheel, DWORD requested, DWORD got);

#endif
