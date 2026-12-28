# 0004: one driver per function

Status: agreed (the maintainers' decisions of sections 1 and 10, the record
under the blanket agreement after an independent review). Amends records 0001, 0002 and 0003 where section 8 says. Its SD reader parts
are replaced: SD card readers live in rdc-mmcwin, and those parts are history.

## 1. What this record decides

Records 0001 and 0002 put every module into one host per line: `platnt.sys`
on Windows NT, `PLATDRV.SYS` with `PLAT.386` and `PLAT.VXD` on DOS and the 9x
line. The maintainers asked whether the functions can be separate driver
files, so that users install only what they need, and decided (maintainers:
"I2C can be own driver then. PS/2 separate. etc."):

- the I2C controller is a driver of its own, with what only it needs (the
  ACPI resources and the GPIO interrupts), and the I2C clients sit on it;
- HID over I2C and the touch pad drivers are separate drivers on top of it;
- PS/2 is a driver of its own;
- the card readers and the other functions likewise;
- each is installed and removed on its own; shared code is linked into each,
  and a small core exists only where two drivers must share one piece of
  hardware.

This record says how, for Windows NT 3.1 to 4.0, Windows 2000, XP and XP x64
(section 3), and for DOS, Windows 1.x to 3.x and 95, 98, ME (section 4); what
the functions share and how they coexist (section 5); install and removal
(section 6); tests (section 7); what it replaces in the agreed records
(section 8); the order of work (section 9).

## 2. The functions

| Function | Modules (this repository) | NT image | 9x pair | Shares hardware with |
|---|---|---|---|---|
| PS/2 keyboard, mouse and touch pads | `ps2nt` (`ntps2.c`, `wdmps2.c`, `ps2pad.c`); `ps2tp` | `platps2.sys` | `PLATPS2.MOD`, `PLATPS2.VXD` | SMBus touch pads (a pad that speaks both) |
| SMBus host and touch pads | `smbtpnt` (`smbus.c`, `smbtp.c`, `smbtpdec.c`); `smbtp` | `platsmb.sys` | `PLATSMB.MOD`, `PLATSMB.VXD` | PS/2 (the same pad) |
| I2C controller | the controller part of `i2chidnt` and `i2chid` (DesignWare, LPSS and AMD, the ACPI walk, GPIO), `common/winusbnt` `acpi.c`, `aml.c` | `plati2c.sys` | `PLATI2C.MOD`, `PLATI2C.VXD` | its clients |
| HID over I2C | the HID part of `i2chidnt` and `i2chid` | `plathidi.sys` | `PLATHIDI.MOD`, `PLATHIDI.VXD` | the I2C controller (a client of it) |
| SD card readers | `sdhcint`, `rtsxpcint`, `storage/sdcard`, the block layer | `platsd.sys` | `PLATSD.MOD`, `PLATSD.VXD` with `PLAT.PDR` | none |
| PCI resources above 4 GB | `pcirelocnt`; `win4g` | NT 3.1 to 4.0 only: in each driver for its own functions; the global move `platrel.sys` | in the DOS core; `WIN4G.VXD` | every PCI function |

The touch pad engine (`ptp.c`), the HID report parser and translation
(`hidparse.c`, `hidin.c`), the OS layer and the helpers are linked into each
driver that uses them; each driver keeps its own engine state and its own
settings.

`i2chid.c` (NT) and `i2c.c` (9x) each hold both the controller and the HID
client today. Each is split into a controller part and a HID part by
adaptation commits of their own; the HID part reaches the controller only
through the bus interface of section 5.2.

## 3. Windows NT

### 3.1 Images and what each links

Every image is built from the same host sources: `ntos.c` (the OS layer, each
image reading its own `Services\<name>\Parameters`), `platutil.c`, and a
common `ntmain.c` that takes a per-image table of entries (init, worker
service, poll, suspend, resume, shutdown) in place of today's fixed calls.

