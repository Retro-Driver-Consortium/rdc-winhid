# SPDX-License-Identifier: GPL-2.0-or-later
"""Write one altered copy for the per-type checks of record 0013, section 14."""
import sys
from pathlib import Path

CASES = {
    ('client', 'case-sensitive'): ('client.c', 'client-mutant.c',
        'if (lstrcmpiA(option, "/touchpad") == 0) return RDCH_ST_KIND_PAD;',
        'if (lstrcmpA(option, "/touchpad") == 0) return RDCH_ST_KIND_PAD;'),
    ('window', 'wrong-type'): ('window.c', 'window-pertype-mutant.c',
        'return kind == RDCH_ST_KIND_PAD ? "Touch pad" : kind == RDCH_ST_KIND_STICK ? "TrackPoint" :',
        'return kind == RDCH_ST_KIND_PAD ? "TrackPoint" : kind == RDCH_ST_KIND_STICK ? "Touch pad" :'),
    ('window', 'last-entry'): ('window.c', 'window-pertype-mutant.c',
        'if (select_row < 0 && select_text[0] && !lstrcmpA(row->text, select_text))',
        'if (select_text[0] && !lstrcmpA(row->text, select_text))'),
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
