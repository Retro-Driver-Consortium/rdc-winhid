# SPDX-License-Identifier: GPL-2.0-or-later
"""Hold RDCHDI.EXE's imports to its allow list and the editions' exports.

    python -B check_imports.py <RDCHDI.EXE> [--allow <list>] [--table <csv>]
    python -B check_imports.py --self-test

AGENTS.md rule 4a for the Win16 helper (record 0033 section 11), the
approach of rdc-usb-windows's scripts/check-imports.ps1 for its RDCUDI.EXE:

- the image's imports, read from its relocation records (ne16.py), are
  printed one a line and must be exactly the rows of rdchdi.allow: an
  import the list lacks fails, and so does a row the image does not import,
  so the list never grants what the image no longer needs;
- each row must be defined by its module on each of the seven editions of
  win16-exports.csv under the row's name, compared without case: a module
  that defines the ordinal for another routine loads the program and runs
  the wrong one, and one that lacks it refuses to load it;
- an import by name, not by ordinal, fails: the import libraries bind by
  ordinal, and a name import would be a change of how the image binds.

A malformed list row, table row or image stops the check with the reason.
Exit 0 when every check passes, 1 otherwise.
"""

import csv
import os
import re
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ne16  # noqa: E402

EDITIONS = ['95 RTM', '95 OSR2', '95 OSR2.1', '95 OSR2.5', '98 FE', '98 SE',
            'Me']
ROW = re.compile(r'^([A-Z][A-Z0-9_]*)!#([1-9][0-9]*)\s+(\S+)(\s.*)?$')


class CheckError(Exception):
    pass


def read_allow(path):
    rows = {}
    with open(path, 'r', encoding='ascii', newline='') as f:
        for n, line in enumerate(f, 1):
            line = line.rstrip('\r\n')
            if not line.strip() or line.startswith('#'):
                continue
            m = ROW.match(line)
            if not m:
                raise CheckError('%s line %d is no row: %s' % (path, n, line))
            key = '%s!#%s' % (m.group(1).lower(), m.group(2))
            if key in rows:
                raise CheckError('%s line %d repeats %s' % (path, n, key))
            rows[key] = m.group(3)
    if not rows:
        raise CheckError('%s holds no row' % path)
    return rows


def read_table(path):
    table = {}
    with open(path, 'r', encoding='ascii', newline='') as f:
        r = csv.reader(f)
        head = next(r, None)
        if head != ['module', 'ordinal'] + EDITIONS:
            raise CheckError('%s has columns %s, not module, ordinal and the '
                             'seven editions' % (path, head))
        for row in r:
            if len(row) != 2 + len(EDITIONS) or not re.match(r'^#\d+$', row[1]):
                raise CheckError('%s has a malformed row %s' % (path, row))
            table['%s!%s' % (row[0], row[1])] = row[2:]
    return table


def check(image, allow_path, table_path, out=print):
    allow = read_allow(allow_path)
    table = read_table(table_path)
    try:
        imports = sorted(set(ne16.Ne(image).imports()),
                         key=lambda s: (s.split('!')[0],
                                        int(s.split('#')[1]) if '!#' in s else 0,
                                        s))
    except (ne16.NeError, OSError) as e:
        raise CheckError('%s: %s' % (image, e))
    bad = []
    out('%s imports %d entries:' % (os.path.basename(image), len(imports)))
    for imp in imports:
        out('  %-14s %s' % (imp, allow.get(imp, '(not on the list)')))
        if '!#' not in imp:
            bad.append('%s is imported by name' % imp)
        elif imp not in allow:
            bad.append('%s is not on %s' % (imp, os.path.basename(allow_path)))
    for key in sorted(allow):
        if key not in imports:
            bad.append('%s is on the list but not imported' % key)
        cells = table.get(key)
        if cells is None:
            bad.append('%s is in no row of %s (run win16exports.py)'
                       % (key, os.path.basename(table_path)))
            continue
        for edition, cell in zip(EDITIONS, cells):
            if cell == 'missing':
                bad.append('%s is not defined on %s' % (key, edition))
            elif cell.upper() != allow[key].upper():
                bad.append('%s is %s on %s, not %s' % (key, cell, edition,
                                                       allow[key]))
    for b in bad:
        out('FAIL ' + b)
    if not bad:
        out('imports: %d rows, each defined under its name on all %d '
            'editions' % (len(allow), len(EDITIONS)))
    return not bad


