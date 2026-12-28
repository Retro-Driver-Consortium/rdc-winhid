<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT SMBus model build and smoke reading

Source: QEMU 11.1.2, branch `qm-smbxp` of the usb4-emu QEMU repository
in the `qemu-smbxp` worktree, port commit `7af851d1` on base
`ab7b6170`. The binary was built from the base plus the port before
the port was committed. Its version has the `-dirty` suffix.

| File | SHA-256 |
|---|---|
| `0006-smbus-touchpad-models.patch` | `3c82d0269c62b80981dae0e376a659320f4181b804b076162b64f5b41fdb9a03` |
| `qemu-system-x86_64.exe` | `e65aa65aa36567292e97846f45bf0d9137192c36e785ba987e898c4540027c15` |

The apply check passed against a scratch copy containing the original
`hw/i2c/meson.build` from the base and none of the three new source
files. The built executable's hash matched the recorded hash.

In the supplied smoke reading, `-device help` listed `smbus-rmi4tp`,
`smbus-elantp` and `amd-fch-smbus`. A single q35 run realised the
ICH9 SMBus function at 00:1f.3 with the RMI4 pad on its `i2c` bus at
0x2c for 12 seconds. QMP `qom-get` returned zero for each of
`configured`, `reports`, `map-writes`, `version-reads` and `bad`.
