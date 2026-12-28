/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Host tests of the joystick bridge (record 0037): rdcupbrc.c's mapping and
 * slot table, and RDCUPJOY.DLL's messages (rdcupjoy.c, with the control
 * device replaced by a table here). Built and run by ../padtest.py.
 */
#define RDCUPJOY_HOST
#include <stdio.h>
#include <string.h>
#include "../../rdcupjoy.c"

static int failures, checks;

static void Check(int ok, int line, const char *expression)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL %s:%d: %s\n", __FILE__, line, expression);
    }
}

#define CHECK(c) Check((c) != 0, __LINE__, #c)

static XP_BRIDGE Table;
static const void *Keys[XP_BR_SLOTS];
static int DeviceThere;

BOOL ReadBridge(XP_BRIDGE *br)
{
    if (!DeviceThere)
        return FALSE;
    *br = Table;
    return TRUE;
}

static void Options(XP_OPTIONS *o, XU32 layout)
{
    XpOptionsUnset(o);
    o->Layout = layout;
    XpOptionsResolve(o, 0);
}

static void Rest(XP_PAD *p)
{
    XpPadReset(p, 255);
    p->Present = 1;
}

static void Mapping(void)
{
    XP_OPTIONS o;
    XP_PAD p;
    XP_JOY j;

    Options(&o, 0);
    Rest(&p);
    XpJoyOf(&o, &p, &j);
    CHECK(j.X == 32768 && j.Y == 32768 && j.Z == 32768 && j.R == 32768 && j.U == 32768);
    CHECK(j.Pov == XP_JOY_CENTRED && j.Buttons == 0 && j.NumButtons == 11);
    CHECK(j.Axes == (XP_JOY_HASZ | XP_JOY_HASR | XP_JOY_HASU));
    CHECK(o.Win9x == 0);                        /* the caller's is left */

    p.LX = 32767;
    p.LY = -32768;
    XpJoyOf(&o, &p, &j);
    CHECK(j.X == 65535 && j.Y == 0);
    p.LX = -32768;
    p.LY = 32767;
    XpJoyOf(&o, &p, &j);
    CHECK(j.X == 0 && j.Y == 65535);

    Rest(&p);
    p.RX = 32767;                               /* Rz on 98 SE: R */
    XpJoyOf(&o, &p, &j);
    CHECK(j.R == 65535 && j.U == 32768);
    Rest(&p);
    p.RY = 32767;                               /* Slider: U */
    XpJoyOf(&o, &p, &j);
    CHECK(j.U == 65535 && j.R == 32768);

    Rest(&p);
    p.LT = 255;
    XpJoyOf(&o, &p, &j);
    CHECK(j.Z > 65000);
    Rest(&p);
    p.RT = 255;
    XpJoyOf(&o, &p, &j);
    CHECK(j.Z < 600);

    Rest(&p);
    p.Dpad = XP_D_UP | XP_D_RIGHT;
    XpJoyOf(&o, &p, &j);
    CHECK(j.Pov == 4500);
    p.Dpad = XP_D_LEFT;
    XpJoyOf(&o, &p, &j);
    CHECK(j.Pov == 27000);

    Rest(&p);
    p.Buttons = XP_B_A | XP_B_LB | XP_B_START | XP_B_GUIDE;
    XpJoyOf(&o, &p, &j);
    CHECK(j.Buttons == (0x0001 | 0x0010 | 0x0080 | 0x0400));

    Options(&o, 2);                             /* triggers apart */
    Rest(&p);
    p.LT = 255;
    p.RX = 32767;
    XpJoyOf(&o, &p, &j);
    CHECK(j.Axes == (XP_JOY_HASZ | XP_JOY_HASR | XP_JOY_HASU | XP_JOY_HASV));
    CHECK(j.Z == 65535 && j.R == 0 && j.U == 65535 && j.V == 32768);

    Options(&o, 1);                             /* four axes */
    Rest(&p);
    p.RX = 32767;
    p.RY = -32768;
    XpJoyOf(&o, &p, &j);
    CHECK(j.Axes == (XP_JOY_HASZ | XP_JOY_HASR) && j.Z == 65535 && j.R == 0);
    CHECK(j.NumButtons == 13);
}

