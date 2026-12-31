# SPDX-License-Identifier: GPL-2.0-only
"""Build and run dos9x/test/tptpset.c (the built-in pad's settings on 9x), then the same
over a copy of the sources with one fault planted each time: every copy must fail."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[4]
PTP = "src/core/engine/dos9x/ptp.c"
TP = "src/core/ps2/dos9x/ps2tp.c"
SOURCES = ("ps2", "synaptics", "elan", "alps", "alps_v3", "alps_v7", "mouse", "alps_v1", "alps_v4", "alps_v6",
           "alps_v8", "synold", "elan_v1", "focaltech", "cypress", "sentelic", "lifebook", "byd", "vmmouse",
           "ps2opt", "tpoint")
FAULTS = (
    ("tap setting ignored", PTP, "still = p->cfg.tap && now", "still = now"),
    ("tap time ignored", PTP, "now - p->t_down < p->cfg.tap_ms", "now - p->t_down < 300"),
    ("drag wait ignored", PTP, "? p->cfg.drag_ms : CLICK_MS", "? 300 : CLICK_MS"),
    ("tap and drag not switched off", PTP, "p->maxn < 2 && p->cfg.tapdrag) {", "p->maxn < 2) {"),
    ("click left down under the next touch", PTP, "if (p->tapup && p->tapbtn == 1) {",
     "if (p->tapup && p->tapbtn == 1 && p->cfg.tapdrag) {"),
    ("two-finger left click starts a drag", PTP, "n == 1 && p->maxn < 2 &&", "n == 1 &&"),
    ("Pad Type ignored", PTP, "bits(d, (u32)n, &p->padtype) == 2", "0"),
    ("tap and drag off still waits", PTP, "p->maxn == 1 && p->cfg.tapdrag ?", "p->maxn == 1 ?"),
    ("natural not reversed sideways", PTP, "dw = -dw;", ""),
    ("scroll off ignored", PTP, "return p->cfg.scroll ? 2 : 0;", "return 2;"),
    ("scroll speed ignored sideways", PTP, "p->xrange, p->cfg.scroll_speed", "p->xrange, 100"),
    ("pointer speed ignored", PTP, "scaled(dx, p->rx, p->xrange, p->cfg.speed,", "scaled(dx, p->rx, p->xrange, 100,"),
    ("speed put into the pad's own arithmetic", PTP, "p->rx += bx * p->kx;", "p->rx += bx * p->kx * p->cfg.speed / 100;"),
    ("a fast finger overflows", PTP, "if (x > r / 4 || y > r / 4) return 33;", ""),
    ("swipe off ignored", PTP, "n >= 3 && p->cfg.swipe", "n >= 3"),
    ("no corner", PTP, "p->btnheld = right && p->cfg.corner_right ? 2 : 1;", "p->btnheld = 1;"),
    ("corner off ignored", PTP, "right && p->cfg.corner_right ? 2 : 1", "right ? 2 : 1"),
    ("two-finger press off ignored", PTP, "up >= 2 && p->cfg.two_right", "up >= 2"),
    ("two-finger tap off ignored", PTP, "p->maxn == 2 && p->cfg.two_right", "p->maxn == 2"),
    ("two-finger left click waits for a drag", PTP, "p->maxn == 1 && p->cfg.tapdrag ?", "p->tapbtn == 1 && p->cfg.tapdrag ?"),
    ("corner overflows", PTP, "(p->yrange / 100 * 18 + p->yrange % 100 * 18 / 100)", "p->yrange * 18 / 100"),
    ("button area on every pad", PTP, "if (!has_area(p)) return", "if (p->realbtn) return"),
    ("late second finger keeps the drag", PTP, "if (!p->dragmoved) p->dragging = 0;", "if (0) p->dragging = 0;"),
    ("a moved drag dropped", PTP, "if (!p->dragmoved) p->dragging", "if (1) p->dragging"),
    ("a drag out and back counts as still", PTP, "if (!p->dragmoved) p->dragging", "if (!p->tdx && !p->tdy) p->dragging"),
    ("a second click after a moved drag", PTP, "else p->clicked = 1;\n        }", "else ;\n        }"),
    ("low finger on a pad with buttons", PTP, "!has_area(p) || !in_buttons(p, &c[i])", "!in_buttons(p, &c[i])"),
    ("another collection's Pad Type", PTP, "u == 0x000D0059UL && tpdepth >= 0 &&", "u == 0x000D0059UL &&"),
    ("report ID not popped", PTP, "rcount = s[8]; id = (u8)s[9];", "rcount = s[8];"),
    ("any Pad Type length", PTP, "|| p->typebits <= 0 || p->typebits > 8 * 70) return 0;", ") return 0;"),
    ("corner from zero", PTP, "c->y - p->ymin >=", "c->y >="),
    ("corner for separate buttons", PTP, "if (p->realbtn) {", "if (0) {"),
    ("corner beside a second button", PTP, "&& p->btn[1].off < 0 && p->btn[2].off < 0", ""),
    ("corner over the other buttons", PTP, "&& !(p->curbtn & 6) &&", "&&"),
    ("edge off ignored", TP, "syn_onefinger && (ptp_cfg.edge || syn_edge))", "syn_onefinger)"),
    ("edge direction ignored", TP, "if (edge_cfg.scroll != 2) detents = -detents;", ""),
    ("edge speed ignored", TP, "syn_edge_pos) * (s32)edge_cfg.scroll_speed;", "syn_edge_pos) * 100;"),
    ("ALPS edge off ignored", TP, "&& ptp_cfg.edge && t->X", "&& t->X"),
    ("ALPS edge direction ignored", TP, "edge_cfg.scroll != 2 ? -detents : detents", "detents"),
    ("ALPS edge speed ignored", TP, "alps_edge_y) * (int)edge_cfg.scroll_speed;", "alps_edge_y) * 100;"),
)


def run(tree, binary):
    """The test's output, or None when it did not build."""
    ps2 = tree / "src/core/ps2"
    platform = Path(os.environ.get("PLATFORMDIR") or ROOT.parent / "plat-dev").resolve()
    includes = [ps2 / "dos9x/test", ps2 / "dos9x", ps2, tree / "src/dos/core", tree / "src/include",
                tree / "src/vxd", ps2 / "dos9x/test/qemu", ps2 / "test/trace", platform / "include"]
    command = ["gcc", "-std=gnu99", "-D__cdecl=", "-Wno-format", "-ffunction-sections", "-fdata-sections",
               "-m32", "-DPS2_DOS9X", "-DPS2_DOS9X_TEST", "-DPKG_HID", "-DWH_PS2_HOST_SEND_ONCE"]
    command += [f"-I{path}" for path in includes]
    command += [str(ps2 / "dos9x/test/tptpset.c"), *[str(ps2 / f"{name}.c") for name in SOURCES],
                "-Wl,--gc-sections", "-o", str(binary)]
    if subprocess.run(command).returncode:
        return None
    return subprocess.run([str(binary)], capture_output=True, text=True).stdout


def main():
    build = Path(sys.argv[1]).resolve()
    build.mkdir(parents=True, exist_ok=True)
    out = run(ROOT, build / "tptpset")
    if not out or "tptpset: PASS" not in out:
        print(out or "tptpset: not built")
        return 1
    print(out.splitlines()[-1])
    caught = 0
    for name, rel, old, new in FAULTS:
        tree = build / "fault"
        shutil.rmtree(tree, ignore_errors=True)
        shutil.copytree(ROOT / "src", tree / "src")
        text = (tree / rel).read_bytes().decode("utf-8").replace("\r\n", "\n")
        if text.count(old) != 1:
            print(f"FAIL fault {name}: its line is not there once")
            continue
        (tree / rel).write_text(text.replace(old, new), encoding="utf-8", newline="\n")
        out = run(tree, build / "tptpset-fault")
        if out is not None and "tptpset: FAIL" in out:
            caught += 1
        else:
            print(f"FAIL fault {name}: not caught")
    print(f"{caught} of {len(FAULTS)} planted pad setting faults caught")
    return 0 if caught == len(FAULTS) else 1


if __name__ == "__main__":
    sys.exit(main())
