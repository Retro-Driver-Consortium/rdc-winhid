# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the RDCTOUCH calibration fixtures with WinDDK 7.1."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

TOUCH = Path(__file__).resolve().parents[1]
SRC = TOUCH.parent
CALIBCAP = SRC / "core/calib/calibcap.c"
sys.path.insert(0, str(SRC / "nt"))
from build_wdm import ARCHES, kit_path


def fixture_command(wdk, exe, native):
    touch = TOUCH
    core = SRC / "core/touch/core"
    defines = ["/DRDCTOUCH_NT_CONTROL"] if native else []
    target, libarch, bins, _, _, ntddi, flags = ARCHES["x86"]
    libraries = [wdk / "lib" / "Crt" / libarch, wdk / "lib" / target / libarch]
    return [wdk.joinpath("bin", *bins, "cl.exe"), "/nologo", "/W3", "/WX", "/MT", "/X",
           *flags, *defines, "/DNTDDI_VERSION=" + ntddi, "/D_WIN32_WINNT=" + ntddi[:6],
           *["/I" + str(path) for path in (core, touch.parent / "include", touch.parent / "core/calib",
                                           touch.parent / "core/store", touch.parent / "core/status",
                                           wdk / "inc/ddk",
                                           wdk / "inc/api", wdk / "inc/crt")],
           touch / "test/trdclife.c", *[core / name for name in
                                      ("twhid.c", "twgest.c", "twcfg.c", "descbuild.c")],
           *[SRC / "core/touch" / name for name in
             ("bind/tbind.c", "bind/tbpanel.c", "bind/tpass.c", "bind/tgroup.c",
              "vendor/tvendor.c", "vendor/tvstart.c", "wacom/twacom.c", "wacom/twcdesc.c")],
           *[touch.parent / "core/diag" / name for name in
             ("rdchdiag.c", "snapblk.c", "snapexport.c", "hiddump.c", "rptout.c")],
           touch.parent / "core/status/rdchstat.c", touch.parent / "core/status/rdchlive.c", touch.parent / "core/status/rdchreload.c",
           touch.parent / "core/calib/calib.c",
           touch.parent / "core/calib/calibload.c",
           CALIBCAP,
           *[touch.parent / "core/store" / name for name in ("rdchbind.c", "inifmt.c", "rdchcrc.c")],
           "/Fe" + str(exe), "/link", *["/LIBPATH:" + str(path) for path in libraries],
           "kernel32.lib"]


def calibration_cases(suite, native):
    if suite == "start":
        numbers = [*range(1, 10), 17] if native else range(1, 30)
        excluded = 8 if native else None
    else:
        numbers = range(29 if native else 42)
        excluded = 17 if native else 24
    return [f"diag-snapshot-cal-{suite}-{case}" for case in numbers if case != excluded]


load = "    haveFit = ReadStartCalibration(X, &fit, &sealVerified);"
start = "    EvidenceRunning(X);\n    KeAcquireSpinLock(&X->Lock, &irql);"
install = """    if (haveFit && tw_cal_set_fit(&X->Eng, &fit)) {
        X->FitRevision = fit.revision;
        X->FitRotation = fit.rotation;
        X->FitSealVerified = sealVerified;
        ++X->FitSequence;
    }
"""
schedule = "    if (X->Powered) ScheduleRead(X, FALSE);\n"

def first_clear(position):
    return position + "    X->FitSealVerified = FALSE;"

