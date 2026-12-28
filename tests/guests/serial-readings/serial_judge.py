# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the two NT boots from their saved guest and playback records."""

import re

PHASES = ('tap', 'drag')
POWEROFF_SECONDS = 60
# Seconds from the power-off marker to the end of Windows shutdown. NT 3.x
# runs on a 486 or Pentium under TCG and is given a wider first bound.
POWEROFF_LIMITS = {'nt4': POWEROFF_SECONDS, 'nt31': 120, 'nt35': 120, 'nt351': 120}
EVENT = re.compile(r'(WM_[A-Z]+) (-?\d+) (-?\d+)')


def windows(log):
    found = {}
    for name in PHASES:
        pattern = rf'^begin {name} (\d+) (\d+)\n(.*?)^end {name} (\d+) (\d+)$'
        matches = re.findall(pattern, log, re.M | re.S)
        if len(matches) == 1:
            x, y, body, end_x, end_y = matches[0]
            events = [(kind, int(px), int(py)) for kind, px, py in EVENT.findall(body)]
            found[name] = ((int(x), int(y)), (int(end_x), int(end_y)), events)
    return found


def owns_port(log, kind):
    owned = re.findall(rf'^map {kind} \\Device\\({kind}\d+) '
                       r'.*\\Services\\RDCTSER$', log, re.M | re.I)
    devices = re.findall(r'^device (\S+)$', log, re.M | re.I)
    return len(owned) == 1 and owned[0].casefold() in {name.casefold() for name in devices}


def serial_ports(log):
    """({SERIALCOMM value name: port}, {port: link target}) as stored."""
    comm = dict(re.findall(r'^serialcomm type=1 size=\d+ \[(.*)\] \[(.*)\]$', log, re.M))
    links = dict(re.findall(r'^link (COM\d+) \[(.*)\]$', log, re.M))
    return comm, links


def full_name(name):
    """SERIALCOMM may name a device with or without \\Device."""
    return (name if name.startswith('\\') else '\\Device\\' + name).casefold()


def near(point, target, size):
    return all(abs(pixel - coord * (extent - 1) / 4095) <= max(8, extent * 0.04)
               for pixel, coord, extent in zip(point, target, size))


def clean_poweroff(log, boot, observation, system='nt4'):
    if not isinstance(observation, dict):
        return False
    outcome = observation.get('outcome')
    if outcome == 'exited':
        code = observation.get('exit_code')
        if type(code) is not int or code != 0:
            return False
    elif outcome != 'safe-screen' or 'exit_code' in observation:
        return False
    elapsed = observation.get('elapsed_seconds')
    if type(elapsed) not in (int, float) or not 0 <= elapsed <= POWEROFF_LIMITS[system]:
        return False
    final = {'control': ('final-service-error 1060', 'probe-end', 'E0 SERIAL INSTALLED'),
             'reading': ('final-service 1 4', 'probe-end')}[boot]
    lines = log.splitlines()
    markers = (*final, 'E0 SERIAL POWEROFF')
    if 'E0 SERIAL FAILED' in lines or any(lines.count(line) != 1 for line in markers):
        return False
    positions = [lines.index(line) for line in markers]
    drag_end = next((i for i, line in enumerate(lines) if line.startswith('end drag ')), -1)
    return drag_end >= 0 and drag_end < positions[0] and positions == sorted(positions)


def judge(control, reading, played, poweroff=None, *, system='nt4'):
    if system not in POWEROFF_LIMITS:
        raise ValueError(f'unknown system {system!r}')
    if not isinstance(poweroff, dict):
        poweroff = {}
    checks = {}
    logs = {'control': control, 'reading': reading}
    parsed = {}
    for boot, log in logs.items():
        parsed[boot] = windows(log)
        checks[boot + '-complete'] = (
            tuple(played.get(boot, ())) == PHASES
            and tuple(parsed[boot]) == PHASES
            and all(line in log.splitlines() for line in
                    ('devices-end', 'probe-end', 'E0 SERIAL POWEROFF')))
    checks['clean-poweroff'] = all(checks[boot + '-complete'] and
                                   clean_poweroff(log, boot, poweroff.get(boot), system)
                                   for boot, log in logs.items())
    checks['control-no-driver'] = ('service-error 1060' in control.splitlines()
                                   and not re.search(r'^map .*\\Services\\RDCTSER$', control, re.M | re.I))
    checks['control-no-input'] = len(parsed['control']) == len(PHASES) and all(
        start == end and not events for start, end, events in parsed['control'].values())
    checks['driver-running'] = 'service 1 4' in reading.splitlines()
    checks['pointer-port'] = owns_port(reading, 'PointerPort')
    checks['keyboard-port'] = owns_port(reading, 'KeyboardPort')
    classes = re.findall(r'^map PointerClass (\\Device\\PointerClass\d+) (.+)$', reading, re.M | re.I)
    checks['pointer-class-map'] = (
        [(name.casefold(), value.casefold().rsplit('\\', 1)[-1]) for name, value in classes]
        == [(r'\device\pointerclass0', 'mouclass')]
        and 'device pointerclass0' in reading.lower().splitlines())
    for boot, log in logs.items():
        # serial.sys runs on both boots, and only RDCTSER may hold COM1.
        lines = log.splitlines()
        comm, links = serial_ports(log)
        checks[boot + '-serial-ports'] = (
            'serial-service 1 4' in lines and 'serialcomm-status 259' in lines
            and len([name for name, port in comm.items() if port == 'COM1'
                     and full_name(name) == links.get('COM1', '').casefold()]) == 1
            and list(comm.values()).count('COM1') == 1)
    opened = {boot: [line for line in log.splitlines() if line.startswith('com1-open')]
              for boot, log in logs.items()}
    checks['port-owner'] = opened == {'control': ['com1-open ok'], 'reading': ['com1-open error 5']}
    screen = re.search(r'^screen ([1-9]\d*) ([1-9]\d*)$', reading, re.M)
    for phase, target in (('tap', (1500, 1700)), ('drag', (2800, 2500))):
        checks[phase] = False
        if not screen or phase not in parsed['reading']:
            continue
        size = tuple(map(int, screen.groups()))
        start, end, events = parsed['reading'][phase]
        buttons = [(i, kind, (x, y)) for i, (kind, x, y) in enumerate(events) if 'BUTTON' in kind]
        if [kind for _, kind, _ in buttons] != ['WM_LBUTTONDOWN', 'WM_LBUTTONUP']:
            continue
        down, up = buttons
        motion = [row for row in events if row[0] == 'WM_MOUSEMOVE']
        if phase == 'tap':
            checks[phase] = bool(motion) and start != end and all(
                near(point, target, size) for point in (end, down[2], up[2]))
        else:
            checks[phase] = (start != end and down[2] != up[2]
                             and near(down[2], (1000, 1100), size)
                             and near(end, target, size) and near(up[2], target, size)
                             and any(kind == 'WM_MOUSEMOVE' and (x, y) != down[2]
                                     for kind, x, y in events[down[0] + 1:up[0]]))
    checks['pointer-class-delivery'] = all(checks[name] for name in (
        'pointer-class-map', 'pointer-port', 'driver-running', 'control-complete',
        'reading-complete', 'control-no-driver', 'control-no-input', 'tap', 'drag'))
    return checks
