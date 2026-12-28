<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# RDCTOUCH on Windows 98 and Me (T3) host checks

These checks cover the INF and import gates in record 0002, section 25.

- Before the INF change, `python src/wdm/test/tids.py` exited with status 1
  after the NT section byte comparison passed.

  ```text
  FAIL shipped INF: [Version] Signature must be $Chicago$
  FAIL guest INF: [Version] Signature must be $Chicago$
  ```

- The shipped INF had one USB ID in each of five binding sections and
  the guest INF had three. Both kept two empty Windows 8 and later
  sections. The 98 and Me path wrote the two loader values and copied
  the image to `10,System32\Drivers`.
- An altered INF with the `DevLoader` row removed was rejected with
  `[RDC_Install] must write HKR,,devloader,,*ntkern`.
- The host program built from `src/wdm/test/trdcmap.c` matched all 36
  entries in the driver's settings map against `src/include/touch-settings.tsv`.
  The other driver reads are `TouchNative`, `TouchEnable` and `TouchNativeAuto`.

The shared `DriverVer`, HIDClass and class GUID retain the NT package
metadata. The catalog directives are `CatalogFile.NT` and
`CatalogFile.NTamd64`. The shared install base lets Windows 2000 select
the NT install section from the undecorated Models section. The guest-only
vendor collection also has an undecorated null install.

The T3 package readings in section 25.5 remain pending, including the
first HID device installation on 98 SE.

## 9x AddReg encoding follow-up

- With the new INF check and the old INF, `python src/wdm/test/tids.py`
  exited with status 1 after the NT section byte comparison passed.

  ```text
  FAIL shipped INF: [RDC_Install] unsupported 9x AddReg flag: hkr, parameters, touchnative, 0x00010003, 0
  FAIL guest INF: [RDC_Install] unsupported 9x AddReg flag: hkr, parameters, touchnative, 0x00010003, 0
  ```

- With the registry case and the old driver, `trdclife` exited with
  status 1 at `RegDword(key, L"TouchNative", 42) == dword`.
- The shipped and generated guest INFs both passed the AddReg flag
  check. The 39 shared Parameters, including DebugLevel, and
  `TouchNativeAuto` matched the NT fallback values as four
  little-endian bytes, with the same NOCLOBBER flags.
- The direct WinDDK 7.1 build of the WDM host fixture passed all nine runs
  (one lifecycle run and eight control runs). The lifecycle run compared
  a four-byte `REG_BINARY` value with its `REG_DWORD` equivalent and
  verified that binary lengths 0, 1, 2, 3 and 5 kept the default. The
  five-byte query returned buffer overflow from the registry stub.
- An altered INF that replaced the `TouchScrollStep` flag with
  `0x00010001` was rejected as an unsupported 9x AddReg flag. The checker
  also rejected swapped bytes, a missing NOCLOBBER flag and short data.
  A separately built driver copy without the `REG_BINARY` branch exited
  with status 1 at the same registry assertion as the old driver.

## First HID device and final host checks

- Before the HID copy change, `python src/wdm/test/tids.py` exited with
  status 1 after the NT section byte comparison passed.

  ```text
  FAIL shipped INF: [RDC_Install] must copy HIDCLASS.SYS and HIDPARSE.SYS only, with flags 0x22
  FAIL guest INF: [RDC_Install] must copy HIDCLASS.SYS and HIDPARSE.SYS only, with flags 0x22
  ```

- After the change, `python src/wdm/test/tids.py` passed 43 cases with
  zero failures and 38 altered INF copies rejected. Twenty NT and shared
  sections matched byte for byte in the shipped INF and in the guest
  INF after removal of the guest bindings. Both INFs rejected copies
  with the HID copy omitted, the layout list shortened, HIDUSB.SYS
  substituted, the version flag dropped, or HIDCLASS.SYS sourced from
  the driver package.
- Before the INF change, the lifecycle fixture ran the altered driver
  with just the `REG_BINARY` acceptance removed. The four-byte settings
  case exited with status 1 at `RegDword(key, L"TouchNative", 42) == dword`.
