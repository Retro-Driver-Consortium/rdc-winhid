# Platform ALPS v2 and 9x install readings

Historical platform-driver emulator readings (QEMU with the `alpspad` model of
`src/input/ps2tp/test/qemu/alpspad.c`, a Dell Latitude D800 DualPoint pad as
E7 63 03 C8 and an ALPS v1 pad as 33 02 0A). The physical D800 procedure is [alps-v2-d800-check.md](alps-v2-d800-check.md).

## Windows XP SP2 x86, the PS/2 filter (`platps2.sys`)

The rig installs the filter with devcon on the PS/2 mouse, restarts, then
drives the model through QMP and reads the pointer with a helper program.

| Model | Detection (COM1 log) | Mode after restart | Finger drag | Tap | Left, right, middle | Stick |
|---|---|---|---|---|---|---|
| 63:03:c8 (D800) | `ALPS v2` | absolute | pointer 319 by 239 px right and down | left click | pass | 319 by 184 px |
| 33:02:0a (ALPS v1) | plain mouse left to i8042prt | relative | pass (relative path) | not applicable | pass | not applicable |

The NT engine defaults to traditional scrolling. Moving the finger down
scrolls the page down.

| System | Device | Check | Result |
|---|---|---|---|
| Windows XP SP2 | 63:03:c8 (D800) | Edge scroll | down: 9 wheel events of -120, up: 9 wheel events of +120 |
| Windows XP SP2 | stock PS/2 mouse | Relative motion and buttons | pass, plain mouse left to `i8042prt` |

## Windows 98 SE, the 9x host (`PLAT.VXD`, `ps2tp.c`)

| Model | Result |
|---|---|
| 33:02:0a (ALPS v1) | pass, 39 rows: the pad stays a plain mouse and the pointer moves |
| 63:03:c8 (D800) | pass, 41 rows including finger drag, stick, mode 1 then 0 after uninstall, and edge scroll down: 27 wheel events of -1 (sum -27) |

## The platform 9x install readings

Installs from clean base images with `PLATINST` (PLAT.PDR and the IOS entries
are gone, `PLATDRV.SYS` is the character device `PLATDRV$`).

| System | Route | Rows | Result |
|---|---|---|---|
| Windows 98 SE | `PLATINST` in Windows, `PLATUNIN` in a DOS box | 35 | pass |
| Windows 98 SE | `PLATINST` first, then Device Manager Update Driver / Have Disk, restart and uninstall | 37 | pass: PLAT adopts the mouse and saves the original values as "real". Uninstall restores them |
| Windows 98 SE | `PLATINST` in Windows, uninstall and reinstall from MS-DOS mode | 42 | pass: the next Windows boot accepts the resident DOS core's hand-off lines |
| Windows Me | `PLATINST` in Windows, `PLATUNIN` in a DOS box | 35 | pass |
| Windows 95 OSR2 | `PLATINST` in Windows, `PLATUNIN` in a DOS box | 36 | pass |

The VxD waited for a zero-length read at end of file, which the guest
does not return, causing the Have Disk backup to fall back to stand-in
values and the SYSTEM.INI reader to loop. The VxD now reads by file size.

## Known open issue

The [98 SE shutdown idle hang](../from-platform/issues/02-98se-shutdown-idle-hang.md)
remains open. The [9x guest readings](../from-platform/testing/9x-guest-readings.md#recorded-fatal-exceptions)
record a Windows Me first-start page fault in a new Win32 thread.
The runs that hit this fault showed the same fault address and frame
with and without PLAT loaded. The readings suggest the fault is
unrelated to PLAT.
