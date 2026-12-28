# Hosted Windows 95 touch calibration guest reading

## Guest and inputs

Emulator readings r24, r25, r27, r31 and r32 used Windows 95 OSR2 on QEMU
with hosted xHCI. Two usb-mtouch devices, TW0001 and TW0002, started on separate USB2
ports (1 and 2). The host was WINWDM.386 and both devices started with
RDCTOUCH.SYS through *WDMKIT.

The rig's DOS copy step placed the files, including RDCTOUCH.SYS in
SYSTEM32\DRIVERS and RDCTOUCW.INF in INF\OTHER. WinHID Setup placement
under task 5.8 is owed. The generic rdcuhdu.inf was in the verified USB
inventory and stayed off the install medium.

The first passing run, r24, used a staged RDCTOUCW.INF with the product
INF's loader and settings, its own section names, and one exact test-ID
line for USB\VID_1209&PID_0005 alongside the product ID. It omitted
DriverVer. Run r25 reused the r24 stage.

SHA-256 values from the r24 stage inputs.json, including the rdc-winwdm
Setup input and the extracted VxD:

rdc-winwdm 1.6

- SETUP.EXE
  `173f31f90713bd9c26fcfa4cc1af2f56ca047913c6c51fb5a65ca1e54149c3fe`
- WINWDM.386
  `3cc6ddd569816b640e531c992aaafc0ddb798c8a941c137f24613cdea989fa79`

usb-windows 0.2.0.0

- rdcuusbd.sys
  `0249aba9dfaf4b4ffccd4e339bd911c73976a54aa3737fa4e28208e66a98b0a0`
- rdcuxhci.sys
  `de77029c8fb4a48dc0fca1d3581b2ddad9d629e33c1d3ca433da00c0092f3c47`
- rdcuxhcw.inf
  `82dea8fcbca1aabb642ff888a175b0e3832f284b3c82da162490c0c47cb690f1`
- hidclass.sys
  `cb23cb3a884f4d13e89307bb7c977597e02cabce3b96f6b7310d9a5f01633234`
- rdcuhdu.inf
  `94cae853d423b29bf1817ba2125cfb705227d29aeb461b2dd8f9d8f532811186`
- rdcuhdu.sys
  `2ffc8b1f5df75390c8c3a4eea2e287aae99a32c7ada79374bf9877acc2b2a351`

Touch and client

- RDCTOUCH.SYS
  `1d16179ecaf7107e3996a754348e34785429796aeadefcd8546d3860f4fff5f7`
- RDCHCF32.EXE
  `67730c168657b893053812d76c70f4952c2009cef67cfa774557e4e6bf159122`
- CLIENTLG.EXE
  `bfa09c0339a8412dcaaa769126168b3c9b5158a3c0b0e1041c4ec97df2241ddb`
- RDCTOUCW.INF
  `5128146415354d6deb3dce154791f47221823ae01f8fe054a631d8ee726df5f6`

### Earlier client kit on r27

Run r27 was the earlier run on the stamped product INF. It used stage
`rig95-stage-r27`. The rdc-winwdm and usb-windows kit files had the
SHA-256 values listed above. RDCTOUCH.SYS was built from the driver
sources of that time, unchanged since r24. RDCHCF32.EXE was built from
commit `a27f23e2`. Later commits changed the loader probe and the
client's display geometry and notification handling, so r27 does not
cover the current driver or client.

SHA-256 values from the r27 stage `inputs.json`

- RDCTOUCH.SYS
  `1d16179ecaf7107e3996a754348e34785429796aeadefcd8546d3860f4fff5f7`
- RDCHCF32.EXE
  `38e87d0038e5d7640d4b50af094f93e387a41044ba60e57e9d8953a16940cc5a`
- CLIENTLG.EXE
  `7689ef3314b607f87bab9e1d38508f94bcdff80b8b983ed6fa24015046f884a1`
- RDCTOUCW.INF
  `d785efa2815caa200484f46eb756f7a46568e88436b64ab82d3f9b592dc2cd0f`

The staged RDCTOUCW.INF was the build-stamped product
`src/wdm/rdctoucw.inf` with exactly one hardware-ID line added for the test
model. The stage recorded the change in `evidence/rdctoucw.diff`.

```diff
--- a27f23e2fc07a812c24d97bf7c06375750615ee2:src/wdm/rdctoucw.inf (build-stamped)
+++ RDCTOUCW.INF
@@ -19,6 +19,7 @@
 [RDC]
 ; Record 0002, C4 and C5: use the exact ID so the generic HID match loses.
 %DeviceName% = RDC_Install, USB\VID_0430&PID_056A
+%DeviceName% = RDC_Install, USB\VID_1209&PID_0005

 [RDC_Install]
 ; WinHID Setup has already placed RDCTOUCH.SYS in SYSTEM32\DRIVERS.
```

### Driver from d65bc356 on r31 and r32

Runs r31 and r32 used RDCTOUCH.SYS built from the driver sources of
commit `d65bc356`, which added the stricter 9x loader probe. The driver
sources (`src/wdm/rdctouch.c` and the rest of the driver) are unchanged
from that commit to the branch head. Run r31 used RDCHCF32.EXE built
from commit `32145788`. Run r32 used RDCHCF32.EXE built from commit
`6c030486`, the branch head, so r32 is the run on the branch-head kit.
The rdc-winwdm and usb-windows kit files and the judge had the same
SHA-256 values as on r24 and r27.

