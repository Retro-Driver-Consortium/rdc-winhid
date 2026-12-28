/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <winioctl.h>
typedef LONG NTSTATUS;
#include <ntstatus.h>
#include <string.h>

#include "rdchdiag.h"
#include "monio.h"
#include "monlogic.h"
#include "tmondispatch.h"

typedef struct {
    DWORD File;
    DWORD Code, Got;
    LONG Status;
    void *Out;
    BOOL Outstanding, Signalled;
} TEST_EVENT;

static TEST_EVENT Events[6];
static DWORD FileAccess[2];
static DWORD LastError;
static unsigned Closed, Drained, Cancelled;
static char StopEvent;
static BOOL StopOnControl, AllowWrite;
static DWORD GrabError;
static BOOL PendGrabError;
static unsigned GrabRequests, CaptureRequests;
static BOOL StalledWorker;
static DWORD WorkerNow, MessageTime;
static BOOL QueueButtons;
static MSG ButtonQueue[2];
static unsigned QueuedButtons;
static unsigned WorkerTurns, MouseWaits, GrabWrites, Notices, WheelPosts, ReapplyOrder;
static unsigned ButtonPosts;
static BOOL WindowResumed;
static BOOL DeliveryTrial, HoldTrial;
static unsigned LostReleaseTrial;
static SHORT LeftButton, MiddleButton;
static LONG PointerY;
static unsigned ClassEdges, ShortcutKeys, AutoStarts;
static BYTE ShortcutVk;
static ULONG RequestedCapture;

static DWORD WorkerWait(DWORD ms);
static void LostRelease(WPARAM buttons, LPARAM mode);

static DWORD WinError(LONG status)
{
    switch (status) {
    case STATUS_PENDING: return ERROR_IO_INCOMPLETE;
    case STATUS_CANCELLED: return ERROR_OPERATION_ABORTED;
    case STATUS_ACCESS_DENIED: return ERROR_ACCESS_DENIED;
    default: return ERROR_GEN_FAILURE;
    }
}

static BOOL Deliver(TEST_EVENT *e)
{
    e->Status = MonTestResult((unsigned)(e - Events), e->Out, &e->Got);
    if (e->Status == STATUS_PENDING) return FALSE;
    e->Outstanding = FALSE;
    e->Signalled = TRUE;
    return TRUE;
}

static BOOL WINAPI TestDeviceIoControl(HANDLE file, DWORD code, void *in, DWORD inBytes,
                                      void *out, DWORD outBytes, DWORD *got, OVERLAPPED *io)
{
    TEST_EVENT *e = (TEST_EVENT *)io->hEvent;
    LONG status;

    if (e->Outstanding) {
        MonTestCheck(0, "lifetime reissued an outstanding OVERLAPPED");
        LastError = ERROR_BUSY;
        return FALSE;
    }
    e->File = (DWORD)file - 1;
    e->Code = code;
    e->Out = out;
    if (code == RDCHCTL_MOUSE_GRAB && GrabError) {
        GrabRequests++;
        if (PendGrabError) {
            e->Outstanding = TRUE;
            LastError = ERROR_IO_PENDING;
        } else {
            LastError = GrabError;
        }
        return FALSE;
    }
    if (code == RDCHCTL_MOUSE_CAPTURE) {
        if (GrabError) CaptureRequests++;
        if (!(FileAccess[e->File] & FILE_WRITE_ACCESS))
            MonTestCheck(!(*(ULONG *)in & RDCHMON_CAP_GRAB), "808h strips grab before dispatch");
    }
    if (code == RDCHCTL_MOUSE_GRAB || code == RDCHCTL_MOUSE_CAPTURE)
        RequestedCapture = *(ULONG *)in;
    if (StalledWorker && code == RDCHCTL_MOUSE_WAIT) MouseWaits++;
    if (StalledWorker && code == RDCHCTL_MOUSE_GRAB) {
        GrabWrites++;
        if (WindowResumed && Notices == 1 && RequestedCapture == (RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB))
            ReapplyOrder++;
    }
    status = MonTestIoctl(e->File, (unsigned)(e - Events), FileAccess[e->File],
                          code, in, inBytes, outBytes);
    if (status == STATUS_PENDING || (status == STATUS_SUCCESS && StopOnControl)) {
        e->Outstanding = TRUE;
        LastError = ERROR_IO_PENDING;
        return FALSE;
    }
    Deliver(e);
    *got = e->Got;
    LastError = WinError(e->Status);
    return e->Status == STATUS_SUCCESS;
}

static BOOL WINAPI TestGetOverlappedResult(HANDLE file, OVERLAPPED *io, DWORD *got, BOOL wait)
{
    TEST_EVENT *e = (TEST_EVENT *)io->hEvent;

    MonTestCheck(e->File == (DWORD)file - 1 && !wait, "result queried on its open file");
    if (e->Code == RDCHCTL_MOUSE_GRAB && GrabError) {
        e->Outstanding = FALSE;
        LastError = GrabError;
        *got = 0;
        return FALSE;
    }
    if (e->Outstanding) Deliver(e);
    *got = e->Got;
    LastError = WinError(e->Status);
    return e->Status == STATUS_SUCCESS;
}

static DWORD WINAPI TestGetLastError(void) { return LastError; }

static BOOL WINAPI TestResetEvent(HANDLE event)
{
    /* Even a successful reset need not preserve LastError. */
    LastError = ERROR_SUCCESS;
    ((TEST_EVENT *)event)->Signalled = FALSE;
    return TRUE;
}

static BOOL WINAPI TestSetEvent(HANDLE event)
{
    ((TEST_EVENT *)event)->Signalled = TRUE;
    return TRUE;
}

static DWORD WINAPI TestWaitForSingleObject(HANDLE event, DWORD timeout)
{
    TEST_EVENT *e = (TEST_EVENT *)event;

    if (event == &StopEvent) {
        if (StalledWorker || DeliveryTrial) return timeout ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
        MonTestCheck(timeout == 5000, "reopen retains the retry interval");
        return WAIT_TIMEOUT;
    }
    if (!timeout && (StalledWorker || DeliveryTrial))
        return e->Signalled || (e->Outstanding && Deliver(e)) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    if (!e->Outstanding || FileAccess[e->File] || timeout != INFINITE) {
        MonTestCheck(0, "lifetime drain must wait on an outstanding request after close");
        return WAIT_FAILED;
    }
    if (!Deliver(e)) {
        MonTestCheck(0, "lifetime cleanup must complete the request before notification");
        return WAIT_FAILED;
    }
    Drained++;
    return WAIT_OBJECT_0;
}

