# Touch T1 host tests

Paths in this record are those before the layout move of record 0001, section 20; see docs/provenance/path-map.txt.

Run on the tree of commit 9d8c4e8 (the host files are unchanged by the commits after it that touch only documents). Ran `wsl sh src/touch/test/host/build.sh` from the repository root using
GCC 15.2.0. The script extracted the descriptors from the checked-in
`dev-mtouch.c` and ran the TOUCHWIN suite, descriptor and contact interface
tests, settings checks, and the shared pad fixtures.

```text
187 checks, 0 failed
descriptor and contact interface: 1405 checks, 0 failed
settings: 1201 checks, 0 failed
pad parity: 17 fixtures compared across 3 engines, 0 failed
```

The descriptor test walks the input collections with signed logical
bounds, checks the absolute mouse layout through the TOUCHWIN parser,
and rejects a two-byte logical maximum of -1 for absolute X and Y.
The encoder tests decode the reports by their parsed bit offsets and
recover the original motion and wheel and pan counts after draining
the pending fields. The contact interface test checks click release
with ticks 10 ms apart. The settings check covers names, defaults,
types and bounds, including the separate HoldTime off value and
nonzero clamp. The pad fixtures assert callback values and times as
well as totals. The observed differences are recorded in
[the pad parity table](../design/0002-supplement-touch-pad-parity.md).

Each temporary mutation was compiled and run in isolation, then removed.

| Mutation | Observed failure |
|---|---|
| Insert a Z usage between the absolute X and Y usages | The ordered usage list check failed. |
| Write descriptor byte 1 before returning zero for a short buffer | The buffer sentinel check failed. |
| Restore subtraction of the signed sign bit in the parser | A 32-bit GCC build with undefined-behavior sanitization failed on the four-byte minimum with signed overflow. The same build passed with the corrected parser. |
| Set the ScrollStep table minimum to 1 | The settings bound check failed on the ScrollStep row. |
| Encode the absolute X and Y Logical Maximum as `0x26 0xFF 0xFF` | The WSL build exited 1. The strict test walker read the maximum as -1 and its signed range check failed; the arrived parser converts the maximum back to unsigned, so its two axis checks still pass. |
