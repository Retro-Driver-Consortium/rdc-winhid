# SPDX-License-Identifier: GPL-2.0-or-later
"""The 16-bit exports of the seven editions RDCHDI.EXE runs on.

    python -I win16exports.py --media <folder of images> --work <empty folder>
        [--sevenzip <path to 7z>] [--out <folder>]

RDCHDI.EXE binds every routine it calls by ordinal in SETUPX, KERNEL and
USER (rdchdi.allow), and a system whose module lacks one refuses to load it
(record 0033 section 11; the approach of rdc-usb-windows's
scripts/gap/win16exports.py). For SETUPX.DLL, KRNL386.EXE and USER.EXE of
each edition of record 0033 section 3.2 this reads every ordinal the file's
entry table defines and the name its name tables give it (ne16.py), and
writes into --out (default: this folder):

  win16-exports.csv        module,ordinal,<one column per edition>: each
                           module (its NE module name in lower case) and
                           each ordinal any edition defines (#n), the name
                           that edition's file gives it ("-" for none),
                           else "missing".
  win16-exports-files.csv  each file read: edition, file, size, SHA-256 and
                           where it was taken from.

Each image is found by its file name under --media and refused when its
SHA-256 is not the one below (the values rdc-usb-windows's
scripts/gap/media.py records for the same images). A file is taken from the
cabinets the edition is installed from (WIN95_<n>.CAB, WIN98_<n>.CAB,
BASE<n>.CAB, PRECOPY<n>.CAB of its setup folder; MINI.CAB, setup's own
starting set, is not read), and two copies that differ stop the read.
Windows 95 OSR2.1 (4.03.1212) is OSR2 with the USB supplement, whose
WDMUSB.EXE replaces KRNL386.EXE: its column is OSR2's files with that
one taken from the supplement. Nothing is run from the media; 7-Zip only
unpacks. A read that fails is never taken as an absence: the script stops
with the reason and writes no table. --work is emptied of what the script
put there when it ends.
"""

import argparse
import csv
import hashlib
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ne16  # noqa: E402

FILES = ['SETUPX.DLL', 'KRNL386.EXE', 'USER.EXE']

# column, image, SHA-256, setup folder
ISOS = [
    ('95 RTM', 'win95-rtm-oem.iso',
     '4cf4dc217b52338482d4a50997ac107abe63156bfe00bc65998124d265bcbace',
     'win95'),
    ('95 OSR2', 'win95-osr2-4.00.1111.iso',
     'b4f39760e99b1f53d8de40bc1485463b91684a17265d89366fc5227cc1d99900',
     'win95'),
    ('95 OSR2.5', 'win95-osr2.5-4.03.1216-en.iso',
     '493212b2a3cd391269e55a8fde5ee0a35e29ddece4b5910ec49df69ab62f5e26',
     'win95'),
    ('98 FE', 'win98fe-retail.iso',
     'd8cc13d94cc749bb2ea55df9e612c4fa989cc132b9873293f498760c8ddbc69b',
     'win98'),
    ('98 SE', 'win98se-4.10.2222.iso',
     'c048c31e414e3fe4fec1cdbba42c62452f7df5e9f3afd62464823de4def7f584',
     'win98'),
    ('Me', 'winme-4.90.3000-oem.iso',
     'aa7b36e0249e3fe4f100a976a98d2e06f94635cbd6b247610001a4f37ccb67c4',
     'win9x'),
]
SUPP = ('95 OSR2.1', '95 OSR2', 'win95-osr2.1-usbsupp.exe',
        '5da31d0b26a0fb73cacaaa14a3cef0e828b3110b1c67f7a447081c0237370e8d',
        'WDMUSB.EXE')
COLUMNS = ['95 RTM', '95 OSR2', '95 OSR2.1', '95 OSR2.5', '98 FE', '98 SE',
           'Me']

READ_CABS = re.compile(r'^(WIN(?:95|98)_\d+|BASE\d+|PRECOPY\d+)\.CAB$',
                       re.IGNORECASE)


class ReadError(Exception):
    pass


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def run7z(sz, args, what):
    try:
        r = subprocess.run([sz] + args, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, stdin=subprocess.DEVNULL)
    except OSError as e:
        raise ReadError('7-Zip could not be started for %s: %s' % (what, e))
    if r.returncode != 0:
        err = r.stderr.decode('latin-1', 'replace').strip()
        raise ReadError('7-Zip exit code %d on %s%s' % (
            r.returncode, what, (': ' + err.splitlines()[0]) if err else ''))
    return r.stdout.decode('latin-1', 'replace')


def list7z(sz, path, what):
    out = run7z(sz, ['l', '-slt', path], what)
    files = []
    cur = {}
    started = False
    for line in out.splitlines() + ['']:
        if line == '----------':
            started = True
            cur = {}
        elif not line.strip():
            if started and 'Path' in cur and cur.get('Folder') != '+' and \
                    not cur.get('Attributes', '').startswith('D'):
                files.append(cur['Path'])
            cur = {}
        elif ' = ' in line:
            k, v = line.split(' = ', 1)
            cur[k] = v
    if not files:
        raise ReadError('the listing of %s holds no file' % what)
    return files


def find(media, name, want):
    for dirpath, _, names in os.walk(media):
        if name in names:
            p = os.path.join(dirpath, name)
            got = sha256_file(p)
            if got != want:
                raise ReadError('%s has SHA-256 %s, expected %s'
                                % (p, got, want))
            return p
    raise ReadError('%s not found under %s' % (name, media))


def expand_one(sz, archive, member, tmp, what):
    if os.path.isdir(tmp):
        shutil.rmtree(tmp)
    run7z(sz, ['e', '-y', '-o' + tmp, archive, member], what)
    names = os.listdir(tmp)
    if len(names) != 1:
        raise ReadError('%s in %s expanded to %d files' % (member, what,
                                                           len(names)))
    return os.path.join(tmp, names[0])