def self_test():
    """The checker against altered lists and tables, beside the real ones:
    each alteration must make it fail."""
    allow = os.path.join(HERE, 'rdchdi.allow')
    table = os.path.join(HERE, 'win16-exports.csv')
    image = os.environ.get('RDCHDI_IMAGE', '')
    if not os.path.isfile(image):
        print('check_imports --self-test: set RDCHDI_IMAGE to a built image')
        return False
    sink = []
    ok = check(image, allow, table, sink.append)
    results = [('the real list and table pass', ok)]
    with open(allow, encoding='ascii', newline='') as f:
        lines = f.read().split('\r\n')
    with open(table, encoding='ascii', newline='') as f:
        tlines = f.read().split('\r\n')
    tmp = tempfile.mkdtemp()

    def write(name, text):
        p = os.path.join(tmp, name)
        with open(p, 'w', encoding='ascii', newline='') as f:
            f.write(text)
        return p

    rows = [i for i, l in enumerate(lines) if l and not l.startswith('#')]
    cases = []
    dropped = lines[:rows[0]] + lines[rows[0] + 1:]
    cases.append(('a row the image imports left out',
                  write('a1.allow', '\r\n'.join(dropped)), table))
    extra = lines + ['SETUPX!#43      SUREGENUMKEY         unused']
    cases.append(('a row the image does not import',
                  write('a2.allow', '\r\n'.join(extra)), table))
    renamed = list(lines)
    renamed[rows[0]] = renamed[rows[0]].replace('DIGETCLASSDEVSEX', 'DIGETCLASSDEVS')
    cases.append(('a row whose name is not the export name',
                  write('a3.allow', '\r\n'.join(renamed)), table))
    first = lines[rows[0]].split()[0].lower().replace('!', ',', 1)
    gone = [l if not l.startswith(first + ',') else
            ','.join(l.split(',')[:-1] + ['missing']) for l in tlines]
    cases.append(('an ordinal Me lacks', allow,
                  write('t1.csv', '\r\n'.join(gone))))
    cut = [l for l in tlines if not l.startswith(first + ',')]
    cases.append(('an ordinal in no row of the table', allow,
                  write('t2.csv', '\r\n'.join(cut))))
    for what, a, t in cases:
        results.append((what + ' fails', not check(image, a, t, sink.append)))
    for n in os.listdir(tmp):
        os.remove(os.path.join(tmp, n))
    os.rmdir(tmp)
    for what, passed in results:
        print('%s %s' % ('ok  ' if passed else 'FAIL', what))
    return all(p for _, p in results)


def main():
    args = sys.argv[1:]
    if args == ['--self-test']:
        sys.exit(0 if self_test() else 1)
    allow = os.path.join(HERE, 'rdchdi.allow')
    table = os.path.join(HERE, 'win16-exports.csv')
    image = None
    while args:
        a = args.pop(0)
        if a == '--allow' and args:
            allow = args.pop(0)
        elif a == '--table' and args:
            table = args.pop(0)
        elif image is None and not a.startswith('--'):
            image = a
        else:
            sys.exit('usage: check_imports.py <RDCHDI.EXE> [--allow <list>] '
                     '[--table <csv>] | --self-test')
    if image is None:
        sys.exit('usage: check_imports.py <RDCHDI.EXE>')
    try:
        ok = check(image, allow, table)
    except CheckError as e:
        print('check_imports: %s' % e)
        sys.exit(1)
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
