# RDCTOUCH calibration at start

The WinDDK 7.1 host builds of trdclife use fake USB transfers and
registry keys. The NT control build follows the service Parameters
route, and the WDM 1.0 build follows the 98 and Me machine store route.
The registry stubs check the parent handles and passive level access.

Before the driver change, both fixture builds exited 0 and each of the
six new cases exited 1 on both builds. The canonical and backup fit
cases failed the engine fit assertion. The other cases failed the
startup value-read assertion.

After the change, both fixture builds and all cases in the lifecycle,
Status and snapshot run exited 0. The calibration cases observed:

| Store at start | Mapping | Block 22 state |
|---|---|---|
| No record | Default | 1 |
| Valid canonical | Canonical affine fit | 1 |
| Sealed backup only | Backup affine fit | 3 |
| Damaged canonical and sealed backup | Backup affine fit | 3 |
| Saved reset | Default, saved revision in force | 1 |
| Unreadable canonical and sealed backup | Default | 3 |

The affine fixtures checked mapped coordinates and all six signed Q13
terms. Changing the canonical revision after start gave state 2 for
the affine fit and for the saved reset. Stop cleared the private
revision. Restart with both values absent gave state 1. Block 22's
revision and CRC fields stayed zero.

The WinDDK 7.1 host runs of tstatus, tdump, tcff3drv.py and tp14sdrv.py
exited 0. The P14s altered drivers each exited 1 at the expected
assertion. The WDM build for x86, amd64 and x86-legacy exited 0 with
the import and map checks. These are host and build readings.

## Block 22 seal and startup ordering

The added fixtures ran before the seal change. Both builds exited 0.
The sealed backup, damaged canonical with sealed backup, sealed reset,
sealed canonical with a competing valid backup, and transient case
after restart each exited 1 at the CRC-valid assertion on both builds.
The hosted NT W4 case failed the same assertion in the WDM 1.0 build.

With the change, registry open, enumeration, name query, value query
and close ran at passive level with admission closed and the spin locks
free. The device lock checks observed the fit, revision and verified
seal published together. The first interrupt read scheduling hook saw
the installed state, and completing that USB read delivered the
expected HID coordinates.

| Store at start | Live mapping | Block 22 state | CRC valid |
|---|---|---|---|
| No record | Default | 1 | Clear |
| Unsealed canonical | Canonical fit | 1 | Clear |
| Sealed backup only | Backup fit | 3 | Set |
| Damaged canonical and sealed backup | Backup fit | 3 | Set |
| Sealed reset | Default | 1 | Set |
| Unreadable canonical and sealed backup | Default | 3 | Clear |
| Sealed canonical and distinct sealed backup | Canonical fit | 1 | Set |
| Sealed canonical on hosted NT W4 | Canonical fit | 1 | Set |
| Transient canonical read failure | Default | 2 after the read recovered | Clear |
| Restart after transient failure | Canonical fit | 1 | Set |

The transient case retained revision 0 and default mapping through
repeated snapshots after the canonical became readable. The restart
delivered the saved mapping on its first report. Stop cleared the
private revision and verified seal. A restart with no record produced
a clear CRC-valid flag. The block revision and CRC words stayed zero.

Ten altered drivers built successfully. Each fixture exited 1 at its
expected assertion. The alterations opened admission before registry
access, delayed publication until after scheduling, moved fit or
revision publication outside the device lock (one alteration each),
preferred the competing backup, skipped the hosted NT startup read,
installed a fit during snapshot, took the seal from the wrong value,
hid the verified seal of a saved reset, or kept the private seal at stop.

Set `WINDDK71DIR` to the installed WinDDK 7.1 kit and `$verifyOut` to a
writable output directory. The full NT host runner includes the
lifecycle, Status and snapshot cases. The focused runner uses the same
startup case list and fixture build.

| Cases | Command |
|---|---|
| Startup on both images | `python -B src/wdm/test/calibhost.py start --output-dir "$verifyOut"` |
| Startup and capture alterations | `python -B src/wdm/test/calibhost.py mutations --output-dir "$verifyOut"` |
| Status and report core | `python -B src/wdm/test/calibhost.py core --output-dir "$verifyOut"` |
| Full NT host suite | `python -B src/nt/test/hosttest.py --platform-dir <pinned-platform-checkout>` |
| CF-F3 | `python -B src/wdm/test/tcff3drv.py` |
| P14s and its altered drivers | `python -B src/wdm/test/tp14sdrv.py` |
| WDM image build | `python -B src/wdm/build.py both --output-root "$verifyOut"` |

The focused `start` and `core` commands were rerun with WinDDK 7.1.
Both exited 0. The startup run passed eight native cases and nine legacy
cases. The core run passed tstatus and tdump. The hosted NT and 98/Me
routes used the simulated registry.

## Hosted Windows 95 start

The legacy host fixture selected the hosted 95 driver path and simulated
its registry. Before the driver change, cases 10 through 15 each exited
1 because no calibration registry I/O had run before the first read
was scheduled. After the change, all six exited 0.

| Case | Store observation | Live mapping | Block 22 state |
|---|---|---|---|
| 10 | Exact key and valid canonical record | Canonical affine fit | 1 |
| 11 | Exact key and sealed backup only | Backup affine fit | 3 |
| 12 | Exact key and case twin at the first lookup | Default | 3 |
| 13 | Case twin appears after the value reads | Default | 3 |
| 14 | Key vanishes after the value reads | Default | 3 |
| 15 | No key at the first lookup | Default | 1 |
| 16 | Second lookup repeats the exact name after reading valid canonical data | Default | 3 |

