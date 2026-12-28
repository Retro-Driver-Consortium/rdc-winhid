<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID PS/2 aux IRQ host readings

Record 0007, slice 5. The Windows build host used Open Watcom 2 and NASM
with the pinned platform checkout. The portable suites ran under WSL
with GCC. The life test simulates the 8042 output buffer, VMM time-outs
and events, VPICD delivery, VTD and the registry.

## Fail-before readings

Against the starting code the new life cases reported 164 checks and
six failures. They caught the absent 100 ms refusal, missing lost-edge
drain, absent VTD Begin, missing polled read, lost packet continuity and
absent deferred End.

Six changes were also tried individually against the new code in scratch
copies. The tests caught each change: dependence on the normal poll
timer, removal of the lost-edge drain, reading during a controller
command, retaining a VTD reference after failed Begin, resetting the
packet on the late interrupt and leaving the port running across
suspend.

## What the host exercised

The independent one-shot sampled IRQ 11 with the normal poll timer off.
The 9x host has no NoPollTimer registry reader. The test leaves the
normal timer unarmed to exercise the independent path.
Empty output proved nothing. A keyboard byte restarted the window, and
reason 34 appeared at 100 ms with the port released and the evidence
declined (shown as Not started). The refusal carried IRQ 11 and the 100 ms
threshold. The original reading allowed FFFFFFFFh when aux output was
stuck. The follow-up reading below checks the command byte in that case.
Neither an unsuccessful F4 nor the deliberately silent SMBus route armed
the watch.

With Ps2Poll set to 1 the simulation used a 40/s sample rate and 2 ms
time-outs, left keyboard data pending, and read at most eight aux bytes
under the interrupt lock one byte at a time. It did not read during a
controller command. The late interrupt preserved the packet across the
handoff. Reason 23 carried the fallback flag. The VTD mock observed one
Begin and one deferred End for the late interrupt, release, coexistence
refusal, APM suspend, System_Exit and Sys_Dynamic_Device_Exit. It also
checked the minimum period, failed Begin and cleanup when the VMM could
not allocate the priority event. APM resume re-enabled the device and
started a fresh watch.

The Windows 98 DDK VTD service entries supplied the register and carry
contracts. The VxD uses the DDK's Set_Global_Time_Out service
(kernel_92sz.htm). In Time-Out Callback Procedures (kernel_92r5.htm),
the DDK says "for other time-outs, the callback procedure is called at
unrestricted event time." The same entry distinguishes asynchronous
time-outs, which run at hardware interrupt time.

## Regression readings

| Command | Result |
|---|---|
| `src/vxd/test/test.cmd` | RDCHID life passed 209 checks. Move-check life passed 1041, Have Disk 162, Windows 3.x poll recovery 16, control numbers 20, HID mouse and options 101, DOS ring 244, DOS loader 69 and core I2C 29. The capability, wheel, layout, ownership, resolver, INF and settings checks passed. |
| `src/vxd/test/run.cmd` | Winfix passed 120 checks. |
| `sh src/vxd/test/build.sh` | Coexistence passed 36 checks. |
| `sh src/core/diag/test/build.sh` | Diagnostics passed 685 checks. The VxD compile-only check passed. |
| `sh src/core/touch/test/host/build.sh` | Passed the touch, descriptor, settings, parity, serial, protocol and mutation suites. |
| `src/vxd/build.cmd`, `src/vxd/build-win.cmd` | RDCHID.VXD, RDCMOU.DRV and RDCWHL.EXE built. The DDB, link, log and helper identity checks passed. |
| `src/dos/build.cmd`, `src/dos/build-win.cmd`, `src/dos/check-movecheck.cmd` | Passed. SHA-256 matched a fresh build of the starting commit for PLATCORE.BIN, PLATDRV.SYS, PLAT.386, PLAT.VXD, PLATMOU.DRV, PLATMO12.DRV, PLATWHL.EXE, and the temporary PLATINST.EXE and PLATUNIN.EXE. |
| `src/nt/build.cmd all`, `src/nt/build_wdm.py all both`, `src/wdm/build.py both` | Legacy NT, both WDM architectures and both RDCTOUCH architectures built with their import checks. |
| `src/wdm/test/guest/build.cmd` | Built both guest helper executables. |
| `scripts/check-platform-pin.ps1` | Passed for all 73 pinned files. |

