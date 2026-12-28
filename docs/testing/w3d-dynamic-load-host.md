# RDCHID dynamic load host readings

The lifecycle fixture builds the RDCHID control and PnP paths against
mock VMM, Configuration Manager and platform services. It runs the I2C
client against a client-free PLAT bus table. These are host readings.

| Scenario | Host reading |
|---|---|
| PLAT already loaded | Dynamic init queues the check. The deferred callback starts the core, registers the I2C client and scans the controller inventory. |
| PLAT absent at load | The check records reason 10. At the lookup bound the standalone core stops polling. A later PLAT notification resumes it without reinitializing the core. An intervening refresh leaves pairing to the ready core. |
| PLAT present without BUS | PS/2 remains eligible but there is no active input function or consumer. I2C records reason 3 for the missing export, the standalone poll stops, and 1Ch succeeds. |
| Initial priority event refused | The retry timeout wakes deferred pairing. If the timeout allocation also fails, 1Bh unwinds and fails. A later 1Bh can arm the timeout. |
| Priority event and successor timeout refused on a retry tick | An early refresh leaves the client unregistered and takes no PLAT image reference. The first tick ends the startup window, records system refusal reason 61 in the refusal record and pairing snapshot, and leaves both client state and image-reference counts unchanged. 1Ch succeeds after diagnostics drain. |
| Appy event and fallback timeout refused after successful 1Bh | The startup window ends immediately with system refusal reason 61 in the refusal record and pairing snapshot. No startup event or timer remains. 1Ch succeeds after diagnostics drain. |
| PLAT re-arrives after terminal startup refusal | Appy and retry timeout allocation failures leave reason 61 and no pending startup. After allocations recover, a PLAT notification clears the refusal and opens a fresh startup window. The deferred check starts the core, registers the I2C client and scans inventory. |
| Devnode starts before dispatch | CONFIG_START starts the core. The queued check reuses it and pairs the I2C client. |
| Devnode starts before dispatch, then Appy and retry timeout allocations fail | The ready core retains pending pairing. After allocation recovery, ordinary polling requeues the check, registers the I2C client and scans inventory. |
| Devnode registered but unstarted, or mouse CONFIG_START refused without a PM client | The deferred callback starts the core. A later successful CONFIG_START reuses it. |
| Coexistence refresh before dispatch | The refresh preserves queued startup and defers client registration. The queued check starts the core, pairs the client and scans inventory. |
| Poll timer initially refused on Windows 95 and Windows 98 paths | I2C pairing reports reason 61 and startup remains pending. The retry timer recovers the core and clears the refusal when the poll timer succeeds. |
| Poll timer and guarded-check retry timeout refused | The failed deferred start ends with system refusal reason 61. No startup event or timer remains. 1Ch succeeds after diagnostics drain. |
| Poll timer refused through the bound | The image retains reason 61 in the refusal record and pairing snapshot. It schedules no more startup work. |
| Every function declined | A refresh stops the previously paired client and quiesces the standalone poll. |
| Devnode starts after quiescence | CONFIG_START resumes polling with PLAT still absent. |
| Dynamic exit | 1Ch vetoes pending priority startup, pending Appy startup, a startup retry timer and active polling. It succeeds after the normal lifecycle quiesces a standalone image. The arrival fixture also covers cancellation of a pure PLAT retry on exit. |

The terminal allocation cases that exercise 1Ch send no intervening
control message before checking refusal and wakeup state. The fixture
calls the real I2C readiness and suspension routines from the mock core
entries. Inventory scans exercise the readiness gate in the real client
code. The PnP-first allocation fixture restores allocations and advances
the ordinary poll timer to check for client registration and an inventory
scan.

## Results

| Command | Reading |
|---|---|
| `src/vxd/build-386.cmd` | Built RDCHID.386. |
| `src/vxd/build.cmd` | Built RDCHID.VXD. Platform pin, map, log and DDB checks passed. |
| `src/vxd/test/test.cmd` | RDCHID life passed 4176 checks. The move-check life suite passed 1084 checks. The full command exited 0. |
| `sh src/vxd/test/build.sh` | Coexistence passed 42 checks. Static gate and platform qualification cases passed. |

Guest and hardware readings remain open.
