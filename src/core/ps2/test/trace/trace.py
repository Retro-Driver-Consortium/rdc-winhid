# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage instrumented copies of the existing fixtures and compare their output."""

from concurrent.futures import ThreadPoolExecutor
from difflib import SequenceMatcher
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys

TRACE = Path(__file__).resolve().parent
ROOT = TRACE.parents[4]
PS2 = Path("src/core/ps2")
DOS = PS2 / "dos9x"
NT = PS2 / "nt"
# The DOS and 9x fixtures take the SMBus interface header of the platform.
PLATINC = Path(os.environ.get("PLATFORMDIR") or ROOT.parent / "plat-dev").resolve() / "include"
ENGINE = Path("src/core/engine")
DOS_TEST = DOS / "test/ps2test.c"
DOS_MODEL = DOS / "test/ps2model.h"
NT_TEST = NT / "test/tps2pad.c"
ALPS_TEST = NT / "test/talpsmodel.c"
TP_TEST = PS2 / "test/ttpoint.c"
DOS_ENGINE = ENGINE / "dos9x/ptp.c"
NT_ENGINE = ENGINE / "nt/ptp.c"
RESOLVING_SLICES = {"S1 G1", "S1 G2", "S1 G3", "S1 G4", "S2", "5.11", "S1 S", "S1 rollback", "S1 family"}
CONTROLLER_DECISIONS = ("03", "09", "11", "29", "42", "44", "45", "46", "48", "49", "50", "51", "52", "53", "54", "55")
PAD_SOURCES = [PS2 / name for name in ("ps2.c", "synaptics.c", "elan.c", "alps.c",
                                 "alps_v3.c", "alps_v7.c", "mouse.c",
                                 "alps_v1.c", "alps_v4.c", "alps_v6.c", "alps_v8.c", "synold.c", "elan_v1.c",
                                 "focaltech.c", "cypress.c", "sentelic.c", "lifebook.c", "byd.c", "vmmouse.c", "ps2opt.c")]
# ps2tp.c has the single send of its own.
ONCE = "-DWH_PS2_HOST_SEND_ONCE"


def entry(source, name, code, declarations=""):
    """Insert statements after leading declarations for C89 compilers."""
    pattern = r"^([^\n]*(?<!\w)" + name + r"\([^\n]*\))\n? ?\{" + declarations
    source, count = re.subn(pattern, lambda m: m[0] + "\n    " + code,
                            source, flags=re.M)
    if count != 1:
        raise ValueError(f"Expected one definition of {name}, got {count}")
    return source


def around(source, signature, arguments, before="", after=""):
    """Wrap a fixture transport callback without changing its return value."""
    kind, name = signature.split("(", 1)[0].rsplit(" ", 1)
    original = signature.replace(name + "(", name + "_original(", 1)
    wrapper = (
        f"{original};\n{signature}\n{{\n"
        f"    {kind.split()[-1]} result;\n"
        f"    {before}\n"
        f"    result = {name}_original({arguments});\n"
        f"    {after}\n    return result;\n}}\n\n{original}"
    )
    anchor = signature + "\n{"
    if source.count(anchor) != 1:
        raise ValueError(f"Expected one definition of {name}")
    return source.replace(anchor, wrapper + "\n{")


def marker(name):
    return f'puts("@@ {name}");'


def scenarios(source, cases):
    for call, name in cases:
        anchor = "\n    " + call
        if source.count(anchor) != 1:
            raise ValueError(f"Expected one scenario entry {call}")
        source = source.replace(anchor, "\n    " + marker(name) + anchor)
    return source


def dos_model(source):
    source = around(source, "static int io_cmd(u8 c)", "c",
                    'printf("send %02X us=%u\\n", c, now_us);',
                    'printf("send-result %d us=%u\\n", result, now_us);')
    source = around(source, "static int io_read(u32 ms)", "ms",
                    'printf("read %u us=%u\\n", ms, now_us);',
                    'trace_reply("read-result", result, now_us);')
    source = source.replace("outq[on++] = b;", 'trace_reply("queued", b, now_us); outq[on++] = b;')
    return source


