/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * padprobe.c - what a Windows program gets from a touch pad, for the guest readings of
 * rdcutpad.sys (design record 0034).
 *
 *   PADPROBE seconds file
 *
 * A window over the whole screen takes the mouse and keyboard messages for that long, keeps
 * the pointer in the middle after every move so that it cannot stop at an edge, and then
 * writes one line per count to the file. After USBWIN 1.3's test program of its touch pad
 * tests in the counts it takes.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif

static long Right, Left, Down, Up, WheelUp, WheelDown, Ctrl, CtrlUp;
static long Press[3], Release[3], Keys;
static int Centre;

static void Count(HWND w, UINT msg, WPARAM wp)
{
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: Press[0]++; break;
    case WM_LBUTTONUP: Release[0]++; break;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: Press[1]++; break;
    case WM_RBUTTONUP: Release[1]++; break;
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: Press[2]++; break;
    case WM_MBUTTONUP: Release[2]++; break;
    case WM_MOUSEWHEEL:
        if ((short)HIWORD(wp) > 0) WheelUp++;
        else WheelDown++;
        break;
    case WM_KEYDOWN:
        Keys++;
        if (wp == VK_CONTROL && !Centre) Ctrl++, Centre = 1;
        break;
    case WM_KEYUP:
        if (wp == VK_CONTROL) CtrlUp++, Centre = 0;
        break;
    }
    (void)w;
}

static LRESULT CALLBACK Proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEMOVE) {
        POINT p, mid;
        long dx, dy;

        GetCursorPos(&p);
        mid.x = GetSystemMetrics(SM_CXSCREEN) / 2;
        mid.y = GetSystemMetrics(SM_CYSCREEN) / 2;
        dx = p.x - mid.x;
        dy = p.y - mid.y;
        if (dx > 0) Right += dx; else Left -= dx;
        if (dy > 0) Down += dy; else Up -= dy;
        if (dx || dy) SetCursorPos(mid.x, mid.y);
        return 0;
    }
    Count(w, msg, wp);
    return DefWindowProc(w, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS wc;
    HWND w;
    MSG m;
    int seconds = atoi(cmd);
    const char *file = strchr(cmd, ' ');
    DWORD end;
    FILE *f;

    (void)hp;
    (void)show;
    if (seconds <= 0 || !file) return 2;
    while (*file == ' ') file++;
    memset(&wc, 0, sizeof(wc));
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = Proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszClassName = "PADPROBE";
    RegisterClass(&wc);
    w = CreateWindowEx(WS_EX_TOPMOST, "PADPROBE", "PADPROBE", WS_POPUP | WS_VISIBLE, 0, 0,
                       GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, hi, NULL);
    SetForegroundWindow(w);
    SetFocus(w);
    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2);
    SetTimer(w, 1, 100, NULL);
    end = GetTickCount() + (DWORD)seconds * 1000;
    while ((long)(GetTickCount() - end) < 0 && GetMessage(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    f = fopen(file, "w");
    if (!f) return 3;
    fprintf(f, "move right=%ld left=%ld down=%ld up=%ld\n", Right, Left, Down, Up);
    fprintf(f, "left press=%ld release=%ld\n", Press[0], Release[0]);
    fprintf(f, "right press=%ld release=%ld\n", Press[1], Release[1]);
    fprintf(f, "middle press=%ld release=%ld\n", Press[2], Release[2]);
    fprintf(f, "wheel up=%ld down=%ld\n", WheelUp, WheelDown);
    fprintf(f, "ctrl down=%ld up=%ld keys=%ld\n", Ctrl, CtrlUp, Keys);
    fclose(f);
    return 0;
}
