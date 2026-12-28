# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile the Status fixture against the production code and altered copies."""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
VXD = ROOT / "src/vxd"
CORE = ROOT / "src/core/status"
MUTANTS = (
    ("int available = !hid_snap_closed;", "int available = 0;",
     "missing cap without rows"),
    ("if (hid_snap_closed)", "if (hid_snap_closed < 0)", "stale endpoint accepted"),
    ("rdch_st_init(&hid_status, RDCH_ST_F_CAPTURE_ABI)", "rdch_st_init(&hid_status, 0)",
     "missing empty Status reply or its capture flag"),
    ("capacity < RDCH_ST_HEADER_SIZE", "capacity + 1 < RDCH_ST_HEADER_SIZE",
     "subheader buffer accepted"),
    ("block[8] |= RDCH_ST_F_OVERFLOW;", "block[8] |= 0;", "missing short-buffer overflow flag"),
    ("if (kind == RDCH_ST_KIND_REFUSAL || !(s->kinds & (1U << kind))) continue;",
     "if (kind == RDCH_ST_KIND_REFUSAL || !(s->kinds & (1U << kind)) ||"
     " kind == RDCH_ST_KIND_PEN) continue;",
     "missing owned collection"),
    ("if (slot->kinds) slot->kinds |= HID_STATUS_STICK;", "(void)slot;",
     "stick missing beside its pad"),
    ("if (slot->kinds) slot->kinds |= HID_STATUS_STICK;", "slot->kinds |= HID_STATUS_STICK;",
     "stick without its pad"),
    ("hid_status_start(function == HID_PS2_DIAG ? 0 : 1, HID_STATUS_STICK);",
     "hid_status_start(function == HID_PS2_DIAG ? 0 : 1, HID_STATUS_PAD);",
     "stick reported as pad"),
    ("hid_status_slots[function == HID_PS2_DIAG ? 0 : 1].kinds = 0;",
     "hid_status_slots[function == HID_PS2_DIAG ? 0 : 1].kinds &= HID_STATUS_STICK;",
     "stick row kept after stop"),
    ("now - s->stick_ms < HID_STATUS_STICK_MS ||", "now - s->stick_ms <= HID_STATUS_STICK_MS ||",
     "stick active window"),
    ("s->stick_ms - now < HID_STATUS_STICK_AHEAD_MS);", "0);", "stick frame newer than the read"),
    ("(fresh ? RDCH_ST_S_TOUCHING : 0)", "RDCH_ST_S_TOUCHING", "stick touching without motion"),
    ("            s->stick_seen = 0;", "            (void)0;", "stick revived by a wrapped clock"),
    ("    slot->stick_seen = 0;\n", "", "stick kept its stamp over a restart"),
    ("slot->stick_ms = now;", "(void)now;", "stick motion not shown"),
    ("if (slot) hid_status_slots[slot - 1].kinds = 0;",
     "if (!slot) return;", "stale row after stop"),
    ("if (!++slot->generation) ++slot->generation;", "slot->generation = 1;",
     "generation reused on restart or replug"),
    ("int available = !hid_snap_closed;", "int available = hid_snap_closed >= 0;",
     "cap accepted after admission closed"),
    ("hid_status_slots[function == HID_PS2_DIAG ? 0 : 1].kinds = 0;",
     "(void)function;", "stale pad row after stop"),
    ("hid_status_start(HID_STATUS_SERIAL, HID_STATUS_SCREEN);",
     "(void)0;", "missing serial screen after start"),
    ("if (i == HID_STATUS_SERIAL && !sertouch_serving()) continue;", "(void)sertouch_serving();",
     "serial screen shown while not served"),
    ("if (copying)", "if (copying < 0)", "nested Status copy accepted"),
    # Reported by the bounds sanitizer: the activity table has no stick entry.
    ("            else\n                row->state |= s->activity[kind];\n",
     "            row->state |= s->activity[kind];\n", "index 5 out of bounds"),
)


def run(out):
    source = (VXD / "vxdstatus.inc").read_text(encoding="ascii")
    out.mkdir(parents=True, exist_ok=True)
    altered = out / "vxdstatus.inc"
    image = out / "tstatus"
    for before, after, failure in (("", "", ""), *MUTANTS):
        if before and source.count(before) != 1:
            raise SystemExit(f"Status mutation anchor changed: {before}")
        altered.write_text(source.replace(before, after) if before else source, encoding="ascii")
        subprocess.run(["gcc", "-std=c89", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=bounds", "-fno-sanitize-recover=bounds",
                        "-I" + str(out), "-I" + str(CORE), "-I" + str(ROOT / "src/include"),
                        str(VXD / "test/tstatus.c"), str(CORE / "rdchstat.c"),
                        str(ROOT / "src/core/diag/rdchdiag.c"), "-o", str(image)], check=True)
        result = subprocess.run([image], capture_output=True, text=True, check=False)
        if failure:
            if result.returncode != 1 or (
                    result.stdout.strip() != failure and failure not in result.stderr):
                raise SystemExit(f"Unexpected Status mutant result: {result.returncode} {result.stdout}{result.stderr}")
            print("Rejected Status alteration:", failure)
        elif result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        else:
            print(result.stdout, end="")


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve())