Registry I/O ran at passive level with the spin locks free. The fit
and revision were installed under the device lock before the first
interrupt read, and the first report reflected the installed mapping.
The default cases kept revision 0. Block 22's revision and CRC words
stayed zero, and all registry handles closed. In the release 1 capture
run, the hosted 95 start fixtures 10 through 16 all exited 0 using the
live PDO's Driver property and resolved software key. The initial
absence in case 15 kept revision 0. Interactive admission and commits
are recorded in rdctouch-calibration-capture-host.md.

With the second spelling lookup disabled on hosted 95, cases 13 and
14 each exited 1 at the first-read revision assertion. The canonical
record was installed despite the case twin or the vanished key that
the second lookup would have detected. With the opened-name query
enabled on hosted 95, case 10 exited 1 at the query count assertion.
Accepting a repeated exact name made cases 16 and 18 exit 1 at the
first-read revision assertion. Accepting an odd registry path length
made case 17 exit 1 at the DriverEntry assertion on both images.

Before the original start-load corrections, case 16 and the 98/Me route case 18 both exited 1
at the first-read revision assertion. Case 18 repeated the exact
name on the first lookup with valid canonical data available. After
the correction, case 18 stopped before reading the values. Case 17
supplied a one-byte registry path length. It exited 1 on both images
when DriverEntry accepted the path and passed once DriverEntry
rejected it.

Case 19 failed the DevLoader query on the 9x path form while the
98/Me machine store held a valid sealed record. The driver opened no
calibration key and read no value. The default mapping stayed in
force. Identity, Begin, Save with a token and token-zero Reset each
returned 10, and the Status row carried no capture, capture-ready,
Save or Reset capability. Treating the failed query as a 98/Me host
made case 19 exit 1 at the no-registry-I/O assertion.

The corrected start suite exited 0 with nine native and nineteen
legacy cases. These are host readings. The hosted 95 guest readings
are recorded in rdctouch-hosted95-guest-reading.md.

## Guest readings: start load on Windows 98 SE and Me

Emulator readings (QEMU with the usb-mtouch model, retail UHCI and HID stacks,
installation through RDCUDI and RDCTCH9X.INF, cold start of the same overlay),
each case run once on one overlay. The rig is `tests/guests/calib-readings`.
The saved record is a sealed four-point affine fit that inverts X, written
under `HKLM\Software\RDC\WinHid\Calibration\<binding>` before the device is
first plugged. The screen is 640 by 480. A touch at the left of the model
lands at x 160 without a fit and at x 479 with the inverted fit.

The first two result columns are the readings on the driver before the
stricter loader probe. The last two are the readings on RDCTCH9X.SYS
built from the driver sources of commit `d65bc356`, which bind the
machine store only when the DevLoader value is REG_SZ, names `*ntkern`
or `*WDMKIT` in full, bare or NUL-terminated, and has a byte count that
fits the returned data (SHA-256
`392bec2fed64174d1fd41ed6b296dbb774a8cc4a1146f88faaed975d2fa323d4`,
the same image as the hosted 95 RDCTOUCH.SYS). The driver sources are
unchanged from that commit to the branch head. The same rig and judge
ran both sets.

| Case | Registry input | Pointer | Block 22 state | 98 SE | Me | 98 SE, d65bc356 | Me, d65bc356 |
|---|---|---|---|---|---|---|---|
| absent | none | normal (160, 480) | 1 | pass | pass | pass | pass |
| canonical | valid TouchCalData | inverted (479, 159) | 1 | pass | pass | pass | pass |
| backup | valid TouchCalBackup only | inverted (479, 159) | 3 | pass | pass | pass | pass |
| case-only | valid record under a lower-case key name | normal | 3 | pass | pass on the second run (the first stopped before install: the guest did not power off) | pass | pass |
| damaged | bad CRC in TouchCalData | normal | 3 | pass | pass | pass | pass |

The retail NTKERN of both systems accepted the absolute-path opens, the
relative opens, the subkey enumeration and the value reads the start load
uses. The first Me case-only run stopped because the guest never powered off after the installation phase (the shutdown hang the touch readings already record for Me); it says nothing about the driver. A second run of the same stage passed all five Me cases.

On the `d65bc356` driver each system ran the five cases once, and every
case passed all nine judge checks. The canonical and backup cases
inverted X as required, so the stricter probe accepted the DevLoader
value from the retail NTKERN of 98 SE and of Me, including its byte
count rule for the REG_SZ value, and bound the machine store.

## Loader query results on the host

The WinDDK host start suite exited 0 with nine native and 29 legacy
cases. Start cases 20 through 28 returned success from the DevLoader
query with an empty value, a short name, an unknown full-length name,
a non-NUL eighth character after *WDMKIT, a wrong type, an odd byte
length, an overlong value, a truncated payload and a truncated header,
respectively. In case 29, the query returned success with a valid
NUL-terminated *ntkern value in the buffer and a reported result
length one byte larger than the buffer. Each malformed result left
the host unknown and the store unbound. Start opened no calibration
key. Identity, Begin, Save and Reset returned 10, and Status showed
no capture, Capture Ready, Save or Reset capability. Valid bare and
NUL-terminated names also ran through start. An altered build for
each malformed result exited 1 on that case's unknown-host and
unbound-store assertion. The altered build for case 29 removed only
the upper bound on the reported result length.

The calibhost capture, start, mutations and core commands and the
WDM both build exited 0. Static import counts were 66 for native x86,
62 for native amd64, 48 for x86 legacy and 48 for the staged hosted
95 copy. The names, log keys and settings checks exited 0 after the
log keys inventory was resealed. The WSL calibration suite passed
tcalib, tcap and tcload.
