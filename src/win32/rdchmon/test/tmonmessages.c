/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>

static unsigned MiddleUps, CtrlUps, MessageChecks, MessageFailures;
static unsigned HookInstalls, HookRemoves, InputWheels, KeyCalls, Scrolls;
static BOOL Left, DropBreak, NoHook, NoUnhook, ZoomTimer, ProbeWheel, StartWithCtrl;
static DWORD Now, WheelBytes, MessageTime, PostedTime;
static SHORT MouseKeys[7];
static unsigned QuitPosts, ZoomArms;
static BOOL EscapeDown, RefuseHotKey, FailWindow, QuitMessageLoop;
static HWND HotKeyWindow;
static int HotKeyId;
static unsigned HotKeyRegisters, HotKeyUnregisters, EscapePolls;
static SHORT KeyState[256];
static BYTE KeyTrace[16];
static unsigned KeyTraceLength;
static BOOL TraceKeys, LateKeySample;
static unsigned AsStarts, OwnershipTrial;
static BOOL ExitWindow;
static unsigned ExitPosts, ExitSleeps, ExitAccept;
static DWORD ExitDelay;
static UINT ExitCode;
static BOOL TeardownZoom, TeardownOwedAtDestroy, TeardownJoined, TeardownJoinedAtDestroy;
static BOOL TeardownMarked, TeardownOwedAtMark, TeardownJoinedAtMark;
#define TEARDOWN_THREAD ((HANDLE)0x77)
static unsigned TeardownDestroys;
static jmp_buf ExitReturn;
static BOOL FailWait, RefuseButton, OlderPeer;
enum { QUEUE_BUTTON = 1, QUEUE_NOTICE, QUEUE_STALL };
static unsigned QueueTrial, QueuePosts, QueueRetries, QueueCollected, QueueDelivered;
static BOOL ZeroCapture, CheckLostOrder;
static unsigned GrabRequests, ObserveRequests, LossPosts;
static BOOL LossAccepted;
static BOOL ChainSwallows, FailPosition, NoSession;
static unsigned ButtonPosts, ChainCalls;
static LONG PointerX, PointerY;
static BOOL MarkerVisible, NestedBars;
static RECT MarkerRect;
static HWND PointerWindow = (HWND)1;
static HWND ScrollTarget;
static LPARAM ScrollBar;

#define SCROLL_PARENT ((HWND)4)
#define VERTICAL_BAR ((HWND)5)
#define HORIZONTAL_BAR ((HWND)6)
static HWND TestForeground(void);
static DWORD TestWindowProcess(HWND Window, LPDWORD Pid);
static HANDLE TestOpenProcess(DWORD Access, BOOL Inherit, DWORD Pid);
static BOOL TestCloseHandle(HANDLE Handle);
static BOOL TestIsWindow(HWND Window);
static BOOL TestThreadPost(DWORD Thread, UINT Msg, WPARAM Wp, LPARAM Lp);
static unsigned ThreadPosts, OpenProcesses;
static unsigned MouseInstalls, MouseRemoves, HookStage;
static HOOKPROC MouseHook;
static UINT ThreadMessage;
static BOOL MouseInstallFails, JoiningHook;
static unsigned JoinWaits, JoinPeeks;
static BOOL TestPeek(LPMSG Message, HWND Window, UINT First, UINT Last, UINT Remove);
static DWORD TestMsgWait(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Time, DWORD Mask);
static BOOL ExcludedImage;
static WPARAM DeviceLossSource;
static HOOKPROC KeyboardHook;
static WPARAM PostedButtons;
static LPARAM PostedMode;

static void TestMouse(DWORD Flags, DWORD X, DWORD Y, DWORD Data, DWORD Tag)
{
    (void)X; (void)Y; (void)Data; (void)Tag;
    if (Flags == MOUSEEVENTF_MIDDLEUP) MiddleUps++;
}

static BOOL TestHide(HWND Window, int Mode);

static BOOL TestKill(HWND Window, UINT Timer);

static UINT TestTimer(HWND Window, UINT Timer, UINT Ms, TIMERPROC Proc);
static BOOL TestUnhook(HHOOK handle);
static FARPROC TestProc(HMODULE Module, LPCSTR Name);
static HMODULE TestLoad(LPCSTR Name);
static SHORT TestAsync(int Vk);
static void TestKey(BYTE Vk, BYTE Scan, DWORD Flags, DWORD Tag);
static BOOL TestPos(LPPOINT Point);
static HWND TestWindow(POINT Point);
static LONG TestWindowLong(HWND Window, int Index);
static int TestClass(HWND Window, LPSTR Name, int Size);
static BOOL TestInvalidate(HWND Window, const RECT *Rect, BOOL Erase);
static BOOL TestPosition(HWND Window, HWND After, int X, int Y, int Cx, int Cy, UINT Flags);
static BOOL TestUpdate(HWND Window);
static void TestQuit(int ExitCode);

static BOOL TestPost(HWND Window, UINT Msg, WPARAM Wp, LPARAM Lp);
static void MouseTimer(DWORD elapsed);

static HWND WINAPI TestFindWindow(LPCSTR Class, LPCSTR Name)
{ (void)Class; (void)Name; return ExitWindow ? (HWND)1 : NULL; }

static LPSTR WINAPI TestCommandLine(void)
{ return QuitMessageLoop ? "RDCHMON.EXE" : "RDCHMON.EXE /exit"; }

static void WINAPI TestSleep(DWORD Ms)
{
    ExitSleeps++;
    Now += Ms + ExitDelay;
}

static void WINAPI TestExitProcess(UINT Code)
{
    ExitCode = Code;
    longjmp(ExitReturn, 1);
}
static DWORD WINAPI TestWaitOne(HANDLE Event, DWORD Time);
static DWORD WINAPI TestWaitMany(DWORD Count, const HANDLE *Events, BOOL All, DWORD Time);

static LRESULT TestNext(HHOOK HookHandle, int Code, WPARAM Wp, LPARAM Lp)
{
    (void)HookHandle; (void)Wp; (void)Lp;
    ChainCalls++;
    return Code < 0 || ChainSwallows ? 42 : 0;
}

#include "monio.h"

static BOOL WINAPI TestDeviceIoControl(HANDLE File, DWORD Code, void *In, DWORD InBytes,
                                       void *Out, DWORD OutBytes, DWORD *Got, OVERLAPPED *Io);

static BOOL WINAPI TestResetEvent(HANDLE Event)
{ (void)Event; return TRUE; }

static HANDLE WINAPI TestCreateFile(LPCSTR Name, DWORD Access, DWORD Share,
                                    LPSECURITY_ATTRIBUTES Security, DWORD Creation,
                                    DWORD Flags, HANDLE Template);

/* These cases use the real capture, close and reopen paths with fake I/O. */
#define DeviceIoControl TestDeviceIoControl
#define ResetEvent TestResetEvent
#define WaitForSingleObject TestWaitOne
#define CloseHandle TestCloseHandle
#define CreateFileA TestCreateFile
#include "monio.c"
#undef DeviceIoControl
#undef ResetEvent
#undef WaitForSingleObject
#undef CloseHandle
#undef CreateFileA

static HWND TestCreateWindow(DWORD Style, LPCSTR Class, LPCSTR Name, DWORD Flags,
                             int X, int Y, int W, int H, HWND Parent, HMENU Menu,
                             HINSTANCE Instance, LPVOID Param)
{
    (void)Style; (void)Class; (void)Name; (void)Flags; (void)X; (void)Y;
    (void)W; (void)H; (void)Parent; (void)Menu; (void)Instance;
    return QuitMessageLoop && !Param ? (HWND)7 : (HWND)1;
}

static HANDLE TestCreateThread(LPSECURITY_ATTRIBUTES Security, DWORD Stack,
                               LPTHREAD_START_ROUTINE Start, LPVOID Param,
                               DWORD Flags, LPDWORD Tid)
{
    (void)Security; (void)Stack; (void)Flags;
    *Tid = 1;
    Start(Param);
    return (HANDLE)2;
}

static HMODULE TestGetModule(LPCSTR Name)
{ (void)Name; return (HMODULE)1; }

static HCURSOR TestLoadCursor(HINSTANCE Instance, LPCSTR Name)
{ (void)Instance; (void)Name; return NULL; }

#define CreateWindowExA TestCreateWindow
#define CreateThread TestCreateThread
#define GetModuleHandleA TestGetModule
#define LoadCursorA TestLoadCursor
BOOL TestReadCaps(MON_DEVICE_IO *d, HANDLE stop, DWORD *caps);
BOOL TestSetCapture(MON_DEVICE_IO *d, HANDLE stop, ULONG flags, ULONG *capture);
BOOL TestIssueMouse(MON_DEVICE_IO *d);
BOOL TestIssueWheel(MON_DEVICE_IO *d, DWORD Bytes);
BOOL TestIoResult(MON_DEVICE_IO *d, MON_REQUEST *io, DWORD *got);
void TestCloseDevice(MON_DEVICE_IO *d);
BOOL TestReopenDevice(MON_DEVICE_IO *d, const char *name, HANDLE stop);

#define MonReadCaps TestReadCaps
#define MonSetCapture TestSetCapture
#define MonIssueMouse TestIssueMouse
#define MonIssueWheel TestIssueWheel
#define MonIoResult TestIoResult
#define MonCloseDevice TestCloseDevice
#define MonReopenDevice TestReopenDevice
#define WaitForSingleObject TestWaitOne
#define WaitForMultipleObjects TestWaitMany
#define PostMessageA TestPost
#define FindWindowA TestFindWindow
#define GetCommandLineA TestCommandLine
#define Sleep TestSleep
#define ExitProcess TestExitProcess
#define PostThreadMessageA TestThreadPost
#define PeekMessageA TestPeek
#define MsgWaitForMultipleObjects TestMsgWait
#define GetForegroundWindow TestForeground
#define GetWindowThreadProcessId TestWindowProcess
#define OpenProcess TestOpenProcess
#define CloseHandle TestCloseHandle
#define IsWindow TestIsWindow
#define CallNextHookEx TestNext
#define mouse_event TestMouse
#define ShowWindow TestHide
#define KillTimer TestKill
#define SetTimer TestTimer
#define UnhookWindowsHookEx TestUnhook
#define GetProcAddress TestProc
#define LoadLibraryA TestLoad
#define GetAsyncKeyState TestAsync
#define RegisterHotKey TestRegisterHotKey
#define UnregisterHotKey TestUnregisterHotKey
#define GetVersion TestVersion
#define RegisterClassA TestRegisterClass
#define GetMessageA TestGetMessage
#define DestroyWindow TestDestroyWindow
#define GetTickCount TestTick
#define GetMessageTime TestMessageTime
#define keybd_event TestKey
#define GetCursorPos TestPos
#define WindowFromPoint TestWindow
#define GetWindowLongA TestWindowLong
#define GetClassNameA TestClass
#define GetParent TestParent
#define IsWindowVisible TestVisible
#define EnumChildWindows TestChildren
#define InvalidateRect TestInvalidate
#define SetWindowPos TestPosition
#define UpdateWindow TestUpdate
#define PostQuitMessage TestQuit
static DWORD TestTick(void) { return Now; }
static LONG TestMessageTime(void) { return (LONG)MessageTime; }
static HWND TestParent(HWND Window);
static BOOL TestVisible(HWND Window);
static BOOL TestChildren(HWND Window, WNDENUMPROC Proc, LPARAM Param);
static BOOL TestRegisterHotKey(HWND Window, int Id, UINT Modifiers, UINT Vk);
static BOOL TestUnregisterHotKey(HWND Window, int Id);
static DWORD TestVersion(void) { return MAKEWORD(3, 51); }
static ATOM TestRegisterClass(const WNDCLASSA *Class) { (void)Class; return 1; }
static HANDLE TestCreateMutex(LPSECURITY_ATTRIBUTES Security, BOOL Owner, LPCSTR Name)
{
    (void)Name;
    return CreateMutexA(Security, Owner, NULL);
}

static LONG TestRegOpen(HKEY Root, LPCSTR Sub, DWORD Options, REGSAM Access, PHKEY Key)
{
    if (QuitMessageLoop) return ERROR_FILE_NOT_FOUND;
    return RegOpenKeyExA(Root, Sub, Options, Access, Key);
}

static BOOL TestGetMessage(LPMSG Message, HWND Window, UINT First, UINT Last);
static BOOL TestDestroyWindow(HWND Window);
#define CreateMutexA TestCreateMutex
#define RegOpenKeyExA TestRegOpen
static LONG TestSetWindowLong(HWND Window, int Index, LONG Value);
#define SetWindowLongA TestSetWindowLong
#include "monscroll.h"      /* first here, so that an altered copy is the one rdchmon.c gets */
#include "rdchmon.c"
#undef SetWindowLongA
#undef CloseHandle

/* Records the release mark; other window longs go to the system as before. */
static LONG TestSetWindowLong(HWND Window, int Index, LONG Value)
{
    if (TeardownZoom && Window == MonWnd && Index == RDCHMON_MARK_INDEX) {
        TeardownMarked = Value == RDCHMON_RELEASED_MARK;
        TeardownOwedAtMark = Zoom.Own;
        TeardownJoinedAtMark = TeardownJoined;
        return 0;
    }
    return SetWindowLongA(Window, Index, Value);
}
#undef MonSetCapture
#undef MonCloseDevice
#undef MonReopenDevice

static void CheckMessage(const char *Group, const char *Name, int Ok)
{
    MessageChecks++;
    if (!Ok) {
        printf("FAIL %s %s\n", Group, Name);
        MessageFailures++;
    }
}

