/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * RDCUPJOY.DLL (record 0037, sections 4 and 8): WinMM's joystick driver on
 * Windows NT 3.1 to 4.0, over the legacy pad driver's control device and the
 * HID class stand-in's table of HID game pads. The messages
 * are those of the Windows NT 4.0 DDK's mmddk.h; winmm.dll opens the driver
 * once per device and passes the device number at DRV_OPEN. No C runtime.
 *
 * NT 3.x hands over JOYCAPS without the fields Windows NT 4.0 added, so the
 * caller's size bounds every write.
 */
#ifndef WINVER
#define WINVER 0x0400
#endif
#include <windows.h>
#include <mmsystem.h>
#include "rdcupmrg.h"

/* mmddk.h */
#define RDC_JDD_GETNUMDEVS      (DRV_RESERVED + 0x0001)
#define RDC_JDD_GETDEVCAPS      (DRV_RESERVED + 0x0002)
#define RDC_JDD_GETPOS          (DRV_RESERVED + 0x0101)
#define RDC_JDD_SETCALIBRATION  (DRV_RESERVED + 0x0102)
#define RDC_JDD_CONFIGCHANGED   (DRV_RESERVED + 0x0103)
#define RDC_JDD_GETPOSEX        (DRV_RESERVED + 0x0104)

#define JOY_DEVICES 2           /* winmm.dll opens two */

#ifndef RDCUPJOY_HOST
/* One buffered request of a control device that takes no input. The device
 * is opened for each request, so no handle is held across an unplug. 1: the
 * answer is at out, *got bytes; 0: no such device; -1: it did not answer. */
static int Request(const char *name, DWORD code, void *out, DWORD size, DWORD *got)
{
    HANDLE h = CreateFileA(name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                           NULL);
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
    *got = 0;
    ok = DeviceIoControl(h, code, NULL, 0, out, size, got, NULL);
    CloseHandle(h);
    return ok ? 1 : -1;
}

/* The pad driver's table: 1 read; 0 no pad's device is there; -1 not known. */
static int ReadBridge(XP_BRIDGE *br)
{
    DWORD got;
    int rc = Request("\\\\.\\RdcUsbPad", IOCTL_RDCUPAD_BRIDGE, br, sizeof(*br), &got);

    if (rc != 1)
        return rc;
    return got == sizeof(*br) && br->Size == sizeof(*br) && br->Version == XP_BR_VERSION ? 1 : -1;
}

/* The stand-in's table of HID pads, as bytes: TRUE when it answered. */
static BOOL ReadHid(void *bytes, DWORD size, DWORD *got)
{
    return Request("\\\\.\\RdcuHidClass", IOCTL_RDCUHC_PADS, bytes, size, got) == 1;
}
#else
int ReadBridge(XP_BRIDGE *br);
BOOL ReadHid(void *bytes, DWORD size, DWORD *got);
#endif

static void Zero(void *p, DWORD n)
{
    volatile BYTE *b = (volatile BYTE *)p;

    while (n--)
        *b++ = 0;
}

static void Copy(void *to, const void *from, DWORD n)
{
    volatile BYTE *t = (volatile BYTE *)to;
    const BYTE *f = (const BYTE *)from;

    while (n--)
        *t++ = *f++;
}

/* The two tables under one set of joystick numbers. The numbers are kept for
 * as long as this program has the DLL; its threads take turns. */
static XP_MERGE Merge;
static XP_BRIDGE PadTable, Merged;
static XP_HID_PAD HidPads[XP_HID_PADS];
static XU8 HidBytes[XP_HID_TABLE_MAX];

#ifndef RDCUPJOY_HOST
static CRITICAL_SECTION MergeLock;
#define MERGE_LOCK()   EnterCriticalSection(&MergeLock)
#define MERGE_UNLOCK() LeaveCriticalSection(&MergeLock)
#else
#define MERGE_LOCK()
#define MERGE_UNLOCK()
#endif

/* The pad in the joystick joy as both tables have it now. */
static BOOL ReadPad(DWORD joy, XP_BR_PAD *pad)
{
    const XP_BRIDGE *old;
    const XP_HID_PAD *hid;
    DWORD got = 0;
    int rc;

    MERGE_LOCK();
    rc = ReadBridge(&PadTable);
    if (rc == 0)
        Zero(&PadTable, sizeof(PadTable));
    old = rc >= 0 ? &PadTable : NULL;
    hid = ReadHid(HidBytes, sizeof(HidBytes), &got) && got <= sizeof(HidBytes) &&
          XpHidRead(HidBytes, got, HidPads) ? HidPads : NULL;
    XpMerge(&Merge, old, hid, JOY_DEVICES, &Merged);
    Copy(pad, &Merged.Pad[joy], sizeof(*pad));
    MERGE_UNLOCK();
    return pad->Present != 0;
}

