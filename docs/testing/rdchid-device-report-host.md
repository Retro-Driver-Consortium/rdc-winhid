# RDCHID device report host results

## Record 0016, slice R3

The first run on the unchanged producer at 29353767 failed five
assertions. The I2C identity request failed through DIOC, PM and V86.
The driver-scope request failed both the short-answer retry check and
the check for the driver and platform blocks. A second run before the
producer changes also failed to find the HID and report descriptors
after an I2C start.

## Baseline at 40320838

The added host suite ran 3879 assertions with the original producer.
Ten failed. The V86 span
ending one byte above A0000h was accepted and shutdown called the heap
stub with interrupts masked. The busy report read from a second I2C
device replaced the first device's refusal, and a full start without a
snapshot allocation left a matching refusal behind. Detach left
controllers in the platform count. The I2C row printed the GPIO hint
with a zero compatible-ID count, and the multi-ID PTP descriptor
advertised and captured ID 1 when the engine selected ID 9. The driver
block's build ID was zero, and the image had no LE Windows version
resource. The SMBus fixture failed the identified-but-refused RMI
parent case. Valid and incomplete F03 answers already passed.

The production stack check on that producer also found locals over
256 bytes in try_device, scan_owner, client_refusal, publish_device and
hid_diag_i2c_bus_snapshot. The exact A0000h boundary, V86 segment
crossing, PM rejection and descriptor copy-boundary cases already
passed.

## Host and build results

An earlier Windows host run passed 3974 RDCHID lifecycle assertions,
1052 move-check lifecycle assertions and 181 installer assertions. The
9x VxD and both DOS builds completed. The WSL coexistence suite passed
42 assertions and both enhanced-mode gate cases. The WSL diagnostics
run passed 696 assertions, the early collector suite, the report core
suite with and without memory checking, and the DOS, enhanced-mode,
9x and 16-bit compile checks. Name, settings and log-key checks passed.
The optional comparison against a separate snapshot header was skipped
because no header was supplied.

The production Open Watcom objects passed the 256-byte local staging
check. The scan, try_device, client_refusal, publish_device,
hid_diag_i2c_bus_snapshot and hid_diag_i2c_path_started frames used
72, 96, 24, 12, 100 and 12 bytes of locals, respectively. The check
also covers the setup, formatting, serialization and descriptor
decoder functions. The two linked 1.0 VxDs and their host snapshot
fixtures reported 40320838 and 29353767, respectively. Each version
resource matched its generated header and was rejected against the
other build's header. The alternate build used the parent commit ID
with the same producer sources.

The selector stub tests the PM API's handling of rejected mappings
and of a mapping that crosses the user address ceiling. It accepts
one selector with a zero offset. The V86 tests use a simulated VM
mapping for an end at A0000h, an end one byte above it and a span
crossing the 64 KB segment boundary. DIOC and PM/V86 also exercise
the driver-scope retry size and the unsigned index check.

The heap stub observed interrupts enabled during snapshot frees at
system VM shutdown. The first detach fixture runs after the hold
unlock. A second fixture detaches at the call into the serializer,
with the descriptor block already selected. The resulting descriptor
matches the bytes read at start. Subsequent answers omit the detached
descriptor. These are controlled copy-boundary and lifetime tests
with a simulated device.

The I2C fixture also exercised a refused start, a different device's
busy read and successful retry, and a matching full start with snapshot
allocation disabled. The admitted ID 9 report reached the PTP engine
and capture. ID 1 was absent from the delivered count and capture.
Level 1 withheld raw reports. The keyboard-bearing fixture omitted transfer counters
and raw reports. The calibration flag was exercised directly at the
capture helper. The 9x image has no active calibration session entry.
Connect the guard to session state and exercise it through the input
path when that entry is added.

The GPIO fixture fell back to polling and the started row showed
polling. A detached controller left the current controller count.
The inventory identifies the ACPI view as partial. The pinned
platform supplies I2C candidate HIDs and name segments. The missing
identity fields and general ACPI input-node entries are pending the
platform ACPI identity request, record 0009 slice L.

