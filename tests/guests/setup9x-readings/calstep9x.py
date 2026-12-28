# SPDX-License-Identifier: GPL-2.0-or-later
"""Calibration of a touch screen on Windows 95, 98 and Me: the batch steps, the
host's answers to RDCHCF32 and the judgement, for the serial Setup reading
(run_calser9x.py) and the I2C reading.

The touch panel is shifted and scaled against the screen (panel()), so a finger
lands away from itself until a fit is in place.

Steps of one boot, each a batch line the guest tells the host about:
  tap:NAME    a probe of its own; the host taps once at POINT[NAME]
  cal         RDCHCF32 /CALIBRATE; the host answers it and taps the four targets
  abandon     the same, one target only, then nothing
  reset:NAME  RDCHCF32 /RESET, with the text of its box
  store:NAME  the export of the calibration key

What a PASS claims, per check of judge():
  tap         the probe's log is whole; 'at': exactly one left button down and
              one up, both within 14 px (straight line) of the finger; 'off':
              the same, within 14 px of where the shifted panel puts the finger,
              which is 30 px or more from the finger; 'none': no button event
              and no pointer move. That reports reached the guest in a
              'none' probe is not read by itself: a later calibration over the
              same port, in that boot or the next, is what shows the feed.
              'first' (the first touch after a start, controller on auto, which
              the driver may use up to tell the controller): as 'at', or no
              button event and no move; the detail names which. The taps after
              it are 'at'.
  cal         each target was touched once and that touch moved the calibration
              on (first touch taken); the program ended 0, a red patch appeared in the four corners, one
              at a time, and the exported key holds one TouchCalData value.
  abandon     the second target appeared after the first tap; left alone, the
              calibration window was gone before any key was sent; the
              program ended with a failure, and the key, which holds a fit, is
              byte for byte what it was before.
  reset       with another pointer there, a serial screen's Reset, asked before
              any touch of this start, shows STREAM, takes the touches made
              after its OK, ends 0 and leaves a changed key without that fit;
              the taps after it (none) are no pointer, also after a restart.
  again       after the second calibration the key holds TouchCalData.
Not claimed: that the driver's binding is gone after the removal (Setup's own
evidence only, run_serial9x.py).
"""
import json
import re
import socket
import struct
import time

TAP_LIMIT = 14
AWAY = 30
STREAM = 'Touch and move on the screen to check the serial stream.'
# The finger's places: none of them is a target's.
POINT = {'far': (0.78, 0.22), 'left': (0.30, 0.65), 'mid': (0.55, 0.45)}
INSET = (8192 / 65535, 57343 / 65535)
CORNERS = [(INSET[i & 1], INSET[i >> 1]) for i in range(4)]
KEY = r'HKEY_LOCAL_MACHINE\Software\RDC\WinHid\Calibration'


def panel(fx, fy):
    """What the misaligned panel reports, as fractions of its range."""
    return 0.07 + 0.83 * fx, 0.11 + 0.79 * fy


def base_name(name):
    return name.rstrip('0123456789')


def packet(fx, fy, down):
    """An Elo ten-byte report of a finger at (fx, fy)."""
    px, py = panel(fx, fy)
    report = struct.pack('<2sBHHH', b'UT', 1 if down else 4, round(px * 4095), round(py * 4095), 0x80)
    return report + bytes([(0xaa + sum(report)) & 255])


class Serial:
    """The controller on COM2. close() after each use: the next QEMU listens anew."""

    def __init__(self, port):
        self.port, self.sock = port, None

    def send(self, data):
        if self.sock is None:
            self.sock = socket.create_connection(('127.0.0.1', self.port), timeout=10)
        self.sock.sendall(data)

    def touch(self, finger, frames=14):
        # The program takes no down before an up, and holds a target for
        # TouchCalHold (400 ms as shipped) of downs.
        self.send(packet(*finger, False))
        time.sleep(0.2)
        for _ in range(frames):
            self.send(packet(*finger, True))
            time.sleep(0.1)
        self.send(packet(*finger, False))
        time.sleep(0.5)

    def stroke(self, seconds=5):
        """A finger drawing, for the stream check."""
        until, i = time.monotonic() + seconds, 0
        while time.monotonic() < until:
            self.send(packet(0.3 + (i % 20) * 0.02, 0.4 + (i % 10) * 0.02, True))
            i += 1
            time.sleep(0.1)
        self.send(packet(0.5, 0.5, False))

    def close(self):
        if self.sock:
            self.sock.close()
            self.sock = None


