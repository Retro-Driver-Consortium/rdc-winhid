<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0034: USB touch pads - one driver for every USB pad (roadmap tasks 8.5 and 8.17)

Status: Proposed

Task 8.5 moves the USB touch pads here; task 8.17 adds the Apple USB trackpads of record 0032. Scope of this record: Windows 95, 98, Me, NT 3.1 to 4.0 and 2000 to 7. DOS and Windows 1.x to 3.x stay in rdc-usb-dos.

## 1. Where the pads are served today

- Windows 98 SE and later: the system's HID drivers bind the pad's interface and read its mouse collection; the pad stays in mouse mode. rdc-usb-function-drivers ships no binding for touch pads there.
- Windows 95 and NT 3.1 to 4.0: rdc-usb-function-drivers plans its HID minidriver (`rdcuhdu.sys`) under its HID class stand-in for release 2, whose report half takes precision touch pads with gestures.
- DOS and Windows 1.x to 3.x: rdc-usb-dos.

## 2. The driver

`rdcutpad.sys`, a WDM HID minidriver under `hidclass.sys` (the form of the game pad driver, record 0020), is the one driver for every USB touch pad:

| Part | Holds |
|---|---|
| `src/core/usbpad` | No operating system calls: recognises the pad from its report descriptor, makes the mode feature report, turns reports into engine calls, queues the engine's output and encodes it as the reports of the presented descriptor. Host tested |
| `src/core/hid/nt/hidparse.c`, `src/core/engine/nt/ptp.c` | The precision touch pad parser and the one gesture engine, unchanged |
| `src/wdm/usbpad` | PnP, power, USB transfers, the HID minidriver requests, the settings, the INF and the build |

`RDCTOUCH.SYS` is not used, so no driver of the first release changes. Record 0032, section 9, recommended the touch pad role of `RDCTOUCH.SYS` (its Q1); this record takes its option (b), and the Apple trackpads of record 0032 are a family of this driver (`src/core/usbpad/uapple.c`), untried, with their ids in INFs of their own.

The presented device is a relative mouse (five buttons, X, Y, wheel, AC Pan) and, only when `TouchpadPinch` is 1, a keyboard collection through which pinch zoom holds Ctrl.

## 3. Start

1. The interface must be class 3 (HID) with an interrupt IN endpoint. The driver selects only its own interface.
2. `GET_DESCRIPTOR(Report)`. The pad is taken as a touch pad when the descriptor has a precision touch pad layout with an Input Mode feature (`HidParsePtp`). A device without one that has a relative mouse collection is served as a plain mouse, so a wrong binding leaves a pointer. A device with neither is refused. So is an interface that also has input this driver would drop: a keyboard, or on Windows 98 to 7 any collection that is not a touch pad, its configuration, a mouse or vendor-defined. Keys count as a keyboard in whatever collection they are, but a vendor-defined one. The system's own driver keeps it.
3. `SET_IDLE` 0, then `SET_REPORT` of the Input Mode feature with the value 3 (touch pad). The order follows USBWIN 1.3's attach.
4. The interrupt IN is kept armed, one transfer at a time: a pad may spread its fingers over several reports, whose order the engine needs. A report with the touch report's ID goes to the engine. A report of the descriptor's mouse collection is passed on as pointer input, so a pad that refuses or forgets the mode still moves the pointer. A failed `SET_REPORT` therefore does not fail the start; it is repeated ten times, a second apart.
5. After a return to D0 and after a pipe reset the mode is set again.
6. Stop and removal release every held button and the Ctrl of a pinch, and put the pad back into mouse mode while it is there and awake. So does every power-down.
7. A failed transfer resets the pipe and sets the mode again. After eight failures in a row the retries are a second apart, without end: a pad that comes back is served.