#define CheckZoom(Name, Ok) CheckMessage("zoom", Name, Ok)
#define CheckMouse(Name, Ok) CheckMessage("mouse", Name, Ok)
#define CheckHotKey(Name, Ok) CheckMessage("hot key", Name, Ok)

static BOOL TestRegisterHotKey(HWND Window, int Id, UINT Modifiers, UINT Vk)
{
    HotKeyRegisters++;
    CheckHotKey("registration follows activation on the helper window for Esc alone",
                AsActive && Window == MonWnd && Window != NULL &&
                Modifiers == 0 && Vk == VK_ESCAPE);
    if (RefuseHotKey || HotKeyWindow) return FALSE;
    HotKeyWindow = Window;
    HotKeyId = Id;
    return TRUE;
}

static BOOL TestUnregisterHotKey(HWND Window, int Id)
{
    HotKeyUnregisters++;
    CheckHotKey("only the owned hot key is removed from the helper window",
                HotKeyWindow != NULL && Window == HotKeyWindow && Id == HotKeyId);
    if (!HotKeyWindow || Window != HotKeyWindow || Id != HotKeyId) return FALSE;
    HotKeyWindow = NULL;
    return TRUE;
}

static BOOL WINAPI TestDeviceIoControl(HANDLE File, DWORD Code, void *In, DWORD InBytes,
                                       void *Out, DWORD OutBytes, DWORD *Got, OVERLAPPED *Io)
{
    (void)Out; (void)OutBytes; (void)Io;
    CheckMouse("initial capture uses the open handle before counting it",
               File != INVALID_HANDLE_VALUE &&
               (File == Devices[0].Io.Dev || File == Devices[1].Io.Dev) &&
               InBytes == sizeof(ULONG) && !HookWriters);
    if (ZeroCapture || CheckLostOrder)
        CheckMouse("initial capture sends the configured flags",
                   *(ULONG *)In == (ZeroCapture ? 0 : (ULONG)Devices[0].Capture));
    else
        CheckMouse("older peer gets the nonzero middle policy on 809h only",
                   Code == RDCHCTL_MOUSE_GRAB && *(ULONG *)In == RDCHMON_CAP_MIDDLE);
    if (Code == RDCHCTL_MOUSE_GRAB) {
        GrabRequests++;
        if (OlderPeer) {
            SetLastError(ERROR_INVALID_FUNCTION);
            return FALSE;
        }
    } else {
        CheckMouse("unexpected request uses the observation code", Code == RDCHCTL_MOUSE_CAPTURE);
        ObserveRequests++;
    }
    *Got = 0;
    return TRUE;
}

static BOOL TestKill(HWND Window, UINT Timer)
{
    (void)Window;
    if (Timer == ZOOM_TIMER_ID) ZoomTimer = FALSE;
    return TRUE;
}

static UINT TestTimer(HWND Window, UINT Timer, UINT Ms, TIMERPROC Proc)
{
    (void)Window; (void)Proc;
    if (Timer == ZOOM_TIMER_ID) {
        CheckZoom("timer is 150 ms", Ms == 150);
        ZoomTimer = TRUE;
        ZoomArms++;
    } else if (Timer == AS_TIMER) {
        StartWithCtrl = Left;
        AsStarts++;
    }
    return Timer;
}

static SHORT TestAsync(int Vk)
{
    if (Vk == VK_LBUTTON || Vk == VK_RBUTTON || Vk == VK_MBUTTON || Vk == 5 || Vk == 6) {
        SHORT *state = &MouseKeys[Vk];
        SHORT sample = *state;
        *state &= (SHORT)0x8000;
        return sample;
    }
    if (Vk == VK_ESCAPE) {
        EscapePolls++;
        if (WinVer < 4 && TestForeground() != MonWnd) return 0;
        if (EscapeDown) return (SHORT)0x8000;
    }
    if (TraceKeys && KeyTraceLength) LateKeySample = TRUE;
    return Vk == VK_CONTROL && Left ? (SHORT)0x8000 : KeyState[Vk];
}

static void TestKey(BYTE Vk, BYTE Scan, DWORD Flags, DWORD Tag)
{
    (void)Scan; (void)Tag;
    if (TraceKeys) {
        if (KeyTraceLength + 2 <= sizeof(KeyTrace)) {
            KeyTrace[KeyTraceLength++] = Vk;
            KeyTrace[KeyTraceLength++] = (Flags & KEYEVENTF_KEYUP) != 0;
        }
    } else {
        CheckZoom("shortcut sees released Ctrl", !Left);
    }
    KeyCalls++;
}

static BOOL TestPos(LPPOINT Point)
{
    if (FailPosition) return FALSE;
    Point->x = PointerX;
    Point->y = PointerY;
    return TRUE;
}

static BOOL TestIsWindow(HWND Window)
{ (void)Window; return !FailWindow; }

static HWND TestForeground(void)
{ return (HWND)1; }

static DWORD TestWindowProcess(HWND Window, LPDWORD Pid)
{ (void)Window; if (Pid) *Pid = 1; return 1; }

static HANDLE TestOpenProcess(DWORD Access, BOOL Inherit, DWORD Pid)
{ (void)Access; (void)Inherit; (void)Pid; OpenProcesses++; return (HANDLE)1; }

static void Trace(char Step);

static BOOL TestCloseHandle(HANDLE Handle)
{
    if (QuitMessageLoop) return CloseHandle(Handle);
    if (CheckLostOrder) {
        CheckMouse("close releases the hook writer first", !HookWriters);
        Trace((char)(Handle == (HANDLE)3 ? 'E' : 'e'));
    }
    return TRUE;
}

static BOOL WINAPI TestImage(HANDLE Process, DWORD Flags, LPSTR Image, LPDWORD Size)
{
    (void)Process; (void)Flags;
    strcpy(Image, ExcludedImage ? "skip.exe" : "allow.exe");
    *Size = strlen(Image);
    return TRUE;
}

static BOOL TestThreadPost(DWORD Thread, UINT Msg, WPARAM Wp, LPARAM Lp)
{
    CheckMouse("retry goes to the hook thread", Thread == HookTid && !Wp && !Lp);
    ThreadMessage = Msg;
    ThreadPosts++;
    return TRUE;
}

static BOOL TestPeek(LPMSG Message, HWND Window, UINT First, UINT Last, UINT Remove)
{
    (void)Window; (void)First; (void)Last;
    if (JoiningHook) {
        CheckMouse("joining window pumps sent messages without removing queued messages",
                   Remove == PM_NOREMOVE);
        JoinPeeks++;
    }
    if (!ThreadMessage) return FALSE;
    memset(Message, 0, sizeof(*Message));
    Message->message = ThreadMessage;
    if (Remove == PM_REMOVE) ThreadMessage = 0;
    return TRUE;
}

static HWND TestWindow(POINT Point)
{ (void)Point; return PointerWindow; }

static LONG TestWindowLong(HWND Window, int Index)
{
    if (Index != GWL_STYLE) return 0;
    if (!NestedBars) return WS_VSCROLL | WS_HSCROLL;
    return Window == VERTICAL_BAR ? SBS_VERT : 0;
}

static int TestClass(HWND Window, LPSTR Name, int Size)
{
    if (Size < sizeof("ScrollBar") || (Window != VERTICAL_BAR && Window != HORIZONTAL_BAR))
        return 0;
    strcpy(Name, "ScrollBar");
    return sizeof("ScrollBar") - 1;
}

static HWND TestParent(HWND Window)
{
    if (Window == VERTICAL_BAR || Window == HORIZONTAL_BAR) return SCROLL_PARENT;
    return Window == SCROLL_PARENT ? (HWND)1 : NULL;
}

static BOOL TestVisible(HWND Window)
{ return Window == AsMark ? MarkerVisible : Window != NULL; }

static BOOL TestChildren(HWND Window, WNDENUMPROC Proc, LPARAM Param)
{
    if (!NestedBars) return TRUE;
    if (Window == (HWND)1 && !Proc(SCROLL_PARENT, Param)) return FALSE;
    if (Window == (HWND)1 || Window == SCROLL_PARENT)
        return Proc(VERTICAL_BAR, Param) && Proc(HORIZONTAL_BAR, Param);
    return TRUE;
}

static BOOL TestHide(HWND Window, int Mode)
{
    BOOL visible = MarkerVisible;

    if (Window == AsMark) MarkerVisible = Mode != SW_HIDE;
    return visible;
}

static BOOL TestInvalidate(HWND Window, const RECT *Rect, BOOL Erase)
{ (void)Window; (void)Rect; (void)Erase; return TRUE; }

static BOOL TestPosition(HWND Window, HWND After, int X, int Y, int Cx, int Cy, UINT Flags)
{
    (void)After;
    if (Window == AsMark) {
        if (!(Flags & SWP_NOMOVE)) {
            MarkerRect.right += X - MarkerRect.left;
            MarkerRect.bottom += Y - MarkerRect.top;
            MarkerRect.left = X;
            MarkerRect.top = Y;
        }
        if (!(Flags & SWP_NOSIZE)) {
            MarkerRect.right = MarkerRect.left + Cx;
            MarkerRect.bottom = MarkerRect.top + Cy;
        }
        if (Flags & SWP_SHOWWINDOW) MarkerVisible = TRUE;
        if (Flags & SWP_HIDEWINDOW) MarkerVisible = FALSE;
    }
    return TRUE;
}

static BOOL TestUpdate(HWND Window)
{ (void)Window; return TRUE; }

static void TestQuit(int ExitCode)
{ (void)ExitCode; QuitPosts++; }

static char WorkerTrace[32];
static unsigned WorkerSteps, WorkerWaits, CapturePosts;
static WPARAM CaptureSource;

static void Trace(char Step)
{
    if (WorkerSteps < sizeof(WorkerTrace) - 1)
        WorkerTrace[WorkerSteps++] = Step;
}

static HANDLE WINAPI TestCreateFile(LPCSTR Name, DWORD Access, DWORD Share,
                                    LPSECURITY_ATTRIBUTES Security, DWORD Creation,
                                    DWORD Flags, HANDLE Template)
{
    (void)Name; (void)Access; (void)Share; (void)Security;
    (void)Creation; (void)Flags; (void)Template;
    if (QuitMessageLoop) return INVALID_HANDLE_VALUE;
    if (ZeroCapture) return (HANDLE)3;
    CheckMouse("reopen waits until loss is accepted", CheckLostOrder && LossAccepted);
    Trace('O');
    FailWait = FALSE;
    if (QueueTrial) WorkerWaits = 0;
    return (HANDLE)4;
}

static void HookClick(void)
{
    LLMOUSE event = { 0 };

    HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event);
    HookProc(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event);
}

static BOOL TestPost(HWND Window, UINT Msg, WPARAM Wp, LPARAM Lp)
{
    if (Msg == WM_VSCROLL || Msg == WM_HSCROLL) {
        ScrollTarget = Window;
        ScrollBar = Lp;
    }
    if (Msg == WM_CLOSE) return ++ExitPosts >= ExitAccept;
    if (QueueTrial && !LossAccepted) {
        if (++QueuePosts == 1) {
            CheckMouse("full queue refuses the expected first post",
                       Msg == (QueueTrial == QUEUE_BUTTON ? WM_MON_BUTTON : WM_MON_CAPTURE_LOST) &&
                       Devices[0].Io.Dev == (HANDLE)3);
            return FALSE;
        }
        CheckMouse("full queue retries only device loss after collecting both waits",
                   Msg == WM_MON_DEVICE_LOST && QueueCollected == 3);
        if (Msg != WM_MON_DEVICE_LOST || QueueCollected != 3 ||
            Devices[0].Io.Dev != INVALID_HANDLE_VALUE) return FALSE;
    } else if (QueueTrial && Msg == WM_MON_BUTTON) {
        CheckMouse("first press after queue recovery comes from the new capture",
                   Devices[0].Io.Dev == (HANDLE)4 && Devices[0].Confirmed == RDCHMON_CAP_MIDDLE &&
                   Wp == (1U << 4) && Lp == (1 | MON_BUTTON_PASSED));
        QueueDelivered++;
    } else if (CheckLostOrder && Msg != WM_MON_DEVICE_LOST) {
        Trace('!');
    }
    if (Msg == WM_MON_CAPTURE_LOST) {
        CaptureSource = Wp;
        Trace('P');
        CapturePosts++;
        return TRUE;
    }
    if (Msg == WM_MON_BUTTON) {
        ButtonPosts++;
        if (OlderPeer || ZeroCapture) Trace('B');
        if (RefuseButton) return FALSE;
        PostedTime = Now;
        if (OwnershipTrial) {
            BOOL oldPress = (Lp & 0xff) == 1 && Wp == (1U << 4);

            if (oldPress) {
                MouseTimer(0);
                CheckMouse("old capture reply is posted before the timer permits hook presses",
                           !HookPress);
            }
            MessageTime = PostedTime;
            MonProc(NULL, Msg, Wp, Lp);
            if (oldPress && OwnershipTrial == 2) HookClick();
        }
    }
    if (Msg == WM_MON_DEVICE_LOST) {
        Trace('L');
        DeviceLossSource = Wp;
        if (CheckLostOrder) {
            MON_DEVICE_IO *io = &Devices[0].Io;

            CheckMouse("old handle and all requests are gone at each loss post",
                       io->Dev == INVALID_HANDLE_VALUE && !io->WheelIo.Pending &&
                       !io->MouseIo.Pending && !io->ControlIo.Pending && !HookWriters && !Devices[0].Confirmed);
            if (++LossPosts == 1) return FALSE;
            if (!QueueTrial) Devices[0].Capture = 0;
            LossAccepted = TRUE;
        }
    }
    if (Msg == WM_MON_WHEEL && OlderPeer) Trace('V');
    if (Msg == WM_MOUSEWHEEL_) {
        Scrolls++;
        CheckZoom("scroll sees released Ctrl", !Left && !(Wp & MK_CONTROL));
    }
    PostedButtons = Wp;
    PostedMode = Lp;
    return TRUE;
}