def dos_test(source):
    # The trace scenarios supply their own ports. The regular host build
    # exercises the separate command-byte fixture in the same source.
    a = source.index("#if defined(PKG_HID) || defined(TEST_KBC)")
    b = source.index('#include "ps2model.h"', a)
    source = source[:a] + ('#include "../../../engine/dos9x/ptp.c"\n'
                           '#include "../ps2tp.c"\n\n') + source[b:]
    source = source.replace("    test_kbc_command_byte();\n", "")
    source = entry(source, "count_pointer", 'TRACE_POINTER("probe-sink", dx, dy, dz, dw, buttons);')
    for name, fmt, args in (
        ("hid_diag_probe", " fn=%u", ", fn"),
        ("hid_diag_query", " fn=%u op=%u addr=%u", ", fn, op, addr"),
        ("hid_diag_report", " fn=%u", ", fn"),
    ):
        code = f'printf("{name}{fmt}"{args}); trace_bytes(data, len);' if name != "hid_diag_probe" else (
            'printf("hid_diag_probe fn=%u\\n", fn);')
        declarations = r"\n    unsigned i;" if name == "hid_diag_report" else ""
        source = entry(source, name, code, declarations)
    source = source.replace("    (void)fn; (void)step;",
        '    printf("hid_diag_refuse %u %u %u %u %u %u %u %u %u\\n",\n'
        '           fn, step, reason, status, detail, detail2, flags, waited, limit);\n'
        '    (void)fn; (void)step;')
    names = ("synaptics hpmini elan nav50 syn_secondary syn_single syn_edge_tap "
             "syn_edge_drag alps_detection alps_pad alps_special alps_stick alps_interleave")
    for name in names.split():
        call = f"test_{name}();"
        pattern = rf"^( +){re.escape(call)}$"
        source, count = re.subn(pattern, lambda m: m[1] + marker(name.replace("_", "-")) +
                                "\n" + m[0], source, flags=re.M)
        if count != 1:
            raise ValueError(call)
    source = source.replace("int main(int argc", '#include "controller.c"\n\nint main(int argc')
    source = entry(source, "main", """#ifdef PS2_CONTROLLER_DECISIONS
    controller_decisions();
    return fails != 0;
#endif""")
    return source.replace('    printf("ps2: %s',
                          '    controller_scenarios();\n    printf("ps2: %s')


def dos_engine(source):
    source = source.replace("    u32 now = plat_ms();", "    u32 now;")
    # Keep the clock sample after the trace, as in the frozen recording.
    source = entry(source, "ptp_tick", 'printf("engine-tick us=%u\\n", now_us);\n    now = plat_ms();',
                   r"\n    int i;\n    u32 now;")
    source = entry(source, "ptp_contacts",
        'int trace_i;\n    printf("contacts n=%d buttons=%d", n, buttons);\n'
        '    for (trace_i = 0; trace_i < n; trace_i++) printf(" %u:%d,%d", c[trace_i].id, c[trace_i].x, c[trace_i].y);\n'
        '    putchar(\'\\n\');', r'\n    int i;')
    for name, code in (
        ("ptp_free", 'printf("engine-free present=%d\\n", p != NULL);'),
        ("ptp_cancel_tap", 'puts("engine-cancel-tap");'),
        ("ptp_relative", 'TRACE_POINTER("engine-relative", dx, dy, dz, 0, b);'),
    ):
        source = entry(source, name, code)
    return source


def dos_pad(source):
    source = source.replace("    plat_udelay(us);",
                            '    printf("clock-step us=%u +%u\\n", now_us, (unsigned)us);\n'
                            '    plat_udelay(us);')
    source = source.replace("    u32 f = irq_save();", "    u32 f;")
    source = entry(source, "ps2tp_tick", 'printf("tick us=%u\\n", now_us);\n    f = irq_save();',
                   r"\n    unsigned i;\n    u32 f;")
    for name, code in (
        ("ps2tp_byte", 'printf("feed %02X us=%u\\n", b, now_us);'),
        ("ps2tp_probe", 'printf("probe us=%u sink=%d\\n", now_us, out != NULL);'),
        ("ps2tp_off", 'printf("off us=%u\\n", now_us);'),
        ("alps_pad_out", 'TRACE_POINTER("alps-pad-out", dx, dy, dz, dw, b);'),
    ):
        source = entry(source, name, code)
    source = around(source, "u32 ps2tp_stats(u32 *bad)", "bad",
        "", 'printf("stats packets=%u bad=%u\\n", result, n_bad + pad_state.WireErrors);')
    source = source.replace("int ps2tp_probe(", "static int trace_probe(")
    anchor = "/* the same touchpad again"
    if source.count(anchor) != 1:
        raise ValueError("missing DOS/9x probe boundary")
    return source.replace(anchor, """
int ps2tp_probe(const struct ps2io *p, void (*out)(int, int, int, int, int))
{
    int result = trace_probe(p, out);
    printf("probe-result %d kind=%d companion=%d us=%u\\n",
           result, pad_state.Proto, pad_state.CompanionAddress != 0, now_us);
    return result;
}

""" + anchor)


