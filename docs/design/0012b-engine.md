# 0012b Touchpad gesture engine

Supplement of record [0012-common-core.md](0012-common-core.md): line-by-line comparison of the two copies of the touchpad gesture engine;
source keys below; line numbers are of the tree at the base commit.

Record 0001 section 20 puts OS-independent code in
src/core and keeps the DOS, VxD, NT and WDM driver entry points in their
platform directories. Compare the existing engines and retain their tested
behavior through the move. Any recommended setting default or behavior
change below is for maintainer decision.

## Source keys

| Key | Source |
|---|---|
| `D` | `src/core/engine/dos9x/ptp.c` |
| `N` | `src/core/engine/nt/ptp.c` |
| `H` | `src/core/engine/nt/ptp.h` |
| `HP` | `src/core/hid/nt/hidparse.c` |
| `DI` | `src/core/i2chid/dos9x/i2c.c` |
| `NI` | `src/core/i2chid/nt/i2chid.c` |
| `DP` | `src/core/ps2/dos9x/ps2tp.c` |
| `T` | `src/core/engine/nt/test/tptp.c` |
| `P` | `src/core/touch/test/host/tparity.c` |

### Abbreviated file paths

| Key | Source |
|---|---|
| `platdos.c` | `src/dos/platdos.c` |
| `ps2test.c` | `src/core/ps2/dos9x/test/ps2test.c` |
| `smbtest.c` | `src/core/smbus/dos9x/test/smbtest.c` |
| `src/nt/test/inputops.c` | `src/nt/test/tinputops.c` |
| `test/modtest.py` | `src/vxd/test/modtest.py` |
| `thidin.c` | `src/core/hid/nt/test/thidin.c` |
| `tps2pad.c` | `src/core/ps2/nt/test/tps2pad.c` |
| `twcore.h` | `src/core/touch/core/twcore.h` |

## Function map

The range includes the body. A dash marks a missing counterpart.

| DOS/9x | NT or its HID helper | Correspondence |
| --- | --- | --- |
| bits (D:92-103) | HidGetField and GetBits (HP:703-716,600-614) | Extract little-endian HID bits and sign extend. |
| putbits (D:105-114) | PtpModeReport inline loop (N:162-178) | DOS helper also writes selective reporting fields. |
| phys_um (D:126-145) | Distance (N:342-348), geometry substitute only | NT assumes pad size and has no HID physical-unit parser here. |
| parse (D:147-315) | PtpParse, PtpItem, HidWalk, SetField (HP:474-500,417-472,77-220,222-233) | Descriptor walk and field layout. |
| ptp_is_touchpad (D:319-325) | PtpParse via collection check (HP:438-440,474-500) | DOS signature prefilter versus parsed identification. |
| ptp_new (D:327-341) | PtpInit, PtpInitHid (N:119-140) | HID state creation. NT caller parses and owns storage. |
| ptp_set_sink (D:343-347) | PtpInitPad callback binding and Emit fallback (N:142-158,201-209) | NT HID uses a handle instead of a generic setter. |
| ptp_free (D:349-352) | -- | NT platform owns lifetime. WDM has a Ctrl release operation. |
| ptp_feature (D:356-370) | PtpModeReport (N:162-178) | Input Mode shared. Selective Reporting DOS only. |
| to_um (D:374-377) | Distance, Travel (N:342-356) | Physical normalization versus normalized distance and logical travel. |
| cur_buttons (D:379-382), emit (D:384-390) | Emit (N:201-209) | Merge held state and deliver relative events. |
| ptp_physical_buttons (D:392-395) | -- | NT stores physical and interpreted press separately. |
| ptp_relative (D:398-404) | PtpRelative (N:750-761) | Relative pass-through on a shared port. |
| ptp_cancel_tap (D:406-411) | -- | NT clears TapPossible at the relevant internal sites. |
| ptp_release_buttons (D:413-419) | -- | PtpReleaseCtrl releases only a synthetic modifier. |
| frame (D:421-570) | Frame (N:463-747) | Gesture state machine and output. |
| ptp_input (D:574-611) | PtpReport, ReportCoordinate (N:801-860,790-799) | HID report and hybrid assembly. |
| ptp_tick (D:614-629) | PtpTick (N:863-874) | Timed release. |
| ptp_new_abs (D:635-659) | PtpInitPad (N:142-158) | Decoded-contact state initialization. |
| ptp_set_buttons (D:663-666) | PtpInitPad flags, PtpInitHid PadType (N:135-158) | Separate versus interpreted button policy. |
| ptp_contacts (D:671-685) | PtpFrame (N:764-788) | Complete decoded frame, including lift. |
| -- | Settings (N:63-100) | Init-time configuration. |
| -- | Magnitude, AxisSpan, EngineRange (N:102-117) | Bounded range and distance primitives. |
| -- | Slot (N:180-199) | Persistent ID lookup and allocation. |
| -- | ScaleWithRemainder, Scale (N:214-251,253-256) | Overflow-safe quotient and remainder. |
| frame inline (D:451-459,517-538) | InButtons, PadClick (N:259-282) | Button zone and press mapping. |
| -- | ChildPinchReady, ReadyPinchRoute, CtrlKey, PtpReleaseCtrl, PinchTimeout (N:289-339) | NT WDM route, modifier and timeout. |
| frame inline mean (D:430-439,479-480,506-515) | Middle (N:358-362) | Mean of deltas versus delta of centroids. |
| -- | SwipeCentre (N:364-375) | Exact signed three-point mean. |
| frame inline scale (D:488-495) | PointerGain, PointerAxis (N:378-387,389-421) | NT gain and signed fractional carry. |
| frame inline detents (D:506-515) | Accumulate, Detents (N:424-434,438-460) | NT decision buffer and bounded detents. |
| -- | PtpBusy (N:876-879) | Tap-pending query. |

## Differences and decisions

