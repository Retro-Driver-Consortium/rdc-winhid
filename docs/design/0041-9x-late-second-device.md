## 0041: a second device that Windows binds during a failing first installation (9x)

Status: not accepted, no code. The review of the design found that it can leave a machine worse than today (below); the case stays a known limit.

### The case

Windows gives a second device of the same id the driver from the INF Setup has staged, by itself, also while Setup still runs. When that first installation then fails, the rollback takes the files and the INF away, and the second device is left bound to a driver that is not there. The rollback knows only the devices this run bound.

### Rejected: keep the files

Leaving the component's files, INF and record in place while the rest of the installation is rolled back was tried. Every rollback rule then needs a second form (a file that replaced another, a copy that waits for its rename, a partial copy, a device that appears after the look, the record of an earlier installation), and each one missed leaves a system half one way and half the other.

### Design: take the device back first, then roll back as ever

In `fail()`, on a first installation only (no record before this run) and with no helper job still pending, before `s9x_undo_run`:

1. Read the devices. For each device of a USB component with no prior binding that this run did not bind itself (its `Enum` key is not in the undo journal) and whose live binding is Setup's INF, as the removal's ownership test reads it: the removal's handback for a device with no prior, which is the helper's remove job. Windows detects the device anew at the next start or replug, with Setup's INF gone by then.
2. The entries that hand-back put in the undo journal are dropped again once its job is done, so that the rollback does not restore the binding just taken away. A device that the run itself had already handed back (a failed start) has its `Enum` key in the journal from then: its entries are dropped too.
3. Setup's own INF copies in `INF\OTHER` are looked for once more, as the removal looks for them: Windows may have made one for this device after the last job's look, and a copy left behind binds it again.
4. Then the rollback, unchanged. The record is not kept for these devices.

Where the devices cannot be read, the helper is not there, or a job fails, the device is named ("remove the device in Device Manager and restart Windows", the text the removal already uses) and the rollback goes on: no worse than today. A job that does not end stops the run before the rollback, as every helper job does (record 0033 section 6.1).

A device that Windows binds after the look, while the rollback runs, is not seen. Nothing holds Windows off, and it stays a known limit.

### Tests

Host: a failing first installation with a second pad bound late (no binding left on the removed driver, files and INF gone, no record); the same with the helper absent (named), with the job failing (named, the rollback completes), over an earlier installation (nothing taken back), and every power cut in it, with the rollback checked not to bring a taken-back binding back. Guest: not reachable on demand (the window is the length of one Setup run); host cases only.

### Why it does not hold

- A remove job that does not end sets `helper_pending`, and `fail()` then drops the journal without rolling back: a failure that today is undone whole would stay half installed.
- A matching binding does not show that this run made it. A device with an identical `OEMn.INF` from an installation by hand would be adopted with `prior_none` and taken away.
- The undo journal does not mark which `Enum` snapshots belong to a hand-back. Dropping by key can lose the original binding of a failed start.
- No existing function finds only the INF copies of this run and keeps their deletion through the rollback.

Each has an answer, but together they are a new path through the failure handling of every installation, for a second identical device plugged in during one run of Setup that also fails.