The input images (`platps2.sys`, `platsmb.sys`, `plathidi.sys`) also link
`ntinput.c`, `hidparse.c` and `hidin.c`. `ntinput.c` today calls the PS/2
module directly for the keyboard LEDs, the typematic rate and the mouse's
wheel and buttons (`NtPs2SetLeds`, `NtPs2SetTypematic`, `NtPs2MouseWheel`,
`NtPs2MouseButtons`); it gets an operations table filled by each image
(`platps2.sys` points it at `ntps2.c`; the others at `hidin.c` or at nothing),
so no image links a module it does not carry. `ntinput.c` already takes the
first free `\Device\KeyboardPortN` and `\Device\PointerPortN`, and `kbdclass`
and `mouclass` serve several ports (`ConnectMultiplePorts`).

| Image | NT 3.1 to 4.0 | 2000, XP, XP x64 |
|---|---|---|
| `platps2.sys` | serves the i8042 in place of a disabled `i8042prt` (`ntps2.c`), keyboard and pointer ports | upper filter of `i8042prt`'s mouse (`wdmps2.c`) |
| `platsmb.sys` | the SMBus hosts of bus 0 and their pads; pointer port | function driver of the SMBus function (`PCI\CC_0C05`); a `Mouse` child for `mouclass` |
| `plati2c.sys` | the LPSS and AMD I2C controllers, PCI and ACPI-only; the bus interface (5.2) | function driver of each controller's devnode, and bus driver of one child per HID over I2C device it finds in ACPI (`PLATI2C\HID&...`) |
| `plathidi.sys` | binds to `plati2c.sys` through the bus interface; keyboard and pointer ports | function driver of the `PLATI2C\HID` children; `Keyboard` and `Mouse` children for `kbdclass` and `mouclass` |
| `platsd.sys` | the SDHCI and Realtek readers, the block layer, the virtual SCSI port (`ntscsi.c`) | function driver of the reader (`PCI\CC_0805`, Realtek ids); its disk children |
| `platrel.sys` | the global move (WINUSB's `UsbPciRelocateAll`), only when asked for | not built |

**Resources and relocation.** On NT 3.1 to 4.0 each PCI function driver
claims a function's BARs with `IoReportResourceUsage` before it writes to it,
as `platscan.c` does now, and moves a BAR above 4 GB below only once it owns
the function (record 0002's `PciReloc` 1, now per driver); `PciReloc` 2
becomes `platrel.sys`. On 2000, XP and XP x64 no image moves a BAR or a
bridge window: each maps only the resources its `IRP_MN_START_DEVICE` gives
it, with the FCH exception below. A function above 4 GB on 32-bit Windows
is answered as record 0002
section 1 says (`UsbPciRelocateBar` answers 0, the module skips the
function, logged; XP x64 maps it).

#### FCH ranges on 2000, XP and XP x64

The FCH SMBus function has no BARs, so START_DEVICE gives it no ranges.
platsmb uses the same permanent claim as on NT 3.1 to 4.0, with
IoReportResourceUsage in the driver's own resource map and conflict
override disabled. It prefers the PM memory window at FED80300h when
ACPI MMIO decode is enabled on SB800, Hudson or KERNCZ. The indexed PM
ports 0CD6h/0CD7h are the fallback when that decode is disabled or
unavailable. After decoding the SMBus base through the claimed PM
window, it replaces the provisional claim with one covering PM, the
decoded 32-port SMBus block and the IMC index/data ports when required.
A PNP0C02 motherboard reservation may cause a conflict. If the PM
memory claim is refused, platsmb tries the indexed PM ports. If neither
PM range is usable, or the complete claim is refused, platsmb logs and
skips the controller. The devnode still starts.

The driver maps the claimed ranges with HalTranslateBusAddress and
MmMapIoSpace as on the NT path. IMC notifications around transfers stay
as described in record 0002. Function stop, remove and surprise removal
release the claims. Sleep retains the claims and D0 reuses them while
the original decode is available. A changed SMBus base or PM access mode
requires a fresh probe if the original decode does not return.

Indexed PM access raises IRQL and saves and disables interrupts for each
index/data pair. On the indexed path a cached PortSel avoids a PM access
when the requested selection matches the last one. On the memory path
and when the indexed cache misses, the driver reads the live byte to
preserve the other bits. The cache is invalidated on probe and decode
revalidation, including after releasing any retained hand-off on resume.
Neither the resource claim nor the SMBus hardware semaphore excludes
acpi.sys or SMM from PM access. AML on another CPU or SMM can still
interleave an indexed pair. Firmware can also change the selector
behind the cache or race the MMIO byte read-modify-write.

### 3.2 Load order

- **NT 3.1 to 4.0.** `platrel.sys` is a boot-start service (`Start=0`) in
  `Boot Bus Extender`. The group choice is unverified on these releases.
  If `ServiceGroupOrder\List` omits it, platrel runs after the listed
  boot groups, including `SCSI miniport`.
  `platsd.sys` is boot-start in `SCSI miniport`, as WINUSB registered
  `winusbnt` (`src/nt/tools/usbinst.c` 535-551), so its port exists before
  the disk class driver looks. The storage installer sets a tag. Its
  install procedure appends the tag to the existing `GroupOrderList` value
  after the listed stock boot miniport tags. During shutdown the port and
  worker keep serving the filesystem flushes through power-off.
  `plati2c.sys` is system-start (`Start=1`) in
  `Base`, which the service group order puts before `Pointer Port`.
  `platps2.sys`, `platsmb.sys` and `plathidi.sys` are system-start in
  `Pointer Port`, before `kbdclass` and `mouclass` connect. No order is
  needed between `platps2.sys` and `platsmb.sys`, nor any `GroupOrderList`
  entry: whichever starts second connects to the other (5.3).
- **2000, XP, XP x64.** Plug and Play starts each function driver on its
  devnode; `plathidi.sys` starts on a child only after `plati2c.sys` has
  created it, and its HID start runs only once the controller's start has
  finished. Record 0002 section 5's root device and its 30-second barrier
  are replaced by section 3.4 here.

### 3.3 Settings

Each image reads its own `Services\<name>\Parameters`: `platps2` `Ps2`,
`Ps2Touchpad` and the touch pad settings; `platsmb` `Smbus`, `SmbusTouchpad`
and the touch pad settings; `plati2c` `I2cHidAml`, `I2cHidGpio`; `plathidi`
the touch pad settings; `platsd` `DisableSd`, `SdBrokenCd`; each `DebugLevel`,
and on NT 3.1 to 4.0 `PciReloc` (0 or 1). The ownership lists (`I2cOwned`,
`SmbOwned`, record 0002 section 5) are filled by `plati2c.sys` and
`platsmb.sys` for their own modules.

### 3.4 Plug and Play and power on 2000, XP and XP x64

- **Devices and state.** Each image keeps its modules' global state, as the
  modules are written, and each devnode its own instance: `ntinput.c`'s
  keyboard and pointer state (`Kbd`, `Mou` today) becomes one port object per
  `Keyboard` or `Mouse` child, so two HID devices, or a HID device and a
  pad, each have their own connection to `kbdclass` and `mouclass`.
- **Children and binding.** Each input image enumerates its own children with
  its own hardware ids (`PLATHIDI\Keyboard`, `PLATHIDI\Mouse`,
  `PLATSMB\Mouse`), no compatible ids, and the INF of section 6 names that
  image's service as their function driver, with `kbdclass` or `mouclass`
  above, as record 0002 section 5 has it for one image. The SD function
  creates a removable `FILE_DEVICE_DISK` PDO per initialized socket with
  hardware ID `PLATSD\Disk` and compatible ID `GenDisk`. The stock disk
  class binds the disk PDO and issues SRBs to its block slot.
- **Start.** A function device's `IRP_MN_START_DEVICE` records its
  resources; the image starts its modules when every devnode its INF matches
  in the system has started, or 30 seconds after its first start, whichever
  is first (record 0002's barrier, per image and over its own candidates);
  a devnode that starts later is used at the next boot, logged.
- **Stop and remove.** The modules have no per-device removal. A started
  device refuses `IRP_MN_QUERY_STOP_DEVICE` and `IRP_MN_QUERY_REMOVE_DEVICE`
  while its image has modules running (as WINUSB refused them for a
  controller in use); removing or disabling a function therefore takes
  effect at the next boot, which the installer says. `plathidi.sys`'s
  children are removed before `plati2c.sys`'s device. A surprise removal
  stops that image's worker and modules, logs it and asks for a restart; it
  does not stop other images. The SD role has per-controller stop and
  removal. It releases the controller's slot claims and resources with
  the worker serialized, and other controllers keep serving. A stopped
  controller can bind its existing socket PDOs to fresh claim generations
  on restart. Only surprise removal marks a child missing. Parent REMOVE
  deletes all remaining children.
- **Power.** On a system sleep each image pauses its worker before its
  devices power down; `plathidi.sys` suspends its HID devices (`_PS3` through
  the bus interface) before `plati2c.sys` suspends its controllers, which
  Plug and Play's order of children before parents gives. Resume is per
  device, not per image: `plati2c.sys` resumes each controller in that
  controller's own return to D0, and `plathidi.sys` resumes each HID device
  in that device's own return to D0, which Plug and Play sends only after
  its parent controller is in D0; so the split of `i2chid.c` (section 2)
  also splits record 0002's `I2cHidSuspend` and `I2cHidResume` into a
  controller entry and a per-device client entry. A HID device whose
  controller's interface still answers not-ready is retried at the next
  worker pass, not removed. The other modules' suspend and resume entries of
  record 0002 section 5 are called by the image that carries each module,
  once that image's devices are back in D0.

## 4. DOS, Windows 1.x to 3.x, 95, 98, ME

### 4.1 Core and function modules

On this line the functions share the pointer's way out (the `mouse.drv`
slot, the mailbox, the VxD's callback into `PLATMOU.DRV`, the 8042 injection
queue), the DOS drive letters and the hand-over at Windows start; those are
hardware and system interfaces two functions must share, so they stay in a
small core:

- `PLATDRV.SYS` (DOS, Windows 1.x to 3.x real and standard mode): the 32-bit
  loader, INT 2Fh (the multiplex id found by its answer), the 1605h and 1606h
  hand-over, the INT 08h and 28h poll, the drive letters and CDS (`blk.c`),
  the 8042 injection queue and the INT 15h C2h tracking, the mailbox, and the
  move of PCI resources above 4 GB at DOS boot (idempotent).
- `PLATCORE.BIN`: the core's 32-bit part (pool, PCI, ACPI tables, the pointer
  port, the block port, the module loader, the table of claimed functions and
  the pad owner state).
- `PLAT.386` and `PLAT.VXD` (id 6D41h, record 0001 section 11): the same core
  under Windows 3.x enhanced mode and 95, 98, ME.
- `PLATMOU.DRV`, `PLATMO12.DRV`, `PLATWHL.EXE`: the one mouse driver, the
  pointer port's client, installed with the first pointer function and
  removed with the last; `PLAT.PDR` with the first storage function.

Each function is a pair built from the same sources: a `.MOD` (a 32-bit image
loaded by `PLATDRV.SYS`, with a header of the core's interface version and its
entries: init, poll, irq, shutdown, resume) and a `.VXD` (95, 98, ME; static
`.386` on 3.x), as section 2's table names them. Shared code (`winlib`, the
gesture engine, `hidmouse.c`) is linked into each module that uses it.