START_MUTATIONS = [
    ("early-admission", 7, "native", "!extension.Started", [
        (load, "    X->Started = X->Powered = TRUE;\n" + load),
    ]),
    ("late-publication", 7, "native", "extension.FitRevision == expected_revision", [
        (install, ""), (schedule, schedule + install),
    ]),
    ("unlocked-fit", 7, "native", "extension.FitRevision == locked_revision", [
        (start, "    haveFit = haveFit && tw_cal_set_fit(&X->Eng, &fit);\n" + start),
        (install, install.replace("haveFit && tw_cal_set_fit(&X->Eng, &fit)", "haveFit")),
    ]),
    ("unlocked-revision", 7, "native", "extension.FitRevision == locked_revision", [
        (start, "    if (haveFit) X->FitRevision = fit.revision;\n" + start),
        (install, install.replace("        X->FitRevision = fit.revision;\n", "")),
    ]),
    ("backup-precedence", 7, "native", "extension.FitRevision == expected_revision", [
        ("    if (!decision.record) return FALSE;", """    if (canonical.record && backup.record) {
        decision.record = backup.record;
        decision.action = RDCH_LOAD_BACKUP;
    }
    if (!decision.record) return FALSE;"""),
    ]),
    ("skip-hosted-nt", 8, "legacy", "saw_cal_start_io && !binding_handles", [
        ("    CalibrationLocator(X, &snapshot);", """    if (g_CalibrationParameters) return FALSE;
    CalibrationLocator(X, &snapshot);"""),
    ]),
    *[("skip-hosted-95-second-enumeration", case, "legacy",
       "extension.FitRevision == expected_revision", [
        ("                    if (bracket) {", "                    if (bracket && !g_Hosted95) {"),
    ]) for case in (13, 14)],
    ("query-hosted-95-opened-name", 10, "legacy", "!binding_queries", [
        ("                if (!bracket)", "                if (!bracket || g_Hosted95)"),
    ]),
    *[("accept-duplicate-exact-name", case, "legacy",
       "extension.FitRevision == expected_revision", [
        ("            if (exact) return STATUS_DATA_ERROR;\n", ""),
    ]) for case in (16, 18)],
    *[("accept-odd-path-length", 17, route, "!NT_SUCCESS(DriverEntry(&driver, &path))", [
        ("    if (Path->Length % sizeof(WCHAR)) return STATUS_INVALID_PARAMETER;\n", ""),
    ]) for route in ("native", "legacy")],
    ("loader-probe-failure-as-98-me", 19, "legacy",
     "g_HostUnknown && !g_Hosted95 && !g_HostedNt && !g_CalibrationRoot", [
        ("    if (!NT_SUCCESS(st) || got < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||",
         "    if (!NT_SUCCESS(st)) return 0;\n"
         "    if (got < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||"),
    ]),
    ("snapshot-installs", 9, "native", "!extension.FitRevision && !extension.Eng.fit_mode", [
        ("static void CompareCalibration(",
         "static struct rdch_cal_record *snapshot_refresh;\n\nstatic void CompareCalibration("),
        ("    State->backup = ClassifyCalValue(&current.Value[1], 0, NULL);",
         """    State->backup = ClassifyCalValue(&current.Value[1], 0, NULL);
    if (snapshot_refresh && !Snapshot->Revision && State->canonical == RDCH_BIND_V)
        rdch_cal_decode(snapshot_refresh, current.Value[0].Bytes, current.Value[0].Size, 1);"""),
        ("    CAL_SNAPSHOT fit;\n", "    CAL_SNAPSHOT fit;\n    struct rdch_cal_record refresh = {0};\n"),
        ("        CompareCalibration(&fit, &calibration);", """        snapshot_refresh = &refresh;
        CompareCalibration(&fit, &calibration);
        snapshot_refresh = NULL;"""),
        ("                               rdch_bind_state(&calibration));", """                               rdch_bind_state(&calibration));
                    if (calibration.unchanged && refresh.revision && tw_cal_set_fit(&x->Eng, &refresh))
                        x->FitRevision = refresh.revision;"""),
    ]),
    ("wrong-seal-source", 3, "native", "extension.FitSealVerified == expected_sealed", [
        ("seen.Value[decision.action == RDCH_LOAD_BACKUP ? 1 : 0].Size", "seen.Value[0].Size"),
    ]),
    ("hide-reset-seal", 5, "native", "RDCH_SN_CAL_CRC_VALID", [
        ("if (!X->Native && X->FitSealVerified)", "if (!X->Native && X->FitSealVerified && X->Eng.fit_mode == 2)"),
    ]),
    ("seal-left-at-stop", 7, "native", "!extension.FitRevision && !extension.FitSealVerified", [
        ("    X->ConfigBusy = TRUE;\n" + first_clear("    X->FitRevision = 0;\n"),
         "    X->ConfigBusy = TRUE;\n    X->FitRevision = 0;"),
    ]),
]


