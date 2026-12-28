# DOS slice 2 ring reader host fixtures

The host uses 32-bit GCC and the platform pinned in src/platform.commit.
The C fixture links the pinned evring.c writer and includes the resident
DOS core as in rdchdos.c. The assembly fixture uses NASM and executes the
resident's extracted code with host stubs. These readings are host only.

From the worktree root in WSL, set PLATFORMDIR to the pinned platform
checkout and OUT to an existing scratch output directory. Run the following commands with the existing DOS host suite.

```sh
export TMPDIR="$OUT"
cases='rel abs order merge overflow reset attach absent vanish key source9 noroute writes shutdown single'
build_ring() {
  gcc -m32 -D__cdecl= -DRDCH_DOS_RESIDENT -fno-builtin -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$PLATFORMDIR"/src/common/winusb9x -I"$PLATFORMDIR"/src/host/9x/core -I"$PLATFORMDIR"/src/host/9x/inc \
    -Isrc/dos/core -Isrc/include -Isrc/core/ps2/dos9x \
    src/dos/test/rdchring.c "$PLATFORMDIR"/src/host/9x/core/evring.c "$@"
}
build_ring -DRING_FIXTURE_BASELINE -o "$OUT/rdchring-baseline" src/dos/test/rdchring_stub.c
for case in $cases; do "$OUT/rdchring-baseline" "$case"; done
python3 -B src/dos/test/rdch_ring.py "$OUT" "$PLATFORMDIR"
# Before the reader is present, omit its source and record the link failure.
build_ring -o "$OUT/rdchring" src/dos/core/rdchring.c
extra_cases='mail-order mail-motion pending-release route route-seed cross-source
delayed-reader pad-clicks mail-capacity detach-bios ring-handover
overlap-handover veto mail-veto transient mail-veto-deferred
exit-held-mailbox reset-motion detach-motion reset-route detach-route
resume-veto-irq resume-veto-mouse resume-exit-route resume-route-bit
mail-ring-immutable bios-pad-staging callback-replacement
shutdown-callback-replacement mail-registration poll-screen overflow-screen
pad-only-veto veto-spill fast-absolute absolute-staged pending-admission
resync-seed bad-live-head generation-only log-reattach log-lost
ring-only-full-callback ring-only-mail-veto'
for case in $cases $extra_cases; do "$OUT/rdchring" "$case"; done
gcc -m32 -D__cdecl= -DRDCH_DOS_RESIDENT -fno-builtin -ffunction-sections -fdata-sections -Wl,--gc-sections \
  -I"$PLATFORMDIR"/src/common/winusb9x -I"$PLATFORMDIR"/src/host/9x/core -I"$PLATFORMDIR"/src/host/9x/inc \
  -Isrc/dos/core -Isrc/include -Isrc/core/ps2/dos9x -o "$OUT/ownership" src/dos/test/rdchdos.c src/dos/core/rdchring.c
for case in refusal-screen ring-refused-early-start ring-refused-owned \
    ring-refused-bios ring-refused-pending ring-refused-missing ring-refused-nops2 \
    ring-refused-notp ring-fallback pad-fallback ring-refused-three-attempts \
    ring-only-handover ring-only-veto foreign-live-reprogram foreign-live-park \
    foreign-live-begin foreign-live-stop \
    absolute-loss-single absolute-loss-repeat absolute-loss-mid absolute-loss-held \
    window-relative window-mailbox window-fast window-switch window-partial window-hold; do
  "$OUT/ownership" "$case"
done
python3 -B src/dos/test/rdch_routes.py "$OUT"
```

| Case | Before (empty reader stub and current resident) | After (reader and resident integration) |
|---|---|---|
| rel | Exit 1. No BIOS packet. | Exit 0. BIOS packet and mailbox motion and wheel arrived. The fixture multiplier exercised the relative mouse_speed seam. |
| abs | Exit 1. Absolute mailbox fields missing. | Exit 0. Mailbox coordinates arrived. BIOS fallback seeded and carried signed fractions, bypassing the fixture multiplier. |
| order | Exit 1. Head did not advance when one packet slot opened. | Exit 0. A full queue held the ring head. Each freed slot delivered the next packet in order. |
| merge | Exit 1. Ring motion did not reach the mailbox while the pad held button 1. | Exit 0. Ring release preserved the pad hold until the pad released. |
| overflow | Exit 1. Reader did not drain the ring or deliver the combined level. | Exit 0. The reader drained the backlog, logged the loss once and applied both resync levels. |
| reset | Exit 1. Initial hold did not reach the mailbox. | Exit 0. Reset cleared both indices and the RESET bit, released the hold and allowed writer resync. |
| attach | Exit 1. Fresh attach did not skip the stale entry. | Exit 0. Fresh attachment skipped stale motion and delivered the next entry. |
| absent | Exit 1. Missing diagnostic for an invalid header. | Exit 0. No link was quiet. Each malformed link logged once and the pad still delivered. |
| vanish | Exit 1. Missing detach diagnostic. | Exit 0. The reader logged once, released the hold and stopped at the old head. |
| key | Exit 1. Key entries were not consumed and counted. | Exit 0. Key and unknown entries were counted and consumed. No keys were delivered. |
| source9 | Exit 1. Ninth id was not consumed and counted. | Exit 0. The ninth source was counted and consumed without changing motion or buttons. |
| noroute | Exit 1. Entries without a route were not consumed and counted. | Exit 0. Motion was dropped and the stored level carried into the mailbox when a route opened. |
| writes | Exit 1. Head did not advance. | Exit 0. Whole-ring comparisons allowed only head in normal operation and both indices and RESET during acknowledgement. |
| shutdown | Exit 1. Initial hold did not reach the mailbox. | Exit 0. Shutdown and resume left the ring bytes untouched. The subsequent poll acknowledged reset. |
| single | Exit 1. The reader did not report the rejected nested poll. | Exit 0. The nested poll was counted and rejected. Both entries were delivered once. |
| Resident | Exit 1. Missing BEGIN RING LINK / END RING LINK section. | Exit 0. Discovery, validation refusals, idle cadence, IRQ nesting, poll serialization and failed INIT cleanup passed. |
| Real link | Exit 1. Unresolved reader symbols. | Exit 0. The resident core, pinned writer and reader linked. |
| Existing fast host suite | Exit 0. Ownership, admission, routes, rollback, entry and map fixtures passed. | Exit 0. Ownership, admission, routes, rollback, entry and map fixtures passed. |

The baseline build exited 0. Every baseline case ran to a fixture
assertion. The real link failure is recorded separately. The resident
before run stopped at section discovery.

The after column records a single host reading from the full WSL fast
suite. It exited 0. The baseline build exited 0 and all fifteen empty
reader cases exited 1 at their expected assertions. No guests ran.

The Windows DOS build exited 0 with the pinned platform, Open Watcom
and NASM. The RDCHCORE.BIN link map check exited 0. The names, settings,
log-key inventory, platform pin and Git whitespace checks each exited 0.

This slice sets HID_PLAT_NOKBC_ADMIT to 1 in rdchdrv.asm, which W0 left at
0. The loader admission fixture now expects the 0122h/8000001Fh case with
/NOKBC to be admitted and asserts the constant. With the W0 value 0 it
stops at that assertion (exit 1); with 1 the case was admitted (exit 0).
The case without /NOKBC, 0121h and the unmarked pair still refuse.

## Core pointer ordering and late refusal

The additional C cases use the same 32-bit WSL fixture builds. Run
mail-order, mail-motion, pending-release, route and route-seed with
rdchring. Run ring-fallback, pad-fallback, ring-refused-owned,
ring-refused-bios, ring-refused-pending and ring-refused-early-start
with the rdchdos ownership fixture. Each new case reached an assertion
without the pointer ordering and refusal changes and exited 1. Each exited 0 with the core changes. The WSL fast host suite also
exited 0.

| Case | Before the change | With the core changes |
|---|---|---|
| mail-order | Mailbox sequence did not advance across the expected reads. | Two clicks and the held release/re-press reached the consumer in order. |
| mail-motion | Absolute coordinates replaced pending pad relative motion. | Pad motion arrived before the absolute sample. Pad and ring relative motion accumulated separately after the sample until the read. |
| pending-release | An incoming ring press bypassed a pending pad release when the BIOS queue was full. | The ring waited. The BIOS queue received release then press as space opened. |
| route and route-seed | A stationary hold did not reach the mailbox. A BIOS seed survived an interval without a route. | Empty-ring polls published the held level on route activation and invalidated the old seed. |
| ring-fallback and pad-fallback | The attached case lost the pad release. The case without a ring discarded the packet queue. | Both waited for packet capacity and published the remaining aggregate. |
| ring-refused-owned, ring-refused-bios, ring-refused-pending and ring-refused-early-start | The acquired pad stayed active or a later attempt could acquire it. | The core parked the acquired pad, returned pass-through from its IRQ entry, published the mailbox release or queued the BIOS release, completed an owed controller restore and blocked admission even on resume before the first refused poll. The diagnostic appeared once. |
| Reader seal | An in-memory change to the reader did not produce a missing-seal diagnostic. | The checker reported the reader's missing seal. The inventory remains for the lane to refresh. |

