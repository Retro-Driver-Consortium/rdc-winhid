<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Device status

On Windows 95, 98, Me, NT 4.0 and 2000 to 7 the status icon is shown from
the first start of Windows. To switch it off, untick **Show the status icon
when Windows starts** in RDC WinHID Settings or in the icon's menu.

The icon shows the device used last: touch pad, TrackPoint, touch screen or
pen. While one is in use its picture is filled green: the pad's surface or the
screen's face, or the whole background for the TrackPoint and the pen. When it
is let go the white picture returns. With two in use at once the one that
started last is shown. Other pictures show that no touch device is there, that
it is not ready, that the pad is disabled or that there is an error.

Run RDCHMON /STATUS in the current Windows logon session to show Device status.
Where the shell has no tray, a window titled RDC WinHID Monitor and the version shows it.
Exit in the status menu hides the view for the session. On NT, the
serial reader and other RDCHMON functions continue while the view is hidden.

| Setting | Default | Range | Meaning |
|---|---|---|---|
| `ShowStatus` | 1 | 0..1 | A DWORD under HKCU\Software\RDC\WinHid: 0 hides the icon. Windows NT 3.x has no tray: there the default is 0, and 1 opens the window at logon. |
| `QuickSaveKey` | 0 | 0..4 | Choose the key in the Settings window. The selection is stored as a DWORD under HKCU\Software\RDC\WinHid. 0 is Off, 1 is Ctrl+Alt+F12, 2 is Ctrl+Shift+F12, 3 is Ctrl+Alt+F10, and 4 is Ctrl+Alt+F9. |
| `TouchSound` | 0 | 0..1 | 1 makes a sound when a finger or pen touches a touch screen. This and the values below are DWORDs under HKCU\Software\RDC\WinHid, set on the Sound page of RDC WinHID Settings. |
| `TouchSoundLift` | 0 | 0..1 | 1 makes the sound when it is lifted. |
| `TouchSoundKind` | 0 | 0..5 | 0 is a short beep, 1 to 5 are the sounds of Windows: Default sound, Asterisk, Exclamation, Question, Critical stop. |
| `TouchSoundPitch` | 1000 | 37..10000 | The beep's pitch in Hz. Windows 95, 98 and Me have one tone. |
| `TouchSoundLength` | 50 | 10..1000 | The beep's length in ms. |

The sound is for touch screens and pens, not for touch pads. The status
program looks for touches 20 times a second while the sound is on, and
several touches between two looks make one sound. It stays in memory for the
sound when the icon is hidden.

Calibrate opens the calibration client. Needs calibration in the tray
means that a device requires a fit and has no usable fit. Diagnostics
opens the report save dialog.

Choose **Quick save (report + snapshot)** to run a save in the background.
The menu item is grey while a save runs. Files go into a new folder inside
`Reports` next to the program, or inside `RDC WinHID Reports` in Documents
when the program folder cannot be written, as with a typical unelevated
installation on Vista or 7.

A save started from the menu or the key ends with a notice at the status icon,
also when the icon is hidden, and no window opens. A successful save shows
`Saved to <folder>. Click to open the folder.` A failed
save shows `The files could not be saved.` Windows NT 3.x, which has no
tray, shows the result in the status window. If the shortcut is already taken,
the status window shows `Another program uses this key. Choose another in Settings.`
once for that registration attempt.

## Serial touch on Windows 2000 through 7

Setup cannot detect a serial touch screen. In the Setup window select
**Serial touch screen** and the port, or name the port when you run
Setup from the nt-x86 or nt-x64 folder:

    SETUP.EXE /SERIAL=COMn[,baud][,controller]

for example `SETUP.EXE /SERIAL=COM2,elo`. The controller can be left
out or given as `auto`: it is then found at the first touch, and a saved
calibration applies from the next touch. Setup checks that Windows has
the port and that no debugger and no serial mouse uses it. Restart,
log on as an administrator and choose **Calibrate touch screen** in the
RDC WinHID group of the Start menu. The screen gives no pointer before
it is calibrated. To change the port, run Setup again with the new one.
`SETUP.EXE /NOSERIAL` withdraws Setup's serial selection; an earlier
or hand-edited `SerialTouch` value stays and can still use the port. Removal keeps the saved
settings and calibration; removing with `SETUP.EXE /UNINSTALL /PURGE`
instead removes the settings Setup wrote that you have not changed, and keeps a calibration
made before this Setup.

The active console session's RDCHMON reads SerialTouch from
HKLM\Software\RDC\WinHid\Serial\Parameters in the native registry view.
An absent or empty value disables the reader. A selection takes the form
COM2 [baud] [controller]. The controller is auto (also when left out), elo,
mtouch, penmount, egalax, elo6b, elo4b, elo3b, penmount6000 or
penmount3000. The default
baud is 38400 for penmount3000, 19200 for penmount and penmount6000, and
9600 for the other controllers. The port must be available for exclusive access.

The configuration client verifies an unverified stream before capture.
Touch and move on the screen when prompted. The client saves the result
in the installed binding's Calibration subkey. Ordinary delivery
requires a verified stream and an applicable fit.

Set TouchEnable to 0 under HKLM\Software\RDC\WinHid to disable ordinary
serial touch input while keeping calibration available. The serial reader
uses the applicable Touch settings in that same key. See
[NT settings](nt-settings.md) for their defaults and ranges. The calibrated
transform controls placement on the primary display. Serial touch always
uses translated input.

If the port fails, Device status shows a fault. Ordinary delivery retries
every two seconds for up to one minute. After that, change the serial
selection or log off and back on to start another retry window.

Serial touch is unavailable at the logon screen. On Vista and 7, the
ordinary agent cannot send touch input to elevated windows.
