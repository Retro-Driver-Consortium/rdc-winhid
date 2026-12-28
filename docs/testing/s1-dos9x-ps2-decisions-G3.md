# S1 PS/2 decisions G3

The WSL GCC gate runs the decision fixtures and frozen traces. Each
mutant compiled and failed its named assertion before the restored gate
passed.

| Decision | Change | Test | Ledger entries |
| --- | --- | --- | --- |
| D-PS-27 | ELAN keeps the suffix of a rejected header and consumes a framed invalid payload. | One inserted byte, rejected-header counters, recovery and invalid contact ID. | 0 |
| D-PS-28 | The common model table already carries the NT flags and explicit v1 and v6 exclusions. | Both excluded E7 signatures supply EC bytes that otherwise match Pinnacle. | 0 |
| D-PS-29 | Skipped. The protected DOS/9x fixture asserts one round at fixed offsets. Reset and re-identification requires its command expectations to change. | Pending lane update. | 0 |
| D-PS-30 | V2 command setup and geometry were already shared. The DOS/9x edge latch and NT one-finger policy have named S2 compatibility bits. | Exact pass-through setup, drain count, geometry and edge motion. | 0 |
| D-PS-31 | Shared ALPS classification and command register encoding. Addresses use unsigned 16-bit values and mode exit requires ACK. | V7 transport accepts EA and drops its ACK. The driver declines native mode. | 0 |
| D-PS-32 | Pinnacle and Rushmore use the common V3 setup with their respective geometry, register maps and optional stick setup. | Mock Pinnacle without a stick and Rushmore with a stick, including the high register bank. | 0 |
| D-PS-33 | Dolphin rejects a zero axis before changing sample rates. V7 rejects a failed stick register transaction. | Mock Dolphin geometry, sample rates, clean exit and zero-height refusal. | 0 |
| D-PS-34 | V2 arithmetic was already common. The adapters retain their edge delivery and button merge under named S2 compatibility bits. | BK2 navigation-to-middle transition, coordinates, pressure boundary and release. | 0 |
| D-PS-35 | The sign-zero quirk is a per-model arithmetic bit. No model is enabled without evidence. | Legal -256 motion and a synthetic opt-in with zero and nonzero low bytes. | 0 |
| D-PS-36 | Bare mouse packets on non-DualPoint ALPS preserve ordinary middle-button motion on NT as on DOS/9x. | External middle down, motion without wheel and middle up. | 0 |
| D-PS-37 | ALPS framing shares expiry before receive, the partial gap, bounded suffix recovery and embedded overflow validation. | No-tick deadline, embedded overflow followed by valid pad completion and 41 ms gap. | 0 |
| D-PS-38 | DOS/9x builds can select v3 and v5. Profile heads expire on gaps, framing loss and intervening stick packets, and out-of-range data is ignored. | Later-family PKG_HID fixture covers Pinnacle pair expiry and one-use recovery, range rejection and Dolphin position. | 0 |
| D-PS-39 | DOS/9x builds can select the NT v7 setup, framing and packet decoder. | Later-family PKG_HID fixture covers sentinel, discontinuity, contact cap, idle and signed stick motion. | 0 |
| D-PS-40 | The temporary adapters label the existing NT and DOS/9x pad-stick middle policies until S2. | DOS horizontal cancellation and eight-count detent, NT sub-detent click and twelve-count detent. | 0 |

## Full gates

| Gate | Exit |
| --- | ---: |
| WSL GCC trace and decision fixtures | 0 |
| verify-e2.py nt | 0 |
| verify-e2.py vxd | 0 |
| verify-e2.py pkg | 0 |
| verify-e2.py owners | 0 |
| build-e2-dos.cmd | 0 |
| build-e2-vxd.cmd | 0 |
| test-e2-vxd.cmd | 0 |
| Later-family PKG_HID decision fixture with Watcom | 0 |
| Names, settings and keyboard log checks | 0 |

The frozen replay matched all 99 bodies across both DOS/9x profiles and
all three NT profiles. No ledger entries were needed. The Windows gates
used the pinned platform export. The opt-in PKG_HID decision fixture
selected v3/v5 and v7 with the same common sources. Stock DOS/9x
images keep v2 admission pending Q67 qualification and resident budgets.
The sign-zero model flag was exercised synthetically.

The first NT staging run rejected the two stale pinned PS/2 hashes.
Updating the pinned hash fields while preserving the historical fields
resolved the staging failure. There was no guest or hardware reading.
