#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Host test of RDCUPAD.VXD's logic (record 0037, section 5), then each
planted fault, which must build and fail the test. Needs Open Watcom (WATCOM)."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
PAD = HERE.parent
ROOT = PAD.parents[2]
WDM = ROOT / "src/wdm/pad"
WATCOM = Path(os.environ.get("WATCOM") or ROOT / "tools/watcom")
NASM = Path(os.environ.get("NASM") or ROOT / "tools/nasm")

FAULTS = (
    ("#define PAD95_RAW(v)     (((XU32)(v) * 656UL) >> 16)", "#define PAD95_RAW(v)     ((XU32)(v))"),
    ("br->Version != XP_BR_VERSION", "0"),
    ("br->Size != sizeof(XP_BRIDGE) ||", ""),
    ("pads.Pad[i].Present = br->Pad[i].Present;", "if (br->Pad[i].Present) pads.Pad[i].Present = 1;"),
    ("            slot++;", "            slot += 0;"),
    ("!(ids & (1UL << id))", "0"),
    ("slot >= XP_BR_SLOTS ||", "slot >= 3 ||"),
    ("pd->ButtonNumber = (XU32)i + 1;", "pd->ButtonNumber = (XU32)i;"),
    ("        pd->Buttons = 0;\n", ""),
    ("        ids &= ~(1UL << id);", "        ;"),
    ("pd->Axis[0] = axis[pd->Other];", "pd->Axis[0] = axis[0];"),
    ("    to->Pov = from->Pov;", "    to->Pov = 0;"),
    ("for (i = 0; i < 6; i++)\n            pd->Axis[i]", "for (i = 0; i < 4; i++)\n            pd->Axis[i]"),
    ("    ids = 0;\n#ifdef", "#ifdef"),
    ("        hidLost = 1;\n", ""),
    ("XpMerge(&merge, &pads, hidLost ? 0 : hid", "XpMerge(&merge, &pads, hid"),
    ("        hid[i].Serial = taken[i].Serial;\n", ""),
    ("    XpMerge(&merge, &pads, hidLost ? 0 : hid, Shown(), &table);\n}\n\nvoid", "    table = pads;\n}\n\nvoid"),
    ("return n && n < XP_BR_SLOTS ? n : XP_BR_SLOTS;", "return XP_BR_SLOTS;"),
)


def build_and_run(directory, sources):
    env = dict(os.environ, INCLUDE=f"{WATCOM / 'h'};{WATCOM / 'h/nt'}")
    env["PATH"] = f"{WATCOM / 'binnt64'};{WATCOM / 'binnt'};{env['PATH']}"
    for name, text in sources.items():
        (directory / name).write_bytes(text)
    command = [str(WATCOM / "binnt64/wcl386.exe"), "-q", "-bt=nt", "-l=nt", "-we", "-wx",
               f"-i={directory}", f"-i={PAD}", f"-i={WDM}", "-fe=t.exe", "pad95.c", "pad95t.c",
               str(WDM / "rdcupmrg.c")]
    built = subprocess.run(command, cwd=directory, env=env, capture_output=True, text=True)
    if built.returncode:
        return None, built.stdout + built.stderr
    ran = subprocess.run([str(directory / "t.exe")], cwd=directory, capture_output=True,
                         text=True, timeout=60)
    return ran.returncode, ran.stdout


