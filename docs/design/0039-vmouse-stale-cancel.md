<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0039: VMOUSE.VXD must not cancel an event that is no longer its own

Status: Proposed

The full fix of [issue 0010](../issues/0010-98-se-a-program-stops-in-sleep.md).

## The fault, as read

VMOUSE.VXD keeps one event handle for each virtual machine. It queues an event
for a pointer report with the address of its own data for that machine (the
control block data) as the event's reference data, and stores the handle. The
callback of a relative report clears the handle, that of an absolute report
does not. On a change of focus one routine takes the handle and cancels it:

    xor esi,esi / xchg [edx+4],esi / call <service 15Bh> / and byte [edx],0FEh / ret

VMOUSE queues with `Call_Priority_VM_Event` (14h) and cancels with
`Cancel_Restricted_Event` (15Bh in the DDK's VMM.INC), which is what is read in
all three versions. VMM ignores a handle of 0 and a node marked run (bit 31 of
the word at +8; every free node read had it). A node in use again, by the
worker of the global time-out list, is cancelled, and no time-out runs again.

The routine is the same byte for byte in the file of 98 FE and in memory of
Windows Me and 98 SE. `[handle+4]` is the reference data, read in memory of Me
and 98 SE; 98 FE's node layout was not read. The cancel that ends the list was
caught on Me. On 98 SE the code and the stopped list match, and on 98 FE the
code matches; there the cancel itself was not caught.

## The change

RDCHID.VXD hooks service 15Bh with `Hook_Device_Service`, VMM's public hook,
with the `HOOK_PROC` header of the DDK. No byte of VMOUSE.VXD or of VMM is
written by us, and no file is touched. A call that does not come from VMOUSE's
routine goes on unchanged. A call from it is looked at with interrupts off and
passed on with them still off, so that the node cannot change hands between the
look and VMM's claim of it: with a handle that is not 0, the node must not be
marked run and its reference data must equal EDX, VMOUSE's data of that
virtual machine, and its procedure must be one of VMOUSE's report callbacks.
Otherwise ESI is set to 0, which VMM ignores, and counted.

The procedures are read from the two queueing places next to the routine, each
ending in `mov eax,400000h / mov ecx,9 / call <14h> / mov [edx+4],esi`. That of
the absolute report has `mov esi,<callback>` right in front; that of the
relative report has, between the two, a service call and a store, and on 98 a
test of a byte in front of them. The third place is not near the routine; its
callback lies less than 40h in front of the relative one (Me, 98 SE, 98 FE), so
a procedure from 40h before the relative callback to the absolute callback is
VMOUSE's.

Why that decides it: VMOUSE stores the handle of every event it queues, so the
kept handle is that of the last one it queued for that machine. A node with one
of VMOUSE's procedures and that machine's data is a VMOUSE event for that
machine, the thing the routine means to cancel; a node with anything else is
not, and a node that is free is marked run.

The node's layout is not taken from the version. Before hooking, one event is
queued as VMOUSE queues its own (the same services and flags, which never run
it at once), its procedure and reference data are looked for at the handle and
at +4, it is cancelled as VMOUSE cancels, and the run mark, clear before, must
then be set. Interrupts stay off from the queueing to the last look.
If any of that differs, nothing is hooked. The trial's event is cancelled in
either case. That 15Bh cancels an event queued with 14h is what VMOUSE itself
relies on in all three versions; should it ever not, the event runs a return
instruction in this driver.

Ruled out:
- A VMOUSE service that forgets the handle: none. A relative report does it
  as a side effect; that is the workaround, which depends on time and did not
  hold on Me.
- Hooking VMOUSE's report service and clearing the handle after it: the event
  is still queued then, a focus change could no longer cancel it, and VMOUSE's
  data would have to be found through its private variables.
- Writing the callback's address in VMOUSE's memory: needs a patch of Windows'
  code and covers this one way to a stale handle only.

## When it is installed

On Windows 98, 98 SE and Me (VMM 4.10 and 4.90); not on Windows 95, whose
VMOUSE.VXD was not read. At `Init_Complete`, or at a later dynamic load:
`Get_DDB` of VMOUSE (device 000Ch), then a search of the 200h bytes from its
control procedure for the routine above and the two queueing places, with the service number 0001015Bh or,
once VMM has made it an indirect call, a slot that holds the hook after
hooking. Not found, found twice, or the hook refused: nothing changes, a log
line says so, and the workaround of RDCTOUCH.SYS stays as it is in any case.

## Order

- Interrupts: off from the look until VMM returns, on the one path from
  VMOUSE, and then as the caller had them. The service blocks nowhere on the way.
- The hook's state is set before the hook is made.
- Focus change: this is the caller. VMOUSE clears its busy bit after the call
  whether or not the hook refused the handle, as for an event that had run.
- A second pointing device: all post through VMOUSE and share the handle of
  each virtual machine; the one hook covers them.
- Another driver as device 000Ch: the bytes do not match, nothing is done. A
  VxD that hooked the same service earlier is called as before; one that
  hooks later and calls on instead of jumping changes the return address, and
  the hook passes everything through.
- Shutdown: nothing to do; the VxD stays in memory to the end. A dynamic
  unload unhooks first and is refused if unhooking fails.

## Where

`src/vxd/vmfix.c` (the search and the decision) and `src/vxd/vmfix.asm` (the
hook), with three calls and one log line in `platvxd.c`. Nothing of the input
poll (issue 0012) is touched.

## Limits and proof

- Only RDCHID.VXD installed gives the fix; it also covers a tablet served by
  Windows' own drivers.
- The layout of VMM's event node is internal; it was read on Me and 98 SE and
  is tried at each start as above. 98 FE gets the hook where that trial and the
  byte search pass; a loop on it is part of the proof.
- The search reads 200h bytes from the control procedure of whatever is device
  000Ch, and the slot of a routine that matches. It takes these to be in
  memory, as they are in VMOUSE.VXD; another driver of that id is not checked
  for it.
- A VxD that hooked the same service before this one runs between the look and
  VMM's claim; if it turned interrupts on there, the window of VMOUSE's own
  code would be back for that moment. None is known.
- A VxD that hooked the service later and calls on instead of jumping hides
  VMOUSE's address; the hook then does nothing.
- Host cases: the search on the bytes of the routine and on altered ones, the
  decision for a pending, a run, a reused and a zero handle, a foreign caller,
  and the assembled entry itself; planted faults must be caught.
- Emulator loops of 50 drags and 200 taps on Me and on 98 SE, one on 98 FE,
  with RDCTOUCH.SYS and with a tablet on Windows' own drivers. The driver keeps
  two counts, read from the guest's memory: calls from VMOUSE passed on (a
  pending event is still cancelled) and handles refused.

