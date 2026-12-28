# S1 DOS and 9x ELAN stick decoding and trace ledger

The DOS and 9x ELAN stick path uses the common payload decoder from
the NT PS/2 implementation. Both paths retain their existing framing
and stick event delivery. The trace runner now checks for exact
ledger entries against the frozen bodies. This stage has no expected
differences or compatibility profile bits.

| Check | Reading | Exit |
|---|---|---:|
| PS/2 trace runner, GCC in WSL | All 99 scenarios matched the golden bodies. | 0 |
| Ledger comparator vectors | A listed delta passed. An unlisted delta, a stale entry and a missing scenario each produced comparison status 1. A header-only change passed. | 0 |
| ELAN stick payload, Watcom host | Checked all four signatures across every motion byte pair. A foreign signature was rejected. | 0 |
| Plain ps2test and PS/2 selection of modtest.py, Watcom | The staged fixture passed. The existing suites caught 54 ALPS mutations and one gesture mutation. | 0 |
| VxD test.cmd, Watcom and NASM | The PKG_HID ps2test fixture and the remaining host suite passed. | 0 |
| NT PS/2 host fixtures, MSVC 6.0 and NT 4.0 DDK | tps2pad, talpsmodel (1234 checks), ttpoint (188 checks) and tps2give passed, along with their existing mutation checks. | 0 |
| DOS and plain VxD move-check builds, Watcom and NASM | Linked PLATCORE.BIN, PLATDRV.SYS, PLAT.386 and PLAT.VXD. | 0 |
| Packaged VxD build, Watcom and NASM | Linked RDCHID.VXD and passed its log, keyboard log and DDB checks. | 0 |
| Direct checkout-based test entry points | The default platform checkout is at a different revision. NT hosttest.py and VxD test.cmd stopped at the revision check. | 1 |

The successful Windows builds and tests used the manifest inputs
exported from the exact platform revision. Temporary harness copies
supplied the export in place of the checkout revision check. Normal
stage hashes and the forked-header check applied to the host fixtures.
There was no guest reading.