static DWORD WINAPI TestWaitOne(HANDLE Event, DWORD Time)
{
    if (TeardownZoom && Event == TEARDOWN_THREAD) {
        TeardownJoined = TRUE;
        return WAIT_OBJECT_0;
    }
    if (OwnershipTrial == 1 && Event == Devices[0].Io.MouseIo.Block.hEvent && !Time)
        return WAIT_OBJECT_0;
    if (CheckLostOrder) {
        if (Event == Stop && Time == 5000) return WAIT_TIMEOUT;
        if (Event != Stop && Time == INFINITE) {
            CheckMouse("requests drain after the old handle closes",
                       Devices[0].Io.Dev == INVALID_HANDLE_VALUE);
            if (QueueTrial && !LossAccepted) {
                if (Event == Devices[0].Io.WheelIo.Block.hEvent) QueueCollected |= 1;
                if (Event == Devices[0].Io.MouseIo.Block.hEvent) QueueCollected |= 2;
            }
            Trace('D');
            return WAIT_OBJECT_0;
        }
    }
    if (Event != Stop || Time != 20) return WAIT_FAILED;
    Trace('T');
    if (QueueTrial && ++QueueRetries > 2) return WAIT_OBJECT_0;
    return WAIT_TIMEOUT;
}

static DWORD WINAPI TestWaitMany(DWORD Count, const HANDLE *Events, BOOL All, DWORD Time)
{
    (void)Count; (void)Events; (void)All; (void)Time;
    if (QueueTrial) {
        if (LossAccepted || QueueTrial != QUEUE_STALL)
            return WorkerWaits++ ? WAIT_OBJECT_0 : WAIT_OBJECT_0 + 3;
        if (++WorkerWaits == 1) {
            CheckMouse("stall trial starts with both waits pending",
                       Time == 250 && Devices[0].Io.WheelIo.Pending && Devices[0].Io.MouseIo.Pending);
            Now += MON_STALL_MS + 1;
            return WAIT_TIMEOUT;
        }
        if (WorkerWaits == 2) {
            CheckMouse("stall trial has withdrawn capture and kept both waits",
                       Time == INFINITE && !Devices[0].Confirmed &&
                       Devices[0].Io.WheelIo.Pending && Devices[0].Io.MouseIo.Pending);
            HookWindowTick = Now;
            return WAIT_OBJECT_0 + 1;
        }
        return WAIT_OBJECT_0;
    }
    if (CheckLostOrder) {
        if (!FailWait) return WAIT_OBJECT_0;
        Devices[0].Io.WheelIo.Pending = TRUE;
        Devices[0].Io.MouseIo.Pending = TRUE;
        Devices[0].Io.ControlIo.Pending = TRUE;
    }
    if (FailWait) return WAIT_FAILED;
    if (ZeroCapture) {
        LLMOUSE event = { 0 };
        unsigned chains = ChainCalls, posts = ButtonPosts;
        LRESULT result = OlderPeer ? 0 : 1;
        LPARAM mode = MAKELPARAM(0, (WORD)HookEpoch) |
                      (OlderPeer ? MON_BUTTON_PASSED : 0);

        CheckMouse("zero capture press uses the negotiated hook policy",
                   MouseHook && MouseHook(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == result &&
                   PostedButtons == (1U << 4) && PostedMode == (mode | MON_BUTTON_GRAB));
        CheckMouse("zero capture release pairs with the press",
                   MouseHook && MouseHook(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) == result &&
                   PostedButtons == (2U << 4) && PostedMode == mode);
        CheckMouse("zero capture click reaches the chain only with the older peer",
                   ChainCalls == chains + (OlderPeer ? 2 : 0) && ButtonPosts == posts + 2);
        return WAIT_OBJECT_0;
    }
    if (OlderPeer)
        return WorkerWaits++ == 0 ? WAIT_OBJECT_0 + 2 : WAIT_OBJECT_0;
    if (OwnershipTrial) {
        if (!WorkerWaits++) {
            MouseTimer(0);
            if (OwnershipTrial == 1) {
                HookClick();
                return WAIT_OBJECT_0 + 1;  /* Capture change and an old reply are both ready. */
            }
            return WAIT_OBJECT_0 + 3;
        }
        return WAIT_OBJECT_0;
    }
    return WorkerWaits++ == 0 ? WAIT_OBJECT_0 + 3 : WAIT_OBJECT_0;
}

BOOL TestReadCaps(MON_DEVICE_IO *d, HANDLE stop, DWORD *caps)
{
    (void)d; (void)stop;
    *caps = ProbeWheel ? RDCHCAP_WHEEL_WAIT | RDCHCAP_WHEEL_ZOOM :
                        RDCHCAP_MOUSE_CAPTURE | RDCHCAP_MOUSE_WAIT;
    if (OlderPeer || ZeroCapture || QueueTrial) *caps |= RDCHCAP_WHEEL_WAIT;
    return TRUE;
}

BOOL TestSetCapture(MON_DEVICE_IO *d, HANDLE stop, ULONG flags, ULONG *capture)
{
    Trace('C');
    if (QueueTrial) {
        CheckMouse("queue trial applies capture for the current handle and clock",
                   flags == (QueueTrial == QUEUE_STALL && WorkerWaits == 1 ? 0 : RDCHMON_CAP_MIDDLE));
        if (d->Dev == (HANDLE)4)
            CheckMouse("reopen reapplies capture after accepting loss", LossAccepted && flags);
        *capture = flags;
        return TRUE;
    }
    if (ZeroCapture || CheckLostOrder || OlderPeer)
        return MonSetCapture(d, stop, flags, capture);
    if (OwnershipTrial == 1 && flags == RDCHMON_CAP_MIDDLE && !WorkerWaits) {
        MouseTimer(0);
        CheckMouse("timer waits for an in-progress driver policy to be confirmed", !HookPress);
    }
    *capture = flags;
    return TRUE;
}

BOOL TestIssueWheel(MON_DEVICE_IO *d, DWORD Bytes)
{
    if (QueueTrial) d->WheelIo.Pending = TRUE;
    WheelBytes = Bytes;
    if (OlderPeer || ZeroCapture) Trace((char)(HookWriters ? 'W' : 'w'));
    return TRUE;
}

BOOL TestIssueMouse(MON_DEVICE_IO *d)
{
    if (QueueTrial) d->MouseIo.Pending = TRUE;
    Trace('M');
    return TRUE;
}

BOOL TestIoResult(MON_DEVICE_IO *d, MON_REQUEST *io, DWORD *got)
{
    if (OlderPeer && io == &d->WheelIo) {
        d->Wheel.Vertical = 120;
        *got = 8;
        return TRUE;
    }
    if (QueueTrial) {
        io->Pending = FALSE;
        if (!LossAccepted) QueueCollected |= 2;
    }
    d->Mouse.Count = OwnershipTrial || QueueTrial == QUEUE_BUTTON ? 2 : 0;
    if (QueueTrial && LossAccepted) d->Mouse.Count = 1;
    d->Mouse.Flags = 0;
    if (d->Mouse.Count) {
        d->Mouse.Flags = RDCHMON_CAP_MIDDLE;
        d->Mouse.Ev[0].Buttons = 1U << 4;
        d->Mouse.Ev[1].Buttons = 2U << 4;
        d->Mouse.Ev[0].Grab = RDCHMON_EVENT_OBSERVED;
        d->Mouse.Ev[1].Grab = RDCHMON_EVENT_OBSERVED;
    }
    *got = sizeof(d->Mouse);
    return TRUE;
}

void TestCloseDevice(MON_DEVICE_IO *d)
{
    if (CheckLostOrder) MonCloseDevice(d);
    else {
        Trace('E');
        if (ZeroCapture) MonCloseDevice(d);
    }
}

BOOL TestReopenDevice(MON_DEVICE_IO *d, const char *name, HANDLE stop)
{
    Trace('R');
    if (CheckLostOrder) return MonReopenDevice(d, name, stop);
    return FALSE;
}

static LRESULT TestKeyboard(DWORD Vk, DWORD Flags, DWORD Tag)
{
    LLKEY event = { 0 };
    LRESULT result;

    event.Vk = Vk;
    event.Flags = Flags;
    event.ExtraInfo = Tag;
    result = KeyboardHook ? KeyboardHook(HC_ACTION, Flags & 0x80 ? WM_KEYUP : WM_KEYDOWN,
                                        (LPARAM)&event) : 0;
    if (!result && (Vk == 0xA2 || (Vk == VK_CONTROL && !(Flags & 1))))
        Left = !(Flags & 0x80);
    return result;
}

static UINT WINAPI TestInput(UINT Count, MON_INPUT *Input, int Size)
{
    CheckZoom("one 32-bit input record", Count == 1 && Size == 28);
    if (Input->Type == 1) {
        BOOL up = Input->Event.Key.Flags == KEYEVENTF_KEYUP;
        CheckZoom("injection uses Left Ctrl scan 1Dh and its tag",
                  Input->Event.Key.Vk == 0xA2 && Input->Event.Key.Scan == 0x1D &&
                  Input->Event.Key.ExtraInfo == MON_ZOOM_TAG &&
                  (up || Input->Event.Key.Flags == 0));
        if (up) CtrlUps++;
        if (!up || !DropBreak)
            TestKeyboard(Input->Event.Key.Vk, up ? 0x90 : 0x10, Input->Event.Key.ExtraInfo);
    } else {
        CheckZoom("pinch wheel sees Ctrl and carries the detents",
                  Left && Input->Event.Mouse.Flags == 0x0800 &&
                  (LONG)Input->Event.Mouse.Data == -240 &&
                  Input->Event.Mouse.ExtraInfo == MON_ZOOM_TAG);
        InputWheels++;
    }
    return Count;
}

static HHOOK WINAPI TestInstall(int Type, HOOKPROC Proc, HINSTANCE Instance, DWORD Thread)
{
    if (Type == WH_MOUSE_LL_) {
        CheckMouse("mouse hook uses the helper image and global scope",
                   Instance == (HINSTANCE)1 && Thread == 0);
        MouseInstalls++;
        if (MouseInstallFails) return NULL;
        MouseHook = Proc;
        return (HHOOK)2;
    }
    CheckZoom("low-level keyboard hook uses the helper image and global scope",
              Type == 13 && Instance == (HINSTANCE)1 && Thread == 0);
    HookInstalls++;
    if (NoHook) return NULL;
    KeyboardHook = Proc;
    return (HHOOK)1;
}

static BOOL TestUnhook(HHOOK Handle)
{
    if (Handle == (HHOOK)2) {
        MouseRemoves++;
        MouseHook = NULL;
        return TRUE;
    }
    CheckZoom("remove the installed hook", Handle == (HHOOK)1);
    HookRemoves++;
    KeyboardHook = NULL;
    return !NoUnhook;
}

static BOOL WINAPI TestRegister(HWND Window, DWORD Scope)
{ (void)Window; return Scope == 0; }

static BOOL WINAPI TestUnregister(HWND Window)
{ (void)Window; return TRUE; }

static FARPROC TestProc(HMODULE Module, LPCSTR Name)
{
    if (QuitMessageLoop) return NULL;
    if (Module == (HMODULE)1 && !strcmp(Name, "SendInput")) return (FARPROC)TestInput;
    if (Module == (HMODULE)1 && !strcmp(Name, "SetWindowsHookExA")) return (FARPROC)TestInstall;
    if (Module == (HMODULE)2 && !strcmp(Name, "WTSRegisterSessionNotification"))
        return (FARPROC)TestRegister;
    if (Module == (HMODULE)2 && !strcmp(Name, "WTSUnRegisterSessionNotification"))
        return (FARPROC)TestUnregister;
    return NULL;
}

static HMODULE TestLoad(LPCSTR Name)
{ return !NoSession && !strcmp(Name, "wtsapi32.dll") ? (HMODULE)2 : NULL; }

static void BeginZoom(void)
{
    SessionActive = TRUE;
    MonProc(NULL, WM_MON_ZOOM, 1, -2);
    CheckZoom("detent makes Ctrl through the hook while injection holds the guard",
              Zoom.Own && Zoom.Hook && Left && KeyboardHook &&
              ZoomTimer && !ZoomBusy);
}

static void CheckZoomMessages(void)
{
    static const struct {
        UINT Msg;
        WPARAM Param;
    } Cleanup[] = {
        { WM_MON_DEVICE_LOST, 1 },     /* wait loss, removal or reopen */
        { WM_WTSSESSION_CHANGE_, 7 },  /* lock */
        { WM_WTSSESSION_CHANGE_, 2 },  /* disconnect */
        { WM_WTSSESSION_CHANGE_, 6 },  /* logoff */
        { WM_ENDSESSION, 0 },
        { WM_ENDSESSION, 1 }
    };
    unsigned i, breaks, installs;

    EndZoom();
    NoSession = TRUE;
    ZoomSetup((HMODULE)1, (HINSTANCE)1);
    CheckZoom("without session notifications zoom is disabled", !ZoomAvailable && !KeyboardHook);
    NoSession = FALSE;
    NoHook = TRUE;
    ZoomSetup((HMODULE)1, (HINSTANCE)1);
    CheckZoom("failed hook probe disables zoom", !ZoomAvailable && !KeyboardHook);
    ProbeWheel = TRUE;
    WorkerWaits = 1;
    DeviceThread(&Devices[0]);
    CheckZoom("failed hook probe requests the 8-byte wheel layout", WheelBytes == 8);
    ProbeWheel = FALSE;
    NoHook = FALSE;
    NoUnhook = TRUE;
    ZoomSetup((HMODULE)1, (HINSTANCE)1);
    CheckZoom("probe must remove the hook successfully", !ZoomAvailable);
    NoUnhook = FALSE;
    installs = HookInstalls;
    i = HookRemoves;
    ZoomSetup((HMODULE)1, (HINSTANCE)1);
    CheckZoom("successful probe installs and removes before enabling zoom",
              ZoomAvailable && !KeyboardHook && HookInstalls == installs + 1 && HookRemoves == i + 1);

    BeginZoom();
    CheckZoom("negative hook code passes without reading the record",
              KeyboardHook && KeyboardHook(-1, 0, 0) == 42);
    CheckZoom("other keys pass without changing Ctrl ownership",
              TestKeyboard('A', 0x90, MON_ZOOM_TAG) == 0 &&
              TestKeyboard(0xA3, 0x91, MON_ZOOM_TAG) == 0 &&
              TestKeyboard(VK_CONTROL, 0x91, MON_ZOOM_TAG) == 0 &&
              Zoom.Own && !Zoom.Other);
    CheckZoom("foreign generic Left Ctrl make passes",
              TestKeyboard(VK_CONTROL, 0x10, RDCHMON_INJECTED) == 0 && Zoom.Other);
    CheckZoom("tagged break alone is swallowed",
              TestKeyboard(0xA2, 0x90, MON_ZOOM_TAG) == 1 && !Zoom.Own && Left &&
              TestKeyboard(VK_CONTROL, 0x80, 0) == 0 && !Left && !Zoom.Other);
    CheckZoom("hook stays until the timer after ownership is cleared", ZoomTimer && KeyboardHook);
    ZoomTimer = FALSE;
    UpdateZoomTimer(NULL);
    CheckZoom("a remaining hook is enough to arm the timer", ZoomTimer);
    Now = 149;
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
    CheckZoom("early timer does not stop while the hook remains installed",
              ZoomTimer && KeyboardHook);
    Now = 150;
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
    CheckZoom("expiry after an unrelated break removes hook and stops timer",
              !ZoomTimer && !KeyboardHook && !Zoom.Hook);

    for (i = 0; i < sizeof(Cleanup) / sizeof(Cleanup[0]); i++) {
        BeginZoom();
        breaks = CtrlUps;
        TestKeyboard(0xA2, 0, 0);
        MonProc(NULL, Cleanup[i].Msg, Cleanup[i].Param, 0);
        CheckZoom("cleanup sends one break and preserves the user's Ctrl",
                  CtrlUps == breaks + 1 && Left && !Zoom.Own && !KeyboardHook && !ZoomTimer);
        TestKeyboard(0xA2, 0x80, 0);
        CheckZoom("user releases Ctrl after cleanup", !Left);
    }

    BeginZoom();
    TestKeyboard(0xA2, 0, 0);
    WorkerSteps = 0;
    memset(WorkerTrace, 0, sizeof(WorkerTrace));
    FailWait = TRUE;
    DeviceThread(&Devices[0]);
    FailWait = FALSE;
    CheckZoom("lost wait posts device loss before reopening",
              DeviceLossSource == 1 && strstr(WorkerTrace, "ELRE") != NULL);
    MonProc(NULL, WM_MON_DEVICE_LOST, DeviceLossSource, 0);
    CheckZoom("reopen cleanup preserves the user's Ctrl", Left && !Zoom.Own && !KeyboardHook);
    TestKeyboard(0xA2, 0x80, 0);

    BeginZoom();
    DropBreak = TRUE;
    breaks = CtrlUps;
    installs = HookInstalls;
    MonProc(NULL, WM_WTSSESSION_CHANGE_, 7, 0);
    CheckZoom("failed cleanup leaves the release timer armed",
              CtrlUps == breaks + 1 && Zoom.Own && ZoomTimer && Left);
    WinVer = 4;
    XKeysOn = TRUE;
    ParseKeys("Alt+Left", &BackKeys);
    MonProc(NULL, WM_MON_WHEEL, 1, 1);
    MonProc(NULL, WM_MON_BUTTON, 1U << 6, 1 | MON_BUTTON_PASSED);
    CheckZoom("pending release holds scroll and shortcuts without an early retry",
              !Scrolls && !KeyCalls && CtrlUps == breaks + 1);
    Now += 150;
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
    CheckZoom("another missed break keeps the timer armed",
              CtrlUps == breaks + 2 && HookInstalls == installs + 1 &&
              Zoom.Own && ZoomTimer && Left);
    DropBreak = FALSE;
    Now += 150;
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
    CheckZoom("release timer renews the hook and stops after delivery",
              CtrlUps == breaks + 3 && HookInstalls == installs + 2 &&
              !Zoom.Own && !Left && !KeyboardHook && !ZoomTimer);

    BeginZoom();
    MonProc(NULL, WM_MON_WHEEL, 1, 1);
    CheckZoom("ordinary wheel was posted", Scrolls == 1 && !Zoom.Own);
    BeginZoom();
    MessageTime = ++Now;
    MonProc(NULL, WM_MON_BUTTON, 1U << 6, 1 | MON_BUTTON_PASSED);
    CheckZoom("shortcut was sent", KeyCalls == 4 && !Zoom.Own);
    BeginZoom();
    AsMark = (HWND)1;
    MiddleMode = 1;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckZoom("Ctrl was released before autoscroll starts", AsActive && !StartWithCtrl && !Zoom.Own);
    AsEnd();

    BeginZoom();
    DropBreak = TRUE;
    breaks = CtrlUps;
    installs = HookInstalls;
    i = HookRemoves;
    CrashFilter(NULL);
    CheckZoom("exception sends one break without managing the hook or timer",
              CtrlUps == breaks + 1 && HookInstalls == installs && HookRemoves == i &&
              Zoom.Own && ZoomTimer);
    ZoomBusy = 1;
    CrashFilter(NULL);
    CheckZoom("exception cannot interrupt injection", CtrlUps == breaks + 1 && ZoomBusy == 1);
    ZoomBusy = 0;
    DropBreak = FALSE;
    CrashFilter(NULL);
    CheckZoom("exception break still passes through the installed hook",
              CtrlUps == breaks + 2 && HookInstalls == installs && HookRemoves == i &&
              !Zoom.Own && !Left && KeyboardHook && ZoomTimer);
    EndZoom();
    CheckZoom("detents sent wheel input", InputWheels != 0);
    {
        unsigned wheels = InputWheels, calls;

        SessionActive = TRUE;
        ChainSwallows = TRUE;
        MonProc(NULL, WM_MON_ZOOM, 1, -2);
        CheckZoom("chain-eaten make leaves no ownership or wheel",
                  !Zoom.Own && !Left && InputWheels == wheels);
        ChainSwallows = FALSE;
        EndZoom();
        BeginZoom();
        ChainSwallows = TRUE;
        CheckZoom("chain-eaten physical make leaves Other clear",
                  TestKeyboard(0xA2, 0, 0) == 42 && Zoom.Own && !Zoom.Other && Left);
        breaks = CtrlUps;
        Now += 150;
        MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
        CheckZoom("chain-eaten helper break stays owed",
                  Zoom.Own && Left && ZoomTimer && CtrlUps == breaks + 1);
        ChainSwallows = FALSE;
        Now += 150;
        MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
        CheckZoom("chain-eaten break is retried",
                  !Zoom.Own && !Left && !ZoomTimer && CtrlUps == breaks + 2);

        BeginZoom();
        TestKeyboard(0xA2, 0, 0);
        ChainSwallows = TRUE;
        CheckZoom("chain-eaten physical break leaves both owners held",
                  TestKeyboard(0xA2, 0x80, 0) == 42 && Zoom.Own && Zoom.Other && Left);
        calls = ChainCalls;
        CheckZoom("helper swallows its break before calling the chain",
                  TestKeyboard(0xA2, 0x90, MON_ZOOM_TAG) == 1 &&
                  ChainCalls == calls && !Zoom.Own && Zoom.Other && Left);
        ChainSwallows = FALSE;
        TestKeyboard(0xA2, 0x80, 0);
        EndZoom();
    }
}

static void ClearTrace(void)
{
    memset(WorkerTrace, 0, sizeof(WorkerTrace));
    WorkerSteps = WorkerWaits = CapturePosts = ButtonPosts = 0;
}

static void CheckLostHandle(void)
{
    MON_DEVICE_IO *io = &Devices[0].Io;

    ClearTrace();
    CheckLostOrder = FailWait = TRUE;
    LossPosts = 0;
    LossAccepted = FALSE;
    HookWriters = 0;
    Devices[0].Refresh = 0;
    Devices[0].Capture = RDCHMON_CAP_MIDDLE;
    io->Dev = (HANDLE)3;
    io->CanGrab = TRUE;
    io->WheelIo.Block.hEvent = (HANDLE)5;
    io->MouseIo.Block.hEvent = (HANDLE)6;
    io->ControlIo.Block.hEvent = (HANDLE)7;
    GrabRequests = ObserveRequests = 0;
    DeviceThread(&Devices[0]);
    CheckMouse("loss retries without posting anything else or opening early",
               !strcmp(WorkerTrace, "CMEDDDLTLROCe") && LossPosts == 2 && DeviceLossSource == 1);
    CheckMouse("reopened writable handle negotiates capture again",
               GrabRequests == 2 && !ObserveRequests && !HookWriters);
    CheckLostOrder = FailWait = FALSE;
    Devices[0].Capture = 0;
}

static void CheckFullWorkerQueue(void)
{
    MON_DEVICE_IO *io = &Devices[0].Io;

    CheckLostOrder = TRUE;
    for (QueueTrial = QUEUE_BUTTON; QueueTrial <= QUEUE_STALL; QueueTrial++) {
        ClearTrace();
        QueuePosts = QueueRetries = QueueCollected = QueueDelivered = LossPosts = 0;
        LossAccepted = FALSE;
        HookWriters = 0;
        HookWindowTick = Now;
        Devices[0].Refresh = 0;
        Devices[0].Capture = RDCHMON_CAP_MIDDLE;
        io->Dev = (HANDLE)3;
        io->CanGrab = TRUE;
        io->WheelIo.Block.hEvent = (HANDLE)5;
        io->MouseIo.Block.hEvent = (HANDLE)6;
        DeviceThread(&Devices[0]);
        CheckMouse("full queue accepts only device loss before reopening and delivering the next press",
                   QueuePosts == 3 && QueueRetries == 1 && QueueCollected == 3 &&
                   LossPosts == 2 && LossAccepted && DeviceLossSource == 1 && QueueDelivered == 1);
    }
    QueueTrial = 0;
    CheckLostOrder = FALSE;
    Devices[0].Capture = 0;
}

static void CheckQueueAndMouse(void)
{
    LLMOUSE event = { 0 };
    unsigned posts, ups;

    ClearTrace();
    OlderPeer = Devices[1].Io.CanGrab = TRUE;
    Devices[1].Io.Dev = (HANDLE)3;
    GrabRequests = ObserveRequests = 0;
    DeviceThread(&Devices[1]);
    CheckMouse("older worker keeps wheel delivery without further capture or mouse waits",
               !strcmp(WorkerTrace, "CwVwE") && GrabRequests == 1 && !ObserveRequests);
    OlderPeer = FALSE;

    HookInstalled = HookPress = TRUE;
    HookGrab = HookWriters = TRUE;
    RefuseButton = TRUE;
    HookSwallow = HookObserved = 0;
    posts = ButtonPosts;
    CheckMouse("failed hook press and its release pass through",
              !HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) &&
              !HookProc(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) &&
              ButtonPosts == posts + 1);
    RefuseButton = HookGrab = FALSE;
    HookMiddle = TRUE;
    CheckMouse("successful hook press is swallowed",
              HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == 1);
    MiddleMode = 0;
    MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
    ups = MiddleUps;
    RefuseButton = TRUE;
    CheckMouse("failed hook release is still swallowed",
              HookProc(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) == 1);
    AsActive = TRUE;
    As.Source = 0;
    SettingsPoll = Now;
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    CheckMouse("timer releases hook replay and ends hook autoscroll",
              !(PassedMiddle & 1) && MiddleUps == ups + 1 && !AsActive);
    RefuseButton = FALSE;

    HookWriters = 0;
    HookGrab = TRUE;
    RefuseButton = TRUE;
    posts = ButtonPosts;
    CheckMouse("failed observed press does not post a release",
               !HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) &&
               !HookProc(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) &&
               ButtonPosts == posts + 1);
    RefuseButton = FALSE;
    CheckMouse("observed press reaches the chain",
               !HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event));
    RefuseButton = TRUE;
    AsActive = TRUE;
    As.Source = 0;
    CheckMouse("failed observed release reaches the chain",
               !HookProc(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event));
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    CheckMouse("failed observed release also ends hook autoscroll", !AsActive);
    RefuseButton = HookGrab = FALSE;
    HookWriters = 1;

    MiddleMode = 1;
    GetImage = TestImage;
    strcpy(NoAutoScroll, "skip.exe");
    ExcludedImage = TRUE;
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    posts = OpenProcesses;
    ExcludedImage = FALSE;
    CheckMouse("hook uses the cached exclusion without opening a process",
              !HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) &&
              OpenProcesses == posts);
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    posts = OpenProcesses;
    CheckMouse("timer refresh lets the same middle press be swallowed",
              HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == 1 &&
              OpenProcesses == posts);
    HookProc(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event);
    GetImage = NULL;

    HookTid = HookInstalled = 1;
    Now = 100000;
    SettingsPoll = Now;
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    posts = ThreadPosts;
    HookProc(HC_ACTION, WM_MOUSEMOVE, (LPARAM)&event);
    Now += 100;
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    PointerX++;
    Now += 4900;
    SettingsPoll = Now;
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    CheckMouse("watchdog leaves an active hook alone before five seconds", ThreadPosts == posts);
    Now += 100;
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
    CheckMouse("watchdog asks the hook thread to reinstall", ThreadPosts == posts + 1);
    HookTid = HookInstalled = 0;
    HookWriters = HookGrab = 0;

    AsActive = TRUE;
    As.Wheel = (HWND)1;
    FailPosition = TRUE;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("autoscroll ends when the pointer cannot be read", !AsActive);
    FailPosition = FALSE;
    AsActive = TRUE;
    MonProc(NULL, WM_WTSSESSION_CHANGE_, 7, 0);
    CheckMouse("lock ends autoscroll", !AsActive);
    AsActive = TRUE;
    MonProc(NULL, WM_WTSSESSION_CHANGE_, 2, 0);
    CheckMouse("disconnect ends autoscroll", !AsActive);
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckMouse("queued press cannot start autoscroll while disconnected", !AsActive);
    MonProc(NULL, WM_WTSSESSION_CHANGE_, 8, 0);
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckMouse("autoscroll can start again after unlock", AsActive);
    AsEnd();
    /* Remote Desktop taking over an unlocked console session. */
    MonProc(NULL, WM_WTSSESSION_CHANGE_, 2, 0);
    MonProc(NULL, WM_WTSSESSION_CHANGE_, 3, 0);
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckMouse("autoscroll can start again after a remote connect", AsActive);
    AsEnd();
    SessionActive = TRUE;
}