The optional snapshot-header comparison was skipped because the test
command was run without a snapshot header argument.

The supplementary Windows module run passed PS/2 and SMBus before its
I2C host executable remained running. That run and the supplementary
NT host run were stopped to stay within the task time limit. The NT run omitted
three pin cases that create a separate Git store. The direct platform
pin check and the NT builds passed. The supplementary WSL I2C run
passed 101 model checks and caught seven mutations before its 30 second
limit expired. The rest of that mutation run remains unverified.

## Slice 5 follow-up

For fail-before, the RDCHID life build from `src/vxd/test/test.cmd` was
run with the new `tvxdlife.c` and the starting `kbc.c`, `ps2.c` and
`platvxd.c` placed together in a scratch directory. In the commands
below, `%VI%` is the RDCHID life stage's list of include switches,
`%SRC%` is the test directory, and `%LIFE%` is the scratch copy of
`tvxdlife.c`.

```cmd
nasm -f obj -DTEST_VXD_ENTRY -DWIN9X -DPKG_HID -I"%COMMON%" -I"%INC%" -o thident.obj "%VXD%\vxdent.asm"
wcc386 -bt=nt -q -DWIN9X -DPKG_HID -DTEST_VXD_ENTRY -fo=thidlife.obj -I"%SRC%" %VI% "%LIFE%"
wcc386 -bt=nt -q -DWIN9X -fo=thavedisk.obj %VI% "%SRC%\thavedisk.c"
wcl386 -bt=nt -q -fe=thidlife.exe thidlife.obj thavedisk.obj thident.obj
thidlife.exe
```

The starting driver failed 8 of 263 checks and exited 1.

| Case | Fail-before observation |
|---|---|
| Diagnostic command byte | A make code 1Eh arrived after 20h and was not replayed. The reply after about 5 ms was still pending. The ADh and AEh sequence check also failed. |
| Plausibility at setup | The plausible make codes 12h and 24h were not replayed and setup did not save the real command byte. The 1Eh case covers the existing reserved-bit check. |
| A plausible key, then the reply | Added after the runs above with the burst rule (the reply is the last byte of a burst). With the earlier rule, which replayed both bytes of a pair as keys, a late 12h followed at once by the reply 32h would feed 32h to the keyboard and leave the command byte unknown (by reading of that code; this check was not run against it). It passes with the burst rule. |
| Ps2Poll | Four-byte REG_BINARY value 1 did not enable polling. |
| Missing aux interrupt | With a stuck aux byte, reason 34 lacked the real command byte, the log reported the bit as unknown, and the post-resume reading also lacked the real byte. |

The DDK permits the existing fallback when the priority event cannot
queue. The life test checks that the global time-out re-arms the
one-shot, calls VTD End once with interrupts enabled and cancels the
unneeded next tick. Rebuilding and running `thidlife.exe` with only
that re-arm removed in a scratch copy of `ps2.c` failed this check
alone (263 checks, 1 failed, exit 1). The unmodified starting driver
already passed this case.

On the fixed driver, the 8042 simulation observed the late key at the
keyboard sink and the slow command reply in reason 23. The diagnostic
transaction now runs with interrupts disabled (next section). The disarm path publishes unknown
if the event-time sample has not run when the port stops. Reason 34
discarded the stuck aux byte under the interrupt lock and saved 32h
in KBC_COMMAND_BYTE. The log reported aux interrupt bit 1 as set.

