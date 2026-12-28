# SPDX-License-Identifier: GPL-2.0-or-later
"""Check that diagnostic C calls cannot print keyboard input."""
import argparse
from bisect import bisect_right
import hashlib
from pathlib import Path
import posixpath
import re
import sys

ROOT = Path(__file__).resolve().parents[1]

# Review complete expressions, including the source of short local names.
# Fixed boot report lengths, device names and descriptor metadata are independent of keys.
KEYBOARD_ARGS = {
    "src/core/hid/hidkeyboard.c": (),
    "src/core/hid/hidwalk.c": (),
    "src/core/hid/nt/hidin.c": (
        "Len", "h->Keys.ShortReports",
    ),
    "src/core/i2chid/nt/i2chid.c": (
        "h->Name", "r", "pl.NFingers", "contacts", "h->MaxIn - 2",
        '!h->HasMouse ? "" : h->PtpOn ? "precision touch pad (multi-touch mode)" :'
        ' h->ML.Kind == HID_PTR_TOUCHPAD ? "touch pad" :'
        ' h->ML.Kind == HID_PTR_DIGITIZER ? "touch screen / pen" :'
        ' h->ML.X.Relative ? "pointer (touch pad in mouse mode)" : "absolute pointer"',
        'h->HasMouse && h->HasKbd ? " + " : ""', 'h->HasKbd ? "keyboard" : ""',
        "h->Vid", "h->Pid", "h->Ver", "h->Addr", "Info->Name", "Reg", "Hids[Index]->Name", "h->Quirks", "h->FwVersion", "info.Name",
        # Device descriptions, returned by the same code for the diagnostics UI.
        "Index", "h->DescReg", "h->HasMouse || h->TouchOn", "h->ML.Kind", "h->HasKbd",
        "h->MaxIn", "h->Reports", "h->ShortKeyboardReports", "h->Fast", "h->PtpOn", "what", "h->ControllerName",
        '(h->HasMouse || h->TouchOn) && h->HasKbd ? " + keyboard" : ""',
        'h->Fast ? "fast (400 kHz)" : "standard (100 kHz)"',
    ),
    "src/nt/ntinput.c": (
        "st", 'i ? "mouclass" : "kbdclass"', "v", "Kbd.Number", "Mou.Number", "What",
        '(Kind == EXT_KBD) ? "keyboard" : "pointer"',
        'done ? "disconnected" : "of an old device stack gone"',
        'Enable ? "opened" : "closed"', 'InTextSetup ? " (text-mode setup)" : ""',
        "Name", 'ext->Kind == EXT_KBD ? "keyboard" : "pointer"',
        "sp->Parameters.DeviceIoControl.IoControlCode",
    ),
    "src/nt/ps2/ntps2.c": (
        "Ps.Pad.Info", "Ps.Pad.Name", "id", "irq", "st", "Ps.MouseId", "pad->Info", "name", "Ps.Mouse.id",
        'Ps.KbdSilent ? "no" : "yes"', 'Ps.Aux ? "yes" : "no"',
        'Ps.Native ? ", touch pad " : ""', 'Ps.Native ? Ps.Pad.Name : ""',
        "fault",    # the set-up step Ps2BareStart stopped at
        # The TrackPoint's button count and how many of its settings were written.
        'TpHasMiddle(&guest) ? "with" : "no"', "(unsigned)guest.Applied", "(unsigned)guest.Uncertain",
        'TpHasMiddle(&stick) ? "with" : "no"', "(unsigned)stick.Applied", "(unsigned)stick.Uncertain",
    ),
    "src/nt/img_tser.c": ("Line", "Port.Number"),
    "src/vxd/sertouch.c": (
        "(unsigned long)port", "(unsigned)number", "operation", "(long)(int)error",
        "(unsigned)serial.open_number", 'serial.notified ? "remove notification" : "close"',
        "(unsigned)serial.number", "tw_ser_name(serial.proto)", "(unsigned long)serial.baud",
        "(unsigned long)flags", "(unsigned)frame.n", "tw_ser_name(proto)",
    ),
    "src/vxd/vxddiag.c": (
        # Function and byte count precede the separately checked pointer report.
        'report.function == HID_PS2_DIAG ? "ps2" : report.function == HID_SMB_DIAG ? "smb" : "i2c"',
        "report.length", "line", "i", "entry->model", "entry->bus_addr", "record.text",
    ),
    "src/nt/wdm/wdmhidi.c": ("r",),
    # Key is the PCI bus/device/function number in this file.
    # Mouse discovery emits counts and a normalized, bounded PnP ID from the PDO.
    "src/nt/wdm/wdmsmb.c": ("dev->Key", "Key", "owner->Grant.Bdf", "bdf",
                          "interfaces", "collected", "firstId"),
    "src/core/engine/nt/ptp.c": (),
    "src/win32/rdchmon/rdchmon.c": (),
    "src/win32/rdchmon/monlogic.c": (),
    # PS/2 report bytes are tagged as aux data by the controller. SMBus report
    # bytes come from pad registers.
    "src/vxd/vxddiag.c": (
        'report.function == HID_PS2_DIAG ? "ps2" : "smb"',
        "report.length", "line", "i", "entry->model", "entry->bus_addr", "record.text",
    ),
}

TOKEN = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|'
                   r"'(?:\\.|[^'\\])*'|[A-Za-z_]\w*|[0-9]\w*|[^\s]", re.S)
