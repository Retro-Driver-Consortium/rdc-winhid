# SPDX-License-Identifier: GPL-2.0-or-later
"""The checks of the hosted NT touch reading (README.md), over evidence.json.

judge(evidence) -> [(name, ok, detail)]. Each name is the one test_judge.py's
planted faults must fail."""
import hashlib
import json
import re

DRIVERS = 'SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers'
HOST = 'SYSTEM\\CurrentControlSet\\Services\\WDMHOST'
SERVICES = 'SYSTEM\\CurrentControlSet\\Services'
TOUCH_KEY = DRIVERS + '\\RDCTOUCH'
DEVICE_ID = 'USB\\VID_1209&PID_0005'
SERVICE_RUNNING = 4
# src/include/rdchctl.h, rdchdiag.h and src/core/status/rdchstat.h
VERSION = 0x100
CAPS_NEEDED = 0x80000000 | 0x10 | 0x200000   # VALID, USB_TOUCH, STATUS
DRIVER_TOUCH = 7
ST_WITHHELD = 4
KIND_SCREEN = 2
# Device coordinates 0 to 32767 (qemu-models/hw/usb/dev-mtouch.c). Translate
# mode maps the device range onto the whole screen.
TOUCHES = {
    'tap': dict(points=[(8192, 8192)], script='u 1; s; w 250; d 1 8192 8192; s; w 150; u 1; s'),
    'drag': dict(points=[(6000, 20000), (26000, 12000)],
                 script='u 1; s; w 250; d 1 6000 20000; s; w 200; l 1 26000 12000 16 60; w 200; u 1; s'),
    'tap2': dict(points=[(24576, 24576)], script='u 1; s; w 250; d 1 24576 24576; s; w 150; u 1; s'),
}
SETUP_OK = (0, 3)
IMAGE_PATH = '\\SystemRoot\\System32\\drivers\\RDCTOUCH.SYS'
# The binding stage.py makes from touch-ids.txt and RDC_95Params at this
# checkout. test_judge.py prints the new digest when either file changes.
BINDING_SHA256 = '95c9aadf4d8314912c42917756ccd88ab9f882608d2599a3e8c37805d73eb16b'
# The host's actions of the reading boot, in the order the probe asks.
SEQUENCE = [('touch', 'tap'), ('touch', 'drag'), ('unplug', 'mt1'), ('replug', 'mt2 on port 1'), ('touch', 'tap2')]
# WDMHOST's Start and Group for each host order (run_legs.py, ORDER_NOTES).
HOST_START = {'rig-group': ('1', 'Pointer Port'), 'hostctl-boot': ('1', None), 'as-installed': ('3', None)}
GROUP_ORDER = 'SYSTEM\\CurrentControlSet\\Control\\ServiceGroupOrder'
# The medium's folder of each released kit, its list of digests and that
# list's own SHA-256: rdc-winwdm 1.6 and rdc-usb-windows 0.2.0.0.
KITS = {
    'WWDM': ('SHA256SUMS', '82f9574771687dbfafbefa194ef77515377dfe4ba0b837f1c343c777a0e5d864'),
    'USB': ('SHA256.TXT', '053c655d37116d7e0266acb8eb9ada65a17c86513c157787e130c500c3df7596'),
}


def kit_rows(text):
    """name -> sha256 of a 'digest  name' list (either line end)."""
    rows = {}
    for line in text.splitlines():
        if not line.strip():
            continue
        m = re.fullmatch(r'([0-9a-f]{64}) [ *](\S.*)', line.strip())
        if not m or m.group(2) in rows:
            raise ValueError(f'bad or repeated line: {line!r}')
        rows[m.group(2)] = m.group(1)
    return rows