Rows describe code as it stands. TAKE-DOS and TAKE-NT identify semantics
to carry into the common implementation for that row. HOOK names the
adapter boundary. FIX-BOTH defines behavior to specify and test before
changing either engine.

| ID | Difference and source | Classification | Why | Decision |
| --- | --- | --- | --- | --- |
| D-PTP-01 | D:18-20,90,327-352,635-659 has six shared static instances, first free slot, NULL on exhaustion or parse failure, free clears only used. N:119-158,H:29-30,65-98 zeros caller storage and copies layout; NI:265-288 allocates separately and frees after setup failure. WDM init can release prior Ctrl before zeroing, so first state must be zeroed (H:111). | PLATFORM NEED | Resident memory limits and NT object ownership differ. | HOOK state ownership in adapter, caller-owned core, keep bounded resident pool. |
| D-PTP-02 | D:319-340 needs literal bytes 05 0D 09 05 anywhere as a prefilter, then any valid slot. HP:157-176,438-489 identifies a top-level Application Touch Pad through decoded usages (can use a range start for collection usage), and requires slot zero X/Y/Tip. D:220-230 recognizes an Application at any depth and only its first instance. | DRIFT | Signature can both miss alternate encoding and match incidental bytes. | FIX-BOTH structural pad discovery with explicit collection and report identity. |
| D-PTP-03 | D:161-218,231-250 tracks 16 local usages, 16 IDs including zero, four global pushes; captures physical fields, omits report ID on push/pop, accounts Input/Feature only, aliases exhausted IDs to slot zero. HP:15-17,77-220 tracks 32 usages, same ID and push caps, includes ID in pushed globals, omits physical fields, counts Output independently, aliases excess IDs to last slot. Both skip long items and can finish on a truncated short item. D creates an out-of-range pointer on an overlong long item; NT advances an index. D gives explicit usages precedence, repeating the last, and otherwise handles a range with nonzero minimum and optional maximum; NT gives a complete range precedence and clamps at its maximum, otherwise repeats the last explicit usage (HP:63-75). | DRIFT | Same descriptor grammar with independent limits and bookkeeping. | FIX-BOTH bounded portable HID walker, keep ID and physical globals, independently count each report kind, reject exhausted or truncated layouts. |
| D-PTP-04 | D:220-267 counts Finger usage collections regardless of type while inside pad; slot persists after end and excess finger collections can overwrite final slot. Picks first Input even if constant/unrelated, assigns later fields over earlier ones. HP:157-176,417-471 indexes Logical collections by ordinal, ignores constant/non-variable input and takes first recognized report and first field occurrence. Application tracking is top-level, and later same-ID pad collections can contribute. D:303-305 needs contiguous X/Y/Tip and parses 10 slots; NT exposes up to five descriptor slots (src/nt/usbinput.h:129), accepts holes after slot 0 and Report skips invalid X/Tip but permits absent Y (N:838-855). | DRIFT | Descriptor capacity and association affect which contacts and buttons arrive. | FIX-BOTH support ten validated slots with explicit Finger and proven alternate collection encodings, reject ambiguous layouts. |
| D-PTP-05 | D:245-250 uses signed 16-bit offsets with -1 sentinel, U8 size and signed accumulator; bits truncates extraction at 32 and takes available partial low bits (D:92-103). HP:209-212,222-233,600-614,703-716 uses unsigned 16-bit offsets, valid flag, limits walked field size to 1..32 and returns zero for an incomplete field. NT clamps decoded X/Y when Min < Max (N:790-799); D takes raw coordinates (D:604-605). Neither entry validates a whole PTP payload against a complete layout first. | FIX-IN-ONE | NT field checks and clamps prevent partial-field movement, but a missing field can still look like zero, lift or unconfident. | FIX-BOTH checked bit offsets and sizes, validate required data before state mutation, clamp valid declared bounds. |
| D-PTP-06 | D:251-262,298-301,356-370 takes first non-constant mode 0x52, surface 0x57, button 0x58; the latter two share one selid overwritten by the last discovered field. N:162-178,HP:423-436,491-500 uses variable data for mode, no select report, finds Pad Type 0x59 within pad with optional button metadata. D accepts any nonzero which as select; missing field or len > max returns 0. NT returns 0 on absent mode, zero data bytes, or insufficient capacity. Neither builder independently checks complete field offsets against output bytes. | FIX-IN-ONE | These are distinct device features, and DOS can write a field into the wrong report when the IDs differ. | FIX-BOTH descriptor-driven feature writer grouping by ID and checking lengths, keep mode, selective reporting and Pad Type. |
| D-PTP-07 | D:356-370 and N:162-178 both produce ID then zeroed payload with LSB-first mode value 3 (bits off and off+1 when field wide enough); DOS optionally sends surface=1 and button=1, DOS writer scans up to 32 bits and NT up to 8. DI:681-696 sends mode then select with 16-byte scratch, continues if feature absent, aborts failed transfer in package/owner paths and otherwise can continue. NI:262-289 requires mode and TouchpadGestures enabled; activates only on SET success, propagates NOT_READY and otherwise falls back. | FIX-IN-ONE | Enabling selectively disabled surfaces is only implemented in DOS and NT checks mode activation more consistently. | FIX-BOTH explicit activation result and fallback, preserve selective-report enable on applicable devices. |
| D-PTP-08 | DI:199-218,685-693 vs NI:100-149,262-272. SET bytes are cmd LE16, 30 OR min(ID,15), 03, optional extended ID if >=15, data LE16, length LE16 including its two bytes, then report. For nonzero ID the report is ID + payload on both. For ID zero DOS omits the prefix and NT transmits 00. NT alone GETs Pad Type with the same header opcode 02, through data register, and validates returned length and optional ID before extracting, default 0 on error; type 2 makes button 1 direct (N:135-140,815-821). | FIX-IN-ONE | Bus serialization has drifted for unnumbered output; hardware distinguishes separate buttons. | FIX-BOTH ID-free payload API with explicit numbering and transport tests; keep Pad Type query. |
| D-PTP-09 | D:577-593 checks nonzero repid only, positive count restarts, absent count uses -1 and processes every packet, zero count with no pending frame is discarded before buttons (including all-up and button-only). N:801-837 checks UsesIds, starts on nonzero, absent count uses NFingers, zero count with no pending frame clears Down and runs Frame. DOS ORs buttons across pending reports; NT replaces buttons from each packet. | FIX-IN-ONE | Dropping an idle zero can leave DOS contact or button down; continuation button semantics require an explicit rule. | FIX-BOTH emit true empty frames and distinguish missing starts from idle zero with documented button semantics. |
| D-PTP-10 | D:589-610 starts with empty current list, counts all slots up to announced count, keeps up to ten active tip/conf entries (including duplicate IDs), drops partial frame on a new start. N:823-859 counts only X/Tip-valid slots, updates persistent Down state by ULONG ID and processes even a dropped slot as Seen. It does not clear unmentioned Down bits on restart/completion, so unmentioned contacts can survive and old IDs can exhaust slots until lifted or an empty frame. | DRIFT | Explicit lift and snapshot replacement differ, including missing packets, duplicate IDs and count beyond capacity. | FIX-BOTH hybrid accumulator with separate committed and pending state, explicit frame/lift semantics and bounded recovery. |
| D-PTP-11 | D:601-606 rejects no tip or zero Confidence before appending (missing Confidence defaults true); N:840-855 sets Down false after finding/allocating slot, so a palm consumes capacity during assembly and can clear an earlier same-ID sample. D:676-680 and N:778-785 assume decoded contacts already accepted. Neither has an engine size/pressure palm threshold. | DRIFT | Both intend confidence rejection with different slot lifetime, and non-HID palm policy belongs at the decoder seam. | FIX-BOTH filter before delivery, define rejected ID handling and leave size/pressure policy to explicit decoder input. |
| D-PTP-12 | D:39-42,635-685 and src/dos/core/usb.h:24-31 use U8 IDs, signed 32-bit X/Y, Y down; xmin/ymin only affect spans, so button zones assume zero-based input. NT N:142-158,259-274,764-788,H:9-25,46-57 uses 32-bit IDs, signed extrema, preserves origin for zones. DOS NULL frame state is ignored, caps only upper n (negative survives); NT unsigned n truncates at ten, duplicates overwrite, a full old slot set can drop new IDs before cleanup. NT defines SEMIMT but engine never branches on it; both can receive repeated positions under distinct IDs. | DRIFT | Decoders have different tracking/range information, not an OS requirement. | FIX-BOTH one complete-frame contract with wide IDs, signed axes, validated count and deterministic replacements. |
| D-PTP-13 | D:126-145,276-313,645-654 reads HID physical min/max, exponent low signed nibble, cm 0011 x10000 um or inch 0013 x25400 um, multiplies/divides by powers of ten, accepts X 20000..400000 um and Y 15000..300000 um, defaults 100000/60000 um. Non-HID caller may supply dimensions. Invalid logical spans default 1000. N:102-117,127-132,152-157,342-348 ignores physical fields, uses full unsigned span for selected scaling and caps signed range to LONG_MAX; invalid spans become 1. Pinch models 1000/600 tenths of mm. | FIX-IN-ONE | DOS preserves usable physical geometry. NT preserves wide signed endpoints. | FIX-BOTH checked geometry with fallback, retain physical measurements and full-width arithmetic. |
| D-PTP-14 | D:421-426,502-503,547-553,583-587,614-629 uses host ms for release and scan ms for HID tap duration when available. Scan is 16-bit modulo subtraction in 100-us units, each sample divides by ten (discarding fractions); first/nonzero or absent-count packet advances devms; zero-count packets update lastscan only. The >1000-ms substitution of 10 ms is reachable. N:764-787,801-805,863-872 uses OsTimeMs for completed frames and expiry, samples per report, no scan time. | FIX-IN-ONE | Reports can arrive in bursts, and wall-clock deadlines still have to release during silence. | FIX-BOTH distinct observed frame time and host expiry time, with explicit scan units, remainder and discontinuity handling. |
| D-PTP-15 | D:21-27,421-570,635-659 has fixed tap, drag, physical pointer and traditional scroll, no configuration reads. N:63-100 uses OsGetConfig for Tap=1, TapTime=250 clamped 80..1000, Scroll=2, Speed and ScrollSpeed=100 (outside 10..1000 -> 100), Accel=1, Swipe=1, TapDrag=1, EdgeScroll=2 (auto only ONEFINGER); RdcGetConfig for DragLock=0 and Pinch=0 (src/include/rdchset.tsv). Several modes/booleans are cast to UCHAR, not individually validated here. | FIX-IN-ONE | Features and policy vary by configuration, not platform arithmetic. | HOOK read_pad_config in adapters; copy validated settings and geometry into state. |
| D-PTP-16 | D:430-459,488-495 follows fastest matched contact by raw Manhattan delta, even matching across count changes; pointer for one or >=2 with current/held button or drag. Also points with two matched contacts if one is in bottom sixth and its delta <= xrange/200 without a button. N:491-501,507-519,550-570 follows same ID across two single-motion-contact frames, suppresses a button-zone pressing finger until >RangeX/50 raw travel, filters held-zone fingers if an outside finger remains. Can still scroll with two motion contacts during a physical press (N:572). | DRIFT | Different thumb rejection and press-to-drag arbitration. | FIX-BOTH preserve stationary-thumb pointer and stable pressed-finger selection with tests for separate buttons and 1/2/3 transitions. |
| D-PTP-17 | D:306-313,469-495,651-654 uses 8 counts/mm independently per axis, scale truncated to whole-pad counts, signed remainder, resets at new touch only. N:378-421,559-570 uses both axes over width with factor 16*Speed (1600 across width at 100); combined gain v from fractional scaled axes, 70+10v below 3, 100+4(v-3) up to 32 then 220; per-axis gain truncates in two /10 stages and motion caps at 32767, signed borrow/carry retained; resets on invalid pointer continuity and tap jitter. | DRIFT | Both produce relative motion but matching speed, aspect and acceleration need deliberate policy. | FIX-BOTH one checked scaler with a settings-driven gain and geometry; freeze both current traces first. |
| D-PTP-18 | D:23-26,479-487,539-555 taps at elapsed <300 ms and max net matched centroid travel <3000 um (to_um truncates to 10 um); N:647-709 uses elapsed <=TapMs, max first selected contact Manhattan travel <RangeX/30, suppresses single-finger jitter while eligible and discards its remainder. Both map max count 1/2/3+ to 1/2/4. Changes in ID/order or opposing finger motion can leave DOS eligible where NT disqualifies, or jump NT's first-contact baseline. | DRIFT | Same tap intent, different metric, boundary and jitter. | FIX-BOTH stable per-ID tap travel, explicit time/travel boundaries and tap jitter suppression. |
| D-PTP-19 | D:460-475,539-559 converts held left to drag on a new one-finger touch, ends held left if the new touch begins multi-finger, but a second finger joining a drag does not cancel it; qualifying multi-finger drag lift can still emit a second left. N:520-533,663-699 expires first, enters when TapDrag enabled, cancels at two fingers, requires TapMax==1 and !DragMoved for second click. NT tracks movement >=RangeX/30 and retains it across lock resumption. D does not test the deadline on frame entry. | DRIFT | Drag ownership and continuation must be independent of scheduler latency and finger transitions. | TAKE-NT. |
| D-PTP-20 | D:547-559,614-629 holds a left tap 300 ms, other clicks/second click/swipe 50 ms, always releases drag on lift, reserves zero deadline and increments if addition wraps to zero. N:48-50,520-524,642-643,666-699,863-879 uses TapMs for left tap/lock, 40 ms otherwise, separate nonzero button flag, moving drag lock sustains a left until expiration, resumed drag or a quick release tap. | FIX-IN-ONE | Drag lock exists only on NT; widths and boundaries affect emitted timing. | TAKE-NT with agreed settings defaults and compatibility traces. |
| D-PTP-21 | D:478-480,506-515 uses average of matched displacement for first two contacts, can scroll with one matching ID, clears on count change but can accumulate on transition frame. Step from dimensions: nx/ny=floor(um*16/2500), denominator signed span*16. Traditional vertical negative for down, pan positive right. N:468-472,572-625 uses delta of two-point centroid when previous motion count was 2 and same route, no ID continuity requirement; step max(1,floor(Y span*100/(24*ScrollSpeed))) for both axes, mode 2 same signs as DOS, mode 1 reverses both, mode 0 disables two-finger scroll. Bounded detents +/-273 with residual. | DRIFT | Moving IDs and count transitions can manufacture motion; scale is not equivalent even across a default pad. | FIX-BOTH stable pair baseline and safe physical detents, with configured speed/direction. |
| D-PTP-22 | D:447-516 has no edge wheel mode; DP:229-263,440-446 intercepts Synaptics one-finger edges (right 8%, bottom 10% on non-clickpads, raw Y up), cancels for press/drag, suppresses pointer and cancels tap on edge movement. DP:905-928 ALPS rightmost eighth x>=896 and 32 raw units per detent, hides edge contacts from engine. N:534-559 auto/selectable right 8% first, bottom 10% except ClickPad, latches at one motion contact after zero, clears on n!=1, requires matching ID; uses normal scroll step. NT edge branch does not gate mode 0, cancel for press/drag, or cancel tap for edge motion itself. | FIX-IN-ONE | Edge belongs in engine but decoder parity includes distinct ALPS scale and Synaptics cancellation. | FIX-BOTH centralize edge, use explicit geometry/capabilities, preserve press override and edge-motion tap cancel, decide mode-0 edge policy. |
| D-PTP-23 | D:421-570 and N:463-747 implement neither circular scrolling nor configurable palm size, corner tap or edge tap actions; edge scrolling is distinct. Record 0001:324-367,580 identifies the planned settings/features. | DRIFT | Common feature gap against the roadmap. | FIX-BOTH specify a fixed-point ring/angle-to-detent gesture separately, with boundary, direction and center-crossing fixtures; no existing behavior to migrate. |
| D-PTP-24 | D:467-468,496-505,539-541 swipes at n>=3 when not pointing, sums first-two matched horizontal displacement across one touch; strict >12000 um, no Y dominance, once until all lift. N:628-646 exactly three motion contacts, Swipe enabled, centroid of three compared to new baseline each entry into three; abs X >RangeX/5 and abs X >2*abs Y, can re-arm after count change, click 0x08 right/0x10 left, cancels tap. | DRIFT | Same action, differing finger count, false-positive diagonal gating and repeat policy. | FIX-BOTH keep deliberate horizontal threshold and one action until lift, define settings and count. |
| D-PTP-25 | D:506-515 always scrolls the matched pair; N:572-625 detects pinch with a route, compares absolute change in Manhattan separation in tenths of mm (>83 and greater than accumulated centroid travel) against scroll (>40 accumulated). Zoom detents are 50 tenths mm, positive spread; buffered signed scroll motion is kept while deciding. Route change rebases sums/remainders and locks to scroll until gesture reset. Zoom clears TapPossible; without route, normal scroll applies. | FIX-IN-ONE | Gesture recognition and gating are portable. | TAKE-NT. |
| D-PTP-26 | D:384-390,496-515 has no modifier output. N:86-95,289-339,503-506,578-585,710-733,863-867 has legacy path query, accepted Ctrl make then dedicated wheel then break, declined make drops zoom. WDM prefers keyboard child, retains a live agent within its pair, agent receives zoom alone; child sees make code 1D with flags 0 (make) or 1 (break), wheel only after accepted make, timeout 150 ms or release on mode change, lift, init/teardown. Declined break is adapter retry responsibility. | PLATFORM NEED | DOS, legacy NT, class children and agent have different delivery and synchronization semantics. | HOOK pinch_route and deliver_zoom, with adapter-owned modifier lifecycle and pending timer participation. |
| D-PTP-27 | D:517-538,663-666 separate forwards all three; otherwise on press right if bit 2 or >=2 contacts above bottom sixth, else middle if bit 4, else left. NT N:259-282,478-502,768-774,815-821 interprets clickpad bit 1 only, routes bits 2/4 independently, maps any bottom 18% press to left/right by midpoint, otherwise 1/2/3+ to left/right/middle. Physical press selection is latched until release. | DRIFT | Press mapping depends on pad topology and mixes explicit and synthetic bits differently. | FIX-BOTH model independent buttons and clickpad thumb zone explicitly; retain simultaneous bits and make zone/two-finger ordering explicit. |
| D-PTP-28 | D:400-403 sets clicked on new nonzero shared buttons, overwrites btnheld and curbtn; D:475 clears clicked on touchdown before click classification. NT N:754-759 has independent PhysButtons and suppresses tap for any held relative button; N:481-488,650-657 can re-enable TapPossible on same touchdown as a clickpad press when PhysButtons is zero. A clickpad press on the NT lift frame clears eligibility before tap classification; the vulnerable ordering is press on the initial contact frame followed by release at lift. | DRIFT | Buttons on shared ports and same-frame ordering affect tap eligibility. | FIX-BOTH latch any physical activity for the touch, including same-frame press/release and pre-held buttons. |
| D-PTP-29 | D:379-419 has a physical-state query, PKG_HID-only tap cancel, and forced release always emits zero motion, clears held/tap/drag but leaves current frame and other state intact. N:201-209,325-332,750-761 has relative passthrough and Ctrl cleanup, no equivalent public tap-cancel, held query or mouse release. | FIX-IN-ONE | DOS callers need arbitration and teardown; a complete common reset needs both types of release. | FIX-BOTH explicit cancel-tap, raw/effective button query and serialized reset releasing held output before discard. |
| D-PTP-30 | D:384-390,545-567 emits on movement, count change, raw button held, pending tap or effective button change; LastB updates within emit. Always relative (sink absolute flag=0), int position/wheel/pan. N:201-209,683-716,750-759,868-872 uses LONG dx/dy, SHORT wheel/pan, UCHAR buttons; otherwise emits only on nonzero delta or changed OR mask, but normal tap has an immediate Emit before the final changed-state gate with LastButtons unchanged (duplicate down callback). Neither emits an absolute PTP position. | DRIFT | Callback cadence can affect queue pressure and observed state, although a held-state duplicate is not a second click. | FIX-BOTH one synchronous relative record per change with explicit ordered double-tap edges. |
| D-PTP-31 | D:614-629 one global poll samples plat_ms and locks IRQ around recheck and release, but used check is outside lock; no busy API, expiry only via tick. N:520-524,863-879 per-state tick plus frame expiry, no main engine lock, H:24-27 promises serialized calls at DPC or below and 10..50 ms ticking; Busy reports TapButtons only and misses WDM pending Ctrl. | PLATFORM NEED | Scheduling and serialization belong to callers; pending work must be visible even after lift or route loss. | HOOK adapter scheduling and serialization; core reports all pending deadlines, including adapter Ctrl via adapter busy. |
| D-PTP-32 | D:338-339,504,524,533,537,554,558,560-563,657 logs startup dimensions/slots/mode and diagnostic swipe, physical buttons, release, taps, drag end, wheel and cumulative touch dx/dy. N:86-94,295-309 only logs missing pinch route once per image (legacy static flag protected by OsLock; WDM static flag unguarded), while NI:284-285 logs setup externally. | DRIFT | Most logs diagnose policy and can be reported without core formatting. | HOOK pad_diagnostic with typed payload, formatting, level/rate and one-time policy in host. |
| D-PTP-33 | D:128-145,245-250,374-377,430-515,561-563,645-646 can overflow signed differences, absolute values, span*16 or scaled products; unsigned dimensions can wrap before validation. N:102-117,214-256,342-460 bounds all key metrics, uses unsigned magnitudes, quotient/remainder overflow fallback, saturating accumulation, and discards excess whole output with residual intact. | FIX-IN-ONE | Wide HID ranges and 16-bit builds expose unchecked arithmetic. | TAKE-NT for bounded arithmetic, including explicit signed rounding and a nonzero divisor/factor contract. |
| D-PTP-34 | DOS SMBus delivers decoded contacts and masks buttons directly (src/core/smbus/dos9x/smbtp.c:599-635,678-695,746-751). NT SMBus constructs an internal 32-byte pseudo-HID report (src/core/smbus/nt/smbtp.c:408-493,511-530): byte 0 click 00/01, byte 1 first packet count or 00 for continuation, five slots of tip 00/01, ID low nibble, X LE16, Y LE16, zero padding. It sends active contacts then explicit releases at last coordinates, skips unchanged empty frames and routes separate stick buttons outside the pad. | DRIFT | This private repacking inherits HID slot and width limits and duplicates frame assembly. | FIX-BOTH call the complete-frame seam directly for both SMBus adapters, preserving separate stick output and lift/press delivery. |

