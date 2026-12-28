/* tptestw.c - Windows 3.x test program of the touchpad tests (tests/qemu/w3tp.py): the
 * mouse and key messages a Windows program gets. A window over the whole screen; every
 * 50 ms it writes to COM1, when something changed,
 *   M x=<x> y=<y> b=<buttons> p=<left downs>/<right downs> r=<left ups>/<right ups>
 * (the pointer position on the screen) and for every WM_CHAR
 *   K <scan code> <character>
 * "TPTESTW-READY" at the start; after [TPTESTW] Secs= seconds (WIN.INI) "TPTESTW-DONE",
 * and Windows ends.
 *
 * Built with OpenWatcom (tests/qemu/w3tp.py builds it). Copyright (C) 2026 ages2001.
 * GPL-2.0-only.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static HFILE com = HFILE_ERROR;
static int mx, my, mb, pl, pr, rl, rr, dirty = 1;
static DWORD t_end;

static void out(const char *s)
{
    if (com != HFILE_ERROR) _lwrite(com, s, (UINT)lstrlen(s));
}

LRESULT CALLBACK WndProc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    char line[96];
    switch (msg) {
    case WM_MOUSEMOVE:
        {
            POINT pt;
            GetCursorPos(&pt);
            if (pt.x != mx || pt.y != my) dirty = 1;
            mx = pt.x; my = pt.y;
        }
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: pl++; mb |= 1; dirty = 1; return 0;
    case WM_LBUTTONUP: rl++; mb &= ~1; dirty = 1; return 0;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: pr++; mb |= 2; dirty = 1; return 0;
    case WM_RBUTTONUP: rr++; mb &= ~2; dirty = 1; return 0;
    case WM_CHAR:
        sprintf(line, "K %02x %02x\r\n", (unsigned)((lp >> 16) & 0xFF), (unsigned)(wp & 0xFF));
        out(line);
        return 0;
    case WM_TIMER:
        if (dirty) {
            dirty = 0;
            sprintf(line, "M x=%d y=%d b=%d p=%d/%d r=%d/%d\r\n", mx, my, mb, pl, pr, rl, rr);
            out(line);
        }
        if (GetTickCount() > t_end) {
            KillTimer(hw, 1);
            out("TPTESTW-DONE\r\n");
            ExitWindows(0, 0);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hw, msg, wp, lp);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS wc;
    HWND hw;
    MSG m;
    OFSTRUCT of;
    (void)cmd; (void)show;
    com = OpenFile("COM1", &of, OF_WRITE);
    t_end = GetTickCount() + (DWORD)GetProfileInt("TPTESTW", "Secs", 60) * 1000UL;
    if (!hp) {
        memset(&wc, 0, sizeof(wc));
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hi;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = GetStockObject(WHITE_BRUSH);
        wc.lpszClassName = "TPTESTW";
        RegisterClass(&wc);
    }
    hw = CreateWindow("TPTESTW", "TPTESTW", WS_POPUP | WS_VISIBLE, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                      GetSystemMetrics(SM_CYSCREEN), NULL, NULL, hi, NULL);
    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2);
    SetFocus(hw);
    SetTimer(hw, 1, 50, NULL);
    out("TPTESTW-READY\r\n");
    while (GetMessage(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    return 0;
}