The mailbox model uses RDCMOU.DRV's sequence gate, press latch, relative
and wheel drain and absolute override. Its AND 01h clears bit 7 with the
press latch. Its absolute read then clears bit 0.
The Windows 3.1 standard-mode mailbox guest reading through RDCMOU.DRV
is owed by slice 3, which builds the Windows 3.x RDCMOU.DRV with the
RDCHDRV mailbox binding. Until then the mailbox route stands on the
host fixtures that model RDCMOU's read.
The fixture multiplier checks that relative input uses the shared
mouse_speed seam and absolute input bypasses it. Production winlib.c
is built without WIN_USB, so mouse_speed is a no-op for both pad and
ring input.

The following C cases used the same fixture code with the core sources
without the mailbox ordering and hand-over changes and with the updated core. The 32-bit host fixture uses the
pinned writer and the DOS controller mocks. The BIOS checks consume
packets in queue order. The screen case observes the screen-enable flag
at the diagnostic call and counts the resulting serial and debug writes.

| Case | Before the change | With the core changes |
|---|---|---|
| cross-source | Exit 1. A pad press replaced the unread ring release. | Exit 0. The release and new press reached the consumer in order. |
| delayed-reader | Exit 1. The sequence advanced during 300 motion reports without a read. | Exit 0. One unread token carried the accumulated motion and wheel. The level change advanced the sequence after the read. |
| pad-clicks and mail-capacity | Both exit 1. The mailbox lost the first expected edge. | Both exit 0. Two clicks survived delayed reads. A full queue held the ring entry and allowed the pad to replace only the newest level. |
| ring-handover and overlap-handover | Both exit 1. The ring-only neutral packet was missing, and the overlapping hold lost a queued motion packet. | Both exit 0. The shared queue delivered pending output followed by exactly one neutral packet through real shutdown and writer reset. |
| veto | Exit 1. Shutdown discarded pending output. | Exit 0. The aggregate was republished, the writer bytes stayed unchanged through the veto and the unread entry was delivered afterward. |
| mail-veto | Exit 1. The unread mailbox publication was cleared. | Exit 0. The veto restored the publication and the next read delivered the queued release. |
| transient | Exit 1. Shutdown did not return 3 with the BIOS queue full. | Exit 0. Shutdown returned 3 and a retry queued the neutral packet after space opened. |
| reset-motion and detach-motion | Both exit 1. The unread ring absolute bit survived. | Both exit 0. Pad motion survived, with stale ring motion discarded and the release ordered after the unread hold. |
| detach-bios | Exit 1. Stale ring motion accompanied the first packet after detach. | Exit 0. The release carried only the pending pad motion. |
| reset-route and detach-route | Both exit 1. Route activation published the invalid ring hold. | Both exit 0. The newly opened mailbox received no stale press. |
| refusal-screen | Exit 1. Screen output was enabled at the diagnostic call. | Exit 0. The diagnostic left the screen alone, retained serial and debug-port output, and restored screen logging. |

The WSL fast suite and the supplementary C ordering, ownership,
controller cleanup and six route-close cases also exited 0. No guest
jobs ran.

## Core resume and consumer lifetime

The 32-bit WSL fixture linked the same cases against the core before the resume and consumer lifetime changes and with the updated core. Run the case names below with the
rdchring build above. The foreign IRQ and INT 15h route result is
modeled by the shared routes byte. The foreign INT 33h case uses the
controller fixture's vector table. The mailbox model resets its
Timer08 sequence on a new registration.

| Case | Before the change | With the core changes |
|---|---|---|
| resume-veto-irq and resume-veto-mouse | Both exit 1. The veto lost the unread mailbox publication when the route-failure bit was set. | Both exit 0. The snapshot and queued release reached the mailbox. PS/2 waited for the route to clear. |
| resume-exit-route and resume-route-bit | Both exit 1. Enhanced exit retained the spilled keyboard bytes with bit 1 set. The separate bit check let PS/2 start immediately. | Both exit 0. Exit cleared the spill, acknowledged the writer reset and delivered mailbox input. Bit 1 deferred PS/2 until its retry. |
| mail-ring-immutable | Exit 1. The pad erased the final admitted ring release and a later ring level advanced early. | Exit 0. The FIFO delivered the admitted release, then the pending pad press, then the new ring level. |
| bios-pad-staging | Exit 1. The first packet after the full queue drained had no press. | Exit 0. Pending pad press and release followed the queued ring packets in order. |
| callback-replacement | Exit 1. The idle ring never announced the held button to the replacement. | Exit 0. The replacement received the hold. Its first absolute sample seeded without motion. |
| mail-registration | Exit 1. Timer08 could not read the stale unread sequence zero. | Exit 0. The replacement received the neutral aggregate without the old absolute sample or levels. A fresh publication also skipped zero when incrementing from 255. |
| PS/2 trace runner, --resident-only | Exit 1 at the controller fixture link with unresolved ring reader entries. | Exit 0. The controller cleanup and all six route-close cases passed. |
| poll-screen and overflow-screen | Both exit 1. The late malformed attachment and the writer overflow reached the diagnostic with screen output enabled. | Both exit 0. Malformed attachment, overflow and subsequent attachment loss kept screen output suppressed while retaining serial and debug-port writes. |

The prescribed WSL fast suite, all direct C ring cases and the
supplementary DOS ownership cases exited 0. These are host readings.

## Resident discovery and hand-over

The comparison uses the same fixture code with the original resident
sources and with the updated sources. The control-block boundary fixture
executes the gate in a 16-bit code segment with a 64 KiB data segment.
The idle fixture runs the extracted scanner and gate against a mock
INT 2Fh handler. It models STI, CLI and segment references. The idle scan uses a host
buffer for the private stack. The core poll stack switch is omitted. The rollback fixture runs the INIT scan and the
successful AL=08h lookup against a mapped canary.

| Case | Original resident | Updated resident |
|---|---|---|
| Loader/core revision | The matched pair passed. Both mixed-pair checks failed because the old header signature was accepted. | The matched pair passed and both mixed pairs refused. |
| Refused aux route | Exit 21. IRQ 12 still took the resident path at refusal publication. | Exit 0. IRQ 12 chained before and after the mock core relinquished ownership. INT 15h C2h passed through without invoking the callback. The normal packet drain delivered the mock core's final button release. |
| Late diagnostic | Exits 15 and 20. The late gate and ring replies called the display notice. | Both exit 0. The retry was silent and the INIT discovery refusals still called the notice. |
| Enhanced startup | Exits 21 and 22. Lower refusal did not resume the resident, and a local veto called the lower handler. | Both exit 0. A local veto skipped the lower handler. A lower veto ran FN_RESUME and DOS polled again. Acceptance linked the SIS. |
| Segment extent and ring alignment | The three overflowing control-block reads faulted. The two exact-fit controls passed. Exit 19 for an accepted odd ring address. | All five 16-bit gate readings and the odd-address refusal exited 0. |
| Late discovery coverage | The dedicated discovery case exited 0. The original scanner could find the marked mux and query it. | Exit 0. The fixture caught an absent scanner, a wrong mux, a missing STI and a missing CLI before publication in separate scratch runs. |
| Failed INIT coverage | The connected canary case exited 0. | Exit 0. FN_INIT received the link address in the parameter block. Failure and cleanup left the canary untouched. Successful INIT queried and published the same ring. Scratch runs caught a wrong argument, discovery before FN_INIT and a ring write. |

| Loader build contract | Scratch loader-only build | Pinned loader-only and combined builds |
|---|---|---|
| Compiled opts2 offset | Exit 1 at the Watcom offset assertion after swapping opts2 with mb_absy in the scratch header. WIN_CBSIZE stayed 2048. | Both exit 0. The compiled opts2 offset matches the assembler offset 2046. |
| W0 admission floor | Exit 1 at the NASM assertion with the assembly floor lowered from 0122h to 0120h. The ring minimum stayed 0121h. | Both exit 0. The assembly floor covers the pinned ring minimum. |

The resident callback guard mentioned in the core readings was removed.
The final release uses the normal packet drain after IRQ 12 and INT 15h
have switched to pass-through.

One WSL fast-suite run exited 0 with the updated resident. No guest or
hardware readings were taken.

## Veto reasons, extension validation and cleanup revision

The WSL host fixtures used the same cases against resident assembly
before veto reasons, extension validation and cleanup revision were corrected and with the updated worktree. Discovery runs against a mock
INT 2Fh responder whose ES:DI values exercise the resident's address
arithmetic. The fixture maps the payloads to host buffers.

