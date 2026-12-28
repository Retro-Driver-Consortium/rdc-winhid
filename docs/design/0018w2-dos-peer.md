<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0018 W2 DOS peer block

Status: DRAFT

Record 0017 section 3.3 and record 0018 sections 4.4 to 4.7 define
the handoff. The module requires interface 1.1, DOS pair version 0123h
or later, and a capability word with VALID and BUS set and INPUT and
INTREE_I2C clear. Its ring source is 11h. Source 10h remains the
platform's in-tree source.

RDCHDRV.SYS owns the resident block. Its 16-byte header carries the
RDHB signature, version 1 and the total byte size. The settings,
calibration and lock offsets in the header are single bytes in units
of 16 bytes. The settings and calibration lengths are byte counts.
Version 1 fixes the lock and evidence layouts. The reserved header
byte is zero. The shared C and assembly definitions give the byte
offsets and the block size of 2334 bytes, below the 4096-byte cap.

The resident initializes the settings payload from its DEVICE= options.
The first six payload bytes are its little-endian opts (four bytes)
and opts2 (two bytes).

## Calibration and lock state

Each 64-byte calibration slot contains the unsealed record 0013
little-endian payload. Bytes 0 and 2 hold u16 version 1 and size 64.
Bytes 4 and 6 hold u16 mode and point count. Bytes 8 through 31 hold
six signed i32 Q13 affine coefficients in X then Y order, three per
axis. Bytes 32 through 39 and 40 through 47 hold four u16 raw and
four u16 touch bounds respectively. Bytes 48, 50, 52 and 54 hold
u16 flags, protocol, rotation and reserved. Bytes 56 and 60 hold
u32 verified baud and revision.

The writer validates the stored seal and I2C device binding, then
publishes the 64-byte payload of a matching nonserial mode 2 fit.
For a reset or missing fit it writes 64 zero bytes. The source index
is the device's zero-based DOS I2C pointer sink slot (0 through 3),
allocated from the lowest free slot and retained until the device
is destroyed. Relative-only devices can occupy slots. The writer
must resolve the current slot assignment and clear or replace a
slot when its device changes. This slice defines the consumer.
An all-zero slot applies identity. A nonzero slot that fails decode
or is inapplicable applies identity and adds one evidence record per
accepted update for that slot (word 0 is 3, word 1 is the source
index, and the remaining words are zero). Affine calibration acts
on normalized absolute coordinates before ring delivery. Relative
reports bypass calibration.

## Publication and updates

Image revision 7 carries the resident pointer in core_params.reserved[1]
and adds the delivered BIOS button level at the end of DOS aux state.
Revision 8 pairs the loader with the core that supports the ring
baseline poll and separate shutdown preparation and commit.
One 16-bit sequence at the start of the 512-byte settings area covers both
settings and four 64-byte calibration slots. The 8-byte lock area
has a separate 16-bit sequence and carries Num, Caps and Scroll Lock
with their source. The resident supplies BIOS flags in this slice.

The resident publishes at init on the platform INT 2Fh multiplex,
AL=0Bh, BX:CX='RD':'CH', ESI=linear address, EDI=block byte length.
AX=0 reports success. ESI=EDI=0 withdraws the registration.
Before publishing, the resident establishes the ring reader's baseline.
A client-free enhanced-mode start first closes the controller and parks
the resident routes, with delivery paused and button state intact. A
local refusal returns CX=1 before calling down. The platform chains
first in either DEVICE= order and shuts down its module only when its
chain returns CX=0. If the lower chain vetoes after preparation, the
resident resumes DOS delivery without sending button-ups or withdrawing
the peer. Only after CX=0 does the resident release delivered buttons
and withdraw the registration. It clears its published bit only on
AX=0. A refused withdrawal remains pending for the next eligible DOS
poll. The resident republishes only once it knows its registration is
absent. A standard-mode exit leaves a retained registration in place.

The module obtains the slot through PLAT_SVC_PEER and checks its owner,
generation, address and length, then checks the block signature,
version, size and bounds before copying from it. A changed slot
invalidates an in-flight copy.

