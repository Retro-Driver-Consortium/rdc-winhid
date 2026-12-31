# SPDX-License-Identifier: GPL-2.0-or-later
"""Check complete COM1 blocks and the evidence collected around them."""

import ast
from dataclasses import dataclass
from datetime import date, datetime
from fnmatch import fnmatchcase
from functools import cached_property
from io import BytesIO
from pathlib import Path
import re
import struct
import zipfile


HEADINGS = ('System', 'Devices', 'Refusal records', 'Drivers and logs',
            'Settings', 'Coexistence', 'Setup log', 'End of the report.')
# The base images selected by leg.ps1, including the Windows 95 OSR2 base.
WINDOWS_BUILDS = {'95': '4.0, build 1111', '98fe': '4.10, build 1998',
                  '98se': '4.10, build 2222', 'me': '4.90, build 3000',
                  'xp': '5.1, build 2600', 'nt4': '4.0, build 1381'}
# HID_VERSION in hidid.h is reported by both GET_VERSION and the startup log.
VXD_FILE = 'RDCHID.VXD'
VXD_VERSION = '1.0'
CLIENT_VERSION = 'RDCHCF32 1.0'
SMBIOS_UNAVAILABLE = 'SMBIOS maker, model or BIOS version could not be read.'
SMBIOS_FIELDS = ('Computer maker', 'Computer model', 'BIOS version')
BIOS_INVENTORY_FIELDS = tuple('Windows BIOS inventory, ' + field.lower()
                              if field != 'BIOS version' else 'Windows BIOS inventory, BIOS version'
                              for field in SMBIOS_FIELDS)
VXD_STARTUP = 'vxd: RDCHID '
PLATFORM_INPUT_SWITCHES = '/NOPS2 /NOKBC /NOSMB /NOTP'
WINDOWS_DEVICE = re.compile(
    r'.+ - (?:Mouse|Keyboard|HIDClass|HID|Pointer Port|Keyboard Port|I2C HID|System - SMBus)'
    r'(?: - .+)?', re.I)
DRIVER_DEVICE = re.compile(r'.+ \(RDCHID\.VXD\) - .+')
REFUSAL_HEADING = re.compile(
    r'^([^ \r\n]+) \((current start|from an earlier start)\) - '
    r'(?:Why: [^\r\n]+|Refusal cleared\.)$', re.M)
SETUP_OMITTED = 'Setup log unavailable.'
SETUP_UNAVAILABLE = (SETUP_OMITTED, 'Setup log encoding could not be read.')
SETUP_NONE = 'No setup log.'
# The line that names the log the report holds the last run of.
SETUP_FILE = re.compile(r'File: .*\\(?:RDCHINST|RDCH00[0-9]{2})\.LOG\Z', re.IGNORECASE)
PROFILE_VALUE = re.compile(r'SYSTEM\.INI (?:mouse\.drv|mouse|PLATDRV options): .+')
DOS_PRESENCE_UNAVAILABLE = 'DOS USB driver presence could not be read.'
REFUSALS_UNAVAILABLE = ('Live refusal records could not be read.',
                        'Refusal record could not be read.',
                        'Refusal records could not be read.')
SETTINGS_UNAVAILABLE = ('Machine settings could not be read.', 'Settings could not be read.')
PLATFORM_SERVICE = re.compile(r'(?:platps2|platsmb|platnt|plathidi)(?: Start: [0-9]+)?')
SETTING_VALUE = re.compile(r'[A-Za-z][A-Za-z0-9]* = .*')
# Names rendered by cf_setting_value_name in privacy.c, including the WinHid
# options documented in rdchid-options.md and the shared touch settings.
CLIENT_SETTINGS = frozenset("""
    autoscroll autoscrollspeed backkeys bootwaitms button1 button2 button3 button4 button5
    clockcheck debuglevel debugport
    disablekeyboard disablemouse forwardkeys hotkey i2chid i2chidaml i2chidgpio invert
    keyboardlayout keyboardnumlock
    keyboardrepeatdelay keyboardrepeatrate lines middlebutton mouseaccel mouseinvertwheel
    mousespeed mouseswapbuttons noautoscroll nopolltimer options pcireloc ps2 ps2byd ps2mouserate
    ps2mouseresolution
    ps2poll ps2touchpad reportwheel serialtouch smbus smbustouchpad stickdraghyst stickdrifttime
    stickenable stickextdevice stickgain stickinertia stickjenks stickmiddlebutton
    stickmiddlescroll stickmindrag stickpressselect stickreach stickresetcheck sticksensitivity stickskipback
    stickspeed stickthresh sticktwohand stickupthresh stickztime swipe3left swipe3right tap1 tap2
    tap3 timerresolution touchdoubletapslop touchdoubletapsnap touchdoubletaptime touchenable touchfeedback
    touchfourfingerdown touchfourfingerleft touchfourfingerright touchfourfingertap
    touchfourfingerup touchhold touchholdtime touchhorizontalscroll touchinvertx touchinverty
    touchmultifinger touchnative touchnativeauto touchnaturalscroll touchpadaccel
    touchpadcorneraction1 touchpadcorneraction2 touchpadcorneraction3 touchpadcorneraction4
    touchpadcornerright touchpadcornertap touchpaddisabletyping touchpaddisablewithmouse touchpaddraglock
    touchpadedgescroll touchpadedgetap touchpadenable touchpadgestures touchpadpalm touchpadpinch
    touchpadscroll touchpadscrollcircular touchpadscrollspeed touchpadspeed touchpadswipe
    touchpadtap touchpadtapdrag touchpadtaptime touchpadtwofingerright touchpenhold touchpinchzoom touchrotation
    touchscrollstep touchswapxy touchtapslop touchthreefingerdown touchthreefingerleft
    touchthreefingerright touchthreefingertap touchthreefingerup touchtwofingerscroll
    touchtwofingertap touchtwofingertaptime touchxmax touchxmin touchymax touchymin
    touchzoomctrlhold touchzoomstep trayicon wheellines wheelmode wheeltarget xbuttons
""".split())
STRING_SETTINGS = {'options', 'backkeys', 'forwardkeys', 'noautoscroll'}
# The title ends with the product version of the build under test.
WINDOW_TITLE = re.compile(r'RDC WinHID Settings \d+(?:\.\d+){3}', re.I)
UNREAD = 'Not read on this version of the driver.'
NO_SETTINGS = 'No settings found.'
WINHID_PATH = r'Software\RDC\WinHid'
WINHID_REG_KEY = 'HKEY_LOCAL_MACHINE\\' + WINHID_PATH
SETUP_CANARY = 'rdcrigprivacy'
SETTINGS_CANARY = ('SecretToken', 'rig-private-canary')
MACHINE_SETTINGS = ('HKLM\\' + WINHID_PATH).lower()
USER_SETTINGS = ('HKCU\\' + WINHID_PATH).lower()
NT_SETTINGS = {USER_SETTINGS, 'rdcps2', 'rdcsmb', 'rdchidi', 'rdchidc', 'rdctouch',
               'platps2', 'platsmb', 'plathidi'}
DEVICE_SETTINGS = re.compile(r'device[0-9]+')
REG_QUOTED = r'"((?:[^"\\]|\\["\\])*)"'
WINDOWS_INVENTORY_UNAVAILABLE = 'Some Windows device information could not be read.'
LOADED = 'State: loaded'
NOT_LOADED = 'RDCHID.VXD is not loaded.'
LOG_HEADINGS = ('Start head', 'Ring (oldest first)')
LOG_WARNING = 'The log level is 2: pointer and touch reports are in the log.'
VXD_LOG_LEVEL = re.compile(r'RDCHID\.VXD log level: ([012])')
EMPTY_LOG = 'No log bytes captured.'
LOG_SOURCE = re.compile(r'(?:[A-Za-z0-9_-]+|serial log): \S.*')
LOG_FLAGS = r'Log flags: [0-9A-F]{8}'
LOG_METADATA = re.compile(
    rf'{LOG_FLAGS}|Start head full\.|Ring full\.|Bytes lost: [0-9]+|'
    r'(?:RDCHID\.VXD log level|Log level): [0-9]+|'
    rf'{re.escape(LOG_WARNING)}|'
    r'File: RDCHID\.VXD|Version: [0-9]+\.[0-9]+|State: loaded|'
    r'Start type: (?:[0-9]+|Windows device initialization)|Platform: PLAT\.VXD|'
    r'File version: [0-9]+(?:\.[0-9]+){3}')
ORDINARY_LINE = re.compile(r'^(?:ps2(?:tp)?|vxd|smb(?:tp)?|i2c|pnp|touch|kbd|kbc):', re.M | re.I)
KEY_DATA = re.compile(
    r'\b(?:scan[ -]?code|key[ -]?(?:state|byte|code)|WM_KEY(?:DOWN|UP)|'
    r'(?:kbd|keyboard)\s*:\s*(?:[0-9a-f]{2}\b|.*\b(?:make|break|data)\b))', re.I)
# Set 1 make and break bytes for the injected a, x, z taps.
INJECTED_BREAKS = {'9e': '1e', 'ad': '2d', 'ac': '2c'}
SCAN_BYTE = r'(?:0x|\\x)?(1e|9e|2d|ad|2c|ac)h?'
# Match byte tokens and compact hex dumps without matching inside words.
SCAN_RUN = re.compile(rf'(?<![0-9a-z])(?:{SCAN_BYTE})+(?![0-9a-z])', re.I | re.ASCII)
SCAN_TOKEN = re.compile(SCAN_BYTE, re.I | re.ASCII)
# Keep recognizing the report prefixes and earlier packet spellings from vxddiag.c.
PACKET_BODY = (r'[ \t]+(?:(?:aux|pointer|touch(?:pad)?) )?(?:packet|report|input)'
               r'(?:[ \t]|:|#)[ \t]*(?:[0-9a-f]|[xyz][=:])')
PACKET = re.compile(r'^(?:ps2|smb|i2c):' + PACKET_BODY, re.I | re.M)
PS2_REPORT = re.compile(r'ps2: report ([0-9]+) bytes: ([0-9a-f]{2}(?: [0-9a-f]{2})*)', re.I)
PS2_PACKET = re.compile(r'ps2: packet [0-9a-f]{2}(?: [0-9a-f]{2})*', re.I)
EVENT = re.compile(r'([0-9]+) (WM_[A-Z]+) (-?[0-9]+)(?: (-?[0-9]+))?')
PROBE_ANCHOR = re.compile(r'inject-(begin|end) ([0-9]+)')
# Match the delayed delivery allowance in the guest probe's timing contract.
PROBE_TAIL_MS = 1500
PROBE_DRAIN_MS = 2000
PROBE_KEYS = {'WM_KEYDOWN', 'WM_KEYUP'}
PROBE_KEY_SEQUENCE = ('a', 'x', 'z')
PROBE_WHEEL = {'WM_MOUSEWHEEL', 'WM_VSCROLL'}
PROBE_BUTTONS = {f'WM_{button}BUTTON{event}' for button in 'LRMX'
                 for event in ('DOWN', 'UP', 'DBLCLK')}
PROBE_EVENTS = {
    'drag': {'WM_MOUSEMOVE'} | PROBE_BUTTONS,
    'move-one': {'WM_MOUSEMOVE'},
    'move-two': {'WM_MOUSEMOVE'},
    'move-three': {'WM_MOUSEMOVE'},
    'move-four': {'WM_MOUSEMOVE'},
    'tap': PROBE_BUTTONS,
    'keys': {'WM_MOUSEMOVE'} | PROBE_KEYS | PROBE_BUTTONS,
    'scroll-down': PROBE_WHEEL | PROBE_BUTTONS,
    'scroll-up': PROBE_WHEEL | PROBE_BUTTONS,
}
PROBE_MESSAGES = set().union(*PROBE_EVENTS.values())
SNAP_ORDINALS = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ'
SNAP_NAME = re.compile(r'[1-9A-C][0-3][0-9][0-2][0-9][0-5][0-9][A-Z]\.[SR][0-9A-Z]')


MARKER = re.compile(
    r'E0 (?:SETUP (?:OK (?:nt|9x)|FAIL (?:nt|9x copy))|BOOT (?:nt|9x)|'
    r'NOTE (?:copy-failed|no-reg-file [A-Z])|POWEROFF|NATIVE95 shutdown|'
    r'(?:BEGIN|END|ERROR|WANT|PROBE-BEGIN|DONE|LOG-BEGIN|LOG-END|FILES-BEGIN|FILES-END) [\w-]+|'
    r'CHECK [\w-]+ (?:PASS|FAIL)|EXIT [\w-]+ =[0-9]+|'
    r'UI-WINDOW [01] [01] [^\r\n]+|'
    r'UI-PATH [A-Za-z]:\\[^\r\n]+|'
    r'UI (?:main|file|folder|other|unfocused|closed|report-saved|snapshot-saved|snapshot-unavailable|quick-saved)|'
    r'LOG-MISSING [\w-]+ \S+|FILE-BEGIN [\w-]+ [\w./-]+ [0-9]+|'
    r'FILE-END [\w-]+ [\w./-]+)', re.ASCII)
VXD_REG_KEY = r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\VxD\RDCHID'
START_TYPE = re.compile(r'Start type: (?:[0-9]+|Windows device initialization)')