def nt_hooks(source):
    return source.replace('void RdcLegacyPinchWheel(SHORT Detents) { (void)Detents; }',
        'void RdcLegacyPinchWheel(SHORT Detents) { printf("legacy-zoom %d\\n", Detents); }'
    ).replace('BOOLEAN RdcLegacyPinchKey(BOOLEAN Down) { (void)Down; return TRUE; }',
        'BOOLEAN RdcLegacyPinchKey(BOOLEAN Down) { printf("legacy-key %u\\n", Down); return TRUE; }'
    ).replace('BOOLEAN RdcLegacyPinchPath(void) { return TRUE; }',
        'BOOLEAN RdcLegacyPinchPath(void) { puts("legacy-route 1"); return TRUE; }')


def nt_test(source):
    source = nt_hooks(source)
    source = source.replace('Q[Qt++ % 16] = b;', 'trace_reply("queued", b, Now); Q[Qt++ % 16] = b;')
    source = around(source, "static BOOLEAN SendAck(void *Ctx, UCHAR b)", "Ctx, b",
        'printf("send %02X ms=%u\\n", b, Now);',
        'printf("send-result %u ms=%u\\n", result, Now);')
    source = around(source, "static int Read(void *Ctx, ULONG Ms)", "Ctx, Ms",
        'printf("read %u ms=%u\\n", Ms, Now);',
        'trace_reply("read-result", result, Now);')
    source = entry(source, "Out", 'TRACE_POINTER("pointer", Dx, Dy, W, P, B);')
    return scenarios(source, [
        ("r = Detect(M_SYN);", "synaptics"),
        ("r = Detect(M_ELAN);", "elan"),
        ("V7Stick = 1;\n    r = Detect(M_ALPS);", "alps-v7-stick"),
        ("V7ClickPad = 1;", "alps-v7-clickpad"),
        ("TestAlps2();", "alps-v2"),
        ("{\n        PTP_TOUCH t;", "engine-edge"),
        ("TestSynPackets();", "synaptics-packets"),
        ("TestElanPackets();", "elan-packets"),
        ("TestAlpsProfiles();", "alps-profiles"),
    ])


def alps_test(source):
    source = nt_hooks(source)
    source = source.replace('return (BOOLEAN)(core_read(c) == 0xFA);',
        '{\n        int ack = core_read(c);\n        trace_reply("ack-byte", ack, Now);\n'
        '        return (BOOLEAN)(ack == 0xFA);\n    }')
    source = around(source, "static BOOLEAN Send(void *ctx, UCHAR byte)", "ctx, byte",
        'printf("send %02X ms=%u\\n", byte, Now);',
        'printf("send-result %u ms=%u\\n", result, Now);')
    source = around(source, "static int Read(void *ctx, ULONG timeout)", "ctx, timeout",
        'printf("read %u ms=%u\\n", timeout, Now);',
        'trace_reply("read-result", result, Now);')
    source = entry(source, "Out", 'TRACE_POINTER("pointer", x, y, w, pan, b);')
    source = source.replace("core_read(&Core) == 0xAA", "Read(&Core, 0) == 0xAA")
    source = source.replace("core_read(&Core) == 0,", "Read(&Core, 0) == 0,")
    return scenarios(source, [
        ("TestPad(0x6303C8, 0xF8, 1, 1);", "alps-model-pass"),
        ("TestPad(0x220214, 0xFF, 1, 0);", "alps-model-dual"),
        ("TestPad(0x73020A, 0xF8, 0, 0);", "alps-model-pad"),
        ("TestSharedButtons();", "alps-model-shared-buttons"),
        ("TestInterleaved();", "alps-model-interleaved"),
        ("TestFallback(0x33020A);", "alps-model-fallback-v1"),
        ("TestFallback(0x730014);", "alps-model-fallback-v6"),
        ("TestFallback(0);", "alps-model-fallback-unknown"),
        ("TestExtras();", "alps-model-extras"),
        ("TestCommands();", "alps-model-commands"),
    ])


def tp_test(source):
    source = around(source, "static BOOLEAN Send(void *Ctx, UCHAR Byte)", "Ctx, Byte",
        'printf("send %02X\\n", Byte);', 'printf("send-result %u\\n", result);')
    for name in ("Read", "Timeout", "FirmwareTimeout"):
        source = around(source, f"static int {name}(void *Ctx, ULONG Ms)", "Ctx, Ms",
            f'printf("{name} %u\\n", Ms);', 'trace_reply("read-result", result, 0);')
    return scenarios(source, [(f"{name}();", f"trackpoint-{label}")
                             for name, label in (("Detect", "detect"), ("Framing", "framing"),
                                                ("Apply", "apply"), ("Safety", "safety"),
                                                ("NullIo", "null-io"))])