Both wire field readers use little-endian bit significance and the same signed
extension convention for complete fields. For a numbered feature with one
payload byte and mode at bit zero, the feature bytes are [ID,03]. For a
numbered one-byte selective report with surface at bit zero and button at bit
one they are [ID,03] as well. The descriptor determines all offsets and
padding. For example, command register 0020, data register 0022 and mode
ID 02 yield SET bytes 20 00 32 03 22 00 04 00 02 03. For ID 0
and the same geometry DOS sends 20 00 30 03 22 00 03 00 03 and NT sends
20 00 30 03 22 00 04 00 00 03. No PS/2, SMBus, 8042 or USB transfer
sequence is emitted inside either PTP file. The protocol adapters issue the
actual feature transactions.

Neither engine has lookup tables for motion or gestures. Descriptor offsets,
slots, ID maps and contact records are runtime arrays. All thresholds and
scale factors above are integer constants, including the 16-subunit DOS
scroll scale and 120 units per Windows wheel detent behind the NT cap.

## Contact seam and platform interface

- Use an engine-owned state type and caller-owned memory, initialized with
  copied validated configuration, pad bounds, physical size and capabilities.
  Cap input at ten active contacts with stable IDs and Y down, supply a
  complete empty frame on lift and carry button mask separately from clickpad
  press. Document count, duplicate-ID and missing-frame policy. A decoder
  without tracking can use a stable slot or repeat the available position
  under different IDs when reporting finger count (H:17-24, D:668-670).
  Keep report parser/assembler state distinct from gesture state. DOS/9x
  embeds descriptor and current/previous arrays in each pool state
  (D:29-90). NT embeds the large HID layout even in PS/2 contact-only state
  (H:65-98). Preserve legacy wrappers during migration.