### 4.2 Load order

- **DOS:** `PLATDRV.SYS` loads `PLATCORE.BIN`, then the modules named on its
  line (`/M:PS2,I2C,HIDI,SMB,SD`, or with no `/M:` every module beside it); the
  core refuses a module of another major interface version. It calls them in
  a fixed order: I2C controller before HID over I2C, SD last; shutdown and
  resume in reverse and forward order around the hand-over.
- **Windows 3.x enhanced mode:** `PLAT.386` static and first (`Init_Order`);
  each function `.386` static with an undefined device id, registering with
  the core at `Device_Init`.
- **95, 98, ME:** `PLAT.VXD` static; each function VxD is the DevLoader of its
  devnodes: the PS/2 mouse (`PLATPS2.VXD`), the I2C controller's PCI or ACPI
  devnode (`PLATI2C.VXD`, which creates one child per HID over I2C device,
  DevLoader `PLATHIDI.VXD`), the SMBus function (`PLATSMB.VXD`), the reader
  (`PLATSD.VXD`, card disk children with port driver `PLAT.PDR`, record 0003
  section 4). Sibling devnodes start in either order, so no function depends
  on another having started (5.3). A dynamically loaded function VxD unloads
  only when it holds no IRQ, hook, timer or pending event and, for
  `PLATI2C.VXD`, no client holds its interface (5.2); the core does not
  unload while a module is registered.