def nt_pad(source):
    source = source.replace("void Ps2PadByte(", "static void trace_byte(")
    source = source.replace("void Ps2PadTick(", "static void trace_tick(")
    source = entry(source, "trace_tick", 'printf("tick ms=%u\\n", OsTimeMs());',
                   r"\n    ULONG now = P->Proto == PS2PAD_ALPS \? OsTimeMs\(\) : 0;")
    source = entry(source, "Ps2PadStarted", 'printf("started ms=%u\\n", OsTimeMs());')
    source = source.replace("int Ps2PadDetect(", "static int trace_detect(")
    return source + """
void Ps2PadByte(PS2PAD *P, UCHAR B)
{
    printf("feed %02X ms=%u\\n", B, OsTimeMs());
    trace_byte(P, B);
    printf("packet-state buffered=%u frames=%u resyncs=%u\\n", P->Count, P->Packets, P->Resyncs);
}

void Ps2PadTick(PS2PAD *P)
{
    trace_tick(P);
    printf("packet-state buffered=%u frames=%u resyncs=%u\\n", P->Count, P->Packets, P->Resyncs);
}

int Ps2PadDetect(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    int result;
    printf("probe ms=%u sink=%d\\n", OsTimeMs(), Out != NULL);
    result = trace_detect(P, Io, Out, Ctx);
    printf("probe-result %d version=%u bounds=%d,%d,%d,%d ms=%u\\n",
           result, P->Ver, P->MinX, P->MaxX, P->MinY, P->MaxY, OsTimeMs());
    return result;
}
"""


def nt_engine(source):
    source = entry(source, "PtpFrame",
        'ULONG i;\n    printf("contacts ms=%u n=%u buttons=%u", OsTimeMs(), N, Buttons);\n'
        '    for (i = 0; i < N; i++) printf(" %u:%d,%d", T[i].Id, T[i].X, T[i].Y);\n'
        '    putchar(\'\\n\');', r"\n    ULONG k;")
    source = entry(source, "PtpTick", 'printf("engine-tick ms=%u\\n", OsTimeMs());')
    source = entry(source, "PtpRelative", 'TRACE_POINTER("engine-relative", Dx, Dy, Wheel, 0, Buttons);', r"\n    UCHAR b;")
    return source


def controller_transport(source):
    source = around(source, "int kbc_read(int aux, u32 ms)", "aux, ms",
        'printf("kbc-read aux=%d timeout-ms=%u us=%u\\n", aux, ms, now_us);',
        'trace_reply("kbc-result", result, now_us);')
    return around(source, "static int kbc_wait_ack(unsigned *left)", "left",
        'printf("kbc-read aux=1 timeout-ms=%u us=%u\\n", (*left + 499) / 500, now_us);',
        'trace_reply("kbc-result", result, now_us);')


def stage(build):
    for path, instrument in (
        (DOS_TEST, dos_test), (DOS_MODEL, dos_model), (DOS_ENGINE, dos_engine),
        (DOS / "ps2tp.c", dos_pad), (NT_TEST, nt_test),
        (DOS / "kbc.c", controller_transport),
        (ALPS_TEST, alps_test), (TP_TEST, tp_test),
        (PS2 / "ps2.c", nt_pad), (NT_ENGINE, nt_engine),
    ):
        output = build / path
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(f'#line 1 "{path.as_posix()}"\n' +
                          instrument((ROOT / path).read_text(encoding="ascii")),
                          encoding="ascii")
    path = DOS / "test/tp.h"
    source = (ROOT / path).read_text(encoding="ascii")
    source = entry(source, "plat_mouse", 'TRACE_POINTER("pointer", dx, dy, dz, dw, b);',
                   r"\n    int i;")
    source = entry(source, "mdelay", 'printf("clock-step us=%u +%u\\n", now_us, ms * 1000);')
    (build / path).write_text(source, encoding="ascii")


def invoke(args):
    return subprocess.check_output(args, cwd=ROOT)


def fixture_paths(build, group, fixture, sources):
    paths = []
    for path in (fixture, *sources):
        staged = build / path
        if group == "dos9x-native-decisions" and path == DOS_TEST:
            staged = ROOT / path
        # The NT wrappers sample the clock around probe and would advance the DOS fixture's clock.
        if path == PS2 / "ps2.c" and (group.startswith("dos9x-") or group == "decisions"):
            staged = ROOT / path
        paths.append(staged if staged.exists() else ROOT / path)
    return paths


def trace_header(group, dependencies):
    hashes = []
    for path in sorted(dependencies):
        if (ROOT / path).is_file():
            raw = (ROOT / path).read_bytes().replace(b"\r\n", b"\n")
            oid = hashlib.sha1(f"blob {len(raw)}\0".encode("ascii") + raw).hexdigest()
            hashes.append(f"{path.as_posix()}={oid}")
    return (f"group={group} blobs " + " ".join(hashes)).encode("ascii")


