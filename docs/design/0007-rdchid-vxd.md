# 0007: RDCHID.VXD, the winhid VxD for Windows 95, 98 and Me, and RDCHCF32.EXE

Record 0018 section 3.4 retired the local mixed-image builds in R5. Build descriptions for those images describe the earlier layout.

Status: accepted and implemented. It carries out record 0001, sections 7.4 and 7.7 (roadmap task 3.2), and record 0006 on 95, 98 and Me (task 3.9); it decides the design item the maintainers added for the first release (a PS/2 mouse port whose interrupt never arrives) and brings forward the parts of the settings program that the maintainers asked to ship in the first release. The maintainers' decisions are marked as such (section 15); every other default here is proposed. Citations of the form `platform:` are to rdc-platform-drivers at the commit in `src/platform.commit`; "platform record 0006" is its `docs/design/0006-input-split-prerequisites.md`.

## 1. What this record decides

1. The identity of `RDCHID.VXD`: device id, name, init order, version, service table, Win32 control path (section 2).
2. What the VxD links and what it leaves to the platform, and the build (section 3).
3. How it is loaded, its devnodes and their INFs, and the upgrade from the platform's input build (section 4).
4. The pointer path, `RDCMOU.DRV`, and the `mouse.drv` rule with rdc-usb-dos (section 5).
5. Coexistence and version skew at run time (section 6).
6. HID over I2C as a client of the platform's bus table (section 7).
7. The troubleshooting parts of record 0006 on 95, 98 and Me (section 8).
8. The PS/2 mouse port without its interrupt (section 9).
9. `RDCHCF32.EXE`: the window with the Devices page and the log viewer, the report, the snapshot and the quick save, and the command line (section 10).
10. The slices, tests and readings, the strings, what this amends and what remains (sections 11 to 14).

Windows 3.x enhanced mode (`RDCHID.386`) and DOS stay deferred (record 0001, section 21): nothing here changes their move-check builds.

## 2. Identity

| Item | Value | Source |
|---|---|---|
| File | `RDCHID.VXD` | Approved name (record 0001, 12.6) |
| Device id | 6D42h | The RDC VxD id registry (platform record 0006, section 8) |
| DDB name | `RDCHID  ` (eight bytes) | Platform record 0006, section 3: PLAT calls winhid only when this name matches |
| Init order | 015000001h | One above `PLAT.VXD`'s 015000000h, so PLAT initialises first on a static load |
| Version in the DDB | 1.0 (0100h) | The first release of this VxD |

**The ids and the order.** The 6D4xh ids are self-assigned and unregistered (6D40h rdc-usb-dos, 6D41h the platform, 6D42h winhid, 6D43h rdc-usb-windows' Windows 3.x host); none appears in the Windows 95, 98 and Me DDK's `VMM.INC`, which is why section 6 checks a DDB's name before using it. Init order 015000001h comes after `PLAT.VXD` (015000000h), VTD and VWIN32, and before VXDLDR, CONFIGMG, VMD (VMOUSE) and VKD. VMOUSE therefore virtualizes the mouse interrupt after winhid and its handler is called first; `ps2_reclaim` (`src/core/ps2/dos9x/ps2.c`, at `RDCMOU.DRV`'s registration) takes the interrupt back, as the fork does today.

**Service table** (the order is fixed; a new service is added at the end):

| Index | Service | Registers and context |
|---|---|---|
| 0 | `HID_Plat_Arrived` | In: EAX = PLAT's DDB. Called by PLAT at the end of its first `Sys_Dynamic_Device_Init`, in that call's context. After validating that DDB as section 6 does, winhid clears the previous platform source button levels, including when PLAT reuses its DDB address. It retains only the fact of arrival and schedules the system-VM lookup and coexistence check, including I2C start and serial work when eligible (sections 6 and 7 and record 0002, section 26.1). It discards the supplied DDB. No output. |
| 1 | `HID_Get_Version` | Out: EAX = version (0100h), ECX = capability word (section 8.4), EDX = driver code (RDCH_DRV_VXD), CF clear |
| 2 | `HID_Pointer_Deliver` | The interim delivery of platform record 0006, section 7, for the platform's reduced build between removal Steps A and B: in ESI a pointer to `{ u32 size; u32 source; u32 absolute; i32 x, y, dz, dw; u32 buttons; }`; out CF clear when queued. `buttons` holds the state of each button (bit 0 left, 1 right, 2 middle, 3 and 4 the fourth and fifth), not transitions. Callable in the contexts below; it only queues into the same queue as winhid's own sources (section 5) and returns. Each source keeps its own button state and the state delivered is the OR of the sources' states, so a button held on one source is not released by another. RDCHID keeps up to eight sources with a button down; when that table is full it refuses a new press (CF set) and still takes releases and motion. A source's buttons are released when its VxD goes or loads again, its route stops or delivery is blocked; the button changes queued before are still delivered (before slice 6) |

**`HID_Pointer_Deliver` contract details.**
- **Context.** Any non-interrupt ring-0 context in the system VM: a timer
  callback, an event, an Appy-time callback or a control-message handler
  such as Kernel32_Shutdown or System_VM_Terminate. Interrupts may be
  enabled or disabled.
- **Registers.** All general-purpose registers are preserved, except EAX
  in the closed answer below. CF is the result. The interrupt flag is as
  on entry.
- **The report.**
  - `size` must be at least 32. Bytes beyond 32 are ignored, so a later
    report may only append fields.
  - Relative `x` and `y` are signed counts, positive right and down, and
    receive RDCHID's pointer speed.
  - Absolute `x` and `y` are 0 to 65535 from the upper left, with no
    speed applied.
  - Positive `dz` is wheel up (away from the user), and positive `dw` is
    right.
- **Sources.** `source` is a 32-bit key chosen by the caller. 10h is
  assigned to the platform's in-tree I2C client, matching the DOS ring id
  in platform record 0006 section 7.2. Other values are reserved and are
  assigned here.
- **When CF is set.** RDCHID sets CF when:
  - `size` is too small;
  - `PLAT    ` (6D41h) is not loaded;
  - RDCHID is closing or not yet initialised;
  - WINUSB 1.4 or a foreign mouse driver holds the pointer;
  - a new press finds the eight-source table full.

  In the closing and held cases RDCHID has already released every
  platform source's buttons.
- **The closed answer.** When RDCHID is closing (System_VM_Terminate,
  System_Exit, Sys_Critical_Exit, start admission closed by
  Kernel32_Shutdown, CONFIG_PRESHUTDOWN or CONFIG_SHUTDOWN, or after
  `Sys_Dynamic_Device_Exit`) or not yet initialised, it returns CF set
  with EAX = 6D428002h (`HID_POINTER_CLOSED`, `src/include/hidid.h`; the
  platform's `PLAT_WINHID_POINTER_CLOSED` has the same value). It means
  RDCHID holds no buttons of any platform source. When closing, it is
  gone for this session; when not yet initialised, it accepts nothing
  until it initialises. A caller may then end any obligation to deliver
  a release, as for a missing receiver. Every other refusal returns CF set with EAX
  unchanged, so a caller loads EAX with another value before the call
  to tell the two apart. A caller that reads only CF treats the closed
  answer as an ordinary refusal, as before.
- **Without a mouse route.** A report accepted while no `RDCMOU.DRV`
  client is registered is queued and not delivered.
  See section 14 for the open stale-motion item.
- **Lifetime.** RDCHID gives no unload notification. Registered as a
  static VxD (section 4), it stays for the session. Loaded dynamically, it
  refuses `Sys_Dynamic_Device_Exit` while `RDCMOU.DRV` is registered or
  work is pending, and after exit it answers CF set until it is gone.
  Callers therefore find the entry with `Get_DDB(6D42h)` immediately
  before each call, with no blocking or yielding service in between.
  Before the call they check the eight-byte name `RDCHID  `, a non-null
  service table pointer, a table size of at least three entries and a
  non-null entry 2. They keep no entry across calls.
- **The caller's buttons.** RDCHID releases the platform's buttons when
  PLAT's DDB changes or disappears; this is checked at every delivery and
  during polling while a platform button is held, with a 50 ms retry
  when no poll timer is active. A validated `HID_Plat_Arrived` also
  releases those buttons, including when a new load reuses the DDB address.

**System VM termination.** RDCHID retires its PS/2, SMBus platform, I2C
and serial pointer button contributions. A mouse callback staged after
04h can carry falling button edges only, with all motion fields and the
absolute flag clear. The keyboard queue drops unstarted synthetic makes,
finishes partially accepted sequences and preserves raw 8042 handbacks
during the release window. A live poll timeout backs up the key timer
for release and serial stop scheduling until the work is retired.
The options-only COM1 retry can settle a pending decision on a fresh
absent PLAT lookup after validated publication in the same generation.
See record 0002, section 26.1.

**Win32 control path.** The VxD answers `W32_DEVICEIOCONTROL`: `DIOC_OPEN` and `DIOC_CLOSEHANDLE` answer 0. A Win32 program opens the running static VxD as `\\.\RDCHID` (the module name). If the open fails, the client reports "not loaded". The control codes are those of section 8.4.

**INT 2Fh and PM API.** The protected-mode and V86 API entry (INT 2Fh AX 1684h, BX 6D42h) keeps the forked PLAT functions 0 to 4 for `RDCMOU.DRV` and `RDCWHL.EXE`, with Get version as in section 8.4 (in the RDCHID build function 0 is Get version from both entries; the fork's V86 DOS request at function 0 has no caller, since `PLATDRV.SYS` looks up 6D41h), and adds the record 0006 functions at 30h to 34h and the serial touch functions at 35h to 37h (section 8.4). Function 20h (the platform's bus table) is not answered: winhid is a consumer of that table, not its owner.

**The package header.** The forked files take their names from `src/include/hidid.h` and `src/include/hidid.inc` (record 0001, 7.3, "Package header"). The platform's ids that winhid must know (6D41h, `PLAT_Get_Version` 0, `PLAT_Get_Bus_Interface` 1, `PLAT_CAP_*`, WINUSB's 3D34h) are referenced from the pinned platform headers and recorded in `src/include/platform-files.txt`.

## 3. What the VxD links, and the build

**Linked** (the 9x build of each file): the pointer port and host of the fork (`src/vxd/platvxd.c`), `vxdent.asm` (its DDB, service table and thunks), `pnp.c` and `pnpin.c` (the PS/2 and SMBus devnodes), the PS/2 module (`ps2.c`, `ps2tp.c`, `kbc.c`), the SMBus module (`smbtp.c`), the touch host and engines, `hidmouse.c`, `hostopt.c`, and from the platform by reference `winlib.c` and the small PCI configuration accessors that `smbtp.c` uses. From slice 6, the I2C HID client (`i2c.c`, section 7). The serial touch module of record 0002 (`src/vxd/sertouch.c` with `src/core/touch/core/twser.c`), which takes its port through VCOMM so the port stays Windows', ticks from `core_poll` and parses VCOMM notifications at event time; it refuses the port that carries the debug copy (`/COM1` alone suffices in either RDCHID's or PLAT's options) with reason 56.

**Not linked:** the I2C controller (`dwi2c.c`), GPIO (`gpio.c`), the ACPI table reader (`acpi.c`, `aml.c`), the controller lifecycle layer (`i2cif.c`), PCI relocation, and the platform's devnode rows. The build fails if the map holds a symbol or object of those files (`linkcheck.py`, extended; the RDCHID check).

