# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the named scripts against the grammar in dev-mtouch.c."""
from pathlib import Path
import re
import sys

SCRIPT_FILE = Path(__file__).resolve().parent.parent / "qemu" / "gestures.txt"
MAX_COMMANDS = 512  # MT_MAXCMD in dev-mtouch.c
CONTACT_ID = (0, 127)
COORD = (0, 32767)
OFFSET = (-32767, 32767)
MILLISECONDS = (0, 2147483647)
STEPS = (1, 2147483647)

FIELDS = {
    "d": (CONTACT_ID, COORD, COORD),
    "u": (CONTACT_ID,),
    "p": ((0, 15), COORD, COORD),
    "s": (),
    "w": (MILLISECONDS,),
    "l": (CONTACT_ID, COORD, COORD, STEPS, MILLISECONDS),
    "z": (CONTACT_ID, CONTACT_ID, OFFSET, STEPS, MILLISECONDS),
    "m": (CONTACT_ID, CONTACT_ID, OFFSET, OFFSET, STEPS, MILLISECONDS),
}

# Use decimal without leading zeroes because the device's strtol uses base 0.
INTEGER = re.compile(r"-?(?:0|[1-9][0-9]*)")
NAME = re.compile(r"[a-z][a-z0-9]*(?:-[a-z0-9]+)*")


def check_script(script):
    commands = script.split(";")
    if len(commands) > MAX_COMMANDS:
        raise ValueError("more than %d commands" % MAX_COMMANDS)
    for command in commands:
        fields = [field for field in command.split(" ") if field]
        if not fields or fields[0] not in FIELDS:
            raise ValueError("unknown or empty command %r" % command)
        op, args = fields[0], fields[1:]
        limits = FIELDS[op]
        if len(args) != len(limits):
            raise ValueError("%s expects %d arguments, got %d" % (op, len(limits), len(args)))
        for arg, (low, high) in zip(args, limits):
            if not INTEGER.fullmatch(arg) or not low <= int(arg) <= high:
                raise ValueError("%s argument %r must be decimal in %d..%d" % (op, arg, low, high))


def count_scripts(path):
    names = set()
    for line_number, line in enumerate(path.read_text(encoding="ascii").split("\n"), 1):
        if not line.strip() or line.startswith("#"):
            continue
        try:
            name, tab, script = line.partition("\t")
            if not tab or "\t" in script or not NAME.fullmatch(name):
                raise ValueError("expected name<TAB>script")
            if name in names:
                raise ValueError("duplicate name %r" % name)
            check_script(script)
            names.add(name)
        except ValueError as error:
            raise ValueError("%s:%d: %s" % (path, line_number, error)) from error
    if not names:
        raise ValueError("%s: no named scripts" % path)
    return len(names)


if __name__ == "__main__":
    try:
        print("gestures: %d scripts passed" % count_scripts(SCRIPT_FILE))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