def kit_problem(ev, kits=None):
    """Why the medium the guest was given is not the released kits, or ''."""
    medium, lists = ev.get('medium', {}), ev.get('kit_lists', {})
    for folder, (listing, pin) in (kits or KITS).items():
        name = f'{folder}/{listing}'
        text = lists.get(name)
        if not isinstance(text, str) or hashlib.sha256(text.encode('latin-1')).hexdigest() != pin:
            return f'{name} is not the released list'
        try:
            rows = kit_rows(text)
        except ValueError as error:
            return f'{name}: {error}'
        want = {f'{folder}/{n}': d for n, d in rows.items()}
        want[name] = pin
        have = {n: d for n, d in medium.items() if n.startswith(folder + '/')}
        wrong = sorted(n for n in set(want) | set(have) if want.get(n) != have.get(n))
        if wrong:
            return f'{len(wrong)} file(s) differ from {name}, first {wrong[0]}'
    if not ev.get('touch_sha256') or medium.get('TOUCH/RDCTOUCH.SYS') != ev['touch_sha256']:
        return 'TOUCH/RDCTOUCH.SYS is not the staged image'
    if not ev.get('probe_sha256') or medium.get('HNTPROBE.EXE') != ev['probe_sha256']:
        return 'HNTPROBE.EXE is not the staged probe'
    return ''


def lines_of(boot):
    return boot.get('lines', [])


def find(lines, pattern):
    rx = re.compile(pattern)
    return [m for m in (rx.search(line) for line in lines) if m]


def first(lines, pattern):
    found = find(lines, pattern)
    return found[0] if found else None


def run_exit(lines, label):
    m = first(lines, r'^HNT run ' + re.escape(label) + r' (exit=(\d+)|timeout|create-error)')
    return int(m.group(2)) if m and m.group(2) is not None else None


def section(lines, start, end=None):
    """The lines after the mark 'start', up to the mark 'end'."""
    out, inside = [], False
    for line in lines:
        if line == f'HNT mark {start}':
            inside, out = True, []
            continue
        if end and line == f'HNT mark {end}':
            inside = False
        if inside:
            out.append(line)
    return out


def unescape(text):
    """The probe writes a backslash and every unprintable byte of a value as \\xNN."""
    return re.sub(r'\\x([0-9A-F]{2})', lambda m: chr(int(m.group(1), 16)), text)


def registry(lines):
    """{key path (upper case): {'present': bool, 'values': {name: (type, text)}}}"""
    keys = {}
    for line in lines:
        m = re.match(r'^HNT reg (.+?) (absent -?\d+|key)$', line)
        if m:
            keys[m.group(1).upper()] = {'present': m.group(2) == 'key', 'values': {}}
            continue
        m = re.match(r'^HNT reg (.+?)\|(.*?) (sz|expand|multi|dword|binary|other) ?(.*)$', line)
        if m and m.group(1).upper() in keys:
            keys[m.group(1).upper()]['values'][m.group(2)] = (m.group(3), unescape(m.group(4)))
    return keys


def control_reading(lines, label):
    """The ctl lines of one label: open, version, status header and rows."""
    out = {'open': False, 'rows': []}
    for line in lines:
        if not line.startswith(f'HNT ctl {label} '):
            continue
        rest = line[len(f'HNT ctl {label} '):]
        if rest == 'open ok':
            out['open'] = True
        fields = dict(re.findall(r'(\w+)=(\S+)', rest))
        if rest.startswith('version bytes='):
            out['version'] = {k: int(v, 16) if k in ('version', 'caps') else int(v) for k, v in fields.items()}
        elif rest.startswith('status bytes='):
            out['status'] = {k: int(v, 16) if k == 'flags' else int(v) for k, v in fields.items()}
        elif rest.startswith('row '):
            out['rows'].append({k: int(v, 16) if k in ('state', 'reason', 'caps') else int(v)
                                for k, v in fields.items()})
    return out


def started_row(row):
    return row.get('kind') == KIND_SCREEN and (row.get('state', 0) & 0x63) == 3


def touch_events(lines, name):
    events, done = [], None
    for line in lines:
        m = re.match(r'^HNT ev ' + re.escape(name) + r' ([DURM]) (-?\d+) (-?\d+) held=(\d)', line)
        if m:
            events.append((m.group(1), int(m.group(2)), int(m.group(3)), m.group(4) == '1'))
        m = re.match(r'^HNT touch ' + re.escape(name) + r' done (.*)$', line)
        if m:
            done = dict(re.findall(r'(\w+)=(\S+)', m.group(1)))
    screen = None
    before = None
    m = first(lines, r'^HNT touch-wait ' + re.escape(name) + r' cursor=(-?\d+),(-?\d+) screen=(\d+),(\d+)')
    if m:
        before = (int(m.group(1)), int(m.group(2)))
        screen = (int(m.group(3)), int(m.group(4)))
    return events, done, screen, before