- Reuse the callback and caller ownership conventions of src/include/touch.h:4-23.
  Its direct-touch seam uses normalized U16 X/Y (0..65535), U16 IDs, flags
  (tip/range/confidence), optional width/height and collection kind
  (src/core/touch/core/twcore.h:74-91). Its output has abs/rel flags, held
  buttons and keys, U16 absolute X/Y, signed 16-bit relative axes and wheel
  and hwheel detents (twcore.h:233-247). Preserve native PTP raw ranges and
  wider IDs in the pad API so clipping or normalization cannot change
  geometry, gesture thresholds or native decoder tracking. Share event
  conventions and reuse a common HID walker where it supports both,
  avoiding conversion through TW_FRAME for native PTP.
- The touch host decodes and submits complete reports using an explicit
  time and ticks while busy (src/core/touch/host/touchhost.c:110-128,149-166).
  Direct touch keeps screen and pen absolute, its pad path is relative
  (src/core/touch/core/twgest.c:560-675,707-739). That pad path has its own
  button/tap timers, pointer fractional scale /65536 and two-contact
  scroll/zoom states; the three paths have distinct regression traces.
  If a real touch-host pad entry is routed to the new PTP engine, migrate it
  as a separate behavior decision with its own before/after tests. Keep
  direct screen, pen and relative HID mouse collection behavior in touch.
