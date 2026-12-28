# Device report R4 USB hub host fixtures

Record 0016, sections 4.8 and 11.1.

The Win32 report harness supplies fake controller and hub handles,
overlapped requests, PnP properties and HID class metadata. It checks
the request ledger and the report together. The initial run against
stubs exited 1 on five assertions for the system gate, the reserved
allowance, vanished hubs, a changed port and the read limit.

The full report fixture reads a Windows-owned CF-F3 on interface 2,
shows its packet-length finding and links the RDC-owned P14s to its
Device entry. The ledger checks that the linked interface receives no
report-descriptor request. The partial report fixture loses its hub
before open, marks part 4 incomplete and continues with later parts.
The harness compares both reports byte for byte and checks the
enumeration shuffle and live-index renumbering separately.

The focused cases exercise legacy and EX connection requests, both
unsupported-EX replies, access denial, private names, configuration
and report request lengths, the typed compatible-ID gate on joined
and unjoined storage, a changed address and driver-key join, a pending
request that survives cancellation, and the call and byte allowances.
The HID cases exercise complete and mixed roots, an empty root set,
a string child past the configuration header, short-read lengths and
a changed live HID usage. A generic hub failure and a confirmed stall
produce distinct results. The topology fixture follows two downstream
hubs and verifies the numeric parent paths and the handle ledger.
Other cases exercise a configuration value distinct from its index,
alternate selection, high-bandwidth packet length and the disappearance
of a controller interface or downstream hub.

The reference host fixtures exited 0. Eighteen substituted behaviours
exited 1 on fixture assertions. The three altered HID and USB stride
or offset assertions each failed compilation.

These were host readings. The system and hardware readings proposed
in record 0016 remain open.

The extended host fixtures exercise every connection status in the
state table, malformed name and descriptor replies, and both routes to
the host-controller PCI model. The split-interface fixture pairs a
served association with an independent report request. Reversing two
tied live slots preserves the hub view and withholds the ordinal.
When either of two equal-key devices exceeds the work allowance,
the ordering buffer discards the tied output and its usage counts.

The topology cases record the exact and over-limit controller, hub,
connection-query, connected-device and path-depth results. The PnP
case also observes a parent cycle and the distinct-node index bound.
The capability cases exercise empty arrays, completed arrays at
capacity, failed calls, rejected indexes and limits across report types.

The strict disclosure cases reject an empty Main item and zero Report Size
even when the same interface has positive class fallback. They retain the
configuration and omit the raw report. The host checks also reject a
successful attribute read with a changed Size and withhold capability
groups that use indexes from a rejected link collection array.

Publication cases exercise an unknown composite binding, a changed
interface service and a changed pipe with an independent sibling, an
unused optional property, a first driver-key denial, two PCI branches at
the same numeric path, and replacement during the configuration repeat.
The fake checks every input payload byte and rejects unexpected descriptor
types. Separate cases cover denied hub opens, unsupported whole-report
readers and a timeout first raised while reading part 4.

The allocation cases fail request, hub-table, stage and ordered-row
allocations. A tied HID group is exercised in both discovery orders with
a capability read limit, a failed allocation and a wrapped bounded sink.
The exact baseline import lists contain 174 entries for RDCHCF32 and 168 for RDCHCFN.
Both x86 compiler configurations check the packed hub and name offsets.

## Integration with the calibration build

The Win32 build exited 0 for the archived 24cfa0e4 tree and for the
integrated tree. The exact static import checks found the same 174
imports in RDCHCF32 and 168 in RDCHCFN as in their respective base
images. Every RDCHCFN import was present in the recorded NT 3.1 exports.
The NT 3.1 image RDCHCFN has no application manifest by design, as in the
base build, with check-manifest run only on RDCHCF32.EXE and
check-imports --nt31 rejecting a manifest in RDCHCFN.

The Win32 host suite exited 0 with 31,530 core assertions and 48
output-cap assertions passed, including the full and partial report
goldens and the serial pipe reply checks. The log-key inventory refresh
and the subsequent check both exited 0.

The full report observes acquisition and publication reads of the distinct
Windows CF-F3 driver key and HidUsb binding. With a busy USB and HID
enumeration, the early share stops within the USB enumerator and part 4
resumes it and proves the CF-F3 join. With one call left in the reserve,
part 4 prints one read-limit line and the report continues. Capped and
failed writes in Devices and Device detail start no further R4 reads.

