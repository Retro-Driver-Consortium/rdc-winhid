<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 0013: Status and calibration programs (release 1)

Status: accepted. The maintainers decided the first-release wording of this record as written; strings of other records keep their own status.

## 1. Scope

Requirement (maintainers): the first release has a status program whose icon changes on touch, and touch screen calibration on every platform. Touch pads get no calibration.

This record is the release 1 core for record 0011 sections 11.1 to 11.5 and roadmap tasks 5.2, 5t.8, 8.19 and 8.20: the status ABI and program, the capture protocol, the four-point fit and the shared COM tuple, the store with its single commit and release 1 recovery, and first use through Setup (0011 Q93) or the serial prompt (0002 section 15.2). What follows release 1 is listed in record 0014 (section 12).

- Calibration is for touch screens and pens on them. A fit is required on serial and resistive routes, which deliver no pointer until a valid fit is applied, and optional on USB and I2C HID screens in translate mode, which are factory aligned. Windows 7 native mode uses Tablet PC Settings.
- Pads have no capture, fit, reset, record or offer. Pad status, the tray on/off command and the task 5.2 settings remain.
- Release 1 uses the primary display (the whole screen on DOS and Windows 1.x to 3.x) and four targets.
- Calibrate is shown only when a screen or pen row with capture capability is present.

## 2. Release 1 per platform

