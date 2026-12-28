# SPDX-License-Identifier: GPL-2.0-or-later
"""Windows 98 SE and Me Step A for the RDCHID I2C client on the PLAT 0.3.x bus."""

import argparse
from collections import Counter, defaultdict
import json
from math import ceil
import os
from pathlib import Path
import re
import shutil
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
if not (HERE / 'run_i2c.py').is_file():
    sys.path.insert(0, str(HERE.parent / 'i2c-readings'))
import run_i2c as i2c
from i2c_gestures import EVENT, GESTURES, PROBE_END, frame, gesture_matches, motion

q = i2c.q
GUESTS = ('98se', 'me')
PACKAGE = (*(name for name in i2c.PACKAGES['9x'] if name not in i2c.PLATMOU_PACKAGE),
           'RDCHID.VXD', 'RDCMOU.DRV', 'RDCWHL.EXE', 'RDCHCF32.EXE', 'RDCSTAGE.EXE')
PLAT_MARKER = re.compile(r'^vxd: marker version ([0-9a-f]{4}) caps ([0-9a-f]{8})h?$', re.I)
UPGRADE_STAGED = 'E0 CHECK upgrade-staged PASS'
HOLD_START = (9000, 10000)
HOLD_END = (10400, 10000)
HOLD_NUDGE = (10560, 10000)
# The opening jump is about 2800 engine units, over twice the default TapSlop.
HOLD_SECONDS = 7
MIN_ITEM2_UPTIME_MS = 120000
GATE_POLL = 0.02
HOME_DOWN_TIMEOUT = 10
TOUCH_DOWN_TIMEOUT = 15
JUMP_TIMEOUT = 5
BLOCKER_GATE_TIMEOUT = 2
BLOCKER_GAP_MARGIN_MS = 500
REPORT_TIMEOUT = 1
HOLD = [frame(HOLD_START), frame(HOLD_END),
        *[step for i in range(45) for step in
          (0.15, frame(HOLD_END if i % 2 else HOLD_NUDGE))]]
# Ends where the held drag starts: a relative model moves the pointer by the jump
# from the last contact, so a hold that starts elsewhere would jump it to an edge.
HOME = [frame((30000, 30000)), 0.07,
        *motion([(30000, 30000)], [HOLD_START], 20), 0.05, '']
SAMPLE = re.compile(r'^sample (\d+) (\d+) left=(down|up) probe_up=([01])$', re.M)
PLAT_FAULT = re.compile(r'^PLAT:\s*(?:fatal\b|fault\b|error\b|[^:]+\b(?:failed|unavailable)\.?$)',
                        re.I)
POINTER_EVENT = re.compile(r'^\d+ (WM_[LRMX]BUTTON[A-Z]*|WM_MOUSEMOVE)\b[^\n]*', re.M)
POSITION_NAMES = ('position-before-home', 'position-after-home',
                  'position-before-hold', 'position-after-hold')
HOLD_POSITION = re.compile(r'^position-(before|after)-hold-[1-4]$')
HOLD_ATTEMPT = re.compile(r'^E0 HOLD attempt ([1-4])$', re.M)
HELD_DOWN = re.compile(r'^held (\d+) left=down probe=1$', re.M)
HOLD_TIME = 0.9  # seconds, the engine's default HoldTime
PROBE_CLASS = 'StepAHoldProbe'
TRACE_READ = re.compile(r'i2c-trace read (\d+) (\d+) (irq|watchdog|no-gpio) '
                        r'-?\d+ (-?\d+) \d+ ([0-9a-f]{4}) \d+')
TRACE_HOLDER = re.compile(r'i2c-trace holder (\d+) (\d+) ([0-9a-f]{8}) ([0-9a-f]{8}) '
                          r'([0-9a-f]{8}) (-?\d+) (-?\d+) (\d+)')
EVENT_ENTRY = re.compile(r'i2c-trace poll event-entry (\d+) (\d+)')
POLL_STAGE = re.compile(r'i2c-trace poll stage (\d+) (\d+) (\d+)')
QUIET_CONTROLS = ('idle', 'dosbox')
TRACE_BEAT = re.compile(r'i2c-trace beat (\d+) (\d+) \d+ \d+ \d+')
PROBE_START_MOVE = re.compile(r'^\d+ WM_MOUSEMOVE 320 240\s*$')


def read_model_kind():
    path = HERE / 'MODEL_KIND'
    try:
        kind = path.read_text(encoding='ascii').strip()
    except FileNotFoundError:
        return 'mtouch'
    if kind not in ('mtouch', 'touch'):
        raise ValueError(f'{path}: expected mtouch or touch')
    return kind


def read_text(path):
    return path.read_text(encoding='latin-1').replace('\x00', '') if path.is_file() else ''


def block(serial, name):
    match = re.search(rf'^E0 LOG-BEGIN {re.escape(name)}\n(.*?)^E0 LOG-END {re.escape(name)}$',
                      serial, re.M | re.S)
    return match[1].strip() if match else ''


def verdict(status, reason, **evidence):
    return dict(status=status, reason=reason, **evidence)


def report_progress(steps, start, end):
    first, last = (steps.get(name, {}).get('model', {}).get('reports') for name in (start, end))
    return type(first) is int and type(last) is int and first < last


def judge_absent(serial, debug, steps, rdcmouse=False):
    """Item 3 checks the bus without RDCHID and records client startup after load."""
    absent_phase = ('probe-start', 'absent-end')
    loaded_phase = ('loaded', 'loaded-end')
    boundaries = [steps.get(name, {}).get('debug_lines') for name in (*absent_phase, *loaded_phase)]
    checkpoints_ok = (all(type(index) is int and 0 <= index <= len(debug) for index in boundaries)
                      and boundaries == sorted(boundaries))
    absent_log = block(serial, 'events-absent')
    loaded_log = block(serial, 'events')
    plat_lines = ([line for line in debug[boundaries[0]:boundaries[1]] if line.startswith('PLAT:')]
                  if checkpoints_ok else [])
    evidence = {
        'serial': [line for line in serial.splitlines() if line.startswith('E0 ')],
        'rdchid_presence': {name: block(serial, name) for name in ('rdchid-before', 'rdchid-loaded')},
        'probe': absent_log.splitlines() + loaded_log.splitlines(),
        'steps': steps,
        'debug': debug,
        'method': ('Check the model report counter, probe input after the startup move, and '
                   'PLAT faults while RDCHID is absent. Record report progress after load.'),
        'plat_lines': plat_lines,
    }
    if any(marker in serial for marker in ('FATAL-EXCEPTION', 'E0 CHECK stepa-guest FAIL',
                                           'E0 CHECK dynamic-load FAIL')):
        return verdict('FAIL', 'Guest fault or dynamic-load check failed', **evidence)
    if not checkpoints_ok or 'E0 END b3' not in serial:
        return verdict('NOT-OBSERVED', 'Missing phase checkpoints or guest completion', **evidence)
    presence = list(evidence['rdchid_presence'].values())
    if not all(f' {state}' in value for state, value in zip(('absent', 'present'), presence)):
        return verdict('FAIL', 'RDCHID presence did not follow absent, loaded', **evidence)
    if report_progress(steps, *absent_phase):
        return verdict('FAIL', 'The model was read while RDCHID was absent: PLAT 0.3.x has no client', **evidence)
    # With no reads in this phase, the initial move to the probe window center
    # precedes any model input. Keep it in the raw evidence.
    pointer_events = POINTER_EVENT.finditer(absent_log)
    first_event = next(pointer_events, None)
    if ((first_event and not PROBE_START_MOVE.fullmatch(first_event[0])) or
            next(pointer_events, None)):
        return verdict('FAIL', 'Probe saw pointer events while RDCHID was absent', **evidence)
    # Keep banners and unclassified PLAT lines in the evidence for review.
    if any(PLAT_FAULT.match(line) for line in plat_lines):
        return verdict('FAIL', 'PLAT logged a fault while RDCHID was absent', **evidence)
    if not all(PROBE_END.search(log) for log in (absent_log, loaded_log)):
        return verdict('NOT-OBSERVED', 'Missing completed probe log for one or both phases', **evidence)
    evidence['dynamic_load_client_started'] = bool(report_progress(steps, *loaded_phase))
    if rdcmouse:
        rdchid_log = block(serial, 'rdchid-log3').splitlines()
        load_index = next((i for i, line in enumerate(rdchid_log)
                           if line.startswith('vxd: dynamic load,')), len(rdchid_log))
        tch0_start = next((line for line in rdchid_log[load_index + 1:]
                           if re.fullmatch(r'i2c: TCH0: touch screen \(\d+ contacts\), engine host', line)), None)
        evidence.update(rdchid_log=rdchid_log, tch0_start=tch0_start)
        if not evidence['dynamic_load_client_started']:
            return verdict('FAIL', 'The model report count did not advance after dynamic load', **evidence)
        if tch0_start is None:
            return verdict('FAIL', 'RDCHID did not log an I2C client start for TCH0 after dynamic load', **evidence)
    return verdict('PASS', 'No model read, probe input or PLAT faults while RDCHID was absent '
                   '(dynamic load client started: %s)' % evidence['dynamic_load_client_started'], **evidence)


