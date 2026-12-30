/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Host tests of the joystick bridge (record 0037): rdcupbrc.c's mapping and
 * slot table, and RDCUPJOY.DLL's messages (rdcupjoy.c, with the control
 * device replaced by a table here). Built and run by ../padtest.py.
 */
#define RDCUPJOY_HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../rdcupjoy.c"
#include "hidpadv.h"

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

int ReadBridge(XP_BRIDGE *br)
{
    if (DeviceThere != 1)
        return DeviceThere;             /* 0 no device, -1 no answer */
    *br = Table;
    return 1;
}

/* The stand-in's answer; 0 bytes: it does not answer. */
static XU8 StandIn[XP_HID_HEAD + 4 * XP_HID_ENTRY];
static DWORD StandInBytes;

BOOL ReadHid(void *bytes, DWORD size, DWORD *got)
{
    if (!StandInBytes || size < StandInBytes)
        return FALSE;
    memcpy(bytes, StandIn, StandInBytes);
    *got = StandInBytes;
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

static void HidTable(const XP_HID_PAD pads[XP_HID_PADS])
{
    XU32 head[4];

    head[0] = sizeof(StandIn);
    head[1] = XP_HID_VERSION;
    head[2] = XP_HID_HEAD;
    head[3] = XP_HID_ENTRY;
    memcpy(StandIn, head, sizeof(head));
    memset(StandIn + XP_HID_HEAD, 0, 4 * XP_HID_ENTRY);
    memcpy(StandIn + XP_HID_HEAD, pads, XP_HID_PADS * sizeof(*pads));
    StandInBytes = sizeof(StandIn);
}

static XP_HID_PAD HidPad(XU32 serial, XU32 pid, XU32 buttons)
{
    XP_HID_PAD h;

    memset(&h, 0, sizeof(h));
    h.Present = 1;
    h.Serial = serial;
    h.Vid = 0x046D;
    h.Pid = pid;
    h.Joy.NumButtons = 8;
    h.Joy.X = h.Joy.Y = h.Joy.Z = h.Joy.R = h.Joy.U = h.Joy.V = 32768;
    h.Joy.Pov = XP_JOY_CENTRED;
    h.Joy.Buttons = buttons;
    return h;
}

static XP_BR_PAD OldPad(XU32 pid, XU32 buttons)
{
    XP_BR_PAD p;

    memset(&p, 0, sizeof(p));
    p.Present = 1;
    p.Vid = 0x045E;
    p.Pid = pid;
    p.Joy.NumButtons = 11;
    p.Joy.Pov = XP_JOY_CENTRED;
    p.Joy.Buttons = buttons;
    return p;
}

/* Every vector. The reader is told of just its bytes; zeros follow them, so
 * that an altered reader which goes past them fails its check instead of
 * faulting by where the block happens to lie. */
#define PAST_VECTOR 4096
static void Vectors(void)
{
    XP_HID_PAD out[XP_HID_PADS], mark[XP_HID_PADS];
    XU8 *exact;
    int n, taken;

    CHECK(sizeof(XP_HID_PAD) == XP_HID_ENTRY - 8);
    for (n = 0; n < HIDPADV_COUNT; n++) {
        const HIDPADV *v = &hidpadv[n];
        int i, k, same = 1;

        exact = (XU8 *)calloc(v->Len + PAST_VECTOR, 1);
        memcpy(exact, v->Bytes, v->Len);
        memset(out, 0x5A, sizeof(out));
        memset(mark, 0x5A, sizeof(mark));
        taken = XpHidRead(exact, v->Len, out);
        if (taken != (v->Expect != NULL))
            printf("vector: %s\n", v->Name);
        CHECK(taken == (v->Expect != NULL));
        if (!v->Expect) {
            CHECK(!memcmp(out, mark, sizeof(out)));
        } else {
            for (i = 0; i < XP_HID_PADS; i++)
                for (k = 0; k < (int)(sizeof(XP_HID_PAD) / 4); k++)
                    if (((XU32 *)&out[i])[k] != v->Expect[i * 16 + k])
                        same = 0;
            if (!same)
                printf("vector: %s\n", v->Name);
            CHECK(same);
        }
        free(exact);
    }
}

/* A read in the page that cannot be read; any other fault ends the run. */
static int PastEdge(const EXCEPTION_POINTERS *e, const XU8 *edge)
{
    const EXCEPTION_RECORD *r = e->ExceptionRecord;
    const XU8 *at;

    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->ExceptionInformation[0])
        return EXCEPTION_CONTINUE_SEARCH;
    at = (const XU8 *)r->ExceptionInformation[1];
    return at >= edge && at < edge + 0x1000 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

/* The unaltered reader again, each vector ending where a page that cannot be
 * read begins: a byte past what it is told of is a fault. Run last and only
 * where all else passed, so that an altered reader reports its own check
 * before it can fault. */
static void VectorsAtEdge(void)
{
    XP_HID_PAD out[XP_HID_PADS];
    XU8 *pages;
    DWORD old;
    int n, past;

    pages = (XU8 *)VirtualAlloc(NULL, 0x3000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    /* Not a check: an altered reader is not rejected by a page that failed. */
    if (!pages || !VirtualProtect(pages + 0x2000, 0x1000, PAGE_NOACCESS, &old)) {
        printf("no guard page\n");
        exit(2);
    }
    for (n = 0; n < HIDPADV_COUNT; n++) {
        const HIDPADV *v = &hidpadv[n];
        XU8 *edge = pages + 0x2000 - v->Len;

        CHECK(v->Len <= 0x2000);
        memcpy(edge, v->Bytes, v->Len);
        past = 0;
        __try {
            XpHidRead(edge, v->Len, out);
        } __except (PastEdge(GetExceptionInformation(), pages + 0x2000)) {
            past = 1;
        }
        if (past)
            printf("vector: %s\n", v->Name);
        CHECK(!past);
    }
    VirtualFree(pages, 0, MEM_RELEASE);
}

static XP_BRIDGE Old, Out;
static XP_HID_PAD Hid[XP_HID_PADS];
static XP_MERGE M;

static void Empty(void)
{
    memset(&M, 0, sizeof(M));
    memset(&Old, 0, sizeof(Old));
    memset(Hid, 0, sizeof(Hid));
}

/* The buttons of the pad in each joystick, 0 where there is none. */
static int Shows(unsigned shown, XU32 a, XU32 b, XU32 c, XU32 d)
{
    XpMerge(&M, &Old, Hid, shown, &Out);
    return (Out.Pad[0].Present ? Out.Pad[0].Joy.Buttons : 0) == a &&
           (Out.Pad[1].Present ? Out.Pad[1].Joy.Buttons : 0) == b &&
           (Out.Pad[2].Present ? Out.Pad[2].Joy.Buttons : 0) == c &&
           (Out.Pad[3].Present ? Out.Pad[3].Joy.Buttons : 0) == d;
}

static void Numbers(void)
{
    /* No HID pad yet: the pad driver's table as it is, gaps and all. */
    Empty();
    Old.Pad[1] = OldPad(2, 2);
    Old.Pad[3] = OldPad(4, 4);
    CHECK(Shows(2, 0, 2, 0, 4) && Out.Size == sizeof(Out) && Out.Version == XP_BR_VERSION);
    CHECK(Shows(2, 0, 2, 0, 4));                /* and stays so */
    CHECK(Out.Pad[1].Joy.Axes == XP_JOY_HASPOV && Out.Pad[1].Vid == 0x045E);
    Old.Pad[1].Present = 0;
    Old.Pad[0] = Old.Pad[3];
    Old.Pad[3].Present = 0;
    CHECK(Shows(2, 4, 0, 0, 0));

    /* A HID pad first; an Xbox pad plugged later does not move it. */
    Empty();
    Hid[0] = HidPad(1, 1, 0x10);
    CHECK(Shows(2, 0x10, 0, 0, 0) && !Out.Pad[0].Joy.Axes);
    Old.Pad[0] = OldPad(1, 1);
    CHECK(Shows(2, 0x10, 1, 0, 0));
    /* A second HID pad waits, and takes the number that frees. */
    Hid[1] = HidPad(2, 2, 0x20);
    CHECK(Shows(2, 0x10, 1, 0x20, 0));
    Hid[0].Present = 0;
    CHECK(Shows(2, 0x20, 1, 0, 0));
    /* A pad plugged anew is another pad, even in the same entry. */
    Hid[1].Serial = 3;
    Hid[1].Joy.Buttons = 0x40;
    CHECK(Shows(2, 0x40, 1, 0, 0));
    /* A lower number free: a pad that stays keeps its own, also over a table
     * that did not come; one plugged anew takes the free one. */
    Empty();
    Old.Pad[0] = OldPad(1, 1);
    Hid[0] = HidPad(1, 1, 0x10);
    CHECK(Shows(4, 1, 0x10, 0, 0));
    Old.Pad[0].Present = 0;
    CHECK(Shows(4, 0, 0x10, 0, 0));
    XpMerge(&M, &Old, NULL, 4, &Out);
    CHECK(Shows(4, 0, 0x10, 0, 0));
    Hid[0].Serial = 2;
    CHECK(Shows(4, 0x10, 0, 0, 0));

    /* One unplugged and one plugged between two polls: the pad that waits
     * gets the freed number, not the new one. */
    Empty();
    Hid[0] = HidPad(1, 1, 0x10);
    Hid[1] = HidPad(2, 2, 0x20);
    Hid[2] = HidPad(3, 3, 0x40);
    CHECK(Shows(2, 0x10, 0x20, 0x40, 0));
    Hid[0] = HidPad(4, 4, 0x80);
    CHECK(Shows(2, 0x40, 0x20, 0x80, 0));

    /* A table that did not come moves none of its pads, and the other's
     * pad takes the freed number. */
    Empty();
    Old.Pad[0] = OldPad(1, 1);
    Old.Pad[1] = OldPad(2, 2);
    CHECK(Shows(2, 1, 2, 0, 0));
    Hid[0] = HidPad(1, 1, 0x10);
    CHECK(Shows(2, 1, 2, 0x10, 0));
    Old.Pad[2] = OldPad(3, 4);
    CHECK(Shows(2, 1, 2, 0x10, 4));
    Old.Pad[0].Present = 0;
    XpMerge(&M, &Old, NULL, 2, &Out);
    CHECK(Out.Pad[0].Present && Out.Pad[0].Joy.Buttons == 4 && Out.Pad[1].Joy.Buttons == 2);
    CHECK(Shows(2, 4, 2, 0x10, 0));

    /* The other way round: the Xbox pad keeps its number when the HID pad
     * before it goes. */
    Empty();
    Hid[0] = HidPad(1, 1, 0x10);
    Old.Pad[0] = OldPad(1, 1);
    CHECK(Shows(2, 1, 0x10, 0, 0));             /* both at once: the driver's first */
    Old.Pad[0].Present = 0;
    CHECK(Shows(2, 0, 0x10, 0, 0));

    /* A table that did not come keeps the numbers and shows nothing. */
    Empty();
    Hid[0] = HidPad(1, 1, 0x10);
    CHECK(Shows(4, 0x10, 0, 0, 0));
    Old.Pad[0] = OldPad(1, 1);
    CHECK(Shows(4, 0x10, 1, 0, 0));
    XpMerge(&M, &Old, NULL, 4, &Out);
    CHECK(!Out.Pad[0].Present && Out.Pad[1].Present);
    XpMerge(&M, NULL, Hid, 4, &Out);
    CHECK(Out.Pad[0].Present && !Out.Pad[1].Present);
    CHECK(Shows(4, 0x10, 1, 0, 0));

    /* The pad driver moves a pad past its own two shown slots into a freed
     * one: the same pad. */
    Empty();
    Hid[0] = HidPad(1, 1, 0x10);
    CHECK(Shows(4, 0x10, 0, 0, 0));
    Old.Pad[0] = OldPad(1, 1);
    Old.Pad[1] = OldPad(2, 2);
    Old.Pad[2] = OldPad(3, 4);
    CHECK(Shows(4, 0x10, 1, 2, 4));
    Old.Pad[0] = Old.Pad[2];
    Old.Pad[2].Present = 0;
    CHECK(Shows(4, 0x10, 0, 2, 4));

    /* A HID entry with a driver's pad's IDs is that pad again. */
    Empty();
    Hid[0] = HidPad(1, 1, 0x10);
    Hid[0].Vid = 0x045E;
    CHECK(Shows(4, 0x10, 0, 0, 0));
    Old.Pad[0] = OldPad(1, 1);
    CHECK(Shows(4, 1, 0, 0, 0));
    Empty();
    Old.Pad[0] = OldPad(1, 1);
    Hid[0] = HidPad(1, 1, 0x10);
    Hid[0].Vid = 0x045E;
    CHECK(Shows(4, 1, 0, 0, 0));

    /* Four of each: the first four numbers shown, all kept. */
    Empty();
    Hid[0] = HidPad(1, 1, 0x10);
    Hid[1] = HidPad(2, 2, 0x20);
    Hid[2] = HidPad(3, 3, 0x40);
    Hid[3] = HidPad(4, 4, 0x80);
    Old.Pad[0] = OldPad(1, 1);
    Old.Pad[1] = OldPad(2, 2);
    Old.Pad[2] = OldPad(3, 4);
    Old.Pad[3] = OldPad(4, 8);
    CHECK(Shows(4, 1, 2, 4, 8));
    memset(Old.Pad, 0, sizeof(Old.Pad));
    CHECK(Shows(4, 0x10, 0x20, 0x40, 0x80));
}

/* The DLL over both tables. */
static void Both(void)
{
    XP_HID_PAD pads[XP_HID_PADS];
    JOYCAPSW caps;
    JOYINFOEX ex;
    JOYINFO info;

    memset(&Merge, 0, sizeof(Merge));
    DeviceThere = 0;
    memset(pads, 0, sizeof(pads));
    pads[0] = HidPad(1, 1, 0x80);
    pads[0].Joy.Axes = XP_JOY_HASR;
    pads[0].Joy.R = 100;
    HidTable(pads);
    memset(&ex, 0, sizeof(ex));
    ex.dwSize = sizeof(ex);
    ex.dwFlags = JOY_RETURNALL;
    CHECK(Send(1, RDC_JDD_GETPOSEX, &ex, sizeof(ex)) == JOYERR_NOERROR);
    CHECK(ex.dwButtons == 0x80 && ex.dwButtonNumber == 8 && ex.dwRpos == 100);
    CHECK(Send(1, RDC_JDD_GETDEVCAPS, &caps, sizeof(caps)) == JOYERR_NOERROR);
    CHECK(caps.wNumButtons == 8 && caps.wNumAxes == 3 && caps.wCaps == JOYCAPS_HASR);
    pads[0].Joy.Axes |= XP_JOY_HASPOV;
    HidTable(pads);
    CHECK(Send(1, RDC_JDD_GETDEVCAPS, &caps, sizeof(caps)) == JOYERR_NOERROR);
    CHECK(caps.wCaps & JOYCAPS_HASPOV);
    CHECK(Send(2, RDC_JDD_GETPOS, &info, 0) == JOYERR_UNPLUGGED);
    /* A table of another version is not read. */
    StandIn[4] = 2;
    CHECK(Send(1, RDC_JDD_GETPOS, &info, 0) == JOYERR_UNPLUGGED);
    StandInBytes = 0;
    CHECK(Send(1, RDC_JDD_GETPOS, &info, 0) == JOYERR_UNPLUGGED);
    HidTable(pads);
    CHECK(Send(1, RDC_JDD_GETPOS, &info, 0) == JOYERR_NOERROR);
}

int main(void)
{
    Mapping();
    Slots();
    Driver();
    Vectors();
    Numbers();
    Both();
    if (!failures)
        VectorsAtEdge();
    if (failures) {
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("PASS: %d checks, 0 failures\n", checks);
    return 0;
}