| Case | Before the change | Updated resident |
|---|---|---|
| Lower 1605h veto | Exit 23. FN_RESUME received EBX=0. | Exit 0. Veto rollback received EBX=1. Normal 1606h and its deferred resume received EBX=0. |
| Transient shutdown refusal | Exit 24. Shutdown result 3 called the video notice. | Exit 0. CX=1, no notice or lower hand-over call, and the next poll ran. |
| Callback lifetime | Exits 22 and 23. Unregister after refusal left the old callback live, and replacement kept its queued packet. | Both exit 0. IRQ 12 still chained after refusal. Unregister prevented the old callback from running, and replacement received only a newly queued packet. |
| Extension admission | Exits 30 through 37. Missing EXT and bad AL=09h status, null pointer, segment extent, signature, version, size and checksum all attached. | All exit 0. Each malformed reply left the link absent. |
| Linear extent | Exits 38 and 39. The HMA-crossing extension and ring were accepted. Exact ring fit exited 0. Exact extension fit exited 41 because AL=09h was skipped. | All exit 0. Crossing replies were refused. Both exact fits were accepted, and the ring's published linear address matched ES:DI. |
| Inactive revision-1 cleanup | Exit 1. The loader sent DI=2. | Exit 0. The loader sent DI=1, and the cleanup handler accepted the same protocol revision. Both mixed loader/core image checks still refused. |

The prescribed WSL fast suite and the NASM flat-binary assembly of
RDCHDRV.SYS exited 0. The EMM386 upper-memory guest leg remains pending.

## Route checks, consumer generations and late indices

The WSL host cases use the same fixture code against assembly before route retry and consumer generation tracking and with the updated resident. Route checks use substituted vectors.
The fixture core models reset acknowledgement and mailbox publication
when the resident calls FN_RESUME and FN_POLL.

| Case | Before the change | Updated resident |
|---|---|---|
| Enhanced exit with foreign routes | Exit 13. The foreign IRQ 12 prevented FN_RESUME. | Exit 0. FN_RESUME received bit 1 for a foreign IRQ 12, INT 15h or INT 33h. FN_POLL continued. With the foreign IRQ in place, the fixture core acknowledged the reset and published to the mailbox. |
| Lower veto with foreign IRQ 12 | Exit 34. The lower handler took the IRQ vector and the resident skipped FN_RESUME. | Exit 0. FN_RESUME received both bits and the next FN_POLL reached the mailbox. |
| BIOS consumer generation | Exits 31 and 26. Registration and undeliverable packet drops left the generation unchanged. | Both exit 0. C207h replacement and unregister, C200h state changes and the independent packet drop advanced the generation. Repeated enable left it unchanged. |
| Mailbox consumer generation | Exit 32. Enabling the mailbox left the generation unchanged. | Exit 0. Disable and re-enable between polls and standard-mode entry and exit advanced the generation. Changing wheel registration with the mailbox still enabled left it unchanged. |
| Reentrant 1605h | Exit 33. A call from the old IRQ 12 handler reached shutdown. | Exit 0. The resident returned CX=1 before shutdown or the lower handler and kept DOS polling enabled. |
| Late ring indices | Exits 24 and 25. Head or tail equal to count allowed link publication. | Both exit 0. The poll ran, the link and its sequence stayed clear, and the BIOS notice sink stayed idle. |

The prescribed WSL fast suite and the NASM flat-binary assembly of
RDCHDRV.SYS exited 0. These are host readings.

## Deferred resume and consumer invalidation

The WSL host fixtures ran against the resident and core without deferred resume and consumer invalidation and with the updated worktree. The mock effects case also ran with the
original route fixture's core stub.

| Case | Before the change | Updated worktree |
|---|---|---|
| Resume after unavailable thunk on lower 1605h veto and enhanced 1606h exit | Both exit 35. FN_POLL ran while FN_RESUME still returned -1. | Both exit 0. A DOS poll retries the original reason and waits for core entry. Another enhanced start is refused while the reason is pending. Return 1 completes the resume, and DOS polls with PS/2 reacquisition deferred. |
| Shutdown after callback replacement with queued pad edges | Exit 1. The C core queued the old pad edges to the replacement during FN_SHUTDOWN. | Exit 0. Shutdown synchronizes the consumer generations before checking capacity and leaves the replacement's packet queue empty. |
| Successful C207h unregister or replacement during lower 1605h veto or 1606h exit, and C200h disable during lower 1606h exit | All five exit 38. The callback generation stayed unchanged. | All five exit 0. The resident advances the generation, clears the cached pointer and enable state, and discards the queued input. A subsequent packet drain makes no callback. |
| VxD ownership with enhanced hand-over clear | Exit 36. FN_POLL ran while CBF_VXD was set. | Exit 0. FN_POLL waits for CBF_VXD to clear and runs when only the PS/2 route is foreign. |
| Resident fixture RESET and mailbox effects | Original mock exits 38. A poll after failed resume cleared the pending RESET. | Exit 0. RESET and mailbox work remain pending until a successful resume followed by a poll. A later poll adds no delivery. |

The prescribed WSL fast suite, all real ring fixture cases and the NASM
flat-binary assembly of RDCHDRV.SYS exited 0. These are host readings.

## Callback reprobe and mailbox restamping

The WSL host fixtures used the resident and core before callback reprobe and mailbox restamping
and the updated worktree for the second run. The ring fixtures used the
pinned writer.

| Case | Before the change | Updated worktree |
|---|---|---|
| Lower 1605h veto and 1606h exit install a bypassing INT 15h hook | Both exit 37. The packet drain calls the obsolete callback after the lower hook handles C207h. | Both exit 0. The failed probe retires the callback and its output generation. The next drain makes no callback. |
| Timer08 read before deferred veto resume | Exit 1 at the sequence check. | Exit 0. The reader sees a new sequence for the saved press and motion, then receives the queued release. |
| BIOS changes during hand-over | Reset and initialization exit 38. Disable, disable followed by enable, and both replacement cases exit 37. | All exit 0. Reset and initialization disable delivery, and initialization records the packet size. Disable preserves the address. Enable resumes delivery without C207h. Replacement takes effect even with foreign IRQ 12 ownership. Both unregister cases also pass. |
| Enhanced exit with a surviving mailbox reader | Exit 1 at the sequence check after RESET and neutral RESYNC. | Exit 0. After RESET the same reader receives a new neutral level with the same registration. |
| Deferred resume retry after all routes clear | Both exit 0. | Both exit 0. EBX contains only the original exit or veto reason. A scratch variant that saves bit 1 in the retry reason makes both cases exit 35. |

The prescribed WSL fast suite, all 47 real ring cases and the NASM
flat-binary assembly of RDCHDRV.SYS exited 0. These are host readings.

## Refusal split

The same WSL host fixtures ran with and without the refusal split, using the pinned platform header. The ownership fixture
counts mocked controller reads and writes. The acquired mailbox cases
consume the press before refusal and require a newly published release.
The pending case leaves command-byte restoration and keyboard cleanup
owed. Each no-I/O case also checks a later resume, poll and shutdown.

| Case | Before the refusal split | After (updated worktree) |
|---|---|---|
| Acquired pad, platform options clear | Exit 1. Four controller reads, six writes and one pad reset. The mailbox published the release. | Exit 0. Zero controller reads or writes. The mailbox published the release and IRQ 12 passed through. |
| Pending acquisition, platform options clear | Exit 1. One controller read and two writes while restoring the route. | Exit 0. Zero controller reads or writes. The core discarded its pending aux restore and skipped the old keyboard cleanup. |
| Acquired pad, short platform block | Core exit 1. Four reads and six writes despite missing options. Resident exit 28. The refusal retained the fixture's stale option word. | Both exit 0. The resident published zero despite a set option bit beyond the reported block. The core published the mailbox release with zero controller reads or writes. |
| Acquired pad, /NOPS2 or /NOTP | Both core cases exit 0. The pad reset to mouse mode under the unconditional park rule. Resident exit 27. The refused link did not publish the platform's second option word. | All exit 0. The refused link published the second option word. Each switch allowed one pad reset, closed with the aux IRQ enabled and published the release. The /NOPS2 BIOS route also queued the release. |
| Resident replay with a queued keyboard byte | Exit 39. The resident wrote the queued byte after refusal. | Exit 0. The resident performed no replay with the option word clear. With /NOTP it still replayed the byte. |

The prescribed WSL fast suite, all 47 C ring cases and flat-binary
assembly of RDCHDRV.SYS exited 0. These are host readings.


## Pad veto, absolute coalescing and private idle stack

The 32-bit WSL fixtures used the pinned writer. A held pad button
produced one neutral BIOS packet on enhanced startup. The lower veto
left the pad slot pressed before the release change and cleared it
afterward. The pending-release cases kept the reader from admitting
input and kept the core from reacquiring the pad until the release
could be queued. A separate veto kept the spilled keyboard byte and
moved it back to the controller queue when space opened.

