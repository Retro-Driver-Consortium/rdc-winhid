# SPDX-License-Identifier: GPL-2.0-or-later
"""Check RDCHID's linked objects and keep keyboard format arguments out."""

import argparse
import re
import runpy
import sys
from pathlib import Path


def omf_index(data, offset):
    first = data[offset]
    if first & 0x80:
        return ((first & 0x7f) << 8) | data[offset + 1], offset + 2
    return first, offset + 1


def externals(path):
    data = path.read_bytes()
    offset = 0
    while offset < len(data):
        kind = data[offset]
        size = int.from_bytes(data[offset + 1:offset + 3], "little")
        end = offset + 3 + size
        if size < 1 or end > len(data):
            raise ValueError(f"{path}: invalid OMF record")
        if kind == 0x8c:  # EXTDEF: counted symbol name and type index
            pos = offset + 3
            while pos < end - 1:
                length = data[pos]
                yield data[pos + 1:pos + 1 + length]
                _, pos = omf_index(data, pos + 1 + length)
            if pos != end - 1:
                raise ValueError(f"{path}: invalid OMF EXTDEF")
        offset = end


def publics(path):
    data = path.read_bytes()
    offset = 0
    while offset < len(data):
        kind = data[offset]
        size = int.from_bytes(data[offset + 1:offset + 3], "little")
        end = offset + 3 + size
        if size < 1 or end > len(data):
            raise ValueError(f"{path}: invalid OMF record")
        if kind in (0x90, 0x91):  # PUBDEF: group, segment, [frame], then names
            _, pos = omf_index(data, offset + 3)
            segment, pos = omf_index(data, pos)
            if segment == 0:
                pos += 2
            while pos < end - 1:
                length = data[pos]
                yield data[pos + 1:pos + 1 + length]
                pos += 1 + length + (4 if kind == 0x91 else 2)
                _, pos = omf_index(data, pos)
        offset = end


def symbol(name):
    return name.decode("ascii").strip("_").split("@", 1)[0]


def check_collector_objects(directory, collector, inputs):
    """The linked call graph: collector objects import only each other and
    compiler helpers, and input-path objects import no collector symbol."""
    root = Path(__file__).resolve().parents[3]
    early, codec = SOURCE_AUDIT["collector_symbols"](SOURCE_AUDIT["unit_sources"](root))
    names = early | codec
    defined = set()
    for name in collector:
        defined.update(symbol(s) for s in publics(directory / name))
    errors = []
    for name in collector:
        for raw in externals(directory / name):
            # Open Watcom names its arithmetic and run-time helpers with two underscores.
            if symbol(raw) not in defined and not raw.startswith(b"__"):
                errors.append(f"{name}: imports {symbol(raw)} outside the collector")
    for name in inputs:
        for imported in map(symbol, externals(directory / name)):
            if imported in names:
                errors.append(f"{name}: input-path object imports {imported}")
    if errors:
        raise ValueError("\n".join(errors))
    print(f"Collector objects closed ({len(collector)}); input-path objects import no collector symbol ({len(inputs)})")


def check_objects(link):
    objects = re.findall(r"^file\s+(\S+\.obj)\s*$", link.read_text(), re.M | re.I)
    if not objects:
        raise ValueError("RDCHID link response has no objects")
    callers = set()
    for name in objects:
        if name.lower() == "winlib.obj":  # Its own allocator messages.
            continue
        imports = externals(link.parent / name)
        if any(symbol.strip(b"_").lower() == b"kprintf" for symbol in imports):
            callers.add(name.lower())
    if callers:
        raise ValueError("RDCHID kprintf external in: " + ", ".join(sorted(callers)))
    print("RDCHID log check: no object outside winlib.obj imports kprintf")


# Preserve token group boundaries but ignore punctuation within string literals.
C_TOKEN = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|'
                     r"'(?:\\.|[^'\\])*'|[A-Za-z_]\w*|[^\s]", re.S)
WRAPPERS = {"HID_LOG", "HID_LOG_DEBUG", "HID_LOG_DEBUG2"}
C_LOG = WRAPPERS | {"DBG", "DBG2", "kprintf", "ksnprintf", "hid_log_emit",
                    "hid_diag_query", "hid_diag_controller", "hid_diag_report"}


QUIET_SINKS = C_LOG | {"hid_diag_record", "hid_diag_refuse", "hid_diag_publish",
                       "rdch_record_refusal", "rdch_evidence_add", "rdch_log_capture",
                       "plat_putc", "vmm_reg_set", "WriteFile"}

EARLY_SINKS = {"rdch_early_record", "rdch_store_refusal", "rdch_clear_refusal",
               "rdch_early_event", "rdch_early_refuse", "rdch_early_publish",
               "rdch_early_started", "rdch_early_fallback", "rdch_ring_append",
               "rdch_refusal_write", "rdch_evidence_write", "rdch_snapshot_write"}


def group(tokens, index):
    opening = tokens[index]
    closing = {"(": ")", "{": "}"}[opening]
    depth = 1
    for i in range(index + 1, len(tokens)):
        if tokens[i] == opening:
            depth += 1
        elif tokens[i] == closing:
            depth -= 1
            if not depth:
                return i
    raise ValueError(f"Unclosed {opening} in keyboard log scan")


