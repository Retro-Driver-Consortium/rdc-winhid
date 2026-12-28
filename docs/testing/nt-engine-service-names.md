<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT gesture arithmetic and service display names

The original NT engine failed the new checks for clamping HID reports,
initializing full-width ranges, forming centroids, bounding extreme
scroll and pinch motion, and converting large jumps to detents. The
old child INFs failed their package checks and the package-wide service
name check.

The focused host run passed the engine fixture and caught all 20 new
arithmetic mutants. The fixture compared ordinary distances and signed
detents with the old formulas and checked repeated extreme frames,
bounded runtime, and remainder retention. The PS/2, ALPS, legacy and WDM
HID, SMBus pinch restart, and WDM input fixtures passed.

The names check accepted the corrected packages and rejected each
planted service name disagreement in an INF, REG or REGINI package.
The settings check passed.

The NT 4.0 x86 and WDM x86 and amd64 engine objects compiled. Their
external symbols contained no C runtime or 64-bit arithmetic helpers.
The original WDM amd64 object referenced memcpy.
