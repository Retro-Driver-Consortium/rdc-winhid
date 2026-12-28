# USB touch and pen readings in QEMU

## Add the device to QEMU

Use the QEMU 8.2 source tree, as for the PS/2 and SMBus test models.
Copy [dev-mtouch.c](dev-mtouch.c) into its `hw/usb/` directory and add
the following entry to `hw/usb/meson.build`.

```meson
system_ss.add(when: 'CONFIG_USB', if_true: files('dev-mtouch.c'))
```

Rebuild the configured x86 target with `ninja -C build qemu-system-i386`.
On a PC guest with a USB controller, add `-device usb-mtouch,id=mt` to
the QEMU command. Use `-device usb-mtouch,id=mt,variant=pen` for the
pen reading. Add `-usb` if the PC configuration needs a USB controller.

| Property | Values and purpose |
|---|---|
| `variant` | `mt` (default, USB ID 1209:0005) or `pen` (1209:0006). |
| `mode` | Touch Device Mode at reset. Default `0` starts in mouse mode so the driver can switch it to multi-input mode (`2`). |
| `maxc` | Touch Contact Count Maximum, default `5`. |
| `rate` | Frame repeat interval in virtual milliseconds while a finger or pen tip is down. Default `0` disables repeats. |
| `trace` | `on` logs USB requests, reports, and script starts to QEMU stderr. Default `off`. |
| `script` | Runtime string. Setting it replaces the active script and starts execution. |

## Play a gesture

Each non-comment row in [gestures.txt](gestures.txt) is a name, a tab,
and a script. Send the script field as a single string. Commands are
separated by semicolons. A tap through QMP looks like this after the
usual greeting and `qmp_capabilities` exchange.

```json
{"execute":"qom-set","arguments":{"path":"/machine/peripheral/mt","property":"script","value":"d 1 12000 14000; s; w 70; u 1; s"}}
```

The same tap through the human monitor uses HMP.

```text
qom-set -j /machine/peripheral/mt script "d 1 12000 14000; s; w 70; u 1; s"
```

A successful QMP reply acknowledges the property write. Wait for the script's
virtual-time waits and motion to finish before setting another. Leave at
least one second after the final frame before starting the next gesture.
This keeps independent taps outside the engine's double-tap interval.

## Take a Windows guest reading

1. On the build host, set `MSVC6DIR` to the MSVC 6.0 kit directory
   containing `VC98`. Run `src\wdm\test\guest\build.cmd` to build
   `out\host\wdm\guest\rdcprobe.exe`. Generate the guest INF with
   `python src/wdm/mktestinf.py` after the combined RDCTOUCH build.
2. Copy the package from `out/host/wdm/test-nt` and
   `rdcprobe.exe` to the Windows 2000 through 7 x86 guest. In Device Manager,
   select the USB device with hardware ID `USB\VID_1209&PID_0005` for touch
   or `USB\VID_1209&PID_0006` for pen and install with Have Disk, pointing
   to `RDCTOUCH-TEST.INF`. Point the installer at the directory containing
   the driver image if it asks for that file. If Windows prompts for
   a driver for `HID_DEVICE_UP:FF54_U:0057`, use the same INF for its
   guest-only null install.
3. For the translated input reading, set the `TouchNative` DWORD to `2`
   under `HKLM\SYSTEM\CurrentControlSet\Services\RDCTOUCH\Parameters`
   and restart the device. The Windows 7 workstation INF defaults to native
   reports when `TouchNative` is automatic. Keep `mode=0` at reset to
   exercise the driver's mode switch.
4. Run `rdcprobe caps caps.log` in the guest. Read the `HID` rows to see
   the installed collections. For the selected test VID and PID, look for
   UsagePage/Usage `0001/0002` (absolute and relative mice), `0001/0006`
   (keyboard), and `FF54/0057` (vendor control). Retain the capability and
   device path lines and the final interface count.
5. Launch `rdcprobe test events.log 120` from the active guest desktop.
   Once its full-screen window appears, play the touch scripts from the
   host monitor. Play `three-finger-left` last or in its own run because
   Windows may switch focus. Use a separate run with the pen variant for
   `pen-hover-and-tap`.
6. After the window closes, compare `events.log` with the expected
   message sequences in `gestures.txt`. The log gives elapsed milliseconds,
   client coordinates for pointer events, and signed wheel deltas. The
   final `end` line gives the elapsed milliseconds at exit. Record the
   guest version, device variant, settings, and any observed focus switch
   or feedback with the logs.

7. With USB tracing enabled, suspend and resume with a read pending, then
   repeat with the emulated panel reset to mouse mode. Exercise pipe-reset
   recovery separately. Confirm Device Mode, selective reporting when
   advertised, and SET_IDLE precede the next interrupt read, then play a
   touch gesture and confirm it reaches the guest.