| Lower 1605h veto fixture | Before stopped-pad retirement on consumer change | With stopped-pad retirement on consumer change |
|---|---|---|
| replaced-mail-veto | Exit 1. After the original mailbox consumed the pad press, the first replacement publication carried the stopped pad button. | Exit 0. The replacement mailbox reads neutral and receives no queued release. |
| replaced-bios-veto | Exit 0. The replacement callback receives no packet after the original callback consumes the press and shutdown release. | Exit 0. The replacement callback still receives no packet and the pad slot is clear. |
| same-mail-pad-veto | Exit 0. The same mailbox reads the saved publication and queued release. | Exit 0. The same mailbox reads the saved unread pad press and motion, then the queued release. |

The absolute test withheld the mailbox read for 200 samples on an
eight-entry ring. Without coalescing the writer dropped entries. With
coalescing, lost stayed zero, head caught tail and the reader saw the
last coordinates with the original sequence and latch.
Staged button edges reached the mailbox before a later absolute sample.

The reader reseeded after RESYNC, treated a generation change alone as
a reset and detached on an invalid live head. The wrap fixture filled
the first slot past the ring with poison, checked the head bound on
each valid poll and checked that no unknown entry was consumed. The
diagnostic fixture rearmed after attach, reported a simulated count
advance during the sink on the next eligible poll and did not repeat
the report after the writer became quiet.

The resident fixture observed the mux scan on the private stack and
modeled restoration of the caller stack. Refusal tests covered null,
one-byte and two-byte short replies and the exact-fit segment boundary.
INIT exercised two platform responders and the capability notice.
The enhanced hand-over cases checked no 8042 status reads on no-I/O
refusal, the INT 33h IRET stub and a lower veto while already handed
over. The ownership fixture checked all three refused-park attempts
and distinguished refusal with an owned pad from refusal without one.

The WSL fast suite passed all 57 C ring cases, 37 ownership cases and
the resident fixtures. The resident PS/2 trace suite, Watcom/NASM
DOS build and link-map check passed. Twenty scratch variants each
failed the corresponding fixture with the shipping source passing.
These are host readings.


## DOS INIT with the platform IRQ 12 hook

The reported MS-DOS 6.22 boot on test machine A loaded the Step A platform pair
from pin 8718e66 with /NOKBC before RDCHDRV.SYS. RDCHDRV refused INIT
with "pointer route or multiplex installation unavailable". The pinned
platform had installed its INT 74h pass-through hook below F000h.

| Host check | Observation |
| --- | --- |
| INIT route, Step A /NOKBC and client-free control blocks | The extracted resident code accepted INT 74h in the segment returned by the admitted mux. Both cases failed without the fix at the route check after platform admission. |
| INIT route, foreign and unadmitted segments | A foreign non-BIOS segment refused after admission, and a platform-segment vector refused with no admitted platform. Both refusals were also observed without the fix. |
| Successful INIT and enhanced-mode route fixtures | The INIT fixture recorded the segment from the admitted mux. The 1605h and 1606h fixtures passed, including IRQ 12 reachability, INT 15h probing and the INT 33h IRET stub. |
| Veto with a replacement mailbox or BIOS callback | A pad button and a different ring button were held at shutdown. The replacement received the ring button alone, followed by its release from the pinned writer. The idle polls showed no stopped-pad transition. The existing same-mailbox veto case also passed. |
| Windows Watcom/NASM build contract | Core, loader and all modes passed. With the admission floor lowered below the ring minimum in a scratch copy, each mode stopped at the NASM floor assertion before publishing an artifact. |
| WSL fast suite | The suite passed with the pinned platform and printed FAST OK. |
| WSL PS/2 trace runner | The full trace run passed, including resident cleanup and route-close fixtures. All 91 mutations hit their expected assertion. |
| Tracked text | Git diff whitespace, ASCII and line-ending checks passed. |


## Unverified platform IRQ 12 chain in both load orders

These are host fixture readings with the pinned Step A platform inputs.
The resident fixtures execute the loader's route checks and broadcasts
with modeled vectors, BIOS and ports. The core fixtures use the pinned
ring writer and a modeled controller.

| Scenario | Observation |
| --- | --- |
| Platform first | Both admitted Step A control blocks passed INIT admission and latched the aux guard. The resident accepted 1605h, passed the foreign-aux bit to the core on 1606h and resumed polling. The core delivered a ring packet through the BIOS callback queue and declined PS/2. |
| Platform after RDCHDRV | The opaque pass-through above RDCHDRV allowed 1605h with the DOS pad live. The IRQ fixture chained before idle admission without reading the controller. A bypass first seen on 1606h also set the aux guard and resumed polling. The core retired the prior claim and delivered a ring report through the mailbox. |
| Controller and log | Both core cases completed shutdown and resume without controller reads, writes, pad resets or acquisition attempts from the point the route became unverified. Both emitted the fixed log line once through the serial log sink with screen output suppressed. |
| Negative INIT routes | After a completed scan, the foreign vector case proved the platform was admitted and the unadmitted vector case proved it was absent. Both returned route rejection (exit 1). Forced scan failures in both cases returned fixture failure (exit 2). |

On the preceding loader, both admitted INIT cases exited 3 because the
aux guard stayed clear. The two load-order route cases exited 51 and 52.
The early IRQ and enhanced-exit cases exited 53 and 54. The updated
loader passed all four cases and the two core cases passed separately.

The WSL fast suite printed FAST OK. The resident-only PS/2 trace runner,
Windows Watcom/NASM all build, linked image checks and Git whitespace
check passed. No guest jobs were run for this change.

## Guarded callback drain, INIT sharing headers and wheel delivery

Host fixtures used the pinned Step A platform inputs, modeled BIOS
callbacks, vectors and controller ports, and the pinned ring writer.

| Scenario | Observation |
| --- | --- |
| Late platform at 1605h with a full BIOS callback queue | The resident delivered 15 queued packets in order, then the pad release with the ring button held, then the pause release. Enhanced-mode startup reached the lower handler and was accepted with zero 8042 reads or writes. The core fixture also checked that staged motion followed the queued packets and preceded the releases. Without the fix, the resident fixture exited 55 and the core left the pad release pending. |
| IRQ 12 sharing header at INIT | After a successful W0 scan, a valid sharing header above the admitted platform passed and latched the guard. The same header above an unrelated opaque handler refused with the guard clear. Without the fix both routes refused. |
| Vertical wheel with default wheel_ctl in both load orders | The platform-first fixture delivered the wheel delta in the BIOS packet and the platform-after fixture delivered it in the mailbox. Both keyboard queues stayed empty, with zero controller reads or writes. Without the fix both cases failed the empty-queue assertion after delivering the pointer delta. |

The WSL fast suite printed FAST OK. The full PS/2 trace run passed all
91 mutation checks. The resident trace also passed after the final
change to staged BIOS motion. The Windows Watcom/NASM all build,
linked image fixture and Git whitespace check passed.


## IRQ 12 segment bounds and guarded wheel consumers

| Host fixture | Reading |
|---|---|
| IRQ 12 sharing prefix with 16-bit offsets and a 64 KiB ES | At FFF8h the walker reached the resident. At FFF9h and FFFAh it returned carry set with the original opaque segment. Without the fix, the FFF8h case passed, the FFF9h signature read faulted, and the FFFAh signature wrapped to offset zero and led the walker to the false predecessor. |
| Guarded BIOS callback, three-byte packets and wheel_ctl 0 | The packet carried motion and buttons with a zero wheel word, and no extra packet, keyboard bytes or controller I/O. This case also passed without the fix. |
| Guarded BIOS callback, four-byte packets, and guarded mailbox, both with wheel_ctl 0 | The four-byte BIOS packet and mailbox each carried the wheel delta with motion and buttons. Both keyboard queues stayed empty, with zero controller reads or writes. Both cases also passed without the fix. |

The supplied SeaBIOS readings on MS-DOS 6.22 and FreeDOS 1.4 on test machine A
showed CuteMouse 2.1 beta4 using C205h packet size 3 with wheel_ctl 0.
Its BIOS wheel detection (/O) failed on that BIOS.

The WSL fast suite printed FAST OK. The Windows Watcom/NASM build
passed the platform pin check and built RDCHDRV.SYS and RDCHCORE.BIN.
The linked headers and core map passed the image fixture.


## Covered runtime IRQ 12 routes and INT 15h probe registers

Host fixtures ran the extracted resident code with modeled BIOS, vectors,
controller ports and display calls. The core fixture used the pinned
Step A ring writer and a modeled controller.