- Pass explicit now_ms to complete-frame and tick operations. A HID adapter
  may also pass a sample timestamp for elapsed gesture measurement. DOS
  clock is TSC-derived, since BIOS ticks can be lost with interrupts off
  (src/dos/platdos.c:99-114); VxD uses host read_clock in PKG_HID, else
  VMM time until TSC calibrated (src/vxd/platvxd.c:277-287). NT clock is
  OsTimeMs through the host abstraction; the PS/2 IRQ path specifically
  accounts for its locking contract (src/nt/ps2/ntps2.c:137-143).
  Use a modular 32-bit deadline comparison and explicit pending flags.
  Recheck lifecycle and timer under caller serialization. No sleep, busy
  wait, hardware register read, controller port I/O, ACPI, GPIO or 8042
  access belongs to either gesture body. OS handles and allocation remain
  in their adapters.
- Output is synchronous. Use relative X/Y, Y down, vertical detents positive
  away from the user and horizontal positive right, held bits left=1,
  right=2, middle=4, back=8, forward=16. Preserve output ordering and provide
  adapter capability for pinch, independent of ordinary wheel delivery.
  DOS plat_mouse applies mouse speed and may translate wheel to cursor keys,
  ignores pan, then queues 8042 AUX writes (D3), sync byte 08 OR buttons
  low three plus sign bits, X, inverted Y and optional inverted wheel nibble
  via signed byte limited to +/-7 (src/dos/platdos.c:520-551). DOS absolute
  fallback for tablets is separate (platdos.c:553-574). VxD plat_mouse
  takes IRQ exclusion, applies speed, keeps five buttons and forwards both
  axes; its absolute route sets absolute state separately
  (src/vxd/platvxd.c:468-497). The DOS/9x HID-owner sink is contextual
  (DI:747); ordinary native sinks lack a context pointer. NT HidExtMouse
  uses a mouse handle (src/core/hid/nt/hidin.c:937 onward); native PtpInitPad
  callback receives context. NT class path scales detents by 120 and emits
  pan in a separate record because wheel flags share ButtonData
  (src/nt/ntinput.c:1287-1352). Keep actual packet, queue, class, agent and
  legacy wheel/key delivery in host code.
