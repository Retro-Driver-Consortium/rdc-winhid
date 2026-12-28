# S1 DOS and 9x PS/2 decisions G1

The quick gate runs the decision fixtures and compares GCC host traces
from WSL against the frozen scenarios. Each recorded mutation compiled
and failed at its decision fixture. Ledger counts describe each
decision's snapshot. If a later decision changes an overlapping hunk,
the later snapshot records the new exact hunk.

| Decision | Change | Test | Ledger |
| --- | --- | --- | --- |
| D-PS-01 | Bind the DOS engine via the adapter and the NT engine via the caller's embedded state. Route common pointer output through a checked sink. The temporary hooks use the serialized pad context and the legacy pointer callback. | Two independent instances, exact pointer fields and a missing sink. Restoring null-sink admission failed the fixture. The 99 scenario bodies matched. | 0 |
| D-PS-02 | Use the 50 ms per-byte query budget in both profiles. The synchronous hook reports ACK, refusal and timeout through the existing adapter bindings. | Four-byte reply, partial timeout and no read after NACK. The DOS-only 30 ms mutation failed. | 2358 DOS/9x read-budget deltas |
| D-PS-03 | Skipped. The controller owns the initial F5/F6 and performs its own relative rollback in lane-owned ps2.c. | Pending controller ownership change. | 0 |
| D-PS-04 | Keep the common full protocol reset and clear the adapter stick, edge and button history before binding a new engine. DOS wire totals survive. | Reprobe with seeded motion, contact and partial packet state. Keeping stick state failed. | 0 |
| D-PS-05 | Count complete classified wire packets, delivered contact frames, and framing errors separately. A discarded partial DOS packet counts as one error. Valid frames with ignored payload still count on the wire. | ELAN malformed candidate, missing contact ID, status frame and partial packet gap. Restoring pre-validation counting failed. | 0 |
| D-PS-06 | Reset after the initial knock and require valid BAT, ID and sliced identity. Gate absolute mode on the model bit and accept modern extended capabilities without legacy magic. | Modern and old identity, invalid sliced signature, old format, and reset timeouts. Omitting the sliced magic check failed. | 3448 current hunks, including timing changes that supersede 1883 D-PS-02 hunks |
| D-PS-07 | Apply the Q01 version and Q10 flag gates to both profiles. Clear impossible Q09 button counts. | Board flag, firmware threshold and button count bounds. Disabling the board query for 8.1 failed. | 2805 current hunks, including timing changes that supersede earlier hunks |
| D-PS-08 | Retain resolution and the 8.1 minimum exception in shared probing. Validate each axis and deliver Y in the declared coordinate interval. | 8.1 with four requests, mixed valid and invalid axis bounds, resolution and actual DOS engine coordinates. Removing the 8.1 exception failed. | 777 current hunks, including NT resolution reads and DOS/9x coordinate changes |
| D-PS-09 | Skipped. The lane-owned ps2test.c requires C1 in the cases this decision changes to C5. | Pending update to the owned fixture expectations. | 0 |
| D-PS-10 | Recognize both ClickPad capability bits and combine physical buttons with the XOR press. | Two-button capability, physical left and right, and XOR press. Restoring XOR-only decoding failed. | 0 |
| D-PS-11 | Skipped. The wrapped enable requires a callback after the host F4 in lane-owned ps2.c. | Pending controller callback and guest-enable failure fixture. | 0 |
| D-PS-12 | Decode wired stick buttons using the capability and validity gates. Read held stick buttons from the DOS delivery shim so release follows the same route. | Right, middle click and release, plus missing validity flag. Disabling advertised wired-button handling failed. | 0 |
| D-PS-13 | Map the Synaptics saturation sentinel on both axes and deliver contacts through a checked temporary adapter hook. | Both sentinel axes, beyond-sentinel wrap and malformed frame input. Removing the X sentinel mapping failed. | 0 |

The S1 hooks use native, serialized binding contexts for engine and
pointer delivery, relative read budgets for the synchronous transport,
and typed contact arrays for engine delivery. The 0012f cookie,
deadline and byte-record interfaces remain to be integrated. Reset
reply handling covers the bounded Synaptics probe sequence here.
Controller-wide late-reply quarantine remains under D-PS-41.

## Full gates

| Gate | Reading | Exit |
| --- | --- | ---: |
| GCC WSL trace and decision fixtures | 99 scenarios across five builds replayed with the ledger. | 0 |
| verify-e2.py nt | NT PS/2 host fixtures and mutation checks. | 0 |
| verify-e2.py vxd | Plain Watcom fixture, 54 ALPS mutations and one gesture mutation. | 0 |
| verify-e2.py pkg | Packaged Watcom PS/2 host fixture. | 0 |
| verify-e2.py owners | Ownership, resolver and I2C interface host fixtures. | 0 |
| build-e2-dos.cmd | DOS flat driver and Windows 3.x/9x VxDs linked. | 0 |
| build-e2-vxd.cmd | RDCHID.VXD linked. | 0 |
| test-e2-vxd.cmd | Packaged PS/2 fixture and full VxD host checks. | 0 |

The plain VxD host gate initially exited 1 because its staged compiler
command omitted the shared include directory. The rerun after adding
that directory exited 0. The names, settings, keyboard log, changed
file text and Git whitespace checks also exited 0.

The host and build gates used the pinned platform export. There was no
guest, hardware or native NT driver image run.
