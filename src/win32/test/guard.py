# SPDX-License-Identifier: GPL-2.0-or-later
"""Keeps the Win32 test programs away from the PC they run on.

guard.py build --watcom DIR --out DIR    makes guard.obj, which every test program links (guard.c)
guard.py check IMAGE...                  fails for an image without it, or one that imports the real functions
guard.py selftest --watcom DIR --out DIR a program that breaks the rules is refused or stopped

The Python tests use build() and check() of this file."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
MARK = b'RDC test guard 1'
# Every library function that begins so gets a stand-in that ends the test: they write to the registry or an .INI file, start a program or a service, reach a driver, or
# show a dialog, an icon or input on the desktop. What else a test may use is in guard-allow.txt.
PREFIXES = (
    'RegCreate', 'RegSet', 'RegDelete', 'RegFlush', 'RegSave', 'RegLoad', 'RegRestore', 'RegReplace', 'RegUnLoad',
    'RegConnect', 'RegOpenKey', 'RegQuery', 'RegEnum', 'RegNotify', 'RegGet', 'RegClose', 'WriteProfile', 'WritePrivateProfile',
    'GetSaveFileName', 'GetOpenFileName', 'ChooseColor', 'ChooseFont', 'PrintDlg', 'SHBrowse', 'SHFileOperation',
    'ShellExecute', 'Shell_Notify', 'CreateProcess', 'WinExec', 'LoadModule', 'OpenSCManager', 'OpenService',
    'CreateService', 'StartService', 'ControlService', 'DeleteService', 'ChangeServiceConfig', 'ExitWindows',
    'InitiateSystem', 'DeviceIoControl', 'WaitNamedPipe', 'CallNamedPipe', 'CreateNamedPipe', 'MessageBoxA', 'MessageBoxW',
    'MessageBoxEx', 'MessageBoxIndirect', 'SetWindowsHook', 'SendInput', 'keybd_event', 'mouse_event',
    'RegisterHotKey', 'SendNotifyMessage', 'SendMessageTimeout', 'BroadcastSystem', 'SystemParametersInfo',
    'ChangeDisplaySettings', 'SetComputerName', 'SetSystemTime', 'SetLocalTime', 'SetEnvironmentVariableW',
    'CreateFile', 'DeleteFile', 'MoveFile', 'CopyFile', 'CreateDirectory', 'RemoveDirectory', 'SetFileAttributes',
    'CreateWindowEx', 'CreateDialog', 'DialogBox', 'CreateMDIWindow', 'CreateDesktop', 'OpenDesktop',
    'OpenInputDesktop', 'SwitchDesktop', 'SetThreadDesktop', 'SetProcessWindowStation', 'CreateMutex', 'OpenMutex',
    'SetClipboardData', 'EmptyClipboard', 'SetCursorPos', 'ClipCursor', 'Nt', 'Zw', 'Ldr',
    'GetTempPath', 'GetTempFileName', 'FindWindow', 'EnumWindows', 'EnumDesktop', 'GetForegroundWindow',
    'SetForegroundWindow', 'GetDC', 'GetWindowDC', 'GetKeyState', 'GetAsyncKeyState',
    'GetKeyboardState', 'PostMessage', 'SendMessage', 'AttachThreadInput', 'SetCurrentDirectory', 'LoadLibrary', 'GetProcAddress', 'SetVolumeLabel', 'DefineDosDevice', 'CreateFileMappingW',
)
LEAVE = {'CreateFileMappingA'}
# Those guard.c answers itself: Windows' name and the size of the arguments.
FILTERED = {
    'RegOpenKeyExA': 'open_a', 'RegOpenKeyExW': 'open_w', 'RegQueryValueExA': 'query_a',
    'RegQueryValueExW': 'query_w', 'RegEnumKeyExA': 'enum_key', 'RegEnumValueA': 'enum_value',
    'RegCloseKey': 'close_key', 'CreateFileA': 'create_file', 'CreateNamedPipeA': 'make_pipe', 'DeleteFileA': 'delete_file',
    'RemoveDirectoryA': 'remove_folder', 'CreateDirectoryA': 'make_folder',
    'SetFileAttributesA': 'set_attributes', 'MoveFileA': 'move_file', 'MoveFileExA': 'move_file_ex',
    'LoadLibraryA': 'load_library', 'GetProcAddress': 'get_proc', 'SystemParametersInfoA': 'parameters',
    'CreateWindowExA': 'create_window', 'CreateMutexA': 'make_mutex', 'GetTempPathA': 'temp_path',
    'FindWindowA': 'find_window', 'FindWindowExA': 'find_window_ex', 'GetForegroundWindow': 'front_window', 'SetForegroundWindow': 'to_front',
    'GetKeyState': 'no_key', 'GetAsyncKeyState': 'no_key', 'GetDC': 'get_dc', 'PostMessageA': 'post_message', 'SendMessageA': 'send_message', 'GetTempFileNameA': 'temp_name',
}


def allowed():
    """(module, name) of what a test may import, and the names it may ask for as well."""
    lines = [line.split() for line in (HERE / 'guard-allow.txt').read_text(encoding='ascii').splitlines()
             if line and not line.startswith('#')]
    return ({(module + '.dll', name) for module, name in lines if module != 'lookup'},
            sorted({name for _, name in lines}))


def forbidden(name):
    return name.startswith(PREFIXES) and name not in LEAVE


def tools(watcom):
    watcom = Path(watcom).resolve()
    bin64 = watcom / 'binnt64'
    path = bin64 if (bin64 / 'wcl386.exe').is_file() else watcom / 'binnt'
    env = dict(os.environ, WATCOM=str(watcom),
               INCLUDE=os.pathsep.join(str(watcom / part) for part in ('h/nt', 'h')),
               PATH=os.pathsep.join((str(path), str(watcom / 'binnt'), os.environ['PATH'])))
    return path, env


def build(watcom, out):
    """guard.obj in the folder out."""
    path, env = tools(watcom)
    out = Path(out).resolve()
    symbols = {}
    for library in ('kernel32', 'advapi32', 'user32', 'shell32', 'comdlg32'):
        data = (Path(watcom).resolve() / 'lib386/nt' / (library + '.lib')).read_bytes()
        for name, size in re.findall(rb'(?<![A-Za-z0-9_])_([A-Za-z][A-Za-z0-9_]*)@(\d+)', data):
            if forbidden(name.decode('ascii')):
                symbols[name.decode('ascii')] = int(size)
    missing = FILTERED.keys() - symbols.keys()
    if missing:
        raise SystemExit(f'not in the import libraries: {sorted(missing)}')
    stops = sorted(symbols.keys() - FILTERED.keys())
    names = [f'STOP({name})' for name in stops]
    names.append('static const struct named stopped[] = {')
    names += [f'    {{ "{name}", stop_{name} }},' for name in stops] + ['};']
    names.append('static const char *const allowed[] = {')
    names += [f'    "{name}",' for name in allowed()[1]] + ['};']
    if any(forbidden(name) for name in allowed()[1]):
        raise SystemExit('guard-allow.txt has a function that gets a stand-in')
    imports = []
    for name in sorted(symbols):
        function = FILTERED.get(name, 'stop_' + name)
        symbol = f'{name}@{symbols[name]}'
        # What a call through the header's dllimport and what a plain call refers to.
        imports += [f'#pragma aux import_{name} "__imp__{symbol}";', f'const FARPROC import_{name} = (FARPROC){function};',
                    f'#pragma aux plain_{name} "_{symbol}";',
                    f'__declspec(naked) void plain_{name}(void) {{ __asm {{ jmp dword ptr import_{name} }} }}']
    (out / 'guard-names.inc').write_text('\n'.join(names) + '\n', encoding='ascii')
    (out / 'guard-imports.inc').write_text('\n'.join(imports) + '\n', encoding='ascii')
    subprocess.run([str(path / 'wcc386.exe'), '-q', '-bt=nt', '-wx', '-we', '-s', '-i=' + str(out),
                    '-fo=' + str(out / 'guard.obj'), str(HERE / 'guard.c')], cwd=out, env=env, check=True)
    return out / 'guard.obj'


def imports(image):
    """(module, name) of each import of a PE32 image."""
    data = Path(image).read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    if data[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', data, pe + 24)[0] != 0x10b:
        raise SystemExit(f'{image}: no x86 image')
    first = pe + 24 + struct.unpack_from('<H', data, pe + 20)[0]
    sections = [struct.unpack_from('<IIII', data, first + 40 * i + 8)
                for i in range(struct.unpack_from('<H', data, pe + 6)[0])]

    def at(rva):
        for size, start, raw, offset in sections:
            if start <= rva < start + max(size, raw):
                return offset + rva - start
        raise SystemExit(f'{image}: bad import table')

    def text(offset):
        return data[offset:data.index(b'\0', offset)].decode('ascii')

    found = []
    table = struct.unpack_from('<I', data, pe + 24 + 104)[0]
    if struct.unpack_from('<I', data, pe + 24 + 96 + 13 * 8)[0]:
        found.append(('delay import', ''))
    entry = at(table) if table else None
    while entry is not None:
        look, _, _, module, thunk = struct.unpack_from('<IIIII', data, entry)
        if not module:
            break
        name, slot = text(at(module)).lower(), at(look or thunk)
        while (value := struct.unpack_from('<I', data, slot)[0]):
            found.append((name, f'#{value & 0xffff}' if value >> 31 else text(at(value) + 2)))
            slot += 4
        entry += 20
    return found


def faults(image):
    wrong = [f'{module}!{name}' for module, name in imports(image)
             if (module, name) not in allowed()[0]]
    if MARK not in Path(image).read_bytes():
        wrong.append('guard.obj is not linked')
    return wrong


def check(*images):
    """Before a test program runs: it ends the test when the image could reach this PC."""
    for image in images:
        wrong = faults(image)
        if wrong:
            raise SystemExit(f'{image} is not run, it can reach this PC: ' + ', '.join(sorted(wrong)))


BAD = '''#include <windows.h>
#include <string.h>
int main(int n, char **v)
{
    HKEY key = NULL;
    const char *what = n > 1 ? v[1] : "";
    if (!strcmp(what, "registry")) RegSetValueExA(key, "", 0, REG_SZ, NULL, 0);
    if (!strcmp(what, "looked up")) {
        FARPROC p = GetProcAddress(LoadLibraryA("ADVAPI32.DLL"), "RegSetValueExA");
        if (p) p();
    }
    if (!strcmp(what, "ini")) WriteProfileStringA("a", NULL, NULL);
    if (!strcmp(what, "file"))
        return CreateFileA("C:\\\\guard.txt", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE &&
               GetLastError() == ERROR_PATH_NOT_FOUND ? 5 : 1;
    if (!strcmp(what, "this drive"))
        return CreateFileA("\\\\guard.txt", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE &&
               GetLastError() == ERROR_PATH_NOT_FOUND ? 5 : 1;
    if (!strcmp(what, "up"))
        return DeleteFileA("..\\\\guard.txt") || GetLastError() != ERROR_PATH_NOT_FOUND ? 1 : 5;
    if (!strcmp(what, "ntdll")) return LoadLibraryA("NTDLL.DLL") ||
               GetProcAddress(GetModuleHandleA("NTDLL.DLL"), "NtSetValueKey") ? 1 : 5;
    if (!strcmp(what, "unknown")) return GetProcAddress(GetModuleHandleA("ADVAPI32.DLL"), "RegCopyTreeA") ? 1 : 5;
    if (!strcmp(what, "temporary")) {
        char name[MAX_PATH];
        return GetTempFileNameA("C:\\\\", "rdc", 0, name) ? 1 : 5;
    }
    if (!strcmp(what, "others")) {
        DWORD done = PostMessageA(HWND_BROADCAST, WM_NULL, 0, 0);
        return done || GetForegroundWindow() ? 1 : 5;
    }
    if (!strcmp(what, "number")) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), (LPCSTR)5);
    if (!strcmp(what, "window")) {
        HWND w = CreateWindowExA(0, "STATIC", "guard", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
        /* On the desktop that is seen it could come to the front. */
        return !w || SetForegroundWindow(w) || GetForegroundWindow() ? 1 : 5;
    }
    if (!strcmp(what, "driver"))
        return CreateFileA("\\\\\\\\.\\\\RDCHID", 0, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE ? 5 : 1;
    if (!strcmp(what, "dialog")) return LoadLibraryA("COMDLG32.DLL") ? 1 : 5;
    if (!strcmp(what, "own file")) {
        HANDLE f = CreateFileA("guard-own.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) return 1;
        CloseHandle(f);
        return DeleteFileA("guard-own.txt") ? 5 : 1;
    }
    return 0;
}
'''


def rules():
    """Every script here that links a test program checks it before it runs."""
    for script in sorted(HERE.parent.rglob('test/*.py')):
        text = script.read_text(encoding='utf-8')
        if 'wcl386' in text and 'guard.check(' not in text and script.name != 'guard.py':
            raise SystemExit(f'{script} runs a test program without guard.check')
    lines = (HERE / 'test.cmd').read_text(encoding='ascii').splitlines()
    for i, line in enumerate(lines):
        if line.startswith('wcl386 ') and not (' guard.obj ' in line and 'guard.py" check ' in lines[i + 1]):
            raise SystemExit(f'test.cmd, line {i + 1}: a test program without the guard')


def selftest(watcom, out):
    rules()
    out = Path(out).resolve()
    path, env = tools(watcom)
    guard = build(watcom, out)
    (out / 'guardbad.c').write_text(BAD, encoding='ascii')

    def link(name, *objects):
        subprocess.run([str(path / 'wcl386.exe'), '-zq', '-bt=nt', '-l=nt', '-fe=' + name, 'guardbad.c', *map(str, objects),
                        'advapi32.lib', 'user32.lib'], cwd=out, env=env, check=True)
        return out / name

    # Never run: it has the real functions.
    wrong = ' '.join(faults(link('guardno.exe')))
    for name in ('RegSetValueExA', 'WriteProfileStringA', 'CreateFileA', 'GetProcAddress', 'not linked'):
        if name not in wrong:
            raise SystemExit(f'the check did not find {name} in a program without the guard')
    image = link('guardyes.exe', guard)
    check(image)
    for what, code in (('registry', 99), ('looked up', 99), ('ini', 99), ('file', 5), ('this drive', 5), ('up', 5),
                       ('ntdll', 5), ('number', 99), ('window', 5), ('unknown', 5), ('temporary', 5), ('others', 5),
                       ('driver', 5), ('dialog', 5),
                       ('own file', 5), ('', 0)):
        result = subprocess.run([str(image), what], cwd=out, capture_output=True, timeout=30)
        if result.returncode != code:
            raise SystemExit(f'guard: {what or "nothing"} ended with {result.returncode}, not {code}')
    print('Test guard: a program without it is refused, one with it cannot reach the PC')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('step', choices=('build', 'check', 'selftest'))
    parser.add_argument('images', nargs='*')
    parser.add_argument('--watcom')
    parser.add_argument('--out')
    args = parser.parse_args()
    if args.step == 'check':
        if not args.images:
            parser.error('check needs an image')
        check(*args.images)
    elif not (args.watcom and args.out):
        parser.error('--watcom and --out are needed')
    elif args.step == 'build':
        build(args.watcom, args.out)
    else:
        selftest(args.watcom, args.out)


if __name__ == '__main__':
    sys.exit(main())