class I2c:
    """The i2c-hid touch screen model: an absolute position, the left button the finger."""

    def __init__(self, send):
        self.send_events = send         # send(list of QMP input events)

    def touch(self, finger, frames=4):
        at = [{'type': 'abs', 'data': {'axis': axis, 'value': round(v * 32767)}}
              for axis, v in zip('xy', panel(*finger))]
        up = [{'type': 'btn', 'data': {'button': 'left', 'down': False}}]
        self.send_events(at + up)           # the program takes no down before an up
        time.sleep(0.2)
        self.send_events(at + [{'type': 'btn', 'data': {'button': 'left', 'down': True}}])
        for _ in range(frames):
            time.sleep(0.15)
            self.send_events(at)
        self.send_events([{'type': 'btn', 'data': {'button': 'left', 'down': False}}])
        time.sleep(0.6)

    def stroke(self, seconds=0):
        pass                            # an I2C screen has no stream check

    def close(self):
        pass


def lines(step):
    """The batch lines of one step (%RS% and %XC% as the callers' batches set them)."""
    kind, _, name = step.partition(':')
    if kind == 'tap':
        log = rf'C:\E0\{name}.LOG'
        out = [rf'if exist C:\E0\PROBE.{ext} del C:\E0\PROBE.{ext}' for ext in ('RDY', 'BEG', 'END')]
        # An old log that stays would be read as this probe's.
        out += [f'if exist {log} del {log}', f'if exist {log} goto fail', rf'start %RS% probe {log} 0',
                r'%RS% probe-wait C:\E0\PROBE.RDY',
                'if errorlevel 1 goto fail', f'echo E0 WANT tap-{name}>COM1',
                r'%RS% probe-wait C:\E0\PROBE.BEG', 'if errorlevel 1 goto fail',
                f'echo E0 PROBE-BEGIN {name}>COM1', r'%RS% probe-wait C:\E0\PROBE.END',
                'if errorlevel 1 goto fail', f'call %XC%:\\E0SEND.BAT {name} {log}']
        return out
    if kind == 'store':
        return [r'if exist C:\E0\CAL.REG del C:\E0\CAL.REG', rf'start /w regedit /e C:\E0\CAL.REG "{KEY}"',
                '%RS% delay 1500', f'call %XC%:\\E0SEND.BAT {name} C:\\E0\\CAL.REG']
    if kind == 'reset':
        box, end = rf'C:\E0\{name}.BOX', rf'C:\E0\{name}.END'
        return [f'if exist {box} del {box}', f'if exist {end} del {end}', f'if exist {box} goto fail',
                f'start %RS% box-watch {box} {end}', f'echo E0 WANT reset-{name}>COM1',
                r'start /w C:\RDCHID\RDCHCF32.EXE /reset', f'if errorlevel 1 goto {name}bad',
                f'echo E0 EXIT {name} =0 >COM1', f'goto {name}end', f':{name}bad',
                f'echo E0 EXIT {name} =1 >COM1', f':{name}end', f'echo end>{end}', '%RS% delay 1500',
                f'call %XC%:\\E0SEND.BAT {name} {box}']
    return [f'echo E0 WANT {kind}>COM1', r'start /w C:\RDCHID\RDCHCF32.EXE /calibrate',
            'if errorlevel 1 goto ' + kind + 'bad', f'echo E0 EXIT {kind} =0 >COM1', f'goto {kind}end',
            f':{kind}bad', f'echo E0 EXIT {kind} =1 >COM1', f':{kind}end']


def white(image):
    """The calibration window fills the screen with white."""
    seen = [image.px(x, y) for y in range(4, image.h, 16) for x in range(4, image.w, 16)]
    return sum(min(p) > 200 for p in seen) > 0.85 * len(seen)


def target(image):
    """Which corner holds a red target; None for none, -1 for more than one."""
    hits = []
    for n, (fx, fy) in enumerate(CORNERS):
        cx, cy = round(fx * (image.w - 1)), round(fy * (image.h - 1))
        red = sum(1 for y in range(cy - 16, cy + 17) for x in range(cx - 16, cx + 17)
                  for r, g, b in [image.px(x, y)] if r > 100 and g < 70 and b < 70)
        if red > 20:
            hits.append(n)
    return None if not hits else hits[0] if len(hits) == 1 else -1


def closed(image):
    """The calibration window, white up to the screen's edges, is gone: no
    target, and nothing white where the targets stand."""
    return target(image) is None and not any(
        min(image.px(round(fx * (image.w - 1)), round(fy * (image.h - 1)))) > 200 for fx, fy in CORNERS)


