# The 9x host in guests: install, first start, mouse, uninstall

Readings of PLATINST, the PLAT host and PLATUNIN on Windows 98 SE, Windows
Me and Windows 95 OSR2, in an emulated PC (QEMU, a Pentium III model for 98 SE and Me and a
Pentium model for 95; the guest's own PS/2 mouse port). They are emulator readings.
The final-build readings (95-inst-r26, 98se-inst-r26 and me-inst-r26) are of
the build with the mouse event flags of `d43260a`; the later product commit
`43c6dd5` changes a comment and a test only. The earlier readings of 98 SE
and Me (r20) are of the build before that change, whose code path for VMM
040Ah and later is unchanged.

Each reading is one run of a rig that drives the guest through its own
screen and keyboard: it installs Windows from a fresh disk overlay, runs
`PLATINST` from a Run dialog, restarts Windows, and reads the guest's files
and registry through a serial line, the VxD's log on port E9 and the screen.
Windows 98 SE and Me use the guest's Run dialog and Shut Down dialog;
Windows 95 uses `RUNDLL.EXE USER.EXE,ExitWindows` and answers the "quit this
program" dialog.

## What each reading checks

1. `PLATINST` exits 0 and the listed files, `SYSTEM.INI`, `WIN.INI` and
   `IOS.INI` lines are as expected.
2. The first start after `PLATINST` runs to its end: no restart that the
   guest did not ask for, no fatal exception.
3. PLAT.VXD takes the PS/2 mouse (`mouse driven by PLAT` on port E9),
   `SYSTEM\PLATPS.REG` is written once, and its values equal the
   registry's before the install.
4. The pointer moves with PLAT driving it (a scripted PS/2 move of 80 by 50
   counts ends within 0.4 to 2.2 times the requested counts on both axes).
5. `SYSTEM.INI` after the first start equals the file after `PLATINST`.
6. `PLATUNIN` exits 0, Windows' own mouse driver is back, the PLAT
   bookkeeping is gone and PLAT does not load at the next start.

The rig reads the pointer; it does not turn a wheel, so the wheel is not
read.

## Readings on the final build

Read on 2026-12-15. The
[current-build install readings](../../testing/alps-v2-readings.md#the-platform-9x-install-readings)
give the dates and results for the later runs.

Each row is the last of several runs; the earlier ones of 98 SE and Me
failed only pointer rows, under rig rules since replaced (a move that ended
over desktop icons, then a stock-driver displacement used as a yardstick
for PLAT).

| System | Route | Run | Starts | Fatal exceptions | Rows | Result |
|---|---|---|---|---|---|---|
| Windows 98 SE | `PLATINST` in Windows, `PLATUNIN` in a DOS box (V86 API 4) | 98se-inst-r20 | 4 | 0 | 34 pass | pass |
| Windows 98 SE | `PLATINST` in Windows, `PLATUNIN` in MS-DOS mode (Startup menu, "Command prompt only") | 98se-dos-r20 | 3 and the DOS start | 0 | 37 pass | pass |
| Windows Me | `PLATINST` in Windows, `PLATUNIN` in a DOS box | me-inst-r20 | 4 | 0 | 35 pass | pass |
| Windows 98 SE | as 98se-inst-r20, build with the 95 mouse flags change | 98se-inst-r26 | 4 | 0 | 34 pass | pass |
| Windows Me | as me-inst-r20, build with the 95 mouse flags change | me-inst-r26 | 4 | 0 | 35 pass | pass |
| Windows 95 OSR2 | `PLATINST` in Windows, `PLATUNIN` after `ExitWindows` | 95-inst-r26 | 4 | none seen | 35 pass | pass |

On Windows Me, of the three runs on builds with the fix that were read to
their end for the pointer rows (me-inst-r16 on 2026-12-14, r18 and r20 on
2026-12-15) only the last
passes; the first two failed a pointer row only, under the older rig rules.
A fourth run (me-inst-r19) was cancelled.

The MS-DOS mode route is the real-mode import of `PLATPS.REG`: the
reading checks that the restored mouse key equals the one before the install.
Windows Me has no MS-DOS mode, so only the DOS box route is read there. The
Windows Me reading is on the stock Me base image.

## Windows 95

Read on 2026-12-15.

Windows 95 OSR2 runs the whole reading in about 2.7 hours on an
accelerated host (four starts). `PLATINST`, the first start, adoption,
`SYSTEM\PLATPS.REG` written once with equal values, the unchanged
`SYSTEM.INI`, `PLATUNIN` and the start with Windows' own mouse all pass.
The pointer needed a fix. On builds that scheduled the mouse event with
`PEF_WAIT_FOR_STI | PEF_ALWAYS_SCHED | PEF_WAIT_NOT_CRIT |
PEF_WAIT_NOT_NESTED_EXEC` (95-inst-r23 and 95-inst-r24) the pointer
moved 0 pixels in boot 1 and boot 2, while with Windows' own driver after
`PLATUNIN` the same injection moved it (boot 3). In r24 boot 2 the rig
counted 197 changed pixels; they are the taskbar caption changing, not the
pointer. PLAT's log shows 20 packets received. Two builds that differ only
in these flags were then read. With `PEF_WAIT_FOR_STI | PEF_ALWAYS_SCHED`
(95-x09-r25) the whole reading passes, 35 rows. With
`PEF_WAIT_NOT_NESTED_EXEC` added (95-x49-r25) the pointer moved 0 pixels in
both boots, as before. So in these readings the event with
`PEF_WAIT_NOT_NESTED_EXEC` never ran; the cause is not known. On the build
with the version-dependent flags (95-inst-r26) the whole reading passes, 35
rows, and the pointer moved in boots 1 and 2 (210 pixels, displacement 160
by 80, within the 0.4 to 2.2 ratio). 98 SE and Me pass on the same build
(98se-inst-r26, me-inst-r26), with the pointer moving as before. `PEF_WAIT_NOT_CRIT`
was not isolated: `09h` is the value the host used before the change to
`4Bh`, and no reading needed more than that. PLAT.VXD therefore uses `09h`
when `Get_VMM_Version` returns below 040Ah (Windows 95, VMM 4.00, and
Windows 3.x) and the full VMOUSE flags `4Bh` on 040Ah and later (98 SE and
Me, where their readings pass).

The poll dispatch and the Configuration Manager batch still use
`PEF_SYSTEM_WORK` (`6Bh`, which includes `PEF_WAIT_NOT_NESTED_EXEC`) on
Windows 95. No Windows 95 reading has a USB device or a Configuration
Manager batch, so whether those events run on 95 is not read here; the
finding above is about the mouse delivery event only.

## The first start on Windows Me

The first start after `PLATINST` on Windows Me used to end after 8 to 22
seconds with a restart nobody asked for. Readings on builds before the fix,
by what was changed after `PLATINST`:

Read on 2026-12-14.

| Variant (runs) | Runs with a short first start |
|---|---|
| no PLAT installed, baseline (me-base-r8, -2, -4, -5) | 0 of 16 boots |
| default install (me-inst-r5 to r8, me-optd-r8, me-def-r9-1 to -3, me-dbg-r10-1 and -2) | 10 of 10 |
| `device=win4g.vxd` line removed (me-s4g-r9-1 to -3) | 3 of 3 |
| `device=plat.vxd` line removed (me-splat-r9-1 to -3) | 3 of 3 |
| both device lines removed (me-sham-r11-1, -2) | 2 of 2 |
| PLAT.PDR removed (me-spdr-r10-1 to -3) | 3 of 3 |
| IOS.INI SafeList entry removed (me-sios-r10-1 to -3) | 3 of 3 |
| both device lines removed and `[boot] mouse.drv` put back (me-shmd-r12-1, -2, me-shline-r13-1, me-shboth-r12-1) | 0 of 4 |
| both device lines removed and the INFs removed (me-shinf-r12-1, -2) | 2 of 2 |
| `/NOPS2`, PLATINST leaves the mouse alone (me-np2-r11-1 to -3) | 0 of 3 |

The restart came from Windows Me itself. After `PLATINST` set `[boot]
mouse.drv=platmou.drv` and left `[386Enh] mouse=*vmouse, msmouse.vxd`, Windows
Me repaired the pair during its first start: it wrote `[386Enh] mouse=*vmd`
and restarted. With the `PLAT.VXD` and `WIN4G.VXD` lines removed nothing
appears on port E9, so the VxD did not run, and the restart still happened;
`PLAT.PDR` and `PLATMOU.DRV` as `mouse.drv` were still in place in that
variant. The restart is absent when only `mouse.drv` is put back.

Since `PLATINST` and `PLATMOU.INF` write `mouse=*vmd` together with
`mouse.drv=platmou.drv`, the first start runs to its end on Windows Me: six
runs on builds with the change (me-vmd-r14-1 to -3, me-inst-r16, r18, r20)
show no short start and no fatal exception. Five of them failed only pointer
rows of the rig, under rules since replaced; me-inst-r20 passes.
The r14 and r16 runs were read on 2026-12-14 and r18 and r20 on 2026-12-15.
`*vmd` is the value Windows Me itself writes in the first start when
`PLATINST` had left the pair inconsistent, and the value WINUSB 1.4's setup
describes Windows writing while its VxD drives the PS/2 mouse. The 98 SE
readings above start with `mouse=*vmd` and show `SYSTEM.INI` equal after the
first start; `PLATUNIN` writes the stock pair back only when PLAT changed it.

## Recorded fatal exceptions

Read on 2026-12-14.

Two Windows Me runs before the fix stopped in a fatal exception, both with
PLAT.VXD loaded:

- me-nops2-r8, `/NOPS2`, at the first start: `0E : 016F : BFF62170`, the
  first instruction of a new Win32 thread whose stack page was not present.
  Three further `/NOPS2` runs (me-np2-r11-1 to -3, four starts each, with the
  evidence capture for a recorded fault switched on) did not repeat it.
- me-spdr-r10-3, PLAT.PDR removed, at the third start (`b3`):
  `0E : 016F : BFF78430`.

Neither is explained. No run on a build with the `*vmd` change has one.