**Own options.** `RDCHID.VXD` reads its options only from its own key: the `Options` value (text, the switches `/D`, `/COM1`, `/S`, `/NOPS2`, `/NOSMB`, `/NOTP`, `/NOKBC`, `/NOHIDI`) and the settings of record 0001, 12.2 in `HKLM\Software\RDC\WinHid`, read at `Device_Init`. It never reads the platform's `[PLATDRV]` `Options=` line for its own options and never adopts PLATDRV.SYS's control block (adopting the platform's disable switches would stand both drivers down); the fork's control-block search and the platform's PS/2 adoption files (`PLATPS.*`) are not linked into the RDCHID build. The platform's line is read only by the coexistence check of section 6, as the platform's state.

**The build plan.** The forked files carry the RDCHID build behind one define, `PKG_HID`, set only by `src/vxd/build.cmd`: the identity (`hidid.*` in place of `platid.*`), the service table, the control path, and the absence of the controller and, until slice 6, of the I2C client. The move-check build (`src/dos/build.cmd`, `out/movecheck/9x/`) used the path without `PKG_HID`. Record 0018 section 3.4 records its retirement with the DOS and 3.x copies. `src/vxd/build.cmd` writes `RDCHID.VXD` and `src/vxd/build-win.cmd` writes `RDCMOU.DRV` and `RDCWHL.EXE` into `out/9x/`.

## 4. Loading, devnodes and the upgrade

- **Static load.** The installer registers `RDCHID.VXD` under `HKLM\System\CurrentControlSet\Services\VxD\RDCHID` (`StaticVxD`, `Start` 0), using `RDCSMBD.INF` section `[RDC.StaticInstall]` even if there is no SMBus devnode, so the VxD is up before the mouse driver loads and before its devnodes start. The configuration manager then reaches the running VxD as the DevLoader of its devnodes through `PNP_New_Devnode`; the VxD is never loaded twice (one DDB name, one id).
- **The PS/2 mouse devnode:** `RDCMOU.INF` (approved name; it takes the place of `PLATMOU.INF`) binds the PS/2 mouse ids that `pnpin.c` serves with `DevLoader=RDCHID.VXD`, selects `RDCMOU.DRV` in `SYSTEM.INI` and saves Windows' own values for the uninstaller, with the subkeys below the instance's Enum key and class key. The INF writes an IRQ 12 `LogConfig` below the Enum key, so the uninstaller deletes that live subkey before it imports the saved values, which bring back an original `LogConfig` where there was one. Device Manager name: `PS/2 Pointing Device (RDC)` (approved).
- **WinHid settings.** Both INFs set the defaults in HKLM\Software\RDC\WinHid when absent. They write an empty Options string, DebugLevel 1, Ps2Poll 0 and the touch defaults. Both INFs write an empty `SerialTouch` string (record 0002, section 9). `RDCSMBD.INF`'s static section runs on every install, while `RDCMOU.INF` runs only when the mouse driver is replaced. The Windows 95 DDK Device Installation guide (AddReg flag field) specifies independent value-type and no-clobber bits. `SETUPX.H` names them `FLG_ADDREG_BINVALUETYPE` (1) and `FLG_ADDREG_NOCLOBBER` (2). The INFs use flag 2 for text and 3 for the four-byte little-endian binary defaults. RDCHID also accepts four-byte REG_DWORD values. The move-check `PLATDEV.INF` keeps only its touch default rows, because the move-check `PLAT.VXD` read those values before the R5 retirement; it writes no `Options`, `DebugLevel` or `Ps2Poll`.
- **The SMBus controller devnode:** `RDCSMBD.INF` (approved) binds `PCI\CC_0C05` with `DevLoader=RDCHID.VXD`. Device Manager name: `SMBus Touch Pad Controller (RDC)` (approved). The INF binds by class, so a controller other than the Intel hosts `smbtp.c` serves also gets the devnode; the VxD then records reason 40 with the PCI id in the values and starts nothing on it.
- **I2C:** no devnode of winhid's on 95, 98 and Me. The controller devnodes stay the platform's; winhid reaches the devices through the bus table (section 7).

**9x Setup and the platform.** Record 0019, section 4 supersedes the older platform input takeover rules below wherever they describe a new install. Recovery uses previously saved winhid originals.

1. **PS/2 backups.** Setup refuses a PS/2 binding to PLAT.VXD, including a disabled installation. It saves the live Windows mouse settings and the original Windows PS/2 pairs for devices it binds. Existing winhid originals are used for recovery.
2. **PLAT's uninstaller.** Use the platform uninstaller to remove its older input drivers before running winhid Setup. The DevLoader guard restores only instances still owned by PLAT.VXD.
3. **`PCI\CC_0C05` and SMBus redetection.** At 9x Step A, platform Setup retires the `PCI\CC_0C05` row in its `PLATDEV.INF` and clears the binding of every SMBus instance still owned by PLAT for redetection. It checks each instance's DevLoader immediately before clearing it and preserves other owners. Windows may select `RDCSMBD.INF` through normal PnP redetection if winhid is installed. Platform Setup never applies `RDCSMBD.INF`. Any such binding belongs to winhid. Winhid's move-check `PLATDEV.INF` keeps its row.

   On a full install (section 5), winhid Setup explicitly applies `RDCSMBD.INF` to an eligible SMBus devnode that has no DevLoader. Setup refuses PLAT.VXD in either the live DevLoader or the observed SMBus driver before planning changes. It rejects inconsistent live ownership facts and leaves third-party bindings alone. Before Setup binds an instance, it saves the original INF and driver or explicit unbound state by instance, or verifies and retains a valid earlier original. On a full install or reinstall, if the installed `PLAT.VXD` is at or above `first_reduced` (0.2.0.0), Setup treats an RDCHID-owned SMBus instance with no saved binding as unbound. It saves that explicit unbound state by instance without reapplying `RDCSMBD.INF` to the instance. It retains valid earlier originals. A missing backup for an RDCHID-owned instance remains an error on an older or absent platform. An invalid backup remains an error on every platform. The INF matches the class and the VxD refuses unsupported hosts with reason 40.

   After uninstall preflight succeeds, Setup retires all installed package-owned `RDCSMBD.INF` match candidates, including renamed copies, on every uninstall, including when RDCHID owns no SMBus instances or every owned instance has a saved binding to restore. Setup preserves foreign candidates and checks current ownership to preserve foreign bindings. If retirement fails, Setup restores candidates already retired in that attempt where their locations are unchanged, keeps recovery information until restoration succeeds, and stops before changing bindings, registration or driver files. No released platform kit could have supplied a saved PLAT SMBus binding. Setup clears that obsolete binding for redetection wherever RDCHID still owns the instance. If the installed `PLAT.VXD` is at or above `first_reduced` (0.2.0.0), uninstall treats an RDCHID-owned SMBus instance with no saved binding as unbound and clears the RDCHID binding for redetection. On an older or absent platform a missing SMBus backup remains an error. An invalid backup or one that names winhid's own file remains an error, as does any other saved binding that needs a platform file when the platform is absent. Uninstall also removes RDCHID's static VxD registration.

   **Open requirement for Step A.** Before retiring each package-owned candidate, Setup must persist its identity and original path and keep a recoverable copy until uninstall commits or rollback completes. On retry, Setup must reconcile the interrupted uninstall before planning a new one. Rollback restores candidates only where their original paths are still available, preserving newer files and foreign bindings. Before Step A ships, implement this recovery and test interruption after the first retirement and binding failure after all candidates are retired. Verify completion or safe restoration on retry.

   For PS/2, the saved REGEDIT4 export must hold, for each instance that is bound to `RDCMOU.INF` or that RDCHID already owns, its Enum section and the class section its saved `Driver` value names; uninstall plans only those pairs, and Setup checks each instance's `DevLoader` again just before it applies its pair, so an instance that has since taken another driver is left alone. A reinstall keeps the originals it has and adds one export for each instance that appeared since, before it binds it; an instance RDCHID already owns without a saved pair stays an error. Where two saved pairs name one class key with different values, the first keeps it and Setup gives the other the first free one, with that instance's `Driver` value set to it. The same holds when a live device outside the plan uses the key, at install and at uninstall, so no other device's values are overwritten. With `RDCMOU.DRV` already selected the saved `OldMouse` is required; only a mouse driver other than Windows' own or `RDCMOU.DRV` makes the install a VxD-only one. A registry import only adds and replaces, so Setup first deletes, in the class key it restores into, the values of the binding that the saved sections do not hold; an SMBus binding is cleared the same way before any eligible saved binding is restored. After candidate retirement, clearing the SMBus binding leaves the instance unbound for redetection when no saved binding is restored. If an export leaves out the Enum `Driver` value, the install takes it from the export's only Enum and class pair, or from the instance's live `Driver` value when that names a class section of the export, and Setup saves it in `RDCHPS.*` before it binds the devnode; without either the install stops before it changes anything. Uninstall always removes `HKLM\Software\RDC\WinHid\Diagnostics`. It keeps the other WinHid settings unless removal is requested; when both keys go, `Diagnostics` is removed first. While a PLAT DevLoader holds that devnode, winhid's SMBus module does not start (reason 2) and the report says which DevLoader holds it.
4. **Over a platform build older than Step A.** Setup refuses an installed PLAT.VXD below 0.2.0.0 (first_reduced), PLATMOU.DRV in the mouse slot, or a PS/2 or SMBus binding to PLAT.VXD. It asks for removal before making any changes. Step A delivers through HID_Pointer_Deliver, and Step B removes the platform's in-tree I2C client. The VxD checks the running platform's capabilities separately (section 6).

For an installed platform at 0.2.0.0 or later but below 0.3.0.0, Setup warns when an in-tree I2C pointer is reported or the available evidence cannot rule one out, including when the platform log is unreadable. Evaluate and give the warning before the VxD-only early return and before uninstall changes any files, settings or bindings.

**Draft wording.** "An I2C touch pad served by this platform build needs RDCHID.VXD and an active RDC mouse driver."

When Setup applies RDCMOU.INF, it adds the wheel helper to WIN.INI [windows] load= unless load= or run= already starts it (by its file name alone when the system folder's path holds a blank, which load= takes as a separator). A helper is recognised by its whole file name, with or without `.EXE`, alone or with the Windows system folder; any other entry, a copy in another folder included, is kept. Uninstall removes RDCWHL from the current load= and run= lists and keeps the other entries in their order. After the INI edits and the restored bindings it removes RDCHID's files, and then the saved originals (`RDCHPS.*` and the SMBus bindings), so that a later install saves the originals of that time.

## 5. The pointer path and the `mouse.drv` rule

- `RDCMOU.DRV` is `PLATMOU.DRV` renamed (record 0001, 12.6): it finds the VxD by INT 2Fh AX 1684h with BX 6D42h and registers its callback with PM function 1. `RDCWHL.EXE` is `PLATWHL.EXE` renamed, with the same lookup. The PM API layout is unchanged, so record 0005 holds as it is: the wheel reaches a program that expects Windows 4.0 or later as `WM_MOUSEWHEEL`, and older programs (Win16 and pre-4.0 Win32) through the `WM_VSCROLL` route; Windows 95 is served the same way where USER32 has `mouse_event` with `MOUSEEVENTF_WHEEL` (95 with the wheel update) and by the `WM_VSCROLL` route otherwise.
- **9x touch needs the mouse driver** (record 0005, kept).
- **The rule with rdc-usb-dos (record 0001, 7.7, condition 3; decision 18).** rdc-usb-dos has no `mouse.drv` for 95, 98 and Me until its Phase 7, so on these systems `RDCMOU.DRV` serves. The installer replaces `mouse.drv=` only when it names Windows' own `mouse.drv`. It compares the file name alone, without its folder, the blanks around it and one pair of matching quotes (the same for the entries of `load=` and `run=`), and saves and restores the full original value. After the section 4 refusal checks, with a foreign driver the installer does not refuse the whole install (a departure from 7.7, condition 3, which says it refuses; section 13): it installs the VxD and not the mouse driver, does not apply `RDCMOU.INF` (the PS/2 devnode keeps its driver), and says so. On a machine with no PS/2 mouse devnode to bind (an I2C pad alone) Setup copies `RDCMOU.DRV` and `RDCWHL.EXE` itself before it edits the INI files, and its uninstall removes them. In a VxD-only install, winhid Setup copies `RDCHID.VXD` and registers it as a static VxD. Setup leaves bindings, platform switches and earlier originals alone. Step A redetection runs independently of winhid Setup. An installed `RDCSMBD.INF` candidate, including one from an earlier full install, can bind through normal PnP and the SMBus module can start when the run-time checks permit it. Section 4 covers the later full install and uninstall of that binding when winhid Setup has no saved original, and requires candidate retirement on every uninstall, including VxD-only uninstall. At run time, a known foreign mouse driver holds the PS/2, SMBus, touch pad and I2C functions until an RDC mouse client registers (section 6). If that client unregisters while the configured mouse driver is foreign, RDCHID checks coexistence again, holds the pointer functions and releases the hardware it owns. This also prevents the SMBus module from taking the pad from the existing mouse driver. The registration call and mailbox source id that let winhid's pointer reach rdc-usb-dos's own driver are owed by a record on rdc-usb-dos's side before its Phase 7 for 95, 98 and Me, and before winhid's DOS stage for DOS and Windows 3.x (record 0001 put it "before Stage 3"; section 13).

## 6. Coexistence and version skew at run time

Setup applies the install refusal in section 4. The VxD still checks the running platform because its state can change after WinHID was installed. At `Init_Complete`, at each devnode start, and again after `HID_Plat_Arrived`, the VxD checks, in order:

1. **WINUSB 1.4** (`Get_DDB(3D34h)`, accepted only when the DDB's name is `WINUSB  `, since these ids are self-assigned): winhid stands down, as the fork does today, with refusal reason 2 for each function.
2. **Foreign mouse driver** from SYSTEM.INI [boot] mouse.drv: RDCHID reads the boot profile at Device_Init for a static load, or SYSTEM.INI at the first full check that can read it for a dynamic load. It caches a known selection and retries an unknown selection at the next full check with access. A known selection other than RDCMOU.DRV holds every pointer function with reason 2 and one level-1 log line. A registered RDCMOU.DRV client overrides the selection. Registration and unregistration refresh serial admission when the selection is foreign. Serial touch uses reason 2, releases held buttons and keys on route loss, and makes its capability and control calls unavailable until it can serve again (record 0002, section 26.1).
3. **The platform VxD** (`Get_DDB(6D41h)`). Before any call, the DDB must have the name `PLAT    `, a service table size of at least 2, a non-null table pointer and non-null entries 0 and 1; otherwise it is treated as a platform without the input split (an old build, or not PLAT). Absent: PS/2 and SMBus run; the I2C client records reason 10. Present: `PLAT_Get_Version` (service 0) gives EAX, its version, and ECX, its capability word; ECX is read only when EAX is 0121h or above and bit 31 is set (platform record 0006, section 3, "The capability marker"); otherwise PLAT is old and carries input.
4. **PLAT carries input** (an old build, or bit 0 set): the VxD reads the platform's switches as the platform's state (never as its own options): the `[PLATDRV]` `Options=` line of `SYSTEM.INI`, through the profile services at `Init_Complete` while they last and from the file afterwards (the fork's `profile_ok` and `SYSTEM.INI` reader), and, when PLATDRV.SYS is loaded, its control block's option words, read without adopting the block. Each function whose switch is not set is refused: PS/2 without `/NOPS2` and `/NOKBC`, SMBus without `/NOSMB`, touch pad without `/NOTP`, each with refusal reason 3 (`DETAIL` the function) and one level-1 log line. It also reads the PS/2 mouse devnode's `DevLoader` at `Init_Complete`: `PLAT.VXD` there means PLAT took the devnode back, and the PS/2 module stays off with reason 3. Before each start, recovery or resume of the port it reads the `DevLoader` again: a name that is neither Windows' `*vmouse`, winhid's nor the platform's belongs to another driver, and the PS/2 module stays off with reason 2 while the mouse driver's callback stays registered for I2C and the platform's reports. Wherever another driver owns or drives the port, the state that `RDCMOU.DRV` reads (PM functions 1 and 4 and the ready callback) has bit 5 (`HID_PS2_LEAVE_ALONE`) set, and the mouse driver then does not set up the port through the BIOS. The SMBus controllers are looked up through the Configuration Manager in the same way, since a controller that is the platform's never reaches RDCHID as a devnode. Once another driver owns the port, RDCHID gives up its interrupt, BIOS hook, timers and button state without touching the 8042, and SMBus recovery reads the owner again before it programs the port. On 98 and Me the Configuration Manager reads that follow a late platform arrival run at application time; a read that fails keeps the last decision and never frees the port. A value that cannot be read is no proof of another driver and changes nothing.
5. **winhid's I2C client** starts only when PLAT exports the bus table (bit 1) and runs no I2C HID client of its own. Bit 0 clear is not enough: the platform's Step A build keeps an interim in-tree I2C client (platform record 0006, section 7) and would attach to the same devices. `WIN_VERSION` 0122h defines capability bit 4, `PLAT_CAP_INTREE_I2C`, "in-tree I2C HID client present" (`winapi.h`). Winhid's client starts only when the running image reports version 0122h or above and a valid capability word with BUS set and INPUT and INTREE_I2C clear; otherwise it holds with reason 3 (`DETAIL` I2C). The level-1 line names the missing version or bus export, the in-tree I2C client, or the platform input driver (section 12). Reason 11 is a bus table this client cannot read (section 7).

A function that winhid's own options turn off (`/NOPS2`, `/NOSMB`, `/NOTP`, `/NOHIDI`) has refusal reason 1 before any of these, with its record and one level-1 line (`switched off by a setting`); with `/NOHIDI` the VxD does not ask for the platform's I2C interface.

`HID_Plat_Arrived` checks the DDB it is given and keeps only the fact that the platform arrived: the address is good during that call alone. The system VM event runs the check directly on 95 and requests an Appy event on 98 and Me. The check looks the platform up again with `Get_DDB` and takes the image reference during the lookup, before it keeps the bus table. Where `Get_DDB` does not find the platform yet or the event cannot be queued, a one-shot 50 ms timeout asks again, with or without the poll timer. Both share 40 rounds for each notification; then the I2C lookup budget ends. A separate serial ownership latch survives and blocks COM1 until a pageable check reads the options or confirms a previously observed PLAT has gone. Exit and unload end it too. The check validates WINUSB's name and reads PLAT's name, service table and version with interrupts disabled. It uses the results of the fresh probe, with no DDB or service address retained. The arrival log prints the DDB address from that lookup. An arrival during a check is served when the check ends. If `RDCMOU.DRV` unregisters during a check, one more check follows it.

The lifecycle cases deliver nested arrivals and poison a notified DDB and its service table before the event or its retry runs. A check called directly does not open a serial port. It asks for a serial refresh through the arrival event. The same arrival timer serves deferred serial checks and the COM1 options wait (record 0002, section 26.1).

A dynamic RDCHID load queues the same coexistence check. Configuration
Manager owns startup once a devnode accepts CONFIG_START and starts the
core or queues its start. Until then, the arrival callback uses the PnP
start entry for its context. If dynamic init cannot queue the priority
event, it arms the retry timeout. If both allocations fail and there is
no wakeup, dynamic init unwinds and fails. A later load can retry init.
A failed start uses the same 50 ms, 40-round retry window. After a retry
tick, a refused Appy allocation, or a guarded check, pending startup
can be woken by a priority event, Appy event or retry timeout. With a
ready core, pending pairing survives loss of these wakeups and ordinary
polling requeues the deferred check. If no wakeup remains for unowned
startup with the core down, the window ends and terminal startup refusal
records reason 61 (no resources) in the refusal record and I2C pairing
snapshot. A later PLAT notification clears the startup refusal and starts
a fresh retry window if the core is down and no devnode owns startup.
Dynamic exit can proceed once the other work drains.

A refresh during pending dynamic startup can read the pairing facts.
It defers holding the bus and registering the I2C client while the core
is down. The deferred check completes pairing after the shared start
path publishes readiness, including when CONFIG_START starts the core
first. Startup expiry therefore needs no provider teardown from the
retry callback. The host fixture refuses the Appy event and retry
timeout after CONFIG_START starts the core. It restores allocations
and uses ordinary polling to verify I2C client registration and an
inventory scan.

A core started solely by the dynamic request stops polling and suspends
once it has no CONFIG_START owner, PM mouse callback, pending pairing
work, or active input function or resource. This applies to any I2C
refusal, including a present PLAT without its bus export. A subsequent
PLAT arrival, devnode start or PM mouse registration can resume the
core. Pending priority or Appy startup work and its retry timer veto
dynamic exit. A pure PLAT retry can still be cancelled by an otherwise
idle dynamic exit.

These checks never touch the 8042 before they pass, so a refused PS/2 start leaves the aux port to the driver that owns it.

## 7. HID over I2C as a client of the platform's bus table

The forked `i2c.c` links the controller today. In `RDCHID.VXD` (slice 6) it becomes a pure client of the table of platform record 0006, section 2.2:

- **Discovery.** At `Device_Init`, `Get_DDB(6D41h)` with the checks of section 6; if absent, again at `Init_Complete`; and on `HID_Plat_Arrived`. The table comes from PLAT's service 1. A prefix-only client requires `I2C_IF_VERSION` (1), a Size covering the last entry of the fixed Version 1 prefix, and non-null required prefix pointers. The prefix boundary is fixed regardless of the size of the local structure. A different version or a short table gives reason 11, with the version read in VALUES (code 28, I2C interface version). Its draft short text is "the platform's I2C interface cannot be read". For this handover, `I2C_IF` keeps Version 1 and advertises the suffix through Size as specified in platform record 0007 section 10.5. A suffix-dependent client also checks that Size covers its last required suffix entry and validates the corresponding pointers and capability bits before using those entries. Platform record 0006 section 4.1 records the append-only rule for later table versions. Accepting a later Version field requires a separate consumer change. No image-bounds check is made: 9x gives no portable way to read a VxD image's range, so the non-null check and PLAT's own name and version checks stand in for it. Then `addref(I2C_IF_IMAGE, client)` and `register_client(client)`, retried from a system VM event after a one-shot 50 ms timeout while registration answers `I2C_IF_NOT_READY`.
- **Calls.** `inventory` replaces the client's own ACPI scan; `open_bus` and `xfer` replace `i2c_bus_get` and `i2c_xfer`, with `I2C_XFER_BUSY` keeping the read due (the search for the HID descriptor keeps the guesses it has read across the retries, and a budget used up is a transfer failure, reason 22, not a missing descriptor); attached devices are matched by their resolved bus handle and ACPI name, and a diagnostic record matches across controllers only while its ownership is unresolved; a device that starts in mouse fallback clears the earlier refusals of the same controller and name and keeps its own; `gpio_get` serves an interrupt line given as a GPIO pin. The PCI owner refusals of record 0004 become reasons 14 to 18. For an ACPI-described device the descriptor register from the platform is a hint. Try it first when present, and if it answers with invalid data, try 0001h, 0020h, 0000h, 0030h, 0010h and 0002h in that order, skipping the hint if already tried. A NACK at the hint ends the attempt at that address. With no hint, also for a device the platform's address probe found, try the six registers, whatever the first ones answer, and record reason 18 only after none yields a descriptor. A pass tries each address of a device in its ACPI order; a held-up address does not keep the later ones from being tried, also when a slow pass stops and goes on in a later event. Only when none serves is there one refusal, for a failure after a valid descriptor before one without, the first in order otherwise. A controller that still does not open after the first attempt and four retries gets reason 13 with its controller and device identity; a setup that is still held up at the last retry gets the reason of the step that failed. Each final failure has one record and one level-1 line, and a retry that succeeds leaves none; an inventory that is not complete yet is such a wait. A described device that does not answer at its hint, or gives invalid data everywhere, gets reason 20; an address from the platform's probe that answers none of the six registers gets reason 18, and the controller still counts as one without a device. A described device whose controller is not known yet (reason 14) waits for the other controllers and the last retry too. Once a described device is served, every refusal of that device is cleared, whatever address it names, and the device has one evidence entry. The platform gives the last segment of an ACPI path only, so a device is that segment below its controller; an earlier entry that names no controller counts as the same device. A refusal that names no device (reasons 2, 3 and 10 to 12) is cleared when the client has registered with a valid table, and one that names only the controller (reasons 13, 15 to 17 and 63, no memory for the inventory at the last retry) when a scan of that controller ends with a served device or a complete inventory. `/NOHIDI` in winhid's own options turns this client off; `/NOI2C` is the platform's switch for the controller driver that supplies the table. Legacy address probing still requires a complete inventory.
- **Lifecycle.** `attach(owner)` starts that owner's devices. When the client cannot hold a controller reference, it records reason 13 and a level-1 line. `detach(owner, hw)` drops the devices; `suspend`, `resume` and `shutdown` as the fork's paths. Any of these callbacks can arrive while a poll or a setup is inside a transfer. The device closes at once: its buttons are released, it gets its sleep command and no further transfer, and it reports nothing more. Its memory and slot are freed only when that poll or setup has ended. A device stopped in the middle of its setup or of a read, once it was powered on, gets its sleep command once when that transfer has returned, if its bus still takes transfers; a busy bus is tried three times at most for each device, within 8 ms of the first try and without waiting, the tries inside a platform callback and the later ones together. The client keeps its references until then, and a dynamic unload is refused meanwhile. With `hw` 0 it gets none. At `Sys_Dynamic_Device_Exit` and at shutdown the client calls `release(I2C_IF_IMAGE, client)`. Once the unload checks have passed and the aux port is released, RDCHID accepts no further callback before it stops the I2C client. If VKD is ready, the key bytes still queued (a key release from the stopped touch host among them) go to VKD directly in batches of bounded number; bytes VKD does not take and queued pointer motion are dropped before the unload succeeds.
- **The engine tick** runs from winhid's own poll timer under winhid's lock (platform record 0006, section 2.5).
- **Touch** (record 0002, 21.4) keeps its module step: a touch screen or pen collection starts the touch host, and its output goes through the VxD's absolute pointer delivery.

The module tests keep the platform's `i2cif.c` as the bus under test.

## 8. Troubleshooting on 95, 98 and Me (record 0006, task 3.9)

### 8.1 The log

`HID_LOG(level, (HID_LOG_BUFFER, fmt, ...))` (`src/vxd/hidlog.h`, slice 1) filters by `DebugLevel` (read from `HKLM\Software\RDC\WinHid` at `Device_Init`, default 1, clamped to 0..2; the three levels of record 0006, 3.2), keeps the line in the 2 KB start head while it has room, and appends the formatted bytes to RDCHID's 16 KB ring. The diagnostics event in the system VM sends the `/D` copy with interrupts enabled. Its 2 KB serial queue drops whole lines when full and prints the accumulated drop count once per drain. A drain sends at most the bytes queued when it began, looks at the live count before each chunk, and stops if shutdown has emptied the queue. Each line starts with its function (`ps2:`, `smb:`, `i2c:`, `sertouch:`, `vxd:`). Per-report lines are level 2; no line holds a scan code or key state. At level 2 each PS/2 and SMBus pointing report queues a line (`ps2: report %u bytes: ...`, `smb: report %u bytes: ...`, the length and up to 32 bytes in hexadecimal, ` ...` when cut) that the diagnostics event writes, never the interrupt handler, since the `/D` copy can wait for a serial port; the queue holds 16 reports and drops the oldest when full, and leaving level 2 drops what is queued. The I2C client queues no per-report line at any level because a composite device can use different lengths for different key groups. The serial touch module logs packet summaries without raw serial bytes (record 0002, section 26.1).

**Events.** RDCHID queues its system VM work (the poll, the devnode batch, the PS/2 aux work, the platform arrival and the diagnostics event) with `Call_Priority_VM_Event` and flags 6Bh, which hold `PEF_WAIT_NOT_NESTED_EXEC` (40h). The 98 DDK help lists that flag only for `Call_Restricted_Event`, while `VMM.H` lists it for both. Guest probes on 95, 98 SE and Me (`docs/testing/rdchid-guest-readings.md`) showed that `Call_Priority_VM_Event` honours it: with 40h no event ran on a thread inside a nested execution block, and without it the event ran inside the block. Events that read the registry therefore cannot run on a thread that is already in the registry, and the service stays as it is.

### 8.2 Refusal records

`src/include/rdchdiag.h` and `src/core/diag/rdchdiag.c` (slice 1) hold the version 1 layouts and the slot and clear rules. The VxD keeps 16 once-per-reason entries and 8 slots in memory and writes changed slots to `HKLM\Software\RDC\WinHid\Diagnostics` (`Refusal0` to `Refusal7`, `Overwritten`) from an Appy callback requested by the diagnostics event after `Init_Complete`, followed by `RegFlushKey`. A refused Appy request can be retried once after a timeout. Where a dynamic load cannot ask for the VMM's state because interrupts are off, an event in the system VM asks again; exit and unload cancel it.

### 8.3 Evidence

One entry per device found (PS/2 aux device, SMBus pad, I2C device or serial touch screen), filled where it is detected, at most 16 (record 0006, section 5). The serial touch entry reports the serial route and controller protocol (record 0002, section 26.1).

### 8.4 Control functions

`src/include/rdchctl.h` numbers them once for every system. The codes have the `CTL_CODE` shape (device type 8D42h, a vendor type at 8000h or above; functions from 800h; `METHOD_BUFFERED`; `FILE_ANY_ACCESS`, except Set level, Mouse grab and touch command 811h, which use `FILE_WRITE_ACCESS`), so the NT control devices of task 2.5 use the same numbers. Functions 806h to 809h are numbered here for the NT drivers' agent and are defined by the NT drivers' record; `RDCHID.VXD` refuses them:

| Function | Code | Function number | API function (AX) | Answer |
|---|---|---|---|---|
| Get version | 8D422000h | 800h | 0 | Three little-endian dwords: version ((major << 8) \| minor, 0100h for RDCHID), capability word, driver code (RDCH_DRV_*). An eight-byte buffer gets the first two dwords; twelve bytes get all three. `RDCPS2.SYS` on NT 3.1 to 4.0 gives a sixteen-byte buffer a fourth dword, the `RDCH_PORT_*` bits of the ports whose device answered at the start and whose class driver is connected, `RDCH_PAD_SMBUS` when the touch pad says it has an SMBus side, and `RDCH_PAD_LOST` while a pad that came back from SMBus does not answer; Setup's check boot reads it (record 0011, section 7.1). PM/V86 function 0 returns them in EAX, ECX and EDX respectively, with CF clear. |
| Get diagnostics | 8D422004h | 801h | 30h | Record 0006, 8.1 |
| Get log | 8D422008h | 802h | 31h | Record 0006, 8.2 |
| List devices | 8D42200Ch | 803h | 32h | The evidence entries |
| Set level | 8D42A010h | 804h | 33h | A level 0..2; anything else refused |
| Get snapshot | 8D422014h | 805h | 34h | Section 10.4, for the device index given; refused for an I2C device in this build |
| Wheel wait | 8D422018h | 806h | none | For `RDCHMON.EXE` on NT (record 0001, 7.1; the NT drivers' record): waits for wheel input |
| Mouse wait | 8D42201Ch | 807h | none | For `RDCHMON.EXE` on NT: waits for pointer input |
| Mouse capture | 8D422020h | 808h | none | For `RDCHMON.EXE` on NT: pointer observation |
| Mouse grab | 8D42A024h | 809h | none | For `RDCHMON.EXE` on NT: pointer observation and grab |
| Touch functions | 8D422040h, 8D42A044h (write access), 8D422048h | 810h to 812h | 35h to 37h | Record 0002, section 26.1. The serial touch module uses the 16-byte control header and the same payloads as the corresponding `RDCTOUCH.SYS` feature reports. |
| Touch get configuration | 8D42204Ch | 813h | none | The serial touch module's get-config function (record 0002, section 26.1) |

The capability bits are defined in `src/include/rdchctl.h`. Bit 31 marks the word valid. Bits 0 through 5 are PS/2, SMBus, I2C HID client, pointer delivery, USB touch and serial touch. Bits 8 through 12 are Get log, Get diagnostics (refusal records), List devices, Get snapshot and Set level. Bits 16 through 19 are Wheel wait, Mouse wait, Mouse capture and the touch functions (810h to 813h). All other bits are zero. RDCHID advertises pointer delivery and all five diagnostic functions. PS/2, SMBus and the I2C HID client depend on the current options and coexistence decision. Bits 5 and 19 are both set when the input core is running and the configured serial touch module has passed coexistence and debug-port checks and has an open VCOMM port available for I/O (record 0002, section 26.1). Both bits clear during teardown, after a failed open or port loss, and remain clear when retries expire. USB touch and the NT agent calls have their bits clear in this build.

For the four diagnostic reads, RDCHID builds the answer in the locked VMM heap while holding the interrupt lock and copies it to the caller after restoring interrupts. A DIOC input, output or count range that wraps or ends at or above C0000000h is refused before the VxD accesses a caller buffer.

Functions 30h to 34h are functions of the VxD's protected-mode and V86 API entry (found with INT 2Fh AX 1684h, BX 6D42h), not INT 2Fh functions. They take the buffer at CX:DX with its length in SI: a selector and offset from a protected-mode caller, a real-mode segment and offset from a V86 caller (the VxD maps each by the caller's mode), and return the bytes written, or the size needed, in EAX.

## 9. The PS/2 mouse port without its interrupt

A field report (`docs/issues/0002-acer-aspire-one-nav50-touchpad.md`) raises the case where the aux interrupt never reaches the VxD on 9x. The platform's drivers have no fallback for it. **Maintainers' decision: detect it, say so plainly in the log, the refusal record and the report, and offer a polled mode as an opt-in setting with a lower pad rate, documented as unproven on real hardware; off by default.**

- **The interrupt.** The rule uses the devnode's interrupt (the IRQ the configuration manager gave the PS/2 mouse devnode, 12 on every PC seen so far), not a fixed 12; every string names the number it used.
- **Detection: no delivery since enable.** Armed when the aux device acknowledged enable (F4), setup is finished and VPICD has unmasked the interrupt; not in SMBus mode (the PS/2 side is silent on purpose); disarmed across APM suspend and resume and re-armed after the resume's re-enable; also armed when the poll timer is off (`NoPollTimer`), by a one-shot timer of its own. The interrupt is missing when it has delivered no aux byte since the enable and, for 100 ms of samples, status port 64h shows output buffer full with the aux bit (`(inb(64h) & 21h) == 21h`); the window restarts if either changes. An empty buffer proves nothing. A PS/2 start therefore keeps a matching refusal of reason 34 or 23, with its uptime and its once-per-reason entries, until the interrupt delivers the first aux byte after enable; that byte queues the clearing, cancels a polling diagnosis still pending, and gives the evidence back its state, reason and route from before the polling. Bytes read by the poll or by the lost-edge read leave the refusal in place. A repeated refusal replaces the record and advances its attempt count, and the log names it once until an interrupt has arrived. The reset of a pad probe leaves such a refusal in place. In SMBus mode the start clears the record, since the PS/2 side is silent on purpose. On refusal, sample 64h and discard one byte from 60h only if output buffer full and aux are both set, under the same interrupt lock as the lost-edge read. The device is about to be released, so the stuck byte is not sent to the packet decoder.
- **Known limit (maintainers).** The 9x PS/2 startup log records controller set-up failures and PS/2 pointer outcomes, including when no auxiliary device answers, when the auxiliary interrupt cannot be enabled or shared, and which pointer and IRQ were configured on success. Keys pressed during controller set-up can change those outcomes, which cannot show which key was pressed.
- **Reading the command byte.** Port setup disables the keyboard (ADh) before requesting the command byte (20h). A byte followed by another within 3 ms is treated as a key and replayed. A last byte with reserved bit 7 or 3 set is also replayed as a key, and the reply is awaited once more, up to 30 ms. A plausible final byte can still be an in-flight scan byte when the controller reply is delayed. The driver uses the reply internally for setup and restoration. Refusal and polling omit the diagnostic-only read and its verdict. The polling refusal is recorded when the controller becomes idle, after 100 ms, or when the port stops.
- **A lost edge.** When interrupts have been delivered and the port then holds an aux byte for 100 ms without one, the VxD drains it once through the byte handler, logs `ps2: an aux byte waited without IRQ %d; read once` at level 2, and counts it in the evidence (record 0006, section 5, offset 224); it is not the missing-interrupt case.
- **Saying so.** One level-1 line, `ps2: the PS/2 mouse port has data but IRQ %d never arrived; the %s cannot be served (Ps2Poll 1 reads it without the interrupt)` (`%s` is "touch pad" for a pad and "pointing device" for a mouse or stick), a refusal record with reason 34 (step 6, `no interrupt from the PS/2 mouse port`, `DETAIL` the interrupt, `DETAIL2` the window in milliseconds), and the evidence state "Not started". The port is released as today.
- **The polled mode** (`Ps2Poll` 1 in `HKLM\Software\RDC\WinHid`; default 0, the maintainers' decision; written as 0 by both RDCHID INFs in slice 7, alongside `Options`). When the interrupt is found missing:
  - the pointing device is set to its lowest report rate (Synaptics and ALPS 40 reports a second, a plain mouse or stick 40 samples a second; an ELAN pad keeps the rate it accepts with Set Sample Rate 40, else its own, which the log line names), about 240 bytes a second for a six-byte pad;
  - while polling the VxD asks VTD for a 1 ms timer interrupt (`VTD_Begin_Min_Int_Period(1)`, ended with `VTD_End_Min_Int_Period` when the polled mode ends) and runs a 2 ms global time-out; without that period the tick follows the system's own timer interrupt, and the log line gives the period obtained. The period is checked against the minimum `VTD_Get_Version` returns in EBX. `VTD_End_Min_Int_Period` runs exactly once for each `VTD_Begin_Min_Int_Period` that succeeded, never after one that failed (carry set), and `Begin` is never repeated before its `End`. Both run at event time (neither is an asynchronous service): every way out of the polled mode (the first aux interrupt, a port release, a coexistence refusal, APM suspend, system VM shutdown, or an unload that passes the other refusal checks) marks the mode ended. A priority event or a global time-out runs the `End`. Once system VM shutdown closes admission, cleanup uses work that was already scheduled;
  - each tick reads only bytes already waiting, at most 8, and never spins: for each byte, with interrupts disabled (`irq_save`), it reads 64h and, only if output buffer full and aux are both set, reads 60h at once, then enables interrupts again; each sample-then-read is atomic, so VKD's keyboard interrupt runs between any two bytes and never finds its byte taken. The rest of a packet is read on later ticks (the model and real pads hand over about a byte a millisecond); the decoder's 40 ms gap rule resynchronises a broken packet;
  - cost: about 1000 timer interrupts a second system-wide while polling (the 1 ms period; the Windows 98 DDK's note on `VTD_Begin_Min_Int_Period` puts a 1 ms timer at about 10% of the machine's throughput and 50% more disk I/O time, which `docs/using/` repeats), a few port reads per tick, no busy-wait; a keyboard byte can wait behind an unread aux byte in the 8042's one output buffer for up to one tick (about 2 ms);
  - never during a controller command (`kbc.c` holds a flag while it talks to the controller);
  - the interrupt stays hooked; the first interrupt that delivers an aux byte ends the polled mode, keeping the packet state;
  - the record carries reason 23 (`no interrupt: polled`) with the `FALLBACK` flag in place of 34, and a level-1 line says the port is polled.
- A refused `Sys_Dynamic_Device_Exit` is not retried.
- **What is proven.** The QEMU readings show the rules (the model hands over one byte a millisecond, only after the 8042 took the previous one, so the byte pacing of a real pad is modelled); keyboard latency and packet loss on real hardware are not, and `docs/using/` says the polled mode is unproven on real hardware.
- **DOS and 3.x enhanced mode** are not changed (deferred).
- **Tests.** Host: detection, the lost edge, suspend and resume, `NoPollTimer`, and the polled reader on a simulated 8042 (aux data with no interrupt, keyboard bytes interleaved, a late interrupt, a byte that does not come), each failing before its code. Additional life cases cover late keyboard bytes and a slow controller reply, the absence of raw command replies in diagnostics, four-byte binary Ps2Poll, and deferral when the priority event cannot be queued. Guest: QEMU's i8042 with an opt-in property that withholds the aux interrupt (`x-aux-irq=off`, beside `synpad`) on 98 SE: the default gives the line and reason 34; `Ps2Poll` 1 moves the pointer while keys are typed, with no keyboard byte lost.

### Delays without a time stamp counter

A processor without the counter (a 486, for example) gets its delays from reads
of port 80h. One read takes about a microsecond on an ISA bus. Where it takes
less, every wait for the PS/2 device ends early and Windows has no pointer: read
in the emulator on 98 SE with the counter hidden, once with the reads as they
were (no device found) and twice with real delays (pad and stick found). With
the delays below, 98 SE and 95 OSR2 without the counter find the pad and the
stick, and none of 600 clicks of the stick was lost on either (emulator, one run
each). A real computer without the counter is not read.

So `RDCHID.VXD` counts the reads against channel 0 of the interval timer, each
time its core or its polling starts. It latches and reads the channel and
programs nothing, as Windows owns it. One count is a run of reads between two
looks at the channel, with interrupts off. It starts with 64 reads and doubles
until the run takes a quarter of a millisecond, so interrupts wait for about
half a millisecond, or for the first 64 reads on a port slower than that, and
the eleven port cycles of the timer. The
time of the timer's own port cycles is measured in the same count and left out.
This is never done in an interrupt. It takes for granted that Windows' VTD leaves
no latched count unread when it lets another VxD run, which was not checked.
The fastest of up to eight counts is used, with a quarter added, a microsecond is never
less than one read, and a later start can
only make the delays longer. A timer that tells nothing (another mode or format,
a count that stands still) leaves four reads a microsecond, which is too short
where a read takes less than a quarter of one. On a processor with the counter nothing changes.

The other builds: `RDCHDRV.SYS` does not load without the counter, and the mouse
stays with the BIOS and the DOS mouse driver. `RDCHID.386` then takes no PS/2
pad (record 0010, slice 4), and its other delays are reads of port 80h, not
measured.

## 10. RDCHCF32.EXE

**Maintainers' decisions: the full window now, with a report, a snapshot and a quick save modelled on rdc-usb-windows' USB Tree** (its `docs/using/usb-tree.md`, "The report", "The snapshot", "Quick save"; read for reference, nothing copied). The first release ships the settings program's Devices page and log viewer with the three saves (the parts of tasks 5.3, 5.7 and 5.9 that record 0006 describes), and keeps the command line. The other pages (Pointer, Tapping, Scrolling, Buttons and the rest of record 0001, 11.3) come with task 5.7 later.

### 10.1 One program, both ways

`RDCHCF32.EXE` is a GUI-subsystem image, so the Start menu never shows a console. Run with no argument it opens its window. With a switch it shows no window: it writes to the file or folder given, or, for `/log` and `/settings` with no file, to standard output when that is redirected (a file or pipe, as `GetStdHandle` reports) and otherwise to a message box; the result is its exit code (record 0006, 6.1). This is the Tree's precedent (`RDCUTR32.EXE`, rdc-usb-windows record 0036): a window program whose one-shot modes write to a redirected standard output. No console is attached and no console stub is shipped.

Switches: `/report <file>`, `/snapshot [<folder>]`, `/quicksave`, `/log [<file>]`, `/settings [<file>]`, `/?`. Exit codes as record 0006, 6.1. A command prompt does not wait for a window program: `docs/using/` gives `start /w RDCHCF32 ...` (Windows 98 and later, NT) and a batch file's `start /w` for reading the exit code. `COMCTL32` is loaded at run time (`LoadLibrary`), so the program also starts where it is missing (NT 3.51 without its update) and uses a plain list box there.

### 10.2 The window

RDCHCF32 assumes an RDCHID.VXD from the same release and does not filter the log of an older driver.

Title: record 0013, section 14.11 (it was `Keyboards and Pointing Devices (RDC)`). The Devices page (approved name) lists each pointing device and keyboard winhid knows of, and Windows' own pointing devices, each with its driver (PS/2, SMBus, I2C HID, USB HID, touch screen), its state and, for a declined or reduced one, `Why:` and the reason in words (record 0006, section 12); records from an earlier start are marked. The File menu has `Save Report...` (Ctrl+S), `Save Snapshot...`, `Quick save (report + snapshot)`, `View log...` and `Exit`; the log level control sits on the page with its note. The log viewer shows the head and the ring, read-only, with `Refresh` and `Save...`. The tool has no notification-area icon in the first release: the icon belongs to the agent `RDCHMON.EXE` (record 0001, 12.6), whose tray menu gets the same `Quick save (report + snapshot)` item when it is built (task 5.2).

### 10.3 Save Report: one text file

`Save Report...` and `RDCHCF32 /report <file>` write one text file (offered name `rdchcf32-report.txt`); nothing is changed. It holds, in this order, each part on the disk before the next is read, and nothing written twice:

1. The program's version, the Windows version with its service pack and processor architecture, the computer's maker, model and BIOS version from SMBIOS, the time, the minutes since Windows started, what made the report, and each driver's log level (with a line when it is 2).
2. Each pointing device and keyboard with its driver (PS/2, SMBus, I2C HID, USB HID, touch screen; Windows' own included): Windows' entry with its status and problem code (2000 and later; on 9x from the `Enum` tree with status and problem from `HKEY_DYN_DATA\Config Manager\Enum` matched by `HardWareKey`, and with each SMBus controller, a device of any or no class whose `HardwareID` or `CompatibleIDs` holds `PCI\CC_0C05` with or without its programming interface digits, and its DevLoader where one is registered; on NT 3.51 and 4.0 the `Pointer Port` and `Keyboard Port` services and `HARDWARE\DEVICEMAP`), its upper filters, and for winhid's devices the state and reason and the detection evidence (record 0006, section 5).
3. The refusal records, decoded, each with whether it is from the current start, then its bytes in hexadecimal.
4. Each winhid driver: its file, version, start type and state, and its log (head, then ring, with the answer's flags), each log written once, here; the platform's I2C driver's presence and version where I2C is in use. On 9x the start type is the `Start` value of RDCHID's static registration, one to four bytes of `REG_BINARY` or a `REG_DWORD`; with no static registration Windows' device start-up loads RDCHID, and the report says so. A value that cannot be read shows as `<unreadable>` and makes the section incomplete, and so does a registration without the value.
5. The settings as each driver reads them, the current user's, and `Device<n>` subkeys or sections, with the secret-name rule of record 0006, 6.4. A value whose type or size its reader does not take shows as `<unsupported value type>`: the driver uses its default. `SerialTouch` shows on 9x as it is stored.
6. The coexistence state (record 0006, 6.3).
7. Setup's logs: of each, a line `File: ` that names it and the lines from the last run the user started, masked as the rest of the report, 256 KB at most in all (record 0006, 6.4). `No setup log.` when there is none or it is empty; `Setup log unavailable.` when it cannot be read.
8. "End of the report.", with "Incomplete:" and the missing parts where any.

The report holds no raw device state: that is the snapshot's. Pointer and touch report contents appear only when the level in the log answer is 2 (record 0006, 3.2). Below level 2 the client replaces each run of packet lines in the start head or ring with "Withheld below log level 2." and discards any packet fragment at the start of a full ring. Part 1 takes the level, with the warning at level 2, from the answer's header and is on the disk before the log is asked for; part 4 prints the level and the warning of the log answer that gives the bytes, so packet lines never appear without the warning. `/log` and the log viewer print the same warning before the text. The log viewer's Save reads a fresh answer so it uses the level at the time of the save. The platform's NT services `platps2`, `platsmb` and `plathidi` have their own scale (1 errors, 2 information, 3 debug, 4 trace): the window offers no level change for them, and the report warns when one of them is set to 3 or more.

### 10.4 Save Snapshot: raw state per device

`Save Snapshot...` and `RDCHCF32 /snapshot [<folder>]` (default: the folder the program is in, else the documents folder) write, for each device a winhid driver serves or declined, one set of files, where k is the device's number in the program's own list across all drivers (0 to 9, then A to Z; the drivers' own evidence indexes repeat across NT images, so they are not used in the name, and each file names its driver and that driver's index in its first lines):

- `NAME.Sk`: the device's snapshot, decoded, as text.
- `NAME.Rk`: the same answer, raw, for the maintainers.

`NAME` is made as the Tree makes it: the month as one hexadecimal digit, the day, the hour and minute, and a letter from A that makes the name new, so an earlier set is never overwritten. The settings for each snapshot set are written beside it as `NAME.SET`.

The snapshot answer (a new control function, section 8.4: "Get snapshot", by device index) is version 1: a 32-byte header (`RHSN`, version, bytes, driver, device index, function, flags, level) followed by typed blocks (type, length, data) so a reader skips a block it does not know:

| Function | Blocks |
|---|---|
| PS/2 pad or mouse | Identify, capability, extended capability, model and mode bytes as read; the resolution and range queries; the 8042 status as last read and the aux interrupt evidence; the protocol state; the last 16 packets (level 2 only) |
| SMBus pad | The RMI4 page description table and the function registers read at start, or the ELAN query answers; the host controller's status and configuration registers; the last 16 reports (level 2 only) |
| I2C HID device, touch screen, pen | The HID descriptor, the report descriptor, the feature reports read at start (Device Mode, Contact Count Maximum), the controller state as the platform's bus table answers it (its inventory entry; the controller's registers are the platform's and are not read) |

The PS/2 8042 wire block retains its first word as RDCH_UNKNOWN. RDCHCF32 omits that word from its decoded output. Refusal value 26 is retired and stripped from earlier records before export.

The I2C row is not built yet: `RDCHID.VXD` keeps no raw state of an I2C device, refuses Get snapshot for its index, and the program does not ask for it and reports that device's snapshot as not available.

Below level 2 the packet and report blocks are absent and the text says "Withheld below log level 2."; keyboard reports are never kept.

### 10.5 Quick save

`Quick save (report + snapshot)` and `RDCHCF32 /quicksave` save, with no question asked, into a new folder named by the date and time (`YYYY-MM-DD_HHMMSS`) under `Reports` in the folder Setup installed the program in, or, where that cannot be written, under `RDC WinHID Reports` in the user's documents folder: `REPORT.TXT` (the report), the snapshot sets, `RDCHSET.TXT`, and `README.TXT` listing the files with "Read the report before you share it."; on XP and later also a stored zip of the folder beside it (this repository's own zip writer with the ZIP CRC-32, host tested). When it ends the program says where the files are and whether everything was saved (a message box from the window; the exit code from the command line). When not one file could be finished it says `The files could not be saved.`, returns 2 and removes the folder it made.

### 10.6 Per system

The program behaves the same on 95, 98, Me, 2000 to 7 and NT 3.51 and 4.0, and says per system what cannot be read:

- **95, 98, Me:** everything, through `RDCHID.VXD` (section 8.4).
- **2000 to 7, NT 3.51 and 4.0:** until tasks 2.5 and 2.9 give the NT drivers their control paths, the logs, the evidence and the snapshot are "not read on this version of the driver", and the report holds the rest (Windows' view, the refusal records in the `Diagnostics` keys, the settings, the coexistence state, Setup's log). The USB touch driver's parts come with task 5t.11.
- **NT 3.51:** no notification area and no common list view without its update; the window uses a plain list box there.
- **NT 3.1 and 3.5:** the switches are tried; where the program does not run, `docs/using/` gives the registry editor steps (record 0006, 6.1).

### 10.7 The Start menu and the build

Setup adds one item, `Keyboards and Pointing Devices (RDC)`, in winhid's Start menu group (a Program Manager group on NT 3.51 and 4.0), opening the window; no desktop shortcut (decision 26). The program is one 32-bit image built with Open Watcom 2 for the Win32 GUI target, importing only `KERNEL32`, `USER32`, `GDI32`, `COMDLG32` and `ADVAPI32` (`COMCTL32` by `LoadLibrary`), and no C runtime (`AGENTS.md`); the build lists the imports and fails on any other.

## 11. Slices, tests and readings

Each slice has host tests that fail before its code:

1. `rdchdiag.*` and the log wrapper (done).
2. The identity and the build (done): the DDB checker fails on PLAT's identity; the map check fails with controller objects linked. Follow-up in slice 3: the control codes of 8.4.
3. Coexistence (section 6) on stub DDBs: absent PLAT; a DDB with another name; a pre-Stage-0 DDB with no services; `PLAT_Get_Version` below 0121h; caps without bit 31; bit 0 set with and without each switch, from the file and from the control block; the Step A build (bit 0 clear, in-tree client present); a PLAT that arrives late (`HID_Plat_Arrived`); a newer bus-table version and a table shorter than the fixed Version 1 prefix; WINUSB's id with the right and the wrong name; the PS/2 devnode's DevLoader taken back; the platform's `[PLATDRV]` line holding `/NOPS2 /NOKBC /NOSMB /NOTP` leaves winhid's own functions on, and winhid's own `Options` turns them off. Also (slice 2 follow-up) a check that `RDCMOU.DRV` and `RDCWHL.EXE` look up 6D42h, failing on the PLAT-named builds; the header-alone log answer filling the version, driver and level fields; and a line that does not fit the start head kept out whole, not cut. With valid prefix entries, check prefix-only acceptance of exact-prefix, partial-suffix and complete-suffix tables. For a suffix-dependent client, check refusal when Size falls short of its last required entry and acceptance when Size covers it and the required pointers and capability bits are valid.
4. The VxD's troubleshooting parts (section 8): stubbed registry calls in the life test fail before the code (no `Diagnostics` write, no flush, no clear), then pass; the control functions with short buffers through both transports.
4a. The log made whole: every `kprintf` of winhid's own code in the RDCHID build (the forked host, the devnode code, the PS/2, SMBus, I2C and touch modules) becomes `HID_LOG` with its level; `hidlog.c` and `rdchdiag.c` are linked into `RDCHID.VXD` and `DebugLevel` is read at `Device_Init`. A check fails the build when an RDCHID object outside `winlib.obj` imports `kprintf`, and a check fails when a log call in the keyboard paths (`kbc.c`'s keyboard sink, `plat_key`, the VKD forcing) passes a scan code, key byte or key state as an argument; both fail before the conversion. The shared `winlib.c` keeps its own few lines (an exhausted pool, a bad free), which RDCHID absorbs before each ring append or copy at every level, including level 0. When enabled, the serial queue sends those bytes as well.
5. The missing interrupt (section 9), with the host tests listed there, and the QEMU `x-aux-irq=off` property.
6. The I2C client over the bus table (section 7), with the module tests against the platform's `i2cif.c`.
7. `RDCMOU.INF`, `RDCSMBD.INF` and the installer's 9x steps (sections 4 and 5): a host test of the INFs (ids, DevLoader, names, the no-clobber defaults, both empty `SerialTouch` defaults) and of the upgrade rules on fixture `SYSTEM.INI` files and registry exports, failing before the code. Check that Setup will clear an obsolete saved PLAT SMBus binding for redetection on every platform, never rebind it. Check redetection with a reduced platform and preservation of foreign owners. In a Step A upgrade fixture with multiple SMBus instances, check that platform Setup retires the platform INF row and clears only the PLAT-owned bindings for redetection. Include an RDCHID-owned instance, a foreign owner and an instance whose DevLoader changes to a foreign owner before clearing. Check that the upgrade itself leaves the cleared instances unbound for PnP. For an RDCHID-owned SMBus instance with no saved binding, check that full install or reinstall at or above `first_reduced` saves an explicit unbound state for that instance without reapplying its INF. Check that immediate winhid uninstall clears the same initial state for redetection at or above `first_reduced` and reports a backup error on an older or absent platform. Check that full install and uninstall reject invalid backups and that full install rejects missing backups for RDCHID-owned instances on older or absent platforms. Check that a valid earlier original is retained when winhid Setup binds an eligible instance or encounters one RDCHID already owns. Check retirement of all package-owned candidates, including renamed copies, on uninstall with zero owned instances and on uninstall that restores all saved bindings. Fail retirement of the second candidate and verify restoration of the first where its location is unchanged, retention of recovery information if restoration is pending, and preservation of foreign candidates, bindings, registration and driver files. Change DevLoader to a foreign owner before each planned winhid binding change and check that Setup preserves it. On a Step A platform, use both a positive I2C pointer report and an unreadable log. In each case check that the warning precedes the VxD-only early return and precedes any uninstall changes to files, settings or bindings.
8. `RDCHCF32.EXE` (section 10): host tests of the zip writer, the privacy filter, the record and snapshot decoders, the snapshot names (never overwriting), the report's order and its one-copy rule, and the redirected-output rule. The VxD's snapshot function (section 10.4) is in slice 4, with its rule for packets below level 2 tested.
9. The closed answer of `HID_Pointer_Deliver` (section 2): through the assembled service entry with a sentinel in EAX and every other general register and IF checked, before initialization and after `Sys_Dynamic_Device_Exit` the call returns CF set with EAX 6D428002h and no buttons held; with two platform sources holding buttons, CONFIG_PRESHUTDOWN, CONFIG_SHUTDOWN and System_VM_Terminate each give the closed answer to a truncated release and clear both sources; a truncated report and a coexistence hold on a live RDCHID return CF set with EAX unchanged; an accepted report returns CF clear with EAX unchanged. The build fails if `HID_POINTER_CLOSED` differs from the pinned platform's `PLAT_WINHID_POINTER_CLOSED`, once the pin defines it.

**Guest readings** (emulator readings, recorded in `docs/testing/`), with the QEMU `synpad` model in the profile of the field report's pad (`profile=nav50`):

- 98 SE and Me: pointer motion, tap, two-finger scroll arriving as `WM_MOUSEWHEEL`; the I2C touch pad of the existing rig through the bus table (after slice 6); a forced refusal read after a restart; the log at levels 0, 1 and 2, where `/log` and the same boot's report both hold no keyboard data, no packet line below level 2, and packet lines in at least one of them at level 2; the missing interrupt (section 9).
- 95: PS/2 and SMBus, the refusal record and the log (3.9-R), the wheel by its route.
- Coexistence with an installed platform: its input build with and without the switches, and its Step A build (when it exists): the refusals and the log lines.
- On the 9x Step A matrix, boot `PLAT.VXD` 0.2.0.0 with `RDCHID.VXD` and an active `RDCMOU.DRV`. With an in-tree I2C pointer attached, verify motion, button press and release, and wheel delivery through RDCHID service index 2 (`HID_Pointer_Deliver`) while `INTREE_I2C` holds RDCHID's own bus-table I2C client off. Exercise relative and absolute input with suitable devices or models. Check that upgrading to Step A without winhid loses that pointer output and that installing winhid with the active RDC mouse route restores it.
- Verify the section 4 install refusals with an older build, PLATMOU.DRV, and leftover PS/2 and SMBus bindings, including disabled installations. Check the removal message and absence of changes.
- Start from existing winhid rollback records to exercise clearing of an obsolete saved PLAT SMBus binding and retirement of package-owned RDCSMBD.INF candidates. Exercise both platform generations under the recovery rules above.
- Start with PLAT-owned SMBus instances and a foreign-owned instance. Upgrade to Step A and check that only the PLAT bindings are cleared and that the platform INF row is retired. With an installed `RDCSMBD.INF` candidate and no winhid Setup run during the upgrade, reboot and check normal PnP binding to RDCHID. With no saved binding for the redetected instance, run a full reinstall before uninstall. Include a VxD-only installation with a candidate left by an earlier full install, then upgrade from VxD-only to full before uninstall. Verify that the full Setup run saves an explicit unbound state without reapplying the INF to that instance. From the same redetected state with no saved binding, also exercise immediate uninstall. In each path check that Setup clears the RDCHID binding for redetection. Reboot and verify that neither `RDCSMBD.INF` nor the retired `PLATDEV.INF` SMBus row reclaims the instance and that foreign bindings survive. Also check redetection on a system without winhid or a winhid INF candidate. Uninstall with a package-owned candidate present and zero RDCHID-owned SMBus instances, then detect a compatible controller and verify that `RDCSMBD.INF` cannot bind it.
- `RDCHCF32.EXE`: the window, Save Report, Save Snapshot and Quick save (and their switches) on 98 SE, XP and NT 4.0, each file checked against section 10 and record 0006, 6.4, with what each system cannot read said; the zip on XP. Each decoded PS/2 snapshot block is compared with its raw payload, every query included, and on 9x the report's start type with the same boot's registry export.
- On 98 SE, XP and NT 4.0 all three saves are also made from the File menu by keyboard, and their files are checked apart from those of the switches. On XP and NT 4.0 Save Snapshot says `Not read on this version of the driver.` and leaves the folder empty.
- 98 and Me can stay on after Windows has shut down in the emulator, with and without winhid (rdc-usb-windows issue 0074). The rig keeps the evidence of such a boot, restores the disk from before it, since registry writes may still have been in memory, and repeats it once; the testing record names every such boot. A second stall ends the reading as failed.

## 12. User-visible strings (approved)

Approved by the maintainers, exactly as written here. A string changed or added later is a draft: it is marked `(draft)` in this section and stays out of a release until it is approved (`AGENTS.md`).

- I2C reset refusal: `no answer to the reset`.
- 9x inventory when the live registry cannot establish the match: ` - status unavailable - problem unavailable`.
- Serial queue overflow: `serial log: dropped %lu lines`.
- Report evidence: `No refusal records.`, `Refusal records could not be read.`, `No settings found.`, `Settings could not be read.`, `No platform input drivers found.`, `Platform input drivers could not be read.`, and `No log bytes captured.`.
- I2C empty inventory log line: `i2c: no HID over I2C device in the platform inventory`.
- Save Snapshot and Quick Save when an I2C device is listed: `The snapshot of this device is not read on this version of the driver.`

- Level 2 report lines (draft): `ps2: report %u bytes:` and `smb: report %u bytes:` with the bytes in hexadecimal.
- Log lines: `ps2: the PS/2 mouse port has data but IRQ %d never arrived; the %s cannot be served (Ps2Poll 1 reads it without the interrupt)` with `touch pad` or `pointing device`; `ps2: IRQ %d never arrived; the PS/2 mouse port is polled every %u ms (Ps2Poll 1)`; `vxd: the platform's input driver serves %s; set %s on its Options line` (`the PS/2 mouse port` and `/NOPS2 /NOKBC`, `the SMBus touch pad` and `/NOSMB`, `the touch pad` and `/NOTP`); `vxd: the platform's driver took the PS/2 mouse back`; `i2c: the platform's I2C driver is not running`; `i2c: the platform's I2C interface is version %u; this driver reads version %u`; `i2c: the platform still runs its own I2C client`; `i2c: the platform does not offer its I2C interface`; `i2c: the platform is too old to say whether it runs its own I2C client`; `i2c: the platform's input driver is active`; `vxd: RDCHID %d.%d, log level %d`; `vxd: PLAT arrived, DDB %08lx`.
- Report line (draft), for a platform NT service at level 3 or more: `Pointer and touch reports may be in the log.`
- Log lines (draft), for a function its own option turns off: `ps2: switched off by a setting`, `smb: switched off by a setting`, `vxd: touch pad: switched off by a setting`, `i2c: switched off by a setting` (the reason's approved short text)
- Log line (draft): `vxd: mouse.drv in SYSTEM.INI is another driver; RDCHID serves no pointer`.
- More log and file names: `ps2: an aux byte waited without IRQ %d; read once`; `ps2: ELAN rejected sample rate 40; using the pad's own rate`; `ps2: VTD timer interrupt period %lu ms`; the offered report name `rdchcf32-report.txt`; the quick-save folder `Reports` and the fallback `RDC WinHID Reports`; `NAME.SET` and `RDCHSET.TXT`; the report's line `DevLoader of the PS/2 mouse: %s`; the 9x inventory fields ` - status: none` and ` - problem: none`; the wheel helper's message box caption and window title `RDC WinHID Wheel Helper` with the product version.
- I2C attach log lines: `i2c: could not acquire the platform I2C controller reference` and `i2c: I2C controller limit reached`.
- Reason 23 short name: `no interrupt: polled`. Reason 34 short name: `no interrupt from the PS/2 mouse port`. Reason 56 short name: `serial touch would use the debug copy port`.
- Setting `Ps2Poll`: `Reads the PS/2 mouse port without its interrupt when the interrupt never arrives, at a lower pointing device rate. 0 off (default), 1 on. Not proven on real hardware.`
- Installer: `The mouse driver in SYSTEM.INI (%s) is not Windows' own; it was left as it is, and the RDC mouse driver was not installed.`; `Remove the older platform input drivers first.`
- Binaries (from slice 2): `RDC WinHID mouse driver` and `RDC WinHID wheel helper`, each with the product version (record 0019, section 9.2); `RDCMOU.DRV is not the active mouse driver.` and `Set mouse.drv=rdcmou.drv in SYSTEM.INI [boot].`
- Changed by the three levels (record 0006, section 12): `Level 2 fills the log quickly; use it only to report a problem.`; `The log level is 2: pointer and touch reports are in the log.`
- RDCHCF32 wording approved in section 10.2 under decision 1 of section 15: `Keyboards and Pointing Devices (RDC)`, `Devices`, `&File`, `Save Report...` (`Ctrl+S`), `Save Snapshot...`, `Quick save (report + snapshot)`, `View log...`, `Exit`, `Refresh` and `Save...`.
- RDCHCF32 window and dialogs: `Driver log`, `0 - Off`, `1 - Normal`, `2 - Diagnostic`, `Set log level`, `Text files (*.txt)` and `All files (*.*)`. Command-line help for `/?`: `Usage: RDCHCF32 [/report file | /snapshot [folder] | /quicksave | /log [file] | /settings [file]]`.
- RDCHCF32 window and save messages: `Choose a folder for the snapshot.`, `There is nothing to take a snapshot of.`, `The files are saved in %s.`, `The files could not be saved.`, `Some parts could not be saved.`, `The log could not be read.`, `The log level could not be set.`, `The log level takes effect the next time the driver starts.` and `The output is too large for a message. Specify an output file.`.
- Report headings: `System`, `Devices`, `Refusal records`, `Drivers and logs`, `Settings`, `Coexistence` and `Setup log`. The footer follows record 0006, section 12: `End of the report.` and `Incomplete: `.
- Report messages: `Not read on this version of the driver.`, `RDCHID.VXD is not loaded.`, `Some Windows device information could not be read.`, `SMBIOS maker, model or BIOS version could not be read.`, `Live refusal records could not be read.`, `Refusal record could not be read.`, `Machine settings could not be read.`, `Service state could not be read.`, `No SYSTEM.INI coexistence entries found.`, `SYSTEM.INI could not be read.`, `DOS USB driver presence could not be read.`, `No setup log.`, `Setup log unavailable.` and `Setup log encoding could not be read.`.
- System fields: `RDCHCF32 1.0`, `Windows `, `, build `, `Processor architecture: `, `Computer maker: `, `Computer model: `, `BIOS version: `, `Windows BIOS inventory, computer maker: `, `Windows BIOS inventory, computer model: `, `Windows BIOS inventory, BIOS version: `, `Local time: `, `Minutes since Windows started: ` and `Made by: ` with `Command line`, `Save Report` or `Quick save`.
- Windows device fields: `Windows port: `, ` - driver: `, ` - class driver: `, ` - upper filter: `, ` - status: `, ` - problem: `, ` - status unavailable`, ` - configuration flags: `, ` - DevLoader of the PS/2 mouse: `, ` - DevLoader: `, ` - start type: ` and ` - service state: `.
- Device protocols and routes: `Unknown protocol`, `PS/2`, `PS/2 IntelliMouse`, `PS/2 Explorer`, `PS/2 Synaptics`, `PS/2 ALPS`, `PS/2 ELAN`, `PS/2 TrackPoint`, `SMBus`, `SMBus RMI4`, `SMBus ELAN`, `I2C HID`, `I2C HID touch pad`, `I2C HID mouse`, `I2C HID keyboard`, `I2C HID touch screen`, `I2C HID pen`, `USB HID`, `USB HID touch screen` and `Serial touch screen`. The state labels in record 0006, section 12, also have `Unknown state`; the driver and reason separators are ` (RDCHID.VXD) - ` and ` - Why: `.
- Device evidence fields: `Device index: `, `Model: `, `PNP id: `, `ACPI path: `, `Function: `, `Protocol: `, `Route: `, `Capabilities: `, `Contacts: `, `Buttons: `, `Width (0.1 mm): `, `Height (0.1 mm): `, `X minimum: `, `X maximum: `, `Y minimum: `, `Y maximum: `, `X units/mm: `, `Y units/mm: `, `Firmware 1: `, `Firmware 2: `, `Firmware 3: `, `Firmware 4: `, `Companion: `, `Companion address: `, `Companion PCI location: `, `PCI location: `, `PCI id: `, `Bus address: `, `Interrupt: `, `ACPI state: ` and `Recovered PS/2 aux bytes: `.
- Refusal headings and fields: ` (current start)`, ` (from an earlier start)`, ` - Refusal cleared.`, `Driver version: `, `Uptime (ms): `, `Step: `, `Reason: `, `Status: `, `Detail: `, `Detail 2: `, `Flags: `, `Attempt: `, `Waited (ms): `, `Wait limit (ms): `, `PCI class: `, `Bus speed (kHz): `, `HID ids: `, `HID version: `, `PS/2 id: `, `Evidence value `, `PNP HID: `, `PNP CID: `, `Record bytes` and `Overwritten records: `.
- Refusal steps: `Cleared`, `Setting`, `Coexistence`, `Platform`, `Controller`, `ACPI`, `Resources`, `Identify`, `Protocol`, `Handoff`, `Power`, `System` and `Other`.
- Refusal reason wording alongside record 0006, section 4.4: `the platform's I2C interface is too old` (replaced in the client's views by `the platform's I2C interface cannot be read` (draft), since reason 11 also covers a newer version and a short table), `controller not found on PCI`, `could not open the controller`, `cannot tell which controller owns the device`, `ACPI evidence incomplete`, `ACPI device list full`, `ACPI says the device is absent`, `HID descriptor address unknown`, `invalid HID descriptor`, `HID reset failed`, `HID setup failed`, `no PS/2 device answered`, `PS/2 reset failed`, `PS/2 protocol unsupported`, `PS/2 protocol lost`, `SMBus host not found`, `SMBus disabled by firmware`, `SMBus pad id unknown`, `SMBus pad model unsupported`, `SMBus pad did not answer`, `PS/2 side did not release the pad`, `pad in its boot loader`, `no sensor function on the pad`, `no touch collection`, `could not set device mode`, `serial device did not answer`, `lower driver did not start`, `could not connect the interrupt`, `could not connect the class driver` and `unknown reason`.
- Driver labels: `Unknown driver`, `RDCHID.EXE`, `RDCHID.386`, `RDCHID.VXD`, `RDCPS2.SYS`, `RDCSMB.SYS`, `RDCHIDI.SYS`, `RDCTOUCH.SYS`, `RDCTSER.SYS`, `rdcps2`, `rdcsmb`, `rdchidi`, `rdchidc`, `rdctouch`, `rdcutpad`, `platps2`, `platsmb`, `platnt`, `plathidi` and `plati2c`.
- Driver and log fields: `File: `, `File: RDCHID.VXD`, `File version: `, `Version: `, `State: loaded`, `Service state: `, `Start type: `, `Start type: Windows device initialization`, `Platform: PLAT.VXD`, ` log level: `, `Log flags: `, `Start head full.`, `Ring full.`, `Bytes lost: `, `Start head` and `Ring (oldest first)`.
- Coexistence fields: `SYSTEM.INI mouse.drv: `, `SYSTEM.INI mouse: `, `SYSTEM.INI PLATDRV options: ` and ` Start: `.
- Settings and privacy marks: `<unreadable>`, `<unsupported value type>`, `<private field>`, `%USERPROFILE%`, `%SystemRoot%`, `%SystemRoot%\`, `<user>`, `<computer>`, `<domain>`, `<network path>`, `<path>`, `<address or identifier>` and `?` for a control byte.
- Snapshot headings: `PS/2 identify`, `PS/2 queries`, `8042 state`, `PS/2 protocol state`, `PS/2 packets`, `SMBus RMI4 queries`, `SMBus ELAN queries`, `SMBus host state` and `SMBus reports`.
- Snapshot fields and messages: `Driver device index: `, `Log level: `, `State: `, `Identity: `, `8042 status byte: `, `Aux interrupt evidence: `, `Host status: `, `Host configuration: `, `Host notify: `, `Operation `, `, address `, `Report `, `Skipped unknown block: `, `Some start queries did not fit.` and `Withheld below log level 2.`.
- Quick save list labels: ` - report`, ` - settings`, ` - decoded snapshot`, ` - raw snapshot` and `README.TXT - this list`. The report reminder follows record 0006, section 12.

## 13. What this amends

- Record 0006, 3.2, 3.5, 8.1 and 12: three log levels in place of five (maintainers' decision 3, section 15); the level control's note and the report's level line follow (section 12).
- Record 0006, 4.4: reason 34 (step 6), `no interrupt from the PS/2 mouse port`; reason 56 (step 6), `serial touch would use the debug copy port` (`DETAIL` the port).
- Record 0006, 8.1 and record 0001, 12.4: the control codes are numbered here, in `CTL_CODE` form, for every system (record 0006 left them to task 2.5).
- Record 0006, 6.1 and 6.3 and tasks 5.3, 5.7, 5.9: the Devices page, the log viewer and the saves move into the first release (maintainers' decision); the other pages stay with 5.7. The report is one text file (`/report <file>`), not a folder; the folder with the zip is the quick save (`/quicksave`), which also holds the snapshot; `/snapshot` is new (section 10).
- Record 0006, 8.1: a fifth control function, Get snapshot (section 10.4); the codes of every function are numbered in section 8.4.
- Record 0006, 6.1 and 6.4 and section 12: the button, menu and file names of section 10 replace those of 6.1, 6.3 and 12 on 95 to 7 and NT 3.51 and 4.0; the DOS program of 6.2 is unchanged.
- Record 0001, 12.1: the setting `Ps2Poll` (95, 98 and Me; other systems say "Not available on this version of Windows." until they have it).
- Record 0001, 7.4: the service table, its contexts and the control codes fix what 7.4 left open.
- Record 0001, 7.7, condition 3: with a `mouse.drv` other than Windows' own (PLATMOU.DRV is refused, section 4), the installer installs the VxD without the mouse driver in place of refusing (section 5); the pointer-source contract is owed before rdc-usb-dos's Phase 7 (9x) and before winhid's DOS stage (DOS and 3.x), not before Stage 3.
- Record 0001, 7.7, condition 2: the VxD repeats the installer's skew check at run time, and refuses to start its I2C client beside the platform's in-tree one (section 6).
- Record 0001, section 14: sections 4 and 11 cover the 9x Step A SMBus binding rules and upgrade checks. Section 11 also specifies the service index 2 guest checks.

## 14. What remains outside this record

- **Owed by rdc-usb-dos:** the pointer-source registration call and mailbox source id (section 5); on 95, 98 and Me, a way for a Windows program to ask whether its DOS driver is resident. Until it exists the report's coexistence section says that the presence could not be determined and is listed as incomplete.
- **Owed by the NT packages (record 0008):** the Start values their installer saves for the platform's input services. Until they are saved the report shows the current values only.
- **Owed by winhid code:** prevent stale pointer motion when `RDCMOU.DRV` registers again (section 2). Accepted platform reports can accumulate relative motion and wheel deltas, or leave an absolute position pending, while the callback is absent. A later registration can receive that old input.
- **Platform compatibility.** Guarded `PLATUNIN` builds restore only PLAT-owned PS/2 bindings (section 4). `WIN_VERSION` 0122h defines INTREE_I2C, and winhid keeps its own I2C client off until the running image reports a valid capability word with BUS set and INPUT and INTREE_I2C clear (section 6).
- **Owed by the platform:** the Version 1 size-advertised suffix implementation when a client requires it (section 7); the file versions and capability words for the removal steps (below); the removal branch (task 3.7) and the interim client's use of `HID_Pointer_Deliver` (platform record 0006, section 7).
  - **Step A.** `PLAT.VXD` 0.2.0.0 is the first build without the platform's PS/2 and SMBus input drivers or the `PLATMOU.DRV` route. The platform package removes its SMBus PCI class row at this step (section 4). The build reports 80000012h and still runs the in-tree I2C client, which delivers through `HID_Pointer_Deliver`. Setup compares this file version as `first_reduced` (section 4). Bit 4 keeps winhid's I2C client off at run time (section 6).
  - **Step B.** `PLAT.VXD` 0.3.0.0 is the first build without the in-tree I2C client. It reports 80000002h with bit 4 clear.
- The other pages of the settings program (task 5.7), `RDCHID.386` and the DOS core (deferred).
- Stage 4 proves the direct I2C HID VxD route on 95, 98 and Me under record 0001 sections 14 and 20.2.

## 15. Maintainers' decisions

1. `RDCHCF32.EXE`: "Full GUI now": the Devices page and the log viewer in the first release, with the command line kept; and, modelled on rdc-usb-windows' USB Tree: Save Report writes one text file; Save Snapshot writes a set of files per device, an earlier set never overwritten; Quick save writes the report and the snapshot into a new folder with no question, plus a zip of it on XP and later; the switches are `/report <file>`, `/snapshot [<folder>]`, `/quicksave`, `/log [<file>]` and `/settings [<file>]`; the program behaves the same on 95 to Me, 2000 to 7 and NT 3.51 and 4.0 (section 10). These replace record 0006's answer to its question 2 ("A folder on every system").
2. A PS/2 mouse port without its interrupt: "Detect, explain; polling opt-in": detect it, say so in the log, the refusal record and the report, and offer the polled mode as an opt-in setting with a lower pad rate, documented as unproven on real hardware, off by default (section 9).
3. `DebugLevel`: "0-2 only": three levels, matching rdc-usb-windows: 0 off, 1 normal (the default; errors and information), 2 diagnostic (also protocol steps, retries, state changes and per-report pointer and touch lines); keyboard data is never logged. Record 0006, 3.2 is amended to match (section 13).