The P14s-shaped snapshot fixture checked the locally supplied LEN2068
identity and the SMBus payloads. The i801 model exercised the SMBus
start path with F03 present, with F03 absent and with the RMI parent
refused for lack of a sensor. The PDT entry gives a not-taken row with
unknown identity and reason 48. The model recorded zero F03 queries,
output-buffer reads and command writes. The VxD owns the auxiliary
pointing route and issues no keyboard Read ID request.

The lifetime, framing and inventory assertions first failed on b7d7837a. Dynamic exit was admitted
while the Get handler still copied to the caller and freed its work
block. A malformed I2C report was dropped with diagnostics allocated
but reached the touch host without them. A pen report on a screen and
pen panel left the screen binding and the screen samples in place. An
exhausted descriptor retry left block 23 unchanged. A resolved start
did not clear a capture made under an unresolved owner. The inventory
lost a failed first resource address and the announcement refused for
lack of an owner slot. A PS/2 reprobe between the evidence copy and
the capture read combined the two publications.

After the changes, exit is refused at descriptor release, at the
caller copy and at the work release. With each diagnostic allocation
failing, the same long I2C report reaches the touch host as with
diagnostics, and block 18 counts it as long. The binding follows a
screen, pen, screen sequence, and each answer holds only the current
collection's samples. The DIOC check compares the caller's buffer at
lock entry and lock exit, so a copy made after the lock is released
is not counted as a locked write.

The production stack check also covers the refusal slot search,
refusal recording, I2C and PS/2 start clearing, publication and the
refusal entry, with their callees in the shared refusal store. Each
has at most 256 bytes of locals. Their record workspaces are static
and used only while the evidence lock is held.

## Publication, shutdown and startup traces

On 32f3bd0d, the new host assertions failed at both publication
boundaries, at critical-only exit with IF clear, and after the last
descriptor retry. The startup transfer traces differed when snapshot
allocation failed. The resolved inventory retained the unresolved row.
The Synaptics and ALPS fixtures found no pass-through row. The added
production stack check rejected the 388-byte settings refusal frame.

The lifecycle suite passed 3986 checks. Detach before publication
and at the slot publication unlock left no served evidence or retained
descriptor. The critical-only call issued no heap free with IF clear.
The terminal busy refusal retained the invalid descriptor bytes and
their register through four retries. Startup issued the same transfers
with and without a snapshot allocation. The unused feature was absent
from the answer. The recovered address had one taken row and the
unresolved refusal was cleared.

The PS/2 host models exercised identity and enable results through
the Synaptics and ALPS probes, including failed ALPS deselection.
The production settings refusal frame used 84 bytes of locals.
The DOS and enhanced-mode images matched the 32f3bd0d builds byte
for byte. The 9x VxD, both DOS builds and the WSL coexistence, touch and
diagnostics suites passed. Name, settings and log-key checks passed.
There was no guest or hardware run.

## Rebased snapshot fixtures

With the added fixtures on f1af7c28, the lifecycle suite failed four
assertions. The DIOC byte count was stored after the snapshot hold
ended. Reset and allocation failures marked the unread report
descriptor as a failed read. Block 22 used the short layout. The
SMBus model also failed two assertions on F03 access and the row's
reason. The PS/2 outcome and the remaining lifecycle fixtures passed
on that baseline. The shared build ID tests failed the override and
archive ID cases. The previous stack check accepted a listing with
an additional function reserving 257 bytes.

