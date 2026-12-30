<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCHID installation on Windows 95, 98 and Me

Run `SETUP.EXE` in the top folder of the package, or the one in the folder
`95` or `98-me`.

The log leaves out most user names and the last part of device IDs. Check it
before you post it in public. When it is over 256 KB, the next run renames it
to `RDCHINST.OLD` and starts a new one.

The 9x installer uses `RDCMOU.INF` for PS/2 pointing devices and
`RDCSMBD.INF` for SMBus controllers. Setup installs the I2C controller
driver itself when the computer needs it. A controller driver that another
package installed stays in place and must be a compatible one. If Setup finds only the
controller, tick "I2C touch pad, mouse or touch screen". This row also
installs an I2C keyboard.

An I2C keyboard types in Windows and in DOS boxes. Its volume and media keys
do nothing, it repeats at a fixed rate whatever the Keyboard settings say, and
it has no entry of its own in Device Manager.

On Windows 95, in this order:

1. Before you run Setup: if Windows' "Update Device Driver Wizard" opens
   for "PCI Card" (the I2C controller), choose Next, then Finish. While a
   wizard is open, Setup waits and may end asking you to restart and run
   Setup again. On the first release of Windows 95 the box is called "New
   Hardware Found": choose "Do not install a driver (Windows will not prompt
   you again)", then OK.
2. Setup cannot detect an I2C device. In Setup's window, tick "I2C touch pad,
   mouse or touch screen", also for an I2C keyboard.
3. Without the window, `/yes` alone installs no I2C part. Add
   `/ADD:TOUCHPAD`, `/ADD:MOUSE`, `/ADD:TOUCH` or
   `/ADD:KEYBOARD`.

Before you upgrade Windows itself, for example from Windows 95 to 98,
remove RDC WinHID. Install it again after the upgrade.

If the power fails while winhid is being installed or removed, Windows may say at the next start that the file RDCHID.VXD is damaged. Press a key; Windows starts, and mouse and keyboard work. Then run SETUP.EXE from the winhid folder again to finish installing, or SETUP.EXE /uninstall to finish removing.

On Windows 98 SE, Control Panel can occasionally fail to appear after a start,
with or without RDC WinHID; opening My Computer brings it up.

In a VMware virtual machine RDC WinHID leaves the mouse a relative PS/2 mouse on Windows 95, 98 and Me. For the absolute pointer there, use the mouse driver of VMware Tools.

These are the installer's upgrade and uninstall rules. They require saving the originals
before applying the INFs.

- If the `SYSTEM.INI` mouse slot names `PLATMOU.DRV`, an installed PS/2
  mouse or SMBus controller is bound to `PLAT.VXD`, or the installed
  platform is older than the first reduced build, Setup makes no changes.
  This includes disabled bindings.
  Remove the older platform input drivers before running Setup again.

- The installer copies `RDCHID.VXD` and registers it to start with Windows.
  When `SYSTEM.INI` names `mouse.drv`, it saves the original
  mouse settings, selects `RDCMOU.DRV` and keeps the Windows line
  `mouse=*vmouse, msmouse.vxd`. When Setup binds a
  PS/2 instance, `RDCMOU.INF` copies `RDCMOU.DRV` and `RDCWHL.EXE`. Without a
  PS/2 instance to bind, Setup copies both files from the package into the
  Windows system directory before editing `SYSTEM.INI` or `WIN.INI`.
  The installer compares the `[boot]` mouse driver filename without regard
  to case, even if the value includes a path. For INI comparisons, Setup
  ignores surrounding blanks and one matching pair of single or double
  quotes. It saves the original mouse values in full for uninstall.
  When `RDCMOU.DRV` is already selected, Setup treats the reinstall
  as a full install and requires valid original mouse settings in `[RDCHID]`.
  With a driver other than `MOUSE.DRV` or `RDCMOU.DRV`,
  Setup applies only the static install section. It copies and registers `RDCHID.VXD` while leaving devnode bindings,
  mouse settings, startup entries and platform switches in place.
  A VxD-only reinstall also preserves any original bindings and mouse settings
  saved by an earlier install. RDCHID pointer delivery requires `RDCMOU.DRV`.
  When Setup installs the pointer driver, it adds `RDCWHL.EXE` to the `WIN.INI`
  `[windows]` `load=` list unless `load=` or `run=` already starts it.
  If the Windows system directory contains a startup-list separator, such
  as a space, Setup adds the bare `RDCWHL.EXE` name. Windows 9x searches
  its system directory for executables named this way.
  Setup matches `RDCWHL` without regard to case, with or without `.EXE`,
  either by itself or in the Windows system directory. Quoted entries are matched by the
  same rules. Setup keeps copies in other folders.
- On a full install, Setup binds an SMBus controller matching
  `PCI\CC_0C05` if it has no DevLoader.
  It saves the previous INF and driver or records that the controller was
  unbound before applying `RDCSMBD.INF`. Setup preserves existing
  originals and leaves controllers served by third-party drivers alone.
  `RDCSMBD.INF` matches by PCI class. RDCHID checks the chip at run
  time and refuses an unsupported controller with reason 40.
  Before binding a PS/2 or SMBus instance, Setup checks the live Enum
  `Driver` values for other instances using the same class key. If the key
  is shared, Setup binds the target instance to a free class key.