static DWORD WINAPI TestWaitForMultipleObjects(DWORD n, const HANDLE *events, BOOL all, DWORD ms)
{
    if ((StalledWorker || DeliveryTrial) && n == 4) return WorkerWait(ms);
    if (GrabError && PendGrabError && !StopOnControl) {
        MonTestCheck(n == 2 && events[0] == &StopEvent && !all && ms == INFINITE,
                     "809h fallback waits for control completion");
        return WAIT_OBJECT_0 + 1;
    }
    MonTestCheck(StopOnControl && n == 2 && events[0] == &StopEvent && !all && ms == INFINITE,
                 "lifetime pending control request can be interrupted by Stop");
    if (GrabError) LastError = ERROR_INVALID_FUNCTION;
    return WAIT_OBJECT_0;
}

static HANDLE WINAPI TestCreateFileA(const char *name, DWORD access, DWORD share,
                                     LPSECURITY_ATTRIBUTES sa, DWORD how, DWORD flags, HANDLE template)
{
    unsigned i;

    MonTestCheck(!strcmp(name, "RDCPS2") && (access == GENERIC_READ || access == (GENERIC_READ | FILE_WRITE_DATA)) &&
                 share == (FILE_SHARE_READ | FILE_SHARE_WRITE) && sa == NULL &&
                 how == OPEN_EXISTING && flags == FILE_FLAG_OVERLAPPED && template == NULL,
                 "open PS/2 channel for overlapped reads");
    if ((access & FILE_WRITE_DATA) && !AllowWrite) {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    for (i = 0; i < sizeof(Events) / sizeof(Events[0]); i++)
        MonTestCheck(!Events[i].Outstanding || FileAccess[Events[i].File],
                     "lifetime reopened before old I/O completed");
    for (i = 0; i < sizeof(FileAccess) / sizeof(FileAccess[0]); i++) {
        if (!FileAccess[i]) {
            if (MonTestOpen(i, (access & FILE_WRITE_DATA) != 0) != STATUS_SUCCESS) break;
            FileAccess[i] = FILE_READ_ACCESS | ((access & FILE_WRITE_DATA) ? FILE_WRITE_ACCESS : 0);
            return (HANDLE)(i + 1);
        }
    }
    return INVALID_HANDLE_VALUE;
}

static BOOL WINAPI TestCloseHandle(HANDLE file)
{
    DWORD i, index = (DWORD)file - 1;
    unsigned pending = 0;

    for (i = 0; i < sizeof(Events) / sizeof(Events[0]); i++) {
        TEST_EVENT *e = &Events[i];
        if (e->Outstanding && e->File == index &&
            (e->Code == RDCHCTL_WHEEL_WAIT || e->Code == RDCHCTL_MOUSE_WAIT))
            pending |= 1U << i;
    }
    MonTestCheck(MonTestClose(index, 1) == STATUS_SUCCESS, "dispatch accepts cleanup");
    for (i = 0; i < sizeof(Events) / sizeof(Events[0]); i++) {
        DWORD got;
        if (pending & (1U << i)) {
            BOOL cancelled = MonTestResult(i, NULL, &got) == STATUS_CANCELLED && got == 0;
            MonTestCheck(cancelled, "cleanup cancels the wait before IRP_MJ_CLOSE");
            Cancelled += cancelled;
        }
    }
    MonTestCheck(MonTestClose(index, 0) == STATUS_SUCCESS, "dispatch accepts close");
    FileAccess[index] = 0;
    Closed++;
    return TRUE;
}

/* Compile the production caller with only the Win32 boundary replaced. */
#define DeviceIoControl TestDeviceIoControl
#define GetOverlappedResult TestGetOverlappedResult
#define GetLastError TestGetLastError
#define SetLastError(error) (LastError = (error))
#define ResetEvent TestResetEvent
#define SetEvent TestSetEvent
#define WaitForSingleObject TestWaitForSingleObject
#define WaitForMultipleObjects TestWaitForMultipleObjects
#define CreateFileA TestCreateFileA
#define CloseHandle TestCloseHandle
#include "monio.c"

static BOOL WINAPI WorkerPost(HWND wnd, UINT msg, WPARAM wp, LPARAM lp);
static DWORD WINAPI WorkerTick(void) { return WorkerNow; }
static LONG WINAPI WorkerMessageTime(void) { return (LONG)MessageTime; }

static LRESULT WINAPI TestNext(HHOOK hook, int code, WPARAM wp, LPARAM lp)
{ (void)hook; (void)code; (void)wp; (void)lp; return 0; }
static SHORT WINAPI TestAsync(int key)
{
    SHORT *state = key == VK_LBUTTON ? &LeftButton :
                   key == VK_MBUTTON ? &MiddleButton : NULL;
    SHORT sample = state ? *state : 0;

    if (state) *state &= (SHORT)0x8000;
    return sample;
}
static void WINAPI TestKey(BYTE vk, BYTE scan, DWORD flags, DWORD tag)
{
    (void)scan; (void)tag;
    ShortcutKeys++;
    if (!(flags & KEYEVENTF_KEYUP) && vk != VK_MENU) ShortcutVk = vk;
}
static void WINAPI TestReplay(DWORD flags, DWORD x, DWORD y, DWORD data, DWORD tag)
{
    (void)flags; (void)x; (void)y; (void)data; (void)tag;
    MonTestCheck(0, "button paths do not replay the captured press");
}
static BOOL WINAPI TestPos(LPPOINT p)
{ p->x = 0; p->y = PointerY; return TRUE; }
static HWND WINAPI TestWindow(POINT p)
{ (void)p; return (HWND)1; }
static LONG WINAPI TestStyle(HWND wnd, int index)
{ (void)wnd; return index == GWL_STYLE ? WS_VSCROLL : 0; }
static BOOL WINAPI TestIsWindow(HWND wnd)
{ return wnd != NULL; }
static UINT WINAPI TestTimer(HWND wnd, UINT id, UINT ms, TIMERPROC proc)
{ (void)wnd; (void)ms; (void)proc; if (id == 1) AutoStarts++; return id; }
static BOOL WINAPI TestKill(HWND wnd, UINT id)
{ (void)wnd; (void)id; return TRUE; }
static BOOL WINAPI TestShow(HWND wnd, int mode)
{ (void)wnd; (void)mode; return TRUE; }
static BOOL WINAPI TestInvalidate(HWND wnd, const RECT *rect, BOOL erase)
{ (void)wnd; (void)rect; (void)erase; return TRUE; }
static BOOL WINAPI TestPlace(HWND wnd, HWND after, int x, int y, int cx, int cy, UINT flags)
{ (void)wnd; (void)after; (void)x; (void)y; (void)cx; (void)cy; (void)flags; return TRUE; }
static BOOL WINAPI TestUpdate(HWND wnd)
{ (void)wnd; return TRUE; }

#define CallNextHookEx TestNext
#define GetAsyncKeyState TestAsync
#define keybd_event TestKey
#define mouse_event TestReplay
#define GetCursorPos TestPos
#define WindowFromPoint TestWindow
#define GetWindowLongA TestStyle
#define IsWindow TestIsWindow
#define SetTimer TestTimer
#define KillTimer TestKill
#define ShowWindow TestShow
#define InvalidateRect TestInvalidate
#define SetWindowPos TestPlace
#define UpdateWindow TestUpdate
#define PostMessageA WorkerPost
#define GetTickCount WorkerTick
#define GetMessageTime WorkerMessageTime
#undef WIN32_LEAN_AND_MEAN
#include "rdchmon.c"
#undef GetTickCount
#undef PostMessageA

static BOOL WINAPI WorkerPost(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)wnd;
    if (msg == WM_MON_DEVICE_LOST)
        MonTestCheck(0, "stalled worker unexpectedly lost its device");
    if (msg == WM_MON_CAPTURE_LOST && StalledWorker) {
        Notices++;
        MonTestCheck(wp == 1 && WindowResumed && GrabWrites == 2,
                     "stalled worker posts the notice before reapplying capture");
    }
    if (msg == WM_MON_BUTTON) {
        ButtonPosts++;
        if (QueueButtons) {
            MSG *message;

            if (QueuedButtons >= sizeof(ButtonQueue) / sizeof(ButtonQueue[0])) return FALSE;
            message = &ButtonQueue[QueuedButtons++];
            message->hwnd = wnd;
            message->message = msg;
            message->wParam = wp;
            message->lParam = lp;
            message->time = WorkerNow;
        } else {
            MessageTime = WorkerNow;
            if (LostReleaseTrial) LostRelease(wp, lp);
            else if (DeliveryTrial) MonProc(NULL, msg, wp, lp);
        }
    }
    if (msg == WM_MON_ZOOM && wp == 1 && lp == 1) WheelPosts++;
    return TRUE;
}