- Other dependencies are IRQ save/restore and package logging in D,
  OsGetConfig/RdcGetConfig and the pinch-log OsLock in N, and memory helpers
  D memset/memcpy (D:156,334,361,568,643) versus N UsbMemSet/UsbMemCpy
  (N:124-125,139,147,169,195,499). No direct file/registry operation in
  either core. Validate at init using the shared settings model with
  adapter-supplied cache values. Keep driver diagnostic formatting and
  log buffers out of the engine. Sorting or retaining contacts needs no
  allocator or synchronization inside the core. No packed on-wire struct
  overlay in either implementation; offsets and byte access encode the
  formats. NT's PTP_CONTACT Pad[2] is explicit struct padding, not wire
  padding (H:51-57).

## Target files

| Proposed file in src/core/engine | Ownership |
| --- | --- |
| ptp.h | Portable contact, capabilities, configuration and relative output, state and typed callbacks. No platform umbrella headers or keyboard/mouse object types. Init, frame, relative, tick, busy, cancel, reset. |
| ptp.c | Lifecycle, frame state and ID continuity, click/tap/drag/drag-lock arbitration, pointer and scroll selection, edge, swipe and pinch recognition, output state and deadlines. Own portable reset. Platform callbacks deliver the resulting events. |
| ptpmath.c and private ptpmath.h | Bounded signed/unsigned magnitude, span, geometry, distance, centroid, scale and signed remainder/division, gain and detents. No floating point or division helpers requiring a C runtime. |
| ptphid.c and private ptphid.h | PTP HID field selection, scan time, mode/select/Pad Type payloads, hybrid assembly and rejection policy using the portable walker/bit access in src/core/hid. Returns complete native frames and payloads; bus transaction outside. |
| test/ | Existing golden trace fixtures and targeted input, bitfield, arithmetic, state transition and lifecycle cases with a fake clock/sink, plus 16-bit compile/link check. |