static void Slots(void)
{
    static const char a = 0, b = 0, c = 0, d = 0, e = 0;
    XP_OPTIONS o;
    XP_PAD p;

    Options(&o, 0);
    Rest(&p);
    memset((void *)Keys, 0, sizeof(Keys));
    XpBrInit(&Table);
    CHECK(Table.Size == sizeof(Table) && Table.Version == XP_BR_VERSION);
    CHECK(XpBrUpdate(&Table, Keys, &a, 1, 0x045E, 0x028E, &o, &p) == 0);
    CHECK(XpBrUpdate(&Table, Keys, &b, 0, 1, 2, &o, &p) == -1);   /* empty channel */
    CHECK(XpBrUpdate(&Table, Keys, &b, 1, 1, 2, &o, &p) == 1);
    CHECK(XpBrUpdate(&Table, Keys, &c, 1, 1, 3, &o, &p) == 2);
    CHECK(XpBrUpdate(&Table, Keys, &d, 1, 1, 4, &o, &p) == 3);
    CHECK(XpBrUpdate(&Table, Keys, &e, 1, 1, 5, &o, &p) == -1);
    CHECK(Table.Pad[0].Present && Table.Pad[0].Vid == 0x045E && Table.Pad[0].Pid == 0x028E);
    p.LX = 32767;
    CHECK(XpBrUpdate(&Table, Keys, &b, 1, 1, 2, &o, &p) == 1);
    CHECK(Table.Pad[1].Joy.X == 65535 && Table.Pad[0].Joy.X == 32768);
    XpBrRemove(&Table, Keys, &d);               /* a later slot: none moves */
    CHECK(Table.Pad[0].Present && Table.Pad[2].Present && !Table.Pad[3].Present);
    CHECK(XpBrUpdate(&Table, Keys, &d, 1, 1, 4, &o, &p) == 3);
    XpBrRemove(&Table, Keys, &a);               /* the third takes its place */
    CHECK(Table.Pad[0].Present && Table.Pad[0].Pid == 3 && !Table.Pad[2].Present);
    CHECK(Table.Pad[1].Pid == 2 && Table.Pad[3].Present);
    CHECK(XpBrUpdate(&Table, Keys, &c, 1, 1, 3, &o, &p) == 0);
    CHECK(XpBrUpdate(&Table, Keys, &e, 1, 1, 5, &o, &p) == 2);
    CHECK(XpBrUpdate(&Table, Keys, &c, 0, 1, 3, &o, &p) == -1);
    CHECK(Table.Pad[0].Present && Table.Pad[0].Pid == 5);
    XpBrRemove(&Table, Keys, &c);               /* holds no slot */
    CHECK(Table.Pad[0].Present && Table.Pad[1].Present && Table.Pad[3].Present);

    /* A receiver with three pads goes: the other pad becomes the first. */
    memset((void *)Keys, 0, sizeof(Keys));
    XpBrInit(&Table);
    XpBrUpdate(&Table, Keys, &a, 1, 1, 1, &o, &p);
    XpBrUpdate(&Table, Keys, &b, 1, 1, 1, &o, &p);
    XpBrUpdate(&Table, Keys, &c, 1, 1, 1, &o, &p);
    XpBrUpdate(&Table, Keys, &d, 1, 1, 2, &o, &p);
    XpBrRelease(&Table, Keys, &a);
    XpBrRelease(&Table, Keys, &b);
    XpBrRelease(&Table, Keys, &c);
    XpBrFill(&Table, Keys);
    CHECK(Table.Pad[0].Present && Table.Pad[0].Pid == 2);
    CHECK(!Table.Pad[1].Present && !Table.Pad[2].Present && !Table.Pad[3].Present);
}

static LRESULT Send(DWORD id, UINT message, void *p1, LPARAM p2)
{
    return DriverProc(id, NULL, message, (LPARAM)p1, p2);
}

