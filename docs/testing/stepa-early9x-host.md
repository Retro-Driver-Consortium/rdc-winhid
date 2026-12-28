<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Step A early Windows 9x and upgrade host checks

The Step A run-host.sh suite passed 38 tests on the Windows host with the
staged shared guest scripts. The fixtures covered base selection, missing
package and rig files, per-boot markers and the upgrade verdict. The
verdict fixtures rejected stale PLAT capabilities, failed Step A items and
incomplete replacement evidence.

A separate scratch fixture used the working early-9x rig and the staged
Step A runners. In local layout, legA.ps1 with GUESTQ_DRYRUN=1 accepted 95,
98fe, 95-rdcmouse, 98fe-rdcmouse, 95-upgrade, 98fe-upgrade, 98se-upgrade
and me-upgrade. Both early guests' media layout and boot argument lists
were checked with image creation and emulator capability detection
substituted. The checks included the short probe name, the 95 shutdown
flag, FE serial routing, device attachment by boot and the SSDT for the
RDC mouse variants.

The whitespace check passed. No guest was started. Wizard completion,
controller disable and re-enable, and the upgrade verdict in a running
guest remain to be observed.

## Guest readings of the early-9x runner

Windows 98 FE: the setup boot of `98fe` did not complete in two runs on the
same staged rig, before and after the runner's setup boot was made to match
the working I2C reading's. The guest desktop showed a New Hardware Found
dialog for an Unknown Device, the desktop template check failed ("desktop-98se
differs"), the setup input was withheld and the guest never sent the setup
completion line. No item was observed. No earlier recorded reading of the
original I2C rig used the 98 FE base, so the FE base and rig need their own
work before this reading can run; it moves to the release matrix, tier H.

Windows 95: one run of `95` produced no result before its time limit. No item
was observed. It also moves to tier H.

The upgrade readings and the `-rdcmouse` variants for 95 and 98 FE were not run
in a guest. They have host readings only.
