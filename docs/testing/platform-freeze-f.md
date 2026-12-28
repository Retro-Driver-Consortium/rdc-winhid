# Platform freeze F: the source snapshot and the golden traces

The golden traces under `src/core/i2chid/test/trace`, `src/vxd/test/trace386` and `src/nt/test/settings-golden` are captured from the platform at the freeze commit F (record 0018, section 6.3 and 7.1). This page says how to rebuild the setup they run against.

## The platform source at F

- Commit: `9c85322d5b13fd95a544bb8f55cefa5b140b395e` of rdc-platform-drivers, its development branch head at the freeze.
- Snapshot: `platform-F-9c85322.tar.gz`, a `git archive` of that commit, kept by the maintainers outside git because the repository histories are wiped before the first release.
- SHA-256 of the snapshot: `f05071dbcc80ae09ca6cbf24b3bf6eca81a9485914b33fd791d357aebfb5a18a`.
- The manifest `MANIFEST-F.sha256` kept with the snapshot lists the snapshot and every image built from it.

To set up `PLATFORMDIR`: check the SHA-256, extract the archive into a folder named exactly `platform-9c85322`, and give that folder's path as `PLATFORMDIR` to a trace runner under WSL or Linux (Python 3.9 or later, GCC with x86 multilib):

    PLATFORMDIR=/path/to/platform-9c85322 sh src/core/i2chid/test/trace/run-trace.sh
    PLATFORMDIR=/path/to/platform-9c85322 sh src/vxd/test/trace386/run-trace.sh
    PLATFORMDIR=/path/to/platform-9c85322 sh src/nt/test/settings-golden/run-fixture.sh

Each runner also takes `--check-golden` and `--mutations`, and `--capture <new folder>`. A folder with another name or another platform tree is refused. These runners do not use `src/platform.commit`.

## The Step A candidate images built at F

Built from a clean tree at F with the kits below. Each variable names the kit folder.

| Images | Command | Kit variables |
|---|---|---|
| `PLATCORE.BIN`, `PLATDRV.SYS`, `PLAT.386`, `PLAT.VXD` | `src\host\9x\build.cmd` | `WATCOM` (Open Watcom 2), `NASM` |
| `WIN4G.VXD` | `src\pci\win4g\build.cmd` | `WATCOM`, `NASM` |
| NT 3.1 to 4.0 images | `src\host\nt\build.cmd all` | `MSVC6DIR` (MSVC 6.0), `NTDDKDIR` (an NT 4.0 DDK that defines `ULONG_PTR`; the plain NT 4.0 DDK tree stops at `USB_UPTR` in `usbos.h`) |
| WDM x86 and amd64 images | `python src/host/nt/build_wdm.py all both` | `WINDDK71DIR` (WDK 7.1), plus the two NT variables |

Candidate versions as built: `PLAT.386` 0.1.2.0 (capability word 80000073h), `PLAT.VXD` 0.2.2.0 (80000072h), and the DOS pair with `candidate.ini` capabilities 8000007Fh (the build prints 8000001Fh for the DOS core). The NT images carry link timestamps, so a rebuild does not match the manifest hashes byte for byte; the DOS and 9x images do.

## What the traces show about F

- Delivery with `/NOKBC` clamps relative coordinates at +-32767 and wheel and pan at +-127. Absolute coordinates are stored as unsigned 16-bit values.
- F requests a 16 ms timer in `platvxd.c`; the 3.x traces use the 10 ms grid of their schedule files.
- F emits no inertial wheel events after a finger lift.
- The NT settings fixture models a registry value of the wrong type as a failed query in a host stub; the behaviour of NT itself for those inputs is not verified.
