# VMware mouse guest readings

Record 0027, section 7. The guest is Windows XP x86 with the 2000 to 7
filter installed by `RDCPS2.INF`, on QEMU's own `vmmouse` device with TCG.
The CPU reports the VMware signature through the property `x-vmware-sig=on`
of a private QEMU 11.1.2 build. These are emulator readings, one each;
nothing was read in VMware.

| Signature | Reading |
|---|---|
| on | The filter's log names the VMware mouse. On a 1024 by 768 screen the pointer stood at (256, 192), (768, 384), (128, 672) and (512, 384), the places of the four absolute positions the host sent. Left and right button presses and releases and one wheel step in each direction arrived. |
| off | The filter's log names no VMware mouse and leaves the plain mouse to `i8042prt`. QEMU refused the host's absolute event because no absolute pointer was listening. Relative motion was not read: the reading stopped at that refusal. |

Not read: NT 3.1 to 4.0, Windows 2000, Vista and 7, x64, 95, 98 and Me,
DOS, Windows 3.x, suspend and resume, and the VMware system strings without
the processor's signature. These have host fixtures only.