| Scenario | Reading |
| --- | --- |
| Late admitted platform below an opaque IRQ 12 pass-through | With a live DOS pad, 1605h reached the lower handler and completed hand-over with the unverified aux route. The fixture saw no 8042 reads or writes and no display calls. Without the fix, it exited 56 at the local route veto. |
| Late admitted platform beyond the IRQ 12 walk budget | Eight sharing headers covered the platform. The same silent ring-only hand-over reached the lower handler with no 8042 reads or writes. Without the fix, it exited 57 at the local route veto. |
| Prior DOS pad claim on an unverified route | The late-platform core case retired the claim in software and delivered a ring report through the mailbox with no controller I/O or display log. The INIT cases still refused unrelated and unadmitted IRQ 12 handlers. |
| INT 15h clobbers ES before the lower 1605h handler | The lower handler received the original ES. Without the fix, the fixture exited 58 because the lower handler saw the clobbered ES. |
| INT 15h clobbers ES during 1605h veto rollback | The veto propagated, DOS resumed, and the caller received the ES returned by the lower handler. Without the fix, the fixture exited 59 because the rollback probe replaced that ES. |

All four new cases exited 0 with the updated resident. The WSL fast suite
printed FAST OK. The resident-only PS/2 trace runner, Windows Watcom/NASM
all build and Git whitespace check passed.


## Temporary IRQ 12 hooks and enhanced ring hand-over

Host fixtures ran the resident route code and the DOS core with modeled
vectors, controller ports and Windows broadcasts.

| Scenario | Reading |
| --- | --- |
| Plain DOS with an admitted platform and an unrelated IRQ 12 hook | The route was foreign with the pad claim intact and no controller status reads. Removing the hook cleared the route and restored DOS controller servicing. On 6b58f6cc the fixture exited 60 because the session latch was set. |
| Plain DOS with the walk stopped in the admitted segment or at its limit | Both cases latched the unverified route and kept it latched after restoring the resident vector. Neither case read controller status. Both also passed on 6b58f6cc. |
| Enhanced startup with a platform below an opaque hook | The resident handed over the ring once across two 1605h broadcasts with no session latch, controller I/O or display notice. The lower 1606h handler removed the hook and DOS resumed with a clear route. On 6b58f6cc the fixture exited 56 because startup set the latch. |
| Core ring-only shutdown and DOS resume | Shutdown retired the live pad claim in software and paused the ring with no controller reads or writes. The core reacquired the pad on enhanced exit with a clear route. After a lower startup veto with a foreign route it retried, then reacquired when the route cleared. Both cases exited 1 on 6b58f6cc because argument 2 did not pause the ring. |
| Loader paired with a revision 3 core | The revision 4 loader rejected RH5C before INIT. The same fixture on 6b58f6cc accepted RH5C and exited 2. |

The WSL fast suite printed FAST OK. The resident-only PS/2 trace
runner, the Windows Watcom/NASM all build, the linked image fixture,
and Git whitespace checks passed.


## Live pad under a temporary foreign IRQ 12 hook

The WSL host fixtures used the pinned Step A inputs, modeled controller
ports and the pinned ring writer. The resident fixture ran the extracted
1605h handler with a modeled BIOS callback.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| foreign-live-reprogram | Exit 1. A BIOS call led to controller I/O while the route was foreign. | Exit 0. The live claim and dirty flag survived with zero controller reads or writes. The first clear-route poll reprogrammed the pad. |
| foreign-live-park | Exit 1. The standard-mode park attempted controller I/O while the route was foreign. | Exit 0. Repeated polls past the park timeout used no controller I/O and kept the pad claimed. Restoring the route allowed one pad reset and park. |
| foreign-live-begin and foreign-live-stop | Both exit 1. The entry points failed to return route busy. | Both exit 0. They returned route busy with zero controller I/O. Polling serviced the pending reprogram after route restoration. |
| ring-only-full-callback | Exit 1. Controller I/O during the preceding foreign-route poll failed the integrated case. | Exit 0. A held pad button filled the BIOS queue with pending output. Argument 2 deferred until the callback made room, then delivered the staged motion, pad release and neutral packet in order. The extracted loader delivered its final neutral callback before entering the lower 1605h handler. |
| ring-only-mail-veto | Exit 1. Controller I/O during the preceding foreign-route poll failed the integrated case. | Exit 0. The same mailbox read a fresh neutral level after a lower veto, then received ring motion, press and release while the route remained foreign. |
| ring-only-handover and ring-only-veto | Both exit 0. | Both exit 0 in the regular suite. |

The ring-only delivery assertions also failed in two scratch variants.
Omitting the final BIOS neutral packet left the consumer queue empty
when the fixture expected the release. Omitting the mailbox restamp
left the timer reader with the sequence it saw during startup.

The WSL fast suite printed FAST OK. The resident-only PS/2 trace runner,
Windows Watcom/NASM all build and Git whitespace check exited 0.

## Live BIOS clients and segment-zero IRQ 12 stops

The WSL host fixtures used the pinned platform inputs and modeled
controller ports. The IRQ walker fixture ran the resident code with
16-bit addressing and modeled segment selectors. The hand-over fixture
called the resident core with a registered BIOS callback.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| bios-live-reprogram | Exit 1. Occupied INT 33h blocked reprogramming despite the verified route. | Exit 0. The pad reprogrammed once, then ordinary enhanced hand-over paused the ring. |
| bios-live-handover and bios-live-park | Both exit 1. The core stayed unpaused at hand-over and kept the pad active past the standard-mode grace period. | Both exit 0. Each reset and released the pad once. Hand-over paused the ring. |
| bios-pending-cleanup | Exit 1. Polling wrote to the controller with cleanup owed and INT 33h occupied. | Exit 0. Polling deferred cleanup and hand-over returned route busy. Clearing INT 33h allowed cleanup and hand-over. |
| guard and foreign-live-reprogram, foreign-live-park, foreign-live-begin and foreign-live-stop | These cases retain the previous route-guard coverage. | All exit 0. Pending AUX restore and rollback stayed pending with INT 33h occupied. Foreign IRQ 12 still prevented controller I/O until route restoration. |
| Direct and shared segment-zero stops | Both exit 1. The latch stayed set after the exact resident handler was restored. | Both exit 0. The stops left the latch clear and the restored route reached the handler. |
| Eight-hop budget exhaustion | Exit 0. The session latch stayed set. | Exit 0. The session latch stayed set after restoring the handler. |

The WSL fast suite printed FAST OK. The resident-only PS/2 trace
runner, Windows Watcom/NASM all build and Git whitespace check exited 0.


## Live pad with controller cleanup owed

The WSL host fixtures linked the resident core to the shipping 8042
transaction code and modeled controller ports. A stalled command-byte
write during reprogramming begin left cleanup owed with the pad still
live, its published route verified and no pad rollback pending.
The emulated controller became ready while INT 33h was occupied.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| live-cleanup-reprogram | Exit 1. The poll accessed controller ports with INT 33h occupied. | Exit 0. The poll did zero port reads and writes and kept cleanup and reprogramming pending. The first poll after INT 33h cleared finished cleanup and reprogrammed once. |
| live-cleanup-shutdown | Exit 1. Ordinary shutdown accessed controller ports with INT 33h occupied. | Exit 0. Shutdown returned route busy with zero port reads and writes, keeping cleanup owed and the pad live. After INT 33h cleared, shutdown finished cleanup, released the pad and paused the ring. |

The WSL fast suite printed FAST OK. The resident-only PS/2 trace runner,
Windows Watcom/NASM all build and Git whitespace check exited 0.

## INT 15h reachability after a failed startup probe

The WSL host suite ran the extracted resident route code with an INT 15h
wrapper and modeled controller access. The wrapper kept its vector
throughout the startup and recovery calls.

| Case | Without the fix | With probe invalidation |
| --- | --- | --- |
| A verified wrapper bypasses the resident on 1605h with the pad live and IRQ 12 clear | Exit 66 at the controller-access check. The stale route let ordinary shutdown reach the modeled 8042 status read. | Exit 0. Startup reports route busy, publishes an unavailable route and keeps DOS polling enabled. The fixture counted zero 8042 reads or writes during the refusal and no call to the lower 1605h handler. |
| The wrapper starts chaining again at the same vector | The fixture stopped at the preceding controller-access check. | Two DOS idle calls leave the probe count unchanged. A fresh 1605h probe verifies the route and allows shutdown and the lower handler to run. A zero INT 15h vector also fails the route check after invalidation. |

The WSL fast suite printed FAST OK. The resident-only trace runner
passed its controller cleanup and six close cases. The Windows
build-hid.cmd all run passed with Open Watcom, NASM and the pinned
platform, with 72 platform files checked.

## Wheel conversion during a temporary foreign IRQ 12 hook

The WSL host fixtures ran the resident core with the pinned ring writer
and modeled the loader's published route changing from clear to foreign
and back to clear. The temporary hook left the session guard clear.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| foreign-wheel-mail | Exit 1. The mailbox received the wheel delta and the keyboard queue was nonempty. | Exit 0. The mailbox received both wheel deltas. Both keyboard queues remained empty during the hook and on the first clear poll. A fresh notch queued the 12 expected D2h bytes. |
| foreign-wheel-bios | Exit 1. The four-byte BIOS packet carried the wheel delta and the keyboard queue was nonempty. | Exit 0. Four-byte BIOS packets carried both wheel deltas. Both keyboard queues remained empty during the hook and on the first clear poll. A fresh notch queued the same 12 D2h bytes. |