LOG_GUARD = "if (!X->Capture.lease.value && DiagnosticsEnabled())"
FIT_CHECK = "if (tw_cal_set_fit(&x->Eng, &cap->installed) == 1) {"
CAPTURE_CALL = "        result = rdch_cap_call(cap, Code, owner, Buffer, In, Buffer, Out, &used);"
BAD_PATH = "!extension.Capture.route.path && !extension.Capture.route.path_len"
REPLY_LENGTH = "used == (path ? 226U + length : 224U)"
CAPTURE_MUTATIONS = [
    ("hosted-95-driver-entry-binding", 38, ("legacy",), "hosted95_second ?", [
        ("    chars = bytes / sizeof(WCHAR) - 1;",
         "    {\n"
         "        static const WCHAR prefix[] = L\"System\\\\CurrentControlSet\\\\Services\\\\Class\\\\\";\n"
         "        UNICODE_STRING path;\n"
         "        const WCHAR *link = g_CalibrationService + RTL_NUMBER_OF(prefix) - 1;\n"
         "        RtlInitUnicodeString(&path, link);\n"
         "        bytes = path.MaximumLength;\n"
         "        RtlCopyMemory(Binding, link, bytes);\n"
         "    }\n"
         "    chars = bytes / sizeof(WCHAR) - 1;"),
    ]),
    ("hosted-95-cache-first-binding", 38, ("legacy",), "hosted95_second ?", [
        ("    return separator ? chars : 0;",
         "    if (separator) {\n"
         "        static WCHAR saved[260];\n"
         "        static ULONG savedChars;\n"
         "        if (!savedChars) {\n"
         "            savedChars = chars;\n"
         "            RtlCopyMemory(saved, Binding, (chars + 1) * sizeof(WCHAR));\n"
         "        }\n"
         "        RtlCopyMemory(Binding, saved, (savedChars + 1) * sizeof(WCHAR));\n"
         "        return savedChars;\n"
         "    }\n"
         "    return 0;"),
    ]),
    ("hosted-95-peer-ignores-root", 38, ("legacy",),
     "RDCHCTL_CAL_BEGIN, slot, generation, 1, 0, NULL, buf) == 0", [
        ("if (a != b) return FALSE;", "(void)a; (void)b;"),
    ]),
    ("hosted-95-skip-restart-resolution", 38, ("legacy",), "hosted95_bindings == resolutions + 1", [
        ("    if (g_Hosted95) ResolveHosted95Root(X);",
         "    if (g_Hosted95 && !X->Hosted95PathLength) ResolveHosted95Root(X);"),
    ]),
    ("hosted-95-allow-extra-separator", 40, ("legacy",), "!extension.Hosted95PathLength", [
        ("if (!i || separator || i + 1 == chars)", "if (!i || i + 1 == chars)"),
    ]),
    ("hosted-path-ignores-capacity", 38, ("legacy",), "!HostedCalibrationPath(root,", [
        ("Characters <= start || Characters - start >= Capacity",
         "(void)Capacity, Characters <= start || Characters - start >= sizeof(g_HostedCalPath)"),
    ]),
    ("hosted-95-publish-without-device-lock", 38, ("legacy",),
     "extension.Lock && level == DISPATCH_LEVEL", [
        ("    KeAcquireSpinLock(&X->Lock, &irql);\n    X->Hosted95PathLength = length;",
         "    (void)irql;\n    X->Hosted95PathLength = length;"),
        ("    KeReleaseSpinLock(&X->Lock, irql);\n    KeSetEvent(&g_ControlGate, 0, FALSE);\n"
         "    if (resolved) ExFreePool(resolved);",
         "    KeSetEvent(&g_ControlGate, 0, FALSE);\n    if (resolved) ExFreePool(resolved);"),
    ]),
    ("hosted-95-snapshot-without-root-pin", 38, ("legacy",), "!Hosted95GateOpen()", [
        ("    if (g_Hosted95)\n        KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);",
         "    if (!g_Hosted95)\n        KeWaitForSingleObject(&g_ControlGate, Executive, KernelMode, FALSE, NULL);"),
        ("    if (!g_Hosted95)\n#endif\n        KeWaitForSingleObject",
         "    if (g_Hosted95)\n#endif\n        KeWaitForSingleObject"),
    ]),
    ("hosted-95-stack-snapshot-root", 38, ("legacy",), "sizeof(CAL_SNAPSHOT)", [
        ("    ULONG Generation, Sequence, Revision;",
         "    WCHAR Hosted95Root[260];\n    ULONG Generation, Sequence, Revision;"),
    ]),
    ("hosted-95-stack-resolution-buffer", 38, ("legacy",), "data == (WCHAR *)last_pool", [
        ("    } *resolved = ExAllocatePool(NonPagedPool, sizeof(*resolved));",
         "    } buffer, *resolved = &buffer;"),
        ("    if (resolved) ExFreePool(resolved);", ""),
    ]),
    ("hosted-95-driver-entry-settings", 38, ("legacy",), "other.Cfg.scroll_step == 3600", [
        ("            RtlInitUnicodeString(&name, X->Hosted95Root);",
         "            RtlInitUnicodeString(&name, g_Parameters);\n"
         "            InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | TOUCH_KERNEL_HANDLE,\n"
         "                                       NULL, NULL);\n"
         "            st = ZwOpenKey(Key, KEY_QUERY_VALUE, &oa);\n"
         "            KeSetEvent(&g_ControlGate, 0, FALSE);\n"
         "            return st;"),
    ]),
    ("hosted-95-driver-entry-debug", 38, ("legacy",), "extension.Cfg.scroll_step == 2400 && g_Head.level", [
        ("    if (!g_DeviceParameters && !g_Hosted95) return;",
         "    if (!g_DeviceParameters) return;"),
    ]),
    ("hosted-95-driver-entry-set-level", 38, ("legacy",), "SetLevel(RDCH_LEVEL_OFF) == STATUS_SUCCESS", [
        # SetDebugLevel's line; ReloadLevel has the same line before #else.
        ("    if (g_DeviceParameters || g_Hosted95) level = ReadFirstDeviceLevel(D);\n    else\n#endif",
         "    if (g_DeviceParameters) level = ReadFirstDeviceLevel(D);\n    else\n#endif"),
    ]),
    ("hosted-95-remove-skips-level-wait", 38, ("legacy",), "level_remove_waits == 1", [
        ("        if (g_DeviceParameters || g_Hosted95)\n            KeWaitForSingleObject(&X->LevelReadIdle",
         "        if (g_DeviceParameters)\n            KeWaitForSingleObject(&X->LevelReadIdle"),
    ]),
    ("hosted-95-omit-identity-path", 35, ("legacy",), REPLY_LENGTH, [
        ("            route.path_len = X->Hosted95PathLength;", ""),
    ]),
    ("hosted-95-reject-first-capture", 35, ("legacy",),
     "g_Hosted95 && extension.CaptureNameVerified", [
        ("X->CaptureNameVerified = seen.Missing;", "X->CaptureNameVerified = !g_Hosted95 && seen.Missing;"),
    ]),
    ("hosted-95-accept-missing-readback", 35, ("legacy",), "0, token, NULL, buf) == 8", [
        ("    if (!x->CalibrationReadback || !SameBytes(Expected,",
         "    if (g_Hosted95 && !x->CalibrationReadback) {\n"
         "        RtlCopyMemory(Actual, Expected, RDCH_CAL_BYTES);\n"
         "        return RDCH_CAP_OK;\n"
         "    }\n"
         "    if (!x->CalibrationReadback || !SameBytes(Expected,"),
    ]),
    *[(f"hosted-95-deny-{name}", 35, ("legacy",), assertion, [
        ("    if (Operation == RDCHCTL_CAL_IDENTITY)",
         f"    if (g_Hosted95 && {condition}) return 0;\n"
         "    if (Operation == RDCHCTL_CAL_IDENTITY)"),
    ]) for name, condition, assertion in (
        ("begin", "Operation == RDCHCTL_CAL_BEGIN", "generation, 1, 0, NULL, buf) == 0"),
        ("save", "Operation == RDCHCTL_CAL_SAVE && Flags == RDCH_CAP_SAVE_FIT",
         "RDCH_CAP_SAVE_FIT, token, &record, buf) == 0"),
        ("reset", "Operation == RDCHCTL_CAL_SAVE && Flags == RDCH_CAP_RESET",
         "RDCH_CAP_RESET, 0, &record, buf) == 0"),
    )],
    *[(f"hosted-95-hide-{bit.lower()}", 35, ("legacy",),
       "rdch_get16(buf + 38) == caps", [
        ("            if (!X->Enabled) Row->caps |= RDCH_ST_CAP_CAPTURE_READY;",
         "            if (!X->Enabled) Row->caps |= RDCH_ST_CAP_CAPTURE_READY;\n"
         f"            if (g_Hosted95) Row->caps &= ~RDCH_ST_CAP_{bit};"),
    ]) for bit in ("CAPTURE", "SAVE", "RESET", "CAPTURE_READY")],
    ("hosted-95-accept-key-conflict", 39, ("legacy",), "!extension.CaptureNameVerified", [
        ("    *Conflict = twin;", "    if (g_Hosted95) twin = FALSE;\n    *Conflict = twin;"),
    ]),
    ("hosted-95-create-missing-parameters", 41, ("legacy",), "!extension.CaptureNameVerified", [
        ("if (g_Hosted95 && i < 2) return FALSE;", "if (g_Hosted95 && i < 1) return FALSE;"),
    ]),
    ("accept-identity-prefix", 30, ("legacy",), BAD_PATH,
     [("    if (!RtlEqualUnicodeString(&prefix, &machine, TRUE)) return 0;",
       "    (void)RtlEqualUnicodeString(&prefix, &machine, TRUE);")]),
    # Grow the producer buffer by one so accepting 260 bytes is memory-safe.
    ("accept-260-byte-identity-path", 31, ("legacy",), BAD_PATH,
     [("static char g_HostedCalPath[260];", "static char g_HostedCalPath[261];")]),
    ("accept-identity-trailing-separator", 32, ("legacy",), "g_HostedNt && !g_HostedCalPathLength",
     [("    if (previous == L'\\\\') return 0;\n", "")]),
    ("accept-identity-empty-component", 33, ("legacy",), BAD_PATH,
     [(" || (ch == L'\\\\' && previous == L'\\\\')", "")]),
    ("accept-identity-non-ascii", 34, ("legacy",), BAD_PATH,
     [("ch < 0x20 || ch > 0x7e || (ch == L'\\\\'", "(ch == L'\\\\'")]),
    ("terminal-server-capture", 17, ("legacy",),
     "generation, 1, 0, NULL, buf) == 10", [
        ("    if (g_StatusWithhold) return 0;",
         "    if (g_StatusWithhold && Operation == RDCHCTL_CAL_BEGIN) return 1;\n"
         "    if (g_StatusWithhold) return 0;"),
    ]),
    ("apply-backup-without-canonical", 18, ("native", "legacy"), "(test == 23 ? 0U : 8U)", [
        ("    ObserveCalibration(Snapshot, id, &seen, TRUE);",
         "    ObserveCalibration(Snapshot, id, &seen, FALSE);\n"
         "    if (value->Status == STATUS_OBJECT_NAME_NOT_FOUND) value = &seen.Value[1];"),
    ]),
    ("capture-coordinate-log", 27, ("native", "legacy"), '!strstr(head_text, "pointer x=")',
     [(LOG_GUARD, "if (DiagnosticsEnabled())")]),
    ("ignore-fit-result", 28, ("native", "legacy"), "== (test == 28 ? 8U",
     [(FIT_CHECK, "if ((tw_cal_set_fit(&x->Eng, &cap->installed), 1)) {")]),
    ("identity-path-log", 29, ("legacy",), "memcmp(buf + i, IDENTITY_CANARY",
     [("            route.path_len = g_HostedCalPathLength;",
       "            route.path_len = g_HostedCalPathLength;\n"
       "            Log(RDCH_LEVEL_DIAG, X, route.path);")]),
]


