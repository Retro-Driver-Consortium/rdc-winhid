# RDCTSER host and build record

The legacy NT build produced RDCTSER.SYS from the pinned platform inputs,
using the same compiler and NT 4.0 DDK as RDCHIDI.SYS. The image is 83968
bytes. Its 41 imports match the image allow list and occur in the separate
kernel and HAL export inventories for NT 3.1 RTM, NT 3.1, NT 3.5, NT 3.51
and NT 4.0. The build also checked the image's map, alignments and NT 3.1
header versions. The three existing legacy images and their six WDM builds
were rebuilt. Each has the same import set as its build from the starting
revision.

| Check | Exit | Observation |
|---|---|---|
| `python -B src/nt/test/tser.py <scratch-output-directory>` | 0 | The stubbed serial device exercised a busy port, a missing port followed by a successful open, a setup failure, port path override, 8N1, DTR, RTS, and the configured 50 ms read timeout. A partial timeout read and its continuation carried an ELO contact to the engine. Additional cases inserted a short empty timeout, a recovered line error or a 250 ms gap before the continuation. Only the short timeout allowed the packet to complete. The two altered copies that retained partial framing failed the corresponding cases. An empty timeout drained the pending button release. The fixture exercised both output adapters and shutdown with a blocked read, followed by unload. The original mock released the blocked read when the join started. The close-rundown fixture below supersedes that shutdown model. |
| Altered copies in the same fixture | 1 each | The fixture rejected an altered timeout and omissions of the thread join, engine tick, pointer sink and key sink. |
| `python -B src/nt/test/hosttest.py --legacy-only` | 0 | The four legacy images passed the staging, alignment, version, map and import checks. |
| `python -B src/nt/test/stage.py` | 0 | The staging script verified 129 file hashes. |
| `python -B scripts/check_settings.py` | 0 | Both registry installation files supply the settings the serial driver reads. |
| `python -B scripts/check_names.py` | 0 | The two installation files agree on the service display name. |

The serial fixture uses simulated serial and class devices. Class port
enumeration, installation, real port timing and pointer delivery still
need readings on NT guests or hardware. The serial control device and
diagnostics ring belong to task 5t.11.

## Stock ports and reader recovery

The four rebuilt legacy images passed the kernel and HAL export checks.
RDCTSER still has 41 imports, all on its allow list. Before and after
comparison found the same stock port bases and import sets in RDCPS2,
RDCSMB and RDCHIDI. The RDCTSER fixture found the stock bases in the
rebuilt image and rejected the previous image with its image-specific
port names. Staging verified 129 hashes.

The fixture checked DTR and RTS control with handshake and abort-on-error
disabled, and the purge of both serial queues. After a line read error,
it observed a communications status query and further reads delivering
an ELO contact. A failed status query ended the reader. During shutdown
with an ELO drag held down, the reader emitted button-up before it
closed the serial handle and unload removed the ports. Altered copies
that skipped recovery or omitted the engine reset each failed the
fixture. This is a host reading. Delivery through PointerClass0 on
NT 4.0 still needs a guest or hardware reading.

The repeated line-error fixture saw a 50 ms stop-event wait after the
second and third recovered errors. After good reads, the next isolated
error recovered without a wait. The baseline exited 0 and all eight
altered copies exited 1, including the copy with the wait removed.

## Serial input and diagnostics

Reviewed the serial reader, input sinks and status replies on the build
host. Removed two shared NT keyboard routing messages triggered by key
activity. The routing search and its retries still run.

The refreshed log-key inventory passed the standalone gate and the
gate with the pinned platform inputs. The VxD build passed its object
and keyboard log checks. NT staging checked 129 files, and RDCTSER,
RDCPS2, RDCSMB and RDCHIDI passed their legacy builds and import checks.
The NT serial host fixture passed and rejected all seven altered
copies. The Win32 suite passed and rejected all six altered serial
copies. The settings and names checks both passed.

## Early NT serial diagnostic replies

The serial fixture exercised terminal open, configuration and read
failures with stubbed serial and registry calls. Each returned reason 55,
"serial touch port could not be opened, configured or read", with the
system status and configured COM number. The fixture reopened
Diagnostics with the reader disabled and saw the previous refusal with
its current-start bit clear, including when the stored record was
extended to the 512-byte wire limit.

A stream-mode panel configured with `auto` returned no bytes for more
than a simulated minute. Diagnostics contained no refusal and wrote no
registry record. Status showed PRESENT with ACTIVITY_UNAVAILABLE and
SERIAL_STREAM_UNVERIFIED, with the fault bit clear. List devices showed
STOPPED with reason zero. An altered reader that refused the port after
10 s failed the fixture. In a separate run, touch frames arriving after
the same idle period selected the protocol, cleared a refusal from an
earlier open failure, and reached the engine.

The fixture checked level 0 with persistent refusals, live level changes,
a short log reply with the required size, the full 8 KB ring in order,
and the 2 KB head with its beginning preserved after ring overflow.
It read device evidence, Status rows, touch information and contacts,
and exercised configuration read and reload on 811h. It verified the
input port and control names in the linked image. The control reply
fixture calls the serial provider with stubbed kernel operations. The
control device open and access checks on the installed serial image
remain part of the guest reading.

The legacy NT builds and the supported WDM targets passed their import
and map checks. RDCTSER matched the 54-entry allow list and all entries were
present in the NT 3.1 RTM, 3.1, 3.5, 3.51 and 4.0 export inventories.
Staging verified 137 hashes. The log-key, settings and names checks passed.
The serial fixture baseline exited 0. All seventeen altered copies
exited 1 at their expected checks. Task 5t.11-R remains open.

## Serial close rundown and debugger output

The host fixture completed a pending read and a pending setup request
with STATUS_CANCELLED only when the closer closed the serial handle.
It verified a successful reader exit and no additional request on the
closed handle. In the exit race, the reader was held just before taking
the handle as it unwound a terminal read failure. The closer took and
closed the handle, and the reader exited with the close count still one.
An altered copy that omits the closer's ZwClose is checked on every run.
The same blocked-read case built with an earlier reader reached shutdown
and exceeded the eight-second harness timeout.

The SerialDevice override model leaves a read pending through cleanup.
It simulates expiry of the five-second reader wait and checks that
shutdown returns with the reader and its state intact. It also checks
unload without a preceding shutdown. The unload callback stays active
after the timeout with the engine, registry path and devices still in
place. It completes teardown when the fixture releases the read.
Both paths check their messages in the NT host log.

The pinned host initialization and logging bodies ran with a fixture
registry value of DebugPort=0x3F8. RDCTSER issued zero raw UART reads and
writes. The kernel debugger, the pinned host ring and the RDCTSER ring
received the marker. The altered copy omitted the registry query
redirection and exited 1 after measuring seven UART writes during
initialization and 28 while logging, with zero debugger lines.

The exact legacy import list grew from 54 to 56. NtCreateEvent and
NtWaitForSingleObject let the kernel-mode system reader submit requests
with a separate completion event and wait outside the submission gate.
The two native entries are in all five legacy export inventories.
ZwClose already appears on the allow list. These fixtures observe host
simulation. Actual serial cleanup and pointer delivery require a guest
or hardware reading.
