==============================================================================
                                 RDC WinHID
==============================================================================

This package contains the Retro Driver Consortium's Windows input drivers,
Setup and settings tools. It supports selected PS/2 and SMBus pointing
devices, HID over I2C, and USB touch pads, touch screens, pens and game
pads where offered by Setup. For HID over I2C, Setup installs the I2C
controller driver it needs.

1. Extract the package and keep its folders together. SETUP.EXE in the top
   folder starts the Setup for your Windows. Run it in step 2, after the
   preparations below.

     95        Windows 95
     98-me     Windows 98, Windows 98 SE and Windows Me
     nt3-4     Windows NT 3.1, 3.5, 3.51 and 4.0
     nt-x86    Windows 2000, XP, Server 2003, Vista and 7, 32-bit
     nt-x64    Windows XP x64, Server 2003 x64, Vista and 7, 64-bit
     tools     Settings and diagnostics (RDCHCF32.EXE)

   BEFORE YOU RUN SETUP. Read the parts below that fit your computer.

   USB touch screens, touch pads and game pads on Windows 95 and NT 3.1 to
   4.0 need two packages installed before this one: first rdc-winwdm 1.8 or
   later, then the USB drivers of rdc-usb-windows 0.2.2.0 or later. Restart after that. On
   Windows 95 with the Windows 95 USB supplement they are not installed.

   Connect game pads and other USB devices before you run Setup, and let
   Windows finish finding them. If a USB touch screen is not listed, restart
   Windows and run Setup again. Setup sets up what Windows lists. Xbox
   360 game pads: On Windows XP, Setup can set up a wired pad or the
   wireless receiver that has no driver, as an ordinary game controller
   without rumble or XInput. On Windows Vista and 7 it sets up Microsoft's
   wireless receiver, while Microsoft's wired pad already works with the
   driver in Windows. On
   Windows 95, 98 and Me, if Windows' New Hardware wizard appears, finish
   it (do not cancel it) before you run Setup. If a USB touch screen does
   not react after the first restart on Windows Me, unplug it and plug it in
   again, or restart once more. On Windows Me, 98 and 95,
   if a touch pad or touch screen on I2C was not set up, finish Windows'
   New Hardware wizard, restart if asked, and run Setup again.
   On Windows 98 SE, Control Panel sometimes does not appear when you open
   it. This also happens without RDC WinHID. Open My Computer, and Control
   Panel appears.

   I2C TOUCH PADS, MICE AND TOUCH SCREENS ON WINDOWS 95, in this order:
   - Before you run Setup: if Windows' "Update Device Driver Wizard" opens
     for "PCI Card" (the I2C controller), choose Next, then Finish. While a
     wizard is open, Setup waits and may end asking you to restart and run
     Setup again. On the first release of Windows 95 the box is called "New
     Hardware Found": choose "Do not install a driver (Windows will not
     prompt you again)", then OK.
   - Setup cannot detect an I2C device on Windows 95. In Setup's window,
     tick "I2C touch pad, mouse or touch screen".
   - Without the window, /yes alone installs no I2C part. Add /ADD:TOUCHPAD,
     /ADD:MOUSE, /ADD:TOUCH or /ADD:KEYBOARD.

   64-BIT WINDOWS. XP x64 and Server 2003 x64 load the drivers as supplied.
   On 64-bit Windows Vista and later, first install the bundled test
   certificate and enable test-signing mode. If BitLocker protects the
   system drive, suspend it before changing the boot setting. Open a Command Prompt as administrator
   in the top folder of the package and run:

         certutil -f -addstore Root nt-x64\rdchid.cer
         certutil -f -addstore TrustedPublisher nt-x64\rdchid.cer
         bcdedit /set testsigning on

   Restart Windows. The desktop then shows "Test Mode". Check that
   bcdedit /enum {current} shows "testsigning Yes". If Windows Security
   still asks "Would you like to install this device software?", choose
   Install; if it offers "Install this driver software anyway", choose
   that. Setup cannot install a driver
   while Test Mode is off or the certificate is not trusted.

   Keep Test Mode on as long as RDC WinHID is installed. To turn it off,
   remove RDC WinHID first, restart Windows, then run:

         bcdedit /set testsigning off

