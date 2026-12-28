# SPDX-License-Identifier: GPL-2.0-or-later
"""I2C gesture playback frames and guest probe checks."""

import re


def frame(*points):
    """Convert gestures.txt coordinates to the model's 12-bit range."""
    return ';'.join(f'{i}:1:{round(x * 4095 / 32767)}:{round(y * 4095 / 32767)}'
                    for i, (x, y) in enumerate(points, 1))


def motion(start, end, count=12):
    steps = []
    for i in range(1, count + 1):
        points = [(x + (a - x) * i / count, y + (b - y) * i / count)
                  for (x, y), (a, b) in zip(start, end)]
        steps.extend((0.03, frame(*points)))
    return steps


TAP = (12000, 14000)
GESTURES = {
    'tap': [frame(TAP), 0.07, ''],
    'double-tap': [frame(TAP), 0.07, '', 0.13, frame((12500, 13900)), 0.07, ''],
    'drag': [frame((9000, 10000)), 0.07, *motion([(9000, 10000)], [(21000, 18000)]), 0.05, ''],
    'press-and-hold': [frame((14000, 14000)), 1.1, ''],
    'two-finger-tap': [frame((11000, 15000), (17000, 15000)), 0.09, ''],
    'two-finger-scroll-down': [frame((11000, 9000), (17000, 9000)), 0.06,
        *motion([(11000, 9000), (17000, 9000)], [(11000, 21000), (17000, 21000)]), 0.05, ''],
    'two-finger-scroll-up': [frame((11000, 21000), (17000, 21000)), 0.06,
        *motion([(11000, 21000), (17000, 21000)], [(11000, 9000), (17000, 9000)]), 0.05, ''],
    'pinch-in': [frame((9000, 16000), (23000, 16000)), 0.06,
        *motion([(9000, 16000), (23000, 16000)], [(13000, 16000), (19000, 16000)], 10), 0.05, ''],
    'pinch-out': [frame((13000, 16000), (19000, 16000)), 0.06,
        *motion([(13000, 16000), (19000, 16000)], [(9000, 16000), (23000, 16000)], 10), 0.05, ''],
    'three-finger-tap': [frame((10000, 14000), (15000, 14000), (20000, 14000)), 0.09, ''],
}

EVENT = re.compile(r'^(\d+) (WM_[A-Z]+) (\S+)(?: (-?\d+))?\s*$')
PROBE_END = re.compile(r'^end (\d+)\s*$', re.MULTILINE)
CTRL = {'VK_CONTROL', '0x11', '17'}
MK_CONTROL = 0x0008


def gesture_matches(name, events, size):
    def near_tap(row):
        if not size or len(row) != 3:
            return False
        return all(abs(int(pixel) - target * (extent - 1) / 32767) <= max(12, extent * 0.08)
                   for pixel, target, extent in zip(row[1:], TAP, size))

    if name in ('tap', 'double-tap', 'drag', 'press-and-hold', 'two-finger-tap', 'three-finger-tap'):
        button = {'press-and-hold': 'R', 'two-finger-tap': 'R', 'three-finger-tap': 'M'}.get(name, 'L')
        down, up = f'WM_{button}BUTTONDOWN', f'WM_{button}BUTTONUP'
        buttons = [(i, row) for i, row in enumerate(events) if 'BUTTON' in row[0]]
        expected = [down, up] * (2 if name == 'double-tap' else 1)
        if [row[0] for _, row in buttons] != expected:
            return False
        if name in ('tap', 'double-tap'):
            return all(near_tap(row) for _, row in buttons)
        if name == 'drag':
            return any(row[0] == 'WM_MOUSEMOVE' for row in events[buttons[0][0] + 1:buttons[1][0]])
        return True

    sign = 1 if name in ('two-finger-scroll-down', 'pinch-out') else -1
    deltas = [(i, int(row[1])) for i, row in enumerate(events) if row[0] == 'WM_MOUSEWHEEL'
              and re.fullmatch(r'-?\d+', row[1])]
    wheels = [i for i, delta in deltas if delta * sign > 0]
    if any(delta * sign < 0 for _, delta in deltas):
        return False
    if not name.startswith('pinch-'):
        return bool(wheels)
    if any(len(row) == 3 and not (int(row[2]) & MK_CONTROL) for row in events
           if row[0] in ('WM_MOUSEWHEEL', 'WM_MOUSEHWHEEL')):
        return False
    return any(any(row[0] == 'WM_KEYDOWN' and row[1] in CTRL for row in events[:i])
               and any(row[0] == 'WM_KEYUP' and row[1] in CTRL for row in events[i + 1:])
               for i in wheels)


BURST_GAP_MS = 3000
STARTUP_MOVE_MS = 1000
ORDERED_WINDOW_SLACK_MS = 3000


def check_gestures(events_log, probe):
    """Check ordered guest bursts against the host playback windows."""
    records = list(probe.get('played', []))
    ended = PROBE_END.search(events_log)
    events = []
    for line in events_log.splitlines():
        match = EVENT.fullmatch(line)
        if match:
            tick, *row = match.groups()
            events.append((int(tick), [part for part in row if part is not None]))
    # All gesture boots leave several seconds for the probe to open.
    if events and events[0][0] < STARTUP_MOVE_MS and events[0][1][0] == 'WM_MOUSEMOVE':
        events.pop(0)

    bursts = []
    for tick, row in events:
        # A pinch's Ctrl release arrives about 1.9 seconds after Ctrl down.
        if not bursts or tick - bursts[-1][-1][0] > BURST_GAP_MS:
            bursts.append([])
        bursts[-1].append((tick, row))

    # Align the clocks at the first burst. Use the same windows to
    # recover events when the number of bursts differs from playback.
    ordered = len(bursts) == len(records)
    offset = bursts[0][0][0] - records[0]['start_ms'] if bursts and records else 0
    checks = {}
    for name in GESTURES:
        index = next((i for i, record in enumerate(records) if record['name'] == name), None)
        if index is None or not records[index].get('end_ms') or not ended:
            checks[name] = {'status': 'FAIL', 'reason': 'missing playback or probe footer', 'events': []}
            continue
        start, end = records[index]['start_ms'], records[index]['end_ms']
        lo = start - BURST_GAP_MS
        hi = end + BURST_GAP_MS
        if index and records[index - 1].get('end_ms'):
            lo = max(lo, (records[index - 1]['end_ms'] + start) / 2)
        if index + 1 < len(records):
            hi = min(hi, (end + records[index + 1]['start_ms']) / 2)
        if ordered:
            burst = bursts[index]
            first = burst[0][0] - offset
            # The host playback clock can drift several seconds over a run.
            if not lo - ORDERED_WINDOW_SLACK_MS <= first < hi + ORDERED_WINDOW_SLACK_MS:
                checks[name] = {'status': 'FAIL', 'reason': 'burst outside playback window',
                                'events': [row for _, row in burst]}
                continue
            rows = [row for _, row in burst]
        else:
            rows = [row for tick, row in events if lo <= tick - offset < hi]
        status = 'PASS' if gesture_matches(name, rows, probe.get('size')) else 'FAIL'
        checks[name] = {'status': status, 'events': rows}
    return checks