def run(command, work, cwd=None):
    env = dict(os.environ, TEMP=str(work), TMP=str(work), TMPDIR=str(work))
    return subprocess.run(command, cwd=cwd or work, env=env, capture_output=True, text=True,
                          creationflags=subprocess.CREATE_NO_WINDOW, timeout=120)


def check_build(command, work, label):
    result = run(command, work)
    print(f"{label} build exit {result.returncode}", flush=True)
    if result.returncode:
        print(result.stdout + result.stderr, end="")
    return result.returncode == 0


def check_case(exe, work, case, expected=None):
    result = run([exe, case], work)
    print(f"{exe.stem} {case} exit {result.returncode}", flush=True)
    if expected is not None:
        for line in result.stdout.splitlines():
            if line.startswith("FAIL line ") and expected in line and result.returncode == 1:
                print(line, flush=True)
                return True
    elif result.returncode == 0:
        return True
    print(result.stdout + result.stderr, end="")
    return False


def check_mutations(wdk, work):
    driver = TOUCH / "rdctouch.c"
    header = work / "rdctouch-source.h"
    header.write_text('#define RDCTOUCH_SOURCE "rdctouch-altered.c"\n', encoding="ascii")
    cases = [("start", name, case, route, assertion, driver, edits)
             for name, case, route, assertion, edits in START_MUTATIONS]
    unknown = "g_HostUnknown && !g_Hosted95 && !g_HostedNt && !g_CalibrationRoot"
    length_check = "    if (length != sizeof(loaders[0]) && length != sizeof(loaders[0]) - sizeof(WCHAR))"
    loader_mutations = [
        (20, "empty", length_check, "    if (length == 0) return 0;\n" + length_check),
        (21, "short", length_check, "    if (length == 2 * sizeof(WCHAR)) return 0;\n" + length_check),
        (22, "other", "- 1) return host;\n    }\n    return -1;\n", "- 1) return host;\n    }\n    return 0;\n"),
        (23, "suffix", "    if (length == sizeof(loaders[0]) && data[RTL_NUMBER_OF(loaders[0]) - 1])\n"
         "        return -1;\n", ""),
        (24, "type", "got > sizeof(buffer) || value->Type != REG_SZ)", "got > sizeof(buffer))"),
        (25, "odd", length_check, "    length -= length % sizeof(WCHAR);\n" + length_check),
        (26, "long", length_check, "    if (length > sizeof(loaders[0])) length = sizeof(loaders[0]);\n"
         + length_check),
        (27, "truncated", "    if (length > got - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data))\n"
         "        return -1;\n", ""),
        (28, "header", "got < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||", ""),
        (29, "oversized-result", "got > sizeof(buffer) || ", ""),
    ]
    cases += [("start", "loader-" + name, case, "legacy", unknown, driver, [(before, after)])
              for case, name, before, after in loader_mutations]
    cases += [("capture", name, case, route, assertion, driver, edits)
              for name, case, routes, assertion, edits in CAPTURE_MUTATIONS
              for route in routes]
    cases.append(("capture", "ignore-identity-store-kind", 36, "legacy", REPLY_LENGTH,
                  CALIBCAP, [("route->store != 4 || ", "")]))
    ok = True
    for suite, name, case, route, assertion, source, edits in cases:
        altered = source.read_text(encoding="ascii")
        for before, after in edits:
            if altered.count(before) != 1:
                raise ValueError(f"{name}: expected one match for {before!r}")
            altered = altered.replace(before, after)
        mutant = work / f"{source.stem}-altered.c"
        mutant.write_text(altered, encoding="ascii")
        exe = work / "trdclife-altered.exe"
        command = fixture_command(wdk, exe, native=route == "native")
        if source == driver:
            command[1:1] = [f"/FI{header}", f"/I{work}", f"/I{TOUCH}"]
        else:
            command[command.index(source)] = mutant
        ok &= (check_build(command, work, f"{name}-{route} case {case}") and
               check_case(exe, work, f"diag-snapshot-cal-{suite}-{case}", assertion))
    return ok


