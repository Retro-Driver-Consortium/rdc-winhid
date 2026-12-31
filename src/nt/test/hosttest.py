# hosttest.py - run the host tests, the header contract and the kernel
# compiles with MSVC 6.0 and the NT 4.0 DDK.
#   python hosttest.py
# The kit paths come from MSVC6DIR and NTDDKDIR, and without them from
# tools/msvc600 and tools/ntddk under the repository root.
import argparse
from copy import copy
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import pefile


here = os.path.dirname(os.path.abspath(__file__))
root = str(Path(here).parents[2])
# Preserve kit lookup against the checkout when running the staged build scripts.
for var, kit in (("MSVC6DIR", "msvc600"), ("NTDDKDIR", "ntddk"),
                 ("WINDDK71DIR", "winddk71")):
    if not os.environ.get(var):
        os.environ[var] = os.path.join(root, "tools", kit)

run_output = TemporaryDirectory(prefix="winhid-nt-")
build_dir = run_output.name
source_root = Path(build_dir) / "tree"
shutil.copytree(Path(root) / "src", source_root / "src",
                ignore=shutil.ignore_patterns("__pycache__"))
build_id_script = Path("scripts/gen-build-id.py")
(source_root / build_id_script.parent).mkdir()
shutil.copyfile(Path(root) / build_id_script, source_root / build_id_script)
path_map = Path("docs/provenance/path-map.txt")
(source_root / path_map.parent).mkdir(parents=True)
shutil.copyfile(Path(root) / path_map, source_root / path_map)
host_dir = str(source_root / "src/nt")
test_dir = os.path.join(host_dir, "test")
sys.dont_write_bytecode = True
sys.path[:0] = [test_dir, host_dir]
import build as nt_build
import build_wdm as wdm_build
import mmio_width
import smbaudit
from platform_paths import checked_platform, platform_argument
from stage import stage_files

contract_c = os.path.join(test_dir, "contract.c")
vc98 = nt_build.vc98
cl = nt_build.cl
mspdb = nt_build.mspdb
ntddk = nt_build.ntddk

stage_output = Path(build_dir) / "stage"
stage_root = str(stage_output / "src/nt")
stage_src = os.path.join(stage_root, "src")
temp_dir = Path(build_dir) / "tmp"
temp_dir.mkdir()
os.environ.update(TEMP=str(temp_dir), TMP=str(temp_dir), PYTHONDONTWRITEBYTECODE="1")
module_includes = ["-DPLAT_I2C_NT_FIXTURE", "-DPLAT_NT_CALL=", "-I", stage_src, "-I", os.path.join(stage_root, "../core/i2chid/quirks"), "-I", os.path.join(stage_root, "../core/touch/elants"), "-I", host_dir, "-I", os.path.join(source_root, "src/include")]
ps2_sources = [f"src/{name}" for _, name in nt_build.PS2_SOURCES]
touch_sources = [f"../core/{folder.removeprefix('core/')}/{name}"
                 for folder, name in nt_build.TOUCH_SOURCES]
touch_opts = ["-DPLAT_HIDI_TOUCH", "-I", os.path.join(stage_root, "../core/touch/host"),
              "-I", os.path.join(stage_root, "../core/calib"),
              "-I", os.path.join(stage_root, "../core/store"),
              "-I", build_dir, "-I", os.path.join(source_root, "src/core/status")]
hid_walk_sources = ["src/hidparse.c", "src/hidwalk.c"]
quirk_source = "../core/i2chid/quirks/i2cquirk.c"
elan_source = "../core/touch/elants/telan.c"
hid_opts = ["/FIusbinput.h"]
# smbtp.c sets up the TrackPoint behind RMI4 F03 (record 0027, section 10).
smb_f03_sources = ["src/tpoint.c", "src/rmif03.c"]
hid_sources = ["test/host/thidin.c", "src/hidparse.c", "src/hidin.c", "src/ptp.c", "src/hidwalk.c", "src/hidkeyboard.c", *touch_sources, quirk_source, elan_source]

# Module tests build against the staged headers with MSVC 6.0. The ALPS
# tests use the compiler's spelling for vsnprintf. The I2C HID module tests
# use the platform controller as a fixture for the legacy and WDM clients.
# PCI scan and standalone controller ownership, bus and AML tests stay
# with the platform suite.
tests = [
    ("tptp",    ["test/host/tptp.c", *hid_walk_sources], hid_opts),
    ("tptp_wdm", ["test/host/tptp.c", *hid_walk_sources], hid_opts + ["-DRDC_WDM_PINCH"]),
    ("tps2pad", ["test/host/tps2pad.c", *ps2_sources, "src/ptp.c"], ["-Dvsnprintf=_vsnprintf"]),
    ("talpsmodel", [os.path.join(source_root, "src", "core", "ps2", "nt", "test", "talpsmodel.c"),
                    *ps2_sources, "src/ptp.c"], ["-Dvsnprintf=_vsnprintf"]),
    ("ttpoint", [os.path.join(source_root, "src", "core", "ps2", "test", "ttpoint.c"),
                 os.path.join(source_root, "src", "core", "ps2", "tpoint.c")], []),
    ("ttpstart", [os.path.join(source_root, "src", "core", "ps2", "test", "ttpstart.c"),
                  os.path.join(source_root, "src", "core", "ps2", "tpoint.c")], []),
    ("ttpguest", [os.path.join(source_root, "src", "core", "ps2", "test", "ttpguest.c"),
                  os.path.join(source_root, "src", "core", "ps2", "tpguest.c"),
                  os.path.join(source_root, "src", "core", "ps2", "tpoint.c")], []),
    ("tsmbf03", [os.path.join(source_root, "src", "core", "smbus", "test", "trmif03.c"),
                 os.path.join(source_root, "src", "core", "smbus", "rmif03.c"),
                 os.path.join(source_root, "src", "core", "ps2", "tpoint.c")], []),
    # smbf03.c is the glue of RDCHID.VXD over the same transport.
    ("tsmbf039", [os.path.join(source_root, "src", "core", "smbus", "dos9x", "test", "tsmbf03.c"),
                  os.path.join(source_root, "src", "core", "smbus", "dos9x", "smbf03.c"),
                  os.path.join(source_root, "src", "core", "smbus", "rmif03.c"),
                  os.path.join(source_root, "src", "core", "ps2", "tpoint.c")], []),
    ("tps2give", ["test/host/tps2give.c", "src/mouse.c", "src/tpoint.c"], []),
    ("tpadids", [os.path.join(host_dir, "test", "tpadids.c"),
                 os.path.join(host_dir, "padids.c")], []),
    ("tsmbtp",  ["test/host/tsmbtp.c", "src/smbtpdec.c", *smb_f03_sources],
                 ["-I", os.path.join(source_root, "src/core/status")]),
    ("thidin", hid_sources, hid_opts + touch_opts),
    ("thidin_wdm", hid_sources, hid_opts + touch_opts + ["-DPLAT_HIDI_WDM"]),
    ("ti2cstatus", [*hid_sources, os.path.join(source_root, "src/core/status/rdchlive.c")], hid_opts + touch_opts + ["-DPLAT_HIDI_WDM", "-DRDC_NT_STATUS",
                                               "-DTEST_I2C_STATUS"]),
    ("ti2cpm",  ["test/host/ti2cpm.c", *touch_sources, quirk_source, elan_source], touch_opts),
    ("ti2cstart", ["test/host/ti2cstart.c", *touch_sources, quirk_source, elan_source], touch_opts),
    ("ti2cquirk", ["test/host/ti2cquirk.c", *touch_sources, quirk_source, elan_source], touch_opts),
    ("tsmbpm",  ["test/host/tsmbpm.c", "src/smbtpdec.c", *smb_f03_sources],
                 ["-I", os.path.join(source_root, "src/core/status")]),
    ("tsmbpm_pinch", ["test/host/tsmbpm.c", "src/smbtpdec.c", "src/ptp.c", *hid_walk_sources,
                      *smb_f03_sources],
     hid_opts + ["-DRDC_WDM_PINCH",
                 "-I", os.path.join(source_root, "src/core/status")]),
    ("tsmbids", [str(source_root / "src/core/smbus/nt/test/tsmbids.c"),
                 "src/smbus.c", "src/smbtpdec.c", "src/padids.c", *smb_f03_sources], []),
    ("tsmbown", ["test/host/tsmbown.c", "src/smbus.c", "src/smbtpdec.c", *smb_f03_sources], []),
    ("tsmbstick", [str(source_root / "src/core/smbus/nt/test/tsmbstick.c"),
                   "src/smbtpdec.c", *smb_f03_sources],
                   ["-I", os.path.join(source_root, "src/core/status")]),
    ("tsmblostnt", [str(source_root / "src/core/smbus/nt/test/tsmblostnt.c"),
                    "src/smbtpdec.c", *smb_f03_sources],
                    ["-I", os.path.join(source_root, "src/core/status"),
                     "-I", os.path.join(source_root, "src/core/smbus/test")]),
]

TEST_TIMEOUT = 120  # seconds per test executable
BUILD_SCRIPT_TIMEOUT = 600  # a script that builds its drivers, on a loaded machine

fails = 0


def base_env():
    env = dict(os.environ)
    env["PATH"] = os.path.join(vc98, "Bin") + ";" + mspdb + ";" + env["PATH"]
    return env


def harness_env():
    env = base_env()
    env["INCLUDE"] = os.path.join(vc98, "Include")
    env["LIB"] = os.path.join(vc98, "Lib")
    return env


def kernel_env():
    env = base_env()
    env["INCLUDE"] = os.path.join(ntddk, "inc") + ";" + os.path.join(ntddk, "inc", "ddk") + ";" + os.path.join(vc98, "Include")
    env["LIB"] = os.path.join(ntddk, "libfre", "i386")
    return env


def run(cmd, env, cwd, timeout=None):
    return subprocess.run(cmd, env=env, cwd=cwd, capture_output=True, text=True, timeout=timeout)


TLEG_TIMEOUT_SCENARIOS = ("replug-timeout", "removal-timeout")
TLEG_HOTPLUG_SCENARIOS = (
    "success", "removal-slow", "removal-stuck", "unloaded", "late-unload",
    "tree-fails", "tree-problem", "tree-missing", "tree-no-usb", "replug-ctl-fails",
    "fresh-load", "loadmark-missing", "late-unload-after-samples",
    "child-missing", "child-late", "child-stuck-problem", *TLEG_TIMEOUT_SCENARIOS,
)


def tleg_phase_trace(leg, phase):
    # Keep the batch control flow through the translate touch phase.
    start = leg.lower().index("\n:ph2\n")
    end = leg.lower().index("\necho e0 want unplug mtouch>com1\n", start)
    phases = leg[start:end]
    for pattern, stub in (
            (r"ping\b", "rem"),
            (r"regedit\b", "call :registry"),
            (r'"%xp%\\tdevinst\.exe"', "call :refresh"),
            (r'"%xcm%"\s+tree\b', "rem")):
        phases = re.sub(r"(?im)^([ \t]*)@?" + pattern, r"\1" + stub, phases)
    phases = re.sub(r"(?i)>COM1\b", ">NUL", phases)
    with TemporaryDirectory(dir=build_dir) as work:
        work = Path(work)
        (work / "logs").mkdir()
        command = work / "phase.cmd"
        command.write_text(
            '@echo off\nsetlocal EnableExtensions\nset "XL=logs"\nset "XC=fixture"\n'
            f"goto {phase}\n" + phases + r"""
:off
exit /b 0
:registry
if /i "%~1 %~2"=="/s fixture:\TNAT2.REG" echo setting>>trace.txt
exit /b 0
:refresh
if not [%2]==[] exit /b 2
if /i not "%~1"=="USB\VID_1209&PID_0005" exit /b 2
echo refresh>>trace.txt
exit /b 0
:control
echo control>>trace.txt
exit /b 0
:send
:caps
:gestures
exit /b 0
""", encoding="ascii")
        result = subprocess.run(["cmd.exe", "/d", "/c", "call", command], cwd=work,
                                capture_output=True, text=True, timeout=5,
                                creationflags=subprocess.CREATE_NO_WINDOW)
        if result.returncode or result.stderr:
            raise AssertionError((result.stdout + result.stderr).strip())
        trace = work / "trace.txt"
        return trace.read_text(encoding="ascii").splitlines() if trace.exists() else []


def tleg_commands(leg, probe_dir, entry):
    control = leg.split("\n:control\n", 1)[1].split("\n:again\n", 1)[0]
    if entry in ("pen", "control-then-pen"):
        pen = leg.split("\ncall :caps caps-pen\n", 1)[1].split("\n:caps\n", 1)[0]
        control += "\n:pen\n" + pen + "\n:off\ngoto :eof\n"
    # Split a background probe into a launch and a gesture delivery.
    # Direct calls stay direct so the synchronous-launch mutants still fail.
    control = re.sub(r'(?m)^start ""(?: /b)? ("%XP%\\rdcprobe.exe") ', r'\1 launch ', control)
    control = re.sub(r'(?m)^(if "[^"\n]*"=="0" )?echo E0 WANT gesture ([^>\n]+)>COM1$',
                     r'\1call :deliver_gesture \2', control)
    control = re.sub(r"(?m)^([ \t]*)ping .*$", r"\1rem delay", control)
    control = control.replace("in (1,1,30) do (", "in (1,1,4) do (")
    control = re.sub(r"(?m)^(.*\bcheckhold\b.*) >COM1", r"\1 >probe.out", control)
    control = re.sub(r">(COM1)\b", r'>>serial.log', control, flags=re.I)
    control = control.replace("%XL%\\", "logs\\")
    control = control.replace("sc query rdctouch", '"%XCM%" sc')
    control = control.replace(" COM1 >", " serial.log >")
    calls = "call :control\ncall :pen" if entry == "control-then-pen" else f"call :{entry}"
    return ('@echo off\nsetlocal EnableExtensions\nset "XP=' + str(probe_dir) +
            f'"\nset "XCM=%XP%\\rdcprobe.exe"\n{calls}\n"%XCM%" advance\n'
            'exit /b %ERRORLEVEL%\n:deliver_gesture\n'
            'echo E0 WANT gesture %1>>serial.log\n"%XCM%" advance %1\nexit /b %ERRORLEVEL%\n'
            ':control\n' + control)


def tleg_run(leg, probe_dir, scenario, entry="control"):
    if entry == "control" and scenario in TLEG_TIMEOUT_SCENARIOS:
        entry = "control-then-pen"
    with TemporaryDirectory(dir=build_dir) as work:
        work = Path(work)
        logs = work / "logs"
        logs.mkdir()
        diag = logs / "events-diag.log"
        if scenario in ("stale", "old-ready", *TLEG_HOTPLUG_SCENARIOS):
            diag.write_text("ready\ndone\n", encoding="ascii")
        if scenario == "hold-no-start":
            (logs / "events-holdoff.log").write_text("ready\ndone\n", encoding="ascii")
        command = work / "leg.cmd"
        command.write_text(tleg_commands(leg, probe_dir, entry), encoding="ascii")
        env = dict(os.environ, TLEG_SCENARIO=scenario)

        def execute():
            return subprocess.run(["cmd.exe", "/d", "/c", "call", str(command)], env=env, cwd=work,
                                  capture_output=True, text=True, timeout=TEST_TIMEOUT,
                                  creationflags=subprocess.CREATE_NO_WINDOW)

        try:
            if scenario == "stale":
                # The open file denies deletion, leaving a believable stale log.
                with diag.open("r", encoding="ascii"):
                    result = execute()
            else:
                result = execute()
        except subprocess.TimeoutExpired:
            return ["timed out"]
        trace = work / "serial.log"
        if not trace.is_file():
            return [f"cmd exit {result.returncode}: {result.stdout}{result.stderr}"]
        words = ("probe ", "E0 EXIT ", "E0 WANT ", "E0 CHECK ")
        if entry != "control":
            words += ("E0 LOG-MISSING ", "E0 END")
        lines = [line.strip().replace("logs\\", "") for line in
                 trace.read_text(encoding="ascii").splitlines() if line.startswith(words)]
        if scenario == "child-late" and entry == "control":
            count = work / "replug-count"
            if not count.is_file() or count.read_text(encoding="ascii").strip() != "3":
                lines.append("expected three replug snapshots")
        return lines if result.returncode == 0 else [f"cmd exit {result.returncode}", *lines]


def tleg_expected(scenario):
    lines = [
        "probe ctlheld 30",
    ]
    if scenario != "held-not-ready":
        lines.append("E0 WANT gesture press-and-hold")
    lines += [f"E0 EXIT ctlheld {int(scenario.startswith('held-'))}",
              "probe ctldeny", "E0 EXIT ctldeny 0"]
    for setting, suffix, button in ((0, "off", "left"), (1, "on", "right")):
        events = f"events-hold{suffix}.log"
        lines += [f"probe ctlset TouchHold {setting}", f"E0 EXIT ctlset-hold-{suffix} 0",
                  f"probe testhold {events} 40"]
        no_start = scenario == "hold-no-start" and not setting
        no_done = scenario == "hold-no-done" and setting
        if not no_start:
            lines.append("E0 WANT gesture press-and-hold")
        if not (no_start or no_done):
            lines.append(f"probe checkhold {events} {button}")
        lines.append(f"E0 EXIT hold{suffix}-buttons {int(bool(no_start or no_done))}")

    lines += ["probe level 2", f"E0 EXIT level2 {int(scenario == 'level2')}"]
    if scenario not in ("level2", "stale"):
        lines.append("probe test events-diag.log 20")
        if scenario not in ("not-ready", "old-ready"):
            lines += ["probe diag mark 1209 0005", f"E0 EXIT diag-mark {int(scenario == 'mark')}"]
            if scenario != "mark":
                lines += ["E0 WANT gesture tap", "E0 WANT gesture pinch-out", "probe diag 1209 0005"]
    lines += [f"E0 EXIT diag {int(scenario in ('level2', 'stale', 'not-ready', 'old-ready', 'mark', 'diag'))}",
              "probe level 1", f"E0 EXIT level1 {int(scenario == 'level1')}",
              "probe ctlreplug 100 serial.log", "E0 EXIT ctl-replug 0",
              "E0 CHECK ctl-replug PASS", "probe ctlpresent"]
    if scenario == "closed-already-absent":
        return lines + ["E0 EXIT ctl-after-replug 1", "E0 CHECK same-load FAIL replug-skipped"]
    lines += ["probe loadmark", "E0 WANT unplug mtouch", "probe ctlwaitgone 15"]
    if scenario == "unplug-ignored":
        lines += ["E0 EXIT ctl-after-replug 1", "E0 CHECK same-load FAIL replug-skipped"]
    else:
        unplug = {
            "removal-stuck": "FAIL removal-not-finished",
            "removal-timeout": "FAIL tree-timeout",
            "unloaded": "FAIL not-running",
            "late-unload": "FAIL not-running",
        }.get(scenario, "PASS")
        tree = {
            "tree-fails": "FAIL tree-command",
            "tree-problem": "FAIL problem COL02",
            "tree-missing": "FAIL missing COL01",
            "tree-no-usb": "FAIL missing USB",
            "child-missing": "FAIL missing COL02",
            "child-stuck-problem": "FAIL problem COL03",
            "replug-timeout": "FAIL tree-timeout",
        }.get(scenario, "PASS")
        load = {
            "fresh-load": "FAIL index-not-increased",
            "loadmark-missing": "FAIL after-marker",
            "late-unload-after-samples": "FAIL index-not-increased",
        }.get(scenario, "PASS")
        lines += [f"E0 CHECK unplug-loaded {unplug}", "E0 WANT plug mtouch", "probe ctl 5 60",
                  f"E0 CHECK replug-tree {tree}", "probe loadmark", f"E0 CHECK same-load {load}",
                  f"E0 EXIT ctl-after-replug {int(scenario == 'replug-ctl-fails')}"]
    if scenario in TLEG_TIMEOUT_SCENARIOS:
        lines += ["probe test events-pen.log 60", "E0 WANT gesture pen-hover-and-tap", "E0 END"]
    return lines


def tleg_readings(guest_leg, probe_dir):
    scenarios = (*TLEG_HOTPLUG_SCENARIOS, "level2", "not-ready", "mark", "diag",
                 "stale", "old-ready", "hold-no-start", "hold-no-done", "unplug-ignored",
                 "held-early", "held-no-gesture", "held-momentary", "held-not-ready",
                 "held-no-result", "level1", "closed-already-absent")
    observed_checks = {
        "fresh-load": "same-load",
        "loadmark-missing": "same-load",
        "late-unload-after-samples": "same-load",
        "child-missing": "replug-tree",
        "child-late": "replug-tree",
        "child-stuck-problem": "replug-tree",
        "replug-timeout": "replug-tree",
        "removal-timeout": "unplug-loaded",
    }
    baseline = {}
    for scenario in scenarios:
        observed = tleg_run(guest_leg, probe_dir, scenario)
        expected = tleg_expected(scenario)
        baseline[scenario] = observed == expected
        first = next(((got, want) for got, want in zip(observed, expected) if got != want),
                     (observed[len(expected):], expected[len(observed):]))
        if scenario in observed_checks:
            prefix = f"E0 CHECK {observed_checks[scenario]} "
            checks = tuple([line for line in trace if line.startswith(prefix)]
                           for trace in (observed, expected))
            if checks[0] != checks[1]:
                first = checks
        if observed and observed[-1] == "expected three replug snapshots":
            first = ("did not wait for the third replug snapshot", "three replug snapshots")
        step("TLEG " + scenario, baseline[scenario],
             "" if baseline[scenario] else f"read {first[0]!r}, expected {first[1]!r}")

    for entry, suffix, seconds in (("gestures auto", "auto", 170), ("pen", "pen", 60)):
        observed = tleg_run(guest_leg, probe_dir, "not-ready", entry)
        expected = [f"probe test events-{suffix}.log {seconds}",
                    f"E0 LOG-MISSING events-{suffix} events-{suffix}.log",
                    f"E0 EXIT events-{suffix} 1"]
        if entry == "pen":
            expected.append("E0 END")
        step(f"TLEG missing {suffix} window", observed == expected,
             "" if observed == expected else repr(observed))

    for entry, label, prefix, task in (
        ("control", "ctlheld", " /b", "ctlheld 30"),
        ("control", "diagnostic window", "", r"test %XL%\events-diag.log 20"),
        ("control", "hold window", "", r"testhold %XL%\events-hold%1.log 40"),
        ("gestures auto", "gesture window", "", r"test %XL%\events-%1.log 170"),
        ("pen", "pen window", "", r"test %XL%\events-pen.log 60"),
    ):
        direct = r'"%XP%\rdcprobe.exe" ' + task
        launch = 'start ""' + prefix + " " + direct
        altered = guest_leg.replace(launch, direct, 1)
        expected = tleg_expected("success") if entry == "control" else tleg_run(guest_leg, probe_dir, "success", entry)
        observed = tleg_run(altered, probe_dir, "success", entry)
        started = baseline["success"] if entry == "control" else (
            any(line.startswith("E0 WANT gesture ") for line in expected) and
            not any(line.startswith("probe missed ") for line in expected))
        caught = altered != guest_leg and any(line.startswith("probe missed ") for line in observed)
        step("TLEG rejects synchronous " + label, started and caught,
             "" if started and caught else repr(observed))

    for name, scenario, old, new in (
        ("closed presence unchecked", "closed-already-absent",
         'ctlpresent >%XL%\\CTL6.TXT 2>&1\nif errorlevel 1 goto ctl_after_replug',
         'ctlpresent >%XL%\\CTL6.TXT 2>&1'),
        ("unplug wait removed", "unplug-ignored",
         '"%XP%\\rdcprobe.exe" ctlwaitgone 15 >>%XL%\\CTL6.TXT 2>&1\n'
         "if errorlevel 1 goto ctl_after_replug",
         ""),
        ("removal wait removed", "removal-stuck", "\ncall :wait_touch_removed", ""),
        ("single service read", "late-unload", "in (1,1,6) do (", "in (1,1,1) do ("),
        ("unchecked tree problems", "tree-problem",
         'if not errorlevel 1 goto tree_node_problem\n', ""),
        ("unchecked tree exit", "tree-fails",
         'if not "%ERRORLEVEL%"=="0" exit /b 2\ncall :check_touch_node', 'call :check_touch_node'),
        ("unchecked load index", "fresh-load",
         'if "n%after_load:~-10%" LEQ "n%before_load:~-10%" goto report_same_load\n', ""),
        ("missing collection unchecked", "child-missing",
         "for %%c in (01 02 03 04) do (", "for %%c in (01 03 04) do ("),
        ("unbounded replug tree", "replug-timeout",
         '"%XP%\\rdcprobe.exe" runwait %tree_limit% "%XL%\\TREE5.TXT" "%XCM%" tree',
         '"%XCM%" tree >%XL%\\TREE5.TXT 2>&1'),
        ("unbounded removal tree", "removal-timeout",
         '"%XP%\\rdcprobe.exe" runwait 20 "%XL%\\TREE4.TXT" "%XCM%" tree',
         '"%XCM%" tree >%XL%\\TREE4.TXT 2>&1'),
        ("early restore", "success", "\ncall :windowready %XL%\\events-diag.log",
         "\ngoto diag_restore\ncall :windowready %XL%\\events-diag.log"),
        ("unchecked level", "level2", 'if not "%diag_rc%"=="0" goto diag_failed', ""),
        ("unchecked stale log", "stale", "if exist %XL%\\events-diag.log goto diag_failed", ""),
        ("unchecked readiness", "not-ready",
         "call :windowready %XL%\\events-diag.log\nif errorlevel 1 goto diag_failed",
         "call :windowready %XL%\\events-diag.log"),
        ("unchecked mark", "mark",
         '>COM1 echo E0 EXIT diag-mark %diag_rc%\nif not "%diag_rc%"=="0" goto diag_failed',
         '>COM1 echo E0 EXIT diag-mark %diag_rc%'),
        ("ignored diag result", "diag", ">COM1 echo E0 EXIT diag %ERRORLEVEL%", ">COM1 echo E0 EXIT diag 0"),
        ("fall through", "success", "\ngoto diag_restore\n", "\n"),
        ("inactive ready call", "not-ready",
         "\ncall :windowready %XL%\\events-diag.log", "\nrem call :windowready %XL%\\events-diag.log"),
        ("inactive tap", "success", "\necho E0 WANT gesture tap>", "\nrem echo E0 WANT gesture tap>"),
        ("inactive mark", "success", '\n"%XP%\\rdcprobe.exe" diag mark',
         '\nrem "%XP%\\rdcprobe.exe" diag mark'),
        ("inactive launch", "success", '\nstart "" "%XP%\\rdcprobe.exe" test %XL%\\events-diag.log',
         '\nrem start "" "%XP%\\rdcprobe.exe" test %XL%\\events-diag.log'),
        ("stale log retained", "old-ready",
         "if exist %XL%\\events-diag.log del %XL%\\events-diag.log", ""),
    ):
        altered = guest_leg.replace(old, new, 1)
        caught = altered != guest_leg and tleg_run(altered, probe_dir, scenario) != tleg_expected(scenario)
        step("TLEG rejects " + name, baseline[scenario] and caught)


def short(lines, kind):
    hits = [ln.strip() for ln in lines if kind in ln.lower()]
    if not hits:
        return ""
    s = hits[0]
    if len(hits) > 1:
        s += " (+%d more)" % (len(hits) - 1)
    return s


def step(name, ok, detail=""):
    global fails
    if not ok:
        fails += 1
    print("%-22s %s%s" % (name, "PASS" if ok else "FAIL", ("  " + detail) if detail else ""))


def run_test(name, exe, *args):
    try:
        r = run([exe, *args], os.environ, build_dir, timeout=TEST_TIMEOUT)
    except subprocess.TimeoutExpired:
        step("run " + name, False, "timed out after %d seconds" % TEST_TIMEOUT)
        return False
    out = r.stdout.splitlines()
    if name == "tps2pad":
        for line in out:
            if line.startswith("ALPS v2 detection "):
                print(line)
    result = out[-1] if out else ""
    detail = result if r.returncode == 0 else "; ".join(ln for ln in out if ln.startswith("FAIL"))
    step("run " + name, r.returncode == 0, detail)
    return r.returncode == 0


# Each mutant changes one line. A clean build and an assertion failure in
# tps2pad are required to count it as caught.
alps_v2_mutants = [
    ("alps", "E7 comparison", "AlpsModels[i].E7 == E7", "AlpsModels[i].E7 != E7"),
    ("alps", "D600 mask", "0x220214, 2, 0xFF, 0xFF", "0x220214, 2, 0xFF, 0xF8"),
    ("alps", "D800 PASS flag", "0x6303C8, 2, 0xF8, 0xF8, ALPS_PASS | ALPS_DUALPOINT",
     "0x6303C8, 2, 0xF8, 0xF8, ALPS_DUALPOINT"),
    ("alps", "D800 stick flag", "0x6303C8, 2, 0xF8, 0xF8, ALPS_PASS | ALPS_DUALPOINT",
     "0x6303C8, 2, 0xF8, 0xF8, ALPS_PASS"),
    ("alps", "EA exit ACK", "if (!Ps2Cmd(Io, 0xEA)) {", "if (!Ps2Cmd(Io, 0xEA) && FALSE) {"),
    ("alps", "Tecra interleave flag", "0x520114, 2, 0xFF, 0xFF, ALPS_PASS | ALPS_DUALPOINT | ALPS_PS2_INTERLEAVED",
     "0x520114, 2, 0xFF, 0xFF, ALPS_PASS | ALPS_DUALPOINT"),
    ("alps", "v1 exclusion", "0x33020A, 1,", "0x33020A, 2,"),
    ("alps", "v6 exclusion", "0x730014, 6,", "0x730014, 2,"),
    ("alps", "pass on", "AlpsV2Pass(Io, 0xE7)", "AlpsV2Pass(Io, 0xE6)"),
    ("alps", "pass repeat count", "!Ps2Cmd(Io, Scale) || !Ps2Cmd(Io, Scale) || !Ps2Cmd(Io, Scale)",
     "!Ps2Cmd(Io, Scale) || !Ps2Cmd(Io, Scale)"),
    ("alps", "pass disable", "!Ps2Cmd(Io, Scale) || !Ps2Cmd(Io, 0xF5)", "!Ps2Cmd(Io, Scale) || !Ps2Cmd(Io, 0xF6)"),
    ("alps", "pass drain count", "i < 3; i++) {\n        elapsed = Ps2ProbeTimeMs()", "i < 2; i++) {\n        elapsed = Ps2ProbeTimeMs()"),
    ("alps", "pass drain deadline", "Io->Read(Io->Ctx, 100 - elapsed)", "Io->Read(Io->Ctx, 100)"),
    ("alps", "tap GETINFO", "!Ps2ReadStatus(P, Io, status) || !Ps2Cmd(Io, 0xF5)", "!Ps2CommandReply(Io, 0xF2, status, 3, NULL) || !Ps2Cmd(Io, 0xF5)"),
    ("alps", "tap first disable", "!Ps2ReadStatus(P, Io, status) || !Ps2Cmd(Io, 0xF5)", "!Ps2ReadStatus(P, Io, status) || !Ps2Cmd(Io, 0xF6)"),
    ("alps", "tap second disable", "!Ps2Cmd(Io, 0xF5) || !Ps2Arg(Io, 0xE8, 0x00)", "!Ps2Cmd(Io, 0xF6) || !Ps2Arg(Io, 0xE8, 0x00)"),
    ("alps", "tap command", "!Ps2Arg(Io, 0xE8, 0x00) ||", "!Ps2Arg(Io, 0xF3, 0x00) ||"),
    ("alps", "tap off", "!Ps2Arg(Io, 0xE8, 0x00) ||", "!Ps2Arg(Io, 0xE8, 0x01) ||"),
    ("alps", "tap status", "!Ps2AlpsRpt(P, Io, 0, 0xF5, status)", "!Ps2AlpsRpt(P, Io, 0, 0xF6, status)"),
    ("alps", "knock count", "i < 4; i++) {\n        if (!Ps2Cmd(Io, 0xF5))", "i < 3; i++) {\n        if (!Ps2Cmd(Io, 0xF5))"),
    ("alps", "knock disable", "i < 4; i++) {\n        if (!Ps2Cmd(Io, 0xF5))", "i < 4; i++) {\n        if (!Ps2Cmd(Io, 0xF6))"),
    ("alps", "knock enable", "!Ps2Cmd(Io, 0xF4) || !Ps2Cmd(Io, 0xF0)", "!Ps2Cmd(Io, 0xF5) || !Ps2Cmd(Io, 0xF0)"),
    ("alps", "poll command", "!Ps2Cmd(Io, 0xF4) || !Ps2Cmd(Io, 0xF0)", "!Ps2Cmd(Io, 0xF4) || !Ps2Cmd(Io, 0xEA)"),
    ("alps", "pass off", "AlpsV2Pass(Io, 0xE6)", "AlpsV2Pass(Io, 0xE7)"),
    ("alps", "stream command", "Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF5)", "Ps2Cmd(Io, 0xF0) && Ps2Cmd(Io, 0xF5)"),
    ("alps", "reporting off", "Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF5)", "Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF4)"),
    ("alps", "ACK ignored", "Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF5)", "Ps2Cmd(Io, 0xEA) && (Ps2Cmd(Io, 0xF5), TRUE)"),
    ("alps", "x formula", "p[1] | ((p[2] & 0x78) << 4)", "p[1] | ((p[2] & 0x78) << 3)"),
    ("alps", "y formula", "p[4] | ((p[3] & 0x70) << 3)", "p[4] | ((p[3] & 0x70) << 4)"),
    ("alps", "y inverted", "t.Id = 0; t.X = x; t.Y = y;", "t.Id = 0; t.X = x; t.Y = P->MaxY - y;"),
    ("alps", "z source", "int z = p[5];", "int z = p[4];"),
    ("alps", "left button", "(p[3] & 7), extra = 0", "(p[3] & 6), extra = 0"),
    ("alps", "right button", "(p[3] & 7), extra = 0", "(p[3] & 5), extra = 0"),
    ("alps", "middle button", "(p[3] & 7), extra = 0", "(p[3] & 3), extra = 0"),
    ("alps", "FW_BK_1 back", "if (p[0] & 0x10) extra |= 8;", "if (p[0] & 0x20) extra |= 8;"),
    ("alps", "FW_BK_2 both", "if ((p[2] & 4) && (p[3] & 4))", "if ((p[2] & 4) || (p[3] & 4))"),
    ("alps", "four-button middle", "/* Ignore the four directional keys",
     "if (P->AFlags & ALPS_FOUR_BUTTONS) buttons &= ~4;\n    /* Ignore the four directional keys"),
    ("alps", "wheel formula", "((p[2] << 1) & 8) - ((p[0] >> 4) & 7)", "((p[2] << 1) & 8) + ((p[0] >> 4) & 7)"),
    ("alps", "touch down", "if (z > 30) P->Touching = TRUE;", "if (z >= 30) P->Touching = TRUE;"),
    ("alps", "touch up", "if (z < 25) P->Touching = FALSE;", "if (z <= 25) P->Touching = FALSE;"),
    ("alps", "DualPoint gate", "P->Stick && z == 127", "z == 127"),
    ("alps", "stick pressure", "P->Stick && z == 127", "P->Stick && z == 126"),
    ("alps", "stick x threshold", "x > 383 ? x - 768 : x", "x >= 383 ? x - 768 : x"),
    ("alps", "stick y threshold", "y > 255 ? y - 512 : y", "y >= 255 ? y - 512 : y"),
    ("alps", "stick y sign", "-(y > 255 ? y - 512 : y)", "(y > 255 ? y - 512 : y)"),
    ("ps2", "middle went down in a pad frame guard at the top of Ps2Stick()",
     "if (shared && (P->Ptp.PhysButtons & 4)) {", "if (0) {"),
    ("ps2", "pad frame can end the stick press",
     "else Ps2Stick(P, buttons, 0, 0);", "else (void)0;"),
    ("ps2", "bare sync", "(P->Ver != 2 || P->AlpsSync) && (P->Pkt[0] & 0xC8)", "(P->Pkt[0] & 0xC8)"),
    ("ps2", "first byte mask", "(B & P->Mask0) == P->Byte0", "(B & 0xF8) == P->Byte0"),
    ("ps2", "interleave test", "(P->Pkt[3] & 0x0F) == 0x0F", "(P->Pkt[3] & 0x0F) == 0x0E"),
    ("ps2", "interleave lookahead", "if (Next & 0x80)", "if (Next & 0x40)"),
    ("ps2", "seventh-byte header", "if (AlpsFirst(P, Next))", "if (Next & 0x80)"),
    ("ps2", "drop clears sync", "if (P->Proto == PS2PAD_ALPS && P->Ver == 2) P->AlpsSync = FALSE;",
     "if (P->Proto == PS2PAD_ALPS && P->Ver == 2) P->AlpsSync = TRUE;"),
    ("ps2", "interleave resume", "Next & 0xF7", "Next & 0xFF"),
    ("ps2", "interleave trailer", "(p[3] | p[4] | p[5]) & 0x80", "(p[3] | p[5]) & 0x80"),
    ("ps2", "interleave tail guard", "(p[3] | p[4] | p[5]) & 0x80", "(p[3] | p[4] | p[5]) & 0x00"),
    ("ps2", "interleave timeout", "ALPS_FLUSH_MS   20", "ALPS_FLUSH_MS   21"),
    ("ps2", "payload bit 7", "P->Ver != 5 && P->Ver != 7) return (BOOLEAN)(!(b & 0x80))",
     "P->Ver != 5 && P->Ver != 7) return TRUE"),
]


synaptics_mutants = [
    ("ps2", "byte validation dispatch", "i < P->Count && Ps2SynValid(P, i)", "i < P->Count"),
    ("synaptics", "first byte signature", "(P->Pkt[0] & 0xC0) == 0x80", "(P->Pkt[0] & 0x80) == 0x80"),
    ("synaptics", "fourth byte signature", "(P->Pkt[3] & 0xC0) == 0xC0", "(P->Pkt[3] & 0x80) == 0x80"),
    ("synaptics", "X top bit", "((b[3] & 0x10) << 8) |", "((b[3] & 0x10) << 7) |"),
    ("synaptics", "X middle bits", "((b[1] & 0x0F) << 8) | b[4]", "((b[1] & 0x0F) << 7) | b[4]"),
    ("synaptics", "X low byte", "((b[1] & 0x0F) << 8) | b[4]", "((b[1] & 0x0F) << 8) | b[5]"),
    ("synaptics", "Y top bit", "((b[3] & 0x20) << 7) |", "((b[3] & 0x20) << 6) |"),
    ("synaptics", "Y middle bits", "((b[1] & 0xF0) << 4) | b[5]", "((b[1] & 0xF0) << 3) | b[5]"),
    ("synaptics", "Y low byte", "((b[1] & 0xF0) << 4) | b[5]", "((b[1] & 0xF0) << 4) | b[4]"),
    ("synaptics", "W low bit", "((b[3] & 0x04) >> 2);", "((b[3] & 0x04) >> 3);"),
    ("synaptics", "W finger count", "\n            n = w + 2;", "\n            n = w + 1;"),
    ("synaptics", "left button bit", "btn = (UCHAR)(b[0] & 0x03);", "btn = (UCHAR)(b[0] & 0x02);"),
    ("synaptics", "right button bit", "btn = (UCHAR)(b[0] & 0x03);", "btn = (UCHAR)(b[0] & 0x01);"),
]


elantech_mutants = [
    ("elan", "v2 finger count", "fingers = (p[0] & 0xC0) >> 6;\n        if (fingers == 3",
     "fingers = (p[0] & 0xC0) >> 7;\n        if (fingers == 3"),
    ("elan", "v2 four-finger flag", "fingers == 3 && (p[3] & 0x80)", "fingers == 3 && (p[3] & 0x40)"),
    ("elan", "v2 two-finger X", "((p[0] & 0x10) << 4) | p[1]", "((p[0] & 0x10) << 3) | p[1]"),
    ("elan", "v2 two-finger Y", "((p[0] & 0x20) << 3) | p[2]", "((p[0] & 0x20) << 2) | p[2]"),
    ("elan", "v3 head X", "P->MtX[0] = ((p[1] & 0x0F) << 8) | p[2];", "P->MtX[0] = p[2];"),
    ("elan", "v3 head Y", "P->MtY[0] = ymax - (((p[4] & 0x0F) << 8) | p[5]);",
     "P->MtY[0] = ((p[4] & 0x0F) << 8) | p[5];"),
    ("elan", "v3 tail X", "t[1].X = ((p[1] & 0x0F) << 8) | p[2];", "t[1].X = p[2];"),
    ("elan", "v3 tail Y", "t[1].Y = ymax - (((p[4] & 0x0F) << 8) | p[5]);",
     "t[1].Y = ((p[4] & 0x0F) << 8) | p[5];"),
    ("elan", "v4 status mask", "P->MtDown = (UCHAR)(p[1] & 0x1F);", "P->MtDown = (UCHAR)(p[1] & 0x01);"),
    ("elan", "v4 head slot", "id = ((p[3] & 0xE0) >> 5) - 1;", "id = ((p[3] & 0xE0) >> 5);"),
    ("elan", "v4 frame validity", "(P->MtDown & P->MtValid) & (1 << i)", "P->MtDown & (1 << i)"),
    ("elan", "v4 frame Y", "t[n].Y = P->MtY[i];", "t[n].Y = P->MtX[i];"),
    ("elan", "v4 motion weight", "weight = (p[0] & 0x10) ? 5 : 1;", "weight = 1;"),
    ("elan", "v4 motion Y sign", "P->MtY[id] = ElanMoveAxis(P->MtY[id], P->MaxY, dy, -weight);",
     "P->MtY[id] = ElanMoveAxis(P->MtY[id], P->MaxY, dy, weight);"),
    ("elan", "v4 secondary motion", "ElanV4Move(P, sid, p[4], p[5], weight);",
     "ElanV4Move(P, sid, p[5], p[5], weight);"),
]


alps_packet_mutants = [
    ("ps2", "v3 and v5 dispatch", "            Ps2AlpsV3V5(P);", "            Ps2AlpsV7(P);"),
    ("alps_v3", "v3 position X", "((p[4] & 0x30) >> 2) | ((p[0] & 0x30) >> 4)",
     "((p[4] & 0x30) >> 2) | ((p[0] & 0x30) >> 3)"),
    ("alps_v3", "v5 position Y", "F->StY = (p[2] & 0x7F) | ((p[4] & 0xF0) << 3);", "F->StY = p[2] & 0x7F;"),
    ("alps_v3", "bitmap second corner", "(P->SecondTouch + 2) % 4", "P->SecondTouch % 4"),
    ("ps2", "bare packet size", "size = AlpsBare(P) ? 3 : P->PktSize", "size = AlpsBare(P) ? 4 : P->PktSize"),
    ("alps_v7", "v7 Y inversion", "my[0] = 0x7FF - my[0];", "my[0] = my[0];"),
]


scroll_mutants = [
    ("default mode", 'RdcGetConfig(RDC_SET_TouchpadScroll, 2)', 'RdcGetConfig(RDC_SET_TouchpadScroll, 1)'),
    ("edge wheel sign", "if (S->Edge == 1) wheel = Detents(&S->AccY, y1, y0, step);",
     "if (S->Edge == 1) wheel = Detents(&S->AccY, y0, y1, step);"),
    ("two-finger wheel sign", "                wheel = Detents(&S->AccY, y1, y0, step);",
     "                wheel = Detents(&S->AccY, y0, y1, step);"),
]



drag_lock_mutants = [
    ("lock lost on lift", "S->Drag && S->DragLock && S->DragMoved",
     "S->Drag && !S->DragLock && S->DragMoved"),
    ("release tap clicks", " && !S->DragMoved);", ");"),
]

pinch_mutants = [
    ("enable ignored", "S->PinchMode = (UCHAR)(pinch && !routeChanged ? 0 : 1);", "S->PinchMode = 1;"),
    ("detent size", "Detents(&S->AccZ, dz, 0, PTP_ZOOM_MM10)", "Detents(&S->AccZ, dz, 0, 100)"),
    ("missing Ctrl", "    if (zoom && RdcLegacyPinchKey(TRUE)) {",
     "    if (zoom && RdcLegacyPinchKey(FALSE)) {"),
    ("drop the route query at init", "if (S->Pinch && !RdcLegacyPinchPath()) {", "if (FALSE) {"),
    ("clear the configured pinch on init", "        pinchNotice = TRUE;",
     "        pinchNotice = TRUE; S->Pinch = 0;"),
    ("ignore current legacy route", "if (S->Pinch && RdcLegacyPinchPath()) route = PINCH_CLASS_ROUTE;",
     "if (S->Pinch) route = PINCH_CLASS_ROUTE;"),
    ("ignore declined legacy make", "    if (zoom && RdcLegacyPinchKey(TRUE)) {",
     "    if (zoom && (RdcLegacyPinchKey(TRUE), TRUE)) {"),
    ("send legacy zoom through the wheel channel", "        RdcLegacyPinchWheel(zoom);",
     "        Emit(S, Mouse, 0, 0, zoom, 0);"),
    ("missing legacy break", "        RdcLegacyPinchKey(FALSE);", ""),
]

pinch_route_mutants = [
    ("ignore route changes", "S->PrevM == 2 && route != S->PinchRoute", "FALSE"),
    ("emit on the route change frame", "if (S->PrevM == 2 && !routeChanged) {", "if (S->PrevM == 2) {"),
    ("let a route return restart pinch", "pinch && !routeChanged ? 0 : 1",
     "route != PINCH_NO_ROUTE ? 0 : 1"),
    ("carry old sums across route changes", "            S->PinchSum = S->ScrollSum = 0;",
     "            if (!routeChanged) S->PinchSum = S->ScrollSum = 0;"),
    ("carry a fractional detent across route changes", "            S->AccX = S->AccY = S->AccZ = 0;",
     "            S->AccX = S->AccY = 0; if (!routeChanged) S->AccZ = 0;"),
    ("lose distance on route loss", "(pinch || routeChanged) ? Distance", "pinch ? Distance"),
    ("allow tap after zoom", "zoom = Detents(&S->AccZ, dz, 0, PTP_ZOOM_MM10);\n                S->TapPossible = 0;",
     "zoom = Detents(&S->AccZ, dz, 0, PTP_ZOOM_MM10);"),
    ("switch away from a live agent", "    if (S->PrevM == 2 && S->PinchRoute == PINCH_AGENT_ROUTE && RdcAgentPinchRoute(NULL))\n"
     "        return PINCH_AGENT_ROUTE;", ""),
    ("release Ctrl late on route loss",
     "    if (n == 2 && S->CtrlDown && S->PinchMode != 2)\n        PtpReleaseCtrl(S);", ""),
]

ptp_arithmetic_mutants = [
    ("HID lower clamp", "        if (value < F->Min) return F->Min;", ""),
    ("HID upper clamp", "        if (value > F->Max) return F->Max;", ""),
    ("clamp unusable HID bounds", "if (F->Min < F->Max) {", "if (TRUE) {"),
    ("use reversed bounds", "return Min < Max ? (ULONG)Max - (ULONG)Min : 1;",
     "return Min != Max ? (ULONG)Max - (ULONG)Min : 1;"),
    ("signed range", "return Min < Max ? (ULONG)Max - (ULONG)Min : 1;",
     "return Min < Max && Max - Min > 0 ? (ULONG)Max - (ULONG)Min : 1;"),
    ("signed difference", "return A >= B ? (ULONG)A - (ULONG)B : (ULONG)B - (ULONG)A;",
     "LONG d = A - B; return (ULONG)(d < 0 ? -d : d);"),
    ("overflowing scale", "    if (whole > Limit / Factor) {",
     "    if (Divisor) return Value * Factor / Divisor;\n    if (whole > Limit / Factor) {"),
    ("drop fractional distance", "fraction = rest * Factor / Divisor;", "fraction = 0;"),
    ("large fractional scale", "                    residue -= Divisor - rest;",
     "                    residue = 0;"),
    ("overflowing centroid", "    if ((A < 0) != (B < 0)) return (A + B) / 2;",
     "    if (TRUE) return (A + B) / 2;"),
    ("distance cap", "#define PTP_MAX_DISTANCE 268435456L", "#define PTP_MAX_DISTANCE 134217728L"),
    ("uncapped scroll score", "                if (S->ScrollSum > PTP_MAX_DISTANCE) S->ScrollSum = PTP_MAX_DISTANCE;",
     ""),
    ("legacy scroll step",
     "ULONG step = Scale(AxisSpan(S->MinY, S->MaxY), 100, 24 * S->ScrollSpeed, PTP_LONG_MAX);",
     "ULONG step = S->RangeY * 100 / 24 / (LONG)S->ScrollSpeed;"),
    ("reverse pinch delta", "LONG dz = pinch ? d - S->PrevDist : 0;",
     "LONG dz = pinch ? S->PrevDist - d : 0;"),
    ("overflowing pointer scale", "ULONG factor = 16 * S->Speed;",
     "ULONG factor = 1600 * S->Speed;"),
    ("drop gain fraction", "v += (rx + ry >= Width);", ""),
    ("drop gain truncation", "tail / 10 * Gain / 10", "tail * Gain / 100"),
    ("drop pointer fraction", "if (Remainder != NULL) residue = rest * Factor % Divisor;", ""),
    ("lose negative borrow", "            count--;\n            rest += Width - pending;",
     "            rest += Width - pending;"),
    ("wrap pointer remainder carry", "        rest += pending;", "        rest = ((LONG)rest + (LONG)pending) < 0 ? 0 : rest + pending;"),
    ("no pointer output cap", "if (count > PTP_MAX_MOTION) count = PTP_MAX_MOTION;", ""),
    ("signed click travel", "Travel(f[0]->X, f[0]->Y, S->ClickX0, S->ClickY0)",
     "f[0]->X - S->ClickX0"),
    ("uncapped tap travel", "if (x > PTP_LONG_MAX || y > PTP_LONG_MAX - x) return PTP_LONG_MAX;", ""),
    ("overflowing swipe centre", "    LONG whole = A / 3 + B / 3 + C / 3;",
     "    LONG whole = (A + B + C) / 3;"),
    ("round mixed swipe centre incorrectly", "    if (whole > 0 && rest < 0) return whole - 1;", ""),
    ("overflowing swipe direction test", "(ax - 1) / 2 >= ay", "ax > 2 * ay"),
    ("pending scroll wraps", "    if (motion > Magnitude(PTP_LONG_MIN, Acc)) return PTP_LONG_MIN;",
     ""),
    ("sum opposite signs", "    if (negative != (*Acc < 0)) {", "    if (FALSE) {"),
    ("lose remainder carry", "count += pending / Step + remainder / Step;", "count += pending / Step;"),
    ("unbounded detents", "if (count > PTP_MAX_DETENTS) count = PTP_MAX_DETENTS;",
     "if (count > PTP_MAX_DETENTS) count = PTP_MAX_DETENTS + 1;"),
    ("replay excess detents", "*Acc = (LONG)(remainder % Step);",
     "*Acc = (LONG)(remainder % Step + (motion / Step > PTP_MAX_DETENTS ? Step : 0));"),
    ("iterate over detents", "    count = motion / Step;",
     "    { ULONG left = motion; for (count = 0; left >= Step; left -= Step) count++; }", "time"),
]

smb_rmi_mutants = [
    ("F12 object limit", "i < Objects &&", "i + 1 < Objects &&"),
    ("F12 short read", "(ULONG)(i + 1) * 8 <= Len", "(ULONG)i * 8 < Len + 1"),
    ("F12 palm", "o[0] == 0x04)", "o[0] == 0x04 || o[0] == 0x03)"),
    ("F12 X word", "GET16(o + 1)", "o[1]"),
    ("F12 Y word", "GET16(o + 3)", "o[3]"),
    ("F11 state bytes", "(ULONG)(Fingers + 3) / 4", "(ULONG)Fingers / 4"),
    ("F11 inaccurate state", "if (state == 1)", "if (state == 1 || state == 2)"),
    ("F11 width filtering", "if (state == 1)", "if (state == 1 && (p[3] & 0x0F) < 8)"),
    ("F11 X nibble", "(p[2] & 0x0F)", "(p[2] >> 4)"),
    ("F11 Y nibble", "| (p[2] >> 4), MaxX", "| (p[2] & 0x0F), MaxX"),
    ("F11 truncated contact", "fs + (ULONG)(i + 1) * 5 > Len", "fs + (ULONG)i * 5 > Len"),
    ("GPIO active low", "!(Data[i / 8] & (1 << (i % 8)))", "!!(Data[i / 8] & (1 << (i % 8)))"),
    ("GPIO stick map", "if (Map[i] & 0x80)", "if (Map[i] & 0x40)"),
    ("F03 parity", "Obs[i] & 0xC0", "Obs[i] & 0x40"),
]

smb_elan_mutants = [
    ("touch report ID", "Rep[0] == 0x5D ||", "Rep[0] == 0x5B ||"),
    ("high precision ID", "Rep[0] == 0x60);", "Rep[0] == 0x61);"),
    ("touch length", "Len < 2 + 5 * 5", "Len < 2 + 5 * 4"),
    ("finger count", "info & (1 << (3 + i))", "info & (1 << (2 + i))"),
    ("packed X nibble", "(fd[0] & 0xF0) << 4", "(fd[0] & 0x0F) << 4"),
    ("packed Y nibble", "(fd[0] & 0x0F) << 8", "(fd[0] & 0xF0) << 8"),
    ("high precision X word", "x = GETBE16(fd);", "x = GET16(fd);"),
    ("button bits", "F->Buttons = (UCHAR)(info & 7);", "F->Buttons = (UCHAR)(info & 3);"),
    ("stick report ID", "Rep[0] == 0x5F)", "Rep[0] == 0x61)"),
    ("stick length", "if (Len < 7)", "if (Len < 6)"),
    ("stick packet header", "(p[3] & 0x0F) == 0x06", "(p[3] & 0x0E) == 0x06"),
    ("stick button bits", "*StickButtons = (UCHAR)(p[0] & 7);", "*StickButtons = (UCHAR)(p[0] & 1);"),
]

smb_rmi_protocol_mutants = [
    ("F12 dispatch", "if (p->Is2D == 12)", "if (p->Is2D == 11)"),
    ("F12 data offset", "p->JobBuf[JOB_2D] + p->Data1Off,", "p->JobBuf[JOB_2D],"),
    ("F12 data length", "(ULONG)(p->JobLen[JOB_2D] - p->Data1Off)", "(ULONG)p->JobLen[JOB_2D]"),
    ("F11 Y orientation", "p->Objects, p->MaxX, p->MaxY, TRUE, &p->Fr);",
     "p->Objects, p->MaxX, p->MaxY, FALSE, &p->Fr);"),
]

smb_elan_protocol_mutants = [
    ("report length forwarding", "ElanDecode(B, (ULONG)Len,", "ElanDecode(B, SMB_BLOCK_MAX,"),
    ("clickpad button routing", "p->PadButton = (UCHAR)(p->Fr.Buttons != 0);", "p->PadButton = 0;"),
    ("stick button routing", "p->StickPs2Buttons = sb;", "p->StickPs2Buttons = 0;"),
]


hid_walker_mutants = [
    ("four-byte item size", "size = 4;", "size = 3;"),
    ("one-byte signed minimum", "g.LogMin = SignExtend(data, (int)size);",
     "g.LogMin = size == 1 ? (hid_s32)data : SignExtend(data, (int)size);"),
    ("two-byte signed minimum", "(hid_s32)(wh_s16)(wh_u16)v", "(hid_s32)(wh_u16)v"),
    ("signed maximum", "g.LogMax = SignExtend(data, (int)size);", "g.LogMax = (hid_s32)data;"),
    ("unsigned maximum", "g.LogMax = (hid_s32)g.LogMaxRaw;", "g.LogMax = (hid_s32)(wh_s8)g.LogMaxRaw;"),
    ("usage range start", "hid_u32 u = It->UMin + k;", "hid_u32 u = It->UMin + k + 1;"),
    ("usage range end", "u > It->UMax ? It->UMax : u", "u > It->UMax ? u : It->UMax"),
    ("report ID value", "g.ReportId = (wh_u8)data;", "g.ReportId = (wh_u8)(data + 1);"),
    ("report ID flag", "*UsesIds = 1;", "*UsesIds = 0;"),
    ("collection close depth", "depth--;", "depth = 0;"),
    ("field width", "f->Size = (wh_u8)It->Size;", "f->Size = (wh_u8)(It->Size - 1);"),
    ("field offset within item", "f->Offset = (wh_u16)(It->BitOff + k * It->Size);",
     "f->Offset = (wh_u16)(It->BitOff + k);"),
    ("zero report ID accepted", "(data == 0 || data > 0xFF)", "(data > 0xFF)"),
    ("report bit advance", "it.BitOff + g.ReportCount * g.ReportSize",
     "it.BitOff + g.ReportSize"),
]

hid_parser_mutants = [
    ("reject mouse primary", "(First->Kind != HID_PTR_DIGITIZER && First->Kind != HID_PTR_MOUSE)",
     "First->Kind != HID_PTR_DIGITIZER"),
    ("select second digitizer for mouse primary", "d = First->Kind == HID_PTR_MOUSE ? 0 : 1;", "d = 1;"),
    ("allow shared report ID", " || Out->ReportId == First->ReportId", ""),
    ("allow touch pad beside mouse", "First->Kind == HID_PTR_MOUSE && Out->Kind != HID_PTR_DIGITIZER",
     "First->Kind == HID_PTR_MOUSE && Out->Kind == HID_PTR_MOUSE"),
]

hid_input_mutants = [
    ("NT short boot report rejected", "    if (Len < 3) {\n        return;\n    }\n    UsbLog(LOG_TRACE,",
     "    if (Len < HID_KBD_BOOT_BYTES) {\n        return;\n    }\n    UsbLog(LOG_TRACE,"),
    ("keyboard report payload", r'UsbLog(LOG_TRACE, "kbd report (%u bytes)\n", Len);',
     r'UsbLog(LOG_TRACE, "kbd report %02x %02x %02x at %u ms\n", Rep[0], Rep[2], Len > 3 ? Rep[3] : 0, OsTimeMs());'),
    ("typematic scan code", "    if (fire) {", "    if (fire) {\n"
     r'        UsbLog(LOG_TRACE, "typematic %02x at %u ms\n", ev.MakeCode, now);'),
    ("lose legacy cross-source repeat cancellation",
     "HidKbdRepeatRelease(&Typematic, Typematic.Owner, changes.Released[i]);",
     "(void)Typematic;"),
    ("relative X width", "e.X = HidGetField(Rep, Len, &l->X, 0);",
     "e.X = (CHAR)HidGetField(Rep, Len, &l->X, 0);"),
    ("relative Y sign", "e.Y = HidGetField(Rep, Len, &l->Y, 0);",
     "e.Y = (UCHAR)HidGetField(Rep, Len, &l->Y, 0);"),
    ("wheel sign and width", "e.Wheel = (SHORT)HidGetField(Rep, Len, &l->Wheel, 0);",
     "e.Wheel = (UCHAR)HidGetField(Rep, Len, &l->Wheel, 0);"),
    ("button bit", "1 << (first + i - 1)", "1 << (first + i)"),
    ("digitizer tip", "HidGetField(Rep, Len, &l->Tip, 0) != 0 : (*Buttons & 1)",
     "HidGetField(Rep, Len, &l->Tip, 0) == 0 : (*Buttons & 1)"),
    ("digitizer in-range", "HidGetField(Rep, Len, &l->InRange, 0) != 0 : 1",
     "HidGetField(Rep, Len, &l->InRange, 0) == 0 : 1"),
]

hid_keyboard_mutants = [
    ("short input rejected", "bytes == 0 || Len == 0 ||", "bytes == 0 || Len < bytes ||"),
    ("short input not counted", "++*ShortReports;", "(void)ShortReports;"),
    ("partially present array entry erased", "if (Size > bits - Bit) Size = bits - Bit;",
     "if (Size > bits - Bit) return 0;"),
    ("long report rejected", "if (Len > bytes) Len = bytes;", "if (Len > bytes) return 0;"),
    ("short boot report rejected", "if (Len < 3) {", "if (Len < HID_KBD_BOOT_BYTES) {"),
    ("vendor input binds keyboard", "if (l->Found && It->G->ReportId != l->ReportId) {",
     "BindKeys(result, It->G->ReportId);\n    if (l->Found && It->G->ReportId != l->ReportId) {"),
    ("wrong report ID accepted", "(L->UsesIds && Rep[0] != L->ReportId)", "0"),
    ("undersized LED output accepted", "bytes == 0 || bytes > Max", "bytes == 0"),
    ("modifier change bits", "if (changed & mask)", "if (changed & (1U << (i ^ 1)))"),
    ("key array release diff", "k <= 3 || InReport(Cur, k)", "k <= 3 || InReport(Prev, k)"),
    ("key array make diff", "k <= 3 || InReport(Prev, k)", "k <= 3 || InReport(Cur, k)"),
    ("A scan code", "0x1E, 0x30, 0x2E", "0x1F, 0x30, 0x2E"),
    ("extended right arrow scan code", "0x151, 0x14D, 0x14B", "0x151, 0x4D, 0x14B"),
    ("typematic delay", "Source->Next = Now + Timer->Delay;", "Source->Next = Now;"),
    ("repeat owner retained after release", "Timer->Owner = 0;", "(void)Timer;"),
    ("accept out-of-range repeat delay", "DelayMs >= 100 && DelayMs <= 2000", "DelayMs != 0"),
    ("mark failed LED write sent", "if (State->Status == 0)", "if (State->Status <= 0)"),
    ("give up after first LED refusal", "return State->Attempts < HID_KBD_LED_ATTEMPTS;", "return 0;"),
    ("retry after LED attempt limit", "State->Attempts >= HID_KBD_LED_ATTEMPTS",
     "State->Attempts > HID_KBD_LED_ATTEMPTS"),
]

touch_input_mutants = [
    ("enable gate", "BOOLEAN enabled = (BOOLEAN)TouchHostEnabled(TouchConfig, NULL);",
     "BOOLEAN enabled = TRUE;"),
    ("mode failure", "if (*Status != I2C_OK) {", "if (*Status == I2C_NOT_READY) {"),
    ("mode-less pen writes feature", "len == TOUCHHOST_NOMODE ? I2C_OK :", "0 ? I2C_OK :"),
    ("temporary switch failure attaches fallback", "!handle && *Status != I2C_NOT_READY && Layout != NULL", "!handle && Layout != NULL"),
    ("report ID removed", "TouchHostReport(h->Touch, Rep, Len, OsTimeMs());",
     "TouchHostReport(h->Touch, Rep + 1, Len - 1, OsTimeMs());"),
    ("tick omitted", "TouchHostTick(h->Touch, OsTimeMs());", "(void)h;"),
    ("relative pointer", "ExtPointer(h, TRUE, Event->data.pointer.buttons",
     "ExtPointer(h, FALSE, Event->data.pointer.buttons"),
    ("X taken from Y", "buttons, Event->data.pointer.x,", "buttons, Event->data.pointer.y,"),
    ("pan lost", "Event->data.pointer.hwheel);", "0);"),
    ("wheel flag lost", "if (Wheel != 0) {", "if (Wheel == 0) {"),
    ("scan truncated", "key.scan & 0xFF", "key.scan & 0x0F"),
    ("break lost", "key.make ? UKEY_MAKE : UKEY_BREAK", "key.make ? UKEY_MAKE : 0"),
    ("E0 lost", "key.Flags |= UKEY_E0;", "key.Flags |= UKEY_MAKE;"),
    ("removal reset omitted", "        HidExtTouchReset(h);", "        (void)h;"),
    ("reset omitted", "    TouchHostReset(h->Touch);", "    (void)h;"),
    ("output under the lock",
     "    OsUnlock(irql);\n    for (i = 0; i < batch->Count; i++) TouchOutput(h, &batch->Events[i]);",
     "    for (i = 0; i < batch->Count; i++) TouchOutput(h, &batch->Events[i]);\n    OsUnlock(irql);"),
    ("batch delivered in reverse", "TouchOutput(h, &batch->Events[i]);",
     "TouchOutput(h, &batch->Events[batch->Count - i - 1]);"),
]

i2c_led_command_mutants = [
    ("LED SET_REPORT opcode", "w[n++] = 0x03;", "w[n++] = 0x02;"),
    ("LED SET_REPORT checks MaxOut", "if (n == 0) {\n        return I2C_ERR;",
     "if (n == 0 || n + 2 > h->MaxOut) {\n        return I2C_ERR;"),
    ("LED SET_REPORT type", "return SetReport(h, 2,", "return SetReport(h, 3,"),
    ("LED SET_REPORT inline ID", "(Type << 4) | (id < 15 ? id : 15)",
     "(Type << 4) | (id < 15 ? 0 : 15)"),
    ("LED SET_REPORT escape", "/* SET_REPORT */\n    if (id >= 15) w[n++] = id;",
     "/* SET_REPORT */\n    if (id > 15) w[n++] = id;"),
    ("LED SET_REPORT register order", """w[n++] = (UCHAR)h->CmdReg;
    w[n++] = (UCHAR)(h->CmdReg >> 8);
    w[n++] = (UCHAR)((Type << 4) | (id < 15 ? id : 15));
    w[n++] = 0x03;                                      /* SET_REPORT */
    if (id >= 15) w[n++] = id;
    w[n++] = (UCHAR)h->DataReg;
    w[n++] = (UCHAR)(h->DataReg >> 8);""",
     """w[n++] = (UCHAR)h->DataReg;
    w[n++] = (UCHAR)(h->DataReg >> 8);
    w[n++] = (UCHAR)((Type << 4) | (id < 15 ? id : 15));
    w[n++] = 0x03;
    if (id >= 15) w[n++] = id;
    w[n++] = (UCHAR)h->CmdReg;
    w[n++] = (UCHAR)(h->CmdReg >> 8);"""),
    ("LED SET_REPORT length", "w[n++] = (UCHAR)((Len + 2) & 0xFF);",
     "w[n++] = (UCHAR)(Len & 0xFF);"),
]

i2c_hid_mutants = [
    ("LED ignores MaxOut", "if (n + 2 > h->MaxOut)", "if (0)"),
    ("LED ignores register", "if (h->OutReg == 0)", "if (0)"),
    ("LED sends empty report", "if (n == 0) {\n        return I2C_ERR;",
     "if (0) {\n        return I2C_ERR;"),
    ("LED exact fit refused", "n + 2 > h->MaxOut", "n + 2 >= h->MaxOut"),
    ("LED write result ignored", "return Bus->Write(h->Target, w, 4 + n);",
     "Bus->Write(h->Target, w, 4 + n);\n    return I2C_OK;"),
    ("LED wire length omits prefix", "w[2] = (UCHAR)(n + 2);", "w[2] = (UCHAR)n;"),
    ("LED role claims keyboard", "keyboard.Roles[i].Flags & HID_KBD_ROLE_KEYS",
     "keyboard.Roles[i].Flags & (HID_KBD_ROLE_KEYS | HID_KBD_ROLE_LEDS)"),
    ("I2C short keyboard reports not counted", "boot, &h->ShortKeyboardReports)", "boot, NULL)"),
    ("live report length", "    n -= 2;",
     "    n -= 2;\n" + r'    UsbLog(LOG_TRACE, "i2c: %s report (%u bytes)\n", h->Name, n);'),
    ("live report payload", "    n -= 2;",
     "    n -= 2;\n" + r'    UsbLog(LOG_TRACE, "i2c: %s report %02x %02x %02x %02x (%u)\n",'
     ' h->Name, B[0], n > 1 ? B[1] : 0, n > 2 ? B[2] : 0, n > 3 ? B[3] : 0, n);'),
    ("report repetition notice", "if (++h->SameCount >= 100) h->Repeats = 1;",
     "if (++h->SameCount >= 100 && !h->Repeats) {\n        h->Repeats = 1;\n" +
     r'        UsbLog(LOG_INFO, "i2c: %s repeats its last report, duplicates are dropped\n", h->Name);'
     "\n        }"),
    ("touch reset release omitted", "HidExtTouchReset(h->Mouse);", "(void)h;"),
    ("touch mode restoration omitted", "SetFeature(h, h->TouchModeId, h->TouchMode, h->TouchModeLen)", "I2C_OK"),
    ("touch mode failure ignored at reset", "static void TouchFallback(I2C_HID *h)\n{\n    h->TouchOn = 0;",
     "static void TouchFallback(I2C_HID *h)\n{\n    h->TouchOn = 1;"),
    ("unsolicited zero completes reset", "            return;\n        }\n        h->ResetPending = FALSE;",
     "        }\n        h->ResetPending = FALSE;"),
    ("reset never expires", "now - h->ResetStarted >= RESET_TIMEOUT_MS", "FALSE"),
    ("temporary mode failure drops touch", "if (r == I2C_NOT_READY && --h->TouchModeAttempts != 0) return;", ""),
    ("temporary mode failure retries forever", "--h->TouchModeAttempts != 0", "TRUE"),
    ("touch retry lost at start", "        if (r == I2C_NOT_READY) {\n            OsFree(rd);\n            return r;\n        }", ""),
    ("length word high byte", "ULONG n = GET16(B);", "ULONG n = B[0];"),
    ("length prefix removal", "n -= 2;", "n -= 1;"),
    ("length prefix offset", "B += 2;", "B += 1;"),
    ("report ID filter", "B[0] == h->ML.ReportId", "B[0] != h->ML.ReportId"),
    ("mode loss check", "h->ML.ReportId == B[0]", "h->ML.ReportId != B[0]"),
    ("mode loss grace", "< TOUCH_MODE_GRACE_MS", ">= TOUCH_MODE_GRACE_MS"),
    ("mode resent once", "!h->TouchModeResent && h->TouchModeLen", "h->TouchModeLen"),
    ("report descriptor register", "h->RdReg = GET16(d + 6);", "h->RdReg = GET16(d + 8);"),
    ("input register", "h->InReg = GET16(d + 8);", "h->InReg = GET16(d + 6);"),
    ("short frame", "n < 3 || n > Len", "n < 2 || n > Len"),
    ("truncated frame", "n < 3 || n > Len", "n < 3"),
]


tpoint_mutants = [
    ("two-handed failure continues",
     "TP_MASK_TWO_HAND, TP_DEF_TWO_HAND, Step) &&", "TP_MASK_TWO_HAND, TP_DEF_TWO_HAND, Step) &"),
    ("source-tag failure continues",
     "TP_MASK_SOURCE_TAG, TP_DEF_SOURCE_TAG, Step) &&", "TP_MASK_SOURCE_TAG, TP_DEF_SOURCE_TAG, Step) &"),
    ("setting failure ignored", "        if (!ok) {\n            if (Step->Last) *Uncertain = (wh_u8)(i + 1);\n            return FALSE;\n        }\n",
     "        (void)ok;\n"),
    ("toggle range guard", "    if (Location < TP_TOGGLE_FIRST || Location > TP_TOGGLE_LAST) return FALSE;\n", ""),
    ("write byte order", "Command(Io, TP_WRITE_MEM, Location, Value)",
     "Command(Io, TP_WRITE_MEM, Value, Location)"),
    ("non-IBM filter", "    return (wh_u8)(Variant == TP_VARIANT_IBM || Setting == TP_SET_SENSITIVITY ||",
     "    return (wh_u8)(1 || Setting == TP_SET_SENSITIVITY ||"),
]

# Record 0027, section 9: availability, button information, the write rule of record 0001, 19.3.
tpstart_mutants = [
    ("host rows shifted", '    { "StickInertia", 0 },\n    { "StickSpeed", 0 },', '    { "StickSpeed", 0 },\n    { "StickInertia", 0 },'),
    ("host enable not inverted", '    { "StickMiddleButton", 1 },', '    { "StickMiddleButton", 0 },'),
    ("host absent rows set", "Get(Ctx, HostNames[i].Name, TP_NOT_SET)", "Get(Ctx, HostNames[i].Name, 0)"),
    ("host presence kept", "    Settings->Present = 0;\n    for (i = 0; i < TP_SETTING_COUNT", "    for (i = 0; i < TP_SETTING_COUNT"),
    ("limited variants lose press to select", "               Setting == TP_SET_PRESS_SELECT);",
     "               0);"),
    ("unknown variants available", "    if (!ValidVariant(Variant) || Setting >= TP_SETTING_COUNT) return FALSE;",
     "    if (Setting >= TP_SETTING_COUNT) return FALSE;"),
    ("zero button information kept", "    if (!buttons) return TRUE;\n", ""),
    ("button query on every variant", "    if (Info->Variant != TP_VARIANT_IBM) return TRUE;\n", ""),
    ("middle needs four buttons", "    return (wh_u8)((Info->Buttons & 0x0F) >= 3);",
     "    return (wh_u8)((Info->Buttons & 0x0F) >= 4);"),
    ("power-on reset sent", "    Begin(&step, 0, TP_EXT_BTN, 0);\n",
     "    Begin(&step, 0, TP_EXT_BTN, 0);\n    (void)(Io->Send(Io->Ctx, TP_COMMAND) && Io->Send(Io->Ctx, 0x7F));\n"),
    ("no safety step", "        if (Safety(Io, Info->Variant, &step)\n", "        if (1\n"),
    ("write failure ignored", "&Info->Uncertain, &step)\n#endif", "&Info->Uncertain, &step) || 1\n#endif"),
    ("uncertain write unreported", "            if (Step->Last) *Uncertain = (wh_u8)(i + 1);\n", ""),
    ("lost final ACK taken as refused", "    Step->Last = TRUE;\n    return FALSE;", "    return FALSE;"),
    ("applied count lost", "        if (Step->Written) ++*Applied;", "        (void)Applied;"),
    ("a toggle found right counted as a write", "        if (Step->Written) ++*Applied;", "        ++*Applied;"),
    ("nothing sent to end a cut command", "    Settle(Io, Step);\n", ""),
    ("the location not sent", "wh_u8 command, write;\n\n            (void)Io->Send(Io->Ctx, Step->Location);\n",
     "wh_u8 command, write;\n\n"),
    ("a value sent as a command", "Step->Value < 0xE0 ? Step->Value : 0xDF", "Step->Value"),
    ("a refused toggle location left waiting", "            (void)Io->Send(Io->Ctx, Step->Location);\n            (void)Io->Send(Io->Ctx, 0);\n", ""),
    ("late replies left in the port", "    for (n = 0; n < 8 && Io->Read", "    for (n = 0; n < 0 && Io->Read"),
    ("boundary not proven", "    if (Io->Send(Io->Ctx, TP_READ_ID) && ", "    if (1 || Io->Send(Io->Ctx, TP_READ_ID) && "),
    ("reset not tried", "    if (!Io->Send(Io->Ctx, 0xFF) || ", "    if (1 || !Io->Send(Io->Ctx, 0xFF) || "),
    ("self test not checked", "Io->Read(Io->Ctx, TP_BAT_MS) != 0xAA", "Io->Read(Io->Ctx, TP_BAT_MS) == 0"),
    ("self test ID left in the port", "    (void)Io->Read(Io->Ctx, TP_BAT_ID_MS);\n", ""),
    ("no second attempt", "tries < 2;", "tries < 1;"),
    ("a cut button query ignored", "    if (!Buttons(Io, Info) && !Recover(Io, Info->Variant, &step)) {",
     "    if (!Buttons(Io, Info) && 0) {"),
    ("a lost device not reported", "            Info->Start |= TP_START_LOST;\n", ""),
    ("absent settings written", "        if (!(Settings->Present & TP_PRESENT(i)) || !TpAvailable(Variant, i)) continue;",
     "        if (!TpAvailable(Variant, i)) continue;"),
    ("out-of-range host value taken", "Value > (Registers[Setting].Mask ? 1UL : 0xFFUL)",
     "Value == TP_NOT_SET"),
    ("enable not inverted", "    if (Registers[Setting].Mask && Inverted) Value = !Value;\n", ""),
]

tpguest_mutants = [
    ("registers behind every pad", "    if (P->Proto == PS2PAD_SYNAPTICS && P->Stick) {", "    if (P->Stick) {"),
    ("a pad without the port asked", "    if (P->Proto == PS2PAD_SYNAPTICS && P->Stick) {",
     "    if (P->Proto == PS2PAD_SYNAPTICS) {"),
    ("a lost guest enabled", "        return (BOOLEAN)!(Guest->Start & TP_START_LOST);\n", ""),
    ("a pad report taken as a reply", "(frame[0] & 0xFC) == 0x84 && (frame[3] & 0xCC) == 0xC4", "1"),
]


# Record 0027, section 10: the stick behind F03 as RDCHID.VXD drives it.
smbf03_mutants = [
    ("the recovery keeps the button down", "    Release(S);\n    S->Query = Query;", "    S->Query = Query;"),
    ("stick y not turned over", "-((long)S->Pkt[2]", "((long)S->Pkt[2]"),
    ("the pad drops the stick's button", "Buttons | S->StickButtons);", "Buttons);"),
    ("no middle-button scrolling", "if (!S->NoScroll && ", "if (S->NoScroll && "),
    ("a reset asks for no set-up", "        Release(S);\n        S->Due = 1;", "        Release(S);"),
    ("read before the set-up", "!S->Present || S->Due || !RmiF03Streaming", "!S->Present || !RmiF03Streaming"),
    ("an off stick enables its interrupt", "if (!RmiF03Streaming(&S->Port)) return 0;", ";"),
    ("a wired button let go ahead of a held packet", "(S->N || S->Port.HeldN)", "(S->N)"),
    ("a kept button never let go", "        else if (!RmiF03Keep(&S->Port)) LetGo(S);\n", ""),
    ("a flagged byte is passed over", "if (S->Port.WireErrors != wire) {", "if (0) {"),
    ("the buttons wired to the pad are dropped", "Buttons |= S->Keys;", ";"),
]

# Record 0027, section 10: the F03 transport.
rmif03_mutants = [
    ("attention not set", "if (!F->Bus.Listen || F->Bus.Listen(F->Bus.Ctx, 1) == 0) return 0;", "return 0;"),
    ("status not read before the buffers", "if (F->Bus.Attend) {", "if (0) {"),
    ("reset behind a failed status read", "F->BusErrors == errors && !Reset(F)", "!Reset(F)"),
    ("silent stick not reset", "if (F->Seen == seen && F->BusErrors == errors && !Reset(F)) {", "if (0) {"),
    ("self test not waited for", "if (got == 3) break;", "if (got) break;"),
    ("defaults behind an unfinished self test", "F->BusErrors == errors && !Reset(F)) {",
     "F->BusErrors == errors && !Reset(F) && 0) {"),
    ("a standing clock not counted", "else F->Stopped += RMIF03_POLL_MS;", "else F->Still = 0;"),
    ("no second query", "    if (length < 1) {", "    if (1) {"),
    ("queue length unmasked", "        F->QueueLength = (wh_u8)(query2[0] & RMIF03_QUEUE_MAX);",
     "        F->QueueLength = query2[0];"),
    ("empty queue accepted", "    if (!F->QueueLength) return -1;\n", ""),
    ("mark ignored at the start", "    if (Quiet) {", "    if (0) {"),
    ("flagged buffers kept", "        if (Obs[i] & RMIF03_OB_ERROR) {", "        if (0) {"),
    ("motion taken as the ACK",
     "                } else if (bytes[i] == PS2_ACK || bytes[i] == PS2_RESEND || bytes[i] == PS2_ERROR) {",
     "                } else if (1) {"),
    ("in-flight read fed to the stick",
     "    if (InFlight) F->Stray += (wh_u32)Decode(F, InFlight, Length, bytes, RMIF03_QUEUE_MAX);",
     "    (void)bytes;"),
    ("stale replies answer",
     "    f->Stray += f->ReplyCount;\n    f->ReplyHead = f->ReplyCount = 0;\n    Advance(f, Byte);",
     "    Advance(f, Byte);"),
    ("lost ACK waits forever", "            if (at - start >= RMIF03_ACK_MS) {\n                ++f->Timeouts;",
     "            if (at - start >= 100 * RMIF03_ACK_MS) {\n                ++f->Timeouts;"),
    ("FE not resent", "        ++f->Resends;", "        return Interrupted(f);"),
    ("read budget ignored", "        if (at - start >= Ms) {", "        if (at - start >= Ms + 100) {"),
    ("interruption not marked", "    if (F->Command != RMIF03_CMD_NONE) F->Quiet = 1;\n", ""),
    ("every failure marked", "    if (F->Command != RMIF03_CMD_NONE) F->Quiet = 1;", "    F->Quiet = 1;"),
    ("command position untracked", "    Advance(f, Byte);\n    for (tries", "    for (tries"),
    ("write ends at its location", "        F->Command = RMIF03_CMD_VALUE;", "        F->Command = RMIF03_CMD_NONE;"),
    ("read ends at its location",
     "        F->Command = (wh_u8)(Byte == TP_WRITE_MEM || Byte == TP_TOGGLE ? RMIF03_CMD_OPERATION :\n"
     "                             RMIF03_CMD_READ);",
     "        F->Command = (wh_u8)(Byte == TP_WRITE_MEM || Byte == TP_TOGGLE ? RMIF03_CMD_OPERATION :\n"
     "                             RMIF03_CMD_NONE);"),
    ("command never ends", "            if (f->Command == RMIF03_CMD_VALUE) f->Command = RMIF03_CMD_NONE;\n", ""),
    ("bytes sent while quiet", "    if (f->Quiet) return 0;\n", ""),
    ("quiet stick opened again", "    if (!F->ObLength || F->Quiet) return -1;", "    if (!F->ObLength) return -1;"),
    ("quiesce after an interruption", "        if (F->Quiet) {\n            /* Step 6", "        if (0) {\n            /* Step 6"),
    ("overflow ignored", "    if (F->Valid == F->QueueLength && F->Valid > RMIF03_ANSWER_MAX) {", "    if (0) {"),
    ("damaged reply waited out", "    if (F->Command != RMIF03_CMD_NONE && F->WireErrors != wire) return -1;\n", "    (void)wire;\n"),
    ("one Disable only", "        n = Silence(F);\n        if (n == -1) return RMIF03_REASON_BUS;", "        n = 0;"),
    ("no quiet window", "at - last >= RMIF03_QUIET_MS", "at - last >= 1"),
    ("coarse clock unread", "        wh_u32 at = Now(F);\n        int n = Poll(F, bytes);\n",
     "        wh_u32 at = Now(F);\n        int n;\n\n        if (at - last >= RMIF03_QUIET_MS) return seen;\n"
     "        n = Poll(F, bytes);\n"),
    ("drain without deadline", "        if (at - start > RMIF03_DRAIN_MS) return -2;", ""),
    ("late silence accepted", "at - start > RMIF03_DRAIN_MS", "at - start > RMIF03_DRAIN_MS + 40"),
    ("given up stick not stopped",
     "    if (reason == RMIF03_REASON_ENABLE || reason == RMIF03_REASON_BUS) (void)Quiesce(F);\n", ""),
    ("short read taken as whole", "    if (Obs && Length < F->ObLength) {", "    if (0) {"),
    ("register access without the mark", "            F->Reason = RMIF03_REASON_NO_MARK;",
     "            (void)TpSafetyDefaults(io, Info->Variant);\n            F->Reason = RMIF03_REASON_NO_MARK;"),
    ("FA alone not required",
     "        if (n == 1 && valid == 1 && bytes[0] == PS2_ACK && after == 0) return RMIF03_REASON_NONE;",
     "        if (n >= 1 && valid == n && after >= 0) return RMIF03_REASON_NONE;"),
    ("flagged second exchange accepted",
     "        if (n == 1 && valid == 1 && bytes[0] == PS2_ACK && after == 0) return RMIF03_REASON_NONE;",
     "        if (n <= 1 && after == 0) return RMIF03_REASON_NONE;"),
    ("single round", "    for (round = 0; round < RMIF03_QUIESCE_ROUNDS; ++round) {",
     "    for (round = 0; round < 1; ++round) {"),
    ("busy quiesce still configures", "    if (F->Reason == RMIF03_REASON_NONE) {\n        /* Step 3",
     "    F->Reason = RMIF03_REASON_NONE;\n    if (F->Reason == RMIF03_REASON_NONE) {\n        /* Step 3"),
    ("read-ID refusal taken as failure",
     "            if (F->Reason == RMIF03_REASON_REFUSED) F->Reason = RMIF03_REASON_NO_ID;\n", ""),
    ("give-back without proof of silence", "    if ((silent || Quiesce(F) == RMIF03_REASON_NONE) &&",
     "    if ((silent || 1) &&"),
    ("queued motion not looked for", " && Poll(F, bytes) == 0 && !F->Valid);", ");\n        (void)bytes;"),
    ("no reopen", "    if (Put(F, PS2_DEFAULTS) == 0 && Silence(F) != -1) {", "    if (0) {"),
    ("plain stick left in remote mode", "(Info->Variant || (Put(F, PS2_DEFAULTS) == 0 && Silence(F) != -1))", "1"),
    ("one read of the take", "for (tries = 0; tries < RMIF03_SEND_TRIES; ++tries)\n        if (Drain(F) == 0)",
     "for (tries = 0; tries < 1; ++tries)\n        if (Drain(F) == 0)"),
    ("reopen without defaults", "    if (Put(F, PS2_DEFAULTS) == 0 && Silence(F) != -1) {", "    if (Silence(F) != -1) {"),
    ("reopen trusts a drain", "        reason = Quiesce(F);\n", "        reason = RMIF03_REASON_NONE;\n"),
    ("failed stick left streaming", "    F->Reason = reason;\n    F->State = RMIF03_OFF;",
     "    F->Reason = reason;\n    F->State = RMIF03_STREAMING;"),
    ("motion behind Enable's ACK dropped", "        for (i = 1; i < n; ++i) QueueReply(F, bytes[i]);\n", "        i = 0;\n"),
    ("damaged ACK of Enable accepted", "        if (n != F->Valid) return 0;", "        if (!n) return 0;"),
    ("stream fed while owned", "    if (F->State != RMIF03_STREAMING || F->ReplayPending) {",
     "    if (F->ReplayPending) {"),
    ("a held button asked for late", "F->Holds && !F->Missed ? RMIF03_ASK_HELD_MS", "0 ? RMIF03_ASK_HELD_MS"),
    ("a held half packet taken for none", "(F->Held[0] != PS2_ACK || F->Full) ? F->HeldN : 0;", "0 ? F->HeldN : 0;"),
    ("a late reset reply taken for motion", "(bat ? RMIF03_LATE_MS : RMIF03_HALF_MS)", "RMIF03_HALF_MS"),
    ("an answer cut by full buffers carried over a gap", "(F->Held[0] != PS2_ACK || F->Full)", "(F->Held[0] != PS2_ACK)"),
    ("a late reset reply in two reads taken for motion", "(n == 1 || (n == 2 && bytes[1] == 0x00))", "(n == 2 && bytes[1] == 0x00)"),
    ("an old AA joined to a release", "if (F->BatSeen && F->Heard", "if (0 && F->Heard"),
    ("a late answer taken as motion", "!(F->Ever && (", "!(0 && ("),
    ("motion past the range handed on", "    if (!F->Drop) Give(F, B, b);", "    Give(F, B, b);"),
    ("reset reply ignored", "            F->ReplayPending = 1;\n            ++F->Replays;\n            return;",
     "            F->ReplayPending = 0;\n            ++F->Replays;\n            return;"),
    ("motion taken as the answer's status", "return !(Byte & 0x88);", "return !(Byte & 0x80);"),
    ("motion taken as the answer's resolution", "if (At == 2) return Byte <= 3;", "if (At == 2) return 1;"),
    ("a packet not held while a question is out", "if ((!F->Asked && !F->HeldN && ", "if ((!F->HeldN && "),
    ("an FA of motion before that of the answer", "b == PS2_ACK && F->HeldN == 3 && F->Held[0] != PS2_ACK", "0"),
    ("asked without a doubt", "!F->ReplayPending && F->Doubt && !F->Word.Off", "!F->ReplayPending && !F->Word.Off"),
    ("asked although turned off", "F->Doubt && !F->Word.Off &&", "F->Doubt &&"),
    ("framing trusted after a loss", "F->Doubt = F->Tail = 1;", "F->Doubt = 1;"),
    ("the first place that fits taken for the true one", "if (k != 1 || n - at < 3) return;", "if (!k || n - at < 3) return;"),
    ("a reset reply behind a loss not obeyed at once", "if (n == 2 && !F->Slid && ", "if (0 && "),
    ("a question that waits for ever", "    if (silent >= RMIF03_ASK_MS) F->Asked = 0;\n", ""),
    ("the last packet behind a mute stick dropped", "        if (packet) {", "        if (0) {"),
    ("an old half packet joined behind a gap", "half < 3 && n % 3 == 3 - half", "1"),
    ("a rest behind a gap thrown away", "if (F->Stall && !bat && half", "if (0 && half"),
    ("a set-up with lost acknowledgements given up", " || F->WireErrors || F->Seen);", " || F->WireErrors);"),
    ("an empty port set up again", " || F->WireErrors || F->Seen);", " || F->WireErrors || 1);"),
    ("one packet proof enough", "if (++F->Whole == 6)", "if (++F->Whole == 3)"),
    ("a flagged byte passed over", "if (F->WireErrors != wire && F->Asked) {", "if (0) {"),
    ("an answer's place lost", "    F->ToldAt = (wh_u8)B->N;\n", ""),
    ("a refused question counted", "    --F->Missed;\n", ""),
    ("a half packet kept for ever", "} else if (half && F->Heard - F->ByteAt >= (wh_u32)(bat ? RMIF03_LATE_MS : RMIF03_HALF_MS)) {", "} else if (0) {"),
]


# The pad's worker around that transport, and the quiet mark's registry key.
smb_stick_mutants = [
    ("mark not kept", "RdcF03Finish((BOOLEAN)RmiF03Quiet(&p->F03Port));", "RdcF03Finish(FALSE);"),
    ("mark not written first", "    armed = RdcF03Arm();", "    armed = TRUE;"),
    ("mark not read", "f->Data, RdcF03Quiet())", "f->Data, 0)"),
    ("settings not read", "    StickSettings(&p->StickSet);\n", ""),
    ("replay not run", "else if (RmiF03ReplayPending(&p->F03Port)) {", "else if (0) {"),
    ("replay during a transfer", "p->HasF03 && SmbHostIdle(p->H)) {", "p->HasF03) {"),
    ("held button kept", "    p->StickPs2Buttons = 0;\n    p->Scroll.Held = 0;                 /*",
     "    p->Scroll.Held = 0;                 /*"),
    ("cut press clicks", "    p->Scroll.Held = 0;                 /* a lost release is not a middle click */\n", ""),
    ("stick that is off in the attention mask", "        return;\n    }\n    p->F03Tries = 0;\n", "    }\n    p->F03Tries = 0;\n"),
    ("stick not in the attention mask", "    p->IrqMask |= p->IrqF03;\n", ""),
    ("short set-up read accepted", "Buffer, Length, TRUE)", "Buffer, Length, FALSE)"),
    ("packet kept over a short read",
     "    if (Obs != NULL && Len < p->F03Len) F03Lost(p);\n", ""),
    ("stick does not scroll", "(RmiF03Streaming(&p->F03Port) || p->ElanStick)", "p->ElanStick"),
    ("pad without F03 masked differently", "p->IrqMask = p->IrqF01 | p->Irq2D |", "p->IrqMask = 4 | p->IrqF01 | p->Irq2D |"),
    ("a flagged byte splices two packets", "if (p->F03Port.WireErrors != wire) {", "if (0) {"),
    ("write entry without its count", "    e[2] = Count;", "    e[2] = Read ? Count : 0;"),
    ("write entry reused for another length", "m->Count == Count && (m->Flags & 1) == (Read ? 0 : 1)",
     "(!Read || m->Count == Count) && (m->Flags & 1) == (Read ? 0 : 1)"),
    ("failed data block not told", '            RmiFailed(p, TRUE, Addr, "data block", r);\n', ""),
]

# The recovery after lost transfers, over the model of rmimodel.h.
smb_lost_mutants = [
    ("lost status forgotten", "    p->Resync = 1;\n    if (RmiF03Streaming(&p->F03Port)) p->F03Owed = 1;\n", ""),
    ("levels not read after a set-up", "        if (p->Kind == SMB_PAD_SYNAPTICS) p->Resync = 1;\n", ""),
    ("set-up reads made once", "p->InSetup ? 3 : 1", "1"),
    ("stick set-up not made again", "    p->F03Again = 1;\n", ""),
    ("busy host cuts a command", "#define F03_WAIT_MS     2000", "#define F03_WAIT_MS     1"),
    ("lost stick bytes not told", "    RmiF03Lost(&p->F03Port);\n    StickDoubtful(p);", "    StickDoubtful(p);"),
    ("a held button let go by a lost read", "if (p->StickPs2Buttons && RmiF03Hold(&p->F03Port, p->StickKept)) p->StickKept = 1;", "if (0) ;"),
    ("a release lost in an overrun kept", "    if (RmiF03Ran(&p->F03Port)) {", "    if (0) {"),
    ("a lost release kept behind a mute stick", "else if (!RmiF03Keep(&p->F03Port)) StickLetGo(p);", ""),
    ("stick never asked", "    if (!RmiF03Ask(&p->F03Port)) return;\n", "    return;\n"),
    ("overrun not noticed", "            if (Now - p->LastStatus >= RMIF03_STALL_MS) RmiF03Stalled(&p->F03Port);\n            p->LastStatus", "            p->LastStatus"),
    ("a pad reset at every set-up left without its levels", "p->StatusOwed = p->Resync = p->Levels = 1;", ";"),
    ("the stick of such a pad never asked", "(!p->Resync || p->Levels)", "!p->Resync"),
    ("buttons lost with their query", "    } else if (p->GpioKnown) {", "    } else if (0) {"),
    ("a gap without bytes kept", "if (!(bits & p->IrqF03)) RmiF03Empty(&p->F03Port);", ""),
    ("lost release kept", "    p->StickPs2Buttons &= level;\n", ""),
    ("held button let go", "    UCHAR level = RmiF03Level(&p->F03Port);\n", "    UCHAR level = 0;\n"),
    ("setting ignored", "p->F03Port.Word.Off = 1;", ";"),
    ("the stick's word forgotten by a set-up", "    p->F03Port.Word = word;\n", ""),
]

unset_mutants = [
    ("unset row clamped", "if (row->Unset && (", "if (0 && ("),
    ("every row unset outside its range", "if (row->Unset && (", "if (("),
    ("range end taken as not set", "value->Raw > row->Max)) value->Present", "value->Raw >= row->Max)) value->Present"),
    # Record 0048.
    ("a waiting setting not named", "            rdch_reload_wait(R, row->Name, 0, RDCH_RL_WAIT_RESTART);\n", ""),
    ("a waiting setting taken over", "            rdch_reload_wait(R, row->Name, 0, RDCH_RL_WAIT_RESTART);\n            continue;",
     "            rdch_reload_wait(R, row->Name, 0, RDCH_RL_WAIT_RESTART);"),
    ("the engines not told", "        ++RdcSetSerial;\n        for", "        for"),
    ("values change under a reader", "        KeRaiseIrql(DISPATCH_LEVEL, &old);\n", "        old = PASSIVE_LEVEL;\n"),
    ("the change never ends", "Cache[i] = fresh[i];\n        ++RdcSetSerial;", "Cache[i] = fresh[i];"),
    ("a failed read taken as absent", "    return (BOOLEAN)!broken;", "    return (BOOLEAN)(service != NULL || broken);"),
    ("an absent value kept", "if (take[i]) Cache[i] = fresh[i];", "if (take[i] && fresh[i].Present) Cache[i] = fresh[i];"),
]
pinch_reload_mutants = [
    ("pinch without its keyboard device", "            if (!PinchStart) when = RDC_SET_RESTART;", "            ;"),
    ("pinch always waits", "            if (!PinchStart) when = RDC_SET_RESTART;", "            when = RDC_SET_RESTART;"),
]

f03_mark_mutants = [
    ("lasting key", 'L"F03Quiet", REG_OPTION_VOLATILE', 'L"F03Quiet", REG_OPTION_NON_VOLATILE'),
    ("volatile Parameters", 'L"Parameters", REG_OPTION_NON_VOLATILE', 'L"Parameters", REG_OPTION_VOLATILE'),
    ("mark under another key", 'Create(parameters, L"F03Quiet",', 'Create(parameters, L"F03Other",'),
    ("another key looked for", 'L"Parameters\\\\F03Quiet"', 'L"Parameters\\\\F03Other"'),
    ("unreadable registry clears F03",
     "(BOOLEAN)(status != STATUS_OBJECT_NAME_NOT_FOUND && status != STATUS_OBJECT_PATH_NOT_FOUND)",
     "(BOOLEAN)NT_SUCCESS(status)"),
    ("value ignored", "Marked = (BOOLEAN)!ReadsZero(mark);", "Marked = TRUE;"),
    ("interruption forgotten", "        Known = Marked = TRUE;\n        return;\n", ""),
    ("refused value taken as written", "    return (BOOLEAN)NT_SUCCESS(status);", "    return TRUE;"),
    ("absent Parameters taken as the mark", " && status != STATUS_OBJECT_PATH_NOT_FOUND", ""),
    ("handle leaked", "    ZwClose(parameters);\n", ""),
]



pan_mutants = [
    ("reversed sign", "pan * USB_WHEEL_DELTA", "-pan * USB_WHEEL_DELTA"),
    ("no version gate", "mode <= 1 && (OsVersion == 0x600 || OsVersion == 0x601)",
     "mode <= 1", "XP"),
    ("missing delta", "pan * USB_WHEEL_DELTA", "pan"),
    ("vertical wheel flag", "d->ButtonFlags = MOUSE_HWHEEL;", "d->ButtonFlags = MOUSE_WHEEL;"),
]


channel_mutants = [
    ("lost wheel gather", "WheelAccum += Delta;", "WheelAccum = Delta;"),
    ("unbounded pan", "PanAccum = HoldDetents(PanAccum);", "PanAccum += 0;"),
    ("unbounded zoom", "ZoomAccum = HoldDetents(ZoomAccum);", "ZoomAccum += 0;"),
    ("missing zoom reply", "if (three) out[2] = ZoomAccum;", "if (three) out[2] = 0;"),
    ("zoom folded into vertical", "out[0] = WheelAccum;", "out[0] = WheelAccum + (three ? 0 : ZoomAccum);"),
    ("short wheel layout", "(three ? 3 : two ? 2 : 1) * sizeof(LONG)",
     "(three ? 3 : 2) * sizeof(LONG)"),
    ("capture timeout", "Now - MouLastFetch >= 1000", "Now - MouLastFetch > 1000"),
    ("no owner check", "(ChannelOwner != NULL && ChannelOwner != file)", "FALSE"),
    ("owner keeps old session", "ChannelOwner != NULL && ChannelSession != Session",
     "ChannelOwner != NULL && Session == (ULONG)-1"),
    ("no cleanup", "if (ChannelDevice == Device && ChannelOwner == File)",
     "if (ChannelDevice == Device && ChannelOwner == NULL)"),
    ("no rundown cancellation", "ChannelDevice = NULL;\n        ChannelReset(&wheel, &mouse, FALSE);",
     "ChannelDevice = NULL;"),
    ("ignore WheelMode", "RdcGetConfig(RDC_SET_WheelMode, RDC_SET_WheelMode_DEFAULT)",
     "RDC_SET_WheelMode_DEFAULT"),
    ("zoom gate ignores layout", "ChannelOwner != NULL && ChannelZoom", "ChannelOwner != NULL"),
]

wheel_mode_mutants = [
    ("keep vertical flag where Windows has no messages",
     "mode <= 1 && WheelMessages()", "mode == 1 || (mode == 0 && WheelMessages())"),
    ("keep horizontal flag where Windows has no messages",
     "mode <= 1 && (OsVersion == 0x600 || OsVersion == 0x601)",
     "mode == 1 || (mode == 0 && (OsVersion == 0x600 || OsVersion == 0x601))"),
    ("send dropped vertical to helper",
     "if (mode != 1) WheelChannel(Wheel, horizontal ? 0 : *Pan, 0, FALSE);",
     "WheelChannel(Wheel, horizontal ? 0 : *Pan, 0, FALSE);"),
    ("send dropped horizontal to helper",
     "if (mode != 1) OsMousePan(*Pan);", "OsMousePan(*Pan);"),
    ("automatic SP2 wheel", "OsServicePack >= 3", "OsServicePack >= 2"),
]

mouse_scale_mutants = [
    ("overflow in the numerator", "(LONGLONG)a * factor + part", "(V * factor + *Rem) / 10000"),
    ("wrap instead of saturating", "return q > MAXLONG ? MAXLONG : MINLONG;", "return (LONG)q;"),
    ("discard signed carry correction", "if (q > 0 && t < 0)", "if (q > 0 && t < -10000)"),
    ("overflow in acceleration gain", "if (ev.X > -20 && ev.X < 20 && ev.Y > -20 && ev.Y < 20)",
     "if (MouAccel)"),
]

legacy_pinch_mutants = [
    ("ignore missing class connection or enable",
     "Kbd.Service != NULL && Kbd.ClassDevice != NULL && Kbd.Enabled > 0))",
     "(Kbd.Enabled >= 0)))"),
    ("ignore wheel version", "Kbd.Device != NULL && WheelMessages()", "Kbd.Device != NULL"),
    ("ignore lent route", "RdcLegacyPinchPath() && !KbdUsesLent() &&", "RdcLegacyPinchPath() &&"),
    ("make can overtake an owed break", "    if (Down && Pinch->BreakPending) return FALSE;",
     "    if (Down && Pinch->BreakPending) return TRUE;"),
    ("skip break before next make", "        if (Down) RetryPortBreak(&Kbd, pinch);", ""),
    ("report rejected make as accepted", "        ready = PortCtrl(&Kbd, pinch, Down);",
     "        ready = (BOOLEAN)(PortCtrl(&Kbd, pinch, Down) || Down);"),
    ("no wake on deferred physical transition",
     "        if (PortCtrlOwed(Port, Pinch)) wake = TRUE;", ""),
    ("no wake when synthetic break is owed",
     "    wake = PortCtrlOwed(&Kbd, pinch);", "    wake = FALSE;"),
    ("skip worker retry", "    RetryPortCtrl(&Kbd, &LegacyCtrl);", ""),
    ("clear pending break at disconnect",
     "            if (gone) pinch->PhysicalDown = FALSE;",
     "            pinch->BreakPending = pinch->Down = FALSE;\n"
     "            if (gone) pinch->PhysicalDown = FALSE;"),
    ("skip pending break on reconnect", "        RetryPortBreak(P, pinch);", ""),
    ("deliver keys after a declined Ctrl",
     "    if (!blocked && first != Count)", "    if (first != Count)"),
    ("deliver Left Ctrl outside the connection lock",
     "            KeAcquireSpinLock(lock, &old);\n            Pinch->PhysicalDown",
     "            old = PASSIVE_LEVEL;\n            Pinch->PhysicalDown"),
    ("route legacy zoom through the channel",
     "    if (RdcLegacyPinchPath()) MouseZoom(&Mou, Detents);",
     "    if (RdcLegacyPinchPath()) WheelChannel(Detents, 0, 0, FALSE);"),
    ("invert legacy zoom", "Detents * USB_WHEEL_DELTA",
     "(NtMouseInvertWheel() ? -Detents : Detents) * USB_WHEEL_DELTA"),
]

capture_loss_mutants = [
    ("silent expiry", "Now - MouLastFetch >= 1000)\n        MouCaptureLost();",
     "Now - MouLastFetch >= 1000)\n        MouCapReset();"),
    ("expire with a pending wait", "&& MouIrp == NULL && Now - MouLastFetch",
     "&& Now - MouLastFetch"),
    ("sample clock before locking",
     "    IoAcquireCancelSpinLock(&irql);\n"
     "    /* A clock sample taken before locking could predate the latest fetch. */\n"
     "    now = OsTimeMs();",
     "    now = OsTimeMs();\n    IoAcquireCancelSpinLock(&irql);"),
    ("inactive expiry leaves events", "(MouCap || MouQn) && MouIrp == NULL",
     "MouCap && MouIrp == NULL"),
    ("silent overflow", "if (MouQn >= RDCHMON_MAX_EVENTS - 1) MouCaptureLost();",
     "if (MouQn >= RDCHMON_MAX_EVENTS - 1) MouCapReset();"),
    ("report inactive loss", "if (MouCap) MouLost = TRUE;", "MouLost = TRUE;"),
    ("inactive loss clears notice", "if (MouCap) MouLost = TRUE;",
     "MouLost = (BOOLEAN)(MouCap != 0);"),
    ("nonzero capture clears notice", "if (want) MouCap = want;",
     "if (want) { MouCap = want; MouLost = FALSE; }"),
    ("nonzero capture clears queue", "if (want) MouCap = want;",
     "if (want) { MouCap = want; MouQn = 0; }"),
    ("zero capture keeps notice", "                    MouLost = FALSE;", ""),
    ("wait pends with notice", "(!MouLost && MouQn == 0)", "MouQn == 0"),
    ("events before notice", "if (MouLost) MouLost = FALSE;",
     "if (MouLost && !MouQn) MouLost = FALSE;"),
    ("notice drains queue", "if (MouLost) MouLost = FALSE;",
     "if (MouLost) { MouLost = FALSE; MouQn = 0; }"),
    ("notice repeats", "if (MouLost) MouLost = FALSE;", "if (MouLost) MouLost = TRUE;"),
    ("notice always reports capture off", "o->Flags = MouCap;",
     "o->Flags = MouLost ? 0 : MouCap;"),
    ("short notice", "irp->IoStatus.Information = sizeof(RDCHMON_MOUSE);",
     "irp->IoStatus.Information = o->Count ? sizeof(*o) : 2 * sizeof(ULONG);"),
    ("notice does not refresh last fetch", "    MouLastFetch = OsTimeMs();\n    irp->IoStatus.Status",
     "    if (o->Count) MouLastFetch = OsTimeMs();\n    irp->IoStatus.Status"),
    ("cleanup carries notice forward",
     "if (ChannelDevice == Device && ChannelOwner == File)\n        ChannelReset(&wheel, &mouse, FALSE);",
     "if (ChannelDevice == Device && ChannelOwner == File)\n        ChannelReset(&wheel, &mouse, TRUE);"),
    ("stop carries notice forward", "ChannelDevice = NULL;\n        ChannelReset(&wheel, &mouse, FALSE);",
     "ChannelDevice = NULL;\n        ChannelReset(&wheel, &mouse, TRUE);"),
    ("silent handover", "ChannelReset(Wheel, Mouse, TRUE);", "ChannelReset(Wheel, Mouse, FALSE);"),
]


def check_mutants(sources, opts, test, suite, assertion_prefix, mutants, *,
                  result_name=None, included_source=None, flags=None, env=None):
    # A fixture that includes its target finds the temporary copy first.
    fixture, *other_sources = sources
    target = os.path.join(stage_src, included_source) if included_source else other_sources.pop(0)
    with open(target, encoding="ascii") as source:
        original = source.read()
    with TemporaryDirectory(prefix=suite.lower().replace(" ", "-") + "-mutants-",
                            dir=build_dir) as directory:
        mutant_source = os.path.join(directory, os.path.basename(target))
        mutant_exe = os.path.join(directory, test + "_mutant.exe")
        caught = 0
        for label, before, after, *args in mutants:
            name = suite + " mutant " + label
            if original.count(before) != 1:
                step(name, False, "source pattern must match once")
                continue
            with open(mutant_source, "w", encoding="ascii") as source:
                source.write(original.replace(before, after, 1))
            mutant_inputs = other_sources if included_source else [mutant_source, *other_sources]
            compile_flags = flags if flags is not None else ["/nologo", "/W3", "-DUSB_HARNESS"]
            cmd = [cl, *compile_flags, "-I", directory, *opts,
                   *module_includes, fixture, *mutant_inputs, "/Fe" + mutant_exe]
            if flags is not None:
                cmd += ["/link", "/OPT:REF"]
            result = run(cmd, env if env is not None else harness_env(), directory)
            if result.returncode != 0:
                step(name, False, short((result.stdout + result.stderr).splitlines(), "error"))
                continue
            try:
                result = run([mutant_exe, *args], os.environ, directory, timeout=TEST_TIMEOUT)
            except subprocess.TimeoutExpired:
                step(name, False, "timed out")
                continue
            lines = result.stdout.splitlines()
            assertion = next((ln for ln in lines if ln.startswith(assertion_prefix)), "")
            summary = r"RESULT %s FAIL(?: \([0-9]+ checks\))?" % (result_name or test)
            killed = result.returncode == 1 and bool(assertion) and any(
                re.fullmatch(summary, ln) for ln in lines)
            step(name, killed, assertion if killed else
                 "expected a matching assertion failure; exit %d; %s" %
                 (result.returncode, (lines or result.stderr.splitlines() or ["no output"])[-1]))
            caught += killed
        step(suite + " mutation checks", caught == len(mutants), "%d/%d caught" % (caught, len(mutants)))


pinch_engine_mutants = [
    ("drop contact-end breaks",
     "    if (n != 2) PtpReleaseCtrl(S);", ""),
    ("drop timeout tick", "    PinchTimeout(S, OsTimeMs());", ""),
    ("drop detent deadline refresh", "        S->CtrlUntil = Now + PTP_CTRL_MS;",
     "        if (S->CtrlUntil == 0) S->CtrlUntil = Now + PTP_CTRL_MS;"),
    ("drop pad reinit break",
     "    if (S->CtrlDown) PtpReleaseCtrl(S);\n#endif\n    UsbMemSet(S, 0, sizeof(*S));\n    S->Flags",
     "    /* leave Ctrl held */\n#endif\n    UsbMemSet(S, 0, sizeof(*S));\n    S->Flags"),
    ("ignore rejected make", "    if (zoom && CtrlKey(S, TRUE)) {",
     "    if (zoom && (CtrlKey(S, TRUE), TRUE)) {"),
    ("ignore attached agent", "    if (RdcAgentPinchRoute(NULL)) return PINCH_AGENT_ROUTE;", ""),
    ("queue child detents as ordinary wheel", "        S->PinchWheel(S->PinchContext, zoom);",
     "        Emit(S, Mouse, 0, 0, zoom, 0);"),
]


def run_module(name, sources, opts):
    exe = os.path.join(build_dir, name + ".exe")
    cmd = [cl, "/nologo", "/W3", "-DUSB_HARNESS"] + opts + module_includes + sources + ["/Fe" + exe]
    r = run(cmd, harness_env(), build_dir)
    lines = (r.stdout + r.stderr).splitlines()
    ok = r.returncode == 0 and os.path.exists(exe)
    if ok:
        detail = short(lines, "warning")
        step("build " + name, True, detail)
    else:
        err = short(lines, "error")
        warn = short(lines, "warning")
        detail = "; ".join(x for x in [err, warn] if x)
        step("build " + name, False, detail)
        step("run " + name, False, "not built")
        return False
    return run_test(name, exe)


def check_ps2_mutants(name, sources, opts):
    if name == "tps2give":
        check_mutants(sources, opts, name, "PS2 startup", "FAIL startup AUX: no A9h command", [
            ("silent AUX port test", "    Cmd(0xA8);\n    Ps.Aux = MouseInit();",
             "    Cmd(0xA9); Read(FALSE, 1000);\n    Cmd(0xA8);\n    Ps.Aux = MouseInit();"),
        ], included_source="ntps2.c")
        check_mutants(sources, opts, name, "PS2 stick clock", "FAIL stick clock", [
            ("the wait for the stick on the other clock", "    return Ps2NtWireMs();\n", "    return OsTimeMs();\n"),
        ], included_source="ntps2.c")
        check_mutants(sources, opts, name, "PS2 lost stick", "FAIL lost stick", [
            ("set up on without a reset", "            if ((stick.Start & TP_START_LOST) && !MouseReset()) return FALSE;\n", ""),
            ("a guest given up enabled", "        Ps.Pad.Stick = 0;                       /* no Enable", "        (void)0;                                /* no Enable"),
        ], included_source="ntps2.c")
    if name == "ttpoint":
        check_mutants(sources, ["-I", os.path.dirname(sources[1]), *opts], name,
                      "TrackPoint", "FAIL ", tpoint_mutants)
    if name == "ttpstart":
        check_mutants(sources, ["-I", os.path.dirname(sources[1]), *opts], name,
                      "TrackPoint set-up", "FAIL ", tpstart_mutants)
    if name == "ttpguest":
        check_mutants(sources, ["-I", os.path.dirname(sources[1]), *opts], name,
                      "TrackPoint behind a pad", "FAIL ", tpguest_mutants)
    if name == "tsmbf03":
        check_mutants(sources, ["-I", os.path.dirname(sources[1]), *opts], name,
                      "SMBus F03 transport", "FAIL ", rmif03_mutants, result_name="trmif03")
    if name == "tsmbf039":
        check_mutants(sources, ["-I", os.path.dirname(sources[1]), *opts], name,
                      "SMBus F03 stick on 9x", "FAIL ", smbf03_mutants)
    if name == "tps2pad":
        for suite, assertion, mutants in (
            ("ALPS v2", "FAIL alps v2:", alps_v2_mutants),
            ("Synaptics", "FAIL synaptics:", synaptics_mutants),
            ("Elantech", "FAIL elantech:", elantech_mutants),
            ("ALPS packets", "FAIL alps", alps_packet_mutants),
        ):
            fixture, *inputs = sources
            for target in dict.fromkeys(module for module, *_ in mutants):
                source = os.path.join(stage_src, target + ".c")
                cases = [case for module, *case in mutants if module == target]
                check_mutants([fixture, source, *(path for path in inputs if path != source)],
                              opts, name, suite + " " + target, assertion, cases)


def write_touch_descriptor():
    model = (source_root / "src/core/touch/test/qemu/dev-mtouch.c").read_text(encoding="ascii")
    descriptor = model.split("/* BEGIN MTOUCH DESC */", 1)[1].split("/* END MTOUCH DESC */", 1)[0]
    (Path(build_dir) / "mtdesc.inc").write_text(descriptor.replace("uint8_t", "unsigned char"),
                                              encoding="ascii")


def run_module_tests(selected):
    for name, srcs, opts in selected:
        sources = [os.path.join(stage_root, source) for source in srcs]
        passed = run_module(name, sources, opts)
        if passed:
            check_ps2_mutants(name, sources, opts)
        if name == "tptp" and passed:
            check_mutants(sources, opts, name, "PTP scroll", "FAIL scroll", scroll_mutants, included_source="ptp.c")
            check_mutants(sources, opts, name, "PTP reload", "FAIL reload", [
                ("settings taken in a touch", "S->SettingsSerial == RdcSetSerial || S->PrevN || ", "S->SettingsSerial == RdcSetSerial || "),
                ("settings taken in a tap's click", "\n        S->TapButtons || S->Drag) return;", "\n        S->Drag) return;"),
                ("settings never taken", "    if (S->SettingsSerial == RdcSetSerial || ", "    if (1 || S->SettingsSerial == RdcSetSerial || "),
                ("a press before the settings", "    SettingsAgain(S);       /* before this frame's button: a press is the new settings' already */\n    if (S->Flags & PTP_PAD_CLICKPAD) {\n        S->ButtonDown = (UCHAR)(Buttons & 1);",
                 "    if (S->Flags & PTP_PAD_CLICKPAD) {\n        S->ButtonDown = (UCHAR)(Buttons & 1);\n        SettingsAgain(S);"),
            ], included_source="ptp.c")
            check_mutants(sources, opts, name, "PTP drag lock", "FAIL drag lock", drag_lock_mutants, included_source="ptp.c")
            check_mutants(sources, opts, name, "PTP pinch", "FAIL pinch", pinch_mutants, included_source="ptp.c")
            check_mutants(sources, opts, name, "PTP arithmetic", "FAIL arithmetic:", ptp_arithmetic_mutants,
                          included_source="ptp.c")
        if name == "tptp_wdm" and passed:
            check_mutants(sources, opts, name, "PTP WDM route", "FAIL pinch", pinch_route_mutants,
                          result_name="tptp", included_source="ptp.c")
        if name == "tsmbids" and passed:
            check_mutants(sources, opts, name, "SMBus ID deferral", "FAIL ", [
                ("any ID decides", "!AcpiIdsDecide() && OsTimeMs()", "NAcpiIds == 0 && OsTimeMs()"),
                ("listed ID waits", "SmbPnpWhitelisted(id) || SmbPnpForcePad(id) ||",
                 "SmbPnpForcePad(id) ||"),
                ("ForcePad ID waits", "SmbPnpWhitelisted(id) || SmbPnpForcePad(id) ||",
                 "SmbPnpWhitelisted(id) ||"),
                ("ForcePad probes Synaptics", "!AcpiForcePad() && (Mode == 2 || AcpiWhitelisted())",
                 "Mode == 2 || AcpiWhitelisted()"),
                ("vendor ID waits in mode 2", "(Mode == 2 && !PadIdIsPs2(id))",
                 "(Mode == 2 && PadIdIsPs2(id))"),
                ("vendor ID decides in mode 1", "(Mode == 2 && !PadIdIsPs2(id))",
                 "!PadIdIsPs2(id)"),
                ("reuse nonempty snapshot", "        ReadAcpiIds();\n        if (!AcpiIdsDecide()",
                 "        if (NAcpiIds == 0) ReadAcpiIds();\n        if (!AcpiIdsDecide()"),
                ("stop refreshing with generic IDs", "            WdmSmbRefreshIds();",
                 "            if (NAcpiIds == 0) WdmSmbRefreshIds();"),
                ("stall while waiting for IDs", "            WdmSmbRefreshIds();",
                 "            OsStallUs(1);\n            WdmSmbRefreshIds();"),
                ("wait through the deadline", "OsTimeMs() - IdWaitStarted < 10000",
                 "OsTimeMs() - IdWaitStarted <= 10000"),
                ("log missing IDs with a generic ID", "if (Mode == 1 && NAcpiIds == 0)",
                 "if (Mode == 1)"),
            ], included_source="smbtp.c")
        if name == "tsmbpm_pinch" and passed:
            check_mutants(sources, opts, name, "Legacy SMBus pad activity", "FAIL legacy SMBus down", [
                ("omit SMBus activity epoch", "    p->ActivityEpoch = NtStatusConsoleEpoch(NULL);",
                 "    p->ActivityEpoch = 0;"),
            ], included_source="smbtp.c", result_name="tsmbpm")
            fixture, decoder, engine, *parser_sources = sources
            check_mutants(sources, opts, name, "SMBus deferred START", "FAIL deferred START", [
                ("no fresh status before the KILL", "        if (!PollStatus(h, &st)) {\n            return SMB_ERR;\n        }\n"
                 "        if (h->Type == HT_I801) {\n            if (!(st",
                 "        if (h->Type == HT_I801) {\n            if (!(st"),
            ], included_source="smbus.c", result_name="tsmbpm")
            check_mutants([fixture, engine, decoder, *parser_sources], opts, name, "SMBus pinch restart", "FAIL pinch", [
                ("drop HID reinit break",
                 "    if (S->CtrlDown) PtpReleaseCtrl(S);\n#endif\n    UsbMemSet(S, 0, sizeof(*S));\n    UsbMemCpy(&S->L",
                 "    /* leave Ctrl held */\n#endif\n    UsbMemSet(S, 0, sizeof(*S));\n    UsbMemCpy(&S->L"),
            ], result_name="tsmbpm")
        if name == "thidin" and passed:
            fixture, parser_source, input_source, *core_sources = sources
            walker = next(path for path in core_sources if os.path.basename(path) == "hidwalk.c")
            keyboard = next(path for path in core_sources if os.path.basename(path) == "hidkeyboard.c")
            for unit, suite, mutants in ((walker, "HID walker", hid_walker_mutants),
                                         (keyboard, "HID keyboard", hid_keyboard_mutants)):
                check_mutants([fixture, unit, *(path for path in sources[1:] if path != unit)],
                              opts, name, suite, "FAIL ", mutants)
            check_mutants(sources, opts, name, "HID pointer parser", "FAIL mixed pointer:", hid_parser_mutants)
            check_mutants([fixture, input_source, parser_source, *core_sources], opts, name,
                          "HID input", "FAIL ", hid_input_mutants)
        if name in ("thidin", "thidin_wdm") and passed:
            fixture, parser_source, input_source, *core_sources = sources
            check_mutants([fixture, input_source, parser_source, *core_sources], opts, name,
                          "NT touch" if name == "thidin" else "WDM touch", "FAIL ",
                          touch_input_mutants, result_name="thidin")
        if name == "ti2cstatus" and passed:
            fixture, parser_source, input_source, *core_sources = sources
            check_mutants([fixture, input_source, parser_source, *core_sources], opts, name,
                          "Legacy I2C digitizer activity", "FAIL legacy digitizer", [
                ("omit admitted activity", "    s->Activity = tip ? RDCH_ST_S_TOUCHING : 0;",
                 "    s->Activity = 0;"),
                ("omit pen range", "    if (!touch && inr) s->Activity |= RDCH_ST_S_PEN_IN_RANGE;",
                 "    (void)inr;"),
                ("ignore console epoch", "                if (h->Dg[i].ActivityEpoch == NtStatusConsoleEpoch(NULL))",
                 "                if (1)"),
                ("retain activity on reset", "        h->Dg[0].Activity = h->Dg[1].Activity = 0;",
                 "        (void)h;"),
            ], result_name="thidin")
            check_mutants([fixture, input_source, parser_source, *core_sources], opts, name,
                          "live keys and mice", "FAIL live:", [
                ("keys counted one by one", "rdch_live_key(&rdch_live, &H->Live, OsTimeMs());",
                 "rdch_live_input(&rdch_live, &H->Live, OsTimeMs());"),
                ("collected unasked", "    if (H != NULL && RDCH_LIVE_ON(&rdch_live)) rdch",
                 "    if (H != NULL && (rdch_live.on = 1, rdch_live.asked = OsTimeMs(), 1)) rdch"),
                ("a pen's output counted for the screen", "            to = tw_live_sent(&H->TouchLive);", "            to = &H->TouchLive.screen_count;"),
                ("a pen's button counted for the screen", "                buttons = H->LayBtn[H->LiveLayout];\n", ""),
                ("a screen without the engine not shown", "    if (RDCH_LIVE_ON(&rdch_live) && Epoch == rdch_live.epoch) DigiSeen", "    if (Epoch == 0xFFFF1234UL) DigiSeen"),
                ("a screen listed as a mouse", "            if (h->Touch != NULL) continue;\n", ""),
                ("a removed device's row", "        if (h == NULL || h->Gone) continue;\n        if (h->Kind == HID_KBD) {\n            rdch",
                 "        if (h == NULL) continue;\n        if (h->Kind != HID_KBD) {\n            rdch"),
                ("pen without its report", "TouchHostSetSeen(state, TouchSeen, h);\n#endif\n    irql = OsLock();\n    h->Touch = state;\n    OsUnlock(irql);\n    return h;",
                 "(void)TouchSeen;\n#endif\n    irql = OsLock();\n    h->Touch = state;\n    OsUnlock(irql);\n    return h;"),
            ], result_name="thidin")
            check_mutants(sources, opts, name, "Legacy I2C digitizer replay",
                          "FAIL legacy digitizer rejects a cached pen report", [
                ("qualify cached reports in new epochs", "        epoch = 0;", "        (void)epoch;"),
            ], result_name="thidin", included_source="i2chid.c")
        if name == "ti2cpm" and passed:
            check_mutants(sources, opts, name, "I2C manual off", "FAIL I2C disabled setting", [
                ("omit manual-off reason", "                touch.reason |= RDCH_ST_R_MANUAL_OFF;",
                 "                touch.reason &= ~RDCH_ST_R_MANUAL_OFF;"),
            ], included_source="i2chid.c")
            check_mutants(sources, opts, name, "Legacy I2C digitizer row",
                          "FAIL I2C disabled setting publishes activity", [
                ("omit the legacy route", "            if ((h->TouchOn || fallback) && h->Mouse)",
                 "            if (h->TouchOn && h->Mouse)"),
            ], included_source="i2chid.c")
            check_mutants(sources, opts, name, "Legacy I2C pad activity", "FAIL legacy I2C PTP down", [
                ("omit report epoch", "        PtpReportEpoch(h->Ptp, B, n, h->Mouse, epoch);",
                 "        PtpReport(h->Ptp, B, n, h->Mouse);"),
            ], included_source="i2chid.c")
            check_mutants(sources, opts, name, "I2C composite keyboard",
                          "FAIL composite report: boot bytes reach the keyboard handle", [
                ("route boot bytes to the mouse", "HidExtReport(h->Kbd, boot, 8);",
                 "HidExtReport(h->Mouse, boot, 8);"),
            ], included_source="i2chid.c")
            check_mutants(sources, opts, name, "I2C keyboard lost", "FAIL lost keyboard", [
                ("never release on failed reads", "if (++h->Errors == KBD_RELEASE_ERRORS) ReleaseKeys(h);",
                 "++h->Errors;"),
                ("release on the first failed read", "if (++h->Errors == KBD_RELEASE_ERRORS) ReleaseKeys(h);",
                 "h->Errors++;\n    ReleaseKeys(h);"),
                ("broken frames do not count", "        ReadFailed(h);\n        return;\n    }\n    h->Errors = 0;",
                 "        h->Errors++;\n        return;\n    }\n    h->Errors = 0;"),
                ("an absent controller keeps keys down", "if (h->Errors < KBD_RELEASE_ERRORS) ReadFailed(h);",
                 "(void)0;"),
                ("pending transfer failures do not count",
                 "ReadFailed(h);\n        }\n        if (h->TouchModeAttempts) continue;",
                 "h->Errors++;\n        }\n        if (h->TouchModeAttempts) continue;"),
            ], included_source="i2chid.c")
            check_mutants(sources, opts, name, "I2C keyboard reset", "FAIL keyboard reset", [
                ("reset completion keeps keys down", "        ReleaseKeys(h);\n        if (h->TouchOn\n",
                 "        if (h->TouchOn\n"),
                ("signalled reset keeps keys down", "if (h->Signalled) ReleaseKeys(h);", "(void)0;"),
                ("every empty read releases", "if (h->Signalled) ReleaseKeys(h);", "ReleaseKeys(h);"),
            ], included_source="i2chid.c")
            check_mutants(sources, opts, name, "I2C HID", "FAIL ", i2c_hid_mutants,
                          included_source="i2chid.c")
            check_mutants(sources, opts, name, "I2C HID LED command", "FAIL LED command",
                          i2c_led_command_mutants, included_source="i2chid.c")
        if name == "ti2cquirk" and passed:
            check_mutants(sources, opts, name, "I2C quirks", "FAIL quirk", [
                ("no lookup", "h->Quirks = i2cq_lookup(h->Vid, h->Pid);", "h->Quirks = 0;"),
                ("poll a reset that has no answer", "(h->Quirks & I2CQ_NO_IRQ_AFTER_RESET)) {",
                 "(h->Quirks & I2CQ_NO_IRQ_AFTER_RESET) && 0) {"),
                ("keep the oversized length", "(h->Quirks & I2CQ_BAD_INPUT_SIZE)) n = Len;",
                 "(h->Quirks & I2CQ_BAD_INPUT_SIZE)) n = n;"),
                ("clamp for every device", "(h->Quirks & I2CQ_BAD_INPUT_SIZE)) n = Len;",
                 "1) n = Len;"),
                ("sleep anyway", "if (h->Stopping || !(h->Quirks & I2CQ_NO_SLEEP_ON_SUSPEND)) Command",
                 "Command"),
                ("no resume delay", "OsSleepMs(plan.resume_delay_ms);", "(void)plan;"),
            ], included_source="i2chid.c")
        if name == "tsmbstick" and passed:
            check_mutants(sources, opts, name, "SMBus F03 pad", "FAIL stick:", smb_stick_mutants,
                          included_source="smbtp.c")
        if name == "tsmblostnt" and passed:
            check_mutants(sources, opts, name, "SMBus lost transfers", "FAIL ", smb_lost_mutants,
                          included_source="smbtp.c")
        if name == "tsmbtp" and passed:
            check_mutants(sources, opts, name, "SMBus RMI4 decoder", "FAIL rmi:", smb_rmi_mutants,
                          result_name="smbtp")
            check_mutants(sources, opts, name, "SMBus ELAN decoder", "FAIL elan:", smb_elan_mutants,
                          result_name="smbtp")
            check_mutants(sources, opts, name, "SMBus RMI4 protocol", "FAIL rmi poll:",
                          smb_rmi_protocol_mutants, result_name="smbtp", included_source="smbtp.c")
            check_mutants(sources, opts, name, "SMBus ELAN protocol", "FAIL elan report:",
                          smb_elan_protocol_mutants, result_name="smbtp", included_source="smbtp.c")


def run_tleg(touch, probe_dir):
    guest_leg = (touch / "test/guest/TLEG.CMD").read_text(encoding="ascii")
    auto_trace = tleg_phase_trace(guest_leg, "ph2")
    translate_trace = tleg_phase_trace(guest_leg, "ph3")
    step("TLEG control runs after translate refresh",
         auto_trace == [] and translate_trace == ["setting", "refresh", "control"],
         "auto %r, translate %r" % (auto_trace, translate_trace))
    refresh = r'"%XP%\TDEVINST.EXE" "USB\VID_1209&PID_0005"'
    altered = guest_leg.replace(refresh + " >", refresh + ' "extra.inf" "extra" >')
    trace = tleg_phase_trace(altered, "ph3")
    step("TLEG rejects extra translate refresh arguments",
         altered != guest_leg and trace == ["setting", "control"], repr(trace))
    for label, replacement in (("commented", "rem call :control"),
                               ("skipped", "goto off\ncall :control")):
        altered = guest_leg.replace("\ncall :control\n", "\n" + replacement + "\n")
        trace = tleg_phase_trace(altered, "ph3")
        step("TLEG rejects " + label + " control call",
             altered != guest_leg and trace == ["setting", "refresh"], repr(trace))
    leg_stub = probe_dir / "rdcprobe.exe"
    result = run([cl, "/nologo", "/W3", "/WX", "/MT", touch / "test/tlegprobe.c",
                  "/Fe" + str(leg_stub), "/link", "/SUBSYSTEM:WINDOWS",
                  "/ENTRY:mainCRTStartup"], harness_env(), probe_dir)
    step("build TLEG probe stub", result.returncode == 0,
         "" if result.returncode == 0 else (result.stdout + result.stderr).strip())
    if result.returncode == 0:
        tleg_readings(guest_leg, probe_dir)


def run_stick_registry():
    env = kernel_env()
    env["LIB"] = os.path.join(vc98, "Lib")
    flags = [flag for flag in nt_build.flags if flag != "/c"] + ["-D_BLDR_"]
    includes = [stage_src, *nt_build.include_dirs(build_paths), Path(ntddk) / "inc"]
    opts = [part for include in includes for part in ("-I", str(include))]
    wdm = ["-DUSB_WDM"]
    for name, image, source, defines, mutants in (
            ("trdcf03", "smb", "rdcf03", [], f03_mark_mutants), ("trdcf03_wdm", "smb", "rdcf03", wdm, ()),
            ("trdcset_ps2", "ps2", "rdchset", [], unset_mutants), ("trdcset_ps2_wdm", "ps2", "rdchset", wdm, ()),
            ("trdcset_smb", "smb", "rdchset", [], ()), ("trdcset_smb_wdm", "smb", "rdchset", wdm, pinch_reload_mutants)):
        fixture = os.path.join(test_dir, "trdcf03.c" if source == "rdcf03" else "trdcset.c")
        directory = Path(build_dir) / name
        directory.mkdir()
        nt_build.write_version_header(next(i for i in nt_build.IMAGES if i.function == image), directory)
        defines = [*defines, "-I", str(directory), "-DRDC_SET_IMAGE=RDC_SET_IMAGE_" + image.upper()]
        exe = str(directory / (name + ".exe"))
        result = run([cl, *flags, *defines, *opts, fixture, "/Fe" + exe, "/link", "/OPT:REF"], env, directory)
        ok = result.returncode == 0
        step("build " + name, ok, short((result.stdout + result.stderr).splitlines(), "error"))
        if ok and run_test(name, exe) and mutants:
            check_mutants([fixture], [*defines, *opts], name, name, "FAIL ", mutants,
                          result_name=name.partition("_")[0],
                          included_source=os.path.join(host_dir, source + ".c"), flags=flags, env=env)


def run_legacy_smbus():
    directory = Path(build_dir) / "tsmblegacy"
    directory.mkdir()
    exe = directory / "tsmblegacy.exe"
    env = kernel_env()
    env["LIB"] = os.path.join(vc98, "Lib")
    sources = [
        Path(host_dir) / "test/tsmblegacy.c",
        Path(host_dir) / "platsmb.c",
        Path(stage_src) / "smbus.c",
        build_paths.platform_file("src/common/smbus/plat_smb_bus.c"),
    ]
    flags = [flag for flag in nt_build.flags if flag != "/c"]
    flags += ["-D_BLDR_", "-DPLAT_SMB_LEGACY", "-DPLAT_SMB_ONLY"]
    includes = [stage_src, *nt_build.include_dirs(build_paths), Path(ntddk) / "inc"]
    for include in includes:
        flags += ["-I", include]
    result = run([cl, *flags, *sources, "/Fe" + str(exe), "/link", "/OPT:REF"],
                 env, directory)
    ok = result.returncode == 0 and exe.is_file()
    step("build tsmblegacy", ok, short((result.stdout + result.stderr).splitlines(), "error"))
    if ok:
        run_test("tsmblegacy", exe)
        for scenario in ("2413", "2423", "2443", "2483", "piix4", "fch",
                         "latch", "aux", "rollback", "report-restore", "report-lost",
                         "pm-disabled", "pm-lost",
                         "clock", "late", "kill", "held"):
            run_test("tsmblegacy " + scenario, exe, scenario)



def check_legacy_lock_imports(build_paths, image):
    source_path = nt_build.source_path
    original = source_path(build_paths, *image.entry).read_text(encoding="ascii")
    declaration = "static LONG References;"
    call_site = "    NtInputRegisterOps(&InputOps);"
    if any(original.count(anchor) != 1 for anchor in (declaration, call_site)):
        step("legacy lock import fixtures", False, "source patterns must match once")
        return

    cases = (
        ("KeInitializeMutex", "static KMUTEX TestMutex;",
         "KeInitializeMutex(&TestMutex, 0);"),
        ("KeInitializeMutant", "NTKERNELAPI VOID NTAPI KeInitializeMutant(PKMUTANT, BOOLEAN);\n"
         "static KMUTANT TestMutant;", "KeInitializeMutant(&TestMutant, FALSE);"),
        ("ExInitializeResource", "#undef ExInitializeResource\n"
         "NTKERNELAPI NTSTATUS NTAPI ExInitializeResource(PERESOURCE);\n"
         "static ERESOURCE TestResource;", "ExInitializeResource(&TestResource);"),
        ("ExConvertExclusiveToSharedLite", "static ERESOURCE TestResource;",
         "ExConvertExclusiveToSharedLite(&TestResource);"),
        ("FsRtlAllocateResource", "NTKERNELAPI PERESOURCE NTAPI FsRtlAllocateResource(VOID);",
         "FsRtlAllocateResource();"),
    )
    for symbol, declarations, call in cases:
        name = "legacy lock import " + symbol
        with TemporaryDirectory(prefix="legacy-lock-", dir=build_dir) as directory:
            directory = Path(directory)
            source = directory / image.entry[1]
            output = directory / "output"
            source.write_text(original.replace(declaration, declarations + "\n" + declaration)
                              .replace(call_site, "    " + call + "\n" + call_site), encoding="ascii")

            def lock_source(paths, folder, name):
                if (folder, name) == image.entry:
                    return source
                return source_path(paths, folder, name)

            fixpe = Path(nt_build.fixpe_py)
            if symbol == "ExConvertExclusiveToSharedLite":
                # NT 3.1 exports only the unsuffixed name, which the kit cannot link.
                # Admit Lite in the fixture lists so the post-link guard sees it.
                fixture = directory / "build"
                shutil.copytree(fixpe.parent, fixture)
                fixpe = fixture / fixpe.name
                for version in ("nt31rtm", "nt31"):
                    with (fixture / version / "ntoskrnl.exp").open("a", encoding="ascii") as exports:
                        exports.write("\n" + symbol + "\n")

            with patch.multiple(nt_build, source_path=lock_source, fixpe_py=fixpe):
                try:
                    nt_build.build_image(build_paths, image, output)
                except SystemExit as error:
                    detail = str(error)
                    removed = not (output / image.output).exists()
                    step(name, detail == "%s: imports %s" % (image.output, symbol) and removed,
                         detail if removed else detail + " (output remains)")
                else:
                    step(name, False, "build accepted " + symbol)


def check_legacy_mmio(build_paths):
    step(mmio_width.NAME, *mmio_width.check(build_paths, build_dir))
    fixtures = (
        ("platform", build_paths.platform_file("src/common/smbus/plat_smb_bus.c"),
         "platform/src/common/smbus/plat_smb_bus.c"),
        ("winhid", build_paths.resolve("src/host/nt/platsmb.c"), "src/nt/platsmb.c"),
    )
    narrowed_read = b"""
ULONG MmioWidthFixture(void *Address)
{
    return (UCHAR)*(volatile ULONG *)Address;
}
"""
    # Use the private build inputs so each fixture follows the normal image
    # source resolution and keeps the same quoted includes.
    originals = {path: path.read_bytes() for _, path, _ in fixtures}
    try:
        for path, original in originals.items():
            path.write_bytes(original + b"\n" + narrowed_read)
        ok, detail = mmio_width.check(build_paths, build_dir)
    finally:
        for path, original in originals.items():
            path.write_bytes(original)
    for owner, _, path in fixtures:
        diagnostic = re.search(
            rf"(?m)^  {re.escape(path)} \(rdcsmb\): MmioWidthFixture preprocessed line "
            r"[^\n]*\b(?:BYTE|WORD) PTR\b", detail)
        step("MMIO width mutant " + owner, not ok and diagnostic is not None,
             diagnostic.group().strip() if diagnostic else detail)


def run_legacy_builds(build_paths):
    check_legacy_mmio(build_paths)
    legacy_output = Path(build_dir) / "legacy-images"
    for image in nt_build.IMAGES:
        try:
            nt_build.build_image(build_paths, image, legacy_output)
        except (OSError, SystemExit) as error:
            step("link map " + image.name, False, str(error))
        else:
            step("link map " + image.name, True)
            with pefile.PE(str(legacy_output / image.output), fast_load=True) as pe:
                header = pe.OPTIONAL_HEADER
                step("alignment " + image.output,
                     min(header.SectionAlignment, header.FileAlignment) >= 0x200,
                     "section 0x%x, file 0x%x" % (header.SectionAlignment, header.FileAlignment))
                version = (header.MajorOperatingSystemVersion, header.MinorOperatingSystemVersion)
                step("OS version " + image.output, version == (3, 10),
                     "%d.%d" % version)
                pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])
                version = (header.MajorSubsystemVersion, header.MinorSubsystemVersion)
                step("subsystem version " + image.output, version == (3, 10),
                     "%d.%d" % version)
                step("no kernel lock imports " + image.output,
                     all(not nt_build.LOCK_IMPORT.fullmatch(entry.name)
                         for dll in pe.DIRECTORY_ENTRY_IMPORT if dll.dll.lower() == b"ntoskrnl.exe"
                         for entry in dll.imports if entry.name))


    check_legacy_lock_imports(build_paths, next(image for image in nt_build.IMAGES
                                               if image.name == "rdcps2"))

    # Run the real link and fixpe with the old alignment in a scratch output.
    legacy_build = Path(nt_build.__file__)
    old_link, count = re.subn(r'"/align:0x[0-9a-f]+"', '"/align:0x20"',
                              legacy_build.read_text(encoding="ascii"))
    if count != 1:
        step("legacy alignment mutant", False, "could not locate the linker option")
    else:
        mutant = dict(vars(nt_build))
        exec(compile(old_link, str(legacy_build), "exec"), mutant)
        image = next(image for image in mutant["IMAGES"] if image.name == "rdcps2")
        try:
            mutant["build_image"](build_paths, image, Path(build_dir) / "legacy-low-alignment")
        except SystemExit as error:
            detail = str(error)
            step("legacy alignment mutant", detail ==
                 "rdcps2.sys: section alignment 0x20, file alignment 0x20 (minimum 0x200)", detail)
        else:
            step("legacy alignment mutant", False, "build accepted /align:0x20")

    # The old linker lowers both fields together. Vary the finished header
    # in memory to exercise each rejection without changing the linked file.
    image = next(image for image in nt_build.IMAGES if image.name == "rdcps2")
    read_pe = pefile.PE.__init__
    for field, section, file_alignment in (("SectionAlignment", 0x20, 0x200),
                                           ("FileAlignment", 0x200, 0x20)):
        def read_low_alignment(pe, path, **kwargs):
            read_pe(pe, path, **kwargs)
            assert pe.OPTIONAL_HEADER.CheckSum == pe.generate_checksum(), "alignment read before fixpe"
            setattr(pe.OPTIONAL_HEADER, field, 0x20)

        name = "legacy low " + field
        with patch.object(pefile.PE, "__init__", read_low_alignment):
            try:
                nt_build.build_image(build_paths, image, Path(build_dir) / "legacy-field-alignment")
            except SystemExit as error:
                detail = str(error)
                step(name, detail == ("%s: section alignment 0x%x, file alignment 0x%x (minimum 0x200)"
                                      % (image.output, section, file_alignment)), detail)
            else:
                step(name, False, "build accepted the low alignment")

    # Relink with each version raised separately to check the guard and cleanup.
    for label, option, field in (("OS", "/osversion:", "operating system"),
                                 ("subsystem", "/subsystem:native,", "subsystem")):
        name = "legacy " + label + " version mutant"
        high_version, count = re.subn(re.escape('"' + option + '3.10"'),
                                     '"' + option + '4.0"', legacy_build.read_text(encoding="ascii"))
        if count != 1:
            step(name, False, "could not locate the linker option")
            continue
        mutant = dict(vars(nt_build))
        exec(compile(high_version, str(legacy_build), "exec"), mutant)
        image = next(image for image in mutant["IMAGES"] if image.name == "rdcps2")
        output = Path(build_dir) / ("legacy-high-" + label.lower() + "-version")
        try:
            mutant["build_image"](build_paths, image, output)
        except SystemExit as error:
            detail = str(error)
            step(name, detail == ("rdcps2.sys: %s version 4.0 (maximum 3.10)" % field) and
                 not (output / image.output).exists(), detail)
        else:
            step(name, False, "build accepted " + option + "4.0")


parser = argparse.ArgumentParser(description="Build and test the NT input images.")
platform_argument(parser)
if not os.environ.get("PLATFORMDIR"):
    parser.set_defaults(platform_dir=Path(root).parent / "plat-dev")
selection = parser.add_mutually_exclusive_group()
selection.add_argument("--ps2-only", action="store_true", help="run the PS/2 module fixtures")
selection.add_argument("--hid-only", action="store_true", help="run the HID module fixtures")
selection.add_argument("--smbus-only", action="store_true", help="run the NT SMBus fixtures")
selection.add_argument("--tleg-only", action="store_true", help="run the touch guest batch fixtures")
selection.add_argument("--legacy-only", action="store_true", help="run the legacy NT build checks")
args = parser.parse_args()
if args.tleg_only:
    run_tleg(source_root / "src/wdm", Path(build_dir))
    sys.exit(int(bool(fails)))
paths = checked_platform(args.platform_dir)
step("platform pin", True)
# checked_platform checks the usbinput.h declarations before staging.
step("usbinput.h fork", True)
# Keep the pin checks on the real checkout and compile from its private copy.
build_paths = copy(paths)
build_paths.directory = Path(build_dir) / "platform"
for path in sorted(paths.references):
    destination = build_paths.directory / path
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(paths.platform_file(path), destination)
stage_files(build_paths, stage=stage_output)
step("stage", True)
if args.legacy_only:
    run_legacy_builds(build_paths)
    sys.exit(int(bool(fails)))
if args.ps2_only:
    for name, srcs, opts in tests:
        if name in ("tps2pad", "talpsmodel", "ttpoint", "ttpstart", "ttpguest", "tps2give"):
            sources = [os.path.join(stage_root, source) for source in srcs]
            if run_module(name, sources, opts):
                check_ps2_mutants(name, sources, opts)
    sys.exit(int(bool(fails)))

if args.hid_only:
    write_touch_descriptor()
    hid_tests = {"ti2cpm", "tptp", "tptp_wdm", "thidin", "thidin_wdm", "ti2cstatus", "tsmbpm_pinch"}
    run_module_tests(test for test in tests if test[0] in hid_tests)
    sys.exit(int(bool(fails)))

if args.smbus_only:
    run_module_tests(test for test in tests if test[0].startswith("tsmb"))
    run_legacy_smbus()
    run_stick_registry()
    sys.exit(int(bool(fails)))

keyboard_port = Path(host_dir) / "ntinput.c"
logcheck = Path(root) / "src/vxd/test/logcheck.py"
result = run([sys.executable, "-B", logcheck, "nt-keyboard", keyboard_port], os.environ, root)
step("NT keyboard data check", result.returncode == 0, result.stderr.strip())
with TemporaryDirectory(dir=temp_dir) as directory:
    planted = Path(directory) / keyboard_port.name
    source = keyboard_port.read_text(encoding="ascii")
    call = "        data[i].MakeCode = Events[i].MakeCode;"
    planted.write_text(source.replace(call, '        UsbLog(1, "scan %x", Events[i].MakeCode);\n' + call, 1),
                       encoding="ascii")
    result = run([sys.executable, "-B", logcheck, "nt-keyboard", planted], os.environ, root)
    detail = (result.stdout + result.stderr).strip()
    step("NT keyboard planted scan log", result.returncode != 0 and
         "UsbLog in keyboard path must use literal text only" in detail, detail)

setup_check = Path(root) / "scripts/check_setup.py"
result = run([sys.executable, "-B", setup_check], os.environ, root)
step("NT Setup source checks", result.returncode == 0, (result.stdout + result.stderr).strip())

names_check = Path(root) / "scripts/check_names.py"
result = run([sys.executable, "-B", names_check], os.environ, root)
step("names check", result.returncode == 0, (result.stdout + result.stderr).strip())
with TemporaryDirectory(prefix="guest-names-", dir=temp_dir) as directory:
    fixture = Path(directory)
    (fixture / "src/nt/inf").mkdir(parents=True)
    (fixture / "src/include").mkdir()
    shutil.copyfile(Path(root) / "src/include/rdchver.h", fixture / "src/include/rdchver.h")
    script = fixture / "tests/guests/i2c-readings/ILEG.CMD"
    script.parent.mkdir(parents=True)
    script.write_bytes(b'call :child keyboard "RDCHIDI\\Keyboard" RDCHIDK.INF\r\n'
                       b'call :child parent "PLATI2C\\HID" RDCHIDI.INF\r\n')
    command = [sys.executable, "-B", names_check, "--root", fixture]
    result = run(command, os.environ, root)
    step("names guest platform child accepted", result.returncode == 0,
         (result.stdout + result.stderr).strip())
    script.write_bytes(script.read_bytes().replace(b"RDCHIDI\\Keyboard", b"PLATHIDI\\Keyboard"))
    result = run(command, os.environ, root)
    step("names retired guest child", result.returncode == 1 and
         result.stdout.strip() == "tests/guests/i2c-readings/ILEG.CMD: retired name plathidi",
         f"exit {result.returncode}: {(result.stdout + result.stderr).strip()}")
    script.unlink()
    judge = fixture / "tests/guests/rdchid-readings/judge.py"
    judge.parent.mkdir(parents=True)
    judge.write_text("SERVICES = ('rdcps2', 'platps2', 'platsmb', 'plathidi')\n", encoding="ascii")
    result = run(command, os.environ, root)
    step("names platform services in the RDCHCF32 judge", result.returncode == 0,
         (result.stdout + result.stderr).strip())
    judge.write_text("SERVICES = ('platps2', 'platsmou')\n", encoding="ascii")
    result = run(command, os.environ, root)
    step("names other retired name in the RDCHCF32 judge", result.returncode == 1 and
         result.stdout.strip() == "tests/guests/rdchid-readings/judge.py: retired name platsmou",
         f"exit {result.returncode}: {(result.stdout + result.stderr).strip()}")
    other = fixture / "tests/guests/i2c-readings/judge.py"
    other.write_text("SERVICES = ('platps2',)\n", encoding="ascii")
    judge.unlink()
    result = run(command, os.environ, root)
    step("names platform service outside the RDCHCF32 judge", result.returncode == 1 and
         result.stdout.strip() == "tests/guests/i2c-readings/judge.py: retired name platps2",
         f"exit {result.returncode}: {(result.stdout + result.stderr).strip()}")
    other.unlink()
    second = fixture / "src/second.h"
    second.write_text('#define OTHER_SETUP_VERSION "9.8.7.6"\n', encoding="ascii")
    result = run(command, os.environ, root)
    step("names second product version", result.returncode == 1 and
         result.stdout.strip() == "src/second.h: second copy of the product version; use src/include/rdchver.h",
         f"exit {result.returncode}: {(result.stdout + result.stderr).strip()}")
    second.unlink()
    resource = fixture / "src/second.rc"
    resource.write_text("PRODUCTVERSION PLAT_FILE_VERSION\n", encoding="ascii")
    result = run(command, os.environ, root)
    step("names resource with its own product version", result.returncode == 1 and
         result.stdout.strip() == "src/second.rc: the product version does not come from src/include/rdchver.h",
         f"exit {result.returncode}: {(result.stdout + result.stderr).strip()}")
    resource.unlink()

log_keys_check = Path(root) / "scripts/check_log_keys.py"
result = run([sys.executable, "-B", log_keys_check, "--platform-dir", paths.directory],
             os.environ, root)
step("keyboard log check", result.returncode == 0, (result.stdout + result.stderr).strip())

ntps2_source = (source_root / "src/nt/ps2/ntps2.c").read_text(encoding="ascii")
controller_line = re.search(r'UsbLog\(LOG_INFO, "ps2: controller [^;]+;', ntps2_source)
step("NT PS/2 startup omits the command byte", controller_line is not None and
     not re.search(r"\bccb\b", controller_line[0], re.I))
step("NT PS/2 startup omits the aux test verdict", controller_line is not None and
     "aux test" not in controller_line[0])

with TemporaryDirectory(prefix="log-keys-", dir=temp_dir) as directory:
    fixture = Path(directory)
    # The planted trees hold no collector: the log argument rules only.
    command = [sys.executable, "-B", log_keys_check, "--root", fixture, "--no-structure"]
    strict_paths = (
        "src/core/hid/nt/hidin.c", "src/core/i2chid/nt/i2chid.c",
        "src/nt/ntinput.c", "src/nt/ps2/ntps2.c",
        "src/nt/wdm/wdmhidi.c", "src/nt/wdm/wdmsmb.c",
        "src/core/engine/nt/ptp.c",
        "src/win32/rdchmon/rdchmon.c", "src/win32/rdchmon/monlogic.c",
        "src/vxd/sertouch.c", "src/vxd/vxddiag.c",
        "src/nt/img_tser.c", "src/nt/twntser.c", "src/nt/tserhost.h",
        "src/core/touch/core/twser.c", "src/win32/sertouch.c",
        "src/win32/rdchmon/monserial.c",
        "src/core/hid/hidkeyboard.c", "src/core/hid/hidwalk.c",
    )
    for name in strict_paths:
        path = fixture / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("", encoding="ascii")
    (fixture / strict_paths[0]).write_text(
        'void f(void) {\n'
        '    /* UsbLog(LOG_TRACE, "key %x", scan_code); */\n'
        '    HID_LOG(LOG_TRACE,\n'
        '            (HID_LOG_BUFFER "kbd report, length (%u)\\n", Len));\n'
        '}\n', encoding="ascii")
    result = run(command, os.environ, root)
    step("keyboard log planted clean", result.returncode == 0, (result.stdout + result.stderr).strip())

    for label, name, call in (
        ("HID report", strict_paths[0],
         'UsbLog(LOG_TRACE, "kbd report %02x %02x %02x at %u ms\\n", cur[0], cur[2], cur[3], OsTimeMs());'),
        ("typematic", strict_paths[0],
         'UsbLog(LOG_TRACE, "typematic %02x at %u ms\\n", RepCode, now);'),
        ("I2C report", strict_paths[1],
         'UsbLog(LOG_TRACE, "i2c: %s report %02x %02x %02x %02x (%u)\\n",\n'
         '           h->Name, B[0], n > 1 ? B[1] : 0, n > 2 ? B[2] : 0, n > 3 ? B[3] : 0, n);'),
        ("PS/2 self test", strict_paths[3],
         'UsbLog(LOG_INFO, "ps2: keyboard self test %x\\n", r);'),
        ("PS/2 command byte", strict_paths[3],
         'UsbLog(LOG_INFO, "ps2: controller ccb %02x\\n", ccb);'),
        ("PS/2 aux test reply", strict_paths[3],
         'UsbLog(LOG_INFO, "ps2: aux test %d\\n", t);'),
        ("MakeCode", strict_paths[2], 'HidLog(1, "scan %x", Events[i].MakeCode);'),
        ("local copy", strict_paths[6],
         'UCHAR value = report[0];\nHID_LOG(RDCH_LEVEL_DIAG,\n'
         '        (HID_LOG_BUFFER "value %u", (unsigned)value));'),
        ("9x report bytes", strict_paths[9],
         'u8 sample = report.data[0];\n'
         'HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "%02x", sample));'),
        ("raw report", "src/raw.c", 'OsLogStr((const char *)reportBuffer);'),
        ("debug scan code", "src/raw.c", 'DBG("scan %x", scan_code);'),
        ("debug tuple", "src/raw.c", 'KdPrintEx((0, 0, "scan %x", ScanCode));'),
        ("DOS report", "src/raw.c", 'kprintf("report %x", frame[0]);'),
        ("snapshot report", "src/raw.c", 'hid_diag_report(1, KeyData, sizeof(KeyData));'),
        ("dynamic format", strict_paths[0], 'DbgPrint((const char *)cur);'),
        ("sink pointer", strict_paths[0],
         'void (*sink)(ULONG, const char *, ...) = UsbLog; sink(4, "%x", cur[2]);'),
    ):
        path = fixture / name
        original = path.read_bytes() if path.exists() else b""
        path.write_text("void f(void) {\n" + call + "\n}\n", encoding="ascii")
        result = run(command, os.environ, root)
        detail = (result.stdout + result.stderr).strip()
        line = 3 if label in ("local copy", "9x report bytes") else 2
        step("keyboard log planted " + label, result.returncode == 1 and
             f"{name}:{line}:" in detail, detail)
        path.write_bytes(original)

    for filename, sink, call in (
        ("rdchmon.c", "OutputDebugStringA", "OutputDebugStringA(text);"),
        ("monlogic.c", "OutputDebugStringW", "OutputDebugStringW(text);"),
        ("monlogic.c", "OutputDebugString", "OutputDebugString(text);"),
        ("rdchmon.c", "WriteFile", "WriteFile(file, text, sizeof(text), &written, NULL);"),
        ("monlogic.c", "WriteFileEx", "WriteFileEx(file, text, sizeof(text), &overlap, done);"),
    ):
        name = "src/win32/rdchmon/" + filename
        path = fixture / name
        path.write_text("void f(void) {\n"
                        "    TCHAR text[] = { (TCHAR)event->vkCode, 0 };\n"
                        "    " + call + "\n}\n", encoding="ascii")
        result = run(command, os.environ, root)
        detail = (result.stdout + result.stderr).strip()
        step("keyboard log planted RDCHMON " + sink, result.returncode == 1 and
             f"{name}:3: {sink}: unreviewed log argument text" in detail, detail)
        path.write_text("", encoding="ascii")

    for name in (strict_paths[6], *strict_paths[-2:]):
        path = fixture / name
        path.unlink()
        result = run(command, os.environ, root)
        detail = (result.stdout + result.stderr).strip()
        step("keyboard log missing " + path.name, result.returncode == 1 and
             f"{name}:1:" in detail, detail)
        path.write_text("", encoding="ascii")

    platform = fixture / "platform"
    platform.mkdir()
    manifest = fixture / "src/include/platform-files.txt"
    manifest.parent.mkdir()
    manifest.write_text("host.c\n", encoding="ascii")
    (platform / "host.c").write_text('void f(void) { DbgPrint("key %x", MakeCode); }\n',
                                     encoding="ascii")
    result = run([*command, "--platform-dir", platform], os.environ, root)
    detail = (result.stdout + result.stderr).strip()
    step("keyboard log planted platform", result.returncode == 1 and
         "host.c:1:" in detail, detail)

settings_check = Path(root) / "scripts/check_settings.py"
result = run([sys.executable, "-B", settings_check], os.environ, root)
step("settings check", result.returncode == 0, result.stderr.strip())
if result.stdout:
    print(result.stdout.rstrip())

with TemporaryDirectory(prefix="rdchset-", dir=temp_dir) as directory:
    fixture = Path(directory)
    shutil.copytree(source_root / "src/include", fixture / "src/include")
    for dirname in ("src/nt", "src/core"):
        shutil.copytree(Path(root) / dirname, fixture / dirname,
                        ignore=shutil.ignore_patterns("test", "__pycache__"))
    for name in ("src/win32/sertouch.c", "src/win32/rdchmon/monserial.c"):
        target = fixture / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(Path(root) / name, target)
    shutil.copytree(Path(root) / "docs/using", fixture / "docs/using")
    settings_doc = fixture / "docs/using/nt-settings.md"
    child_inf = fixture / "src/nt/inf/RDCHIDK.INF"
    original = child_inf.read_bytes()
    child_inf.write_bytes(re.sub(rb"^HKR,Parameters,I2cHid,[^\r]+\r\n", b"", original, flags=re.M))
    command = [sys.executable, "-B", settings_check, "--root", fixture]
    strict = run(command, os.environ, root)
    report = run([*command, "--report-missing"], os.environ, root)
    step("settings missing INF",
         strict.returncode == 1 and report.returncode == 0
         and strict.stdout.strip() == report.stdout.strip() == "RDCHIDK.INF unwritten: I2cHid",
         (strict.stdout + strict.stderr + report.stderr).strip())
    child_inf.write_bytes(original)
    inf = fixture / "src/nt/inf/RDCHIDI.INF"
    text = inf.read_bytes()
    inf.write_bytes(text.replace(b"[RDCHIDI.Settings]\r\n",
                                 b"[RDCHIDI.Settings]\r\n"
                                 b"HKR,Parameters,PlantedBadValue,0x00010003,1\r\n"
                                 b"HKR,Parameters,Ps2Touchpad,0x00010003,1\r\n", 1))
    result = run(command, os.environ, root)
    step("settings bad INF", result.returncode == 1
         and "unknown Parameters value PlantedBadValue" in result.stderr
         and "Ps2Touchpad does not belong to hidi" in result.stderr,
         result.stderr.strip())
    inf.write_bytes(text)
    # Record 0027, section 9: the installer writes each Stick row as not set.
    for path, before, after in (
            (fixture / "src/nt/inf/RDCPS2.INF", b"HKR,Parameters,StickSpeed,0x00010003,0xffffffff",
             b"HKR,Parameters,StickSpeed,0x00010003,97"),
            (fixture / "src/nt/inf/RDCPS2.REG", b'"StickJenks"=dword:ffffffff', b'"StickJenks"=dword:00000087'),
            (fixture / "src/nt/inf/RDCPS2.INI", b"StickTwoHand = REG_DWORD 0xffffffff",
             b"StickTwoHand = REG_DWORD 0x00000000")):
        planted = path.read_bytes()
        path.write_bytes(planted.replace(before, after, 1))
        result = run(command, os.environ, root)
        step("settings real value for an unset row in " + path.name,
             before in planted and result.returncode == 1 and
             f"{path.name}:" in result.stderr and "must be written 0xFFFFFFFF" in result.stderr,
             result.stderr.strip())
        path.write_bytes(planted)
    for path, before, after, expected in (
            (fixture / "src/include/rdchset.tsv", b"StickSpeed\tdword\tunset\t0\t255",
             b"StickSpeed\tdword\tunset\t0\t0xFFFFFFFF", "StickSpeed: default unset needs"),
            (fixture / "src/nt/ps2/ntps2.c", b"TpHostSettings(s, StickConfig, NULL);", b"(void)s;",
             "StickSpeed has no RdcGetConfig call in ps2")):
        planted = path.read_bytes()
        path.write_bytes(planted.replace(before, after, 1))
        result = run(command, os.environ, root)
        step("settings " + expected, before in planted and result.returncode == 1 and expected in result.stderr,
             result.stderr.strip())
        path.write_bytes(planted)

    table = fixture / "src/include/rdchset.tsv"
    rows = table.read_bytes()
    plain = b"MouseInvertWheel\tdword\t0\t0\t1\tnt3,nt4,w2k-7\tps2,smb,hidi"
    qualified = plain.replace(b"w2k-7", b"w2k-7(smb,hidi)")
    table.write_bytes(rows.replace(plain, qualified, 1))
    # The row's images are in the header the drivers include.
    generator = Path(root) / "src/include/gen_rdchset.py"
    header = table.with_name("rdchset.h")
    header_text = header.read_bytes()
    run([sys.executable, "-B", generator, "--include", table.parent], os.environ, root)
    child_inf.write_bytes(re.sub(rb"^HKR,Parameters,MouseInvertWheel,[^\r]+\r\n", b"",
                               original, flags=re.M))
    ps2_inf = fixture / "src/nt/inf/RDCPS2.INF"
    ps2_text = ps2_inf.read_bytes()
    ps2_invert = b"HKR,Parameters,MouseInvertWheel,0x00010003,0\r\n"
    ps2_clean = ps2_text.replace(ps2_invert, b"", 1)
    ps2_inf.write_bytes(ps2_clean.replace(b"HKR,Parameters,TouchpadTap,",
                                          ps2_invert + b"HKR,Parameters,TouchpadTap,", 1))
    result = run(command, os.environ, root)
    step("settings qualified INF coverage", plain in rows and result.returncode == 1
         and result.stdout.strip() == "RDCHIDK.INF unwritten: MouseInvertWheel"
         and re.fullmatch(r"RDCPS2.INF:\d+: MouseInvertWheel is not read by ps2 on Windows 2000 to 7",
                          result.stderr.strip()),
         (result.stdout + result.stderr).strip())
    child_inf.write_bytes(original)
    ps2_inf.write_bytes(ps2_clean)
    result = run(command, os.environ, root)
    step("settings qualified INF accepted", result.returncode == 0,
         (result.stdout + result.stderr).strip())
    ps2_inf.write_bytes(ps2_text)
    header.write_bytes(header_text)
    generate = [sys.executable, "-B", generator, "--check", "--include", table.parent]
    for label, image, message in (
        ("unknown", "other", "unknown w2k-7 image other"),
        ("outside NT images", "smb", "w2k-7 image smb is outside nt_images"),
    ):
        planted = re.sub(rb"^(DisableKeyboard\t[^\r\n]*w2k-7)(?:\([^)]+\))?(?=\t)",
                         rb"\g<1>(" + image.encode("ascii") + b")", rows, flags=re.M)
        table.write_bytes(planted)
        for tool, args in (("generator", generate), ("checker", command)):
            result = run(args, os.environ, root)
            detail = (result.stdout + result.stderr).strip()
            step("settings " + tool + " " + label, planted != rows and
                 result.returncode == 1 and detail == "DisableKeyboard: " + message, detail)
    table.write_bytes(re.sub(rb"^(DisableKeyboard\t[^\r\n]*)\thost\t",
                             rb"\g<1>\tplanted\t", rows, flags=re.M))
    for tool, args in (("generator", generate), ("checker", command)):
        result = run(args, os.environ, root)
        detail = (result.stdout + result.stderr).strip()
        step("settings " + tool + " unknown reader", result.returncode == 1 and
             detail == "DisableKeyboard: invalid reader planted", detail)
    table.write_bytes(rows)

    ps2 = fixture / "src/nt/ps2/ntps2.c"
    ps2_source = ps2.read_bytes()
    rate = b'OsGetConfig("Ps2MouseRate", 100)'
    ps2.write_bytes(ps2_source.replace(rate, b"100", 1))
    result = run(command, os.environ, root)
    detail = result.stderr.strip()
    step("settings unread host write", rate in ps2_source and result.returncode == 1
         and re.search(r"RDCPS2\.REG:\d+: Ps2MouseRate is not read by ps2 on legacy NT", detail),
         f"exit {result.returncode}: {detail}")
    ps2.write_bytes(ps2_source)

    for filename, anchor, entry in (
        ("RDCSMB.REG", b'"ReportWheel"=', b'"ClockCheck"=dword:00000001\r\n'),
        ("RDCSMB.INI", b"    ReportWheel =", b"    ClockCheck = REG_DWORD 0x00000001\r\n"),
    ):
        package = inf.parent / filename
        original_package = package.read_bytes()
        if entry not in original_package:
            package.write_bytes(original_package.replace(anchor, entry + anchor, 1))
        result = run(command, os.environ, root)
        detail = result.stderr.strip()
        step("settings SMBus ClockCheck " + filename, entry in package.read_bytes()
             and result.returncode == 1
             and re.fullmatch(re.escape(filename) + r":\d+: ClockCheck does not belong to smb", detail),
             f"exit {result.returncode}: {detail}")
        package.write_bytes(original_package)

    for image, service in (("ps2", "RDCPS2"), ("hidi", "RDCHIDI")):
        path = fixture / f"src/nt/img_{image}.c"
        original_source = path.read_bytes()
        call = b"        NtClockCheck();\r\n"
        path.write_bytes(original_source.replace(
            call, b'        (void)"NtClockCheck()"; /* NtClockCheck(); */\r\n'
                  b"#ifdef USB_WDM\r\n" + call + b"#endif\r\n", 1))
        result = run(command, os.environ, root)
        detail = result.stderr.strip()
        step("settings missing ClockCheck call " + image, call in original_source
             and result.returncode == 1
             and all(re.search(rf"{service}\.{extension}:\d+: ClockCheck is not read by {image} on legacy NT",
                               detail) for extension in ("REG", "INI")),
             f"exit {result.returncode}: {detail}")
        path.write_bytes(original_source)

    # RDCHMON's HelperTimer reader uses a different key and no driver reads it.
    helper = re.search(rb"^HelperTimer\t[^\r\n]+", rows, re.M)[0]
    table.write_bytes(rows.replace(helper, helper.replace(b"\t-\thklm-winhid\t", b"\thidi\tparameters\t"), 1))
    marker = b"[RDCHIDI.Settings]\r\n"
    inf.write_bytes(text.replace(marker, marker + b"HKR,Parameters,HelperTimer,0x00010003,1\r\n", 1))
    result = run(command, os.environ, root)
    detail = result.stderr.strip()
    step("settings unread helper write", marker in text and result.returncode == 1
         and re.search(r"RDCHIDI\.INF:\d+: HelperTimer is not read by hidi on Windows 2000 to 7", detail),
         f"exit {result.returncode}: {detail}")
    inf.write_bytes(text)
    table.write_bytes(rows)

    reg = fixture / "src/nt/inf/RDCHIDI.REG"
    reg_text = reg.read_bytes()
    native = b'"TouchNative"=dword:00000000\r\n'
    if native not in reg_text:
        reg.write_bytes(reg_text.replace(b'"TouchEnable"=', native + b'"TouchEnable"=', 1))
    result = run(command, os.environ, root)
    detail = result.stderr.strip()
    step("settings legacy TouchNative write", native in reg.read_bytes() and result.returncode == 1
         and re.search(r"RDCHIDI\.REG:\d+: TouchNative is not read by hidi on legacy NT", detail),
         f"exit {result.returncode}: {detail}")
    reg.write_bytes(reg_text)

    # Keep the table and the WDM reader while taking the host call out of legacy.
    port = fixture / "src/nt/ntinput.c"
    port_source = port.read_bytes()
    eol = b"\r\n" if b"\r\n" in port_source else b"\n"
    invert = b'    return (BOOLEAN)(RdcGetConfig(RDC_SET_MouseInvertWheel, 0) != 0);' + eol
    port.write_bytes(port_source.replace(invert, b"#ifdef USB_WDM" + eol + invert +
                                         eol.join((b"#else", b"    return FALSE;", b"#endif", b"")), 1))
    result = run(command, os.environ, root)
    detail = result.stderr.strip()
    step("settings other build write", invert in port_source and result.returncode == 1
         and re.search(r"RDCPS2\.REG:\d+: MouseInvertWheel is not read by ps2 on legacy NT", detail)
         and "Windows 2000 to 7" not in detail,
         f"exit {result.returncode}: {detail}")
    port.write_bytes(port_source)

    source = fixture / "src/nt/settings-reader.c"
    for call, argument, name, reader in (
        ("RdcGetConfig", '"DebugLevel"', "DebugLevel", "host"),
        ("OsGetConfig", "RDC_SET_TouchNative", "TouchNative", "winhid"),
    ):
        source.write_bytes(f"void Plant(void) {{ {call}({argument}, 0); }}\r\n".encode("ascii"))
        result = run([sys.executable, "-B", settings_check, "--root", fixture,
                      "--report-missing"], os.environ, root)
        expected = f"{call} setting {name} has reader {reader}"
        step("settings bad " + call, result.returncode == 1 and expected in result.stderr,
             f"exit {result.returncode}: {result.stderr.strip()}")
    source.unlink()

    # Removing the shared read leaves calls in the SMBus and I2C WDM images.
    for filename, before, after, expected, package in (
        ("src/core/engine/nt/ptp.c", b"RdcGetConfig(RDC_SET_TouchpadPinch, RDC_SET_TouchpadPinch_DEFAULT)",
         b'(void)"RdcGetConfig(RDC_SET_TouchpadPinch, 0)", RDC_SET_TouchpadPinch_DEFAULT',
         "TouchpadPinch has no RdcGetConfig call in ps2", "RDCPS2.INF"),
        ("src/core/touch/host/touchhost.c", b'reader ? reader(ctx, "TouchEnable", 1, &found) : 1',
         b"1", "TouchEnable has no RdcGetConfig call in hidi", "RDCHIDI.INF"),
    ):
        path = fixture / filename
        original_source = path.read_bytes()
        path.write_bytes(original_source.replace(before, after, 1))
        result = run(command, os.environ, root)
        name, image = expected.split()[0], expected.split()[-1]
        step("settings missing reader " + name, before in original_source and result.returncode == 1
             and expected in result.stderr.splitlines()
             and re.search(re.escape(package) + rf":\d+: {name} is not read by {image} on Windows 2000 to 7",
                           result.stderr),
             f"exit {result.returncode}: {result.stderr.strip()}")
        path.write_bytes(original_source)

    # Use a later row even when this fixture runs against the pre-change table.
    table.write_bytes(re.sub(rb"^(StickEnable\t[^\r\n]*)\twinhid\t",
                             rb"\g<1>\tlater\t", rows, flags=re.M))
    result = run([arg for arg in generate if arg != "--check"], os.environ, root)
    step("settings generate later row", result.returncode == 0, result.stderr.strip())
    for package in inf.parent.iterdir():
        content = package.read_bytes()
        package.write_bytes(re.sub(rb"^[^\r\n]*\bStickEnable\b[^\r\n]*\r\n", b"", content, flags=re.M))
    original_doc = settings_doc.read_bytes()
    stick_row = re.search(rb"^\| `StickEnable`[^\r\n]*\r\n", original_doc, re.M)[0]
    without_row = original_doc.replace(stick_row, b"", 1)
    settings_doc.write_bytes(without_row + b"\r\n## Stick settings with no effect yet\r\n\r\n" + stick_row)
    result = run(command, os.environ, root)
    step("settings later row accepted", result.returncode == 0, (result.stdout + result.stderr).strip())
    for filename, anchor, entry in (
        ("RDCPS2.INF", b"HKR,Parameters,WheelMode,", b"HKR,Parameters,StickEnable,0x00010003,1"),
        ("RDCPS2.REG", b'"WheelMode"=', b'"StickEnable"=dword:00000001'),
        ("RDCPS2.INI", b"    WheelMode =", b"    StickEnable = REG_DWORD 0x00000001"),
    ):
        package = inf.parent / filename
        original_package = package.read_bytes()
        package.write_bytes(original_package.replace(anchor, entry + b"\r\n" + anchor, 1))
        result = run(command, os.environ, root)
        step("settings later write " + filename, anchor in original_package and result.returncode == 1
             and re.fullmatch(re.escape(filename) + r":\d+: StickEnable has reader later", result.stderr.strip()),
             f"exit {result.returncode}: {result.stderr.strip()}")
        package.write_bytes(original_package)
    for call, argument in (("RdcGetConfig", "RDC_SET_StickEnable"), ("OsGetConfig", '"StickEnable"')):
        source.write_bytes(f"void Plant(void) {{ {call}({argument}, 0); }}\r\n".encode("ascii"))
        result = run(command, os.environ, root)
        step("settings later " + call, result.returncode == 1 and
             result.stderr.strip() == f"src/nt/settings-reader.c: {call} setting StickEnable has reader later",
             f"exit {result.returncode}: {result.stderr.strip()}")
    source.unlink()
    settings_doc.write_bytes(stick_row + without_row)
    result = run(command, os.environ, root)
    step("settings later documentation", result.returncode == 1 and
         result.stderr.strip() == "docs/using/nt-settings.md: StickEnable is not marked as having no effect yet",
         f"exit {result.returncode}: {result.stderr.strip()}")

    generated = fixture / "src/include/rdchset.h"
    with generated.open("ab") as stream:
        stream.write(b"/* stale */\r\n")
    result = run(generate, os.environ, root)
    step("settings stale header", result.returncode == 1 and "rdchset.h is stale" in result.stderr)

# Check literal configuration requests across the source tree against the
# registry table. Preserve strings while stripping C comments.
c_tokens = re.compile(r'''"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|//[^\n]*|/\*.*?\*/''', re.S)


def c_source(path):
    with open(path, encoding="ascii") as source:
        return c_tokens.sub(lambda m: " " if m[0].startswith("/") else m[0], source.read())


table = re.search(r"\bConfig\s*\[\s*\]\s*=\s*\{(.*?)\};",
                  c_source(Path(stage_src) / "ntos.c"), re.S)
entries = set(re.findall(r'\{\s*"([^"]+)"', table[1])) if table else set()
requested = set()
source_dirs = [Path(root) / "src/nt", Path(root) / "src/core/engine/nt",
               Path(root) / "src/core/hid/nt", Path(root) / "src/core/i2chid/nt"]
sources = [path for directory in source_dirs for path in directory.rglob("*")
           if not path.is_relative_to(here)]
sources.extend(paths.platform_file(path) for path in sorted(paths.references))
for source in sources:
    if source.is_file() and source.suffix in (".c", ".h", ".inc", ".cpp"):
        requested.update(re.findall(r'\bOsGetConfig\s*\(\s*"([^"]+)"', c_source(source)))
missing = sorted(requested - entries)
step("NT config names", bool(table) and not missing, ", ".join(missing))

# PCI ID declarations are shared by the module and role table. Check both
# architecture sections of the separately consumed SetupAPI package.
with open(os.path.join(stage_src, "smbpci.h"), encoding="ascii") as source:
    pci_ids = {"PCI\\CC_0C05"}
    for line in source:
        intel = re.fullmatch(r"SMB_INTEL\(([0-9A-F]{4})\)", line.strip())
        fch = re.fullmatch(r"SMB_FCH\(([0-9A-F]{4}), ([0-9A-F]{4})\)", line.strip())
        if intel:
            pci_ids.add(r"PCI\VEN_8086&DEV_" + intel[1])
        elif fch:
            pci_ids.add(r"PCI\VEN_%s&DEV_%s" % fch.groups())
sys.path.insert(0, str(Path(root) / "scripts"))
from check_names import check as check_names, sections
from check_settings import PACKAGES, installer_writes, settings

inf_dir = Path(host_dir) / "inf"
for name, service, description, install, expected in (
    ("RDCPS2", "RDCPS2", "PS/2 Pointing Device (RDC)", "RDCPS2.Mouse",
     {"*PNP0F13", "*PNP0F03", "*PNP0F0B", "*PNP0F0E", "*PNP0F12", "*PNP0F19", "*PNP0F1C"}),
    ("RDCSMB", "RDCSMB", "SMBus Touch Pad Controller (RDC)", "RDCSMB.Install", pci_ids),
    ("RDCSMOU", "RDCSMB", "SMBus Touch Pad (RDC)", "RDCSMOU.Install", {r"RDCSMB\Mouse"}),
    ("RDCSKBD", "RDCSMB", "SMBus Touch Pad Keyboard (RDC)", "RDCSKBD.Install", {r"RDCSMB\Keyboard"}),
    ("RDCHIDI", "RDCHIDI", "HID over I2C Device (RDC)", "RDCHIDI.Install", {r"PLATI2C\HID"}),
    ("RDCHIDK", "RDCHIDI", "HID over I2C Keyboard (RDC)", "RDCHIDK.Install", {r"RDCHIDI\Keyboard"}),
    ("RDCHIDM", "RDCHIDI", "HID over I2C Mouse (RDC)", "RDCHIDM.Install", {r"RDCHIDI\Mouse"}),
):
    path = inf_dir / (name + ".INF")
    inf = path.read_bytes()
    entries = sections(path)
    model_key = "PS2.Desc" if name == "RDCPS2" else "Device.Desc"
    service_key = model_key if name == service else "Service.Name"
    service_description = {
        "RDCSMB": "SMBus Touch Pad Controller (RDC)",
        "RDCHIDI": "HID over I2C Device (RDC)",
    }.get(service, description)
    model_rows = sorted(("%" + model_key + "%", install + "," + hardware_id)
                        for hardware_id in expected)
    install_services = [dict(entries.get(install.lower() + decoration + ".services", ()))
                        for decoration in (".nt", ".ntamd64")]
    flags = "0" if name == "RDCPS2" else "0x00000002"
    service_section = dict(entries.get(service.lower() + ".service", ()))
    strings = dict(entries.get("strings", ()))
    correct = (
        entries.get("manufacturer") == [("%Provider%", "RDC,NTamd64")]
        and all(sorted(entries.get(model, ())) == model_rows for model in ("rdc", "rdc.ntamd64"))
        and all(values.get("AddService") == f"{service},{flags},{service}.Service"
                for values in install_services)
        and service_section.get("ServiceBinary") == "%12%\\" + service.lower() + ".sys"
        and service_section.get("DisplayName") == "%" + service_key + "%"
        and strings.get(service_key) == f'"{service_description}"'
        and strings.get(model_key) == f'"{description}"'
        and strings.get("DiskName") == '"RDC human interface driver files"'
    )
    step(name + " INF package", correct and b"DriverVer=@DRIVER_VER@\r\n" in inf
         and b"\n" not in inf.replace(b"\r\n", b""))

with TemporaryDirectory(prefix="service-names-", dir=temp_dir) as directory:
    fixture = Path(directory)
    shutil.copy(inf_dir / "RDCSMB.INF", fixture)
    for filename, before, after in (
        ("RDCSMOU.INF", "DisplayName=%Service.Name%", "DisplayName=%Device.Desc%"),
        ("RDCSMB.REG", '"DisplayName"="SMBus Touch Pad Controller (RDC)"',
         '"displayname"="SMBus Touch Pad (RDC)"'),
        ("RDCSMB.INI", "DisplayName = REG_SZ SMBus Touch Pad Controller (RDC)",
         "displayname = REG_SZ SMBus Touch Pad (RDC)"),
    ):
        path = fixture / filename
        original = (inf_dir / filename).read_bytes()
        planted = original.replace(before.encode("ascii"), after.encode("ascii"), 1)
        path.write_bytes(planted)
        errors = check_names(fixture)
        step("service name " + filename, planted != original and len(errors) == 1
             and all(word in errors[0] for word in (filename, "RDCSMB", "DisplayName")),
             ", ".join(errors))
        path.unlink()

settings_rows = {row["name"].lower(): row for row in settings(source_root / "src/include")}
assignments = {
    ".inf": (r"^HKR,Parameters,\w+,0x00010003,(\d+|0xffffffff)$", 0),
    ".reg": (r'^"\w+"=dword:([0-9a-fA-F]{8})$', 16),
    ".ini": (r"^\s+\w+ = REG_DWORD 0x([0-9a-fA-F]{8})$", 16),
}
for filename, image in sorted(PACKAGES.items()):
    path = inf_dir / filename
    pattern, base = assignments[path.suffix.lower()]
    contents = path.read_text(encoding="ascii").splitlines()
    different = []
    for number, owner, name in installer_writes(path):
        row = settings_rows.get(name.lower())
        if owner != image or row is None:
            continue
        line = contents[number - 1]
        if row["type"] == "string":
            # The legacy packages encode the disabled serial port as an empty REG_SZ.
            default = "" if name == "SerialTouch" and row["default"] == "off" else row["default"]
            assignment = f'"{name}"="{default}"' if path.suffix.lower() == ".reg" else (
                f'{name} = REG_SZ "{default}"')
            if line.strip() != assignment:
                different.append(name)
            continue
        match = re.fullmatch(pattern, line)
        # The shared host's raw default is 2. The package uses winhid level 1.
        default = 1 if name == "DebugLevel" else (
            0xFFFFFFFF if row["default"] == "unset" else int(row["default"], 0))
        if not match or int(match[1], base) != default:
            different.append(name)
    step(filename + " defaults", not different, ", ".join(different))

# 2. build and run each host test (console program, warnings allowed and listed)
write_touch_descriptor()
# Use the real pinned checkout for the clean case and inject the porcelain
# entry for a staged addition without mutating the platform or a Git index.
git_output = paths.git_output
staged = "src/host/nt/pcireloc.c"
def with_staged_input(*args):
    entries = git_output(*args)
    return entries + ["A  " + staged] if args[0] == "status" else entries

with patch.object(paths, "git_output", side_effect=with_staged_input):
    try:
        paths.check_worktree()
    except ValueError as error:
        step("pin staged addition", staged in str(error), str(error))
    else:
        step("pin staged addition", False, "accepted " + staged)

with TemporaryDirectory(dir=build_dir) as temp:
    output = Path(temp)
    retired_images = ("platsd", "plati2c", "platrel", "platnt")
    retired_files = tuple(
        f"{stem}.{extension}"
        for image in retired_images
        for stem in (image, f"nt4/{image}", f"test-reset/{image}-testreset")
        for extension in ("sys", "map", "INF")
    )
    retired_dirs = tuple(
        f"{directory}/obj/{image}"
        for image in retired_images
        for directory in ("nt4", "test-reset")
    ) + (
        "wdm/x86/platsd", "wdm/amd64/platsd",
        "wdm/x86/plati2c", "wdm/amd64/plati2c",
    )
    retired = retired_files + tuple(f"{directory}/fixture.obj" for directory in retired_dirs)
    current = (
        "nt4/rdcsmb.sys", "nt4/obj/rdcsmb/img_smb.obj",
        "wdm/x86/rdcsmb/RDCSMB.INF", "wdm/amd64/rdcps2/rdcps2.sys",
        "nt4/rdchidi.map", "wdm/x86/rdchidi/RDCHIDI.INF",
    )
    for name in retired + current:
        path = output / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"fixture")
    nt_build.remove_retired_outputs(output)
    nt_build.remove_retired_outputs(output)
    step("retired build outputs",
         all(not (output / name).exists() for name in retired_files + retired_dirs)
         and all((output / name).read_bytes() == b"fixture" for name in current))
run_module_tests(tests)
run_legacy_smbus()
run_stick_registry()
try:
    smbaudit.self_check()
    step("SMBus binding audit controls", True)
except ValueError as error:
    step("SMBus binding audit controls", False, str(error))

kernel_flags = ["/nologo", "/c", "/W3", "/WX", "/Gz", "/Zp8",
                "-D_X86_=1", "-Di386=1", "-DSTD_CALL", "-DCONDITION_HANDLING=1",
                "-DNT_UP=1", "-DNT_INST=0", "-DWIN32=100", "-D_NT1X_=100",
                "-DWINNT=1", "-D_WIN32_WINNT=0x0400", "-DWIN32_LEAN_AND_MEAN=1",
                "-DDBG=0", "-DFPO=1"]
# Run the actual entry and input dispatch code with fake kernel calls.
# The DDK's loader declarations let the tests supply local kernel routines.
# Drop unused functions so the fixture only has to supply the APIs it calls.
# The inherited tpadif fixture also compares the split pad paths with
# the combined platform path through imgcomb.c and fake kernel calls.
for name, source, opts in (
    ("tpadif", "tpadif.c", ["-I", test_dir]),
    ("thidiimg", "thidiimg.c", ["-D_NTSYSTEM_"]),
    ("tentry", "tentry.c", []),
    ("tentry_null", "tentry.c", ["-DTEST_NULL_POLL"]),
    ("tentry_mixed", "tentry.c", ["-DTEST_MIXED_IMAGE"]),
    ("tboot_rel", "tbootimg.c", []),
    ("trefdriver", "trefdriver.c", ["-DUSB_WDM", "-D_NTSYSTEM_", "-DTEST_NT_REF_DRIVER"]),
    ("twdm", "twdm.c", []),
    ("twdm_smb", "twdm.c", []),
    ("twdm_hidi", "twdm.c", []),
    ("tinputops", "tinputops.c", []),
    ("tinputops_wdm", "tinputops.c", ["-DUSB_WDM", "-DRDC_WDM_PINCH"]),
):
    exe = os.path.join(build_dir, name + ".exe")
    flags = [flag for flag in kernel_flags if flag != "/c"]
    env = kernel_env()
    env["LIB"] = os.path.join(vc98, "Lib")
    version_dir = os.path.join(build_dir, name)
    os.makedirs(version_dir, exist_ok=True)
    image_name = {"thidiimg": "rdchidi", "twdm_smb": "rdcsmb",
                  "twdm_hidi": "rdchidi"}.get(name, "rdcps2")
    image = next(image for image in nt_build.IMAGES if image.name == image_name)
    if name == "tboot_rel":
        # img_rel.c is a fixture for this test and has no winhid build target.
        image = nt_build.Image("platrel", "platrel.sys", (), None, "platrel",
                               (0, 1, 0, 0), "Platform PCI resource relocation", "rel")
    nt_build.write_version_header(image, version_dir)
    opts += ["-I", version_dir, "-I", stage_src, "/Fo" + version_dir + os.sep]
    sources = [os.path.join(stage_src, "test", source)]
    if name == "tpadif":
        sources.append(str(build_paths.platform_file("include/plat_i2c_validate.c")))
        # smbtp.c sets up the TrackPoint behind RMI4 F03.
        sources.extend(os.path.join(stage_root, path) for path in smb_f03_sources)
    opts += ["-I", os.path.join(source_root, "src/nt")]
    if name in ("tinputops", "tinputops_wdm", "tpadif"):
        opts += ["-I", str(source_root / "src/include")]
    if name == "thidiimg":
        sources.extend([os.path.join(stage_src, "img_hidi.c"),
                        os.path.join(host_dir, "rdchset.c"),
                        os.path.join(host_dir, "rdchentry.c"),
                        str(source_root / "src/core/status/rdchreload.c")])
        opts += ["-I", os.path.join(source_root, "src/include"),
                 "-DRDC_SET_IMAGE=RDC_SET_IMAGE_HIDI"]
    if name.startswith("twdm"):
        sources.append(str(source_root / "src/core/status/rdchreload.c"))
    if name == "trefdriver":
        sources.append(str(build_paths.platform_file("src/host/nt/ntos.c")))
        opts += ["-I", str(build_paths.directory / "src/host/nt")]
    if name == "twdm":
        control = (Path(host_dir) / "rdchctl.c").read_text(encoding="ascii")
        status = control.split("static NTSTATUS ControlStatus(", 1)[1]
        status = status.split("/* Record 0047.", 1)[0]
        (Path(version_dir) / "statusdispatch.inc").write_text(
            "static NTSTATUS ControlStatus(" + status, encoding="ascii")
        channel = (Path(host_dir) / "ntinput.c").read_text(encoding="ascii")
        session = channel.split("static KSPIN_LOCK StatusConsoleLock;", 1)[1]
        session = session.split("#ifdef USB_WDM\nstatic NTSTATUS NTAPI StatusSessionEvent(", 1)[0]
        (Path(version_dir) / "statussession.inc").write_text(
            "#ifdef USB_WDM\nstatic KSPIN_LOCK StatusConsoleLock;" + session, encoding="ascii")
        opts += ["-DTEST_STATUS_INTEGRATION"]
        # Link the real packet decoders. The legacy ALPS sources have known
        # MSVC6 warnings, reported separately by their own build checks.
        for path in ps2_sources:
            if path.endswith("/mouse.c"):
                continue
            obj = os.path.join(version_dir, Path(path).stem + ".obj")
            result = run([cl, *[flag for flag in kernel_flags if flag != "/WX"],
                          "/Gy", "-D_BLDR_", "-DUSB_WDM", "-DWH_PS2_HOST_IDENTITY",
                          "-DWH_PS2_HOST_SEND_ONCE", *opts,
                          "-I", os.path.join(source_root, "src/include"),
                          *(["-DRDC_NT_STATUS", "-I", os.path.join(source_root, "src/core/status")]
                            if path.endswith("/ps2.c") else []),
                          os.path.join(stage_root, path), "/Fo" + obj], env, build_dir)
            step("build " + Path(path).stem + " WDM decoder", result.returncode == 0,
                 short((result.stdout + result.stderr).splitlines(), "error"))
            if result.returncode:
                break
            sources.append(obj)
        else:
            result = None
        if result is not None:
            continue
    if source == "twdm.c":
        opts += ["-DUSB_WDM", "-DPLAT_SMB_WDM", "-DRDC_WDM_PINCH",
                 "-I", os.path.join(stage_src, "wdm"),
                 "-I", os.path.join(source_root, "src/include"),
                 "-I", os.path.join(source_root, "src/core/status"),
                 "-DTEST_WDM_IMAGE=RDC_SET_IMAGE_" + image.function.upper()]
        sources.extend(os.path.join(stage_src, name) for name in ("smbtpdec.c", "mouse.c"))
        if image.function != "ps2":
            sources.append(os.path.join(stage_src, "tpoint.c"))
        sources.append(str(build_paths.platform_file("src/common/smbus/plat_smb_bus.c")))
        opts += ["-DPLAT_I2C_NT_FIXTURE"]
        for module in ("platclaim", "gpio"):
            obj = os.path.join(version_dir, module + ".obj")
            result = run([cl] + kernel_flags + ["/Gy", "-D_BLDR_", "-DUSB_WDM", "-DPLAT_I2C_WDM",
                         "-DPLAT_I2C_NT_FIXTURE", "-I", stage_src,
                         os.path.join(stage_src, module + ".c"), "/Fo" + obj],
                         env, build_dir)
            step("build " + module + " WDM fixture", result.returncode == 0,
                 short((result.stdout + result.stderr).splitlines(), "error"))
            if result.returncode:
                break
            sources.append(obj)
        else:
            result = None
        if result is not None:
            continue
    cmd = [cl] + flags + ["/Gy", "-D_BLDR_"] + opts + sources + [
        "/Fe" + exe, "/link", "/OPT:REF",
    ]
    r = run(cmd, env, build_dir)
    ok = r.returncode == 0 and os.path.exists(exe)
    step("build " + name, ok, short((r.stdout + r.stderr).splitlines(), "error"))
    if ok:
        args = ["skew"] if name in ("twdm_smb", "twdm_hidi") else []
        passed = run_test(name, exe, *args)
        if name == "tpadif" and passed:
            check_mutants(sources, opts, name, "PS2 aux lock", "FAIL aux lock", [
                ("manual reset", "SynchronizationEvent, TRUE", "NotificationEvent, TRUE"),
                ("initially unsignalled", "SynchronizationEvent, TRUE", "SynchronizationEvent, FALSE"),
                ("alertable wait", "Executive, KernelMode, FALSE, NULL",
                 "Executive, KernelMode, TRUE, NULL"),
                ("wrong wait mode", "Executive, KernelMode, FALSE, NULL",
                 "Executive, UserMode, FALSE, NULL"),
                ("wrong wait reason", "Executive, KernelMode, FALSE, NULL",
                 "UserRequest, KernelMode, FALSE, NULL"),
                ("release with wait", "IO_NO_INCREMENT, FALSE", "IO_NO_INCREMENT, TRUE"),
                ("release with boost", "IO_NO_INCREMENT, FALSE", "IO_KEYBOARD_INCREMENT, FALSE"),
                ("missing hand-over acquire", "    LockAux();\n    if (!Stopped", "    if (!Stopped"),
                ("recursive give-back acquire", "    LockAux();\n    NtPadTransition",
                 "    LockAux();\n    LockAux();\n    NtPadTransition"),
                ("missing service release", "        UnlockAux();\n        NtInputService();",
                 "        NtInputService();"),
                ("missing shutdown release", "    Stopped = TRUE;\n    UnlockAux();", "    Stopped = TRUE;"),
            ], included_source="img_ps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "PS2 stock owner", "FAIL stock owner", [
                ("ports beside the stock driver", "    if (!NtPs2Wanted()) {", "    if (NtPs2Wanted() > 1) {"),
            ], included_source="img_ps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name == "twdm" and passed:
            check_mutants(sources, opts, name, "PS2 pad status", "FAIL PS/2", [
                ("idle poll renews the epoch",
                 "    return (BOOLEAN)(F->Native != 0);",
                 "    if (F->Pad.Ptp.PrevN) F->Pad.FrameEpoch = NtStatusConsoleEpoch(NULL);\n"
                 "    return (BOOLEAN)(F->Native != 0);"),
                ("poll stamps the current epoch",
                 "Ps2PadByteEpoch(&F->Pad, b, now, epoch);",
                 "(void)epoch; Ps2PadByteEpoch(&F->Pad, b, now, NtStatusConsoleEpoch(NULL));"),
                ("restore debt reports enabled", "if ((status & 1) || f->RestorePending || f->ResetDebt)",
                 "if (status & 1)"),
            ], included_source="wdm/wdmps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "PS2 keyboard in the probe", "FAIL 0009", [
                ("keyboard left shut", "WRITE_PORT_UCHAR((PUCHAR)0x64, 0xAE);", ";"),
                ("keyboard never shut", "WRITE_PORT_UCHAR((PUCHAR)0x64, 0xAD);", ";"),
                ("lost AEh not repeated", "Sync(F, KeyboardOwed, NULL);", ";"),
                ("a short stall not waited out", "i < 10; i++", "i < 1; i++"),
                ("a waiting key byte read by the probe", "(st & 0x21) != 0x01", "st != 0xFF"),
                ("a put off probe tried for ever", "F->PutOff >= PUT_OFF_MAX) return;", "0) return;"),
            ], included_source="wdm/wdmps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "WDM mouse discovery", "FAIL mouse IDs", [
                ("nonempty snapshot blocks refresh", "!MouseIdQueued && !IsListEmpty(&MouseIdSources)",
                 "!MouseIdQueued && MouseIdCount == 0 && !IsListEmpty(&MouseIdSources)"),
                ("missing discovery log",
                 '    if (collected && changed)\n        UsbLog(LOG_INFO, "smbus: mouse discovery: %lu interfaces, %d PS/2 IDs, first %s\\n",\n'
                 '               interfaces, collected, firstId);',
                 '    (void)changed;'),
                ("repeat unchanged discovery",
                 "    if (collected && changed)", "    (void)changed;\n    if (collected)"),
                ("log removal before pending work finishes",
                 "        if (!workerPending) LogMouseIdWorkFinished();",
                 "        LogMouseIdWorkFinished();"),
                ("missing removal log",
                 '    UsbLog(LOG_INFO, "smbus: function removal: mouse ID work finished\\n");',
                 '    return;'),
                ("early refresh", "now - MouseIdLastQueued >= 1000",
                 "now - MouseIdLastQueued >= 999"),
                ("listed ID lost per node", "IsPs2, MouseIdListed);", "IsPs2, NULL);"),
                ("listed ID lost in snapshot", "Ids[i], MouseIdListed);", "Ids[i], NULL);"),
            ], included_source=os.path.join("wdm", "wdmsmb.c"), flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "WDM mouse ID retention", "FAIL mouse IDs", [
                ("duplicates take slots", "if (j == 9) return Count;", "if (j == 9) break;"),
                ("first unlisted slot replaces generic preference", "bestRank = rank;",
                 "bestRank = 0;"),
                ("listed IDs can be displaced", "int rank = IdRank(Out[i], Listed);",
                 "int rank = Listed(Out[i]) ? 0 : IdRank(Out[i], Listed);"),
                ("generic IDs crowd out vendor evidence", "bestRank = IdRank(Id, Listed);",
                 "bestRank = Listed(Id) ? 2 : 0;"),
            ], included_source="padids.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if source == "twdm.c" and passed:
            if name == "twdm":
                check_mutants(sources, opts, name, "PS2 instance key",
                              "FAIL platps2 blocks only the matching mouse",
                              [("Device Parameters", "status = OpenMouseInstanceKey(Pdo, &key);",
                                "status = IoOpenDeviceRegistryKey(Pdo, PLUGPLAY_REGKEY_DEVICE, "
                                "KEY_QUERY_VALUE, &key);")],
                              included_source=os.path.join("wdm", "wdmps2.c"),
                              flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            statuses = (
                "return STATUS_SUCCESS;          /* a filter that does not attach leaves the mouse as it was */\n"
                "#else\n"
                "        return STATUS_UNSUCCESSFUL;     /* a function driver that does not start says so in Device Manager */"
            )
            swapped = statuses.replace("STATUS_SUCCESS", "STATUS_UNSUCCESSFUL", 1)
            swapped = swapped.replace("STATUS_UNSUCCESSFUL;     /* a function",
                                      "STATUS_SUCCESS;          /* a function")
            check_mutants(sources, opts, name, name + " refusal status",
                          "FAIL platnt AddDevice status for the built WDM image",
                          [("swapped statuses", statuses, swapped, *args)],
                          included_source=os.path.join(host_dir, "rdchentry.c"),
                          result_name="twdm", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name == "twdm" and passed:
            for target, suite, mutants in (
                ("ptp.c", "WDM pinch contacts", pinch_engine_mutants),
                ("wdm/wdmsmb.c", "WDM SMBus pinch child", [
                    ("never create", "if (mouse && EnableSmbPinch &&", "if (mouse && !EnableSmbPinch &&"),
                ]),
                ("wdm/wdmhidi.c", "WDM HID pinch child", [
                    ("requires keyboard collection", "keyboard || (EnablePinch && EnableMouse && I2cHidHasPad(dev))",
                     "keyboard && (EnablePinch && EnableMouse && I2cHidHasPad(dev))"),
                ]),
            ):
                check_mutants(sources, opts, name, suite, "FAIL pinch", mutants,
                              included_source=target, flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name == "twdm" and passed:
            check_mutants(sources, opts, name, "WDM PS2 channel", "FAIL PS2 channel",
                          [("native output", "    NtChannelMouse(&F->Buttons, &e.ButtonFlags, e.Wheel, &pan);\n"
                            "    RtlZeroMemory(data, sizeof(data));",
                            "    (void)pan;\n    RtlZeroMemory(data, sizeof(data));"),
                           ("filter callback", "            NtChannelMouse(&F->Buttons, &flags, wheel, &pan);", "            (void)wheel;"),
                           ("ignore the native wheel inversion", "        e.Wheel = (SHORT)-e.Wheel;",
                            "        e.Wheel = Wheel;"),
                           ("ignore the native pan inversion", "        pan = -pan;", "        pan = Pan;"),
                           ("ignore the filter wheel inversion", "(flags & (UMOU_WHEEL | MOUSE_HWHEEL)))",
                            "(flags & MOUSE_HWHEEL))"),
                           ("ignore the filter pan inversion", "(flags & (UMOU_WHEEL | MOUSE_HWHEEL)))",
                            "(flags & UMOU_WHEEL))"),
                           ("invert absolute wheel packets", "F->InvertWheel && !(packet->Flags & MOUSE_MOVE_ABSOLUTE) &&",
                            "F->InvertWheel &&"),
                           ("invert non-wheel data", "(flags & (UMOU_WHEEL | MOUSE_HWHEEL)))", "(flags != 0))"),
                           ("ignore the inversion setting", "f->InvertWheel = NtMouseInvertWheel();",
                            "f->InvertWheel = FALSE;"),
                           ("reroute the retry prefix",
                            "Start + (routed < count ? routed : count); packet < End; packet++",
                            "Start; packet < End; packet++"),
                           ("discard the retry prefix", "F->Routed = routed - used;",
                            "F->Routed = 0;")],
                          included_source="wdm/wdmps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "WDM PS2 live", "FAIL live:", [
                ("the stick's motion counted for the pad", "    if (!Ps2InStick && Ps2LiveCounts(&F->Pad))", "    if (Ps2LiveCounts(&F->Pad))"),
                ("queued bytes of another session counted", "            Ps2PadByteEpoch(&F->Pad, b, now, epoch);", "            Ps2PadByteEpoch(&F->Pad, b, now, rdch_live.epoch); (void)epoch;"),
                ("touches not counted", "                LivePackets = F->Pad.Packets;\n                rdch_live_touch",
                 "                LivePackets = F->Pad.Packets;\n                if (0) rdch_live_touch"),
                ("packets counted unasked", "    if (!RDCH_LIVE_ON(&rdch_live) || NtStatusConsoleEpoch(NULL) != rdch_live.epoch) return;",
                 "    rdch_live_ask(&rdch_live, OsTimeMs(), NtStatusConsoleEpoch(NULL));"),
                ("a release not seen", "        if (flags & (2U << (2 * i))) LiveRelButtons &= (UCHAR)~(1 << i);\n", ""),
                ("a mouse row for a gone device", "Max != 0 && f->X->Active && !f->X->Sleeping && !f->X->Gone)", "Max != 0)"),
                ("a mouse row beside a stick", "    if (f != NULL && n == 0 && Max", "    if (f != NULL && Max"),
            ], included_source="wdm/wdmps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "WDM lone stick", "FAIL stick alone", [
                ("the hook needs the pad detection", "                        (f->Touchpad || (f->Gate == PS2_GATE_OPEN &&",
                 "                        (f->Touchpad || (0 &&"),
                ("every mouse hooked", "(f->StickSet.Present || !f->Pad.StickNoScroll)", "1"),
                ("pads looked for with Ps2Touchpad 0", "    if (!F->Touchpad) {", "    if (0) {"),
                ("a lost stick set up on", "        (F->StickTp.Start & TP_START_LOST) && !ResetAux(io)) goto retry;", "        0) goto retry;"),
                ("a lost stick not reset again", "(F->StickTp.Start & TP_START_LOST) && !ResetAux(io)) goto retry;", "(F->StickTp.Start & TP_START_LOST)) goto retry;"),
                ("a failing set-up tried for ever", "    if (id == 0 && !lost && TpDetect(", "    if (id == 0 && TpDetect("),
                ("the set-up left out for good", "    F->StickTp.Start &= (UCHAR)~TP_START_LOST;\n", ""),
                ("the unanswered reset still owed", "    F->ResetDebt = 0;                   /* of the reset that was not answered */\n", ""),
            ], included_source="wdm/wdmps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "WDM stick click", "FAIL stick click", [
                ("a declined press forgotten", "        if (used == 0) return FALSE;\n", ""),
                ("the press overtakes the batch", "                    if (ahead)\n", "                    used = ahead;\n                    if (0)\n"),
                ("the press goes to the channel at each offer", "    if (!F->PressRouted) {", "    if (1) {"),
                ("a partly taken batch goes on", "if (used < ahead || !ScrollPress(F, packet)) {",
                 "if (!ScrollPress(F, packet)) {"),
                ("the routed rest forgotten", "                        F->Routed = ahead - used;",
                 "                        F->Routed = 0;"),
                ("the packets before the press not consumed", "        used += (ULONG)(sent - Start);\n", ""),
                ("a scrolled press clicks", "F->Scroll.Held && !F->Scroll.Scrolled &&", "F->Scroll.Held &&"),
            ], included_source="wdm/wdmps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name == "twdm" and passed:
            check_mutants(sources, opts, name, "WDM keyboard power", "FAIL pinch", [
                ("assume direct attachment", "if (fdo->Pdo == Pdo) {",
                 "if (fdo->Pdo == Pdo && Pdo->AttachedDevice == fdo->Nt.Self) {"),
                ("ignore PDO system power",
                 "if (!fdo->Gone && fdo->Pdo == Dev && fdo->Nt.InputPort != NULL)",
                 "if (!system && !fdo->Gone && fdo->Pdo == Dev && fdo->Nt.InputPort != NULL)"),
                ("ignore PDO device power",
                 "if (!fdo->Gone && fdo->Pdo == Dev && fdo->Nt.InputPort != NULL)",
                 "if (system && !fdo->Gone && fdo->Pdo == Dev && fdo->Nt.InputPort != NULL)"),
                ("leave the removed port linked", "            RemoveEntryList(link);",
                 "            (void)link;"),
            ], included_source=os.path.join(host_dir, "rdchentry.c"),
               flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "WDM PS2 pointer policy", "FAIL filter:",
                          [("allow public pointer request",
                            "(sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL || Irp->RequestorMode != KernelMode)",
                            "(Irp->RequestorMode != KernelMode)"),
                           ("allow user internal pointer request",
                            "(sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL || Irp->RequestorMode != KernelMode)",
                            "(sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL)")],
                          included_source="wdm/wdmps2.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name in ("tinputops", "tinputops_wdm") and passed:
            for label, prefix, mutants in (
                ("wheel routing", "FAIL channel", wheel_mode_mutants),
                ("mouse scaling", "FAIL scale", mouse_scale_mutants),
            ):
                check_mutants(sources, opts, name, name + " " + label, prefix, mutants,
                              result_name="tinputops", included_source="ntinput.c",
                              flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name == "tinputops" and passed:
            check_mutants(sources, opts, name, "NT Terminal Server status", "FAIL TSE withholds", [
                ("all legacy callers active", "    return !StatusWithholdAll;", "    return TRUE;"),
            ], included_source="ntinput.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            # Record 0011 section 7.6.9: DisableKeyboard decides before ClassParams.
            check_mutants(sources, opts, name, "Mouse-only class settings", "FAIL class", [
                ("class settings before DisableKeyboard",
                 '    if (Keyboard && OsGetConfig("DisableKeyboard", 0)) {\n'
                 '        Keyboard = FALSE;\n    }\n    ClassParams(Keyboard);',
                 '    ClassParams(Keyboard);\n'
                 '    if (Keyboard && OsGetConfig("DisableKeyboard", 0)) {\n'
                 '        Keyboard = FALSE;\n    }'),
            ], included_source="ntinput.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "Legacy NT ProductSuite", "FAIL ProductSuite", [
                ("withhold absent key",
                 "status == STATUS_OBJECT_PATH_NOT_FOUND)\n        return FALSE;",
                 "status == STATUS_OBJECT_PATH_NOT_FOUND)\n        return TRUE;"),
                ("withhold absent key path", " || status == STATUS_OBJECT_PATH_NOT_FOUND", ""),
                ("withhold absent value", "if (status == STATUS_OBJECT_NAME_NOT_FOUND) return FALSE;",
                 "if (status == STATUS_OBJECT_NAME_NOT_FOUND) return TRUE;"),
                ("withhold zero length", "if (value->DataLength == 0) return FALSE;",
                 "if (value->DataLength == 0) return TRUE;"),
                ("case-sensitive mixed-case entry", "c <= L'Z'", "c <= L'Z' && c != L'E'"),
                ("match entry prefix", "(ULONG)(next - current) == terminalLength",
                 "(ULONG)(next - current) >= terminalLength"),
                ("admit unreadable value", "    if (!NT_SUCCESS(status) || bytes < header",
                 "    if (!NT_SUCCESS(status)) return FALSE;\n    if (bytes < header"),
                ("admit wrong type", "value->Type != REG_MULTI_SZ || ", ""),
                ("admit odd length", "value->DataLength % sizeof(WCHAR))", "FALSE)"),
                ("admit missing final terminator", "    if (current == end) return TRUE;",
                 "    if (current == end) return FALSE;"),
                ("admit entries after terminator", "        if (*current) return TRUE;",
                 "        if (*current) return FALSE;"),
            ], included_source=os.path.join(source_root, "src/include/rdchproduct.h"),
               flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name == "tinputops_wdm" and passed:
            check_mutants(sources, opts, name, "NT console notification", "FAIL Status disconnect", [
                ("sample console only", "if (SessionAffectsConsole(Session, Event, Payload, Length, ConsoleSession()))",
                 "if (SessionAffectsConsole(Session, Event, Payload, Length, ConsoleSession()) && FALSE)"),
            ], included_source="ntinput.c", result_name="tinputops",
               flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name == "tinputops" and passed:
            check_mutants(sources, opts, name, "NT port policy", "FAIL port IOCTL", [
                ("accept public requests", "if (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL)",
                 "if (sp->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL && FALSE)"),
                ("accept user connection requests",
                 "if (Irp->RequestorMode != KernelMode && KernelOnlyIoctl",
                 "if (Irp->RequestorMode == KernelMode && KernelOnlyIoctl"),
                ("reject buffered internal user requests",
                 "Irp->RequestorMode != KernelMode && KernelOnlyIoctl(sp->Parameters.DeviceIoControl.IoControlCode)",
                 "Irp->RequestorMode != KernelMode"),
            ], included_source="ntinput.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "NT channel legacy", "FAIL channel",
                          [m for m in channel_mutants if m[0] == "no cleanup"],
                          included_source="ntinput.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
            check_mutants(sources, opts, name, "NT legacy pinch", "FAIL pinch", legacy_pinch_mutants,
                          included_source="ntinput.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)
        if name == "tinputops_wdm":
            for version in ("7", "2000", "XP", "2003", "NT4", "NT3", "unknown", "later"):
                passed = run_test(name + " " + version, exe, version) and passed
            if passed:
                check_mutants(sources, opts, name, "WDM shared Left Ctrl", "FAIL pinch", [
                    ("ignore physical Ctrl in the combined state",
                     "Pinch->PhysicalDown || Pinch->SyntheticDown", "Pinch->SyntheticDown"),
                    ("ignore synthetic Ctrl in the combined state",
                     "Pinch->PhysicalDown || Pinch->SyntheticDown", "Pinch->PhysicalDown"),
                    ("send physical Ctrl without combining it",
                     "if (Events[i].MakeCode != 0x1D ||",
                     "if (Events[i].MakeCode == 0x1D ||"),
                    ("retry never drains the owed break",
                     "    RetryPortBreak(Port, Pinch);\n    if (Pinch->PhysicalDown",
                     "    if (Pinch->PhysicalDown"),
                    ("forget rejected physical makes", "    if (Pinch->PhysicalDown && !Pinch->Down && Port->Enabled > 0)",
                     "    if (Pinch->PhysicalDown && Pinch->Down && Port->Enabled > 0)"),
                ], result_name="tinputops", included_source="ntinput.c",
                   flags=flags + ["/Gy", "-D_BLDR_"], env=env)
                check_mutants(sources, ["-DUSB_WDM", "-DRDC_WDM_PINCH", "-I", host_dir], name,
                              "NT Pan", "FAIL Pan", pan_mutants, result_name="tinputops",
                              included_source="ntinput.c", flags=flags + ["/Gy", "-D_BLDR_"],
                              env=env)
                check_mutants(sources, ["-DUSB_WDM", "-DRDC_WDM_PINCH", "-I", host_dir], name,
                              "NT channel", "FAIL channel",
                              channel_mutants + [
                                  ("allow read-only grab", "if (!CanGrab) want &= ~RDCHMON_CAP_GRAB;",
                                   "if (CanGrab) want &= ~RDCHMON_CAP_GRAB;"),
                                  ("suppress observed presses", "if (Route->Suppressed & d) suppressed |= d;",
                                   "if (Route->Observed & d) suppressed |= d;"),
                                  ("discard release pairing at reset", "        Route->Observed = 0;",
                                   "        Route->Observed = Route->Suppressed = 0;"),
                                  ("share routing between ports", "        route = (RDC_MOUSE_ROUTE *)(Port + 1);",
                                   "        route = &LegacyRoute;"),
                                  ("invert keyboard zoom", "Detents * USB_WHEEL_DELTA",
                                   "(NtMouseInvertWheel() ? -Detents : Detents) * USB_WHEEL_DELTA"),
                                  ("send keyboard zoom through wheel routing", "    if (port != NULL) MouseZoom(port, Detents);",
                                   "    if (port != NULL) WheelChannel(Detents, 0, 0, FALSE);"),
                              ],
                              result_name="tinputops", included_source="ntinput.c",
                              flags=flags + ["/Gy", "-D_BLDR_"], env=env)
                check_mutants(sources, opts, name, "NT capture loss", "FAIL channel loss",
                              capture_loss_mutants, result_name="tinputops",
                              included_source="ntinput.c", flags=flags + ["/Gy", "-D_BLDR_"], env=env)

grab_mark_mutant = (
    "allow 809h on an unmarked file",
    "        if (!IsWriteOpen(Stack->FileObject))\n"
    "            return STATUS_ACCESS_DENIED;\n        return NtChannelIoctl(Device, Irp, TRUE);",
    "        return NtChannelIoctl(Device, Irp, TRUE);",
)

create_grant_mutants = [
    ("use remaining desired access",
     "context->AccessState != NULL ? context->AccessState->OriginalDesiredAccess :",
     "FALSE ? context->AccessState->OriginalDesiredAccess :"),
    ("use remaining desired access for plain kernel opens",
     "context->AccessState != NULL ? context->AccessState->OriginalDesiredAccess :",
     "context->AccessState != NULL && !kernelOpen ? context->AccessState->OriginalDesiredAccess :"),
    ("discard desired access without an access state",
     "context->DesiredAccess;", "0;"),
    ("mark from requested access",
     "if (granted & FILE_WRITE_DATA)", "if (desired & (FILE_WRITE_DATA | MAXIMUM_ALLOWED))"),
    ("mark from the device grant",
     "if (granted & FILE_WRITE_DATA)",
     "if ((kernelOpen ? granted : context->AccessState->PreviouslyGrantedAccess) & FILE_WRITE_DATA)"),
]

control_access_mutants = [
    ("RHCD tag ignored", "if (ext == NULL || ext->Tag != CTL_TAG)", "if (ext == NULL)"),
    ("forced access check ignored", " && !(Stack->Flags & SL_FORCE_ACCESS_CHECK)", ""),
    ("kernel maximum allowed widened", "    if (granted & FILE_WRITE_DATA)",
     "    if (desired & MAXIMUM_ALLOWED) granted = FILE_ALL_ACCESS;\n    if (granted & FILE_WRITE_DATA)"),
]
live_mutants = [
    ("withheld Live collects", "        if (NtStatusCallerActive(Irp, console)) {\n            now = OsTimeMs();\n            rdch_live_ask(&rdch_live, now, epoch);",
     "        now = OsTimeMs();\n        rdch_live_ask(&rdch_live, now, epoch);\n        if (NtStatusCallerActive(Irp, console)) {"),
    ("Live for another session", "            now = OsTimeMs();\n            rdch_live_ask(&rdch_live, now, epoch);\n            count",
     "            now = OsTimeMs();\n            rdch_live_ask(&rdch_live, now, 1);\n            count"),
    ("Live after a console change",
     "            if (epoch == NtStatusConsoleEpoch(NULL))\n                bytes = rdch_live_answer", "            bytes = rdch_live_answer"),
    ("Reload without the right", "        if (!IsWriteOpen(Stack->FileObject)) return STATUS_ACCESS_DENIED;\n        return ControlReload(",
     "        return ControlReload("),
    ("Reload under a calibration", "    } else if (state & RDCH_ST_S_CALIBRATING) {", "    } else if (0) {"),
    ("Reload without its image", "        NtReload(&reload);\n", ""),
    ("Reload does not say later", "            reload.flags |= RDCH_RL_F_LATER;", "            ;"),
    ("no Reload capability", "                  RDCHCAP_RELOAD |\n", ""),
    ("no Live capability", "RDCHCAP_STATUS | RDCHCAP_LIVE |", "RDCHCAP_STATUS |"),
    ("Live without a header", "    if (Capacity < RDCH_LV_HEADER_SIZE) return STATUS_BUFFER_TOO_SMALL;\n", ""),
    ("Live at a raised IRQL", "    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;\n    if (Capacity < RDCH_LV", "    if (Capacity < RDCH_LV"),
]

control_mutants = [
    ("last dispatch slot", "i < count; i++) {\n        HostDispatch", "i + 1 < count; i++) {\n        HostDispatch"),
    ("driver object size ignored", "count = MajorCount(Driver);", "count = IRP_MJ_MAXIMUM_FUNCTION + 1;"),
    ("read past the driver object", "i < count; i++) {\n        HostDispatch[i] = Driver->MajorFunction[i];",
     "i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {\n        HostDispatch[i] = Driver->MajorFunction[i];\n        if (i < count)"),
    ("look at the entry past the driver object", "count = MajorCount(Driver);",
     "count = MajorCount(Driver);\n    (void)*(PDRIVER_DISPATCH volatile *)&Driver->MajorFunction[count];"),
    ("status set after the completion", "    Irp->IoStatus.Status = status;\n    IoCompleteRequest(Irp, IO_NO_INCREMENT);\n"
     "    return status;\n}\n\n/* The I/O manager's",
     "    IoCompleteRequest(Irp, IO_NO_INCREMENT);\n    Irp->IoStatus.Status = status;\n"
     "    return status;\n}\n\n/* The I/O manager's"),
    ("relative open", "if (file->FileName.Length != 0)", "if (file->FileName.Length > sizeof(WCHAR))"),
    ("write access check", "if (!allowed && (desired & CTL_WRITE))", "if (!allowed && (desired & FILE_EXECUTE))"),
    ("locked subject argument", "subject, TRUE, desired", "subject, FALSE, desired"),
    ("write mark", "if (granted & FILE_WRITE_DATA)", "if (granted & FILE_READ_DATA)"),
    ("set level access", "#else\n    case RDCHCTL_SET_LEVEL:\n        if (!IsWriteOpen(Stack->FileObject))",
     "#else\n    case RDCHCTL_SET_LEVEL:\n        if (IsWriteOpen(Stack->FileObject))"),
    ("level bound", "*data > RDC_SET_DebugLevel_MAX", "*data > RDC_SET_DebugLevel_MAX + 1"),
    ("short version layout", "OutputBufferLength >= 3 * sizeof(ULONG)", "OutputBufferLength >= 2 * sizeof(ULONG)"),
    ("no zoom capability", " | RDCHCAP_WHEEL_ZOOM;", ";"),
    ("no shutdown rundown", "            NtChannelStop(Device);", "            (void)Device;"),
    ("ignored pending result", "if (status == STATUS_PENDING) return status;", "if (status == STATUS_CANCELLED) return status;"),
]
lifetime_mutants = [
    ("count only real attaches", "after != before && after->DriverObject == Driver", "after != NULL"),
    ("last remove", "if (--InstanceCount == 0)", "if (--InstanceCount > 0)"),
    ("no delete rundown", "    NtChannelStop(ControlDevice);", "    (void)ControlDevice;"),
    ("delete pending", "else if (ext->Deleted)", "else if (ext->Deleted && major == IRP_MJ_CREATE)"),
    ("collision retry", "wake == STATUS_TIMEOUT && CreateStatus == STATUS_OBJECT_NAME_COLLISION",
     "wake == STATUS_TIMEOUT && CreateStatus == STATUS_UNSUCCESSFUL"),
    ("unload rundown", "ZwWaitForSingleObject(RetryThread, FALSE, NULL);",
     "(void)RetryThread;"),
    ("retry thread creation attempted only once", "    if (RetryThread == NULL) {",
     "    if (RetryThread == NULL && CreateStatus == STATUS_SUCCESS) {"),
    ("retry thread creation failure not reported", "            ReportFailure(status);\n    }\n    CreateStatus",
     "            (void)status;\n    }\n    CreateStatus"),
    ("device security", "status = ZwSetSecurityObject(handle, DACL_SECURITY_INFORMATION, &Security);",
     "status = STATUS_SUCCESS;"),
]
for name, image_name, wdm in (
    ("tcontrol_nt", "rdcps2", False),
    ("tcontrol_wdm_smb", "rdcsmb", True),
    ("tcontrol_wdm_hidi", "rdchidi", True),
):
    image = next(image for image in nt_build.IMAGES if image.name == image_name)
    directory = Path(build_dir) / name
    directory.mkdir()
    nt_build.write_version_header(image, directory)
    exe = str(directory / (name + ".exe"))
    fixture = os.path.join(test_dir, "tcontrol.c")
    env = kernel_env()
    env["LIB"] = os.path.join(vc98, "Lib")
    flags = [flag for flag in kernel_flags if flag != "/c"] + ["/Gy", "-D_BLDR_"]
    opts = ["-I", str(directory), "-I", host_dir, "-I", str(source_root / "src/include"),
            "-DRDC_SET_IMAGE=RDC_SET_IMAGE_" + image.function.upper(),
            "-DTEST_IMAGE=" + {"ps2": "1", "smb": "2", "hidi": "4"}[image.function]]
    if wdm:
        opts += ["-DUSB_WDM", "-DPLAT_" + image.function.upper() + "_WDM", "-DRDC_WDM_PINCH"]
    calibrating = image.function == "hidi"  # this image owns a touch screen
    if calibrating:
        opts += ["-DRDC_NT_CAL", *[arg for folder in ("calib", "store", "status", "touch/core")
                                   for arg in ("-I", str(source_root / "src/core" / folder))]]
    result = run([cl, *flags, *opts, "-I", stage_src, fixture, "/Fe" + exe, "/link", "/OPT:REF"], env, directory)
    ok = result.returncode == 0
    step("build " + name, ok, short((result.stdout + result.stderr).splitlines(), "error"))
    if ok and run_test(name, exe):
        image_mutants = lifetime_mutants if wdm else control_mutants
        check_mutants([fixture], opts, name, "control " + image.function, "FAIL ctl:",
                      control_access_mutants + create_grant_mutants + [grab_mark_mutant] + live_mutants + image_mutants
                      + ([("no capture ABI in Status", "rdch_st_init(&StatusState, RDCH_ST_F_CAPTURE_ABI);",
                           "rdch_st_init(&StatusState, 0);")] if calibrating else []),
                      result_name="tcontrol", included_source=os.path.join(host_dir, "rdchctl.c"),
                      flags=flags, env=env)

# The answers the control device of a calibrating image gave above, through
# the client's own offer. The same answers without the capture ABI offer
# nothing: that is the run that ends without a calibration.
directory = Path(build_dir) / "tcaloffer"
directory.mkdir()
exe = str(directory / "tcaloffer.exe")
client = source_root / "src/win32/calcli"
result = run([cl, "/nologo", "/W3", "/WX", "/MT",
              *[arg for folder in (client, source_root / "src/win32", source_root / "src/include",
                                   source_root / "src/core/calib", source_root / "src/core/status",
                                   source_root / "src/core/diag", source_root / "src/core/store")
                for arg in ("/I", str(folder))],
              str(client / "test/tcaloffer.c"), str(client / "calstat.c"),
              str(source_root / "src/core/status/rdchstat.c"),
              str(source_root / "src/core/calib/calib.c"),
              str(source_root / "src/core/store/rdchcrc.c"),
              str(source_root / "src/core/store/inifmt.c"),
              str(source_root / "src/core/diag/rdchdiag.c"),
              "/Fe" + exe, "/link", "/OPT:REF"], harness_env(), directory)
ok = result.returncode == 0
step("build tcaloffer", ok, short((result.stdout + result.stderr).splitlines(), "error"))
if ok:
    run_test("tcaloffer", exe, str(Path(build_dir) / "offer.bin"))

# The calibration producer of RDCHIDI and RDCTSER, with the real capture,
# load and store code and a fake registry, session and clock.
directory = Path(build_dir) / "tcalnt"
directory.mkdir()
exe = str(directory / "tcalnt.exe")
env = kernel_env()
env["LIB"] = os.path.join(vc98, "Lib")
calnt_flags = [flag for flag in kernel_flags if flag != "/c"] + ["/Gy", "-D_BLDR_"]
opts = ["/FIusbinput.h", "-I", stage_src, "-I", host_dir, "-I", str(source_root / "src/include"),
        *[arg for folder in ("calib", "store", "status", "touch/core")
          for arg in ("-I", str(source_root / "src/core" / folder))]]
calnt_core = [str(source_root / "src" / folder / name)
              for folder, name in nt_build.CAL_SOURCES if name != "calnt.c"]
calnt_core += [str(source_root / "src/core" / name)
               for name in ("calib/calib.c", "store/inifmt.c", "store/rdchcrc.c")]
fixture = os.path.join(test_dir, "tcalnt.c")
result = run([cl, *calnt_flags, *opts, fixture, *calnt_core, "/Fe" + exe, "/link", "/OPT:REF"],
             env, directory)
ok = result.returncode == 0
step("build tcalnt", ok, short((result.stdout + result.stderr).splitlines(), "error"))
if ok and run_test("tcalnt", exe):
    check_mutants([fixture, *calnt_core], opts, "tcalnt", "calibration producer", "FAIL calnt:", [
        ("a lease ignored by Reload", "->Cap.lease.value) clear = FALSE;", "->Cap.lease.value) ;"),
        ("a calibration begins in a Reload", "if (code == RDCHCTL_CAL_BEGIN && Reloading) {", "if (0) {"),
        ("no session check", "if (!owner || !NtStatusCallerActive(Irp, console))", "if (!owner)"),
        ("apply without readback", "!ReadBack(cal, stored) || !SameBytes(Expected, stored, RDCH_CAL_BYTES)",
         "0"),
        ("fit not loaded at start", "rdch_cap_start(&Cal->Cap, Route, decision.record);",
         "rdch_cap_start(&Cal->Cap, Route, NULL);"),
        ("fit not published", "!cal->Ops->Fit(cal->Context, FitValid(cal) ? &cap->installed : NULL)",
         "!cal->Ops->Fit(cal->Context, NULL)"),
        ("required fit ignored", "return (BOOLEAN)(Cal->Required && !FitValid(Cal));",
         "return FALSE;"),
        ("saved credential not checked", "(Record->verified && Record->verified != cal->Baud) ||", ""),
        ("held touch delivered", "rdch_cap_feed_leave(&cal->Feed, Kind);", ""),
        ("touch under a late fit delivered",
         "rdch_cap_feed_leave(&Cal->Feed, 0);\n    Cal->Ops->Release", "Cal->Ops->Release"),
        ("status shows an old session's capture",
         "    Authorized(Cal, 0, NULL);\n    Row->fit_required", "    Row->fit_required"),
        ("other collection's activity withheld", "if (Cal->Cap.lease.kind == Row->kind)", ""),
        ("cleanup dropped", "rdch_cap_cleanup(&cal->Cap, File);", "(void)cal;"),
        ("lease outlives its session", "cal->Epoch != NtStatusConsoleEpoch(NULL))",
         "cal->Epoch != cal->Epoch)"),
        ("opened name not checked", "Seen->NameStatus = CheckName(binding, &name, &Seen->Conflict);", ""),
        ("stale stream unanswered", "status = StaleStream(buffer, in, out, &bytes);",
         "status = STATUS_INVALID_DEVICE_REQUEST;"),
        ("stream check outlives its handle",
         "if (cal->Ops->Cleanup) cal->Ops->Cleanup(cal->Context, File);", ""),
        ("capture on a port that is not ready",
         "(!cal->Ops->Ready || cal->Ops->Ready(cal->Context))", "TRUE"),
        ("lock wait not checked", "if (epoch != NtStatusConsoleEpoch(NULL)) {", "if (0) {"),
        ("stream request not validated", "if (command < 1 || command > 3 ||", "if ("),
        ("peers ignored", "if (SameBytes(peer->Id, cal->Id, cal->Cap.route.binding_len + 1)) return 1;",
         "(void)peer;"),
    ], included_source=os.path.join(host_dir, "calnt.c"), flags=calnt_flags, env=env)

# Link the real control dispatch, input channel and PS/2 agent entry to
# the helper routines, with only the kernel and Win32 APIs simulated.
mon_case = source_root / "src/win32/rdchmon"
directory = Path(build_dir) / "tmondispatch"
directory.mkdir()
image = next(image for image in nt_build.IMAGES if image.name == "rdcps2")
nt_build.write_version_header(image, directory)
exe = str(directory / "tmonctl.exe")
env = kernel_env()
env["LIB"] = os.path.join(vc98, "Lib")
opts = ["-I", str(directory), "-I", stage_src, "-I", os.path.join(stage_root, "../core/i2chid/quirks"), "-I", os.path.join(stage_root, "../core/touch/elants"), "-I", host_dir,
        "-I", str(source_root / "src/include"), "-I", str(mon_case),
        "-DRDC_SET_IMAGE=RDC_SET_IMAGE_PS2", "-DTEST_IMAGE=1",
        "-DTEST_MON_DISPATCH", "-DUSB_WDM", "-DRDC_WDM_PINCH",
        "kernel32.lib", "user32.lib", "gdi32.lib", "advapi32.lib"]
sources = [os.path.join(test_dir, "tcontrol.c"), str(mon_case / "test/tmondispatch.c"),
           str(mon_case / "monlogic.c")]
result = run([cl, *flags, *opts, *sources, "/Fe" + exe, "/link", "/OPT:REF"], env, directory)
ok = result.returncode == 0
step("build tmondispatch", ok, short((result.stdout + result.stderr).splitlines(), "error"))
if ok and run_test("tmondispatch", exe):
    for target, suite, prefix, mutants in (
        (os.path.join(host_dir, "rdchctl.c"), "RDCHMON dispatch version", "capability bit 20", [
            ("no zoom capability", " | RDCHCAP_WHEEL_ZOOM;", ";"),
        ]),
        (os.path.join(host_dir, "rdchctl.c"), "RDCHMON duplicate capture", "808h allows only observation", [
            ("use write mark for observation", "        return NtChannelIoctl(Device, Irp, FALSE);",
             "        return NtChannelIoctl(Device, Irp, (BOOLEAN)(Stack->FileObject != NULL && Stack->FileObject->FsContext == &WriteOpen));"),
        ]),
        (os.path.join(host_dir, "rdchctl.c"), "RDCHMON create grant", "create ", create_grant_mutants),
        (os.path.join(host_dir, "rdchctl.c"), "RDCHMON write mark", "809h rejects an unmarked file", [
            grab_mark_mutant,
        ]),
        (str(source_root / "src/include/rdchctl.h"), "RDCHMON grab access", "809h rejects a reduced-access", [
            ("grab uses any access", "0x8d42a024UL", "0x8d422024UL"),
        ]),
        (str(mon_case / "monio.c"), "RDCHMON capture code", "809h helper grabs", [
            ("always uses observation", "d->CanGrab ? RDCHCTL_MOUSE_GRAB : RDCHCTL_MOUSE_CAPTURE",
             "RDCHCTL_MOUSE_CAPTURE"),
        ]),
        (str(mon_case / "monio.c"), "RDCHMON older peer", "809h fallback", [
            ("device loss on invalid function", "GetLastError() != ERROR_INVALID_FUNCTION",
             "GetLastError() == ERROR_INVALID_FUNCTION"),
            ("downgrade on any error",
             "code != RDCHCTL_MOUSE_GRAB || GetLastError() != ERROR_INVALID_FUNCTION",
             "code != RDCHCTL_MOUSE_GRAB"),
            ("keep writable capability", "        d->CanGrab = FALSE;", ""),
            ("retry with 808h",
             "        d->CanGrab = FALSE;\n        d->NoButtons = TRUE;",
             "        d->CanGrab = FALSE;\n        return MonSetCapture(d, stop, flags, inForce);"),
            ("forget that the handle has no button capture", "        d->NoButtons = TRUE;", ""),
            ("report the rejected flags",
             "        d->NoButtons = TRUE;\n        *inForce = 0;",
             "        d->NoButtons = TRUE;\n        *inForce = flags;"),
            ("keep the older-peer state on a new handle", "    d->NoButtons = FALSE;", ""),
            ("lose completion error at reset", "        if (!ok) SetLastError(error);", ""),
            ("use stale error after Stop", "    SetLastError(ERROR_OPERATION_ABORTED);", ""),
        ]),
        (str(mon_case / "monio.c"), "RDCHMON read-only capture", "808h strips", [
            ("send grab flag to 808h", "if (code == RDCHCTL_MOUSE_CAPTURE) flags &= ~RDCHMON_CAP_GRAB;", ""),
        ]),
        (str(mon_case / "rdchmon.c"), "RDCHMON worker stall", "stalled worker", [
            ("keep capture during a stall", "            if (!fresh) {\n                stalled = watch;",
             "            if (FALSE) {\n                stalled = watch;"),
            ("stall at exactly a second", "GetTickCount() - beat <= MON_STALL_MS",
             "GetTickCount() - beat < MON_STALL_MS"),
            ("compare a deadline that can wrap", "GetTickCount() - beat <= MON_STALL_MS",
             "GetTickCount() <= beat + MON_STALL_MS"),
            ("poll late", "        if (capture) timeout = 250;", "        if (capture) timeout = 500;"),
            ("poll only before issuing a mouse wait", "        if (capture) timeout = 250;",
             "        if (capture && !mouse) timeout = 250;"),
            ("poll even without capture", "        if (capture) timeout = 250;", "        timeout = 250;"),
            ("reissue the parked mouse wait", "                stalled = watch;\n                desired = 0;",
             "                stalled = watch;\n                desired = 0;\n                mouse = FALSE;"),
            ("forget to wake the parked worker",
             "if (InterlockedExchange((LONG *)&d->WakeOnTick, FALSE)) SetEvent(d->Changed);",
             "InterlockedExchange((LONG *)&d->WakeOnTick, FALSE);"),
            ("reapply without a recovery notice",
             "            } else if (stalled) {\n"
             "                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) goto lost;",
             "            } else if (stalled) {"),
        ]),
        (str(mon_case / "rdchmon.c"), "RDCHMON held handover", "held drag", [
            ("drop capture during a held drag", "BOOL driverButtons = !HookInstalled || held;",
             "BOOL driverButtons = !HookInstalled;"),
            ("keep driver capture after release", "AsActive && As.Held && As.Source != 0",
             "AsActive && As.Source != 0"),
            ("wait for the timer to hand over after release", "    else if (As.Source) UpdateCapture(FALSE);", ""),
            ("send shortcuts from modern driver grab replies",
             "button >= 3 && XKeysOn && !(mode & MON_BUTTON_GRAB) &&\n"
             "               (WinVer < 5 ? source != 0 : !source && !(mode & MON_BUTTON_PASSED))",
             "button >= 3 && XKeysOn && (WinVer < 5 ? source != 0 && !(mode & MON_BUTTON_GRAB) : "
             "!(mode & MON_BUTTON_PASSED))"),
        ]),
        (str(mon_case / "rdchmon.c"), "RDCHMON lost middle release", "lost release", [
            ("skip the start sample",
             "As.MiddleSeen = source && (GetAsyncKeyState(VK_MBUTTON) & 0x8001);",
             "As.MiddleSeen = FALSE;"),
            ("ignore the current down bit at start",
             "As.MiddleSeen = source && (GetAsyncKeyState(VK_MBUTTON) & 0x8001);",
             "As.MiddleSeen = source && (GetAsyncKeyState(VK_MBUTTON) & 1);"),
            ("skip the tick sample", "SHORT middle = GetAsyncKeyState(VK_MBUTTON);", "SHORT middle = 0;"),
            ("ignore a completed press on the tick",
             "if (middle & 0x8001) As.MiddleSeen", "if (middle & 0x8000) As.MiddleSeen"),
            ("ignore a held press on the tick",
             "if (middle & 0x8001) As.MiddleSeen", "if (middle & 1) As.MiddleSeen"),
            ("release before seeing down", "if (As.MiddleSeen && !(middle & 0x8000))",
             "if (!(middle & 0x8000))"),
            ("treat a pressed-since bit as still down", "if (As.MiddleSeen && !(middle & 0x8000))",
             "if (As.MiddleSeen && !(middle & 0x8001))"),
            ("keep capture after a lost release", "            AsRelease();\n            if (!AsActive) return;",
             "            As.Held = FALSE;\n            if (!AsActive) return;"),
        ]),
        (str(mon_case / "rdchmon.c"), "RDCHMON button paths", "button paths", [
            ("keep X capture on Windows 2000 and later", "WinVer < 5 && XKeysOn ?", "XKeysOn ?"),
            ("disable the legacy driver X route", "WinVer < 5 && XKeysOn ?", "FALSE ?"),
            ("swap the back and forward shortcuts", "SendKeys(button == 3 ? &BackKeys : &FwdKeys)",
             "SendKeys(button == 3 ? &FwdKeys : &BackKeys)"),
            ("send shortcuts during autoscroll",
             "    } else if (AsActive) {\n        /* The hook and a device",
             "    } else if (AsActive && button < 3) {\n        /* The hook and a device"),
        ]),
        (str(mon_case / "rdchmon.c"), "RDCHMON observed X", "observed X drops", [
            ("send shortcuts for queued observations",
             "As.EndedAt - (DWORD)GetMessageTime() <= AS_POST_MAX_AGE", "FALSE"),
        ]),
        (str(mon_case / "monio.c"), "RDCHMON mouse reply", "capture loss", [
            ("accept short header", "if (got < 2 * sizeof(ULONG)) return FALSE;",
             "if (got < sizeof(ULONG)) return FALSE;"),
            ("ignore empty answer", "*lost = mouse->Count == 0;", "*lost = FALSE;"),
            ("treat all answers as loss", "*lost = mouse->Count == 0;", "*lost = TRUE;"),
            ("ignore dropped capture",
             "*reapply = !mouse->Flags || ((capture & ~RDCHMON_CAP_GRAB) & ~mouse->Flags);",
             "*reapply = FALSE;"),
            ("reapply even when capture is in force",
             "*reapply = !mouse->Flags || ((capture & ~RDCHMON_CAP_GRAB) & ~mouse->Flags);",
             "*reapply = *lost;"),
            ("ignore zero flags with grab alone", "!mouse->Flags || ((capture &",
             "((capture &"),
            ("compare grab on nonzero reply", "(capture & ~RDCHMON_CAP_GRAB) & ~mouse->Flags",
             "capture & ~mouse->Flags"),
        ]),
        ("ntinput.c", "RDCHMON grab input", "809h rejects a short", [
            ("missing grab input size check", "(capture && in < sizeof(ULONG))",
             "(code == RDCHCTL_MOUSE_CAPTURE && in < sizeof(ULONG))"),
        ]),
        ("ntinput.c", "RDCHMON dispatch wheel", "zoom third LONG", [
            ("missing zoom LONG", "if (three) out[2] = ZoomAccum;", "if (three) out[2] = 0;"),
        ]),
        (str(mon_case / "monio.c"), "RDCHMON close and reopen", "lifetime ", [
            ("drain before close",
             "    CloseHandle(d->Dev);\n    d->Dev = INVALID_HANDLE_VALUE;\n    Drain(&d->WheelIo);",
             "    Drain(&d->WheelIo);\n    CloseHandle(d->Dev);\n    d->Dev = INVALID_HANDLE_VALUE;"),
            ("skip wheel drain", "    Drain(&d->WheelIo);", "    (void)d->WheelIo;"),
            ("skip mouse drain", "    Drain(&d->MouseIo);", "    (void)d->MouseIo;"),
            ("skip control drain", "    Drain(&d->ControlIo);", "    (void)d->ControlIo;"),
            ("skip close on reopen", "    MonCloseDevice(d);", "    (void)d;"),
        ]),
    ):
        check_mutants(sources, opts, "tmonctl", suite, "FAIL ctl: " + prefix,
                      mutants, result_name="tmondispatch", included_source=target,
                      flags=flags, env=env)

directory = Path(build_dir) / "tmonmessages"
directory.mkdir()
exe = str(directory / "tmonmessages.exe")
message_sources = [str(mon_case / file) for file in ("test/tmonmessages.c", "monlogic.c")]
message_opts = ["-I", str(mon_case), "-I", str(source_root / "src/include"),
                "kernel32.lib", "user32.lib", "gdi32.lib", "advapi32.lib"]
message_flags = ["/nologo", "/Gy"]
result = run([cl, *message_flags, *message_opts, *message_sources,
              "/Fe" + exe, "/link", "/OPT:REF"], harness_env(), directory)
ok = result.returncode == 0
step("build tmonmessages", ok, short((result.stdout + result.stderr).splitlines(), "error"))
if ok:
    run_test("tmonmessages loop exit", exe, "loop-exit")
    run_test("tmonmessages teardown", exe, "teardown")
if ok and run_test("tmonmessages", exe):
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON Esc hot key", "FAIL hot key ", [
        ("skip registration",
         "RegisterHotKey(MonWnd, AS_ESCAPE_ID, 0, VK_ESCAPE)", "FALSE"),
        ("register before activation",
         "    AsActive = TRUE;\n    /* NT 3.x can miss a polled Esc while another program has focus. */\n"
         "    if (WinVer < 4)\n        AsEscapeRegistered = RegisterHotKey(MonWnd, AS_ESCAPE_ID, 0, VK_ESCAPE);",
         "    if (WinVer < 4)\n        AsEscapeRegistered = RegisterHotKey(MonWnd, AS_ESCAPE_ID, 0, VK_ESCAPE);\n"
         "    AsActive = TRUE;"),
        ("register on the marker", "RegisterHotKey(MonWnd,", "RegisterHotKey(AsMark,"),
        ("require a modifier", "AS_ESCAPE_ID, 0, VK_ESCAPE", "AS_ESCAPE_ID, MOD_CONTROL, VK_ESCAPE"),
        ("register another key", "AS_ESCAPE_ID, 0, VK_ESCAPE", "AS_ESCAPE_ID, 0, VK_RETURN"),
        ("register on NT 4.0", "    if (WinVer < 4)\n        AsEscapeRegistered",
         "    if (WinVer <= 4)\n        AsEscapeRegistered"),
        ("abort capture on refusal",
         "        AsEscapeRegistered = RegisterHotKey(MonWnd, AS_ESCAPE_ID, 0, VK_ESCAPE);",
         "        if (!(AsEscapeRegistered = RegisterHotKey(MonWnd, AS_ESCAPE_ID, 0, VK_ESCAPE))) return FALSE;"),
        ("remove unowned hot key", "    if (AsEscapeRegistered) {", "    {"),
        ("leave hot key installed", "        UnregisterHotKey(MonWnd, AS_ESCAPE_ID);", ""),
        ("ignore the message", "        if (wp == AS_ESCAPE_ID && AsEscapeRegistered) AsEnd();", ""),
        ("accept another id", "wp == AS_ESCAPE_ID && AsEscapeRegistered", "AsEscapeRegistered"),
        ("accept a queued unowned message", "wp == AS_ESCAPE_ID && AsEscapeRegistered", "wp == AS_ESCAPE_ID"),
        ("poll Esc on NT 3.x", "WinVer >= 4 && (GetAsyncKeyState(VK_ESCAPE) & 0x8000)",
         "GetAsyncKeyState(VK_ESCAPE) & 0x8000"),
        ("drop the NT 4.0 poll", "(WinVer >= 4 && (GetAsyncKeyState(VK_ESCAPE) & 0x8000))", "FALSE"),
        ("leave hot key at message loop exit", "        AsEnd();\n        SetEvent(Stop);",
         "        SetEvent(Stop);", "loop-exit"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON UI", "FAIL ", [
        ("no source bound", "        if (source > (sizeof(Devices) / sizeof(Devices[0]))) return 0;", ""),
        ("no source release", "        PassMiddle(FALSE);\n    }\n    if (AsActive",
         "        (void)0;\n    }\n    if (AsActive"),
        ("autoscroll survives loss", "    if (AsActive && As.Source == wp) AsEnd();", ""),
        ("zoom survives loss", "        if (ZoomSource == wp) EndZoom();", ""),
        ("replay observed click", "        if (mode & MON_BUTTON_PASSED) return;", ""),
        ("hook swallows without a writable handle", "BOOL swallow = HookWriters != 0;",
         "BOOL swallow = HookWriters == 0;"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON capture loss", "FAIL capture loss", [
        ("ignore notice", "    case WM_MON_CAPTURE_LOST:\n    case WM_MON_DEVICE_LOST:",
         "    case WM_MON_DEVICE_LOST:"),
        ("end unrelated autoscroll", "if (AsActive && As.Source == wp) AsEnd();",
         "if (AsActive) AsEnd();"),
        ("release every source", "PassedMiddle &= ~(1UL << wp);", "PassedMiddle = 0;"),
        ("end zoom on capture loss", "        if (msg == WM_MON_CAPTURE_LOST) return 0;", ""),
        ("skip worker post", "            if (captureLost) {\n"
         "                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) goto lost;",
         "            if (captureLost) {"),
        ("post as device loss", "            if (captureLost) {\n"
         "                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) goto lost;",
         "            if (captureLost) {\n"
         "                if (!PostMessageA(MonWnd, WM_MON_DEVICE_LOST, source, 0)) goto lost;"),
        ("wrong capture loss source", "            if (captureLost) {\n"
         "                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) goto lost;",
         "            if (captureLost) {\n"
         "                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source + 1, 0)) goto lost;"),
        ("skip worker reapply", "            if (reapply) InterlockedExchange((LONG *)&d->Refresh, 1);\n"
         "            mouse = FALSE;", "            mouse = FALSE;"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON Ctrl hook", "FAIL zoom ", [
        ("omit explicit Left Ctrl", "key->Vk == VK_LCONTROL_ ||", "FALSE ||"),
        ("omit generic Left Ctrl", "(key->Vk == VK_CONTROL && !(key->Flags & LLKHF_EXTENDED_))", "FALSE"),
        ("include generic Right Ctrl", " && !(key->Flags & LLKHF_EXTENDED_)", ""),
        ("include other keys", "key->Vk == VK_LCONTROL_ ||", "TRUE ||"),
        ("accept shortcut tag as own", "key->ExtraInfo == MON_ZOOM_TAG",
         "key->ExtraInfo == MON_ZOOM_TAG || key->ExtraInfo == RDCHMON_INJECTED"),
        ("test wrong up flag", "(key->Flags & LLKHF_UP_) != 0", "(key->Flags & LLKHF_EXTENDED_) != 0"),
        ("pass own break", "                return 1;\n            }\n            result = CallNextHookEx(ZoomHook",
         "                return CallNextHookEx(ZoomHook, code, wp, lp);\n            }\n            result = CallNextHookEx(ZoomHook"),
        ("update before chain acceptance", "if (!result) MonZoomKey(&Zoom, tagged, up);",
         "MonZoomKey(&Zoom, tagged, up);"),
        ("return success after a veto", "            return result;\n        }",
         "            return 0;\n        }"),
        ("guard hook with ZoomBusy", "        if ((key->Vk == VK_LCONTROL_",
         "        if (!ZoomBusy && (key->Vk == VK_LCONTROL_"),
        ("install mouse hook", "SetZoomHook(WH_KEYBOARD_LL_", "SetZoomHook(WH_MOUSE_LL_"),
        ("inject generic Ctrl", "input.Event.Key.Vk = VK_LCONTROL_;", "input.Event.Key.Vk = VK_CONTROL;"),
        ("omit scan code", "input.Event.Key.Scan = 0x1D;", "input.Event.Key.Scan = 0;"),
        ("omit keyboard tag", "input.Event.Key.ExtraInfo = MON_ZOOM_TAG;", "input.Event.Key.ExtraInfo = 0;"),
        ("ignore probe install failure", "if (!InjectZoom(NULL, MON_HOOK_INSTALL, 0) ||",
         "if ((InjectZoom(NULL, MON_HOOK_INSTALL, 0), FALSE) ||"),
        ("ignore probe remove failure", "!InjectZoom(NULL, MON_HOOK_REMOVE, 0)) return;",
         "(InjectZoom(NULL, MON_HOOK_REMOVE, 0), FALSE)) return;"),
        ("stop timer with hook alone", "if (Zoom.Own || Zoom.Hook) return SetTimer",
         "if (Zoom.Own) return SetTimer"),
        ("stop timer on early tick", "if (MonZoomExpire(&Zoom, InjectZoom, NULL, GetTickCount()))\n"
         "                UpdateZoomTimer(wnd);",
         "if (!MonZoomExpire(&Zoom, InjectZoom, NULL, GetTickCount())) KillTimer(wnd, ZOOM_TIMER_ID);\n"
         "            else UpdateZoomTimer(wnd);"),
        ("stop timer after missed break", "if (MonZoomExpire(&Zoom, InjectZoom, NULL, GetTickCount()))\n"
         "                UpdateZoomTimer(wnd);",
         "if (MonZoomExpire(&Zoom, InjectZoom, NULL, GetTickCount())) KillTimer(wnd, ZOOM_TIMER_ID);"),
        ("leave zoom on lock", "if (wp == 2 || wp == 6 || wp == 7)", "if (wp == 2 || wp == 6)"),
        ("leave zoom on disconnect", "if (wp == 2 || wp == 6 || wp == 7)", "if (wp == 6 || wp == 7)"),
        ("leave zoom on end session", "    case WM_ENDSESSION:\n        EndZoom();",
         "    case WM_ENDSESSION:"),
        ("scroll with own Ctrl", "if (EndZoom()) ChannelScroll", "ChannelScroll"),
        ("shortcut with own Ctrl", "if (EndZoom()) SendKeys", "SendKeys"),
        ("autoscroll with own Ctrl", "EndZoom() && AsStart", "AsStart"),
        ("exception installs hook", "if (Zoom.Own) InjectZoom(NULL, MON_CTRL_UP, 0);\n        Interlocked",
         "if (Zoom.Own) { InjectZoom(NULL, MON_HOOK_INSTALL, 0); InjectZoom(NULL, MON_CTRL_UP, 0); }\n        Interlocked"),
        ("exception sends twice", "if (Zoom.Own) InjectZoom(NULL, MON_CTRL_UP, 0);\n        Interlocked",
         "if (Zoom.Own) { InjectZoom(NULL, MON_CTRL_UP, 0); InjectZoom(NULL, MON_CTRL_UP, 0); }\n        Interlocked"),
        ("exception ignores injection guard", "    if (!InterlockedExchange(&ZoomBusy, 1)) {", "    {"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON stop contract",
                  "FAIL teardown ", [
        ("exit released with a break owed",
         "ExitProcess(owed ? RDCHMON_EXIT_INPUT_OWED : RDCHMON_EXIT_RELEASED);",
         "ExitProcess(RDCHMON_EXIT_RELEASED);", "teardown"),
        ("mark the window with a break owed",
         "if (!owed) SetWindowLongA(MonWnd, RDCHMON_MARK_INDEX, RDCHMON_RELEASED_MARK);",
         "SetWindowLongA(MonWnd, RDCHMON_MARK_INDEX, RDCHMON_RELEASED_MARK);", "teardown"),
        ("mark the window after the joins",
         "        if (!owed) SetWindowLongA(MonWnd, RDCHMON_MARK_INDEX, RDCHMON_RELEASED_MARK);\n", "",
         "teardown"),
        ("trust an injection the hook did not see", "&& !Zoom.Hook) Zoom.Own = 0;",
         ") Zoom.Own = 0;", "teardown"),
        ("skip the final break",
         "        if (Zoom.Own && InjectZoom(NULL, MON_CTRL_UP, 0) && !Zoom.Hook) Zoom.Own = 0;\n", "",
         "teardown"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())

    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON mouse delivery", "FAIL mouse ", [
        ("end driver autoscroll when the hook returns",
         "    SyncHookButtons();\n    if (!HookTid) return;",
         "    static BOOL seen;\n\n    SyncHookButtons();\n"
         "    if (seen != HookInstalled) {\n        seen = HookInstalled;\n        AsEnd();\n    }\n"
         "    if (!HookTid) return;"),
        ("keep posting the failed answer",
         "if (!PostMessageA(MonWnd, WM_MON_BUTTON, e->Buttons, source | mode))\n            return FALSE;",
         "if (!PostMessageA(MonWnd, WM_MON_BUTTON, e->Buttons, source | mode))\n            continue;"),
        ("keep counting an older peer as writable", "                if (!d->Io.CanGrab) {",
         "                if (!d->Io.CanGrab && (d->Capture & RDCHMON_CAP_GRAB)) {"),
        ("pair a press that failed to post",
         "if (PostMessageA(MonWnd, WM_MON_BUTTON, 1U << (2 * b), mode))",
         "if ((PostMessageA(MonWnd, WM_MON_BUTTON, 1U << (2 * b), mode), TRUE))"),
        ("pass a swallowed press's release", "                if (swallow) return 1;", ""),
        ("ignore a failed release",
         "if (!PostMessageA(MonWnd, WM_MON_BUTTON, 2U << (2 * b), mode))\n"
         "                    InterlockedIncrement((LONG *)&HookEpoch);",
         "PostMessageA(MonWnd, WM_MON_BUTTON, 2U << (2 * b), mode);"),
        ("skip timer cleanup", "    SyncHookButtons();\n    if (!HookTid)", "    if (!HookTid)"),
        ("open the process in the hook", "grab || (b == 2 && HookMiddle)",
         "grab || (b == 2 && MiddleMode && !Excluded())"),
        ("do not refresh cached exclusion",
         "            InterlockedExchange((LONG *)&HookMiddle, MiddleMode && !Excluded());", ""),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON full worker queue", "FAIL mouse full queue ", [
        ("ignore a refused button", "} else if (!PostButtons(d, got)) {",
         "} else if (!PostButtons(d, got) && FALSE) {"),
        ("retry a refused notice with the handle open", "            if (captureLost) {\n"
         "                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) goto lost;",
         "            if (captureLost) {\n"
         "                while (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) {\n"
         "                    if (WaitForSingleObject(Stop, 20) != WAIT_TIMEOUT) goto lost;\n"
         "                }"),
        ("retry a refused stall recovery with the handle open", "            } else if (stalled) {\n"
         "                if (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) goto lost;",
         "            } else if (stalled) {\n"
         "                while (!PostMessageA(MonWnd, WM_MON_CAPTURE_LOST, source, 0)) {\n"
         "                    if (WaitForSingleObject(Stop, 20) != WAIT_TIMEOUT) goto lost;\n"
         "                }"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON mouse recovery", "FAIL mouse ", [
        ("ignore hook activity", "        InterlockedExchange((LONG *)&HookEvent, TRUE);", ""),
        ("assume the pointer moved", "if (HookPositionValid && (p.x != HookPosition.x || p.y != HookPosition.y))",
         "if (HookPositionValid)"),
        ("reinstall too early", "now - HookLastEvent >= MON_POLL_MS", "now - HookLastEvent >= MON_POLL_MS - 1"),
        ("never request replacement", "PostThreadMessageA(HookTid, WM_MON_REHOOK, 0, 0)", "FALSE"),
        ("ignore the retry message", "if (msg.message == WM_MON_REHOOK)", "if (FALSE)"),
        ("skip replacement cleanup",
         "                InterlockedIncrement((LONG *)&HookEpoch);\n                HookObserved = 0;",
         "                HookObserved = 0;"),
        ("drop owed releases on replacement", "                HookObserved = 0;\n                if (Hook)",
         "                HookObserved = HookSwallow = 0;\n                if (Hook)"),
        ("keep stale pairing on a fresh press", "                HookSwallow &= ~bit;\n                HookObserved &= ~bit;\n                if (HookWindowStalled())",
         "                HookObserved &= ~bit;\n                if (HookWindowStalled())"),
        ("accept a queued press from before replacement", "if (!source && HIWORD(lp) != SyncHookButtons()) return 0;", ""),
        ("never fall back to driver capture", "BOOL driverButtons = !HookInstalled || held;", "BOOL driverButtons = FALSE;"),
        ("always use driver capture", "BOOL driverButtons = !HookInstalled || held;", "BOOL driverButtons = TRUE;"),
        ("do not retry a failed hook", "(!HookInstalled || HookMoved)", "(HookInstalled && HookMoved)"),
        ("stop pumping while the hook exits",
         "    while (MsgWaitForMultipleObjects(1, &HookThreadHandle, FALSE, INFINITE,\n"
         "                                     QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)\n"
         "        PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE);",
         "    WaitForSingleObject(HookThreadHandle, INFINITE);"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON handle negotiation", "FAIL mouse ", [
        ("skip initial zero capture", " || firstCapture ||", " ||"),
        ("keep asking the older peer to capture",
         "if (!failed && !d->Io.NoButtons && (caps & RDCHCAP_MOUSE_CAPTURE) &&\n            (InterlockedExchange",
         "if (!failed && (caps & RDCHCAP_MOUSE_CAPTURE) &&\n            (InterlockedExchange"),
        ("count before capture succeeds",
         "            if (!MonSetCapture(&d->Io, Stop, desired, &capture)) {",
         "            if (!hookWriter && d->Io.CanGrab) {\n"
         "                InterlockedIncrement((LONG *)&HookWriters);\n"
         "                hookWriter = TRUE;\n"
         "            }\n"
         "            if (!MonSetCapture(&d->Io, Stop, desired, &capture)) {"),
        ("count only when grab is active", "                } else if (!hookWriter) {",
         "                } else if (!hookWriter && (capture & RDCHMON_CAP_GRAB)) {"),
        ("skip negotiation after reopen", "        haveCaps = wheel = mouse = stalled = FALSE;",
         "        wheel = mouse = stalled = FALSE;"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON device loss", "FAIL mouse ", [
        ("close after posting loss",
         "        MonCloseDevice(&d->Io);\n"
         "        InterlockedExchange((LONG *)&d->Confirmed, 0);\n"
         "        InterlockedExchange((LONG *)&d->Confirming, FALSE);\n"
         "        if (!PostDeviceLoss(source)) break;",
         "        InterlockedExchange((LONG *)&d->Confirmed, 0);\n"
         "        InterlockedExchange((LONG *)&d->Confirming, FALSE);\n"
         "        if (!PostDeviceLoss(source)) break;\n        MonCloseDevice(&d->Io);"),
        ("keep the lost handle's confirmed flags", "        InterlockedExchange((LONG *)&d->Confirmed, 0);", ""),
        ("close while still counted",
         "lost:\n        if (hookWriter) {",
         "lost:\n        MonCloseDevice(&d->Io);\n        if (hookWriter) {"),
        ("wait without retrying device loss", "while (!PostMessageA(MonWnd, WM_MON_DEVICE_LOST, source, 0))",
         "if (!PostMessageA(MonWnd, WM_MON_DEVICE_LOST, source, 0))"),
        ("skip retry for device loss",
         "        if (!PostDeviceLoss(source)) break;",
         "        PostMessageA(MonWnd, WM_MON_DEVICE_LOST, source, 0);"),
        ("reopen before loss is accepted",
         "        if (!PostDeviceLoss(source)) break;\n"
         "        InterlockedExchange((LONG *)&d->WakeOnTick, FALSE);\n"
         "        haveCaps = wheel = mouse = stalled = FALSE;\n        capture = 0;\n"
         "        if (!MonReopenDevice(&d->Io, d->Name, Stop)) break;",
         "        InterlockedExchange((LONG *)&d->WakeOnTick, FALSE);\n"
         "        haveCaps = wheel = mouse = stalled = FALSE;\n        capture = 0;\n"
         "        if (!MonReopenDevice(&d->Io, d->Name, Stop)) break;\n"
         "        if (!PostDeviceLoss(source)) break;"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON stalled window", "FAIL mouse ", [
        ("seed the timer after starting the hook",
         "    InterlockedExchange((LONG *)&HookWindowTick, GetTickCount());\n"
         "    if (Features & MON_HOOK) {\n"
         "        SetMouseHook = (HOOK_FN)GetProcAddress(user, \"SetWindowsHookExA\");\n"
         "        if (SetMouseHook) {\n"
         "            HookLastEvent = (DWORD)HookWindowTick;\n"
         "            HookThreadHandle = CreateThread(NULL, 0, HookThread, inst, 0, &HookTid);\n"
         "            if (!HookThreadHandle) HookTid = 0;\n        }\n    }",
         "    if (Features & MON_HOOK) {\n"
         "        SetMouseHook = (HOOK_FN)GetProcAddress(user, \"SetWindowsHookExA\");\n"
         "        if (SetMouseHook) {\n"
         "            HookLastEvent = GetTickCount();\n"
         "            HookThreadHandle = CreateThread(NULL, 0, HookThread, inst, 0, &HookTid);\n"
         "            if (!HookThreadHandle) HookTid = 0;\n        }\n    }\n"
         "    InterlockedExchange((LONG *)&HookWindowTick, GetTickCount());"),
        ("seed the timer only with a hook",
         "    InterlockedExchange((LONG *)&HookWindowTick, GetTickCount());\n    if (Features & MON_HOOK) {",
         "    if (Features & MON_HOOK) {\n        InterlockedExchange((LONG *)&HookWindowTick, GetTickCount());"),
        ("do not publish timer ticks", "            InterlockedExchange((LONG *)&HookWindowTick, now);", ""),
        ("stall at exactly a second", "GetTickCount() - beat <= MON_STALL_MS",
         "GetTickCount() - beat < MON_STALL_MS"),
        ("stall during a long window call", "GetTickCount() - beat <= MON_STALL_MS",
         "GetTickCount() - beat <= 499"),
        ("compare a deadline that can wrap", "GetTickCount() - beat <= MON_STALL_MS",
         "GetTickCount() <= beat + MON_STALL_MS"),
        ("keep taking new presses",
         "                if (HookWindowStalled())\n                    return CallNextHookEx(Hook, code, wp, lp);",
         "                HookWindowStalled();"),
        ("post a press despite passing it on",
         "                if (HookWindowStalled())\n                    return CallNextHookEx(Hook, code, wp, lp);",
         "                if (HookWindowStalled()) {\n"
         "                    PostMessageA(MonWnd, WM_MON_BUTTON, 1U << (2 * b), mode);\n"
         "                    return CallNextHookEx(Hook, code, wp, lp);\n                }"),
        ("pass an owed release during a stall", "            } else if ((HookSwallow | HookObserved) & bit) {",
         "            } else if (((HookSwallow | HookObserved) & bit) && !HookWindowStalled()) {"),
        ("do not invalidate queued presses",
         "        HookStallTick = beat;\n        InterlockedIncrement((LONG *)&HookEpoch);",
         "        HookStallTick = beat;"),
        ("invalidate for every stalled press", "if (!HookStalled || HookStallTick != beat)", "if (TRUE)"),
        ("miss a new stall without an intervening press", "if (!HookStalled || HookStallTick != beat)",
         "if (!HookStalled)"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON middle handover", "FAIL mouse ", [
        ("let hook middle bypass permission",
         "if (HookPress && (grab || (b == 2 && HookMiddle) ||\n                                  (b >= 3 && HookXButtons)))",
         "if ((HookPress && (grab || (b >= 3 && HookXButtons))) || (b == 2 && HookMiddle))"),
        ("let hook grab bypass permission",
         "if (HookPress && (grab || (b == 2 && HookMiddle) ||\n                                  (b >= 3 && HookXButtons)))",
         "if (grab || (HookPress && ((b == 2 && HookMiddle) || (b >= 3 && HookXButtons))))"),
        ("grant permission during an in-progress capture request", "(HookPress || !d->Confirming) &&", ""),
        ("grant permission with a confirmed grab",
         "!(d->Confirmed & (RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB))",
         "!(d->Confirmed & RDCHMON_CAP_MIDDLE)"),
        ("withhold permission for X capture",
         "!(d->Confirmed & (RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB))", "!d->Confirmed"),
        ("publish current requested flags", "InterlockedExchange((LONG *)&d->Confirmed, capture);",
         "InterlockedExchange((LONG *)&d->Confirmed, d->Capture);"),
        ("publish before posting old replies", "WaitForSingleObject(events[3], 0) == WAIT_OBJECT_0",
         "FALSE"),
        ("keep permission when asking for driver capture",
         "        InterlockedExchange((LONG *)&HookPress, FALSE);", ""),
        ("grant permission before the timer",
         "            HookLastEvent = (DWORD)HookWindowTick;",
         "            HookLastEvent = (DWORD)HookWindowTick;\n            InterlockedExchange((LONG *)&HookPress, TRUE);"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON autoscroll handover and marker", "FAIL mouse ", [
        ("dismiss on the other source's middle copy",
         "        if (button == 2 && As.Held && (!source != !As.Source)) return;", ""),
        ("show the marker without a writer", "if (AsCanShowMarker()) {", "if (TRUE) {"),
        ("keep the marker after losing the last writer", "if (!AsCanShowMarker()) {", "if (FALSE) {"),
        ("ignore release position",
         "if (As.Dragged || (GetCursorPos(&p) && AsOutsideDeadZone(p.x - As.O.x, p.y - As.O.y)))",
         "if (As.Dragged)"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON scroll target", "FAIL mouse ", [
        ("send scroll to the enumerated ancestor", "return GetParent(f.Found);", "return w;"),
    ], included_source=str(mon_case / "monscroll.h"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON autoscroll buttons", "FAIL mouse ", [
        ("leave an old left press pending", "    GetAsyncKeyState(VK_LBUTTON);", ""),
        ("leave an old right press pending", "    GetAsyncKeyState(VK_RBUTTON);", ""),
        ("ignore brief clicks", "VK_XBUTTON2_)) & 0x8001", "VK_XBUTTON2_)) & 0x8000"),
        ("ignore a held button", "VK_XBUTTON2_)) & 0x8001", "VK_XBUTTON2_)) & 1"),
        ("leave an old X1 press pending", "    GetAsyncKeyState(VK_XBUTTON1_);", ""),
        ("leave an old X2 press pending", "    GetAsyncKeyState(VK_XBUTTON2_);", ""),
        ("ignore X1 on the tick", "GetAsyncKeyState(VK_XBUTTON1_) | GetAsyncKeyState(VK_XBUTTON2_)",
         "GetAsyncKeyState(VK_XBUTTON2_)"),
        ("ignore X2 on the tick", "GetAsyncKeyState(VK_XBUTTON1_) | GetAsyncKeyState(VK_XBUTTON2_)",
         "GetAsyncKeyState(VK_XBUTTON1_)"),
        ("ignore a completed middle press at start",
         "As.MiddleSeen = source && (GetAsyncKeyState(VK_MBUTTON) & 0x8001);",
         "As.MiddleSeen = source && (GetAsyncKeyState(VK_MBUTTON) & 0x8000);"),
        ("poll the middle of a hook-owned autoscroll", "    if (As.Held && As.Source) {",
         "    if (As.Held) {"),
        ("poll when the hook acts", "(!HookPress && ((GetAsyncKeyState", "(((GetAsyncKeyState"),
        ("skip polling whenever the hook is installed", "(!HookPress && ((GetAsyncKeyState",
         "(!HookInstalled && ((GetAsyncKeyState"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON X hook", "FAIL mouse ", [
        ("forget that a queued press was taken during a grab", "                    if (grab) mode |= MON_BUTTON_GRAB;", ""),
        ("ignore enabled X buttons", "(b >= 3 && HookXButtons)", "FALSE"),
        ("always take X buttons", "(b >= 3 && HookXButtons)", "(b >= 3)"),
        ("read X setting on the hook thread", "(b >= 3 && HookXButtons)", "(b >= 3 && WinVer >= 5 && XKeysOn)"),
        ("take X buttons on NT 4.0", "HookXButtons, WinVer >= 5 && XKeysOn", "HookXButtons, XKeysOn"),
        ("let X bypass hook permission",
         "if (HookPress && (grab || (b == 2 && HookMiddle) ||\n                                  (b >= 3 && HookXButtons)))",
         "if ((HookPress && (grab || (b == 2 && HookMiddle))) || (b >= 3 && HookXButtons))"),
        ("send a shortcut for an observed X click", "!source && !(mode & MON_BUTTON_PASSED)", "!source"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON shortcut modifiers", "FAIL mouse ", [
        ("ignore physical modifiers", "if (state & 0x8000) pressed &= ~(1U << i);", ""),
        ("use the recently pressed bit", "if (state & 0x8000) pressed", "if (state & 1) pressed"),
        ("ignore Right Windows", "        if (i == 3) state |= GetAsyncKeyState(VK_RWIN_);", ""),
        ("ignore Left Windows", "state = GetAsyncKeyState(mod[i]);", "state = i == 3 ? 0 : GetAsyncKeyState(mod[i]);"),
        ("inject before sampling the full chord",
         "        if (state & 0x8000) pressed &= ~(1U << i);\n    }\n    for (i = 0; i < 4; i++) {\n"
         "        if (pressed & (1U << i)) KeyEvent(mod[i], i == 3, FALSE);",
         "        if (state & 0x8000) pressed &= ~(1U << i);\n"
         "        else KeyEvent(mod[i], i == 3, FALSE);"),
        ("release held modifiers", "        if (pressed & (1U << i)) KeyEvent(mod[i], i == 3, TRUE);",
         "        if (K->Mods & (1U << i)) KeyEvent(mod[i], i == 3, TRUE);"),
        ("release in press order", "    for (i = 3; i >= 0; i--) {",
         "    for (i = 0; i < 4; i++) {"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON autoscroll during zoom", "FAIL mouse ", [
        ("scroll while holding Ctrl", "    if (Zoom.Own) return;\n    vy = AsSpeedOf", "    vy = AsSpeedOf"),
        ("freeze the scroll clock during zoom", "    As.Last = now;", "    if (!Zoom.Own) As.Last = now;"),
        ("skip end conditions while zooming", "    As.Last = now;", "    As.Last = now;\n    if (Zoom.Own) return;"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON zoom retry timer", "FAIL zoom ", [
        ("rearm the timer for a dropped detent",
         "                timerFailed = !UpdateZoomTimer(wnd);\n            }",
         "            }\n            timerFailed = !UpdateZoomTimer(wnd);"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON close with an owed break", "FAIL exit ", [
        ("leave zoom on close", "if (EndZoom()) PostQuitMessage(0);",
         "if (!Zoom.Own) PostQuitMessage(0);"),
        ("quit while a break is owed", "if (EndZoom()) PostQuitMessage(0);",
         "EndZoom();\n        PostQuitMessage(0);"),
        ("keep autoscroll running on close", "        AsEnd();\n#ifdef MON_STATUS_PROGRAM\n",
         "#ifdef MON_STATUS_PROGRAM\n"),
        ("accept detents while closing", "!Closing && ZoomAvailable", "ZoomAvailable"),
        ("start an autoscroll while closing", "!Closing && SessionActive && middle", "SessionActive && middle"),
        ("restart the deadline on another close", "        if (Closing) return 0;", ""),
        ("wait until the deadline after Ctrl is released", "!Zoom.Own || GetTickCount() - CloseStarted",
         "GetTickCount() - CloseStarted"),
        ("quit before the deadline", ">= MON_CLOSE_MS", ">= MON_CLOSE_MS - 1"),
        ("keep waiting past the deadline", ">= MON_CLOSE_MS", "> MON_CLOSE_MS"),
        ("delay quit at end of session", "        if (!wp) return 0;\n        AsEnd();",
         "        if (!wp || Zoom.Own) return 0;\n        AsEnd();"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON exit retry", "FAIL exit ", [
        ("skip retry", "while (!PostMessageA(wnd, WM_CLOSE, 0, 0)) {",
         "if (!PostMessageA(wnd, WM_CLOSE, 0, 0)) {\n                ExitProcess(1);"),
        ("retry too soon", "Sleep(100);", "Sleep(50);"),
        ("time out too soon", "GetTickCount() - start >= 5000", "GetTickCount() - start >= 4900"),
        ("reject a post at the deadline", "GetTickCount() - start > 5000", "GetTickCount() - start >= 5000"),
        ("retry even after the deadline", "                if (GetTickCount() - start > 5000) ExitProcess(1);", ""),
        ("report success when the queue stays full", "if (GetTickCount() - start >= 5000) ExitProcess(1);",
         "if (GetTickCount() - start >= 5000) ExitProcess(0);"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())
    check_mutants(message_sources, message_opts, "tmonmessages", "RDCHMON autoscroll cleanup", "FAIL mouse ", [
        ("keep autoscroll after position failure", "if (!GetCursorPos(&p)) {\n        AsEnd();",
         "if (!GetCursorPos(&p)) {"),
        ("keep autoscroll on session change", "            EndZoom();\n            AsEnd();",
         "            EndZoom();"),
        ("ignore a remote connect", "wp == 1 || wp == 3 || wp == 8", "wp == 1 || wp == 8"),
        ("start autoscroll while disconnected", "if (!Closing && SessionActive && middle && !Excluded()",
         "if (!Closing && middle && !Excluded()"),
    ], included_source=str(mon_case / "rdchmon.c"), flags=message_flags, env=harness_env())

r = run([cl] + kernel_flags + ["-I", stage_src, contract_c, "/Fo" + os.path.join(build_dir, "contract_kernel.obj")],
        kernel_env(), build_dir)
step("contract kernel", r.returncode == 0, short((r.stdout + r.stderr).splitlines(), "error"))

# Compile the real hand-back implementation and its caller against the DDK.
for module in ("ntps2", "smbtp"):
    source = os.path.join(stage_src, module + ".c")
    obj = os.path.join(build_dir, module + "_kernel.obj")
    r = run([cl] + kernel_flags + ["-I", stage_src, "-I", host_dir,
                                   "-I", os.path.join(source_root, "src/include"),
                                   source, "/Fo" + obj], kernel_env(), build_dir)
    step("kernel " + module, r.returncode == 0, short((r.stdout + r.stderr).splitlines(), "error"))

r = run([cl, "/nologo", "/c", "/W3", "/WX", "-DUSB_HARNESS", "-DPLAT_I2C_NT_FIXTURE",
         "-DPLAT_NT_CALL=", "-I", stage_src,
         contract_c, "/Fo" + os.path.join(build_dir, "contract_harness.obj")],
        harness_env(), build_dir)
step("contract harness", r.returncode == 0, short((r.stdout + r.stderr).splitlines(), "error"))

smb_image = next(image for image in wdm_build.IMAGES if image.function == "smb")
step("WDM SMBus source list",
     ("common/winusbnt", "acpi.c") not in nt_build.image_sources(smb_image))

# Build the input images with the same compilers, import lists and link-map
# checks as the normal build entry points, in a separate output directory.
run_legacy_builds(build_paths)

wdk = wdm_build.kit_path()
if not wdk.is_dir():
    step("WDM builds", False, "WinDDK71 kit missing at %s (set WINDDK71DIR)" % wdk)
else:
    touch = source_root / "src/wdm"
    touch_design = (Path(root) / "docs/design/0002-touch.md").read_text(encoding="ascii")
    control_design = touch_design.split("### 23.3 ", 1)[1].split("### 23.4 ", 1)[0]
    documents_count = "F0h always reports `ndev` as 1" in control_design
    step("RDCTOUCH Get info transport count", documents_count,
         "" if documents_count else "section 23.3 must state the F0h ndev exception")
    core = touch.parent / "core/touch/core"
    probe_dir = Path(build_dir) / "trdcprobe"
    probe_dir.mkdir(exist_ok=True)
    run_tleg(touch, probe_dir)
    probe_exe = probe_dir / "trdcprobe.exe"
    probe_options = [cl, "/nologo", "/W3", "/WX", "/MT", "/D_WIN32_WINNT=0x0500",
                     "/I" + str(touch / "test"), "/I" + str(touch.parent / "include")]
    probe_options += ["/I" + str(touch.parent / folder) for folder in ("core/calib", "core/store")]
    probe_libraries = [core / "twcfg.c", touch.parent / "core/calib/calib.c",
                       *[touch.parent / "core/store" / name for name in ("inifmt.c", "rdchcrc.c")], touch.parent / "core/diag/rdchdiag.c",
                       touch.parent / "core/status/rdchlive.c",
                       "user32.lib", "advapi32.lib"]
    result = run([*probe_options, touch / "test/trdcprobe.c", "/Fe" + str(probe_exe),
                  *probe_libraries], harness_env(), probe_dir)
    step("build trdcprobe", result.returncode == 0,
         "" if result.returncode == 0 else (result.stdout + result.stderr).strip())
    if result.returncode == 0:
        for case in ("poll", "held-early", "held-already-down", "held-no-gesture",
                     "held-momentary", "held-changing-id", "hold", "hold-sampled-left", "hold-sampled-right", "hold-sampled-short",
                     "replug", "replug-no-unplug", "replug-no-old-poll",
                     "replug-wrong-error", "replug-not-ready", "replug-revived-old",
                     "replug-revived-after-fresh", "replug-version-revived",
                     "replug-fresh-version-invalid", "replug-no-fresh",
                     "replug-fresh-error", "replug-fresh-invalid", "replug-port",
                     "replug-port-open-error", "replug-port-unplug-error", "replug-port-plug-error",
                     "replug-port-delayed-retire", "replug-port-no-retire",
                     "replug-version-initial", "replug-version-short", "replug-version-driver",
                     "replug-version-error", "replug-version-number", "replug-version-caps",
                     "replug-version-no-valid",
                     "sparse-poll", "hint", "hold-setting-zero", "hold-setting-nonzero", "diag-served", "diag-fallback", "diag-wrong-level", "diag-bad-size",
                     "diag-no-gesture", "diag-stale-gesture", "diag-stopped", "diag-wrong-device",
                     "diag-mark", "diag-mark-wrong-device", "diag-mark-suppressed",
                     "refusal-full-text", "control-result", "closed-unplug",
                     "closed-unplug-ignored", "closed-unplug-denied", "closed-replug",
                     "closed-present", "closed-present-absent", "closed-present-malformed",
                     "level-verified", "level-stale-live", "level-stale-read", "level-bad-size"):
            run_test("trdcprobe " + case, probe_exe, case)
        unknown = run([probe_exe, "unknown"], os.environ, probe_dir, timeout=TEST_TIMEOUT)
        step("trdcprobe rejects unknown selector", unknown.returncode == 1,
             "" if unknown.returncode == 1 else "unknown selector exited %d" % unknown.returncode)

        for case in ("replug-port-extra", "hold-sampled-left-extra", "diag-mark-extra", "diag-served-extra"):
            invalid = run([probe_exe, case], os.environ, probe_dir, timeout=TEST_TIMEOUT)
            step("trdcprobe rejects " + case,
                 invalid.returncode == 1 and not invalid.stdout and not invalid.stderr,
                 (invalid.stdout + invalid.stderr).strip())

    # Exercise the same zero-duration case with the registry type used by the 9x INF.
    binary_fixture = probe_dir / "trdcprobe_binary.c"
    fixture_source = (touch / "test/trdcprobe.c").read_text(encoding="ascii")
    binary_source = fixture_source.replace("*type = REG_DWORD;\n    rdch_put32(data, stored_hold_time);",
                                           "*type = REG_BINARY;\n    rdch_put32(data, stored_hold_time);")
    assert binary_source != fixture_source
    binary_fixture.write_text(binary_source, encoding="ascii")
    binary_exe = probe_dir / "trdcprobe_binary.exe"
    result = run([*probe_options, binary_fixture, "/Fe" + str(binary_exe), *probe_libraries],
                 harness_env(), probe_dir)
    step("build trdcprobe binary fixture", result.returncode == 0,
         "" if result.returncode == 0 else (result.stdout + result.stderr).strip())
    if result.returncode == 0:
        run_test("trdcprobe hold-setting-zero REG_BINARY", binary_exe, "hold-setting-zero")

    for script in ("tp14sdrv.py", "tcff3drv.py", "tfnodedrv.py"):
        result = run([sys.executable, "-B", touch / "test" / script], harness_env(), build_dir,
                     timeout=BUILD_SCRIPT_TIMEOUT)
        step(script, result.returncode == 0, (result.stdout + result.stderr).strip())

    fixture_dir = Path(build_dir) / "trdclife"
    fixture_dir.mkdir(exist_ok=True)
    exe = fixture_dir / "trdclife.exe"
    sys.path.insert(0, str(touch / "test"))
    from calibhost import fixture_command, calibration_cases

    cmd = fixture_command(wdk, exe, native=True)
    result = run(cmd, harness_env(), fixture_dir)
    ok = result.returncode == 0
    step("build trdclife", ok, "" if ok else (result.stdout + result.stderr).strip())
    if ok:
        run_test("trdclife", exe)
        missing = run([exe, "frame-missing"], os.environ, build_dir, timeout=TEST_TIMEOUT)
        step("trdclife rejects missing frame",
             missing.returncode != 0 and "extension.Eng.st.frames == 1" in missing.stdout,
             missing.stdout.strip())
        for case in ("two-pipes", "start-alloc-select", "start-alloc-copy",
                     "status", "live", "reload", "anchor-entry", "anchor-remove", "anchor-dispatch",
                     "anchor-create-failure", "anchor-register-failure"):
            run_test("trdclife " + case, exe, "t3-" + case)

        ntkern_binding_cases = tuple("diag-snapshot-binding-%d" % case for case in range(80, 83))
        legacy_exe = fixture_dir / "trdclegacy.exe"
        legacy_cmd = fixture_command(wdk, legacy_exe, native=False)
        legacy_result = run(legacy_cmd, harness_env(), fixture_dir)
        step("build trdclegacy", legacy_result.returncode == 0,
             (legacy_result.stdout + legacy_result.stderr).strip() if legacy_result.returncode else "")
        if legacy_result.returncode == 0:
            run_test("trdclegacy", legacy_exe)
            for case in ntkern_binding_cases:
                run_test("trdclegacy " + case, legacy_exe, case)
            for case in ("status", "two-device", "device-debug", "device-debug-halted", "device-debug-empty",
                         "hosted-settings", "hosted-95-settings", "worker-ended-early",
                         "keep-98", "keep-95", "keep-nt", "keep-remove", "keep-dispatch",
                         "keep-create-failure", "keep-register-failure",
                         "pointer-98fe", "pointer-98se", "pointer-me", "pointer-hosted-95", "pointer-hosted-nt",
                         "wheel-98se", "wheel-hosted-95", "wheel-hosted-nt",
                         "screen-95", "screen-95-absent", "screen-95-refused", "screen-95-other-host"):
                run_test("trdclegacy " + case, legacy_exe, "t3-" + case)
            # HID class model: docs/testing/rdctouch-98se-unplug.md, section 8.
            for case in (*(p + "-" + t for p in ("98se", "me", "98fe")
                           for t in ("gone", "halt", "halt-held", "halt-held-dx", "halt-native-one", "halt-native-many", "halt-native-again", "halt-native-unplug", "halt-native-lifted", "halt-native-partial", "halt-native-torn", "halt-native-forty", "dx-held", "dx-held-halt", "sync-gone", "stop-held", "cancel-held", "burst")),):
                run_test("trdclegacy " + case, legacy_exe, "class-" + case)

        for case in ("bad-device", "bad-config", "clear-open", "clear-query", "clear-write",
                     "completion", "completion-open", "completion-write", "clear-idle", "clear-stop",
                     "mixed-id", "feature", "wrong-id", "hybrid", "clipped", "unclipped",
                     "one-bit", "cut-failed", "config-value", "excluded-id", "epoch",
                     "read-failures", "clear-empty", "digitizer-pen", "owner",
                     "owner-two-devices", "rotation", "delivery", "handoff", "eviction",
                     "overflow", "surprise", "rundown", "speed", "high-speed", "large", "binding",
                     *("binding-%d" % case for case in range(2, 80))):
            if case not in ("binding-45", "binding-49", "binding-50", "binding-52", "binding-53",
                            "binding-68", "binding-69", "binding-70", "binding-71",
                            "binding-76", "binding-77", "binding-78"):
                run_test("trdcdiag snapshot-" + case, exe, "diag-snapshot-" + case)
            if legacy_result.returncode == 0:
                run_test("trdclegacy snapshot-" + case, legacy_exe, "diag-snapshot-" + case)

        for native, image in ((True, exe), (False, legacy_exe)):
            if native or legacy_result.returncode == 0:
                for suite in ("start", "capture"):
                    for case in calibration_cases(suite, native):
                        run_test(image.stem + " " + case, image, case)

        result = run([sys.executable, "-B", touch / "test/calibhost.py", "mutations",
                      "--output-dir", fixture_dir], harness_env(), fixture_dir)
        step("calibration mutations", result.returncode == 0, (result.stdout + result.stderr).strip())

        target, libarch, bins, _, _, _, _ = wdm_build.ARCHES["x86"]
        libraries = [wdk / "lib" / "Crt" / libarch, wdk / "lib" / target / libarch]
        win32 = touch.parent / "win32"
        diag = touch.parent / "core/diag"
        for revision, bound in (("01aceced", 16384), ("052fbaf6", 4096)):
            previous = fixture_dir / revision / "win32"
            previous.mkdir(parents=True)
            for name in ("save.c", "report.c"):
                source = subprocess.check_output(["git", "show", f"{revision}:src/win32/{name}"],
                                                 cwd=root)
                (previous / name).write_bytes(source)
            previous_exe = previous / "tprevious.exe"
            previous_cmd = [
                wdk.joinpath("bin", *bins, "cl.exe"), "/nologo", "/W3", "/WX", "/MT", "/X",
                *["/I" + str(path) for path in
                  (win32, diag, touch.parent / "include", wdk / "inc/api", wdk / "inc/crt")],
                win32 / "test/tprevious.c", previous / "save.c", previous / "report.c",
                win32 / "zip.c",
                *[diag / name for name in
                  ("rdchdiag.c", "snapblk.c", "snapexport.c", "hiddump.c", "rptout.c", "findings.c")],
                "/Fe" + str(previous_exe), "/link",
                *["/LIBPATH:" + str(path) for path in libraries], "kernel32.lib", "user32.lib"]
            result = run(previous_cmd, harness_env(), previous)
            step("build previous client " + revision, result.returncode == 0,
                 (result.stdout + result.stderr).strip() if result.returncode else "")
            if result.returncode == 0:
                run_test("previous client " + revision, previous_exe, str(bound), "save-" + revision)

        for case in (*(p + "-" + t for p in ("98se", "me", "98fe")
                       for t in ("gone", "halt", "halt-held", "halt-held-dx", "halt-native-one", "halt-native-many", "halt-native-again", "halt-native-unplug", "halt-native-lifted", "halt-native-partial", "halt-native-torn", "halt-native-forty", "dx-held", "dx-held-halt", "sync-gone", "stop-held", "cancel-held", "burst")),):
            run_test("trdcclass " + case, exe, "class-" + case)

        for case in ("lifetime", "routing", "missing", "parity", "refusals",
                     "rundown", "no-device", "no-link", "secure-open", "open-subname",
                     "get-config", "contacts-after-halt", "command-after-halt", "deny-setcfg", "deny-log", "deny-feature-setcfg",
                     "deny-feature-log", "commands", "unknown-command", "unknown-feature", "descriptor", "no-security-open",
                     "no-security-set", "deny-write", "kernel-write", "kernel-max",
                     "forced-write", "forced-max", "cancel-drain", "cancel-take", "cancel-last-release",
                     "original-admin", "original-admin-rest", "original-user", "original-user-rest",
                     "original-max-admin", "original-max-user", "original-generic-admin",
                     "original-generic-user", "original-kernel", "access-matrix"):
            run_test("trdcctl " + case, exe, case)

        for case in ("codes", "level", "level-match", "level-mismatch", "level-missing",
                     "level-unreadable", "level-out-of-range", "default", "wrap", "privacy",
                     "bad-config", "bad-mode", "clean-start", "devices", "reader",
                     "version-short", "version-full", "unplug-urb", "unplug-disconnected",
                     "unplug-no-device", "unplug-delete", "unplug-cancelled", "cancel-retry",
                     "cancel-stall-foreign", "cancel-power", "cancel-stop", "reader-halt-d0", "reader-halt-features",
                     "reader-halt-release",
                     "thread-failure", "thread-no-memory", "thread-no-resources",
                     "refusal-gate", "refusal-buffer", "stop-power-fail", "stop-power-ok",
                     "stop-gone", "halt-evidence-cancel", "halt-evidence-gone", "refusal-replug",
                     "refusal-clear-retry", "read-set-level", "read-command",
                     "admin-write", "system-write",
                     "power-d0-running", "power-d0-d3-fail", "power-d0-d3-ok", "power-halt-d3-fail",
                     "power-halt-d3-ok", "power-during-recovery", "power-d3-d0",
                     "power-d3-d3", "power-below-d0", "power-stop-before-null",
                     "power-stop-during-null", "power-after-stop", "power-below-stop",
                     "power-below-start", "power-below-remove", "power-during-start-ok",
                     "power-during-start-fail", "power-surprise-queued", "power-after-remove",
                     "closed-stall", "closed-stall-late", "closed-stall-cancel", "closed-stall-d0",
                     "retry-deadline-d3", "retry-deadline-d0",
                     "gate-fifo-stop", "gate-fifo-start",
                     "gate-fifo-remove", "release-collections", "release-overflow", "release-overflow-twice",
                     "repeated-start", "first-start-fails", "sync-delay", "select-delay", "power-pending",
                     "sync-storage", "sync-descriptor-buffer", "sync-length",
                     *(f"start-alloc-{i}" for i in range(1, 10)), "start-alloc-retry",
                     "control-replug", "reload-order", "list-replug", "delayed-post",
                     "delayed-post-cancel", "completion-present", "completion-missing",
                     "completion-start", "completion-sync-start", "completion-sync-stop",
                     "completion-sync-recovery", "completion-power-direct", "completion-power-queued",
                     "completion-power-repeat", "completion-power-stopped", "completion-power-stopping",
                     "completion-power-start-owner", "completion-power-stop-owner",
                     "d3-claimed-success", "native-overflow-disabled", "native-overflow-hybrid",
                     "native-overflow-enabled", "native-full-frame", "native-delivered-frame",
                     "sync-gone-string", "sync-gone-output", "d3-read-allocation", "d3-read-allocation-reopen",
                     "allocation-competitor", "recovery-owes-delay",
                     "halt-gone-before-refusal", "halt-gone-during-refusal", "reload-gone",
                     "completion-native-feature",
                     "recovery-gone-reset-nt", "recovery-gone-reset-usb",
                     "recovery-gone-mode-nt", "recovery-gone-mode-usb", "start-gone", "found",
                     "completion-failed", "completion-passive", "reset-d3-fail", "program-d3-fallback",
                     "mixed-last-cancel",
                     "mixed-last-stall", "mixed-all-cancel", "reload-open-fail", "reload-query-fail",
                     "reload-query-first", "reload-query-middle", "reset-d3-retry", "reset-d3-resume",
                     "halt-log-restart", "halt-log-same-start", "refusal-after-clear",
                     "stop-recovery-stop-wait", "stop-recovery-surprise-wait",
                     "stop-recovery-stop-between", "stop-recovery-surprise-between",
                     "pnp-stop", "pnp-surprise", "pnp-remove", "setting-start",
                     "setting-reload", "setting-recovery", "setting-restart", "refusal-attempts",
                     "snapshot-refusals", "snapshot-cut",
                     "refusal-seed", "level-replug", "stop-after-recovery",
                     "d3-read-cancel", "d3-read-stall", "d3-read-success", "gesture-timer",
                     "remove-affinity", "power-contact-ok", "power-contact-fail", "closed-retry",
                     "reload-halt-control", "reload-halt-feature", "setting-halt", "setting-fallback",
                     "setting-retry-open", "setting-retry-query", "setting-retry-write",
                     "power-lift-fail", "power-lift-ok", "unlist-remove", "unlist-surprise",
                     "urb-cancel-read", "urb-cancel-sync", "urb-canceling-read",
                     "urb-canceling-sync", "urb-cancel-modern-read", "urb-cancel-modern-sync",
                     "native-frame-overflow", "native-suppressed-continuation", "native-pending-down", "native-random", "native-random-pending",
                     "boot-level-missing", "boot-level-denied",
                     *(f"start-request-gone-{i}" for i in range(1, 10)),
                     "start-request-retry-7",
                     *(f"start-request-stall-{i}" for i in (7, 8, 9)),
                     *(f"start-request-recovery-gone-{i}" for i in range(1, 4)),
                     "start-request-recovery-gone-retry-2",
                     "start-request-recovery-stall-2", "start-request-recovery-stall-3",
                     "native-interleaved", "native-keyboard", "native-keyboard-queued",
                     "native-both-down", "native-idle-pen",
                     "native-queued-disable", "native-queued-calibrate", "native-queued-release",
                     "native-disable", "native-calibrate", "native-idle", "native-hybrid", "refusal-level"):
            run_test("trdcdiag " + case, exe, "diag-" + case)

        for case in ("boot-level-unknown", "urb-cancel-read-extra", "start-request-gone-extra-1",
                     "native-overflow-disabled-extra", "native-disable-extra", "setting-retry-open-extra",
                     "d3-read-cancel-extra", "release-collections-extra", "stop-recovery-stop-wait-extra",
                     "completion-sync-start-extra", "completion-power-direct-extra",
                     "completion-present-extra", "recovery-gone-reset-nt-extra", "mixed-last-cancel-extra",
                     "setting-start-extra", "power-during-start-ok-extra"):
            rejected = run([exe, "diag-" + case], os.environ, fixture_dir, timeout=TEST_TIMEOUT)
            step("trdcdiag rejects " + case, rejected.returncode == 1 and
                 not rejected.stdout and not rejected.stderr, rejected.stdout.strip())

        source = (touch / "rdctouch.c").read_text(encoding="ascii")
        # Rule R1 of docs/testing/rdctouch-98se-unplug.md: no read is failed as gone in its dispatch.
        read_case = source.split("    case IOCTL_HID_READ_REPORT:\n", 1)[-1].split("        return STATUS_PENDING;\n", 1)[0]
        held = read_case != source and "STATUS_DEVICE_NOT_CONNECTED" not in read_case and "ReadHalted" not in read_case
        step("RDCTOUCH read case holds halted reads", held,
             "" if held else "the IOCTL_HID_READ_REPORT case must queue reads while the reader is halted or gone")
        mutations = [
            ("native activity unavailable", "BOOLEAN activity = !fault && ReaderReady(X)",
             "BOOLEAN activity = !X->Native && !fault && ReaderReady(X)",
             "t3-status", "rdch_get32(row + 12) == state"),
            ("start errors all refuse binding", "X->BindingRefused = bindingRefused;",
             "X->BindingRefused = TRUE;",
             "t3-start-alloc-select", "rdch_get32(row + 16) == reason"),
            ("ignore session notifications",
             "if (SessionAffectsConsole(Session, Event, Payload, Length, ConsoleSession()))",
             "if (SessionAffectsConsole(Session, Event, Payload, Length, ConsoleSession()) && FALSE)",
             "t3-status", "rdch_get32(row + 12) == state"),
            ("unload skips session callback rundown",
             "    UnregisterSessionNotifications();",
             "    if (!SessionRegistration) UnregisterSessionNotifications();",
             "t3-status", "callback_held && !unload_finished && session_unregistrations == 1"),
            ("withheld Live collects", "    if (active) {\n        now = NowMs();\n        rdch_live_ask(&rdch_live, now, epoch);",
             "    now = NowMs();\n    rdch_live_ask(&rdch_live, now, epoch);\n    if (active) {", "t3-live", "!rdch_live.on"),
            ("Live after a console change", "        if (epoch == ConsoleEpoch(NULL))\n            used = rdch_live_answer",
             "        used = rdch_live_answer", "t3-live", "!change_status_console"),
            ("Live during a calibration", "                if (st->state & RDCH_ST_S_CALIBRATING) {\n                    row->flags",
             "                if (FALSE) {\n                    row->flags", "t3-live", "RDCH_LV_S_BUSY"),
            ("native frames not shown", "        if (frameEpoch == epoch) LiveFrame(X, &f);\n    }\n    if (X->Native)\n", "    }\n    if (X->Native)\n",
             "t3-live", "live_row[0].contacts == 1"),
            ("frames shown unasked", "    if (X->Enabled && RDCH_LIVE_ON(&rdch_live)) tw_live_frame",
             "    if (X->Enabled) tw_live_frame", "t3-live", "!extension.LiveTouch.screen.app"),
            ("sent buttons not counted", "    if (RDCH_LIVE_ON(&rdch_live))\n        rdch_live_pointer", "    if (FALSE)\n        rdch_live_pointer",
             "t3-live", "live_row[0].presses[0]"),
            ("Reload without the right", "code == RDCHCTL_SET_LEVEL || code == RDCHCTL_RELOAD || code", "code == RDCHCTL_SET_LEVEL || code",
             "t3-reload", "STATUS_ACCESS_DENIED && !used"),
            ("Reload under a calibration", "        if (x->Capture.lease.value) st = STATUS_DEVICE_BUSY;\n        KeReleaseSpinLock(&x->Lock, deviceIrql);\n    }\n    for", "        KeReleaseSpinLock(&x->Lock, deviceIrql);\n    }\n    for",
             "t3-reload", "STATUS_DEVICE_BUSY && !used"),
            ("Reload ends every touch", "            if (differ) TakeSettings(", "            TakeSettings(",
             "t3-reload", "tw_engine_busy(&extension.Eng)"),
            ("a calibration begins in a Reload", "if (Code == RDCHCTL_CAL_BEGIN && g_Reloading) {", "if (FALSE) {",
             "t3-reload", "calibration_meanwhile == STATUS_DEVICE_BUSY"),
            ("no calibration after a Reload", "        g_Reloading = FALSE;\n", "", "t3-reload", "AskCalibration() != STATUS_DEVICE_BUSY"),
            ("settings read once more to take them", "            differ = x->Enabled != x->WantEnabled;",
             "            KeReleaseSpinLock(&x->Lock, irql);\n            (void)LoadConfig(x, &x->Want, &x->WantEnabled);\n            KeAcquireSpinLock(&x->Lock, &irql);\n            differ = x->Enabled != x->WantEnabled;",
             "t3-reload", "config_fail_seen == 2"),
            ("a device without a slot left out", "        if (x->ReloadPass == Pass) continue;", "        if (x->ReloadPass == Pass || !x->CaptureSlot) continue;",
             "t3-reload", "STATUS_ACCESS_DENIED && !used"),
            ("a sleeping device left out", "        if (ReloadReady(x)) {\n            HoldRequest", "        if (ReaderReady(x)) {\n            HoldRequest",
             "t3-reload", "reload_head.changed == 1 && extension.Eng.cfg.scroll_step == step"),
            ("the native mode not named", "if (native) rdch_reload_wait(", "if (FALSE) rdch_reload_wait(",
             "t3-reload", "TouchNative"),
            ("Me keeps both mouse collections", "(void)TouchUnclaimRelative(X->Up, n);", "(void)n;",
             "t3-pointer-me", "differ == (unsigned)unclaimed"),
            ("a relative device loses its collection",
             "g_WindowsMe && !RelativeSource(&X->Hid)) (void)", "g_WindowsMe) (void)",
             "t3-pointer-me", "differ == (unsigned)unclaimed"),
            ("98 SE loses the relative collection",
             "g_WindowsMe && !RelativeSource(&X->Hid)) (void)", "!RelativeSource(&X->Hid)) (void)",
             "t3-pointer-98se", "differ == (unsigned)unclaimed"),
            ("Me is not told apart", "g_WindowsMe = !me[i];", "g_WindowsMe = FALSE;",
             "t3-pointer-me", "g_WindowsMe == (BOOLEAN)"),
            ("delete anchor on last remove", "        IoDeleteDevice(device);\n    }",
             "        IoDeleteDevice(device);\n        IoDeleteDevice(g_Anchor);\n    }",
             "t3-anchor-remove", "!anchor_deletes"),
            ("9x image not kept", "    if (!g_HostedNt)\n#endif", "    if (0)\n#endif",
             "t3-keep-98", "anchor_creates == 1"),
            ("95 image not kept", "    if (!g_HostedNt)\n#endif", "    if (g_DeviceParameters)\n#endif",
             "t3-keep-95", "anchor_creates == 1"),
            ("image kept under hosted NT", "    if (!g_HostedNt)\n#endif", "#endif",
             "t3-keep-nt", "!anchor_creates"),
            ("route anchor to class", "    if (D == g_Anchor) {",
             "    if (D == g_Anchor && mj == IRP_MJ_PNP) {",
             "t3-anchor-dispatch", "== STATUS_INVALID_DEVICE_REQUEST"),
            ("leak anchor on registration failure", "        IoDeleteDevice(g_Anchor);",
             "", "t3-anchor-register-failure", "anchor_deletes == 1"),
            *((f"load without querying {case}", "ULONG level = ReadDebugLevel(NULL);",
               "ULONG level = RDCH_UNKNOWN;", "diag-boot-level-" + case, "debug_queries == 1")
              for case in ("missing", "denied")),
            ("result left in reply", "        h->result = (ULONG)st;\n", "",
             "parity", "header->result == 0"),
            ("no routing", "if (D->DeviceType != RDCTCTL_TYPE) {", "if (D != NULL) {",
             "routing", "d == class_device"),
            ("four majors", "            Drv->MajorFunction[i] = DispatchControl;",
             "            if (i == IRP_MJ_CREATE || i == IRP_MJ_CLOSE || "
             "i == IRP_MJ_CLEANUP || i == IRP_MJ_DEVICE_CONTROL)\n"
             "                Drv->MajorFunction[i] = DispatchControl;",
             "routing", "d == class_device"),
            ("allow SETCFG", "c->op == TWC_SETCFG || c->op == TWC_LOG", "c->op == TWC_LOG",
             "deny-setcfg", "SendCommand(&buf) == STATUS_ACCESS_DENIED"),
            ("allow subname", "if (file->FileName.Length != 0)", "if (file->FileName.Length == 1)",
             "open-subname", "st == STATUS_OBJECT_NAME_NOT_FOUND"),
            ("forced access check ignored", " && !(Sp->Flags & SL_FORCE_ACCESS_CHECK)", "",
             "forced-write", "OpenControl(&file, NULL, desired, mode, flags) == STATUS_ACCESS_DENIED"),
            ("maximum allowed widened", "    if (granted & FILE_WRITE_DATA)",
             "    if (desired & MAXIMUM_ALLOWED) granted = FILE_ALL_ACCESS;\n"
             "    if (granted & FILE_WRITE_DATA)",
             "forced-max", "!file.FsContext && access_checks == 1"),
            ("write mark without grant", "    if (granted & FILE_WRITE_DATA)",
             "    if (granted & (FILE_READ_DATA | FILE_WRITE_DATA))",
             "diag-read-set-level", "!file.FsContext"),
            ("no level filter", "if (Level == RDCH_LEVEL_OFF || Level > g_Head.level) {", "if (Level == 99) {",
             "diag-level", "!head_text[0] && !ring_text[0]"),
            ("key output",
             "    if (X->Native || !X->Enabled || X->ResettingReports) return;\n"
             "    if (RDCH_LIVE_ON(&rdch_live))\n",
             "    if (X->Native || !X->Enabled || X->ResettingReports) return;\n"
             "    if (o->keys) Log(RDCH_LEVEL_DIAG, X, \"keyboard reports: 1\");\n"
             "    if (RDCH_LIVE_ON(&rdch_live))\n",
             "diag-privacy", '!strstr(head_text, "keyboard reports: 1") && !strstr(ring_text, "keyboard reports: 1")'),
            ("device gone records halt",
             "    CompleteDisconnectedReads(X, &reads);\n"
             "    ReleaseRequest(X);\n"
             "    return STATUS_MORE_PROCESSING_REQUIRED;",
             "    if (result == READ_GONE) {\n"
             "        X->HaltPending = TRUE;\n"
             "        X->HaltStatus = st;\n"
             "        KeSetEvent(&X->Work, 0, FALSE);\n"
             "    }\n"
             "    CompleteDisconnectedReads(X, &reads);\n"
             "    ReleaseRequest(X);\n"
             "    return STATUS_MORE_PROCESSING_REQUIRED;",
             "diag-unplug-urb", "!refusal_writes"),
            ("first foreign cancel latches gone",
             "    if (DeviceGone(st, usb)) result = READ_GONE;",
             "    if (DeviceGone(st, usb) || (st == STATUS_CANCELLED && !canceling)) result = READ_GONE;",
             "diag-cancel-retry", "timed && !queued && !interrupt_irp"),
            ("version missing driver code", "            rdch_put32(Buffer + 8, RDCH_DRV_TOUCH);",
             "", "diag-version-full", "GetWord(8) == (full ? RDCH_DRV_TOUCH : 0xA5A5A5A5UL)"),
            ("drop recovery while powered down", "        if (recover) X->RestoreNeeded = FALSE;",
             "        if (recover) X->RestoreNeeded = FALSE;\n"
             "        else X->ResetRequested = X->RestoreNeeded = FALSE;",
             "diag-power-d0-d3-fail", 'strcmp(trace, fail ? "03MSIP" : "030MSIP") == 0'),
            ("stop leaves gate open", "    releases = !X->Stopping;\n"
             "    X->Stopping = TRUE;\n    X->ConfigBusy = TRUE;",
             "    releases = !X->Stopping;\n    X->Stopping = TRUE;",
             "diag-power-stop-during-null", "Power(&pwr_first, PowerDeviceD3) == STATUS_PENDING"),
            ("D0 bypasses queued D3", "(d0 && !X->InD0 && IsListEmpty(&X->PowerQueue) && !X->PowerBelow)",
             "(d0 && !X->PowerBelow)",
             "diag-power-d3-d0", "Power(&pwr_second, d0 ? PowerDeviceD0 : PowerDeviceD3) == STATUS_PENDING"),
            ("native queue flushed on reload",
             "if (!X->Native || !KeepNativeFrame) X->Qh = X->Qt = 0;",
             "X->Qh = X->Qt = 0;",
             "diag-native-keyboard-queued", "read.irp.IoStatus.Information == sizeof(key)"),
            ("admission opens with queued power",
             "        else if (!X->PowerBelow && X->InD0 && !X->ReadGone) {",
             "        if (!X->PowerBelow && X->InD0 && !X->ReadGone) {",
             "diag-power-d3-d0", "FeatureReport(TW_REPID_INFO, TRUE, feature, sizeof(feature)) == expected"),
            ("no binary settings", "(pi->Type == REG_DWORD || pi->Type == REG_BINARY)",
             "pi->Type == REG_DWORD", None, 'RegDword(key, L"TouchNative", 42, NULL) == dword'),
        ]
        mutations += [
            ("sync wait omitted after cancellation",
             "        IoCancelIrp(irp);\n        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);",
             "        IoCancelIrp(irp);", "diag-sync-delay", "sync_completed"),
            ("power pending mark omitted",
             "    if (Irp->PendingReturned) IoMarkIrpPending(Irp);", "",
             "diag-power-pending", "pwr_first.irp.PendingReturned"),
        ]
        mutations += [
            ("remaining access decides",
             "    desired = context->AccessState ? context->AccessState->OriginalDesiredAccess : context->DesiredAccess;",
             "    desired = context->DesiredAccess;",
             "access-matrix", "file.FsContext == (PVOID)&g_WriteOpen) == mark"),
            ("user open without access state", "    file->FsContext = NULL;",
             "    file->FsContext = NULL;\n    if (context && !context->AccessState) kernelOpen = TRUE;",
             "access-matrix", "state, shape[i].original, shape[i].desired"),
            ("stale write mark", "    file->FsContext = NULL;", "",
             "access-matrix", "file.FsContext == (PVOID)&g_WriteOpen) == mark"),
            ("Set level without write mark",
             "if ((code == RDCHCTL_SET_LEVEL || code == RDCHCTL_RELOAD || code == IOCTL_RDCTCTL_COMMAND) &&",
             "if ((code == RDCHCTL_RELOAD || code == IOCTL_RDCTCTL_COMMAND) &&",
             "access-matrix", "RDCHCTL_SET_LEVEL, diag_buf, 4, 0, &used) == served"),
            ("command without write mark",
             "if ((code == RDCHCTL_SET_LEVEL || code == RDCHCTL_RELOAD || code == IOCTL_RDCTCTL_COMMAND) &&",
             "if ((code == RDCHCTL_SET_LEVEL || code == RDCHCTL_RELOAD) &&",
             "access-matrix", "sizeof(cmd.hdr), NULL) == served"),
        ]
        mutations.append(("wrapped ring starts at buffer base",
                          "    first = sizeof(g_Ring) - oldest;",
                          "    oldest = 0;\n    first = sizeof(g_Ring) - oldest;",
                          "diag-wrap", "!memcmp(ring_text, expected + bytes - RDCH_VXD_RING_SIZE"))
        mutations.append(("no gesture timer rearm",
                          "    if ((X->PenOwnerRepeats || tw_engine_busy(&X->Eng)) && !X->TimerOn) ArmTimer(X);\n}",
                          "}", "diag-gesture-timer", "gesture_timed && extension.TimerOn"))
        cancel_tail = ("    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);\n"
                       "    KeReleaseSpinLock(&X->Lock, irql);\n")
        cancel_complete = ("    Irp->IoStatus.Status = STATUS_CANCELLED;\n"
                           "    Irp->IoStatus.Information = 0;\n"
                           "    IoCompleteRequest(Irp, IO_NO_INCREMENT);")
        cancel_release = "    ReleaseRequest(X);\n"
        cancel_lower = "    KeReleaseSpinLock(&g_DiagLock, irql);\n"
        mutations.append(("cancel gives up its reference at the canceller's IRQL",
                          cancel_release + cancel_lower, cancel_lower + cancel_release,
                          "cancel-last-release", "last_release_raised"))
        for case in ("cancel-drain", "cancel-take"):
            mutations.extend([
                (case + " completes twice", cancel_tail + cancel_complete,
                 cancel_tail + cancel_complete + "\n" + cancel_complete,
                 case, "completed == before + 1"),
                (case + " drops request", cancel_tail + cancel_complete, cancel_tail.rstrip(),
                 case, "completed == before + 1"),
            ])
        held_case = ("        if (X->Stopping || !Irp->UserBuffer) {\n"
                     "            st = X->Stopping ? STATUS_DEVICE_NOT_READY : STATUS_INVALID_PARAMETER;")
        halted_case = ("        if (X->Stopping || X->ReadHalted || !Irp->UserBuffer) {\n"
                       "            st = X->Stopping ? STATUS_DEVICE_NOT_READY :\n"
                       "                X->ReadHalted ? STATUS_DEVICE_NOT_CONNECTED : STATUS_INVALID_PARAMETER;")
        mutations += [
            ("halted read failed in its dispatch (98 SE class)", held_case, halted_case,
             "class-98se-gone", "!class_overflow"),
            ("halted read failed in its dispatch (Me class)", held_case, halted_case,
             "class-me-gone", "!class_overflow"),
            ("halted read queued without its cancel routine",
             "        IoSetCancelRoutine(Irp, ReadCancel);\n        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL) {",
             "        if (!X->ReadHalted) IoSetCancelRoutine(Irp, ReadCancel);\n"
             "        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL) {",
             "class-98se-gone", "irp->CancelRoutine == ReadCancel"),
            ("halted reader keeps the button down",
             "    while ((ReaderReady(X) && SOMETHING_TO_SEND(X)) || HaltLift(X)) {",
             "    while (ReaderReady(X) && SOMETHING_TO_SEND(X)) {",
             "class-98se-halt-held", "class_lifts[i] == 1"),
            ("halted native reader keeps the contact down",
             "    if (X->Native && X->NativeQ) X->Releasing = TRUE;\n", "",
             "class-98se-halt-native-one", "class_logged > at"),
        ]
        mutations += [
            ("skip NTKERN spelling recheck in " + case, "BOOLEAN bracket = !g_HostedNt;",
             "BOOLEAN bracket = g_Hosted95;", case, assertion)
            for case, assertion in zip(ntkern_binding_cases, (
                "rdch_get32(cal + RDCH_SN_CAL_STORE_STATE) == states[binding_case]",
                "rdch_get32(cal + RDCH_SN_CAL_STORE_STATE) == states[binding_case]",
                "binding_values == 4 && !binding_queries",
            ))
        ]
        include = fixture_dir / "rdctouch-source.h"
        mutant = fixture_dir / "rdctouch-altered.c"
        include.write_text('#define RDCTOUCH_SOURCE "rdctouch-altered.c"\n', encoding="ascii")
        altered_exe = fixture_dir / "trdcctl-altered.exe"
        altered_cmd = ["/Fe" + str(altered_exe) if str(arg).startswith("/Fe")
                       else arg for arg in cmd]
        altered_cmd[1:1] = ["/FI" + str(include), "/I" + str(fixture_dir), "/I" + str(touch)]
        for label, before, after, case, assertion in mutations:
            name = ("trdcctl" if case else "trdclife") + " mutant " + label
            if source.count(before) != 1:
                step(name, False, "expected one source match")
                continue
            mutant.write_text(source.replace(before, after), encoding="ascii")
            command = ([arg for arg in altered_cmd if arg != "/DRDCTOUCH_NT_CONTROL"]
                       if case in ntkern_binding_cases or (case or "").startswith(("t3-keep-", "t3-pointer-")) else altered_cmd)
            result = run(command, harness_env(), fixture_dir)
            if result.returncode:
                step(name, False, (result.stdout + result.stderr).strip())
                continue
            result = run([altered_exe, *([case] if case else [])],
                         os.environ, build_dir, timeout=TEST_TIMEOUT)
            caught = [line for line in result.stdout.splitlines()
                      if line.startswith("FAIL") and assertion in line]
            step(name, result.returncode == 1 and bool(caught),
                 caught[0] if caught else result.stdout.strip())

    for arch in wdm_build.ARCHES:
        for image in wdm_build.IMAGES:
            name = "WDM %s %s" % (arch, image.name)
            try:
                wdm_build.build_image(build_paths, image, arch, wdk, Path(build_dir) / "wdm-images")
            except (OSError, SystemExit) as error:
                step(name, False, str(error))
            else:
                step(name, True)

    touch_output = Path(build_dir) / "wdm-images"
    inventory_name = "winwdm-imports-touch.txt"
    inventory = touch_output / inventory_name
    inventory.unlink(missing_ok=True)
    tracked = (touch.parent / "include" / inventory_name).read_bytes()
    for arch in wdm_build.ARCHES:
        (touch_output / arch / "rdctouch" / "rdctouch.inf").unlink(missing_ok=True)
    legacy_inf = touch_output / "x86-legacy" / "rdctouch" / "rdctouch.inf"
    legacy_inf.parent.mkdir(parents=True, exist_ok=True)
    legacy_inf.write_bytes(b'[Version]\r\nSignature = "$Windows NT$"\r\n')
    result = run([sys.executable, touch / "build.py", "both", "--test-9x-package",
                  "--output-root", touch_output],
                 harness_env(), build_dir)
    print((result.stdout + result.stderr).strip())
    step("WDM rdctouch images and opt-in 9x test package", result.returncode == 0)

    for family, name in (("nt", "rdctouch.inf"), ("9x", "rdctch9x.inf")):
        inf = touch_output / "package" / family / name
        step(f"RDCTOUCH {family} INF output", inf.is_file())
    step("RDCTOUCH stale legacy NT INF removed", not legacy_inf.exists())

    if inventory.is_file():
        actual = inventory.read_bytes()
        step("RDCTOUCH import inventory", actual == tracked,
             "" if actual == tracked else inventory_name + " differs")
    else:
        step("RDCTOUCH import inventory", False, inventory_name + " missing from output root")
    step("RDCTOUCH tracked inventory preserved",
         (touch.parent / "include" / inventory_name).read_bytes() == tracked)

    result = run([sys.executable, touch / "test/timports.py", "--native",
                  Path(build_dir) / "wdm-images", wdk], harness_env(), build_dir)
    print((result.stdout + result.stderr).strip())
    step("RDCTOUCH import cases", result.returncode == 0)

rdchmon_build = source_root / "src/win32/rdchmon/build.py"
for name, args in (("rdchmon host", ["--host-test"]), ("rdchmon build", [])):
    result = run([sys.executable, str(rdchmon_build), *args], harness_env(), build_dir)
    print((result.stdout + result.stderr).strip())
    step(name, result.returncode == 0)

mon_source = rdchmon_build.with_name("monlogic.c")
check_mutants([str(mon_source.parent / "test/tmonlogic.c"), str(mon_source)],
              ["-I", str(mon_source.parent)],
              "tmonlogic", "RDCHMON zoom", "FAIL", [
    ("old layout", "(caps & RDCHCAP_WHEEL_ZOOM)", "((caps | RDCHCAP_WHEEL_ZOOM) != 0)"),
    ("send detents while a break awaits renewal", "    if (zoom->Own && zoom->Hook != HOOK_ON) return 0;", ""),
    ("refresh the break deadline on a dropped detent", "    if (zoom->Own && zoom->Hook != HOOK_ON) return 0;",
     "    if (zoom->Own && zoom->Hook != HOOK_ON) { zoom->Last = now; return 0; }"),
    ("send detents after a failed renewal", "if (zoom->Own && zoom->Hook != HOOK_ON) return 0;",
     "if (zoom->Own && zoom->Hook == HOOK_RENEW) return 0;"),
    ("physical Ctrl", "if (!inject(context, MON_CTRL_SAMPLE, 0)) {",
     "if ((inject(context, MON_CTRL_SAMPLE, 0), 1)) {"),
    ("early break", "    if (now - zoom->Last < MON_ZOOM_DELAY) return 0;\n    return MonZoomRelease",
     "    if (now - zoom->Last < MON_ZOOM_DELAY - 1) return 0;\n    return MonZoomRelease"),
    ("cleanup retries early", "        if (now - zoom->Last < MON_ZOOM_DELAY) return 0;", ""),
    ("lost release", "if (inject(context, MON_CTRL_UP, 0) && !zoom->Hook)",
     "if (inject(context, MON_CTRL_DOWN, 0) && !zoom->Hook)"),
    ("unowned break", "    if (zoom->Own) {\n        if (inject(context, MON_CTRL_UP",
     "    {\n        if (inject(context, MON_CTRL_UP"),
    ("sample before hooking", "        if (!zoom->Hook) {",
     "        inject(context, MON_CTRL_SAMPLE, 0);\n        if (!zoom->Hook) {"),
    ("inject without hook", "if (!inject(context, MON_HOOK_INSTALL, 0)) return 0;",
     "inject(context, MON_HOOK_INSTALL, 0);"),
    ("make status overrides hook", "            inject(context, MON_CTRL_DOWN, 0);\n            if (!zoom->Own)",
     "            if (!inject(context, MON_CTRL_DOWN, 0))"),
    ("keep stale other holder", "            zoom->Other = 0;\n            inject",
     "            inject"),
    ("tagged make clears other", "        zoom->Own = 1;",
     "        zoom->Own = 1;\n        zoom->Other = 0;"),
    ("tagged break clears other", "        if (!tagged) zoom->Other = 0;",
     "        zoom->Other = 0;"),
    ("swallow tagged break without holder", "return tagged && up && zoom->Other;", "return tagged && up;"),
    ("foreign make clears own", "        zoom->Other = 1;", "        zoom->Other = 1;\n        zoom->Own = 0;"),
    ("foreign make swallowed", "return tagged && up && zoom->Other;",
     "return (!tagged && !up) || (tagged && up && zoom->Other);"),
    ("foreign break keeps own", "        zoom->Own = 0;", "        if (tagged) zoom->Own = 0;"),
    ("foreign break keeps other", "        if (!tagged) zoom->Other = 0;", ""),
    ("unseen make leaves hook", "                RemoveZoomHook(zoom, inject, context);", ""),
    ("wheel alone leaves hook", "    else if (!zoom->Own)\n        RemoveZoomHook(zoom, inject, context);", ""),
    ("expiry leaves unowned hook", "    else RemoveZoomHook(zoom, inject, context);",
     "    else if (zoom->Other) RemoveZoomHook(zoom, inject, context);"),
    ("unseen break clears own", "&& !zoom->Hook) zoom->Own = 0;", ") zoom->Own = 0;"),
    ("unseen break removes hook early", "if (zoom->Own && zoom->Hook) zoom->Hook = HOOK_RENEW;",
     "if (zoom->Own && zoom->Hook) RemoveZoomHook(zoom, inject, context);"),
    ("retry without new hook", "if (zoom->Own && zoom->Hook) zoom->Hook = HOOK_RENEW;", ""),
    ("retry clears other", "        if (inject(context, MON_HOOK_INSTALL, 0)) zoom->Hook = HOOK_ON;",
     "        zoom->Other = 0;\n        if (inject(context, MON_HOOK_INSTALL, 0)) zoom->Hook = HOOK_ON;"),
    ("retry too soon", "    if (zoom->Own) zoom->Last = now;\n    else RemoveZoomHook",
     "    if (!zoom->Own) RemoveZoomHook"),
    ("skip break if reinstall fails", "    if (zoom->Own) {\n        if (inject(context, MON_CTRL_UP",
     "    if (zoom->Own && zoom->Hook) {\n        if (inject(context, MON_CTRL_UP"),
    ("refusal without hook clears own", "if (inject(context, MON_CTRL_UP, 0) && !zoom->Hook)",
     "if ((inject(context, MON_CTRL_UP, 0), 1) && !zoom->Hook)"),
], flags=["/nologo", "/W3"], env=harness_env())

def rdchmon_nt_build(command, target):
    return run(["cmd.exe", "/d", "/c", "call", str(command), target],
               harness_env(), build_dir)


# Run the normal build on a scratch helper so this also checks that linking
# still invokes the NT 3.1 import gate before publishing the executable.
with TemporaryDirectory(dir=build_dir) as temp:
    helper = Path(temp) / "src/win32/rdchmon"
    shutil.copytree(rdchmon_build.parent, helper)
    (Path(temp) / build_id_script.parent).mkdir()
    shutil.copyfile(source_root / build_id_script, Path(temp) / build_id_script)
    shutil.copy2(source_root / "src/win32/winregdword.h", helper.parent)
    shutil.copy2(source_root / "src/win32/touchsound.h", helper.parent)
    shutil.copy2(source_root / "src/win32/instdir.h", helper.parent)
    shutil.copytree(source_root / "src/include", Path(temp) / "src/include")
    shutil.copytree(source_root / "src/core", Path(temp) / "src/core",
                    ignore=shutil.ignore_patterns("test"))
    for name in ("sertouch.c", "sertouch.h", "check-stack.py", "facecolor.h"):
        shutil.copy2(source_root / "src/win32" / name, helper.parent / name)
    # The helper also builds the Setup record reader and the client store
    # sources that the first-use path shares.
    for name in ("nt/setup", "win32/calcli", "win32/store"):
        shutil.copytree(source_root / "src" / name, Path(temp) / "src" / name,
                        ignore=shutil.ignore_patterns("test", "__pycache__"))
    # The legacy images are built above. Stub only the driver build steps
    # here so the batch entry point can exercise the real helper cheaply.
    nt = Path(temp) / "src/nt"
    nt.mkdir(exist_ok=True)
    for name in ("build.cmd", "platform_paths.py"):
        shutil.copy2(Path(host_dir) / name, nt / name)
    driver_build = nt / "driver_build.py"
    shutil.copy2(Path(host_dir) / "build.py", driver_build)
    (nt / "build.py").write_text(
        "from pathlib import Path\n"
        "from runpy import run_path\n"
        "main = run_path(str(Path(__file__).with_name('driver_build.py')))['main']\n"
        "main.__globals__.update(checked_platform=lambda _: None,\n"
        "                        remove_retired_outputs=lambda _: None,\n"
        "                        build_image=lambda paths, image: None)\n"
        "main()\n", encoding="ascii")
    command = nt / "build.cmd"
    result = rdchmon_nt_build(command, "all")
    checked = "RDCHMON.EXE passed the NT 3.1 import check"
    output = Path(temp) / "out/host/win32/rdchmon/RDCHMON.EXE"
    ok = result.returncode == 0 and checked in result.stdout.splitlines() and output.is_file()
    step("NT all RDCHMON", ok, checked if ok else
         "exit %d; %s" % (result.returncode, (result.stdout + result.stderr).strip()))

    source = helper / "rdchmon.c"
    original = source.read_bytes()
    call = b"getVersionEx(&ver)"
    if original.count(call) != 1:
        step("rdchmon planted import", False, "could not locate the version call")
    else:
        source.write_bytes(original.replace(call, b"GetVersionExA(&ver)"))
        result = run([sys.executable, str(helper / "build.py")], harness_env(), build_dir)
        expected = "kernel32.dll!GetVersionExA is absent from the NT 3.1 export list"
        ok = result.returncode == 1 and expected in result.stderr.splitlines()
        step("rdchmon planted import", ok, expected if ok else
             (result.stdout + result.stderr).strip())

        result = rdchmon_nt_build(command, "all")
        ok = result.returncode == 1 and expected in result.stderr.splitlines()
        step("NT all planted import", ok, expected if ok else
             "exit %d; %s" % (result.returncode, (result.stdout + result.stderr).strip()))

        for image in nt_build.IMAGES:
            result = rdchmon_nt_build(command, image.name)
            ok = result.returncode == 0 and expected not in result.stderr.splitlines()
            step("NT " + image.name + " skips RDCHMON", ok, "" if ok else
                 "exit %d; %s" % (result.returncode, (result.stdout + result.stderr).strip()))

        original_build = driver_build.read_text(encoding="ascii")
        for label, before, after, target, exit_code, imports_checked in (
            ("skip helper", '    if args.image == "all":', "    if False:", "all", 0, False),
            ("single runs helper", '    if args.image == "all":', "    if True:", "rdcps2", 1, True),
            ("ignore helper failure", "sys.exit(result.returncode)", "sys.exit(0)", "all", 0, True),
        ):
            name = "NT build mutant " + label
            if original_build.count(before) != 1:
                step(name, False, "could not locate the build step")
                continue
            driver_build.write_text(original_build.replace(before, after), encoding="ascii", newline="\n")
            result = rdchmon_nt_build(command, target)
            rejected = expected in result.stderr.splitlines()
            ok = result.returncode == exit_code and rejected == imports_checked
            step(name, ok, "caught" if ok else
                 "exit %d; %s" % (result.returncode, (result.stdout + result.stderr).strip()))

sys.exit(1 if fails else 0)