An explicit Windows interface service prevents an RDC Device link even
when ancestry reported an RDC service. Replacing an interface devnode
with the same model, interface and service withdraws its staged row and
leaves the independent Windows sibling. A new conflicting HID mapping
withdraws the single-interface fallback. Readable storage skips both
descriptor types when a matching child's property is malformed and an
unrelated child is present. Failure to retain a HID interface path
withholds potentially tied rows in both discovery orders.

The interface replacement, explicit Windows service and HID path
allocation cases exited 1 before their fixes and 0 with the fixes.
Separate substitutions that skipped the live mapping conflict, disabled
the paused index resume, omitted the CF-F3 key or lost the readable
storage evidence each exited 1 on fixture assertions.

Both Win32 builds and exact comparisons with the 24cfa0e4 import sets
exited 0. The counts remain 174 for RDCHCF32 and 168 for RDCHCFN.
The Win32 host suite exited 0 with 32,474 core assertions and 48
output-cap assertions. The MSVC 6.0 translation-unit checks, wording,
names, log-key inventory and check, settings and subsystem checks
exited 0. The fixture's legacy-header definitions supply ULONG_PTR and
INVALID_FILE_ATTRIBUTES. The system and hardware readings remain open.

## Scoped publication and ownership

The busy whole report stops the early share inside the USB enumerator,
resumes that enumerator in part 4, and finishes the HID enumerator.
Each present set is enumerated once. The device key and service reads
include acquisition and publication, and the report still includes the
Windows-owned device. Exhausting the reserve leaves the later parts
readable. A failed live presence query withdraws both rows that depend
on the physical node. The cached key alone supplies no live evidence.

A started legacy node with the touch minidriver and its loader in the
node's class key joins the served interface. A verified I2C collection
links to a Device entry when the model, revision and known usage leave
one candidate in each direction. Indistinguishable entries and collections
retain the approved ambiguity note.

The combined report uses a controller interface and two aliases for
one root, two nested external hubs, two RDC devices and the Windows
peer. It includes the refused controller and failed nested port, then
finishes the report. Both discovery orders produce identical bytes.
Two other roots interleave interface numbers and exercise an equal-key
failure group with and without a cut. The mixed item boundary shares
one limit between a connected row and failed ports.

The unsupported-system ledger covers 95, NT 3.x, NT 4.0 and Windows 8.
Allocation failures in row storage and property-buffer growth leave
the independent inventory rows readable. The aggregate HID cases
retain feature groups at the exact allowance after rejecting output
groups that exceeded it.

The initial fixtures for repeated enumeration, the legacy stack,
the unique non-USB link and the failed inventory row allocation exited
1. The final host suite exited 0 with 33,063 core assertions and
56 output-cap assertions, including both report goldens. Both images
and their exact baseline import comparisons exited 0. The counts
remain 174 for RDCHCF32 and 168 for RDCHCFN.

## Legacy USB parent ownership

Host fixtures use the USB and HID instance IDs, class key references and
collection usages observed on Windows 98 SE and Windows Me for USB
1209:0005. The parent uses HID\0000 on 98 SE and HIDClass\0000 on Me.
The three HID children have separate class keys. A verified RDCTOUCH.SYS
parent links the children to Device 0 even when the HID class exposes
mouse or keyboard usage. The linked rows omit the Windows HID capability
details. A parent with hidusb.sys leaves those details visible, and a tied
Device entry gets the ambiguity note without a link.

A separate split USB fixture gives the RDC interface its binding through
the physical parent and the Windows sibling its own hidusb.sys class key.
The hub view links the RDC interface, skips its report descriptor request,
and reads the Windows sibling's descriptor. An altered copy that withheld
the parent-based joins failed the HID and USB ownership assertions.