The WSL fast suite printed FAST OK. The existing platform-first,
platform-first-3byte and platform-after guard cases also passed in
separate host runs. The resident-only PS/2 trace runner, the Windows
Watcom/NASM all build and Git whitespace checks exited 0.

## INT 15h vector changes during a startup probe

The WSL resident route fixture ran enhanced startup with the pad live
and IRQ 12 clear. The wrapper chained the probe and returned its valid
signature after installing a bypassing replacement.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| The INT 15h offset changes during the probe | Exit 66. Ordinary shutdown read the modeled 8042 status port. | Exit 0. Startup refused the unverified route with zero 8042 reads or writes and no call to the lower handler. |
| The INT 15h segment changes during the probe | Exit 66 at the same status read check. | Exit 0 with the same refusal and zero controller access. |

Both cases kept the attempted address for idle throttling. Idle tried
the replacement once and left the route unverified. Once the
replacement started chaining, two idle calls left the probe count
unchanged. A clean 1605h probe verified the replacement, allowed
ordinary shutdown and called the lower handler once.

The WSL fast suite printed FAST OK. The resident-only PS/2 trace runner
passed its controller cleanup and six close cases. The Windows
Watcom/NASM all build checked 72 pinned platform files and exited 0.
Git whitespace checks exited 0.

## INT 15h vector changes between a clear poll and IRQ 12

The WSL resident fixture ran the extracted IRQ 12 entry, route
publication, controller drain and BIOS callback delivery with a modeled
pad notch and core. Each case verified an INT 15h address, ran a clear
poll and replaced the vector before raising IRQ 12.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| INT 15h offset changes after the poll | Exit 71. The callback received the notch, but the keyboard queue head advanced before the next poll. | Exit 0. The callback received the notch with zero queued or injected cursor bytes and no BIOS probe on IRQ 12. |
| INT 15h segment changes after the poll | Exit 71 at the same queue check. | Exit 0 with the same native delivery and zero cursor bytes or IRQ-time probes. |

In both cases, an idle probe of the bypassing wrapper failed and the
next IRQ delivered another native notch with zero cursor bytes. Idle
then verified a new chaining wrapper. That poll replayed no cursor
bytes. A fresh IRQ notch reached the callback and the modeled D2h
cursor byte drained. The core wheel fixtures passed for both native
consumers and checked the full 12-byte conversion.

The WSL fast suite printed FAST OK. The resident-only PS/2 trace runner
passed its controller cleanup and six close cases. The Windows
Watcom/NASM all build checked 72 pinned platform files and exited 0.
Git whitespace checks exited 0.


## Controller cleanup after ring-only hand-over

The WSL host fixture ran the DOS resident core and the shipping 8042
transaction code against a modeled controller. A live begin stalled
with a DOS keyboard scan saved. Each ring-only shutdown paused the
resident with zero port reads or writes.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| ring-only-veto-cleanup | Exit 1. A lower 1605h veto on a clear route returned without retrying the owed command byte when pad admission was disabled. | Exit 0. Resume retried the command-byte write, reopened the keyboard and queued the saved DOS scan. The pad stayed off. |
| ring-only-veto-foreign | Exit 0. An INT 33h owner blocked cleanup after a lower veto. | Exit 0. The veto and first poll performed zero port I/O while INT 33h was owned. After the owner left, polling reopened the keyboard and queued the saved scan with the pad off. |
| ring-only-exit-ccb | Exit 1. Reacquisition failed the check for the 07h command byte left by Windows. | Exit 0. Reacquisition started with a new controller transaction, kept 07h and queued no pre-Windows scan. |
| ring-only-exit-reopen | Exit 1. The old keyboard reopen remained armed after enhanced exit with INT 33h owned. | Exit 0. Resume retired the transaction with zero port I/O. After the owner left, polling acquired the pad from the 07h command byte and queued no pre-Windows scan. |

The WSL fast suite printed FAST OK. The resident-only PS/2 trace runner
passed its controller cleanup and six close cases. The Windows
Watcom/NASM all build checked 72 pinned platform files and exited 0.
Git whitespace checks exited 0.


## DOS keyboard replay across ring-only startup

The WSL host fixtures exercised the DOS core with the shipping 8042
transaction code and the extracted resident loader with modeled port I/O.
The controller fixture delivered Shift and Ctrl makes before startup.
A controller transaction captured the releases, with the Ctrl release
in the resident queue and the Shift release in the core spill queue.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| ring-only-veto-replay | Exit 1. The queues were empty at the end of shutdown. | Exit 0. Shutdown, veto and the first foreign-route poll performed no port I/O. After the hook cleared, the DOS consumer received the resident bytes followed by the spilled Shift release, in order. |
| ring-only-accept-replay | Exit 1. The queues were empty before the lower handler could decide. | Exit 0. The queues survived the pause. The loader's acceptance discard was modeled before enhanced exit. The core retired its spill in software and no pre-Windows bytes reached DOS after the route cleared. |
| Resident loader, lower veto | Exit 68. The lower handler found the resident queue already discarded. | Exit 0. The queue reached the lower handler intact, then replayed the two releases in order after the foreign IRQ 12 hook cleared. No controller port I/O occurred while the hook was present. |
| Resident loader, lower acceptance | Exit 69. The lower handler found the resident queue already discarded. | Exit 0. The lower handler saw the queue intact and the loader discarded it on acceptance with zero controller port I/O. |

The WSL fast suite printed FAST OK. The resident-only PS/2 trace runner
passed controller cleanup and its six close cases. The Windows
Watcom/NASM all build checked 72 pinned platform files and exited 0.
Git whitespace checks exited 0.


## Runtime latch, BIOS callback IRQ masking and ordinary startup replay

The WSL host fixtures ran the DOS core with the shipping 8042
transaction code and the extracted resident loader with modeled
controller and PIC ports. The loader modeled a pending IRQ 12 when
the BIOS callback enabled interrupts.

| Case | Without the fix | Updated worktree |
| --- | --- | --- |
| Runtime latch with a captured Ctrl release | Exit 1. The latch discarded the resident keyboard queue. | Exit 0. A Ctrl make reached DOS before the transaction captured its release in the spill queue. Two polls with the route latched preserved the resident scans and the spilled release without port I/O. |
| Callback STI with IRQ 12 pending and initially unmasked | Exit 74. IRQ 12 reached the previous BIOS handler during the callback. | Exit 0. IRQ 12 stayed masked through the callback and its original mask bit was restored. An unrelated PIC mask change survived. An initially masked IRQ 12 also stayed masked on return. |
| Ordinary 1605h and lower veto after replay budget | Exit 71. The lower handler saw the resident queue already discarded. | Exit 0. The budget expired with controller output pending. The lower veto kept both scans, which DOS replayed in order after the controller cleared. |
| Ordinary 1605h and lower acceptance after replay budget | Exit 72. The lower handler saw the resident queue already discarded. | Exit 0. The lower handler saw both scans intact. Acceptance discarded them in software with zero controller reads or writes after the lower handler took control. |

The WSL fast suite printed FAST OK. The resident-only PS/2 trace runner
passed controller cleanup and its six close cases. The Windows
Watcom/NASM all build checked 72 pinned platform files and exited 0.
Git whitespace checks exited 0.

## Slice 2 follow-up at platform pin f139a25

| Check | Environment | Reading |
| --- | --- | --- |
| INIT IRQ 12 chain | WSL, NASM loader fixture against 414c1862 and the updated source | The valid KB header case failed on 414c1862 and passed with the change, reaching the BIOS without the guard. The headerless and bad-signature platform hooks remained guarded. A forward-pointer loop failed the route check. |
| DOS resident routes | WSL host suites and resident-only controller traces | Plain DOS hook removal, guard latching, queue replay, wheel-to-key injection on the reachable route, and continued BIOS and mailbox delivery passed. |
| DOS resident build | Windows, Open Watcom 2 and NASM | build-hid.cmd all passed against the pinned headers and map checks. |
| Wheel setup | Single headless firmware reading with the rig's SeaBIOS | Native C205h BH=4 rejected initialization. The same BH=4 request succeeded with the W4 adapter installed. This firmware check did not load RDCHDRV. W4 proves RDCHDRV's four-byte callback contract through a test adapter when run. A production DOS mouse driver negotiating four-byte packets with a compatible BIOS is outside the rig's coverage. |
| Test machine A rig | Local dry run | L1, L1u, L2, L1s, L1us, L2s, L1f, L1g, W4 and WK passed preflight with the f139a25 pair. Its pinned source defines version word 0122h. No guest input-delivery reading was taken. |

## Effective capabilities and platform KB sharing at f139a25