| Platform | Status program | Calibration program and entry | Display | Store |
|---|---|---|---|---|
| DOS | `RDCHCFG.EXE /STATE` (Q99(a)) | `RDCHCFG.EXE /CALIBRATE`; resident INT 2Fh | VGA mode 12h, text fallback (Q95(a)) | Shared COM tuple in `RDCHID.INI` |
| Windows 1.x/2.x | The DOS command after exit | The DOS command after exit, then restart Windows | As DOS | As DOS |
| 3.x real/standard | `RDCHCFGW.EXE /STATUS`, WIN.INI `load=`, Q94(a) window; "Status unavailable" without DPMI in Windows 3.0 standard mode | `RDCHCFGW.EXE /CALIBRATE`; resident INT 2Fh, probes INT 2Fh AX=1686h at run time and uses ES:DI (through DPMI INT 31h AX=0300h and a `GlobalDosAlloc` buffer in standard mode). Without DPMI in Windows 3.0 standard mode, exit Windows and use `RDCHCFG /CALIBRATE` | Win16 full screen, DOS display on the fallback | As DOS |
| 3.x enhanced | `RDCTHLPW.EXE /STATUS`, WIN.INI `load=`, Q94(a) window | `RDCHCFGW.EXE /CALIBRATE on a qualified Win16 route; Windows 3.0 enhanced requires exit to DOS and RDCHCFG /CALIBRATE on a supported DOS route. RDCHID.386 PM entry (INT 2Fh AX=1684h, BX=6D42h) | Full-screen Win16 window | Tuple for the resident's port; `TouchCalData` in `RDCHID.INI` otherwise |
| 95, 98, Me | 9x `RDCHMON.EXE`, tray, Startup group | `RDCHCF32.EXE /CALIBRATE`; RDCHID.VXD DIOC, `\\.\RdcTouch` on 98/Me, `WK_GATE_OPEN` on 95 | Primary display | `HKLM\Software\RDC\WinHid\Calibration\<id>` (RDCHID.VXD, and RDCTOUCH on 98 and Me); hosted RDCTOUCH on 95 under the live PDO's software key (section 7.4 gives the exact parents) |
| NT 3.1, 3.5 | NT `RDCHMON.EXE`, status window. When startup is enabled, the first-logon Setup helper adds the monitor to the installing account's personal Startup (0011 section 7.2.4.1) | `RDCHCFN.EXE /CALIBRATE`; named control devices | Primary display | Owning service `Parameters\Calibration\<id>`; hosted RDCTOUCH under its W4 RegistryPath |
| NT 3.51, 4.0 | NT `RDCHMON.EXE`, tray on the 4.0 shell, window otherwise. When startup is enabled, on 3.51 the first-logon Setup helper adds the monitor to the installing account's personal Startup. On 4.0 Setup adds an Explorer link in Common Startup (0011 section 7.2.4.1) | `RDCHCF32.EXE /CALIBRATE`; named control devices | Primary display | Owning service `Parameters\Calibration\<id>`; hosted RDCTOUCH under its W4 RegistryPath |
| 2000 to 7, x86 and x64 | NT `RDCHMON.EXE` (32-bit on x64) per interactive session, tray, Run value `RdcHidMon` | `RDCHCF32.EXE /CALIBRATE`, 32-bit, DPI aware, launched with `ShellExecute` and the `runas` verb on Vista and 7; control devices and the RDCHMON serial pipe | Primary display, physical pixels | Owning service `Parameters\Calibration\<id>`; modern serial under `HKLM\Software\RDC\WinHid\Serial\Parameters\Calibration\<id>`, native view |

## 3. Status ABI

### 3.1 The block

Integers are unsigned little-endian unless stated; decode with byte accessors. The block holds no pointers, handles, strings, persistent identifiers, keys, coordinates or history.

| Offset | Type | Header |
|---|---|---|
| 0, 2 | u16 | Version 1; header size 16 |
| 4, 6 | u16 | Total size 16 + 24 * Count; entry size 24 |
| 8 | u16 | Bits: 0 status, 1 capture ABI, 2 activity withheld from this caller, 3 table overflow |
| 10 | u16 | Count, 0 to 32 |
| 12 | u32 | Revision, nonzero; changes when any byte this caller receives changes |

| Offset | Type | Entry |
|---|---|---|
| 0 | u32 | ID, nonzero |
| 4 | u32 | Generation, nonzero; changes on restart, replug or rebinding |
| 8, 10 | u16 | Kind: 1 pad, 2 screen, 3 pen, 4 refusal of unknown kind, 5 stick (section 14.1); readers drop other nonzero kinds (section 14.2); zero |
| 12 | u32 | State: 0 present, 1 enabled, 2 touching, 3 pen in range, 4 calibrating, 5 fault or refused, 6 native, 7 activity available |
| 16 | u32 | Reason: 0 manual off, 1 reserved zero, 2 external mouse, 3 binding refused, 4 device fault, 5 capture, 6 activity unavailable, 7 policy unavailable, 8 display binding mismatch, 9 serial stream unverified |
| 20 | u8 | Fit required: the route delivers only through a valid fit, saved or not |
| 21 | u8 | Calibration valid: a complete applicable fit or tuple is in force |
| 22 | u16 | Capabilities: 0 capture, 1 manual pad toggle, 2 optional fit, 3 shared tuple, 4 capture-ready with delivery off, 5 Save, 6 Reset |

Rows are unique by ID and Kind, sorted by ID then Kind. A device with finger and pen collections publishes a screen and a pen row with the same ID and generation; one lease covers both. Pad rows keep bytes 20 and 21 and all calibration bits zero; only capability 1 may be set. Producers publish reason 8 as zero. Status exposes no binding (section 6.4). For RDCTOUCH, the slot generation advances at each fill and at each device start, including a stop followed by a start. Stop ends any lease and write token. Unused fields are zero. Overflow publishes the first 32 rows and sets bit 3. The producer copies a snapshot under its lock and copies to the caller after releasing it.

Typing never reaches the block: Enabled and activity are computed without the typing policy, and typing changes no revision. The typing state is read only through the task 5.2 policy interface (capability bit 25) by the active session's agent. On NT, Touching and Pen in range go only to a caller in the active console session, by record 0009 section 3's rule (`IoGetRequestorSessionId` against `ActiveConsoleId` on XP and later, session 0 on 2000, one session on NT 3.x and 4.0 without Terminal Server). Detect NT 4.0 Terminal Server Edition by reading `Control\ProductOptions\ProductSuite` under the installed system's active control set and testing for the case-insensitive `Terminal Server` entry in the multi-string. Every caller on that edition gets the withheld view. A malformed or unreadable ProductSuite withholds activity. A missing ProductOptions key or ProductSuite value, or a zero-length ProductSuite multi-string, admits activity on every NT version. Withholding clears both bits, sets header bit 2 and uses a separate revision that activity never changes.

Publish touch activity on every route: PS/2 filters on every NT floor, including the WDM PS/2 filter with the console epoch; RDCTOUCH translate and native mode, with native activity from the native contact state; SMBus and I2C pads on every NT floor; I2C screens and pens; and the serial owners. On Windows 7 and later resolve `IoRegisterContainerNotification` at run time and use session-change notifications to advance the console epoch on detach and reattach, including for the same session ID. On older NT the epoch follows the sampled console ID; a same-ID detach and reattach between two samples with no input and no Status call is not seen because no OS API reports it there. A handoff clears activity and ends the outgoing session's capture before publication for the new epoch. On Windows 7 and later, Status uses the withheld view while notification setup is unavailable and retries setup on each Status request. Arming starts a new epoch so a same-ID handoff during the gap cannot qualify retained activity. Unload unregisters at passive level and lets the unregister call drain callbacks. WDM PS/2 samples the epoch for each byte in the ISR. A decoded frame qualifies for activity only if its bytes belong to one epoch, including when ALPS lookahead or expiry releases a pending frame.

Touching follows accepted contacts or pen tip-down after admission and before gestures; hover sets Pen in range. Lift, inhibit, capture, stop, unplug and session loss clear both. Reads never sample hardware; there is no event queue, latch or counter. Windows 7 adds session connect and disconnect notifications to the sampled console epoch so returning to the same console ID invalidates retained activity. Earlier systems use the sampled console ID. Native RDCTOUCH, PS/2, SMBus and I2C precision pads publish activity from their completed frames. When the I2C touch setting is off, record 0002 section 21.2 keeps delivery through the legacy digitizer layout where one is routed. Its row follows the legacy route for Enabled and reports activity from accepted contacts and pen tip and in-range bits, subject to the same console epoch. A screen or pen with no such route reports manual off. Independent mouse and keyboard collections keep their own routes. RDCTOUCH reports resource and transport failures during Start as device faults and uses binding refusal for an unsupported configuration or collection.

### 3.2 Calls

`src/include/rdchctl.h` allocates them after 810h to 813h: device type 8D42h, `METHOD_BUFFERED`.

| Operation | DIOC code (function, access) | PM/V86 AX, DOS AL | In / out bytes | Token at 16 |
|---|---|---|---|---|
| Status | 8D422050h (814h, any) | 38h | 0 / 16..784 | None |
| Begin | 8D42A058h (816h, write) | 39h | 24 / 40 | Zero |
| Read and renew | 8D42A05Ch (817h, write) | 3Ah | 24 / 224 | Lease |
| End or cancel | 8D42A060h (818h, write) | 3Bh | 24 / 24 | Lease or write token |
| Save, Reset, Verify | 8D42A064h (819h, write) | 3Ch | 88 / 32 | Lease, zero, check ID |
| Read fit identity | 8D42A068h (81Ah, write) | 3Dh | 24 / 224 to 485 | Zero |
| Stream check | 8D42A06Ch (81Bh, write) | 3Eh | Section 5.4 | Zero or check ID |
| Apply | 8D42A070h (81Ch, write) | 40h | 24 / 24 | Write token |
| INI writer gate | None | 42h | 24 / 24 including envelope | Gate token at 16 |

Status capacity below 16 fails with no bytes; from 16 to Total-1 it succeeds with the 16-byte header only, whose Total names the size to retry with.

815h stays reserved for Wait (record 0014); 81Dh and AL/AX 41h for the task 5.2 pad policy. Get Version bits: 21 Status, 22 reserved, 23 calibration ABI, 24 stream check, 25 pad policy, 26 enhanced-mode INI writer gate (04000000h). Only the RDCHID.386 PM entry advertises bit 26. Advertise only what is implemented; call nothing before a matching bit and wire version. On DOS, after the multiplex signature (AL=0 and the AL=FFh answer, BX='RD', CX='CH'), AL=3Fh is the version probe: no envelope; accept only CF clear, AX=1, BX='CH', CX='RD', bits in EDX.

PM/V86 and DOS calls carry an 8-byte envelope: u16 version 1, u16 buffer size, u16 operation, u16 result. SI gives the same capacity, at most 792. PM/V86 passes CX:DX (0007 section 8.4), DOS ES:DI. CF clear returns the bytes written in EAX or AX; other registers and flags are preserved. Bounds checks protect the resident and the VxD on every floor: SI is 16 bits; PM needs a present, writable ring-3 selector whose limit covers the span; V86 maps CX:DX in the caller's VM; DOS and V86 spans stay within 64 KB, below A0000h, unwrapped and outside resident or VxD memory; DIOC uses the 0007 range rules. Input is copied before the reply is written.

The INI writer gate is one driver-owned gate across all VMs on Windows 3.x enhanced mode. In a DOS box RDCHID.386 intercepts the resident multiplex AL=3Fh discovery probe and identifies the .386 protocol. After discovery, obtain the V86 entry with INT 2Fh AX=1684h, BX=6D42h and repeat the version probe there with AX=003Fh (same register reply, no envelope). Both probes advertise only capabilities actually served and authorized on the V86 path and leave bit 26 clear. All subsequent repository client calls in the box, including Status, Identity when authorized, and capture and cleanup calls when supported, use that entry and its CX:DX convention. A missing or mismatched entry ends discovery without falling back to a displaced resident. Win16 discovers bit 26 through the .386 PM Get Version entry. AX=0042h through the V86 entry returns result 10 (refused on this route) for a well-formed envelope. AX=0042h through the PM entry accepts caller kind 2 in the Win16 system VM. Caller kind 1 is reserved. The plain resident leaves bit 26 clear and does not implement 42h. The 9x VxD and NT have no DIOC for this gate; section 7.1 uses OS-enforced gates there.

| Offset | Type | Gate request and reply, envelope included |
|---|---|---|
| 0, 2 | u16 | Version 1, capacity 24 |
| 4, 6 | u16 | Operation 42h, result (zero in request) |
| 8, 10 | u16 | Command 1 Try acquire or 2 Release; caller kind 2 Win16 |
| 12, 14 | u16 | Current Win16 task handle; zero |
| 16, 20 | u32 | Gate token; zero reserved |

The driver keys ownership by the actual calling system VM and Win16 task handle. The Win16 adapter takes GetCurrentTask. PM requests require kind 2 and a nonzero task handle. The token binds subsequent calls to this acquisition; these cooperative caller IDs and tokens serialize repository writers, and do not confer access to a file or replace OS authorization. The driver checks the whole input and output before taking or releasing the gate. Each valid request returns 24 bytes, echoing command and caller except for the busy owner kind in section 7.1. Result 0 succeeds, 5 is busy and 6 is stale or wrong owner/token. Malformed, short or unsupported requests use the transport results of section 5.1. Only successful Try acquire returns a nonzero token.

Try acquire never waits. A free gate grants a fresh nonzero driver-issued token. A different caller gets busy with a zero token. Reentry with the same owner and its current token returns the same token without increasing a hold count; a token-zero repeat by the owner is busy. Reentrant code must borrow the outer ownership and leave acquisition and release to the outer operation. Release with matching VM, caller and token clears ownership exactly once; stale release cannot clear a successor. Reject token reuse during the loaded driver's lifetime, reporting unavailable if the sequence is exhausted. Serialize the check and change in the .386, with no DOS calls inside the driver lock.

Plain-DOS writers install private INT 23h and INT 24h handlers before opening GAT and save the previous vectors. Ignore Ctrl-C by returning from INT 23h and respond Fail (AL=3) to INT 24h. Qualify the DOS Fail response before mutation. The handlers make no DOS calls. Restore the vectors after closing GAT or after acquisition fails. DOS file errors follow the normal recovery path.

For Win16 on 3.1 and later, resolve ToolHelp NotifyRegister at run time and register successfully for NFY_EXITTASK before Try acquire. Record the task and token in the callback registration's lifetime context. On the owning task's exit, release that exact acquisition; ignore notifications for other tasks. Use the same token check on delayed cleanup as on explicit release. Keep the notification armed through GAT close and gate release, then unregister it. Win16 writers keep the GAT handle private to the owning task's DOS file context; no duplicate or inherited handle may outlive task rundown. Do not call DOS file services from the exit callback. Windows performs handle rundown. Destroy_VM for the system VM and Windows exit clear the Win16 acquisition during teardown. Section 7.1 covers a successor arriving before rundown is complete.

Stock Windows 3.0 enhanced mode has no qualified Win16 task-exit notification. Win16 writers there, and Win16 writers with unavailable ToolHelp or failed registration on a later floor, refuse before Try acquire and use the exit-to-DOS continuation. Read-only clients still work. RDCHCFGW and enhanced Setup use the PM entry when qualified. DOS-box clients use the V86 entry for live calls and refuse settings mutations. Every enhanced-mode writer needs the .386 gate, even for first creation. Section 9.1 gives the Setup continuation.

Save flag 3 authorizes a repair candidate with token zero; flag 4 authorizes re-Apply of the already committed canonical record with token zero. Both use the existing 88-byte Save request and 32-byte success reply, ordinary write authority, ID and generation checks, and the busy exclusion of token-zero Reset. For flag 3 validate the restored fit or reset, including serial credential and route, and require a revision newer than the producer. For flag 4 validate the exact canonical record and require its revision newer than the producer; the client does not rewrite the store. Use the section 6.1 mode 4 record for the shared COM tuple; the store validates the complete tuple. Apply uses the resulting write token and section 7.1 verification. A required-fit route may restore a verified fit while it is the only pointer; for an explicit repair to a reset or blank state, show the loss of delivery and obtain confirmation using the ordinary Reset pointer safeguard before committing while the screen is in use.

| Producer | Discovery |
|---|---|
| RDCPS2, RDCSMB, RDCHIDI (NT) | `\\.\RDCPS2`, `\\.\RDCSMB`, `\\.\RDCHIDI` (record 0008) |
| RDCTOUCH | `\\.\RdcTouch` of 0002 section 23 (98, Me, 2000 to 7; hosted link on NT 3.1 to 4.0; `WK_GATE_OPEN` on 95). One row, or a screen and a pen row, per occupied slot: ID = slot index + 1, generation = the slot generation, advanced at each fill and at each device start (including a stop followed by a start). Stop ends any lease and write token. No per-device interface. |
| RDCTSER (NT 3.x, 4.0) | `\\.\RDCTSER` |
| Modern serial (2000 to 7) | `\\.\pipe\RdcHidSerial` (section 5.4) |
| RDCHID.VXD, RDCHID.386 | DIOC on 9x; PM/V86 through INT 2Fh AX=1684h, BX=6D42h |
| DOS resident | INT 2Fh, assigned AH C0h to FFh |
| USB pads | Defined with task 8.5 |

### RDCHID.VXD Status

On 95, 98 and Me the VxD serves read-only Status to the local session.
It advertises Status while driver admission is open. With no owned pad,
screen or pen, it returns a complete zero-row Status block. The tray
shows "No touch device" when the census is complete and empty. A missing
required source, absent Status capability or failed Status reply leaves
the census incomplete.
PS/2 and SMBus pads each have a fixed slot. I2C uses four live slots.
The served serial screen has a fixed slot after the I2C slots.
One slot supplies both rows for a combined screen and pen. Slot IDs
are slot indices plus one and each start advances the slot generation.
Stop removes the rows before the slot can be reused. The PS/2 slot also
carries a stick row (section 14.3). Relative mice other than a stick and
keyboards have no Status kind. A PS/2 pad routed through SMBus has only
the SMBus row. The Status call grants no capture or write authority.
The caller can retry a header-only reply at its Total size. On this
route the header also flags overflow when the caller's buffer omits
rows. Status never reads the bus.

### 3.3 Census

Setup supplies the installed producers. A source not installed is absent; an installed PnP producer (RDCTOUCH) without a link or occupied slot is absent (no device); a readable source gives its rows (none is empty), and only a row with Present set counts as a device; an open, version or read failure, or an installed non-PnP service without its endpoint, is unavailable and makes the census incomplete. While visible, the status program reads each open source every 100 ms (Draft) and retries the others every 5 s; hidden, it reads nothing. A stale handle discards that source's rows and reopens. Touches shorter than the interval can be missed.

## 4. Status program

Section 2 names the program and start on each platform. RDCTHLPW also owns enhanced-mode feedback and the serial first-use prompt; the 9x RDCHMON is an ANSI build for the 95 API floor, and RDCWHL stays the wheel program. `RDCHCFG.EXE /STATE` prints one Draft token and CRLF (TOUCHING, PEN_IN_RANGE, PAD_ACTIVE, TOUCH_READY, PAD_DISABLED, ERROR, NO_DEVICE, CALIBRATING, NOT_READY, UNAVAILABLE) and nothing else; ERROR and UNAVAILABLE set ERRORLEVEL 1. There is no TSR UI.

In real and standard mode RDCHCFGW probes INT 2Fh AX=1686h at run time. Real mode calls the resident directly with ES:DI; with DPMI in standard mode it passes the real-mode ES:DI through INT 31h AX=0300h using a `GlobalDosAlloc` buffer. Windows 3.0 standard mode without DPMI has no resident Status transport. The RDCHCFGW status window shows "Status unavailable" and directs the user to exit Windows and use `RDCHCFG /CALIBRATE` (section 8).

The icon shows the highest state among readable rows:

| Order | State | Icon | Predicate |
|---|---|---|---|
| 1 | Touching | 201 | A present, enabled, non-captured row with Touching |
| 2 | Pen in range | 202 | Same, a pen with Pen in range |
| 3 | Pad active / Touch ready | 203 | A present, enabled row without fault or capture (Touch ready when no pad is ready) |
| 4 | Pad disabled | 204 | A present pad with reason 0 or 2 |
| 5 | Error or refused | 205 | A fault or refusal row, unless row 8 applies |
| 6 | Not ready | 206 | Otherwise, any present row not matched by rows 1 to 5 |
| 7 | No touch device | 206 | The census is complete and has no present row |
| 8 | Unavailable | 205 | The census is incomplete and has no present row. This takes precedence over any non-present fault or refusal. |

An incomplete census adds the detail "Some sources unavailable". A non-present row contributes fault or refusal detail without counting as a device. Per-device detail shows each row's reasons, concurrent faults, access denied, unsupported version, "Needs calibration" (only when a required fit is missing) and, on modern NT, a serial screen in use by another session.

Icons 201 to 206 are original drawings at 16x16 and 32x32, 4-bit and 8-bit with masks, distinct in 16 colours. Record 0001 section 12.6 supplies the tooltip and Settings, Turn touch pad off, Turn touch pad on and Exit; Calibrate, Quick save (report + snapshot), Diagnostics and About follow Settings. Quick save starts the child and reports its result as described in record 0016, section 3. The per-user `QuickSaveKey` is off at 0. Values 1 through 4 select Ctrl+Alt+F12, Ctrl+Shift+F12, Ctrl+Alt+F10 and Ctrl+Alt+F9. Calibrate opens `/CALIBRATE` with a chooser when several screens qualify. The RDCHCF32 manifest declares `requestedExecutionLevel` as `asInvoker` to keep Settings unelevated. On Vista and 7, when elevation is needed the `/CALIBRATE` entry and the tray Calibrate item use `ShellExecute` with the `runas` verb to launch `RDCHCF32 /CALIBRATE /ELEVATED`. A process already elevated or on a system without UAC proceeds directly. The `/ELEVATED` entry checks that it is elevated where UAC exists and never relaunches itself. Diagnostics opens the report UI (0011 section 3.4). The pad toggle and an optional hotkey (no default) use the task 5.2 policy interface and are hidden until it ships.

`ShowStatus` (dword 0..1, default 1, absent means shown) lives in `HKCU\Software\RDC\WinHid` on NT and profiled 9x, `HKLM\Software\RDC\WinHid` on unprofiled 9x and WIN.INI `[RdcWinHid]` on 3.x; DOS has none. It controls visibility only; wheel, feedback, policy and serial work keep running. Add it to `src/include/rdchset.tsv` (client reader; win3, 9x, nt3, nt4, w2k-7; `docs/using/status.md`).

The maintainers' decision that the status icon is shown after installation replaces the earlier default (absent meant hidden, Q92(a)). It applies on the systems with a tray: Windows 95, 98, Me, NT 4.0 and 2000 to 7.

- An absent value means shown. A value that is there is kept, by upgrade too: nothing but the user's choice writes it.
- Where there is no tray (NT 3.1 to 3.51, Windows 3.x) nothing opens by itself: an absent value means hidden there, and an explicit 1 keeps opening the small window on NT 3.x.
- The choice is the tick box "Show the status icon when Windows starts" in RDC WinHID Settings and a checked item of the same name in the icon's menu. Both write the current user's value, and the icon goes or comes at once. The running program acts only when the value changes, so `/STATUS` and Exit hold until then.
- At logon a refused icon is tried again at each tick and no window stands in for it; `/STATUS` still opens the window.
- With the value 0, RDCHMON shows nothing at logon. On 98 and Me it then ends at once unless a quick-save key is set; on 95 it stays for the wheel (record 0034, section 7), and on NT it stays as the wheel, button, serial and first-use program. Settings starts it again when the box is ticked or a quick-save key is chosen.

One instance per session through the existing RdcHidMon mutex and window class in the session namespace; a second `/STATUS` start posts a registered show message, which carries no data, and exits. Without a tray, or when registration fails, use the Q94(a) small window with the same keyboard commands, and register again on shell restart. Tray Exit hides the view for the session; `RDCHMON.EXE /exit` stays the process shutdown and Setup quiesce.

## 5. Calibration capture

### 5.1 Requests and replies

| Offset | Type | Header of every request and reply |
|---|---|---|
| 0, 2 | u16 | Version 1; payload size |
| 4, 8 | u32 | ID and generation from Status |
| 12 | u16 | Kind from Status |
| 14 | u16 | Flags: Begin 1 finger, 2 pen; Save 0 save, 1 reset, 2 verify, 3 repair, 4 authorize re-Apply; Stream check subcommand |
| 16 | u32 | Token; echoed on success, zero on error |
| 20, 22 | u16 | Result (replies); zero |

| Payload | Offset | Contents |
|---|---|---|
| Begin reply | 24 | Four u16 source bounds: native protocol bounds for the tuple, else 0, 65535, 0, 65535 |
| Begin reply | 32, 36 | u32 inactivity limit 5000 ms; u32 cap 180000 ms (Draft) |
| Read reply | 24 | u16 count 0 to 16; u16 bit 0 overflow; u32 zero |
| Read reply | 32 + 12 * i | u32 ms since Begin, u16 x, u16 y, u16 flags (0 down, 1 in range, 2 multiple contacts, 3 wrong tool, 4 discontinuity), u16 zero |
| Save input | 24 | The 64-byte record of section 6.1 |
| Save reply | 24, 28 | u32 write token; u32 new revision |
| Identity reply | 24 | u16 binding length 1 to 192; u16 store kind (1 RDCHID.INI, 2 9x machine key, 3 NT service Parameters, 4 hosted RegistryPath, 5 modern serial key; section 7.4 gives the exact parents); u32 revision; at 32, 192 bytes of ASCII binding; store kind 4 may add the path extension below |

Hosted RegistryPath extension. Capacity below 224 is short (result 3). From 224 to 485, store kind 4 returns the extended reply when the producer can supply the installed parent of Calibration (including Parameters where applicable) and the capacity holds 226+n. Otherwise it returns the fixed 224-byte reply. Other store kinds return exactly 224 bytes. The extension appends a u16 byte count n at 224 and n bytes at 226, with no NUL or padding. The path contains 1 to 259 bytes of 20h-7Eh, is relative to HKLM and has no leading or trailing backslash and no empty component. A first component named HKLM is a key name. The producer strips the "\Registry\Machine\" prefix of an NT RegistryPath and includes the extension in the header payload size. Clients offer 485 and accept 224.

Results: 0 success; 1 unsupported, 2 malformed, 3 short output, 4 unauthorized are transport failures (DIOC failure with zero bytes, or CF set with the code in AX/EAX, payload untouched); 5 busy, 6 stale or absent, 7 expired, 8 validation failure and 10 refused on this route are 24-byte replies with CF clear; 9 means durable but deferred until restart (Apply only, section 7). Framing, access, reserved fields and output capacity are checked before any side effect; unused output is zero; a retry with full capacity has no side effect.

### 5.2 Authority and the lease

| Floor | Who may capture and commit; what ends the lease |
|---|---|
| DOS, Windows 3.x (all modes), 95, 98, Me; hosted RDCTOUCH on NT 3.1 to 4.0 | The holder of the lease token from Begin; there is no caller ownership check on this route. Hosted RDCTOUCH uses this rule on NT 3.1 to 4.0 with one interactive session; capture is not offered on NT 4.0 Terminal Server Edition. Its commit is protected by the registry ACL on the W4 RegistryPath and the kernel readback at Apply. Ends on End, 5 s without Read, the cap, Windows start (INT 2Fh 1605h ends a resident lease), Windows exit (1606h; the .386 ends its lease before the resident resumes), destruction of the owning VM, and mode handover. |
| NT kernel producers (except hosted RDCTOUCH on NT 3.1 to 4.0) | An open with write access, granted by the device ACL to Administrators and SYSTEM (0008 section 5.3), from the console session (section 3.1; capture is not offered on NT 4.0 Terminal Server Edition, which exports no requester session). The lease is bound to the Begin file object and ends on its cleanup, inactivity or the cap. Elevated program on Vista and 7. |
| Modern serial | RDCHMON impersonates the pipe client: Administrators in the token (elevated on Vista and 7) and the client in the active console session. The lease is bound to the pipe instance and ends on disconnect, inactivity or the cap. |

A duplicated handle neither moves nor extends a lease. The owner process is not watched separately: cleanup, disconnect and the 5 s limit end a dead owner's capture. Reset (token zero) is busy while a capture holds the owner. On routes that rely on token serialization, Begin, token-zero Reset, Verify, repair, re-Apply and Stream check Start also return 5 (busy) while another owner of the same locator (section 7.5) holds a lease, a write token or a running stream check. Reset uses the route's write authority where one is enforced. Hosted RDCTOUCH on NT 3.1 to 4.0 enforces no caller authority at the producer for token-zero Reset. The registry ACL protects the stored value, and the kernel readback at Apply validates it. For a required-fit route, the client checks its pointer census for another present, enabled owner whose delivery survives the operation (section 8). The producer returns result 10 for pads, refusals and Windows 7 native rows, and for an owner without a locator (section 7.5): Identity, Save, Reset, Verify, repair, Begin and Stream check Start.

### 5.3 Capture rules

The Win32 chooser and capture window share one private window class.
Register it on the first open, remember a successful registration for
the process lifetime, and retry if the initial registration fails.
Closing a view destroys its window. Process exit releases the class.
Keep checking both registration and window creation failures. A host
fixture opens the chooser and then capture with a Windows 95 fake that
returns zero with no last error on duplicate registration.

| Delivery owner | Lease and diversion |
|---|---|
| RDCTOUCH translate | One lease per slot over its finger and pen rows; divert only the selected collection, before gestures |
| RDCHIDI, VxD and .386 I2C | One lease per physical device over its collections |
| RDCTSER, resident, .386 and VxD serial, modern serial | One lease per COM claim; divert only the verified stream |
| Windows 7 native, other | No capture |

Begin is refused when the selected reports or output cannot be separated from other live input. A verified serial screen without a valid fit is Present, Fit required and capture-ready, with Enabled and Calibration valid clear: capture runs while ordinary delivery stays off.

Before diverting, the producer releases held output and needs an observed lift (or known up) before the first down. End and every teardown erase the queue, release output and resume on fresh input after an up; suppressed input is never replayed. Read renews only inactivity. The cap (180 s, Draft) runs from Begin: (4 targets + 1 retry) times the 30 s maximum target timeout, plus 30 s of preview. Nothing extends it; at expiry the producer restores delivery on its own. Clocks are wrapping 32-bit milliseconds compared by difference; DOS and real/standard use the clock route of 0010 Q41.

Samples queue in source order with every tool, validity and level transition; unchanged-level positions coalesce to one per 10 ms. The queue holds 16; Read drains up to 16; clients read at most every 20 ms. Overflow discards the batch, flags the next Read and drops down data until an up (tip-up for a pen); the client then redraws the current target within its deadline without spending the retry.

During capture the owner refuses INFO, CONTACTS, both vendor feature reads and coordinate-bearing debug or diagnostic reads (busy, zero bytes) and withholds the diverted row's activity; teardown erases capture state before reopening them. Owners serving this ABI refuse `TWC_CALIB_ON` and `TWC_CALIB_OFF` on both command transports; the old calibration gate log lines go.

### 5.4 Serial routes

The first verification follows 0010 slice 9 and Q40, for an unverified pair only. Stream check subcommands: 1 Start (token zero; input 28 with the expected revision at 24; reply 32 with the 2000 ms deadline at 24), 2 Read result (token = check ID; reply 32 with u16 state at 24: 0 running, 1 verified, 2 no valid frames, 3 cancelled, 4 serial port in use (Draft)), 3 Cancel (24 / 24). Three consecutive valid coordinate frames within two seconds verify; a timer independent of polling ends the check and releases the temporary claim; a terminal result is kept 30 s (Draft). Save with flag 2 and the check ID makes it durable: for store kind 5, a sealed mode 0 record with point count 0, the port protocol and the verified baud (zero after no valid frames) at the next revision, superseding any earlier fit; for a tuple, the verified baud in `Verified` or zero after no valid frames, which is also recorded under 0010. After repair leaves a blank unverified shared COM tuple (section 7.3), run this stream check for the selected protocol and baud. Save verification above the repaired revision and Apply it before ordinary capture. Use the applicable restart instruction when the route returns deferred.

**A controller named by `auto`.** The rule for every serial owner; `auto` stays selectable and must be calibratable. The owner reads the port and the decoder names the controller after three good packets (ELO SmartSet, MicroTouch or eGalax, at 9600 baud unless the setting names a rate). Until then there is no binding and no pointer; the row is Present, Fit required, capture-ready, with capture and save offered. Stream check Start is accepted without a binding, with expected revision 0. The check runs on the same port, the detection names the controller, and the check then completes under its ordinary rule. Binding (section 7.4) and Identity follow the detected controller from that moment, so the client reads Identity after the check, and Save with flag 2 and the fit Save store under that name and the verified baud. ID and generation do not change when the binding appears or changes: the port is the same. A check that ends with no valid frames while nothing is detected has no binding: nothing is saved, and the client says that no valid frames came, so that a person with another controller names it in the setting. The owner does not rewrite the setting.

**A controller found before.** Three good packets name a controller, so a short first touch after a start would be used up. Where exactly one of the three `auto` candidates has a stored four-point fit for this port, the owner takes one good touching packet of that controller as its name, and the packet is delivered through that fit. A lift does not name it: the candidates share first bytes of a lift. Another controller fails that test and is detected as above; a controller that goes bad later is dropped as before and the preference with it. With none or two stored, nothing changes. The NT 3.x and 4.0 image and the status program change nothing before the packet; RDCHID.VXD reads the store only when it opens the port, so it takes the stored binding from the start and rebinds if another controller is detected.

On 2000 to 7 the active console session's RDCHMON holds the machine-wide COM lease (0011 section 11.3) and creates `\\.\pipe\RdcHidSerial` with an explicit DACL. It grants Administrators and SYSTEM full control and grants interactive users client-end read data, write data, read attributes and synchronize only. The server alone creates instances in normal operation. Administrators and SYSTEM are trusted exceptions to the client-end restriction on instance creation. The grant to interactive clients omits `FILE_CREATE_PIPE_INSTANCE`, and clients open with explicit read and write data rights. On 2000 SP2 and later the first creation uses `FILE_FLAG_FIRST_PIPE_INSTANCE`. If initial creation fails, RDCHMON serves nothing, reports the serial source unavailable and logs nothing about input. RDCHMON applies the console-session activity filter of section 3.1 using the impersonated client's `TokenSessionId`. If impersonation fails or the session ID is unavailable, Status returns the withheld view: Touching and Pen in range are clear (Activity available is unchanged), and header bit 2 is set. Protected capture operations are refused. The client checks the server's session against the active console session where `GetNamedPipeServerSessionId` exists (Vista and later) and rejects a mismatch. On earlier systems it accepts the residual case: the pipe carries only touch samples as input activity, and the elevated client still commits through its own registry write. A message is u32 control code, u16 payload bytes, u16 output capacity, payload; a reply is u16 transport result, u16 payload bytes, DIOC payload; at most 800 bytes. Status is open to local interactive clients. The server disconnects cross-session clients on identification and serves one reply per unauthorized connection, with a bounded interval to read the reply. The active-console agent creates `Global\RdcHidSerialOwner` with an explicit DACL granting only its account wait, release and security inspection rights. Before waiting it verifies that the object is a mutex owned by that account and that its DACL matches. A conflicting or inaccessible object makes the serial source unavailable. A watchdog independent of the pipe and UI threads ends capture and releases held output.

## 6. Fit

### 6.1 Domains and the record

| Adapter | Source domain |
|---|---|
| USB and I2C HID | twhid normalized logical 0 to 65535, before orientation, range or clipping |
| Non-shared serial | 0 to 65535 after one protocol normalization |
| Shared serial (tuple) | Native bounds from Begin, span 1 to 65535; sample = round((n - min) * 65535 / span), native = min + round(sample * span / 65535) |

Targets are monitor-local 0 to 65535 at the inset points 8192 and 57343 (top left, top right, bottom left, bottom right; the 1/8 inset of 0002 section 15.2). A valid mode 2 fit maps the source straight to the display and replaces correction, orientation and range (0002 section 15.2 stages 1 to 3) for its device; release 1 applies one fit per binding to both the finger and pen collections. Orientation and range settings apply only in mode 0. Mode 4 is the 0010 tuple and the whole mapping of its port (0002 section 15.3).

| Offset | Type | Record, 64 bytes (wire and registry) |
|---|---|---|
| 0, 2 | u16 | Version 1; size 64 |
| 4, 6 | u16 | Mode: 0 identity or reset, 2 four-point affine, 4 shared COM tuple (1 and 3 reserved for record 0014); point count 0 or 4 |
| 8 | six s32 | Q13 a, b, c, d, e, f (mode 2) |
| 32, 40 | four u16 each | Tuple native RawXMin to RawYMax; tuple oriented TouchXMin to TouchYMax, ascending (mode 4) |
| 48, 50 | u16 | Tuple flags: 0 swap, 1 invert X, 2 invert Y; protocol: 1 elo, 2 mtouch, 3 penmount, 4 egalax (serial) |
| 52, 54 | u16 | Bound rotation 0, 90, 180 or 270, or FFFFh unbound; zero |
| 56, 60 | u32 | Verified baud (serial; 0 unverified); store revision, nonzero |

Fields a mode does not use are zero. A blank tuple is mode 4 with count 0, raw bounds zero, full oriented range and flags zero. Reset writes mode 0, or the blank tuple on the shared port, keeping protocol and a matching verified baud. A record applies only when its protocol and verified baud match the port settings; Settings clears the credential in the same write when it changes protocol or baud (0002 section 15.3).

### 6.2 Arithmetic

Client and driver share the C89 integer code of `src/core/calib`: no floating point, no native 64-bit type. New divisions round to nearest, ties away from zero; arrived `tw_cal_scale` keeps truncation.

- Fit: least squares over the four points with centered sums Cxy = N*sum(x*y) - sum(x)*sum(y) and likewise; slopes by the 2x2 determinant (zero rejects); Q13 slopes rounded once; intercepts from the means with the rounded slopes and a 65535 divisor factor. Signed 96-bit words: |C| < 2^36, products < 2^73, scaled numerators < 2^86.
- Apply: (a*x + b*y + c*65535) / 8192, likewise with d, e, f; rounded and clamped. Require |coefficient| < 32768 and every sum at the four source corners in [-2^30, 2^30 - 1]; accumulate in two words.
- Geometry: every triangle of three source points has an absolute doubled area of at least ceil(65535^2 / 64) = 67106817; the normal-equation determinant Cxx*Cyy - Cxy^2 is nonzero. The fitted linear determinant a*e - b*d may have either sign (mirrored or swapped wiring). Its magnitude must be at least 2^20 in Q26 units (2^26 / 64).
- Tuple: the mean left-to-right and top-to-bottom raw changes each have one dominant axis, and the axes differ; swap and invert to make both positive; average the two observations per target edge; extrapolate r(t) = r0 + (r1 - r0) * (t - t0) / (t1 - t0), t1 > t0, to t = 0 and 65535; undo inversion (min + max - r), sort and clip to native bounds; normalize and orient the edge means through those bounds, extrapolate again and clip the oriented range. Narrow only after clipping.
- Interpolation lo + round(v * (hi - lo) / 65535) and pixel or cell conversion use the same 96-bit multiply, divide and round.

| Fixture | Expected |
|---|---|
| Triangle (0,0), (65535,0), (0,65535) | Doubled area 4294836225 |
| Triangle (0,0), (65535,0), (65535,1000) | 65535000, below 67106817: reject |
| Four full-domain identity corners | Cxx = Cyy = 17179344900, Cxy = 0, Q13 (8192, 0, 0, 0, 8192, 0); X sum at (65535,65535) = 536862720 |
| Inverted X, source and destination corners at 0 and 65535 as in the full-domain identity | Accept; Q13 (a, b, c, d, e, f) = (-8192, 0, 8192, 0, 8192, 0) |
| Swapped axes, source and destination corners at 0 and 65535 as in the full-domain identity | Accept; Q13 (a, b, c, d, e, f) = (0, 8192, 0, 8192, 0, 0) |
| Inverted X, source corners at 0 and 65535, destination corners at 8192 and 57343 | Accept; Q13 (-6144, 0, 7168, 0, 6144, 1024) |
| Swapped axes, source corners at 0 and 65535, destination corners at 8192 and 57343 | Accept; Q13 (0, 6144, 1024, 6144, 0, 1024) |
| Interpolation v = 65535, lo = 65535, hi = 0 | Product -4294836225, quotient -65535, result 0 |
| Tuple r0 = 65535, r1 = 0, t0 = 0, t1 = 1, t = 65535 | Sum -4294770690, clipped to 0 |
| DOS text, 20 cells on one axis | Half cell 1639; residual 1500 passes, 1640 fails |

### 6.3 Acquisition and preview

Win32 Settings disables its main window while calibration runs, including
while it waits for an elevated calibration child. The message pump still
dispatches paint and preserves WM_QUIT. Settings restores input on return
or child completion. Host fixtures check the disable and enable sequence
for success, cancellation, failure and the child handoff.

A target counts after a clean lift and a stable down for TouchCalHold (default 400 ms, 100 to 2000, Draft) with every sample within 1024 units of the first and at least two observations; the point is the integer average. Motion, several contacts or the wrong tool restart the hold. Each target has TouchCalTimeout (default 30 s, 5 to 30, Draft); hover never counts. Both are client values outside the record (0002 section 15.3).

A residual above 1311 units (2 percent) on either axis, or the half cell on DOS text if larger, fails. The target with the largest leave-one-out error (affine) or forward residual (tuple), ties in target order, is retried once; a second failure offers Retry or Cancel. The preview traces mapped samples with Accept, Retry and Esc and ends after 30 s idle. All steps work from the keyboard; observations come only from the selected screen. The Test page uses delivered pointer messages and takes no lease. Drawing data is capped at 256 positions and erased with the samples.

### 6.4 Display binding

- Modes 0 and 4 carry no binding and always apply.
- Mode 2 binds only facts that change the mapping: the display rotation where the system reports one (`DM_DISPLAYORIENTATION` on XP and later), FFFFh elsewhere. Monitor identity joins when a chooser exists (record 0014). Resolution, colour depth, refresh and BIOS mode never take part; the fit lives in monitor-local normalized space.
- An unbound record applies. In release 1, the calibration program and Settings compare the bound rotation with the current display rotation from `EnumDisplaySettings` only when the caller is authorized to read Identity, the bound fit is readable and the current rotation is available. On mismatch they show "Needs calibration" with a Calibrate offer; delivery through the fit continues. If any prerequisite is missing, Settings shows no rotation detail. The missing-required-fit detail is independent; the tray shows "Needs calibration" only for a missing required fit. Record 0014 defers tray-side rotation detail and the pending-fit mismatch rule.
- The client checks the display before each target and before Save; a change ends the capture.
- The Win32 capture window records the primary display width, height and rotation at open.
  On every system width and height come from the screen DC, else the system
  metrics; a display driver can report `EnumDisplaySettings` success with a size
  unrelated to the screen. `EnumDisplaySettings` supplies only the rotation, when
  the mode reports `DM_DISPLAYORIENTATION`. On Windows 95 the client does not
  call it, and the rotation stays unbound.
  WM_DISPLAYCHANGE compares each dimension it carries, where nonzero, with the
  value recorded at open, and rechecks the current values. Matching geometry
  leaves capture running. A width or height carried by the notification that
  differs from the recorded one is latched, even if the original size returns
  before the notification is handled. A difference in width, height or rotation
  that the client samples, in the notification handler, at a target, in preview
  or at each poll of the start and retry prompts, is latched as well. A latched
  change ends capture. A transient change that returns to the recorded size and
  rotation before the client samples it, and is not carried by a notification,
  such as a same-size rotation and back, is not detected.
  Target and preview polling honour the latch without further input, and so do
  the start and retry prompts, which close with the display-changed result. If
  Save authorization sees the change, the client releases the store and capture
  before reporting the display change. The host fixtures cover idle target,
  idle preview, the start and retry prompts and Save authorization (calibration
  client host records).

### 6.5 Display per family

DOS switches to graphics only from a restorable VGA text mode or mode 12h. It saves BIOS mode, page, cursor, VGA registers, DAC palette, font and the text pages or four planes in allocated memory and restores them on every exit. If saving fails it stays in the current text mode with targets at the cell centers nearest the insets, and refuses if neither path is restorable. Graphics is the default; the opening screen offers Text mode by key.

Windows 3.x uses a full-screen Win16 window on each version's documented API floor; replies are copied synchronously into owned storage (0010 Q38). The window, timers and capture are closed before enhanced mode hands back to the resident.

RDCHCF32 is DPI aware through its manifest and through `SetProcessDPIAware`, loaded by name, on Vista and later, so targets and preview are in physical pixels; width and height come from `GetDeviceCaps` on the screen DC, else the system metrics, and the rotation from `EnumDisplaySettings`. RDCHCFN on NT 3.1 and 3.5 uses base Win32 controls and the same core.

## 7. Storage and commit

On a Win32 stale-calibration retry, the live row must still match the
original source, slot, generation and kind. A replacement in the same
slot is reported as a disconnection. The Win32 client host fixture
covers slot reuse while a second device keeps the control device open.

Status IDs are never store keys. Section 7.4 defines the binding ID, its encoding, the store roots and the observation of a store; section 7.5 defines the locator, owners, reload, shared records and exclusion. Identity gives the binding and producer revision only to an authorized writer; it is never exported.

| Store | Form |
|---|---|
| Shared COM tuple | [Calibration COMn] in the canonical RDCHID.INI (0010 Q33(a)); 0010 slice 9 keys, TouchCalRevision and TouchCalCrc |
| Other INI routes | [Calibration <id>] with TouchCalData as 152 uppercase hex digits |
| INI image | Format marker and terminal [End]; unrelated settings remain editable |
| Registry | TouchCalData and TouchCalBackup under the section 2 key |

### 7.1 Ownership and transaction order

All mutations, including Settings, reports, Setup, removal and recovery, use the canonical local path or installed binding key and view. Resolve aliases before choosing the gate. No store I/O in a resident interrupt or poll handler. Startup loads through the documented service before input admission.

| Adapter | Try and hold | Acquisition check and outcome |
|---|---|---|
| DOS and Win16 | Open the permanent sibling RDCHID.GAT using INT 21h AH=3Dh, AL=92h (read/write, deny all, private). Bootstrap with AH=5Bh, close and retry the exclusive open. Win16 uses the supported DOS file path, through the system VM in enhanced mode and DPMI simulation where required. | Classify the environment on each acquisition as below. In enhanced-mode Windows 3.x take the .386 gate first, for a qualified Win16 writer; take GAT even without SHARE. |
| 9x and NT file adapter | Open the same GAT with CreateFile, read/write, share zero, OPEN_ALWAYS, noninheritable. | Sharing enforcement required; probe on every acquisition. |
| 9x and NT registry adapter | Use the noninheritable RdcHidCalStore mutex for all bindings, including the hosted key and native x64 view. Use Global\RdcHidCalStore on NT 4.0 Terminal Server Edition and NT 5.0 and later; choose at run time using the OS version and the section 3.1 Terminal Server test on NT 4.0. Use the unprefixed name on 9x and other NT 3.x/4.0 floors. | On NT create with an explicit DACL granting only SYSTEM and Administrators the rights to wait, release and inspect security. Validate an existing object's type and, on NT, owner and DACL before waiting. An inaccessible or conflicting object or an indeterminate namespace is unavailable. A squatter holding a usable mutex gives busy; do not bypass the name. Wait with timeout zero. WAIT_ABANDONED is owned and requires the same recovery as ordinary acquisition. |

| Environment or GAT observation | Outcome |
|---|---|
| DOS program in any Windows mode, including real, standard, enhanced and a DOS box | Refuse mutation before acquisition, including startup recovery, /REPAIR, Setup and removal. Use the exit-to-DOS instruction even when SHARE is active. Refuse before Begin, stream verification, or a mutating request from a write command. Read-only Status remains available where routed. |
| Qualified Win16 writer in Windows 3.x enhanced mode | Own both the .386 gate and GAT. Probe GAT; sharing denial or a successful probe both allow writes under both gates. |
| Plain single-task DOS or a qualified Win16 writer in Windows 3.x real/standard mode, with no other detected task switcher | GAT with exclusive open suffices. Probe GAT; sharing denial or a successful probe allow writes. Keep access in the foreground and prevent reentry. The Win16 writer does not yield or dispatch messages from acquisition through release. |
| Enhanced Win16 without a qualified gate, DESQview, another DOS task switcher or an unclassified multitasking indication | Refuse mutation before acquisition. For Windows check INT 2Fh AX=1600h (enhanced) and AX=4680h (real/standard detection), and interpret AX=4B02h for the Windows or other task switcher it identifies. Also check INT 2Fh AX=1680h for a multitasking indication and INT 21h AX=2B01h CX='DE' DX='SQ' for DESQview. Use the Win16 host mode flags for Win16 classification. A Windows indication takes precedence over the task-switcher instruction. An ambiguous indication cannot qualify plain DOS. |
| 9x or NT file open held, probe denied for sharing | Proceed. |
| 9x or NT file open held, probe succeeds | Refuse mutation; sharing is unavailable. |
| Initial open or driver try reports contention | Busy, with the restart hint after a repeated busy result for the same store. The .386 returns Win16 owner kind 2 in the caller-kind field on busy, with a zero token and no owner identity. Use the Windows-program wording for a .386 busy reply and the generic wording for other contention. |
| Any other open/probe error, unknown environment or incompatible gate reply | Unavailable; release anything acquired. Use the file unavailable outcome for the current platform. |

The maintainers' intent is safe saves without SHARE. DOS programs never write under Windows, and qualified Win16 writers use the serialization rules above.

Probe by opening the same GAT a second time read-only, deny none (DOS AH=3Dh AL=C0h; Win32 read access and read/write sharing), while continuously holding the exclusive handle. Close a successful probe immediately; its success proves sharing is absent. Only a sharing violation counts as enforcement. On a failed DOS open, use INT 21h AH=59h with BX=0 immediately on the same DOS service, before close, output or another DOS call. Treat DOS error 32 (20h), directly or as the extended error for an access-denied open, as sharing denial. Ordinary error 5 without that extended error is unavailable; where extended errors are unavailable only a direct sharing violation suffices. The probe never confers ownership. Keep GAT permanently, including through reinstall and settings removal while access is possible. Run section 7.3 at every successful acquisition, even after an ordinary mutex wait. RDCHCFG tries acquisition and recovery at its next writer-qualified start; /STATE only reads status. Readers and producers do not take the writer gate.

For an operation that touches both stores, try the .386 gate if applicable, GAT, then the mutex. On contention release all acquired gates in reverse order and report busy before mutating either store. Keep the resume point in Setup's existing plan: each store commits and verifies independently; on retry classify both and skip a verified completed step. Release in reverse order. Close GAT before releasing the .386 gate. On abrupt exit, OS handle or thread cleanup and the .386 lifetime rules apply. Death before GAT open leaves only the driver token to clear; death during a write leaves journal evidence for recovery; death after GAT close leaves only token cleanup. If SHARE still denies GAT open after the .386 granted a successor token, return busy and release that token immediately. Retry with a new acquisition. No sharing probe or store I/O runs until GAT was acquired. An abandoned gate is never evicted by age or by a reused task number.

1. Before Begin, get Identity and a verified record snapshot. Genuine initial absence or a valid legacy COM tuple without TouchCalRevision has revision 0. After preview, take the gate, recover and compare the selected binding, revision and complete stored record with that baseline, including serial settings used by the tuple. A mismatch ends the lease and starts from fresh Identity and capture. Build on the current image and preserve unrelated edits. Keep the gate through authorization, commit, flush, verification and synchronous Apply or cancellation.
2. Save, Verify, Reset and repair choose one more than the newest store revision seen for that binding or the revision in force of every live owner of its locator (fresh Identity from each, section 7.5), skipping zero. Compare in the existing wrapping order (positive signed 32-bit difference); refuse an ambiguous order or a successor that is not newer than every nonzero observed revision. Include independently validated revisions from the affected source and repair candidates; never use unchecked damage as a revision. For an installed producer retrieve fresh Identity at authorization; if it is known live but unreadable, leave the operation unconfirmed. Setup uses the same rule for each rebuilt binding. Only initial absence has no predecessor. Repair writes a restored record or a sealed reset record or blank unverified tuple. Use section 7.3 to enumerate bindings and select rebuild sources. An ordinary purge remains an explicit settings removal operation. For a multi-binding rebuild hold all required authorizations through the common commit: one precommit Apply target per locator (section 7.5), then flag 4 per other live peer under its own token.
3. Under its delivery lock the producer checks ID, generation, authority, candidate, serial credential and revision. Final Save authorization ends capture and resumes old delivery, and grants a write token until Apply, End, cleanup, stop or 60 s. Expiry has no effect on gate ownership. Apply requires exact canonical readback and never uses backup. DOS and routes without producer readback require the live token and the client's verified exact readback under the gate. Serialize validation through publication with Save authorization and teardown; a stale token or generation cannot publish after a successor. A displaced .386 hands back the last fit it published to the resident at INT 2Fh 1606h as the 64-byte record in global memory below Windows. Apply returns 0 for live publication or this handback, and 9 when a confirmed record takes effect at restart.

RDCTOUCH returns Apply result 8 if the delivery engine rejects the
confirmed record. Keep the previous fit and revision in force and
consume the write token. The host fixture forces the engine to reject
a confirmed record and checks the reply and published state.

### 7.2 Journal format and publication

Do not write a whole-file checksum. Use reflected CRC-32, polynomial EDB88320h, initial and final XOR FFFFFFFFh. The shared C89 32-bit word header and nibble-table CRC live in src/core/store. Its test folder holds the generic durable-storage model used by both journals. Keep the journals separate; the platform uses these files at its next winhid pin.

- INI framing uses ;RDCHID-STORE=1 as the first line and [End] followed by CRLF and EOF as the last line. Require a single marker and terminator in these positions. A rebuilt image uses the rebuild comment of section 7.3 immediately after the marker. An unmarked legacy file uses legacy syntax with or without [End]. Other sections are checked by syntax alone; preserve their bytes, including ordinary comments. Cap an image at 32 KiB including framing, an ordinary line at 255 bytes and a line in a COM calibration section at 63 bytes, excluding the terminator. A canonical image exceeding any limit returns too large, distinct from damaged framing. Stop before cleanup, repair staging or Apply; do not truncate or substitute BAK on that account in a writer. Read-only consumers reject the over-limit image and use only the applicable verified backup under the snapshot rules. Classify an over-limit source separately and never use it for a rebuild. Stream comparisons of size and bytes must still be possible under the gate or the result is unavailable. Return too large for a generated image exceeding any limit before staging.
- TouchCalData uses a 76-byte seal in both stores: ASCII RDC1, u16 LE version 1, u16 LE payload length 64, the 64-byte record, then u32 LE CRC of bytes 0 through 71. INI encodes all 76 bytes as uppercase hex. Registry requires REG_BINARY. Read a valid unsealed 64-byte record only from legacy INI or the legacy canonical registry value. TouchCalBackup is an independent REG_BINARY value in the same key and always sealed. Use KEY_WOW64_64KEY for the modern serial key on x64; Services Parameters stores are not redirected. Use the installed hosted RegistryPath and its persistence and readback contract.
- A COM tuple retains the decimal keys of 0010 slice 9. Compute TouchCalCrc as eight uppercase hex digits of CRC over the ASCII section header [Calibration COMn] and the following Name=Value lines, each ending CRLF, in this order: Protocol, RawXMin, RawXMax, RawYMin, RawYMax, TouchSwapXY, TouchInvertX, TouchInvertY, TouchXMin, TouchXMax, TouchYMin, TouchYMax, Verified, TouchCalRevision. Use canonical case for names and lowercase for the protocol, minimal decimal without leading zeros or a plus sign (zero is 0), and no padding or comments. Compute from parsed values; the checksum line is excluded. In a sealed calibration section require the canonical header and field lines in their written order, with no additional keys, comments or padding. For an affine section the sole field is TouchCalData. Blank separator lines between sections are outside the binding. A changed calibration field or invalid section spelling damages only that binding when its boundaries are clear. Legacy aliases are accepted only in unmarked legacy files and only when the corresponding Touch* key is absent.
- Duplicate binding sections or recognized keys (case insensitive), bad encoding, missing required fields, invalid explicit revision or invalid values damage that binding if section boundaries are clear. Check signedness and range before conversion, protocol, orientation, both axis spans and verification. Accept the defined blank/unverified and verified blank states. A protocol or baud mismatch makes a well-formed tuple inapplicable. Validate every binding when classifying a recovery source, and distinguish a sound image with binding damage from damaged framing. Any write migrates valid legacy bindings to the sealed format; assign a nonzero revision under section 7.1 when needed. No component uses GetPrivateProfileString or WritePrivateProfileString on RDCHID.INI.

Create all journal names as uppercase 8.3 names. Write NEW, flush file data, close successfully and mark by renaming NEW to RDY. Use same-directory, no-overwrite renames. Rotate verified INI to BAK only after removing the previous BAK and completing its namespace barrier. First creation skips rotation. After explicit repair stages a verified replacement, move damaged INI to BAD, preserving verified BAK. RDY to INI is the commit point, including in recovery. Read back canonical. For full purge remove staging and BAK before INI; pending BAD must already have been archived by recovery. Partial purge publishes an updated image. Apply the deletion guard in section 7.3 to journal cleanup, purge and rotation.

| Adapter | Data commit | Namespace barrier after every rename and delete |
|---|---|---|
| DOS and Win16 | INT 21h AH=68h on DOS 3.3 and later; on older DOS duplicate the handle with AH=45h and close the duplicate. Close NEW successfully. Flush SMARTDRV after close when present. | INT 21h AH=0Dh, then INT 2Fh AX=4A10h BX=0001h when SMARTDRV is present. Use the same DOS file service as the open. |
| 9x Win32 | FlushFileBuffers and close NEW. | INT 21h AX=710Dh CX=1 through VWIN32 DeviceIoControl. |
| NT file | FlushFileBuffers and close NEW. | Use same-volume, no-overwrite MoveFile and DeleteFile followed by FlushFileBuffers on the mounted volume. Open the local drive volume (\\.\X: for canonical drive X:) with CreateFile, OPEN_EXISTING, write access and read/write sharing. Resolve the drive from the canonical path and keep the same volume handle through the operation. Qualify the open and a successful flush before mutation, including on FAT and NT 3.1. If the normal context lacks access, use the existing authorized administrator Setup or client context where available and retry the same open; if the object or flush is unavailable, refuse mutation. The MoveFileEx flag and NTFS journaling supply no substitute for this barrier. |

| Registry | Single RegSetValueEx for each value, then RegFlushKey and exact readback. | RegFlushKey after each deletion. |

For registry replacement, seal, flush and verify a verified current value as backup before setting canonical. First creation skips backup. The single canonical value write is the commit point. Purge deletes and flushes backup before canonical. Kernel and hosted readers use bounded reads and the same decoder. On 9x registry readback verifies cache contents; persistence rests on RegFlushKey, and readback itself proves nothing about media. In all adapters failed or unsupported barriers leave the outcome unconfirmed; preserve verified sources and reclassify under ownership before confirming. File data flush and the namespace barrier are separate steps.

### 7.3 Recovery, repair and readback

Implement the numbered table as one pure decision function in src/core/store. It returns one next action or a terminal result, using the first matching row for the adapter. A = absent, V = verified, D = damaged, U = unreadable, L = exceeds a size or line limit. Observe INI, NEW, RDY, BAK, BAD, the four archive slots, or the registry pair (canonical C and backup B). For INI distinguish binding damage with clear boundaries from framing damage. V includes strictly valid legacy except for RDY, which must be current and completely sealed. NEW never supplies a record. BAD is quarantined original data even if its bytes validate.

Before classification on every acquisition, run the applicable namespace barrier on the canonical volume, or RegFlushKey on the installed key. At canonical or absent completion, require a successful barrier and reobserve under the gate before returning confirmed; on a data-bearing canonical file also flush its data through the applicable writable file service before the terminal namespace barrier. A terminal check flag represents successful final barriers for the current observations and is cleared on mutation or change. A failed barrier stops the operation unconfirmed, with no Apply, success, or further journal mutation. A retry takes the gate and runs these barriers again even if the previous process is gone and the canonical name or value already looks verified. Read-only delivery and Query use section 7.3 snapshot rules; they cannot attest to an interrupted writer's durability. RegFlushKey is required on the key even when both values are absent; this does not authorize creating a missing key.

The table takes the entry and final barrier results, each name's classification, ordered archive occupancy, and the exact confirmed cross-link plan and its current phase, if supplied. It takes the exact comparison results required by each candidate next action, including unknown or failed comparisons. It also takes the damaged binding set, installed and live inventory with completeness, independently validated source records and intact setting sections, authority scoped to named bindings or the exact confirmed Setup plan, and whether RDY contains unique identifiable bindings or intact setting sections, or is the sole remaining unarchived damaged evidence. Compute that last observation by checking the intact records and sections against the retained sources and checking whether a damaged INI or BAD remains; if uniqueness cannot be ruled out, retain RDY. An adapter can gather observations lazily when the function requests one; a missing required observation requests a read, a failed one yields unavailable. For a rebuild the function also takes the validated candidate, its comparisons with retained names, and the results of required authorization before issuing the first staging action. It selects the destination archive slot, cleanup name, repair scope and source precedence below. The adapter performs the requested I/O under the gate and reports the result; it does not select a different cleanup or repair. Reobserve after every storage change, including after a reported action failure that may have changed storage. Halt on failure without losing evidence; a fresh attempt starts at the entry barrier.

| Row | Store | Condition | Action |
|---|---|---|---|
| 1 | File | A required observation is U, the required barrier failed, or INI is L | Stop unavailable for an observation failure, unconfirmed for a barrier failure, or too large for INI L, in that order. |
| 2 | File | Required comparison finds identical bytes, or a confirmed cross-link plan is in progress | Without an eligible confirmed plan stop unresolved and give the checker advice and repair entry. With a plan, request the next staging, quarantine, promotion or barrier action below, then reobserve. |
| 3 | File | NEW present | Delete NEW and barrier. |
| 4 | File | INI V and RDY present | Delete RDY and barrier. |
| 5 | File | INI V and BAD present | Archive BAD using the slot rule below and barrier. |
| 6 | File | INI V | Request terminal barriers if needed, then finish with canonical. |
| 7 | File | INI D and RDY present | If RDY is V, delete it and barrier. Otherwise preserve unique RDY evidence using the slot rule below, or delete redundant RDY and barrier. |
| 8 | File | INI D and required authority or confirmed plan is missing | Stop damaged. |
| 9 | File | INI D with only binding damage and authority for every damaged binding | Stage a binding repair in the current image, with the one precommit target per locator of section 7.5 and flag 4 per other peer afterwards. |
| 10 | File | INI D with framing damage and a confirmed full-image plan for this target and sources | Stage a full-image repair. The authorizations are the one precommit target per locator of section 7.5, with flag 4 per other peer afterwards. |
| 11 | File | INI A and RDY V | Promote RDY and barrier, retaining BAK. |
| 12 | File | INI A, BAK V, RDY and BAD absent, and a complete inventory shows BAK covers every known binding with applicable records | Stage an automatic restore from BAK only with authority for every affected binding and flag 3 authorization for the one precommit target of every live locator, then flag 4 per other live peer. Without authority stop damaged, keeping BAK for delivery. |
| 13 | File | INI A and at least one of RDY, BAK or BAD present, with a confirmed full-image plan for this target and sources | Preserve unique RDY evidence using the slot rule below, or delete redundant RDY and barrier. When RDY is clear, stage a full-image repair. |
| 14 | File | INI A and at least one of RDY, BAK or BAD present | Stop damaged. |
| 15 | File | INI A | Request terminal barrier if needed, then finish absent. |
| 16 | Registry | C or B is U, or the required barrier failed | Stop unavailable for an observation failure, unconfirmed for a barrier failure. |
| 17 | Registry | C V | Request terminal barrier if needed, then finish with canonical; replace an invalid backup only on the next normal write. |
| 18 | Registry | C and B both A | Request terminal barrier if needed, then finish absent. |
| 19 | Registry | B V | With binding authority, re-stamp B under section 7.1 using fresh live Identity where applicable, authorize with Save flag 3 for a live producer, and write, flush and verify the sealed canonical. Retain B and Apply only after confirmation. Without authority stop damaged; delivery may use applicable B. |
| 20 | Registry | Binding-repair authority for this binding | Re-stamp under section 7.1, authorize with Save flag 3 for a live producer, and write a sealed reset record as canonical. Retain damaged B until normal replacement or explicit purge. |
| 21 | Registry | All remaining pairs | Stop damaged. |

For row 2 compare present INI against every other journal name and the occupied archives. With INI absent compare the next name to be deleted against every retained verified or salvage source, including a promotable RDY, and compare a promotable RDY against the names that will survive promotion. Also compare every live journal name against the occupied RDCHXAR slots before resuming repair or admitting a normal mutation. This detects a partially quarantined pair even when INI is absent and RDY is already distinct. Skip comparisons between completed archives during normal journal recovery. These checks apply to journal cleanup, rotation and purge as well as recovery. Before archiving BAD or quarantining RDY compare the source of the rename against the retained journal sources and every occupied archive. A comparison failure takes row 1. VFAT can create a new directory entry before removing the old one. Even independently allocated equal files receive the same refusal. Never delete an occupied archive.

Binding /REPAIR and full-image Setup Repair can resolve row 2 on a local file store. Show the exact pair, the verified source of the new canonical, and the proposed archive destinations. Recommend the applicable disk checker on the canonical volume. Its report and any repairs are advisory. Release the gate for user interaction and require confirmation of the proposed repair. Reacquire the gate, repeat the entry barrier, and verify the names, sizes, bytes and destinations against the confirmed plan. A changed observation or missing confirmation stops unresolved.

Use verified INI as the keep source when present, including when it is one of the equal names. With INI absent, use a verified source only if it qualifies for canonical publication under the existing binding coverage and authority rules of this section. Send framing damage or inadequate source coverage to full-image Setup Repair under its existing source and authority rules. Use the kept copy's verified bytes to build the fresh canonical, framing and sealing a legacy source under section 7.2. Use a new distinct ;RDCHID-REBUILD=n line as specified below. Preserve existing sealed binding contents and revisions for an otherwise unchanged image. For a restore or a change to binding contents, use the existing revision and Save authorization rules.

Reserve distinct free slots for both old names and for any separate displaced INI before mutation. Create the sibling RDCHXAR directory if needed and barrier. Use its RDCHID.B00 through RDCHID.B03 slots for the old names, with same-volume no-overwrite renames. Vacate any staging names in the confirmed pair before staging. Leave other planned moves until RDY is verified. The confirmed plan permits equality only among the specified source and archive names. Keep the verified source bytes available under the gate, including by reading back its archive if a staging name must be vacated first. If other evidence blocks staging or the required slots are unavailable, stop with the applicable unresolved or cap result. Create NEW as a new file and allocate its data while the original clusters remain allocated. Flush and close it, mark it RDY and barrier under section 7.2. Keep a live INI in place until RDY is verified. Then quarantine any remaining old names, including a displaced INI, and promote RDY to INI with the normal barrier and exact durable readback. Verify each archive against its planned source and verify that each old entry was moved before reporting completion. Do not rotate any cross-link archive into BAK. Neither old name is deleted by this repair.

Identify every RDCHXAR slot as possibly sharing disk space in repair results and archive listings, including when it moves to a dedicated overflow batch. Show the section 11 shared-space warning on quarantine and when offering to move these archives. Reobserve after each action and barrier. If interruption leaves a live name equal to an archive, row 2 guards it before normal cleanup or promotion. Resume only from surviving evidence and a revalidated confirmed plan, or obtain fresh confirmation. Where the evidence cannot establish a safe next action, stop unresolved and preserve it. If all old entries have been archived and verified RDY remains with INI absent, row 11 can finish promotion subject to the live-name comparisons and durability checks.

Renewed confirmation for an equal source and destination. When a cut leaves an archive source and its destination both present with equal bytes, the store cannot tell a completed copy from two names on one chain, so it stops unresolved and deletes neither. A renewed confirmation at S8 permits one thing only: moving the surviving live name into a new batch of the same kind, with the shared-space warning, by a same-volume no-overwrite rename, after the exact bytes of both names are compared again under the gate. It never permits deleting either name.

Use RDCHID.BAD for pending quarantine and the first free RDCHID.B00 through RDCHID.B03 for a completed archive, in ascending order. An archival action returns the cap outcome if no slot is free. Before quarantining damaged INI or a unique RDY require one free archive slot for that quarantine, and a free BAD name. If BAD exists and two slots are free, archive BAD first with the stated comparisons and barrier, then reobserve; if fewer than two are free, return the cap outcome. Prefer leaving canonical in place to exhausting this reserve. Hold the gate through every comparison and no-overwrite rename. A surviving BAD and an equal occupied slot after a cut take row 2 before any further archival or quarantine. When slots are full, Setup Repair offers to move completed archives to a named sibling subfolder, RDCOLD, using the first unused batch directory A0000000 through A9999999 for ordinary archives or X0000000 through X9999999 for RDCHXAR archives. Preserve each archive basename. Show the source and destination and obtain confirmation before acquiring the gate. A batch draws from one slot directory so basenames cannot collide. Verify the source set again under the gate, repeat the deletion guard comparisons, and use same-volume no-overwrite moves and a namespace barrier after each directory creation and move. Stop on changed observations, conflicts or uncertainty; after a cut preserve both names and require renewed confirmation on equality between a source and a partially moved destination. Offer the checker as advice. Display the possible shared-space warning with every X batch. Move only completed archives. Leave BAD and any slot that still matches a live name in place. Resume repair after reobserving free slots. The same offer frees completed slots in RDCHXAR. Preserve the shared-space warning on any resumed move.

For row 9 the requested scope must cover all damaged bindings before staging, since a marked image must validate in its entirety. A selected /REPAIR that lacks authority for a second damaged binding stops damaged without resetting either. Use a verified applicable BAK record for each damaged binding, otherwise seal a reset record or blank unverified tuple. Preserve unrelated bytes and intact bindings.

For rows 10 and 13 build the binding union from installed configuration, readable live Identity, and identifiable bindings in INI, BAK, BAD and ineligible RDY. Use clear section boundaries and independently parsed binding identities; never infer one from a corrupted key or unknown fragment. Completed archives are historical and do not contribute bindings. Use the confirmed plan for installed settings it explicitly controls. For other settings start from verified BAK if available and overlay complete, unambiguous ordinary sections from damaged INI, then fill gaps from BAD and ineligible RDY in that order. Preserve selected ordinary sections byte for byte; refuse an unresolved syntax or configuration conflict. For each binding prefer an independently verified applicable record from INI, then BAD, then BAK. An ineligible RDY can establish identity and an independently validated predecessor revision, but cannot supply a fit. Resolve applicability against installed route, protocol and baud, where relevant. If no applicable verified record survives, write a sealed reset or blank unverified tuple for that identity. The confirmed plan covers the full union and the selected settings and source contents. Validate it again under the gate; a changed inventory or source requires reconfirmation, except for journal cleanup prescribed by that plan. When row 13 must quarantine or remove RDY first, carry its observed union and chosen settings forward in the confirmed plan; on resumption revalidate them against the preserved evidence and current inventory. If the plan cannot be reproduced from surviving evidence or a recorded confirmed plan, stop damaged. A known live producer with unreadable Identity remains unconfirmed under section 7.1.

Row 12 is limited to restoring complete applicable BAK; a settings-only BAK qualifies when the complete inventory is empty. Missing binding coverage, ineligible RDY or pending BAD requires row 13 or 14. Promotion of already verified RDY in row 11 continues an eligible transaction without a new plan. All other full-image rebuilds require the family Setup or installer entry with a confirmed settings plan, including a damaged present INI with verified BAK. No repair deletes a binding.

For every staged repair, restore or row 2 copy, replace the reserved ordinary comment immediately after the format marker with ;RDCHID-REBUILD=n (minimal decimal, n from 1 to 8). Canonicalize this one comment only; preserve unrelated comments. Compare each candidate in ascending n order against the retained journal and archive images and against a displaced INI, and take the first distinct candidate that fits the image limit. The ordinary repair has at most seven retained or displaced sources after NEW and RDY cleanup. For row 2 include the original pair and any source moved to free NEW or RDY in the comparisons against the planned archive set. A failed comparison or a failure to find a distinct candidate gives unavailable before staging. If every distinct candidate exceeds a limit, return too large. This keeps a settings-only restore distinct from its retained BAK and keeps a staged repair distinct from the quarantined original. The comment is image metadata, outside every binding seal. Re-stamp affected bindings using section 7.1; a full-image rebuild re-stamps every binding. The row 2 copy preserves unchanged sealed bindings as specified above. Never overwrite verified backup with damaged bytes.

Rows 9 and 10 authorize the one precommit target per locator (section 7.5) with Save flag 3 under the gate, reserve quarantine and archival capacity, then stage and mark RDY before quarantining INI. Rows 12 and 13 use the same authorization and staging where applicable. For rows 12 and 19 an unrelated writer without authority stops damaged, makes no canonical change or Apply, and leaves the applicable verified backup available for delivery. On failed authorization cancel acquired tokens and leave existing bindings in force. The pure function tracks repair in memory while that owner holds the gate. After successful preflight it requests NEW creation, data flush and close. On confirmed close it requests NEW-to-RDY marking and its barrier, then INI-to-BAD quarantine and its barrier if INI existed, then RDY-to-INI promotion and its barrier. Each action returns its result and updated observations before the function advances the phase. An unsuccessful or uncertain action ends the phase without authorizing the next rename. After successful promotion return to ordinary table classification for archival and terminal checks. If a cut leaves marked RDY beside damaged INI, row 7 discards the verified candidate and a newly authorized repair may restage. After quarantine, row 11 promotes a surviving verified candidate; absent or damaged candidates follow rows 12 to 15. Recheck names and comparisons before every destructive step; any mismatch ends the in-memory phase. A failed promotion may be retried once after confirming the same names and bytes and completing any outstanding barrier; otherwise leave the evidence. A rollback may report failed only after invalidating eligible RDY durably and confirming the old state or absent baseline. When an original was displaced, leave recovery to the table and report unconfirmed until the result is established. The row 2 copy always stages a fresh file. An ordinary byte-identical write is a no-op; take the terminal barriers and read back the existing canonical.

After exact durable canonical readback, Apply that target, then flag 4 per other live peer, and report the applicable restart instruction when deferred. For an already authorized RDY promoted by recovery, use flag 4 after verifying canonical if the old token is gone.

Readers open, read and close at once, then validate the snapshot. Writers retry a sharing-denied rotation at most three times, with 100 ms between attempts, holding the gate and rechecking names before each retry. DOS and Win16 measure each delay with the BIOS tick count in the BIOS Data Area through the applicable DOS or Win16 mapping. Read a consistent count without clearing the BIOS midnight flag; wait for the next tick boundary and then two tick advances, allowing for midnight wrap. Win16 does not yield or dispatch messages while waiting. Use canonical for delivery, with independent validation of intact bindings; on missing INI retry for up to 2 s before using a verified BAK snapshot. A damaged canonical permits a verified applicable BAK binding or registry backup for delivery only. Unreadable contents do not establish absence. No delivery or confirmation from NEW or unpublished RDY. A required-fit route without an applicable fit stays fenced and an optional-fit route uses its uncalibrated mapping. If a restored COM tuple lacks an applicable stream credential, run section 5.4 before ordinary capture.

After interruption or Apply result 6 or 7, run recovery through the terminal persistence barriers, then compare the complete canonical record under the gate. Exact match confirms the write; a newer canonical means superseded. An identified old state or initial absence means failed only after conclusive rollback with no eligible candidate. Equal revision with different bytes, ambiguous order, conflicting evidence, failed flush or backup-only readback is unconfirmed. Send End if the token is still live. Compare Identity's producer revision with the store at the next calibration client start and after recovery. For a newer verified canonical offer Apply using a fresh authorization on that binding, or show the applicable restart instruction when the route requires it. Successful live Apply publishes the restored fit.

| Platform | Binding repair command | Full-image repair action |
|---|---|---|
| DOS, Windows 1.x/2.x and 3.x real/standard | RDCHCFG /REPAIR from DOS, or RDCHCFGW /REPAIR in 3.x where supported | RDCHINST /REPAIR from DOS |
| Windows 3.x enhanced | RDCHCFGW /REPAIR where qualified; otherwise exit Windows and run RDCHCFG /REPAIR on the supported DOS route | Run Setup from the win1-3 folder and choose Repair. Without a qualified Win16 gate, exit Windows and use RDCHINST /REPAIR with the affected tree selected. |
| 95, 98, Me and NT 3.51 to 7 | RDCHCF32 /REPAIR | Run the matching Setup and choose Repair. |
| NT 3.1/3.5 | RDCHCFN /REPAIR | Run the matching Setup and choose Repair. |

The calibration repair command handles the selected binding under ordinary write authority. Setup Repair handles installed bindings and an affected complete image, showing and confirming its plan before a rebuild. Non-calibration writers use the same damaged outcome with the applicable repair instruction in section 11. A binding command encountering framing damage reports the full-image action. On Vista and 7 the Win32 repair command follows the same elevation path as calibration.

### 7.4 Binding identity

This section fixes the binding ID of section 7 and record 0011, section 11.2. A binding is chosen from the device's own identity only. It never depends on which other devices are present, so attaching, removing, moving or replacing a device never changes another device's key. Replugging, rebooting or moving a device to another port does not change its own ID as long as the producer can still acquire the same identity bytes.

**Binding authority.** A calibration record belongs to the pair (store root, ID). The store root is the actual parent key the producer opens, from the table under **Roots**. Two devices, or one device across two starts, share a record exactly when the actual root and the ID are both equal. Everything below about sharing follows from that equality alone.

**One helper, three jobs** (`src/core/store/rdchbind.c`, C89, no I/O; built into every image and client that names a binding):

- *Encode* an ID from components (`rdch_bind_usb`, `rdch_bind_i2c`, `rdch_bind_serial`). On failure the output buffer is cleared and the device has no binding. Acquiring the components (USB descriptors, ACPI identity, registry) stays in each producer's adapter.
- *Validate* a stored key name (`rdch_bind_parse`) against the grammar below without encoding it again, and report its family. The census, Setup and recovery (the section 7.3 binding union) use it on stored keys, including keys of absent devices. A name that does not parse, or is longer than 192 bytes, is listed by ordinal as an unrecognized binding without printing the name, is counted as incomplete, and is never written.
- *Decide* the block 22 store state (`rdch_bind_state`) from the observed root, key and value outcomes and the revision in force.

**Form.** An ID is a family token and components joined by `rdch_ini_id`: within a component every byte outside `A`-`Z`, `0`-`9` and `-` becomes `%` and two uppercase hex digits (an underscore inside a component is `%5F`), and a raw `_` separates components. Lowercase letters are always escaped. USB and I2C numeric fields are fixed-width uppercase hex; the serial COM number is minimal decimal. A tagged component starts with its tag letter, and the tag is followed by one escape stream of the whole value. An ID is 1 to 192 bytes; C buffers hold 193 with the terminator. A missing required input or an embedded NUL fails the encode. Examples: `USB_04F3_2D4A_I00`, `USB_0430_056A_I00_SAB12%61`, `I2C_V04F3_P3022_2C_C%5C%5FSB%5F%2EPCI0%2EI2C1`, `SER_COM3_ELO`.

**Exact spelling.** Registry and INI key lookups ignore case, but an ID is matched by its exact bytes. Producers, writers, Setup and recovery never open `<id>` directly: they enumerate the `Calibration` key's subkeys under their observation or write gate and use the one whose name is byte-for-byte the ID. A subkey whose name equals the ID only when case is ignored is a *key conflict*: it is preserved, never read as the binding and never written, block 22 reports state 3 for that device, and the census lists it as unrecognized. Encoders emit uppercase only, so such a key comes only from a hand edit. The remedy: Setup Repair lists it as an unrecognized binding and offers to remove it after the user confirms; this is the one exception to the rules that unrecognized names are kept and that repair deletes no binding (section 7.3), and it applies only to a name that equals a producer's encoded ID when case is ignored. The user documentation also says it can be deleted by hand. Reset for the device then writes the exact spelling.

**USB.** `USB_<VID>_<PID>_I<interface>[_S<serial>]`.

- *VID, PID:* 4 hex digits each, from the device descriptor.
- *Interface:* 2 hex digits, the bInterfaceNumber of the interface whose report descriptor the producer serves, or for a function described by an interface association descriptor, its bFirstInterface. A composite device therefore gives one ID per function, each with the device's VID, PID and serial. Which devices and functions a producer starts is that producer's scope (record 0002 for RDCTOUCH, which today configures single-interface devices itself); the binding adds no limit of its own. A producer that cannot name the one served interface or function has no binding. Collections on the served interface (a screen and a pen in one report descriptor) share the binding, as section 6.1 applies one fit per binding to both.
- *Serial acquisition.* RDCTOUCH reads at start, at passive level, after it has selected its configuration, with device-recipient GET_DESCRIPTOR requests through its own lower stack (the same URB route it uses for the device and configuration descriptors):
  1. iSerialNumber 0: the device declares no serial.
  2. String index 0 with wIndex 0 (the LANGID table), buffer 255 bytes: bDescriptorType 3, even bLength from 4 to 254, actual length equal to bLength. Entries of 0 are skipped. The language is 0409h if listed, else the first nonzero entry. No usable entry: unknown.
  3. The serial with that one language: bDescriptorType 3, even bLength, actual length equal to bLength. bLength 2 (no code units) is an empty serial. bLength above 2 gives 1 to 126 code units.
  Each read is first made with a 255-byte buffer and a 500 ms transfer deadline; a retry (the header read and the full read together) has one 500 ms deadline of its own. The producer inspects a descriptor only when the transfer succeeded before the deadline and returned at least 2 bytes; the code units are little-endian UTF-16. The request helper records the completion status before it decides to cancel: at the deadline it cancels and waits for completion only to release the request safely, and the outcome is a timeout even if the completion then reports success.
  Each read (the LANGID table and the serial) ends in one of three outcomes. *Good*: a descriptor that meets the rules above. *Deterministic*: a STALL, or a transfer that completed but whose answer breaks the rules. *Transient*: every other failure (timeout, cancel, device removed, no resources, and any other transport or host error), so no failure outside the two deterministic cases can lead to the serial-less ID. A deterministic first answer is retried once in the same start: the producer reads the 2-byte header, and if the header is type 3 with an even bLength of at least 2 it reads exactly bLength bytes and applies the rules again; a header that is not usable is itself a deterministic outcome. A transient outcome on either attempt makes the identity *unknown*: no binding, block 22 state 0, retried at the next start, and never the serial-less ID, so a unit keyed by its serial never reads another unit's fit. Two deterministic outcomes, whether or not they are the same, make the serial unusable: the device takes the serial-less ID, as Windows does for a failed serial fetch. The producer never tries a second language. On routes that return pending, the transfer deadlines bound the added start time to 2 s (two reads, each with at most a first attempt and one retry), plus the wait for a cancelled request to complete, at passive level. On hosted routes whose control requests complete inline, the deadline is enforced on the result rather than by cancellation until the host returns pending. On hosted images the same URBs go through the host's SUBMIT_URB contract (record 0002, sections 6 and 7); the slice qualifies both requests on each native and hosted route with a guest reading, and the hosted whole-device pair STATUS_UNSUCCESSFUL / USBD_STATUS_STALL_PID is transient because the host also reports transport errors with that pair. Host fixtures cover, with the expected binding and block 22 result for each: recovery on the retry; an unusable header; two different deterministic outcomes; a transient outcome at each of the four transfers; and a completion that reports success after the deadline. A firmware update that reorders the LANGID table can change the selected language and so the ID; that is handled like the firmware case below.
- *Usable serial.* The code units are decoded to Unicode scalar values (an unpaired surrogate makes the serial unusable). The serial is unusable when it is empty; when any scalar is below 20h, in 7Fh to 9Fh, or a noncharacter (FDD0h to FDEFh and the last two of each plane); when it is one scalar repeated two or more times (`0000`, `FFFF`, two spaces); or when its escaped UTF-8 would make the ID longer than 192 bytes (the prefix `USB_vvvv_pppp_Iii_S` is 19 bytes, which leaves 173 escaped bytes). Every other serial is usable, including plausible but cloned values such as `123456`: no rule on the bytes can prove a serial genuine. The UTF-8 is exact, with no case or locale change.
- *Shared IDs.* A declared-absent, empty, unusable or over-budget serial gives the serial-less ID. Devices with the same VID, PID and interface and no usable serial get the same ID, and so do devices with equal usable serials. Whether they share a record follows only from root equality: on NT native and NT hosted the root is one service key, so they share; on 98 and Me the root is one machine key, so they share as on NT; on 95 hosted each root follows the live PDO's software key. When units share a record, Save, Reset and Calibrate replace the stored fit for all of them, and each live unit takes it at its next start or an authorized re-Apply (section 7.5); Reset and Calibrate cannot keep two different persistent fits in one record. Each live device keeps the fit it published until then. Coordinated publication to live peers, the conflict rule for simultaneous captures of one (root, ID) and the warning when a binding is shared belong to the calibration slices (sections 7.1 and 7.5). Identical units that need different fits cannot have them on a one-root route; Reset and calibrating again is the supported remedy. Port paths are not used. Hub port numbers are relative to a host controller, change with companion routing and hub replacement, and no documented source gives the full chain on 2000, XP, the WDM 1.0 image or the hosted images.
- *Firmware changes.* A firmware update that keeps VID, PID, interface and serial keeps the binding even if it changes the meaning of the report layout (for example a reversed axis). That case is handled by Reset and calibrating again; the calibration program's existing rotation and validity checks do not detect it.

**I2C.** `I2C_V<wVendorID>_P<wProductID>_<address>_C<controller>`, for the I2C HID device the producer started.

- *VID and PID:* 4 uppercase hex digits each, the wVendorID and wProductID of the HID over I2C descriptor (HID over I2C 1.0, section 5.1.1), which every producer already reads at start. wVersionID is not a component, so a firmware update keeps the binding; one that changes wProductID gives a new ID and starts uncalibrated. A device whose descriptor cannot be read is not started. A replacement panel of another model at the same position gets a new ID and starts uncalibrated; a same-model replacement keeps the fit, and Reset is the remedy, as for USB twins.
- *_HID, _CID and _STA* are discovery and evidence only (block 24), whatever their source flags (LITERAL, RETURN, METHOD, WRITTEN, STA_EVALUATED). They never enter the key, and no class ID is ever used to build one.
- *Address:* 7-bit addressing only, 2 hex digits from 08 to 77, from the I2cSerialBus descriptor the producer started. A 10-bit descriptor is rejected before any conversion, even when its value fits in 7 bits.
- *Controller:* that descriptor's ResourceSource resolved in the device's full scope (aliases, relative and parent references) to the absolute namespace path of the controller object, spelled `\` then 4-character name segments separated by `.` (`\_SB_.PCI0.I2C1`); each segment is an uppercase letter or `_` followed by three uppercase letters, digits or `_`, with the padding kept. This is the canonical spelling of the key in every version. The platform's images give the path as their collector writes paths, without the leading backslash; the reply's test fixtures include a form that carries it. The encoder (`rdch_bind_i2c`) takes either, with segments padded or not, and writes the canonical form. A path without the backslash is taken as absolute: the platform gives no path for a relative ResourceSource. PCI locations and platform owner handles are not used: ACPI-only controllers have none, and bus numbers can move.
- *Platform gate.* The controller path comes from the platform's ACPI identity query (rdc-platform-drivers, its slice L), keyed by the logical PLAT_I2C_CANDIDATE Id of the target the producer started, so no match is guessed. Its ControllerPath field carries present, absent, invalid, truncated and AMBIGUOUS results within stated reply bounds; AMBIGUOUS means the firmware offers alternative resource sets and the controller is not certain. winhid calls the query only when the pinned platform interface includes it and, at run time, the interface's version, size or capability bits show the entry is present (the NT interface grows by size without a version change). No winhid code evaluates AML or reads raw ResourceSource strings for an ID. Without the query, or when ControllerPath is anything but present, the device is *unidentified*: no binding, block 22 state 0, the block 24 evidence of record 0016 section 5.3 naming the result, and the calibration program refuses Save and Calibrate with the rebinding prompt. An AMBIGUOUS path is never keyed on. This is a temporary state that ends for a device when the pinned and present query returns its controller path as present. RDCHID.VXD reports block 22 state 0 with all-zero evidence ("not queried") until it moves to the logical client of roadmap task 8.34.
- *Equality* is the normalized tuple (wVendorID, wProductID, canonical resolved controller path, address): aliases or relative spellings of one controller give one ID, the same address on two controllers gives two IDs, and two templates that resolve to the same tuple give the same ID. VID and PID come from the device and the address and path from firmware objects, so a dual-boot machine gives a device the same ID on both systems; an equal ID on two systems does not share registry contents.

**Serial.** The shared COM tuple keeps `[Calibration COMn]`, validated by the existing INI rule (COM1 to COM4, record 0010 Q33). A non-shared serial binding is `SER_COM<n>_<protocol>`: n in decimal 1 to 256 without leading zeros, protocol `ELO`, `MTOUCH`, `PENMOUNT` or `EGALAX`. Encode and parse use the same ranges. With the controller set to `auto`, RDCHID.VXD on 95 to Me learns the protocol from the first reports and loads the fit after the event that found it: reports queued behind them in that event move no pointer, so a second touch made before the driver has run can be lost. This is accepted.

**Serial with `auto`.** The binding is `SER_COM<n>_<detected protocol>`, never one with `AUTO`. When detection succeeds the owner looks up that binding and uses its fit from the next touch: the detection packets, and the rest of the touch they belong to, move no pointer. A fit stored for another protocol on the same port is another binding and is never applied. Detection is kept across line errors. It is dropped after 48 packet errors with no good packet between them (noise taken for a controller, or a changed controller), except while a capture or a write token is held; the owner then has no binding and no pointer until it detects again. A named controller is never re-detected. The rule has one known limit: an eGalax controller put in place of a MicroTouch one while the driver runs can stay bound as MicroTouch, because its lift packets decode as good MicroTouch packets and restart the count; a restart finds it.

**Grammar.** `rdch_bind_parse` accepts exactly what the encoders emit, at most 192 bytes:

- `USB_` 4 uppercase hex `_` 4 uppercase hex `_I` 2 uppercase hex, optionally `_S` and an escaped serial that decodes to a usable serial (a plain byte is never escaped, an escape is `%` and two uppercase hex digits of a byte that is not plain);
- `I2C_V` 4 uppercase hex `_P` 4 uppercase hex `_` 2 hex digits from 08 to 77, `_C` and one escape stream that decodes to a whole controller path in the segment grammar above (its leading `\` is `%5C`);
- `SER_COM` n `_` protocol as above.

Other names, including case variants and keys written by earlier drafts, are unrecognized: listed by ordinal, kept, never written.

**Revision in force.** The revision of the record the producer actually published for the binding: an applied canonical, an applied backup, or an applied saved reset (mode 0 with its own revision). It is 0 while the producer runs a default or legacy fit that did not come from the store. It is set when the producer publishes a fit (start, Apply, fallback to backup) and cleared at stop and at rebinding, together with a generation count. The revision is read from the decoded record at offset 60, never from the sealed bytes. Comparison is by revision only; exact canonical bytes and applicability (a tuple's protocol and baud) remain the business of sections 7.1 and 7.3. Until the calibration slices apply saved records, every producer's revision in force is 0.

**Observation.** Under its publication lock the producer captures a snapshot: actual root, ID, device lifetime generation, fit publication sequence (advanced at every publish, Apply, fallback, stop and rebinding) and revision in force. It releases the lock and, at passive level with no lock held, makes at most three observations. Each observation opens the root's `Parameters` (where the route has one), then `Calibration` once, enumerates for the exact `<id>` spelling, opens it and reads `TouchCalData` (C) and `TouchCalBackup` (B) with their status, type, length and, on success, bytes; only fields an observation initialized are compared. A key deleted between the open and a value read makes that observation failed, not two absent values. `FindCalSpelling` walks the whole enumeration of `Calibration` subkeys through `ZwEnumerateKey` (a driver import already) and returns an exact match, a conflict if a case-only variant exists, or no match. It propagates enumeration errors. A repeated exact name in one `FindCalSpelling` walk fails the lookup closed on every route, like an enumeration error. Windows 98 SE, Me and hosted 95 verify the stored spelling with `FindCalSpelling` before and after the value reads because the 9x name query cannot be relied on, while native and hosted NT verify the spelling with `FindCalSpelling` before open and also compare the opened key's own name. A miss, conflict or enumeration error ends the observation with the corresponding key outcome. Section 7.5 cites this lookup by name. A miss after the reads is handled as a deleted key. The same block 22 state table applies to hosted 95, including state 3 for a settled case-only conflict. The producer uses the first two consecutive observations that are equal; without them the state is 0. It then retakes the publication lock without registry I/O under it and keeps the result only if the snapshot is unchanged, emitting the state with that same fit; otherwise the state is 0. Each value is A (the route's documented not-found status only: `STATUS_OBJECT_NAME_NOT_FOUND` on NT, `ERROR_FILE_NOT_FOUND` on 9x and in the client), V (`REG_BINARY` and `rdch_seal_classify` valid, with legacy unsealed records allowed for C and not for B, exactly as the census reads them), D (another type, a length above the sealed size including a documented buffer-too-small answer, or a seal that is not valid), or U (access denied or another I/O failure). The census keeps its own health reading with the same decoder flags.

**Store state** for block 22 (record 0016, sections 4.5 and 5.2), first match:

| Condition | State |
|---|---|
| no binding (unknown, unidentified, encode failed), not an RDC calibration route (RDCTOUCH in native digitizer mode on Windows 7, whose calibration Windows owns; RDCHIDI without a retained root path; the deferred producers below), unsettled observation, or changed snapshot | 0 |
| the root (where it is the producer's own key), `Parameters` or `Calibration` absent by the route's not-found status | as C and B both A: no saved record |
| a stable open failure of the root, `Parameters` or `Calibration` other than not-found (no existence probe is made) | 3 |
| a key conflict (case-only match) | 3 |
| `<id>` absent | as C and B both A |
| `<id>` cannot be opened (access or I/O failure), or disappears after open | as C and B both U |
| C is V | 1 when its revision equals the revision in force, else 2 |
| C and B are both A | 1 when the revision in force is 0, else 2 |
| any other pair | 3 |

State 3 means that the saved calibration could not be checked: the canonical record is damaged or unreadable, the store could not be opened, the key is a case-only conflict, or the canonical is missing while backup evidence exists.

**Delivery is never fenced.** A device with no binding (unknown, unidentified, encode failed) or with a case-only key conflict has no saved fit to load, so it keeps ordinary delivery with the uncalibrated mapping and the global settings of record 0002 section 15.2 (orientation, range, swap, invert), exactly as on a route without a saved fit, and never fences a route where the fit is optional. A state 0 that comes only from the comparison (an unsettled observation, a changed snapshot, a deferred route) is a reporting outcome: it does not change the fit the producer published under section 7.1. A test runs an unbound device with non-default global XMin, XMax and InvertX and checks the delivered coordinates.

**Roots.** Exact parent of `Calibration` for each producer:

| Producer and system | Parent of `Calibration` | Source and view |
|---|---|---|
| RDCTOUCH, 2000 to 7 | `HKLM\SYSTEM\CurrentControlSet\Services\rdctouch\Parameters` | DriverEntry RegistryPath plus `Parameters`; native view |
| RDCTOUCH, 98 and Me (WDM 1.0 image) | `HKLM\Software\RDC\WinHid`, the 9x machine store (Identity store kind 2), shared with RDCHID.VXD; the USB and I2C families keep their IDs apart | opened by absolute path through NTKERN, as RDCTOUCH already opens absolute paths; one machine root, so the record survives a port move or a reinstall of the device; qualified by guest readings on 98 SE and on Me, one set on the stricter loader probe |
| RDCTOUCH, NT 3.1 to 4.0 hosted | `HKLM\SYSTEM\CurrentControlSet\Services\WDMHOST\Drivers\RDCTOUCH\Parameters` | its W4 RegistryPath plus `Parameters`; with a fixed Identity reply the client uses the table path |
| RDCTOUCH, 95 hosted | the live PDO's software key, `Parameters` | Host PDO Driver key binding; the client requires the kind 4 Identity extension |
| RDCHID.VXD, 95 to Me | `HKLM\Software\RDC\WinHid` | registry calls at application time or while it serves a program's DeviceIoControl request (Identity, Save, Apply and the other calibration codes), never at interrupt time. A DeviceIoControl request runs on the calling program's own thread, where the VMM registry services may be called; the driver's log level is saved on that path too |
| RDCHIDI, NT | its service key's `Parameters` | the RegistryPath it receives, copied into a bounded buffer at DriverEntry; reads open and close per observation. An empty or unretainable path gives state 0 with ordinary delivery unchanged; the empty-path fallback for settings is never a calibration root |
| RDCTSER and the modern serial agent | RDCTSER's `Parameters`; the native-view `HKLM\Software\RDC\WinHid\Serial\Parameters` | comparison deferred: state 0 until their producers adopt this rule; their census readers stay |
| DOS and 3.x | `RDCHID.INI` | comparison deferred, state 0; the tuple's legitimate revision 0 is defined when that reader is built |

The 9x `DevLoader` probe accepts only a complete `*WDMKIT` or `*ntkern`
of type `REG_SZ`, matched without regard to case, with one optional
trailing NUL. The returned byte count must cover the header and the
declared value. An unreadable or other result leaves the host unknown.
RDCTOUCH has no calibration store and skips the start load. Identity,
Begin, Save and Reset return result 10. Status carries no capture, Save
or Reset capability. The start host record covers malformed successful
queries and the matching altered builds.

On every registry route, initial absence of the binding key is an empty snapshot with revision zero. The client creates the binding key under the registry gate at the first authorized Save or Reset that needs to persist a record, or the first serial Verify of an unverified pair, after checking the binding spelling and obtaining fresh Identity. Identity and snapshots never create keys. A Reset with no binding key and no live revision creates nothing. The gate also creates the parent `Calibration` key if missing. On the NT, hosted and modern serial routes the installed root above `Calibration` must already exist. The 9x machine route may create its root under the same gate. The first write has no stored predecessor to back up, uses the live revision rule in section 7.1 and requires flushed, exact sealed readback before Apply. A binding key left empty after a failed first write is the empty state, and the next write takes the ordinary path.

**Census.** The client's census reads the same roots with the same decoder flags. On 98 and Me it reads RDCTOUCH's records in the 9x machine store `HKLM\Software\RDC\WinHid\Calibration`, which it already reads once for RDCHID.VXD, instead of a `Services\rdctouch` key. On 95 it keeps listing hosted RDCTOUCH stores from the deduplicated live software keys whose devnode names `RDCTOUCH.SYS`, labelled as candidates; completeness is stated for that live scope only, a failed walk or a key that disappears marks the census incomplete, and records of unplugged devices are outside it. Each subkey name is checked before any value read: a name longer than the enumeration buffer (a more-data answer) or one that `rdch_bind_parse` rejects is listed by ordinal as unrecognized, without its name, and marks the census incomplete. The census reads a binding only when enumeration before open and after the value reads each finds exactly one case-insensitive match and its name is byte-identical to the ID. A mismatch marks the entry changed while read and the census incomplete. The two enumerations cannot establish the identity of the opened object on every Win32 system. The read-only report accepts this residual race because the report never writes and marks no record as current from it. Setup and repair keep their own installed and disconnected inventory (section 7.3). On 95 the client resolves the selected hosted owner's store through its kind 4 Identity extension. A fixed reply has no writable locator on 95. For NT 3.1 to 4.0 hosted RDCTOUCH, a fixed reply resolves to the table path. A listed candidate alone gives no writable authority. On 98 and Me Save uses the machine store like RDCHID.VXD's bindings.

**Privacy.** IDs (including serials), revisions, record bytes, CRC values and tokens never appear in block 22, the report, logs or raw blocks. Only the state and the record 0016 section 8 allow-list do. For binding, the serial bytes and the derived ID stay inside the producer's adapter and never reach diagnostics; the ordinary HID string request (HID_STRING_ID_ISERIALNUMBER) is unchanged. The RegistryPath extension is Identity data and is never exported or logged. Authorized Identity and write transactions remain internal paths. Tests carry canaries for each ID family, an unrecognized name and an over-length name, and check that block 22's revision and CRC words are zero.

### 7.5 Reload, shared bindings and concurrent captures

Terms. The *locator* of a record is the resolved store root plus the actual calibration section or subkey name that section 7.4 gives for the binding (for the shared COM tuple, the COMn section: two protocols on one port address one locator, and protocol, baud and credential are applicability and baseline fields). Status ID, generation and Kind only target a live owner; they never decide equality. An *owner* is one served device or function slot, or one COM claim, of one producer, with only its own collection rows collapsed. Section 7.4 states the shared COMn exception to root plus encoded ID.

- *Refresh of a running owner.* There is no calibration Reload. The ordinary settings Reload (TWC_RELOAD and its transports) never reads or publishes calibration. A running owner takes a changed record only through the authorized path of section 7.1: Save, flag 3 or flag 4 (re-Apply), and Apply, under the gate and after recovery and its barriers; or at its next start. A peer that is not the target of that Apply therefore keeps its fit until it is re-Applied or restarted. No producer pushes a fit to another owner and no new lock is taken.
- *Apply target.* The live owner and generation named by the write token; for Reset, Verify, repair and re-Apply, which need no Begin, the owner the authorization names. One installed fit serves both the finger and pen collections of that owner. The .386 handback and deferral to restart (result 9) are unchanged.
- *Start load.* At start the owner reads its locator once, before input admission: the canonical record, else the backup under the delivery rule of section 7.3 (including its missing-INI retry), validating the serial protocol, verified baud and stream credential of section 6.1. With no usable record, an optional-fit route runs the uncalibrated mapping and a required-fit route delivers nothing. A failed live refresh keeps the mapping and revision in force. The revision in force is replaced in the same step that installs a record (start, Apply, handback), including a saved reset and a sealed blank tuple; an unversioned legacy tuple has revision 0; a deferred Apply leaves it unchanged until the receiving owner installs the record. The revision in force is never exported (section 10). Calibration valid and the revision are independent.
- *Revision allocation with peers.* Fresh Identity is read from every known live owner of the locator (collection rows collapsed). The new revision is newer, in the wrapping order of section 7.1, than every valid store revision and every live owner's revision in force; an unreadable known live Identity or an ambiguous order leaves the operation unconfirmed. Repair authorizes and reads back only the owners it will Apply to; the other owners stay eligible for re-Apply or restart.
- *Block 22 state.* Section 7.4 (its observation procedure and first-match table, including the deferrals for RDCTSER, modern serial and the DOS and Windows 3.x routes, and state 3 for an absent canonical record with backup evidence) is the sole definition. This section adds only that the revision in force it compares is the one defined here, that a well-formed but locally inapplicable record is still compared by revision, and that the 92-byte form keeps its revision and CRC words zero on every read path.
- *Census and repair target.* A revision is allocated only when the census of the locator is complete: every producer that can serve the root answers, none overflows, every candidate peer resolves to its actual root and view through the authorized local path, and owner generations are checked again under the gate (a start or rebinding takes the producer's delivery lock and either completes before the final Identity read or fails the generation check). Otherwise the operation reports unconfirmed before any mutation. A starting owner needs no part in the census: it only reads the stored record, whose revision the gated writer has already seen and allocated above, and it publishes its revision in force afterwards, so a later census (which runs under the gate) sees it, and a generation check catches one that started in between. A repair or rebuild authorizes one precommit Apply target per locator: the selected owner, else the lowest producer, row ID order among present eligible owners. After durable readback it Applies that target; every other peer is refreshed by its own gated flag 4 transaction, or, for a deferred record, the restart result. Sections 7.1 and 7.3 use this policy.
- *Exclusion.* Within one producer, Begin, token-zero Reset, Verify (with its stream check), repair and re-Apply return busy (5) while another owner of the same locator holds a lease, a write token or a running stream check; Stream check Start takes the same locator exclusion atomically and keeps it until the check ends, expires or is cancelled, and its check ID is bound to the owner generation, locator, protocol, baud, expected revision and the section 7.1 baseline. Save flag 2 rechecks that baseline under the gate after recovery and rejects a stale check, including an equal-revision change of the tuple bytes or the serial settings. The check and the acquisition are one atomic step and teardown is scoped to the owner and token. Across producers captures may overlap and commits serialize under the store gate; after recovery the baseline of section 7.1 step 1 (binding, revision, complete stored record, serial settings) is compared, a mismatch ends the capture even at an equal revision, and unrelated edits are preserved.
- *Shared warning.* The calibration program counts distinct present owners per locator through the authorized local path. Identity gives the binding and store kind. On hosted 95 and hosted NT 3.1 to 4.0, the client resolves the root from the kind 4 Identity extension. Hosted NT 3.1 to 4.0 also supports the table path for a fixed reply. Unavailable or overflowing coverage counts as unknown and gives no warning. Nothing is added to Status or snapshots. Draft wording: "This calibration is shared with another device of the same model."
- *Delivery transitions.* Installing a different fit on a live owner releases held output and resumes on fresh input after an up, as capture teardown does, including a contact held during token-zero Apply. Flag 4 applies only under its section 3.2 checks. An inapplicable tuple reports "not applicable to this owner" and delivery stays as at start under section 7.3; an equal revision reports "current". The restart result (9) is kept only for a record that is durable but deferred. A serial settings change that invalidates the retained tuple's protocol or verified baud invalidates the in-force credential at once; the ordinary Reload stays calibration-free. Startup admission uses the read-only snapshot rule of section 7.3 and never infers write confirmation.
- *Hosted RDCTOUCH on Windows 95.* Resolve the live PDO's software binding at start. The host's IoGetDeviceProperty (DevicePropertyDriverKeyName) returns the class and instance used by the Windows 95 software-key lookup. Resolve it under `System\CurrentControlSet\Services\Class`, append `Parameters`, and validate the resulting HKLM-relative path by the hosted NT rules. DriverEntry's path belongs to the loaded image and cannot identify a second PDO. Start load, Apply and peer checks use the resolved per-device root. Return that Parameters path in the kind 4 Identity extension. The installed Parameters key must exist. Admit an exact binding spelling or a cleanly absent Calibration or binding child for first capture. For an existing binding, run FindCalSpelling before and after the value reads, requiring one exact match with no case-only twin. An unverified locator returns result 10 and clears Capture, Save, Reset and Capture Ready in Status. Block 22 follows section 7.4. The client checks the spelling under the store gate, flushes the canonical write and reads it back before Apply. The producer reads the canonical record at passive level and requires the exact authorized bytes before publishing.
- *No binding.* A device whose ID cannot be built (including a device whose store key name cannot be verified) has no locator. Identity, Save, Reset, Verify and repair return result 10, and Status clears the Save and Reset capabilities. Begin and Stream check Start return result 10, and Status clears the capture, capture-ready, Save and Reset capabilities. No volatile fit is installed from an unsaved capture. At start or rebinding without a locator an optional-fit route runs the uncalibrated mapping with the global settings and a required-fit route delivers nothing; a failed refresh of an unchanged binding keeps its running fit. Section 5.2 lists these results with the other result 10 cases.

## 8. Alternate input and recovery

Capture starts only after Enter on the opening screen, which shows a working keyboard; this is the admission precondition and is not checked again. A keyboard lost later is recovered by reconnecting it. Every step works from the keyboard. A required-fit screen without a valid fit stays capture-ready while its delivery is off. Cancel, timeout and failed fits keep the prior record. Section 7 governs write failures. On a required-fit route the client refuses to request Reset unless its pointer census lists another present, enabled owner. Compare the triple of census producer, row ID and generation, excluding all rows of the affected live owner (its finger and pen rows) and not the rows of its locator. IDs from different producers are independent even when numerically equal. Another owner counts only if its delivery survives the operation, so a peer subject to the same handback, restart or fit change does not count. A repair that resets or blanks a required fit uses the same rule. Settings offers Calibrate instead, which replaces the fit without a gap.

When a required-fit screen is fenced and is the only pointer:

| System | Steps |
|---|---|
| Windows 3.1 enhanced and later 3.x enhanced, 9x, NT | Answer the first-use prompt at logon with Enter (Calibrate now). Or open the program from the keyboard: Ctrl+Esc, Run, `RDCHCF32 /CALIBRATE` (`RDCHCFN /CALIBRATE` on NT 3.1 and 3.5); in Program Manager File, Run, `RDCHCFGW /CALIBRATE`. On Vista and 7 confirm elevation from the keyboard. |
| Windows 3.0 enhanced | Exit Windows and run RDCHCFG /CALIBRATE on a supported DOS route. |
| 3.x real/standard | RDCHCFGW prompts at its next start, or File, Run as above. It probes INT 2Fh AX=1686h at run time and uses ES:DI through DPMI in standard mode. Without DPMI (Windows 3.0 standard mode), it shows "Exit Windows, then use RDCHCFG /CALIBRATE." |
| DOS, Windows 1.x/2.x | `RDCHCFG /CALIBRATE` at the DOS prompt. |
| No keyboard | Attach one (a PS/2 keyboard needs a restart), then as above. |

The user guides carry these steps, including the required exit to DOS for calibration from Windows 3.0 enhanced mode.

### 8.1 Order of work

S1 and S1d may start in parallel as separate slices; the store core uses no Status types. After S1, S2 and the NT part of S3 can proceed in parallel. S5 integrates the producers after S1d and the applicable Status slice. S6 and S7 integrate the clients before S8. S7 reruns the S1d recovery table through the real INI adapters. S9 follows S8 and the applicable Setup progress and restart support of 0011. Section 10 assigns the tests.

## 9. First use, Setup and removal

The decided serial first-use prompt of 0002 section 15.2 ships: RDCTHLPW in enhanced mode, RDCHMON where it owns the serial route, RDCHCFG and RDCHCFGW at their next start on the remaining supported routes. Windows 3.0 enhanced and standard mode without DPMI use RDCHCFG after exit, where the route is supported in DOS. The prompt appears after stream verification for a required-fit screen without a valid fit, with "Calibrate now" and "Later"; Later leaves Settings available. Release 1 Setup uses the Q93(a) hand-off of 0011 sections 11.1 and 11.5 (task 8.20), as specified below.

Setup installs the programs of section 2, registers status start (section 4, Q86(a)) and writes no `ShowStatus`, so the section 4 default holds and an earlier choice is kept. On Windows 3.x it adds Settings and removal items (Q98). Installation files write the hold and timeout defaults and no fit; upgrade keeps records and tuples. Removal follows Q100(a): fits and preferences stay unless Remove settings or `/PURGE`; retired NT service records go to the Retained subkey of 0011 section 7.1; only owned startup entries go, and Windows 7's own calibration is never touched.

### 9.1 Query and Run

After the affected install or upgrade has passed its ownership and input
checks, interactive Setup runs Query from the installed client selected
below. It offers "Calibrate now" or "Later" using the existing first-use
wording. Query is read-only and has no visible UI. It uses the section 5
client's live census and section 7 validation, coalescing finger and pen
rows for the same binding. An offer requires a qualified writer on this floor and a present capture-capable
screen that requires a fit and has no usable saved or live fit. A
confirmed saved fit awaiting publication gets the existing Apply saved
calibration or restart path. An unreadable or damaged store or incomplete
census cannot establish a missing fit. Surface the existing recovery
instruction where applicable. Exclude optional fits, pads, native
Windows 7 calibration and unrelated installed routes. For a configured
but unverified serial route that otherwise qualifies, Query may offer
the existing user-started stream check as part of Run. Query never
starts it.

The internal client forms are `/CALIBRATE /SETUPQUERY` and
`/CALIBRATE /SETUPRUN`, mutually exclusive. Both take `/TARGET "<absolute install record path>"`
and `/ROUTE DOS|WINREAL|WINENH|WIN9X|NT` (one literal route value).
The client verifies that the record belongs to this installation and
that the route matches the running owner and recorded finish scope.
Run requires Accepted and the opaque /ATTEMPT value from its
single-use launch permit (section 9.3). Query takes no permit. The target names Setup's record, which contains the installed
route family; binding selection stays within the client. On DOS and Win16 pass the explicit canonical INI path where
record 0010 Q33 requires it. Run rechecks authority, eligibility and the
live owner, opens the section 5 client at its ordinary opening screen
(or device chooser if several screens qualify), and uses its stream
check, capture, save, Apply and repair instructions. The opening Enter
requirement still applies. Setup offers one session for the install
target; the chooser and the result for the selected screen belong to
the client. Further screens can be calibrated in Settings.

| Running family | Client answering both commands | Invocation and driver path |
|---|---|---|
| Real DOS, including Windows 1.x/2.x and DOS continuation of a real/standard 3.x install | RDCHCFG.EXE | RDCHINST executes the installed EXE by full path and waits using DOS EXEC. The client uses the resident INT 2Fh signature, version and ES:DI requests of sections 2 and 3. A Windows 1.x/2.x session must end before this step. |
| Windows 3.x | RDCHCFGW.EXE | The Win16 Setup or interactive Win16 continuation uses LoadModule on the installed EXE and waits by dispatching messages while its finish page is disabled. Use the section 2 INT 2Fh real-mode, standard DPMI or enhanced PM adapter. In 3.0 standard mode without DPMI, record the DOS continuation and show the existing exit-to-DOS instruction. Windows 3.0 enhanced uses the DOS continuation where the affected route is supported in DOS. Later enhanced-mode capture requires the live .386 and the section 3.2 task-exit path. The continuation is interactive Setup for the recorded tree, with the DOS write continuation below when needed. |
| Windows 95, 98 and Me | RDCHCF32.EXE | The interactive Setup entry launches the installed EXE by full path with CreateProcess and waits on its process handle while dispatching UI messages. The client uses the section 2 DIOC or hosted access. |
| NT 3.x and 4.0 | RDCHCFN.EXE on 3.1/3.5; RDCHCF32.EXE on 3.51/4.0 | The interactive NT Setup entry launches and waits as on 9x, using the named control devices through the client. |
| NT 2000 to 7 | RDCHCF32.EXE | The interactive NT Setup entry launches and waits as on 9x, including the 32-bit client on x64. Use the existing control devices or the section 5 RDCHMON serial pipe. RDCHMON serves its existing capture requests; the client returns the numeric result to Setup. On Vista and 7 use the already elevated interactive Setup context so the process being waited on performs the work. |

If enhanced Setup needs to create or change canonical INI without a qualified
Win16 gate path, it records a pending INI step, with its settings plan and
explicit Q33(a) path, in the enhanced tree's install record. This applies
to static-only and paired installs. Windows Setup leaves the canonical
file alone and does not admit the affected input or enable first use
before verification. Show "Exit Windows, then run RDCHINST /W:<recorded path> /MODE:ENH /VERIFY." Substitute the recorded Windows tree path, using command-line quoting where required. Extend /VERIFY for
this pending enhanced step only: in plain DOS, validate the record,
tree, mode and plan, then acquire GAT, complete and verify the INI step
under section 7 and checkpoint it. Only this recorded install step may write through that invocation. This does not install a DOS resident
for a static-only tree. With an already verified canonical file and no
INI mutation required, Setup may continue without that DOS write step.
Resume Win16 Setup for the same tree to finish installation. For a 3.0
enhanced Win16 write refusal after installation, manual settings or
calibration needing mutation use the applicable DOS entry after exit.
An enhanced route unavailable in DOS remains available for read-only
status in Windows; the finish offer cannot start an unsupported writer.

Invoke the verified installed binary directly. On NTFS the check
compares the installed image token, which carries the full descriptor
with its SACL, so it needs the SeSecurityPrivilege that Setup enables
(0011 section 7.6.7). Without it the handoff stays unavailable rather
than starting an unverified image. A Setup worker, service,
or non-console NT session cannot start the handoff. Query uses the
same live route checks after a restart as at install finish. Use the same
interactive session and section 5 authorization as manual calibration.
The NT native Setup worker completes and releases its apply resources
before its interactive entry invokes the client. A missing owner or
serial agent before the route is ready leaves the continuation pending.
There is no additional driver or pipe command for Setup.

### 9.2 Completion contract

The numeric result is the DOS child exit byte (ERRORLEVEL, tested for
equality or in descending order) or the Win32 process exit code. All
other codes, abnormal termination, launch failure and missing results
are failures or interrupted attempts as described in section 9.3. Win16
passes the same numeric result in a private registered window message
to the launching Setup window, identified on the command line with a
per-launch cookie. The client registers its hidden reply window with
Setup before starting. Post registration after launch and wait for
Setup's acknowledgement before doing any client work. Setup checks
the window instance against the instance returned by LoadModule and
records its task with GetWindowTask. Accept a single completion
matching that window, instance, task, command and cookie. The message carries the cookie and result only.
The child sends it synchronously after releasing capture and the store
gate. The parent acknowledges after validating the durable receipt and checkpointing the outcome. Handle
a missing registration or a vanished reply window as interruption and
allow the wait to be dismissed into the recorded continuation. An
unacknowledged child exits without doing client work. A stale window
message cannot acknowledge a new launch. The
cookie correlates messages within cooperative Win16 applications;
normal installer and client admission still apply.

| Code | Query | Run |
|---|---|---|
| 0 | Offer available | Calibrated: section 7 confirmed the save and live Apply, including normal enhanced-mode handback |
| 1 | No eligible screen | Skipped: no longer eligible, or user chose Later before capture. Setup records its own Later choice with the same outcome without launching Run. |
| 2 | Invalid for Query | Cancelled by the user before final authorization |
| 3 | Failed to determine eligibility | Failed, including capture loss, failed save, superseding write or unconfirmed persistence |
| 4 | Saved fit appears to require restart to take effect | Needs restart: section 7 confirmed the record and Apply returned deferred |
| 5 | Route or context temporarily unavailable | No attempt started; recheck the pending continuation in the required context |
| 6 | Required fit already usable | Skipped: fit is already usable |
| 7 | Saved fit needs live Apply, or journal evidence requires store recovery before classification | Invalid for Run |

If authorization has crossed the section 7 cutoff, use its confirmation
and recovery rules before assigning an outcome, including on Cancel.
A confirmed record still awaiting a live Apply uses the existing
apply-saved action when supported. Only confirmed deferred publication
reports 4. Setup has no store gate, capture lease or write token while
calling or waiting. The client uses the same store core and adapters as
manual calibration. If the census after Claim discovers a need for Apply
or recovery, show the existing Settings or repair instruction and
complete Run with outcome 3. No result, progress field, command argument
or log contains a calibration binding identity, revision, coordinates or
capture credential. Setup records only the stage, coarse outcome, restart boundary and opaque admission and attempt fields of section 9.3.
The child displays any detailed calibration or store recovery message
in Run. After Query, Setup uses the existing Settings, repair or
restart instructions as applicable. A too-large store gives the section 11 instruction and cannot qualify for an offer. A skip after a changed census is
terminal for the Setup offer; it never grants write authority.

These client codes are independent of 0011 section 3.2 Setup results.
Calibration is an optional finish action after verified installation.
Skipped, cancelled and failed are displayed independently of install
success and leave manual calibration available. A required restart
uses Setup result 3 with the applicable existing restart instruction
and the existing restart consent. A still-required install check
continues to use result 4. Calibration failure never rolls back a
verified install.

### 9.3 Continuation and prompt ownership

Reserve a versioned finish step against the target install generation
in Setup progress before starting the owner or enabling first-use
startup. The finish step becomes actionable only after verified
installation. Abandon a reservation if apply is safely reversed. On NT use the alternating
progress slots of 0011 section 7.6.2 (STORE_PROGRESS0 and
STORE_PROGRESS1), tied to the published inventory generation. Preserve
the finish checkpoint when retiring the apply journal and retain its
terminal disposition with the installed record. On 9x use the progress
portion of the family install record under the installed RDCHID
directory. RDCHINST uses the progress portion of its install record for
the DOS target and selected real/standard Windows tree; win1-3 Setup
uses the enhanced tree's install record and shares that record with its
continuation. Use two independently flushable versioned checkpoints
for the early records, with length, integrity check and increasing
sequence, as in 0011 section 7.6.2. Commit and read back a change before
the next external action. Keep this progress outside RDCHID.INI and
the saved originals. The scope is the installation and route family;
Setup keeps no individual screen identity.

| Durable stage | Meaning and continuation |
|---|---|
| Pending | Setup owns the finish offer while installation awaits restart, first driver start or an eligible interactive context. After verification run Query. For an existing deferred fit, show the existing restart instruction and release the reservation to ordinary first use, except for the witnessed NT restart in section 9.5. If Query requires live Apply or recovery, direct the user to Settings or repair and release ordinary first use. Temporary unavailability stays Pending. For a missing NT calibration witness, follow the deferral rule in section 9.5. A definitive no-offer, usable fit or Query failure releases the reservation to ordinary first use. |
| Offered | Checkpoint before showing the offer. On interruption reopen the same unfinished finish page after Query revalidates it. Later records Skipped. Before invoking Run, checkpoint Accepted with a launch permit. |
| Accepted | The user chose Run. Resume an unclaimed permit only after invalidating it and issuing a new one under admission. If the receipt shows that a child claimed the permit, fold its matching result when available. A claimed attempt with no receipt and no live owner closes as failed using the existing finish message and Settings or repair entry. Never infer success, Apply a fit, or open another chooser from a new census for that claimed attempt. A valid receipt reporting temporary unavailability before any session work returns to Accepted without a live permit, eligible for another issuance. |
| Needs restart | Retain the folded deferred outcome and restart boundary in Setup progress. On the same boot or Windows session show the same restart instruction. After the boundary, retire the step with the existing Settings instruction and the recorded deferred outcome. Without screen-specific attribution, do not claim live verification or start another capture, even if Query would show a usable fit. |
| Complete | Persist the outcome, or ordinary first-use deferral, before retiring the continuation. A repeat run for the same finish step reuses this disposition. Carry it through no-change reruns and upgrades of an already admitted route. Create a new step only for a newly installed or enabled calibration-required route. Removal retires the step with its install scope. |

Use one admission guard per canonical install scope for Setup and ordinary
first use. Derive the guard name from the installer-assigned scope key in
the validated install record; preserve that key on upgrade and use it for
both entry points. Use a noninheritable named mutex on Win32, scoped across sessions
where the OS supplies the global namespace (section 7.1). On NT grant
eligible local startup identities synchronize and mutex release access,
and Setup the access needed to inspect the object. Use the installed
record's existing write authorization for all checkpoint writes. A
conflicting or inaccessible object stops admission. On Win16 use a
cooperative system-VM guard keyed by the canonical tree in the shared
first-use helper instance. Register the owner by task-associated window
and a fresh generation, with check and claim in one nonyielding call.
Store the generation on the owner window and in the guard record. Clear
on release or when the window no longer belongs to that task and
generation; reject stale release by generation. Refuse if ownership or guard access cannot be established.
Single-task DOS uses synchronous child execution and the durable permit.
An enhanced DOS box cannot own the Setup offer. Acquire this guard before
any store gate; never wait for admission while holding a store gate.

Before reserving Pending, adopting an existing finish step, or changing
Pending to Offered, Setup acquires admission and reads the latest valid
checkpoint under it. It cannot reserve while an ordinary startup prompt
owns admission. It waits outside the guard for that prompt to finish,
then rechecks eligibility. Ordinary startup takes the same guard before
reading disposition and holds it from that check through its prompt and
any resulting first-use session. If Setup reserved first, ordinary startup
sees the reservation and exits before UI. A crashed owner is reaped as
above or by mutex abandonment, always with a fresh checkpoint read.

Setup holds admission across the offer and choice. On Run, still under
admission, publish Accepted with an unclaimed permit tied to this install
generation and a never-reused per-step attempt sequence. Release admission
before launch or wait. This checkpoint reserves the released guard for
the matching client: ordinary startup refuses admission to UI while
Accepted is present. Setup's existing installer concurrency check keeps
a second parent from launching concurrently. Launch the verified client
with the permit's opaque sequence, and on Win16 finish the section 9.2
registration handshake. The child acquires admission, revalidates the
record and exact permit, and durably claims it in its own receipt record before any chooser,
stream check, capture, recovery mutation or UI. It keeps admission until
after closing its session and releasing the store gate. A failed,
expired or superseded permit grants no UI. A returning parent tries
admission before modifying Accepted. If the former client is still live,
it waits outside the guard; if a delayed child has not claimed yet,
the parent's invalidation of its permit prevents that child from
starting. If process creation definitively failed and the matching
receipt is absent, close the attempt as failed and keep the verified
installation. Once a child may have started, use the receipt protocol.
A crashed or inaccessible guard yields no launch while ownership remains
indeterminate.

Setup alone writes its progress slots. Run alone writes the receipt
slots while holding admission. Locate one pair beside the validated
install record, as CALRCPT0 and CALRCPT1 in the same record directory
or as sibling values in the NT record key. Use independent writes,
flushes and readback for the two slots, with the version, length,
integrity check and increasing sequence rules of 0011 section 7.6.2.
Implement slot selection, validation, sequencing and read/write once
in src/core/store/receipt.c. RDCHCFG, RDCHCFGW, RDCHCFN and RDCHCF32
use that unit with their family I/O adapters. Setup uses the same reader
when folding a receipt into progress.
The payload holds install generation, attempt sequence, phase (Claimed
or Result), and for Result the numeric outcome and restart boundary
when applicable. A slot from any other generation or attempt cannot
authorize work. Publish and read back Claimed before any session work;
a repeat Run with a matching Claim or Result exits without work.
After session cleanup, write Result to the other slot. Code 0 requires
confirmed canonical persistence and successful live Apply for the
selected screen. Code 4 requires confirmed deferred publication.
Flush and read back Result before releasing admission and signalling
completion.

Under admission the parent selects the highest valid matching slot
and folds its outcome into its own durable, read-back progress before
retiring the receipt pair. Retire by deleting the receipt files or
registry values under admission and verifying durable absence,
only once progress can no
longer consume their attempt. A cut after folding but before retirement
retries retirement without folding again. A torn Result falls back to
Claimed. A crash after save or Apply but before Result follows the
conservative Accepted path. A lost or unmatched process result or
Win16 message cannot advance progress by itself. If both slots lack
a valid match and are unreadable or show damage that could conceal a
claim, close as a failed attempt after ownership ends. Retry only a
provably unclaimed permit or a matching temporary-unavailability result.
Neither record carries a binding ID or revision.

Use the existing NT restart trigger or authorized manual rerun of the
same operation under 0011 section 7.6.2. For 9x and early installers,
resume through the installed family Setup for the same target after
starting the recorded system or mode. DOS uses RDCHINST, including the
existing /VERIFY boundary when applicable. The reboot or mode-change
instruction names the exact installed entry to rerun. A paired DOS/Win16
operation transfers ownership through its pending install record and
has only one finish step. Preview and foreign, stale or damaged
records cannot launch it. Revalidate install ownership, mode and any
required restart before continuing. Interruption after install
verification resumes the finish step without repeating binding writes
or entering transaction reversal.

Ordinary startup suppresses its prompt while its producer is Pending,
Offered, Accepted or Needs restart, and after a consumed offer. Setup Later, cancellation
and failure after an offer leave the manual entry available. With no
reservation or with recorded ordinary first-use deferral, startup checks
its normal prerequisites, including the qualified writer path, under admission
at the next supported start.
If startup cannot safely read disposition or acquire admission, it
leaves first use for the next supported start or manual entry.

Silent and unattended installs, including DOS /Y and unattended
continuations of interactive work, never launch Run, issue a calibration
prompt, or register a continuation solely for calibration UI. A fresh
unattended install or a Pending step with no offer made records ordinary
first-use deferral at finish and leaves the serial first-use prompt
armed. An unattended rerun after an offer or accepted choice preserves
that checkpoint and any matching receipts for interactive resumption.
Any required install verification, including an unattended NT result 4,
remains subject to 0011 section 7.6.2. Normal startup after Setup exits
is the existing first-use path, and uses the same client and store as
Setup.

### 9.4 Family record and finish adapter

For NT, /TARGET names the exact absolute Windows-root-relative
`RDCHID\Record\HEAD0.BIN` pathname. This names the record pair even
when the selected header is HEAD1.BIN. Validate the private directory,
both selectors and the selected inventory against the running Windows
root, control set, InstallationIdentity and published generation per
0011 section 7.6.2. Both selectors must confirm the same publication
before the handoff can use it. The client handoff requires an ACL-protected NTFS
record. On volumes without private record access controls, leave the
verified install and manual calibration available. CALRCPT0 and CALRCPT1
are files in that directory.
For 9x, /TARGET is the installed RDCHID directory's `INSTALL.BIN`,
validated by the family installer against the running Windows root and
installed ownership. DOS and the Win16 families use `INSTALL.BIN` in
the installed RDCHID directory of the DOS target or recorded Windows
tree respectively, validated against that target and selected mode.
A command cannot substitute a store, a receipt, or another tree as the
record. The scope is the family and the Setup-owned producer mask, with
the recorded serial port and protocol controlling the serial route.
Match the live producer to that scope before testing individual screens.

The Win32 guard is RdcHidCalSetup_ followed by eight uppercase hex
digits of the canonical scope identity, in the namespace of section
7.1. On NT the explicit DACL gives SYSTEM and Administrators
SYNCHRONIZE, MUTEX_MODIFY_STATE and READ_CONTROL. Interactive logon
identities get SYNCHRONIZE, MUTEX_MODIFY_STATE and READ_CONTROL.
Ordinary first-use admission uses the disposition handle in section 9.5. Validate the owner
(SYSTEM or Administrators) and exact DACL before use. Checkpoints and
receipts retain the record's existing private write policy. Failure to
validate the object, record, or interactive console context leaves the
handoff unavailable.

NT progress version 7 appends two eight-DWORD finish records to the
version 6 structure. Both wire prefixes precede the core's
retirement_armed and scm_cancel fields. Decode those fields as zero after
checking the exact length and CRC of the original bytes. Each finish
record contains generation, producer mask, stage, outcome, last attempt,
permit, restart boundary, and ordinary first-use flag. The existing length and CRC cover the entire record.
The first suffix holds the installed disposition and the second the
reservation for the proposed generation. An exact, CRC-valid version 6
record supplies two zero finish records. Keep existing disposition
through an upgrade of an admitted route. Publish a reservation only
with the verified new generation, discard it on reversal, and clear
retired scope on verified removal. An adopted finish step retains its
original generation as its receipt namespace and is carried by the
current validated installation's progress. Select and verify alternating
checkpoints before exposing their external effects. A replacement
reservation starts its attempt sequence at or above the preceding
progress sequence. A Run permit must agree in both progress slots.
This keeps a delayed client or a fallback slot from reviving an old
attempt after receipt retirement. Section 9.5 extends this layout in version 9. If a cut leaves one folded checkpoint
and one open checkpoint, re-establish both folded checkpoints before
retiring the matching receipt.

The shared interface is src/win32/calcli/calsetup.h. The family supplies
validated scope, durable I/O, admission, launch and offer operations. Reserve
before owner start, offer after verification, and run only after
readback of Accepted. Resume under admission using the latest checkpoint
and matching receipt. Retire receipts only after folding and confirming
progress. Migration requires the exact owned locator and an offline
producer throughout the gated operation. Preserve sealed records on
upgrade, re-seal legacy TouchCalData and INI tuples by sections 7.1 to
7.3, and leave damaged evidence for repair. Drive removal from the
owned inventory, retaining settings by default and purging only the
selected scope on explicit request. Legacy NT Setup takes the registry
store gate after installer concurrency and admission. Hold it across
Retained copy, purge, restore and their transaction recovery, and
release it before launching or waiting for a child. When reversing an
agent stop, checkpoint the child result before reacquiring the gate
for later mutations.

RDCTOUCH's legacy DWORD orientation and ranges are a CONFIGURATION
record, represented by the eight legacy DWORD settings for mode 0
under the binding key. The sealed TouchCalData mode 0 format carries
no orientation or range fields. Keep the legacy signed clamp, reversed
axis endpoints, and swap, invert, rotation and scaling order per binding. Assign
service-wide settings to the first binding in the qualified census;
other bindings inherit the shared service settings. Keep the service values until
the conversion and its readback are complete. Existing per-binding
configuration and sealed fits take precedence over imported values.

For modern serial, provision the exact `SER_COM<n>_<protocol>` key under
`Software\RDC\WinHid\Serial\Parameters\Calibration` in the native
64-bit view on x64. Parse the owned SerialTouch setting with the existing
serial parser and encode the binding with the shared binding encoder.
Retained export and purge enumerate the owned descendants, including
disconnected historical bindings. Require exact spelling and an owned
inventory match before copying or deleting. Complete and verify Retained
export before removing a retiring store and purge backup before
canonical under the store gate. Preserve unrelated keys.

### 9.5 NT disposition, hosted signal and serial ownership

An ordinary modern NT startup reads `%SystemRoot%\RDCHID\DISPOSITION`,
a sibling of the private Record directory. Its entire contents are three
little-endian DWORDs: format 1, InstallationIdentity, and state (0 blocks
ordinary first use, 1 allows checking its remaining prerequisites).
Only SYSTEM and Administrators may change it. Interactive identities
receive FILE_GENERIC_READ with no inherited ACEs. Keep Record and all
of its files private. Qualify NTFS, the protected application directory,
the file owner and exact DACL, the single link, the current installation
identity, and the console. Absence, denial, unknown encoding or identity
mismatch suppresses first use. The ordinary client locks byte 4096
beyond the disposition data and holds the read-only file handle with
read sharing through first use. Closing the handle releases admission.
Setup invalidates the projection before any installation writes and
publishes it after validating a verified installation. An open reader
prevents publication or invalidation until it closes. The installer
qualifies the fixed client image as owned before enabling the projection.
Ordinary launch requires the client image to have the protected
application read/execute DACL and keeps a verified file handle open
through CreateProcess. S5 supplies that image ACL and publishes the
projection as part of its lifecycle.

NT progress version 9 uses the current core prefix, followed by the
active disposition and reservation and seven queued dispositions in
publication order. Version 6 decodes with both finish records and the queue
empty. Version 7 decodes with the queue empty. Both require their exact
length and CRC and use the older four-member effect vector. The
pre-calibration cores use version 8 with four members and version 9 with
twelve INF members. Accept each exact core-only length and CRC with an
empty finish list. This compatibility applies to checkpoints within the
supported selector, inventory and saved-plan formats. The pre-merge
development Setup's progress 8 layout and its separate selector,
inventory and saved-plan formats remain unsupported. Reserve capacity
before writing an install plan. Publish by appending one entry per new
producer to the verified record and retain the prior list on reversal. Producers installed together share the install
generation. A promoted head starts above prior attempts so its receipts
cannot reuse the earlier producer's key. A list of eight obligations returns the calibration capacity refusal.
A consumed-scope DWORD following the queue preserves ordinary first-use
suppression for retired obligations until verified removal. The head alone
uses the shared receipt slots. Advance the head after its completion and
receipt retirement have been confirmed. Remove obligations of removed
producers on verified removal.

For NT 3.x/4.0 hosted RDCTOUCH, publish a volatile subkey
`CalibrationStatus` under the hosted Parameters root in 9.4. The
`BootNonce` REG_DWORD must be nonzero, stable across driver reloads in one
boot, and freshly generated after boot without reusing the previous boot's
value. The producer publishes the nonce after initialization. Under this
volatile key, each exact binding has a REG_BINARY `Publication` value of
three little-endian DWORDs: boot nonce, saved calibration revision and
deferred flag (0 or 1). Publish the tuple in one registry operation.
Publish flag 1 only for a saved revision whose delivery is deferred until
restart. Clear it when the revision is live or is no longer deferred.
A reader must match the live boot nonce and the sealed saved revision.
Missing, malformed, unreadable or stale evidence for an unpublished saved
fit leaves Query pending (exit 5) when the screen does not already have
a usable fit. For that screen flag 1 gives Query 4 and flag 0 gives
Query 7. Confirmed comparison with a live revision takes precedence.
A witnessed NT Query 4 keeps the finish in Needs restart until the
boot boundary changes. Other NT routes from NT 3.1 onward use the Setup
calibration witness. Under the installer lock Setup creates the volatile
`HKLM\HARDWARE\RDCWinHidCalibrationWitness` key in the native registry
view. Windows rebuilds the HARDWARE hive at boot, so a persistent registry
copy cannot supply this witness. SYSTEM and Administrators have full
control and Interactive has read access. Validate the owner and exact
DACL with no inherited ACEs on every read. When the qualified key lacks
a `BootNonce` value, Setup writes a nonzero random REG_DWORD under the
installer lock. This also recovers a cut between creation and the value
write. An existing unreadable or malformed value remains unusable. The nonce
comes from a local UUID. When UUID creation fails or is unavailable,
Setup writes no value and has no witness. The driver and Setup nonces
serve calibration only. Core Setup restart verification uses its own
evidence. On Vista and 7 that is the qualified event-log witness. Below
NT 6 it is the separate volatile `HKLM\HARDWARE\RDCWinHidSetupBoot`
nonce of record 0011 section 7.6.7. That nonce can also come from the
local clock, uptime and process ID. An unchanged nonce rules out a boot.
A changed one is not boot evidence by itself, because APPLY replaces a
deleted key within the same session. A restart boundary whose only
check is the boot check stays pending. A boundary with a separate
input, I2C or SMBus check continues on that check. Deferred file
retirement after a verified hand-back completes on consumed queue
entries with the files applied.
Both Run paths require a current nonzero calibration witness equal to
the issuing boot before writing Claim. If Setup cannot establish a
witness, checkpoint Complete with ordinary first use enabled, advance
the queue and leave serial first use armed. For an Accepted head, fold
matching receipts first and invalidate any unclaimed permit before
deferring. An exit 5 from Query prompts a fresh witness read. Temporary
Query unavailability with a live witness leaves the offer pending.

Hosted mode 0 reads the eight DWORDs from
`Parameters\Calibration\<binding>` at the exact Identity locator. A sealed
fit takes precedence. A missing or incomplete per-binding configuration
inherits service values. The only candidate for importing service values
is the first distinct qualified binding in Status census order (finger
and pen sharing one locator count once). Record the exact attribution
before an offline import and retry only for that locator. Client Run
records the first qualified hosted binding in the service Parameters
`LegacyConfigurationBinding` REG_SZ after Claim. Setup requires an exact
match to an owned binding and keeps the producer offline. It stages
the eight DWORDs under `LegacyConfigurationState` REG_DWORD 0, flushes
and reads back the full group, then publishes state 1. When that value is
absent, an existing complete per-binding configuration still applies.
State 0, an unknown state or an incomplete group uses the service values.
Setup preserves both fit slots, pre-existing per-binding values and the
service values. An incomplete census or an upgrade without an offline
window leaves the service settings in place.

Modern serial maintains two binding lists in the native registry view at
`HKLM\Software\RDC\WinHid\Serial\CalibrationInventory`. Each list is
represented by REG_DWORD entries named by the exact binding, under
`Active` and `Retained`, with data 1. A new inventory entry is flushed
before creating an absent destination. Existing unowned keys are
conflicts. Export enumerates Active and qualifies the exact source before
reserving Retained and verifying the copy. If a provisioning cut left
an Active entry with an exactly absent binding key, export skips that
entry.
Unreadable or case-conflicting source evidence stops the export. Purge
enumerates ownership even when a binding is disconnected or its key has
already been removed. Remove each ownership entry only
after its store deletion is durable. These operations use the family
install lock and the registry store gate. Native Setup S5 supplies the
family lifecycle calls.

## 10. Privacy, tests and slices

Amended by record 0016, section 8 (maintainers' answer to its question 3): the device report exports a fit's terms, mode, points and rotation, the store's health, whether the CRC is valid and whether the store's revision is the same as the driver's. The CRC value, revision numbers, binding identities, tokens and IDs stay unexported.

No status or calibration path logs key bytes, typing state or coordinates, and no log line depends on key activity (0010 section 6). Capture and preview coordinates live in bounded memory and are erased on exit; binding, revision, tokens and IDs are never exported. The RegistryPath extension is Identity data and is never exported or logged. S5 removes Emit's TraceKeys/TraceKey branch and its trace-only state from RDCTOUCH, keeping the delivery state that releases output. Reports keep 0011 section 3.4's allow-list; `scripts/check_log_keys.py` gains the new dispatch and sinks. Host tests inject synthetic normalized samples through an adapter with a fake clock, endpoints and stores; production builds have no synthetic source.

| Slice | Scope | Host tests (each fails first) |
|---|---|---|
| S1 status core, NT | `rdchctl.h`; new `src/core/status`; Status in `src/nt/rdchctl.c` and `src/wdm/rdctouch.c` (slot rows) | Layout, revision, withheld view, overflow; sessions, access, stale handle; slot ID and generation across replug; stop ends lease and write token, and start advances generation without refilling the slot; short Status capacities; Terminal Server withheld for all callers; activity from each NT producer and same-ID handoff with notifications |
| S1d shared store core, independent of S1 | src/core/store and its test folder. Keep parsing, the pure recovery function and revision comparison separate from gate, I/O and Apply adapters. Use the C89 32-bit word header, nibble-table CRC, the shared two-slot receipt reader/writer (src/core/store/receipt.c), and a generic fault-injecting model with independent working and durable data and namespace images, an edge counter with a crash cut, and a namespace barrier. | Host and 16-bit: CRC "123456789" gives CBF43926h; legacy migration, framing and size bounds, otherwise valid oversized legacy and marked canonical images and over-limit output all stop too large before mutation, exact seals and typed and semantic damage; edit [RDCHID] and keep it valid, edit a calibration section and repair only that binding. Enumerate all 5^5 file observations with applicable equality, framing, authority and archive-plan variants and all 4^2 registry pairs with authority variants; assert one action, exercise every row, apply it, cut at every edge and rerun recovery to the same terminal state. For a cut that loses the action, retry from the surviving durable observations. Verify subsequent reruns are idempotent. Where a fault destroys an input or leaves a possible cross-link, assert the corresponding safe terminal outcome and verify repeated recovery preserves it. Include prefix, mixed, drop, directory-tear and short faults; lost rename and durable rename without its preceding delete; identical names sharing a chain including BAD; equal bytes on independent files, a cross-linked pair sharing one data image with either name still live after a cut, confirmed repair from verified INI or an eligible backup without a checker result, distinct RDY and new canonical allocation, and both old names quarantined with the shared-space warning. In the model delete either old archive and verify that the new canonical stays valid and byte-exact. Cover declined and stale confirmations, cuts at each staging, quarantine and promotion operation and barrier, and full quarantine slots; partial NEW filling the disk; failed close with otherwise complete NEW, stage cleanup and rollback faults, flush uncertainty, cap exhaustion, preserved verified sources and repair with no source. Refine ordered cases with failed comparisons, BAD archival cuts and occupied-slot equality, unique versus redundant ineligible RDY, and two damaged bindings with authority for one. Restore from an already framed settings-only BAK and rerun with BAK retained. Cover older BAK missing a live/new binding, damaged framing without BAK or confirmed plan, and a cut after staging before quarantine. Cut after promotion or canonical write but before a failed barrier, then reacquire; assert no confirmation or Apply until the barrier succeeds. Fake sharing disabled: single task proceeds, DESQview and other task switchers refuse, a DOS program under Windows real, standard (including 4680h alone) or enhanced mode refuses before gate open and recovery, and qualified Win16 writers proceed. Repeat Windows DOS-program refusal with sharing enabled. Exercise the Win16 busy owner kind and unknown contention. Cover paused owners, successor races, mutex abandonment and paired-store resumption. For row 19 restore over a newer live revision using flag 3 and verify exact readback and Apply; without authority in row 12 or 19 verify damaged, unchanged canonical and backup delivery. |
| S2 early-floor status, after S1 | RDCHID.VXD, RDCHID.386, resident AL=38h and 3Fh, enhanced PM AX=42h and V86 route refusal, src/dos/win/statusio.c. Add RDCHAPI_INI_GATE (42h) and RDCHCAP_INI_GATE (04000000h) to rdchctl.h. | Envelope, bounds, wraps, overlap, handover, both version discovery routes, old resident, absent driver, unsupported caller kind and malformed gate requests. Exercise every advertised DOS-box operation through the .386 V86 entry with a displaced resident canary; verify DOS-box /REPAIR refuses mutation and never sends Save or Apply through the resident. Force V86 AX=0042h and verify refusal, unchanged gate state and bit 26 clear on both discovery probes. Qualify the 3.0 enhanced Win16 refusal with the system VM intact. On 3.1 compete with two qualified Win16 tasks, with and without SHARE, and end the owning task with the system VM intact. Exercise unavailable ToolHelp, GAT rundown contention, stale exit cleanup after a successor, explicit release, reentry and Windows exit. |
| S3 tray, after S1 (NT), S2 (9x) | `src/win32/rdchmon` status UI, icons, `ShowStatus` | Priority with unreadable sources and incomplete censuses with only non-present rows, including faults and refusals, single instance, fallback window, shell restart |
| S4 early status UI, after S2 | `src/dos/statuscfg.c`, `src/dos/win/statuswin.c`, RDCTHLPW | Tokens, ERRORLEVEL, Win16 window, timers on mode exit |
| S5 calibration core, after S1d and the applicable Status slice | src/core/calib; dispatch in every producer and the RDCHMON pipe | Section 6.2 host and 16-bit fixtures; the producer emits the Identity extension for kind 4 when it fits (below 224 is short, capacity from 224 through 225+n gives the fixed reply, 226+n fits, and other kinds return 224); section 7.5 cases: two slots on one locator and two rows of one slot; an equal ID under different roots or views; two protocols on one COMn; an incomplete census and a start during allocation; same-producer busy for repair, re-Apply and a stream check; a cross-producer capture ended by an equal-revision byte change; a peer refreshed by flag 4 after repair with the not-applicable and current results; unbound result 10 with its capability bits; a contact held through a token-zero Apply; hosted 95 kind 4 Identity, distinct PDO roots for equal IDs, first capture with no child, Save and Reset with passive canonical readback, failed readback without publication, and producer-side key verification (exact name found before and after the value reads, a name differing only in case, a changed name between the two lookups); reload during capture and between publication and the barrier; wire; pipe impersonation and unavailable sessions; lease, cap, overflow, lift and privacy canaries. Repair from older backup with a newer Identity, reset without a source, live restored fit, stale Apply after repair, revision wrap and ambiguous ordering; durable write without Apply, then fresh authorization or a second Save succeeds. Begin and token-zero Reset, Verify, Repair and re-Apply are busy during a competing write token on serialized routes. |
| S6 Win32 calibration, after S5 | RDCHCF32 and RDCHCFN `/CALIBRATE`, store writer, manifest | Malformed Identity extensions are rejected. The client resolves the Parameters path from the kind 4 Identity extension on hosted 95 and hosted NT 3.1 to 4.0. Check the fixed-reply table fallback on hosted NT 3.1 to 4.0 and the extension requirement on hosted 95. Check hosted 95 Save and Reset under the store gate, including a cached write whose flush or readback fails before Apply. Pixels at 96, 120, 144 DPI; Apply 0 and 9; competing Apply and exact kernel readback; Apply 6 or 7 with matching, wrapping-newer, unreadable, ambiguous and conclusively old readback; mutex lifetime across registry write, flush and readback failures with live or expired tokens; abandoned mutex and two writers; damaged canonical and backup on kernel, hosted and agent stores; failed RegFlushKey after setting canonical followed by fresh acquisition; RDCHCFN /REPAIR and RDCHCF32 /REPAIR on their installed floors; x64 view |
| S7 early calibration, after S1d, S4 and S5 | src/dos/calibcfg.c, src/dos/win/calibwin.c and the real INI adapters | Rerun the S1d recovery table through the real INI adapters, including gate and barrier ordering, a failed namespace barrier after promotion, and a succeeding fresh recovery. In plain DOS send Ctrl-C and inject a critical error with Abort available. Verify INT 23h returns and INT 24h returns Fail, cleanup completes and a successor can acquire GAT. On real files hold a reader through all rotation retries; verify BIOS tick delays across midnight and that Win16 does not dispatch messages; with INI absent check the 2 s reader fallback to verified BAK. Qualify NT volume open and flush on FAT at NT 3.1 and on NTFS, access refusal and authorized retry, and DOS extended sharing errors. Run RDCHCFG /REPAIR and RDCHCFGW /REPAIR on their supported floors. Exercise mode 12h and text, video restore, stream check and restored admission, and live or expired write tokens through Apply. |
| S8 install and guides, after S3, S4, S6, S7 | scripts/package.py, Setup registration and ShowStatus control, ordinary first-use wiring; docs/using/status.md, calibration.md and per-family guides with section 8 steps, repair commands, disk checker by system, confirmed quarantine and archive moves, size limits, restart instructions and exit-to-DOS calibration from Windows 3.0 enhanced mode | ShowStatus unset (shown), 0, 1; records kept on upgrade; purge; serial first use and next-start admission; RDCHCFG startup recovers a journal while /STATE leaves it untouched. Invoke RDCHINST /REPAIR, win1-3 Setup Repair and matching 9x and NT Setup Repair against damaged images. Fill the archive slots, decline and then confirm the move into RDCOLD, verify all archived bytes and resume repair. Cut between archive moves and exercise changed destinations and renewed confirmation without checker results. |
| S9 Setup calibration hand-off, after S8 and applicable Setup progress and restart support | Section 9 Query and Run, common finish state, shared receipt integration for all four clients and Setup, and family launch adapters; task 8.20 and guide steps for finish, continuation and unattended use | Check binary and route selection, malformed and stale requests, read-only Query, serial verification only after consent, optional/native/pad exclusions, chooser, lease and store gate release, every child result and original Setup result precedence. Cut before and after each checkpoint, launch, result and restart, including a two-screen lost-result case before and after the client Result, and a deferred result on A with a usable B after restart. Retry from both progress and receipt slots; cut across the claim, Result, parent fold and retirement. Verify only Setup writes progress, a torn Result falls back to Claimed, a completed fold is consumed once, and stale permits and receipts are rejected; race pre-existing startup in both admission orders, and retry with a still-live former child. Cover terminal upgrade retention, DOS/Win16 transfer and first enhanced creation without a live .386 using the recorded DOS write step, including a static-only tree. Assert no duplicate offer after a recorded choice, no concurrent prompt, no UI on preview/unattended or wrong session, and identity and sample canaries absent from arguments, results, progress and logs. |

Section 8.1 gives the order of work. New strings enter the resource string check as DRAFT.

Guest legs, only for what host tests cannot show; readings are recorded in `docs/testing/` as emulator readings:

| Guest | Shows |
|---|---|
| MS-DOS and FreeDOS, QEMU serial screen | /STATE; VGA and text calibration, video restore; tuple live in the resident; actual DOS sharing with and without SHARE in single-task DOS, owner exit and DOS/SMARTDRV flush order on the canonical volume |
| Windows 3.0 and 3.1 real/standard where supported, and enhanced | Status window; 3.0 standard DPMI probe reports unavailable and directs the user to RDCHCFG after exit. In 3.0 and 3.1 standard mode without SHARE start a DOS writer from Windows, including an installation with a recoverable journal, switch to Win16 and verify the DOS program refuses while a qualified Win16 writer can write; compare journal bytes before and after the DOS command. Repeat the DOS refusal in real mode where supported. On 3.0 enhanced qualify read-only DOS-box discovery, bit 26 clear on both DOS-box probes and V86 AX=0042h refusal and the Win16 refusal and DOS continuation. On 3.1 enhanced verify DOS-box /REPAIR directs the user to exit without changing the store, verify Status reaches the live .386 via V86 with the resident displaced, then repair using Win16 and check live Apply and handback. Without SHARE, compete with two qualified Win16 writers, then verify takeover and recovery when the owning task exits. Repeat with SHARE to qualify extended probe denial, file-handle cleanup and the repeated-busy restart hint. Exercise Win16 task death after acquisition, during write and after GAT close with Windows still running, including stale cleanup. With the .386 absent verify enhanced-mode writers refuse, including Setup. |
| 98 SE, USB QEMU touch | Icon change on touch; slot rows; Save and readback after restart. Exercise VWIN32 namespace flush and recovery with an LFN entry on RDY, including identical INI and RDY after an interrupted VFAT rename; verify recovery leaves both intact and reports ScanDisk and the repair action, then qualify the confirmed quarantine after ScanDisk, preserving canonical and archive bytes. |
| 95 OSR2, hosted USB QEMU touch | [Emulator readings](../testing/rdctouch-hosted95-guest-reading.md) on seeded records: `WK_GATE_OPEN` status, kind 4 Identity, start load, hosted capture and a replacement Save, exact readback after cold restart, and Reset with the peer record retained. The first Save with an absent binding child is host-checked only. Repair is owed. |
| NT 3.1 and 4.0, RDCTSER | RDCHCFN imports and window; 4.0 tray and calibration; NT 4.0 Terminal Server Edition withheld for all callers; registry mutex abandonment and recovery; unprefixed on ordinary NT 3.x/4.0 and global on Terminal Server Edition; S7 volume barriers on NT 3.1 FAT and NTFS, including access and failed-flush refusal |
| XP, modern serial | Pipe capture; another session gets no activity or capture |
| 7 x64 at 144 DPI, USB QEMU touch | DPI-aware targets, elevation, native-view readback, global mutex across sessions, WOW64 status and same-ID session handoff |
| S9 on DOS, Windows 3.x, 98 SE, NT 3.1 and 7 x64 | Qualify actual EXEC termination and ERRORLEVEL; Win16 LoadModule task correlation and DOS continuation; Win32 exit collection on both client floors, including the elevated x86 child on 7 x64. Verify one real boot continuation before capture on DOS and one through NT Setup post-boot verification, with the first-use startup running in the same boot. |

## 11. Wording and open choices

Inherited: the tooltip and the four menu items of record 0001 section 12.6; the calibration, Test, reset, Windows 7 native and first-use strings of 0002 section 15.4. Additions:

| Use | Text |
|---|---|
| Visibility | Show status at logon / Show status / Device status |
| States | No touch device / Pad active / Touch ready / Pad disabled / Touching / Pen in range / Error or refused / Not ready / Unavailable |
| Detail | Turned off / External mouse connected / Status unavailable / Access denied / Unsupported status version / Some sources unavailable / Calibrating / In use by another session |
| Missing required fit (tray), or stored rotation mismatch when the section 6.4 prerequisites hold (calibration program and Settings) | Needs calibration |
| Menu | Calibrate / Diagnostics / About |
| Calibration | Choose a touch screen / Choose finger or pen / Press Enter to start. / Lift, then touch the next target / Text mode / Text mode gives a less precise calibration. / Calibration cannot use this video mode. |
| Loss and failure | The display changed. Start calibration again. / The touch screen was disconnected. / Calibration could not be saved. / Another program changed the calibration. Run calibration again? / Restart Windows / Restart the computer / Exit Windows, then use RDCHCFG /CALIBRATE. / Calibration could not be reset. / This touch screen needs its calibration to work. Calibrate it again instead. |
| DOS writer in Windows, or later enhanced Win16 without a qualified gate | Settings cannot be saved. Exit Windows and run <refused command> again from DOS. |
| Win16 writer in Windows 3.0 enhanced mode | Settings cannot be saved from Windows 3.0. Exit Windows and run <DOS command>. |
| Pending enhanced INI step | Exit Windows, then run RDCHINST /W:<recorded path> /MODE:ENH /VERIFY. |
| Store unavailable under DESQview or a task switcher | Settings cannot be saved. Close DESQview or the task switcher and run <refused command> again from DOS. |
| File gate unavailable for other reasons | Settings cannot be saved. Restart Windows and try again. / Settings cannot be saved. Restart the computer and try again. |
| Registry gate unavailable | Calibration store unavailable. Restart Windows and try again. |
| Busy, then repeated busy | Calibration store busy. Try again. / Calibration store still busy. Close the program using the calibration store or restart Windows and try again. / Calibration store still busy. Close the program using the calibration store or restart the computer and try again. |
| Busy with known owner kind | A Windows program is using the calibration store. Try again. / Calibration store still busy. Close the Windows program or restart Windows and try again. |
| Possible cross-link | Settings files may be cross-linked. Run ScanDisk to check the drive. It may only report cross-links. <repair action> / Settings files may be cross-linked. Run CHKDSK /F to check the drive. It may only report cross-links. <repair action> / Settings files may be cross-linked. Run CHKDSK to check the drive. It may only report cross-links. <repair action> |
| Confirm cross-link quarantine | Make an independent settings file from <retained path> and move the old files to <archive folder>? |
| Archive limit | Settings repair needs free damage archive slots. Move older RDCHID.B00 through RDCHID.B03 archives from the RDCHID.INI folder or its RDCHXAR subfolder, then retry repair. |
| Shared-space archive warning | These archives may share disk space. Keep them until a disk checker has repaired any cross-links. |
| Setup archive move | Move completed damage archives to <archive folder> and continue repair? |
| Image or line too large | Settings file too large. Remove unneeded lines from <RDCHID.INI path>. |
| Damaged binding | Calibration store damaged. Run RDCHCFG /REPAIR. / Calibration store damaged. Run RDCHCFGW /REPAIR. / Calibration store damaged. Run RDCHCF32 /REPAIR. / Calibration store damaged. Run RDCHCFN /REPAIR. |
| Damaged image | Calibration store damaged. Run RDCHINST /REPAIR from DOS. / Calibration store damaged. Run Setup from the win1-3 folder and choose Repair. / Calibration store damaged. Run the matching Setup and choose Repair. |
| Store repair and confirmation | Calibration restored from backup. / Calibration store damaged. Calibrate this screen again. / Calibration save could not be confirmed. |
| Confirmed record awaiting publication | Apply saved calibration / Restart Windows / Restart the computer |
| Setup calibration finish | Calibration complete. / Calibration skipped. / Calibration cancelled. / Calibration could not be completed. Use Calibrate in Settings. |
| Setup calibration capacity (Draft) | Too many calibration steps are pending. Complete a pending step before installing another producer. |
| Repair action in Setup | Repair |
| DOS stdout | The ten tokens of section 4 |
| Removal | Remove settings |

Use ScanDisk on MS-DOS 6.2 and later and Windows 95, 98 and Me, CHKDSK /F on earlier MS-DOS and NT, and CHKDSK on FreeDOS. The checker is advisory and may only report cross-links. Repair creates the independent canonical whether or not a checker has run. For Win16 choose the checker for the underlying DOS. Replace <repair action> with the matching action from section 7.3. For binding repair use "Run RDCHCFG /REPAIR." after exit to DOS, "Run RDCHCFGW /REPAIR." on qualified Win16, "Run RDCHCF32 /REPAIR." or "Run RDCHCFN /REPAIR." as applicable. For full-image repair use "Run RDCHINST /REPAIR from DOS.", "Run Setup from the win1-3 folder and choose Repair." or "Run the matching Setup and choose Repair." Where enhanced Setup cannot write, use the RDCHINST command with the affected tree selected. For a refused DOS command, substitute the invoked program and its arguments in <refused command>. For a later Win16 refusal, substitute the equivalent DOS continuation with the selected tree or binding where applicable. Substitute the same DOS continuation in <DOS command> of the Windows 3.0 refusal. Show the exact pair and its destinations with the quarantine question. Substitute the verified source and archive directory in <retained path> and <archive folder>. Substitute the full canonical path in <RDCHID.INI path>. The Setup offer labels "Calibrate now" and "Later" use the inherited first-use wording.

Open choices include the six icon silhouettes, shown at both sizes in 16 colours. Keep the proposed 100 ms visible reads, the 180 s cap, hold 100 to 2000 ms and timeout 5 to 30 s. Default DOS to graphics with Text mode by key. Section 9 specifies the release 1 Setup finish action and uses the section 7 gate, seals and recovery.

QUESTION Q104: Interactive calibration for hosted RDCTOUCH on Windows 95
Audience: technical
Decided (standing instruction): (a), the recommended option.
(a) Ship Identity, capture, Save and Reset in release 1 through the live PDO's verified store (recommended: the installed per-device store isolates devices sharing the image). Qualify first capture, persistence across restart and isolation of two PDOs before shipment.
(b) Ship start load alone and defer interactive calibration.
Blocks: S5 producer and S6 client qualification.

## 12. Later

The Setup calibration hand-off ships in release 1 under sections 9 and 10 (S9). Record 0014 lists what follows release 1, one line each: grids; edge stretch, monitor chooser and rectangle; tray rotation detail and pending-fit mismatch; three-point affine and the HID offset; per-tool fits; Wait; a per-device RDCTOUCH interface; the verified-pair serial recheck; NT console, desktop and logon proofs; DOS and Win16 ownership proofs; a BIOS tick witness; the 95 RTM hosted Save and 98 SE multi-monitor legs. With Wait deferred, a per-session waiter limit has nothing to apply to in release 1.

## 13. Amendments to other records

1. 0011 section 11.1: pads get no calibration in release 1 (the absolute-pad sentence points to record 0014). The capture-loss cutoff is section 7's final authorization. The calibration program and Settings show "Needs calibration" on a bound rotation mismatch only with authorized Identity access, a readable bound fit and an available display rotation (section 6.4). Delivery continues. Windows 3.x uses RDCHCFGW where its route is available; Windows 3.0 enhanced and standard without DPMI use RDCHCFG after exit on supported DOS routes. Mode 2 replaces correction, orientation and range; edge stretch and monitor rectangle move to record 0014. RDCHCF32 elevates calibration on Vista and 7 without an x64 worker; 0011 section 7.5 is amended to match.
2. 0011 section 11.2: the pad identity and store sentences are superseded; stores are section 7's, the COM tuple for shared serial and one canonical `TouchCalData` per non-shared binding. Release 1 uses section 7's journal, repair and ownership rules, including the enhanced-mode driver gate. Only mode 0 preserves orientation and range.
3. 0011 section 11.3: RDCTOUCH status comes from the slots of `\\.\RdcTouch`, with WDMKIT access on 95 and the hosted link on NT 3.1 to 4.0. Record 0014 defers the per-device interface. Status activity is filtered by session instead of tagging status or requests with session.
4. 0002 section 15.2: the section 9 Setup offer replaces the serial first-use prompt for its install scope under Q93(a); ordinary first use remains armed on deferral. The client and driver use exact integer arithmetic (client floating point withdrawn); a mode 2 fit replaces correction, orientation and range; release 1 has four points on the primary display, and grids, edge stretch and the monitor step move to record 0014.
5. 0002 section 15.3: `TouchCalMode` and `TouchCalPoints` become client hints; `TouchCalData` and the tuple's `TouchCalRevision` are added.
6. 0002 sections 23.1 and 23.3: owners serving the capture ABI refuse `TWC_CALIB_ON` and `TWC_CALIB_OFF`; the control device answers 814h and 816h to 81Ch with rows per occupied slot.
7. 0007 section 8.4: PM/V86 functions 38h to 3Eh and 40h; capability bits 21, 23, 24 and 25, 22 reserved. RDCHID.386 implements PM AX 42h with capability bit 26 and intercepts the DOS discovery probe. DOS-box clients then use the V86 entry for every call. Both DOS-box probes leave bit 26 clear and V86 AX 42h returns refused. There is no new DIOC.
8. 0009: on 2000 to 7 RDCHMON is the modern serial capture owner, serves `\\.\pipe\RdcHidSerial` and hosts the status program.
9. 0010 slice 9 and Q40: verification becomes durable through Save with flag 2; the tuple gains TouchCalRevision and TouchCalCrc over the canonical serialization of its slice 9 decimal keys; every `RDCHID.INI` writer uses section 7's replacement and recovery.
10. 0011 sections 7.6.2, 11.1 and 11.5: use the section 9 finish step and result contract, with the S9 qualification for task 8.20.
11. 0011 sections 2 and 12, Q92: the status icon is shown unless the user switches it off (section 4). Setup offers no visibility option.

## 14. Per-type entry points

Status: proposed. The technical questions of section 14.9 are decided by their recommended option under the maintainers' delegation; the user-visible text of section 14.10 and the questions marked Draft wait for the maintainers.

Requirement (maintainers): RDCHCF32 stays one program with the switches `/touchpad`, `/trackpoint` and `/calibrate`, fixed names, case-insensitive. RDCHMON keeps one tray icon. It shows the last-used device and changes on touch, has a menu entry per device type including TrackPoint and a tooltip listing the devices. Two devices of one type open the Devices page or a submenu. The Devices page labels each device with its type. The stick and pad distinction comes from the driver's control-device report (Status), never from a device name. Setup makes the shell items (Start menu and the like).

### 14.1 Stick kind

Kind 5 is a pointing stick: an IBM or Lenovo TrackPoint, a DualPoint stick or an Elantech trackpoint, whether behind a pad's pass-through or on the auxiliary port alone. A pad with a stick publishes a pad row and a stick row with the same ID and generation, as a screen with a pen does (section 3.1); start, stop and replug move both. A stick alone publishes only the stick row. Stick rows keep bytes 20 and 21 and all capability bits zero and never set Pen in range, Calibrating or Native. Enabled follows the route that delivers stick motion and is not changed by the pad toggle. Fault and the device-fault and activity-unavailable reasons follow the shared route. Touching is set when the last stick frame (motion or a button change) was decoded less than 300 ms before the Status read; a frame stamped after the reader sampled its clock counts too. A stick sends frames only while it is moved or clicked, so this window replaces the lift a pad reports; it is longer than the slowest tray read interval (250 ms on 9x), so one nudge is seen. A button held still sends nothing and reads as idle after the window. The producer keeps the time of that frame only; the read compares it with the clock and samples no hardware. A suspend or a route rearm forgets it. Lift, inhibit, stop, unplug and session loss clear it as for a pad. Stick activity follows the same console-epoch rule as pad activity.

### 14.2 Forward compatibility

Kind is an open enumeration within Version 1:

1. A record may add a kind without changing Version when the header and row layout and the meaning of every existing field stay as they are. A change of layout or of an existing field's meaning is Version 2, which a Version 1 reader refuses as today.
2. Every reader of a Status reply it did not produce decodes it once, completely, before any use, through the one core decoder (`rdch_st_decode`): RDCHCF32 and RDCHCFN with their calibration, Devices and report code, RDCHMON, the guest probes, and the DOS and Win16 readers of slice S4 when they are written. The decoder checks the header as before (version, sizes, flags within bits 0 to 3, nonzero revision; a header-only short reply and the overflow bit keep their meaning). It checks the structure of every row: ID and generation nonzero, kind nonzero, byte 10 zero, sorted and unique by ID then kind. A failure anywhere refuses the whole reply. It then sets aside the rows of nonzero kinds it does not define, keeping only their ID and kind, and validates the remaining rows as a producer does. A set-aside row counts as no device, no fault and no refusal, and does not make the census incomplete. The report lists it as `Kind: unknown <n>` with its ID and no other field. Kind 4 is the defined refusal row, not an unknown kind.
3. A producer emits only the kinds its build defines. Its own check (`rdch_st_update`) stays strict, and capture requests (`calibcap.c`) accept only the kinds the producer defines: a request naming a stick is well-formed and is answered as stale, as for any kind the route does not carry, and an undefined kind is malformed.
4. State, reason and capability bits are not extended by this rule. A new bit on an existing kind still needs its own record and is refused by older readers.
5. A producer starts emitting a new kind only in the release whose readers already drop unknown kinds. The skip rule and the stick kind ship together in release 1, so no released reader refuses a stick row.

### 14.3 Producers and evidence

A stick row is published only from evidence the driver already has. The detection follows the Linux drivers its code follows:

| Producer | Evidence | Rows |
|---|---|---|
| NT PS/2 filter (`src/nt/ps2/ntps2.c`) | ALPS DualPoint flag (including the ALPS v3 stick presence read); Elantech capability bit for a trackpoint; Synaptics pass-through capability together with the guest's acknowledgement of Enable; on the relative route, the TrackPoint identification reply of `TpDetectRoute`, which the filter already sends | Pad and stick with ID 1, or stick alone on the relative route |
| WDM PS/2 filter (`src/nt/wdm/wdmps2.c`) | The same pad evidence. The relative route goes back to `i8042prt`, so there is no stick alone | Pad and stick with ID 1 |
| 9x PS/2 module (`src/core/ps2/dos9x`, shared with DOS) through RDCHID.VXD slot 0 | The same pad evidence, the Synaptics guest's acknowledgement taken from its wrapped Enable; on the relative route, the TrackPoint identification reply | Pad and stick with ID 1, or stick alone. The DOS resident has no Status in release 1 |
| NT SMBus (`src/core/smbus/nt/smbtp.c`) and the 9x SMBus module through slot 1 | None yet: the F03 setup enables its port without identifying a guest, and the Elan SMBus code keeps no trackpoint capability. A change that reads either adds the stick row with the pad's ID | Pad only |
| I2C HID, RDCTOUCH, serial, USB pads | None: a separate mouse collection does not tell a stick from another mouse | No stick row |

A producer that knows only of a pass-through port and no guest publishes no stick row. A Synaptics guest needs no TrackPoint identification: sticks of other makers behind the pad do not answer it, and on these machines the pass-through guest is the stick. Stick activity is new tracking: the shared PS/2 core keeps the time of the last stick motion (`Ps2Stick`), and the relative-route owners keep it for a stick alone. A stick has no fault of its own: an idle stick is silent, so its row shares the route's fault and Enabled.

### 14.4 RDCHCF32 and RDCHCFN switches

`/touchpad` and `/trackpoint` take no argument and combine with no other switch; anything after them prints the usage and refuses. Release 1 has one Settings page, the Devices page. Its Status part is the census: each source in the fixed source order, with the serial screen that RDCHMON reads on 2000 to 7 (its pipe) after the drivers, each decoded row as one entry headed by its type label (section 14.6). The switch opens the page and selects an entry from that same view, so the selection and the page cannot disagree. The selected entry is the first entry of the type, by source order then row order. It is selected and scrolled into view; a later per-type page takes over the same switch without changing its name.

- One or more devices of the type: the first is selected.
- None, with every source read: the page opens with the note of section 14.10.
- None, with a source unreadable: the page opens with the existing "Some sources unavailable" note instead.

The Devices page is read once, when the window opens. `/calibrate` stays the section 4 and 9 entry with all its forms (`/CALIBRATE /ELEVATED`, the Setup forms): a chooser when several screens qualify, the existing message when none does. Case-insensitive matching applies to all three. The usage string gains the two switches.

### 14.5 Tray

- Last-used device: RDCHMON keeps the kind of the row that most recently showed Touching or Pen in range. Within one read of all sources the first such row wins, in source order then row order. The icon shows the kept kind while a row of it is present and enabled, otherwise the first present, enabled kind in the order pad, stick, screen, pen. Only a complete census with no present row of the kept kind forgets it; an unreadable source, or a serial screen in use by another session, forgets nothing. A withheld view carries no activity, so it changes nothing.
- Icon: the Ready rank shows the last-used kind's icon (207 pad, 208 stick, 209 screen, 210 pen) in place of 203. At Touching and Pen in range the icon is the picture of the kind in use, filled green (211 pad, 212 stick, 213 screen, 214 pen): the pad's upper surface and the screen's face, and for the stick and the pen the whole background. A kind is in use while a present, enabled row of it that is not calibrating shows Touching or Pen in range. Of several in use the one that started last is shown, and of those starting within one read the first in the menu order, so the icon changes only when a kind starts or stops. The kind shown is also the last-used one, so its white picture returns when it is let go. 201 stands in only for a kind not known, and 202 is no longer shown. The other ranks keep their icons. The fallback window uses the same icons. The tray updates when the icon changes, even when the rank and tooltip stay the same. The new icons are original drawings with the sizes and depths of section 4.
- Menu: one entry per present type, in the order pad, stick, screen, pen, then a separator and the section 4 items. Touch pad runs the client with `/touchpad`, TrackPoint with `/trackpoint`, whatever the number of devices of the type. Touch screen and Pen have no switch: each runs the client with no switch, which opens the Devices page, again for any number of devices. Calibrate is shown only when a screen or pen row with the capture capability is present (section 1). The fallback window on NT 3.1 and 3.5 and without a tray carries the same items in its menu. The client is RDCHCF32, or RDCHCFN where that is the installed client.
- Tooltip: the title, then the state or detail line as today, then a device line naming each present type once in the menu order, with a count for two or more. Shell32 5.0 and later take 128 characters; earlier shells take 64. A device line that does not fit ends with "..."; when not even that fits after the state line, the device line is left out. The state line is never shortened.

### 14.6 Devices page labels

The Devices page shows each Status entry with its type label (section 14.10) taken from the row's kind, so the label comes from the driver and not from the device name. The saved report keeps the wire tokens (`pad`, `screen`, `pen`, `refusal`, and `stick`) so that report readers keep one vocabulary. The `/touchpad` and `/trackpoint` selection uses these entries.

Amended (maintainers' decision): the window's Devices page is in plain words, two lines a device (name; whose driver and its state), and no longer shows the Status entries, the detection evidence or the refusal records, which the saved report keeps as before. A status row names no device node, so its fault or switched-off state is put on a device only where the row is that device's own (one the row added, or the one pad of the PS/2 port or the SMBus); else it is named in a Status part under its type, as is a calibration that is needed. A driver is named only from the service, loader, minidriver, device filter or provider of that device. The switches select the line of the first device a row of the type belongs to. Where this section and 14.4 speak of an entry headed by its type label, that line is meant.

### 14.7 Slices and tests

| Slice | Scope | Host tests and altered copies |
|---|---|---|
| P1 census | `RDCH_ST_KIND_STICK` and the reader rule of 14.2 in `src/core/status`, `calstat.c`, `monstatus.c`, the report; the producers of 14.3 | Stick row beside its pad row, same ID and generation; stick alone; activity window edges (299 and 300 ms), a frame newer than the read, suspend; stop removes both rows; unknown kind 6 dropped without refusal, between known rows too, counted as no device and listed as unknown in the report; malformed structure in an unknown row, also after an eligible screen, still refuses; kind zero refuses; an enabled stick counts as the other pointer for Reset (section 8); Begin for a stick answered as stale, kind 6 request malformed. Altered copies: stick reported as pad, stick row kept after stop, unknown kind refusing the reply, stick touching without motion |
| P2 switches | `client.c`, `window.c`, usage, `check_names` | Argument table (case, extra argument, both switches), zero, one and two devices of a type, selection by entry. Altered copies: case-sensitive match, wrong type selected |
| P3 tray | `montray.c`, `monstatus.c`, icons | Last-used order, reset on removal, icon by kind, menu by present types and counts, Calibrate visibility, tooltip truncation at 64 and 128. Altered copies: last-used never updated, Calibrate always shown, tooltip cut inside the state line |
| P4 labels | `winreport.c` Devices view | Label per kind, report tokens unchanged except `stick` |

Every image linking a changed file is built and its imports checked exactly (RDCHCF32, RDCHCFN, both RDCHMON builds, RDCHID.VXD, the NT and WDM drivers). The wiring of the pad and its pass-through stick is shown on the host: the 9x lifecycle fixture starts and stops the real 9x PS/2 module with and without stick evidence, and the WDM fixture reads the pad and stick rows through the filter. Guests, once after the code review: 95, 98 SE and Me with the `tpstick` model (a TrackPoint alone on the auxiliary port) and with the `synpad` model (a pad alone), and NT 4.0 with `tpstick`, for the stick row, the TrackPoint and Touch pad entries, the last-used icon, the tooltip and the client switches; XP for the 128-character tooltip. The `synpad` model has no pass-through guest, so no guest reading of a pad with its stick is taken until the model gains one (pass-through capability, the wrapped Enable acknowledgement and wrapped stick packets).

### 14.8 What stays

The Status layout, Version 1, the rows and the ranks of section 4, the capture protocol, and the section 4 menu items and their wording stay as they are. Relative mice other than a stick, and keyboards, still have no Status kind. Stick rows from SMBus wait for evidence (section 14.3).

### 14.9 Questions

1. Forward compatibility of a new kind. (a) Kind is open within Version 1; readers drop unknown kinds after the structure checks (14.2). (b) Version 2 for the stick, older readers refuse. (c) A stick flag on the pad row. Decided (a): (b) blanks every older reader and (c) cannot carry the stick's own activity or a stick alone.
2. Stick activity. (a) Touching within 300 ms of the last stick frame. (b) Activity unavailable for sticks. Decided (a): the tray needs it for the last-used device, and 300 ms exceeds the slowest tray read interval.
3. A TrackPoint alone on the relative route. (a) Publish a stick row from its identification reply. (b) No row. Decided (a): the per-type menu then serves ThinkPads without a pad.
4. Evidence. (a) As in 14.3: capability bits for ALPS and Elantech, the guest's acknowledgement for Synaptics, the identification reply for a stick alone; no row for a port without a guest. (b) Also require TrackPoint identification of a Synaptics guest. (c) Also accept the first decoded stick frame. Decided (a): (b) misses sticks of other makers, and (c) gives a row that appears with use.
5. Unknown rows in the report. (a) List the kind number and ID only. (b) Omit them. Decided (a), for diagnosis of a newer driver with an older client.
6. Devices page and switches while release 1 has one page. (a) Select the type's Status entry on the Devices page (14.4). (b) Filter the page to that type. Decided (a): nothing is hidden.
7. Draft: two or more devices of one type in the tray. (a) One entry opening the Devices page. (b) A submenu with one entry per device. Recommended (a): with one page in release 1 a submenu entry opens the same place.
8. Draft: Touch screen and Pen entries. (a) Open Settings. (b) Run `/calibrate`. Recommended (a): Calibrate stays its own item.
9. Draft: `/touchpad` or `/trackpoint` with no such device. (a) Open the Devices page with a note. (b) A message box and exit. Recommended (a).
10. Draft: the tooltip on 64-character shells. (a) Title, state, then the devices cut with "...". (b) Drop the title line when the devices are listed. Recommended (a): the title names the icon.

### 14.10 Draft text

The wording is listed in the lane's draft file for approval; until then it is Draft. Menu entries: Touch pad / TrackPoint / Touch screen / Pen. Devices page labels: the same four words. Tooltip device line: the labels joined by ", ", with " (2)" after a type with two devices. Notes: No touch pad found. / No TrackPoint found. Usage: `Usage: RDCHCF32 [/touchpad | /trackpoint | /calibrate | /report file | /snapshot [folder] | /quicksave | /log [file] | /settings [file]]`.

The menu entries Touch screen and Pen start RDCHCF32 with `/touchscreen` and `/pen`, case-insensitive like the other two: the window opens with that entry selected and a `&Calibrate` button where a screen offers capture, or with the note `No touch screen found.` or `No pen found.`. The usage line is then `Usage: RDCHCF32 [/touchpad | /trackpoint | /touchscreen | /pen | /calibrate | /report file | /snapshot [folder] | /quicksave | /log [file] | /settings [file]]`. Where `/touchpad` or `/trackpoint` has no settings page to open, the program says why in a message: the note above, or `There are no settings to change for this touch pad.` or `There are no settings to change for this TrackPoint.`.

### 14.11 Window titles

Every program window title is "RDC WinHID <program> <version>", with the version from `src/include/rdchver.h`, its only copy (`scripts/check_names.py` refuses a second one). The calibration window and its messages are titled RDC WinHID Calibration. The RDCHCF32 and RDCHCFN window and messages are titled RDC WinHID Settings, and the RDCHMON status window and About text name RDC WinHID Monitor. The tray tooltip keeps `Keyboards and Pointing Devices (RDC)`, which describes the devices and leaves room for the device line on 64-character shells. The notice of a quick save, a balloon or the program's own at the tray corner, is titled RDC WinHID. Every other window and box of these programs follows the same form: the Driver log window is RDC WinHID Driver log, and the About box is titled RDC WinHID Monitor, each with the version.
