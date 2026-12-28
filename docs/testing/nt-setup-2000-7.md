# Setup on Windows 2000 to 7: host fixtures and guest readings

Record 0011, section 7.6.8: the PS/2 touch pad or mouse (RDCPS2), touch
pads on SMBus (RDCSMB), touch pads and touch screens on I2C (PLATI2C, RDCHIDI), USB touch
screens (RDCTOUCH), and the programs.

## Host fixtures

`src/nt/setup/test/run_s5.py` runs the engine (`infsetup.c`) over a
simulated registry, INF folder, SetupAPI and device tree.

| Fixture | What it covers |
|---|---|
| tinf_engine | Install, repeat, upgrade and removal on 5.0 to 6.1 x86 and 5.2 to 6.1 x64, a maker's driver, unattended refusals, and a stop or a failure at every call followed by a rerun or a removal |
| tinf_select, tportinf_logic | Device selection, versions, prompts and holds |
| tinf_trust | Catalog members, signers, Test Mode |
| tx64_inf, tx64_session | The x64 worker and its session with the 32-bit entry |
| tfakeinf | The simulated system itself |

Each fixture has planted faults, and the runner fails when one of them is
not found.

## Guest readings

QEMU guests with an emulated PS/2 touch pad. SETUP.EXE is driven through
its windows. A run is install, restart, pointer check, a repeated
unattended install, removal, restart and pointer check. Before, between
and after, the driver of the mouse, its filters, the service, the
driver file, the published INFs and Setup's record are read. The keys
were read in the runs on Windows 2000 (both file systems) and 7 x64,
and on every system in the runs with a power cut below.

| System | File system | Result |
|---|---|---|
| Windows 2000 SP4 | NTFS | Passed |
| Windows 2000 SP4 | FAT32 | Passed |
| Windows XP SP3 | NTFS | Passed |
| Windows 7 SP1 x86 | NTFS | Passed |
| Windows 7 SP1 x64 | NTFS | Passed |
| Windows XP x64 | NTFS | Passed |
| Windows Server 2003 x86 | NTFS | Passed, see below |
| Windows Server 2003 x64 | NTFS | Passed |
| Windows Vista x86 | NTFS | Passed |
| Windows Vista x64 | NTFS | Passed |

The Server 2003 x86 guest keeps the node of a mouse that is not there.
The check read that node and reported two lines, the filter and the INF
after the install, as failed; the saved readings of the mouse that is
there show both, and every other line passed.

On Vista x64 an earlier build refused in Test Mode, because Vista writes
its start option with a slash. That is corrected.

On Windows 7 x64 Setup also refused, before any change, first without
the certificate of the package and then without Test Mode, and named
what was missing each time.

On XP SP3 a stand-in for another maker's touch pad driver, with its own
INF, upper filter and logon program, was replaced after the question.
The removal brought its INF and filter back.

XP asks at the return to msmouse.inf whether the driver may replace the
keyboard's. DI_QUIETINSTALL does not stop the question. SetupAPI's
non-interactive mode does.

### Power cuts

The power is cut by ending QEMU, with the system disk written through.
What Windows still holds in its own cache is lost, as on a PC. After the
cut Windows starts, and the pointer is moved and keys are typed. Setup
runs again and completes the installation or the removal, and the run
goes on as above. The pointer and the keys are read again after each
later restart: Ctrl, A, B and C reach the window in front.

The guests have NTFS, except where the table says FAT32. "Seconds" counts from the answer in Setup's
window on XP and from the start of Setup on the others, so the same
number is a different place in each guest. The table says what the next
start found.