A readable hidusb.sys binding on a collection's own class key, or any
readable other minidriver on a USB interface node between the collection
and the RDCTOUCH parent, keeps that collection with Windows. Same-device fixtures for 98 SE and Me give the
second of three collections, and then an interface node above it, that
binding. That collection keeps its Windows HID capability details and gets
no link; the other two still link to Device 0. A USB interface inherits the
parent binding only when its class key opens under `*ntkern` and has no
NTMPDriver value. A failed status, driver key or class key read, or
malformed data, leaves the interface's binding unknown. With a sibling
whose class key cannot be opened, the hub view reads that sibling's report
descriptor and links neither interface to the single Device entry. The
HID collection view applies the same rule: a third same-device case for
98 SE and Me puts an interface node whose class key cannot be opened
between the second collection and the RDCTOUCH parent, and that collection
keeps its Windows HID capability details and gets no link. A fourth case
for 98 SE and Me gives that interface node a class key under `*ntkern`
with no NTMPDriver value; the collection then inherits the RDCTOUCH parent
binding and links to Device 0 like the others. In the three
interface cases the Device entry's interface number is unknown, so an
inherited binding would reach it. Altered copies failed these assertions:
the earlier client, the collection check removed, the interface check
removed, a failed read accepted as the parent binding, the unread
interface key passed through to the parent binding, and inheritance
blocked through every interface node (the fourth case only). The collection fixture
counts every block allocated and freed through the inventory hooks, with
the HID class unit built against those hooks too, and requires none left
after each case. A copy that dropped the ancestry cache free but still
cleared the pointer failed that check in all twelve cases of that fixture; the earlier
fixture passed the same copy.
The Win32 host suite then passed 47,062 core and 56 output-cap
assertions, and the exact import counts stayed 174 and 168. With the
fourth interface case it passed 47,170 core and 56 output-cap assertions.

The saved Windows Me mouse trace has a zero-byte report descriptor reply
with ERROR_CRC. Replaying the descriptor check accepts that reply for the
three Windows 9x identifiers and rejects it for XP. The saved Windows Me
touch report fails the Windows HID exclusion check. Substituting the HID
section emitted by each host fixture passes that check. These are replay
and host readings.

## Hub publication scale and legacy reads

SCALE starts each run with 4,096 calls already charged. It divides
the devices evenly among the leaf hubs. Each device contributes two
USB nodes and one HID node. An unrelated USB storage node is present
for every two devices.

| Downstream tiers | Leaf hubs | HID devices | Calls charged by part 4 | Published rows | HID entries enumerated |
|---|---|---|---|---|---|
| 0 | 1 | 20 | 1,516 | 20 | 20 |
| 0 | 1 | 40 | 3,006 | 40 | 40 |
| 2 | 2 | 20 | 1,560 | 20 | 20 |
| 2 | 2 | 40 | 3,050 | 40 | 40 |
| 4 | 2 | 20 | 1,596 | 20 | 20 |
| 4 | 2 | 40 | 3,086 | 40 | 40 |
| 2 | 5 | 40 | 3,125 | 40 | 40 |
| 2 | 10 | 40 | 3,250 | 40 | 40 |
| 4 | 5 | 40 | 3,215 | 40 | 40 |
| 4 | 10 | 40 | 3,430 | 40 | 40 |

The report completes one HID interface enumeration on the first
fallback check and shares its candidate map across all hubs. Each HID
DevInst has one candidate ancestry read and one live recheck in these
runs. The fixture also counts one controller ancestry read per leaf
hub and verifies that child checks reuse the physical node already
read in each evidence pass.

With enumeration per leaf hub, the five-leaf runs enumerate 200
entries and charge 3,617 calls at two tiers and 3,707 at four tiers.
The ten-leaf runs hit the 4,096-call allowance, enumerating 375 and
360 entries and publishing 36 and 35 rows, respectively. The shared
snapshot retains every row and emits no read-limit line in all ten
cases, at about 75 to 86 calls per device.

Separate cases verify that a port whose parent differs from the
cached hub gets its own route, a HID node moved after enumeration
cannot publish for its old physical node, and a reparented interface
cannot publish a staged Device link. Altering each corresponding
check makes its case fail.

A vanished indexed node leaves an otherwise readable join intact.
A different parent-query error keeps the classification unresolved,
including on a node with storage-class evidence. On 9x a started
node without a Service value links when its class key selects
RDCTOUCH.SYS. A different NTMPDriver with the same loader cannot link.

The generated ID list contains 241 distinct game pad models and 243
models in total. Each missing named input fails generation. An
ID-listed game pad with no HID evidence keeps its identity and route.
The EX speed value 3 and legacy non-low-speed replies both preserve
1,024-byte interrupt packet evidence.
The reserved high-bandwidth encoding still suppresses F1.

