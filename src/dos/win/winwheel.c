/* winwheel.c - PLATWHL.EXE: the helper of PLATMOU.DRV. It delivers wheel events and sends
   scroll messages for legacy targets, sets the back / forward buttons
   option, and scrolls windows by moving the mouse after a click of the wheel (autoscroll).

   WIN.INI [WinWheel]:
     Lines=3            scroll lines per fallback wheel notch
     Invert=0           1: reverse the wheel
     XButtons=1         back / forward buttons type Alt+Left / Alt+Right
     AutoScroll=1       wheel click in a window with scroll bars starts autoscroll
     AutoScrollSpeed=100   percent
     NoAutoScroll=...   window classes that get the middle button themselves (comma separated)
     MouseSpeed=100     pointer speed of the mice and touchpads, percent */
#include <windows.h>
#include <string.h>
#include "winapi.h"
#include "platid.h"
#ifdef PKG_HID
#include "hidid.h"
#include "rdchver.h"
#define HOST_VXD_ID HID_VXD_ID
#define MOUSE_DRIVER_FILE "RDCMOU.DRV"
#define MOUSE_DRIVER_INI "rdcmou.drv"
#define WHEEL_HELPER_NAME "RDC WinHID Wheel Helper " RDCH_PRODUCT_VERSION
#define WHEEL_WINDOW_TITLE WHEEL_HELPER_NAME
#else
#define HOST_VXD_ID PLAT_VXD_ID
#define MOUSE_DRIVER_FILE "PLATMOU.DRV"
#define MOUSE_DRIVER_INI "platmou.drv"
#define WHEEL_HELPER_NAME "PLATWHL"
#define WHEEL_WINDOW_TITLE "PLAT Wheel"
#endif
#include "wheelroute.h"

#define WM_PLATWHL    (WM_USER + 0x3D3)
#define WM_PLATTILT   (WM_USER + 0x3D4)
#define WM_PLATMBUTTON (WM_USER + 0x3D5)      /* wParam 1 middle button pressed, 0 released */
#define WM_PLATASEND  (WM_USER + 0x3D6)       /* a click ended autoscroll */

#define WO_XBUTTONS   0x01
#define WO_MIDDLE     0x02

typedef void (FAR PASCAL *SETWHEELPROC)(HWND);
typedef void (FAR PASCAL *SETOPTPROC)(WORD);
typedef DWORD (FAR PASCAL *AUTOSCROLLPROC)(WORD);
typedef void (FAR PASCAL *MIDDLEPROC)(WORD);

/* CallProc32W takes the target arguments followed by the entry point,
   pointer-conversion mask and argument count, in Win16 Pascal order.
   Bit 0 converts the last target argument from a far pointer. */
typedef DWORD (FAR PASCAL *LOAD32PROC)(LPCSTR, DWORD, DWORD);
typedef DWORD (FAR PASCAL *FREE32PROC)(DWORD);
typedef DWORD (FAR PASCAL *GET32PROC)(DWORD, LPCSTR);
typedef DWORD (FAR PASCAL *CALL32_0)(DWORD, DWORD, DWORD);
typedef DWORD (FAR PASCAL *CALL32_1)(DWORD, DWORD, DWORD, DWORD);
typedef DWORD (FAR PASCAL *CALL32_2)(DWORD, void FAR *, DWORD, DWORD, DWORD);
typedef DWORD (FAR PASCAL *CALL32_5)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);

/* Win32 GUITHREADINFO, including 32-bit HWND and RECT members. */
struct gui_thread_info32 {
    DWORD size, flags, active, focus, capture, menu, movesize, caret;
    LONG rect[4];
};

#define MOUSEEVENTF_WHEEL 0x0800L

static FARPROC call32;
static FREE32PROC free32;
static DWORD kernel32, user32;
static DWORD mouse_event32, gui_thread_info32, window_thread_process_id32;
static DWORD process_version32;

static HINSTANCE hInst;
static int lines_per_notch = 3;
static int invert;
static SETOPTPROC set_opts;
static AUTOSCROLLPROC auto_scroll;
static MIDDLEPROC middle_button;

/* programs with their own wheel-click handling (autoscroll, open link in a new window ...) */
static const char def_noauto[] = "Internet Explorer_Server,_WwG,EXCEL7,MozillaWindowClass,OperaWindowClass";
static char noauto[256];

