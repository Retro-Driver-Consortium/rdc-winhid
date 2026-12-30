# 0016 - Windows 98 SE: the built-in keyboard and touch pad stop during the installation
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

**State:** Open. The pad's part is changed and read on an emulator. The
keyboard's part was not reproduced. On the reporting machine the change is
shown with the PS/2 device alone, not yet with the SMBus controller set up in
the same run.

**Observed** (a ThinkPad P14s Gen 1 with Windows 98 SE, one report). During
the installation with Setup the built-in keyboard and touch pad stop. A USB
keyboard and mouse work on. After the restart both built-in devices work.

**Reproduced on an emulator, the pad only.** With release 0.0.1.0 the pad
stops during the installation, on 95, 98 SE and Me; it works again after the
restart where that was read, on 98 SE. A key still moved the restart question's choice, and no sample of
the keyboard controller's status showed a byte waiting
([readings](../testing/setup9x-input-during-setup.md)). Read from the code and
not traced: Setup bound the PS/2 and SMBus devices with a job that makes the
device installer stop and re-add the devnode at once.

**Change.** On 95, 98 and Me these jobs now leave the running devnode as it is
until the restart
([record 0033](../design/0033-9x-setup-engine.md), section 6.1).

**On the reporting machine.** Most likely the report is about an installation of
release 0.0.1.0 whose log shows that Setup bound the PS/2 device and left the
SMBus controller out ([issue 0017](0017-9x-smbus-pad-not-set-up-again.md)). A
test version with the change ran the same case, the SMBus controller again left
out: the keyboard, the touch pad and the TrackPoint kept working at the restart
question, and after the restart two-finger scroll, the TrackPoint and its three
buttons worked, all over PS/2. So the change is shown there for the PS/2
device. What binding the SMBus controller in the same run does on that machine
is not known, with or without the change; Setup finds that controller again
since commit d1162945.

**The keyboard.** Why it stopped on the reporting machine is not known. One
reading of the code: a byte the pad still sends, which nothing reads, would
stay in the 8042's one output buffer ahead of the keyboard's. No sample on the
emulator showed a byte waiting there. With the change that driver is not
stopped, which would remove this path if it was the one.