def cursor_after(done):
    m = re.fullmatch(r'(-?\d+),(-?\d+)', done.get('cursor', ''))
    return (int(m.group(1)), int(m.group(2))) if m else None


def cursor_moved(before, after, start, end, screen):
    """The probe parks the cursor away from the touch. The touch must take it
    from there to the point where the finger was lifted."""
    return bool(before and after and before != after and not near(*before, start, screen) and
                not near(*before, end, screen) and near(*after, end, screen))


def binding_digest(bind):
    return hashlib.sha256(json.dumps(bind, sort_keys=True).encode('ascii')).hexdigest()


def binding_problem(bind, pin=None):
    """Why this is not the binding WinHID Setup is to write plus the rig's
    test ID, or ''. The keys read back are compared with it separately."""
    ids = bind.get('HardwareIds', [])
    if bind.get('ImagePath') != IMAGE_PATH:
        return 'ImagePath'
    if bind.get('Start') != 3:
        return 'Start is not 3'
    if (len(ids) < 2 or len(set(ids)) != len(ids) or ids[-1] != DEVICE_ID or
            not all(re.fullmatch(r'USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4}', i) for i in ids)):
        return 'HardwareIds'
    params = bind.get('Parameters', {})
    if params.get('TouchNative') != 0 or 'TouchNativeAuto' in params:
        return 'TouchNative is not 0 (translate)'
    if binding_digest(bind) != (pin or BINDING_SHA256):
        return 'not the IDs and defaults of this checkout'
    return ''


def played(boot, name):
    """The runner played this phase's touch once, and the device took it."""
    rows = [a for a in boot.get('actions', []) if a.get('kind') == 'touch' and a.get('detail') == name]
    return len(rows) == 1 and rows[0].get('ok') is True


def mapped(point, screen):
    w, h = screen
    return (point[0] * (w - 1) / 32767, point[1] * (h - 1) / 32767)


def near(x, y, target, screen):
    tol = max(8, 0.03 * screen[0])
    return abs(x - target[0]) <= tol and abs(y - target[1]) <= tol


def check_tap(boot, name):
    events, done, screen, before = touch_events(lines_of(boot), name)
    if not played(boot, name):
        return False, f'{name}: the touch was not played once'
    if not done or not screen:
        return False, f'{name}: no touch reading'
    target = mapped(TOUCHES[name]['points'][0], screen)
    downs = [e for e in events if e[0] == 'D']
    ups = [e for e in events if e[0] == 'U']
    cursor = cursor_after(done)
    ok = (len(downs) == 1 and len(ups) == 1 and near(downs[0][1], downs[0][2], target, screen) and
          near(ups[0][1], ups[0][2], target, screen) and events.index(downs[0]) < events.index(ups[0]) and
          cursor_moved(before, cursor, target, target, screen))
    return ok, (f'{name}: target {target[0]:.0f},{target[1]:.0f}, downs {[(e[1], e[2]) for e in downs]}, '
                f'ups {[(e[1], e[2]) for e in ups]}, cursor {before} to {cursor}')


def check_drag(boot, name='drag'):
    events, done, screen, before = touch_events(lines_of(boot), name)
    if not played(boot, name):
        return False, f'{name}: the touch was not played once'
    if not done or not screen:
        return False, f'{name}: no touch reading'
    start, end = (mapped(p, screen) for p in TOUCHES[name]['points'])
    downs = [i for i, e in enumerate(events) if e[0] == 'D']
    ups = [i for i, e in enumerate(events) if e[0] == 'U']
    if len(downs) != 1 or len(ups) != 1 or downs[0] > ups[0]:
        return False, f'{name}: downs {len(downs)}, ups {len(ups)}'
    d, u = events[downs[0]], events[ups[0]]
    held = [e for e in events[downs[0] + 1:ups[0]] if e[0] == 'M' and e[3]]
    span = abs(end[0] - start[0])
    cursor = cursor_after(done)
    travelled = max((abs(e[1] - start[0]) for e in held), default=0)
    ok = (near(d[1], d[2], start, screen) and near(u[1], u[2], end, screen) and len(held) >= 3 and
          travelled >= span / 2 and cursor_moved(before, cursor, start, end, screen))
    return ok, (f'{name}: down {d[1]},{d[2]} (want {start[0]:.0f},{start[1]:.0f}), up {u[1]},{u[2]} '
                f'(want {end[0]:.0f},{end[1]:.0f}), {len(held)} held moves, {travelled:.0f} of {span:.0f} px, '
                f'cursor {before} to {cursor}')


