# NT 4.0 Setup calibration rig host checks

- `test_judge.py` ran seven host fixtures. The complete reading passed.
  The judge rejected a missing RunOnce entry, a pre-restart offer, a
  nonzero Setup result, a zero or retained BootNonce, an invalid fit
  seal, a pointer at the default position and a missing target.
- `stage.py --dry-run` built the observer with Open Watcom and checked
  its NT 4.0 subsystem version. The dry stage included 140 input files
  and imported the shared I2C QEMU runner in isolated Python mode.
  The release payload check was skipped because full K8 media was
  unavailable.
- No QEMU guest was started or queued. Source inspection at the K8
  head found that production Setup did not yet report the platform bus.

## Combined Setup host checks

- The MSVC 6.0 Setup sources built both entry images for nt3-4, nt-x86
  and nt-x64. The legacy I2C facts and apply fixtures used synthetic
  device and restart evidence. On the verified activation path the
  published record contained the RDCHIDI calibration obligation.
- The Setup finish adapter fixture exercised the NT 4.0 and NT 5.x
  witness paths, same-boot Run and refusal after a nonce change or loss.
  The NT 5.x missing-witness case deferred to ordinary first use and
  advanced the queue. All four finish adapter mutations were rejected.
- The APPLY baseline ran 16010 checks with zero failures, including
  exact historical progress lengths and rejection of pre-merge K8
  progress.

## Owed reading

The NT 4.0 Setup hand-off reading is owed and has not run. The rig, its
judge tests and a draft release-shaped Setup payload exist. Gaps in
the production NT 3.x and 4.0 Setup block the reading. The applet build
target and the host-tested RDCHIDI write route exist, but they are host code
only. The volatile Setup boot token below NT 6 has host readings and
a single warm restart reading on each of NT 4.0 and XP (see
[the Setup readings](nt-setup-host.md#a1-legacy-setup-boot-token)).
Three other holds remain in production code:

1. The legacy RDCHIDI load, file and timed readers are assigned only in the
   host fixtures (`src/nt/setup/test/trealapply.c`).
2. The common payload file route is not admitted for the legacy family, so
   `SETUP.EXE`, the readme and the applet are held.
3. The post-restart I2C verifier returns `PORT_PENDING` for every timed
   activation, which is the default keyboard setting
   (`src/nt/setup/portrestart.c`).

The platform runtime capability reading is also owed. The reading runs
through RDCHIDI activation and the post-restart calibration offer once
these close. The judge and observer can also serve
Windows 2000 and XP once the nt-x86 write route qualifies. The runner and
stage script are specific to NT 4.0.
The client readings (98 SE and XP USB, XP serial) are in
`tests/guests/calib-client-readings`.