Each writer advances its sequence to odd before writing and to even
after writing. The module copies settings and calibration together at
poll with an even sequence before copying and the same sequence
afterward. It reads lock state under the lock sequence. The resident
reads evidence with the same rule under the module's sequence. Readers
discard torn copies and retry at a later poll or read. The module keeps
its last complete settings and calibration for the current publication.

Only the module writes evidence after publication. Its 16-bit sequence
covers the record count, snapshot byte length, up to 16 refusal or
device evidence records of 32 bytes each, and up to 1024 snapshot
bytes. The resident bounds both lengths before using the copy.

The pinned platform sources have no record 0006 device evidence or
hid_snap layout. Pending that format, the DOS module emits little-endian
eight-word summaries. The low byte of word 0 is 1 for a refusal or 2
for a device. Device word 0 also carries the zero-based evidence slot
index in bits 8 through 15. Words 1 and 2 carry the owner and bus
address. For a refusal the remaining words carry reason, step, detail,
second detail and HID IDs. For a device they carry state, protocol,
reason, firmware IDs and interrupt line.

The first 15 records are retained. Subsequent records replace slot 15
once the array is full. The snapshot area's first four bytes hold the
saturating little-endian count of overwritten records. Byte 4 identifies
the device record for the latest snapshot, or FFh if absent. A device
snapshot adds the setup step and transfer status as two little-endian
32-bit words and, when available, the validated 30-byte HID descriptor.
Replacing a record also invalidates any snapshot indexed to that slot.
Input payloads, unvalidated descriptor reads and key state are excluded.

A changed publication retires the previous client before accepting the
new settings. Teardown can emit the old button release even when the
slot is empty or changes during a copy.

| State or event | Required action | Planned fixture |
|---|---|---|
| Resident initializes or platform answers late | Try at init. Retry from INT 08h about once a second until publication succeeds. | Both DEVICE= orders, late menu or INSTALL= load, and repeated failure with spaced retries followed by success. |
| Module sees no published slot | Register the client, log the missing resident once through kprintf, and stay idle. | Repeated polls without a resident, then a late publication. |
| Peer is malformed or first copy is torn | Wait for a valid, complete copy before power-on, reset, mode switch or ring output. | Wrong owner, short slot or block, bad signature or version, invalid bounds, odd sequence, changed sequence and changed slot generation. |
| Complete copy at poll | Start devices after the first accepted copy and apply later coherent settings and calibration updates. Read lock state independently. | First even copy, settings and calibration changed together, torn update retaining the prior copy, and independent lock change. |
| 1605h is accepted or vetoed | An accepted start shuts down the module and releases buttons the resident delivered. A veto leaves delivery running. | Both DEVICE= orders with a held button and a veto with queued input. |
| 1606h returns to DOS | Resume at the next module poll. Reissue the registration from the resident poll after each exit and about once a minute thereafter. Refused registrations retry on the one-second poll cadence. | Deferred resume, platform-only slot clear, retained slot and fresh complete copy after republication. |
| Resident exits | Clear the slot with zero length. | Check the clear call and idle state after the module sees the empty slot. |
| Module publishes evidence | Resident accepts only a complete, bounded copy. | Odd and changed evidence sequence, oversize count and snapshot, boundary-sized payloads and keyboard input absent from evidence. |

The platform must accept a repeat registration with identical owner,
linear address and length without changing the slot or its generation.
This lets the resident repair an externally cleared slot without
retiring the module's client when the slot is still live. A refused
withdrawal leaves the registration pending withdrawal for retry.

The layout fixture compares the C and assembly constants and checks
the block cap. The W2 loader and ring fixtures cover old-loader
refusal, capability admission, relative and absolute delivery, wheel,
full ring and resynchronization after enhanced-mode exit.

## DOS module storage

The flat module image includes its zero-initialized storage. The DOS
link uses the module's memory and string helpers instead of linking
the platform's standalone log ring and allocator. The shared client
build keeps the binary peer evidence and omits the VxD text formatting
that the DOS module previously discarded. The module links four
precision-pad slots, matching the I2C device limit.

The DOS client allocates each owner's terminal scan cache on the first
terminal result and frees it when the owner is stopped. The existing
16 KiB pool limit covers this cache and the other client allocations.
When the pool refuses a cache, the result is reported without caching
it. The VxD keeps its original static cache and text logging.