static void MouseTimer(DWORD elapsed)
{
    Now += elapsed;
    SettingsPoll = Now;
    MonProc(NULL, WM_TIMER, MON_TIMER_ID, 0);
}

static void CheckZeroCapture(void)
{
    unsigned i;

    HookGrab = TRUE;
    ZeroCapture = TRUE;
    for (i = 0; i < 2; i++) {
        ClearTrace();
        OlderPeer = i == 0;
        CheckMouse("zero capture trial opens a fresh writable handle",
                   MonOpenDevice(&Devices[0].Io, Devices[0].Name) && Devices[0].Io.CanGrab);
        GrabRequests = ObserveRequests = 0;
        DeviceThread(&Devices[0]);
        CheckMouse("zero capture is negotiated before the wheel wait",
                   !strcmp(WorkerTrace, OlderPeer ? "CwBBE" : "CWBBE") &&
                   GrabRequests == 1 && !ObserveRequests && !HookWriters);
    }
    ZeroCapture = OlderPeer = HookGrab = FALSE;
    HookWriters = 1;
}

static void CheckStalledWindow(void)
{
    LLMOUSE event = { 0 };
    WPARAM staleButtons;
    LPARAM staleMode;
    LONG epoch;
    unsigned chains, posts;

    RefuseButton = FALSE;
    Now = 0xffffff00UL;
    MouseTimer(0);
    epoch = HookEpoch;
    CheckMouse("middle press starts autoscroll before tick wrap",
               MouseHook(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == 1);
    MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
    CheckMouse("window is actively grabbing", AsActive && As.Held && HookGrab);
    CheckMouse("the first middle release leaves autoscroll active",
               MouseHook(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) == 1);
    MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
    CheckMouse("another middle press queues before the stall",
               AsActive && !As.Held && MouseHook(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == 1);
    staleButtons = PostedButtons;
    staleMode = PostedMode;

    Now += 500;
    CheckMouse("500 ms across tick wrap still allows a grab",
               MouseHook(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&event) == 1 &&
               MouseHook(HC_ACTION, WM_LBUTTONUP, (LPARAM)&event) == 1 && HookEpoch == epoch);
    Now += 500;
    CheckMouse("1000 ms is still within the deadline",
               MouseHook(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&event) == 1 &&
               MouseHook(HC_ACTION, WM_LBUTTONUP, (LPARAM)&event) == 1 && HookEpoch == epoch);

    Now++;
    chains = ChainCalls;
    posts = ButtonPosts;
    CheckMouse("stalled click reaches the chain with no post",
               !MouseHook(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&event) &&
               !MouseHook(HC_ACTION, WM_LBUTTONUP, (LPARAM)&event) &&
               ChainCalls == chains + 2 && ButtonPosts == posts && HookEpoch == epoch + 1);
    CheckMouse("another click in the same stall does not advance the epoch",
               !MouseHook(HC_ACTION, WM_RBUTTONDOWN, (LPARAM)&event) &&
               !MouseHook(HC_ACTION, WM_RBUTTONUP, (LPARAM)&event) &&
               ChainCalls == chains + 4 && ButtonPosts == posts && HookEpoch == epoch + 1);
    CheckMouse("stalled release of an earlier swallowed press still posts and stays swallowed",
               MouseHook(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) == 1 &&
               ChainCalls == chains + 4 && ButtonPosts == posts + 1 &&
               PostedButtons == (2U << 4) && HIWORD(PostedMode) == (WORD)HookEpoch);

    MouseTimer(0);
    CheckMouse("resumed timer ends hook autoscroll", !AsActive && !HookGrab);
    MonProc(NULL, WM_MON_BUTTON, staleButtons, staleMode);
    CheckMouse("pre-stall queued press cannot restart autoscroll", !AsActive && !(PassedMiddle & 1));

    Now += 1001;
    CheckMouse("a later stall is detected even without an intervening hook press",
               !MouseHook(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) &&
               !MouseHook(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) &&
               ButtonPosts == posts + 1 && HookEpoch == epoch + 2);
    MouseTimer(0);
    CheckMouse("fresh clicks work after the timer resumes",
               MouseHook(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == 1 &&
               MouseHook(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) == 1);
}

/* Drive the real hook loop, giving the window its timer turns between
   arrivals. No real hooks, process queries or desktop windows are needed. */
static DWORD TestMsgWait(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Time, DWORD Mask)
{
    static WPARAM staleButtons;
    static LPARAM staleMode;
    LLMOUSE event = { 0 };
    unsigned ups = MiddleUps, posts = ThreadPosts;

    if (JoiningHook) {
        CheckMouse("joining window remains available to the hook chain",
                   Count == 1 && *Handles == HookThreadHandle && !All &&
                   Time == INFINITE && Mask == QS_SENDMESSAGE);
        return JoinWaits++ == 0 ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0;
    }
    CheckMouse("hook waits for Stop and messages",
               Count == 1 && *Handles == Stop && !All && Time == INFINITE && Mask == QS_ALLINPUT);
    switch (HookStage++) {
    case 0:
        CheckMouse("hook thread installs before reading the queue", MouseInstalls == 1 && HookInstalled);
        HookGrab = TRUE;
        CheckMouse("window tick is seeded before the hook starts", (DWORD)HookWindowTick == Now);
        CheckMouse("first click passes before the window grants hook permission",
                   MouseHook && !MouseHook(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&event) &&
                   !MouseHook(HC_ACTION, WM_LBUTTONUP, (LPARAM)&event) && !HookPress);
        HookGrab = FALSE;
        MouseTimer(0);
        MouseTimer(5000);
        CheckMouse("healthy stationary hook is not replaced", ThreadPosts == posts);
        CheckMouse("active hook keeps driver middle capture off",
                   Devices[0].Capture == 0);
        HookWriters = 0;
        CheckZeroCapture();
        CheckStalledWindow();
        HookGrab = FALSE;
        HookMiddle = TRUE;
        MiddleMode = 0;
        CheckMouse("hook swallows a press before replacement",
                   MouseHook && MouseHook(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == 1);
        MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
        CheckMouse("window replayed that press", (PassedMiddle & 1) != 0);
        MiddleMode = 1;
        AsActive = TRUE;
        As.Source = 0;
        MouseTimer(100);
        PointerX++;
        MouseTimer(4999);
        CheckMouse("pointer movement waits five seconds", ThreadPosts == posts);
        MouseTimer(1);
        CheckMouse("pointer movement requests one replacement", ThreadPosts == posts + 1);
        break;
    case 1:
        CheckMouse("hook thread replaced the installation",
                   MouseInstalls == 2 && MouseRemoves == 1 && HookInstalled);
        MouseTimer(0);
        CheckMouse("replacement clears the hook replay and autoscroll",
                   MiddleUps == ups + 1 && !(PassedMiddle & 1) && !AsActive);
        CheckMouse("release of the swallowed press stays swallowed after replacement",
                   MouseHook && MouseHook(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) == 1);
        MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
        CheckMouse("late release has no replay to release", MiddleUps == ups + 1);
        CheckMouse("new middle press works after replacement",
                   MouseHook && MouseHook(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == 1);
        staleButtons = PostedButtons;
        staleMode = PostedMode;
        MouseTimer(100);
        PointerX++;
        MouseInstallFails = TRUE;
        MouseTimer(5000);
        break;
    case 2:
        CheckMouse("failed replacement drops the hook",
                   MouseInstalls == 3 && MouseRemoves == 2 && !HookInstalled && !MouseHook);
        MouseTimer(0);
        CheckMouse("driver takes over middle capture", Devices[0].Capture == RDCHMON_CAP_MIDDLE);
        MiddleMode = 0;
        MonProc(NULL, WM_MON_BUTTON, staleButtons, staleMode);
        CheckMouse("stale queued press cannot replay after cleanup", !(PassedMiddle & 1));
        MiddleMode = 1;
        MouseInstallFails = FALSE;
        MouseTimer(4999);
        CheckMouse("failed hook waits the same interval before retry", ThreadPosts == posts);
        MouseTimer(1);
        CheckMouse("failed hook retries even with a stationary pointer", ThreadPosts == posts + 1);
        break;
    case 3:
        CheckMouse("the hook thread recovered the hook", MouseInstalls == 4 && HookInstalled);
        AsActive = As.Held = TRUE;
        HookGrab = TRUE;
        As.Source = 1;
        MouseTimer(0);
        CheckMouse("hook installation leaves driver-started autoscroll active", AsActive);
        CheckMouse("driver keeps capture and the returning hook stays off during a held drag",
                   Devices[0].Capture == (RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB) && !HookPress);
        CheckMouse("returning hook leaves a new press alone during the held drag",
                   MouseHook && !MouseHook(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&event));
        As.Dragged = TRUE;
        MonProc(NULL, WM_MON_BUTTON, 2U << 4, 1 | MON_BUTTON_GRAB);
        CheckMouse("driver release ends the held drag", !AsActive);
        MouseTimer(0);
        CheckMouse("driver drops capture and the hook takes over after release",
                   Devices[0].Capture == 0 && HookPress);
        RefuseButton = TRUE;
        CheckMouse("fresh rejected press cannot inherit a stale swallow",
                   MouseHook && !MouseHook(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) &&
                   !MouseHook(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event));
        RefuseButton = FALSE;
        CheckMouse("a lone release is harmless", !(PassedMiddle & 1) && MiddleUps == ups);
        return WAIT_OBJECT_0;
    default:
        return WAIT_OBJECT_0;
    }
    return WAIT_OBJECT_0 + 1;
}

static void CheckMouseThread(void)
{
    HookTid = 1;
    Stop = (HANDLE)1;
    Devices[0].Thread = (HANDLE)1;
    SessionActive = TRUE;
    MiddleMode = 1;
    XKeysOn = FALSE;
    HookWriters = 1;
    HookPress = FALSE;
    Features &= ~MON_HOOK;
    Now += 5000;
    MouseSetup((HINSTANCE)1);
    CheckMouse("window tick is seeded without a hook", (DWORD)HookWindowTick == Now);
    Now += 5000;
    HookPositionValid = HookMoved = FALSE;
    ThreadMessage = 0;
    Features |= MON_HOOK;
    MouseSetup((HINSTANCE)1);
    CheckMouse("Stop removes the current hook", MouseRemoves == 3 && !MouseHook && !HookInstalled);
    JoiningHook = TRUE;
    HookThreadHandle = (HANDLE)2;
    JoinMouseHook();
    CheckMouse("window pumps while the hook exits", JoinWaits == 2 && JoinPeeks == 1);
    HookThreadHandle = NULL;
    JoiningHook = FALSE;
    HookTid = 0;
    MouseTimer(5000);
    CheckMouse("legacy path keeps middle capture without a hook thread",
               Devices[0].Capture == RDCHMON_CAP_MIDDLE && !ThreadMessage);
    Devices[0].Thread = NULL;
}

static void CheckOwnership(void)
{
    DEVICE *d = &Devices[0];
    LLMOUSE event = { 0 };
    unsigned starts, posts, i;

    HookInstalled = TRUE;
    MiddleMode = 1;
    d->Thread = (HANDLE)1;
    for (i = 1; i <= 2; i++) {
        unsigned initiated = AsStarts;

        AsEnd();
        d->Capture = RDCHMON_CAP_MIDDLE;
        d->Io.CanGrab = FALSE;
        ClearTrace();
        OwnershipTrial = i;
        DeviceThread(d);
        CheckMouse(i == 1 ? "hook-first handover starts once and stays active" :
                            "driver-first handover starts once and stays active",
                   AsStarts == initiated + 1 && AsActive && As.Source == 1 && !As.Held &&
                   ButtonPosts == 2);
        OwnershipTrial = 0;
    }

    d->Confirmed = RDCHMON_CAP_GRAB;
    MouseTimer(0);
    posts = ButtonPosts;
    HookProc(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&event);
    CheckMouse("confirmed grab alone blocks new hook presses", ButtonPosts == posts);
    d->Confirmed = RDCHMON_CAP_XBUTTONS;
    MouseTimer(0);
    HookProc(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&event);
    CheckMouse("hook left click can end device-started autoscroll after handover",
               ButtonPosts == posts + 1);
    MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
    CheckMouse("device-started autoscroll ends through the active hook", !AsActive);
    HookProc(HC_ACTION, WM_LBUTTONUP, (LPARAM)&event);
    d->Confirmed = 0;
    AsEnd();

    HookWriters = 1;
    starts = AsStarts;
    CheckMouse("hook takes a new middle press after driver capture clears",
               HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) == 1);
    MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
    CheckMouse("hook starts one autoscroll after handover", AsStarts == starts + 1 && AsActive);
    HookInstalled = FALSE;
    InterlockedIncrement((LONG *)&HookEpoch);
    MouseTimer(0);
    CheckMouse("reverse handover enables the driver and keeps the hook release paired",
               d->Capture == RDCHMON_CAP_MIDDLE &&
               HookProc(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) == 1);
    posts = ButtonPosts;
    HookGrab = TRUE;
    HookClick();
    CheckMouse("reverse handover withdraws both hook press policies", ButtonPosts == posts);
    HookGrab = HookWriters = 0;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckMouse("driver starts autoscroll after reverse handover", AsActive && As.Source == 1);
    MonProc(NULL, WM_MON_BUTTON, 1U << 2, 1 | MON_BUTTON_GRAB);
    CheckMouse("driver grab click ends driver-started autoscroll", !AsActive);
    d->Thread = NULL;
    AsEnd();
}

static void CheckMiddleCopy(void)
{
    LPARAM modes[2];
    unsigned order, drag;

    modes[0] = MAKELPARAM(MON_BUTTON_PASSED, (WORD)HookEpoch);
    modes[1] = 1 | MON_BUTTON_PASSED;
    MiddleMode = 1;
    for (order = 0; order < 2; order++) {
        for (drag = 0; drag < 2; drag++) {
            PointerY = 0;
            MonProc(NULL, WM_MON_BUTTON, 1U << 4, modes[order]);
            CheckMouse("middle copy trial starts with a held press",
                       AsActive && As.Held && As.Source == order);
            MonProc(NULL, WM_MON_BUTTON, 1U << 4, modes[1 - order]);
            CheckMouse("middle copy leaves the original press held",
                       AsActive && As.Held && As.Source == order);
            MonProc(NULL, WM_MON_BUTTON, 2U << 4, modes[1 - order]);
            CheckMouse("middle copy release leaves the original press held", AsActive && As.Held);
            if (drag) {
                PointerY = AS_DEAD + 1;
                MonProc(NULL, WM_TIMER, AS_TIMER, 0);
                PointerY = 0;
            }
            MonProc(NULL, WM_MON_BUTTON, 2U << 4, modes[order]);
            CheckMouse("middle copy trial releases a click or ends a drag",
                       !As.Held && AsActive == !drag);
            if (!drag) {
                MonProc(NULL, WM_MON_BUTTON, 1U << 4, modes[1 - order]);
                CheckMouse("middle copy trial ends on a later real press", !AsActive);
            }
            AsEnd();
        }
    }
    PointerY = 0;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, modes[1]);
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 2 | MON_BUTTON_PASSED);
    CheckMouse("a press from another device ends the held autoscroll", !AsActive);
    AsEnd();
}

static void CheckShortAutoscroll(void)
{
    unsigned source, trial;

    MiddleMode = 1;
    for (source = 0; source < 2; source++) {
        LPARAM mode = source ? 1 | MON_BUTTON_PASSED : MAKELPARAM(0, (WORD)HookEpoch);

        for (trial = 0; trial < 3; trial++) {
            PointerY = 0;
            MonProc(NULL, WM_MON_BUTTON, 1U << 4, mode);
            CheckMouse("short autoscroll starts with a held press", AsActive && As.Held && As.Source == source);
            PointerY = trial == 1 ? AS_DEAD : AS_DEAD + 1;
            FailPosition = trial == 2;
            MonProc(NULL, WM_MON_BUTTON, 2U << 4, mode);
            FailPosition = FALSE;
            CheckMouse("autoscroll release before the first tick ends only a readable drag",
                       !As.Held && AsActive == (trial != 0));
            if (trial != 0) {
                PointerY = AS_DEAD + 2;
                MonProc(NULL, WM_TIMER, AS_TIMER, 0);
                CheckMouse("movement after a latched release leaves autoscroll running", AsActive && !As.Dragged);
            }
            AsEnd();
        }
    }
    PointerY = 0;
}

static BOOL WINAPI TestSystemCursor(HCURSOR Cursor, DWORD Id)
{ (void)Cursor; (void)Id; return TRUE; }

static void CheckMarker(void)
{
    unsigned trial, tick;

    WinVer = 4;
    MiddleMode = 1;
    PointerX = 40;
    PointerY = 60;
    for (trial = 0; trial < 3; trial++) {
        BOOL visible = trial != 0;

        HookWriters = trial == 1;
        SetSysCursor = trial == 2 ? NULL : TestSystemCursor;
        MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1);
        CheckMouse("marker trial starts autoscroll", AsActive);
        CheckMouse("marker shows only with a writer or the cursor fallback",
                   MarkerVisible == visible);
        if (visible)
            CheckMouse("marker is centered at the origin",
                       MarkerRect.left == PointerX - AS_MARK / 2 &&
                       MarkerRect.top == PointerY - AS_MARK / 2 &&
                       MarkerRect.right - MarkerRect.left == AS_MARK &&
                       MarkerRect.bottom - MarkerRect.top == AS_MARK);
        for (tick = 0; tick < 25; tick++) MonProc(NULL, WM_TIMER, AS_TIMER, 0);
        CheckMouse("marker visibility stays the same through the topmost refresh",
                   MarkerVisible == visible && AsActive);
        AsEnd();
        CheckMouse("marker hides when autoscroll ends", !MarkerVisible);
    }
    /* A press Windows already has: its release reaches the same window, so the
       marker waits for it and then for Windows to have had the button up. */
    HookWriters = 1;
    SetSysCursor = TestSystemCursor;
    MouseKeys[VK_MBUTTON] = (SHORT)0x8001;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckMouse("a passed press shows no marker while held", AsActive && As.Held && !MarkerVisible);
    Now += 2 * AS_MARK_DELAY;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("a passed press held long shows no marker", AsActive && As.Held && !MarkerVisible);
    MonProc(NULL, WM_MON_BUTTON, 2U << 4, 1 | MON_BUTTON_PASSED);
    Now += 2 * AS_MARK_DELAY;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("no marker while Windows still has the button down", AsActive && !As.Held && !MarkerVisible);
    MouseKeys[VK_MBUTTON] = 0;
    Now += AS_MARK_DELAY - 1;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("no marker before the delay after Windows' release", !MarkerVisible);
    Now += 1;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("marker shows after the delay", AsActive && MarkerVisible);
    AsEnd();
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, MAKELPARAM(0, (WORD)HookEpoch));
    MonProc(NULL, WM_MON_BUTTON, 2U << 4, MAKELPARAM(0, (WORD)HookEpoch));
    CheckMouse("hook autoscroll latches with a visible marker", MarkerVisible && AsActive && !As.Held);
    HookWriters = 0;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("losing the last writer hides the marker without ending autoscroll", !MarkerVisible && AsActive);
    HookWriters = 1;
    for (tick = 0; tick < 25; tick++) MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("a returning writer does not show the marker again", !MarkerVisible && AsActive);
    AsEnd();
    HookWriters = 0;
    SetSysCursor = NULL;
    PointerX = PointerY = 0;
}

