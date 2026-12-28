<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT control device host checks

This record covers task 2.5 and design record 0008, sections 4.3 and
5.1 through 5.5. The I/O manager, subject tokens, PnP stacks, object
names and work queue in tcontrol are host fixtures.

## Before implementation

The focused legacy fixture linked with the existing rdchentry.c and
ran on the build host. DriverEntry returned success. Two of three
checks failed and the executable exited 1.

    FAIL last major is wrapped
    FAIL entry creates the legacy control device
    3 checks, 2 failures

## Control device readings

The host used MSVC 6.0, the NT 4.0 DDK and WDK 7.1. The legacy PS/2
control fixture passed 230 checks. The WDM SMBus and HID over I2C
fixtures passed 418 checks each.

- Every major function reached its saved shared routine or the control
  device's own dispatch. The PnP wrapper forwarded shared requests
  through the image PnP hook. The control device retained incoming PnP
  and power statuses. WDM power advanced to the next power IRP.
- Relative names failed. The mock security manager checked the locked
  subject from the create request. A standard user got a read handle
  but could not open for write or set the level. Administrators and
  SYSTEM got write handles, and kernel requests bypassed the token
  check. Values 0, 1 and 2 mapped to host levels 0, 2 and 4.
- Get version returned two or three DWORDs as requested, with the image
  capability and driver code. Diagnostics were reserved and helper
  IOCTLs were refused.
- WDM published on the first real attachment and removed the link
  after the last shared remove. The open device answered delete pending
  except for cleanup and close. Collision retries through both AddDevice
  and the instance work queue restored the link when the name was free.
  Unload waited for queued work after the last remove.
- A shared-entry failure propagated. A subsequent control setup failure
  left the image running and reached the refusal hook with reason 99,
  detail 1 and the failing status. This checked the hook call. The
  diagnostics slice supplies refusal persistence.

All 14 control mutants were caught. The eight legacy mutants changed
major coverage, relative open, the write access check, the subject lock
argument, the write mark, Set level authorization, the level bound and
the short version layout. The six WDM mutants changed attachment
counting, last-remove teardown, delete pending, collision retry, unload
rundown and DACL installation.

## Full host suite

The verification run exited zero with 360 passing steps, no failures,
36 executable invocations and 230 mutations caught across 18 groups.
All three legacy input images, all six WDM input image builds and both
RDCTOUCH builds passed their build checks. The standalone platform pin
check passed for all 72 referenced files.

The verification run skipped pin clone, pin clean clone and pin staged
addition because the fixture writes Git metadata. An initial invocation
had already executed that fixture in the suite's disposable clone.
Neither the input worktree nor the pinned checkout was staged.

## Kernel export readings

The legacy image imports were checked against NT 3.1 RTM, NT 3.1,
NT 3.5, NT 3.51 and NT 4.0. The WDM image imports were checked against
Windows 2000 x86 and Windows XP x64. NT 3.1 RTM and NT 3.1 provide
SeAccessCheck, SeLockSubjectContext, SeUnlockSubjectContext and
SeFreePrivileges. They lack IoGetFileObjectGenericMapping and
RtlInitializeSid. The checked-in NT 3.5 table already lists
IoGetFileObjectGenericMapping. The local mapping and fixed SIDs work on
all targets. The first target with ZwSetSecurityObject is Windows 2000,
so legacy opens rely on the same descriptor in the create dispatch.

## Forced create access and image-specific builds

The legacy PS/2, WDM SMBus and WDM HID over I2C fixtures built with
MSVC 6.0 and the NT 4.0 DDK. With the original driver, each failed
three assertions. A forced kernel create granted a standard user
write access, granted write access for MAXIMUM_ALLOWED, and succeeded
without an access state. With the fix, the respective fixtures passed
251, 440 and 439 checks. The mock access check verified UserMode and
the locked subject. An unforced kernel create still received write
access for MAXIMUM_ALLOWED.

The WDM HID over I2C fixture used PLAT_HIDI_WDM. Both WDM fixtures
handled removals in the shared PnP fixture, and the SMBus fixture
also checked that PnP called its image hook.

All three fixtures caught the mutants that ignored the RHCD tag,
ignored SL_FORCE_ACCESS_CHECK, or gave the kernel MAXIMUM_ALLOWED
grant to user callers. The complete counts for the control fixtures
were 11 of 11 for legacy PS/2 and 9 of 9 for each WDM image.