SHA-256 values from the r31 stage `inputs.json`

- RDCTOUCH.SYS
  `392bec2fed64174d1fd41ed6b296dbb774a8cc4a1146f88faaed975d2fa323d4`
- RDCHCF32.EXE
  `76a203387b38e858840a99c1cd3896279fcdede992bf347ec745da97deeb9491`
- CLIENTLG.EXE
  `3828676abdca5d78b9ebc36afbbc7363832371f23dbb9c5d97a0b68ff86bbabe`
- RDCTOUCW.INF
  `027ae2107210bae775091cef9e3d3009d56dc2a0aa03c3ee37c5a53aa6090275`

SHA-256 values from the r32 stage `inputs.json`

- RDCTOUCH.SYS
  `392bec2fed64174d1fd41ed6b296dbb774a8cc4a1146f88faaed975d2fa323d4`
- RDCHCF32.EXE
  `0859d3f000a4e9d9bb65f0c9ecc2957d2fd557f3bba0effedbcef9cf6e2832f8`
- CLIENTLG.EXE
  `e4d52998c115923ae90f043452972f9567803f7ad4c0fb30a1e0f8c39f75c0aa`
- RDCTOUCW.INF
  `027ae2107210bae775091cef9e3d3009d56dc2a0aa03c3ee37c5a53aa6090275`

On both runs the staged RDCTOUCW.INF was again the build-stamped product
`src/wdm/rdctoucw.inf` with the one test hardware-ID line of the diff
above. Each stage's `evidence/rdctoucw.diff` records it against the
client's commit (`32145788` for r31, `6c030486` for r32); the INF is the
same at both commits.

## Readings

1. **Start load.** Both devices started on the first cold boot after
   staging and seeding. TW0001 loaded its saved revision 101 and TW0002
   loaded its saved revision 102. Each live Identity matched its binding
   and the revision of the sealed registry record. Snapshot block 22
   and cursor motion showed each device using its seeded fit.
2. **Distinct software keys.** The devices used HIDClass\0000 (TW0001)
   and HIDClass\0001 (TW0002) under
   HKLM\System\CurrentControlSet\Services\Class. Each kind-4 Identity
   reported the Parameters path under its own software key, matching
   the path read from the registry.
3. **Capture and Save.** RDCHCF32 /CALIBRATE ran for each device. Each
   accepted four targets, displayed "Calibration saved." and exited
   with code 0. TW0001 saved an X-reflected fit at revision 102 and
   TW0002 saved a Y-reflected fit at revision 103. Live snapshots and
   cursor probes showed the new fits in use.
4. **Cold restart.** Before the client ran again, both devices reported
   the same revisions, byte-for-byte sealed records and live fits as
   after Save. The cursor probes landed at the same mapped positions.
5. **Reset.** After checking PS/2 pointer motion, RDCHCF32 /RESET for
   TW0001 exited with code 0. TW0001 moved with its default mapping and
   held a disabled record at revision 103. TW0002 kept its saved
   revision 103, sealed record, live fit and mapped cursor position.
6. **Replug.** TW0001 was removed from USB2 port 1 and started again
   on port 3. No disk or INF copy prompt appeared.

The install, start and restart boots used Windows ExitWindows. Each
shutdown screenshot shows the dialog asking to quit the program before
quitting Windows. The rig pressed its focused OK button. In all three
boots the guest exited by itself with code 0, as recorded under
"shutdowns" in evidence.json.

All nine checks in each run's `result.json` were true for r24, r25,
r27, r31 and r32: hosted install, cold boot boundaries, distinct software
keys, seed loaded, capture and save, persisted after reboot, reset and
peer retained, replug without disk prompt, and completed without a
runner error. The install, start and restart serial logs, the .rhsn
snapshots and evidence.json record the binding, registry, live fit and
pointer observations.

The first Windows 95 interactive capture reading found a class
registration defect that was fixed in the client.
Run r23 ended with "The display changed. Start calibration again."
The client did not display that message on r24, its repeat r25, r27,
r31 or r32.

## What these readings do not cover

- Every run starts with seeded records. The runs read start load of a
  saved record, a replacement Save over it, Reset and persistence over
  a cold restart. The first Save with an absent binding child is covered
  only by host fixtures, and those substitute the key-creation callback,
  so the production creation of the first binding key is not read
  (calibration-win32-front-end-host.md). A hosted 95 guest reading of
  the first Save with an absent binding child is owed.
- The rig's copy step placed RDCTOUCH.SYS and RDCTOUCW.INF. Setup
  placement and uninstall (task 5.8) are owed.
- The rig kept the generic rdcuhdu.inf off the install medium. Exclusive
  binding against the generic HID match when both packages are present
  is checked on the host only, by the INF ID checks; no guest read it.
  A guest reading of RDCTOUCW.INF binding exclusively against the
  generic HID INF with both packages present is owed.
- These are emulator readings.