static void CheckNestedBars(void)
{
    DWORD features = Features, lines = Lines, target = Target;

    Features = MON_VERTICAL | MON_HORIZONTAL;
    Lines = 1;
    Target = 0;
    NestedBars = TRUE;
    MonProc(NULL, WM_MON_WHEEL, 1, 1);
    CheckMouse("nested vertical bar sends scroll to its parent",
               ScrollTarget == SCROLL_PARENT && ScrollBar == (LPARAM)VERTICAL_BAR);
    MonProc(NULL, WM_MON_WHEEL, 0, 1);
    CheckMouse("nested horizontal bar sends scroll to its parent",
               ScrollTarget == SCROLL_PARENT && ScrollBar == (LPARAM)HORIZONTAL_BAR);
    PointerWindow = VERTICAL_BAR;
    ScrollTarget = NULL;
    MonProc(NULL, WM_MON_WHEEL, 1, 1);
    CheckMouse("direct vertical bar sends scroll to its parent",
               ScrollTarget == SCROLL_PARENT && ScrollBar == (LPARAM)VERTICAL_BAR);
    NestedBars = FALSE;
    PointerWindow = (HWND)1;
    Features = features;
    Lines = lines;
    Target = target;
}

static void CheckReadOnlyAutoscroll(void)
{
    static const int mouseKeys[] = { VK_LBUTTON, VK_RBUTTON, 5, 6 };
    unsigned button;
    int vk;

    MiddleMode = 1;
    for (button = 0; button < sizeof(mouseKeys) / sizeof(mouseKeys[0]); button++) {
        vk = mouseKeys[button];
        HookInstalled = button != 0;
        Devices[0].Confirmed = button ? RDCHMON_CAP_MIDDLE : 0;
        MouseTimer(0);
        MouseKeys[vk] = 1;
        MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
        MonProc(NULL, WM_TIMER, AS_TIMER, 0);
        CheckMouse("old press cannot end a new read-only autoscroll", AsActive);
        MouseKeys[vk] = (SHORT)(button & 1 ? 0x8000 : 1);
        MonProc(NULL, WM_TIMER, AS_TIMER, 0);
        CheckMouse(button < 2 ? "left or right ends read-only autoscroll" :
                   "X press ends read-only autoscroll", !AsActive);
        MouseKeys[vk] = 0;
        AsEnd();
    }

    Devices[0].Confirmed = 0;
    MouseTimer(0);
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, MAKELPARAM(0, (WORD)HookEpoch) | MON_BUTTON_PASSED);
    MouseKeys[VK_LBUTTON] = 1;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("autoscroll leaves click handling to the active hook", AsActive &&
               MouseKeys[VK_LBUTTON] == 1);
    MouseKeys[VK_MBUTTON] = 1;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("hook-owned middle hold waits for the hook release",
               AsActive && As.Held && MouseKeys[VK_MBUTTON] == 1);
    MouseKeys[VK_MBUTTON] = MouseKeys[VK_LBUTTON] = 0;
    AsEnd();
    HookInstalled = FALSE;
    MouseTimer(0);

    MouseKeys[VK_MBUTTON] = 1;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckMouse("driver-started autoscroll samples a completed middle click", AsActive &&
               As.Held && !MouseKeys[VK_MBUTTON]);
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    CheckMouse("the start sample releases a middle click that already ended", AsActive && !As.Held);
    AsEnd();
}

