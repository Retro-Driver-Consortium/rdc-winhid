# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the copied Setup log vocabulary and the fixed text of its messages."""
import ast
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[3]
HEADER = ROOT / 'src/win32/setupallow.h'
STRING = r'"(?:[^"\\]|\\.)*"'
SEPARATOR = ' \t:=,;()[]"\''
SLOT = re.compile(r'%[sv]')


def table(name, sentinel=False):
    source = HEADER.read_text(encoding='ascii')
    body = re.search(rf'\bsetup_{name}\[\]\s*=\s*\{{(.*?)\n?\}};', source, re.S)[1]
    values = re.findall(STRING, body)
    tail = re.sub(rf'{STRING}\s*,\s*', '', body).strip()
    if tail != ('0' if sentinel else ''):
        raise ValueError(f'Invalid setup_{name} table')
    return [ast.literal_eval(value) for value in values]


def inf_names():
    names = set()
    for path in (ROOT / 'src/vxd/inf').glob('*.INF'):
        for line in path.read_text(encoding='ascii').splitlines():
            line = line.partition(';')[0].strip()
            if line.startswith('[') and line.endswith(']'):
                names.add(line[1:-1].lower())
            elif match := re.match(r'([^,=]+?)\s*=', line):
                names.add(match[1].lower())
    return names


def safe_message(pattern):
    for slot in SLOT.finditer(pattern):
        if ((slot.start() and pattern[slot.start() - 1] not in SEPARATOR) or
                (slot.end() < len(pattern) and pattern[slot.end()] not in SEPARATOR + '.')):
            return False
    fixed = SLOT.sub(' ', pattern)
    return (bool(pattern) and all(' ' <= char <= '~' or char == '\t' for char in fixed)
            and '@' not in fixed and not re.search(r'[0-9]{6}', fixed)
            and not any(word.startswith('\\') for word in re.split(
                rf'[{re.escape(SEPARATOR)}]|\.(?=[{re.escape(SEPARATOR)}]|$)', fixed)))


def main():
    inf = table('inf_names')
    expected = inf_names()
    if sorted(set(inf)) != inf or set(inf) != expected:
        raise SystemExit(f'Setup INF names differ. Missing {sorted(expected - set(inf))}, '
                         f'extra {sorted(set(inf) - expected)}')
    print(f'PASS setup allow-list INF names ({len(inf)})')
    good = ('setup result: %s', 'Windows version: %v.', 'setup status 12345')
    bad = (r'copy (\Local) to %s', 'address@local %s', 'status 123456 %s', 'embedded%s')
    if not all(map(safe_message, good)) or any(map(safe_message, bad)):
        raise SystemExit('Setup message check fixtures failed')
    messages = table('messages', sentinel=True)
    for message in messages:
        if not safe_message(message):
            raise SystemExit('Unsafe fixed text or slot in Setup message table')
    print(f'PASS setup allow-list message table ({len(messages)} messages)')


if __name__ == '__main__':
    main()
