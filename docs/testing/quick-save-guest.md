<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Quick save worker: guest readings on Windows 95, 98 SE and Me

Single emulator readings of the quick-save slice, one per leg. Each leg
used the images built from this slice's final source. The SHA-256
values are RDCHCF32.EXE d8ed9e83..., 9x RDCHMON.EXE 3385cb6d...,
RDCHID.VXD 3dc7cfde... and NT RDCHMON.EXE 6afcbae6.... A probe drove the
tray menu by clicking its items, pressed the quick-save key and ran
RDCHCF32 from a command line and from its File menu. It read the result
windows, balloons and tooltips, and counted the Reports folder after
each save.

## Windows 95 OSR2 (PS/2 pad model)

- With RDCHID.VXD absent, the tray tooltip read Unavailable and the
  Status request could not open the VxD.
- With the VxD registered, its Status request was advertised and
  answered. The Settings key combo persisted its choice.
- The tray save launched the shipped RDCHCF32 as its child and
  published one folder. Shell 4.0 has no balloons, so the result showed
  as a status window.
- The quick-save key, `RDCHCF32 /quicksave` (exit 3, parts missing) and
  File, Quick save each published one more folder. Each folder held a
  report, a README and a settings file, and no staging item or lock
  stayed behind.
- The probe reported no crashes.

## Windows 98 SE and Me (USB touch screen model)

- After the ordinary touch install, the RDCTOUCH Status row went from
  idle to touching and back to idle with the screen, and the tray icon
  changed with it.
- The Settings key combo persisted its choice. The tray, key,
  command-line and File saves each published one folder, and the tray
  report named the touch screen's USB route.
- On 98 SE the result showed as a window. On Me it showed as a balloon:
  `Saved with parts missing. See the end of the report.`
- The probe reported no crashes.

## Killed save on Windows 98 SE and Me

A source-built copy of RDCHCF32 held its quick save just after
REPORT.TXT opened. The supervisor ended it with TerminateProcess and the
child exited. Only the staging folder was left, with no lock and no
final-named item. The next ordinary quick save swept the staging
folder and published one report folder.

## Rig notes

The Me legs use the stock Me base image. On the FAT16 Me image the
install step, run 150 s after the touch model was plugged, read `no
present instance of USB\VID_1209&PID_0005` in both boots, so it had
nothing to bind. A tray menu opened by a posted callback does not get
the keyboard on 98 and Me, so the probe clicks the menu items instead,
as a user does. On 95, the batch's ExitWindows can race the batch's own
exit, and Windows then asks to quit the batch's DOS box. The runner
answers that prompt.
