# 0010: DOS and Windows 1.x to 3.x non-USB slices

Record 0018 section 3.4 retired the local mixed-image builds in R5. Build descriptions for those images describe the earlier layout.

Status: Proposed (decisions Q27-Q41 recorded)

## 1. Scope and order

See section 4 for the controlling work order, file rules and guest legs.

The roadmap's Order of work supersedes the blanket DOS and Windows 1.x to 3.x
deferrals in record 0001 section 21 and record 0002 sections 19 and 20 for
non-USB work. Read those records with 0006 and 0007 for diagnostics, identity,
control and coexistence. Platform references below are to the pinned platform
sources and its record 0006, and to the 9x host and split-by-function records
under ../from-platform/design/. Each slice uses the existing provenance rules
for arrivals and forks.

| Mode | Work in this plan |
|---|---|
| DOS | Own PS/2 aux, pad and TrackPoint path and INT 33h service when eligible. BIOS retains the PS/2 keyboard. Platform-hosted I2C HID supplies mice, pads, keyboard and plain absolute screen/pen pointer input. Serial touch supplies a plain absolute pointer on one eligible configured COM port, with the Q41 RTC clock. |
| Windows 1.x and 2.x real mode | DOS core, existing keyboard path and early Windows mouse front end when eligible, including the serial absolute pointer with the same RTC clock. DOS configuration utility. |
| Windows 3.0 real/standard and Windows 3.1 standard | DOS core, mailbox and the PS/2 keyboard path. An I2C keyboard requires 8042 D2h injection. Serial touch uses the resident absolute mailbox and the same RTC clock. Win16 settings and wheel front ends where supported. |
| Windows 3.x enhanced | Static RDCHID.386, PS/2 aux and TrackPoint, SMBus pads, I2C HID pointer and keyboard, translated I2C and serial touch, Win16 client and touch helpers. VKD retains the PS/2 keyboard. |

Record 0001 P10 and platform record 0001 question 2 place SMBus pad driving in
enhanced mode. DOS and real/standard mode use the PS/2 side of a dual-bus pad.
Slice 9 amends record 0002 with plain serial absolute-pointer delivery
in DOS and Windows real and standard mode (Q30). DOS I2C
screen/pen support stays at record 0001 P15, including the
absolute-pointer fallback. TouchHoldTime and the translated touch engine
belong to enhanced mode here. The old TOUCHWIN hook is closed by record
0002 (4.2 and P21).

USB on these systems waits for the rdc-usb-dos contract. Task 3.2
covers RDCHID.VXD for Windows 95, 98 and Me and follows task 8.1
under task 8.2. Platform removals 3.7 and 4.6 remain outside this
record. Slice 0 takes task 5.11 as the first change in this repository.

### Device inventory and slice coverage (8.6)

The roadmap goal and task 8.6 make USBWIN 1.3's implemented device set the
completion baseline. Until task 8.6 supplies
docs/device-list.md, the table uses record 0001's parity rows, record
0002's non-USB touch decisions and the current decoders. Reconcile it
with the completed list by USBWIN source path, protocol and ID before
claiming completeness. A later list entry needs an explicit mapping
and a proof row before code. Linux references can supply protocol or
quirk details for a device in scope. Linux-following files retain the
GPL-2.0-only statement and a NOTICE.md row.

| Slice | Device coverage and limits |
|---|---|
| 1 to 3 | PS/2 keyboard stays with BIOS. Plain PS/2 mouse, IntelliMouse and Explorer, Synaptics absolute pads and clickpads, ELAN v2/v3/v4 pads and clickpads, and the carried ALPS v2 decoder. The platform-hosted I2C HID client covers ordinary mice, digitizer pointers and HID touch pads including supported Precision Touchpad reports. The DOS plain-pointer screen/pen route includes tip and barrel/eraser buttons per P15. |
| 4 | The same PS/2 families with the protected-mode callback, plus Intel i801 SMBus with Synaptics InterTouch/RMI4 or ELAN. I2C HID pointers/pads use the platform inventory and supported controllers (P13). Use PNP0C50/ACPI0C50 and validated descriptors or the platform's explicitly supported discovery. NT ALPS and AMD SMBus implementations provide no 3.x proof. |
| 5 | Record 0001 section 19 kinds A to F. Synaptics, ALPS v2 DualPoint and ELAN pad pass-through as supported, standalone IBM and the listed TrackPoint protocol variants, plain PS/2 stick fallback, Synaptics SMBus F03 and the ELAN SMBus stick where the protocol supplies it, and direct I2C HID mouse/pointer collections representing sticks. SMBus cases are enhanced-only. Direct I2C sticks have software controls where a source can be identified as a stick. Other HID mouse collections keep ordinary mouse behavior. |
| 7 | I2C HID keyboard collections, including report IDs, bitmap layouts and the defined boot-layout fallback. Consumer and system controls follow record 0001 section 8.2. The physical PS/2 keyboard remains with BIOS/VKD. |
| 8 | I2C HID touch screen, pen and digitizer collections with supported report layouts, translated in enhanced mode. Preserve the selected mouse fallback. |
| 9 | The serial touch protocols already specified in record 0002 and parsed in twser.c: ELO SmartSet, MicroTouch/3M Format Tablet, PenMount 9000, and eGalax/TouchKit. Confirm the exact controller rows against 8.6. Q30 adds a DOS and real/standard serial pointer on one configured free port. An existing system serial mouse remains on its original path. |

Additional PS/2 signatures, SMBus IDs, I2C quirks or serial protocols
found by 8.6 go into the corresponding slice after their routes and
evidence are recorded. This record adds no new device IDs or protocols.

### Build and evidence baseline

- Use Open Watcom 2 and NASM for DOS, NE and VxD sources, with Python for
  map, DDB, NE and layout checks. Use the Windows 3.0 and 3.1 DDK service
  declarations and driver interfaces for the respective targets, and the
  linker and image fixup used by the static PLAT.386 build as the starting
  point. The current scripts invoke Watcom wlink and pinned fixvxd.py.
  docs/build-and-test.md also names the Windows 98 SE DDK linker for VxDs.
  Verify the static image format and minimum VMM services against 3.0/3.1;
  kit presence or a successful link alone proves neither. For DOS use
  wcc386 for the core and 16-bit DOS tools for the client and installer.
  Set WATCOM, NASM and PLATFORMDIR as the scripts expect. The local kits
  also include the 3.0 and 3.1 DDKs.
- Use the platform pin in src/platform.commit and the interface inventory
  in src/include/platform-files.txt, with the pin check. Use the test
  records named below as the implementation baseline.

- src/dos/build.cmd and build-win.cmd build the PLAT-named move checks.
  The images include platform code and are marked DO-NOT-SHIP. See
  ../testing/dos9x-move-build.md and ../testing/rdchid-vxd-slice2.md.
  Existing host readings for the loader, ring, wheel, life cycle, I2C
  client, diagnostics, TrackPoint and touch, and platform module tests,
  give fixtures and baselines. The 9x guest readings apply to 9x.
- For host tests, use the staged C fixtures under src/vxd/test and
  src/core, the pinned platform loader/ring fixtures, and Python checks.
  Use gcc for the portable host harnesses as their scripts specify.
  Add per-target build gates so the DOS and enhanced suites can run
  without invoking src/vxd/build.cmd or build-win.cmd or linking any 9x
  image. Preserve the common source contracts for task 3.2.
- Guest rows below are owed readings on overlays, to be recorded under
  docs/testing/ with image, mode, model, and observations. Record a
  single emulator reading as such. The existing RDCHID guest rig and
  I2C AML fixtures are starting points, with mode, services and device
  discovery checked for each old guest before reusing an expectation.
  No keyboard bytes in any log or diagnostic, including screen, serial,
  refusal records, evidence, snapshots, reports or guest artifacts.
  Keyboard assertions record only an independent pass/fail verdict.
  All new user-visible strings, including installer and log messages,
  must enter the owning slice marked DRAFT until approved.

## 2. Slices in dependency order

### 0. PS/2 controller command-byte reply (5.11)

