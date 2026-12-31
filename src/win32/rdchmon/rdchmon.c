/*
 * rdchmon.c - winhid wheel and button helper, based on USBWIN 1.3 usbmon.c.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../winregdword.h"
#include "monlogic.h"
#include "monscroll.h"
#include "monio.h"
#include "rdchmonstop.h"
#ifdef MON_STATUS_PROGRAM
#include "rdchset.h"
#include "monserial.h"
#include "montray.h"
#ifdef MON_STATUS_PROGRAM
#include "monsound.h"
#endif
static OSVERSIONINFOA MonVersion;
static BOOL SessionNotifications, ZoomPrerequisites;
static void SessionSetup(void);
#endif

#define MON_CLASS "RdcHidMon"
#define SETTINGS_PATH "Software\\RDC\\WinHid"
#define RDCHMON_INJECTED 0x5244484DUL

#define WM_MON_WHEEL  (WM_USER + 1)
#define WM_MON_BUTTON (WM_USER + 2)
#define WM_MON_ZOOM   (WM_USER + 3)
#define WM_MON_DEVICE_LOST (WM_USER + 4)
#define WM_MON_CAPTURE_LOST (WM_USER + 5)
#define WM_MON_REHOOK (WM_USER + 6)
#define WM_WTSSESSION_CHANGE_ 0x02B1
#define ZOOM_TIMER_ID 3
#define MON_ZOOM_TAG 0x5244435AUL
#define MON_BUTTON_PASSED 0x200
#define MON_BUTTON_GRAB 0x100 /* low byte: 0 for the hook, device index + 1 otherwise */
#define MON_TIMER_ID  2
#define MON_POLL_MS   5000
#define MON_STALL_MS  1000
#define MON_CLOSE_MS  RDCHMON_CLOSE_MS

#define AS_TIMER 1
#define AS_ESCAPE_ID 4
#define AS_TICK 20
#define AS_MARK 28
#define AS_MARK_DELAY 250
#define AS_NCUR 11
#define AS_POST_MAX_AGE 60000UL
#define WM_MOUSEWHEEL_ 0x020A
#define WM_XBUTTONDOWN_ 0x020B
#define WM_XBUTTONUP_ 0x020C
#define WH_KEYBOARD_LL_ 13
#define WH_MOUSE_LL_ 14
#define VK_XBUTTON1_ 5
#define VK_XBUTTON2_ 6
#define VK_LWIN_ 0x5B
#define VK_RWIN_ 0x5C
#define VK_LCONTROL_ 0xA2
#define LLKHF_EXTENDED_ 0x01
#define LLKHF_UP_ 0x80
#define SPI_GETWHEELSCROLLLINES_ 104
#define SPI_SETCURSORS_ 87
#define WS_EX_TOOLWINDOW_ 0x00000080L

typedef UINT (WINAPI *TBP_FN)(UINT);
typedef LONG (WINAPI *NOTIFY_FN)(HKEY, BOOL, DWORD, HANDLE, BOOL);
typedef BOOL (WINAPI *IMAGE_FN)(HANDLE, DWORD, LPSTR, PDWORD);
typedef DWORD (WINAPI *MODULE_NAME_FN)(HANDLE, HMODULE, LPSTR, DWORD);
typedef BOOL (WINAPI *SSC_FN)(HCURSOR, DWORD);
typedef int (WINAPI *SWR_FN)(HWND, HRGN, BOOL);
typedef HHOOK (WINAPI *HOOK_FN)(int, HOOKPROC, HINSTANCE, DWORD);

typedef struct {
    DWORD Size, Flags;
    HWND Active, Focus, Capture, MenuOwner, MoveSize, Caret;
    RECT CaretRect;
} FOCUS_INFO;
typedef BOOL (WINAPI *FOCUS_FN)(DWORD, FOCUS_INFO *);
typedef BOOL (WINAPI *VERSION_FN)(LPOSVERSIONINFOA);
typedef BOOL (WINAPI *WOW64_FN)(HANDLE, PBOOL);

/* WinUser INPUT layout for the 32-bit helper, including on WOW64. */
typedef struct {
    DWORD Type;
    union {
        struct { LONG X, Y; DWORD Data, Flags, Time, ExtraInfo; } Mouse;
        struct { WORD Vk, Scan; DWORD Flags, Time, ExtraInfo; } Key;
    } Event;
} MON_INPUT;

typedef UINT (WINAPI *SEND_INPUT_FN)(UINT, MON_INPUT *, int);
typedef BOOL (WINAPI *WTS_REGISTER_FN)(HWND, DWORD);
typedef BOOL (WINAPI *WTS_UNREGISTER_FN)(HWND);

typedef struct { /* KBDLLHOOKSTRUCT, 32-bit */
    DWORD Vk, Scan, Flags, Time, ExtraInfo;
} LLKEY;

typedef struct { /* MSLLHOOKSTRUCT, 32-bit */
    POINT Pt;
    DWORD MouseData, Flags, Time, ExtraInfo;
} LLMOUSE;

typedef struct {
    const char *Name;
    HANDLE Thread, Changed;
    volatile LONG Capture, Confirmed, Confirming, Refresh, WakeOnTick;
    MON_DEVICE_IO Io;
} DEVICE;

static DEVICE Devices[] = {
    { "\\\\.\\RDCPS2" }, { "\\\\.\\RDCSMB" }, { "\\\\.\\RDCHIDI" },
    { "\\\\.\\RdcTPad" }, { "\\\\.\\RdcTouch" }
};

typedef struct {
    HKEY Root, Key;
    HANDLE Event;
    BOOL Watching;
    REGSAM View;
} SETTINGS;
static SETTINGS User = { HKEY_CURRENT_USER }, Machine = { HKEY_LOCAL_MACHINE };
static NOTIFY_FN RegNotify;
static DWORD SettingsPoll;
static DWORD Lines, Target, XKeysOn, AsSpeed, HelperTimer;
static DWORD MiddleMode;
static KEYS BackKeys, FwdKeys;
static char NoAutoScroll[1024];

static HANDLE Stop;
static HWND MonWnd, AsMark;
static unsigned Features;
static SEND_INPUT_FN SendInputFn;
static HMODULE WtsApi;
static WTS_UNREGISTER_FN WtsUnregister;
static BOOL ZoomAvailable, SessionActive = TRUE;
static WPARAM ZoomSource;
static BOOL Closing;
static DWORD CloseStarted;
static MON_ZOOM Zoom;
static LONG ZoomBusy;
static HHOOK ZoomHook;
static HOOK_FN SetZoomHook;
static HINSTANCE ZoomInstance;
static DWORD WinVer;
static FOCUS_FN GetFocusInfo;
static IMAGE_FN GetImage;
static MODULE_NAME_FN GetModuleName;
static HMODULE Psapi, Winmm;
static TBP_FN EndPeriod;
static BOOL TimerOn;
/* The hook thread alone owns the hook, press pairing and stall tracking. */
static HHOOK Hook;
static HOOK_FN SetMouseHook;
static DWORD HookSwallow, HookObserved, HookStallTick;
static BOOL HookStalled;
static volatile LONG HookInstalled, HookEvent, HookEpoch, HookWindowTick;

/* The window publishes the capture policy. Workers count grab-capable peers. */
static volatile LONG HookGrab, HookMiddle, HookXButtons, HookPress, HookWriters;
static HANDLE HookThreadHandle;
static DWORD HookTid, HookLastEvent;
static POINT HookPosition;
static BOOL HookPositionValid, HookMoved;
static WORD HookButtonEpoch;

static BOOL AsActive, AsEscapeRegistered;
static HCURSOR AsCur[AS_NCUR], SavedCur[3];
static int AsCurShown = -1;
static BOOL AsBoth = TRUE;
static SSC_FN SetSysCursor;
static const DWORD SysCurId[3] = { 32512, 32513, 32649 };

static struct {
    POINT O;
    HWND Wheel;
    HWND VTarget, VBar, HTarget, HBar;
    BOOL Held, Dragged, MiddleSeen;
    BOOL Passed;            /* Windows got the press: the release is its too */
    DWORD ReleasedAt;
    UINT Source;
    LONG AccV, AccH;
    DWORD Last, Ticks, EndedAt;
    BOOL HasEnded;
} As;

static DWORD RegDword(HKEY key, const char *name, DWORD fallback, DWORD min, DWORD max)
{
    DWORD value = ReadDword(key, name, fallback);
    return value >= min && value <= max ? value : fallback;
}