One thread per started device does the start, the power-down, the recovery and the stop, so that none of them overlaps another. Two counts end a stop: the transfers with the routines that work for them, and the requests from above (reads, power IRPs, a deactivation). The thread is waited for by its object where Windows NT's rules hold. Windows 95, 98 and Me document no such wait, so there the driver neither references nor waits on the thread's object: it waits for the event the thread sets last and 10 ms more. (On 98 SE a wait on a thread's object never ended, and on 98 first edition one faulted in VMM; record 0002.) That does not prove that the thread has left the image, so the image must stay. Clearing the unload routine does not do that: 98 SE deletes a driver object without devices in any case, and the HID class, whose own routine was cleared with it, kept a pointer into the freed object and refused the driver at a later plug (read in an emulator). So on Windows 95, 98 and Me the driver makes a device object of its own before its first thread, without a name, and never deletes it, and the class's unload routine stays in place. On 98 SE the driver object, its image and the class's one entry for it were the same after three unplugs as before (docs/testing/usb-touch-pad-guests.md); on 98 first edition and Me this is not read yet. Under rdc-winwdm's host on NT 3.1 to 4.0 the driver has no unload routine: that host frees no driver without one (from its source). A read that comes while the pad is stopping is refused with `STATUS_DEVICE_NOT_READY`: on `STATUS_DEVICE_NOT_CONNECTED` the class driver of 98 SE and Me sends it again at once (docs/testing/rdctouch-98se-unplug.md). A removal on 98 and Me, after the pad is stopped, also waits until the class driver's child is closed, for 250 waits of 20 ms at most for each pad, about five seconds: Me keeps that child, one more with each unplug, when the removal is over first (read in an emulator). With a second pad there it does not wait, as the children cannot be told apart. The driver counts the children's opens at its own create and close entries, over the class driver's (the children carry this driver's object); it does not walk the device list. A wait that ends without the close forgets what was open. The wait does not stop the system: it is made at passive level, holding no lock, as sleeps of 20 ms, so every other thread and every other device's input go on. It is made in the removal request itself, though, and Windows 98 and Me are taken to deliver Plug and Play requests one at a time (not read here): another device plugged or pulled during the wait may be answered only after it, five seconds later at most. A pad removed while a second is there leaves its open noted, so the last pad's removal can use up its waits on it once. The entries are hooked on Windows 95 too, which the driver cannot tell apart at its load: the wait there is made only while something holds a child of this driver open, and ends with the same bound. That the count reaches nothing before Me has its child back is not read in a guest yet.

A pad that is pulled out is let go of quickly, as Windows 98 leaves the driver to find out by itself: its requests fail there as a bus error or do not end, and never say that the device is gone. A request that waits is looked at every 50 ms and cancelled when the device has to stop or to power down; the driver then waits until the bus driver gives it back. A request after an error may take one second. A request without an answer ends the round of the recovery, and after a second such round the driver only reads and asks nothing more until a report comes. A request of the start, after a power-down, or for the mode of a pad whose reports come may take five seconds, as a slow pad is there all the same. Where the bus driver does say that the device is gone, no further request is sent, and the waiting reads end once with "device not connected".

Under rdc-winwdm's host on NT 3.1 to 4.0 the whole start, the class driver's part included, runs on a further thread while the host's waits: the host's thread arrives with a good part of its kernel stack used, and on NT 3.51 a driver built the same way ran out of it there. The driver puts its own Plug and Play entry over the class driver's for this, only where the service's `HostedWheel` is 1 at load time, and its image then stays loaded. Without a thread the start fails.

## 4. Binding: the pad by its collection, no class match

Record 0030, section 3.1, stands: no INF names `USB\Class_03`. Nor does this driver's INF name a model: no descriptor dump of a real pad is recorded, and a list of models would leave every other pad out.

- `rdcutpad.inf`, `rdcutp9x.inf` and `rdcutpw.inf` have one model line, with an id no device reports (`USB\RDCUTPAD_PICK`).
- Setup finds each touch pad by its top-level collection: Windows' own HID driver, which serves the pad until then, gives the collection's node the hardware id `HID_DEVICE_UP:000D_U:0005`. The node's USB parent is the pad. Setup gives exactly that device node this driver, from the class driver list of the INF, as Have Disk does. No other device is touched.
- On Windows 95, 98 and Me the INF that Setup stages in `INF\OTHER` (in `INF` on the first Windows 95; record 0033, section 6.1) is not the package's: Setup adds a model line for each pad it has bound, with the exact id from the name of the pad's node, `USB\VID_v&PID_p`, or with `&MI_nn` for one interface of a composite device. It names no class and no other HID device. So Windows gives such a pad this driver when it makes a new node for it, in another port or for a second pad of the same model. The `CopyFiles` line is left out, as the driver is in place and Windows would ask for its disk. The ids are those of the pads in Setup's record that are still on this driver and of the pads the run binds; a pad that was given another driver is not named. The package's INF stays as it is.
- A pad of another model gets Windows' own driver until Setup is run again. On Windows 2000 to 7 so does a known pad in another port: a changed INF would no longer match its signed catalog.
- When the driver does not start, Setup gives the pad back to Windows' own driver. So does its removal. On Windows 95, 98 and Me the pad's id leaves the staged INF first, or Windows would take this driver again. A removal deletes the INF before the driver file, so that a stop between the two leaves no INF that names a missing driver.
- The test ids are in an INF the build writes for the guest rigs only, never in a release folder.

