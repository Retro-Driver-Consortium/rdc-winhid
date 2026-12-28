<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0008: the NT images: names, settings, the control device and troubleshooting

Status: proposed; the questions of section 11 are answered. It carries out roadmap tasks 2.2a, 2.2b, 2.3, 2.5, 2.8 and 2.9 for `RDCPS2.SYS`, `RDCSMB.SYS` and `RDCHIDI.SYS` on NT 3.1 to 4.0 and on 2000 to 7, x86 and x64. Record 0006 (troubleshooting) and record 0007, section 8.4 (the control codes) apply here; this record decides only what is NT's. The helper `RDCHMON.EXE` (task 2.4) is record 0009. Citations of the form `platform:` are to rdc-platform-drivers at the commit in `src/platform.commit`.

## 1. What this record decides

1. The names of the images, services, devices and package files, and the INF branding (section 2; tasks 2.2b and 2.9).
2. The SMBus pad ids on 2000 to 7 without the ACPI table reader (section 3; task 2.2a).
3. Where the settings that the platform's shared host does not know are read, and the settings table (section 4; task 2.3).
4. The control device of each image and how it is reached (section 5; task 2.5).
5. The log, the refusal records and the evidence on NT (section 6; task 2.9).
6. The engine and protocol gaps of task 2.3 and the TrackPoint of task 2.8, and what code each reuses (section 7).
7. The slices, tests and readings (section 8), and the approved strings (section 9).

## 2. Names

The images keep the names approved in record 0001, 12.6. The `PLAT*` names still meant the platform's images while the code was being moved (record 0001, section 6). An installed platform input service and a winhid service must not share a name, a device or a key (record 0001, 7.7).

| What | Was | Becomes |
|---|---|---|
| Image files | `platps2.sys`, `platsmb.sys`, `plathidi.sys` | `rdcps2.sys`, `rdcsmb.sys`, `rdchidi.sys` |
| Services, and so the settings keys `Services\<service>\Parameters` | `platps2`, `platsmb`, `plathidi` | `RDCPS2`, `RDCSMB`, `RDCHIDI` |
| The kernel-only hand-off devices (`padif.h`) | `\Device\PlatPs2`, `\Device\PlatSmb` | `\Device\RdcPs2Pad`, `\Device\RdcSmbPad` |
| The control devices (section 5) | none | `\Device\RdcPs2`, `\Device\RdcSmb`, `\Device\RdcHidi`, with the links `\DosDevices\RDCPS2`, `\DosDevices\RDCSMB`, `\DosDevices\RDCHIDI` |
| WDM INFs | `PLATPS2.INF`, `PLATSMB.INF`, `PLATSMOU.INF`, `PLATHIDI.INF`, `PLATHIDK.INF`, `PLATHIMO.INF` | `RDCPS2.INF`, `RDCSMB.INF`, `RDCSMOU.INF`, `RDCHIDI.INF`, `RDCHIDK.INF`, `RDCHIDM.INF`; new: `RDCSKBD.INF` (the keyboard child of section 7.3) |
| NT 4.0 REG and NT 3.x REGINI files | `PLATPS2.REG` and `.INI`, and the same for SMB and HIDI | `RDCPS2.REG` and `RDCPS2.INI`, and the same for `RDCSMB` and `RDCHIDI` |
| The image name in the log's first line (`PLAT_IMAGE.Name`) | `platps2` and so on | `rdcps2`, `rdcsmb`, `rdchidi` |

- **INF branding.** `Provider` is `Retro Driver Consortium`, and so is the `[Manufacturer]` name. The device descriptions are the approved names: `PS/2 Pointing Device (RDC)` (the `i8042prt` mouse with the filter), `SMBus Touch Pad Controller (RDC)`, `SMBus Touch Pad (RDC)`, `HID over I2C Device (RDC)`, `HID over I2C Keyboard (RDC)` and `HID over I2C Mouse (RDC)`. The service `DisplayName` is the name of the controller or function the service drives: `PS/2 Pointing Device (RDC)` for `RDCPS2`, `SMBus Touch Pad Controller (RDC)` for `RDCSMB` and `HID over I2C Device (RDC)` for `RDCHIDI`. A service has one display name, so a child's package (`RDCSMOU.INF`, `RDCSKBD.INF`, `RDCHIDK.INF`, `RDCHIDM.INF`) writes its parent's service name and keeps its own name for the device. The disk name is a draft (section 9). The model section and the install section names become `RDC` and `RDCPS2.*` and so on; Windows does not show them.
- **The version resource.** The images build their resource from winhid's own `src/nt/rdchid.rc`, not from the platform's `platnt.rc`, whose `ProductName` names the platform. `CompanyName` is `Retro Driver Consortium`, `ProductName` is `RDC WinHID` (maintainers' decision: winhid's own version resource, with that product name), and `FileDescription` is the device name (`PS/2 Pointing Device (RDC)` and so on).
- **The bus and child ids that the WDM images create** (`PLATSMB\Mouse`, `PLATI2C\HID` children) are left alone. The I2C children are the platform's ids (`PLATI2C\...`), because the platform's controller creates them. The SMBus image's own child id becomes `RDCSMB\Mouse`, and `RDCSMOU.INF` matches it. The HID over I2C image's own keyboard and mouse children (`wdmhidi.c`) become `RDCHIDI\Keyboard` and `RDCHIDI\Mouse`, so they do not share an id with the platform's `plathidi` image, and `RDCHIDK.INF` and `RDCHIDM.INF` match them.
- **Values move with the rename.** Nothing has been released under the old names from this repository, so no migration code is written. The upgrade risk: a machine where the platform's input services (`platps2`, `platsmb`, `plathidi`) are installed and set up keeps their settings under their own keys, and the RDC images start with their defaults until Setup (task 5.8) copies the values across and disables the old services; installed by hand from these packages before then, both can be present. The run-time refusals of section 7.2 (slice 4d, which lands with this rename) keep them from driving the same device; an install by hand beside a platform input service is otherwise unsupported until task 5.8. `RDCHIDI.INF` and the platform's HID over I2C INF both match `PLATI2C\HID`; which one Windows picks for a device that both match is decided by the INFs' ranks and dates, so the same rule applies: Setup (task 5.8) removes the platform's input INF first. Moving the values of an installed platform input service, and disabling that service with its Start value saved, are the installer's work under record 0001, 7.7 (task 5.8). The REG and REGINI files say so in their comments.
- **The default level.** The packages write `DebugLevel` 1 (record 0006, 3.2) and `DebugPort` 0 (record 0006, 3.3).
- **The names check.** It fails on a `PLAT` provider, a `platps2`, `platsmb` or `plathidi` service or file name, and a device description without ` (RDC)` in `src/nt/inf/`.

## 3. SMBus pad ids on 2000 to 7 (task 2.2a)

The WDM SMBus image links the platform's `acpi.c` only for the Synaptics InterTouch list. `smbtp.c` scans the DSDT and SSDTs for the device holding a `PNP0Fxx` id and collects every id of that device (`ReadAcpiIds`), for `AcpiWhitelisted`, `AcpiForcePad` and `AcpiHasId`, which `DirectProbe` uses. Record 0001, 9.5 decided that on 2000 to 7 these ids come from the PnP tree, with no platform dependency and no dependency on another winhid image.

