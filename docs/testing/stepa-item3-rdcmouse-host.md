<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Step A item 3 RDC mouse host fixtures

Ran tests/guests/stepa-readings/run-host.sh on Windows with the
shared E0 guest scripts. All 33 host tests passed.

The fixtures observed a passing RDC mouse verdict when the model
report counter advanced and the RDCHID log showed TCH0 startup after
dynamic load. They observed failures for missing progress, missing
or out-of-order startup, and pointer input in the absent phase.
The default verdict still passed with no loaded-phase progress.

The Windows PowerShell wrapper dry runs selected the expected bases
for both RDC mouse reading names. The runner fixture observed B3R.ON
only in the staged package for the variant b3 boot, with the boot
markers removed afterward. No guest was run.