| Rerun | Result |
|---|---|
| `src/vxd/test/test.cmd` | RDCHID life 265, move-check life 1041, Have Disk 162, Windows 3.x poll recovery 16, control numbers 21, HID mouse and options 101, DOS ring 244, DOS loader 69, core I2C 29 and touch settings 36, all passed. Capability, wheel, ring layout, I2C ownership, resolver, interface, INF and RDCHID settings checks passed. The optional snapshot-header comparison was skipped. |
| `src/vxd/test/run.cmd` | Winfix 120 passed. |
| `wsl -e sh src/vxd/test/build.sh` | Coexistence 36 passed. |
| `wsl -e sh src/core/diag/test/build.sh` | Diagnostics 685 passed and the VxD compile-only check passed. |
| `src/vxd/build.cmd`, `src/vxd/build-win.cmd` | Passed, including the DDB, log and helper ID checks. |
| `src/dos/build.cmd`, `src/dos/build-win.cmd` | Passed, including the move-check output guard. |
| `scripts/check-platform-pin.ps1` | All 73 pinned files passed. |

| Move-check output | SHA-256 |
|---|---|
| PLAT.386 | 2ECC35B45C66ACF837C040BD7F805569CE46DB03536B578D9E5E407F6DE8C985 |
| PLAT.VXD | AF1C6C1E419C07DB572BDF90443D51674EDB124685058AFACE11FFC2F0090A18 |
| PLATCORE.BIN | 559BEDDFECC952299312D196F19D770F2B7483DD712AB9995148CFAEE1213326 |
| PLATDRV.SYS | D8981624EF94518C8E3EBECD990FB1B8885B96288039664DD612D260115AF46F |
| PLATMO12.DRV | 19262EDAF18721C08893BBED9CFD04D77DAC4AABBE6705AF194A27EEFD5B08F8 |
| PLATMOU.DRV | CDD0466C37504035B547D4644D45971A29270D7BA30D301EE199BA4AAFC7396E |
| PLATWHL.EXE | D9549078DD71634EE33196106954F93F448C7E08F3B3F57B11294972E7D9631D |

All seven files in `out/movecheck/9x` matched the starting inventory.

## Reuse and remaining readings

USBWIN 1.3 was checked for its PS/2 and VxD code. The driver uses
winhid's existing KBC transactions, packet decoder, log and diagnostic
paths. No USBWIN 1.3 source text was copied.

The NAV50 QEMU aux IRQ switch already has a headless smoke reading in
[qemu-synpad.md](qemu-synpad.md). The Windows 98 SE readings with RDCHID
and the fault switch are pending. The fallback is unproven on real
hardware. Slice 7 owes the installer values for Options and Ps2Poll.

## The command-byte read with interrupts disabled

The life test models VKD's IRQ 1 handler: while interrupts are enabled it
takes any non-aux byte from the output buffer, and the simulated reply to
20h lands just after a status sample, as a real reply raises IRQ 1. The
check expects the reply to reach the reason 23 record, no byte taken by
the IRQ 1 model, and the reply wait to run under the interrupt lock.

Fail-before: with `src/core/ps2/dos9x/kbc.c` and `ps2.c` taken from the
previous commit (`git show HEAD~1:src/core/ps2/dos9x/kbc.c` and the same
for `ps2.c`, over the working files) and the new test, `src/vxd/test/test.cmd`
reported `RDCHID life: 265 checks, 3 failed`: the slow reply was not the
command byte, the wait ran with interrupts enabled, and the IRQ 1 model
took the reply. With the fix all 265 checks pass.

Later host runs replace the diagnostic command-byte value and aux interrupt
bit described above with the read result. The refusal carries the reason,
IRQ and window without the command byte.

The later lifecycle fixture supplies a plausible in-flight key and a
delayed controller reply. The unchanged driver requested the reply and
logged the verdict. The updated fixture passed with no diagnostic 20h
request on either fallback path and with the IRQ and polling lines still
present. The refusal and snapshot checks still verify the reserved
command-byte storage. Port setup continues to use the command byte.
