# Touch T4.3 I2C model host checks

## Zero-length empty polls

Under GCC in WSL, `sh src/core/touch/test/host/build.sh` passed 187
engine checks, 1405 descriptor and contact interface checks, 1201
settings checks, 17 parity fixtures and 404 touch host checks. All 23
altered touch hosts were detected. Eight stub-QEMU I2C model fixtures
passed. They exercised `empty-poll=0` while contacts were down in mode 2
and after the reset completion, with the interrupt line deasserted for
the empty reads. The suite detected 3 of 3 descriptor changes and all
14 altered protocol models.

Ran `sh src/core/touch/test/host/build.sh` from the repository root
with GCC in WSL. The script extracts the USB model descriptor into
`mtdesc.inc`, then builds and runs `twtest`, `tdescbuild`, `tsettings`,
`tparity` and `ttouchhost`. The run passed 187 parser, gesture and serial
checks, 1405 descriptor and contact interface checks, 1201 settings
checks, 17 parity fixtures across three engines and 404 touch host
checks. Each reported zero failures. The script then ran
`ttouchhost-mutants.sh`, which caught all 23 altered touch hosts.

The final step, `tt4model-mutants.sh`, creates temporary stub headers,
then builds and runs `tt4model` with the I2C model source included.
The baseline passed eight descriptor checks and eight I2C protocol
fixtures, covering both kinds, both report formats and both coordinate
ranges. It also rejected all three in-memory descriptor alterations
for the Input Mode report ID, X usage and Contact Count size.

The I2C fixtures call the model's callbacks with register writes,
repeated starts and reads. They check the interrupt output, RESET
completion (0000h), the default empty poll (FFFFh), and the zero
empty poll (0000h) with and without an input register write. They
exercise feature and input GET_REPORT, mouse deltas, Input Mode 1,
hybrid continuation and parallel reports, invalid frames, queue
saturation, and absolute pointer tip and lift. An empty frame after
two touch contacts reports each identifier and its last coordinates
with Tip clear. Hybrid uses a count of two followed by a zero-count
continuation with the same Scan Time. Parallel uses a count of two
in one report. A second empty frame carries no lift contacts. The
pen property and absolute input on mpen both produce report 5.

After the baseline, `tt4model-mutants.sh` builds and runs each altered
model in turn and requires a protocol assertion failure. All 14 were
caught. These cover two interrupt faults, two empty-poll faults,
missing lifts in each format, Tip left set, both pen input paths,
input GET_REPORT, the absent output register, physical axis metadata,
and both accepting and applying Input Mode 1.

This was a host run through local QEMU stubs. The harness uses the
model's property declaration for the empty-poll default and sets the
stub field for the alternate value. The run did not build QEMU or
exercise board wiring, live QMP, a guest or hardware.