| System | Cut in | Seconds | Found at the next start | Result |
|---|---|---|---|---|
| Windows 2000 SP4 | Installation | 2.2, 2.8 | Nothing changed yet | Passed |
| Windows 2000 SP4 | Installation | 2.5 | Driver bound and running, record not finished | Passed |
| Windows 2000 SP4 | Installation | 3, 7 | Installed | Passed |
| Windows 2000 SP4, FAT32 | Installation | 2.4 | Driver file and service placed, INF not published | Passed |
| Windows 2000 SP4, FAT32 | Installation | 2.6, 3 | Nothing changed yet | Passed |
| Windows 2000 SP4 | Removal | 3.5 | Windows' driver back, driver file, service and INF still there | Passed |
| Windows 2000 SP4 | Removal | 6 | Only the record left | Passed |
| Windows 2000 SP4, FAT32 | Removal | 2.5, 3.5, 5, 6 | Still installed | Passed |
| Windows XP SP3 | Installation | 3 | Driver file and service placed, INF empty | Passed |
| Windows XP SP3 | Installation | 5 | Driver file, service and INF placed, not bound | Passed |
| Windows XP SP3 | Removal | 3 | Still installed | Passed |
| Windows XP SP3 | Removal | 6 | Removal begun, INF still bound, filter out | Passed |
| Windows 7 SP1 x86 | Installation | 4, 8 | Nothing changed yet | Passed |
| Windows 7 SP1 x86 | Installation | 10, 13 | Driver file and service placed, INF not published | Passed |
| Windows 7 SP1 x86 | Removal | 3.5 | Still installed | Passed |
| Windows 7 SP1 x86 | Removal | 6 | Filter out, INF still bound | Passed |
| Windows 7 SP1 x64 | Installation | 4 | Nothing changed yet | Passed |
| Windows 7 SP1 x64 | Installation | 8, 11, 14 | Driver file and service placed, INF not published | Passed |
| Windows 7 SP1 x64 | Removal | 3.5 | Windows' driver back, driver file and service still there | Passed |
| Windows 7 SP1 x64 | Removal | 6 | Only the record left | Passed |

On Windows 7 no cut fell between the binding and the end of the
record. The host fixtures stop there too.

A cut on XP while SetupAPI takes the INF leaves an empty oem0.inf. The
next run publishes the INF under the next name. Setup names the empty
file in its log and leaves it, because nothing says whose it is.

Earlier cut readings without a written-through disk also lost the tables
of the disk image and are not counted. The retry with a spoiled compiled
INF comes from one of them. It has a host fixture and no guest reading.

## SMBus, I2C and USB touch

The same run with one more device, and with the programs, the Start menu
items, the logon value and the uninstall entry in the package. The I2C
devices sit on a DesignWare PCI controller and are named by an ACPI
table; the USB touch screen (0430:056A) sits on a UHCI controller. The
SMBus pad is an RMI4 pad on the ICH9 SMBus function of the q35 board,
and ACPI names its mouse LEN0036. All are QEMU models. After the restart the pointer is moved over the PS/2
port and then by the added device. After the removal its controller has
no driver again, or the touch screen runs on Windows' own. Windows asks
for no driver of these devices at any point.

| Device | System | File system | Result |
|---|---|---|---|
| SMBus touch pad | Windows XP SP3 | NTFS | Passed |
| SMBus touch pad | Windows 7 SP1 x86 | NTFS | Passed |
| SMBus touch pad | Windows 7 SP1 x64 | NTFS | Passed |
| I2C touch pad | Windows XP SP3 | NTFS | Passed |
| I2C touch pad | Windows 7 SP1 x86 | NTFS | Passed |
| I2C touch pad | Windows 7 SP1 x64 | NTFS | Passed |
| I2C touch pad | Windows 2000 SP4 with ACPI | NTFS | Passed |
| I2C touch screen | Windows XP SP3 | NTFS | Passed |
| I2C touch screen | Windows 7 SP1 x86 | NTFS | Passed |
| I2C touch screen | Windows 7 SP1 x64 | NTFS | Passed |
| USB touch screen | Windows 2000 SP4 | NTFS | Passed |
| USB touch screen | Windows 2000 SP4 | FAT32 | Passed |
| USB touch screen | Windows XP SP3 | NTFS | Passed |
| USB touch screen | Windows 7 SP1 x86 | NTFS | Passed |
| USB touch screen | Windows 7 SP1 x64 | NTFS | Passed |

- The XP disk was installed on another board. On q35 XP asks for the
  drivers of the emulator's video controller (1234:1111) and USB
  controller (1B36:000D), before Setup as after it. The check for a
  wizard looks for our devices only, and XP asked for none of them.