static void AdvanceWorker(DWORD ms)
{
    WorkerNow += ms;
    MonTestAdvance(ms);
}

typedef struct {
    MON_ZOOM *Zoom;
    int Left;
    char Actions[10];
    unsigned Count;
    long Detents;
} ZOOM_TRACE;

static int Inject(void *context, int action, long detents)
{
    ZOOM_TRACE *trace = context;

    if (action == MON_CTRL_SAMPLE) return trace->Left;
    if (action == MON_HOOK_INSTALL || action == MON_HOOK_REMOVE) return 1;
    if (trace->Count >= sizeof(trace->Actions) - 1) return 0;
    trace->Actions[trace->Count++] = action == MON_CTRL_DOWN ? 'M' :
                                    action == MON_CTRL_UP ? 'B' : 'W';
    if (action == MON_ZOOM_WHEEL) {
        trace->Detents += detents;
    } else {
        int up = action == MON_CTRL_UP;
        if (!MonZoomSwallow(trace->Zoom, 1, up)) trace->Left = !up;
        MonZoomKey(trace->Zoom, 1, up);
    }
    return 1;
}

static LONG ZoomReply(MON_DEVICE_IO *d, DWORD size)
{
    DWORD got = 0;

    MonTestCheck(MonIoResult(d, &d->WheelIo, &got) && got == 12 &&
                 d->Wheel.Vertical == 0 && d->Wheel.Horizontal == 0,
                 "zoom reply has three LONGs and leaves both scroll axes zero");
    return MonWheelZoom(&d->Wheel, size, got);
}

static void TestGrabAccess(MON_DEVICE_IO *owner)
{
    ULONG flags = RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB, capture = 0;
    DWORD file, got;

    AllowWrite = TRUE;
    MonTestCheck(MonOpenDevice(owner, "RDCPS2") && owner->CanGrab, "open writable owner");
    if (owner->Dev == INVALID_HANDLE_VALUE) return;
    file = (DWORD)owner->Dev - 1;
    MonTestCheck(MonTestIoctl(file, 2, FileAccess[file], RDCHCTL_MOUSE_GRAB,
                              NULL, 0, sizeof(capture)) == STATUS_BUFFER_TOO_SMALL,
                 "809h rejects a short flags buffer");
    MonTestCheck(MonSetCapture(owner, &StopEvent, flags, &capture) && capture == flags &&
                 Events[2].Code == RDCHCTL_MOUSE_GRAB, "809h helper grabs on the writable handle");

    /* A reduced-access duplicate still points to the writable open's file object. */
    MonTestCheck(MonTestIoctl(file, 2, FILE_READ_ACCESS, RDCHCTL_MOUSE_GRAB,
                              &flags, sizeof(flags), sizeof(capture)) == STATUS_ACCESS_DENIED,
                 "809h rejects a reduced-access duplicate");
    MonTestCheck(MonTestIoctl(file, 2, FILE_READ_ACCESS, RDCHCTL_MOUSE_CAPTURE,
                              &flags, sizeof(flags), sizeof(capture)) == STATUS_SUCCESS &&
                 MonTestResult(2, &capture, &got) == STATUS_SUCCESS &&
                 got == sizeof(capture) && capture == RDCHMON_CAP_MIDDLE,
                 "808h allows only observation on the reduced-access duplicate");
    MonCloseDevice(owner);
}

#define TEST_MIDDLE_DOWN 0x0010
#define TEST_MIDDLE_UP   0x0020

/* The old helper just compared flags and waited again. */
static BOOL OldMouseReapply(const RDCHMON_MOUSE *mouse, ULONG capture)
{
    return !mouse->Flags || ((capture & ~RDCHMON_CAP_GRAB) & ~mouse->Flags);
}