static void wheel_close(void)
{
    if (user32) free32(user32);
    if (kernel32) free32(kernel32);
}

static void wheel_open(WORD win16_version)
{
    HMODULE kernel;
    LOAD32PROC load32;
    GET32PROC get32;
    DWORD get_version32, version;

    if (LOBYTE(win16_version) < 3 ||
        (LOBYTE(win16_version) == 3 && HIBYTE(win16_version) < 95))
        return;
    kernel = GetModuleHandle("KERNEL");
    if (!kernel) return;
    load32 = (LOAD32PROC)GetProcAddress(kernel, "LOADLIBRARYEX32W");
    free32 = (FREE32PROC)GetProcAddress(kernel, "FREELIBRARY32W");
    get32 = (GET32PROC)GetProcAddress(kernel, "GETPROCADDRESS32W");
    call32 = GetProcAddress(kernel, "CALLPROC32W");
    if (!load32 || !free32 || !get32 || !call32) return;

    kernel32 = load32("KERNEL32.DLL", 0, 0);
    if (!kernel32) return;
    get_version32 = get32(kernel32, "GetVersion");
    version = get_version32 ? ((CALL32_0)call32)(get_version32, 0, 0) : 0;
    if (!wheel_native_version(version)) {
        free32(kernel32);
        kernel32 = 0;
        return;
    }
    process_version32 = get32(kernel32, "GetProcessVersion");
    if (!process_version32) return;

    user32 = load32("USER32.DLL", 0, 0);
    if (!user32) return;
    mouse_event32 = get32(user32, "mouse_event");
    gui_thread_info32 = get32(user32, "GetGUIThreadInfo");
    window_thread_process_id32 = get32(user32, "GetWindowThreadProcessId");
}

static int focus_supports_native_wheel(void)
{
    struct gui_thread_info32 gui;
    DWORD pid = 0;
    DWORD version;

    gui.size = sizeof(gui);
    /* Thread 0 selects the foreground queue. */
    if (!((CALL32_2)call32)(0, &gui, gui_thread_info32, 1, 2) || !gui.focus)
        return 0;
    /* The return value is a thread ID. PID 0 would query our own process. */
    if (!((CALL32_2)call32)(gui.focus, &pid, window_thread_process_id32, 1, 2) || !pid)
        return 0;
    version = ((CALL32_1)call32)(pid, process_version32, 0, 1);
    return wheel_native_process_version(version);
}

/* ---- autoscroll ---- */
#define AS_IDLE     0
#define AS_PASS     1           /* the middle button was handed to the program */
#define AS_PENDING  2           /* pressed over a window that scrolls: click or drag? */
#define AS_CLICK    3           /* running after a click, the next click ends it */
#define AS_HOLD     4           /* running while the button is held after a drag */
#define AS_TIMER    1
#define AS_TICK     30          /* ms */
#define AS_DEAD     8           /* mouse counts around the origin that do not scroll */
#define AS_MOVE     4           /* pixels that make a press a drag */

static int as_state;
static int as_speed = 100;
static HWND as_vt, as_vbar, as_ht, as_hbar;    /* vertical / horizontal target and scroll bar control */
static POINT as_press;
static DWORD as_last;
static long as_acc_v, as_acc_h;                 /* thousandths of a line */
static HCURSOR as_cur[5];                       /* origin, up, down, left, right */
static int as_ci;                               /* the one shown */
static HWND as_mark;                            /* small window under the held cursor */
static int win30;                               /* Windows 3.0: no topmost windows */
static BYTE as_keys[256];

static BOOL has_style(HWND h, DWORD st)
{
    return (GetWindowLong(h, GWL_STYLE) & st) != 0;
}

static BOOL is_class(HWND h, const char *name)
{
    char cls[32];
    GetClassName(h, cls, sizeof(cls));
    return lstrcmpi(cls, name) == 0;
}

/* find a scroll bar control among the children of h */
static HWND find_scrollbar(HWND h, BOOL vertical)
{
    HWND c;
    for (c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        if (!IsWindowVisible(c)) continue;
        if (is_class(c, "ScrollBar")) {
            DWORD st = GetWindowLong(c, GWL_STYLE);
            if (vertical ? (st & SBS_VERT) : !(st & SBS_VERT)) return c;
        }
    }
    return 0;
}

