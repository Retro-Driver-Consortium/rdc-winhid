# Calibration capture core host readings

Record 0013 sections 3.2, 5 and 7 define the wire format, delivery lease and
write authorization. The host fixtures use a wrapping clock and inject route
authority, delivery transitions, locator exclusion and canonical readback.

Run src/core/calib/test/build.sh under WSL with TMPDIR set to an existing
scratch build directory. The calibration and capture fixtures use strict
C89, warnings as errors and freestanding compilation.

- With the capture entry points stubbed, the calibration fixtures passed
  and the capture fixture failed at its transport-result check. Exit 1.
- With the engine implemented, both fixture programs passed. Exit 0. The
  capture fixture exercises all eleven results, framing and capacity before
  mutation, aliased buffers, wrap at the idle, cap and write deadlines,
  sample coalescing and overflow, locator exclusion, cross-owner and stale
  requests, teardown, exact readback and live versus deferred revision.
- The Status host fixture and the store INI format fixture passed when
  built directly with the same compiler options. Each exited 0.

These are host readings. The fixtures inject the serial Verify check result,
delivery callbacks and canonical readback. Guest transport, stream checking
and actual input diversion were outside this run.

## Identity path extension

- Capacity 223 returns short with zero bytes written. Capacity 224 and
  225+n return the fixed 224-byte reply. Capacity 226+n writes the u16
  count at 224 and the path at 226, with no terminator or padding. The
  header payload size includes the extension, and bytes after the reply
  retain their canary values.
- Kind 4 accepts paths of 1 and 259 bytes, including bytes 20h and 7Eh.
  A 259-byte path fits in 485 bytes. Missing, empty and 260-byte paths,
  bytes 1Fh, 7Fh and 80h, leading or trailing backslashes and empty
  components give the fixed reply. Kinds 1, 2, 3 and 5 give the fixed
  reply with a valid path supplied.
- With a valid path and capacity 485, refused and stale replies write
  only the 24-byte header. Unauthorized and malformed requests return
  transport failures with the output untouched.
- Before the extension was implemented, the exact-fit fixture received
  224 bytes instead of 249. Exit 1. After implementation, the host suite
  passed, including the existing Identity cases. Exit 0.
- The 16-bit DOS build of all three fixture programs exited 0 after
  implementation. These are host readings. The DOS executables were
  built only.

## Hosted registry readback

The WSL calibration build exited 0 and printed "PASS calibration
fixtures", "PASS calibration capture" and "PASS tcload". The shared
capture readback fixture used a kind 4 route with an installed
Parameters path. Missing canonical data and different canonical bytes
rejected Apply and kept the installed mapping. Matching canonical
bytes exercised deferred Apply and a successful re-Apply. These are
host readings from the fake store.