static void TestOlderPeer(MON_DEVICE_IO *owner)
{
    ULONG flags = RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB, capture;
    unsigned trial;

    AllowWrite = TRUE;
    for (trial = 0; trial < 5; trial++) {
        BOOL older = trial < 2;
        BOOL stopped = trial == 4;
        BOOL ok;

        if (!MonOpenDevice(owner, "RDCPS2")) {
            MonTestCheck(0, "809h fallback opens the writable peer");
            return;
        }
        GrabError = older || stopped ? ERROR_INVALID_FUNCTION : ERROR_ACCESS_DENIED;
        PendGrabError = (trial & 1) != 0 || stopped;
        StopOnControl = stopped;
        GrabRequests = CaptureRequests = 0;
        capture = flags;
        ok = MonSetCapture(owner, &StopEvent, flags, &capture);
        if (older) {
            MonTestCheck(ok && GrabRequests == 1 && CaptureRequests == 0 &&
                         !owner->CanGrab && capture == 0,
                         "809h fallback disables button capture without sending 808h");
            capture = flags;
            MonTestCheck(MonSetCapture(owner, &StopEvent, flags, &capture) &&
                         GrabRequests == 1 && CaptureRequests == 0 && capture == 0,
                         "809h fallback sends no further capture requests on the handle");
            MonTestCheck(MonIssueWheel(owner, 12) && owner->WheelIo.Pending,
                         "809h fallback keeps the wheel wait outstanding");
            MonTestPs2Zoom(1);
            MonTestCheck(ZoomReply(owner, 12) == 1,
                         "809h fallback delivers wheel events");
            MonTestButtons(TEST_MIDDLE_DOWN);
            MonTestButtons(TEST_MIDDLE_UP);
        } else {
            MonTestCheck(!ok && GrabRequests == 1 && !CaptureRequests &&
                         owner->CanGrab && owner->ControlIo.Pending == stopped,
                         "809h fallback refuses other errors and does not bypass Stop");
        }
        if (stopped) {
            owner->ControlIo.Pending = FALSE;
            Events[2].Outstanding = FALSE;
        }
        StopOnControl = FALSE;
        GrabError = 0;
        MonCloseDevice(owner);
    }
}

static void TestMouseReply(void)
{
    RDCHMON_MOUSE mouse = { 0 };
    BOOL lost, reapply;
    ULONG flags = RDCHMON_CAP_MIDDLE;

    MonTestCheck(!MonMouseReply(&mouse, sizeof(ULONG), flags, &reapply, &lost),
                 "capture loss rejects a short mouse header");
    MonTestCheck(MonMouseReply(&mouse, sizeof(mouse), RDCHMON_CAP_GRAB, &reapply, &lost) &&
                 lost && reapply, "capture loss with grab alone still reapplies dropped capture");
    mouse.Flags = flags;
    MonTestCheck(MonMouseReply(&mouse, sizeof(mouse), flags, &reapply, &lost) &&
                 lost && !reapply && !OldMouseReapply(&mouse, flags),
                 "capture loss still reported with capture already in force");
    mouse.Count = 1;
    mouse.Ev[0].Buttons = TEST_MIDDLE_DOWN;
    mouse.Ev[0].Grab = RDCHMON_EVENT_OBSERVED;
    MonTestCheck(MonMouseReply(&mouse, 2 * sizeof(ULONG) + sizeof(mouse.Ev[0]),
                               flags | RDCHMON_CAP_GRAB, &reapply, &lost) &&
                 !lost && !reapply, "capture loss accepts legacy replies and ignores grab alone");
    mouse.Flags = RDCHMON_CAP_XBUTTONS;
    mouse.Ev[0].Buttons = 1U << 6;
    MonTestCheck(MonMouseReply(&mouse, sizeof(mouse), flags, &reapply, &lost) &&
                 !lost && reapply, "capture loss reapplies missing base capture on an event");
}

static void TestCaptureLoss(MON_DEVICE_IO *owner)
{
    ULONG capture = 0, flags = RDCHMON_CAP_MIDDLE;
    DWORD got = 0;
    BOOL lost, reapply;
    unsigned trial, i;

    AllowWrite = FALSE;
    MonTestCheck(MonOpenDevice(owner, "RDCPS2"), "capture loss opens an observer");
    if (owner->Dev == INVALID_HANDLE_VALUE) return;
    for (trial = 0; trial < 3; trial++) {
        BOOL overflow = trial == 1;
        BOOL oldHelper = trial == 2;

        reapply = FALSE;
        MonTestCheck(MonSetCapture(owner, &StopEvent, flags, &capture) && capture == flags,
                     "capture loss starts with middle observation");
        if (!overflow) {
            MonTestButtons(TEST_MIDDLE_DOWN);
            MonTestAdvance(1000);
            MonTestCheck(MonTestButtons(TEST_MIDDLE_UP) == TEST_MIDDLE_UP,
                         "capture loss expiry passes releases through to the class");
        } else {
            for (i = 0; i <= RDCHMON_MAX_EVENTS; i++)
                MonTestButtons((unsigned short)(i & 1 ? TEST_MIDDLE_UP : TEST_MIDDLE_DOWN));
        }

        if (!MonIssueMouse(owner) || !MonIoResult(owner, &owner->MouseIo, &got)) {
            MonTestCheck(0, overflow ? "capture loss overflow returns a notice" :
                                       "capture loss expiry returns a notice");
            MonCloseDevice(owner);
            if (!MonOpenDevice(owner, "RDCPS2")) return;
            continue;
        }
        MonTestCheck(got == sizeof(owner->Mouse) && owner->Mouse.Count == 0 &&
                     owner->Mouse.Flags == 0, "capture loss returns a full empty 807h reply");
        if (oldHelper) {
            reapply = OldMouseReapply(&owner->Mouse, capture);
        } else {
            MonTestCheck(MonMouseReply(&owner->Mouse, got, capture, &reapply, &lost) && lost,
                         "capture loss helper recognizes the empty answer");
        }
        if (overflow)
            MonTestCheck(MonIssueMouse(owner) && owner->MouseIo.Pending &&
                         !MonIoResult(owner, &owner->MouseIo, &got) &&
                         LastError == ERROR_IO_INCOMPLETE,
                         "capture loss ignoring the notice and waiting again pends");
        MonTestCheck(reapply && MonSetCapture(owner, &StopEvent, flags, &capture) &&
                     capture == flags, oldHelper ?
                     "capture loss old helper reapplies from Flags alone" :
                     "capture loss helper decision reapplies middle observation");
        if (!overflow)
            MonTestCheck(MonIssueMouse(owner) && owner->MouseIo.Pending,
                         "capture loss waits for the press after reapply");
        MonTestCheck(MonTestButtons(TEST_MIDDLE_DOWN) == TEST_MIDDLE_DOWN &&
                     MonIoResult(owner, &owner->MouseIo, &got) &&
                     got == sizeof(owner->Mouse) && owner->Mouse.Count == 1 &&
                     owner->Mouse.Ev[0].Buttons == TEST_MIDDLE_DOWN,
                     "capture loss next press arrives after reapply");
    }
    MonCloseDevice(owner);
}