The command-byte change and caller recovery have host readings in
[task 5.11's test record](../testing/kbc-command-byte.md). The local
gate exercises a valid reply, late non-aux input, aux output and
timeouts. On an ambiguous reply, `ps2_start`, `aux_start` and
`aux_reprogram` retry once. If ambiguity persists, they leave the
command byte untouched and decline the attempt without reporting a
missing controller or storing a persistent refusal. The test record
states the AT bit 3 limit and the outstanding full VxD gate at the
platform pin. The rdc-usb-dos follow-up and coexistence contract are
separate.

Cleanup drains any outstanding 20h reply within its budget and sends
AEh with bounded input-buffer waits and one retry. Cleanup ends in the
current call.

Cleanup rechecks the input buffer once after its two keyboard-enable
attempts. The DOS hand-over adds one more wait for keyboard enable.
An input buffer that is still busy at the closing sample of the last of these waits is treated as a dead controller.

Retry DOS setup declined for an ambiguous reply from the resident poll
at most once a second. Keep the parking retry deadline separate from
the initial grace period. While parking is pending, defer DOS
reprogramming and protocol-loss recovery. Keep a pending BIOS
reprogram request until the DOS path can service it. A deferred
setup retry may claim the pad only in DOS or when the Windows standard
mode mailbox or aux client owns the path.

In the DOS build, route DOS probe diagnostics to memory-only state.
Drop the DOS touchpad-started and parking-success log lines. Keep
startup and parking outcomes as memory-only state fields for the
slice 6 collector to read on request. Never push those fields to the
log. DOS pad setup, including the reachable probe, parking and BIOS
reprogramming paths, must produce a byte-identical log with and
without ambiguous controller replies. Compare complete log bytes at
fixed checkpoints with the same pad and poll schedule for quiet,
transient-ambiguity and sustained-ambiguity cases.

`ent_shutdown` drains pending keyboard replay within a bounded interval.
It refuses handoff only for a dead controller and retains DOS ownership
on that refusal.

DOS enhanced-mode entry is refused if keyboard close exhausts its recovery
budget, during setup or after the pad reset. The keyboard interface can
then stay disabled in DOS until restart. An input buffer that stays busy
for longer than that budget is treated as a dead controller.

Hand-over sends F5h before the reset whether or not its acknowledgement is
read, because a packet byte already in flight is often read in its place.
The reset follows a 4 ms aux quiet window. If the pad did not take F5h,
stream bytes can make the reset reply unreadable; the attempt then counts
as failed and the pad is left in its mouse mode or to the next owner's
reset.

DRAFT messages

- "Cannot hand over PS/2. The keyboard controller is not responding."
- "dos: Windows standard mode drives the PS/2 mouse, touchpad reset failed" (retired).

### 1. Loader spike and DOS I2C module contract (0.3, 3.1)

Start this spike after the first PS/2 work in section 4.

Start with the arrived DOS loader sources (winstor.asm, win30x.inc,
dosent.asm, platdos.c and core/corent.c). The PLAT move check links
the platform modload and evring sources and has the capability extension,
module entry points and /M: plumbing. It is evidence for the host half.
The winhid DOS loader identity, reader, module artifact and paired
ownership proof are missing. The PKG_HID I2C core calls used for the
VxD are flat service calls and cannot be carried into the DOS core.

Spike A-prime from record 0001 section 7.5 first. The platform loads the
winhid I2C client using its published .MOD ABI and supplies bus, options,
timing, allocation and event writer services in that address space.
The module owns its report parsers and engine for its devices. It marks
each stream with a source id and publishes to the platform's resident
event ring. Winhid alone consumes the ring in its serialized INT 08h and
INT 28h poll and delivers through its pointer/keyboard paths. Neither
DOS core calls a far pointer into the other core. Accept the request
queue fallback only after a failed spike and a separate design amendment.

| Ring state | Rule |
|---|---|
| Absent or incompatible | Discover via platform signature and AL 08h with validated version, capability, extension and bounds. Leave the independent PS/2 path available. |
| Running | Use pinned winring.h and platform record 0006 section 4.3. The writer publishes each entry before advancing tail. Winhid owns head and delivers full pointer levels and wheel deltas as described under Ring reader (slice 2). Key delivery follows in slice 7. |
| Overflow | Follow platform record 0006 section 4.3. Q27 requires a platform amendment for reserved slots and explicit resync before positive admission. |
| Enhanced hand-over | Stop DOS writers and delivery before VxD admission. Standard mode keeps the DOS path running. On enhanced exit use the generation/reset acknowledgement, discard stale state, release synthetic holds and resume from fresh source state. |

Agree any missing ABI details before product code, including module options
and refusal/evidence transfer (slice 6), special-key framing and the BIOS
keyboard-state return path (slice 7). Treat platform input markers,
including the in-tree I2C capability in record 0007, conservatively.
The earlier pin 32c99db7 reported platform 0121h, with BUS and DOS
RING/EXT markers.
Record 0007 section 14 requires 0122h and a defined bit 4 to establish
whether an in-tree I2C HID client is present on the VxD path. The 9x
host reading used a synthetic 0122h table for positive attachment.
**Agreed platform dependency.** Platform record 0007 at dev 053f307,
section 8.4 and step 1c, assigns the Step A /NOKBC change to the
platform. Under /NOKBC the platform cedes PS/2 ownership, performs no
8042 or aux I/O, and puts its in-tree DOS I2C pointer input into the
event ring through ring_put_pointer (platform record 0006 section 4.3).
At the earlier pin 32c99db7, plat_mouse and plat_mouse_abs returned under
OPT_NOKBC and the ring writer was available only to modules. The current
pin f139a25 reports 0122h and its DOS /NOKBC path publishes the I2C pointer
on ring source 10h. Ring reader (slice 2) defines the resident integration.
Provider checks on the pinned images remain open.

The DOS move-check loader and core retain the pre-Step-A 8042 injection
path. The loader publishes 0121h and 8000000Fh (VALID, INPUT, BUS, RING and
EXT), and the core returns 0121h from WINF_INFO. Check the loader stores and
the core info response against these wire values in the host suite. The
move-check VxDs continue to report 0122h and 80000013h.

Winhid takes 8042 and aux ownership in Step A. Slice 1 supplies the
winhid ring reader for the spike. Its serialized DOS poll drains the
ring and delivers through the aux, BIOS callback, INT 33h, mailbox and
wheel-key paths. Slice 2 integrates that reader into the resident
before packaging the hosted module. Prove the switch and published
markers on the actual pinned images. An unknown or incompatible
configuration fails closed for I2C and leaves the independent PS/2
path available. The later platform removals stay in Step B.

Tests and kit: DOS core/loader tools and pin as above. Extend platform
tmodload/tring and capcheck/ringcheck coverage for bad imports, bad layouts,
dual load order, full ring and partly completed mode switches. Add
idle resync coverage against the agreed Q27 amendment. Prove zero
platform 8042 and aux I/O under /NOKBC and winhid delivery of relative
and absolute I2C streams with wheel input while its PS/2 pad is active.
Include rdc-usb-dos coexistence and check the platform's delivery path
without /NOKBC.
Use MS-DOS and FreeDOS with synpad plus dw-i2c-pci and i2c-hid kind=ptp
or mouse, a compatible AML fixture or supported discovery, and Windows
3.1 standard and enhanced entry/exit. Measure conventional/upper and
extended memory separately, XMS and VCPI where available, and read the
multiplex and hand-over with both drivers present. The spike gates the I2C packaging part of slice 2, DOS I2C in slices
6 and 7, and the paired platform and winhid reading in slice 11.

### 2. Resident DOS split and settings (3.1, DOS 3.4)

Vertical wheel input reaches DOS programs through a mouse driver using
four-byte BIOS packets where the BIOS supports them. When RDCHDRV.SYS can
verify the IRQ 12 chain and wheel-to-key conversion is enabled, the wheel
can send Up and Down cursor keys.

Failed-INIT cleanup via INT 2Fh AL=0Bh is a private bootstrap call
between RDCHDRV.SYS and its own inactive resident. Q40 covers public
requests. The loader presents the package image identity, header
revision and private token. A mismatch returns a refusal before any
DOS or XMS work. The resident still requires idle DOS and retains the
device header after cleanup. Host admission and rollback fixtures cover
the loader request, differing identities and revisions, and a missing
token.

Reduce the existing DOS loader fork into RDCHDRV.SYS and RDCHCORE.BIN
for the PS/2-only build first. After the slice 1 spike, integrate its
Step A ring reader against the required Step A platform pin before
packaging the platform-hosted I2C client. The resident requires a 386
or later. The loader checks the CPU before entering the core and issues
a typed refusal on earlier CPUs.

Message (decided by the maintainers)

- "RDCHDRV.SYS requires a 386 or later."

Preserve XMS/VCPI entry, polling, aux IRQ, mailbox, BIOS INT 15h C2h
handling, 1605h/1606h hand-over and the Windows 3.0 compatibility path.
Install the slice 9 RTC hook once at resident start under Q41. Use
the existing chained INT 8 path for periodic RTC checks and for
receive polling when Q41 admits the degraded route. Retain
pinned framework files by reference. Gate maps against platform I2C
controller, AML, GPIO, PCI relocation, SMBus, USB and block code in
the DOS core. Audit the module's import list separately. Use the new
winhid signature and discover a free multiplex slot with collision and
old-answer checks. Agree its request ABI under Q40 before implementation.

**A key that waits when enhanced mode ends.** The core takes the PS/2 port
back at the exit of enhanced mode. Its first controller transaction saves a
scan code that waits in the controller and puts it back later (D2h). The
keyboard sends its next codes as soon as the transaction ends, so a saved
Shift press came back after its own release and Shift stayed down: traced byte
by byte in emulated Windows 3.0 and 3.1. After the lower 1606h handlers and
before it looks at the routes, RDCHDRV.SYS therefore opens the interrupts for
as long as an open IRQ 1 is pending and the controller holds a keyboard byte,
at most 4000 times, with IRQ 12 shut meanwhile, and the keyboard interrupt takes
the waiting code in its order. Without such a key, and while IRQ 1 is masked,
nothing is opened. Nothing but the controller's status is read. A code can still
be saved and put back late when it comes in after that wait, waits behind a
pointer byte or while IRQ 1 is masked, or at a refused start (1605h), so the
wait does not cure the stuck Shift. No reading says how much it helps: the
first counts pressed Shift again before they looked, which hides a stuck one.
[Issue 0004](../issues/0004-shift-stays-down-after-enhanced-mode.md) has the
readings and a proposed full cure, which is not written.

#### Ring reader (slice 2)

RDCHCORE.BIN adds rdchring.c and takes the ring constants from the pinned
winring.h. The build links the reader and the map check lists its object.
The core calls it from ent_poll after kq_move and before the 40 ms pad
tick. The resident's serialized do_poll is the sole reader. The
INT 08h and INT 28h polls and the platform writer are serialized with
interrupts disabled on one CPU. The enhanced Windows and VxD gates
suspend DOS reading.

The resident passes the linear address of rdch_plat_link in
core_params.reserved[0] at FN_INIT. A C header and a resident include
define the 20-byte layout. In order it holds state (0 none, 1 attached,
2 refused), version, capabilities, refused_opts2, link_seq, ring linear
address, segment and offset. Capabilities and the linear address are
32-bit. The other fields are 16-bit. Each link change advances link_seq.
The loader keeps its IRQ 12 and INT 15h vector words in DOS-private storage.
Header revision 3 uses RH5C because the loader publishes an additional aux
route result. Header revision 4 uses RH6C for the ring-only FN_SHUTDOWN
argument 2. Mixed loader/core pairs fail before INIT.

The W0 scan gate runs first. This slice enables its /NOKBC admission
branch for valid INPUT builds at 0122h or later with the options field
present. Verify that each field fits in the control block's segment
before reading it. Common discovery requires VALID, EXT and RING. The W0
floor already covers WIN_RING_MIN_VERSION, so the INIT notice names the
capability check. Every DOS build mode checks the compiled control block
size and opts2 offset against the assembler layout and assembles the
admission floor assertion before publishing either artifact.

##### Unverified platform IRQ 12 chain

The pinned platform returns its code segment in ES from INT 2Fh AL=00h.
Its INT 74h handler chains first. At f139a25 it begins with the standard
interrupt-sharing header, with the short jump, predecessor and KB
signature. Older 0122h builds had an opaque INT 74h entry.
The W0 gate requires INPUT clear or effective /NOKBC (platform record
0006 section 7.2). At both INIT checks, a sharing chain through the admitted platform that
reaches the BIOS region is accepted without latching the guard. A headerless platform can still
be admitted for ring input with the guard latched.

At INIT, latch the aux route as unverified when the walk stops at an
opaque handler in the admitted platform's segment. An unrelated non-BIOS
handler still fails the INIT route check. At runtime, once the platform
is admitted, latch the guard for the resident session if the walk stops
in the admitted segment or exhausts its eight-hop budget. The walker
reports exhaustion separately from the opaque handler's segment. A
stop in another segment, including segment zero, leaves the ordinary
foreign-route retry in place.
While the route is foreign, defer live-pad reprogramming and parking
without a controller transaction or a spent park attempt. Keep the DOS
claim and pending work so polling can service the pad when the route
clears. Host fixtures count controller accesses across the hook and
verify reprogramming and parking after its removal. The 16-bit walk
fixture checks recovery after stops at segment zero, including through
a sharing header, and a persistent latch after eight hops.

When enhanced Windows starts with an admitted platform and a foreign
IRQ 12 route, take the ring-only hand-over without a local route veto or
display notice. If the guard has not latched, retire the pad claim in
software for this hand-over and retry PS/2 acquisition when Windows exits
and the route is clear. The pause performs no controller I/O. Keep the
resident keyboard queue and the core spill queue through the lower
1605h call. A lower veto returns to the same DOS keyboard consumer.
Once the replay route permits it, deliver the resident bytes first and
refill from the spill queue in order. On acceptance, discard the
resident queue in software and keep the spill queue paused until enhanced
exit retires it before DOS polling can refill the resident queue.
Preserve any owed command-byte rollback or keyboard reopen for a lower
1605h veto. Retry that cleanup even if pad acquisition is disabled, and only
after the IRQ 12, INT 15h, VxD and INT 33h checks all permit it. On
enhanced exit, retire the old controller transaction and its staged
bytes in software before considering reacquisition, even if the route
is still foreign. The next transaction reads the current command byte.
Host fixtures cover plain DOS hook removal, both runtime latch cases,
and both outcomes of ring-only startup with the shipping 8042 code,
including a command byte changed by Windows. The keyboard fixtures
deliver a Shift make to DOS before startup, put its captured release
in the spill queue behind resident bytes, and check replay after veto
and hook removal. They also check that acceptance discards the queued
input without controller I/O.

With the guard latched, keep INT 15h C2h tracking and the ring's BIOS
callback and mailbox routes. Decline PS/2 ownership and reacquisition,
and retire any prior DOS pad claim in software without controller I/O,
including replay, cleanup or D2h wheel-to-cursor-key injection. A runtime
latch keeps the resident keyboard queue and core spill queue parked in
order. A captured release stays queued while the replay checks refuse
delivery. The mailbox still carries vertical wheel deltas.

For DOS programs, vertical wheel input reaches a mouse driver
using four-byte BIOS packets where the BIOS supports them. It reaches
programs as cursor keys when the resident can verify the IRQ 12 chain
and wheel-to-key conversion is enabled. A three-byte BIOS
client has no wheel output under the guard. On SeaBIOS, CuteMouse 2.1
beta4 used C205h with packet size 3 and wheel_ctl was 0 on both MS-DOS
6.22 and FreeDOS 1.4. Its BIOS wheel detection (/O) failed there.
Drain pending BIOS packets in real mode before completing the pad
release and ring pause for 1605h. Mask IRQ 12 at the slave PIC (port A1h,
bit 4) across each INT 15h C2h callback so a callback that enables
interrupts cannot be reentered through the BIOS IRQ 12 handler. Restore
only the saved IRQ 12 mask bit after the call. The ordinary ring resume
still applies. Host fixtures check a captured keyboard release at the
runtime latch and a callback that enables interrupts with IRQ 12 pending.

The sharing header identifies the predecessor. Apply the existing
ownership check to the predecessor at INIT and require reachability of
RDCHDRV's exact handler at runtime. Host fixtures cover both load orders,
controller I/O exclusion, Windows startup and continued ring delivery,
including the opaque hook and walk-budget cases at runtime.
Guarded wheel fixtures cover three-byte and four-byte BIOS clients and
the mailbox. A 16-bit fixture checks the last complete sharing prefix
and handlers whose signature would straddle or wrap the segment limit.
The INIT rejection fixtures establish W0 admission or absence before
checking a foreign or unadmitted vector.

Query INT 2Fh AL=09h at the admitted mux.
Require AX=0 and a non-null ES:DI. Validate the RDCP signature, version 1,
size 32 and the zero sum of sixteen words (platform record 0006 section
4.1). Query AL=08h at the same mux and require AX=0 and a non-null,
word-aligned ES:DI. Check the ring signature and version, minimum header
and entry sizes, count at least two, and head and tail below count. Check
the indices under the same interrupt exclusion as link publication. The
extension and the complete ring (header plus count times entry size)
must fit in their segments and below linear 100000h. An exclusive end of 100000h is valid.
Version 1 accepts larger entries and skips the extra bytes. A failed
check leaves the link absent. INIT reports the reason through the
resident BIOS notice path. PS/2 stays independent.

Page table 0 in rdchdrv.asm is identity-mapped in raw mode. Under VCPI
it uses the server's first page table from INT 67h AX=DE01h. The core
can therefore reach the published linear address in conventional and
upper memory as the V86 code sees it, including across page boundaries.
The guest leg reads PLATDRV.SYS in upper memory under EMM386.

If no platform answers at INIT, repeat the scan and gate in INT 28h
with interrupts enabled on the private IRQ stack, at most once per 18
timer ticks. Reserve the stack before enabling interrupts. Stop after the first
platform answer, including a failed ring check or gate refusal. A late
gate refusal publishes the platform's second option word in refused_opts2,
sets state 2 and advances link_seq with interrupts disabled. Use zero
when the word falls outside the reported control block or its segment.
An attached link sets refused_opts2 to zero. The build checks the
assembler layout and ring floor against the pinned winapi.h.
The late retry leaves the display alone. Record 0017 section 3.3 uses
this retry for the peer slot in W2.

| Reader state | Action |
|---|---|
| None or refused | Leave the ring alone. A changed link_seq makes the reader check the current link again. |
| Attached | On fresh attach set head to tail and remember generation. Drain in order, at most count entries per poll, taking each whole entry before advancing head. |
| Detached | A lost signature, changed layout fields or out-of-range index releases the ring sources' holds and logs once. Make no further ring writes for this attachment. Wait for a changed link_seq. |
| Reset | RESET or a changed generation clears both indices and acknowledges RESET. Remember generation, release ring holds and clear absolute seeds. The platform can then queue resync. |

The reader writes head only in normal operation. During reset the
writer is quiet and the reader may zero both indices and clear only
WIN_RING_RESET. Entries and all other header bytes belong to the writer.
On the callback route, back-pressure leaves the next deliverable entry
in the ring until pending motion is flushed and the packet queue has a
free slot. Compare against the pending aggregate when one exists.
On the mailbox route, one publisher serves both sources. It advances
mb_seq and sets mb_flags bit 7 only with bit 7 clear. RDCMOU.DRV reads
on a change of sequence and clears bit 7 with the press latch. Relative
motion and vertical wheel accumulate for the unread publication.
A queue of eight aggregate levels preserves the order of changes from
both sources, publishing one level per read. The ring waits when the
queue is full. Admitted ring levels stay in order. If the pad changes
the aggregate with a full queue, it may coalesce only into a pad-owned
newest slot. Otherwise keep its latest level pending behind the queue
and promote it before admitting another ring transition.
The BIOS route also stages up to eight levels before packet delivery.
If the pad overruns either staging queue, only the latest level beyond
the staged levels survives. A return to the last staged level cancels
that pending level.
An absolute sample normally waits for the previous publication and queued
levels to be read. If the unread publication is ring-owned absolute, the
aggregate button level is unchanged and no levels are queued, a newer
sample overwrites the coordinates in place. The sequence, bit 7 and press
latch retain their published values. RDCMOU.DRV reads the latest
coordinates for that publication and clears bit 0 after reading them.
Relative X/Y waits in the core while bit 0 is set. With unchanged levels
and a reader poll for each batch below the writer reserve, a delayed
mailbox read adds no ring backlog or loss.
The writer's reserve and all-source resync handle a full ring.
Log changes to lost at most once a second per attachment with a fixed
message, and remember the reported count so a quiet writer is not logged
again.
All poll-time ring diagnostics use the same sink with screen output
suppressed, including under /S. INIT discovery retains the BIOS notice.
Reset or detach retires ring levels and seeds before synchronizing a
new route. The release for an existing route follows its output order.
Separate pad and ring accumulators let the reader discard unflushed ring
motion while keeping pad motion. It also clears bit 0 of an unread
absolute publication owned by the ring.

Track eight sources by id. Each keeps its full button level, last
absolute position, seed validity and fractional carry. Consume and
count further source ids, key entries and unknown kinds. Log skipped
key and unknown kinds once each per attach. K2 adds the key route.
A resync replaces the source level and clears its absolute seed. It
carries no motion. Record ALL_KEYS_UP without key delivery.

One delivery function serves the pad and ring sources. The delivered
level is the OR of the pad level and every ring level. Relative input
is signed, with right, down and wheel up positive. Apply mouse_speed
and the existing ps2_flush. Apply wheel_to_keys only when wheel_ctl
bit 0 is clear, the guard is clear and the loader publishes a clear
route verdict. That verdict includes reachability of the resident over
IRQ 12 and INT 15h. The loader publishes a fresh verdict before FN_IRQ
as well as FN_POLL. IRQ 12 compares the current INT 15h segment and
offset with the last verified address. The BIOS probe stays at task
level. While a temporary foreign hook blocks the route, the mailbox
and four-byte BIOS callback still carry the wheel delta.
No cursor keystrokes are queued for that event or replayed after the
hook is removed. A fresh event can convert when the clear verdict
returns. Host fixtures check both native routes across this interval.
The resident IRQ fixture changes either half of the INT 15h vector
after a clear poll and delivers a pad notch before the next poll. It
checks native delivery and an empty keyboard queue with zero injected
bytes until a task-level probe verifies the replacement.
For absolute input, the mailbox takes the full unsigned coordinates
and sets mb_flags bit 0. The callback route seeds on the first position
without motion, then divides deltas by 64 with per-source carry and
acceleration off. Both routes carry buttons. The mailbox and four-byte
BIOS packets carry the vertical wheel.
DOS consumes horizontal wheel input without a route. With neither
mailbox nor active BIOS callback, consume and count entries, keep
levels and drop motion. On a route change, including with an empty
ring, clear every absolute seed and publish any held aggregate on the
new route. The core samples both consumer generations each poll and before
enhanced shutdown tests output capacity or flushes queued levels.
Callback retirement drops
the old packet and delivered-level state and clears the BIOS seeds.
Mailbox retirement clears staged levels, the unread publication and
absolute state. The new mailbox receives the current aggregate with a
fresh sequence that skips zero. The pad alone still requires aux_state.
Both pad and ring relative input use the shared mouse_speed seam, which
is a no-op in this build of winlib.c.

Standard parking and live pad fallback release the pad slot when the
output route has room, preserving levels held by ring sources. A late
gate refusal blocks reacquisition for the rest of the boot. If the
refused platform reported /NOPS2 or /NOTP, DOS parks the pad in mouse
mode. Otherwise DOS drops aux ownership, pending controller cleanup and
replay without further 8042, aux or PIC I/O and publishes the pad
release through the shared output path. A short control block takes the
same no-I/O path. Host fixtures check parking, release and controller
access with the pad acquired and with acquisition pending. The DOS core
logs the refusal once through kprintf with screen output suppressed,
including under /S.

When IRQ 12 chains to the old BIOS handler, count nested calls around
the chain. aux_deliver leaves packets queued while the count is nonzero.
The owned pad path still handles its own IRQ bytes. A refused link
stops IRQ 12 capture and chains to the BIOS. The resident keeps tracking
INT 15h C2h callback registration. The ordinary packet drain can deliver
the final queued release to the current callback. On C207h replacement
or unregister, discard pending packets before storing the new pointer.
The resident publishes aq_cbgen and aq_mbgen immediately after aq_routes.
Advance aq_cbgen on successful C207h registration, BIOS enable-state
changes, loss of registration knowledge, and when dropping queued callback
packets. Advance aq_mbgen on
AL=03h changes to the mailbox enable flag and on standard-mode entry and
exit. Only the current registration can receive a final packet.
During the DOS pause and hand-over, apply the same successful BIOS call
updates for calls that reach the resident. C207h records the replacement
or unregisters the callback. C200h changes the enable state while keeping
the registered address. C201h reset and C205h initialization disable
delivery, and C205h records the packet size. The hand-over still gates
packet dispatch. If the INT 15h probe after the lower broadcast handler
cannot establish reachability, retire the address, enable state and queued
output. IRQ 12 or INT 33h ownership alone does not retire the callback.

At enhanced startup the resident vetoes a reentrant request during the
old IRQ 12 handler before invoking FN_SHUTDOWN. Otherwise it calls
FN_SHUTDOWN before chaining INT 2Fh 1605h. The core queues a neutral
packet for the active BIOS callback after pending output. If the packet has no room, return 3 and
resume polling with CX=1 and no notice. The resident drains the neutral
packet before hand-over. Clear the mailbox for enhanced mode without
waiting for a read and keep its publication available for rollback.
Keep source levels, seeds, head and generation during the pause.
The resident calls FN_RESUME after a lower-handler veto and on enhanced
exit. EBX bit 0 marks the lower-handler veto. Bit 1 marks a failed PS/2
route check, including an occupied INT 33h vector. If the thunk cannot
enter the core, keep the reason and retry FN_RESUME at the next safe
DOS poll with a fresh PS/2 route check. Finish the resume on core
return 0 or 1, with return 1 deferring PS/2 reacquisition. FN_POLL can
then run with foreign PS/2 routes, subject to both the enhanced
hand-over and VxD gates. After a veto,
the pinned writer has issued no reset and the reader continues from the
same head and generation. Link the SIS only after acceptance. On
enhanced exit the reader acknowledges the platform reset through its
normal reset path. The first poll then publishes an initial level for an
enabled mailbox so a surviving reader sees the release even after a neutral
RESYNC. On lower veto, a stopped pad releases its slot before the DOS
consumer resumes. A replaced consumer is seeded with the remaining ring
levels after the stopped pad slot is retired. A veto restores the mailbox
publication for the same registration with a fresh sequence if unread, so
a timer read during the pause cannot consume the restored publication's
sequence. Both returns resume the ring and pointer output. The core
retries PS/2 reacquisition through its normal route checks. Standard mode
keeps the ring live and uses the mailbox.
Failed INIT and the private AL=0Bh cleanup leave the link unpublished
and the entire ring untouched. RDCHDRV.SYS has no unload.

Host fixtures use the pinned writer with the resident core. Replace the
mailbox or BIOS callback during a lower veto after consuming a pad press
and check the replacement output. Check the loader contract with a moved
opts2 field and with an admission floor below the ring minimum. Cases are
rel, abs, order, merge, overflow, reset, attach, absent, vanish, key,
source9, noroute, writes, shutdown and single. Resident execution
fixtures cover discovery and refusals, link fields, idle retry, the
IRQ 12 callback guard, poll serialization and failed INIT cleanup. The
loader admission fixtures check /NOKBC in both branches. Record the
before and after readings in [s2-ring-reader](../testing/s2-ring-reader.md).
The Windows 3.1 standard-mode mailbox guest reading is owed by slice 3,
which builds the Windows 3.x RDCMOU.DRV with the RDCHDRV mailbox binding.
Until then the mailbox route stands on the host fixtures that model
RDCMOU's read.

The arrived hostopt.c parses switches and the mailbox and mouse speed
seams exist. Add the canonical RDCHID.INI reader beside the driver,
shared bounded parser and defaults writer. Limit INI keys to 63 ASCII
characters, excluding the terminating NUL, and reject overlong keys. Resolve how the static image gets this same file,
including a static-only install, before coding (Q33). Use [RDCHID] and Device<n> settings and the
record 0001 sections 12.2 to 12.4 precedence. Honor boot overrides,
the one-release [PLATDRV] fallback for input settings, and keep /NOI2C,
/NORELOC and /ALL4G with the platform. /NOHIDI suppresses the client
only, including the platform-hosted copy via the agreed option seam.
Cover Ps2MouseRate, Ps2MouseResolution, MouseSpeed, MouseAccel, swap
and invert, /SPEED and the remaining U2 switches. Read and validate a
complete bounded settings set before publishing it. The utility
persists settings, and live requests apply only supported fields. A
failed live update must preserve a usable previous running state and
report what is pending for restart. Document each value and its writer.

Use one active aux and pointer owner at a time. Start with no hardware
claims, validate conflicting residents and routes, then acquire and
publish. On failure unwind resources in reverse order. The DOS core
parks/reprograms the pad as the inherited 3.x standard or idle fallback
requires. On enhanced entry quiesce DOS input callbacks and polling
and release aux IRQ ownership before Windows takes over. Keep RTC
clock maintenance under Q41. On exit restore DOS in the opposite order.
Require the local slice 0 result before relying on a captured command byte.

Route ownership. DOS owns the aux route by its own claim: the pad it
acquired and published. Live reprogramming, standard-mode parking and
ordinary hand-over use the published IRQ 12, INT 15h and VxD verdict.
Acquisition and pending command-byte restore or rollback also check
for a live INT 33h handler. This full route check also applies before
any controller begin that would retry a saved command-byte write or
keyboard reopen, even when the pad is still live and no pad rollback
is pending. A blocked reprogram stays pending, and ordinary hand-over
returns route busy. Host fixtures register a BIOS callback and occupy
INT 33h with a verified route, then check a single live reprogram and
successful hand-over or parking without cleanup owed. Separate cases
stall a live reprogram begin and check that reprogramming and hand-over
leave cleanup owed with zero controller access while INT 33h is
occupied, then finish after the vector clears. IRQ 12 counts as
reached when the vector is the
resident's handler or leads to it through interrupt-sharing headers
(a short jump, the next vector at offset 2 and the signature KB at
offset 6). The full eight-byte prefix must fit in the segment before
any header bytes are read. A handler above offset FFF8h is opaque.
MS-DOS 6.22 with its default STACKS and FreeDOS 1.4 install
such headers on INT 74h after the device drivers have loaded, so
vector identity alone would find another owner on both. INT 15h counts
as reached when a private probe (AX=C2F0h with the installation
signature in BX and CX, not a BIOS C2h subfunction) last returned from
the resident's handler with the same segment and offset at entry and
return, and the vector has remained at that address since. The default
MS-DOS 6.22 AUTOEXEC.BAT loads SMARTDRV, which hooks INT 15h without a
sharing header and passes C2h calls on. The probe runs at DOS idle when
the vector has changed, and at the enhanced startup and exit
broadcasts. A signature mismatch or a vector change across the call
clears verified INT 15h reachability. The last attempted address stays
the entry vector for idle throttling. With a live pad and a clear IRQ 12
route, enhanced startup refuses that route before any 8042 access. A
later successful probe can verify the same vector again. A program that
covers INT 74h without a sharing header is treated as another owner.

Header revision 6 (RH7D) pairs the loader and core that share the
reset generation, its IRQ queue tags, the FIFO loss state and the BIOS
call timestamp.

Following a successful BIOS reset or initialization, the DOS resident
decodes three-byte relative reports for the current BIOS callback or
Windows mailbox. It keeps the reset boundary in the IRQ queue so a
partial absolute report cannot carry into relative framing. A BIOS
enable call extends the quiet interval without changing the format on
its own. At the first safe service after the 150 ms quiet interval, the
resident starts pad setup without waiting for the regular poll. Route
and controller-ownership checks still apply. The resident switches back
to absolute framing when its own stream-enable command is acknowledged.
The first disable transaction routes reply-valued relative payload bytes
through the report decoder until the packet boundary. It waits for a
following AUX byte before treating an ambiguous reply as report data.
If the frame stalls, it drops the partial frame and retries the disable
command once. Successful setup carries the relative button level to
absolute F4. For a Synaptics pass-through pad, the relative report
combines both sources. The first absolute pad or stick report resolves
that provisional level, and later reports update their own source.
If the raw FIFO fills, the producer stops appending and records the
generation and number of dropped bytes modulo three. A relative
consumer skips to the next complete report and takes its button level
from that report. An absolute consumer retires the pad and stick level
and reports input loss to the decoder. It drops the damaged stream
until pad setup restores framing at absolute F4. The next safe service
with a live route can start setup without a BIOS reset. Recovery on an
absolute or discarded stream, including recovery after repeated bad
frames, sends F5 and drains the report tail and any leftover ACK with
the same bound as the reset path. The probe then starts with its own
disable command.

Host fixtures exercise the controller reply, both pointer routes after
FIFO loss, and one drain containing bytes from different BIOS resets.
The reset-window guest leg requires an INT 33h observation marker in
the same relative stream interval as the injected motion.

INIT refuses a sharing chain that ends at the BIOS with no admitted
platform hop. A headerless handler at segment F000h or above is
classified as BIOS, including one installed in an upper-memory block.

Limits of these rules. A sharing header is trusted as pass-through: a
handler that carries one but serves IRQ 12 itself without chaining is
read as transparent; for acquisition the INT 33h check remains, and at
hand-over a wrong reading only means DOS hands over normally. The probe
proves only that unknown C2h subfunctions are passed on; a program that
serves subfunctions 00h to 07h itself and chains the rest looks
transparent. The INIT rule below cannot see a client that registered
with the BIOS (C200h, C207h) before the driver loaded, has no INT 33h
handler and stays idle during the confirmed transaction. The idle probe
is not repeated while INT 15h keeps the last attempted vector, even
after a failed probe. The resident host fixture switches a wrapper from
chaining to bypassing at the same address before 1605h, checks route
refusal with no controller access and no idle reprobe, and then checks
that a passing startup probe restores the route. The fixture also
changes either half of the vector after the resident returns the probe
signature. Startup must refuse with no controller access. Idle tries
the bypassing replacement once, and a clean startup probe restores
the route when the replacement starts chaining.

Enhanced startup shows the slice 0 controller message only for a
controller that does not close. Every other refusal that can persist
also shows a message: another owner of the route (with the pad live, or
with a command-byte restore or rollback pending, which is kept) and a
core that could not be reached. A transient state (a BIOS pointing
device call or an IRQ in progress, a pending delivery) refuses without
a message. A failed close whose rollback completes at once is retried
once before the controller message. A pad that does not take its
protocol on a responsive controller does not refuse the hand-over, as
in slice 0. With the pad live, the IRQ 12, INT 15h and VxD rules
decide the startup refusal; a live INT 33h handler refuses it only
while a restore or rollback is pending, since a DOS mouse driver served
as a BIOS pointing device client must not block Windows.

Return from enhanced mode. Every hand-over records that DOS left its
aux route. On exit, with the route checks above holding, the core takes
an enabled aux route through the claimed transaction, as standard-mode
parking does: the route DOS left, or one Windows left enabled after a
clean hand-over. It keeps the aux bits and PIC masks saved before DOS
first took the route, and retries a failed reacquisition each second.
A return whose pad probe fails puts back those aux bits; so does the
next hand-over when the return never reached the controller. When ambiguous
command-byte reads or a failed pad reset leave the aux route enabled at
hand-over, IRQ 12 and the cascade stay open so the BIOS handler keeps
reading aux output ahead of the keyboard. In the ordinary hand-over,
keyboard bytes left in the resident queue after its replay budget stay
queued through the lower 1605h call. A lower veto lets DOS replay those
bytes in order as the route permits. A lower acceptance discards them
in software without controller I/O, as in ring-only hand-over. On
enhanced exit, the core drops its remaining spill bytes before DOS
polling resumes. Host fixtures hold the controller output buffer full
through the ordinary replay budget and check both lower decisions.

Enabled aux route at INIT or on a deferred acquisition. With the route
checks holding, no aux output captured during the confirmed
transaction and both PIC lines (IRQ 12 and the cascade) open, no other
owner is evident and the core takes the route through the claimed
transaction; the aux bits it found are the ones restored at hand-over.
Otherwise it leaves the route alone and retries each second, so a
later release is picked up.

Host fixtures cover each refusal and its message, the reachability
rules, the return after clean and incomplete hand-overs, and the INIT
rule. A single guest reading of the vectors on MS-DOS 6.22 (default
CONFIG.SYS, and with STACKS=0,0) and FreeDOS 1.4, with and without an
INT 15h chaining program, supports the reachability rules.

Tests and kit: DOS tools, host option and settings round trips, bad INI
or short control blocks, ownership and rollback fixtures, XMS/VCPI map
and resident-memory checks. When slice 9 is included, count its
512-byte receive queue, parser state and bounded timer stack in the
resident-memory reading. MS-DOS and FreeDOS with stock PS/2 and
synpad, Windows 3.0 real/standard and 3.1 standard mailbox and parking, and
3.1 enhanced entry/exit once slice 4 is available. Read whether 3.0
needs a separate D3 fix before proposing one. This slice supplies
slices 3 to 7, 10 and 11.

### 3. INT 33h and Windows pointer front ends (3.3, DOS 3.4)

The DOS BIOS callback, mailbox and wheel-to-keys paths exist.
src/dos/win/winmouse.asm and winwheel.c carry the old front ends, and
the 9x build has PKG_HID pointer glue. Build the Windows 1.x/2.x
RDCMO12.DRV, Windows 3.x RDCMOU.DRV and RDCWHL.EXE separately, for
the appropriate NE targets. Use one Windows 3.x RDCMOU.DRV as specified
in section 5, selecting the resident mailbox in real/standard mode
or the protected-mode callback in enhanced mode. Finish B4 configurable back and forward keys,
vertical/horizontal wheel, extra buttons, autoscroll and B6 cursor
keys where specified. Map the helper's existing [WinWheel] settings
to the canonical model without two authoritative copies.

The DOS service and wheel_ctl publication are gaps. Before coding,
amend the INT 33h ABI: publish the supported standard function set
(reset, visibility, position/range, motion and buttons, counters,
callback and any parity save/restore support) and CuteMouse-compatible
function 11h capability/consume semantics. Define saturating counters,
signed wheel read/clear, coordinate clamping, and callback re-entry.
Include unknown functions, previous-vector chaining and the enhanced
DOS VM delivery decision in Q28. Under Q42 qualify absolute events on
each Windows 1.x/2.x OEM mouse interface and the Windows 3.0 and 3.1
mouse interfaces in each supported real/standard mode. For a relative
fallback, seed from the first valid calibrated position after entry or
resync, emit no motion for that first position, then use deltas from
the last delivered position with acceleration off. Preserve button
ordering and carry any unreported delta through the next delivery.
Refuse versions where neither delivery path can be qualified.

For serial absolute samples, map the calibrated position to the current
INT 33h horizontal and vertical ranges (07h and 08h) and clamp there.
For 0Bh, accumulate signed mickeys from successive calibrated positions
in the canonical absolute range, using the agreed mickey conversion
with fractional carry and saturating counters. Return and clear the
counters on 0Bh. Seed the baseline on first delivery and after resync.
A range change may reposition the logical cursor without adding
mickeys or changing the absolute motion baseline.

| Ownership case | Route |
|---|---|
| No peer and claim is safe | Install one INT 33h service. The eligible Windows mouse front end is the sole Windows pointer consumer. |
| Existing BIOS mouse client | Preserve its BIOS callback path or refuse the conflicting claim per the agreed INT 33h amendment. Deliver each event once. |
| rdc-usb-dos resident | Detect the INT 2Fh signature and decline conflicting ownership. The future peer contract must establish its INT 33h ownership with its BIOS PS/2 route disabled, winhid aux and INT 15h C2h ownership, and source registration or mailbox rules. |
| Foreign Windows mouse driver | Preserve the binding and refuse conflicting pointer ownership. A safe independent keyboard route may continue. |

This record amends record 0001 section 7.7 condition 3 and record
0007 section 5 for DOS and Windows 1.x to 3.x. The DOS stage proceeds
with detect-and-decline. The dual-resident route waits for the
rdc-usb-dos contract. Early Windows can use the existing peer INT 33h
path when eligible. The shared real/standard mouse front end uses
the peer route only after the contract and both owners' behavior
are proven.

Tests and kit: DOS tools plus 3.0/3.1 DDK and Watcom Win16 resource
and NE tools. Use winmouseps2.py, twinevents and twinwheel fixtures
and add service vectors, wheel drain, visibility and button cases,
mailbox wrap and ownership fixtures. Read stock PS/2 and synpad on
MS-DOS and FreeDOS, Windows 3.0 real/standard, 3.1 standard, and the 3.1
enhanced callback after slice 4. Read the Windows 3.1 standard-mode
mailbox in this slice through the Windows 3.x RDCMOU.DRV built here
with the RDCHDRV mailbox binding. Until then the mailbox route is
covered by host fixtures that model RDCMOU's read. Read 1.x/2.x where
guests exist.
Slices 4, 5 and 10 use this delivery and ownership contract.

### 4. Static RDCHID.386, SMBus and I2C pointer (3.3, 3.6, 4.1 pointer)

PLAT.386 exists as a move check, with the 3.x assembly and poll paths
in vxdent.asm and platvxd.c. The installed .386 identity, static
admission, and controller-free link are missing. Reuse the common
RDCHID identity and applicable code from 0007: RDCHID.386 shares the
6D42h VxD device id, RDCHID DDB name, pointer PM API, and common
input/service code with task 3.2's RDCHID.VXD. The images are
alternatives for different systems. They never load together. Keep
PLAT.386 at 6D41h. Initialize RDCHID.386 after PLAT.386 when present.
The PS/2-only RDCHID.386 must load and serve input with no platform.

This record amends record 0007 section 2's Init order identity row.
Keep HID_INIT_ORDER at 015000001h in hidid.inc and hidid.h for 9x.
That value precedes the 3.x PLAT.386 order of 0A0000000h in vxdent.asm
(platform record 0006 section 3). For the static 3.x entry use a
separate HID_386_INIT_ORDER define in those headers, proposed at
0A0000001h (0xA0000001UL in C). The Windows 3.0 and 3.1 DDKs
order VMD at 034000000h and VKD at 038000000h. RDCHID.386 therefore
initializes after both and after PLAT.386. Preserve VKD IRQ 1 ownership.
VMD may already have virtualized IRQ 12 when the DOS INT 33h driver
reports it. Use VMD's IRQ 12 path in that case. Use the documented
VPICD registration path only when VMD has left IRQ 12 unvirtualized
and the IRQ is available. Decline the claim if ownership is uncertain.
Use PLAT.386's current 3.x hand-over and pointer callback handling as
the baseline. Prove physical delivery to RDCHID and virtual delivery
to DOS VMs on both versions without a double hook or lost Windows
callback. The DOS VM INT 33h contract is part of Q28.

Confirm the platform contract's 3.x INT 2Fh AX=1684h / V86 function
20h route and service presence before binding. Call at Init_Complete
in a safe system-VM nested V86 context, with saved client state
restored on every path. Check ECX's platform signature and the
returned table before use. Put the .386 in its own static entry,
build and package, with no WIN9X/CONFIGMG, IFSMgr/registry or dynamic
DevLoader dependency requiring 95 or later. Task 3.2 supplies the
separate 9x image.

Use the pinned bus-table client in src/core/i2chid/dos9x and its
version, capability, claim/stop/grant checks. Admit polls once platform
and consumer are ready. Preserve retry-on-busy without duplicate
delivery. Close admission, retire outstanding work, release synthetic
input, then close grants. Validate old/in-tree platform ownership at
startup and fail closed where it cannot be excluded. Platform record
0006 section 7 provides the 9x interim pointer service only. A safe
3.x fixture or amended platform contract is required to read both
functions with the platform present and one owner per function before
removals.
Test safe refusal independently.

Use smbtp.c and the PS/2/SMBus hand-over rules in platform split
record 0004 section 5.3, with the 3.x static PCI path. PS/2 -> handing
over -> SMBus -> returning -> PS/2. Only the current owner emits
events. Commit SMBus ownership only after identifying a supported pad
on the claimed host. On timeout or teardown release its pointer
levels, restore resources, and reinitialize PS/2. In the static build,
smbtp.c acknowledges a Host Notify only for the pad's own address and
only while it holds the i801 host semaphore. Setup clears a stale
notification only after it has identified the pad. A refused probe
leaves every notification pending. /NOSMB leaves
PS/2 serving. The current DOS/9x fork checks the Intel i801 PCI host. AMD FCH code
and evidence belong to the NT path. The DOS/9x SMBus file lacks the RMI4
F03 decode present in the NT sibling. Carry the needed decode and
prove the stick route with the inputs in slice 5.

Tests and kit: static VxD tools and 3.0/3.1 DDK. Check linked DDB,
locked segments, service ordinals and maps. Extend tvxdlife,
winmouseps2, tcorei2c and tsmbwait for static boot, callback claim,
hand-over, foreign owners, missing platform, table skew, suspend and
exit. Windows 3.0 and 3.1 enhanced with stock PS/2/synpad and IRQ 12
suppression, then an i801 plus the available SMBus RMI4/ELAN models
where the model/wiring permits, and dw-i2c-pci/i2c-hid mouse and pad.
Use the older QEMU SMBus patch under src/nt/smbus/test/qemu if needed.
Use host fixtures for takeover faults the guest model cannot represent.
The positive I2C leg gates slices 7 and 8. The static image gates
enhanced-mode portions of slices 5 through 11.

### 5. TrackPoint, pad parity and shared engine features (3.8, 5.1)

The DOS/9x PS/2 decoder has pad pass-through, alongside existing
Synaptics, ELAN and ALPS paths. src/core/ps2/tpoint.c and its
host suite implement the reusable TrackPoint register operations.
Wire standalone detection, settings and output into the DOS core and
the enhanced ps2.c route. Share that source with the future 3.2 build.
Keep probing and register changes within the acquired aux session.
DOS aux setup recognizes pads and, when none answers, a standalone
TrackPoint in ps2tp.c. It sends the read-ID after a reset, and resets the
device again before any other mouse goes back to the BIOS. Enhanced ps2.c has legacy
IBM detection after the wheel knocks (issue 0008) and calls the shared
set-up for the button query and the safety step. Use record 0001 section 19.2: probe pads first, then perform
the standalone read-ID before any wheel knocks. Rejected IDs or
bounded timeouts go through the documented reset/recovery before
plain-mouse wheel negotiation. A recognized stick keeps three-byte
packets with software scrolling. Set the three IBM safety toggles
first and apply only explicit supported settings afterward. IBM
gets the approved register set. Other supported variants get
sensitivity and press to select. Pass-through register access uses
the pad's own framing. Apply Q34 before enabling ELAN pass-through. Reset/resume and BIOS or Windows
mouse reprogramming reapply settings. Foreign owners see no writes.
Use middle-button motion to choose scroll versus click and release
owned state at teardown. Check stick-only, pass-through and supported
SMBus stick features against 0001 sections 19.4 to 19.8. SMBus F03
and direct I2C HID sticks use software settings. A direct I2C HID
mouse fixture can prove delivery, while stick identification and
settings need a distinct fixture or hardware reading. Task 4.7's
minidriver model belongs to the later class path.

Port G6 drag lock and G7 pinch from the carried NT engine to the
DOS/9x fork. Use record 0009 section 4.2 as the Ctrl ownership
reference; DOS/3.x need delivery and overlap proof of their own.
Resolve held synthetic Ctrl and button lifetimes under Q35 before
coding, including physical modifier overlap and release on cancel,
reset and hand-over. Add the supported 11.4/5.1 engine features,
including circular scroll, corner/edge taps, mapping, palm threshold
and stick controls. Record the parity/default table under Q32 before coding
and document unsupported settings per mode.

Tests and kit: DOS, static VxD and portable host tools. Use ttpoint,
tpstick_qmp.py, ps2test, modtest and existing NT PTP cases as references.
Read register writes and reset/resume on tpstick (variants, reject,
timeout), middle scroll/click, and pad pass-through using a capable
pad model. Use synpad and older ALPS models for engine regressions.
Read MS-DOS, FreeDOS, Windows 3.0 real/standard/enhanced and
Windows 3.1 standard/enhanced as applicable. Supplies the Stick and Test pages in slice 10 and
the Stage 3 proof in 11.

### 6. Resident and enhanced diagnostics (3.10, 3.10-R, early-system 5.12)

corent.c already has WINF_INFO and WINF_LOG. The common rdchdiag.c,
rdchdiag.h, rdchctl.h, hidlog.c and 9x vxddiag.c provide formats and
precedents. Implement the DOS and .386 collectors, memory-only
refusals/evidence and INT 2Fh transport, using RDCH_DRV_DOS and RDCH_DRV_CORE386.
The DOS collector reads the touchpad startup and parking state fields
from slice 0 on request. Expose the enhanced image's functions through
1684h discovery and the PM/V86 API, with the common function numbers
in rdchctl.h. The DOS
multiplex adapter needs its own collision-checked call mapping.
Separate the reusable record and log core from the 9x registry and
deferred-event glue. Use the 16 KB ring and 2 KB start head budgets
in extended and locked memory, respectively in each host. Keep the
three log levels of 0007, with refusal and evidence independent of
level. Keep eight refusal slots and the overwritten count. The early
collector associates each refusal answer ordinal with its evidence index
through a companion accessor. Read both from the same collector state.
The association follows the detection ID across bus changes and is
unknown until evidence is published. The version 1 record stays intact.
At Normal and above a refusal line includes the typed cause text and is
limited to one line per detection ID and reason until a successful start,
including across a bus hand-off. Reason 23 is reserved for fallback,
while shared causes such as HID reset failure can describe either outcome.
The collector keeps the 16 active refusal pairs of record 0006,
section 3.5. A successful start releases the active pair. If its line
still awaits emission, the collector retains it in a separate budget of
16 historical lines and drops the oldest historical line on overflow.
The evidence table has stable indices. When it fills, the collector
discards pending lines for IDs without indices and admits no more lines
for those IDs. Refusal records are still stored.

Define the module-side refusal/evidence bridge under Q36 and agree a
platform/host ABI amendment if the published interface lacks it.

Carry Get version, Get log, Get diagnostics, List devices and Set
level using the common control codes and record 0006 wire layouts.
Specify the versioned block, byte counts, access and copy semantics
before exporting it. Validate conventional memory segment/offset,
wrap, length, range, overlap with resident storage and current VM.
Enhanced mode must map the caller's valid buffer without exposing
a protected-mode pointer or DOS/other-VM state. Return bounded
snapshots with stable ordering and pass over unknown versions
according to 0006. Hold locks only for bounded copies or state
changes. No file I/O by the resident writer or in ISR/poll handlers.

Use only typed metadata at diagnostic sinks. Replace the inherited DOS
key-queue-full line, whose emission depends on key activity, before
enabling the new logging path. Raw keyboard reports, bytes, state and
predicates derived from live key traffic stay outside those sinks,
including the optional /D copy. Coordinate the shared 5.12 checker
changes with its owner.

The privacy rule is structural. The guarantee of this slice is the
collector rule: the schema and the collector's call graph below, which
are finite and checked in full. The tree-wide seals and edges are a
review tripwire, not a proof: a static check of C cannot be complete,
and code review remains the guarantee for the cases listed under
"Tripwire limits". The audit checks structure rather than the forms a
leak could take:

- Schema. Every input of the early collector is an enumerated code,
  a 32-bit number or a pointer to a record of the collector header.
  The ACPI path and device id arrive as name segments and id words of
  ACPI name characters, never as text. No input is a character, a byte,
  a void pointer or a function pointer. The collector rejects a value
  outside its set, including a cause that does not belong to the
  device's function or a served-by-another-driver state without that
  cause, and leaves both stores unchanged.
- Call graph. The collector units include only the two collector
  headers and call only each other. Each shared writer is referenced
  only by the units listed for it, including the 9x wrappers, and only
  as a direct call. An input-path unit, one that reads, queues, forwards
  or keeps keyboard data or key state, never references the early
  collector. Other users of the shared writers, the USB touch
  minidriver among them, have each call listed with its arguments.
  A producer is a listed setup or lifecycle unit whose collector call
  arguments are schema constants or exact expressions on its reviewed
  list. This part has no producer.
- Seals (tripwire). A unit that may hold key data is sealed by its digest:
  - every input-path unit, including the units that receive key data
    from another input-path unit (the HID keyboard parser, the report
    consumers of composite devices, the USB touch minidriver, the touch
    key helpers and keyboard report encoder) and the units that define
    or read the DOS control block and its key queue;
  - every unit that registers operations or sinks with an input-path
    unit (the NT image tables, a `*_set_sink`, `NtInputRegisterOps` or
    `TouchHostInit` call), and every unit that uses the key queue
    members `kq`, `kq_head` or `kq_tail`;
  - the 9x bridges and every assembly source;
  - every unit that reaches hardware or builds names (port input, inline
    assembly, token pasting);
  - every unit that takes keys from the system: the NT keyboard class
    and i8042 hooks, Win32 keyboard hooks, key messages and key state
    reads, raw input, the VKD services, BIOS and DOS interrupt calls,
    and the BIOS keyboard flags and buffer by address;
  - the repository headers these units include.
- Edges (tripwire). A reference between a sealed and an unsealed unit
  is an inventory line, in either direction, including names reached
  through a macro of a sealed header. A line out of a sealed unit
  states that the call or data carries no key data; a unit that does
  receive key data is an input-path unit. A change to a sealed unit or
  to these lines fails the check until a maintainer reviews the unit's
  emission sites and rewrites the inventory. Units named in the rule
  must exist, and the check never skips; only the planted fixture trees
  of the log argument rules turn it off, by an explicit option.
- Tripwire limits, where code review is the guarantee:
  - a function pointer stored outside the sealed set, other than through
    the registrations named above;
  - a shared data object that holds keys but is not marked as a key
    source (only the control block's key queue members are);
  - names built by macros other than the aliases of sealed headers, and
    edges matched by name, so that a coincidental name adds a line and a
    renamed one can hide behind another unit's name;
  - the `test` folders, which the audit does not read: no build script
    may compile a product unit from them;
  - platform and kit headers, whose review point is the platform pin
    bump.
- Objects. The DOS and enhanced compile-only check reads the objects:
  the collector objects import only each other and compiler helpers,
  and the key-path objects compiled there import no collector symbol.
- In input-path units each log call takes a constant level and a
  literal format, or a reviewed table format. In the units with a
  reviewed argument list the arguments come from that list.

Host fixtures change the tree in memory and expect each rule to reject
the change.

Tests and kit: DOS and static VxD tools, portable C tdiag and
existing diagnostic/log fixtures. Prove short/future requests, slot
replacement, levels, bounds and independently forced refusal.
Read MS-DOS, FreeDOS and Windows 3.1 enhanced (3.10-R), including
the owner hand-over and distinct diagnostic image identity. Use
synpad and a safe missing-device or I2C refusal fixture. Persistence
and post-restart reports are slice 10. This slice supplies that
client and the diagnostic side of slices 7 to 9.

### 7. Direct I2C keyboard routes (DOS and 3.x 4.1; model 4.3)

There are DOS plat_key/8042 queue and VxD VKD sinks. The shared NT
HID parser and mapper have report IDs, bitmaps and LED handling to
evaluate for reuse. The DOS/3.x hidkbd.c integration, software
repeat, LED synchronization and BIOS fallback are missing. Build
the parser and routes using the hosted module in DOS and the flat
bus client in enhanced mode. The existing 4.3 QEMU model already
has kind=kbd, report id 1 and an LED output report. Extend host
fixtures and guest instrumentation for the cases it cannot model.

| State | Rule |
|---|---|
| Unbound | Validate report layout and sizes. Use the eight-byte fallback only on the record 0001 conditions. In DOS choose working 8042 D2h or documented BIOS fallback. Real/standard Windows requires working D2h. In enhanced mode use VKD_Force_Keys. |
| Reporting | Keep per-source key sets and aggregate ownership including physical/synthetic modifier overlap. Emit transitions when aggregate ownership crosses zero. Keep Pause and PrintScreen sequences atomic. Lock changes follow BIOS or VKD and are reflected back through HID output reports. Set repeat from configured delay and rate. Map consumer/system usages only where a matching system key exists. |
| Queue pressure or detach | Preserve whole transitions or resync with release of owned state, cancel repeat and pending LED writes on detach, and never release a physical key. Malformed data has no partial effect. Reset and mode hand-over retire the old generation. |

In Windows real/standard mode KEYBOARD.DRV reads port 60h on IRQ 1.
BIOS-buffer stuffing never reaches Windows applications in those
modes. Only 8042 D2h injection serves an I2C keyboard there. Without
working D2h the route is DOS-only, with a recorded refusal in Windows
real/standard mode (Q29).

Amend the keyboard design before coding for physical-key observation
and shared modifiers, BIOS buffer/INT 16h and layout fallback
including full buffer handling, VKD lock reads and repeat policy
per VMM version, and loss/reset rules across the DOS event ring.
Do not extend the ring framing or host schema without agreement.
Coordinate the 8042 probe and ambiguity behavior with 5.11.

Tests and kit: DOS core/.MOD, static VxD and portable C fixtures from
thidin and i2ctest. Cover bitmap/report ID, boot layout, two sources,
rollover, LED feedback, repeat and disconnect, special keys and
BIOS fallback. Use dw-i2c-pci plus i2c-hid kind=kbd and a stock
PS/2 keyboard. Read MS-DOS, FreeDOS, 3.0 real/standard, 3.1 standard,
3.0/3.1 enhanced where the VKD path is supported, and 1.x/2.x
when guests exist. Compare foreground behavior and record verdicts
without capturing typed content or key traffic. Gates 11 and any
keyboard-dependent features of 10.

### 8. Enhanced-mode I2C touch (3.x 4.2 and 5t.6)

The touch core, touchhost, HID parser, and 9x T4 wiring exist.
Port the common I2C touch lifecycle to slice 4's static path.
Use record 0002 sections 21 and 22: route the chosen touch/pen
collections once, leave a valid mouse fallback when appropriate,
set Device Mode, reset and replay mode when owed, and never pass
the same collection to the touch translator and the fallback
simultaneously. Preserve contact assembly, held buttons, wheel,
and Ctrl-release on stop and recovery. Apply TouchHoldTime and
other shared settings. Preserve pointer override and first-touch
order from record 0005's applicable rules. This is the enhanced
translation path. The DOS module keeps the P15 plain pointer.

Tests and kit: static VxD tools, touch host build, ttouchhost, t4
model, hybrid and I2C life cycle cases. Read 3.0 and 3.1 enhanced
with dw-i2c-pci plus existing touch, mtouch and mpen variants,
tested separately from pad and mouse. Include clicks, hold, pen
buttons, scroll/zoom and return to DOS with no held buttons.
Use a guest binding method that works on that mode. Gates touch
settings, feedback and calibration in 10 and the proof in 11.

### 9. Serial touch in DOS and Windows (Q30 and 3.x 5t.7)

src/core/touch/core/twser.c and touchhost are available. This tree
has no 3.x 16550 transport or serial player. Use record 0002's
T5 enhanced route and its parser and lifecycle cases. The 3.x path
uses the public 3.x interfaces. Under Q37 qualify the DDK-supported
port and IRQ arbitration, permitted controllers and baud settings,
UART restore and reconnect, and the feedback link. Claim only an
explicitly configured available port, refuse a port used by the
system or diagnostic serial copy, and keep IRQ work bounded. Drain
and parse in serialized deferred work. On framing or device loss
resync the parser and release owned contacts/buttons/Ctrl. Stop
new work, drain, retire callbacks, then restore UART and IRQ state.
Use the diagnostic refusal mechanism of slice 6. Check record 0002
section 5.2's COMnIrq=-1 reservation against the 3.x DDK and make
Setup restore the previous value at uninstall. A configured port
alone is insufficient evidence of ownership.

#### DOS and Windows real/standard absolute pointer (Q30, Q41, Q42)

This amends record 0002 sections 6.5, 8 and 15 for non-USB serial touch.
Use one explicitly configured COM port and one named protocol from
twser.c: ELO SmartSet, MicroTouch/3M Format Tablet, PenMount 9000 or
eGalax/TouchKit. The default is 9600 baud, or 19200 for PenMount. Qualify
any override against the protocol and the receive budget. The user
documentation requires a dedicated free port and a controller already
set to stream the selected format and baud. Controller setup is an
explicit user-started action in the configuration/calibration client.
The resident sends no controller commands and probes no other port.

Use record 0002 section 15 for calibration. Store one tuple per port
in the canonical RDCHID.INI section [Calibration COMn] (COM1 through
COM4). Protocol is elo, mtouch, penmount or egalax and must match
the explicit protocol in [RDCHID] SerialTouch. Refuse auto on this
route. Verified is 0 for an unverified stream or the effective baud
at which the client verified that port and protocol. Enhanced mode
uses the same tuple for the same shared port and protocol. The
longest keys, TouchInvertX and TouchInvertY, are 12 characters each
and fit the slice 2 limit of 63.

Capture the raw axis bounds (RawXMin, RawXMax, RawYMin, RawYMax)
and scale them to the shared 0 to 65535 digitizer range. Follow
record 0002 section 15.3 for orientation (TouchSwapXY, TouchInvertX,
TouchInvertY, each 0 or 1) and the calibrated range (TouchXMin,
TouchXMax, TouchYMin, TouchYMax). Writers use the Touch* spellings.
Readers use XMin, XMax, YMin and YMax only when the corresponding
Touch* key is absent. An invalid canonical value invalidates the tuple
even if a valid alias exists. Apply orientation before scaling the
calibrated range to the output. The shared COM port uses this geometry
in both modes, as an exception to record 0002's general pipeline.
Enhanced adds no offset, affine map, grid, edge stretch, rotation or
monitor mapping to that port. Use fixed-point arithmetic, clamp the output and size
signed intermediates for the largest protocol coordinate and scaled
range. Require both raw and calibrated spans to be positive and
their bounds to fit their respective domains. Reject an invalid
tuple as a whole. For a newly configured port, Setup writes the
protocol, zero raw bounds, full calibrated range, cleared orientation
flags and Verified=0. Preserve existing valid tuples and verification
on reinstall. A protocol change invalidates the tuple and clears
verification. The configuration clients save verification with the
tuple and clear it when a stream check fails. Boot admission requires
a protocol match and Verified at the selected baud. A verified pair
can use raw capture with an uncalibrated tuple while ordinary delivery
waits for valid calibration. Document the settings and writers in
docs/using/.

RDCHCFG.EXE shows corner targets for DOS and Windows 1.x/2.x.
RDCHCFGW.EXE shows corner targets for Windows 3.0 real/standard and
Windows 3.1 standard. Both use the Q40 bounded multiplex
request to take raw samples with normal pointer delivery suspended.
Release any held button at capture entry. Collect stable samples at the
corners, derive the tuple and validate it before saving and applying
it. Cancel, expiry, mode exit or claim loss ends capture and discards
uncommitted samples. Resume with fresh valid input and the last
valid tuple. Persistence or live-apply failure must leave a usable
previous tuple and report any settings pending for restart.

Submit each calibrated position and primary-button level as one sample
tagged to the serial source. DOS consumes it through INT 33h. The
admitted Windows front end consumes the resident mailbox under Q42.
Preserve ordered down/up transitions. On a lost transition release
the serial source and require a fresh valid report. This pointer
route supplies no translated gestures or synthetic Ctrl.

| State | Entry, work and exit |
|---|---|
| Disabled / preflight | Start off. Admit a verified pair at boot without waiting for frames, subject to the port and timer checks. An unverified pair can claim the port temporarily for a user-started stream check. Resolve the configured COM through the BIOS data area (BDA) port table at 40:00 before reserving it. Reject absent or duplicate addresses, overlapping I/O ranges and any existing or unknown owner. The proposed reservation saves the original entry and zeros that COM slot while held, keeping other COM numbers in place. This affects BIOS INT 14h and MODE where they consult the table. It cannot exclude direct I/O or a Windows communications driver that obtains its address elsewhere. Qualify the reservation separately on DOS, each 1.x/2.x release, 3.0 real/standard and 3.1 standard before enabling that route. Refuse a configuration where it does not exclude known contenders. A stock serial mouse on another port can coexist if winhid owns INT 33h and the Windows pointer binding is eligible. If a foreign provider owns INT 33h or the Windows pointer binding, preserve its service and decline serial touch. |
| Claimed / starting | Acquire the reservation and validate the Q41 poll clock before UART writes. Snapshot divisor, LCR, IER, MCR, scratch register and initial FIFO indication. Test scratch-register readback with complementary patterns and restore the byte. Enable the FIFO through FCR and inspect IIR bits 7:6. 11b identifies the usable 16550A-compatible FIFO and 10b identifies the buggy 16550. Refuse an 8250, 16450, buggy 16550 or other UART without a verified FIFO with a typed diagnostic. Leave COM interrupts disabled and install no COM IRQ handler. Configure the parser's line format and discard stale bytes within one budget. Restore changed state on failed start when still owned. At rollback, hand-over or unload restore an initially disabled FIFO to disabled or an initially enabled FIFO to enabled with the default trigger. Log the enabled/default-trigger restoration because the former trigger cannot be read back. |
| Passive verification | Run only in the client's user-started stream check. Require three consecutive valid frames within two seconds after the stream check starts, and reset the consecutive count on invalid input. Return the result to the client and release the temporary claim under Q40. On success the client saves the verified state with the pair's calibration tuple. A completed window without verification records the typed no valid frames refusal. Instruct the user to touch and move during the check if the controller is silent at idle. |
| Polling | On the RTC route target one service per 2 ms. On the degraded route, service at the normal BIOS tick under the Q41 limit. Read at most 16 bytes per invocation, with no byte wait. Optional INT 28h receive service on the RTC route uses the same non-reentrant gate. The timer ISR uses a bounded resident stack outside DOS, handles status, receive and queue publication only, and calls no DOS API. Check LCR first, then IER and MCR against the claimed settings. With those still owned, check the divisor once per BIOS tick by briefly selecting DLAB under the poll gate, then restore LCR. On a change, stop reading, retire the claim, release any held button and record a typed UART tamper refusal. Do not restore UART registers over the other owner. Parse and deliver from the serialized resident pointer poll on BIOS ticks and at idle. Verify worst drain gap and occupancy against the 512-byte receive queue, including delayed BIOS ticks and standard-mode reflection. |
| Resync | On break, a framing burst (three UART framing errors within a rolling 100 ms window) or LSR 0xFF (floating line), discard affected queued data and parser state, release any held button once and keep the claim. Recover automatically after the next three consecutive valid frames. Use the same release and resync for parity, queue overflow, corrupt frames and a partial-frame deadline. On FIFO overrun resync on the RTC route and retire the claim on the degraded route under Q41. Idle silence is normal. Qualify a hold timeout for a controller that can go silent while down, and refuse revisions without reliable release. |
| Stopping / handed over | Close polling admission, retire the generation and quiesce receive and delivery. Publish release while the route is live. Restore UART state only if still owned, and restore the saved BDA entry only if the reserved slot is unchanged. Keep the single Q41 clock hook through enhanced entry and exit. Quiesce serial polling during hand-over. Keep rate and PIE maintenance active if the RTC route is still admitted, subject to Q41's BIOS-wait rules. On enhanced exit revalidate the COM claim and clock service, then restart with empty queues and no held buttons. Apply Q41 restoration at resident unload. |

Use the 8N1 minimum service figures below. An approved override needs
its own figures based on the actual line format. On the RTC route, the measured
worst FIFO service gap, including jitter and the time to first read,
must stay strictly below the fill time with headroom. The degraded
route uses Q41's separate burst and gap limits. The non-FIFO column
gives the maximum character time before the next character can overrun
a pending byte.

| Baud | One character (no FIFO) | 16-byte FIFO fill | 512-byte queue fill |
|---|---|---|---|
| 9600 | 1.04 ms | 16.67 ms | 533.33 ms |
| 19200 | 0.52 ms | 8.33 ms | 266.67 ms |

| Install row | Required result |
|---|---|
| DOS and 1.x/2.x real mode | Require a 386 or later for the resident. The DOS installer and client write SerialTouch in [RDCHID] in the canonical RDCHID.INI, off by default. Preflight COM and existing mouse and serial assignments. Qualify the BDA reservation and its MODE and INT 14h effects on each version. Use the eligible OEM front end after Q31/Q39/Q42 qualification. |
| Windows 3.0 real/standard and 3.1 standard | Require a 386 or later for the resident. Use the same value and resident instance. Qualify the reservation with OpenComm and a later stock serial mouse probe separately on each supported version and mode. Preserve prior bindings on reinstall, rollback and removal. An unsupported or occupied COM disables the route with a slice 6 refusal. |
| Paired enhanced installation | Require a 386 or later for the paired resident. The enhanced route claims COM after DOS releases it. Apply Q37 to enhanced reservations. Restore previous settings and reservations on removal and preserve unrelated entries. |

| Proof row | Required reading |
|---|---|
| Host UART, parser and calibration fixtures | Exercise all four protocols, short raw spans, offsets, swapped/inverted axes, endpoints, off-range clamp and invalid tuples. Check shared per-port persistence, canonical writer spelling, alias precedence, identical resident and enhanced geometry, protocol mismatch, bounded raw capture, cancel/expiry and release and resumption. Inject FIFO and queue overflow, noisy and truncated frames, delayed polls, UART tamper, break, framing burst and LSR 0xFF. Check the user-started stream check and its refusal, persistence of verification, and silent boot admission at the verified baud. Check register detection/restore, timer retirement and contested unload, one release per held source, mailbox ordering and stale data across hand-over. RTC fixtures cover saved-rate restoration, PIE re-arm after AH=83h cancel, and INT 70h chain order with the previous handler reading and clearing C and issuing the EOI. Check wait progress with alarm-only, update-ended-only, periodic and coincident IRQ 8 sources. Outside a wait, inject one missing periodic tick with a nonperiodic IRQ 8 in its predicted slot, with AIE or UIE enabled for the injected source. Put the substitution in a slot that would otherwise poll. Check that a configuration with that source enabled fails load admission, and that introducing it during service causes rollback without crediting the slot or polling on the injected entry. Also refuse a mode that can inject such an IRQ with both enables clear. Check periodic cadence qualification with exclusive periodic delivery. Force self-test fallback with missing progress or PIE cleared on ordinary ticks. Verify continued polling of an eligible burst stream, typed refusal of a continuous stream, and restored RTC and PIC state after later INT 70h, INT 15h and INT 8 calls. Check the same maintenance gates after unload quiescence. |
| MS-DOS | Use one leg with all four protocol streams in turn. Read DOS corner calibration and persisted pointer travel, ranges, mickeys, down/up and automatic recovery. With the stock serial mouse on another port and winhid owning INT 33h, expect one winhid service and serial touch delivery with the other port undisturbed. With a foreign INT 33h owner, expect a typed refusal, unchanged vector and continued mouse service. Exercise a busy configured COM and record the MODE, INT 14h and later mouse-probe results and UART/RTC restoration at unload. Read both INT 15h wait services and timekeeping under Q41. |
| Other DOS and Windows real/standard modes | Use one protocol per guest mode, with PenMount at 19200 for the stress reading. Cover FreeDOS, available 1.x/2.x real-mode images with eligible OEM binding, 3.0 real/standard including bootstrap variants, and 3.1 standard. Where Windows offers OpenComm, a later open of the reserved port must fail or leave the UART untouched. A later stock mouse probe on the reserved port must fail to bind or leave the UART untouched for admission to pass. Separately force a direct-I/O probe to change the UART and verify typed tamper retirement, button release and no UART restore. Read RDCHCFG.EXE calibration on FreeDOS and Windows 1.x/2.x, and RDCHCFGW.EXE calibration on Windows 3.0 real/standard and 3.1 standard. Record absolute or qualified relative delivery, conflict refusal, stressed poll timing and restoration after removal. Read both INT 15h wait services and timekeeping in every RTC mode. Windows 3.1 standard also requires a TIMER.DRV/MMSYSTEM coexistence reading under Q41. |
| Enhanced entry and exit | Use one protocol per enhanced version. Read DOS to enhanced to DOS with the same configured COM, including a held contact and a denied enhanced claim. Check release, FIFO restoration, the shared calibration tuple, one owner at a time, and fresh delivery on DOS return with the same RTC hook. While resident serial polling is quiesced, verify RTC rate and PIE maintenance on the admitted RTC route, BIOS AH=83h start/cancel/completion and AH=86h waits, and normal BIOS and Windows timekeeping. On the degraded route check that enhanced entry and exit leave RTC maintenance disabled. |

Tests and kit: DOS resident and static VxD builds, twser and ttouchhost
fixtures and a mocked 16550. Reuse the T5 serial player over QEMU's
existing serial port. QEMU's 16550 back-pressures the chardev, so the
guest serial legs prove function only. Prove receive capacity with
host fixtures that model timed arrivals and overrun, plus measured
worst-case poll latency and queue drain on the qualified CPU and mode
under load. Record BIOS tick cadence, maximum service gaps and queue
occupancy at each supported baud. A custom paced serial model could
add an emulator overrun reading. Read Windows 3.0 and 3.1 enhanced for
busy-port refusal and exit to DOS. This slice gates serial settings
and full touch-client proof in slices 10 and 11.

### 10. Clients, reports, applet and setup

Build supply in this order. Each part can start when its own
prerequisites are in place.

1. **Clients and settings.** There is no RDCHCFG.EXE/RDCHCFGW.EXE
   build here. Reuse the shared settings table and control structures,
   and use the RDCHCF32 core as portable precedent. Build DOS text and
   16-bit Windows front ends on the same library. Use slice 2 for
   file/live settings and slice 6 for Devices, refusal, View log,
   level, and settings output. Add Test/contact data and the Stick
   page against each applicable kind after slice 5. For 5.2, trace
   which inhibition inputs, external mouse detection and hotkey
   facilities these modes actually have. Specify safe input-activity
   signals before coding, with no key traffic in diagnostics. Per-user
   settings and a tray have no role here per record 0001 sections
   11 and 12. Document per-mode gaps and verify mode-dependent
   changes survive restart where required.
2. **Reports.** Implement /REPORT [dir], /LOG [file], /SETTINGS [file],
   the DOS Save report key and Win16 File > Save Report. Follow
   record 0006 section 6.2, including the 8.3 files, RDCHREP and
   directory form. Use typed/sanitized metadata and the record's
   allow-list before serialization. Save the eight refusal slots
   into [Diagnostics] only on explicit report save, with an atomic
   or recoverable update of RDCHID.INI that preserves other settings
   and the prior file on failure. Distinguish current vs earlier
   start. Keep Setup log unavailable until approved Setup messages
   can be filtered. Carry no Win32 archive/snapshot UI into this
   task. Test independently forced refusal, restart, empty and
   partial data, disk-full and private fields at all log levels.
3. **Non-USB touch client.** After slices 8 and 9, build the enhanced
   Touch screen page, calibration and test area, RDCTHLPW.EXE and
   RDCTAPIW.DLL from 0002 sections 10, 11 and 15. Use per-identity
   calibration sections and fixed-point Win16 fit/application,
   timeout and cancel. Verify Win16 availability, event ABI, message
   lifetime, drawing and helper shutdown before implementation (Q38).
   This is the non-USB part of T6 even though 5t.9a records the
   older scheduling dependency. DOS and real/standard matrix rows
   keep their pointer-only capability.
4. **Installer and opener.** src/vxd/installer/winsetup.c, the INI
   helpers and src/dos/inf/OEMSETUP.INF supply PLAT install/restore
   evidence. Build the DOS/old-Windows RDCHINST.EXE and RDCHUNIN.EXE and the
   applicable Setup entry using those sources and the canonical INI writer, with a
   separately built 16-bit Control Panel opener on 3.x where the
   public applet protocol exists. The applet launches the standalone
   program. Use a Program Manager group including uninstall on 3.x. Its enhanced
   entry launches RDCHUNIN.EXE as the removal utility. Restore an early
   binding through the qualified Q31 workflow subject to Q39.
   Windows 1.x/2.x has no Control Panel or Program Manager group;
   keep the DOS client and compatible setup path. Install the touch
   helper through WIN.INI load= only in its supported scenario.
   Preserve unrelated values and third-party bindings. Preflight
   all target files and bindings before changing them. Save originals
   once (I6), keep CONFIG.SYS menu blocks, load after HIMEM/EMM386,
   handle the supported /W, /NOWIN and /O forms, and preserve
   rollback state on repeated install or partial failure. Uninstall
   compares current ownership before restoration and follows I7
   including /K and /Y. Handle the 1.x/2.x OEM mouse module selection
   with documented OEM mouse selection and restore on available
   images (Q31). Read 3.0 bootstrap variants separately. Prove I5
   parity through that workflow before changing the binding. If Setup
   cannot provide it, keep the original Windows binding and bring
   the specific parity exception to the maintainers before shipping
   that path (Q39). Use first-save .WNU backups and demonstrate the
   .WUB/.WUO restoration equivalent where the workflow permits it. Keep the
   9x I12 devnode, Win9x MS-DOS mode and
   Me DOS-box parts of I13 with task 3.4.

Tests and kit: Watcom DOS/Win16, 3.0/3.1 DDK or public SDK
interfaces, NASM for existing NE thunks and Python checks.
Use Winfix/Have Disk fixture patterns for no-clobber, rollback and
mode-select edits; the rdchcf32 and diagnostic host fixtures for
settings/report privacy; touch fixed-point fitting and message
fixtures for the later touch part. Read MS-DOS and FreeDOS, Windows
3.0 real/standard/enhanced and 3.1 standard/enhanced with the appropriate pad
and touch models. Cover clean install, reinstall, failed install,
uninstall and restoring original pointer and settings. Read the
5.10-R reports on MS-DOS, FreeDOS and 3.1, with saved refusals
seen after restart. Exercise the early Windows front end and
document any missing 1.x/2.x guests. This slice supplies client,
setup and documents proof for 11.

### 11. Combined proof and documentation (early rows of 3.6, 5.5, 5t.10)

Use the tools and target artifacts above. Run the DOS-only and
static host gates from a pinned staged input set, followed by the
two guest legs in section 4. The full task 3.6 matrix is a later
release gate. The table below covers the DOS and Windows 1.x to 3.x
readings. Complete the per-mode docs/using settings and installation
instructions and the task 5t.10 non-USB touch documentation before
packaging under task 8.7.

| Release-gate guest | Combined reading at the release gate |
|---|---|
| MS-DOS and FreeDOS | Boot, PS/2 mouse and IRQ 12 pad, TrackPoint reset and settings, INT 33h/wheel, I2C module pointer and keyboard, serial absolute pointer and COM coexistence, diagnostics/report and install/remove. Read peer refusal for this stage. Read dual-resident ownership separately once the rdc-usb-dos contract exists, without a USB workload. |
| Windows 3.0 real and standard, and Windows 3.1 standard | DOS hand-over/parking and mailbox, wheel and buttons, PS/2 keyboard and I2C D2h delivery or refusal, qualified serial mailbox delivery and COM coexistence, client and reinstall/restore. Read 3.0 bootstrap and whether a separate fix is needed. |
| Windows 3.0 and 3.1 enhanced | Static .386 identity, PS/2 and SMBus, I2C mouse/pad and VKD keyboard, I2C touch/pen and serial touch, applet/settings/calibration (0013 sections 3.2 and 9.1 give the 3.0 enhanced Win16 write refusal and DOS continuation), diagnostic memory and INT 2Fh, exit back to DOS. Include the Q28 DOS-box pass criterion while enhanced mode owns the hardware. |
| Windows 1.x/2.x and later 3.x builds where available | Early pointer and install path, qualified serial mailbox delivery with an eligible OEM binding, BIOS keys and DOS utility; repeat supported 3.x mode cases where behavior differs. |

Task 3.6 also requires readings for Windows 95 RTM and
OSR2, Windows 98 first edition and SE, and Windows Me. Use the
models and fault fixtures from the producing slices. Record
unavailable images, unsupported paths and externally blocked proof
separately. Task 3.6 is complete when its full matrix is recorded.
The evidence feeds future 3.7 and 4.6 gates, with their
reduced-platform proofs and implementation still owed there.
Tasks 4.4, 4.5 and 5t.11/-R name later-system class or NT/USB touch
images and readings. RDCHID.386 serial and I2C diagnostics are read
under 3.10-R.

## 3. Questions and decisions for amendments

Numbering follows the highest existing question/decision number, 26
in record 0001 section 17. The other records use lower local numbers.

- Q27. Loader and platform contract. (a, recommended) Use the pinned
  published module and 3.x bus interfaces and prove that the fixture
  exposes each service with its old input owner disabled. Use the
  published ring rules. As a separate proposed change to platform
  record 0006 section 4.3, reserve four entries for button/key changes
  and, after a lost transition, queue full button levels and all keys
  up for every source. Retry even while idle and apply the resync
  after ordered entries. Adopt that rule only with platform agreement
  and matching writer and reader tests. (b) If the spike cannot meet
  those conditions, retain PS/2 and propose the request queue with a
  versioned recovery contract.

  **Decided:** (a). Use the published pinned module and 3.x bus
  contracts. Request the platform 0006 section 4.3 amendment for four
  reserved transition entries and an ordered all-source resync,
  including idle retry. Require platform agreement, a capable pin and
  matching writer/reader proof before positive I2C admission.

- Q28. INT 33h parity and enhanced DOS VMs. (a, recommended) Agree
  the slice 3 function set, including CuteMouse 11h, preserve or
  chain the prior provider when required, and specify a per-VM INT 33h
  feed. Evaluate 1605h instance data for per-VM state with delivery
  through VMD IRQ 12 virtualization while RDCHID.386 owns aux and
  physical IRQ 12. Establish the actual event and callback path on
  both supported VMMs. (b) Use a documented VMD-provided DOS mouse
  service where it supplies the agreed functions and wheel semantics.
  Keep dual-resident support pending the rdc-usb-dos contract with
  either option. Pass when two DOS VMs receive one motion, button and
  wheel sequence each while foreground, callbacks and counters stay
  local to the receiving VM, Windows pointer delivery continues, and
  exit restores DOS delivery.

  **Decided:** (a). Specify the slice 3 INT 33h function set including
  CuteMouse 11h, preserve or chain the previous provider where required,
  and qualify the per-VM feed and callbacks through VMD on both VMMs.

  **Amended:** for a PS/2 touch pad the feed is the BIOS handler of each
  virtual machine, not VMD ("Slice 4 the PS/2 touch pad in enhanced mode"
  in section 5). An INT 33h service of our own stays open.

- Q29. Keyboard routes and shared modifiers. (a, recommended) Use
  bounded D2h injection when proven usable. Permit the documented
  BIOS fallback in DOS. Because Windows real/standard KEYBOARD.DRV
  reads port 60h on IRQ 1, without D2h retain DOS-only support and
  record a refusal for Windows. In enhanced mode use VKD_Force_Keys
  on versions with verified lock, repeat and physical modifier
  observation. Use slice 0's ambiguity result and refuse any route
  whose modifier state cannot be reconciled safely. (b) Require D2h
  in DOS too and qualify enhanced mode one VMM version at a time.

  **Decided:** (a). Use bounded 8042 D2h where it works. An I2C keyboard
  without working D2h is DOS-only via the documented BIOS fallback.
  Record refusal for Windows real/standard mode. Enhanced mode may use
  VKD where modifier, lock and repeat behavior is verified.

- Q30. DOS and real/standard serial pointer. (a, recommended) Use
  one explicitly configured free COM port, the record 0002
  protocols, client-started passive verification, a qualified reservation and
  FIFO polling, and shared per-port calibration with a protocol match. Provide
  qualified mailbox delivery under Q42. (b) Keep the former mode
  scope, with serial touch in enhanced mode only.

  **Decided:** (a). Provide the DOS and real/standard serial pointer
  on the terms in slice 9, using the same Q41 RTC clock from resident
  start in all resident modes. Preserve existing mouse bindings and
  decline the route with a foreign INT 33h owner.

- Q31. Early Windows setup and supported modes. (a, recommended)
  Qualify the documented OEM mouse selection and restore on
  available 1.x/2.x real-mode images, and check 3.0 bootstrap variants
  separately. (b) Have Setup defer early mouse
  selection to the documented Windows Setup workflow and qualify
  each guest and restoration path before enabling it. Windows/386 2.x
  enhanced mode is unsupported under either option because it has no
  1605h broadcast.

  **Decided:** (a). Qualify documented OEM mouse selection and restore
  on available 1.x/2.x images. Check 3.0 bootstrap variants separately.
  Windows/386 2.x enhanced mode is unsupported.

- Q32. Engine and client controls. (a, recommended) Keep the shared
  defaults and inherited Windows 3.x polling recovery. Expose 5.2
  controls only when their activity or device signals are verified
  for that mode, and record unsupported settings. (b) Add bounded
  polling as an opt-in, with an approved default and tests for IRQ
  loss, CPU use and teardown, and defer 5.2 controls until those
  signals are available.

  **Decided:** (a). Keep shared defaults and inherited Windows 3.x
  polling recovery. Expose controls only where the required signals are
  verified and document unsupported settings.

- Q33. Static settings discovery. (a, recommended) Have Setup
  supply a bounded explicit path to the canonical RDCHID.INI for
  static-only and paired installations. Validate it and load the
  settings before input admission using a documented startup
  service. (b) Have Setup put the canonical INI at a documented
  location relative to the Windows directory for both installations,
  and accept that location only.

  **Decided:** (a). Setup supplies a bounded explicit path to the
  canonical RDCHID.INI for static-only and paired installs. Validate and
  load it by a documented startup service before admitting input.

- Q34. ELAN pass-through. (a, recommended) Enable only protocol
  versions with validated framing and positive decode and register
  tests, and keep pad service on uncertain versions. (b) Ship
  ELAN pad-only and defer all ELAN stick pass-through until its
  framing is verified.

  **Decided:** (a). Enable ELAN pass-through only for versions with
  validated framing, decode and register tests. Keep pad service on
  other versions.

- Q35. Synthetic Ctrl lifetime. (a, recommended) Track a per-source
  Ctrl hold across each accepted pinch, aggregate it with observed
  physical Ctrl, and release it at gesture end, cancel, reset,
  detach or hand-over. Release synthetic buttons on those same
  teardown paths. Disable pinch on routes that cannot observe
  overlap safely. (b) Emit a bounded Ctrl-plus-wheel transaction
  per step only on routes that can deliver it atomically and
  preserve physical Ctrl.

  **Decided:** (a). Aggregate per-source synthetic Ctrl holds with
  observed physical Ctrl and release owned Ctrl and buttons at gesture
  end or teardown. Disable pinch where overlap cannot be observed
  safely.

- Q36. Module refusal bridge. (a, recommended) Use a versioned,
  bounded snapshot of typed refusal and evidence records through
  an agreed resident ABI with source and generation checks. Copy
  through the serialized poll and expose no keyboard data. (b)
  Report host-side module admission and availability only, and
  defer module-specific details pending a published ABI.

  **Decided:** (a). Use a versioned, bounded typed refusal and evidence
  snapshot with source and generation checks, copied in the serialized
  poll without keyboard data.

- Q37. Enhanced serial port and IRQ arbitration. (a, recommended)
  Claim an explicitly configured COM port through documented 3.x
  port and IRQ arbitration. Refuse conflicting owners, save and
  restore UART state, and validate COMnIrq=-1 before Setup uses it.
  (b) Support only a dedicated, explicitly reserved port and IRQ
  with demonstrated exclusive ownership and restoration on both
  VMMs.

  **Decided:** (a). Use documented 3.x arbitration for one configured
  COM port and its IRQ. Refuse conflicts, restore UART state and verify
  COMnIrq=-1 before Setup uses it.

- Q38. Win16 availability and touch event ABI. (a, recommended)
  Qualify the required public APIs on 3.0 and 3.1, use a versioned
  fixed-size event record copied into receiver-owned storage, and
  publish calibration, cancel and shutdown behavior. (b) Qualify
  the helpers on 3.1 first and leave 3.0 on the verified pointer
  route until its drawing and message lifetime are proven.

  **Decided:** (a). Qualify public Win16 APIs on both versions and use a
  versioned fixed-size record in receiver-owned storage. Specify
  calibration, cancel and shutdown.

- Q39. I5 parity and original files. (a, recommended) Use documented
  OEM Setup selection to produce the installed Windows image, save
  first originals as .WNU, and provide verified .WUB/.WUO backup
  and restore equivalents without patching binaries. Test repeated
  install and restoration byte for byte. (b) If public Setup cannot
  provide I5 parity, retain the original binding and submit the
  specific parity exception to the maintainers before shipping
  that path.

  **Decided:** (b). If documented OEM Setup cannot provide I5 parity,
  keep the original Windows mouse binding and bring the specific
  exception to the maintainers before shipping that path. Do not patch
  binaries.

- Q40. Multiplex request ABI. (a, recommended) Share a versioned
  little-endian block with size, operation, status and bounded
  input/output, preserving fixed control function numbers where
  applicable. Use caller-owned buffers, validate DOS segments and
  enhanced VM mappings and copy snapshots before returning. (b)
  Use separate DOS and Win16 envelopes with the same payloads
  and dedicated mapping tests for both.

  **Decided:** (a). Share a versioned little-endian request with size,
  operation, status and bounded caller-owned buffers. Preserve fixed
  function numbers, validate DOS segments and VM mappings, and copy
  snapshots before return. For serial calibration provide begin,
  read and end/cancel operations. Bind one capture to the active
  port, protocol and claim generation, with an inactivity deadline.
  Suspend normal delivery during capture. Copy at most 16 complete
  raw samples per read into validated caller storage and bound the
  resident sample buffer to the same capacity. Report overflow and
  require the client to retry the affected corner. Include raw
  coordinates and contact level. Reject stale or concurrent capture
  requests. Expire capture even when the client stops polling.

  Give the client a separate stream-check operation with start, read
  result and cancel. Start only on an unverified port/protocol/baud
  pair and bind the request to its temporary claim generation. Apply
  slice 9's two-second deadline even if the client stops polling.
  Retain a bounded result for readback after completion or timeout.
  Release the temporary claim on success, failure, timeout, cancel,
  mode exit or claim loss. The client persists verification on success.

  ### Private bootstrap call AL=0Bh (failed-INIT cleanup)

  RDCHDRV.SYS uses this call with its own resident core to retry cleanup
  after a failed INIT. The call is outside Q40's public ABI and is
  reserved for the loader.

  - Input registers. AH is the assigned INT 2Fh multiplex ID, AL=0Bh,
    BX='RD', CX='CH', and DX:SI holds the build's 32-bit package ID
    (DX high word, SI low word).
  - Admission. Before touching resources, the core requires the saved
    caller CS:IP to match the loader's bootstrap call site for this
    failed INIT and compares DX:SI with its own build-time package ID.
    The IDs must match exactly. Refuse any other caller or a package
    mismatch without taking cleanup action.
  - Results. AX=0 means all retained resources were released. AX=1
    means cleanup is still pending, including when DOS is busy or
    cleanup is already in progress. AX=2 means admission was refused
    and no action was taken.

  The host rollback test must call from the loader site with a
  mismatched build's package ID and verify AX=2, unchanged cleanup
  state and no resource release.

- Q41. DOS and real/standard serial poll clock. (a, RECOMMENDED) Use the RTC at
  1024 Hz from resident start in DOS and Windows real and standard
  modes. (b) Use the PIT in plain DOS with a per-mode switch
  (superseded).

  **Decided (standing instruction, review pending):** (a)

  Hook INT 70h once at resident start and keep the hook until unload.
  Poll on every second qualified periodic interrupt, about 1.95 ms
  between services. Keep the existing INT 8 chain and the normal
  18.2 Hz BIOS timer cadence for timer TSRs.

  At hook time save the register A rate field, register B's PIE bit
  and the PIC mask bits for IRQ 8 (slave A1h bit 0) and IRQ 2 (master
  21h bit 2). Require the normal 32.768 kHz time base. Set register A
  RS=0110b for 1024 Hz, set PIE and unmask both IRQs. Use masked updates to preserve all
  unrelated RTC and PIC bits. Perform CMOS index and data accesses
  with interrupts disabled, restoring the caller's interrupt state
  afterward. Preserve the NMI-disable bit (port 70h bit 7) as found
  on each index write. Restore the saved index before restoring
  interrupts. Obtain the index and NMI bit from qualified readback
  or a platform-provided latch state. If that state is unavailable,
  leave CMOS untouched and enter the degraded clock state.

  On INT 70h, snapshot the BIOS wait state and independent elapsed
  time at entry, then chain to the previous handler before doing
  resident work. That handler alone reads and clears register C and
  sends the PIC end-of-interrupt. Compare the resident's periodic-slot
  bookkeeping with elapsed time and with BIOS wait progress across the
  chain. Establish the phase during an active BIOS wait by observing
  count decrements or completion in the expected periodic slots on
  a qualified BIOS whose wait advances only on periodic interrupts.

  Outside a wait, admit only configurations where IRQ 8 can come
  solely from the RTC periodic source. Require RTC alarm and
  update-ended interrupt enables (register B AIE and UIE) to stay
  clear, and qualify each hardware and mode combination to exclude
  any other IRQ 8 producer, including injected or reflected entries
  without a periodic interrupt. Verify that the BIOS, other software
  and any virtualizer cannot introduce another source while this route
  is active, including between checks. Check AIE and UIE at admission,
  before and after the non-wait INT 70h chain, and during INT 8
  maintenance outside waits. Leave both enables under their existing
  owner's control. If either is set or exclusive periodic delivery
  cannot be established, skip RTC polling, close the maintenance gate
  and roll back to fallback admission.

  The previous handler consumes register C, so an in-slot alarm or
  update-ended IRQ can look exactly like the periodic IRQ it replaces.
  Restricting admission to configurations that exclude substitution
  makes slot timing usable while preserving the previous handler's
  ownership of register C.

  Accept at most one entry per predicted slot with a measured jitter
  window smaller than half the 976.5625 us period. Require a stable
  phase and consecutive slots, with verified wait progress during
  a BIOS wait. Use an independent elapsed-time source with enough
  resolution to resolve the windows in the selected mode. Missing or
  ambiguous progress fails qualification.

  Qualify at least eight consecutive periodic intervals at the
  intended cadence during a BIOS wait and eight outside a wait in a
  bounded load self-test. Preserve an existing wait. If one is already
  active, allow bounded completion before starting a self-test wait.
  Requalify after enhanced exit before restarting serial polling.
  Missing periodic progress, an unsuitable independent time base or
  a chained handler that clears PIE on ordinary non-wait ticks fails
  the RTC route and triggers rollback and fallback admission. While
  testing or running the RTC route, compare PIE before and after
  the INT 70h chain on non-wait entries to detect this case.

  On return from INT 70h, re-arm PIE outside an active BIOS wait
  following wait completion. For an ordinary non-wait tick, apply
  the handler check above before any maintenance. Chain INT 15h AH=83h and AH=86h first and
  preserve the chained service's return flags and status. Re-arm
  PIE after completion or cancellation. AH=83h AL=00h starts an
  asynchronous wait, AL=01h cancels it, and AH=86h blocks until
  completion. Use the chained INT 8 path to check PIE and the rate
  outside a wait. Log an external rate change once without keyboard
  data, restore 1024 Hz and requalify the periodic phase before
  resuming RTC service. Apply the service-gap limit across this pause. In all three hooks gate PIE re-arm and
  rate correction on RTC qualification in progress or an active
  RTC route, and an inactive BIOS wait. On fallback or unload
  quiescence close that gate before rollback. Subsequent hook
  calls can finish deferred restoration after the wait, and
  otherwise leave RTC and PIC settings alone.

  See the IBM PC AT Technical Reference BIOS listing for INT 15h
  AH=83h and AH=86h and the BIOS data area definitions. BDA
  40:98-9B holds the wait flag pointer, 40:9C-9F the remaining
  count and 40:A0 bit 0 the active flag. Use the MC146818 data
  sheet register A rate-select table and registers A-C. The
  approximately 976 us wait-count decrement is a convention of
  supported BIOSes at 1024 Hz. Verify that accounting on each
  supported BIOS and mode, including that alarm-only and
  update-ended-only entries cannot advance the wait.

  A failed RTC qualification records and logs the typed degraded
  clock state. Restore RTC and PIC state under the ownership and
  BIOS-wait rules below. Once restoration is complete, INT 70h
  passes through and the chained INT 8 can poll at 18.2 Hz.
  A live claim may continue only if it qualifies for that route.

  On the RTC route apply the slice 9 continuous-input service-gap
  budget. At 9600 the FIFO fills in 16.67 ms and at 19200 in
  8.33 ms. The degraded route's nominal interval is about 55 ms.
  Qualify it only for a controller, protocol, baud and mode with
  a documented or independently established maximum of 15 arriving
  bytes in any interval as long as the measured worst BIOS-tick
  service gap, including jitter and time to first read. For example,
  bursts of up to 15 bytes qualify if the minimum quiet gap between
  them exceeds that worst service gap. Prove that each poll drains
  the FIFO under that bound, the 512-byte queue drains under load
  and framing and release deadlines still hold. Apply the same
  admission rule to temporary stream checks. A few valid frames
  can verify the format and baud only. Refuse continuous streams
  and any unqualified burst or gap with a typed timer refusal.

  Measure the service gap and check tick progress using elapsed
  time independent of the poll clock, including at serialized
  foreground entries. If the selected route exceeds its qualified
  service gap, or degraded polling overruns the FIFO, retire the
  claim, release any held serial button and record a typed timer
  refusal.

  On fallback or unload restore the saved register A rate, PIE
  and the two PIC mask bits individually only while they still have
  the values the resident left. Defer restoration that would disturb an
  active BIOS wait until it completes or is cancelled. At unload
  keep the chain and restoration path available while rollback
  is pending. Restore each hooked vector only while it still points
  to the resident handler. If a later hook can still chain to the resident, refuse
  unload and leave the handler resident and serial polling quiesced.

  Qualify IRQ 8 delivery and chaining, including standard-mode
  reflection. In every RTC mode read BIOS timekeeping and INT 15h
  AH=83h and AH=86h waits with serial polling afterward, including
  AH=83h cancellation. Read both baud rates under load on the RTC
  route and qualify eligible burst streams separately on fallback. In Windows 3.1 standard
  mode also read TIMER.DRV/MMSYSTEM coexistence during MIDI and wave
  playback.

- Q42. Absolute mouse events on early Windows. (a, recommended)
  Qualify the documented absolute event semantics and installed
  OEM binding independently on each 1.x/2.x version and on the
  3.0 real/standard and 3.1 standard mouse driver paths. Read calibrated
  endpoints, motion direction, primary-button order and a held
  contact across exit. (b) Where absolute events cannot be proven,
  qualify the slice 3 relative delta fallback with acceleration
  off. Refuse the version and mode if neither route passes. Keep
  DOS INT 33h range and mickey semantics as specified in slice 3.


## 4. Work order, file rules and guest legs

### Device scope

Use the devices supported by USBWIN 1.3's code and use Linux drivers
as references under the repository's provenance rules. Files that
follow Linux drivers keep GPL-2.0-only and a NOTICE.md row. The
device list is docs/device-list.md under task 8.6. This plan adds
no device beyond that list. Re-check every slice against it when
task 8.6 supplies it.

| Slice | Device kinds within this plan |
|---|---|
| 0 | PS/2 controller command-byte reply handling. |
| 1 | DOS I2C HID mice, pads, keyboards, touch screens and pens through the hosted module. Screens and pens supply plain absolute pointer input. |
| 2 | PS/2 mice, pads and sticks, with BIOS PS/2 keyboard coexistence. Later, package the DOS I2C HID devices from slice 1. |
| 3 | PS/2 mice, pads and sticks and, once the DOS module is ready, its I2C pointer sources. Provides INT 33h and the eligible Windows pointer front ends. |
| 4 | Enhanced-mode PS/2 mice, pads and sticks and VKD keyboard coexistence. Later, SMBus pads and their supported stick paths, and I2C HID mice and pads. |
| 5 | PS/2 pads, standalone sticks and pad pass-through sticks first, then the supported SMBus stick and shared engine paths. |
| 6 | Diagnostics for the supported pointer and keyboard routes as they land, including touch and pen. |
| 7 | I2C HID keyboards with the existing PS/2 keyboard path active for coexistence. |
| 8 | Enhanced-mode I2C HID touch screens and pens and their eligible mouse fallback. |
| 9 | Enhanced-mode serial touch devices and the Q30 absolute serial pointer on DOS and Windows real/standard mode. |
| 10 | Client and setup for the supported mice, pads, sticks, keyboards, touch screens and pens as their routes land. |
| 11 | Combined proof and documentation for the device kinds above. |

### Slice status after the decisions

| Slice | Work that can proceed | Remaining gates |
|---|---|---|
| 0 | Ambiguous replies are handled by the DOS and VxD callers. The host results are in [task 5.11's test record](../testing/kbc-command-byte.md). | The full VxD gate at the platform pin and the open AT bit 3 change remain. The bit 3 limit applies to affected controllers. |
| 1 | Loader and admission spike on the published interfaces. | Positive paired I2C admission waits for the Q27 platform amendment, usable pin, coexistence fixture, and writer/reader proof. |
| 2 | Resident PS/2, settings and multiplex design under Q33/Q40. | DOS I2C packaging waits for slice 1. |
| 3 | INT 33h contract and independent pointer front ends under Q28/Q31. | Dual-resident delivery waits for the rdc-usb-dos contract. Early Windows shipping needs the documented Setup proof or Q39 disposition. |
| 4 | Static PS/2 and SMBus work, and Q28 VMD/VPICD qualification. | Platform I2C binding waits for the published claim/service evidence under Q27. DOS VM integration needs the slice 3 feed and both VMM readings. |
| 5 | Parity/defaults, ELAN qualification and Ctrl lifetime under Q32/Q34/Q35. | Integration needs slices 2, 3 and the static PS/2 part of 4. Features without verified protocol or modifier signals remain disabled. |
| 6 | Resident/static diagnostics and bounded snapshot and multiplex design under Q36/Q40. | DOS module diagnostics need slice 1 and a published module snapshot ABI. |
| 7 | DOS, real/standard and VKD route design under Q29. | Delivery needs the relevant I2C host, verified injection and modifier handling. Keep the Q29 real/standard refusal for controllers without usable D2h. |
| 8 | Touch translation and lifecycle design under Q35. | Live I2C proof needs slice 4 platform binding. |
| 9 | Both serial routes and their Setup/proof design under Q30/Q37/Q40/Q41/Q42. | Live claims need per-mode port, schedule and pointer delivery qualification. |
| 10 | Client, Setup, diagnostics interface and Win16 helper design under Q31/Q32/Q33/Q36/Q38/Q39/Q40. | Work follows the producing slices. Hold an early Windows shipping path when Setup cannot provide I5 parity until the maintainers decide the specific exception. |
| 11 | Independent PS/2 readings and documentation as producing slices land. | Combined proof waits for the relevant routes, installation, supported guest images and the external contracts for paired paths. |

### Bench and integration order

Use QEMU alpspad for the Dell Latitude D800 ALPS v2 DualPoint
(E7 id 63:03:C8), `-device synpad,profile=nav50` for the Acer Aspire
One NAV50, and tpstick for the standalone stick. The NAV50 profile
sets ident 0x024717 (firmware 7.2), model 0x01C0B1, and the caps,
ext, ext0c, xmax, ymax and fwid properties (synpad.c:12-13). The
default profile is firmware 7.4 (synpad.c:5). Real D800
and NAV50 readings are not planned before the first release. No kit
goes to reporters before that release. The ThinkPad P14s is outside
this record.

Finish slice 0 first. Move the PS/2 parts of slices 2, 3 and 5 ahead
of the slice 1 loader/I2C spike and all I2C routes. Start with the
resident PS/2 path on DOS and the Windows 3.x pointer front ends,
the ALPS v2 and Synaptics pad paths, and the stick paths. Keep the
PS/2 keyboard working through BIOS on DOS, through the Windows
keyboard driver in real/standard mode and through VKD in enhanced
mode. Finish the slice 3 delivery contract before integrating slice 5.
Enhanced slice 5 integration also needs the PS/2-only static image
from slice 4. The initial slice 2 build needs only the resident PS/2
path. Its I2C packaging depends on the slice 1 spike and Q27 platform amendment.

### Maintainer file rules

Task 8.1 owns src/core/touch, touchhost.c, touch.h and
touch-settings.tsv. This record leaves those files untouched,
including the shared serial parser, and requests needed edits
through the maintainers. DOS-only and 3.x-only implementations go
in new files. While task 3.2 has yet to start, shared files such as
src/vxd/*, rdchctl.h, rdchdiag.h, rdchset.tsv, src/core/ps2 and
src/core/diag may be edited in small separate commits. The
maintainers merge those commits early so task 3.2 can rebase on
them. Every change in 9x behavior requires a host test.

| Slice | New files for DOS and Windows 3.x | Shared edits in separate commits and prerequisites |
|---|---|---|
| 0 | Host fixture additions where needed. | First change to src/core/ps2/dos9x/kbc.c for task 5.11, with the local gate above. |
| 1 | Hosted DOS I2C client, module build, Step A ring reader and spike fixtures. | Starts after the first PS/2 work. The platform supplies Step A /NOKBC routing under record 0007 step 1c. Move to the Step A platform pin before this DOS slice ships. |
| 2 | DOS resident identity, entry and build files, and DOS settings adapter. | Keep the common bounded settings parser and settings tables reusable. Integrate slice 1's ring reader against the Step A platform pin before I2C module packaging. |
| 3 | DOS INT 33h service and 1.x to 3.x front-end integration and build files. | Keep mailbox and pointer declarations reusable. Integrate after resident PS/2 in slice 2. |
| 4 | Windows 3.x static DDB entry, build script and binding adapters. | Keep src/vxd and shared PS/2 hooks reusable. Integrate the PS/2 image after slice 3, followed by SMBus and eligible I2C. |
| 5 | DOS and 3.x stick host adapters where needed. | Keep PS/2 decode, TrackPoint registers and pad engine changes in common files. Integrate after slices 2 and 3 on DOS and after the PS/2 image in slice 4 on enhanced mode. |
| 6 | DOS and enhanced collectors, and DOS module and multiplex adapters. | Keep src/core/diag, rdchdiag.h, rdchctl.h and the log core reusable. Integrate collectors after the applicable host and the bridge after slice 1. |
| 7 | DOS and enhanced keyboard delivery adapters and fixtures. | Keep reusable parser changes separate. Integrate after the applicable I2C path in slices 1, 2 and 4. |
| 8 | Enhanced I2C touch binding. | Use task 8.1's touch contract and the slice 4 I2C route. |
| 9 | Resident UART receive and RTC service, enhanced serial transport and player. | Integrate the RTC and BIOS-tick fallback with the slice 2 resident hooks. Use task 8.1's parser and touch contract after slices 4 and 6. |
| 10 | DOS and Win16 clients, applet, report writer and setup entry files. | Keep shared settings and control interfaces reusable. Integrate each client part after its producing slices. |
| 11 | Combined guest fixtures, evidence and per-mode documentation. | Record combined proof after its routes and clients are available. |

Each producing slice supplies its new tests and provenance rows
where applicable. Record 0007 section 3 (the build plan) assigns the 9x RDCMOU.DRV
and RDCWHL.EXE builds to src/vxd/build-win.cmd, which writes out/9x.
This plan adds a separate 3.x front-end build and keeps its binaries
in distinct output directories for the packages in section 5.

### Minimum guest legs

Use one MS-DOS leg and one Windows 3.1 enhanced-mode leg. Reuse
those guest configurations for the later transports as they land.
For the first PS/2 readings, boot each leg with each pad model in
turn on the aux port. Use the D800 ALPS v2 DualPoint model
(alpspad, E7 id 63:03:C8) and the Synaptics synpad NAV50 profile
from the bench settings above. Exercise the BIOS and VKD keyboard paths
with a PS/2 keyboard and record only pass/fail keyboard verdicts.
Use host fixtures for protocol, settings, state and fault cases
that do not require a guest.

| Behaviour requiring a guest | MS-DOS leg | Windows 3.1 enhanced-mode leg |
|---|---|---|
| PS/2 IRQ delivery, pointer and stick output, and keyboard coexistence | Check pad and stick delivery, INT 33h pointer and wheel, and BIOS keyboard input while aux is active. These cross the resident IRQ and BIOS interfaces. | Check desktop pointer and stick, the Windows callback and a DOS box, and VKD keyboard input. These show native and virtual input delivery under the static owner. |
| Admission, ownership and teardown | Boot the resident image and exercise the eligible claim and a conflicting owner. Read resident memory and confirm the previous service survives refusal. These depend on live vectors and memory placement. | Boot the static image, enter from DOS and exit back to DOS. Verify callback retirement, one input owner and restored DOS delivery. Read SMBus takeover and PS/2 return on the same leg when a suitable fixture is available. These depend on VMM arbitration and live guest routing. |
| I2C pointer and keyboard delivery | After the spike, check module discovery, delivery via the ring and BIOS-visible keyboard and pointer effects, including the screen/pen absolute-pointer fallback. These depend on the pinned platform image and DOS delivery interfaces. | Check the I2C mouse/pad and keyboard routes through the available platform services and VKD. Check mode exit for stale or held input. This exercises actual service binding and transition back to DOS. |
| Serial touch pointer | Run all four streams in one MS-DOS configuration, including calibration and both INT 33h ownership outcomes. Follow the additional per-mode readings in slice 9. | Use one serial protocol for enhanced ownership and hand-over. |
| Translated touch and pen | | Check I2C touch/pen and serial touch in separate model boots as needed, including busy-port refusal, client calibration and release on exit. These exercise guest port ownership and the live Windows input and calibration paths. |
| Install, client and diagnostics | Check install and removal, settings after restart, bounded INT 2Fh access, and report save and reread after restart. These depend on DOS boot files, live caller memory and the filesystem. | Check setup/reinstall and restore, applet and settings, diagnostic image identity and INT 2Fh from a DOS box, and report save and reread. These depend on actual Windows bindings, caller mapping and restart behavior. |

The guest lists under section 2 describe coverage for the later
release gate where they exceed these two legs. FreeDOS, Windows
3.0, Windows 3.1 standard and the rest of the full task 3.6
matrix wait for that gate. Slice 11 keeps the release-gate set.

## 5. Release layout (8.7)

Task 8.7 puts DOS and Windows 1.x to 3.x real and standard mode in
dos/. It puts Windows 3.x enhanced mode and its SETUP.EXE in win1-3/.
An enhanced installation adds or stages the DOS package when return
to DOS needs its resident driver. A static-only install can use its
own settings path under Q33.

| Output | dos/ | win1-3/ |
|---|---|---|
| RDCHDRV.SYS | DOS resident loader | |
| RDCHCORE.BIN | DOS resident core | |
| .MOD | Platform-hosted DOS I2C HID client | |
| RDCMO12.DRV | Eligible 1.x/2.x mouse front end | |
| RDCMOU.DRV | 3.x real/standard mouse front end | Same 3.x binary, enhanced callback |
| RDCWHL.EXE | 3.x wheel helper where supported | 3.x enhanced wheel helper |
| RDCHID.386 | | Static enhanced driver |
| RDCHCFG.EXE | DOS settings and reports | |
| RDCHCFGW.EXE | 3.x real/standard settings and reports | 3.x enhanced settings and reports |
| RDCHINST.EXE | DOS and real/standard installer | |
| RDCHUNIN.EXE | DOS and real/standard uninstaller | Enhanced removal utility (Q31/Q39 restore policy) |
| SETUP.EXE | | Enhanced installation entry |
| RDCTHLPW.EXE and RDCTAPIW.DLL | | Enhanced touch helpers |

Build one 3.x RDCMOU.DRV and stage it in both packages. The
Win16 NE target and exported mouse entry points are common to
the 3.x modes, and mode detection can select the resident mailbox
or the enhanced PM callback at run time. One binary allows the
same Windows installation to switch modes without swapping its
mouse binding. Check imports on 3.0 and 3.1 and verify admission,
delivery and exit in each supported mode. The separate 9x binary
comes from the build in record 0007 section 3.

### Slice 4 static PM registration and give-back

For a qualified static route, a new PM function 1 registration uses the
existing BX=HID_PM_MOUSE_ASYNC opt-in. After owner, callback and idle
checks it returns HID_PM_MOUSE_PENDING regardless of keyboard replay.
The system-VM callback or idle handler starts the controller transaction
after replay drains and reports DI=HID_MOUSE_PS2_READY. In BX, bit 0
means the route is active, HID_PS2_LEAVE_ALONE holds off BIOS setup,
and zero permits BIOS setup. PM function 4 holds off BIOS setup while
registration or checked give-back is pending. Function 2 cancels the
registration and any later notification. Q28 still gates production.

Function 1 returns PENDING only with a wakeup that does not wait for
system idle. The request arms its own 10 ms timeout, which also queues
the priority event and retries a failed event allocation on each tick.
If the timeout cannot be armed, function 1 returns FFFFh at once, keeps
no registration, and the client takes the function 4 status. A wakeup
already armed for keyboard replay does not count, so the outcome does
not depend on replay. If the timeout cannot be re-armed later while no
event is allocated, the system-VM idle callback is the remaining
wakeup, as for retirement cleanup. This double allocation failure is an
accepted limit.

The static PM path is reached only through the Windows 3.x front end
of the separate 3.x build in section 4 (Maintainer file rules). That
front end passes BX=HID_PM_MOUSE_ASYNC to function 1. The packaged
RDCMOU.DRV is the 9x build and passes the opt-in only on Windows 95 and
later. On 3.x its function 1 carries the lookup ID, the static image
refuses it, and function 4 selects the BIOS/VMD route. The DOS-line
PLATMOU build binds PLAT. The reason is ownership. The 3.x front-end
build belongs to slice 3 and its package to section 5. Changing the
9x binary's version gate would change 9x behaviour that task 3.2
shares. This slice's standalone milestone is not counted, and Q28's
gate stays closed, until that build exists and its function 1
arguments are tested against the static image.

The first validated command byte supplies the aux snapshot before
any aux write. Give-back requires a fresh validated byte, a checked
merged write and a checked keyboard close before BIOS setup is safe.
DI=HID_MOUSE_ROUTE_LOST (4) releases a retired route after its final
button release. With HID_PS2_LEAVE_ALONE in BX, the enabled client
waits for a second DI=4 with BX=0 after successful give-back. An
initial READY carrying LEAVE_ALONE after failed setup can also be
followed by that completion. Disable and VM termination end the
notification lifetime. Sys_VM_Terminate makes no Win16 call. It drops a
pending button release, as System_Exit does, because a PM client that
ended without Disable may have lost its selectors. Runtime recovery allows up to eight retries
at least 10 ms apart through timeout, event and system-VM idle
delivery. If they fail, the retained snapshot continues to inhibit
BIOS setup, and explicit teardown can try again.

Device_Init installs the INT 15h hook and the system-VM idle callback
for a qualified route, because Hook_V86_Int_Chain is available during
initialization only (3.1 VDAG). Call_When_Idle is installed at the same
point. Both chain or return at once while no route is active. The
production image calls neither. Function 1 refuses when either failed
at Device_Init. The idle callback takes EBX as the
system VM and reads the client registers from its CB_Client_Pointer.
It replays keys and retries give-back from any VM. Win16 callbacks and
controller start wait until Get_Cur_VM_Handle returns the system VM.

Replay consults VKD_Get_Kbd_Owner for the focus VM's creating and
non-executable flags before forcing keys, including on orderly exit.
A priority event with an allocated handle can remain pending across
timeout ticks. The watchdog counts allocation failures and lets an
allocated callback run when the VM becomes eligible.

A deferred give-back belongs to the IRQ 12 claim it was taken under.
Release unvirtualizes IRQ 12 with VPICD_Force_Default_Behavior. Before
each later attempt, at runtime or at teardown, the give-back requires
VPICD_Get_IRQ_Complete_Status to report IRQ 12 unvirtualized (3.1
VDAG). If another device has virtualized it, the snapshot is dropped
and no further controller transaction is made. PM function 4, READY and
route-loss notices then carry HID_PS2_LEAVE_ALONE until RDCHID claims
IRQ 12 again. A deferred give-back also needs a later replay
opportunity for the keyboard bytes its transaction reads. It is not
attempted at Sys_Critical_Exit or at a System_Exit without
Sys_VM_Terminate. A route still active at those messages still gets its
release transaction, because RDCHID owns the port until then. Keyboard
bytes that transaction reads have no replay. This is an accepted limit,
as for the queue PLAT.386 discards at the same messages.

Host coverage exercises first-write failure with failed rollback,
runtime restore-write and close recovery and Win16 notification,
focus-VM deferral at event and exit, delayed event dispatch, and PM
admission with empty and backpressured replay.


### Slice 4 the PS/2 touch pad in enhanced mode

This section answers what Q28 left open for a PS/2 touch pad and amends the
admission, give-back and INT 15h text above. The rest of Q28 stays.

**What Windows does.** The sources of VKD and VMD in the public Windows 3.0
and 3.1 DDKs settle the ownership of IRQ 12:

- VKD, not VMD, serves a PS/2 pointing device. At Device_Init it sets the
  device up once through the BIOS (three-byte packets, 1:1, 8 counts per mm,
  40 reports a second, reporting on) and virtualizes IRQ 12 with
  VPICD_Opt_Can_Share, whether or not a mouse driver is loaded. VMD is told of
  a PS/2 mouse and does not virtualize the IRQ for it.
- From then on VKD answers INT 15h AH=C2h of every virtual machine by itself.
  It keeps a handler and an enabled flag for each machine, never writes to
  the device, and gives the packets to the machine that owns the mouse.
- So the exclusive claim above can never succeed on a computer whose BIOS has
  a pointing device, and a pad that is reset at give-back stays silent:
  neither VKD nor a later C200h turns its reporting on again.

**The ways compared.**

| Way | What it gives | Why or why not |
|---|---|---|
| RDCHID.386 shares IRQ 12 with VKD, decodes the pad, and calls the RDCMOU.DRV callback or the DOS machine's BIOS handler | Gestures in Windows, pointer and taps in a full-screen DOS box with any BIOS mouse driver | Chosen. The decoder, the owner and the callback exist. VKD's own state stays right underneath and takes over at any time. |
| Only switch the pad and leave the port to VKD, decode in RDCMOU.DRV or behind VMD | Gestures in Windows | Not taken. VKD queues three bytes at a time and throws packets away in threes, so six-byte packets lose their place. VMD has no packet path. A DOS box would get native packets it cannot read. |
| Put decoded packets back into the controller (D3h) for VKD to deliver | Everything VKD serves | Not taken. It needs a controller command per byte while the pad streams, and D3h is not present everywhere. |
| rdc-usb-dos's enhanced mode driver, WINUSB 1.4 and USBWIN 1.3 | A callback into the mouse driver; rdc-usb-dos also writes its resident INT 33h block for DOS boxes | The callback is the one used here. RDCHDRV.SYS has no INT 33h service, so a block has no reader. The other two answer C2h calls with success and send a DOS box nothing. |

**Admission.** RDCHID.386 takes the port only when all of these hold:

- RDCHDRV.SYS had a Synaptics pad of the new absolute format in its own
  protocol when enhanced mode started. The core names such a pad with flag
  00400000h of the control block, the resident leaves flag 00040000h there at
  INT 2Fh 1605h, and RDCHID.386 reads it at Init_Complete. With `/NOENHTP`,
  `/NOPS2` or `/NOTP` on the RDCHDRV.SYS line, with any other pad, a TrackPoint
  alone or a mouse, and without the resident the flag is clear, the port is not
  touched and Windows runs as before.
- No PLAT.386 or WINUSB.386 with input is present.
- VKD serves the port: IRQ 12 is virtualized at Init_Complete and VKD answers
  C206h in the system VM. Otherwise there is nobody to share with and nobody
  to give the port back to.
- The setup finds a pad the image decodes. When it does not, the port goes
  back at once.

The claim shares the IRQ. VPICD calls the last to virtualize a shared IRQ
first. While the route is active no interrupt goes on to VKD, also not one
without a byte: the pad's next byte can arrive before VKD looks, and VKD would
take it out of the packet. The share is taken at Init_Complete and kept for the session:
VPICD_Force_Default_Behavior speaks of the IRQ and not of one owner. While no
route is active the handler passes every interrupt on.

VKD counts the bytes in threes and never starts again, so a byte too many or
too few garbles its pointer for good. The port is therefore taken only between
two packets: when nothing has gone to VKD for 8 ms and nothing waits. The bytes
of a packet follow each other within 5 ms, and at VKD's 40 reports a second
the packets are 25 ms apart. When no such moment comes in 100 timer ticks,
Windows keeps the port.

The waits for a device's self test use the processor's time stamp counter with
the rate RDCHDRV.SYS measured and left in its control block. Reads of port 80h
can be much faster than a microsecond; a wait cut short leaves the self test's
two bytes for VKD. Without a measured rate the port is not taken.

The SMBus side of a pad stays out of this image until it has its own readings.
The families of record 0027 stay out too: with them the image is larger than
its limit. Such a pad stays with Windows as a plain mouse.

**Give-back.** After the reset the pad gets VKD's set-up again (E6h, E8h 03h,
F3h 40, F4h) and the port its aux bits, all in the transaction of that reset.
A second transaction right behind the first would take a key that waited for
the keyboard interface to open while its interrupt is still on the way to VKD;
Windows 3.0 then ended with IRQ 1 masked, and DOS had no keyboard. Setting a
lost pad up again and giving the port back after a set-up that failed need
two, so both wait for VKD to take such a key. A key saved
in a transaction goes to VKD before interrupts open again, ahead of its own
release. A pad whose reset failed is still in its own protocol, so VKD gets
nothing from it: every retry begins with the reset. A device that does
not answer, or a controller that does not, is tried again with the retries
above, and after the last one once a second for as long as Windows runs.
Windows' own way to the pointer goes through VKD and writes nothing to the pad
or the controller, so nothing else would open the keyboard interface or the
port, or switch the pad's reports on. Where only the reports are owed, Windows
has the port again and is told so at once. These tries leave out the comfort
settings: each command without an answer keeps the keyboard interface closed
for 30 ms. The first byte of a report ends them, and none begins inside one.
A keyboard interface or a port still owed when Windows ends is tried once
more; the reports need nothing then, because VKD resets the device through
the BIOS. The successor rule above is
gone with the exclusive claim: VKD's share of the IRQ says nothing of a third
owner.

A pad that falls back to its power-on protocol is seen by its packets: twelve
or more that do not decode and none that does in a second. It is set up again,
and when that fails the port goes back. A pad that resets itself says AAh 00h
after the silence of its self test and sends nothing behind it; it is set up again
within two seconds. A resume notification (Power_Event of the 3.1 VMM) does it
at once. A pad that goes silent without either looks like an idle pad, to VKD
as well.

The DOS builds drop a packet that pauses for more than 40 ms. Here, and in
`RDCHID.VXD`, a packet of a Synaptics pad (not of the first ones, whose format
is another) is dropped from 500 ms on, whatever comes next, and after more than
40 ms only when the next byte looks like the first of a packet, which a motion
byte of an intact packet can do too. A TrackPoint behind the pad states the
release of its button once, and with 40 ms some releases were lost and the
button stayed down. A clock that steps can account for it: Get_System_Time was
seen to stand still for some 52 ms and then to go on by some 54 ms at once. Read
in the emulator on Windows 3.11 with a test image that compares it with the
processor's time stamp counter, 22 such steps in 600 clicks, none backwards.
Where a step fell in a lost release was not read. 600 clicks of the TrackPoint,
four times each: with 40 ms three of the four lost a release, with this rule
none. What stays open is in [issue
0011](../issues/0011-touch-pad-report-dropped-at-a-clock-step.md).

VKD_Force_Keys restores ECX before it returns, against its description, so a
refused batch does not say how much went in. The keyboard bytes a controller
transaction saved are replayed one at a time. When VKD's own buffer is full
the rest waits, and a key released meanwhile can overtake its press.

**DOS boxes.** RDCHID.386 hooks INT 15h after VKD and is called first. It
records the handler and the enabled flag of each machine by VKD's rules and
passes every call on. A report goes to the machine VMD_Get_Mouse_Owner names.
For the system VM that is the RDCMOU.DRV callback. For another machine the
report becomes three-byte packets, and an event in that machine calls its
handler with status, X, Y and Z on the stack, interrupts off, as the BIOS
does. Buttons go out in order; motion with the same buttons is added up; a
full queue keeps the final level. A machine without a handler gets nothing.
The machine that loses the mouse gets its buttons released, with or without
another report.

What a DOS box has with this, against Windows without it:

| | Windows alone | With this route |
|---|---|---|
| Full screen, a DOS mouse driver loaded before Windows or in the box | Pointer and the pad's buttons | The same, and taps |
| Full screen, no DOS mouse driver | Nothing | Nothing |
| In a window | Windows' pointer | The same |
| Two-finger scroll in a DOS program | No | No: the BIOS packet has no wheel |
| A program that installs a protected-mode C207h handler of its own | Pointer | No pointer. VKD hooks that interrupt in protected mode, this image does not, so a real-mode handler the same machine had before goes on being called. |

**Exit and a crash.** Sys_VM_Terminate gives the port back before VKD's
System_Exit resets the device through the BIOS, and RDCHDRV.SYS takes the pad
again at 1606h as before. When Windows ends without Sys_VM_Terminate,
System_Exit gives the port back, whichever machine is current, so that VKD's
BIOS call can read the device's answers. Keyboard bytes that arrive inside
that transaction are lost, as at any System_Exit.

**The switch.** `/NOENHTP` on the RDCHDRV.SYS line keeps the pad a plain mouse in
enhanced mode and leaves its gestures in DOS and in real and standard mode. It
is winhid's own switch and takes no bit of the platform's option words.
RDCHID.386 reads no options itself (question Q33). `/NOTP` turns the gestures
off everywhere. `/NOVXD` is no such switch: Setup names RDCHID.386 in
SYSTEM.INI. An older file beside the new ones is harmless: without the flag or
without RDCMOU.DRV's request the port stays with Windows.

**Why Synaptics alone.** `qemu-models` has no pad of ALPS v2 or of
Elantech v2 to v4, so nothing could be read of them in enhanced mode, and all
families together do not fit into the image. They stay with Windows as plain
mice, and nothing is sent to them. `s4pads.c` stands in for the code of ALPS
and Elantech, which would never be called.

**Tests.** ts4host runs the shared claim, the refusals, the set-up after
give-back, the silent device, the DOS queue and the switch between machines
against models of VPICD, VKD and the controller, with altered copies that must
fail. Guest readings on Windows 3.0, 3.1 and Windows for Workgroups 3.11
enhanced: tap, two-finger scroll, tap and hold, pointer and keyboard; a
full-screen DOS box with CuteMouse loaded before Windows and in the box; back
to DOS; a second start; and a plain mouse without a pad.

## 6. The DOS-line Setup in the first release (slice 10, part 4)

The maintainers placed an installer for the DOS and Windows 1.x to 3.x
drivers in the first release. This section is the release 1 form of
slice 10 part 4 and of record 0011 section 5. It narrows them where a
producing slice has not landed and leaves their rules in force elsewhere.
Record 0019 section 4 (the I2C bus driver) and section 9 (the pointer
files and their identity) apply. New names and messages are Draft.

### 6.1 What ships and what waits

| Component | Release 1 | Files |
|---|---|---|
| DOS input driver | Installed. PS/2 mice, pads and sticks; BIOS keeps the keyboard. | `RDCHDRV.SYS`, `RDCHCORE.BIN` |
| I2C HID on DOS and 3.x | Installed when a selected device kind needs it and the kit carries the platform pair (6.15). | `RDCHI2C.MOD`, platform `PLATDRV.SYS`, `PLATCORE.BIN`, `PLAT.386` |
| Windows 3.1 and 3.11 standard mode | Installed per selected tree. | `RDCMOU.DRV`, `RDCWHL.EXE` from `win1-3/` (record 0019 section 9.1) |
| Windows 3.1 and 3.11 enhanced mode | Installed per selected tree. | the above and `RDCHID.386` |
| Program Manager group on 3.0, 3.1 and 3.11 | Created on the next Windows start (6.9). Items "Read Me" and "Uninstall RDC WinHID". | `RDCHWIN.EXE` |
| Windows 3.0 | Installed per selected tree, real and standard mode together and enhanced mode where the tree has it, by the same edits as 3.1. | as for 3.1 |
| Windows 1.x | Linked into the tree's own system files when its Setup chose no mouse (6.14). | `RDCMO12.DRV` |
| Windows 2.x (real mode) | Laid ready for the public Setup of Windows 2.x, which the user runs; `/VERIFY` finishes (6.14). | `RDCMO12.DRV` |
| Windows 95, 98 and Me trees | Listed and left to the family Setup of `95/` or `98-me/` (Q80(a)). | - |
| Settings clients `RDCHCFG.EXE`, `RDCHCFGW.EXE`, the applet, serial touch, touch helpers | Not built yet (slice 10 parts 1 to 3, slice 9). No Setup row; the group gains the Settings item when the client ships (6.12, question B). | - |
| `RDCHID.INI` | Not written. No DOS-line driver reads it yet (the Q33 reader is not built). Setup gains the row with the reader. | - |

The kit folders: `dos/` holds `RDCHINST.EXE`, `RDCHUNIN.EXE`, `RDCHDRV.SYS`,
`RDCHCORE.BIN`, `RDCHI2C.MOD`, `PLATDRV.SYS` and `PLATCORE.BIN`; `win1-3/`
holds `SETUP.EXE`, `RDCHWIN.EXE`, `RDCMOU.DRV`, `RDCMO12.DRV`, `RDCWHL.EXE`,
`RDCHID.386` and `PLAT.386`. RDCHINST reads `win1-3/` and the root `readme.txt`,
`SETTINGS.TXT` and `SHA256.TXT` of the same extracted kit, and refuses a
missing folder or a file whose SHA-256 differs from `SHA256.TXT` (record
0019 section 9.1). A kit built without the platform files does not offer
the I2C component.

### 6.2 Entries and switches

`dos\RDCHINST.EXE` runs from real DOS and is the only program that changes
installation state. It installs in `RDCHID` in the boot drive root; release 1
takes no other install directory, so that every run, recovery included,
finds the record in one place. `RDCHUNIN.EXE`, installed in the install directory,
removes. `win1-3\SETUP.EXE` is a Win16 front end (6.9). This is Q80(a): one
engine owns every shared edit and backup.

| Switch | RDCHINST | RDCHUNIN | Meaning |
|---|---|---|---|
| `/W:dir` | yes | yes | One Windows tree per run. Interactive runs without it may select several. |
| `/MODE:DOS` | yes | yes | Install: the DOS input driver alone. Removal: the DOS input driver and the I2C component; refused while a recorded tree binding remains that the same run does not remove. |
| `/MODE:REAL` | yes | yes | Install: the tree's standard-mode binding. Removal: refused while the tree's enhanced binding remains. |
| `/MODE:ENH` | yes | yes | Install: the tree's enhanced binding, with the standard-mode one where the tree has standard mode (Windows for Workgroups 3.11 has none). Removal: only the enhanced part; the standard-mode binding stays. |
| `/W:dir` without `/MODE:` | yes | yes | Install: interactive choice of the tree's modes; required with `/MODE:` when unattended. Removal: the tree's whole binding. |
| `/NOWIN` | yes | - | Same as `/MODE:DOS`. |
| `/ADD:kinds`, `/DROP:kinds` | yes | - | Select or clear device kinds (6.15, record 0011 section 3.5.8). Before `/O`. `/I2C` and `/NOI2C` are retired and refused with a hint. |
| `/LAST` | - | yes | With `/W:`: also remove the DOS input driver and the I2C component when they were installed only for trees and no other tree binding stays recorded. Used by the group's Uninstall item. |
| `/Y` | yes | yes | Apply without questions. Without component switches it applies the default device kinds to the DOS profile only, together with the recorded trees on an upgrade; another tree is changed unattended only when `/W:` and `/MODE:` name it (record 0011 section 3.2), and `/W:` without `/MODE:` is refused. |
| `/LIST` | yes | yes | Print the component list, any pending recovery and the plan, exit 0; no file is written, no log. Wins over `/Y`. |
| `/NOPAUSE` | yes | yes | No wait at the end. |
| `/K` | - | yes | Keep payload files. |
| `/PURGE` | - | yes | Also delete `[WinWheel]` keys Setup wrote that still hold their installed value. |
| `/O opts...` | yes | - | Last: the rest of the line becomes the `RDCHDRV.SYS` options; without it the recorded options are kept. |
| `/?` | yes | yes | Usage. |
| `/VERIFY` | yes | yes | With `/W:` and `/MODE:REAL`: read what Windows 2.x Setup linked and finish the waiting selection or removal (6.14). |
| `/FROMWIN` | yes | yes | Internal: the run was started by `SETUP.EXE` or `RDCHWIN.EXE` through `ExitWindowsExec` (6.9). |

Switches are case-insensitive; unknown, repeated or conflicting switches
exit 1 before any write. Exit codes are record 0011 section 3.2's 0 to 5.
Both programs refuse with exit 1 and no change unless the environment is
plain real DOS: no Windows (INT 2Fh 1600h, 4680h), no task switcher
(4B02h, 1680h) and no DESQview, classified as `src/dos/store/dosstore.c`
does; an ambiguous answer also refuses. This applies to pending recovery.

### 6.3 Discovery, the component list and refusals

Setup reads, before it shows anything:

- the boot drive, the DOS version and vendor, and the startup file:
  FreeDOS uses `FDCONFIG.SYS` when present and `CONFIG.SYS` otherwise;
- Windows trees from `/W:`, the `PATH` and the first-level directories of
  the boot drive, each probed as the arrived installer's `win_probe` does:
  a 3.x or 9x tree by `WIN.COM`, `WIN.INI`, `SYSTEM.INI` and `SYSTEM\`; a 1.x or 2.x
  tree by `WIN100.BIN` or `WIN200.BIN`, with its mouse read from there (6.14). A 3.x tree's version comes from
  `USER.EXE`'s expected-Windows word and file version, and its installed
  modes from its files: standard when `DOSX.EXE` is in `SYSTEM\` (a 3.0 tree
  always has real mode, which shares the standard-mode binding), enhanced
  when `WIN386.EXE` is; Windows for Workgroups 3.11 (enhanced only) by its
  `WFWSYS.CFG`;
- other owners: the rdc-usb-dos resident by its INT 2Fh answer or an
  `RDCUDOS.SYS` line in any block; the live `RDCHDRV.SYS` and platform
  residents by their INT 2Fh answers, for the status rows; USBWIN 1.3 (INT 2Fh D4h answer,
  `WINUSB.386`, `WINUSB.VXD`, `WINMOUSE.DRV`); older platform input files
  (`PLATMOU.DRV`, `PLATMO12.DRV`, `PLATWHL.EXE`) and any `PLATDRV.SYS` line
  or `PLAT.386` that this Setup did not install; `PLATI2C.INI` in the boot
  root (platform Setup's record, record 0019 section 4); the tree's
  `[boot] mouse.drv` and `[386Enh] mouse=`;
- `AUTOEXEC.BAT`, read only, for a DOS mouse program that would compete
  (`MOUSE`, `CTMOUSE`, `GMOUSE`); found, it is named in the plan with a
  warning and left alone;
- detection for preselection (record 0019 section 2): a PS/2 pointing
  device by INT 11h bit 2 or a successful INT 15h C204h; an I2C controller
  by a PCI scan (INT 1Ah B109h) for class 0Ch/80h or an Intel class 11h/80h
  function, the classes the platform's I2C host starts from before it
  checks its device list; the line "I2C controller found" is a hint only.

The component list on the text screen has one row per component and tree
with "detected", "not detected" or the reason it cannot be selected.
Preselected in interactive runs: each eligible 1.x to 3.11 tree with every
mode it has installed. The drivers follow the device kinds of 6.15. Discovery only preselects:
unattended runs change a tree only when `/W:` and `/MODE:` name it, and
`/LIST` prints what `/Y` would apply. After the restart, RDCHINST run
again (or `/LIST`) shows whether the `RDCHDRV.SYS` resident and, with
I2C, the platform resident and module answer; that is the release 1
verification of the install (record 0019 section 4, Order).

Refusals before any write:

| Found | Result |
|---|---|
| rdc-usb-dos resident or an `RDCUDOS.SYS` line | DOS input driver and 3.x bindings refused, exit 5 (record 0011 section 5.2 step 3, decision 18) until the pointer-source contract exists. |
| USBWIN 1.3 | Refused, exit 5, "Another USB driver for DOS is installed. Remove it first." (found by its files or resident) |
| Older platform input files, a `PLATDRV.SYS` line or `PLAT.386` that Setup did not install, or `PLATI2C.INI` | Every component is refused, exit 5, "Remove the older platform input drivers first." No platform build was released, so any such file is a development build whose input ownership Setup cannot classify (record 0019 section 4). This narrows record 0017 section 4.4's CLIENT_FREE attach and record 0019's reuse of a compatible live pair to release 2. |
| I2C needed on a DOS that reports version 7 or later | The I2C routes are refused for Windows 3.x trees and stay for the DOS profile (6.15): `PLATDRV.SYS` loads `PLAT.386` at the 1605h start only below DOS 7 (platform `winstor.asm`). |
| USBWIN 1.3 files: `WINUSB.SYS` in the startup file, `WINUSB.386` or `WINUSB.VXD` in a tree | As USBWIN 1.3 above. |
| `[boot] mouse.drv` other than `MOUSE.DRV`, `NOMOUSE.DRV`, empty, absent or this package's `RDCMOU.DRV`; or `[386Enh] mouse=` other than `*vmd`, absent or empty | Another product's driver, such as the one of a touch pad's maker. Setup names it, says that it stops working while RDC WinHID is installed, and asks before it replaces it; a "no", and a run with `/Y`, leave the tree as it is (exit 5 when `/W:` names it). Both values are saved and go back with the removal. This amends record 0011 section 5.4 step 11. |
| CPU below 386 | DOS input driver refused: "RDCHDRV.SYS requires a 386 or later." |
| Windows Me as the boot system | DOS input driver refused: Me has no real-mode `CONFIG.SYS` startup. |
| A startup file Setup cannot edit safely (6.5) | DOS input driver refused with the manual line to add. |

A 3.x binding needs the DOS input driver (record 0011 section 5.5 step 3):
Setup binds no tree without it. The I2C component needs the DOS input driver too, which
publishes the peer block `RDCHI2C.MOD` waits for.

### 6.4 Journal, consent and the order of changes

The plan names every file to copy, every line, key and token to change,
every backup and the restart. Interactive runs show it and ask once; a
run with `/FROMWIN` asks once for the changes and the restart together.

Temporary names are given by the journal, not by the object's name: the
entry numbered nn uses `RDCHJnn.NEW` and `RDCHJnn.OLD` in the object's
directory, so two objects with the same stem never share one. Any such
name that exists before the run and is not in the journal refuses the run.

The record `RDCHINST.INI` is itself published in these steps: write
`RDCHINST.NEW`, read it back and commit it; rename `RDCHINST.INI` to
`RDCHINST.OLD`; rename `RDCHINST.NEW` to `RDCHINST.INI`; commit
`RDCHINST.INI` and read it back; only then delete `RDCHINST.OLD`. When the
disk does not confirm the new record, `RDCHINST.OLD` stays and the run
stops with exit 2. A reader that finds no `RDCHINST.INI` uses
`RDCHINST.OLD`; a `RDCHINST.NEW` beside a readable record is deleted. A `RDCHINST.OLD`
beside a readable record is deleted only when that record has no
`Pending`: while a run is open its record may not be confirmed yet, and
the next publication replaces the old copy. A
`RDCHINST.NEW` with neither `RDCHINST.INI` nor `RDCHINST.OLD` beside it is the
first record of a run that stopped before it changed anything: it is deleted,
whole or cut short, and the run goes on. A file of that name that does not
begin as a record is renamed to `RDCHINST.BA0`, or the next free number to
`BA9`; only when none is free do both programs refuse with exit 1. One readable record therefore survives
every interruption.

To commit is INT 21h 68h on the file's own handle from DOS 3.3, its error
checked, then the disk reset (INT 21h 0Dh) and the SMARTDRV flush; below
DOS 3.3 only the disk reset exists.

Apply:

1. Recheck the owners, file states and targets of 6.3.
2. Publish the record with `Pending=apply` and the journal: every object
   the run will create or replace, in order, with its entry number.
   Nothing else is touched before this.
3. First originals, once per install: `CONFIG.WNU` (or `FDCONFIG.WNU`)
   beside the startup file, `SYSTEM.WNU` and `WIN.WNU` in the tree. A removal
   leaves them, and another program may use the name. A file of that name with
   the bytes of now serves as the backup; any other one stays and the next
   name is taken: `.WNH`, then `.WN0` to `.WN9`. When all twelve are taken,
   Setup refuses at step 1. Backups are
   journaled objects like the others.
4. Each object in journal order: write `RDCHJnn.NEW` and read it back
   (payload files are checked against `SHA256.TXT`); if the object exists,
   copy it to `RDCHJnn.OLD`, compare the copy with the SHA-256 the journal
   took of the object, and commit it;
   then put `RDCHJnn.NEW` in its place in one step (delete the object and
   rename `RDCHJnn.NEW` to its name back to back, nothing written between)
   and commit it. A deletion deletes the object after its copy. The journal
   order is copies and built files first, then text edits, then deletions
   (6.14 orders the files of Windows 1.x, and a driver that replaces one in
   use follows the startup file), so each startup
   line names a file that is there at every step: an install copies a
   driver before a line loads it, a removal takes the line out before the
   driver goes.
5. Publish the record with `Pending=commit`, the new state and the same
   journal; delete every `RDCHJnn.OLD`; publish the record without
   `Pending` or journal.

The files the startup lines load (`RDCHDRV.SYS`, `RDCHCORE.BIN`, `RDCHI2C.MOD`,
`PLATDRV.SYS`, `PLATCORE.BIN`, `PLAT.386`) are one set: a loader reads its core
and modules from its own directory and does not check their release. The set
lies in the install directory or in its subdirectory `2`, and `Slot=1` in the
record means the latter. When the kit's set differs from the installed one,
the upgrade writes a whole new set into the directory not in use, the edit
of the startup file changes over to it, and the old set is deleted after
that; the subdirectory goes when it is empty. The computer therefore starts
with the old set or the new one, never with parts of both. The drivers in
the Windows trees follow after the edit of the startup file, so between two
steps a tree can have drivers of the old release beside the resident of the
new one, never the reverse. That works by a rule every release keeps: the
resident goes on answering the interfaces of every earlier release that an
upgrade starts from, with their signatures and layouts, and a new layout
gets a signature of its own beside them. In this release there is one
interface, so both releases of any upgrade within it agree. Dropping an old
interface needs a Setup that first takes the bindings out.

The interruption rule: after a reset at any step, before any rerun, the
machine starts with every file the old and the new state both have, and
no startup line names a missing file or a set of two releases. FAT cannot rename over a name, so
the one moment a replaced file is absent is between the delete and the
rename of step 4; no data is written in it. The host suite stops the run
at every step and checks this first boot before it checks the recovery.

Recovery, for `Pending=apply` and `Pending=remove`, takes the journal
entries in reverse order, each step safe to repeat. An object that existed
and that the run had not replaced yet is left as it is now, and its
`RDCHJnn.OLD`, which the stop may have cut short, is deleted. That is so
when it still has the SHA-256 the journal gives, when no later entry nor its
own has an `RDCHJnn.NEW` or `RDCHJnn.OLD`, for then the run had not come to
it, and when its `RDCHJnn.NEW` is there without an `RDCHJnn.OLD`, or beside
one cut short while the object is still there: other bytes, or no file, are
then a later change, such as the one Windows makes to its
`WIN.INI` when it runs before Setup does. Otherwise an `RDCHJnn.OLD` with
the journal's SHA-256 is put back in the object's place in the same one step
and committed before the next step. When such a copy is missing, the recovery says so and
stops before it puts anything back, so that a later run finds the same. An
object the entry created is deleted when it has the SHA-256 the journal
gives for it. A created file gets its name only when it is whole, so other
bytes, or a file beside a waiting `RDCHJnn.NEW`, are the user's: the
recovery leaves that file and names it. A startup file left this way first
loses its lines that load a driver this recovery deletes (written to
`RDCHJnn.OLD`, then put in place in one step). One that cannot be read
stops the recovery. Then `RDCHJnn.NEW` goes. Finally it publishes the record as it was before the
run (kept in the journaled record as its prior state), or deletes it when
the run was the first install. A deleted record goes last, after any
`RDCHINST.NEW` and `RDCHINST.OLD`, so that no older copy is left to be taken
for it. `Pending=commit` only finishes deleting the
`RDCHJnn.OLD` files and publishes the record without the journal, and it
first commits the record and reads it back: while the disk does not
confirm the record that says the run committed, the originals stay and
the run stops with exit 2. Recovery runs first, after the environment check, and is reported; `/LIST` reports
it without running it. Removal uses the same journal with `Pending=remove`.

### 6.5 What is changed

| Object | Change | Original kept | Undone by |
|---|---|---|---|
| Startup file | The `RDCHDRV.SYS` line, and with I2C the line `DEVICE=<dir>\PLATDRV.SYS /NOPS2 /NOTP /NOKBC /NOSMB /M:RDCHI2C` before it, by the rules below. An upgrade takes out the recorded lines of ours and places them again by the same rules. Each recorded line carries its block, so identical lines in two blocks stay apart. | `CONFIG.WNU` | RDCHUNIN removes the lines it recorded where they are unchanged; a changed one is kept, with the files it loads |
| Install directory (the startup set there or in `2`, 6.4) | `RDCHDRV.SYS`, `RDCHCORE.BIN`, `RDCHUNIN.EXE`, `README.TXT` (the kit `readme.txt`), `SETTINGS.TXT`; with I2C `RDCHI2C.MOD`, `PLATDRV.SYS`, `PLATCORE.BIN` and `PLAT.386`, which `PLATDRV.SYS` loads from its own directory when enhanced mode starts; with a tree `RDCHWIN.EXE` | absence or the replaced file | RDCHUNIN, unless `/K` |
| `<win>\SYSTEM` | `RDCMOU.DRV`, `RDCWHL.EXE` | absence or the replaced file | RDCHUNIN when the tree's last mode goes |
| `<win>\SYSTEM` (enhanced) | `RDCHID.386` | absence or the replaced file | RDCHUNIN with the enhanced part |
| `SYSTEM.INI [boot]` | `mouse.drv=RDCMOU.DRV`; `[boot.description] mouse.drv=RDC WinHID mouse` | value or absence in the record | restored while the value is still Setup's |
| `SYSTEM.INI [386Enh]` (enhanced) | `device=RDCHID.386` unless a `device=` line already names `RDCHID.386`, with or without a path; `mouse=*vmd` where absent, empty or another product's driver (that one in every mode) | absence, or the driver's name in the record | as above; only the bare line Setup wrote is removed |
| `SYSTEM.INI [RDCHID]` | `Installed=1`, the sign the platform's Setup reads | absence | removed with the tree's last mode |
| `WIN100.BIN`, `WIN100.OVL` (1.x) | the MOUSE module (6.14) | `WIN100.WNB`, `WIN100.WNO` | the originals go back byte for byte |
| `WIN.INI [windows] load=` | `RDCWHL.EXE` token appended | the old list | only the owned token is removed |
| `WIN.INI [WinWheel]` | missing keys of record 0011 section 4.1 | absence by key | kept (Q100(a)); `/PURGE` deletes those still at the installed value |
| `WIN.INI [windows] run=`, `[RDCHIDGroup]` | the group request (6.9) | absence | RDCHWIN removes them after Program Manager acknowledged; RDCHUNIN removes a pending create |

The startup file rules. The result must give each boot choice exactly one
`RDCHDRV.SYS` load, after every memory manager (`HIMEM`, `EMM386`, `JEMM`,
`QEMM`, `386MAX`) and platform line of that choice and before any
`RDCUDOS.SYS`; Setup checks this on the edited text and otherwise treats
the file as one it cannot edit safely. An `RDCHDRV.SYS` line Setup did not
record, an `INCLUDE=`, a FreeDOS `CHAIN=`, a submenu or a `DEVICE` line
Setup cannot parse makes the file one it cannot edit safely.

- No menu: one line after the last memory manager or platform line, else
  after the last `DEVICE` or `DEVICEHIGH` line before any `RDCUDOS.SYS`;
  without a memory manager, with a warning that `RDCHDRV.SYS` loads
  without XMS.
- MS-DOS 6 menu (`[MENU]`): each block named by a `MENUITEM` is a choice;
  `[COMMON]` blocks run for every choice at their place. When every memory
  manager is in `[COMMON]` blocks before every choice block and no choice
  block loads one, one line follows them in the last such `[COMMON]`
  block. Otherwise each choice block gets one line after its last memory
  manager, or at its end; a `[COMMON]` block after a choice block that loads
  a memory manager or platform line makes the file unsafe.
- FreeDOS (`MENU` lines, `n?` and `!` prefixes): one unprefixed line as for no
  menu. FreeDOS takes the lines in order and leaves out those of other
  choices, so a line after the last memory manager of the file comes after
  the managers of every choice.

A file Setup cannot edit safely refuses the DOS input driver with the
exact lines to add by hand (6.3). Where it is installed already, an
upgrade or a removal of the I2C component alone names the reason instead
and changes nothing.

### 6.6 The install record and the ownership markers

`RDCHINST.INI` (Draft) in the install directory is Setup's record: the
Setup version, install directory, boot drive and startup file, whether the
DOS input driver was selected for itself or only for trees, the I2C
component, the choice (`Kinds=`, `Declined=`, and `Routes=` for the DOS
profile and each tree), the user's options, the journal, every owned line with the line it
replaced, every copied file with its SHA-256 and prior state, every backup
with its SHA-256, and per tree its directory, modes, original values, owned
tokens and keys and the group state. RDCHUNIN compares every target with
the record before it restores; a target changed since is kept, reported
and no longer counted as Setup's (exit 4). A file the startup file or
SYSTEM.INI, as the plan leaves them, still loads is never deleted; it and
its record entry stay for a later run (exit 4).

`RDCHOWN.INI` is the marker the platform's Setup reads (record 0019 section
4; platform `src/host/9x/setup/pointer.h`). In the boot drive root it has
`[RDCHDRV]`, `[PLAT386]` with I2C, and `[PLATFORM-I2C]`
(`Origin=installed-by-winhid` with `Version=`, or `Origin=none`). In each
bound tree's directory it has `[RDCMOU]` and `[RDCWHL]`. Each file section
has `Owner=rdchid`, a `Path` relative to the marker's directory, `Version`
as four decimal fields and the lowercase `Sha256`; no name repeats. Only
winhid writes this file. Placing the tree sections in the tree's marker
amends record 0019 section 4 ("Record on DOS and 3.x"), whose single
boot-root file the pinned reader also searches per tree. The pinned reader
protects files only through its five section names, so `PLATDRV.SYS` and
`PLATCORE.BIN` get `[PLATDRV]` and `[PLATCORE]` sections of the same form,
which that reader ignores. No platform Setup is released, so nothing in the
field reads the marker yet; the platform's Setup must read those two
sections before it is released (a request, 6.12). RDCHUNIN removes the
sections of what it removes and the file when it is empty.

### 6.7 File identity, versions and upgrade

`RDCMOU.DRV`, `RDCMO12.DRV` and `RDCWHL.EXE` carry the record 0019 section
9.2 descriptions "RDC WinHID mouse driver a.b.c.d" and "RDC WinHID wheel
helper a.b.c.d" with the release version, set in `src/dos/build-win.cmd`.
A copy is this package's only when its NE module name (`MOUSE` for
`RDCMOU.DRV` and `RDCMO12.DRV`, which Windows requires of a mouse driver,
and `RDCWHL`) and the whole description match exactly; this corrects the
module names of record 0019 section 9.2. For these
three a live copy is replaced only when its version is older; an
equal or newer version with other bytes is kept and the tree's binding uses
it. Such a copy is not Setup's even where Setup's own copy stood before: its
file entry leaves the record, and removal leaves the file. The other files
have no version Setup trusts; each live file is one of: absent; owned (its SHA-256 is the recorded one); the kit's bytes; or
foreign. Owned files are replaced by the kit's only when the recorded
Setup version is not newer than the kit's; the kit's bytes are used and
not claimed; a foreign file refuses its component (record 0019 section 4).

An upgrade is RDCHINST again on the same targets. It keeps the first
originals, the install directory, the options unless `/O`, and the recorded
selections unless a switch changes them, and replaces the owned payload
together under the journal. Every recorded mode of every recorded tree must
still be installed there; when one is not (its `DOSX.EXE` or `WIN386.EXE`
is gone), the upgrade refuses with exit 1 before any change and names the
tree. An interactive upgrade does not offer to leave a recorded tree or
its recorded enhanced mode out: it says the tree is upgraded with the rest
and that RDCHUNIN removes it first if it is to stay out, so no binding of
the previous release is left beside the new shared payload. A `device=`
line in `[386Enh]` that names `RDCHID.386` with a path other than the
tree's `SYSTEM` directory, also beside a line of the usual form, refuses the tree, because Windows would load a
copy Setup neither installs nor checks. The plan shows the kit and
installed versions.

### 6.8 Removal

RDCHUNIN reads the record, recovers a pending journal, rediscovers the
Windows trees (6.3, 1.x and 2.x included), lists what it will undo, asks unless `/Y`, and then for each selected target removes owned
lines, tokens and sections, restores originals whose current value is
still Setup's, keeps and reports values changed since, removes owned files
unused by a remaining target (unless `/K`), and rewrites the record and
markers. The DOS input driver and its startup lines stay, with the record,
while any discovered tree, recorded or not and whatever its recorded
modes, binds `RDCMOU.DRV` or loads `RDCHID.386` in its `SYSTEM.INI` as the
plan leaves it, and while a restore was refused; the result names them and
exits 4. A startup line that loads the installed set
and is not as Setup wrote it (a later `/M:` entry, for example), or that is
in another startup file DOS uses now or in a file one of them goes on
with by `CHAIN=`, is named, and the DOS input driver
and the I2C component stay whole, with every line, until the user takes it
out (exit 4). An install or upgrade refuses while DOS uses another startup
file than the recorded one. Removing a tree's last mode removes its group through a delete
request (6.9): RDCHUNIN then keeps `RDCHWIN.EXE`, the request and the
record, and exits 4 naming the next step (start Windows once, then run
RDCHUNIN again to finish). The tree stays on the record while its
`[RDCHIDGroup]` has `Action` or its `run=` names `RDCHWIN.EXE`, and
`RDCHWIN.EXE` stays while any discovered tree's `run=` names it. An open
delete request whose `run=` token is gone gets the token again, because
Windows would otherwise never start RDCHWIN to finish it. A run that has
no file left to change still closes the record (or deletes it when
nothing is installed), so a `/K` retry after the group went finishes. The
`.WNU` backups stay and are listed.

### 6.9 The Windows side: SETUP.EXE and RDCHWIN.EXE

Both are Win16 programs built in `src/dos/build-win.cmd`. Their static
imports are on `src/dos/test/win16-imports.allow`, each read from the
export tables of the retail Windows 3.0 and 3.1 modules; `ExitWindowsExec`,
new in 3.1, is found with `GetProcAddress`. Their window titles and the
banners of RDCHINST and RDCHUNIN are "RDC WinHID Setup" and "RDC WinHID
Uninstall" with the version of `src/include/rdchver.h`.

- `win1-3\SETUP.EXE` checks the Windows version (3.0 or later) and mode, finds `..\dos\RDCHINST.EXE`, shows what will happen and asks,
  then runs `RDCHINST.EXE /W:<windir> /MODE:ENH /FROMWIN` (or `/MODE:REAL` in
  standard mode) through `ExitWindowsExec`. Windows 3.0 has no such call:
  there SETUP.EXE and the group's Uninstall item show the command to run
  from DOS and change nothing. If Windows refuses to exit it says so and
  nothing has changed.
- Started through `ExitWindowsExec` (`/FROMWIN`), RDCHINST and RDCHUNIN
  ask no component questions (the tree and mode are named) and ask once for
  the changes and the restart together, because DOS must
  boot again before Windows uses changed startup lines or resident files
  (record 0011 section 5.5 step 5). After a successful apply, also one
  that leaves work for later (exit 4), they commit the record (6.4) and
  restart the computer. When the disk does not confirm, they do not
  restart: they say so and exit 2.
  A "no" changes nothing and returns to Windows. A failed apply recovers
  (6.4), says so, waits for a key and returns to Windows unchanged.
- RDCHINST writes the request `[RDCHIDGroup]` with `Action=create`,
  `Group=` and `Items=` (`name|command` pairs separated by `;`) and adds the
  full path of `RDCHWIN.EXE` to `[windows] run=`, which takes program names
  without arguments. On the next Windows start RDCHWIN, started without
  arguments, reads the request and makes the group through Program Manager
  DDE. Windows 3.0's Program Manager takes CreateGroup, AddItem and
  DeleteGroup but answers no request and has no DeleteItem: there RDCHWIN
  reads the groups from `PROGMAN.INI` and the group files, does not add an
  item of ours again that is already listed, and on removal deletes the
  whole group when Setup made it and every item in it is Setup's; otherwise
  it says which items the user has to delete. On 3.1 and later it first asks Program Manager for its groups;
  without an answer it changes nothing and tries again at the next start.
  If the group does not exist RDCHWIN notes `Made=1` in `[RDCHIDGroup]`
  before it creates the group; otherwise it adds to it. Before its first
  item command it notes `Added=1`, so that removal knows items may be in a
  group that existed before. Each note is written out before the command it
  covers. Items are Setup's by the note `Owned=` (the numbers of the
  request's items RDCHWIN added), never by name alone. In a group that
  existed, RDCHWIN first lists its contents: an item of the same name that
  is not noted as owned is the user's and stays, and Setup's item is not
  added beside it. For each other item RDCHWIN notes its number in
  `Owned=`, then sends `DeleteItem` when an owned copy is listed, and
  `AddItem`, so no item doubles and other items stay. Only
  after Program Manager acknowledged every command does RDCHWIN note
  `Done=1`, take its token out of `run=` and read `run=` back, and then
  remove `Action`; otherwise it says so and keeps both for the next start.
  A pending create with `Made`, `Added`, `Owned` or `Done` is not withdrawn by
  RDCHUNIN: it becomes a delete request.
  That Program Manager runs `RDCHWIN` while it is still starting, so
  `RDCHWIN` asks for up to 20 seconds. It also refuses a quoted argument
  that no comma follows, so on 3.0 the last argument goes without quotes.
  What `RDCHWIN` has to tell when Windows starts waits as an icon and
  leaves the keyboard with the program the user started; opening the icon
  shows it.
- The item "Uninstall RDC WinHID" runs `RDCHWIN.EXE /U`, which asks and runs
  `RDCHUNIN.EXE /W:<windir> /LAST /Y` through `ExitWindowsExec`. RDCHUNIN
  writes the delete request when it removed the tree, or a create request
  again when it refused or failed, so the group stays usable for a retry.
- For 6.8 RDCHUNIN writes the request with `Action=delete`; RDCHWIN deletes
  the items noted in `Owned=` that the group lists, deletes the group only when `Made=1` and the group is then
  empty (DDE request of the group's contents), then takes its token out of
  `run=` and reads it back, and only then removes the section.

### 6.10 Log

`RDCHINST.LOG` (record 0011 section 3) is appended in the boot drive root
for apply, removal and recovery runs, with the version, system facts, the
component list, each action and result and the exit code; no paths outside
the targets, no keyboard data, no settings values. A recovery is logged when
it starts and with its result, also when it stops early. `/LIST` writes
none.

### 6.11 Tests

Host (gcc under WSL, the engine over a simulated file system): the
startup-file rules of 6.5 for single files, MS-DOS 6 menus with and
without `[COMMON]` memory managers, `INCLUDE=`, FreeDOS prefixed and
unprefixed files, `DEVICEHIGH`, platform and `RDCUDOS.SYS` lines, long lines
and missing files; INI edits for each `mouse.drv` and `[386Enh] mouse=` case,
`load=` and `run=` lists with and without our token, `[WinWheel]` fill and
purge; record and marker round trips, the marker read back by the pinned
reader's rules; the component list, preselection and refusals of 6.3;
apply and recovery with a failure injected at every write, rename and
delete, and a stop at every journal state; repeated install, upgrade over
owned, kit-bytes and foreign files and older, equal and newer NE versions,
a foreign `.WNU`, removal after a later user edit, removal with a missing
file, byte-exact originals after install and removal; switch parsing and
exit codes; the group request and token edits of RDCHWIN. Each group has
altered copies that must fail. The Win16 images have NE and import checks
against the export tables of the retail Windows 3.0 and 3.1 modules (6.9).
For Windows 1.x and 2.x a small linked pair with every kind of segment and
resource is linked, upgraded and given back, and each table of it is
followed after every step and at the first boot after every stop.

Guests, one batch after review: MS-DOS 6.22 and FreeDOS (install, reboot,
PS/2 pointer, reinstall, removal, files and lines compared with the
originals; one MS-DOS install with I2C and the I2C mouse model, its
pointer after the reboot and its removal), Windows 3.1 (DOS-side install
with `/MODE:ENH`, enhanced and standard start with the PS/2 model, the
group, removal from the group; the DOS box and the return to DOS are in the
`rdchid-readings` and `dos-readings` of the drivers themselves), Windows for
Workgroups 3.11 (enhanced install and removal), Windows 3.0 (real, standard
and enhanced start, the group), Windows 1.04 installed without a mouse (the
pointer after the link, the originals after removal) and Windows 2.03 (the
steps of 6.14 in its own Setup, `/VERIFY` both ways). These are emulator
readings recorded under `docs/testing/`.

### 6.12 Decisions taken and questions for the maintainers

Taken as the recommended technical options: the thin Win16 front end under
Q80(a); `FDCONFIG.SYS` on FreeDOS; no `RDCHID.INI` until a reader exists; the
eligible binding set of 6.3; `PLAT.386` loaded by `PLATDRV.SYS` from its own
directory, not by a `[386Enh]` line; `RDCHID.386` loaded by its `[386Enh]`
line and kept out of the install directory, where `RDCHDRV.SYS` would offer
it a second time at the 1605h start; the conservative startup-file rules of
6.5; owned group items in a group Setup made or found; refusal of any
platform file Setup did not install; the restart after a `/FROMWIN` run; files compared by SHA-256 where
no trusted version exists. Request to the platform: read `[PLATDRV]` and
`[PLATCORE]` in `RDCHOWN.INI` as owned files.

Decided by the maintainers: Windows 1.x, 2.x and 3.0 are bound in release 1,
1.x by linking and 2.x through its public Setup (6.14); the Program Manager
group ships with "Read Me" and "Uninstall RDC WinHID" and gains "RDC WinHID
Settings" when `RDCHCFGW.EXE` ships; the `[386Enh]` line for `RDCHID.386` is
written.

Question (wording, for the maintainers):

- C. The wording of every message, the group and item names, and the names
  `RDCHINST.INI`, `RDCHWIN.EXE`, `.WNH`, `.RDN` and `.RDO`.

### 6.13 The install record keys

`RDCHINST.INI` is ASCII INI with CRLF lines.

| Section | Keys |
|---|---|
| `[Setup]` | `Version`, `Dir`, `Startup`, `Options`, `DOS`, `DOSSelf` (the DOS input driver was chosen for itself, not only for a tree), `I2C`, `Kinds`, `Declined` and `Routes` (6.15, `KIND:ROLE` pairs of the DOS profile), `Slot` (6.4), `ConfigBackup`, `ConfigBackupSha`; while a run is open `Pending` (`apply`, `commit` or `remove`), `Fresh` (no record before the run) and `JournalCount` |
| `[Lines]` | `L1`... : `block|line`, one per owned startup line; the block is the MS-DOS menu block, empty without one |
| `[Files]` | `F1`... : `sha256|path` of each owned file |
| `[TreeN]` | `Dir`, `Modes` (1 standard, 2 enhanced), `SysBackup`, `SysBackupSha`, `WinBackup`, `WinBackupSha`, `MouseSet`, `OldMouseAbsent`, `OldMouse`, `DescSet`, `OldDescAbsent`, `OldDesc`, `VmdSet`, `VmdOldEmpty`, `OldVmd` (another product's `[386Enh] mouse=`), `Routes` (6.15), `GivenBack` (6.15), `DevSet`, `InstSet`, `LoadSet`, `Wheel` (bit mask of the `[WinWheel]` keys added), `Group` (0 none, 1 create asked, 3 delete asked), `RunSet`; for Windows 1.x and 2.x `Early` (1 or 2), with `SysBackup` and `WinBackup` the saved `.BIN` and `.OVL` (1.x) or empty beside the SHA-256 of the pair before Setup (2.x), `OldDesc` the description of the mouse module that was there, `BinSha` and `OvlSha` the pair as Setup linked it (1.x), and `OemMouse` (1 ours still to be chosen, 2 chosen, 3 another still to be chosen before removal; 2.x) |
| `[Journal]` | `J1`... : `R|sha256|path` (the object existed with these bytes; `RDCHJnn.OLD` holds them) or `C|sha256|path` (created with these bytes; no SHA-256 when they are known only after the build) |

While `Pending` is `apply` or `remove` the other sections are the state
before the run; with `commit` they are the state after it.

### 6.14 Windows 1.x and 2.x

Setup of Windows 1.x and 2.x links the core modules, the mouse driver among
them, into `WIN100.BIN` and `WIN100.OVL` or `WIN200.BIN` and `WIN200.OVL`; the
layout is described at the top of `src/dos/setup/early.c`. Setup reads the
MOUSE module there: a module of at most 256 bytes of code and data is the
stub that means no mouse was chosen (the retail one has 56 in 1.04 and 45 in
2.03; the smallest retail driver has 645), and ours has the description of
6.7. A pair in which any module, segment, relocation record or resource does
not lie within the files refuses the tree.

**Windows 1.x.** RDCHINST links `RDCMO12.DRV` in place of the stub, as USBWIN
1.3 does. Any other mouse stays and the tree row names it. The two files as
they were are copied to `WIN100.WNB` and `WIN100.WNO`; a file of another owner
under one of these names refuses the tree. The new `.OVL` is always the live
one with the module's part after it, so the `.BIN` that stands reads with it
too. The journal therefore puts the `.OVL` in place first and the `.BIN`
after it and after the startup file, and a removal puts the old `.BIN` back
first and then the old `.OVL`, both before the startup line goes. At every
stop between two steps Windows has a whole pair, with our driver or with the
stub. The new `.BIN` is read with the `.OVL` before it takes its name.

A newer release links its driver over the live pair and keeps the first
originals. When the user ran Windows Setup again without a mouse, the pair
it made is linked and becomes the original. Removal compares the pair with
the SHA-256 Setup recorded: unchanged, the originals go back byte for byte
and their copies are deleted; changed by another program, only the MOUSE
module of the originals is linked back; changed by Windows Setup to another
mouse, that mouse stays. With a damaged original nothing is taken out, the
resident stays and the run exits 4.

**Windows 2.x**, real mode. Its Setup offers "Other (requires disk provided
by a hardware manufacturer)" for the pointing device, asks for a drive or
directory, and lists the drivers there by module name and description. It
needs no information file on that disk. RDCHINST does the DOS part, puts
`RDCMO12.DRV` in the install directory, prints the steps, records the tree
with `OemMouse=1` and exits 4. After the user's run of Windows Setup,
`/W:dir /MODE:REAL /VERIFY` reads the MOUSE module: ours finishes the operation
with exit 0, anything else leaves it waiting. Removal prints the steps back,
names the module that was there and waits in the same way; the resident and
the files stay until `/VERIFY` finds a module that is not ours, and it says
whether the pair is the one from before Setup byte for byte. An upgrade
asks for a new choice only when the linked driver is not the kit's release
or newer. Windows 2.x Setup itself replaces `WIN.INI` and keeps the old one
as `WIN.OLD`; the steps say so.

### 6.15 The choice by device kind

Record 0011 section 3.5 defines the rows, the resolver and the rules. This is
how the DOS line carries them; `src/dos/setup/schoice.c` is the glue between
the facts, the record and `src/core/kinds`.

- **Targets.** The DOS profile is a target of every installation, because no
  tree is bound without the DOS input driver. RDCHINST takes every recorded
  tree into each run (6.7), so no recorded target is ever unselected: the
  rows, and the parts a cleared kind takes out, are for all of them. The
  rule of 3.5.9 for unselected targets therefore has no case here.
- **Routes.** PS/2 is usable; its device cannot be identified before the
  installation, so it counts for touch pads and mice. The three I2C routes
  need the platform files in the kit. They are refused for Windows 3.x on DOS
  7 or later. The I2C keyboard is absent in the shared table: `RDCHI2C.MOD`
  and `RDCHID.386` serve pointers and touch only until roadmap tasks K2 and K3
  bring it, and the row is greyed. A controller makes
  them "cannot be detected". The settings program and the status program are
  not built for the DOS line yet and are absent. Touch screens wait for
  calibration: the glue refuses the I2C digitizer and serial touch routes, so
  their row is greyed and `/ADD:TOUCH` is skipped.
- **I2C beside PS/2.** Where a PS/2 pointing device answers, the pointer
  kinds are planned on PS/2 and not on a bus DOS cannot look into. `/ADD:`
  with `TOUCHPAD` or `MOUSE` by name plans the kind on both: the glue gives the
  resolver that kind as possibly present on the I2C bus. The route is then on
  the record, so later runs keep it without the switch. `/ADD:ALL`, a row
  turned over in the menu and a kind's row ticked in the dialog of `SETUP.EXE`
  do not ask for the bus. Where the rows are printed only (`/Y`, `/LIST`,
  `/FROMWIN`), a note under them names the switch while the I2C driver is not
  selected.
- **The I2C row.** While a controller is found and the kit has the I2C part, the menu and the dialog of `SETUP.EXE`
  have a row of their own, "I2C touch pad or mouse", ticked while the run serves the bus. Ticking it asks
  for a touch pad and a mouse on the bus (DOS serves no touch screen), also beside a PS/2 pointing device;
  clearing it leaves the I2C part out, a recorded one included. Where the bus was the only pointer
  route, nothing is then left to install, and Setup refuses as for any such choice and names `RDCHUNIN`. In the menu the row stands for the note; the dialog
  hands its change to `RDCHINST` as `/I2C` or `/NOI2C`, which are read only behind `/FROMWIN` and stay retired
  switches otherwise.
- **Menu.** RDCHINST asks about the trees, then shows the numbered rows; a
  digit turns a row over, Enter goes on, Esc ends the run. `/Y`, `/LIST` and
  `/FROMWIN` print the rows and ask nothing about them. `SETUP.EXE` shows the
  same rows in a dialog and passes what the user changed as `/ADD:` and
  `/DROP:`, and its I2C row as `/I2C` or `/NOI2C`. When the record is missing its last run's end, or INT 11h reports
  no pointing device, SETUP.EXE leaves the rows to the menu at DOS (`/MENU`,
  internal).
- **What a choice changes.** `PS2_POINTER` planned nowhere puts `/NOPS2` on
  the `RDCHDRV.SYS` line, and the exclusion of 3.5.4 `/NOTP`. Both follow the
  user's own `/O` options and are written again by each run, not recorded as
  options. An `/O` option that contradicts a planned or held route is refused
  before changes. The I2C files and line come and go with the I2C routes. A
  tree without a planned or held pointer route is given back by the removal
  of 6.8. When it cannot be given back in this run (Windows 2.x, a binding the
  user changed), or when a Windows that is not on the record binds our driver,
  the resident keeps the PS/2 port, and without a PS/2 device the I2C driver,
  and the run gives 4. A tree of 3.x given back this way stays on the record
  with no mode (`GivenBack=1`), so that its first originals serve again when a
  pointer kind is selected later; it goes when another Windows needs its place.
- **Order.** All of it is one journal (6.4). The trees given back are written
  before the startup file and the trees set up after it, so at every start a
  tree that binds `RDCMOU.DRV` has a resident that serves the PS/2 port; the
  I2C files go after the line that loads them.
- **Held routes.** An installed I2C route stays when a kit has no platform
  files. When that kit would change the resident too, the run is refused:
  the startup set is one release (6.4).
- **All rows cleared** is refused; RDCHUNIN removes.
- **A record made before the choice** gets its kinds from what it has
  installed. Its one I2C component gives touch pads and mice, which are what
  its driver serves; this amends 3.5.9 for the DOS line.
- **Not reached yet:** `RDCHID.386` without the mouse binding for an I2C
  keyboard in enhanced mode (3.5.2) waits until that key route is qualified.

The host suite (6.11) adds: the default, a choice changed both ways with the
files compared, I2C beside PS/2 for a kind that is named and not otherwise, the
menu's keys, the record values and an older record, each
refusal, a kit without the I2C files, two trees, the consent for another
product's driver in both modes, and a failure and a stop at every step of
four kind changes and of a replacement of another product's driver, with a
check that a bound tree always has its pointer.