static void RegString(HKEY key, const char *name, const char *fallback, char *out, DWORD size)
{
    DWORD type, length = size;

    if (!key || RegQueryValueExA(key, name, NULL, &type, (BYTE *)out, &length) != ERROR_SUCCESS ||
        type != REG_SZ || !length) {
        lstrcpyA(out, fallback);
        return;
    }
    out[length < size ? length : size - 1] = 0;
}

/* Arm before querying so a concurrent write signals another read. */
static BOOL SettingsChanged(SETTINGS *s, BOOL poll)
{
    BOOL signalled = s->Watching && WaitForSingleObject(s->Event, 0) == WAIT_OBJECT_0;

    if (!signalled && (!poll || s->Watching)) return FALSE;
    if (s->Key) RegCloseKey(s->Key);
    s->Key = NULL;
    s->Watching = FALSE;
    if (RegOpenKeyExA(s->Root, SETTINGS_PATH, 0, KEY_QUERY_VALUE | KEY_NOTIFY | s->View, &s->Key) ==
        ERROR_SUCCESS && s->Event && RegNotify) {
        ResetEvent(s->Event);
        s->Watching = RegNotify(s->Key, FALSE, REG_NOTIFY_CHANGE_LAST_SET | REG_NOTIFY_CHANGE_NAME,
                               s->Event, TRUE) == ERROR_SUCCESS;
    }
    if (!s->Key)
        RegOpenKeyExA(s->Root, SETTINGS_PATH, 0, KEY_QUERY_VALUE | s->View, &s->Key);
    return TRUE;
}

static void UpdateTimer(void)
{
    if (TimerOn && !HelperTimer) {
        EndPeriod(1);
        TimerOn = FALSE;
    }
    if (!(Features & MON_TIMER) || !HelperTimer || TimerOn) return;
    if (!Winmm) Winmm = LoadLibraryA("winmm.dll");
    if (Winmm) {
        TBP_FN begin = (TBP_FN)GetProcAddress(Winmm, "timeBeginPeriod");
        EndPeriod = (TBP_FN)GetProcAddress(Winmm, "timeEndPeriod");
        if (begin && EndPeriod) TimerOn = begin(1) == 0;
    }
}

static void ReadSettings(BOOL poll)
{
    char keys[128];
    if (SettingsChanged(&User, poll)) {
#ifdef MON_STATUS_PROGRAM
        mon_tray_key(ReadDword(User.Key, RDC_SET_QuickSaveKey, RDC_SET_QuickSaveKey_DEFAULT));
        mon_tray_setting(User.Key);
        mon_sound_setting(User.Key);
#endif
        Lines = ClampSetting(ReadDword(User.Key, "WheelLines", 3), 1, 50);
        Target = RegDword(User.Key, "WheelTarget", 0, 0, 1);
        MiddleMode = RegDword(User.Key, "MiddleButton", 1, 0, 2);
        XKeysOn = RegDword(User.Key, "XButtons", (Features & MON_XBUTTONS_DEFAULT) != 0, 0, 1);
        AsSpeed = ClampSetting(ReadDword(User.Key, "AutoScrollSpeed", 100), 10, 1000);
        RegString(User.Key, "BackKeys", "Alt+Left", keys, sizeof(keys));
        ParseKeys(keys, &BackKeys);
        RegString(User.Key, "ForwardKeys", "Alt+Right", keys, sizeof(keys));
        ParseKeys(keys, &FwdKeys);
        RegString(User.Key, "NoAutoScroll", "", NoAutoScroll, sizeof(NoAutoScroll));
    }
    if (SettingsChanged(&Machine, poll)) {
        HelperTimer = RegDword(Machine.Key, "HelperTimer", 1, 0, 1);
        UpdateTimer();
    }
}

static BOOL Excluded(void)
{
    char image[MAX_PATH];
    DWORD pid = 0, size = sizeof(image);
    HWND foreground;
    HANDLE process;
    BOOL got = FALSE;

    if ((!GetImage && !GetModuleName) || !NoAutoScroll[0]) return FALSE;
    foreground = GetForegroundWindow();
    if (foreground) GetWindowThreadProcessId(foreground, &pid);
    if (!pid) return FALSE;
    if (GetImage) {
        process = OpenProcess(0x1000, FALSE, pid); /* PROCESS_QUERY_LIMITED_INFORMATION */
        if (process) {
            got = GetImage(process, 0, image, &size);
            CloseHandle(process);
        }
    }
    if (!got && GetModuleName) {
        process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (process) {
            size = GetModuleName(process, NULL, image, sizeof(image));
            got = size && size < sizeof(image);
            CloseHandle(process);
        }
    }
    if (!got || size >= sizeof(image)) return FALSE;
    image[size] = 0;
    return NoAutoScrollMatch(NoAutoScroll, image);
}

static HWND ScrollStart(void)
{
    if (Target == 1) {
        FOCUS_INFO info;
        if (!GetFocusInfo) return FocusStart();
        info.Size = sizeof(info);
        return GetFocusInfo(0, &info) && info.Focus ? info.Focus : GetForegroundWindow();
    } else {
        POINT pt;
        return GetCursorPos(&pt) ? WindowFromPoint(pt) : NULL;
    }
}

static void LegacyScroll(LONG delta, BOOL vertical)
{
    PostScroll(ScrollStart(), delta, vertical, Lines);
}

static void ChannelScroll(LONG delta, BOOL vertical)
{
    if (Features & (vertical ? MON_VERTICAL : MON_HORIZONTAL)) {
        LegacyScroll(delta, vertical);
    } else {
        POINT pos;
        HWND target = ScrollStart();
        WORD keys = 0;

        if (!target || !GetCursorPos(&pos)) return;
        if (GetAsyncKeyState(VK_CONTROL) & 0x8000) keys |= MK_CONTROL;
        if (GetAsyncKeyState(VK_SHIFT) & 0x8000) keys |= MK_SHIFT;
        if (delta > 200) delta = 200;
        if (delta < -200) delta = -200;
        PostMessageA(target, vertical ? WM_MOUSEWHEEL_ : 0x020E, /* WM_MOUSEHWHEEL */
                     MAKEWPARAM(keys, (WORD)(SHORT)(delta * 120)), MAKELPARAM(pos.x, pos.y));
    }
}

static BOOL UpdateCapture(BOOL releaseGrab)
{
    unsigned i;
    BOOL held = AsActive && As.Held && As.Source != 0;
    BOOL driverButtons = !HookInstalled || held;
    BOOL reapply = releaseGrab && driverButtons;
    ULONG flags = WinVer < 5 && XKeysOn ? RDCHMON_CAP_XBUTTONS : 0;

    if (driverButtons) {
        InterlockedExchange((LONG *)&HookPress, FALSE);
        if (HookMiddle || held) flags |= RDCHMON_CAP_MIDDLE;
        if (AsActive) flags |= RDCHMON_CAP_GRAB;
    }
    for (i = 0; i < sizeof(Devices) / sizeof(Devices[0]); i++) {
        DEVICE *d = &Devices[i];
        if (!d->Thread) continue;
        if (d->Capture != (LONG)flags || reapply) {
            InterlockedExchange((LONG *)&d->Capture, flags);
            /* The driver can have turned grab on before seeing any helper request. */
            if (reapply) InterlockedExchange((LONG *)&d->Refresh, 1);
            SetEvent(d->Changed);
        }
    }
    return !driverButtons;
}

static void AllowHookPresses(void)
{
    unsigned i;
    BOOL allow = HookInstalled != 0;

    for (i = 0; allow && i < sizeof(Devices) / sizeof(Devices[0]); i++) {
        DEVICE *d = &Devices[i];

        /* A worker may still be applying a policy read before UpdateCapture. */
        allow = (HookPress || !d->Confirming) &&
                !(d->Confirmed & (RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB));
    }
    InterlockedExchange((LONG *)&HookPress, allow);
}

static BOOL PostButtons(DEVICE *d, DWORD got)
{
    ULONG i, available;
    LPARAM source = (LPARAM)(d - Devices) + 1;

    available = (got - 2 * sizeof(ULONG)) / sizeof(d->Io.Mouse.Ev[0]);
    for (i = 0; i < d->Io.Mouse.Count && i < available && i < RDCHMON_MAX_EVENTS; i++) {
        RDCHMON_MOUSE_EVENT *e = &d->Io.Mouse.Ev[i];
        LPARAM mode = e->Grab == RDCHMON_EVENT_OBSERVED ? MON_BUTTON_PASSED :
                      e->Grab == RDCHMON_EVENT_GRABBED ? MON_BUTTON_GRAB : 0;

        if (!PostMessageA(MonWnd, WM_MON_BUTTON, e->Buttons, source | mode))
            return FALSE;
    }
    return TRUE;
}