def serial_markers(rows):
    """Yield marker positions and text, leaving transfer body lines intact."""
    end = None
    for index, row in enumerate(rows):
        offset = row.find('E0 ')
        if offset < 0:
            continue
        marker = row[offset:].rstrip(' \t\r')
        if end is not None:
            if marker == end and (offset == 0 or end != 'E0 LOG-END controller-enum'):
                yield index, marker
                end = None
            continue
        if not MARKER.fullmatch(marker):
            continue
        yield index, marker
        if marker.startswith('E0 LOG-BEGIN '):
            end = 'E0 LOG-END ' + marker.removeprefix('E0 LOG-BEGIN ')


def text(data):
    if data.startswith(b'\xff\xfe'):
        return data.decode('utf-16', errors='replace')
    return data.decode('latin-1')


@dataclass(frozen=True)
class Capture:
    serial: str = ''
    played: tuple = ()
    screenshot: bool = False
    screenshot_error: str = ''
    driver_log: str | None = None
    model: dict | None = None

    @cached_property
    def rows(self):
        return self.serial.split('\n')

    @cached_property
    def markers(self):
        return dict(serial_markers(self.rows))

    def has(self, line):
        return line in self.markers.values()

    def count(self, line):
        return sum(marker == line for marker in self.markers.values())

    def checked(self, name):
        return self.count(f'E0 CHECK {name} PASS') == 1 and not self.has(f'E0 CHECK {name} FAIL')

    def phase_completed(self, tag, os_family):
        markers = [line for line in self.markers.values()
                   if line.startswith(('E0 BOOT ', 'E0 BEGIN ', 'E0 END ', 'E0 ERROR '))
                   or line == 'E0 POWEROFF']
        return markers == [f'E0 BOOT {os_family}', f'E0 BEGIN {tag}', f'E0 END {tag}', 'E0 POWEROFF']

    def ui_window(self):
        # The runner takes the picture on the initial main state, before
        # issuing menu keys. A later title cannot attest to that capture.
        started = False
        readings = []
        for marker in self.markers.values():
            if marker == 'E0 WANT window':
                started = True
            elif started and marker.startswith('E0 UI-WINDOW '):
                readings.append(marker.split(' ', 4)[2:])
            elif started and marker == 'E0 UI main':
                return readings
        return []

    def ui_action(self, action):
        milestones = ('report-saved', 'snapshot-saved', 'snapshot-unavailable', 'quick-saved', 'closed')
        markers = [milestones.index(line[6:]) for line in self.markers.values()
                   if line.startswith('E0 UI ') and line[6:] in milestones]
        return (milestones.index(action) in markers and markers == sorted(set(markers))
                and not (1 in markers and 2 in markers))

    def missing(self, name):
        return any(marker.startswith(f'E0 LOG-MISSING {name} ') for marker in self.markers.values())

    def transfer(self, start, end):
        frames = [(index, marker) for index, marker in self.markers.items() if marker in (start, end)]
        if [marker for _, marker in frames] != [start, end]:
            return None
        return range(frames[0][0] + 1, frames[1][0])

    def block(self, name):
        if self.missing(name):
            return None
        rows = self.transfer(f'E0 LOG-BEGIN {name}', f'E0 LOG-END {name}')
        # The Enum listing is registry data: a CR at its end is data, not a line end.
        return ('\n'.join(self.rows[i] for i in rows).strip('\n' if name == 'controller-enum' else '\r\n')
                if rows is not None else None)

    def exit(self, name):
        pattern = re.compile(rf'E0 EXIT {re.escape(name)} =([0-9]+)')
        codes = [match[1] for line in self.markers.values() if (match := pattern.fullmatch(line))]
        return int(codes[0]) if len(codes) == 1 else None

    def files(self, group):
        """None means the transfer was missing, truncated, or inconsistent."""
        if self.missing(group):
            return None
        rows = self.transfer(f'E0 FILES-BEGIN {group}', f'E0 FILES-END {group}')
        if rows is None:
            return None
        entries = {}
        paths = set()
        lines = (self.markers.get(i, self.rows[i]) for i in rows)
        for line in lines:
            header = re.fullmatch(rf'E0 FILE-BEGIN {group} ([\w./-]+) (\d+)', line, re.ASCII)
            if not header:
                return None
            name, length = header.groups()
            path = name.casefold()
            if path in paths or any(not part or part.endswith('.') or re.fullmatch(
                    r'(?:CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(?:\..*)?', part, re.I)
                    for part in name.split('/')):
                return None
            paths.add(path)
            encoded = []
            for line in lines:
                if line == f'E0 FILE-END {group} {name}':
                    break
                if not re.fullmatch(r'[0-9a-fA-F]+', line):
                    return None
                encoded.append(line)
            else:
                return None
            try:
                entries[name] = bytes.fromhex(''.join(encoded))
            except ValueError:
                return None
            if len(entries[name]) != int(length):
                return None
        return entries

    def events(self, name, *, keys_in_window=False, include_late=False):
        log = (self.block(name) or '').splitlines()
        phases = (f'E0 WANT {name}', f'E0 PROBE-BEGIN {name}', f'E0 LOG-BEGIN {name}')
        markers = tuple(line for line in self.markers.values() if line in phases)
        if (markers != phases or self.played.count(name) != 1 or not log
                or not (end := re.fullmatch(r'end ([0-9]+)', log[-1]))):
            return False, []
        relevant = PROBE_EVENTS[name]
        end_tick = int(end[1])
        events = []
        began = False
        cutoff = None
        previous = 0
        start_tick = None
        for line in log[:-1]:
            anchor = PROBE_ANCHOR.fullmatch(line)
            row = EVENT.fullmatch(line)
            if not (anchor or row):
                return False, []
            tick = int(anchor[2] if anchor else row[1])
            if not previous <= tick <= end_tick:
                return False, []
            previous = tick
            if anchor:
                if anchor[1] == 'begin' and not began:
                    began = True
                    start_tick = tick
                elif anchor[1] == 'end' and began and cutoff is None and tick > start_tick:
                    cutoff = tick + PROBE_TAIL_MS
                else:
                    return False, []
                continue
            _, msg, a, b = row.groups()
            if msg not in PROBE_MESSAGES or (b is None) != (msg in PROBE_KEYS or msg == 'WM_VSCROLL'):
                return False, []
            if b is None:
                if not 0 <= int(a) <= 0xffff:
                    return False, []
            elif not (-0x8000 <= int(a) <= 0x7fff and
                      (-0x8000 <= int(b) <= 0x7fff if msg != 'WM_MOUSEWHEEL' else 0 <= int(b) <= 0xffff)):
                return False, []
            if msg in relevant:
                if not began:
                    if name != 'tap' and msg in PROBE_BUTTONS:
                        continue
                    return False, []
                # The guest clock can stretch a driver-held tap past the tail.
                if (cutoff is None or include_late or (name == 'tap' and msg == 'WM_LBUTTONUP')
                        or (tick <= cutoff and not (keys_in_window and msg in PROBE_KEYS))):
                    events.append((tick, msg, a, b))
        return cutoff is not None and cutoff - PROBE_TAIL_MS + PROBE_DRAIN_MS <= end_tick, events


def reg_section(reg, section):
    sections = re.findall(r'^\[' + re.escape(section) + r'\][ \t]*\n(.*?)(?=^\[|\Z)',
                          reg, re.I | re.M | re.S)
    return sections[0] if len(sections) == 1 else ''


def registry_setting_value(raw):
    if match := re.fullmatch(REG_QUOTED, raw):
        return re.sub(r'\\(["\\])', r'\1', match[1])
    if re.fullmatch(r'dword:[0-9a-f]{8}', raw, re.I):
        return str(int(raw[6:], 16))
    match = re.fullmatch(r'hex(?:\(([127])\))?:([0-9a-f]{2}(?:,[0-9a-f]{2})*)', raw, re.I)
    if match is None:
        return None
    kind, octets = match.groups()
    data = bytes.fromhex(octets.replace(',', ' '))
    # cf_reg_number renders both REG_DWORD and four-byte REG_BINARY as unsigned decimal.
    if kind is None:
        return str(int.from_bytes(data, 'little')) if len(data) == 4 else None
    # REGEDIT4 and the client's ANSI registry calls use the same guest bytes.
    value = data.decode('latin-1')
    if kind != '7':
        return value[:-1] if value.endswith('\0') and '\0' not in value[:-1] else None
    return ' / '.join(value.partition('\0\0')[0].rstrip('\0').split('\0'))


def registry_settings(export):
    # winreport.c lists the WinHid key and its immediate DeviceN children.
    # Diagnostics and other descendant keys have no settings section in the client.
    expected = {}
    withheld = []
    values = None
    names = set()
    root = WINHID_REG_KEY.lower()
    for row in re.sub(r',\\[ \t]*\r?\n[ \t]*', ',', export).split('\n'):
        row = row.strip()
        if row.startswith('['):
            values = None
            if not row.endswith(']'):
                return None
            path = row[1:-1].lower()
            if path != root and not (path.startswith(root + '\\')
                                     and DEVICE_SETTINGS.fullmatch(path[len(root) + 1:])):
                continue
            key = MACHINE_SETTINGS + path[len(root):]
            if key in expected:
                return None
            values = expected[key] = {}
            names = set()
        elif row and not row.startswith(';') and values is not None:
            if row.startswith('@='):
                continue
            match = re.fullmatch(REG_QUOTED + r'=(.*)', row)
            if match is None:
                return None
            name, raw = match.groups()
            name = re.sub(r'\\(["\\])', r'\1', name).lower()
            if name in names:
                return None
            names.add(name)
            value = registry_setting_value(raw)
            if (name in CLIENT_SETTINGS and name.startswith('stick') and name != 'stickmiddlescroll' and
                    value == '4294967295' and raw.lower().startswith(('dword:', 'hex:'))):
                continue        # the client leaves out a stick setting nobody set
            if name not in CLIENT_SETTINGS:
                # The client declines undisclosed names before it queries their data.
                withheld.append((key, name, raw, value))
                continue
            # The client reads these strings as REG_SZ and accepts DWORD or four-byte
            # REG_BINARY for numbers. Rendered strings alone cannot prove the type.
            if name == 'serialtouch':
                valid = raw.lower() in ('""', 'hex(1):00')
            elif name in STRING_SETTINGS:
                valid = raw.lower().startswith(('"', 'hex(1):'))
            else:
                valid = raw.lower().startswith(('dword:', 'hex:'))
            if value is None or not valid:
                return None
            values[name] = value
    return (expected, withheld) if MACHINE_SETTINGS in expected else None


def settings_dump(body, nt):
    """Return the client's settings grouped by source, or None for incomplete evidence."""
    rows = body.replace('\r\n', '\n').removesuffix('\n').split('\n')
    empty = bool(rows and rows[-1] == NO_SETTINGS)
    if empty:
        rows.pop()
    roots = NT_SETTINGS if nt else {MACHINE_SETTINGS, USER_SETTINGS}
    groups = {}
    root = key = None
    for row in rows:
        name = row.lower()
        if name in roots:
            root = key = name
        elif root is not None and DEVICE_SETTINGS.fullmatch(name):
            key = root + '\\' + name
        elif key is not None and SETTING_VALUE.fullmatch(row):
            name, value = row.split(' = ', 1)
            name = name.lower()
            if name == 'serialtouch' and root == MACHINE_SETTINGS:
                valid = value == ''
            elif name in STRING_SETTINGS:
                valid = value not in ('<unreadable>', '<unsupported value type>')
            else:
                valid = re.fullmatch(r'0|[1-9][0-9]{0,9}', value) and int(value) <= 0xffffffff
            if name in groups[key] or name not in CLIENT_SETTINGS or not valid:
                return None
            groups[key][name] = value
            continue
        else:
            return None
        if key in groups:
            return None
        groups[key] = {}
    return groups if empty == (not any(groups.values())) else None


def sidecar_ok(data, expected, nt):
    body = text(data).replace('\r\n', '\n')
    if nt:
        if not body.startswith(UNREAD + '\n'):
            return False
        body = body.removeprefix(UNREAD + '\n')
    return expected is not None and settings_dump(body, nt) == expected


REFUSAL_DRIVERS = ('Unknown driver', 'RDCHID.EXE', 'RDCHID.386', VXD_FILE, 'RDCPS2.SYS',
                   'RDCSMB.SYS', 'RDCHIDI.SYS', 'RDCTOUCH.SYS', 'RDCTSER.SYS')


def refusal_wire(data):
    # The staged drivers and client use the version 1 fixed-size record in rdchdiag.h.
    if len(data) != 320 or data[:4] != b'RHRF':
        return None
    version, size, driver = struct.unpack_from('<3I', data, 4)
    (count,) = struct.unpack_from('<I', data, 104)
    if version != 1 or size != len(data) or not 0 < driver < len(REFUSAL_DRIVERS) or count > 8:
        return None
    values = struct.unpack_from('<12I', data, 16)
    # Earlier PS/2 records could carry an unverified byte from the data port.
    if values[2] == 1 and any(struct.unpack_from('<I', data, 192 + i * 8)[0] == 26
                              for i in range(count)):
        return None
    return driver, values