2. To update from an earlier version, run the new Setup over it: you need
   not remove the old version first. Restart when Setup asks.

   Run SETUP.EXE as an administrator. You can also run the SETUP.EXE in
   the folder for your Windows. Nothing is ticked the first time: tick the
   devices you want. "Next >" stays grey until you tick something. On a later
   run, what is installed is ticked. Setup shows a plan and asks before
   making changes. If it offers to take over input from platform drivers,
   review the plan and confirm the takeover explicitly. Restart Windows when
   Setup asks.
   On Windows NT 3.1 to 4.0: do not switch the PC off while Setup updates RDC
   WinHID. If the power fails and the keyboard does not work afterwards, wait
   a minute at the logon screen, then switch off and on once more. If it still
   does not work, or Windows stops with a blue screen that names rdcps2.sys,
   start from a DOS disk and copy RDCPS2.SYS from the package's nt3-4 folder
   to System32\Drivers in the Windows folder (FAT disks only).

   On Windows NT 3.1 to 4.0 Setup finishes by itself after the restart. This
   can take several minutes. Wait until Setup shows that it has finished, or
   what is still to do, before you start it again.

   USB touch screens and pens that follow the USB HID standard are found by
   Setup. Screens with their maker's own protocol, such as older eGalax,
   3M MicroTouch and Elo screens, do not work on Windows 95 and NT 3.1 to
   4.0. On Windows 98, Me and 2000 to 7, Setup offers a driver for some of
   them under "USB touch panels and Wacom tablets", which you select
   yourself. For a USB touch screen on Windows 95, Setup also puts the RDC WinHID mouse driver in place
   of Windows' own; with another maker's mouse driver the screen is left as
   it was. On Windows 7, and
   on Windows XP Tablet PC Edition and Vista with its Tablet PC features,
   Windows serves these screens itself; Setup leaves them to Windows unless
   you select "USB touch screens" or run SETUP /USB.

   On Windows NT 3.1 to 4.0, Setup cannot detect I2C devices. If the
   computer has one, select "I2C touch pad, touch screen or keyboard" in
   the Setup window. On Windows 95, 98 and Me, if Setup finds only the I2C
   controller, tick "I2C touch pad, mouse or touch screen" in the Setup
   window.

   SERIAL TOUCH SCREENS (Windows 95 and later). Setup cannot find them.
   Select "Serial touch screen" in the Setup window, then the port; the
   controller can stay "auto". ELO SmartSet, MicroTouch and eGalax screens
   are then recognised; for another controller choose it by name. On the
   command line, or for a port the window does not list, use
   /SERIAL=COMn[,baud][,controller], for example /SERIAL=COM2,penmount.
   /NOSERIAL takes it out; on Windows 2000 to 7 a SerialTouch value set
   before Setup or edited by hand stays. To run without windows, add /yes on Windows 95,
   98 and Me; on Windows NT 3.1 to 7 run RDCHCMD.EXE /yes /SERIAL=... in
   the same folder instead of SETUP.EXE.
   A serial touch screen moves no pointer until it is calibrated. After the
   restart choose "Calibrate touch screen" in the RDC WinHID group (on
   Windows NT, log on as an administrator; the keyboard is enough), or the
   Calibrate page of the screen in RDC WinHID Settings (on Windows NT 3.1 and 3.5,
   RDCHCFN.EXE /calibrate). Follow the prompts: touch and move on the screen
   when asked, then touch the marks.

   Before you upgrade Windows itself, for example from Windows 95 to 98,
   remove RDC WinHID. Install it again after the upgrade.

   On Windows 2000, Windows may show "Digital Signature Not Found". Choose Yes.

   On Windows XP and Server 2003, 32-bit too, Windows may say that the
   software has not passed Windows Logo testing. Choose "Continue Anyway".

   On 32-bit Windows Vista and 7, Windows may say that it cannot verify
   the publisher of the driver software. Choose "Install this driver
   software anyway".

3. On Windows 95 and later, open RDC WinHID Settings from the RDC WinHID
   group in the Start menu (in Program Manager on Windows NT 3.x). 64-bit
   Windows has no Control Panel entry for it, so use the group. See
   SETTINGS.TXT for settings and when changes take effect. To calibrate
   a screen, use "Calibrate touch screen" in the RDC WinHID group, or the
   screen's Calibrate page in that program. On Windows NT, Setup adds that item for every
   I2C input device it installs, also a touch pad. On Windows NT 3.1
   and 3.5, run the installed RDCHCFN.EXE with /calibrate. On Windows 7
   in native touch mode, use Tablet PC Settings. On some laptops,
   ThinkPads most often, an I2C touch screen cannot be calibrated; it works
   without calibration. HID over I2C devices may not work with every
   computer's I2C controller.

   RDCHMON.EXE shows input status with an icon beside the clock: the device
   used last, filled green while you use it. The icon is shown after
   installation; you can switch it off in RDC WinHID Settings. "Quick save" in
   its menu saves a report and shows where; click the notice to open the
   folder. On Windows without a tray, use the status window.

4. To uninstall, use Add/Remove Programs (Programs and Features on
   Vista and 7). On Windows NT 3.1 to 3.51 use "Uninstall RDC WinHID"
   in Program Manager instead. On Windows NT 3.5, an empty RDC WinHID
   program group stays after the removal. It does no harm; you can
   delete it in Program Manager. You can also run SETUP.EXE /uninstall
   from the same folder of the package. Setup restores the original
   drivers.
   Restart when asked. Settings and calibration are kept. To delete
   them too, uninstall with SETUP.EXE /uninstall /purge instead.
   For a serial touch screen it keeps the settings you changed and a
   calibration made before that Setup.

   On Windows NT 3.1, 3.5 and 3.51, if Setup says "Restart Windows and run
   Setup again. It does only what is left." after a removal, the restart
   alone does not finish it: run Setup once more after restarting.

5. If SETUP.EXE is missing, extract a complete copy of the package.
   To remove an existing installation, you can also use its installed
   removal entry. If installation fails, Setup restores the original
   drivers where it can and reports any steps still needed. Follow
   those steps and restart if requested before retrying.

   On 64-bit Windows 7, Windows may say after Setup that it requires a
   digitally signed driver, although the driver runs. Close the message
   and restart. If the device then does not work, check that Test Mode is
   on (step 1).

WinHID is licensed under the GNU General Public License version 2 or
later. See LICENSE alongside this readme.