FORMAT_AT = {
    "UsbLog": 1, "HidLog": 1, "RdcLog": 1, "RdcDiagLog": 1,
    "DbgPrint": 0, "DbgPrintEx": 2, "DbgPrintExWithPrefix": 3,
    "vDbgPrintEx": 2, "vDbgPrintExWithPrefix": 3,
    "kprintf": 0, "DBG": 0, "DBG2": 0, "KdPrint": 0, "KdPrintEx": 2,
    "UsbFormat": 2, "ksnprintf": 2,
}
TEXT_AT = {
    "TserLog": 1, "OsLogStr": 0, "hid_log_emit": 0, "OutputDebugString": 0,
    "OutputDebugStringA": 0, "OutputDebugStringW": 0,
    "Log": 0, "EngLog": 1, "log": 0, "hid_log": 0,
    "hid_diag_report": 1, "hid_diag_query": 3, "hid_diag_controller": 2,
}

FILE_WRITES = {"WriteFile", "WriteFileEx"}
# Non-literal formats in input-path units, each a fixed text from a table.
REVIEWED_FORMATS = {
    # The coexistence table's line for a held I2C function (coexist.c).
    ("src/vxd/platvxd.c", "HID_LOG", "refusal - > line"),
    # A choice between two literals by devnode kind.
    ("src/vxd/pnp.c", "HID_LOG", 'p - > kind = = PK_INPUT ? "pnp: cannot start input devnode %08lx\\n" '
     ': "pnp: cannot start controller %08lx\\n"'),
}
# Sinks whose arguments before the format select the level or component.
LEVEL_SINKS = {"UsbLog", "HidLog", "RdcLog", "RdcDiagLog", "DbgPrintEx",
               "DbgPrintExWithPrefix", "vDbgPrintEx", "vDbgPrintExWithPrefix", "KdPrintEx"}

# Names used for packets and key data. Match identifier tokens so that a
# diagnostic string about a report or a keyboard does not trigger the rule.
KEY_DATA = re.compile(
    r"^(?:rep|report|frame|(?:rep|report|frame)_?(?:data|buf(?:fer)?|bytes?|payload|packet)|"
    r"(?:input|hid|kbd|keyboard|last|raw)_?report(?:_?(?:data|buf(?:fer)?|bytes?|payload))?|"
    r"(?:raw|input)_?(?:buf(?:fer)?|data|bytes?|payload)|"
    r"(?:make|break|scan|key|rep)_?codes?|scancodes?|scans?|"
    r"(?:kbd|keyboard|key)_?(?:data|buf(?:fer)?|bytes?|event|state|down|up|flags|"
    r"scan|code|input|queue|ring|save|held)s?|"
    r"(?:physical|ctrl|control|shift|alt)_?down|"
    r"mod(?:ifier)?_?(?:bits?|mask|state|bytes?|flags)|modifiers?)$", re.I)
OPEN = {"(": ")", "[": "]", "{": "}"}
IDENTIFIER = re.compile(r"[A-Za-z_]\w*")


def arguments(tokens, start):
    """Split one argument list, preserving nested expressions."""
    stack = [")"]
    first = start + 1
    args = []
    for i in range(first, len(tokens)):
        token = tokens[i]
        if token in OPEN:
            stack.append(OPEN[token])
        elif token == stack[-1]:
            stack.pop()
            if not stack:
                if args or i != first:
                    args.append(tuple(tokens[first:i]))
                return args, i
        elif token == "," and len(stack) == 1:
            args.append(tuple(tokens[first:i]))
            first = i + 1
    raise ValueError("unclosed log argument list")


def log_inputs(name, args):
    """Return the format (if any) and the values supplied to the sink."""
    if name.startswith("HID_LOG"):
        if len(args) != 2 or args[1][:1] != ("(",):
            raise ValueError("expected HID_LOG argument tuple")
        values, end = arguments(args[1], 0)
        if end != len(args[1]) - 1 or values[0][0] != "HID_LOG_BUFFER":
            raise ValueError("expected HID_LOG argument tuple with HID_LOG_BUFFER")
        values[0] = values[0][1:]
        return values[0], values[1:]
    if name in TEXT_AT:
        return None, args[TEXT_AT[name]:]
    if name in FILE_WRITES:
        return None, [args[1]]
    if name in {"KdPrint", "KdPrintEx", "DBG", "DBG2"} and len(args) == 1 and args[0][:1] == ("(",):
        values, end = arguments(args[0], 0)
        if end == len(args[0]) - 1:
            args = values
    fmt = FORMAT_AT[name]
    return args[fmt], args[fmt + 1:]