/* A loss must reach the window before this worker posts any new presses. */
static BOOL PostDeviceLoss(WPARAM source)
{
    while (!PostMessageA(MonWnd, WM_MON_DEVICE_LOST, source, 0)) {
        if (WaitForSingleObject(Stop, 20) != WAIT_TIMEOUT) return FALSE;
    }
    return TRUE;
}

static BOOL WindowFresh(DWORD beat)
{
    return GetTickCount() - beat <= MON_STALL_MS;
}

/* One handle owns both waits and capture. The two overlapped waits run
   independently even if one channel has no input. */
static DWORD WINAPI DeviceThread(LPVOID param)
{
    DEVICE *d = (DEVICE *)param;
    BOOL wheel = FALSE, mouse = FALSE;
    DWORD caps = 0, wheelBytes = 8;
    WPARAM source = (WPARAM)(d - Devices) + 1;
    BOOL haveCaps = FALSE, hookWriter = FALSE, stalled = FALSE;
    ULONG capture = 0;
    HANDLE events[4];

    events[0] = Stop;
    events[1] = d->Changed;
    events[2] = d->Io.WheelIo.Block.hEvent;
    events[3] = d->Io.MouseIo.Block.hEvent;
    for (;;) {
        DWORD got, result, timeout = INFINITE;
        ULONG mask = d->Io.CanGrab ? ~0UL : ~RDCHMON_CAP_GRAB;
        ULONG desired = (ULONG)d->Capture & mask;
        BOOL firstCapture = !haveCaps;
        BOOL failed = FALSE, fresh = TRUE;

        if (!haveCaps) {
            haveCaps = MonReadCaps(&d->Io, Stop, &caps);
            failed = !haveCaps;
            wheelBytes = MonWheelBytes(caps, ZoomAvailable);
        }
        if (!failed && !d->Io.NoButtons && (caps & RDCHCAP_MOUSE_CAPTURE)) {
            BOOL watch = capture || desired || stalled;

            fresh = WindowFresh((DWORD)HookWindowTick);
            if (!fresh && watch) {
                /* Arm before checking again so the next tick cannot leave us parked. */
                InterlockedExchange((LONG *)&d->WakeOnTick, TRUE);
                fresh = WindowFresh((DWORD)HookWindowTick);
            }
            if (!fresh) {
                stalled = watch;
                desired = 0;
            } else if (stalled) {
                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) goto lost;
                stalled = FALSE;
                continue;
            }
        }
        /* Even zero flags probe the grab code before the hook counts this peer. */
        if (!failed && !d->Io.NoButtons && (caps & RDCHCAP_MOUSE_CAPTURE) &&
            (InterlockedExchange((LONG *)&d->Refresh, 0) || firstCapture || desired != capture)) {
            InterlockedExchange((LONG *)&d->Confirming, TRUE);
            desired = fresh ? (ULONG)d->Capture & mask : 0;
            if (!MonSetCapture(&d->Io, Stop, desired, &capture)) {
                failed = TRUE;
            } else {
                if ((desired & RDCHMON_CAP_GRAB) && !(capture & RDCHMON_CAP_GRAB))
                    d->Io.CanGrab = FALSE;
                if (!d->Io.CanGrab) {
                    if (hookWriter) {
                        InterlockedDecrement((LONG *)&HookWriters);
                        hookWriter = FALSE;
                    }
                } else if (!hookWriter) {
                    InterlockedIncrement((LONG *)&HookWriters);
                    hookWriter = TRUE;
                }
            }
        }
        if (!failed && (caps & RDCHCAP_WHEEL_WAIT) && !wheel) {
            wheel = MonIssueWheel(&d->Io, wheelBytes);
            if (!wheel) failed = TRUE;
        }
        if (capture) timeout = 250;
        if (!failed && (caps & RDCHCAP_MOUSE_WAIT) && capture && !mouse) {
            mouse = MonIssueMouse(&d->Io);
            if (!mouse) failed = TRUE;
        }
        if (failed) goto lost;

        /* Post completed replies from the old capture before the timer can
           let the hook act. With capture still in force, drain queued replies too. */
        if (mouse && (d->Confirmed & ~capture & (RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB)) &&
            WaitForSingleObject(events[3], 0) == WAIT_OBJECT_0) {
            if (WaitForSingleObject(Stop, 0) == WAIT_OBJECT_0) break;
            result = WAIT_OBJECT_0 + 3;
        } else {
            if (d->Confirmed != (LONG)capture)
                InterlockedExchange((LONG *)&d->Confirmed, capture);
            if (d->Confirming) InterlockedExchange((LONG *)&d->Confirming, FALSE);
            result = WaitForMultipleObjects(4, events, FALSE, timeout);
        }
        if (result == WAIT_OBJECT_0) break;
        if (result == WAIT_FAILED) goto lost;
        if (result == WAIT_OBJECT_0 + 2) {
            if (!wheel) {
                ResetEvent(events[2]);
                continue;
            }
            if (MonIoResult(&d->Io, &d->Io.WheelIo, &got)) {
                LONG zoom = MonWheelZoom(&d->Io.Wheel, wheelBytes, got);
                if ((got == sizeof(LONG) || got == 2 * sizeof(LONG) ||
                     got == sizeof(d->Io.Wheel)) && d->Io.Wheel.Vertical)
                    PostMessageA(MonWnd, WM_MON_WHEEL, TRUE, d->Io.Wheel.Vertical);
                if ((got == 2 * sizeof(LONG) || got == sizeof(d->Io.Wheel)) && d->Io.Wheel.Horizontal)
                    PostMessageA(MonWnd, WM_MON_WHEEL, FALSE, d->Io.Wheel.Horizontal);
                if (zoom) PostMessageA(MonWnd, WM_MON_ZOOM, source, zoom);
            } else {
                goto lost;
            }
            wheel = FALSE;
        }
        if (result == WAIT_OBJECT_0 + 3) {
            BOOL reapply, captureLost;

            if (!mouse) {
                ResetEvent(events[3]);
                continue;
            }
            if (!MonIoResult(&d->Io, &d->Io.MouseIo, &got) ||
                !MonMouseReply(&d->Io.Mouse, got, capture, &reapply, &captureLost))
                goto lost;
            if (captureLost) {
                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) goto lost;
            } else if (!PostButtons(d, got)) {
                goto lost;
            }
            if (reapply) InterlockedExchange((LONG *)&d->Refresh, 1);
            mouse = FALSE;
        }
        continue;

lost:
        if (hookWriter) {
            InterlockedDecrement((LONG *)&HookWriters);
            hookWriter = FALSE;
        }
        MonCloseDevice(&d->Io);
        InterlockedExchange((LONG *)&d->Confirmed, 0);
        InterlockedExchange((LONG *)&d->Confirming, FALSE);
        if (!PostDeviceLoss(source)) break;
        InterlockedExchange((LONG *)&d->WakeOnTick, FALSE);
        haveCaps = wheel = mouse = stalled = FALSE;
        capture = 0;
        if (!MonReopenDevice(&d->Io, d->Name, Stop)) break;
    }
    if (hookWriter) InterlockedDecrement((LONG *)&HookWriters);
    MonCloseDevice(&d->Io);
    InterlockedExchange((LONG *)&d->Confirmed, 0);
    InterlockedExchange((LONG *)&d->Confirming, FALSE);
    InterlockedExchange((LONG *)&d->WakeOnTick, FALSE);
    return 0;
}

static void CloseDeviceEvents(DEVICE *d)
{
    if (d->Io.ControlIo.Block.hEvent) CloseHandle(d->Io.ControlIo.Block.hEvent);
    if (d->Io.MouseIo.Block.hEvent) CloseHandle(d->Io.MouseIo.Block.hEvent);
    if (d->Io.WheelIo.Block.hEvent) CloseHandle(d->Io.WheelIo.Block.hEvent);
    if (d->Changed) CloseHandle(d->Changed);
}

static BOOL StartDevice(DEVICE *d)
{
    DWORD tid;
    if (!MonOpenDevice(&d->Io, d->Name)) return FALSE;
    d->Changed = CreateEventA(NULL, FALSE, FALSE, NULL);
    d->Io.WheelIo.Block.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    d->Io.MouseIo.Block.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    d->Io.ControlIo.Block.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (d->Changed && d->Io.WheelIo.Block.hEvent && d->Io.MouseIo.Block.hEvent && d->Io.ControlIo.Block.hEvent)
        d->Thread = CreateThread(NULL, 0, DeviceThread, d, 0, &tid);
    if (d->Thread) return TRUE;
    MonCloseDevice(&d->Io);
    CloseDeviceEvents(d);
    return FALSE;
}