/* The driver sees the hardware edge first. The class sees the surviving
   edge only, after legacy Windows discards buttons it cannot represent. */
static void HardwareButton(unsigned button, BOOL down)
{
    static const UINT messages[][2] = {
        { WM_LBUTTONUP, WM_LBUTTONDOWN },
        { WM_RBUTTONUP, WM_RBUTTONDOWN },
        { WM_MBUTTONUP, WM_MBUTTONDOWN },
        { WM_XBUTTONUP_, WM_XBUTTONDOWN_ },
        { WM_XBUTTONUP_, WM_XBUTTONDOWN_ }
    };
    unsigned short flags = (unsigned short)((down ? 1U : 2U) << (2 * button));
    LLMOUSE event = { 0 };

    if (!MonTestButtons(flags) || (button >= 3 && WinVer < 5)) return;
    if (button >= 3) event.MouseData = (button - 2) << 16;
    if (!HookInstalled || !HookProc(HC_ACTION, messages[button][down], (LPARAM)&event)) {
        ClassEdges++;
        if (button == 0) LeftButton = down ? (SHORT)0x8001 : (SHORT)(LeftButton & 1);
        /* In the later trials Windows sees the press after the window gets the observation. */
        if (button == 2 && (!down || LostReleaseTrial <= 1))
            MiddleButton = down ? (SHORT)0x8001 : (SHORT)(MiddleButton & 1);
    }
}

static void LostRelease(WPARAM buttons, LPARAM mode)
{
    BOOL heldDrag = LostReleaseTrial == 2;
    BOOL drag = LostReleaseTrial != 3;

    MonTestCheck(!RequestedCapture && buttons == TEST_MIDDLE_DOWN &&
                 mode == (1 | MON_BUTTON_PASSED),
                 "lost release hands the completed observation to the window after zero capture");
    if (LostReleaseTrial == 1) MiddleButton &= (SHORT)0x8000;
    MonProc(NULL, WM_MON_BUTTON, buttons, mode);
    MonTestCheck(AsActive && As.Held && As.Source == 1,
                 "lost release starts from the completed driver press");
    if (LostReleaseTrial != 1) {
        MonProc(NULL, WM_TIMER, AS_TIMER, 0);
        MonTestCheck(AsActive && As.Held, "lost release waits for Windows to see the press");
        MiddleButton = (SHORT)(heldDrag ? 0x8000 : 0x8001);
    }
    if (heldDrag) {
        PointerY += AS_DEAD + 1;
        MonProc(NULL, WM_TIMER, AS_TIMER, 0);
        MonTestCheck(AsActive && As.Held && As.Dragged,
                     "lost release sees the held middle drag");
        PointerY -= AS_DEAD + 1;
    }
    if (LostReleaseTrial == 1) PointerY += AS_DEAD + 1;
    HardwareButton(2, FALSE);
    MonTestCheck(ClassEdges == 2 && !RequestedCapture && !Devices[0].Io.MouseIo.Pending,
                 "lost release reaches Windows without a driver reply");
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    MonTestCheck(MiddleButton == 0 && !As.Held && AsActive == !drag && !Devices[0].Capture,
                 "lost release tick ends the hold for a click and autoscroll for a drag");
    MonProc(NULL, WM_MON_BUTTON, 2U << 4, mode);
    MonTestCheck(!As.Held && AsActive == !drag,
                 "lost release tolerates a late release message");
}

static DWORD DeliveryWait(DWORD ms, unsigned turn)
{
    static const BYTE buttons[] = { 2, 2, 0, 0, 3, 3, 4, 4, 2, 2, 3, 3 };
    BOOL hook = HookInstalled != 0, write = AllowWrite;
    BOOL shortcut = WinVer < 5 || write;
    unsigned xClass = WinVer >= 5 && !write ? 2 : 0;

    AdvanceWorker(1);
    if (!RequestedCapture)
        MonTestCheck(ms == INFINITE, "button paths do not poll when capture is off");
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    MonTestCheck(((RequestedCapture & RDCHMON_CAP_XBUTTONS) != 0) == (WinVer < 5),
                 "button paths request X capture only before Windows 2000");
    if (turn == 2) {
        MonTestCheck(AutoStarts == 1 && AsActive && !As.Held &&
                     ClassEdges == (hook && write ? 0U : 2U),
                     "button paths middle starts one autoscroll with a paired release");
        ClassEdges = 0;
    }
    if (turn == 4) {
        MonProc(NULL, WM_TIMER, AS_TIMER, 0);
        MonTestCheck(!AsActive && ClassEdges == (write ? 0U : 2U),
                     "button paths left ends autoscroll once");
        ClassEdges = 0;
        AdvanceWorker(1);  /* Post the next press after the dismissal. */
    }
    if (turn == 6 || turn == 8) {
        MonTestCheck(ClassEdges == xClass && ShortcutKeys == (shortcut ? 4U : 0U) &&
                     (!shortcut || ShortcutVk == (turn == 6 ? VK_LEFT : VK_RIGHT)),
                     "button paths each X button produces the corresponding action once");
        ClassEdges = 0;
        ShortcutKeys = 0;
    }
    if (turn == 12) {
        MonTestCheck(!AsActive && AutoStarts == 2 && !ShortcutKeys &&
                     ClassEdges == (hook && write ? 0U : 2U) + xClass,
                     "button paths X during autoscroll does not also send a shortcut");
        return WAIT_OBJECT_0;
    }
    HardwareButton(buttons[turn], !(turn & 1));
    return Devices[0].Io.MouseIo.Pending && Deliver(&Events[1]) ? WAIT_OBJECT_0 + 3 : WAIT_OBJECT_0 + 1;
}

