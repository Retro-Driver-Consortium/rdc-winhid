<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID coexistence host reading

Record 0007, slice 3, including the revised control code and capability
marker in the same record. The Windows host used Open Watcom 2 and NASM.
The C89 suites ran under WSL with GCC. The platform was the checkout
pinned by `src/platform.commit`. These are host and binary readings.

## Fail-before evidence

- The control-number test initially failed to compile against the old
  header, which exported only Get version. After record 0007 assigned
  Set level write access, the updated test caught the previous access
  bits in function 804h. The corrected code is `8D42A010h`.
- With the previous VxD, the assembled arrival entry did not queue an
  event, the event did not query the supplied DDB, and Init_Complete did
  not query PLAT. The life test reported 20 checks and 3 failures.
- The first standalone coexistence build failed because there was no
  decision source. The revised tests also failed against the first
  implementation, which accepted a null bus service entry, could not
  recognize a defined and clear client bit from version 0122h, and
  accepted a newer bus table. That run reported 31 checks and 3 failures.
- Before the independent registry option read, the revised life test
  reported 68 checks and 2 failures. The registry options neither gated
  the routes nor reached the private control block.
- The log test caught two assertions where an oversized line left a
  fragment in the start head. The header-only answer also checks the
  format version, driver, driver version and both level fields.
- The linked helper test rejected both PLAT-named binaries. Their INT 2Fh
  calls requested 6D41h.

## Passing readings

| Command | Result |
|---|---|
| `src/vxd/test/test.cmd` | RDCHID life 68 checks and control numbers 11, with zero failures. Move-check VxD life 1041, Have Disk 162, Windows 3.x poll recovery 16, HID mouse and options 101, DOS ring 244, DOS loader 69 and core I2C 29 passed. The wheel, capability, init-state, layout, I2C owner and resolver, header, INF and touch-settings checks passed. |
| `src/vxd/test/run.cmd` | 120 checks passed. |
| `sh src/vxd/test/build.sh` | 31 checks passed with `-std=c89 -pedantic -Werror`. |
| `sh src/core/diag/test/build.sh` | 671 checks passed. The Open Watcom VxD compile-only check also passed. |
| `src/dos/build.cmd` and `src/dos/build-win.cmd` | Both passed before and after. SHA-256 matched for PLATCORE.BIN, PLATDRV.SYS, PLAT.386, PLAT.VXD, PLATMOU.DRV, PLATMO12.DRV, PLATWHL.EXE and the temporary PLATINST.EXE and PLATUNIN.EXE. |
| `src/vxd/build.cmd` | Linked RDCHID.VXD. The DDB check found 6D42h and three services. The map passed the controller and USB checks. The image and map had no PLATPS backup filenames or restore routine. |
| `src/vxd/build-win.cmd` | Built RDCMOU.DRV and RDCWHL.EXE. Both linked lookup paths requested 6D42h. |
| `scripts/check-platform-pin.ps1` | Passed for all 73 pinned files. |

The life tests exercised the real assembled entry and the deferred event
with stubbed VMM, PLAT, registry and file services. They checked PLAT
switches via the early profile, the later SYSTEM.INI file and the resident
DOS control block. They also checked that a refused devnode start made
no 8042 command, a newly refused active port was released, and repeated
refusals did not repeat the log line. The touch-pad mode has its own
diagnostic function value so its refusal can occupy a slot alongside the
PS/2 port's refusal.

The pinned PLAT uses version 0121h. The 0122h marker and capability bit 4
are owed by the platform. RDCHID records reason 3 for a present platform
without the required capability combination and reason 10 for absent
PLAT. Synthetic headers exercise reason 11 for a short table or a version
other than the supported one. The live bus-table client is slice 6 and
registry persistence of refusal slots is slice 4. Guest readings on
Windows 95, 98 and Me remain pending.

## Coexistence and arrival corrections

The Windows runs used Open Watcom 2 and NASM with the pinned platform.
The portable suites ran with GCC under WSL. These are host and binary
readings.

### Fail-before evidence

- Reason 11: the standalone suite failed 2 of 31 checks for the message
  used with earlier and later table versions. The Windows life suite
  failed 1 of 151 checks because the refusal slot omitted the interface
  version from VALUES.
- Reason 3: the standalone suite failed 4 of 36 checks. It reported a
  live platform client for an old version, an absent bus export, an
  invalid capability word and an input build with the I2C client bit clear.
- PLAT arrival: the life suite failed 2 of 153 checks. A dispatch during
  an ordinary refresh and a second arrival during an arrival check both
  lost the supplied DDB before Get_DDB could find it.
- WSL with a Windows-drive `PLATFORMDIR` failed to find the pinned
  headers before path conversion. The unset variable already worked
  with the adjacent checkout in this worktree.

### Passing readings

| Command | Result |
|---|---|
| `src/vxd/test/test.cmd` | RDCHID life 153, control numbers 14, move-check life 1041, Have Disk 162, Windows 3.x poll recovery 16, HID mouse and options 101, DOS ring 244, DOS loader 69 and core I2C 29 passed. The wheel, interface, ownership, resolver, layout and lifecycle checks passed. The INF and 36 touch-settings checks passed after the Options row was removed. |
| `src/vxd/test/run.cmd` | 120 checks passed. |
| `sh src/vxd/test/build.sh` | 36 checks passed in WSL from the repository root with `PLATFORMDIR` unset, and with both Windows path separator forms as overrides. |
| `sh src/core/diag/test/build.sh` | 686 checks passed. The Open Watcom VxD compile-only check passed. |
| `src/vxd/build.cmd` | Linked RDCHID.VXD with DDB 6D42h and three services. The map and both log checks passed. |
| `src/dos/build.cmd` and `src/dos/build-win.cmd` | Both move-check builds passed before and after. SHA-256 matched for PLATCORE.BIN, PLATDRV.SYS, PLAT.386, PLAT.VXD, PLATMOU.DRV, PLATMO12.DRV, PLATWHL.EXE and the temporary PLATINST.EXE and PLATUNIN.EXE. |
| `scripts/check-platform-pin.ps1` | The builds verified all 73 pinned files. |

The supplied QEMU fault patch matched the committed bytes. Patches 0003
and 0004 applied in order to files exported from stock QEMU 11.1.2. The
binary SHA-256 matched the recorded [emulator smoke reading](qemu-synpad.md).
