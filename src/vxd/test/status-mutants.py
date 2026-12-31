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


LIVE_MUTANTS = (
    ("|| capacity < RDCH_LV_HEADER_SIZE)", ")", "live: buffer below the header"),
    ("    if (hid_snap_closed) {\n        irq_restore(f);\n        vmm_heap_free(w);",
     "    if (hid_snap_closed < 0) {\n        irq_restore(f);\n        vmm_heap_free(w);", "live: a closed driver"),
    ("int active = (st->state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE))",
     "int active = (st->state & RDCH_ST_S_TOUCHING)", "live: a pen in range is active"),
    ("else if (st->id == 2)", "else if (st->id == 99)", "live: PS/2 and SMBus rows by their modules"),
    ("else if (st->id == HID_STATUS_SERIAL + 1)", "else if (st->id == 99)", "live: the serial screen by its module"),
    ("if (st->state & RDCH_ST_S_CALIBRATING)", "if (0)", "live: a calibration has the screen"),
    ("RDCH_LV_MAX_ROWS + 1 - n, now)", "RDCH_LV_MAX_ROWS - n, now)", "live: more devices than rows"),
    ("(state & RDCH_ST_S_CALIBRATING) ? ERROR_BUSY : ", "", "reload: a calibration keeps its lease"),
    (" || smbtp_stick_held()", "", "reload: the stick's button is held"),
    ("(ptp_settings_wait() || ps2tp_edge_held())", "ps2tp_edge_held()", "reload: a drag is locked"),
    ("    f = irq_save();\n    busy = 0;", "    f = irq_save();", "reload: one after the other"),
    ("(ptp_settings_wait() || ps2tp_edge_held())", "ptp_settings_wait()", "reload: a finger scrolls at the edge"),
    ("(r.took & RDCH_RL_G_PAD) && ", "", "reload: another setting is in force"),
    ("    irq_restore(f);\n    used =", "    used =", "live: no device"),
)


RELOAD_MUTANTS = (
    ("        if (!now) {", "        if (!now && !key) {", "reload: each setting in force or named"),
    ("            rdch_reload_wait(r, set->name, 0, RDCH_RL_WAIT_RESTART);\n", "", "reload: each setting in force or named"),
    ("        hid_set_value[i] = v;\n        ++r->changed;", "        ++r->changed;", "reload: a waiting setting stays named"),
    ("    if (touch) hi2c_touch_reload();", "    ;", "reload: the touch settings"),
    (" || !hi2c_pointers());", " || 1);", "reload: TouchEnable with an I2C device"),
    ("    ptp_cfg = cfg;\n", "", "reload: pad, stick and level"),
    ("noscroll || !v ? 2 : 1", "!v ? 2 : 1", "reload: the switch in Options wins"),
    (" || serving < 0) {", ") {", "reload: the serial port cannot be read"),
    ("    if (hid_reg_broken || ", "    if (", "reload: one value cannot be read"),
    ("        vmm_reg_close(key);\n        return ERROR_BUSY;", "        return ERROR_BUSY;", "reload: keys and locks given back"),
)


def reload(out):
    """vxdreload.inc over a registry of its own."""
    source = (VXD / "vxdreload.inc").read_text(encoding="ascii")
    folder = out / "reload"
    folder.mkdir(parents=True, exist_ok=True)
    image = folder / "tvxdreload"
    for before, after, failure in (("", "", ""), *RELOAD_MUTANTS):
        if before and source.count(before) != 1:
            raise SystemExit(f"Reload mutation anchor changed: {before}")
        (folder / "vxdreload.inc").write_text(source.replace(before, after) if before else source, encoding="ascii")
        subprocess.run(["gcc", "-std=c89", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                        "-fno-sanitize-recover=all", "-Wno-unused-but-set-variable", "-Wno-unused-function",
                        "-I" + str(folder), "-I" + str(CORE), "-I" + str(ROOT / "src/include"), "-I" + str(VXD),
                        str(VXD / "test/tvxdreload.c"), str(CORE / "rdchreload.c"), "-o", str(image)], check=True)
        result = subprocess.run([image], capture_output=True, text=True, check=False)
        if failure:
            if result.returncode != 1 or result.stdout.strip() != failure:
                raise SystemExit(f"Unexpected Reload mutant result: {result.returncode} {result.stdout}{result.stderr}")
            print("Rejected Reload alteration:", failure)
        elif result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        else:
            print(result.stdout, end="")


def live(out):
    """vxdlive.inc over the real vxdstatus.inc."""
    source = (VXD / "vxdlive.inc").read_text(encoding="ascii")
    folder = out / "live"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "vxdstatus.inc").write_text((VXD / "vxdstatus.inc").read_text(encoding="ascii"), encoding="ascii")
    image = folder / "tvxdlive"
    for before, after, failure in (("", "", ""), *LIVE_MUTANTS):
        if before and source.count(before) != 1:
            raise SystemExit(f"Live mutation anchor changed: {before}")
        (folder / "vxdlive.inc").write_text(source.replace(before, after) if before else source, encoding="ascii")
        subprocess.run(["gcc", "-std=c89", "-Wall", "-Wextra", "-Werror", "-Wno-overlength-strings",
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-I" + str(folder), "-I" + str(CORE), "-I" + str(ROOT / "src/include"),
                        str(VXD / "test/tvxdlive.c"), str(CORE / "rdchstat.c"), str(CORE / "rdchlive.c"), str(CORE / "rdchreload.c"),
                        str(ROOT / "src/core/diag/rdchdiag.c"), "-o", str(image)], check=True)
        result = subprocess.run([image], capture_output=True, text=True, check=False)
        if failure:
            if result.returncode != 1 or result.stdout.strip() != failure:
                raise SystemExit(f"Unexpected Live mutant result: {result.returncode} {result.stdout}{result.stderr}")
            print("Rejected Live alteration:", failure)
        elif result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        else:
            print(result.stdout, end="")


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
    live(Path(sys.argv[1]).resolve())
    reload(Path(sys.argv[1]).resolve())