def refusal_records(reg):
    # A second copy of the key would hide its records from the checks below.
    if len(re.findall(r'^\[' + re.escape(WINHID_REG_KEY + r'\Diagnostics') + r'\][ \t]*$',
                      reg, re.I | re.M)) > 1:
        return None
    section = reg_section(reg, WINHID_REG_KEY + r'\Diagnostics')
    records = []
    slots = set()
    for row in re.sub(r',\\\n[ \t]*', ',', section).splitlines():
        if not re.match(r'^"Refusal[0-7]"', row, re.I):
            continue
        match = re.fullmatch(r'"Refusal([0-7])"=hex:([0-9a-f]{2}(?:,[0-9a-f]{2}){319})', row, re.I)
        if not match or match[1] in slots:
            return None
        slots.add(match[1])
        data = bytes.fromhex(match[2].replace(',', ' '))
        wire = refusal_wire(data)
        if wire is None or wire[0] != 3:
            return None
        records.append(wire[1][2:5])
    return records


def reported_refusal(report, source, function, step, reason, explanation):
    section = report_section(report, 'Refusal records', 'Drivers and logs')
    headers = list(REFUSAL_HEADING.finditer(section))
    matches = []
    for i, header in enumerate(headers):
        if header[0] != f'{VXD_FILE} ({source}) - Why: {explanation}':
            continue
        end = headers[i + 1].start() if i + 1 < len(headers) else len(section)
        body = section[header.end():end]
        if all(re.findall(rf'^{key}: (.*)$', body, re.M) == [str(value)]
               for key, value in (('Function', function), ('Step', step), ('Reason', reason))):
            matches.append(header)
    return len(matches) == 1


def earlier_refusal(report):
    return reported_refusal(report, 'from an earlier start', 1, 6, 34,
                            'no interrupt from the PS/2 mouse port')


def report_ps2_ok(devices, state):
    entries = re.split(rf'^({DRIVER_DEVICE.pattern})$', '\n'.join(devices), flags=re.M)
    ps2 = [(heading, entry.split('\n')) for heading, entry in zip(entries[1::2], entries[2::2])
           if re.findall(r'^Function: (.*)$', entry, re.M) == ['1']]
    return (len(ps2) == 1 and ps2[0][0] == f'PS/2 Synaptics ({VXD_FILE}) - {state}'
            and len(index := field_rows(ps2[0][1], 'Device index:')) == 1
            and re.fullmatch(r'Device index: [0-9]+', index[0])
            and all(field_rows(ps2[0][1], field + ':') == [f'{field}: {value}']
                    for field, value in NAV50_REPORT.items()))


def button_events(rows):
    return [f'{msg} at {tick} ms' for tick, msg, _, _ in rows if msg in PROBE_BUTTONS]


def positions(rows):
    return {(x, y) for _, msg, x, y in rows if msg == 'WM_MOUSEMOVE'}


# Block numbers and lengths from rdchdiag.h and hid_snapshot_answer.
PS2_SNAPSHOT_LENGTHS = {1: 4, 3: 12, 4: 40}
SNAPSHOT_HEADINGS = ('', 'PS/2 identify', 'PS/2 queries', '8042 state', 'PS/2 protocol state',
                     'PS/2 packets', 'SMBus RMI4 queries', 'SMBus ELAN queries',
                     'SMBus host state', 'SMBus reports')


SNAPSHOT_FIELDS = {
    1: ('Identity',),
    3: ('8042 status byte', 'Aux interrupt evidence'),
    4: ('Protocol', 'State', 'Reason', 'Route', 'X minimum', 'X maximum',
        'Y minimum', 'Y maximum', 'X units/mm', 'Y units/mm'),
}


# ps2tp.c's syn_probe records op 1 via syn_query, and op 5 when setting
# mode with rate 14h. qemu-models/hw/input/synpad.c gives NAV50 caps D04731
# (five extended queries advertised) and ext0c 0A0000 (maximum coordinates).
# This takes 09h, 0Ch and 0Dh but not 0Fh. ps2.c's ps2_program returns from
# the successful pad path before the fallback mouse's F2/E1 commands.
NAV50_QUERIES = {
    (1, 0x00): None,  # Take the identity from the paired Devices entry.
    (1, 0x03): b'\x01\xc0\xb1',
    (1, 0x02): b'\xd0\x47\x31',
    (1, 0x09): b'\xa4\x00\x00',
    (1, 0x0C): b'\x0a\x00\x00',
    (1, 0x08): b'\x55\x80\x40',
    (1, 0x0D): b'\xaf\x56\x90',
    (5, 0x14): b'\xc1',
}

# synpad.c provides the ID, maxima and resolution. ps2tp.c derives the
# model from the ID and uses its default minima for this profile.
NAV50_REPORT = {
    'Model': 'Synaptics 7.2', 'Protocol': '4', 'Route': '1', 'Firmware 1': '00024717',
    'X minimum': '000005C0', 'X maximum': '000015EC',
    'Y minimum': '00000580', 'Y maximum': '0000120A',
    'X units/mm': '85', 'Y units/mm': '64',
}


def report_ps2_devices(report):
    section = report_section(report, 'Devices', 'Refusal records')
    entries = re.split(r'^(.+ \(RDCHID\.VXD\) - .+)$', section, flags=re.M)
    devices = {}
    # winreport.c writes state and reason in the heading, then decimal
    # identification and resolution fields and hexadecimal firmware and bounds.
    formats = {'Device index': 10, 'Function': 10, 'Firmware 1': 16,
               'Protocol': 10, 'Route': 10, 'X minimum': 16, 'X maximum': 16,
               'Y minimum': 16, 'Y maximum': 16, 'X units/mm': 10, 'Y units/mm': 10}
    for ordinal, (heading, entry) in enumerate(zip(entries[1::2], entries[2::2])):
        values = {}
        for field, base in formats.items():
            rows = re.findall(rf'^{re.escape(field)}: (.*)$', entry, re.M)
            pattern = r'[0-9]+' if base == 10 else r'[0-9A-F]{8}'
            if len(rows) == 1 and re.fullmatch(pattern, rows[0]):
                values[field] = int(rows[0], base)
        index = values.get('Device index')
        if (ordinal >= len(SNAP_ORDINALS) or index is None or index in devices
                or heading != 'PS/2 Synaptics (RDCHID.VXD) - Served'
                or len(values) != len(formats) or values['Function'] != 1):
            return {}
        values.update(State=1, Reason=0)
        devices[index] = (SNAP_ORDINALS[ordinal], values['Firmware 1'],
                          tuple(values[field] for field in SNAPSHOT_FIELDS[4]))
    return devices


def snapshot_queries(data, identity):
    # report.c decodes op, byte count and a little-endian address, then dumps 16 bytes per line.
    if len(data) > 2048:
        return None
    pos = 0
    lines = []
    seen = set()
    while pos < len(data):
        if len(data) - pos < 4:
            return None
        op, length, address = struct.unpack_from('<BBH', data, pos)
        pos += 4
        if length > len(data) - pos:
            return None
        key = (op, address)
        if key in NAV50_QUERIES:
            expected = NAV50_QUERIES[key]
            if expected is None:
                if identity > 0xffffff:
                    return None
                expected = identity.to_bytes(3, 'big')
            if key in seen or data[pos:pos + length] != expected:
                return None
            seen.add(key)
        lines.append(f'Operation {op}, address {address:04X}')
        for offset in range(pos, pos + length, 16):
            lines.append(data[offset:min(offset + 16, pos + length)].hex(' ').upper())
        pos += length
    return lines if seen == NAV50_QUERIES.keys() else None


def snapshot_pair_ok(data, decoded, device):
    if len(data) < 32 or data[:4] != b'RHSN':
        return False
    version, size, driver, index, function, flags, level = struct.unpack_from('<7I', data, 4)
    expected_index, identity, state = device
    if (version, size, driver, index, function, level) != (1, len(data), 3, expected_index, 1, 1):
        return False
    if flags & ~1:
        return False

    pos = 32
    blocks = {}
    while pos < size:
        if size - pos < 8:
            return False
        kind, length = struct.unpack_from('<II', data, pos)
        pos += 8
        if kind in blocks or length > size - pos:
            return False
        payload = data[pos:pos + length]
        if kind == 2:
            fields = snapshot_queries(payload, identity)
            if fields is None:
                return False
        else:
            # Level 1 has no PS/2 packets, and this device has no SMBus blocks.
            if PS2_SNAPSHOT_LENGTHS.get(kind) != length:
                return False
            values = tuple(value for (value,) in struct.iter_unpack('<I', payload))
            if (kind == 1 and values != (identity,)) or (kind == 4 and values != state):
                return False
            if kind == 3:
                reserved, status, evidence = values
                if reserved != 0xffffffff or status > 0xff or not evidence:
                    return False
                values = (status, evidence)
            fields = [f'{label}: {value:08X}' for label, value in zip(SNAPSHOT_FIELDS[kind], values)]
        blocks[kind] = fields
        pos += length
    if blocks.keys() != PS2_SNAPSHOT_LENGTHS.keys() | {2}:
        return False

    header = ['RDCHID.VXD', f'Driver device index: {index}', f'Function: {function}',
              f'Flags: {flags:08X}', f'Log level: {level}']
    if flags & 1:
        header.append('Some start queries did not fit.')
    header.append('Withheld below log level 2.')
    for kind, fields in blocks.items():
        header.extend((SNAPSHOT_HEADINGS[kind], *fields))
    return text(decoded).splitlines() == header


def snapshot_pairs(entries, report):
    pairs = {name for name in entries if SNAP_NAME.fullmatch(name)}
    devices = report_ps2_devices(report)
    if not pairs or not devices:
        return set()
    for base in {name[:8] for name in pairs}:
        # The first seven characters encode month (1-C), day, hour and minute.
        if not valid_time(2000, int(base[0], 16), int(base[1:3]), int(base[3:5]), int(base[5:7])):
            return set()
        expected = {f'{base}.{kind}{ordinal}' for ordinal, _, _ in devices.values() for kind in 'RS'}
        if expected != {name for name in pairs if name[:8] == base}:
            return set()
        for index, (ordinal, identity, state) in devices.items():
            if not snapshot_pair_ok(entries[f'{base}.R{ordinal}'], entries[f'{base}.S{ordinal}'],
                                    (index, identity, state)):
                return set()
    return pairs


def section_result(rows, evidence, empty, unavailable, incomplete):
    errors = [row for row in rows if row in unavailable]
    if incomplete != bool(errors) or len(errors) != len(set(errors)):
        return False
    if empty in rows:
        return rows == [empty]
    return evidence or bool(errors)


def vxd_start_type(export):
    if not export:
        return None
    if not re.search(r'^\[' + re.escape(VXD_REG_KEY) + r'\][ \t]*$', export, re.I | re.M):
        if export.strip() == 'REGEDIT4':
            return 'Start type: Windows device initialization'
        return None
    section = reg_section(export, VXD_REG_KEY)
    values = re.findall(r'^"Start"=(.*)$', section, re.I | re.M)
    if len(values) != 1:
        return None
    value = values[0].strip().lower()
    if re.fullmatch(r'dword:[0-9a-f]{8}', value):
        return f'Start type: {int(value[6:], 16)}'
    if re.fullmatch(r'hex:[0-9a-f]{2}(?:,[0-9a-f]{2}){0,3}', value):
        number = int.from_bytes(bytes.fromhex(value[4:].replace(',', ' ')), 'little')
        return f'Start type: {number}'
    return None


RETIRED_AUX_BIT_PHRASE = re.compile(r'\b8042 aux interrupt bit (?:[01]|unknown)\b', re.I)
RETIRED_AUX_BIT = re.compile(r'^[ \t]*ps2: .*' + RETIRED_AUX_BIT_PHRASE.pattern, re.I | re.M)


def log_reading(rows):
    if any(RETIRED_AUX_BIT.search(row) for row in rows):
        return False
    if any(rows.count(heading) != 1 for heading in LOG_HEADINGS):
        return False
    head, ring = (rows.index(heading) for heading in LOG_HEADINGS)
    flags_rows = field_rows(rows, 'Log flags:')
    if head >= ring or len(flags_rows) != 1 or not re.fullmatch(LOG_FLAGS, flags_rows[0]):
        return False
    flags_at = rows.index(flags_rows[0])
    if flags_at >= head:
        return False
    flags = int(flags_rows[0].split()[-1], 16)
    if flags & ~0x1f:
        return False
    metadata = []
    for bit, line in ((2, 'Start head full.'), (1, 'Ring full.')):
        if rows.count(line) != bool(flags & bit):
            return False
        if flags & bit:
            metadata.append(line)
    lost = field_rows(rows, 'Bytes lost:')
    if lost and (len(lost) != 1 or not re.fullmatch(r'Bytes lost: [0-9]{1,10}', lost[0])
                 or int(lost[0].split()[-1]) >= 0xffffffff):
        return False
    if rows[flags_at + 1:head] != metadata + lost:
        return False
    ring_rows = rows[ring + 1:]
    # The oldest bytes of a full ring can start partway through a PS/2 line.
    if flags & 1 and ring_rows and RETIRED_AUX_BIT_PHRASE.search(ring_rows[0]):
        return False
    for full, part in ((flags & 2, rows[head + 1:ring]), (flags & 1, ring_rows)):
        body = [row for row in part if row]
        if (not body or UNREAD in body or NOT_LOADED in body
                or any(LOG_METADATA.fullmatch(row) for row in body)):
            return False
        if EMPTY_LOG in body:
            if full or body != [EMPTY_LOG]:
                return False
        elif not any(row == 'Withheld below log level 2.' or LOG_SOURCE.fullmatch(row) for row in body):
            return False
    return True