## Read in the emulator

QEMU, one processor. Each loop has 50 drags and, after each, 4 taps that close
a window, every second one opening a DOS window.

| Guest, pointer | Loops | Result | Handles refused |
|---|---|---|---|
| 98 SE, RDCTOUCH.SYS | 4 | 50 drags and 200 taps each, no stop | 0 |
| 98 SE, tablet on Windows' own drivers | 1 | 50 and 200, no stop | 148 |
| 98 FE, RDCTOUCH.SYS | 1 | 50 and 200, no stop | 0 |
| Me, tablet on Windows' own drivers | 2 | 50 and 200 each, no stop | 148 each |
| Me, RDCTOUCH.SYS, screens on | 3 | 50 drags each and 199, 197, 196 taps, no stop; each missing tap has no log file in the guest | 148, 148, 0 |

Where nothing was refused, the loop shows that the hook does no harm, not that
it cures: with RDCTOUCH.SYS its relative reports at rest usually leave no old
handle. No pending event that was still VMOUSE's own came to be cancelled, so
"passed on" was not seen in a guest.

Before, the same kit without the hook on Me stopped after 3 drags and 11 taps,
and issue 0010 has the earlier counts: on 98 SE a tablet stopped 4 of 6 loops
with RDC WinHID, at drags 1 to 25.

Three shutdowns and one restart with the hook loaded came through on Me and on
98 SE.
