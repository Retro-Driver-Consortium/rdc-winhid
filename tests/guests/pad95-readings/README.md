# Windows 95 game pad readings

Design record 0037, section 5. The first reading shows the route without
USB: the test image of RDCUPAD.VXD (`build.cmd -Fixed`) reports one fixed
position. JOYPROBE.EXE reads joysticks 1 and 2 through WinMM, writes what it
gets on the debug port 402h, dumps the joystick registry keys and opens the
Control Panel's joystick page for a screen capture.

`build.cmd` builds the drivers, their host test and the probe.

The stage holds, beside these files:

- `pkg/`: `joyprobe.exe`; `rdcupad.vxd` (the image under test); `vjoyd.vxd`,
  `msjstick.drv` and `joy.cpl` from the Windows 95 CD (not tracked);
- `shared/`: `qemuguest.py`, `run_desktop_serial.py`, `run_serial.py` and
  `serial_judge.py` of the shared rig;
- `boot95/Boot.img`: the MS-DOS boot floppy the serial readings use.

Submit `leg.ps1` through the shared guest queue, argument `95rtm` or
`95osr2`. MS-DOS from the floppy copies the files, the first start from the
disk imports a root device that loads VJOYD without a game port, the
Control Panel entry and the settings of joysticks 1 to 4. Windows then
boots twice: the probe binds the settings to the key Windows made for the
device, and the second boot is judged.

## With the pad simulator

`run_padusb95.py` reads the whole route: rdc-winwdm and rdc-usb-windows from
their released packages, the legacy `RDCUPAD.SYS` bound by `RDCUPADW.INF` to
the simulated pad (`src/wdm/pad/test/sim`, over `usb-redir`), and
`RDCUPAD.VXD` under VJOYD. The rig places the files and the joystick
settings itself. `JOYPROBE.EXE` of `../pad-nt-readings` watches WinMM while
the pad walks its pattern, with the pad there from the start, after an
unplug, and plugged in again.

`run_padsetup95.py` leaves all of that to this repository's Setup: the three
Setups run in the order the guides give, and the rig copies no driver and
writes no key. An earlier `SETUP.EXE`, which looks for `WINWDM.386` in the
system folder, is asked for its list on the same disk. When Windows'
joystick driver is missing, the unattended run has to name it and end with
result 4, and Setup runs again with its dialogs. The removal is read at the
start after it.

Both have a `judge` verb for the results of a finished run.

The wrapper `leg.ps1` needs `GUESTQ_RROOT`, the root folder of the guest queue.
