<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Calibration core host tests

- `tcalib` (`src/core/calib/test/build.sh`) ran under WSL gcc with C89 and
  pedantic warnings as errors, and again under the undefined behaviour
  checker. It runs every row of the record 0013 section 6.2 fixture table,
  the 64-byte record codec and 76-byte seal against fixed golden bytes,
  mode 2 and mode 4 record damage with recomputed CRCs, the area and
  determinant limits at and one past the bound, division ties of both
  signs, the odd-pair inverted tuple edge, residual limits per axis, the
  retry target for ties and non-ties, and blank tuple apply.
- The fixtures were first run against stubs and failed; the review fixes
  were added as fixtures first and failed on the earlier code until the
  rounding order and the signed intercept product were corrected.
- The Open Watcom 16-bit build of `tcalib`, `tcap` and `tcload` (large
  model, warnings as errors) was run under DOSBox-X: each printed its PASS
  line (emulator reading, single). No guest was used.