def check_calls(tokens, source, aux_controller=(), quiet=False):
    for i, token in enumerate(tokens[:-1]):
        if token in EARLY_SINKS or (quiet and token in QUIET_SINKS):
            raise ValueError(f"{source}: {token} in keyboard path can disclose activity")
        if token not in C_LOG or tokens[i + 1] != "(":
            continue
        args = tokens[i + 2:group(tokens, i + 1)]
        if token == "hid_diag_controller" and any(
                start <= i < end and args == allowed for start, end, allowed in aux_controller):
            continue
        # Keyboard paths currently need only fixed messages. Requiring a
        # literal and zero substitutions also catches renamed key variables.
        if token in WRAPPERS and len(args) > 4 and args[1:4] == [",", "(", "HID_LOG_BUFFER"]:
            args = args[4:-1]
        if token not in (WRAPPERS | {"DBG", "DBG2", "kprintf"}) or not args or any(
                not arg.startswith('"') for arg in args):
            raise ValueError(f"{source}: {token} in keyboard path must use literal text only")


def c_tokens(path):
    return [t for t in C_TOKEN.findall(path.read_text()) if not t.startswith(("/*", "//"))]


def function_body(tokens, function, source):
    for i, token in enumerate(tokens[:-1]):
        if token == function and tokens[i + 1] == "(":
            start = group(tokens, i + 1) + 1
            if tokens[start] == "{":
                return start + 1, group(tokens, start)
    raise ValueError(f"{source}: keyboard path {function} is missing")


SOURCE_AUDIT = runpy.run_path(str(Path(__file__).resolve().parents[3] /
                                  "scripts/check_log_keys.py"))


def check_keyboard(root):
    kbc = root / "src/core/ps2/dos9x/kbc.c"
    tokens = c_tokens(kbc)
    # These calls capture controller status or an auxiliary-channel response.
    aux_controller = [
        (*function_body(tokens, function, kbc.name), C_TOKEN.findall(args))
        for function, args in (
            ("aux_send", "HID_PS2_DIAG, 2, r < 0 ? RDCH_UNKNOWN : (u32)r"),
            ("kbc_begin", "HID_PS2_DIAG, 1, inb(KBC_STAT)"),
        )
    ]
    check_calls(tokens, kbc.name, aux_controller)
    host = root / "src/vxd/platvxd.c"
    tokens = c_tokens(host)
    for function in ("plat_key", "vxd_kbd_sink", "keys_ready", "retry_keys",
                     "vxd_keyretry", "vxd_event"):
        start, end = function_body(tokens, function, host.name)
        check_calls(tokens[start:end], function)
    asm = (root / "src/vxd/vxdent.asm").read_text()
    for entry in ("_vkd_force_keys", "_vkd_kbd_owner", "_thk_keyretry"):
        match = re.search(rf"^{entry}:(.*?)(?=^\w+:|\Z)", asm, re.M | re.S)
        if not match or re.search(r"\b_?(?:kprintf|ksnprintf|hid_log_emit)_?\b",
                                  re.sub(r";[^\n]*", "", match[1]), re.I):
            raise ValueError(f"vxdent.asm: invalid keyboard log path {entry}")
    errors = SOURCE_AUDIT["check_structure"](root)
    if errors:
        raise ValueError("\n".join(errors))
    print("RDCHID keyboard log check: keyboard paths have no format arguments")


NT_LOG = {"UsbLog", "UsbFormat", "DbgPrint", "DbgPrintEx", "KdPrint", "KdPrintEx",
          "RdcLog", "RdcDiagLog", "DbgPrintExWithPrefix"}


def check_nt_keyboard(path):
    tokens = c_tokens(path)
    for function in ("Deliver", "KbdInput", "PortCtrl", "NtInputPortPinch", "NtInputPortKbd"):
        start, end = function_body(tokens, function, path.name)
        check_nt_calls(tokens[start:end], path.name)
    # The unit is sealed: its emission sites are as reviewed (record 0010, section 6).
    root = Path(__file__).resolve().parents[3]
    seals, _ = SOURCE_AUDIT["read_inventory"](root)
    name = "src/nt/ntinput.c"
    if not seals or seals.get(name) != SOURCE_AUDIT["digest"](path.read_text(encoding="ascii")):
        raise ValueError(f"{path.name}: changed since its emission sites were reviewed ({name})")


def check_nt_calls(tokens, source):
    for i, token in enumerate(tokens[:-1]):
        if token not in NT_LOG or tokens[i + 1] != "(":
            continue
        args = tokens[i + 2:group(tokens, i + 1)]
        # Packet paths need only fixed messages, even if a key variable is renamed.
        if token == "UsbLog" and len(args) == 3 and args[1] == "," and args[2].startswith('"'):
            if re.fullmatch(r"(?:LOG_[A-Z0-9_]+|[0-9]+)", args[0]):
                continue
        if token == "DbgPrint" and len(args) == 1 and args[0].startswith('"'):
            continue
        raise ValueError(f"{source}: {token} in keyboard path must use literal text only")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("objects", "keyboard", "nt-keyboard", "collector-objects"))
    parser.add_argument("path", type=Path)
    parser.add_argument("--collector", nargs="*", default=())
    parser.add_argument("--inputs", nargs="*", default=())
    options = parser.parse_args()
    try:
        if options.mode == "collector-objects":
            check_collector_objects(options.path, options.collector, options.inputs)
        elif options.mode == "objects":
            check_objects(options.path)
        elif options.mode == "nt-keyboard":
            check_nt_keyboard(options.path)
        else:
            check_keyboard(options.path)
    except (OSError, ValueError, IndexError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
