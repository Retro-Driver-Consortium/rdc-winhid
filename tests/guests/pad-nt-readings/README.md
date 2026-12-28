# The game pad on Windows NT 3.1 to 4.0

This rig reads record 0037's NT route: the legacy bridge build of
`rdcupad.sys` under rdc-winwdm 1.7's `WDMHOST.SYS`, over rdc-usb-windows
0.2.1.0 and the HID class stand-in, with `RDCUPJOY.DLL` as WinMM's
`joystick` driver. The pad is the simulator `src/wdm/pad/test/sim` (a wired
Xbox 360-protocol pad) over QEMU's `usb-redir` on `qemu-xhci`.

Setup is not used: the rig writes the keys record 0037, section 7, lists.
The guest driver is that of `../hosted-nt-readings`. KITS holds the two
released kits, unpacked as `WWDM` and `USB`, and that rig's
`HNTPROBE.EXE`.

    build-probe.cmd MSVC6-DIR PROBE-DIR
    python -B src/wdm/pad/build.py legacy
    python -B run_pad.py stage STAGE --kits KITS --image out/host/pad/legacy/rdcupad.sys --dll out/host/pad/legacy/rdcupjoy.dll --probe PROBE-DIR/JOYPROBE.EXE
    leg.ps1 nt40            (from STAGE, through the guest queue)

The control boot installs both kits and writes the keys. The reading boot
starts the host after the logon, runs `JOYPROBE.EXE` for 60 s and prints
its report. `judge.py` checks that the host started the device on
`RDCUPAD`, that joystick 0 is `Game Pad (RDC)` with 11 buttons, that every
button, the four directions and centre of the hat (NT 3.51 and 4.0, which
export `joyGetPosEx`) and both ends of every axis were seen, and that
joystick 1 is unplugged.

## Through Setup

`run_padsetup.py` reads the same pad with the drivers put in by winhid's own
`RDCHCMD.EXE` from an NT 3.1 to 4.0 kit folder: install, read, upgrade, read,
remove and a last look, one start each, or a power cut S seconds into the
install and a second run. The first driver is another build of the image
(`--old-image`), so that the upgrade changes the file. `-ntfs` has the guest
convert its drive first.

    python -B run_padsetup.py stage STAGE --kits KITS --winwdm18 DIR --kit KIT --old-image OLD/rdcupad.sys --probe PROBE-DIR/JOYPROBE.EXE --groups PROBE-DIR/PMGROUPS.EXE
    legsetup.ps1 life17 nt351-ntfs      (from STAGE, through the guest queue)
    legsetup.ps1 cut18-6 nt40

The rig types no `HOSTCTL` command. rdc-winwdm 1.7 on NT 3.1 to 3.51 leaves
its driver host unregistered: there the first Setup run must refuse with the
message that names the command, and the rig then runs that command from the
package, as the message says. The judge counts the `HOSTCTL` lines.

## Local folders

The input check on a local PC (`GUESTQ_MACHINE=local`) reads its folders from
the environment. `RDC_VM` is the root of the guest images (default
`C:/rdc-vm`). Base images are looked for first in the folder `RDC_VM_BASES`
(default `extra/bases` under `RDC_VM`), then in `bases` under `RDC_VM`.
`RDC_SCRATCH` (default `C:/rdc-scratch`) is a root: the wrappers use the folder
`whgamepad` under it.
