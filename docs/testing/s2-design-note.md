<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Slice 2 DOS PS/2 resident design

Record 0010, section 4, slice 2 supplies the resident split and the
ownership rules. The command-byte prerequisite has a local host record
in kbc-command-byte.md.

RDCHDRV.SYS holds the real-mode DOS header, XMS loader, real-mode and
VCPI thunks, interrupt vectors, BIOS callback bridge, mailbox and
Windows startup handling. RDCHCORE.BIN contains the 32-bit PS/2 pad
decoder and engine, controller transactions and the DOS delivery
adapter. The binary header identifies the two images as a pair and
publishes a bounded entry table. The existing Windows 3.0 compatibility
include and pinned framework sources remain build references. The link
starts at the private image header and discards unused framework routines.

| State | Entry and ownership | Rollback or next state |
|---|---|---|
| Unclaimed | Read the IRQ 12 and INT 33h vectors and scan INT 2Fh installation answers. Decline the inherited platform and USB residents while paired admission awaits its own proof. | Refuse a conflict with no aux transaction and no published vectors. |
| Image staged | Validate the file header and size, allocate and lock XMS and install the protected-mode tables. | Unlock and free XMS, then close the image file if still open. |
| Forwarding hooks installed | Save and install the necessary real-mode vectors with poll and aux consumption disabled. | Remove the hooks in reverse order and release XMS on failed core entry. |
| Aux acquisition | Read the controller command byte through the slice 0 transaction, probe the pad and enable its stream. Capture the original IRQ mask bits. | Restore the device fallback and captured controller state on refusal. Keep stock mouse delivery on its BIOS path and the loader in forwarding mode if it has already staged successfully. |
| DOS resident | Publish the aux route after successful setup. Publish the DOS presence and enable polling after the core returns. | Standard mode parks the pad on the inherited timeout without a mailbox or aux client. Enhanced entry closes delivery before handing off the port. |
| Enhanced handover | Quiesce callbacks and polling, retire the aux route and restore owned IRQ mask bits. A route the hand-over could not restore stays marked as left by DOS. | Refuse enhanced entry with the controller message if the controller does not close, with the route message while another owner holds a route, and with the core message if the core cannot be reached. Another owner is judged by reachability of the resident's IRQ 12 and INT 15h handlers. On exit revalidate the aux and BIOS vectors before reacquisition from fresh queues. A route left by DOS is reacquired as its own. |

The resident carries the inherited BIOS C2h handling, early Windows
mailbox and pad recovery paths. The installation check uses RD/CH. The inherited mailbox layout and
registration are available to a front end that discovers that identity. The versioned request block belongs to
Q40, the INT 33h service to slice 3, settings to the rest of slice 2
and I2C packaging to the slice 1 dependency. Enhanced startup requests
RDCHID.386 from the loader directory when present and eligible.

| File | Role |
|---|---|
| src/dos/rdchdrv.asm | DOS loader and real-mode interrupt routes |
| src/dos/rdchentry.asm | PS/2 image header |
| src/dos/core/rdchdos.c | DOS PS/2 core and ownership transitions |
| src/dos/build-hid.cmd | Isolated build of the two DOS images |
| src/dos/check-hid-map.py | Watcom map gate for the allowed DOS objects and excluded subsystems |
| src/dos/test/rdchdos.c | Controller, PIC and pointer ownership fixture |
| src/dos/test/rdch_loader.py | Multiplex admission and linked image checks |
| src/dos/test/rdch_entry.py | Real-mode and VCPI dispatch fixture |
| src/dos/test/rdch_routes.py | BIOS, mailbox and Windows broadcast fixture |
| src/dos/test/rdch_rollback.py | DOS vector and XMS unwind fixture |
| src/dos/test/hid_map.py | Map gate fixtures |
| docs/testing/s2-dos-ps2.md | Commands and single host readings |
