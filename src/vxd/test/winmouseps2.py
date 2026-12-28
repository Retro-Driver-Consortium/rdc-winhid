# SPDX-License-Identifier: GPL-2.0-or-later
"""Model the Win16 PS/2 decision paths through the assembly's branches."""
import re
import subprocess
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[2]
SOURCE = (SRC / "dos/win/winmouse.asm").read_text(encoding="ascii")


def interrupt_sections(text):
    """A 9x program's POPF leaves interrupts off after CLI, so only
    INTS_OFF / INTS_BACK may save and restore them around a section."""
    macros = re.findall(r"^%macro INTS_(?:OFF|BACK) 0$.*?^%endmacro$", text, re.MULTILINE | re.DOTALL)
    assert len(macros) == 2 and "mov ax, 0900h" in macros[0] and "int 31h" in macros[0]
    assert re.search(r"^\s+sti$", macros[1], re.MULTILINE)
    assert re.search(r"^%%off:\s+popf\s+cli$", macros[1], re.MULTILINE)
    code = text
    for macro in macros:
        code = code.replace(macro, "")
    code = re.sub(r"[ \t]*;.*", "", code)
    assert not re.search(r"\bpushf\s+cli\b", code), "bare pushf/cli section"
    assert not re.search(r"\bpopf\b", code), "bare popf"


interrupt_sections(SOURCE)
assert len(re.findall(r"\bINTS_BACK$", SOURCE, re.MULTILINE)) == 12
for planted in (SOURCE.replace(" INTS_BACK\n", " popf\n", 1),
                SOURCE.replace(" INTS_OFF\n", " pushf\n        cli\n", 1)):
    assert planted != SOURCE
    try:
        interrupt_sections(planted)
    except AssertionError:
        continue
    raise SystemExit("interrupt section check missed a planted fault")
# The models run the sections without the interrupt flag.
MOUSE = re.sub(r"\bINTS_OFF$", "pushf\n        cli", SOURCE, flags=re.MULTILINE)
MOUSE = re.sub(r"\bINTS_BACK$", "popf", MOUSE, flags=re.MULTILINE)
DEFINES = (SRC / "include/hidid.inc").read_text(encoding="ascii")


def emit_entries():
    """Assemble the production entry bodies using the flat host ABI."""
    bodies = []
    for start, stop in (("Disable", "; int FAR PASCAL MouseGetIntVect"),
                        ("bios_ps2_enable", "; called by the BIOS IRQ 12 handler"),
                        ("MouseCallback", "; Real and standard mode read the mailbox after the resident timer handler."),
                        ("Irq12", "\nIrq12Direct:"),
                        ("BiosCallback", "; Scan the DOS multiplex id range")):
        begin = MOUSE.index("\n" + start + ":")
        bodies.append(MOUSE[begin:MOUSE.index(stop, begin)])
    begin = MOUSE.index("\nEnable:")
    done = MOUSE.index("\n.done:", MOUSE.index("\n.nombox:", begin))
    enable = (MOUSE[begin:MOUSE.index("\n        call chk_win4", begin)] +
              MOUSE[done:MOUSE.index("\n; INT 15h", done)])
    enable = enable.replace("[bp+6]", "[ebp+8]").replace("[bp+8]", "[ebp+10]")
    enable = enable.replace("retf 4", "ret 4")
    begin = MOUSE.index("\ndeliver:")
    delivery = MOUSE[begin:MOUSE.index('%include "mouseevents.inc"', begin)]
    delivery = delivery.replace("deliver_pointer:", "fixture_deliver_pointer:")
    # The drain saves FLAGS alongside word arguments, even on the flat stack.
    begin = delivery.index("\ndrain_pending:")
    end = delivery.index("\nsend_pending:", begin)
    drain = delivery[begin:end].replace("pushf", "pushfw").replace("popf", "popfw")
    delivery = delivery[:begin] + drain + delivery[end:]
    delivery = (delivery.replace("[bp-", "[ebp-").replace("sub sp,", "sub esp,")
                .replace("mov sp, bp", "mov esp, ebp"))
    begin = MOUSE.index("\nadd_clamp:")
    calls = MOUSE[begin:MOUSE.index("; called by PLAT.386", begin)]
    calls = calls.replace("call far [postmsg]", "call fixture_post_message")
    calls = calls.replace("call far [keybd_ev]", "call fixture_key_event")
    entries = "".join(bodies) + enable + delivery + calls
    entries = entries.replace("        cli\n", "").replace("        sti\n", "")
    entries = re.sub(r"^        mov ax, DGROUP\n        mov ds, ax\n", "", entries,
                     flags=re.MULTILINE)
    entries = re.sub(r"\b(retf|iret)\b", "ret", entries)
    entries = entries.replace("call far [old74]", "call fixture_bios")
    entries = entries.replace("call far [vxd_entry]", "call fixture_unregister")
    entries = entries.replace("call far [vmd_entry]", "call fixture_bad_call")
    entries = entries.replace("mov bx, BiosCallback", "mov bx, 1")
    # Model the BIOS, DOS and DPMI services while retaining the route and vector checks.
    entries = entries.replace("call far GetWinFlags", "call fixture_win_flags")
    for vector in (11, 21, 31, 33, "2F"):
        entries = entries.replace(f"int {vector}h", f"call fixture_int{vector}")
    entries = entries.replace("[es:bx], 0CFh", "[fixture_opcode+ebx], 0CFh")
    entries = entries.replace("[es:di], 0CFh", "[fixture_opcode+edi], 0CFh")
    entries = entries.replace("mov di, dx", "movzx edi, dx")
    entries = entries.replace("mov di, rmregs", "mov edi, rmregs")
    entries = entries.replace("mov cx, 25", "mov ecx, 25")
    # BIOS passes words on a 16-bit far stack. The fixture passes dwords
    # on a flat near stack, with the same Y, X and status argument order.
    head, bios = entries.split("\nBiosCallback:", 1)
    bios = bios.replace("push bp", "push ebp").replace("pop bp", "pop ebp")
    bios = bios.replace("mov bp, sp", "mov ebp, esp")
    for old, new in (("0Ch", "16"), ("0Ah", "12"), ("08h", "8")):
        bios = bios.replace(f"[bp+{old}]", f"[ebp+{new}]")
    entries = head + "\nBiosCallback:" + bios
    for label in ("Enable", "deliver"):
        begin = entries.index("\n" + label + ":")
        end = entries.index("\n\n", begin)
        body = entries[begin:end]
        body = (body.replace("push bp", "push ebp").replace("pop bp", "pop ebp")
                .replace("mov bp, sp", "mov ebp, esp"))
        entries = entries[:begin] + body + entries[end:]
    # The raised/inline selection shares the flat delivery frame.
    entries = entries.replace("[bp-14]", "[ebp-14]")
    constants = re.findall(r"^(?:WM_PLAT|SF_|WO_|VK_).*? equ .*?$", MOUSE, re.MULTILINE)
    output = Path(sys.argv[2])
    output.with_name("twinevents-constants.inc").write_bytes(
        ("\r\n".join(constants) + "\r\n").encode("ascii"))
    output.write_bytes(entries.replace("\n", "\r\n").encode("ascii"))