static DWORD HeldWait(unsigned turn)
{
    DEVICE *d = &Devices[0];
    ULONG heldCapture = RDCHMON_CAP_MIDDLE | (AllowWrite ? RDCHMON_CAP_GRAB : 0);

    switch (turn) {
    case 0:
        HardwareButton(2, TRUE);
        break;
    case 1:
        MonTestCheck(AsActive && As.Held && As.Source == 1,
                     "held drag begins from a driver middle press");
        if (AllowWrite) PointerY += AS_DEAD + 1;
        MonProc(NULL, WM_TIMER, AS_TIMER, 0);
        HookInstalled = TRUE;
        MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
        MonTestCheck(d->Capture == (RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB) && !HookPress,
                     "held drag keeps its driver policy when the hook returns");
        return WAIT_OBJECT_0 + 1;
    case 2:
        MonTestCheck(RequestedCapture == heldCapture && d->Confirmed == (LONG)heldCapture,
                     "held drag still has driver capture after the worker applies the policy");
        HardwareButton(2, FALSE);
        break;
    case 3:
        MonTestCheck(!d->Capture, "held drag hands over on release before the next timer tick");
        MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
        MonTestCheck(AsActive == !AllowWrite && !As.Held &&
                     ClassEdges == 2 && !RequestedCapture && HookPress,
                     "held drag release ends a drag or leaves an ordinary autoscroll running");
        if (!AllowWrite) return WAIT_OBJECT_0;
        HookInstalled = FALSE;
        MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
        return WAIT_OBJECT_0 + 1;
    case 4:
        HardwareButton(2, TRUE);
        break;
    case 5:
        HardwareButton(2, FALSE);
        break;
    case 6:
        /* The second X press in this answer arrives after the first ends autoscroll. */
        MonTestCheck(AsActive && MonTestButtons((1U << 6) | (1U << 8)) == 0,
                     "held drag fallback grabs X presses while autoscroll is active");
        break;
    case 7:
        MonTestCheck(MonTestButtons((2U << 6) | (2U << 8)) == 0 && !AsActive && !ShortcutKeys,
                     "held drag fallback X presses only end autoscroll and pair both releases");
        break;
    default:
        return WAIT_OBJECT_0;
    }
    return d->Io.MouseIo.Pending && Deliver(&Events[1]) ? WAIT_OBJECT_0 + 3 : WAIT_OBJECT_0 + 1;
}

static DWORD WorkerWait(DWORD ms)
{
    TEST_EVENT *mouse = &Events[1];
    unsigned turn = WorkerTurns++;

    if (LostReleaseTrial) {
        if (turn) return WAIT_OBJECT_0;
        HardwareButton(2, TRUE);
        MonTestCheck(Deliver(mouse) && Devices[0].Io.MouseIo.Pending && ClassEdges == 1,
                     "lost release leaves a completed press unread by the worker");
        HookInstalled = TRUE;
        MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
        MonTestCheck(!Devices[0].Capture && Devices[0].Confirmed == RDCHMON_CAP_MIDDLE,
                     "lost release publishes zero before the worker reads the press");
        return WAIT_OBJECT_0 + 1;
    }
    if (HoldTrial) return HeldWait(turn);
    if (DeliveryTrial) return DeliveryWait(ms, turn);
    if (turn <= 4) {
        MonTestCheck(ms == 250 && mouse->Outstanding && MouseWaits == 1 && GrabWrites == 1,
                     "stalled worker polls a parked mouse wait through the one-second boundary");
        AdvanceWorker(250);
        return WAIT_TIMEOUT;
    }
    if (turn == 5) {
        MonTestCheck(ms == INFINITE && mouse->Outstanding && MouseWaits == 1 &&
                     GrabWrites == 2 && RequestedCapture == 0 && !Devices[0].Confirmed,
                     "stalled worker withdraws capture without replacing the parked wait");
        MonTestCheck(MonTestButtons(TEST_MIDDLE_DOWN) == TEST_MIDDLE_DOWN &&
                     MonTestButtons(TEST_MIDDLE_UP) == TEST_MIDDLE_UP && !Deliver(mouse),
                     "stalled worker lets one complete click reach the class");
        MonTestPs2Zoom(1);
        return Deliver(&Events[0]) ? WAIT_OBJECT_0 + 2 : WAIT_OBJECT_0;
    }
    if (turn == 6) {
        MonTestCheck(ms == INFINITE && mouse->Outstanding && MouseWaits == 1 && GrabWrites == 2,
                     "stalled worker stays parked after wheel delivery");
        WindowResumed = TRUE;
        SettingsPoll = WorkerNow;
        MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
        MonTestCheck(Events[3].Signalled, "stalled worker is signalled when the window resumes");
        return Events[3].Signalled ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0;
    }
    if (turn == 7) {
        MonTestCheck(GrabWrites == 3 && Notices == 1 && ReapplyOrder == 1 &&
                     MouseWaits == 1 && mouse->Outstanding,
                     "stalled worker reapplies after the notice goes through");
        MonTestCheck(MonTestButtons(TEST_MIDDLE_DOWN) == 0,
                     "stalled worker grabs new presses after reapply");
        if (Deliver(mouse)) return WAIT_OBJECT_0 + 3;
    }
    return WAIT_OBJECT_0;
}

static BOOL OpenWorker(DEVICE *d)
{
    if (!MonOpenDevice(&d->Io, "RDCPS2")) return FALSE;
    d->Io.WheelIo.Block.hEvent = &Events[0];
    d->Io.MouseIo.Block.hEvent = &Events[1];
    d->Io.ControlIo.Block.hEvent = &Events[2];
    d->Changed = &Events[3];
    TestResetEvent(d->Changed);
    d->Thread = (HANDLE)1;
    Stop = &StopEvent;
    return TRUE;
}

static void TestStalledWorker(void)
{
    DEVICE *d = &Devices[0];

    AllowWrite = TRUE;
    if (!OpenWorker(d)) {
        MonTestCheck(0, "stalled worker opens a writable driver");
        return;
    }
    AsActive = As.Held = TRUE;
    As.Source = 1;
    MiddleMode = 1;
    HookMiddle = TRUE;
    d->Capture = RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB;
    ZoomAvailable = TRUE;
    HookWindowTick = WorkerNow = 0xfffffc00UL;
    StalledWorker = TRUE;
    DeviceThread(d);
    StalledWorker = FALSE;
    MonTestCheck(WheelPosts == 1 && Notices == 1 && ReapplyOrder == 1 && ButtonPosts == 1,
                 "stalled worker keeps wheel delivery and resumes button delivery");
    MonTestButtons(TEST_MIDDLE_UP);
    AsEnd();
}