def position_block(serial, name):
    raw = block(serial, name)
    match = re.search(r'^cursor (\d+) (-?\d+) (-?\d+)$', raw, re.M)
    if not match:
        return {}
    position = dict(guest_tick=int(match[1]), xy=[int(match[2]), int(match[3])])
    for label in ('foreground', 'hit'):
        window = re.search(rf'^{label} ([^|\n]*)\|([^\n]*)$', raw, re.M)
        if window:
            position[label] = {'class': window[1], 'title': window[2]}
    return position


def frame_cadence(entry, end, name):
    """Compare one-contact frame submissions with reads of queued model reports."""
    rows = entry.get('frames', [])
    baseline = entry.get('reports_before')
    final = end.get('reports')
    timeouts = [row['index'] for row in rows if row.get('gate_timed_out')]
    if timeouts:
        return {'state': 'late', 'gate_timeouts': timeouts, 'submitted': len(rows),
                'max_wait_ms': max(row['wait_ms'] for row in rows)}
    if (entry.get('frame_error') or len(rows) < 2
            or (name == 'home' and len(rows) != sum(isinstance(x, str) for x in HOME))
            or not all(type(n) is int for n in (baseline, final, *(row['reports'] for row in rows)))):
        return {'state': 'unknown'}
    counts = [baseline, *(row['reports'] for row in rows), final]
    if any(a > b for a, b in zip(counts, counts[1:])):
        return {'state': 'unknown', 'detail': 'report count went backwards'}
    reads = final - baseline
    if reads == 0 or reads > len(rows):
        return {'state': 'unknown', 'submitted': len(rows), 'read': reads,
                'detail': 'cannot match report growth to frame submissions'}

    max_age = 0
    for row in (*rows, end):
        consumed = row['reports'] - baseline
        if consumed < len(rows):
            max_age = max(max_age, row.get('reports_at', row['host_time']) - rows[consumed]['submitted_at'])
    # Judge the opening jump from the observed touch-down read.
    jump_seconds = rows[1]['host_time'] - rows[0]['host_time'] if name == 'hold' else None
    max_wait = max(row['wait_ms'] for row in rows)
    late = (reads < len(rows) or max_age >= HOLD_TIME or
            (name == 'hold' and max_wait >= 1000 * HOLD_TIME) or
            (jump_seconds is not None and jump_seconds >= HOLD_TIME))
    return {'state': 'late' if late else 'on-time', 'submitted': len(rows), 'read': reads,
            'max_wait_ms': max_wait, 'max_pending_ms': round(1000 * max_age),
            'hold_jump_ms': round(1000 * jump_seconds) if jump_seconds is not None else None}


def late_queued_report(entry, end):
    """Infer model IRQ assertion from a late report that was subsequently read."""
    baseline = entry.get('reports_before')
    final = end.get('reports')
    frames = entry.get('frames', [])
    if (type(baseline) is not int or type(final) is not int
            or not baseline < final <= baseline + len(frames)):
        return False
    for row in frames:
        before, observed = row['reports_before'], row['reports']
        if type(before) is not int or type(observed) is not int:
            continue
        target = max(before + 1, baseline + row['index'])
        if row['gate_timed_out'] and baseline <= before <= observed < target <= final:
            return True
        if row['wait_ms'] >= 1000 * HOLD_TIME and baseline <= before < target <= observed <= final:
            return True
    return False


def holder_summary(records):
    counts = Counter()
    current = Counter()
    owners = Counter()
    for line, count in records.items():
        _, age, curvm, sysvm, owner, claims, nested, reenter = TRACE_HOLDER.fullmatch(line).groups()
        counts['samples'] += count
        counts['system_vm'] += count if curvm == sysvm else 0
        counts['nested'] += count if nested == '1' else 0
        counts['reentered'] += count if reenter != '0' else 0
        counts['status_unavailable'] += count if claims == '-1' else 0
        if int(age) > 5000:
            counts['over_5000_ms'] += count
            current[curvm] += count
            if int(claims) > 0:
                owners[owner] += count
    return dict(counts={name: counts[name] for name in ('samples', 'system_vm', 'nested',
                'reentered', 'status_unavailable', 'over_5000_ms')},
                curvm_over_5000_ms=dict(current), crit_owner_over_5000_ms=dict(owners),
                dominant_curvm=current.most_common(1)[0][0] if current else None,
                dominant_crit_owner=owners.most_common(1)[0][0] if owners else None)


