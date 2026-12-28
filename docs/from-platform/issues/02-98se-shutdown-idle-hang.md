# 98 SE shutdown stops in the VMM idle loop

This issue is open and the cause is unknown. The merge can proceed.

## What was seen

On Windows 98 SE in the QEMU rig, shutdown sometimes stops at the
"Windows is shutting down." screen. After tests of the VMM event queues,
the processor stays in ring 0 in the VMM idle loop. The loop runs
`sti`, `nop`, `nop`, `cli` with jumps back. Interrupts stay enabled
and the timer keeps firing. Every return address on the stack is inside
the VMM image, with none in `PLAT.VXD` or the DOS core.

The guest never reaches device exit. The debug output ends at
`vxd: mouse released`, with neither `ps2: stop` nor `PLAT shutdown`
from the VxD. The rig forces the guest off after 300 s.

## Guest readings

Hangs were seen in the dos-uninstall route in `98se-dos-r32` on the
third boot during shutdown to MS-DOS mode, and in `98se-dos-r33` and
`98se-dos-r34` on the second boot. The ALPS plain-mouse reading
`98se-alps33-r31` hung once during setup before any PLAT file was
installed. It showed the same kind of ring 0 loop, with EIP inside the
VMM image. Older rig records show the same low-address loop in many
unrelated 98 SE runs that did not involve PLAT.

Shutdown completed with PLAT loaded in the inst route readings
`98se-inst-r29` and `98se-inst-r31`, the Me inst reading,
`98se-alps63-r29c`, `98se-alps63-r30`, `98se-alps63-r31`,
`98se-alps63-r32`, `98se-alps63-r33`, and the Windows 95 reading
`95-inst-r31`. The `/DOS`-only installs `98se-inst-dosflag-r3` and
`98se-inst-dosflag-r4` also shut down cleanly. The resident DOS core
alone is therefore insufficient to cause the hang.

The hang is at the final shutdown logo, after Windows asks DOS boxes
to quit. The DOS box prompt is a separate rig problem. The rig answers
it during the Have Disk walk.

## Code read

The DOS core's INT 2Fh 1605h/1606h handling, INT 15h/74h/08h/09h hooks
and `callcore` path contain no wait loop, instance data or VM-terminate
hook. `do_poll` returns at once once the VxD owns the hardware.

## Next step

After the merge, add a process-list capture at `POWEROFF` in the
dos-uninstall route to record the guest's task list and loaded modules.
Repeat the route to measure how often it hangs. If the hang follows the
route's rig steps regardless of whether PLAT is loaded, close the issue
as a base Windows hang.