def check_file(path, name, allowed, input_unit=False):
    source = path.read_text(encoding="ascii")
    # C splices lines before recognizing comments, strings or identifiers.
    splices = [match.start() - 2 * i for i, match in
               enumerate(re.finditer(r"\\\n", source))]
    source = source.replace("\\\n", "")
    lines = [match.start() for match in re.finditer("\n", source)]
    matches = [match for match in TOKEN.finditer(source) if not match[0].startswith(("/*", "//"))]
    tokens = [match[0] for match in matches]
    errors = []
    for i, token in enumerate(tokens[:-1]):
        if not (token in FORMAT_AT or token in TEXT_AT or token in FILE_WRITES
                or token.startswith("HID_LOG")):
            continue
        if tokens[i + 1] != "(":
            # A pointer to a sink would hide its later calls from this check.
            if allowed is not None and token not in {"HID_LOG_BUFFER", "log", "Log"}:
                line = 1 + bisect_right(lines, matches[i].start()) + bisect_right(splices, matches[i].start())
                errors.append(f"{name}:{line}: {token}: used without a call in keyboard path")
            continue
        # The macro's formal parameters and function declarations are not calls.
        if i and tokens[i - 1] in {"define", "void", "int", "ULONG"}:
            continue
        offset = matches[i].start()
        location = f"{name}:{1 + bisect_right(lines, offset) + bisect_right(splices, offset)}:"
        try:
            args, _ = arguments(tokens, i + 1)
            if name == "src/include/hidtrace.h" and token == "HID_LOG" and args == [("level",), ("args",)]:
                continue
            fmt, values = log_inputs(token, args)
        except (IndexError, ValueError) as error:
            errors.append(f"{location} {token}: {error}")
            continue
        if allowed is not None or input_unit:
            if fmt is not None and (not fmt or any(
                    not (part.startswith('"') or (input_unit and re.fullmatch(r"[A-Z][A-Z0-9_]*", part)))
                    for part in fmt)) \
                    and (name, token, " ".join(fmt)) not in REVIEWED_FORMATS:
                errors.append(f"{location} {token}: expected a literal format in keyboard path")
            # The level decides whether a line is kept, so it is a schema constant.
            levels = args[:1] if token.startswith("HID_LOG") else \
                args[:FORMAT_AT[token]] if token in LEVEL_SINKS else ()
            for expr in levels:
                if not (schema_constant(expr) or all(part.startswith('"') for part in expr)):
                    errors.append(f"{location} {token}: expected a constant level in keyboard path")
        if allowed is not None:
            rejected = [expr for expr in values if expr not in allowed
                        and not (fmt is None and expr and all(part.startswith('"') for part in expr))]
        else:
            rejected = [expr for expr in ([fmt] if fmt else []) + values
                        if any(KEY_DATA.fullmatch(part) for part in expr)]
        for expr in rejected:
            errors.append(f"{location} {token}: unreviewed log argument {' '.join(expr)}")
    return errors

# Record 0010, section 6: the structural privacy rule. The audit checks two
# finite things, the collector schema and the call graph, instead of
# looking for the ways a key value could be written.
#
# - Schema: every input of the early collector (src/include/rdchearlydiag.h)
#   is an enumerated code, a 32-bit number or a pointer to a record of the
#   same header. No input is a character, a byte, a void pointer or a
#   function pointer. Collector call sites outside the collector pass only
#   schema constants, or an exact expression on that unit's reviewed list.
# - Call graph: the collector units reference only each other. Each writer
#   symbol is referenced only by the units listed for it, only as a direct
#   call, and never by an input-path unit. A unit that may hold key data
#   (an input-path unit, a 9x bridge between the input paths and the shared
#   writers, every assembly source, and every unit that reaches hardware
#   or builds names: port input, inline assembly, token pasting) is sealed
#   by its digest in the inventory, with the headers it includes from this
#   repository. A unit outside that set reaches an input-path unit only
#   through an inventoried symbol. Any change to the sealed units or the
#   edges is a new inventory line, which a maintainer reviews.

