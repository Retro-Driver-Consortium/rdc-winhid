# I2C touch pointer installation on Windows 98 and Me

Ran on the Windows build host with Open Watcom 2, NASM and the platform
pin `cd090b2` recorded in src/platform.commit for this run.

- The DOS and Windows move builds produced PLAT.VXD, PLATMOU.DRV and
  PLATWHL.EXE. The Windows build compile-checked PLATINST and PLATUNIN.
- The platform pin check passed for 73 referenced files.
- The 9x host gate passed, including 162 Have Disk checks, the three
  startup-entry checks and the three package-INF checks. The optional
  snapshot header comparison was skipped.
- The I2C-only and full module suites passed. Each ran 98 I2C checks.
  The full suite caught all 54 ALPS mutations and the single PTP mutation.
- The rig's mouse staging helper compiled and linked. The 98 SE, Me and
  98 SE debug dry runs checked their inputs and printed `dry run ok`.
  The guest readings below cover mouse binding and gesture delivery.

## Native wheel and first-touch order (earlier build)

This build used the Win16 task lookup. The process version wheel routing
section covers the current PLATWHL. Ran on the Windows build host with
Open Watcom and NASM.

- The 9x host gate passed. The wheel test covered Windows 95, 98 and
  Me version selection, unavailable native delivery, legacy focus, both
  notch directions and Invert. The mock USER receiver recorded movement
  before the button flags for absolute and relative events, with one
  callback for events containing only movement or a button transition.
  The optional snapshot header comparison was skipped.
- I2C-only and full module tests passed with 101 I2C checks each. The
  full run caught 54 of 54 ALPS mutations and the PTP mutation. Both
  runs verified the staged layout hashes.
- The platform pin check passed for 73 references. The DOS and Windows
  move builds passed, including the DOS and VxD link checks and the
  installer compile checks.
- Compared the NE resources and import fixups with the earlier 9x rig
  binaries. Resources matched. PLATMOU's imports matched. PLATWHL
  added Win16 LoadLibrary, FreeLibrary and GetWindowTask imports.
  The generic thunks and ToolHelp task query are resolved at runtime.
- Checked the retail Windows 98 SE and Me exports for the four KERNEL
  generic thunks, GetVersion, USER32 mouse_event and GetGUIThreadInfo,
  Win16 GetWindowTask and ToolHelp TaskFindHandle. The gesture rig
  had not yet run on this build.

## Process version wheel routing

A reported Windows 98 SE guest reading of the previous build saw
WM_MOUSEMOVE before WM_LBUTTONDOWN on the first tap. The focused
Win32 probe received pointer, button and Ctrl events, but no
WM_MOUSEWHEEL for two-finger scrolling or Ctrl+wheel pinch.

Ran the follow-up on the Windows build host with Open Watcom 2, NASM
and platform pin `3c90c02`.

- The 9x host gate printed `Win16 wheel route and mouse event order PASS`
  with the five expected process version cases. All 162 Have Disk
  checks passed. The optional snapshot header comparison was skipped.
- The I2C-only and full module suites each passed 101 I2C checks.
  The full suite caught 54 of 54 ALPS mutations and the PTP mutation.
- The platform pin check passed for 73 files. The Windows move build
  built the wheel helper and mouse drivers and compile-checked both
  installers. The subsequent DOS move build passed the capability
  and link checks and left PLAT.VXD beside the Windows outputs.
- Checked the retail Windows 98 SE and Me exports for
  GetWindowThreadProcessId and GetProcessVersion. The retail generic
  thunk code confirmed the argument order and mask direction. Mask
  1 converts the final far pointer for GetGUIThreadInfo and
  GetWindowThreadProcessId. Mask 0 is used for GetVersion,
  GetProcessVersion and mouse_event.

## Windows 98 SE and Me guest readings

Single emulator run per row on QEMU 11.1 i440FX with `dw-i2c-pci` at
00:15.0 and `i2c-hid` (`mtouch`). The rig staged PLATMOU as
`PLATMOU.INF` does. The build used rdc-platform-drivers `3c90c02` and
rdc-winhid `bcd3f67`.

| Guest | PCI class (device ID) | Gestures passed | Model reports | Resets | Input mode |
| --- | --- | --- | --- | --- | --- |
| Windows 98 SE | 0C80h (9D61) | 10/10 | 128 | 1 | 2 |
| Windows 98 SE | 1180h (31AC) | 10/10 | 129 | 1 | 2 |
| Windows Me | 0C80h (9D61) | 10/10 | 128 | 1 | 2 |

The last `WM_MOUSEMOVE` before each `WM_LBUTTONDOWN` was at the
button-down coordinates. Stationary clicks could reuse the last logged
position. Both pinch directions showed `WM_KEYDOWN VK_CONTROL`, then
`WM_MOUSEWHEEL` deltas, then `WM_KEYUP VK_CONTROL`.

One earlier Windows 98 SE run and one Windows Me run hung at
"Windows is shutting down" in the staging boot before any driver was
bound. Both passed on rerun.

| Binary | SHA-256 |
| --- | --- |
| PLAT.VXD | `beb4e9ca3e1d3820fafe8307ce24bd492518b3689cd89e4cfa2a01f36b23bee9` |
| PLATMOU.DRV | `cdd0466c37504035b547d4644d45971a29270d7ba30d301ee199ba4aafc7396e` |
| PLATWHL.EXE | `d9549078dd71634ee33196106954f93f448c7e08f3b3f57b11294972e7d9631d` |
