/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The Setup window with a pretend engine: nothing is installed.
 *   WIZDEMO            a first installation, page by page
 *   WIZDEMO again      a second run
 *   WIZDEMO 17         one state, by the number of its picture
 *   WIZDEMO shots DIR  every state, each saved as a picture of the screen */
#include "pretend.h"
#include "../../../include/rdchver.h"
#include "../wizbrowse.h"

#define TITLE "RDC WinHID Setup " RDCH_PRODUCT_VERSION

static char folder[MAX_PATH];
static HANDLE go, stopped;
static volatile LONG quit, answered;
static struct pretend now;
static const char *now_name;

static void zero(void *data, unsigned size)
{
    BYTE *b = data;

    while (size--) *b++ = 0;
}

static void save(HWND w, const char *name)
{
    BYTE *bits;
    char path[MAX_PATH + 16];
    BITMAPFILEHEADER head;
    BITMAPINFO info;
    HDC screen = GetDC(NULL), mem;
    HBITMAP bitmap;
    HGDIOBJ old;
    HANDLE file;
    RECT r;
    DWORD wrote;
    int width, height, bytes;

    GetWindowRect(w, &r);
    width = r.right - r.left;
    height = r.bottom - r.top;
    mem = CreateCompatibleDC(screen);
    bitmap = CreateCompatibleBitmap(screen, width, height);
    old = SelectObject(mem, bitmap);
    BitBlt(mem, 0, 0, width, height, screen, r.left, r.top, SRCCOPY);
    SelectObject(mem, old);
    wsprintfA(path, "%s\\%s.BMP", folder, name);
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        bytes = (width * 3 + 3) & ~3;
        zero(&head, sizeof(head));
        zero(&info, sizeof(info));
        head.bfType = 0x4d42;
        head.bfOffBits = 14 + sizeof(BITMAPINFOHEADER);
        head.bfSize = head.bfOffBits + (DWORD)bytes * (DWORD)height;
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 24;
        WriteFile(file, &head, 14, &wrote, NULL);
        WriteFile(file, &info.bmiHeader, sizeof(BITMAPINFOHEADER), &wrote, NULL);
        bits = VirtualAlloc(NULL, (DWORD)bytes * (DWORD)height, MEM_COMMIT, PAGE_READWRITE);
        if (bits) {
            GetDIBits(mem, bitmap, 0, (UINT)height, bits, &info, DIB_RGB_COLORS);
            WriteFile(file, bits, (DWORD)bytes * (DWORD)height, &wrote, NULL);
            VirtualFree(bits, 0, MEM_RELEASE);
        }
        CloseHandle(file);
    }
    DeleteObject(bitmap);
    DeleteDC(mem);
    ReleaseDC(NULL, screen);
}

/* What a user would press to come to a state that needs it. */
static void press(HWND w, WORD id)
{
    SendMessageA(w, WM_COMMAND, id, 0);
}

static HWND box(void)
{
    return FindWindowA("RdcSetupBox", NULL);
}

static void bring(void)
{
    HWND w = wiz_window();
    int i;

    if (now.mode == WZ_CHOOSE) {
        SendMessageA(w, WM_KEYDOWN, VK_HOME, 0);
        for (i = 0; i < now.line; ++i) SendMessageA(w, WM_KEYDOWN, VK_DOWN, 0);
        if (now.open) {
            SendMessageA(w, WM_KEYDOWN, VK_END, 0);
            SendMessageA(w, WM_KEYDOWN, VK_RIGHT, 0);
            SendMessageA(w, WM_KEYDOWN, VK_DOWN, 0);
        }
    }
    if (now.mode == WZ_FOLDER && now.view.folder_code) press(w, ID_NEXT);
    switch (now.box) {
    case PB_DETAILS:
    case PB_PLAN: PostMessageA(w, WM_COMMAND, ID_DETAILS, 0); break;
    case PB_BROWSE: PostMessageA(w, WM_COMMAND, ID_BROWSE, 0); break;
    case PB_CANCEL:
        SendMessageA(w, WM_KEYDOWN, VK_SPACE, 0);
        SendMessageA(w, WM_KEYDOWN, VK_SPACE, 0);
        PostMessageA(w, WM_COMMAND, ID_CANCEL, 0);
        break;
    }
}

