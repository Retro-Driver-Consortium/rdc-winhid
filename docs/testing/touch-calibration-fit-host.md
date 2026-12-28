<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Touch engine affine calibration host checks

The fixtures ran under WSL with GCC 15.2.0.

- Before the engine change, the affine fixtures ran with the original mapping
  and a temporary installer stub. The run exited 1 with 99 failed checks,
  including display coordinates that differed from the affine expectations.
- The engine fixtures cover identity, inverted X, swapped axes, both inset
  examples from record 0013 section 6.2, and clipping at each end. They
  exercise the tracker, pen and absolute mouse paths, record rejection and
  reset to mode 0. The legacy comparison produced identical 2080-byte
  event streams for the existing fixtures.
- `sh src/core/touch/test/host/build.sh` exited 0 with 359 core
  checks and the legacy comparison, plus the existing host suites and
  mutation checks.
- `sh src/core/calib/test/build.sh` exited 0. The calibration arithmetic,
  capture and load fixtures passed.
- A freestanding GCC link of the mapping objects reported no undefined
  symbols. The native driver images were not built in this host run.
