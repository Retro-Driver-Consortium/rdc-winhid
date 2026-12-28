# RDCTOUCH calibration capture and commit

The WinDDK 7.1 host fixtures used synthetic USB input and a simulated
registry. The native NT control image used the service Parameters route.
The WDM 1.0 image used the 98 and Me machine store route. The existing
startup and binding fixtures also covered hosted NT and the hosted 95
binding deferral. These are host and build readings.

Before changing RDCTOUCH, both fixture builds exited 0. Each of the
seven new cases exited 1 on both images at the first calibration control
call. The old driver rejected the call at the transport instead of
returning a calibration reply.

After the change all seven cases exited 0 on both images.

| Case | Observation |
|---|---|
| Capture and End | Begin returned full normalized bounds. Read returned the injected lift and touch, including the normalized coordinates. Status showed Calibrating and cleared Touching. The device snapshot and log calls returned busy with zero bytes. End dropped capture and delivery resumed after a fresh lift. |
| Held touch, shared locator and cleanup | A touch held at Begin produced no sample until lift. Another owner with the same root and ID got result 5. The fixture prepared the peer's delivery state without a second USB worker. Native NT cleanup revoked the file object's lease. The WDM 1.0 fixture ended it by token. |
| Stale generation | Begin returned result 6. |
| No binding | Begin returned result 10. Status cleared capture, Save and Reset. |
| Matching Apply | Save granted a write token. Apply read one canonical value, published the fit and revision, and the next admitted contact used the new coordinates. Identity returned the revision in force. |
| Different canonical bytes | Apply returned result 8 for different coefficients at the same revision. Identity still reported the previous revision. |
| Deferred Apply | With the reader halted after Save, matching canonical readback returned result 9. Identity kept the previous revision and the restarted owner loaded the saved fit. |

The Apply cases checked that registry access ran at passive level and
read only the canonical value. The P14s tests ran in translated and
native report modes. Their six altered-driver cases exited 1 at the
expected assertion. The ten startup alterations also built and failed
at the expected assertions.

The supplemental host run used the repository runner's lifecycle,
control, diagnostic and class cases. The WDM image build passed the
x86, amd64 and x86-legacy import and map checks.

## Collection-scoped capture and authorization

The regression fixtures were exercised against the earlier driver before
the capture changes. Both builds exited 0. Both images reproduced the
unselected pen reset, confidence and orphaned-continuation admission
errors, the surprise-removal race, and flag 4 authorization of mismatched
coefficients. The ownership, deadline and framing controls already passed.

The pre-change rerun also reproduced the pen eraser handback, unavailable
registry spelling, unowned output and lease-free Apply log failures on both
images. The native image reproduced mixed-console-epoch admission and
duplicate session registration. Each failing case exited 1 at its fixture
assertion. The concurrent retry case also failed with the retry moved back
outside the control gate.

| Fixture | Observation after the change |
|---|---|
| Collection transitions | A delivered pen button and the prefix of its next hybrid frame survived screen Begin and End. The pen frame completed with the retained prefix. Begin refused an unattributed button hold with result 10. |
| Lift admission | A no-confidence tip, an orphaned continuation, a mixed-console-epoch frame and an eraser encounter did not count as a lift. A real pen tip-up restored delivery after End. |
| Stop and surprise | Surprise removal reached Stop while Apply was reading the registry. Apply returned 6 and kept the old fit until Stop proceeded. Stop revoked an outstanding write token and Apply with its old generation returned 6 after restart. |
| Console registration | Capture and Status attempted the first retry after an unavailable initialization. Status waited for the control gate. One registration succeeded and unload unregistered it once. |
| Binding spelling | Enumeration failure, opened-name query churn and a case conflict returned 10 for Begin and Identity and cleared the capture, Save and Reset capabilities. An enumerated missing key allowed first capture. The hosted 95 release 1 fixtures below cover first capture and the kind 4 Identity reply for a verified Parameters root. |
| Save and Apply | Flag 4 read canonical data before authorization. Different coefficients at the same revision returned 8 without a token, and another open then acquired capture. Apply made its own canonical read. Missing and damaged canonical data returned 8 with an exact backup present. Failed and deferred Apply preserved an already published affine fit and Identity revision. |
| Whole-owner transition | A token-zero repair Save followed by a live Apply released a delivered pen button, installed the new fit and required a fresh pen tip-up. Reload neither queried calibration data nor installed the staged fit. The diagnostic head and ring contained no release line with the seeded coordinates. The keyboard-activity trace was absent. |
| Transport and lifetime | Native NT checked the second write-open file object and a mismatched requester session. Cleanup revoked a live write token. The 98/Me and hosted NT fixtures exercised bearer tokens across opens and token-zero Reset. Hosted Terminal Server refused Begin. Short and reserved framing was rejected, the timer expired a lease without polling, and an outstanding token excluded the same locator while allowing a different locator. |