INVENTORY = "scripts/log-keys-inventory.txt"
EARLY_HEADER = "src/include/rdchearlydiag.h"
CODEC_HEADER = "src/include/rdchdiag.h"
COLLECTOR_HEADERS = {EARLY_HEADER, CODEC_HEADER}
COLLECTOR_UNITS = {
    "src/core/diag/earlydiag.c", "src/core/diag/rdchdiag.c", "src/core/diag/hidlog.c",
    "src/core/diag/snapblk.c",
}
# Codec helpers that only decode, compare or move words. Everything else
# declared in rdchdiag.h stores, captures or answers, so it is a writer.
CODEC_READERS = {
    "rdch_get16", "rdch_get32", "rdch_put16", "rdch_put32", "rdch_refusal_read",
    "rdch_evidence_read", "rdch_snapshot_read", "rdch_snapshot_next",
    "rdch_same_identity", "rdch_log_allows", "rdch_ring_copy", "rdch_sn_block_read",
    "rdch_usb_device_valid", "rdch_usb_config_valid",
    "rdch_sn_model_id", "rdch_sn_namespace_path", "rdch_sn_keyboard_id",
}
# The 9x line, which predates record 0010, stores through these wrappers.
BRIDGE_UNITS = {
    "src/vxd/vxdsnap.inc": {"rdch_sn_report_write"},
    "src/vxd/vxdsnap-answer.inc": {"rdch_snapshot_write", "rdch_sn_block_write"},
    "src/vxd/vxddiag.c": {
        "rdch_refusal_write", "rdch_refusal_remove_ccb", "rdch_evidence_write",
        "rdch_snapshot_write", "rdch_record_refusal", "rdch_record_started",
        "rdch_log_answer", "rdch_diagnostics_answer",
    },
    "src/vxd/hidlog.c": {
        "rdch_log_capture", "rdch_log_set_level", "rdch_ring_append",
        "rdch_log_init", "rdch_ring_init",
    },
}
# Other users of the shared writers, with each reviewed call: the report
# writer rewrites a received record, and the USB touch minidriver
# (record 0002, an input-path unit) keeps its own log and records.
# Any other call, or other arguments, fail the check.
READER_UNITS = {
    "src/win32/report.c": {"rdch_refusal_remove_ccb": {("clean",)}},
    "src/nt/img_tser.c": {
        "rdch_log_capture": {("& Head", "Line", "n")},
        "rdch_ring_append": {("& Ring", "Line", "n")},
        "rdch_log_init": {("& Head", "RdcLevelRead ( )")},
        "rdch_ring_init": {("& Ring",)},
        "rdch_record_refusal": {("& Refusals", "& record")},
        "rdch_first_reason": {("& Once", "& record . id", "record . reason")},
        "rdch_record_started": {("& Refusals", "& Once", "& id", "DriverVersion ( )", "OsTimeMs ( )")},
        "rdch_evidence_write": {("Buffer", "& entry")},
        "rdch_log_answer": {("Buffer", "Out", "& Head", "& info", "CopyRing")},
        "rdch_diagnostics_answer": {("Buffer", "Out", "& Head", "& info", "& Refusals")},
        "rdch_log_set_level": {("& Head", "rdch_get32 ( Buffer )")},
    },
    "src/wdm/rdctouch.c": {
        "rdch_sn_report_write": {
            ("X - > Captured [ X - > CaptureNext ]", "SNAP_RECORD_SIZE", "R", "N", "0"),
        },
        "rdch_sn_block_write": {
            ("g_RefusedPayload + used", "sizeof ( g_RefusedPayload ) - used", "blocks + i"),
        },
        "rdch_snapshot_write": {
            ("g_RefusedValue", "sizeof ( g_RefusedValue )", "& header", "& refusal", "1"),
            ("Buffer", "Out", "& header", "blocks", "count"),
        },
        "rdch_log_capture": {("& g_Head", "Line", "len")},
        "rdch_refusal_write": {("buffer . bytes", "& record"),
                               ("g_Refusals . record [ slot ]", "& record")},
        "rdch_evidence_write": {("g_Evidence . entry [ i ]", "& e")},
        "rdch_log_init": {("& g_Head", "RDCH_LEVEL_NORMAL")},
        "rdch_log_set_level": {("& g_Head", "level")},
        "rdch_log_answer": {("Buffer", "Out", "& g_Head", "& info", "CopyRing")},
        "rdch_diagnostics_answer": {("Buffer", "Out", "& g_Head", "& info", "& g_Refusals")},
    },
}
# Early collector producers: unit -> reviewed exact argument expressions.
# Slice 6 has none; each live producer is added with its review.
PRODUCERS = {}
# Units that read, queue, forward or keep keyboard data or key state.
INPUT_UNITS = {
    "src/core/ps2/dos9x/kbc.c", "src/core/i2chid/dos9x/i2c.c",
    "src/vxd/platvxd.c", "src/vxd/vxdent.asm",
    "src/nt/ntinput.c", "src/nt/ps2/ntps2.c", "src/nt/wdm/wdmhidi.c",
    "src/nt/wdm/wdmsmb.c", "src/core/hid/nt/hidin.c", "src/core/i2chid/nt/i2chid.c",
    "src/core/engine/nt/ptp.c", "src/win32/rdchmon/rdchmon.c",
    "src/win32/rdchmon/monlogic.c",
    # Serial decoding, sample dispatch and the pipe carry private input.
    "src/win32/rdchmon/monserial.c", "src/win32/rdchmon/monstream.c",
    "src/win32/rdchmon/monpipe.c",
    # Callees that receive key data: the HID keyboard parser, the DOS and
    # 9x report consumers that see every report of a composite device,
    # and the USB touch minidriver, which relays keyboard collections.
    "src/core/hid/nt/hidparse.c", "src/core/hid/hidkeyboard.c",
    "src/core/hid/hidwalk.c", "src/core/touch/host/touchhost.c",
    "src/core/engine/dos9x/ptp.c", "src/dos/core/hidmouse.c", "src/wdm/rdctouch.c",
    # The touch HID parser receives every report and selects by report id.
    "src/core/touch/core/twhid.c",
    # The pass-through queue holds the reports of keyboard collections.
    "src/core/touch/bind/tpass.c",
    # Serial readers and the decoder handle raw port bytes. The NT serial
    # image's touch sink receives generated keyboard events.
    "src/core/touch/core/twser.c", "src/vxd/sertouch.c",
    "src/nt/twntser.c", "src/nt/img_tser.c", "src/win32/sertouch.c",
    # The DOS control block and its key queue (cb->kq): defined, set up and
    # read beside the resident core and the 9x glue.
    "src/dos/core/corent.c", "src/dos/core/hostopt.c", "src/vxd/pnp.c", "src/vxd/pnpin.c",
    # The touch key helpers and the keyboard report encoder see the keys
    # the touch engine emits.
    "src/core/touch/core/twcfg.c", "src/core/touch/core/descbuild.c",
}
# Units that register operations or sinks with an input-path unit: the
# functions they place in a table run inside the input path.
REGISTRAR_UNITS = {"src/nt/img_hidi.c", "src/nt/img_ps2.c", "src/nt/img_smb.c"}
REGISTRATIONS = re.compile(r"\w+_set_sink|NtInputRegisterOps|TouchHostInit")
# Members of the shared DOS control block that hold keys.
KEY_MEMBERS = {"kq", "kq_head", "kq_tail"}
# Language forms that reach hardware or assemble a name from pieces.
ESCAPES = {"inb", "inw", "inl", "inp", "_inp", "inpw", "_inpw", "inpd", "_inpd",
           "READ_PORT_UCHAR", "READ_PORT_USHORT", "READ_PORT_ULONG",
           "READ_PORT_BUFFER_UCHAR", "READ_PORT_BUFFER_USHORT", "READ_PORT_BUFFER_ULONG",
           "__inbyte", "__inword", "__indword", "_asm", "__asm", "asm", "__emit__",
           "_emit", "##"}