if len(sys.argv) == 3 and sys.argv[1] == "--emit-entries":
    emit_entries()
    raise SystemExit(0)


def model(body, status, error=0, waiting=1, active=0, recovering=0):
    registers = {"ax": error, "bl": status, "byte [ps2_waiting]": waiting,
                 "byte [ps2vxd]": active, "byte [enabled]": 1,
                 "byte [ps2_recovering]": recovering}
    source = []
    labels = {}
    for line in body.splitlines():
        line = line.split(";")[0].strip()
        if not line or line.startswith("%"):
            continue
        if line.startswith(".") and ":" in line:
            label, line = line.split(":", 1)
            labels[label] = len(source)
        if line.strip():
            source.append(line.strip())
    pc = 0
    zero = False
    for _ in range(len(source) + 1):
        if pc == len(source):
            return "vxd" if registers["byte [ps2vxd]"] else "quiet"
        op, operands = source[pc].split(None, 1)
        pc += 1
        if op in ("jz", "je", "jnz", "jne", "jmp"):
            if op == "jmp" or zero == (op in ("jz", "je")):
                if operands in (".return", ".enh_done"):
                    return "vxd" if registers["byte [ps2vxd]"] else "quiet"
                pc = labels[operands]
        elif op == "call" and operands == "bios_ps2_enable":
            return "bios"
        else:
            left, right = operands.split(", ")
            if right in registers:
                value = registers[right]
            elif right.isdecimal():
                value = int(right)
            else:
                match = re.search(r"^" + re.escape(right) + r"\s+equ\s+(\w+)",
                                  DEFINES, re.MULTILINE)
                literal = match.group(1).lower()
                value = int(literal[:-1], 16) if literal.endswith("h") else int(literal)
            if op == "test":
                zero = not (registers[left] & value)
            elif op == "cmp":
                zero = registers[left] == value
            elif op == "mov":
                registers[left] = value
            else:
                raise AssertionError(op)
    raise AssertionError("PS/2 decision did not terminate")


sync = MOUSE[MOUSE.index("\n", MOUSE.index("        call far [vxd_entry]",
                          MOUSE.index("PS/2 state after registration"))):MOUSE.index(".enh_done:")]
