# Sources shared with the Windows 95, 98 and Me build

DOS and Windows 1.x to 3.x are not part of rdc-winhid (design record 0046).
The files left here are the ones the Windows 95, 98 and Me build and its host
tests compile. They stay in this folder so that the build of `RDCHID.VXD` and
of the mouse driver is unchanged.

| File | Used by |
|---|---|
| `dosaux.h` | `core/corent.c` |
| `core/corent.c`, `core/hidmouse.c`, `core/hostopt.c`, `core/hostopt.h`, `core/usb.h` | `RDCHID.VXD` (`src/vxd/build.cmd`) |
| `win/winmouse.asm`, `win/mouseevents.inc`, `win/as*.cur` | `RDCMOU.DRV` (`src/vxd/build-win.cmd`) |
| `win/winwheel.c`, `win/winwheel.rc`, `win/wheelroute.h` | `RDCWHL.EXE` (`src/vxd/build-win.cmd`) |

The shared sources under `src/core` still hold branches that only a DOS or
Windows 3.x build takes. No build here defines those macros.

The files came from WINUSB 1.4 through rdc-platform-drivers; `NOTICE.md` and
`docs/provenance/source-files.tsv` record them.