The host suite exited zero with 392 passing steps and no failures.
The pin clone, pin clean clone and pin staged addition checks were
skipped because the fixture writes Git metadata. The platform pin
check and the legacy and WDM build checks passed.

## Original desired access at create

The focused host run used MSVC 6.0 and the NT 4.0 DDK with the suite's
fixture options. The open model follows ReactOS 0.4.16. It records the original request, applies
the device descriptor, and removes its grant and MAXIMUM_ALLOWED from
the remaining access after a successful check. It covers the lax
NT 3.x and 4.0 default and the WDM DACL.

With the original dispatch, all four fixtures built and exited 1.
Administrator and SYSTEM opens lost the write mark when the device
check consumed the request. Set level and 809h then failed. The legacy
model also exposed ordinary write opens that escaped the create check
after the device granted the requested access.

With the fix, the legacy PS/2, WDM SMBus, WDM HID over I2C and helper
dispatch fixtures exited 0 after 869, 1091, 1090 and 1378 checks,
respectively. On both descriptor models,
administrator and SYSTEM opens with GENERIC_WRITE, FILE_WRITE_DATA and
MAXIMUM_ALLOWED got the mark and passed Set level and 809h. Ordinary
write opens failed the driver's check, including when dispatched
directly under the WDM model to exercise the check behind the device
DACL. Ordinary read and MAXIMUM_ALLOWED opens had no mark. Direct
IOCTL dispatch checked that both operations failed even after the
handle access gate. The helper fixture also used the legacy
MAXIMUM_ALLOWED grant at its handle access gate and observed the
809h refusal. Forced kernel opens followed the token check. Plain
kernel opens got the expected mark with a reduced access state and
with only DesiredAccess.

The three control fixtures and the helper dispatch fixture each
caught five access mutants. They used the remaining access in all
cases or only for plain kernel opens, discarded the no-state
fallback, or set the mark from the request or the device grant.

The reduced field was seen only in ReactOS. In guests, a control driver
with the original dispatch passed every administrator, SYSTEM and
standard-user check on NT 4.0 SP1 and XP SP3, as the changed driver did.
The change is hardening. It corrects no fault seen on Windows. NT 3.51
and 7 x64 have no control reading. See
[NT input guest readings](nt-input-guest-readings.md).

## Legacy image alignment

The focused Windows host run built rdcps2.sys, rdcsmb.sys and rdchidi.sys
with MSVC 6.0, the NT 4.0 DDK and the pinned platform checkout. With the
original build, all three passed the import and map checks, then failed
the host assertions with section and file alignment both at 0x20. The
original build also accepted the fixture linked with that alignment.

With the updated build, all three passed the import and map checks and
both alignment fields read 0x200. The /align:0x20 mutant passed the
import check and the build rejected its finished image. The two header
fixtures lowered one field at a time after reading the finished image
and the build refused each one. The stage check verified 89 input files.
The map scan, staged input hashes and build README require no alignment
changes. This run did not exercise the NT 3.1 loader in a guest.

## Legacy PS/2 aux lock

The focused Windows host run used MSVC 6.0, the NT 4.0 DDK and the pinned
platform checkout. Before the change, the split pad fixture built and
failed its aux event assertions. The original rdcps2.sys imported
KeInitializeMutex and the original build accepted the mutex mutant.
rdcsmb.sys and rdchidi.sys already passed the new import assertion.

With the synchronization event, the split pad fixture passed 497 checks.
It checked one acquire and release each for a service pass, hand-over,
refused and successful give-back, and shutdown. Its event model rejected
a second acquire while the lock was held. All 11 fixture mutants failed
the lock assertions. The stage verified 89 input files. The three legacy
images passed the import, alignment and map checks. The real link and
export check succeeded for the mutant that reintroduced KeInitializeMutex.
The build then rejected the finished image for that import. All three
existing alignment mutants were still caught.

The source audit followed Service into NtPs2Service, mouse re-arm and
restore, and followed HandOver into NtPs2HandOver, the synchronous SMBus
probe and its PS/2 transport callbacks. GiveBack calls
NtPs2SmbusGiveBack, which sends a command or restores the pad. None of
these paths calls back into a lock-taking image entry. The PS/2 service
announces itself before acquiring the lock and runs NtInputService
after releasing it. Shutdown waits for the worker to finish before
entering the image callback, which only marks the image stopped under
the lock. An SMBus shutdown give-back can acquire the lock separately.