static void PostObservation(DEVICE *d, unsigned short buttons)
{
    DWORD got;

    if (!MonIssueMouse(&d->Io) || !d->Io.MouseIo.Pending) {
        MonTestCheck(0, "observed X trial parks a real mouse wait");
        return;
    }
    MonTestCheck(MonTestButtons(buttons) == buttons && Deliver(&Events[1]),
                 "observed X trial completes the wait without a grab");
    if (!MonIoResult(&d->Io, &d->Io.MouseIo, &got)) {
        MonTestCheck(0, "observed X trial collects the reply");
        return;
    }
    MonTestCheck(d->Io.Mouse.Count == 1 && d->Io.Mouse.Ev[0].Buttons == buttons &&
                 d->Io.Mouse.Ev[0].Grab == RDCHMON_EVENT_OBSERVED && PostButtons(d, got),
                 "observed X trial posts one passed observation");
}

static void DispatchObservations(void)
{
    unsigned i;

    for (i = 0; i < QueuedButtons; i++) {
        MSG *message = &ButtonQueue[i];

        MessageTime = message->time;
        MonProc(message->hwnd, message->message, message->wParam, message->lParam);
        if (i + 1 < QueuedButtons) AdvanceWorker(1);
    }
    QueuedButtons = 0;
}

static void TestObservedX(void)
{
    const unsigned short back = 1U << 6, forward = 1U << 8;
    DEVICE *d = &Devices[0];
    ULONG capture;
    unsigned trial, posts = ButtonPosts;

    WinVer = 4;
    Features = MonFeatures(4, 0, 2);
    AsMark = (HWND)1;
    XKeysOn = MiddleMode = 1;
    ParseKeys("Alt+Left", &BackKeys);
    ParseKeys("Alt+Right", &FwdKeys);
    AllowWrite = FALSE;
    if (!OpenWorker(d)) {
        MonTestCheck(0, "observed X trial opens the driver");
        return;
    }
    MonTestCheck(!d->Io.CanGrab &&
                 MonSetCapture(&d->Io, Stop, RDCHMON_CAP_MIDDLE | RDCHMON_CAP_XBUTTONS, &capture) &&
                 capture == (RDCHMON_CAP_MIDDLE | RDCHMON_CAP_XBUTTONS),
                 "observed X trial captures middle and X on a read-only NT 4.0 handle");
    QueueButtons = TRUE;
    ShortcutKeys = 0;
    PostObservation(d, (unsigned short)(back | (back << 1)));
    DispatchObservations();
    MonTestCheck(ShortcutKeys == 4 && ShortcutVk == VK_LEFT,
                 "observed X sends a shortcut before any autoscroll");

    for (trial = 0; trial < 2; trial++) {
        /* The second trial posts across the last ticks before wrap and ends at zero. */
        if (trial) WorkerNow = 0xfffffffdUL;
        AdvanceWorker(1);
        PostObservation(d, TEST_MIDDLE_DOWN | TEST_MIDDLE_UP);
        DispatchObservations();
        MonTestCheck(AsActive && !As.Held, "observed X trial starts a middle-click autoscroll");

        ShortcutKeys = 0;
        if (trial) {
            PostObservation(d, (unsigned short)(back | (back << 1)));
            AdvanceWorker(1);
            PostObservation(d, (unsigned short)(forward | (forward << 1)));
        } else {
            PostObservation(d, (unsigned short)(back | forward | ((back | forward) << 1)));
        }
        MonTestCheck(QueuedButtons == trial + 1, "observed X queues the expected number of messages");
        if (trial) AdvanceWorker(1);
        DispatchObservations();
        MonTestCheck(!AsActive && !ShortcutKeys,
                     trial ? "observed X drops two queued presses across tick wrap" :
                             "observed X drops both downs in one message");

        ShortcutKeys = 0;
        AdvanceWorker(1);
        PostObservation(d, (unsigned short)(forward | (forward << 1)));
        DispatchObservations();
        MonTestCheck(ShortcutKeys == 4 && ShortcutVk == VK_RIGHT,
                     "observed X sends a shortcut for a press posted after the end");
    }
    QueueButtons = FALSE;
    ButtonPosts = posts;
    XKeysOn = 0;
    MonCloseDevice(&d->Io);
}

static void TestButtonPaths(void)
{
    static const BYTE versions[][3] = { { 4, 0, 2 }, { 4, 0, 3 }, { 5, 0, 0 }, { 6, 1, 0 } };
    DEVICE *d = &Devices[0];
    unsigned row, write;

    DeliveryTrial = TRUE;
    ZoomAvailable = FALSE;
    AsMark = (HWND)1;
    for (row = 0; row < sizeof(versions) / sizeof(versions[0]); row++) {
        WinVer = versions[row][0];
        Features = MonFeatures(WinVer, versions[row][1], versions[row][2]);
        for (write = 0; write < 2; write++) {
            AllowWrite = write != 0;
            if (!OpenWorker(d)) {
                MonTestCheck(0, "button paths open the driver");
                continue;
            }
            HookInstalled = (Features & MON_HOOK) != 0;
            HookSwallow = HookObserved = HookPress = 0;
            WorkerTurns = ClassEdges = ShortcutKeys = AutoStarts = 0;
            SettingsPoll = WorkerNow;
            XKeysOn = MiddleMode = 1;
            ParseKeys("Alt+Left", &BackKeys);
            ParseKeys("Alt+Right", &FwdKeys);
            MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
            DeviceThread(d);
            AsEnd();
        }
    }
    HoldTrial = TRUE;
    WinVer = 5;
    Features = MonFeatures(5, 0, 0);
    for (write = 0; write < 2; write++) {
        AllowWrite = write != 0;
        if (!OpenWorker(d)) {
            MonTestCheck(0, "held drag opens the driver");
            continue;
        }
        HookInstalled = FALSE;
        WorkerTurns = ClassEdges = ShortcutKeys = 0;
        MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
        DeviceThread(d);
        AsEnd();
    }
    HoldTrial = FALSE;
    AllowWrite = TRUE;
    for (LostReleaseTrial = 1; LostReleaseTrial <= 3; LostReleaseTrial++) {
        if (!OpenWorker(d)) {
            MonTestCheck(0, "lost release opens the driver");
            continue;
        }
        HookInstalled = FALSE;
        WorkerTurns = ClassEdges = ButtonPosts = 0;
        PointerY = 0;
        MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
        DeviceThread(d);
        MonTestCheck(ButtonPosts == 1, "lost release worker posts only the saved press");
        AsEnd();
        MiddleButton = 0;
    }
    LostReleaseTrial = 0;
    DeliveryTrial = FALSE;
}

