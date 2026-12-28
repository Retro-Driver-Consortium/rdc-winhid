# SPDX-License-Identifier: GPL-2.0-or-later
"""Generate both byte tables for record 0017, section 3.4."""

import argparse
import csv
from pathlib import Path

ROOT = Path(__file__).resolve().parent
COLUMNS = ["key", "set1", "holders", "event", "action", "result"]
EVENTS = {
    "PHYSICAL_MAKE": range(4),
    "PHYSICAL_BREAK": range(4),
    "I2C_MAKE": range(8),
    "I2C_BREAK": range(8),
    "I2C_RESET": range(4, 8),
}
ACTIONS = {"PASS": 0, "SUPPRESS_CLEAR_HOLDER": 8}


def read_table():
    with (ROOT / "kbdhold.tsv").open(encoding="ascii", newline="") as stream:
        reader = csv.DictReader((line for line in stream if not line.startswith("#")),
                                delimiter="\t")
        if reader.fieldnames != COLUMNS:
            raise ValueError("invalid columns")
        table = {}
        for row in reader:
            name = row["key"]
            code = bytes.fromhex(row["set1"])
            state = int(row["holders"])
            event = row["event"]
            result = int(row["result"])
            if (len(code) not in (1, 2) or len(code) == 2 and code[0] != 0xe0
                    or not 0 < code[-1] < 0x80 or not 0 <= result < 8):
                raise ValueError(f"invalid row for {name}")
            key_code, rules = table.setdefault(name, (code.rjust(2, b"\0"), {}))
            if key_code != code.rjust(2, b"\0") or (event, state) in rules:
                raise ValueError(f"inconsistent code or duplicate row for {name}")
            rules[event, state] = ACTIONS[row["action"]] | result

    expected = [(event, state) for event, states in EVENTS.items() for state in states]
    if len(table) != 11 or len({code for code, _ in table.values()}) != len(table):
        raise ValueError("expected eleven distinct key codes")
    for name, (code, rules) in table.items():
        if rules.keys() != set(expected):
            raise ValueError(f"missing or extra rows for {name}")
        yield name, [*code, *(rules[index] for index in expected)]


def render(table):
    constants = {"KBDHOLD_KEY_COUNT": len(table), "KBDHOLD_ROW_SIZE": len(table[0][1]),
                 "KBDHOLD_RESULT_MASK": 7, "KBDHOLD_SUPPRESS_BIT": 8,
                 "KBDHOLD_RULES": 2}
    offset = constants["KBDHOLD_RULES"]
    for event, states in EVENTS.items():
        constants["KBDHOLD_" + event] = offset
        offset += len(states)

    notice = "Generated from src/core/hid/kbdhold.tsv by gen_kbdhold.py."
    c = ["/* SPDX-License-Identifier: GPL-2.0-or-later */", f"/* {notice} */",
         "#ifndef KBDHOLD_TABLE_H", "#define KBDHOLD_TABLE_H", ""]
    asm = ["; SPDX-License-Identifier: GPL-2.0-or-later", f"; {notice}"]
    for name, value in constants.items():
        c.append(f"#define {name} {value}")
        asm.append(f"%define {name} {value}")
    c.extend(["", "static const unsigned char kbdhold_table"
                   "[KBDHOLD_KEY_COUNT][KBDHOLD_ROW_SIZE] = {"])
    asm.extend(["", "kbdhold_table:"])
    for name, values in table:
        prefix, scan, *rules = values
        code = f"0x{prefix:02X}, 0x{scan:02X}"
        data = ", ".join(str(value) for value in rules)
        c.extend([f"    {{ {code}, /* {name} */", f"      {data} }},"])
        asm.extend([f"    db {code} ; {name}", f"    db {data}"])
    c.extend(["};", "", "#endif"])
    return {"kbdhold_table.h": c, "kbdhold_table.inc": asm}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        table = list(read_table())
        for filename, lines in render(table).items():
            path = ROOT / filename
            data = ("\r\n".join(lines) + "\r\n").encode("ascii")
            if args.check:
                if path.read_bytes() != data:
                    parser.exit(1, f"{filename} differs from kbdhold.tsv\n")
            else:
                path.write_bytes(data)
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"kbdhold: {error}\n")
    print(f"{sum(len(row) - 2 for _, row in table)} rule rows")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