def check_core(wdk, work):
    core = SRC / "core"
    suites = {
        "tstatus": [core / "status/test/tstatus.c", core / "status/rdchstat.c"],
        "tdump": [core / "diag/test/tdump.c", *[core / "diag" / (name + ".c") for name in
                  ("rdchdiag", "snapblk", "snapexport", "hiddump", "usbdump", "rptout",
                   "findings", "sha256")]],
    }
    ok = True
    for name, sources in suites.items():
        exe = work / f"{name}.exe"
        command = [wdk / "bin/x86/x86/cl.exe", "/nologo", "/W3", "/WX", "/MT", "/X",
                   *[f"/I{path}" for path in
                     (wdk / "inc/crt", wdk / "inc/api", SRC / "include", core / "status")],
                   *sources, f"/Fe{exe}", "/link", f"/LIBPATH:{wdk / 'lib/Crt/i386'}",
                   f"/LIBPATH:{wdk / 'lib/wxp/i386'}", "kernel32.lib"]
        if check_build(command, work, name):
            result = run([exe], work, SRC.parent)
            print(f"{name} exit {result.returncode}")
            print(result.stdout + result.stderr, end="")
            ok &= result.returncode == 0
        else:
            ok = False
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("suite", choices=("capture", "start", "mutations", "core"))
    parser.add_argument("--output-dir", type=Path, default=TOUCH.parents[1] / "out/host/wdm")
    args = parser.parse_args()
    wdk = kit_path()
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="calibhost-", dir=output) as directory:
        work = Path(directory)
        if args.suite == "mutations":
            return int(not check_mutations(wdk, work))
        if args.suite == "core":
            return int(not check_core(wdk, work))
        ok = True
        for native, route in ((True, "native"), (False, "legacy")):
            exe = work / f"trdclife-{route}.exe"
            if check_build(fixture_command(wdk, exe, native), work, exe.stem):
                for case in calibration_cases(args.suite, native):
                    ok &= check_case(exe, work, case)
            else:
                ok = False
        return int(not ok)


if __name__ == "__main__":
    sys.exit(main())
