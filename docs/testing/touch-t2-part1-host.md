<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Touch T2 part 1 host checks

Ran on the Windows build host with WinDDK 7.1, MSVC 6, the NT 4 DDK and
the pinned platform checkout. The touch fixture suite ran under WSL with
GCC 15.2.0.

- python src/wdm/build.py built x86 and amd64 RDCTOUCH.SYS with clean
  link maps. The 42 x86 imports passed the WDM 1.0 allow list and the
  Windows 2000 kernel and HAL tables. The 40 kernel and HAL imports
  were present in the WinWDM surface and coverage inventories. The 35
  amd64 imports passed the XP x64 kernel and HAL tables and the Windows
  7 x64 WDK import libraries.
- python src/nt/test/hosttest.py reported 247 PASS results, comprising
  the 245 baseline results and the two RDCTOUCH build gates. The x86
  rebuild reproduced the import handoff byte for byte.
- src/core/touch/test/host/build.sh passed 187 core checks, 1405
  descriptor and contact checks, 1201 settings checks and 17 pad parity
  fixtures. The WDM settings map matched 36 TSV rows.
- The same touch host run passed 6 parser bounds cases and 72 hybrid
  touch checks. The parser accepted a 1024 x 1-bit Input item, a
  256 x 8-bit Feature item and vendor Features of 4097 and 65535 bits
  with their expected report lengths. It rejected Report Count
  FFFFFFFFh, cumulative offset overflow and report size times count
  overflow within a two-second limit per case.
- In an earlier host run, a temporary build of the 255-count parser
  failed the valid-count case, and a build with both guards removed
  failed all three rejection cases. A single WSL host timing of a
  temporary fixture with the earlier parser measured 0.093 CPU seconds
  for 10000 descriptors with 4096 tracked fields each.
- The synthetic hybrid fixture checked two- and three-packet frames,
  contact IDs, confidence filtering, coordinates, width and height,
  the Scan Time field, Contact Count Maximum of ten and the generated
  Device Mode report. Scan Time is represented in the parsed report
  layout. The assembled frame has no Scan Time field.
- python src/wdm/test/timports.py passed 3 cases with hand-built PE32
  images, including rejection of an empty directory and one whose
  declared extent ran past section data.
- scripts/check-platform-pin.ps1 passed for all 55 pinned files.
- python src/wdm/test/tids.py passed 15 INF binding and policy cases.
  The shipped ID matched in all five Models sections. The in-memory
  checks rejected a wrong, missing, duplicate or test-only ID, a native
  install on a fallback section, and the removal or wrong install
  target of either Windows 7 workstation section. They also rejected
  swapped service targets, the fallback AddReg target on the Windows 7
  path and reversed automatic values on either path.
- The INF's 38 shared DWORD defaults matched the TSV. The two
  TouchNativeAuto values matched the fallback and Windows 7 workstation
  policies. The generated test INF added both test-only IDs and the
  TWCTL null-install entry in each section.

Guest installation, Windows HID parser and input readings, and
measurements from the physical panel are pending. Runtime cases still
owed include repeated Start before stop or removal, restart after stop,
suspend with an in-flight URB, a gesture release across D0, pipe reset
and retry exhaustion, malformed native reports, and standalone and
composite stop and removal. The import inventory check
does not establish worker-thread or pipe-reset behavior on the later
WinWDM and Windows 98 paths.
