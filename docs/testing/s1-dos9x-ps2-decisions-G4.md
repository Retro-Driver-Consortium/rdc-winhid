# S1 PS/2 decisions G4

The WSL GCC gate runs the decision fixtures and frozen traces. Each
mutant compiled and failed its named assertion before the restored gate
passed.

| Decision | Change | Test | Ledger entries |
| --- | --- | --- | --- |
| D-PS-41 | Common reset reports ACK, BAT and ID separately and discards a bounded failure tail. Direct NT and ALPS require complete reset. | Valid reset, bad BAT with late replies, missing ID and refused reset on NT and DOS-shaped hosts. | 0 |
| D-PS-42 | Common verified wheel and Explorer negotiation with explicit probe or restore goal and ID fallback. | NT and DOS-shaped transcripts covering Explorer, refusal and rollback to wheel. | 0 |
| D-PS-43 | Added the bound relative-parameter hook and checked F3/E8/E6/F4 application. | Owner/default settings and refusal of each setup byte on NT and DOS-shaped hosts. | 0 |
| D-PS-44 | TrackPoint E1 probing uses the shared detector on a granted direct or logical guest route. | Inactive grant, Explorer suppression and direct/guest JYT firmware replies. | 0 |
| D-PS-45 | Common relative framing expires partial packets and distinguishes isolated BAT/ID from a legal AA header. | Both host profiles cover AA data, idle BAT, explicit reset and unsigned time wrap. | 0 |
| D-PS-46 | Common decoder uses NT overflow and retains buttons 4/5 across extended wheel and pan packets. | Standard axes, IntelliMouse signed wheel and Explorer extra-button and tilt behavior. | 0 |
| D-PS-47 | The temporary pointer seam uses one bound output path for pad and relative pointer records. | Both host profiles see X/Y, wheel, pan and five-button state and reject an unbound sink. | 0 |
| D-PS-56 | The shared pad probe retains typed identity, protocol version and outcome with independent wire counters. | Unsupported ALPS signatures retain identity and refusal through cleanup. | 0 |
| D-PS-57 | Typed diagnostic hook publishes probe outcomes and independent wire counters to the adapters. | NT and DOS-shaped test sinks validate metadata, invalid event and saturation results. | 0 |
| mouse.c (58) | Extracted common relative setup, framing and delivery. Direct NT binds its decoder and filter NT restores the i8042prt owner mode. | Whole Explorer setup, held buttons during wheel/pan, BAT resync and failed owner restore in both host profiles. | 0 |

## Skipped decisions

| Decision | Required controller work |
| --- | --- |
| D-PS-48 | In dos9x/ps2.c, grant and quiesce an exclusive guest transaction. Bind real Synaptics and ALPS v2 wire framing and update the protected transcript. |
| D-PS-49 | In dos9x/ps2.c, bind route quiesce, companion claim and give-back ordering around the existing companion selection hook. |
| D-PS-50 | In dos9x/kbc.c, put the status/data read and the foreign-input sink under one controller owner. |
| D-PS-51 | In dos9x/kbc.c, replace the single ACK read with bounded ACK/refusal/resend handling and stale-input routing. |
| D-PS-52 | In dos9x/kbc.c, preserve keyboard bytes and fail ambiguous command-byte reads on all profiles. |
| D-PS-53 | In dos9x/kbc.c, bind transaction begin/end and checked CCB rollback. |
| D-PS-54 | In dos9x/ps2.c, bind scheduling and polling to the IRQ/watchdog lifecycle and existing mode-preserving rate setup. |
| D-PS-55 | In dos9x/ps2.c, bind owned claim/release, IRQ rollback and reset notices. |

The DOS controller still needs to adopt the common relative setup,
framing and delivery from D-PS-41 through D-PS-47. The WDM filter uses
the shared relative setup to restore i8042prt's saved mode, rate and
resolution. i8042prt continues to frame and decode its relative bytes.
The filter uses the shared ACK/BAT/ID check within its existing
synchronization budget. Its receive path still needs a
bounded deferred BAT/ID transaction. Catalog signatures with host
context currently use the serialized S1 adapter binding.

The DOS lane handoff also specifies D-PS-03, D-PS-09, D-PS-11 and
D-PS-29. No guest or hardware runs were performed.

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
| WinDDK71 WDM x86 compile | 0 |
| WinDDK71 WDM amd64 compile | 0 |
| WDM host dispatch fixture | 0 |

The WSL GCC trace replay matched all 99 frozen bodies with no ledger changes.
The reset fixture sends a failed BAT followed by late AA and 00 replies
and verifies that probing stops before the next family.
The Windows gates used the pinned platform export. WDM checks compiled
with the WinDDK71 x86 and amd64 compilers. The filter fixture caught a
mutation that admitted bytes without a proven AUX source into history.