def compile_fixture(build, group, fixture, sources, flags, includes, provenance=True, report_failures=True):
    binary = build / (group + "-" + fixture.stem)
    command = ["gcc", "-std=gnu99", "-D__cdecl=", "-Wno-format", "-ffunction-sections", "-fdata-sections"]
    if group != "dos9x-native-decisions":
        command.extend(["-include", str(TRACE / "trace.h")])
    for include in includes:
        command.extend(["-I", str(ROOT / include)])
    paths = fixture_paths(build, group, fixture, sources)
    # -MM reports the actual tracked inputs, including headers selected by this build.
    dependencies = set()
    if provenance:
        for path in paths:
            dep = invoke([*command, *flags, "-MM", str(path)])
            for word in dep.decode("ascii").replace("\\\n", "").split()[1:]:
                local = Path(word).resolve()
                if local.is_relative_to(build):
                    dependencies.add(local.relative_to(build))
                elif local.is_relative_to(ROOT):
                    dependencies.add(local.relative_to(ROOT))
    subprocess.run([*command, *flags, *map(str, paths), "-Wl,--gc-sections",
                    "-o", str(binary)], cwd=ROOT, check=True)
    header = trace_header(group, dependencies) if provenance else b""
    try:
        result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, check=True).stdout
    except subprocess.CalledProcessError as error:
        if report_failures:
            output = error.stdout + error.stderr
            failures = [line for line in output.splitlines(keepends=True) if line.startswith(b"FAIL ")]
            sys.stderr.buffer.write(b"".join(failures) if failures else output[-1200:])
        raise
    return header, result


def decision_jobs(build):
    nt_includes = [PS2, ENGINE / "nt", "src/nt", "src/include",
                   "src/core/touch/test/host/parity-stubs", NT / "test", PS2 / "test"]
    for group, switches, includes in (
        ("decisions", ["-DUSB_HARNESS"], nt_includes),
        ("dos9x-decisions", ["-DPS2_DOS9X", "-DPS2_DOS9X_TEST"], [PS2, "src/include"]),
    ):
        yield group, PS2 / "test/tdecisions.c", [PS2 / "ps2.c", PS2 / "mouse.c"], ["-m32", *switches], includes
        yield group, PS2 / "test/tmousedecisions.c", [PS2 / "mouse.c", PS2 / "tpoint.c"], ["-m32", *switches], includes
    yield ("decisions", PS2 / "test/talpsdecisions.c", [*PAD_SOURCES, NT_ENGINE],
           ["-m32", "-DUSB_HARNESS", "-DPS2_TRACE_DECISIONS"], nt_includes)
    dos_includes = [build / DOS / "test", build / DOS, DOS / "test", DOS, PS2,
                    "src/dos/core", "src/include", "src/vxd", PS2 / "dos9x/test/qemu", TRACE, PLATINC]
    yield ("dos9x-controller-decisions", DOS_TEST, [*PAD_SOURCES, PS2 / "tpoint.c"],
           ["-m32", "-DPS2_DOS9X", "-DPS2_DOS9X_TEST", "-DPS2_CONTROLLER_DECISIONS", "-DPKG_HID", ONCE],
           dos_includes)
    yield ("dos9x-native-decisions", DOS_TEST, [*PAD_SOURCES, PS2 / "tpoint.c"],
           ["-m32", "-DPS2_DOS9X", "-DPS2_DOS9X_TEST", "-DTEST_KBC", ONCE], dos_includes)
    for group, switches in (("dos9x-plain-decisions", []), ("dos9x-pkg-hid-decisions", ["-DPKG_HID", "-DPS2_FAM_ALPS_V3_V5=1", "-DPS2_FAM_ALPS_V7=1"])):
        yield (group, PS2 / "test/tdosdecisions.c", [*PAD_SOURCES, PS2 / "tpoint.c"],
               ["-m32", "-DPS2_DOS9X", "-DPS2_DOS9X_TEST", ONCE, *switches], dos_includes)


def decision_tests(build, suite=None):
    for job in decision_jobs(build):
        if suite is not None and suite != job[0] + "/" + job[1].stem:
            continue
        _, result = compile_fixture(build, *job, provenance=False)
        output = result.decode("ascii")
        if job[0] == "dos9x-controller-decisions":
            output = "DOS/9x controller decision fixtures passed\n"
        elif job[0] == "dos9x-native-decisions" or job[1].stem == "tdosdecisions":
            output = output.splitlines()[-1] + "\n"
        print(output, end="", flush=True)


