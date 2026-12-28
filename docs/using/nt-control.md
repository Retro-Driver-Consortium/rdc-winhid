<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NT control devices

Each input service has one named control device.

| Service | NT device | DOS device link | Win32 path |
|---|---|---|---|
| RDCPS2 | `\Device\RdcPs2` | `\DosDevices\RDCPS2` | `\\.\RDCPS2` |
| RDCSMB | `\Device\RdcSmb` | `\DosDevices\RDCSMB` | `\\.\RDCSMB` |
| RDCHIDI | `\Device\RdcHidi` | `\DosDevices\RDCHIDI` | `\\.\RDCHIDI` |

NT 3.x and 4.0 publish the control device at image entry. Windows 2000
through 7 publish it when an instance first attaches and remove the link
when the last counted instance is removed. An open handle to the old
device must be closed before the name can be reused. Requests on that
handle report STATUS_DELETE_PENDING, except cleanup and close.

Everyone can open for reading and request the driver version. Members of
Administrators and the SYSTEM account can open for writing and set the
live log level. Open with write access to issue Set level. The supported
levels are 0 (off), 1 (errors and information) and 2 (trace). The
registry value remains the startup setting. See [NT input settings](nt-settings.md).

On NT 3.1 through 4.0 the driver enforces write access when the device is
opened because these kernels lack ZwSetSecurityObject. Windows 2000 and
later also apply the descriptor to the device object before publishing
the link. The driver builds its own file generic mapping and uses fixed
SIDs on every NT. NT 3.1 lacks both IoGetFileObjectGenericMapping and
RtlInitializeSid, and provides the subject-context and access-check
routines required by the driver.

## Control device log

When the driver fails to publish the control device, it uses this level 1
log line.

    nt: the control device was not created (%08x); the log cannot be read
