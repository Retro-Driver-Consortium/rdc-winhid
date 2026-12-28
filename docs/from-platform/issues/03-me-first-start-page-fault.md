# Windows Me page fault in a new Win32 thread at start

This issue is open and the cause is unknown. The fault has not been
shown to come from PLAT. The merge can proceed.

## What was seen

In the emulated PC, Windows Me sometimes stops 16 to 35 s into boot
with a fatal exception 0E at 016F:BFF62170. The fault is in user mode
at the first instruction of a new Win32 thread. Error code 4 means
the page was not present. The user stack was at 0050FFB8, CR2 was
81E43FF4, and EFLAGS was 202. Every address in the ring 0 return chain
on the fault stack is inside VMM.

## Guest readings

The fault address, error code, CR2, and user stack were identical in
two runs. In one, the fault came on the first boot after Setup, before
any PLAT file was installed. The PLAT debug output was empty. In the
other, the debug output shows that PLAT.VXD had started and the fault
came before any PS/2 line. The [earlier guest reading](../testing/9x-guest-readings.md)
records the same fault address in an install with /NOPS2 and no PS/2 start.

Of six Windows Me installs with the current PLAT build, two faulted
(one on the first boot before PLAT was installed and one at the first
PLAT start) and four passed. The PLAT installs were read on 2026-12-15
and 2026-12-16. Three stock Me runs with no PLAT installed went through
four boots each without a fault. The stock runs were read on 2026-12-16.

With zero faults in three stock runs and two in six PLAT installs, the
fault rates cannot yet be distinguished. The difference is likely due
to chance. The fault also occurred before PLAT was installed, so it is
not specific to PLAT.

## Code read

PLAT creates no thread and uses no thread API. At start it uses the
timer and priority-event services and makes one 2 MB fixed contiguous
page allocation below 4 GB. The pool sits near the top of the 256 MB
of guest RAM. These operations might affect timing, but the same
fault occurred before PLAT was installed.

## Next step

Run about ten more stock Me baseline runs and a /NOPS2 pair. Use the
same fault capture and save the registers and stack in the results.
If a stock run shows the fault with no PLAT installed, close this as
a base Windows Me fault.