static void Driver(void)
{
    static const char a = 0, b = 0;
    XP_OPTIONS o;
    XP_PAD p;
    JOYCAPSW caps;
    JOYINFO info;
    unsigned char mark[sizeof(JOYCAPSW)];
    JOYINFOEX ex;
    size_t short_caps = (size_t)&((JOYCAPSW *)0)->wRmin;

    CHECK(Send(0, DRV_LOAD, NULL, 0) == 1 && Send(0, DRV_ENABLE, NULL, 0) == 1);
    CHECK(Send(0, DRV_OPEN, NULL, 0) == 1 && Send(0, DRV_OPEN, NULL, 1) == 2);
    CHECK(Send(0, DRV_OPEN, NULL, 2) == 0);
    CHECK(Send(1, RDC_JDD_GETNUMDEVS, NULL, 0) == 2);
    CHECK(Send(1, RDC_JDD_SETCALIBRATION, NULL, 0) == JOYERR_NOERROR);
    CHECK(Send(0, RDC_JDD_GETPOS, &info, 0) == JOYERR_PARMS);
    CHECK(Send(3, RDC_JDD_GETPOS, &info, 0) == JOYERR_PARMS);

    memset((void *)Keys, 0, sizeof(Keys));
    XpBrInit(&Table);
    Options(&o, 0);
    Rest(&p);
    DeviceThere = 0;
    CHECK(Send(1, RDC_JDD_GETPOS, &info, 0) == JOYERR_UNPLUGGED);
    CHECK(Send(1, RDC_JDD_GETDEVCAPS, &caps, sizeof(caps)) == JOYERR_NOERROR);
    CHECK(caps.wNumAxes == 5 && caps.wXmax == 65535 && caps.szPname[0] == L'G');

    DeviceThere = 1;
    CHECK(Send(1, RDC_JDD_GETPOS, &info, 0) == JOYERR_UNPLUGGED);
    p.LX = 32767;
    p.Buttons = XP_B_B | XP_B_START;
    p.Dpad = XP_D_DOWN;
    XpBrUpdate(&Table, Keys, &a, 1, 1, 2, &o, &p);
    CHECK(Send(1, RDC_JDD_GETPOS, &info, 0) == JOYERR_NOERROR);
    CHECK(info.wXpos == 65535 && info.wYpos == 32768 && info.wZpos == 32768);
    CHECK(info.wButtons == 0x2);                /* the first four alone */
    CHECK(Send(2, RDC_JDD_GETPOS, &info, 0) == JOYERR_UNPLUGGED);

    memset(&ex, 0, sizeof(ex));
    ex.dwSize = sizeof(ex);
    ex.dwFlags = JOY_RETURNALL;
    CHECK(Send(1, RDC_JDD_GETPOSEX, &ex, sizeof(ex)) == JOYERR_NOERROR);
    CHECK(ex.dwXpos == 65535 && ex.dwRpos == 32768 && ex.dwPOV == 18000);
    CHECK(ex.dwButtons == (0x0002 | 0x0080) && ex.dwButtonNumber == 2);
    p.Buttons = XP_B_START;                     /* button 8 alone */
    p.Dpad = XP_D_UP | XP_D_RIGHT;
    XpBrUpdate(&Table, Keys, &a, 1, 1, 2, &o, &p);
    CHECK(Send(1, RDC_JDD_GETPOSEX, &ex, sizeof(ex)) == JOYERR_NOERROR);
    CHECK(ex.dwButtonNumber == 8 && ex.dwPOV == 0);
    p.Buttons = 0;
    p.Dpad = XP_D_DOWN | XP_D_LEFT;
    XpBrUpdate(&Table, Keys, &a, 1, 1, 2, &o, &p);
    CHECK(Send(1, RDC_JDD_GETPOSEX, &ex, sizeof(ex)) == JOYERR_NOERROR);
    CHECK(ex.dwButtonNumber == 0 && ex.dwPOV == 18000);
    ex.dwFlags = JOY_RETURNALL | JOY_RETURNPOVCTS;
    CHECK(Send(1, RDC_JDD_GETPOSEX, &ex, sizeof(ex)) == JOYERR_NOERROR);
    CHECK(ex.dwPOV == 22500);
    ex.dwSize = sizeof(ex) - 4;
    CHECK(Send(1, RDC_JDD_GETPOSEX, &ex, sizeof(ex)) == JOYERR_PARMS);

    Options(&o, 2);
    XpBrUpdate(&Table, Keys, &b, 1, 1, 3, &o, &p);
    CHECK(Send(2, RDC_JDD_GETDEVCAPS, &caps, sizeof(caps)) == JOYERR_NOERROR);
    CHECK(caps.wNumAxes == 6 && (caps.wCaps & JOYCAPS_HASV) && caps.wNumButtons == 11);
    /* NT 3.x's shorter JOYCAPS: nothing is written past it. */
    memset(mark, 0xA5, sizeof(mark));
    CHECK(Send(1, RDC_JDD_GETDEVCAPS, mark, (LPARAM)short_caps) == JOYERR_NOERROR);
    CHECK(mark[short_caps] == 0xA5 && mark[sizeof(mark) - 1] == 0xA5 && mark[0] == 0);
    CHECK(Send(1, RDC_JDD_GETDEVCAPS, NULL, sizeof(caps)) == JOYERR_PARMS);
}

int main(void)
{
    Mapping();
    Slots();
    Driver();
    if (failures) {
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("PASS: %d checks, 0 failures\n", checks);
    return 0;
}
