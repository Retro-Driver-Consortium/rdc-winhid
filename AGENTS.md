# AGENTS.md

The maintainers' guide for rdc-winhid. Read it before changing anything here.

## Purpose

rdc-winhid holds the drivers for the keyboards, mice and touch pads that are not on USB (PS/2, SMBus, HID over I2C), touch screens and pens (HID over I2C, serial, and USB through one HID minidriver), USB touch pads and USB game pads, the touch pad and touch engines, and the configuration client for each system: Windows 95/98/Me, NT 3.1 to 4.0 and 2000 to 7 (Windows 8 and later are out of scope for the first release). Each system gets its own drivers and installer; the repository depends on rdc-platform-drivers only for build inputs (the pinned framework files and PCI accessors), at run time for the I2C HID function alone (the I2C bus, GPIO and ACPI services and the PCI claim result), and optionally for the ACPI id query of NT 3.1 and 4.0 SMBus pads (`docs/design/0001-scope-layout-and-move.md`, "Dependencies").

The code arrives from rdc-platform-drivers, which took it from WINUSB 1.4, in the order of the design record: the move with its history, Windows NT 3.1 to XP standing alone, then the DOS and 9x line, then the new keyboard and configuration work.

Scope (maintainers' decision):

- USB HID here is: the HID minidriver for USB touch screens and pens (`RDCTOUCH.SYS`, record 0002), USB touch pads and USB game pads, none with host controller code. USB touch pads use this repository's touch pad engine (gestures, taps) on every system. USB keyboards and mice stay in rdc-usb-function-drivers and rdc-usb-dos. The USB touch pad and game pad code moves here from rdc-usb-function-drivers and rdc-usb-dos, which stop carrying it once rdc-winhid ships it (roadmap tasks 8.3 to 8.5).
- The I2C bus controller, GPIO and the ACPI table reader stay in rdc-platform-drivers.
- No disk, audio or card reader drivers.
- Windows 8, 8.1 and 10 are out of scope for the first release; Windows 10 is a possible later extension.
- The driver model is VxDs for 95, 98 and Me and NT kernel drivers for NT 3.1 to 7, serving every bus; WDM HID minidrivers are used for USB touch, USB touch pads and USB game pads, over rdc-winwdm on Windows 95 and NT 3.1 to 4.0 (record 0001, section 20; record 0002).
- The features of USBWIN 1.3 within this scope are a floor, not a goal: no feature is dropped without a maintainer decision (`docs/design/0001-scope-layout-and-move.md`, "Parity with USBWIN 1.3").

## Repository layout

| Path | Holds |
|---|---|
| `src/core` | OS-independent code: the gesture engines (`ptp.c`), the HID parsers, the touch core and descriptor builder, the settings tables, the PS/2, SMBus and I2C protocol decoders; a subfolder per subject, each with its `test/` (host tests and QEMU models) |
| `src/dos` | Sources the 95, 98 and Me line builds: the pointer and option code (`core`), the `mouse.drv` glue and the wheel program (`win`) |
| `src/vxd` | Windows 95, 98 and Me: the VxDs, the VMOUSE and `mouse.drv` glue, the wheel program, the installer of the 9x line |
| `src/nt` | The NT 3.1 to 7 kernel drivers, INFs, REG and REGINI files, build files |
| `src/wdm` | `RDCTOUCH.SYS` (the USB touch HID minidriver) and the USB touch pad and game pad HID minidrivers, with their INFs |
| `src/win32` | The Win32 clients and helpers: the 9x and NT builds of the client, the agent, the touch API library |
| `src/include` | Interfaces shared by the folders above: the settings keys, the control interface, the engine's contact interface; `platform-files.txt`, the record of what is referenced from the platform |
| `tests` | Guest scripts and rigs (`tests/guests`); host suites and models sit in `test/` folders beside their code, except the QEMU 11.x models, which live in `qemu-models/` (older in-tree `test/qemu` copies stay where they are) |
| `qemu-models` | The QEMU 11.x device models for the HID tests: the added source files, the build patches and a README; no QEMU tree and no binary |
| `scripts` | Build, check and packaging scripts |
| `releases` | Published files and SHA-256 inventories by version |
| `docs` | `architecture.md`, `roadmap.md`, `design/`, `using/`, `issues/`, `testing/`, `provenance/`, `legal-provenance.md`, `build-and-test.md` |
| `external`, `tools` | Local reference mirrors and toolchains, git-ignored except a README |

The layout is that of record 0001, section 20. Slice T1b of record 0002 made the layout move. The old-to-new table is in `docs/provenance/path-map.txt`.

The history rewrite of the platform move renamed the arriving code. The platform-to-winhid table is also in `docs/provenance/path-map.txt`.

## The rules that define this repository

- A driver here reads its settings from the one place the design record names for its system, and its installation file writes every value it reads. Every value is documented in `docs/using/`, and the configuration client writes the same values.
- A driver reaches the I2C bus, GPIO and ACPI only through the interface rdc-platform-drivers provides. It does not carry a second copy of that code, and the shared framework files are referenced from the pinned platform checkout, never copied.
- One engine, one settings model: the same setting names mean the same on every system, and a system that cannot honour one says so in `docs/using/`.
- Each system's folder builds with that system's own toolchain and uses only what that system provides. Keep an explicit list of the imports each NT binary may use and check it in the build.
- A change to what a module expects from its host, or to an interface with rdc-platform-drivers, is a design record first.
- Do not take over a device Windows serves better.
- User-visible strings (tool names, window titles, option labels, messages, installer text) are the maintainers' wording. New ones are drafts until approved.
- The names Windows shows: the driver provider is `Retro Driver Consortium`, and every driver carries the suffix ` (RDC)` in the name Device Manager shows.

## How work is done

- **Design before code.** A change of behaviour starts as a numbered record in `docs/design/`, agreed before its code is written. The record says what changes, what stays and how it will be tested.
- **The roadmap is the plan.** `docs/roadmap.md` holds the phases and tasks with their state. A task is ticked when its tests have run and are recorded.
- **Small commits** on a branch (`wt/<name>`), never on `main`. A maintainer merges.
- **Arrived code stays as it arrived.** A file copied from another project keeps its history and its notices; a change to it is a commit of its own that says why. Every arrival adds its rows to `NOTICE.md`, `docs/legal-provenance.md` and `docs/provenance/source-files.tsv`.
- **Shared files are referenced, not copied.** The framework files this repository and rdc-platform-drivers both use unchanged stay in the platform; the build takes them from a platform checkout pinned by `src/platform.commit`, and `src/include/platform-files.txt` records which files and which interfaces. A change to one is made in the platform and reaches here by a pin bump.
- **Never rewrite rdc-platform-drivers.** History is copied out of a scratch clone of it.
- **Test records say what was read.** `docs/testing/` holds what was run, on what and what was observed. A reading on an emulator is called that; a single reading is called single. Nothing is described as tested without a record. A change a guest cannot show needs no guest run.
- **Issues are evidence.** `docs/issues/` records each field report with what was observed, on which system and hardware, and its state.
- **Documents follow the code.** A setting is documented in `docs/using/` when it is written; a task done is ticked in `docs/roadmap.md`. Testing status stays out of `README.md` and `docs/using/`.
- **Maintainers decide** user-visible wording, defaults and what a release contains. Record the decision where it applies, with no date.
- **Builds** use the kits named in each build script: Open Watcom 2 and NASM for the 9x line, MSVC 6.0 with the NT 4.0 DDK and the later DDK kits for the NT line. `scripts/gate.py` is the one command for the builds and the host tests (`docs/build-and-test.md`); it starts the short checks first and begins no other step after a failure.
- **The checks** (`scripts/`): text (ASCII, CRLF, no dates, no network names), paths (no user paths), lists, names (provider and suffix), settings (every value a driver reads is written by an installation file and documented), imports (the NT allow list), IRQL statements, provenance (every arrived file has its row), version, keys (no secret in a tracked file), resource strings (every user-visible string is on the approved list).

## Third-party material and provenance

- Record first-arrival hashes and upstream identities in `docs/provenance/source-files.tsv`. The record is `docs/legal-provenance.md`.
- Code from WINUSB 1.4 arrives through rdc-platform-drivers with the maintainers' licence statement for it, and is named "WINUSB 1.4" in records. Code from USBWIN 1.3 is carried only as the design record's parity section allows.
- Code that follows Linux drivers keeps that statement in its file and its `NOTICE.md` row.
- No vendor driver, package, UI resource or text is used or copied, and none is tracked. The configuration client is designed from public feature lists and the reference trees named in the design record.
- Never track a third-party document or binary; keep it in a git-ignored folder and record where to fetch it.
- Defeat no protection mechanism and patch no binary.
- Licence: GPL-2.0-or-later (maintainers); `LICENSE` stays the GNU GPL version 2 text. Every new source file starts with `SPDX-License-Identifier: GPL-2.0-or-later`, except a file that follows a GPL-2.0-only source by a recorded decision, such as the TrackPoint module of record 0001, section 19.9, which says GPL-2.0-only and has its `NOTICE.md` row. Arrived files keep the notices they arrived with. Keep the statements in `README.md`, `NOTICE.md` and `LICENSE` true. Write no legal conclusion into any file.

## Commits and tracked text

- Commit messages are plain statements of what changed: no `Co-Authored-By` or other attribution line, no dates.
- Never push, tag, sign or cut a release unless a maintainer asks for that action.
- No tracked file or commit message names a review tool, a reviewer or a review round, or a development machine by its host name.
- No dates, user paths or network names in tracked files. Files that arrived from another project (rdc-platform-drivers, TOUCHWIN) keep their notices, which carry years, and are exempt from the no-dates check by their rows in `docs/provenance/source-files.tsv`. New files carry no dates.
- Source and documents are ASCII with CRLF line endings: no byte of 0x80 or above, and no control byte other than TAB, CR and LF.
- Files named `*.sh` and `*.py` are stored and checked out with LF line endings (`.gitattributes`), wherever they run. Every other text file is CRLF in the working tree. The text check follows the attributes.
- Never `git add -A` or `git add .`; add files by name.

## Coding style

- C only. No C++. No new use of the C runtime library in driver, host or engine code (the host test programs, which run on the build machine, use its C library). The arriving 9x build links the Watcom library `clib3r.lib` for compiler helpers (arithmetic and string routines); that is allowed, and the build script lists what it links. The clients use the system's own API and no runtime beyond it.
- Comment on why, where that is not obvious; not on what the code does.
- Error paths release everything they acquired.
- Take register layouts, protocol bytes and state transitions from public specifications or the licensed code they arrived with, and cite the section.

## What not to do

- Do not put bus-controller, GPIO or ACPI code here; it belongs in rdc-platform-drivers.
- Do not put USB host controller code here. USB code here is only the HID side: `RDCTOUCH.SYS` (record 0002), USB touch pads and USB game pads; USB keyboards and mice stay in rdc-usb-function-drivers and rdc-usb-dos.
- Do not copy code in without recording where it came from.
- Do not commit a third-party document, binary or listing.
- Do not sign a binary by hand or let a signing key reach a tracked file, a package or a log.
- Do not use undocumented operating-system internals without recording why there is no other way.
- Ask before any action that cannot be undone.