- The full `python src/nt/test/hosttest.py` gate ran with MSVC 6.0,
  the NT 4.0 DDK, WinDDK 7.1 and the pinned platform checkout. It
  produced 372 PASS lines, zero failures and 225 altered source copies
  caught, including all nine RDCTOUCH alterations. Both RDCTOUCH builds
  passed their import and map checks. All 48 x86 imports were on the WDM
  1.0 allow list.
- The WSL run of `sh src/core/touch/test/host/build.sh` exited 0 with
  14 PASS lines and zero failures. It passed 13 gesture scripts, 17
  parity fixtures and eight descriptor and I2C protocol fixtures. The
  fixture counts were 187 touch, 1505 descriptor and contact, 1201
  settings, 434 touch host and 72 hybrid touch checks. It caught 47
  altered copies across the touch host, model and parser checks.

## Windows 98 loader and package follow-up

A single 98 SE emulator probe with equal section and file alignments
and a locally built select configuration URB loaded and moved the
pointer. With equal alignments alone the probe stayed at Device Manager
problem 2. This reading covers the diagnosis probes. The completed
package still needs the guest readings of section 25.5.

- The baseline host builds imported
  `usbd.sys!USBD_CreateConfigurationRequestEx` on all three targets.
  The legacy PE had section alignment 0x1000 and file alignment 0x200.
  The checker accepted a PE with mismatched alignments and the planted
  undecorated USBD import. The x86 package lacked `rdctch9x.sys`.
- Both baseline INFs copied the native file on 98 and omitted the
  legacy source in SourceDisksFiles. Both accepted a bare CatalogFile.
- The rebuilt x86, amd64 and x86-legacy images had no USBD imports.
  The x86-legacy image had section and file alignments of 0x20. The
  native images kept 0x1000 and 0x200. The legacy PE check rejected
  the mismatched alignments on a native x86 image.
- The legacy image's 47 imports passed the WDM 1.0 allow list and the
  Windows 98 first edition and 98 SE export checks. The export checks
  rejected the planted undecorated configuration helper for both
  editions. Two versions of the planted host controller filter name
  were each rejected for the edition that lacks that spelling.
- The build and guest package tests compared the two x86 source files
  with their respective built images and checked the guest AMD64
  image. The legacy-only build directory discarded a stale NT INF.
- The shipped and guest INFs passed the 98 copy, source file and
  NT-only catalog checks. Both rejected an added bare CatalogFile.
  The NT sections matched the baseline after omission of the new 98
  source row and generated guest bindings.
- The final NT host, INF, touch core host and guest helper build gates
  each exited 0. The NT gate omitted the platform pin fixture that
  creates a temporary repository and changes its index. The build of
  the legacy target alone also removed a seeded stale NT INF.


## Separate installers and per-device settings

A single 98 SE emulator device-tree reading from the loader diagnosis
put the USB HID devices in class `HID`, under
`Services\Class\HID\nnnn`. It used the HID class GUID shared with NT.

| Host case | Previous code | Corrected code |
| --- | --- | --- |
| Separate shipped and guest INFs | The NT INF contained the 98 install and source file, and the 98 INF was absent. | Each INF passed its own signature, class, copy, Models and settings checks. Both packages had stamped DriverVer fields. |
| NT guest null service | Deleting the AddService row was accepted. | The deleted row, a named service and incorrect flags were rejected. The NT install sections matched the pre-T3 bytes. |
| Interrupt OUT followed by interrupt IN | The transfer size differed from 4096 bytes. | Both pipe entries specified 4096 bytes. The URB and interface lengths covered both entries, and reads used the IN handle. Removing the select URB zeroing exposed the nonzero pool fill. |
| Select URB and submission-copy allocation failures | Both failures cleaned up and a later start worked. | Both still leave no allocation or outstanding request. A later start selects and reads successfully. |
| Two PDOs with different settings | The second device used the first device's scroll step and log policy. | Each device used its own software key and Parameters. The hosted NT and Windows 95 cases kept their RegistryPath reads. |
| Name on the WDM 1.0 allow list but absent on 98 SE | The export check accepted it. | The 98 SE check rejected it. Each retail export list and the WDM 1.0 allow list were checked separately. The legacy image still imported 47 names. |
| Current legacy image | The guest staging step copied an obsolete legacy alias. | The staging step copied the current target output. A standalone legacy rebuild refreshed the shipped 98 and Me package. |
| NT package with only x86 built | The x86 build published the NT INF without its AMD64 source. | The individual build published its image. The combined build published the NT INF beside both images. |
| Reused guest destination | The obsolete AMD64 image survived. | Staging refused the used destination. |
| Windows 2000 Models | The record described decorated Models. | The NT INF retained the undecorated RDC Models and RDC_Install.NT, and the record describes that selection. |