static void StartMissingDevices(void)
{
    unsigned i;
    for (i = 0; i < sizeof(Devices) / sizeof(Devices[0]); i++)
        if (!Devices[i].Thread) StartDevice(&Devices[i]);
}

static void KeyEvent(BYTE Vk, BOOL Ext, BOOL Up)
{
    keybd_event(Vk, (BYTE)MapVirtualKeyA(Vk, 0), (DWORD)((Ext ? KEYEVENTF_EXTENDEDKEY : 0) |
                (Up ? KEYEVENTF_KEYUP : 0)), RDCHMON_INJECTED);
}

static void SendKeys(const KEYS *K)
{
    static const BYTE mod[4] = { VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN_ };
    unsigned pressed = K->Mods;
    int i;

    if (K->Vk == 0) {
        return;
    }
    for (i = 0; i < 4; i++) {
        int state;

        if (!(pressed & (1U << i))) continue;
        state = GetAsyncKeyState(mod[i]);
        if (i == 3) state |= GetAsyncKeyState(VK_RWIN_);
        if (state & 0x8000) pressed &= ~(1U << i);
    }
    for (i = 0; i < 4; i++) {
        if (pressed & (1U << i)) KeyEvent(mod[i], i == 3, FALSE);
    }
    KeyEvent(K->Vk, K->Ext, FALSE);
    KeyEvent(K->Vk, K->Ext, TRUE);
    for (i = 3; i >= 0; i--) {
        if (pressed & (1U << i)) KeyEvent(mod[i], i == 3, TRUE);
    }
}

/* the cursor on the screen changes only when the pointer moves: a move to where it
   is.  Not on NT 3.x, where SetCursorPos waits for the server, which may want to
   send this thread WM_SETCURSOR (the origin mark is under the pointer) */
static void AsRefreshCursor(void)
{
    POINT p;

    if (WinVer >= 4 && GetCursorPos(&p)) {
        SetCursorPos(p.x, p.y);
    }
}

static void AsSetCursor(int K)
{
    int i;

    if (K == AsCurShown || SetSysCursor == NULL || AsCur[K] == NULL) {
        return;
    }
    for (i = 0; i < 3; i++) {
        if (SavedCur[i] != NULL) {
            SetSysCursor((HCURSOR)CopyIcon((HICON)AsCur[K]), SysCurId[i]);
        }
    }
    AsCurShown = K;
    AsRefreshCursor();
}

static void AsRestoreCursors(BOOL Always)
{
    int i;

    if (AsCurShown < 0 && !Always) {
        return;
    }
    AsCurShown = -1;
    if (!SystemParametersInfoA(SPI_SETCURSORS_, 0, NULL, 0) && SetSysCursor != NULL) {
        /* NT 3.x: the copies taken at the start (NT 4.0 and later: the user's cursors again) */
        for (i = 0; i < 3; i++) {
            if (SavedCur[i] != NULL) {
                SetSysCursor((HCURSOR)CopyIcon((HICON)SavedCur[i]), SysCurId[i]);
            }
        }
    }
    AsRefreshCursor();
}

static LRESULT CALLBACK ZoomHookProc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        const LLKEY *key = (const LLKEY *)lp;

        /* SendInput calls the hook while the window thread holds ZoomBusy. */
        if ((key->Vk == VK_LCONTROL_ ||
             (key->Vk == VK_CONTROL && !(key->Flags & LLKHF_EXTENDED_)))) {
            BOOL tagged = key->ExtraInfo == MON_ZOOM_TAG;
            BOOL up = (key->Flags & LLKHF_UP_) != 0;
            LRESULT result;

            if (MonZoomSwallow(&Zoom, tagged, up)) {
                MonZoomKey(&Zoom, tagged, up);
                return 1;
            }
            result = CallNextHookEx(ZoomHook, code, wp, lp);
            if (!result) MonZoomKey(&Zoom, tagged, up);
            return result;
        }
    }
    return CallNextHookEx(ZoomHook, code, wp, lp);
}

static int InjectZoom(void *context, int action, long detents)
{
    MON_INPUT input;

    (void)context;
    if (action == MON_HOOK_INSTALL) {
        ZoomHook = SetZoomHook ? SetZoomHook(WH_KEYBOARD_LL_, ZoomHookProc, ZoomInstance, 0) : NULL;
        return ZoomHook != NULL;
    }
    if (action == MON_HOOK_REMOVE) {
        BOOL ok = UnhookWindowsHookEx(ZoomHook);
        ZoomHook = NULL;
        return ok;
    }
    if (action == MON_CTRL_SAMPLE) return (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    input.Type = 0;                       /* INPUT_MOUSE */
    input.Event.Mouse.X = 0;
    input.Event.Mouse.Y = 0;
    input.Event.Mouse.Data = 0;
    input.Event.Mouse.Flags = 0;
    input.Event.Mouse.Time = 0;
    input.Event.Mouse.ExtraInfo = 0;
    if (action == MON_ZOOM_WHEEL) {
        input.Event.Mouse.Flags = 0x0800;  /* MOUSEEVENTF_WHEEL */
        input.Event.Mouse.Data = (DWORD)(detents * 120);
        input.Event.Mouse.ExtraInfo = MON_ZOOM_TAG;
    } else {
        input.Type = 1;                   /* INPUT_KEYBOARD */
        input.Event.Key.Vk = VK_LCONTROL_;
        input.Event.Key.Scan = 0x1D;
        input.Event.Key.Flags = action == MON_CTRL_UP ? KEYEVENTF_KEYUP : 0;
        input.Event.Key.ExtraInfo = MON_ZOOM_TAG;
    }
    return SendInputFn(1, &input, sizeof(input)) == 1;
}

static BOOL UpdateZoomTimer(HWND wnd)
{
    if (Zoom.Own || Zoom.Hook) return SetTimer(wnd, ZOOM_TIMER_ID, MON_ZOOM_DELAY, NULL) != 0;
    KillTimer(wnd, ZOOM_TIMER_ID);
    return TRUE;
}

static BOOL EndZoom(void)
{
    BOOL released;

    if (InterlockedExchange(&ZoomBusy, 1)) return FALSE;
    if (MonZoomRelease(&Zoom, InjectZoom, NULL, GetTickCount()))
        UpdateZoomTimer(MonWnd);
    released = !Zoom.Own;
    InterlockedExchange(&ZoomBusy, 0);
    return released;
}

static LONG WINAPI CrashFilter(EXCEPTION_POINTERS *E)
{
    (void)E;
    /* This can run on a worker while the window thread is injecting. */
    if (!InterlockedExchange(&ZoomBusy, 1)) {
        if (Zoom.Own) InjectZoom(NULL, MON_CTRL_UP, 0);
        InterlockedExchange(&ZoomBusy, 0);
    }
    AsRestoreCursors(FALSE);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void Arrow(HDC Dc, int Cx, int Cy, int Dx, int Dy)
{
    POINT p[3];

    p[0].x = Cx + Dx * 12; p[0].y = Cy + Dy * 12;
    p[1].x = Cx + Dx * 6 - Dy * 4; p[1].y = Cy + Dy * 6 - Dx * 4;
    p[2].x = Cx + Dx * 6 + Dy * 4; p[2].y = Cy + Dy * 6 + Dx * 4;
    Polygon(Dc, p, 3);
}

static LRESULT CALLBACK MarkProc(HWND Wnd, UINT Msg, WPARAM Wp, LPARAM Lp)
{
    switch (Msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(Wnd, &ps);
        int c = AS_MARK / 2;
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(BLACK_PEN));
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(WHITE_BRUSH));
        Ellipse(dc, 0, 0, AS_MARK, AS_MARK);
        SelectObject(dc, GetStockObject(BLACK_BRUSH));
        Arrow(dc, c, c, 0, -1);
        Arrow(dc, c, c, 0, 1);
        if (AsBoth) {
            Arrow(dc, c, c, -1, 0);
            Arrow(dc, c, c, 1, 0);
        }
        Ellipse(dc, c - 2, c - 2, c + 3, c + 3);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        EndPaint(Wnd, &ps);
        return 0;
    }
    }
    return DefWindowProcA(Wnd, Msg, Wp, Lp);
}


