<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0014: Status and calibration after release 1

Status: Draft (stub)

Record 0013 specifies the release 1 status and calibration programs, including baseline primary-display mapping and the Setup calibration hand-off (section 9 and S9, task 8.20). The table lists post-release work. Each item gets its design here before its code.

| Item | What is deferred |
|---|---|
| Grids | 3x3, 4x4 and 5x5 targets with inverse bilinear interpolation, their 128-bit geometry and fixtures (record mode 3) |
| Display mapping | Edge stretch with its inverse, the monitor chooser, monitor identity in the display binding, and rectangle mapping onto the virtual desktop |
| Rotation mismatch | Tray-side rotation mismatch detail and a rule for a pending fit whose bound rotation differs from the display |
| Per-tool fits | Separate fits for finger and pen collections; release 1 uses one fit per binding for both |
| Other fit modes | Three-point affine and the optional factory HID offset correction (record mode 1) |
| Wait | Call 815h with coalescing and per-session waiter limits; release 1 polls Status |
| RDCTOUCH per-device interface | A negotiated instance interface and its discovery latch, if a WDM route for one is found; release 1 uses the slots of `\\.\RdcTouch` |
| Serial recheck | Explicit Settings recheck of an already verified COM pair, fencing delivery during the check |
| NT authority proofs | Console, input desktop and logon session proofs, the native RDCH64 worker and its challenge channel; release 1 uses the write open, the file-object lease, the console session check and elevation |
| Early ownership proofs | DOS PSP and MCB checks, a Win16 host-owned entry and foreground binding; release 1 uses the lease token |
| BIOS tick witness | An independent progress witness for a failing BIOS tick during capture |
| Guest legs | Windows 95 RTM hosted Save, and Windows 98 SE I2C multi-monitor mapping |
| Touch pads | Any range or orientation correction for an absolute pad (record 0011 section 11.1) |
