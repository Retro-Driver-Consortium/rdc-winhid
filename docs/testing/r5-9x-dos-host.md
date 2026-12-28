# Windows 9x and DOS host gate at platform dae4c82

The builds ran on the Windows host with the Open Watcom and NASM kits.
The shell fixtures ran under WSL. The platform pin check accepted all
107 references.

| Command | Exit |
|---|---:|
| src/vxd/build.cmd | 0 |
| src/vxd/build-386.cmd | 0 |
| src/dos/build.cmd | 0 |
| sh src/vxd/test/build.sh | 0 |
| src/vxd/build-win.cmd | 0 |
| src/dos/build-win.cmd | 0 |
| src/dos/build-hid.cmd | 0 |
| sh src/dos/test/run-host.sh PLATFORMDIR OUT | 0 |
| python -B src/vxd/test/stage.py | 0 |
| python -B scripts/check_log_keys.py | 0 |
| src/vxd/test/test.cmd | 1 |

The DOS host suite exercised RDCHDRV's mailbox, wheel, 8042, ring and
peer paths. The module fixture checked a legacy service surface and the
pinned loader's native capability and peer imports. The native
capability record reported 0123h and 8000000Eh. The local move-check
DOS loader still stored its 0121h and 8000000Fh markers.

The Windows host suite caught all 38 capability definition mutations
and both loader-store omissions. The DOS module test passed 101 checks,
the 9x lifecycle passed 1,084, RDCHID lifecycle passed 4,036, and the
Windows 3.x marker and poll-recovery test passed 20. The I2C owner
fixture failed two assertions. It expects PCI fallback when every
legacy controller is missing or when legacy setup is cancelled before
any controller starts. WINHID's legacy path skips PCI fallback when
ACPI supplies any legacy device entry. The staging refresh utility
checks the existing hash of that local file and rejects a changed
local hash. The legacy fallback code remains as it was for this run.

The installer and header checks after the owner tests ran separately.
The installer passed 181 checks and the header compile and INF checks
exited 0.

## Legacy PCI fallback follow-up

At the same pin, the Windows host VxD suite exited 0. The staged I2C
owner fixture passed with all legacy ACPI controllers missing, one
already open, and legacy setup cancelled by a stop request. The
standalone WINHID I2C fixture (modtest.py --i2c) passed all 117 checks,
including the missing-controller and repeated-start cases.

The 9x VxD, 386 VxD, DOS move-check and DOS HID builds all exited 0.
The DOS HID build linked and checked a 47,405-byte RDCHI2C.MOD. The
linker reported W1014 (stack segment not found) for the raw image. The
DOS host suite returned HOSTDOS PASS under WSL, including the W2 module
admission, peer and ring checks. The staging hash check and log-key
inventory check exited 0.

## Mixed-image build retirement

On the Windows host at platform dae4c82, the three DOS and three VxD
build commands above exited 0 with the retirement in place. The DOS
wrapper also passed with an explicit platform checkout. The DOS module
still linked at 47,405 bytes with linker warning W1014 for the raw image.

The RDCHDRV NASM listing and the RDCHCORE, RDCHI2C, RDCHID.VXD,
RDCHID.386 and Windows helper link maps listed no retired build inputs.
The capability check passed in the 9x build. Its self-test rejected
32 definition mutations and the effective-expression mutation. The
ring fixture matched 28 layout values against the pin and rejected all
three ring and five extension mutations. The header and INF checks
passed with RDCHDRV as the local DOS character driver.

The staging hash refresh check exited 0 without output. The log-key
inventory check exited 0 after removing the two retired source seals.
The tracked-file search for movecheck found no matches outside design
and testing records.