static void HotKeyPressEsc(void)
{
    EscapeDown = TRUE;
    MonProc(MonWnd, WM_TIMER, AS_TIMER, 0);
    if (HotKeyWindow)
        MonProc(HotKeyWindow, WM_HOTKEY, HotKeyId, MAKELPARAM(0, VK_ESCAPE));
    EscapeDown = FALSE;
}

static void CheckEscHotKey(void)
{
    enum { NORMAL, DRAG, POINTER_FAIL, WINDOW_LOST, BUTTON_POLL, DRAG_POLL, MODE_OFF, EPOCH_LOST };
    static const struct {
        UINT Msg;
        WPARAM Wp;
        LPARAM Lp;
        unsigned State;
        const char *Name;
    } dismissals[] = {
        { WM_MON_BUTTON, 1U << 4, 1, NORMAL, "middle press" },
        { WM_MON_BUTTON, 1U << 0, 1, NORMAL, "left press" },
        { WM_MON_BUTTON, 1U << 2, 1, NORMAL, "right press" },
        { WM_MON_BUTTON, 1U << 6, 1, NORMAL, "X1 press" },
        { WM_MON_BUTTON, 1U << 8, 1, NORMAL, "X2 press" },
        { WM_MON_BUTTON, 2U << 4, 1, DRAG, "drag release" },
        { WM_MON_CAPTURE_LOST, 1, 0, NORMAL, "capture loss" },
        { WM_MON_DEVICE_LOST, 1, 0, NORMAL, "device loss" },
        { WM_TIMER, AS_TIMER, 0, POINTER_FAIL, "unreadable pointer" },
        { WM_TIMER, AS_TIMER, 0, WINDOW_LOST, "lost scroll target" },
        { WM_TIMER, AS_TIMER, 0, BUTTON_POLL, "polled button" },
        { WM_TIMER, AS_TIMER, 0, DRAG_POLL, "polled drag release" },
        { WM_TIMER, MON_TIMER_ID, 0, MODE_OFF, "mode disabled" },
        { WM_WTSSESSION_CHANGE_, 2, 0, NORMAL, "session disconnect" },
        { WM_TIMER, MON_TIMER_ID, 0, EPOCH_LOST, "hook button state lost" },
        { WM_CLOSE, 0, 0, NORMAL, "close" },
        { WM_ENDSESSION, TRUE, 0, NORMAL, "session end" }
    };
    unsigned trial, registers, unregisters, polls;
    DWORD originalVersion = WinVer;
    HWND originalWindow = MonWnd;

    WinVer = 3;
    MonWnd = (HWND)7;
    MiddleMode = 1;
    for (trial = 0; trial < 2; trial++) {
        registers = HotKeyRegisters;
        MonProc(MonWnd, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
        if (trial == 0)
            MonProc(MonWnd, WM_MON_BUTTON, 2U << 4, 1 | MON_BUTTON_PASSED);
        CheckHotKey("NT 3.x arms Esc once for either kind of autoscroll",
                    AsActive && As.Held == (trial != 0) &&
                    HotKeyRegisters == registers + 1 && HotKeyWindow == MonWnd);
        MonProc(MonWnd, WM_HOTKEY, HotKeyId + 1, MAKELPARAM(0, VK_ESCAPE));
        CheckHotKey("another id leaves autoscroll running", AsActive);
        polls = EscapePolls;
        HotKeyPressEsc();
        CheckHotKey("NT 3.x does not poll Esc", EscapePolls == polls);
        CheckHotKey(trial == 0 ? "Esc ends latched autoscroll" : "Esc ends held autoscroll",
                    !AsActive && !HotKeyWindow);
        AsEnd();
        unregisters = HotKeyUnregisters;
        ++Now;
        MonProc(MonWnd, WM_HOTKEY, HotKeyId, MAKELPARAM(0, VK_ESCAPE));
        CheckHotKey("a late message after the end does nothing",
                    !AsActive && !HotKeyWindow && HotKeyUnregisters == unregisters &&
                    As.EndedAt != Now);
    }

    RefuseHotKey = TRUE;
    registers = HotKeyRegisters;
    unregisters = HotKeyUnregisters;
    MonProc(MonWnd, WM_MON_BUTTON, 1U << 4, 1);
    CheckHotKey("a refused registration leaves the hold and marker running",
                AsActive && As.Held && MarkerVisible && HookGrab &&
                HotKeyRegisters == registers + 1 && !HotKeyWindow);
    HotKeyPressEsc();
    CheckHotKey("Esc is ineffective after a refusal", AsActive);
    MonProc(MonWnd, WM_HOTKEY, HotKeyId, MAKELPARAM(0, VK_ESCAPE));
    CheckHotKey("a queued message cannot act after a refused registration", AsActive);
    MonProc(MonWnd, WM_MON_BUTTON, 1U << 6, 1 | MON_BUTTON_GRAB);
    CheckHotKey("a button still ends the hold with no unregistration after refusal",
                !AsActive && HotKeyUnregisters == unregisters);
    AsEnd();
    RefuseHotKey = FALSE;

    for (trial = 0; trial < sizeof(dismissals) / sizeof(dismissals[0]); trial++) {
        LONG origin = PointerY;
        unsigned state = dismissals[trial].State;
        LPARAM source = state == EPOCH_LOST ? MAKELPARAM(0, (WORD)HookEpoch) : 1;

        if (state == DRAG_POLL) MouseKeys[VK_MBUTTON] = (SHORT)0x8000;
        MonProc(MonWnd, WM_MON_BUTTON, 1U << 4, source | MON_BUTTON_PASSED);
        CheckHotKey("dismissal trial starts with Esc registered", AsActive && HotKeyWindow == MonWnd);
        unregisters = HotKeyUnregisters;
        if (state == DRAG || state == DRAG_POLL) PointerY += AS_DEAD + 1;
        if (state == POINTER_FAIL) FailPosition = TRUE;
        if (state == WINDOW_LOST) FailWindow = TRUE;
        if (state == BUTTON_POLL) MouseKeys[VK_LBUTTON] = 1;
        if (state == DRAG_POLL) MouseKeys[VK_MBUTTON] = 0;
        if (state == MODE_OFF) MiddleMode = 0;
        if (state == EPOCH_LOST) ++HookEpoch;
        SettingsPoll = Now;
        MonProc(MonWnd, dismissals[trial].Msg, dismissals[trial].Wp, dismissals[trial].Lp);
        CheckHotKey(dismissals[trial].Name,
                    !AsActive && !HotKeyWindow && HotKeyUnregisters == unregisters + 1);
        FailPosition = FailWindow = Closing = FALSE;
        SessionActive = TRUE;
        PointerY = origin;
        MouseKeys[VK_LBUTTON] = 0;
        MiddleMode = 1;
        AsEnd();
    }

    WinVer = 4;
    registers = HotKeyRegisters;
    MonProc(MonWnd, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckHotKey("NT 4.0 starts with no registration",
                AsActive && HotKeyRegisters == registers && !HotKeyWindow);
    polls = EscapePolls;
    HotKeyPressEsc();
    CheckHotKey("NT 4.0 still dismisses from the poll", !AsActive && EscapePolls == polls + 1);
    AsEnd();
    MonWnd = originalWindow;
    WinVer = originalVersion;
}

static BOOL TestGetMessage(LPMSG Message, HWND Window, UINT First, UINT Last)
{
    (void)Message; (void)Window; (void)First; (void)Last;
    if (TeardownZoom) {
        /* The close window ended with the program's own Ctrl still down. */
        SendInputFn = TestInput;
        SetZoomHook = TestInstall;
        ZoomInstance = (HINSTANCE)1;
        InjectZoom(NULL, MON_HOOK_INSTALL, 0);
        Zoom.Hook = 1;
        TestKeyboard(0xA2, 0x10, MON_ZOOM_TAG);
        /* A device worker still to join marks the slow end of teardown. */
        Devices[0].Thread = TEARDOWN_THREAD;
        TeardownJoined = FALSE;
        return FALSE;
    }
    CheckHotKey("message loop exits with Esc registered",
                AsStart(1, 1, FALSE) && AsActive && HotKeyWindow == MonWnd);
    return FALSE;
}

static BOOL TestDestroyWindow(HWND Window)
{
    if (TeardownZoom) {
        if (Window == MonWnd) {
            TeardownDestroys++;
            TeardownOwedAtDestroy = Zoom.Own;
            TeardownJoinedAtDestroy = TeardownJoined;
        }
        return TRUE;
    }
    if (Window == MonWnd)
        CheckHotKey("message loop exit removes Esc before destroying the helper",
                    !AsActive && !HotKeyWindow);
    return TRUE;
}

static void CheckHotKeyExit(void)
{
    unsigned unregisters = HotKeyUnregisters;

    QuitMessageLoop = TRUE;
    if (!setjmp(ExitReturn)) RdcMonEntry();
    CheckHotKey("entry exits once Esc is released", ExitCode == RDCHMON_EXIT_RELEASED &&
                HotKeyUnregisters == unregisters + 1);
}

/* Setup reads the window and the exit code as the end of injected input. */
static void CheckTeardownRelease(void)
{
    unsigned breaks;

    QuitMessageLoop = TeardownZoom = TRUE;
    DropBreak = FALSE;
    breaks = CtrlUps;
    TeardownDestroys = 0;
    TeardownMarked = FALSE;
    if (!setjmp(ExitReturn)) RdcMonEntry();
    CheckMessage("teardown", "a delivered break marks the window before the joins and exits released",
                 ExitCode == RDCHMON_EXIT_RELEASED && CtrlUps == breaks + 1 &&
                 TeardownMarked && !TeardownOwedAtMark && !TeardownJoinedAtMark &&
                 TeardownDestroys == 1 && TeardownJoinedAtDestroy && !Zoom.Own);
    DropBreak = TRUE;
    breaks = CtrlUps;
    TeardownDestroys = 0;
    TeardownMarked = FALSE;
    if (!setjmp(ExitReturn)) RdcMonEntry();
    CheckMessage("teardown", "an owed break leaves the window unmarked and exits owed",
                 ExitCode == RDCHMON_EXIT_INPUT_OWED && CtrlUps == breaks + 2 &&
                 !TeardownMarked && TeardownDestroys == 1 && TeardownOwedAtDestroy &&
                 TeardownJoinedAtDestroy && Zoom.Own);
    DropBreak = FALSE;
    TeardownZoom = FALSE;
    Devices[0].Thread = NULL;
}

static void CheckObservedXTime(void)
{
    unsigned keys = KeyCalls;

    WinVer = 4;
    XKeysOn = MiddleMode = 1;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    TestPost(NULL, WM_MON_BUTTON, 1U << 6, 1 | MON_BUTTON_PASSED);
    ++Now;
    EscapeDown = TRUE;
    MonProc(NULL, WM_TIMER, AS_TIMER, 0);
    EscapeDown = FALSE;
    CheckMouse("timer ends autoscroll with an observed X already queued", !AsActive);
    ++Now;
    MessageTime = PostedTime;
    MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
    CheckMouse("observed X posted before the timer ended autoscroll sends no shortcut",
               KeyCalls == keys);

    TestPost(NULL, WM_MON_BUTTON, 1U << 6, 1 | MON_BUTTON_PASSED);
    Now += 60001;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    AsEnd();
    keys = KeyCalls;
    MessageTime = PostedTime;
    MonProc(NULL, WM_MON_BUTTON, PostedButtons, PostedMode);
    CheckMouse("distant end does not suppress an older observed X press",
               KeyCalls == keys + 4);
}

static void CheckHookX(void)
{
    LLMOUSE event = { 0 };
    unsigned posts, keys;
    WPARAM press;
    LPARAM mode;

    event.MouseData = 1UL << 16;
    WinVer = 5;
    HookInstalled = TRUE;
    HookWriters = 1;
    XKeysOn = FALSE;
    MouseTimer(0);
    posts = ButtonPosts;
    CheckMouse("disabled X gives an ordinary click",
               !HookProc(HC_ACTION, WM_XBUTTONDOWN_, (LPARAM)&event) &&
               !HookProc(HC_ACTION, WM_XBUTTONUP_, (LPARAM)&event) && ButtonPosts == posts);
    XKeysOn = TRUE;
    CheckMouse("X setting takes effect through the window timer",
               !HookProc(HC_ACTION, WM_XBUTTONDOWN_, (LPARAM)&event) && ButtonPosts == posts);
    MouseTimer(0);
    HookPress = FALSE;
    CheckMouse("X waits for hook permission",
               !HookProc(HC_ACTION, WM_XBUTTONDOWN_, (LPARAM)&event) && ButtonPosts == posts);
    MouseTimer(0);
    RefuseButton = TRUE;
    CheckMouse("failed X press and its release pass through",
               !HookProc(HC_ACTION, WM_XBUTTONDOWN_, (LPARAM)&event) &&
               !HookProc(HC_ACTION, WM_XBUTTONUP_, (LPARAM)&event) && ButtonPosts == posts + 1);
    RefuseButton = FALSE;
    CheckMouse("hook swallows enabled X press",
               HookProc(HC_ACTION, WM_XBUTTONDOWN_, (LPARAM)&event) == 1);
    press = PostedButtons;
    mode = PostedMode;
    keys = KeyCalls;
    MonProc(NULL, WM_MON_BUTTON, press, mode);
    CheckMouse("one swallowed X press sends one shortcut", KeyCalls == keys + 4);
    HookWriters = 0;
    XKeysOn = FALSE;
    MouseTimer(0);
    Now += MON_STALL_MS + 1;
    CheckMouse("X release remains swallowed after the policy changes and the window stalls",
               HookProc(HC_ACTION, WM_XBUTTONUP_, (LPARAM)&event) == 1);
    XKeysOn = TRUE;
    HookWriters = 1;
    posts = ButtonPosts;
    HookProc(HC_ACTION, WM_XBUTTONDOWN_, (LPARAM)&event);
    HookProc(HC_ACTION, WM_XBUTTONUP_, (LPARAM)&event);
    CheckMouse("stalled window posts nothing for a new X click", ButtonPosts == posts);
    MouseTimer(0);
    HookWriters = 0;
    MonProc(NULL, WM_MON_BUTTON, 1U << 6, MAKELPARAM(MON_BUTTON_PASSED, (WORD)HookEpoch));
    CheckMouse("a passed X press sends no shortcut", KeyCalls == keys + 4);
    WinVer = 4;
    HookWriters = 1;
    MouseTimer(0);
    posts = ButtonPosts;
    CheckMouse("NT 4.0 X uses only driver capture",
               !HookProc(HC_ACTION, WM_XBUTTONDOWN_, (LPARAM)&event) && ButtonPosts == posts);
    HookInstalled = FALSE;
    HookWriters = 0;
    MouseTimer(0);
}

static void CheckQueuedDismissal(void)
{
    static const UINT down[] = { WM_XBUTTONDOWN_, WM_MBUTTONDOWN };
    static const UINT up[] = { WM_XBUTTONUP_, WM_MBUTTONUP };
    LLMOUSE event = { 0 };
    WPARAM buttons[4];
    LPARAM modes[4];
    unsigned trial, edge, keys, starts;

    WinVer = 5;
    HookInstalled = HookWriters = TRUE;
    MiddleMode = XKeysOn = TRUE;
    event.MouseData = 1UL << 16;
    MouseTimer(0);
    for (trial = 0; trial < 2; trial++) {
        MonProc(NULL, WM_MON_BUTTON, 1U << 4, MAKELPARAM(0, (WORD)HookEpoch));
        CheckMouse("queued dismissal starts with autoscroll grabbing", AsActive && HookGrab);
        keys = KeyCalls;
        starts = AsStarts;
        for (edge = 0; edge < 4; edge++) {
            CheckMouse("queued dismissal swallows both clicks",
                       HookProc(HC_ACTION, edge & 1 ? up[trial] : down[trial],
                                (LPARAM)&event) == 1);
            buttons[edge] = PostedButtons;
            modes[edge] = PostedMode;
        }
        for (edge = 0; edge < 4; edge++) MonProc(NULL, WM_MON_BUTTON, buttons[edge], modes[edge]);
        CheckMouse("both queued presses only dismiss, with no shortcut or new autoscroll",
                   !AsActive && KeyCalls == keys && AsStarts == starts);
        AsEnd();
    }
    HookInstalled = HookWriters = FALSE;
    MouseTimer(0);
}

static void CheckShortcutModifiers(void)
{
    static const BYTE someHeld[] = {
        VK_SHIFT, 0, 0x5B, 0, VK_LEFT, 0, VK_LEFT, 1, 0x5B, 1, VK_SHIFT, 1
    };
    static const BYTE allHeld[] = { VK_LEFT, 0, VK_LEFT, 1 };
    KEYS keys;

    ParseKeys("Ctrl+Alt+Shift+Left", &keys);
    keys.Mods |= 8;
    TraceKeys = TRUE;
    KeyState[VK_CONTROL] = KeyState[VK_MENU] = (SHORT)0x8000;
    KeyState[VK_SHIFT] = 1;
    KeyTraceLength = 0;
    SendKeys(&keys);
    CheckMouse("shortcut leaves held Ctrl and Alt alone and releases its keys in reverse order",
               KeyTraceLength == sizeof(someHeld) && !memcmp(KeyTrace, someHeld, sizeof(someHeld)));
    KeyState[VK_SHIFT] = KeyState[0x5C] = (SHORT)0x8000;
    KeyTraceLength = 0;
    SendKeys(&keys);
    CheckMouse("shortcut treats Shift and Right Windows as held",
               KeyTraceLength == sizeof(allHeld) && !memcmp(KeyTrace, allHeld, sizeof(allHeld)));
    KeyState[0x5C] = 0;
    KeyState[0x5B] = (SHORT)0x8000;
    KeyTraceLength = 0;
    SendKeys(&keys);
    CheckMouse("shortcut treats Left Windows as held",
               KeyTraceLength == sizeof(allHeld) && !memcmp(KeyTrace, allHeld, sizeof(allHeld)));
    CheckMouse("shortcut samples the whole chord before injecting", !LateKeySample);
    memset(KeyState, 0, sizeof(KeyState));
    TraceKeys = FALSE;
}

static void CheckAutoscrollZoom(void)
{
    unsigned trial, scrolls;
    LONG origin = PointerY;

    Features = 0;
    AsSpeed = 1000;
    MiddleMode = 1;
    SessionActive = TRUE;
    for (trial = 0; trial < 4; trial++) {
        PointerY = origin;
        MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
        MonProc(NULL, WM_MON_BUTTON, 2U << 4, 1 | MON_BUTTON_PASSED);
        BeginZoom();
        PointerY += 400;
        scrolls = Scrolls;
        Now += 100;
        if (trial == 1) EscapeDown = TRUE;
        if (trial == 2) MouseKeys[VK_LBUTTON] = 1;
        if (trial == 3) FailPosition = TRUE;
        MonProc(NULL, WM_TIMER, AS_TIMER, 0);
        CheckMouse("autoscroll advances its clock without scrolling during pinch",
                   As.Last == Now && Scrolls == scrolls && Zoom.Own);
        CheckMouse("Esc, left click and position failure still stop autoscroll during pinch",
                   AsActive == (trial == 0));
        EscapeDown = FailPosition = FALSE;
        MouseKeys[VK_LBUTTON] = 0;
        Now += 50;
        MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
        if (!trial) {
            MonProc(NULL, WM_TIMER, AS_TIMER, 0);
            CheckMouse("autoscroll resumes after the Ctrl release", !Zoom.Own && Scrolls > scrolls);
            scrolls = Scrolls;
            MonProc(NULL, WM_TIMER, AS_TIMER, 0);
            CheckMouse("same-time tick cannot accrue more scroll", Scrolls == scrolls);
        }
        AsEnd();
    }
    PointerY = origin;
}

static void CheckZoomExit(void)
{
    unsigned breaks, installs, wheels, quits, arms;
    DWORD start;

    Now = 0xffffff00UL;
    BeginZoom();
    DropBreak = TRUE;
    MonProc(NULL, WM_MON_WHEEL, 1, 1);
    wheels = InputWheels;
    arms = ZoomArms;
    Now += 100;
    MonProc(NULL, WM_MON_ZOOM, 1, -2);
    CheckZoom("detent pending renewal leaves the timer and the program's Ctrl alone",
              ZoomArms == arms && InputWheels == wheels && Left);
    DropBreak = FALSE;
    Now += 50;
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);

    BeginZoom();
    AsActive = TRUE;
    breaks = CtrlUps;
    quits = QuitPosts;
    installs = HookInstalls;
    DropBreak = TRUE;
    MonProc(NULL, WM_CLOSE, 0, 0);
    CheckMessage("exit", "close ends autoscroll and waits with Ctrl still down",
                 !AsActive && QuitPosts == quits && Left && ZoomTimer && CtrlUps == breaks + 1);
    wheels = InputWheels;
    Now += 100;
    MonProc(NULL, WM_MON_ZOOM, 1, -2);
    MonProc(NULL, WM_CLOSE, 0, 0);
    CheckMessage("exit", "second close and queued detent leave the owed break alone",
                 QuitPosts == quits && InputWheels == wheels && CtrlUps == breaks + 1);
    DropBreak = FALSE;
    Now += 50;
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
    CheckMessage("exit", "timer renews and quits when the program sees Ctrl released",
                 QuitPosts == quits + 1 && !Left && !ZoomTimer &&
                 CtrlUps == breaks + 2 && HookInstalls == installs + 1);

    /* Each trial starts with a fresh window's closing state. */
    Closing = FALSE;
    BeginZoom();
    quits = QuitPosts;
    DropBreak = TRUE;
    MonProc(NULL, WM_CLOSE, 0, 0);
    TestKeyboard(0xA2, 0x80, 0);
    wheels = InputWheels;
    MonProc(NULL, WM_MON_ZOOM, 1, -2);
    MiddleMode = 1;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    CheckMessage("exit", "closing blocks new zoom and autoscroll after a physical break",
                 QuitPosts == quits && InputWheels == wheels && !Left && !AsActive);
    AsEnd();
    Now += 150;
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);

    Closing = FALSE;
    Now = 0xffffff00UL;
    BeginZoom();
    quits = QuitPosts;
    DropBreak = TRUE;
    start = Now;
    MonProc(NULL, WM_CLOSE, 0, 0);
    Now = start + 4800;
    MonProc(NULL, WM_CLOSE, 0, 0);
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
    Now = start + 4999;
    MonProc(NULL, WM_TIMER, ZOOM_TIMER_ID, 0);
    CheckMessage("exit", "failed breaks keep the window alive through 4999 ms",
                 QuitPosts == quits && Left && ZoomTimer);
    MouseTimer(1);
    CheckMessage("exit", "close quits at five seconds even with a break still owed",
                 QuitPosts == quits + 1 && Left);

    Closing = FALSE;
    DropBreak = FALSE;
    Now += 150;
    EndZoom();
    quits = QuitPosts;
    MonProc(NULL, WM_CLOSE, 0, 0);
    MonProc(NULL, WM_CLOSE, 0, 0);
    CheckMessage("exit", "close without an owed break quits once at once",
                 QuitPosts == quits + 1 && !Left);
    Closing = FALSE;
    BeginZoom();
    TestKeyboard(0xA2, 0, 0);
    breaks = CtrlUps;
    quits = QuitPosts;
    MonProc(NULL, WM_CLOSE, 0, 0);
    CheckMessage("exit", "close preserves the user's Ctrl and quits when the helper owes no break",
                 QuitPosts == quits + 1 && CtrlUps == breaks + 1 && Left && !ZoomTimer);
    TestKeyboard(0xA2, 0x80, 0);

    Closing = FALSE;
    BeginZoom();
    DropBreak = TRUE;
    breaks = CtrlUps;
    quits = QuitPosts;
    MonProc(NULL, WM_ENDSESSION, 1, 0);
    CheckMessage("exit", "end of session tries once and quits with Ctrl still down",
                 CtrlUps == breaks + 1 && QuitPosts == quits + 1 && Left);
}

