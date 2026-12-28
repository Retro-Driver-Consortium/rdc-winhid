<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHMON.EXE

RDCHMON runs in the background on NT 3.1 through Windows 7. It opens
the RDC PS/2, SMBus and HID over I2C control devices and serves each
available device. It stays running if none are available at startup.
Every five seconds it tries to open any device it has yet to
start serving. If a device request fails, the helper closes
the handle and retries the device. A second copy exits if one is running.
During autoscroll it shows an origin mark at the pointer. Move away from
the mark to scroll and click or press Esc to stop. If you hold the middle
button and drag, releasing it stops the scroll.

On Windows 2000 through 7, RDCHMON shows a message, the first one
within about one and a half minutes after the logon when Windows could not start the driver of a USB
touch pad, touch screen or game pad: "Windows could not start the RDC
WinHID driver for this device. Run Setup again. If the device still does
not work, remove RDC WinHID: the device then goes back to Windows." The
device's name, or else its instance ID, follows, then the question "Give this device back to
Windows now?" Yes starts Setup, which asks once more before it changes
anything. The message appears once in a logon for each device.

A PC that can only be operated by its touch screen cannot be logged on if the
screen's driver does not start; connect a keyboard or mouse to restore it.

| Windows version | Vertical wheel | Horizontal wheel | Autoscroll input | 1 ms timer |
|---|---|---|---|---|
| NT 3.1, 3.5, 3.51 and NT 4.0 before SP3 | Helper sends `WM_VSCROLL` | Helper sends `WM_HSCROLL` | RDC button capture | When enabled |
| NT 4.0 SP3, 2000 and XP | Windows | Helper sends `WM_HSCROLL` | Low-level mouse hook, with RDC button capture as a fallback | When enabled |
| Vista and 7 | Windows | Windows | Low-level mouse hook, with RDC button capture as a fallback | Windows timer |

Autoscroll uses `WM_HSCROLL` for horizontal lines. It uses
`WM_VSCROLL` for vertical lines through NT 4.0 SP2 and
`WM_MOUSEWHEEL` from NT 4.0 SP3.
On NT 3.x and 4.0, enabling `XButtons` makes buttons 4 and 5
on RDC mice send the configured back and forward shortcuts.
On Windows 2000 through 7, `XButtons` 1 applies to every
mouse and requires the helper to have a working mouse hook and write
access to a driver control device.

On Vista and 7, User Interface Privilege Isolation prevents the helper
from sending scroll messages or keys to programs run as administrator.
Autoscroll and the back and forward shortcuts have no effect over their
windows.

Enable TouchpadPinch on a PS/2 pad to zoom through RDCHMON on XP
through 7 while it is running. This route requires SendInput,
session notifications and a low-level keyboard hook. It is unavailable on
Windows 2000. RDCHMON sends wheel input with Ctrl and releases Ctrl it
pressed after 150 ms without a zoom detent or when it loses the input
channel or session. If you already hold Ctrl, RDCHMON sends the wheel
alone. If you press Left Ctrl during the pinch, it stays down
until you release it. In Vista and 7, RDCHMON must run elevated to zoom in
an elevated window.

Only the active console session can own the driver channel on XP
through 7. Windows 2000 uses session 0. On NT 4.0 Terminal Server
Edition the first handle to use the channel owns it until cleanup.

With read-only access to the driver's capture, RDCHMON can
still start middle-click autoscroll. Without the mouse hook,
the click that starts autoscroll always reaches the application.
On Windows Vista and 7 with User Account Control on, the middle click
that starts autoscroll and the click that stops it also reach the
program. The autoscroll cursor then has no round marker, and a click at
the starting point reaches the program too. The same happens wherever
the status program has read-only
access to the driver. On NT 3.x with read-only access, end autoscroll
with the middle button or Esc.

## Settings

Use `REG_DWORD` values unless the table specifies a different type.
The helper rereads settings when notified of changes. On systems
without notification, it checks every five seconds.

| Value | Where | Default | Meaning |
|---|---|---|---|
| `WheelLines` | `HKCU\Software\RDC\WinHid` | 3 | Lines per detent for the helper's scroll-bar wheel messages, clamped to 1 through 50. |
| `WheelTarget` | Same user key | 0 | 0 starts the helper's wheel target search at the window under the pointer. 1 starts at the focus window, with the foreground window as a fallback. |
| `MiddleButton` | Same user key | 1 | 0 always gives a middle click. 1 starts autoscroll everywhere. 2 starts autoscroll where the window under the pointer has a scroll bar and gives a middle click elsewhere. |
| `XButtons` | Same user key | 1 on NT 3.x and 4.0, 0 on 2000 and later | 1 enables the back and forward shortcuts. 0 disables the helper's shortcuts. |
| `BackKeys` | Same user key | `Alt+Left` | Shortcut for button 4. Use `REG_SZ` with up to four keys joined by `+`. An empty value sends no keys. |
| `ForwardKeys` | Same user key | `Alt+Right` | Shortcut for button 5, in the same format as `BackKeys`. |
| `AutoScrollSpeed` | Same user key | 100 | Autoscroll speed as a percentage, clamped to 10 through 1000. |
| `NoAutoScroll` | Same user key | Empty | `REG_SZ` with executable names separated by `;`. A foreground match leaves the middle button alone. Matching ignores case and paths. You can omit the `.exe` suffix. The rule is skipped on NT 3.x and whenever the foreground executable cannot be read. |
| `HelperTimer` | `HKLM\Software\RDC\WinHid` | 1 | 1 requests a 1 ms timer before Vista while the helper runs. 0 leaves the timer resolution alone. |

## Quick save

Choose **Quick save (report + snapshot)** from the tray or Device status
menu. The menu item is grey while the save runs. The per-user DWORD
`QuickSaveKey` selects Off (0), Ctrl+Alt+F12 (1), Ctrl+Shift+F12 (2),
Ctrl+Alt+F10 (3), or Ctrl+Alt+F9 (4).

The save goes to `Reports` next to the program or, when that location
cannot be written, to `RDC WinHID Reports` in Documents. This fallback
applies to a typical unelevated installation on Vista or 7. The worker ends
the save after ten minutes or when Setup asks RDCHMON to exit.

A save started from the menu or by its key ends with a notice at the status
icon, and no window opens: `Saved to <folder>. Click to open the folder.`
A save that fails says `The files could not be saved.` Click the
notice to open that save's folder. Windows 2000 reports no click on its
balloons, so the sentence is left out there.

The notice is a balloon on Windows 2000, XP, Vista, 7 and Me. On Windows 95,
98 and NT 4.0, when the icon is hidden or not there, when balloon tips are
switched off (EnableBalloonTips), and when a path is too long
for a balloon, RDCHMON shows its own window in the tray corner; it takes no
focus and closes after 15 seconds. Windows NT 3.x has no tray: there the
status window shows the text.

## Start at logon

Setup installs the logon entry. To start the helper manually, run
`RDCHMON.EXE` from your logon session. To use it without Setup, put it in
a permanent directory and create the appropriate startup entry.

- On NT 3.x and 4.0, add a program item or shortcut for `RDCHMON.EXE`
  to the Startup group.
- On Windows 2000 through 7, create a `REG_SZ` value named `RdcHidMon`
  in `HKLM\Software\Microsoft\Windows\CurrentVersion\Run`. Set it to
  the full executable path, enclosed in quotes if it contains spaces.

Run `RDCHMON.EXE /exit` to stop the copy in the current logon session.