The final run passed all 26 applicable capture cases on each image, plus
305 native and 33 legacy supplemental lifecycle, control, diagnostic and
class cases. The P14s normal cases preserved delivery parser partials after
malformed input. All six P14s alterations and all ten startup alterations
exited 1 at their expected assertions. The WDM image build passed the
x86, amd64 and x86-legacy import and map checks.

## Reproducing the host cases

Set `WINDDK71DIR` to the installed WinDDK 7.1 kit and `$verifyOut` to a
writable output directory. The focused runner and the NT host suite
share the fixture build and the startup and capture case lists. The
full NT runner also covers the supplemental lifecycle, control,
diagnostic and class cases.

| Cases | Command |
|---|---|
| Capture on both images | `python -B src/wdm/test/calibhost.py capture --output-dir "$verifyOut"` |
| Startup and capture alterations | `python -B src/wdm/test/calibhost.py mutations --output-dir "$verifyOut"` |
| Status and report core | `python -B src/wdm/test/calibhost.py core --output-dir "$verifyOut"` |
| Full NT host suite | `python -B src/nt/test/hosttest.py --platform-dir <pinned-platform-checkout>` |
| CF-F3 | `python -B src/wdm/test/tcff3drv.py` |
| P14s and its altered drivers | `python -B src/wdm/test/tp14sdrv.py` |
| WDM image build | `python -B src/wdm/build.py both --output-root "$verifyOut"` |

## Coordinate logging and rejected fit publication

With the original Apply code, case 28 built on both images and exited 1
at the result assertion after the engine rejected a confirmed record.
With the fix it returned 8, consumed the write token and preserved the
fit, its sequence and the revision returned by Identity.

Case 27 moved a translated pen during a screen capture at diagnostic
level and verified the delivered X coordinate changed. After End the
diagnostic head and ring had no pointer coordinate line from that
movement. Further pen movement produced a pointer line. Removing the
guard built on both images and made case 27 exit 1 at its log assertion.

| Command | Exit |
|---|---|
| `python -B src/wdm/test/calibhost.py capture --output-dir "$verifyOut"` | 0, all 28 applicable cases per image |
| `python -B src/wdm/test/calibhost.py mutations --output-dir "$verifyOut"` | 0, every altered build exited 0 and every altered fixture exited 1 at its expected assertion |
| `python -B scripts/check_log_keys.py --update-inventory` | 0 |
| `python -B scripts/check_log_keys.py` | 0 |
| `python -B scripts/check_names.py` | 0 |
| Tracked-text paths scan below | 1, no matches |
| `git --no-optional-locks diff --check` | 0 |
| `python -B tests/guests/calib-readings/test_judge.py` | 0 |
| `python -B tests/guests/calib-readings/stage.py --help` | 0 |

The repository lists a paths checker as planned. The tracked-text scan
checked for the removed path families.

```powershell
git --no-optional-locks grep -nI -i -E '[a-z]:[/\\](remote-usage|rdc-usb-|[^/\\]*Drive[/\\]|Users[/\\])'
```

PowerShell parsed both guest wrappers with zero errors. These are host
readings.

## Start-load guest rig preparation

The 98 SE and Me queue logs from the failed runs show the generic E0
phase checking XHCI98.SYS and asking for a USB keyboard. This happened
before registry seeding or RDCTOUCH installation.

The rebuilt stage used the legacy image from 31e8bed9. Its link map
contains rdch_load_decide from calibload.obj. The staged test_judge.py
passed all seven tests. The staged run_calib.py --check accepted all five
fixtures for each profile, using the local 98 SE base and retail CD and
the local Me FAT16 base. A host-only smoke check ran the real medium
preparation with image operations and guest boots stubbed. For both
profiles it found CALLEG.BAT at E0LEG.BAT, the RDCUDI and T9REG helpers
and the package on the medium, and PIIX3 UHCI in the boot arguments.
The Windows install, cold-start binding, cursor readings and snapshot
block 22 remain guest checks.


