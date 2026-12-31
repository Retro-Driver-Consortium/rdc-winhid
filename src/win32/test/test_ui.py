# SPDX-License-Identifier: GPL-2.0-or-later
"""The settings window's host tests (record 0049), and planted faults they
must catch: tui.c for the stores and the devices, tureal.c for the look at the
PC over a made-up registry and drivers, tmonsound.c for the sound of touches, RDCHDEMO.EXE /test for every page and key with pretend devices. --base-only leaves the faults out."""
import argparse
import os
import re
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

import guard

WINDOW = ('uimodel.c', 'uikit.c', 'uiart.c', 'uipages.c', 'uilive.c', 'uiwin.c', 'uidemo.c')
STORES = ('uistore.c', 'uifind.c', 'uimodel.c')
PCS = ('all', 'pad', 'padstick', 'none', 'noright', 'serial', 'nt31', 'nt', 'xp')
# Larger fonts of Windows, and screens too small for the whole window.
SIZES = (('/front=1',), ('/dpi=120',), ('/dpi=144',), ('/work=640x480',), ('/work=560x400',), ('/dpi=120', '/work=640x452'))
# The PCs a planted fault is looked for on.
FEW = ('all', 'nt', 'noright')

# (test, file, text, replacement)
FAULTS = (
    ('stores', 'uistore.c', 'if (found || !(k->flags & UK_SERVICE)) return found;', 'return found;'),
    ('stores', 'uistore.c', '(kind != REG_DWORD && !(binary && kind == REG_BINARY))', 'kind == 99'),
    ('stores', 'uistore.c', 'number(r, key, binary, name, &old, &type);', '(void)old;'),
    ('stores', 'uistore.c', 'else if (value == UI_UNSET && !(k->flags & UK_SERVICE)) {',
     'else if (value == UI_UNSET) {'),
    ('stores', 'uistore.c', 'if (field == PADSET_MIDDLE && value && s->place == PADSET_RDCHID)', 'if (0)'),
    ('stores', 'uistore.c', 'k[1].flags & UK_OVER && read_key', '0 && read_key'),
    ('stores', 'uistore.c', '} else if (k->flags & UK_OVER && !number', '} else if (0 && !number'),
    ('stores', 'uistore.c', 'return modern ? UI_IMAGE_SMB | UI_IMAGE_HIDI :', 'return 0 ? 0 :'),
    ('stores', 'uistore.c', 'rc = save_key(r, k, s, field);\n        if (rc != ERROR_SUCCESS) return rc;',
     'rc = save_key(r, k, s, field);\n        if (rc != ERROR_SUCCESS) continue;'),
    ('stores', 'uistore.c', 'if (t.old[f].type == REG_NONE) {', 'if (0) {'),
    ('stores', 'uistore.c', 'if (f == TRIAL_FIELDS) rc = remove_value', 'rc = remove_value'),
    ('real', 'uistore.c', 'return old || now;', 'return 1;'),
    ('real', 'uireal.c', 'if (s->kind != US_USER && ui_mixed(m)) {\n        if (!held)', 'if (0) {\n        if (!held)'),
    ('real', 'uimodel.c', 'if (s->kind != US_USER && ui_mixed(m)) {', 'if (0 && ui_mixed(m)) {'),
    ('stores', 'uistore.c', 'if (field == U_WLINES && value > 20) value = 20;', ';'),
    ('stores', 'uistore.c', 'if (field != U_WLINES || m->system.minor >= 10) return ERROR_SUCCESS;',
     'return ERROR_SUCCESS;'),
    ('stores', 'uistore.c', 'if (k->flags & UK_SERVICE) above(k, path);', 'if (0) above(k, path);'),
    ('stores', 'uistore.c', 'if (!*baud || *baud > 115200', 'if (!*baud'),
    ('stores', 'uifind.c', 'return !(r->reason & RDCH_ST_R_BINDING_REFUSED);', '(void)r;\n    return 1;'),
    ('stores', 'uifind.c', 'model->store[i].serial_only = serial && !other;',
     'model->store[i].serial_only = serial != 0;'),
    ('stores', 'uifind.c', 'int area = d->kind == UD_PAD ||', 'int area = 1 ||'),
    ('stores', 'uifind.c', 'if (r->cal_valid) model->store[store].calibrated = 1;', ';'),
    ('stores', 'uifind.c', 'if (model->devices + (kind != UD_GENERAL) >= UI_DEVICES)',
     'if (model->devices >= UI_DEVICES)'),
    ('stores', 'uifind.c', 'if (b->now[f] != b->loaded[f]) s->now[f] = b->now[f];', ';'),
    ('stores', 'uifind.c', 'if (b->now[f] != b->loaded[f]) s->now[f] = b->now[f];', 's->now[f] = b->now[f];'),
    ('stores', 'uifind.c', 'if (b->force[f] && s->differs[f]) s->force[f] = 1;', ';'),
    ('stores', 'uimodel.c', '(field == PADSET_SPEED || field == PADSET_SCROLLSPEED)) return 0;', '0) return 0;'),
    ('window', 'uiwin.c', 'if (ui_direction(f) && ui_edited(s, f)) turned |= 1U << i;',
     'if (ui_direction(f) && s->now[f] != s->loaded[f]) turned |= 1U << i;'),
    ('stores', 'uifind.c', 'if (model->foreign || !(facts->helper', 'if (!(facts->helper'),
    ('stores', 'uifind.c', 'facts->native64 ? UR_MACHINE64 : UR_MACHINE, image, UK_CREATE', 'UR_MACHINE, image, UK_CREATE'),
    ('stores', 'uimodel.c', 'if (field == U_TAPTIME && s->place == PADSET_RDCHID) return 300;', ';'),
    ('stores', 'uimodel.c', 'if (field == PADSET_EDGE && number == 1 && s->place == PADSET_RDCHID) return standard;', ';'),
    ('real', 'uireal.c', '            !cf_join(path, path, "Device Parameters")) continue;',
     '            0) continue;'),
    ('real', 'uireal.c', 'if (hardware) add_key(&facts.game_key, hardware, 1);', ';'),
    ('real', 'uireal.c', '        installed_keys();\n        /*', '        /*'),
    ('real', 'uireal.c', 'if (trials_held || !own_trial()) return;', 'own_trial();'),
    ('real', 'uimodel.c', 'if (back < 0 || s->loaded[f] == old[f]) continue;', 'if (s->loaded[f] == old[f]) continue;'),
    ('stores', 'uimodel.c', '(a->device || a->place == b->place)', 'a->place == b->place'),
    ('stores', 'uimodel.c', ' && (ui_edited(s, U_XMIN) || ui_edited(s, U_XMAX)))', ')'),
    ('stores', 'uistore.c', 's->differs[U_WLINES] = value != other;', ';'),
    ('real', 'uireal.c', 'if (one > 0 || m->store[i].noted == 1) m->store[i].ask = 1;', ';'),
    ('real', 'uireal.c', 'if (!got) return error != ERROR_BUSY &&', 'if (!got) return 1 ||'),
    ('real', 'uireal.c', 'caps->wMid != vid || caps->wPid != pid', '0'),
    ('real', 'uireal.c', 'if (!first) ui_carry_over(m, &before);', ';'),
    ('real', 'uireal.c', '    if (rc == ERROR_SUCCESS) log_waits[n] = 1;', '    ;'),
    ('sound', 'monsound.c', 'r->period == head.period', '1'),
    ('sound', 'monsound.c', 'r->generation == row.generation && ', ''),
    ('sound', 'monsound.c', '(row.kind != RDCH_LV_KIND_SCREEN && row.kind != RDCH_LV_KIND_PEN)', '0'),
    ('sound', 'monsound.c', 'if (t->row[k].source != source || t->row[k].seen)', 'if (1)'),
    ('window', 'uiwin.c', 'if (id != ID_TREE && find_item(id, value)) into_view(find_item(id, value));', ';'),
    ('real', 'uimodel.c', 'if (s->kind == US_TOUCH) ui_whole_axes(s);', ';'),
    ('window', 'uiwin.c', 'if (win.ask_left <= 0) ask_end(0);', 'if (win.ask_left <= 0) ask_end(1);'),
    ('window', 'uimodel.c', '        s->now[f] = old[f];', '        ;'),
    ('window', 'uiwin.c', 'if (key != VK_SPACE || !s) return 0;', 'if (key != VK_RETURN || !s) return 0;'),
    ('window', 'uiwin.c', 'case VK_END: position = steps; break;', 'case VK_END: position = steps - 1; break;'),
    ('window', 'uimodel.c', 'if (s->now[U_XMIN] == s->now[U_XMAX] &&', 'if (0 &&'),
    ('window', 'uipages.c', '"Drag &lock"', '"Drag lo&ck"'),
    ('window', 'uiwin.c', 'if (faults()) return 0;', 'if (0 && faults()) return 0;'),
    ('window', 'uiwin.c', '        if (!half) continue;', '        if (half < 5) continue;'),
    ('window', 'uimodel.c', 'ui_edited(s, f)) s->half = 1;', 'ui_edited(s, f)) s->half = 0;'),
    ('window', 'uiwin.c', '        i = find_item(win.drag, 0);', '        i = find_item(win.focus, 0);'),
    ('window', 'uimodel.c', 'if ((field == U_HOLD || field == U_PENHOLD) && !s->now[U_HOLDTIME]) return 0;', ';'),
    ('window', 'uimodel.c', 'if (m->log_now[k] == m->log_loaded[k]) continue;', 'if (k) continue;'),
    ('window', 'uimodel.c', '    s->now[U_LOGLEVEL] = m->log_now[driver];', '    ;'),
    ('window', 'uiwin.c', 'ASK_SECONDS 15', 'ASK_SECONDS 14'),
    ('window', 'uiwin.c', '    default: return;\n    }\n    for (at += by;', '    }\n    for (at += by;'),
    ('window', 'uiwin.c', 'if (win.view.page == P_START) focus_on(ID_OK, 0);', ';'),
    ('window', 'uiwin.c', 'high = (high - frame) / line * line + frame;', ';'),
    ('window', 'uiwin.c', 'if (!forget_old(s) && keep) {', 'if (0) {'),
    ('window', 'uipages.c', 'while (from > start && (from[-1]', 'while (0 && (from[-1]'),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--watcom', required=True, type=Path)
    parser.add_argument('--temp-root', required=True, type=Path)
    parser.add_argument('--base-only', action='store_true')
    parser.add_argument('--only', choices=('stores', 'real', 'sound', 'window'))
    args = parser.parse_args()
    watcom = args.watcom.resolve()
    client = Path(__file__).resolve().parents[1]
    src = client.parent
    tools = watcom / 'binnt64' if (watcom / 'binnt64/wcl386.exe').is_file() else watcom / 'binnt'
    # wrc and other parts may be in the older folder alone
    env = dict(os.environ, WATCOM=str(watcom),
               INCLUDE=os.pathsep.join(str(watcom / part) for part in ('h/nt', 'h')),
               PATH=os.pathsep.join((str(tools), str(watcom / 'binnt'), os.environ['PATH'])))

    with TemporaryDirectory(prefix='ui-', dir=args.temp_root.resolve()) as folder:
        work = Path(folder)
        # The files name each other by where they stand.
        win32 = work / 'src/win32'
        ui = win32 / 'ui'
        shutil.copytree(client / 'ui', ui)
        shutil.copytree(client / 'icons', win32 / 'icons')
        monitor = win32 / 'rdchmon'
        shutil.copytree(client / 'rdchmon', monitor, ignore=shutil.ignore_patterns('nt31', '*.py'))
        for name in ('padmodel.h', 'padmodel.c', 'touchsound.h', 'winregdword.h', 'client.h', 'report.h',
                     'privacy.h'):
            shutil.copy(client / name, win32)
        for name in ('calcli', 'store', 'test'):
            (win32 / name).mkdir()
        for name in ('calcli/calcore.h', 'calcli/calstat.h', 'calcli/callink.h', 'store/winapi.h', 'test/tureal.c',
                     'test/treg.inc'):
            shutil.copy(client / name, win32 / name)
        shutil.copytree(src / 'include', work / 'src/include')
        (work / 'src/vxd').mkdir()
        shutil.copy(src / 'vxd/vxdslot.h', work / 'src/vxd')
        core = src / 'core'
        (work / 'src/core').mkdir()
        shutil.copytree(core / 'store', work / 'src/core/store', ignore=shutil.ignore_patterns('test'))
        includes = ['-i=' + str(path) for path in
                    (ui, win32, work / 'src/include', core / 'diag', core / 'status', core / 'store')]
        base = ['-zq', '-bt=nt', '-wx']

        def command(*line, **more):
            subprocess.run([str(part) for part in line], cwd=work, env=env, check=True, **more)

        gone = [f'{name}: {site}' for test, name, site, _ in FAULTS
                if ((monitor if test == 'sound' else ui) / name).read_text(encoding='ascii').count(site) != 1]
        if gone:
            raise SystemExit('Expected one site each for the planted faults:\n' + '\n'.join(gone))
        stand_ins = guard.build(watcom, work)

        def stores(strict):
            command(tools / 'wcl386.exe', *base, '-l=nt', *strict, *includes, '-fe=tui.exe',
                    client / 'test/tui.c', *(ui / name for name in STORES), win32 / 'padmodel.c',
                    stand_ins, 'user32.lib', 'advapi32.lib', capture_output=not strict)
            guard.check(work / 'tui.exe')
            result = subprocess.run([work / 'tui.exe'], cwd=work, capture_output=True, text=True,
                                    timeout=60)
            return result.returncode, result.stdout

        def real(strict):
            command(tools / 'wcl386.exe', *base, '-l=nt', *strict, *includes, '-i=' + str(core / 'calib'),
                    '-fe=tureal.exe', win32 / 'test/tureal.c', *(ui / name for name in STORES),
                    win32 / 'padmodel.c', core / 'status/rdchlive.c', core / 'status/rdchreload.c',
                    core / 'diag/rdchdiag.c', stand_ins, 'user32.lib', 'advapi32.lib', capture_output=not strict)
            guard.check(work / 'tureal.exe')
            result = subprocess.run([work / 'tureal.exe'], cwd=work, capture_output=True, text=True,
                                    timeout=60)
            return result.returncode, result.stdout

        def sound(strict):
            command(tools / 'wcl386.exe', *base, '-l=nt', *strict, *includes, '-i=' + str(core / 'calib'),
                    '-fe=tsound.exe', monitor / 'test/tmonsound.c', core / 'status/rdchlive.c',
                    core / 'diag/rdchdiag.c', stand_ins, 'user32.lib', 'advapi32.lib', capture_output=not strict)
            guard.check(work / 'tsound.exe')
            result = subprocess.run([work / 'tsound.exe'], cwd=work, capture_output=True, text=True,
                                    timeout=60)
            return result.returncode, result.stdout

        def window(strict, pcs, sizes=()):
            command(tools / 'wcl386.exe', *base, '-l=nt_win', *strict, *includes, '-fe=demo.exe',
                    *(ui / name for name in WINDOW), core / 'status/rdchlive.c', win32 / 'padmodel.c',
                    stand_ins, 'user32.lib', 'gdi32.lib', capture_output=not strict)
            guard.check(work / 'demo.exe')
            said, failed = '', 0
            for pc, *size in [(pc,) for pc in pcs] + [(pc, *size) for size in sizes for pc in FEW]:
                report = work / (pc + '.txt')
                report.unlink(missing_ok=True)
                result = subprocess.run([work / 'demo.exe', '/pc=' + pc, '/look=98', *size, '/test=' + str(report)],
                                        cwd=work, timeout=120)
                failed |= result.returncode
                said += ' '.join(size) + ' ' if size else ''
                if report.is_file() and 'checks' in report.read_text(encoding='ascii'):
                    said += report.read_text(encoding='ascii')
                    if '/front=1' in size and ' in front: ' not in report.read_text(encoding='ascii'):
                        failed = 1
                        said += pc + ': FAIL: the window did not get the keyboard\n'
                else:
                    failed = 1
                    said += pc + ': no report\n'
            return failed, said

        def layout(size):
            """No text is longer than its place or stands over another."""
            pictures = work / 'pictures'
            pictures.mkdir(exist_ok=True)
            wrong = []
            for pc in FEW:
                subprocess.run([str(work / 'demo.exe'), '/pc=' + pc, '/look=98', *size, '/pictures=' + str(pictures)],
                               cwd=work, timeout=120, check=True)
                pages = {}
                for line in (pictures / (pc + '.txt')).read_text(encoding='latin-1').splitlines():
                    if line.count('\t') >= 6:
                        page, *box, text = line.split('\t', 6)
                        pages.setdefault(page, []).append((*map(int, box), text))
                if len(pages) < 10:
                    raise SystemExit(f'{pc}: only {len(pages)} pages drawn')
                for page, texts in pages.items():
                    for i, (x, y, w, h, room, text) in enumerate(texts):
                        if room and w > room:
                            wrong.append(f'{page}: cut by {w - room}: {text}')
                        for x2, y2, w2, h2, _, other in texts[:i]:
                            if (text.strip() and other.strip() and x < x2 + w2 and x2 < x + w and
                                    y + 1 < y2 + h2 - 1 and y2 + 1 < y + h - 1):
                                wrong.append(f'{page}: {text!r} over {other!r}')
            if wrong:
                raise SystemExit('\n'.join(wrong))
            print(f"Layout {' '.join(size)}: no text cut or over another".replace(' :', ':'))

        for part, run in (('stores', lambda: stores(['-we'])), ('real', lambda: real(['-we'])),
                          ('sound', lambda: sound(['-we'])), ('window', lambda: window(['-we'], PCS, SIZES))):
            if args.only not in (None, part):
                continue
            code, said = run()
            print(said, end='')
            if code:
                raise SystemExit('the settings window test failed')
        if args.only in (None, 'window'):
            for size in ((), ('/dpi=120',), ('/dpi=144',)):
                layout(size)
        if args.base_only:
            return
        runs = {'stores': stores, 'real': real, 'sound': sound}
        missed = []
        for test, name, site, replacement in FAULTS:
            if args.only not in (None, test):
                continue
            path = (monitor if test == 'sound' else ui) / name
            source = path.read_text(encoding='ascii')
            path.write_text(source.replace(site, replacement), encoding='ascii')
            try:
                code, said = window([], FEW, SIZES[4:5]) if test == 'window' else runs[test]([])
            except subprocess.TimeoutExpired:
                code, said = 0, 'time over'     # no check said so
            path.write_text(source, encoding='ascii')
            # A crash, or the guard's end, is not a check that failed.
            if not code or not re.search(r'^FAIL|\b[1-9]\d* faults', said, re.M):
                missed.append(f'Planted fault not caught in {name}: {site}')
                print(missed[-1], flush=True)
                continue
            print(f'Rejected planted fault in {name}: {site.splitlines()[0].strip()}', flush=True)
        if missed:
            raise SystemExit(f'{len(missed)} planted faults not caught')


if __name__ == '__main__':
    main()