The first edition export names come from the recorded first edition
retail tables. The 98 SE names agree with the retail HIDCLASS and USBD
export tables and the names in the NTKERN and VMM32 binaries.
The original driver and package failures are recorded in the before
transcript. The corrected host cases involved no guest job. The guest
readings in section 25.5 remain pending.

The full NT host suite, including the temporary platform pin checks,
exited 0. The INF policy checks, touch core host suite, and guest helper
build each exited 0. Both test package commands staged into empty
destinations and refused a second run in the same destination.

## Driver-wide logging, checked packages and source disks

| Host case | Baseline | Corrected |
| --- | --- | --- |
| Two attached devices, different DebugLevel values | Set level accepted a value that matched only the second device. | Each Start supplied the driver-wide level. Set level refused the second device's value, reported index 0's value, and applied the matching value to both devices' logging. |
| Halted reader | Set level denied a matching registry value. | Set level read the halted device's key and applied the matching value. |
| Empty device list with control still present | Set level denied the request and reported FFFFFFFFh. | The request was denied, the registry was untouched, and the live level and readback matched the baseline. |
| Legacy staging with different raw and packaged bytes | Staging copied the raw output. | Staging copied the checked package image. |
| x86-only rebuild after a combined build | Staging copied the new x86 image with the old AMD64 image. | The NT package directory was absent and staging failed before writing a guest package. |
| Legacy link followed by a failing WDM import check | Staging copied the failed build's raw image. | The 98 and Me package directory was absent and staging failed before writing a guest package. |
| Missing disk 1 and extra disk 2 in the 98 and Me INF | Both altered copies were accepted. | Both altered copies were rejected. |

Three level cases, three staging cases and two disk ID cases passed.
The full NT host gate, including the temporary platform clone, exited
0 with 782 PASS lines. The native x86, AMD64 and legacy import sets
matched their allow lists at 60, 57 and 47 names. The legacy inventory
matched the tracked handoff and passed both 98 export checks. The INF
gate, touch core host suite and guest helper build each exited 0.
No guest readings were taken for this pass.

## Legacy worker and settings object attributes

The x86-legacy fixture rejects bit 0x200 in object attributes passed to
the worker creation and registry key stubs. With the original driver,
all six legacy cases failed at the registry key assertion. The
two-device case uses the device software key and Parameters subkey.
The hosted-settings and hosted-95-settings cases use the driver path.

All six legacy cases passed with the corrected driver. The legacy
image kept its 47 imports and passed both Windows 98 export checks.

## Legacy worker access mask

The NT host suite built the native and legacy `trdclife` fixtures with
WinDDK 7.1. With the access check in place and the original driver, the
native fixture passed. Five legacy cases that create a worker failed
at `access == THREAD_ALL_ACCESS`. The legacy empty-device case passed.

With the corrected driver, the native fixture and all six legacy cases
passed. The full NT host suite exited 0. The legacy image kept its 47
imports and passed both Windows 98 export checks. The touch core host
suite exited 0 under MSYS2 with MinGW GCC. No guest run was made for
this change.

Both native and legacy fixtures check that every successfully created
worker handle is closed exactly once. In a scratch copy with
`ZwClose(thread)` removed from `Start`, both builds failed at
`worker_closes == starts` in the first worker start in each case run.
Both builds also rejected a scratch variant that closed the handle
twice. The NT and touch core host suites both exited 0 on the real tree.

## Legacy worker shutdown event