static void PassMiddle(BOOL down)
{
    mouse_event(down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP,
                0, 0, 0, RDCHMON_INJECTED);
}

static void AsEnd(void)
{
    if (!AsActive) return;
    As.EndedAt = GetTickCount();
    As.HasEnded = TRUE;
    AsActive = FALSE;
    if (AsEscapeRegistered) {
        UnregisterHotKey(MonWnd, AS_ESCAPE_ID);
        AsEscapeRegistered = FALSE;
    }
    InterlockedExchange((LONG *)&HookGrab, FALSE);
    KillTimer(MonWnd, AS_TIMER);
    ShowWindow(AsMark, SW_HIDE);
    AsRestoreCursors(FALSE);
    UpdateCapture(TRUE);
}

static BOOL AsOutsideDeadZone(LONG dx, LONG dy)
{
    return dx > AS_DEAD || dx < -AS_DEAD || dy > AS_DEAD || dy < -AS_DEAD;
}

static BOOL AsCanShowMarker(void);

static void AsShowMarker(void)
{
    InvalidateRect(AsMark, NULL, TRUE);
    SetWindowPos(AsMark, HWND_TOPMOST, As.O.x - AS_MARK / 2, As.O.y - AS_MARK / 2,
                 AS_MARK, AS_MARK, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    UpdateWindow(AsMark);
}

static void AsRelease(void)
{
    POINT p;

    As.Held = FALSE;
    As.ReleasedAt = GetTickCount();
    if (As.Dragged || (GetCursorPos(&p) && AsOutsideDeadZone(p.x - As.O.x, p.y - As.O.y)))
        AsEnd();
    else if (As.Source) UpdateCapture(FALSE);
}

/* The marker would take a click meant for the window underneath.  A press that
   was only reported (MON_BUTTON_PASSED) is with Windows already: its release
   must reach the same window, so the marker waits for it. */
static BOOL AsCanShowMarker(void)
{
    return (HookWriters || SetSysCursor == NULL) && !(As.Held && As.Passed);
}

static BOOL AsStart(UINT source, DWORD mode, BOOL passed)
{
    POINT pt;
    HWND w;

    if (!AsMark || !GetCursorPos(&pt)) return FALSE;
    w = WindowFromPoint(pt);
    if (!w) return FALSE;
    As.VTarget = FindTargetDir(w, &As.VBar, TRUE);
    As.HTarget = FindTargetDir(w, &As.HBar, FALSE);
    if (!AsWithTarget(mode, As.VTarget != NULL, As.HTarget != NULL)) return FALSE;
    if (!SetTimer(MonWnd, AS_TIMER, AS_TICK, NULL)) return FALSE;
    As.Source = source;
    As.O = pt;
    As.Wheel = w;
    As.Held = TRUE;
    As.Passed = passed;
    As.Dragged = FALSE;
    As.AccV = As.AccH = 0;
    As.Ticks = 0;
    As.Last = GetTickCount();
    AsBoth = As.HTarget != NULL;
    GetAsyncKeyState(VK_LBUTTON);
    GetAsyncKeyState(VK_RBUTTON);
    GetAsyncKeyState(VK_XBUTTON1_);
    GetAsyncKeyState(VK_XBUTTON2_);
    As.MiddleSeen = source && (GetAsyncKeyState(VK_MBUTTON) & 0x8001);
    AsActive = TRUE;
    /* NT 3.x can miss a polled Esc while another program has focus. */
    if (WinVer < 4)
        AsEscapeRegistered = RegisterHotKey(MonWnd, AS_ESCAPE_ID, 0, VK_ESCAPE);
    InterlockedExchange((LONG *)&HookGrab, TRUE);
    UpdateCapture(FALSE);
    if (AsCanShowMarker()) {
        AsShowMarker();
    }
    AsSetCursor(AsBoth ? 0 : 1);
    return TRUE;
}

static void PostLines(HWND Target, HWND Bar, UINT Msg, LONG N)
{
    LONG i;
    WPARAM code = (WPARAM)(N > 0 ? SB_LINEDOWN : SB_LINEUP);   /* SB_LINERIGHT / SB_LINELEFT have the same values */

    if (N < 0) N = -N;
    for (i = 0; i < N && i < 100; i++) {
        PostMessageA(Target, Msg, code, (LPARAM)Bar);
    }
    PostMessageA(Target, Msg, SB_ENDSCROLL, (LPARAM)Bar);
}

static void AsTick(void)
{
    POINT p;
    LONG dx, dy, vy, vx, n;
    DWORD now = GetTickCount();
    DWORD dt = now - As.Last;
    int k;

    As.Last = now;
    if (dt > 100) dt = 100;
    As.Ticks++;
    if (IsWindowVisible(AsMark)) {
        if (!AsCanShowMarker()) {
            ShowWindow(AsMark, SW_HIDE);
        } else if (As.Ticks % 25 == 0 && WinVer >= 4) {
            /* stay above windows that made themselves topmost meanwhile */
            SetWindowPos(AsMark, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    } else if (As.Passed && !As.Held && AsCanShowMarker()) {
        /* Windows routes a button within a few milliseconds of having it: the
           driver's report can come first, so the delay counts from the last
           time Windows had the button down. */
        if (GetAsyncKeyState(VK_MBUTTON) & 0x8000) As.ReleasedAt = now;
        else if (now - As.ReleasedAt >= AS_MARK_DELAY) AsShowMarker();
    }
    if ((WinVer >= 4 && (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) ||
        (!HookPress && ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) |
                         GetAsyncKeyState(VK_XBUTTON1_) | GetAsyncKeyState(VK_XBUTTON2_)) & 0x8001))) {
        AsEnd();
        return;
    }
    if (As.Held && As.Source) {
        SHORT middle = GetAsyncKeyState(VK_MBUTTON);

        /* The driver can post the press before Windows sees it. */
        if (middle & 0x8001) As.MiddleSeen = TRUE;
        if (As.MiddleSeen && !(middle & 0x8000)) {
            AsRelease();
            if (!AsActive) return;
        }
    }
    if (!IsWindow(As.Wheel)) {
        AsEnd();
        return;
    }
    if (!GetCursorPos(&p)) {
        AsEnd();
        return;
    }
    dx = p.x - As.O.x;
    dy = p.y - As.O.y;
    if (As.Held && AsOutsideDeadZone(dx, dy)) As.Dragged = TRUE;
    if (Zoom.Own) return;
    vy = AsSpeedOf(dy, AsSpeed);
    vx = As.HTarget != NULL ? AsSpeedOf(dx, AsSpeed) : 0;
    /* vertical */
    if (!(Features & MON_VERTICAL)) {
        UINT lines = 3;
        LONG per;
        if (!SystemParametersInfoA(SPI_GETWHEELSCROLLLINES_, 0, &lines, 0) || lines == 0 || lines > 100) {
            lines = 3;
        }
        per = 120 / (LONG)lines;                /* wheel delta of one line */
        if (per < 1) per = 1;
        As.AccV += vy * (LONG)dt * 120 / (LONG)lines;
        n = As.AccV / 1000 / per;
        if (n != 0) {
            As.AccV -= n * per * 1000;
            PostMessageA(As.Wheel, WM_MOUSEWHEEL_, (WPARAM)((DWORD)(WORD)(SHORT)(-n * per) << 16),
                         MAKELPARAM(As.O.x, As.O.y));
        }
    } else if (As.VTarget != NULL) {
        As.AccV += vy * (LONG)dt;
        n = As.AccV / 1000;
        if (n != 0) {
            As.AccV -= n * 1000;
            PostLines(As.VTarget, As.VBar, WM_VSCROLL, n);
        }
    }
    if (vy == 0) As.AccV = 0;
    /* horizontal */
    if (As.HTarget != NULL) {
        As.AccH += vx * (LONG)dt;
        n = As.AccH / 1000;
        if (n != 0) {
            As.AccH -= n * 1000;
            PostLines(As.HTarget, As.HBar, WM_HSCROLL, n);
        }
        if (vx == 0) As.AccH = 0;
    }
    /* the cursor shows the direction */
    if (vx == 0 && vy == 0) {
        k = AsBoth ? 0 : 1;
    } else if (vx == 0) {
        k = vy < 0 ? 3 : 4;
    } else if (vy == 0) {
        k = vx > 0 ? 5 : 6;
    } else {
        k = vy < 0 ? (vx > 0 ? 7 : 8) : (vx > 0 ? 9 : 10);
    }
    AsSetCursor(k);
}


static DWORD PassedMiddle;

static void Button(UINT source, int button, BOOL down, LPARAM mode)
{
    DWORD bit = 1UL << source;

    if (!down) {
        if (button == 2 && (PassedMiddle & bit)) {
            PassedMiddle &= ~bit;
            PassMiddle(FALSE);
        } else if (button == 2 && AsActive && source == As.Source && As.Held) {
            AsRelease();
        }
    } else if (AsActive) {
        /* The hook and a device can both see the middle press at handover. */
        if (button == 2 && As.Held && (!source != !As.Source)) return;
        AsEnd();
    } else if (button >= 3 && XKeysOn && !(mode & MON_BUTTON_GRAB) &&
               (WinVer < 5 ? source != 0 : !source && !(mode & MON_BUTTON_PASSED))) {
        /* Observations have no grab mark, including other downs in this message. */
        if ((mode & MON_BUTTON_PASSED) && As.HasEnded &&
            As.EndedAt - (DWORD)GetMessageTime() <= AS_POST_MAX_AGE) return;
        if (EndZoom()) SendKeys(button == 3 ? &BackKeys : &FwdKeys);
    } else if (!(mode & MON_BUTTON_GRAB) && button == 2) {
        DWORD middle = MiddleMode;
        if (!Closing && SessionActive && middle && !Excluded() &&
            EndZoom() && AsStart(source, middle, source && (mode & MON_BUTTON_PASSED))) return;
        if (mode & MON_BUTTON_PASSED) return;
        PassedMiddle |= bit;
        PassMiddle(TRUE);
        if (source) {
            DEVICE *d = &Devices[source - 1];
            InterlockedExchange((LONG *)&d->Refresh, 1);
            SetEvent(d->Changed);
        }
    }
}

static void ClearButtons(WPARAM wp)
{
    if (PassedMiddle & (1UL << wp)) {
        PassedMiddle &= ~(1UL << wp);
        PassMiddle(FALSE);
    }
    if (AsActive && As.Source == wp) AsEnd();
}

static WORD SyncHookButtons(void)
{
    WORD epoch = (WORD)HookEpoch;

    /* A timer can run across a failed post. Discard any queued press from
       before the loss even if it reaches the window after this cleanup. */
    if (HookButtonEpoch != epoch) {
        HookButtonEpoch = epoch;
        ClearButtons(0);
    }
    return epoch;
}

static BOOL HookWindowStalled(void)
{
    DWORD beat = (DWORD)HookWindowTick;

    if (WindowFresh(beat)) {
        HookStalled = FALSE;
        return FALSE;
    }
    /* A new timer tick ends the old stall even if no press saw a fresh tick. */
    if (!HookStalled || HookStallTick != beat) {
        HookStalled = TRUE;
        HookStallTick = beat;
        InterlockedIncrement((LONG *)&HookEpoch);
    }
    return TRUE;
}

static LRESULT CALLBACK HookProc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        LLMOUSE *m = (LLMOUSE *)lp;
        int b = -1;
        BOOL down = FALSE;
        DWORD bit;
        LPARAM mode = MAKELPARAM(0, (WORD)HookEpoch);

        InterlockedExchange((LONG *)&HookEvent, TRUE);
        switch (wp) {
        case WM_LBUTTONDOWN: down = TRUE; /* fall through */
        case WM_LBUTTONUP: b = 0; break;
        case WM_RBUTTONDOWN: down = TRUE; /* fall through */
        case WM_RBUTTONUP: b = 1; break;
        case WM_MBUTTONDOWN: down = TRUE; /* fall through */
        case WM_MBUTTONUP: b = 2; break;
        case WM_XBUTTONDOWN_: down = TRUE; /* fall through */
        case WM_XBUTTONUP_: b = HIWORD(m->MouseData) == 2 ? 4 : 3; break;
        }
        if (b >= 0 && m->ExtraInfo != RDCHMON_INJECTED) {
            bit = 1UL << b;
            if (down) {
                BOOL grab;

                /* A release may have passed while Windows had no hook. */
                HookSwallow &= ~bit;
                HookObserved &= ~bit;
                if (HookWindowStalled())
                    return CallNextHookEx(Hook, code, wp, lp);
                grab = HookGrab != 0;
                if (HookPress && (grab || (b == 2 && HookMiddle) ||
                                  (b >= 3 && HookXButtons))) {
                    BOOL swallow = HookWriters != 0;

                    if (grab) mode |= MON_BUTTON_GRAB;
                    if (!swallow) mode |= MON_BUTTON_PASSED;
                    if (PostMessageA(MonWnd, WM_MON_BUTTON, 1U << (2 * b), mode)) {
                        if (swallow) {
                            HookSwallow |= bit;
                            return 1;
                        }
                        HookObserved |= bit;
                    }
                }
            } else if ((HookSwallow | HookObserved) & bit) {
                BOOL swallow = (HookSwallow & bit) != 0;

                HookSwallow &= ~bit;
                HookObserved &= ~bit;
                if (!swallow) mode |= MON_BUTTON_PASSED;
                if (!PostMessageA(MonWnd, WM_MON_BUTTON, 2U << (2 * b), mode))
                    InterlockedIncrement((LONG *)&HookEpoch);
                if (swallow) return 1;
            }
        }
    }
    return CallNextHookEx(Hook, code, wp, lp);
}