# Ways keys arrive from the system rather than the hardware: the NT class
# driver and i8042 hooks, Win32 hooks, messages and state reads, the VKD
# services, BIOS calls and the BIOS keyboard buffer and flags.
KEY_SOURCES = {
    "KEYBOARD_INPUT_DATA", "PKEYBOARD_INPUT_DATA", "IOCTL_INTERNAL_KEYBOARD_CONNECT",
    "IOCTL_INTERNAL_I8042_HOOK_KEYBOARD", "KeyboardClassServiceCallback",
    "PSERVICE_CALLBACK_ROUTINE", "WH_KEYBOARD", "WH_KEYBOARD_LL", "KBDLLHOOKSTRUCT",
    "WM_KEYDOWN", "WM_KEYUP", "WM_SYSKEYDOWN", "WM_SYSKEYUP", "WM_CHAR", "WM_SYSCHAR",
    "WM_DEADCHAR", "WM_SYSDEADCHAR", "WM_UNICHAR", "WM_INPUT", "GetAsyncKeyState",
    "GetKeyState", "GetKeyboardState", "GetRawInputData", "RegisterRawInputDevices",
    "int86", "int86x", "int386", "int386x", "intr", "_int86", "_int86x", "_bios_keybrd",
    "_dos_getvect", "_dos_setvect", "bdos", "getch", "_getch", "kbhit", "_kbhit",
}
KEY_SOURCE_NAMES = re.compile(r"VKD_\w+|_?VKD_\w+|\w*[Kk]bd[Cc]lass\w*")


def key_source_literal(token):
    """BIOS data area keyboard flags, buffer and buffer bounds (40:17h-40:3Dh,
    40:80h-40:83h) as hexadecimal linear or packed segment:offset addresses."""
    if not token[:2].lower() == "0x":
        return False
    try:
        value = int(token.rstrip("uUlL"), 16)
    except ValueError:
        return False
    value = value - 0x400000 + 0x400 if 0x400000 <= value <= 0x40FFFF else value
    return 0x417 <= value <= 0x43D or 0x480 <= value <= 0x483
# rdch_log_answer copies the 9x ring through its caller's function. The
# early collector copies its own ring and does not call it.
CALLBACKS = {"copy"}
C_KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "do", "else"}
SCHEMA_SCALARS = {"rdch_u32"}


C_REFERENCE_TOKEN = re.compile(r"->|--|\.\.\.|" + TOKEN.pattern, TOKEN.flags)


def c_tokens(source, pattern=TOKEN):
    source = source.replace("\r\n", "\n").replace("\\\n", "")
    return [t for t in pattern.findall(source) if not t.startswith(("/*", "//"))]


def asm_tokens(source):
    return [t.strip("_") for t in ASM_IDENT.findall(re.sub(r";[^\n]*", "", source))]


ASM_IDENT = re.compile(r'"(?:[^"]|"")*"|\'[^\']*\'|[A-Za-z_.$?@][\w.$?@]*')


def is_assembly(name):
    return name.endswith((".asm", ".inc")) and name not in {
        "src/core/i2chid/dos9x/i2c-client.inc", "src/vxd/vxdsnap.inc", "src/vxd/vxdsnap-answer.inc",
    }


def digest(text):
    return hashlib.sha256(text.replace("\r\n", "\n").encode("ascii")).hexdigest()


def schema_constant(expr):
    """An enumerator or macro name, an integer, or those joined by | ( )."""
    return bool(expr) and all(
        re.fullmatch(r"(?:RDCH|LOG)_[A-Z0-9_]+|[0-9][0-9A-Fa-fxXuUlL]*|[|()]", part)
        for part in expr)


def header_functions(source):
    tokens = c_tokens(re.sub(r"^[ \t]*#.*$", "", source, flags=re.M))
    return {tokens[i] for i in range(len(tokens) - 1)
            if tokens[i + 1] == "(" and re.fullmatch(r"rdch_\w+", tokens[i])}


def split_top(tokens, separator):
    parts, depth, first = [], 0, 0
    for i, token in enumerate(tokens):
        if token in OPEN:
            depth += 1
        elif token in OPEN.values():
            depth -= 1
        elif token == separator and depth == 0:
            parts.append(tokens[first:i])
            first = i + 1
    parts.append(tokens[first:])
    return [part for part in parts if part]


