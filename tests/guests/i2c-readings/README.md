<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# I2C touch guest readings

Guest scripts for HID over I2C touch (record 0002, section 21) on Windows 95 to XP in QEMU. `run_i2c.py` (98 SE, Me, 2000, XP, NT 4.0) subclasses the E0 reading of the shared guest rig (`run_e0.py`, `qemuguest.py`, `screens.py`); `rig95/run_i2c95.py` does 95 and 98 FE on the platform lane's 9x rig. The QEMU line adds `dw-i2c-pci` at 00:15.0, `i2c-hid` kind `mtouch` at 0x2c and, for 2000 and later, the SSDT of `tests/guests/i2ctouch`. Gestures are played by QMP `qom-set` of the model's `frame` property. `leg.ps1` is the queue wrapper; `rdcoff.c` is the guest shutdown helper. Recorded readings: `docs/testing/`.

Build the guest helpers from this directory and copy the executables into the
staged rig. Use Open Watcom for IMOUSE and put it in `rig/bin`.

```bat
wcl386 -bt=nt -q -wx -we -fo=imouse.obj -fe=IMOUSE.EXE imouse.c
```

Use MSVC 6.0 for RDCWAIT and RDCOFF and put them in `rig/tools`.

```bat
cl /nologo /O1 /MT /Fordcwait.obj /FeRDCWAIT.EXE rdcwait.c /link /subsystem:console,4.00 /machine:x86
cl /nologo /O1 /MT /Fordcoff.obj /FeRDCOFF.EXE rdcoff.c advapi32.lib user32.lib /link /subsystem:console,4.00 /machine:x86
```

Stage `i2c_gestures.py` beside `run_i2c.py` in `rig/i2c`. Run
`python test_check_gestures.py` from this directory to replay the gesture
judge fixtures without the shared guest rig.

For queued runs, `GUESTQ_RROOT` identifies the root containing `vm`,
`bases` and `tools/python/python.exe`. For local runs, set
`I2C_VM_ROOT` to the VM tree and `I2C_PYTHON` to the Python executable.
The firmware-only reading requires only the VM tree. Set `I2C_ME_BASE`
to override the Me base image. The guest runner uses the supplied image
as the backing file for an overlay.