static DWORD WINAPI HookThread(LPVOID param)
{
    MSG msg;

    PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE);
    Hook = SetMouseHook(WH_MOUSE_LL_, HookProc, (HINSTANCE)param, 0);
    InterlockedExchange((LONG *)&HookInstalled, Hook != NULL);
    while (MsgWaitForMultipleObjects(1, &Stop, FALSE, INFINITE, QS_ALLINPUT) ==
           WAIT_OBJECT_0 + 1) {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_MON_REHOOK) {
                /* Keep suppressed presses paired across the replacement. */
                InterlockedIncrement((LONG *)&HookEpoch);
                HookObserved = 0;
                if (Hook) UnhookWindowsHookEx(Hook);
                Hook = SetMouseHook(WH_MOUSE_LL_, HookProc, (HINSTANCE)param, 0);
                InterlockedExchange((LONG *)&HookInstalled, Hook != NULL);
            } else {
                DispatchMessageA(&msg);
            }
        }
    }
    if (Hook) UnhookWindowsHookEx(Hook);
    Hook = NULL;
    InterlockedExchange((LONG *)&HookInstalled, FALSE);
    return 0;
}

static void JoinMouseHook(void)
{
    MSG msg;

    if (!HookThreadHandle) return;
    /* The hook chain can send to this window while it unwinds. */
    while (MsgWaitForMultipleObjects(1, &HookThreadHandle, FALSE, INFINITE,
                                     QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
        PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE);
    CloseHandle(HookThreadHandle);
}

static void PollMouseHook(DWORD now)
{
    POINT p;

    SyncHookButtons();
    if (!HookTid) return;
    if (GetCursorPos(&p)) {
        if (HookPositionValid && (p.x != HookPosition.x || p.y != HookPosition.y))
            HookMoved = TRUE;
        HookPosition = p;
        HookPositionValid = TRUE;
    } else {
        HookPositionValid = FALSE;
    }
    if (InterlockedExchange((LONG *)&HookEvent, FALSE)) {
        HookLastEvent = now;
        HookMoved = FALSE;
    }
    if (now - HookLastEvent >= MON_POLL_MS && (!HookInstalled || HookMoved) &&
        PostThreadMessageA(HookTid, WM_MON_REHOOK, 0, 0)) {
        HookLastEvent = now;
        HookMoved = FALSE;
    }
}

static LRESULT CALLBACK MonProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int button;
    UINT source;
    DWORD now;

    if (msg == WM_NCCREATE && ((CREATESTRUCTA *)lp)->lpCreateParams)
        SetWindowLongA(wnd, GWL_USERDATA, 1);
    if (GetWindowLongA(wnd, GWL_USERDATA)) return MarkProc(wnd, msg, wp, lp);
#ifdef MON_STATUS_PROGRAM
    if (mon_tray_message(msg, wp, lp)) return 0;
#endif
    switch (msg) {
    case WM_MON_WHEEL:
        if (EndZoom()) ChannelScroll((LONG)lp, wp != 0);
        return 0;
    case WM_MON_ZOOM:
        if (!Closing && ZoomAvailable && SessionActive && !InterlockedExchange(&ZoomBusy, 1)) {
            BOOL timerFailed = FALSE;

            if (MonZoomDetent(&Zoom, InjectZoom, NULL, (LONG)lp, GetTickCount())) {
                ZoomSource = wp;
                timerFailed = !UpdateZoomTimer(wnd);
            }
            InterlockedExchange(&ZoomBusy, 0);
            if (timerFailed) EndZoom();
        }
        return 0;
    case WM_MON_CAPTURE_LOST:
    case WM_MON_DEVICE_LOST:
        if (wp == 0 || wp > (sizeof(Devices) / sizeof(Devices[0]))) return 0;
        ClearButtons(wp);
        if (msg == WM_MON_CAPTURE_LOST) return 0;
        if (ZoomSource == wp) EndZoom();
        return 0;
    case WM_WTSSESSION_CHANGE_:
#ifdef MON_STATUS_PROGRAM
        mon_serial_session_change((unsigned)wp);
#endif
        if (wp == 1 || wp == 3 || wp == 8) SessionActive = TRUE;  /* connect (console, remote) or unlock */
        if (wp == 2 || wp == 6 || wp == 7) {            /* disconnect, logoff or lock */
            SessionActive = FALSE;
            EndZoom();
            AsEnd();
        }
        return 0;
    case WM_MON_BUTTON:
        source = (UINT)lp & 0xff;
        if (source > (sizeof(Devices) / sizeof(Devices[0]))) return 0;
        if (!source && HIWORD(lp) != SyncHookButtons()) return 0;
        for (button = 0; button < 5; button++) {
            if (wp & (1U << (2 * button)))
                Button(source, button, TRUE, lp);
            if (wp & (2U << (2 * button)))
                Button(source, button, FALSE, lp);
        }
        return 0;
    case WM_HOTKEY:
        if (wp == AS_ESCAPE_ID && AsEscapeRegistered) AsEnd();
        return 0;
    case WM_TIMER:
        if (wp == ZOOM_TIMER_ID && !InterlockedExchange(&ZoomBusy, 1)) {
            if (MonZoomExpire(&Zoom, InjectZoom, NULL, GetTickCount()))
                UpdateZoomTimer(wnd);
            InterlockedExchange(&ZoomBusy, 0);
        }
        if (Closing && (wp == ZOOM_TIMER_ID || wp == MON_TIMER_ID) &&
            (!Zoom.Own || GetTickCount() - CloseStarted >= MON_CLOSE_MS)
#ifdef MON_STATUS_PROGRAM
            && !mon_tray_pending()
#endif
            ) {
            PostQuitMessage(0);
            return 0;
        }
        if (wp == AS_TIMER && AsActive) AsTick();
        if (wp == MON_TIMER_ID) {
            unsigned i;

            now = GetTickCount();
#ifdef MON_STATUS_PROGRAM
            mon_tray_tick();
#endif
            if (now - SettingsPoll >= MON_POLL_MS) {
#ifdef MON_STATUS_PROGRAM
                if (!SessionNotifications && WinVer >= 5) SessionSetup();
#endif
                ReadSettings(TRUE);
                SettingsPoll = now;
                StartMissingDevices();
            } else {
                ReadSettings(FALSE);
            }
            if (AsActive && !AsWithTarget(MiddleMode,
                                          As.VTarget != NULL, As.HTarget != NULL)) AsEnd();
            InterlockedExchange((LONG *)&HookMiddle, MiddleMode && !Excluded());
            InterlockedExchange((LONG *)&HookXButtons, WinVer >= 5 && XKeysOn);
            PollMouseHook(now);
            if (UpdateCapture(FALSE)) AllowHookPresses();
            InterlockedExchange((LONG *)&HookWindowTick, now);
            for (i = 0; i < sizeof(Devices) / sizeof(Devices[0]); i++) {
                DEVICE *d = &Devices[i];

                if (InterlockedExchange((LONG *)&d->WakeOnTick, FALSE)) SetEvent(d->Changed);
            }
        }
        return 0;
#ifdef MON_STATUS_PROGRAM
    case WM_SETTINGCHANGE:
        ReadSettings(TRUE);
        return 0;
#endif
    case WM_CLOSE:
        if (Closing) return 0;
        Closing = TRUE;
        CloseStarted = GetTickCount();
        AsEnd();
#ifdef MON_STATUS_PROGRAM
        SetEvent(Stop);
        if (EndZoom() && !mon_tray_pending()) PostQuitMessage(0);
#else
        if (EndZoom()) PostQuitMessage(0);
#endif
        return 0;
    case WM_ENDSESSION:
        EndZoom();
        if (!wp) return 0;
        AsEnd();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static void GetVersionFeatures(void)
{
    OSVERSIONINFOA ver;
    DWORD packed = GetVersion(), sp = 0;
    VERSION_FN getVersionEx = NULL;
    const char *s;

    ver.dwPlatformId = 0;
    ver.dwOSVersionInfoSize = sizeof(ver);
    if (LOBYTE(LOWORD(packed)) >= 4 || HIBYTE(LOWORD(packed)) >= 50)
        getVersionEx = (VERSION_FN)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                  "GetVersionExA");
    if (!getVersionEx || !getVersionEx(&ver)) {
        ver.dwMajorVersion = LOBYTE(LOWORD(packed));
        ver.dwMinorVersion = HIBYTE(LOWORD(packed));
        ver.szCSDVersion[0] = 0;
    }
    s = ver.szCSDVersion;
    while (*s && (*s < '0' || *s > '9')) s++;
    while (*s >= '0' && *s <= '9') sp = sp * 10 + *s++ - '0';
#ifdef MON_STATUS_PROGRAM
    MonVersion = ver;
#endif
    WinVer = ver.dwMajorVersion;
    Features = MonFeatures(WinVer, ver.dwMinorVersion, sp);
    if (WinVer >= 6 || (WinVer == 5 && ver.dwMinorVersion >= 1)) {
        BOOL wow = FALSE;
        WOW64_FN isWow = (WOW64_FN)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                  "IsWow64Process");
        if (isWow && isWow(GetCurrentProcess(), &wow) && wow)
            Machine.View = 0x0100; /* KEY_WOW64_64KEY: use the machine's native view */
    }
    if (WinVer >= 4 || (WinVer == 3 && ver.dwMinorVersion >= 51))
        RegNotify = (NOTIFY_FN)GetProcAddress(GetModuleHandleA("advapi32.dll"),
                                              "RegNotifyChangeKeyValue");
}

