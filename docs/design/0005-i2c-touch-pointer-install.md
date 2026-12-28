# 0005: I2C touch pointer installation on Windows 98 and Me

Status: Accepted

PLATMOU.DRV is required for I2C touch on Windows 98 and Me. PLAT.VXD
can read I2C reports before a pointer client is present, but its
mouse queue needs the callback that PLATMOU.DRV registers. The client
looks up the PLAT VxD and registers before it chooses how to handle
PS/2 input. PS/2 devnode ownership is separate from that registration.

Use the existing Setup and two Have Disk installs. PLATINST runs on
Windows 95, 98 and Me. With PS/2 setup enabled, it exports the old PS/2
settings from the running Windows installation and selects PLATMOU.DRV
in SYSTEM.INI. It also stages the driver files and INFs and configures
WIN4G.VXD and PLAT.VXD to load at startup. PLATMOU.INF binds the supported
PS/2 mouse node to PLAT.VXD and selects the mouse driver and enhanced-mode
mouse settings. PLATDEV.INF binds only the I2C controller in this procedure.
Adding mouse INI edits to the controller INF would leave the separate
mouse devnode on its old driver. The two existing INFs cover both bindings.

Run the move builds, platform pin check and 9x host gates. On Windows 98 SE
and Me, stage the mouse INF's file copies and INI and driver-key values
on the overlay's existing PS/2 mouse. The QEMU mouse already has IRQ 12.
In the gesture boot, record both SYSTEM.INI mouse values and the mouse
devnode's DevLoader before starting the wheel helper and checking the
Windows pointer and wheel events. See the
[test record](../testing/i2c-touch-pointer-install.md).

## Wheel routing and first-touch event order

On Windows 98 and Me, PLATWHL calls USER32 mouse_event with
MOUSEEVENTF_WHEEL through the Win16 generic thunk. The Windows 98
DDK MOUSE sample (src/mouse/mousedrv/MOUSE.ASM, Enable) describes
the driver callback but supplies no wheel flag for that callback.
The Platform SDK's Generic Thunk reference describes LoadLibraryEx32W,
GetProcAddress32W, CallProc32W and FreeLibrary32W. The Windows 98 DDK
WINUSER.H declares mouse_event, MOUSEEVENTF_WHEEL, WHEEL_DELTA and
GetGUIThreadInfo. WM_MOUSEWHEEL goes to the focus window, with the
modifier state supplied by USER. The gesture engine and VKD provide
Ctrl and the existing ZoomCtrlHold interval for pinch. USER samples
Ctrl when the helper injects the notch. Delivery delayed past Ctrl
release can lose the pinch modifier.

Before each vertical notch, PLATWHL queries the foreground input
queue's focus with GetGUIThreadInfo. Pass its full Win32 HWND to
USER32 GetWindowThreadProcessId and read the process ID from the
output DWORD. The return value is the thread ID. KERNEL32
GetProcessVersion reports the executable's expected Windows version.
Select one signed WHEEL_DELTA when that version is 4.0 or later.
Use the existing cursor-based WM_VSCROLL route on older Windows,
for older expected process versions (including Win16 programs),
or when the native path or any part of the query is unavailable.
The expected version is a pre-dispatch proxy for wheel support.
A program that ignores the native message gets no scroll fallback.
Lines applies to the scroll fallback, and Invert applies to both
routes. Tilt continues to use the horizontal scroll route.

When PLATMOU receives motion and a button transition together, it
calls USER first with motion and then with just the transition. This
applies to relative and absolute motion. Windows can otherwise enqueue
the button at the old pointer position. Events containing only motion
or only a button transition still take one call.

Run the host gate for wheel routing and callback order, including a
failed process query and expected versions 3.10, 4.0, 4.10 and 5.0.
Run the DOS and Windows move builds. On Windows 98 SE and Me, check that a first tap
moves before pressing, that scrolling yields signed WM_MOUSEWHEEL
notches, and that pinch yields WM_MOUSEWHEEL with MK_CONTROL. Check
that a Win16 scroll target receives the legacy messages.
