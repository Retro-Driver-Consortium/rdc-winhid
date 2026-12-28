# S1 L1 PS/2 toolchain corpus

A single Windows host run compiled the common PS/2 core and replayed
the 99 frozen scenarios using source revision
`6b59f895e61de579684f7ee5b8d20102df990eb5`. The runner compares the
CRLF trace bodies byte for byte, including scenario names, against
the frozen files and the per-build entries in
`src/core/ps2/test/trace/ledger.txt` at that revision. The ledger last
changed at `4aaa40df9fea1ed3a5497aebde4da2de0efd5675` and its blob
is `c8eafe1df3685cd63bdfc99f82b874607b184a49`.
The expanded decision fixtures run in the GCC suite. The L1
executable matrix replays the frozen corpus. This reading, its table and
its hashes stay scoped to that revision and ledger. A later reading at the
S1 candidate revision is in the last section.

| Build group | Compiler | Scenarios matched | Differences from frozen bodies and explanation | Exit |
| --- | --- | ---: | --- | ---: |
| dos9x-plain | Open Watcom 2.0 beta, x86 | 11/11 | 1607 existing ledger hunks in 10 scenarios. D-PS-02 and D-PS-06 through D-PS-08 cover query budgets, Synaptics probing and bounds. D-PS-15 covers AGM contacts. | 0 |
| dos9x-pkg-hid | Open Watcom 2.0 beta, x86 | 16/16 | 1978 existing ledger hunks in 15 scenarios. D-PS-02 and D-PS-06 through D-PS-08 cover query budgets, Synaptics probing and bounds. | 0 |
| nt-legacy | MSVC 6.0 (12.00.8804), NT 4.0 DDK, x86 | 24/24 | 53 existing ledger hunks in 5 scenarios. D-PS-08 and D-PS-15 cover Synaptics resolution and AGM. D-PS-22, D-PS-25 and D-PS-26 cover ELAN companion evidence and tracking. | 0 |
| nt-wdm-x86 | MSVC 6.0 (12.00.8804), NT 4.0 DDK, x86 | 24/24 | 53 existing ledger hunks in 5 scenarios for D-PS-08, D-PS-15, D-PS-22, D-PS-25 and D-PS-26, as in nt-legacy. | 0 |
| nt-wdm-amd64 | WinDDK 7.1 MSVC (15.00.30729.207), AMD64 | 24/24 | 53 existing ledger hunks in 5 scenarios for D-PS-08, D-PS-15, D-PS-22, D-PS-25 and D-PS-26, as in nt-legacy. | 0 |

The native comparison exited 0 with no compiler-specific deltas and
no stale ledger entries. Each fixture executable exited 0. The DOS/9x
builds compiled the common objects with the flat production flags from
`src/dos/build.cmd` and linked them into `wcl386 -bt=nt` console fixtures.
The NT x86 builds used the NT 4.0 DDK types, `/Gz` and `/Zp8`. Both WDM
groups defined `RDC_WDM_PINCH`. MSVC 6.0 has no AMD64 backend, so that
group used the WinDDK 7.1 AMD64 compiler and headers with `/Zp8`. The
measured PE machine values were 014C for each x86 fixture and 8664 for
each AMD64 fixture.

VC6 reported C4007 for the CRT entry point under `/Gz` and used cdecl
for `main`. It also reported C4761 for the conversion of ALPS
`Base + 8` to a 16-bit register address (D-PS-31 and D-PS-32). The
profile bases 0000 and C2C0 keep the result in range.

## Replay

On Windows with Python 3.9 or later, set `WATCOM`, `MSVC6DIR`,
`NTDDKDIR` and `WINDDK71DIR` to the kit roots. Supply a new output
directory and the checkout or export identified by `src/platform.commit`.

```text
python -B src/core/ps2/test/trace/run-l1.py <new-output> --platform <pinned-platform>
```

The runner records compile commands, fixture exits, raw stdout and
stderr, and captures with LF-normalized Git blob IDs for the source and
header inputs in this checkout. It uses the existing simulated
transport, clock and callbacks on the Windows host.

The SHA-256 values below cover each group in filename order. The
hashed bytes for each scenario are its basename in ASCII, one zero
byte, and its CRLF body.

| Build group | SHA-256 |
| --- | --- |
| dos9x-plain | `a399f73505cf1daa2ebf6dee78214bcb167bac7b8055490f74ae922b6748066f` |
| dos9x-pkg-hid | `d9c5e0a33f10644d7a2ab8a66f668a2e3102ee16b7b20a042d36fe976fecb8de` |
| nt-legacy, nt-wdm-x86, nt-wdm-amd64 (each) | `2af039317d5f5f8f691dbe4676eea5a11278673de6699c295f3740baaedb44ce` |

## Reading at the S1 candidate revision

A single Windows host run of the replay command above, with the platform
export pinned by `src/platform.commit`, at source revision
`5a10daf19924136eaa6ff2472e29ccb1b0f8fe13`. That revision changes the
controller drain, resident cleanup and route close, ELAN v4 motion and
optional reply
settlement, Synaptics resynchronization and the ALPS v3 stick read,
and splits the controller ledger rows by decision. The replay used
`src/core/ps2/test/trace/ledger.txt` blob
`f85238a91a7d5c4328f52ff41c777f5c31b17f1d` and the frozen manifest
`golden-sha256.txt` blob `d7fdb26c87c224b80d634371b4f06a9767a28381`.
The commit that adds this section changes no source, fixture or ledger.

| Build group | Scenarios matched | SHA-256 | Exit |
| --- | ---: | --- | ---: |
| dos9x-plain | 11/11 | `7128799cd86a52d9ec2103d4d3c3807e3cf8acb3373e946e1a86b70222143938` | 0 |
| dos9x-pkg-hid | 16/16 | `a2fadc9ddbdf0ca77121aa73227a3a3f928d6016643b599be425ba4c2d5c208d` | 0 |
| nt-legacy, nt-wdm-x86, nt-wdm-amd64 (each) | 24/24 | `ca2e62965d6b91b2da18397362b29df79723ced4404bc83d5ef31c34380a091f` | 0 |

The compilers and flags were those of the reading above. Every body
matched the frozen corpus through that ledger, with no compiler-specific
difference. Here the hashed bytes for each scenario are its file name
in ASCII, one zero byte and the capture body after its header line.
The decision fixtures and mutation matrix for the same revision are
recorded in `s1-ps2-split-host.md`.