def fixture_jobs(build):
    dos_includes = [build / DOS, DOS / "test", DOS, PS2, "src/dos/core", "src/include", "src/vxd",
                    PS2 / "dos9x/test/qemu", TRACE, PLATINC]
    nt_includes = [PS2, ENGINE / "nt", "src/nt", "src/include",
                   "src/core/touch/test/host/parity-stubs", NT / "test", PS2 / "test"]
    jobs = []
    dos_sources = [*PAD_SOURCES, PS2 / "tpoint.c"]
    for group, switches in (("dos9x-plain", []), ("dos9x-pkg-hid", ["-DPKG_HID"])):
        jobs.append((group, DOS_TEST, dos_sources,
                     ["-m32", "-DPS2_DOS9X", "-DPS2_DOS9X_TEST", ONCE, *switches], dos_includes))
    for group, arch, switches in (
        ("nt-legacy", "-m32", []),
        ("nt-wdm-x86", "-m32", ["-DRDC_WDM_PINCH"]),
        ("nt-wdm-amd64", "-m64", ["-DRDC_WDM_PINCH"]),
    ):
        # The goldens predate the v1 and v6 decoders and the Cypress and Sentelic
        # probes: without these families a build still gives the recorded refusal
        # and probe bytes. The family fixtures check them and the probe order.
        flags = [arch, "-DUSB_HARNESS", "-D_vsnprintf=vsnprintf", "-DPS2_FAM_ALPS_V1=0", "-DPS2_FAM_ALPS_V6=0",
                 "-DPS2_FAM_CYPRESS=0", "-DPS2_FAM_SENTELIC=0", *switches]
        for fixture in (NT_TEST, ALPS_TEST, TP_TEST):
            sources = [PS2 / "tpoint.c"] if fixture == TP_TEST else [*PAD_SOURCES, NT_ENGINE]
            if switches and fixture != TP_TEST:
                sources.append((TRACE / "nt-hooks.c").relative_to(ROOT))
            jobs.append((group, fixture, sources, flags, nt_includes))
    return jobs


def capture(build):
    stage(build)
    decision_tests(build)
    jobs = fixture_jobs(build)
    with ThreadPoolExecutor(max_workers=4) as workers:
        futures = [workers.submit(compile_fixture, build, *job) for job in jobs]
        for job, future in zip(jobs, futures):
            yield job[0], future.result()


CLOCK = re.compile(r"(?<![a-z-])(us|ms|time)=([0-9]+)")


def trace_clock(lines):
    for line in lines:
        match = CLOCK.search(line)
        if match:
            return int(match[2])
    return None


def trace_keys(lines):
    probe = feed = 0
    key = "start"
    for line in lines:
        if line.startswith("probe "):
            probe += 1
            key = f"probe/{probe}"
        elif line.startswith("feed "):
            feed += 1
            key = f"feed/{feed}/{line.split()[1]}"
        yield key
    yield key


def read_origin_clocks(path):
    offsets = {}
    for number, line in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        try:
            group, scenario, decision, before, after = line.split()
            key = ((group, scenario), decision)
            delta = int(after) - int(before)
            if not delta or key in offsets:
                raise ValueError("zero or duplicate origin in capture evidence")
            offsets[key] = delta
        except ValueError as error:
            raise ValueError(f"{path.name}:{number}: {error}") from error
    return offsets


