# Hosted RDCTOUCH.SYS on NT 3.1 to 4.0: guest readings

**Hosted USB touch on Windows NT 3.1 to 4.0 needs rdc-winwdm 1.7 or
later.** With rdc-winwdm 1.6 the driver binds and answers, but touch does
not move the cursor on an install a user can make. The passes below had
one registry value that the test rig wrote itself.

These are QEMU readings with the `usb-mtouch` model (test-only ID
1209:0005) on `qemu-xhci`. No real touch screen was read. The rig is
`tests/guests/hosted-nt-readings`. The saved runs are in
`scratch/whtouchnt2/fetch/h5-<system>-<host order>`.
`scratch/` is the maintainers' local work folder; it is not part of the repository.

## Results

`Services\WDMHOST` was started in three ways. Each run has 24 checks.

| Host order | What set it | NT 3.1 | NT 3.5 | NT 3.51 | NT 4.0 |
|---|---|---|---|---|---|
| `as-installed`: Start 3, no group | both kits' Setups; `HOSTCTL start` after the logon | tap, drag and tap after replug fail | not read | not read | the same three fail |
| `hostctl-boot`: Start 1, no group | `HOSTCTL boot` by hand | the same three fail | not read | not read | the same three fail |
| `rig-group`: Start 1, Group "Pointer Port" | `HOSTCTL boot`, then **the rig's own registry write** | all pass | all pass | all pass | all pass |

In the first two orders the other 21 checks pass. RDCTOUCH is the
device's function driver, its control device answers with a started
screen, and the unplug and replug work. The window received no mouse
message and the cursor stayed at 320,240. In `as-installed` the host was
stopped after the restart until `HOSTCTL start`.

In the `rig-group` runs the tap and the second tap landed on their
targets to the pixel or within one. The drag went from 117,292 to
507,175 with the button held.

## Why

Mouclass connects to the pointer ports that exist when it starts. The
HID class stand-in makes its port inside the host's start. All four
systems list "Pointer Port" before "Pointer Class" in
`ServiceGroupOrder`. A service with no group starts after both. Record
0002, section 27.2, gives the details.

## What was checked beside the touches

- The guest's medium held the released rdc-winwdm 1.6 and rdc-usb-windows
  0.2.0.0 kits, each file against the kit's own list.
- `rdcuhdu.sys` stayed installed for `USB\Class_03` and never became the
  touch device's function driver.
- In the control boot, without the RDCTOUCH key, there was no RDCTOUCH
  node and no control device.
- Both boots of all eight runs reached Windows' "safe to turn off"
  message.

| File | SHA-256 |
|---|---|
| RDCTOUCH.SYS (x86-legacy, from `src` at `5e2bee7e`) | dd594226abfd35bf408f8fd6b4da1d47fd257d7a205c7bcf51314124ad4116a1 |
| WDMHOST.SYS | e3e0b49a9b5369b1f339ed768cf8268ca8cfd040b88466de2303e045f329dfbb |
| rdcuxhci.sys | de77029c8fb4a48dc0fca1d3581b2ddad9d629e33c1d3ca433da00c0092f3c47 |
| rdcuusbd.sys | 0249aba9dfaf4b4ffccd4e339bd911c73976a54aa3737fa4e28208e66a98b0a0 |
| hidclass.sys | cb23cb3a884f4d13e89307bb7c977597e02cabce3b96f6b7310d9a5f01633234 |
| rdcuhdu.sys | 2ffc8b1f5df75390c8c3a4eea2e287aae99a32c7ada79374bf9877acc2b2a351 |
| HNTPROBE.EXE | b54288416a6bd33577854da5e403edd58fe3940f852c17e7a6e67e9f1c579e56 |

The rig wrote the binding, with both shipped ids of the list at the time
(`USB\VID_04F3&PID_2D4A` and `USB\VID_0430&PID_056A`) and the test id
(digest 755f1935611ed947866c3c5b3a044d89721dd5b61f47390e0a47cd1c6cc6ec3b,
for the judge's `--binding`). WinHID Setup is to write only the ids
tagged `hosted`, now `USB\VID_0430&PID_056A` alone (record 0030, section
3.3); the test device binds through the test id in both. Not read here:
WinHID Setup's own install, a calibration Save and its reload, UHCI, OHCI
or EHCI controllers, more than one touch device, and rdc-winwdm 1.7.
Two earlier runs on NT 3.51 and 4.0 passed the tap and drag but not the
replug: the rig sent QEMU untyped device properties.