static BOOL ExitArgument(void)
{
    const char *p = GetCommandLineA();
    BOOL quoted = FALSE;
    while (*p && (quoted || (*p != ' ' && *p != '\t'))) {
        if (*p == '"') quoted = !quoted;
        p++;
    }
    while (*p == ' ' || *p == '\t') p++;
    if (*p++ != '/' || (*p != 'e' && *p != 'E')) return FALSE;
    p++;
    if (*p != 'x' && *p != 'X') return FALSE;
    p++;
    if (*p != 'i' && *p != 'I') return FALSE;
    p++;
    if (*p != 't' && *p != 'T') return FALSE;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    return *p == 0;
}

static BOOL RegisterMonClass(HINSTANCE inst)
{
    WNDCLASSA wc;
    wc.style = 0;
    wc.lpfnWndProc = MonProc;
    wc.cbClsExtra = 0;
    wc.cbWndExtra = RDCHMON_WINDOW_EXTRA;
    wc.hInstance = inst;
    wc.hIcon = NULL;
    wc.hCursor = NULL;
    wc.hbrBackground = NULL;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = MON_CLASS;
    return RegisterClassA(&wc) != 0;
}

#ifdef MON_STATUS_PROGRAM
static void SessionSetup(void)
{
    WTS_REGISTER_FN reg;

    if (!WtsApi) WtsApi = LoadLibraryA("wtsapi32.dll");
    if (!WtsApi) return;
    reg = (WTS_REGISTER_FN)GetProcAddress(WtsApi, "WTSRegisterSessionNotification");
    WtsUnregister = (WTS_UNREGISTER_FN)GetProcAddress(WtsApi, "WTSUnRegisterSessionNotification");
    if (reg && WtsUnregister && reg(MonWnd, 0)) {
        SessionNotifications = TRUE;
        ZoomAvailable = ZoomPrerequisites;
        mon_serial_notifications();
    }
}
#endif