The binding of the touch pads was question Q1 of this record; the maintainers chose the form above.

On Windows 98 and Me one more thing has to be set. There the node of a HID collection is named after the device and the collection's number, and Windows keeps the binding of such a name. Our driver shows a mouse as collection 0. For most pads Windows had its raw "HID-compliant device" at that name, for the touch pad collection, and gives it to our mouse again: the driver runs and nothing arrives (read on 98 SE). So Setup writes the binding of the pad's own mouse collection to that name before it binds the pad, and keeps what was there in the subkey `RdcBefore`, which goes back when the pad does. Windows 2000 and later name the collections of our driver differently and need none of this.

### 4.1 Windows 95 and NT 3.1 to 4.0

There Windows has no HID collection nodes. The pad runs on `rdcuhdu.sys` of rdc-usb-windows under its HID class stand-in until Setup takes it, and Setup takes only a device that has shown itself as a pad:

- rdc-usb-windows 0.2.2.0 and later write `RdcUsbHidTouchPad` = 1 (REG_DWORD) into the device's own key when its report descriptor holds a touch pad and no keyboard. On Windows NT that is `Services\WDMHOST\Devices\<device>\Device Parameters`.
- For an earlier rdc-usb-windows, on Windows NT alone, Setup reads the driver host's log. Three lines together name one device: the new node on `rdcuhdu`, "hid vvvv:pppp: reports of a touchpad" and nothing more, and the start of the same node. The driver's line names no interface, so a device of several interfaces is not taken from the log. The log is short, so a pad plugged in long ago may be missing from it; plugging it in again brings it back.
- Without either, Setup changes nothing and says to plug the pad in or to update rdc-usb-windows. It offers no list to pick from: a keyboard given to this driver would leave the user without one.

On Windows NT the row `RDCUTPAD` of the hosted driver table (record 0011, section 7.6.9) gets the found IDs as its `HardwareIds`, `USB\VID_v&PID_p` or with `&MI_nn` for one interface, after those an earlier run wrote. An exact ID comes before the class ID of `rdcuhdu.sys`. The binding is by model: a second pad of the same model comes with it. Deleting the row gives the pad back, since `rdcuhdu.sys` and its key are never touched.

The class stand-in drops the wheel on Windows 95 and NT 3.1 to 3.51. With `HostedWheel` = 1, which only the INF and the Setup row for these systems write, the driver offers its wheel on a control device, and the status program (RDCHMON) scrolls with it.

## 5. Beside rdc-usb-function-drivers, and the hand-over

- Windows gives a device node one function driver, so two drivers cannot drive one pad. What can differ is which one Windows picks.
- 98 SE and later: nothing to take away, as rdc-usb-function-drivers binds no touch pad there.
- Windows 95 and NT 3.1 to 4.0, when this driver reaches them: an id this repository lists is reserved (record 0030, section 3.4); the hosted keys of `rdcuhdu.sys` and of the HID class stand-in must leave it out. rdc-usb-function-drivers keeps its gesture code until a release of this repository carries the hosted form.
- rdc-usb-dos keeps its own pad code; no system is shared.

## 6. Settings

The engine's `Touchpad*` values, with the meanings of `ptp.c`: `TouchpadTap`, `TouchpadTapTime`, `TouchpadScroll`, `TouchpadEdgeScroll`, `TouchpadSpeed`, `TouchpadAccel`, `TouchpadScrollSpeed`, `TouchpadSwipe`, `TouchpadTapDrag`, `TouchpadDragLock`, `TouchpadPinch`, and `TouchpadGestures` (0 leaves the pad a mouse). On Windows NT, 2000 and later they are in the `Parameters` key of the service, on Windows 95, 98 and Me in the device's driver key. The INF writes every one, never over a value that is there. They are read at start; every pad of the machine shares them, and there is no setting for a single pad.