/* the window that scrolls for the window h: one with a built-in scroll bar (walking up to the
   top level), a list box, or the parent of a separate scroll bar control (*bar) */
static HWND find_target(HWND h, BOOL vertical, HWND *bar)
{
    HWND target, w, sb = 0;
    DWORD need = vertical ? WS_VSCROLL : WS_HSCROLL;
    *bar = 0;
    for (target = h; target; target = GetParent(target)) {
        if (has_style(target, need)) return target;
        if (vertical && (is_class(target, "ListBox") || is_class(target, "ComboLBox"))) return target;
    }
    for (w = h; w && !sb; w = GetParent(w)) sb = find_scrollbar(w, vertical);
    if (!sb) return 0;
    *bar = sb;
    return GetParent(sb);
}

/* n lines: positive up / left, negative down / right */
static void scroll_lines(HWND target, HWND bar, BOOL vertical, int n)
{
    UINT msg = vertical ? WM_VSCROLL : WM_HSCROLL;
    WPARAM code = n > 0 ? SB_LINEUP : SB_LINEDOWN;
    int i;
    for (i = 0; i < (n < 0 ? -n : n); i++)
        SendMessage(target, msg, code, MAKELPARAM(0, bar));
    SendMessage(target, msg, SB_ENDSCROLL, MAKELPARAM(0, bar));
}

static void scroll(int notches, BOOL vertical)
{
    POINT pt;
    HWND h, target, bar;
    int n;
    GetCursorPos(&pt);
    h = WindowFromPoint(pt);
    if (!h) return;
    target = find_target(h, vertical, &bar);
    if (!target) return;
    n = wheel_lines(notches, lines_per_notch);
    if (invert) n = -n;
    scroll_lines(target, bar, vertical, n);
}

static void send_native_wheel(long delta)
{
    ((CALL32_5)call32)(MOUSEEVENTF_WHEEL, 0, 0, (DWORD)delta, 0, mouse_event32, 0, 5);
}

static void scroll_wheel_step(int step)
{
    scroll(step, TRUE);
}

/* One notification's detents, on one route chosen when it arrives: when the
   focus belongs to a program built for Windows 4.0 or later, wheel events
   (one for up to PLAT_WHEEL_MAX_NOTCHES detents), otherwise scroll lines
   for each detent at the window under the cursor. */
static void wheel(int notches)
{
    int ready = mouse_event32 && gui_thread_info32 &&
                window_thread_process_id32 && process_version32;

    wheel_route(notches, ready && focus_supports_native_wheel(), invert,
                send_native_wheel, scroll_wheel_step);
}

/* h or one of its parents has a class of the NoAutoScroll list */
static BOOL excluded(HWND h)
{
    char cls[64];
    for (; h; h = GetParent(h)) {
        const char *p = noauto;
        int n = GetClassName(h, cls, sizeof(cls));
        while (*p) {
            const char *e = p;
            int len;
            while (*e && *e != ',') e++;
            while (*p == ' ') p++;
            len = (int)(e - p);
            while (len > 0 && p[len - 1] == ' ') len--;
            if (len == n && len > 0) {
                char one[64];
                memcpy(one, p, len);
                one[len] = 0;
                if (!lstrcmpi(one, cls)) return TRUE;
            }
            p = *e ? e + 1 : e;
        }
    }
    return FALSE;
}

static void as_set_cursor(int dx, int dy)
{
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, i = 0;
    if (ax > AS_DEAD || ay > AS_DEAD) {
        if (ay >= ax) i = dy < 0 ? 1 : 2;
        else i = dx < 0 ? 3 : 4;
    }
    as_ci = i;
    if (as_cur[i]) SetCursor(as_cur[i]);
}

/* The cursor stays where autoscroll started (PLATMOU.DRV holds the motion back). A small
   topmost window of PLATWHL under it makes Windows ask PLATWHL for the cursor shape: on
   Windows 95/98/ME the cursor over a window of another program (32-bit ones above all) is
   that program's, whatever PLATWHL sets. */