void MonTestRun(void)
{
    MON_DEVICE_IO owner = { 0 }, other = { 0 };
    MON_ZOOM zoom = { 0 };
    ZOOM_TRACE trace = { &zoom };
    DWORD caps = 0, wheelBytes;
    ULONG capture = 0;
    LONG detents;

    owner.WheelIo.Block.hEvent = &Events[0];
    owner.MouseIo.Block.hEvent = &Events[1];
    owner.ControlIo.Block.hEvent = &Events[2];
    other.WheelIo.Block.hEvent = &Events[3];
    other.MouseIo.Block.hEvent = &Events[4];
    other.ControlIo.Block.hEvent = &Events[5];

    MonTestCheck(MonOpenDevice(&owner, "RDCPS2"), "open owner");
    MonTestCheck(MonReadCaps(&owner, &StopEvent, &caps) && owner.VersionReply[0] != 0 &&
                 owner.VersionReply[2] == RDCH_DRV_PS2 &&
                 (caps & (RDCHCAP_VALID | RDCHCAP_WHEEL_WAIT | RDCHCAP_MOUSE_WAIT |
                          RDCHCAP_MOUSE_CAPTURE)) ==
                 (RDCHCAP_VALID | RDCHCAP_WHEEL_WAIT | RDCHCAP_MOUSE_WAIT | RDCHCAP_MOUSE_CAPTURE),
                 "version handshake identifies the PS/2 image and channel");
    wheelBytes = MonWheelBytes(caps, 1);
    MonTestCheck((caps & (1UL << 20)) && wheelBytes == 12 && MonWheelBytes(caps, 0) == 8,
                 "capability bit 20 selects a 12-byte wheel wait");
    MonTestCheck(!owner.CanGrab &&
                 MonSetCapture(&owner, &StopEvent, RDCHMON_CAP_XBUTTONS | RDCHMON_CAP_GRAB, &capture) &&
                 capture == RDCHMON_CAP_XBUTTONS && Events[2].Code == RDCHCTL_MOUSE_CAPTURE,
                 "808h helper observes on the read-only handle");
    MonTestCheck(MonIssueWheel(&owner, wheelBytes) && owner.WheelIo.Pending,
                 "806h waits for the first PS/2 zoom detent");
    MonTestCheck(MonIssueMouse(&owner) && owner.MouseIo.Pending, "807h waits independently");
    MonTestCheck(MonOpenDevice(&other, "RDCPS2"), "open second handle");
    MonTestCheck(!MonIssueWheel(&other, wheelBytes) && LastError == ERROR_ACCESS_DENIED,
                 "second file cannot take over the owner's wheel wait");
    MonTestCheck(!MonSetCapture(&other, &StopEvent, RDCHMON_CAP_MIDDLE, &capture) &&
                 LastError == ERROR_ACCESS_DENIED, "second file cannot change owner's capture");
    MonCloseDevice(&other);

    MonTestPs2Zoom(-2);
    MonTestPs2Zoom(-1);
    MonTestPs2Zoom(-2);
    detents = ZoomReply(&owner, wheelBytes);
    MonTestCheck(detents == -2, "zoom third LONG completes the pending wait");
    MonZoomDetent(&zoom, Inject, &trace, detents, 10);
    MonTestCheck(MonIssueWheel(&owner, wheelBytes) && !owner.WheelIo.Pending,
                 "next 806h synchronously returns the rest of the burst");
    detents = ZoomReply(&owner, wheelBytes);
    MonTestCheck(detents == -3, "zoom third LONG gathers the rest of the burst");
    MonZoomDetent(&zoom, Inject, &trace, detents, 40);
    MonZoomExpire(&zoom, Inject, &trace, 189);
    MonTestCheck(!strcmp(trace.Actions, "MWW") && trace.Detents == -5 && zoom.Own && trace.Left,
                 "helper owns one Ctrl make across both wheels at 149 ms quiet");
    MonZoomExpire(&zoom, Inject, &trace, 190);
    MonTestCheck(!strcmp(trace.Actions, "MWWB") && !zoom.Own && !trace.Left,
                 "helper breaks its Ctrl at 150 ms quiet");

    MonTestCheck(MonIssueWheel(&owner, wheelBytes) && owner.WheelIo.Pending,
                 "wheel block is outstanding before reopen");
    StopOnControl = TRUE;
    MonTestCheck(!MonSetCapture(&owner, &StopEvent, RDCHMON_CAP_XBUTTONS, &capture) &&
                 owner.ControlIo.Pending, "Stop leaves the control completion outstanding");
    StopOnControl = FALSE;
    MonTestCheck(MonReopenDevice(&owner, "RDCPS2", &StopEvent), "reopen owner");
    MonTestCheck(Drained == 3 && Cancelled == 2 && Closed == 2,
                 "lifetime reopen drains all three requests and cancels both driver waits");
    MonTestCheck(MonIssueWheel(&owner, wheelBytes) && owner.WheelIo.Pending,
                 "lifetime reopened owner can reuse its wheel block");

    MonTestPs2Zoom(1);
    detents = ZoomReply(&owner, wheelBytes);
    trace.Left = 1;
    MonZoomDetent(&zoom, Inject, &trace, detents, 200);
    MonZoomExpire(&zoom, Inject, &trace, 350);
    MonZoomRelease(&zoom, Inject, &trace, 350);
    MonTestCheck(!strcmp(trace.Actions, "MWWBW") && trace.Detents == -4 && !zoom.Own && trace.Left,
                 "helper injects wheel without taking or releasing physical Ctrl");

    MonTestCheck(MonIssueWheel(&owner, wheelBytes) && owner.WheelIo.Pending,
                 "wheel block is outstanding at teardown");
    MonCloseDevice(&owner);
    MonTestCheck(Drained == 4 && Cancelled == 3 && Closed == 3 && !Events[0].Outstanding,
                 "lifetime teardown drains cancellation before freeing the event");
    TestGrabAccess(&owner);
    TestMouseReply();
    TestCaptureLoss(&owner);
    TestOlderPeer(&owner);
    TestObservedX();
    TestStalledWorker();
    TestButtonPaths();
}
