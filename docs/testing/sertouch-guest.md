# RDCHMON serial touch on Windows 2000 and XP

All nine checks in `run_desktop_serial.py check` passed on each final
saved reading on the remote emulator. Windows 2000 passed twice in
succession, and XP had a single pass. The same ELO SmartSet tap and drag
played on COM1 in both boots. The control boot had no agent. In the
reading boot, RDCHMON used a seeded verified identity fit and delivered
the tap and drag as mouse events in the logged-in desktop.

The table counts stationary WM_MOUSEMOVE messages inside the control
tap and drag windows, both starting at (128, 96). Each capture also
contains one same-position message before the tap window.

| Guest | Base image | Passing job | Tap | Drag |
|---|---|---|---:|---:|
| Windows 2000 | `win2k-clean.qcow2` | `winhidser-j28-2000-a` | 0 | 1 |
| Windows 2000 | `win2k-clean.qcow2` | `winhidser-j28-2000-b` | 1 | 0 |
| Windows XP | `winxp-base.qcow2` | `winhidser-j25-xp` | 2 | 9 |

The observed explanation is that Windows sends WM_MOUSEMOVE when a window
is shown under a still pointer or when pointer capture or the foreground
window changes. The judge tolerates only moves at exactly the playback
window's start position, with no button events and no cursor movement.

The setup boot installed the E0 poller. The poller started the probe on
the control and reading boots without a keyboard Run dialog. The probe
logged on COM2.

On Windows 2000, setup stalled behind an auto-opened D: Explorer window
in `winhidser-j14-2000-f`. Closing that window fixed the stall. Setup then
stalled behind a restart prompt over an inactive Explorer window in
`winhidser-j25-2000`. Handling the restart prompt and the inactive
Explorer window fixed that stall.

The package was built from the worktree sources at `ab8a221c`.
The source tree is unchanged since that commit. Every SHA-256 value in
`package_sha256` in each saved `result.json` matched the corresponding
staged file.

Earlier readings used packages with other hashes. Subsequent commits
changed the serial driver sources for shutdown rundown and the desktop
reader sources for pending-read buffer handling and the retry window.
Only the final readings are recorded here.

| File | Staged and recorded SHA-256 |
|---|---|
| SDESK.EXE | 4b6ef6665375c4335632cd77f8700c07169be1e546ae9d747db67c00568683ae |
| RDCHMON.EXE | ff15f75283f4c258812e6f6c758a112dbb59e74ee462e0656f0503eb26171021 |

The readings used emulated serial ports and covered the logged-in desktop.