def assignments(debug):
    """(node number, function driver) of each 1209:0005 child, in log order.
    The host writes 'no function driver' for a node without one."""
    rx = re.compile(r'host: node (\d+) child of \d+: ' + re.escape(DEVICE_ID) + r'\S* \(.*\) instance .* -> (.+?)\s*$',
                    re.IGNORECASE)
    return [(int(m.group(1)), m.group(2).upper()) for m in map(rx.search, debug) if m]


def touch_nodes(debug, service):
    """Node numbers of 1209:0005 children whose function driver is service."""
    return [n for n, owner in assignments(debug) if owner == service.upper()]


def owner_now(debug, service):
    """The node when these lines assign the touch device to service alone and
    the last node assigned was started by service, by no other driver, and
    not removed since; else None."""
    rows = assignments(debug)
    if not rows or any(owner != service.upper() for _, owner in rows):
        return None
    node = rows[-1][0]
    rx = re.compile(r'host: node ' + str(node) + r' (.+) start device -> ([0-9a-f]+)\b', re.IGNORECASE)
    gone = re.compile(r'host: node ' + str(node) + r' (surprise removal|remove) -> ', re.IGNORECASE)
    if any(map(gone.search, debug)):
        return None
    starts = [(m.group(1).upper(), int(m.group(2), 16)) for m in map(rx.search, debug) if m]
    return node if starts and all(s == (service.upper(), 0) for s in starts) else None


def started_nodes(debug, service):
    rx = re.compile(r'host: node (\d+) ' + re.escape(service) + r' start device -> 0\b', re.IGNORECASE)
    return [int(m.group(1)) for m in map(rx.search, debug) if m]


def removed_nodes(debug):
    """Nodes whose removal completed. The surprise removal alone comes first
    and can be left waiting for an open handle."""
    rx = re.compile(r'host: node (\d+) remove -> 0\b')
    return [int(m.group(1)) for m in map(rx.search, debug) if m]


def debug_after(boot, mark):
    """The debug console lines written after the runner's mark (its line count then)."""
    at = boot.get('marks', {}).get(mark)
    return boot.get('debug', [])[at:] if isinstance(at, int) else []


def shutdown_ok(boot):
    s = boot.get('shutdown', {})
    lines = lines_of(boot)
    clean = s.get('outcome') == 'exited' and s.get('exit_code') == 0 or s.get('outcome') == 'halted'
    host = any('host: shutdown:' in line for line in debug_after(boot, 'poweroff'))
    return (clean and host and 'HNT poweroff ok' in lines,
            f'outcome {s.get("outcome")} code {s.get("exit_code")}, host shutdown line {host}')


def value(keys, path, name):
    entry = keys.get(path.upper(), {}).get('values', {}).get(name)
    return entry