class Host:
    """The answers to a guest's steps. reading: the rig (shot, qmp, layout,
    played, note); q: its QEMU helpers; feed: Serial or I2c."""

    def __init__(self, reading, q, feed, log, tag):
        self.reading, self.q, self.feed, self.log, self.tag = reading, q, feed, log, tag

    def key(self, chord, wait=1.0):
        self.q.send_chord(self.reading.qmp, chord, self.reading.layout)
        time.sleep(wait)

    def shot(self, name):
        image = self.reading.shot(name)
        if image is None:
            raise RuntimeError(f'{name}: no picture')
        return image

    def said(self, line):
        return any(row.startswith(line) for row in self.q.serial_lines(self.log))

    def tap(self, name):
        self.key('f7')
        deadline = time.monotonic() + 120
        while not self.said(f'E0 PROBE-BEGIN {name}'):
            if time.monotonic() >= deadline:
                raise RuntimeError(f'{name}: the probe did not begin')
            time.sleep(0.25)
        time.sleep(2)
        image = self.shot(f'tap-{name}')
        # Shorter than press-and-hold (900 ms as shipped), which right-clicks.
        self.feed.touch(POINT[base_name(name)], frames=4)
        time.sleep(3)
        self.key('f8')
        self.reading.played[name] = [image.w, image.h]
        self.feed.close()

    def calibrate(self, name, abandon=False):
        """Answer what stands before the targets (the stream check's box, the
        window that asks for Enter), tap the targets, accept."""
        shot = f'{self.tag}-{name}'     # pictures of a later boot do not write over these
        time.sleep(20)
        seen, found, taken = [], None, []
        for turn in range(12):
            image = self.shot(f'{shot}-open{turn}')
            found = target(image)
            if found is not None:
                break
            if self.said(f'E0 EXIT {name} '):
                return
            if white(image):
                # On Me a window started by a background batch can come up
                # without the keyboard: a click on it gives it that, as a
                # person's click would. Named in the output.
                if turn >= 4 and image.w:
                    print(f'{self.tag} {name}: Enter not taken, clicked the window (turn {turn})', flush=True)
                    for down in (True, False):
                        self.q.qmp(self.reading.qmp, 'input-send-event', {'events': [
                            {'type': 'btn', 'data': {'button': 'left', 'down': down}}]})
                        time.sleep(0.3)
                self.key('ret', 5)
            else:
                self.key('ret', 0.3)     # the box; the check counts from here
                self.feed.stroke()
                time.sleep(8)
        while found is not None and len(seen) < 6:
            seen.append(found)
            self.reading.played[f'{self.tag}-{name}-targets'] = list(seen)
            if found < 0 or (abandon and len(seen) == 2):
                break
            self.feed.touch(CORNERS[found])
            until, last = time.monotonic() + 30, found
            while time.monotonic() < until:
                time.sleep(2)
                image = self.shot(f'{shot}-after{len(seen)}')
                found = target(image)
                # A picture between two targets shows none: wait for the next.
                if found != last and (found is not None or len(seen) == 4):
                    break
            if found == last:
                break
            # The first touch of this target moved the calibration on.
            taken.append(last)
            self.reading.played[f'{self.tag}-{name}-taken'] = list(taken)
            print(f'{self.tag} {name}: target {len(seen)} taken by its one touch', flush=True)
        if abandon:
            time.sleep(200)               # past the target and capture limits
            # No target now: the program stopped the capture itself, no key sent.
            image = self.shot(f'{shot}-left-alone')
            self.reading.played[f'{self.tag}-{name}-left'] = closed(image)
        else:
            time.sleep(5)
            self.shot(f'{shot}-preview')
            self.key('a', 15)
        self.finish(name, 'ret')
        self.feed.close()

    def finish(self, name, chord):
        """Close what is left until the batch says how the program ended."""
        for turn in range(12):
            if self.said(f'E0 EXIT {name} '):
                return
            self.shot(f'{self.tag}-{name}-end{turn}')
            self.key(chord, 8)

    def reset(self, name):
        """OK on the stream check's box, then the touches it waits for."""
        time.sleep(20)
        self.shot(f'{self.tag}-{name}-open')
        self.key('ret', 1)
        self.shot(f'{self.tag}-{name}-waiting')
        self.feed.stroke(3)
        time.sleep(3)
        self.finish(name, 'ret')
        self.feed.close()

    def want(self, what):
        """One 'E0 WANT what' line. True when it was one of these."""
        if what.startswith('tap-'):
            self.tap(what[4:])
        elif what in ('cal', 'abandon'):
            self.calibrate(what, abandon=what == 'abandon')
        elif what.startswith('reset-'):
            self.reset(what[6:])
        else:
            return False
        return True


