# RDCTSER.SYS guest readings on NT 3.1 to 4.0

These are QEMU readings with emulated serial ports. Real serial hardware
was not read.

## NT 3.1, 3.5, 3.51 and 4.0

One reading per system passed all 17 checks of
`tests/guests/serial-readings/run_serial.py check`.

| System | Base image | Job | Tap: press, release | Drag: press, release | Port of RDCTSER |
|---|---|---|---|---|---|
| NT 3.1 | `nt31-base.img` | whtouchnt2-a1-nt31 | 234,199 | 156,128 to 437,293 | PointerPort0 |
| NT 3.5 | `nt35-base.img` | whtouchnt2-a1-nt35 | 234,199 | 156,128 to 437,293 | PointerPort1 |
| NT 3.51 | `nt351-base.img` | whtouchnt2-a1-nt351 | 234,199 | 156,128 to 437,293 | PointerPort1 |
| NT 4.0 | `nt40-std-pic.img` | whtouchnt2-a1-nt4 | 234,199 | 156,128 to 437,293 | PointerPort0 |

The saved folders are `scratch/whtouchnt2/fetch/a1-<system>`.
`scratch/` is the maintainers' local work folder; it is not part of the repository.
Every reading played the same ELO SmartSet tap and drag on COM1 at 9600
baud in both boots. The control boot had no RDCTSER service, and the
cursor did not move. In the reading boot RDCTSER ran, had one pointer
port and one keyboard port, and the tap and drag arrived through
PointerClass0. The PS/2 port of i8042prt stayed beside it.

On NT 3.x the probe installed the driver from RDCTSER.INI, and on
NT 4.0 the rig imported RDCTSER.REG. SerialTouch was "COM1 9600 elo".

Both boots of each reading reached Windows' "It is now safe to turn off
your computer" screen 2 to 6 seconds after the power-off marker. The rig
did not know the NT 3.x message when these runs were made. It saved the
settled screens, and all six show the message now recorded in
`run_serial.py`. The NT 3.51 base shows "At least one service or driver
failed during system startup" on the control boot too, before RDCTSER is
installed.

### The serial port names

`HARDWARE\DEVICEMAP\SERIALCOMM` was the same on all four systems and on
both boots, with `serial.sys` running each time.

| SERIALCOMM value | Data | COM name's link |
|---|---|---|
| `Serial0` (REG_SZ) | `COM1` | COM1 leads to `\Device\Serial0` |
| `Serial1` (REG_SZ) | `COM2` | COM2 leads to `\Device\Serial1` |

The value names have no `\Device\` prefix. A comparison with a COM link
has to add it. RDCTSER does not read SERIALCOMM. It opens
`\DosDevices\COMn` or the path in SerialDevice. A program could open COM1
on the control boot. On the reading boot the open failed with error 5
(access denied), because RDCTSER held the port.

| Staged file | SHA-256 |
|---|---|
| RDCTSER.SYS | 8a165ff9c4b9bdf5f740b94538bb197e5b546049d4eb2a53725c54f4d20bf2ca |
| RDCTSER.INI | 0881dfe5301e69f8dc7a51116d15e97ebb70be294d601aea0665f19359d7401c |
| RDCTSER.REG (NT 4.0) | 800253599abfa062784fecfb4477437eb1ede30e46f9a04da7b818c80b1d8aa6 |
| SPROBE.EXE | f5b16792e18a9acab5172927ed3bebf903798491a3e88ac7e3f34ef4521b4d77 |
| RDCOFF.EXE (NT 4.0) | 88a81eb8178b3925c18563e5b63d72a1ccb3fe42d6406734c112aba98d98a7a7 |

RDCTSER.SYS was built from the `src` tree at `5e2bee7e`.

## Earlier NT 4.0 readings

Two consecutive emulator readings passed on test machine A with the NT 4.0
Standard PC base `nt40-std-pic.img`.

Saved folders under `scratch/`, which is the maintainers' local work folder and is not part of the repository.

| Job | Saved folder |
|---|---|
| winhidser-j32-nt4-1 | scratch/winhidser/r2/j14box/m1/nt4 |
| winhidser-j32-nt4-2 | scratch/winhidser/r2/j14box/m2/nt4 |

All 14 checks were true under `run_serial.py check` for both saved
readings. The control and reading boots received identical ELO SmartSet
tap and drag packets on COM1. The control had no RDCTSER service or input
from the stream. The reading boot had RDCTSER running. Its port maps and
the tap and drag delivery showed that Mouclass accepted the RDCTSER
pointer port and delivered input through PointerClass0.

In each job, both boots completed Windows shutdown at the "It is now
safe to turn off your computer" screen about 5 seconds after their
power-off markers. The reading boot entered shutdown with RDCTSER loaded
and its serial read outstanding. The probe recorded that the driver was
running and COM1 was idle after playback. The rig did not trace
individual kernel read requests.

RDCTSER.SYS was built from the sources at `ab8a221c`. Earlier NT 4.0 readings used
earlier driver sources and are not claimed here.

| Staged package file | SHA-256 |
|---|---|
| RDCOFF.EXE | 88a81eb8178b3925c18563e5b63d72a1ccb3fe42d6406734c112aba98d98a7a7 |
| RDCTSER.INI | 0881dfe5301e69f8dc7a51116d15e97ebb70be294d601aea0665f19359d7401c |
| RDCTSER.REG | 800253599abfa062784fecfb4477437eb1ede30e46f9a04da7b818c80b1d8aa6 |
| RDCTSER.SYS | a47f935ea3b1491a1df5bc12afdb38f61a3dce89e9fb296d2b5dda9050f85fe2 |
| SPROBE.EXE | 0affb21e1784315d4bff897ee7438a83c50754a77affb521b4a2b86aa71cfcc2 |