## 7. Systems and packaging

One x86 image for every 32-bit system and one amd64 image. Windows 95 and NT 3.1 to 4.0 run the same x86 image under rdc-winwdm's driver host, beside rdc-usb-windows. The Setup of each system has a choice "USB touch pads".

The HID class stand-in of rdc-usb-function-drivers drops a mouse report's wheel on Windows 95 and NT 3.1 to 3.51, whose mouse class has none. There the scrolling goes around it:

- The driver has a control device, `\\.\RdcTPad`, with the wheel request of the other NT drivers (`RDCHCTL_WHEEL_WAIT`). `RDCHMON.EXE` waits on it and turns the detents into scroll messages. The queue behind it is `src/core/wheel`, a part of its own so that other hosted drivers can use it.
- The device exists only where the value `HostedWheel` is 1. The Windows 95 INF and the NT 3.1 to 4.0 Setup write it; the driver does not guess the system.
- One program has the wheel: the first that asks. It keeps it until it closes the device or has not asked for two seconds. Another one is refused as busy. It gets the wheels its request has room for; the others stay in the mouse report. What the queue already holds for a wheel stays for a later request with room. Every started pad that is awake feeds the same queue. While nobody has it, the wheel stays in the mouse report.
- Windows NT 4.0 has a wheel of its own from Service Pack 3 on. `WheelMode` decides there as it does for the other NT drivers; the horizontal wheel always goes to the program. That service level has not been read in a guest.
- On Windows 98, Me, 2000 and XP there is no sideways scrolling with a USB pad: their HID mouse driver passes no horizontal wheel on, and their HID class keeps the driver's entry points, so the control device cannot be made there. Vista and 7 have it of their own.
- A request ends with its cancellation, the close of the device, the last pad's stop, and the power-down of the last pad that is awake. No stop waits for it, and a request that is cancelled takes no detents with it. On Windows 95 it also ends after a second without detents, because the host's gateway has few places. The Windows 95 form of `RDCHMON.EXE` waits there with one thread for each hosted driver, through rdc-winwdm's gateway, which takes synchronous controls only; both forms scroll with the same code (`monscroll.h`).
- A pinch is sent as zoom steps to a program that takes them, and as Ctrl with the wheel otherwise, also for the rest of a pinch whose program goes away.

On Windows 95 a button change waits until 100 ms after the one before, with what follows it. The HID class stand-in of rdc-usb-windows 0.2.2.0 and earlier posts all button changes it has at once, and the VMOUSE of Windows 95 keeps only the first post while one is pending (from the code of the first release's file; OSR2's was not read), so a tap's release could be lost. The class gives no notice of a delivery, so 100 ms after a release the pointer also goes one step and 100 ms later back, unless a finger moves it: any motion makes the class post the buttons as they are. A stop, a power-down and an unplug wait the rest of the gap, 100 ms at most, before they fail the reads.

## 8. Tests

- Host: `src/core/usbpad/test` under gcc (descriptor recognition, the mode report, every gesture's output reports, mouse-mode pass-through, release at stop, queue limits, the presented descriptor parsed back by `hidparse.c`), with altered copies that must fail.
- Host: `src/wdm/usbpad/test/host`, the driver's own files over a small kernel and USB stack: start, stop, removal, sleep, refused sleep, transfer errors, lower drivers that complete at once, cancellation and all of these at random at the same time, with altered copies that must fail. The wheel queue and the control device are tested there too.
- Guest: a simulated precision touch pad over usbredir with the unchanged QEMU, its descriptor and gestures from USBWIN 1.3's test devices; readings on every system served, through Setup. Emulator readings only until a real pad is read.

## 9. Slices

| Slice | Content |
|---|---|
| P1 | This record, `src/core/usbpad` and its host tests |
| P2 | `src/wdm/usbpad`: driver, INF, build, import lists |
| P3 | The simulated pad and the guest readings |
| P4 | Apple (record 0032): the family and its INFs; untried until there are real devices |
| P5 | Windows 95 and NT 3.1 to 4.0 over rdc-winwdm |