| Check | Environment | Reading |
| --- | --- | --- |
| Effective capability words | GCC-compatible C compiler and NASM in WSL, Open Watcom 2 and NASM on Windows | C and assembly matched VxD/386 words 80000012h/80000013h for prefix-only and 80000032h/80000033h with the suffix enabled. Adding INPUT to the assembly VxD expression fails the effective-capability check, which rejects 80000013h for the prefix-only VxD word. |
| Resident platform KB sharing | WSL, extracted RDCHDRV and pinned platform winstor.asm with modeled vectors and 8042 ports, linked to the DOS resident core | Both load orders published route 1 at the INIT handoff before the first poll. The platform-last case also passed with its runtime KB header at F000h. All three cases delivered three Up and three Down make/break sequences through pointer_deliver and blocked further key writes after an INT 15h vector change. |
| INIT and runtime route mutations | WSL, same resident fixture | Removing INIT sharing acceptance or letting the INIT walk follow a KB-looking BIOS endpoint failed platform-first (exit 72). Blocking the runtime KB edge failed platform-last (exit 73). Publishing zero or AUX_ROUTE_UNVERIFIED failed all three cases at the pre-poll route check (exit 77). |
| L1f boot guard | Simulated COM1 transcripts | L1f and L1g now reject a guard before or after installation and accept a clean log with one installation marker. Post-install ring delivery and route recovery checks remain in the runner. |
| Host suites and build | WSL and Windows | The WSL fast suite printed FAST OK. The baseline and route mutation runs reported the expected results. The resident-only trace runner, DOS build-hid.cmd all with the 94-file platform pin check, and Git whitespace check passed. In the earlier capability check, both VxD host steps passed, including 120 checks in the Windows winfix step. |
| Rig preflight | Local dry run after staging the DOS binaries and probes | L1, L1u, L2, L1s, L1us, L2s, L1f, L1g, W4 and WK passed. W4 covers RDCHDRV's four-byte callback contract through a test adapter. A production DOS mouse driver negotiating four-byte packets with a compatible BIOS is outside the rig's coverage. No guest workload ran. |

## Guest pad motion before reset-window decoding

The DOS pad readings below used this driver and platform pair.

| Binary | SHA-256 |
| --- | --- |
| RDCHDRV.SYS | `7d787439948fa2ac0d53eec0d1d67b3e5582c046b3f07e1aa3a6907bce8eff6b` |
| RDCHCORE.BIN | `e39f9884c7ffbe19c5b8a1c5417b9c67307e7002369422ab8d3f432da78bbd10` |
| PLATDRV.SYS | `afc64f90d385cbe21b149240fdd32d1a4342cd8c015ad4f588a1f1a6bfc0b3f0` |
| PLATCORE.BIN | `907f6000d363a830f213089b8096fcdd882829089f5d0e8b5f6b83d39540812c` |

| Check | Environment | Reading |
| --- | --- | --- |
| DOS pad motion | Single emulator reading per leg on test machine A, pinned platform f139a25 | L1, L1u and L2 reached BIOS route PASS and Wheel API PASS, then reported pad motion FAIL. L1f, L1g, L1s, L1us, L2s, W4 and WK passed. L1g exercised pad motion after removal of its foreign hook and skipped the INT 33h reset used by L1. |
| SynPad mode | Same L1 emulator reading, QEMU device trace | RDCHDRV enabled absolute streaming during boot. A later reset cleared absolute mode and RDCHDRV enabled it again. The trace did not timestamp the injected frames or include IRQ, data-read or callback evidence. |
| Host and staging checks | WSL and Windows | The paired KB-sharing fixtures passed in the fast suite. That fixture publishes the route and injects decoded wheel events. The resident-only trace runner and DOS build passed. The diagnostic rig passed all ten DOS preflights. No new guest workload ran. |

### Diagnostic guest round and motion timing

| Check | Environment | Reading |
| --- | --- | --- |
| L1 reset and input | Single MS-DOS 6.22 emulator reading on test machine A with the pair above | QEMU enabled absolute mode C5 at 3509 virtual ms. BIOS reset at 3827 ms cleared the absolute bit. The probe's INT 33h reset raised the resident C2h count from 9 to 12. All five motion-stage input markers still recorded one mode write. The next pad setup disabled streaming at 4437 ms and restored C5/F4 at 4953/4955 ms. The gesture ran before absolute streaming resumed. |
| L1 reads and delivery | Same reading, QEMU PIC and PS/2 traces and MOUSECHK | IRQ 12 still headed to RDCHDRV. Three read and EOI sequences occurred during relative streaming after the final BIOS F4. There were no IRQ 12 deliveries during reprogramming. After the restore F4 the trace records 408 more reads through IRQ 12. Each captured read had a slave and master EOI. The 411 IRQ reads match the raw queue advance to 27 modulo 64. The latest bytes form an absolute release frame. The BIOS packet queue stayed at 0/0 and INT 33h position did not change. The QEMU read trace omits byte values. |
| L1g comparison | Single MS-DOS 6.22 emulator reading on test machine A with RDCHDRV alone | During the foreign hook stage, route 0 and raw queue 0/0 show that the BIOS path handled the relative motion. After hook removal the model restored C5/F4 at 7270/7273 ms. Every owned-stage motion input recorded two mode writes. The raw queue advanced to 28/28, the BIOS packet queue advanced to 3/3, and three IRQ 12 mask and restore pairs during motion match the callback path. CuteMouse reported motion through INT 33h. |
| L1u and L2 | Single emulator reading per leg on test machine A, runner logs | Both reported the same one-write injection window and motion failure. Detailed IRQ and queue traces were supplied for L1 and L1g. |
| Revised rig | Offline replay of the two QEMU traces and ten local DOS preflights | On paired SynPad legs, READY begins INT 33h observation. The runner waits for the post-reset absolute F4 before sending the same gesture and requiring the same verdict. Replay rejects the boot enable, relative enable and a mode write without its F4. All ten dry runs passed. The revised timing awaits a guest reading. |
| Resident checks | WSL and Windows | The fast suite printed FAST OK. The resident-only trace checks passed. DOS build-hid.cmd all passed the 94-file platform pin check and reproduced the guest driver hashes. Git whitespace checks exited 0. |

## DOS BIOS reset-window recovery

| Check | Environment | Reading |
| --- | --- | --- |
| Relative reports after BIOS reset | WSL DOS core fixture | A three-byte report reached the BIOS callback queue with the expected signed X and Y. A second case checked mailbox motion and buttons with overflow on X. |
| Recovery before the regular poll | WSL DOS core fixture | The BIOS return timestamp started the 150 ms interval. Recovery began on a safe service before the next scheduled poll. While C2h was active or the route was foreign, the fixture saw zero controller reads and writes. |
| Absolute F4 and reset resynchronization | WSL DOS core fixture | A relative report pending at controller setup was delivered. A byte arriving at the absolute F4 acknowledgement reached the absolute decoder before stream-enable returned. Reset during a partial absolute report started fresh relative framing. The four reset-window regressions fail without the fix. |
| IRQ 12 edge cases | WSL resident loader fixture | A KB sharing chain without an admitted platform hop refused INIT, even with a BIOS terminal. A headerless handler at F000h passed as BIOS, which also covers a handler installed in an upper-memory block there. The new loader refused a revision 4 core. |
| BH=4 callback stack | WSL resident assembly fixture, IBM Personal System/2 and Personal Computer BIOS Interface Technical Reference, Pointing Device BIOS Interface | After accepted C205h BH=4, the far call placed Z=000Dh, Y=00F7h, X=00F9h and status=0029h immediately above the return address, in that order from the top of the stack. The caller removed four argument words. A reading on a native BH=4 BIOS on a bench machine is owed. |
| Builds and host checks | WSL and Windows | The fast suite and resident-only trace checks passed. The Windows DOS HID build passed the 94-file platform pin check and the loader and core passed the linked-header fixture. Git whitespace checks passed. |
| Reset-window guest rig | Offline trace fixture and local dry runs | L1, L1u and L2 retained the post-reset absolute F4 wait. L1r additionally requires an INT 33h motion verdict for input sent while the trace shows relative streaming and a second motion verdict after absolute F4. The offline fixture accepted the relative gate, rejected an intervening F5, and checked the absolute gate. All eleven DOS legs passed preflight in both rig copies. Guest motion with these binaries remains pending. |

Staged driver and platform pair for these preflights.

| Binary | SHA-256 |
| --- | --- |
| RDCHDRV.SYS | `220f37d661e5d487339ef358eba56519c3c8d7117594a33575a300d6c0378857` |
| RDCHCORE.BIN | `afaa4c5bc6ec67f81eefc4708209a26c0f60d8f889320ec23550e3513d174c48` |
| PLATDRV.SYS | `afc64f90d385cbe21b149240fdd32d1a4342cd8c015ad4f588a1f1a6bfc0b3f0` |
| PLATCORE.BIN | `907f6000d363a830f213089b8096fcdd882829089f5d0e8b5f6b83d39540812c` |