def check_schema(source, name=EARLY_HEADER):
    """Check every struct member and function parameter of the early header."""
    errors = []
    text = re.sub(r"^[ \t]*#.*$", "", source.replace("\r\n", "\n"), flags=re.M)
    tokens = c_tokens(text)
    structs = set(re.findall(r"\bstruct\s+(rdch_early_\w+)\s*\{", text))
    enums = set(re.findall(r"\benum\s+(rdch_early_\w+)\s*\{", text))
    # The collector state is opaque to callers and only ever passed back.
    state = {"rdch_early_diag", "rdch_early_line"}
    readers = {"rdch_early_log", "rdch_early_refusals", "rdch_early_refusal_evidence",
               "rdch_early_evidence"}

    def check_decl(decl, where, param=False, output=False):
        decl = [t for t in decl if t != "const"]
        if not decl or decl == ["void"]:
            return
        size = 2 if decl[0] in {"struct", "enum", "union"} else 1
        base, rest = decl[:size], decl[size:]
        for declarator in split_top(rest, ",") or [[]]:
            stars = declarator.count("*")
            if "(" in declarator:
                ok = False
            elif base == ["rdch_u32"]:
                ok = stars == 0 or (output and stars == 1)
            elif base[0] == "enum":
                ok = base[1] in enums and stars == 0 and "[" not in declarator
            elif base[0] == "struct" and base[1] == "rdch_early_diag":
                ok = param and stars == 1
            elif base[0] == "struct":
                ok = base[1] in structs - state and stars <= 1 and "[" not in declarator
            elif base in (["rdch_u8"], ["unsigned"]):
                ok = output and stars == (1 if base == ["rdch_u8"] else 0)
            else:
                ok = False
            if not ok:
                errors.append(f"{name}: {where}: {' '.join(base + declarator)} "
                              "is outside the collector schema")

    for match in re.finditer(r"\bstruct\s+(rdch_early_\w+)\s*\{", text):
        if match[1] in state:
            continue
        depth, i = 1, match.end()
        while depth:
            depth += {"{": 1, "}": -1}.get(text[i], 0)
            i += 1
        # Nested struct and union bodies only group members.
        body = re.sub(r"\b(?:struct|union)\s*\{|\}\s*\w*", "", text[match.end():i - 1])
        for decl in split_top(c_tokens(body), ";"):
            check_decl(decl, f"struct {match[1]}")
    for i in range(len(tokens) - 1):
        if tokens[i + 1] != "(" or not re.fullmatch(r"rdch_\w+", tokens[i]):
            continue
        args, _ = arguments(tokens, i + 1)
        for pos, arg in enumerate(args):
            check_decl(list(arg), f"{tokens[i]} parameter {pos + 1}", param=True,
                       output=tokens[i] in readers)
    return errors


def unit_sources(root, overrides=None):
    """All tracked-style sources under src, minus tests, with overrides."""
    units = {}
    for path in sorted((root / "src").rglob("*")):
        relative = path.relative_to(root)
        if path.suffix in {".c", ".h", ".asm", ".inc"} and "test" not in relative.parts:
            units[relative.as_posix()] = path.read_text(encoding="ascii")
    for name, text in (overrides or {}).items():
        if text is None:
            units.pop(name, None)
        else:
            units[name] = text
    return units


def collector_symbols(units):
    early = header_functions(units.get(EARLY_HEADER, ""))
    codec = header_functions(units.get(CODEC_HEADER, "")) - CODEC_READERS
    return early, codec


def allowed_symbols(name, early, codec):
    if name in COLLECTOR_UNITS or name in COLLECTOR_HEADERS:
        return early | codec
    if name in PRODUCERS:
        return early
    return BRIDGE_UNITS.get(name, set()) | set(READER_UNITS.get(name, {}))


def unit_tokens(name, text):
    return asm_tokens(text) if is_assembly(name) else c_tokens(text)


def reference_tokens(name, text):
    if is_assembly(name):
        return set(asm_tokens(text))
    tokens = c_tokens(text, C_REFERENCE_TOKEN)
    return {token for i, token in enumerate(tokens)
            if i == 0 or tokens[i - 1] not in {".", "->"}}


def local_includes(name, text, units):
    """Headers and include files of this repository that a unit includes."""
    found = []
    pattern = (r'^\s*%include\s+"([^"]+)"' if is_assembly(name) else r'^\s*#\s*include\s+"([^"]+)"')
    for include in re.findall(pattern, text, re.M):
        here = posixpath.normpath(posixpath.join(posixpath.dirname(name), include))
        if here in units:
            found.append(here)
            continue
        base = include.rsplit("/", 1)[-1]
        found.extend(sorted(n for n in units if n.rsplit("/", 1)[-1] == base))
    return found


def sealed_units(units):
    sealed = set()
    for name, text in units.items():
        tokens = unit_tokens(name, text)
        escape = (name in INPUT_UNITS or name in BRIDGE_UNITS or name in REGISTRAR_UNITS
                  or is_assembly(name))
        if not escape:
            escape = bool((ESCAPES | KEY_SOURCES) & set(tokens)) or "##" in text or \
                re.search(r"^\s*#\s*pragma\s+aux\b", text, re.M) is not None or \
                any(KEY_SOURCE_NAMES.fullmatch(t) for t in tokens) or \
                any(key_source_literal(t) for t in tokens if t[:1].isdigit()) or \
                re.search(r"MK_FP\s*\(\s*0x0*40\b", text) is not None or \
                any(tokens[i] in KEY_MEMBERS and tokens[i - 1] in {".", ">"}
                    for i in range(1, len(tokens))) or \
                (not name.endswith(".h") and any(
                    REGISTRATIONS.fullmatch(t) and tokens[i + 1:i + 2] == ["("]
                    for i, t in enumerate(tokens)))
        # Win32 calibration dispatches input messages and handles private fit
        # data across its session, UI and store units.
        if escape or name.startswith("src/win32/calcli/"):
            sealed.add(name)
    pending = list(sealed)
    while pending:
        name = pending.pop()
        for include in local_includes(name, units[name], units):
            if include not in sealed:
                sealed.add(include)
                pending.append(include)
    return sealed