def keyboard_data_present(log):
    if RETIRED_AUX_BIT.search(log):
        return True
    if re.search(r'^[ \t]*i2c: report [0-9]+ bytes\b|'
                 r'^[ \t]*ps2: .*8042 command byte read (?:succeeded|failed)\b',
                 log, re.I | re.M):
        return True
    rows = [row for line in log.splitlines() if (row := line.strip())
            and not PACKET.match(row)]
    if KEY_DATA.search('\n'.join(rows)):
        return True
    makes = set()
    for row in rows:
        for run in SCAN_RUN.finditer(row):
            for byte in SCAN_TOKEN.findall(run[0].lower()):
                if INJECTED_BREAKS.get(byte) in makes:
                    return True
                if byte not in INJECTED_BREAKS:
                    makes.add(byte)
    return False


def ps2_packet_present(log):
    for row in log.split('\n'):
        if PS2_PACKET.fullmatch(row):
            return True
        report = PS2_REPORT.fullmatch(row)
        if report and report[1] == str(len(report[2].split())):
            return True
    return False


def field_rows(rows, prefix):
    return [row for row in rows if row.startswith(prefix)]


def log_level_rows(rows):
    return field_rows(rows, f'{VXD_FILE} log level:')


def vxd_banner(level):
    return f'{VXD_STARTUP}{VXD_VERSION}, log level {level}'


def log_warning_rows(rows):
    return [row for row in rows if row.casefold() == LOG_WARNING.casefold()]


def log_output_ok(rows, level, *, report=False):
    if not log_reading(rows):
        return False
    if level is not None and any(not level or row != vxd_banner(level)
                                 for row in field_rows(rows, VXD_STARTUP)):
        return False
    flags = next(i for i, row in enumerate(rows) if re.fullmatch(LOG_FLAGS, row))
    header = []
    levels = log_level_rows(rows)
    if report:
        reported = VXD_LOG_LEVEL.fullmatch(levels[0]) if len(levels) == 1 else None
        if not reported or (level is not None and int(reported[1]) != level):
            return False
        level = int(reported[1])
        header = levels
    elif levels:
        return False

    warnings = [LOG_WARNING] if level == 2 else []
    header = header + warnings
    prefix = rows[:flags]
    return (log_warning_rows(rows) == warnings
            and (prefix[-len(header):] == header if report else prefix == header)
            and (level != 2 or 'Withheld below log level 2.' not in rows))


def report_lines(report):
    # A saved report uses CRLF. ANSI bytes such as 0x85 are part of a row.
    return report.replace('\r\n', '\n').split('\n')


def report_heading_positions(lines):
    positions = {heading: [] for heading in HEADINGS}
    for index, line in enumerate(lines):
        # A refusal step name can repeat a heading without its blank separator.
        if line in positions and (index == 0 or lines[index - 1] == ''):
            positions[line].append(index)
    return positions


def report_section(report, heading, following):
    lines = report_lines(report)
    positions = report_heading_positions(lines)
    starts, ends = positions[heading], positions[following]
    if len(starts) != 1 or len(ends) != 1 or starts[0] >= ends[0]:
        return ''
    return '\n'.join(lines[starts[0] + 1:ends[0]])


def report_log(report):
    drivers = report_section(report, 'Drivers and logs', 'Settings')
    return drivers if log_reading(drivers.split('\n')) else None


def report_log_matches(command_log, report):
    saved = report_log(report)
    if not saved or not log_reading(command_rows := report_lines(command_log)):
        return False

    def buffers(rows):
        head, ring = (rows.index(heading) for heading in LOG_HEADINGS)
        return tuple('\n'.join(part).strip('\n').removeprefix(EMPTY_LOG)
                     for part in (rows[head + 1:ring], rows[ring + 1:]))

    old_head, old_ring = buffers(command_rows)
    saved_rows = report_lines(saved)
    head, ring = buffers(saved_rows)
    # The start buffer only grows. The ring only retains its prefix until it wraps.
    metadata = saved_rows[:saved_rows.index(LOG_HEADINGS[0])]
    return head.startswith(old_head) and ('Ring full.' in metadata or ring.startswith(old_ring))


def windows_build_pattern(guest):
    return rf'{re.escape(WINDOWS_BUILDS[guest])}(?: .*)?'


def bios_inventory_ok(system, incomplete, level_read_failed):
    sources = []
    for fields in (SMBIOS_FIELDS, BIOS_INVENTORY_FIELDS):
        present = set()
        for index, field in enumerate(fields):
            prefix = field + ':'
            rows = field_rows(system, prefix)
            if rows and (len(rows) != 1 or not rows[0].startswith(prefix + ' ')
                         or not rows[0][len(prefix) + 1:].strip()):
                return False
            if rows:
                present.add(index)
        sources.append(present)
    # Older reports can repeat firmware fields in a registry fallback.
    native, fallback = sources
    unavailable = system.count(SMBIOS_UNAVAILABLE)
    return (unavailable == (len(native | fallback) != len(SMBIOS_FIELDS))
            and (len(native) != len(SMBIOS_FIELDS) or not fallback)
            and incomplete == bool(unavailable or level_read_failed))


def report_refusals_ok(rows):
    rows = [row for row in rows if row not in REFUSALS_UNAVAILABLE]
    starts = [i for i, row in enumerate(rows) if REFUSAL_HEADING.fullmatch(row)]
    if not starts or starts[0] != 0:
        return False
    steps = ('Cleared', 'Setting', 'Coexistence', 'Platform', 'Controller', 'ACPI',
             'Resources', 'Identify', 'Protocol', 'Handoff', 'Power', 'System', 'Other')
    explanations = {
        3: "the platform's input driver is active",
        10: "the platform's I2C driver is not running",
        23: 'no interrupt: polled',
        34: 'no interrupt from the PS/2 mouse port',
    }
    fields = ('Driver version', 'Uptime (ms)', 'Function', 'Step', 'Reason', 'Status',
              'Detail', 'Detail 2', 'Flags', 'Attempt', 'Waited (ms)', 'Wait limit (ms)')
    hex_fields = {'Driver version', 'Status', 'Detail', 'Detail 2', 'Flags'}
    for start, end in zip(starts, starts[1:] + [len(rows)]):
        header = REFUSAL_HEADING.fullmatch(rows[start])
        body = rows[start + 1:end]
        if body.count('Record bytes') != 1:
            return False
        split = body.index('Record bytes')
        dump = body[split + 1:]
        if len(dump) != 20 or any(not re.fullmatch(r'[0-9A-F]{2}(?: [0-9A-F]{2}){15}', row) for row in dump):
            return False
        wire = refusal_wire(bytes.fromhex(' '.join(dump)))
        if wire is None or REFUSAL_DRIVERS[wire[0]] != header[1]:
            return False
        values = wire[1]
        if any(field_rows(body[:split], field + ':') !=
               [f'{field}: {value:08X}' if field in hex_fields else f'{field}: {value}']
               for field, value in zip(fields, values)):
            return False
        step, reason = values[3:5]
        cleared = rows[start].endswith(' - Refusal cleared.')
        if cleared != (step == 0) or cleared != (reason == 0):
            return False
        if reason in explanations and not rows[start].endswith(f' - Why: {explanations[reason]}'):
            return False
        if step < len(steps):
            step_at = body.index(f'Step: {step}')
            if body[step_at + 1:step_at + 2] != [steps[step]]:
                return False
    return True


def nt_driver_log_ok(rows):
    if rows[-1:] != [UNREAD] or rows.count(UNREAD) != 1:
        return False
    services = rows[:-1]
    if len(services) % 5:
        return False
    seen = set()
    for offset in range(0, len(services), 5):
        service, start, file, version, state = services[offset:offset + 5]
        if (service in seen
                or service not in ('rdcps2', 'rdcsmb', 'rdchidi', 'rdchidc', 'rdctouch',
                                   'platps2', 'platsmb', 'plathidi', 'plati2c')
                or not re.fullmatch(r'Start type: (?:[0-9]+|<unreadable>)', start)
                or not re.fullmatch(r'File: [^\\/]+', file)
                or not re.fullmatch(r'File version: (?:[0-9]+(?:\.[0-9]+){3}|<unreadable>)', version)
                or not (state == 'Service state could not be read.'
                        or re.fullmatch(r'Service state: [0-9]+', state))):
            return False
        seen.add(service)
    return True


def setup_table(name):
    # The client and judge use the same fixed vocabulary and message patterns.
    # A staged rig carries its own copy beside the judge.
    header = Path(__file__).resolve().parent / 'setupallow.h'
    if not header.is_file():
        header = Path(__file__).resolve().parents[3] / 'src/win32/setupallow.h'
    body = re.search(rf'\bsetup_{name}\[\]\s*=\s*\{{(.*?)\n?\}};',
                     header.read_text(encoding='ascii'), re.S)[1]
    return tuple(ast.literal_eval(entry) for entry in re.findall(r'"(?:[^"\\]|\\.)*"', body))


SETUP_MARKS = setup_table('marks')
SETUP_VARIABLES = tuple(word.lower() for word in setup_table('variables'))
SETUP_NAMES = frozenset(SETUP_VARIABLES) | frozenset(
    word.lower() for table in ('classes', 'services', 'config', 'inf_names', 'settings')
    for word in setup_table(table))
SETUP_CLASSES = frozenset(word.lower() for word in setup_table('classes'))
SETUP_SERVICES = frozenset(word.lower() for word in setup_table('services'))
SETUP_MESSAGES = setup_table('messages')
SETUP_SEPARATOR = " \t:=,;()[]\"'"
SETUP_CHAIN = re.compile(r'[0-9a-f]+(?:[:.-][0-9a-f]+){2,}', re.I | re.ASCII)
SETUP_HEX_COLONS = re.compile(r'[0-9a-f:]+', re.I | re.ASCII)
SETUP_IPV6 = re.compile(r'[0-9a-f:.]+(?:%[0-9a-z_.-]*)?', re.I | re.ASCII)
SETUP_INSTANCE = re.compile(r'(?:[0-9]{1,4}|[0-9]{1,5}&[a-f0-9]{1,8}(?:&[0-9]{1,5}){1,2}'
                            r'|bus_[a-f0-9]{2}&dev_[a-f0-9]{2}&func_[a-f0-9]{2})')
SETUP_PNP = re.compile(r'(?:\*?pnp|acpi)[a-f0-9]{4}')
# Keep the fixed setup status names in sync with privacy.c.
SETUP_STATUS_NAMES = frozenset((
    'error_access_denied error_already_exists error_buffer_overflow '
    'error_file_exists error_file_not_found error_insufficient_buffer '
    'error_invalid_data error_invalid_parameter error_more_data '
    'error_no_more_files error_no_more_items error_not_found '
    'error_path_not_found error_success cr_failure '
    'cr_invalid_devnode cr_no_such_devnode cr_success '
    'reg_binary reg_dword reg_expand_sz '
    'reg_multi_sz reg_sz '
).split())
SETUP_EXTENSIONS = frozenset('vxd drv exe sys inf 386 dll pdr mpd cat pnf com ini'.split())
SETUP_FOLDERS = frozenset('%systemroot%' + suffix for suffix in (
    '', r'\system', r'\system32', r'\system32\drivers', r'\system\iosubsys',
    r'\system\vmm32', r'\inf', r'\inf\other'))


def setup_separator(line, at):
    if line[at] == '.':
        return at + 1 == len(line) or line[at + 1] in SETUP_SEPARATOR
    return line[at] in SETUP_SEPARATOR


def setup_mark_end(line, at):
    for mark in SETUP_MARKS:
        end = at + len(mark)
        if line.startswith(mark, at) and (end == len(line) or setup_separator(line, end)):
            return end
    return at


SETUP_DRIVE = re.compile(r'[a-z]:[\\/]|%systemroot%|%userprofile%', re.I | re.ASCII)
SETUP_PATH_PUNCTUATION = ':,;'


def setup_path_piece(line, at):
    end = at
    quote = ''
    close = None
    while end < len(line):
        if end == at or setup_separator(line, end - 1):
            mark_end = setup_mark_end(line, end)
            if mark_end != end:
                end = mark_end
                continue
        char = line[end]
        if quote:
            if char == quote and (quote == '"' or end + 1 == len(line)
                                  or setup_separator(line, end + 1)):
                if close is None and line[at] == quote:
                    close = end
                quote = ''
        elif char in ' \t':
            break
        elif char in "\"'" and (end == at or setup_separator(line, end - 1)):
            quote = char
        end += 1
    piece = line[at:end]
    if not SETUP_DRIVE.search(piece):
        return end, None

    if quote:
        return end, False
    outer_punctuation = False
    if close is not None:
        suffix = line[close + 1:end]
        if suffix and (len(suffix) != 1 or suffix not in SETUP_PATH_PUNCTUATION):
            return end, False
        outer_punctuation = bool(suffix)
        piece = line[at + 1:close]
    terminal = bool(piece) and piece[-1] in SETUP_PATH_PUNCTUATION
    if terminal:
        if outer_punctuation:
            return end, False
        piece = piece[:-1]
    word = piece.lower()
    if word in SETUP_VARIABLES:
        # A bare unquoted folder may continue after a blank.
        return end, close is not None or terminal or not line[end:].strip(' \t')
    return end, setup_file(word, system_path=True)


