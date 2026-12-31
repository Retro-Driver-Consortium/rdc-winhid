# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise class reuse and display-change handling in the Win32 capture window."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'test'))
import guard    # noqa: E402  keeps the program away from this PC


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--watcom", required=True, type=Path)
    parser.add_argument("--temp-root", required=True, type=Path)
    args = parser.parse_args()
    watcom = args.watcom.resolve()
    client = Path(__file__).resolve().parents[1]
    src = client.parents[1]
    core = src / "core"
    compiler = watcom / "binnt64/wcl386.exe"
    if not compiler.is_file():
        compiler = watcom / "binnt/wcl386.exe"
    includes = (client, src / "include", core / "calib", core / "diag",
                core / "status", core / "store")
    source = (client / "calui.c").read_text(encoding="ascii")
    once = "if (!registered) {"
    if source.count(once) != 1:
        raise SystemExit("Expected one calibration class registration guard")

    with TemporaryDirectory(prefix="calwindow-", dir=args.temp_root.resolve()) as folder:
        work = Path(folder)
        env = dict(os.environ, WATCOM=str(watcom),
                   INCLUDE=os.pathsep.join(str(watcom / part) for part in ("h/nt", "h")),
                   TEMP=folder, TMP=folder, TMPDIR=folder,
                   PATH=str(compiler.parent) + os.pathsep + os.environ["PATH"])
        exe = work / "fixture.exe"

        stand_ins = guard.build(watcom, work)

        def build(code):
            (work / "calui-under-test.c").write_text(code, encoding="ascii")
            subprocess.run(
                [compiler, "-bt=nt", "-q", "-wx", "-we", "-fe=" + exe.name,
                 "-i=" + folder, *("-i=" + str(path) for path in includes),
                 client / "test/tcalwindow.c", client / "calui_logic.c",
                 core / "calib/calib.c", core / "store/inifmt.c",
                 core / "store/rdchcrc.c", core / "diag/rdchdiag.c",
                 stand_ins, "user32.lib", "gdi32.lib"],
                cwd=work, env=env, check=True)
            guard.check(exe)

        build(source)
        subprocess.run([exe], cwd=work, env=env, check=True)
        def reject(site, replacement, assertion, defect):
            if source.count(site) != 1:
                raise SystemExit("Expected one mutation site for " + defect)
            build(source.replace(site, replacement))
            result = subprocess.run([exe], cwd=work, env=env,
                                    capture_output=True, text=True)
            failures = [line for line in result.stdout.splitlines() if line.startswith("FAIL:")]
            if result.returncode != 1 or failures != ["FAIL: " + assertion]:
                raise SystemExit("Expected " + assertion + " for " + defect + "\n"
                                 + result.stdout + result.stderr)
            print("Rejected " + defect + " at " + assertion)

        reject(once, "if (!registered || view != NULL) {",
               "cal_window_open(&view, &ui, &clock)", "registration on every open")
        reject("if (notified(view, lp) || changed(view))", "if (notified(view, lp) || view != NULL)",
               "!view.changed && !ui.display_changed(ui.ctx)", "unconditional display abort")
        for field, fixture in (("width", "800, 480, 0"), ("height", "640, 600, 0"),
                               ("rotation", "640, 480, 2")):
            reject("current." + field + (");" if field == "rotation" else ","),
                   "view->" + field + (");" if field == "rotation" else ","),
                   "geometry_change_latched(" + fixture + ")", "ignored display " + field)
        notice = "return (width && width != view->width) || (height && height != view->height);"
        reject(notice, "return (width && width == 0) || (height && height != view->height);",
               "notified_change_latched(800, 480)", "ignored notified width")
        reject(notice, "return (width && width != view->width) || (height && height == 0);",
               "notified_change_latched(640, 600)", "ignored notified height")
        notice_any = "return width && height && (width != view->width || height != view->height);"
        reject(notice, notice_any, "notified_change_latched(0, 600)",
               "notification ignored when one dimension is zero")
        reject("SetWindowPos(view->handle, HWND_TOPMOST,", "SetWindowPos(view->handle, HWND_TOP,",
               "raises == 1 && lowers == 1 && raise_after == HWND_TOPMOST && raise_flags == keep",
               "targets left under another topmost window")
        reject("!view->starting && GetForegroundWindow() != view->handle",
               "!view->starting && GetForegroundWindow() == NULL",
               "raises == 2 && fronts == 1 && front == fake_window", "front not taken back")
        reject("if (!view->starting && GetForegroundWindow() != view->handle)",
               "if (GetForegroundWindow() != view->handle)",
               "fronts == 0", "the start prompt takes the front")
        reject("(view->starting ? CAL_START_MS : CAL_FRONT_MS)", "CAL_FRONT_MS",
               "raises == 1 && lowers == 1 && raise_after == HWND_TOPMOST && raise_flags == keep",
               "start prompt left under the taskbar")
        reject("(view->starting && (view->retry || view->choices)) ||", "",
               "raises == 2 && lowers == 1", "the retry prompt raised")
        reject(" && !(GetAsyncKeyState(VK_RETURN) & 0x8000)", "",
               "waited_at_add == 3 && !hot", "a held Enter taken as a press")
        reject("!(view->hot & CAL_HOT_ENTER_TRIED) &&",
               "!(view->hot & CAL_HOT_ENTER_TRIED) && !(GetAsyncKeyState(VK_ESCAPE) & 0x8000) &&",
               "start_refused(VK_RETURN, &taken, &waited) == CAL_KEY_ACCEPT", "Enter held back by a held Esc")
        reject("if (!retry && !view->choices) hot_keys(view);", "(void)hot_keys;",
               "start_refused(VK_RETURN, &taken, &waited) == CAL_KEY_ACCEPT", "no hot keys")
        reject("if (!retry && !view->choices) hot_keys(view);", "hot_keys(view);",
               "!hot_seen", "hot keys at the retry prompt and the chooser")
        reject("    drop_hot_keys(view);\n    return key;", "    (void)drop_hot_keys;\n    return key;",
               "prompt_answer(1, VK_ESCAPE, CAL_KEY_CANCEL, 0)", "hot keys left registered")
        reject("        take_front(window);\n        if (view->key != CAL_KEY_CANCEL)",
               "        if (view->key != CAL_KEY_CANCEL)",
               "taken && !waited && !behind && hot_seen == 3", "a hot key without the front")
        reject("if (!view->hot) return 0;", "", "view.key == CAL_KEY_NONE", "a late hot key")
        reject("case WM_LBUTTONDOWN:", "case WM_RBUTTONDOWN:",
               "fronts == 1 && focuses == 1 && front == fake_window", "click without keyboard")
        prompt = "        if (!view->choices && changed(view)) {\n"
        reject(prompt, "        if (view->choices && changed(view)) {\n",
               "prompt_closed_by_change(0)", "prompt ignoring the display latch")
        reject(prompt, "        if (!view->choices && view->changed) {\n",
               "prompt_closed_by_sample(0)", "prompt without the display sample")
        reject("if (mode && mode(NULL, (DWORD)-1, &dm) && (dm.dmFields & CAL_DM_ORIENTATION) &&",
               "if (mode && mode(NULL, (DWORD)-1, &dm) &&\n"
               "            (dm.dmPelsWidth && dm.dmPelsHeight ? (result.width = dm.dmPelsWidth,\n"
               "             result.height = dm.dmPelsHeight, 1) : 1) &&\n"
               "            (dm.dmFields & CAL_DM_ORIENTATION) &&",
               "view.width == 640 && view.height == 480 && view.rotation == 90 && enumerations != 0",
               "enumerated size overriding the DC size")
        reject("if (width > 0 && height > 0) {", "if (width < 0 && height < 0) {",
               "view.width == 1024 && view.height == 768 && enumerations != 0",
               "screen DC size not used")
        reject("return app.vxd && app.os.dwMajorVersion == 4 && app.os.dwMinorVersion == 0;",
               "return 0;",
               "view.width == 640 && view.height == 480 && view.rotation == RDCH_CAL_UNBOUND",
               "display enumeration on Windows 95")


if __name__ == "__main__":
    main()
