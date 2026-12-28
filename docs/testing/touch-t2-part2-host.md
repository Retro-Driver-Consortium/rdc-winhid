<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Touch T2 part 2 host checks

- Ran the guest probe build with `cmd //c` from Git Bash on the Windows
  build host using the MSVC 6.0 VC98 kit. Compilation and linking passed.
  The object was 18082 bytes and the executable was 46592 bytes.
  DUMPBIN reported x86, console subsystem version 5.00, and static
  dependencies on USER32.DLL and KERNEL32.DLL.
- Ran `rdcprobe caps` once on the Windows build host. It decoded the
  VID, PID, usage page and usage for nine HID interfaces and logged
  `RESULT rdcprobe caps found 0`. This host run exercised the probe's
  enumeration and parser calls. It had no device with VID 1209h.
- Ran `src/core/touch/test/host/build.sh` under WSL with GCC 15.2.0
  and Python 3.14.4. The run accepted all 13 gesture scripts, passed 187
  core checks, 1405 descriptor and contact checks, 1201 settings checks,
  17 pad parity fixtures, six parser bounds cases and 72 hybrid touch
  checks. The driver settings map matched all 36 TSV entries. A separate
  invocation of the script validator rejected 12 malformed scripts
  covering invalid commands, argument counts, ranges and number syntax.
- Ran the unchanged `python src/nt/test/hosttest.py` on the Windows
  build host with MSVC 6.0, the NT 4.0 DDK, WinDDK 7.1 and the pinned
  platform checkout. It reported 247 passes, including both RDCTOUCH
  build gates.

The Windows guest capability and input readings remain pending.

## Interleaved hybrid frames

Two cases inserted a pen report between parts of an eight-contact touch
frame. The pen was out of range in one case and in range in the other.
The shared accumulator returned only the four contacts in the second
touch packet. Per-collection assembly returned all eight in order when
the zero-count continuation arrived, and returned the pen frame in both
cases. All 98 hybrid checks passed. The altered parser using one
accumulator failed both interleaving cases. The touch host passed all
434 checks and rejected all 27 altered hosts.

With the DOS and VxD 32-bit layout and Windows NT layout, struct tw_hid
grew from 3736 to 3988 bytes. The WDM device extension embeds two
instances, adding 504 bytes. The I2C touch host embeds one instance in allocated state
on its supporting hosts. No production caller puts this structure on
the stack or adds a static instance. The parser and its callers still
use one output frame at a time.