def setup_word_end(line, at):
    end = setup_mark_end(line, at)
    if end != at:
        return end
    dyn_enum = r'hkey_dyn_data\config manager\enum'
    boundary = at + len(dyn_enum)
    if (line[at:boundary].lower() == dyn_enum and
            (boundary == len(line) or line[boundary] == '\\' or setup_separator(line, boundary))):
        end = boundary
    elif match := SETUP_CHAIN.match(line, at):
        end = match.end()
    if match := SETUP_HEX_COLONS.match(line, at):
        boundary = match.end()
        if (match[0].count(':') >= 2 and
                (boundary == len(line) or setup_separator(line, boundary))):
            end = max(end, boundary)
    if match := SETUP_IPV6.match(line, at):
        address = match[0].split('%', 1)[0]
        if ('::' in address or address.count(':') >= 7
                or address.count(':') >= 6 and address.count('.') >= 3):
            end = max(end, len(match[0].rstrip('.')) + at)
    while end < len(line) and not setup_separator(line, end):
        end += 1
    return end


def setup_device(word):
    parts = word.split('\\')
    if len(parts) == 1:
        return bool(SETUP_PNP.fullmatch(word) or SETUP_INSTANCE.fullmatch(word))
    if len(parts) > 3 or len(parts) == 3 and not SETUP_INSTANCE.fullmatch(parts[2]):
        return False
    bus, device = parts[:2]
    if bus in ('acpi', 'root', 'bios', 'isapnp'):
        return bool(SETUP_PNP.fullmatch(device) or
                    bus == 'acpi' and re.fullmatch(r'[a-z]{3,4}[0-9a-f]{4}', device))
    if bus == 'pci':
        if re.fullmatch(r'cc_[a-f0-9]{4}(?:[a-f0-9]{2})?', device):
            return True
        base = ('ven', 'dev')
        widths = {'subsys': (8,), 'rev': (2,), 'cc': (4, 6)}
    elif bus in ('usb', 'hid'):
        base = ('vid', 'pid')
        widths = {'rev': (4,), 'mi': (2,), 'col': (2,)}
    else:
        return False
    fields = [field.partition('_') if bus == 'pci' or not field.startswith('col')
              else (field[:3], '', field[3:]) for field in device.split('&')]
    if len(fields) < 2 or tuple(name for name, _, _ in fields[:2]) != base:
        return False
    if any(not re.fullmatch(r'[a-f0-9]{4}', value) for _, _, value in fields[:2]):
        return False
    extra = fields[2:]
    return (len({name for name, _, _ in extra}) == len(extra) and
            all(len(value) in widths.get(name, ()) and re.fullmatch(r'[a-f0-9]+', value)
                for name, _, value in extra))


def setup_status(word):
    return word in SETUP_STATUS_NAMES or bool(re.fullmatch(
        r'[0-9]{1,5}|0x[0-9a-f]{1,8}|[0-9][0-9a-f]{0,7}h', word))


def setup_file(word, system_path=False):
    folder, _, name = word.rpartition('\\')
    stem, _, extension = name.partition('.')
    if system_path:
        if (folder not in SETUP_FOLDERS or not re.fullmatch(r'[a-z0-9_]{1,8}', stem)
                or re.search(r'[0-9]{6}', stem) or setup_status(stem) or setup_device(stem)):
            return False
        if extension in SETUP_EXTENSIONS:
            return True
        own_driver = stem.startswith(('rdc', 'plat'))
    else:
        own_driver = bool(re.fullmatch(r'(?:rdc|plat)[a-z0-9]{0,5}', stem))
    return (own_driver and extension in SETUP_EXTENSIONS | {'reg', 'txt', 'log'}
            or extension == 'inf' and bool(re.fullmatch(r'oem[0-9]{1,5}', stem)))


def setup_enum(parts):
    if parts[-1:] == ['logconfig']:
        parts = parts[:-1]
    return len(parts) >= 2 and setup_device('\\'.join(parts))


def setup_registry(word):
    parts = word.split('\\')
    if parts[0] == 'hkey_dyn_data':
        if parts[1:3] != ['config manager', 'enum']:
            return False
        return len(parts) == 3 or setup_enum(parts[3:])
    if parts[0] in ('hklm', 'hkey_local_machine'):
        parts = parts[1:]
    if parts[:3] == ['software', 'rdc', 'winhid']:
        return parts[3:] in ([], ['diagnostics'])
    if parts[:2] == ['system', 'currentcontrolset'] and parts[2:3] == ['enum']:
        parts = parts[2:]
    if parts[:1] == ['enum']:
        return len(parts) == 1 or setup_enum(parts[1:])
    services = parts[:3] == ['system', 'currentcontrolset', 'services']
    if services:
        parts = parts[3:]
        if not parts:
            return True
    if parts[:1] == ['class']:
        return (len(parts) == 3 and parts[1] in SETUP_CLASSES and
                bool(re.fullmatch(r'[0-9]{4}', parts[2])))
    if parts[:1] == ['vxd']:
        return len(parts) == 2 and parts[1] in ('rdchid', 'plat')
    return (services and parts[0] in SETUP_SERVICES
            and parts[1:] in ([], ['diagnostics']))


def setup_ascii(value):
    return all(' ' <= char <= '~' or char == '\t' for char in value)


def setup_keep(word, version_slot=False):
    if any(not ' ' <= char <= '~' or char in '@/' for char in word) or word.startswith('\\\\'):
        return False
    word = word.lower()
    if '\\' in word:
        return setup_registry(word) or len(word) <= 64 and setup_device(word)
    if len(word) > 64:
        return False
    if word in SETUP_NAMES or setup_device(word) or setup_file(word):
        return True
    if setup_status(word):
        return True
    if re.fullmatch(r'[0-9]{1,2}(?:\.[0-9]{1,5}){1,3}', word):
        fields = tuple(map(int, word.split('.')))
        return len(fields) < 4 or max(fields) > 255 or version_slot
    if re.fullmatch(r'[0-9]{4}-[0-9]{2}-[0-9]{2}', word):
        try:
            date.fromisoformat(word)
        except ValueError:
            return False
        return True
    if re.fullmatch(r'[0-9]{2}:[0-9]{2}:[0-9]{2}', word):
        hour, minute, second = map(int, word.split(':'))
        return hour < 24 and minute < 60 and second < 60
    return False


def setup_message(line, pattern):
    if not setup_ascii(line):
        return False
    at = 0
    for part in re.split(r'(%[sv])', pattern):
        if part in ('%s', '%v'):
            if at == len(line) or at and not setup_separator(line, at - 1):
                return False
            if line[at:] == '<private field>':
                return True
            end, path_ok = setup_path_piece(line, at)
            if path_ok is None:
                end = setup_word_end(line, at)
                if end == at or (line[at:end] not in SETUP_MARKS
                                 and not setup_keep(line[at:end], part == '%v')):
                    return False
            elif not path_ok:
                return False
            at = end
        else:
            end = at + len(part)
            if line[at:end].lower() != part.lower():
                return False
            at = end
    return at == len(line)


def setup_words_ok(line):
    if not setup_ascii(line):
        return False
    if any(setup_message(line, pattern) for pattern in SETUP_MESSAGES):
        return True
    at = 0
    piece_end = 0
    # The saved line can keep a piece only if every word in it is allowed.
    while at < len(line):
        if at >= piece_end:
            if line[at] in ' \t':
                at += 1
                continue
            piece_end, path_ok = setup_path_piece(line, at)
            if path_ok is not None:
                if not path_ok:
                    return False
                at = piece_end
                continue
        end = setup_word_end(line, at)
        if end == at:
            at += 1
            continue
        word = line[at:end]
        if word not in SETUP_MARKS and not setup_keep(word):
            return False
        at = end
    return True


def setup_rows_ok(rows):
    # These status lines are emitted by the report writer outside copied text.
    return (rows == ['No setup log.'] or len(rows) == 1 and rows[0] in SETUP_UNAVAILABLE
            or all(setup_words_ok(row) for row in rows))


def setup_report_ok(report, *, required=False):
    rows = report_lines(report)
    positions = report_heading_positions(rows)
    starts, ends = positions['Setup log'], positions['End of the report.']
    if not required and not starts and not ends and not (rows[0] == 'System' and CLIENT_VERSION in rows):
        return True
    if rows.count('Setup log') != 1 or len(starts) != 1 or len(ends) != 1 or starts[0] >= ends[0]:
        return False
    section = rows[starts[0] + 1:ends[0]]
    body = section[:-1]
    if section[-1:] != [''] or not (body in ([SETUP_OMITTED], [SETUP_NONE]) or
                                    len(body) > 1 and SETUP_FILE.match(body[0])):
        return False
    return all('Setup log' not in row[len('Incomplete: '):].split(', ')
               for row in rows[ends[0] + 1:] if row.startswith('Incomplete: '))


def report_ok(report, code, guest, start_type=None, *, level=None, poll=None,
              ps2_state=None, platform_options=None):
    lines = report_lines(report)
    positions = report_heading_positions(lines)
    if any(len(indices) != 1 for indices in positions.values()):
        return False
    order = [positions[heading][0] for heading in HEADINGS]
    if order != sorted(order) or order[0] != 0:
        return False
    tail = [line for line in lines[order[-1] + 1:] if line]
    missing = []
    if tail:
        if len(tail) != 1 or not tail[0].startswith('Incomplete: '):
            return False
        missing = tail[0][len('Incomplete: '):].split(', ')
        if missing != [heading for heading in HEADINGS[:-1] if heading in missing]:
            return False
    if code != (3 if missing else 0):
        return False

    system, devices, refusals, drivers, settings, coexist = [
        [line for line in lines[a + 1:b] if line] for a, b in zip(order, order[1:-1])]
    builds = field_rows(system, 'Windows ')
    builds = [row for row in builds if not row.startswith('Windows BIOS inventory, ')]
    if len(builds) != 1 or not re.fullmatch(rf'Windows {windows_build_pattern(guest)}', builds[0]):
        return False
    system_levels = log_level_rows(system)
    if not bios_inventory_ok(system, 'System' in missing,
                             guest not in ('xp', 'nt4') and not system_levels):
        return False
    refusal_data = [row for row in refusals if row not in REFUSALS_UNAVAILABLE]
    valid_refusals = report_refusals_ok(refusals)
    if refusal_data not in ([], ['No refusal records.']) and not valid_refusals:
        return False
    if not section_result(refusals, valid_refusals,
                          'No refusal records.', REFUSALS_UNAVAILABLE, 'Refusal records' in missing):
        return False
    if not section_result(settings, any(SETTING_VALUE.fullmatch(row) for row in settings),
                          'No settings found.', SETTINGS_UNAVAILABLE, 'Settings' in missing):
        return False
    if not setup_report_ok(report, required=True):
        return False

    for heading in LOG_HEADINGS:
        count = lines.count(heading)
        if count > 1 or count != drivers.count(heading):
            return False
    if LOADED in lines and NOT_LOADED in lines:
        return False

    if guest in ('xp', 'nt4'):
        return (any(WINDOWS_DEVICE.fullmatch(row)
                    or re.fullmatch(r'Windows port: .+ - driver: .+', row) for row in devices)
                and devices.count(UNREAD) == 1 and nt_driver_log_ok(drivers)
                and all(heading in missing for heading in ('Devices', 'Drivers and logs'))
                and section_result(coexist, any(PLATFORM_SERVICE.fullmatch(row) for row in coexist),
                                   'No platform input drivers found.',
                                   ('Platform input drivers could not be read.',),
                                   'Coexistence' in missing))

    if ps2_state is not None and ('Devices' in missing or not report_ps2_ok(devices, ps2_state)):
        return False

    if level is not None:
        if system_levels != [f'{VXD_FILE} log level: {level}']:
            return False
    elif system_levels or 'System' not in missing:
        if len(system_levels) != 1 or not VXD_LOG_LEVEL.fullmatch(system_levels[0]):
            return False
    system_warnings = log_warning_rows(system)
    if system_levels == [f'{VXD_FILE} log level: 2']:
        level_at = system.index(system_levels[0])
        if system_warnings != [LOG_WARNING] or system[level_at + 1:level_at + 2] != [LOG_WARNING]:
            return False
    elif system_warnings:
        return False
    if log_warning_rows(lines) != system_warnings + log_warning_rows(drivers):
        return False

    inventory_unavailable = WINDOWS_INVENTORY_UNAVAILABLE in devices
    if (inventory_unavailable or UNREAD in devices) != ('Devices' in missing):
        return False
    if not inventory_unavailable and not any(WINDOWS_DEVICE.fullmatch(row)
                                             and not DRIVER_DEVICE.fullmatch(row) for row in devices):
        return False

    if ('Settings' not in missing and 'No settings found.' not in settings
            and not all(any(re.fullmatch(pattern, row) for row in settings)
                        for pattern in (r'Options = .*', r'DebugLevel = [0-9]+', r'Ps2Poll = [0-9]+'))):
        return False
    if poll is not None:
        groups = settings_dump('\n'.join(settings), False)
        values = groups.get(MACHINE_SETTINGS, {}) if groups is not None else {}
        if any(values.get(key) != value for key, value in
               (('options', ''), ('debuglevel', str(level)), ('ps2poll', str(poll)))):
            return False
        if (field_rows(coexist, 'SYSTEM.INI mouse.drv:') != ['SYSTEM.INI mouse.drv: rdcmou.drv']
                or field_rows(coexist, 'SYSTEM.INI mouse:') != ['SYSTEM.INI mouse: *vmd']):
            return False

    if platform_options is not None:
        expected = [f'SYSTEM.INI PLATDRV options: {platform_options}'] if platform_options else []
        if field_rows(coexist, 'SYSTEM.INI PLATDRV options:') != expected:
            return False

    # The DOS USB driver's presence is unread by the 9x client (record 0006 6.3).
    if coexist.count(DOS_PRESENCE_UNAVAILABLE) != 1 or 'Coexistence' not in missing:
        return False
    metadata = drivers[:drivers.index(LOG_HEADINGS[0])] if LOG_HEADINGS[0] in drivers else drivers
    if field_rows(metadata, 'File:') != [f'File: {VXD_FILE}']:
        return False
    state = field_rows(metadata, 'State:')
    if state not in ([], [LOADED]):
        return False
    if field_rows(metadata, 'Version:') != ([f'Version: {VXD_VERSION}'] if state else []):
        return False
    starts = field_rows(metadata, 'Start type:')
    if len(starts) != 1 or not START_TYPE.fullmatch(starts[0]):
        return False
    if start_type is not None and starts[0] != start_type:
        return False
    profile = [row for row in coexist if row != DOS_PRESENCE_UNAVAILABLE]
    if not section_result(profile, any(PROFILE_VALUE.fullmatch(row) for row in profile),
                          'No SYSTEM.INI coexistence entries found.',
                          ('SYSTEM.INI could not be read.',),
                          'SYSTEM.INI could not be read.' in profile):
        return False

    unavailable = UNREAD in drivers or NOT_LOADED in drivers
    # The client prints an unread result for the whole log before writing either heading.
    if 'Drivers and logs' in missing:
        return (level is None and drivers.count(UNREAD if state else NOT_LOADED) == 1
                and not log_warning_rows(drivers) and not log_level_rows(drivers)
                and not any(heading in drivers for heading in LOG_HEADINGS))
    if unavailable or LOADED not in metadata or any(heading not in drivers for heading in LOG_HEADINGS):
        return False
    return log_output_ok(drivers, level, report=True)


