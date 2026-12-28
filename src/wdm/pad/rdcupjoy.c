/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * RDCUPJOY.DLL (record 0037, section 4): WinMM's joystick driver on Windows
 * NT 3.1 to 4.0, over the legacy pad driver's control device. The messages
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
#include "rdcupbr.h"

/* mmddk.h */
#define RDC_JDD_GETNUMDEVS      (DRV_RESERVED + 0x0001)
#define RDC_JDD_GETDEVCAPS      (DRV_RESERVED + 0x0002)
#define RDC_JDD_GETPOS          (DRV_RESERVED + 0x0101)
#define RDC_JDD_SETCALIBRATION  (DRV_RESERVED + 0x0102)
#define RDC_JDD_CONFIGCHANGED   (DRV_RESERVED + 0x0103)
#define RDC_JDD_GETPOSEX        (DRV_RESERVED + 0x0104)

#define JOY_DEVICES 2           /* winmm.dll opens two */

#ifndef RDCUPJOY_HOST
/* The table as it is now; FALSE when no pad's device is there. The device is
 * opened for each request, so no handle is held across an unplug. */
static BOOL ReadBridge(XP_BRIDGE *br)
{
    HANDLE h = CreateFileA("\\\\.\\RdcUsbPad", 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, 0, NULL);
    DWORD got = 0;
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = DeviceIoControl(h, IOCTL_RDCUPAD_BRIDGE, NULL, 0, br, sizeof(*br), &got, NULL);
    CloseHandle(h);
    return ok && got == sizeof(*br) && br->Size == sizeof(*br) && br->Version == XP_BR_VERSION;
}
#else
BOOL ReadBridge(XP_BRIDGE *br);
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

static LRESULT GetDevCaps(DWORD joy, void *out, DWORD size)
{
    static const WCHAR name[] = L"Game Pad (RDC)";
    XP_BRIDGE br;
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
    if (ReadBridge(&br) && br.Pad[joy].Present) {
        j = &br.Pad[joy].Joy;
        caps.wNumButtons = (UINT)j->NumButtons;
        caps.wCaps = JOYCAPS_HASPOV | JOYCAPS_POV4DIR | JOYCAPS_POVCTS;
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
    XP_BRIDGE br;

    if (!ReadBridge(&br) || !br.Pad[joy].Present)
        return JOYERR_UNPLUGGED;
    *pad = br.Pad[joy];
    return JOYERR_NOERROR;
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
    (void)reason;
    (void)reserved;
    return TRUE;
}
#endif