def events(text):
    """(message, x, y) rows the probe wrote between F7 and its end; None when the log is not whole."""
    rows, marks = [], []
    for line in (text or '').splitlines():
        line = line.strip()
        if not line:
            continue
        mark = re.fullmatch(r'(inject-begin|inject-end|end) [0-9]+', line)
        match = re.fullmatch(r'[0-9]+ (?:(WM_[LRMX]BUTTON[A-Z]+|WM_MOUSEMOVE) (-?[0-9]+) (-?[0-9]+)'
                             r'|WM_KEY(?:DOWN|UP) [0-9]+|WM_VSCROLL [0-9]+|WM_MOUSEWHEEL -?[0-9]+ [0-9]+)', line)
        if mark:
            marks.append(mark[1])
        elif not match:
            return None                 # a cut or unknown record
        elif match[1] and marks:
            rows.append((match[1], int(match[2]), int(match[3])))
    return rows if marks == ['inject-begin', 'inject-end', 'end'] and line.startswith('end ') else None


def tap_ok(text, size, finger, how):
    rows = events(text)
    if rows is None or not size:
        return False, f'no whole probe log: {(text or "")[-200:]}'
    buttons = [(msg, x, y) for msg, x, y in rows if 'BUTTON' in msg]
    if how == 'first':
        if not buttons and not any(msg == 'WM_MOUSEMOVE' for msg, _, _ in rows):
            return True, 'used up: no event'
        how = 'at'
    if how == 'none':
        # The probe leaves out a move to where the pointer already is.
        moved = [(x, y) for msg, x, y in rows if msg == 'WM_MOUSEMOVE']
        return not buttons and not moved, f'buttons {buttons[:6]}, moves {moved[:6]}'
    if [msg for msg, _, _ in buttons] != ['WM_LBUTTONDOWN', 'WM_LBUTTONUP']:
        return False, f'not one tap: {buttons[:6]}'

    def distance(at, x, y):
        return ((x - at[0] * (size[0] - 1)) ** 2 + (y - at[1] * (size[1] - 1)) ** 2) ** 0.5

    want = finger if how == 'at' else panel(*finger)
    ok = all(distance(want, x, y) <= TAP_LIMIT and (how == 'at' or distance(finger, x, y) >= AWAY)
             for _, x, y in buttons)
    return ok, '; '.join(f'{msg} {x},{y}, {round(distance(finger, x, y))} px from the finger, '
                         f'{round(distance(want, x, y))} from the expected' for msg, x, y in buttons)


def fit(text):
    """The export holds one saved fit."""
    return len(re.findall(r'(?m)^"TouchCalData"=hex:', text or '')) == 1


def judge(boot, played, steps, check, prefix):
    """The checks of one boot's steps; steps: [(step, how)], boot: its Capture."""
    stores = {}
    for step, how in steps:
        kind, _, name = step.partition(':')
        if kind == 'tap':
            ok, detail = tap_ok(boot.block(name), played.get(name), POINT[base_name(name)], how)
            check(f'{prefix}.{name}', ok, detail)
            if how == 'first':
                print(f'{prefix} {name}, first touch after a start: {detail}', flush=True)
        elif kind == 'store':
            stores[name] = (boot.block(name), boot.missing(name))
        elif kind == 'cal':
            seen = played.get(f'{prefix}-cal-targets')
            check(f'{prefix}.cal.targets', seen == [0, 1, 2, 3], seen)
            taken = played.get(f'{prefix}-cal-taken')
            check(f'{prefix}.cal.first-touch', taken == [0, 1, 2, 3], f'one touch per target; taken {taken} of {seen}')
            check(f'{prefix}.cal.ended', boot.exit('cal') == 0, boot.exit('cal'))
        elif kind == 'abandon':
            seen = played.get(f'{prefix}-abandon-targets')
            check(f'{prefix}.abandon.targets', seen == [0, 1], seen)
            check(f'{prefix}.abandon.ended', boot.exit('abandon') == 1, boot.exit('abandon'))
            left = played.get(f'{prefix}-abandon-left')
            check(f'{prefix}.abandon.stopped', left is True, left)
        else:
            said = [line.strip() for line in (boot.block(name) or '').splitlines() if line.strip()]
            check(f'{prefix}.reset.{name}', boot.exit(name) == 0 and said == [STREAM],
                  f'ended {boot.exit(name)}, said {said}')
    if 'stored' in stores:
        check(f'{prefix}.stored', fit(stores['stored'][0]), json.dumps(stores['stored'])[:300])
    if 'held' in stores:
        check(f'{prefix}.unchanged', fit(stores['held'][0]) and stores['held'] == stores.get('after'),
              json.dumps([stores['held'], stores.get('after')])[:400])
    if 'full' in stores:
        full, left = stores['full'], stores.get('cleared', (None, False))
        check(f'{prefix}.reset.key', fit(full[0]) and left[0] is not None and left[0] != full[0],
              json.dumps([full, left])[:400])
    if 'again' in stores:
        check(f'{prefix}.stored', fit(stores['again'][0]), json.dumps(stores['again'])[:300])
