# W3 guest readings: Windows 3.1 enhanced mode

Emulator readings on the QEMU models `dw-i2c-pci`, `i2c-hid` (mouse and touch) and `synpad` (profile nav50), with MS-DOS, a DOS mouse driver (CTMOUSE) and Windows 3.1 started with `WIN /3`, `PLAT.386` 0.3.2.0 (platform slice P2), `RDCHID.386` (slice W3) and `RDCMOU.DRV` as the mouse driver. Each variant ran once on the final kit.

Kit (SHA-256): `PLAT.386` 84e58f67eef21769b3cf1e36be78f70147aae618e02c0530ab20c59389c3a753, `RDCHID.386` c009eabf119671a691ae5660a5e6190d347829e2ff7771d0464d80b7f287e628, `RDCMOU.DRV` 006d55926d115f5596044e1e5aae22c2eea5b69226c7cadbceaf18819b83e867, `PLATDRV.SYS` ef8b810e769b2930201ea76c9ace843e6462d6557164f2b9d77fb6428ce80964, `PLATCORE.BIN` 1133d5ca949f0cbd167a626a863e7c23bdaf2c9b8217fd750262f7466ff791fc. `PLAT.386` comes from the platform head that platform dev contains as an ancestor; the winhid files come from this branch.

| Variant | What it shows | Result |
|---|---|---|
| mouse | versions through the protected-mode entries (PLAT API 0123h, word 80000062h; RDCHID reports the I2C capability); bind order descriptor read, SET_POWER ON, RESET, report descriptor; relative motion by the exact net amount and back; press, drag and release give exactly one left down and one left up; a tap gives both; windowed and full-screen DOS boxes and three task switches, then motion and no stuck button; exit with the left button held: neutral at the DOS prompt; second `WIN /3` binds again, moves and gives one press and release | pass |
| touch | absolute points land at the scaled positions within one pixel; same button, DOS box, exit and rebind readings | pass |
| synpad-held | left held on the I2C mouse stays down while the PS/2 pad moves and its right button clicks (one right down and up); left held on the PS/2 pad stays down across I2C motion reports with no buttons, exactly one down and one up for that press | pass |
| pair | the platform DOS pair loaded: same readings, and the PS/2 pad moves the DOS pointer after Windows exits | pass |
| nohid | `PLAT.386` alone: Windows starts, the RDCHID entry is absent, I2C motion does not move the cursor | pass |
| stock | no platform file: baseline for the PS/2 pad before and after Windows | pass |

After exit the model shows either the HID sleep command or no transfer at all from the DOS prompt on (criterion recorded per run).

A first set of runs found a defect in `RDCMOU.DRV`: its BIOS pointing-device route left the DOS mouse driver without its handler, so the PS/2 pad no longer moved the DOS pointer after Windows exited (stock Windows did not show it). The driver now resets the DOS mouse driver when it ends the route; the readings above were taken with that driver. The host fixtures of `docs/testing/w3-host.md` cover the reset.

What these readings do not show: detach and suspend notices from the platform, timer loss and allocation failures (the provider callbacks and failure paths run only in the host fixtures), and Windows 3.0.