def read_iso(a, column, image, want, setup_dir, rows):
    iso = find(a.media, image, want)
    out = os.path.join(a.work, re.sub(r'[^A-Za-z0-9]', '_', column))
    raw = os.path.join(out, 'raw')
    os.makedirs(raw)
    run7z(a.sevenzip, ['x', '-y', '-o' + raw, iso, setup_dir + '\\*'], image)
    setup = None
    for n in os.listdir(raw):
        if n.lower() == setup_dir.lower():
            setup = os.path.join(raw, n)
    if setup is None:
        raise ReadError('no %s folder in %s' % (setup_dir, image))
    found = {}
    for cab in sorted(os.listdir(setup)):
        if not READ_CABS.match(cab):
            continue
        cabpath = os.path.join(setup, cab)
        with open(cabpath, 'rb') as f:
            if f.read(4) != b'MSCF':
                continue
        what = '%s of %s' % (cab, image)
        held = sorted(set(p.replace('/', '\\').split('\\')[-1].upper()
                          for p in list7z(a.sevenzip, cabpath, what))
                      & set(FILES))
        for m in held:
            src = expand_one(a.sevenzip, cabpath, m, os.path.join(out, 'tmp'),
                             what)
            digest = sha256_file(src)
            where = '%s\\%s' % (setup_dir.upper(), cab.upper())
            if m in found:
                if digest != found[m][2]:
                    raise ReadError('%s differs between %s and %s of %s'
                                    % (m, found[m][1], where, image))
            else:
                dst = os.path.join(out, m)
                shutil.move(src, dst)
                found[m] = (dst, where, digest)
                rows.append([column, m, os.path.getsize(dst), digest,
                             '%s, %s' % (image, where)])
            shutil.rmtree(os.path.join(out, 'tmp'))
    shutil.rmtree(raw)
    for m in FILES:
        if m not in found:
            raise ReadError('%s not found on %s' % (m, image))
    return dict((m, found[m][0]) for m in FILES)


def read_supp(a, base_files, rows):
    column, base, image, want, inner = SUPP
    exe = find(a.media, image, want)
    out = os.path.join(a.work, 'supp')
    os.makedirs(out)
    src = expand_one(a.sevenzip, exe, inner, os.path.join(out, 'outer'),
                     image)
    names = [p.replace('/', '\\').split('\\')[-1].upper()
             for p in list7z(a.sevenzip, src, inner)]
    files = dict(base_files)
    for m in FILES:
        if m in names:
            got = expand_one(a.sevenzip, src, m, os.path.join(out, m + '.d'),
                             '%s of %s' % (inner, image))
            files[m] = got
            rows.append([column, m, os.path.getsize(got), sha256_file(got),
                         '%s, %s' % (image, inner)])
        else:
            rows.append([column, m, os.path.getsize(files[m]),
                         sha256_file(files[m]), 'as %s' % base])
    return files


def exports_of(files, column):
    per = {}
    for m in FILES:
        try:
            module, table = ne16.Ne(files[m]).exports()
        except (ne16.NeError, IndexError, ValueError) as e:
            raise ReadError('%s of %s: %s' % (m, column, e))
        if not table:
            raise ReadError('%s of %s exports nothing' % (m, column))
        per[module.lower()] = table
    return per


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--media', required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--sevenzip', default='7z')
    ap.add_argument('--out', default=os.path.dirname(os.path.abspath(__file__)))
    a = ap.parse_args()
    if os.path.isdir(a.work) and os.listdir(a.work):
        sys.exit('--work %s is not empty' % a.work)
    os.makedirs(a.work, exist_ok=True)
    per = {}
    rows = []
    try:
        files = {}
        for column, image, want, setup_dir in ISOS:
            files[column] = read_iso(a, column, image, want, setup_dir, rows)
            per[column] = exports_of(files[column], column)
            print('%s: read from %s' % (column, image))
        files[SUPP[0]] = read_supp(a, files[SUPP[1]], rows)
        per[SUPP[0]] = exports_of(files[SUPP[0]], SUPP[0])
        print('%s: read from %s over %s' % (SUPP[0], SUPP[2], SUPP[1]))
    except ReadError as e:
        sys.exit('not read: %s; no table written' % e)
    finally:
        for n in os.listdir(a.work):
            shutil.rmtree(os.path.join(a.work, n), ignore_errors=True)
    modules = sorted(set(m for c in COLUMNS for m in per[c]))
    table = []
    for m in modules:
        ords = set()
        for c in COLUMNS:
            ords |= set(per[c].get(m, {}).keys())
        for o in sorted(ords):
            cells = []
            for c in COLUMNS:
                t = per[c].get(m, {})
                cells.append('missing' if o not in t else (t[o] or '-'))
            table.append([m, '#%d' % o] + cells)
    order = dict((c, i) for i, c in enumerate(COLUMNS))
    rows.sort(key=lambda r: (order[r[0]], r[1]))
    with open(os.path.join(a.out, 'win16-exports.csv'), 'w', newline='',
              encoding='ascii') as f:
        w = csv.writer(f, lineterminator='\r\n')
        w.writerow(['module', 'ordinal'] + COLUMNS)
        w.writerows(table)
    with open(os.path.join(a.out, 'win16-exports-files.csv'), 'w',
              newline='', encoding='ascii') as f:
        w = csv.writer(f, lineterminator='\r\n')
        w.writerow(['edition', 'file', 'size', 'sha256', 'from'])
        w.writerows(rows)
    print('%d rows, %d files' % (len(table), len(rows)))


if __name__ == '__main__':
    main()
