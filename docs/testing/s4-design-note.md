<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Slice 4 static entry and pointer ownership

Record 0010 slice 4 and Q28 define the static image. Both images use the
identity and pointer constants in src/include/hidid.inc and hidid.h.
The static DDB uses device 6D42h, name RDCHID, the Windows 3.0 SDK
DDB layout, and init order 0A0000001h, following VMD (034000000h),
VKD (038000000h) and PLAT.386 (0A0000000h). The 9x order remains
015000001h.

PLAT.386 is optional. At Init_Complete the shell uses INT 2Fh
AX=1684h to look up a PLAT or WINUSB V86 API entry and restores the
client registers after each lookup. An entry blocks a static PS/2
claim. Static PM function 4 reports HID_PS2_LEAVE_ALONE when either
entry is found. The shell makes no call to a PLAT PM entry. An older
owner can acknowledge BIOS setup while delivering packets exclusively
to its registered callback. A paired route requires proof of
ownership and callback delivery before activation.

The 3.1 Virtual Device Adaptation Guide's
VPICD_Get_IRQ_Complete_Status and VPICD_Virtualize_IRQ entries give
the IRQ 12 admission sequence for a qualification fixture. The
static image declines IRQ 12 until Q28 establishes a per-VM feed.
With no detected older owner and no unresolved aux give-back, zero
PS/2 status selects the existing Win16 BIOS/VMD route. The DDK's VMD_Set_Mouse_Type service describes
setting the mouse type and the already-virtualized error. A VMD
hand-over adapter and the per-VM feed remain open. VKD retains IRQ 1.

The former [RDCHID] Options value in SYSTEM.INI was qualification-only.
The static image ignores it pending the Q33 Setup-supplied validated
RDCHID.INI path.

## Ownership

| State | Normal event source | Transition |
| --- | --- | --- |
| PS/2 | PS/2 | A supported PS/2 companion may request a hand-over while shared aux programming has stopped streaming. /NOSMB keeps this state. |
| Handing over | None | Retire queued PS/2 reports, release delivered levels, and identify the pad on i801. Commit only on successful identification. |
| SMBus | SMBus | A terminal transport failure, loss of the selected PCI function, or teardown starts return. |
| Returning | None | Retire queued reports, release delivered levels, and stop SMBus. Retry the reset and PS/2 restart after VKD takes the saved keyboard traffic. A deferred restart keeps the registered route while replay drains. Shutdown retires the hardware and releases the IRQ while replay stays eligible. |

The static host uses the shared slice 0 controller transaction for
command-byte reads and close. It captures the initial aux bits after
validating the byte and before writing either aux bit. It merges them with a newly validated command byte on give-back.
One failed fresh read can be retried. The static build's checked
restore in kbc.c keeps the initial snapshot until the merged write
and keyboard close both succeed. A later give-back can retry either
failure in normal use. The transaction inhibits the keyboard interface during
programming and reopens it at close.

VKD receives classified keyboard input through the replay queue. A
count distinguishes a full ring from an empty one. The focus VM
must be executable and past creation before VKD is asked to accept
input, including at orderly exit. Qualified registration returns
PENDING for a new asynchronous request before touching the controller,
once the request has armed its own retry timeout. Without it, the
request is refused at once and the client takes the function 4 status,
whatever wakeups keyboard replay holds.
Controller start and PS/2 restart wait for empty replay. Eight
controller batches fit:
two each for restart stop, restart start, retirement stop and fresh
give-back. A subsequent give-back reserves space for two fresh reads
before starting. The static close path offers saved input to the replay
queue even when the keyboard interface cannot be reopened.

A qualified route registers the documented VMM idle callback and the
INT 15h hook at Device_Init, before any IRQ 12 claim. Hook_V86_Int_Chain
is available during initialization only (3.1 VDAG). The idle callback
reads the system VM's client registers from CB_Client_Pointer. It makes
Win16 calls only while the system VM is current. Failure to schedule both a timeout and a priority
event retires the hardware immediately. Two consecutive allocation
failures also retire it. An allocated priority event can wait across
timeout ticks for the documented STI and critical-section conditions.

Runtime retirement sends HID_MOUSE_ROUTE_LOST after the give-back
attempt and any final button release. An enabled Win16 client waits
if that message carries HID_PS2_LEAVE_ALONE. Timer-driven events or
system-VM idle can retry give-back, at most eight times at least 10 ms
apart. A successful checked restore sends a second route-loss message
with zero status so the client can enable BIOS/VMD. Explicit unregister
and termination cancel that notification. Record 0010 defines the
registration and callback contract.

Each deferred attempt first checks that IRQ 12 is still unvirtualized,
the state RDCHID's release left. A virtualized IRQ 12 means another
device took the port: the snapshot is dropped, the controller is not
touched again, and the status stays leave-alone. Teardown follows the
same rule. Deferred attempts stop at Sys_Critical_Exit and at a crash
System_Exit, where no replay remains for the keyboard bytes a
transaction reads.

Sys_VM_Terminate closes registration and gives back aux. It makes no
Win16 call and drops a pending button release, as System_Exit does. A zero-progress
VKD call leaves replay eligible at idle, at a priority event, and at
System_Exit. Qualification still requires the real Windows-to-DOS
timing. The production per-VM gate remains closed.

The static SMBus binding uses a firmware-enabled i801 host with an
allocated I/O BAR. It leaves PCI configuration intact, respects a busy
semaphore, bounds waits against a stopped VMM clock, restores AUXCTL
before releasing each transaction, and leaves a foreign Host Notify
pending. It acknowledges its own notification only while holding the
host semaphore, and at setup only after identifying the pad. It rechecks the controller before polling. The shared
SMBus file's changes are restricted to the static build.

## Files

- src/vxd/hid386id.inc supplies the static order and includes the
  shared assembly identity.
- src/vxd/rdchid386.asm, src/vxd/rdch386host.c and src/vxd/build-386.cmd
  provide the static entry, host binding and build.
- src/vxd/s4owner.c and s4owner.h implement pointer ownership.
  src/core/smbus/dos9x/smbtp.c supplies the i801 and pad protocol
  implementation, and the static host builds the existing shared
  PS/2 code.
- src/vxd/test/s4ddb.py, ts4host.c, ts4owner.c and ts4smb.c cover
  image layout and services, modeled host lifecycle, owner
  transitions, and i801 transactions. The single host readings
  are in [s4-host.md](s4-host.md).
