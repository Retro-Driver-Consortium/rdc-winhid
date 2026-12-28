# 0001 - HP 15s-fq0007na: the touch pad did not work with USBWIN

**State:** open. The reporter no longer has the machine; one screen of USBWIN's USB Devices window on it is all there is. The probes accept Intel class 1180h functions through one platform rule (a listed Intel device id, record 0001 section 22); the fix takes effect with the pin bump to the platform commit that brings it. No reading on a Gemini Lake machine or model yet.

## What was observed

A user asked for touch pad support on an HP 15s-fq0007na. The touch pad did not work with USBWIN. The user sent a photo of USBWIN's USB Devices window under Windows 3.x on that machine:

- `xHCI (USB 3.x) - Intel 8086:31A8 at 00:15.0, 16 ports`, with a USB flash drive, a Logitech USB receiver, a Realtek Bluetooth radio and a Chicony camera on its ports.
- Under `HID over I2C and SMBus (touch pads, touch screens)`: only `Intel SMBus 31D4 at 00:1f.1`, "SMBus host controller (polled)", `i801 io=f040 ports=1 transfers=0 errors=0 waits=0`.
- No I2C controller and no touch pad are listed.

The xHCI (31A8) and SMBus (31D4) device ids are those of Intel's Gemini Lake platform (Celeron and Pentium Silver N4000/N5000 class). No other Windows version, log or hardware id was reported.

## Likely cause

On Gemini Lake, as on Intel's platforms from Skylake on, the LPSS I2C host controllers are PCI functions with class code 1180h (signal processing controller). The Bay Trail and Braswell class of LPSS used 0C80h. The probes here match only 0C80h:

- `src/core/i2chid/dos9x/i2c.c` (DOS and 9x, the path without an ACPI description) skips every function that is not class 0Ch, subclass 80h, vendor 8086h.
- `src/vxd/pnpin.c` names the LPSS I2C controller only for class 0C8000h.
- The NT legacy route's PCI probe is tested only with 0C8000h (`src/core/i2chid/nt/test/ti2cpm.c`); whether it accepts 1180h is to be checked.

So on this machine the I2C controllers were never probed, which fits the window listing none. This is a reading of one photo and of the code, not a test on the machine: the touch pad's own chip and its interrupt wiring stay unknown.

## Fixed here

The platform's `i2c_pci_class` (`dwi2c.c`) takes class 0C80h, or Intel class 1180h with a device id of the NT driver's list, and nothing is read or written before that test. Here the DOS and 9x probe (`src/core/i2chid/dos9x/i2c.c`), the DOS host's Plug and Play start (`src/dos/core/corent.c`), the VxD's PCI test (`src/vxd/pnp.c`), the Device Manager name (`src/vxd/pnpin.c`) and `PLATDEV.INF` (one `PCI\VEN_8086&DEV_xxxx` line per listed id) use it. The device id gate is needed because class 1180h also covers thermal, UART and SPI functions, and because the LPSS reset registers are written before the DesignWare signature can be read. The host tests start the module on a function of each class and id: 0C80h and Gemini Lake 31AC find the device; 9D31 (thermal), 31BC and 1100h do not.

The LPSS generation needs no entry: the default (private space at 200h) is right for these controllers, and the NT route already matches them by id.

## Next

1. Merge the platform change and bump `src/platform.commit`.
2. A QEMU I2C model reading with the controller at class 1180h (the model has a `pci-class` property).
3. Check that the GPIO controller carrying the touch pad's interrupt on Gemini Lake is handled; without it the pad is polled.
4. If an owner of this or a similar Gemini Lake machine is found: collect the touch pad's and the I2C controllers' hardware ids (Windows Device Manager, Details, Hardware Ids; or Linux `cat /proc/bus/input/devices` and `lspci -nn`).