def input_exports(name, text):
    """Names a unit defines for other units."""
    if is_assembly(name):
        return {symbol.strip("_") for line in re.findall(
                    r"^[ \t]*(?:global|public)[ \t]+([^;\n]+)", text, re.M | re.I)
                for symbol in line.replace(" ", "").split(",") if symbol}
    tokens = c_tokens(re.sub(r"^[ \t]*#.*$", "", text.replace("\r\n", "\n"), flags=re.M))
    names, depth, start = set(), 0, 0
    for i, token in enumerate(tokens):
        if token == "{":
            statement = tokens[start:i]
            if depth == 0 and "(" in statement and "static" not in statement and "=" not in statement:
                first = statement.index("(")
                if first and IDENTIFIER.fullmatch(statement[first - 1]):
                    names.add(statement[first - 1])
            depth += 1
        elif token == "}":
            depth -= 1
            if depth == 0:
                start = i + 1
        elif token == ";" and depth == 0:
            statement = tokens[start:i]
            start = i + 1
            if {"static", "extern", "typedef"} & set(statement) or "(" in statement:
                continue
            for part in split_top(statement, ","):
                cut = [j for j, t in enumerate(part) if t in {"=", "["}]
                part = part[:cut[0]] if cut else part
                if len(part) > 1 and IDENTIFIER.fullmatch(part[-1]):
                    names.add(part[-1])
                elif len(part) == 1 and IDENTIFIER.fullmatch(part[0]) and names:
                    names.add(part[0])
    return names


def structure_report(root, overrides=None):
    """Return (errors, seals, uses) for the tree with overrides applied."""
    units = unit_sources(root, overrides)
    errors = []
    if EARLY_HEADER in units:
        errors.extend(check_schema(units[EARLY_HEADER]))
    else:
        errors.append(f"{EARLY_HEADER}: missing collector header")
    listed = (INPUT_UNITS | set(BRIDGE_UNITS) | set(READER_UNITS) | set(PRODUCERS)
              | REGISTRAR_UNITS | COLLECTOR_HEADERS)
    for name in sorted(listed - set(units)):
        errors.append(f"{name}: listed unit missing")
    early, codec = collector_symbols(units)
    symbols = early | codec
    collector_defined = set(CALLBACKS)
    for name in COLLECTOR_UNITS:
        tokens = c_tokens(re.sub(r"^[ \t]*#.*$", "", units.get(name, ""), flags=re.M))
        for i in range(len(tokens) - 1):
            if tokens[i + 1] == "(" and IDENTIFIER.fullmatch(tokens[i]):
                _, close = arguments(tokens, i + 1)
                if tokens[close + 1:close + 2] == ["{"]:
                    collector_defined.add(tokens[i])
    collector_macros = set()
    for name in COLLECTOR_UNITS | COLLECTOR_HEADERS:
        collector_macros.update(re.findall(r"^[ \t]*#[ \t]*define[ \t]+(\w+)", units.get(name, ""), re.M))

    for name, text in sorted(units.items()):
        tokens = unit_tokens(name, text)
        allowed = allowed_symbols(name, early, codec)
        for i, token in enumerate(tokens):
            if token not in symbols:
                continue
            if token not in allowed or (name in INPUT_UNITS and token in early):
                errors.append(f"{name}: {token}: collector reference outside its listed units")
                continue
            if name.endswith(".h") or name in COLLECTOR_UNITS:
                continue
            # Outside the collector a writer is only ever called directly.
            address = tokens[i - 1:i] == ["&"] and tokens[i - 2:i - 1] != ["&"]
            if tokens[i + 1:i + 2] != ["("] or address:
                errors.append(f"{name}: {token}: collector symbol used other than as a call")
            elif token in early:
                args, _ = arguments(tokens, i + 1)
                for arg in args:
                    if not schema_constant(arg) and arg not in PRODUCERS.get(name, ()):
                        errors.append(f"{name}: {token}: argument {' '.join(arg)} is not a schema constant")
            elif name in READER_UNITS:
                args, _ = arguments(tokens, i + 1)
                if tuple(" ".join(arg) for arg in args) not in READER_UNITS[name][token]:
                    errors.append(f"{name}: {token}: unreviewed writer call "
                                  f"({', '.join(' '.join(arg) for arg in args)})")
        if name in INPUT_UNITS and re.search(r'^\s*#\s*include\s+"[^"]*rdchearlydiag\.h"', text, re.M):
            errors.append(f"{name}: includes the early collector header")

    # The collector is closed: it reaches nothing outside its own units.
    for name in sorted(COLLECTOR_UNITS):
        text = units.get(name)
        if text is None:
            errors.append(f"{name}: collector unit missing")
            continue
        for include in re.findall(r'^\s*#\s*include\s+[<"]([^>"]+)[>"]', text, re.M):
            if include not in {"rdchdiag.h", "rdchearlydiag.h", "limits.h"}:
                errors.append(f"{name}: collector includes {include}")
        tokens = c_tokens(text)
        for i, token in enumerate(tokens[:-1]):
            if token in {"extern", "asm", "_asm", "__asm"} or token in ESCAPES:
                errors.append(f"{name}: {token}: outside the closed collector")
            elif (tokens[i + 1] == "(" and IDENTIFIER.fullmatch(token)
                  and token not in C_KEYWORDS and token not in collector_defined
                  and token not in collector_macros and token != "defined"):
                errors.append(f"{name}: {token}: call outside the closed collector")
        if re.search(r"^\s*#\s*pragma\b", text, re.M):
            errors.append(f"{name}: pragma in the closed collector")
        if "##" in text:
            errors.append(f"{name}: ##: outside the closed collector")

    sealed = sealed_units(units)
    seals = {name: digest(units[name]) for name in sorted(sealed)}
    exports = {}
    for name in INPUT_UNITS:
        if name in units:
            for symbol in input_exports(name, units[name]):
                exports.setdefault(symbol, set()).add(name)
    uses = set()
    for name, text in units.items():
        if name in sealed:
            continue
        for token in reference_tokens(name, text):
            for owner in exports.get(token, ()):
                uses.add((name, owner, token))
    # Data leaves a sealed unit through the functions and data it reaches
    # in unsealed units. Each such edge is a reviewed claim that it carries
    # no key data; a unit that does receive key data is an input-path unit.
    defined = {}
    for name, text in units.items():
        if name not in sealed and name.endswith(".c"):
            for symbol in input_exports(name, text):
                defined.setdefault(symbol, set()).add(name)
    # A macro of a sealed header can name a function under another name.
    aliases = {}
    for name in sealed:
        if name.endswith(".h"):
            for alias, body in re.findall(r"^[ \t]*#[ \t]*define[ \t]+(\w+)(?:\([^)]*\))?[ \t]+(.+)$",
                                          units[name].replace("\r\n", "\n"), re.M):
                aliases.setdefault(alias, set()).update(IDENTIFIER.findall(body))
    for name, text in units.items():
        if name not in sealed or name.endswith(".h"):
            continue
        own = input_exports(name, text) if not is_assembly(name) else set()
        tokens = reference_tokens(name, text)
        for token in list(tokens):
            tokens |= aliases.get(token, set())
        for token in tokens - own:
            for owner in defined.get(token, ()):
                uses.add((name, owner, token))
    return errors, seals, uses