def message_test(directory, asm):
    """The VxD's control procedure itself (pad95.asm) run here: the message of
    record 0037, section 8.4, hands ESI and EDX to Pad95HidTable and keeps
    the registers."""
    env = dict(os.environ, INCLUDE=f"{WATCOM / 'h'};{WATCOM / 'h/nt'}")
    env["PATH"] = f"{WATCOM / 'binnt64'};{WATCOM / 'binnt'};{env['PATH']}"
    # A program may not turn interrupts off: the cli of the message paths is left out.
    (directory / "pad95.asm").write_bytes(asm.replace(b"        cli\n", b"        nop\n"))
    steps = ([str(NASM / "nasm.exe"), "-f", "obj", "-o", "pad95a.obj", "pad95.asm"],
             [str(WATCOM / "binnt64/wcl386.exe"), "-q", "-bt=nt", "-l=nt", "-we", "-wx", "-ecc",
              f"-i={PAD}", f"-i={WDM}", "-fe=m.exe", str(HERE / "pad95m.c"), "pad95a.obj"])
    for command in steps:
        built = subprocess.run(command, cwd=directory, env=env, capture_output=True, text=True)
        if built.returncode:
            return None, built.stdout + built.stderr
    ran = subprocess.run([str(directory / "m.exe")], cwd=directory, capture_output=True, text=True,
                         timeout=60)
    return ran.returncode, ran.stdout


# Planted faults of the message's path in pad95.asm.
MESSAGE_FAULTS = (
    ("je HidMessage", "je TableMessage"),
    ("        push edx\n        push esi\n", "        push esi\n        push edx\n"),
    ("%define PAD95_HIDMSG            70000838h", "%define PAD95_HIDMSG            70000839h"),
    ("        popad\n        clc\n        ret\n\n; int __stdcall (int type", "        popad\n        xor eax, eax\n        clc\n        ret\n\n; int __stdcall (int type"),
    ("        popad\n        clc\n        ret\n\n; int __stdcall (int type", "        popad\n        xor ecx, ecx\n        clc\n        ret\n\n; int __stdcall (int type"),
)


def main():
    code = (PAD / "pad95.c").read_text().encode()
    header = (PAD / "pad95.h").read_text().encode()
    test = (HERE / "pad95t.c").read_bytes()
    vectors = (WDM / "test/host/hidpadv.h").read_bytes()
    message = "70000837"
    if (f"XP_95_MSG 0x{message}UL" not in (WDM / "rdcupv95.h").read_text()
            or f"{message}h" not in (PAD / "pad95.asm").read_text()):
        print("FAIL: the message number differs between rdcupv95.h and pad95.asm")
        return 1
    with tempfile.TemporaryDirectory(prefix="pad95-") as temporary:
        base = Path(temporary)

        def one(index, code, header):
            directory = base / str(index)
            directory.mkdir()
            return build_and_run(directory, {"pad95.c": code, "pad95.h": header, "pad95t.c": test,
                                             "hidpadv.h": vectors})

        status, out = one(0, code, header)
        print(out.strip())
        if status != 0:
            return 1
        asm = (PAD / "pad95.asm").read_bytes().replace(b"\r\n", b"\n")
        for index, (old, new) in enumerate((("", ""),) + MESSAGE_FAULTS):
            if old and asm.count(old.encode()) != 1:
                print(f"FAIL: message fault {index} does not apply once")
                return 1
            directory = base / f"m{index}"
            directory.mkdir()
            status, out = message_test(directory, asm.replace(old.encode(), new.encode()) if old else asm)
            if not old:
                print(out.strip())
            if (status != 0 if not old else status != 1 or "FAIL line" not in out):
                print(f"FAIL: message test {index} ({old!r}), status {status}")
                print(out)
                return 1
        print(f"message: {len(MESSAGE_FAULTS)} of {len(MESSAGE_FAULTS)} planted faults caught")
        caught = 0
        for index, (old, new) in enumerate(FAULTS, 1):
            in_header = old.encode() in header
            text = header if in_header else code
            if text.count(old.encode()) != 1:
                print(f"FAIL: planted fault {index} does not apply once")
                return 1
            changed = text.replace(old.encode(), new.encode())
            status, out = one(index, code if in_header else changed, changed if in_header else header)
            # A crash is no catch: an assertion must have failed.
            if status != 1 or "FAIL line" not in out:
                print(f"FAIL: planted fault {index} ({old!r}) is not caught by a check, status {status}")
                print(out)
                return 1
            caught += 1
    print(f"pad95test: {caught} of {len(FAULTS)} planted faults caught")
    return 0


if __name__ == "__main__":
    sys.exit(main())
