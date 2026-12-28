# Using the drivers

User guides: installing each driver, its settings and its limits, and the configuration client. Every setting a driver reads is documented here.

To install on Windows 95 and later or on Windows NT, follow `readme.txt` in the package: run `SETUP.EXE` in the top folder. DOS and Windows 1.x to 3.x are not supported.

- [NT input settings](nt-settings.md)
- [NT control devices](nt-control.md)
- [RDCHMON](rdchmon.md)
- [RDC WinHID Settings](rdchcf32.md)
- [Device status](status.md)
- [RDCHIDI settings on Windows NT](rdchidi-touch.md)
- [HID over I2C touch on Windows 95, 98 and Me](winhid-touch-i2c.md)
- [RDCHID installation on Windows 95, 98 and Me](rdchid-install.md)
- [RDCHID options on Windows 95, 98 and Me](rdchid-options.md)
- [USB game pad driver (RDCUPAD)](game-pad-driver.md)
- [USB touch pad driver (RDCUTPAD)](usb-touch-pad.md)
- [Serial touch on Windows 95, 98 and Me](winhid-touch-serial.md)

On Windows 2000, HID over I2C devices need Windows installed as an ACPI
computer. On a Standard PC installation Setup finds no input device on the
I2C controller and leaves it without a driver.

## USB touch

USB touch (RDCTOUCH) supports Windows 95, 98, 98 Second Edition and Me, Windows NT 3.1 to 4.0 and Windows 2000 through Windows 7. Windows 95 and NT 3.1 to 4.0 need rdc-winwdm and rdc-usb-windows. It is not installed on Windows 95 with the Windows 95 USB supplement.
After you update or remove the USB touch driver, restart Windows.

If a USB touch screen is not listed, restart Windows and run Setup again.

RDCTOUCH reads DWORD settings from a key that depends on the system:

| System | Key |
|---|---|
| Windows 95, 98 and Me | `Parameters` under the device's driver key, `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HIDClass\nnnn` or `...\Services\Class\HID\nnnn`: the key whose `DriverDesc` is "USB Touch Device (RDC)" or "USB Touch Screen (RDC)" |
| Windows NT 3.1 to 4.0 | `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\WDMHOST\Drivers\RDCTOUCH\Parameters` |
| Windows 2000 to 7 | `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\RDCTOUCH\Parameters` |

On Windows 95, 98 and Me a value can also be a binary value of four bytes.

The [touch settings table](../../src/include/touch-settings.tsv) lists the
settings, defaults and ranges. TouchNative takes effect on device
restart. Its automatic value (0) uses the INF's TouchNativeAuto policy.
The Windows 7 workstation install sets that policy to 1 for native
reports. The fallback install sets it to 0 for translation.
TouchNativeAuto is installer policy. The driver obeys a TouchNative
value written by hand. Set it to 1 for native reports or 2 for
translation. Native reports need Windows 7. Earlier Windows versions
cannot use them, so leave TouchNative at 0 or 2 on those systems.

With native reports from a USB touch screen or pen (the default on
Windows 7), Windows' own gestures act, press and hold included. The
driver's gesture settings, such as `TouchHold`, `TouchHoldTime` and
`TouchPenHold`, then have no effect.

On Windows 7, follow these steps after changing TouchNative to refresh
the HID collection devices. On Windows XP or Vista, use these steps
only to return to translate mode after selecting native reports by hand
or after binding RDCTOUCH by hand. On XP or Vista, set TouchNative to 2
before restarting the device. Windows 2000 creates new collection
devices automatically.

1. Restart the touch device to apply TouchNative.
2. Open a Command Prompt. Run the following commands, then choose
   View > Show hidden devices in Device Manager.

   ```cmd
   set DEVMGR_SHOW_NONPRESENT_DEVICES=1
   start devmgmt.msc
   ```

3. Uninstall the touch device's collection devices, including hidden
   ones. In each device's properties, look for the instance ID starting
   with `HID\VID_x&PID_y&COLnn`, where VID and PID match your touch device.
   Identical panels can share all three numbers. Copy the USB device
   instance ID for the panel you are changing from Device Manager. In
   Registry Editor, find that instance under
   `HKLM\SYSTEM\CurrentControlSet\Enum\USB` and read its `ParentIdPrefix`
   value. After the last backslash in a collection's instance ID, look
   for that value followed by `&`. Uninstall only the collections with
   that prefix.
4. Unplug and plug the touch device back in, or choose Scan for hardware
   changes in Device Manager.


DebugLevel controls troubleshooting output. Set 0 to turn off new log
lines, 1 for normal logging (the default), or 2 for diagnostic logging,
including pointer and touch reports. Higher values leave the default in
effect. To change the driver-wide level, write DebugLevel in Parameters
and call Set level with that value. Writing the service Parameters value
requires an administrator, and the driver reads it at load.
The log omits key data at every level. A level 2 log can fill quickly.

### What the drivers write themselves

- RDCTOUCH writes RdcHidRefusal (REG_BINARY) in the USB touch device's
  driver key when it refuses a device or serves it with reduced features.
  At full service the driver clears an existing refusal in place and
  retries a failed clear.
- RDCTOUCH writes RdcHidRefusedStart (REG_BINARY, at most 8232 bytes)
  beside RdcHidRefusal when it refuses to start a device. The value
  holds the USB descriptors and the report descriptor that the driver
  read before it refused, for the device report. Each refused start
  replaces it. A later successful start deletes the value on Windows
  2000 to 7. On Windows 98 and Me the driver runs under NTKERN and
  empties the value instead. An empty value means no refused start.