def read_inventory(root):
    seals, uses = {}, set()
    path = root / INVENTORY
    if not path.is_file():
        return None, None
    for line in path.read_text(encoding="ascii").splitlines():
        parts = line.split("#", 1)[0].split()
        if parts[:1] == ["seal"] and len(parts) == 3:
            seals[parts[2]] = parts[1]
        elif parts[:1] == ["use"] and len(parts) == 4:
            uses.add((parts[1], parts[2], parts[3]))
        elif parts:
            raise ValueError(f"{INVENTORY}: malformed line: {line}")
    return seals, uses


def check_structure(root, overrides=None):
    errors, seals, uses = structure_report(root, overrides)
    try:
        reviewed_seals, reviewed_uses = read_inventory(root)
    except ValueError as error:
        return errors + [str(error)]
    if reviewed_seals is None:
        return errors + [f"{INVENTORY}: missing"]
    for name, value in seals.items():
        if name not in reviewed_seals:
            errors.append(f"{name}: unit that may hold key data is not sealed in {INVENTORY}")
        elif reviewed_seals[name] != value:
            errors.append(f"{name}: changed since its emission sites were reviewed "
                          f"(sealed {reviewed_seals[name][:12]}, now {value[:12]})")
    sealed_names = set(seals)
    for name in sorted(set(reviewed_seals) - set(seals)):
        errors.append(f"{name}: sealed in {INVENTORY} but no longer present or sealed")
    for unit, owner, symbol in sorted(uses - reviewed_uses):
        kind = "input-path unit" if owner in sealed_names else "unsealed unit"
        errors.append(f"{unit}: {symbol}: unreviewed reference to {kind} {owner}")
    for unit, owner, symbol in sorted(reviewed_uses - uses):
        errors.append(f"{unit}: {symbol}: stale inventory reference to {owner}")
    return errors


def write_inventory(root):
    errors, seals, uses = structure_report(root)
    lines = [
        "# Inventory for scripts/check_log_keys.py (record 0010, section 6).",
        "# seal <sha256> <unit>: a unit that may hold key data, as reviewed.",
        "# use <unit> <unit> <symbol>: a reviewed reference into an input path, or out of a",
        "# sealed unit into an unsealed one, that carries no key data.",
        "# Rewrite with --update-inventory only after reviewing the emission sites.",
    ]
    lines += [f"seal {value} {name}" for name, value in sorted(seals.items())]
    lines += [f"use {unit} {owner} {symbol}" for unit, owner, symbol in sorted(uses)]
    (root / INVENTORY).write_bytes(("\r\n".join(lines) + "\r\n").encode("ascii"))
    for error in errors:
        print(error, file=sys.stderr)


def check(root, platform, structure=True):
    # Only the planted fixture trees of the log argument rules, which hold
    # no collector, turn the structure off, and only by an explicit option.
    errors = check_structure(root) if structure else []
    for name in KEYBOARD_ARGS:
        if not (root / name).is_file():
            errors.append(f"{name}:1: missing keyboard source")
    paths = [(path, path.relative_to(root).as_posix())
             for path in sorted((root / "src").rglob("*"))
             if path.suffix in {".c", ".h"} and "test" not in path.relative_to(root).parts]
    if platform is not None:
        manifest = root / "src/include/platform-files.txt"
        for line in manifest.read_text(encoding="ascii").splitlines():
            name = line.split("#", 1)[0].strip()
            if name.endswith(".c"):
                paths.append((platform / name, name))
    for path, name in paths:
        reviewed = KEYBOARD_ARGS.get(name)
        allowed = None if reviewed is None else {tuple(TOKEN.findall(expr)) for expr in reviewed}
        try:
            errors.extend(check_file(path, name, allowed, name in INPUT_UNITS))
        except (OSError, UnicodeError) as error:
            errors.append(f"{name}:1: {error}")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--platform-dir", type=Path)
    parser.add_argument("--update-inventory", action="store_true",
                        help="rewrite the inventory after the emission sites are reviewed")
    parser.add_argument("--no-structure", action="store_true",
                        help="log argument rules only, for planted fixture trees")
    options = parser.parse_args()
    if options.update_inventory:
        write_inventory(options.root)
        return 0
    try:
        failures = check(options.root, options.platform_dir, not options.no_structure)
    except (OSError, UnicodeError) as error:
        failures = [str(error)]
    for failure in failures:
        print(failure, file=sys.stderr)
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
