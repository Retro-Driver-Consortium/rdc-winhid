# 0046. rdc-winhid without DOS and Windows 1.x to 3.x

Status: Accepted (maintainers).

## Decision

rdc-winhid supports Windows 95, 98 and Me, Windows NT 3.1 to 4.0 and Windows
2000 to 7. It has no DOS driver and nothing for Windows 1.x to 3.x. That part
is out of this repository.

## Reason

One DOS driver serves the pointing devices, so two resident drivers never have
to share the PS/2 port, the pointer route and the keyboard path of one machine.

## What is out of this repository

- The resident driver `RDCHDRV.SYS`, its core and the I2C module.
- The Windows 1.x to 3.x mouse drivers, wheel program and Setup.
- `RDCHID.386` for Windows 3.x in 386 enhanced mode.
- The DOS-line Setup (`RDCHINST.EXE`, `RDCHUNIN.EXE`), their host tests, guest
  rigs and user guides.

## What stays

The sources the Windows 95, 98 and Me build takes from `src/dos`
(`src/dos/README.md`) and the shared code under `src/core`. The platform's
DOS files are not part of a winhid package. Windows 95, 98 and Me behave as
before: `RDCHID.VXD` still recognises a platform or WINUSB DOS driver that is
loaded, and Setup does not read or change `CONFIG.SYS`.

Records 0001, 0010, 0017, 0018 and 0033 and the test records keep their DOS
text as the record of what was designed and read. Where they plan DOS or
Windows 1.x to 3.x work, this record replaces that plan.