## 5. What the functions share, and coexistence

### 5.1 Input

On NT each input driver delivers its own reports through its own port
devices (3.1) and children (2000, XP). On the 9x line the reports go through
the core's pointer port, which is shared, so it keeps a source per pointer
device, not per module: `i2c.c` serves up to four HID devices, and a pad and
a mouse may sit behind one module. A module opens a source for each pointer
device it starts and closes it when the device stops; the core keeps each
source's button state and delivers the union of all sources' buttons with
each report, so a release from one device does not release a button another
device holds; closing a source releases its buttons. The modules call
`plat_mouse` and `plat_mouse_abs` without a device today (`core.h` 69-81), so
an adaptation commit per module (`i2c.c`, `ps2tp.c`, `smbtp.c`) passes the
device's source through to the core (new calls taking a source first, the
old ones kept for a single-device caller); `plat_key` needs no source. Reports are delivered in
arrival order, a press and its release never merged, by the path of the
system and mode (record 0001 section 4). `PLATMOU.DRV` still sees one source.

### 5.2 The I2C bus interface

`plati2c.sys` and `PLATI2C` offer their clients one interface: the bus calls
of `i2cbus.h` and of the controller part of `i2chid.c` today (open a target
address on a controller, write, read, write then read), the device's ACPI
methods evaluated on its behalf (`_STA`, `_CRS`, `_DSM`, `_PS0`, `_PS3`), and
its GPIO interrupt and reset lines.