- **Source.** ACPI.sys enumerates the pad's PS/2 node, and `mouclass` registers the mouse device interface on it. On successful START the SMBus image requests discovery on a work item allocated with `IoAllocateWorkItem` on the SMBus function device and queued with `IoQueueWorkItem`. Discovery uses no PnP notification registration on any system.
  - **The work item**, at `PASSIVE_LEVEL`:
    1. enumerates active mouse interfaces with `IoGetDeviceInterfaces(&GUID_DEVINTERFACE_MOUSE, NULL, 0, &list)`;
    2. opens each interface with `FILE_READ_ATTRIBUTES` (`IoGetDeviceObjectPointer`);
    3. asks the top of that stack for its physical device object (`IRP_MN_QUERY_DEVICE_RELATIONS`, `TargetDeviceRelation`);
    4. reads that object's hardware ids and compatible ids (`IoGetDeviceProperty`, `DevicePropertyHardwareID` and `DevicePropertyCompatibleIDs`);
    5. keeps the ids of a node that has a `PNP0Fxx` id in the same eight-character form `smbtp.c` compares (`SYN3052`, `LEN0036`, `PNP0F13`), each stripped of its `ACPI\` or `*` prefix;
    6. merges the ids under the SMBus image's spin lock only while its generation belongs to a live source, and releases every reference and buffer, including the interface list with `ExFreePool`.
  - **Teardown.** The work context owns the work item, source generation and link list. The routine never accesses the SMBus device extension. The function unpublishes its source and invalidates its work generation under the spin lock on STOP, SURPRISE_REMOVAL and REMOVE. The last source also clears the collected ids. PnP dispatch and unload never drain discovery. On 2000 through 7, the queued I/O work item's reference on the function device keeps the driver image loaded until the routine returns. No synchronized notification unregistration (`IoUnregisterPlugPlayNotificationEx`) is needed.
  - Nothing here depends on `RDCPS2.SYS`, and the pad interface (`padif.h`) does not change.
- **Order.** On 2000 to 7, `DirectProbe` defers its first pass while the ids that have arrived do not decide (below) and less than 10 seconds have passed since `SmbusInit`. It does not wait inside a pass: the shared host calls the image's service under its lock (`platform:src/host/nt/wdm/wdmmain.c`), and a wait there would stall Plug and Play and power. Each service pass still waiting requests discovery, whether or not some ids have arrived. A request from the service queues at most one discovery per second, with only one queued or running across the image. Overlapping START requests share the outstanding discovery. The request is safe at DISPATCH_LEVEL and performs no I/O or wait. After that it goes on with the ids it has, copied from the list under its spin lock.
- **What decides.** An ordinary PS/2 mouse also has a `PNP0Fxx` id, and it can arrive before the pad. Its ids describe that mouse and say nothing about the pad.

| Ids so far | `Smbus` 1 | `Smbus` 2 |
|---|---|---|
| None, or `PNP0Fxx` ids only | wait | wait |
| An id on the InterTouch list, or on the ForcePad list | decide now | decide now |
| Another vendor id, on neither list | wait | decide now |
| The deadline has passed | decide with the ids there are | decide with the ids there are |

  - With `Smbus` 1 an id on neither list leads to no probe, so waiting costs only discovery passes, and a listed pad may still arrive. With `Smbus` 2 every pad is tried, and a vendor id shows that a pad's own node has arrived, so waiting would only leave the pad on PS/2 for longer.
  - Deciding ends discovery for the run. A pad that arrives after the deadline stays on PS/2, as before.
  - The ids collected so far are kept and later passes add to them. A full list keeps a listed id in preference: it replaces an entry that is on neither list, so generic ids cannot crowd out the pad's.
  - The snapshot is copied again at each pass, so `ReadAcpiIds` never works from an earlier copy. Where a discovery step fails (an interface that does not open, a stack that does not answer), the pass adds nothing and the next pass tries again until the deadline.
- **Without ids.** With `Smbus` 1, a Synaptics pad stays on PS/2, as on NT 3.x and 4.0 without the table reader (record 0001, 9.5); `Smbus` 2 tries it. The refusal record says why (reason 42, with `DETAIL` 1 for "no id source"; section 6).
- **The code.** `ReadAcpiIds` keeps its body for the NT 3.1 to 4.0 image. It gets a WDM twin that copies the ids gathered by discovery, under the SMBus image's lock. `acpi.c` leaves the WDM SMBus source list. The map check of the WDM build fails when `AcpiInit` or `AcpiTable` is in the `rdcsmb` map on x86 or x64.
- **NT 3.1 to 4.0** keep the table reader as it is. `acpi.c` is a referenced platform file, not a run-time dependency. The PS/2 image's link of `acpi.c` is dropped (task 2.3, section 7), because nothing in it calls it.

## 4. Settings (task 2.3)

### 4.1 The table

One file, `src/include/rdchset.tsv`, holds the settings table of record 0001, 12.1. It has one row per name, with these columns: name, type (dword or string), default, minimum, maximum, the systems that read it (`w2k-7(smb,hidi)` names the only images that read it on 2000 to 7, where fewer do than on NT 3.x and 4.0), the images that read it on NT, where it lives (the key), who reads it (`host` for the shared host, `winhid`, `helper`, or `later` for a name that no code reads yet), and the `docs/using/` page. The packages write a name only when an image of theirs reads it. A `later` name is in no package, and its page says that it has no effect yet. The `Stick*` names are `later` until task 2.8. Even then the packages do not write the stick's hardware registers, because a value that is present is written to the device (record 0001, 19.3). `touch-settings.tsv` stays as the touch rows and is read with it. A generator writes `rdchset.h` from the table (the names and defaults as C constants) for the drivers, the clients and the host tests. The settings check (task 1.4, "settings") compares:

1. every `OsGetConfig` and `RdcGetConfig` name in the NT sources against the table;
2. every value that a REG, REGINI or INF file writes against the table and the image;
3. every name in the table against its `docs/using/` page.

### 4.2 Names the shared host does not know

`platform:src/host/nt/ntos.c` reads only the names in its own list (`Config[]`, "every name a module or the host asks `OsGetConfig` for must be here"). The new names of 12.1 are not in that list: `TouchpadDragLock`, `TouchpadPinch`, `WheelMode`, the `Stick*` names and the rest. Adding them to the platform's file for winhid's sake would make the platform carry winhid's settings, and section 14 of record 0001 is taking that the other way.

So winhid reads its own new names with its own reader, `src/nt/rdchset.c`, in the way `ntos.c` reads its list:

- **When.** Once, at `PASSIVE_LEVEL`, in winhid's driver entry (5.2), from the `RegistryPath` argument and before the shared `DriverEntry` is called. On NT 3.x and 4.0 the shared `DriverEntry` runs the image's `Init` and the boot service passes, which detect the pads and run `PtpInitPad`, before it returns, so the cache must be full before it is called. Every name of the table that the image reads is read into a non-paged cache.
- **Where.** The `Parameters` key first, then the service key itself, as `ntos.c`'s `ReadConfig` does. With a NULL or zero-length `RegistryPath`, the cache uses the host's `\Registry\Machine\System\CurrentControlSet\Services\<service name>` fallback and keeps defaults if the image's service name is missing, empty, or has no terminator within the space available in the 256-WCHAR path buffer.
- **The call.** `RdcGetConfig(name, default)` answers from the cache at any IRQL and makes no registry call. Pad detection runs at `DISPATCH_LEVEL` on 2000 to 7 (the shared `wdmmain.c` calls the image's service from its poll) and may run at the controller's interrupt level, so `PtpInitPad`, the engine's `Settings()` and the stick settings all read through the cache.
- **Ranges.** Each value is clamped to the table's range at the read: a value below the minimum becomes the minimum, and one above the maximum becomes the maximum. The first such value of each name is logged once, at level 1.
- **Device<n>** subkeys (record 0001, 12.1) are read into the same cache at the same time, for the indexes the table names, when the first module that needs them comes.
- The names already in `Config[]` stay on `OsGetConfig`.
- A host test fails when any registry routine is called above `PASSIVE_LEVEL` (the harness tracks the IRQL), and when `RdcGetConfig` reaches the registry at all.
- Live changes (record 0001, 12.2) go through the control device and update the cache; they come with the settings functions of task 5.x.

### 4.3 `DebugLevel`

One rule on every system (record 0007, 8.1): a missing value is 1, and a value above 2 is taken as 2.

The shared host's levels are `LOG_ERR` 1, `LOG_INFO` 2, (3) and `LOG_TRACE` 4. The host reads `DebugLevel` into `UsbDebugLevel` as it is (`platform:src/host/nt/ntmain.c`, `wdmmain.c`). The shared host passes `LOG_INFO` (2) to `OsGetConfig` as its default for a missing `DebugLevel`, and winhid defaults to 1 under record 0007, 8.1 and overrides the host's level through its `Init` mapping.

- **winhid's own lines** go through `HidLog` (6.1), which filters by `DebugLevel` 0 to 2 itself, so they never depend on the host's mapping.
- **The shared host's lines** are filtered by `UsbDebugLevel`. The shared `DriverEntry` sets it from the raw `DebugLevel`, so the image's `Init` sets the mapping below as its first step, before any module runs:

| `DebugLevel` | `UsbDebugLevel` | Shared host lines kept |
|---|---|---|
| 0 | 0 | none |
| 1 (and a missing value) | 2 (`LOG_INFO`) | errors and information |
| 2 (and any value above 2) | 4 (`LOG_TRACE`) | everything |

- The host's banner, written inside the shared `DriverEntry` before `Init` sets the mapping, is filtered by the raw value: the value 1 drops it. So `Init` writes winhid's own first line, through `HidLog` at level 1 (`nt: %s %u.%u.%u.%u, log level %u (as read %u)`).
- `LEVEL_READ` in the log answer is the value as read; `LEVEL` is the one applied.

## 5. The control device (task 2.5)

### 5.1 One named device per image, on every NT

Record 0001, 12.4 gave NT 3.x and 4.0 a control device per image, and 2000 to 7 a device interface on each instance. This record makes it a named control device on 2000 to 7 too (maintainers' answer to question 1). The reasons:

- A device interface is opened through the top of its device stack. On the `i8042prt` mouse that is `mouclass`, and on the I2C HID keyboard and mouse children it is `kbdclass` and `mouclass`. The class drivers take the create and the I/O controls; they do not pass them down to the filter or the function driver.
- Record 0006 wants one log per image, which "every instance answers". A named device gives that once, with no instance list.

| | NT 3.1 to 4.0 | 2000 to 7 |
|---|---|---|
| Device | `\Device\RdcPs2` (and so on), `FILE_DEVICE_UNKNOWN`, buffered | The same |
| User-mode name | `\\.\RDCPS2`, `\\.\RDCSMB`, `\\.\RDCHIDI` | The same |
| Created | In winhid's driver entry; kept while the system runs (the image never unloads) | When the first instance's device is added, deleted when the last instance is removed (5.5) |
| Codes | `src/include/rdchctl.h` (record 0007, 8.4): device type 8D42h, functions 800h to 805h | The same |
| With no started instance | Not a case: the image is a system-start service | The image is unloaded; the refusal records carry the reason (record 0006, 3.4) |

### 5.2 How the image reaches its requests

The shared host owns the driver's dispatch table and its `DriverEntry`:

- `platform:src/host/nt/ntmain.c` refuses a user-mode create and every user-mode request on its own device. It passes only `IOCTL_PLAT_PAD_QUERY` and `IOCTL_PLAT_I2C_QUERY`, from kernel mode, to the image.
- `wdmmain.c` refuses user-mode creates on its control device. Its `DispatchOther`, `DispatchPnp` and `DispatchPower` take every device's extension to be its own, so a request that reached them for winhid's device would be read through a foreign extension: `ReadFile` would reach `WdmPass` with a meaningless `Lower`, and `RegisterDeviceNotification` sends `IRP_MN_QUERY_DEVICE_RELATIONS` (`TargetDeviceRelation`) to any handle.

These rules protect the hand-off tables and stay as they are. winhid's control device is a device object of its own, with its own extension, which starts with a tag (`RHCD`) and the image's identity. The order is:

1. **Entry.** The shared host's `DriverEntry` is compiled under another name (`/DDriverEntry=PlatDriverEntry` on the shared host objects only, never on `rdchctl.c`), and winhid's entry, in `src/nt/rdchentry.c`, is the image's `DriverEntry`. The images keep their link entry as it is: on the WDK 7.1 builds that is `GsDriverEntry`, which sets up the `/GS` cookie and then calls `DriverEntry`, so the cookie is set before any of winhid's code runs.
2. **Settings.** winhid's entry fills the settings cache from its `RegistryPath` argument (4.2).
3. **The shared entry.** It calls `PlatDriverEntry`. If that fails, it returns that status and does nothing else.
4. **Never fail after that.** Once the shared entry has succeeded, its threads, timer and interrupts are live. NT 3.x and 4.0 never unload the image, and on 2000 to 7 Windows does not call `Unload` after a failed entry, so a failure returned now would leave running code in a freed image. From here winhid's entry always returns success. A step that fails is left out: the image runs without a control device, and winhid's wrapper, where it was installed, passes every request through to the shared routines. The reason is logged at level 1 (`nt: the control device was not created (%08x); the log cannot be read`). The control failure path calls the refusal hook with reason 99, `DETAIL` 1 and the status. The hook discards these values until task 2.9 implements persistence.
5. **Wrapping.** It replaces every entry of the driver object's `MajorFunction` table with winhid's routine, keeping the routine it replaced. The number of entries comes from the object's `Size`, which on x86 gives 22 on NT 3.1 and 3.5 (0x90 bytes), 24 on 3.51 (0x98) and 28 on 4.0 (0xA8), never more than the kit's `IRP_MJ_MAXIMUM_FUNCTION + 1`. Another pool block can follow the object, so nothing past its end is read or written. Should a request for one of the shared host's devices reach the wrapper on NT 3.x or 4.0 without a saved routine, it is completed with `STATUS_INVALID_DEVICE_REQUEST`. On 2000 to 7 it does the same for `DriverExtension->AddDevice` (5.5) and `DriverUnload`. All of this happens before `DriverEntry` returns. On 2000 to 7 no `AddDevice` and no request can arrive before then. On NT 3.x and 4.0 requests to the shared host's own devices may arrive while the shared entry runs; they reach the shared routines directly, which is what the wrapper would do with them.
6. **Dispatch.** winhid's routine looks at the device. A device whose extension does not carry winhid's tag (every device of the shared host) goes to the routine it replaced, unchanged. winhid's control device is served by winhid alone:
   - create, close and cleanup (5.3, and 0009 section 3 for cleanup);
   - device control (5.4);
   - `IRP_MJ_PNP`: completed with the status it came with;
   - `IRP_MJ_POWER`: `PoStartNextPowerIrp` on 2000 to 7, then completed with the status it came with;
   - `IRP_MJ_SHUTDOWN`: on NT 3.x and 4.0 it only completes the pending waits of record 0009; the device stays;
   - every other major function: `STATUS_INVALID_DEVICE_REQUEST`.
7. **The device.** On NT 3.x and 4.0 it is created here; on 2000 to 7 with the first instance (5.5). It is created with its security in place before it can be opened (5.3), then the link is made, then `DO_DEVICE_INITIALIZING` is cleared by winhid on every NT.

The harness test sends every major function to the control device and to a shared-host device, and checks that each is answered by the right routine and that no shared routine ever sees winhid's device.

### 5.3 Access

- **Create.** A create on the control device with a non-empty `FileName` is refused (`STATUS_OBJECT_NAME_NOT_FOUND`), because `FILE_DEVICE_SECURE_OPEN` is not honoured on NT 3.x and early 4.0.
- **Who may set the level.** Device security cannot be set the same way on every NT: `ZwSetSecurityObject` is first exported by 2000's kernel, and the default security of a named device grants write to everyone, so the I/O manager's `FILE_WRITE_ACCESS` check of the Set level code is not enough by itself. So winhid decides at create:
  - User-mode creates and kernel-mode creates with `SL_FORCE_ACCESS_CHECK` both use the user-mode access check. Other kernel-mode creates are granted, with all file access for `MAXIMUM_ALLOWED`.
  - The create routine runs `SeAccessCheck` against a descriptor built in code: read for everyone, and all access for administrators (S-1-5-32-544) and the system (S-1-5-18).
    - The subject is the requester's security context (`IrpSp->Parameters.Create.SecurityContext->AccessState->SubjectSecurityContext`). It is locked with `SeLockSubjectContext` for the check, passed with `SubjectContextLocked` TRUE, and unlocked after.
    - The access it checks is the one the opener asked for, `AccessState->OriginalDesiredAccess`, mapped with the generic mapping. `SecurityContext->DesiredAccess` is not used when there is an access state, as hardening: the check must not depend on what the I/O manager leaves in that field. In ReactOS 0.4.16 (`ntoskrnl/io/iomgr/file.c`) it holds only what the device's own descriptor has not granted yet, so an administrator's write open would not get the mark there. Windows was not seen to do that: on NT 4.0 SP1 and XP SP3 a driver with the older check, which used the field, passed the same readings. There is no such control reading for NT 3.51 and 7 x64. A kernel-mode create without an access state uses `DesiredAccess`.
    - The mark comes only from this check's own grant for the opener's token, or from a kernel-mode create that is not forced to a check. Neither the handle's access nor what the I/O manager has granted can set it, so a user without write access in winhid's descriptor never gets it.
    - The generic mapping is built in code (file read, write, execute and all), because NT 3.1 lacks `IoGetFileObjectGenericMapping`, first exported by NT 3.5.
  - A create asking for write access that the check refuses is refused (`STATUS_ACCESS_DENIED`).
  - A create that is granted write access marks its file object (`FsContext`).
  - Set level and mouse grab (record 0009, section 3) are served only on a marked file object, and are refused with `STATUS_ACCESS_DENIED` otherwise, whatever the handle's access. On NT 3.x and 4.0 a `MAXIMUM_ALLOWED` open can give a handle write access that the check here did not grant.
- **No kernel mutex in the legacy images.** On NT 3.1, rdcps2.sys stopped the system with `MUTEX_LEVEL_NUMBER_VIOLATION` (0x0D) after the keyboard class connected; NT 3.51 and 4.0 ran the same image. NT 3.1 checks the levels of the kernel mutexes a thread holds. Which acquisition tripped that check was not established. The image's only kernel mutex was the aux worker's, so it now serializes with a synchronization event, which has no level, and the build fails if a legacy image imports `KeInitializeMutex`. With the changed image NT 3.1 ran the pad, keyboard, access and RDCHMON readings ([NT input guest readings](../testing/nt-input-guest-readings.md)).
- **Section alignment.** NT 3.1 refuses a driver linked with the NT 4.0 DDK's alignment of 0x20 (error 193), while 3.5 and later load it. The legacy images are linked with 0x200, and the build fails for an image with less. The import check alone does not show this.
- **Exports.** The slice checks every routine it uses against each kernel export list (`src/nt/build/*/ntoskrnl.exp`, NT 3.1 included). It looks up by name, or leaves out, anything missing on an older system, and says which in `docs/using/`.
- **Readers.** The other codes are `FILE_ANY_ACCESS`, so a standard user reads the log, the records and the evidence. The wheel and button functions have their own owner rule (record 0009, section 3).
- **The test.** A standard user's Set level and mouse grab fail and an administrator's succeed, on NT 3.51, 4.0, XP and 7 (batch B1 of section 8). The host fixture models the stricter I/O manager, ReactOS's: it reduces `DesiredAccess` by what the device's descriptor grants before the create arrives.

### 5.4 The functions

| Code (record 0007, 8.4) | NT answer |
|---|---|
| Get version | The one layout of every system (agreed through the maintainers; `rdchctl.h` carries it): dword 0 the version as `(major << 8) | minor`; dword 1 the capability word; dword 2 the driver code (`RDCH_DRV_*` of `rdchdiag.h`). An 8-byte buffer gets dwords 0 and 1. The capability word: bit 31 valid; functions: bit 0 PS/2, 1 SMBus, 2 I2C HID client (bit 3, pointer delivery, is 9x only; bits 4 and 5 are the touch drivers'); diagnostics: bit 8 log, 9 refusal records, 10 evidence, 11 snapshot, 12 set level; the helper's channels: bit 16 wheel wait, 17 mouse wait, 18 mouse capture, 20 zoom detents in wheel wait (record 0009). Each image sets only what it serves; the other bits are 0 |
| Get diagnostics | Record 0006, 8.1 and 8.2, with the in-memory refusal records |
| Get log | Record 0006, 8.2 |
| List devices | The evidence entries (record 0006, section 5), at most 16 |
| Set level | 0 to 2; anything else `STATUS_INVALID_PARAMETER`; a marked file object only (5.3). It sets the level by 4.3 and does not write the registry (the client writes `DebugLevel`, record 0006, 3.2) |
| Get snapshot | Record 0007, 10.4, by device index, with its level-2 rule |

The helper's wheel and button functions (record 0009) take 806h to 809h in `rdchctl.h`. That header is shared with the VxD's lane, so the maintainers number them there.

### 5.5 Lifetime on 2000 to 7

A control device that is not a Plug and Play device keeps a PnP driver loaded if it outlives the last instance. So:

- winhid's `AddDevice` wrapper counts an instance only when the shared `AddDevice` has attached a new device to the physical device object: the top of that object's stack changed and is one of this driver's devices. The PS/2 filter's `AddDevice` returns success even when it filters nothing. The control device is created with the first counted instance.
- The `IRP_MJ_PNP` wrapper sees `IRP_MN_REMOVE_DEVICE` on an instance. After the shared routine has handled it, the wrapper drops the count; at zero it completes the pending waits, marks the control device deleted, deletes the link and calls `IoDeleteDevice`.
- **A deleted device that is still open.** `IoDeleteDevice` keeps the device, and its name, until the last handle closes, and the helper keeps its handles. While a handle stays open:
  - The deleted device answers every request except close and cleanup with `STATUS_DELETE_PENDING`, and takes no new wait.
  - The next first instance (a pad disabled and enabled again, a driver update, a remove and add) may find the name still taken (`STATUS_OBJECT_NAME_COLLISION`). The instance still starts.
  - The control device is created again at a later `AddDevice` or by a control-owned retry thread at `PASSIVE_LEVEL`. The first publication attempt creates the retry thread. If thread creation fails, the image reports the status through the control failure path and tries again on the next publication attempt. The thread waits until a collision is reported, then retries once per second while attached instances remain. A fixture fails thread creation once and retries on a later AddDevice. The instance list and retry share a mutex. Last remove disarms retry before forwarding remove. Unload signals and joins the thread. No host service pass or instance device reference is needed. A host fixture frees the name with host service suppressed.
  - The helper closes a handle whose wait or capture fails, and opens the device again (record 0009, 2.1), which frees the name.
- `Shutdown` completes the pending waits.
- The `DriverUnload` wrapper waits for winhid's queued work items (6.2), then calls the shared `Unload`, which frees `NtRegistryPath`. The work-item-only SMBus design uses `IoAllocateWorkItem` and `IoQueueWorkItem` to run ID discovery on the SMBus function device. The queued device reference keeps the image loaded until each routine returns, so the wrapper needs no separate wait for SMBus discovery. PnP stop, surprise removal and remove only unpublish the source and do not wait.

## 6. Troubleshooting on NT (task 2.9)

### 6.1 The log and the start head

- **The ring.** The ring is the shared `ntos.c` ring (32 KB, `OsLogStr`, `OsLogRead`). The shared files keep no running total of lost bytes, so `DROPPED` is FFFFFFFFh. `FULL` is set when the total written reaches the ring's size; winhid counts the bytes its own lines add and the bytes the host's lines add through a counting wrapper. Where the host writes past the wrapper, `FULL` is set from `OsLogRead` returning the whole ring.
- **The wrapper.** `HidLog(level, fmt, ...)` (`src/nt/hidlog.c`, winhid code) drops a line whose level is above `DebugLevel` (0 to 2, 4.3), formats the rest, prefixes its function (`ps2:`, `smb:`, `i2c:`, `nt:`), writes it to the ring through `OsLogStr` (so the host's own filter does not apply to it), and keeps it in the 4 KB start head while the head has room. A line that does not fit is left out whole, and the head then stops (`HEAD_FULL`).
- **Converting the code.** Every `UsbLog` call in winhid's own NT code becomes `HidLog` with its level: `src/nt`, `src/core/ps2/nt`, `src/core/smbus/nt`, `src/core/i2chid/nt` and `src/core/engine/nt`. A check fails the build when a `UsbLog` call remains in those folders outside `hidlog.c`. A second check fails when a log call in a keyboard path passes a scan code, a key byte or a key state: `ntps2.c`'s keyboard bytes, `hidin.c`'s keyboard report and `ntinput.c`'s keyboard port. This follows record 0007, slice 4a. The keyboard check does not wait for `HidLog`: `scripts/check_log_keys.py` covers every log call of every image and of the referenced platform files now, and a host test feeds different keys at level 2 and checks that HID over I2C emits no line for live input or repeated reports. Length and repetition can disclose input from a composite device. Lines the shared host writes reach the ring by its own level.
- **Known limit (maintainers).** The PS/2 startup log records controller set-up outcomes, including whether the keyboard is present, whether the controller was found and the IRQ results. Keys pressed during controller set-up can change those outcomes, which cannot show which key was pressed.
- **Lock.** The head is written under a spin lock, because lines come from the poll DPC and the interrupt's DPC. A line at `DIRQL` is not written; the existing code writes none there.

### 6.2 Refusal records

`src/core/diag/rdchdiag.c` and `rdchdiag.h` (record 0007, slice 1) hold the version 1 layout, the slot rule, the clear rule and the 16 once-per-reason entries. NT adds only the store:

- **The place.** `HKLM\SYSTEM\CurrentControlSet\Services\<service>\Diagnostics`, under `NtRegistryPath`. The values are `Refusal0` to `Refusal7` (`REG_BINARY`) and `Overwritten` (`REG_DWORD`).
- **When.** A decision made at raised IRQL queues a work item that writes the changed slots at `PASSIVE_LEVEL`: `IoQueueWorkItem` on 2000 to 7, on the control device or, while there is none (5.2 step 4, 5.5), on the instance's own device (either holds the image until the item has run), and `ExQueueWorkItem` with `DelayedWorkQueue` on NT 3.x and 4.0 (the image never unloads). winhid counts its queued items; the unload wrapper (5.5) waits for the count to reach zero on an event. A decision made at `PASSIVE_LEVEL` writes at once. The registry is flushed with `ZwFlushKey` after the write, so that a failed start that unloads the driver leaves the record.
- **When it is read.** The slots are read at `Init`, so a record from the previous start is in the answer of Get diagnostics, marked by its uptime. The clear rule writes the cleared record over a slot only when that slot held a refusal.
- **Failed WDM starts.** On 2000 to 7, when every instance of an image fails, Windows unloads the image after `IRP_MN_START_DEVICE` fails. The record is written before the start IRP is completed, at `PASSIVE_LEVEL` (start runs there), so it is on disk before the unload. This is the reading of task 2.9-R with the I2C child.
- **Writers.** A refusal is written where the decision is made. For PS/2 that is `ntps2.c` and `ps2pad.c` for NT 3.x and 4.0, and `wdmps2.c` for 2000 to 7. For SMBus it is `smbtp.c` and `smbus.c`, with the reasons of record 0006, 4.4 at the existing log lines that say why a pad stays on PS/2. For I2C it is `i2chid.c` and `img_hidi.c` and `wdmhidi.c` (reasons 10 to 23). Windows refusals (60 to 64) are written in the WDM start paths and in `NtInputCreate` failures. Each existing "why" log line gets its reason number; the slice lists them all.

### 6.3 Evidence

One entry per device found (record 0006, section 5), at most 16 per image, filled where the device is identified. For PS/2 that is after the pad probe, with the Synaptics, ELAN, ALPS or TrackPoint ids in `FW1` to `FW4`. For SMBus it is after the RMI4 or ELAN query, and for I2C after the HID descriptor. Entries live in non-paged memory and are copied under the same lock as the head.

### 6.4 The packages

- The INFs and the REG and REGINI files write `DebugLevel` 1 and `DebugPort` 0 in `Parameters`.
- Uninstall: the WDM INFs cannot delete a service's subkey on device removal. `docs/using/` gives the steps until the installer of task 5.8 does it. That installer removes `Services\<service>\Diagnostics` with the service.
- "What the drivers write themselves" in `docs/using/` lists `Diagnostics` and its values, for the settings check (record 0006, section 9).

## 7. The engine, the protocols and the TrackPoint

### 7.1 What is reused

- **The NT gesture engine** (`src/core/engine/nt/ptp.c`, from the platform's WINUSB 1.4 copy) takes drag lock and pinch (G6, G7) from USBWIN 1.3's `usbwin:src/nt/src/ptp.c` (SHA-256 `40cb03124198145296e23f0ccea88628391157a11533df1e97e5089a0c7fab5b`), recorded in `NOTICE.md` under the maintainers' statement that USBWIN 1.3 is GPL-2.0-or-later (record 0009, section 9). The parts are `Settings()` (`TouchpadDragLock`, `TouchpadPinch`, both default 1 there; the defaults here are set in the settings table and are a maintainers' decision, question 3), the drag lock in `Frame()`, and the pinch decision with its `CtrlKey` wheel. The finger that may still be a tap and does not move the pointer (G14) is already in that engine. Task 2.3 adds its test row (a double tap whose second touch moves less than the double-click rectangle produces no motion between the clicks) and does not change the code unless the test fails.
- **The Precision Touchpad checks of record 0001, 10.1** are host tests with descriptor fixtures: Contact Count Maximum above five, no Scan Time, buttons 2 and 3 as separate fields, the latency-mode features, and no physical size. A fixture that fails becomes a fix in its own commit.
- **Pinch on legacy NT.** Keep the setting and defaults. PS/2 and HID
  over I2C can publish the legacy keyboard port used by OsKbdInput.
  Pinch needs that port and a Windows that handles wheel messages
  (NT 4.0 SP3 and later). Otherwise the driver leaves two-finger
  scrolling alone and logs the disabled pinch once per loaded image at
  level 1, with the approved line of section 9. The helper has no zoom
  route on these systems, because it needs session notifications.
  - A pinch detent goes to the mouse class directly, whatever WheelMode
    says. MouseInvertWheel reverses scrolling and never a pinch, on any
    route and any system. Through the wheel channel it would reach the helper as plain
    scrolling, after Ctrl is up again.
  - The legacy keyboard port keeps the state of section 7.4: physical
    Left Ctrl, pinch Left Ctrl, what kbdclass accepted, and an owed
    break. The connection lock protects it. No detent is sent when
    kbdclass declines the make. A declined break is tried again by the
    image's service pass and before the next make. A physical Left Ctrl
    of this port stays held when a pinch ends.
  - Keys that go to another port's class device (text-mode setup) take
    no part in pinch: the make is refused while that route is in use.
- **A pinch keeps the route it started with.** A two-finger gesture that
  starts without a pinch route scrolls until the fingers lift, also if a
  route appears. A gesture whose route goes away stops zooming and
  scrolls until the fingers lift. The change itself gives no zoom or
  scroll detent: the distance and the sums start again from the current
  contacts. Section 7.3 describes the routes on 2000 to 7.
- **Precision Touchpad buttons.** The HID over I2C 1.0 GET_REPORT command
  reads the Button Type feature (Digitizers 0x59, Precision Touchpad
  required top-level collection, Device Capabilities report). Only value
  2 selects a direct button 1. Use the ClickPad mapping if the field is
  absent or the report cannot be read. Usages 2 and 3 stay direct in both
  cases. Host fixtures check two-finger and corner clicks, the extra
  buttons, and direct button 1 for value 2.
- **Coordinate ranges.** Clamp unusable axis ranges to one before any
  gesture uses them. Host fixtures cover zero ranges and distance
  calculations.
- **ALPS v7 on NT (P6)** is already in the moved `src/core/ps2/nt/ps2pad.c` (`AlpsV7`, from WINUSB 1.4, following Linux's `alps.c` as its notice says), with packet fixtures in `src/core/ps2/nt/test/tps2pad.c`. Record 0001's row P6 still calls it a gap. Task 2.3 checks the fixtures against Linux's `alps.c` and `alps.rst`, adds what they lack (two contacts, the button pad, the trackstick packet), and corrects row P6. Nothing is copied from USBWIN 1.3's `ps2pad.c`, because that file is marked as following Linux.
- **The TrackPoint (task 2.8, record 0001, section 19).** It is written new, as record 0001, 19.9 decides: a module `src/core/ps2/tpoint.c` with `tpoint.h`, GPL-2.0-only, following Linux's `trackpoint.c` and `trackpoint.h`, with its `NOTICE.md` row. Neither USBWIN 1.3 nor TOUCHWIN 1.0 has a TrackPoint command set. Its middle-button scrolling uses the engine's existing `Stick()` path, carried from WINUSB 1.4. The module is called from:
  - `ps2pad.c`'s probe, after the pad probes and before the knocks (19.2);
  - `ntps2.c` on NT 3.x and 4.0;
  - `wdmps2.c` through `PS2PAD_IO` on 2000 to 7;
  - the pass-through for Synaptics and ALPS v2 (19.4).
  Its settings (`StickEnable`, `StickSensitivity`, `StickSpeed`, `StickInertia`, `StickPressSelect`, `StickMiddleScroll` and the Advanced names of 19.7) are read through `RdcGetConfig` (4.2). Only the settings that are present are written (19.3).
- **The QEMU TrackPoint model (task 1.5)** follows the `synpad` model's form in `qemu-models/`, with the variants IBM and ALPS and the register file of 19.3.

### 7.2 Removed links and the skew rule

- `acpi.c` leaves the PS/2 image on NT 3.x and 4.0, and leaves the WDM SMBus image (section 3). The map check covers both.
- **The skew rule on NT (record 0001, 7.7)** at run time:
  - `RDCPS2` refuses to start, with reason 4, when another upper filter on the same mouse is `platps2`.
  - `RDCPS2`, `RDCSMB` and `RDCHIDI` refuse to start, with reason 3, while the development image `platnt` runs. The check looks for the running driver at startup.
    The pinned combined image has an anonymous shutdown device. The check tries
    `\Device\PlatNt` first and then uses the pinned host's `NtRefDriver` to reference
    `\Driver\platnt` on NT 4.0 and later. The host resolves the object-manager
    exports at run time. This uses the live driver object because the service
    Start value is configuration and the pinned build has no named marker.
    NT 3.x has neither the exports this lookup needs nor a supported loaded-module
    query. A platform build that still carries the combined input modules needs
    to expose the named marker for automatic detection on those systems.
  - On NT 3.x and 4.0, `RDCPS2` refuses while `platps2` runs. It is found by `\Device\PlatPs2`.
  - The installer's side of 7.7 is task 5.8.

### 7.3 The Ctrl key of pinch zoom on 2000 to 7

Pinch zoom (G7) uses Ctrl plus wheel. On NT 3.x and 4.0 the
participating images use their legacy keyboard port. On Windows 2000
through 7 the maintainers superseded option (a), the kernel filter on
the i8042prt keyboard. RDCPS2 leaves the keyboard stack untouched.

- On PS/2 pads, RDCHMON sends Ctrl and wheel from user mode when the
  image signals zoom detents through 806h (record 0009, section 4.1).
  The WDM engine permits pinch when a keyboard child is ready or
  when RdcAgentPinchRoute reports a ready RDCHMON channel.
- RDCSMB and RDCHIDI keep their keyboard children (RDCSMB\Keyboard and
  RDCHIDI\Keyboard) for pads with TouchpadPinch set to 1. The HID over
  I2C child can serve a pad without a keyboard collection. The children
  connect to kbdclass through ntinput.c. RDCSKBD.INF and its device name
  SMBus Touch Pad Keyboard (RDC) remain drafts.
- The host pin in src/platform.commit, f139a250c55abbdce392c8dc21e0405e7c70c574,
  supplies src/host/nt/wdm/wdmmain.c. AddDevice at lines 585-598 allocates
  WDM_EXT, NT_PORT_STATE for WDM_INPUT_PORT, and the role's ExtensionBytes
  in one device extension. It passes the address immediately after WDM_EXT
  to NtInputInitPort. The host has no role storage accessor. RdcPinchOf
  locates the keyboard role storage immediately after that NT_PORT_STATE.
  Both keyboard roles use the size checked at compile time against
  RDC_PINCH_PORT. The host fixture compares the helper's address with the
  end of the port state actually installed by the pinned AddDevice.
- On the keyboard child route, send Ctrl make before a zoom detent
  burst. Emit the zoom wheel directly to the mouse class, regardless of WheelMode, only when the route accepts the make. The helper fallback still uses the zoom count in 806h. A host fixture holds a helper wait while a keyboard-child detent reaches the class. Send Ctrl break after 150 ms without
  a detent, at pinch end, lost contact, child removal, power-down or
  unload, whichever comes first. Release Ctrl before reinitializing
  the pad. A key or click within 150 ms of a zoom detent can still get
  Ctrl while it is held. Two-finger scrolling remains available without
  a pinch route.
- Draft limits for PS/2: pinch works on XP through 7 while RDCHMON
  runs with session notifications. On Vista and 7, zoom into an
  elevated window requires an elevated RDCHMON.
- Host tests cover child enumeration and connection, rejected makes,
  detent ordering, quiet time, contact loss, restart and teardown.
  Guest readings cover pinch zoom on XP x86 and 7 x64 with the I2C rig
  and, once the channel lands, with the PS/2 pad and RDCHMON.
- Limit of the keyboard child and of the legacy port: each knows only
  the Left Ctrl of its own port. Windows keeps one state for all
  keyboards, so if the user holds Left Ctrl on another keyboard, the
  break at the end of a pinch releases it until the key is pressed
  again. No documented kernel interface gives a port driver the state of
  another keyboard. The helper route does not have this limit
  (record 0009, section 4.2).

### 7.4 Port request and pinch lifetime

- Match the platform port policy at 0becd7e (platform issue 06).
  Public device control is refused with STATUS_ACCESS_DENIED for user
  mode and STATUS_INVALID_DEVICE_REQUEST for kernel mode. Internal
  connect, disconnect, enable and disable require kernel mode and
  refuse user mode with STATUS_ACCESS_DENIED. Internal buffered
  queries and settings accept either mode. The PS/2 filter used in the WDM build
  completes pointer-carrying requests locally unless they are kernel-mode
  internal requests, using the same refusal statuses.
- The composite I2C keyboard port tracks physical and pinch Left Ctrl
  separately and sends a class transition only when their combined state
  changes. A pinch break leaves physical Ctrl held, and a physical break
  leaves pinch Ctrl held. Fixtures cover physical Ctrl held before pinch
  and pressed during pinch. The SMBus keyboard child carries pinch alone.
- A Ctrl break declined by kbdclass remains pending after final close
  or disconnect. The next successful CONNECT attempts that break
  before a new Ctrl make is allowed. The worker continues to retry
  while a class callback is available. When the keyboard port is
  removed and cannot reconnect, attempt the break, then discard any
  remaining obligation and log it once.
- The RDCSMB and RDCHIDI power dispatch blocks new Ctrl makes and
  attempts the break before a keyboard port SET_POWER to a sleeping
  device or system state. It records the previous value of the
  corresponding block flag under the port remove lock and connection
  lock. S0 and D0 requests leave the flags alone at dispatch.
- The host forwards keyboard port power to its child PDO with the port
  remove lock held. The wrapper reads the request before dispatching
  it to the host PDO handler, then uses its synchronous return status.
  AddDevice associates the keyboard PDO with its port above any lower
  filters. A spin lock protects the association. The PnP wrapper unlinks
  it before forwarding remove. A fixture sends S0 and D0 through a lower
  filter to the PDO.
  Successful S0 and D0 clear the respective block flags. Failed
  power-down restores the corresponding previous flag. The wrapper
  also handles a synchronous host failure before forwarding. It
  references the port device across host dispatch so it can safely
  reacquire the remove lock for this recovery. The PDO wrapper holds
  its own remove lock acquisition across completion because the IRP
  can release the host's acquisition as it completes.
  A port that is gone or whose remove lock cannot be acquired receives
  no pinch power updates. Pending breaks retry after resume. The pin
  installs its own lower-stack completion, including in the device-power
  worker, and exposes no completion callback to the image. If a lower
  filter pends and fails a down request without reaching the PDO, the
  wrapper cannot tell this from an outstanding request. Keep the flag
  blocked until a confirmed successful S0 or D0 for that power type.
  The host fixture covers a pending lower failure before the PDO.
- Host tests exercise both port types on legacy NT and WDM, including
  invalid majors and requestor modes and a valid kernel connect.
  The pinch tests cover rejected breaks at close, disconnect and
  removal, reconnect order, retry, successful and failed power
  transitions and the remove-lock failure path on both WDM images.

## 8. Slices, tests and readings

Each slice has host tests that fail before its code. Guest readings are collected in batches (the lane's plan):

1. **Records 0008 and 0009** (this record). No test.
2. **2.2a** (section 3). The map check fails with `acpi.c` in the WDM SMBus map. A host test of an early generic mouse followed by a listed pad, for both `Smbus` values, at and after the deadline, and with a full list. A host test of the id conversion (`ACPI\SYN3052`, `*PNP0F13`, a multi-string). A harness test checks the mouse interface GUID against its registry spelling, a list with an existing PS/2 mouse and a node without a `PNP0Fxx` id, and a mouse that appears during the deferral. Service requests are limited to one per second with at most one discovery outstanding. STOP, SURPRISE_REMOVAL and REMOVE return without waiting for discovery. Queued work can finish after removal with the SMBus extension poisoned, and stale results cannot publish after STOP or restart. Check that all references and buffers are released, and that deferral across service passes does not wait.
3. **2.2b** (section 2). The names check fails before the rename. The INF host test (provider, names, services, files). The REG and REGINI values against the table.
4. **2.3**, in four parts:
   - 4a: `rdchset.tsv`, `rdchset.h`, `RdcGetConfig` with a harness registry, the settings check, and `I2cHid` 0, 1 and 2 honoured by `i2chid.c` (P14; fails before: the client starts with `I2cHid` 0);
   - 4b: drag lock, pinch and the G14 row in the engine's host test, and the 10.1 fixtures;
   - 4c: the ALPS v7 fixtures checked and completed, and row P6 corrected;
   - 4d: `acpi.c` out of the PS/2 map, and the skew refusals on stubs.
5. **2.5**: `rdchctl.c` against a harness I/O manager. Every major function sent to the control device and to a shared-host device (5.2). A create with a file name refused. The access check at create and Set level on an unmarked file object. Set level refused for 3. Get version with 8 and 12 bytes. On 2000 to 7: the device created with the first instance and deleted with the last, the pending waits completed, the unload waiting for queued work items. The settings cache full before the shared entry runs (a harness `PlatDriverEntry` that reads a setting). A failing step after the shared entry's success still returns success, with the refusal record kept. A remove and add with a handle still open on the deleted control device: the old device answers `STATUS_DELETE_PENDING`, the new instance starts, and the control device is created again once the handle closes. An `AddDevice` that attaches nothing is not counted.
6. **2.9**: the head and the wrapper with the level map. The checks for leftover `UsbLog` calls and for keyboard data (both fail before). The registry store on a harness: a work item from raised IRQL, the flush, no write where nothing was refused, the clear. A failed WDM start writes before it completes. The answers with short buffers.
7. **2.4**: record 0009.
8. **2.8**: the TrackPoint module against a byte-level model in the host test (19.8's host rows), then in `ntps2.c` and `wdmps2.c`.

Readings (emulator readings, recorded in `docs/testing/`), in the lane's batches:

- **B1, after slices 2 to 4:**
  - NT 4.0: the renamed images with the `synpad` pad (`profile=nav50`), and the keyboard.
  - 2000, XP x86, XP x64 and 7 x64: the filter loads under its new name, and a pad works.
  - XP x86: the SMBus pad's ids from the PS/2 node, with and without `RDCPS2` installed.
  - Drag lock and pinch on XP.
  - Set level and the mouse grab (IOCTL 809h) as a standard user and as an administrator, on NT 3.51, 4.0, XP x86 and 7 x64 (5.3).
- **B2, after slices 5 and 6 (task 2.9-R):**
  - NT 3.51 and 4.0 through `\\.\RDCPS2`; XP x86 and 7 x64 through the same names.
  - A refusal forced and read after a restart.
  - A failed I2C child's record read after Windows unloads `RDCHIDI.SYS`.
  - The log at levels 0, 1 and 2, with a full ring.
- **B3, after slices 7 and 8:**
  - `RDCHMON.EXE` on NT 3.1, 3.51 and 4.0.
  - The TrackPoint on 3.51, 4.0 and XP with the model.
- **B4 (task 2.6):** the proof of record 0001, section 16, on NT 3.1, 3.51, 4.0, 2000, XP x86, XP x64, Vista x86 and x64, and 7.

## 9. User-visible strings (approved by the maintainers, except where marked as a draft)

- INF disk name: `RDC human interface driver files`.
- Log lines:
  - `nt: no keyboard path; pinch zoom is off`;
  - `nt: no keyboard path; a pinch scrolls`;
  - `smbus: could not create Keyboard child for %04x`;
  - `nt: %s %u.%u.%u.%u, log level %u (as read %u)`;
  - `nt: the platform's input driver %s is running; %s does not start`;
  - `nt: another touch pad filter (%s) is on this mouse; %s does not start`;
  - `smb: no PnP ids of a PS/2 mouse; a Synaptics pad stays on PS/2 (Smbus 2 tries it)`;
  - `nt: setting %s is %u, outside %u to %u; %u is used`;
  - `nt: the control device was not created (%08x); the log cannot be read`;
  - `ps2: TrackPoint variant %02x, firmware %02x`;
  - `ps2: no TrackPoint answer; a plain mouse`.
- **Draft**, not yet approved: the device name `SMBus Touch Pad Keyboard (RDC)`.
- **Drafts**, not yet approved, all log lines:
  - `i2c: I2cHid is 0; HID over I2C is off`;
  - `kbd report (%u bytes)` gives the fixed boot report size;
  - `ps2: controller keyboard %s, mouse %s (id %u%s%s)` gives device presence and the auxiliary device identity. The 20h, keyboard BAT and A9h reads can pick up an in-flight scan byte. The startup log omits those replies and the BAT and A9h verdicts.
- Reason 42's `DETAIL` 1 in the client: `no id source`.
- The model line of the evidence for a stick: `TrackPoint, variant %s, firmware %02x` with `IBM`, `ALPS`, `ELAN`, `NXP`, `JYT Synaptics`, `Synaptics`, `JYT NDT`.

## 10. What this amends

- Record 0001, 12.4: on 2000 to 7 the control path is a named device per image, not a device interface per instance (question 1).
- Record 0006, 3.4: the same, for the 2000 to 7 row.
- Record 0001, 12.1: the table's home is `src/include/rdchset.tsv`, with `rdchset.h` generated from it.
- Record 0006, 4.4: reason 42 gains `DETAIL` 1, "no id source" (section 3), and reason 99 gains, as a code of each NT image's own (`RDCPS2`, `RDCSMB` and `RDCHIDI`, told apart by `DRIVER`), `DETAIL` 1, "the control device was not created" (5.2).
- Record 0006, 3.2: the three levels and the clamp are those of record 0007, sections 8.1 and 13; section 4.3 maps them onto the shared host's levels.
- Record 0006, 8.1 and record 0007, 8.4: the Get version answer is the one layout of 5.4, which the VxD lane puts into `rdchctl.h` and record 0007.
- Record 0001, row P6: ALPS v7 on NT is carried (`ps2pad.c`), not a gap (7.1).

## 11. Questions for the maintainers (answered)

The maintainers took the recommended answer to each: 1 (a), 2 (a), 3 (a) and 4 (a).

1. **The control path on 2000 to 7.**
   - (a) A named device per image, as on NT 3.x and 4.0 (recommended: the class drivers above the filter and the children take a device interface's requests).
   - (b) A device interface on the SMBus controller's function device only, and named devices for the PS/2 filter and I2C.
2. **Reaching the requests.**
   - (a) winhid's routines replace the dispatch entries and pass on what is not theirs (recommended: no platform change).
   - (b) A platform record adding a user request entry to `PLAT_IMAGE`, then a pin bump.
3. **Drag lock and pinch defaults on NT.**
   - (a) Off (recommended: a new behaviour that users of the earlier images have not seen).
   - (b) On, as USBWIN 1.3 has them.
4. **The skew rule's `platps2` check on NT 3.x and 4.0.**
   - (a) Refuse to start (recommended, record 0001, 7.7 condition 2).
   - (b) Start and log only.
5. **The keyboard path of pinch zoom on 2000 to 7** (7.3). The
   maintainers superseded option (a), the i8042prt keyboard filter.
   RDCHMON will send Ctrl with SendInput for PS/2 pads when the
   control channel lands. SMBus and HID over I2C keep their keyboard
   children. RDCSKBD.INF and SMBus Touch Pad Keyboard (RDC) stay drafts.