With the worker thread-object checks in place and the original driver,
all five legacy cases that create a worker failed at the
KeGetCurrentThread call. The native lifecycle fixture and legacy
empty-device case passed. With the corrected driver, all six legacy
cases passed. The fixture checks that Stop waits on WorkerEnded, that
WorkerEnded is the worker's final signal before termination, and that
Stop waits another 10 ms before clearing the worker marker. The legacy
image imported 44 names and passed the WDM 1.0 allow list and both
Windows 98 export checks.
The NT and touch core host suites both exited 0. No guest run was made.

The legacy worker-ended-early case runs the worker to termination before
Stop waits on WorkerEnded and checks the 10 ms pause while the worker
marker is still set. The legacy no-argument run checks that WorkerEnded
is clear at worker creation, including after a stop and restart on the
same extension. The scratch driver without the pause failed at line 1385
(the worker marker was clear). The scratch driver without KeClearEvent
in Start failed at line 1470 (WorkerEnded was still signalled). Both
cases exited 0 with the real driver.
The NT host suite and the touch core host suite both exited 0.

## Test-only 98 and Me package

With the original build, both the combined and x86-legacy default
package checks failed because the output contained `rdctch9x.inf`.
With the gate in place, both default builds produced and checked the
legacy image without writing `package/9x` or `rdctch9x.inf`. The opt-in
legacy build wrote the INF and the current image, and the next default
build removed that package. A foreign file stopped a rebuild and was
preserved. The legacy image passed both Windows 98 export checks with
44 imports.

The guest staging command refused a default build as the source for a
98 and Me package and accepted the opt-in build. NT guest staging
passed with the default build. The NT host suite and the touch core
host suite (MinGW GCC) both exited 0 in a detached scratch copy. No
guest was run for this change.

## Package cleanup order and ownership

The package cases in `src/wdm/test/timports.py` use temporary package
folders and run the build entry point with compilation stubbed. With
the original build script, a foreign file in either package folder
left the stale 98 and Me INF and image in place. The build also
accepted an NT image in the 9x folder and a 9x INF in the NT folder.

With the corrected script, the default build removed the two stale
files even when a foreign file stopped the build. Each folder kept and
reported the file named for the other package. All four case groups
passed. A regular file at `package/nt/amd64` and empty directories named
`package/9x/rdctch9x.inf` and `package/9x/rdctch9x.sys` were also kept and
reported across the tested build modes.
The full NT host suite exited 0 in a detached copy, including
the native package checks with WinDDK 7.1. The touch core host suite
exited 0 with GCC under WSL. No guest was run for this change.

## Native anchor and redirected packages

With the original driver, the five native anchor cases failed and the
compatibility case passed. With the anchor in place, the host fixture
found one unnamed object before HID registration, kept it through
removal of two touch devices, and saw the named control device deleted
on last removal. The three anchor requests completed without calling
the HID class. The power request started the next power IRP before
completion. Creation failure skipped HID registration, and registration
failure deleted the anchor. The compatibility driver created no anchor.

With the original build script, the two default builds refused the
junctions and left the stale packages reachable. With the corrected
script, the default build removed the junction at either package/9x
or package before reporting the redirect. The target directory and
both files were preserved. The opt-in build refused both junctions
and left them in place. Directory symlinks at both paths gave the
same results under Linux.

The host cases caught the three altered driver builds that delete the
anchor on last removal, route its requests to the HID class, or keep
it after registration fails. The x86 native, amd64 native and x86
compatibility images passed their existing import checks with 60,
57 and 44 imports respectively. The NT host, INF, and touch core
checks and the guest utility build each exited 0.

The XP and Windows 7 service-state and replug cases in record 0002,
section 6.3, are owed.

## Absolute pointer Physical range

On the host, the descriptor test parsed the built descriptor with the
touch core parser and checked the Physical limits of each Input with
its short-item walker. The original descriptor failed
`absolute_physical_range`. Adding the range without clearing it failed
`other_physical_ranges_unset`. With both changes, all 1514 checks passed.

The touch core host suite, INF policy checks and guest utility build
each exited 0. The NT host suite exited 0 with the platform clone and
staged-index fixture omitted. The log-key check rejected the old seal
and exited 0 after the descriptor seal was updated.