- **Getting it.** On NT 3.1 to 4.0 a client opens `\Device\PlatI2c` with
  `IoGetDeviceObjectPointer` (an NT 3.1 export) and gets the table by an
  internal IOCTL; on 2000 and XP by `IRP_MN_QUERY_INTERFACE` on its child, as
  an `INTERFACE` with `InterfaceReference` and `InterfaceDereference`; on the
  9x line through the core's module table. The table carries a size and a
  version; a client refuses a smaller one. WDM exposes only the child
  PnP interface, so there is no named control device.
- **AML on 2000, XP and XP x64.** Controller _PS0 and _PS3 belong to
  acpi.sys when \Driver\ACPI is present, including for PCI companions.
  On a non-ACPI HAL only PCI controllers bind, and plati2c runs their
  companion _PS0 and _PS3 privately when the methods exist.
  The WDM drivers issue no private _INI calls. The HID device's _PS0,
  _PS3 and _DSM can still run privately because its firmware ACPI devnode
  is never started by acpi.sys. The private interpreter's AML mutex
  operations provide no exclusion against acpi.sys. Both can still touch
  shared operation regions concurrently, and field read-modify-write
  operations can lose updates. NT 3.1 to 4.0 keeps its existing AML policy.
- **Lifetime.** Every client holds a reference while it may call the table
  and drops it at its stop, removal or shutdown; the controller counts them.
  On NT 3.1 to 4.0 no image unloads (record 0002). On 2000 and XP the
  controller's device is not removed while a reference is held, and its
  children (the clients' devnodes) are removed first. On the 9x line
  `PLATI2C` does not unload while the count is not zero.
- **Requests and states.** The controller serialises transfers per
  controller; a client never touches controller registers. A call made while
  the controller is stopped, suspended or removed fails at once with a
  not-ready status; a suspend waits for the transfer in flight to finish (or
  times it out and resets the controller, as the module does after a failed
  transfer) before the controller powers down, and no transfer starts until
  its resume has finished.

### 5.3 The pad that speaks PS/2 and SMBus

A Synaptics or ELAN pad found on PS/2 can be driven over SMBus. Today
`ntps2.c` calls `SmbusTouchpadTakeOver` (`ntps2.c` 239) with its own PS/2
command callbacks (`SMB_PS2_IO`, `smbtp.c` 1043), through which `smbtp.c`
identifies the pad and switches it to SMBus mode; on the 9x line `ps2.c`
passes the pad's kind and address to `smbtp_start` (`ps2.c` 83). Split, the
two drivers keep that protocol through an interface between them:

- **Connecting.** Each offers an interface (`\Device\PlatPs2` and
  `\Device\PlatSmb` on NT 3.1 to 4.0; the core's module table on the 9x line).
  At its init each driver looks for the other's; whichever starts second
  connects, and the first is told by a callback in the interface, so the
  hand-over happens in either order.
- **States.** The pad is PS2 (the PS/2 driver decodes it), HANDING, SMBUS (the
  SMBus driver drives it) or RETURNING. Only the PS/2 driver moves it from PS2
  to HANDING: it stops decoding the pad's packets, holds the aux port for the
  SMBus driver, and calls the SMBus driver's take-over entry with its PS/2
  command callbacks, which run on the PS/2 side under its aux port lock. On
  success the pad is SMBUS; on failure the PS/2 driver resets the pad to its
  PS/2 mode and it is PS2 again.
- **Giving back.** When the SMBus driver stops driving the pad (it stops
  answering, a resume fails, record 0002 section 5, or the SMBus driver
  shuts down) it moves it to RETURNING and calls the PS/2 driver's give-back
  entry, which resets the pad to PS/2 and decodes it again (PS2).
- **Without the SMBus driver** the pad stays PS2.
- **2000, XP, XP x64:** there is no hand-over, as in WINUSB: `platsmb.sys`
  takes only pads already in SMBus mode (record 0002 section 2), and the PS/2
  filter does not connect to it.

### 5.4 GPIO

`gpio.c` maps the GPIO controller's registers from ACPI and, on Intel parts
where the firmware hides it, reads the P2SB function (`gpio.c` 62). The GPIO
pins belong to `plati2c.sys` and `PLATI2C` only after they claim them:

- **NT 3.1 to 4.0:** the GPIO controller's register window is claimed with
  `IoReportResourceUsage` before it is mapped. The hidden P2SB path is
  modeled with the NT 3.1 CF8/CFC configuration cycles. After claiming the
  aperture, it unhides the bridge, reads the BAR and hides it again at
  once. Unhide is unverified on NT 3.5 through 4.0, where the HAL can
  refuse writes to a function that reads as absent. If the GPIO window is
  unavailable, the controller's devices run without GPIO (interrupt
  lines polled, reset lines left as the firmware set them, as
  `I2cHidGpio` 0 does today), logged.
- **2000, XP, XP x64:** plati2c takes GPIO windows from the ACPI resources
  and claims them with driver-level IoReportResourceUsage before mapping.
  This fits systems with no other owner of the GPIO block. plati2c has no
  GPIO devnode function driver or separate GPIO D0 gate, and leaves P2SB
  hidden. It relies on firmware keeping the claimed window accessible while
  the I2C controller is active. The claim is advisory and gives no
  exclusion against firmware; a PNP0C02 reservation may be reported as
  a conflict. If Windows refuses a claim, plati2c rolls back the GPIO
  mappings and claims made while opening that GPIO controller. Its
  devices fall back to polling with reset lines left as configured.
  The refusal never fails a devnode start. Shutdown releases the
  remaining mappings and claims.
- **9x line:** through the core's table of claimed functions and windows, the
  same rule.

### 5.5 Coexistence with other drivers

One driver per PCI function and per controller: on NT 3.1 to 4.0 by the BAR
claim (3.1), on 2000 and XP by the INF match, on the 9x line by the DevLoader
and, in DOS and 3.x, by the core's table of claimed functions, which each
module fills at init. A pointer function does not start beside WINUSB's own
driver (record 0001 section 6; record 0002 section 7), each per function.

## 6. Install and removal

Installing a function takes effect at the next boot; so does removing one
(3.4: a running function is not stopped in place).

- **NT 3.1 to 4.0:** copy the per-function SYS and register the service by
  hand with its REG file on NT 4.0 or its REGINI file on NT 3.x. Use
  Regedt32 where REGINI is unavailable. The
  platform manual procedure (`docs/using/nt3-4-install.md` in the
  platform repository) covers install and removal,
  the start types and groups of section 3.2, the SD miniport tag, and
  restoring shared input settings after the last driver that uses them.
  Install the I2C controller before its HID client and remove the client
  first. For PS/2, give the i8042 to platps2 by disabling the stock service
  if present, and restore it on removal.
- **2000, XP, XP x64:** use Update Driver / Have Disk with the per-driver
  Plug and Play INFs. `PLATI2C.INF` matches the LPSS and AMD I2C and ACPI ids
  (record 0002 section 5 and section 5.4 here), `PLATHIDI.INF` the controller's
  `PLATI2C\HID` children, `PLATSMB.INF` `PCI\CC_0C05`, and `PLATSD.INF`
  `PCI\CC_0805` and the Realtek ids. The packages include the input child
  bindings of section 3.4. `PLATPS2.INF` installs platps2 as an upper
  filter on the i8042prt PS/2 mouse. Uninstall in Device Manager, removing
  the I2C clients before the controller. Restore the stock binding at the
  next boot.
- **DOS, Windows 1.x to 3.x and the 9x line:** `PLATINST /F:PS2,I2C,HIDI,SMB,SD` (default: what it
  finds; `HIDI` brings `I2C`) installs the core with the first function and
  removes it with the last; per function it adds the files, the `device=`
  line (3.x) and the INF (`PLATPS2.INF`, `PLATI2C.INF`, `PLATHIDI.INF`,
  `PLATSMB.INF`, `PLATSD.INF` with `PLATDSK.INF`), and records the installed
  functions in `[PLATDRV]` of `SYSTEM.INI` and in the DOS line's `/M:`.
  `PLATUNIN /F:` removes one function, with the saved values of record 0001
  section 8.

Release folders under `free/` follow section 10. Add a function image and
its `SHA256.TXT` entry only once the image is complete and guest-read.

## 7. Tests

- Each image links with no undefined symbol and imports only what its
  systems export (`fixpe.py` for NT 3.1 to 4.0; Windows 2000 for the x86 WDM
  images); the link map of each holds only its own modules.
- The host tests of records 0001 and 0002 stay; new: the I2C bus interface
  against a fake controller and a fake client (version and size refusal,
  references, serialised transfers, calls while stopped and suspended, the
  client's ACPI calls); the pad hand-over with each driver starting first,
  without the SMBus driver, a failed take-over and a give-back; the 9x
  pointer port with two devices of one module and of two modules holding and
  releasing buttons; the GPIO claim refused (polling); a HID resume while its
  controller is still resuming (retried, not removed).
- Guest (asked for separately): each function installed alone and removed
  alone on NT 4.0, XP and Windows 98 SE; two input functions together.

## 8. What this replaces in the agreed records

- **0001:** section 3.1's binaries become the core and the function pairs of
  section 4; 3.2's `corent.c` is split into the core's part (pool, PCI scan,
  poll, the pointer and block ports, the module loader) and each module's
  entry, each split an adaptation commit of its own; 3.3's options go to the
  module that reads them (`/NOI2C` becomes not loading `I2C`); section 4's
  pointer path takes the sources of section 5.1; sections 5 and 7 apply per
  module; section 8's install is section 6 here.
- **0002:** section 3's single host becomes the images of section 3 here,
  built from the same files; section 5's root device `ROOT\PLATNT`, its bus
  children, its barrier, its stop, remove and surprise-removal rules and its
  power sequence are replaced by section 3.4 here (the module suspend and
  resume entries and the ownership lists stay); section 6 builds every image;
  section 7's load and install are sections 3.2 and 6 here; its coexistence
  is section 5.5 here; the order of work continues at section 9 here.
- **0003:** section 3's entry glue moves from `corent.c` into `PLATSD`'s init
  and poll; the shim, the block layer, media change and the request contract
  are unchanged, including its non-removable readers: removing `PLATSD`
  takes effect at the next boot (section 6).
- Work done stays: the arrivals, reductions, tests and the single-image
  builds are the starting point; the split refactors them, and each line's
  single image is kept building until its split images pass the same tests.

## 9. Order of work

On NT (record 0002's work continues here):

1. The common `ntmain.c` with a per-image entry table, `ntinput.c`'s
   operations table, `build.py` building several images from one list;
   `platps2.sys` and `platsmb.sys` with the pad interface of 5.3 (NT 3.1 to
   4.0).
2. `i2chid.c` split into its controller and HID parts (adaptation commits);
   `plati2c.sys` with the bus interface and the GPIO claim, and
   `plathidi.sys` on it.
3. `platsd.sys` (record 0002 step 3); `platrel.sys`.
4. The WDM side of each applicable image (section 3.4) and the per-driver
   Plug and Play INFs (replaces record 0002 step 4). Provide and document
   the manual NT 3.1 to 4.0 install and removal in section 6.

On DOS and the 9x line: record 0001's single host first (its order of work),
then the core and module split with the pointer sources, the `i2c.c` split,
the per-function `PLATINST`, and record 0003's `PLATSD`.

## 10. Decided by the maintainers

1. **DOS modules.** One core and a `.MOD` module per function, loaded by
   `PLATDRV.SYS`, as section 4 says (maintainers: "Core + .MOD modules"); not
   a DOS driver per function.
2. **Names.** `platps2`, `platsmb`, `plati2c`, `plathidi`, `platsd`,
   `platrel` on NT, and the 9x pairs of section 2, as proposed (maintainers'
   decision).
3. **NT installers.** The maintainers decided: "No platinst on Windows
   2000, XP and XP x64. Ship per-driver INFs only, with Update Driver /
   Have Disk and uninstall through Device Manager. Install the i8042prt
   touch pad filter as an INF upper filter on the PS/2 mouse. NT 3.1 to
   4.0 gets no installer either. Copy the SYS and use a REG file on NT
   4.0 or a REGINI file on NT 3.x, with manual removal. PLATINST and
   PLATUNIN stay only on DOS, Windows 3.x and the 9x line."
4. **Release layout.** The maintainers decided: "Use short, lowercase
   per-OS family and per-driver folders, following rdc-usb-windows
   releases/0.1.7.0." The root has `readme.txt`, `SHA256.TXT`, `LICENSE` and
   `LICENSE-docs.md` (added at the first release). Each family includes
   only the driver folders that apply: `ps2/`, `smbus/`, `i2c/`, `i2c-hid/`,
   `sd/`, `pci-reloc/`. Use `pci-4g/` for the 4 GB move on `dos/`, `win1-3/`
   and `95-98-me/`.

   | Family | Systems | NT images and driver folders |
   |---|---|---|
   | `dos/` | DOS | |
   | `win1-3/` | Windows 1.x to 3.x | |
   | `95-98-me/` | Windows 95, 98 and Me (the same PLAT files) | |
   | `nt3-4/` | NT 3.1 to 4.0 | `ps2/platps2.sys`, `smbus/platsmb.sys`, `i2c/plati2c.sys`, `i2c-hid/plathidi.sys`, `sd/platsd.sys`, `pci-reloc/platrel.sys` |
   | `nt-x86/` | Windows 2000, XP and 2003 x86 | `ps2/platps2.sys`, `smbus/platsmb.sys`, `i2c/plati2c.sys`, `i2c-hid/plathidi.sys`, `sd/platsd.sys` (section 3.1) |
   | `nt-x64/` | Windows XP x64 | `ps2/platps2.sys`, `smbus/platsmb.sys`, `i2c/plati2c.sys`, `i2c-hid/plathidi.sys`, `sd/platsd.sys` (section 3.1) |

   `dos/` and `win1-3/` are separate and each is complete on its own.
   Both carry `PLATDRV.SYS`. `win1-3/` adds `PLAT.386`, `PLATMOU.DRV`,
   `PLATMO12.DRV` and `PLATWHL.EXE`. `PLATINST` in each installs only what
   that system needs. The combined `platnt.sys` stays in the source build
   for development and does not ship. Fill `free/` and `SHA256.TXT` only
   when a function image is complete and guest-read.
5. **Manual NT files.** The maintainers decided: "Provide a REG file for
   NT 4.0 and a REGINI file for NT 3.1 to 3.51 for each function, with
   registry-editor steps where REGINI is unavailable." Keep this smaller
   set by dropping the NT 4.0 DefaultInstall INFs, which repeat the
   service registration and copy handled by the manual procedure.
6. **Documentation.** The maintainers decided to carry the install and
   release choices into the roadmap, NT host README and using index.