The lock is used in the worker paths and the shutdown path. The protected
operations use controller synchronization, hardware polling and timed
nonalertable kernel delays. Input delivery calls the class callback at
DISPATCH_LEVEL. No protected wait or completion depends on suppression
of normal kernel APCs.

The source scan found no other KMUTEX, KeWaitForMutexObject or ERESOURCE
in the three legacy images. ControlLock in rdchctl.c and Lock in the
pinned platform's wdmmain.c are WDM-only. The pinned platform's separate
img_ps2.c still has AuxWorker, and its i2cctrl.c has controller locks
and AmlLock. Those platform sources are outside these image builds.
The remaining mutex hits were host fixture stubs and export inventories.

The focused run did not exercise the NT 3.1 guest or run the full host
suite.

## The driver object of NT 3.x

Every start of NT 3.5 on NTFS after Setup had installed RDCPS2.SYS
stopped with STOP 0A (00000004, 2, 0, 80101309 or 80101480), both
addresses in ExFreePool, 12 of 12 with the PS/2 driver alone. The
memory of two such starts was read at the stop, in QEMU 11 (TCG, one
processor). The wrapper of rdchctl.c had written its routine into 28
entries of a driver object that has 22. The six past the end lay over
the end of the object's pool block and the header of the next one, the
memory manager's control area of rdcps2.sys. NTFS had that area given
back during the start, and ExFreePool took the block's size from the
overwritten header. One earlier run on FAT did not stop.

The entry count now comes from the object's Size. The host fixture runs
the entry with objects of 0x90 and 0x98 bytes. Three planted faults (the
size ignored, the last entry left out, a read past the end) are caught.

Readings with the fixed file, in QEMU 11 (TCG, one processor), on NTFS:

| System | Installed by | Starts | Stops | Object read in memory after the start |
|---|---|---|---|---|
| NT 3.5 | the disk that stopped, only RDCPS2.SYS replaced | 26 first starts | 0 | 0x90 bytes, 22 entries wrapped; the next pool header is whole |
| NT 3.1 | Setup | 5 first, 5 later | 0 | 0x90 bytes, 22 entries wrapped; none of the routine past the end |
| NT 3.51 | Setup | 5 first, 5 later | 0 | 0x98 bytes, 24 entries wrapped; the next pool header is whole |

A start counts as passed when the logon screen stands. The object was
read in one start of each system. On NT 3.1 the next pool header follows
the object directly, so by that layout the old write reached it; the old
file's memory was not read there. On NT 3.51
the four entries too many stayed in the unused end of the object's own
block in the layout that was read. NT 4.0 has all 28 entries.

RDCTSER.SYS, RDCSMB.SYS and RDCHIDI.SYS share the wrapper. Each was
registered alone, by hand, on NT 3.1, 3.5 and 3.51 on NTFS and started
six times on each system. The first five starts were read by the logon
screen and the sixth also by the state of its service, which was
running.

| Image | SHA-256 | Starts on each system | Stops |
|---|---|---|---|
| RDCSMB.SYS | 53e5e0b0111ee03f1ced322be8c1218f08644475c4227194ca94b179776ff96b | 6 | 0 |
| RDCHIDI.SYS | 10caf64f88a20df8332ece7220ad47768622c92080e092f6efb0e8d2e4203dc1 | 6 | 0 |
| RDCTSER.SYS on COM2 | 7893369b6484c12e85246697d47201e2a47055ec90605590b3f961fb478fd000 | 6 | 0 |

An earlier series had RDCTSER.SYS on COM1, the port the test program
reports through. Five starts on each system reached the logon screen. In
the sixth the test program gave no report on any of the three; that is
put down to the shared port, and no screen of it was kept. The series on
COM2 replaces it. None of these guests had a touch pad on SMBus or an I2C HID
device. The memory behind these three driver objects was not read.

The full set, RDCPS2.SYS with the fix beside the driver host of
rdc-winwdm and its hosted touch driver, was installed by Setup on NT 3.5
on NTFS. Ten of ten first starts reached the logon screen. The old file
in the same set had stopped at eight of eight.

## Guest readings owed

Set level and the mouse grab (IOCTL 809h) were read as a standard user
and as an administrator on NT 3.51, NT 4.0 SP1, XP SP3 x86, XP x64 SP2
and 7 x64 SP1, on 7 x64 also with an administrator's filtered token, and
as an administrator on NT 3.1
([NT input guest readings](nt-input-guest-readings.md)). The standard
user on NT 3.1, the grab as SYSTEM on 7 x64, the real WDM device DACL,
retained-name behavior and unload timing are owed.
