SPDX-License-Identifier: GPL-2.0-or-later
Calibration client guest readings

The 98 SE job uses the K4 legacy package, retail HID and UHCI drivers,
and RDCUDI from calib-readings. The first boot installs the test INF.
After a cold start, RDCHCF32 /CALIBRATE takes four held touches. The
guest helper observes the painted target centers in the client window,
reports their pixel coordinates and its fullscreen dimensions, and drives
the client's Enter and Accept keys. On 98 SE the Win32 helper hands each
line to the DOS poller through a file in C:\E0. The poller saves the
line in CLRUN.LOG and relays it over its COM1. CLSTAT.TXT records the
client report before calibration. The host sends those
touches through the usb-mtouch QMP script property with deliberate X
reflection. The QEMU device itself delivers increasing X and Y, as in
calib-readings. The asymmetric probe must move to the reflected position
after Apply. The raw diagnostic export identifies the USB device and
matches the live Block 22 coefficients to the sealed registry value.
The helper then copies that value into TouchCalBackup, flips one CRC bit
in TouchCalData, and invokes /REPAIR. The judge checks the exact repair
payload, incremented revision and new seal. The rig exercises /RESET with the QEMU PS/2 mouse available and
checks separate PS/2 motion, the sealed reset marker, and the restored
normal touch mapping.

The XP SP3 job uses the test machine A T2 XP base and installer from the earlier
touch readings. Its USB overlay uses the K4 x86 RDCTOUCH binary and the
T2 USB test INF. It runs RDCHCF32 /CALIBRATE over the RDCTOUCH control
device and checks the fit, Block 22 and live pointer. The install phase
checks the service Parameters that the INF AddReg provisions. The USB
binding starts absent for the first-use test. A separate XP overlay has
no USB touch device. It provisions SerialTouch and an empty serial
binding so the staged client can verify a stream without an existing
fit. Before launching RDCHCF32 the rig records whether COM2 opens,
the monitor process and session, and the pipe Status and Identity replies.
The absence of a fit still requires stream verification. RDCHCF32 contacts RDCHMON
over the RdcHidSerial named pipe. No standalone serial touchscreen model
was found in the checked touch and QEMU rigs. The host sends MicroTouch
Format Tablet packets to the emulated COM2 UART over a loopback QEMU
chardev. The initial feed spans Stream Start and Read. The verified
backup record is evidence of Save flag 2, which precedes the capture
and final tuple save. The judge checks both records at
HKLM\Software\RDC\WinHid\Serial\Parameters\Calibration\SER_COM2_MTOUCH
and uses a post-Apply touch to check the reflected pointer position. This exercises the
client-to-monitor pipe and decoder with scripted bytes.

A live Apply requires client exit 0. The helper records exit 4
(restart required) as well, and the live judge fails that result.
Each overlay keeps its serial, host and screen evidence, raw USB
snapshots where available, and result.json. The XP job runs both
overlays even when one fails. Queue exit 0 requires every check.

Host preparation

In PowerShell, set the installed WATCOM and MSVC6DIR, and set
RDCH_WIN32_OUT to the desired output directory. Point TEMP, TMP and
TMPDIR at the writable temporary root. Then run from the worktree.

cmd /d /c src\win32\build.cmd
python -B src/win32/rdchmon/build.py
python -B tests/guests/calib-client-readings/test_judge.py
python -B tests/guests/calib-client-readings/stage.py --watcom "$env:WATCOM" --binaries "$env:RDCH_WIN32_OUT" --k4-stage "$env:CALIB_K4_STAGE" --k4-x86 "$env:CALIB_K4_X86" --t2-stage "$env:CALIB_T2_STAGE" --temp-root "$env:CALIB_LEGS_TMP" --remote-stage "$env:CALIB_LEGS_REMOTE_STAGE"

CALIB_K4_STAGE is the passing calib-readings stage whose input manifest
includes rig/touch9x/T9REG.EXE. T9REG creates the RDCUDI install job and
collects the setup and device logs. CALIB_K4_X86 is the K4
x86/rdctouch/rdctouch.sys image.
CALIB_T2_STAGE is the prepared rig-t2 with its XP installer and poller.
The stage must be new. The packed files and their hashes are recorded
in inputs.json. Both job specs are in the staged GUESTJOBS.txt. Use
--job-suffix to give a rerun fresh queue IDs.
The operator stages the directory and the existing mtouchmodel/run2
QEMU folder on the queue machine. The queue inventories must have
w98se-nonusb.qcow2, win98se-4.10.2222.iso and winxp-base.qcow2.
The wrapper's queue dry run checks inputs without booting an overlay.
For 98 SE it also assembles the poller files in a temporary directory
and verifies the DOS entry point and its installer inputs. It also
exercises the compiled helper's file handoff with a controlled launch
failure on the host.

Submit commands for the prepared stage (GUESTQ_TOOLS is the folder that
holds submit.py)

python "$env:GUESTQ_TOOLS/submit.py" --machine box3 --owner winhidcalib2 --kind windows --id winhidcalib2-client-98se --priority 10 --max-minutes 240 --command "$env:CALIB_LEGS_REMOTE_STAGE/leg.ps1" --arg 98se
python "$env:GUESTQ_TOOLS/submit.py" --machine box3 --owner winhidcalib2 --kind windows --id winhidcalib2-client-xp --priority 10 --max-minutes 240 --command "$env:CALIB_LEGS_REMOTE_STAGE/leg.ps1" --arg xp

These two commands carry the first job ids. After a --job-suffix rerun,
submit from the staged GUESTJOBS.txt as below.

For the queue's round form with explicit base requirements, submit the
prepared GUESTJOBS.txt using --round and --from instead of the two
individual commands. Release the deferred jobs once staging is ready.