The host suite exited 0 with 39,745 core assertions, 56 output-cap
assertions and both report goldens. Both rebuilt image import sets
matched the exact lists and the baseline, with 174 imports for
RDCHCF32 and 168 for RDCHCFN.

## Win32 client stack and 9x registry reads

The original link maps and instruction scan showed a 262,144-byte PE
stack reserve and a 65,536-byte initial commit in both images. The 9x
inventory walker reserved 11,236 bytes at each recursion level, and
report export reserved 41,956 bytes before reaching it. With compiler
stack probes disabled, these allocations can skip a guard page. The
largest allocation in either original client was 147,936 bytes in
setup record loading.

Both rebuilt images have a largest fixed stack allocation of 4,060
bytes. The recursive 9x inventory walker reserves 536 bytes and its
nonrecursive leaf reserves 2,776 bytes. The build checks the linked
instructions in each image, reports the largest allocation, and fails
above 4,096 bytes. A check with a 4,059-byte ceiling rejected the
rebuilt image.

At 9x startup, 112 frames each touch a 2,048-byte buffer before the
next call. The instruction scan showed a recursive call and a write
after it. The frames touch about 225 KiB of the reserve in order and
leave about 31 KiB before entry and loader overhead. The pre-commit
keeps later stack use within committed pages even with probes disabled.
The frame ceiling keeps local growth visible in every build.

The host suite passed 46,023 core and 56 output-cap assertions. The
fixtures cover full registry text and ID values, allocation failures
in report and inventory scratch, and the USB PnP index staying empty in
Devices when no served row needs it. The later USB section acquires the
index when needed and both report goldens pass. With the prior
inventory and report coordinator units, 17 assertions failed. The
first failures were full description, live hardware key and heap ID
termination. Setup apply passed 16,010 checks.

Both client builds, the exact baseline import comparisons and the
strict compile checks in both client modes passed. RDCHCF32 has 174
imports and RDCHCFN has 168. Windows 98 SE and Me guest results are
pending.

## Linked monitor and allocation failures

RDCHMON passed the linked stack check before publication. Its largest
fixed allocation was 1,984 bytes against the 4,096-byte ceiling. The
monitor link from the baseline also measured 1,984 bytes. The 9x
RDCHMON build needs the same linked-image stack check.

The client pre-commit budget allows 64 bytes of call overhead per frame
and 16,384 bytes for startup, giving a total of 252,928 bytes within
the 262,144-byte reserve. A build with a 250,000-byte reserve stopped
at the compile-time check. The linked check rejected a reserve mismatch
and runtime stack adjustment operands. It recognizes fixed-displacement
frame-pointer restores that immediately reach a register-pop and return
sequence.

The Win32 host suite passed 46,058 core and 56 output-cap assertions.
Six allocation failure fixtures cover the descriptor decoders, USB
port workspace, quick-save archive and ZIP buffer. The calibration
host test in calcli/test/test_alloc.py passed six more allocation
failure fixtures against each client build. Changing each allocation
failure handler in a scratch copy caused its fixture to fail. The
monitor logic, stream and host integration fixtures passed. Setup
apply passed 16,010 checks, and the real facts and I2C apply host
fixtures reported zero failures.

Exact import sets matched the baseline for both clients, RDCHMON and
both Setup entries in all three Setup families.

## Windows 98 SE hub driver key replies

Host fixtures use the reply sizes traced on Windows 98 SE for USB
0627:0001: 6 then 24 bytes for the controller key and 10 then 28 bytes
for the device key. The trace did not record the key characters, so
the fixtures reconstruct them with one WCHAR after the terminator. The
PnP index lists a decoy controller and a decoy device first. Their
class keys add one character to the controller's USB\0000 and the
mouse's HID\0000. The 98 SE replies select only the PIIX3 controller
and the mouse; the decoys get only their driver key reads. With no
devnode holding the replies' keys, nothing is selected. Two WCHARs
after the terminator on 98 SE, and one on NT, are reported as malformed
and select no devnode. Each case reports the type 22h ERROR_CRC reply
as a failed report descriptor read. Copies of the client with the
earlier key check, the tolerance allowed on NT, an unbounded tolerance
or prefix key matching each failed these assertions. The payload
itself is owed a guest reading.

The Win32 host suite passed 46,659 core and 56 output-cap assertions.
The strict compile checks of the hub view and the host suite passed in
both client modes.
