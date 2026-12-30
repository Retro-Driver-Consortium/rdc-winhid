# SPDX-License-Identifier: GPL-2.0-or-later
"""Write one altered copy for the per-type checks of record 0013, section 14."""
import sys
from pathlib import Path

CASES = {
    ('client', 'case-sensitive'): ('client.c', 'client-mutant.c',
        'if (lstrcmpiA(option, "/touchpad") == 0) return RDCH_ST_KIND_PAD;',
        'if (lstrcmpA(option, "/touchpad") == 0) return RDCH_ST_KIND_PAD;'),
    ('view', 'wrong-type'): ('winreport.c', 'winreport-pertype-mutant.c',
        'cf_devices_row[row->kind] = 2 * at;',
        'cf_devices_row[row->kind == RDCH_ST_KIND_PAD ? RDCH_ST_KIND_STICK : row->kind] = 2 * at;'),
    ('view', 'last-entry'): ('winreport.c', 'winreport-pertype-mutant.c',
        'if (at >= 0 && cf_devices_row[row->kind] < 0) cf_devices_row',
        'if (at >= 0) cf_devices_row'),
    ('window', 'note-ignores-census'): ('window.c', 'window-pertype-mutant.c',
        'if (incomplete) return "Some sources unavailable";',
        '(void)incomplete;'),
}


def main():
    root, area, name = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
    source, target, old, new = CASES[(area, name)]
    text = (root / 'src' / 'win32' / source).read_text(encoding='ascii')
    if text.count(old) != 1:
        raise SystemExit(f'per-type alteration anchor changed: {name}')
    # The build's include path finds the sources' own headers.
    text = text.replace(old, new)
    Path(target).write_text(text, encoding='ascii')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