### Reset-window controller, FIFO and observation checks

| Check | Environment | Reading |
| --- | --- | --- |
| First F5 | WSL resident core and shipping 8042 helper with modeled controller output | A report started before the command write. Its X byte arrived after the write as FAh, FEh or FCh. Each case failed without the fix. With the fix, DOS delivered the complete held-button report, consumed the genuine F5 ACK and consumed a separate ACK for the following F6. |
| Full raw FIFO | WSL extracted IRQ 12 and C2h return paths linked to the resident core | After a partial relative frame at a reset and a dropped byte in the new generation, the next complete release reached both the BIOS callback and the mailbox with zero motion. Both output cases failed without the fix. |
| Reset generation | Same WSL resident fixture | One drain contained relative reports from both sides of a second BIOS reset, with an interrupted report at the boundary. The expected motion crossed that drain. Using the latest reset generation for every byte failed the mixed drain and both FIFO loss cases. |
| Absolute F4 and pad level | WSL shipping 8042 helper, Synaptics decoder and DOS gesture engine | A ring button and a relative pad button stayed held at F4. A partial absolute frame left both levels intact. A complete held report kept the drag, and a later release cleared only the pad bit. An already-up first report with no contact or motion also cleared only the pad bit. A failed restore cleared the pad level with the keyboard close still owed. |
| Enhanced startup during the relative window | WSL resident loader with modeled lower handler and controller ports | The C2h and IRQ paths delivered a held button before 1605h. The lower acceptance retired the pending scans after the replay budget, and the lower veto kept both scans for ordered replay. |
| L1r motion observation | Offline serial and QEMU trace replay in both rig copies | The runner accepted the guest observation in the original relative F4 interval. It rejected an observation after F5, after absolute F4, and after a different enable at the same virtual timestamp. The old injection-only check accepted delayed observation. |
| Host and build checks | WSL and Windows | The fast suite, resident-only traces, DOS build and linked-header checks passed. The new loader refused revision 5. The 3.x and 9x Windows helper builds and both VxD host steps passed. The 9x VxD build stopped at the source inventory seal check after compiling. The isolated VxD link, map, fixup and DDB checks passed. |
| Paired rig preflights | Windows, local dry runs with the staged pair below | L1, L1r, L1f, L1g, L1u, L2, L1s, L1us, L2s, W4 and WK passed in both copies. Guest execution with these binaries remains pending. |

| Binary | SHA-256 |
| --- | --- |
| RDCHDRV.SYS | `1c02a48bd6d90687a53f62d4fd2f3c7df19add4d035f2b463a4770066d5b2bea` |
| RDCHCORE.BIN | `343f7e851b1955ebfebc14bdbbfd1f919caaf580e91abe7a701e2cd9c113cefd` |
| PLATDRV.SYS | `afc64f90d385cbe21b149240fdd32d1a4342cd8c015ad4f588a1f1a6bfc0b3f0` |
| PLATCORE.BIN | `907f6000d363a830f213089b8096fcdd882829089f5d0e8b5f6b83d39540812c` |

### Absolute FIFO recovery and truncated disable replies

Run the ownership cases above or run
`sh src/core/ps2/test/trace/run-trace.sh --resident-only` with the pinned
`PLATFORMDIR` to repeat the absolute-loss and reset-window cases. The
resident trace runner also runs the split absolute F5 cases.

| Check | Environment | Reading |
| --- | --- | --- |
| `absolute-loss-single`, `absolute-loss-repeat`, `absolute-loss-mid`, `absolute-loss-held` | WSL resident core with a modeled full IRQ 12 FIFO, pad and controller | A single overflow, repeated overflow, loss mid-report and loss while held each stalled on the original core. The updated core signaled loss and retired the pad's level while keeping the ring button held. It deferred setup with a foreign route, recovered at absolute F4 with no BIOS reset and delivered the next complete modeled report with the expected motion. The existing extracted IRQ 12 cases still checked the relative loss producer and delivery on both routes. |
| `window-relative`, `window-mailbox`, `window-fast`, `window-switch`, `window-partial`, `window-hold` | WSL resident core with modeled controller and BIOS reset | These ownership cases cover relative delivery on the BIOS and mailbox routes, service before the regular poll, the switch at absolute F4, partial report retirement and the held-button boundary. |
| Split absolute F5 (`rdchpad l` and `rdchpad g`) | WSL shipping controller helper and Synaptics decoder with modeled AUX replies | During recovery from FIFO loss or repeated bad frames, an absolute report's last byte (index 5) was FAh and arrived after the first F5 write. Both cases fell back without the drain. With the drain, Synaptics detection and absolute F4 succeeded with no spurious mailbox event. |
| DualPoint carry | WSL shipping controller helper, Synaptics decoder and DOS gesture engine | A stick release as the first complete absolute report cleared the provisional level with no pad contact or motion. Without the fix the level stayed down. A pad press confirmed by an absolute pad report stayed down across a stick release and cleared on its own pad release. |
| Truncated relative report at F5 | WSL shipping controller helper and modeled AUX replies | An immediate F5 ACK after one or two report bytes failed without the fix. The updated helper discarded the partial report with zero motion or button output, retried F5 once and read a separate F6 ACK. The complete split reports with FAh, FEh and FCh payloads still reached the mailbox. |
| Resident image and host checks | WSL and Windows | The fast suite and resident-only traces passed. DOS build-hid.cmd all passed the 94-file platform pin check. The linked loader and core checks passed, and RH7D refused a revision 5 core. |
| Other Windows images and host checks | Windows and WSL | The DOS platform build, Windows 3.x VxD and Windows helpers, and both VxD host suites passed. The Windows 95/98/Me build compiled and passed the object log check, then stopped at stale keyboard source seals for the three changed driver sources. Linking the fresh objects in an isolated folder passed map, fixup and DDB checks. |
| Paired rig preflights | Windows, local dry runs | L1, L1r, L1f, L1g, L1u, L2, L1s, L1us, L2s, W4 and WK passed in both copies. The staged manifests matched. Live L1r and native BH=4 readings are still owed. |

| Staged binary | SHA-256 |
| --- | --- |
| RDCHDRV.SYS | `1c02a48bd6d90687a53f62d4fd2f3c7df19add4d035f2b463a4770066d5b2bea` |
| RDCHCORE.BIN | `dece4866fbfe8aa19d6b21b0fcb55d6f2069425ea5c0277935c25777ccb90180` |
| PLATDRV.SYS | `afc64f90d385cbe21b149240fdd32d1a4342cd8c015ad4f588a1f1a6bfc0b3f0` |
| PLATCORE.BIN | `907f6000d363a830f213089b8096fcdd882829089f5d0e8b5f6b83d39540812c` |

### L1r cursor position after the reset-window swipe

| Check | Environment | Reading |
| --- | --- | --- |
| Post-F4 delivery | Single MS-DOS 6.22 emulator reading per leg on test machine A with the staged pair below | L1r observed INT 33h motion after the relative F4 at 4234 virtual ms. Absolute F4 followed at 4949 ms and all five motion inputs followed that enable. The raw queue drained and the BIOS packet queue advanced from 1/1 to 4/4. The last BIOS packet was 08 1A 00. L1 without the relative swipe advanced from 0/0 to 3/3 and passed its position check. |
| Cursor clipping | Local headless MS-DOS 6.22 emulator replay with the same resident and platform binaries and a diagnostic MOUSECHK | The relative swipe moved X from 320 to the text-mode right limit at 632. The absolute swipe left X at 632 while INT 33h function 0Bh reported 258 horizontal mickeys. The position-only checkpoint failed even though CuteMouse received the motion. |
| Corrected observer | Local headless MS-DOS 6.22 emulator replay with the same resident and platform binaries | The staged MOUSECHK recenters after the relative verdict and before taking the absolute checkpoint baseline. L1r passed the in-window observation, post-F4 motion, and the remaining pointer and ring checks. |

The comparison on test machine A and the local replay used these staged binaries.

| Staged binary | SHA-256 |
| --- | --- |
| RDCHDRV.SYS | `1c02a48bd6d90687a53f62d4fd2f3c7df19add4d035f2b463a4770066d5b2bea` |
| RDCHCORE.BIN | `a3e12f528fa06d911debe5f3f52a7eb5818be94c0c432ca24c78e898813b4fd2` |
| PLATDRV.SYS | `afc64f90d385cbe21b149240fdd32d1a4342cd8c015ad4f588a1f1a6bfc0b3f0` |
| PLATCORE.BIN | `907f6000d363a830f213089b8096fcdd882829089f5d0e8b5f6b83d39540812c` |

Corrected MOUSECHK.EXE SHA-256
`a516e42fe5f302093c1a2a95bce4b054ec5a4e23a8b5c9d0df38d9f7c3ea12fb`.
