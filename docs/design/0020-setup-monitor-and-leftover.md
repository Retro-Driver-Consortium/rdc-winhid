# 0020 Setup monitor stop and leftover executable

A5 of the NT Setup production-reader plan extends record 0011. Setup
reads the status process during observation and repeats the read at
Apply. It qualifies the installed image by its full path and checks
the installed file snapshot before stopping it. A same-name process
at another path is outside the operation.

The snapshot uses the descriptor length returned by a successful file
security read. The sizing call reserves buffer capacity. A shorter
successful result must produce the same token as an exact sizing call.
A successful read that reports a length of zero, as NT 3.10 does, takes
the length from the descriptor itself and checks it against the
descriptor's extent and the capacity. A failed read, or a length outside
those bounds, holds the file read. The file port has this handling at
the A1 baseline, so the A5 host record is reproduced against a file port
that already carries it. The file port fixture exercises these results,
and the NT 3.1 guest repeats the installed image inspection. The
immediate file route of record 0011 applies the same rule to its read
through the checked handle, which includes the SACL.

On the legacy desktop, use the monitor window and singleton to find
the process. If the window belongs to an image at another path, leave
it alone and hold the transition pending. When PSAPI is unavailable,
use the main image base and full loader path from the x86 process
environment block on x86 NT 3.1 to 4.0: none of them came with
PSAPI.DLL, so without this path their monitor is never found. The NT 3.1 retail kernel accepts
only basic memory information from its virtual memory query. A failed
or ambiguous read holds the transition. On Windows 2000 and later use
the Tool Help scan, including the x86 image on x64.

Module and loader records are written by the process itself, so they
find a candidate but do not bind it, and a mapping can be a secondary
one. Before Apply posts WM_CLOSE or ends a process, the kernel must name
the installed file as the process's primary executable
(QueryFullProcessImageNameA, or GetProcessImageFileNameA on XP) and as
the image mapping at the candidate's main image base
(GetMappedFileNameA), both compared with the drive's device path, and
the image headers there must match the guarded file. Observation runs
the same test, with a guard of its own for the headers, and offers the
stop only when it passes; otherwise it reports the monitor as held.
Before XP the primary executable has no kernel name. There the loader's
path and the headers of the installed file bind the stop: Setup sends a
close request to the monitor's own window and ends nothing that has not
set its release mark, so a false record costs a closed program and no
input. Without this rule an uninstall could never finish on those
systems, because the monitor starts again at each logon. A Tool Help record that names another path
over a process whose primary image or base mapping is the installed
file also holds.

Setup stops a monitor only in its own session. Update and removal
change the one installed image that every session shares. A monitor of
another session whose primary image or base mapping is the installed
file, or one that cannot be qualified, holds observation and Apply
pending, and Setup does not touch it. On NT 4.0 Terminal Server, or
where its product suite cannot be read, the window and the singleton
are per session; there absence holds only if the installed file opens
for writing, which the file system refuses while any process maps the
image. The open writes nothing.

The stop contract is shared with RDCHMON in `src/include/rdchmonstop.h`.
On WM_CLOSE the program waits up to its five-second close window for
its hook to see its own Ctrl release, then sends its final releases.
Only when no injected input is owed does it store the release mark in
its window and exit with the release code. Apply posts WM_CLOSE to the
matching window and waits for the close window plus the release
allowance, ten seconds in all. An exit with the release code completes
the stop. Any other exit, including that of a program without the
contract, leaves the cleanup unconfirmed. Setup ends a program that is
still running only after reading the release mark on the live window
owned by the qualified process, through the handle it qualified with
the right to end it, and waits for that handle. A program without the
mark, without its window on this desktop, or whose window has gone
holds the stop pending. After each stop Setup reads the live state
again.

Before a stop can post WM_CLOSE, APPLY journals it as started together
with the current boot. A stop that posted nothing (no window, no
binding, another session) is journaled back as untouched and the next
run retries it as usual. Once a close may have been posted, only release
evidence from that attempt, within the same Setup run, completes the
stop: the release exit code, or the release mark before Setup ends the
program. Anything else is journaled as unconfirmed with the boot of that
attempt.

The journal cannot tie later evidence to the process that received the
close: in the same boot it may have been replaced by a new instance of
the same image. So a stop journaled as started or unconfirmed in the
current boot holds the transaction until Windows restarts. No later run
in that boot calls the port again, whether the monitor now has no
window, has exited, or runs as a new instance, and a retry cannot turn
the hold back into an untouched stop. Cancellation and recovery that
would reverse the step also wait for the restart, because reversal
would restart the monitor and close the journal. The journal keeps the
requested reversal with the hold, so the first run after the restart
reverses even when it is not asked to again. An interactive run asks
whether to reverse then, not whether to continue. A removal that is forward
only after a verified handback (record 0011) is never reversed; there
the hold only delays it. After a restart the stop runs again as usual, and a second unconfirmed attempt is held
against the new boot. Once the monitor is gone with its release
confirmed, APPLY moves on to the replacement and does not restart the
monitor. Cancellation after the restart reverses the step, and recovery
restores the prior running state from its saved image.

Setup never leaves the old image in use without saying so. When
observation finds the monitor held, the plan is blocked and the summary
asks the user to close the status program in every session and run
Setup again. A stop still in progress at Apply carries the same request,
and a stop with unconfirmed cleanup, whether the program has exited or
is still closing, asks for a restart of Windows before Setup runs
again. This wording is a draft.

During removal launched from the installed SETUP.EXE, when no
independent self-removal is qualified, retire ownership of the exact
installed file and report its relative name locally. This applies to
an originally absent file. Observation records whether this invocation
is the installed Setup image. A separate process loading the file
cannot qualify it for inventory-only retirement. A displaced original
still requires a qualified restoration. Do not queue or retry deletion
of the leftover.

Host fixtures cover absence, graceful exit, an exit with input owed, an
exit without the release code, a window kept past the grace time, a
forced end after the release mark, a mark on a window no longer owned,
refusal, a loader record over another mapped image, a foreign primary
image with a mapping of the installed file, same-name foreign
processes, other sessions, Terminal Server, the rights and handles of
the process calls, the pending stop that completes on continuation,
the unconfirmed stop that waits for a restart, a timed-out close
followed by a retry without the window and an exit between runs, a new
instance after the close, a run that ended after posting the close, two
unconfirmed exits across a restart, cancellation before and after the
restart, the
summary text and the inventory-only removal of the running Setup image.
The status program's own fixture covers the mark and exit code with the
break delivered and with it still owed. Guest readings qualify the
native API behavior.