def read_ledger(path):
    entries, offsets, confirmations, steps = {}, {}, {}, {}
    for number, line in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        try:
            group, scenario, causes, event, *delta = json.loads(line)
            if (not re.fullmatch(r"(?:dos9x|nt)-[a-z0-9-]+", group)
                    or not re.fullmatch(r"[a-z0-9-]+", scenario)
                    or not causes or any(not re.fullmatch(r"D-PS-(0[1-9]|[1-4][0-9]|5[0-8])", decision)
                                         or resolving_slice not in RESOLVING_SLICES
                                         for decision, resolving_slice in causes)):
                raise ValueError("invalid build, scenario or decision attribution")
            key = (group, scenario)
            if event == "ccb-confirm":
                candidates, = delta
                if (causes != [["D-PS-52", "5.11"]] or key in confirmations
                        or group not in {"dos9x-plain", "dos9x-pkg-hid"}
                        or not scenario.startswith("controller-")
                        or not isinstance(candidates, list) or not candidates
                        or any(not re.fullmatch(r"[0-9A-F]{2}", c) for c in candidates)):
                    raise ValueError("invalid or duplicate controller confirmation")
                confirmations[key] = candidates
                continue
            if event == "origin":
                offset, = delta
                if len(causes) != 1 or type(offset) is not int or not offset or (key, causes[0][0]) in offsets:
                    raise ValueError("invalid or duplicate clock origin")
                offsets[key, causes[0][0]] = offset
                continue
            step = event.startswith("after/")
            if step:
                decision, = causes
                if group not in {"dos9x-plain", "dos9x-pkg-hid"}:
                    raise ValueError("invalid controller build")
                if decision[1] == "S1 rollback":
                    if decision[0] != "D-PS-48" or scenario != "controller-enable-failure":
                        raise ValueError("invalid relative rollback attribution")
                    stage_order = len(CONTROLLER_DECISIONS)
                elif decision[1] == "S1 S" and decision[0][5:] in CONTROLLER_DECISIONS:
                    stage_order = CONTROLLER_DECISIONS.index(decision[0][5:])
                else:
                    raise ValueError("invalid controller decision")
                event = event.removeprefix("after/")
            start, before, after = delta
            if (not re.fullmatch(r"start|probe/[1-9][0-9]*|feed/[1-9][0-9]*/[0-9A-Fa-f]{2}", event)
                    or type(start) is not int or start < 1
                    or not isinstance(before, list) or not isinstance(after, list) or before == after
                    or any(not isinstance(item, str) or not item.isascii()
                           or not re.fullmatch(r"[^\r\n]*\r\n|[^\r\n]+", item)
                           for item in before + after)):
                raise ValueError("invalid trace splice")
            if step:
                stages = steps.setdefault(key, {})
                if stages and stage_order < next(reversed(stages)):
                    raise ValueError("controller decisions are out of order")
                stages.setdefault(stage_order, []).append((event, start - 1, before, after))
                continue
            if scenario == "alps-detection":
                budget = (causes == [["D-PS-02", "S1 G1"]] and len(before) == len(after) == 1
                          and before[0].startswith("read 30 ")
                          and before[0].replace("read 30 ", "read 50 ", 1) == after[0])
                exit_mode = (causes == [["D-PS-31", "S1 G3"]] and not before and len(after) == 3
                             and all(text.startswith(prefix) for text, prefix in
                                     zip(after, ("send EA ", "queued FA ", "send-result 0 "))))
                if not event.startswith("probe/") or not (budget or exit_mode):
                    raise ValueError("ALPS detection change does not match its wire decision")
            entries.setdefault(key, []).append((event, start - 1, before, after))
        except (TypeError, ValueError) as error:
            raise ValueError(f"{path.name}:{number}: {error}") from error
    evidence = read_origin_clocks(TRACE / "origin-clocks.txt")
    if offsets != evidence:
        changed = sorted(key for key in offsets.keys() | evidence.keys()
                         if offsets.get(key) != evidence.get(key))
        group_scenario, decision = changed[0]
        raise ValueError(f"{'/'.join(group_scenario)} {decision}: origin disagrees with staged captures")
    return entries, offsets, confirmations, steps


def check_golden(golden, manifest):
    expected = {}
    for number, line in enumerate(manifest.read_text(encoding="ascii").splitlines(), 1):
        if line.startswith("#"):
            continue
        match = re.fullmatch(r"([0-9a-f]{64})  ([a-z0-9-]+/[a-z0-9-]+\.txt)", line)
        if not match or match[2] in expected:
            raise ValueError(f"{manifest.name}:{number}: invalid golden hash entry")
        expected[match[2]] = match[1]
    observed = {}
    for path in golden.glob("*/*.txt"):
        blob = path.read_bytes().replace(b"\r\n", b"\n")
        observed[path.relative_to(golden).as_posix()] = hashlib.sha256(blob).hexdigest()
    differences = sorted(name for name in expected.keys() | observed.keys()
                         if expected.get(name) != observed.get(name))
    if differences:
        raise ValueError("Frozen golden hash mismatch: " + ", ".join(differences))


def trace_body(path):
    header, separator, body = path.read_bytes().partition(b"\n")
    if not separator or not header.startswith(b"group="):
        raise ValueError(f"Missing trace header in {path}")
    return body.decode("ascii").splitlines(keepends=True)


def rebase_clock(lines, offset):
    return [CLOCK.sub(lambda match: f"{match[1]}={int(match[2]) - offset}", line) for line in lines]


def apply_ledger(before, entries):
    event_keys = list(trace_keys(before))
    expected = []
    at = 0
    for event, start, old, replacement in entries:
        if (start < at or start > len(before) or event != event_keys[start]
                or before[start:start + len(old)] != old):
            raise ValueError(f"stale or out-of-order entry at frozen line {start + 1} ({event})")
        expected.extend(before[at:start])
        expected.extend(replacement)
        at = start + len(old)
    expected.extend(before[at:])
    return expected


def confirm_ccb(lines, candidates, packaged):
    """Apply the 5.11 CCB confirmation and its elapsed time to prior replay."""
    command = re.compile(r"port-write 64 20 us=([0-9]+)\r\n")
    starts = [(i, int(match[1])) for i, line in enumerate(lines)
              if (match := command.fullmatch(line))]
    if len(starts) != len(candidates):
        raise ValueError("controller command-byte request count has changed")

    def transaction(time, ccb):
        return [
            f"port-write 64 20 us={time}\r\n",
            f"kbc-read aux=0 timeout-ms=30 us={time}\r\n",
            f"port-ccb {ccb} time={time}\r\n",
            f"kbc-result {ccb} time={time}\r\n",
            f"kbc-read aux=0 timeout-ms=3 us={time}\r\n",
            f"kbc-result timeout time={time + 3000}\r\n",
        ]

    expected = []
    pos = elapsed = 0
    for (start, time), ccb in zip(starts, candidates):
        previous = transaction(time, ccb)[:6 if packaged else 4]
        end = start + len(previous)
        if lines[start:end] != previous:
            raise ValueError("controller command-byte reply has changed")
        expected.extend(rebase_clock(lines[pos:start], -elapsed))
        expected.extend(transaction(time + elapsed, ccb))
        expected.extend(transaction(time + elapsed + 3000, ccb))
        pos = end
        elapsed += 3000 if packaged else 6000
    expected.extend(rebase_clock(lines[pos:], -elapsed))
    return expected


