<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0009: RDCHMON.EXE, the wheel, button and autoscroll helper on NT

Status: proposed. It carries out roadmap task 2.4, which covers record 0001, rows B3, B4, B5 and B11 and the NT part of G2: the wheel on NT 3.1 to 3.51 (and NT 4.0 before Service Pack 3), horizontal scrolling where Windows has no message for it, back and forward, autoscroll and the 1 ms timer. The control devices are record 0008, section 5.

## 1. What this record decides

1. Where the helper and the driver's channel come from, and what is kept (section 2).
2. The driver's side: the wheel channel and the button capture on each image's control device (section 3).
3. The helper's behaviour per Windows version, its settings and how it starts (sections 4 and 5).
4. The build, the tests and the readings (sections 6 and 7), the approved strings (section 8) and what this amends (section 9).

## 2. Source

### 2.1 The helper

The helper is USBWIN 1.3's `usbwin:src/nt/tools/usbmon.c` (SHA-256 `3452f6401ec722acead158b530b4a6acaa0bf7bcf51c297940d957f07c066df1`), by the maintainers' decision to reuse USBWIN code (section 9). The maintainers state that USBWIN 1.3, like WINUSB, is GPL-2.0-or-later. Its rows in `NOTICE.md`, `docs/legal-provenance.md` and `docs/provenance/source-files.tsv` record it under that statement, with the `usbwin:` path and the SHA-256. The file carries no notice of its own, and none is added to it in the arrival commit.

It is then reduced in commits of their own that say why:

