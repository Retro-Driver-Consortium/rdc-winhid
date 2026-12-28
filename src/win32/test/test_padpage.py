# SPDX-License-Identifier: GPL-2.0-or-later
"""The touch pad page's host test, and planted faults it must catch."""
import argparse
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

# (file, text, replacement, a failure the test must then report)
FAULTS = (
    ('padpage.c', '#define PAGE_HEIGHT 388', '#define PAGE_HEIGHT 430', 'the page fits 640 by 480'),
    ('padmodel.c', '((after == PADSET_UNSET && before != PADSET_UNSET) ||', '((after == 12345 && before != PADSET_UNSET) ||',
     'a cleared RDCHID value is deleted'),
    ('padfind.c', 'if (device->pad) usb_installed(device);', '(void)usb_installed;',
     "9x: an unplugged USB pad's key is written too"),
    ('padfind.c', 'if (device->keys && (device->pad || device->stick)) ++setup->count;',
     'if (device->keys && device->pad) ++setup->count;', 'a machine with only a stick gets a page'),
    ('padfind.c', 'if (status->rows[i].kind == RDCH_ST_KIND_STICK) device->stick = 1;', ';',
     'an SMBus pad with its stick'),
    ('padmodel.c', 'os->pack < 3 &&', 'os->pack > 99 &&', 'no pinch on NT 4.0 before SP3'),
    ('padmodel.c', 'if (fields[field].high == 1 && number > 1) number = 1;', ';',
     'any number in a yes or no value is yes'),
    ('padset.c', 'if (rc == ERROR_FILE_NOT_FOUND && device->place < PADSET_USB) {', 'if (rc == 12345 && device->place < PADSET_USB) {',
     'no rights to create a missing Parameters key'),
    ('padset.c', 'was = &own;', 'was = before;', "restore reaches a second pad's own value"),
    ('padfind.c', 'if (status->rows[i].reason & RDCH_ST_R_BINDING_REFUSED) continue;', ';',
     'a refused pad is not offered'),
    ('padfind.c', 'if (setup->device[i].place == PADSET_SMBUS) return (int)i;', ';',
     '/touchpad takes the SMBus pad first'),
    ('padpage.c', 'SetFocus(control_of[layout[n].field]);', ';',
     'the focus is on the first stick setting'),
    ('padfind.c', '(padset_fields(&setup->device[i], &setup->system) & PADSET_STICK_FIELDS))',
     '1)', '/trackpoint passes over a stick with nothing to set'),
    ('padpage.c', 'current = page.first < page.count ? (int)page.first : 0;', 'current = 0;',
     'the page opens at the device asked for'),
    ('padmodel.c', 'if (after == before) return PADSET_KEEP;',
     'if (after == PADSET_UNSET) return PADSET_KEEP;',
     'nothing changed writes nothing'),
    ('padmodel.c', 'return PADSET_REFUSE;',
     'return PADSET_KEEP;',
     'a number above the range is refused'),
    ('padmodel.c', 'if (number < fields[field].low || number > fields[field].high) return 0;',
     ';',
     'a value out of range reads as the default'),
    ('padset.c', '(kind != REG_DWORD && !(binary && kind == REG_BINARY))',
     '0',
     'a value of the wrong type reads as the default'),
    ('padmodel.c', 'values->value[i] = fields[i].standard;\n}',
     'values->value[i] = 0;\n}',
     "a missing key gives the drivers' defaults"),
    ('padset.c', 'number(registry, key, binary, name, &old, &type);',
     '(void)old;',
     'a binary value stays binary'),
    ('padmodel.c', 'while (start < in) *out++ = *start++;',
     'start = in;',
     'turning middle scrolling on removes that switch and nothing else'),
    ('padmodel.c', "return !length || *word == ':';",
     '(void)length;\n    return 1;',
     'another switch is not that one'),
    ('padset.c', 'return device->place != PADSET_USB;',
     '(void)device;\n    return 1;',
     'a class key that is gone is not created'),
    ('padset.c', 'if (rc != ERROR_SUCCESS) return rc;\n        registry->close',
     'if (rc != ERROR_SUCCESS) continue;\n        registry->close',
     'access without rights'),
    ('padmodel.c', 'place == PADSET_PS2 && os->major == 5',
     'place == PADSET_PS2 && os->major == 50',
     'no PS/2 pinch on 2000'),
    ('padset.c', 'value == power_on) continue;', 'value != power_on) continue;',
     'restore writes the power-on values where none was set'),
    ('padfind.c', 'cf_dword(root, "Count", &count) == ERROR_SUCCESS && count != 0',
     'count == 0',
     'a stick is found; a touch screen and an unplugged USB pad are not'),
    ('padfind.c', '!lstrcmpiA(image, "rdcutpad.sys")',
     'image[0] != 0',
     "9x: an unplugged USB pad's key is written too"),
    ('padpage.c', 'S&ensitivity',
     'Se&nsitivity',
     'every Alt letter is used once'),
    ('padpage.c', 'writable = !denied;',
     'writable = 1;',
     'no rights: the controls are greyed'),
    ('padpage.c', 'value = slider_value[field];\n    return value;',
     'value = padmodel_at(field, thumb_at[field]);\n    return value;',
     'and is left as it was'),
    ('padpage.c', 'set_slider(LOWORD(wp) - ID_UNSET, PADSET_UNSET);', ';',
     'the Reset button unsets, the thumb at the power-on value'),
    ('padpage.c', 'case SB_RIGHT: position = steps; break;', 'case SB_RIGHT: return;', 'End'),
    ('padpage.c', 'if (!focus || !SendMessageA(focus, CB_GETDROPPEDSTATE, 0, 0)) return 0;',
     'if (focus || !focus) return 0;', 'Esc closes an open list alone'),
    ('padmodel.c', 'return 100 + 10UL * (unsigned long)(position - HALF);',
     'return 100 + 25UL * (unsigned long)(position - HALF);',
     'a pad speed has 100 in the middle'),
    ('padpage.c', 'if (apply(w)) DestroyWindow(w);',
     'apply(w);\n            DestroyWindow(w);',
     'a failed save is said and the page stays'),
    ('padpage.c', 'i == 1 && page.device[current].place == PADSET_RDCHID',
     'i == 3',
     'no edge scroll On'),
    ('padpage.c', 'RegisterClassA(&cls);\n',
     'if (!RegisterClassA(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return NULL;\n',
     'the page opens again after it is closed'),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--watcom', required=True, type=Path)
    parser.add_argument('--temp-root', required=True, type=Path)
    args = parser.parse_args()
    watcom = args.watcom.resolve()
    client = Path(__file__).resolve().parents[1]
    src = client.parents[0]
    core = src / 'core'
    compiler = watcom / 'binnt64/wcl386.exe'
    if not compiler.is_file():
        compiler = watcom / 'binnt/wcl386.exe'
    includes = (client, src / 'include', core / 'calib', core / 'diag', core / 'status',
                core / 'store')
    names = ('padmodel.c', 'padset.c', 'padfind.c', 'padpage.c')

    with TemporaryDirectory(prefix='padpage-', dir=args.temp_root.resolve()) as folder:
        work = Path(folder)
        env = dict(os.environ, WATCOM=str(watcom),
                   INCLUDE=os.pathsep.join(str(watcom / part) for part in ('h/nt', 'h')),
                   PATH=str(compiler.parent) + os.pathsep + os.environ['PATH'])

        def build(changed=None, code=None):
            for name in names:
                text = code if name == changed else (client / name).read_text(encoding='ascii')
                (work / name).write_text(text, encoding='ascii')
            test = (client / 'test/tpadpage.c').read_text(encoding='ascii')
            (work / 'tpadpage.c').write_text(test.replace('#include "../pad', '#include "pad'),
                                             encoding='ascii')
            subprocess.run([compiler, '-bt=nt', '-q', '-wx', *([] if changed else ['-we']), '-fe=tpadpage.exe',
                            '-i=' + folder, *('-i=' + str(path) for path in includes),
                            'tpadpage.c', 'padmodel.c', 'padset.c', 'user32.lib', 'gdi32.lib', 'advapi32.lib'],
                           cwd=work, env=env, check=True, capture_output=bool(changed))
            return subprocess.run([work / 'tpadpage.exe'], cwd=work, env=env,
                                  capture_output=True, text=True, timeout=60)

        result = build()
        print(result.stdout, end='')
        if result.returncode:
            raise SystemExit(f'the touch pad page test failed ({result.returncode})')
        for name, site, replacement, assertion in FAULTS:
            source = (client / name).read_text(encoding='ascii')
            if source.count(site) != 1:
                raise SystemExit(f'Expected one site in {name} for: {assertion}')
            result = build(name, source.replace(site, replacement))
            if result.returncode == 0 or 'FAIL: ' + assertion not in result.stdout.splitlines():
                raise SystemExit(f'Planted fault not caught: {assertion}\n{result.stdout}')
            print('Rejected planted fault at: ' + assertion)


if __name__ == '__main__':
    main()