## Hosted NT Identity registry path

Before the path producer was added, case 29 exited 1 at the reply
length assertion. For the release 1 capture run, both fixture images
built with exit 0. The capture suite exited 0 with 28 native and 41
legacy cases. The legacy cases checked these replies:

| Case | Host reading |
|---|---|
| 29 | Capacity 223 mapped result 3 to the short-buffer status with zero bytes. Capacities 224 and 225+n returned 224 bytes. Capacities 226+n and 485 returned the exact path and length fields. The mixed-case registry prefix was stripped and Parameters was appended. |
| 30-34 | A different prefix, a 260-byte parent, a trailing backslash, an empty component and a non-ASCII character each left the producer without a path and gave the fixed 224-byte reply at capacity 485. Case 32 also gave the producer a parent ending in a backslash directly, because DriverEntry always appends Parameters. |
| 35 | An installed Parameters root with no binding child admitted first capture. Identity returned the exact kind 4 Parameters path. Status advertised Capture, Save and Reset and added Capture Ready when disabled. Save issued a token. Apply returned 8 while the canonical readback was absent and kept revision 0. A fresh Save followed by sealed canonical readback published the affine fit. Reset with token zero followed by sealed canonical readback published mode 0 at the next revision. |
| 36 | The 9x machine store (kind 2) returned 224 bytes at capacity 485 with a valid path placed on its route. |
| 37 | A valid 259-byte hosted NT parent returned the full 485-byte reply. |
| 38 | Two PDOs under one loaded image ran together with the same binding ID, distinct software keys, different scroll steps and different DebugLevel settings. While the first held a lease, the second acquired its own lease, saved and applied its fit through Touch\0001, and left the first fit at its original revision. After stop and start the second looked up its PDO again, reloaded its sealed fit and returned the Touch\0001 Parameters path through Identity. |
| 39-41 | A case conflict, malformed Driver link and missing Parameters root each left Identity and Begin at result 10 and Status at optional fit only. |

Each producer rule has its own altered build. Dropping the prefix
check, widening the length bound to 260 bytes, dropping the trailing
separator check, dropping the empty-component check and dropping the
character range check made cases 30 to 34 each exit 1 at its own
producer-state assertion. Dropping the store kind check in the core
made case 36 exit 1 at the reply length assertion. Native case 0
checked the 224-byte reply at capacity 485 for store kind 3.

The altered suite exited 0. All 58 altered builds exited 0 and each
altered fixture exited 1 at its specified assertion. Resolving from
DriverEntry or caching the first resolution failed the second root's
registry open assertion. Ignoring the peer root blocked the second
Begin. Skipping resolution on restart failed the PDO lookup count.
Using DriverEntry settings, skipping per-device DebugLevel at start
or reading the entry key for Set level failed the setting checks.
Accepting an extra Driver-link separator failed the unbound-path
check. Ignoring the destination capacity failed the short-buffer
check. Removing the device lock or the snapshot gate failed the
publication or root lifetime check. Stack copies of the root or
resolution buffer failed the snapshot size or pool check. A hosted 95
removal that arrives while a Set level read holds the device must wait
for that read; the fixture counts the wait and the build that leaves
hosted 95 out of the wait condition failed the count.
Omitting the path failed the Identity reply length. Refusing an
absent child failed the binding admission check. Accepting a missing
canonical readback failed the Apply result check. Separate denials
of Begin, Save or Reset failed their respective operation assertions.
Suppressing each Status capability failed its Status check. Admitting
a case conflict or missing Parameters failed the unbound check.

After Identity, case 29 scanned the log, device snapshot (including
block 22) and driver snapshot for the path canary in narrow and wide
form. The log mutation built with exit 0 and case 29 exited 1 at the
log canary assertion. The mutation suite exited 0.

The local log-key check exited 0 after refreshing the changed seals.
No diagnostic emission site changed. The core suite passed tstatus
and tdump. The WDM build exited 0 and checked 66 x86 native, 62 x64
native and 48 legacy imports. Both map scans were clean on all three
images. These are host readings. A hosted Windows 95 guest run,
including persistence across a guest restart, remains owed.