def trace_evidence(serial, debugcon=None):
    captures = {}
    modes = set()
    reads = Counter()
    timers = Counter()
    holders = Counter()
    longest = {}
    poll_gaps = {}
    stages = {}
    sources = (('rdchid-log-boot', 'rdchid-log', 'rdchid-log-uptime', 'rdchid-log-hold')
               if debugcon is None else ('debugcon-b4',))
    for name in sources:
        raw = block(serial, name) if debugcon is None else '\n'.join(debugcon)
        head, marker, ring = raw.partition('Ring (oldest first)')
        lines = [line for line in (ring if marker else head).splitlines()
                 if line.startswith('i2c-trace ')]
        if marker:
            # Setup can survive in the head after the ring wraps.
            for line in head.splitlines():
                if line.startswith('i2c-trace setup ') and line not in lines:
                    lines.insert(0, line)
        if name == 'rdchid-log-uptime' and not lines:
            continue
        captures[name] = lines
        previous = {}
        previous_poll = {}
        gaps = poll_gaps[name] = {}
        capture_reads = Counter()
        capture_timers = Counter()
        capture_holders = Counter()
        stage_ages = defaultdict(list)
        for line in lines:
            entry = re.fullmatch(r'i2c-trace poll (event|appy)-entry \d+ (\d+)', line)
            if entry:
                stage_ages[entry[1]].append(int(entry[2]))
            summary = POLL_STAGE.fullmatch(line)
            if summary:
                stage_ages['event'].append(int(summary[2]))
                stage_ages['appy'].append(int(summary[3]))
            if TRACE_HOLDER.fullmatch(line):
                capture_holders[line] += 1
            timer = re.fullmatch(r'i2c-trace timer (?:arm-zero|queue-failed) \d+|'
                                 r'i2c-trace timer (?:entry-gap|queue-pending) \d+ \d+|'
                                 r'i2c-trace timer recover \d+ [a-z-]+ [a-z-]+', line)
            if timer:
                capture_timers[line] += 1
            setup = re.fullmatch(r'i2c-trace setup \d+ \d+ (follows|polling) [01] \d+ [01] [01]', line)
            if setup:
                modes.add(setup[1])
            read = TRACE_READ.fullmatch(line)
            if read:
                capture_reads[line] += 1
                ms, device = map(int, read.groups()[:2])
                if device in previous:
                    gap = (ms - previous[device]) & 0xffffffff
                    longest[device] = max(longest.get(device, 0), gap)
                previous[device] = ms
            poll = read or TRACE_BEAT.fullmatch(line)
            if poll:
                ms, device = map(int, poll.groups()[:2])
                if device in previous_poll:
                    gap = (ms - previous_poll[device]) & 0xffffffff
                    gaps[device] = max(gaps[device] or 0, gap)
                else:
                    gaps[device] = None
                previous_poll[device] = ms
        event_age = max(stage_ages['event'], default=None)
        appy_age = max(stage_ages['appy'], default=None)
        longest_gap = max((gap for gap in gaps.values() if gap is not None), default=0)
        gap_stage = 'unknown'
        if longest_gap:
            if (appy_age is not None and 2 * appy_age >= longest_gap
                    and event_age is not None and event_age < 500):
                gap_stage = 'appy'
            elif event_age is not None and 2 * event_age >= longest_gap:
                gap_stage = 'event'
        stages[name] = dict(max_event_age_ms=event_age, max_appy_age_ms=appy_age,
                            longest_gap_stage=gap_stage)
        # Overlapping snapshots repeat events. Keep the greatest multiplicity
        # so identical reads in a single timer burst still count separately.
        reads |= capture_reads
        timers |= capture_timers
        holders |= capture_holders
    timer_counts = dict.fromkeys(('arm-zero', 'queue-failed', 'entry-gap',
                                  'queue-pending', 'recover'), 0)
    timer_gaps = {}
    recovery = defaultdict(Counter)
    for line, count in timers.items():
        _, _, event, _, *detail = line.split()
        timer_counts[event] += count
        if event in ('entry-gap', 'queue-pending'):
            timer_gaps[event] = max(timer_gaps.get(event, 0), int(detail[0]))
        elif event == 'recover':
            reason, outcome = detail
            recovery[reason][outcome] += count
    devices = {}
    per_second = defaultdict(Counter)
    reasons = defaultdict(Counter)
    for line, count in reads.items():
        _, _, ms, device, reason, *_ = line.split()
        device = int(device)
        per_second[device][int(ms) // 1000] += count
        reasons[device][reason] += count
    for device, seconds in per_second.items():
        devices[device] = dict(reads_per_second=dict(sorted(seconds.items())),
                               longest_read_gap_ms=longest.get(device),
                               reads_by_reason={reason: reasons[device][reason]
                                                for reason in ('irq', 'watchdog', 'no-gpio')})
    return dict(captures=captures, devices=devices, longest_poll_gap_ms=poll_gaps,
                stage=stages, holder=holder_summary(holders),
                timer=dict(counts=timer_counts, recovery_by_reason=recovery,
                           longest_entry_gap_ms=timer_gaps.get('entry-gap'),
                           longest_poll_pending_ms=timer_gaps.get('queue-pending')),
                irq_mode=next(iter(modes)) if len(modes) == 1 else 'unknown')


def post_startup_trace(serial, captures, home_tick):
    """Use snapshot order to bound the trace window on the driver clock."""
    reading = dict(longest_read_gap_ms=None, max_event_age_ms=None)
    stamp = re.search(r'^uptime-after (\d+)$', block(serial, 'uptime-wait'), re.M)
    if not stamp or home_tick is None or not MIN_ITEM2_UPTIME_MS <= int(stamp[1]) <= home_tick:
        return reading

    anchor = next((line for line in reversed(captures.get('rdchid-log-uptime', ()))
                   if EVENT_ENTRY.fullmatch(line)), None)
    final = captures['rdchid-log-hold']
    if not anchor or final.count(anchor) != 1:
        return reading

    # The last event entry in the gate snapshot anchors the ordered ring.
    # Discard the first later entry in case it arrived during the snapshot,
    # then use entry timestamps to exclude reads already in flight.
    tail = final[final.index(anchor) + 1:]
    # The gate snapshot can contain trailing reads and summaries after the
    # anchor, but no later event entry.
    entries = [m for line in tail if (m := EVENT_ENTRY.fullmatch(line))]
    if not entries:
        return reading
    boundary = int(entries[0][1])
    ages = [int(entry[2]) for entry in entries if int(entry[1]) > boundary]
    previous = {}
    gaps = []
    for line in tail:
        read = TRACE_READ.fullmatch(line)
        if read:
            ms, device = map(int, read.groups()[:2])
            if ms <= boundary:
                continue
            if device in previous:
                gaps.append(ms - previous[device])
            previous[device] = ms
    return dict(longest_read_gap_ms=max(gaps, default=None),
                max_event_age_ms=max(ages, default=None))


def judge_control(debug, mode, ended, accelerator):
    trace = trace_evidence('', debug)
    lines = trace['captures']['debugcon-b4']
    ages = sorted(int(entry[2]) for line in lines if (entry := EVENT_ENTRY.fullmatch(line)))
    stages = [tuple(map(int, stage.groups())) for line in lines
              if (stage := POLL_STAGE.fullmatch(line))]
    slow = {ms // 1000 for ms, event, appy in stages if max(event, appy) > 1000}
    slow_event = {ms // 1000 for ms, event, _ in stages if event > 1000}
    gaps = [device['longest_read_gap_ms'] for device in trace['devices'].values()
            if device['longest_read_gap_ms'] is not None]
    trace.update(event_entry=dict(samples=len(ages), max_ms=max(ages, default=None),
                                  **{f'p{p}_ms': ages[ceil(len(ages) * p / 100) - 1] if ages else None
                                     for p in (50, 90, 95, 99)}),
                 seconds_stage_max_over_1000_ms=len(slow),
                 seconds_event_max_over_1000_ms=len(slow_event),
                 longest_read_gap_ms=max(gaps, default=None))
    complete = ended and bool(ages) and bool(gaps)
    reason = 'b4 control trace collected' if complete else 'Incomplete b4 control data'
    return verdict('control', reason, mode=mode, accelerator=accelerator,
                   complete=complete, trace=trace)


def blocker_evidence(serial, captures):
    stamps = block(serial, 'blocker').splitlines()
    evidence = dict(start_guest_tick=None, end_guest_tick=None, duration_ms=None,
                    reads=[], heartbeats=[], payload_reads=0,
                    blocker_longest_read_gap_ms=None)
    if len(stamps) != 2 or not all(re.fullmatch(r'\d{1,10}', stamp) for stamp in stamps):
        return evidence
    start, end = map(int, stamps)
    duration = (end - start) & 0xffffffff
    evidence.update(start_guest_tick=start, end_guest_tick=end, duration_ms=duration)
    if max(start, end) > 0xffffffff or not 8000 <= duration <= 8500:
        return evidence

    reads = defaultdict(list)
    for line in captures['rdchid-log-hold']:
        read = TRACE_READ.fullmatch(line)
        poll = read or TRACE_BEAT.fullmatch(line)
        if not poll:
            continue
        ms, device = map(int, poll.groups()[:2])
        # plat_ms is based on VMM system time. Keep signed offsets across wrap.
        offset = ((ms - start + 0x80000000) & 0xffffffff) - 0x80000000
        if read:
            reads[device].append(offset)
            if 0 <= offset <= duration:
                evidence['reads'].append(line)
                if read[4] == '0' and int(read[5], 16) > 2:
                    evidence['payload_reads'] += 1
        elif 0 <= offset <= duration:
            evidence['heartbeats'].append(line)

    # Require pre- and post-window reads on the fixture's device so a missing
    # or truncated capture cannot masquerade as the old kit's read stall.
    if len(reads) == 1:
        times = sorted(next(iter(reads.values())))
        if evidence['payload_reads'] == 0:
            before = max((t for t in times if t < 0), default=None)
            after = min((t for t in times if t > duration), default=None)
            if before is not None and after is not None:
                left = max(before, -BLOCKER_GAP_MARGIN_MS)
                right = min(after, duration + BLOCKER_GAP_MARGIN_MS)
                evidence['blocker_longest_read_gap_ms'] = right - left
        elif times[0] <= 0 and times[-1] >= duration:
            clipped = [0, *(t for t in times if 0 < t < duration), duration]
            evidence['blocker_longest_read_gap_ms'] = max(b - a for a, b in zip(clipped, clipped[1:]))
    return evidence


def judge_blocker(result, serial, played, held, moved, windows, cadence, captures, pre_hold):
    evidence = blocker_evidence(serial, captures)
    gap = evidence['blocker_longest_read_gap_ms']
    probe_tick = re.search(r'^held (\d+) left=(?:up|down) probe=[01]$', held, re.M)
    before = pre_hold.get('guest_tick') if pre_hold else None
    after = int(probe_tick[1]) if probe_tick else None
    evidence.update(before_launch_guest_tick=before, held_probe_guest_tick=after)
    if gap is not None and before is not None and after is not None:
        span = (after - before) & 0xffffffff
        aligned = ((evidence['start_guest_tick'] - before) & 0xffffffff) + evidence['duration_ms'] <= span
    else:
        aligned = False
    result.update(blocker=evidence, blocker_longest_read_gap_ms=gap)
    if (HOLD_ATTEMPT.findall(serial) != ['1'] or
            len(re.findall(r'^E0 WANT hold$', serial, re.M)) != 1 or list(played) != [1]):
        result.update(status='NOT-OBSERVED', reason='Expected exactly one blocker HOLD attempt')
    elif not aligned:
        result.update(status='NOT-OBSERVED', reason='Incomplete blocker tick or bracketing read evidence')
    elif (gap >= 4000 and moved and
          all(window and window['class'] == PROBE_CLASS for window in windows) and
          re.search(r'^held \d+ left=up probe=0$', held, re.M) and
          cadence['hold'].get('gate_timeouts') == [1] and
          not played[1].get('frame_error') and
          1 not in cadence['home'].get('gate_timeouts', []) and
          'FATAL-EXCEPTION' not in serial and 'E0 STEP disable' not in serial):
        result.update(status='NOT-OBSERVED', reason='Blocker stalled reads and prevented the held drag',
                      classification='blocker-control')
    elif result['status'] == 'PASS' and (gap >= 500 or evidence['payload_reads'] < 2 or
                                         cadence['hold'].get('state') != 'on-time'):
        result.update(status='FAIL', reason='Held drag lacks timely in-block I2C read evidence')
    return result


def judge_disable(serial, debug, steps, diag=False, trace=False, blocker=False):
    hold = steps.get('hold', {})
    attempts = []
    late_model_irq = []
    played = dict(enumerate(hold.get('attempts', []), 1))
    for number in map(int, HOLD_ATTEMPT.findall(serial)):
        entry = played.get(number, {})
        end = steps.get(f'position-after-hold-{number}', {})
        attempts.append(dict(
            attempt=number, held=block(serial, f'held-{number}').splitlines(),
            cadence=frame_cadence(entry, end, 'hold')))
        if diag and late_queued_report(entry, end):
            late_model_irq.append(number)
        if 'release' in entry:
            attempts[-1]['retry_release'] = entry['release']
    final = attempts[-1] if attempts else None
    suffix = f"-{final['attempt']}" if final else ''
    held = '\n'.join(final['held']) if final else block(serial, 'held')
    exhausted = (final and final['attempt'] == 4 and not HELD_DOWN.search(held) and
                 'E0 CHECK stepa-guest FAIL' in serial and 'E0 STEP disable' not in serial and
                 'FATAL-EXCEPTION' not in serial)
    positions = {name: position_block(serial, name + suffix if name.endswith('-hold') else name)
                 for name in POSITION_NAMES}
    before, after, pre_hold, post_hold = positions.values()
    home_tick = before['guest_tick'] if before else None
    moved = bool(before and after and before['xy'] != after['xy'])
    final_playback = played.get(final['attempt'], {}) if final else hold
    result = judge_disable_sequence(serial, debug, steps, held, final_playback)
    result['attempts'] = attempts
    if exhausted:
        result.update(status='NOT-OBSERVED', reason='Hold precondition failed after 4 attempts')
    elif result['status'] == 'PASS' and final and final['attempt'] > 1:
        result['reason'] += f" (held after {final['attempt']} attempts)"
    if before and after and not moved:
        result.update(status='NOT-OBSERVED', reason='rig: HOME did not move the pointer')
    elif not (before and after):
        result.update(status='NOT-OBSERVED', reason='Incomplete HOME position evidence')
    boot_log = block(serial, 'rdchid-log-boot').splitlines()
    irq_modes = {match[1] for line in boot_log
                 if (match := re.fullmatch(r'i2c: interrupt line .+ pin \d+ '
                                           r'(follows the device|not readable, polling)', line))}
    irq_mode = 'unknown'
    if irq_modes == {'follows the device'}:
        irq_mode = 'follows'
    elif irq_modes == {'not readable, polling'}:
        irq_mode = 'polling'
    if trace or blocker:
        i2c_trace = trace_evidence(serial)
        irq_mode = i2c_trace['irq_mode']
    diag_level = any(re.fullmatch(r'vxd: RDCHID \d+\.\d+, log level 2', line) for line in boot_log)
    result.update(positions=positions, guest_uptime_at_home_ms=home_tick, rdchid_log_boot=boot_log,
                  rdchid_log_hold=block(serial, 'rdchid-log-hold').splitlines())
    cadence = {
        'home': frame_cadence(steps.get('home', {}), steps.get('position-after-home', {}), 'home'),
        'hold': (final['cadence'] if final else
                 frame_cadence(hold, steps.get('position-after-hold', {}), 'hold')),
    }
    if (1 in cadence['home'].get('gate_timeouts', []) or
            (not final and 1 in cadence['hold'].get('gate_timeouts', []))):
        result.update(status='NOT-OBSERVED', reason='rig: guest did not read touch-down')
    gate_timeout = any(entry.get('gate_timeouts') for entry in cadence.values())
    windows = [pos.get(label) for pos in (pre_hold, post_hold)
               for label in ('foreground', 'hit')]
    no_down = bool(re.search(r'^held \d+ left=(?:up|down) probe=[01]$', held, re.M)
                   and not re.search(r'^\d+ WM_LBUTTONDOWN\b', held, re.M))
    stuck = ('CM_Disable_DevNode CR 0' in result['disable'] and
             any(state == 'down' for _, elapsed, state, _ in SAMPLE.findall(block(serial, 'samples'))
                 if int(elapsed) >= 4000))
    # Report payloads are in binary snapshots. A trace describes transfers.
    evidence = dict(home_moved=moved, hold_windows=windows, cadence=cadence,
                    no_probe_button_down=no_down, left_down_after_disable=stuck,
                    irq_mode=irq_mode, hold_report_lines=None, late_model_irq_attempts=late_model_irq)
    if trace or blocker:
        i2c_trace['post_startup'] = post_startup_trace(serial, i2c_trace['captures'], home_tick)
        evidence['i2c_trace'] = i2c_trace
    result['classification_evidence'] = evidence
    if home_tick is not None and home_tick < MIN_ITEM2_UPTIME_MS:
        result.update(status='NOT-OBSERVED', classification='startup-window',
                      reason='rig: stimulus started inside the startup window (uptime < 120 s)')
        return result
    if blocker and home_tick is not None:
        result = judge_blocker(result, serial, played, held, moved, windows, cadence,
                               i2c_trace['captures'], pre_hold)
        if result.get('classification') == 'blocker-control':
            return result
    if result['status'] == 'PASS' and not gate_timeout:
        return result

    classification = None
    if (exhausted and late_model_irq and (irq_mode == 'polling' or (irq_mode == 'unknown' and diag_level))
            and no_down and moved and all(window and window['class'] == PROBE_CLASS for window in windows)):
        classification = 'product-suspect'
    elif exhausted:
        starved = (any(entry['state'] == 'late' for entry in cadence.values()) or
                   any(attempt['cadence']['state'] == 'late' or
                       attempt.get('retry_release', {}).get('gate_timed_out')
                       for attempt in attempts))
        classification = 'rig-starved' if starved else 'product-suspect'
    elif gate_timeout:
        classification = 'rig-starved'
    elif any(window is not None and window['class'] != PROBE_CLASS for window in windows):
        classification = 'rig-window'
    elif any(entry['state'] == 'late' for entry in cadence.values()):
        classification = 'rig-starved'
    elif (moved and all(windows) and all(entry['state'] == 'on-time' for entry in cadence.values())
          and (no_down or stuck)):
        classification = 'product-suspect'
    result['classification'] = classification
    return result


def judge_disable_sequence(serial, debug, steps, held, playback):
    events = block(serial, 'hold-events')
    samples = block(serial, 'samples')
    before, after = (block(serial, f'plat-{when}') for when in ('before', 'after'))
    start = playback.get('debug_lines')
    end = steps.get('pre-enable', {}).get('debug_lines')
    trace = debug[start:end] if start is not None and end is not None else []
    exit_indices = [index for index, line in enumerate(trace)
                    if re.search(r'(Sys_Dynamic_Device_Exit|vxd:.*\b(?:dynamic exit|unload(?:ed|ing)?)\b)',
                                 line, re.I)]
    reload_trace = [line for line in debug[end:] if line.startswith('vxd: dynamic load,')]
    evidence = dict(held=held.splitlines(), probe=events.splitlines(), samples=samples.splitlines(),
                    disable=block(serial, 'disable'), enable=block(serial, 'enable'),
                    plat_presence=[before, after], reload_trace=reload_trace, steps=steps, debug=trace)
    if 'E0 CHECK stepa-guest FAIL' in serial or 'FATAL-EXCEPTION' in serial:
        return verdict('FAIL', 'Guest fault, held drag check or controller operation failed', **evidence)
    if not all((held, events, samples, 'E0 STEP enabled' in serial, end is not None)):
        return verdict('NOT-OBSERVED', 'Incomplete controller disable evidence', **evidence)
    press = HELD_DOWN.search(held)
    rows = SAMPLE.findall(samples)
    # The release is the probe's WM_LBUTTONUP, at most 4 s after the disable starts.
    # The samples start only after E0CM returns; from the release on they must show
    # the button stays up.
    # The bound runs from the tick STEPAUX printed just before E0CM's disable (block
    # "predisable"); older guests without it fall back to the held press.
    pre = re.search(r'^held (\d+) ', block(serial, 'predisable'), re.M)
    start = int(pre[1]) if pre else int(press[1]) if press else 0
    released = next((int(tick) for tick in re.findall(r'^(\d+) WM_LBUTTONUP\b', events, re.M)
                     if int(tick) >= start), None)
    if (not press or released is None or not rows or int(rows[-1][1]) < 10000 or
            released > start + 4000 or released < int(press[1]) or
            not all(state == 'up' and seen == '1' for tick, _, state, seen in rows
                    if int(tick) >= released)):
        return verdict('FAIL', 'Held left button did not release within four seconds of disable', **evidence)
    if 'CM_Disable_DevNode CR 0' not in evidence['disable'] or 'CM_Enable_DevNode CR 0' not in evidence['enable']:
        return verdict('FAIL', 'Configuration Manager did not confirm disable and re-enable', **evidence)
    if exit_indices:
        boundary = exit_indices[0] + 1
        reason = 'Button released and PLAT stayed quiet after unload'
    else:
        # Today PLAT logs CONFIG_STOP/REMOVE and a fresh dynamic load, but
        # its successful Sys_Dynamic_Device_Exit path has no literal trace.
        stops = [index for index, line in enumerate(trace)
                 if re.match(r'^pnp: config [24]/\d+ devnode ', line)]
        # A PLAT.VXD kept loaded (static or as a DevLoader) is stopped, not unloaded:
        # CONFIG_STOP, then CONFIG_START on re-enable in the same image.
        if not stops:
            return verdict('NOT-OBSERVED', 'No exit trace and no PnP stop for the controller', **evidence)
        boundary = stops[-1] + 1
        reason = ('Button released, PLAT stayed quiet after PnP stop and loaded fresh on re-enable'
                  if reload_trace else
                  'Button released and PLAT stayed quiet after the PnP stop (image kept loaded)')
    if any(line.startswith(('vxd:', 'PLAT:')) for line in trace[boundary:]):
        return verdict('FAIL', 'PLAT logged after the unload trace and before re-enable', **evidence)
    return verdict('PASS', reason, **evidence)


def judge_pointer(events_log, probe, model_kind):
    """Item 1 checks the RDCHID I2C client's Windows pointer output through RDCMOU. The first gestures played are tap, double-tap and drag,
    so the first eight button events must be their down/up pairs in that order, with a
    WM_MOUSEMOVE inside the drag. Judged by order, not by the host's playback clock,
    whose offset to the probe's tick varies with box load. With kind=mtouch (input
    mode 0, mouse collection) the motion is relative; with kind=touch the taps must
    land at the tapped position. Wheel: neither model has a wheel; owed elsewhere."""
    rows = []
    for line in events_log.splitlines():
        match = EVENT.fullmatch(line)
        if match:
            tick, *row = match.groups()
            rows.append([part for part in row if part is not None])
    buttons = [i for i, row in enumerate(rows) if 'BUTTON' in row[0]]
    expected = ['WM_LBUTTONDOWN', 'WM_LBUTTONUP'] * 4
    groups = {'tap': buttons[0:2], 'double-tap': buttons[2:6], 'drag': buttons[6:8]}
    size = probe.get('size')
    result = {}
    for name, idx in groups.items():
        want = expected[:len(idx)] if idx else []
        events = [rows[i] for i in idx]
        ok = len(idx) == {'tap': 2, 'double-tap': 4, 'drag': 2}[name] and \
            [row[0] for row in events] == want
        if ok and name == 'drag':
            ok = any(row[0] == 'WM_MOUSEMOVE' for row in rows[idx[0] + 1:idx[1]])
            events = rows[idx[0]:idx[1] + 1]
        if ok and name != 'drag' and model_kind == 'touch':
            ok = gesture_matches(name, events, size)       # absolute: at the tapped position
        result[name] = {'status': 'PASS' if ok else 'FAIL', 'events': events}
    if model_kind != 'touch':
        moves = [row for row in rows[:buttons[7] + 1] if row[0] == 'WM_MOUSEMOVE'] if len(buttons) >= 8 else []
        result['relative-motion'] = {'status': 'PASS' if moves else 'FAIL', 'events': moves}
    result['not-judged'] = {'status': 'INFO', 'events': [],
                            'reason': 'touch-engine gestures (press-and-hold, two- and three-finger, '
                                      'scroll, pinch) are outside the pointer checks; '
                                      'wheel delivery is owed (no wheel in these models)'}
    return result


def judge(serial, debug, steps, probes, model_kind, rdcmouse=False, diag=False, trace=False, blocker=False):
    events = block(serial.get('b4', ''), 'events')
    gestures = judge_pointer(events, probes.get('b4', {}), model_kind)
    statuses = [entry['status'] for entry in gestures.values() if entry['status'] != 'INFO']
    gesture_status = ('NOT-OBSERVED' if not PROBE_END.search(events)
                      else 'PASS' if all(status == 'PASS' for status in statuses) else 'FAIL')
    return {
        '1': verdict(gesture_status, f'Pointer through the RDCHID I2C client over PLAT 0.3.x ({model_kind})', gestures=gestures,
                     probe=events.splitlines(),
                     playback=probes.get('b4', {}), debug=debug.get('b4', [])),
        '2': judge_disable(serial.get('b4', ''), debug.get('b4', []), steps.get('b4', {}), diag, trace, blocker),
        '3': judge_absent(serial.get('b3', ''), debug.get('b3', []), steps.get('b3', {}), rdcmouse),
    }


def judge_upgrade(serial, debug, items, completed):
    banners = {boot: [line for line in debug.get(boot, ()) if PLAT_MARKER.fullmatch(line)]
               for boot in ('b3', 'b4')}
    evidence = dict(banners=banners, stage=serial.get('b2u', '').splitlines(),
                    items={item: items[item]['status'] for item in ('1', '2', '3')})
    if 'FAIL' in evidence['items'].values() or 'E0 CHECK upgrade-staged FAIL' in evidence['stage']:
        return verdict('FAIL', 'Replacement stage or Step A check failed', **evidence)
    if any(PLAT_MARKER.fullmatch(line)[2].lower() != '80000062'
           for lines in banners.values() for line in lines):
        return verdict('FAIL', 'PLAT reported a different capability word after replacement', **evidence)
    if (not completed or UPGRADE_STAGED not in evidence['stage'] or not all(banners.values()) or
            'NOT-OBSERVED' in evidence['items'].values()):
        return verdict('NOT-OBSERVED', 'Missing replacement, PLAT banner or Step A evidence', **evidence)
    return verdict('PASS', 'Client-free PLAT banner on b3 and b4 and items 1-3 passed', **evidence)


class PoweroffStall(RuntimeError):
    pass


class StepABehavior:
    package_files = PACKAGE
    stage_mouse_tool = False

    def __init__(self, args):
        super().__init__(args)
        self.model_kind = read_model_kind()
        self.steps = {}
        self.step_faults = {}
        self.package_hashes = {}
        self.kit = None
        self.retries = []

    def prepare(self):
        super().prepare()
        medium = Path(self.medium)
        shutil.copyfile(HERE / 'ILEGA.BAT', medium / 'E0LEG.BAT')
        self.stage_stepa_files(medium)

    def stage_stepa_files(self, medium):
        shutil.copyfile(HERE.parent / 'bin' / 'STEPAUX.EXE', medium / 'STEPAUX.EXE')
        if getattr(self.a, 'control', None) in QUIET_CONTROLS:
            shutil.copyfile(HERE.parent / 'bin' / 'IDLE.EXE', medium / 'IDLE.EXE')
            shutil.copyfile(HERE / 'IDLEBAT.BAT', medium / 'IDLEBAT.BAT')
            (medium / 'CTLARM.BAT').write_bytes(
                f'@echo off\r\nset CTLARM={self.a.control} {self.a.control_seconds}\r\n'.encode('ascii'))
        block16 = getattr(self.a, 'block16', None)
        if block16:
            shutil.copyfile(block16, medium / 'PKG' / 'BLOCK16.EXE')
            self.package_hashes['BLOCK16.EXE'] = q.sha256_file(block16)
        if self.a.old_package:
            old = medium / 'OLD'
            old.mkdir()
            for name in PACKAGE:
                shutil.copyfile(self.a.old_package / name, old / name)
            self.old_package_hashes = {name: q.sha256_file(self.a.old_package / name) for name in PACKAGE}
        for path in sorted(self.a.package.rglob('*')):
            if path.is_file():
                self.package_hashes[path.relative_to(self.a.package).as_posix()] = q.sha256_file(path)
        kit = self.a.package.parent / 'KIT.txt'
        if kit.is_file():
            shutil.copyfile(kit, Path(self.dir) / 'KIT.txt')
            self.kit = read_text(Path(self.dir) / 'KIT.txt')

    def debug(self, tag):
        return read_text(Path(self.dir) / f'debugcon-{tag}.log').splitlines()

    def snapshot(self, tag, name, **notes):
        # Take the debug boundary before asking QMP four independent questions.
        lines = len(self.debug(tag))
        model = {}
        for prop in ('reports', 'resets', 'power', 'input_mode'):
            model[prop] = self.model_property(prop)
            if prop == 'reports':
                notes.setdefault('host_time', time.monotonic())
        steps = self.steps.setdefault(tag, {})
        entry = dict(debug_lines=lines, model=model, **notes)
        if name == 'hold':
            steps.setdefault(name, {'attempts': []})['attempts'].append(entry)
        else:
            steps[name] = entry

    def model_property(self, prop, timeout=2):
        try:
            return q.qmp(self.qmp, 'qom-get', {
                'path': '/machine/peripheral/tp', 'property': prop}, timeout=timeout,
                transaction_timeout=timeout)
        except (OSError, q.QmpError) as err:
            return str(err)

    def set_frame(self, frame):
        if self.model_kind != 'touch':
            # The driver's own client drains the model's input queue at its poll rate,
            # slower than the old in-tree client under TCG: wait for room, bounded.
            deadline = time.time() + 6
            while True:
                try:
                    return q.qmp(self.qmp, 'qom-set', {
                        'path': '/machine/peripheral/tp', 'property': 'frame', 'value': frame}, timeout=2)
                except q.QmpError as err:
                    if 'no room' not in str(err) or time.time() > deadline:
                        raise
                    time.sleep(0.1)
        # kind=touch has no frame property: drive its absolute input handler with the
        # first contact (tip is the left button)
        contacts = [part.split(':') for part in frame.split(';')] if frame else []
        events = []
        if contacts:
            _, tip, x, y = contacts[0]      # model's 12-bit units; QEMU absolute is 0..7FFFh
            events += [{'type': 'abs', 'data': {'axis': 'x', 'value': round(int(x) * 0x7fff / 4095)}},
                       {'type': 'abs', 'data': {'axis': 'y', 'value': round(int(y) * 0x7fff / 4095)}}]
            down = tip != '0'
        else:
            down = False
        events.append({'type': 'btn', 'data': {'down': down, 'button': 'left'}})
        return q.qmp(self.qmp, 'input-send-event', {'events': events}, timeout=2)

    def wait_for_report(self, target, timeout):
        start = time.monotonic()
        deadline = start + timeout
        reports = None
        remaining = deadline - time.monotonic()
        while remaining > 0:
            reports = self.model_property('reports', timeout=remaining)
            if type(reports) is int and reports >= target:
                break
            time.sleep(max(0, min(GATE_POLL, deadline - time.monotonic())))
            remaining = deadline - time.monotonic()
        return reports, time.monotonic() - start

    def play_frames(self, tag, name, sequence, anchor_name):
        anchor = self.steps.get(tag, {}).get(anchor_name, {})
        baseline = self.model_property('reports')
        due = time.monotonic()
        hold_until = None
        home_starved = False
        blocked_hold = name == 'hold' and bool(getattr(self.a, 'block16', None))
        frames = []
        error = None
        try:
            for value in sequence:
                if home_starved and value != '':
                    continue
                if not isinstance(value, str):
                    due += value
                    continue
                wake_at = due if hold_until is None else min(due, hold_until)
                delay = wake_at - time.monotonic()
                if delay > 0:
                    time.sleep(delay)
                index = len(frames) + 1
                if hold_until is not None and time.monotonic() >= hold_until:
                    break
                if index == 1:
                    before = baseline
                elif name == 'hold' and index == 2:
                    before = frames[0]['reports']
                else:
                    before = self.model_property('reports')
                submitted_at = time.monotonic()
                self.set_frame(value)
                timeout = None
                if index == 1:
                    timeout = TOUCH_DOWN_TIMEOUT if name == 'hold' else HOME_DOWN_TIMEOUT
                elif name == 'hold' or (index == 2 and value):
                    timeout = JUMP_TIMEOUT if name == 'hold' and index == 2 else REPORT_TIMEOUT
                    if hold_until is not None:
                        timeout = min(timeout, hold_until - time.monotonic())
                if blocked_hold and timeout is not None:
                    timeout = min(timeout, BLOCKER_GATE_TIMEOUT)
                if timeout is None:
                    reports = self.model_property('reports')
                    wait, timed_out = 0, False
                else:
                    # A late read of an earlier nudge cannot acknowledge this frame.
                    target = max(before + 1 if type(before) is int else 1,
                                 baseline + index if type(baseline) is int else 1)
                    reports, wait = self.wait_for_report(target, timeout)
                    timed_out = type(before) is not int or type(reports) is not int or reports < target
                observed_at = time.monotonic()
                frames.append(dict(index=index, frame=value, scheduled_at=due,
                                   submitted_at=submitted_at, host_time=observed_at,
                                   reports_before=before, reports=reports,
                                   wait_ms=round(wait * 1000), gate_timed_out=timed_out,
                                   guest_tick=anchor.get('guest_tick'),
                                   guest_tick_at=anchor.get('host_time')))
                if timed_out and (index == 1 or (index == 2 and (name == 'home' or blocked_hold))):
                    if name == 'hold':
                        break
                    # Skip to HOME's lift so HOLD can start a new contact.
                    home_starved = True
                    due = observed_at
                if name == 'hold':
                    if index == 1:
                        due = observed_at
                        hold_until = observed_at + HOLD_SECONDS
                    else:
                        due = max(due, submitted_at)
                elif index == 2:
                    due = observed_at
            if hold_until is not None:
                time.sleep(max(0, hold_until - time.monotonic()))
        except (OSError, q.QmpError) as err:
            error = str(err)
        self.snapshot(tag, name, frame_error=error, reports_before=baseline, frames=frames)

    def home(self, tag):
        self.play_frames(tag, 'home', HOME, 'position-before-home')

    def hold(self, tag):
        steps = self.steps.get(tag, {})
        number = len(steps.get('hold', {}).get('attempts', [])) + 1
        anchor = f'position-before-hold-{number}'
        self.play_frames(tag, 'hold', HOLD, anchor if anchor in steps else 'position-before-hold')

    def release(self, tag):
        steps = self.steps.get(tag, {})
        attempts = steps.get('hold', {}).get('attempts', [])
        retry = bool(attempts and 'disable' not in steps)
        error = None
        gate = {}
        try:
            before = self.model_property('reports') if retry else None
            self.set_frame('')
            if retry:
                attempt = attempts[-1]
                baseline = attempt['reports_before']
                target = max(before + 1 if type(before) is int else 1,
                             baseline + len(attempt['frames']) + 1 if type(baseline) is int else 1)
                reports, wait = self.wait_for_report(target, JUMP_TIMEOUT)
                gate.update(reports_before=before, reports=reports, wait_ms=round(wait * 1000),
                            gate_timed_out=type(before) is not int or
                            type(reports) is not int or reports < target)
        except (OSError, q.QmpError) as err:
            error = str(err)
        self.snapshot(tag, 'release', frame_error=error, **gate)
        if retry:
            attempts[-1]['release'] = steps['release']

    def wait_off(self, proc, *args, **kwargs):
        if super().wait_off(proc, *args, **kwargs):
            return proc.returncode == 0
        tag = self.boots[-1]
        lines = q.serial_lines(self.serial)
        requested = ('E0 SETUP OK' in lines if tag == 'setup' else
                     f'E0 END {tag}' in lines and 'E0 POWEROFF' in lines)
        if proc.poll() is None and requested:
            try:
                self.shot(f'{tag}-poweroff-stall')
            except (OSError, q.QmpError, ValueError):
                pass
            raise PoweroffStall(f'{tag}: guest stalled during shutdown')
        return False

    def checked_boot(self, tag, boot, *args):
        folder = Path(self.dir)
        backup = folder / 'disk-before-boot.qcow2'
        maximum = 3 if tag == 'setup' else 2
        stalls = 0
        try:
            for attempt in range(1, maximum + 1):
                shutil.copyfile(self.disk, backup)
                self.serial = str(folder / f'serial-{tag}.log')
                try:
                    return boot(*args)
                except Exception as err:
                    stalled = isinstance(err, PoweroffStall)
                    timed_out = tag == 'b2' and 'timed out waiting for guest' in str(err)
                    if not stalled and not timed_out and tag != 'setup':
                        raise
                    if tag in ('setup', 'b1', 'b2') and attempt == 1:
                        self.retries.append(dict(boot=tag, attempt=attempt, reason=str(err)))
                    elif tag not in ('setup', 'b1', 'b2'):
                        raise
                    stalls += int(stalled)
                    suffix = 'stall' if stalled else 'try'
                    saved = f'{tag}-{suffix}{attempt}'
                    if self.boots and self.boots[-1] == tag:
                        self.boots[-1] = saved
                    for prefix in ('serial', 'debugcon', 'qemu', 'accel', 'cmdline'):
                        for path in folder.glob(f'{prefix}-{tag}.*'):
                            path.rename(path.with_name(path.name.replace(f'-{tag}.', f'-{saved}.', 1)))
                    for records in (self.steps, self.probes):
                        if tag in records:
                            records[saved] = records.pop(tag)
                    if attempt == maximum or stalls == 2 or (tag != 'setup' and attempt >= 2):
                        self.retries.append(dict(boot=tag, attempt=attempt, reason=str(err), repeated=True))
                        raise
                    self.note(f'{tag}: retrying from the pre-boot overlay after {err}')
                    backup.replace(self.disk)
        finally:
            backup.unlink(missing_ok=True)

    def leg(self):
        gate = Path(self.medium) / 'PKG'
        b3_markers = ('B3.ON', 'B3R.ON') if self.a.rdcmouse else ('B3.ON',)
        phases = [('b1', 1, ()), ('b2', 2, ('INSTALL.ON',))]
        if self.a.old_package:
            phases.append(('b2u', 5, ('UPGRADE.ON',)))
        diag_markers = ('DIAG.ON',) if self.a.diag else ()
        blocker_markers = ('BLOCKER.ON',) if getattr(self.a, 'block16', None) else ()
        heavy_markers = ('HEAVY.ON',) if getattr(self.a, 'control', None) == 'heavy' else ()
        phases.extend([('b3', 3, b3_markers + diag_markers),
                       ('b4', 4, ('B4.ON',) + diag_markers + blocker_markers + heavy_markers)])
        for tag, number, names in phases:
            markers = [gate / name for name in names]
            try:
                for marker in markers:
                    marker.touch()
                if tag == 'b4' and getattr(self.a, 'control', None) in QUIET_CONTROLS:
                    self.checked_boot(tag, self.quiet_control_boot, tag)
                else:
                    self.checked_boot(tag, self.read_boot, tag, number)
            finally:
                for marker in markers:
                    marker.unlink(missing_ok=True)
        return True

    def quiet_control_boot(self, tag):
        deadline = time.monotonic() + self.a.control_seconds + 240
        proc = self.start(tag)
        next_tap = None
        self.probes[tag] = {'played': []}
        try:
            while proc.poll() is None:
                now = time.monotonic()
                if now >= deadline:
                    raise RuntimeError(f'{tag}: timed out waiting for control shutdown')
                if next_tap is None and any(line.startswith('i2c-trace setup ') for line in self.debug(tag)):
                    self.probe_start = now
                    next_tap = now
                if next_tap is not None and now >= next_tap:
                    tap = {'name': 'tap', 'start_ms': round((now - self.probe_start) * 1000)}
                    self.probes[tag]['played'].append(tap)
                    try:
                        for value in GESTURES['tap']:
                            if isinstance(value, str):
                                self.set_frame(value)
                            else:
                                time.sleep(value)
                    except (OSError, q.QmpError) as err:
                        tap['refused'] = str(err)
                    next_tap = now + 10
                time.sleep(0.2)
            if proc.returncode:
                raise RuntimeError(f'{tag}: QEMU exited with code {proc.returncode}')
        finally:
            self.stop_step_boot(proc)

    def step_watcher(self):
        return i2c.screens.Watcher(self.qmp, self.layout, '9x', self.shots, self.note)

    def step_look(self, watcher, number, phase_started):
        if number == 2 or not phase_started:
            self.wizard_9x(watcher, staging=number == 1)
        else:
            screen = watcher.capture()
            watcher.check_black_screen(screen)
            watcher.check_fatal_exception(screen)

    def step_timeout(self, number):
        return 900 if number == 2 else 1800

    def stop_step_boot(self, proc):
        q.stop_qemu(proc, self.qmp)

    def read_boot(self, tag, number):
        self.probe_start = None
        self.last_search_next = -999
        proc = self.start(tag)
        watcher = self.step_watcher()
        watcher.prefix = tag + '-'
        watcher.copy_dirs = [r'C:\WINDOWS\INF', *self.copy_dirs_9x()]
        start = last_look = time.monotonic()
        seen = 0
        phase_started = False
        try:
            while True:
                lines = q.serial_lines(self.serial)
                for line in lines[seen:]:
                    self.note('guest: ' + line)
                    if line.startswith('E0 BOOT'):
                        watcher.watch_black = True
                    if line.startswith('E0 PHASE'):
                        phase_started = True
                    if line == 'E0 PROBE START':
                        self.probe_start = time.monotonic()
                        screen = watcher.capture()
                        self.probes[tag] = {'played': [], 'size': [screen.w, screen.h] if screen else None}
                        self.snapshot(tag, 'probe-start')
                    elif line.startswith('E0 WANT gesture '):
                        self.gesture(tag, line.split()[3])
                    elif line == 'E0 WANT home':
                        self.home(tag)
                    elif line == 'E0 WANT hold':
                        self.hold(tag)
                    elif line == 'E0 WANT release':
                        self.release(tag)
                    elif line.startswith('E0 LOG-END '):
                        name = line[11:]
                        if name not in POSITION_NAMES and not HOLD_POSITION.fullmatch(name):
                            continue
                        position = position_block(read_text(Path(self.serial)), name)
                        anchor = dict(host_time=time.monotonic(), **position)
                        if name.startswith('position-after-'):
                            anchor.update(reports=self.model_property('reports'),
                                          reports_at=time.monotonic())
                        self.steps.setdefault(tag, {})[name] = anchor
                    elif line.startswith('E0 STEP '):
                        if proc.poll() is None:
                            self.snapshot(tag, line.split()[2])
                seen = len(lines)
                if 'E0 POWEROFF' in lines:
                    if not self.wait_off(proc):
                        raise RuntimeError(f'{tag}: guest shutdown failed')
                    break
                if proc.poll() is not None:
                    if len(q.serial_lines(self.serial)) > seen:
                        continue
                    if number == 2 and watcher.restart_requested and proc.returncode == 0:
                        break
                    raise RuntimeError(f'{tag}: QEMU exited before shutdown ({proc.returncode})')
                now = time.monotonic()
                if now - last_look >= 3:
                    self.step_look(watcher, number, phase_started)
                    last_look = now
                if now - start > self.step_timeout(number):
                    try:
                        self.snapshot(tag, 'timeout')
                        self.shot(f'{tag}-timeout')
                        for k in range(8):
                            reg = q.qmp(self.qmp, 'human-monitor-command',
                                        {'command-line': 'info registers'}, timeout=10)
                            (Path(self.dir) / f'regs-{tag}-{k}.txt').write_text(str(reg), encoding='utf-8')
                            time.sleep(2 if k < 7 else 0)
                        import re as _re
                        text = str(reg)
                        eip = int(_re.search(r'EIP=([0-9a-f]+)', text).group(1), 16)
                        esp = int(_re.search(r'ESP=([0-9a-f]+)', text).group(1), 16)
                        for k, cmd in enumerate((f'x/40i {eip - 48:#x}', f'x/96wx {esp:#x}',
                                                 f'x/24i {eip:#x}', 'info registers -a')):
                            try:
                                dump = q.qmp(self.qmp, 'human-monitor-command',
                                             {'command-line': cmd}, timeout=20)
                            except Exception as err:
                                dump = f'failed: {err}'
                            (Path(self.dir) / f'mem-{tag}-{k}.txt').write_text(str(dump), encoding='utf-8')
                        self.shot(f'{tag}-timeout2')
                    except Exception as err:
                        self.note(f'timeout snapshot failed: {err}')
                    raise RuntimeError(f'{tag}: timed out waiting for guest')
                time.sleep(0.2)
            if number == 5:
                old_debug = self.debug(tag)
                old_caps = [int(match[2], 16) for line in old_debug
                            if (match := PLAT_MARKER.fullmatch(line))]
                if (not old_caps or not all(caps & 0x10 for caps in old_caps) or
                        not any(line.startswith('vxd: Plug and Play start') for line in old_debug)):
                    raise RuntimeError(f'{tag}: the wizard-installed PLAT with the in-tree client did not start')
            require_staging = self.a.old_package or self.a.guest in ('95', '98fe')
            if ('E0 CHECK package-staged FAIL' in lines or
                    (number == 1 and require_staging and 'E0 CHECK package-staged PASS' not in lines) or
                    (number == 5 and UPGRADE_STAGED not in lines) or
                    (number == 3 and 'E0 CHECK rdchid-stage PASS' not in lines) or
                    (number == 3 and getattr(self.a, 'control', None) in QUIET_CONTROLS and
                     'E0 CHECK control-armed PASS' not in lines)):
                raise RuntimeError(f'{tag}: guest phase failed')
            if number == 5 and f'E0 END {tag}' not in lines:
                raise RuntimeError(f'{tag}: guest did not complete the replacement phase')
            return 'E0 CHECK stepa-guest FAIL' not in lines
        except (OSError, q.QmpError):
            if number == 2 and watcher.restart_requested and proc.wait(timeout=30) == 0:
                return
            if not self.exited_after_poweroff(proc):
                raise
        finally:
            if watcher.guest_fault is not None:
                self.step_faults[tag] = str(watcher.guest_fault)
            self.stop_step_boot(proc)

    def finish(self, ended):
        folder = Path(self.dir)
        serial = {tag: read_text(folder / f'serial-{tag}.log') for tag in self.boots}
        debug = {tag: self.debug(tag) for tag in self.boots}
        assessed = dict(serial)
        for tag, fault in self.step_faults.items():
            assessed[tag] = f'{serial.get(tag, "")}\nFATAL-EXCEPTION {fault}\n'
        trace = getattr(self.a, 'trace', False) is True
        blocker = bool(getattr(self.a, 'block16', None))
        control = getattr(self.a, 'control', None)
        if control:
            items = {'2': judge_control(debug.get('b4', []), control,
                                        ended and 'b4' not in self.step_faults,
                                        read_text(folder / 'accel-b4.txt').strip())}
        else:
            items = judge(assessed, debug, self.steps, self.probes, self.model_kind,
                          self.a.rdcmouse, self.a.diag, trace, blocker)
        if self.a.old_package:
            items['4'] = judge_upgrade(serial, debug, items, ended)
        if not control and items['3']['status'] == 'NOT-OBSERVED' and items['1']['status'] == 'PASS':
            items['3']['fallback'] = ('The registered RDCMOU route passed on b4. '
                                      'This establishes delivery after registration and reboot; '
                                      'dynamic recovery on b3 remains unconfirmed.')
        result = dict(guest=self.a.guest, rdcmouse=self.a.rdcmouse, diag=self.a.diag,
                      base=str(self.a.base), package=str(self.a.package),
                      model_kind=self.model_kind, hardware_id=self.pci_id, boots=self.boots,
                      completed=ended, error=self.error,
                      package_sha256=self.package_hashes, kit=self.kit, items=items, steps=self.steps,
                      probes=self.probes, debug=debug, serial=serial, faults=self.step_faults, retries=self.retries)
        if trace:
            result.update(trace=True, release_evidence=False)
        if control:
            result.update(control=control, control_seconds=self.a.control_seconds)
        if blocker:
            result['blocker'] = True
        if self.a.guest in ('95', '98fe'):
            result['wizard_actions'] = self.wizard_actions
        if self.a.old_package:
            result.update(old_package=str(self.a.old_package),
                          old_package_sha256=getattr(self, 'old_package_hashes', {}))
        (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
        for retry in self.retries:
            self.note('retry: ' + json.dumps(retry))
        for item, entry in items.items():
            self.note(f'item {item} {entry["status"]}: {entry["reason"]}')
        if control:
            return items['2']['complete']
        return ended and all(entry['status'] == 'PASS' for entry in items.values())


class StepAReading(StepABehavior, i2c.I2CReading):
    pass


def main(guests=GUESTS, reader=StepAReading, early=False, rig95=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('one',))
    parser.add_argument('--guest', choices=guests, required=True)
    parser.add_argument('--rdcmouse', action='store_true', help='stage RDCMOU before the b3 dynamic load')
    parser.add_argument('--trace', action='store_true', help='read the diagnostic I2C trace')
    parser.add_argument('--diag', action='store_true', help='stage RDCHID at level 2 and capture its b4 boot log')
    parser.add_argument('--block16', type=Path, help='run one HOLD with this Win16 blocker (requires trace kit)')
    parser.add_argument('--control', choices=(*QUIET_CONTROLS, 'heavy'))
    parser.add_argument('--control-seconds', type=int, default=150)
    parser.add_argument('--old-package', type=Path)
    inputs = ('base', 'package', 'work', 'qemu')
    for name in inputs if early else (*inputs, 'e0cm'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--ssdt', type=Path, required=not early)
    parser.add_argument('--port', type=int, default=47400)
    parser.add_argument('--layout', choices=('qwerty', 'dvorak'))
    args = parser.parse_args()
    if args.block16:
        args.block16 = args.block16.resolve()
        args.trace = True
    if args.control:
        if args.guest != '98se' or args.block16 or early:
            parser.error('--control is a standalone Windows 98 SE reading')
        if not 10 <= args.control_seconds <= 600:
            parser.error('--control-seconds must be between 10 and 600')
        args.trace = True
    if args.trace:
        args.diag = True
    if args.diag and (early or args.rdcmouse or args.old_package):
        parser.error('--diag is a standalone Windows 98 SE or Me variant')
    if early and args.rdcmouse and args.ssdt is None:
        parser.error('--rdcmouse requires --ssdt for the named TCH0 device')
    last_port = 65533 if early else 65534
    if not 5900 <= args.port <= last_port:
        parser.error(f'port must be between 5900 and {last_port}')
    args.work = args.work.resolve()
    if not args.work.is_relative_to(HERE.parents[1]) or args.work == HERE.parents[1]:
        parser.error('work must resolve inside the Step A rig')
    if args.work.exists():
        parser.error(f'{args.work} already exists')
    args.qemu = str(args.qemu.resolve())
    if args.ssdt is not None:
        args.ssdt = args.ssdt.resolve()
    args.dev_id, args.pci_class = 0x9d61, 0x0c80
    required = [args.base, Path(args.qemu),
                Path(args.qemu).with_name('qemu-img.exe'), HERE / 'ILEGA.BAT',
                HERE.parent / 'bin' / 'STEPAUX.EXE', *(args.package / name for name in PACKAGE)]
    if early:
        args.pkg = args.package.resolve()
        args.fe = args.guest == '98fe'
        args.capture_95 = args.capture_98 = False
        required.extend(rig95 / name for name in ('E0CM.EXE', 'ILEGA95.BAT'))
        if args.fe:
            required.append(rig95 / 'RDE9X.COM')
    else:
        required.append(args.e0cm)
    if args.ssdt is not None:
        required.append(args.ssdt.resolve())
    if args.control in QUIET_CONTROLS:
        required.extend((HERE / 'IDLEBAT.BAT', HERE.parent / 'bin' / 'IDLE.EXE'))
    if args.block16:
        required.append(args.block16)
    if args.old_package:
        required.extend(args.old_package / name for name in PACKAGE)
    missing = [str(path) for path in required if not path.is_file()]
    if missing:
        parser.error('missing files: ' + ', '.join(missing))
    try:
        reading = reader(args)
    except (OSError, ValueError) as err:
        parser.error(str(err))
    args.work.mkdir(parents=True)
    temp = args.work / 'tmp'
    temp.mkdir()
    for name in ('TEMP', 'TMP', 'TMPDIR'):
        os.environ[name] = str(temp)
    ended = False
    try:
        reading.prepare()
        reading.checked_boot('setup', reading.setup_boot)
        ended = reading.leg()
    except Exception as err:
        reading.error = str(err)
        reading.note(f'error: {err}')
    finally:
        sampler = getattr(reading, 'boot_sampler', None)
        if sampler is not None:
            sampler.join()
    return 0 if reading.finish(ended) else 1


if __name__ == '__main__':
    sys.exit(main())