def judge(ev, kits=None, pin=None):
    results = []

    def need(name, ok, detail=''):
        results.append((name, bool(ok), detail))

    boots = ev.get('boots', {})
    control = boots.get('control', {})
    reading = boots.get('reading', {})
    cl, rl = lines_of(control), lines_of(reading)
    system = ev.get('system')
    bind = ev.get('binding', {})

    problem = kit_problem(ev, kits)
    need('kit-files', not problem, problem or 'the medium holds both released kits, the staged image and the probe')

    # The control boot: the kits installed, the device on the bus, no RDCTOUCH.
    need('phases-complete', 'HNT end failures=0' in cl and 'HNT end failures=0' in rl,
         'both scripts reached their end with no probe failure')
    ww = run_exit(cl, 'WWSET')
    need('install-winwdm', ww in SETUP_OK and (system == 'nt40' or run_exit(cl, 'HREG') == 0),
         f'WinWDM Setup exit {ww}, host register exit {run_exit(cl, "HREG")}')
    inst = run_exit(cl, 'INST')
    ckeys = registry(section(cl, 'phase control', 'phase stage'))
    usb_keys = all(value(ckeys, f'{DRIVERS}\\{n}', 'ImagePath') for n in ('rdcuxhci', 'rdcuhdu'))
    need('install-usb', inst in SETUP_OK and usb_keys,
         f'RDCUINST exit {inst}, rdcuxhci and rdcuhdu keys {usb_keys}')
    cphase = section(cl, 'phase control', 'phase stage')
    need('control-host-running', f'HNT svc WDMHOST state={SERVICE_RUNNING}' in cphase,
         'WDMHOST running in the control phase')
    cdebug = control.get('debug', [])
    need('control-node-seen', touch_nodes(cdebug, 'rdcuhdu') or
         any(re.search(re.escape(DEVICE_ID), d, re.I) and 'child of' in d for d in cdebug),
         'the 1209:0005 node enumerated in the control boot')
    no_touch_key = (not ckeys.get(TOUCH_KEY.upper(), {}).get('present') and
                    not ckeys.get(f'{SERVICES}\\RDCTOUCH'.upper(), {}).get('present') and
                    f'{TOUCH_KEY.upper()}' in ckeys)
    cctl = control_reading(cl, 'control')
    need('control-no-rdctouch', no_touch_key and not touch_nodes(cdebug, 'RDCTOUCH') and
         not started_nodes(cdebug, 'RDCTOUCH') and not cctl['open'],
         f'no key {no_touch_key}, control device opened {cctl["open"]}')
    need('control-shutdown', *shutdown_ok(control))

    # The binding as WinHID Setup writes it.
    stage = section(cl, 'phase stage')
    want = ev.get('touch_sha256', '')
    copied = [m.group(1) for m in (re.match(r'^HNT file .*\\DRIVERS\\RDCTOUCH\.SYS size=\d+ sha256=([0-9a-f]{64})$', l, re.I)
                                   for l in stage) if m]
    need('staged-image', bool(re.fullmatch('[0-9a-f]{64}', want)) and [c.lower() for c in copied] == [want],
         f'RDCTOUCH.SYS in the guest {copied}, staged {want}')
    skeys = registry(stage)
    ok = (value(skeys, TOUCH_KEY, 'ImagePath') == ('sz', bind.get('ImagePath')) and
          value(skeys, TOUCH_KEY, 'HardwareIds') == ('multi', '|'.join(bind.get('HardwareIds', []))) and
          value(skeys, TOUCH_KEY, 'Start') == ('dword', str(bind.get('Start'))) and
          skeys.get((TOUCH_KEY + '\\Parameters').upper(), {}).get('values') ==
          {k: ('dword', str(v)) for k, v in bind.get('Parameters', {}).items()} and
          not skeys.get(f'{SERVICES}\\RDCTOUCH'.upper(), {'present': True}).get('present'))
    wrong = binding_problem(bind, pin)
    need('binding-keys', ok and not wrong,
         f'the binding itself: {wrong}' if wrong else 'ImagePath, HardwareIds, Start 3 and the Parameters defaults')
    host_vals = registry(rl).get(HOST.upper(), {}).get('values', {})
    want_start, want_group = HOST_START.get(ev.get('host_order'), (None, None))
    got_group = host_vals.get('Group', (None, ''))[1] or None
    kind, listed = value(skeys, GROUP_ORDER, 'List') or ('', '')
    groups = listed.split('|') if kind == 'multi' else []
    places = {g: groups.index(g) for g in ('Pointer Port', 'Pointer Class') if g in groups}
    need('host-start', want_start is not None and host_vals.get('Start') == ('dword', want_start) and
         got_group == want_group and
         (want_group is None or len(places) == 2 and places[want_group] < places['Pointer Class']),
         f'host order {ev.get("host_order")}: WDMHOST Start {host_vals.get("Start")}, Group {got_group}; '
         f'places in ServiceGroupOrder {places}')

    # The reading boot.
    need('reading-host-running', f'HNT svc WDMHOST state={SERVICE_RUNNING}' in rl, 'WDMHOST running')
    rkeys = registry(section(rl, 'phase reading', 'phase replug'))
    hs, hd = value(rkeys, TOUCH_KEY, 'HostStatus'), value(rkeys, TOUCH_KEY, 'HostDevices')
    # The host writes HostDevices once after its start; a USB child that
    # enumerates later is counted by the started-node check below instead.
    need('host-status', hs == ('dword', '0') and bool(hd) and hd[0] == 'dword',
         f'HostStatus {hs}, HostDevices {hd}')
    rdebug = reading.get('debug', [])
    at = reading.get('marks', {}).get('unplug')
    first_debug = rdebug[:at] if isinstance(at, int) else rdebug
    node = owner_now(first_debug, 'RDCTOUCH')
    need('function-driver', node is not None,
         f'before the unplug 1209:0005 is {assignments(first_debug)}, node on RDCTOUCH {node}')
    need('generic-not-claiming', not touch_nodes(rdebug, 'rdcuhdu') and
         value(rkeys, f'{DRIVERS}\\rdcuhdu', 'ImagePath') is not None,
         'rdcuhdu kept installed and never the 1209:0005 function driver')
    ctl = control_reading(rl, 'reading')
    v, st = ctl.get('version', {}), ctl.get('status', {})
    need('control-device', ctl['open'] and v.get('version') == VERSION and
         (v.get('caps', 0) & CAPS_NEEDED) == CAPS_NEEDED and v.get('driver') == DRIVER_TOUCH and
         st.get('version') == 1 and st.get('header') == 16 and st.get('entry') == 24 and
         not st.get('flags', ST_WITHHELD) & ST_WITHHELD and any(started_row(r) for r in ctl['rows']),
         f'version {v}, status {st}, rows {ctl["rows"]}')
    done = [(a.get('kind'), a.get('detail')) for a in reading.get('actions', []) if a.get('ok') is True]
    need('action-order', done == SEQUENCE and len(reading.get('actions', [])) == len(SEQUENCE),
         f'the host did {done}')
    need('tap', *check_tap(reading, 'tap'))
    need('drag', *check_drag(reading))
    replug = section(rl, 'phase replug')
    gone = any(l.startswith('HNT waitctl unplug absent ok') for l in replug)
    actions = reading.get('actions', [])
    unplug_at = next((i for i, a in enumerate(actions) if a.get('kind') == 'unplug' and a.get('ok')), None)
    replug_at = next((i for i, a in enumerate(actions) if a.get('kind') == 'replug' and a.get('ok')), None)
    marks = reading.get('marks', {})
    between = rdebug[marks['unplug']:marks['replug']] if {'unplug', 'replug'} <= set(marks) else []
    removed = [n for n in removed_nodes(between) if n == node]
    need('unplug', unplug_at is not None and gone and bool(removed),
         f'device_del {unplug_at is not None}, no started screen row {gone}, node {node} removed before the replug {removed}')
    later = debug_after(reading, 'replug')
    new_node = owner_now(later, 'RDCTOUCH')
    back = any(l.startswith('HNT waitctl replug present ok') for l in replug)
    rctl = control_reading(rl, 'replug')
    need('replug', replug_at is not None and unplug_at is not None and replug_at > unplug_at and back and
         new_node is not None and
         any(started_row(r) for r in rctl['rows']),
         f'device_add {replug_at is not None}, control device back {back}, 1209:0005 is {assignments(later)}, '
         f'node on RDCTOUCH {new_node}')
    need('tap-after-replug', *check_tap(reading, 'tap2'))
    before = [l for l in rl if l.startswith('HNT dialog before ')]
    after = [l[len('HNT dialog after '):] for l in rl if l.startswith('HNT dialog after ')]
    counted = first(rl, r'^HNT dialogs after count=(\d+)') and first(rl, r'^HNT dialogs before count=(\d+)')
    need('no-new-prompt', bool(counted) and sorted(after) == sorted(l[len('HNT dialog before '):] for l in before),
         f'dialogs before {before}, after {after}')
    need('reading-shutdown', *shutdown_ok(reading))
    return results
