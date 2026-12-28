# SPDX-License-Identifier: GPL-2.0-or-later
"""Write an altered copy of the I2C client for the Status fallback fixture."""
import sys
from pathlib import Path

MUTANTS = {
    # The fallen-back screen and pen keep their Status rows.
    "fallback-keeps-rows": ("    hid_status_i2c_stop(d->status_slot);\n    d->status_slot = 0;\n", ""),
    # The fallen-back device keeps a slot that another device may reuse.
    "fallback-keeps-slot": ("    d->status_slot = 0;\n    irq_restore(f);\n#endif\n    touch_drop(d);",
                            "    irq_restore(f);\n#endif\n    touch_drop(d);"),
}


def main():
    name, source, target = sys.argv[1:]
    before, after = MUTANTS[name]
    text = Path(source).read_text(encoding="ascii")
    if text.count(before) != 1:
        raise SystemExit(f"Status mutation anchor changed: {name}")
    Path(target).write_text(text.replace(before, after), encoding="ascii")


if __name__ == "__main__":
    main()