DOS and VxD wrappers own pool/teardown, legacy clock adaptation, arbitration
with PS/2 and output. NT and WDM wrappers own allocated/embedded storage,
DPC scheduling, caches, class sinks and pinch routing. The current NT WDM
pinch conditional also serves the NT-tree WDM bus drivers. Carry that
capability without making the USB touch-screen minidriver a PTP consumer
by implication. Bus adapters keep transport status, fallback and I/O.
Factor edge interception out of DOS PS/2 only once its native traces match.

## Existing coverage and tests needed before consolidation

This is source inspection. Coverage below describes the assertions and
harness wiring; no test execution is claimed.

| Behavior | Existing DOS/9x side | Existing NT side | Missing or required before merge |
| --- | --- | --- | --- |
| Complete-frame baseline and output | P:302-335,381-419,450-475,490-546 checks exact callbacks, timestamps, movement, wheel/pan, modifiers and releases against independent DOS/NT/touch arrays. DOS PS/2 models in src/core/ps2/dos9x/test/ps2test.c:270-352,425-429,490-506 exercise pointer, tap/double tap, slow tap-drag, two-finger scroll, right tap and pressed thumb drag. | Same P fixtures; T:725-807 covers double-tap jitter, held movement, late vs resumed drag, two-finger after tap, press in middle, button area motion gate, second-finger drag and bottom-right. | Add same-input dual traces for same-frame physical press or release, repeated raw held callbacks, duplicate NT tap-down, no-button resting thumb, ID reorder and replacement, 1/2/3/4 transitions and three-finger swipe rearm. P's exact traces preserve different expectations. |
| Duration and lifecycle | PS/2 slow second touch at about 250 ms and ticks exercise held click/drag; P includes double taps and pending releases. | T:145-159,197-223,730-749 exercises timer and drag lock holds/resumes/expires/release tap. | Both need exact duration and travel boundary cases, deadline wrap (including zero), frame overtaking tick and teardown while tap/physical/drag held. DOS has no drag-lock fixture because no implementation. NT needs busy with Ctrl only and reported drag/cancel transitions. |
| Scroll and edge | PS/2 ALPS: ps2test.c:630-651 checks edge, traditional down parity; Synaptics: ps2test.c:948-1095 checks right/bottom, short/long edge motion, stationary edge tap and button/tap-drag override. SMBus smbtest.c:237-238,289 checks RMI/ELAN negative wheel. VxD test/modtest.py:344-346,407-409 mutates DOS two-finger wheel sign via PS/2 test. | T:181-195,809-814 default/mode 1/mode 2 vertical sign; T:660-675 checks capped wheel and pan and edge on wide ranges. PS/2 tps2pad.c:518-526,833-841 exercises auto edge. P's right edge is an NT-versus-DOS engine difference; it bypasses PS/2 adapters. | Add matched/replaced pair motion, scroll-off edge policy, exact axis signs and fractional cancellation/speed on both sides, bottom edge and press/drag overrides on NT, and verify DOS/9x adapter routing for horizontal detents. Neither has circular-scroll tests or code. |
| Swipes and physical buttons | ps2test.c:323-351,395-410,701-744,923-929 checks positive swipe/back, button release, distinct stick and pad buttons and three-finger decoding. | T:569-608 extreme/diagonal swipe, midpoint/press travel; src/core/hid/nt/test/thidin.c:490-539 tests extra usages, corner and independent middle, Pad Type 2; src/core/ps2/nt/test/tps2pad.c:483-526,750-841 checks separate/stick and ClickPad output. | DOS needs opposite swipe and diagonal/threshold/cross-count cases and HID Pad Type/button-only cases. Both need press/lift races and clickpad zone endpoints with nonzero minima. |
| HID descriptor, frame and feature | src/vxd/test/modtest.py:37-143 generates three slots with descriptor and report replay; src/core/i2chid/dos9x/test/i2ctest.c:622-630 asserts mode 3, pointer, scroll and click through I2C. | thidin.c:454-563 checks [04,03] mode bytes, ten hybrid contacts, no-scan host-time tap, logical bounds and button types. T:282-354,495-608 adds generated numbered HID reports and signed endpoints. src/core/i2chid/nt/test/ti2cpm.c:522-531,544-582 tests extended GET Pad Type and wrong ID with gesture calls stubbed. | DOS needs direct HID hybrid lift/zero/count, field length and range, physical-unit and scan tests. Both need malformed/overflowing descriptor fields, PUSH/POP ID, usage/collection alternative encodings, multiple reports and excess IDs, restart/lost fragment, reordered/duplicate/over-capacity contacts, and byte-exact mode/select writes with ID 0, 1..14 and >=15. Test split Selective Reporting IDs and SET/GET failures through transport. |
| Palm | P:326-327,381-411 drives a low-confidence contact only through TouchFrame, explicitly bypasses PTP contact APIs. Direct touch HID tests are additional coverage of that decoder. | Same restriction in P. N's HID Confidence branch is separate from T's coordinate/gesture assertions. | Add confidence false, absent and same-ID transition, palm with a real finger, palm saturation and all-palm lift in actual PTP HID paths. Add decoder-specific accepted-contact tests where pressure/width is available, before any configurable palm policy. |
| Pinch / drag lock | P's DOS traces show existing scroll behavior on pinch-shaped input and no corresponding gesture. | T:197-276,356-428 checks drag lock, thresholds, both directions, legacy readiness/declined make/order, WDM agent versus child, route loss and rebase. ttouchhost and touch fixtures are direct-touch coverage. src/core/smbus/nt/test/tsmbpm.c:344-357,486-512 checks pending Ctrl through restart, src/nt/test/twdm.c:2028-2122 covers child class/power/removal with callback acceptance, src/nt/test/inputops.c:1134 onward covers legacy class route. | DOS needs capability-off fallback and, if supported, ordered zoom delivery. Both need explicit timer-only release, repeated zoom burst, release on every close/failure path, and route loss concurrent with held modifiers. |
| Large integer arithmetic and 16-bit | Existing DOS models exercise normal raw ranges; P uses normalized-scale positions and compares actual callbacks. Neither demonstrates a 16-bit build. | T:430-714 checks old-formula agreement, remainder carry/borrow, clamped endpoints, extreme centroid and swipe math, detent capping and bounded running time. | Port extremes to DOS/portable harness, add very small ranges, physical-unit overflow, signed division symmetry, timed batch scan wrap and 16-bit stack/code/link check. |
| Packaging/adapter integration | src/vxd/test/contract.c:49-57 checks signatures. src/vxd/test/tvxdi2c.inc includes engine (233); tests using stubs such as tcorei2c/tsmbwait do not establish gesture behavior. | src/nt/test/hosttest.py:52-76 builds both tptp variants, thidin, PS/2 fixtures (including talpsmodel), and SMBus pinch. | Re-run both package contracts after adapting, and add independent simultaneous instances, pool exhaustion/reuse, failure after initialization and output sink teardown. |