- **Kept:**
  - the wheel loop (`WheelLoop`, `Scroll`, `ScrollH`, `FindTarget`, `FindTargetDir`);
  - the button loop (`MouseSetup`, `SetCap`, `ButtonLoop`, `ParseKeys`, `SendKeys`, `KeyEvent`);
  - the low-level mouse hook used on NT 4.0 Service Pack 3 and later (`HookThread`, `HookProc`);
  - autoscroll (`AsStart` to `AsRestoreCursors`);
  - the timer (`StartThread`'s `timeBeginPeriod(1)`);
  - the single-instance rule.
- **Cut:** the drive letters (`LetterThread`, `devmap.c`), the shortcut code (`shortcut.c`) and every USB request. They belong to a USB driver.
- **Changed:**
  - The device names become those of record 0008 (`\\.\RDCPS2`, `\\.\RDCSMB`, `\\.\RDCHIDI`). The helper serves every one that opens, with a thread per device, and tries read and write access then read access.
  - The codes become those of section 3.
  - The settings keys become winhid's (section 5).
  - The window class and mutex become `RdcHidMon`.
  - A wait or capture that fails closes that device's handle, and the helper opens the device again (every five seconds while it does not open), instead of retrying on the same handle. A deleted control device keeps its name while a handle is open (record 0008, 5.5).
  - The injected-input tag becomes winhid's own value.
- **The NT 3.1 export lists** the build checks against (`kernel32.exp`, `user32.exp`, `gdi32.exp`, `advapi32.exp`, `winmm.exp`) are USBWIN 1.3's `usbwin:src/nt/build/nt31/*.exp`, lists of the names the NT 3.1 system files export. They arrive with their rows, with the same statement.

`usbmon.c` follows no Linux code. Its one mention of Linux names a partition type, in the drive-letter code that is cut. No USBWIN file that says it follows Linux is taken.

### 2.2 The driver's side

The wheel channel and the button capture are restored from winhid's own history: `src/nt/ntinput.c` at the parent of commit `dd28913`, the WINUSB 1.4 form that arrived with the move and that `dd28913` cut. That form is already here under the WINUSB 1.4 statement. The parts restored are:

- `WheelTake` and `WheelChannel`;
- `MouCapReset`, `MouTake` and `MouRoute`, with the routing in the pointer delivery;
- `OsMousePan`, declared in `src/nt/rdchctl_nt.h` (the platform header `usbinput.h` stays identical to the pin);
- the cleanup of a closing handle.

They are restored onto winhid's control device (record 0008, 5.2), not onto a device of their own. Where the restored code and USBWIN 1.3's `usbwin:src/nt/src/ntinput.c` (SHA-256 `bb2bbc5eba606fbffd809eb67414055e0a026e5618a972bb232b16cf8b3e1495`) or `usbwin:src/nt/src/usbwinioc.h` (SHA-256 `cd9cb524637be2e7ee8073bdc6cd7b948d3db6be21a9f1568e9fb184fd077316`) differ, the restored code is kept, and the USBWIN files are read only for the layouts the helper expects.

On 2000 to 7 the PS/2 filter does not deliver through `OsMouseInput`: `wdmps2.c` builds its packets in `Out()` and its service (`FltService`). So the channel's hook is added there too: the wheel and pan detents go to `WheelChannel` by the rule of `WheelMode`, and the buttons pass `MouRoute` before they reach `mouclass`. `FltService` tracks the routed prefix until `mouclass` consumes it. A fixture resubmits a partially consumed tail and checks that the channel sees each transition once.

## 3. The driver's side

Four functions on each image's control device. Their numbers are set in `src/include/rdchctl.h` by the maintainers, because that header is shared with the VxD lane (record 0008, 5.4). The Get version capability word marks them with bits 16, 17 and 18. Bit 20 is RDCHCAP_WHEEL_ZOOM (806h carries zoom detents).

| Function | Code | Input | Answer |
|---|---|---|---|
| Wheel wait | 8D422018h (806h) | none | A `LONG` of vertical detents, or, with room for two, the vertical then the horizontal, gathered since the last answer. With 12 bytes, the third LONG is zoom (section 4.1, capability bit 20). The request stays pending until there is a detent for its layout. |
| Mouse wait | 8D42201Ch (807h) | none | `ULONG Count`, `ULONG Flags` (the capture flags in force), then at most 16 events of `USHORT Buttons` (the mouse class button flags), `USHORT Grab` (1: suppressed by grab, 2: observed and also delivered to the class) and `ULONG TimeMs` |
| Mouse capture | 8D422020h (808h) | `ULONG` flags: 1 the X buttons; 2 the middle button | Optional: a `ULONG` with the flags now in force |
| Mouse grab | 8D42A024h (809h) | The same flags, plus 4 for grab, which suppresses new button presses during autoscroll | Optional: a `ULONG` with the flags now in force |

- 806h through 808h are `FILE_ANY_ACCESS`. 808h clears bit 4 in the
  returned flags. 809h is `FILE_WRITE_ACCESS`. The I/O manager checks
  the handle's granted access, including on a reduced-access duplicate.
  The control device grants write access to Administrators and SYSTEM.
  The grab is also refused on a file object that the driver's own check
  did not grant write access (record 0008, 5.3).
  The helper uses 809h for a write-open handle and 808h otherwise. A
  driver that does not know 809h answers it as an invalid function. The
  helper then asks that handle for no button capture at all and keeps the
  wheel, because such a driver (development builds only) suppressed the
  buttons it captured through 808h. Where the mouse hook works, it
  observes the middle button there without swallowing it. A read-only
  handle cannot tell such a driver apart, and no released driver is one.
  The helper sends
  its first capture request on every new handle, also with no flag to set,
  so it knows the answer before the mouse hook counts on that driver to
  accept a grab. With grab off, selected transitions
  are observed and delivered to the class. Grab changes apply to new
  presses. Each input port pairs its releases with its own presses,
  including releases of suppressed presses after capture is reset.
  Capture reset discards observations belonging to the old capture.
  Host tests cover a reduced-access duplicate, observation without suppression, and
  mixed button presses across two ports.
- **One owner per channel.** The first file object that sends a wait or a capture owns that image's channel. Any other file object's wait or capture is refused with `STATUS_ACCESS_DENIED` while the owner holds the channel.
- **The console session.** Where Windows has more than one session (NT 4.0 Terminal Server Edition, 2000 with Terminal Services, and XP and later with fast user switching), the channel belongs to the active console session:
  - **Every request is checked.** Every wait and capture, not only the first, compares the requester's session with the active console session. The requester's session is `IoGetRequestorSessionId` on the request, or `SeQuerySessionIdToken` on the token captured at create (both 2000 and later). The console session is `ActiveConsoleId` in `KUSER_SHARED_DATA`, read only after the version check (`PsGetVersion` 5.1 or later), because the field does not exist before XP. On 2000 it is session 0.
  - **Handing over.** When the owner's session is no longer the console's, the owner loses the channel. Its pending wait is completed with `STATUS_CANCELLED`, its capture is dropped, and the channel goes to the requester from the console session. A request from a session that is not the console's is refused.
  - **NT 4.0 Terminal Server Edition** has no exported way to read a requester's session, so the rule there is the first owner only, and `docs/using/` says so. On NT 3.x and NT 4.0 without Terminal Server there is one session.
- **Cleanup.** A pending request belongs to its file object and is completed with `STATUS_CANCELLED` at cleanup. Closing the owner's handle drops the capture and frees the channel. Pending requests are also completed when the control device is deleted and at shutdown (record 0008, 5.2 and 5.5).
- The capture is dropped by the driver when nobody has fetched its events for one second, as in the restored code. New presses then reach the class. The owner learns of it by the capture-loss notice (section 3.1).
- The horizontal count is held at plus or minus 50 detents while no request is pending.
- **`WheelMode`** (an image setting, read through the cache of record 0008, 4.2): 0 automatic, 1 the wheel only to the mouse class, 2 the wheel only to the helper.
  - Automatic sends the vertical wheel to the class where Windows handles it (NT 4.0 Service Pack 3 and later), and otherwise to the channel.
  - It sends the horizontal wheel to the channel before Vista. On Vista and 7 it goes to the class (record 0003).
  - With 1, an axis the Windows version has no messages for is dropped. The class never gets a wheel flag it does not know: NT 3.x turns the vertical one into key presses.

### 3.1 The capture-loss notice

The driver drops a capture by itself in three cases: nobody fetched an
event for one second, the event queue is full, or the console session
changed. Queued events are discarded with it, and one of them can be the
release of a button the owner is tracking. The owner has to hear of it,
or it waits for events that capture no longer produces.

**State.** The channel keeps one flag beside the capture flags and the
queue, under the same lock:

| Event | Capture | Queue | Loss flag |
|---|---|---|---|
| Expiry, queue overflow or console handover while a capture is in force | 0 | emptied | set |
| The same with no capture in force | unchanged | emptied | unchanged |
| 808h or 809h with any flag | the flags asked for | unchanged | unchanged |
| 808h or 809h with no flag | 0 | emptied | cleared |
| The mouse wait while the flag is set | unchanged | unchanged | cleared, the notice is the answer |
| The owner's cleanup, device stop | 0 | emptied | cleared |

**The notice** is an ordinary 807h answer with `Count` 0, the full
answer length, and `Flags` the capture in force when it is answered.
`Flags` is 0 when the capture is still off. It takes no new code, layout
or capability bit.

**Invariants.**

- A mouse wait pends only while the loss flag is clear. A wait that finds
  it set is answered at once.
- One loss, or several before the next wait, gives one notice. A wait
  after the notice pends again, so a caller that ignores the notice
  cannot spin.
- The notice goes before any event queued after the loss, so the owner
  discards its old button state before it sees a new press.
- A loss needs no pending wait to complete. An expiry requires that no
  wait is pending, and a pending wait keeps the queue empty. The handover
  cancels the pending wait.
- A new nonzero capture does not clear the flag. The owner has not yet
  been told that events are missing.
- Releases of presses the class never saw stay suppressed after a loss,
  as after any reset.

**The helper.** RDCHMON treats any mouse answer with `Count` 0 as the
notice. Before it applies the capture again, it posts the loss to the
window thread, which releases a middle press it replayed for that device
and ends an autoscroll that device started. The zoom state is left alone.
The existing comparison of `Flags` with the capture asked for then makes
the worker apply its capture again before its next wait.

**Older, stalled and crashed helpers.**

- A helper without this rule sees an empty answer whose `Flags` lack its
  capture, or an empty answer with its capture still in force. Its
  comparison of `Flags` covers the first, and it sends the next wait in
  both. It can keep a tracked button until the next press.
- A stalled helper keeps a set flag and no capture. Buttons reach the
  class as they do without a helper.
- A crashed or ended helper's handles close. Cleanup clears the flag, the
  capture and the queue before another file can own the channel.
- On a driver without the notice, the new helper behaves as the old one
  did, because such a driver never answers with `Count` 0.
- A console handover can leave the flag for the next owner. Its first
  mouse wait is answered with one empty answer, which costs one more
  request.

Host tests drive expiry and overflow through the real control dispatch
with the helper's request and reply routines, and require the press
after the loss to arrive.

## 4. The helper's behaviour

| Function | NT 3.1, 3.5, 3.51 | NT 4.0 before SP3 | NT 4.0 SP3, 2000, XP | Vista, 7 |
|---|---|---|---|---|
| Vertical wheel | `WM_VSCROLL` to the scroll bar under the pointer | `WM_VSCROLL` | Windows' own (`WM_MOUSEWHEEL`) | Windows' own |
| Horizontal wheel | `WM_HSCROLL` | `WM_HSCROLL` | `WM_HSCROLL` | Windows' own (`WM_MOUSEHWHEEL`, record 0003) |
| Back and forward | The X buttons as the keys of `BackKeys` and `ForwardKeys` (default Alt+Left, Alt+Right), with `XButtons` 1 (the default here) | The same | Only with `XButtons` 1, on 2000 and later through the mouse hook (section 4.3); the default is 0 there, which leaves the X buttons to Windows' own messages | The same as 2000 |
| Autoscroll | `MiddleButton` 1: autoscroll by `WM_VSCROLL` and `WM_HSCROLL` lines | The same | The same, with `WM_MOUSEWHEEL` | The same |
| 1 ms timer | `timeBeginPeriod(1)` when `HelperTimer` is 1 | The same | The same | Not set |

- `MiddleButton` 2 keeps the source's meaning: autoscroll where the window under the pointer has a scroll bar, and a middle click elsewhere. 0 is always a middle click.
- **Vista and 7:** user interface privilege isolation stops the helper, which runs at the user's normal level, from sending scroll messages or keys to a window of a program run as administrator. Autoscroll and back and forward do nothing over such a window; `docs/using/` says so.
- The helper runs even if no winhid control device opens at startup. The main thread retries devices that have no worker every five seconds. Each worker retries its own device after a request fails. The UI handles device loss before events from the reopened device, releasing any replayed middle button for that source, ending its autoscroll and releasing its zoom state. Button messages accept source zero for the hook and sources 1 through the number of device workers. Host tests cover invalid sources and device loss. The helper shows no window and no notification-area icon; the tray icon and its menu are task 5.2's, which extend this program (record 0001, 12.6).

The driver's read-only capture still supports middle-click autoscroll.
The click also reaches the application. Where the low-level hook handles
middle clicks, it also observes and passes them through unless a worker
has a writable capture handle. The hook pairs a release with the mode
of its press. This guide wording is as approved (section 8).

### 4.1 PS/2 pinch zoom through RDCHMON

When bit 20 (RDCHCAP_WHEEL_ZOOM) is set and the input and session
notification APIs are available, RDCHMON uses the 12-byte form of
806h. Its three LONGs are vertical, horizontal and zoom detents. A
4-byte request gets vertical only, and an 8-byte request gets vertical
and horizontal. Either short form drops held zoom without adding it
to another axis. Held zoom is limited to plus or minus 50 detents when
there is no wait.

The driver's agent route is ready while the console owns the channel
and the owner's last wheel wait requested at least 12 bytes. On WDM,
when the keyboard child is unavailable, the engine sends pinch detents
to the zoom count. The kernel generates no Ctrl for those detents.
Keyboard children retain precedence.

RDCHMON checks GetAsyncKeyState for Ctrl before it begins injection.
If Ctrl is already down, it sends just the wheel. Otherwise it uses
SendInput to send Left Ctrl down and then vertical wheel input. It tags its
input with its dwExtraInfo value and sends Left Ctrl up after 150 ms without
a zoom detent. It releases its own Ctrl on a lost wait, removal, reopen,
session lock or disconnect, WM_ENDSESSION, and exit, and attempts release
in its exception filter. It ends the burst before it sends a scroll
message or a key shortcut or starts autoscroll, so none of them happens
with its Ctrl down. Section 4.2 has the ownership rules.

SendInput and WTSRegisterSessionNotification are resolved by name.
PS/2 pinch through this route requires RDCHMON to be running with those
APIs available, which limits the route to XP through 7. On Vista and 7,
zoom into an elevated window requires an elevated RDCHMON.

### 4.2 Who holds Ctrl during a pinch

Windows keeps one state for Left Ctrl. If the user presses the key while
RDCHMON holds it, the key state does not change, and a later break from
either side releases it for both. GetAsyncKeyState cannot tell them
apart. RDCHMON therefore watches Left Ctrl with a low-level keyboard
hook (`WH_KEYBOARD_LL`) for as long as it may hold the key.

**The hook** is installed on the window thread, just before the Ctrl
sample that starts a burst, and removed when the helper no longer holds
Ctrl. Input from that thread passes through the hook before SendInput
returns, and physical input waits for it, so the hook sees both in the
order in which Windows applies them. The hook examines the key code, the
up flag and the tag of Left Ctrl events and passes every other key on.
It stores one flag and one held state, and writes no key to any log,
file or message. It swallows one event only: the helper's own break.
The table applies to an event that the other hooks in the chain let
through. If one of them swallows it, Windows does not see it, and the
state stays as it was: a make stays not sent and a break stays owed.

**When it exists.** At start, where Windows has SendInput, RDCHMON
installs the hook once and removes it at once, to learn whether Windows
allows it. After that it exists only during a pinch: from the first zoom
detent that arrives while no Ctrl of the helper is down, until the
helper's Ctrl break has gone through, normally 150 ms after the last
detent. If the user already holds Ctrl, it is removed after that one
detent. While a break is owed it stays, or is installed anew, until the
break went through or the helper ends. Nothing installs it without a
pinch: not typing, not autoscroll and not the back and forward shortcuts.

**What it looks at.** Windows shows the hook every key pressed in that
time. The hook reads the virtual key code and, for Left Ctrl only, the
extended flag, the up flag and the tag. For any other key it does nothing
but pass the event on. It keeps `Own` and `Other` below and nothing else:
no key code, no scan code, no time, no count.

**What shows that.** Three things together, none of them alone:

- The source. `ZoomHookProc` and the functions it calls write `Own` and
  `Other` and nothing else. They post no message.
- The image. RDCHMON.EXE imports no function that writes a file, the
  registry or debug output. It opens no file except the drivers' control
  devices, and all it sends them is its capture flags.
- `scripts/check_log_keys.py`, which is read-only and runs in the host
  suite. It guards against a log line added later. In `rdchmon.c` and
  `monlogic.c` it allows no value in a call it knows as a log, debug output
  or file write. It knows calls by name, so it does not find other ways to
  write (`_lwrite`, a profile string, a device request, a function looked
  up at run time) or a fixed text chosen by a key. `monio.c` is only under
  the general rule.

**State.** `Own` is set while the helper's make is in force. `Other` is
set while somebody else (the keyboard, the layout's AltGr, another
program or the helper's own key shortcuts) holds Left Ctrl down.

| Event at the hook | Own | Other | Passed on |
|---|---|---|---|
| Tagged make | set | unchanged | yes |
| Tagged break, `Other` clear | cleared | clear | yes |
| Tagged break, `Other` set | cleared | set | no: the holder's own break releases the key |
| Any other Left Ctrl make | unchanged | set | yes |
| Any other Left Ctrl break | cleared, the key is up | cleared | yes |

**A detent.** If `Own` is set, RDCHMON sends the wheel. Otherwise it
installs the hook if it is not installed, then samples Ctrl. If either
Ctrl is down, it sends the wheel alone and removes the hook. If both are
up, it clears `Other`, sends the make, and sends the wheel only if the
hook saw the make.

**A release.** The burst ends 150 ms after the last detent or at any
event of section 4.1. RDCHMON sends the break while `Own` is set and
keeps `Own` until the hook sees a Left Ctrl break. A break that SendInput
refuses or that the hook does not see is sent again every 150 ms. Before
each repeat RDCHMON installs the hook anew, because Windows 7 removes a
slow hook without notice. While a break is owed and the hook has to be
renewed, Windows may have taken the break already, so a detent is dropped
and does not put off the next attempt.

**Exit.** `/exit` (`WM_CLOSE`) first stops new zoom input. If the break is
still owed, the window keeps running its timer until the break went through
or five seconds have passed, and quits then. At the end of the session
there is one attempt, because Windows ends the process.

**Invariants.**

- A Left Ctrl that somebody else holds is not released by the helper.
- The helper never swallows or delays a physical event by itself.
- A break is sent only for a make the hook saw.
- The hook exists only while `Own` is set or a detent is being handled.
- All of this state belongs to the window thread. The exception filter
  can send the break from another thread. Its input still passes the hook.

**Reduced access.**

- **No hook.** RDCHMON tries the hook once at startup. If Windows
  refuses it, RDCHMON asks for the 8-byte wheel layout, and the driver
  scrolls on a pinch as it does without a helper. If the hook fails
  later, the detent is dropped: without the hook the helper could release
  a held key. If it cannot be installed again for a pending release, the
  result of SendInput decides.
- **A window at a higher integrity level (Vista and 7).** Windows drops
  the helper's input without an error and does not call its hook. A make
  the hook did not see is treated as not sent, and no wheel follows. A
  break the hook did not see stays owed until such a window is no longer
  in front. A Ctrl the user pressed over that window and still holds is
  not known to the helper, and the owed break releases it.
- **Another desktop (lock, logoff, the secure desktop).** SendInput
  fails, and the break stays owed in the same way.
- **A killed helper** cannot release its Ctrl. Pressing and releasing
  Left Ctrl clears it. Windows removes the hook with the process.
- **The driver** does not depend on any of this. It sends zoom counts and
  no key on this route.

The logic is in `monlogic.c` with the Windows calls behind one callback.
Its host test models one key state with the hook, physical and injected
events, and refused input, and checks the key state a program would see.

### 4.3 When the window thread or the mouse hook falls behind

- **A full message queue.** PostMessage fails when the window thread does
  not read its queue. A worker that cannot post a button event or a
  capture loss treats that as a lost device, by the rule below: it closes
  its handle first and posts only then. So buttons and the wheel reach the
  class meanwhile, and a driver whose device is removed finds no handle
  open (record 0008, 5.5).
- **The low-level mouse hook** passes a press on when it cannot post it,
  and then passes its release on too. If a release cannot be posted, the
  hook sets a flag. The window's 100 ms timer reads it and clears the
  hook's button state: the replayed middle press and an autoscroll that
  the hook started.
- **A stalled window.** The window's 100 ms timer also writes the time. If
  that time is more than a second old, as long as the driver's own limit
  of section 3, the hook takes no new press: it passes the press and its
  release on and posts nothing. It still swallows the release of a press it
  swallowed before. The first such press sets the flag above, so the window
  clears the hook's button state and drops its queued presses when it runs
  again.
  A device worker keeps the same limit. While its driver has a capture in
  force it looks at the time every 250 ms, also while a mouse wait is
  pending. When the time is stale it asks for no capture, so the next press
  reaches the class even if the mouse was idle before. The wheel wait goes
  on. When the window runs again, the worker posts the capture loss for its
  device and then applies the policy again.
- **One source for the middle button.** The hook and the driver's capture
  see the same press. The window decides which of them acts:
  - Each worker publishes the capture flags its driver last confirmed.
  - The hook acts on presses only while the window has published that it
    may. The window does so on its timer, when the hook is installed and no
    worker's confirmed flags contain the middle button or grab. A worker
    posts the events of its old capture before it confirms the new one, so
    they are handled first.
  - When the hook is gone, the window first withdraws that permission and
    then asks for the driver's capture.
  - When the hook comes back while the user holds the middle button of an
    autoscroll that a device started, the driver keeps its capture until
    the release, so the release is not lost.
  - A capture can still end between a press and its release: by a loss, or
    because the worker applies a new policy before it has read the press.
    The press that starts an autoscroll from a device also reaches Windows,
    so the autoscroll tick reads the state of the middle button. Once it
    has seen the button down, the button being up counts as the release.
  - The change from one source to the other can still show one press to
    both. A button cannot go down twice without a release, so while the
    press that started an autoscroll is held, a middle press from the other
    source is its copy and does nothing.
  - In between, a middle press is an ordinary click. The release of a press
    the hook swallowed is always swallowed.
- **Back and forward act once.** The helper sends `BackKeys` or
  `ForwardKeys` only for a press that Windows does not act on as well.
  - On NT 3.x and 4.0 the driver reports the X buttons (flag 1) and the
    class never gets them.
  - On 2000 to 7 the driver is not asked for them. With `XButtons` 1 the
    mouse hook takes the press, under the rules of the middle button, and
    the helper sends the keys only if the hook swallowed it. That needs a
    writable driver handle. Otherwise Windows' own messages stay the only
    effect. The hook sees every mouse, not only winhid's.
  - An X press during an autoscroll ends it and does nothing else. The hook
    marks each press it takes in that time, so a second one that is still
    queued when the autoscroll ends sends no keys. A press that the driver
    only observed has no such mark. The window compares the time its message
    was posted with the time the autoscroll ended: an X press posted no
    later than the end sends no keys, and so does a second X press in the
    same message.
    One case stays: the worker posts an observed press a moment after the
    driver saw it. If something else, such as Esc or a left click, ends the
    autoscroll in that moment, the press acts as an ordinary one.
- **Modifiers of a shortcut.** The helper presses only the modifiers that
  are not down already and releases only those it pressed, so a key the
  user holds stays held. On NT 3.x
  the poll can miss a held modifier (below). The helper then sends its
  own press and release of it, and the release counts for the user's key
  too.
- **Zoom during an autoscroll.** While the helper holds its Ctrl, the
  autoscroll posts nothing and its clock goes on, so the pause does not
  become a jump.
- **Stopping an autoscroll without the hook.** A read-only handle cannot
  grab, so a left or right click goes to the program and the driver does
  not report it. The autoscroll tick therefore reads the state of the left,
  right and X buttons, as it reads Esc, and ends the autoscroll.
  The origin marker is a window and would take a click made on it. It is
  therefore shown only while a writable handle can take the click. The
  autoscroll tick hides it when the last such handle is lost. Elsewhere
  the autoscroll cursor alone shows the state. A system without
  `SetSystemCursor` keeps the marker, and a click on the marker there only
  ends the autoscroll.
- **Polled keys on NT 3.x.** On NT 3.51 the tick did not see Esc held for
  a third of a second while another program had the focus; on NT 4.0 it
  did. So on NT 3.x the helper does not rely on the poll for Esc. It
  registers Esc as a hot key (`RegisterHotKey`, no modifier) when an
  autoscroll starts and removes it when the autoscroll ends, however it
  ends. The hot key message ends the autoscroll. Esc does not reach the
  program in that time. If another program owns the hot key, Esc does
  nothing here and the buttons still end the autoscroll. The hot key does
  not exist outside an autoscroll.
  What else the tick polls can be missed on NT 3.x too: with a read-only
  handle a left or right click does not end the autoscroll there. The
  middle button and Esc do, and the X buttons with `XButtons` 1.
- **A short drag.** The middle release compares the pointer's position with
  the origin itself, because a quick drag can end before the first tick.
- **Scroll bar controls.** A scroll message goes to the parent of the
  scroll bar control found, as the control itself would send it, also when
  the control is nested deeper in the window under the pointer.
- **A lost device.** A worker whose request failed closes its handle and
  collects its requests first, then posts the device loss and waits until
  it goes through, then opens the device again. A driver that waits for
  the handle to close does not wait for the window (record 0008, 5.5).
- **The hook does little.** It uses the NoAutoScroll answer that the timer
  computes every 100 ms. It opens no process, because Windows 7 removes a
  hook that answers late, without notice.
- **A removed hook.** The timer compares the pointer's position with the
  moves the hook has seen. If the pointer moved and the hook saw nothing
  for five seconds, the hook thread installs the hook again and clears the
  hook's button state as above. A hook that was still there loses nothing
  by it, for example when only programs moved the pointer. If the
  installation fails, RDCHMON uses the driver's button capture, as it does
  when the hook fails at startup, and tries the hook again at the same
  interval.
- **Session lock or disconnect** ends an autoscroll as well as a zoom. Both
  can start again after an unlock or a connect, at the console or remote. A
  tick that cannot read the pointer's position ends the autoscroll.

### 4.4 A driver that Windows did not start after a restart

On Windows 2000 to 7 Setup can bind a USB driver that Windows starts only
after a restart. If that start fails, Setup is no longer there to give the
device back. RDCHMON, which runs at every logon, then tells the user. The
message names the removal as well: a new Setup run can stop at a check of
its package or of Test Mode before it comes to the device, and a removal
depends on neither.

- It looks one minute and again one and a half minutes after its start. The
  first wait leaves out devices that Windows is still starting at the
  logon, the second one a device that is just being restarted. Only a
  device that fails at both looks is shown.
- It takes present devices with the service `RDCUTPAD`, `RDCTOUCH` or
  `RDCUPAD` and the problem code 10, 31, 37, 39 or 52, as Setup does for
  its own check. A code or list that cannot be read gives no message.
- Each device has one message in a logon. The mark is a value named by the
  logon's number and the device in the volatile key
  `HKCU\Software\RdcHidMonStart`. So it holds when RDCHMON is started again,
  two logons of one account keep their own, and it is never written to the
  disk. When the logon's number or the mark cannot be read or written, the
  bound is once for each run of RDCHMON. The mark is taken back when the box
  did not come up or was closed for Setup, for Windows' installation or by
  RDCHMON's own end. Each place that closes the box notes it, because the
  box returns the same value as for an answer.
- There is no message while Setup holds its mutex `Global\RDCNTSetup`,
  which it does for its whole run. RDCHMON opens the mutex and never makes
  it, and takes a refused access as held. Nor is there one while
  `SystemSetupInProgress` or `OOBEInProgress` in `HKLM\SYSTEM\Setup` is
  set. Both are read at each look, again right before the box, and once a
  second while it is open; the box closes when either is seen. Either ends
  the check until RDCHMON starts again.
- The check has a thread of its own, so the scrolling and the tray do not
  wait for it or for the open box. The program's end closes the box. It
  waits up to two seconds for the thread; what a thread that is still busy
  then uses stays open until the process is gone.
- The message asks whether to give the device back (No is the default, so a stray Enter changes nothing; keyboard or mouse alone can answer). Yes starts the installed `SETUP.EXE /restore`, on Vista and 7 through the elevation question. Setup takes its lock, names the present devices that run on RDC WinHID drivers and report one of these codes, asks again, looks at each once more and gives it back. A device that is away or works is not touched. No service and no other elevated program is added. A PC whose only input is that touch screen, at a logon that needs it, is not helped.
- RDCHMON itself changes no device and needs no elevation. `setupapi.dll` and
  `cfgmgr32.dll` are loaded for the first look, on these systems only; the
  image has no new import. On x64 the 32-bit calls only read, which these
  libraries allow a 32-bit program.
- RDCHMON has no log file. The result goes out as one line of debug output
  for each device, or one for the check, without the instance ID.

`monstart.c` holds the decision and `startwin.c` the calls.

## 5. Settings and start

| Name | Where | Default | Meaning |
|---|---|---|---|
| `WheelLines` | `HKCU\Software\RDC\WinHid` | 3 | Lines per detent sent as scroll messages, clamped to 1 through 50 |
| `WheelTarget` | the same | 0 | 0 the window under the pointer, 1 the focus window |
| `MiddleButton` | the same | 1 | 0 always a middle click, 1 autoscroll everywhere, 2 autoscroll where the window under the pointer has a scroll bar and a middle click elsewhere |
| `XButtons` | the same | 1 on NT 3.x and 4.0, 0 on 2000 and later | 1: the X buttons send `BackKeys` and `ForwardKeys` |
| `BackKeys`, `ForwardKeys` | the same | `Alt+Left`, `Alt+Right` | `REG_SZ`, keys joined by `+` |
| `AutoScrollSpeed` | the same | 100 | Percent, clamped to 10 through 1000 |
| `NoAutoScroll` | the same | (empty) | `REG_SZ`: executable names, separated by `;`, where the middle button is left to the program |
| `HelperTimer` | `HKLM\Software\RDC\WinHid` | 1 | The 1 ms timer while the helper runs (B11). Not `TimerResolution`, which is already an image `Parameters` value of the shared host with another meaning |
| `WheelMode` | each image's `Parameters` | 0 | Section 3 |

- The names are those of record 0001, 12.1, with `HelperTimer` new (section 9). They go into the settings table (`src/include/rdchset.tsv`, record 0008, 4.1) with their ranges.
- The helper reads the `HKCU` values at start and again when the key changes (`RegNotifyChangeKeyValue` where it exists, 3.51 and later; otherwise every five seconds).
- **Start.** Setup makes it start at logon. On NT 3.x and 4.0 it adds the item `RDCHMON` to the Startup group; on 2000 to 7 it writes the value `RdcHidMon`, the installed program's path in quotes, under `HKLM\Software\Microsoft\Windows\CurrentVersion\Run`, and its removal deletes the value. A second copy finds the mutex and exits.
- **Overlapped requests.** Each device worker owns its handle, request blocks,
  buffers and manual-reset events. On reopen or exit it closes the handle
  first. The control dispatch handles IRP_MJ_CLEANUP by cancelling the
  owner's queued waits and dropping capture. The worker waits for each
  outstanding request's completion event before reusing its block or buffer
  or letting the events be closed. This includes a pending version or
  capture request interrupted by Stop. NT 3.1 supplies CloseHandle and
  WaitForSingleObject for this sequence.

- **Switches:** `/exit` ends the running copy; there is no other switch. It
  repeats the request for up to five seconds if the running copy's message
  queue is full, and returns exit code 1 if it could not be delivered.

## 6. Build

- One 32-bit image, built with MSVC 6.0 from the NT line's build (`src/nt/build.cmd all` runs `src/win32/rdchmon/build.py`, which can also be run alone). It uses no C runtime: winhid's own entry point and `/NODEFAULTLIB`.
- Subsystem Windows, version 3.10.
- It imports only `KERNEL32`, `USER32`, `GDI32` and `ADVAPI32`. `WINMM` is loaded with `LoadLibrary`.
- The build checks every direct import against the NT 3.1 export lists of 2.1. Anything newer (`SetWindowRgn`, the low-level hook, `RegNotifyChangeKeyValue` where missing, the process image name for `NoAutoScroll`) is looked up with `GetProcAddress`, as the source does.
- x64 Windows runs the 32-bit helper. The control devices answer 32-bit callers with the same layouts (`LONG`, `ULONG` and `USHORT` only).

## 7. Tests and readings

**Host tests** (they fail before the code):

- `ParseKeys` on the default strings, on unknown names, and on more than four keys.
- The `NoAutoScroll` match.
- The version table of section 4, including the `XButtons` default.
- The driver's wheel gathering, with the plus or minus 50 hold, and the `WheelMode` routing per Windows version (3.51, 4.0 SP2, 4.0 SP3, XP, Vista).
- The capture dropped after one second with no fetch.
- The owner rule: a second file object refused; another session refused on XP; a session switch (the console moving from the owner's session to another) completes the owner's wait, drops its capture and gives the channel to the new console session's requester.
- Cleanup completing a pending wait; the waits completed at shutdown and when the device is deleted.
- The `wdmps2.c` path reaching the channel.
- The helper's setting clamps and middle-button modes.
- RDCHMON's device calls through the real PS/2 control dispatch and
  channel, including zoom layout, Ctrl ownership, the capture-loss notice
  after expiry and overflow, and pending I/O on reopen and exit.
- Left Ctrl pressed, held and released by the user during a pinch burst,
  refused and unseen input, and a hook that cannot be installed (4.2).
- The import check failing on a planted newer import.

**Readings** (batch B3, emulator readings), with the `synpad` pad (`profile=nav50`):

- NT 3.1, 3.51 and 4.0:
  - the wheel scrolls Notepad and File Manager;
  - two fingers moved sideways scroll horizontally;
  - the X buttons give back and forward in the helper's test window;
  - autoscroll with the middle button.
- XP: the horizontal wheel as `WM_HSCROLL`, through the PS/2 filter.

## 8. User-visible strings (approved by the maintainers)

- The helper's window title (hidden) and class: `RdcHidMon`.
- The test window's title, from the source's wheel test program, if it is built: `Wheel test`.
- `/exit`.
- The message of section 4.4, with the device's name or, without one, its instance ID on a line of its own: "Windows could not start the RDC WinHID driver for this device. Run Setup again. If the device still does not work, remove RDC WinHID: the device then goes back to Windows."
- The new setting name `HelperTimer`.
- `docs/using/` text: the settings of section 5, with their one-line meanings as above, the read-only autoscroll wording and the Vista and 7 limit of section 4.

## 9. What this amends

- **Record 0001, 15.1, decision 7 and rows B3 to B5.** The helper and its channel are no longer "written anew": by the maintainers' decision to reuse and cite USBWIN 1.3 code (with USBWIN 1.3 stated by them to be GPL-2.0-or-later, like WINUSB), the helper arrives from `usbwin:src/nt/tools/usbmon.c`, and the driver's channel is restored from the arrived WINUSB 1.4 code (section 2). `docs/legal-provenance.md`'s USBWIN line follows.
- **Record 0001, 12.1:** `HelperTimer` is added (`HKLM\Software\RDC\WinHid`).
- **Record 0001, B4:** `XButtons` defaults to 0 on 2000 and later, where Windows has its own X button messages.