def valid_time(*parts):
    try:
        datetime(*parts)
    except ValueError:
        return False
    return True


def cf_system(report, guest, origin):
    system = report_section(report, 'System', 'Devices').split('\n')
    fields = {
        'RDCHCF32 ': re.escape(CLIENT_VERSION),
        'Windows ': rf'Windows {windows_build_pattern(guest)}',
        'Processor architecture:': r'Processor architecture: 0',
        'Minutes since Windows started:': r'Minutes since Windows started: [0-9]+',
        'Made by:': re.escape(f'Made by: {origin}'),
    }
    for prefix, pattern in fields.items():
        rows = [row for row in field_rows(system, prefix) if not row.startswith('Windows BIOS inventory, ')]
        if len(rows) != 1 or not re.fullmatch(pattern, rows[0]):
            return False
    clock = field_rows(system, 'Local time:')
    parts = (re.fullmatch(r'Local time: ([0-9]{4})-([0-9]{1,2})-([0-9]{1,2}) '
                          r'([0-9]{1,2}):([0-9]{1,2}):([0-9]{1,2})', clock[0])
             if len(clock) == 1 else None)
    return bool(parts and valid_time(*(int(value) for value in parts.groups())))


def quick_zip(data, expected):
    try:
        with zipfile.ZipFile(BytesIO(data)) as archive:
            entries = archive.infolist()
            if (archive.comment or len(entries) != len(expected)
                    or {item.filename for item in entries} != expected.keys()
                    or archive.testzip() is not None):
                return False
            offset = central_size = 0
            # zip.c writes contiguous stored members, without extra fields, comments or trailers.
            for item in sorted(entries, key=lambda item: item.header_offset):
                name = item.filename.encode('ascii')
                if (item.header_offset != offset or item.extra or item.comment
                        or item.orig_filename != item.filename
                        or item.flag_bits or item.compress_type != zipfile.ZIP_STORED
                        or archive.read(item) != expected[item.filename]):
                    return False
                local_end = offset + 30
                if (data[offset:offset + 4] != b'PK\x03\x04'
                        or data[offset + 6:offset + 10] != struct.pack('<HH', item.flag_bits,
                                                                       item.compress_type)
                        or data[offset + 14:local_end] != struct.pack(
                            '<IIIHH', item.CRC, item.compress_size, item.file_size, len(name), 0)
                        or data[local_end:local_end + len(name)] != name):
                    return False
                offset = local_end + len(name) + item.file_size
                central_size += 46 + len(name)
            end = struct.pack('<4s4H2IH', b'PK\x05\x06', 0, 0, len(entries), len(entries),
                              central_size, offset, 0)
            return len(data) == offset + central_size + len(end) and data.endswith(end)
    except (OSError, RuntimeError, ValueError, zipfile.BadZipFile, NotImplementedError, struct.error):
        return False


def report_status(report):
    # Window saves have no process exit code. Use the report's own trailer.
    return 3 if any(line.startswith('Incomplete: ') for line in report.split('\n')) else 0


def quick_contents(entries):
    folders = {name.split('/')[0] for name in entries if '/' in name}
    folder = next(iter(folders)) if len(folders) == 1 else ''
    return folder, {name.split('/', 1)[1]: data for name, data in entries.items()
                    if folder and name.startswith(folder + '/')}


def quick_readme(contents):
    labels = {'REPORT.TXT': 'report', 'RDCHSET.TXT': 'settings', 'README.TXT': 'this list'}
    expected = {f'{name} - {labels.get(name, "decoded snapshot" if name[-2] == "S" else "raw snapshot")}'
                for name in contents}
    rows = [row for row in text(contents['README.TXT']).splitlines() if row]
    return (rows[:1] == ['Read the report before you share it.']
            and rows[-1:] == ['Some parts could not be saved.']
            and len(rows[1:-1]) == len(expected) and set(rows[1:-1]) == expected)


def quick_ok(entries, folder, contents, guest, start_type, code):
    report = text(contents.get('REPORT.TXT', b''))
    expected = {'REPORT.TXT', 'RDCHSET.TXT', 'README.TXT'}
    paths = {f'{folder}/{name}' for name in contents}
    if guest == 'xp':
        paths.add(folder + '.zip')
    stamp = re.fullmatch(r'([0-9]{4})-([0-9]{2})-([0-9]{2})_([0-9]{2})([0-9]{2})([0-9]{2})(?:_[A-Z])?',
                         folder)
    if not (stamp and valid_time(*(int(part) for part in stamp.groups()))
            and code == 3 and entries.keys() == paths and all(contents.get(name) for name in expected)
            and cf_system(report, guest, 'Quick save')
            and report_ok(report, code, guest, start_type, level=1, poll=0, ps2_state='Served')):
        return False
    if guest not in ('xp', 'nt4'):
        pairs = snapshot_pairs(contents, report)
        if (not start_type or len({name[:8] for name in pairs}) != 1
                or any(name[7] != 'A' for name in pairs)):
            return False
        expected.update(pairs)
    return contents.keys() == expected and quick_readme(contents)


def missing_files(entries, *names):
    return ', '.join(f'{name} missing' for name in names if name not in entries)


def saved_snapshot(entries, report, expected):
    pairs = snapshot_pairs(entries, report)
    settings = {name[:8] + '.SET' for name in pairs}
    return (len(settings) == 1 and all(name[7] == 'A' for name in settings)
            and entries.keys() == pairs | settings
            and all(sidecar_ok(entries[name], expected, False) for name in settings))


def configured_values(level, poll):
    return ('Options=', f'DebugLevel={level} (4 bytes, type 3)', f'Ps2Poll={poll} (4 bytes, type 3)')


def read_back_matches(body, required):
    rows = (body or '').lower().splitlines()
    for row in required:
        value = row.lower()
        prefix = value.split('=', 1)[0] + '='
        if field_rows(rows, prefix) != [value]:
            return False
    return True


def platform_read_back(body, options):
    rows = (body or '').splitlines()
    return (read_back_matches(body, (f'SYSTEM.INI [PLATDRV] Options={options}',))
            and all(field_rows(rows, f'SYSTEM.INI [386Enh] device={name}') ==
                    [f'SYSTEM.INI [386Enh] device={name} present'] for name in ('win4g.vxd', 'plat.vxd')))


def binding_read_back(body, level, poll, *, stage=False, platform_options=None):
    required = (*configured_values(level, poll), 'StaticVxD=RDCHID.VXD',
                'Start=0 (1 bytes, type 3)', 'DevLoader=RDCHID.VXD',
                'DriverDesc=PS/2 Pointing Device (RDC)', 'SYSTEM.INI [boot] mouse.drv=rdcmou.drv',
                'SYSTEM.INI [boot.description] mouse.drv=PS/2 Pointing Device (RDC)',
                'SYSTEM.INI [386Enh] mouse=*vmd')
    rows = (body or '').splitlines()
    mouse = field_rows(rows, 'Enum\\')
    wheel = [row for row in rows if row.startswith(('WIN.INI [windows] load',
                                                         'SYSTEM.INI [windows] load'))]
    wheel_present = r'WIN\.INI \[windows\] load: [A-Z]:\\[^\r\n]*\\RDCWHL\.EXE present'
    wheel_written = r'SYSTEM\.INI \[windows\] load=(?:.*[ ,\t])?[A-Z]:\\[^\r\n]*\\RDCWHL\.EXE'
    return (read_back_matches(body, required)
            and len(mouse) == 1
            and re.fullmatch(r'Enum\\(?:ROOT|ACPI|BIOS|ISAPNP)\\\*?PNP0F(?:03|0B|0E|12|13|19|1C)'
                             r'\\[^\\ ]+ Driver=Mouse\\[0-9]{4}', mouse[0], re.I)
            and len(wheel) == 1
            and (re.fullmatch(wheel_present, wheel[0], re.I)
                 or (stage and re.fullmatch(wheel_written, wheel[0], re.I)))
            and (platform_options is None or platform_read_back(body, platform_options)))


def settings_reading(boot, nt, exported):
    code = boot.exit('settings')
    if code != 0:
        return None, code
    body = boot.block('settings')
    expected = settings_dump(body, nt) if body is not None else None
    if expected is None:
        return None, 'Invalid or incomplete /settings output'
    if not nt:
        machine = {key: values for key, values in expected.items()
                   if key == MACHINE_SETTINGS or key.startswith(MACHINE_SETTINGS + '\\')}
        if exported is None or exported[0] != machine:
            return None, '/settings does not match the WinHid registry export'
    return expected, code


def client_output(blocks, bundles):
    yield from ((body, is_report) for body, is_report in blocks if body is not None)
    for bundle in bundles:
        for name, data in (bundle or {}).items():
            yield name, False
            if not name.lower().endswith('.zip'):
                yield text(data), name.rsplit('/', 1)[-1].upper() == 'REPORT.TXT'
                continue
            try:
                with zipfile.ZipFile(BytesIO(data)) as archive:
                    for item in archive.infolist():
                        yield item.filename, False
                        if not item.is_dir():
                            is_report = item.filename.rsplit('/', 1)[-1].upper() == 'REPORT.TXT'
                            yield text(archive.read(item)), is_report
            except (OSError, RuntimeError, ValueError, zipfile.BadZipFile, NotImplementedError):
                # The bundle check reports malformed or unexpected archives.
                continue


def withheld_leaks(values, output):
    leaks = set()
    for _, name, raw, value in values:
        forms = {raw}
        if value:
            forms.update((value, '"' + value + '"'))
        pattern = re.compile(rf'(?<![\w-])(?i:{re.escape(name)})"?[ \t]*[=:][ \t]*'
                             + '(?:' + '|'.join(re.escape(form) for form in forms)
                             + r')(?=$|[\s,;])')
        if any(pattern.search(body) for body in output):
            leaks.add(name)
    return sorted(leaks)


def enum_values(body, instance):
    """Values of the instance's own Enum key in reg query output, by lowercase name.

    reg.exe writes each value as four spaces, the name, the type and the data,
    with a tab or four spaces between the fields. Only that one separator is
    taken off, so leading or trailing blanks in the data are kept as data. Key
    headers are matched in any case; any header other than the instance's own
    key (a child key such as Control included) ends its values.
    """
    values = {}
    key = 'HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Enum\\' + (instance or '')
    inside = False
    seen = False
    bad = r'\x00-\x1f\x7f'
    for line in (body or '').split('\n'):
        if not line.strip(' \t'):
            continue
        first, seen = not seen, True
        # Strict grammar: the reg.exe banner as the first line, a key header or
        # a value row, nothing else. Control characters other than a tab (a
        # stray carriage return, a form feed, DEL) mark a damaged listing, which
        # proves nothing. The serial cleanup has turned CRLF into LF already.
        if first and re.fullmatch(r'! REG\.EXE VERSION [0-9.]+', line):
            continue
        if re.fullmatch(r'(?i:hkey_local_machine\\system\\currentcontrolset\\enum\\)[^' + bad + r']+', line):
            inside = instance is not None and line.rstrip(' \t').casefold() == key.casefold()
            continue
        value = re.fullmatch(r'    ([^\s' + bad + r'](?:[^\t' + bad + r']*?[^\s' + bad + r'])?)(?:\t|    )(REG_[A-Z_]+)'
                             r'(?:(?:\t|    )([^\x00-\x08\x0a-\x1f\x7f]*))?', line)
        if not value:
            return {}
        if inside:
            values.setdefault(value[1].casefold(), []).append((value[2], value[3] or ''))
    return values


