#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""What the events-*.log files of a --removals series show (issue 0012).

  events9x.py FOLDER...

For each start: whether its restart came, and how long after the marker E0
POWEROFF, which is written just before the program that asks for it is started;
and in which samples one after the other Windows' MSGSRV32 had events waiting.
A sample is one moment: between two of them the events can have gone and new
ones come. "Windows ended" is a clean end of the
emulator after the request, which the host did not ask for: the guest reset the
machine or switched it off, and which of the two is not in the log. The fault of
the issue is that it does neither. Samples can end before the restart: that is said, and leaves the
start open when its restart did not come. The last line counts both, the starts
whose restart did not come and those that leave something open; the exit code is
1 for the second alone. Samples that leave a hole of more than GAP seconds between the
begin of the start and its end say so, and the start counts as open. Only a
start that is not open is a reading; one that is open is read by hand, with its
serial log, or not at all. The checks
are made again from the saved serial logs, with the runner beside this file: the
result.json of an older runner may have read System Restore at the end of the
start and not at its begin."""
import contextlib
import io
import json
import math
import re
import sys
from pathlib import Path

GAP = 5
LONG = 10                   # shorter stretches of samples with events are only counted


def read(text, tag):
    """The restart and the waiting events are told apart: a start that never
    asked for its restart still has its samples."""
    rows = [(float(a), b) for a, b in re.findall(r'^([0-9.]+) (.*)$', text, re.M)]
    marks = [(t, x[5:]) for t, x in rows if x.startswith('mark ')]
    names = [x for _, x in marks]
    out = {'tag': tag, 'waiting': 'not known', 'open': True}
    ends = [(t, x) for t, x in rows if x in ('forced', 'timeout') or x.startswith('exit ')]
    out['forced'] = any(x == 'forced' for _, x in ends)     # also of a second try, in the same file
    asked = [t for t, x in marks if x == 'E0 POWEROFF']
    # The last try asked for it, and the run ended before it came or its limit was over, or its end is not in the log.
    done = [k for k, (_, x) in enumerate(rows) if x in ('forced', 'timeout') or x.startswith('exit ')]
    if not done or done[-1] != len(rows) - 1:       # the log stops without an end
        done.append(None)
    last = rows[done[-2] + 1 if len(done) > 1 else 0:]
    out['cut'] = (any(x == 'mark E0 POWEROFF' for _, x in last) and not out['forced']
                  and (done[-1] is None or rows[done[-1]][1] != 'exit 0'))
    begun = [t for t, x in marks if x == f'E0 BEGIN {tag}']
    # While the host keeps the memory the guest stands still: that is no time and no hole.
    held = list(zip([t for t, x in rows if x == 'held'], [t for t, x in rows if x == 'goes on']))
    halted = lambda a, b: sum(max(0, min(b, d) - max(a, c)) for c, d in held)
    if len(begun) != 1 or len(ends) > 1:
        out['restart'] = 'not one whole start'
        return out
    end, how = ends[0] if ends else (rows[-1][0], None)
    if len(asked) > 1 or names.count(f'E0 END {tag}') > 1:
        out['restart'] = 'not one whole start'
    elif how is None:
        out['restart'] = 'not known: the end was not recorded'
    elif not asked:
        # A run cut by its own time limit had not read the guest's last lines.
        out['restart'] = 'not known: the time limit of the run' if how == 'timeout' else f'was never asked for ({how})'
    else:
        after = out['after'] = end - asked[0] - halted(asked[0], end)
        if after < 0:
            out['restart'] = 'before it was asked for'
        elif how == 'forced':
            # The runner writes it when its own limit is over, not this reader.
            out['restart'] = 'did not come'
        elif how != 'exit 0':
            out['restart'] = f'the run ended with {how}'
        else:
            out['restart'] = 'Windows ended'
        # A batch that failed asks for the restart too, without its end marker.
        out['whole'] = f'E0 END {tag}' in names
        if not out['whole']:
            out['restart'] += ' (the batch did not get to its end)'
    samples = [(t, int(x[7:])) for t, x in rows if x.startswith('events ') and t <= end]
    request = next((k for k, (_, x) in enumerate(rows) if x == 'mark E0 POWEROFF'), None)
    # The place of the marker is when the host read it: the last sample can be younger than the request itself.
    after_request = '; no sample after the host had read the marker of the request'
    if not samples:
        out['waiting'] += after_request if request is not None else ''
        return out
    # Each stretch of samples with events, as the places in the log of its first
    # one, of the last one without before it, and the times of its last one and
    # of what ended it. The markers were read before and after each sample. A
    # hole ends a stretch: what was in it is not known.
    stretches, open_, quiet, last = [], None, None, None
    holes, before_hole = [], None
    for k, (t, x) in enumerate(rows):
        if not (x.startswith('events ') and t <= end):
            continue
        if last is not None and t - rows[last][0] - halted(rows[last][0], t) > GAP:
            holes.append((last, k))
            before_hole = last
            if open_:
                stretches.append((*open_, last, t, 'and then a hole'))
            open_, quiet = None, None
        if int(x[7:]):
            open_ = open_ or (k, quiet, before_hole)
        else:
            if open_:
                stretches.append((*open_, last, t, 'and then none'))
            open_, quiet = None, k
        last = k
    ending = end - rows[last][0] - halted(rows[last][0], end) > GAP
    if ending:
        holes.append((last, len(rows)))
    if open_:
        stretches.append((*open_, last, end, 'and then a hole' if ending else 'to the last sample'))
    told = []
    for first, quiet, hole, final, over, how in stretches:
        seen = rows[final][0]
        low = seen - rows[first][0] - halted(rows[first][0], seen)
        # The earliest it can have begun: after the last sample without, else after
        # the last one before the hole, else with the start itself.
        begin = rows[quiet][0] if quiet is not None else rows[hole][0] if hole is not None else begun[0]
        high = over - begin - halted(begin, over)
        beside = quiet is None or how == 'and then a hole'
        if high < LONG and not beside:
            continue
        count = sum(x.startswith('events ') for _, x in rows[first:final + 1])
        told.append(f'in {count} samples over {low:.0f} s, ' + ('' if beside else f'at most {math.ceil(high)} s, ') + how)
        if how == 'to the last sample':
            # The marker read before that sample is the last step it is shown in.
            told[-1] += ' (after "%s")' % [x[5:] for _, x in rows[:final] if x.startswith('mark ')][-1]
        if quiet is None:
            told[-1] += ', its begin not known: ' + ('nothing was read just before' if hole is not None else 'the first sample has events')
            continue
        # It began between the two; a marker read right after a sample can have
        # been written before it, so the reads after both count to the gap.
        done = next((k for k, (_, x) in enumerate(rows) if k > first and (x == 'read' or x.startswith('events '))), None)
        if done is None or rows[done][1] != 'read':     # how far the reads of that sample went is not known
            told[-1] += f', begun after "{[x[5:] for _, x in rows[:quiet] if x.startswith("mark ")][-1]}" or after a later step'
            continue
        before = [x[5:] for _, x in rows[:quiet] if x.startswith('mark ')][-1]
        within = [x[5:] for _, x in rows[quiet:done] if x.startswith('mark ')]
        told[-1] += f', begun after "{before}"' + (' or after ' + ', '.join(f'"{x}"' for x in within) if within else '')
    late = samples[0][0] - begun[0] - halted(begun[0], samples[0][0])
    some = sum(n > 0 for _, n in samples)
    out['waiting'] = (f'in {some} of {len(samples)} samples' + (': ' + '; before that '.join(reversed(told)) if told else
                                                                f', none {LONG} s after the first of its row') if some else 'no') + (
        f'; NOT KNOWN for the first {late:.0f} s' if late > GAP else '')
    for a, b in holes:
        till = rows[b][0] if b < len(rows) else end
        mark = [x[5:] for _, x in rows[:a] if x.startswith('mark ')][-1]
        out['waiting'] += f'; NOT KNOWN for {till - rows[a][0] - halted(rows[a][0], till):.0f} s after "{mark}"'
    unread = request is not None and last < request
    if unread:
        out['waiting'] += after_request
    out['open'] = not ends or bool(holes) or late > GAP or unread and out['restart'] != 'Windows ended'
    return out


TAGS = [f'c{way}{n}' for n in range(1, 6) for way in ('in', 'out')]


def again(folder, result):
    """The checks of a series, made now from its serial logs."""
    import run_usbtouch9x
    with contextlib.redirect_stdout(io.StringIO()):
        run_usbtouch9x.finish(folder, result, save=False)
    return result['checks']


def series(folder, checked=again):
    """(lines, how many starts leave something open, how many did not restart,
    how many were asked to and were ended by something else) of one series."""
    folder = Path(folder)
    result = folder / 'result.json'
    whole = json.loads(result.read_text()) if result.is_file() else {}
    found = checked(folder, whole) if whole else {}
    checks = {k: v['status'] for k, v in found.items()}
    control = whole.get('control')
    tries = whole.get('starts') or {}
    text = {tag: (folder / f'events-{tag}.log').read_text() for tag in ['inbox', *TAGS, 'cend']
            if (folder / f'events-{tag}.log').is_file()}
    lines, unknown, stopped, cut = [], 0, 0, 0
    if control not in (True, False):
        lines.append('it is not known whether this series ran Setup')
        unknown += 1
    for tag, after in zip(TAGS, [*TAGS[1:], 'cend']):
        if tag not in text:
            lines.append(f'{tag}: no log')
            unknown += 1
            continue
        got = read(text[tag], tag)
        what = 'no Setup in it (no file, load entry or record of RDC found)' if control else 'installation' if tag.startswith('cin') else 'removal'
        proven = checks.get(f'{tag}.no-setup' if control else f'{tag}.setup') == 'PASS'
        restore = found.get(f'{tag}.system-restore', {}).get('detail') or 'not read'
        came = text.get(after, '') + ''.join(p.read_text() for p in folder.glob(f'events-{after}-try*.log'))
        up = bool(re.search(rf'^[0-9.]+ mark E0 BEGIN {after}$', came, re.M))
        stopped += got['forced']
        cut += got['cut']
        once = tries.get(tag) == 1      # an earlier try is not read here
        unknown += (not once or got['restart'] not in ('Windows ended', 'did not come') or got['open'] or not proven
                    or not up or checks.get(f'{tag}.system-restore') != 'PASS')
        lines.append(f"{tag}: {what}, {'shown' if proven else 'NOT SHOWN'}; the end of the emulator after the marker before "
                     f"the restart: {got['restart']}{' %.0f s' % got['after'] if 'after' in got else ''}; next start "
                     f"{'came up' if up else 'not seen'}{'' if once else '; MORE THAN ONE TRY, or not known'}; System Restore as it began: {restore}; events waiting: {got['waiting']}")
    # A try that ended without its end marker, before the one read above.
    for path in sorted(folder.glob('events-*-try*.log')):
        tag = path.name[7:].split('-')[0]
        got = read(path.read_text(), tag)
        stopped += got['forced']
        cut += got['cut']
        lines.append(f"{path.stem[7:]}: an earlier try; the restart: {got['restart']}{' %.0f s' % got['after'] if 'after' in got else ''}; events waiting: {got['waiting']}")
    # The first start and the last one are no installation and no removal, but they are asked to restart as well.
    for tag in ('inbox', 'cend'):
        if tag not in text:
            lines.append(f'{tag}: no log')
            unknown += tag == 'inbox'               # cend is counted with the start before it
            continue
        got = read(text[tag], tag)
        stopped += got['forced']
        cut += got['cut']
        once = tries.get(tag) == 1
        clean = not control or checks.get(f'{tag}.no-setup') == 'PASS'
        unknown += got['restart'] not in ('Windows ended', 'did not come') or got['open'] or not once or not clean
        lines.append(f"{tag}: {'' if once else 'MORE THAN ONE TRY, or not known; '}{'' if clean else 'without Setup NOT SHOWN; '}the restart: {got['restart']}{' %.0f s' % got['after'] if 'after' in got else ''}; events waiting: {got['waiting']}")
    return lines, unknown, stopped, cut


def main(folders):
    unknown = 0
    for folder in folders:
        lines, some, stopped, cut = series(folder)
        unknown += some
        for line in lines:
            print(Path(folder).name, line)
        print(Path(folder).name, 'starts whose restart did not come:', stopped,
              '- asked to restart, but the run ended first or its end was not recorded:', cut, '- starts that leave something open:', some)
    return 1 if unknown or not folders else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