static DWORD WINAPI camera(LPVOID unused)
{
    unsigned n;

    (void)unused;
    for (;;) {
        WaitForSingleObject(go, INFINITE);
        if (quit) break;
        Sleep(1500);
        bring();
        for (n = 0; now.box != PB_NONE && !box() && n < 100; ++n) Sleep(100);
        Sleep(600);
        /* Both calls end only when the window has caught up. */
        SendMessageA(wiz_window(), WM_NULL, 0, 0);
        UpdateWindow(wiz_window());
        if (box()) UpdateWindow(box());
        save(wiz_window(), now_name);
        if (box()) SendMessageA(box(), WM_COMMAND, ID_CANCEL, 0);
        /* A page with a choice asks first; a slow PC takes its time. */
        for (n = 0; !answered && n < 100; ++n) {
            Sleep(100);
            if (!answered) SendMessageA(box() ? box() : wiz_window(), WM_COMMAND, box() && now.box != PB_CHANGED ? ID_NEXT : ID_CANCEL, 0);
        }
        SetEvent(stopped);
    }
    return 0;
}

/* One state alone: its box is opened, and the user goes on from there. */
static DWORD WINAPI opener(LPVOID unused)
{
    (void)unused;
    Sleep(400);
    bring();
    return 0;
}

static int judge_as_said(struct wiz_folder *f, const char *path)
{
    (void)f;
    (void)path;
    return now.view.folder_code;
}

/* The state in the window, until it is answered. */
static void one(unsigned n, int picture)
{
    HANDLE thread;
    DWORD id;

    pretend_make(n, &now);
    now_name = pretend_name(n);
    if (now.mode == WZ_FOLDER) ((struct wiz_folder *)now.data)->judge = judge_as_said;
    if (picture) {
        ResetEvent(stopped);
        answered = 0;
        SetEvent(go);
    } else {
        thread = CreateThread(NULL, 0, opener, NULL, 0, &id);
        if (thread) CloseHandle(thread);
    }
    switch (now.mode) {
    case WZ_START: wiz_start(now.data); break;
    case WZ_SEARCH:
    case WZ_WORK_PAGE:
        if (now.mode == WZ_SEARCH) wiz_look();
        else {
            wiz_work(now.work.task, now.work.steps);
            if (now.work.now == WZ_UNDO) wiz_step(now.work.failed, -1, 0);
            wiz_step(now.work.now, now.work.kind, now.work.twin);
        }
        wiz_windows_asks(now.asks);
        if (!picture) Sleep(5000);
        break;
    case WZ_CHOOSE:
        if (now.view.only_add) {
            /* The first page says so. */
            static struct wiz_state s;
            zero(&s, sizeof(s));
            s.only_add = 1;
            SendMessageA(wiz_window(), WM_USER + 200, WZ_START, (LPARAM)&s);
        }
        wiz_choose(now.data);
        break;
    case WZ_FOLDER: wiz_folder(now.data); break;
    case WZ_CHECK:
        if (now.box == PB_CHANGED) {
            SendMessageA(wiz_window(), WM_USER + 200, WZ_CHECK, (LPARAM)now.data);
            wiz_changed();
        } else
            wiz_check(now.data);
        break;
    case WZ_CALIBRATE: wiz_calibrate(); break;
    case WZ_FINISH: wiz_finish(now.data); break;
    case WZ_STOP: wiz_stop(now.data); break;
    case WZ_POINTER: wiz_pointer(*(int *)now.data); break;
    }
    answered = 1;
    if (picture) WaitForSingleObject(stopped, 60000);
}

static const char *arguments(void)
{
    const char *s = GetCommandLineA();
    int quoted = 0;

    for (; *s && (quoted || *s != ' '); ++s) quoted ^= *s == '"';
    while (*s == ' ') ++s;
    return s;
}

void WINAPI DemoEntry(void)
{
    const char *say = arguments();
    unsigned n;
    DWORD id;

    if (!wiz_open(TITLE)) ExitProcess(1);
    if (say[0] == 's' && lstrlenA(say) > 6) {
        for (say += 6; *say == ' ' || *say == '"'; ++say) {}
        wiz_copy(folder, say, sizeof(folder) - 16);
        for (n = (unsigned)lstrlenA(folder); n && (folder[n - 1] == ' ' || folder[n - 1] == '"'); ) folder[--n] = 0;
        CreateDirectoryA(folder, NULL);
        go = CreateEventA(NULL, FALSE, FALSE, NULL);
        stopped = CreateEventA(NULL, TRUE, FALSE, NULL);
        CloseHandle(CreateThread(NULL, 0, camera, NULL, 0, &id));
        for (n = 0; n < pretend_count(); ++n) one(n, 1);
        quit = 1;
        SetEvent(go);
    } else if (say[0] >= '0' && say[0] <= '9') {
        for (n = 0; n < pretend_count(); ++n)
            if (!lstrcmpiA(pretend_name(n), say)) {
                one(n, 0);
            }
    } else
        pretend_run(say);
    wiz_close();
    ExitProcess(0);
}