ready = MOUSE.split(".ps2_ready:", 1)[1].split("%endif\n\n; timer", 1)[0]
cases = (
    ("synchronous", sync, 0x20, 0, "quiet"),
    ("synchronous error", sync, 0x20, 0xffff, "quiet"),
    ("READY", ready, 0x20, 0, "quiet"),
    ("synchronous old VxD", sync, 0, 0, "bios"),
    ("READY old VxD", ready, 0, 0, "bios"),
    ("synchronous driven", sync, 1, 0, "vxd"),
    ("READY driven", ready, 1, 0, "vxd"),
)
if len(sys.argv) >= 2:
    for name in ("plat-v86-present", "plat-v86-irq-busy", "winusb-v86-present"):
        error, status = map(int, subprocess.check_output(
            [sys.argv[1], name, "status"], text=True).split())
        cases += ((name, sync, status, error, "quiet"),)
if len(sys.argv) == 3:
    for name, route in (("plat-absent", "vxd"), ("plat-query-error", "quiet"),
                        ("plat-query-bad-sig", "quiet"), ("plat-input", "quiet"),
                        ("plat-client-free", "vxd"), ("plat-i2c-suffix", "vxd"),
                        ("plat-old-version", "quiet"), ("plat-pre-marker", "quiet"),
                        ("plat-query-absent", "quiet"), ("plat-invalid-word", "quiet"),
                        ("plat-unknown-bit", "vxd")):
        result = subprocess.run([sys.argv[2], name, "status"], capture_output=True, text=True)
        if result.returncode:
            cases += ((name, None, None, None, route, f"fixture exit {result.returncode}"),)
            continue
        error, status = map(int, result.stdout.split())
        cases += ((name, sync, status, error, route),)
route_lost = MOUSE.split(".route_lost:", 1)[1].split("%endif", 1)[0]
cases += (
    ("retired route", route_lost, 0, 0, "bios", 1),
    ("unrestored aux", route_lost, 0x20, 0, "quiet", 1),
    ("give-back completion", route_lost, 0, 0, "bios", 0, 1),
    ("duplicate retirement", route_lost, 0, 0, "quiet", 0),
)


def constant(name):
    """Resolve a packaged-build HOST_ name to its hidid.inc value."""
    match = re.search(r"^%define " + name + r" (\w+)", MOUSE, re.MULTILINE)
    name = match.group(1) if match else name
    literal = re.search(r"^" + name + r"\s+equ\s+(\w+)", DEFINES,
                        re.MULTILINE).group(1).lower()
    return int(literal[:-1], 16) if literal.endswith("h") else int(literal)


def registration_bx(win4):
    """BX at Enable's function 1 call in the packaged build."""
    start = MOUSE.index("mov bx, HOST_VXD_ID")
    body = MOUSE[start:MOUSE.index("call far [vxd_entry]", start)]
    lines = [line.split(";")[0].strip() for line in body.splitlines()]
    lines = [line for line in lines if line and not line.startswith("%")]
    bx, zero, pc = None, False, 0
    while pc < len(lines):
        line = lines[pc]
        pc += 1
        if line == "cmp byte [win4], 1":
            zero = win4 == 1
        elif line == "jne .register":
            if not zero:
                pc = lines.index(".register:")
        elif line.startswith("mov bx, "):
            bx = constant(line[8:])
    return bx


if len(sys.argv) == 3:
    # Function 1 on the static image with the arguments Enable passes.
    # Record 0010 slice 4: the 3.x branch makes no static opt-in, so the
    # static image refuses it and function 4 selects the BIOS route.
    for name, win4, pending in (("Windows 3.x Enable", 0, False),
                                ("Windows 95 Enable", 1, True)):
        bx = registration_bx(win4)
        ax, error, status = map(int, subprocess.check_output(
            [sys.argv[2], "win16-register", str(bx)], text=True).split())
        if pending:
            result = "pending" if ax == constant("HID_PM_MOUSE_PENDING") else "refused"
            expected = "pending"
        else:
            result = "refused" if ax == 0xFFFF else "pending"
            if result == "refused":
                result = model(sync, status, error)
            expected = "bios"
        cases += ((f"{name} static registration", None, None, None, expected, result),)
failures = 0
for name, body, status, error, expected, *state in cases:
    if body is None:
        result = state[0]
        verdict = "PASS" if result == expected else "FAIL"
        failures += result != expected
        print(f"{verdict}: Win16 PS/2 {name} chooses {result} (expected {expected})")
        continue
    result = model(body, status, error, active=state[0] if state else 0,
                   recovering=state[1] if len(state) > 1 else 0)
    verdict = "PASS" if result == expected else "FAIL"
    failures += result != expected
    print(f"{verdict}: Win16 PS/2 {name} chooses {result} (expected {expected})")
raise SystemExit(bool(failures))