def judge_smbxp(boots):
    checks = {}

    def check(name, ok, detail=''):
        checks[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': detail}

    def model_traffic(pair):
        limits = {'configured', 'version-reads', 'map-writes', 'reports', 'bad'}
        if not isinstance(pair, dict) or set(pair) != {'before', 'after'}:
            return False
        before, after = pair['before'], pair['after']
        for sample in (before, after):
            if not isinstance(sample, dict) or set(sample) != limits or any(
                    type(v) is not int or v < 0 for v in sample.values()):
                return False
            if (sample['configured'] != 1 or sample['bad'] != 0 or
                    not sample['version-reads'] or not sample['map-writes']):
                return False
        return (after['reports'] > before['reports'] and
                all(after[key] >= before[key] for key in ('version-reads', 'map-writes')))

    def controller(body):
        return re.fullmatch(
            r'\d+ \| status=([0-9a-f]{8}) \| problem=(\d+) \| '
            r'(PCI\\VEN_8086&DEV_2930[^\s|]*) \| [^\n]*', body or '', re.I)

    def running(node):
        return node is not None and node[2] == '0' and bool(int(node[1], 16) & 8)

    def movement(cap, name):
        complete, events = cap.events(name)
        pointer = complete and len(positions(events)) >= 2
        return pointer, model_traffic((cap.model or {}).get(name))

    install = boots.get('install', Capture())
    check('install.completed', install.phase_completed('install', 'nt'))
    check('install.binding', install.exit('install-controller') == 0 and install.exit('install-mouse') == 0)
    for tag, mode, address in (('override', 1, 0x2c), ('discover', 2, 0)):
        cap = boots.get(tag, Capture())
        check(tag + '.completed', cap.phase_completed(tag, 'nt'))
        body = cap.block('controller')
        node = controller(body)
        check(tag + '.controller', running(node) and body.endswith(' | SMBus Touch Pad Controller (RDC)'))
        settings = re.findall(r'(?im)^\s+(Smbus|SmbusTouchpad|DebugLevel|DebugPort)'
                              r'\s+REG_DWORD\s+0x([0-9a-f]+)\s*$', cap.block('settings-smb') or '')
        check(tag + '.settings', sorted((key.lower(), int(value, 16)) for key, value in settings) ==
              [('debuglevel', 1), ('debugport', 0x2f8), ('smbus', mode), ('smbustouchpad', address)])
        prefix = 'winusbnt: '
        log = [line[len(prefix):] for line in (cap.driver_log or '').splitlines() if line.startswith(prefix)]
        attach = next((i for i, line in enumerate(log)
                       if line.startswith('smbus: ') and 'touch pad on SMBus (polled)' in line), None)
        check(tag + '.pad', attach is not None and any('RMI4 SMBus version ' in line for line in log[:attach]))
        if tag == 'discover':
            check(tag + '.ids', attach is not None and any(re.fullmatch(
                  r'smbus: mouse discovery: [1-9][0-9]* interfaces, [1-9][0-9]* PS/2 IDs, first PNP0F13',
                  line) for line in log[:attach]))
            post_remove = controller(cap.block('controller-after-remove'))
            removed = (cap.block('removed') or '').splitlines()
            # The whole removal sequence lies inside this phase, after move-two.
            order = ('E0 BEGIN discover', 'E0 LOG-BEGIN controller', 'E0 LOG-END controller', 'E0 LOG-END move-two', 'E0 LOG-END removed', 'E0 EXIT remove =3',
                     'E0 LOG-BEGIN controller-after-remove', 'E0 LOG-END controller-after-remove',
                     'E0 WANT move-three', 'E0 LOG-END move-three', 'E0 END discover')
            check('discover.removal.refused', cap.phase_completed(tag, 'nt') and
                  cap.exit('remove') == 3 and running(node) and running(post_remove) and post_remove[3] == node[3] and
                  removed == ['E0CM: remove ' + node[3], 'E0CM: done, restart needed'] and
                  tuple(line for line in cap.markers.values() if line in order) == order and
                  all(movement(cap, 'move-two')) and all(movement(cap, 'move-three')))
        for name in ('move-one', 'move-two'):
            pointer, traffic = movement(cap, name)
            check(f'{tag}.{name}.pointer', pointer)
            check(f'{tag}.{name}.traffic', traffic)

    after = boots.get('after', Capture())
    check('after.completed', after.phase_completed('after', 'nt'))
    # XP enumerates the controller again on the restart and RDCSMB serves it.
    tree = after.block('controller')
    found = after.block('controller-find')
    rebound = controller(tree)
    steps = ('E0 BEGIN after', 'E0 LOG-BEGIN controller', 'E0 LOG-END controller',
             'E0 LOG-BEGIN controller-find', 'E0 LOG-END controller-find', 'E0 EXIT controller-find =0',
             'E0 LOG-BEGIN controller-enum', 'E0 LOG-END controller-enum', 'E0 EXIT controller-enum =0',
             'E0 WANT move-four', 'E0 PROBE-BEGIN move-four', 'E0 LOG-BEGIN move-four',
             'E0 LOG-END move-four', 'E0 END after')
    enum = enum_values(after.block('controller-enum'), rebound[3] if rebound else None)
    service = enum.get('service', [])
    named = {key: '; '.join(value for _, value in enum.get(key.casefold(), [])) or '(absent)'
             for key in ('DeviceDesc', 'FriendlyName')}
    prefix = 'winusbnt: '
    log = [line[len(prefix):] for line in (after.driver_log or '').splitlines() if line.startswith(prefix)]
    start = next((i for i, line in enumerate(log) if re.fullmatch(r'nt: rdcsmb \S+, log level .*', line)), None)
    attach = next((i for i, line in enumerate(log)
                   if line.startswith('smbus: ') and 'touch pad on SMBus (polled)' in line), None)
    parts = {
        # Every record of the boot sits in batch order inside the phase.
        'order': after.phase_completed('after', 'nt') and tuple(
            line for line in after.markers.values() if line not in ('E0 BOOT nt', 'E0 POWEROFF')) == steps,
        'instance': running(rebound) and node is not None and rebound[3] == node[3] and found == rebound[3],
        'service': len(service) == 1 and service[0][0] == 'REG_SZ' and service[0][1].casefold() == 'rdcsmb',
        'driver': start is not None and attach is not None and start < attach and
                  any('RMI4 SMBus version ' in line for line in log[start:attach]),
        'move-four': all(movement(after, 'move-four')),
    }
    failed = [key for key, ok in parts.items() if not ok]
    detail = ', '.join(f'{key} {value}' for key, value in named.items())
    check('discover.removal.restart', not failed,
          detail + ('; failed: ' + ', '.join(failed) if failed else ''))
    return checks


def judge(leg, boots):
    if leg == 'smbxp':
        return judge_smbxp(boots)
    family, guest = leg.split('-', 1)
    checks = {}

    def check(name, ok, detail=''):
        checks[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': detail}

    def capture(tag):
        return boots.get(tag, Capture())

    def ended(tag):
        check(tag + '.completed', capture(tag).phase_completed(tag, 'nt' if guest in ('xp', 'nt4') else '9x'))

    def action(tag, name):
        complete, rows = capture(tag).events(name, keys_in_window=(name == 'keys'))
        if name == 'tap':
            paired = complete and [msg for _, msg, _, _ in rows] == ['WM_LBUTTONDOWN', 'WM_LBUTTONUP']
            detail = f'{rows[1][0] - rows[0][0]} guest ms between press and release' if paired else ''
            check(tag + '.tap', paired, detail)
            return
        buttons = button_events(rows)
        check(tag + '.drag', complete and len(positions(rows)) >= 2 and not buttons,
              'Unexpected button events: ' + ', '.join(buttons) if buttons else '')
        if name == 'keys':
            keys = [(msg, key) for _, msg, key, _ in rows if msg in PROBE_KEYS]
            expected = [str(ord(key.upper())) for key in PROBE_KEY_SEQUENCE]
            check(tag + '.keys-injected', complete and keys == [
                (msg, key) for key in expected for msg in ('WM_KEYDOWN', 'WM_KEYUP')])

    def wheel(tag):
        found = []
        # The driver's default: fingers moving down scroll down, a negative delta or SB_LINEDOWN (1).
        for name, sign, legacy in (('scroll-down', -1, '1'), ('scroll-up', 1, '0')):
            complete, rows = capture(tag).events(name)
            buttons = button_events(rows)
            if buttons:
                check(tag + '.' + name, False, 'Unexpected button events: ' + ', '.join(buttons))
                found.append('')
                continue
            native = [int(a) * sign for _, msg, a, _ in rows if msg == 'WM_MOUSEWHEEL']
            # The legacy wheel sender terminates each group with SB_ENDSCROLL (8).
            scroll = [a for _, msg, a, _ in rows if msg == 'WM_VSCROLL']
            lines = [code for code in scroll if code != '8']
            route = ''
            if complete and native and all(delta > 0 and delta % 120 == 0 for delta in native) and not scroll:
                route = 'WM_MOUSEWHEEL'
            if guest == '95' and complete and lines and all(code == legacy for code in lines) and not native:
                route = 'WM_VSCROLL'
            check(tag + '.' + name, bool(route), route or 'No matching direction or mixed routes')
            found.append(route)
        check(tag + '.wheel-route', bool(found[0]) and found[0] == found[1], found[0])

    def reading(tag, level=1, poll=0, ps2_state='Served', platform_options=None):
        ended(tag)
        boot = capture(tag)
        log, report = (boot.block(name) for name in ('log', 'report'))
        check(tag + '.binding', boot.checked('binding')
              and binding_read_back(boot.block('binding'), level, poll, platform_options=platform_options))
        log_rows = (log or '').replace('\r\n', '\n').split('\n')
        check(tag + '.log', boot.exit('log') == 0 and log_output_ok(log_rows, level), boot.exit('log'))
        start_type = vxd_start_type(boot.block('vxd-reg'))
        check(tag + '.report', bool(start_type)
              and cf_system(report or '', guest, 'Command line')
              and report_ok(report or '', boot.exit('report'), guest, start_type,
                            level=level, poll=poll, ps2_state=ps2_state,
                            platform_options=platform_options), boot.exit('report'))
        check(tag + '.report-log', log is not None and report_log_matches(log, report or ''))
        reg = boot.block('winhid-reg') or ''
        if tag != 'config':
            settings, detail = settings_reading(boot, False, registry_settings(reg))
            reported = settings_dump(report_section(report or '', 'Settings', 'Coexistence').strip('\n'), False)
            check(tag + '.settings', settings is not None and reported == settings,
                  '/report settings differ from /settings' if settings is not None and reported != settings else detail)
        vxd = reg_section(boot.block('vxd-reg') or '', VXD_REG_KEY)
        static = (re.findall(r'^"StaticVxD"=(.*)$', vxd, re.M | re.I) == ['"RDCHID.VXD"']
                  and re.findall(r'^"Start"=(.*)$', vxd, re.M | re.I) == ['hex:00'])
        settings_rows = [line.strip().casefold() for line in reg_section(
            reg, WINHID_REG_KEY).splitlines()]
        values = read_back_matches('\n'.join(settings_rows),
                                   ('"options"=""', f'"debuglevel"=hex:{level:02x},00,00,00',
                                    f'"ps2poll"=hex:{poll:02x},00,00,00'))
        records = refusal_records(reg)
        check(tag + '.registry', static and values and records is not None,
              'Invalid refusal record in WinHid registry export' if records is None else '')
        transitions = {'level0': (1, 0), 'level1': (2, 0), 'restart': (1, 1), 'platform': (1, 0)}
        if tag in transitions:
            required = configured_values(*transitions[tag])
            following = boot.block('next-settings')
            check(tag + '.next-settings', read_back_matches(following, required)
                  and (tag != 'platform' or platform_read_back(following, PLATFORM_INPUT_SWITCHES)))
        return log or '', report or '', records or []

    def identified(tag, *logs, level=1):
        for name, line in (('version', vxd_banner(level)),
                           ('pad', 'ps2: touchpad Synaptics 7.2 on IRQ 12')):
            check(tag + '.' + name, all(line in log.splitlines() for log in logs))

    if guest not in ('xp', 'nt4'):
        ended('stage')
        stage = capture('stage')
        check('stage.read-back', stage.checked('stage')
              and binding_read_back(stage.block('stage'), int(family != 'levels'), 0,
                                    stage=True, platform_options='' if family == 'coex' else None))

    if family == 'ptr':
        log, _, _ = reading('read')
        identified('read', log)
        action('read', 'drag')
        action('read', 'tap')
        wheel('read')
    elif family == 'levels':
        for level in range(3):
            tag = f'level{level}'
            log, report, _ = reading(tag, level)
            boot = capture(tag)
            action(tag, 'keys')
            read_log = checks[tag + '.log']['status'] == 'PASS'
            keys_sent = (boot.count('E0 DONE keys') == 1 and
                         checks[tag + '.keys-injected']['status'] == 'PASS')
            saved_log = report_log(report)
            logs = (log, saved_log or '')
            read_both = read_log and saved_log is not None
            check(tag + '.keyboard-private', read_both and keys_sent
                  and not any(keyboard_data_present(part) for part in logs))
            metadata, _, buffers = (saved_log or '').partition('\n' + LOG_HEADINGS[0] + '\n')
            head, _, ring = buffers.partition('\n' + LOG_HEADINGS[1] + '\n')
            if level:
                startup = head + '\n' + ring if 'Start head full.' in metadata.split('\n') else head
                identified(tag, log, startup, level=level)
            else:
                check(tag + '.ordinary-lines-absent', read_both
                      and not any(ORDINARY_LINE.search(part) for part in (log, head, ring)))
            packet_evidence = (any(ps2_packet_present(part) for part in logs) if level == 2
                               else not any(PACKET.search(part) for part in logs))
            check(tag + '.packet-lines', read_both and packet_evidence)
    elif family == 'noirq':
        log, report, records = reading('refuse',
                                  ps2_state='Not started - Why: no interrupt from the PS/2 mouse port')
        check('refuse.missing-irq-line', bool(re.search(
            r'^ps2: the PS/2 mouse port has data but IRQ 12 never arrived; the (?:touch pad|pointing device)'
            r' cannot be served \(Ps2Poll 1 reads it without the interrupt\)$', log, re.M)))
        check('refuse.reason-34', (1, 6, 34) in records
              and reported_refusal(report, 'current start', 1, 6, 34, 'no interrupt from the PS/2 mouse port'))
        complete, events = capture('refuse').events('drag', include_late=True)
        check('refuse.no-motion', complete and not events)
        _, report, records = reading('restart', ps2_state=None)
        check('restart.earlier-refusal', earlier_refusal(report) and (1, 6, 34) in records)
        log, report, records = reading('poll', poll=1,
                                  ps2_state='Served with fewer features - Why: no interrupt: polled')
        check('poll.interval', bool(re.search(r'^ps2: IRQ 12 never arrived; the PS/2 mouse port is polled '
                                              r'every 2 ms \(Ps2Poll 1\)$', log, re.M)))
        check('poll.reason-23', (1, 6, 23) in records
              and reported_refusal(report, 'current start', 1, 6, 23, 'no interrupt: polled'))
        action('poll', 'keys')
        action('poll', 'tap')
    elif family == 'coex':
        log, report, records = reading('platform', ps2_state=None, platform_options='')
        for fn, device, options in ((1, 'PS/2 mouse port', '/NOPS2 /NOKBC'),
                                    (2, 'SMBus touch pad', '/NOSMB'), (6, 'touch pad', '/NOTP')):
            line = f"vxd: the platform's input driver serves the {device}; set {options} on its Options line"
            check(f'platform.function-{fn}', (fn, 2, 3) in records and line in log.splitlines()
                  and reported_refusal(report, 'current start', fn, 2, 3, "the platform's input driver is active"))
        log, report, records = reading('switches', platform_options=PLATFORM_INPUT_SWITCHES)
        check('switches.i2c-held', (3, 2, 3) in records
              and "i2c: the platform is too old to say whether it runs its own I2C client" in log.splitlines()
              and reported_refusal(report, 'current start', 3, 2, 3, "the platform's input driver is active"))
        identified('switches', log)
        action('switches', 'drag')
    elif family == 'cf32':
        ended('identity')
        check('identity.set', capture('identity').checked('identity'))
        ended('config')
        boot = capture('config')
        nt = guest in ('xp', 'nt4')
        if not nt:
            reading('config')
            check('config.start-exit', boot.exit('start-exit') == 2, boot.exit('start-exit'))
        report = boot.block('report') or ''
        log = boot.block('log')
        start_type = None if nt else vxd_start_type(boot.block('vxd-reg'))
        if nt:
            check('config.report', report_ok(report, boot.exit('report'), guest), boot.exit('report'))
        check('config.report-system', cf_system(report, guest, 'Command line'))
        exported = None if nt else registry_settings(boot.block('winhid-reg') or '')
        expected, detail = settings_reading(boot, nt, exported)
        if exported is not None and exported[0][MACHINE_SETTINGS].get('serialtouch') != '':
            expected, detail = None, 'The WinHid key must export an empty REG_SZ SerialTouch'
        check('config.settings', expected is not None, detail)
        if nt:
            check('config.log', boot.exit('log') == 3 and log == UNREAD, boot.exit('log'))
        else:
            identified('config', log or '')
        first, second = boot.files('snap1'), boot.files('snap2')
        if nt:
            check('config.snapshot-unavailable', first == {} and second == {}
                  and boot.exit('snap1') == boot.exit('snap2') == 1,
                  [boot.exit('snap1'), boot.exit('snap2')])
        else:
            initial = snapshot_pairs(first or {}, report)
            later = snapshot_pairs(second or {}, report)
            new = later - initial
            first_settings = {name[:8] + '.SET' for name in initial}
            new_settings = {name[:8] + '.SET' for name in new}
            two_sets = (len(first_settings) == len(new_settings) == 1
                        and all(name[7] == 'A' for name in first_settings))
            different_minutes = False
            next_letter = False
            minute_detail = 'Could not identify both snapshot sets.'
            if two_sets:
                old, new_set = next(iter(first_settings)), next(iter(new_settings))
                different_minutes = old[:7] != new_set[:7]
                next_letter = ord(new_set[7]) == ord(old[7]) + 1
                minute_detail = (f'Snapshot sets have different minutes ({old[:7]} and {new_set[:7]}).'
                                 if different_minutes else old[:7])
            check('config.snapshot-same-minute', two_sets and not different_minutes, minute_detail)
            bad_settings = sorted({name for entries in (first or {}, second or {})
                                   for name, data in entries.items() if name.endswith('.SET')
                                   and not sidecar_ok(data, expected, False)})
            missing_settings = (missing_files(first or {}, *sorted(first_settings))
                                or missing_files(second or {}, *sorted(first_settings | new_settings)))
            check('config.snapshot-no-overwrite', two_sets and (different_minutes or next_letter)
                  and not bad_settings and not missing_settings
                  and first.keys() == initial | first_settings
                  and second.keys() == later | first_settings | new_settings
                  and all(second.get(name) == first[name] for name in initial | first_settings),
                  missing_settings or (', '.join(bad_settings) + ' differs from /settings'
                                       if bad_settings else sorted(new)))
            check('config.snapshot-exits', boot.exit('snap1') == boot.exit('snap2') == 0,
                  [boot.exit('snap1'), boot.exit('snap2')])
        quick = boot.files('quick') or {}
        folder, contents = quick_contents(quick)
        quick_report = text(contents.get('REPORT.TXT', b''))
        quick_settings = sidecar_ok(contents.get('RDCHSET.TXT', b''), expected, nt)
        check('config.quicksave', quick_settings
              and quick_ok(quick, folder, contents, guest, start_type, boot.exit('quick')),
              missing_files(contents, 'REPORT.TXT', 'RDCHSET.TXT', 'README.TXT')
              or (boot.exit('quick') if quick_settings else 'RDCHSET.TXT differs from /settings'))
        if guest == 'xp':
            check('config.zip', bool(contents) and quick_zip(quick.get(folder + '.zip', b''), contents),
                  missing_files(quick, folder + '.zip' if folder else 'Quick save ZIP'))

        ui_report = boot.block('ui-report') or ''
        check('config.window-report',
              (nt or bool(start_type))
              and report_ok(ui_report, report_status(ui_report), guest, start_type,
                            level=1, poll=0, ps2_state='Served')
              and cf_system(ui_report, guest, 'Save Report')
              and boot.ui_action('report-saved'),
              'UIREPORT.TXT missing' if not ui_report else 'Save Report evidence')
        ui_snap = boot.files('ui-snap')
        if nt:
            check('config.window-snapshot', ui_snap == {} and boot.ui_action('snapshot-unavailable'),
                  'Snapshot unavailable dialog or empty folder evidence missing' if ui_snap is None
                  or not boot.ui_action('snapshot-unavailable') else sorted(ui_snap))
        else:
            snap = ui_snap or {}
            missing = [pattern for pattern in ('*.R?', '*.S?', '*.SET')
                       if not any(fnmatchcase(name, pattern) for name in snap)]
            check('config.window-snapshot',
                  boot.ui_action('snapshot-saved') and saved_snapshot(snap, ui_report, expected),
                  ', '.join(f'{name} missing' for name in missing) or sorted(snap))
        ui_quick = boot.files('ui-quick') or {}
        ui_folder, ui_contents = quick_contents(ui_quick)
        ui_quick_report = text(ui_contents.get('REPORT.TXT', b''))
        ui_quick_settings = sidecar_ok(ui_contents.get('RDCHSET.TXT', b''), expected, nt)
        check('config.window-quicksave',
              ui_quick_settings
              and quick_ok(ui_quick, ui_folder, ui_contents, guest, start_type, report_status(ui_quick_report))
              and boot.ui_action('quick-saved') and ui_folder != folder,
              missing_files(ui_contents, 'REPORT.TXT', 'RDCHSET.TXT', 'README.TXT')
              or ('RDCHSET.TXT differs from /settings' if not ui_quick_settings else
                  'Quick save reused the switch folder name' if ui_folder == folder else ''))
        check('config.window-close', boot.ui_action('closed'), 'Client exit after Alt+F4')
        if guest == 'xp':
            ui_zip = ui_folder + '.zip'
            check('config.window-zip', bool(ui_contents) and quick_zip(ui_quick.get(ui_zip, b''), ui_contents),
                  missing_files(ui_quick, ui_zip if ui_folder else 'Window Quick save ZIP'))
        reports = (('/report', report), ('Save Report', ui_report),
                   ('/quicksave REPORT.TXT', quick_report), ('Quick save REPORT.TXT', ui_quick_report))
        report_settings = []
        for source, saved in reports:
            body = report_section(saved, 'Settings', 'Coexistence')
            actual = settings_dump(body.strip('\n'), nt)
            if expected is None or actual != expected:
                report_settings.append(source)
        check('config.report-settings', not report_settings, report_settings)
        if not nt:
            unmatched_logs = [name for name, saved in reports[1:]
                              if not report_log_matches(log or '', saved)]
            check('config.saved-report-logs', not unmatched_logs, unmatched_logs)

        identity = re.findall(r'^(Computer|User)=(.+)$', boot.block('identity') or '', re.M)
        name_lines = dict(identity)
        names = {'RDC-RIG-PC', 'RdcRigUser', *name_lines.values()}
        blocks = ((boot.block('report'), True), (log, False), (boot.block('settings'), False),
                  (boot.block('ui-report'), True))
        output = list(client_output(blocks, (first, second, quick, ui_snap, ui_quick)))
        folded = [value.casefold() for value, _ in output]
        leaks = sorted(name for name in names if any(name.casefold() in value for value in folded))
        missing_reports = [name + ' missing' for name, saved in reports if not saved]
        privacy_issues = leaks + missing_reports
        if any(SETUP_CANARY in value for value in folded):
            privacy_issues.append('Setup canary found in saved output')
        if any(not setup_report_ok(saved, required=is_report) for saved, is_report in output):
            privacy_issues.append('Setup log section differs from the required status line')
        check('config.privacy', len(identity) == 2
              and name_lines.get('Computer', '').upper() == 'RDC-RIG-PC'
              and name_lines.get('User', '').casefold() == 'rdcriguser'
              and not privacy_issues, privacy_issues)
        if not nt:
            canary_name, canary_value = SETTINGS_CANARY
            withheld = exported[1] if exported is not None else []
            seeded = [(raw, value) for key, name, raw, value in withheld
                      if key == MACHINE_SETTINGS and name == canary_name.lower()]
            has_canary = len(seeded) == 1 and seeded[0][1] == canary_value and (
                seeded[0][0].lower().startswith(('"', 'hex(1):')))
            exposed = withheld_leaks(withheld, [value for value, _ in output])
            if any(canary_value.casefold() in value for value in folded):
                exposed = sorted(set(exposed) | {canary_name.lower()})
            check('config.settings-private', has_canary and not exposed,
                  exposed if has_canary else 'WinHid registry export missing the seeded test value')
        window = boot.ui_window()
        picture = 'The picture was not read for the title.'
        if not boot.screenshot:
            check('config.window', False, boot.screenshot_error or 'Window screenshot missing or invalid')
        elif not window:
            checks['config.window'] = {'status': 'NEEDS-PERSON',
                                       'detail': f'Guest window title missing. {picture}'}
        elif len(window) != 1:
            check('config.window', False, f'Guest reported multiple window titles. {picture}')
        else:
            visible, foreground, title = window[0]
            if visible == foreground == '1':
                detail = f'Guest reported visible foreground title: {title}.'
            else:
                detail = f'Guest reported title: {title} (visible={visible}, foreground={foreground}).'
            check('config.window', visible == foreground == '1' and WINDOW_TITLE.fullmatch(title) is not None,
                  f'{detail} {picture}')
    else:
        raise ValueError(f'Unknown reading {leg}')
    return checks