- With the AMD FCH SMBus model on XP, RDCSMB started and showed no pad.
  Setup gave the controller back. The cause is open: the driver may
  refuse the function because Windows left the I/O enable bit of its
  PCI command register clear, which was not read.
- A Windows 2000 guest that was installed without ACPI names no I2C
  device. Setup tried the controller, found none, gave it back and
  installed the rest.
- On XP an I2C touch pad was installed, removed and installed again. The
  second install passed as the first did. XP refuses the null driver to
  the firmware's entry that the removal left; its mark to be set up again
  is cleared all the same.
- XP keeps the parts of a USB touch screen from its own driver. Taps
  moved no pointer until Setup removed them and Windows made them anew
  (record 0002, section 22).
- A keyboard or pointer that our bus driver made is in use until the
  restart. Windows 7 gives up its INF only when forced.
- On XP the firmware's own entry of an I2C device asks for a driver at
  every start until it has the null driver.
- After the removal on XP that entry is still in the registry, without a
  driver and marked to be set up again, and is not present: it was not
  there before Setup, and Windows asks for nothing. The controller has the
  null driver then, so it asks no longer, as it did before Setup.

### Power cuts

On Windows 7 SP1 x64, where Setup runs without a question of Windows.

| Device | Seconds after the start of the installation | Result |
|---|---|---|
| USB touch screen | 14, 18, 20, 26, 34 | Passed |
| SMBus touch pad | 14, 22, 30 | Passed |
| I2C touch pad | 14, 24, 32, 36 | Passed |
| I2C touch pad | 34 | Failed, passed after the correction below |

The failed cut at 34 seconds came just after Setup had ended. The Start menu
links were there without their contents, and neither Setup nor the
removal could read them. Such a link is now made again or removed, and
Setup writes a new one through to the disk.

On Windows 2000 SP4 with FAT32 and a USB touch screen, after the rule
above: cuts at 12, 13, 14, 14, 16 and 18 seconds after the start of the
installation found the screen bound to RDCTOUCH and the record not
finished, and a cut at 15 seconds found it still on Windows' driver. In
every run the pointer and the keys worked at the next start, and the
rerun and the removal passed. On Windows 7 SP1 x64 the cuts at 14 and 26
seconds passed again with the same Setup.
On Windows XP SP3 with NTFS, under the signing policy that asks nothing,
cuts at 8, 12 and 16 seconds passed; all three came before the screen's
driver changed. Cuts at 30, 45 and 60 seconds there, with a USB touch
screen beside the PS/2 pad, passed too.

## Driver files and a power cut

Setup puts each driver file of its own in place itself, as a flushed copy
and one rename, and on Windows 2000 to XP Windows copies nothing over it,
except at the first bind of a USB touch screen, when no screen runs our
driver yet and the INF's HID drivers of Windows go in with it (on Vista
and 7, with an NTFS system disk, Windows' one call copies and binds as it
does). The system volume is written out right before a device is bound to
a driver of ours, which is not bound if that fails, and again before the
record says installed or is dropped, and only then is the run done. A cut
before the bind leaves the devices on the drivers they had, a cut after it
finds the driver files whole, and a cut before the record is done leaves a
record that the next run completes or removes.
One case is outside the rule: on FAT32 the rename that replaces an older
image of ours during an upgrade is not atomic, so a cut inside it can
leave the name without its file. A rerun with the same image writes
nothing.

The rule comes from a cut on Windows 2000 with FAT32: Windows had copied
rdctouch.sys again through its cache, the next start found one cluster of
the file and stopped with c000026c.

## Owed

- A FAT32 system disk on Windows XP and Server 2003.
- I2C and SMBus touch pads on a FAT32 system disk, with power cuts. No
  disk for it could be made: the unattended installation of Windows 2000
  with ACPI onto FAT32 restarted in its graphical part in all four runs,
  and the cause was not found. No Windows XP FAT32 disk was at hand.
  What FAT32 does have: the PS/2 and USB touch readings above, with
  power cuts of the installation, and of the removal with the PS/2 pad.
- An SMBus touch pad on an AMD FCH controller.
- A real laptop with its maker's touch pad driver.