static LRESULT GetDevCaps(DWORD joy, void *out, DWORD size)
{
    static const WCHAR name[] = L"Game Pad (RDC)";
    XP_BR_PAD pad;
    JOYCAPSW caps;
    const XP_JOY *j;
    unsigned i;

    if (!out)
        return JOYERR_PARMS;
    Zero(&caps, sizeof(caps));
    for (i = 0; i < sizeof(name) / sizeof(name[0]); i++)
        caps.szPname[i] = name[i];
    /* What a pad of the default layout has, for a program that asks with no
     * pad plugged in. */
    caps.wXmax = caps.wYmax = caps.wZmax = caps.wRmax = caps.wUmax = caps.wVmax = 65535;
    caps.wNumButtons = 11;
    caps.wPeriodMin = 10;
    caps.wPeriodMax = 1000;
    caps.wCaps = JOYCAPS_HASZ | JOYCAPS_HASR | JOYCAPS_HASU |
                 JOYCAPS_HASPOV | JOYCAPS_POV4DIR | JOYCAPS_POVCTS;
    caps.wMaxAxes = 6;
    caps.wNumAxes = 5;
    caps.wMaxButtons = 32;
    if (ReadPad(joy, &pad)) {
        j = &pad.Joy;
        caps.wNumButtons = (UINT)j->NumButtons;
        caps.wCaps = j->Axes & XP_JOY_HASPOV ?
                     JOYCAPS_HASPOV | JOYCAPS_POV4DIR | JOYCAPS_POVCTS : 0;
        caps.wNumAxes = 2;
        if (j->Axes & XP_JOY_HASZ) { caps.wCaps |= JOYCAPS_HASZ; caps.wNumAxes++; }
        if (j->Axes & XP_JOY_HASR) { caps.wCaps |= JOYCAPS_HASR; caps.wNumAxes++; }
        if (j->Axes & XP_JOY_HASU) { caps.wCaps |= JOYCAPS_HASU; caps.wNumAxes++; }
        if (j->Axes & XP_JOY_HASV) { caps.wCaps |= JOYCAPS_HASV; caps.wNumAxes++; }
    }
    Copy(out, &caps, size < sizeof(caps) ? size : sizeof(caps));
    return JOYERR_NOERROR;
}

static LRESULT GetPad(DWORD joy, XP_BR_PAD *pad)
{
    return ReadPad(joy, pad) ? JOYERR_NOERROR : JOYERR_UNPLUGGED;
}

static LRESULT GetPos(DWORD joy, JOYINFO *info)
{
    XP_BR_PAD pad;
    LRESULT rc;

    if (!info)
        return JOYERR_PARMS;
    rc = GetPad(joy, &pad);
    if (rc != JOYERR_NOERROR)
        return rc;
    info->wXpos = (UINT)pad.Joy.X;
    info->wYpos = (UINT)pad.Joy.Y;
    info->wZpos = (UINT)pad.Joy.Z;
    info->wButtons = (UINT)(pad.Joy.Buttons & 0x0F);    /* JOY_BUTTON1..4 */
    return JOYERR_NOERROR;
}

#if WINVER >= 0x0400
static LRESULT GetPosEx(DWORD joy, JOYINFOEX *info)
{
    XP_BR_PAD pad;
    LRESULT rc;
    DWORD b, n;

    if (!info || info->dwSize < sizeof(JOYINFOEX))
        return JOYERR_PARMS;
    rc = GetPad(joy, &pad);
    if (rc != JOYERR_NOERROR)
        return rc;
    info->dwXpos = pad.Joy.X;
    info->dwYpos = pad.Joy.Y;
    info->dwZpos = pad.Joy.Z;
    info->dwRpos = pad.Joy.R;
    info->dwUpos = pad.Joy.U;
    info->dwVpos = pad.Joy.V;
    info->dwButtons = pad.Joy.Buttons;
    /* The lowest button down, from 1; 0 when none is. */
    for (b = pad.Joy.Buttons, n = 0; b; b >>= 1) {
        n++;
        if (b & 1)
            break;
    }
    info->dwButtonNumber = n;
    /* Without JOY_RETURNPOVCTS the four directions alone: a diagonal is
     * given as forward or backward. */
    b = pad.Joy.Pov;
    if (!(info->dwFlags & JOY_RETURNPOVCTS) && b != XP_JOY_CENTRED && b % 9000)
        b = b < 9000 || b > 27000 ? 0 : 18000;
    info->dwPOV = b;
    info->dwReserved1 = info->dwReserved2 = 0;
    return JOYERR_NOERROR;
}
#endif

LRESULT WINAPI DriverProc(DWORD id, HDRVR driver, UINT message, LPARAM p1, LPARAM p2)
{
    switch (message) {
    case DRV_OPEN:
        return (DWORD)p2 < JOY_DEVICES ? (LRESULT)p2 + 1 : 0;
    case DRV_LOAD:
    case DRV_FREE:
    case DRV_CLOSE:
    case DRV_ENABLE:
    case DRV_DISABLE:
    case DRV_INSTALL:
    case DRV_REMOVE:
        return 1;
    case DRV_QUERYCONFIGURE:
        return 0;
    case RDC_JDD_GETNUMDEVS:
        return JOY_DEVICES;
    case RDC_JDD_SETCALIBRATION:        /* the axes are already scaled */
    case RDC_JDD_CONFIGCHANGED:
        return JOYERR_NOERROR;
    case RDC_JDD_GETDEVCAPS:
    case RDC_JDD_GETPOS:
    case RDC_JDD_GETPOSEX:
        if (id < 1 || id > JOY_DEVICES)
            return JOYERR_PARMS;
        if (message == RDC_JDD_GETDEVCAPS)
            return GetDevCaps((DWORD)id - 1, (void *)p1, (DWORD)p2);
        if (message == RDC_JDD_GETPOS)
            return GetPos((DWORD)id - 1, (JOYINFO *)p1);
#if WINVER >= 0x0400
        return GetPosEx((DWORD)id - 1, (JOYINFOEX *)p1);
#else
        return JOYERR_PARMS;
#endif
    }
    return DefDriverProc(id, driver, message, p1, p2);
}

#ifndef RDCUPJOY_HOST
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)instance;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
        InitializeCriticalSection(&MergeLock);
    else if (reason == DLL_PROCESS_DETACH)
        DeleteCriticalSection(&MergeLock);
    return TRUE;
}
#endif