LRESULT CALLBACK _export MarkWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SETCURSOR:
        if (as_cur[as_ci]) SetCursor(as_cur[as_ci]);
        return TRUE;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void mark_show(BOOL on)
{
    POINT pt;
    if (!on) {
        if (as_mark) ShowWindow(as_mark, SW_HIDE);
        return;
    }
    GetCursorPos(&pt);
    if (!as_mark)
        as_mark = CreateWindowEx(win30 ? WS_EX_TRANSPARENT : WS_EX_TOPMOST | WS_EX_TRANSPARENT, "WinWheelMark", "",
                                 WS_POPUP, pt.x - 16, pt.y - 16, 32, 32, NULL, NULL, hInst, NULL);
    if (!as_mark) return;
    /* Windows 3.0 has no topmost windows (HWND_TOPMOST there ends in an Unrecoverable
       Application Error); on top of the others is enough for the cursor shape */
    SetWindowPos(as_mark, win30 ? HWND_TOP : HWND_TOPMOST, pt.x - 16, pt.y - 16, 32, 32,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    /* a mouse move: the window under the cursor (the mark) sets the cursor now */
    SetCursorPos(pt.x, pt.y);
}

static void as_start(HWND hwnd, int state)
{
    int i;
    auto_scroll(1);
    as_state = state;
    as_last = GetTickCount();
    as_acc_v = as_acc_h = 0;
    for (i = 8; i < 256; i++) as_keys[i] = (BYTE)((GetAsyncKeyState(i) & 0x8000) != 0);
    as_set_cursor(0, 0);
    mark_show(TRUE);
    SetTimer(hwnd, AS_TIMER, AS_TICK, NULL);
}

static void as_stop(HWND hwnd)
{
    POINT pt;
    int was = as_state;
    as_state = AS_IDLE;
    KillTimer(hwnd, AS_TIMER);
    if (was == AS_CLICK || was == AS_HOLD) {
        mark_show(FALSE);
        auto_scroll(0);
        /* the window under the cursor sets its own cursor again */
        GetCursorPos(&pt);
        SetCursorPos(pt.x, pt.y);
    }
}

/* lines to scroll for an offset of the mouse from the origin over ms milliseconds */
static int as_lines(long *acc, int off, DWORD ms)
{
    int a = off < 0 ? -off : off, n;
    if (a <= AS_DEAD) {
        *acc = 0;
        return 0;
    }
    /* 0.4 lines per second for every count beyond the dead zone */
    *acc += (long)(a - AS_DEAD) * (long)ms * 2L * as_speed / 500L;
    n = (int)(*acc / 1000L);
    *acc -= (long)n * 1000L;
    if (n > 25) n = 25;
    return off < 0 ? n : -n;
}

static void as_tick(HWND hwnd)
{
    DWORD now = GetTickCount(), ms = now - as_last, r;
    int dx, dy, i, n;
    as_last = now;
    if (ms > 200) ms = 200;
    if ((!as_vt || !IsWindow(as_vt)) && (!as_ht || !IsWindow(as_ht))) {
        as_stop(hwnd);
        return;
    }
    /* any key ends it */
    for (i = 8; i < 256; i++) {
        BYTE down = (BYTE)((GetAsyncKeyState(i) & 0x8000) != 0);
        if (down && !as_keys[i]) {
            as_stop(hwnd);
            return;
        }
        as_keys[i] = down;
    }
    r = auto_scroll(2);
    dx = (int)LOWORD(r);
    dy = (int)HIWORD(r);
    if (as_vt && IsWindow(as_vt) && (n = as_lines(&as_acc_v, dy, ms)) != 0) scroll_lines(as_vt, as_vbar, TRUE, n);
    if (as_ht && IsWindow(as_ht) && (n = as_lines(&as_acc_h, dx, ms)) != 0) scroll_lines(as_ht, as_hbar, FALSE, n);
    as_set_cursor(dx, dy);
}

/* middle button pressed: autoscroll candidate when the window under the cursor scrolls and
   does not handle the middle button itself */
static BOOL as_target(void)
{
    POINT pt;
    HWND h;
    GetCursorPos(&pt);
    h = WindowFromPoint(pt);
    if (!h || excluded(h)) return FALSE;
    as_vt = find_target(h, TRUE, &as_vbar);
    as_ht = find_target(h, FALSE, &as_hbar);
    return as_vt || as_ht;
}

static void middle(HWND hwnd, BOOL down)
{
    if (down) {
        if (as_state == AS_CLICK || as_state == AS_HOLD) {
            as_stop(hwnd);
            return;
        }
        if (auto_scroll && as_target()) {
            as_state = AS_PENDING;
            GetCursorPos(&as_press);
            SetTimer(hwnd, AS_TIMER, AS_TICK, NULL);
        } else {
            as_state = AS_PASS;
            if (middle_button) middle_button(1);
        }
        return;
    }
    switch (as_state) {
    case AS_PASS:
        as_state = AS_IDLE;
        if (middle_button) middle_button(0);
        break;
    case AS_PENDING:
        KillTimer(hwnd, AS_TIMER);
        as_start(hwnd, AS_CLICK);
        break;
    case AS_HOLD:
        as_stop(hwnd);
        break;
    }
}

LRESULT CALLBACK _export WheelWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PLATWHL:
        wheel((int)wp);
        return 0;
    case WM_PLATTILT:
        scroll(-(int)wp, FALSE);
        return 0;
    case WM_PLATMBUTTON:
        middle(hwnd, wp != 0);
        return 0;
    case WM_PLATASEND:
        if (as_state == AS_CLICK || as_state == AS_HOLD) as_stop(hwnd);
        return 0;
    case WM_TIMER:
        if (wp != AS_TIMER) break;
        if (as_state == AS_PENDING) {
            POINT pt;
            GetCursorPos(&pt);
            /* dragged with the button held: scroll until it is released */
            if (pt.x - as_press.x > AS_MOVE || as_press.x - pt.x > AS_MOVE ||
                pt.y - as_press.y > AS_MOVE || as_press.y - pt.y > AS_MOVE)
                as_start(hwnd, AS_HOLD);
        } else if (as_state == AS_CLICK || as_state == AS_HOLD) {
            as_tick(hwnd);
        } else {
            KillTimer(hwnd, AS_TIMER);
        }
        return 0;
    case WM_DESTROY:
        if (as_state == AS_CLICK || as_state == AS_HOLD) as_stop(hwnd);
        if (as_mark) DestroyWindow(as_mark);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

DWORD WINAPI GlobalDosAlloc(DWORD cb);
UINT WINAPI GlobalDosFree(UINT sel);

/* the INT 2Fh multiplex id of PLATDRV.SYS, found by scanning PLAT_MX_FIRST..PLAT_MX_LAST
   (AL 00h, BX 0, CX 0) for the answer AL FFh, BX 'PL', CX 'AT' (platid.h) through the DPMI
   simulated real-mode INT 2Fh; 0 = none. PLATWHL runs in protected mode. */
static WORD find_mplex(void)
{
    static struct {
        DWORD edi, esi, ebp, rsv, ebx, edx, ecx, eax;
        WORD flags, es, ds, fs, gs, ip, cs, sp, ss;
    } rmc;
    WORD id;
    for (id = PLAT_MX_FIRST; id <= PLAT_MX_LAST; id++) {
        _fmemset(&rmc, 0, sizeof(rmc));
        rmc.eax = (DWORD)id << 8;           /* AH = candidate, AL = 0 */
        _asm {
            push es
            push di
            push ds
            pop es
            lea di, rmc
            mov ax, 0300h
            mov bx, 002Fh
            xor cx, cx
            int 31h
            pop di
            pop es
        }
        if ((rmc.eax & 0xFF) == 0xFF && (WORD)rmc.ebx == PLAT_MX_BX && (WORD)rmc.ecx == PLAT_MX_CX)
            return id;
    }
    return 0;
}

/* the pointer speed of WIN.INI [WinWheel] MouseSpeed, to PLATDRV (WINF_SETOPT 5): the VxD's
   protected-mode entry, else a simulated real-mode INT 2Fh (DPMI) */
static void set_speed(int pct)
{
    static struct {
        DWORD edi, esi, ebp, rsv, ebx, edx, ecx, eax;
        WORD flags, es, ds, fs, gs, ip, cs, sp, ss;
    } rmc;
    struct winapireq FAR *r;
    DWORD mem, ent = 0;
    WORD rseg, es_ = 0, di_ = 0, vid = HOST_VXD_ID;
    if (pct < 25 || pct > 400 || !(GetWinFlags() & WF_PMODE)) return;
    mem = GlobalDosAlloc(sizeof(struct winapireq));
    if (!mem) return;
    rseg = HIWORD(mem);
    r = (struct winapireq FAR *)MAKELP(LOWORD(mem), 0);
    _fmemset(r, 0, sizeof(*r));
    r->fn = WINF_SETOPT;
    r->status = 0xFFFF;
    r->arg0 = 5;
    r->arg1 = (DWORD)pct;
    if (GetWinFlags() & WF_ENHANCED) {
        _asm {
            push es
            push di
            xor di, di
            mov es, di
            mov ax, 1684h
            mov bx, vid
            int 2Fh
            mov es_, es
            mov di_, di
            pop di
            pop es
        }
        ent = ((DWORD)es_ << 16) | di_;
    }
    if (ent) {
        _asm {
            mov ax, 3
            mov cx, rseg
            xor dx, dx
            call dword ptr ent
        }
    } else {
        WORD mp = find_mplex();
        if (!mp) {
            GlobalDosFree(LOWORD(mem));
            return;
        }
        _fmemset(&rmc, 0, sizeof(rmc));
        rmc.eax = ((DWORD)mp << 8) | 1;
        rmc.es = rseg;
        _asm {
            push es
            push di
            push ds
            pop es
            lea di, rmc
            mov ax, 0300h
            mov bx, 002Fh
            xor cx, cx
            int 31h
            pop di
            pop es
        }
    }
    GlobalDosFree(LOWORD(mem));
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hprev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    HWND hwnd;
    MSG m;
    HMODULE hm;
    SETWHEELPROC setw;
    WORD opts = 0, version = LOWORD(GetVersion());
    int i;

    (void)show;
    win30 = LOBYTE(version) < 3 || (LOBYTE(version) == 3 && HIBYTE(version) < 10);
    if (hprev) {
        /* second start: /U unloads the running copy */
        if (cmd && (cmd[0] == '/' || cmd[0] == '-') && (cmd[1] == 'u' || cmd[1] == 'U')) {
            HWND old = FindWindow("WinWheelClass", NULL);
            if (old) PostMessage(old, WM_CLOSE, 0, 0);
        }
        return 0;
    }
    hInst = hi;
    lines_per_notch = GetProfileInt("WinWheel", "Lines", 3);
    invert = GetProfileInt("WinWheel", "Invert", 0);
    if (lines_per_notch < 1) lines_per_notch = 1;
    if (lines_per_notch > 20) lines_per_notch = 20;
    if (GetProfileInt("WinWheel", "XButtons", 1)) opts |= WO_XBUTTONS;
    if (GetProfileInt("WinWheel", "AutoScroll", 1)) opts |= WO_MIDDLE;
    as_speed = GetProfileInt("WinWheel", "AutoScrollSpeed", 100);
    if (as_speed < 10) as_speed = 10;
    if (as_speed > 1000) as_speed = 1000;
    GetProfileString("WinWheel", "NoAutoScroll", def_noauto, noauto, sizeof(noauto));
    set_speed(GetProfileInt("WinWheel", "MouseSpeed", 0));
    hm = GetModuleHandle("MOUSE");
    setw = hm ? (SETWHEELPROC)GetProcAddress(hm, "SetWheelWindow") : NULL;
    if (!setw) {
        MessageBox(NULL, MOUSE_DRIVER_FILE " is not the active mouse driver.\n"
                         "Set mouse.drv=" MOUSE_DRIVER_INI " in SYSTEM.INI [boot].",
                   WHEEL_HELPER_NAME, MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    set_opts = (SETOPTPROC)GetProcAddress(hm, "SetWheelOptions");
    middle_button = (MIDDLEPROC)GetProcAddress(hm, "MiddleButton");
    if (opts & WO_MIDDLE) auto_scroll = (AUTOSCROLLPROC)GetProcAddress(hm, "AutoScroll");
    if (!auto_scroll) opts &= ~WO_MIDDLE;
    for (i = 0; i < 5; i++) as_cur[i] = LoadCursor(hi, MAKEINTRESOURCE(i + 1));
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WheelWndProc;
    wc.hInstance = hi;
    wc.lpszClassName = "WinWheelClass";
    if (!RegisterClass(&wc)) return 0;
    wc.lpfnWndProc = MarkWndProc;
    wc.hCursor = as_cur[0];
    wc.lpszClassName = "WinWheelMark";
    RegisterClass(&wc);
    hwnd = CreateWindow("WinWheelClass", WHEEL_WINDOW_TITLE, WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, hi, NULL);
    if (!hwnd) return 0;
    wheel_open(version);
    setw(hwnd);
    if (set_opts) set_opts(opts);
    while (GetMessage(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    setw(NULL);
    wheel_close();
    return 0;
}