- On Windows 98 and Me, when only a USB touch screen or USB touch pad is
  installed and `SYSTEM.INI` has `mouse=*vmd`, Setup puts Windows' own line
  `mouse=*vmouse, msmouse.vxd` back. With `*vmd`, Windows 98 and 98 SE
  stop with a blue screen when such a device or a USB mouse is used, and on
  Me it does not work. Uninstall keeps Windows' own line.
- While RDCMOU.DRV is active, uninstall restores mouse settings that
  still have the RDC values. It rolls back bindings still owned by RDCHID
  even if a different mouse driver has since been selected.
- Before applying `RDCMOU.INF`, Setup checks for an original Enum and
  class pair for each PS/2 instance it will bind. An install without a
  PS/2 devnode saves the original `SYSTEM.INI` mouse values. A later
  reinstall keeps those values and saves the original pair for each new
  Windows PS/2 instance before binding it. Setup adds each pair by Enum
  instance ID and keeps its class section with it, so an earlier saved
  pair survives even if a later instance uses the same class key. Each
  pair includes the subkeys below its Enum instance and class instance.
  PS/2 instances served by a third-party driver are left alone.
  A legacy `RDCHPS.*` export may omit the Enum `Driver` value. Setup
  can recover it if the export contains one Enum instance and one
  class instance, or if the live Enum `Driver` identifies the saved
  class section. Setup records the resolved `Driver` in its own backup
  before rebinding.
  A PS/2 or SMBus instance already owned by RDCHID requires its own
  saved original. A missing original for that instance is a backup error.
  Reinstall verifies those originals and keeps the current bindings on
  already-owned instances.
- For each PS/2 instance that still uses `RDCHID.VXD`, uninstall restores
  its saved Enum values, the class values named by its saved `Driver`, and
  the saved subkeys of both. Before importing the pair, Setup deletes the
  instance's live Enum `LogConfig` tree to clear the IRQ 12 configuration
  written by `RDCMOU.INF`. The import recreates any saved `LogConfig` sections.
  If the original had no `LogConfig`, the subkey stays absent.
  A saved class key is available to a pair only if another live instance
  does not reference it and another pair has not reserved it. An instance
  that needs a new destination gets the first free `Mouse\####` key, skipping
  existing class keys, live references and keys reserved for other restores.
  Setup imports its saved class values and subkeys there and updates its
  Enum `Driver`.
  Before importing the pairs, Setup rechecks ownership and cleans the
  live binding values that the saved sections omit. For a live class key
  shared by multiple instances, Setup limits live cleanup to the target
  instance's Enum key. Immediately before each import, Setup also deletes
  the omitted binding values from the destination class key after checking
  that no other instance uses it. REGEDIT4 merges values into that key.
- Install and uninstall stop with a backup error when a required original
  is missing, ambiguous, or names winhid's own files. Uninstall also stops
  if it would restore a reference to a platform file and the platform is
  absent. Restore the platform before retrying that uninstall.
- For each SMBus controller still owned by RDCHID, uninstall checks
  ownership again and removes the current binding values from the class
  and Enum keys. When another live instance references the class key,
  Setup removes only the target's Enum binding values and uses a free
  class key if it reapplies the saved INF and driver. A saved unbound
  controller stays unbound and has its name and class in Device Manager
  again. `RDCSMBD.INF` adds no subkeys to the Enum or
  class instance. If a third-party driver took over the instance,
  uninstall leaves its binding in place.
- Uninstall removes the installed wheel helper entries from both `load=`
  and `run=`, keeping the other entries in order, including copies in other
  folders. If Setup created the `load=` key during install and the list
  becomes empty after removing the helper, uninstall removes the key.
  After the startup edits and restores succeed, Setup removes the
  static VxD registration and the `RDCHID.VXD`, `RDCMOU.DRV` and `RDCWHL.EXE`
  files from the Windows system directory. It discards the `RDCHPS.*`
  snapshots, separate PS/2 pairs and saved SMBus bindings after successful
  uninstall. It always removes `HKLM\Software\RDC\WinHid\Diagnostics`
  and keeps the other WinHid settings unless removal is requested.

See [RDCHID options](rdchid-options.md) and
[HID over I2C touch settings](winhid-touch-i2c.md).

## Before using Have Disk

Keep a working keyboard and run Setup in the Windows installation
you are changing. Let Setup save the original mouse bindings before
applying `RDCMOU.INF`. The PS/2 mouse belongs under **Mouse** in
Device Manager. To select a driver by hand, use **Update Driver**
(**Change Driver** on Windows 95), then **Have Disk**.

Keep the original mouse and binding backups until restoration succeeds.

## Installer messages

- The mouse driver in SYSTEM.INI (%s) is not Windows' own; it was left as it is, and the RDC mouse driver was not installed.
- Remove the older platform input drivers first.