static void ZoomSetup(HMODULE user, HINSTANCE inst)
{
#ifndef MON_STATUS_PROGRAM
    WTS_REGISTER_FN reg;
#endif

    SendInputFn = (SEND_INPUT_FN)GetProcAddress(user, "SendInput");
#ifndef MON_STATUS_PROGRAM
    if (!SendInputFn) return;
#endif
    SetZoomHook = (HOOK_FN)GetProcAddress(user, "SetWindowsHookExA");
    ZoomInstance = inst;
#ifdef MON_STATUS_PROGRAM
    ZoomPrerequisites = SendInputFn && InjectZoom(NULL, MON_HOOK_INSTALL, 0) &&
                        InjectZoom(NULL, MON_HOOK_REMOVE, 0);
    if (WinVer >= 5) SessionSetup();
#else
    if (!InjectZoom(NULL, MON_HOOK_INSTALL, 0) ||
        !InjectZoom(NULL, MON_HOOK_REMOVE, 0)) return;
    WtsApi = LoadLibraryA("wtsapi32.dll");
    if (!WtsApi) return;
    reg = (WTS_REGISTER_FN)GetProcAddress(WtsApi, "WTSRegisterSessionNotification");
    WtsUnregister = (WTS_UNREGISTER_FN)GetProcAddress(WtsApi, "WTSUnRegisterSessionNotification");
    if (reg && WtsUnregister) ZoomAvailable = reg(MonWnd, 0); /* this session */
#endif
}

static void MouseSetup(HINSTANCE inst)
{
    static const WORD cursors[AS_NCUR] = {
        32646, 32645, 32645, 32645, 32645, 32644, 32644, 32643, 32642, 32642, 32643
    };
    HMODULE user = GetModuleHandleA("user32.dll");
    unsigned i;

    AsMark = CreateWindowExA(WS_EX_TOPMOST | (WinVer >= 4 ? WS_EX_TOOLWINDOW_ : 0),
                             MON_CLASS, "", WS_POPUP, 0, 0, AS_MARK, AS_MARK,
                             NULL, NULL, inst, (LPVOID)1);
    if (WinVer >= 4) {
        SWR_FN setRegion = (SWR_FN)GetProcAddress(user, "SetWindowRgn");
        if (AsMark && setRegion) {
            HRGN region = CreateEllipticRgn(0, 0, AS_MARK + 1, AS_MARK + 1);
            if (region && !setRegion(AsMark, region, FALSE)) DeleteObject(region);
        }
        GetFocusInfo = (FOCUS_FN)GetProcAddress(user, "GetGUIThreadInfo");
        if (WinVer >= 6) {
            GetImage = (IMAGE_FN)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                               "QueryFullProcessImageNameA");
        }
        Psapi = LoadLibraryA("psapi.dll");
        if (Psapi) GetModuleName = (MODULE_NAME_FN)GetProcAddress(Psapi, "GetModuleFileNameExA");
    }
    SetSysCursor = (SSC_FN)GetProcAddress(user, "SetSystemCursor");
    for (i = 0; i < AS_NCUR; i++) AsCur[i] = LoadCursorA(NULL, MAKEINTRESOURCEA(cursors[i]));
    for (i = 0; i < 3; i++) {
        HCURSOR cursor = LoadCursorA(NULL, MAKEINTRESOURCEA(SysCurId[i]));
        if (cursor) SavedCur[i] = (HCURSOR)CopyIcon((HICON)cursor);
    }
    ZoomSetup(user, inst);
    SetUnhandledExceptionFilter(CrashFilter);
    InterlockedExchange((LONG *)&HookMiddle, MiddleMode && !Excluded());
    InterlockedExchange((LONG *)&HookWindowTick, GetTickCount());
    if (Features & MON_HOOK) {
        SetMouseHook = (HOOK_FN)GetProcAddress(user, "SetWindowsHookExA");
        if (SetMouseHook) {
            HookLastEvent = (DWORD)HookWindowTick;
            HookThreadHandle = CreateThread(NULL, 0, HookThread, inst, 0, &HookTid);
            if (!HookThreadHandle) HookTid = 0;
        }
    }
}

void __stdcall RdcMonEntry(void)
{
    HINSTANCE inst = GetModuleHandleA(NULL);
    HANDLE mutex;
    unsigned i;
    MSG msg;
    BOOL owed = FALSE;

    if (ExitArgument()) {
        HWND wnd = FindWindowA(MON_CLASS, MON_CLASS);
        DWORD start = GetTickCount();

        if (wnd) {
            while (!PostMessageA(wnd, WM_CLOSE, 0, 0)) {
                if (GetTickCount() - start >= 5000) ExitProcess(1);
                Sleep(100);
                if (GetTickCount() - start > 5000) ExitProcess(1);
            }
        }
        ExitProcess(0);
    }
    mutex = CreateMutexA(NULL, FALSE, MON_CLASS);
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
#ifdef MON_STATUS_PROGRAM
        if (mutex && mon_status_argument()) {
            HWND wnd = FindWindowA(MON_CLASS, MON_CLASS);
            UINT message = RegisterWindowMessageA("RdcHidMonShowStatus");
            if (wnd && message) PostMessageA(wnd, message, 0, 0);
        }
#endif
        if (mutex) CloseHandle(mutex);
        ExitProcess(0);
    }
    GetVersionFeatures();
    if (RegisterMonClass(inst))
        MonWnd = CreateWindowExA(0, MON_CLASS, MON_CLASS, WS_POPUP,
                                0, 0, 0, 0, NULL, NULL, inst, NULL);
    Stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (MonWnd && Stop) {
        if (RegNotify) {
            User.Event = CreateEventA(NULL, TRUE, FALSE, NULL);
            Machine.Event = CreateEventA(NULL, TRUE, FALSE, NULL);
        }
        ReadSettings(TRUE);
        MouseSetup(inst);
        StartMissingDevices();
#ifdef MON_STATUS_PROGRAM
        mon_serial_start(Stop, &MonVersion);
        mon_tray_start(MonWnd, inst, WinVer, MonVersion.dwMinorVersion, mon_status_argument(), Stop);
        mon_tray_key(ReadDword(User.Key, RDC_SET_QuickSaveKey, RDC_SET_QuickSaveKey_DEFAULT));
        mon_sound_start(Stop, 0, 0);
#endif
        SettingsPoll = GetTickCount();
        UpdateCapture(FALSE);
        if (SetTimer(MonWnd, MON_TIMER_ID, 100, NULL)) {
            while (GetMessageA(&msg, NULL, 0, 0) > 0) DispatchMessageA(&msg);
        }
        EndZoom();
        /* No later retry will come: send an owed break once more. Without a
           hook, an accepted injection is all the evidence there is. */
        if (Zoom.Own && InjectZoom(NULL, MON_CTRL_UP, 0) && !Zoom.Hook) Zoom.Own = 0;
        owed = Zoom.Own != 0;
        if (ZoomAvailable
#ifdef MON_STATUS_PROGRAM
            || SessionNotifications
#endif
            ) WtsUnregister(MonWnd);
        if (WtsApi) FreeLibrary(WtsApi);
        AsEnd();
        SetEvent(Stop);
#ifdef MON_STATUS_PROGRAM
        /* It looks at the serial screen: it goes first. */
        mon_sound_end();
        mon_serial_stop();
        mon_tray_stop();
#endif
        JoinMouseHook();
        if (PassedMiddle) PassMiddle(FALSE);
        /* Setup reads the mark as the release acknowledgement and may end
           a slow teardown after it (rdchmonstop.h). */
        if (!owed) SetWindowLongA(MonWnd, RDCHMON_MARK_INDEX, RDCHMON_RELEASED_MARK);
        if (TimerOn) EndPeriod(1);
        if (Winmm) FreeLibrary(Winmm);
        if (Psapi) FreeLibrary(Psapi);
        if (User.Key) RegCloseKey(User.Key);
        if (Machine.Key) RegCloseKey(Machine.Key);
        if (User.Event) CloseHandle(User.Event);
        if (Machine.Event) CloseHandle(Machine.Event);
        for (i = 0; i < 3; i++) if (SavedCur[i]) DestroyIcon((HICON)SavedCur[i]);
        for (i = 0; i < sizeof(Devices) / sizeof(Devices[0]); i++) {
            DEVICE *d = &Devices[i];
            if (d->Thread) {
                WaitForSingleObject(d->Thread, INFINITE);
                CloseHandle(d->Thread);
                CloseDeviceEvents(d);
            }
        }
    }
    if (AsMark) DestroyWindow(AsMark);
    if (MonWnd) DestroyWindow(MonWnd);
    if (Stop) CloseHandle(Stop);
    CloseHandle(mutex);
    ExitProcess(owed ? RDCHMON_EXIT_INPUT_OWED : RDCHMON_EXIT_RELEASED);
}