static void CheckExit(void)
{
    unsigned trial;

    for (trial = 0; trial < 5; trial++) {
        ExitWindow = trial != 0;
        ExitAccept = trial == 1 ? 4 : trial == 3 ? 51 : 100;
        ExitDelay = trial == 4 ? 5000 : 0;
        ExitPosts = ExitSleeps = 0;
        Now = 0xffffff00UL;
        if (!setjmp(ExitReturn)) RdcMonEntry();
        if (!ExitWindow) {
            CheckMessage("exit", "no running copy succeeds immediately",
                         !ExitCode && !ExitPosts && !ExitSleeps);
        } else if (trial == 1) {
            CheckMessage("exit", "full queue drains after three 100 ms waits",
                         !ExitCode && ExitPosts == 4 && ExitSleeps == 3 && Now == 44);
        } else if (trial == 2) {
            CheckMessage("exit", "full queue times out at five seconds",
                         ExitCode == 1 && ExitPosts == 51 && ExitSleeps == 50 && Now == 4744);
        } else if (trial == 3) {
            CheckMessage("exit", "last post can succeed at five seconds",
                         !ExitCode && ExitPosts == 51 && ExitSleeps == 50 && Now == 4744);
        } else {
            CheckMessage("exit", "a delayed sleep cannot cause a post after the deadline",
                         ExitCode == 1 && ExitPosts == 1 && ExitSleeps == 1 && Now == 4844);
        }
    }
}