NT mutations in src/nt/test/hosttest.py:270-355 and following entries,
registered at 1358-1366, cover scroll default and signs, drag-lock loss and
release click, pinch enable/step and current route, missing make/break,
declined make and wrong wheel channel, WDM route change/rebase and fallback
including agent stickiness, tap suppression and timely Ctrl release, and
arithmetic limits, range/sign/clamping, centroid/scale, gain, remainder,
travel, detents and caps. Host lifecycle mutants are also registered around
1571-1580 and 1648. The DOS engine mutation found is scroll sign
(src/vxd/test/modtest.py:344-346); decoder mutants in that file are separate.
Direct-touch mutants in src/core/touch/test/host/ttouchhost-mutants.sh
include missing reset releases and busy collection switch; these exercise
touch host lifecycle, not the PTP pool. Direct-touch parser fixtures
thidhybrid.c and thidbounds.c, and twtest.c gesture fixtures, can seed
PTP inputs but do not prove PTP descriptor or gesture behavior.

## DOS 16-bit constraints

- The checked-in DOS build currently compiles this engine with wcc386
  (src/dos/build.cmd:65-70,117-124). Existing traces and contract checks do
  not prove Watcom 16-bit small-model execution. Write the shared data
  types with compile-time width checks for 8/16/32 bits. Verify on an LP64
  test host too if used, since long is not universally 32 bits. Neither
  state nor callback ABI may depend on native int/enum width or padding.
- D has int for bit lengths/counts, touch state, button masks and callback
  motion; avoid 16-bit wrap when narrowing descriptor lengths, counts and
  motion. N uses LONG/ULONG throughout most arithmetic, SHORT detents, and
  int for small slot counts and signs. Audit promotions before shifts and
  products. Keep 1UL for position bits, accept at most 32 bits, use checked
  offset+size and report-byte limits. Avoid signed overflow including
  LONG_MIN negation, implement signed remainder/quotient rounding toward
  zero explicitly where required by C89, and bound clock comparisons to
  intervals below half the counter range.
- D parser stack includes 16 usages (64 bytes), 4x9 ULONG-equivalent
  globals (144 bytes) and 16 offset records (at least roughly 160 bytes),
  before locals and calls. HP's walker has 32 usages, four HP_GLOBALs and
  collection stack plus PtpParse's 16 HP_REPORT records. NT Frame has two
  ten-pointer arrays (one nested in the other), plus arithmetic frames.
  Shift descriptor scratch to caller-owned reusable setup storage and
  compact contact indices in place. Measure high-water on real 16-bit
  stack including interrupt nesting and callback stack. Avoid recursion
  and per-packet large local structures.
- D pool already reserves sixty descriptor slots, each with five fields,
  plus 120 current/previous contact records and state across six pads.
  Count map/code, resident state and setup scratch separately; separate
  HID and non-HID state so PS/2 does not pay report-layout cost. Verify
  near segment and far storage/callback conventions in a real DOS map.
  Existing PTP files have no explicit far annotations. Keep segmented
  pointer qualifiers and thunks at ABI boundaries and never cast or
  truncate a far pointer through int, a near pointer or an event value.
- No float/double, math library, or 64-bit arithmetic in either PTP
  engine. Driver D spells memset and memcpy, whereas N calls the driver
  memory wrappers. Host fixtures use C runtime for memory, reporting and
  clock checks; that does not justify driver CRT linkage. Use bounded C
  loops or vetted driver memory primitives, and inspect Watcom and MSVC
  maps for compiler-emitted 32-bit divide/multiply/struct-copy helpers,
  as well as NT import allowlists. Time worst-case HID parse, bounded
  scaler fallback and ten-contact tracking on the DOS target before
  replacing interrupt-time code.