def compare(golden, actual, ledger):
    entries, offsets, confirmations, steps = ledger
    expected = {path.relative_to(golden) for path in golden.glob("*/*.txt")}
    observed = {path.relative_to(actual) for path in actual.glob("*/*.txt")}
    failed = expected != observed
    for path in sorted(expected - observed):
        print(f"Missing scenario {path}", file=sys.stderr)
    for path in sorted(observed - expected):
        print(f"Unexpected scenario {path}", file=sys.stderr)

    shift_by_scenario = {}
    for (scenario, _), offset in offsets.items():
        shift_by_scenario[scenario] = shift_by_scenario.get(scenario, 0) + offset
    exercised = set()
    for path in sorted(expected & observed):
        before = trace_body(golden / path)
        after = trace_body(actual / path)
        key = path.parent.name, path.stem
        exercised.add(key)
        clock = shift_by_scenario.get(key)
        try:
            if clock is not None:
                first, current = trace_clock(before), trace_clock(after)
                if first is None or current is None or current - first != clock:
                    raise ValueError("clock origin has changed")
                after = rebase_clock(after, clock)
            wanted = apply_ledger(before, entries.get(key, ()))
            if key in confirmations:
                wanted = confirm_ccb(wanted, confirmations[key], key[0] == "dos9x-pkg-hid")
            for stage in steps.get(key, {}).values():
                wanted = apply_ledger(wanted, stage)
        except ValueError as error:
            failed = True
            print(f"{path}: {error}", file=sys.stderr)
            continue
        if wanted != after:
            failed = True
            for op, i, j, k, l in SequenceMatcher(None, wanted, after, autojunk=False).get_opcodes():
                if op == "equal":
                    continue
                print(f"Unexpected trace change in {path} at body line {i + 1}", file=sys.stderr)
                for prefix, lines in (("-", wanted[i:j]), ("+", after[k:l])):
                    for line in lines:
                        print(prefix + repr(line), file=sys.stderr)
    for group, scenario in sorted((set(entries) | set(shift_by_scenario) | set(confirmations) | set(steps)) - exercised):
        failed = True
        print(f"Stale ledger scenario {group}/{scenario}", file=sys.stderr)
    return int(failed)


def write_capture(output, results):
    for group, (header, stream) in results:
        stream = stream.replace(b"\r\n", b"\n")
        chunks = re.split(rb"^@@ ([a-z0-9-]+)\n", stream, flags=re.M)
        if chunks[0] or len(chunks) < 3:
            raise ValueError(f"Trace from {group} lacks a leading scenario")
        folder = output / group
        folder.mkdir(parents=True, exist_ok=True)
        for name, body in zip(chunks[1::2], chunks[2::2]):
            with (folder / (name.decode("ascii") + ".txt")).open("xb") as trace:
                trace.write((header + b"\n" + body).replace(b"\n", b"\r\n"))
    for group in sorted(output.iterdir()):
        print(f"{group.name} {len(list(group.glob('*.txt')))} scenarios", flush=True)


def main():
    build = Path(sys.argv[1]).resolve()
    if sys.argv[3:4] == ["--decisions-only"] and len(sys.argv) <= 5:
        suite = sys.argv[4] if len(sys.argv) == 5 else None
        if suite and suite not in {group + "/" + fixture.stem for group, fixture, *_ in decision_jobs(build)}:
            raise SystemExit(f"Unknown decision suite: {suite}")
        stage(build)
        decision_tests(build, suite)
        return 0
    check_golden(TRACE / "golden", TRACE / "golden-sha256.txt")
    if sys.argv[3:] == ["--check-golden"]:
        return 0
    output = build / "actual"
    write_capture(output, capture(build))
    if len(sys.argv) == 5 and sys.argv[3] == "--capture":
        # Explicit destination for reviewing a candidate before updating goldens.
        import shutil
        shutil.copytree(output, sys.argv[4])
        return 0
    if len(sys.argv) != 3:
        raise SystemExit("usage: run-trace.sh [--capture new-directory]")
    return compare(TRACE / "golden", output, read_ledger(Path(sys.argv[2])))


if __name__ == "__main__":
    sys.exit(main())