With the fixes, the lifecycle suite passed 4026 checks. The fixtures
checked the exact eight block 18 values for good, short, long, unknown
ID and failed transfers. They checked invalidation on touch fallback,
a level drop and a generation change during serialization. The raw
HID descriptor remains in block 23 on descriptor refusal. When setup
ends before the report descriptor read, block 12 contains only its
header with the declared length and zero flags and status. Block 22
contains 92 bytes with zero revision and CRC and unknown store state.
The DIOC test sees the caller byte count when the in-progress count
returns to zero. The late refusal and late publication tests release
both heap holds after dynamic exit. The row reconciliation test
exercises both row orders, and the binding fixture leaves fields
beyond the input count unset.

The production stack gate checked all function labels in the
vxddiag, hidi2c, hiddump, rdchdiag, snapblk and rptout listings.
It rejected the 257-byte fixture and accepted the production objects
at the 256-byte limit. The two existing diagnostic workspaces that
exceeded the limit moved to static storage, one for the queued log
formatter and one for initialization's saved-refusal reader.

Five build ID cases passed, covering the override, git with an
invalid override, an archive ID with an invalid override, a
missing git executable and an invalid archive ID. The DDB checker
accepted the linked 9x VxD with the build header from its build and
rejected the same image with a different build ID header.

The VxD host suite and the 9x VxD, 9x helpers, enhanced-mode VxD,
DOS move-check, DOS HID and DOS Windows builds completed. The Win32
build and host suite passed, including 8439 core checks and 48 output
cap checks. The WSL coexistence, touch and diagnostic suites passed,
including 440 touch host checks, 696 diagnostic checks and the
DOS, enhanced-mode, 9x and 16-bit diagnostic compile checks. Name,
settings and log-key checks passed. No guest or hardware run was made.

## Same-path image comparison

Read-only source archives were extracted in turn to one scratch
directory. Each tree used the same Open Watcom and NASM kits and
the platform pin 8718e664. The images were rebuilt with
src/vxd/build-386.cmd and src/dos/build.cmd and compared by bytes
and SHA-256. The four images from 29353767 with the R3 shared
driver sources overlaid matched the unmodified 29353767 images.
All four images from the fixed R3 tree matched 39ab9fac, its
R2 parent. The enhanced-mode platform-input probe and touch
calibration code already differ between 29353767 and 39ab9fac.

| Image | SHA-256 at 29353767 and with the shared driver overlay | SHA-256 at 39ab9fac and fixed R3 |
|---|---|---|
| RDCHID.386 | b81af6a7ecf95b75a685e57c4d33ab0977c0a3ff9c64b478aa6d274b7e94f037 | 8b468b16ab61a27189c3423c65c56269f0edd28c42b507383fe3c205719c0277 |
| PLATCORE.BIN | d2b887927bec8ea9d0d36b31e72708fcf8cf827413121f22269340436fd53edd | d2b887927bec8ea9d0d36b31e72708fcf8cf827413121f22269340436fd53edd |
| PLAT.386 | 0a36ed1277ac8618dfe6fb8de20d980c43d5f8f6c902bc315f7f4932363f7af8 | 0a36ed1277ac8618dfe6fb8de20d980c43d5f8f6c902bc315f7f4932363f7af8 |
| PLAT.VXD | b00644812b7a239036b6eeae9431cbf2fcdeadd1847bbb2ba88f6c7c9ed655c0 | c219778c3a91ebd9c3fd9d171d910e6024dd58035d767799f07bebd03da60259 |

## Fault-injection results

The full set ran against the rebased sources in a separate scratch
copy. For M34, the removed F03 transaction was restored with the
variant-range condition disabled. The passive SMBus fixture rejected
the transaction. For M35, the release became unconditional by forcing
its branch true and keeping the alternate branch syntactically valid.

- Killed (31): M2, M3, M4, M5, M7, M8, M10, M11, M14, M15, M16, M18,
  M19, M20, M21, M22, M23, M24, M27, M28, M30, M31, M32, M33, M34, M35,
  M36, M37, M38, M39, M40.
- Survived (9): M1, M6, M9, M12, M13, M17, M25, M26, M29.

The required counter, clearing, route outcome, descriptor refusal,
closed admission, row index and binding mutations all failed their
fixtures.