int main(int argc, char **argv)
{
    unsigned failed = 0;
    LLMOUSE event = { 0 };

    if (argc == 2 && !strcmp(argv[1], "teardown")) {
        CheckTeardownRelease();
        printf("RESULT tmonmessages %s (%u checks)\n", MessageFailures ? "FAIL" : "PASS", MessageChecks);
        return MessageFailures != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "loop-exit")) {
        CheckHotKeyExit();
        printf("RESULT tmonmessages %s (%u checks)\n", MessageFailures ? "FAIL" : "PASS", MessageChecks);
        return MessageFailures != 0;
    }

    AsActive = TRUE;
    As.Source = sizeof(Devices) / sizeof(Devices[0]) + 1;
    As.Held = TRUE;
    MonProc(NULL, WM_MON_BUTTON, 2U << 4, As.Source);
    if (!As.Held) {
        puts("FAIL invalid device source reached Button");
        failed++;
    }

    AsActive = FALSE;
    MiddleMode = 0;
    MonProc(NULL, WM_MON_BUTTON, 1U << 4, 1 | MON_BUTTON_PASSED);
    if (PassedMiddle != 0) {
        puts("FAIL observed middle click was replayed");
        failed++;
    }

    AsActive = TRUE;
    As.Source = 1;
    As.Held = TRUE;
    PassedMiddle = (1U << 1) | (1U << 2);
    SendInputFn = TestInput;
    SetZoomHook = TestInstall;
    ZoomInstance = (HINSTANCE)1;
    ZoomSource = 1;
    InjectZoom(NULL, MON_HOOK_INSTALL, 0);
    Zoom.Hook = 1;
    TestKeyboard(0xA2, 0x10, MON_ZOOM_TAG);
    MonProc(NULL, WM_MON_DEVICE_LOST, 1, 0);
    if (AsActive || PassedMiddle != (1U << 2) || MiddleUps != 1 || Zoom.Own || CtrlUps != 1) {
        puts("FAIL device loss did not clear the lost source before reopening");
        failed++;
    }
    AsActive = TRUE;
    As.Source = 1;
    PassedMiddle = (1U << 1) | (1U << 2);
    ZoomSource = 1;
    InjectZoom(NULL, MON_HOOK_INSTALL, 0);
    Zoom.Hook = 1;
    TestKeyboard(0xA2, 0x10, MON_ZOOM_TAG);
    MonProc(NULL, WM_MON_CAPTURE_LOST, 1, 0);
    if (AsActive || PassedMiddle != (1U << 2) || MiddleUps != 2 ||
        !Zoom.Own || CtrlUps != 1) {
        puts("FAIL capture loss did not clear only the lost source's buttons and autoscroll");
        failed++;
    }
    AsActive = TRUE;
    As.Source = 2;
    PassedMiddle = 1U << 2;
    MonProc(NULL, WM_MON_CAPTURE_LOST, 1, 0);
    if (!AsActive || PassedMiddle != (1U << 2) || MiddleUps != 2 ||
        !Zoom.Own || CtrlUps != 1) {
        puts("FAIL capture loss changed another source");
        failed++;
    }
    AsActive = FALSE;
    Devices[1].Capture = RDCHMON_CAP_MIDDLE;
    DeviceThread(&Devices[1]);
    if (strcmp(WorkerTrace, "CMPCME") || CapturePosts != 1 || CaptureSource != 2) {
        puts("FAIL capture loss worker must post once before it reapplies and waits");
        failed++;
    }
    HookPress = HookGrab = TRUE;
    if (HookProc(HC_ACTION, WM_MBUTTONDOWN, (LPARAM)&event) != 0 ||
        PostedButtons != (1U << 4) || PostedMode != (MON_BUTTON_PASSED | MON_BUTTON_GRAB) ||
        HookProc(HC_ACTION, WM_MBUTTONUP, (LPARAM)&event) != 0 ||
        PostedButtons != (2U << 4) || PostedMode != MON_BUTTON_PASSED) {
        puts("FAIL read-only hook swallowed the middle click");
        failed++;
    }
    HookPress = FALSE;
    CheckZoomMessages();
    CheckQueueAndMouse();
    CheckLostHandle();
    CheckFullWorkerQueue();
    CheckMouseThread();
    CheckOwnership();
    CheckReadOnlyAutoscroll();
    CheckMiddleCopy();
    CheckShortAutoscroll();
    CheckMarker();
    CheckNestedBars();
    CheckObservedXTime();
    CheckHookX();
    CheckQueuedDismissal();
    CheckShortcutModifiers();
    CheckAutoscrollZoom();
    CheckEscHotKey();
    CheckExit();
    CheckZoomExit();
    failed += MessageFailures;
    printf("RESULT tmonmessages %s (%u checks)\n", failed ? "FAIL" : "PASS", 7 + MessageChecks);
    return failed != 0;
}
